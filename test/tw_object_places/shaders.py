# The helper's shaders of the test: rt_place and rt_kept_boxes as they are, rt_place with one planted fault and as it was before
# RT_PLACE_LISTED (B16). rt_kept_boxes must be the same bytes as before. And rt_core.hpp as it was before, for streams.cpp's second program
# (base.yaml, the compiler's file overlay).
# shaders.py <repository> <out folder> <dxc.exe>
import json, pathlib, shutil, subprocess, sys

repo, out, dxc = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2]), sys.argv[3]
FOLDER = "src/games/twattila/dlaa_helper"
FILES = ["rt_place.cs_6_5.hlsl", "rt_kept_boxes.cs_6_5.hlsl", "rt_kept_view.hlsli", "rt_sway.hlsli"]
BASE = "462df8f7a"  # the last commit without RT_PLACE_LISTED
BUILDS = [
    ("KEPT_BOXES", "rt_kept_boxes", None),
    ("KEPT_BOXES_BASE", "rt_kept_boxes", BASE),
    ("PLACE", "rt_place", None),
    ("PLACE_BASE", "rt_place", BASE),
    # B6: the claim asked for things of the list, too.
    ("PLACE_CLAIMED", "rt_place", ("if ((job_flags & PLACE_LISTED) != 0u) {", "if (false) {")),
]
for name, kernel, change in BUILDS:
    folder = out / "shaders" / name
    folder.mkdir(parents=True, exist_ok=True)
    for file in FILES:
        if change == BASE:
            (folder / file).write_bytes(subprocess.run(["git", "-C", str(repo), "show", f"{BASE}:{FOLDER}/{file}"], check=True, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE).stdout)
        else:
            shutil.copyfile(repo / FOLDER / file, folder / file)
    if isinstance(change, tuple):
        text = (folder / f"{kernel}.cs_6_5.hlsl").read_text(encoding="utf-8")
        if text.count(change[0]) != 1:
            sys.exit(f"{name}: its text is {text.count(change[0])} times there")
        (folder / f"{kernel}.cs_6_5.hlsl").write_text(text.replace(*change), encoding="utf-8")
    subprocess.run([dxc, "-nologo", "-T", "cs_6_5", "-E", "main", "-O3", "-Fh", str(out / f"{name.lower()}.h"), "-Fo", str(out / f"{name.lower()}.cso"), "-Vn", name,
                    str(folder / f"{kernel}.cs_6_5.hlsl")], check=True, stdin=subprocess.DEVNULL)
if (out / "kept_boxes.cso").read_bytes() != (out / "kept_boxes_base.cso").read_bytes():
    sys.exit("B16 FAIL: rt_kept_boxes is not the bytes it was")
print("B16 PASS rt_kept_boxes is the bytes it was")
# And the last one where a mesh without room was forgotten (parent.yaml): B27 and S27 must fail over it.
core = "src/games/twattila/rt_core.hpp"
for name, commit in (("base", BASE), ("parent", "405fd55fc")):
    (out / f"rt_core_{name}.hpp").write_bytes(subprocess.run(["git", "-C", str(repo), "show", f"{commit}:{core}"], check=True, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE).stdout)
    (out / f"{name}.yaml").write_text(json.dumps({"version": 0, "case-sensitive": "false", "use-external-names": "false", "roots": [
        {"name": (repo / core).parent.resolve().as_posix(), "type": "directory", "contents": [
            {"name": "rt_core.hpp", "type": "file", "external-contents": (out / f"rt_core_{name}.hpp").resolve().as_posix()}]}]}, indent=1), encoding="utf-8")
