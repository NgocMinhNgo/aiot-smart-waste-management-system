// Fill level (GLOSSARY.md): percentage of a Compartment's usable depth, Full at 90 %.
// Sending rule and payload: docs/contracts/mqtt.md.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "sb_labels.h"

namespace sb {

static const int8_t kFillUnknown = -1;    // the sensor gave no valid reading: `null` in the payload
static const int8_t kFullThreshold = 90;
static const int8_t kFillReportDelta = 5;

struct FillSnapshot {
  int8_t percent[kLabelCount];  // 0..100, or kFillUnknown; index = Label
};

inline bool isFull(int8_t percent) { return percent >= kFullThreshold; }

// The sensor looks down from the top of the Compartment.
//   distanceCm  measured distance to the waste surface (<= 0 means no echo)
//   emptyCm     distance to the floor of the empty Compartment (button 1 calibration)
//   fullCm      distance at which the Compartment counts as 100 % (sensor blind zone plus margin)
int8_t fillPercent(float distanceCm, float emptyCm, float fullCm);

// "Each reading is the median of 5 samples." Samples with no echo are skipped;
// with fewer than three valid samples there is no reading.
class MedianFilter {
 public:
  static const uint8_t kSamples = 5;
  static const uint8_t kMinValid = 3;

  MedianFilter() : taken_(0), valid_(0) {}

  void reset() { taken_ = 0; valid_ = 0; }
  void add(float distanceCm);               // <= 0 for "no echo"
  bool complete() const { return taken_ >= kSamples; }
  bool median(float& out) const;            // false when there is no reading

 private:
  float values_[kSamples];
  uint8_t taken_;
  uint8_t valid_;
};

// Decides when a `fill` message is due: once after every (re)connect, then only when a
// Compartment moved 5 points or more from the last value SENT, changed to or from null,
// or became or stopped being Full (so the dashboard never shows 87 % for a Compartment
// that already rejects Items).
class FillReporter {
 public:
  FillReporter() : pending_(true) { last_.percent[0] = last_.percent[1] = last_.percent[2] = kFillUnknown; }

  void onConnect() { pending_ = true; }
  bool shouldSend(const FillSnapshot& current) const;
  void markSent(const FillSnapshot& sent) { last_ = sent; pending_ = false; }

 private:
  FillSnapshot last_;
  bool pending_;
};

// Writes the `fill` payload and returns its length, or 0 when it does not fit. ts == 0 omits "ts".
size_t formatFillJson(char* out, size_t capacity, const FillSnapshot& fill, uint32_t ts);

}  // namespace sb
