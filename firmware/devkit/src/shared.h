// The only data the two tasks share. The sorting task (core 1) never calls network
// code; the network task (core 0) never touches a pin. They meet here, behind one
// mutex that is held just long enough to copy a struct.
#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

#include "sb_events.h"
#include "sb_fill.h"

struct Shared {
  SemaphoreHandle_t lock;
  sb::EventBuffer events;   // finished Sort events waiting for the broker (also the offline buffer)
  sb::FillSnapshot fill;    // latest Fill levels
  bool fillReady;           // false until the three sensors were read once
  bool online;              // MQTT connected: decides the '*' on the LCD
  char ip[16];              // for the info screen; empty while offline
};

extern Shared shared;

class Locked {
 public:
  Locked() { xSemaphoreTake(shared.lock, portMAX_DELAY); }
  ~Locked() { xSemaphoreGive(shared.lock); }
  Locked(const Locked&) = delete;
  Locked& operator=(const Locked&) = delete;
};
