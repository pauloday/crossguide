#!/usr/bin/env python3
"""Packs esp32s31.json for the app (FlasherStub.java): pack.py <output>"""
import base64
import json
import pathlib
import struct
import sys

stub = json.loads((pathlib.Path(__file__).parent / "esp32s31.json").read_text())
out = struct.pack(">I", stub["entry"])
for part in ("text", "data"):
    data = base64.b64decode(stub[part])
    out += struct.pack(">II", stub[part + "_start"], len(data)) + data
pathlib.Path(sys.argv[1]).write_bytes(out)
