# plant.py <repository> <folder> <fault>: src\utils, src\mods and the headers tests.cpp needs of src\games, copied to
# <folder> with one planted fault. The text it replaces must stand there exactly once. No fault: the names, one a line,
# each with the part of the test that must fail and the architectures that see it. "card": a fault for a test on the
# graphics card, not run here: resource_upgrade_transfer\run.ps1 or tw_device_proxy_removal\run.ps1 with -Include <folder>.
import shutil
import sys
from pathlib import Path

GAMES = [
    "twrome2/engine_tweaks.hpp",
    "twpharaohdynasties/dead_units.hpp",
    "twwarhammer2/dead_units.hpp",
    "twwarhammer3/dead_units.hpp",
]
WINDOWING = "utils/windowing.hpp"
SWAPCHAIN = "mods/swapchain_v2.hpp"
POLICY = """static_cast<void*>(stub),
                                          renodx::utils::detour::ThreadPolicy::CALLER_GUARANTEES_QUIESCENCE)};"""
FAULTS = {
    "ansi_calls": ("W1 a Unicode window's letters", "x64 x86", WINDOWING, "is_unicode = IsWindowUnicode(hwnd) != FALSE;", "is_unicode = false;"),
    "late_record": (
        "W2", "x64 x86", WINDOWING, "          .original_proc = current_proc,\n", "          .original_proc = nullptr,\n",
        "  if (original != current_proc) {\n", "  {\n"),
    "cuts_out": ("W3 hook out: the one above stays", "x64 x86", WINDOWING, "if (GetWindowProc(hwnd) != SwapchainWndProc) {", "if (false) {"),
    "keeps_record": ("W4", "x64 x86", WINDOWING, "if (msg == WM_NCDESTROY) {", "if (false) {"),
    "drops_device": (
        "S1 the main window's chain", "x64 x86", SWAPCHAIN,
        "    const std::unique_lock lock(data->mutex);\n    data->upgraded_swapchains.erase(swapchain);\n    return;\n",
        "    data->upgraded_swapchains.erase(swapchain);\n    renodx::utils::data::Delete(device, data);\n    return;\n"),
    "draws_excluded": ("S2", "x64 x86", SWAPCHAIN, "  if (!has_clone_target) return;\n", ""),
    "keeps_window": (
        "S3 a chain that ended", "x64 x86", SWAPCHAIN,
        "  if (!resize && hwnd != nullptr && utils::swapchain::IsDXGI(swapchain)) {\n",
        "  if (!resize && hwnd != nullptr && renodx::utils::data::Get<DeviceData>(device) != nullptr) {\n"),
    "typed_past_range": ("V1", "x64 x86", "utils/settings.hpp", "slider_flags | ImGuiSliderFlags_AlwaysClamp", "slider_flags"),
    "drops_bound": (
        "S1 the pass bound its own", "card", "utils/state.hpp",
        "          snapshot.bound_objects.emplace_back().Attach(object);\n", "          object->Release();\n"),
    "refuses_gpu_source": (
        "W19", "card", "utils/resource_upgrade.hpp",
        "  const auto original_format = FindOriginalFormat(dest, read_desc.texture.format);\n",
        "  if (!IsCpuReadableTexture(device, source, read_desc)) return nullptr;\n"
        "  const auto original_format = FindOriginalFormat(dest, read_desc.texture.format);\n"),
    "reads_the_original": ("W19 out of a source's 8-bit clone", "card", "utils/resource_upgrade.hpp", ".read_source = read_source,", ".read_source = source,"),
    "keeps_surfaces": (
        "references == 1u", "card", "utils/device_proxy.hpp",
        "      src_surface->Release();\n", "", "      dst_surface->Release();\n", ""),
    "stops_threads_pharaoh": ("D1", "x64", "games/twpharaohdynasties/dead_units.hpp", POLICY, "static_cast<void*>(stub))};"),
    "stops_threads_warhammer": ("D1", "x64", "games/twwarhammer2/dead_units.hpp", POLICY, "static_cast<void*>(stub))};"),
    "stops_threads_warhammer_3": ("D1", "x64", "games/twwarhammer3/dead_units.hpp", POLICY, "static_cast<void*>(stub))};"),
}

if len(sys.argv) == 1:
    for name, (part, architectures, *_) in FAULTS.items():
        print(f"{name}|{architectures}|{part}")
    sys.exit(0)

source = Path(sys.argv[1]) / "src"
target = Path(sys.argv[2]) / "src"
_, _, path, *texts = FAULTS[sys.argv[3]]
if target.exists():
    shutil.rmtree(target)
shutil.copytree(source / "utils", target / "utils")
shutil.copytree(source / "mods", target / "mods")
for name in GAMES:
    (target / "games" / name).parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source / "games" / name, target / "games" / name)
text = (target / path).read_text(encoding="utf-8")  # any line ends read as \n
for old, new in zip(texts[::2], texts[1::2]):
    if text.count(old) != 1:
        sys.exit(f"plant {sys.argv[3]}: {old!r} stands {text.count(old)} times in {path}")
    text = text.replace(old, new)
(target / path).write_text(text, encoding="utf-8")
