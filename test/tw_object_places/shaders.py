# The helper's shaders of the test: rt_place and rt_kept_boxes as they are, rt_place with one planted fault and as it was before
# RT_PLACE_LISTED (B16). rt_kept_boxes must be the same bytes as before. And rt_core.hpp as it was before, for streams.cpp's second program
# (base.yaml, the compiler's file overlay).
# shaders.py <repository> <out folder> <dxc.exe>
import json, os, pathlib, re, shutil, subprocess, sys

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
def compiled(name, kernel, cache=True):
    """The kernel's code; without `cache` from the compiler itself, not from a caching dxc.exe's store."""
    subprocess.run([dxc, "-nologo", "-T", "cs_6_5", "-E", "main", "-O3", "-Fh", str(out / f"{name.lower()}.h"), "-Fo", str(out / f"{name.lower()}.cso"), "-Vn", name,
                    str(out / "shaders" / name / f"{kernel}.cs_6_5.hlsl")], check=True, stdin=subprocess.DEVNULL, env=os.environ if cache else {**os.environ, "BC_OFF": "1"})
    return (out / f"{name.lower()}.cso").read_bytes()


made = {}
for name, kernel, change in BUILDS:
    folder = out / "shaders" / name
    folder.mkdir(parents=True, exist_ok=True)
    for file in FILES + ([] if change == BASE else ["rt_fade_word.hlsli"]):  # BASE has none
        if change == BASE:
            (folder / file).write_bytes(subprocess.run(["git", "-C", str(repo), "show", f"{BASE}:{FOLDER}/{file}"], check=True, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE).stdout)
        else:
            shutil.copyfile(repo / FOLDER / file, folder / file)
    if change == BASE:
        # Its vertices were typed; their view is raw since 07784bd8e (place_card.hpp), a wanted change: the same reads, so that what is
        # left to differ is RT_PLACE_LISTED's.
        text = (folder / f"{kernel}.cs_6_5.hlsl").read_text(encoding="utf-8")
        text, typed = re.subn(r"\bBuffer<float4>( vertex_positions)", r"ByteAddressBuffer\1", text)
        text, threes = re.subn(r"vertex_positions\[([^\]]+)\]\.xyz", r"asfloat(vertex_positions.Load3((\1) * 16u))", text)
        text, fours = re.subn(r"vertex_positions\[([^\]]+)\]", r"asfloat(vertex_positions.Load4((\1) * 16u))", text)
        if (typed, threes, fours) != (1, 1 if kernel == "rt_kept_boxes" else 0, 3):
            sys.exit(f"{name}: {typed} declarations, {threes} and {fours} reads of its vertices")
        (folder / f"{kernel}.cs_6_5.hlsl").write_text(text, encoding="utf-8")
    if isinstance(change, tuple):
        text = (folder / f"{kernel}.cs_6_5.hlsl").read_text(encoding="utf-8")
        if text.count(change[0]) != 1:
            sys.exit(f"{name}: its text is {text.count(change[0])} times there")
        (folder / f"{kernel}.cs_6_5.hlsl").write_text(text.replace(*change), encoding="utf-8")
    made[name] = {compiled(name, kernel)}
# dxc 1.9.2609.5 does not always give the same bytes for the same text: sides that differ are compiled a second and a third time. One
# answer that both give is the same shader; a real change never has one.
sides = "KEPT_BOXES", "KEPT_BOXES_BASE"
flip = made[sides[0]] != made[sides[1]]
for _ in range(2):
    if not made[sides[0]] & made[sides[1]]:
        for name in sides:
            made[name].add(compiled(name, "rt_kept_boxes", False))
if not made[sides[0]] & made[sides[1]]:
    sys.exit("B16 FAIL: rt_kept_boxes is not the bytes it was, in three builds")
print("B16 PASS rt_kept_boxes is the bytes it was" + (" (a flip of the compiler: other bytes at first, the same when compiled again)" if flip else ""))
# And the last one where a mesh without room was forgotten (parent.yaml): B27 and S27 must fail over it.
core = "src/games/twattila/rt_core.hpp"
for name, commit in (("base", BASE), ("parent", "405fd55fc")):
    text = subprocess.run(["git", "-C", str(repo), "show", f"{commit}:{core}"], check=True, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE).stdout.decode("utf-8")
    # Names that dlaa_bridge.h has otherwise since: Smoke Light's cells are three numbers, their slices (48 then) the last. No smoke here.
    for old, new, times in (("const std::array<uint32_t, 2> smoke_light_cells", "const std::array<uint32_t, 3> smoke_light_cells", 1),
                            ("dlaa_bridge::RT_VOLUME_SLICES", "48u", 3)):
        if text.count(old) != times:
            sys.exit(f"rt_core.hpp of {commit}: {old} is {text.count(old)} times there")
        text = text.replace(old, new)
    (out / f"rt_core_{name}.hpp").write_bytes(text.encode("utf-8"))
    # And the table of torch places as it was with it: the graphics card makes it since 525873bec.
    tables = ("rt_light_table.hpp", "rt_light_table.h")
    for file in tables:
        (out / f"{name}_{file}").write_bytes(subprocess.run(["git", "-C", str(repo), "show", f"{commit}:src/games/twattila/{file}"], check=True, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE).stdout)
    (out / f"{name}.yaml").write_text(json.dumps({"version": 0, "case-sensitive": "false", "use-external-names": "false", "roots": [
        {"name": (repo / core).parent.resolve().as_posix(), "type": "directory", "contents": [
            {"name": file, "type": "file", "external-contents": (out / made).resolve().as_posix()}
            for file, made in (("rt_core.hpp", f"rt_core_{name}.hpp"), *((file, f"{name}_{file}") for file in tables))]}]}, indent=1), encoding="utf-8")
