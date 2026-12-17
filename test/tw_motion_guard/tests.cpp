// The twattila add-on's motion where last frame's clip w <= 0, on every path: R-1965 the in-draw path, R-1969 the camera
// and redraw paths. WARP (tw_device.hpp: WARP = the gate) and the CPU.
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
//   G4 AddVelocityTarget and AddPreviousPosition (WH3) give the base's bytes on every .cso.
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
// tests.exe <twattila folder> <base twattila folder> <folder with .cso> [...]: the byte gate over those folders, then the
// value rows and smokes; exit 0 only when this tree passes every bar and every CONTROL fails as required.
#include <windows.h>
#include <d3d11.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <limits>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "src/games/twattila/dxbc.hpp"
#include "dxbc_base.hpp"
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

static std::vector<uint8_t> ReadFile(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

static uint32_t ReadWord(std::span<const uint8_t> code, size_t at) {
  uint32_t value = 0;
  std::memcpy(&value, code.data() + at, 4);
  return value;
}

// G2 for one patched pair; the failure's reason, empty when it holds.
static std::string CompareMotionPatch(std::span<const uint8_t> base, std::span<const uint8_t> patched, uint32_t motion_register) {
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
  for (size_t k = 2; k + 8 <= tokens.size(); ++k) {
    const std::array<uint32_t, 8> expected = OldAdd(tokens[k + 4]);
    if (std::equal(expected.begin(), expected.end(), tokens.begin() + static_cast<std::ptrdiff_t>(k))) {
      ++found;
      at = k;
    }
  }
  if (found != 1) return "base add found " + std::to_string(found) + " times";
  std::vector<uint32_t> expected(tokens.begin(), tokens.begin() + static_cast<std::ptrdiff_t>(at));
  const std::array<uint32_t, 22> guard = NewGuard(tokens[at + 4], motion_register + 1);
  expected.insert(expected.end(), guard.begin(), guard.end());
  expected.insert(expected.end(), tokens.begin() + static_cast<std::ptrdiff_t>(at + 8), tokens.end());
  expected[1] += 14;
  return (expected == new_program.tokens) ? std::string() : std::string("program tokens");
}

static void ByteGate(const std::vector<std::filesystem::path>& folders) {
  std::printf("Byte gate (G1-G4)\n");
  size_t files = 0, pairs = 0, disassembled = 0, other_patched = 0;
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
        if (const std::string reason = CompareMotionPatch(base, patched, motion_register); !reason.empty()) {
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
        ComPtr<ID3D11PixelShader> shader;
        if (FAILED(device->CreatePixelShader(patched.data(), patched.size(), nullptr, shader.GetAddressOf()))) {
          fail(entry.path(), "G3 CreatePixelShader refused it");
        }
        ++disassembled;
      }
      const std::vector<uint8_t> velocity_base = twattila::dxbc_base::AddVelocityTarget(code);
      const std::vector<uint8_t> velocity = twattila::dxbc::AddVelocityTarget(code);
      const std::vector<uint8_t> previous_base = twattila::dxbc_base::AddPreviousPosition(code);
      const std::vector<uint8_t> previous = twattila::dxbc::AddPreviousPosition(code);
      if (velocity != velocity_base) fail(entry.path(), "G4 AddVelocityTarget");
      if (previous != previous_base) fail(entry.path(), "G4 AddPreviousPosition");
      other_patched += (velocity.empty() ? 0 : 1) + (previous.empty() ? 0 : 1);
    }
  }
  std::printf("  %zu .cso, %zu patched (shader, register) pairs, %zu disassembled and created, %zu WH3 patches compared\n", files,
              pairs, disassembled, other_patched);
  Check(gate_failures == 0 && files > 0 && pairs > 0 && other_patched > 0,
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

// `text` compiled as `target` (entry main, optimization level 3); `source`: where its includes resolve (none: no includes).
static ComPtr<ID3DBlob> Compile(std::string_view text, const char* target, const Source* source = nullptr) {
  FolderInclude includes(source);
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(text.data(), text.size(), target, nullptr, source != nullptr ? &includes : nullptr, "main", target,
                        D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(), errors.GetAddressOf()))) {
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
                                 FindVariable(reflection.Get(), "aa_taa", "g_taa_previous_view_projection")}};
  const bool laid_out = prepare.settings_size != 0 && prepare.taa_size != 0 && prepare.metrics != UINT_MAX
                        && std::ranges::none_of(prepare.cameras, [](const Variable& camera) { return camera.offset == UINT_MAX; });
  if (!laid_out || FAILED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, prepare.shader.GetAddressOf()))) {
    return {};
  }
  return prepare;
}

using Matrix = std::array<std::array<double, 4>, 4>;  // [row][column] of the HLSL matrix, mul(float4 point, m)
constexpr Matrix IDENTITY = {{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}}};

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
    for (size_t row = 0; row < 4; ++row) {
      for (size_t column = 0; column < 4; ++column) {
        const size_t element = prepare.cameras[camera].column_major ? (column * 4 + row) : (row * 4 + column);
        const float value = float((*matrices[camera])[row][column]);
        std::memcpy(taa.data() + prepare.cameras[camera].offset + element * 4, &value, 4);
      }
    }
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

int main(int argc, char** argv) {
  // WARP: the gate (tw_device.hpp, ATN 12-04: WARP = the gate, the GPU a smoke bar), no GPU lock.
  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter(true);
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
  if (!adapter || FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION,
                                           device.GetAddressOf(), nullptr, context.GetAddressOf()))) {
    std::printf("FAIL no WARP device\n");
    return 2;
  }
  if (argc < 3) {
    std::printf("FAIL usage: tests.exe <twattila folder> <base twattila folder> <folder with .cso> [...]\n");
    return 2;
  }
  const Source tree_source = {.folder = argv[1]};
  const Source base_source = {.folder = argv[2]};
  const Source mutant_source = Mutant(base_source);
  const Prepare tree = MakePrepare(tree_source);
  const Prepare base = MakePrepare(base_source);
  const Prepare mutant = mutant_source.folder.empty() ? Prepare{} : MakePrepare(mutant_source);
  if (!tree.shader || !base.shader || !mutant.shader) {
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
  for (int index = 3; index < argc; ++index) folders.emplace_back(argv[index]);
  ByteGate(folders);
  ValueRows("ps_4_0", "vs_4_0", tree);
  ValueRows("ps_4_1", "vs_4_1", tree);
  ValueRows("ps_5_0", "vs_5_0", tree);
  CameraRows(tree, base, mutant, scene_depth_view.Get());
  RedrawRows(tree_source, base_source, mutant_source, tree, scene_depth_view.Get());
  std::printf("peak private %.2f GB\n", tw_test::PrivateGb(true));
  std::printf("%s: %d failures\n", failures == 0 ? "MOTION GUARD PASS (R-1965 in-draw, R-1969 camera + redraw: this tree every bar, every CONTROL fails)"
                                                 : "MOTION GUARD FAIL",
              failures);
  return failures == 0 ? 0 : 1;
}
