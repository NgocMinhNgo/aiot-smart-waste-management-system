// Fill level: percentage, median of 5, Full at 90 %, and when a `fill` message is due.
#include "sb_fill.h"
#include "test.h"

using namespace sb;

static FillSnapshot snapshot(int a, int b, int c) {
  FillSnapshot fill;
  fill.percent[0] = static_cast<int8_t>(a);
  fill.percent[1] = static_cast<int8_t>(b);
  fill.percent[2] = static_cast<int8_t>(c);
  return fill;
}

TEST(ready2_measured_compartments) {
  const float empty[] = {19.6f, 20.0f, 19.7f};
  for (float floor : empty) {
    CHECK_EQ(fillPercent(floor, floor, 5.0f), 0);
    CHECK_EQ(fillPercent((floor + 5.0f) / 2, floor, 5.0f), 50);
    CHECK_EQ(fillPercent(5.0f, floor, 5.0f), 100);
    CHECK_EQ(fillPercent(0.0f, floor, 5.0f), kFillUnknown);
  }
}

TEST(fill_percent_of_usable_depth) {
  // Sensor 30 cm above the floor; the Compartment counts as 100 % at 5 cm.
  CHECK_EQ(fillPercent(30.0f, 30.0f, 5.0f), 0);
  CHECK_EQ(fillPercent(17.5f, 30.0f, 5.0f), 50);
  CHECK_EQ(fillPercent(7.5f, 30.0f, 5.0f), 90);
  CHECK_EQ(fillPercent(5.0f, 30.0f, 5.0f), 100);
  CHECK_EQ(fillPercent(3.0f, 30.0f, 5.0f), 100);   // closer than "full": clamped
  CHECK_EQ(fillPercent(33.0f, 30.0f, 5.0f), 0);    // a bit past the calibrated floor: clamped
  CHECK_EQ(fillPercent(29.9f, 30.0f, 5.0f), 0);    // rounds to nearest
  CHECK_EQ(fillPercent(29.8f, 30.0f, 5.0f), 1);
}

TEST(fill_percent_is_unknown_without_a_valid_reading_or_calibration) {
  CHECK_EQ(fillPercent(0.0f, 30.0f, 5.0f), kFillUnknown);    // no echo
  CHECK_EQ(fillPercent(-1.0f, 30.0f, 5.0f), kFillUnknown);
  CHECK_EQ(fillPercent(10.0f, 5.0f, 5.0f), kFillUnknown);    // empty distance not above the full distance
  CHECK_EQ(fillPercent(10.0f, 0.0f, 5.0f), kFillUnknown);
  CHECK_EQ(fillPercent(10.0f, 30.0f, 0.0f), kFillUnknown);
}

TEST(full_is_ninety_percent_or_more) {
  CHECK(!isFull(89));
  CHECK(isFull(90));
  CHECK(isFull(100));
  CHECK(!isFull(kFillUnknown));  // no reading is not Full: the Station keeps sorting
}

TEST(median_of_five_ignores_an_outlier) {
  MedianFilter filter;
  const float samples[] = {20.1f, 19.8f, 250.0f, 20.0f, 19.9f};
  float result = 0;
  for (int i = 0; i < 5; ++i) {
    CHECK(!filter.complete());
    filter.add(samples[i]);
  }
  CHECK(filter.complete());
  CHECK(filter.median(result));
  CHECK(result == 20.0f);
  filter.add(1.0f);  // a sixth sample is ignored until reset()
  CHECK(filter.median(result) && result == 20.0f);
}

TEST(median_needs_three_valid_samples) {
  MedianFilter filter;
  float result = -1;
  const float twoLost[] = {12.0f, 0.0f, 14.0f, 0.0f, 13.0f};
  for (int i = 0; i < 5; ++i) filter.add(twoLost[i]);
  CHECK(filter.complete());
  CHECK(filter.median(result) && result == 13.0f);

  filter.reset();
  CHECK(!filter.complete());
  const float threeLost[] = {12.0f, 0.0f, 0.0f, -5.0f, 13.0f};
  for (int i = 0; i < 5; ++i) filter.add(threeLost[i]);
  CHECK(filter.complete());
  CHECK(!filter.median(result));  // reported as null

  filter.reset();
  const float fourValid[] = {10.0f, 40.0f, 0.0f, 20.0f, 30.0f};
  for (int i = 0; i < 5; ++i) filter.add(fourValid[i]);
  CHECK(filter.median(result) && result == 20.0f);  // lower middle, a real sample
}

TEST(fill_is_sent_once_per_connect_then_on_five_points) {
  FillReporter reporter;
  CHECK(reporter.shouldSend(snapshot(42, 10, 91)));   // first connect
  reporter.markSent(snapshot(42, 10, 91));
  CHECK(!reporter.shouldSend(snapshot(42, 10, 91)));  // unchanged: reported once, not every minute
  CHECK(!reporter.shouldSend(snapshot(46, 10, 91)));  // 4 points
  CHECK(!reporter.shouldSend(snapshot(42, 6, 95)));
  CHECK(reporter.shouldSend(snapshot(47, 10, 91)));   // 5 points up
  CHECK(reporter.shouldSend(snapshot(42, 5, 91)));    // 5 points down (the Compartment was emptied)
}

TEST(fill_change_is_measured_from_the_last_value_sent) {
  FillReporter reporter;
  reporter.markSent(snapshot(42, 10, 91));
  // Creeping up 3 then 2: the second step is only 2 from the last reading but 5 from the last send.
  CHECK(!reporter.shouldSend(snapshot(45, 10, 91)));
  CHECK(reporter.shouldSend(snapshot(47, 10, 91)));
  reporter.markSent(snapshot(47, 10, 91));
  CHECK(!reporter.shouldSend(snapshot(51, 10, 91)));
}

// Without this rule a Compartment goes 87 -> 90, the Station starts rejecting Items,
// and the backend still shows 87 % and "not Full".
TEST(fill_is_sent_when_a_compartment_becomes_or_stops_being_full) {
  FillReporter reporter;
  reporter.markSent(snapshot(42, 10, 87));
  CHECK(!reporter.shouldSend(snapshot(42, 10, 89)));  // 2 points, still not Full
  CHECK(reporter.shouldSend(snapshot(42, 10, 90)));   // 3 points, but Full now
  reporter.markSent(snapshot(42, 10, 90));
  CHECK(!reporter.shouldSend(snapshot(42, 10, 93)));  // Full before, Full now, 3 points
  CHECK(reporter.shouldSend(snapshot(42, 10, 89)));   // emptied a little: no longer Full
  reporter.markSent(snapshot(42, 10, 89));
  CHECK(!reporter.shouldSend(snapshot(42, 10, 88)));
  // A Compartment with no reading is neither: only the null rule applies to it.
  reporter.markSent(snapshot(42, kFillUnknown, 95));
  CHECK(!reporter.shouldSend(snapshot(42, kFillUnknown, 95)));
}

TEST(fill_is_sent_when_a_value_becomes_or_stops_being_null) {
  FillReporter reporter;
  reporter.markSent(snapshot(42, 10, 91));
  CHECK(reporter.shouldSend(snapshot(42, kFillUnknown, 91)));
  reporter.markSent(snapshot(42, kFillUnknown, 91));
  CHECK(!reporter.shouldSend(snapshot(42, kFillUnknown, 91)));
  CHECK(reporter.shouldSend(snapshot(42, 10, 91)));
}

TEST(fill_is_sent_again_after_a_reconnect) {
  FillReporter reporter;
  reporter.markSent(snapshot(42, 10, 91));
  CHECK(!reporter.shouldSend(snapshot(42, 10, 91)));
  reporter.onConnect();
  CHECK(reporter.shouldSend(snapshot(42, 10, 91)));
  reporter.markSent(snapshot(42, 10, 91));
  CHECK(!reporter.shouldSend(snapshot(42, 10, 91)));
}

TEST(fill_json_matches_the_contract) {
  char json[96];
  CHECK(formatFillJson(json, sizeof(json), snapshot(42, 10, 91), 1765263600u) > 0);
  CHECK_STR(json, "{\"organic\":42,\"recyclable\":10,\"non_recyclable\":91,\"ts\":1765263600}");
  formatFillJson(json, sizeof(json), snapshot(42, kFillUnknown, 91), 1765263600u);
  CHECK_STR(json, "{\"organic\":42,\"recyclable\":null,\"non_recyclable\":91,\"ts\":1765263600}");
  formatFillJson(json, sizeof(json), snapshot(0, 100, kFillUnknown), 0);
  CHECK_STR(json, "{\"organic\":0,\"recyclable\":100,\"non_recyclable\":null}");
  char small[20];
  CHECK_EQ(formatFillJson(small, sizeof(small), snapshot(42, 10, 91), 0), 0);
}
