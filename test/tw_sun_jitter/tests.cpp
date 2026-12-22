// The sun disc's vertex shader 0x72799792 (sun.hlsl vs30_main) projects with sun_VS's own matrices, so the main camera's
// jitter never reaches it (R-2044 / R-2219). The replacement (src/games/twattila/shaders/sun00_0x72799792.vs_4_0.hlsl) adds
// the jitter at b9 (anti_aliasing.hpp OnSunDiscDraw: 2 x the frame's jitter / the main view's viewport, clip x / y per w) x w.
// On the graphics card. S0-S3 are the 12-18 review's test (tools\tw\warp_tests\attila\sun_jitter_1218), its bars unchanged; the slot
// is b9 now (object_motion.hpp has b11), the sizes 4K; S4 is new (12-22).
// Bars (written before any data; never loosened):
//   S0 slot: no Attila pack vertex shader (dump_shader_twattila_pack\cso\*.vs_*) binds a constant buffer at b9.
//   S0 CONTROL: the same reflection says no pack vertex shader binds b0 (must fail: the game's VS read b0).
//   S1 jitter 0 (b9 zeros): the replacement's outputs (SV_Position, TEXCOORD0; stream output) equal the game's on every
//      vertex (float ==).
//   S2 (audit bar) over 8 Halton phases (2, 3; the add-on's, phase 1-8) at a 3840 x 2160 render size: the replacement's
//      clip position minus the game's equals jitter_clip x w within 1e-4 px (x and y, pixels = clip / w x size / 2);
//      z, w and TEXCOORD0 equal the game's.
//   S2 CONTROL: the game's bytes with the same b9 bound: apart (must fail S2).
//   S3 (the check's S7: the tie to JitterCamera) over the same 8 phases x 4 projections x 64 vertices, at the render
//      sizes 3840 x 2160 (100%) and 2560 x 1440 (67% of a 3840 x 2160 display). Reference: the GAME's bytes, b9 zeros,
//      with sun_VS's g_projection jittered as JitterCamera jitters the camera's projection registers (anti_aliasing.hpp:
//      jitter_x = 2 x jitter / reg(VIEWPORT, 0) with the camera's VIEWPORT register at the render size;
//      reg(PROJECTION, 2) += jitter_x; reg(PROJECTION + 1, 2) += jitter_y; the sun's g_projection has the camera's
//      register layout, c4..c7 = its columns, so reg(PROJECTION, 2) is c4.z = _m20). Ours: the replacement, sun_VS
//      unedited, b9 = OnSunDiscDraw's value at the bound viewport (0, 0, the render size). Bar: |ours - reference| in
//      NDC x the render size / 2 <= 1e-4 px (x and y); z, w and TEXCOORD0 equal (float ==).
//   S3 CONTROL A: the game's bytes, sun_VS unedited, b9 = OnSunDiscDraw's value (the game ignores b9): must fail S3.
//   S3 CONTROL B (sign): ours with b9 = -OnSunDiscDraw's value: must fail S3.
//   S3 CONTROL C (units, at 2560 x 1440 only): ours with b9 from the display's size (3840 x 2160): must fail S3.
//   S3 PIN: anti_aliasing.hpp and the shader hold the lines this test types (JitterCamera's jitter_x / jitter_y and its
//      two projection edits, OnSunDiscDraw's jitter_clip, SUN_JITTER_SLOT = 9, the shader's register(b9) and its add);
//      a change to any of them fails the pin and asks for this test again.
//   S3 PIN CONTROL: a sign-flipped JitterCamera line is not in anti_aliasing.hpp (must fail the pin).
//   S4 OnSunDiscDraw on the card's immediate context: b9 holds 2 x the frame's jitter / the render size in the main view before
//      the scene's end; zeros after it, in a view with another viewport and with no viewport bound; nothing without the buffer.
// Vertices: 64 points, v0.xy in [-1, 1], 4 constant sets (the sun's view-space place in front of the camera, its scale,
// a 16:9 perspective projection at several fields of view).
// tests.exe <the repository's root> <the game's dumped csos folder>. A root without the replacement (the code from before the
// fix; built with -DTEST_OLD_CODE): the game's own bytes stand for it, and S2, S3, S4 and the pins must fail.
#include <windows.h>

#include <d3d11.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <random>
#include <string>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/anti_aliasing.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;

extern "C" __declspec(dllexport) const char* const NAME = "Sun jitter test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;
static constexpr UINT VERTEX_COUNT = 64;
static constexpr float WIDTH = 3840.f, HEIGHT = 2160.f;
static int failures = 0;

static std::vector<uint8_t> Load(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

static void Bar(const char* what, bool ok, bool must_fail = false) {
  std::printf("  %s: %s\n", what, must_fail ? (ok ? "A CONTROL PASSED" : "fails as it must") : (ok ? "ok" : "FAIL"));
  failures += (ok != must_fail) ? 0 : 1;
}

static ComPtr<ID3D11Buffer> Constants(const std::vector<float>& values) {
  std::vector<float> padded((values.size() + 3) / 4 * 4, 0.f);
  std::memcpy(padded.data(), values.data(), values.size() * 4);
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(padded.size() * 4), .Usage = D3D11_USAGE_DEFAULT,
                                  .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA init = {.pSysMem = padded.data()};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, &init, &buffer);
  return buffer;
}

static float Halton(uint32_t index, uint32_t base) {
  float result = 0.f, fraction = 1.f;
  while (index > 0) {
    fraction /= static_cast<float>(base);
    result += fraction * static_cast<float>(index % base);
    index /= base;
  }
  return result;
}

// The vertex shader `code`'s outputs (SV_Position xyzw, TEXCOORD0 xy) for `vertices` with sun_VS = `sun` and b9 = `jitter`.
static std::vector<float> Run(const std::vector<uint8_t>& code, const std::vector<float>& vertices, const std::vector<float>& sun,
                              const std::array<float, 4>& jitter) {
  ComPtr<ID3D11VertexShader> shader;
  device->CreateVertexShader(code.data(), code.size(), nullptr, &shader);
  const D3D11_SO_DECLARATION_ENTRY entries[2] = {{.SemanticName = "SV_Position", .ComponentCount = 4},
                                                 {.SemanticName = "TEXCOORD", .ComponentCount = 2}};
  const UINT stride = 24;
  ComPtr<ID3D11GeometryShader> stream;
  if (FAILED(device->CreateGeometryShaderWithStreamOutput(code.data(), code.size(), entries, 2, &stride, 1, D3D11_SO_NO_RASTERIZED_STREAM,
                                                          nullptr, &stream))) {
    std::printf("  stream output not made\n");
    std::exit(1);
  }
  const D3D11_INPUT_ELEMENT_DESC layout_desc[2] = {
      {.SemanticName = "POSITION", .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .AlignedByteOffset = 0},
      {.SemanticName = "TEXCOORD", .Format = DXGI_FORMAT_R32G32_FLOAT, .AlignedByteOffset = 16}};
  ComPtr<ID3D11InputLayout> layout;
  device->CreateInputLayout(layout_desc, 2, code.data(), code.size(), &layout);
  const D3D11_BUFFER_DESC vertex_desc = {.ByteWidth = static_cast<UINT>(vertices.size() * 4), .Usage = D3D11_USAGE_DEFAULT,
                                         .BindFlags = D3D11_BIND_VERTEX_BUFFER};
  const D3D11_SUBRESOURCE_DATA vertex_init = {.pSysMem = vertices.data()};
  ComPtr<ID3D11Buffer> vertex_buffer;
  device->CreateBuffer(&vertex_desc, &vertex_init, &vertex_buffer);
  const D3D11_BUFFER_DESC out_desc = {.ByteWidth = VERTEX_COUNT * stride, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_STREAM_OUTPUT};
  ComPtr<ID3D11Buffer> out, staging;
  device->CreateBuffer(&out_desc, nullptr, &out);
  const D3D11_BUFFER_DESC staging_desc = {.ByteWidth = VERTEX_COUNT * stride, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  device->CreateBuffer(&staging_desc, nullptr, &staging);
  const auto sun_buffer = Constants(sun);
  const auto jitter_buffer = Constants({jitter[0], jitter[1], jitter[2], jitter[3]});
  const UINT vertex_stride = 24, offset = 0;
  context->IASetInputLayout(layout.Get());
  context->IASetVertexBuffers(0, 1, vertex_buffer.GetAddressOf(), &vertex_stride, &offset);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
  context->VSSetShader(shader.Get(), nullptr, 0);
  context->VSSetConstantBuffers(0, 1, sun_buffer.GetAddressOf());
  context->VSSetConstantBuffers(9, 1, jitter_buffer.GetAddressOf());
  context->GSSetShader(stream.Get(), nullptr, 0);
  context->SOSetTargets(1, out.GetAddressOf(), &offset);
  context->Draw(VERTEX_COUNT, 0);
  context->CopyResource(staging.Get(), out.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) std::exit(1);
  std::vector<float> result(VERTEX_COUNT * 6);
  std::memcpy(result.data(), mapped.pData, result.size() * 4);
  context->Unmap(staging.Get(), 0);
  context->ClearState();
  return result;
}

int main(int argc, char** argv) {
  if (argc < 3) {
    std::printf("tests.exe <repository root> <csos folder>\n");
    return 1;
  }
  const std::string tree = std::string(argv[1]) + "/src/games/twattila/";
  const std::string PACK = std::string(argv[2]) + "/";
  const std::string REPLACEMENT = tree + "shaders/sun00_0x72799792.vs_4_0.hlsl";
  const std::string AA_HEADER = tree + "anti_aliasing.hpp";
  // S0: the slot.
  size_t vertex_shaders = 0, at_b9 = 0, at_b0 = 0;
  for (const auto& entry : std::filesystem::directory_iterator(PACK)) {
    const auto name = entry.path().filename().string();
    if (entry.path().extension() != ".cso" || name.find(".vs_") == std::string::npos) continue;
    const auto code = Load(entry.path().string());
    ComPtr<ID3D11ShaderReflection> reflection;
    if (FAILED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&reflection)))) {
      std::printf("  %s: not reflected\n", name.c_str());
      ++failures;
      continue;
    }
    ++vertex_shaders;
    D3D11_SHADER_DESC desc = {};
    reflection->GetDesc(&desc);
    bool b9 = false, b0 = false;
    for (UINT index = 0; index < desc.BoundResources; ++index) {
      D3D11_SHADER_INPUT_BIND_DESC bind = {};
      reflection->GetResourceBindingDesc(index, &bind);
      if (bind.Type != D3D_SIT_CBUFFER) continue;
      b9 = b9 || (bind.BindPoint <= 9 && 9 < bind.BindPoint + bind.BindCount);
      b0 = b0 || bind.BindPoint == 0;
    }
    if (b9) std::printf("  %s binds b9\n", name.c_str());
    at_b9 += b9 ? 1 : 0;
    at_b0 += b0 ? 1 : 0;
  }
  std::printf("pack: %zu vertex shaders, %zu at b9, %zu at b0\n", vertex_shaders, at_b9, at_b0);
  Bar("S0 no pack vertex shader at b9", vertex_shaders > 0 && at_b9 == 0);
  Bar("S0 CONTROL no pack vertex shader at b0", at_b0 == 0, true);

  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  if (!adapter || FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) return 1;
  const auto game = Load(PACK + "0x72799792.vs_4_0.cso");
  ComPtr<ID3DBlob> blob, errors;
  const bool replaced = std::filesystem::exists(REPLACEMENT);
  if (game.empty() || (replaced && FAILED(D3DCompileFromFile(std::filesystem::path(REPLACEMENT).wstring().c_str(), nullptr, nullptr, "main", "vs_4_0", 0, 0,
                                                &blob, &errors)))) {
    std::printf("replacement not compiled: %s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "(no game shader?)");
    return 1;
  }
  const std::vector<uint8_t> ours =
      !replaced ? game
                : std::vector<uint8_t>(static_cast<const uint8_t*>(blob->GetBufferPointer()),
                                       static_cast<const uint8_t*>(blob->GetBufferPointer()) + blob->GetBufferSize());
  std::printf("replacement: %s, %zu bytes\n", replaced ? "compiled here" : "none: the game's own bytes are drawn", ours.size());
  if (ours.empty()) return 1;

  std::mt19937 rng(1218);
  std::uniform_real_distribution<float> unit(-1.f, 1.f);
  std::vector<float> vertices(VERTEX_COUNT * 6);
  for (UINT point = 0; point < VERTEX_COUNT; ++point) {
    vertices[point * 6 + 0] = unit(rng);
    vertices[point * 6 + 1] = unit(rng);
    vertices[point * 6 + 2] = unit(rng);
    vertices[point * 6 + 3] = 1.f;
    vertices[point * 6 + 4] = 0.5f + 0.5f * unit(rng);
    vertices[point * 6 + 5] = 0.5f + 0.5f * unit(rng);
  }
  // sun_VS: g_world_view (registers c0-c3: columns; .w the sun's view-space place), g_projection (c4-c7), g_sun_scale (c8).
  std::vector<std::vector<float>> suns;
  for (int set = 0; set < 4; ++set) {
    const float fov = 0.6f + 0.25f * static_cast<float>(set);
    const float y_scale = 1.f / std::tan(fov * 0.5f), x_scale = y_scale * HEIGHT / WIDTH;
    const float near_plane = 0.5f, far_plane = 20000.f + 5000.f * static_cast<float>(set);
    const float z_scale = far_plane / (far_plane - near_plane);
    const std::array<float, 3> place = {400.f * unit(rng), 200.f * unit(rng), 1500.f + 300.f * static_cast<float>(set)};
    suns.push_back({1.f, 0.f, 0.f, place[0], 0.f, 1.f, 0.f, place[1], 0.f, 0.f, 1.f, place[2], 0.f, 0.f, 0.f, 1.f,
                    x_scale, 0.f, 0.f, 0.f, 0.f, y_scale, 0.f, 0.f, 0.f, 0.f, z_scale, -near_plane * z_scale, 0.f, 0.f, 1.f, 0.f,
                    40.f + 10.f * static_cast<float>(set)});
  }

  bool equal_at_zero = true;
  for (const auto& sun : suns) {
    const auto a = Run(game, vertices, sun, {});
    const auto b = Run(ours, vertices, sun, {});
    for (size_t index = 0; index < a.size(); ++index) equal_at_zero = equal_at_zero && a[index] == b[index];
  }
  Bar("S1 jitter 0: the replacement's outputs equal the game's", equal_at_zero);

  const auto phases = [&](const std::vector<uint8_t>& code, const char* what, bool must_fail) {
    double largest = 0.0;
    bool others_equal = true;
    for (uint32_t phase = 1; phase <= 8; ++phase) {
      const std::array<float, 2> jitter = {Halton(phase, 2) - 0.5f, Halton(phase, 3) - 0.5f};
      const std::array<float, 4> jitter_clip = {2.f * jitter[0] / WIDTH, 2.f * jitter[1] / HEIGHT, 0.f, 0.f};
      for (const auto& sun : suns) {
        const auto a = Run(game, vertices, sun, {});
        const auto b = Run(code, vertices, sun, jitter_clip);
        for (UINT point = 0; point < VERTEX_COUNT; ++point) {
          const float* g = &a[point * 6];
          const float* p = &b[point * 6];
          for (int axis = 0; axis < 2; ++axis) {
            const double size = (axis == 0) ? WIDTH : HEIGHT;
            const double pixels = std::fabs((static_cast<double>(p[axis]) - g[axis]) - static_cast<double>(jitter_clip[axis]) * g[3]) /
                                  std::fabs(static_cast<double>(g[3])) * size * 0.5;
            largest = std::max(largest, pixels);
          }
          others_equal = others_equal && p[2] == g[2] && p[3] == g[3] && p[4] == g[4] && p[5] == g[5];
        }
      }
    }
    std::printf("  %s: largest |(ours - game) - jitter x w| %.3g px, z / w / TEXCOORD0 equal: %s\n", what, largest, others_equal ? "yes" : "no");
    Bar(must_fail ? "S2 CONTROL within 1e-4 px" : "S2 within 1e-4 px, z / w / TEXCOORD0 equal", largest <= 1e-4 && others_equal, must_fail);
  };
  phases(ours, "S2 the replacement", false);
  phases(game, "S2 CONTROL the game's bytes", true);

  // S3: the reference is the game's bytes with sun_VS's projection jittered as JitterCamera jitters the camera's.
  enum class Arm { OURS, CONTROL_GAME, CONTROL_SIGN, CONTROL_UNITS };
  const auto tie = [&](Arm arm, const char* what, bool must_fail) {
    double largest = 0.0;
    bool others_equal = true;
    for (const std::array<float, 2> render : {std::array<float, 2>{WIDTH, HEIGHT}, std::array<float, 2>{2560.f, 1440.f}}) {
      if (arm == Arm::CONTROL_UNITS && render[0] == WIDTH) continue;
      for (uint32_t phase = 1; phase <= 8; ++phase) {
        // OnPresent's runtime.jitter (pixels, x right, y up).
        const std::array<float, 2> runtime_jitter = {Halton(phase, 2) - 0.5f, Halton(phase, 3) - 0.5f};
        // JitterCamera: the camera's VIEWPORT register holds the render size (scaled), then its two projection edits.
        const std::array<float, 2> camera_viewport = render;
        const float jitter_x = 2.f * runtime_jitter[0] / camera_viewport[0];
        const float jitter_y = 2.f * runtime_jitter[1] / camera_viewport[1];
        // OnSunDiscDraw: the bound viewport (0, 0, the render size); CONTROL C: the display's size instead.
        const std::array<float, 2> bound_viewport = (arm == Arm::CONTROL_UNITS) ? std::array<float, 2>{WIDTH, HEIGHT} : render;
        const float sign = (arm == Arm::CONTROL_SIGN) ? -1.f : 1.f;
        const std::array<float, 4> b9 = {sign * 2.f * runtime_jitter[0] / bound_viewport[0], sign * 2.f * runtime_jitter[1] / bound_viewport[1],
                                          0.f, 0.f};
        for (const auto& sun : suns) {
          auto jittered = sun;
          jittered[16 + 2] += jitter_x;  // c4.z = g_projection._m20: reg(PROJECTION, 2)
          jittered[20 + 2] += jitter_y;  // c5.z = g_projection._m21: reg(PROJECTION + 1, 2)
          const auto reference = Run(game, vertices, jittered, {});
          const auto tested = (arm == Arm::CONTROL_GAME) ? Run(game, vertices, sun, b9) : Run(ours, vertices, sun, b9);
          for (UINT point = 0; point < VERTEX_COUNT; ++point) {
            const float* r = &reference[point * 6];
            const float* t = &tested[point * 6];
            for (int axis = 0; axis < 2; ++axis) {
              const double ndc_reference = static_cast<double>(r[axis]) / r[3];
              const double ndc_tested = static_cast<double>(t[axis]) / t[3];
              largest = std::max(largest, std::fabs(ndc_tested - ndc_reference) * render[axis] * 0.5);
            }
            others_equal = others_equal && t[2] == r[2] && t[3] == r[3] && t[4] == r[4] && t[5] == r[5];
          }
        }
      }
    }
    std::printf("  %s: largest |tested - JitterCamera's projection| %.3g px, z / w / TEXCOORD0 equal: %s\n", what, largest,
                others_equal ? "yes" : "no");
    Bar(must_fail ? "S3 CONTROL within 1e-4 px" : "S3 within 1e-4 px of JitterCamera's projection, z / w / TEXCOORD0 equal",
        largest <= 1e-4 && others_equal, must_fail);
  };
  tie(Arm::OURS, "S3 the replacement", false);
  tie(Arm::CONTROL_GAME, "S3 CONTROL A the game's bytes with b9", true);
  tie(Arm::CONTROL_SIGN, "S3 CONTROL B ours with -b9", true);
  tie(Arm::CONTROL_UNITS, "S3 CONTROL C ours with b9 from the display's size (67%)", true);

  // S4: OnSunDiscDraw itself.
#if defined(TEST_OLD_CODE)
  Bar("S4 the frame's jitter at the sun disc's draw", false);
#else
  {
    mock::Device device_proxy;
    device_proxy.native = device;
    mock::CommandList cmd_list;
    cmd_list.owner = &device_proxy;
    cmd_list.native = context;
    auto& runtime = twattila::anti_aliasing::internal::runtime;
    runtime.render_width = 2560;
    runtime.render_height = 1440;
    runtime.frame = 7;
    runtime.jitter = {0.375f, -0.25f};
    const std::array<float, 4> wanted = {2.f * 0.375f / 2560.f, 2.f * -0.25f / 1440.f, 0.f, 0.f};
    const D3D11_BUFFER_DESC staging_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Buffer> staging;
    device->CreateBuffer(&staging_desc, nullptr, &staging);
    // What b9 holds after the hook, with `width` x `height` bound at `left` (0: no viewport).
    const auto at_b9 = [&](float width, float height, float left, uint64_t scene_end) {
      runtime.scene_end_frame = scene_end;
      runtime.objects.sun_jitter = Constants({9.f, 9.f, 9.f, 9.f});
      context->ClearState();
      const D3D11_VIEWPORT viewport = {.TopLeftX = left, .Width = width, .Height = height, .MaxDepth = 1.f};
      if (width != 0.f) context->RSSetViewports(1, &viewport);
      twattila::anti_aliasing::OnSunDiscDraw(&cmd_list);
      ComPtr<ID3D11Buffer> bound;
      context->VSGetConstantBuffers(9, 1, &bound);
      std::array<float, 4> values = {-1.f, -1.f, -1.f, -1.f};
      if (bound != runtime.objects.sun_jitter) return values;
      context->CopyResource(staging.Get(), bound.Get());
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      if (SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
        std::memcpy(values.data(), mapped.pData, sizeof(values));
        context->Unmap(staging.Get(), 0);
      }
      return values;
    };
    constexpr std::array<float, 4> ZEROS = {};
    Bar("S4 the main view before the scene's end: the frame's jitter", at_b9(2560.f, 1440.f, 0.f, 6) == wanted);
    Bar("S4 after the scene's end: 0", at_b9(2560.f, 1440.f, 0.f, 7) == ZEROS);
    Bar("S4 a view of another size: 0", at_b9(1280.f, 720.f, 0.f, 6) == ZEROS);
    Bar("S4 a viewport elsewhere: 0", at_b9(2560.f, 1440.f, 64.f, 6) == ZEROS);
    // Before the first frame has a size: no viewport is then as large as it, and 0 / 0 is no jitter.
    runtime.render_width = 0;
    runtime.render_height = 0;
    Bar("S4 no viewport and no render size: 0", at_b9(0.f, 0.f, 0.f, 6) == ZEROS);
    runtime.render_width = 2560;
    runtime.render_height = 1440;
    runtime.objects.sun_jitter.Reset();
    const auto other = Constants({9.f, 9.f, 9.f, 9.f});
    context->VSSetConstantBuffers(9, 1, other.GetAddressOf());
    twattila::anti_aliasing::OnSunDiscDraw(&cmd_list);
    ComPtr<ID3D11Buffer> bound;
    context->VSGetConstantBuffers(9, 1, &bound);
    Bar("S4 without the buffer: nothing at b9", !bound);
  }
#endif

  // S3 PIN: the lines S3 types are the add-on's.
  const auto text = [](const std::string& path) {
    const auto bytes = Load(path);
    return std::string(bytes.begin(), bytes.end());
  };
  const std::string header = text(AA_HEADER);
  const std::string shader = text(REPLACEMENT);
  bool pinned = !header.empty() && !shader.empty();
  for (const char* line : {"const float jitter_x = 2.f * runtime.jitter[0] / reg(VIEWPORT, 0);",
                           "const float jitter_y = 2.f * runtime.jitter[1] / reg(VIEWPORT, 1);", "reg(PROJECTION, 2) += jitter_x;",
                           "reg(PROJECTION + 1, 2) += jitter_y;",
                           "jitter_clip = {2.f * runtime.jitter[0] / viewport.Width, 2.f * runtime.jitter[1] / viewport.Height, 0.f, 0.f};",
                           "constexpr UINT SUN_JITTER_SLOT = 9;", "native->VSSetConstantBuffers(SUN_JITTER_SLOT, 1, &jitter_buffer);"}) {
    const bool found = header.find(line) != std::string::npos;
    if (!found) std::printf("  pin not in anti_aliasing.hpp: %s\n", line);
    pinned = pinned && found;
  }
  for (const char* line : {"cbuffer sun_jitter : register(b9)", "o0.xy += sun_jitter.xy * o0.w;"}) {
    const bool found = shader.find(line) != std::string::npos;
    if (!found) std::printf("  pin not in the shader: %s\n", line);
    pinned = pinned && found;
  }
  Bar("S3 PIN the typed lines are the add-on's", pinned);
  Bar("S3 PIN CONTROL a sign-flipped JitterCamera line is in anti_aliasing.hpp",
      header.find("reg(PROJECTION, 2) -= jitter_x;") != std::string::npos, true);

  std::printf(failures == 0 ? "SUN JITTER PASS\n" : "SUN JITTER: %d FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}
