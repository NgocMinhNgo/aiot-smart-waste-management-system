// Network task (core 0): Wi-Fi, clock and MQTT telemetry per docs/contracts/mqtt.md.
// It may block for seconds while reconnecting; that is why sorting lives in another task.
#include "network.h"

#include <MQTT.h>
#include <WiFi.h>
#include <time.h>

#include "config.h"
#include "sb_events.h"
#include "sb_fill.h"
#include "shared.h"

#if SB_MQTT_TLS
#include <WiFiClientSecure.h>

#include "sb_certs.h"  // generated at build time from infra/certs by load_env.py
#endif

namespace {

const time_t kClockSane = 1700000000;

#if SB_MQTT_TLS
// Checks the broker against our internal CA and shows this Station's own certificate.
// Never setInsecure(): that would still encrypt, but talk to any server that answers.
WiFiClientSecure wifi;
#else
WiFiClient wifi;
#endif
MQTTClient mqtt(384);
char topicEvent[64];
char topicFill[64];
char topicOnline[64];
char clientId[48];

uint32_t unixTime() {
  const time_t now = time(nullptr);
  return now > kClockSane ? static_cast<uint32_t>(now) : 0;
}

void setOnline(bool online) {
  // Network and serial calls stay outside the lock: the sorting task must never wait on them.
  char ip[sizeof(shared.ip)] = "";
  if (online) snprintf(ip, sizeof(ip), "%s", WiFi.localIP().toString().c_str());
  {
    Locked guard;
    if (shared.online == online) return;
    shared.online = online;
    memcpy(shared.ip, ip, sizeof(ip));
  }
  Serial.printf("[net] %s %s\n", online ? "online" : "offline", ip);
}

bool connectBroker() {
  // The Last Will makes the broker publish `false` for us when the Station drops.
  mqtt.setWill(topicOnline, "false", true, 1);
  const bool ok = SB_MQTT_USERNAME[0] ? mqtt.connect(clientId, SB_MQTT_USERNAME, SB_MQTT_PASSWORD)
                                      : mqtt.connect(clientId);
  if (!ok) {
    Serial.printf("[net] broker %s:%d refused or unreachable (error %d)\n", SB_MQTT_HOST, SB_MQTT_PORT,
                  static_cast<int>(mqtt.lastError()));
    return false;
  }
  return mqtt.publish(topicOnline, "true", true, 1);
}

// fill: once after every (re)connect, then only when sb::FillReporter says so (5 points,
// to or from null, or across the Full threshold). Retained, QoS 1.
void publishFill(sb::FillReporter& reporter) {
  sb::FillSnapshot fill;
  {
    Locked guard;
    if (!shared.fillReady) return;
    fill = shared.fill;
  }
  if (!reporter.shouldSend(fill)) return;
  char json[96];
  if (sb::formatFillJson(json, sizeof(json), fill, unixTime()) == 0) return;
  if (mqtt.publish(topicFill, json, true, 1)) reporter.markSent(fill);
}

// event: QoS 1. An event leaves the buffer only after the broker acknowledged it, so a
// lost acknowledgement means it is sent again: the backend ignores the repeat by eventId.
void publishEvents() {
  for (uint8_t sent = 0; sent < 10; ++sent) {  // a few per round, so fill and keep-alive get their turn
    sb::SortEvent event;
    uint32_t ticket = 0;
    {
      Locked guard;
      if (!shared.events.peek(event, ticket)) return;
    }
    char json[160];
    if (sb::formatEventJson(json, sizeof(json), event) > 0 && !mqtt.publish(topicEvent, json, false, 1)) return;
    Locked guard;
    shared.events.pop(ticket);
  }
}

void networkTask(void*) {
  if (SB_WIFI_SSID[0] == '\0' || SB_MQTT_HOST[0] == '\0') {
    Serial.println("[net] no Wi-Fi or broker in .env: staying offline. Sorting works; events are not reported.");
    vTaskDelete(nullptr);
    return;
  }
  snprintf(topicEvent, sizeof(topicEvent), "smartbin/%s/event", SB_STATION_ID);
  snprintf(topicFill, sizeof(topicFill), "smartbin/%s/fill", SB_STATION_ID);
  snprintf(topicOnline, sizeof(topicOnline), "smartbin/%s/online", SB_STATION_ID);
  snprintf(clientId, sizeof(clientId), "smartbin-%s", SB_STATION_ID);

  WiFi.onEvent([](WiFiEvent_t ev, WiFiEventInfo_t info) {
    if(ev == ARDUINO_EVENT_WIFI_STA_DISCONNECTED)
      Serial.printf("[net] WiFi disconnect reason=%u\n", unsigned(info.wifi_sta_disconnected.reason));
    if(ev == ARDUINO_EVENT_WIFI_STA_GOT_IP)
      Serial.printf("[net] WiFi IP=%s\n",WiFi.localIP().toString().c_str());
  });
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(SB_WIFI_SSID, SB_WIFI_PASSWORD);
  configTime(0, 0, SB_NTP_SERVER);  // UTC; `ts` stays out of the payloads until this has synced

#if SB_MQTT_TLS
  wifi.setCACert(SB_CA_CERT);
  wifi.setCertificate(SB_DEVICE_CERT);
  wifi.setPrivateKey(SB_DEVICE_KEY);
#endif
  mqtt.begin(SB_MQTT_HOST, SB_MQTT_PORT, wifi);
  mqtt.setKeepAlive(15);
  mqtt.setCleanSession(true);
  mqtt.setTimeout(3000);

  sb::FillReporter reporter;
  uint32_t lastWifiKick = millis();
  bool toldClock = false;
  for (;;) {
    if (WiFi.status() != WL_CONNECTED) {
      setOnline(false);
      if (millis() - lastWifiKick > 15000) {  // auto-reconnect sometimes gives up: nudge it
        lastWifiKick = millis();
        WiFi.disconnect();
        WiFi.begin(SB_WIFI_SSID, SB_WIFI_PASSWORD);
      }
      vTaskDelay(pdMS_TO_TICKS(500));
      continue;
    }
    if (!mqtt.connected()) {
      setOnline(false);
      // A certificate is valid only between two dates: before NTP sync the clock says 1970
      // and every certificate looks not yet valid. So TLS waits for the real time.
      if (SB_MQTT_TLS && unixTime() == 0) {
        if (!toldClock) Serial.println("[net] waiting for NTP time before the TLS handshake");
        toldClock = true;
        vTaskDelay(pdMS_TO_TICKS(500));
        continue;
      }
      if (!connectBroker()) {
        vTaskDelay(pdMS_TO_TICKS(2000));
        continue;
      }
      reporter.onConnect();
    }
    mqtt.loop();
    setOnline(true);
    publishFill(reporter);
    publishEvents();
    vTaskDelay(pdMS_TO_TICKS(50));
  }
}

}  // namespace

void startNetworkTask() {
  // The TLS handshake (mbedTLS) runs on this task's stack and needs the extra room.
  xTaskCreatePinnedToCore(networkTask, "network", SB_MQTT_TLS ? 12288 : 8192, nullptr, 1, nullptr, 0);
}
