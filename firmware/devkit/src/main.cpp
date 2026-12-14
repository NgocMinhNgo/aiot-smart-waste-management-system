// SmartBin DevKit firmware: the board that conducts every Sort event.
//
// Two FreeRTOS tasks (docs/architecture/station-design.md):
//   sorting task, core 1   item sensor -> camera board over UART -> servos; never calls network code
//   network task, core 0   Wi-Fi + MQTT; may block for seconds while reconnecting
// They share only `shared` (shared.h). Losing the network loses telemetry, never sorting (ADR-0002).
#include <Arduino.h>

#include "config.h"
#include "network.h"
#include "sb_sort.h"
#include "shared.h"
#include "station_io.h"

Shared shared;

namespace {

StationIo io;

void sortingTask(void*) {
  const uint32_t bootCount = io.begin();
  Serial.printf("[sort] Station %s, boot %lu, %s\n", SB_STATION_ID, static_cast<unsigned long>(bootCount),
                SB_FIRMWARE_VERSION);

  sb::SortConfig config;
  config.minConfidencePermille = SB_MIN_CONFIDENCE_PERMILLE;
  config.panMs = SB_PAN_MS;
  config.tiltMs = SB_TILT_MS;
  config.dumpHoldMs = SB_DUMP_HOLD_MS;
  sb::SortController controller(io, config, bootCount);

  for (;;) {
    const uint32_t now = millis();
    controller.step(now);
    io.service(now, controller.idle());
    vTaskDelay(pdMS_TO_TICKS(10));
  }
}

}  // namespace

void setup() {
  Serial.begin(115200);
  shared.lock = xSemaphoreCreateMutex();
  shared.fillReady = false;
  shared.online = false;
  shared.ip[0] = '\0';
  for (uint8_t i = 0; i < sb::kLabelCount; ++i) shared.fill.percent[i] = sb::kFillUnknown;

  xTaskCreatePinnedToCore(sortingTask, "sorting", 8192, nullptr, 2, nullptr, 1);
  startNetworkTask();
}

void loop() {
  vTaskDelete(nullptr);  // everything runs in the two tasks
}
