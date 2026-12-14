// One Sort event from start to end, as the DevKit conducts it
// (docs/architecture/station-design.md, docs/contracts/uart.md):
//
//   Item seen -> ask the camera board (2 s, one retry) -> Full? -> pan, tilt, return -> report
//
// The controller never blocks and touches no hardware: step() is called every few
// milliseconds and everything physical goes through SortIo. That keeps the sorting
// task free of network code, and lets the whole sequence run in a PC unit test.
#pragma once

#include <stdint.h>

#include "sb_events.h"
#include "sb_frame.h"
#include "sb_labels.h"

namespace sb {

struct SortConfig {
  uint32_t itemDebounceMs;        // the Item must be seen this long before a Sort event starts
  uint32_t emptyDebounceMs;       // the Tray must be clear this long before the next Sort event
  uint32_t classifyTimeoutMs;     // wait for the camera board per attempt
  uint8_t classifyAttempts;       // 2 = one retry
  uint32_t errorRetryDelayMs;     // pause before the retry that follows an ERR frame
  uint16_t minConfidencePermille; // 0 accepts every answer (no threshold calibrated yet)
  uint32_t panMs;                 // time the pan servo needs to reach a Compartment or come back
  uint32_t tiltMs;                // time the tilt servo needs each way
  uint32_t dumpHoldMs;            // stay tilted this long so the Item slides off
  uint32_t resultShowMs;          // keep the outcome on the display at least this long

  SortConfig()
      : itemDebounceMs(300), emptyDebounceMs(600), classifyTimeoutMs(2000), classifyAttempts(2),
        errorRetryDelayMs(200), minConfidencePermille(0), panMs(700), tiltMs(700), dumpHoldMs(500),
        resultShowMs(1500) {}
};

enum class SortState : uint8_t {
  Idle, Detecting, Classifying, RetryPause, PanToTarget, TiltDump, TiltBack, PanHome, AwaitEmpty
};

enum class Display : uint8_t { Idle, Classifying, Sorted, RejectedFull, RejectedNoLabel };

// Everything the controller needs from the board. The firmware implements it with
// real pins; the tests implement it with a script.
class SortIo {
 public:
  virtual ~SortIo() {}
  virtual bool itemPresent() = 0;                       // raw item sensor; the controller debounces
  virtual void sendClassify(const char* eventId) = 0;   // one CLS frame to the camera board
  virtual bool readFrame(Frame& out) = 0;               // next valid frame from the camera board, if any
  virtual bool compartmentFull(Label label) = 0;
  virtual void panTo(Label label) = 0;
  virtual void panHome() = 0;
  virtual void tilt(bool dump) = 0;
  virtual void display(Display what, Label label) = 0;  // label is meaningful for Sorted and RejectedFull
  virtual uint32_t unixTime() = 0;                      // 0 when the clock was never synced
  virtual void report(const SortEvent& event) = 0;      // hand over to the network task; must not block
};

class SortController {
 public:
  SortController(SortIo& io, const SortConfig& config, uint32_t bootCount);

  // Call often (every 10 ms or so) with a millisecond clock that may wrap around.
  void step(uint32_t nowMs);

  SortState state() const { return state_; }
  // True while nothing is on the Tray: the only time the Fill level sensors may fire.
  bool idle() const { return state_ == SortState::Idle; }
  uint32_t eventCount() const { return sequence_; }

 private:
  void begin(uint32_t nowMs);
  void sendAttempt(uint32_t nowMs);
  void attemptFailed(uint32_t nowMs, bool pauseFirst);
  bool pollAnswer(uint32_t nowMs);
  void onResult(uint32_t nowMs, const Frame& frame);
  void finish(uint32_t nowMs, Outcome outcome, Reason reason);
  void dropFrames();
  bool elapsed(uint32_t nowMs, uint32_t durationMs) const { return static_cast<uint32_t>(nowMs - since_) >= durationMs; }

  SortIo& io_;
  SortConfig config_;
  uint32_t bootCount_;
  uint32_t sequence_;
  SortState state_;
  uint32_t since_;        // when the current state (or attempt) started
  uint32_t shownSince_;   // when the outcome went on the display
  uint8_t attempt_;
  SortEvent event_;
};

}  // namespace sb
