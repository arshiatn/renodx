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
// holes  one draw with its colour map in each block format: only BC1, whose clear texels are black, has the record's flag MATERIAL_BLACK_HOLES.
//        CONTROL: a writer that cuts nothing has it with BC1 neither. Fault: any_format.
// second  a writer's second colour map (s_ambient_map) is the one that is bound when the draw's material is taken: the game's, another one that
//        stands in its place by then, the game's again; an empty slot is 0, which a hit reads as the game does. Fault: second_kept.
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
#include <bit>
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

// 3: nothing is judged. 1: the asked cell has failed already, and its planted fault breaks a later one's setup too.
#define REQUIRE(x) do { if (!(x)) { std::printf("FAIL setup line %d: %s\n", __LINE__, #x); std::fflush(stdout); std::_Exit((!asked_cell.empty() && failures != 0) ? 1 : 3); } } while (false)

constexpr UINT WIDTH = 64;
constexpr UINT HEIGHT = 32;
constexpr UINT MOST_CORNERS = 36;
constexpr uint32_t KNOWN_WRITER = 0x05EB66BA;    // a rigid one of the game's
constexpr uint32_t UNKNOWN_WRITER = 0x00000001;  // in no list
constexpr uint32_t FORM_WRITER = 0x00000002;     // the known one's map with a rigid object's form
constexpr uint32_t NO_MAP_WRITER = 0x00000003;   // a blend of textures' form without a colour map, drawn with a rigid mesh: the floor
constexpr uint32_t SECOND_WRITER = 0x00000004;   // the form one's with a second colour map at t5, s6 (8F8DCCC5's)
constexpr uint32_t CUT_WRITER = 0x00000005;      // the known one's map, and it cuts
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

  const auto buffer_of = [&](UINT bind, std::span<const uint8_t> data) {
    ComPtr<ID3D11Buffer> buffer;
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(data.size()), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data.data()};
    REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &initial, &buffer)));
    return buffer;
  };
  const auto bytes_of = [](const auto& values) { return std::span(reinterpret_cast<const uint8_t*>(values.data()), sizeof(values)); };
  const auto object_of = [&](float number, UINT corners) {
    std::array<std::array<float, 4>, MOST_CORNERS> vertices = {};
    for (UINT corner = 0; corner < vertices.size(); ++corner) {
      vertices[corner] = {number * 100.f + static_cast<float>(corner % 3 == 1), static_cast<float>(corner % 3 == 2), static_cast<float>(corner / 3), number};
    }
    return Object{.vertices = buffer_of(D3D11_BIND_VERTEX_BUFFER, bytes_of(vertices)), .number = number, .corners = corners};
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

  const auto game_code = Compile("float4 main(float4 p : POSITION) : SV_Position { return p; }", "vs_5_0");
  const auto capture_code = Compile("void main(float4 p : POSITION, out float4 o : SV_Position, out float4 w : TEXCOORD0) { o = 0.f; w = float4(p.xyz, 1.f); }", "vs_5_0");
  const auto rows_code = Compile(
      "void main(float4 p : POSITION, out float4 o : SV_Position, out float4 r[4] : TEXCOORD0) {"
      " o = 0.f; r[0] = float4(1.f, 0.f, 0.f, 0.f); r[1] = float4(0.f, 1.f, 0.f, 0.f); r[2] = float4(0.f, 0.f, 1.f, 0.f); r[3] = 0.f; }", "vs_5_0");
  const auto corner_values_code = Compile(
      "void main(float4 p : POSITION, uint v : SV_VertexID, out float4 w : TEXCOORD0, out uint4 low : RT_VALUES0, out uint4 high : RT_VALUES1) {"
      " w = float4(p.xyz, 1.f); low = uint4(asuint(p.w), v, 7u, 9u); high = asuint(p); }", "vs_5_0");
  const auto row_values_code = Compile(
      "void main(float4 p : POSITION, out float4 r[4] : TEXCOORD0, out uint4 values[4] : RT_VALUES0) {"
      " r[0] = float4(1.f, 0.f, 0.f, 0.f); r[1] = float4(0.f, 1.f, 0.f, 0.f); r[2] = float4(0.f, 0.f, 1.f, 0.f); r[3] = 0.f;"
      " for (uint i = 0u; i < 4u; ++i) values[i] = uint4(asuint(p.w), i, 0u, 0u); }", "vs_5_0");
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
  }

  constexpr uint32_t HOUSE_SHADER = 0x57EA4ED0;
  const std::array<core::SceneShader, 3> shaders = {{
      {.hash = HOUSE_SHADER, .capture_shader = code_of(capture_code), .rows_shader = code_of(rows_code)},
      {.hash = 0x57EA4ED1, .capture_shader = code_of(capture_code), .dynamic = true, .sun_facing = true},
      {.hash = 0x57EA4ED2, .capture_shader = code_of(capture_code), .dynamic = true},
  }};
  const std::array<material::ValuesShaders, 1> values = {{
      {.hash = HOUSE_SHADER, .layout = material::Layout::RIGID, .capture = code_of(corner_values_code), .rows = code_of(row_values_code)},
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
  const auto draw = [&](const Object& object, size_t shader, const Look* look, size_t writer = 1, ID3D11InputLayout* bound_layout = nullptr) {
    constexpr UINT STRIDE = 16;
    constexpr UINT OFFSET = 0;
    context->OMSetRenderTargets(0, nullptr, depth.Get());
    context->VSSetShader(vertex_shader.Get(), nullptr, 0);
    context->VSSetConstantBuffers(0, 1, camera_buffer.GetAddressOf());
    context->IASetInputLayout(bound_layout != nullptr ? bound_layout : layout.Get());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->IASetVertexBuffers(0, 1, object.vertices.GetAddressOf(), &STRIDE, &OFFSET);
    context->IASetIndexBuffer(indices.Get(), DXGI_FORMAT_R16_UINT, 0);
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
        .arguments = {.index_count = object.corners, .instance_count = 1, .first_index = 0, .vertex_offset = 0, .first_instance = 0},
        .bound_state_cache = &bound.handle};
    core::internal::Capture(command, shaders[shader]);
    context->ClearState();
    return captures() - before;
  };
  const auto trace = [&] {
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
  // The corner values at the place the request names for `object`'s capture are its own, all of them, in their order.
  const auto corners_own = [&](const Object& object) {
    const uint32_t capture = capture_of(object);
    if (capture == shared.rt_capture_count) return false;
    const uint32_t first = shared.rt_capture_values[capture];
    if (first == bridge_api::RT_NO_CORNERS) return false;
    const D3D11_BUFFER_DESC desc = {.ByteWidth = object.corners * bridge_api::RT_VERTEX_VALUE_BYTES, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Buffer> staging;
    REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, nullptr, &staging)));
    const D3D11_BOX box = {first * bridge_api::RT_VERTEX_VALUE_BYTES, 0, 0, (first + object.corners) * bridge_api::RT_VERTEX_VALUE_BYTES, 1, 1};
    context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, material::surfaces.VertexValues(), 0, &box);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
    const std::span corners(static_cast<const std::array<uint32_t, 8>*>(mapped.pData), object.corners);
    uint32_t own = 0;
    for (uint32_t corner = 0; corner < corners.size(); ++corner) {
      own += (corners[corner][0] == std::bit_cast<uint32_t>(object.number) && corners[corner][1] == corner) ? 1u : 0u;
    }
    context->Unmap(staging.Get(), 0);
    std::printf("  mesh %.0f: capture %u of %u, its values from corner %u on: %u of %u its own\n", object.number, capture, shared.rt_capture_count, first, own, object.corners);
    return own == object.corners;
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
    }
    const auto records = surfaces.Request().materials;
    std::printf("  %zu records, the last draw's %u\n", records.size(), last);
    Bar("the table is full", records.size() == bridge_api::RT_MATERIALS && most == bridge_api::RT_MATERIALS - 1);
    Bar("a draw after that has record 0: the floor in a hit's colour without textures", last == 0 && records[0].form == MATERIAL_KIND_FLOOR && records[0].textures[MATERIAL_MAP_DIFFUSE] == 0xFFFFu);
    context->ClearState();
  }

  std::printf("CAPTURED MATERIALS %s%s%s\n", std::string(asked_cell).c_str(), asked_cell.empty() ? "" : ": ", failures == 0 ? "PASS" : "FAIL");
  std::fflush(stdout);
  std::_Exit(failures == 0 ? 0 : 1);
}
