#include "InputFeedback.h"

#include <GfxRenderer.h>
#include <HalDisplay.h>
#include <HalMemory.h>
#include <Logging.h>

#include <algorithm>

#include "MappedInputManager.h"
#include "activities/ActivityManager.h"
#include "activities/RenderLock.h"
#include "components/KaftShade.h"

namespace inputfeedback {
namespace {
FeedbackState state;
const GfxRenderer* shownRenderer = nullptr;
Rect shownRect{};

// What the press covered. Under the render lock.
struct Saved {
  HalMemory::PsramBuffer pixels;
  size_t bytes = 0;
  Rect rect;
  uint32_t page = 0;   // GfxRenderer::inkResetCount() when it was painted
  uint32_t loans = 0;  // GfxRenderer::frameBufferLoanCount() then
  GfxRenderer::Orientation orientation = GfxRenderer::Portrait;
  bool inverted = false;
} saved;
bool borderShown = false;  // under the render lock

constexpr int MAX_TARGETS = 32;
struct Targets {
  Rect rect[MAX_TARGETS];
  int count = 0;
  uint32_t page = 0;
} targets;

bool sameRect(const Rect& a, const Rect& b) {
  return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
}

bool contains(const Rect& r, const int x, const int y) {
  return x >= r.x && x < r.x + r.width && y >= r.y && y < r.y + r.height;
}

void fillTone(const GfxRenderer& renderer, const int x, const int y, const int width, const int height,
              const int level) {
  if (width <= 0 || height <= 0) return;
#if CROSSPOINT_GRAY_UI
  if (renderer.isGrayFrame()) {
    renderer.fillRect(x, y, width, height, true);
    renderer.tintGray(x, y, width, height, level);
    return;
  }
#endif
  renderer.fillRectDither(x, y, width, height, level >= 8 ? Color::DarkGray : Color::LightGray);
}

// Freed when it is put back: a press lasts a moment, and a wide control takes up to 100 KB. Without the memory the
// gray stays until the next full frame.
void savePage(const GfxRenderer& renderer, const Rect& rect) {
  const size_t bytes = renderer.getRegionByteSize(rect.x, rect.y, rect.width, rect.height);
  if (bytes == 0) return;
  saved.pixels = HalMemory::allocatePsram(bytes);
  if (!saved.pixels) {
    LOG_ERR("PRESS", "OOM: %u bytes", static_cast<unsigned>(bytes));
    return;
  }
  if (!renderer.copyRegionToBuffer(rect.x, rect.y, rect.width, rect.height, saved.pixels.get(), bytes)) {
    saved.pixels.reset();
    return;
  }
  saved.bytes = bytes;
  saved.rect = rect;
  saved.page = renderer.inkResetCount();
  saved.loans = renderer.frameBufferLoanCount();
  saved.orientation = renderer.getOrientation();
  saved.inverted = display.isInverted();
}

// False once another page was drawn, or the framebuffer lent out.
bool savedFits(const GfxRenderer& renderer) {
  return saved.pixels && renderer.hasFrameBuffer() && saved.page == renderer.inkResetCount() &&
         saved.loans == renderer.frameBufferLoanCount() && saved.orientation == renderer.getOrientation() &&
         saved.inverted == display.isInverted();
}

void putBack(const GfxRenderer& renderer) {
  borderShown = false;
  if (!saved.pixels) return;
  if (savedFits(renderer)) {
    const Rect& r = saved.rect;
#if CROSSPOINT_GRAY_UI
    // Outside a gray frame the copy would drop the gray levels of the whole page.
    const bool ownGrayFrame = !renderer.isGrayFrame() && renderer.beginGrayFrame();
#endif
    renderer.copyBufferToRegion(r.x, r.y, r.width, r.height, saved.pixels.get(), saved.bytes);
#if CROSSPOINT_GRAY_UI
    if (ownGrayFrame) renderer.endGrayFrame();
#endif
  }
  saved.pixels.reset();
}

bool isDark(const GfxRenderer& renderer, const Rect& rect) {
  int dark = 0;
  for (const int x : {rect.x + rect.width / 8, rect.x + rect.width * 7 / 8}) {
    for (const int y : {rect.y + rect.height / 8, rect.y + rect.height * 7 / 8}) dark += renderer.grayAt(x, y) >= 12;
  }
  return dark >= 3;
}

// Of a black control on paper.
int cornerRadius(const GfxRenderer& renderer, const Rect& rect) {
  int radius = 0;
#if CROSSPOINT_GRAY_UI
  const int most = std::min(rect.width, rect.height) / 2;
  while (radius < most && renderer.grayAt(rect.x + radius, rect.y) == KaftShade::PAPER) ++radius;
#endif
  return radius;
}

// In the opposite of the control's color. Inside a black control, where the paper around it would swallow a white line.
void drawContact(const GfxRenderer& renderer, const Rect& rect, const bool dark) {
  const int line = std::max(1, designToLogical(renderer, 3));
  const int inset = dark ? line : 0;
  const Rect r(rect.x + inset, rect.y + inset, rect.width - 2 * inset, rect.height - 2 * inset);
  if (r.width <= 2 * line || r.height <= 2 * line) return;
  borderShown = true;
  if (const int radius = dark ? cornerRadius(renderer, rect) - inset : 0; radius > 0) {
    renderer.drawRoundedRect(r.x, r.y, r.width, r.height, line, radius, false);
    return;
  }
  renderer.fillRect(r.x, r.y, r.width, line, !dark);
  renderer.fillRect(r.x, r.y + r.height - line, r.width, line, !dark);
  renderer.fillRect(r.x, r.y + line, line, r.height - 2 * line, !dark);
  renderer.fillRect(r.x + r.width - line, r.y + line, line, r.height - 2 * line, !dark);
}

// Under the render lock. Saves what the control looks like, then grays it: its background turns to the press gray, and
// its text and icon stay black, or white on a black control.
void tint(const GfxRenderer& renderer, const Rect& rect) {
  const auto clip = renderer.getClipRect();
  renderer.setClipRect(0, 0, renderer.getScreenWidth(), renderer.getScreenHeight());
  savePage(renderer, rect);
  bool dark = false;
#if CROSSPOINT_GRAY_UI
  if (renderer.isGrayFrame()) {
    dark = isDark(renderer, rect);
    uint8_t lut[16];
    for (int level = 0; level < 16; ++level) {
      // Gray text would vanish into the press gray.
      const int shown = !dark && level >= KaftShade::SECONDARY ? KaftShade::INK : level;
      lut[level] = static_cast<uint8_t>(dark ? std::min(shown, KaftShade::INTERACTION_PRESS)
                                             : std::max(shown, KaftShade::INTERACTION_PRESS));
    }
    renderer.remapGray(rect.x, rect.y, rect.width, rect.height, lut);
  } else
#endif
  {
    renderer.fillRectDither(rect.x, rect.y, rect.width, rect.height, Color::LightGray,
                            GfxRenderer::DitherMode::PreserveInk);
  }
  if (state.fingerOn()) drawContact(renderer, rect, dark);
  state.painted();
  renderer.setClipRect(clip[0], clip[1], clip[2], clip[3]);
}
}  // namespace

Token show(const GfxRenderer& renderer, const Rect& rect) {
  if (rect.width <= 0 || rect.height <= 0) return 0;
  const Token current = state.current();
  if (current != 0 && !state.held() && shownRenderer == &renderer && sameRect(shownRect, rect)) return current;
  renderer.powerUpSoon();
  RenderLock lock;
  shownRenderer = &renderer;
  shownRect = rect;
  const Token token = state.begin();
#if CROSSPOINT_GRAY_UI
  const bool ownGrayFrame = !renderer.isGrayFrame() && renderer.beginGrayFrame();
#endif
  putBack(renderer);
  tint(renderer, rect);
  renderer.displayBufferQuick();
#if CROSSPOINT_GRAY_UI
  if (ownGrayFrame) renderer.endGrayFrame();
#endif
  return token;
}

Token hold() { return state.hold(); }

void complete(const Token token) {
  if (state.complete(token)) activityManager.requestUpdate();
}

void cancel() {
  if (state.cancel()) activityManager.requestUpdate();
}

void settle() { state.finish(state.current()); }

void reset() { state.reset(); }

Pass::Pass(const bool touching) {
  if (state.beginPass(touching)) activityManager.pressLifted();
}

Pass::~Pass() { end(); }

void Pass::end() {
  if (ended_) return;
  ended_ = true;
  if (state.endPass()) activityManager.requestUpdate();
}

bool working() { return state.working(); }

bool framesWait() { return state.framesWait(); }

void restorePage(const GfxRenderer& renderer) {
  state.drawn();
  putBack(renderer);
}

void dropBorder(const GfxRenderer& renderer) {
  if (state.current() == 0 || state.fingerOn()) return;
  // The action may hold the lock. It is asked again, or draws the control itself.
  RenderLock lock(RenderLock::Mode::Try);
  if (!lock.ownsLock() || !borderShown || state.current() == 0 || shownRenderer != &renderer || !savedFits(renderer)) {
    return;
  }
#if CROSSPOINT_GRAY_UI
  const bool ownGrayFrame = !renderer.isGrayFrame() && renderer.beginGrayFrame();
#endif
  if (savedFits(renderer)) {  // still: a gray frame can start a new page
    putBack(renderer);
    tint(renderer, shownRect);
    renderer.displayBufferQuick();
  }
#if CROSSPOINT_GRAY_UI
  if (ownGrayFrame) renderer.endGrayFrame();
#endif
}

void redrawn(const GfxRenderer& renderer, const Rect& rect) {
  // Once in a frame: restorePage() has emptied `saved`.
  if (state.current() == 0 || saved.pixels || shownRenderer != &renderer || !sameRect(shownRect, rect)) return;
  tint(renderer, rect);
}

void drawBorder(const GfxRenderer& renderer, const Rect& rect) {
  if (rect.width <= 0 || rect.height <= 0) return;
  const int line = std::max(1, designToLogical(renderer, 2));
  fillTone(renderer, rect.x, rect.y, rect.width, line, KaftShade::INTERACTION_BORDER);
  fillTone(renderer, rect.x, rect.y + rect.height - line, rect.width, line, KaftShade::INTERACTION_BORDER);
  fillTone(renderer, rect.x, rect.y + line, line, rect.height - 2 * line, KaftShade::INTERACTION_BORDER);
  fillTone(renderer, rect.x + rect.width - line, rect.y + line, line, rect.height - 2 * line,
           KaftShade::INTERACTION_BORDER);
}

void target(const GfxRenderer& renderer, const Rect& rect, const bool border) {
  if (rect.width <= 0 || rect.height <= 0) return;
  if (border) drawBorder(renderer, rect);
  if (targets.page != renderer.inkResetCount()) clearTargets();
  targets.page = renderer.inkResetCount();
  redrawn(renderer, rect);
  for (int i = 0; i < targets.count; ++i) {
    if (sameRect(targets.rect[i], rect)) return;
  }
  if (targets.count < MAX_TARGETS) targets.rect[targets.count++] = rect;
}

void clearTargets() { targets.count = 0; }

void pressTarget(const GfxRenderer& renderer, const MappedInputManager& input) {
  static bool fingerDown = false;
  int x = 0;
  int y = 0;
  if (!input.wasScreenTouchPressed(x, y)) {
    if (!fingerDown || input.isScreenTouchHeld(x, y)) return;
    fingerDown = false;
    if (state.contact(false)) activityManager.pressLifted();
    // Lifted somewhere else: nothing was asked for. In a loop that blocks a pass, the gray would stay on.
    if (state.held() || state.current() == 0 || (input.wasScreenTapped(x, y) && contains(shownRect, x, y))) return;
    cancel();
    return;
  }
  fingerDown = true;
  state.contact(true);
  Rect hit;
  {
    // A frame in progress is about to change the screen: do not wait for it.
    RenderLock lock(RenderLock::Mode::Try);
    if (!lock.ownsLock() || targets.page != renderer.inkResetCount()) return;
    for (int i = targets.count - 1; i >= 0; --i) {  // the one drawn last lies on top
      const Rect& r = targets.rect[i];
      if (!contains(r, x, y)) continue;
      hit = r;
      break;
    }
  }
  show(renderer, hit);
}
}  // namespace inputfeedback
