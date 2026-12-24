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
  uint32_t page = 0;  // GfxRenderer::inkResetCount() when it was painted
  GfxRenderer::Orientation orientation = GfxRenderer::Portrait;
  bool inverted = false;
} saved;

constexpr int MAX_TARGETS = 32;
struct Targets {
  Rect rect[MAX_TARGETS];
  int count = 0;
  uint32_t page = 0;
} targets;

bool sameRect(const Rect& a, const Rect& b) {
  return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height;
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
  saved.orientation = renderer.getOrientation();
  saved.inverted = display.isInverted();
}

void putBack(const GfxRenderer& renderer) {
  if (!saved.pixels) return;
  // Not over a page that was drawn since.
  if (saved.page == renderer.inkResetCount() && saved.orientation == renderer.getOrientation() &&
      saved.inverted == display.isInverted()) {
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

void paintPress(const GfxRenderer& renderer, const Rect& rect) {
  renderer.powerUpSoon();
  RenderLock lock;
  const auto clip = renderer.getClipRect();
  renderer.setClipRect(0, 0, renderer.getScreenWidth(), renderer.getScreenHeight());
#if CROSSPOINT_GRAY_UI
  const bool ownGrayFrame = !renderer.isGrayFrame() && renderer.beginGrayFrame();
  putBack(renderer);
  savePage(renderer, rect);
  if (renderer.isGrayFrame()) {
    uint8_t lut[16];
    for (int level = 0; level < 16; ++level) {
      lut[level] = static_cast<uint8_t>(std::max(level, KaftShade::INTERACTION_PRESS));
    }
    renderer.remapGray(rect.x, rect.y, rect.width, rect.height, lut);
  } else {
    renderer.fillRectDither(rect.x, rect.y, rect.width, rect.height, Color::LightGray,
                            GfxRenderer::DitherMode::PreserveInk);
  }
  renderer.displayBufferQuick();
  if (ownGrayFrame) renderer.endGrayFrame();
#else
  putBack(renderer);
  savePage(renderer, rect);
  renderer.fillRectDither(rect.x, rect.y, rect.width, rect.height, Color::LightGray,
                          GfxRenderer::DitherMode::PreserveInk);
  renderer.displayBufferQuick();
#endif
  state.painted();
  renderer.setClipRect(clip[0], clip[1], clip[2], clip[3]);
}
}  // namespace

Token show(const GfxRenderer& renderer, const Rect& rect) {
  if (rect.width <= 0 || rect.height <= 0) return 0;
  const Token current = state.current();
  if (current != 0 && !state.held() && shownRenderer == &renderer && sameRect(shownRect, rect)) return current;
  shownRenderer = &renderer;
  shownRect = rect;
  const Token token = state.begin();
  paintPress(renderer, rect);
  return token;
}

Token hold() { return state.hold(); }

void finish(const Token token) {
  if (state.finish(token)) activityManager.requestUpdate();
}

void finishCurrent() {
  if (!state.held()) finish(state.current());
}

void complete(const Token token) {
  if (state.complete(token)) activityManager.requestUpdate();
}

void completeCurrent() { complete(state.current()); }

void cancel() {
  if (state.cancel()) activityManager.requestUpdate();
}

void reset() { state.reset(); }

Pass::Pass(const bool touching) { state.beginPass(touching); }

Pass::~Pass() {
  if (state.endPass()) activityManager.requestUpdate();
}

bool framesWait() { return state.framesWait(); }

void restorePage(const GfxRenderer& renderer) {
  state.drawn();
  putBack(renderer);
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
  for (int i = 0; i < targets.count; ++i) {
    if (sameRect(targets.rect[i], rect)) return;
  }
  if (targets.count < MAX_TARGETS) targets.rect[targets.count++] = rect;
}

void clearTargets() { targets.count = 0; }

void pressTarget(const GfxRenderer& renderer, const MappedInputManager& input) {
  int x = 0;
  int y = 0;
  if (!input.wasScreenTouchPressed(x, y)) return;
  Rect hit;
  {
    // A frame in progress is about to change the screen: do not wait for it.
    RenderLock lock(RenderLock::Mode::Try);
    if (!lock.ownsLock() || targets.page != renderer.inkResetCount()) return;
    for (int i = targets.count - 1; i >= 0; --i) {  // the one drawn last lies on top
      const Rect& r = targets.rect[i];
      if (x < r.x || x >= r.x + r.width || y < r.y || y >= r.y + r.height) continue;
      hit = r;
      break;
    }
  }
  show(renderer, hit);
}
}  // namespace inputfeedback
