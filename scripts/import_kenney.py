#!/usr/bin/env python3
"""Repairs .glb files of Kenney's Nature Kit so that the game can read them.

Usage: python3 -I scripts/import_kenney.py SOURCE_DIR NAME...   (writes to assets/models)
The exporter named a child as the root of the scene, which glTF does not allow, and stored colours as sRGB instead of linear values.
"""
import json
import pathlib
import struct
import sys


def linear(c):
    return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4


def convert(data):
    magic, version, _, length, kind = struct.unpack("<4sIII4s", data[:20])
    if magic != b"glTF" or version != 2 or kind != b"JSON":
        raise ValueError("not a glTF 2 binary")
    doc, rest = json.loads(data[20:20 + length]), data[20 + length:]
    children = {c for n in doc["nodes"] for c in n.get("children", [])}
    for scene in doc["scenes"]:
        scene["nodes"] = [i for i in range(len(doc["nodes"])) if i not in children]
    for m in doc.get("materials", []):
        pbr = m["pbrMetallicRoughness"]
        c = pbr.get("baseColorFactor", [1, 1, 1, 1])
        pbr["baseColorFactor"] = [round(linear(x), 5) for x in c[:3]] + [c[3]]
    text = json.dumps(doc, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    return struct.pack("<4sIII4s", b"glTF", 2, 20 + len(text) + len(rest), len(text), b"JSON") + text + rest


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    out = pathlib.Path(__file__).resolve().parent.parent / "assets" / "models"
    for name in sys.argv[2:]:
        (out / f"{name}.glb").write_bytes(convert((pathlib.Path(sys.argv[1]) / f"{name}.glb").read_bytes()))
