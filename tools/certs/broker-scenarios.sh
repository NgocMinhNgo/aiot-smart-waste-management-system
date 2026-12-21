#!/bin/sh
# Runs inside the throwaway broker started by test-broker.sh: what must be accepted, and
# what must be refused. Exits non-zero when any scenario fails.
C=/smartbin-certs
pass=0
fail=0
result() {
  if [ "$2" = "$3" ]; then pass=$((pass+1)); echo "[PASS] $1 -> $2"; else fail=$((fail+1)); echo "[FAIL] $1 -> $2 (expected $3)"; fi
}
run() {
  if "$@" >/tmp/out.txt 2>&1; then echo accepted; else echo refused; fi
}
STA="--cafile $C/ca.crt --cert $C/sb-01.crt --key $C/sb-01.key"

mosquitto_sub -h 127.0.0.1 -u backend -P bench-pw -t 'smartbin/#' -v >/tmp/seen.txt 2>&1 &
W=$!
sleep 1

result "1 Station sb-01 with its own certificate, own topic, port 8883" "$(run mosquitto_pub -h 127.0.0.1 -p 8883 $STA -q 1 -t smartbin/sb-01/event -m ok-from-sb01)" accepted
result "2 no client certificate on 8883" "$(run mosquitto_pub -h 127.0.0.1 -p 8883 --cafile $C/ca.crt -t smartbin/sb-01/event -m x)" refused
result "3 certificate from a rogue CA claiming CN=sb-01" "$(run mosquitto_pub -h 127.0.0.1 -p 8883 --cafile $C/ca.crt --cert $C/rogue.crt --key $C/rogue.key -t smartbin/sb-01/event -m x)" refused
result "6 Station facing a broker it cannot verify (rogue server)" "$(run mosquitto_pub -h 127.0.0.1 -p 8883 --cafile $C/rogue-ca.crt --cert $C/sb-01.crt --key $C/sb-01.key -t smartbin/sb-01/event -m x)" refused
result "7 plain 1883 with no password" "$(run mosquitto_pub -h 127.0.0.1 -p 1883 -t smartbin/sb-01/event -m x)" refused
result "8 plain 1883 with a wrong password" "$(run mosquitto_pub -h 127.0.0.1 -p 1883 -u backend -P guess -t smartbin/sb-01/event -m x)" refused
result "9 backend account on 1883" "$(run mosquitto_pub -h 127.0.0.1 -p 1883 -u backend -P bench-pw -t smartbin/sb-01/fill -m ok-from-backend)" accepted

# 4 and 5: the broker does not tell a client it was refused (that would leak what exists);
# it drops the message. So they are judged by what is actually delivered.
mosquitto_pub -h 127.0.0.1 -p 8883 $STA -q 1 -t smartbin/sb-02/event -m spoofed-by-sb01
mosquitto_sub -h 127.0.0.1 -p 8883 $STA -t 'smartbin/#' -C 1 -W 4 >/tmp/eaves.txt 2>&1 &
E=$!
sleep 1
mosquitto_pub -h 127.0.0.1 -u backend -P bench-pw -t smartbin/sb-02/fill -m secret-of-sb02
wait $E
sleep 1
kill $W
if grep -q spoofed /tmp/seen.txt; then got=delivered; else got=dropped; fi
result "4 sb-01 publishes as sb-02 (ACL)" "$got" dropped
if grep -q secret /tmp/eaves.txt; then got=delivered; else got=dropped; fi
result "5 sb-01 subscribes to every Station (ACL)" "$got" dropped
echo "--- delivered to the backend account:"
cat /tmp/seen.txt
echo "passed $pass, failed $fail"
[ "$fail" -eq 0 ]
