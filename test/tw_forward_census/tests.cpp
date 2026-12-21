// The Forward Census's log (forward_census.hpp, I0a: d_gall_forward_rt_1218.md section 8): the header's own code on WARP,
// ReShade's command list and queue mocked, the shaders planted by hash.
// 1. A planted draw list (a G-buffer and a sun map draw, readers, a twin, the other forward passes, the fog pass, an OIT
//    batch, helper requests between them) gives the expected log, byte for byte.
// 2. Must fail: one planted state changed (blend, depth write, a target slot, a request's place, the fog pass's place)
//    changes the log, and only in the lines that name it.
// 3. Outside the census frame no event touches its command list or queue (null here); every draw of the frame leaves the
//    game's targets, UAVs, blend, depth and stream output states bound as they were.
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/forward_census.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace census = twattila::forward_census;
namespace bridge = twattila::dlaa_bridge;
namespace core = twattila::rt_scene;

static uint32_t log_lines = 0;
extern "C" __declspec(dllexport) const char* const NAME = "Forward census test";
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) { ++log_lines; }
}

#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); return false; } } while (false)

namespace {

constexpr UINT SIZE = 64;
constexpr UINT ATLAS = 1024;
constexpr uint32_t SCENE_VS = 0x5CE0E001;  // no game's: the test's own scene shader row
constexpr uint32_t OTHER_VS = 0x5CE0E002;
constexpr uint32_t GBUFFER_PS = 0x5CE0E003;
constexpr uint32_t READER = 0x001EE3E0;
constexpr uint32_t TDD_TWIN = 0x085620ED;
constexpr uint32_t OIT_READER = 0x0F7F49E2;
constexpr std::array<uint32_t, 4> OTHER = {0x00B0264C, 0x00F6A0A7, 0x030648D7, 0x03616B82};
constexpr uint32_t FOG = 0xA6A0F887;

// One planted state changed (2.).
enum class Change : uint8_t { NONE, BLEND, DEPTH_WRITE, TARGET_SLOT, REQUEST_PLACE, FOG_PLACE, CHANGES };

struct CommandList : mock::CommandList {
  std::map<std::string, uint64_t> data;
  void get_private_data(const uint8_t guid[16], uint64_t* value) const override {
    const auto found = data.find(std::string(reinterpret_cast<const char*>(guid), 16));
    *value = (found != data.end()) ? found->second : 0;
  }
  void set_private_data(const uint8_t guid[16], const uint64_t value) override { data[std::string(reinterpret_cast<const char*>(guid), 16)] = value; }
};

struct Queue : reshade::api::command_queue {
  mock::Device* owner = nullptr;
  ID3D11DeviceContext* native = nullptr;
  reshade::api::device* get_device() override { return owner; }
  uint64_t get_native() const override { return reinterpret_cast<uint64_t>(native); }
  void get_private_data(const uint8_t[16], uint64_t* value) const override { *value = 0; }
  void set_private_data(const uint8_t[16], const uint64_t) override {}
  reshade::api::command_queue_type get_type() const override { return reshade::api::command_queue_type::graphics; }
  void wait_idle() const override {}
  void flush_immediate_command_list() const override {}
  reshade::api::command_list* get_immediate_command_list() override { return nullptr; }
  void begin_debug_event(const char*, const float[4]) override {}
  void end_debug_event() override {}
  void insert_debug_marker(const char*, const float[4]) override {}
  bool wait(reshade::api::fence, uint64_t) override { return false; }
  bool signal(reshade::api::fence, uint64_t) override { return false; }
  uint64_t get_timestamp_frequency() const override { return 0; }
};

struct Target {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11RenderTargetView> target;
  ComPtr<ID3D11DepthStencilView> depth;
  ComPtr<ID3D11ShaderResourceView> view;
};

struct Fixture {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  mock::Device game_device;
  CommandList cmd_list;
  Queue queue;
  std::map<uint32_t, std::unique_ptr<renodx::utils::pipeline::PipelineInfo>> shaders;
  Target colour;
  Target colour_srgb;
  Target depth;
  Target atlas;
  ComPtr<ID3D11Buffer> mesh_a;
  ComPtr<ID3D11Buffer> mesh_b;
  ComPtr<ID3D11Buffer> indices;
  ComPtr<ID3D11Buffer> shadow_constants;
  ComPtr<ID3D11UnorderedAccessView> heads;
  ComPtr<ID3D11UnorderedAccessView> nodes;
  ComPtr<ID3D11VertexShader> vertex_shader;
};

bool MakeTarget(ID3D11Device* device, UINT size, DXGI_FORMAT format, DXGI_FORMAT target, DXGI_FORMAT depth, DXGI_FORMAT view, Target* made) {
  const UINT binds = (target != DXGI_FORMAT_UNKNOWN ? D3D11_BIND_RENDER_TARGET : 0u) | (depth != DXGI_FORMAT_UNKNOWN ? D3D11_BIND_DEPTH_STENCIL : 0u)
                     | (view != DXGI_FORMAT_UNKNOWN ? D3D11_BIND_SHADER_RESOURCE : 0u);
  const D3D11_TEXTURE2D_DESC desc = {.Width = size, .Height = size, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {1, 0},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = binds};
  CHECK(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &made->texture)));
  if (target != DXGI_FORMAT_UNKNOWN) {
    const D3D11_RENDER_TARGET_VIEW_DESC view_desc = {.Format = target, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D};
    CHECK(SUCCEEDED(device->CreateRenderTargetView(made->texture.Get(), &view_desc, &made->target)));
  }
  if (depth != DXGI_FORMAT_UNKNOWN) {
    const D3D11_DEPTH_STENCIL_VIEW_DESC view_desc = {.Format = depth, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
    CHECK(SUCCEEDED(device->CreateDepthStencilView(made->texture.Get(), &view_desc, &made->depth)));
  }
  if (view != DXGI_FORMAT_UNKNOWN) {
    const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = view, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
    CHECK(SUCCEEDED(device->CreateShaderResourceView(made->texture.Get(), &view_desc, &made->view)));
  }
  return true;
}

bool Setup(Fixture* fixture) {
  auto& f = *fixture;
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_1;
  // WARP: the test reads a log of bindings and counted samples of flat triangles back.
  CHECK(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter(true).Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &f.device, nullptr,
                                    &f.context)));
  f.game_device.native = f.device;
  f.cmd_list.owner = &f.game_device;
  f.cmd_list.native = f.context;
  f.queue.owner = &f.game_device;
  f.queue.native = f.context.Get();
  renodx::utils::state::OnInitCommandList(&f.cmd_list);
  for (const auto& [hash, stage] : std::initializer_list<std::pair<uint32_t, reshade::api::pipeline_stage>>{
           {SCENE_VS, reshade::api::pipeline_stage::vertex_shader},
           {OTHER_VS, reshade::api::pipeline_stage::vertex_shader},
           {GBUFFER_PS, reshade::api::pipeline_stage::pixel_shader},
           {READER, reshade::api::pipeline_stage::pixel_shader},
           {TDD_TWIN, reshade::api::pipeline_stage::pixel_shader},
           {OIT_READER, reshade::api::pipeline_stage::pixel_shader},
           {OTHER[0], reshade::api::pipeline_stage::pixel_shader},
           {OTHER[1], reshade::api::pipeline_stage::pixel_shader},
           {OTHER[2], reshade::api::pipeline_stage::pixel_shader},
           {OTHER[3], reshade::api::pipeline_stage::pixel_shader},
           {FOG, reshade::api::pipeline_stage::pixel_shader}}) {
    auto info = std::make_unique<renodx::utils::pipeline::PipelineInfo>();
    info->shader_details.push_back({.shader_hash = hash, .stage = stage});
    f.shaders[hash] = std::move(info);
  }
  CHECK(MakeTarget(f.device.Get(), SIZE, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_UNKNOWN, &f.colour));
  CHECK(MakeTarget(f.device.Get(), SIZE, DXGI_FORMAT_R8G8B8A8_TYPELESS, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_UNKNOWN,
                   &f.colour_srgb));
  CHECK(MakeTarget(f.device.Get(), SIZE, DXGI_FORMAT_R32_TYPELESS, DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_D32_FLOAT, DXGI_FORMAT_UNKNOWN, &f.depth));
  CHECK(MakeTarget(f.device.Get(), ATLAS, DXGI_FORMAT_R32_TYPELESS, DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_D32_FLOAT, DXGI_FORMAT_R32_FLOAT, &f.atlas));
  f.context->ClearDepthStencilView(f.depth.depth.Get(), D3D11_CLEAR_DEPTH, 0.5f, 0);
  const D3D11_BUFFER_DESC mesh_desc = {.ByteWidth = 64, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_VERTEX_BUFFER};
  CHECK(SUCCEEDED(f.device->CreateBuffer(&mesh_desc, nullptr, &f.mesh_a)) && SUCCEEDED(f.device->CreateBuffer(&mesh_desc, nullptr, &f.mesh_b)));
  constexpr std::array<uint16_t, 4> INDICES = {0, 1, 2, 0};
  const D3D11_BUFFER_DESC index_desc = {.ByteWidth = sizeof(INDICES), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_INDEX_BUFFER};
  const D3D11_SUBRESOURCE_DATA index_data = {.pSysMem = INDICES.data()};
  CHECK(SUCCEEDED(f.device->CreateBuffer(&index_desc, &index_data, &f.indices)));
  // shadowmap_PS as the census reads it: the fade at byte 544, the split count 556, the distances from 576, the bounds from 656.
  std::array<float, 192> constants = {};
  constants[136] = 300.f;
  constants[137] = 400.f;
  constants[139] = 4.f;
  for (size_t split = 0; split < 5; ++split) constants[144 + (4 * split)] = 10.f * static_cast<float>(split + 1);
  for (size_t bound = 0; bound < 16; ++bound) constants[164 + bound] = 0.5f * static_cast<float>(bound);
  const D3D11_BUFFER_DESC constant_desc = {.ByteWidth = sizeof(constants), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA constant_data = {.pSysMem = constants.data()};
  CHECK(SUCCEEDED(f.device->CreateBuffer(&constant_desc, &constant_data, &f.shadow_constants)));
  // The OIT lists: a list of two nodes, an empty pixel, a list of one, a dropped pixel; three of eight nodes allocated.
  constexpr std::array<uint32_t, 4> HEADS = {0, 0xFFFFFFFF, 2, 0xFFFFFFFE};
  std::array<uint32_t, 24> nodes = {};
  nodes[2] = 1;
  nodes[5] = 0xFFFFFFFF;
  nodes[8] = 0xFFFFFFFF;
  const D3D11_BUFFER_DESC heads_desc = {.ByteWidth = sizeof(HEADS), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                        .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
  const D3D11_BUFFER_DESC nodes_desc = {.ByteWidth = sizeof(nodes), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                        .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = 12};
  const D3D11_SUBRESOURCE_DATA heads_data = {.pSysMem = HEADS.data()};
  const D3D11_SUBRESOURCE_DATA nodes_data = {.pSysMem = nodes.data()};
  ComPtr<ID3D11Buffer> heads_buffer;
  ComPtr<ID3D11Buffer> nodes_buffer;
  CHECK(SUCCEEDED(f.device->CreateBuffer(&heads_desc, &heads_data, &heads_buffer)) && SUCCEEDED(f.device->CreateBuffer(&nodes_desc, &nodes_data, &nodes_buffer)));
  const D3D11_UNORDERED_ACCESS_VIEW_DESC heads_view = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
                                                       .Buffer = {.NumElements = 4, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
  const D3D11_UNORDERED_ACCESS_VIEW_DESC nodes_view = {.Format = DXGI_FORMAT_UNKNOWN, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
                                                       .Buffer = {.NumElements = 8, .Flags = D3D11_BUFFER_UAV_FLAG_COUNTER}};
  CHECK(SUCCEEDED(f.device->CreateUnorderedAccessView(heads_buffer.Get(), &heads_view, &f.heads))
        && SUCCEEDED(f.device->CreateUnorderedAccessView(nodes_buffer.Get(), &nodes_view, &f.nodes)));
  // A triangle over the whole viewport; its depth is the viewport's (MinDepth = MaxDepth).
  constexpr std::string_view SHADER = "float4 main(uint id : SV_VertexID) : SV_Position { return float4(id == 1 ? 3 : -1, id == 2 ? -3 : 1, 0.5, 1); }";
  ComPtr<ID3DBlob> code;
  CHECK(SUCCEEDED(D3DCompile(SHADER.data(), SHADER.size(), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &code, nullptr))
        && SUCCEEDED(f.device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &f.vertex_shader)));
  return true;
}

struct Planted {
  uint32_t vertex_shader = OTHER_VS;
  uint32_t pixel_shader = 0;
  std::vector<ID3D11RenderTargetView*> colours;
  ID3D11DepthStencilView* depth = nullptr;
  std::vector<ID3D11UnorderedAccessView*> uavs;  // from the first slot after the colours
  D3D11_BLEND_DESC blend = {};
  bool depth_write = false;
  D3D11_RASTERIZER_DESC raster = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  float z = 0.5f;
  UINT size = SIZE;
  ID3D11Buffer* mesh = nullptr;
  uint32_t instances = 1;
};

constexpr D3D11_RENDER_TARGET_BLEND_DESC Blend(bool enable, D3D11_BLEND source, D3D11_BLEND destination) {
  return {.BlendEnable = enable ? TRUE : FALSE, .SrcBlend = source, .DestBlend = destination, .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ONE,
          .DestBlendAlpha = D3D11_BLEND_ZERO, .BlendOpAlpha = D3D11_BLEND_OP_ADD, .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL};
}

// The output merger's and the stream output's bindings, to compare before and after a draw's census (3.).
std::vector<uintptr_t> Bindings(ID3D11DeviceContext* context) {
  std::array<ID3D11RenderTargetView*, 8> colours = {};
  std::array<ID3D11UnorderedAccessView*, 8> uavs = {};
  ComPtr<ID3D11DepthStencilView> depth;
  context->OMGetRenderTargetsAndUnorderedAccessViews(8, colours.data(), &depth, 0, 8, uavs.data());
  std::array<float, 4> factor = {};
  UINT mask = 0;
  UINT reference = 0;
  ComPtr<ID3D11BlendState> blend;
  ComPtr<ID3D11DepthStencilState> depth_state;
  context->OMGetBlendState(&blend, factor.data(), &mask);
  context->OMGetDepthStencilState(&depth_state, &reference);
  std::array<ID3D11Buffer*, 4> stream_out = {};
  context->SOGetTargets(4, stream_out.data());
  std::vector<uintptr_t> bound = {reinterpret_cast<uintptr_t>(depth.Get()), reinterpret_cast<uintptr_t>(blend.Get()),
                                  reinterpret_cast<uintptr_t>(depth_state.Get()), mask, reference};
  const auto add = [&bound](auto& views) {
    for (auto* view : views) {
      bound.push_back(reinterpret_cast<uintptr_t>(view));
      if (view != nullptr) {
        view->Release();
      }
    }
  };
  add(colours);
  add(uavs);
  add(stream_out);
  return bound;
}

// The planted draw bound as the game would, then its event.
bool Draw(Fixture* fixture, const Planted& planted) {
  auto& f = *fixture;
  const std::array<UINT, 8> counters = {3, 3, 3, 3, 3, 3, 3, 3};  // three nodes allocated
  f.context->OMSetRenderTargetsAndUnorderedAccessViews(static_cast<UINT>(planted.colours.size()), planted.colours.data(), planted.depth,
                                                       static_cast<UINT>(planted.colours.size()), static_cast<UINT>(planted.uavs.size()), planted.uavs.data(),
                                                       counters.data());
  ComPtr<ID3D11BlendState> blend;
  ComPtr<ID3D11DepthStencilState> depth;
  ComPtr<ID3D11RasterizerState> raster;
  D3D11_DEPTH_STENCIL_DESC depth_desc = {.DepthEnable = TRUE, .DepthWriteMask = planted.depth_write ? D3D11_DEPTH_WRITE_MASK_ALL : D3D11_DEPTH_WRITE_MASK_ZERO,
                                         .DepthFunc = D3D11_COMPARISON_LESS_EQUAL, .StencilReadMask = 0xFF, .StencilWriteMask = 0xFF};
  depth_desc.FrontFace = {.StencilFailOp = D3D11_STENCIL_OP_KEEP, .StencilDepthFailOp = D3D11_STENCIL_OP_KEEP, .StencilPassOp = D3D11_STENCIL_OP_KEEP,
                          .StencilFunc = D3D11_COMPARISON_ALWAYS};
  depth_desc.BackFace = depth_desc.FrontFace;
  CHECK(SUCCEEDED(f.device->CreateBlendState(&planted.blend, &blend)) && SUCCEEDED(f.device->CreateDepthStencilState(&depth_desc, &depth))
        && SUCCEEDED(f.device->CreateRasterizerState(&planted.raster, &raster)));
  constexpr std::array<float, 4> FACTOR = {};
  f.context->OMSetBlendState(blend.Get(), FACTOR.data(), 0xFFFFFFFF);
  f.context->OMSetDepthStencilState(depth.Get(), 0);
  f.context->RSSetState(raster.Get());
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(planted.size), .Height = static_cast<float>(planted.size), .MinDepth = planted.z,
                                   .MaxDepth = planted.z};
  f.context->RSSetViewports(1, &viewport);
  constexpr UINT STRIDE = 16;
  constexpr UINT OFFSET = 0;
  f.context->IASetVertexBuffers(0, 1, &planted.mesh, &STRIDE, &OFFSET);
  f.context->IASetIndexBuffer(f.indices.Get(), DXGI_FORMAT_R16_UINT, 0);
  f.context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  f.context->VSSetShader(f.vertex_shader.Get(), nullptr, 0);
  namespace tracked = renodx::utils::state::internal;
  tracked::WithCommandListState(tracked::GetCommandListStateHandle(&f.cmd_list), [&](auto& state) {
    auto& infos = state.snapshot.bound_pipeline_infos;
    infos[renodx::utils::pipeline::GetShaderStageIndex(reshade::api::pipeline_stage::vertex_shader)] = f.shaders.at(planted.vertex_shader).get();
    infos[renodx::utils::pipeline::GetShaderStageIndex(reshade::api::pipeline_stage::pixel_shader)] = f.shaders.at(planted.pixel_shader).get();
  });
  const auto before = Bindings(f.context.Get());
  CHECK(!census::internal::OnDrawIndexed(&f.cmd_list, 3, planted.instances, 0, 0, 0));
  CHECK(Bindings(f.context.Get()) == before);
  return true;
}

// What dlaa_bridge's Request leaves on the bridge (its value, its kind's time), or a steady request in an old tick.
void Request(bridge::RequestKind kind, bool new_tick = true) {
  auto& shared = bridge::bridge;
  shared.value = (shared.value + 1) | 1u;
  shared.requested_ms[kind] += new_tick ? 16 : 0;
  shared.pending = !new_tick;
  shared.pending_kind = kind;
}

void Present(Fixture* fixture) { census::internal::OnPresent(&fixture->queue, nullptr, nullptr, nullptr, 0, nullptr); }

// The planted frame, `change` made to it: its log.
bool Census(Fixture* fixture, Change change, std::string* log) {
  auto& f = *fixture;
  auto& runtime = core::internal::runtime;
  auto& shared = bridge::bridge;
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.frame = 7;
    runtime.traced_frame = 6;
    runtime.occlusion_frame = 6;
  }
  twattila::frame_history::tonemapped.store(false);
  shared.value = 10;  // the last frame's requests answered
  shared.requested_ms = {1000, 1000, 1000, 1000, 1000, 1000, 1000};
  shared.pending = false;
  ID3D11ShaderResourceView* const no_view = nullptr;
  f.context->PSSetShaderResources(9, 1, &no_view);
  std::unique_ptr<renodx::utils::settings::Setting>(census::Button("Test"))->on_change();
  Present(&f);  // the frame starts

  D3D11_BLEND_DESC opaque = {};
  for (auto& target : opaque.RenderTarget) target = Blend(false, D3D11_BLEND_ONE, D3D11_BLEND_ZERO);
  const auto blended = [&opaque](D3D11_BLEND source, D3D11_BLEND destination) {
    D3D11_BLEND_DESC desc = opaque;
    for (auto& target : desc.RenderTarget) target = Blend(true, source, destination);
    return desc;
  };
  ID3D11RenderTargetView* const colour = f.colour.target.Get();
  ID3D11RenderTargetView* const srgb = f.colour_srgb.target.Get();
  ID3D11DepthStencilView* const depth = f.depth.depth.Get();
  // 0, 1: a scene mesh into the G-buffer and into the sun map.
  CHECK(Draw(&f, {.vertex_shader = SCENE_VS, .pixel_shader = GBUFFER_PS, .colours = {colour}, .depth = depth, .blend = opaque, .depth_write = true,
                  .mesh = f.mesh_a.Get()}));
  CHECK(Draw(&f, {.vertex_shader = SCENE_VS, .pixel_shader = GBUFFER_PS, .depth = f.atlas.depth.Get(), .blend = opaque, .depth_write = true,
                  .mesh = f.mesh_a.Get()}));
  Request(bridge::TRACE_SCENE);
  if (change != Change::REQUEST_PLACE) {
    Request(bridge::TRACE_REFLECTIONS);
  }
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.traced_frame = 7;
    runtime.occlusion_frame = 7;
  }
  f.context->OMSetRenderTargets(0, nullptr, nullptr);
  f.context->PSSetShaderResources(9, 1, f.atlas.view.GetAddressOf());
  f.context->PSSetConstantBuffers(1, 1, f.shadow_constants.GetAddressOf());
  // 2: that mesh drawn again by a reader, in front, two targets (the second a typeless texture seen as sRGB).
  Planted reader = {.vertex_shader = SCENE_VS, .pixel_shader = READER, .colours = {colour, srgb}, .depth = depth, .blend = opaque,
                    .depth_write = change != Change::DEPTH_WRITE, .z = 0.25f, .mesh = f.mesh_a.Get()};
  if (change == Change::TARGET_SLOT) {
    reader.colours = {colour, nullptr, srgb};
  }
  CHECK(Draw(&f, reader));
  if (change == Change::REQUEST_PLACE) {
    Request(bridge::TRACE_REFLECTIONS);
  }
  if (change == Change::FOG_PLACE) {
    CHECK(Draw(&f, {.pixel_shader = FOG, .colours = {colour}, .blend = blended(D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA), .mesh = f.mesh_b.Get()}));
  }
  // 3: another forward pass, alpha, on the frame's depth.
  CHECK(Draw(&f, {.pixel_shader = OTHER[0], .colours = {colour}, .depth = depth,
                  .blend = blended(D3D11_BLEND_SRC_ALPHA, change == Change::BLEND ? D3D11_BLEND_ONE : D3D11_BLEND_INV_SRC_ALPHA), .mesh = f.mesh_b.Get()}));
  // 4: the reader again, blending (premultiplied, alpha to coverage), other instances, outside the main view.
  D3D11_BLEND_DESC fading = blended(D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_ALPHA);
  fading.AlphaToCoverageEnable = TRUE;
  CHECK(Draw(&f, {.vertex_shader = SCENE_VS, .pixel_shader = READER, .colours = {colour}, .depth = depth, .blend = fading, .depth_write = true, .size = SIZE / 2,
                  .mesh = f.mesh_a.Get(), .instances = 2}));
  // 5: the fog pass.
  if (change != Change::FOG_PLACE) {
    CHECK(Draw(&f, {.pixel_shader = FOG, .colours = {colour}, .blend = blended(D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA), .mesh = f.mesh_b.Get()}));
  }
  // 6: an additive one with a depth bias.
  CHECK(Draw(&f, {.pixel_shader = OTHER[1], .colours = {colour}, .depth = depth, .blend = blended(D3D11_BLEND_ONE, D3D11_BLEND_ONE),
                  .raster = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_BACK, .DepthBias = -4, .DepthBiasClamp = 0.5f, .SlopeScaledDepthBias = -1.5f,
                             .DepthClipEnable = TRUE},
                  .z = 0.75f, .mesh = f.mesh_b.Get()}));
  Request(bridge::EVALUATE);
  shared.value = 16;                  // answered
  shared.value = 17;                  // the kind asked for again in its own tick
  twattila::frame_history::tonemapped.store(true);
  // 7: TDD's twin, each target its own blend.
  D3D11_BLEND_DESC independent = opaque;
  independent.IndependentBlendEnable = TRUE;
  independent.RenderTarget[1] = Blend(true, D3D11_BLEND_DEST_COLOR, D3D11_BLEND_ZERO);
  CHECK(Draw(&f, {.pixel_shader = TDD_TWIN, .colours = {colour, srgb}, .depth = depth, .blend = independent, .depth_write = true, .mesh = f.mesh_b.Get()}));
  // 8: dual-source factors.
  CHECK(Draw(&f, {.pixel_shader = OTHER[2], .colours = {colour}, .depth = depth, .blend = blended(D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC1_ALPHA),
                  .mesh = f.mesh_b.Get()}));
  // 9: an OIT draw, its lists in the first two UAV slots; its batch ends at the next draw (10, a row of the other passes).
  CHECK(Draw(&f, {.pixel_shader = OIT_READER, .depth = depth, .uavs = {f.heads.Get(), f.nodes.Get()}, .blend = opaque, .mesh = f.mesh_b.Get()}));
  CHECK(Draw(&f, {.pixel_shader = OTHER[3], .colours = {colour}, .depth = depth, .blend = blended(D3D11_BLEND_ONE, D3D11_BLEND_ZERO), .mesh = f.mesh_b.Get()}));
  Request(bridge::PRESENT_FRAME, false);

  const uint32_t lines_before = log_lines;
  Present(&f);
  f.context->Flush();
  for (uint32_t wait = 0; census::internal::state.phase != census::internal::Phase::IDLE; ++wait) {
    CHECK(wait <= census::internal::WAIT_PRESENTS);
    Sleep(2);
    Present(&f);
  }
  CHECK(log_lines == lines_before + 1);
  std::wstring exe(32768, L'\0');
  exe.resize(GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size())));
  std::ifstream file(std::filesystem::path(exe).parent_path() / "tw_forward_census.txt", std::ios::binary);
  CHECK(file.good());
  log->assign(std::istreambuf_iterator<char>(file), {});
  return true;
}

// The states' parts the planted draws share.
#define DEPTH_WRITES " | depth true func 4 write true stencil false ref 0 read FF write FF front 8/1/1/1"
#define DEPTH_READS " | depth true func 4 write false stencil false ref 0 read FF write FF front 8/1/1/1"
#define NO_BIAS " | cull 1 ccw false scissor false bias 0 slope 0 clamp 0"
constexpr std::string_view EXPECTED =
    "Forward census (G1 I0): 11 draws this frame; the first after the trace 2, after the tone mapper 7; 8 census draws.\n"
    "Depth: copied at draw 2 (64x64 f39). shadowmap_PS: ps 001EE3E0 b1 atlas t9 1024x1024 f39: fade 300 400, split count 4, distances 10 20 30 40 50, "
    "bounds (0 0.5 1 1.5) (2 2.5 3 3.5) (4 4.5 5 5.5) (6 6.5 7 7.5).\n"
    "Samples (pixels x MSAA): the draw replayed on the main view's depth copy with its own depth test, always, in front (LESS), on (EQUAL); "
    "behind = always - front - on.\n"
    "G-buffer / shadow pass: its mesh and its instance (mesh + placement) among this frame's G-buffer scene draws / the sun map's depth-only draws.\n\n"
    "draw\tps\tvs\tkind\tfamily\tset\tldr\tbuilds\tmain view\tafter trace\tafter occlusion\tafter tone mapper\tcommand\tcount\tinstances\t"
    "own\talways\tfront\ton\tbehind\tG-buffer\tshadow pass\ttargets\tstate\tasked\tafter fog\tblend class\tfree targets\n"
    "2\t001EE3E0\t5CE0E001\treader\trigid\tvanilla\tfalse\tgather_5_0/sm5_0\ttrue\ttrue\ttrue\tfalse\tindexed\t3\t1\t"
    "4096\t4096\t4096\t0\t0\tmesh/instance\tmesh/instance\tvp 64x64 at 0,0 rt0 64x64 f10 v10 rt1 64x64 f27 v29 ds 64x64 f39 v40\t"
    "blend false 2/1/1 a 2/1/1 mask F a2c false factor 0 0 0 0 dual source false" DEPTH_WRITES NO_BIAS "\tscene,reflections\tfalse\topaque\t2,3,4,5,6,7\n"
    "3\t00B0264C\t5CE0E002\tother forward\t-\t-\tfalse\t-\ttrue\ttrue\ttrue\tfalse\tindexed\t3\t1\t"
    "4096\t4096\t0\t4096\t0\t-/-\t-/-\tvp 64x64 at 0,0 rt0 64x64 f10 v10 ds 64x64 f39 v40\t"
    "blend true 5/6/1 a 2/1/1 mask F a2c false factor 0 0 0 0 dual source false" DEPTH_READS NO_BIAS "\tscene,reflections\tfalse\talpha\t1,2,3,4,5,6,7\n"
    "4\t001EE3E0\t5CE0E001\treader\trigid\tvanilla\tfalse\tgather_5_0/sm5_0\tfalse\ttrue\ttrue\tfalse\tindexed\t3\t2\t"
    "2048\t2048\t0\t2048\t0\tmesh/-\tmesh/-\tvp 32x32 at 0,0 rt0 64x64 f10 v10 ds 64x64 f39 v40\t"
    "blend true 2/6/1 a 2/1/1 mask F a2c true factor 0 0 0 0 dual source false" DEPTH_WRITES NO_BIAS "\tscene,reflections\tfalse\tpremultiplied\t1,2,3,4,5,6,7\n"
    "6\t00F6A0A7\t5CE0E002\tother forward\t-\t-\tfalse\t-\ttrue\ttrue\ttrue\tfalse\tindexed\t3\t1\t"
    "0\t4096\t0\t0\t4096\t-/-\t-/-\tvp 64x64 at 0,0 rt0 64x64 f10 v10 ds 64x64 f39 v40\t"
    "blend true 2/2/1 a 2/1/1 mask F a2c false factor 0 0 0 0 dual source false" DEPTH_READS
    " | cull 3 ccw false scissor false bias -4 slope -1.5 clamp 0.5\tscene,reflections\ttrue\tadditive\t1,2,3,4,5,6,7\n"
    "7\t085620ED\t5CE0E002\ttwin\trigid\tTDD\tfalse\tnone/sm4_0\tfalse\ttrue\ttrue\ttrue\tindexed\t3\t1\t"
    "4096\t4096\t0\t4096\t0\t-/-\t-/-\tvp 64x64 at 0,0 rt0 64x64 f10 v10 rt1 64x64 f27 v29 ds 64x64 f39 v40\t"
    "blend false 2/1/1 a 2/1/1 mask F a2c false factor 0 0 0 0 rt1 true 9/1/1 a 2/1/1 mask F dual source false" DEPTH_WRITES NO_BIAS
    "\tevaluate,scene,reflections\ttrue\topaque rt1 multiply\t2,3,4,5,6,7\n"
    "8\t030648D7\t5CE0E002\tother forward\t-\t-\tfalse\t-\tfalse\ttrue\ttrue\ttrue\tindexed\t3\t1\t"
    "4096\t4096\t0\t4096\t0\t-/-\t-/-\tvp 64x64 at 0,0 rt0 64x64 f10 v10 ds 64x64 f39 v40\t"
    "blend true 2/19/1 a 2/1/1 mask F a2c false factor 0 0 0 0 dual source true" DEPTH_READS NO_BIAS
    "\tevaluate,scene,reflections\ttrue\tother\t1,2,3,4,5,6,7\n"
    "9\t0F7F49E2\t5CE0E002\treader\toit foliage\tvanilla\tfalse\tpcf/sm5_0\tfalse\ttrue\ttrue\ttrue\tindexed\t3\t1\t"
    "4096\t4096\t0\t4096\t0\t-/-\t-/-\tvp 64x64 at 0,0 ds 64x64 f39 v40 u0 buffer flags 1 u1 buffer flags 4\t"
    "blend false 2/1/1 a 2/1/1 mask F a2c false factor 0 0 0 0 dual source false" DEPTH_READS NO_BIAS
    "\tevaluate,scene,reflections\ttrue\tno target\t2,3,4,5,6,7\n"
    "10\t03616B82\t5CE0E002\tother forward\t-\t-\tfalse\t-\tfalse\ttrue\ttrue\ttrue\tindexed\t3\t1\t"
    "4096\t4096\t0\t4096\t0\t-/-\t-/-\tvp 64x64 at 0,0 rt0 64x64 f10 v10 ds 64x64 f39 v40\t"
    "blend true 2/1/1 a 2/1/1 mask F a2c false factor 0 0 0 0 dual source false" DEPTH_READS NO_BIAS
    "\tevaluate,scene,reflections\ttrue\treplace\t1,2,3,4,5,6,7\n"
    "\nBy pixel shader: ps, draws, pixels own / always / front / on, draws blending / writing depth\n"
    "001EE3E0\t2\t6144\t6144\t4096\t2048\t1\t2\n"
    "00B0264C\t1\t4096\t4096\t0\t4096\t1\t0\n"
    "00F6A0A7\t1\t0\t4096\t0\t0\t1\t0\n"
    "030648D7\t1\t4096\t4096\t0\t4096\t1\t0\n"
    "03616B82\t1\t4096\t4096\t0\t4096\t1\t0\n"
    "085620ED\t1\t4096\t4096\t0\t4096\t1\t1\n"
    "0F7F49E2\t1\t4096\t4096\t0\t4096\t0\t0\n"
    "\nDrawn both blending and not (blending of all draws): 001EE3E0 (1 of 2).\n"
    "Device: feature level B100, RGBA32F targets blend true.\n"
    "Fog pass: draw 5 (ps A6A0F887)\n"
    "Helper requests this frame:\n"
    "  before draw 2: scene reflections\n"
    "  before draw 7: evaluate + 1 not named\n"
    "  before draw 11: present\n"
    "HDR-off (gamma_correct_ldr) row draws: 0.\n"
    "G-buffer scene draws before the trace: 1 (1 meshes, 1 instances); foliage 0, grass 0.\n"
    "Scene shaders' depth-only draws by depth target (the sun map's is the shadow pass):\n"
    "  1024x1024 f39 (the readers' atlas): 1 draws, 1 meshes, 1 instances\n"
    "Other pixel shaders reading a sun atlas (no census row, no sun draw): A6A0F887 x1 \n"
    "OIT lists by batch (1 batches, every one read):\n"
    "  before draw 10: 4 heads (1 empty, 1 dropped past the budget, 0 other values, 0 lists with a cycle, 0 sharing another's tail), "
    "3 of 8 nodes allocated, 3 fragments in lists; pixels by fragments: 1:1 2:1; share past K: 1:0.3333 2:0.0000 3:0.0000 4:0.0000 5:0.0000 6:0.0000 "
    "7:0.0000 8:0.0000 9:0.0000 10:0.0000 11:0.0000 12:0.0000 13:0.0000 14:0.0000 15:0.0000 16:0.0000; smallest K at 1 % or less: 2\n";

std::vector<std::string> Lines(std::string_view text) {
  std::vector<std::string> lines;
  for (size_t at = 0; at < text.size();) {
    const size_t end = std::min(text.find('\n', at), text.size());
    lines.emplace_back(text.substr(at, end - at));
    at = end + 1;
  }
  return lines;
}

bool Run() {
  // 3. Idle: the events look at nothing (null here).
  CHECK(!census::internal::OnDraw(nullptr, 3, 1, 0, 0) && !census::internal::OnDrawIndexed(nullptr, 3, 1, 0, 0, 0)
        && !census::internal::OnIndirect(nullptr, reshade::api::indirect_command::draw_indexed, {0}, 0, 1, 20));
  census::internal::OnPresent(nullptr, nullptr, nullptr, nullptr, 0, nullptr);
  CHECK(log_lines == 0);

  Fixture fixture;
  CHECK(Setup(&fixture));
  const std::array<core::SceneShader, 1> scene = {{{.hash = SCENE_VS}}};
  core::internal::scene_shaders = scene;
  twattila::frame_history::render_width.store(SIZE);
  twattila::frame_history::render_height.store(SIZE);

  std::string log;
  CHECK(Census(&fixture, Change::NONE, &log));
  const auto expected = Lines(EXPECTED);
  if (log != EXPECTED) {
    const auto got = Lines(log);
    for (size_t line = 0; line < std::max(got.size(), expected.size()); ++line) {
      if (line < got.size() && line < expected.size() && got[line] == expected[line]) continue;
      std::printf("line %zu\n  got      %s\n  expected %s\n", line, line < got.size() ? got[line].c_str() : "(none)",
                  line < expected.size() ? expected[line].c_str() : "(none)");
    }
    std::printf("FAIL: the log is not the expected one\n");
    return false;
  }
  std::printf("1. the planted frame's log: %zu lines, byte for byte\n", expected.size());

  // 2. Each change: the lines it may change (by their first words), every other line as it was.
  constexpr std::array<std::string_view, 5> NAMES = {"blend state", "depth write", "a target slot", "a request's place", "the fog pass's place"};
  const std::array<std::vector<std::string>, 5> touched = {{{"3\t"}, {"2\t", "001EE3E0\t"}, {"2\t"}, {"2\t", "  before draw 2", "  before draw 3"}, {}}};
  for (size_t index = 0; index < NAMES.size(); ++index) {
    std::string changed;
    CHECK(Census(&fixture, static_cast<Change>(index + 1), &changed));
    CHECK(changed != EXPECTED);
    const auto got = Lines(changed);
    size_t differ = 0;
    for (const auto& line : got) {
      if (std::ranges::find(expected, line) != expected.end()) continue;
      ++differ;
      // The fog pass earlier moves every later draw's number: its own line and the after-fog column are looked at.
      if (touched[index].empty()) continue;
      CHECK(std::ranges::any_of(touched[index], [&line](const std::string& start) { return line.starts_with(start); }));
    }
    CHECK(differ != 0);
    if (static_cast<Change>(index + 1) == Change::FOG_PLACE) {
      CHECK(changed.find("Fog pass: draw 3 (ps A6A0F887)\n") != std::string::npos && changed.find("\tscene,reflections\ttrue\talpha\t") != std::string::npos);
    }
    std::printf("2. must fail: %s: %zu lines differ, all its own\n", NAMES[index].data(), differ);
  }
  std::printf("3. idle events touch nothing; the game's states kept at %u census frames' draws\n", 6u);
  // The same frame again: nothing of the last census left.
  CHECK(Census(&fixture, Change::NONE, &log) && log == EXPECTED);
  census::internal::OnDestroyDevice(nullptr);
  core::internal::scene_shaders = {};
  return true;
}

}  // namespace

int main() {
  const bool passed = Run();
  std::printf(passed ? "PASS\n" : "FAIL\n");
  return passed ? 0 : 1;
}
