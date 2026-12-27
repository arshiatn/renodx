/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Rome II's banners in the rays' scene from the game's shadow pass (SceneShader::cascade_keep): the campaign's army flags (vertex
// shader 95A90798) and the battle banners' poles (54FB9355, which also draws ships' damage parts in the main view, a row of its own).
// On the card: the game's own vertex shaders, the add-on's own rows (read from its addon.cpp), rt_core's hooks as command_action
// runs them.
// tests.exe <Rome II's addon.cpp> <dump root> [planted fault]
// The frames, as the traces order a frame: the shadow pass's four cascades (five poles in each, one flag in the third, two in the
// fourth; each draw one instance), a ship's part in the main view, the rays' trace, the banners after it (3D UI). The instances'
// rows: "refilled" (each draw writes a dynamic buffer from its start again) and "ring" (one after the other), and the sun's map
// square or 2048 x 1024 (the in-game Shadows 1 and 2).
// BARS, each frame:
//   1. every triangle the game drew into its shadow map is in the scene, bit for bit where the game's shader puts it in the world;
//   2. nothing else is in the scene, but the ship's part: once, by its own row (a placement);
//   3. a triangle is there at most once a cascade it was drawn into;
//   4. nothing from the banners after the trace, from another depth target, or without ray-traced sun shadows;
//   5. the game's shaders, stream output and the geometry shader's b0 are back after each draw.
// It must fail: run.ps1 -Fault pole, flag, every_draw, last_view, world, casters, map; and -Revision 67d21b7bc (before the rows).
#define ImTextureID ImU64  // as the add-ons, before ReShade's header: ImGui through its function table

#include <windows.h>
#include <d3d11_4.h>
#include <wrl/client.h>
#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <random>
#include <regex>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/rt_scene.hpp"
#include "src/games/twwarhammer2/rt_outside_view_world_kept_gs.h"
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace core = twattila::rt_scene;
namespace action = renodx::utils::command_action;

extern "C" __declspec(dllexport) const char* const NAME = "Rome II banners test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("%s\n", message); }
extern "C" __declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t* size) {
  *size = 0;
  return false;
}
extern "C" __declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}

static int failures = 0;
#define CHECK(x, ...)                                  \
  do {                                                 \
    if (!(x)) {                                        \
      std::printf("FAIL line %d: %s: ", __LINE__, #x); \
      std::printf(__VA_ARGS__);                        \
      std::printf("\n");                               \
      ++failures;                                      \
    }                                                  \
  } while (false)

namespace {

constexpr uint32_t FLAG = 0x95A90798;
constexpr uint32_t POLE = 0x54FB9355;
constexpr UINT VIEW = 64;  // the display's
constexpr UINT INSTANCE_STRIDE = 64;
constexpr UINT CORNER = 16;

using Triangle = std::array<float, 12>;

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
mock::Device game_device;
mock::CommandList cmd_list;

struct Vertex {
  std::array<float, 3> position;
  std::array<float, 2> uv;
  std::array<std::array<float, 3>, 3> normals;
  std::array<float, 4> colour;
};

struct Mesh {
  uint32_t shader = 0;
  UINT indices = 0;
  ComPtr<ID3D11Buffer> vertex_buffer;
  ComPtr<ID3D11Buffer> index_buffer;
};

struct Shader {
  ComPtr<ID3D11VertexShader> vertex;
  ComPtr<ID3D11GeometryShader> world;  // its TEXCOORD0 streamed out
  ComPtr<ID3D11InputLayout> layout;
};

using Rows = std::array<std::array<float, 4>, 4>;  // POSITION1-3, TEXCOORD1
static_assert(sizeof(Rows) == INSTANCE_STRIDE);

struct GameDraw {
  const Mesh* mesh = nullptr;
  Rows rows = {};
};

std::string Load(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

ComPtr<ID3D11Buffer> Buffer(const void* data, size_t size, UINT bind, D3D11_USAGE usage = D3D11_USAGE_DEFAULT) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(size), .Usage = usage, .BindFlags = bind,
                                  .CPUAccessFlags = (usage == D3D11_USAGE_DYNAMIC) ? UINT{D3D11_CPU_ACCESS_WRITE} : 0u};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  if (FAILED(device->CreateBuffer(&desc, data != nullptr ? &initial : nullptr, &buffer))) {
    std::printf("no buffer\n");
    std::exit(2);
  }
  return buffer;
}

ComPtr<ID3D11DepthStencilView> Depth(UINT width, UINT height, DXGI_FORMAT format, DXGI_FORMAT view_format) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                     .BindFlags = D3D11_BIND_DEPTH_STENCIL};
  const D3D11_DEPTH_STENCIL_VIEW_DESC view_desc = {.Format = view_format, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11DepthStencilView> view;
  if (FAILED(device->CreateTexture2D(&desc, nullptr, &texture)) || FAILED(device->CreateDepthStencilView(texture.Get(), &view_desc, &view))) {
    std::printf("no depth target\n");
    std::exit(2);
  }
  return view;
}

std::vector<Triangle> Read(ID3D11Buffer* source, UINT first, UINT corners) {
  const auto staging_desc = D3D11_BUFFER_DESC{.ByteWidth = corners * CORNER, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> staging;
  std::vector<Triangle> triangles(corners / 3);
  if (FAILED(device->CreateBuffer(&staging_desc, nullptr, &staging))) std::exit(2);
  const D3D11_BOX range = {.left = first * CORNER, .right = (first + corners) * CORNER, .bottom = 1, .back = 1};
  context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, source, 0, &range);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) std::exit(2);
  std::memcpy(triangles.data(), mapped.pData, triangles.size() * sizeof(Triangle));
  context->Unmap(staging.Get(), 0);
  return triangles;
}

// The add-on's scene rows of the two shaders, in its order. The rows' own capture and record versions as built.
std::vector<core::SceneShader> SceneRows(const std::string& text) {
  static const float banner_light = 0.f;  // rays_banner_light_row's default
  static const std::map<std::string, std::span<const uint8_t>> SHADERS = {
      {"__rt_capture_rigid_blend_sm3_a", __rt_capture_rigid_blend_sm3_a},
      {"__motion_record_rigid_blend_sm3_a", __motion_record_rigid_blend_sm3_a},
      {"__motion_record_rigid_blend_wind_sm3_a", __motion_record_rigid_blend_wind_sm3_a},
      {"__rt_outside_view_world_kept", __rt_outside_view_world_kept},
      {"__rt_capture_rigid_blend_wind_sm3_a", __rt_capture_rigid_blend_sm3_a},  // gone with the flags' old main-view row: never drawn there
  };
  std::vector<core::SceneShader> rows;
  const std::regex row_text(R"(\{\.hash = 0x(95A90798|54FB9355), [^}]*(capture_shader|cascade_keep) = [^}]*\})");
  for (auto match = std::sregex_iterator(text.begin(), text.end(), row_text); match != std::sregex_iterator(); ++match) {
    const std::string row = match->str();
    const auto code = [&](const std::string& field) -> std::span<const uint8_t> {
      std::smatch name;
      if (!std::regex_search(row, name, std::regex("\\." + field + " = (\\w+)"))) return {};
      CHECK(SHADERS.contains(name[1]), "a shader this test does not know: %s", name[1].str().c_str());
      return SHADERS.contains(name[1]) ? SHADERS.at(name[1]) : std::span<const uint8_t>{};
    };
    rows.push_back({
        .hash = static_cast<uint32_t>(std::stoul((*match)[1], nullptr, 16)),
        .capture_shader = code("capture_shader"),
        .rows_shader = code("rows_shader"),
        .dynamic = row.find(".dynamic = true") != std::string::npos,
        .thin_row = (row.find(".thin_row = ") != std::string::npos) ? &banner_light : nullptr,
        .cascade_keep = code("cascade_keep"),
        .every_draw = row.find(".every_draw = true") != std::string::npos,
    });
    std::printf("row: %s\n", row.c_str());
  }
  return rows;
}

// A draw through its registered hooks, in their order, as command_action.hpp's RunCallbacks.
void Command(uint32_t shader_hash, const action::DrawIndexedArguments& arguments) {
  using Context = action::CommandContext<action::DrawIndexedArguments>;
  std::vector<action::internal::CallbackRegistration> hooks;
  if (action::internal::shared.data != nullptr) {
    action::internal::shared.data->callback_registrations_by_shader_hash.if_contains(shader_hash, [&](const auto& entry) {
      hooks.assign(entry.second.begin(), entry.second.end());
    });
  }
  Context command = {.cmd_list = &cmd_list, .arguments = arguments, .matched_shader_hash = shader_hash};
  std::vector<std::pair<action::CallbackResult<Context>, const void*>> results;
  for (const auto& hook : hooks) {
    if (hook.command_types != action::DrawIndexedArguments::COMMAND_TYPE) continue;
    action::CallbackResult<Context> result;
    hook.invoke(&command, hook.callback_data, &result);
    results.emplace_back(result, hook.callback_data);
  }
  context->DrawIndexedInstanced(arguments.index_count, arguments.instance_count, arguments.first_index, arguments.vertex_offset, arguments.first_instance);
  for (const auto& [result, data] : results) {
    command.callback_data = data;
    if (result.post_callback != nullptr) result.post_callback(command, result.post_data);
  }
  for (const auto& [result, data] : results) {
    command.callback_data = data;
    if (result.finalize_callback != nullptr) result.finalize_callback(command, result.post_data);
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) {
    std::printf("no device\n");
    return 2;
  }
  game_device.native = device;
  cmd_list.owner = &game_device;
  cmd_list.native = context;

  std::string addon = Load(argv[1]);
  if (argc > 3) {
    // The faults that must fail: a text of the add-on's changed.
    constexpr std::array<std::array<const char*, 3>, 7> FAULTS = {{
        {"pole", "    {.hash = 0x54FB9355, .dynamic = true, .cascade_keep", "    {.hash = 0x00000001, .dynamic = true, .cascade_keep"},
        {"flag", "    {.hash = 0x95A90798, .dynamic = true, .thin_row", "    {.hash = 0x00000001, .dynamic = true, .thin_row"},
        {"every_draw", ".every_draw = true}", "}"},
        {"last_view", "rt_host.cascade_last_view = true;", ""},
        {"world", "rt_host.cascade_world = true;", ""},
        {"casters", "rt_settings.casters_out_of_view = rt_settings.sun_shadows;", ""},
        {"map", "desc.Width >= 1024", "desc.Width == desc.Height"},
    }};
    const auto fault = std::ranges::find_if(FAULTS, [&](const auto& planted) { return std::strcmp(planted[0], argv[3]) == 0; });
    size_t planted = 0;
    if (fault != FAULTS.end()) {
      for (size_t place = addon.find((*fault)[1]); place != std::string::npos; place = addon.find((*fault)[1], place + 1)) {
        addon.replace(place, std::strlen((*fault)[1]), (*fault)[2]);
        ++planted;
      }
    }
    CHECK(planted != 0, "no fault %s", argv[3]);
    std::printf("PLANTED FAULT %s, %zu places\n", argv[3], planted);
  }
  const auto says = [&](const char* text) { return addon.find(text) != std::string::npos; };

  // The scene as the add-on installs it.
  const std::vector<core::SceneShader> rows = SceneRows(addon);
  core::Host host = {
      .camera = [](ID3D11Buffer*, core::Camera*) { return true; },
      .cascade_world = says("rt_host.cascade_world = true;"),
      .cascade_target = [](const D3D11_TEXTURE2D_DESC& desc) {
        return desc.ArraySize == 1 && desc.Width >= 1024 && desc.Format == DXGI_FORMAT_R32_TYPELESS;
      },
      .cascade_last_view = says("rt_host.cascade_last_view = true;"),
  };
  if (!says("return desc.ArraySize == 1 && desc.Width >= 1024 && desc.Format == DXGI_FORMAT_R32_TYPELESS;")) {
    host.cascade_target = [](const D3D11_TEXTURE2D_DESC& desc) {
      return desc.ArraySize == 1 && desc.Width == desc.Height && desc.Format == DXGI_FORMAT_R32_TYPELESS;
    };
  }
  const bool casters_with_sun = says("rt_settings.casters_out_of_view = rt_settings.sun_shadows;");
  core::InstallScene(rows, host);

  // The game's shaders, meshes and constants.
  const std::array<D3D11_INPUT_ELEMENT_DESC, 10> elements = {{
      {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, D3D11_APPEND_ALIGNED_ELEMENT, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, D3D11_APPEND_ALIGNED_ELEMENT, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, D3D11_APPEND_ALIGNED_ELEMENT, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"NORMAL", 1, DXGI_FORMAT_R32G32B32_FLOAT, 0, D3D11_APPEND_ALIGNED_ELEMENT, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"NORMAL", 2, DXGI_FORMAT_R32G32B32_FLOAT, 0, D3D11_APPEND_ALIGNED_ELEMENT, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, D3D11_APPEND_ALIGNED_ELEMENT, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"POSITION", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
      {"POSITION", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
      {"POSITION", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1},
      {"TEXCOORD", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 48, D3D11_INPUT_PER_INSTANCE_DATA, 1},
  }};
  constexpr UINT WORLD_STRIDE = CORNER;
  const D3D11_SO_DECLARATION_ENTRY world_output = {.SemanticName = "TEXCOORD", .SemanticIndex = 0, .ComponentCount = 4};
  std::map<uint32_t, Shader> shaders;
  for (const uint32_t hash : {FLAG, POLE}) {
    const std::string code = Load(std::format("{}/dump_shader_twrome2_pack/cso/0x{:08X}.vs_4_0.cso", argv[2], hash));
    Shader& shader = shaders[hash];
    if (code.empty() || FAILED(device->CreateVertexShader(code.data(), code.size(), nullptr, &shader.vertex))
        || FAILED(device->CreateGeometryShaderWithStreamOutput(code.data(), code.size(), &world_output, 1, &WORLD_STRIDE, 1, D3D11_SO_NO_RASTERIZED_STREAM,
                                                               nullptr, &shader.world))
        || FAILED(device->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()), code.data(), code.size(), &shader.layout))) {
      std::printf("%08X not made\n", hash);
      return 2;
    }
  }
  std::mt19937 random(1222);
  std::uniform_real_distribution<float> any(-1.f, 1.f);
  const auto make_mesh = [&](uint32_t shader, UINT indices) {
    std::vector<Vertex> vertices((indices / 3) + 2);
    for (Vertex& vertex : vertices) {
      for (float& value : std::span(reinterpret_cast<float*>(&vertex), sizeof(Vertex) / 4)) value = any(random);
    }
    std::vector<uint16_t> order(indices);
    for (UINT index = 0; index < indices; ++index) order[index] = static_cast<uint16_t>((index / 3) + (index % 3));
    return Mesh{.shader = shader, .indices = indices, .vertex_buffer = Buffer(vertices.data(), vertices.size() * sizeof(Vertex), D3D11_BIND_VERTEX_BUFFER),
                .index_buffer = Buffer(order.data(), order.size() * 2, D3D11_BIND_INDEX_BUFFER)};
  };
  const Mesh pole = make_mesh(POLE, 54);    // the counts of the traces
  const Mesh flag = make_mesh(FLAG, 3456);
  const Mesh ship_part = make_mesh(POLE, 96);
  const auto somewhere = [&] {
    Rows made = {};
    for (auto& row : made) {
      for (float& value : row) value = any(random);
    }
    for (size_t row = 0; row < 3; ++row) made[row][3] *= 400.f;
    return made;
  };
  std::array<std::vector<float>, 3> constants = {std::vector<float>(36 * 4), std::vector<float>(36 * 4), std::vector<float>(36 * 4)};
  for (auto& values : constants) {
    for (float& value : values) value = any(random) + 2.f;
  }
  const std::array<ComPtr<ID3D11Buffer>, 3> constant_buffers = {Buffer(constants[0].data(), 36 * 16, D3D11_BIND_CONSTANT_BUFFER),
                                                                Buffer(constants[1].data(), 36 * 16, D3D11_BIND_CONSTANT_BUFFER),
                                                                Buffer(constants[2].data(), 36 * 16, D3D11_BIND_CONSTANT_BUFFER)};
  const auto geometry_constants = Buffer(constants[2].data(), 36 * 16, D3D11_BIND_CONSTANT_BUFFER);  // the game's own at the geometry shader's b0
  constexpr UINT RING = 64;
  const auto instance_buffer = Buffer(nullptr, size_t{RING} * INSTANCE_STRIDE, D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_DYNAMIC);
  const auto square_map = Depth(2048, 2048, DXGI_FORMAT_R32_TYPELESS, DXGI_FORMAT_D32_FLOAT);
  const auto low_map = Depth(2048, 1024, DXGI_FORMAT_R32_TYPELESS, DXGI_FORMAT_D32_FLOAT);
  const auto main_depth = Depth(VIEW, VIEW, DXGI_FORMAT_R24G8_TYPELESS, DXGI_FORMAT_D24_UNORM_S8_UINT);
  const auto picture_depth = Depth(1024, 1024, DXGI_FORMAT_R24G8_TYPELESS, DXGI_FORMAT_D24_UNORM_S8_UINT);  // a UI's small 3D view

  auto& runtime = core::internal::runtime;
  auto& bridge = twattila::dlaa_bridge::bridge;
  bridge.ray_tracing = true;
  bridge.width = VIEW;
  bridge.height = VIEW;
  bridge.input_width = VIEW;
  bridge.input_height = VIEW;
  core::internal::active.store(true);
  UINT ring_place = 0;
  uint32_t state_lost = 0;

  // One of the game's draws, one instance, into `depth`: its rows written over the last draw's (refilled) or after them.
  const auto draw = [&](const GameDraw& game, ID3D11DepthStencilView* depth, const D3D11_VIEWPORT& viewport, bool ring) {
    const UINT place = ring ? (ring_place++ % RING) : 0u;
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(instance_buffer.Get(), 0, (place == 0) ? D3D11_MAP_WRITE_DISCARD : D3D11_MAP_WRITE_NO_OVERWRITE, 0, &mapped))) std::exit(2);
    std::memcpy(static_cast<uint8_t*>(mapped.pData) + (size_t{place} * INSTANCE_STRIDE), &game.rows, sizeof(game.rows));
    context->Unmap(instance_buffer.Get(), 0);
    const Shader& shader = shaders.at(game.mesh->shader);
    const std::array<ID3D11Buffer*, 2> buffers = {game.mesh->vertex_buffer.Get(), instance_buffer.Get()};
    constexpr std::array<UINT, 2> STRIDES = {sizeof(Vertex), INSTANCE_STRIDE};
    constexpr std::array<UINT, 2> OFFSETS = {};
    context->IASetInputLayout(shader.layout.Get());
    context->IASetVertexBuffers(0, 2, buffers.data(), STRIDES.data(), OFFSETS.data());
    context->IASetIndexBuffer(game.mesh->index_buffer.Get(), DXGI_FORMAT_R16_UINT, 0);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(shader.vertex.Get(), nullptr, 0);
    const std::array<ID3D11Buffer*, 3> bound = {constant_buffers[0].Get(), constant_buffers[1].Get(), constant_buffers[2].Get()};
    context->VSSetConstantBuffers(0, 3, bound.data());
    context->GSSetConstantBuffers(0, 1, geometry_constants.GetAddressOf());
    context->OMSetRenderTargets(0, nullptr, depth);
    context->RSSetViewports(1, &viewport);
    Command(game.mesh->shader, {.index_count = game.mesh->indices, .instance_count = 1, .first_instance = place});
    ComPtr<ID3D11VertexShader> vertex_shader;
    ComPtr<ID3D11GeometryShader> geometry_shader;
    ComPtr<ID3D11Buffer> target;
    ComPtr<ID3D11Buffer> geometry_bound;
    context->VSGetShader(&vertex_shader, nullptr, nullptr);
    context->GSGetShader(&geometry_shader, nullptr, nullptr);
    context->SOGetTargets(1, &target);
    context->GSGetConstantBuffers(0, 1, &geometry_bound);
    if (vertex_shader != shader.vertex || geometry_shader || target || geometry_bound != geometry_constants) ++state_lost;
  };
  // Where the game's shader puts a draw's triangles in the world.
  const auto reference = [&](const GameDraw& game) {
    const auto output = Buffer(nullptr, size_t{game.mesh->indices} * CORNER, D3D11_BIND_STREAM_OUTPUT);
    const auto rows_buffer = Buffer(&game.rows, sizeof(game.rows), D3D11_BIND_VERTEX_BUFFER);
    const Shader& shader = shaders.at(game.mesh->shader);
    const std::array<ID3D11Buffer*, 2> buffers = {game.mesh->vertex_buffer.Get(), rows_buffer.Get()};
    constexpr std::array<UINT, 2> STRIDES = {sizeof(Vertex), INSTANCE_STRIDE};
    constexpr std::array<UINT, 2> OFFSETS = {};
    constexpr UINT START = 0;
    context->IASetInputLayout(shader.layout.Get());
    context->IASetVertexBuffers(0, 2, buffers.data(), STRIDES.data(), OFFSETS.data());
    context->IASetIndexBuffer(game.mesh->index_buffer.Get(), DXGI_FORMAT_R16_UINT, 0);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(shader.vertex.Get(), nullptr, 0);
    const std::array<ID3D11Buffer*, 3> bound = {constant_buffers[0].Get(), constant_buffers[1].Get(), constant_buffers[2].Get()};
    context->VSSetConstantBuffers(0, 3, bound.data());
    context->GSSetShader(shader.world.Get(), nullptr, 0);
    context->SOSetTargets(1, output.GetAddressOf(), &START);
    context->DrawIndexedInstanced(game.mesh->indices, 1, 0, 0, 0);
    context->SOSetTargets(0, nullptr, nullptr);
    context->GSSetShader(nullptr, nullptr, 0);
    return Read(output.Get(), 0, game.mesh->indices);
  };

  constexpr D3D11_VIEWPORT WHOLE = {0.f, 0.f, VIEW, VIEW, 0.f, 1.f};
  const GameDraw ship = {.mesh = &ship_part, .rows = somewhere()};
  // The scene a frame leaves, then the next frame (Trace's own bookkeeping).
  const auto end_frame = [&] {
    const std::unique_lock lock(runtime.mutex);
    for (const auto& capture : runtime.captures) {
      auto& seen = runtime.known[capture.key];
      seen.frame = runtime.frame;
      seen.placed_mesh = (capture.flags & twattila::dlaa_bridge::RT_INSTANCED) != 0;
    }
    runtime.captures.clear();
    runtime.captured_keys.clear();
    runtime.masks.clear();
    runtime.placements.clear();
    runtime.drawn.clear();
    runtime.captured_vertices = 0;
    ++runtime.frame;
    runtime.camera_moving = true;
    context->Flush();
  };
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.settings = {.sun_shadows = true};
    runtime.settings.casters_out_of_view = casters_with_sun;
    runtime.frame = 100;
    runtime.traced_frame = 0;
    // A placed mesh rests in some frames under a still camera, and this scene has one alone: no main-view capture at all then,
    // which the shadow pass waits for (the game's terrain, dynamic, is captured every frame).
    runtime.camera_moving = true;
  }
  // A frame before the first: the main view alone (the shadow pass's test takes its camera).
  draw(ship, main_depth.Get(), WHOLE, false);
  size_t ship_captures = 0;
  {
    const std::unique_lock lock(runtime.mutex);
    ship_captures = runtime.captures.size();
  }
  CHECK(ship_captures == 1, "the ship's part in the main view: %zu captures", ship_captures);
  end_frame();

  struct Case {
    const char* name;
    ID3D11DepthStencilView* map;
    bool ring;
    bool sun_shadows;
    bool in_scene;
  };
  const std::array<Case, 6> cases = {{
      {"square map, rows refilled", square_map.Get(), false, true, true},
      {"square map, rows in a ring", square_map.Get(), true, true, true},
      {"2048 x 1024 map, rows refilled", low_map.Get(), false, true, true},
      {"2048 x 1024 map, rows in a ring", low_map.Get(), true, true, true},
      {"a UI's small view", picture_depth.Get(), false, true, false},
      {"the rays' AO without their sun shadows", square_map.Get(), false, false, false},
  }};
  for (const Case& each : cases) {
    {
      const std::unique_lock lock(runtime.mutex);
      runtime.settings.sun_shadows = each.sun_shadows;
      runtime.settings.ambient_occlusion = !each.sun_shadows;  // with no effect of the rays nothing is captured at all
      runtime.settings.casters_out_of_view = casters_with_sun && each.sun_shadows;
    }
    std::array<GameDraw, 5> poles;
    for (GameDraw& one : poles) one = {.mesh = &pole, .rows = somewhere()};
    const std::array<GameDraw, 2> flags = {{{.mesh = &flag, .rows = somewhere()}, {.mesh = &flag, .rows = somewhere()}}};
    // Each triangle and how many cascades it was drawn into.
    std::map<Triangle, uint32_t> drawn;
    const auto shadow_draw = [&](const GameDraw& game, UINT cascade) {
      const D3D11_VIEWPORT quarter = {static_cast<float>((cascade % 2) * 512), static_cast<float>((cascade / 2) * 512), 512.f, 512.f, 0.f, 1.f};
      draw(game, each.map, quarter, each.ring);
    };
    for (UINT cascade = 0; cascade < 4; ++cascade) {
      for (const GameDraw& one : poles) shadow_draw(one, cascade);
      if (cascade >= 2) shadow_draw(flags[0], cascade);
      if (cascade == 3) shadow_draw(flags[1], cascade);
    }
    if (each.in_scene) {
      for (const GameDraw& one : poles) {
        for (const Triangle& triangle : reference(one)) drawn[triangle] += 4;
      }
      for (const Triangle& triangle : reference(flags[0])) drawn[triangle] += 2;
      for (const Triangle& triangle : reference(flags[1])) drawn[triangle] += 1;
    }
    draw(ship, main_depth.Get(), WHOLE, each.ring);
    size_t before_trace = 0;
    size_t placements = 0;
    std::vector<std::array<UINT, 2>> ranges;
    {
      const std::unique_lock lock(runtime.mutex);
      for (const auto& capture : runtime.captures) ranges.push_back({capture.first_vertex, capture.vertex_count});
      before_trace = runtime.captures.size();
      placements = runtime.placements.size();
      runtime.traced_frame = runtime.frame;
    }
    // The banners themselves: 3D UI, after the trace.
    for (const GameDraw& one : poles) draw(one, main_depth.Get(), WHOLE, each.ring);
    for (const GameDraw& one : flags) draw(one, main_depth.Get(), WHOLE, each.ring);
    size_t after_trace = 0;
    {
      const std::unique_lock lock(runtime.mutex);
      after_trace = runtime.captures.size() + runtime.placements.size() - before_trace - placements;
    }
    std::map<Triangle, uint32_t> scene;
    for (const auto& [first, count] : ranges) {
      for (const Triangle& triangle : Read(runtime.objects.captured.Get(), first, count)) ++scene[triangle];
    }
    size_t missing = 0;
    size_t foreign = 0;
    size_t too_often = 0;
    size_t copies = 0;
    for (const auto& [triangle, cascades] : drawn) missing += scene.contains(triangle) ? 0 : 1;
    for (const auto& [triangle, count] : scene) {
      copies += count;
      foreign += drawn.contains(triangle) ? 0 : 1;
      too_often += (drawn.contains(triangle) && count > drawn.at(triangle)) ? 1 : 0;
    }
    std::printf("%s: %zu triangles drawn into the map, %zu missing in the scene, %zu foreign, %zu too often; %zu in %zu captures; the ship's part placed %zu times; "
                "after the trace %zu\n",
                each.name, drawn.size(), missing, foreign, too_often, copies, before_trace, placements, after_trace);
    CHECK(!each.in_scene || drawn.size() == (5 * 18) + (2 * 1152), "%s: the references are not apart (%zu)", each.name, drawn.size());
    CHECK(missing == 0 && foreign == 0 && too_often == 0, "%s", each.name);
    CHECK(placements == 1 && after_trace == 0, "%s", each.name);
    end_frame();
  }
  std::printf("draws that left the game's state changed: %u\n", state_lost);
  CHECK(state_lost == 0, "the game's state");
  CHECK(device->GetDeviceRemovedReason() == S_OK, "the device was lost");
  std::printf(failures == 0 ? "PASS\n" : "%d FAILED\n", failures);
  std::fflush(stdout);
  // As tw_rt_state: the core's statics outlive the device here.
  std::_Exit(failures == 0 ? 0 : 1);
}
