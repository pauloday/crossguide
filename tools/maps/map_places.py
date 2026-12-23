"""The place files (.poi) of the offline map: which OpenStreetMap objects are places, and the file format.

docs/map-places-format.md describes the format. build_map_tiles.py uses this; it needs nothing installed.
"""
import math
import os
import struct
import time
import zlib
from collections import defaultdict, namedtuple

R = 6378137.0
WORLD = 2.0 * math.pi * R
MAX_NAME_BYTES = 63

MAGIC, VERSION = b"CGPO", 1
SHARD_Z = 10
CELL_Z = 13  # a cell of the 8 x 8 index is exactly one z13 map tile
GRID = 1 << (CELL_Z - SHARD_Z)
HEADER = struct.Struct("<4sHHIIIiiIIIIIIII")  # and its CRC32
HEADER_LEN = HEADER.size + 4
CELL = struct.Struct("<6I")
RECORD = struct.Struct("<HHBBBBhBBI")
RECORDS_AT = HEADER_LEN + GRID * GRID * CELL.size

# MapPointTypes.h
SAFETY, LANDMARK = 1, 2
WATER, SHELTER, HUT, LODGING, FUEL, HOSPITAL, PHARMACY, RESCUE, PHONE, TRANSPORT = range(1, 11)
SHOP = 11  # has no symbol in the app yet, which skips it
CASTLE, MANOR, CHURCH, MUSEUM, VIEWPOINT, PEAK, PASS, ROCK, CAVE, WATERFALL, TOWER, GUIDEPOST, LOCALITY = range(1, 14)
UNVERIFIED, RESTRICTED, SEASONAL, FEE, _NOT_POTABLE, UNSTAFFED, OPEN_SIDED = (1 << i for i in range(7))
ELE_UNKNOWN = -32768

LANDMARK_RANK = {CASTLE: 0, PASS: 0, CAVE: 0, WATERFALL: 0, PEAK: 1, MANOR: 2, CHURCH: 2, MUSEUM: 2, VIEWPOINT: 2,
                 TOWER: 2, ROCK: 3, GUIDEPOST: 3, LOCALITY: 3}

# Objects of one category and name this close (ground metres) are one place: a stop on both sides of the street,
# or a station drawn as a point and as an area.
SAME_PLACE_M = 100
SAME_PLACE_BY_CATEGORY = {(SAFETY, TRANSPORT): 150, (SAFETY, HOSPITAL): 500}
SAME_UNNAMED_M = 20
SQUARE = 500  # Mercator metres; the grid that finds neighbours

Place = namedtuple("Place", "x y kind category flags rank ele name")  # x, y: Mercator metres


def lround(v):
    """C's lround: halves go away from zero."""
    return int(math.floor(v + 0.5)) if v >= 0 else int(math.ceil(v - 0.5))


def tile_origin(z, col, row):
    n = 1 << z
    return lround(col / n * WORLD - WORLD / 2), lround(WORLD / 2 - row / n * WORLD)


def tile_of(x, y, z):
    n = 1 << z
    col = int((x + WORLD / 2) / WORLD * n)
    row = int((WORLD / 2 - y) / WORLD * n)
    return min(max(col, 0), n - 1), min(max(row, 0), n - 1)


def name_bytes(name):
    raw = name.encode("utf-8")
    if len(raw) > MAX_NAME_BYTES:
        raw = raw[:MAX_NAME_BYTES].decode("utf-8", "ignore").encode("utf-8")
    return raw


def _transport_rank(t):
    """0 for a station, 1 for metro and tram, 2 for a bus stop, None for anything else."""
    railway, public = t.get("railway"), t.get("public_transport")
    if t.get("disused") == "yes" or t.get("abandoned") == "yes":
        return None
    # A building tagged as a station is the house; the station has its own point.
    if railway in ("station", "halt") or (public == "station" and not t.get("building")):
        city = t.get("station") in ("subway", "light_rail", "monorail", "funicular") or (
            "yes" in (t.get("subway"), t.get("tram")) and "yes" not in (t.get("train"), t.get("bus")))
        return 1 if city else 0
    if t.get("amenity") in ("bus_station", "ferry_terminal"):
        return 0
    if t.get("aeroway") == "aerodrome" and t.get("iata"):  # without a code it is mostly an airstrip
        return 0
    if railway == "tram_stop" or t.get("aerialway") == "station":
        return 1
    if t.get("highway") == "bus_stop":
        return 2
    return None


def _safety(t):
    """(category, flags, rank) or None."""
    amenity, tourism, emergency = t.get("amenity"), t.get("tourism"), t.get("emergency")
    rank = _transport_rank(t)
    if rank is not None:
        return TRANSPORT, 0, rank
    shop = t.get("shop")
    if shop == "supermarket":
        return SHOP, 0, 0
    if shop in ("convenience", "mall", "department_store"):
        return SHOP, 0, 1
    if amenity == "hospital" or t.get("healthcare") == "hospital":
        return HOSPITAL, 0, 0
    if amenity == "pharmacy" or t.get("healthcare") == "pharmacy":
        return PHARMACY, 0, 0
    if tourism in ("hotel", "hostel", "guest_house", "motel", "camp_site"):
        return LODGING, 0, 0
    if emergency == "phone":
        return PHONE, 0, 0
    if emergency in ("mountain_rescue", "water_rescue", "lifeguard", "ambulance_station"):
        return RESCUE, 0, 0

    access = t.get("access")
    if access == "no":
        return None
    flags = RESTRICTED if access in ("private", "customers", "permit") else 0
    if amenity == "fuel":
        return None if access == "private" else (FUEL, 0, 0)
    if t.get("seasonal", "no") != "no":
        flags |= SEASONAL
    if t.get("fee", "no") != "no":
        flags |= FEE
    if tourism in ("alpine_hut", "wilderness_hut"):
        return HUT, flags | (UNSTAFFED if tourism == "wilderness_hut" else 0), 0
    if amenity == "shelter":
        shelter = t.get("shelter_type")
        if shelter == "public_transport":
            return None
        return SHELTER, flags | (OPEN_SIDED if shelter in ("lean_to", "picnic_shelter", "gazebo") else 0), 0

    drinkable = t.get("drinking_water")
    if drinkable == "no" or t.get("drinking_water:legal") == "no":
        return None
    if amenity in ("drinking_water", "water_point") or (amenity == "fountain" and drinkable == "yes"):
        return WATER, flags, 0
    if t.get("natural") == "spring" or t.get("man_made") in ("water_well", "water_tap"):
        return WATER, flags | (0 if drinkable == "yes" else UNVERIFIED), 0
    return None


def _landmark(t):
    natural, historic, tourism = t.get("natural"), t.get("historic"), t.get("tourism")
    if historic == "castle":
        return MANOR if t.get("castle_type") in ("manor", "stately", "palace") else CASTLE
    if historic == "manor":
        return MANOR
    if natural in ("peak", "volcano"):
        return PEAK
    if natural == "saddle" or t.get("mountain_pass") == "yes":
        return PASS
    if natural == "cave_entrance":
        return CAVE
    if natural == "waterfall" or t.get("waterway") == "waterfall":
        return WATERFALL
    if tourism == "museum":
        return MUSEUM
    if tourism == "viewpoint":
        return VIEWPOINT
    if t.get("amenity") == "place_of_worship":
        return CHURCH
    if t.get("man_made") == "tower" and t.get("tower:type") == "observation":
        return TOWER
    if natural in ("rock", "stone"):
        return ROCK
    if t.get("information") == "guidepost":
        return GUIDEPOST
    if t.get("place") == "locality":
        return LOCALITY
    return None


def _height(text):
    try:
        ele = lround(float((text or "").lower().removesuffix("m").strip().replace(",", ".")))
    except (ValueError, OverflowError):
        return ELE_UNKNOWN
    return ele if -500 <= ele <= 9000 else ELE_UNKNOWN


def classify(tags):
    """The places one OpenStreetMap object is, at most one of each kind, still without a position."""
    out = []
    ele = _height(tags.get("ele"))
    safety = _safety(tags)
    if safety:
        category, flags, rank = safety
        out.append(Place(0, 0, SAFETY, category, flags, rank, ele, tags.get("name") or tags.get("brand") or ""))
    category = _landmark(tags)
    if category and tags.get("name"):  # a landmark is drawn as its name
        out.append(Place(0, 0, LANDMARK, category, 0, LANDMARK_RANK[category], ele, tags.get("name")))
    return out


def without_doubles(places):
    """Leaves one of each group of objects that are the same place. The first one given wins between equals."""
    kept = defaultdict(list)  # (kind, category, square) -> places
    out = []
    for p in sorted(places, key=lambda p: (p.rank, not p.name)):
        ground = 1 / math.cosh(p.y / R)  # ground metres in a Mercator metre here
        named_reach = SAME_PLACE_BY_CATEGORY.get((p.kind, p.category), SAME_PLACE_M) / ground
        cx, cy = int(p.x // SQUARE), int(p.y // SQUARE)
        near = int(named_reach // SQUARE) + 1
        if any(math.hypot(p.x - q.x, p.y - q.y) <= (
                named_reach if p.name == q.name and p.name else
                SAME_UNNAMED_M / ground if not (p.name and q.name) else -1)
               for i in range(cx - near, cx + near + 1) for j in range(cy - near, cy + near + 1)
               for q in kept.get((p.kind, p.category, i, j), ())):
            continue
        kept[(p.kind, p.category, cx, cy)].append(p)
        out.append(p)
    return out


def shard_bytes(col, row, cells, built):
    """One file. `cells` holds lists of (x, y, kind, category, flags, rank, ele, name bytes), x and y in the tile."""
    index, records, names = [], [], []
    count = names_len = 0
    kinds = 0
    categories = {SAFETY: 0, LANDMARK: 0}
    for cell in cells:
        cell_records, cell_names, at = [], [], names_len
        for x, y, kind, category, flags, rank, ele, raw in sorted(cell, key=lambda r: (r[5], r[2:4], r[7], r[:2])):
            cell_records.append(RECORD.pack(x, y, kind, category, flags, rank, ele, len(raw), 0, at))
            cell_names.append(raw)
            at += len(raw)
            kinds |= 1 << kind
            categories[kind] |= 1 << category
        blob, text = b"".join(cell_records), b"".join(cell_names)
        index.append(CELL.pack(count, len(cell), zlib.crc32(blob), names_len, len(text), zlib.crc32(text)))
        records.append(blob)
        names.append(text)
        count += len(cell)
        names_len = at
    index = b"".join(index)
    header = HEADER.pack(MAGIC, VERSION, HEADER_LEN, SHARD_Z, col, row, *tile_origin(SHARD_Z, col, row), built, kinds,
                         categories[SAFETY], categories[LANDMARK], count, RECORDS_AT + count * RECORD.size, names_len, 0)
    return header + struct.pack("<I", zlib.crc32(index, zlib.crc32(header))) + index + b"".join(records + names)


def read_shard(data):
    """The cells of a file, as shard_bytes takes them. ValueError when anything in it is wrong."""
    if len(data) < RECORDS_AT:
        raise ValueError("too short")
    header = HEADER.unpack_from(data)
    magic, version, header_len = header[:3]
    count, names_at, names_len = header[12:15]
    if magic != MAGIC or version != VERSION or header_len != HEADER_LEN:
        raise ValueError("not a place file of this version")
    crc, = struct.unpack_from("<I", data, HEADER.size)
    if crc != zlib.crc32(data[HEADER_LEN:RECORDS_AT], zlib.crc32(data[:HEADER.size])):
        raise ValueError("bad header checksum")
    if names_at != RECORDS_AT + count * RECORD.size or len(data) != names_at + names_len:
        raise ValueError("wrong length")
    cells = []
    for i in range(GRID * GRID):
        first, n, records_crc, name_off, name_len, names_crc = CELL.unpack_from(data, HEADER_LEN + i * CELL.size)
        blob = data[RECORDS_AT + first * RECORD.size:RECORDS_AT + (first + n) * RECORD.size]
        text = data[names_at + name_off:names_at + name_off + name_len]
        if zlib.crc32(blob) != records_crc or zlib.crc32(text) != names_crc:
            raise ValueError(f"bad checksum in cell {i}")
        cell = []
        for x, y, kind, category, flags, rank, ele, length, _, at in RECORD.iter_unpack(blob):
            cell.append((x, y, kind, category, flags, rank, ele, data[names_at + at:names_at + at + length]))
        cells.append(cell)
    return cells


def write_places(places, covered, out_dir):
    """Writes the places on the z13 tiles in `covered`, (col, row), and keeps what the files have on other tiles."""
    by_tile = defaultdict(list)
    for p in without_doubles(places):
        tile = tile_of(p.x, p.y, CELL_Z)
        if tile in covered:
            by_tile[tile].append(p)
    shards = defaultdict(list)
    for col, row in covered:
        shards[col // GRID, row // GRID].append((col, row))
    written = total = 0
    for (col, row), tiles in sorted(shards.items()):
        path = os.path.join(out_dir, "points", str(SHARD_Z), str(col), f"{row}.poi")
        cells = [[] for _ in range(GRID * GRID)]
        if os.path.exists(path):
            with open(path, "rb") as f:
                data = f.read()
            try:
                cells = read_shard(data)
            except ValueError as e:
                print(f"  {path}: {e}; writing it anew", flush=True)
        ox, oy = tile_origin(SHARD_Z, col, row)
        for tile in tiles:
            cells[tile[1] % GRID * GRID + tile[0] % GRID] = [
                (max(lround(p.x - ox), 0), max(lround(oy - p.y), 0), p.kind, p.category, p.flags, p.rank, p.ele,
                 name_bytes(p.name)) for p in by_tile.get(tile, ())]
        if not any(cells):
            if os.path.exists(path):
                os.remove(path)
            continue
        data = shard_bytes(col, row, cells, int(time.time()))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, "wb") as f:
            f.write(data)
        written += 1
        total += len(data)
    count = sum(map(len, by_tile.values()))
    print(f"  places: {count} in {written} files, {total / 1e6:.1f} MB", flush=True)
    return total
