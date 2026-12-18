// MQTT `event` payload and the offline buffer (docs/contracts/mqtt.md).
#include <string.h>

#include "sb_events.h"
#include "test.h"

using namespace sb;

static SortEvent make(const char* eventId, Outcome outcome, Reason reason, bool hasLabel, Label label,
                      uint16_t permille, uint32_t ts) {
  SortEvent event;
  memset(&event, 0, sizeof(event));
  strncpy(event.eventId, eventId, sizeof(event.eventId) - 1);
  event.outcome = outcome;
  event.reason = reason;
  event.hasLabel = hasLabel;
  event.label = label;
  event.confidencePermille = permille;
  event.ts = ts;
  return event;
}

TEST(event_id_is_boot_count_dash_sequence) {
  char id[kEventIdMax + 1];
  makeEventId(id, sizeof(id), 17, 42);
  CHECK_STR(id, "17-42");
  makeEventId(id, sizeof(id), 4294967295u, 4294967295u);
  CHECK_STR(id, "4294967295-4294967295");
  CHECK(validEventId(id, strlen(id)));  // the longest ID still fits a UART frame
}

// backend/test/contract.test.js validates these exact strings.
TEST(event_json_matches_the_contract) {
  char json[160];
  size_t length = formatEventJson(json, sizeof(json),
      make("17-42", Outcome::Rejected, Reason::Full, true, Label::Recyclable, 870, 1765263600u));
  CHECK_STR(json, "{\"eventId\":\"17-42\",\"label\":\"recyclable\",\"confidence\":0.870,\"outcome\":\"rejected\",\"reason\":\"full\",\"ts\":1765263600}");
  CHECK_EQ(length, strlen(json));

  formatEventJson(json, sizeof(json), make("17-43", Outcome::Sorted, Reason::None, true, Label::Organic, 1000, 0));
  CHECK_STR(json, "{\"eventId\":\"17-43\",\"label\":\"organic\",\"confidence\":1.000,\"outcome\":\"sorted\"}");

  // no_label: label and confidence are omitted even if the struct still holds some.
  formatEventJson(json, sizeof(json), make("17-44", Outcome::Rejected, Reason::NoLabel, false, Label::Recyclable, 500, 1765263600u));
  CHECK_STR(json, "{\"eventId\":\"17-44\",\"outcome\":\"rejected\",\"reason\":\"no_label\",\"ts\":1765263600}");

  formatEventJson(json, sizeof(json),
      make("4294967295-4294967295", Outcome::Sorted, Reason::None, true, Label::NonRecyclable, 5, 1765263600u));
  CHECK_STR(json, "{\"eventId\":\"4294967295-4294967295\",\"label\":\"non_recyclable\",\"confidence\":0.005,\"outcome\":\"sorted\",\"ts\":1765263600}");
}

TEST(event_json_reports_a_buffer_that_is_too_small) {
  const SortEvent event = make("17-42", Outcome::Rejected, Reason::Full, true, Label::Recyclable, 870, 1765263600u);
  char big[160];
  const size_t needed = formatEventJson(big, sizeof(big), event);
  char exact[160];
  CHECK_EQ(formatEventJson(exact, needed + 1, event), needed);
  CHECK_EQ(formatEventJson(exact, needed, event), 0);
  CHECK_STR(exact, "");
  CHECK_EQ(formatEventJson(exact, 1, event), 0);
}

static SortEvent numbered(int n) {
  char id[kEventIdMax + 1];
  makeEventId(id, sizeof(id), 1, static_cast<uint32_t>(n));
  return make(id, Outcome::Sorted, Reason::None, true, Label::Organic, 900, 0);
}

TEST(buffer_is_first_in_first_out) {
  EventBuffer buffer;
  SortEvent event;
  uint32_t ticket = 0;
  CHECK(!buffer.peek(event, ticket));
  CHECK(!buffer.pop(0));
  for (int n = 1; n <= 3; ++n) buffer.push(numbered(n));
  CHECK_EQ(buffer.size(), 3);
  for (int n = 1; n <= 3; ++n) {
    CHECK(buffer.peek(event, ticket));
    CHECK_STR(event.eventId, numbered(n).eventId);
    CHECK(buffer.pop(ticket));
  }
  CHECK_EQ(buffer.size(), 0);
  CHECK_EQ(buffer.dropped(), 0);
}

TEST(buffer_keeps_the_newest_fifty) {
  EventBuffer buffer;
  for (int n = 1; n <= 57; ++n) buffer.push(numbered(n));
  CHECK_EQ(buffer.size(), 50);
  CHECK_EQ(buffer.dropped(), 7);
  SortEvent event;
  uint32_t ticket = 0;
  for (int n = 8; n <= 57; ++n) {
    CHECK(buffer.peek(event, ticket));
    CHECK_STR(event.eventId, numbered(n).eventId);
    CHECK(buffer.pop(ticket));
  }
  CHECK_EQ(buffer.size(), 0);
}

// The network task peeks, spends seconds publishing, then pops. If the sorting task
// overflowed the buffer meanwhile, the peeked entry is gone and the new front must stay.
TEST(pop_does_not_discard_an_unsent_event_after_overflow) {
  EventBuffer buffer;
  for (int n = 1; n <= 50; ++n) buffer.push(numbered(n));
  SortEvent event;
  uint32_t ticket = 0;
  CHECK(buffer.peek(event, ticket));
  CHECK_STR(event.eventId, "1-1");
  buffer.push(numbered(51));           // drops 1-1 while it is being published
  CHECK(!buffer.pop(ticket));          // stale ticket: nothing removed
  CHECK_EQ(buffer.size(), 50);
  CHECK(buffer.peek(event, ticket));
  CHECK_STR(event.eventId, "1-2");     // still there to be sent
  CHECK(buffer.pop(ticket));
  CHECK(!buffer.pop(ticket));          // popping twice with one ticket removes one entry
  CHECK_EQ(buffer.size(), 49);
}
