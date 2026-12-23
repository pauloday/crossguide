#pragma once

#include <cstdint>
#include <string>

class GfxRenderer;

// The page kept on screen while the reader is off ("Leave the page as it is"): a header over its top names what is
// shown and says "Off", "Loading" while the reader starts, or "Asleep" while only the screen sleeps and sound plays on.
// The first real screen replaces it.
// The whole picture is kept on the memory card, so that a start only redraws the pixels that change.
namespace sleeppage {

enum class State : uint8_t { Asleep, Off, Loading };

// True when this sleep keeps the page.
bool wanted(bool fromTimeout);

// Paints the header over the current frame and shows it. `fullPage`: content that reaches the top edge gets a low
// header with a line under it; else the header is as high as the status row it covers.
void show(GfxRenderer& renderer, const std::string& title, bool fullPage, State state);
// Changes the word at the right end only.
void showState(GfxRenderer& renderer, State state, bool wait = true);

bool save(const GfxRenderer& renderer);
void discard();
// Puts the saved picture back in the renderer and tells the display that the panel shows it. False when there is no
// usable picture.
bool restore(GfxRenderer& renderer);

}  // namespace sleeppage
