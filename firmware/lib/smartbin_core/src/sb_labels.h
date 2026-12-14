// The three Labels (GLOSSARY.md). Their order is the model's output order and the
// Compartment order A, B, C; it must not change.
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace sb {

enum class Label : uint8_t { Organic = 0, Recyclable = 1, NonRecyclable = 2 };

static const uint8_t kLabelCount = 3;

inline uint8_t labelIndex(Label label) { return static_cast<uint8_t>(label); }
inline Label labelAt(uint8_t index) { return static_cast<Label>(index); }

// Name on the wire (UART and MQTT): "organic", "recyclable", "non_recyclable".
const char* labelName(Label label);

// `text` does not need a terminating NUL. Returns false for anything but the three names.
bool labelFromName(const char* text, size_t length, Label& out);

}  // namespace sb
