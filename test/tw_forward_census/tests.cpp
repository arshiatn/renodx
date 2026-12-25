// The Forward Census's log (forward_census.hpp, I0a: d_gall_forward_rt_1218.md section 8): the header's own code on the card,
// ReShade's command list and queue mocked, the shaders planted by hash.
// 0. The hash list: sorted, no hash twice, none of FORWARD_ROWS, 563; must fail: a swap, a double, a FORWARD_ROWS hash.
// 1. A planted draw list (a G-buffer and a sun map draw, readers, a twin, the other forward passes, both fog passes, an OIT
//    batch, helper requests and the add-on's steps between them, all in one tick of the clock, Frame Generation's request
//    after the present event), after a frame of shadow casters alone, gives the expected log, byte for byte.
// 2. Must fail: one planted state changed (CHANGES: the draws' states and targets, every step's place) changes the log, and
//    only in the lines that name it.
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
namespace anti_aliasing = twattila::anti_aliasing::internal;
namespace motion = twattila::object_motion::internal;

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
constexpr std::array<uint32_t, 5> OTHER = {0x00B0264C, 0x00F6A0A7, 0x030648D7, 0x03616B82, 0x041974F5};
constexpr uint32_t FOG = 0xA6A0F887;
constexpr uint32_t FOG_MSAA = 0xA538288B;
constexpr uint32_t NO_ROW = 0x5CE0E004;

// One planted state changed (2.).
enum class Change : uint8_t { NONE, BLEND, DEPTH_WRITE, TARGET_SLOT, TARGET_FORMAT, DUAL_SOURCE, ALPHA_TO_COVERAGE, DEPTH_BIAS, MOTION_IN_DRAW, MOTION_TARGET, CASTER, CASTER_BEFORE,
                              SECOND_FOG, REQUEST_PLACE, TRACE_MOTION_PLACE, GUIDES_PLACE, UPSCALER_PLACE, TONE_MAPPER_PLACE, GENERATED_PRESENT, FOG_PLACE, CHANGES };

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
  Target motion;
  Target motion_depth;
  Target face;
  std::unique_ptr<bridge::Shared> shared = std::make_unique<bridge::Shared>();
  ComPtr<ID3D11Buffer> mesh_a;
  ComPtr<ID3D11Buffer> mesh_b;
  ComPtr<ID3D11Buffer> mesh_c;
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
  // The card: the test reads a log of bindings and counted samples of flat triangles back.
  CHECK(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &f.device, nullptr,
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
           {OTHER[4], reshade::api::pipeline_stage::pixel_shader},
           {FOG, reshade::api::pipeline_stage::pixel_shader},
           {FOG_MSAA, reshade::api::pipeline_stage::pixel_shader},
           {NO_ROW, reshade::api::pipeline_stage::pixel_shader}}) {
    auto info = std::make_unique<renodx::utils::pipeline::PipelineInfo>();
    info->shader_details.push_back({.shader_hash = hash, .stage = stage});
    f.shaders[hash] = std::move(info);
  }
  CHECK(MakeTarget(f.device.Get(), SIZE, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_UNKNOWN, &f.colour));
  CHECK(MakeTarget(f.device.Get(), SIZE, DXGI_FORMAT_R8G8B8A8_TYPELESS, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_UNKNOWN,
                   &f.colour_srgb));
  CHECK(MakeTarget(f.device.Get(), SIZE, DXGI_FORMAT_R32_TYPELESS, DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_D32_FLOAT, DXGI_FORMAT_UNKNOWN, &f.depth));
  CHECK(MakeTarget(f.device.Get(), ATLAS, DXGI_FORMAT_R32_TYPELESS, DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_D32_FLOAT, DXGI_FORMAT_R32_FLOAT, &f.atlas));
  CHECK(MakeTarget(f.device.Get(), SIZE, DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_UNKNOWN, &f.motion));
  CHECK(MakeTarget(f.device.Get(), SIZE, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_UNKNOWN, &f.motion_depth));
  CHECK(MakeTarget(f.device.Get(), SIZE, DXGI_FORMAT_R32_UINT, DXGI_FORMAT_R32_UINT, DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_UNKNOWN, &f.face));
  f.context->ClearDepthStencilView(f.depth.depth.Get(), D3D11_CLEAR_DEPTH, 0.5f, 0);
  const D3D11_BUFFER_DESC mesh_desc = {.ByteWidth = 64, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_VERTEX_BUFFER};
  CHECK(SUCCEEDED(f.device->CreateBuffer(&mesh_desc, nullptr, &f.mesh_a)) && SUCCEEDED(f.device->CreateBuffer(&mesh_desc, nullptr, &f.mesh_b))
        && SUCCEEDED(f.device->CreateBuffer(&mesh_desc, nullptr, &f.mesh_c)));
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

// What dlaa_bridge's Request leaves on the bridge: its value and the fields that name it for the helper. No kind's time:
// every request here falls in one tick of its clock.
void Request(bridge::RequestKind kind) {
  auto& shared = *bridge::bridge.shared;
  bridge::bridge.value = (bridge::bridge.value + 1) | 1u;
  shared.fg_request = (kind == bridge::PRESENT_FRAME) ? 1u : 0u;
  shared.rt_request = (kind >= bridge::TRACE_SCENE && kind <= bridge::TRACE_DI) ? static_cast<uint32_t>(kind) : 0u;
  shared.render_sizes_request = (kind == bridge::ASK_RENDER_SIZES) ? 1u : 0u;
}

// A Present: its event (the modules' frame numbers go on in theirs), Frame Generation's request in reshade_present, its end.
void Present(Fixture* fixture, bool generated = true) {
  census::internal::OnPresent(&fixture->queue, nullptr, nullptr, nullptr, 0, nullptr);
  {
    const std::unique_lock lock(core::internal::runtime.mutex);
    ++core::internal::runtime.frame;
  }
  {
    const std::unique_lock lock(anti_aliasing::runtime.mutex);
    ++anti_aliasing::runtime.frame;
  }
  if (generated) {
    Request(bridge::PRESENT_FRAME);
  }
  census::internal::OnFinishPresent(&fixture->queue, nullptr);
}

// The planted frame, `change` made to it: its log.
bool Census(Fixture* fixture, Change change, std::string* log) {
  auto& f = *fixture;
  auto& runtime = core::internal::runtime;
  auto& shared = bridge::bridge;
  twattila::frame_history::tonemapped.store(false);
  shared.value = 10;  // the last frame's requests answered
  ID3D11ShaderResourceView* const no_view = nullptr;
  f.context->PSSetShaderResources(9, 1, &no_view);
  std::unique_ptr<renodx::utils::settings::Setting>(census::Button("Test"))->on_change();
  // The frame before: a caster in the sun map, by a vertex shader the scene does not list, and a mesh in another depth target.
  Present(&f);
  CHECK(Draw(&f, {.pixel_shader = GBUFFER_PS, .depth = f.atlas.depth.Get(), .depth_write = true,
                  .mesh = change == Change::CASTER_BEFORE ? f.mesh_c.Get() : f.mesh_b.Get()}));
  CHECK(Draw(&f, {.pixel_shader = GBUFFER_PS, .depth = f.depth.depth.Get(), .mesh = f.mesh_c.Get()}));
  Present(&f);  // the census frame starts, after the last one's generated present
  // This frame's numbers, as the add-on's modules leave them when a step is done.
  const auto traced = [&runtime](uint64_t* step) {
    const std::unique_lock lock(runtime.mutex);
    *step = runtime.frame;
  };
  const auto written = [](uint64_t* step) {
    const std::unique_lock lock(anti_aliasing::runtime.mutex);
    *step = anti_aliasing::runtime.frame;
  };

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
                  .mesh = change == Change::CASTER ? f.mesh_b.Get() : f.mesh_a.Get()}));
  if (change != Change::TRACE_MOTION_PLACE) {
    written(&anti_aliasing::runtime.objects.trace_motion_frame);
  }
  const auto reflect = [&] {
    Request(bridge::TRACE_REFLECTIONS);
    traced(&runtime.reflected_frame);
  };
  Request(bridge::TRACE_SCENE);
  traced(&runtime.traced_frame);
  traced(&runtime.occlusion_frame);
  Request(bridge::TRACE_BOUNCE);
  traced(&runtime.bounced_frame);
  if (change != Change::REQUEST_PLACE) {
    reflect();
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
  if (change == Change::TARGET_FORMAT) {
    reader.colours = {colour, f.motion_depth.target.Get()};
  }
  CHECK(Draw(&f, reader));
  if (change == Change::REQUEST_PLACE) {
    reflect();
  }
  if (change == Change::TRACE_MOTION_PLACE) {
    written(&anti_aliasing::runtime.objects.trace_motion_frame);
  }
  if (change == Change::FOG_PLACE) {
    CHECK(Draw(&f, {.pixel_shader = FOG, .colours = {colour}, .blend = blended(D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA), .mesh = f.mesh_b.Get()}));
  }
  // 3: another forward pass, alpha, on the frame's depth. The reader wrote its normal and motion in its draw: its three targets, not
  // blending, are still bound (the add-on puts the game's back after the census's look).
  D3D11_BLEND_DESC kept_blend = blended(D3D11_BLEND_SRC_ALPHA, change == Change::BLEND ? D3D11_BLEND_ONE : D3D11_BLEND_INV_SRC_ALPHA);
  kept_blend.IndependentBlendEnable = TRUE;
  kept_blend.RenderTarget[5] = kept_blend.RenderTarget[6] = kept_blend.RenderTarget[7] = Blend(false, D3D11_BLEND_ONE, D3D11_BLEND_ZERO);
  // In DRAWN_SLOTS' order.
  motion::drawn_target_views[0].store(reinterpret_cast<uint64_t>(f.face.target.Get()));
  motion::drawn_target_views[1].store(reinterpret_cast<uint64_t>(change == Change::MOTION_TARGET ? nullptr : f.motion.target.Get()));
  motion::drawn_target_views[2].store(reinterpret_cast<uint64_t>(f.motion_depth.target.Get()));
  motion::targets_kept.store(change != Change::MOTION_IN_DRAW && change != Change::FOG_PLACE);
  CHECK(Draw(&f, {.pixel_shader = OTHER[0],
                  .colours = {colour, nullptr, nullptr, nullptr, nullptr, f.face.target.Get(), f.motion.target.Get(), f.motion_depth.target.Get()}, .depth = depth,
                  .blend = kept_blend, .mesh = f.mesh_b.Get()}));
  motion::targets_kept.store(false);
  // 4: the reader again, blending (premultiplied, alpha to coverage), other instances, outside the main view.
  D3D11_BLEND_DESC fading = blended(D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC_ALPHA);
  fading.AlphaToCoverageEnable = (change != Change::ALPHA_TO_COVERAGE) ? TRUE : FALSE;
  CHECK(Draw(&f, {.vertex_shader = SCENE_VS, .pixel_shader = READER, .colours = {colour}, .depth = depth, .blend = fading, .depth_write = true, .size = SIZE / 2,
                  .mesh = f.mesh_a.Get(), .instances = 2}));
  // 5: the fog pass.
  if (change != Change::FOG_PLACE) {
    CHECK(Draw(&f, {.pixel_shader = FOG, .colours = {colour}, .blend = blended(D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA), .mesh = f.mesh_b.Get()}));
  }
  // 6: an additive one with a depth bias.
  if (change != Change::GUIDES_PLACE) {
    written(&anti_aliasing::runtime.objects.guides_frame);
  }
  CHECK(Draw(&f, {.pixel_shader = OTHER[1], .colours = {colour}, .depth = depth, .blend = blended(D3D11_BLEND_ONE, D3D11_BLEND_ONE),
                  .raster = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_BACK, .DepthBias = (change == Change::DEPTH_BIAS) ? -5 : -4, .DepthBiasClamp = 0.5f, .SlopeScaledDepthBias = -1.5f,
                             .DepthClipEnable = TRUE},
                  .z = 0.75f, .mesh = f.mesh_b.Get()}));
  if (change == Change::GUIDES_PLACE) {
    written(&anti_aliasing::runtime.objects.guides_frame);
  }
  const auto upscale = [&] {
    Request(bridge::EVALUATE);
    written(&anti_aliasing::runtime.upscaled_frame);
    Request(bridge::ASK_RENDER_SIZES);
  };
  if (change != Change::UPSCALER_PLACE) {
    upscale();
  }
  twattila::frame_history::tonemapped.store(change != Change::TONE_MAPPER_PLACE);
  // 7: TDD's twin, each target its own blend.
  D3D11_BLEND_DESC independent = opaque;
  independent.IndependentBlendEnable = TRUE;
  independent.RenderTarget[1] = Blend(true, D3D11_BLEND_DEST_COLOR, D3D11_BLEND_ZERO);
  CHECK(Draw(&f, {.pixel_shader = TDD_TWIN, .colours = {colour, srgb}, .depth = depth, .blend = independent, .depth_write = true, .mesh = f.mesh_b.Get()}));
  if (change == Change::UPSCALER_PLACE) {
    upscale();
  }
  twattila::frame_history::tonemapped.store(true);
  // 8: dual-source factors, after the DI's request came twice (one name, two requests).
  Request(bridge::TRACE_DI);
  Request(bridge::TRACE_DI);
  CHECK(Draw(&f, {.pixel_shader = OTHER[2], .colours = {colour}, .depth = depth, .blend = blended(D3D11_BLEND_ONE, D3D11_BLEND_INV_SRC1_ALPHA),
                  .mesh = f.mesh_b.Get()}));
  // 9: an OIT draw, its lists in the first two UAV slots; its batch ends at the next draw (10, a row of the other passes).
  CHECK(Draw(&f, {.pixel_shader = OIT_READER, .depth = depth, .uavs = {f.heads.Get(), f.nodes.Get()}, .blend = opaque, .mesh = f.mesh_b.Get()}));
  CHECK(Draw(&f, {.pixel_shader = OTHER[3], .colours = {colour}, .depth = depth, .blend = blended(D3D11_BLEND_ONE, D3D11_BLEND_ZERO), .mesh = f.mesh_c.Get()}));
  // 11: a dual-source factor in the alpha's alone. 12: the other fog pass.
  D3D11_BLEND_DESC dual_alpha = blended(D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA);
  dual_alpha.RenderTarget[0].DestBlendAlpha = (change == Change::DUAL_SOURCE) ? D3D11_BLEND_INV_SRC_ALPHA : D3D11_BLEND_INV_SRC1_ALPHA;
  CHECK(Draw(&f, {.pixel_shader = OTHER[4], .colours = {colour}, .depth = depth, .blend = dual_alpha, .mesh = f.mesh_b.Get()}));
  CHECK(Draw(&f, {.pixel_shader = change == Change::SECOND_FOG ? NO_ROW : FOG_MSAA, .colours = {colour},
                  .blend = blended(D3D11_BLEND_SRC_ALPHA, D3D11_BLEND_INV_SRC_ALPHA), .mesh = f.mesh_b.Get()}));
  Request(bridge::TRACE_DI);

  const uint32_t lines_before = log_lines;
  Present(&f, change != Change::GENERATED_PRESENT);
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
#define STEPS_2 "scene, bounce, reflections, sun occlusion, trace motion"
#define STEPS_6 "scene, bounce, reflections, sun occlusion, guides, trace motion"
#define STEPS_7 "evaluate, scene, bounce, reflections, sizes, sun occlusion, guides, trace motion, upscaled"
#define STEPS_8 "evaluate, scene, bounce, reflections, di, sizes, sun occlusion, guides, trace motion, upscaled"
constexpr std::string_view EXPECTED =
    "Forward census (G1 I0): 13 draws this frame; the first after the trace 2, after the tone mapper 7; 9 census draws.\n"
    "Depth: copied at draw 2 (64x64 f39). shadowmap_PS: ps 001EE3E0 b1 atlas t9 1024x1024 f39: fade 300 400, split count 4, distances 10 20 30 40 50, "
    "bounds (0 0.5 1 1.5) (2 2.5 3 3.5) (4 4.5 5 5.5) (6 6.5 7 7.5).\n"
    "Samples (pixels x MSAA): the draw replayed on the main view's depth copy with its own depth test, always, in front (LESS), on (EQUAL); "
    "behind = always - front - on.\n"
    "G-buffer / shadow pass: its mesh and its instance (mesh + placement) among this frame's G-buffer scene draws / the sun map's depth-only draws.\n\n"
    "draw\tps\tvs\tkind\tfamily\tset\tldr\tbuilds\tmain view\tafter trace\tafter occlusion\tafter tone mapper\tcommand\tcount\tinstances\t"
    "own\talways\tfront\ton\tbehind\tG-buffer\tshadow pass\ttargets\tstate\tsteps before\tafter fog\tblend class\tfree targets\tmotion in draw\tmesh in a shadow map\n"
    "2\t001EE3E0\t5CE0E001\treader\trigid\tvanilla\tfalse\tgather_5_0/sm5_0\ttrue\ttrue\ttrue\tfalse\tindexed\t3\t1\t"
    "4096\t4096\t4096\t0\t0\tmesh/instance\tmesh/instance\tvp 64x64 at 0,0 rt0 64x64 f10 v10 rt1 64x64 f27 v29 ds 64x64 f39 v40\t"
    "blend false 2/1/1 a 2/1/1 mask F a2c false factor 0 0 0 0 dual source false" DEPTH_WRITES NO_BIAS "\t" STEPS_2 "\tfalse\topaque\t2,3,4,5,6,7\ttrue\t-\n"
    "3\t00B0264C\t5CE0E002\tother forward\t-\t-\tfalse\t-\ttrue\ttrue\ttrue\tfalse\tindexed\t3\t1\t"
    "4096\t4096\t0\t4096\t0\t-/-\t-/-\tvp 64x64 at 0,0 rt0 64x64 f10 v10 rt5 64x64 f42 v42 (normal) rt6 64x64 f16 v16 (motion) rt7 64x64 f41 v41 (motion) ds 64x64 f39 v40\t"
    "blend true 5/6/1 a 2/1/1 mask F a2c false factor 0 0 0 0 dual source false" DEPTH_READS NO_BIAS "\t" STEPS_2 "\tfalse\talpha\t1,2,3,4,5 (normal),6 (motion),7 (motion)\tfalse\tthe last frame\n"
    "4\t001EE3E0\t5CE0E001\treader\trigid\tvanilla\tfalse\tgather_5_0/sm5_0\tfalse\ttrue\ttrue\tfalse\tindexed\t3\t2\t"
    "2048\t2048\t0\t2048\t0\tmesh/-\tmesh/-\tvp 32x32 at 0,0 rt0 64x64 f10 v10 ds 64x64 f39 v40\t"
    "blend true 2/6/1 a 2/1/1 mask F a2c true factor 0 0 0 0 dual source false" DEPTH_WRITES NO_BIAS "\t" STEPS_2 "\tfalse\tpremultiplied\t1,2,3,4,5,6,7\tfalse\tthis frame\n"
    "6\t00F6A0A7\t5CE0E002\tother forward\t-\t-\tfalse\t-\ttrue\ttrue\ttrue\tfalse\tindexed\t3\t1\t"
    "0\t4096\t0\t0\t4096\t-/-\t-/-\tvp 64x64 at 0,0 rt0 64x64 f10 v10 ds 64x64 f39 v40\t"
    "blend true 2/2/1 a 2/1/1 mask F a2c false factor 0 0 0 0 dual source false" DEPTH_READS
    " | cull 3 ccw false scissor false bias -4 slope -1.5 clamp 0.5\t" STEPS_6 "\ttrue\tadditive\t1,2,3,4,5,6,7\tfalse\tthe last frame\n"
    "7\t085620ED\t5CE0E002\ttwin\trigid\tTDD\tfalse\tnone/sm4_0\tfalse\ttrue\ttrue\ttrue\tindexed\t3\t1\t"
    "4096\t4096\t0\t4096\t0\t-/-\t-/-\tvp 64x64 at 0,0 rt0 64x64 f10 v10 rt1 64x64 f27 v29 ds 64x64 f39 v40\t"
    "blend false 2/1/1 a 2/1/1 mask F a2c false factor 0 0 0 0 rt1 true 9/1/1 a 2/1/1 mask F dual source false" DEPTH_WRITES NO_BIAS
    "\t" STEPS_7 "\ttrue\topaque rt1 multiply\t2,3,4,5,6,7\tfalse\tthe last frame\n"
    "8\t030648D7\t5CE0E002\tother forward\t-\t-\tfalse\t-\tfalse\ttrue\ttrue\ttrue\tindexed\t3\t1\t"
    "4096\t4096\t0\t4096\t0\t-/-\t-/-\tvp 64x64 at 0,0 rt0 64x64 f10 v10 ds 64x64 f39 v40\t"
    "blend true 2/19/1 a 2/1/1 mask F a2c false factor 0 0 0 0 dual source true" DEPTH_READS NO_BIAS
    "\t" STEPS_8 "\ttrue\tother\t1,2,3,4,5,6,7\tfalse\tthe last frame\n"
    "9\t0F7F49E2\t5CE0E002\treader\toit foliage\tvanilla\tfalse\tpcf/sm5_0\tfalse\ttrue\ttrue\ttrue\tindexed\t3\t1\t"
    "4096\t4096\t0\t4096\t0\t-/-\t-/-\tvp 64x64 at 0,0 ds 64x64 f39 v40 u0 buffer flags 1 u1 buffer flags 4\t"
    "blend false 2/1/1 a 2/1/1 mask F a2c false factor 0 0 0 0 dual source false" DEPTH_READS NO_BIAS
    "\t" STEPS_8 "\ttrue\tno target\t2,3,4,5,6,7\tfalse\t-\n"
    "10\t03616B82\t5CE0E002\tother forward\t-\t-\tfalse\t-\tfalse\ttrue\ttrue\ttrue\tindexed\t3\t1\t"
    "4096\t4096\t0\t4096\t0\t-/-\t-/-\tvp 64x64 at 0,0 rt0 64x64 f10 v10 ds 64x64 f39 v40\t"
    "blend true 2/1/1 a 2/1/1 mask F a2c false factor 0 0 0 0 dual source false" DEPTH_READS NO_BIAS
    "\t" STEPS_8 "\ttrue\treplace\t1,2,3,4,5,6,7\tfalse\tno\n"
    "11\t041974F5\t5CE0E002\tother forward\t-\t-\tfalse\t-\tfalse\ttrue\ttrue\ttrue\tindexed\t3\t1\t"
    "4096\t4096\t0\t4096\t0\t-/-\t-/-\tvp 64x64 at 0,0 rt0 64x64 f10 v10 ds 64x64 f39 v40\t"
    "blend true 5/6/1 a 2/19/1 mask F a2c false factor 0 0 0 0 dual source true" DEPTH_READS NO_BIAS
    "\t" STEPS_8 "\ttrue\talpha\t1,2,3,4,5,6,7\tfalse\tthe last frame\n"
    "\nBy pixel shader: ps, draws, pixels own / always / front / on, draws blending / writing depth\n"
    "001EE3E0\t2\t6144\t6144\t4096\t2048\t1\t2\n"
    "00B0264C\t1\t4096\t4096\t0\t4096\t1\t0\n"
    "00F6A0A7\t1\t0\t4096\t0\t0\t1\t0\n"
    "030648D7\t1\t4096\t4096\t0\t4096\t1\t0\n"
    "03616B82\t1\t4096\t4096\t0\t4096\t1\t0\n"
    "041974F5\t1\t4096\t4096\t0\t4096\t1\t0\n"
    "085620ED\t1\t4096\t4096\t0\t4096\t1\t1\n"
    "0F7F49E2\t1\t4096\t4096\t0\t4096\t0\t0\n"
    "\nDrawn both blending and not (blending of all draws): 001EE3E0 (1 of 2).\n"
    "Device: feature level B100, RGBA32F targets blend true.\n"
    "Fog pass: draw 5 (ps A6A0F887) draw 12 (ps A538288B)\n"
    "The helper's requests and the add-on's steps this frame:\n"
    "  before draw 2: " STEPS_2 "\n"
    "  before draw 6: guides\n"
    "  before draw 7: evaluate, sizes, upscaled\n"
    "  before draw 8: di + 1 not named\n"
    "  after the last draw: di\n"
    "  after the present event: present\n"
    "HDR-off (gamma_correct_ldr) row draws: 0.\n"
    "G-buffer scene draws before the trace: 1 (1 meshes, 1 instances); foliage 0, grass 0.\n"
    "Draws into shadow maps: 1 this frame (1 meshes), 1 the last one (1 meshes).\n"
    "Scene shaders' depth-only draws by depth target (the sun map's is the shadow pass):\n"
    "  1024x1024 f39 (the readers' atlas): 1 draws, 1 meshes, 1 instances\n"
    "Other pixel shaders reading a sun atlas (no census row, no sun draw): A538288B x1 A6A0F887 x1 \n"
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

// The hash list as the census searches it (std::ranges::binary_search): a row out of order would be missed without a word.
bool Listed(std::span<const uint32_t> rows) {
  return rows.size() == 563 && std::ranges::adjacent_find(rows, std::ranges::greater_equal()) == rows.end()
         && std::ranges::none_of(rows, [](uint32_t hash) { return std::ranges::binary_search(census::FORWARD_ROWS, hash, {}, &census::ForwardRow::hash); });
}

bool Run() {
  // 0.
  CHECK(Listed(census::internal::OTHER_FORWARD_ROWS));
  auto swapped = census::internal::OTHER_FORWARD_ROWS;
  std::swap(swapped[100], swapped[101]);
  auto doubled = census::internal::OTHER_FORWARD_ROWS;
  doubled[100] = doubled[101];
  auto shared_row = census::internal::OTHER_FORWARD_ROWS;
  shared_row[0] = READER;
  std::ranges::sort(shared_row);
  CHECK(!Listed(swapped) && !Listed(doubled) && !Listed(shared_row));
  std::printf("0. the hash list: 563 rows in order, none twice, none of FORWARD_ROWS; must fail: a swap, a double, a FORWARD_ROWS hash\n");

  // 3. Idle: the events look at nothing (null here).
  CHECK(!census::internal::OnDraw(nullptr, 3, 1, 0, 0) && !census::internal::OnDrawIndexed(nullptr, 3, 1, 0, 0, 0)
        && !census::internal::OnIndirect(nullptr, reshade::api::indirect_command::draw_indexed, {0}, 0, 1, 20));
  census::internal::OnPresent(nullptr, nullptr, nullptr, nullptr, 0, nullptr);
  CHECK(log_lines == 0);

  Fixture fixture;
  CHECK(Setup(&fixture));
  bridge::bridge.shared = fixture.shared.get();
  const std::array<core::SceneShader, 1> scene = {{{.hash = SCENE_VS}}};
  core::internal::scene_shaders = scene;
  twattila::frame_history::render_width.store(SIZE);
  twattila::frame_history::render_height.store(SIZE);

  std::printf("1. the planted frame\n");  // run.ps1 knows by it where the planted fault ended the program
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
  struct Planned {
    std::string_view name;
    std::vector<std::string> touched;
  };
  const std::array<Planned, static_cast<size_t>(Change::CHANGES) - 1> planned = {{
      {.name = "blend state", .touched = {"3\t"}},
      {.name = "depth write", .touched = {"2\t", "001EE3E0\t"}},
      {.name = "a target slot", .touched = {"2\t"}},
      {.name = "a target format", .touched = {"2\t"}},
      {.name = "dual source in the alpha factor", .touched = {"11\t"}},
      {.name = "alpha to coverage", .touched = {"4\t"}},
      {.name = "depth bias", .touched = {"6\t"}},
      {.name = "motion in the draw", .touched = {"2\t"}},
      {.name = "the motion's target", .touched = {"3\t"}},
      // Its mesh is the scene's shadow pass as well: the drawn-before columns of every row of either mesh change.
      {.name = "the caster this frame", .touched = {"2\t", "3\t", "4\t", "6\t", "7\t", "8\t", "9\t", "11\t"}},
      {.name = "the caster in the last frame", .touched = {"3\t", "6\t", "7\t", "8\t", "10\t", "11\t"}},
      {.name = "the second fog pass", .touched = {"Fog pass:", "Other pixel shaders"}},
      {.name = "a request's place", .touched = {"2\t", "  before draw 2", "  before draw 3"}},
      {.name = "the trace motion's place", .touched = {"2\t", "  before draw 2", "  before draw 3"}},
      {.name = "the guides' place", .touched = {"6\t", "  before draw 7"}},
      // The size request is then followed by the DI's before the next draw, so no line names it any more.
      {.name = "the upscaler's place", .touched = {"7\t", "8\t", "9\t", "10\t", "11\t", "  before draw 8"}},
      {.name = "the tone mapper's place", .touched = {"7\t", "Forward census"}},
      {.name = "Frame Generation's present", .touched = {}},
      {.name = "the fog pass's place", .touched = {}},
  }};
  for (size_t index = 0; index < planned.size(); ++index) {
    std::string changed;
    CHECK(Census(&fixture, static_cast<Change>(index + 1), &changed));
    CHECK(changed != EXPECTED);
    const auto got = Lines(changed);
    size_t differ = 0;
    for (const auto& line : got) {
      if (std::ranges::find(expected, line) != expected.end()) continue;
      ++differ;
      // The fog pass earlier moves every later draw's number: its own line and the after-fog column are looked at.
      if (static_cast<Change>(index + 1) == Change::FOG_PLACE) continue;
      if (std::ranges::none_of(planned[index].touched, [&line](const std::string& start) { return line.starts_with(start); })) {
        std::printf("FAIL: %s changed a line it does not plan: %s\n", planned[index].name.data(), line.c_str());
        return false;
      }
    }
    if (static_cast<Change>(index + 1) == Change::GENERATED_PRESENT) {  // its line alone gone
      CHECK(differ == 0 && got.size() + 1 == expected.size() && changed.find("after the present event") == std::string::npos);
    } else {
      CHECK(differ != 0);
    }
    if (static_cast<Change>(index + 1) == Change::FOG_PLACE) {
      CHECK(changed.find("Fog pass: draw 3 (ps A6A0F887) draw 12") != std::string::npos && changed.find("\t" STEPS_2 "\ttrue\talpha\t") != std::string::npos);
    }
    std::printf("2. must fail: %s: %zu lines differ, %zu gone, all its own\n", planned[index].name.data(), differ,
                expected.size() - std::min(expected.size(), got.size()));
  }
  std::printf("3. idle events touch nothing; the game's states kept at %zu census frames' draws\n", planned.size() + 1);
  // The same frame again: nothing of the last census left.
  CHECK(Census(&fixture, Change::NONE, &log) && log == EXPECTED);
  census::internal::OnDestroyDevice(nullptr);
  core::internal::scene_shaders = {};
  bridge::bridge.shared = nullptr;
  return true;
}

}  // namespace

int main() {
  const bool passed = Run();
  std::printf(passed ? "PASS\n" : "FAIL\n");
  return passed ? 0 : 1;
}
