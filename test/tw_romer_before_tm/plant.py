# Rome Remastered's src with every planted fault in it, picked at run time by RENODX_TW_TEST_PLANTED (run.ps1 -Mutants). No graphics card.
#   python -I -B plant.py <repo root> <new folder>
# Writes <new folder>\src and planted.txt: <number>:<parts to run>:<the bar that must say FAIL>. A text that is not there exactly once stops it.
# 1 decode missing, 2 encode missing, 3 the bright pass' step not scaled, 4 bloom into the game's scene, 6 the adapted exposure by the render's pixels, 7 tiles in a row
# of the render, 8 SMAA's blend left out at 100 % (its two guards gone: the frame ends at the tone mapper there, and below 100 % only),
# 9 the depth linear, 10 the place at the tone mapper with bloom, 11 the size of the bound target, 12 alias missing,
# 13 the frame's end never told, 14 the inputs not put back, 15 exposure gone for one frame, 16 the unknown overlay into the game's target, 17 WIRING: frame generation's
# picture at the place, 18 the place changes without a reset, 19 a display of over three bloom widths taken for a small one. 0: this tree with no fault picked must pass.
import pathlib, shutil, sys
root, here = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
src, out = root / "src", here / "src"
if here.exists(): shutil.rmtree(here)
shutil.copytree(src, out, ignore=shutil.ignore_patterns("*.png", "*.md"))
def edit(path, pairs):
    p = out / path
    b = p.read_bytes().decode("utf-8").replace("\r\n", "\n")
    for a, c in pairs:
        assert b.count(a) == 1, (b.count(a), a)
        b = b.replace(a, c)
    p.write_bytes(b.encode("utf-8"))
edit("games/twattila/display_twins.hpp", [
("namespace twattila::display_twins {\n", """namespace twattila::display_twins {

inline bool Planted(int fault) {
  static const int PICKED = [] {
    const char* value = std::getenv("RENODX_TW_TEST_PLANTED");
    return value != nullptr ? std::atoi(value) : 0;
  }();
  return PICKED == fault;
}
"""),
("#include <cstring>\n", "#include <cstdlib>\n#include <cstring>\n"),
# 3
("      while (!constants.empty() && saved.buffer_count", "      if (Planted(3)) constants.clear();\n      while (!constants.empty() && saved.buffer_count"),
# 9
("render_, twin.picture.get(), view_desc.Format);\n", "render_, twin.picture.get(), view_desc.Format, Planted(9));\n"),
# 12
("    if (target == nullptr || source == nullptr) return;\n    ID3D11Resource* const game_source", "    if (target == nullptr || source == nullptr || Planted(12)) return;\n    ID3D11Resource* const game_source"),
# 14
("    for (const auto& input : saved_.inputs) SetInput(", "    if (Planted(14)) saved_.inputs.clear();\n    for (const auto& input : saved_.inputs) SetInput("),
# 4, 16
("    if (!reads_twin && !writes_twin) return false;\n", """    if (!reads_twin && !writes_twin) return false;
    if (Planted(4) && command.shader == 0x0E3C89F9) return false;
    if (Planted(16) && command.pass == nullptr && !reads_twin) return false;
"""),
])
P = "twattila::display_twins::Planted"
edit("games/twromeremastered/dlaa.hpp", [
# 1, 2
("  const auto update_settings = [&](UINT pass_width, UINT pass_height) {\n", "  bool finishing = false;\n  const auto update_settings = [&](UINT pass_width, UINT pass_height) {\n"),
("        (before ? internal::SCENE_GAMMA : frame_gamma));\n", f"        ({P}(finishing ? 2 : 1) ? 1.f : (before ? internal::SCENE_GAMMA : frame_gamma)));\n    finishing = true;\n"),
# 6, 7
("  if (!counts && !((sums || adapts) && display::tiles_frame == frame)) return false;\n", f"  if (!counts && !((sums || adapts) && display::tiles_frame == frame)) return false;\n  if ({P}(6) && adapts) return false;\n"),
("  const std::array<uint32_t, 4> size = {width, height, across * down, across};\n", f"  const std::array<uint32_t, 4> size = {{width, height, across * down, ({P}(7) ? (state.display[0] + 15) / 16 : across)}};\n"),
# 8
("  if (scaled ? is(UPSCALER_PIXEL_SHADERS) : is(TONE_MAPPER_SHADERS)) {\n", f"  if (scaled ? is(UPSCALER_PIXEL_SHADERS) : (is(TONE_MAPPER_SHADERS) && !{P}(8))) {{\n"),
("  if (!display::twins.IsOpen() || display::twins.Learning() || !display::twins.Scaled()) return false;\n  ComPtr<ID3D11ShaderResourceView> input;\n", f"  if (!display::twins.IsOpen() || display::twins.Learning() || (!display::twins.Scaled() && !{P}(8))) return false;\n  ComPtr<ID3D11ShaderResourceView> input;\n"),
# 10
("  const std::lock_guard lock(display::mutex);\n  return BeginScene(cmd_list, context, scene.Get());\n", f"  if ({P}(10) && reader != SCENE_READERS.end()) return false;\n  const std::lock_guard lock(display::mutex);\n  return BeginScene(cmd_list, context, scene.Get());\n"),
# 11
("  scene->GetDesc(&desc);\n  std::array<UINT, 2> output = {};\n", f"  scene->GetDesc(&desc);\n  if ({P}(11)) desc.Width /= 2, desc.Height /= 2;\n  std::array<UINT, 2> output = {{}};\n"),
# 13
("  if (display::watching.load()) {\n    const std::lock_guard lock(display::mutex);\n    display::twins.End();\n", f"  if (display::watching.load() && !({P}(13) && !display::twins.Learning())) {{\n    const std::lock_guard lock(display::mutex);\n    display::twins.End();\n"),
("inline void Close() {\n  twins.End();\n", f"inline void Close() {{\n  if ({P}(13) && !twins.Learning()) return;\n  twins.End();\n"),
# 19
("display::twins.Display().width > 3 * display::bloom_width) {", f"display::twins.Display().width > 3 * display::bloom_width && !{P}(19)) {{"),
# 15
(".exposure_texture = scene_exposure});\n", f".exposure_texture = scene_exposure && !({P}(15) && camera.frame % 7 == 0)}});\n"),
# 17
("      internal::display::generation = inputs;\n      internal::display::generation_frame = camera.frame;\n", f"      if ({P}(17)) {{\n        twattila::frame_generation::KeepFrame(native, objects.result.Get(), inputs);\n      }} else {{\n        internal::display::generation = inputs;\n        internal::display::generation_frame = camera.frame;\n      }}\n"),
# 18
("  const bool restart = !continued || bridge.color_square_root != square_root || objects.place != place;\n", f"  const bool restart = !continued || bridge.color_square_root != square_root || (objects.place != place && !{P}(18));\n"),
])
(here / "planted.txt").write_text("\n".join("0: 1:R6:R6 2:0:R1 3:1:R1 4:7:R7 6:R3:R3 7:R3:R3 8:6:R7 9:R3:R3 10:1:R4 11:1:R4 12:0:R1 13:1:R5 14:0:R5 15:R6:R6 16:5:R10 17:0:R11 18:R6:R6 19:2:R1".split()) + "\n", encoding="ascii")
