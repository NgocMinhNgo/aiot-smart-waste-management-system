// A whole Sort event, driven through a scripted board with a fake clock.
// Each case follows a rule of docs/architecture/station-design.md or docs/contracts/uart.md.
#include <string.h>

#include <deque>
#include <string>
#include <vector>

#include "sb_sort.h"
#include "test.h"

using namespace sb;

namespace {

struct Arrival {
  uint32_t atMs;
  Frame frame;
};

class Board : public SortIo {
 public:
  Board() : item(false), clockSeconds(1765263600u), now(0) { full[0] = full[1] = full[2] = false; }

  bool itemPresent() override { return item; }
  void sendClassify(const char* eventId) override {
    sent.push_back(eventId);
    sentAt.push_back(now);
  }
  bool readFrame(Frame& out) override {
    if (inbox.empty()) return false;
    out = inbox.front();
    inbox.pop_front();
    return true;
  }
  bool compartmentFull(Label label) override { return full[labelIndex(label)]; }
  void panTo(Label label) override { log(std::string("pan:") + labelName(label)); }
  void panHome() override { log("home"); }
  void tilt(bool dump) override { log(dump ? "tilt:dump" : "tilt:back"); }
  void display(Display what, Label label) override {
    static const char* const names[] = {"Idle", "Classifying", "Sorted", "RejectedFull", "RejectedNoLabel"};
    std::string text = std::string("show:") + names[static_cast<int>(what)];
    if (what == Display::Sorted || what == Display::RejectedFull) text += std::string(":") + labelName(label);
    log(text);
  }
  uint32_t unixTime() override { return clockSeconds; }
  void report(const SortEvent& event) override {
    reports.push_back(event);
    log("report");
  }

  void log(const std::string& what) {
    actions.push_back(what);
    actionAt.push_back(now);
  }
  std::string trace() const {
    std::string all;
    for (size_t i = 0; i < actions.size(); ++i) all += (i ? " " : "") + actions[i];
    return all;
  }
  uint32_t timeOf(const std::string& what) const {
    for (size_t i = 0; i < actions.size(); ++i) {
      if (actions[i] == what) return actionAt[i];
    }
    return 0xFFFFFFFFu;
  }

  bool item;
  bool full[3];
  uint32_t clockSeconds;
  uint32_t now;
  std::deque<Frame> inbox;
  std::vector<Arrival> scheduled;
  std::vector<std::string> sent;
  std::vector<uint32_t> sentAt;
  std::vector<std::string> actions;
  std::vector<uint32_t> actionAt;
  std::vector<SortEvent> reports;
};

Frame result(const char* eventId, Label label, uint16_t permille) {
  char line[kFrameMax + 1];
  const size_t length = encodeResult(line, sizeof(line), eventId, label, permille, 400);
  Frame frame;
  parseFrame(line, length - 1, frame);
  return frame;
}

Frame error(const char* eventId, const char* code) {
  char line[kFrameMax + 1];
  const size_t length = encodeError(line, sizeof(line), eventId, code);
  Frame frame;
  parseFrame(line, length - 1, frame);
  return frame;
}

// Runs the controller in 10 ms steps from start to start + durationMs.
// Frames scheduled relative to `start` are delivered when their time comes.
struct Rig {
  explicit Rig(uint32_t bootCount = 17, SortConfig config = SortConfig(), uint32_t startMs = 0)
      : controller(board, config, bootCount), start(startMs), now(startMs) {}

  void at(uint32_t offsetMs, const Frame& frame) {
    Arrival arrival = {offsetMs, frame};
    board.scheduled.push_back(arrival);
  }

  void run(uint32_t durationMs) {
    const uint32_t end = now + durationMs;
    while (now != end) {
      for (size_t i = 0; i < board.scheduled.size(); ++i) {
        if (start + board.scheduled[i].atMs == now) board.inbox.push_back(board.scheduled[i].frame);
      }
      board.now = now - start;
      controller.step(now);
      now += 10;
    }
  }

  Board board;
  SortController controller;
  uint32_t start;
  uint32_t now;
};

std::string json(const SortEvent& event) {
  char out[160];
  formatEventJson(out, sizeof(out), event);
  return out;
}

}  // namespace

TEST(sorted_item_follows_the_whole_sequence) {
  Rig rig;
  rig.board.item = true;
  rig.at(700, result("17-1", Label::Recyclable, 870));  // camera answers 400 ms after the request
  rig.run(700);
  CHECK_EQ(rig.board.sent.size(), 1);
  CHECK_STR(rig.board.sent[0], "17-1");
  CHECK_EQ(rig.board.sentAt[0], 300);                    // 300 ms debounce
  CHECK_EQ(rig.controller.state(), SortState::Classifying);
  CHECK(!rig.controller.idle());                         // no Fill level measurement from here on

  rig.run(3400);
  CHECK_STR(rig.board.trace(),
            "show:Classifying pan:recyclable tilt:dump tilt:back home report show:Sorted:recyclable");
  CHECK_EQ(rig.board.timeOf("pan:recyclable"), 700);     // target: the sort starts within 3 s of placing the Item
  CHECK_EQ(rig.board.timeOf("tilt:dump"), 1400);         // pan 700 ms
  CHECK_EQ(rig.board.timeOf("tilt:back"), 2600);         // tilt 700 ms + hold 500 ms
  CHECK_EQ(rig.board.timeOf("home"), 3300);
  CHECK_EQ(rig.board.timeOf("report"), 4000);            // reported only once the Tray is back
  CHECK_EQ(rig.board.reports.size(), 1);
  CHECK_STR(json(rig.board.reports[0]),
            "{\"eventId\":\"17-1\",\"label\":\"recyclable\",\"confidence\":0.870,\"outcome\":\"sorted\",\"ts\":1765263600}");

  // The Item is still seen (it left the sensor late): stay put, then go idle once clear.
  rig.run(1000);
  CHECK_EQ(rig.controller.state(), SortState::AwaitEmpty);
  rig.board.item = false;
  rig.run(2000);
  CHECK(rig.controller.idle());
  CHECK_STR(rig.board.actions.back(), "show:Idle");
  CHECK_EQ(rig.board.sent.size(), 1);
}

TEST(a_brief_blip_on_the_sensor_starts_nothing) {
  Rig rig;
  rig.board.item = true;
  rig.run(250);
  rig.board.item = false;
  rig.run(2000);
  CHECK(rig.controller.idle());
  CHECK_EQ(rig.board.sent.size(), 0);
  CHECK_EQ(rig.controller.eventCount(), 0);
}

TEST(no_reply_within_two_seconds_is_retried_once_with_the_same_event_id) {
  Rig rig;
  rig.board.item = true;
  rig.at(300 + 2000 + 500, result("17-1", Label::Organic, 910));  // answer to the second request
  rig.run(8000);
  CHECK_EQ(rig.board.sent.size(), 2);
  CHECK_STR(rig.board.sent[1], "17-1");
  CHECK_EQ(rig.board.sentAt[1], 2300);
  CHECK_EQ(rig.board.reports.size(), 1);
  CHECK_EQ(rig.board.reports[0].outcome, Outcome::Sorted);
  CHECK_EQ(rig.board.reports[0].label, Label::Organic);
}

TEST(no_reply_after_the_retry_is_rejected_with_no_label) {
  Rig rig;
  rig.board.item = true;
  rig.run(4290);
  CHECK_EQ(rig.board.reports.size(), 0);                 // still inside the second 2 s
  rig.run(20);
  CHECK_EQ(rig.board.sent.size(), 2);
  CHECK_EQ(rig.board.reports.size(), 1);
  CHECK_STR(json(rig.board.reports[0]), "{\"eventId\":\"17-1\",\"outcome\":\"rejected\",\"reason\":\"no_label\",\"ts\":1765263600}");
  CHECK_STR(rig.board.trace(), "show:Classifying report show:RejectedNoLabel");  // the servos never moved
  rig.run(10000);
  CHECK_EQ(rig.board.sent.size(), 2);                    // and no third request, ever
}

TEST(full_compartment_rejects_without_moving_the_tray) {
  Rig rig;
  rig.board.item = true;
  rig.board.full[labelIndex(Label::NonRecyclable)] = true;
  rig.at(700, result("17-1", Label::NonRecyclable, 930));
  rig.run(1000);
  CHECK_STR(rig.board.trace(), "show:Classifying report show:RejectedFull:non_recyclable");
  CHECK_STR(json(rig.board.reports[0]),
            "{\"eventId\":\"17-1\",\"label\":\"non_recyclable\",\"confidence\":0.930,\"outcome\":\"rejected\",\"reason\":\"full\",\"ts\":1765263600}");
}

TEST(another_compartment_being_full_does_not_matter) {
  Rig rig;
  rig.board.item = true;
  rig.board.full[labelIndex(Label::NonRecyclable)] = true;
  rig.at(700, result("17-1", Label::Organic, 930));
  rig.run(5000);
  CHECK_EQ(rig.board.reports[0].outcome, Outcome::Sorted);
}

TEST(after_rejected_no_new_event_until_the_tray_is_empty) {
  Rig rig;
  rig.board.item = true;
  rig.board.full[labelIndex(Label::Recyclable)] = true;
  rig.at(700, result("17-1", Label::Recyclable, 870));
  rig.run(1000);
  CHECK_EQ(rig.board.reports.size(), 1);

  rig.run(30000);                                        // the Item just sits there
  CHECK_EQ(rig.board.sent.size(), 1);
  CHECK_EQ(rig.controller.state(), SortState::AwaitEmpty);

  rig.board.item = false;                                // taken away
  rig.run(400);
  rig.board.item = true;                                 // put back before the Tray counted as empty
  rig.run(1000);
  CHECK_EQ(rig.board.sent.size(), 1);

  rig.board.item = false;
  rig.run(700);
  CHECK(rig.controller.idle());
  rig.board.item = true;                                 // the next Item gets the next ID
  rig.run(400);
  CHECK_EQ(rig.board.sent.size(), 2);
  CHECK_STR(rig.board.sent[1], "17-2");
}

TEST(answers_for_other_events_are_dropped) {
  Rig rig;
  rig.board.item = true;
  rig.at(500, result("17-0", Label::Organic, 990));       // stale: an older event
  rig.at(600, result("16-1", Label::Organic, 990));       // stale: before the reboot
  rig.at(700, result("17-1", Label::Recyclable, 870));
  rig.run(5000);
  CHECK_EQ(rig.board.reports.size(), 1);
  CHECK_EQ(rig.board.reports[0].label, Label::Recyclable);
}

TEST(a_repeated_answer_moves_the_tray_only_once) {
  Rig rig;
  rig.board.item = true;
  rig.at(700, result("17-1", Label::Recyclable, 870));
  rig.at(900, result("17-1", Label::Recyclable, 870));    // the camera board answered the retry too
  rig.at(2000, result("17-1", Label::Organic, 500));
  rig.run(4500);
  rig.board.item = false;
  rig.run(3000);
  int pans = 0;
  for (size_t i = 0; i < rig.board.actions.size(); ++i) pans += rig.board.actions[i].compare(0, 4, "pan:") == 0;
  CHECK_EQ(pans, 1);
  CHECK_EQ(rig.board.reports.size(), 1);
  CHECK(rig.controller.idle());

  // The leftovers must not answer the next event either.
  rig.board.item = true;
  rig.run(400);
  CHECK_STR(rig.board.sent.back(), "17-2");
  CHECK_EQ(rig.controller.state(), SortState::Classifying);
}

TEST(a_late_answer_does_not_leak_into_the_next_event) {
  Rig rig;
  rig.board.item = true;
  rig.run(4400);                                          // 17-1: no reply, rejected
  CHECK_EQ(rig.board.reports.size(), 1);
  rig.board.item = false;
  rig.run(2500);
  rig.board.item = true;
  rig.at(rig.now - rig.start + 350, result("17-1", Label::Organic, 990));  // arrives during 17-2
  rig.run(1500);
  CHECK_STR(rig.board.sent.back(), "17-2");
  CHECK_EQ(rig.controller.state(), SortState::Classifying);  // still waiting for its own answer
  CHECK_EQ(rig.board.reports.size(), 1);
}

TEST(an_error_frame_is_retried_after_a_short_pause) {
  Rig rig;
  rig.board.item = true;
  rig.at(400, error("17-1", "camera"));
  rig.at(1000, result("17-1", Label::Organic, 800));
  rig.run(900);
  CHECK_EQ(rig.board.sent.size(), 2);
  CHECK_EQ(rig.board.sentAt[1], 600);                     // 200 ms after the ERR, not 2 s
  rig.run(4000);
  CHECK_EQ(rig.board.reports[0].outcome, Outcome::Sorted);
}

TEST(two_errors_end_as_no_label) {
  Rig rig;
  rig.board.item = true;
  rig.at(400, error("17-1", "camera"));
  rig.at(700, error("17-1", "model"));
  rig.at(800, error("17-9", "busy"));                     // another event's error: ignored
  rig.run(1000);
  CHECK_EQ(rig.board.sent.size(), 2);
  CHECK_EQ(rig.board.reports.size(), 1);
  CHECK_EQ(rig.board.reports[0].reason, Reason::NoLabel);
  CHECK(!rig.board.reports[0].hasLabel);
}

TEST(an_answer_during_the_retry_pause_is_used) {
  Rig rig;
  rig.board.item = true;
  rig.at(400, error("17-1", "busy"));
  rig.at(500, result("17-1", Label::Organic, 800));       // arrives before the retry is sent
  rig.run(5000);
  CHECK_EQ(rig.board.sent.size(), 1);
  CHECK_EQ(rig.board.reports[0].outcome, Outcome::Sorted);
}

TEST(confidence_threshold_is_off_by_default_and_rejects_when_set) {
  Rig open;
  open.board.item = true;
  open.at(700, result("17-1", Label::Organic, 1));
  open.run(5000);
  CHECK_EQ(open.board.reports[0].outcome, Outcome::Sorted);

  SortConfig strict;
  strict.minConfidencePermille = 600;
  Rig low(17, strict);
  low.board.item = true;
  low.at(700, result("17-1", Label::Organic, 599));
  low.run(1000);
  CHECK_EQ(low.board.sent.size(), 1);                     // no retry: the camera board did answer
  CHECK_STR(json(low.board.reports[0]), "{\"eventId\":\"17-1\",\"outcome\":\"rejected\",\"reason\":\"no_label\",\"ts\":1765263600}");

  Rig edge(17, strict);
  edge.board.item = true;
  edge.at(700, result("17-1", Label::Organic, 600));
  edge.run(5000);
  CHECK_EQ(edge.board.reports[0].outcome, Outcome::Sorted);
}

TEST(timestamp_is_omitted_while_the_clock_was_never_synced) {
  Rig rig;
  rig.board.clockSeconds = 0;
  rig.board.item = true;
  rig.at(700, result("17-1", Label::Organic, 870));
  rig.run(5000);
  CHECK_STR(json(rig.board.reports[0]), "{\"eventId\":\"17-1\",\"label\":\"organic\",\"confidence\":0.870,\"outcome\":\"sorted\"}");
}

TEST(event_ids_carry_the_boot_count_and_count_up) {
  Rig rig(4242);
  for (int n = 1; n <= 3; ++n) {
    rig.board.item = true;
    rig.run(4400);  // rejected, no_label
    rig.board.item = false;
    rig.run(2500);
  }
  CHECK_EQ(rig.board.reports.size(), 3);
  CHECK_STR(rig.board.reports[0].eventId, "4242-1");
  CHECK_STR(rig.board.reports[2].eventId, "4242-3");
  CHECK_EQ(rig.controller.eventCount(), 3);
}

TEST(the_millisecond_clock_may_wrap_around) {
  // millis() wraps after 49.7 days. Start 1 s before the wrap and sort straight through it.
  Rig rig(17, SortConfig(), 0xFFFFFFFFu - 990);
  rig.board.item = true;
  rig.at(700, result("17-1", Label::Recyclable, 870));
  rig.run(4100);
  CHECK_STR(rig.board.trace(),
            "show:Classifying pan:recyclable tilt:dump tilt:back home report show:Sorted:recyclable");
  CHECK_EQ(rig.board.timeOf("report"), 4000);
  rig.board.item = false;
  rig.run(2500);
  CHECK(rig.controller.idle());
}

TEST(timeout_also_works_across_the_wrap) {
  Rig rig(17, SortConfig(), 0xFFFFFFFFu - 1490);
  rig.board.item = true;
  rig.run(4400);
  CHECK_EQ(rig.board.sent.size(), 2);
  CHECK_EQ(rig.board.sentAt[1], 2300);
  CHECK_EQ(rig.board.reports.size(), 1);
  CHECK_EQ(rig.board.reports[0].reason, Reason::NoLabel);
}
