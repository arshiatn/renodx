# Warhammer III's src with every planted fault in it, picked at run time by RENODX_TW_TEST_PLANTED (run.ps1 -Mutants). No graphics card.
#   python -I -B plant.py <repo root> <new folder>
# Writes <new folder>\src and planted.txt: <number>:<parts to run>:<the bar that must say FAIL>. A text that is not there exactly once stops it.
# 1 camera's viewport left at R, 2 markers' viewport left, 3 overscan left in t00, 4 bloom at R, 5 t1 left in the corner (another build of t00), 6 depth twin linear, 7 twin's view can write,
# 8 D-size depth into the game's depth, 9 WIRING: the flag's end missing in the shader table, 10 ours taken for a third party's, 11 history copy left to the game,
# 12 root left on, 13 guide's colour from the last frame, 14 motion scaled by the display, 15 sharpening's share 0, 16 exposure never copied, 17 FXAA's flags left in the corner,
# 18 the bloom levels keep the last whole picture, 19 another place goes on with the history,
# 20 the TAA's output keeps the last upscaled picture beside the part, 21 WIRING: the whole output into the history,
# 22 the distortion read without the share, 23 WIRING: its strength still the overscan's (cells 6 and 7; builds of t00 like 5). 0: this tree with no fault picked must pass.
import pathlib, shutil, subprocess, sys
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
P = "twwarhammer3::taa_dlss::internal::Planted"
edit("games/twwarhammer3/taa_dlss.hpp", [
("#include <cstring>\n", "#include <cstdlib>\n#include <cstring>\n#include <d3dcompiler.h>\n"),
("static std::atomic_bool whole_picture = false;\n", """static std::atomic_bool whole_picture = false;

inline bool Planted(int fault) {
  static const int PICKED = [] {
    const char* value = std::getenv("RENODX_TW_TEST_PLANTED");
    return value != nullptr ? std::atoi(value) : 0;
  }();
  return PICKED == fault;
}
"""),
("  std::copy_n(c + SCREEN_SIZE, 4, c + VIEWPORT);\n", "  if (!Planted(1)) std::copy_n(c + SCREEN_SIZE, 4, c + VIEWPORT);\n"),
("  viewport.Width = static_cast<float>(state.evaluated_output[0]);\n", "  if (!Planted(2)) viewport.Width = static_cast<float>(state.evaluated_output[0]);\n"),
("  viewport.Height = static_cast<float>(state.evaluated_output[1]);\n", "  if (!Planted(2)) viewport.Height = static_cast<float>(state.evaluated_output[1]);\n"),
("static_cast<UINT>(targets.size()), targets.data(), whole.depth_view.Get());\n", "static_cast<UINT>(targets.size()), targets.data(), (Planted(7) ? whole.depth_target.Get() : whole.depth_view.Get()));\n"),
("      context1->PSSetShader(state.objects.depth_pixel_shader.Get(), nullptr, 0);\n", """      if (Planted(6)) {
        static ComPtr<ID3D11PixelShader> linear;
        if (!linear) {
          constexpr std::string_view CODE = "Texture2D<float> t : register(t0); cbuffer b : register(b0) { float2 share; } float main(float4 p : SV_Position0) : SV_Depth { const float2 at = p.xy * share - .5f; const int2 a = max(int2(floor(at)), 0); const float2 f = saturate(at - a); return lerp(lerp(t[a], t[a + int2(1, 0)], f.x), lerp(t[a + int2(0, 1)], t[a + int2(1, 1)], f.x), f.y); }";
          ComPtr<ID3DBlob> code;
          D3DCompile(CODE.data(), CODE.size(), nullptr, nullptr, nullptr, "main", "ps_5_0", 0, 0, code.GetAddressOf(), nullptr);
          state.objects.device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, linear.GetAddressOf());
        }
        context1->PSSetShader(linear.Get(), nullptr, 0);
      } else {
        context1->PSSetShader(state.objects.depth_pixel_shader.Get(), nullptr, 0);
      }
"""),
("      context1->Draw(3, 0);\n      context1->ClearState();\n", "      context1->Draw(3, 0);\n      context1->ClearState();\n      if (Planted(8)) context1->CopyResource(whole.game_depth.Get(), whole.depth.Get());\n"),
("  if (!whole_picture.load(std::memory_order_relaxed)) return false;\n  const std::unique_lock lock(state.mutex);\n  const auto& whole = state.objects.whole;\n  return whole.history", "  if (!whole_picture.load(std::memory_order_relaxed) || Planted(11)) return false;\n  const std::unique_lock lock(state.mutex);\n  const auto& whole = state.objects.whole;\n  return whole.history"),
("    const bool square_root = !after && SquareRootInput(", "    const bool square_root = Planted(12) || !after && SquareRootInput("),
("      const std::array<ID3D11ShaderResourceView*, 4> extra_sources = {\n          inputs[4],\n", "      const std::array<ID3D11ShaderResourceView*, 4> extra_sources = {\n          (Planted(13) ? inputs[3] : inputs[4]),\n"),
("    const std::array<float, 4> shader_settings = {square_root ? 1.f : 0.f, 0.f, static_cast<float>(render_width), static_cast<float>(render_height)};\n",
 "    const std::array<float, 4> shader_settings = {square_root ? 1.f : 0.f, 0.f, static_cast<float>(Planted(14) ? output_desc.Width : render_width), static_cast<float>(Planted(14) ? output_desc.Height : render_height)};\n"),
("inline bool UpscaledThisFrame() {\n", "inline bool UpscaledThisFrame() {\n  if (internal::Planted(15)) return false;\n"),
("      if (scene_exposure) context1->CopyResource(", "      if (scene_exposure && !Planted(16)) context1->CopyResource("),
("inline ComPtr<ID3D11ShaderResourceView> WholeFlags(ID3D11ShaderResourceView* flags) {\n", "inline ComPtr<ID3D11ShaderResourceView> WholeFlags(ID3D11ShaderResourceView* flags) {\n  if (internal::Planted(17)) return {};\n"),
("    if (!state.spilled || state.whole_picture_frame", "    if (Planted(20) || !state.spilled || state.whole_picture_frame"),
("output.Get(), 0, &part);", "output.Get(), 0, (Planted(21) ? nullptr : &part));"),
("  if (place_changed) internal::state.evaluated_frame = UINT64_MAX;\n", "  if (place_changed && !internal::Planted(19)) internal::state.evaluated_frame = UINT64_MAX;\n"),
])
edit("games/twwarhammer3/addon.cpp", [
("    shader_injection.whole_picture_share_x = whole_share[0] < 1.f ? whole_share[0] : 0.f;\n", f"    shader_injection.whole_picture_share_x = (whole_share[0] < 1.f && !{P}(3)) ? whole_share[0] : 0.f;\n"),
("  const bool own = own_share[0] < 1.f || own_share[1] < 1.f;\n", f"  const bool own = (own_share[0] < 1.f || own_share[1] < 1.f) && !{P}(4);\n  if (own && {P}(10)) upscale_seen = true;\n"),
("    clearing = std::exchange(levels_whole, false);\n", f"    clearing = std::exchange(levels_whole, false) && !{P}(18);\n"),
("            twwarhammer3::taa_dlss::OnTonemapEnd(cmd_list);        \\\n", f"            if (!{P}(9)) twwarhammer3::taa_dlss::OnTonemapEnd(cmd_list);        \\\n"),
])
# 5
edit("games/twwarhammer3/shaders/t00_0xE2EE82F8.ps_5_0.hlsl", [
("  if (use_secondary) {\n    r2.z = gbuffer_channel_4_texture.Load(r2.xyz).x;\n", "  if (use_secondary) {\n    r2.xy = (int2)((r2.xy + 0.5f) / (whole_picture ? whole_share : 1.f));\n    r2.z = gbuffer_channel_4_texture.Load(r2.xyz).x;\n"),
])
FXC = next(path for path in (root / "bin/fxc.exe", pathlib.Path("D:/Dev/renodx/bin/fxc.exe")) if path.exists())
cso = here / "shaders_5"; cso.mkdir()
folder = out / "games/twwarhammer3/shaders"
r = subprocess.run([str(FXC), "t00_0xE2EE82F8.ps_5_0.hlsl", "-T", "ps_5_0", "/D", "__SHADER_TARGET_MAJOR=5", "/D", "__SHADER_TARGET_MINOR=0", "/D", "NDEBUG", "/Gec", "/nologo", "/O3", "/Qstrip_reflect", "-E", "main", "-Fo", str(cso / "0xE2EE82F8.cso")], cwd=folder, capture_output=True, text=True, timeout=200)
if r.returncode: sys.exit("fault 5 does not compile: " + r.stderr[-300:])
shader = folder / "t00_0xE2EE82F8.ps_5_0.hlsl"
kept = shader.read_bytes()
clean = (src / "games/twwarhammer3/shaders" / shader.name).read_bytes().decode("utf-8").replace("\r\n", "\n")
for fault, old, new in ((22, "whole_picture ? min(r0.xy * whole_share, whole_share - 0.5f * g_screen_size.zw) : r0.xy;", "r0.xy;"),
                        (23, "float distortion_scale = SI.uvdistort * view_overscan;", "float distortion_scale = SI.uvdistort * overscan;")):
    assert clean.count(old) == 1, (fault, clean.count(old))
    shader.write_bytes(clean.replace(old, new).encode("utf-8"))
    cso = here / f"shaders_{fault}"; cso.mkdir()
    r = subprocess.run([str(FXC), shader.name, "-T", "ps_5_0", "/D", "__SHADER_TARGET_MAJOR=5", "/D", "__SHADER_TARGET_MINOR=0", "/D", "NDEBUG", "/Gec", "/nologo", "/O3", "/Qstrip_reflect", "-E", "main", "-Fo", str(cso / "0xE2EE82F8.cso")], cwd=folder, capture_output=True, text=True, timeout=200)
    if r.returncode: sys.exit(f"fault {fault} does not compile: " + r.stderr[-300:])
shader.write_bytes(kept)
(here / "planted.txt").write_text("\n".join(["0:0 6 7", "0:window stop inputs rows"] + "1:0:H1 2:0:H1 3:0:H1 4:0:H1 5:0:H1 6:0:H1 7:0:H1 8:0:H2 9:window:H4 10:0:H5 11:stop:H5 12:inputs:H6 13:rows:H7 14:rows:H7 15:rows:H7 16:inputs:H6 17:0:H1 18:stop:H5 19:inputs:H6 20:stop:H5 21:stop:H5 22:6:H1 22:7:H1 23:6:H1 23:7:H1".split()) + "\n", encoding="ascii")
