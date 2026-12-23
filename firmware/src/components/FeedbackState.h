#pragma once

#include <atomic>
#include <cstdint>

// Which control is shown pressed, and until when. No drawing: InputFeedback.cpp does that, and the host test
// (test/input_feedback) covers the rules below.
//
// - One press is shown at a time. A newer press takes its place, and the older token then ends nothing.
// - While the finger is down, frames wait: they would wipe the pressed look. Once it has lifted they pass, so a
//   job started by the tap can show its own progress.
// - A press ends by itself when the finger is gone at the end of a loop pass, whatever became of the touch (a swipe, a
//   long press, a second finger, a screen that ignored it), unless its owner holds it for a result that comes later.
// - Ending a press asks for a frame only when none has been drawn since it was painted.
// - A frame that had to wait is always drawn afterwards.
//
// The loop task drives it. complete() may come from any task, and framesWait() from the render task.
namespace inputfeedback {
using Token = uint32_t;

class FeedbackState {
 public:
  Token begin() {
    uint32_t token = (sequence_.fetch_add(1, std::memory_order_relaxed) + 1) & TOKEN_MASK;
    if (token == 0) token = (sequence_.fetch_add(1, std::memory_order_relaxed) + 1) & TOKEN_MASK;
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
    waited_.store(false, std::memory_order_release);
    painted_.store(false, std::memory_order_release);
  }

  void beginPass(const bool touching) { touching_.store(touching, std::memory_order_release); }
  // True when the screen needs a frame.
  bool endPass() {
    bool redraw = false;
    if (!touching_.load(std::memory_order_acquire)) redraw = !held() && finish(current());
    if (!waiting() && waited_.exchange(false, std::memory_order_acq_rel)) redraw = true;
    return redraw;
  }

  // Asked before each frame. True: leave it out, endPass() asks for it again.
  bool framesWait() {
    if (!waiting()) return false;
    waited_.store(true, std::memory_order_release);
    return true;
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
  std::atomic<bool> touching_{false};
  std::atomic<bool> waited_{false};
  std::atomic<bool> painted_{false};
};
}  // namespace inputfeedback
