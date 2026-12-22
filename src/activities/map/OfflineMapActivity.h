#pragma once

#include <memory>
#include <mutex>
#include <vector>

#include "HalFileSource.h"
#include "MapCanvas.h"
#include "MapLabels.h"
#include "MapProjection.h"
#include "MapRegions.h"
#include "MapStyle.h"
#include "MapTileSource.h"
#include "MapViewport.h"
#include "MapZoom.h"
#include "activities/Activity.h"
#include "components/OptionPopup.h"

// OpenStreetMap from the card, north up: drag to move, + / - (or the page keys,
// or a pinch) to zoom, the list button to jump to one of the areas on the card.
// The drawing engine around this screen is ExplorInk's (licenses/borrowed-code.txt).
class OfflineMapActivity final : public Activity {
 public:
  OfflineMapActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("OfflineMap", renderer, mappedInput) {}

  void onEnter() override;
  void onExit() override;
  void prepareForSleep() override { saveView(); }
  void loop() override;
  void render(RenderLock&&) override;

 private:
  // The place at the middle of the map (Web Mercator metres) and the zoom level (MapZoom.h), 0 = closest.
  struct View {
    double mercX = 0.0;
    double mercY = 0.0;
    int step = MapZoom::START;
  };
  enum Button { BUTTON_AREAS, BUTTON_ZOOM_IN, BUTTON_ZOOM_OUT, BUTTON_COUNT };

  // Too big for a task stack, so allocated together while the screen is open.
  struct Engine {
    MapProjection projection;
    HalFileSource file;
    MapTileSource source{file, projection};
    MapLabelScratch labels;
    MapCanvas::Scratch text;
    MapStyle style;
  };

  Rect mapArea() const;  // logical
  Rect buttonRect(int button) const;
  Rect toPanel(const Rect& rect) const;
  View currentView() const;
  void moveTo(const View& view);
  void changeZoom(int delta);
  void showRegion(int index);
  void openRegionPicker();
  bool loadView();
  void saveView();

  // Points the projection at `view` and returns the tiles it needs.
  MapViewport::TileRange project(const View& view, MapProjection& projection) const;
  void drawMap(const View& view);
  void drawButtons() const;
  void drawScaleAndCredit(const View& view, const Rect& credit, const Rect& scale) const;
  Rect creditRect() const;
  Rect scaleRect() const;

  std::unique_ptr<Engine> engine_;
  std::vector<MapRegion> regions_;
  OptionPopup popup_;

  // The loop task moves the view while the render task draws an earlier one.
  mutable std::mutex viewMutex_;
  View view_;
  bool viewChanged_ = false;

  bool dragging_ = false;
  int dragStartX_ = 0;
  int dragStartY_ = 0;
  int dragX_ = 0;
  int dragY_ = 0;
};
