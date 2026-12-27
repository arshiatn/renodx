/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Which corners and which materials go to the helper with a frame's captures and placements: the add-on's own Capture, Update and Trace
// (twattila/rt_core.hpp) and its table (rt_material_table.hpp) on the graphics card, a stand-in helper that takes every request, the row
// Hit Materials on. A mesh is known by the number each of its vertices carries; its capture's corner values are read back at the place the
// request names, so another mesh's corners show. A material is known by its texture and its sampler's address modes.
// order  a far tree's card, two new houses (the second one drawn twice, with two materials) and a unit in one frame: the cards go last
//        (RT_SUN_ONLY), each house keeps its own corners and material, card and unit have none, the second draw has its own material
//        and the house holds both. Faults: order (the two lists stay as they were drawn), corners_before (the second draw asks the record
//        of the frames before).
// bare   a new house whose pixel shader no one knows, alone in its frame: the request has no surface, so the helper takes no corners, and its
//        next draw, with a shader that is known, brings them beside its rows. CONTROL: another house in that frame needs none. Fault: no_request.
// again  a house whose buffer the game replaced, captured again and drawn a second time in that frame: its new record holds both materials
//        and none of its record of before. CONTROL: not captured once more in the next frame. Faults: not_held, untouched.
// stays  the same house for 1,000 frames more, with one of its two materials alone: the other's texture keeps its id, by the walk every
//        64th frame (rt_core.hpp KeepMasks). CONTROL: the id of the material that no record holds since `again` is nobody's. Fault: walk.
// grey   a house whose shader has no colour map: its material's word is 0xFFFF (a hit takes the colour it has without textures), not 0, which
//        a hit reads as black. CONTROL: 0 where the shader has one and the game binds nothing. Fault: black_floor.
// layouts  the game's input layouts as 32 recorded frames of its battles have them (RECORDED): their packed vectors are kept exactly, with any
//        of them in another format, or gone, they are not; a draw with such a layout takes its writer's form, or the floor's.
//        Faults: packed_name, packed_format, not_asked.
// lost   the textures of a house's material went, and the walk saw it: its next draw is captured again as the same mesh (without RT_NEW_MESH: a helper
//        without room for it keeps what stands). CONTROL: with its buffer gone it goes as a new one. Fault: another_mesh.
// waits  the same house, gone again while another mesh waits for room: it is placed as it stands, and its record holds the material it is drawn with.
//        Fault: waits_unheld.
// moving  two flags, two units, a cart of three instances out of a dynamic vertex buffer and one more unit in one frame: the flags and the cart
//        have a surface of their own, whose moving values are their own corners, the cart's instance after instance with its instances' words and
//        rows; a unit, another flag and a cart behind a flag do not join it, a unit behind a unit does. A frame with one flag alone brings materials.
//        A rope, five instances of a strip: a list's corners, instance after instance. Of 780 flags in a frame 768 have a surface, the others
//        join as without the row. With a helper that takes compact draws a flag stays a capture; where the frame's vertices have no room for a
//        whole one it is a compact draw without a surface. CONTROL: a unit is a compact draw by then. Faults: joins, flag_compact, flag_corners,
//        cart_corners, cart_rows, flag_limit, flag_share.
// The materials come while the scene stands (R-2987), by the helper's word:
// joins  twelve houses, two trees (one stands upright, one along the ground) and a blend stand without them, then they come: no capture goes out,
//        each mesh gets its own corners' values once, beside its draw, and its material in that frame. Faults: a_triangle_off, wrong_rest.
// rests  those whose turn it is to rest are placed in that frame, a second draw of a house too, and rest again in the next. Fault: rests_on.
// twice  a house gets its values, its buffer goes, it is captured in the same frame: only the capture brings them. Fault: twice.
// lost   a request the helper does not take: the next one brings the values again. Fault: marked_early.
// whole  grass and a campaign plant, whose vectors an instance's rows turned, are captured whole once more, one in a frame without room for both;
//        they stand in their place while they wait. Fault: grass_added.
// share  3 M corners stand: three quarters of the list and 30 M triangles a second at the most go to them, each frame's new mesh comes in, none is
//        missing in any frame. Faults: no_quarter, no_budget.
// pause  behind a pause by the player, with another helper, and where the player asks for them first in the middle of a scene, it comes in anew; behind the
//        helper's own word it stays. CONTROL: with the materials on from its start nothing comes in twice. Faults: not_stale, always_stale, first_asked.
// own    the game's own capture versions with values, by two instances turned, scaled and moved otherwise: the words of the five layouts that get
//        them beside a draw are the same bits. CONTROL: grass's and the campaign plants' are not.
// full   more materials than the table has room for: the draws after them have record 0, whose colour map's word is 0xFFFF. Fault: black_record.
// tests.exe [cell]: that cell's bars alone. Exit 1: a bar failed. 3: the test's own setup.

// As addon.cpp.
#define TWATTILA_HIT_MATERIALS

#include <windows.h>
#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/rt_scene.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace core = twattila::rt_scene;
namespace bridge_api = twattila::dlaa_bridge;
namespace material = twattila::rt_material;
namespace action = renodx::utils::command_action;
namespace state = renodx::utils::state;
namespace pipeline = renodx::utils::pipeline;
using api_event = reshade::addon_event;

static std::array<std::vector<void*>, 512> event_lists;
extern "C" __declspec(dllexport) const char* const NAME = "Captured materials test";
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t* size) {
  *size = 0;
  return false;
}
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
__declspec(dllexport) void ReShadeRegisterEvent(api_event ev, void* callback) { event_lists[static_cast<size_t>(ev)].push_back(callback); }
__declspec(dllexport) void ReShadeRegisterEventForAddon(void*, api_event ev, void* callback) { event_lists[static_cast<size_t>(ev)].push_back(callback); }
__declspec(dllexport) void ReShadeUnregisterEvent(api_event ev, void* callback) { std::erase(event_lists[static_cast<size_t>(ev)], callback); }
__declspec(dllexport) void ReShadeUnregisterEventForAddon(void*, api_event ev, void* callback) { std::erase(event_lists[static_cast<size_t>(ev)], callback); }
}

namespace {

// A cell asked for alone whose bar has failed: what its fault broke further on is no fault of the setup.
#define REQUIRE(x) do { if (!(x)) { std::printf("FAIL setup line %d: %s\n", __LINE__, #x); std::fflush(stdout); std::_Exit((!asked_cell.empty() && failures != 0) ? 1 : 3); } } while (false)

constexpr UINT WIDTH = 64;
constexpr UINT HEIGHT = 32;
constexpr UINT MOST_CORNERS = 36;
constexpr uint32_t KNOWN_WRITER = 0x05EB66BA;    // a rigid one of the game's
constexpr uint32_t UNKNOWN_WRITER = 0x00000001;  // in no list
constexpr uint32_t FORM_WRITER = 0x00000002;     // the known one's map with a rigid object's form
constexpr uint32_t NO_MAP_WRITER = 0x00000003;   // a blend of textures' form without a colour map, drawn with a rigid mesh: the floor
// The game's own capture versions with values, by numbers no shader has (cell `own`).
constexpr uint32_t OWN_RIGID = 0x57EA4F01;
constexpr uint32_t OWN_BLEND = 0x57EA4F02;
constexpr uint32_t OWN_BRANCH = 0x57EA4F03;
constexpr uint32_t OWN_LEAF = 0x57EA4F04;
constexpr uint32_t OWN_CAMPAIGN_TREE = 0x57EA4F05;
constexpr uint32_t OWN_GRASS = 0x57EA4F06;
constexpr uint32_t OWN_CAMPAIGN_VEGETATION = 0x57EA4F07;
constexpr uint32_t OWN_RIGID_MS = 0x57EA4F08;
constexpr uint32_t OWN_CUT_OUT = 0x57EA4F09;
constexpr uint32_t OWN_CUT_OUT_MS = 0x57EA4F0A;
constexpr uint32_t OWN_TERRAIN_BLEND = 0x57EA4F0B;
constexpr uint32_t OWN_WIND_BLEND = 0x57EA4F0C;
constexpr size_t PIXEL_STAGE = pipeline::GetShaderStageIndex(reshade::api::pipeline_stage::pixel_shader);

std::string_view asked_cell;
std::string_view cell;
int failures = 0;

void Bar(const char* what, bool good) {
  if (!asked_cell.empty() && asked_cell != cell) return;
  failures += good ? 0 : 1;
  std::printf("%s %s: %s\n", good ? "PASS" : "FAIL", std::string(cell).c_str(), what);
}

ComPtr<ID3DBlob> Compile(std::string_view source, const char* target) {
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors))) {
    std::printf("%s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "a shader does not compile");
    REQUIRE(code);
  }
  return code;
}

struct Look {
  ComPtr<ID3D11ShaderResourceView> view;
  ComPtr<ID3D11SamplerState> sampler;
  uint32_t address = 0;

  // As the table writes it.
  [[nodiscard]] uint32_t Word() const { return material::PackMaterialTexture(twattila::hit_textures::pages.Use(view.Get()), address, address, 0); }
};

struct Object {
  ComPtr<ID3D11Buffer> vertices;
  float number = 0.f;  // in each vertex's w
  UINT corners = 0;    // another count for each: how a capture is told from the others
};

// The game's input layouts, a semantic's name, number and DXGI format each, out of 32 recorded frames of Attila's battles (the frame dumps' manifests of
// 2026-12-23: 347F3DD9 and E03E161C 36,402 draws, 77B993FD 1,377, 46C616F0 3,546). The blends' and the campaign trees' were never drawn there: the names
// their vertex shaders B06CB969 and 4657DA8A declare, with the rigid objects' formats [not recorded].
struct RecordedInput {
  const char* semantic = nullptr;
  uint32_t index = 0;
  uint32_t format = 0;
};
struct Recorded {
  const char* name = nullptr;
  material::Layout layout = {};
  std::vector<RecordedInput> inputs;
};
const std::vector<Recorded> RECORDED = {
    {"a rigid object's", material::Layout::RIGID, {{"POSITION", 0, 10}, {"TEXCOORD", 0, 10}, {"NORMAL", 0, 87}, {"NORMAL", 1, 87}, {"NORMAL", 2, 87}, {"COLOR", 0, 87}, {"POSITION", 1, 2},
                                                   {"POSITION", 2, 2}, {"POSITION", 3, 2}, {"POSITION", 4, 2}, {"POSITION", 5, 2}, {"POSITION", 6, 2}, {"POSITION", 7, 2}}},
    {"a branch's", material::Layout::BRANCH, {{"POSITION", 0, 10}, {"POSITION", 1, 10}, {"POSITION", 2, 10}, {"POSITION", 3, 10}, {"POSITION", 4, 10}, {"POSITION", 5, 34}, {"POSITION", 6, 10},
                                              {"POSITION", 7, 10}, {"TEXCOORD", 0, 2}, {"TEXCOORD", 1, 2}, {"TEXCOORD", 2, 2}, {"TEXCOORD", 3, 2}, {"TEXCOORD", 4, 2}, {"TEXCOORD", 5, 2}, {"TEXCOORD", 6, 6}}},
    {"a leaf's", material::Layout::LEAF, {{"POSITION", 0, 10}, {"POSITION", 1, 10}, {"POSITION", 2, 10}, {"POSITION", 3, 10}, {"POSITION", 4, 10}, {"POSITION", 5, 34}, {"POSITION", 6, 10},
                                          {"POSITION", 7, 10}, {"TEXCOORD", 0, 2}, {"TEXCOORD", 1, 2}, {"TEXCOORD", 2, 2}, {"TEXCOORD", 3, 2}, {"TEXCOORD", 4, 2}, {"TEXCOORD", 5, 2}, {"TEXCOORD", 6, 6}}},
    {"a blend's (not recorded)", material::Layout::BLEND, {{"POSITION", 0, 10}, {"TEXCOORD", 0, 10}, {"NORMAL", 0, 87}, {"NORMAL", 1, 87}, {"NORMAL", 2, 87}, {"COLOR", 0, 87}, {"POSITION", 1, 2},
                                                           {"POSITION", 2, 2}, {"POSITION", 3, 2}, {"TEXCOORD", 1, 2}}},
    {"a campaign tree's (not recorded)", material::Layout::CAMPAIGN_TREE, {{"POSITION", 0, 10}, {"TEXCOORD", 0, 10}, {"NORMAL", 0, 87}, {"NORMAL", 1, 87}, {"NORMAL", 2, 87}, {"COLOR", 0, 87},
                                                                           {"TEXCOORD", 1, 2}, {"POSITION", 1, 2}, {"POSITION", 2, 2}, {"POSITION", 3, 2}, {"POSITION", 4, 2}, {"POSITION", 5, 2}, {"POSITION", 6, 2}}},
};

}  // namespace

int main(int argc, char** arguments) {
  asked_cell = (argc > 1 ? arguments[1] : "");
  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  REQUIRE(adapter);
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  REQUIRE(SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)));
  static mock::Device device_proxy;
  device_proxy.native = device;
  mock::CommandList cmd_list;
  cmd_list.owner = &device_proxy;
  cmd_list.native = context;

  const auto buffer_of = [&](UINT bind, std::span<const uint8_t> data, bool dynamic = false) {
    ComPtr<ID3D11Buffer> buffer;
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(data.size()), .Usage = dynamic ? D3D11_USAGE_DYNAMIC : D3D11_USAGE_DEFAULT, .BindFlags = bind,
                                    .CPUAccessFlags = dynamic ? D3D11_CPU_ACCESS_WRITE : 0u};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data.data()};
    REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &initial, &buffer)));
    return buffer;
  };
  const auto bytes_of = [](const auto& values) { return std::span(reinterpret_cast<const uint8_t*>(values.data()), sizeof(values)); };
  const auto object_of = [&](float number, UINT corners, bool dynamic = false) {
    std::array<std::array<float, 4>, MOST_CORNERS> vertices = {};
    for (UINT corner = 0; corner < vertices.size(); ++corner) {
      vertices[corner] = {number * 100.f + static_cast<float>(corner % 3 == 1), static_cast<float>(corner % 3 == 2), static_cast<float>(corner / 3), number};
    }
    return Object{.vertices = buffer_of(D3D11_BIND_VERTEX_BUFFER, bytes_of(vertices), dynamic), .number = number, .corners = corners};
  };
  const auto look_of = [&](D3D11_TEXTURE_ADDRESS_MODE address, uint32_t colour) {
    Look look = {.address = static_cast<uint32_t>(address)};
    const std::vector<uint32_t> texels(size_t{64} * 64, colour);
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels.data(), .SysMemPitch = 64 * 4};
    const D3D11_TEXTURE2D_DESC desc = {.Width = 64, .Height = 64, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SAMPLER_DESC sampler = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = address, .AddressV = address, .AddressW = address, .MaxLOD = 100.f};
    ComPtr<ID3D11Texture2D> texture;
    REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, &data, &texture)));
    REQUIRE(SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &look.view)));
    REQUIRE(SUCCEEDED(device->CreateSamplerState(&sampler, &look.sampler)));
    return look;
  };

  std::array<uint16_t, MOST_CORNERS> index_values = {};
  for (size_t index = 0; index < index_values.size(); ++index) index_values[index] = static_cast<uint16_t>(index);
  const auto indices = buffer_of(D3D11_BIND_INDEX_BUFFER, bytes_of(index_values));
  // A band's triangles as a list: each shares two vertices with the one before.
  std::array<uint16_t, MOST_CORNERS> band_values = {};
  for (size_t index = 0; index < band_values.size(); ++index) band_values[index] = static_cast<uint16_t>((index / 3) + (index % 3));
  const auto band_indices = buffer_of(D3D11_BIND_INDEX_BUFFER, bytes_of(band_values));
  const auto camera_buffer = buffer_of(D3D11_BIND_CONSTANT_BUFFER, bytes_of(std::array<float, 64>{}));  // the capture asks for one at Host::camera_slot
  const Object card = object_of(1.f, 6);
  const Object first_house = object_of(2.f, 36);
  const Object second_house = object_of(3.f, 24);
  const Object bare_house = object_of(4.f, 18);
  const Object unit = object_of(5.f, 12);
  const Object warm_up = object_of(6.f, 30);
  const Object grey_house = object_of(7.f, 9);
  const Object hollow_house = object_of(8.f, 15);
  const Object exact_house = object_of(9.f, 21);
  const Object inexact_house = object_of(10.f, 27);
  // A frame's captures of theirs: 33, 24 and 6 x 3 corners, the units' 12 + 15 and 21.
  const Object flag = object_of(11.f, 33);
  const Object other_flag = object_of(12.f, 24);
  const Object cart = object_of(13.f, 6, true);
  const Object joining_unit = object_of(14.f, 15);
  const Object last_unit = object_of(15.f, 21);
  const Object rope = object_of(16.f, 7);
  const Look wrapped = look_of(D3D11_TEXTURE_ADDRESS_WRAP, 0xFF102030u);
  const Look mirrored = look_of(D3D11_TEXTURE_ADDRESS_MIRROR, 0xFF405060u);
  const Look bordered = look_of(D3D11_TEXTURE_ADDRESS_BORDER, 0xFF708090u);
  const Look hollow = {.view = nullptr, .sampler = wrapped.sampler, .address = wrapped.address};

  ComPtr<ID3D11Texture2D> depth_texture;
  ComPtr<ID3D11DepthStencilView> depth;
  const D3D11_TEXTURE2D_DESC depth_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_D32_FLOAT,
                                           .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_DEPTH_STENCIL};
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&depth_desc, nullptr, &depth_texture)));
  REQUIRE(SUCCEEDED(device->CreateDepthStencilView(depth_texture.Get(), nullptr, &depth)));

  ComPtr<ID3D11Texture2D> colour_texture;
  ComPtr<ID3D11RenderTargetView> colour;
  const D3D11_TEXTURE2D_DESC colour_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
                                            .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&colour_desc, nullptr, &colour_texture)));
  REQUIRE(SUCCEEDED(device->CreateRenderTargetView(colour_texture.Get(), nullptr, &colour)));

  const auto game_code = Compile("float4 main(float4 p : POSITION) : SV_Position { return p; }", "vs_5_0");
  const auto capture_code = Compile("void main(float4 p : POSITION, out float4 o : SV_Position, out float4 w : TEXCOORD0) { o = 0.f; w = float4(p.xyz, 1.f); }", "vs_5_0");
  const auto rows_code = Compile(
      "void main(float4 p : POSITION, out float4 o : SV_Position, out float4 r[4] : TEXCOORD0) {"
      " o = 0.f; r[0] = float4(1.f, 0.f, 0.f, 0.f); r[1] = float4(0.f, 1.f, 0.f, 0.f); r[2] = float4(0.f, 0.f, 1.f, 0.f); r[3] = 0.f; }", "vs_5_0");
  const auto corner_values_code = Compile(
      "void main(float4 p : POSITION, uint v : SV_VertexID, uint n : SV_InstanceID, out float4 w : TEXCOORD0, out uint4 low : RT_VALUES0, out uint4 high : RT_VALUES1) {"
      " w = float4(p.xyz, 1.f); low = uint4(asuint(p.w), v, n, 9u); high = asuint(p); }", "vs_5_0");
  // A tree's still copies: along the ground, upright.
  const auto ground_values_code = Compile(
      "void main(float4 p : POSITION, uint v : SV_VertexID, uint n : SV_InstanceID, out float4 w : TEXCOORD0, out uint4 low : RT_VALUES0, out uint4 high : RT_VALUES1) {"
      " w = float4(p.xyz, 1.f); low = uint4(asuint(p.w), v, n, 10u); high = asuint(p); }", "vs_5_0");
  const auto upright_values_code = Compile(
      "void main(float4 p : POSITION, uint v : SV_VertexID, uint n : SV_InstanceID, out float4 w : TEXCOORD0, out uint4 low : RT_VALUES0, out uint4 high : RT_VALUES1) {"
      " w = float4(p.xyz, 1.f); low = uint4(asuint(p.w), v, n, 11u); high = asuint(p); }", "vs_5_0");
  // As rt_plant_facts_*: the mesh numbered 41 follows the ground, any other stands upright.
  const auto facts_code = Compile("void main(float4 p : POSITION, out float4 o : SV_Position, out float4 w : TEXCOORD0) { o = 0.f; w = float4(p.xyz, p.w == 41.f ? 0.f : 4095.f * 4096.f); }", "vs_5_0");
  const auto row_values_code = Compile(
      "void main(float4 p : POSITION, uint n : SV_InstanceID, out float4 r[4] : TEXCOORD0, out uint4 values[4] : RT_VALUES0) {"
      " r[0] = float4(1.f, 0.f, 0.f, 0.f); r[1] = float4(0.f, 1.f, 0.f, 0.f); r[2] = float4(0.f, 0.f, 1.f, 0.f); r[3] = float4(p.w, n, 0.f, 0.f);"
      " for (uint i = 0u; i < 4u; ++i) values[i] = uint4(asuint(p.w), i, n, 0u); }", "vs_5_0");
  const auto code_of = [](const ComPtr<ID3DBlob>& blob) { return std::span(static_cast<const uint8_t*>(blob->GetBufferPointer()), blob->GetBufferSize()); };
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11InputLayout> layout;
  const D3D11_INPUT_ELEMENT_DESC element = {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0};
  REQUIRE(SUCCEEDED(device->CreateVertexShader(game_code->GetBufferPointer(), game_code->GetBufferSize(), nullptr, &vertex_shader)));
  REQUIRE(SUCCEEDED(device->CreateInputLayout(&element, 1, game_code->GetBufferPointer(), game_code->GetBufferSize(), &layout)));
  ComPtr<ID3D11InputLayout> other_layout;
  REQUIRE(SUCCEEDED(device->CreateInputLayout(&element, 1, game_code->GetBufferPointer(), game_code->GetBufferSize(), &other_layout)) && other_layout != layout);

  // The stand-in helper: every request taken; what it was given is read from the shared block once Trace is back.
  auto& bridge = bridge_api::bridge;
  static bridge_api::Shared shared;
  static bridge_api::RtMaterialData material_data;
  ComPtr<ID3D11Device5> device5;
  REQUIRE(SUCCEEDED(device.As(&device5)) && SUCCEEDED(device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(bridge.fence.ReleaseAndGetAddressOf()))));
  bridge.shared = &shared;
  bridge.material_data = &material_data;
  shared.ready = 1;
  bridge.request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  bridge.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  bridge.process = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  bridge.width = WIDTH;
  bridge.height = HEIGHT;
  bridge.input_width = WIDTH;
  bridge.input_height = HEIGHT;
  bridge.ray_tracing = true;
  static std::atomic_uint32_t helper_takes = 1;  // 0: a request it answers and does not carry out
  std::thread helper([&] {
    while (WaitForSingleObject(bridge.request, INFINITE) == WAIT_OBJECT_0) {
      shared.evaluated = helper_takes;
      shared.done_value = shared.value;
      SetEvent(bridge.done);
    }
  });
  helper.detach();  // the process ends with _Exit

  // The known writer: a rigid family's colour map at t0 with s0, and no constants: the table's part alone, not the decode's.
  const auto family = material::FamilyOf(KNOWN_WRITER);
  REQUIRE(family);
  {
    material::Map map = {.family = *family};
    map.textures.fill(material::NO_SLOT);
    map.samplers.fill(material::NO_SLOT);
    map.places.fill(material::NO_PLACE);
    map.textures[static_cast<size_t>(material::Role::DIFFUSE)] = 0;
    map.samplers[static_cast<size_t>(material::Role::DIFFUSE)] = 0;
    const std::unique_lock lock(material::internal::maps_mutex);
    material::internal::maps.insert_or_assign(KNOWN_WRITER, map);
    map.form = MATERIAL_KIND_RIGID;
    material::internal::maps.insert_or_assign(FORM_WRITER, map);
    map.form = MATERIAL_KIND_BLEND;
    map.textures[static_cast<size_t>(material::Role::DIFFUSE)] = material::NO_SLOT;
    material::internal::maps.insert_or_assign(NO_MAP_WRITER, map);
  }

  constexpr uint32_t HOUSE_SHADER = 0x57EA4ED0;
  constexpr uint32_t FLAG_SHADER = 0x57EA4ED3;
  constexpr uint32_t TREE_SHADER = 0x57EA4ED4;
  constexpr uint32_t BLEND_SHADER = 0x57EA4ED5;
  constexpr uint32_t GRASS_SHADER = 0x57EA4ED6;
  constexpr uint32_t BUSH_SHADER = 0x57EA4ED7;
  const std::array<core::SceneShader, 8> shaders = {{
      {.hash = HOUSE_SHADER, .capture_shader = code_of(capture_code), .rows_shader = code_of(rows_code)},
      {.hash = 0x57EA4ED1, .capture_shader = code_of(capture_code), .dynamic = true, .sun_facing = true},
      {.hash = 0x57EA4ED2, .capture_shader = code_of(capture_code), .dynamic = true},
      {.hash = FLAG_SHADER, .capture_shader = code_of(capture_code), .dynamic = true, .every_draw = true},
      {.hash = TREE_SHADER, .capture_shader = code_of(capture_code), .rows_shader = code_of(rows_code), .upright_rows_shader = code_of(rows_code),
       .rest_shaders = {code_of(capture_code), code_of(capture_code)}, .plant_facts_shader = code_of(facts_code), .sways = true},
      {.hash = BLEND_SHADER, .capture_shader = code_of(capture_code), .rows_shader = code_of(rows_code)},
      {.hash = GRASS_SHADER, .capture_shader = code_of(capture_code), .rows_shader = code_of(rows_code), .foliage = true, .grass = true},
      {.hash = BUSH_SHADER, .capture_shader = code_of(capture_code), .rows_shader = code_of(rows_code)},
  }};
  const std::array<material::ValuesShaders, 18> values = {{
      {.hash = HOUSE_SHADER, .layout = material::Layout::RIGID, .capture = code_of(corner_values_code), .rows = code_of(row_values_code)},
      {.hash = FLAG_SHADER, .layout = material::Layout::CLOTH, .capture = code_of(corner_values_code)},
      {.hash = TREE_SHADER, .layout = material::Layout::BRANCH, .rest = {code_of(ground_values_code), code_of(upright_values_code)}, .rows = code_of(row_values_code), .upright_rows = code_of(row_values_code)},
      {.hash = BLEND_SHADER, .layout = material::Layout::BLEND, .capture = code_of(corner_values_code), .rows = code_of(row_values_code)},
      {.hash = GRASS_SHADER, .layout = material::Layout::GRASS, .capture = code_of(corner_values_code), .rows = code_of(row_values_code)},
      {.hash = BUSH_SHADER, .layout = material::Layout::CAMPAIGN_VEGETATION, .capture = code_of(corner_values_code)},
      {.hash = OWN_RIGID, .layout = material::Layout::RIGID, .capture = __rt_capture_rigid_sm3_values},
      {.hash = OWN_BLEND, .layout = material::Layout::BLEND, .capture = __rt_capture_rigid_blend_sm3_values},
      {.hash = OWN_BRANCH, .layout = material::Layout::BRANCH, .rest = {__rt_capture_branch_rest_ground_values, __rt_capture_branch_rest_upright_values}},
      {.hash = OWN_LEAF, .layout = material::Layout::LEAF, .rest = {__rt_capture_leaf_rest_ground_values, __rt_capture_leaf_rest_upright_values}},
      {.hash = OWN_CAMPAIGN_TREE, .layout = material::Layout::CAMPAIGN_TREE, .capture = __rt_capture_campaign_tree_values},
      {.hash = OWN_GRASS, .layout = material::Layout::GRASS, .capture = __rt_capture_grass_sm4_values},
      {.hash = OWN_CAMPAIGN_VEGETATION, .layout = material::Layout::CAMPAIGN_VEGETATION, .capture = __rt_capture_campaign_vegetation_values},
      {.hash = OWN_RIGID_MS, .layout = material::Layout::RIGID, .capture = __rt_capture_rigid_sm41_values},
      {.hash = OWN_CUT_OUT, .layout = material::Layout::RIGID, .capture = __rt_capture_rigid_cut_out_sm3_values},
      {.hash = OWN_CUT_OUT_MS, .layout = material::Layout::RIGID, .capture = __rt_capture_rigid_cut_out_sm41_values},
      {.hash = OWN_TERRAIN_BLEND, .layout = material::Layout::RIGID, .capture = __rt_capture_rigid_terrain_blend_sm3_values},
      {.hash = OWN_WIND_BLEND, .layout = material::Layout::BLEND, .capture = __rt_capture_rigid_blend_wind_sm3_values},
  }};
  material::surfaces.row = 1.f;
  material::surfaces.Install(values, __rt_surface_constants);
  core::InstallScene(shaders, {.camera = [](ID3D11Buffer*, core::Camera*) { return true; },
                               .render_size = [] { return std::array<UINT, 2>{WIDTH, HEIGHT}; }});
  auto& runtime = core::internal::runtime;

  // The bound pixel shader as ReShade's own list state has it.
  static state::internal::CommandListState<reshade::api::device_api::d3d11> bound;
  static std::array<pipeline::PipelineInfo, 4> writers;
  writers[0].shader_details.push_back({.shader_hash = UNKNOWN_WRITER, .stage = reshade::api::pipeline_stage::pixel_shader});
  writers[1].shader_details.push_back({.shader_hash = KNOWN_WRITER, .stage = reshade::api::pipeline_stage::pixel_shader});
  writers[2].shader_details.push_back({.shader_hash = FORM_WRITER, .stage = reshade::api::pipeline_stage::pixel_shader});
  writers[3].shader_details.push_back({.shader_hash = NO_MAP_WRITER, .stage = reshade::api::pipeline_stage::pixel_shader});

  const auto present = [] { core::Update({.sun_shadows = true, .reflections = true, .sprite_shadows = true}); };
  // One draw of `object` by shaders[`shader`], with `look` and writers[`writer`] or (null) the unknown writer: the captures it added.
  const auto draw = [&](const Object& object, size_t shader, const Look* look, size_t writer = 1, ID3D11InputLayout* bound_layout = nullptr, UINT instances = 1,
                        D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, ID3D11Buffer* bound_indices = nullptr) {
    constexpr UINT STRIDE = 16;
    constexpr UINT OFFSET = 0;
    // Leaves count only where the game draws their colour.
    context->OMSetRenderTargets(shaders[shader].foliage ? 1 : 0, shaders[shader].foliage ? colour.GetAddressOf() : nullptr, depth.Get());
    context->VSSetShader(vertex_shader.Get(), nullptr, 0);
    context->VSSetConstantBuffers(0, 1, camera_buffer.GetAddressOf());
    context->IASetInputLayout(bound_layout != nullptr ? bound_layout : layout.Get());
    context->IASetPrimitiveTopology(topology);
    context->IASetVertexBuffers(0, 1, object.vertices.GetAddressOf(), &STRIDE, &OFFSET);
    context->IASetIndexBuffer(bound_indices != nullptr ? bound_indices : indices.Get(), DXGI_FORMAT_R16_UINT, 0);
    if (look != nullptr) {
      context->PSSetShaderResources(0, 1, look->view.GetAddressOf());
      context->PSSetSamplers(0, 1, look->sampler.GetAddressOf());
    }
    bound.snapshot.bound_pipeline_infos[PIXEL_STAGE] = &writers[look != nullptr ? writer : 0];
    const auto captures = [&] {
      const std::unique_lock lock(runtime.mutex);
      return runtime.captures.size();
    };
    const size_t before = captures();
    action::CommandContext<action::DrawIndexedArguments> command = {
        .cmd_list = &cmd_list,
        .arguments = {.index_count = object.corners, .instance_count = instances, .first_index = 0, .vertex_offset = 0, .first_instance = 0},
        .bound_state_cache = &bound.handle};
    core::internal::Capture(command, shaders[shader]);
    context->ClearState();
    return captures() - before;
  };
  const auto trace = [&] {
    runtime.sets_wait = false;  // Not in the wait for a new scene's meshes (tw_first_ray_pictures).
    core::Trace(context.Get(), nullptr, core::Camera{});
    const std::unique_lock lock(runtime.mutex);
    REQUIRE(runtime.traced_frame == runtime.frame);
  };

  // What the last request says.
  const auto capture_of = [&](const Object& object) {
    const auto end = shared.rt_captures + shared.rt_capture_count;
    return static_cast<uint32_t>(std::ranges::find(shared.rt_captures, end, object.corners, &bridge_api::RtCapture::vertex_count) - shared.rt_captures);
  };
  const auto material_of = [&](uint32_t word) {
    const uint32_t number = word & bridge_api::RT_SURFACE_NUMBER;
    return number != 0 && number <= shared.rt_surface_count ? material_data.surfaces[number - 1].material : UINT32_MAX;
  };
  const auto colour_map_of = [&](uint32_t word) {
    const uint32_t record = material_of(word);
    return record < shared.rt_material_count ? material_data.materials[record].textures[MATERIAL_MAP_DIFFUSE] : 0u;
  };
  // `count` rows of four words out of `buffer`, from its `first`th on.
  const auto read_back = [&](ID3D11Buffer* buffer, UINT first, UINT count) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = count * 16, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Buffer> staging;
    REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, nullptr, &staging)));
    const D3D11_BOX box = {first * 16, 0, 0, (first + count) * 16, 1, 1};
    context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, buffer, 0, &box);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
    const std::span read(static_cast<const std::array<uint32_t, 4>*>(mapped.pData), count);
    std::vector<std::array<uint32_t, 4>> rows(read.begin(), read.end());
    context->Unmap(staging.Get(), 0);
    return rows;
  };
  // The corner values of `capture` from `first` on are `object`'s own, all of them, in their order, instance after instance.
  const auto values_own = [&](const Object& object, uint32_t capture, ID3D11Buffer* corner_values, uint32_t first, uint32_t instances) {
    const uint32_t corners = object.corners * instances;
    const auto rows = read_back(corner_values, first * 2, corners * 2);
    uint32_t own = 0;
    for (uint32_t corner = 0; corner < corners; ++corner) {
      const auto& low = rows[size_t{corner} * 2];
      own += (low[0] == std::bit_cast<uint32_t>(object.number) && low[1] == corner % object.corners && low[2] == corner / object.corners) ? 1u : 0u;
    }
    std::printf("  mesh %.0f: capture %u of %u, its values from corner %u on: %u of %u its own\n", object.number, capture, shared.rt_capture_count, first, own, corners);
    return own == corners;
  };
  // Those at the place the request names for `object`'s capture.
  const auto corners_own = [&](const Object& object) {
    const uint32_t capture = capture_of(object);
    if (capture == shared.rt_capture_count) return false;
    const uint32_t first = shared.rt_capture_values[capture];
    return first != bridge_api::RT_NO_CORNERS && values_own(object, capture, material::surfaces.VertexValues(), first, 1);
  };
  const auto placement_of = [&](uint64_t key) {
    const auto end = shared.rt_placements + shared.rt_placement_count;
    const auto found = std::ranges::find(shared.rt_placements, end, key, &bridge_api::RtPlacement::key);
    return found != end ? found : nullptr;
  };
  const auto held_of = [&](uint64_t key) {
    const std::unique_lock lock(runtime.mutex);
    const auto known = runtime.known.find(key);
    REQUIRE(known != runtime.known.end());
    return known->second.held;
  };

  // The device's objects are made at the first draw; the frames after it carry materials.
  present();
  REQUIRE(draw(warm_up, 0, &wrapped) == 1);
  trace();
  // The stand-in helper never answers the textures' lists: the wait for the cut-outs' masks runs out before the first cell
  // (hit_texture_pages.hpp MasksOnTheirWay; test/tw_rt_mesh_reuse M1 has its length).
  for (uint32_t list = 0; list < twattila::hit_textures::PROBE_LISTS; ++list) {
    present();
    core::Trace(context.Get(), nullptr, core::Camera{});
  }
  present();
  REQUIRE(material::surfaces.On());

  cell = "order";
  REQUIRE(draw(card, 1, nullptr) == 1);
  REQUIRE(draw(first_house, 0, &wrapped) == 1);
  REQUIRE(draw(second_house, 0, &mirrored) == 1);
  REQUIRE(draw(second_house, 0, &bordered) == 0);
  REQUIRE(draw(unit, 2, nullptr) == 1);
  trace();
  REQUIRE(shared.rt_capture_count == 4 && shared.rt_placement_count == 1);
  const uint64_t second_key = shared.rt_captures[capture_of(second_house)].key;
  Bar("the card, drawn first, goes last", capture_of(card) == 3 && (shared.rt_captures[3].flags & bridge_api::RT_SUN_ONLY) != 0u);
  Bar("the first house's corners are its own", corners_own(first_house));
  Bar("the second house's corners are its own", corners_own(second_house));
  Bar("the first house has its own material", colour_map_of(shared.rt_capture_surfaces[capture_of(first_house)]) == wrapped.Word());
  Bar("the second house has its own material", colour_map_of(shared.rt_capture_surfaces[capture_of(second_house)]) == mirrored.Word());
  for (const Object* other : {&card, &unit}) {
    Bar(other == &card ? "the card has none" : "the unit has none",
        shared.rt_capture_surfaces[capture_of(*other)] == 0u && shared.rt_capture_values[capture_of(*other)] == bridge_api::RT_NO_CORNERS);
  }
  Bar("the second house's second draw has its own material", shared.rt_placements[0].key == second_key && colour_map_of(shared.rt_placements[0].surface) == bordered.Word());
  const uint32_t mirrored_material = material_of(shared.rt_capture_surfaces[capture_of(second_house)]);
  const uint32_t bordered_material = material_of(shared.rt_placements[0].surface);
  const auto holds = [&](uint32_t record) {
    const auto held = held_of(second_key).materials;
    return std::ranges::find(held, record) != held.end();
  };
  Bar("the second house holds both", held_of(second_key).corners && held_of(second_key).materials.size() == 2 && holds(mirrored_material) && holds(bordered_material));
  const uint32_t mirrored_texture = mirrored.Word() & MATERIAL_TEXTURE_NUMBER;
  const uint32_t bordered_texture = bordered.Word() & MATERIAL_TEXTURE_NUMBER;

  cell = "bare";
  present();
  REQUIRE(draw(bare_house, 0, nullptr) == 1);
  trace();
  REQUIRE(shared.rt_capture_count == 1 && shared.rt_surface_count == 0);
  const uint64_t bare_key = shared.rt_captures[0].key;
  Bar("no surface in the request: no corners noted", !held_of(bare_key).corners);
  present();
  REQUIRE(draw(bare_house, 0, &wrapped) == 0);
  REQUIRE(draw(second_house, 0, &mirrored) == 0);
  trace();
  REQUIRE(placement_of(bare_key) != nullptr && placement_of(second_key) != nullptr);
  Bar("its next draw has its material and brings its values", colour_map_of(placement_of(bare_key)->surface) == wrapped.Word() && shared.rt_added_count == 1
                                                                 && shared.rt_added_corners[0].key == bare_key
                                                                 && values_own(bare_house, 0, material::surfaces.VertexValues(), shared.rt_added_corners[0].first_corner, 1));
  Bar("CONTROL: another house has its own already", colour_map_of(placement_of(second_key)->surface) == mirrored.Word());

  cell = "again";
  present();
  for (void* listener : event_lists[static_cast<size_t>(api_event::destroy_resource)]) {
    reinterpret_cast<reshade::addon_event_traits<api_event::destroy_resource>::decl>(listener)(&device_proxy, {reinterpret_cast<uintptr_t>(second_house.vertices.Get())});
  }
  REQUIRE(draw(second_house, 0, &wrapped) == 1);
  REQUIRE(draw(second_house, 0, &bordered) == 0);
  trace();
  REQUIRE(shared.rt_capture_count == 1 && shared.rt_placement_count == 1);
  Bar("captured again: its corners are its own", corners_own(second_house));
  Bar("its second draw has its own material", colour_map_of(shared.rt_placements[0].surface) == bordered.Word());
  Bar("its new record holds both and none of before", held_of(second_key).corners && held_of(second_key).materials.size() == 2 && holds(bordered_material)
                                                          && holds(material_of(shared.rt_capture_surfaces[0])) && !holds(mirrored_material));
  present();
  Bar("CONTROL: not captured once more", draw(second_house, 0, &wrapped) == 0);
  trace();

  cell = "stays";
  auto& pages = twattila::hit_textures::pages;
  for (uint32_t frame = 0; frame < 1000; ++frame) {
    present();
    REQUIRE(draw(second_house, 0, &wrapped) == 0);
    trace();
  }
  Bar("the texture of its material that is not drawn any more is still there", pages.Keep(bordered_texture));
  Bar("CONTROL: the one that no record holds is not", !pages.Keep(mirrored_texture));

  cell = "grey";
  present();
  REQUIRE(draw(grey_house, 0, &wrapped, 3) == 1);
  REQUIRE(draw(hollow_house, 0, &hollow) == 1);
  trace();
  const auto record_of = [&](const Object& object) {
    const uint32_t record = material_of(shared.rt_capture_surfaces[capture_of(object)]);
    REQUIRE(record < shared.rt_material_count);
    return material_data.materials[record];
  };
  Bar("no colour map in the shader: the floor in a hit's colour without textures", record_of(grey_house).form == MATERIAL_KIND_FLOOR && record_of(grey_house).textures[MATERIAL_MAP_DIFFUSE] == 0xFFFFu);
  Bar("CONTROL: a colour map's slot that is empty: 0", record_of(hollow_house).textures[MATERIAL_MAP_DIFFUSE] == 0u);

  cell = "layouts";
  // As the game makes an input layout at `made`.
  const auto make = [&](const std::vector<RecordedInput>& inputs, const void* made) {
    std::vector<reshade::api::input_element> elements;
    for (const auto& [semantic, index, format] : inputs) elements.push_back({.semantic = semantic, .semantic_index = index, .format = static_cast<reshade::api::format>(format)});
    const reshade::api::pipeline_subobject part = {.type = reshade::api::pipeline_subobject_type::input_layout, .count = static_cast<uint32_t>(elements.size()), .data = elements.data()};
    pipeline::PipelineInfo info = {.pipeline = {reinterpret_cast<uintptr_t>(made)}, .device = &device_proxy};
    material::internal::OnInitPipeline(&info, 1, &part);
  };
  const auto exact = [&](const std::vector<RecordedInput>& inputs, material::Layout kind) {
    static const char place = 0;
    make(inputs, &place);
    return material::ExactInputs(&place, kind);
  };
  for (const auto& [name, kind, inputs] : RECORDED) {
    Bar(std::format("{} vectors are kept exactly", name).c_str(), exact(inputs, kind));
    uint32_t packed_inputs = 0;
    uint32_t caught = 0;
    for (const auto& packed : material::PACKED_INPUTS) {
      if (packed.layout != kind) continue;
      ++packed_inputs;
      auto changed = inputs;
      const auto input = std::ranges::find_if(changed, [&](const RecordedInput& candidate) { return packed.semantic == candidate.semantic && packed.index == candidate.index; });
      if (input == changed.end()) continue;
      input->format = DXGI_FORMAT_R32G32B32A32_FLOAT;
      const bool other_format = exact(changed, kind);
      changed.erase(input);
      caught += !other_format && !exact(changed, kind) ? 1u : 0u;
    }
    Bar(std::format("CONTROL: {} are not, with any of the {} in another format or gone", name, packed_inputs).c_str(), packed_inputs != 0 && caught == packed_inputs);
  }
  auto inexact = RECORDED[0].inputs;
  inexact[3].format = DXGI_FORMAT_R8G8B8A8_SNORM;  // NORMAL1
  make(RECORDED[0].inputs, layout.Get());
  make(inexact, other_layout.Get());
  present();
  REQUIRE(draw(exact_house, 0, &wrapped, 2) == 1);
  REQUIRE(draw(inexact_house, 0, &wrapped, 2, other_layout.Get()) == 1);
  trace();
  Bar("a draw with the game's layout has its writer's form", record_of(exact_house).form == MATERIAL_KIND_RIGID);
  Bar("CONTROL: with a normal in another format the floor's, and its colour map", record_of(inexact_house).form == MATERIAL_KIND_FLOOR && record_of(inexact_house).textures[MATERIAL_MAP_DIFFUSE] == wrapped.Word());

  cell = "lost";
  present();
  pages.ReleaseAll();
  {
    const std::unique_lock lock(runtime.mutex);
    core::internal::KeepMasks();
  }
  REQUIRE(draw(second_house, 0, &wrapped) == 1);
  trace();
  Bar("captured again as the same mesh", (shared.rt_captures[capture_of(second_house)].flags & bridge_api::RT_NEW_MESH) == 0u);
  present();
  for (void* listener : event_lists[static_cast<size_t>(api_event::destroy_resource)]) {
    reinterpret_cast<reshade::addon_event_traits<api_event::destroy_resource>::decl>(listener)(&device_proxy, {reinterpret_cast<uintptr_t>(second_house.vertices.Get())});
  }
  REQUIRE(draw(second_house, 0, &wrapped) == 1);
  trace();
  Bar("CONTROL: with its buffer gone as a new one", (shared.rt_captures[capture_of(second_house)].flags & bridge_api::RT_NEW_MESH) != 0u);

  cell = "waits";
  present();
  {
    const std::unique_lock lock(runtime.mutex);
    auto& house = runtime.known.at(second_key);
    house.gone = true;
    house.captured_again = false;
    house.reshaped = true;
    runtime.waiting[1] = {.first_frame = runtime.frame, .last_frame = runtime.frame, .triangles = 1};
  }
  REQUIRE(draw(second_house, 0, &bordered) == 0);
  trace();
  REQUIRE(placement_of(second_key) != nullptr);
  Bar("placed with its draw's material, which its record holds", colour_map_of(placement_of(second_key)->surface) == bordered.Word() && holds(material_of(placement_of(second_key)->surface)));

  cell = "moving";
  // The one capture with `object`'s corners `instances` times over has a surface of what moves, with `look`'s colour map, whose corners are its own.
  const auto moving_own = [&](const Object& object, const Look& look, uint32_t instances) {
    const auto end = shared.rt_captures + shared.rt_capture_count;
    const auto capture = static_cast<uint32_t>(std::ranges::find(shared.rt_captures, end, object.corners * instances, &bridge_api::RtCapture::vertex_count) - shared.rt_captures);
    if (capture == shared.rt_capture_count) return false;
    const uint32_t number = shared.rt_capture_surfaces[capture];
    if (number <= bridge_api::RT_SURFACES || number - bridge_api::RT_SURFACES > shared.rt_moving_surface_count) return false;
    const bridge_api::RtSurface& surface = material_data.surfaces[number - 1];
    return surface.instance_corners == object.corners && surface.material < shared.rt_material_count
           && material_data.materials[surface.material].textures[MATERIAL_MAP_DIFFUSE] == look.Word()
           && values_own(object, capture, material::surfaces.MovingValues(), surface.first_value, instances);
  };
  present();
  REQUIRE(draw(flag, 3, &wrapped) == 1);
  Bar("a unit behind a flag does not join it", draw(unit, 2, nullptr) == 1);
  Bar("CONTROL: a unit behind a unit does", draw(joining_unit, 2, nullptr) == 0);
  size_t own_captures = draw(other_flag, 3, &mirrored);
  own_captures += draw(cart, 0, &bordered, 1, nullptr, 3);
  Bar("nor does another flag, nor a cart", own_captures == 2);
  REQUIRE(draw(last_unit, 2, nullptr) == 1);
  trace();
  Bar("the first flag has its own surface, material and corners", moving_own(flag, wrapped, 1));
  Bar("so has the second", moving_own(other_flag, mirrored, 1));
  Bar("so has the cart, for its three instances", moving_own(cart, bordered, 3));
  const uint32_t unit_capture = capture_of(last_unit);
  Bar("the unit has none", unit_capture != shared.rt_capture_count && shared.rt_capture_surfaces[unit_capture] == 0u && shared.rt_capture_values[unit_capture] == bridge_api::RT_NO_CORNERS);
  bool rows_own = false;
  const auto captures_end = shared.rt_captures + shared.rt_capture_count;
  if (const auto capture = std::ranges::find(shared.rt_captures, captures_end, cart.corners * 3, &bridge_api::RtCapture::vertex_count); capture != captures_end) {
    if (const uint32_t first = shared.rt_capture_values[capture - shared.rt_captures]; first != bridge_api::RT_NO_CORNERS) {
      const auto words = read_back(material::surfaces.InstanceValues(), first * 4, 12);
      const uint32_t first_row = capture->first_vertex + capture->vertex_count;
      const auto rows = read_back(runtime.objects.captured.Get(), first_row, 12);
      // The next capture starts behind them: over one another, it is the card's order whose write stays.
      const auto next_capture = std::next(capture);
      rows_own = next_capture != captures_end && next_capture->first_vertex >= first_row + 12;
      for (uint32_t instance = 0; instance < 3; ++instance) {
        rows_own = rows_own && words[instance * 4] == std::array{std::bit_cast<uint32_t>(cart.number), 0u, instance, 0u}
                   && rows[(instance * 4) + 3] == std::array{std::bit_cast<uint32_t>(cart.number), std::bit_cast<uint32_t>(static_cast<float>(instance)), 0u, 0u};
      }
    }
  }
  Bar("the cart's instances have their own words, and their rows behind its corners", rows_own);

  present();
  REQUIRE(draw(flag, 3, &wrapped) == 1);
  trace();
  Bar("a flag alone brings materials", shared.rt_surface_count == 0 && shared.rt_moving_surface_count == 1 && moving_own(flag, wrapped, 1));

  // As the game draws its ropes: instances of one strip.
  present();
  constexpr uint32_t ROPES = 5;
  const uint32_t rope_corners = (rope.corners - 2) * 3;
  REQUIRE(draw(rope, 3, &wrapped, 1, nullptr, ROPES, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP) == 1);
  trace();
  const auto rope_values = read_back(material::surfaces.MovingValues(), 0, rope_corners * ROPES * 2);
  uint32_t rope_own = 0;
  for (uint32_t corner = 0; corner < rope_corners * ROPES; ++corner) {
    const auto& low = rope_values[size_t{corner} * 2];
    const uint32_t triangle = (corner % rope_corners) / 3;
    rope_own += (low[0] == std::bit_cast<uint32_t>(rope.number) && low[1] - triangle < 3 && low[2] == corner / rope_corners) ? 1u : 0u;
  }
  std::printf("  the rope: %u captures, %u surfaces, %u of %u corners in their place\n", shared.rt_capture_count, shared.rt_moving_surface_count, rope_own, rope_corners * ROPES);
  Bar("a rope's instances have their own corners, a strip's as a list's", rope_own == rope_corners * ROPES && shared.rt_captures[0].vertex_count == rope_corners * ROPES
                                                                             && shared.rt_capture_surfaces[0] == bridge_api::RT_SURFACES + 1
                                                                             && material_data.surfaces[bridge_api::RT_SURFACES].instance_corners == rope_corners);

  present();
  constexpr uint32_t FLAGS = 780;
  constexpr uint32_t FLAGS_FIT = bridge_api::RT_CAPTURES / 4 * 3;
  uint32_t flag_captures = 0;
  for (uint32_t drawn = 0; drawn < FLAGS; ++drawn) flag_captures += static_cast<uint32_t>(draw(flag, 3, &wrapped));
  trace();
  Bar("780 flags: 768 captures with a surface, the others joined in one without", flag_captures == FLAGS_FIT + 1 && shared.rt_capture_count == FLAGS_FIT + 1 && shared.rt_moving_surface_count == FLAGS_FIT
                                                                                      && shared.rt_capture_surfaces[FLAGS_FIT - 1] == bridge_api::RT_SURFACES + FLAGS_FIT && shared.rt_capture_surfaces[FLAGS_FIT] == 0u
                                                                                      && shared.rt_captures[FLAGS_FIT].vertex_count == (FLAGS - FLAGS_FIT) * flag.corners);

  // The unit's cluster set is made on a worker, some frames after its first draw; the flag's would be too.
  std::vector<uint8_t> cluster_data(bridge_api::RT_CLUSTER_DATA_BYTES);
  bridge.cluster_data = cluster_data.data();
  shared.rt_compact_ok = 1;
  for (uint32_t frame = 0; frame < 400 && (frame == 0 || shared.rt_compact_count == 0); ++frame) {
    present();
    draw(flag, 3, &wrapped);
    draw(unit, 2, nullptr);
    trace();
    Sleep(5);
  }
  // Its own set once more, should it have been the later one.
  for (uint32_t frame = 0; frame < 20; ++frame) {
    present();
    draw(flag, 3, &wrapped);
    draw(unit, 2, nullptr);
    trace();
    Sleep(5);
  }
  Bar("CONTROL: the unit is a compact draw", shared.rt_compact_count == 1 && shared.rt_compact[0].instances == 1);
  Bar("the flag stays a capture with its surface", shared.rt_capture_count == 1 && moving_own(flag, wrapped, 1));
  // Room for the unit's 12 vertices and 28 more: not for the flag's 33 corners, but for the 13 vertices of its band.
  for (uint32_t frame = 0; frame < 400 && (frame == 0 || shared.rt_compact_count < 2); ++frame) {
    present();
    {
      const std::unique_lock lock(runtime.mutex);
      runtime.dynamic_vertices = core::internal::MAX_DYNAMIC_VERTICES - 40;
    }
    draw(unit, 2, nullptr);
    draw(flag, 3, &wrapped, 1, nullptr, 1, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, band_indices.Get());
    trace();
    Sleep(5);
  }
  Bar("a flag without room for its whole triangles is a compact draw", shared.rt_compact_count == 2 && shared.rt_capture_count == 0 && shared.rt_moving_surface_count == 0);
  shared.rt_compact_ok = 0;
  bridge.cluster_data = nullptr;

  // The materials come while the scene stands (USFT, R-2987). The helper's word takes them away and gives them back.
  const auto refuse = [&](bool refused) { shared.rt_room = refused ? bridge_api::RT_ROOM_NO_MATERIALS : 0u; };
  const auto last_key = [&] {
    const std::unique_lock lock(runtime.mutex);
    return runtime.last_key;
  };
  const auto added_of = [&](uint64_t key) {
    const auto end = shared.rt_added_corners + shared.rt_added_count;
    const auto found = std::ranges::find(shared.rt_added_corners, end, key, &bridge_api::RtAddedCorners::key);
    return found != end ? found : nullptr;
  };
  // `object`'s values came once with the last request, beside its draw, and are its own.
  const auto added_own = [&](const Object& object, uint64_t key) {
    const auto* const added = added_of(key);
    return added != nullptr && std::ranges::count(std::span(shared.rt_added_corners).first(shared.rt_added_count), key, &bridge_api::RtAddedCorners::key) == 1
           && added->triangles == object.corners / 3 && values_own(object, capture_of(object), material::surfaces.VertexValues(), added->first_corner, 1);
  };
  struct Stander {
    const Object* object = nullptr;
    size_t shader = 0;
    uint64_t key = 0;
  };
  std::vector<Object> houses;
  for (uint32_t house = 0; house < 12; ++house) houses.push_back(object_of(20.f + static_cast<float>(house), (house + 1) * 3));
  const Object upright_tree = object_of(40.f, 18);
  const Object leaning_tree = object_of(41.f, 21);
  const Object blended_wall = object_of(42.f, 24);
  std::vector<Stander> standing;
  for (const Object& house : houses) standing.push_back({.object = &house, .shader = 0});
  standing.push_back({.object = &upright_tree, .shader = 4});
  standing.push_back({.object = &leaning_tree, .shader = 4});
  standing.push_back({.object = &blended_wall, .shader = 5});
  // Each once, the first house twice: the captures it added.
  const auto draw_standing = [&] {
    size_t captured = 0;
    for (Stander& stander : standing) {
      captured += draw(*stander.object, stander.shader, &wrapped);
      stander.key = last_key();
    }
    return captured + draw(houses[0], 0, &mirrored);
  };
  const auto in_turn = [&] {
    uint32_t count = 0;
    for (const Stander& stander : standing) {
      count += (stander.key + runtime.frame) % core::internal::PLACE_TURNS == 0 ? (stander.object == houses.data() ? 2u : 1u) : 0u;
    }
    return count;
  };

  cell = "joins";
  refuse(true);
  present();
  REQUIRE(!material::surfaces.On());
  // The trees' facts are read once the card has them: the leaning one is another mesh from then on.
  const auto facts_read = [&] {
    const std::unique_lock lock(runtime.mutex);
    return std::ranges::count_if(runtime.plants, [](const auto& plant) { return plant.second.read; }) >= 2;
  };
  size_t still_captured = 0;
  for (uint32_t frame = 0; frame < 16 || (frame < 400 && (still_captured != 0 || !facts_read())); ++frame) {
    present();
    still_captured = draw_standing();
    trace();
    Sleep(5);
  }
  REQUIRE(still_captured == 0 && shared.rt_added_count == 0 && shared.rt_surface_count == 0);
  cell = "rests";
  Bar("CONTROL: before the materials only those whose turn it is are placed", shared.rt_placement_count == in_turn() && in_turn() < standing.size());
  cell = "joins";
  refuse(false);
  present();
  REQUIRE(material::surfaces.On());
  const size_t meshes_before = runtime.known.size();
  Bar("the scene is not forgotten", !runtime.scene_gone && meshes_before >= standing.size());
  const size_t captured_on_return = draw_standing();
  trace();
  Bar("no capture goes out, and no mesh is new", captured_on_return == 0 && shared.rt_capture_count == 0 && runtime.known.size() == meshes_before);
  uint32_t joined = 0;
  uint32_t with_material = 0;
  for (const Stander& stander : standing) {
    joined += added_own(*stander.object, stander.key) ? 1u : 0u;
    const auto* const placed = placement_of(stander.key);
    with_material += (placed != nullptr && colour_map_of(placed->surface) == wrapped.Word() && held_of(stander.key).corners) ? 1u : 0u;
  }
  std::printf("  %u of %zu got their own values, %u their material; %u in the request\n", joined, standing.size(), with_material, shared.rt_added_count);
  Bar("each gets its own corners' values once", joined == standing.size() && shared.rt_added_count == standing.size());
  Bar("each is drawn with its material in that frame, and holds its values", with_material == standing.size());
  const auto stood_by = [&](uint64_t key) {
    const auto* const added = added_of(key);
    return added != nullptr ? read_back(material::surfaces.VertexValues(), added->first_corner * 2, 1)[0][3] : 0u;
  };
  Bar("a tree's values are those of the copy it stands by", stood_by(standing[12].key) == 11u && stood_by(standing[13].key) == 10u);

  cell = "rests";
  Bar("all of them are placed in that frame, the first house's second draw too, with its own material",
      shared.rt_placement_count == standing.size() + 1 && std::ranges::count(std::span(shared.rt_placements).first(shared.rt_placement_count), standing[0].key, &bridge_api::RtPlacement::key) == 2
          && colour_map_of(shared.rt_placements[shared.rt_placement_count - 1].surface) == mirrored.Word());
  present();
  REQUIRE(draw_standing() == 0);
  trace();
  Bar("the frame after it they rest again, and nothing is sent once more", shared.rt_placement_count == in_turn() && shared.rt_added_count == 0);
  Bar("CONTROL: those that are placed have their material", std::ranges::all_of(std::span(shared.rt_placements).first(shared.rt_placement_count),
                                                                               [](const bridge_api::RtPlacement& placed) { return placed.surface != 0u; }));

  // Nothing but these draws in the frames below: the others stand unseen.
  const auto come_back = [&] {
    refuse(true);
    present();
    refuse(false);
    present();
    REQUIRE(material::surfaces.On());
  };
  cell = "twice";
  come_back();
  REQUIRE(draw(houses[8], 0, &wrapped) == 0);
  for (void* listener : event_lists[static_cast<size_t>(api_event::destroy_resource)]) {
    reinterpret_cast<reshade::addon_event_traits<api_event::destroy_resource>::decl>(listener)(&device_proxy, {reinterpret_cast<uintptr_t>(houses[8].vertices.Get())});
  }
  REQUIRE(draw(houses[8], 0, &wrapped) == 1);
  trace();
  Bar("one captured behind its added values is sent once, by its capture", shared.rt_capture_count == 1 && shared.rt_added_count == 0 && corners_own(houses[8]) && held_of(standing[8].key).corners);

  cell = "lost";
  come_back();
  helper_takes = 0;
  REQUIRE(draw(houses[9], 0, &wrapped) == 0);
  runtime.sets_wait = false;
  core::Trace(context.Get(), nullptr, core::Camera{});
  REQUIRE(shared.rt_added_count == 1);
  Bar("a request the helper does not take leaves it without its values", !held_of(standing[9].key).corners);
  helper_takes = 1;
  present();
  REQUIRE(draw(houses[9], 0, &wrapped) == 0);
  trace();
  Bar("the next one brings them again", added_own(houses[9], standing[9].key) && held_of(standing[9].key).corners);

  cell = "whole";
  const Object grass = object_of(43.f, 27);
  const Object bush = object_of(44.f, 30);
  // Whether it is in the scene without its values; at rest between its turns the request says that it was drawn.
  const auto stands_bare = [&](uint64_t key) {
    const auto* const placement = placement_of(key);
    const auto drawn = std::span(shared.rt_drawn).first(shared.rt_drawn_count);
    const std::unique_lock lock(runtime.mutex);
    const auto known = runtime.known.find(key);
    return known != runtime.known.end() && !known->second.gone && !known->second.held.corners
           && (placement != nullptr ? placement->surface == 0u : std::ranges::find(drawn, key) != drawn.end());
  };
  refuse(true);
  uint64_t grass_key = 0;
  size_t came = 0;
  for (uint32_t frame = 0; frame < 8; ++frame) {
    present();
    came += draw(grass, 6, &wrapped);
    grass_key = last_key();
    came += draw(bush, 7, &wrapped);
    trace();
  }
  REQUIRE(came >= 2 && shared.rt_capture_count == 0 && stands_bare(grass_key) && stands_bare(last_key()));
  refuse(false);
  present();
  {
    // Room for the grass alone.
    const std::unique_lock lock(runtime.mutex);
    material::surfaces.TakeCorners((bridge_api::RT_VERTEX_VALUES / 4 * 3) - 40);
  }
  const size_t grass_captured = draw(grass, 6, &wrapped);
  const size_t bush_captured = draw(bush, 7, &wrapped);
  const uint64_t bush_key = last_key();
  trace();
  Bar("a grass is captured whole once more, over the one that stands", grass_captured == 1 && shared.rt_capture_count == 1 && corners_own(grass)
                                                                           && (shared.rt_captures[0].flags & bridge_api::RT_NEW_MESH) == 0u);
  Bar("without room for both the campaign's plant stands in its place, without a material", bush_captured == 0 && shared.rt_added_count == 0 && stands_bare(bush_key));
  present();
  const size_t grass_again = draw(grass, 6, &wrapped);
  const size_t bush_next = draw(bush, 7, &wrapped);
  trace();
  Bar("the plant's turn is the next frame, the grass is not captured again", grass_again == 0 && bush_next == 1 && corners_own(bush) && held_of(grass_key).corners && held_of(bush_key).corners);
  come_back();
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.waiting[1] = {.first_frame = runtime.frame, .last_frame = runtime.frame, .triangles = 1};
  }
  const size_t grass_waits = draw(grass, 6, &wrapped);
  trace();
  Bar("while others wait for the helper's room it stands in its place", grass_waits == 0 && placement_of(grass_key) != nullptr && placement_of(grass_key)->surface == 0u);
  present();
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.waiting.clear();
  }
  const size_t grass_in = draw(grass, 6, &wrapped);
  trace();
  Bar("and comes in with its values behind them", grass_in == 1 && corners_own(grass) && held_of(grass_key).corners);

  cell = "share";
  // 3 M corners that stand, twenty meshes of 150,000, and in each frame one more of 450,000 that is new.
  constexpr uint32_t WALL_CORNERS = 150000;
  constexpr uint32_t WALLS = 20;
  constexpr uint32_t NEW_CORNERS = 450000;
  std::vector<uint16_t> many_values(NEW_CORNERS);
  for (size_t index = 0; index < many_values.size(); ++index) many_values[index] = static_cast<uint16_t>(index % MOST_CORNERS);
  const auto many_indices = buffer_of(D3D11_BIND_INDEX_BUFFER, std::span(reinterpret_cast<const uint8_t*>(many_values.data()), many_values.size() * 2));
  std::vector<Object> walls;
  for (uint32_t wall = 0; wall < WALLS; ++wall) {
    walls.push_back(object_of(50.f + static_cast<float>(wall), MOST_CORNERS));
    walls.back().corners = WALL_CORNERS;
  }
  std::vector<uint64_t> wall_keys(WALLS);
  const auto draw_walls = [&] {
    size_t captured = 0;
    for (uint32_t wall = 0; wall < WALLS; ++wall) {
      captured += draw(walls[wall], 0, &wrapped, 1, nullptr, 1, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, many_indices.Get());
      wall_keys[wall] = last_key();
    }
    return captured;
  };
  const auto walls_with_values = [&] {
    return static_cast<uint32_t>(std::ranges::count_if(wall_keys, [&](uint64_t key) { return held_of(key).corners; }));
  };
  const auto walls_drawn = [&] {
    const std::unique_lock lock(runtime.mutex);
    return std::ranges::all_of(wall_keys, [&](uint64_t key) { return runtime.known.at(key).frame == runtime.frame && !runtime.known.at(key).gone; });
  };
  // The first and the last corners of each that got its values in the last request.
  const auto walls_own = [&] {
    for (uint32_t wall = 0; wall < WALLS; ++wall) {
      const auto* const added = added_of(wall_keys[wall]);
      if (added == nullptr) continue;
      for (const uint32_t first : {0u, WALL_CORNERS - 24}) {
        const auto rows = read_back(material::surfaces.VertexValues(), (added->first_corner + first) * 2, 24 * 2);
        for (uint32_t corner = 0; corner < 24; ++corner) {
          if (rows[size_t{corner} * 2][0] != std::bit_cast<uint32_t>(walls[wall].number) || rows[size_t{corner} * 2][1] != (first + corner) % MOST_CORNERS) return false;
        }
      }
    }
    return true;
  };
  refuse(true);
  present();
  const size_t walls_captured = draw_walls();
  trace();
  REQUIRE(walls_captured == WALLS && shared.rt_capture_count == WALLS);
  refuse(false);
  bool new_ones_in = true;
  bool share_kept = true;
  bool none_missing = true;
  bool their_own = true;
  std::vector<Object> new_ones;
  uint32_t frames = 0;
  for (; frames < 8 && (frames == 0 || walls_with_values() < WALLS); ++frames) {
    {
      const std::unique_lock lock(runtime.mutex);
      runtime.values_budget_time = std::chrono::steady_clock::now() - std::chrono::milliseconds(50);  // the budget's longest frame: 1.5 M triangles
    }
    present();
    new_ones.push_back(object_of(80.f + static_cast<float>(frames), MOST_CORNERS));
    new_ones.back().corners = NEW_CORNERS;
    const size_t again = draw_walls();
    new_ones_in = new_ones_in && draw(new_ones.back(), 0, &wrapped, 1, nullptr, 1, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, many_indices.Get()) == 1;
    trace();
    uint32_t added_corners = 0;
    for (const auto& added : std::span(shared.rt_added_corners).first(shared.rt_added_count)) added_corners += added.triangles * 3;
    std::printf("  frame %u: %u meshes with %u corners got their values, %u captures\n", frames, shared.rt_added_count, added_corners, shared.rt_capture_count);
    new_ones_in = new_ones_in && shared.rt_capture_values[capture_of(new_ones.back())] != bridge_api::RT_NO_CORNERS;
    share_kept = share_kept && added_corners <= bridge_api::RT_VERTEX_VALUES / 4 * 3;
    none_missing = none_missing && again == 0 && walls_drawn();
    their_own = their_own && walls_own();
  }
  Bar("the new mesh of each frame comes in with its values", new_ones_in);
  Bar("at most three quarters of the list go to those that stand", share_kept);
  Bar("all of them have their values after two frames, their own", frames == 2 && walls_with_values() == WALLS && their_own);
  Bar("none is missing in any of these frames", none_missing);
  come_back();
  bool budget_kept = true;
  uint32_t budget_frames = 0;
  for (; budget_frames < 30 && (budget_frames == 0 || walls_with_values() < WALLS); ++budget_frames) {
    {
      const std::unique_lock lock(runtime.mutex);
      runtime.values_budget_time = std::chrono::steady_clock::now() + std::chrono::hours(1);  // the budget's shortest frame: 125,000 triangles
    }
    present();
    draw_walls();
    trace();
    budget_kept = budget_kept && shared.rt_added_count == std::min(3u, WALLS - (budget_frames * 3));
  }
  Bar("within 30 M triangles a second: three a frame at 240 frames a second", budget_kept && budget_frames == 7 && walls_with_values() == WALLS);

  cell = "pause";
  come_back();
  Bar("CONTROL: the helper's word leaves the scene", !runtime.scene_gone && !runtime.known.empty());
  material::surfaces.row = 0.f;
  present();
  REQUIRE(!material::surfaces.On());
  material::surfaces.row = 1.f;
  present();
  Bar("behind the player's pause it comes in anew", material::surfaces.On() && runtime.scene_gone && runtime.known.empty());
  REQUIRE(draw(houses[0], 0, &wrapped) == 1);
  trace();
  REQUIRE(!runtime.scene_gone);
  ++bridge.restarts;
  present();
  Bar("with another helper too", material::surfaces.On() && runtime.scene_gone && runtime.known.empty());
  // A scene that begins, as rt_core.hpp's own ForgetScene leaves it, and two frames of it.
  const auto begin_scene = [&] {
    {
      const std::unique_lock lock(runtime.mutex);
      material::surfaces.ForgetScene();
      runtime.known.clear();
      runtime.scene_gone = true;
    }
    size_t captured = 0;
    for (uint32_t frame = 0; frame < 2; ++frame) {
      present();
      captured += draw(houses[0], 0, &wrapped);
      trace();
    }
    REQUIRE(captured == 1 && !runtime.scene_gone);
  };
  begin_scene();
  come_back();
  Bar("CONTROL: with the materials on from the scene's start nothing comes in twice, behind the helper's wait neither",
      !runtime.scene_gone && runtime.known.size() == 1 && draw(houses[0], 0, &wrapped) == 0);
  material::surfaces.row = 0.f;
  present();
  begin_scene();
  REQUIRE(!material::surfaces.On());
  material::surfaces.row = 1.f;
  present();
  Bar("asked for the first time in the middle of a battle it comes in anew", material::surfaces.On() && runtime.scene_gone && runtime.known.empty());

  cell = "own";
  // The game's own meshes' capture versions with the values, once by one instance and once by another (turned, scaled, moved otherwise).
  struct Version {
    const char* name = nullptr;
    uint32_t hash = 0;
    int rest = -1;
    std::span<const uint8_t> code;
  };
  const std::array<Version, 14> versions = {{
      {"a rigid object's", OWN_RIGID, -1, __rt_capture_rigid_sm3_values},
      {"a blend's", OWN_BLEND, -1, __rt_capture_rigid_blend_sm3_values},
      {"a branch's along the ground", OWN_BRANCH, 0, __rt_capture_branch_rest_ground_values},
      {"an upright branch's", OWN_BRANCH, 1, __rt_capture_branch_rest_upright_values},
      {"a leaf's along the ground", OWN_LEAF, 0, __rt_capture_leaf_rest_ground_values},
      {"an upright leaf's", OWN_LEAF, 1, __rt_capture_leaf_rest_upright_values},
      {"a campaign tree's", OWN_CAMPAIGN_TREE, -1, __rt_capture_campaign_tree_values},
      {"grass's", OWN_GRASS, -1, __rt_capture_grass_sm4_values},
      {"a campaign plant's", OWN_CAMPAIGN_VEGETATION, -1, __rt_capture_campaign_vegetation_values},
      {"a rigid object's under MSAA", OWN_RIGID_MS, -1, __rt_capture_rigid_sm41_values},
      {"a cut-out's", OWN_CUT_OUT, -1, __rt_capture_rigid_cut_out_sm3_values},
      {"a cut-out's under MSAA", OWN_CUT_OUT_MS, -1, __rt_capture_rigid_cut_out_sm41_values},
      {"a rock's that blends with the ground", OWN_TERRAIN_BLEND, -1, __rt_capture_rigid_terrain_blend_sm3_values},
      {"a blend's in the wind", OWN_WIND_BLEND, -1, __rt_capture_rigid_blend_wind_sm3_values},
  }};
  constexpr UINT OWN_CORNERS = 48;
  std::vector<float> random_values(size_t{16} * 4 * (OWN_CORNERS + 2));
  uint32_t random = 12345;
  for (float& value : random_values) {
    random = (random * 1664525u) + 1013904223u;
    value = static_cast<float>(random >> 16) / 65536.f;
  }
  const auto own_vertices = buffer_of(D3D11_BIND_VERTEX_BUFFER, std::span(reinterpret_cast<const uint8_t*>(random_values.data()), random_values.size() * 4));
  const auto ones = buffer_of(D3D11_BIND_CONSTANT_BUFFER, std::span(reinterpret_cast<const uint8_t*>(random_values.data()), 4096));
  for (const auto& [name, hash, rest, code] : versions) {
    const auto* const made = material::surfaces.ShadersOf(hash);
    REQUIRE(made != nullptr);
    const auto& streamed = (rest >= 0 ? made->rest[static_cast<size_t>(rest)] : made->capture);
    REQUIRE(streamed.output);
    ComPtr<ID3D11ShaderReflection> reflection;
    D3D11_SHADER_DESC described = {};
    REQUIRE(SUCCEEDED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&reflection))) && SUCCEEDED(reflection->GetDesc(&described)));
    std::vector<D3D11_INPUT_ELEMENT_DESC> elements;
    uint32_t instance_inputs = 0;
    for (UINT input = 0; input < described.InputParameters; ++input) {
      D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
      REQUIRE(SUCCEEDED(reflection->GetInputParameterDesc(input, &parameter)));
      if (parameter.SystemValueType != D3D_NAME_UNDEFINED) continue;
      const std::string_view semantic = parameter.SemanticName;
      const bool by_instance = (made->layout == material::Layout::BRANCH || made->layout == material::Layout::LEAF)
                                   ? semantic == "TEXCOORD"
                                   : ((semantic == "TEXCOORD" || semantic == "POSITION") && parameter.SemanticIndex != 0);
      instance_inputs += by_instance ? 1u : 0u;
      elements.push_back({.SemanticName = parameter.SemanticName, .SemanticIndex = parameter.SemanticIndex, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                          .InputSlot = by_instance ? 1u : 0u, .AlignedByteOffset = static_cast<UINT>(elements.size() * 16),
                          .InputSlotClass = by_instance ? D3D11_INPUT_PER_INSTANCE_DATA : D3D11_INPUT_PER_VERTEX_DATA, .InstanceDataStepRate = by_instance ? 1u : 0u});
    }
    REQUIRE(elements.size() <= 16 && instance_inputs != 0);
    ComPtr<ID3D11InputLayout> own_layout;
    REQUIRE(SUCCEEDED(device->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()), code.data(), code.size(), &own_layout)));
    // The instances' rows behind the vertices'.
    const std::array<ID3D11Buffer*, 2> sources = {own_vertices.Get(), own_vertices.Get()};
    constexpr std::array<UINT, 2> STRIDES = {16 * 16, 16 * 16};
    constexpr std::array<UINT, 2> OFFSETS = {0, OWN_CORNERS * 16 * 16};
    std::array<std::vector<std::array<uint32_t, 4>>, 2> words;
    for (UINT instance = 0; instance < 2; ++instance) {
      const std::array<ID3D11Buffer*, 2> targets = {runtime.objects.captured.Get(), material::surfaces.VertexValues()};
      const std::array<UINT, 2> places = {0, instance * OWN_CORNERS * bridge_api::RT_VERTEX_VALUE_BYTES};
      const std::array<ID3D11Buffer*, 4> constants = {ones.Get(), ones.Get(), ones.Get(), ones.Get()};
      context->IASetInputLayout(own_layout.Get());
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->IASetVertexBuffers(0, 2, sources.data(), STRIDES.data(), OFFSETS.data());
      context->VSSetConstantBuffers(0, static_cast<UINT>(constants.size()), constants.data());
      context->VSSetShader(streamed.shader.Get(), nullptr, 0);
      context->GSSetShader(streamed.output.Get(), nullptr, 0);
      context->SOSetTargets(2, targets.data(), places.data());
      context->DrawInstanced(OWN_CORNERS, 1, 0, instance);
      context->ClearState();
      words[instance] = read_back(material::surfaces.VertexValues(), instance * OWN_CORNERS * 2, OWN_CORNERS * 2);
    }
    const bool written = std::ranges::any_of(words[0], [](const auto& row) { return row != std::array<uint32_t, 4>{}; }) && words[0][0] != words[0][2];
    if (material::OwnCorners(made->layout)) {
      Bar(std::format("{} words are the same by either instance", name).c_str(), written && words[0] == words[1]);
    } else {
      Bar(std::format("CONTROL: {} are not", name).c_str(), written && words[0] != words[1]);
    }
  }

  cell = "full";
  if (asked_cell.empty() || asked_cell == cell) {
    present();
    const std::unique_lock lock(runtime.mutex);
    auto& surfaces = material::surfaces;
    constexpr std::array<D3D11_TEXTURE_ADDRESS_MODE, 4> MODES = {D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_MIRROR, D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_TEXTURE_ADDRESS_BORDER};
    std::array<ComPtr<ID3D11SamplerState>, 16> samplers;
    for (size_t index = 0; index < samplers.size(); ++index) {
      const D3D11_SAMPLER_DESC desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = MODES[index % 4], .AddressV = MODES[index / 4], .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxLOD = 100.f};
      REQUIRE(SUCCEEDED(device->CreateSamplerState(&desc, &samplers[index])));
    }
    uint32_t most = 0;
    uint32_t last = 0;
    std::array<uint32_t, 16> materials = {};  // the first draw's with each pair of address modes
    for (uint32_t index = 0; index <= bridge_api::RT_MATERIALS; ++index) {
      static Look look;
      if (index % samplers.size() == 0) {
        look = look_of(D3D11_TEXTURE_ADDRESS_WRAP, index);
        surfaces.EndFrame();
      }
      context->PSSetShaderResources(0, 1, look.view.GetAddressOf());
      context->PSSetSamplers(0, 1, samplers[index % samplers.size()].GetAddressOf());
      const auto taken = surfaces.Take(context.Get(), KNOWN_WRITER, material::Layout::RIGID);
      REQUIRE(taken.number != 0);
      most = std::max(most, taken.material);
      last = taken.material;
      if (index < materials.size()) {
        materials[index] = taken.material;
      }
    }
    const auto records = surfaces.Request().materials;
    std::printf("  %zu records, the last draw's %u\n", records.size(), last);
    // As the helper's sampler heap has them: U's mode in the low two bits, D3D's number less one.
    bool own_modes = true;
    for (uint32_t index = 0; index < materials.size(); ++index) {
      const uint32_t pair = (static_cast<uint32_t>(MODES[index % 4]) - 1) | ((static_cast<uint32_t>(MODES[index / 4]) - 1) << 2);
      own_modes = own_modes && ((records[materials[index]].textures[MATERIAL_MAP_DIFFUSE] >> MATERIAL_ADDRESS_SHIFT) & (MATERIAL_SAMPLERS - 1)) == pair;
    }
    Bar("a material says its sampler's own modes, U's and V's", own_modes);
    Bar("the table is full", records.size() == bridge_api::RT_MATERIALS && most == bridge_api::RT_MATERIALS - 1);
    Bar("a draw after that has record 0: the floor in a hit's colour without textures", last == 0 && records[0].form == MATERIAL_KIND_FLOOR && records[0].textures[MATERIAL_MAP_DIFFUSE] == 0xFFFFu);
    context->ClearState();
  }

  std::printf("CAPTURED MATERIALS %s%s%s\n", std::string(asked_cell).c_str(), asked_cell.empty() ? "" : ": ", failures == 0 ? "PASS" : "FAIL");
  std::fflush(stdout);
  std::_Exit(failures == 0 ? 0 : 1);
}
