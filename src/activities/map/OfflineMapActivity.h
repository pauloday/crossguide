#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "HalFileSource.h"
#include "MapCanvas.h"
#include "MapLabels.h"
#include "MapMarkers.h"
#include "MapPlaceSource.h"
#include "MapProjection.h"
#include "MapRegions.h"
#include "MapStyle.h"
#include "MapTileSource.h"
#include "MapViewport.h"
#include "MapZoom.h"
#include "activities/Activity.h"
#include "components/ContentMenu.h"

// OpenStreetMap from the card, north up: drag to move, + / - (or the page keys,
// or a pinch) to zoom. A tap opens the menu: the areas on the card, the markers and the icon
// strip. Holding a finger on the map marks the place.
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
  void saveState(JsonObject state) const override;
  void restoreMenu(JsonObjectConst state) override;
  bool repeat(const screenstate::Step& step, const std::string& child) override;
  std::string contentTitle() const override;
  bool fillsScreen() const override { return !menu_.isOpen(); }
  bool handleHomeGesture() override;
  navstrip::Place place() const override { return navstrip::Place::Map; }
  bool handleLightPanelGesture() override;

 private:
  // The place at the middle of the map (Web Mercator metres) and the zoom level (MapZoom.h), 0 = closest.
  struct View {
    double mercX = 0.0;
    double mercY = 0.0;
    int step = MapZoom::START;
    bool operator==(const View& o) const { return mercX == o.mercX && mercY == o.mercY && step == o.step; }
  };
  enum class MenuSheet { Main, Areas, Markers, Marker };
  enum Button { BUTTON_ZOOM_IN, BUTTON_ZOOM_OUT, BUTTON_COUNT };

  // Too big for a task stack, so allocated together while the screen is open.
  struct Engine {
    MapProjection projection;
    HalFileSource file;
    MapTileSource source{file, projection};
    HalFileSource placeFile;  // open at the same time as a tile
    MapPlaceSource places{placeFile, projection};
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
  // The area whose middle is nearest to what the map shows.
  int nearestRegion() const;
  void openMenu(MenuSheet sheet);
  void menuTile(int tile);
  void menuRow(int row);
  bool handleMenu();
  void leave();
  // Asks for the name first.
  void addMarker(double mercX, double mercY);
  void renameMarker(int index);
  bool isMarker(int index, const std::string& name) const;
  // `use` gets what was typed, with the render lock held.
  void askName(const std::string& initial, std::function<void(const std::string&)> use);
  void deleteMarker(int index);
  // Where its pin is drawn, its point at the bottom.
  Rect pinRect(const MapMarker& marker, const View& view) const;
  int markerAt(int x, int y) const;
  // The place under a point of the screen.
  void mercAt(int x, int y, double& mercX, double& mercY) const;
  double mercPerPx(const View& view) const;  // per logical pixel
  bool loadView();
  void saveView();

  // Points the projection at `view` and returns the tiles it needs.
  MapViewport::TileRange project(const View& view, MapProjection& projection) const;
  void drawMap(const View& view);
  void drawButtons() const;
  void drawMarkers(const View& view) const;
  void drawScale(const View& view) const;
  Rect scaleRect() const;

  std::unique_ptr<Engine> engine_;
  std::vector<MapRegion> regions_;
  std::vector<MapMarker> markers_;  // changed with the render lock held
  bool markersChanged_ = false;     // since the map was drawn
  MenuSheet menuSheet_ = MenuSheet::Main;
  int openMarker_ = 0;  // of MenuSheet::Marker
  BaseTheme::LibraryHeaderLayout stripHits_;  // without a map to show
  ContentMenu menu_{renderer, navstrip::Place::Map};

  // The loop task moves the view while the render task draws an earlier one.
  mutable std::mutex viewMutex_;
  View view_;
  bool viewChanged_ = false;
  View drawnView_;  // render task

  bool dragging_ = false;
  int dragStartX_ = 0;
  int dragStartY_ = 0;
  int dragX_ = 0;
  int dragY_ = 0;
};
