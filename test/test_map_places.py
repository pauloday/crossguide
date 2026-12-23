"""Run with python3 test/test_map_places.py. Checks the place files (.poi) of tools/maps/map_places.py."""

from pathlib import Path
import struct
import sys
import tempfile
import unittest
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools/maps"))
import map_places as mp


def one(**tags):
    """The (kind, category, flags, rank) of each place in these tags; '__' stands for ':' in a key."""
    return [(p.kind, p.category, p.flags, p.rank) for p in mp.classify({k.replace("__", ":"): v for k, v in tags.items()})]


def at(x, y, category=mp.PHARMACY, name="", rank=0, kind=mp.SAFETY):
    return mp.Place(x, y, kind, category, 0, rank, mp.ELE_UNKNOWN, name)


class Classify(unittest.TestCase):
    def test_transport_rank(self):
        self.assertEqual(one(railway="station"), [(1, 10, 0, 0)])
        self.assertEqual(one(railway="station", station="subway"), [(1, 10, 0, 1)])
        self.assertEqual(one(railway="tram_stop"), [(1, 10, 0, 1)])
        self.assertEqual(one(highway="bus_stop"), [(1, 10, 0, 2)])
        self.assertEqual(one(public_transport="station", building="train_station"), [])
        self.assertEqual(one(aeroway="aerodrome"), [])

    def test_water(self):
        self.assertEqual(one(amenity="drinking_water"), [(1, 1, 0, 0)])
        self.assertEqual(one(natural="spring"), [(1, 1, mp.UNVERIFIED, 0)])
        self.assertEqual(one(natural="spring", drinking_water="yes"), [(1, 1, 0, 0)])
        self.assertEqual(one(natural="spring", drinking_water="no"), [])
        self.assertEqual(one(amenity="fountain"), [])

    def test_shelter(self):
        self.assertEqual(one(amenity="shelter", shelter_type="public_transport"), [])
        self.assertEqual(one(amenity="shelter", access="private"), [(1, 2, mp.RESTRICTED, 0)])
        self.assertEqual(one(amenity="shelter", access="no"), [])

    def test_landmark_needs_a_name(self):
        self.assertEqual(one(natural="peak"), [])
        peak, = mp.classify({"natural": "peak", "name": "Coma Pedrosa", "ele": "2942 m"})
        self.assertEqual((peak.kind, peak.category, peak.rank, peak.ele), (2, mp.PEAK, 1, 2942))
        self.assertEqual(mp.classify({"natural": "peak", "name": "A", "ele": "high"})[0].ele, mp.ELE_UNKNOWN)

    def test_both_kinds(self):
        self.assertEqual([p[0] for p in one(tourism="hotel", historic="castle", name="A")], [1, 2])


class Doubles(unittest.TestCase):
    def test_same_name_nearby_is_one_place(self):
        stops = [at(0, 0, mp.TRANSPORT, "Dam", 2), at(90, 0, mp.TRANSPORT, "Dam", 1), at(900, 0, mp.TRANSPORT, "Dam", 2)]
        self.assertEqual([(p.x, p.rank) for p in mp.without_doubles(stops)], [(90, 1), (900, 2)])

    def test_other_names_stay(self):
        self.assertEqual(len(mp.without_doubles([at(0, 0, name="A"), at(5, 0, name="B")])), 2)
        self.assertEqual(len(mp.without_doubles([at(0, 0, name="A"), at(5, 0)])), 1)
        self.assertEqual(len(mp.without_doubles([at(0, 0), at(5, 0, mp.HOSPITAL)])), 2)

    def test_reach_is_in_ground_metres(self):
        y = 8390000  # 60 degrees north, where 100 m of ground is 200 Mercator metres
        self.assertEqual(len(mp.without_doubles([at(0, y, name="A"), at(180, y, name="A")])), 1)


class Files(unittest.TestCase):
    COL, ROW = 582, 296

    def tile(self, cx, cy):
        return self.COL * 8 + cx, self.ROW * 8 + cy

    def spot(self, cx, cy, dx=100, dy=100):
        x, y = mp.tile_origin(13, *self.tile(cx, cy))
        return x + dx, y - dy

    def test_layout_as_documented(self):
        places = [at(*self.spot(2, 1), mp.TRANSPORT, "Bus", 2), at(*self.spot(2, 1, 900), mp.TRANSPORT, "Zug é"),
                  at(*self.spot(7, 7), mp.CASTLE, "Burg", kind=mp.LANDMARK)]
        with tempfile.TemporaryDirectory() as out:
            mp.write_places(places, {self.tile(2, 1), self.tile(7, 7)}, out)
            data = (Path(out) / f"points/10/{self.COL}/{self.ROW}.poi").read_bytes()
        # Read with plain offsets from docs/map-places-format.md, not with the module's own structs.
        self.assertEqual(data[:4], b"CGPO")
        self.assertEqual(struct.unpack_from("<HHIII", data, 4), (1, 64, 10, self.COL, self.ROW))
        self.assertEqual(struct.unpack_from("<ii", data, 20), mp.tile_origin(10, self.COL, self.ROW))
        kinds, safety, landmark, count, names_at, names_len, reserved, crc = struct.unpack_from("<8I", data, 32)
        self.assertEqual((kinds, safety, landmark, count, reserved), (0b110, 1 << 10, 1 << 1, 3, 0))
        self.assertEqual((names_at, len(data)), (1600 + 16 * 3, names_at + names_len))
        self.assertEqual(crc, zlib.crc32(data[:60] + data[64:1600]))

        first, n, records_crc, name_off, name_len, names_crc = struct.unpack_from("<6I", data, 64 + 24 * (1 * 8 + 2))
        self.assertEqual((first, n), (0, 2))
        self.assertEqual(records_crc, zlib.crc32(data[1600:1632]))
        self.assertEqual(names_crc, zlib.crc32(data[names_at + name_off:names_at + name_off + name_len]))
        x, y, kind, category, flags, rank, ele, length, _, at_name = struct.unpack_from("<HHBBBBhBBI", data, 1600)
        self.assertEqual((kind, category, flags, rank, ele), (1, 10, 0, 0, -32768))  # the station before the bus stop
        self.assertEqual(data[names_at + at_name:names_at + at_name + length].decode(), "Zug é")
        self.assertAlmostEqual(x, 2 * 4891.97 + 900, delta=2)
        self.assertAlmostEqual(y, 1 * 4891.97 + 100, delta=2)

    def test_second_area_keeps_the_first(self):
        with tempfile.TemporaryDirectory() as out:
            path = Path(out) / f"points/10/{self.COL}/{self.ROW}.poi"
            a, b = self.tile(0, 0), self.tile(1, 0)
            names = lambda: sorted(r[7] for cell in mp.read_shard(path.read_bytes()) for r in cell)
            mp.write_places([at(*self.spot(0, 0), name="old"), at(*self.spot(1, 0), name="kept")], {a, b}, out)
            mp.write_places([at(*self.spot(0, 0), name="new"), at(*self.spot(1, 0), name="outside")], {a}, out)
            self.assertEqual(names(), [b"kept", b"new"])
            mp.write_places([], {a, b}, out)
            self.assertFalse(path.exists())

    def test_damage_is_seen(self):
        cells = [[(1, 2, 1, 7, 0, 0, -32768, b"name")]] + [[]] * 63
        data = mp.shard_bytes(self.COL, self.ROW, cells, 0)
        self.assertEqual(mp.read_shard(data), cells)
        for i in (0, 45, 70, 1601, len(data) - 1):
            bad = bytearray(data)
            bad[i] ^= 1
            with self.assertRaises(ValueError):
                mp.read_shard(bytes(bad))


if __name__ == "__main__":
    unittest.main()
