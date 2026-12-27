// DevKit settings in one place: build-time configuration, pins and tunables.
#pragma once

#include <Arduino.h>

// ---- From .env at build time (firmware/tools/load_env.py). No on-device setup exists.
#ifndef SB_WIFI_SSID
#define SB_WIFI_SSID ""          // empty: stay offline, keep sorting
#endif
#ifndef SB_WIFI_PASSWORD
#define SB_WIFI_PASSWORD ""
#endif
#ifndef SB_STATION_ID
#define SB_STATION_ID "sb-01"
#endif
#ifndef SB_MQTT_HOST
#define SB_MQTT_HOST ""
#endif
#ifndef SB_MQTT_PORT
#define SB_MQTT_PORT 1883
#endif
#ifndef SB_MQTT_USERNAME
#define SB_MQTT_USERNAME ""
#endif
#ifndef SB_MQTT_PASSWORD
#define SB_MQTT_PASSWORD ""
#endif
// 1 when .env has MQTT_TLS=1: MQTT over TLS on 8883, broker checked against our internal CA,
// this Station shown by its own certificate (infra/certs, docs/security/security-review.md).
#ifndef SB_MQTT_TLS
#define SB_MQTT_TLS 0
#endif
#ifndef SB_NTP_SERVER
#define SB_NTP_SERVER "pool.ntp.org"
#endif

// ---- Pins: docs/hardware/wiring.md ("DevKit pin map"). Index 0, 1, 2 = Compartment A, B, C
// = organic, recyclable, non_recyclable.
namespace pin {
const uint8_t kServoPan = 25;
const uint8_t kServoTilt = 26;
const uint8_t kCameraTx = 17;   // UART2 TX -> camera board RX (GPIO47)
const uint8_t kCameraRx = 16;   // UART2 RX <- camera board TX (GPIO21)
const uint8_t kI2cSda = 21;
const uint8_t kI2cScl = 22;
const uint8_t kTrig[3] = {18, 19, 23};
const uint8_t kEcho[3] = {34, 35, 39};  // input-only pins, each behind a 1k/2k divider
const uint8_t kItemSensor = 32;
const uint8_t kButton1 = 27;    // hold 2 s: store the empty distance of all three Compartments
const uint8_t kButton2 = 33;    // press: show Station ID, boot count and IP address
const uint8_t kLed[3] = {4, 13, 14};
const uint8_t kBuzzer = 5;
const uint8_t kAliveLed = 2;
}  // namespace pin

// ---- Item sensor. Common IR obstacle modules pull the output LOW when they see something.
#ifndef SB_ITEM_ACTIVE_LOW
#define SB_ITEM_ACTIVE_LOW 1
#endif

// ---- Tray mechanics. PLACEHOLDERS until the pan-tilt build trial (build-plan step 2):
// measure the real angles on the cardboard body and change them here.
#ifndef SB_PAN_HOME_DEG
#define SB_PAN_HOME_DEG 90
#endif
#ifndef SB_PAN_A_DEG
#define SB_PAN_A_DEG 30
#endif
#ifndef SB_PAN_B_DEG
#define SB_PAN_B_DEG 90
#endif
#ifndef SB_PAN_C_DEG
#define SB_PAN_C_DEG 150
#endif
#ifndef SB_TILT_HOME_DEG
#define SB_TILT_HOME_DEG 90
#endif
#ifndef SB_TILT_DUMP_DEG
#define SB_TILT_DUMP_DEG 150
#endif
// MG996R / MG995 pulse range in microseconds.
#define SB_SERVO_MIN_US 500
#define SB_SERVO_MAX_US 2500
// Time allowed for each move (sb::SortConfig). Slower servos or a heavier Tray need more.
#ifndef SB_PAN_MS
#define SB_PAN_MS 700
#endif
#ifndef SB_TILT_MS
#define SB_TILT_MS 700
#endif
#ifndef SB_DUMP_HOLD_MS
#define SB_DUMP_HOLD_MS 500
#endif

// ---- Classification. 0 accepts every answer: no reject threshold is calibrated yet
// (docs/contracts/uart.md, "Confidence threshold").
#ifndef SB_MIN_CONFIDENCE_PERMILLE
#define SB_MIN_CONFIDENCE_PERMILLE 0
#endif

// ---- Fill level (HC-SR04 looking down into each Compartment).
// Per-bin fallback until CAL EMPTY (Ready2) or button 1 (standard DevKit) stores NVS values.
#ifndef SB_USB_CAL
#define SB_USB_CAL 0
#endif
#ifndef SB_DEFAULT_EMPTY_CM
#define SB_DEFAULT_EMPTY_CM 30.0f
#endif
#if SB_USB_CAL
// Ready2 station measured 2026-12-21, in A/B/C order.
constexpr float kDefaultEmptyCm[] = {19.6f, 20.0f, 19.7f};
#else
constexpr float kDefaultEmptyCm[] = {SB_DEFAULT_EMPTY_CM, SB_DEFAULT_EMPTY_CM, SB_DEFAULT_EMPTY_CM};
#endif
// Distance at which a Compartment counts as 100 %. The HC-SR04 cannot measure below about 3 cm.
#ifndef SB_FULL_DISTANCE_CM
#define SB_FULL_DISTANCE_CM 5.0f
#endif
#define SB_ECHO_TIMEOUT_US 12000UL   // about 2 m; a Compartment is far shallower
#define SB_PING_INTERVAL_MS 60       // lets the previous echo die out
#define SB_FILL_CYCLE_PAUSE_MS 1000  // rest between rounds over the three sensors

// ---- LCD1602 on a PCF8574 backpack. The address is probed: 0x27 first, then 0x3F.
#define SB_LCD_COLUMNS 16
#define SB_LCD_ROWS 2

// ---- Buzzer is "fitted later" (wiring.md). Set to 0 to leave GPIO5 alone.
#ifndef SB_HAS_BUZZER
#define SB_HAS_BUZZER 1
#endif

#if SB_USB_CAL
#define SB_FIRMWARE_VERSION "devkit-0.1.0-usb-cal"
#else
#define SB_FIRMWARE_VERSION "devkit-0.1.0"
#endif
