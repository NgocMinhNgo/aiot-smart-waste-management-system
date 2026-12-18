// SmartBin camera board firmware: answers classify requests from the DevKit over UART.
// The whole contract is docs/contracts/uart.md; frames come from firmware/lib/smartbin_core.
#include <Arduino.h>

#include "classifier.h"
#include "config.h"
#include "sb_frame.h"

#if !defined(SB_CAMERA_MODE_FAKE) && !defined(SB_CAMERA_MODE_RELAY) && !defined(SB_CAMERA_MODE_CAPTURE)
#error "Build with -e fake, -e relay or -e capture (see platformio.ini)"
#endif

// The capture build is a data-collection tool with its own setup() and loop(): capture.cpp.
#ifndef SB_CAMERA_MODE_CAPTURE

namespace {

HardwareSerial& devkit = Serial1;
sb::LineReader reader;

// Rule 5 of the contract: a repeated request gets the stored answer, not a new photo.
char lastEventId[sb::kEventIdMax + 1] = "";
char lastAnswer[sb::kFrameMax + 1] = "";
size_t lastAnswerLength = 0;

void send(const char* frame, size_t length) {
  if (length > 0) devkit.write(reinterpret_cast<const uint8_t*>(frame), length);
}

void handleClassify(const char* eventId) {
  if (lastAnswerLength > 0 && strcmp(eventId, lastEventId) == 0) {
    Serial.printf("[uart] %s: repeated request, same answer\n", eventId);
    send(lastAnswer, lastAnswerLength);
    return;
  }
  const uint32_t started = millis();
  const Classification result = classify(eventId);
  const uint32_t elapsed = millis() - started;
  char frame[sb::kFrameMax + 1];

  if (result.status == Classification::kSilent) {
    Serial.printf("[uart] %s: staying silent on purpose\n", eventId);
    return;
  }
  if (result.status == Classification::kError) {
    // Errors are not remembered: a retry takes a new photo.
    Serial.printf("[uart] %s: ERR %s after %lu ms\n", eventId, result.errorCode, static_cast<unsigned long>(elapsed));
    send(frame, sb::encodeError(frame, sizeof(frame), eventId, result.errorCode));
    return;
  }
  const size_t length = sb::encodeResult(frame, sizeof(frame), eventId, result.label, result.confidencePermille, elapsed);
  send(frame, length);
  snprintf(lastEventId, sizeof(lastEventId), "%s", eventId);
  memcpy(lastAnswer, frame, length + 1);
  lastAnswerLength = length;
  Serial.printf("[uart] %s: %s %u/1000 in %lu ms\n", eventId, sb::labelName(result.label),
                static_cast<unsigned>(result.confidencePermille), static_cast<unsigned long>(elapsed));
}

}  // namespace

void setup() {
  Serial.begin(115200);  // USB-UART port: logs and flashing
  devkit.begin(sb::kUartBaud, SERIAL_8N1, pin::kLinkRx, pin::kLinkTx);
  Serial.printf("\n[boot] %s, UART protocol %u\n", SB_FIRMWARE_VERSION, sb::kProtocolVersion);
  classifierBegin();
}

void loop() {
  while (devkit.available() > 0) {
    if (!reader.feed(static_cast<char>(devkit.read()))) continue;
    sb::Frame frame;
    if (!sb::parseFrame(reader.line(), reader.length(), frame)) continue;  // dropped, never answered
    if (frame.type == sb::FrameType::Ping) {
      char pong[sb::kFrameMax + 1];
      send(pong, sb::encodePong(pong, sizeof(pong), classifierVersion()));
    } else if (frame.type == sb::FrameType::Classify) {
      handleClassify(frame.eventId);
    }
    // RES, ERR and PON are answers: a camera board never acts on them.
  }
  classifierIdle();
  delay(2);
}

#endif  // !SB_CAMERA_MODE_CAPTURE
