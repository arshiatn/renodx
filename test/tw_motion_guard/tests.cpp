// R-1965: the in-draw object motion's guard on last frame's clip w (src/games/twattila/dxbc.hpp AddMotionTargets), on
// WARP (tw_device.hpp: WARP = the gate) and on the CPU. This tree's patcher against the base's (run.ps1 copies the base's
// dxbc.hpp into namespace twattila::dxbc_base: the CONTROL, its unguarded `div` by last frame's w).
// Official form: where last frame's clip w <= 0 the motion is 0 (DLSS SR guide 310.6.0 3.6.1.1's resolve shader, `if
// (PrevClipPos.w > 0)`; RTXDI FullSample, RTXPT 1.9.0 and Donut GetMotionVector: `return 0`).
// Bars, set before any data:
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
// tests.exe <twattila folder> <folder with .cso> [...]: the byte gate over those folders, then the value rows and the
// smoke; exit 0 only when this tree passes every bar and the base CONTROL fails rows B, C, E (and S1 B, E) as required.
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
#include <filesystem>
#include <fstream>
#include <functional>
#include <span>
#include <string>
#include <vector>

#include "src/games/twattila/dxbc.hpp"
#include "dxbc_base.hpp"
#include "../tw_device.hpp"

using Microsoft::WRL::ComPtr;

constexpr UINT W = 3840, H = 2160;
constexpr uint32_t MOTION_REGISTER = 2;  // the test pixel shader's inputs: SV_Position v0, TEXCOORD0 v1
constexpr float CLEAR = 1234.5f;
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

static ComPtr<ID3DBlob> Compile(const char* source, const char* target) {
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source, std::strlen(source), target, nullptr, nullptr, "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                        code.GetAddressOf(), errors.GetAddressOf()))) {
    std::printf("  compile %s failed: %s\n", target, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
    return nullptr;
  }
  return code;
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

struct Vertex {
  std::array<float, 4> current;
  std::array<float, 4> previous;
};

// Last frame's clip position as a linear function of this frame's NDC (one draw's, constant this-frame w: the
// interpolation is screen-linear, so the CPU evaluates it at each pixel centre).
using Previous = std::function<std::array<double, 4>(double x, double y)>;

struct Drawn {
  ComPtr<ID3D11Texture2D> motion;
  ComPtr<ID3D11Texture2D> depth;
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

// One row's draw into a motion target of `motion_format` and an R32_FLOAT depth target (both readable as views).
static Drawn Draw(ID3D11VertexShader* vertex_shader, ID3D11InputLayout* layout, ID3D11PixelShader* pixel_shader, const Previous& previous,
                  DXGI_FORMAT motion_format) {
  constexpr std::array<std::array<double, 2>, 3> CORNERS = {{{-1.0, -1.0}, {-1.0, 3.0}, {3.0, -1.0}}};
  constexpr double NOW_W = 2.0;
  std::array<Vertex, 3> vertices = {};
  for (size_t index = 0; index < 3; ++index) {
    const auto [x, y] = CORNERS[index];
    const std::array<double, 4> before = previous(x, y);
    vertices[index] = {.current = {float(x * NOW_W), float(y * NOW_W), float(0.5 * NOW_W), float(NOW_W)},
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
  ComPtr<ID3D11Texture2D> colour, motion, depth;
  ComPtr<ID3D11RenderTargetView> colour_view, motion_view, depth_view;
  target(DXGI_FORMAT_R8G8B8A8_UNORM, &colour, &colour_view);
  target(motion_format, &motion, &motion_view);
  target(DXGI_FORMAT_R32_FLOAT, &depth, &depth_view);
  constexpr float CLEARED[4] = {CLEAR, CLEAR, CLEAR, CLEAR};
  context->ClearRenderTargetView(motion_view.Get(), CLEARED);
  context->ClearRenderTargetView(depth_view.Get(), CLEARED);
  std::array<ID3D11RenderTargetView*, 8> views = {colour_view.Get()};
  views[twattila::dxbc::MOTION_TARGET] = motion_view.Get();
  views[twattila::dxbc::MOTION_DEPTH_TARGET] = depth_view.Get();
  context->OMSetRenderTargets(8, views.data(), nullptr);
  const D3D11_RASTERIZER_DESC rasterizer_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  ComPtr<ID3D11RasterizerState> rasterizer;
  device->CreateRasterizerState(&rasterizer_desc, rasterizer.GetAddressOf());
  context->RSSetState(rasterizer.Get());
  const D3D11_VIEWPORT viewport = {.Width = float(W), .Height = float(H), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  constexpr UINT STRIDE = sizeof(Vertex);
  constexpr UINT OFFSET = 0;
  context->IASetVertexBuffers(0, 1, buffer.GetAddressOf(), &STRIDE, &OFFSET);
  context->IASetInputLayout(layout);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(vertex_shader, nullptr, 0);
  context->PSSetShader(pixel_shader, nullptr, 0);
  context->Draw(3, 0);
  context->ClearState();
  return {.motion = motion, .depth = depth};
}

// aa_dlaa_prepare (the tree's file) and its constants' layout.
struct Prepare {
  ComPtr<ID3D11ComputeShader> shader;
  UINT settings_size = 0, taa_size = 0, metrics = UINT_MAX;
  std::array<UINT, 3> cameras = {UINT_MAX, UINT_MAX, UINT_MAX};
};
static Prepare prepare;

static bool MakePrepare(const std::filesystem::path& folder) {
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompileFromFile((folder / "aa_dlaa_prepare.cs_5_0.hlsl").c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, "main",
                                "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(), errors.GetAddressOf()))) {
    std::printf("  aa_dlaa_prepare not compiled: %s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
    return false;
  }
  if (FAILED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, prepare.shader.GetAddressOf()))) return false;
  ComPtr<ID3D11ShaderReflection> reflection;
  if (FAILED(D3DReflect(code->GetBufferPointer(), code->GetBufferSize(), IID_PPV_ARGS(reflection.GetAddressOf())))) return false;
  for (const std::string name : {"aa_settings", "aa_taa"}) {
    D3D11_SHADER_BUFFER_DESC desc = {};
    ID3D11ShaderReflectionConstantBuffer* buffer = reflection->GetConstantBufferByName(name.c_str());
    if (FAILED(buffer->GetDesc(&desc))) return false;
    if (name == "aa_settings") {
      prepare.settings_size = desc.Size;
    } else {
      prepare.taa_size = desc.Size;
    }
    for (UINT index = 0; index < desc.Variables; ++index) {
      D3D11_SHADER_VARIABLE_DESC variable = {};
      buffer->GetVariableByIndex(index)->GetDesc(&variable);
      const std::string variable_name = variable.Name;
      if (variable_name == "g_aa_metrics") prepare.metrics = variable.StartOffset;
      if (variable_name == "g_taa_view_projection") prepare.cameras[0] = variable.StartOffset;
      if (variable_name == "g_taa_inverse_view_projection") prepare.cameras[1] = variable.StartOffset;
      if (variable_name == "g_taa_previous_view_projection") prepare.cameras[2] = variable.StartOffset;
    }
  }
  return prepare.metrics != UINT_MAX && std::ranges::none_of(prepare.cameras, [](UINT offset) { return offset == UINT_MAX; });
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

struct Prepared {
  std::vector<uint16_t> motion;  // the bridge's halves, two per pixel
  uint32_t objects_non_finite = 0;  // the census' bytes 12 (the DLAA binding; the trace's has no census)
};

// aa_dlaa_prepare on `drawn` with the DLAA pass's binding (u0-u3) or the trace's (`trace`: u2 alone).
static Prepared RunPrepare(const Drawn& drawn, bool trace) {
  std::vector<uint8_t> settings(prepare.settings_size, 0), taa(prepare.taa_size, 0);
  const std::array<float, 4> metrics = {1.f / W, 1.f / H, float(W), float(H)};
  std::memcpy(settings.data() + prepare.metrics, metrics.data(), sizeof(metrics));
  constexpr std::array<float, 16> IDENTITY = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  for (const UINT offset : prepare.cameras) std::memcpy(taa.data() + offset, IDENTITY.data(), sizeof(IDENTITY));
  const std::array<ComPtr<ID3D11Buffer>, 2> constants = {Constants(settings), Constants(taa)};
  ComPtr<ID3D11ShaderResourceView> motion_view, depth_view;
  device->CreateShaderResourceView(drawn.motion.Get(), nullptr, motion_view.GetAddressOf());
  device->CreateShaderResourceView(drawn.depth.Get(), nullptr, depth_view.GetAddressOf());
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
  const std::array<ID3D11ShaderResourceView*, 5> views = {nullptr, depth_view.Get(), nullptr, motion_view.Get(), depth_view.Get()};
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
    std::memcpy(&prepared.objects_non_finite, static_cast<const uint8_t*>(mapped.pData) + 12, 4);
    context->Unmap(staging.Get(), 0);
  }
  return prepared;
}

static double Share(size_t count, size_t total) { return total == 0 ? 0.0 : 100.0 * double(count) / double(total); }

static void ValueRows(const char* pixel_target, const char* vertex_target) {
  std::printf("Values, %s (patched at MOTION register %u)\n", pixel_target, MOTION_REGISTER);
  const ComPtr<ID3DBlob> vertex_code = Compile(VERTEX_SOURCE, vertex_target);
  const ComPtr<ID3DBlob> pixel_code = Compile(PIXEL_SOURCE, pixel_target);
  if (!vertex_code || !pixel_code) {
    Check(false, "test shaders compiled");
    return;
  }
  const std::span<const uint8_t> game(static_cast<const uint8_t*>(pixel_code->GetBufferPointer()), pixel_code->GetBufferSize());
  const std::vector<uint8_t> new_code = twattila::dxbc::AddMotionTargets(game, MOTION_REGISTER);
  const std::vector<uint8_t> base_code = twattila::dxbc_base::AddMotionTargets(game, MOTION_REGISTER);
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11InputLayout> layout;
  ComPtr<ID3D11PixelShader> new_shader, base_shader;
  constexpr std::array<D3D11_INPUT_ELEMENT_DESC, 2> ELEMENTS = {{
      {"CURRENT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"PREVIOUS", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0},
  }};
  const bool made = !new_code.empty() && !base_code.empty()
                    && SUCCEEDED(device->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr,
                                                            vertex_shader.GetAddressOf()))
                    && SUCCEEDED(device->CreateInputLayout(ELEMENTS.data(), UINT(ELEMENTS.size()), vertex_code->GetBufferPointer(),
                                                           vertex_code->GetBufferSize(), layout.GetAddressOf()))
                    && SUCCEEDED(device->CreatePixelShader(new_code.data(), new_code.size(), nullptr, new_shader.GetAddressOf()))
                    && SUCCEEDED(device->CreatePixelShader(base_code.data(), base_code.size(), nullptr, base_shader.GetAddressOf()));
  if (!made) {
    Check(false, "both patched pixel shaders made");
    return;
  }
  const auto ndc = [](size_t pixel) {
    return std::array<double, 2>{(double(pixel % W) + 0.5) / W * 2.0 - 1.0, 1.0 - (double(pixel / W) + 0.5) / H * 2.0};
  };
  const auto expected = [&](const Previous& previous, size_t pixel) {
    const auto [x, y] = ndc(pixel);
    const std::array<double, 4> before = previous(x, y);
    return std::array<double, 2>{(before[0] / before[3] - x) * 0.5 * W, (before[1] / before[3] - y) * -0.5 * H};
  };
  const auto within = [](float value, double expected_value) {
    return std::isfinite(value) && std::fabs(double(value) - expected_value) <= std::max(0.02, 1e-3 * std::fabs(expected_value));
  };
  const auto bits = [](float value) { return std::bit_cast<uint32_t>(value); };
  const size_t pixels = size_t{W} * H;
  struct Row {
    const char* name;
    Previous previous;
  };
  const std::array<Row, 5> rows = {{
      {"A seen (w 1.5)", [](double x, double y) { return std::array<double, 4>{(x + 0.01) * 1.5, (y - 0.02) * 1.5, 0.75, 1.5}; }},
      {"B behind (w -1)", [](double x, double y) { return std::array<double, 4>{x + 0.01, y - 0.02, 0.5, -1.0}; }},
      {"C on the plane (w 0)", [](double x, double y) { return std::array<double, 4>{x + 0.01, y - 0.02, 0.5, 0.0}; }},
      {"D not a number", [](double x, double y) { return std::array<double, 4>{x + 0.01, y - 0.02, 0.5, std::nan("")}; }},
      {"E crossing (w 0.7 .. -0.3)", [](double x, double y) { return std::array<double, 4>{x + 0.01, y - 0.02, 0.5, 0.2 - 0.5 * x}; }},
  }};
  struct Output {
    std::vector<float> motion;  // two per pixel
    std::vector<float> depth;
  };
  const auto draw = [&](ID3D11PixelShader* pixel_shader, const Previous& previous) {
    const Drawn drawn = Draw(vertex_shader.Get(), layout.Get(), pixel_shader, previous, DXGI_FORMAT_R32G32_FLOAT);
    return Output{.motion = ReadBack<float>(drawn.motion.Get(), 8), .depth = ReadBack<float>(drawn.depth.Get(), 4)};
  };
  for (const Row& row : rows) {
    const Output fixed = draw(new_shader.Get(), row.previous);
    const Output base = draw(base_shader.Get(), row.previous);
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
      if (std::isfinite(row.previous(0.0, 0.0)[3])) {
        const auto [ex, ey] = expected(row.previous, pixel);
        near_expected += (within(mx, ex) && within(my, ey)) ? 1 : 0;
        base_near += (within(bx, ex) && within(by, ey)) ? 1 : 0;
      }
      const auto [x, y] = ndc(pixel);
      const double previous_w = row.previous(x, y)[3];
      if (previous_w > 1e-4) {
        ++seen;
        seen_equal += (bits(mx) == bits(bx) && bits(my) == bits(by)) ? 1 : 0;
      } else if (previous_w < -1e-4) {
        ++behind;
        behind_zero += (bits(mx) == 0 && bits(my) == 0) ? 1 : 0;
        behind_base_shown += (finite && nonzero) ? 1 : 0;
      } else {
        ++band;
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
  for (const Row& row : rows) {
    if (row.name[0] == 'D') continue;
    const Drawn fixed_drawn = Draw(vertex_shader.Get(), layout.Get(), new_shader.Get(), row.previous, DXGI_FORMAT_R16G16_FLOAT);
    const Drawn base_drawn = Draw(vertex_shader.Get(), layout.Get(), base_shader.Get(), row.previous, DXGI_FORMAT_R16G16_FLOAT);
    const std::vector<uint16_t> drawn_halves = ReadBack<uint16_t>(fixed_drawn.motion.Get(), 4);
    for (const bool trace : {false, true}) {
      const Prepared fixed = RunPrepare(fixed_drawn, trace);
      const Prepared base = RunPrepare(base_drawn, trace);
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
        const auto [x, y] = ndc(pixel);
        const double previous_w = row.previous(x, y)[3];
        if (previous_w > 1e-4) {
          ++seen;
          seen_equal += same ? 1 : 0;
        } else if (previous_w < -1e-4) {
          ++behind;
          behind_zero += fixed_zero ? 1 : 0;
          behind_base_shown += base_nonzero ? 1 : 0;
        }
      }
      const std::string label = std::string(row.name) + (trace ? ", trace binding" : ", DLAA binding");
      std::printf(" %s: bit-equal %.3f %%, the drawn halves %.3f %%, exactly 0 %.3f %%, base exactly 0 %.3f %% non-zero %.3f %%, census "
                  "objects' non-finite %u (base %u)\n",
                  label.c_str(), Share(equal, pixels), Share(passed_through, pixels), Share(zero, pixels), Share(base_zero, pixels),
                  Share(base_shown, pixels), fixed.objects_non_finite, base.objects_non_finite);
      if (!trace) Check(fixed.objects_non_finite == 0, "S2 " + label + ": census objects' non-finite 0");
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

int main(int argc, char** argv) {
  // WARP: the gate (tw_device.hpp, ATN 12-04: WARP = the gate, the GPU a smoke bar), no GPU lock.
  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter(true);
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
  if (!adapter || FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION,
                                           device.GetAddressOf(), nullptr, context.GetAddressOf()))) {
    std::printf("FAIL no WARP device\n");
    return 2;
  }
  if (argc < 2 || !MakePrepare(argv[1])) {
    std::printf("FAIL aa_dlaa_prepare not made from <twattila folder>\n");
    return 2;
  }
  std::vector<std::filesystem::path> folders;
  for (int index = 2; index < argc; ++index) folders.emplace_back(argv[index]);
  ByteGate(folders);
  ValueRows("ps_4_0", "vs_4_0");
  ValueRows("ps_4_1", "vs_4_1");
  ValueRows("ps_5_0", "vs_5_0");
  std::printf("peak private %.2f GB\n", tw_test::PrivateGb(true));
  std::printf("%s: %d failures\n", failures == 0 ? "R1965 MOTION GUARD PASS (this tree every bar, the base CONTROL fails B, C, E)"
                                                 : "R1965 MOTION GUARD FAIL",
              failures);
  return failures == 0 ? 0 : 1;
}
