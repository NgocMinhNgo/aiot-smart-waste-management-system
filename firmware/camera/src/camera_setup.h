// Camera start-up shared by the builds that take photos (relay and capture).
#pragma once

#if defined(SB_CAMERA_MODE_RELAY) || defined(SB_CAMERA_MODE_CAPTURE)

#include <esp_camera.h>

// JPEG frames of `frameSize` into PSRAM, orientation from config.h. The frame buffer is
// sized for `frameSize`: later the sensor may be switched to that size or a smaller one.
bool startCamera(framesize_t frameSize, int jpegQuality);

// The driver holds one finished frame, possibly seconds old: drop it and return the next.
// The caller hands the frame back with esp_camera_fb_return().
camera_fb_t* freshFrame();

#endif
