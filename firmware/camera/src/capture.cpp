// Capture build: the camera board as a data-collection tool. No UART, no model.
// It joins the Wi-Fi and serves a fresh photo of the Tray to whoever asks:
//
//   GET /           status as JSON: firmware, sensor, frame size, orientation
//   GET /capture    one JPEG. Optional ?size=qvga|vga|svga (default qvga, what the model sees)
//
// The laptop side is `python -m smartbin.collect` in smartbin-ai, which stores each
// photo under data/tray/images/<session>/<object>/ and keeps the review sheet.
// Flash the classifying firmware again when the photos are taken.
#ifdef SB_CAMERA_MODE_CAPTURE

#include <Arduino.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <WiFi.h>

#include "camera_setup.h"
#include "config.h"

namespace {

struct FrameSize {
  const char* name;
  framesize_t value;
  int width;
  int height;
};
const FrameSize kSizes[] = {
    {"qvga", FRAMESIZE_QVGA, 320, 240},
    {"vga", FRAMESIZE_VGA, 640, 480},
    {"svga", FRAMESIZE_SVGA, 800, 600},
};
const FrameSize* current = &kSizes[0];  // set from SB_CAPTURE_FRAME_SIZE in setup()

WebServer server(80);
bool cameraReady = false;
uint32_t lastWifiKick = 0;
bool announced = false;

// With CAPTURE_TOKEN set in .env, a photo is handed out only to a caller that knows it.
bool allowed() {
  const String given = server.header("X-SmartBin-Token");
  const char* expected = SB_CAPTURE_TOKEN;
  if (expected[0] == '\0') return true;
  const size_t length = strlen(expected);
  if (given.length() != length) return false;
  uint8_t difference = 0;  // compare every byte: no early exit to time
  for (size_t i = 0; i < length; ++i) difference |= static_cast<uint8_t>(given[i] ^ expected[i]);
  return difference == 0;
}

void sendStatus() {
  char body[256];
  snprintf(body, sizeof(body),
           "{\"firmware\":\"%s\",\"mode\":\"capture\",\"camera\":%s,\"size\":\"%s\",\"width\":%d,\"height\":%d,"
           "\"jpegQuality\":%d,\"vflip\":%d,\"hmirror\":%d,\"tokenRequired\":%s}",
           SB_FIRMWARE_VERSION, cameraReady ? "true" : "false", current->name, current->width, current->height,
           SB_CAPTURE_JPEG_QUALITY, SB_CAMERA_VFLIP, SB_CAMERA_HMIRROR, SB_CAPTURE_TOKEN[0] ? "true" : "false");
  server.sendHeader("Cache-Control", "no-store");
  server.send(200, "application/json", body);
}

bool useSize(const String& name) {
  for (const FrameSize& size : kSizes) {
    if (name != size.name) continue;
    if (&size == current) return true;
    sensor_t* sensor = esp_camera_sensor_get();
    if (sensor->set_framesize(sensor, size.value) != 0) return false;
    current = &size;
    // The first frames after a switch still come from the old mode: let them go by.
    for (int i = 0; i < 2; ++i) {
      camera_fb_t* old = esp_camera_fb_get();
      if (old) esp_camera_fb_return(old);
    }
    return true;
  }
  return false;
}

void sendCapture() {
  if (!allowed()) {
    server.send(401, "text/plain", "token required\n");
    return;
  }
  if (!cameraReady) {
    server.send(503, "text/plain", "camera not ready\n");
    return;
  }
  if (server.hasArg("size") && !useSize(server.arg("size"))) {
    server.send(400, "text/plain", "size must be qvga, vga or svga\n");
    return;
  }
  const uint32_t started = millis();
  camera_fb_t* frame = freshFrame();
  if (!frame || frame->len == 0 || frame->format != PIXFORMAT_JPEG) {
    if (frame) esp_camera_fb_return(frame);
    server.send(503, "text/plain", "capture failed\n");
    return;
  }
  server.sendHeader("Cache-Control", "no-store");
  server.sendHeader("X-Frame-Size", current->name);
  server.sendHeader("X-Capture-Ms", String(millis() - started));
  server.send_P(200, "image/jpeg", reinterpret_cast<const char*>(frame->buf), frame->len);
  Serial.printf("[capture] %s, %u bytes, %lu ms\n", current->name, static_cast<unsigned>(frame->len),
                static_cast<unsigned long>(millis() - started));
  esp_camera_fb_return(frame);
}

}  // namespace

void setup() {
  Serial.begin(115200);
  Serial.printf("\n[boot] %s, capture mode\n", SB_FIRMWARE_VERSION);

  // The frame buffer is sized for the largest size on offer, then the sensor drops to the default.
  cameraReady = startCamera(SB_CAPTURE_MAX_FRAME_SIZE, SB_CAPTURE_JPEG_QUALITY);
  if (cameraReady) {
    sensor_t* sensor = esp_camera_sensor_get();
    sensor->set_framesize(sensor, SB_CAPTURE_FRAME_SIZE);
    for (const FrameSize& size : kSizes) {
      if (size.value == SB_CAPTURE_FRAME_SIZE) current = &size;
    }
  }

  if (SB_WIFI_SSID[0] == '\0') {
    Serial.println("[capture] WIFI_SSID missing in .env: nothing can reach this board");
    return;
  }
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(false);
  WiFi.begin(SB_WIFI_SSID, SB_WIFI_PASSWORD);
  lastWifiKick = millis();

  static const char* kHeaders[] = {"X-SmartBin-Token"};  // the WebServer API wants a non-const array
  server.collectHeaders(kHeaders, 1);
  server.on("/", HTTP_GET, sendStatus);
  server.on("/capture", HTTP_GET, sendCapture);
  server.onNotFound([]() { server.send(404, "text/plain", "not found\n"); });
  server.begin();
}

void loop() {
  if (SB_WIFI_SSID[0] == '\0') {
    delay(1000);
    return;
  }
  if (WiFi.status() == WL_CONNECTED) {
    if (!announced) {
      announced = true;
      MDNS.begin(SB_CAPTURE_HOSTNAME);
      Serial.printf("[capture] ready: http://%s/  (or http://%s.local/)%s\n", WiFi.localIP().toString().c_str(),
                    SB_CAPTURE_HOSTNAME, SB_CAPTURE_TOKEN[0] ? ", token required" : ", NO token: open to this Wi-Fi");
    }
    server.handleClient();
  } else {
    announced = false;
    if (millis() - lastWifiKick > 15000) {  // auto-reconnect sometimes gives up: nudge it
      lastWifiKick = millis();
      WiFi.disconnect();
      WiFi.begin(SB_WIFI_SSID, SB_WIFI_PASSWORD);
    }
  }
  delay(2);
}

#endif  // SB_CAMERA_MODE_CAPTURE
