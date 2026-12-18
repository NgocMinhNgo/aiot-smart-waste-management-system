// What the UART loop needs from "something that can name the Item on the Tray".
// One implementation is compiled in, chosen by the build environment:
//   classifier_fake.cpp   SB_CAMERA_MODE_FAKE    random Label, no camera
//   classifier_relay.cpp  SB_CAMERA_MODE_RELAY   photo to the laptop API (plan B)
// On-chip ESP-DL inference is a separate ESP-IDF project, ../../camera-espdl.
#pragma once

#include <stdint.h>

#include "sb_labels.h"

struct Classification {
  enum Status { kOk, kError, kSilent } status;  // kSilent: send nothing (tests the DevKit timeout)
  sb::Label label;                               // kOk
  uint16_t confidencePermille;                   // kOk
  const char* errorCode;                         // kError: camera, model, net (docs/contracts/uart.md)
};

void classifierBegin();
// Called often between requests: keep slow things (Wi-Fi) alive here, never block for long.
void classifierIdle();
Classification classify(const char* eventId);
// Shown in the PON frame: 1-39 characters from 0-9 A-Z a-z _ . : @ + -
const char* classifierVersion();
