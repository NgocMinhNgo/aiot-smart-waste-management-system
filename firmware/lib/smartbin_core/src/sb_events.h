// Finished Sort events: the record, its MQTT payload and the offline buffer.
// Payload format: docs/contracts/mqtt.md.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "sb_frame.h"
#include "sb_labels.h"

namespace sb {

enum class Outcome : uint8_t { Sorted, Rejected };
enum class Reason : uint8_t { None, Full, NoLabel };

struct SortEvent {
  char eventId[kEventIdMax + 1];
  bool hasLabel;                // false with Reason::NoLabel
  Label label;
  uint16_t confidencePermille;  // 0..1000
  Outcome outcome;
  Reason reason;                // None when Sorted
  uint32_t ts;                  // Unix seconds; 0 = the clock was never synced, omitted from the payload
};

// "<bootCount>-<seq>": unique per Station, including across reboots.
void makeEventId(char* out, size_t capacity, uint32_t bootCount, uint32_t sequence);

// Writes the `event` payload and returns its length, or 0 when it does not fit.
size_t formatEventJson(char* out, size_t capacity, const SortEvent& event);

// Finished events waiting for the network: 50 in RAM, the oldest is dropped when full.
// Not thread-safe: the firmware guards it with a mutex.
class EventBuffer {
 public:
  static const size_t kCapacity = 50;

  EventBuffer() : head_(0), count_(0), nextTicket_(1), dropped_(0) {}

  void push(const SortEvent& event);

  // Copies the oldest event. `ticket` names that exact entry for pop().
  bool peek(SortEvent& out, uint32_t& ticket) const;

  // Removes the oldest event only if it is still the one peek() returned. A publish
  // can take seconds; if the buffer overflowed meanwhile, the entry is already gone
  // and the one now in front must not be thrown away unsent.
  bool pop(uint32_t ticket);

  size_t size() const { return count_; }
  uint32_t dropped() const { return dropped_; }

 private:
  SortEvent items_[kCapacity];
  uint32_t tickets_[kCapacity];
  size_t head_;
  size_t count_;
  uint32_t nextTicket_;
  uint32_t dropped_;
};

}  // namespace sb
