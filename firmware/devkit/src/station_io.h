// The real board behind sb::SortIo: item sensor, UART to the camera board, servos,
// LCD, LEDs, buzzer, buttons and the three Fill level sensors. Sorting task only.
#pragma once

#include <Arduino.h>
#include <ESP32Servo.h>
#include <LiquidCrystal_I2C.h>
#include <Preferences.h>

#include "config.h"
#include "sb_fill.h"
#include "sb_frame.h"
#include "sb_sort.h"

class StationIo : public sb::SortIo {
 public:
  StationIo();

  // Sets up every pin and peripheral. Returns the boot count for the event IDs.
  uint32_t begin();

  // Housekeeping between controller steps. `idle` is SortController::idle():
  // Fill levels are measured only then, so never while a servo moves.
  void service(uint32_t nowMs, bool idle);

  // ---- sb::SortIo
  bool itemPresent() override;
  void sendClassify(const char* eventId) override;
  bool readFrame(sb::Frame& out) override;
  bool compartmentFull(sb::Label label) override;
  void panTo(sb::Label label) override;
  void panHome() override;
  void tilt(bool dump) override;
  void display(sb::Display what, sb::Label label) override;
  uint32_t unixTime() override;
  void report(const sb::SortEvent& event) override;

 private:
  float pingCm(uint8_t index);
  bool readingCm(uint8_t index, float& out);
  void sampleFill(uint32_t nowMs);
  void publishFill();
  void calibrate();
  void pingCameraBoard();
#if SB_USB_CAL
  void serviceUsb(bool idle);
#else
  void serviceButtons(uint32_t nowMs);
#endif
  void serviceOutputs(uint32_t nowMs);
  void draw(bool force);
  void writeLine(uint8_t row, const char* text, char* shown);

  Servo pan_;
  Servo tilt_;
  LiquidCrystal_I2C* lcd_;
  Preferences prefs_;
  sb::LineReader reader_;

  uint32_t bootCount_;
  float emptyCm_[sb::kLabelCount];
  bool calibrated_;
  sb::FillSnapshot fill_;        // this task's own copy: compartmentFull() needs no lock
  sb::MedianFilter median_;
  uint8_t sensor_;               // sensor being sampled
  uint32_t lastPingMs_;
  uint32_t cyclePauseUntilMs_;
  bool wasIdle_;

  sb::Display screen_;
  sb::Label screenLabel_;
  bool shownOnline_;
  uint32_t infoUntilMs_;         // button 2 info screen
  char line_[SB_LCD_ROWS][SB_LCD_COLUMNS + 1];

  uint32_t button1Since_;
  bool button1Handled_;
  bool button2Was_;
  uint8_t beepsLeft_;
  uint32_t beepToggleMs_;
  bool beepOn_;
};
