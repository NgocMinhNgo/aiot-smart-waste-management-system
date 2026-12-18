#include "sb_labels.h"

#include <string.h>

namespace sb {

static const char* const kNames[kLabelCount] = {"organic", "recyclable", "non_recyclable"};

const char* labelName(Label label) {
  const uint8_t index = labelIndex(label);
  return index < kLabelCount ? kNames[index] : "";
}

bool labelFromName(const char* text, size_t length, Label& out) {
  for (uint8_t index = 0; index < kLabelCount; ++index) {
    if (strlen(kNames[index]) == length && memcmp(kNames[index], text, length) == 0) {
      out = labelAt(index);
      return true;
    }
  }
  return false;
}

}  // namespace sb
