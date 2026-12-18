#include "sb_sort.h"

#include <string.h>

namespace sb {

SortController::SortController(SortIo& io, const SortConfig& config, uint32_t bootCount)
    : io_(io), config_(config), bootCount_(bootCount), sequence_(0), state_(SortState::Idle),
      since_(0), shownSince_(0), attempt_(0) {
  memset(&event_, 0, sizeof(event_));
  if (config_.classifyAttempts == 0) config_.classifyAttempts = 1;
}

// Outside Classifying nothing from the camera board is wanted: late answers and
// repeats are dropped so they can never be mistaken for the answer to a later event.
void SortController::dropFrames() {
  Frame frame;
  while (io_.readFrame(frame)) {
  }
}

void SortController::begin(uint32_t nowMs) {
  ++sequence_;
  memset(&event_, 0, sizeof(event_));
  makeEventId(event_.eventId, sizeof(event_.eventId), bootCount_, sequence_);
  attempt_ = 0;
  io_.display(Display::Classifying, Label::Organic);
  sendAttempt(nowMs);
}

void SortController::sendAttempt(uint32_t nowMs) {
  ++attempt_;
  io_.sendClassify(event_.eventId);  // a retry carries the same eventId
  since_ = nowMs;
  state_ = SortState::Classifying;
}

void SortController::attemptFailed(uint32_t nowMs, bool pauseFirst) {
  if (attempt_ >= config_.classifyAttempts) {
    finish(nowMs, Outcome::Rejected, Reason::NoLabel);
  } else if (pauseFirst) {
    since_ = nowMs;
    state_ = SortState::RetryPause;
  } else {
    sendAttempt(nowMs);
  }
}

// Returns true when a frame for the current event changed the state.
bool SortController::pollAnswer(uint32_t nowMs) {
  Frame frame;
  while (io_.readFrame(frame)) {
    if (strcmp(frame.eventId, event_.eventId) != 0) continue;  // an older event, or PON
    if (frame.type == FrameType::Result) {
      onResult(nowMs, frame);
      return true;
    }
    if (frame.type == FrameType::Error && state_ == SortState::Classifying) {
      attemptFailed(nowMs, true);
      return true;
    }
  }
  return false;
}

void SortController::onResult(uint32_t nowMs, const Frame& frame) {
  if (frame.confidencePermille < config_.minConfidencePermille) {
    finish(nowMs, Outcome::Rejected, Reason::NoLabel);  // not a usable Label: reported without one
    return;
  }
  event_.hasLabel = true;
  event_.label = frame.label;
  event_.confidencePermille = frame.confidencePermille;
  if (io_.compartmentFull(frame.label)) {
    finish(nowMs, Outcome::Rejected, Reason::Full);
    return;
  }
  io_.panTo(frame.label);
  since_ = nowMs;
  state_ = SortState::PanToTarget;
}

void SortController::finish(uint32_t nowMs, Outcome outcome, Reason reason) {
  event_.outcome = outcome;
  event_.reason = reason;
  if (reason == Reason::NoLabel) event_.hasLabel = false;
  event_.ts = io_.unixTime();
  io_.report(event_);
  if (outcome == Outcome::Sorted) io_.display(Display::Sorted, event_.label);
  else io_.display(reason == Reason::Full ? Display::RejectedFull : Display::RejectedNoLabel, event_.label);
  shownSince_ = nowMs;
  since_ = nowMs;
  state_ = SortState::AwaitEmpty;
}

void SortController::step(uint32_t nowMs) {
  switch (state_) {
    case SortState::Idle:
      dropFrames();
      if (io_.itemPresent()) {
        since_ = nowMs;
        state_ = SortState::Detecting;
      }
      break;

    case SortState::Detecting:
      dropFrames();
      if (!io_.itemPresent()) state_ = SortState::Idle;
      else if (elapsed(nowMs, config_.itemDebounceMs)) begin(nowMs);
      break;

    case SortState::Classifying:
      if (!pollAnswer(nowMs) && elapsed(nowMs, config_.classifyTimeoutMs)) attemptFailed(nowMs, false);
      break;

    case SortState::RetryPause:
      // A RES may still arrive after an ERR (the camera board recovered by itself): use it.
      if (!pollAnswer(nowMs) && elapsed(nowMs, config_.errorRetryDelayMs)) sendAttempt(nowMs);
      break;

    case SortState::PanToTarget:
      if (elapsed(nowMs, config_.panMs)) {
        io_.tilt(true);
        since_ = nowMs;
        state_ = SortState::TiltDump;
      }
      break;

    case SortState::TiltDump:
      if (elapsed(nowMs, config_.tiltMs + config_.dumpHoldMs)) {
        io_.tilt(false);
        since_ = nowMs;
        state_ = SortState::TiltBack;
      }
      break;

    case SortState::TiltBack:
      if (elapsed(nowMs, config_.tiltMs)) {
        io_.panHome();
        since_ = nowMs;
        state_ = SortState::PanHome;
      }
      break;

    case SortState::PanHome:
      if (elapsed(nowMs, config_.panMs)) finish(nowMs, Outcome::Sorted, Reason::None);
      break;

    case SortState::AwaitEmpty:
      // After any outcome, and above all after Rejected, no new Sort event starts
      // until the Tray has been clear for a moment.
      dropFrames();
      if (io_.itemPresent()) {
        since_ = nowMs;
      } else if (elapsed(nowMs, config_.emptyDebounceMs) &&
                 static_cast<uint32_t>(nowMs - shownSince_) >= config_.resultShowMs) {
        io_.display(Display::Idle, Label::Organic);
        state_ = SortState::Idle;
      }
      break;
  }
}

}  // namespace sb
