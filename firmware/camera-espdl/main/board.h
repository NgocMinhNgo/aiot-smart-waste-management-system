// Camera board settings for the on-chip build: pins, camera mode, model facts.
#pragma once

#include <stdint.h>

#include "esp_camera.h"

namespace board {

// ---- UART1 to the DevKit: docs/hardware/wiring.md, decision W-1.
const int kLinkTx = 21;  // -> DevKit GPIO16 (RX2)
const int kLinkRx = 47;  // <- DevKit GPIO17 (TX2)

// ---- Camera connector, from the board's silkscreen legend (GPIO 4-13 and 15-18): the
// pin-out the Espressif examples call ESP32S3_EYE. CONFIRM on the real board.
const int kCamPwdn = -1;
const int kCamReset = -1;
const int kCamXclk = 15;
const int kCamSiod = 4;
const int kCamSioc = 5;
const int kCamD0 = 11;
const int kCamD1 = 9;
const int kCamD2 = 8;
const int kCamD3 = 10;
const int kCamD4 = 12;
const int kCamD5 = 18;
const int kCamD6 = 17;
const int kCamD7 = 16;
const int kCamVsync = 6;
const int kCamHref = 7;
const int kCamPclk = 13;

// ---- Camera mode. The training images are 320 x 320 letterboxed JPEGs, so QVGA gives the
// model the scale it knows and keeps the JPEG decode short.
const framesize_t kFrameSize = FRAMESIZE_QVGA;  // 320 x 240
const int kJpegQuality = 10;                    // 0-63, lower is better
// Orientation as mounted over the Tray. Fix it once the camera sits in the body:
// the model must see Items the way the training images show them.
const int kVflip = 1;
const int kHmirror = 0;

// ---- What smartbin-ai/models/manifest.json says about the exported model. The firmware
// reads the real values from the model file and warns when they differ from these.
const int kInputExponent = -6;
#if defined(SB_TRAY_ROI)
const int kOutputExponent = -4;
#define SB_MODEL_VERSION "tray-12.1.5-roi"
#elif SB_MODEL_INPUT == 160
const int kOutputExponent = -2;
#define SB_MODEL_VERSION "baseline-v2-evalfix-int8-160"
#else
const int kOutputExponent = -3;
#define SB_MODEL_VERSION "baseline-v2-evalfix-int8-224"
#endif

}  // namespace board

#define SB_FIRMWARE_VERSION "camera-espdl-0.1.0"
