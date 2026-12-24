#pragma once

#include <cstdint>

#include "components/FeedbackState.h"

class GfxRenderer;
class MappedInputManager;
struct Rect;

// The gray shown on a control from the moment the finger lands. FeedbackState.h has the rules, docs/ui-feedback.md the
// ways to use it.
namespace inputfeedback {
// Loop task. Paints the press at once; the same rect again keeps its token.
Token show(const GfxRenderer& renderer, const Rect& rect);
// Keeps the current press until complete(), for a result that comes after this loop pass. Frames are drawn meanwhile.
Token hold();
void finish(Token token);
void finishCurrent();
void complete(Token token);  // any task
void completeCurrent();
void cancel();  // ends whatever is shown, held or not
void reset();   // the same for a new screen: asks for no frame

// Around one pass of the activity loop.
class Pass {
 public:
  explicit Pass(bool touching);
  ~Pass();
  Pass(const Pass&) = delete;
  Pass& operator=(const Pass&) = delete;
};

// Render task, holding the render lock.
bool framesWait();
// Takes the pressed gray off the framebuffer, for screens that draw only what changed.
void restorePage(const GfxRenderer& renderer);
void drawBorder(const GfxRenderer& renderer, const Rect& rect);

// Controls that are drawn without FreeInkUI and route their own taps. Each frame that draws one says where it is; the
// press is then shown for it by pressTarget(). `border`: outline it too, where it has no plate of its own.
void target(const GfxRenderer& renderer, const Rect& rect, bool border = false);
void clearTargets();  // for an overlay: what lies under it cannot be pressed
// Loop task. ActivityManager calls it on every pass, so only loops that block a pass need to.
void pressTarget(const GfxRenderer& renderer, const MappedInputManager& input);
}  // namespace inputfeedback
