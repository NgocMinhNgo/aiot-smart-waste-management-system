// UART frames between the DevKit and the camera board: docs/contracts/uart.md.
//
//   $<TYPE>[,<field>...]*<HH>\n      HH = XOR of the bytes between '$' and '*'
//
// The Python twin is tools/uart/smartbin_uart.py; both are tested on the same frames.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "sb_labels.h"

namespace sb {

static const uint8_t kProtocolVersion = 1;
static const uint32_t kUartBaud = 115200;
static const size_t kFrameMax = 96;     // bytes, including '$', "*HH" and '\n'
static const size_t kEventIdMax = 23;
static const size_t kTextMax = 39;      // error code, model version

enum class FrameType : uint8_t { Classify, Result, Error, Ping, Pong };

struct Frame {
  FrameType type;
  char eventId[kEventIdMax + 1];    // Classify, Result, Error
  Label label;                      // Result
  uint16_t confidencePermille;      // Result: 0..1000
  uint32_t elapsedMs;               // Result
  char text[kTextMax + 1];          // Error: code. Pong: model version
  uint8_t protocol;                 // Pong
};

// 1..23 characters from 0-9 A-Z a-z '-'.
bool validEventId(const char* text, size_t length);
// 1..39 characters from 0-9 A-Z a-z _ . : @ + -
bool validText(const char* text, size_t length);

uint8_t frameChecksum(const char* body, size_t length);

// Encoders write a complete frame ending in '\n' plus a NUL, and return its length
// without the NUL. They return 0 when a field is invalid or the buffer is too small.
size_t encodeClassify(char* out, size_t capacity, const char* eventId);
size_t encodeResult(char* out, size_t capacity, const char* eventId, Label label,
                    uint16_t confidencePermille, uint32_t elapsedMs);
size_t encodeError(char* out, size_t capacity, const char* eventId, const char* code);
size_t encodePing(char* out, size_t capacity);
size_t encodePong(char* out, size_t capacity, const char* modelVersion);

// `line` is one frame without its '\n'. Returns false for anything the contract says to drop.
bool parseFrame(const char* line, size_t length, Frame& out);

// Reassembles frames from received bytes: starts again on every '$', drops overlong input.
class LineReader {
 public:
  LineReader() : used_(0), ready_(0), synced_(false) {}

  // Feed one byte. Returns true when line()/length() hold a complete frame;
  // they stay valid until the next call to feed().
  bool feed(char byte);
  const char* line() const { return buffer_; }
  size_t length() const { return ready_; }

 private:
  char buffer_[kFrameMax + 1];
  size_t used_;
  size_t ready_;
  bool synced_;
};

}  // namespace sb
