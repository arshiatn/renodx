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
//        next draw, with a shader that is known, has none either. CONTROL: another house in that frame has one. Fault: no_request.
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
//        rows; a unit, another flag and a cart behind a flag do not join it, a unit behind a unit as large does. A frame with one flag alone brings materials.
//        A rope, five instances of a strip: a list's corners, instance after instance.
//        Ropes alike behind each other share a surface and a capture: the 4,032 of a battle at sea (tw_rope_fleet.hpp) have 136, and each keeps its
//        own corners, place and words. Behind two alike one has a surface of its own that differs in anything a surface or a capture says: its
//        length, texture, sampler, layout, whether its shader has instances' words, its mask's cut-off; so it has behind a placed draw or behind values that
//        are not the run's, and each whose shader has constants, and each cart (its rows stand behind its corners).
//        780 flags alike have one. Of 780 whose looks take turns 768 have a surface, the others and what comes behind them join as without the row,
//        things of one size alone; a run that began before the list was full still grows, and what can not go on with it has none.
//        A flag out of the main view takes no material. CONTROL: in it it does.
//        With a helper that takes compact draws a flag stays a capture; where the frame's vertices have no room for a
//        whole one it is a compact draw without a surface. CONTROL: a unit is a compact draw by then. Faults: joins, joins_surface, flag_compact,
//        flag_corners, cart_corners, cart_rows, flag_limit, flag_share, corners_unasked, material_unasked, layout_unasked, constants_unasked,
//        words_unasked, cut_unasked, rope_rows, list_asked, run_first, cart_alone, full_goes_on, things_limit, look_early, sizes_as_others.
// holes  one draw with its colour map in each block format: only BC1, whose clear texels are black, has the record's flag MATERIAL_BLACK_HOLES.
//        CONTROL: a writer that cuts nothing has it with BC1 neither. Fault: any_format.
// second  a writer's second colour map (s_ambient_map) is the one that is bound when the draw's material is taken: the game's, another one that
//        stands in its place by then, the game's again; an empty slot is 0, which a hit reads as the game does. Fault: second_kept.
// full   more materials than the table has room for: the draws after them have record 0, whose colour map's word is 0xFFFF. Fault: black_record.
// sail   a sail among the soldiers' draws is known by its pixel shader: thin, each side its own triangles (RT_THIN, RT_THIN_TWICE), in the
//        scene by its G-buffer draw alone. CONTROL: the ships' tackle, the same vertex shader with another pixel shader, stays solid.
//        Faults: every_shader (the tackle is thin too), one_side (a ray through the sail pays its share twice).
// refused  a house's second capture for which the helper had no room: its record says of its corners' values what it said before that capture.
//        Fault: refused_corners.
// let_go  the four buffers shared with the helper, the helper 16 requests behind: its word that it takes no materials, that word gone again soon, a
//        new scene's number (Shared::rt_device) under it, the row off. A request is done when the test opens the handles it named, as the helper
//        does, and writes its frame. Every one opens; the buffers go in the first present behind the last that named them, and come back under a
//        new number. CONTROL: once gone they open for nobody. Faults: go_at_once, go_early, go_at_device, go_by_answer, same_number.
// tests.exe [cell]: that cell's bars alone. Exit 1: a bar failed. 3: the test's own setup.

// As addon.cpp.
#define TWATTILA_HIT_MATERIALS

#include <windows.h>
#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <format>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_rope_fleet.hpp"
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
static uint32_t no_room_lines = 0;
extern "C" __declspec(dllexport) const char* const NAME = "Captured materials test";
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  std::printf("  log: %s\n", message);
  if (std::string_view(message).find("no room for more of what moves") != std::string_view::npos) {
    ++no_room_lines;
  }
}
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

// 3: nothing is judged. 1: the asked cell has failed already, and its planted fault breaks a later one's setup too.
#define REQUIRE(x) do { if (!(x)) { std::printf("FAIL setup line %d: %s\n", __LINE__, #x); std::fflush(stdout); std::_Exit((!asked_cell.empty() && failures != 0) ? 1 : 3); } } while (false)

constexpr UINT WIDTH = 64;
constexpr UINT HEIGHT = 32;
constexpr UINT MOST_CORNERS = 66;  // the longest rope's strip
constexpr uint32_t KNOWN_WRITER = 0x05EB66BA;    // a rigid one of the game's
constexpr uint32_t UNKNOWN_WRITER = 0x00000001;  // in no list
constexpr uint32_t FORM_WRITER = 0x00000002;     // the known one's map with a rigid object's form
constexpr uint32_t SAIL_WRITER = 0x00000005;
constexpr uint32_t NO_MAP_WRITER = 0x00000003;   // a blend of textures' form without a colour map, drawn with a rigid mesh: the floor
constexpr uint32_t CUT_WRITER = 0x00000006;      // the known one's map, and it cuts
constexpr uint32_t OWN_CONSTANTS_WRITER = 0x00000004;  // a rope's with a register of its own
constexpr uint32_t SECOND_WRITER = 0x00000007;   // the form one's with a second colour map at t5, s6 (8F8DCCC5's)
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
  INT first_vertex = 0;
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
  // A frame's captures of theirs: 33, 30 and 6 x 3 corners, the units' 12 + 12 and 21.
  const Object flag = object_of(11.f, 33);
  const Object other_flag = object_of(12.f, 30);
  const Object cart = object_of(13.f, 6, true);
  const Object joining_unit = object_of(14.f, 12);
  const Object last_unit = object_of(15.f, 21);
  const Object rope = object_of(16.f, 7);
  const Object other_cart = object_of(17.f, 6, true);
  const Object between_house = object_of(18.f, 39);
  // A battle's ropes, each a strip with its own number and place.
  std::vector<std::array<float, 4>> fleet_vertices(size_t{tw_test::FLEET_ROPES} * MOST_CORNERS);
  for (size_t vertex = 0; vertex < fleet_vertices.size(); ++vertex) {
    const auto number = static_cast<float>(100 + (vertex / MOST_CORNERS));
    const size_t corner = vertex % MOST_CORNERS;
    fleet_vertices[vertex] = {(number * 8.f) + static_cast<float>(corner % 3 == 1), static_cast<float>(corner % 3 == 2), static_cast<float>(corner / 3), number};
  }
  const auto fleet_buffer = buffer_of(D3D11_BIND_VERTEX_BUFFER, std::span(reinterpret_cast<const uint8_t*>(fleet_vertices.data()), fleet_vertices.size() * sizeof(fleet_vertices[0])));
  std::vector<Object> fleet;
  for (const auto& [corners, ropes] : tw_test::FLEET) {
    for (uint32_t index = 0; index < ropes; ++index) {
      const size_t number = fleet.size();
      fleet.push_back({.vertices = fleet_buffer, .number = static_cast<float>(100 + number), .corners = corners, .first_vertex = static_cast<INT>(number * MOST_CORNERS)});
    }
  }
  const Object sail = object_of(19.f, 33);
  const Object tackle = object_of(20.f, 3);
  const Object refused_house = object_of(21.f, 36);
  const Object kept_house = object_of(22.f, 24);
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
  std::thread helper([&] {
    while (WaitForSingleObject(bridge.request, INFINITE) == WAIT_OBJECT_0) {
      shared.evaluated = 1;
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
    map.form = MATERIAL_KIND_FLOOR | MATERIAL_CUTS;
    material::internal::maps.insert_or_assign(CUT_WRITER, map);
    map.form = MATERIAL_KIND_RIGID;
    material::internal::maps.insert_or_assign(FORM_WRITER, map);
    material::Map second = map;
    second.form = MATERIAL_KIND_RIGID | MATERIAL_SECOND_COLOUR;
    second.textures[static_cast<size_t>(material::Role::DETAIL)] = 5;
    second.samplers[static_cast<size_t>(material::Role::DETAIL)] = 6;
    material::internal::maps.insert_or_assign(SECOND_WRITER, second);
    map.form = MATERIAL_KIND_BLEND;
    map.textures[static_cast<size_t>(material::Role::DIFFUSE)] = material::NO_SLOT;
    material::internal::maps.insert_or_assign(NO_MAP_WRITER, map);
    map.family = material::Family::ROPE;
    map.form = MATERIAL_KIND_ROPE;
    map.textures[static_cast<size_t>(material::Role::DIFFUSE)] = 0;
    map.ranges[0] = {.slot = 0, .first = 0, .count = 1};
    map.range_count = 1;
    map.registers = 1;
    material::internal::maps.insert_or_assign(OWN_CONSTANTS_WRITER, map);
  }

  constexpr uint32_t HOUSE_SHADER = 0x57EA4ED0;
  constexpr uint32_t FLAG_SHADER = 0x57EA4ED3;
  constexpr uint32_t ROPE_SHADER = 0x57EA4ED4;
  constexpr uint32_t BARE_ROPE_SHADER = 0x57EA4ED5;
  constexpr uint32_t NET_SHADER = 0x57EA4ED6;
  enum : size_t { FLAGS_AT = 3, ROPES_AT, BARE_ROPES_AT, NETS_AT, WIDE_NETS_AT, SAILS_AT, SHADER_COUNT };
  static constexpr std::array<uint32_t, 1> SAILS = {SAIL_WRITER};
  const std::array<core::SceneShader, SHADER_COUNT> shaders = {{
      {.hash = HOUSE_SHADER, .capture_shader = code_of(capture_code), .rows_shader = code_of(rows_code)},
      {.hash = 0x57EA4ED1, .capture_shader = code_of(capture_code), .dynamic = true, .sun_facing = true},
      {.hash = 0x57EA4ED2, .capture_shader = code_of(capture_code), .dynamic = true},
      {.hash = FLAG_SHADER, .capture_shader = code_of(capture_code), .dynamic = true, .every_draw = true},
      {.hash = ROPE_SHADER, .capture_shader = code_of(capture_code), .dynamic = true, .every_draw = true},
      {.hash = BARE_ROPE_SHADER, .capture_shader = code_of(capture_code), .dynamic = true, .every_draw = true},
      {.hash = NET_SHADER, .capture_shader = code_of(capture_code), .dynamic = true, .foliage = true, .alpha_cutoff = 0.25f, .every_draw = true},
      {.hash = NET_SHADER, .capture_shader = code_of(capture_code), .dynamic = true, .foliage = true, .alpha_cutoff = 0.75f, .every_draw = true},
      {.hash = 0x57EA4ED7, .capture_shader = code_of(capture_code), .dynamic = true, .thin_pixel_shaders = SAILS},
  }};
  const std::array<material::ValuesShaders, 5> values = {{
      {.hash = HOUSE_SHADER, .layout = material::Layout::RIGID, .capture = code_of(corner_values_code), .rows = code_of(row_values_code)},
      {.hash = FLAG_SHADER, .layout = material::Layout::CLOTH, .capture = code_of(corner_values_code)},
      {.hash = ROPE_SHADER, .layout = material::Layout::ROPE, .capture = code_of(corner_values_code), .rows = code_of(row_values_code)},
      {.hash = BARE_ROPE_SHADER, .layout = material::Layout::ROPE, .capture = code_of(corner_values_code)},
      {.hash = NET_SHADER, .layout = material::Layout::CLOTH, .capture = code_of(corner_values_code)},
  }};
  material::surfaces.row = 1.f;
  material::surfaces.Install(values, __rt_surface_constants);
  core::InstallScene(shaders, {.camera = [](ID3D11Buffer*, core::Camera*) { return true; },
                               .render_size = [] { return std::array<UINT, 2>{WIDTH, HEIGHT}; }});
  auto& runtime = core::internal::runtime;

  // The bound pixel shader as ReShade's own list state has it.
  static state::internal::CommandListState<reshade::api::device_api::d3d11> bound;
  static std::array<pipeline::PipelineInfo, 6> writers;
  writers[0].shader_details.push_back({.shader_hash = UNKNOWN_WRITER, .stage = reshade::api::pipeline_stage::pixel_shader});
  writers[1].shader_details.push_back({.shader_hash = KNOWN_WRITER, .stage = reshade::api::pipeline_stage::pixel_shader});
  writers[2].shader_details.push_back({.shader_hash = FORM_WRITER, .stage = reshade::api::pipeline_stage::pixel_shader});
  writers[3].shader_details.push_back({.shader_hash = NO_MAP_WRITER, .stage = reshade::api::pipeline_stage::pixel_shader});
  writers[4].shader_details.push_back({.shader_hash = OWN_CONSTANTS_WRITER, .stage = reshade::api::pipeline_stage::pixel_shader});
  writers[5].shader_details.push_back({.shader_hash = SAIL_WRITER, .stage = reshade::api::pipeline_stage::pixel_shader});

  const auto present = [] { core::Update({.sun_shadows = true, .reflections = true, .sprite_shadows = true}); };
  bool target = false;  // the draws are G-buffer draws, else depth draws
  // One draw of `object` by shaders[`shader`], with `look` and writers[`writer`] or (null) the unknown writer: the captures it added.
  const auto draw = [&](const Object& object, size_t shader, const Look* look, size_t writer = 1, ID3D11InputLayout* bound_layout = nullptr, UINT instances = 1,
                        D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, ID3D11Buffer* bound_indices = nullptr) {
    constexpr UINT STRIDE = 16;
    constexpr UINT OFFSET = 0;
    context->OMSetRenderTargets(target ? 1 : 0, colour.GetAddressOf(), depth.Get());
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
        .arguments = {.index_count = object.corners, .instance_count = instances, .first_index = 0, .vertex_offset = object.first_vertex, .first_instance = 0},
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
  Bar("its next draw has no surface", placement_of(bare_key)->surface == 0u);
  Bar("CONTROL: another house's has one", colour_map_of(placement_of(second_key)->surface) == mirrored.Word());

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

  cell = "holes";
  {
    present();
    const std::unique_lock lock(runtime.mutex);
    const auto black_holes = [&](DXGI_FORMAT format, uint32_t writer) {
      const uint32_t block = (format == DXGI_FORMAT_BC1_UNORM || format == DXGI_FORMAT_BC1_UNORM_SRGB) ? 8 : 16;
      const std::vector<uint8_t> blocks(size_t{16} * 16 * block);
      const D3D11_SUBRESOURCE_DATA data = {.pSysMem = blocks.data(), .SysMemPitch = 16 * block};
      const D3D11_TEXTURE2D_DESC desc = {.Width = 64, .Height = 64, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
      ComPtr<ID3D11Texture2D> texture;
      ComPtr<ID3D11ShaderResourceView> view;
      REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, &data, &texture)) && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &view)));
      context->PSSetShaderResources(0, 1, view.GetAddressOf());
      context->PSSetSamplers(0, 1, wrapped.sampler.GetAddressOf());
      const auto taken = material::surfaces.Take(context.Get(), writer, material::Layout::RIGID);
      REQUIRE(taken.number != 0);
      return (material::surfaces.Request().materials[taken.material].form & MATERIAL_BLACK_HOLES) != 0;
    };
    for (const DXGI_FORMAT format : {DXGI_FORMAT_BC1_UNORM, DXGI_FORMAT_BC1_UNORM_SRGB}) Bar(std::format("a colour map of DXGI format {}, BC1: black where it is cut", static_cast<uint32_t>(format)).c_str(), black_holes(format, CUT_WRITER));
    for (const DXGI_FORMAT format : {DXGI_FORMAT_BC2_UNORM, DXGI_FORMAT_BC3_UNORM, DXGI_FORMAT_BC3_UNORM_SRGB, DXGI_FORMAT_BC7_UNORM}) {
      Bar(std::format("one of DXGI format {} has a colour of its own there", static_cast<uint32_t>(format)).c_str(), !black_holes(format, CUT_WRITER));
    }
    Bar("CONTROL: BC1 with a writer that cuts nothing: no flag", !black_holes(DXGI_FORMAT_BC1_UNORM, FORM_WRITER));
    context->ClearState();
  }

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

  cell = "second";
  {
    present();
    const std::unique_lock lock(runtime.mutex);
    const Look white = look_of(D3D11_TEXTURE_ADDRESS_WRAP, 0xFFFFFFFFu);
    context->IASetInputLayout(layout.Get());
    context->PSSetShaderResources(0, 1, wrapped.view.GetAddressOf());
    context->PSSetSamplers(0, 1, wrapped.sampler.GetAddressOf());
    const auto taken = [&](const Look& second) {
      context->PSSetShaderResources(5, 1, second.view.GetAddressOf());
      context->PSSetSamplers(6, 1, second.sampler.GetAddressOf());
      const auto draw_taken = material::surfaces.Take(context.Get(), SECOND_WRITER, material::Layout::RIGID);
      REQUIRE(draw_taken.number != 0);
      const auto& record = material::surfaces.Request().materials[draw_taken.material];
      REQUIRE(record.form == (MATERIAL_KIND_RIGID | MATERIAL_SECOND_COLOUR) && record.textures[MATERIAL_MAP_DIFFUSE] == wrapped.Word());
      return record.textures[MATERIAL_MAP_SECOND_COLOUR];
    };
    Bar("the game's own map", taken(mirrored) == mirrored.Word());
    Bar("another one bound in its place before the material is taken: that one", taken(white) == white.Word() && white.Word() != mirrored.Word());
    Bar("the game's own again", taken(mirrored) == mirrored.Word());
    Bar("an empty slot: 0", taken(hollow) == 0u);
    context->ClearState();
  }

  cell = "sail";
  present();
  REQUIRE(draw(sail, SAILS_AT, &wrapped, 5) == 0);  // its depth draw: thin things come in by their G-buffer draw
  target = true;
  REQUIRE(draw(sail, SAILS_AT, &wrapped, 5) == 1);
  REQUIRE(draw(card, 1, nullptr) == 1);  // between the two: under every_shader the tackle would join the sail's capture
  REQUIRE(draw(tackle, SAILS_AT, &wrapped, 0) == 1);
  target = false;
  trace();
  REQUIRE(shared.rt_capture_count == 3);
  constexpr uint32_t SHEET = bridge_api::RT_THIN | bridge_api::RT_THIN_TWICE;
  Bar("the sail is thin, each side its own triangles", (shared.rt_captures[capture_of(sail)].flags & SHEET) == SHEET);
  Bar("CONTROL: the tackle is solid", (shared.rt_captures[capture_of(tackle)].flags & SHEET) == 0u);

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
  Bar("CONTROL: a unit behind a unit as large does", draw(joining_unit, 2, nullptr) == 0);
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
  // The capture `capture` is `object`'s, three instances with their own words, and their rows behind its corners.
  const auto rows_own = [&](uint32_t capture, const Object& object) {
    const uint32_t first = shared.rt_capture_values[capture];
    if (capture >= shared.rt_capture_count || shared.rt_captures[capture].vertex_count != object.corners * 3 || first == bridge_api::RT_NO_CORNERS) return false;
    const auto words = read_back(material::surfaces.InstanceValues(), first * 4, 12);
    const uint32_t first_row = shared.rt_captures[capture].first_vertex + shared.rt_captures[capture].vertex_count;
    const auto rows = read_back(runtime.objects.captured.Get(), first_row, 12);
    // The next capture starts behind them: over one another, it is the card's order whose write stays.
    bool own = capture + 1 == shared.rt_capture_count || shared.rt_captures[capture + 1].first_vertex >= first_row + 12;
    for (uint32_t instance = 0; instance < 3; ++instance) {
      own = own && words[instance * 4] == std::array{std::bit_cast<uint32_t>(object.number), 0u, instance, 0u}
            && rows[(instance * 4) + 3] == std::array{std::bit_cast<uint32_t>(object.number), std::bit_cast<uint32_t>(static_cast<float>(instance)), 0u, 0u};
    }
    return own;
  };
  const auto captures_end = shared.rt_captures + shared.rt_capture_count;
  Bar("the cart's instances have their own words, and their rows behind its corners",
      rows_own(static_cast<uint32_t>(std::ranges::find(shared.rt_captures, captures_end, cart.corners * 3, &bridge_api::RtCapture::vertex_count) - shared.rt_captures), cart));
  present();
  size_t cart_captures = draw(cart, 0, &bordered, 1, nullptr, 3);
  cart_captures += draw(other_cart, 0, &bordered, 1, nullptr, 3);
  trace();
  Bar("two carts alike have a surface each, and their own words and rows", cart_captures == 2 && shared.rt_moving_surface_count == 2 && rows_own(0, cart) && rows_own(1, other_cart));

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

  // One strip a draw.
  const auto strip = [&](const Object& object, size_t shader, const Look& look, size_t writer = 1) {
    return draw(object, shader, &look, writer, nullptr, 1, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
  };
  // The capture `capture` is `ropes`, a strip each, with one surface of `look`: each has its own corners, places and (`has_words`) words, in their order.
  const auto run_own = [&](uint32_t capture, std::span<const Object> ropes, const Look& look, bool has_words) {
    const uint32_t corners = (ropes[0].corners - 2) * 3;
    const bridge_api::RtCapture& run = shared.rt_captures[capture];
    const uint32_t number = shared.rt_capture_surfaces[capture];
    const uint32_t first_word = shared.rt_capture_values[capture];
    if (capture >= shared.rt_capture_count || run.vertex_count != corners * ropes.size() || run.instances != corners / 3 || number <= bridge_api::RT_SURFACES
        || number - bridge_api::RT_SURFACES > shared.rt_moving_surface_count || (first_word != bridge_api::RT_NO_CORNERS) != has_words) return false;
    const bridge_api::RtSurface& surface = material_data.surfaces[number - 1];
    if (surface.instance_corners != corners || surface.material >= shared.rt_material_count
        || material_data.materials[surface.material].textures[MATERIAL_MAP_DIFFUSE] != look.Word()) return false;
    const auto corner_values = read_back(material::surfaces.MovingValues(), surface.first_value * 2, run.vertex_count * 2);
    const auto places = read_back(runtime.objects.captured.Get(), run.first_vertex, run.vertex_count);
    const auto words = has_words ? read_back(material::surfaces.InstanceValues(), first_word * 4, static_cast<UINT>(ropes.size() * 4)) : std::vector<std::array<uint32_t, 4>>{};
    for (size_t corner = 0; corner < places.size(); ++corner) {
      const auto& low = corner_values[corner * 2];
      if (low[0] != std::bit_cast<uint32_t>(ropes[corner / corners].number) || low[1] - ((corner % corners) / 3) >= 3 || low[2] != 0
          || !std::ranges::equal(std::span(places[corner]).first(3), std::span(corner_values[(corner * 2) + 1]).first(3))) return false;
    }
    for (size_t word = 0; word < words.size(); ++word) {
      if (words[word] != std::array{std::bit_cast<uint32_t>(ropes[word / 4].number), static_cast<uint32_t>(word % 4), 0u, 0u}) return false;
    }
    return true;
  };

  present();
  size_t rope_captures = 0;
  for (const Object& one : fleet) rope_captures += strip(one, ROPES_AT, wrapped);
  trace();
  size_t first_rope = 0;
  uint32_t own_runs = 0;
  for (uint32_t run = 0; run < tw_test::FLEET.size(); ++run) {
    own_runs += run_own(run, std::span(fleet).subspan(first_rope, tw_test::FLEET[run].ropes), wrapped, true) ? 1u : 0u;
    first_rope += tw_test::FLEET[run].ropes;
  }
  std::printf("  the fleet: %zu ropes, %zu captures, %u surfaces, %u runs right\n", fleet.size(), rope_captures, shared.rt_moving_surface_count, own_runs);
  Bar("a battle's ropes: a surface and a capture for each run of equal ones, each rope's corners, places and words its own",
      rope_captures == tw_test::FLEET.size() && shared.rt_capture_count == tw_test::FLEET.size() && shared.rt_moving_surface_count == tw_test::FLEET.size() && own_runs == tw_test::FLEET.size());
  Bar("none is left without a surface", no_room_lines == 0);

  // Three ropes as long as each other, and what parts the third from two.
  std::array<Object, 3> three = {fleet[0], fleet[1], fleet[2]};
  Object longer = three[2];
  longer.corners += 1;
  struct Parted {
    const char* by = nullptr;
    Object rope;
    size_t shader = ROPES_AT;
    Look look;
  };
  const std::array<Parted, 4> parted = {{
      {"another length", longer, ROPES_AT, wrapped},
      {"another texture", three[2], ROPES_AT, {.view = mirrored.view, .sampler = wrapped.sampler, .address = wrapped.address}},
      {"another sampler", three[2], ROPES_AT, {.view = wrapped.view, .sampler = mirrored.sampler, .address = mirrored.address}},
      {"a shader without instances' words", three[2], BARE_ROPES_AT, wrapped},
  }};
  for (const auto& [by, other, shader, look] : parted) {
    present();
    size_t captures = strip(three[0], ROPES_AT, wrapped);
    captures += strip(three[1], ROPES_AT, wrapped);
    captures += strip(other, shader, look);
    trace();
    Bar(std::format("a rope with {} behind two alike has a surface of its own", by).c_str(),
        captures == 2 && shared.rt_moving_surface_count == 2 && run_own(0, std::span(three).first(2), wrapped, true) && run_own(1, {&other, 1}, look, shader == ROPES_AT));
  }
  // Where a frame has no room for sizes, a rope's capture says none, and its length alone parts the next one from it.
  present();
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.other_captures = bridge_api::RT_CAPTURES;
  }
  Object shorter = three[2];
  shorter.corners -= 1;
  size_t three_captures = strip(three[0], ROPES_AT, wrapped);
  three_captures += strip(three[1], ROPES_AT, wrapped);
  three_captures += strip(shorter, ROPES_AT, wrapped);
  trace();
  Bar("nor does a shorter rope go on where a frame has no room for sizes",
      three_captures == 2 && shared.rt_moving_surface_count == 2 && material_data.surfaces[bridge_api::RT_SURFACES].instance_corners == (three[0].corners - 2) * 3
          && material_data.surfaces[bridge_api::RT_SURFACES + 1].instance_corners == (shorter.corners - 2) * 3);
  present();
  three_captures = strip(three[0], ROPES_AT, wrapped);
  three_captures += strip(three[1], ROPES_AT, wrapped);
  {
    // The two tests that no draw above comes to alone: another length parts its captures too, and what takes instances' values its corners. A rope one
    // triangle shorter: as many of its corners as the two hold are two ropes as well, so its instances' values would follow theirs.
    const std::unique_lock lock(runtime.mutex);
    const material::Surfaces::Look look = {.layout = material::Layout::ROPE, .material = material::surfaces.Request().moving_surfaces.back().material};
    const uint32_t corners = (three[0].corners - 2) * 3;
    const auto goes_on = [&](uint32_t instance_corners) { return material::surfaces.MovingGoesOn(look, *material::surfaces.ShadersOf(ROPE_SHADER), instance_corners, runtime.captures); };
    Bar("a surface is shared by equal lengths alone", goes_on(corners) && !goes_on(corners - 3));
    material::surfaces.TakeInstances(1);
    Bar("and not over instances' values that are another's", !goes_on(corners));
  }
  three_captures += strip(three[2], ROPES_AT, wrapped);
  trace();
  Bar("the rope behind those has a surface of its own", three_captures == 2 && run_own(0, std::span(three).first(2), wrapped, true) && run_own(1, std::span(three).last(1), wrapped, true));
  present();
  three_captures = draw(between_house, 0, &wrapped);
  three_captures += strip(three[0], ROPES_AT, wrapped);
  three_captures += strip(three[1], ROPES_AT, wrapped);
  three_captures += draw(between_house, 0, &wrapped);
  three_captures += strip(three[2], ROPES_AT, wrapped);
  trace();
  Bar("a placed draw between two ropes parts them", three_captures == 3 && shared.rt_placement_count == 1 && run_own(1, std::span(three).first(2), wrapped, true) && run_own(2, std::span(three).last(1), wrapped, true));
  present();
  three_captures = 0;
  for (const Object& one : three) three_captures += strip(one, ROPES_AT, wrapped, 4);
  trace();
  Bar("ropes whose shader has constants have a surface each", three_captures == 3 && material_data.surfaces[bridge_api::RT_SURFACES].registers == 1 && run_own(0, std::span(three).first(1), wrapped, true)
                                                                  && run_own(1, std::span(three).subspan(1, 1), wrapped, true) && run_own(2, std::span(three).last(1), wrapped, true));
  present();
  three_captures = strip(three[0], NETS_AT, wrapped);
  three_captures += strip(three[1], NETS_AT, wrapped);
  three_captures += strip(three[2], WIDE_NETS_AT, wrapped);
  trace();
  Bar("a net with another cut-off has a surface of its own", three_captures == 2 && run_own(0, std::span(three).first(2), wrapped, false) && run_own(1, std::span(three).last(1), wrapped, false));

  present();
  three_captures = strip(three[0], BARE_ROPES_AT, wrapped);
  three_captures += strip(three[1], BARE_ROPES_AT, wrapped);
  three_captures += strip(three[2], FLAGS_AT, wrapped);
  trace();
  Bar("a flag as large as the ropes before it, of another layout alone, has a surface of its own",
      three_captures == 2 && material_data.surfaces[bridge_api::RT_SURFACES].material == material_data.surfaces[bridge_api::RT_SURFACES + 1].material
          && run_own(0, std::span(three).first(2), wrapped, false) && run_own(1, std::span(three).last(1), wrapped, false));

  // As one of the interface's small 3D views draws it.
  const Look unseen = look_of(D3D11_TEXTURE_ADDRESS_WRAP, 0xFF90A0B0u);
  const auto materials = [&] {
    const std::unique_lock lock(runtime.mutex);
    return material::surfaces.Request().materials.size();
  };
  present();
  REQUIRE(draw(flag, FLAGS_AT, &wrapped) == 1);
  const size_t materials_before = materials();
  core::internal::host.main_view = [](ID3D11DeviceContext*) { return false; };
  const size_t captures_outside = draw(flag, FLAGS_AT, &unseen);
  const size_t materials_outside = materials();
  core::internal::host.main_view = nullptr;
  Bar("a flag out of the main view is left out and takes no material", captures_outside == 0 && materials_outside == materials_before);
  Bar("CONTROL: in it it does", draw(flag, FLAGS_AT, &unseen) == 1 && materials() == materials_before + 1);
  trace();

  constexpr uint32_t FLAGS = 780;
  constexpr uint32_t FLAGS_FIT = bridge_api::RT_CAPTURES / 4 * 3;
  present();
  uint32_t flag_captures = 0;
  for (uint32_t drawn = 0; drawn < FLAGS; ++drawn) flag_captures += static_cast<uint32_t>(draw(flag, FLAGS_AT, &wrapped));
  trace();
  Bar("780 flags alike: one capture, one surface", flag_captures == 1 && shared.rt_capture_count == 1 && shared.rt_moving_surface_count == 1 && shared.rt_captures[0].vertex_count == FLAGS * flag.corners
                                                       && material_data.surfaces[bridge_api::RT_SURFACES].instance_corners == flag.corners);
  const auto in_turn = [&](uint32_t count) {
    uint32_t captures = 0;
    for (uint32_t drawn = 0; drawn < count; ++drawn) captures += static_cast<uint32_t>(draw(flag, FLAGS_AT, drawn % 2 == 0 ? &wrapped : &mirrored));
    return captures;
  };
  present();
  flag_captures = in_turn(FLAGS);
  const uint32_t behind = in_turn(1) + static_cast<uint32_t>(draw(flag, FLAGS_AT, &wrapped));
  const auto smaller = static_cast<uint32_t>(draw(other_flag, FLAGS_AT, &wrapped));
  trace();
  Bar("780 flags of two looks in turn: 768 captures with a surface, the others joined in one without",
      flag_captures == FLAGS_FIT + 1 && shared.rt_moving_surface_count == FLAGS_FIT && shared.rt_capture_surfaces[FLAGS_FIT - 1] == bridge_api::RT_SURFACES + FLAGS_FIT
          && shared.rt_capture_surfaces[FLAGS_FIT] == 0u);
  Bar("flags behind them join those, and no corner is missing", behind == 0 && shared.rt_captures[FLAGS_FIT].vertex_count == (FLAGS + 2 - FLAGS_FIT) * flag.corners && shared.rt_captures[FLAGS_FIT].instances == flag.corners / 3);
  Bar("a smaller flag behind them has a capture of its own size", smaller == 1 && shared.rt_capture_count == FLAGS_FIT + 2 && shared.rt_capture_surfaces[FLAGS_FIT + 1] == 0u
                                                                      && shared.rt_captures[FLAGS_FIT + 1].vertex_count == other_flag.corners && shared.rt_captures[FLAGS_FIT + 1].instances == other_flag.corners / 3);
  Bar("CONTROL: the log says it once", no_room_lines == 1);
  {
    const std::unique_lock lock(runtime.mutex);
    Bar("the next frame keeps the room of those that no size opened", runtime.other_captures == FLAGS_FIT + 1);
  }
  present();
  flag_captures = in_turn(FLAGS_FIT - 1);
  for (const Object& one : three) flag_captures += static_cast<uint32_t>(strip(one, ROPES_AT, wrapped));
  trace();
  Bar("ropes whose first took the last place share it", flag_captures == FLAGS_FIT && shared.rt_moving_surface_count == FLAGS_FIT && run_own(FLAGS_FIT - 1, three, wrapped, true));
  present();
  flag_captures = in_turn(FLAGS_FIT - 1);
  flag_captures += static_cast<uint32_t>(strip(three[0], NETS_AT, wrapped));
  flag_captures += static_cast<uint32_t>(strip(three[1], WIDE_NETS_AT, wrapped));
  trace();
  Bar("a net that can not go on with the last one there is room for has none", flag_captures == FLAGS_FIT + 1 && shared.rt_moving_surface_count == FLAGS_FIT && run_own(FLAGS_FIT - 1, std::span(three).first(1), wrapped, false)
                                                                                   && shared.rt_capture_surfaces[FLAGS_FIT] == 0u);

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

  cell = "refused";
  // A house captured again (its buffer replaced) whose second capture the helper had no room for: what its record says of its corners' values then.
  const auto after_refusal = [&](const Object& object, const Look* first, const Look* second) {
    present();
    REQUIRE(draw(object, 0, first) == 1);
    trace();
    const uint64_t key = shared.rt_captures[0].key;
    REQUIRE(shared.rt_capture_count == 1 && held_of(key).corners == (first != nullptr));
    present();
    for (void* listener : event_lists[static_cast<size_t>(api_event::destroy_resource)]) {
      reinterpret_cast<reshade::addon_event_traits<api_event::destroy_resource>::decl>(listener)(&device_proxy, {reinterpret_cast<uintptr_t>(object.vertices.Get())});
    }
    REQUIRE(draw(object, 0, second) == 1);
    trace();
    REQUIRE(shared.rt_capture_count == 1 && shared.rt_captures[0].key == key && held_of(key).corners == (second != nullptr));
    shared.rt_refused[0] = {.key = key, .frame = shared.rt_frame, .stands = 1};
    shared.rt_room = 1u << bridge_api::RT_ROOM_REFUSED_SHIFT;
    present();
    const bool corners = held_of(key).corners;
    // As long as one waits for room each new house waits behind it (rt_core.hpp WaitsForRoom). Not drawn any more it leaves the list, and the
    // helper's count of refusals starts anew.
    for (uint64_t frame = 0; frame < twattila::kept_casters::UNSEEN_FRAMES; ++frame) present();
    REQUIRE(runtime.waiting.empty());
    shared.rt_room = shared.rt_refused_read = 0;
    return corners;
  };
  Bar("without values, then with them, refused: it has none", !after_refusal(refused_house, nullptr, &wrapped));
  Bar("with values, then without, refused: it has them still", after_refusal(kept_house, &wrapped, nullptr));

  cell = "let_go";
  {
    // What the helper still has to do, the oldest first: the frame, the number and the handles as each request had them.
    struct OnWay {
      uint32_t frame = 0;
      uint32_t generation = 0;
      std::array<uint64_t, 4> handles = {};
    };
    std::deque<OnWay> on_way;
    constexpr size_t BEHIND = 16;  // the helper's own limit (main.cpp MAX_PENDING)
    ComPtr<ID3D11Device> opener;   // the helper's side
    ComPtr<ID3D11DeviceContext> opener_context;
    REQUIRE(SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &opener, nullptr, &opener_context)));
    const auto opens = [&](uint64_t handle) {
      ComPtr<ID3D11Buffer> buffer;
      const bool opened = SUCCEEDED(opener->OpenSharedResource(reinterpret_cast<HANDLE>(static_cast<uintptr_t>(handle)), IID_PPV_ARGS(&buffer)));
      // D3D11 destroys what was released at a Flush: without one the handle lives on by this device alone [REF: ID3D11DeviceContext::Flush, Remarks].
      buffer.Reset();
      opener_context->Flush();
      return opened;
    };
    // D3D11 destroys what was let go behind the card's work.
    const auto wait_idle = [&] {
      const D3D11_QUERY_DESC desc = {.Query = D3D11_QUERY_EVENT};
      ComPtr<ID3D11Query> done;
      REQUIRE(SUCCEEDED(device->CreateQuery(&desc, &done)));
      context->End(done.Get());
      BOOL reached = FALSE;
      while (context->GetData(done.Get(), &reached, sizeof(reached), 0) != S_OK) Sleep(0);
    };
    uint32_t named = 0;
    uint32_t not_opened = 0;
    // The helper does its oldest request.
    const auto pass = [&] {
      const OnWay oldest = on_way.front();
      on_way.pop_front();
      if (oldest.handles[0] != 0) {
        ++named;
        not_opened += std::ranges::all_of(oldest.handles, opens) ? 0u : 1u;
      }
      std::atomic_ref(shared.rt_trace_frame).store(oldest.frame, std::memory_order_release);
    };
    // A frame of the game with a flag, whose surface makes each request with materials name the buffers. Whether they stood behind its present.
    const auto frame = [&](bool refuses, const Object* house = nullptr) {
      shared.rt_room = (shared.rt_room & ~bridge_api::RT_ROOM_NO_MATERIALS) | (refuses ? bridge_api::RT_ROOM_NO_MATERIALS : 0u);
      present();
      const bool there = material::surfaces.VertexValues() != nullptr;
      REQUIRE(draw(flag, 3, &wrapped) == 1);
      if (house != nullptr) {
        REQUIRE(draw(*house, 0, &wrapped) == 1);
      }
      runtime.sets_wait = false;
      core::Trace(context.Get(), nullptr, core::Camera{});
      REQUIRE(shared.rt_frame == static_cast<uint32_t>(runtime.frame));
      on_way.push_back({.frame = shared.rt_frame, .generation = shared.rt_values_generation,
                        .handles = {shared.rt_vertex_values, shared.rt_instance_values, shared.rt_material_constants, shared.rt_moving_values}});
      wait_idle();
      return there;
    };
    const auto fill = [&](size_t count) {
      while (on_way.size() < count) frame(false);
      REQUIRE(std::ranges::all_of(on_way, [](const OnWay& request) { return request.handles[0] != 0; }));
      return on_way.back().frame;
    };
    // From here on without materials, the helper one request on in each frame, until the buffers are gone; then what is left of the way. The
    // frame the helper was done with in the first present without them.
    const auto until_gone = [&](bool refuses) {
      uint32_t frames = 0;
      while (frames < BEHIND * 3 && frame(refuses)) {
        ++frames;
        if (!on_way.empty()) pass();
      }
      const uint32_t done = shared.rt_trace_frame;
      std::printf("  %u frames without materials had them, gone with the helper done with frame %u\n", frames, done);
      return frames < BEHIND * 3 ? done : 0u;
    };
    const auto drain = [&] {
      while (!on_way.empty()) pass();
      const bool all = not_opened == 0 && named != 0;
      std::printf("  %u requests named the buffers, %u did not find them\n", std::exchange(named, 0), std::exchange(not_opened, 0));
      return all;
    };

    // The word comes with the way full.
    uint32_t last_named = fill(BEHIND);
    const uint32_t generation = shared.rt_values_generation;
    const uint64_t handle = shared.rt_vertex_values;
    std::printf("  the word comes with %zu requests on their way, frames %u to %u\n", on_way.size(), on_way.front().frame, last_named);
    Bar("they go in the first present behind the last request that named them", until_gone(true) == last_named);
    Bar("a request sent under the word names none", shared.rt_values_generation == 0 && shared.rt_vertex_values == 0);
    bool gone = false;
    for (uint32_t tries = 0; tries < 100 && !gone; ++tries) {
      wait_idle();
      gone = !opens(handle);
      if (!gone) Sleep(20);
    }
    Bar("CONTROL: nobody can open them then", gone);
    Bar("every request found the buffers it named", drain());

    REQUIRE(frame(false, &first_house));
    Bar("the word gone: new ones under the next number", shared.rt_values_generation == generation + 1 && opens(shared.rt_vertex_values));
    Bar("the scene comes in with its corners in them", corners_own(first_house));

    // The word goes again before the last request is done.
    fill(BEHIND / 2);
    ID3D11Buffer* const before = material::surfaces.VertexValues();
    bool kept = true;
    for (uint32_t index = 0; index < 3; ++index) kept = frame(true) && kept;
    kept = frame(false) && kept;
    Bar("a short word: the same buffers under the same number", kept && material::surfaces.VertexValues() == before && shared.rt_values_generation == generation + 1);
    Bar("a short word: every request found them", drain());

    // The helper has a new scene in front of the requests that still wait (a stall's end: main.cpp scene_resumes).
    last_named = fill(BEHIND / 2);
    ++shared.rt_device;
    Bar("a new scene's number lets nothing go", until_gone(true) == last_named);
    Bar("a new scene: every request found them", drain());

    // The player's row.
    REQUIRE(frame(false));
    last_named = fill(BEHIND / 2);
    material::surfaces.row = 0.f;
    Bar("the row off: the same", until_gone(false) == last_named);
    Bar("the row off: every request found them", drain());
    material::surfaces.row = 1.f;
    Bar("the row on: new ones", frame(false) && shared.rt_values_generation == generation + 3);
    Bar("the row on: every request found them", drain());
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
