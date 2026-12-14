#include "sb_fill.h"

#include <stdio.h>

namespace sb {

int8_t fillPercent(float distanceCm, float emptyCm, float fullCm) {
  if (!(distanceCm > 0.0f) || !(fullCm > 0.0f) || !(emptyCm > fullCm)) return kFillUnknown;
  const float share = (emptyCm - distanceCm) / (emptyCm - fullCm);
  if (share <= 0.0f) return 0;      // a little deeper than the calibrated floor: still empty
  if (share >= 1.0f) return 100;
  return static_cast<int8_t>(share * 100.0f + 0.5f);
}

void MedianFilter::add(float distanceCm) {
  if (taken_ >= kSamples) return;
  ++taken_;
  if (!(distanceCm > 0.0f)) return;
  // Insertion sort keeps values_[0..valid_) ascending.
  uint8_t slot = valid_;
  while (slot > 0 && values_[slot - 1] > distanceCm) {
    values_[slot] = values_[slot - 1];
    --slot;
  }
  values_[slot] = distanceCm;
  ++valid_;
}

bool MedianFilter::median(float& out) const {
  if (valid_ < kMinValid) return false;
  // With an even count take the lower middle: a real sample, never an average of two.
  out = values_[(valid_ - 1) / 2];
  return true;
}

bool FillReporter::shouldSend(const FillSnapshot& current) const {
  if (pending_) return true;
  for (uint8_t i = 0; i < kLabelCount; ++i) {
    const int8_t now = current.percent[i];
    const int8_t sent = last_.percent[i];
    if ((now == kFillUnknown) != (sent == kFillUnknown)) return true;
    if (now == kFillUnknown) continue;
    // Crossing the Full threshold changes what the Station does with the next Item:
    // report it even when the level moved by less than 5 points (87 -> 90).
    if (isFull(now) != isFull(sent)) return true;
    const int delta = now > sent ? now - sent : sent - now;
    if (delta >= kFillReportDelta) return true;
  }
  return false;
}

size_t formatFillJson(char* out, size_t capacity, const FillSnapshot& fill, uint32_t ts) {
  if (capacity == 0) return 0;
  char value[kLabelCount][8];
  for (uint8_t i = 0; i < kLabelCount; ++i) {
    const int8_t percent = fill.percent[i];
    if (percent < 0 || percent > 100) snprintf(value[i], sizeof(value[i]), "null");
    else snprintf(value[i], sizeof(value[i]), "%d", static_cast<int>(percent));
  }
  int written;
  if (ts != 0) {
    written = snprintf(out, capacity, "{\"organic\":%s,\"recyclable\":%s,\"non_recyclable\":%s,\"ts\":%lu}",
                       value[0], value[1], value[2], static_cast<unsigned long>(ts));
  } else {
    written = snprintf(out, capacity, "{\"organic\":%s,\"recyclable\":%s,\"non_recyclable\":%s}",
                       value[0], value[1], value[2]);
  }
  if (written < 0 || static_cast<size_t>(written) >= capacity) {
    out[0] = '\0';
    return 0;
  }
  return static_cast<size_t>(written);
}

}  // namespace sb
