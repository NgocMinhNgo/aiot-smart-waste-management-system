#include "sb_frame.h"

#include <stdio.h>
#include <string.h>

namespace sb {

namespace {

bool isAlnum(char c) {
  return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

int hexValue(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;  // uppercase only, as the contract says
  return -1;
}

// Decimal digits only, at most 10 of them, value <= limit.
bool parseNumber(const char* text, size_t length, uint32_t limit, uint32_t& out) {
  if (length == 0 || length > 10) return false;
  uint64_t value = 0;
  for (size_t i = 0; i < length; ++i) {
    if (text[i] < '0' || text[i] > '9') return false;
    value = value * 10 + static_cast<uint64_t>(text[i] - '0');
  }
  if (value > limit) return false;
  out = static_cast<uint32_t>(value);
  return true;
}

// Wraps `body` (already formatted in out + 1) into "$body*HH\n".
size_t finish(char* out, size_t capacity, int bodyLength) {
  if (bodyLength <= 0) return 0;
  const size_t body = static_cast<size_t>(bodyLength);
  const size_t total = body + 5;  // '$' + body + '*' + 2 hex + '\n'
  if (total > kFrameMax || total + 1 > capacity) return 0;
  out[0] = '$';
  static const char kHex[] = "0123456789ABCDEF";
  const uint8_t sum = frameChecksum(out + 1, body);
  out[1 + body] = '*';
  out[2 + body] = kHex[sum >> 4];
  out[3 + body] = kHex[sum & 0x0F];
  out[4 + body] = '\n';
  out[5 + body] = '\0';
  return total;
}

struct Field {
  const char* text;
  size_t length;
};

}  // namespace

bool validEventId(const char* text, size_t length) {
  if (length == 0 || length > kEventIdMax) return false;
  for (size_t i = 0; i < length; ++i) {
    if (!isAlnum(text[i]) && text[i] != '-') return false;
  }
  return true;
}

bool validText(const char* text, size_t length) {
  if (length == 0 || length > kTextMax) return false;
  for (size_t i = 0; i < length; ++i) {
    const char c = text[i];
    if (!isAlnum(c) && c != '_' && c != '.' && c != ':' && c != '@' && c != '+' && c != '-') return false;
  }
  return true;
}

uint8_t frameChecksum(const char* body, size_t length) {
  uint8_t sum = 0;
  for (size_t i = 0; i < length; ++i) sum ^= static_cast<uint8_t>(body[i]);
  return sum;
}

size_t encodeClassify(char* out, size_t capacity, const char* eventId) {
  if (capacity < 8 || !validEventId(eventId, strlen(eventId))) return 0;
  return finish(out, capacity, snprintf(out + 1, capacity - 1, "CLS,%s", eventId));
}

size_t encodeResult(char* out, size_t capacity, const char* eventId, Label label,
                    uint16_t confidencePermille, uint32_t elapsedMs) {
  if (capacity < 8 || !validEventId(eventId, strlen(eventId)) || labelIndex(label) >= kLabelCount ||
      confidencePermille > 1000) {
    return 0;
  }
  const int length = snprintf(out + 1, capacity - 1, "RES,%s,%s,%u,%lu", eventId, labelName(label),
                              static_cast<unsigned>(confidencePermille), static_cast<unsigned long>(elapsedMs));
  if (length < 0 || static_cast<size_t>(length) >= capacity - 1) return 0;
  return finish(out, capacity, length);
}

size_t encodeError(char* out, size_t capacity, const char* eventId, const char* code) {
  if (capacity < 8 || !validEventId(eventId, strlen(eventId)) || !validText(code, strlen(code))) return 0;
  const int length = snprintf(out + 1, capacity - 1, "ERR,%s,%s", eventId, code);
  if (length < 0 || static_cast<size_t>(length) >= capacity - 1) return 0;
  return finish(out, capacity, length);
}

size_t encodePing(char* out, size_t capacity) {
  if (capacity < 9) return 0;
  return finish(out, capacity, snprintf(out + 1, capacity - 1, "PNG"));
}

size_t encodePong(char* out, size_t capacity, const char* modelVersion) {
  if (capacity < 8 || !validText(modelVersion, strlen(modelVersion))) return 0;
  const int length = snprintf(out + 1, capacity - 1, "PON,%u,%s", static_cast<unsigned>(kProtocolVersion), modelVersion);
  if (length < 0 || static_cast<size_t>(length) >= capacity - 1) return 0;
  return finish(out, capacity, length);
}

bool parseFrame(const char* line, size_t length, Frame& out) {
  if (length > 0 && line[length - 1] == '\r') --length;
  // Shortest frame is "$PNG*59". The '\n' is not part of `line` but counts towards the limit.
  if (length < 7 || length + 1 > kFrameMax || line[0] != '$' || line[length - 3] != '*') return false;
  const char* body = line + 1;
  const size_t bodyLength = length - 4;
  const int high = hexValue(line[length - 2]);
  const int low = hexValue(line[length - 1]);
  if (high < 0 || low < 0 || frameChecksum(body, bodyLength) != static_cast<uint8_t>(high * 16 + low)) return false;

  // Split on commas. No frame has more than five fields.
  Field fields[6];
  size_t count = 0;
  size_t start = 0;
  for (size_t i = 0; i <= bodyLength; ++i) {
    if (i == bodyLength || body[i] == ',') {
      if (count == 6) return false;
      fields[count].text = body + start;
      fields[count].length = i - start;
      ++count;
      start = i + 1;
    }
  }
  if (fields[0].length != 3) return false;
  const char* type = fields[0].text;

  memset(&out, 0, sizeof(out));
  const bool hasEvent = memcmp(type, "CLS", 3) == 0 || memcmp(type, "RES", 3) == 0 || memcmp(type, "ERR", 3) == 0;
  if (hasEvent) {
    if (count < 2 || !validEventId(fields[1].text, fields[1].length)) return false;
    memcpy(out.eventId, fields[1].text, fields[1].length);
  }

  if (memcmp(type, "CLS", 3) == 0) {
    out.type = FrameType::Classify;
    return count == 2;
  }
  if (memcmp(type, "RES", 3) == 0) {
    uint32_t confidence = 0;
    if (count != 5 || !labelFromName(fields[2].text, fields[2].length, out.label) ||
        !parseNumber(fields[3].text, fields[3].length, 1000, confidence) ||
        !parseNumber(fields[4].text, fields[4].length, 0xFFFFFFFFu, out.elapsedMs)) {
      return false;
    }
    out.type = FrameType::Result;
    out.confidencePermille = static_cast<uint16_t>(confidence);
    return true;
  }
  if (memcmp(type, "ERR", 3) == 0) {
    if (count != 3 || !validText(fields[2].text, fields[2].length)) return false;
    out.type = FrameType::Error;
    memcpy(out.text, fields[2].text, fields[2].length);
    return true;
  }
  if (memcmp(type, "PNG", 3) == 0) {
    out.type = FrameType::Ping;
    return count == 1;
  }
  if (memcmp(type, "PON", 3) == 0) {
    uint32_t protocol = 0;
    if (count != 3 || !parseNumber(fields[1].text, fields[1].length, 255, protocol) ||
        !validText(fields[2].text, fields[2].length)) {
      return false;
    }
    out.type = FrameType::Pong;
    out.protocol = static_cast<uint8_t>(protocol);
    memcpy(out.text, fields[2].text, fields[2].length);
    return true;
  }
  return false;
}

bool LineReader::feed(char byte) {
  if (byte == '$') {  // always a new frame, even in the middle of another one
    buffer_[0] = '$';
    used_ = 1;
    synced_ = true;
    return false;
  }
  if (!synced_) return false;
  if (byte == '\n') {
    buffer_[used_] = '\0';
    ready_ = used_;
    synced_ = false;
    used_ = 0;
    return true;
  }
  if (byte == '\r') return false;
  if (used_ + 1 >= kFrameMax) {  // would not fit once the '\n' arrives: drop it
    synced_ = false;
    used_ = 0;
    return false;
  }
  buffer_[used_++] = byte;
  return false;
}

}  // namespace sb
