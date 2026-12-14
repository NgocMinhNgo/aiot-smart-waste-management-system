// Plan B (docs/hardware/build-plan.md): take a photo, post the JPEG to the laptop's
// FastAPI service, pass its answer on. The DevKit firmware does not change.
// This makes sorting depend on Wi-Fi, against ADR-0002: adopting it needs a new ADR.
//
//   POST http://<AI_HOST>:<AI_PORT>/predict?eventId=<id>     Content-Type: image/jpeg
//   -> {"label": "...", "confidence": 0.87, "eventId": "<id>", "modelVersion": "..."}
#ifdef SB_CAMERA_MODE_RELAY

#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <esp_camera.h>

#include "camera_setup.h"
#include "classifier.h"
#include "config.h"
#include "sb_frame.h"

namespace {

bool cameraReady = false;
uint32_t lastWifiKick = 0;
char version[sb::kTextMax + 1] = "relay";

Classification failed(const char* code) {
  Classification result = {Classification::kError, sb::Label::Organic, 0, code};
  return result;
}

}  // namespace

void classifierBegin() {
  cameraReady = startCamera(SB_FRAME_SIZE, SB_JPEG_QUALITY);
  if (SB_WIFI_SSID[0] == '\0' || SB_AI_HOST[0] == '\0') {
    Serial.println("[relay] WIFI_SSID or AI_HOST missing in .env: every request will answer ERR net");
    return;
  }
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(false);  // lower latency; the Station runs on mains power (ADR-0001)
  WiFi.begin(SB_WIFI_SSID, SB_WIFI_PASSWORD);
  lastWifiKick = millis();
  Serial.printf("[relay] laptop API: http://%s:%d/predict\n", SB_AI_HOST, SB_AI_PORT);
}

void classifierIdle() {
  if (SB_WIFI_SSID[0] == '\0' || WiFi.status() == WL_CONNECTED || millis() - lastWifiKick < 15000) return;
  lastWifiKick = millis();
  WiFi.disconnect();
  WiFi.begin(SB_WIFI_SSID, SB_WIFI_PASSWORD);
}

Classification classify(const char* eventId) {
  if (!cameraReady) return failed("camera");
  if (WiFi.status() != WL_CONNECTED) return failed("net");

  camera_fb_t* frame = freshFrame();
  if (!frame || frame->len == 0) {
    if (frame) esp_camera_fb_return(frame);
    return failed("camera");
  }

  char url[128];
  snprintf(url, sizeof(url), "http://%s:%d/predict?eventId=%s", SB_AI_HOST, SB_AI_PORT, eventId);
  WiFiClient client;
  HTTPClient http;
  http.setConnectTimeout(SB_HTTP_CONNECT_TIMEOUT_MS);
  http.setTimeout(SB_HTTP_TIMEOUT_MS);
  if (!http.begin(client, url)) {
    esp_camera_fb_return(frame);
    return failed("net");
  }
  http.addHeader("Content-Type", "image/jpeg");
  const int status = http.POST(frame->buf, frame->len);
  esp_camera_fb_return(frame);
  if (status != 200) {
    Serial.printf("[relay] %s: HTTP %d\n", eventId, status);
    http.end();
    // Negative: no connection or timeout. 4xx/5xx: the laptop refused the image or its model failed.
    return failed(status < 0 || status == 429 ? "net" : "model");
  }

  JsonDocument answer;
  const DeserializationError parseError = deserializeJson(answer, http.getString());
  http.end();
  const char* label = answer["label"] | "";
  const char* echoed = answer["eventId"] | "";
  const float confidence = answer["confidence"] | -1.0f;
  Classification result = {Classification::kOk, sb::Label::Organic, 0, nullptr};
  // Never pass on an answer that is not for this request.
  if (parseError || strcmp(echoed, eventId) != 0 || !sb::labelFromName(label, strlen(label), result.label) ||
      !(confidence >= 0.0f && confidence <= 1.0f)) {
    return failed("model");
  }
  result.confidencePermille = static_cast<uint16_t>(confidence * 1000.0f + 0.5f);

  const char* model = answer["modelVersion"] | "";
  if (sb::validText(model, strlen(model))) snprintf(version, sizeof(version), "%s", model);
  return result;
}

const char* classifierVersion() { return version; }

#endif  // SB_CAMERA_MODE_RELAY
