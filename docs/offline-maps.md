# Offline maps

OpenStreetMap from the SD card, opened with the map icon of the icon strip (E-Ink 4 Plus,
`CROSSPOINT_OFFLINE_MAPS`). Drag to move; a corner badge acknowledges the touch and shows the drag direction before the new map is drawn. +, −, the page keys or a pinch to zoom; a tap beside the symbols opens the menu, with
the areas on the card to jump to and the markers. There is no GPS: the map opens where it was left.

Hold a finger on the map to mark that place and give it a name, or use "Add" in the menu for the middle of
the map. Markers are black squares with a white dot; the list of markers in the menu goes to one. They are kept in
`/.crosspoint/map_markers.txt`, one line each: latitude, longitude, name.

Tap a place or a marker to select it: it becomes a teardrop, its name stands in a bar at the top, and a sheet shows
everything the map knows about the place, such as its address, opening hours, phone and website, under a map centred on
it. The sheet has pages when it does not all fit. For a marker the sheet has Rename and Delete. A tap on the map closes
the sheet, and the i in the bar opens it again; a tap on another place shows that one. The arrow in the bar, or Back,
lets go of the place.

## Putting a map on the card

On a computer with Python 3:

    pip install osmium shapely
    python3 tools/maps/build_map_tiles.py andorra-latest.osm.pbf maps --name Andorra

Extracts by country and region are at <https://download.geofabrik.de>. `--bbox west,south,east,north` cuts a
smaller area out of one. `--shape outline.geojson` writes only the tiles an outline touches. Copy the `maps` folder to the top of the SD card, so that the card has `/maps/areas`,
`/maps/base` and `/maps/points`. To add another area, run the tool again with the same output folder and copy the
whole folder again: neighbouring areas share a file of places. Where two areas share
a tile the last one built wins, so for neighbours merge the extracts first (`osmium merge`).

The city of Utrecht (12 MB extract) takes 14 seconds and 5 MB. The tool holds the extract in memory, so cut
large countries up.

The tool also writes places (stations and stops, pharmacies, hospitals, fuel, lodging, drinking water, shops and
more) to `/maps/points`. A map built before that has none until it is built again, and one
built before the details (address, opening hours...) were added shows only the kind and the position. The files are described in
[Place files](map-places-format.md); which OpenStreetMap objects count is in `tools/maps/map_places.py`.

Diagonal lines over a whole square mean the card has no tile there.

## Code

- `src/activities/map/OfflineMapActivity`: the screen. `MapCanvas` draws the engine's output through
  `GfxRenderer`, in panel pixels; `MapStyleScale.h` enlarges the style for the panel's density.
- The other `Map*` files are ExplorInk's engine (<https://github.com/rfordinal/explorink>, MIT, commit
  0f64f89e). Changed there: `MapLabels` (`kMaxEdgePx`, `kMaxRoadLabels`, `marks`), `MapPointMarks`, `MapPointTypes.h`
  (`Shop`) and `MapTextMask.h` (mask size).
  Its routes, points, GPS and phone link are not here.
- Places: `MapPlaceSource` reads the `.poi` files ([map-places-format.md](map-places-format.md)), `MapPlaceLevels.h`
  says which kinds show at each zoom level, and `MapPointMarks` draws the symbols (`assets/kaft/icons/poi-*.svg`, made
  into `poi_icons.h` by `scripts/make_screen_art.py`). Close together, places of one kind become one symbol and
  different kinds stand side by side; one that would still cover another waits until you zoom in. Names keep off the
  symbols and off the teardrop. `MapLabelScratch::drawn` keeps what was drawn where, for the tap. Landmarks (peaks, museums, churches...) are a dot or a triangle with their name.
- Selecting: `selectAt`, `drawPin`, `drawNameBar` and `detailRows` in `OfflineMapActivity`. The sheet is a
  `ContentMenu` sheet with `overContent`. The labels of the details come from the keys in the place file and are not
  translated.
- `data/mapstyle.json` is the look; `scripts/gen_mapstyle.py` and `gen_mode_masks.py` compile it on each build.
- `test/offline_maps`: set `OFFLINE_MAPS_DIR` to a built `maps` folder to check every tile in it.
- `test/test_map_places.py`: the place files.

Map data is © OpenStreetMap contributors, ODbL. The licence asks for that credit: it is under the list of areas
in the map's menu and must stay there.
