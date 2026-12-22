# Offline maps

OpenStreetMap from the SD card, opened with the map icon in the Library header (E-Ink 4 Plus,
`CROSSPOINT_OFFLINE_MAPS`). Drag to move; +, −, the page keys or a pinch to zoom; the list button jumps to
one of the areas on the card. There is no GPS: the map opens where it was left.

## Putting a map on the card

On a computer with Python 3:

    pip install osmium shapely
    python3 tools/maps/build_map_tiles.py andorra-latest.osm.pbf maps --name Andorra

Extracts by country and region are at <https://download.geofabrik.de>. `--bbox west,south,east,north` cuts a
smaller area out of one. Copy the `maps` folder to the top of the SD card, so that the card has `/maps/areas`
and `/maps/base`. Run the tool again with the same output folder to add another area. Where two areas share
a tile the last one built wins, so for neighbours merge the extracts first (`osmium merge`).

The city of Utrecht (12 MB extract) takes 14 seconds and 5 MB. The tool holds the extract in memory, so cut
large countries up.

Diagonal lines over a whole square mean the card has no tile there.

## Code

- `src/activities/map/OfflineMapActivity`: the screen. `MapCanvas` draws the engine's output through
  `GfxRenderer`, in panel pixels; `MapStyleScale.h` enlarges the style for the panel's density.
- The other `Map*` files are ExplorInk's engine (<https://github.com/rfordinal/explorink>, MIT, commit
  0f64f89e). Changed there: `MapLabels.h` (`kMaxEdgePx`, `kMaxRoadLabels`) and `MapTextMask.h` (mask size).
  Its routes, points, GPS and phone link are not here.
- `data/mapstyle.json` is the look; `scripts/gen_mapstyle.py` and `gen_mode_masks.py` compile it on each build.
- `test/offline_maps`: set `OFFLINE_MAPS_DIR` to a built `maps` folder to check every tile in it.

Map data is © OpenStreetMap contributors, ODbL. The screen must keep showing that.
