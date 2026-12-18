// "Name the Item on the Tray", on the chip. Same role as firmware/camera/src/classifier.h.
#pragma once

#include <stdint.h>

#include "sb_labels.h"

struct Classification {
  enum Status { kOk, kError } status;
  sb::Label label;              // kOk
  uint16_t confidencePermille;  // kOk
  const char* errorCode;        // kError: "camera" or "model" (docs/contracts/uart.md)
};

// Loads the model, runs its built-in self-test, checks the JPEG decoder and starts the camera.
// Returns false when something is missing; classify() then answers with the matching error.
bool classifierBegin();
Classification classify(const char* eventId);
const char* classifierVersion();
