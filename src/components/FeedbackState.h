#pragma once

#include <atomic>
#include <cstdint>

// Which control is shown pressed, and until when. No drawing: InputFeedback.cpp does that.
//
// - The gray says that the input was received and is being worked on. It ends with the work, not with the touch.
// - One press is shown at a time. A newer press takes its place, and the older token then ends nothing.
// - A press ends at the end of the loop pass in which the finger is gone: whatever the tap started has run by then. Its
//   owner holds it for work that goes on after that pass, and completes it with the work.
// - While the finger that made the press is down, the control has a border as well. It goes when the finger lifts.
// - While the finger is down, frames wait. A frame that had to wait is always drawn afterwards.
// - Ending a press asks for a frame only when the gray is still on the screen.
//
// The loop task drives it. complete() may come from any task, and framesWait() and working() from the render task.
namespace inputfeedback {
using Token = uint32_t;

class FeedbackState {
 public:
  Token begin() {
    uint32_t token = (sequence_.fetch_add(1, std::memory_order_relaxed) + 1) & TOKEN_MASK;
    if (token == 0) token = (sequence_.fetch_add(1, std::memory_order_relaxed) + 1) & TOKEN_MASK;
    fingerOn_.store(contact_.load(std::memory_order_acquire), std::memory_order_release);
    state_.store(token, std::memory_order_release);
    return token;
  }
  Token current() const { return state_.load(std::memory_order_acquire) & TOKEN_MASK; }
  bool held() const { return (state_.load(std::memory_order_acquire) & HELD) != 0; }

  Token hold() {
    uint32_t seen = state_.load(std::memory_order_acquire);
    if (seen != 0 && (seen & HELD) == 0) state_.compare_exchange_strong(seen, seen | HELD, std::memory_order_acq_rel);
    return seen & TOKEN_MASK;
  }

  // These return true when they ended a press that is still on the screen: it then needs a frame.
  bool finish(const Token token) {  // not a held one
    uint32_t expected = token;
    return token != 0 && state_.compare_exchange_strong(expected, 0, std::memory_order_acq_rel) && takePainted();
  }
  bool complete(const Token token) {
    if (token == 0) return false;
    if (finish(token)) return true;
    uint32_t expected = token | HELD;
    return state_.compare_exchange_strong(expected, 0, std::memory_order_acq_rel) && takePainted();
  }
  bool cancel() { return state_.exchange(0, std::memory_order_acq_rel) != 0 && takePainted(); }

  // Both under the render lock: the press is on the screen; a frame is being drawn without it.
  void painted() { painted_.store(true, std::memory_order_release); }
  void drawn() { painted_.store(false, std::memory_order_release); }

  // For a new screen, which is drawn anyway.
  void reset() {
    state_.store(0, std::memory_order_release);
    fingerOn_.store(false, std::memory_order_release);
    waited_.store(false, std::memory_order_release);
    painted_.store(false, std::memory_order_release);
  }

  // Whether a finger is on the glass. True: it left the press that is shown, which loses its border.
  bool contact(const bool touching) {
    contact_.store(touching, std::memory_order_release);
    return !touching && fingerOn_.exchange(false, std::memory_order_acq_rel) && current() != 0;
  }
  bool fingerOn() const { return fingerOn_.load(std::memory_order_acquire); }

  bool beginPass(const bool touching) {  // returns what contact() does
    touching_.store(touching, std::memory_order_release);
    return contact(touching);
  }
  // True when the screen needs a frame.
  bool endPass() {
    bool redraw = false;
    if (!touching_.load(std::memory_order_acquire)) redraw = finish(current());
    if (!waiting() && waited_.exchange(false, std::memory_order_acq_rel)) redraw = true;
    return redraw;
  }

  // Asked before each frame. True: leave it out, endPass() asks for it again.
  bool framesWait() {
    if (!waiting()) return false;
    waited_.store(true, std::memory_order_release);
    return true;
  }
  // The finger is gone and the pass that acts on the tap still runs.
  bool working() const {
    const uint32_t seen = state_.load(std::memory_order_acquire);
    return seen != 0 && (seen & HELD) == 0 && !touching_.load(std::memory_order_acquire);
  }

 private:
  static constexpr uint32_t HELD = 0x80000000u;
  static constexpr uint32_t TOKEN_MASK = 0x7fffffffu;

  bool waiting() const {
    const uint32_t seen = state_.load(std::memory_order_acquire);
    return seen != 0 && (seen & HELD) == 0 && touching_.load(std::memory_order_acquire);
  }

  bool takePainted() { return painted_.exchange(false, std::memory_order_acq_rel); }

  std::atomic<uint32_t> state_{0};
  std::atomic<uint32_t> sequence_{0};
  std::atomic<bool> touching_{false};   // when this pass began
  std::atomic<bool> contact_{false};    // now, also in a loop that blocks a pass
  std::atomic<bool> fingerOn_{false};   // the finger that made the current press is still down
  std::atomic<bool> waited_{false};
  std::atomic<bool> painted_{false};
};
}  // namespace inputfeedback
