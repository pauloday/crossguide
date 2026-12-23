#pragma once

#include <cstdint>

class GfxRenderer;
struct Rect;

namespace inputfeedback {
using Token = uint32_t;

Token show(const GfxRenderer& renderer, const Rect& rect);
Token hold();
void finish(Token token);
void finishCurrent();
void complete(Token token);
void completeCurrent();
void reset();
bool active();
void drawBorder(const GfxRenderer& renderer, const Rect& rect);
}
