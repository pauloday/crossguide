# Place files (`.poi`), version 1

Places (stations, pharmacies, drinking water, peaks and so on) are kept beside the map tiles, one file per z10 tile:

    /maps/points/10/<col>/<row>.poi

z10 is about 39 km of Mercator ground, so a screen needs one file, at most four near a corner. A missing file means
"no places here", not an error. `tools/maps/build_map_tiles.py` writes them in the same run as the tiles.

This is our own format. It keeps the kinds, categories and flags of `MapPointTypes.h`, but is not claimed to match
ExplorInk's `.tip` files, so it has another extension and magic.

All numbers are little-endian, with no padding. CRCs are zlib CRC32 (`MapCrc32.h`).

## Layout

    header   64 bytes
    index    64 entries of 24 bytes = 1536 bytes, at offset 64
    records  16 bytes each, at offset 1600
    names    UTF-8, no terminators, right after the records
    details  optional: one 12 byte entry per record, then the texts, right after the names

### Header

| Offset | Type | Field |
|---|---|---|
| 0 | char[4] | magic `CGPO` |
| 4 | u16 | version, 1. Refuse any other |
| 6 | u16 | header length, 64 |
| 8 | u32 | z, 10 |
| 12 | u32 | col |
| 16 | u32 | row |
| 20 | i32 | origin_x: Mercator metres of the tile's west edge, rounded as in `.tib` |
| 24 | i32 | origin_y: Mercator metres of the tile's north edge |
| 28 | u32 | time built, Unix seconds |
| 32 | u32 | kinds present, bit = `MapPointKind` id |
| 36 | u32 | categories present of kind Safety, bit = category id |
| 40 | u32 | categories present of kind Landmark, bit = category id |
| 44 | u32 | record count |
| 48 | u32 | names offset in the file = 1600 + 16 x record count |
| 52 | u32 | names length in bytes |
| 56 | u32 | details offset in the file = names offset + names length, or 0 when the file has none |
| 60 | u32 | CRC32 of bytes 0 to 59 followed by the whole index (64 to 1599) |

### Index

The tile is cut into 8 x 8 cells, in row order from the north-west: cell = cy * 8 + cx. A cell is exactly one z13
map tile (4891.97 m): col13 = col * 8 + cx, row13 = row * 8 + cy. Every record is in exactly one cell, so there is no "whole tile" cell as in `.tib`.

| Offset | Type | Field |
|---|---|---|
| 0 | u32 | number of the cell's first record |
| 4 | u32 | record count, 0 for an empty cell |
| 8 | u32 | CRC32 of the cell's records |
| 12 | u32 | offset of the cell's names inside the names block |
| 16 | u32 | length of the cell's names |
| 20 | u32 | CRC32 of the cell's names |

A cell can be read and checked alone: its records and its names are each one unbroken run. On a bad CRC skip the cell.

### Record

| Offset | Type | Field |
|---|---|---|
| 0 | u16 | x: metres east of origin_x |
| 2 | u16 | y: metres south of origin_y |
| 4 | u8 | kind, `MapPointKind`: 1 safety, 2 landmark |
| 5 | u8 | category of that kind |
| 6 | u8 | flags, `MapPointFlag` |
| 7 | u8 | rank, 0 = most important |
| 8 | i16 | height in metres, -32768 = unknown |
| 10 | u8 | name length in bytes, 0 to 63 |
| 11 | u8 | reserved, 0 |
| 12 | u32 | offset of the name inside the names block |

x and y are Mercator metres, like the points of a `.tib` tile, not ground metres.

Which cell a record is in comes from the index. Do not work it out from x and y: they are rounded.

**Order.** Inside a cell the records go by rank, lowest first. A reader with a cutoff stops at the first higher rank.

### Details

Everything else that is known about a place: address, opening hours, phone, lines of a stop and so on. The map does not
need it, so it is read for one place only, when the reader opens it. Files built before December 2026 have 0 as the
offset, and readers from before then ignore this part, so the version is still 1.

First comes a table with one entry per record, in the order of the records:

| Offset | Type | Field |
|---|---|---|
| 0 | u32 | offset of the text, counted from the end of the table |
| 4 | u32 | length in bytes, 0 for a place without details, at most 4096 |
| 8 | u32 | CRC32 of the text |

The text is UTF-8, one `key=value` line for each detail, ended by a line feed, in the order to show them. A value holds
no line feed but may hold `=`. A reader shows a key it does not know under its own name, `_` as a space.

The keys, and the OpenStreetMap tags they come from, are `DETAILS` in `tools/maps/map_places.py`. Three are made up from
several tags: `type` ("Supermarket"), `address` (one line, in the order of the country) and `lines` (the route relations
that a stop is in). Values that are one of OpenStreetMap's own words are written as text: `coffee_shop;ice_cream` is
"Coffee shop, ice cream". `opening_hours` and `service_times` keep OpenStreetMap's notation.

## Categories

A reader must skip a kind or category it does not know. That is how a new category gets into files before the app
has a symbol for it.

Kind 1 (safety):

| Id | Category | OpenStreetMap | Rank |
|---|---|---|---|
| 1 | water | drinking water fountains and water points; springs, wells and taps unless marked not drinkable | 0 |
| 2 | shelter | shelters, but not those of bus stops | 0 |
| 3 | hut | alpine and wilderness huts | 0 |
| 4 | lodging | hotels, hostels, guest houses, motels, camp sites | 0 |
| 5 | fuel | fuel stations | 0 |
| 6 | hospital | hospitals | 0 |
| 7 | pharmacy | pharmacies | 0 |
| 8 | rescue | mountain and water rescue, lifeguards, ambulance stations | 0 |
| 9 | emergency phone | emergency phones | 0 |
| 10 | transport | 0: train and bus stations, ferry terminals, airports with an IATA code. 1: metro stations, tram stops, cable car stations. 2: bus stops | 0 to 2 |
| 11 | shop, **new, no symbol yet** | 0: supermarkets. 1: convenience stores, malls, department stores | 0 to 1 |

Rank is used for transport and shop only. For the others 0 means "no rank", as `MapPointTypes.h` says.
`MapPointMarks::visible()` ignores rank for this kind today, so bus stops need a cutoff in the reader.

Kind 2 (landmark), only those with a name. Ids are those of `MapLandmarkCategory`. Rank 0: castle, pass, cave,
waterfall. 1: peak. 2: manor, church (any place of worship), museum, viewpoint, tower. 3: rock, guidepost, locality.

## Flags

`MapPointTypes.h`, unchanged. Unverified: a spring, well or tap that OpenStreetMap does not say is drinkable. Water marked
not drinkable is left out, so `kPointNotPotable` is never set.

## Areas that share a file

A z10 tile is much bigger than a z13 map tile, so two areas often share one. The builder keeps what is in the file:
a new run replaces only the places on z13 tiles it draws itself, the same rule as for the map. One cell of the index
is exactly one z13 tile, so it replaces whole cells. This works only when the areas are built into the same output
folder: copying a second folder over the first on the card replaces the whole file.
