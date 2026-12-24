#include <gtest/gtest.h>

#include "components/FeedbackState.h"

using inputfeedback::FeedbackState;
using inputfeedback::Token;

namespace {
Token press(FeedbackState& state) {
  const Token token = state.begin();
  state.painted();
  return token;
}

// What the render task does when it is asked for a frame.
bool frame(FeedbackState& state) {
  if (state.framesWait()) return false;
  state.drawn();
  return true;
}
}  // namespace

TEST(FeedbackState, TapHoldsFramesWhileTheFingerIsDown) {
  FeedbackState state;
  state.beginPass(true);
  const Token token = press(state);
  EXPECT_FALSE(frame(state));
  EXPECT_FALSE(state.endPass());  // still touching
  state.beginPass(false);
  EXPECT_TRUE(state.finish(token));
  EXPECT_TRUE(state.endPass());  // the frame that waited
  EXPECT_FALSE(state.endPass());
  EXPECT_TRUE(frame(state));
}

// A swipe, a long press, a second finger or a screen that ignored the touch: nobody finishes the token.
TEST(FeedbackState, EndsByItselfWhenTheFingerIsGone) {
  FeedbackState state;
  state.beginPass(true);
  press(state);
  EXPECT_FALSE(state.endPass());
  state.beginPass(false);
  EXPECT_TRUE(state.endPass());
  EXPECT_EQ(state.current(), 0u);
  EXPECT_TRUE(frame(state));
}

TEST(FeedbackState, JobStartedByATapDrawsItsProgress) {
  FeedbackState state;
  state.beginPass(false);  // the lift
  const Token token = press(state);
  EXPECT_TRUE(frame(state));
  EXPECT_TRUE(frame(state));
  EXPECT_FALSE(state.finish(token));  // its frames already took the gray away
  EXPECT_FALSE(state.endPass());
}

TEST(FeedbackState, NewerPressOutlivesTheOlderToken) {
  FeedbackState state;
  state.beginPass(true);
  const Token first = press(state);
  const Token second = press(state);
  EXPECT_NE(first, second);
  EXPECT_FALSE(state.finish(first));
  EXPECT_FALSE(state.complete(first));
  EXPECT_EQ(state.current(), second);
  EXPECT_TRUE(state.finish(second));
}

TEST(FeedbackState, HeldPressWaitsForItsResultWithoutBlockingFrames) {
  FeedbackState state;
  state.beginPass(false);
  const Token token = press(state);
  EXPECT_EQ(state.hold(), token);
  EXPECT_FALSE(state.finish(token));
  EXPECT_FALSE(state.endPass());
  state.beginPass(true);
  EXPECT_FALSE(state.framesWait());
  EXPECT_TRUE(state.complete(token));
  EXPECT_FALSE(state.complete(token));
}

TEST(FeedbackState, LateCompletionLeavesANewerPressAlone) {
  FeedbackState state;
  state.beginPass(false);
  const Token job = press(state);
  state.hold();
  state.beginPass(true);
  const Token next = press(state);
  EXPECT_FALSE(state.complete(job));
  EXPECT_EQ(state.current(), next);
  EXPECT_TRUE(state.framesWait());
}

TEST(FeedbackState, ResetDrawsNothingAndForgetsTheWaitingFrame) {
  FeedbackState state;
  state.beginPass(true);
  press(state);
  EXPECT_TRUE(state.framesWait());
  state.reset();
  EXPECT_FALSE(state.endPass());
  EXPECT_TRUE(frame(state));
}

TEST(FeedbackState, CancelDuringTheTouchLetsTheWaitingFrameThrough) {
  FeedbackState state;
  state.beginPass(true);
  press(state);
  EXPECT_FALSE(frame(state));
  EXPECT_TRUE(state.cancel());
  EXPECT_TRUE(state.endPass());
  EXPECT_TRUE(frame(state));
}

// Every sequence of up to seven steps, ended by lifting the finger: no gray left, no frame blocked or lost.
TEST(FeedbackState, NoSequenceLeavesTheScreenStuck) {
  constexpr int STEPS = 8;
  constexpr int LENGTH = 7;
  int total = 1;
  for (int i = 0; i < LENGTH; ++i) total *= STEPS;
  for (int code = 0; code < total; ++code) {
    FeedbackState state;
    Token last = 0;
    Token job = 0;
    bool gray = false;   // on the screen
    bool owed = false;   // a frame was left out
    bool asked = false;  // a frame is on its way
    const auto draw = [&] {
      if (frame(state)) {
        gray = owed = false;
      } else {
        owed = true;
      }
    };
    for (int i = 0, rest = code; i < LENGTH; ++i, rest /= STEPS) {
      switch (rest % STEPS) {
        case 0:
          state.beginPass(true);
          break;
        case 1:
          state.beginPass(false);
          break;
        case 2:
          last = press(state);
          gray = true;
          break;
        case 3:
          if (state.finish(last)) asked = true;
          break;
        case 4:
          job = state.hold();
          break;
        case 5:
          if (state.complete(job)) asked = true;
          break;
        case 6:
          draw();
          break;
        case 7:
          if (state.endPass()) asked = true;
          break;
      }
    }
    if (state.held()) asked |= state.complete(state.current());
    state.beginPass(false);
    if (state.endPass()) asked = true;
    ASSERT_EQ(state.current(), 0u) << code;
    ASSERT_FALSE(state.framesWait()) << code;
    ASSERT_TRUE(asked || (!gray && !owed)) << code;
  }
}
