# The card test's shaders (tests.cpp): the real rt_place and rt_kept_boxes, the add-on's own with one planted fault each, and rt_core.hpp
# with the faults a shader can't show, each behind `test_fault` (the second exe's); rt_shadows.hpp and ray_tracing.hpp with their keys' (rays.cpp).
# shaders.py <repository> <out folder> <dxc.exe> <fxc.exe>
import pathlib, shutil, subprocess, sys

repo, out, dxc, fxc = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2]), sys.argv[3], sys.argv[4]
games = repo / "src/games"


def changed(text, old, new, name):
    if text.count(old) != 1:
        sys.exit(f"{name}: its text is there {text.count(old)} times")
    return text.replace(old, new)


# name, file, profile, text, text in its place
FAULTS = [
    # A3: every group starts at the first instance.
    ("ROWS_START_FAULT", "rt_unreal_rows.vs_5_0.hlsl", "vs_5_0", "instance + asuint(factory[r].x)", "instance"),
    # A4: both levels on their sides of the half; none near it.
    ("ROWS_BOTH_FAULT", "rt_unreal_rows.vs_5_0.hlsl", "vs_5_0", "level >= -0.5f && level < 0.5f", "level > -0.9f && level < 0.9f"),
    ("ROWS_NONE_FAULT", "rt_unreal_rows.vs_5_0.hlsl", "vs_5_0", "level >= -0.5f && level < 0.5f", "level >= -0.4f && level < 0.4f"),
    # A10: what can't stand anywhere goes in as it is.
    ("ROWS_ZERO_FAULT", "rt_unreal_rows.vs_5_0.hlsl", "vs_5_0", "abs(determinant) >= 1e-12f && all(isfinite(a)) && all(isfinite(b))\n                    && all(isfinite(c)) && all(isfinite(place))",
     "determinant != 12345.f"),
    # A2: the first instance's pose (287D5CA8's buffers and rows).
    ("REST_POSE_FAULT", "rt_unreal_rest.vs_5_0.hlsl", "vs_5_0", "  corner = float4(position.xyz * 0.01f, 1.f);",
     "  const uint at = asuint(start[13].x);\n  corner = float4((position.x * transforms[at * 3u].xyz + position.y * transforms[at * 3u + 1u].xyz + position.z * transforms[at * 3u + 2u].xyz) * 0.01f, 1.f);"),
    # A2: a still copy's UV read at its own number; two draws' scales swapped.
    ("VERTICES_ID_FAULT", "rt_vertices.cs_5_0.hlsl", "cs_5_0", "captured_uv[id - rt_vertices.w + rt_vertices_world.x]", "captured_uv[id]"),
    ("VERTICES_SWAP_FAULT", "rt_vertices.cs_5_0.hlsl", "cs_5_0", "rt_vertices_world.w - index)", "rt_vertices_world.w - (index ^ 1u))"),
]
DEFINES = ["/DRT_VERTICES_RELATIVE", "/DRT_VERTICES_UV_SCALES", "/DRT_VERTICES_WORLD_AFTER", "/DRT_VERTICES_WORLD_UV"]  # talesofarise\rt_vertices.cs_5_0.hlsl's
for name, file, profile, old, new in FAULTS:
    folder = out / "shaders" / name
    folder.mkdir(parents=True, exist_ok=True)
    text = changed((games / "twattila" / file).read_text(encoding="utf-8"), old, new, name)
    if name == "REST_POSE_FAULT":
        text = changed(text, "void main(", "cbuffer game : register(b0) { float4 start[14]; }\nBuffer<float4> transforms : register(t1);\nvoid main(", name)
    (folder / file).write_text(text, encoding="utf-8")
    shutil.copyfile(games / "twattila/rt_steps.hlsli", folder / "rt_steps.hlsli")  # rt_vertices includes it
    subprocess.run([fxc, "/nologo", "/T", profile, "/E", "main", "/O3", *(DEFINES if profile == "cs_5_0" else []), "/Fh", str(out / f"{name.lower()}.h"), "/Vn", name, str(folder / file)],
                   check=True, stdin=subprocess.DEVNULL)
for name, kernel in (("PLACE", "rt_place"), ("KEPT_BOXES", "rt_kept_boxes")):
    subprocess.run([dxc, "-nologo", "-T", "cs_6_5", "-E", "main", "-O3", "-Fh", str(out / f"{name.lower()}.h"), "-Vn", name,
                    str(games / f"twattila/dlaa_helper/{kernel}.cs_6_5.hlsl")], check=True, stdin=subprocess.DEVNULL)

core = (games / "twattila/rt_core.hpp").read_text(encoding="utf-8")
for name, old, new in (
    ("1 the turn of 4 frames", "!corners_wanted && !once_wanted && shader.layout == nullptr && !seen.all_draws", "!corners_wanted && !once_wanted && (shader.layout == nullptr || test_fault == 1) && !seen.all_draws"),
    ("2 a frame late", "    if (build_texels != 0) {\n      runtime.placements.push_back(", "    if (build_texels != 0 && test_fault != 2) {\n      runtime.placements.push_back("),
    ("3 a cut from 25 m", "> KEPT_MOVE_LIMIT;", "> ((test_fault == 3) ? 25.f : KEPT_MOVE_LIMIT);"),
    ("4 a cut by a turn", "(kept_cut ? dlaa_bridge::RT_SCENE_CAMERA_CUT : 0u)", "((kept_cut || test_fault == 4) ? dlaa_bridge::RT_SCENE_CAMERA_CUT : 0u)"),
    ("6 a group of one by its object's matrix", "host.object_engine != nullptr && shader.layout == nullptr && shader.key_family == 0u",
     "host.object_engine != nullptr && (shader.layout == nullptr || test_fault == 6) && shader.key_family == 0u"),
    ("5 b12 and b13 without their ranges", "      Context1(native, shader.hash)->VSSetConstantBuffers1(UNREAL_CONSTANTS_SLOT, 2, game_row_constants.data(), game_row_firsts.data(), game_row_counts.data());",
     "      if (test_fault == 5) { native->VSSetConstantBuffers(UNREAL_CONSTANTS_SLOT, 2, game_row_constants.data()); } else { Context1(native, shader.hash)->VSSetConstantBuffers1(UNREAL_CONSTANTS_SLOT, 2, game_row_constants.data(), game_row_firsts.data(), game_row_counts.data()); }"),
):
    core = changed(core, old, new, name)
folder = out / "faults/src/games/twattila"
folder.mkdir(parents=True, exist_ok=True)
(folder / "rt_core.hpp").write_text(core, encoding="utf-8")
shadows = (games / "talesofarise_dlss/rt_shadows.hpp").read_text(encoding="utf-8")
shadows = changed(shadows, "(grouped && slot == 0) ? group_start : reinterpret_cast<uintptr_t>(constant_buffers[slot])",
                  "(grouped && slot == 0 && test_fault != 1) ? ((test_fault == 2) ? 0 : group_start) : reinterpret_cast<uintptr_t>(constant_buffers[slot])", "the group's key")
folder = out / "faults/src/games/talesofarise_dlss"
folder.mkdir(parents=True, exist_ok=True)
(folder / "rt_shadows.hpp").write_text(shadows, encoding="utf-8")
tales = (games / "talesofarise/ray_tracing.hpp").read_text(encoding="utf-8")
tales = changed(tales, "if (!rt_shadows::GroupStart(native, *layout, &start)) return false;",
                "if (!rt_shadows::GroupStart(native, *layout, &start)) return test_fault == 4;\n"
                "    if (test_fault == 3) { ComPtr<ID3D11Buffer> b0; native->VSGetConstantBuffers(0, 1, b0.GetAddressOf()); start = static_cast<uint32_t>(reinterpret_cast<uintptr_t>(b0.Get()) >> 4); }",
                "the scene draw's key")
folder = out / "faults/src/games/talesofarise"
folder.mkdir(parents=True, exist_ok=True)
(folder / "ray_tracing.hpp").write_text(tales, encoding="utf-8")
print(len(FAULTS) + 2, "shaders, rt_core.hpp's, rt_shadows.hpp's and ray_tracing.hpp's faults")
