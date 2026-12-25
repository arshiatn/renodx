# The card test's planted faults (tests.cpp): the path kernel with the old running average, the reflections' filter with the old mean, and
# rt_shadows.hpp and frame_trace.hpp with the faults behind `test_fault` and the test's own hooks (its buffers watched, one refused).
# shaders.py <repository> <out folder> <dxc.exe>
import pathlib, shutil, subprocess, sys

repo, out, dxc = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2]), sys.argv[3]
tales = repo / "src/games/talesofarise"


def changed(text, old, new, name):
    if text.count(old) != 1:
        sys.exit(f"{name}: its text is there {text.count(old)} times")
    return text.replace(old, new)


# name, kernel, changed file, texts and the texts in their place
FAULTS = [
    # The frames without a hit averaged in as black: the light times the share, and the reader takes the share once more.
    ("HISTORY_FAULT", "0x7A1E0D1B.cs_6_5.hlsl", "rt_path.hlsli",
     [("float4(lerp(previous.rgb, current.rgb, light_share), share)", "lerp(previous, current, 1.f / frames)")]),
    # The same across the neighbours.
    ("FILTER_FAULT", "0x7A1E0D1E.cs_6_5.hlsl", "0x7A1E0D1E.cs_6_5.hlsl",
     [("float4(neighbour.rgb * neighbour.a, neighbour.a) * weight", "neighbour * weight"), ("(sum.a > 0.f) ? sum.rgb / sum.a : 0.f", "sum.rgb / weights")]),
]
for name, kernel, file, texts in FAULTS:
    folder = out / "shaders" / name
    folder.mkdir(parents=True, exist_ok=True)
    for source in (kernel, "rt_path.hlsli", "rt_cache.hlsli", "rt_scene.hlsli", "rt_surface.hlsli"):
        shutil.copyfile(tales / source, folder / source)
    text = (folder / file).read_text(encoding="utf-8")
    for old, new in texts:
        text = changed(text, old, new, name)
    (folder / file).write_text(text, encoding="utf-8")
    subprocess.run([dxc, "-nologo", "-T", "cs_6_5", "-E", "main", "-O3", "-Fh", str(out / f"{name.lower()}.h"), "-Vn", name, str(folder / kernel)],
                   check=True, stdin=subprocess.DEVNULL)

shadows = (tales.parent / "talesofarise_dlss/rt_shadows.hpp").read_text(encoding="utf-8")
for name, old, new in (
    ("1 the running average", ": std::span<const uint8_t>(__0x7A1E0D1B), &gpu.path_pipeline)\n      || FAILED(",
     ": ((test_fault == 1) ? std::span<const uint8_t>(HISTORY_FAULT) : std::span<const uint8_t>(__0x7A1E0D1B)), &gpu.path_pipeline)\n      || FAILED("),
    ("2 the filter", "!pipeline(__0x7A1E0D1E, &gpu.specular_pipeline)",
     "!pipeline((test_fault == 2) ? std::span<const uint8_t>(FILTER_FAULT) : std::span<const uint8_t>(__0x7A1E0D1E), &gpu.specular_pipeline)"),
    ("3 no BLAS: freed at once", "        if (micromap != micromaps.end()) {\n          // Its micromap array", "        if (micromap != micromaps.end() && test_fault != 3) {\n          // Its micromap array"),
    ("4 no array: freed at once", "          if (!result) continue;", "          if (!result && test_fault == 4) micromaps.erase(bake.key);\n          if (!result) continue;"),
    ("5 and 6 the masks' slices", "    if (gpu.slice_used[slice] + internal::RELEASE_FRAMES >= state.frame) return false;",
     "    if (test_fault == 5 || gpu.slice_used[slice] + ((test_fault == 6) ? internal::RECENT_FRAMES : internal::RELEASE_FRAMES) >= state.frame) return false;"),
    ("a buffer refused", "  const D3D12_HEAP_PROPERTIES heap = {.Type = heap_type};\n  const D3D12_RESOURCE_DESC desc = {\n      .Dimension = D3D12_RESOURCE_DIMENSION_BUFFER,",
     "  if (test_buffers::Refuse(flags, initial_state)) return nullptr;\n  const D3D12_HEAP_PROPERTIES heap = {.Type = heap_type};\n  const D3D12_RESOURCE_DESC desc = {\n      .Dimension = D3D12_RESOURCE_DIMENSION_BUFFER,"),
    ("a buffer watched", "    return nullptr;\n  }\n  return buffer;\n}\n", "    return nullptr;\n  }\n  test_buffers::Watch(buffer.Get(), bytes, flags);\n  return buffer;\n}\n"),
    # Work that names a buffer already gone is never given to the card.
    ("the submission", "  gpu.queue->ExecuteCommandLists(1, lists);\n  if (const HRESULT signalled = gpu.queue->Signal(gpu.fence12.Get(), ++gpu.fence_value); FAILED(signalled)) {\n    return internal::QueueStopped(signalled);",
     "  if (test_buffers::Submit()) gpu.queue->ExecuteCommandLists(1, lists);\n  if (const HRESULT signalled = gpu.queue->Signal(gpu.fence12.Get(), ++gpu.fence_value); FAILED(signalled)) {\n    return internal::QueueStopped(signalled);"),
):
    shadows = changed(shadows, old, new, name)
trace = (tales.parent / "talesofarise_dlss/frame_trace.hpp").read_text(encoding="utf-8")
for name, old, new in (
    ("7 the folder", "    std::filesystem::create_directories(folder, error);", "    if (test_fault == 7) { std::filesystem::create_directories(folder); } else { std::filesystem::create_directories(folder, error); }"),
    ("the shader's code", "  if (const auto* info = renodx::utils::state::GetBoundPipelineInfo(cmd_list, stage); info != nullptr) {",
     "  desc = test_shader;\n  if (const auto* info = (test_shader != nullptr) ? nullptr : renodx::utils::state::GetBoundPipelineInfo(cmd_list, stage); info != nullptr) {"),
):
    trace = changed(trace, old, new, name)
folder = out / "faults/src/games/talesofarise_dlss"
folder.mkdir(parents=True, exist_ok=True)
(folder / "rt_shadows.hpp").write_text(shadows, encoding="utf-8")
(folder / "frame_trace.hpp").write_text(trace, encoding="utf-8")
print(len(FAULTS), "shaders, rt_shadows.hpp's and frame_trace.hpp's faults")
