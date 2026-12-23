#include "InputFeedback.h"

#include <GfxRenderer.h>

#include <algorithm>

#include "components/MaskIcon.h"

namespace inputfeedback {

void drawContactBorder(GfxRenderer& renderer) {
  int top = 0;
  int right = 0;
  int bottom = 0;
  int left = 0;
  renderer.getOrientedViewableTRBL(&top, &right, &bottom, &left);
  const int width = renderer.getScreenWidth() - left - right;
  const int height = renderer.getScreenHeight() - top - bottom;
  if (width <= 0 || height <= 0) return;

  const int outer = std::max(1, designToLogical(renderer, 3));
  const int inner = std::max(1, designToLogical(renderer, 2));
  renderer.drawRect(left, top, width, height, outer, true);
  if (width <= 2 * outer || height <= 2 * outer) return;
  renderer.drawRect(left + outer, top + outer, width - 2 * outer, height - 2 * outer, inner, false);
}

}  // namespace inputfeedback
