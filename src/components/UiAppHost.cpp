#include "UiAppHost.h"

#include "FocusVisibility.h"
#include "UiAppHelpers.h"

namespace fui = freeink::ui;

UiAppHost::UiAppHost(const GfxRenderer& renderer)
    : uiTarget(makeUiTarget(renderer)), app(uiTarget, uiTarget.deviceContext()), renderer_(renderer) {}

void UiAppHost::resetUi() {
  uiReady = false;
  applySharedUiTheme(app, uiTarget);
}

void UiAppHost::renderUi() {
  // The shared tokens carry the cursor look: rebuild them when it flips.
  if (focusvis::hidden() != focusvis::tokensHiddenCell().load(std::memory_order_relaxed)) {
    refreshSharedUiThemeTokens(uiTarget);
  }
  app.setDevice(uiTarget.deviceContext());
  app.render();
  const fui::Interaction* interactions = app.publishedInteractions();
  const size_t count = app.publishedInteractionCount();
  for (size_t i = 0; i < count; ++i) {
    const fui::Interaction& hit = interactions[i];
    if (fui::hasState(hit.state, fui::StateDisabled)) continue;
    inputfeedback::drawBorder(renderer_, Rect(hit.rect.x, hit.rect.y, hit.rect.width, hit.rect.height));
  }
  uiReady = true;
}

UiAppHost::TouchRoute UiAppHost::routeTouch(const MappedInputManager& input, const bool withLongPress,
                                            const bool routeHeld) {
  TouchRoute result;  // named apart from route() — cppcheck flags the shadow
  if (!uiReady) return result;
  result.snap = touchSnapshotFrom(input, withLongPress);
  if (!result.snap.touchPressed && !result.snap.touchReleased && !(routeHeld && result.snap.touchHeld)) {
    return result;
  }
  result.routed = true;
  const int activeBefore = app.touchActive();
  result.event = route(result.snap, &result.feedback);
  if (!result.event && activeBefore != app.touchActive() && result.feedback == 0) app.invalidate();
  return result;
}

fui::ActionEvent UiAppHost::route(const fui::InputSnapshot& snap) { return route(snap, nullptr); }

fui::ActionEvent UiAppHost::route(const fui::InputSnapshot& snap, inputfeedback::Token* feedback) {
  if (!uiReady) return {};
  inputfeedback::Token token = 0;
  const bool touchEdge = snap.touchPressed || snap.touchReleased;
  const bool swipe = snap.swipeLeft || snap.swipeRight;
  if (touchEdge && !swipe && snap.touchX >= 0 && snap.touchY >= 0) {
    fui::Interaction hit;
    if (app.hitPublished(snap.touchX, snap.touchY, hit, snap.longPress) &&
        !fui::acceptsInput(hit.inputMask, fui::InputDrag)) {
      token = inputfeedback::show(renderer_,
                                  Rect(hit.rect.x, hit.rect.y, hit.rect.width, hit.rect.height));
    }
  }
  if (feedback) *feedback = token;

  const auto event = app.route(snap);
  if (snap.touchReleased) {
    if (token != 0) {
      inputfeedback::finish(token);
    } else {
      inputfeedback::finishCurrent();
    }
  }
  // Releases activate controls; held/pressed frames only highlight or drag.
  // Empty/disabled hit regions produce no event and therefore no feedback.
  // Swipes (list paging, sheet gestures) stay silent: only taps vibrate.
  if (event && snap.touchReleased && !snap.swipeLeft && !snap.swipeRight) {
    haptic_feedback::touchAction(event.longPress);
  }
  return event;
}
