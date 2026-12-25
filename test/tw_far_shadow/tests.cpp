// Troy's and Pharaoh's baked far shadow map under the rays (twattila/sun_replace_maps.hpp, rt_core.hpp), on the graphics card with
// ReShade's command list mocked:
// 1. The sun draw's samplers: the baked map's is ALWAYS while the draw runs only where baked_held says yes at its start (or is not set:
//    the other games), and the game's own again after it, also where the answer changed meanwhile; the atlas's as before; nothing
//    without the rays' shadow at t49.
// 2. The ground of the sun map's four squares (SceneShader::cascade_farthest): the first frame takes every square, each later one the
//    farthest alone, three squares the same from their second frame on, four again likewise; blended hills and props: every square.
// 3. CampaignFarShadowsHeld from what a frame's captures took, for Troy's range of map widths and Pharaoh's: only with far trees, casters
//    and hills out of view on, on the campaign map, from all four squares of a map of the two highest settings' sizes.
// far_shadow.exe [the parts that must fail: run.ps1's PLANTED FAULTS, a changed header each; no other may]
#include <windows.h>
#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/rt_scene.hpp"
#include "src/games/twattila/sun_replace_maps.hpp"
#include "src/games/twpharaohdynasties/rt_outside_view_world_gs.h"
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace core = twattila::rt_scene;
namespace maps = twattila::sun_replace_maps;
namespace action = renodx::utils::command_action;
using Draw = action::CommandContext<action::DrawArguments>;

extern "C" __declspec(dllexport) const char* const NAME = "Far shadow test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }
extern "C" __declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t* size) {
  *size = 0;
  return false;
}
extern "C" __declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}

static std::array<int, 4> failures = {};  // by part; 0: the setup

#define CHECK(part, x, ...)                                            \
  do {                                                                 \
    if (!(x)) {                                                        \
      std::printf("FAIL part %d line %d: %s: ", part, __LINE__, #x);   \
      std::printf(__VA_ARGS__);                                        \
      std::printf("\n");                                               \
      ++failures[part];                                                \
    }                                                                  \
  } while (false)

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> immediate;
static mock::Device mock_device;
static mock::CommandList cmd_list;

static constexpr float ON = 1.f;
static bool held = false;

static void TestSamplers() {
  std::array<ComPtr<ID3D11SamplerState>, 2> game;  // the baked map's (s1) and the atlas's (s2)
  for (size_t index = 0; index < game.size(); ++index) {
    const D3D11_SAMPLER_DESC desc = {.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_BORDER,
                                     .AddressV = D3D11_TEXTURE_ADDRESS_BORDER, .AddressW = D3D11_TEXTURE_ADDRESS_BORDER, .MaxAnisotropy = 1,
                                     .ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL, .BorderColor = {static_cast<float>(index), 0.f, 0.f, 0.f}};
    device->CreateSamplerState(&desc, &game[index]);
  }
  const D3D11_TEXTURE2D_DESC mask_desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8_UNORM,
                                          .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  ComPtr<ID3D11Texture2D> mask;
  ComPtr<ID3D11ShaderResourceView> mask_view;
  device->CreateTexture2D(&mask_desc, nullptr, &mask);
  device->CreateShaderResourceView(mask.Get(), nullptr, &mask_view);
  CHECK(0, game[0] && game[1] && mask_view, "the game's samplers and the rays' mask");
  maps::internal::row = &ON;
  // What is bound at `slot`: the game's, ours (ALWAYS), or something else.
  const auto bound = [&](UINT slot) -> std::string_view {
    ComPtr<ID3D11SamplerState> sampler;
    immediate->PSGetSamplers(slot, 1, &sampler);
    if (!sampler) return "none";
    if (sampler == game[slot - 1]) return "game";
    D3D11_SAMPLER_DESC desc = {};
    sampler->GetDesc(&desc);
    return (desc.ComparisonFunc == D3D11_COMPARISON_ALWAYS) ? "always" : "other";
  };
  struct Case {
    const char* name;
    bool asked;           // baked_held set
    bool before;          // its answer at the draw's start
    bool after;           // ... and at its end
    bool rays = true;     // the rays' shadow at t49
    UINT baked_slot = 1;  // the shader's
  };
  for (const Case& test : {Case{"held", true, true, true}, Case{"not held", true, false, false}, Case{"held, then not", true, true, false},
                           Case{"not held, then held", true, false, true}, Case{"never asked", false, false, false},
                           Case{"no rays", true, true, true, false}, Case{"no baked slot", true, true, true, true, UINT_MAX},
                           Case{"not held", true, false, false}}) {
    {
      const std::unique_lock lock(core::internal::runtime.mutex);
      core::internal::runtime.settings = {.sun_shadows = true};
      core::internal::runtime.traced_frame = core::internal::runtime.frame;
    }
    immediate->ClearState();
    for (UINT slot = 1; slot <= 2; ++slot) immediate->PSSetSamplers(slot, 1, game[slot - 1].GetAddressOf());
    if (test.rays) immediate->PSSetShaderResources(twattila::screen_space_shadows::internal::MASK_SLOT, 1, mask_view.GetAddressOf());
    maps::baked_held = test.asked ? +[] { return held; } : nullptr;
    held = test.before;
    const maps::AtlasSunShader shader = {.hash = 1, .baked_sampler_slot = test.baked_slot};
    Draw command = {.cmd_list = &cmd_list, .callback_data = &shader};
    const auto result = maps::internal::OnSunReplaceMaps.operator()<maps::AtlasSunShader>(command);
    const std::string_view baked = bound(1);
    const std::string_view atlas = bound(2);
    const bool replaced = test.rays && test.baked_slot != UINT_MAX && (!test.asked || test.before);
    CHECK(1, (result.finalize_callback != nullptr) == test.rays, "%s: a callback after the draw %d", test.name, result.finalize_callback != nullptr);
    CHECK(1, baked == (replaced ? "always" : "game"), "%s: the baked map's sampler in the draw: %s", test.name, baked.data());
    CHECK(1, atlas == (test.rays ? "always" : "game"), "%s: the atlas's sampler in the draw: %s", test.name, atlas.data());
    held = test.after;
    if (result.finalize_callback != nullptr) result.finalize_callback(command, nullptr);
    const std::string_view baked_after = bound(1);
    const std::string_view atlas_after = bound(2);
    CHECK(1, baked_after == "game" && atlas_after == "game", "%s: after the draw: the baked map's %s, the atlas's %s", test.name, baked_after.data(), atlas_after.data());
    std::printf("1 %s: in the draw the baked map's sampler %s, the atlas's %s; after it %s, %s\n", test.name, baked.data(), atlas.data(),
                baked_after.data(), atlas_after.data());
  }
  maps::baked_held = nullptr;
  immediate->ClearState();
}

// The scene's shaders: the ground, hills blended into it, a prop.
enum : size_t { GROUND, BLENDED, PROP, SHADERS };
static constexpr std::array<core::SceneShader, SHADERS> SCENE = {{
    {.hash = 0xFA500001, .terrain = true, .dynamic = true, .cascade_keep = __rt_outside_view_world, .cascade_farthest = true},
    {.hash = 0xFA500002, .terrain = true, .dynamic = true, .cascade_keep = __rt_outside_view_world},
    {.hash = 0xFA500003, .dynamic = true, .cascade_keep = __rt_outside_view_world},
}};
static const core::Settings ALL_ON = {.sun_shadows = true, .far_tree_shadows = true, .terrain_outside_view = true, .casters_out_of_view = true};

// A sun map of 2 x 2 squares (or none: `height` another) as the scene's depth target.
static ComPtr<ID3D11DepthStencilView> SunMap(UINT width, UINT height) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_D16_UNORM,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_DEPTH_STENCIL};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11DepthStencilView> view;
  device->CreateTexture2D(&desc, nullptr, &texture);
  device->CreateDepthStencilView(texture.Get(), nullptr, &view);
  CHECK(0, view != nullptr, "a %u x %u sun map", width, height);
  return view;
}

// A new frame's present, then the main pass: its camera known.
static void NextFrame(const core::Settings& settings) {
  core::Update(settings);
  auto& runtime = core::internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  runtime.traced_frame = 0;
  runtime.main_view_frame = runtime.frame;
  runtime.captures.clear();
  runtime.captured_keys.clear();
  runtime.captured_vertices = 0;
  runtime.dynamic_vertices = 0;
  runtime.dynamic_triangles = 0;
}

// `shader`'s mesh drawn into `square` (0 to 3) of the bound `width` x `height` sun map: whether the rays' scene took it.
static bool DrawSquare(size_t shader, UINT square, UINT width, UINT height) {
  const D3D11_VIEWPORT viewport = {.TopLeftX = static_cast<float>(square % 2 * (width / 2)), .TopLeftY = static_cast<float>(square / 2 * (height / 2)),
                                   .Width = static_cast<float>(width / 2), .Height = static_cast<float>(height / 2), .MaxDepth = 1.f};
  immediate->RSSetViewports(1, &viewport);
  // Each square's draws bring instances of their own: another place in the buffer.
  Draw command = {.cmd_list = &cmd_list, .arguments = {.vertex_count = 36, .instance_count = 1, .first_vertex = (static_cast<UINT>(shader) * 200) + (square * 36)}};
  auto& runtime = core::internal::runtime;
  const auto count = [&] {
    const std::unique_lock lock(runtime.mutex);
    return runtime.captured_vertices;  // not the captures: those with the same flags behind each other are one
  };
  const uint32_t before = count();
  core::internal::Capture(command, SCENE[shader]);
  return count() != before;
}

static void TestSquares() {
  constexpr UINT SIDE = 1024;
  const auto map = SunMap(SIDE, SIDE);
  immediate->OMSetRenderTargets(0, nullptr, map.Get());
  struct Frame {
    UINT squares;
    std::array<bool, 4> ground;  // the squares whose ground is to be taken
  };
  size_t frame = 0;
  for (const Frame& test : {Frame{4, {true, true, true, true}}, Frame{4, {false, false, false, true}}, Frame{4, {false, false, false, true}},
                            Frame{3, {}}, Frame{3, {false, false, true}}, Frame{4, {false, false, true, true}}, Frame{4, {false, false, false, true}}}) {
    ++frame;
    NextFrame(ALL_ON);
    std::array<std::array<bool, 4>, SHADERS> taken = {};
    for (UINT square = 0; square < test.squares; ++square) {
      for (size_t shader = 0; shader < SHADERS; ++shader) taken[shader][square] = DrawSquare(shader, square, SIDE, SIDE);
    }
    CHECK(2, taken[GROUND] == test.ground, "frame %zu: the ground from squares %d %d %d %d", frame, taken[GROUND][0], taken[GROUND][1], taken[GROUND][2], taken[GROUND][3]);
    for (const size_t shader : {size_t{BLENDED}, size_t{PROP}}) {
      const std::array<bool, 4> all = {true, true, true, test.squares == 4};
      CHECK(2, taken[shader] == all, "frame %zu: %s from squares %d %d %d %d", frame, (shader == PROP) ? "a prop" : "blended hills", taken[shader][0],
            taken[shader][1], taken[shader][2], taken[shader][3]);
    }
    std::printf("2 frame %zu, %u squares: the ground from %d %d %d %d, blended hills and a prop from all\n", frame, test.squares, taken[GROUND][0],
                taken[GROUND][1], taken[GROUND][2], taken[GROUND][3]);
  }
}

static void TestHeld() {
  struct Case {
    const char* name;
    bool troy;
    bool pharaoh;
    core::Settings settings = ALL_ON;
    bool campaign = true;
    UINT width = 6144;
    UINT height = 6144;
    UINT squares = 4;  // 0: the sun draw alone, no draw into the map (Skip the Shadow Maps asks as the capture does)
    size_t shader = GROUND;
  };
  const auto with = [](bool core::Settings::* row) {
    core::Settings settings = ALL_ON;
    settings.*row = false;
    return settings;
  };
  const std::array<Case, 13> cases = {{
      {.name = "all on", .troy = true, .pharaoh = true},
      {.name = "Far Tree Shadows off", .settings = with(&core::Settings::far_tree_shadows)},
      {.name = "Shadow Casters Out of View off", .settings = with(&core::Settings::casters_out_of_view)},
      {.name = "Hills Out of View off", .settings = with(&core::Settings::terrain_outside_view)},
      {.name = "a battle", .campaign = false},
      {.name = "no map of squares", .width = 4096, .height = 2048},
      {.name = "a map of 4096", .troy = true, .width = 4096, .height = 4096},
      {.name = "a map of 2048", .width = 2048, .height = 2048},
      {.name = "Shadow Map Size 8192", .troy = true, .pharaoh = true, .width = 8192, .height = 8192},
      {.name = "three squares", .squares = 3},
      {.name = "no draw into the map", .squares = 0},
      {.name = "no ground in the last square", .shader = BLENDED},
      {.name = "all on again", .troy = true, .pharaoh = true},
  }};
  for (const Case& test : cases) {
    const auto map = SunMap(test.width, test.height);
    immediate->OMSetRenderTargets(0, nullptr, map.Get());
    twattila::frame_history::campaign_frames.store(test.campaign ? 1u : 0u);
    NextFrame(test.settings);
    for (UINT square = 0; square < test.squares; ++square) DrawSquare(test.shader, square, test.width, test.height);
    const bool troy = core::CampaignFarShadowsHeld(4096, 16384);
    const bool pharaoh = core::CampaignFarShadowsHeld(6144, 16384);
    CHECK(3, troy == test.troy && pharaoh == test.pharaoh, "%s: Troy %d, Pharaoh %d", test.name, troy, pharaoh);
    std::printf("3 %s: the rays hold the baked map's casters: Troy %d, Pharaoh %d\n", test.name, troy, pharaoh);
  }
  twattila::frame_history::campaign_frames.store(0u);
  immediate->ClearState();
}

int main(int argc, char** argv) {
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_1;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &device, nullptr, &immediate))) {
    std::printf("no device\n");
    return 1;
  }
  mock_device.native = device;
  cmd_list.owner = &mock_device;
  cmd_list.native = immediate;
  TestSamplers();

  // A shadow pass's vertex shader as the games': the world position beside its own.
  constexpr char SOURCE[] =
      "void main(float4 place : POSITION, out float4 position : SV_Position, out float4 world : TEXCOORD0) { position = place; world = place; }";
  ComPtr<ID3DBlob> code;
  D3DCompile(SOURCE, sizeof(SOURCE) - 1, nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &code, nullptr);
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11InputLayout> layout;
  constexpr D3D11_INPUT_ELEMENT_DESC ELEMENT = {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0};
  const D3D11_BUFFER_DESC vertices_desc = {.ByteWidth = 65536, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_VERTEX_BUFFER};
  ComPtr<ID3D11Buffer> vertices;
  device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &vertex_shader);
  device->CreateInputLayout(&ELEMENT, 1, code->GetBufferPointer(), code->GetBufferSize(), &layout);
  device->CreateBuffer(&vertices_desc, nullptr, &vertices);
  CHECK(0, vertex_shader && layout && vertices, "the shadow pass's draw");
  const auto bind = [&] {
    constexpr UINT STRIDE = 16;
    constexpr UINT OFFSET = 0;
    immediate->IASetInputLayout(layout.Get());
    immediate->IASetVertexBuffers(0, 1, vertices.GetAddressOf(), &STRIDE, &OFFSET);
    immediate->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    immediate->VSSetShader(vertex_shader.Get(), nullptr, 0);
  };
  // As the games install them.
  twattila::dlaa_bridge::bridge.ray_tracing = true;
  core::internal::scene_shaders = SCENE;
  core::internal::host = {.cascade_world = true,
                          .cascade_target = [](const D3D11_TEXTURE2D_DESC& desc) { return desc.Width == desc.Height; }};
  core::internal::cascade_captures = true;
  bind();
  TestSquares();
  bind();
  TestHeld();

  const std::string_view faulty = (argc > 1) ? argv[1] : "";
  bool passed = failures[0] == 0;
  for (int part = 1; part < static_cast<int>(failures.size()); ++part) {
    passed = passed && ((failures[part] != 0) == (faulty.find(static_cast<char>('0' + part)) != std::string_view::npos));
  }
  std::printf("%s: parts 1 to 3 failed %d, %d, %d checks%s%s\n", passed ? "PASS" : "FAILED", failures[1], failures[2], failures[3],
              faulty.empty() ? "" : "; to fail: ", faulty.data());
  return passed ? 0 : 1;
}
