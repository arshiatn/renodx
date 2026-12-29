# The test's shaders (tests.cpp): rt_kept_boxes and rt_place as they are, rt_place with one planted fault each and as it was before far trees'
# cards. shaders.py <repository> <out folder> <dxc.exe>
import pathlib, shutil, subprocess, sys

repo, out, dxc = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2]), sys.argv[3]
source = repo / "src/games/twattila/dlaa_helper"
FILES = ["rt_place.cs_6_5.hlsl", "rt_kept_boxes.cs_6_5.hlsl", "rt_kept_view.hlsli", "rt_sway.hlsli", "rt_fade_word.hlsli", "rt_scene_pieces.hlsli", "rt_corner_places.h"]
BASE = "a3626275e7"  # the last commit without the cards
# The build with the hits' materials fades what the game fades. Here the fade itself is a mark on every instance that is asked for it
# (tw_placed_materials' cell "fade" has the real one, whose helper has no cards); who is asked is the shader's own line.
FADE_ASKS = [("#if defined(RT_HIT_MATERIALS)\n    // A tree whose far tree card", "#if 1\n    // A tree whose far tree card"),
             ("[numthreads(", "void FadeDrawn(uint job_flags, inout uint4 tail) { tail.y |= FADE_MARK; }\n[numthreads(")]
# name, kernel, text, text in its place (None: as it is; a list: these pairs)
BUILDS = [
    ("KEPT_BOXES", "rt_kept_boxes", None, None),
    ("PLACE", "rt_place", None, None),
    ("PLACE_BASE", "rt_place", None, None),
    # A kept mesh says nothing of itself: beside the weak card of a tree whose mesh rests its turn both stand.
    ("PLACE_KEPT_MUTE", "rt_place", "if ((sway_flags & PLACE_CARDS) != 0u && !grass && !card) Insert(", "if (false) Insert("),
    # Every tree is whole.
    ("PLACE_SHARE_LOST", "rt_place", "share = 1.f - asfloat(rows_streamed.Load(rows + 60u));", "share = 1.f;"),
    # What the last frame said of the cards stays.
    ("PLACE_HEAD_KEPT", "rt_place", "scratch.Store2(ScratchCards(), uint2(0u, 0u));", ""),
    # A card without the flag NVIDIA gives her cards.
    ("PLACE_CARD_ASKED", "rt_place", "(((job.w & PLACE_CARD) != 0u)      ? INSTANCE_FORCE_OPAQUE", "(((job.w & PLACE_CARD) != 0u)      ? 0u"),
    # A swaying tree's still copy stays hidden while the tree fades: its swaying copy is left out then, so nothing stands there.
    ("PLACE_STILL_HIDDEN", "rt_place", " && !((sway_flags & SWAY_CUT) != 0u && share < 1.f)", ""),
    # Another host's frames hear the shares.
    ("PLACE_SHARE_ALWAYS", "rt_place", "(sway_flags & PLACE_CARDS) != 0u", "true"),
    ("PLACE_FADES", "rt_place", FADE_ASKS, None),
    # A tree that stands for its card is still faded by the game's number.
    ("PLACE_FADES_STANDING", "rt_place", [*FADE_ASKS, ("if (share == 1.f) FadeDrawn(", "FadeDrawn(")], None),
]
for name, kernel, old, new in BUILDS:
    folder = out / "shaders" / name
    folder.mkdir(parents=True, exist_ok=True)
    for file in FILES + ([] if name == "PLACE_BASE" else ["rt_place_key.hlsli"]):  # the base has none
        if name == "PLACE_BASE":
            (folder / file).write_bytes(subprocess.run(["git", "-C", str(repo), "show", f"{BASE}:src/games/twattila/dlaa_helper/{file}"],
                                                       check=True, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE).stdout)
        else:
            shutil.copyfile(source / file, folder / file)
    if old:
        path = folder / f"{kernel}.cs_6_5.hlsl"
        text = path.read_text(encoding="utf-8")
        for one, other in old if isinstance(old, list) else [(old, new)]:
            if text.count(one) != 1 and name != "PLACE_SHARE_ALWAYS" or one not in text:
                sys.exit(f"{name}: its text is {text.count(one)} times in the shader")
            text = text.replace(one, other)
        path.write_text(text, encoding="utf-8")
    subprocess.run([dxc, "-nologo", "-T", "cs_6_5", "-E", "main", "-O3", "-Fh", str(out / f"{name.lower()}.h"), "-Vn", name,
                    str(folder / f"{kernel}.cs_6_5.hlsl")], check=True, stdin=subprocess.DEVNULL)
print(len(BUILDS), "shaders")
