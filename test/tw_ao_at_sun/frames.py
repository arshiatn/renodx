"""tests.cpp's recorded frames: from tw_d3d11_replay's recordings (manifest.json and blobs, only read) a day's and a night's
AO draw and first sun draw. Writes frames.txt (name|depth|camera|ssao constants|lighting constants) and the constants, 4096
bytes each, into <out>. The depth stays in the recording. Both draws have to read the same depth and camera.
  python -I -B frames.py <recordings root> <out>"""
import glob
import json
import os
import sys


def main():
    root, out = sys.argv[1:3]
    os.makedirs(out, exist_ok=True)
    lines = []
    for name, pattern in (("day", "*day1*"), ("night", "*night1*")):
        for path in sorted(glob.glob(os.path.join(root, "d11cap64_" + pattern, "*", "frame_*", "manifest.json"))):
            with open(path, encoding="utf-8") as file:
                manifest = json.load(file)
            folder = os.path.join(os.path.dirname(path), "blobs")

            def blob(index):
                return os.path.join(folder, manifest["copies"][index]["subresources"][0]["blob"])

            events = {}
            for event in manifest["events"]:
                events.setdefault(event["name"], event["host"]["ps"])
            if "ao.draw" not in events or "bounce.sun_draw" not in events:
                continue
            ao, sun = events["ao.draw"], events["bounce.sun_draw"]
            ao_views, sun_views = dict((v[0], v[1]) for v in ao["srv"]), dict((v[0], v[1]) for v in sun["srv"])
            ao_constants, sun_constants = dict((c[0], c[1]) for c in ao["cb"]), dict((c[0], c[1]) for c in sun["cb"])
            assert blob(ao_views[0]) == blob(sun_views[3]), path
            with open(blob(ao_constants[0]), "rb") as a, open(blob(sun_constants[0]), "rb") as b:
                assert a.read() == b.read(), path
            row = [name + " " + os.path.basename(os.path.dirname(path)), blob(ao_views[0])]
            for label, index in (("camera", ao_constants[0]), ("ssao", ao_constants[1]), ("lighting", sun_constants[2])):
                with open(blob(index), "rb") as file:
                    data = file.read()
                assert len(data) <= 4096, (path, label, len(data))
                row.append(os.path.join(out, name + "_" + label + ".bin"))
                with open(row[-1], "wb") as file:
                    file.write(data.ljust(4096, b"\0"))
            lines.append("|".join(row))
            break
    assert len(lines) == 2, lines
    with open(os.path.join(out, "frames.txt"), "w", encoding="utf-8") as file:
        file.write("\n".join(lines) + "\n")
    print("\n".join(lines))


main()
