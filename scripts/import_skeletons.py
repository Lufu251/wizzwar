#!/usr/bin/env python3
"""Makes the enemies of The Long Night from the KayKit Character Pack: Skeletons 1.0 (CC0).

Usage: scripts/import_skeletons.py FOLDER_WITH_THE_PACKS_GLTF_FILES

Takes out the animations, because all characters of the pack share the ones in dummy.glb, and puts the weapons into the hands.
This makes the files about thirty times smaller. Nothing else is changed.
"""
import json
import struct
import sys
from pathlib import Path

ENEMIES = {  # file in assets/models: character, right hand, left hand
    "skeleton_mage.glb": ("Skeleton_Mage", "Skeleton_Staff", None),
    "skeleton_warrior.glb": ("Skeleton_Warrior", "Skeleton_Axe", "Skeleton_Shield_Large_A"),
    "skeleton_rogue.glb": ("Skeleton_Rogue", "Skeleton_Blade", None),
}


def read_glb(path):
    data = path.read_bytes()
    length = struct.unpack_from("<I", data, 12)[0]
    return json.loads(data[20:20 + length]), data[28 + length:]


class Buffer:
    """Copies only what is still used."""

    def __init__(self):
        self.data = bytearray()
        self.views = []
        self.accessors = []

    def view(self, source, blob, index):
        old = source["bufferViews"][index]
        start = old.get("byteOffset", 0)
        self.data += b"\0" * (-len(self.data) % 4)
        new = {k: v for k, v in old.items() if k not in ("buffer", "byteOffset")}
        self.views.append({"buffer": 0, "byteOffset": len(self.data), **new})
        self.data += blob[start:start + old["byteLength"]]
        return len(self.views) - 1

    def accessor(self, source, blob, index, seen):
        if index not in seen:
            new = dict(source["accessors"][index])
            view = new["bufferView"]
            if ("view", view) not in seen:
                seen["view", view] = self.view(source, blob, view)
            new["bufferView"] = seen["view", view]
            self.accessors.append(new)
            seen[index] = len(self.accessors) - 1
        return seen[index]

    def mesh(self, source, blob, mesh, seen):
        for p in mesh["primitives"]:
            p["indices"] = self.accessor(source, blob, p["indices"], seen)
            p["attributes"] = {k: self.accessor(source, blob, v, seen) for k, v in p["attributes"].items()}
        return mesh


def main():
    pack = Path(sys.argv[1])
    models = Path(__file__).resolve().parent.parent / "assets/models"
    for file, (character, right, left) in ENEMIES.items():
        gltf, blob = read_glb(pack / f"{character}.glb")
        out, seen = Buffer(), {}
        gltf.pop("animations", None)
        for mesh in gltf["meshes"]:
            out.mesh(gltf, blob, mesh, seen)
        for skin in gltf["skins"]:
            skin["inverseBindMatrices"] = out.accessor(gltf, blob, skin["inverseBindMatrices"], seen)
        for image in gltf["images"]:
            image["bufferView"] = out.view(gltf, blob, image["bufferView"])
        stone = next(i for i, m in enumerate(gltf["materials"]) if m["name"] == "skeleton")
        for weapon, hand in ((right, "handslot.r"), (left, "handslot.l")):
            if not weapon:
                continue
            source = json.loads((pack / f"{weapon}.gltf").read_text())
            mesh = out.mesh(source, (pack / f"{weapon}.bin").read_bytes(), source["meshes"][0], {})
            for p in mesh["primitives"]:
                p["material"] = stone  # the same picture
            gltf["meshes"].append(mesh)
            gltf["nodes"].append({"name": weapon, "mesh": len(gltf["meshes"]) - 1})
            next(n for n in gltf["nodes"] if n.get("name") == hand).setdefault("children", []).append(len(gltf["nodes"]) - 1)
        gltf["bufferViews"], gltf["accessors"] = out.views, out.accessors
        out.data += b"\0" * (-len(out.data) % 4)
        gltf["buffers"] = [{"byteLength": len(out.data)}]
        text = json.dumps(gltf, separators=(",", ":")).encode()
        text += b" " * (-len(text) % 4)
        with open(models / file, "wb") as f:
            f.write(struct.pack("<III", 0x46546C67, 2, 28 + len(text) + len(out.data)))
            f.write(struct.pack("<II", len(text), 0x4E4F534A) + text)
            f.write(struct.pack("<II", len(out.data), 0x004E4942) + out.data)
        print(file, (models / file).stat().st_size)


if __name__ == "__main__":
    main()
