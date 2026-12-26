// What the rays' AO darkens (R-1994 job A; RTXPT 1.9.0's form), on the graphics card at 3840 x 2160 with the real rt_scene hooks and
// Update around it; the AO target, the traced AO and the draws are this test's.
// - S1 The game's 20 light shaders of TORCH_AO_SHADERS (their dumped bytes, disassembled): s_ssao at t4 read by one
//   sample instruction with s0, no other use of t4 or s0, no size query: so a view of ones at t4 is the whole of "no AO".
//   S2 The 20 others of Attila's 40 light shaders read no s_ssao.
// - T1 A light draw in the main view with the rays' AO in the target this frame and "NVIDIA's": a full-screen draw that
//   samples t4 with s0 as they do reads 1 at every pixel, through a sampler with a black border and places up to a texel
//   outside. T2 Every other cell (the Game's Look, no rays' AO this frame, another view, the rays off) reads the
//   game's own target through its own sampler. T3 After the draw the game's view and sampler are bound again.
// - R1 The game's reflection pass (OnReflectionDraw), rays' AO in, neither reflections nor specular occlusion traced: the
//   traced AO at t46; R2 every other cell: nothing there; R3 with the specular occlusion traced: that at t46, not the AO; R4
//   nothing at t46 after the pass.
// - T4 GT-VBAO in the game's target, no ray row on: as T1 (its Game's Look: as T2). R5 its picture at t46, in the game's pass of one
//   sample and of the game's MSAA; R6 the rays' AO at the sun draws alone (the in-game SSAO off): the traced AO at t46.
// - R7 The reflection pass with NVIDIA's reflections in the march's place (ssr_nvidia.hpp took the draw), at full and at half size:
//   nothing at t46, neither the rays' AO nor GT-VBAO: the pass's own factor carries it to the game's second blur
//   (DeferredLightingCombine.hlsl:82-87's order). CONTROL: the same cells with that row off: the AO at t46.
// - T5 The game's device goes: the torches' texel and its sampler go with it, and no hold on the device stays.
// - B1 AmbientDenoisedElsewhere (the game's blurs left out) exactly with Ray Reconstruction, with NRD that ran, and at Half
//   Resolution that ran, over Rate x Denoiser x the helper's word; never with the row off. B2 at Half Resolution or
//   with NRD, without rays (no trace this frame or the last): the blurs stay.
// tests.exe <the game's dumped csos folder>. -DTEST_OLD_CODE: over a source tree from before the fix (T1, R1 and B1's Half
// cells must fail there). -DTEST_BEFORE_DRAWN_AO: over the tree just before GT-VBAO got the form (b747092ed): 10 lines must fail
// there, no other: T1's GT-VBAO cell, R5 (3), R6, R7 with the rays' AO in the AO pass (2), R7's CONTROL with GT-VBAO (2) and at the sun
// draws (1).
#include <windows.h>
#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/rt_scene.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace core = twattila::rt_scene;
namespace action = renodx::utils::command_action;

extern "C" __declspec(dllexport) const char* const NAME = "AO on the indirect light test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
extern "C" __declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t* size) {
  *size = 0;
  return false;
}
extern "C" __declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}

namespace {

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
// The game's 40 light shaders: those with s_ssao, then the others.
constexpr std::array<uint32_t, 20> WITH_AO = {
    0x6426B042, 0x89FF812E, 0x593989DE, 0xB8F368CF, 0xC15B836C, 0xC499C463, 0x2F02F050, 0xEA5A7C4F, 0xD0F7E8B9, 0xA932AFD8,
    0x181545DF, 0xA7D5B0B1, 0x463D51CA, 0x194C988B, 0xD18997A5, 0xB5C224DF, 0xD17728DD, 0x490DFC4B, 0xE48A600D, 0x5C3798EA};

int failures = 0;
#define REQUIRE(x) do { if (!(x)) { std::printf("FAIL setup line %d: %s\n", __LINE__, #x); return 1; } } while (false)

void Judge(bool passed, const std::string& line) {
  if (!passed) ++failures;
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", line.c_str());
}

// The instructions of `bytes` that name t4 or s0 (declarations apart).
struct AoReads {
  int samples = 0;
  int others = 0;
};
AoReads ReadsOf(const std::vector<char>& bytes) {
  AoReads reads;
  ComPtr<ID3DBlob> text;
  if (FAILED(D3DDisassemble(bytes.data(), bytes.size(), 0, nullptr, &text))) return {.others = -1};
  std::istringstream lines(std::string(static_cast<const char*>(text->GetBufferPointer()), text->GetBufferSize()));
  for (std::string line; std::getline(lines, line);) {
    if (line.starts_with("//") || line.starts_with("dcl_")) continue;
    const bool view = line.find(" t4.") != std::string::npos;
    const bool sampler = line.find(" s0") != std::string::npos;
    if (!view && !sampler) continue;
    if (view && sampler && line.find("sample") != std::string::npos && line.find("sample_c") == std::string::npos) {
      ++reads.samples;
    } else {
      ++reads.others;
    }
  }
  return reads;
}

}  // namespace

int main(int argc, char** argv) {
  REQUIRE(argc > 1);
  // S1, S2.
  std::vector<uint32_t> bad;
  std::vector<uint32_t> others_with_ao;
  size_t others = 0;
  size_t found = 0;
  const auto shader_bytes = [](const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return std::vector<char>(std::istreambuf_iterator<char>(file), {});
  };
#if !defined(TEST_OLD_CODE)
  REQUIRE(std::ranges::equal(core::TORCH_AO_SHADERS, WITH_AO));
#endif
  std::vector<uint32_t> lights(core::POINT_LIGHT_SHADERS.begin(), core::POINT_LIGHT_SHADERS.end());
  lights.insert(lights.end(), core::POINT_SHADOW_LIGHT_SHADERS.begin(), core::POINT_SHADOW_LIGHT_SHADERS.end());
  for (const auto& entry : std::filesystem::directory_iterator(argv[1])) {
    const std::string name = entry.path().filename().string();
    const auto light = std::ranges::find_if(lights, [&](uint32_t hash) { return name.find(std::format("{:08X}", hash)) != std::string::npos; });
    if (light == lights.end() || entry.path().extension() != ".cso") continue;
    const AoReads reads = ReadsOf(shader_bytes(entry.path()));
    if (std::ranges::find(WITH_AO, *light) != WITH_AO.end()) {
      ++found;
      if (reads.samples != 1 || reads.others != 0) bad.push_back(*light);
    } else {
      ++others;
      // They may use t4 / s0 for something else (the G-buffer's samplers): only an s_ssao counts.
      const auto bytes = shader_bytes(entry.path());
      ComPtr<ID3DBlob> text;
      if (SUCCEEDED(D3DDisassemble(bytes.data(), bytes.size(), 0, nullptr, &text))
          && std::string(static_cast<const char*>(text->GetBufferPointer()), text->GetBufferSize()).find("s_ssao") != std::string::npos) {
        others_with_ao.push_back(*light);
      }
    }
  }
  Judge(found == 20 && bad.empty(), std::format("S1 light shaders with s_ssao: {} of 20 found, {} read it otherwise than by one sample at t4 with s0", found, bad.size()));
  for (const uint32_t hash : bad) std::printf("  %08X\n", hash);
  Judge(others == 20 && others_with_ao.empty(), std::format("S2 the others: {} of 20 found, {} with an s_ssao", others, others_with_ao.size()));

  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  REQUIRE(adapter);
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  REQUIRE(SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)));
  mock::Device device_proxy;
  device_proxy.native = device;
  mock::CommandList cmd_list;
  cmd_list.owner = &device_proxy;
  cmd_list.native = context;

  // A texture of one value and its view.
  struct Flat {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> srv;
    ComPtr<ID3D11RenderTargetView> rtv;
  };
  const auto flat = [&](UINT width, UINT height, DXGI_FORMAT format, float value) {
    Flat made;
    const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET};
    if (SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &made.texture))
        && SUCCEEDED(device->CreateShaderResourceView(made.texture.Get(), nullptr, &made.srv))
        && SUCCEEDED(device->CreateRenderTargetView(made.texture.Get(), nullptr, &made.rtv))) {
      const std::array<float, 4> colour = {value, value, value, value};
      context->ClearRenderTargetView(made.rtv.Get(), colour.data());
    }
    return made;
  };
  constexpr float GAME_AO = 0.25f;
  const Flat game_ao = flat(WIDTH / 2, HEIGHT / 2, DXGI_FORMAT_R16_FLOAT, GAME_AO);
  const Flat traced_ao = flat(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM, 0.5f);
  const Flat traced_specular = flat(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM, 0.75f);
  const Flat output = flat(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, 0.f);
  const Flat drawn_ao = flat(WIDTH, HEIGHT, DXGI_FORMAT_R16_FLOAT, GAME_AO);  // the AO pass's target with GT-VBAO in it
  REQUIRE(game_ao.rtv && traced_ao.rtv && traced_specular.rtv && output.rtv && drawn_ao.rtv);
  ComPtr<ID3D11SamplerState> border;
  const D3D11_SAMPLER_DESC border_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_BORDER,
                                          .AddressV = D3D11_TEXTURE_ADDRESS_BORDER, .AddressW = D3D11_TEXTURE_ADDRESS_BORDER,
                                          .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
  REQUIRE(SUCCEEDED(device->CreateSamplerState(&border_desc, &border)));
  // The AO as the light shaders read it, at places from a texel outside one corner to a texel outside the other.
  constexpr char SHADERS[] = R"(
    void vs(uint id : SV_VertexID, out float4 position : SV_Position, out float2 uv : TEXCOORD) {
      uv = float2((id << 1) & 2, id & 2);
      position = float4(uv * float2(2, -2) + float2(-1, 1), 0.5f, 1);
      uv = uv * 1.002f - 0.001f;
    }
    SamplerState s_ssao : register(s0);
    Texture2D<float4> ssao : register(t4);
    float ps(float4 position : SV_Position, float2 uv : TEXCOORD) : SV_Target { return ssao.Sample(s_ssao, uv).x; })";
  ComPtr<ID3DBlob> vertex_code;
  ComPtr<ID3DBlob> pixel_code;
  REQUIRE(SUCCEEDED(D3DCompile(SHADERS, sizeof(SHADERS) - 1, nullptr, nullptr, nullptr, "vs", "vs_5_0", 0, 0, &vertex_code, nullptr)));
  REQUIRE(SUCCEEDED(D3DCompile(SHADERS, sizeof(SHADERS) - 1, nullptr, nullptr, nullptr, "ps", "ps_5_0", 0, 0, &pixel_code, nullptr)));
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11PixelShader> pixel_shader;
  REQUIRE(SUCCEEDED(device->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, &vertex_shader)));
  REQUIRE(SUCCEEDED(device->CreatePixelShader(pixel_code->GetBufferPointer(), pixel_code->GetBufferSize(), nullptr, &pixel_shader)));
  ComPtr<ID3D11Texture2D> staging;
  D3D11_TEXTURE2D_DESC staging_desc = {};
  output.texture->GetDesc(&staging_desc);
  staging_desc.Usage = D3D11_USAGE_STAGING;
  staging_desc.BindFlags = 0;
  staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&staging_desc, nullptr, &staging)));

  auto& runtime = core::internal::runtime;
  auto& bridge = twattila::dlaa_bridge::bridge;
  bridge.width = WIDTH;
  bridge.height = HEIGHT;
  bridge.input_width = WIDTH;
  bridge.input_height = HEIGHT;
  bridge.ray_tracing = true;
  twattila::frame_history::render_width = WIDTH;
  twattila::frame_history::render_height = HEIGHT;

  // One cell: a present with these settings; the rays' AO in the game's target or not, as OnAmbientOcclusionDraw leaves it.
  struct Cell {
    const char* name;
    bool nvidia = true;
    bool ambient_in = true;
    bool main_view = true;
    bool row = true;
    bool specular = false;
    bool half_size = false;
    bool drawn = false;     // GT-VBAO this frame, no ray row on
    bool at_sun = false;    // the rays' AO at the sun draws alone
    bool multisampled = false;
  };
  const auto begin = [&](const Cell& cell) {
    core::Settings settings = {.sun_shadows = !cell.drawn, .ambient_occlusion = cell.row};
    settings.specular_occlusion = cell.specular;
#if !defined(TEST_OLD_CODE)
    settings.ambient_indirect_alone = cell.nvidia;
#endif
    core::Update(settings);
    {
      auto& pass = twattila::ao_pass::internal::runtime;
      const std::unique_lock pass_lock(pass.mutex);
      pass.bitmask = cell.drawn;
      pass.ours_frame = (cell.drawn ? pass.frame : UINT64_MAX);
      pass.ao_target = (cell.drawn ? drawn_ao.texture : nullptr);
    }
    const std::unique_lock lock(runtime.mutex);
    if (cell.drawn) {
      // As a player without rays: no device of theirs, nothing traced.
      runtime.objects = {};
      runtime.traced_frame = UINT64_MAX;
      return true;
    }
    core::internal::PrepareDevice(device.Get());
    bridge.rt_ambient.srv = traced_ao.srv;
    bridge.rt_ambient.texture = traced_ao.texture;
    runtime.traced_frame = runtime.frame;
    runtime.traced_size = {WIDTH, HEIGHT};
    if (cell.row && cell.ambient_in) runtime.ambient_frame = runtime.frame;
    if (cell.at_sun) runtime.combined_frame = runtime.frame;
    return static_cast<bool>(runtime.objects.device);
  };
  const auto view_of = [&](const Cell& cell) {
    const UINT part = (cell.half_size ? 2 : 1);
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(cell.main_view ? WIDTH / part : 1024), .Height = static_cast<float>(cell.main_view ? HEIGHT / part : 1024), .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
  };
  const std::array<Cell, 7> cells = {{
      {.name = "NVIDIA's"},
      {.name = "NVIDIA's, GT-VBAO without rays", .ambient_in = false, .row = false, .drawn = true},
      {.name = "Game's Look, GT-VBAO without rays", .nvidia = false, .ambient_in = false, .row = false, .drawn = true},
      {.name = "Game's Look", .nvidia = false},
      {.name = "no rays' AO in the target this frame", .ambient_in = false},
      {.name = "another view", .main_view = false},
      {.name = "the rays' AO off", .row = false},
  }};
  for (const Cell& cell : cells) {
    const bool open = &cell == &cells.front() || (cell.drawn && cell.nvidia);
    REQUIRE(begin(cell));
    context->ClearState();
    view_of(cell);
    const std::array<float, 4> none = {};
    context->ClearRenderTargetView(output.rtv.Get(), none.data());
    context->OMSetRenderTargets(1, output.rtv.GetAddressOf(), nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(vertex_shader.Get(), nullptr, 0);
    context->PSSetShader(pixel_shader.Get(), nullptr, 0);
    context->PSSetShaderResources(4, 1, game_ao.srv.GetAddressOf());
    context->PSSetSamplers(0, 1, border.GetAddressOf());
    action::CommandContext<action::DrawArguments> command = {.cmd_list = &cmd_list, .arguments = {.vertex_count = 3, .instance_count = 1}};
#if defined(TEST_OLD_CODE)
    context->Draw(3, 0);
#else
    auto result = core::OnTorchAmbientDraw(command);
    context->Draw(3, 0);
    if (result.finalize_callback != nullptr) result.finalize_callback(command, nullptr);
#endif
    ComPtr<ID3D11ShaderResourceView> view_after;
    ComPtr<ID3D11SamplerState> sampler_after;
    context->PSGetShaderResources(4, 1, &view_after);
    context->PSGetSamplers(0, 1, &sampler_after);
    context->OMSetRenderTargets(0, nullptr, nullptr);
    context->CopyResource(staging.Get(), output.texture.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
    size_t ones = 0;
    size_t games = 0;
    const UINT width = (cell.main_view ? WIDTH : 1024);
    const UINT height = (cell.main_view ? HEIGHT : 1024);
    for (UINT y = 0; y < height; ++y) {
      const auto* row = reinterpret_cast<const float*>(static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch));
      for (UINT x = 0; x < width; ++x) {
        ones += (row[x] == 1.f) ? 1 : 0;
        games += (row[x] <= GAME_AO) ? 1 : 0;  // the border's black mixed in at the edge
      }
    }
    context->Unmap(staging.Get(), 0);
    const size_t pixels = size_t{width} * height;
    if (open) {
      Judge(ones == pixels, std::format("T1 {}: {} of {} pixels read 1", cell.name, ones, pixels));
    } else {
      Judge(games == pixels, std::format("T2 {}: {} of {} pixels read the game's", cell.name, games, pixels));
    }
    Judge(view_after == game_ao.srv && sampler_after == border, std::format("T3 {}: the game's view and sampler after the draw", cell.name));
  }

  // The reflection pass.
  const std::array<Cell, 12> passes = {{
      {.name = "NVIDIA's"},
      {.name = "NVIDIA's, GT-VBAO without rays", .ambient_in = false, .row = false, .drawn = true},
      {.name = "NVIDIA's, GT-VBAO without rays, the pass at half size", .ambient_in = false, .row = false, .half_size = true, .drawn = true},
      {.name = "NVIDIA's, GT-VBAO under the game's MSAA", .ambient_in = false, .row = false, .drawn = true, .multisampled = true},
      {.name = "Game's Look, GT-VBAO without rays", .nvidia = false, .ambient_in = false, .row = false, .drawn = true},
      {.name = "NVIDIA's, the rays' AO at the sun draws alone", .ambient_in = false, .at_sun = true},
      {.name = "NVIDIA's, the pass at half size", .half_size = true},
      {.name = "Game's Look", .nvidia = false},
      {.name = "no rays' AO in the target this frame", .ambient_in = false},
      {.name = "another view", .main_view = false},
      {.name = "the rays' AO off", .row = false},
      {.name = "the specular occlusion traced", .specular = true},
  }};
  for (const Cell& cell : passes) {
    REQUIRE(begin(cell));
    context->ClearState();
    view_of(cell);
    if (cell.specular) {
      // As if Reflections had asked and got them this frame.
      const std::unique_lock lock(runtime.mutex);
      bridge.rt_reflection.texture = traced_specular.texture;
      bridge.rt_specular.srv = traced_specular.srv;
      runtime.reflected_frame = runtime.frame;
      runtime.reflected = true;
    }
#if defined(TEST_OLD_CODE) || defined(TEST_BEFORE_DRAWN_AO)
    core::OnReflectionDraw(&cmd_list);
#else
    (cell.multisampled ? core::OnMultisampledReflectionDraw : core::OnReflectionDraw)(&cmd_list);
#endif
    ComPtr<ID3D11ShaderResourceView> bound;
    context->PSGetShaderResources(46, 1, &bound);
#if defined(TEST_OLD_CODE) || defined(TEST_BEFORE_DRAWN_AO)
    core::OnReflectionDrawn(&cmd_list);
#else
    (cell.multisampled ? core::OnMultisampledReflectionDrawn : core::OnReflectionDrawn)(&cmd_list);
#endif
    ComPtr<ID3D11ShaderResourceView> after;
    context->PSGetShaderResources(46, 1, &after);
    if (cell.drawn && cell.nvidia) {
      ComPtr<ID3D11Resource> resource;
      if (bound) bound->GetResource(&resource);
      Judge(resource && resource.Get() == static_cast<ID3D11Resource*>(drawn_ao.texture.Get()), std::format("R5 {}: its picture at t46", cell.name));
    } else if (cell.at_sun) {
      Judge(bound == traced_ao.srv, std::format("R6 {}: the traced AO at t46", cell.name));
    } else if (&cell == &passes.front() || cell.half_size) {
      Judge(bound == traced_ao.srv, std::format("R1 {}: the traced AO at t46", cell.name));
    } else if (cell.specular) {
      Judge(bound == traced_specular.srv, std::format("R3 {}: that at t46", cell.name));
    } else {
      Judge(!bound, std::format("R2 {}: nothing at t46", cell.name));
    }
    Judge(!after, std::format("R4 {}: nothing at t46 after the pass", cell.name));
  }

#if !defined(TEST_OLD_CODE)
  // The same pass with NVIDIA's reflections in the march's place: this frame's chain stands as built.
  auto& chain = twattila::ssr_nvidia::internal::runtime;
  // Its row: a bool, or with AMD's reflections beside them the method.
  const auto choose = [](auto& standing, bool nvidia) {
    if constexpr (requires { standing.enabled; }) {
      standing.enabled = nvidia;
    } else {
      standing.method = static_cast<decltype(standing.method)>(nvidia ? 1 : 0);
    }
  };
  const D3D11_BUFFER_DESC camera_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  ComPtr<ID3D11Buffer> camera;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&camera_desc, nullptr, &camera)));
  // The rays' AO and GT-VBAO, each at full and at half size, and the rays' at the sun draws alone.
  for (const size_t index : {0u, 6u, 1u, 2u, 5u}) {
    const Cell& cell = passes[index];
    for (const bool nvidia : {true, false}) {
      REQUIRE(begin(cell));
      context->ClearState();
      view_of(cell);
      // The inputs it asks for: normals, material, depth, light, stencil.
      for (const UINT slot : {0u, 2u, 3u, 6u, 8u}) context->PSSetShaderResources(slot, 1, game_ao.srv.GetAddressOf());
      context->PSSetConstantBuffers(0, 1, camera.GetAddressOf());
      context->OMSetRenderTargets(1, output.rtv.GetAddressOf(), nullptr);
      {
        const std::unique_lock lock(chain.mutex);
        choose(chain, nvidia);
        chain.again = {};
        chain.built = true;
        chain.half_size = cell.half_size;
        chain.built_depth = game_ao.srv;
        chain.built_target = output.rtv;
        chain.drawing = false;
      }
      const bool draws = core::PrepareReflectionDraw(&cmd_list, true);
      const bool taken = chain.drawing;
      ComPtr<ID3D11ShaderResourceView> bound;
      context->PSGetShaderResources(46, 1, &bound);
      core::OnReflectionDrawn(&cmd_list);
      if (nvidia) {
        Judge(draws && taken && !bound, std::format("R7 {}, NVIDIA's reflections: they took the draw, nothing at t46", cell.name));
      } else {
        ComPtr<ID3D11Resource> resource;
        if (bound) bound->GetResource(&resource);
        Judge(draws && !taken && resource && resource.Get() == static_cast<ID3D11Resource*>((cell.drawn ? drawn_ao : traced_ao).texture.Get()),
              std::format("R7 CONTROL {}, the game's march: the AO at t46", cell.name));
      }
    }
  }
  {
    const std::unique_lock lock(chain.mutex);
    choose(chain, false);
    chain.built = false;
    chain.built_depth.Reset();
    chain.built_target.Reset();
  }
#endif

  // The denoiser's answer. The helper's word: NRD's AO did not run (or Half fell back).
  static twattila::dlaa_bridge::Shared shared;
  bridge.shared = &shared;
  size_t wrong = 0;
  size_t half_wrong = 0;
  size_t judged = 0;
  for (const bool row : {false, true}) {
    for (const bool half : {false, true}) {
      for (const bool nrd : {false, true}) {
        for (const bool reconstructing : {false, true}) {
          for (const bool off : {false, true}) {
            bridge.reconstructing = reconstructing;
            shared.rt_nrd_off = off ? twattila::dlaa_bridge::RT_NRD_OFF_AMBIENT : 0u;
            core::Settings settings = {.sun_shadows = true, .ambient_occlusion = row};
            settings.ambient_half = half;
            settings.nrd = nrd;
            {
              const std::unique_lock lock(runtime.mutex);
              runtime.traced_frame = runtime.frame;
#if !defined(TEST_OLD_CODE) && !defined(TEST_BEFORE_DRAWN_AO)
              runtime.sets_wait = false;  // Not in the wait for a new scene's meshes (tw_first_ray_pictures).
#endif
            }
            core::Update(settings);
            const bool expected = reconstructing || (row && !off && (half || nrd));
            const bool passed = twattila::dlaa_bridge::AmbientDenoisedElsewhere() == expected;
            ++judged;
            if (!passed) {
              ++wrong;
              half_wrong += (row && half && !nrd && !reconstructing && !off) ? 1 : 0;
            }
          }
        }
      }
    }
  }
  bridge.reconstructing = false;
  shared.rt_nrd_off = 0;
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.traced_frame = UINT64_MAX;
  }
  core::Settings no_rays = {.sun_shadows = true, .ambient_occlusion = true};
  no_rays.ambient_half = true;
  core::Update(no_rays);
  Judge(!twattila::dlaa_bridge::AmbientDenoisedElsewhere(), "B2 Half Resolution without rays: the game's blurs stay");
  no_rays.ambient_half = false;
  no_rays.nrd = true;
  core::Update(no_rays);
  Judge(!twattila::dlaa_bridge::AmbientDenoisedElsewhere(), "B2 NRD without rays: the game's blurs stay");
  // The last trace two frames before the one that begins: neither its rays nor the last's.
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.traced_frame = runtime.frame - 1;
  }
  core::Update(no_rays);
  Judge(!twattila::dlaa_bridge::AmbientDenoisedElsewhere(), "B3 the second frame without rays: the game's blurs are back");
  bridge.shared = nullptr;
  Judge(wrong == 0, std::format("B1 the game's blurs left out: {} of {} cells off the rule ({} of them Half Resolution alone)", wrong, judged, half_wrong));
#if !defined(TEST_OLD_CODE) && !defined(TEST_BEFORE_DRAWN_AO)
  const bool held = runtime.torch_open_device == device && runtime.torch_open && runtime.torch_open_sampler;
  core::OnDestroyDevice(&device_proxy);
  Judge(held && !runtime.torch_open_device && !runtime.torch_open && !runtime.torch_open_sampler, "T5 the device goes: nothing of the torches' held on it");
#endif
  std::printf(failures == 0 ? "AO INDIRECT PASS\n" : "AO INDIRECT: %d FAILED\n", failures);
  return failures == 0 ? 0 : 1;
}
