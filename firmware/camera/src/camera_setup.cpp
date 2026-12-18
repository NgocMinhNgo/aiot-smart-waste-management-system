#include "camera_setup.h"

#if defined(SB_CAMERA_MODE_RELAY) || defined(SB_CAMERA_MODE_CAPTURE)

#include <Arduino.h>

#include "config.h"

bool startCamera(framesize_t frameSize, int jpegQuality) {
  camera_config_t config = {};
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer = LEDC_TIMER_0;
  config.pin_d0 = pin::kCamD0;
  config.pin_d1 = pin::kCamD1;
  config.pin_d2 = pin::kCamD2;
  config.pin_d3 = pin::kCamD3;
  config.pin_d4 = pin::kCamD4;
  config.pin_d5 = pin::kCamD5;
  config.pin_d6 = pin::kCamD6;
  config.pin_d7 = pin::kCamD7;
  config.pin_xclk = pin::kCamXclk;
  config.pin_pclk = pin::kCamPclk;
  config.pin_vsync = pin::kCamVsync;
  config.pin_href = pin::kCamHref;
  config.pin_sccb_sda = pin::kCamSiod;
  config.pin_sccb_scl = pin::kCamSioc;
  config.pin_pwdn = pin::kCamPwdn;
  config.pin_reset = pin::kCamReset;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG;
  config.frame_size = frameSize;
  config.jpeg_quality = jpegQuality;
  config.fb_count = 1;
  config.fb_location = CAMERA_FB_IN_PSRAM;
  config.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
  const esp_err_t error = esp_camera_init(&config);
  if (error != ESP_OK) {
    Serial.printf("[camera] init failed: 0x%x\n", error);
    return false;
  }
  sensor_t* sensor = esp_camera_sensor_get();
  Serial.printf("[camera] sensor PID 0x%04x%s\n", sensor->id.PID, sensor->id.PID == OV3660_PID ? " (OV3660)" : "");
  sensor->set_vflip(sensor, SB_CAMERA_VFLIP);
  sensor->set_hmirror(sensor, SB_CAMERA_HMIRROR);
  return true;
}

camera_fb_t* freshFrame() {
  camera_fb_t* stale = esp_camera_fb_get();
  if (stale) esp_camera_fb_return(stale);
  return esp_camera_fb_get();
}

#endif
