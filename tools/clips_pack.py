#!/usr/bin/env python3
"""Makes assets/animaciones/feditor.glb: the few clips that come with the editor, without the figure, out of the free
standard packs "Universal Animation Library" 1 and 2 of Quaternius (CC0-1.0, https://quaternius.com).

    python3 -I tools/clips_pack.py <AnimationLibrary_Godot_Standard.glb> <UAL2_Standard.glb>

The two have different skeletons, so that it makes a file for each: feditor.glb and feditor2.glb."""
import json
import pathlib
import struct
import sys

WANTED = [["Walk_Loop", "Walk_Formal_Loop", "Jog_Fwd_Loop", "Idle_Loop", "Idle_Talking_Loop", "Sitting_Idle_Loop", "Sitting_Talking_Loop", "Fixing_Kneeling"],
          ["Idle_TalkingPhone_Loop", "Idle_FoldArms_Loop", "Walk_Carry_Loop"]]
OUT = pathlib.Path(__file__).resolve().parent.parent / "assets/animaciones"
OUT.mkdir(exist_ok=True)
for path, wanted, name in zip(sys.argv[1:], WANTED, ["feditor.glb", "feditor2.glb"]):
    d = open(path, "rb").read()
    n = struct.unpack("<I", d[12:16])[0]
    j = json.loads(d[20:20 + n])
    blob = d[28 + n:]
    out, acc, views = bytearray(), [], []

    def keep(k, part, clock):
        a = dict(j["accessors"][k])
        v = j["bufferViews"][a["bufferView"]]
        size = {5126: 4}[a["componentType"]] * {"SCALAR": 1, "VEC3": 3, "VEC4": 4}[a["type"]]
        assert v.get("byteStride", size) == size
        at = v.get("byteOffset", 0) + a.pop("byteOffset", 0)
        views.append({"buffer": 0, "byteOffset": len(out), "byteLength": size * a["count"]})
        data = blob[at:at + size * a["count"]]
        if part:
            c = j["accessors"][clock]
            o = j["bufferViews"][c["bufferView"]].get("byteOffset", 0) + c.get("byteOffset", 0)
            t = struct.unpack(f"<{c['count']}f", blob[o:o + 4 * c["count"]])
            take = [i for i, x in enumerate(t) if part[0] <= x <= part[1]] or [0]
            data = b"".join(data[i * size:(i + 1) * size] for i in take)
            if k == clock:
                v_ = [max(0.0, x - part[0]) for x in struct.unpack(f"<{len(take)}f", data)]
                data, a["min"], a["max"] = struct.pack(f"<{len(take)}f", *v_), [v_[0]], [v_[-1]]
            a["count"] = len(take)
            views[-1]["byteLength"] = len(data)
        out.extend(data)
        a["bufferView"] = len(views) - 1
        acc.append(a)
        return len(acc) - 1

    # (only the part down at the wheel: getting down and up again is the game's)
    cut = {"Fixing_Kneeling": (1.3, 3.9)}
    anims, seen = [], {}
    for a in j["animations"]:
        if a["name"] not in wanted:
            continue
        ss, cc = [], []
        for c in a["channels"]:
            if c["target"]["path"] == "scale":
                continue
            s = a["samplers"][c["sampler"]]
            for k in (s["input"], s["output"]):
                if k not in seen:
                    seen[k] = keep(k, cut.get(a["name"]), s["input"])
            cc.append({"sampler": len(ss), "target": c["target"]})
            ss.append({"input": seen[s["input"]], "output": seen[s["output"]], "interpolation": s.get("interpolation", "LINEAR")})
        anims.append({"name": a["name"], "samplers": ss, "channels": cc})
    assert len(anims) == len(wanted), [a["name"] for a in j["animations"]]
    nodes = [{k: v for k, v in x.items() if k in ("name", "children", "translation", "rotation", "scale")} for x in j["nodes"]]
    g = {"asset": {"version": "2.0", "copyright": "Quaternius, CC0-1.0"}, "nodes": nodes, "scenes": [{"nodes": j["scenes"][0]["nodes"]}], "scene": 0,
         "animations": anims, "accessors": acc, "bufferViews": views, "buffers": [{"byteLength": len(out)}]}
    t = json.dumps(g, separators=(",", ":")).encode()
    t += b" " * (-len(t) % 4)
    out += b"\0" * (-len(out) % 4)
    (OUT / name).write_bytes(struct.pack("<4sII", b"glTF", 2, 28 + len(t) + len(out)) + struct.pack("<I4s", len(t), b"JSON") + t + struct.pack("<I4s", len(out), b"BIN\0") + out)
    print(name, (OUT / name).stat().st_size // 1024, "KB")
