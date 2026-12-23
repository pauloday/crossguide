#include "InputFeedback.h"

#include <GfxRenderer.h>

#include <algorithm>
#include <atomic>

#include "activities/ActivityManager.h"
#include "activities/RenderLock.h"
#include "components/KaftShade.h"

namespace inputfeedback {
namespace {
constexpr uint32_t HELD = 0x80000000u;
constexpr uint32_t TOKEN_MASK = 0x7fffffffu;
std::atomic<uint32_t> state{0};
std::atomic<uint32_t> sequence{0};
const GfxRenderer* shownRenderer = nullptr;
Rect shownRect{};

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

void paintPress(const GfxRenderer& renderer, const Rect& rect) {
  renderer.powerUpSoon();
  RenderLock lock;
  const auto clip = renderer.getClipRect();
  renderer.setClipRect(0, 0, renderer.getScreenWidth(), renderer.getScreenHeight());
#if CROSSPOINT_GRAY_UI
  const bool ownGrayFrame = !renderer.isGrayFrame() && renderer.beginGrayFrame();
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
  renderer.fillRectDither(rect.x, rect.y, rect.width, rect.height, Color::LightGray,
                          GfxRenderer::DitherMode::PreserveInk);
  renderer.displayBufferQuick();
#endif
  renderer.setClipRect(clip[0], clip[1], clip[2], clip[3]);
}
}

Token show(const GfxRenderer& renderer, const Rect& rect) {
  if (rect.width <= 0 || rect.height <= 0) return 0;
  const uint32_t current = state.load(std::memory_order_acquire);
  if (current != 0 && (current & HELD) == 0 && shownRenderer == &renderer && sameRect(shownRect, rect)) {
    return current & TOKEN_MASK;
  }

  uint32_t token = (sequence.fetch_add(1, std::memory_order_relaxed) + 1) & TOKEN_MASK;
  if (token == 0) token = 1;
  shownRenderer = &renderer;
  shownRect = rect;
  state.store(token, std::memory_order_release);
  paintPress(renderer, rect);
  return token;
}

Token hold() {
  uint32_t current = state.load(std::memory_order_acquire);
  const uint32_t token = current & TOKEN_MASK;
  if (token != 0 && (current & HELD) == 0) {
    state.compare_exchange_strong(current, current | HELD, std::memory_order_acq_rel);
  }
  return token;
}

void finish(const Token token) {
  if (token == 0) return;
  uint32_t expected = token;
  if (state.compare_exchange_strong(expected, 0, std::memory_order_acq_rel)) activityManager.requestUpdate();
}

void finishCurrent() {
  const uint32_t current = state.load(std::memory_order_acquire);
  if ((current & HELD) == 0) finish(current & TOKEN_MASK);
}

void complete(const Token token) {
  if (token == 0) return;
  uint32_t expected = token;
  if (!state.compare_exchange_strong(expected, 0, std::memory_order_acq_rel)) {
    expected = token | HELD;
    if (!state.compare_exchange_strong(expected, 0, std::memory_order_acq_rel)) return;
  }
  activityManager.requestUpdate();
}

void completeCurrent() {
  complete(state.load(std::memory_order_acquire) & TOKEN_MASK);
}

void reset() {
  state.store(0, std::memory_order_release);
  shownRenderer = nullptr;
  shownRect = Rect();
}

bool active() { return state.load(std::memory_order_acquire) != 0; }

void drawBorder(const GfxRenderer& renderer, const Rect& rect) {
  if (rect.width <= 0 || rect.height <= 0) return;
  const int thickness = std::max(1, designToLogical(renderer, 2));
  fillTone(renderer, rect.x, rect.y, rect.width, thickness, KaftShade::INTERACTION_BORDER);
  fillTone(renderer, rect.x, rect.y + rect.height - thickness, rect.width, thickness, KaftShade::INTERACTION_BORDER);
  fillTone(renderer, rect.x, rect.y + thickness, thickness, rect.height - 2 * thickness,
           KaftShade::INTERACTION_BORDER);
  fillTone(renderer, rect.x + rect.width - thickness, rect.y + thickness, thickness, rect.height - 2 * thickness,
           KaftShade::INTERACTION_BORDER);
}

}  // namespace inputfeedback
