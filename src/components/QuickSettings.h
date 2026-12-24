#pragma once

#include <functional>

#include "activities/Activity.h"
#include "components/FeedbackState.h"
#include "components/themes/BaseTheme.h"

class GfxRenderer;
class MappedInputManager;

// The light sliders and the quick tiles (Wi-Fi, invert, Bluetooth) under the icon strip. Part of every menu over a
// book, map or wiki article, and what a swipe down from the top edge shows over the other screens.
class QuickSettings {
 public:
  enum class Result : uint8_t {
    None,  // the input was not for this
    Used,  // nothing to redraw
    Redraw,
    Warmth,    // auto warmth owns the warmth: the host opens its settings (openScreen)
    Networks,  // Wi-Fi has no saved network: the host opens the list (openScreen)
  };

  explicit QuickSettings(GfxRenderer& renderer) : renderer_(renderer) {}
  ~QuickSettings();

  // Logical y where it ends. It starts under the icon strip.
  static int bottom(const GfxRenderer& renderer);
  // Render task.
  void draw() const;
  // Loop task, once per frame while it is on screen.
  Result handleInput(const MappedInputManager& input);
  void stepBrightness(int delta);
  void toggleLight();
  // Saves what was changed here. Also done when this goes away.
  void save();

  static bool opensScreen(Result result) { return result == Result::Warmth || result == Result::Networks; }
  // The screen of Result::Warmth or Networks, over `host`. The framebuffer is the screen's from here on; `closed` runs
  // once it is gone.
  static void openScreen(Activity& host, Result which, GfxRenderer& renderer, MappedInputManager& input,
                         std::function<void()> closed = {});

 private:
  enum Slider { BRIGHTNESS, WARMTH, SLIDERS };

  static BaseTheme::ControlCenterSpec spec();
  void set(int slider, int percent);
  Result tapped(int x, int y);
  Result runTile(int tile);

  GfxRenderer& renderer_;
  int dragging_ = -1;                 // a Slider
  inputfeedback::Token joining_ = 0;  // the press of the Wi-Fi tile while the network is being joined
  bool brightnessChanged_ = false;
  bool warmthChanged_ = false;  // auto warmth moves it too, which is not saved
  bool lightChanged_ = false;   // the light may be off while the saved choice is on
};
