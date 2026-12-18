// Camera board settings: build-time configuration, pins and tunables.
#pragma once

#include <Arduino.h>

// ---- From .env at build time (firmware/tools/load_env.py). Used by the relay build only.
#ifndef SB_WIFI_SSID
#define SB_WIFI_SSID ""
#endif
#ifndef SB_WIFI_PASSWORD
#define SB_WIFI_PASSWORD ""
#endif
#ifndef SB_AI_HOST
#define SB_AI_HOST ""
#endif
#ifndef SB_AI_PORT
#define SB_AI_PORT 8000
#endif

// ---- UART1 to the DevKit: docs/hardware/wiring.md, decision W-1.
namespace pin {
const int kLinkTx = 21;  // -> DevKit GPIO16 (RX2)
const int kLinkRx = 47;  // <- DevKit GPIO17 (TX2)

// Camera connector, from the board's silkscreen legend (GPIO 4-13 and 15-18). This is the
// pin-out the Espressif examples call ESP32S3_EYE. CONFIRM on the real board before trusting it.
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
}  // namespace pin

// ---- Fake classifier
#ifndef SB_FAKE_DELAY_MS
#define SB_FAKE_DELAY_MS 300      // pretend inference time
#endif
#ifndef SB_FAKE_DROP_EVERY
#define SB_FAKE_DROP_EVERY 0      // N > 0: stay silent on every Nth request, to exercise the DevKit timeout
#endif

// ---- Relay classifier (plan B)
// The laptop API accepts at most 2 MiB and 2 000 000 pixels: SVGA is far below both.
#define SB_FRAME_SIZE FRAMESIZE_SVGA   // 800 x 600
#define SB_JPEG_QUALITY 12             // 0-63, lower is better
// Image orientation as mounted over the Tray. Set once the camera is fixed in the body;
// training images and on-chip preprocessing must use the same orientation.
#ifndef SB_CAMERA_VFLIP
#define SB_CAMERA_VFLIP 1              // OV3660 modules are usually mounted upside down
#endif
#ifndef SB_CAMERA_HMIRROR
#define SB_CAMERA_HMIRROR 0
#endif
#define SB_HTTP_CONNECT_TIMEOUT_MS 800
#define SB_HTTP_TIMEOUT_MS 1500        // the DevKit gives up after 2000 ms

// ---- Capture build: photos of the Tray for the data set (smartbin-ai/data/README.md).
// The defaults are what the on-chip firmware feeds the model (../camera-espdl/main/board.h),
// so a collected image shows the Item the way the chip will see it.
#ifndef SB_CAPTURE_TOKEN
#define SB_CAPTURE_TOKEN ""            // from CAPTURE_TOKEN in .env; empty: anyone on the Wi-Fi can fetch photos
#endif
#define SB_CAPTURE_FRAME_SIZE FRAMESIZE_QVGA   // 320 x 240; a request may ask for vga or svga
#define SB_CAPTURE_MAX_FRAME_SIZE FRAMESIZE_SVGA
#define SB_CAPTURE_JPEG_QUALITY 10
#define SB_CAPTURE_HOSTNAME "smartbin-cam"     // http://smartbin-cam.local where mDNS works

#define SB_FIRMWARE_VERSION "camera-0.1.0"
