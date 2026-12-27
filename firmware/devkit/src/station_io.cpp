#include "station_io.h"

#include <Wire.h>
#include <time.h>

#include "shared.h"

namespace {

const int kPanDeg[sb::kLabelCount] = {SB_PAN_A_DEG, SB_PAN_B_DEG, SB_PAN_C_DEG};
const char kLetter[sb::kLabelCount] = {'A', 'B', 'C'};
// The LCD1602 is ASCII only: names without Vietnamese diacritics.
const char* const kName[sb::kLabelCount] = {"Huu co", "Tai che", "Ton du"};
const char* const kEmptyKey[sb::kLabelCount] = {"emptyA", "emptyB", "emptyC"};

// A clock before this date was never set by NTP (the ESP32 starts at 1970).
const time_t kClockSane = 1700000000;

bool i2cAnswers(uint8_t address) {
  Wire.beginTransmission(address);
  return Wire.endTransmission() == 0;
}

}  // namespace

StationIo::StationIo()
    : lcd_(nullptr), bootCount_(0), calibrated_(false), sensor_(0), lastPingMs_(0), cyclePauseUntilMs_(0),
      wasIdle_(false), screen_(sb::Display::Idle), screenLabel_(sb::Label::Organic), shownOnline_(false),
      infoUntilMs_(0), button1Since_(0), button1Handled_(false), button2Was_(false), beepsLeft_(0),
      beepToggleMs_(0), beepOn_(false) {
  for (uint8_t i = 0; i < sb::kLabelCount; ++i) {
    emptyCm_[i] = kDefaultEmptyCm[i];
    fill_.percent[i] = sb::kFillUnknown;
  }
  memset(line_, 0, sizeof(line_));
}

uint32_t StationIo::begin() {
  pinMode(pin::kItemSensor, INPUT_PULLUP);
#if SB_USB_CAL
  Serial.println("[io] D5 D27 D33 unused. Type CAL EMPTY + LF only with all bins empty.");
#else
  pinMode(pin::kButton1, INPUT_PULLUP);
  pinMode(pin::kButton2, INPUT_PULLUP);
#endif
  pinMode(pin::kAliveLed, OUTPUT);
  for (uint8_t i = 0; i < sb::kLabelCount; ++i) {
    pinMode(pin::kTrig[i], OUTPUT);
    digitalWrite(pin::kTrig[i], LOW);
    pinMode(pin::kEcho[i], INPUT);
    pinMode(pin::kLed[i], OUTPUT);
    digitalWrite(pin::kLed[i], LOW);
  }
#if SB_HAS_BUZZER
  pinMode(pin::kBuzzer, OUTPUT);
  digitalWrite(pin::kBuzzer, LOW);
#endif

  // Boot count and calibration live in NVS; nothing else is ever written to flash.
  prefs_.begin("smartbin", false);
  bootCount_ = prefs_.getUInt("boot", 0) + 1;
  prefs_.putUInt("boot", bootCount_);
  calibrated_ = true;
  for (uint8_t i = 0; i < sb::kLabelCount; ++i) {
    if (prefs_.isKey(kEmptyKey[i])) emptyCm_[i] = prefs_.getFloat(kEmptyKey[i], emptyCm_[i]);
    else calibrated_ = false;
  }

  Wire.begin(pin::kI2cSda, pin::kI2cScl);
  const uint8_t address = i2cAnswers(0x27) ? 0x27 : (i2cAnswers(0x3F) ? 0x3F : 0);
  if (address) {
    lcd_ = new LiquidCrystal_I2C(address, SB_LCD_COLUMNS, SB_LCD_ROWS);
    lcd_->init();
    lcd_->backlight();
    Serial.printf("[io] LCD at 0x%02X\n", address);
  } else {
    Serial.println("[io] no LCD at 0x27 or 0x3F: running without a display");
  }

  // Servos are powered from the 5 V rail, never from the board (ADR-0001, wiring.md W-4).
  pan_.setPeriodHertz(50);
  tilt_.setPeriodHertz(50);
  pan_.attach(pin::kServoPan, SB_SERVO_MIN_US, SB_SERVO_MAX_US);
  tilt_.attach(pin::kServoTilt, SB_SERVO_MIN_US, SB_SERVO_MAX_US);
  tilt_.write(SB_TILT_HOME_DEG);
  pan_.write(SB_PAN_HOME_DEG);

  Serial2.begin(sb::kUartBaud, SERIAL_8N1, pin::kCameraRx, pin::kCameraTx);
  pingCameraBoard();

  if (!calibrated_) {
    writeLine(0, "Chua hieu chuan", line_[0]);
#if SB_USB_CAL
    writeLine(1, "USB: CAL EMPTY", line_[1]);
#else
    writeLine(1, "Giu nut 1: 2s", line_[1]);
#endif
    delay(1500);
    Serial.println("[io] Using defaults for bins without calibration");
  }
  for (uint8_t i = 0; i < sb::kLabelCount; ++i) {
    Serial.printf("[io] empty %c: %.1f cm (%s)\n", kLetter[i], static_cast<double>(emptyCm_[i]),
                  prefs_.isKey(kEmptyKey[i]) ? "NVS" : "default");
  }
  draw(true);
  return bootCount_;
}

// Asks the camera board who it is. Only for the log: sorting works the same either way,
// and a camera board that boots slower than the DevKit simply does not answer yet.
void StationIo::pingCameraBoard() {
  char frame[sb::kFrameMax + 1];
  Serial2.write(reinterpret_cast<const uint8_t*>(frame), sb::encodePing(frame, sizeof(frame)));
  const uint32_t start = millis();
  sb::Frame answer;
  while (millis() - start < 500) {
    if (readFrame(answer) && answer.type == sb::FrameType::Pong) {
      Serial.printf("[io] camera board: protocol %u, model %s\n", answer.protocol, answer.text);
      if (answer.protocol != sb::kProtocolVersion) Serial.println("[io] WARNING: UART protocol versions differ");
      return;
    }
    delay(5);
  }
  Serial.println("[io] camera board did not answer the ping (yet)");
}

// ---- sb::SortIo

bool StationIo::itemPresent() {
  return digitalRead(pin::kItemSensor) == (SB_ITEM_ACTIVE_LOW ? LOW : HIGH);
}

void StationIo::sendClassify(const char* eventId) {
  char frame[sb::kFrameMax + 1];
  const size_t length = sb::encodeClassify(frame, sizeof(frame), eventId);
  Serial2.write(reinterpret_cast<const uint8_t*>(frame), length);
  Serial.printf("[sort] %s: classify\n", eventId);
}

bool StationIo::readFrame(sb::Frame& out) {
  while (Serial2.available() > 0) {
    if (reader_.feed(static_cast<char>(Serial2.read())) && sb::parseFrame(reader_.line(), reader_.length(), out)) {
      return true;
    }
  }
  return false;
}

bool StationIo::compartmentFull(sb::Label label) {
  return sb::isFull(fill_.percent[sb::labelIndex(label)]);
}

void StationIo::panTo(sb::Label label) { pan_.write(kPanDeg[sb::labelIndex(label)]); }
void StationIo::panHome() { pan_.write(SB_PAN_HOME_DEG); }
void StationIo::tilt(bool dump) { tilt_.write(dump ? SB_TILT_DUMP_DEG : SB_TILT_HOME_DEG); }

void StationIo::display(sb::Display what, sb::Label label) {
  screen_ = what;
  screenLabel_ = label;
  infoUntilMs_ = 0;
  if (what == sb::Display::RejectedFull || what == sb::Display::RejectedNoLabel) {
    beepsLeft_ = what == sb::Display::RejectedFull ? 3 : 2;
    beepOn_ = false;
    beepToggleMs_ = millis();
  }
  draw(true);
}

uint32_t StationIo::unixTime() {
  // Reading the clock is not network code: SNTP sets it from the network task.
  const time_t now = time(nullptr);
  return now > kClockSane ? static_cast<uint32_t>(now) : 0;
}

void StationIo::report(const sb::SortEvent& event) {
  {
    Locked guard;
    shared.events.push(event);
  }
  char json[160];
  sb::formatEventJson(json, sizeof(json), event);
  Serial.printf("[sort] %s\n", json);
}

// ---- Fill level

float StationIo::pingCm(uint8_t index) {
  digitalWrite(pin::kTrig[index], LOW);
  delayMicroseconds(2);
  digitalWrite(pin::kTrig[index], HIGH);
  delayMicroseconds(10);
  digitalWrite(pin::kTrig[index], LOW);
  const unsigned long echoUs = pulseIn(pin::kEcho[index], HIGH, SB_ECHO_TIMEOUT_US);
  const float cm = echoUs * 0.01715f;  // 343 m/s, there and back
  return (cm >= 2.0f && cm <= 200.0f) ? cm : 0.0f;
}

// One sample per call, sensors one after another, so the item sensor is polled in between.
void StationIo::sampleFill(uint32_t nowMs) {
  if (static_cast<int32_t>(nowMs - cyclePauseUntilMs_) < 0 || nowMs - lastPingMs_ < SB_PING_INTERVAL_MS) return;
  lastPingMs_ = nowMs;
  median_.add(pingCm(sensor_));
  if (!median_.complete()) return;

  float cm = 0;
  fill_.percent[sensor_] = median_.median(cm) ? sb::fillPercent(cm, emptyCm_[sensor_], SB_FULL_DISTANCE_CM)
                                              : sb::kFillUnknown;
  median_.reset();
  sensor_ = static_cast<uint8_t>((sensor_ + 1) % sb::kLabelCount);
  if (sensor_ == 0) {
    publishFill();
    cyclePauseUntilMs_ = nowMs + SB_FILL_CYCLE_PAUSE_MS;
  }
}

void StationIo::publishFill() {
  Locked guard;
  shared.fill = fill_;
  shared.fillReady = true;
}

// Median of five for the calibration, blocking: only requested while idle.
bool StationIo::readingCm(uint8_t index, float& out) {
  sb::MedianFilter filter;
  while (!filter.complete()) {
    filter.add(pingCm(index));
    delay(SB_PING_INTERVAL_MS);
  }
  return filter.median(out);
}

// Calibrate with all three Compartments empty: store the distance to each floor.
void StationIo::calibrate() {
  writeLine(0, "Hieu chuan...", line_[0]);
  writeLine(1, "Ngan phai trong", line_[1]);
  char summary[SB_LCD_COLUMNS + 1] = "";
  bool allOk = true;
  for (uint8_t i = 0; i < sb::kLabelCount; ++i) {
    float cm = 0;
    bool ok = readingCm(i, cm) && cm > SB_FULL_DISTANCE_CM + 2.0f;
    if (ok) {
      ok = prefs_.putFloat(kEmptyKey[i], cm) == sizeof(float);
      if (ok) emptyCm_[i] = cm;
    }
    allOk = allOk && ok;
    const size_t used = strlen(summary);
    if (ok) snprintf(summary + used, sizeof(summary) - used, "%c%-3d ", kLetter[i], static_cast<int>(cm + 0.5f));
    else snprintf(summary + used, sizeof(summary) - used, "%c--  ", kLetter[i]);
    Serial.printf("[io] calibrate %c: %s %.1f cm\n", kLetter[i], ok ? "stored" : "no reading, kept", static_cast<double>(emptyCm_[i]));
  }
  calibrated_ = calibrated_ || allOk;
  writeLine(0, allOk ? "Da luu (cm)" : "Loi cam bien", line_[0]);
  writeLine(1, summary, line_[1]);
  delay(2000);
  median_.reset();
  sensor_ = 0;
  draw(true);
}

// ---- Buttons, LEDs, buzzer, LCD

#if SB_USB_CAL
// Local USB only. Discard commands during a sort, including partial lines.
void StationIo::serviceUsb(bool idle) {
  static char cmd[16];
  static size_t used = 0;
  static bool drop = false;
  if (!idle && used) drop = true;
  for (int i = 0; i < 64 && Serial.available(); ++i) {
    const int ch = Serial.read();
    if (ch < 0) return;
    if (!idle) drop = true;
    if (ch == '\r') continue;
    if (ch == '\n') {
      cmd[used] = 0;
      const bool run = !drop && idle && strcmp(cmd, "CAL EMPTY") == 0 && !itemPresent();
      used = 0;
      drop = false;
      if (run) {
        calibrate();
        return;
      }
      Serial.println("[io] ignored: need idle, clear IR and CAL EMPTY");
    } else if (ch == 0 || used >= sizeof(cmd)-1) drop = true;
    else cmd[used++] = char(ch);
  }
}

#else
void StationIo::serviceButtons(uint32_t nowMs) {
  const bool one = digitalRead(pin::kButton1) == LOW;
  if (!one) {
    button1Since_ = 0;
    button1Handled_ = false;
  } else if (button1Since_ == 0) {
    button1Since_ = nowMs ? nowMs : 1;
  } else if (!button1Handled_ && nowMs - button1Since_ >= 2000) {
    button1Handled_ = true;
    calibrate();
  }

  const bool two = digitalRead(pin::kButton2) == LOW;
  if (two && !button2Was_) {
    infoUntilMs_ = nowMs + 4000;
    if (infoUntilMs_ == 0) infoUntilMs_ = 1;
    draw(true);
  }
  button2Was_ = two;
}

#endif
void StationIo::serviceOutputs(uint32_t nowMs) {
  digitalWrite(pin::kAliveLed, (nowMs / 500) % 2 ? HIGH : LOW);
  // A Compartment's LED is on while it is Full.
  for (uint8_t i = 0; i < sb::kLabelCount; ++i) digitalWrite(pin::kLed[i], sb::isFull(fill_.percent[i]) ? HIGH : LOW);

#if SB_HAS_BUZZER
  if ((beepsLeft_ > 0 || beepOn_) && static_cast<int32_t>(nowMs - beepToggleMs_) >= 0) {
    beepOn_ = !beepOn_;
    digitalWrite(pin::kBuzzer, beepOn_ ? HIGH : LOW);
    if (beepOn_) --beepsLeft_;
    beepToggleMs_ = nowMs + 150;
  }
#endif

  if (infoUntilMs_ != 0 && static_cast<int32_t>(nowMs - infoUntilMs_) >= 0) {
    infoUntilMs_ = 0;
    draw(true);
  }
}

void StationIo::writeLine(uint8_t row, const char* text, char* shown) {
  char padded[SB_LCD_COLUMNS + 1];
  snprintf(padded, sizeof(padded), "%-*.*s", SB_LCD_COLUMNS, SB_LCD_COLUMNS, text);
  if (strcmp(padded, shown) == 0) return;  // unchanged: spare the I2C bus
  strcpy(shown, padded);
  if (!lcd_) return;
  lcd_->setCursor(0, row);
  lcd_->print(padded);
}

// Screens of docs/architecture/station-design.md ("LCD1602"). '*' top right = offline.
void StationIo::draw(bool force) {
  bool online;
  char ip[sizeof(shared.ip)];
  {
    Locked guard;
    online = shared.online;
    memcpy(ip, shared.ip, sizeof(ip));
  }
  if (!force && online == shownOnline_ && screen_ != sb::Display::Idle) return;
  shownOnline_ = online;

  char top[48];
  char bottom[48];
  const char* name = kName[sb::labelIndex(screenLabel_)];
  if (infoUntilMs_ != 0) {
    snprintf(top, sizeof(top), "%.9s #%lu", SB_STATION_ID, static_cast<unsigned long>(bootCount_));
    snprintf(bottom, sizeof(bottom), "%s", ip[0] ? ip : "Chua co mang");
  } else {
    switch (screen_) {
      case sb::Display::Classifying:
        snprintf(top, sizeof(top), "Dang nhan dien");
        snprintf(bottom, sizeof(bottom), "...");
        break;
      case sb::Display::Sorted:
        snprintf(top, sizeof(top), "-> %s", name);
        snprintf(bottom, sizeof(bottom), "Cam on!");
        break;
      case sb::Display::RejectedFull:
        snprintf(top, sizeof(top), "Ngan %s day", name);
        snprintf(bottom, sizeof(bottom), "Lay rac ra");
        break;
      case sb::Display::RejectedNoLabel:
        snprintf(top, sizeof(top), "Loi nhan dien");
        snprintf(bottom, sizeof(bottom), "Lay rac ra");
        break;
      case sb::Display::Idle:
      default: {
        snprintf(top, sizeof(top), "Moi bo rac");
        char level[sb::kLabelCount][8];
        for (uint8_t i = 0; i < sb::kLabelCount; ++i) {
          if (fill_.percent[i] < 0) snprintf(level[i], sizeof(level[i]), "--");
          else snprintf(level[i], sizeof(level[i]), "%d", static_cast<int>(fill_.percent[i]));
        }
        snprintf(bottom, sizeof(bottom), "A%s B%s C%s%%", level[0], level[1], level[2]);
        break;
      }
    }
  }
  // Pad the top line and put the offline mark in the last column.
  char padded[SB_LCD_COLUMNS + 1];
  snprintf(padded, sizeof(padded), "%-*.*s", SB_LCD_COLUMNS, SB_LCD_COLUMNS, top);
  if (!online) padded[SB_LCD_COLUMNS - 1] = '*';
  writeLine(0, padded, line_[0]);
  writeLine(1, bottom, line_[1]);
}

void StationIo::service(uint32_t nowMs, bool idle) {
  if (idle) {
    if (!wasIdle_) {  // a Sort event just ended: start the round again from the first sensor
      median_.reset();
      sensor_ = 0;
      cyclePauseUntilMs_ = nowMs;
    }
    sampleFill(nowMs);
  }
#if SB_USB_CAL
  serviceUsb(idle);
#else
  if (idle) serviceButtons(nowMs);
#endif
  wasIdle_ = idle;
  serviceOutputs(nowMs);
  draw(false);
}
