# The card test's shaders (card.cpp): rt_kept_boxes and rt_place as they are, then rt_place with one planted fault each.
# shaders.py <repository> <out folder> <dxc.exe>
import pathlib, re, shutil, subprocess, sys

repo, out, dxc = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2]), sys.argv[3]
source = repo / "src/games/twattila/dlaa_helper"
FILES = ["rt_place.cs_6_5.hlsl", "rt_kept_boxes.cs_6_5.hlsl", "rt_kept_view.hlsli", "rt_sway.hlsli", "rt_place_key.hlsli", "rt_fade_word.hlsli", "rt_scene_pieces.hlsli", "rt_corner_places.h"]
# name, kernel, file, text, text in its place
BUILDS = [
    ("KEPT_BOXES", "rt_kept_boxes", None, None, None),
    ("PLACE", "rt_place", None, None, None),
    # C14: gone outside the view, kept in it.
    ("PLACE_TURNED", "rt_place", "rt_place.cs_6_5.hlsl", "if (in_view) return false;", "if (!in_view) return false;"),
    # view: the view's own five normals alone (the box beside a corner of the view counts as in it).
    ("PLACE_FIVE_AXES", "rt_place", "rt_kept_view.hlsli", "box_axis < 3u; ++box_axis", "box_axis < 0u; ++box_axis"),
    # box: the left-out triangles' corners counted (0 in place of not a number).
    ("KEPT_BOXES_ALL", "rt_kept_boxes", "rt_kept_boxes.cs_6_5.hlsl", "if (any((asuint(captured) & EXPONENT) == EXPONENT)) continue;",
     "if (any((asuint(captured) & EXPONENT) == EXPONENT)) { low = min(low, 0.f); high = max(high, 0.f); continue; }"),
    # box, C1: the box along the world's axes round the first instance, as it was before the reviews; its pair in rt_place.
    # box: every corner the next one (the last one a word of the build rows behind them), as with a wrong stride or start in the vertices.
    ("KEPT_BOXES_NEXT", "rt_kept_boxes", "rt_kept_boxes.cs_6_5.hlsl", "SceneCorner(capture.x + corner)", "SceneCorner(capture.x + corner + 1u)"),
    ("KEPT_BOXES_WORLD", "rt_kept_boxes", "rt_kept_boxes.cs_6_5.hlsl", "mul(to_own, captured - float3(row0.w, row1.w, row2.w))", "captured"),
    ("PLACE_WORLD", "rt_place", "rt_place.cs_6_5.hlsl", "float3x4(build_rows[record * 3u], build_rows[record * 3u + 1u], build_rows[record * 3u + 2u])",
     "float3x4(1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f)"),
    # off: the table's bits 64 and 128, which the helper always sends, heard without the row.
    ("PLACE_ONCE_WITHOUT", "rt_place", "rt_place.cs_6_5.hlsl", "(own_motion && (blas.x & 64u) != 0u)", "((blas.x & 64u) != 0u)"),
    ("PLACE_REST_WITHOUT", "rt_place", "rt_place.cs_6_5.hlsl", "(!own_motion || (blas.x & 128u) == 0u)", "((blas.x & 128u) == 0u)"),
    # A6: a view without a far plane (Unreal's), as the box test took it before: the near plane for the far one.
    ("PLACE_NO_FAR", "rt_place", "rt_kept_view.hlsli", "abs(slope) < 1e-6f ? 1e6f : -start / slope", "-start / slope"),
    # nobox: a mesh without a box never in view.
    ("PLACE_NO_BOX", "rt_place", "rt_place.cs_6_5.hlsl", "in_view = NearView(", "in_view = !own_motion && NearView("),
    # key, off: the key's first half alone.
    ("PLACE_HALF_KEY", "rt_place", "rt_place_key.hlsli", "return uint2(key ^ (key >> 15), check ^ (check >> 15)) | 1u;", "return uint2(key ^ (key >> 15), 0u) | 1u;"),
    # off: the "moved" rule deaf to six of its nine cells.
    ("PLACE_MOVED_MISSED", "rt_place", "rt_place.cs_6_5.hlsl", "if (InTable(MovedKey(", "if (x == 1 && InTable(MovedKey("),
    # sway: a draw's trees_sway bit not heard.
    ("PLACE_SWAY_UNHEARD", "rt_place", "rt_place.cs_6_5.hlsl", "|| (job.w & PLACE_SWAYS_WHOLE) != 0u", "|| false"),
    # cloth: an awning's mask without its second bit, drawn and kept; the second bit alone, so that no ray but its own meets it.
    ("PLACE_CLOTH_DRAWN", "rt_place", "rt_place.cs_6_5.hlsl", "(((job.w & PLACE_TABLE_CLOTH) != 0u) ? TABLE_CLOTH_INSTANCE : 0u)", "0u"),
    ("PLACE_CLOTH_KEPT", "rt_place", "rt_place.cs_6_5.hlsl", "((before.x >> 24) & TABLE_CLOTH_INSTANCE)", "0u"),
    ("PLACE_CLOTH_ALONE", "rt_place", "rt_place.cs_6_5.hlsl", "(SOLID_INSTANCE | (((job.w & PLACE_TABLE_CLOTH) != 0u) ? TABLE_CLOTH_INSTANCE : 0u))",
     "(((job.w & PLACE_TABLE_CLOTH) != 0u) ? TABLE_CLOTH_INSTANCE : SOLID_INSTANCE)"),
    # scratch: what the scratch held read as this frame's (the second halves of the table's keys not cleared).
    ("PLACE_OLD_CHECKS", "rt_place", "rt_place.cs_6_5.hlsl", "scratch.Store4(ScratchChecks() + index * 16u, uint4(0u, 0u, 0u, 0u));", ";"),
    # off: rt_place as it was before the row (BASE).
    ("PLACE_BEFORE", "rt_place", "rt_place.cs_6_5.hlsl", None, None),
]
# The last commit without the row. A later change of rt_place that is meant to show with the row off needs a newer one here,
# with the row's own lines taken out.
BASE = "82af06cbc"
for name, kernel, changed, old, new in BUILDS:
    folder = out / "shaders" / name
    folder.mkdir(parents=True, exist_ok=True)
    for file in FILES:
        shutil.copyfile(source / file, folder / file)
    if name == "PLACE_BEFORE":
        text = subprocess.run(["git", "-C", str(repo), "show", f"{BASE}:src/games/twattila/dlaa_helper/{changed}"],
                              check=True, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE).stdout.decode("utf-8")
        # Its vertices were typed; their view is raw since: the same four floats.
        text, typed = re.subn(r"Buffer<float4>( vertex_positions)", r"ByteAddressBuffer\1", text)
        text, reads = re.subn(r"vertex_positions\[([^\]]+)\]", r"asfloat(vertex_positions.Load4((\1) * 16u))", text)
        if (typed, reads) != (1, 3):
            sys.exit(f"{name}: {typed} declarations and {reads} reads of its vertices")
        (folder / changed).write_text(text, encoding="utf-8")
        # Its keys stood in it; today's rt_sway.hlsli brings them.
        (folder / "rt_sway.hlsli").write_bytes(subprocess.run(["git", "-C", str(repo), "show", f"{BASE}:src/games/twattila/dlaa_helper/rt_sway.hlsli"],
                                                              check=True, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE).stdout)
    elif changed:
        text = (folder / changed).read_text(encoding="utf-8")
        if text.count(old) != 1:
            sys.exit(f"{name}: its text is {text.count(old)} times in {changed}")
        (folder / changed).write_text(text.replace(old, new), encoding="utf-8")
    subprocess.run([dxc, "-nologo", "-T", "cs_6_5", "-E", "main", "-O3", "-Fh", str(out / f"{name.lower()}.h"), "-Vn", name,
                    str(folder / f"{kernel}.cs_6_5.hlsl")], check=True, stdin=subprocess.DEVNULL)
# rays, ordr: the test's own shader.
subprocess.run([dxc, "-nologo", "-T", "cs_6_5", "-E", "main", "-O3", "-Fh", str(out / "top_rays.h"), "-Vn", "TOP_RAYS",
                str(pathlib.Path(__file__).with_name("top_rays.cs_6_5.hlsl"))], check=True, stdin=subprocess.DEVNULL)
print(len(BUILDS) + 1, "shaders")
