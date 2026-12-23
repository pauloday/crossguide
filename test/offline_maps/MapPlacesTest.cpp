// Place files (docs/map-places-format.md): what MapPlaceSource gives the map from a good, a damaged and a missing one.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "MapCrc32.h"
#include "MapPlaceLevels.h"
#include "MapPlaceSource.h"
#include "MapTileGrid.h"

namespace fs = std::filesystem;

namespace {
constexpr int SCREEN_W = 684;
constexpr int SCREEN_H = 1216;
constexpr uint32_t COL = 582;
constexpr uint32_t ROW = 296;
constexpr uint8_t SAFETY = 1;
constexpr uint8_t LANDMARK = 2;
constexpr uint8_t PHARMACY = 7;
constexpr uint8_t TRANSPORT = 10;
constexpr uint8_t PEAK = 6;
constexpr size_t RECORDS_AT = 1600;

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

struct Place {
  uint16_t x;
  uint16_t y;
  uint8_t kind;
  uint8_t category;
  uint8_t rank;
  std::string name;
  int16_t ele = kPointEleUnknown;
  std::string details;
};

template <typename T>
void put(std::string& out, const size_t offset, const T value) {
  if (out.size() < offset + sizeof(value)) out.resize(offset + sizeof(value));
  std::memcpy(&out[offset], &value, sizeof(value));
}

uint32_t crcOf(const std::string& bytes) {
  return MapCrc32::of(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
}

// Without the details when no place has any, as older files are.
std::string buildFile(const std::vector<Place>& places, const uint32_t col = COL) {
  std::array<std::vector<Place>, 64> cells;
  uint32_t safety = 0;
  uint32_t landmarks = 0;
  for (const Place& place : places) {
    cells[static_cast<int>(place.y / 4891.97) * 8 + static_cast<int>(place.x / 4891.97)].push_back(place);
    if (place.category < 32) (place.kind == SAFETY ? safety : landmarks) |= 1u << place.category;
  }
  std::string index(64 * 24, '\0');
  std::string records;
  std::string names;
  std::string table;
  std::string details;
  for (size_t c = 0; c < cells.size(); ++c) {
    std::stable_sort(cells[c].begin(), cells[c].end(), [](const Place& a, const Place& b) { return a.rank < b.rank; });
    std::string cellRecords;
    std::string cellNames;
    for (const Place& place : cells[c]) {
      std::string r(16, '\0');
      put<uint16_t>(r, 0, place.x);
      put<uint16_t>(r, 2, place.y);
      put<uint8_t>(r, 4, place.kind);
      put<uint8_t>(r, 5, place.category);
      put<uint8_t>(r, 7, place.rank);
      put<int16_t>(r, 8, place.ele);
      put<uint8_t>(r, 10, static_cast<uint8_t>(place.name.size()));
      put<uint32_t>(r, 12, static_cast<uint32_t>(names.size() + cellNames.size()));
      cellRecords += r;
      cellNames += place.name;
      const size_t entry = table.size();
      put<uint32_t>(table, entry, static_cast<uint32_t>(details.size()));
      put<uint32_t>(table, entry + 4, static_cast<uint32_t>(place.details.size()));
      put<uint32_t>(table, entry + 8, crcOf(place.details));
      details += place.details;
    }
    put<uint32_t>(index, c * 24, static_cast<uint32_t>(records.size() / 16));
    put<uint32_t>(index, c * 24 + 4, static_cast<uint32_t>(cells[c].size()));
    put<uint32_t>(index, c * 24 + 8, crcOf(cellRecords));
    put<uint32_t>(index, c * 24 + 12, static_cast<uint32_t>(names.size()));
    put<uint32_t>(index, c * 24 + 16, static_cast<uint32_t>(cellNames.size()));
    put<uint32_t>(index, c * 24 + 20, crcOf(cellNames));
    records += cellRecords;
    names += cellNames;
  }
  std::string header(60, '\0');
  std::memcpy(&header[0], "CGPO", 4);
  put<uint16_t>(header, 4, 1);
  put<uint16_t>(header, 6, 64);
  put<uint32_t>(header, 8, 10);
  put<uint32_t>(header, 12, col);
  put<uint32_t>(header, 16, ROW);
  put<int32_t>(header, 20, MapTileGrid::tileColOriginX(10, col));
  put<int32_t>(header, 24, MapTileGrid::tileRowOriginY(10, ROW));
  put<uint32_t>(header, 32, 6);
  put<uint32_t>(header, 36, safety);
  put<uint32_t>(header, 40, landmarks);
  put<uint32_t>(header, 44, static_cast<uint32_t>(places.size()));
  put<uint32_t>(header, 48, static_cast<uint32_t>(RECORDS_AT + records.size()));
  put<uint32_t>(header, 52, static_cast<uint32_t>(names.size()));
  if (!details.empty()) put<uint32_t>(header, 56, static_cast<uint32_t>(RECORDS_AT + records.size() + names.size()));
  const uint32_t crc = crcOf(header + index);
  put<uint32_t>(header, 60, crc);
  return header + index + records + names + (details.empty() ? "" : table + details);
}

struct Seen {
  MapPointRef point;
  std::string name;
  MapPlaceSource::Id id;
};

class MapPlaces : public testing::Test {
 protected:
  void SetUp() override {
    root_ = fs::temp_directory_path() / ("map_places_" + std::to_string(reinterpret_cast<uintptr_t>(this)));
    config_.screenWidth = SCREEN_W;
    config_.screenHeight = SCREEN_H;
    config_.marginPx = 50;
    config_.safetyCategories = MapPointMarks::symbolCategories();
    config_.safetyRankMax = 2;
    config_.landmarkCategories = (1u << kLandmarkCategoryCount) - 2;
    config_.landmarkRankMax = 3;
    config_.landmarkNames = true;
  }
  void TearDown() override { fs::remove_all(root_); }

  void write(const std::string& bytes, const uint32_t col = COL) {
    const fs::path folder = root_ / "points" / "10" / std::to_string(col);
    fs::create_directories(folder);
    std::ofstream(folder / (std::to_string(ROW) + ".poi"), std::ios::binary) << bytes;
  }

  // The places around a point of the tile, `mpp` Mercator metres to a pixel.
  std::vector<Seen> walk(const double x, const double y, const double mpp) {
    double lat = 0.0;
    double lon = 0.0;
    MapProjection::mercToLonLat(MapTileGrid::tileColOriginX(10, COL) + x, MapTileGrid::tileRowOriginY(10, ROW) - y, lat,
                                lon);
    MapProjection projection;
    projection.reset(lat, lon, SCREEN_W / 2, SCREEN_H / 2, 0, mpp);
    StdioFile file;
    const auto source = std::make_unique<MapPlaceSource>(file, projection);
    const std::string root = root_.string();
    config_.rootDir = root.c_str();
    source->begin(config_);
    std::vector<Seen> first;
    std::vector<Seen> seen;
    // Twice: the map is drawn again when a tile turns out to be damaged.
    for (std::vector<Seen>* out : {&first, &seen}) {
      if (!source->beginMapPoints()) continue;
      MapPointRef point;
      while (source->nextMapPoint(point)) out->push_back({point, point.name ? point.name : "", source->lastPlace()});
      EXPECT_EQ(source->placesEmitted(), out->size());
    }
    EXPECT_EQ(first.size(), seen.size());
    damaged_ = source->damagedParts();
    return seen;
  }

  bool read(const MapPlaceSource::Id& id, MapPlaceSource::Place& out) {
    const MapProjection projection;
    StdioFile file;
    return std::make_unique<MapPlaceSource>(file, projection)->read(root_.string().c_str(), id, out);
  }

  fs::path root_;
  MapPlaceSource::Config config_;
  uint32_t damaged_ = 0;
};
}  // namespace

TEST_F(MapPlaces, PutsAPlaceWhereItIs) {
  write(buildFile(
      {{10000, 20000, SAFETY, PHARMACY, 0, "Apteekki"}, {10100, 19900, LANDMARK, PEAK, 1, "Malminkartano", 90}}));
  const auto seen = walk(10000, 20000, 2.0);
  ASSERT_EQ(seen.size(), 2u);
  EXPECT_NEAR(seen[0].point.x, SCREEN_W / 2, 1);
  EXPECT_NEAR(seen[0].point.y, SCREEN_H / 2, 1);
  EXPECT_EQ(seen[0].point.category, PHARMACY);
  EXPECT_EQ(seen[0].name, "");  // the symbol says what it is
  EXPECT_NEAR(seen[1].point.x, SCREEN_W / 2 + 50, 1);
  EXPECT_NEAR(seen[1].point.y, SCREEN_H / 2 - 50, 1);
  EXPECT_EQ(seen[1].name, "Malminkartano");
  EXPECT_EQ(seen[1].point.ele, 90);
  EXPECT_EQ(damaged_, 0u);
}

TEST_F(MapPlaces, LeavesOutWhatIsOffTheScreen) {
  write(buildFile({{10000, 20000, SAFETY, PHARMACY, 0, ""}, {13000, 20000, SAFETY, PHARMACY, 0, ""}}));
  EXPECT_EQ(walk(10000, 20000, 2.0).size(), 1u);
  EXPECT_EQ(walk(10000, 20000, 20.0).size(), 2u);
}

TEST_F(MapPlaces, CrossesCellsAndFiles) {
  // Both sides of a cell edge, and of the edge to the next file.
  write(buildFile({{4890, 20000, SAFETY, PHARMACY, 0, ""},
                   {4893, 20000, SAFETY, PHARMACY, 0, ""},
                   {39130, 20000, SAFETY, PHARMACY, 0, ""}}));
  write(buildFile({{5, 20000, SAFETY, PHARMACY, 0, ""}}, COL + 1), COL + 1);
  EXPECT_EQ(walk(4891, 20000, 1.0).size(), 2u);
  EXPECT_EQ(walk(39135, 20000, 1.0).size(), 2u);
}

TEST_F(MapPlaces, FollowsRankAndCategory) {
  write(buildFile({{10000, 20000, SAFETY, TRANSPORT, 2, ""},
                   {10000, 20000, SAFETY, TRANSPORT, 0, ""},
                   {10000, 20000, SAFETY, TRANSPORT, 1, ""},
                   {10000, 20000, SAFETY, PHARMACY, 0, ""},
                   {10000, 20000, SAFETY, 30, 0, ""},  // a category of a later version
                   {10000, 20000, SAFETY, 200, 0, ""},
                   {10000, 20000, 3, PHARMACY, 0, ""},  // a kind of a later version
                   {10000, 20000, LANDMARK, PEAK, 1, "Peak"}}));
  EXPECT_EQ(walk(10000, 20000, 1.0).size(), 5u);
  config_.safetyRankMax = 1;
  EXPECT_EQ(walk(10000, 20000, 1.0).size(), 4u);
  config_.safetyRankMax = 0;
  config_.landmarkRankMax = 0;
  EXPECT_EQ(walk(10000, 20000, 1.0).size(), 2u);
  config_.safetyCategories = 1u << TRANSPORT;
  EXPECT_EQ(walk(10000, 20000, 1.0).size(), 1u);
  config_.safetyCategories = 0;
  config_.landmarkCategories = 0;
  EXPECT_EQ(walk(10000, 20000, 1.0).size(), 0u);
}

TEST_F(MapPlaces, ReadsACellBiggerThanItsBuffer) {
  std::vector<Place> places;
  for (int i = 0; i < 1000; ++i) {
    places.push_back({static_cast<uint16_t>(10000 + i % 100), static_cast<uint16_t>(20000 + i / 100), LANDMARK, PEAK, 1,
                      "Peak " + std::to_string(i)});
  }
  std::string bytes = buildFile(places);
  write(bytes);
  auto seen = walk(10000, 20000, 1.0);
  ASSERT_EQ(seen.size(), 1000u);
  EXPECT_EQ(seen[0].name, "Peak 0");
  EXPECT_EQ(seen[999].name, "Peak 999");
  bytes[RECORDS_AT + 999 * 16] ^= 1;  // damage at the end hides the cell from its first place on
  write(bytes);
  EXPECT_EQ(walk(10000, 20000, 1.0).size(), 0u);
  EXPECT_EQ(damaged_, 1u);
}

TEST_F(MapPlaces, SkipsOnlyTheDamagedPart) {
  const std::string good =
      buildFile({{4000, 20000, LANDMARK, PEAK, 1, "West"}, {5000, 20000, LANDMARK, PEAK, 1, "East"}});
  std::string bytes = good;
  bytes[RECORDS_AT] ^= 1;
  write(bytes);
  auto seen = walk(4500, 20000, 2.0);
  ASSERT_EQ(seen.size(), 1u);
  EXPECT_EQ(seen[0].name, "East");
  EXPECT_EQ(damaged_, 1u);

  bytes = good;
  bytes[RECORDS_AT + 2 * 16] ^= 1;  // the first name
  write(bytes);
  seen = walk(4500, 20000, 2.0);
  ASSERT_EQ(seen.size(), 2u);
  EXPECT_EQ(seen[0].name, "");
  EXPECT_EQ(seen[1].name, "East");
}

TEST_F(MapPlaces, RefusesABrokenFile) {
  const std::string good = buildFile({{10000, 20000, SAFETY, PHARMACY, 0, ""}});
  for (const size_t at : {0, 4, 12, 30, 44, 60, 64, 1599}) {
    std::string bytes = good;
    bytes[at] ^= 1;
    write(bytes);
    EXPECT_TRUE(walk(10000, 20000, 1.0).empty()) << at;
    EXPECT_EQ(damaged_, 1u) << at;
  }
  for (const size_t length : {0, 10, 64, 1000, 1600, 1610}) {
    write(good.substr(0, length));
    EXPECT_TRUE(walk(10000, 20000, 1.0).empty()) << length;
    EXPECT_EQ(damaged_, 1u) << length;
  }
}

TEST_F(MapPlaces, ReadsAllAboutOnePlace) {
  const std::string text = "type=Pharmacy\nphone=+358 9 1=2\n";
  const std::vector<Place> places = {{4000, 20000, LANDMARK, PEAK, 1, "West", 90},
                                     {10000, 20000, SAFETY, PHARMACY, 0, "Apteekki", kPointEleUnknown, text},
                                     {10050, 20000, SAFETY, TRANSPORT, 2, "Stop"}};
  write(buildFile(places));
  const auto seen = walk(10000, 20000, 1.0);
  ASSERT_EQ(seen.size(), 2u);
  MapPlaceSource::Place place;
  ASSERT_TRUE(read(seen[0].id, place));
  EXPECT_EQ(place.name, "Apteekki");
  EXPECT_EQ(place.details, text);
  EXPECT_EQ(place.category, PHARMACY);
  EXPECT_EQ(place.ele, kPointEleUnknown);
  EXPECT_NEAR(place.mercX, MapTileGrid::tileColOriginX(10, COL) + 10000, 0.5);
  EXPECT_NEAR(place.mercY, MapTileGrid::tileRowOriginY(10, ROW) - 20000, 0.5);
  ASSERT_TRUE(read(seen[1].id, place));
  EXPECT_EQ(place.name, "Stop");
  EXPECT_EQ(place.details, "");
  EXPECT_FALSE(read({COL, ROW, 3}, place));
  EXPECT_FALSE(read({COL + 1, ROW, 0}, place));

  // The selected place is left to the screen.
  config_.leaveOut = seen[0].id;
  const auto rest = walk(10000, 20000, 1.0);
  ASSERT_EQ(rest.size(), 1u);
  EXPECT_TRUE(rest[0].id == seen[1].id);
}

TEST_F(MapPlaces, DamagedOrMissingDetailsAreEmpty) {
  const std::vector<Place> places = {{10000, 20000, SAFETY, PHARMACY, 0, "Apteekki", kPointEleUnknown, "fee=No\n"}};
  std::string bytes = buildFile(places);
  const std::string whole = bytes;
  bytes.back() ^= 1;
  MapPlaceSource::Place place;
  for (const std::string& file : {bytes, whole.substr(0, whole.size() - 3), whole.substr(0, whole.size() - 15)}) {
    write(file);
    EXPECT_EQ(walk(10000, 20000, 1.0).size(), 1u);
    ASSERT_TRUE(read({COL, ROW, 0}, place));
    EXPECT_EQ(place.name, "Apteekki");
    EXPECT_EQ(place.details, "");
  }
  // A file from before the details.
  write(buildFile({{10000, 20000, SAFETY, PHARMACY, 0, "Apteekki"}}));
  ASSERT_TRUE(read({COL, ROW, 0}, place));
  EXPECT_EQ(place.name, "Apteekki");
  EXPECT_EQ(place.details, "");
}

TEST_F(MapPlaces, NoFileMeansNoPlaces) {
  EXPECT_TRUE(walk(10000, 20000, 1.0).empty());
  EXPECT_EQ(damaged_, 0u);
}

TEST(MapPlaceLevels, ShowsFewerPlacesFurtherOut) {
  for (int level = 1; level < MapZoom::COUNT; ++level) {
    const auto closer = MapPlaceLevels::at(level - 1);
    const auto further = MapPlaceLevels::at(level);
    EXPECT_EQ(further.categories & ~closer.categories, 0u) << level;
    EXPECT_LE(further.rankMax, closer.rankMax) << level;
  }
  EXPECT_EQ(MapPlaceLevels::at(0).rankMax, 2);
  EXPECT_NE(MapPlaceLevels::at(0).categories & MapPlaceLevels::categoryBit(MapSafetyCategory::Shop), 0u);
  EXPECT_EQ(MapPlaceLevels::at(MapZoom::COUNT - 1).categories, 0u);
}

// Every place of the files tools/maps/build_map_tiles.py wrote, when OFFLINE_MAPS_DIR is set.
TEST(MapPlaceFiles, ReadsEveryPlaceTheBuilderWrote) {
  const char* root = std::getenv("OFFLINE_MAPS_DIR");
  if (!root || !fs::exists(fs::path(root) / "points")) GTEST_SKIP() << "OFFLINE_MAPS_DIR is not set or has no places";
  int files = 0;
  for (const auto& entry : fs::recursive_directory_iterator(fs::path(root) / "points")) {
    if (entry.path().extension() != ".poi") continue;
    const auto col = static_cast<uint32_t>(std::stoul(entry.path().parent_path().filename()));
    const auto row = static_cast<uint32_t>(std::stoul(entry.path().stem()));
    std::ifstream in(entry.path(), std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    uint32_t count = 0;
    ASSERT_GT(bytes.size(), RECORDS_AT) << entry.path();
    std::memcpy(&count, &bytes[44], sizeof(count));
    double lat = 0.0;
    double lon = 0.0;
    const double half = MapTileGrid::kWorldSizeM / 1024 / 2;
    MapProjection::mercToLonLat(MapTileGrid::tileColOriginX(10, col) + half,
                                MapTileGrid::tileRowOriginY(10, row) - half, lat, lon);
    MapProjection projection;
    projection.reset(lat, lon, 500, 500, 0, 2 * half / 990);  // just more than the tile
    StdioFile file;
    const auto source = std::make_unique<MapPlaceSource>(file, projection);
    MapPlaceSource::Config config;
    config.rootDir = root;
    config.screenWidth = 1000;
    config.screenHeight = 1000;
    config.safetyCategories = config.landmarkCategories = 0xFFFFFFFF;
    config.safetyRankMax = config.landmarkRankMax = 255;
    config.landmarkNames = true;
    source->begin(config);
    ASSERT_TRUE(source->beginMapPoints());
    MapPointRef point;
    uint32_t seen = 0;
    while (source->nextMapPoint(point)) {
      if (point.kind == MapPointKind::Landmark) {
        EXPECT_NE(point.name, nullptr) << entry.path();
      }
      ++seen;
    }
    EXPECT_EQ(source->damagedParts(), 0u) << entry.path();
    EXPECT_GE(seen, count) << entry.path();  // more when a file beside it is on the card too
    MapPlaceSource::Place place;
    const uint32_t step = std::max<uint32_t>(1, count / 500);  // each read checks a whole cell again
    for (uint32_t record = 0; record < count; record += step) {
      ASSERT_TRUE(source->read(root, {col, row, record}, place)) << entry.path() << " " << record;
      uint32_t detailsAt = 0;
      std::memcpy(&detailsAt, &bytes[56], sizeof(detailsAt));
      if (detailsAt == 0) continue;
      uint32_t length = 0;
      std::memcpy(&length, &bytes[detailsAt + record * 12 + 4], sizeof(length));
      EXPECT_EQ(place.details.size(), length) << entry.path() << " " << record;
    }
    ++files;
  }
  EXPECT_GT(files, 0);
}
