// The map screen's path from a tile file to ink, on the host: the engine's own
// reader, projection and renderer over a real .tib tile, with a plain canvas.
//
// Set OFFLINE_MAPS_DIR to a folder tools/maps/build_map_tiles.py wrote to check
// every tile in it as well.
#include <gtest/gtest.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "IFileSource.h"
#include "MapLabels.h"
#include "MapModeMask.h"
#include "MapRegions.h"
#include "MapRenderer.h"
#include "MapStyleScale.h"
#include "MapStyleTable.h"
#include "MapTileGrid.h"
#include "MapTileSource.h"
#include "MapViewport.h"
#include "MapZoom.h"

namespace fs = std::filesystem;

namespace {
constexpr int SCREEN_W = 684;
constexpr int SCREEN_H = 1216;
constexpr float UI_SCALE = 1.5f;

class StdioFile : public IFileSource {
 public:
  ~StdioFile() override { close(); }
  bool open(const char* path) override {
    close();
    file_ = std::fopen(path, "rb");
    return file_ != nullptr;
  }
  int read(void* buf, const size_t len) override {
    return file_ ? static_cast<int>(std::fread(buf, 1, len, file_)) : -1;
  }
  bool seek(const uint32_t offset) override {
    return file_ && std::fseek(file_, static_cast<long>(offset), SEEK_SET) == 0;
  }
  void close() override {
    if (file_) std::fclose(file_);
    file_ = nullptr;
  }

 private:
  std::FILE* file_ = nullptr;
};

class CountingCanvas : public IMapCanvas {
 public:
  int lines = 0;
  int spans = 0;
  std::vector<std::string> texts;

  void drawLine(int, int, int, int, int, MapInk) override { ++lines; }
  void fillRoundedRect(int, int, int, int, int, MapInk) override {}
  void fillPolygon(const int*, const int*, int, MapInk) override {}
  void fillSpan(int, int, int, MapAreaTone) override { ++spans; }
  bool measureText(const char* utf8, const int sizePx, bool, int& w, int& h) override {
    w = static_cast<int>(std::strlen(utf8)) * sizePx / 2;
    h = sizePx;
    return w > 0;
  }
  void drawText(int, int, const char* utf8, int, bool, MapInk) override { texts.emplace_back(utf8); }
  bool drawTextRotated(int, int, const char* utf8, int, bool, MapInk, int, int, int, int, int) override {
    texts.emplace_back(utf8);
    return true;
  }
  void drawableRect(int& x, int& y, int& w, int& h) const override {
    x = y = 0;
    w = SCREEN_W;
    h = SCREEN_H;
  }
};

struct Frame {
  CountingCanvas canvas;
  MapViewport::TileRange range;
  uint32_t opened = 0;
  uint32_t corrupt = 0;
  uint32_t ways = 0;
};

// The same steps as OfflineMapActivity::drawMap().
Frame draw(const std::string& root, const double lat, const double lon, const int step) {
  Frame frame;
  StdioFile file;
  MapProjection projection;
  projection.reset(lat, lon, SCREEN_W / 2, SCREEN_H / 2, 0, MapViewport::mppMercFor(step, lat) / UI_SCALE);
  frame.range = MapViewport::tileRangeFor(projection, MapViewport::zoomStepAt(step).z, SCREEN_W, SCREEN_H);
  const MapStyle style = scaleMapStyle(mapStyleFor(MapRideMode::Tourist, step), UI_SCALE);
  auto source = std::make_unique<MapTileSource>(file, projection);
  auto labels = std::make_unique<MapLabelScratch>();
  MapTileSource::Config config;
  config.rootDir = root.c_str();
  config.z = frame.range.z;
  config.col0 = frame.range.col0;
  config.row0 = frame.range.row0;
  config.col1 = frame.range.col1;
  config.row1 = frame.range.row1;
  config.classMask = MapModeMasks{}.forMode(MapRideMode::Tourist, step);
  config.screenWidth = SCREEN_W;
  config.screenHeight = SCREEN_H;
  config.rejectMarginPx = mapStyleMaxStrokePx(style);
  source->begin(config);
  MapViewState state;
  state.markerX = SCREEN_W / 2;
  state.markerY = SCREEN_H / 2;
  state.zoomStep = static_cast<uint8_t>(step);
  MapRenderer::render(frame.canvas, *source, state, style, nullptr, nullptr, nullptr, labels.get());
  frame.opened = source->tilesOpened();
  frame.corrupt = source->corruptLayers();
  frame.ways = source->waysEmitted();
  return frame;
}

void tileCentre(const int z, const uint32_t col, const uint32_t row, double& lat, double& lon) {
  const double size = 2 * 20037508.342789244 / (1u << z);
  MapProjection::mercToLonLat(-20037508.342789244 + (col + 0.5) * size, 20037508.342789244 - (row + 0.5) * size, lat,
                              lon);
}
}  // namespace

TEST(OfflineMaps, DrawsARealTile) {
  double lat = 0, lon = 0;
  tileCentre(13, 4484, 2829, lat, lon);
  const Frame frame = draw(OFFLINE_MAPS_FIXTURES, lat, lon, 1);
  EXPECT_GT(frame.opened, 0u);
  EXPECT_EQ(frame.corrupt, 0u);
  EXPECT_GT(frame.ways, 0u);
  EXPECT_GT(frame.canvas.lines, 0);
}

TEST(OfflineMaps, EveryLevelFitsTheEngineLimits) {
  for (int level = 0; level < MapZoom::COUNT; ++level) {
    const uint8_t z = MapViewport::zoomStepAt(MapZoom::at(level).rung).z;
    for (const double lat : {0.0, 35.0, 48.0, 52.0}) {
      const double mpp = MapZoom::mercPerPx(level, lat) / UI_SCALE;
      MapProjection projection;
      projection.reset(lat, 5.0, SCREEN_W / 2, SCREEN_H / 2, 0, mpp);
      const auto range = MapViewport::tileRangeFor(projection, z, SCREEN_W, SCREEN_H);
      EXPECT_LE(range.count(), MapViewport::kMaxTiles) << "level " << level << " lat " << lat;
      // The far corner of a tile that only just reaches the screen.
      const double tilePx = 2 * 20037508.342789244 / (1u << z) / mpp;
      EXPECT_LT(tilePx + SCREEN_H + MapViewport::kMarginPx, 32767.0) << "level " << level << " lat " << lat;
    }
    if (level > 0) {
      EXPECT_GT(MapZoom::at(level).mpp, MapZoom::at(level - 1).mpp);
    }
  }
}

TEST(OfflineMaps, ScalesTheStyleButKeepsZeroAsOff) {
  EXPECT_EQ(scaleMapPx(0, 1.5f), 0);
  EXPECT_EQ(scaleMapPx(1, 1.5f), 2);
  EXPECT_EQ(scaleMapPx(10, 1.5f), 15);
  EXPECT_EQ(scaleMapPx(200, 1.5f), 255);
  EXPECT_EQ(scaleMapPx(1, 0.1f), 1);
}

TEST(OfflineMaps, DragDirectionWaitsForTravelAndFollowsTheDominantAxis) {
  using MapViewport::PanDirection;
  EXPECT_EQ(MapViewport::panDirectionForDrag(0, 0, 10), PanDirection::None);
  EXPECT_EQ(MapViewport::panDirectionForDrag(9, -9, 10), PanDirection::None);
  EXPECT_EQ(MapViewport::panDirectionForDrag(10, 2, 10), PanDirection::Right);
  EXPECT_EQ(MapViewport::panDirectionForDrag(-12, 2, 10), PanDirection::Left);
  EXPECT_EQ(MapViewport::panDirectionForDrag(2, -12, 10), PanDirection::Up);
  EXPECT_EQ(MapViewport::panDirectionForDrag(2, 12, 10), PanDirection::Down);
  EXPECT_EQ(MapViewport::panDirectionForDrag(10, 10, 10), PanDirection::Right);
  EXPECT_EQ(MapViewport::panDirectionForDrag(-10, -10, 10), PanDirection::Left);
}

TEST(OfflineMaps, FeedbackCornerStaysOppositeTheFingerInEveryOrientation) {
  using MapViewport::FeedbackCorner;
  EXPECT_EQ(MapViewport::feedbackCornerForContact(10, 10, 100, 200), FeedbackCorner::BottomRight);
  EXPECT_EQ(MapViewport::feedbackCornerForContact(90, 10, 100, 200), FeedbackCorner::BottomLeft);
  EXPECT_EQ(MapViewport::feedbackCornerForContact(10, 190, 100, 200), FeedbackCorner::TopRight);
  EXPECT_EQ(MapViewport::feedbackCornerForContact(90, 190, 100, 200), FeedbackCorner::TopLeft);
  EXPECT_EQ(MapViewport::feedbackCornerForContact(10, 10, 200, 100), FeedbackCorner::BottomRight);
  EXPECT_EQ(MapViewport::feedbackCornerForContact(190, 10, 200, 100), FeedbackCorner::BottomLeft);
  EXPECT_EQ(MapViewport::feedbackCornerForContact(10, 90, 200, 100), FeedbackCorner::TopRight);
  EXPECT_EQ(MapViewport::feedbackCornerForContact(190, 90, 200, 100), FeedbackCorner::TopLeft);
}

TEST(OfflineMaps, ParsesAnAreaFile) {
  MapRegion region;
  ASSERT_TRUE(MapRegions::parse("name=Monaco\r\nlat=43.7384\nlon=7.4246", region));
  EXPECT_EQ(region.name, "Monaco");
  EXPECT_DOUBLE_EQ(region.lat, 43.7384);
  EXPECT_DOUBLE_EQ(region.lon, 7.4246);
}

TEST(OfflineMaps, RejectsABrokenAreaFile) {
  MapRegion region;
  for (const char* text : {"", "name=A\nlat=1", "lat=1\nlon=2", "name=A\nlat=x\nlon=2", "name=A\nlat=95\nlon=2",
                           "name=A\nlat=1\nlon=nan", "name=A\nlat=1 2\nlon=3"}) {
    EXPECT_FALSE(MapRegions::parse(text, region)) << text;
  }
}

TEST(OfflineMaps, ReadsEveryTileTheBuilderWrote) {
  const char* root = std::getenv("OFFLINE_MAPS_DIR");
  if (!root) GTEST_SKIP() << "OFFLINE_MAPS_DIR is not set";
  int tiles = 0;
  uint32_t ways = 0;
  for (const auto& entry : fs::recursive_directory_iterator(fs::path(root) / "base")) {
    if (entry.path().extension() != ".tib") continue;
    const int z = std::stoi(entry.path().parent_path().parent_path().filename());
    const auto col = static_cast<uint32_t>(std::stoul(entry.path().parent_path().filename()));
    const auto row = static_cast<uint32_t>(std::stoul(entry.path().stem()));
    double lat = 0, lon = 0;
    tileCentre(z, col, row, lat, lon);
    const Frame frame = draw(root, lat, lon, z == 13 ? 1 : z == 12 ? 2 : 5);
    EXPECT_GT(frame.opened, 0u) << entry.path();
    EXPECT_EQ(frame.corrupt, 0u) << entry.path();
    ways += frame.ways;
    ++tiles;
  }
  EXPECT_GT(tiles, 0);
  EXPECT_GT(ways, 0u);
}

TEST(OfflineMaps, FindsEveryAreaTheBuilderWrote) {
  const char* root = std::getenv("OFFLINE_MAPS_DIR");
  if (!root) GTEST_SKIP() << "OFFLINE_MAPS_DIR is not set";
  int areas = 0;
  for (const auto& entry : fs::directory_iterator(fs::path(root) / "areas")) {
    std::ifstream in(entry.path());
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    MapRegion region;
    ASSERT_TRUE(MapRegions::parse(text, region)) << entry.path();
    const Frame frame = draw(root, region.lat, region.lon, 0);
    EXPECT_GT(frame.canvas.lines, 0) << region.name;
    EXPECT_FALSE(frame.canvas.texts.empty()) << region.name << " shows no names";
    ++areas;
  }
  EXPECT_GT(areas, 0);
}
