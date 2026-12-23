#include "OfflineMapActivity.h"

#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "CrossPointState.h"
#include "HapticFeedback.h"
#include "MapHatch.h"
#include "MapModeMask.h"
#include "MapPlaceLevels.h"
#include "MapPointMarks.h"
#include "MapRenderer.h"
#include "MapStyleScale.h"
#include "MapStyleTable.h"
#include "MapZoom.h"
#include "UiFontIds.h"
#include "activities/ActivityManager.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "components/MaskIcon.h"
#include "components/StatusMessage.h"
#include "components/UITheme.h"
#include "components/icons/controlCenterIcons.h"
#include "components/icons/kaftIcons.h"

namespace {
constexpr char VIEW_FILE[] = "/.crosspoint/map_view.txt";
// OpenStreetMap's licence asks for it; it is under the list of areas. Not translated.
constexpr char OSM_CREDIT[] = "© OpenStreetMap contributors";

// ExplorInk's three looks differ in what they leave out; this one keeps street names.
constexpr MapRideMode MAP_LOOK = MapRideMode::Tourist;
constexpr double MERC_LIMIT = 20037508.0;

// Design px (see designToLogical).
constexpr int BUTTON_SIZE = 44;
constexpr int BUTTON_ICON = 24;
constexpr int BUTTON_GAP = 8;
constexpr int EDGE = 16;
constexpr int SCALE_MAX_WIDTH = 96;
constexpr uint8_t MAX_STREET_NAMES = 10;
constexpr int PIN_SIZE = 42;
// Of the pin in icon_k_map, on its 24 px artboard: its point, and the middle and size of its hole.
constexpr int PIN_ART = 24;
constexpr int PIN_POINT = 22;
constexpr int PIN_HOLE_Y = 10;
constexpr int PIN_HOLE = 8;
constexpr int DRAG_MIN = 10;  // logical px; less than this is a tap

enum Tile { TILE_AREAS, TILE_MARKERS, TILE_ADD_MARKER, TILE_COUNT };
enum MarkerRow { ROW_RENAME, ROW_DELETE, ROW_COUNT };

bool contains(const Rect& r, const int x, const int y) {
  return x >= r.x && x < r.x + r.width && y >= r.y && y < r.y + r.height;
}

// For repeat(): a marker being added. The others are the number of the one being renamed.
constexpr int STEP_ADD = -1;

// The largest 1, 2 or 5 x 10^n metres that is at most `limit`.
int niceDistance(const double limit) {
  int best = 1;
  for (int decade = 1; decade <= 100000; decade *= 10) {
    for (const int factor : {1, 2, 5}) {
      if (decade * factor <= limit) best = decade * factor;
    }
  }
  return best;
}
}  // namespace

void OfflineMapActivity::onEnter() {
  Activity::onEnter();
  regions_ = MapRegions::load();
  markers_ = MapMarkers::load();
  if (!regions_.empty()) {
    engine_ = makeUniqueNoThrow<Engine>();
    if (!engine_) LOG_ERR("MAP", "OOM: map engine (%u bytes)", static_cast<unsigned>(sizeof(Engine)));
    if (!loadView()) showRegion(0);
    if (engine_) APP_STATE.viewing(CrossPointState::Content::Map);
  }
  requestUpdate();
}

void OfflineMapActivity::onExit() {
  saveView();
  menu_.release();
  engine_.reset();
  Activity::onExit();
}

bool OfflineMapActivity::loadView() {
  std::string text;
  if (!Storage.exists(VIEW_FILE) || !Storage.readFileToString("MAP", VIEW_FILE, 128, text)) return false;
  View view;
  if (std::sscanf(text.c_str(), "%lf %lf %d", &view.mercX, &view.mercY, &view.step) != 3) return false;
  if (!std::isfinite(view.mercX) || !std::isfinite(view.mercY)) return false;
  moveTo(view);
  viewChanged_ = false;
  return true;
}

void OfflineMapActivity::saveView() {
  if (!viewChanged_) return;
  const View view = currentView();
  char text[80];
  snprintf(text, sizeof(text), "%.3f %.3f %d\n", view.mercX, view.mercY, view.step);
  if (Storage.writeFile(VIEW_FILE, text)) {
    viewChanged_ = false;
  } else {
    LOG_ERR("MAP", "Could not save the map position");
  }
}

OfflineMapActivity::View OfflineMapActivity::currentView() const {
  const std::lock_guard<std::mutex> lock(viewMutex_);
  return view_;
}

void OfflineMapActivity::moveTo(const View& target) {
  View view = target;
  view.mercX = std::clamp(view.mercX, -MERC_LIMIT, MERC_LIMIT);
  view.mercY = std::clamp(view.mercY, -MERC_LIMIT, MERC_LIMIT);
  view.step = std::clamp(view.step, 0, MapZoom::COUNT - 1);
  // Mercator stretches towards the poles, so the widest rungs would need more tiles than the engine
  // tracks there.
  MapProjection projection;
  while (view.step > 0 && project(view, projection).count() > MapViewport::kMaxTiles) --view.step;
  {
    const std::lock_guard<std::mutex> lock(viewMutex_);
    view_ = view;
  }
  viewChanged_ = true;
  requestUpdate();
}

void OfflineMapActivity::changeZoom(const int delta) {
  View view = currentView();
  const int before = view.step;
  view.step = std::clamp(view.step + delta, 0, MapZoom::COUNT - 1);
  if (view.step != before) moveTo(view);
}

void OfflineMapActivity::showRegion(const int index) {
  if (index < 0 || index >= static_cast<int>(regions_.size())) return;
  View view = currentView();
  MapProjection::lonLatToMerc(regions_[index].lat, regions_[index].lon, view.mercX, view.mercY);
  moveTo(view);
}

int OfflineMapActivity::nearestRegion() const {
  const View view = currentView();
  int nearest = -1;
  double best = 0.0;
  for (size_t i = 0; i < regions_.size(); ++i) {
    double x = 0.0;
    double y = 0.0;
    MapProjection::lonLatToMerc(regions_[i].lat, regions_[i].lon, x, y);
    const double distance = std::hypot(x - view.mercX, y - view.mercY);
    if (nearest >= 0 && distance >= best) continue;
    nearest = static_cast<int>(i);
    best = distance;
  }
  return nearest;
}

void OfflineMapActivity::openMenu(const MenuSheet which) {
  menuSheet_ = which;
  ContentMenu::Sheet sheet;
  switch (which) {
    case MenuSheet::Main:
      sheet.tiles.resize(TILE_COUNT);
      sheet.tiles[TILE_AREAS] = {&icon_k_areas, tr(STR_MAP_AREAS)};
      sheet.tiles[TILE_MARKERS] = {&icon_k_map, tr(STR_MAP_MARKERS)};
      sheet.tiles[TILE_ADD_MARKER] = {&icon_k_add, tr(STR_MAP_ADD_MARKER)};
      if (const int region = nearestRegion(); region >= 0) sheet.foot = regions_[region].name;
      break;
    case MenuSheet::Areas:
      sheet.title = tr(STR_MAP_AREAS);
      for (const auto& region : regions_) sheet.rows.push_back({region.name, "", false});
      sheet.caption = OSM_CREDIT;
      break;
    case MenuSheet::Markers:
      sheet.title = tr(STR_MAP_MARKERS);
      for (const auto& marker : markers_) sheet.rows.push_back({marker.name, "", false});
      if (markers_.empty()) sheet.caption = tr(STR_MAP_MARKER_HINT);
      break;
    case MenuSheet::Marker:
      sheet.title = markers_[openMarker_].name;
      sheet.rows.resize(ROW_COUNT);
      sheet.rows[ROW_RENAME].label = tr(STR_RENAME);
      sheet.rows[ROW_DELETE].label = tr(STR_DELETE);
      break;
  }
  menu_.open(std::move(sheet));
  requestUpdate();
}

void OfflineMapActivity::menuTile(const int tile) {
  if (tile == TILE_AREAS) {
    openMenu(MenuSheet::Areas);
  } else if (tile == TILE_MARKERS) {
    openMenu(MenuSheet::Markers);
  } else if (tile == TILE_ADD_MARKER) {
    menu_.close();
    const View view = currentView();
    addMarker(view.mercX, view.mercY);
  }
}

void OfflineMapActivity::menuRow(const int row) {
  menu_.close();
  if (menuSheet_ == MenuSheet::Areas) {
    showRegion(row);
  } else if (menuSheet_ == MenuSheet::Markers) {
    View view = currentView();
    MapProjection::lonLatToMerc(markers_[row].lat, markers_[row].lon, view.mercX, view.mercY);
    moveTo(view);
  } else if (row == ROW_RENAME) {
    renameMarker(openMarker_);
  } else if (row == ROW_DELETE) {
    deleteMarker(openMarker_);
  }
}

bool OfflineMapActivity::handleMenu() {
  const auto choice = menu_.handleInput(*this, mappedInput);
  if (!choice.handled) return menu_.isOpen();
  dragging_ = false;
  requestUpdate();
  if (choice.tile >= 0 || choice.row >= 0 || choice.back || choice.toPlace) haptic_feedback::touchAction();
  if (choice.tile >= 0) {
    menuTile(choice.tile);
  } else if (choice.row >= 0) {
    menuRow(choice.row);
  } else if (choice.back) {
    openMenu(MenuSheet::Main);
  } else if (choice.toPlace) {
    if (choice.place == navstrip::Place::Map) {
      menu_.close();
    } else {
      menu_.leaveFor(choice.place);
    }
  }
  return true;
}

void OfflineMapActivity::addMarker(const double mercX, const double mercY) {
  char name[48];
  int number = static_cast<int>(markers_.size());
  const auto taken = [&name](const MapMarker& marker) { return marker.name == name; };
  do {
    snprintf(name, sizeof(name), tr(STR_MAP_MARKER_NUMBER), ++number);
  } while (std::any_of(markers_.begin(), markers_.end(), taken));
  char place[48];
  snprintf(place, sizeof(place), "%.3f %.3f", mercX, mercY);
  noteStep({screenstate::Step::Kind::Action, STEP_ADD, place});
  askName(name, [this, mercX, mercY](const std::string& typed) {
    MapMarker marker;
    marker.name = typed;
    MapProjection::mercToLonLat(mercX, mercY, marker.lat, marker.lon);
    markers_.insert(markers_.begin(), std::move(marker));  // the newest first
  });
}

void OfflineMapActivity::renameMarker(const int index) {
  noteStep({screenstate::Step::Kind::Action, index, markers_[index].name});
  askName(markers_[index].name, [this, index](const std::string& typed) { markers_[index].name = typed; });
}

// The place on the map is in its own file.
void OfflineMapActivity::saveState(const JsonObject state) const {
  if (!menu_.isOpen()) return;
  const JsonObject menu = state["menu"].to<JsonObject>();
  menu["sheet"] = static_cast<int>(menuSheet_);
  if (menuSheet_ == MenuSheet::Marker) {
    menu["marker"] = openMarker_;
    menu["name"] = markers_[openMarker_].name;
  }
  menu_.saveView(menu);
}

void OfflineMapActivity::restoreMenu(const JsonObjectConst state) {
  const JsonObjectConst menu = state["menu"];
  const int sheet = menu["sheet"] | -1;
  if (!engine_ || sheet < 0 || sheet > static_cast<int>(MenuSheet::Marker)) return;
  if (static_cast<MenuSheet>(sheet) == MenuSheet::Marker) {
    const int marker = menu["marker"] | -1;
    if (!isMarker(marker, menu["name"] | "")) return;
    openMarker_ = marker;
  }
  openMenu(static_cast<MenuSheet>(sheet));
  menu_.restoreView(menu);
}

bool OfflineMapActivity::repeat(const screenstate::Step& step, const std::string& child) {
  if (step.kind != screenstate::Step::Kind::Action) return Activity::repeat(step, child);
  if (step.index == STEP_ADD) {
    double mercX = 0.0;
    double mercY = 0.0;
    if (std::sscanf(step.what.c_str(), "%lf %lf", &mercX, &mercY) != 2) return false;
    addMarker(mercX, mercY);
    return true;
  }
  if (!isMarker(step.index, step.what)) return false;
  renameMarker(step.index);
  return true;
}

bool OfflineMapActivity::isMarker(const int index, const std::string& name) const {
  return index >= 0 && index < static_cast<int>(markers_.size()) && markers_[index].name == name;
}

void OfflineMapActivity::deleteMarker(const int index) {
  {
    RenderLock lock(*this);
    markers_.erase(markers_.begin() + index);
    markersChanged_ = true;
  }
  MapMarkers::save(markers_);
}

void OfflineMapActivity::askName(const std::string& initial, std::function<void(const std::string&)> use) {
  auto keyboard = makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, tr(STR_MAP_MARKER_NAME), initial,
                                                           MapMarkers::MAX_NAME);
  if (!keyboard) {
    LOG_ERR("MAP", "OOM: keyboard");
    return;
  }
  {
    RenderLock lock(*this);
    menu_.release();  // the keyboard paints the framebuffer
  }
  startActivityForResult(std::move(keyboard), [this, use = std::move(use)](const ActivityResult& result) {
    requestUpdate();
    if (result.isCancelled) return;
    const std::string& typed = std::get<KeyboardResult>(result.data).text;
    if (typed.find_first_not_of(' ') == std::string::npos) return;
    {
      RenderLock lock(*this);
      use(typed);
      markersChanged_ = true;
    }
    MapMarkers::save(markers_);
  });
}

bool OfflineMapActivity::handleHomeGesture() {
  if (!engine_) {
    leave();
  } else if (menu_.isOpen()) {
    menu_.close();
    requestUpdate();
  } else {
    openMenu(MenuSheet::Main);
  }
  return true;
}

bool OfflineMapActivity::handleLightPanelGesture() {
  if (!engine_) return false;
  return menu_.isOpen() || handleHomeGesture();
}

// Going back to the last content would open the map again when that is what it was.
void OfflineMapActivity::leave() {
  if (APP_STATE.lastContent == CrossPointState::Content::Map) {
    activityManager.goToLibrary();
  } else {
    onGoHome();
  }
}

void OfflineMapActivity::loop() {
  if (handleMenu()) return;
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    leave();
    return;
  }
  if (!engine_) {
    int x = 0;
    int y = 0;
    navstrip::Place place;
    if (mappedInput.wasScreenTapped(x, y) && stripHits_.placeAt(x, y, place) && place != navstrip::Place::Map) {
      haptic_feedback::touchAction();
      activityManager.goToPlace(place);
    }
    return;
  }

  float pinch = 1.0f;
  if (mappedInput.wasPinch(pinch)) {
    dragging_ = false;
    changeZoom(pinch > 1.0f ? -1 : 1);
    return;
  }
  if (mappedInput.wasPressed(MappedInputManager::Button::NavNext)) {
    changeZoom(-1);
    return;
  }
  if (mappedInput.wasPressed(MappedInputManager::Button::NavPrevious)) {
    changeZoom(1);
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Confirm)) {
    openMenu(MenuSheet::Main);
    return;
  }

  int x = 0;
  int y = 0;
  if (mappedInput.wasScreenTapped(x, y)) {
    dragging_ = false;
    for (int button = 0; button < BUTTON_COUNT; ++button) {
      if (!contains(buttonRect(button), x, y)) continue;
      haptic_feedback::touchAction();
      if (button == BUTTON_ZOOM_IN) changeZoom(-1);
      if (button == BUTTON_ZOOM_OUT) changeZoom(1);
      return;
    }
    haptic_feedback::touchAction();
    openMarker_ = markerAt(x, y);
    openMenu(openMarker_ >= 0 ? MenuSheet::Marker : MenuSheet::Main);
    return;
  }
  if (mappedInput.wasScreenLongPress(x, y)) {
    dragging_ = false;
    haptic_feedback::touchAction(true);
    double mercX = 0.0;
    double mercY = 0.0;
    mercAt(x, y, mercX, mercY);
    addMarker(mercX, mercY);
    return;
  }

  if (mappedInput.wasScreenTouchPressed(x, y)) {
    dragging_ = contains(mapArea(), x, y);
    dragStartX_ = dragX_ = x;
    dragStartY_ = dragY_ = y;
  } else if (dragging_ && mappedInput.isScreenTouchHeld(x, y)) {
    dragX_ = x;
    dragY_ = y;
  }
  if (dragging_ && mappedInput.wasScreenTouchReleased()) {
    dragging_ = false;
    const int dx = dragX_ - dragStartX_;
    const int dy = dragY_ - dragStartY_;
    if (std::abs(dx) < DRAG_MIN && std::abs(dy) < DRAG_MIN) return;
    View view = currentView();
    const double scale = mercPerPx(view);
    view.mercX -= dx * scale;
    view.mercY += dy * scale;
    moveTo(view);
  }
}

std::string OfflineMapActivity::contentTitle() const {
  const int region = nearestRegion();
  return region >= 0 ? regions_[region].name : std::string();
}

Rect OfflineMapActivity::mapArea() const {
  return Rect(0, 0, renderer.getScreenWidth(), renderer.getScreenHeight());
}

Rect OfflineMapActivity::buttonRect(const int button) const {
  const int size = designToLogical(renderer, BUTTON_SIZE);
  const int step = size + designToLogical(renderer, BUTTON_GAP);
  const int edge = designToLogical(renderer, EDGE);
  const Rect area = mapArea();
  return Rect(area.x + area.width - edge - size, area.y + area.height - edge - size - (BUTTON_COUNT - 1 - button) * step,
              size, size);
}

Rect OfflineMapActivity::scaleRect() const {
  const int pad = designToLogical(renderer, 4);
  const int height = renderer.getLineHeight(UI_CAPTION_FONT_ID) + 3 * pad;
  return Rect(0, renderer.getScreenHeight() - height, designToLogical(renderer, SCALE_MAX_WIDTH) + 2 * pad, height);
}

double OfflineMapActivity::mercPerPx(const View& view) const {
  double lat = 0.0;
  double lon = 0.0;
  MapProjection::mercToLonLat(view.mercX, view.mercY, lat, lon);
  return MapZoom::mercPerPx(view.step, lat);
}

void OfflineMapActivity::mercAt(const int x, const int y, double& mercX, double& mercY) const {
  const View view = currentView();
  const Rect area = mapArea();
  const double scale = mercPerPx(view);
  mercX = view.mercX + (x - area.x - area.width / 2) * scale;
  mercY = view.mercY - (y - area.y - area.height / 2) * scale;
}

Rect OfflineMapActivity::pinRect(const MapMarker& marker, const View& view) const {
  double mercX = 0.0;
  double mercY = 0.0;
  MapProjection::lonLatToMerc(marker.lat, marker.lon, mercX, mercY);
  const Rect area = mapArea();
  const double scale = mercPerPx(view);
  // Far off the screen is enough for a marker of another area.
  const auto px = [scale](const double merc) { return static_cast<int>(std::clamp(merc / scale, -10000.0, 10000.0)); };
  const int size = designToLogical(renderer, PIN_SIZE);
  return Rect(area.x + area.width / 2 + px(mercX - view.mercX) - size / 2,
              area.y + area.height / 2 - px(mercY - view.mercY) - size * PIN_POINT / PIN_ART, size, size);
}

int OfflineMapActivity::markerAt(const int x, const int y) const {
  const View view = currentView();
  const int margin = std::max(0, designToLogical(renderer, BUTTON_SIZE) - designToLogical(renderer, PIN_SIZE)) / 2;
  for (size_t i = 0; i < markers_.size(); ++i) {
    const Rect pin = pinRect(markers_[i], view);
    if (contains(Rect(pin.x - margin, pin.y - margin, pin.width + 2 * margin, pin.height + 2 * margin), x, y)) {
      return static_cast<int>(i);
    }
  }
  return -1;
}

Rect OfflineMapActivity::toPanel(const Rect& rect) const {
  const float scale = renderer.uiScale();
  const auto px = [scale](const int v) { return static_cast<int>(std::lround(v * scale)); };
  const int x = px(rect.x);
  const int y = px(rect.y);
  return Rect(x, y, px(rect.x + rect.width) - x, px(rect.y + rect.height) - y);
}

MapViewport::TileRange OfflineMapActivity::project(const View& view, MapProjection& projection) const {
  double lat = 0.0;
  double lon = 0.0;
  MapProjection::mercToLonLat(view.mercX, view.mercY, lat, lon);
  const Rect area = toPanel(mapArea());
  projection.reset(lat, lon, static_cast<int16_t>(area.x + area.width / 2),
                   static_cast<int16_t>(area.y + area.height / 2), 0,
                   MapZoom::mercPerPx(view.step, lat) / renderer.uiScale());
  return MapViewport::tileRangeFor(projection, MapViewport::zoomStepAt(MapZoom::at(view.step).rung).z, area.x + area.width,
                                   area.y + area.height);
}

void OfflineMapActivity::drawMap(const View& view) {
  Engine& e = *engine_;
  const Rect area = toPanel(mapArea());
  const MapViewport::TileRange range = project(view, e.projection);
  const MapZoom::Level& zoom = MapZoom::at(view.step);
  e.style = scaleMapStyle(mapStyleFor(MAP_LOOK, zoom.rung), renderer.uiScale());
  widenMapRoads(e.style, zoom.lineScale);
  // The style allows for a rider's glance at a small screen; this one is for reading.
  if (e.style.roadLabelMax > 0) e.style.roadLabelMax = MAX_STREET_NAMES;

  Rect kept[BUTTON_COUNT + 1];
  for (int button = 0; button < BUTTON_COUNT; ++button) kept[button] = toPanel(buttonRect(button));
  kept[BUTTON_COUNT] = toPanel(scaleRect());

  const GfxRenderer::PhysicalScope physical(renderer);
  MapCanvas canvas(renderer, area, e.text);
  for (const Rect& rect : kept) canvas.reserve(rect);

  MapViewState state;
  state.markerX = static_cast<int16_t>(area.x + area.width / 2);
  state.markerY = static_cast<int16_t>(area.y + area.height / 2);
  state.zoomStep = zoom.rung;

  MapTileSource::Config config;
  config.rootDir = MapRegions::ROOT;
  config.z = range.z;
  config.col0 = range.col0;
  config.row0 = range.row0;
  config.col1 = range.col1;
  config.row1 = range.row1;
  config.classMask = MapModeMasks{}.forMode(MAP_LOOK, zoom.rung);
  config.screenWidth = static_cast<int16_t>(area.x + area.width);
  config.screenHeight = static_cast<int16_t>(area.y + area.height);
  config.rejectMarginPx = mapStyleMaxStrokePx(e.style);

  const MapPlaceLevels::Shown shown = MapPlaceLevels::at(view.step);
  MapPlaceSource::Config places;
  places.rootDir = MapRegions::ROOT;
  places.screenWidth = config.screenWidth;
  places.screenHeight = config.screenHeight;
  places.marginPx = MapPointMarks::reachPx(e.style);
  places.safetyCategories = shown.categories;
  places.safetyRankMax = shown.rankMax;
  if (e.style.pointsLandmarkEnabled) {
    places.landmarkCategories = (1u << kLandmarkCategoryCount) - 2;  // all but Unknown
    places.landmarkRankMax = e.style.pointLandmarkRankMax;
    places.landmarkNames = e.style.pointLabelPx > 0;
  }
  e.places.begin(places);

  // A layer's checksum is only known to be wrong once its geometry has been drawn. Draw again without it.
  for (int attempt = 0; attempt < 2; ++attempt) {
    renderer.fillRect(area.x, area.y, area.width, area.height, false);
    e.source.begin(config);
    MapRenderer::render(canvas, e.source, state, e.style, nullptr, nullptr, nullptr, &e.labels, &e.places);
    if (e.source.corruptLayers() == 0) break;
    LOG_ERR("MAP", "%u damaged map layers", static_cast<unsigned>(e.source.corruptLayers()));
    config.knownBadLayers = e.source.failedLayerMask();
  }
  if (e.places.damagedParts() > 0) {
    LOG_ERR("MAP", "%u damaged parts of place files", static_cast<unsigned>(e.places.damagedParts()));
  }
  // Hatched: nothing on the card for this square.
  const uint32_t missing = e.source.unavailableMask();
  for (uint32_t i = 0; i < std::min(range.count(), MapViewport::kMaxTiles); ++i) {
    if ((missing & (1u << i)) != 0) MapHatch::drawTile(canvas, e.projection, range.z, range.colAt(i), range.rowAt(i));
  }
}

void OfflineMapActivity::drawMarkers(const View& view) const {
  const Rect area = mapArea();
  const int border = designToLogical(renderer, 2);
  const auto art = [this](const Rect& pin, const int dx, const int dy, const bool black) {
    drawMaskIcon(renderer, icon_k_map.ink, KAFT_ICON_SRC, KAFT_ICON_SRC, true, pin.x + dx, pin.y + dy, pin.width,
                 pin.height, black);
  };
  // Backwards, so that the one a tap finds first is on top.
  for (auto marker = markers_.rbegin(); marker != markers_.rend(); ++marker) {
    const Rect pin = pinRect(*marker, view);
    if (pin.x + pin.width < area.x || pin.x > area.x + area.width || pin.y + pin.height < area.y ||
        pin.y > area.y + area.height) {
      continue;
    }
    // A white edge sets the pin apart from the map.
    for (int dx = -border; dx <= border; dx += border) {
      for (int dy = -border; dy <= border; dy += border) art(pin, dx, dy, false);
    }
    const int hole = pin.width * PIN_HOLE / PIN_ART;
    renderer.fillRoundedRect(pin.x + (pin.width - hole) / 2, pin.y + pin.height * PIN_HOLE_Y / PIN_ART - hole / 2, hole,
                             hole, hole / 2, Color::White);
    art(pin, 0, 0, true);
  }
}

void OfflineMapActivity::drawButtons() const {
  const View view = currentView();
  const int icon = designToLogical(renderer, BUTTON_ICON);
  const int radius = designToLogical(renderer, 8);
  const int border = std::max(1, designToLogical(renderer, 1));
  for (int button = 0; button < BUTTON_COUNT; ++button) {
    const Rect r = buttonRect(button);
    renderer.fillRoundedRect(r.x, r.y, r.width, r.height, radius, Color::Black);
    renderer.fillRoundedRect(r.x + border, r.y + border, r.width - 2 * border, r.height - 2 * border, radius - border,
                             Color::White);
    const MaskArt& art = button == BUTTON_ZOOM_IN ? icon_cc_plus : icon_cc_minus;
    const int x = r.x + (r.width - icon) / 2;
    const int y = r.y + (r.height - icon) / 2;
    const bool atLimit = (button == BUTTON_ZOOM_IN && view.step == 0) ||
                         (button == BUTTON_ZOOM_OUT && view.step == MapZoom::COUNT - 1);
    if (atLimit) {
      drawMaskIcon(renderer, art.ink, KAFT_ICON_SRC, KAFT_ICON_SRC, true, x, y, icon, icon, true, 5);
    } else {
      drawMaskArt(renderer, art, KAFT_ICON_SRC, x, y, icon);
    }
  }
}

void OfflineMapActivity::drawScale(const View& view) const {
  const Rect scale = scaleRect();
  const int pad = designToLogical(renderer, 4);
  const double metresPerPx = MapZoom::at(view.step).mpp;  // per logical pixel
  const int metres = niceDistance(designToLogical(renderer, SCALE_MAX_WIDTH) * metresPerPx);
  const int bar = static_cast<int>(std::lround(metres / metresPerPx));
  char text[16];
  if (metres >= 1000) {
    snprintf(text, sizeof(text), "%d km", metres / 1000);
  } else {
    snprintf(text, sizeof(text), "%d m", metres);
  }
  renderer.fillRect(scale.x, scale.y, std::max(bar, renderer.getTextWidth(UI_CAPTION_FONT_ID, text)) + 2 * pad,
                    scale.height, false);
  renderer.drawText(UI_CAPTION_FONT_ID, scale.x + pad, scale.y + pad / 2, text);
  const int line = std::max(1, designToLogical(renderer, 2));
  const int y = scale.y + scale.height - pad;
  renderer.fillRect(scale.x + pad, y - line, bar, line);
  renderer.fillRect(scale.x + pad, y - 2 * pad, line, 2 * pad);
  renderer.fillRect(scale.x + pad + bar - line, y - 2 * pad, line, 2 * pad);
}

void OfflineMapActivity::render(RenderLock&&) {
  if (engine_) {
    const View view = currentView();
    if (!menu_.pageReady(view == drawnView_ && !markersChanged_)) {
      const unsigned long start = millis();
      renderer.clearScreen();
      drawMap(view);
      drawMarkers(view);
      drawScale(view);
      drawButtons();
      drawnView_ = view;
      markersChanged_ = false;
      LOG_INF("MAP", "Drew zoom step %d from %u tiles (%u missing) and %u places in %lu ms", view.step,
              static_cast<unsigned>(engine_->source.tilesOpened()),
              static_cast<unsigned>(engine_->source.tilesUnavailable()),
              static_cast<unsigned>(engine_->places.placesEmitted()), millis() - start);
    }
    menu_.finishFrame();
    renderer.displayBuffer();
    return;
  }

  renderer.clearScreen();
  const auto& metrics = UITheme::getInstance().getMetrics();
  if (GUI.hasLibraryHeader()) {
    GUI.drawLibraryHeader(renderer,
                          Rect{0, metrics.topPadding, renderer.getScreenWidth(), GUI.libraryHeaderHeight(renderer)},
                          nullptr, /*divider=*/true, navstrip::Place::Map, stripHits_);
  } else {
    GUI.drawHeader(renderer, Rect{0, metrics.topPadding, renderer.getScreenWidth(), metrics.headerHeight}, tr(STR_MAPS));
  }
  if (regions_.empty()) {
    drawMessageScreen(renderer, MessageIcon::SdCard, tr(STR_MAPS_EMPTY), tr(STR_MAPS_EMPTY_BODY), nullptr, true);
  } else {
    drawMessageScreen(renderer, MessageIcon::Error, tr(STR_MEMORY_ERROR), nullptr, nullptr, true);
  }
  renderer.displayBuffer();
}
