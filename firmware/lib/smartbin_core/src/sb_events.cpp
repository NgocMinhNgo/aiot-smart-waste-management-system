#include "sb_events.h"

#include <stdarg.h>
#include <stdio.h>

namespace sb {

namespace {

#if defined(__GNUC__)
#define SB_PRINTF_LIKE __attribute__((format(printf, 4, 5)))
#else
#define SB_PRINTF_LIKE
#endif

// Appends formatted text at out[used]. Once something does not fit it returns false
// and writes nothing more, so a payload is either complete or reported as too long.
bool append(char* out, size_t capacity, size_t& used, const char* format, ...) SB_PRINTF_LIKE;

bool append(char* out, size_t capacity, size_t& used, const char* format, ...) {
  if (used >= capacity) return false;
  const size_t room = capacity - used;
  va_list arguments;
  va_start(arguments, format);
  const int written = vsnprintf(out + used, room, format, arguments);
  va_end(arguments);
  if (written < 0 || static_cast<size_t>(written) >= room) {
    used = capacity;
    return false;
  }
  used += static_cast<size_t>(written);
  return true;
}

}  // namespace

void makeEventId(char* out, size_t capacity, uint32_t bootCount, uint32_t sequence) {
  snprintf(out, capacity, "%lu-%lu", static_cast<unsigned long>(bootCount), static_cast<unsigned long>(sequence));
}

size_t formatEventJson(char* out, size_t capacity, const SortEvent& event) {
  if (capacity == 0) return 0;
  size_t used = 0;
  bool ok = append(out, capacity, used, "{\"eventId\":\"%s\"", event.eventId);
  if (event.hasLabel) {
    const unsigned permille = event.confidencePermille > 1000 ? 1000u : event.confidencePermille;
    ok = ok && append(out, capacity, used, ",\"label\":\"%s\",\"confidence\":%u.%03u", labelName(event.label),
                      permille / 1000, permille % 1000);
  }
  ok = ok && append(out, capacity, used, ",\"outcome\":\"%s\"", event.outcome == Outcome::Sorted ? "sorted" : "rejected");
  if (event.outcome == Outcome::Rejected) {
    ok = ok && append(out, capacity, used, ",\"reason\":\"%s\"", event.reason == Reason::Full ? "full" : "no_label");
  }
  if (event.ts != 0) ok = ok && append(out, capacity, used, ",\"ts\":%lu", static_cast<unsigned long>(event.ts));
  ok = ok && append(out, capacity, used, "}");

  if (!ok) {
    out[0] = '\0';
    return 0;
  }
  return used;
}

void EventBuffer::push(const SortEvent& event) {
  if (count_ == kCapacity) {  // full: the oldest makes room
    head_ = (head_ + 1) % kCapacity;
    --count_;
    ++dropped_;
  }
  const size_t slot = (head_ + count_) % kCapacity;
  items_[slot] = event;
  tickets_[slot] = nextTicket_++;
  ++count_;
}

bool EventBuffer::peek(SortEvent& out, uint32_t& ticket) const {
  if (count_ == 0) return false;
  out = items_[head_];
  ticket = tickets_[head_];
  return true;
}

bool EventBuffer::pop(uint32_t ticket) {
  if (count_ == 0 || tickets_[head_] != ticket) return false;
  head_ = (head_ + 1) % kCapacity;
  --count_;
  return true;
}

}  // namespace sb
