// The twattila add-on's motion where last frame's clip w <= 0, on every path: R-1965 the in-draw path, R-1969 the camera
// and redraw paths. The graphics card and the CPU.
// Official form: where last frame's clip w <= 0 the motion is 0 (DLSS SR guide 310.6.0 3.6.1.1's resolve shader, the
// camera's motion from the depth: `if (PrevClipPos.w > 0)`; Donut motion_vectors_ps.hlsl, the same from the depth;
// RTXDI FullSample, RTXPT 1.9.0 and Donut GetMotionVector, per surface: `return 0`).
//
// R-1965, the in-draw path (src/games/twattila/dxbc.hpp AddMotionTargets): this tree's patcher against R-1965's parent's
// (run.ps1 copies fac8913cf's dxbc.hpp into namespace twattila::dxbc_base: the CONTROL, its unguarded `div` by last
// frame's w). Bars, set before any data:
// Byte gate (CPU, every .cso under the folders given, every MOTION register 1-15):
//   G1 the base and this tree patch the same (shader, register) pairs (one empty = both empty).
//   G2 each patched pair: every chunk but the program byte-equal; the program = the base's with its one `add o6.xy,
//      r.zwzz, -r.xyxx` (tokens written out below from the token format, not from dxbc.hpp) replaced by `add r.xy, ...;
//      lt r.z, l(0), v(MOTION1).w; and o6.xy, r.xyxx, r.zzzz` and its length 14 tokens more; the container's size 56
//      bytes more and its checksum dxbc::Checksum's.
//   G3 per shader, its lowest patched register: D3DDisassemble shows the three lines, and CreatePixelShader takes it.
//   G4 (WH3) AddPreviousPosition gives the base's bytes on every .cso. AddVelocityTarget's are new since R-3042 (last frame's w <= 0 gives motion 0,
//      Donut motion_vectors.hlsli:31; the base has no such test): the base's with its one `div r.zw, r2.xxxy, r.zzzz; add r.zw, ...; add o3.xy, ...`
//      replaced by `lt r2.z, l(0), r.z; div; add; add r.xy, ...; and o3.xy, r.xyxx, r2.zzzz`, 14 tokens more, as G2 compares. It also patches what the
//      base refused for its computed flag byte alone (`utof r#, r#; mul o2.w, r#, l(1/255)`, R-3041): each has that pair once, and CreatePixelShader takes it.
// Values (a 3840 x 2160 draw per row, the motion target R32G32_FLOAT to read the shader's own floats, a game-like pixel
// shader compiled as ps_4_0, ps_4_1 and ps_5_0, MOTION0 / MOTION1 at v2 / v3 as the in-draw vertex shaders write them):
//   A last frame's w 1.5 (seen, moved): this tree's motion bit-equal to the base's on every pixel and within
//     max(0.02 px, 1e-3 x |expected|) of the CPU's (double) on every pixel.
//   B last frame's w -1 (behind its camera, strictly below 0): this tree's motion exactly 0 (both components' bits 0)
//     on every pixel. CONTROL: the base's finite on every pixel, non-zero on >= 99 % and within the same bar of the
//     CPU's mirrored value (last frame's xy / w, minus this frame's) on >= 99 %: it fails this tree's bar.
//   C last frame's w 0 (on its camera plane): this tree's exactly 0 on every pixel. CONTROL: the base's non-finite on
//     >= 99 % of the pixels: it fails this tree's bar.
//   D last frame's w not a number: this tree's exactly 0 on every pixel (the base's: information only).
//   E last frame's w from +0.7 to -0.3 across the screen (a surface crossing last frame's camera plane): pixels with
//     w > 1e-4 (the CPU's, double) bit-equal to the base's, pixels with w < -1e-4 exactly 0; each side >= 20 % of the
//     pixels, the band between < 1 %. CONTROL: on the w < -1e-4 side the base's finite and non-zero on >= 99 %.
//   Every row: every pixel written (no clear value left) and the depth target bit-equal to the base's.
// Smoke (bars set after the value rows' first data, before any smoke data): rows A, B, C, E drawn into the game's targets
// (motion R16G16_FLOAT, depth R32_FLOAT), then this tree's aa_dlaa_prepare.cs_5_0.hlsl (DLSS's motion: the bridge's
// R16G16_FLOAT u2) with both of the add-on's bindings: the DLAA pass's (anti_aliasing.hpp Apply: u0-u3) and the trace's
// (WriteMotion for WriteTraceMotion: u2 alone); the drawn motion and depth at t3 / t4, that depth as the scene's (t1), no
// redraw (t2 unbound), the cameras identity (the camera's motion 0), no reset. Its in-draw branch (motion.hlsli
// ObjectMotionAt's drawn load) takes every pixel.
//   S1 both bindings: A this tree's bridge motion bit-equal to the base's and to the drawn motion's halves on every pixel;
//      B exactly 0 on every pixel, CONTROL the base's non-zero on >= 99 % (the mirrored motion reaches DLSS today); C
//      both exactly 0 on every pixel (the prepare's finite guard zeroes the base's non-finite value: no change at w = 0
//      downstream); E as the value row (seen side bit-equal, behind side 0, CONTROL behind side non-zero on >= 99 %).
//   S2 the DLAA binding's census (u3, bytes 12: the objects' non-finite motion): this tree's 0 in every row.
//
// R-1969, the camera path (aa_dlaa_prepare.cs_5_0.hlsl) and the redraw path (motion.hlsli MotionPixels: motion_wind.ps,
// motion_unit.ps, motion_unit_recorded.ps): this tree's HLSL against R-1969's parent's (run.ps1 copies 86de0f28d's
// files: the CONTROL "base", R-872's max(w, 1e-6), a motion off the screen) and a MUTANT of them (a CONTROL: the division
// unguarded, aa_dlaa_prepare as before R-872; MotionPixels without its finite return too, so its non-finite motion
// reaches the target). The rows' last frame's clip positions are A-E above; the camera path takes them as last frame's
// view-projection (this frame's and its inverse identity, the depth 0.5). Exactly 0: every component's bits 0. Off the
// screen: finite and |x| or |y| >= 1e4 px. Mirrored: finite, non-zero and within max(0.02 px, 1e-3 x |expected|) of the
// CPU's last frame's xy / w minus this frame's. Bars, set before any data (12-17 07:2x):
// Byte gate H (run.ps1): see there (the shaders that change are exactly the four above and aa_dlaa_prepare).
// Camera rows (aa_dlaa_prepare, no object motion bound; the bridge's R16G16_FLOAT; both bindings unless named):
//   C-A (w 1.5): this tree's bit-equal to the base's and within the bar of the CPU's on every pixel.
//   C-B (w -1): exactly 0 on every pixel. CONTROL base: non-zero on >= 99 %, and (DLAA binding) census "beyond FP16"
//     >= 99 % of the pixels. CONTROL mutant: mirrored on >= 99 %.
//   C-C (w 0): exactly 0 on every pixel. CONTROL base: non-zero on >= 99 %, census "beyond FP16" >= 99 %. CONTROL mutant
//     (DLAA binding): census "non-finite at the guard" >= 99 % of the pixels (its output, the guard's 0: information).
//   C-D (w not a number): exactly 0 on every pixel.
//   C-E (w 0.7 .. -0.3): seen side (w > 1e-4) bit-equal to the base's, behind side (w < -1e-4) exactly 0, each side
//     >= 20 %. CONTROLS on the behind side: the base's non-zero on >= 99 %, the mutant's finite and non-zero on >= 99 %.
//   Census (DLAA binding), this tree's: "behind last frame's camera" equal to the base's and "non-finite at the guard" 0
//   in every row, "beyond FP16" 0 in rows A-D.
// Redraw value rows (a pixel shader returning MotionPixels into R32G32_FLOAT: its own floats; ps_5_0 as motion_*.ps):
//   R-A: this tree's bit-equal to the base's and within the bar of the CPU's on every pixel.
//   R-B: exactly 0 on every pixel. CONTROL base: off the screen on >= 99 %. CONTROL mutant: mirrored on >= 99 %.
//   R-C: exactly 0 on every pixel. CONTROL base: off the screen on >= 99 %. CONTROL mutant: non-finite on >= 99 %.
//   R-D: exactly 0 on every pixel.
//   R-E: seen side bit-equal to the base's, behind side exactly 0, each side >= 20 %, the band < 1 %. CONTROLS on the
//     behind side: the base's off the screen on >= 99 %, the mutant's finite and non-zero on >= 99 %.
//   Every row: every pixel written.
// Redraw smoke (motion_wind.ps, motion_unit.ps and motion_unit_recorded.ps, this tree's and the base's, into the redraw's
// R32G32_UINT target (MotionTexel), then this tree's aa_dlaa_prepare with both bindings, the target at t2 (its redraw
// branch: ObjectMotionAt's MotionTexel), the scene's depth the draws' 0.5, the cameras identity, no reset):
//   S3 every texel written (its depth 0.5); A bit-equal to the base's and to the texel's halves on every pixel; B and C
//      exactly 0 on every pixel, CONTROL the base's non-zero on >= 99 %; E seen side bit-equal to the base's, behind side
//      exactly 0, CONTROL the base's behind side non-zero on >= 99 %.
//   S4 the DLAA binding's census, this tree's: "objects' non-finite" and "non-finite at the guard" 0 in every row.
//
// R-1973, our TAA's camera reprojection (aa_taa_resolve.cs_5_0.hlsl): where last frame's w is not > 0 the previous uv is
// 2.0, outside the previous frame, so no history (NVIDIA's TAA: NRD-Sample Shared.hlsli:337-342 GetMotion, Taa.cs.hlsl:
// 131-133 / :155); a point at infinity (this frame's inverse gives w 0) is not divided (homogeneous, as aa_dlaa_prepare).
// This tree's against the TAA base folder (run.ps1: d40a14e07, both divides unguarded: the CONTROL "base") and two MUTANTS
// of this tree's (CONTROLS): M1 last frame's w unguarded again, M2 the inverse's w unguarded. "No-history": this tree's
// with g_taa_reset 1 (weight 0: NRD-Sample's mix rate 1). "On screen": the CPU's previous uv (mirrored where w < 0) inside
// [0, 1]^2. Bars, set before any data (12-17 07:5x; S\coord_1217\r1973_result_1217.md section 2):
// Value rows (the shader's own floats, R32G32B32A32_FLOAT; this frame and the history colour noise, depth 0.5, last frame's
// distance 1.5, weight 0.9, jitter (0.25, -0.25), no object motion; this frame's camera and inverse identity):
//   T-A (w 1.5): bit-equal to the base on every pixel; differs from no-history on >= 90 %.
//   T-B (w -1): bit-equal to no-history on every pixel. CONTROL base, M1: differ from it on >= 99 % of the on-screen pixels.
//   T-C (w 0): bit-equal to no-history on every pixel. CONTROL base, M1: non-finite on >= 99 %.
//   T-D (w not a number): bit-equal to no-history on every pixel.
//   T-E' (w 1.2 .. -0.8): seen side (w > 1e-4) bit-equal to the base, behind side (w < -1e-4) to no-history; each side and the
//     behind on-screen pixels >= 20 %, the band < 1 %. CONTROL base, M1: differ from no-history on >= 99 % of the behind
//     on-screen pixels.
//   T-F (at infinity, last frame's camera turned 5 degrees): finite on every pixel, differs from no-history on >= 90 % of the
//     on-screen pixels. CONTROL base: non-finite on >= 99 %. CONTROL M2: differs from no-history on < 90 % of them.
//   Every row: every pixel written, the distance (u1) bit-equal to the base's.
//   Ramp rows (this frame a grey checkerboard, the history a grey ramp of its texel's u: unclipped, so the fetched u is
//   no-history + (result - no-history) / weight): T-A and T-F within 0.05 px of the CPU's previous u on every on-screen
//   pixel whose 4 x 4 footprint is inside.
// Smoke (anti_aliasing.hpp's TAA: resolve then sharpen, its formats and bindings, TAA Motion Vectors on Objects on with the
// left third drawn (in-draw motion (3, -2) px, depth 0.5); frame 0 reset, frame 1 the case's last camera, frame 2 still):
//   S5 frame 1's resolve: object pixels (A-E') bit-equal to the base without its distance test (R-2322c N1, 12-19: the
//      camera's expected distance is not the object's, so its history keeps its whole share; before: bit-equal to the
//      base), CONTROL base: differs on >= 99 % of them (T-D: on none, its distance is not a number); camera pixels seen
//      bit-equal to the base, last w <= 0 or NaN bit-equal to the frame with g_taa_reset 1; F finite, differs from it on
//      >= 90 % of the on-screen pixels; every pixel written. CONTROL base: B differs on >= 99 % of the camera on-screen
//      pixels; C, D, F non-finite on >= 99 % of the camera pixels.
//   S6 frame 2: this tree's history and results finite everywhere. CONTROL base: C, D, F's frame-2 result non-finite on
//      >= 99 % of the camera pixels.
// The word (motion.hlsli MotionWord), four quarters of the screen: a mover known (the drawn depth 0.5), a standing object (it writes
// depth 0: its own draw says it stands), one not known in its draw (-0.5) and one not known drawn again (-0.5 in the
// texel), the last two with a motion in the targets that is not the camera's. Bars, set before any data (12-20 06:0x):
//   S7 our TAA where a passer stood last frame (its distance 0.4, the surface's 1.5: uncovered): standing and not known
//      bit-equal to the base (the camera's motion, the distance test: less history), known bit-equal to the base without its
//      distance test. CONTROLS: the line before 12-20 (the word only told "none" apart): both not-known quarters differ from
//      the base on >= 99 %; the standing object as it was before 12-20 (known, its motion the camera's): differs on >= 99 % of
//      the pixels whose past lies on the screen (the others take this frame's colour either way).
//   S8 aa_dlaa_prepare, both bindings: known the drawn halves; standing and not known bit-equal to the output without any
//      object motion (the precise camera's). CONTROL: that line: both not-known quarters differ on >= 99 %.
// Nothing that is no number stays in the history (OLD51 S1; its bars written before any data, 12-25): the case T-A's formats with a still
// camera, frame 1 with NaN, +Inf or -Inf in one of 997 pixels (one channel), eight frames, each result the next one's history:
//   S9 every texel of every frame's result finite; from the frame after on, every pixel the unguarded shader's has finite too is bit-equal
//      to it. CONTROL that shader (this tree's without its three tests: a pixel read, the clipped history, the result): after eight frames
//      ten times as many pixels as frame 1's bad ones are not finite.
// Since 12-25 the result is also stored to the nearest half (stored_float.hlsli) and held in the box to the last bit, which the bases do not
// do. So T-A to T-F, S5 to S7 and their mutants judge this tree's shader with these lines as the base has them (Bare), bit for bit, and
//   S10 the shader that ships: in every case and pixel at most one step of a half (2^-10 of the value) from that one.
//
// tests.exe <twattila folder> <base twattila folder> <TAA base twattila folder> <folder with .cso> [...]: the byte gate over
// those folders, then the value rows and smokes; exit 0 only when this tree passes every bar and every CONTROL fails as
// required.
#include <windows.h>
#include <d3d11.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <DirectXPackedVector.h>
#include <dxgi1_3.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <limits>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

#include "src/games/twattila/dxbc.hpp"
#include "dxbc_base.hpp"
#include "../part_names.hpp"
#include "../tw_device.hpp"

using Microsoft::WRL::ComPtr;

constexpr UINT W = 3840, H = 2160;
constexpr uint32_t MOTION_REGISTER = 2;  // the test pixel shader's inputs: SV_Position v0, TEXCOORD0 v1
constexpr float CLEAR = 1234.5f;
constexpr float SCENE_DEPTH = 0.5f;  // the draws' (this frame's clip z / w) and the camera rows' depth
static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;
static int failures = 0;

static void Check(bool passed, const std::string& line) {
  std::printf("  %s %s\n", passed ? "PASS" : "FAIL", line.c_str());
  if (!passed) ++failures;
}

// The base's `add o6.xy, r.zwzz, -r.xyxx` and this tree's `add r.xy, r.zwzz, -r.xyxx; lt r.z, l(0.0), v<p>.w; and
// o6.xy, r.xyxx, r.zzzz`, temporary t, last frame's clip position at input p (D3D10_SB token format: opcode | length
// << 24; operand: 4 components, mask or swizzle, type << 12, one immediate index; one-component immediate 0x4001).
static std::array<uint32_t, 8> OldAdd(uint32_t t) {
  return {0x08000000u, 0x00102032u, 6u, 0x00100AE6u, t, 0x80100046u, 0x00000041u, t};
}
static std::array<uint32_t, 22> NewGuard(uint32_t t, uint32_t p) {
  return {0x08000000u, 0x00100032u, t, 0x00100AE6u, t, 0x80100046u, 0x00000041u, t,
          0x07000031u, 0x00100042u, t, 0x00004001u, 0x00000000u, 0x00101FF6u, p,
          0x07000001u, 0x00102032u, 6u, 0x00100046u, t, 0x00100AA6u, t};
}

// AddVelocityTarget's last lines in the base and in this tree, its three temporaries from t on.
static std::array<uint32_t, 24> OldVelocityEnd(uint32_t t) {
  return {0x0700000Eu, 0x001000C2u, t, 0x00100406u, t + 2, 0x00100AA6u, t,
          0x09000000u, 0x001000C2u, t, 0x00100EA6u, t, 0x80208406u, 0x00000041u, 0u, 65u,
          0x08000000u, 0x00102032u, 3u, 0x80100AE6u, 0x00000041u, t, 0x00100046u, t};
}
static std::array<uint32_t, 38> NewVelocityEnd(uint32_t t) {
  return {0x07000031u, 0x00100042u, t + 2, 0x00004001u, 0x00000000u, 0x00100AA6u, t,
          0x0700000Eu, 0x001000C2u, t, 0x00100406u, t + 2, 0x00100AA6u, t,
          0x09000000u, 0x001000C2u, t, 0x00100EA6u, t, 0x80208406u, 0x00000041u, 0u, 65u,
          0x08000000u, 0x00100032u, t, 0x80100AE6u, 0x00000041u, t, 0x00100046u, t,
          0x07000001u, 0x00102032u, 3u, 0x00100046u, t, 0x00100AA6u, t + 2};
}

static std::vector<uint8_t> ReadFile(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

static uint32_t ReadWord(std::span<const uint8_t> code, size_t at) {
  uint32_t value = 0;
  std::memcpy(&value, code.data() + at, 4);
  return value;
}

// G2 and G4 for one patched pair: the program is the base's with its one block `old_block` (made for the temporary at token `temporary_at` of it)
// replaced by `new_block`, 14 tokens longer; the failure's reason, empty when it holds.
template <typename OldBlock, typename NewBlock>
static std::string ComparePatch(std::span<const uint8_t> base, std::span<const uint8_t> patched, size_t temporary_at, const OldBlock& old_block, const NewBlock& new_block) {
  const twattila::dxbc::Program base_program = twattila::dxbc::Read(base);
  const twattila::dxbc::Program new_program = twattila::dxbc::Read(patched);
  if (base_program.tokens.empty() || new_program.tokens.empty()) return "not readable";
  if (patched.size() != base.size() + 56 || ReadWord(patched, 28) != ReadWord(base, 28) || ReadWord(patched, 20) != ReadWord(base, 20)) {
    return "header";
  }
  const auto checksum = twattila::dxbc::Checksum(patched);
  if (std::memcmp(checksum.data(), patched.data() + 4, 16) != 0) return "checksum";
  if (base_program.offsets.size() != new_program.offsets.size() || base_program.chunk != new_program.chunk) return "chunks";
  for (size_t chunk = 0; chunk < base_program.offsets.size(); ++chunk) {
    if (chunk == base_program.chunk) continue;
    const size_t size = 8 + size_t{ReadWord(base, base_program.offsets[chunk] + 4)};
    if (ReadWord(patched, new_program.offsets[chunk] + 4) + 8 != size
        || std::memcmp(base.data() + base_program.offsets[chunk], patched.data() + new_program.offsets[chunk], size) != 0) {
      return "chunk " + std::to_string(chunk);
    }
  }
  const std::vector<uint32_t>& tokens = base_program.tokens;
  size_t found = 0;
  size_t at = 0;
  const size_t old_length = old_block(0).size();
  for (size_t k = 2; k + old_length <= tokens.size(); ++k) {
    const auto expected = old_block(tokens[k + temporary_at]);
    if (std::equal(expected.begin(), expected.end(), tokens.begin() + static_cast<std::ptrdiff_t>(k))) {
      ++found;
      at = k;
    }
  }
  if (found != 1) return "base lines found " + std::to_string(found) + " times";
  std::vector<uint32_t> expected(tokens.begin(), tokens.begin() + static_cast<std::ptrdiff_t>(at));
  const auto guard = new_block(tokens[at + temporary_at]);
  expected.insert(expected.end(), guard.begin(), guard.end());
  expected.insert(expected.end(), tokens.begin() + static_cast<std::ptrdiff_t>(at + old_length), tokens.end());
  expected[1] += 14;
  return (expected == new_program.tokens) ? std::string() : std::string("program tokens");
}

// What was let go really given back: the runtime destroys objects at a flush, and the card's driver keeps the memory of
// shaders and first data too (12-22: 24413 pixel shaders of the byte gate, no flush among them, were 33 GB; 2.1 with this).
// The test stops past tw_test::MaxPrivateGb.
static void GiveBack() {
  context->Flush();
  ComPtr<IDXGIDevice3> dxgi_device;
  if (SUCCEEDED(device.As(&dxgi_device))) dxgi_device->Trim();
  if (const double now = tw_test::PrivateGb(false); now > tw_test::MaxPrivateGb()) {
    std::printf("FAIL stopped: %.2f GB of private memory (at most %.0f)\n", now, tw_test::MaxPrivateGb());
    std::exit(2);
  }
}

static void ByteGate(const std::vector<std::filesystem::path>& folders) {
  std::printf("Byte gate (G1-G4)\n");
  size_t files = 0, pairs = 0, disassembled = 0, other_patched = 0, computed_flags = 0;
  std::unordered_set<std::string> created;  // the containers' own checksums: the packs hold the same shader many times
  size_t surfaces = 0;
  int gate_failures = 0;
  const auto fail = [&](const std::filesystem::path& path, const std::string& reason) {
    if (gate_failures < 20) std::printf("  FAIL %s: %s\n", path.filename().string().c_str(), reason.c_str());
    ++gate_failures;
  };
  for (const std::filesystem::path& folder : folders) {
    for (const auto& entry : std::filesystem::recursive_directory_iterator(folder)) {
      if (!entry.is_regular_file() || entry.path().extension() != ".cso") continue;
      const std::vector<uint8_t> code = ReadFile(entry.path());
      ++files;
      bool first = true;
      for (uint32_t motion_register = 1; motion_register <= 15; ++motion_register) {
        const std::vector<uint8_t> base = twattila::dxbc_base::AddMotionTargets(code, motion_register);
        const std::vector<uint8_t> patched = twattila::dxbc::AddMotionTargets(code, motion_register);
        if (base.empty() != patched.empty()) {
          fail(entry.path(), "G1 register " + std::to_string(motion_register));
          continue;
        }
        if (base.empty()) continue;
        ++pairs;
        if (const std::string reason = ComparePatch(base, patched, 4, OldAdd, [&](uint32_t t) { return NewGuard(t, motion_register + 1); }); !reason.empty()) {
          fail(entry.path(), "G2 register " + std::to_string(motion_register) + ": " + reason);
          continue;
        }
        if (!first) continue;
        first = false;
        ComPtr<ID3DBlob> text;
        if (FAILED(D3DDisassemble(patched.data(), patched.size(), 0, nullptr, text.GetAddressOf()))) {
          fail(entry.path(), "G3 not disassembled");
          continue;
        }
        const std::string listing(static_cast<const char*>(text->GetBufferPointer()), text->GetBufferSize());
        const twattila::dxbc::Program program = twattila::dxbc::Read(patched);
        size_t temps_at = 0;
        twattila::dxbc::internal::FirstInstruction(program.tokens, &temps_at);
        const std::string t = std::to_string(program.tokens[temps_at] - 1);
        const std::string p = std::to_string(motion_register + 1);
        for (const std::string& line : {"add r" + t + ".xy, r" + t + ".zwzz, -r" + t + ".xyxx",
                                        "lt r" + t + ".z, l(0.000000), v" + p + ".w",
                                        "and o6.xy, r" + t + ".xyxx, r" + t + ".zzzz"}) {
          if (listing.find(line) == std::string::npos) fail(entry.path(), "G3 no line '" + line + "'");
        }
        ++disassembled;
        if (!created.emplace(reinterpret_cast<const char*>(patched.data()) + 4, 16).second) continue;
        ComPtr<ID3D11PixelShader> shader;
        if (FAILED(device->CreatePixelShader(patched.data(), patched.size(), nullptr, shader.GetAddressOf()))) {
          fail(entry.path(), "G3 CreatePixelShader refused it");
        }
        shader.Reset();
        // G5: Attila's, with the view depth (the form its draws get, object_motion.hpp patch_pixel_shader): none refused that is patched without it.
        if (entry.path().string().find("twattila") != std::string::npos) {
          const auto refused = [&](const std::vector<uint8_t>& plain, const std::vector<uint8_t>& surface) {
            shader.Reset();
            return !plain.empty() && (surface.empty() || FAILED(device->CreatePixelShader(surface.data(), surface.size(), nullptr, shader.GetAddressOf())));
          };
          using twattila::dxbc::NumberSource;
          if (refused(patched, twattila::dxbc::AddMotionTargets(code, motion_register, true))) fail(entry.path(), "G5 the motion with the view depth");
          for (const NumberSource source : {NumberSource::REGISTER, NumberSource::PRIMITIVE_ID}) {
            if (refused(twattila::dxbc::AddDrawNumbersToPixel(code, source), twattila::dxbc::AddDrawNumbersToPixel(code, source, true))) {
              fail(entry.path(), "G5 the numbers with the view depth");
            }
          }
          shader.Reset();
          ++surfaces;
        }
        if (created.size() % 64 == 0) GiveBack();
      }
      const std::vector<uint8_t> velocity_base = twattila::dxbc_base::AddVelocityTarget(code);
      const std::vector<uint8_t> velocity = twattila::dxbc::AddVelocityTarget(code);
      const std::vector<uint8_t> previous_base = twattila::dxbc_base::AddPreviousPosition(code);
      const std::vector<uint8_t> previous = twattila::dxbc::AddPreviousPosition(code);
      if (velocity_base.empty() && !velocity.empty()) {
        const std::vector<uint32_t> tokens = twattila::dxbc::Read(code).tokens;
        size_t found = 0;
        // utof r#, r#: 5 tokens; mul o2.w, r#, l(1/255): 0x07000038, o2.w, 2, r#, #, l, 1/255.
        for (size_t k = 2; k + 12 <= tokens.size(); ++k) {
          found += (tokens[k] == 0x05000056u && tokens[k + 5] == 0x07000038u && tokens[k + 6] == 0x00102082u && tokens[k + 7] == 2u && tokens[k + 9] == tokens[k + 2]
                    && tokens[k + 10] == 0x00004001u && tokens[k + 11] == 0x3B808081u ? 1 : 0);
        }
        ComPtr<ID3D11PixelShader> shader;
        if (found != 1) fail(entry.path(), "G4 AddVelocityTarget patches what the base refuses, computed flag found " + std::to_string(found) + " times");
        if (FAILED(device->CreatePixelShader(velocity.data(), velocity.size(), nullptr, shader.GetAddressOf()))) fail(entry.path(), "G4 CreatePixelShader refused the computed flag's patch");
        ++computed_flags;
      } else if (velocity.empty() != velocity_base.empty()) {
        fail(entry.path(), "G4 AddVelocityTarget refuses what the base patches");
      } else if (!velocity.empty()) {
        if (const std::string reason = ComparePatch(velocity_base, velocity, 2, OldVelocityEnd, NewVelocityEnd); !reason.empty()) fail(entry.path(), "G4 AddVelocityTarget: " + reason);
      }
      if (previous != previous_base) fail(entry.path(), "G4 AddPreviousPosition");
      other_patched += (velocity.empty() ? 0 : 1) + (previous.empty() ? 0 : 1);
    }
  }
  std::printf("  %zu .cso, %zu patched (shader, register) pairs, %zu disassembled, %zu different ones created, %zu of them with the view depth, %zu WH3 patches compared, %zu new ones for a computed flag byte\n",
              files, pairs, disassembled, created.size(), surfaces, other_patched, computed_flags);
  Check(gate_failures == 0 && files > 0 && pairs > 0 && other_patched > 0 && computed_flags > 0,
        "byte gate: " + std::to_string(gate_failures) + " failures (G1-G4; none = only the guard's tokens differ)");
}

// A shader folder, some of its files' text replaced (the MUTANT); its includes resolve by file name in the folder
// (the twattila shaders include their own folder's files alone).
struct Source {
  std::filesystem::path folder;
  std::vector<std::pair<std::string, std::string>> replaced;  // file name, text
};

static std::string SourceText(const Source& source, const std::string& name) {
  for (const auto& [file, text] : source.replaced) {
    if (file == name) return text;
  }
  const std::vector<uint8_t> bytes = ReadFile(source.folder / name);
  return {bytes.begin(), bytes.end()};
}

class FolderInclude final : public ID3DInclude {
 public:
  explicit FolderInclude(const Source* source) : source_(source) {}
  HRESULT STDMETHODCALLTYPE Open(D3D_INCLUDE_TYPE, LPCSTR file_name, LPCVOID, LPCVOID* data, UINT* bytes) noexcept override {
    std::string& text = opened_.emplace_back(SourceText(*source_, std::filesystem::path(file_name).filename().string()));
    if (text.empty()) return E_FAIL;
    *data = text.data();
    *bytes = static_cast<UINT>(text.size());
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Close(LPCVOID) noexcept override { return S_OK; }

 private:
  const Source* source_;
  std::deque<std::string> opened_;
};

// `text` compiled as `target` (entry main, optimization level 3 | `flags`); `source`: where its includes resolve (none: no
// includes).
static ComPtr<ID3DBlob> Compile(std::string_view text, const char* target, const Source* source = nullptr, UINT flags = 0) {
  FolderInclude includes(source);
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(text.data(), text.size(), target, nullptr, source != nullptr ? &includes : nullptr, "main", target,
                        D3DCOMPILE_OPTIMIZATION_LEVEL3 | flags, 0, code.GetAddressOf(), errors.GetAddressOf()))) {
    std::printf("  compile %s failed: %s\n", target, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
    return nullptr;
  }
  return code;
}

static ComPtr<ID3D11ShaderReflection> Reflect(ID3DBlob* code) {
  ComPtr<ID3D11ShaderReflection> reflection;
  if (FAILED(D3DReflect(code->GetBufferPointer(), code->GetBufferSize(), IID_PPV_ARGS(reflection.GetAddressOf())))) return nullptr;
  return reflection;
}

static UINT BufferSize(ID3D11ShaderReflection* reflection, const char* buffer) {
  D3D11_SHADER_BUFFER_DESC desc = {};
  return SUCCEEDED(reflection->GetConstantBufferByName(buffer)->GetDesc(&desc)) ? desc.Size : 0;
}

struct Variable {
  UINT offset = UINT_MAX;  // none
  bool column_major = false;
};

static Variable FindVariable(ID3D11ShaderReflection* reflection, const char* buffer, const char* name) {
  ID3D11ShaderReflectionVariable* variable = reflection->GetConstantBufferByName(buffer)->GetVariableByName(name);
  D3D11_SHADER_VARIABLE_DESC desc = {};
  D3D11_SHADER_TYPE_DESC type = {};
  if (FAILED(variable->GetDesc(&desc)) || FAILED(variable->GetType()->GetDesc(&type))) return {};
  return {.offset = desc.StartOffset, .column_major = type.Class == D3D_SVC_MATRIX_COLUMNS};
}

static ComPtr<ID3D11Buffer> Constants(const std::vector<uint8_t>& bytes) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = UINT((bytes.size() + 15) / 16 * 16), .Usage = D3D11_USAGE_DEFAULT,
                                  .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  std::vector<uint8_t> padded(desc.ByteWidth, 0);
  std::memcpy(padded.data(), bytes.data(), bytes.size());
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = padded.data()};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, &data, buffer.GetAddressOf());
  return buffer;
}

static ComPtr<ID3D11ShaderResourceView> ShaderView(ID3D11Resource* resource) {
  ComPtr<ID3D11ShaderResourceView> view;
  device->CreateShaderResourceView(resource, nullptr, view.GetAddressOf());
  return view;
}

// The in-draw vertex shaders' MOTION0 / MOTION1 (motion_draw_*.vs: x and y in render pixels, z and w as clipped).
constexpr char VERTEX_SOURCE[] = R"(
struct Out {
  float4 position : SV_Position;
  float4 colour : TEXCOORD0;
  float4 now : MOTION0;
  float4 before : MOTION1;
};
Out main(float4 current : CURRENT, float4 previous : PREVIOUS) {
  const float2 scale = float2(0.5f, -0.5f) * float2(3840.f, 2160.f);
  Out result;
  result.position = current;
  result.colour = float4(0.25f, 0.5f, 0.75f, 1.f);
  result.now = float4(current.xy * scale, current.zw);
  result.before = float4(previous.xy * scale, previous.zw);
  return result;
}
)";
constexpr char PIXEL_SOURCE[] = R"(
float4 main(float4 position : SV_Position, float4 colour : TEXCOORD0) : SV_Target0 {
  return colour * 2.f;
}
)";
// The redraw's vertex shaders' outputs (motion_*.vs): both frames' clip positions, then motion_unit.ps's rows and bones.
constexpr char REDRAW_VERTEX_SOURCE[] = R"(
struct Out {
  float4 position : SV_Position;
  float4 clip : TEXCOORD0;
  float4 previous_clip : TEXCOORD1;
  float4 row0 : TEXCOORD2;
  float4 row1 : TEXCOORD3;
  float4 row2 : TEXCOORD4;
  float4 bones : TEXCOORD5;
};
Out main(float4 current : CURRENT, float4 previous : PREVIOUS) {
  Out result;
  result.position = current;
  result.clip = current;
  result.previous_clip = previous;
  result.row0 = float4(1.f, 0.f, 0.f, 0.f);
  result.row1 = float4(0.f, 1.f, 0.f, 0.f);
  result.row2 = float4(0.f, 0.f, 1.f, 0.f);
  result.bones = 0.f;
  return result;
}
)";
// MotionPixels' own floats.
constexpr char MOTION_PIXELS_SOURCE[] = R"(
#include "./motion.hlsli"
float2 main(float4 position : SV_Position, float4 clip : TEXCOORD0, float4 previous_clip : TEXCOORD1) : SV_Target0 {
  return MotionPixels(clip, previous_clip);
}
)";

struct Vertex {
  std::array<float, 4> current;
  std::array<float, 4> previous;
};

// Last frame's clip position as an affine function of this frame's NDC: x x_term + y y_term + constant (one draw's,
// constant this-frame w: the interpolation is screen-linear, so the CPU evaluates it at each pixel centre). The camera
// path takes the three as the rows of last frame's view-projection for the points (x, y, 0.5, 1).
struct Row {
  const char* name;
  std::array<double, 4> x_term, y_term, constant;

  std::array<double, 4> Previous(double x, double y) const {
    std::array<double, 4> before = {};
    for (size_t component = 0; component < 4; ++component) {
      before[component] = x * x_term[component] + y * y_term[component] + constant[component];
    }
    return before;
  }
};

constexpr double NOT_A_NUMBER = std::numeric_limits<double>::quiet_NaN();
const std::array<Row, 5> ROWS = {{
    {"A seen (w 1.5)", {1.5, 0, 0, 0}, {0, 1.5, 0, 0}, {0.015, -0.03, 0.75, 1.5}},
    {"B behind (w -1)", {1, 0, 0, 0}, {0, 1, 0, 0}, {0.01, -0.02, 0.5, -1.0}},
    {"C on the plane (w 0)", {1, 0, 0, 0}, {0, 1, 0, 0}, {0.01, -0.02, 0.5, 0.0}},
    {"D not a number", {1, 0, 0, 0}, {0, 1, 0, 0}, {0.01, -0.02, 0.5, NOT_A_NUMBER}},
    {"E crossing (w 0.7 .. -0.3)", {1, 0, 0, -0.5}, {0, 1, 0, 0}, {0.01, -0.02, 0.5, 0.2}},
}};

struct VertexStage {
  ComPtr<ID3D11VertexShader> shader;
  ComPtr<ID3D11InputLayout> layout;
};

static VertexStage MakeVertexStage(const char* source, const char* target) {
  const ComPtr<ID3DBlob> code = Compile(source, target);
  if (!code) return {};
  constexpr std::array<D3D11_INPUT_ELEMENT_DESC, 2> ELEMENTS = {{
      {"CURRENT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"PREVIOUS", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0},
  }};
  VertexStage stage;
  if (FAILED(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, stage.shader.GetAddressOf()))
      || FAILED(device->CreateInputLayout(ELEMENTS.data(), UINT(ELEMENTS.size()), code->GetBufferPointer(), code->GetBufferSize(),
                                          stage.layout.GetAddressOf()))) {
    return {};
  }
  return stage;
}

struct Pipeline {
  const VertexStage* vertex = nullptr;
  ID3D11PixelShader* pixel_shader = nullptr;
  ID3D11Buffer* pixel_constants = nullptr;  // b12: motion.hlsli's motion_VS
  UINT motion_slot = twattila::dxbc::MOTION_TARGET;  // 0: the redraw's target alone; else the in-draw's three targets
};

struct Drawn {
  ComPtr<ID3D11Texture2D> motion;
  ComPtr<ID3D11Texture2D> depth;  // the in-draw's (none for the redraw)
};

// `texture`'s texels (`texel_bytes` each) as `T`s.
template <typename T>
static std::vector<T> ReadBack(ID3D11Texture2D* texture, size_t texel_bytes) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  GiveBack();
  ComPtr<ID3D11Texture2D> staging;
  device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf());
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  std::vector<T> values(size_t{W} * H * texel_bytes / sizeof(T));
  if (SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
    for (UINT row = 0; row < H; ++row) {
      std::memcpy(reinterpret_cast<uint8_t*>(values.data()) + size_t{row} * W * texel_bytes,
                  static_cast<const uint8_t*>(mapped.pData) + size_t{row} * mapped.RowPitch, size_t{W} * texel_bytes);
    }
    context->Unmap(staging.Get(), 0);
  }
  return values;
}

// One row's draw into a motion target of `motion_format` (and for the in-draw an R32_FLOAT depth target; all readable
// as views).
static Drawn Draw(const Pipeline& pipeline, const Row& row, DXGI_FORMAT motion_format) {
  constexpr std::array<std::array<double, 2>, 3> CORNERS = {{{-1.0, -1.0}, {-1.0, 3.0}, {3.0, -1.0}}};
  constexpr double NOW_W = 2.0;
  std::array<Vertex, 3> vertices = {};
  for (size_t index = 0; index < 3; ++index) {
    const auto [x, y] = CORNERS[index];
    const std::array<double, 4> before = row.Previous(x, y);
    vertices[index] = {.current = {float(x * NOW_W), float(y * NOW_W), float(SCENE_DEPTH * NOW_W), float(NOW_W)},
                       .previous = {float(before[0]), float(before[1]), float(before[2]), float(before[3])}};
  }
  const D3D11_BUFFER_DESC buffer_desc = {.ByteWidth = sizeof(vertices), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_VERTEX_BUFFER};
  const D3D11_SUBRESOURCE_DATA buffer_data = {.pSysMem = vertices.data()};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&buffer_desc, &buffer_data, buffer.GetAddressOf());
  const auto target = [](DXGI_FORMAT format, ComPtr<ID3D11Texture2D>* texture, ComPtr<ID3D11RenderTargetView>* view) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE};
    device->CreateTexture2D(&desc, nullptr, texture->GetAddressOf());
    device->CreateRenderTargetView(texture->Get(), nullptr, view->GetAddressOf());
  };
  constexpr float CLEARED[4] = {CLEAR, CLEAR, CLEAR, CLEAR};
  ComPtr<ID3D11Texture2D> colour, motion, depth;
  ComPtr<ID3D11RenderTargetView> colour_view, motion_view, depth_view;
  std::array<ID3D11RenderTargetView*, 8> views = {};
  target(motion_format, &motion, &motion_view);
  context->ClearRenderTargetView(motion_view.Get(), CLEARED);
  views[pipeline.motion_slot] = motion_view.Get();
  if (pipeline.motion_slot != 0) {
    target(DXGI_FORMAT_R8G8B8A8_UNORM, &colour, &colour_view);
    target(DXGI_FORMAT_R32_FLOAT, &depth, &depth_view);
    context->ClearRenderTargetView(depth_view.Get(), CLEARED);
    views[0] = colour_view.Get();
    views[twattila::dxbc::MOTION_DEPTH_TARGET] = depth_view.Get();
  }
  context->OMSetRenderTargets(pipeline.motion_slot == 0 ? 1 : 8, views.data(), nullptr);
  const D3D11_RASTERIZER_DESC rasterizer_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  ComPtr<ID3D11RasterizerState> rasterizer;
  device->CreateRasterizerState(&rasterizer_desc, rasterizer.GetAddressOf());
  context->RSSetState(rasterizer.Get());
  const D3D11_VIEWPORT viewport = {.Width = float(W), .Height = float(H), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  constexpr UINT STRIDE = sizeof(Vertex);
  constexpr UINT OFFSET = 0;
  context->IASetVertexBuffers(0, 1, buffer.GetAddressOf(), &STRIDE, &OFFSET);
  context->IASetInputLayout(pipeline.vertex->layout.Get());
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(pipeline.vertex->shader.Get(), nullptr, 0);
  context->PSSetShader(pipeline.pixel_shader, nullptr, 0);
  if (pipeline.pixel_constants != nullptr) context->PSSetConstantBuffers(12, 1, &pipeline.pixel_constants);
  context->Draw(3, 0);
  context->ClearState();
  return {.motion = motion, .depth = depth};
}

// aa_dlaa_prepare (a source's file) and its constants' layout.
struct Prepare {
  ComPtr<ID3D11ComputeShader> shader;
  UINT settings_size = 0, taa_size = 0, metrics = UINT_MAX;
  std::array<Variable, 3> cameras = {};  // this frame's, its inverse, last frame's
  Variable census = {};                  // the traced frame's flag (no offset: a base that counts always)
};

static Prepare MakePrepare(const Source& source) {
  const ComPtr<ID3DBlob> code = Compile(SourceText(source, "aa_dlaa_prepare.cs_5_0.hlsl"), "cs_5_0", &source);
  if (!code) return {};
  const ComPtr<ID3D11ShaderReflection> reflection = Reflect(code.Get());
  if (!reflection) return {};
  Prepare prepare = {.settings_size = BufferSize(reflection.Get(), "aa_settings"),
                     .taa_size = BufferSize(reflection.Get(), "aa_taa"),
                     .metrics = FindVariable(reflection.Get(), "aa_settings", "g_aa_metrics").offset,
                     .cameras = {FindVariable(reflection.Get(), "aa_taa", "g_taa_view_projection"),
                                 FindVariable(reflection.Get(), "aa_taa", "g_taa_inverse_view_projection"),
                                 FindVariable(reflection.Get(), "aa_taa", "g_taa_previous_view_projection")},
                     .census = FindVariable(reflection.Get(), "aa_taa", "g_taa_census")};
  const bool laid_out = prepare.settings_size != 0 && prepare.taa_size != 0 && prepare.metrics != UINT_MAX
                        && std::ranges::none_of(prepare.cameras, [](const Variable& camera) { return camera.offset == UINT_MAX; });
  if (!laid_out || FAILED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, prepare.shader.GetAddressOf()))) {
    return {};
  }
  return prepare;
}

using Matrix = std::array<std::array<double, 4>, 4>;  // [row][column] of the HLSL matrix, mul(float4 point, m)
constexpr Matrix IDENTITY = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};

// `matrix` (as floats) into a constant buffer's bytes at `variable`, in its reflected packing.
static void WriteMatrix(std::vector<uint8_t>* bytes, const Variable& variable, const Matrix& matrix) {
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) {
      const size_t element = variable.column_major ? (column * 4 + row) : (row * 4 + column);
      const float value = float(matrix[row][column]);
      std::memcpy(bytes->data() + variable.offset + element * 4, &value, 4);
    }
  }
}

struct PrepareInputs {
  ID3D11ShaderResourceView* scene_depth = nullptr;   // t1
  ID3D11ShaderResourceView* redrawn = nullptr;       // t2 (motion.hlsli MotionTexel)
  ID3D11ShaderResourceView* drawn_motion = nullptr;  // t3
  ID3D11ShaderResourceView* drawn_depth = nullptr;   // t4
  Matrix previous_camera = IDENTITY;                 // this frame's and its inverse: identity
};

struct Prepared {
  std::vector<uint16_t> motion;      // the bridge's halves, two per pixel
  std::array<uint32_t, 8> census{};  // bytes 0 at infinity, 4 behind, 8 beyond FP16, 12 objects' non-finite, 16 non-finite
                                     // at the guard (the DLAA binding; the trace's has no census)
};

// aa_dlaa_prepare on `inputs` with the DLAA pass's binding (u0-u3) or the trace's (`trace`: u2 alone).
static Prepared RunPrepare(const Prepare& prepare, const PrepareInputs& inputs, bool trace) {
  std::vector<uint8_t> settings(prepare.settings_size, 0), taa(prepare.taa_size, 0);
  const std::array<float, 4> metrics = {1.f / W, 1.f / H, float(W), float(H)};
  std::memcpy(settings.data() + prepare.metrics, metrics.data(), sizeof(metrics));
  const std::array<const Matrix*, 3> matrices = {&IDENTITY, &IDENTITY, &inputs.previous_camera};
  for (size_t camera = 0; camera < 3; ++camera) {
    WriteMatrix(&taa, prepare.cameras[camera], *matrices[camera]);
  }
  if (prepare.census.offset != UINT_MAX) {
    constexpr float TRACED = 1.f;
    std::memcpy(taa.data() + prepare.census.offset, &TRACED, 4);
  }
  const std::array<ComPtr<ID3D11Buffer>, 2> constants = {Constants(settings), Constants(taa)};
  const auto target = [](DXGI_FORMAT format, ComPtr<ID3D11Texture2D>* texture, ComPtr<ID3D11UnorderedAccessView>* view) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
    device->CreateTexture2D(&desc, nullptr, texture->GetAddressOf());
    device->CreateUnorderedAccessView(texture->Get(), nullptr, view->GetAddressOf());
  };
  ComPtr<ID3D11Texture2D> colour, depth, motion;
  ComPtr<ID3D11UnorderedAccessView> colour_uav, depth_uav, motion_uav;
  target(DXGI_FORMAT_R16G16B16A16_FLOAT, &colour, &colour_uav);
  target(DXGI_FORMAT_R32_FLOAT, &depth, &depth_uav);
  target(DXGI_FORMAT_R16G16_FLOAT, &motion, &motion_uav);
  const D3D11_BUFFER_DESC census_desc = {.ByteWidth = 32, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                         .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
  const D3D11_UNORDERED_ACCESS_VIEW_DESC census_view_desc = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
                                                             .Buffer = {.FirstElement = 0, .NumElements = 8, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
  constexpr std::array<uint32_t, 8> ZEROS = {};
  const D3D11_SUBRESOURCE_DATA zero_data = {.pSysMem = ZEROS.data()};
  ComPtr<ID3D11Buffer> census;
  ComPtr<ID3D11UnorderedAccessView> census_uav;
  device->CreateBuffer(&census_desc, &zero_data, census.GetAddressOf());
  device->CreateUnorderedAccessView(census.Get(), &census_view_desc, census_uav.GetAddressOf());
  const std::array<ID3D11ShaderResourceView*, 5> views = {nullptr, inputs.scene_depth, inputs.redrawn, inputs.drawn_motion, inputs.drawn_depth};
  std::array<ID3D11UnorderedAccessView*, 4> uavs = {colour_uav.Get(), depth_uav.Get(), motion_uav.Get(), census_uav.Get()};
  if (trace) uavs = {nullptr, nullptr, motion_uav.Get(), nullptr};
  const std::array<ID3D11Buffer*, 2> buffers = {constants[0].Get(), constants[1].Get()};
  context->CSSetShader(prepare.shader.Get(), nullptr, 0);
  context->CSSetShaderResources(0, UINT(views.size()), views.data());
  context->CSSetUnorderedAccessViews(0, UINT(uavs.size()), uavs.data(), nullptr);
  context->CSSetConstantBuffers(0, UINT(buffers.size()), buffers.data());
  context->Dispatch((W + 7) / 8, (H + 7) / 8, 1);
  context->ClearState();
  Prepared prepared = {.motion = ReadBack<uint16_t>(motion.Get(), 4)};
  const D3D11_BUFFER_DESC staging_desc = {.ByteWidth = 32, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> staging;
  device->CreateBuffer(&staging_desc, nullptr, staging.GetAddressOf());
  context->CopyResource(staging.Get(), census.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
    std::memcpy(prepared.census.data(), mapped.pData, 32);
    context->Unmap(staging.Get(), 0);
  }
  return prepared;
}

static double Share(size_t count, size_t total) { return total == 0 ? 0.0 : 100.0 * double(count) / double(total); }

static float HalfToFloat(uint16_t half) {
  const uint32_t sign = uint32_t{half & 0x8000u} << 16;
  const uint32_t exponent = (half >> 10) & 0x1Fu;
  const uint32_t mantissa = half & 0x3FFu;
  if (exponent == 0) {
    const float magnitude = std::ldexp(float(mantissa), -24);
    return sign != 0 ? -magnitude : magnitude;
  }
  if (exponent == 31) return std::bit_cast<float>(sign | 0x7F800000u | (mantissa << 13));
  return std::bit_cast<float>(sign | ((exponent + 112u) << 23) | (mantissa << 13));
}

static std::array<double, 2> Ndc(size_t pixel) {
  return {(double(pixel % W) + 0.5) / W * 2.0 - 1.0, 1.0 - (double(pixel / W) + 0.5) / H * 2.0};
}

// The CPU's motion in render pixels (double, last frame's w unguarded: the mirrored value where it is below 0).
static std::array<double, 2> Expected(const Row& row, size_t pixel) {
  const auto [x, y] = Ndc(pixel);
  const std::array<double, 4> before = row.Previous(x, y);
  return {(before[0] / before[3] - x) * 0.5 * W, (before[1] / before[3] - y) * -0.5 * H};
}

static bool Within(float value, double expected) {
  return std::isfinite(value) && std::fabs(double(value) - expected) <= std::max(0.02, 1e-3 * std::fabs(expected));
}

// Last frame's w at the pixel (the CPU's): 1 seen (> 1e-4), -1 behind (< -1e-4), 0 the band between (or not a number).
static int Side(const Row& row, size_t pixel) {
  const auto [x, y] = Ndc(pixel);
  const double previous_w = row.Previous(x, y)[3];
  return (previous_w > 1e-4) ? 1 : ((previous_w < -1e-4) ? -1 : 0);
}

static void ValueRows(const char* pixel_target, const char* vertex_target, const Prepare& prepare) {
  std::printf("Values, %s (patched at MOTION register %u)\n", pixel_target, MOTION_REGISTER);
  const VertexStage vertex = MakeVertexStage(VERTEX_SOURCE, vertex_target);
  const ComPtr<ID3DBlob> pixel_code = Compile(PIXEL_SOURCE, pixel_target);
  if (!vertex.shader || !pixel_code) {
    Check(false, "test shaders compiled");
    return;
  }
  const std::span<const uint8_t> game(static_cast<const uint8_t*>(pixel_code->GetBufferPointer()), pixel_code->GetBufferSize());
  const std::vector<uint8_t> new_code = twattila::dxbc::AddMotionTargets(game, MOTION_REGISTER);
  const std::vector<uint8_t> base_code = twattila::dxbc_base::AddMotionTargets(game, MOTION_REGISTER);
  ComPtr<ID3D11PixelShader> new_shader, base_shader;
  const bool made = !new_code.empty() && !base_code.empty()
                    && SUCCEEDED(device->CreatePixelShader(new_code.data(), new_code.size(), nullptr, new_shader.GetAddressOf()))
                    && SUCCEEDED(device->CreatePixelShader(base_code.data(), base_code.size(), nullptr, base_shader.GetAddressOf()));
  if (!made) {
    Check(false, "both patched pixel shaders made");
    return;
  }
  const auto bits = [](float value) { return std::bit_cast<uint32_t>(value); };
  const size_t pixels = size_t{W} * H;
  struct Output {
    std::vector<float> motion;  // two per pixel
    std::vector<float> depth;
  };
  const auto draw = [&](ID3D11PixelShader* pixel_shader, const Row& row) {
    const Drawn drawn = Draw({.vertex = &vertex, .pixel_shader = pixel_shader}, row, DXGI_FORMAT_R32G32_FLOAT);
    return Output{.motion = ReadBack<float>(drawn.motion.Get(), 8), .depth = ReadBack<float>(drawn.depth.Get(), 4)};
  };
  for (const Row& row : ROWS) {
    const Output fixed = draw(new_shader.Get(), row);
    const Output base = draw(base_shader.Get(), row);
    size_t written = 0, depth_equal = 0, bit_equal = 0, near_expected = 0, zero = 0;
    size_t base_finite = 0, base_nonzero = 0, base_near = 0, base_nonfinite = 0;
    size_t seen = 0, behind = 0, band = 0, seen_equal = 0, behind_zero = 0, behind_base_shown = 0;
    for (size_t pixel = 0; pixel < pixels; ++pixel) {
      const float mx = fixed.motion[2 * pixel], my = fixed.motion[2 * pixel + 1];
      const float bx = base.motion[2 * pixel], by = base.motion[2 * pixel + 1];
      written += (mx != CLEAR && my != CLEAR && fixed.depth[pixel] != CLEAR) ? 1 : 0;
      depth_equal += (bits(fixed.depth[pixel]) == bits(base.depth[pixel])) ? 1 : 0;
      bit_equal += (bits(mx) == bits(bx) && bits(my) == bits(by)) ? 1 : 0;
      zero += (bits(mx) == 0 && bits(my) == 0) ? 1 : 0;
      const bool finite = std::isfinite(bx) && std::isfinite(by);
      const bool nonzero = bx != 0.f || by != 0.f;
      base_finite += finite ? 1 : 0;
      base_nonzero += nonzero ? 1 : 0;
      base_nonfinite += finite ? 0 : 1;
      if (std::isfinite(row.constant[3])) {
        const auto [ex, ey] = Expected(row, pixel);
        near_expected += (Within(mx, ex) && Within(my, ey)) ? 1 : 0;
        base_near += (Within(bx, ex) && Within(by, ey)) ? 1 : 0;
      }
      switch (Side(row, pixel)) {
        case 1:
          ++seen;
          seen_equal += (bits(mx) == bits(bx) && bits(my) == bits(by)) ? 1 : 0;
          break;
        case -1:
          ++behind;
          behind_zero += (bits(mx) == 0 && bits(my) == 0) ? 1 : 0;
          behind_base_shown += (finite && nonzero) ? 1 : 0;
          break;
        default:
          ++band;
          break;
      }
    }
    std::printf(" %s: written %.3f %%, depth bit-equal %.3f %%, motion bit-equal %.3f %%, exactly 0 %.3f %%, base finite %.3f %% "
                "non-zero %.3f %% near the CPU %.3f %% non-finite %.3f %%\n",
                row.name, Share(written, pixels), Share(depth_equal, pixels), Share(bit_equal, pixels), Share(zero, pixels),
                Share(base_finite, pixels), Share(base_nonzero, pixels), Share(base_near, pixels), Share(base_nonfinite, pixels));
    Check(written == pixels && depth_equal == pixels, std::string(row.name) + ": every pixel written, depth bit-equal to the base's");
    switch (row.name[0]) {
      case 'A':
        Check(bit_equal == pixels && near_expected == pixels, "A: motion bit-equal to the base's and within the bar of the CPU's");
        break;
      case 'B':
        Check(zero == pixels, "B: motion exactly 0 on every pixel");
        Check(base_finite == pixels && Share(base_nonzero, pixels) >= 99.0 && Share(base_near, pixels) >= 99.0,
              "B CONTROL: the base's mirrored (finite everywhere, non-zero and the CPU's mirrored value on >= 99 %): fails B");
        break;
      case 'C':
        Check(zero == pixels, "C: motion exactly 0 on every pixel");
        Check(Share(base_nonfinite, pixels) >= 99.0, "C CONTROL: the base's non-finite on >= 99 %: fails C");
        break;
      case 'D':
        Check(zero == pixels, "D: motion exactly 0 on every pixel");
        break;
      default:
        std::printf("   E: seen %.2f %%, behind %.2f %%, band %.4f %%; seen bit-equal %.3f %%, behind exactly 0 %.3f %%, behind base "
                    "finite non-zero %.3f %%\n",
                    Share(seen, pixels), Share(behind, pixels), Share(band, pixels), Share(seen_equal, seen), Share(behind_zero, behind),
                    Share(behind_base_shown, behind));
        Check(Share(seen, pixels) >= 20.0 && Share(behind, pixels) >= 20.0 && Share(band, pixels) < 1.0,
              "E: each side >= 20 %, the band < 1 %");
        Check(seen_equal == seen && behind_zero == behind, "E: seen pixels bit-equal to the base's, behind pixels exactly 0");
        Check(Share(behind_base_shown, behind) >= 99.0, "E CONTROL: the base's finite non-zero on >= 99 % of the behind pixels: fails E");
        break;
    }
  }

  std::printf("Smoke, %s: the game's targets through aa_dlaa_prepare (DLSS's motion), the DLAA and the trace bindings\n", pixel_target);
  for (const Row& row : ROWS) {
    if (row.name[0] == 'D') continue;
    const Drawn fixed_drawn = Draw({.vertex = &vertex, .pixel_shader = new_shader.Get()}, row, DXGI_FORMAT_R16G16_FLOAT);
    const Drawn base_drawn = Draw({.vertex = &vertex, .pixel_shader = base_shader.Get()}, row, DXGI_FORMAT_R16G16_FLOAT);
    const std::vector<uint16_t> drawn_halves = ReadBack<uint16_t>(fixed_drawn.motion.Get(), 4);
    const ComPtr<ID3D11ShaderResourceView> fixed_motion = ShaderView(fixed_drawn.motion.Get());
    const ComPtr<ID3D11ShaderResourceView> fixed_depth = ShaderView(fixed_drawn.depth.Get());
    const ComPtr<ID3D11ShaderResourceView> base_motion = ShaderView(base_drawn.motion.Get());
    const ComPtr<ID3D11ShaderResourceView> base_depth = ShaderView(base_drawn.depth.Get());
    for (const bool trace : {false, true}) {
      const Prepared fixed = RunPrepare(
          prepare, {.scene_depth = fixed_depth.Get(), .drawn_motion = fixed_motion.Get(), .drawn_depth = fixed_depth.Get()}, trace);
      const Prepared base = RunPrepare(
          prepare, {.scene_depth = base_depth.Get(), .drawn_motion = base_motion.Get(), .drawn_depth = base_depth.Get()}, trace);
      size_t equal = 0, passed_through = 0, zero = 0, base_zero = 0, base_shown = 0, seen = 0, behind = 0, seen_equal = 0,
             behind_zero = 0, behind_base_shown = 0;
      for (size_t pixel = 0; pixel < pixels; ++pixel) {
        const uint16_t mx = fixed.motion[2 * pixel], my = fixed.motion[2 * pixel + 1];
        const uint16_t bx = base.motion[2 * pixel], by = base.motion[2 * pixel + 1];
        const bool same = mx == bx && my == by;
        const bool fixed_zero = mx == 0 && my == 0;
        const bool base_nonzero = ((bx | by) & 0x7FFFu) != 0;
        equal += same ? 1 : 0;
        passed_through += (mx == drawn_halves[2 * pixel] && my == drawn_halves[2 * pixel + 1]) ? 1 : 0;
        zero += fixed_zero ? 1 : 0;
        base_zero += (bx == 0 && by == 0) ? 1 : 0;
        base_shown += base_nonzero ? 1 : 0;
        const int side = Side(row, pixel);
        if (side == 1) {
          ++seen;
          seen_equal += same ? 1 : 0;
        } else if (side == -1) {
          ++behind;
          behind_zero += fixed_zero ? 1 : 0;
          behind_base_shown += base_nonzero ? 1 : 0;
        }
      }
      const std::string label = std::string(row.name) + (trace ? ", trace binding" : ", DLAA binding");
      std::printf(" %s: bit-equal %.3f %%, the drawn halves %.3f %%, exactly 0 %.3f %%, base exactly 0 %.3f %% non-zero %.3f %%, census "
                  "objects' non-finite %u (base %u)\n",
                  label.c_str(), Share(equal, pixels), Share(passed_through, pixels), Share(zero, pixels), Share(base_zero, pixels),
                  Share(base_shown, pixels), fixed.census[3], base.census[3]);
      if (!trace) Check(fixed.census[3] == 0, "S2 " + label + ": census objects' non-finite 0");
      switch (row.name[0]) {
        case 'A':
          Check(equal == pixels && passed_through == pixels, "S1 " + label + ": bit-equal to the base's and to the drawn halves");
          break;
        case 'B':
          Check(zero == pixels, "S1 " + label + ": exactly 0 on every pixel");
          Check(Share(base_shown, pixels) >= 99.0, "S1 " + label + " CONTROL: the base's non-zero on >= 99 %");
          break;
        case 'C':
          Check(zero == pixels && base_zero == pixels, "S1 " + label + ": both exactly 0 on every pixel");
          break;
        default:
          Check(seen_equal == seen && behind_zero == behind && seen > 0 && behind > 0,
                "S1 " + label + ": seen side bit-equal to the base's, behind side exactly 0");
          Check(Share(behind_base_shown, behind) >= 99.0, "S1 " + label + " CONTROL: the base's non-zero on >= 99 % of the behind side");
          break;
      }
    }
  }
}

// `text` with its one `from` replaced by `to`; empty when `from` is not there exactly once (the MUTANT then is not made).
static std::string ReplaceOnce(const std::string& text, std::string_view from, std::string_view to) {
  const size_t at = text.find(from);
  if (at == std::string::npos || text.find(from, at + 1) != std::string::npos) return {};
  return text.substr(0, at) + std::string(to) + text.substr(at + from.size());
}

// The base's files with last frame's w unguarded: aa_dlaa_prepare as before R-872 (02dc7fff2: `before.xy / before.w`),
// MotionPixels' division as before R-872 and without its finite return (so a non-finite motion reaches the target).
static Source Mutant(const Source& base) {
  const std::string prepare = ReplaceOnce(SourceText(base, "aa_dlaa_prepare.cs_5_0.hlsl"), "before.xy / max(before.w, 1e-6f)", "before.xy / before.w");
  const std::string motion = ReplaceOnce(ReplaceOnce(SourceText(base, "motion.hlsli"), "previous_clip.xy / max(previous_clip.w, 1e-6f)",
                                                     "previous_clip.xy / previous_clip.w"),
                                         "return all(isfinite(motion)) ? motion : 0.f;", "return motion;");
  if (prepare.empty() || motion.empty()) return {};
  return {.folder = base.folder, .replaced = {{"aa_dlaa_prepare.cs_5_0.hlsl", prepare}, {"motion.hlsli", motion}}};
}

// The camera rows: aa_dlaa_prepare with no object motion bound, last frame's camera the row's.
static void CameraRows(const Prepare& tree, const Prepare& base, const Prepare& mutant, ID3D11ShaderResourceView* scene_depth) {
  std::printf("Camera rows: aa_dlaa_prepare (no object motion), last frame's camera the row's, the DLAA and the trace bindings\n");
  const size_t pixels = size_t{W} * H;
  for (const Row& row : ROWS) {
    const PrepareInputs inputs = {.scene_depth = scene_depth,
                                  .previous_camera = {row.x_term, row.y_term, std::array<double, 4>{}, row.constant}};
    for (const bool trace : {false, true}) {
      const Prepared fixed = RunPrepare(tree, inputs, trace);
      const Prepared controlled = RunPrepare(base, inputs, trace);
      const Prepared mutated = RunPrepare(mutant, inputs, trace);
      size_t equal = 0, near_expected = 0, zero = 0, base_shown = 0, mutant_mirrored = 0;
      size_t seen = 0, behind = 0, band = 0, seen_equal = 0, behind_zero = 0, behind_base_shown = 0, behind_mutant_shown = 0;
      for (size_t pixel = 0; pixel < pixels; ++pixel) {
        const uint16_t mx = fixed.motion[2 * pixel], my = fixed.motion[2 * pixel + 1];
        const uint16_t bx = controlled.motion[2 * pixel], by = controlled.motion[2 * pixel + 1];
        const uint16_t ux = mutated.motion[2 * pixel], uy = mutated.motion[2 * pixel + 1];
        const bool same = mx == bx && my == by;
        const bool fixed_zero = mx == 0 && my == 0;
        const bool base_nonzero = ((bx | by) & 0x7FFFu) != 0;
        const bool mutant_finite = (ux & 0x7C00u) != 0x7C00u && (uy & 0x7C00u) != 0x7C00u;
        const bool mutant_nonzero = ((ux | uy) & 0x7FFFu) != 0;
        equal += same ? 1 : 0;
        zero += fixed_zero ? 1 : 0;
        base_shown += base_nonzero ? 1 : 0;
        if (std::isfinite(row.constant[3])) {
          const auto [ex, ey] = Expected(row, pixel);
          near_expected += (Within(HalfToFloat(mx), ex) && Within(HalfToFloat(my), ey)) ? 1 : 0;
          mutant_mirrored += (mutant_nonzero && Within(HalfToFloat(ux), ex) && Within(HalfToFloat(uy), ey)) ? 1 : 0;
        }
        switch (Side(row, pixel)) {
          case 1:
            ++seen;
            seen_equal += same ? 1 : 0;
            break;
          case -1:
            ++behind;
            behind_zero += fixed_zero ? 1 : 0;
            behind_base_shown += base_nonzero ? 1 : 0;
            behind_mutant_shown += (mutant_finite && mutant_nonzero) ? 1 : 0;
            break;
          default:
            ++band;
            break;
        }
      }
      const std::string label = std::string("C-") + row.name + (trace ? ", trace binding" : ", DLAA binding");
      std::printf(" %s: bit-equal %.3f %%, near the CPU %.3f %%, exactly 0 %.3f %%, base non-zero %.3f %%, mutant mirrored %.3f %%; "
                  "census behind %u / %u / %u, beyond FP16 %u / %u / %u, non-finite at the guard %u / %u / %u (tree / base / mutant)\n",
                  label.c_str(), Share(equal, pixels), Share(near_expected, pixels), Share(zero, pixels), Share(base_shown, pixels),
                  Share(mutant_mirrored, pixels), fixed.census[1], controlled.census[1], mutated.census[1], fixed.census[2],
                  controlled.census[2], mutated.census[2], fixed.census[4], controlled.census[4], mutated.census[4]);
      const auto census_share = [&](uint32_t count) { return Share(count, pixels); };
      if (!trace) {
        Check(fixed.census[1] == controlled.census[1] && fixed.census[4] == 0,
              label + ": census behind equal to the base's, non-finite at the guard 0");
        if (row.name[0] != 'E') Check(fixed.census[2] == 0, label + ": census beyond FP16 0");
      }
      switch (row.name[0]) {
        case 'A':
          Check(equal == pixels && near_expected == pixels, label + ": bit-equal to the base's and within the bar of the CPU's");
          break;
        case 'B':
          Check(zero == pixels, label + ": exactly 0 on every pixel");
          Check(Share(base_shown, pixels) >= 99.0 && (trace || census_share(controlled.census[2]) >= 99.0),
                label + " CONTROL base: non-zero on >= 99 % (census beyond FP16 >= 99 %): fails");
          Check(Share(mutant_mirrored, pixels) >= 99.0, label + " CONTROL mutant: mirrored on >= 99 %: fails");
          break;
        case 'C':
          Check(zero == pixels, label + ": exactly 0 on every pixel");
          Check(Share(base_shown, pixels) >= 99.0 && (trace || census_share(controlled.census[2]) >= 99.0),
                label + " CONTROL base: non-zero on >= 99 % (census beyond FP16 >= 99 %): fails");
          if (!trace) Check(census_share(mutated.census[4]) >= 99.0, label + " CONTROL mutant: non-finite at the guard on >= 99 %: fails");
          break;
        case 'D':
          Check(zero == pixels, label + ": exactly 0 on every pixel");
          break;
        default:
          std::printf("   seen %.2f %%, behind %.2f %%, band %.4f %%; seen bit-equal %.3f %%, behind exactly 0 %.3f %%, behind base "
                      "non-zero %.3f %%, behind mutant finite non-zero %.3f %%\n",
                      Share(seen, pixels), Share(behind, pixels), Share(band, pixels), Share(seen_equal, seen), Share(behind_zero, behind),
                      Share(behind_base_shown, behind), Share(behind_mutant_shown, behind));
          Check(Share(seen, pixels) >= 20.0 && Share(behind, pixels) >= 20.0 && seen_equal == seen && behind_zero == behind,
                label + ": each side >= 20 %, seen side bit-equal to the base's, behind side exactly 0");
          Check(Share(behind_base_shown, behind) >= 99.0, label + " CONTROL base: non-zero on >= 99 % of the behind side: fails");
          Check(Share(behind_mutant_shown, behind) >= 99.0,
                label + " CONTROL mutant: finite and non-zero on >= 99 % of the behind side: fails");
          break;
      }
    }
  }
}

struct RedrawShader {
  ComPtr<ID3D11PixelShader> shader;
  ComPtr<ID3D11Buffer> constants;  // motion_VS: the render size, no jitter
};

static RedrawShader MakeRedrawShader(std::string_view text, const Source& source) {
  const ComPtr<ID3DBlob> code = Compile(text, "ps_5_0", &source);
  if (!code) return {};
  const ComPtr<ID3D11ShaderReflection> reflection = Reflect(code.Get());
  if (!reflection) return {};
  const UINT size = BufferSize(reflection.Get(), "motion_VS");
  const UINT times = FindVariable(reflection.Get(), "motion_VS", "motion_times").offset;
  if (size == 0 || times == UINT_MAX) return {};
  std::vector<uint8_t> bytes(size, 0);
  const std::array<float, 4> render = {0.f, 0.f, float(W), float(H)};
  std::memcpy(bytes.data() + times, render.data(), sizeof(render));
  RedrawShader redraw = {.constants = Constants(bytes)};
  if (FAILED(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, redraw.shader.GetAddressOf()))) return {};
  return redraw;
}

// The redraw path: MotionPixels' own floats (tree, base, mutant), then the redraw's pixel shaders through aa_dlaa_prepare.
static void RedrawRows(const Source& tree_source, const Source& base_source, const Source& mutant_source, const Prepare& prepare,
                       ID3D11ShaderResourceView* scene_depth) {
  std::printf("Redraw value rows: MotionPixels' own floats (R32G32_FLOAT, ps_5_0)\n");
  const VertexStage vertex = MakeVertexStage(REDRAW_VERTEX_SOURCE, "vs_5_0");
  const RedrawShader tree = MakeRedrawShader(MOTION_PIXELS_SOURCE, tree_source);
  const RedrawShader base = MakeRedrawShader(MOTION_PIXELS_SOURCE, base_source);
  const RedrawShader mutant = MakeRedrawShader(MOTION_PIXELS_SOURCE, mutant_source);
  if (!vertex.shader || !tree.shader || !base.shader || !mutant.shader) {
    Check(false, "redraw value shaders made");
    return;
  }
  const auto bits = [](float value) { return std::bit_cast<uint32_t>(value); };
  const auto draw = [&](const RedrawShader& redraw, const Row& row, DXGI_FORMAT format) {
    return Draw({.vertex = &vertex, .pixel_shader = redraw.shader.Get(), .pixel_constants = redraw.constants.Get(), .motion_slot = 0}, row,
                format);
  };
  const size_t pixels = size_t{W} * H;
  for (const Row& row : ROWS) {
    const std::vector<float> fixed = ReadBack<float>(draw(tree, row, DXGI_FORMAT_R32G32_FLOAT).motion.Get(), 8);
    const std::vector<float> controlled = ReadBack<float>(draw(base, row, DXGI_FORMAT_R32G32_FLOAT).motion.Get(), 8);
    const std::vector<float> mutated = ReadBack<float>(draw(mutant, row, DXGI_FORMAT_R32G32_FLOAT).motion.Get(), 8);
    size_t written = 0, bit_equal = 0, near_expected = 0, zero = 0, base_off = 0, mutant_mirrored = 0, mutant_nonfinite = 0;
    size_t seen = 0, behind = 0, band = 0, seen_equal = 0, behind_zero = 0, behind_base_off = 0, behind_mutant_shown = 0;
    for (size_t pixel = 0; pixel < pixels; ++pixel) {
      const float mx = fixed[2 * pixel], my = fixed[2 * pixel + 1];
      const float bx = controlled[2 * pixel], by = controlled[2 * pixel + 1];
      const float ux = mutated[2 * pixel], uy = mutated[2 * pixel + 1];
      const bool same = bits(mx) == bits(bx) && bits(my) == bits(by);
      const bool fixed_zero = bits(mx) == 0 && bits(my) == 0;
      const bool off_screen = std::isfinite(bx) && std::isfinite(by) && std::max(std::fabs(bx), std::fabs(by)) >= 1e4f;
      const bool mutant_finite = std::isfinite(ux) && std::isfinite(uy);
      const bool mutant_nonzero = ux != 0.f || uy != 0.f;
      written += (mx != CLEAR && my != CLEAR && bx != CLEAR && ux != CLEAR) ? 1 : 0;
      bit_equal += same ? 1 : 0;
      zero += fixed_zero ? 1 : 0;
      base_off += off_screen ? 1 : 0;
      mutant_nonfinite += mutant_finite ? 0 : 1;
      if (std::isfinite(row.constant[3])) {
        const auto [ex, ey] = Expected(row, pixel);
        near_expected += (Within(mx, ex) && Within(my, ey)) ? 1 : 0;
        mutant_mirrored += (mutant_nonzero && Within(ux, ex) && Within(uy, ey)) ? 1 : 0;
      }
      switch (Side(row, pixel)) {
        case 1:
          ++seen;
          seen_equal += same ? 1 : 0;
          break;
        case -1:
          ++behind;
          behind_zero += fixed_zero ? 1 : 0;
          behind_base_off += off_screen ? 1 : 0;
          behind_mutant_shown += (mutant_finite && mutant_nonzero) ? 1 : 0;
          break;
        default:
          ++band;
          break;
      }
    }
    const std::string label = std::string("R-") + row.name;
    std::printf(" %s: written %.3f %%, bit-equal %.3f %%, near the CPU %.3f %%, exactly 0 %.3f %%, base off the screen %.3f %%, mutant "
                "mirrored %.3f %% non-finite %.3f %%\n",
                label.c_str(), Share(written, pixels), Share(bit_equal, pixels), Share(near_expected, pixels), Share(zero, pixels),
                Share(base_off, pixels), Share(mutant_mirrored, pixels), Share(mutant_nonfinite, pixels));
    Check(written == pixels, label + ": every pixel written");
    switch (row.name[0]) {
      case 'A':
        Check(bit_equal == pixels && near_expected == pixels, label + ": bit-equal to the base's and within the bar of the CPU's");
        break;
      case 'B':
        Check(zero == pixels, label + ": exactly 0 on every pixel");
        Check(Share(base_off, pixels) >= 99.0, label + " CONTROL base: off the screen on >= 99 %: fails");
        Check(Share(mutant_mirrored, pixels) >= 99.0, label + " CONTROL mutant: mirrored on >= 99 %: fails");
        break;
      case 'C':
        Check(zero == pixels, label + ": exactly 0 on every pixel");
        Check(Share(base_off, pixels) >= 99.0, label + " CONTROL base: off the screen on >= 99 %: fails");
        Check(Share(mutant_nonfinite, pixels) >= 99.0, label + " CONTROL mutant: non-finite on >= 99 %: fails");
        break;
      case 'D':
        Check(zero == pixels, label + ": exactly 0 on every pixel");
        break;
      default:
        std::printf("   seen %.2f %%, behind %.2f %%, band %.4f %%; seen bit-equal %.3f %%, behind exactly 0 %.3f %%, behind base off "
                    "the screen %.3f %%, behind mutant finite non-zero %.3f %%\n",
                    Share(seen, pixels), Share(behind, pixels), Share(band, pixels), Share(seen_equal, seen), Share(behind_zero, behind),
                    Share(behind_base_off, behind), Share(behind_mutant_shown, behind));
        Check(Share(seen, pixels) >= 20.0 && Share(behind, pixels) >= 20.0 && Share(band, pixels) < 1.0 && seen_equal == seen
                  && behind_zero == behind,
              label + ": each side >= 20 %, the band < 1 %, seen side bit-equal to the base's, behind side exactly 0");
        Check(Share(behind_base_off, behind) >= 99.0, label + " CONTROL base: off the screen on >= 99 % of the behind side: fails");
        Check(Share(behind_mutant_shown, behind) >= 99.0,
              label + " CONTROL mutant: finite and non-zero on >= 99 % of the behind side: fails");
        break;
    }
  }

  std::printf("Redraw smoke: motion_wind / motion_unit / motion_unit_recorded into R32G32_UINT, through aa_dlaa_prepare (t2)\n");
  for (const char* file : {"motion_wind.ps_5_0.hlsl", "motion_unit.ps_5_0.hlsl", "motion_unit_recorded.ps_5_0.hlsl"}) {
    const RedrawShader tree_shader = MakeRedrawShader(SourceText(tree_source, file), tree_source);
    const RedrawShader base_shader = MakeRedrawShader(SourceText(base_source, file), base_source);
    if (!tree_shader.shader || !base_shader.shader) {
      Check(false, std::string(file) + ": made");
      continue;
    }
    for (const Row& row : ROWS) {
      if (row.name[0] == 'D') continue;
      const Drawn fixed_drawn = draw(tree_shader, row, DXGI_FORMAT_R32G32_UINT);
      const Drawn base_drawn = draw(base_shader, row, DXGI_FORMAT_R32G32_UINT);
      const std::vector<uint32_t> fixed_texels = ReadBack<uint32_t>(fixed_drawn.motion.Get(), 8);
      const std::vector<uint32_t> base_texels = ReadBack<uint32_t>(base_drawn.motion.Get(), 8);
      const ComPtr<ID3D11ShaderResourceView> fixed_view = ShaderView(fixed_drawn.motion.Get());
      const ComPtr<ID3D11ShaderResourceView> base_view = ShaderView(base_drawn.motion.Get());
      size_t written = 0;
      for (size_t pixel = 0; pixel < pixels; ++pixel) {
        const uint32_t depth_bits = std::bit_cast<uint32_t>(SCENE_DEPTH);
        written += (fixed_texels[2 * pixel + 1] == depth_bits && base_texels[2 * pixel + 1] == depth_bits) ? 1 : 0;
      }
      const std::string name = std::string(file).substr(0, std::string(file).find('.')) + ", " + row.name;
      Check(written == pixels, "S3 " + name + ": every texel written (depth 0.5), tree and base");
      for (const bool trace : {false, true}) {
        const Prepared fixed = RunPrepare(prepare, {.scene_depth = scene_depth, .redrawn = fixed_view.Get()}, trace);
        const Prepared base = RunPrepare(prepare, {.scene_depth = scene_depth, .redrawn = base_view.Get()}, trace);
        size_t equal = 0, passed_through = 0, zero = 0, base_shown = 0, seen = 0, behind = 0, seen_equal = 0, behind_zero = 0,
               behind_base_shown = 0;
        for (size_t pixel = 0; pixel < pixels; ++pixel) {
          const uint16_t mx = fixed.motion[2 * pixel], my = fixed.motion[2 * pixel + 1];
          const uint16_t bx = base.motion[2 * pixel], by = base.motion[2 * pixel + 1];
          const uint32_t halves = fixed_texels[2 * pixel];
          const bool same = mx == bx && my == by;
          const bool fixed_zero = mx == 0 && my == 0;
          const bool base_nonzero = ((bx | by) & 0x7FFFu) != 0;
          equal += same ? 1 : 0;
          passed_through += (mx == (halves & 0xFFFFu) && my == (halves >> 16)) ? 1 : 0;
          zero += fixed_zero ? 1 : 0;
          base_shown += base_nonzero ? 1 : 0;
          const int side = Side(row, pixel);
          if (side == 1) {
            ++seen;
            seen_equal += same ? 1 : 0;
          } else if (side == -1) {
            ++behind;
            behind_zero += fixed_zero ? 1 : 0;
            behind_base_shown += base_nonzero ? 1 : 0;
          }
        }
        const std::string label = name + (trace ? ", trace binding" : ", DLAA binding");
        std::printf(" %s: bit-equal %.3f %%, the texel's halves %.3f %%, exactly 0 %.3f %%, base non-zero %.3f %%, census objects' "
                    "non-finite %u, non-finite at the guard %u\n",
                    label.c_str(), Share(equal, pixels), Share(passed_through, pixels), Share(zero, pixels), Share(base_shown, pixels),
                    fixed.census[3], fixed.census[4]);
        if (!trace) Check(fixed.census[3] == 0 && fixed.census[4] == 0, "S4 " + label + ": census objects' non-finite 0, at the guard 0");
        switch (row.name[0]) {
          case 'A':
            Check(equal == pixels && passed_through == pixels, "S3 " + label + ": bit-equal to the base's and to the texel's halves");
            break;
          case 'B':
          case 'C':
            Check(zero == pixels, "S3 " + label + ": exactly 0 on every pixel");
            Check(Share(base_shown, pixels) >= 99.0, "S3 " + label + " CONTROL: the base's non-zero on >= 99 %: fails");
            break;
          default:
            Check(seen_equal == seen && behind_zero == behind && seen > 0 && behind > 0,
                  "S3 " + label + ": seen side bit-equal to the base's, behind side exactly 0");
            Check(Share(behind_base_shown, behind) >= 99.0, "S3 " + label + " CONTROL: the base's non-zero on >= 99 % of the behind side");
            break;
        }
      }
    }
  }
}

// R-1973: aa_taa_resolve (and aa_taa_sharpen for the smoke) of a source, aa.hlsli's constants as reflected.
struct TaaShader {
  ComPtr<ID3D11ComputeShader> shader;
  UINT settings_size = 0, taa_size = 0;
  Variable metrics, view_projection, inverse_view_projection, previous_view_projection, projection_z, history_weight, reset,
      sharpening, jitter, object_motion;
};

// Every TAA shader strict (IEEE: each instruction `precise`): the rows hold two sources to the same bits, and a driver may
// fuse a mul and an add in the base, whose motion is not `precise`, that it must not fuse in this tree's (D3D11.3 functional
// spec 22.3.2; the RTX 5090 does: 48 % of T-A's pixels a last bit apart without it). A software device never fuses.
static TaaShader MakeTaaShader(const Source& source, const char* file) {
  const ComPtr<ID3DBlob> code = Compile(SourceText(source, file), "cs_5_0", &source, D3DCOMPILE_IEEE_STRICTNESS);
  if (!code) return {};
  const ComPtr<ID3D11ShaderReflection> reflection = Reflect(code.Get());
  if (!reflection) return {};
  const auto taa = [&](const char* name) { return FindVariable(reflection.Get(), "aa_taa", name); };
  TaaShader shader = {.settings_size = BufferSize(reflection.Get(), "aa_settings"),
                      .taa_size = BufferSize(reflection.Get(), "aa_taa"),
                      .metrics = FindVariable(reflection.Get(), "aa_settings", "g_aa_metrics"),
                      .view_projection = taa("g_taa_view_projection"),
                      .inverse_view_projection = taa("g_taa_inverse_view_projection"),
                      .previous_view_projection = taa("g_taa_previous_view_projection"),
                      .projection_z = taa("g_taa_projection_z"),
                      .history_weight = taa("g_taa_history_weight"),
                      .reset = taa("g_taa_reset"),
                      .sharpening = taa("g_taa_sharpening"),
                      .jitter = taa("g_taa_jitter"),
                      .object_motion = taa("g_taa_object_motion")};
  const std::array<const Variable*, 10> variables = {&shader.metrics, &shader.view_projection, &shader.inverse_view_projection,
                                                     &shader.previous_view_projection, &shader.projection_z, &shader.history_weight,
                                                     &shader.reset, &shader.sharpening, &shader.jitter, &shader.object_motion};
  const bool laid_out = shader.settings_size != 0 && shader.taa_size != 0
                        && std::ranges::none_of(variables, [](const Variable* variable) { return variable->offset == UINT_MAX; });
  if (!laid_out || FAILED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader.shader.GetAddressOf()))) {
    return {};
  }
  return shader;
}

// One frame's aa_taa constants (anti_aliasing.hpp TaaConstants with the add-on's defaults: history weight 0.9,
// sharpening 0.25; this frame's projection _m22 / _m32 of a near plane 0.1).
struct TaaFrame {
  Matrix view_projection = IDENTITY;
  Matrix inverse_view_projection = IDENTITY;
  Matrix previous_view_projection = IDENTITY;
  float reset = 0.f;
  std::array<float, 2> jitter = {0.25f, -0.25f};
  float object_motion = 0.f;
};

// `shader` over the screen with the views and unordered access views at slot 0 on (anti_aliasing.hpp's binding).
static void RunTaa(const TaaShader& shader, const TaaFrame& frame, const std::vector<ID3D11ShaderResourceView*>& views,
                   const std::vector<ID3D11UnorderedAccessView*>& uavs) {
  std::vector<uint8_t> settings(shader.settings_size, 0), taa(shader.taa_size, 0);
  const auto put = [](std::vector<uint8_t>* bytes, const Variable& variable, std::span<const float> values) {
    std::memcpy(bytes->data() + variable.offset, values.data(), values.size_bytes());
  };
  put(&settings, shader.metrics, std::array<float, 4>{1.f / W, 1.f / H, float(W), float(H)});
  WriteMatrix(&taa, shader.view_projection, frame.view_projection);
  WriteMatrix(&taa, shader.inverse_view_projection, frame.inverse_view_projection);
  WriteMatrix(&taa, shader.previous_view_projection, frame.previous_view_projection);
  put(&taa, shader.projection_z, std::array<float, 2>{1.0001f, -0.10001f});
  put(&taa, shader.history_weight, std::array<float, 1>{0.9f});
  put(&taa, shader.reset, std::array<float, 1>{frame.reset});
  put(&taa, shader.sharpening, std::array<float, 1>{0.25f});
  put(&taa, shader.jitter, frame.jitter);
  put(&taa, shader.object_motion, std::array<float, 1>{frame.object_motion});
  const std::array<ComPtr<ID3D11Buffer>, 2> constants = {Constants(settings), Constants(taa)};
  const std::array<ID3D11Buffer*, 2> buffers = {constants[0].Get(), constants[1].Get()};
  context->CSSetShader(shader.shader.Get(), nullptr, 0);
  context->CSSetConstantBuffers(0, UINT(buffers.size()), buffers.data());
  context->CSSetShaderResources(0, UINT(views.size()), views.data());
  context->CSSetUnorderedAccessViews(0, UINT(uavs.size()), uavs.data(), nullptr);
  context->Dispatch((W + 7) / 8, (H + 7) / 8, 1);
  context->ClearState();
}

// A W x H texture the shaders read and write (a view and an unordered access view), its texels `texels`.
struct Surface {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  ComPtr<ID3D11UnorderedAccessView> uav;
};

template <typename T>
static Surface MakeSurface(DXGI_FORMAT format, const std::vector<T>& texels) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels.data(), .SysMemPitch = UINT(texels.size() / H * sizeof(T))};
  Surface surface;
  device->CreateTexture2D(&desc, &data, surface.texture.GetAddressOf());
  device->CreateShaderResourceView(surface.texture.Get(), nullptr, surface.view.GetAddressOf());
  device->CreateUnorderedAccessView(surface.texture.Get(), nullptr, surface.uav.GetAddressOf());
  return surface;
}

// A pixel's noise in [0, 1): PCG's hash of the pixel and `seed`, 24 bits (exact in a float).
static float Noise(size_t pixel, uint32_t seed) {
  uint32_t state = uint32_t(pixel) * 747796405u + seed * 2891336453u + 2891336453u;
  uint32_t word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
  word = (word >> 22u) ^ word;
  return float(word >> 8) / 16777216.f;
}

// A TAA case: last frame's clip position of the pixel's point as a function of this frame's NDC (the CPU's sides and
// previous uv); `at_infinity`: this frame's inverse gives w 0 at the depth 0 (the point a direction), its cameras TAA_F's.
struct TaaCase {
  const char* name;
  Row previous;
  bool at_infinity = false;
};

// F: a camera whose inverse takes depth d to (x, y, 1, 10 d) (an infinite far plane at d 0), and last frame's the same
// turned 5 degrees about y: the direction (x, y, 1, 0) was at (x c + s, y, 0, c - x s) (TAA_CASES' F row).
constexpr float TURN_COS = 0.99619469809f, TURN_SIN = 0.08715574274f;
constexpr Matrix TAA_F_CAMERA = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 0, 1}, {0, 0, 0.1, 0}}};
constexpr Matrix TAA_F_INVERSE = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 0, 10}, {0, 0, 1, 0}}};
constexpr Matrix TAA_F_PREVIOUS = {{{TURN_COS, 0, 0, -TURN_SIN}, {0, 1, 0, 0}, {TURN_SIN, 0, 0, TURN_COS}, {0, 0, 0.1, 0}}};

const std::array<TaaCase, 6> TAA_CASES = {{
    {"T-A seen (w 1.5)", ROWS[0]},
    {"T-B behind (w -1)", ROWS[1]},
    {"T-C on the plane (w 0)", ROWS[2]},
    {"T-D not a number", ROWS[3]},
    {"T-E' crossing, mirrored on the screen (w 1.2 .. -0.8)", {"E'", {0.05, 0, 0, -1}, {0, 0.05, 0, 0}, {0.0005, -0.001, 0.5, 0.2}}},
    {"T-F at infinity (camera turned 5 degrees)",
     {"F", {TURN_COS, 0, 0, -TURN_SIN}, {0, 1, 0, 0}, {TURN_SIN, 0, 0, TURN_COS}}, true},
}};

static TaaFrame TaaCaseFrame(const TaaCase& taa_case, float reset) {
  if (taa_case.at_infinity) {
    return {.view_projection = TAA_F_CAMERA, .inverse_view_projection = TAA_F_INVERSE, .previous_view_projection = TAA_F_PREVIOUS,
            .reset = reset};
  }
  const Row& row = taa_case.previous;
  return {.previous_view_projection = {row.x_term, row.y_term, std::array<double, 4>{}, row.constant}, .reset = reset};
}

// The CPU's previous uv (last frame's xy / w: mirrored where w < 0) and whether it is on the screen.
static std::array<double, 2> PreviousUv(const Row& row, size_t pixel) {
  const auto [x, y] = Ndc(pixel);
  const std::array<double, 4> before = row.Previous(x, y);
  return {before[0] / before[3] * 0.5 + 0.5, 0.5 - before[1] / before[3] * 0.5};
}

static bool OnScreen(const std::array<double, 2>& uv) { return uv[0] >= 0.0 && uv[0] <= 1.0 && uv[1] >= 0.0 && uv[1] <= 1.0; }

// R-1973's value rows: one aa_taa_resolve dispatch per shader, its own floats (R32G32B32A32_FLOAT).
static void TaaRows(const TaaShader& tree, const TaaShader& ships, const TaaShader& base, const TaaShader& m1, const TaaShader& m2) {
  std::printf("TAA value rows: aa_taa_resolve's own floats, last frame's camera the case's (tree / base / M1 / M2 / no-history)\n");
  const size_t pixels = size_t{W} * H;
  std::vector<float> texels(pixels * 4);
  const auto fill = [&](const auto& colour) {
    for (size_t pixel = 0; pixel < pixels; ++pixel) {
      const std::array<float, 3> rgb = colour(pixel);
      std::copy(rgb.begin(), rgb.end(), texels.begin() + std::ptrdiff_t(4 * pixel));
      texels[4 * pixel + 3] = 1.f;
    }
    return MakeSurface(DXGI_FORMAT_R32G32B32A32_FLOAT, texels);
  };
  const Surface noise_current = fill([](size_t pixel) { return std::array<float, 3>{Noise(pixel, 0), Noise(pixel, 1), Noise(pixel, 2)}; });
  const Surface noise_history = fill([](size_t pixel) { return std::array<float, 3>{Noise(pixel, 3), Noise(pixel, 4), Noise(pixel, 5)}; });
  const Surface checker = fill([](size_t pixel) {
    const float grey = ((pixel % W + pixel / W) & 1) != 0 ? 1.f : 0.f;
    return std::array<float, 3>{grey, grey, grey};
  });
  const Surface ramp = fill([](size_t pixel) {
    const float u = (float(pixel % W) + 0.5f) / float(W);
    return std::array<float, 3>{u, u, u};
  });
  texels = std::vector<float>(pixels * 4, CLEAR);
  const Surface depth_half = MakeSurface(DXGI_FORMAT_R32_FLOAT, std::vector<float>(pixels, SCENE_DEPTH));
  const Surface depth_zero = MakeSurface(DXGI_FORMAT_R32_FLOAT, std::vector<float>(pixels, 0.f));
  const Surface previous_distance = MakeSurface(DXGI_FORMAT_R32_FLOAT, std::vector<float>(pixels, 1.5f));
  struct Output {
    std::vector<float> result;  // four per pixel
    std::vector<float> distance;
  };
  const auto run = [&](const TaaShader& shader, const TaaCase& taa_case, float reset, const Surface& current, const Surface& history) {
    const Surface result = MakeSurface(DXGI_FORMAT_R32G32B32A32_FLOAT, texels);
    const Surface distance = MakeSurface(DXGI_FORMAT_R32_FLOAT, std::vector<float>(pixels, CLEAR));
    const Surface& depth = taa_case.at_infinity ? depth_zero : depth_half;
    RunTaa(shader, TaaCaseFrame(taa_case, reset), {current.view.Get(), history.view.Get(), depth.view.Get(), previous_distance.view.Get()},
           {result.uav.Get(), distance.uav.Get()});
    return Output{.result = ReadBack<float>(result.texture.Get(), 16), .distance = ReadBack<float>(distance.texture.Get(), 4)};
  };
  const auto bits = [](float value) { return std::bit_cast<uint32_t>(value); };
  const auto same = [&](const std::vector<float>& a, const std::vector<float>& b, size_t pixel) {
    return std::equal(a.begin() + std::ptrdiff_t(4 * pixel), a.begin() + std::ptrdiff_t(4 * pixel + 4), b.begin() + std::ptrdiff_t(4 * pixel),
                      [&](float x, float y) { return bits(x) == bits(y); });
  };
  const auto finite = [](const std::vector<float>& a, size_t pixel) {
    return std::isfinite(a[4 * pixel]) && std::isfinite(a[4 * pixel + 1]) && std::isfinite(a[4 * pixel + 2]);
  };
  for (const TaaCase& taa_case : TAA_CASES) {
    const Output fixed = run(tree, taa_case, 0.f, noise_current, noise_history);
    const Output shipped = run(ships, taa_case, 0.f, noise_current, noise_history);
    const Output no_history = run(tree, taa_case, 1.f, noise_current, noise_history);
    const Output controlled = run(base, taa_case, 0.f, noise_current, noise_history);
    const Output first = run(m1, taa_case, 0.f, noise_current, noise_history);
    const Output second = run(m2, taa_case, 0.f, noise_current, noise_history);
    size_t written = 0, distance_equal = 0, equal = 0, empty = 0, fixed_finite = 0, used = 0, base_nonfinite = 0, m1_nonfinite = 0;
    size_t on_screen = 0, used_on_screen = 0, base_shown = 0, m1_shown = 0, m2_used = 0;
    size_t seen = 0, behind = 0, band = 0, behind_on_screen = 0, seen_equal = 0, behind_empty = 0;
    size_t beside = 0;
    for (size_t pixel = 0; pixel < pixels; ++pixel) {
      const bool is_equal = same(fixed.result, controlled.result, pixel);
      const bool is_empty = same(fixed.result, no_history.result, pixel);
      const bool screen = OnScreen(PreviousUv(taa_case.previous, pixel));
      written += (bits(fixed.result[4 * pixel + 3]) == bits(1.f) && fixed.distance[pixel] != CLEAR) ? 1 : 0;
      distance_equal += (bits(fixed.distance[pixel]) == bits(controlled.distance[pixel])) ? 1 : 0;
      beside += (std::ranges::all_of(std::views::iota(4 * pixel, (4 * pixel) + 4),
                                     [&](size_t at) { return std::abs(shipped.result[at] - fixed.result[at]) <= std::max(std::abs(fixed.result[at]), 0x1p-14f) * 0x1p-10f; })
                 && bits(shipped.distance[pixel]) == bits(fixed.distance[pixel]))
                  ? 1
                  : 0;
      equal += is_equal ? 1 : 0;
      empty += is_empty ? 1 : 0;
      fixed_finite += finite(fixed.result, pixel) ? 1 : 0;
      used += is_empty ? 0 : 1;
      base_nonfinite += finite(controlled.result, pixel) ? 0 : 1;
      m1_nonfinite += finite(first.result, pixel) ? 0 : 1;
      if (screen) {
        ++on_screen;
        used_on_screen += is_empty ? 0 : 1;
        base_shown += same(controlled.result, no_history.result, pixel) ? 0 : 1;
        m1_shown += same(first.result, no_history.result, pixel) ? 0 : 1;
        m2_used += same(second.result, no_history.result, pixel) ? 0 : 1;
      }
      switch (Side(taa_case.previous, pixel)) {
        case 1:
          ++seen;
          seen_equal += is_equal ? 1 : 0;
          break;
        case -1:
          ++behind;
          behind_empty += is_empty ? 1 : 0;
          behind_on_screen += screen ? 1 : 0;
          break;
        default:
          ++band;
          break;
      }
    }
    // E' and F: their CONTROL counts on the behind on-screen pixels / the on-screen pixels (the loop's on_screen ones).
    size_t behind_base_shown = 0, behind_m1_shown = 0;
    if (taa_case.previous.name[0] == 'E') {
      for (size_t pixel = 0; pixel < pixels; ++pixel) {
        if (Side(taa_case.previous, pixel) != -1 || !OnScreen(PreviousUv(taa_case.previous, pixel))) continue;
        behind_base_shown += same(controlled.result, no_history.result, pixel) ? 0 : 1;
        behind_m1_shown += same(first.result, no_history.result, pixel) ? 0 : 1;
      }
    }
    const std::string label = taa_case.name;
    std::printf(" %s: written %.3f %%, distance bit-equal %.3f %%, bit-equal to the base %.3f %%, to no-history %.3f %%, finite %.3f %%; "
                "on screen %.3f %%: history used %.3f %%, base shown %.3f %%, M1 shown %.3f %%, M2 used %.3f %%; base non-finite %.3f %%, "
                "M1 non-finite %.3f %%\n",
                label.c_str(), Share(written, pixels), Share(distance_equal, pixels), Share(equal, pixels), Share(empty, pixels),
                Share(fixed_finite, pixels), Share(on_screen, pixels), Share(used_on_screen, on_screen), Share(base_shown, on_screen),
                Share(m1_shown, on_screen), Share(m2_used, on_screen), Share(base_nonfinite, pixels), Share(m1_nonfinite, pixels));
    Check(written == pixels && distance_equal == pixels, label + ": every pixel written, the distance bit-equal to the base's");
    Check(beside == pixels, "S10 " + label + ": the shader that ships at most one step of a half from the one judged here (" + std::to_string(pixels - beside) + " are not)");
    switch (label[2]) {
      case 'A':
        Check(equal == pixels, label + ": bit-equal to the base on every pixel");
        Check(Share(used, pixels) >= 90.0, label + ": the history used (differs from no-history) on >= 90 %");
        break;
      case 'B':
        Check(empty == pixels, label + ": bit-equal to no-history on every pixel");
        Check(Share(base_shown, on_screen) >= 99.0, label + " CONTROL base: differs from no-history on >= 99 % of the on-screen pixels: fails");
        Check(Share(m1_shown, on_screen) >= 99.0, label + " CONTROL M1: differs from no-history on >= 99 % of the on-screen pixels: fails");
        break;
      case 'C':
        Check(empty == pixels, label + ": bit-equal to no-history on every pixel");
        Check(Share(base_nonfinite, pixels) >= 99.0, label + " CONTROL base: non-finite on >= 99 %: fails");
        Check(Share(m1_nonfinite, pixels) >= 99.0, label + " CONTROL M1: non-finite on >= 99 %: fails");
        break;
      case 'D':
        Check(empty == pixels, label + ": bit-equal to no-history on every pixel");
        break;
      case 'E':
        std::printf("   seen %.2f %%, behind %.2f %% (on screen %.2f %%), band %.4f %%; seen bit-equal to the base %.3f %%, behind "
                    "bit-equal to no-history %.3f %%, behind on screen: base shown %.3f %%, M1 shown %.3f %%\n",
                    Share(seen, pixels), Share(behind, pixels), Share(behind_on_screen, pixels), Share(band, pixels),
                    Share(seen_equal, seen), Share(behind_empty, behind), Share(behind_base_shown, behind_on_screen),
                    Share(behind_m1_shown, behind_on_screen));
        Check(Share(seen, pixels) >= 20.0 && Share(behind, pixels) >= 20.0 && Share(behind_on_screen, pixels) >= 20.0
                  && Share(band, pixels) < 1.0,
              label + ": each side >= 20 %, behind on screen >= 20 %, the band < 1 %");
        Check(seen_equal == seen && behind_empty == behind,
              label + ": seen side bit-equal to the base, behind side bit-equal to no-history");
        Check(Share(behind_base_shown, behind_on_screen) >= 99.0,
              label + " CONTROL base: differs from no-history on >= 99 % of the behind on-screen pixels: fails");
        Check(Share(behind_m1_shown, behind_on_screen) >= 99.0,
              label + " CONTROL M1: differs from no-history on >= 99 % of the behind on-screen pixels: fails");
        break;
      default:
        Check(fixed_finite == pixels && Share(used_on_screen, on_screen) >= 90.0,
              label + ": finite on every pixel, the history used on >= 90 % of the on-screen pixels");
        Check(Share(base_nonfinite, pixels) >= 99.0, label + " CONTROL base: non-finite on >= 99 %: fails");
        Check(Share(m2_used, on_screen) < 90.0, label + " CONTROL M2: the history used on < 90 % of the on-screen pixels: fails");
        break;
    }
  }

  std::printf("TAA ramp rows: a grey checkerboard, the history a grey ramp (its texel's u): the fetched u against the CPU's\n");
  for (const TaaCase& taa_case : {TAA_CASES[0], TAA_CASES[5]}) {
    const Output fixed = run(tree, taa_case, 0.f, checker, ramp);
    const Output no_history = run(tree, taa_case, 1.f, checker, ramp);
    // The weight: 0.9, halved where last frame's distance (1.5) is more than 5 % from the expected (before.w; F's 0.91
    // .. 1.09: halved; A's 1.5: not).
    const double weight = taa_case.at_infinity ? double(0.9f * 0.5f) : double(0.9f);
    size_t inside = 0, near_expected = 0;
    double worst = 0.0;
    for (size_t pixel = 0; pixel < pixels; ++pixel) {
      const std::array<double, 2> uv = PreviousUv(taa_case.previous, pixel);
      const double position = uv[0] * W - 0.5;
      if (uv[1] < 1e-4 || uv[1] > 1.0 - 1e-4 || position < 1.0 || position >= W - 3.0) continue;  // the 4 x 4 footprint inside
      ++inside;
      const double base_y = no_history.result[4 * pixel];
      const double fetched = base_y + (double(fixed.result[4 * pixel]) - base_y) / weight;
      const double error = std::fabs(fetched - uv[0]) * W;
      worst = std::max(worst, error);
      near_expected += (error <= 0.05) ? 1 : 0;
    }
    const std::string label = std::string(taa_case.name) + ", ramp";
    std::printf(" %s: inside %.3f %% of the pixels, within 0.05 px %.4f %%, worst %.5f px\n", label.c_str(), Share(inside, pixels),
                Share(near_expected, inside), worst);
    Check(inside > pixels / 2 && near_expected == inside, label + ": the fetched u within 0.05 px of the CPU's on every inside pixel");
  }
}

// S9: pixels of the frame that are no number.
static void TaaNotNumbers(const TaaShader& tree, const TaaShader& unguarded) {
  const size_t pixels = size_t{W} * H;
  constexpr size_t EACH = 997;
  constexpr int FRAMES = 8;
  const Surface depth = MakeSurface(DXGI_FORMAT_R32_FLOAT, std::vector<float>(pixels, SCENE_DEPTH));
  const Surface previous_distance = MakeSurface(DXGI_FORMAT_R32_FLOAT, std::vector<float>(pixels, 1.f));  // a still camera's w
  const std::vector<float> clear(pixels * 4, CLEAR);
  std::array<std::vector<float>, 2> results;
  const auto finite = [](const std::vector<float>& texels, size_t pixel) {
    return std::isfinite(texels[4 * pixel]) && std::isfinite(texels[4 * pixel + 1]) && std::isfinite(texels[4 * pixel + 2]);
  };
  std::array<Surface, 2> histories;
  size_t planted = 0;
  std::array<size_t, 2> bad = {};
  size_t tree_bad = 0;
  size_t apart = 0;
  for (int frame = 0; frame < FRAMES; ++frame) {
    std::vector<float> texels(pixels * 4, 1.f);
    for (size_t pixel = 0; pixel < pixels; ++pixel) {
      for (uint32_t channel = 0; channel < 3; ++channel) texels[4 * pixel + channel] = Noise(pixel, 40 + 3 * uint32_t(frame) + channel);
      if (frame == 0 && pixel % EACH == 0) {
        constexpr std::array<float, 3> BAD = {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()};
        texels[4 * pixel + (pixel / EACH) % 3] = BAD[(pixel / (3 * EACH)) % 3];
        ++planted;
      }
    }
    const Surface current = MakeSurface(DXGI_FORMAT_R32G32B32A32_FLOAT, texels);
    if (frame == 0) {
      histories.fill(current);
    }
    for (size_t index = 0; index < results.size(); ++index) {
      const Surface result = MakeSurface(DXGI_FORMAT_R32G32B32A32_FLOAT, clear);
      const Surface distance = MakeSurface(DXGI_FORMAT_R32_FLOAT, std::vector<float>(pixels, CLEAR));
      RunTaa(index == 0 ? tree : unguarded, {.reset = (frame == 0) ? 1.f : 0.f},
             {current.view.Get(), histories[index].view.Get(), depth.view.Get(), previous_distance.view.Get()}, {result.uav.Get(), distance.uav.Get()});
      results[index] = ReadBack<float>(result.texture.Get(), 16);
      histories[index] = result;
      bad[index] = 0;
      for (size_t pixel = 0; pixel < pixels; ++pixel) bad[index] += finite(results[index], pixel) ? 0 : 1;
    }
    tree_bad += bad[0];
    if (frame == 0) continue;
    for (size_t pixel = 0; pixel < pixels; ++pixel) {
      apart += (finite(results[1], pixel) && std::memcmp(&results[0][4 * pixel], &results[1][4 * pixel], 16) != 0) ? 1 : 0;
    }
  }
  std::printf("TAA, pixels that are no number: %zu of %zu in frame 1; after %d frames %zu here, %zu without the test\n", planted, pixels, FRAMES, bad[0], bad[1]);
  Check(planted > 1000 && tree_bad == 0, "S9: every result of eight frames finite (" + std::to_string(tree_bad) + " are not)");
  Check(apart == 0, "S9: the pixels such a value never reached are bit-equal to those without the test (" + std::to_string(apart) + " are not)");
  Check(bad[1] >= 10 * planted, "S9 CONTROL without the test: the bad pixels are ten times as many after eight frames: fails");
}

static uint16_t Half(float value) { return DirectX::PackedVector::XMConvertFloatToHalf(value); }

// R-1973's smoke: anti_aliasing.hpp's TAA (resolve, then sharpen) over three frames in its formats and bindings, TAA
// Motion Vectors on Objects on (the left third drawn by the game's draws: in-draw motion (3, -2) px at depth 0.5).
static void TaaSmoke(const TaaShader& tree, const TaaShader& base, const TaaShader& base_untested, const TaaShader& tree_sharpen,
                     const TaaShader& base_sharpen) {
  std::printf("TAA smoke: resolve + sharpen, 3 frames (reset, the case's last camera, a still camera), R16G16B16A16_FLOAT\n");
  const size_t pixels = size_t{W} * H;
  std::array<Surface, 3> currents;
  for (uint32_t frame = 0; frame < 3; ++frame) {
    std::vector<uint16_t> halves(pixels * 4);
    for (size_t pixel = 0; pixel < pixels; ++pixel) {
      for (uint32_t channel = 0; channel < 3; ++channel) {
        halves[4 * pixel + channel] = Half(Noise(pixel, 10 + 3 * frame + channel));
      }
      halves[4 * pixel + 3] = Half(1.f);
    }
    currents[frame] = MakeSurface(DXGI_FORMAT_R16G16B16A16_FLOAT, halves);
  }
  const auto object = [](size_t pixel) { return pixel % W < W / 3; };
  std::vector<uint16_t> drawn_halves(pixels * 2, 0);
  std::vector<float> drawn_depths(pixels, 0.f);
  for (size_t pixel = 0; pixel < pixels; ++pixel) {
    if (!object(pixel)) continue;
    drawn_halves[2 * pixel] = Half(3.f);
    drawn_halves[2 * pixel + 1] = Half(-2.f);
    drawn_depths[pixel] = SCENE_DEPTH;
  }
  const Surface drawn_motion = MakeSurface(DXGI_FORMAT_R16G16_FLOAT, drawn_halves);
  const Surface drawn_depth = MakeSurface(DXGI_FORMAT_R32_FLOAT, drawn_depths);
  const Surface redrawn = MakeSurface(DXGI_FORMAT_R32G32_UINT, std::vector<uint32_t>(pixels * 2, 0u));
  const Surface depth_half = MakeSurface(DXGI_FORMAT_R32_FLOAT, std::vector<float>(pixels, SCENE_DEPTH));
  const Surface depth_zero = MakeSurface(DXGI_FORMAT_R32_FLOAT, std::vector<float>(pixels, 0.f));
  const std::vector<uint16_t> zero_halves(pixels * 4, 0);
  const std::vector<float> zero_floats(pixels, 0.f);
  struct Chain {
    std::vector<uint16_t> resolved1, reset1, result1, resolved2, result2;  // four halves per pixel
  };
  const auto chain = [&](const TaaShader& resolve, const TaaShader& sharpen, const TaaCase& taa_case) {
    std::array<Surface, 2> histories = {MakeSurface(DXGI_FORMAT_R16G16B16A16_FLOAT, zero_halves),
                                        MakeSurface(DXGI_FORMAT_R16G16B16A16_FLOAT, zero_halves)};
    std::array<Surface, 2> distances = {MakeSurface(DXGI_FORMAT_R32_FLOAT, zero_floats), MakeSurface(DXGI_FORMAT_R32_FLOAT, zero_floats)};
    const Surface reference = MakeSurface(DXGI_FORMAT_R16G16B16A16_FLOAT, zero_halves);
    const Surface reference_distance = MakeSurface(DXGI_FORMAT_R32_FLOAT, zero_floats);
    const Surface result = MakeSurface(DXGI_FORMAT_R16G16B16A16_FLOAT, zero_halves);
    const Surface& depth = taa_case.at_infinity ? depth_zero : depth_half;
    constexpr std::array<std::array<float, 2>, 3> JITTERS = {{{0.25f, -0.25f}, {-0.25f, 0.25f}, {0.25f, 0.25f}}};
    const auto constants = [&](size_t frame, float reset) {
      TaaFrame frame_constants = TaaCaseFrame(taa_case, reset);
      if (frame != 1) {
        frame_constants.previous_view_projection = frame_constants.view_projection;  // a still camera
      }
      frame_constants.jitter = JITTERS[frame];
      frame_constants.object_motion = 1.f;
      return frame_constants;
    };
    const auto resolve_frame = [&](size_t frame, size_t last, const Surface& out, const Surface& out_distance, float reset) {
      RunTaa(resolve, constants(frame, reset),
             {currents[frame].view.Get(), histories[last].view.Get(), depth.view.Get(), distances[last].view.Get(), redrawn.view.Get(),
              drawn_motion.view.Get(), drawn_depth.view.Get()},
             {out.uav.Get(), out_distance.uav.Get()});
    };
    const auto sharpen_frame = [&](size_t frame, const Surface& resolved) {
      RunTaa(sharpen, constants(frame, 0.f), {resolved.view.Get()}, {result.uav.Get()});
    };
    Chain output;
    resolve_frame(0, 1, histories[0], distances[0], 1.f);
    sharpen_frame(0, histories[0]);
    resolve_frame(1, 0, histories[1], distances[1], 0.f);
    resolve_frame(1, 0, reference, reference_distance, 1.f);
    sharpen_frame(1, histories[1]);
    output.resolved1 = ReadBack<uint16_t>(histories[1].texture.Get(), 8);
    output.reset1 = ReadBack<uint16_t>(reference.texture.Get(), 8);
    output.result1 = ReadBack<uint16_t>(result.texture.Get(), 8);
    resolve_frame(2, 1, histories[0], distances[0], 0.f);
    sharpen_frame(2, histories[0]);
    output.resolved2 = ReadBack<uint16_t>(histories[0].texture.Get(), 8);
    output.result2 = ReadBack<uint16_t>(result.texture.Get(), 8);
    return output;
  };
  const auto same = [](const std::vector<uint16_t>& a, const std::vector<uint16_t>& b, size_t pixel) {
    return std::equal(a.begin() + std::ptrdiff_t(4 * pixel), a.begin() + std::ptrdiff_t(4 * pixel + 4), b.begin() + std::ptrdiff_t(4 * pixel));
  };
  const auto finite = [](const std::vector<uint16_t>& a, size_t pixel) {
    return std::all_of(a.begin() + std::ptrdiff_t(4 * pixel), a.begin() + std::ptrdiff_t(4 * pixel + 3),
                       [](uint16_t half) { return (half & 0x7C00u) != 0x7C00u; });
  };
  for (const TaaCase& taa_case : TAA_CASES) {
    const Chain fixed = chain(tree, tree_sharpen, taa_case);
    const Chain controlled = chain(base, base_sharpen, taa_case);
    const Chain untested = chain(base_untested, base_sharpen, taa_case);
    size_t written = 0, objects = 0, objects_equal = 0, objects_base = 0, seen = 0, seen_equal = 0, empty_cases = 0, empty = 0, cameras = 0, camera_finite = 0;
    size_t on_screen = 0, used_on_screen = 0, base_shown = 0, base_nonfinite = 0, finite_after = 0, base_nonfinite_after = 0;
    for (size_t pixel = 0; pixel < pixels; ++pixel) {
      written += (fixed.resolved1[4 * pixel + 3] == Half(1.f) && fixed.resolved2[4 * pixel + 3] == Half(1.f)) ? 1 : 0;
      finite_after += (finite(fixed.resolved2, pixel) && finite(fixed.result2, pixel) && finite(fixed.result1, pixel)) ? 1 : 0;
      if (object(pixel) && !taa_case.at_infinity) {
        ++objects;
        objects_equal += same(fixed.resolved1, untested.resolved1, pixel) ? 1 : 0;
        objects_base += same(controlled.resolved1, untested.resolved1, pixel) ? 0 : 1;
        continue;
      }
      ++cameras;
      camera_finite += finite(fixed.resolved1, pixel) ? 1 : 0;
      base_nonfinite += finite(controlled.resolved1, pixel) ? 0 : 1;
      base_nonfinite_after += finite(controlled.result2, pixel) ? 0 : 1;
      const bool is_empty = same(fixed.resolved1, fixed.reset1, pixel);
      if (OnScreen(PreviousUv(taa_case.previous, pixel))) {
        ++on_screen;
        used_on_screen += is_empty ? 0 : 1;
        base_shown += same(controlled.resolved1, fixed.reset1, pixel) ? 0 : 1;
      }
      if (taa_case.at_infinity) continue;
      const auto [x, y] = Ndc(pixel);
      const double previous_w = taa_case.previous.Previous(x, y)[3];
      if (previous_w > 1e-4) {
        ++seen;
        seen_equal += same(fixed.resolved1, controlled.resolved1, pixel) ? 1 : 0;
      } else if (!(previous_w > 0.0)) {
        ++empty_cases;
        empty += is_empty ? 1 : 0;
      }
    }
    const std::string label = std::string("S5/S6 ") + taa_case.name;
    std::printf(" %s: written %.3f %%; objects %.2f %% bit-equal to the base without its distance test %.3f %% (base differs %.3f %%); camera seen %.2f %% bit-equal %.3f %%, w <= 0 / NaN "
                "%.2f %% bit-equal to no-history %.3f %%, finite %.3f %%, on screen history used %.3f %%, base shown %.3f %%, base "
                "non-finite %.3f %%; frame 2 tree finite %.3f %%, base non-finite %.3f %% of the camera pixels\n",
                label.c_str(), Share(written, pixels), Share(objects, pixels), Share(objects_equal, objects), Share(objects_base, objects),
                Share(seen, pixels),
                Share(seen_equal, seen), Share(empty_cases, pixels), Share(empty, empty_cases), Share(camera_finite, cameras),
                Share(used_on_screen, on_screen), Share(base_shown, on_screen), Share(base_nonfinite, cameras), Share(finite_after, pixels),
                Share(base_nonfinite_after, cameras));
    Check(written == pixels && finite_after == pixels, label + ": every pixel written; S6 frame 2's history and both results finite");
    Check(objects_equal == objects, label + ": S5 object pixels bit-equal to the base without its distance test");
    // T-D: the base's test compares with a distance that is not a number, never true: its object pixels differ nowhere.
    const bool never_tested = std::isnan(taa_case.previous.constant[3]);
    Check(taa_case.at_infinity || (never_tested ? objects_base == 0 : Share(objects_base, objects) >= 99.0),
          label + (never_tested ? " CONTROL base: object pixels equal (its test never true)" : " CONTROL base: object pixels differ on >= 99 %"));
    Check(seen_equal == seen && empty == empty_cases,
          label + ": S5 camera seen side bit-equal to the base, w <= 0 / NaN bit-equal to the frame with no history");
    switch (taa_case.name[2]) {
      case 'B':
        Check(Share(base_shown, on_screen) >= 99.0, label + " CONTROL base: differs from no-history on >= 99 % of the camera on-screen pixels");
        break;
      case 'C':
      case 'D':
        Check(Share(base_nonfinite, cameras) >= 99.0 && Share(base_nonfinite_after, cameras) >= 99.0,
              label + " CONTROL base: frame 1 and frame 2's result non-finite on >= 99 % of the camera pixels");
        break;
      case 'F':
        Check(camera_finite == cameras && Share(used_on_screen, on_screen) >= 90.0,
              label + ": S5 finite, the history used on >= 90 % of the on-screen pixels");
        Check(Share(base_nonfinite, cameras) >= 99.0 && Share(base_nonfinite_after, cameras) >= 99.0,
              label + " CONTROL base: frame 1 and frame 2's result non-finite on >= 99 % of the camera pixels");
        break;
      default:
        break;
    }
  }
}

// The word's readers: S7 and S8 (`*_before`: with the line before 12-20).
static void WordRows(const TaaShader& taa, const TaaShader& taa_base, const TaaShader& taa_base_untested, const TaaShader& taa_before, const Prepare& prepare,
                     const Prepare& prepare_before, ID3D11ShaderResourceView* scene_depth) {
  std::printf("The word's rows: quarters known / standing / not known in the draw / not known drawn again\n");
  const size_t pixels = size_t{W} * H;
  constexpr std::array<float, 2> OBJECT = {3.f, -2.f};
  const TaaCase& seen = TAA_CASES[0];  // last frame's w 1.5: the camera's motion not 0
  const auto quarter = [](size_t pixel) { return (pixel % W) * 4 / W; };
  const auto targets = [&](bool standing_known) {
    std::vector<uint16_t> motion(pixels * 2, 0);
    std::vector<float> depth(pixels, 0.f);
    std::vector<uint32_t> texels(pixels * 2, 0u);
    for (size_t pixel = 0; pixel < pixels; ++pixel) {
      const size_t part = quarter(pixel);
      const std::array<uint16_t, 2> halves = {Half(OBJECT[0]), Half(OBJECT[1])};
      if (part == 0 || part == 2) {
        std::ranges::copy(halves, motion.begin() + std::ptrdiff_t(2 * pixel));
        depth[pixel] = (part == 0 ? SCENE_DEPTH : -SCENE_DEPTH);
      } else if (part == 3) {
        texels[2 * pixel] = uint32_t{halves[0]} | (uint32_t{halves[1]} << 16);
        texels[2 * pixel + 1] = std::bit_cast<uint32_t>(-SCENE_DEPTH);
      } else if (standing_known) {
        // The camera's own motion, to where the pixel was.
        const std::array<double, 2> uv = PreviousUv(seen.previous, pixel);
        motion[2 * pixel] = Half(float(uv[0] * W - (double(pixel % W) + 0.5)));
        motion[2 * pixel + 1] = Half(float(uv[1] * H - (double(pixel / W) + 0.5)));
        depth[pixel] = SCENE_DEPTH;
      }
    }
    return std::array<Surface, 3>{MakeSurface(DXGI_FORMAT_R32G32_UINT, texels), MakeSurface(DXGI_FORMAT_R16G16_FLOAT, motion), MakeSurface(DXGI_FORMAT_R32_FLOAT, depth)};
  };
  const std::array<Surface, 3> words = targets(false);
  const std::array<Surface, 3> words_before = targets(true);
  const auto noise = [&](uint32_t seed) {
    std::vector<float> texels(pixels * 4, 1.f);
    for (size_t pixel = 0; pixel < pixels; ++pixel) {
      for (uint32_t channel = 0; channel < 3; ++channel) texels[4 * pixel + channel] = Noise(pixel, seed + channel);
    }
    return MakeSurface(DXGI_FORMAT_R32G32B32A32_FLOAT, texels);
  };
  const Surface current = noise(20);
  const Surface history = noise(23);
  const Surface passer_distance = MakeSurface(DXGI_FORMAT_R32_FLOAT, std::vector<float>(pixels, 0.4f));
  const auto resolve = [&](const TaaShader& shader, const std::array<Surface, 3>& object) {
    const Surface result = MakeSurface(DXGI_FORMAT_R32G32B32A32_FLOAT, std::vector<float>(pixels * 4, CLEAR));
    const Surface distance = MakeSurface(DXGI_FORMAT_R32_FLOAT, std::vector<float>(pixels, CLEAR));
    TaaFrame frame = TaaCaseFrame(seen, 0.f);
    frame.object_motion = 1.f;
    RunTaa(shader, frame, {current.view.Get(), history.view.Get(), scene_depth, passer_distance.view.Get(), object[0].view.Get(), object[1].view.Get(), object[2].view.Get()},
           {result.uav.Get(), distance.uav.Get()});
    return ReadBack<uint32_t>(result.texture.Get(), 16);
  };
  // The share of a quarter's pixels where `a` and `b` (`values` a pixel) are the same bits; `with_past`: of those whose past
  // lies on the screen.
  const auto same_share = [&](const auto& a, const auto& b, size_t values, size_t part, bool with_past = false) {
    size_t all = 0, same = 0;
    for (size_t pixel = 0; pixel < pixels; ++pixel) {
      if (quarter(pixel) != part) continue;
      if (with_past && !std::ranges::all_of(PreviousUv(seen.previous, pixel), [](double uv) { return uv >= 0.0 && uv <= 1.0; })) continue;
      ++all;
      same += std::equal(a.begin() + std::ptrdiff_t(values * pixel), a.begin() + std::ptrdiff_t(values * (pixel + 1)), b.begin() + std::ptrdiff_t(values * pixel)) ? 1 : 0;
    }
    return Share(same, all);
  };
  {
    const auto tree = resolve(taa, words);
    const auto base = resolve(taa_base, words);
    const auto untested = resolve(taa_base_untested, words);
    const auto line_before = resolve(taa_before, words);
    const auto standing_before = resolve(taa, words_before);
    std::printf(" S7: bit-equal to the base: standing %.3f %%, not known %.3f %% / %.3f %%; known to the base untested %.3f %%; the line before 12-20: not known "
                "%.3f %% / %.3f %%; a standing object known: %.3f %%\n",
                same_share(tree, base, 4, 1), same_share(tree, base, 4, 2), same_share(tree, base, 4, 3), same_share(tree, untested, 4, 0),
                same_share(line_before, base, 4, 2), same_share(line_before, base, 4, 3), same_share(standing_before, base, 4, 1, true));
    Check(same_share(tree, base, 4, 1) == 100.0, "S7 a standing object uncovered by a passer: bit-equal to the base on every pixel");
    Check(same_share(tree, base, 4, 2) == 100.0 && same_share(tree, base, 4, 3) == 100.0, "S7 objects not known uncovered by a passer: bit-equal to the base on every pixel");
    Check(same_share(tree, untested, 4, 0) == 100.0, "S7 a known mover: bit-equal to the base without its distance test on every pixel");
    Check(same_share(line_before, base, 4, 2) <= 1.0 && same_share(line_before, base, 4, 3) <= 1.0, "S7 CONTROL the line before 12-20: not known differs from the base on >= 99 %: fails");
    Check(same_share(standing_before, base, 4, 1, true) <= 1.0, "S7 CONTROL a standing object's motion known: differs from the base on >= 99 % of those with a past: fails");
  }
  for (const bool trace : {false, true}) {
    const Row& row = seen.previous;
    const Matrix camera = {row.x_term, row.y_term, std::array<double, 4>{}, row.constant};
    const PrepareInputs inputs = {.scene_depth = scene_depth, .redrawn = words[0].view.Get(), .drawn_motion = words[1].view.Get(), .drawn_depth = words[2].view.Get(), .previous_camera = camera};
    const auto tree = RunPrepare(prepare, inputs, trace).motion;
    const auto before = RunPrepare(prepare_before, inputs, trace).motion;
    const auto camera_alone = RunPrepare(prepare, {.scene_depth = scene_depth, .previous_camera = camera}, trace).motion;
    size_t known = 0, known_right = 0;
    for (size_t pixel = 0; pixel < pixels; ++pixel) {
      if (quarter(pixel) != 0) continue;
      ++known;
      known_right += (tree[2 * pixel] == Half(OBJECT[0]) && tree[2 * pixel + 1] == Half(OBJECT[1])) ? 1 : 0;
    }
    const std::string label = std::string("S8 aa_dlaa_prepare") + (trace ? ", trace binding" : ", DLAA binding");
    std::printf(" %s: known the drawn halves %.3f %%; the camera's: standing %.3f %%, not known %.3f %% / %.3f %%; the line before 12-20: %.3f %% / %.3f %%\n", label.c_str(),
                Share(known_right, known), same_share(tree, camera_alone, 2, 1), same_share(tree, camera_alone, 2, 2), same_share(tree, camera_alone, 2, 3),
                same_share(before, camera_alone, 2, 2), same_share(before, camera_alone, 2, 3));
    Check(known_right == known && same_share(tree, camera_alone, 2, 1) == 100.0 && same_share(tree, camera_alone, 2, 2) == 100.0 && same_share(tree, camera_alone, 2, 3) == 100.0,
          label + ": known the object's own, standing and not known the camera's, bit for bit");
    Check(same_share(before, camera_alone, 2, 2) <= 1.0 && same_share(before, camera_alone, 2, 3) <= 1.0, label + " CONTROL the line before 12-20: not known differs on >= 99 %: fails");
  }
}

int main(int argc, char** argv) {
  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
  if (!adapter || FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION,
                                           device.GetAddressOf(), nullptr, context.GetAddressOf()))) {
    std::printf("FAIL no device\n");
    return 2;
  }
  if (argc < 4) {
    std::printf("FAIL usage: tests.exe <twattila folder> <base twattila folder> <TAA base twattila folder> <folder with .cso> [...]\n");
    return 2;
  }
  const Source tree_source = {.folder = argv[1]};
  const Source base_source = {.folder = argv[2]};
  const Source taa_base_source = {.folder = argv[3]};
  const Source mutant_source = Mutant(base_source);
  // This tree's aa_taa_resolve without its tests for what is no number, which would hide what the mutants make: a pixel read, the result, and
  // the box, whose max drops a NaN: it lets one through here (S9's CONTROL is that alone).
  constexpr std::string_view BOX = "const float3 clipped = min(high, max(low, (largest > 1.f) ? centre + offset / largest : history));";
  const std::string untested_tree = ReplaceOnce(ReplaceOnce(SourceText(tree_source, "aa_taa_resolve.cs_5_0.hlsl"), "if (!all(isfinite(rgb))) rgb = 0.f;", ""),
                                                "all(isfinite(result)) ? result : own", "result");
  const std::string unguarded_text = ReplaceOnce(untested_tree, BOX,
                                                 "const float3 unclipped = (largest > 1.f) ? centre + offset / largest : history;\n"
                                                 "  const float3 clipped = any(isnan(unclipped)) ? unclipped : min(high, max(low, unclipped));");
  // Bare: the box and the store as the base has them too. R-1973's mutants are its: M1 last frame's w unguarded again, M2 the inverse's w unguarded.
  const std::string bare_text = ReplaceOnce(ReplaceOnce(untested_tree, BOX, "const float3 clipped = (largest > 1.f) ? centre + offset / largest : history;"),
                                            "NearestHalf(float4(result, current.a))", "float4(result, current.a)");
  const auto taa_of = [&](const std::string& text) {
    return text.empty() ? TaaShader{} : MakeTaaShader({.folder = tree_source.folder, .replaced = {{"aa_taa_resolve.cs_5_0.hlsl", text}}},
                                                      "aa_taa_resolve.cs_5_0.hlsl");
  };
  const auto taa_mutant = [&](std::string_view from, std::string_view to) { return taa_of(ReplaceOnce(bare_text, from, to)); };
  const TaaShader taa_tree = MakeTaaShader(tree_source, "aa_taa_resolve.cs_5_0.hlsl");
  const TaaShader taa_base = MakeTaaShader(taa_base_source, "aa_taa_resolve.cs_5_0.hlsl");
  const std::string untested_text = ReplaceOnce(SourceText(taa_base_source, "aa_taa_resolve.cs_5_0.hlsl"),
                                                "  if (abs(previous_distance - expected) > 0.049998403f * expected) weight *= 0.5f;", "");
  const TaaShader taa_base_untested =
      untested_text.empty() ? TaaShader{}
                            : MakeTaaShader({.folder = taa_base_source.folder, .replaced = {{"aa_taa_resolve.cs_5_0.hlsl", untested_text}}},
                                            "aa_taa_resolve.cs_5_0.hlsl");
  const TaaShader taa_m1 = taa_mutant("  if (before.w > 0.f) motion = ", "  motion = ");
  const TaaShader taa_m2 = taa_mutant("if (world.w != 0.f) world /= world.w;", "world /= world.w;");
  const TaaShader taa_unguarded = taa_of(unguarded_text);
  const TaaShader taa_bare = taa_of(bare_text);
  const TaaShader taa_before = taa_mutant("nearest_depth, object_motion) == MOTION_KNOWN;", "nearest_depth, object_motion) != MOTION_NONE;");
  const TaaShader sharpen_tree = MakeTaaShader(tree_source, "aa_taa_sharpen.cs_5_0.hlsl");
  const TaaShader sharpen_base = MakeTaaShader(taa_base_source, "aa_taa_sharpen.cs_5_0.hlsl");
  if (!taa_tree.shader || !taa_bare.shader || !taa_base.shader || !taa_base_untested.shader || !taa_m1.shader || !taa_m2.shader || !taa_unguarded.shader || !taa_before.shader || !sharpen_tree.shader || !sharpen_base.shader) {
    std::printf("FAIL the TAA shaders not made (resolve tree %d, base %d, M1 %d, M2 %d; sharpen tree %d, base %d)\n", taa_tree.shader != nullptr,
                taa_base.shader != nullptr, taa_m1.shader != nullptr, taa_m2.shader != nullptr, sharpen_tree.shader != nullptr,
                sharpen_base.shader != nullptr);
    return 2;
  }
  const Prepare tree = MakePrepare(tree_source);
  const Prepare base = MakePrepare(base_source);
  const Prepare mutant = mutant_source.folder.empty() ? Prepare{} : MakePrepare(mutant_source);
  const std::string prepare_before_text = ReplaceOnce(SourceText(tree_source, "aa_dlaa_prepare.cs_5_0.hlsl"), "depth, object_motion) == MOTION_KNOWN)",
                                                      "depth, object_motion) != MOTION_NONE)");
  const Prepare prepare_before =
      prepare_before_text.empty() ? Prepare{} : MakePrepare({.folder = tree_source.folder, .replaced = {{"aa_dlaa_prepare.cs_5_0.hlsl", prepare_before_text}}});
  if (!tree.shader || !base.shader || !mutant.shader || !prepare_before.shader) {
    std::printf("FAIL aa_dlaa_prepare not made (tree %d, base %d, mutant %d: its replacements found once each %d)\n", tree.shader != nullptr,
                base.shader != nullptr, mutant.shader != nullptr, !mutant_source.folder.empty());
    return 2;
  }
  const std::vector<float> depth_texels(size_t{W} * H, SCENE_DEPTH);
  const D3D11_TEXTURE2D_DESC depth_desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT,
                                           .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA depth_data = {.pSysMem = depth_texels.data(), .SysMemPitch = W * 4};
  ComPtr<ID3D11Texture2D> scene_depth;
  device->CreateTexture2D(&depth_desc, &depth_data, scene_depth.GetAddressOf());
  const ComPtr<ID3D11ShaderResourceView> scene_depth_view = ShaderView(scene_depth.Get());
  std::vector<std::filesystem::path> folders;
  for (int index = 4; index < argc; ++index) folders.emplace_back(argv[index]);
  // RENODX_TW_TEST_PARTS=<digits>: those parts alone (0 the byte gate), a small run.
  char parts[16] = {};
  const bool chosen = GetEnvironmentVariableA("RENODX_TW_TEST_PARTS", parts, sizeof(parts)) != 0;
  if (chosen) renodx_test::PartNames(parts, {"0", "1", "2", "3", "4", "5", "6"});
  const auto part = [&](char digit, const auto& run) {
    if (chosen && std::string_view(parts).find(digit) == std::string_view::npos) return;
    const auto from = std::chrono::steady_clock::now();
    run();
    std::printf("part %c: %.1f s, private memory now %.2f GB, peak %.2f GB\n", digit,
                std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count(), tw_test::PrivateGb(false), tw_test::PrivateGb(true));
  };
  part('0', [&] { ByteGate(folders); });
  part('1', [&] {
    ValueRows("ps_4_0", "vs_4_0", tree);
    ValueRows("ps_4_1", "vs_4_1", tree);
    ValueRows("ps_5_0", "vs_5_0", tree);
  });
  part('2', [&] { CameraRows(tree, base, mutant, scene_depth_view.Get()); });
  part('3', [&] { RedrawRows(tree_source, base_source, mutant_source, tree, scene_depth_view.Get()); });
  part('4', [&] {
    TaaRows(taa_bare, taa_tree, taa_base, taa_m1, taa_m2);
    TaaNotNumbers(taa_tree, taa_unguarded);
  });
  part('5', [&] { TaaSmoke(taa_bare, taa_base, taa_base_untested, sharpen_tree, sharpen_base); });
  part('6', [&] { WordRows(taa_bare, taa_base, taa_base_untested, taa_before, tree, prepare_before, scene_depth_view.Get()); });
  std::printf("peak private %.2f GB\n", tw_test::PrivateGb(true));
  if (chosen) std::printf("parts %s alone: ", parts);
  std::printf("%s: %d failures\n",
              failures == 0 ? "MOTION GUARD PASS (R-1965 in-draw, R-1969 camera + redraw, R-1973 TAA: this tree every bar, every CONTROL fails)"
                            : "MOTION GUARD FAIL",
              failures);
  return failures == 0 ? 0 : 1;
}
