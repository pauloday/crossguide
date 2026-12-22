#include "OfflineMapActivity.h"

#include <HalStorage.h>
#include <I18n.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "HapticFeedback.h"
#include "MapHatch.h"
#include "MapModeMask.h"
#include "MapRenderer.h"
#include "MapStyleScale.h"
#include "MapStyleTable.h"
#include "MapZoom.h"
#include "components/MaskIcon.h"
#include "components/StatusMessage.h"
#include "components/UITheme.h"
#include "components/icons/controlCenterIcons.h"
#include "components/icons/kaftIcons.h"
#include "UiFontIds.h"

namespace {
constexpr char VIEW_FILE[] = "/.crosspoint/map_view.txt";
// Required wherever OpenStreetMap data is shown; not translated.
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
constexpr int DRAG_MIN = 10;  // logical px; less than this is a tap

bool contains(const Rect& r, const int x, const int y) {
  return x >= r.x && x < r.x + r.width && y >= r.y && y < r.y + r.height;
}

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
  if (!regions_.empty()) {
    engine_ = makeUniqueNoThrow<Engine>();
    if (!engine_) LOG_ERR("MAP", "OOM: map engine (%u bytes)", static_cast<unsigned>(sizeof(Engine)));
    if (!loadView()) showRegion(0);
  }
  requestUpdate();
}

void OfflineMapActivity::onExit() {
  saveView();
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
  snprintf(text, sizeof(text), "%.1f %.1f %d\n", view.mercX, view.mercY, view.step);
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

void OfflineMapActivity::openRegionPicker() {
  std::vector<std::string> names;
  names.reserve(regions_.size());
  for (const MapRegion& region : regions_) names.push_back(region.name);
  popup_.show(StrId::STR_MAPS, std::move(names), 0, [this](const int index) { showRegion(index); });
  requestUpdate();
}

void OfflineMapActivity::loop() {
  if (popup_.handleInput(mappedInput, [this] { requestUpdate(); })) {
    dragging_ = false;
    return;
  }
  if (mappedInput.wasReleased(MappedInputManager::Button::Back)) {
    onGoHome();
    return;
  }
  if (!engine_) return;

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
    openRegionPicker();
    return;
  }

  int x = 0;
  int y = 0;
  if (mappedInput.wasScreenTapped(x, y)) {
    dragging_ = false;
    for (int button = 0; button < BUTTON_COUNT; ++button) {
      if (!contains(buttonRect(button), x, y)) continue;
      haptic_feedback::touchAction();
      if (button == BUTTON_AREAS) openRegionPicker();
      if (button == BUTTON_ZOOM_IN) changeZoom(-1);
      if (button == BUTTON_ZOOM_OUT) changeZoom(1);
      break;
    }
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
    double lat = 0.0;
    double lon = 0.0;
    MapProjection::mercToLonLat(view.mercX, view.mercY, lat, lon);
    const double mercPerPx = MapZoom::mercPerPx(view.step, lat);  // per logical pixel
    view.mercX -= dx * mercPerPx;
    view.mercY += dy * mercPerPx;
    moveTo(view);
  }
}

Rect OfflineMapActivity::mapArea() const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int top = metrics.topPadding + metrics.headerHeight;
  return Rect(0, top, renderer.getScreenWidth(), renderer.getScreenHeight() - top);
}

Rect OfflineMapActivity::buttonRect(const int button) const {
  const int size = designToLogical(renderer, BUTTON_SIZE);
  const int step = size + designToLogical(renderer, BUTTON_GAP);
  const int edge = designToLogical(renderer, EDGE);
  const Rect area = mapArea();
  return Rect(area.x + area.width - edge - size, area.y + area.height - edge - size - (BUTTON_COUNT - 1 - button) * step,
              size, size);
}

Rect OfflineMapActivity::creditRect() const {
  const int pad = designToLogical(renderer, 4);
  const int width = renderer.getTextWidth(UI_CAPTION_FONT_ID, OSM_CREDIT) + 2 * pad;
  const int height = renderer.getLineHeight(UI_CAPTION_FONT_ID) + 2 * pad;
  return Rect(0, renderer.getScreenHeight() - height, width, height);
}

Rect OfflineMapActivity::scaleRect() const {
  const int pad = designToLogical(renderer, 4);
  const Rect credit = creditRect();
  const int height = renderer.getLineHeight(UI_CAPTION_FONT_ID) + 3 * pad;
  return Rect(0, credit.y - height, designToLogical(renderer, SCALE_MAX_WIDTH) + 2 * pad, height);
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

  Rect kept[BUTTON_COUNT + 2];
  for (int button = 0; button < BUTTON_COUNT; ++button) kept[button] = toPanel(buttonRect(button));
  kept[BUTTON_COUNT] = toPanel(creditRect());
  kept[BUTTON_COUNT + 1] = toPanel(scaleRect());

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

  // A layer's checksum is only known to be wrong once its geometry has been drawn. Draw again without it.
  for (int attempt = 0; attempt < 2; ++attempt) {
    renderer.fillRect(area.x, area.y, area.width, area.height, false);
    e.source.begin(config);
    MapRenderer::render(canvas, e.source, state, e.style, nullptr, nullptr, nullptr, &e.labels);
    if (e.source.corruptLayers() == 0) break;
    LOG_ERR("MAP", "%u damaged map layers", static_cast<unsigned>(e.source.corruptLayers()));
    config.knownBadLayers = e.source.failedLayerMask();
  }
  // Hatched: nothing on the card for this square.
  const uint32_t missing = e.source.unavailableMask();
  for (uint32_t i = 0; i < std::min(range.count(), MapViewport::kMaxTiles); ++i) {
    if ((missing & (1u << i)) != 0) MapHatch::drawTile(canvas, e.projection, range.z, range.colAt(i), range.rowAt(i));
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
    const MaskArt& art = button == BUTTON_AREAS     ? icon_k_list
                         : button == BUTTON_ZOOM_IN ? icon_cc_plus
                                                    : icon_cc_minus;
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

void OfflineMapActivity::drawScaleAndCredit(const View& view, const Rect& credit, const Rect& scale) const {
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
  renderer.fillRect(credit.x, credit.y, credit.width, credit.height, false);
  renderer.drawText(UI_CAPTION_FONT_ID, credit.x + pad, credit.y + pad, OSM_CREDIT);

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
  if (popup_.processRender(renderer, mappedInput)) return;

  renderer.clearScreen();
  const auto& metrics = UITheme::getInstance().getMetrics();
  GUI.drawHeader(renderer, Rect{0, metrics.topPadding, renderer.getScreenWidth(), metrics.headerHeight}, tr(STR_MAPS));
  if (engine_) {
    const unsigned long start = millis();
    const View view = currentView();
    drawMap(view);
    drawScaleAndCredit(view, creditRect(), scaleRect());
    drawButtons();
    LOG_INF("MAP", "Drew zoom step %d from %u tiles (%u missing) in %lu ms", view.step,
            static_cast<unsigned>(engine_->source.tilesOpened()),
            static_cast<unsigned>(engine_->source.tilesUnavailable()), millis() - start);
  } else if (regions_.empty()) {
    drawMessageScreen(renderer, MessageIcon::SdCard, tr(STR_MAPS_EMPTY), tr(STR_MAPS_EMPTY_BODY), nullptr, true);
  } else {
    drawMessageScreen(renderer, MessageIcon::Error, tr(STR_MEMORY_ERROR), nullptr, nullptr, true);
  }
  renderer.displayBuffer();
}
