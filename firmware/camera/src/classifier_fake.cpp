// Fake camera board (docs/hardware/build-plan.md, step 4): answers every classify
// request with a random Label in the real message format, so the DevKit can run
// complete Sort events, Full -> Rejected and the 2 s timeout before the model exists.
#ifdef SB_CAMERA_MODE_FAKE

#include <Arduino.h>

#include "classifier.h"
#include "config.h"

namespace {
uint32_t requests = 0;
}

void classifierBegin() {
  Serial.printf("[fake] random Labels, %d ms per request, silent every %d requests (0 = never)\n",
                SB_FAKE_DELAY_MS, SB_FAKE_DROP_EVERY);
}

void classifierIdle() {}

Classification classify(const char* eventId) {
  (void)eventId;
  Classification result = {Classification::kOk, sb::Label::Organic, 0, nullptr};
  ++requests;
  if (SB_FAKE_DROP_EVERY > 0 && requests % SB_FAKE_DROP_EVERY == 0) {
    result.status = Classification::kSilent;
    return result;
  }
  delay(SB_FAKE_DELAY_MS);
  result.label = sb::labelAt(static_cast<uint8_t>(esp_random() % sb::kLabelCount));
  result.confidencePermille = static_cast<uint16_t>(600 + esp_random() % 400);
  return result;
}

const char* classifierVersion() { return "fake"; }

#endif  // SB_CAMERA_MODE_FAKE
