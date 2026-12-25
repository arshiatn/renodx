"""A recording as a card without NVIDIA's clusters leaves it (R-2939), for plays with RENODX_TW_NO_CLUSTERS: the player refuses one made with
them ("recorded on another device"). Without a graphics card.
  python -I -B plain.py <recording folder> <new folder> [<recording folder> <new folder> ...]
The state says no clusters and has neither cluster sets nor their pool; its histories, meshes and pools stay. The requests are the recording's own files: the
helper takes no compact draw without clusters. Folders with one state.bin share one new one."""
import os, pathlib, sys
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import scene

BUFFER, FIELD, SET = 4, 5, 7  # rt_recording.h ChunkKind
# A device's own choice, and what the clusters' room counted: 0 without them.
ZEROED = {"clusters", "template_bytes", "clusters_crowded", "set_drops"}
WANTED = ({"clusters_wanted"}, {"templated_wanted", "built_wanted"})  # the last: recordings from before the clusters' places by their sizes


def write_state(source, target):
    file, left_out, zeroed = scene.mapped(source), 0, set()
    with open(target, "xb") as out:
        out.write(file[:96])
        end = 96
        for kind, name, at, size in scene.chunks(file):
            start, end = end, at + size
            if kind == SET:
                left_out += 1
            elif kind == BUFFER and name in ("set_pool", "template_offsets"):
                continue
            elif kind == FIELD and name in ZEROED.union(*WANTED):
                out.write(file[start:at] + bytes(size))
                zeroed.add(name)
            else:
                for first in range(start, end, 1 << 26):
                    out.write(file[first:min(first + (1 << 26), end)])
        out.write(file[end:])
    if zeroed - ZEROED not in WANTED or not ZEROED <= zeroed or left_out == 0:
        raise SystemExit(f"not a recording with clusters: {left_out} sets, fields {sorted(zeroed)}")
    print(f"{target}: {left_out} cluster sets left out")


def main(*folders):
    states = []  # (a recording's state.bin, its copy without clusters)
    for folder, new in zip(map(pathlib.Path, folders[::2]), map(pathlib.Path, folders[1::2]), strict=True):
        new.mkdir(parents=True)
        for path in folder.iterdir():
            if path.is_file() and path.name != "state.bin" and not path.name.startswith(("output_", "digest_")):
                os.link(path, new / path.name)
        made = [copy for state, copy in states if os.path.samefile(state, folder / "state.bin")]
        if made:
            os.link(made[0], new / "state.bin")
        else:
            write_state(folder / "state.bin", new / "state.bin")
            states.append((folder / "state.bin", new / "state.bin"))


if __name__ == "__main__":
    main(*sys.argv[1:])
