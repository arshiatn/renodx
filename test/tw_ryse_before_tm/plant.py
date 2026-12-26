# Ryse's src with every planted fault in it, picked at run time by RENODX_TW_TEST_PLANTED (run.ps1 -Mutants). No graphics card.
#   python -I -B plant.py <repo root> <new folder>
# Writes <new folder>\src and planted.txt: <number>:<parts to run>:<the bar that must say FAIL>. A text that is not there exactly once stops it.
# 1 and 8 a pass' constants left (pixel, vertex), 2 scissor, 3 viewport left, 4 the guide linear, 5 the alias missing, 6 the game's depth beside the twins, 7 the sprites'
# count of the render size, 9 layers not cleared, 11 and 23 an input left at the game's, 12 the last camera is this one, 13 no hair, 14 the place too late, 15 the inputs not put back, 16 the
# frame before's result, 17 WIRING: a root told, 18 exposure from another slot, 19 the place changes without a reset, 20 a covering pass holds nothing, 21 the unknown overlay, 24 the flares,
# 25 the follow goes on behind the post pass. 0: this tree with no fault picked must pass.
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
# 1 and 8
("      while (!constants.empty() && saved.buffer_count", """      if (Planted(1)) std::erase_if(constants, [](const Constant& constant) { return !constant.vertex; });
      if (Planted(8)) std::erase_if(constants, [](const Constant& constant) { return constant.vertex; });
      while (!constants.empty() && saved.buffer_count"""),
# 2, 3
("    context->RSSetViewports(saved->viewport_count, viewports.data());\n    auto scissors", "    if (!Planted(3)) context->RSSetViewports(saved->viewport_count, viewports.data());\n    auto scissors"),
("    context->RSSetScissorRects(saved->scissor_count, scissors.data());\n  }\n", "    if (!Planted(2)) context->RSSetScissorRects(saved->scissor_count, scissors.data());\n  }\n"),
# 4
("render_, twin.picture.get(), view_desc.Format);\n", "render_, twin.picture.get(), view_desc.Format, Planted(4));\n"),
# 5
("    if (target == nullptr || source == nullptr) return;\n    ID3D11Resource* const game_source", "    if (target == nullptr || source == nullptr || Planted(5)) return;\n    ID3D11Resource* const game_source"),
# 6
("(Scaled() ? depth_twin.Get() : saved.depth.Get()));", "(Scaled() && !Planted(6) ? depth_twin.Get() : saved.depth.Get()));"),
# 7
("          *command.vertex_count = 6 * target_size.width * target_size.height;\n", "          if (!Planted(7)) *command.vertex_count = 6 * target_size.width * target_size.height;\n"),
# 9: neither cleared nor started from the game's cleared one; 22 a clear that misses the twin alone
("    if (!open_ || failed_ || view == nullptr) return;\n    ComPtr<ID3D11Resource> resource;\n", "    if (!open_ || failed_ || view == nullptr || Planted(9)) return;\n    ComPtr<ID3D11Resource> resource;\n"),
("          } else {\n            Draw(context, GameInput(output.texture.Get(), output.format)", "          } else if (!Planted(9)) {\n            Draw(context, GameInput(output.texture.Get(), output.format)"),
("        } else {\n          Draw(context, GameInput(target_texture.Get(), DXGI_FORMAT_UNKNOWN)", "        } else if (!Planted(9)) {\n          Draw(context, GameInput(target_texture.Get(), DXGI_FORMAT_UNKNOWN)"),
# 11, 23
("        if (!shader.inputs.test(slot)) continue;\n", "        if (!shader.inputs.test(slot) || (Planted(11) && slot == 9) || (Planted(23) && slot == 1 && command.shader == 0x584AA935)) continue;\n"),
# 15
("    for (const auto& input : saved_.inputs) SetInput(", "    if (Planted(15)) saved_.inputs.clear();\n    for (const auto& input : saved_.inputs) SetInput("),
# 20, 21
("    if (!reads_twin && !writes_twin) return false;\n", """    if (!reads_twin && !writes_twin) return false;
    if (Planted(21) && command.pass == nullptr && !reads_twin) return false;
    if (Planted(20) && command.pass != nullptr && !reads_twin && !command.pass->covers) {
      for (const Output& output : outputs) {
        if (const auto entry = entries_.find(output.key); output.key != nullptr && entry != entries_.end()) entry->second.holds.reset();
      }
      return false;
    }
"""),
])
edit("games/rysesonofrome/graphics.hpp", [
# 12
("MakeViewRays(*current_camera, runtime.scene.last_camera);", "MakeViewRays(*current_camera, twattila::display_twins::Planted(12) ? current_camera : runtime.scene.last_camera);"),
# 25
("void Close() {\n  twins.End();\n", "void Close() {\n  if (twattila::display_twins::Planted(25)) return;\n  twins.End();\n"),
# 13
("      .has_hair = (has_hair ? 1u : 0u),\n", "      .has_hair = (has_hair && !(PLACE != Place::TAA && twattila::display_twins::Planted(13)) ? 1u : 0u),\n"),
# 14
("    if (prepared == nullptr || command->compute || command->shader == SCENE_COPY_SHADER) return false;\n", """    if (prepared == nullptr || command->compute || command->shader == SCENE_COPY_SHADER) return false;
    if (twattila::display_twins::Planted(14) && command->shader != BLOOM_HALF_SHADER) return false;
"""),
# 16
("      if (display::result_frame.load() != frame) return {};\n      if (command.matched_shader_hash != SMAA_BLEND_SHADER)", "      if (display::result_frame.load() != frame && !(twattila::display_twins::Planted(16) && display::result_frame.load() + 1 == frame)) return {};\n      if (command.matched_shader_hash != SMAA_BLEND_SHADER)"),
# 17
("  bridge.color_square_root = square_root;\n", "  bridge.color_square_root = square_root || twattila::display_twins::Planted(17);\n"),
# 18
("    context->PSGetShaderResources(1, 1, luminance.GetAddressOf());\n    talesofarise", "    context->PSGetShaderResources(twattila::display_twins::Planted(18) ? 7 : 1, 1, luminance.GetAddressOf());\n    talesofarise"),
# 19
("  const bool new_encoding = new_root || new_place;\n", "  const bool new_encoding = new_root || (new_place && !twattila::display_twins::Planted(19));\n"),
# 24
("      full_flares = display::twins.Follow(game_flares.Get());\n", "      if (!twattila::display_twins::Planted(24)) full_flares = display::twins.Follow(game_flares.Get());\n"),
])
(here / "planted.txt").write_text("\n".join("0: 1:2:S2 2:0:S2 3:0:S2 4:0:S2 5:0:S2 6:0:S2 7:0:S2 8:0:S2 9:9:S2 11:0:S2 12:S1:S1 13:S1:S1 14:0:S6 15:0:S5 16:0:S5 17:0:S6 18:0:S7 19:S8:S8 20:5:S2 21:7:S9c 23:0:S2 24:0:S2 25:0:S4".split()) + "\n", encoding="ascii")
