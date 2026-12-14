#!/bin/sh
# Builds and runs the unit tests of firmware/lib/smartbin_core on this PC.
# Needs only a C++11 compiler (g++ or clang++); no board, no PlatformIO.
#   sh firmware/test/run-native-tests.sh
set -eu
cd "$(dirname "$0")"
CXX="${CXX:-g++}"
OUT="${TMPDIR:-/tmp}/smartbin-native-tests"

# The image resize must match Pillow bit for bit, so floating point has to be plain
# IEEE: no fused multiply-add, and on 32-bit x86 no 80-bit x87 intermediates.
FLOAT="-ffp-contract=off"
case "$("$CXX" -dumpmachine)" in
  i?86*|mingw32*) FLOAT="$FLOAT -msse2 -mfpmath=sse" ;;
esac

# shellcheck disable=SC2086
"$CXX" -std=c++11 -O1 -Wall -Wextra -Werror $FLOAT -I../lib/smartbin_core/src \
  ../lib/smartbin_core/src/*.cpp native/*.cpp -o "$OUT"
"$OUT"
