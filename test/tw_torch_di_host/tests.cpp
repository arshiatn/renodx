// Path-Traced Torch Light's host half (torch_di_host.hpp, rt_core.hpp's Trace / BindLocalLights / TorchDiLightDraw,
// anti_aliasing.hpp's DepthCopySource) as the add-on runs it: the registered callbacks of each point-light draw in their
// order, frame by frame, on a D3D11 device with ReShade's command list mocked and a stand-in helper that notes each request
// and answers it. tw_torch_di has the passes' pixels; here: who asks, what goes out, what is bound at the light draws.
// Built on copies of those headers whose edited lines switch at run time (run.ps1, HOST_MUTANTS): every gate with none on,
// then once a mutant, whose gate has to fail. RENODX_TW_DI_LIVE_STENCIL=1 (read once a process): the live stencil's gate alone.
// torch_di_host.exe
#define ImTextureID ImU64  // as the add-ons, before ReShade's header

#include <windows.h>
#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <future>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "../tw_device.hpp"
#define RT_LIGHT_LIST 1  // Attila 64's: Torch and Fire Lights "All"
#define RENODX_TW_TRACED_GI_FORM  // and its light buffer's twin
#include "src/games/twattila/rays_preset.hpp"
#include "src/games/twattila/smoke_map.hpp"
#include "src/games/twattila/torch_di_host.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace core = twattila::rt_scene;
namespace aa = twattila::anti_aliasing;
namespace di = twattila::torch_di;
namespace host = twattila::torch_di_host;
namespace bridge_api = twattila::dlaa_bridge;
namespace history = twattila::frame_history;
namespace action = renodx::utils::command_action;
using Draw = action::CommandContext<action::DrawArguments>;

#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (false)

extern "C" __declspec(dllexport) const char* const NAME = "Torch DI host test";
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t*) { return false; }
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
__declspec(dllexport) void ReShadeRegisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeRegisterEventForAddon(void*, reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEventForAddon(void*, reshade::addon_event, void*) {}
}

// The render: not square, so a width and height the wrong way round show.
constexpr UINT WIDTH = 128;
constexpr UINT HEIGHT = 64;
constexpr uint32_t SLM = 0x6426B042;
constexpr uint32_t SKIN = 0x90981DA1;
constexpr uint32_t LOWDEF = 0x89FF812E;
constexpr uint32_t LIGHTS = 6;
constexpr uint32_t SUN = 0xC64DB947;
constexpr uint32_t LOWDEF_SUN = 0x9A79AB20;
constexpr uint32_t UNLIT_SUN = 0xD54F2D3F;
constexpr uint32_t MIRROR_SUN = 0x9ECED7F8;
constexpr UINT SKY_SLOT = 5;
static constexpr std::array<twattila::light_bounce::SunDraw, 3> SUN_DRAWS = {{{.shader_hash = SUN, .standard = true, .sky_slot = SKY_SLOT},
                                                                              {.shader_hash = LOWDEF_SUN, .standard = true, .low_definition = true},
                                                                              {.shader_hash = MIRROR_SUN, .standard = true, .mirror_view = true}}};

// What the stand-in helper was asked.
struct Request {
  uint32_t kind = 0;
  uint32_t di_flags = 0;
  uint32_t rt_flags = 0;
  uint32_t list_flags = 0;
  uint32_t frame = 0;
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t volume_quality = 0;
  uint32_t air_lights = 0;
  uint32_t cube = 0;        // the sky cube's side and the count of its copies
  uint32_t cube_count = 0;
};
static std::mutex requests_mutex;
static std::vector<Request> requests;
static std::atomic<uint32_t> refused_kind = 0;  // rt_request it answers without a result (0: none)

struct Scene {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  mock::Device game_device;
  mock::CommandList cmd_list;
  mock::CommandList deferred;
  ComPtr<ID3D11Texture2D> depth;       // the depth-stencil the lights test
  ComPtr<ID3D11Texture2D> depth_copy;  // the game's copy of it, its ambient occlusion pass's depth
  ComPtr<ID3D11Texture2D> other;       // another texture of that desc
  ComPtr<ID3D11DepthStencilView> depth_view;
  ComPtr<ID3D11ShaderResourceView> depth_srv;
  ComPtr<ID3D11ShaderResourceView> depth_copy_srv;
  ComPtr<ID3D11RenderTargetView> target;
  std::array<ComPtr<ID3D11ShaderResourceView>, 3> channels;
  ComPtr<ID3D11ShaderResourceView> sky;  // the cube the sun draws read; null: none
  ComPtr<ID3D11Buffer> camera;
  ComPtr<ID3D11Buffer> constants_read;
  ComPtr<ID3D11SamplerState> game_sampler;  // what the smoke's own draw finds at s11, none of ours
  core::Settings settings;
};

static bridge_api::Texture MakeTexture(ID3D11Device* device, DXGI_FORMAT format, UINT height = HEIGHT) {
  const D3D11_TEXTURE2D_DESC desc = {WIDTH, height, 1, 1, format, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS, 0, 0};
  bridge_api::Texture made;
  if (FAILED(device->CreateTexture2D(&desc, nullptr, &made.texture))) return {};
  device->CreateShaderResourceView(made.texture.Get(), nullptr, &made.srv);
  device->CreateUnorderedAccessView(made.texture.Get(), nullptr, &made.uav);
  return made;
}

// One light draw's callbacks as the dispatch runs them: every registration of its shader in their order, then what the draw
// itself would read (the mask at t42, the lights at b9, the place table at t60), then their post callbacks.
struct LightDraw {
  uint32_t hash = SLM;
  bool main_view = true;
  bool channels = true;     // the G-buffer's first channel bound
  bool deferred = false;    // recorded on a deferred context
};
struct Seen {
  bool mask = false;
  bool lights = false;
  bool mask_after = false;
  bool table = false;
  bool table_after = false;
  uint32_t words = 0;       // the bound b9's w and its last row's x (0: nothing bound)
  float brightness = 0.f;
  float radius = 0.f;       // that row's y
};
static Seen RunLightDraw(Scene* scene, const LightDraw& light) {
  auto* context = scene->context.Get();
  const D3D11_VIEWPORT viewport = {0.f, 0.f, static_cast<float>(light.main_view ? WIDTH : WIDTH / 2), static_cast<float>(HEIGHT), 0.f, 1.f};
  context->RSSetViewports(1, &viewport);
  if (light.deferred) scene->deferred.native->RSSetViewports(1, &viewport);
  context->OMSetRenderTargets(1, scene->target.GetAddressOf(), scene->depth_view.Get());
  const std::array<ID3D11ShaderResourceView*, 3> channels = {light.channels ? scene->channels[0].Get() : nullptr, scene->channels[1].Get(),
                                                             scene->channels[2].Get()};
  context->PSSetShaderResources(0, 3, channels.data());
  context->PSSetShaderResources(SKY_SLOT, 1, scene->sky.GetAddressOf());
  Draw draw = {.cmd_list = (light.deferred ? &scene->deferred : &scene->cmd_list), .arguments = {.vertex_count = 3, .instance_count = 1}};
  std::vector<std::pair<action::CallbackResult<Draw>, const void*>> posts;
  action::internal::shared.data->callback_registrations_by_shader_hash.if_contains(light.hash, [&](const auto& entry) {
    for (const auto& registration : entry.second) {
      if ((registration.command_types & action::COMMAND_TYPE_DRAW) == 0u) continue;
      draw.matched_shader_hash = light.hash;
      action::CallbackResult<Draw> result = {};
      registration.invoke(&draw, registration.callback_data, &result);
      if (result.post_callback != nullptr) posts.emplace_back(result, registration.callback_data);
    }
  });
  const auto bound = [&] {
    ComPtr<ID3D11ShaderResourceView> mask;
    ComPtr<ID3D11ShaderResourceView> table;
    context->PSGetShaderResources(60, 1, &table);
    ComPtr<ID3D11Buffer> lights;
    context->PSGetShaderResources(42, 1, &mask);
    context->PSGetConstantBuffers(9, 1, &lights);
    return std::array{mask != nullptr && mask == bridge_api::bridge.rt_light_mask.srv,
                      lights != nullptr && lights == core::internal::runtime.objects.light_constants, table != nullptr};
  };
  Seen seen;
  std::tie(seen.mask, seen.lights, seen.table) = std::tuple_cat(bound());
  if (ComPtr<ID3D11Buffer> lights; context->PSGetConstantBuffers(9, 1, &lights), lights != nullptr) {
    context->CopyResource(scene->constants_read.Get(), lights.Get());
    if (D3D11_MAPPED_SUBRESOURCE mapped = {}; SUCCEEDED(context->Map(scene->constants_read.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
      core::internal::LightConstants rows;
      std::memcpy(rows.data(), mapped.pData, sizeof(rows));
      context->Unmap(scene->constants_read.Get(), 0);
      seen.words = std::bit_cast<uint32_t>(rows[bridge_api::RT_ALL_LIGHTS][3]);
      seen.brightness = rows.back()[0];
      seen.radius = rows.back()[1];
    }
  }
  for (const auto& [result, data] : posts) {
    draw.callback_data = data;
    result.post_callback(draw, result.post_data);
  }
  seen.mask_after = bound()[0];
  seen.table_after = bound()[2];
  return seen;
}

// One frame: its lights read, the present, the game's depth copy, the trace at the ambient occlusion pass, the light draws,
// the fog and the smoke.
struct FrameIn {
  std::vector<LightDraw> draws = {{.hash = SLM}, {.hash = SKIN}, {.hash = SLM}};
  bool copies_depth = true;       // the game copies its depth-stencil (its own ambient occlusion on)
  bool copy_overwritten = false;  // something else goes into that copy before the lights
  bool ratio = false;             // Torch and Fire Shadows from the Light Bounce
  bool reconstruction_ends = false;  // Ray Reconstruction off between the trace and the lights
  uint32_t refuse = 0;            // the request kind the helper answers without a result
  std::vector<core::LocalLight> lights = {};  // drawn this frame, the next one's list; none: LIGHTS of them, 1 m apart
  bool all = false;               // Torch and Fire Lights "All": the last frame's lights are the whole list too
  bool all_mapped = true;         // its mapping is there
  bool real = false;              // Torch Light "Real", at this Torch Brightness
  float brightness = 1.f;
  float radius = 0.f;             // Torch and Fire Shadow Softness
  bool reconstructing = true;     // Ray Reconstruction this frame
  bool pair = false;              // without it: NVIDIA's NRD cleans the torches
  bool none_drawn = false;        // `lights` all stand outside the view: the whole list's alone
  bool traced = true;             // a frame without a trace: false
  bool store = false;             // Smoke Light: its list is taken in where the rows want it, as the game's light draws do
  bool march = false;             // Fog Light at Fog: its list too, as with Smoke Light
  int answered = -1;              // the helper's last answer on Smoke Light's store, so many frames before this one (-1: none)
  int answered_sun = -1;          // the same on the sun's share in it
  uint32_t sun_draws = 0;         // the main view's, before the light draws; 2: the game's unlit model's between them
  ID3D11Predicate* predicate = nullptr;  // the game's over the light draws, skipping them where its result is FALSE
  ID3D11Predicate* sun_predicate = nullptr;  // the same over the sun draws
  bool sun_channels = true;       // the G-buffer's first channel bound at the sun draws
  bool sun_low_definition = false;  // one of the low-definition sun draws besides
  bool unified = false;           // unified path tracing chosen,
  bool unified_runs = true;       // and the helper's last answer has it running
  bool smoke_map = false;         // the RT / PT preset's Smoke Shadows: the smoke's shadow map
  bool coloured = false;          // Coloured Shadows
  bool sun_runs = false;          // the helper's last answer has the sun among the lights
  bool masks_wait = false;        // the cut-out masks still on their way: the trace goes out, its picture is not shown
  ID3D11Predicate* trace_predicate = nullptr;  // the same over the trace
};
struct FrameOut {
  uint32_t words = 0;   // b9's word of the mask's kind
  uint32_t lights = 0;  // b9's count
  std::array<std::array<float, 4>, bridge_api::RT_ALL_LIGHTS> list = {};  // b9's places and reaches
  std::vector<Request> asked;
  std::vector<Seen> seen;
  std::vector<uint32_t> table;  // the place table's words, where one was made
  bool fog_lights = false;
  std::array<const void*, 5> fog_bound = {};  // the fog's draw: t43, t44, t45, b9, b10 (another buffer of the game's before it)
  bool smoke_lights = false;
  uint32_t smoke_count = 0;                                               // the count, the glow and the places of the b9 smoke has
  float smoke_glow = 0.f;
  std::array<std::array<float, 4>, bridge_api::RT_ALL_LIGHTS> smoke_list = {};
  std::array<std::array<float, 4>, 2> smoke_colours = {};  // its first two
  uint32_t store_state = 0;                                // the word its shader reads first (rt_smoke_light.hlsli rt_fog_state.x)
  // The smoke's draw: the store's light, its torches, the light without shadows and the ages (t43 to t46), its camera (b10), s11.
  std::array<const void*, 6> store_bound = {};
  std::array<const void*, 6> store_after = {};  // the same after the draw
  bool composited = false;
  std::vector<uint8_t> kinds;                 // the request's lights'
  std::vector<bridge_api::RtLight> all;       // the whole list as sent
  std::array<float, 4> colour = {};           // b9's first
  bool lit_early = false;                     // composited before the last sun draw
  bool bindings_back = true;                  // what the command after the sun draws has bound, as it was
  bool watch_ended = true;                    // that command may draw into the depth: the next request writes the motion again
  bool predicate_back = false;                // the game's predicate after the light draws, as it was
  size_t asked_at_sun = 0;                    // the light requests after the first sun draw
  bool share_at_sun = false;                  // a high-definition sun draw's occlusion is the share out of the memory,
  bool share_elsewhere = false;               // any other reader's is
  uint32_t tint_at_sun = 0;                   // the same two readers' colour at t50: TINT_TRACE, TINT_SHARE; 0: none
  uint32_t tint_elsewhere = 0;
  bool trace_predicate_back = false;          // and after the trace
};
constexpr uint32_t TINT_TRACE = 1;
constexpr uint32_t TINT_SHARE = 2;
static FrameOut RunFrame(Scene* scene, const FrameIn& in) {
  auto& runtime = core::internal::runtime;
  auto& bridge = bridge_api::bridge;
  auto* context = scene->context.Get();
  {
    const std::unique_lock lock(requests_mutex);
    requests.clear();
  }
  // Between presents only (Update's rows).
  scene->settings.light_bounce = in.ratio;
  scene->settings.path_tracing = in.ratio || in.unified;
  scene->settings.unified = in.unified;
  tw_host_masks_wait = in.masks_wait;
  // The helper's last answer on the march stands until its next one.
  std::atomic_ref(bridge.shared->rt_di_ok).store((std::atomic_ref(bridge.shared->rt_di_ok).load() & bridge_api::RT_DI_OK_VOLUME)
                                                 | (in.unified_runs ? bridge_api::RT_DI_OK_UNIFIED_PATHS : 0u) | (in.sun_runs ? bridge_api::RT_DI_OK_SUN : 0u));
  scene->settings.coloured_shadows = in.coloured;
  if (in.smoke_map) {
    const auto preset = [](std::string_view row) {
      return std::ranges::find(twattila::graphics_page::RAYS_PRESET, row, &std::pair<std::string, float>::first)->second;
    };
    scene->settings.smoke_shadows = preset("RayTracedSmokeShadows") != 0.f;
    scene->settings.smoke_quality = static_cast<uint32_t>(preset("RayTracedSmokeQuality"));
    core::SmokeMapStrength(&scene->settings, 0.f);
  }
  scene->settings.light_ratio = in.ratio;
  scene->settings.all_lights = in.all;
  scene->settings.torch_real = in.real;
  scene->settings.torch_brightness = in.brightness;
  scene->settings.light_size = in.radius;
  if (!in.reconstructing) bridge.reconstructing = false;
  static std::vector<bridge_api::RtLight> mapping(bridge_api::RT_LISTED_LIGHTS);
  bridge.light_data = ((in.all || in.store || in.march) && in.all_mapped) ? mapping.data() : nullptr;
  for (uint32_t light = 0; light < LIGHTS && in.lights.empty() && !in.none_drawn; ++light) {
    core::AddLocalLight({.light = {static_cast<float>(light), 0.f, 0.f, 4.f}, .colour = {1.f, 1.f, 1.f, 0.f}});
  }
  if (!in.none_drawn) {
    for (const core::LocalLight& light : in.lights) core::AddLocalLight(light);
  }
  // Without Ray Reconstruction NVIDIA's NRD was refused too, unless `pair` says else (tw_unified_paths has more of its frames).
  bridge.shared->rt_nrd_off = ((bridge.reconstructing || in.pair) ? 0u : bridge_api::RT_NRD_OFF_PAIR);
  core::Update(scene->settings);
  aa::internal::depth_copy.store(0);
  aa::internal::kept_depth.store(reinterpret_cast<uintptr_t>(scene->depth.Get()));
  if (in.copies_depth) {
    aa::internal::OnCopyResource(&scene->cmd_list, {reinterpret_cast<uint64_t>(scene->depth.Get())}, {reinterpret_cast<uint64_t>(scene->depth_copy.Get())});
  }
  FrameOut out;
  // What the trace finds of the helper's answers to the frames before.
  const auto answer = [&](int ago) { return (ago < 0) ? 0u : static_cast<uint32_t>(runtime.frame) - static_cast<uint32_t>(ago); };
  std::atomic_ref(bridge.shared->rt_volume_frame).store(answer(in.answered));
  std::atomic_ref(bridge.shared->rt_volume_sun_frame).store(answer(in.answered_sun));
  refused_kind.store(in.refuse);
  {
    const std::unique_lock lock(runtime.mutex);
    if (in.ratio) runtime.applied_bounce_frame = runtime.frame;
    if (in.all || ((in.store || in.march) && core::internal::all_lights_wanted.load())) runtime.light_history.TakeIn(in.none_drawn ? in.lights : runtime.lights_last, runtime.light_history.BeginFrame(runtime.frame, true));
    if (in.traced) {
      runtime.sets_wait = false;  // Not in the wait for a new scene's meshes (tw_first_ray_pictures).
      context->SetPredication(in.trace_predicate, FALSE);
      core::internal::Trace(context, (in.copies_depth ? scene->depth_copy_srv : scene->depth_srv).Get(), scene->camera.Get());
      ComPtr<ID3D11Predicate> predicate;
      BOOL value = TRUE;
      context->GetPredication(&predicate, &value);
      out.trace_predicate_back = predicate.Get() == in.trace_predicate && value == FALSE;
      context->SetPredication(nullptr, FALSE);
      out.kinds.assign(bridge.shared->rt_light_kinds, bridge.shared->rt_light_kinds + bridge.shared->rt_light_count);
      if (bridge.light_data != nullptr) out.all.assign(mapping.begin(), mapping.begin() + bridge.shared->rt_light_total);
    }
    if (runtime.objects.light_constants) {
      context->CopyResource(scene->constants_read.Get(), runtime.objects.light_constants.Get());
    }
    if (ID3D11Buffer* const table = runtime.objects.light_table.table.Get(); table != nullptr) {
      D3D11_BUFFER_DESC desc = {};
      table->GetDesc(&desc);
      desc.Usage = D3D11_USAGE_STAGING;
      desc.BindFlags = 0;
      desc.MiscFlags = 0;
      desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
      ComPtr<ID3D11Buffer> table_read;
      if (SUCCEEDED(scene->device->CreateBuffer(&desc, nullptr, &table_read))) {
        context->CopyResource(table_read.Get(), table);
        if (D3D11_MAPPED_SUBRESOURCE mapped = {}; SUCCEEDED(context->Map(table_read.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
          out.table.assign(static_cast<const uint32_t*>(mapped.pData), static_cast<const uint32_t*>(mapped.pData) + (desc.ByteWidth / 4));
          context->Unmap(table_read.Get(), 0);
        }
      }
    }
  }
  if (D3D11_MAPPED_SUBRESOURCE mapped = {}; SUCCEEDED(context->Map(scene->constants_read.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
    std::array<uint32_t, 4> row = {};
    std::memcpy(row.data(), static_cast<const std::byte*>(mapped.pData) + (size_t{bridge_api::RT_ALL_LIGHTS} * 16), sizeof(row));
    std::memcpy(out.list.data(), mapped.pData, sizeof(out.list));
    std::memcpy(out.colour.data(), static_cast<const std::byte*>(mapped.pData) + ((size_t{bridge_api::RT_ALL_LIGHTS} + 1) * 16), sizeof(out.colour));
    context->Unmap(scene->constants_read.Get(), 0);
    out.lights = row[0];
    out.words = row[3];
  }
  if (in.copy_overwritten) {
    aa::internal::OnCopyResource(&scene->cmd_list, {reinterpret_cast<uint64_t>(scene->other.Get())}, {reinterpret_cast<uint64_t>(scene->depth_copy.Get())});
  }
  const auto composited = [&] {
    const std::shared_lock lock(host::internal::state.mutex);
    return host::internal::state.composited_frame == runtime.frame;
  };
  const auto light_requests = [] {
    const std::unique_lock lock(requests_mutex);
    return static_cast<size_t>(std::ranges::count(requests, 4u, &Request::kind));
  };
  context->SetPredication(in.sun_predicate, FALSE);
  if (in.sun_low_definition) RunLightDraw(scene, {.hash = LOWDEF_SUN, .channels = in.sun_channels});
  for (uint32_t draw = 0; draw < in.sun_draws; ++draw) {
    RunLightDraw(scene, {.hash = SUN, .channels = in.sun_channels});
    if (draw == 0) {
      out.asked_at_sun = light_requests();
      if (tw_host_sun_in_memory) {
        const auto& objects = runtime.objects;
        const auto tint = [&]() -> uint32_t {
          ComPtr<ID3D11ShaderResourceView> bound;
          context->PSGetShaderResources(50, 1, &bound);
          if (bound == nullptr) return 0;
          return (bound == bridge.rt_sun_share_tint.srv) ? TINT_SHARE : ((bound == bridge.rt_tint.srv) ? TINT_TRACE : UINT32_MAX);
        };
        const auto* at_sun = core::Occlusion(context, nullptr, true);
        out.share_at_sun = at_sun != nullptr && at_sun == objects.sun_occlusion_srv.Get();
        out.tint_at_sun = tint();
        const auto* elsewhere = core::Occlusion(context, nullptr);
        out.tint_elsewhere = tint();
        out.share_elsewhere = elsewhere != nullptr && elsewhere == objects.sun_occlusion_srv.Get();
      }
    }
    if (draw + 1 < in.sun_draws) {
      host::OnSunEnd(&scene->cmd_list, UNLIT_SUN);
      out.lit_early = out.lit_early || composited();
    }
  }
  context->SetPredication(nullptr, FALSE);
  if (in.sun_draws != 0) {
    // The next command, its own bindings in place: the sun draws' end comes before it.
    const D3D11_VIEWPORT own = {0.f, 0.f, 7.f, 5.f, 0.f, 1.f};
    ID3D11ShaderResourceView* const read = scene->channels[2].Get();
    context->OMSetRenderTargets(1, scene->target.GetAddressOf(), nullptr);
    context->RSSetViewports(1, &own);
    context->PSSetShaderResources(0, 1, &read);
    const bool due = twattila::light_bounce::internal::sun_end_due.load();  // not without real torches
    twattila::object_motion::internal::undrawn_depth.store(scene->depth.Get());  // as a request before the sun draws left it
    twattila::light_bounce::internal::RunEndEvent<bool (*)(reshade::api::command_list*, int)>::On(&scene->cmd_list, 0);
    out.watch_ended = (twattila::object_motion::internal::undrawn_depth.exchange(nullptr) == nullptr) == due;
    UINT count = 1;
    D3D11_VIEWPORT now = {};
    context->RSGetViewports(&count, &now);
    ComPtr<ID3D11ShaderResourceView> bound;
    context->PSGetShaderResources(0, 1, &bound);
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11DepthStencilView> depth;
    context->OMGetRenderTargets(1, &target, &depth);
    ComPtr<ID3D11Buffer> constants;
    context->PSGetConstantBuffers(9, 1, &constants);
    out.bindings_back = now.Width == own.Width && now.Height == own.Height && bound.Get() == read && target == scene->target && depth == nullptr && constants == nullptr;
  }
  if (in.reconstruction_ends) bridge.reconstructing = false;
  context->SetPredication(in.predicate, FALSE);
  for (const LightDraw& light : in.draws) out.seen.push_back(RunLightDraw(scene, light));
  {
    ComPtr<ID3D11Predicate> predicate;
    BOOL value = TRUE;
    context->GetPredication(&predicate, &value);
    out.predicate_back = predicate.Get() == in.predicate && value == FALSE;
    context->SetPredication(nullptr, FALSE);
  }
  if (in.reconstruction_ends) bridge.reconstructing = true;
  // The lights in fog (t44, b9) and in smoke (b9).
  context->PSSetConstantBuffers(10, 1, scene->camera.GetAddressOf());
  if (core::BindFogShadows(context)) {
    std::array<ComPtr<ID3D11ShaderResourceView>, 3> views;
    std::array<ComPtr<ID3D11Buffer>, 2> constants;
    for (UINT place = 0; place < 3; ++place) context->PSGetShaderResources(43 + place, 1, &views[place]);
    for (UINT place = 0; place < 2; ++place) context->PSGetConstantBuffers(9 + place, 1, &constants[place]);
    out.fog_bound = {views[0].Get(), views[1].Get(), views[2].Get(), constants[0].Get(), constants[1].Get()};
    out.fog_lights = views[1] != nullptr && constants[0] != nullptr;
    core::UnbindFogShadows(context);
  }
  {
    ID3D11Buffer* const no_buffer = nullptr;
    context->PSSetConstantBuffers(10, 1, &no_buffer);  // the fog's draw had a buffer of the game's there; smoke has none
    Draw smoke = {.cmd_list = &scene->cmd_list, .arguments = {.vertex_count = 3, .instance_count = 1}};
    core::OnShadowReaderDraw(smoke);
    ComPtr<ID3D11Buffer> lights;
    context->PSGetConstantBuffers(9, 1, &lights);
    out.smoke_lights = lights != nullptr;
    if (out.smoke_lights) {
      context->CopyResource(scene->constants_read.Get(), lights.Get());
      if (D3D11_MAPPED_SUBRESOURCE mapped = {}; SUCCEEDED(context->Map(scene->constants_read.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
        const auto* bytes = static_cast<const std::byte*>(mapped.pData);
        std::memcpy(out.smoke_list.data(), bytes, sizeof(out.smoke_list));
        std::memcpy(&out.smoke_count, bytes + sizeof(out.smoke_list), sizeof(uint32_t));
        std::memcpy(&out.smoke_glow, bytes + sizeof(out.smoke_list) + 4, sizeof(float));
        std::memcpy(out.smoke_colours.data(), bytes + sizeof(out.smoke_list) + 16, sizeof(out.smoke_colours));
        context->Unmap(scene->constants_read.Get(), 0);
      }
    }
    // Then the store's own callback, another sampler of the game's at s11.
    context->PSSetSamplers(11, 1, scene->game_sampler.GetAddressOf());
    const auto bound = [&] {
      std::array<ComPtr<ID3D11ShaderResourceView>, 4> views;
      ComPtr<ID3D11Buffer> camera;
      ComPtr<ID3D11SamplerState> sampler;
      for (UINT slot = 0; slot < views.size(); ++slot) context->PSGetShaderResources(43 + slot, 1, &views[slot]);
      context->PSGetConstantBuffers(10, 1, &camera);
      context->PSGetSamplers(11, 1, &sampler);
      return std::array<const void*, 6>{views[0].Get(), views[1].Get(), views[2].Get(), views[3].Get(), camera.Get(), sampler.Get()};
    };
    const auto drawn = core::OnSmokeLightDraw(smoke);
    out.store_bound = bound();
    if (out.store_bound[4] != nullptr) {
      ComPtr<ID3D11Buffer> camera;
      context->PSGetConstantBuffers(10, 1, &camera);
      D3D11_BUFFER_DESC desc = {};
      camera->GetDesc(&desc);
      desc.Usage = D3D11_USAGE_STAGING;
      desc.BindFlags = 0;
      desc.MiscFlags = 0;
      desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
      ComPtr<ID3D11Buffer> read;
      ComPtr<ID3D11Device> device;
      context->GetDevice(&device);
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      if (SUCCEEDED(device->CreateBuffer(&desc, nullptr, &read))) {
        context->CopyResource(read.Get(), camera.Get());
        if (SUCCEEDED(context->Map(read.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
          std::memcpy(&out.store_state, mapped.pData, sizeof(out.store_state));
          context->Unmap(read.Get(), 0);
        }
      }
    }
    if (drawn.post_callback != nullptr) drawn.post_callback(smoke, drawn.post_data);
    out.store_after = bound();
  }
  context->ClearState();
  refused_kind.store(0);
  tw_host_masks_wait = false;
  bridge.light_data = nullptr;
  out.composited = composited();
  const std::unique_lock lock(requests_mutex);
  out.asked = requests;
  return out;
}

// Everything the frames before left, forgotten: a session's start with the row on.
static void Restart(Scene* scene) {
  auto& runtime = core::internal::runtime;
  auto& bridge = bridge_api::bridge;
  {
    auto& state = host::internal::state;
    const std::unique_lock lock(state.mutex);
    di::Release(&state);
    state.lowdef_frame = di::NO_FRAME;
    state.sun_lowdef_frame = di::NO_FRAME;
    state.composite_frame = di::NO_FRAME;
    state.composited_frame = di::NO_FRAME;
  }
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.lights_last.clear();
    runtime.lights_drawn.clear();
    runtime.di_frame = UINT64_MAX;
    runtime.sun_ask_frame = UINT64_MAX;
    runtime.sun_share_frame = UINT64_MAX;
    runtime.sun_ok = false;
    runtime.unified_runs = false;
    runtime.lights_back_frame = UINT64_MAX;
    runtime.trace_depth.Reset();
    runtime.applied_bounce_frame = UINT64_MAX;
    runtime.frame += 10;
  }
  bridge.failed = false;
  bridge.pending = false;
  bridge.reconstructing = true;
  bridge.reconstruction_answered = true;
  bridge.options.torch_di = true;
  scene->settings = {};
  scene->settings.sun_shadows = true;
  scene->settings.fog_shadows = true;
  scene->settings.local_lights = true;
  scene->settings.torch_di = true;
  // The light draws before the first frame are read with the row on.
  core::Update(scene->settings);
  twattila::camera_cut::untold_cut.store(false);
}

static size_t Kinds(const FrameOut& frame, uint32_t kind) {
  return static_cast<size_t>(std::ranges::count(frame.asked, kind, &Request::kind));
}
static const Request* Asked(const FrameOut& frame, uint32_t kind) {
  const auto found = std::ranges::find(frame.asked, kind, &Request::kind);
  return (found == frame.asked.end()) ? nullptr : &*found;
}
static bool AllBound(const FrameOut& frame) {
  return !frame.seen.empty() && std::ranges::all_of(frame.seen, [](const Seen& seen) { return seen.mask && seen.lights && !seen.mask_after; });
}
static bool NoneBound(const FrameOut& frame) {
  return !frame.seen.empty() && std::ranges::none_of(frame.seen, [](const Seen& seen) { return seen.mask || seen.lights || seen.mask_after; });
}
// A frame that asked and got its DI light. `di_flags`: what both its requests carry, that and nothing else.
static bool Lit(const FrameOut& frame, uint32_t di_flags = bridge_api::RT_DI_LIGHTS) {
  const Request* scene_request = Asked(frame, 1);
  const Request* di_request = Asked(frame, 4);
  const auto now = static_cast<uint32_t>(core::internal::runtime.frame);
  return frame.words == 2u && frame.lights == LIGHTS && Kinds(frame, 1) == 1 && Kinds(frame, 4) == 1 && scene_request->di_flags == di_flags
         && di_request->di_flags == di_flags && di_request->frame == now && di_request->width == WIDTH && di_request->height == HEIGHT
         && frame.composited && AllBound(frame);
}
// A frame that did not ask: the lights traced as without the row.
static bool Plain(const FrameOut& frame, uint32_t words = 0) {
  return frame.words == words && Asked(frame, 1) != nullptr && Asked(frame, 1)->di_flags == 0u && Kinds(frame, 4) == 0 && !frame.composited && AllBound(frame);
}

// Names the first line of a long check that did not hold.
#define STEP(...)                                    \
  if (ok && !(__VA_ARGS__)) {                        \
    std::printf("  %s: line %d\n", __func__, __LINE__); \
    ok = false;                                      \
  }

// Torch and Fire Shadow Range chooses the surfaces' shadows, not the smoke's light: with torches past it, one of them or none within,
// smoke has b9 with the frame's brightest at any distance and Smoke Light's store is asked with the whole list, while the surfaces keep
// the row's torches alone. Every torch within the row, or no row: smoke has the surfaces' own b9. No torch left at all: the store is
// asked all the same, its light fades.
static bool RangeKeepsSmoke(Scene* scene) {
  auto& bridge = bridge_api::bridge;
  constexpr uint32_t QUALITY = bridge_api::RT_VOLUME_HIGH;
  const auto torch = [](float x, float red) { return core::LocalLight{.light = {x, 0.f, 0.f, 4.f}, .colour = {red, 1.f, 1.f, 0.f}}; };
  const std::vector<core::LocalLight> past = {torch(40.f, 2.f), torch(50.f, 90.f)};
  const std::vector<core::LocalLight> mixed = {torch(40.f, 2.f), torch(50.f, 90.f), torch(3.f, 1.f)};
  scene->settings.torch_di = false;
  scene->settings.light_glow = 1.7f;
  bridge.options.volume_cells = bridge_api::VolumeCells(QUALITY, WIDTH, HEIGHT);
  bridge.rt_volume_light[0] = MakeTexture(scene->device.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT);
  bool ok = bridge.rt_volume_light[0].texture != nullptr;
  for (const bool store : {false, true}) {
    scene->settings.smoke_light = store ? QUALITY : 0u;
    for (const auto& lights : {past, mixed}) {
      const uint32_t within = static_cast<uint32_t>(lights.size() - past.size());
      scene->settings.light_range = 10.f;
      RunFrame(scene, {.lights = lights, .store = store});
      const FrameOut cut = RunFrame(scene, {.lights = lights, .store = store});
      const Request* asked = Asked(cut, 1);
      if (asked == nullptr) return false;
      STEP(cut.kinds.size() == within && ((asked->rt_flags & bridge_api::RT_LOCAL_LIGHTS) != 0u) == (within != 0u));
      STEP(cut.smoke_lights && cut.smoke_count == lights.size() && cut.smoke_glow == 1.7f);
      // By brightness over distance squared: 1 at 3 m, 90 at 50 m, 2 at 40 m.
      STEP(cut.smoke_list[0][0] == ((within != 0u) ? 3.f : 50.f) && cut.smoke_list[1][0] == ((within != 0u) ? 50.f : 40.f));
      STEP(cut.smoke_colours[0] == std::array<float, 4>{(within != 0u) ? 1.f : 90.f, 1.f, 1.f, 0.f}
           && cut.smoke_colours[1] == std::array<float, 4>{(within != 0u) ? 90.f : 2.f, 1.f, 1.f, 0.f});
      STEP(((asked->di_flags & bridge_api::RT_DI_LIGHT_VOLUME_SMOKE) != 0u) == store);
      STEP(!store || (asked->list_flags == bridge_api::RT_LIST_SMOKE && cut.all.size() == lights.size()));
      scene->settings.light_range = 0.f;
      RunFrame(scene, {.lights = lights, .store = store});
      const FrameOut whole = RunFrame(scene, {.lights = lights, .store = store});
      STEP(whole.lights == lights.size() && whole.smoke_count == whole.lights && whole.smoke_list == whole.list);
    }
  }
  // No room for the whole list (its mapping): the store would lack the torches past the row, so it is not asked and b9 has the brightest.
  scene->settings.light_range = 10.f;
  RunFrame(scene, {.lights = past, .all_mapped = false, .store = true});
  const FrameOut unmapped = RunFrame(scene, {.lights = past, .all_mapped = false, .store = true});
  STEP(Asked(unmapped, 1) != nullptr && (Asked(unmapped, 1)->di_flags & bridge_api::RT_DI_LIGHT_VOLUME_SMOKE) == 0u);
  STEP(unmapped.smoke_lights && unmapped.smoke_count == past.size() && unmapped.smoke_glow == 1.7f);
  scene->settings.light_range = 0.f;
  // No torch drawn, the list still holds two: the store goes on, b9 brings its strength alone.
  RunFrame(scene, {.lights = past, .none_drawn = true, .store = true});
  const FrameOut away = RunFrame(scene, {.lights = past, .none_drawn = true, .store = true});
  const Request* asked = Asked(away, 1);
  if (asked == nullptr) return false;
  STEP((asked->di_flags & bridge_api::RT_DI_LIGHT_VOLUME_SMOKE) != 0u && (asked->rt_flags & bridge_api::RT_LOCAL_LIGHTS) == 0u);
  STEP(away.all.size() == past.size() && away.smoke_lights && away.smoke_count == 0u && away.smoke_glow == 1.7f);
  // The last one gone from the list too.
  const FrameOut gone = RunFrame(scene, {.none_drawn = true, .store = true});
  asked = Asked(gone, 1);
  if (asked == nullptr) return false;
  STEP((asked->di_flags & bridge_api::RT_DI_LIGHT_VOLUME_SMOKE) != 0u && gone.all.empty() && gone.smoke_lights && gone.smoke_count == 0u && gone.smoke_glow == 1.7f);
  bridge.rt_volume_light[0] = {};
  bridge.options.volume_cells = {};
  return ok;
}

// The set's arrays for the smoke's store: none, for the torches with the sun's share beside them (Smoke Light at High), for the sun alone.
enum Arrays { NONE, BOTH, SUN_ALONE };
constexpr uint32_t STORE_QUALITY = bridge_api::RT_VOLUME_HIGH;
static void MakeStore(Scene* scene, Arrays arrays) {
  auto& bridge = bridge_api::bridge;
  bridge.options.volume_cells = (arrays == BOTH) ? bridge_api::VolumeCells(STORE_QUALITY, WIDTH, HEIGHT) : std::array<uint32_t, 3>{};
  bridge.options.volume_sun = arrays == SUN_ALONE;
  const auto texture = [&](bool there, DXGI_FORMAT format) { return there ? MakeTexture(scene->device.Get(), format) : bridge_api::Texture{}; };
  for (size_t set = 0; set < 2; ++set) {
    bridge.rt_volume_light[set] = texture(arrays != NONE, (arrays == BOTH) ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_R16G16_FLOAT);
    bridge.rt_volume_age[set] = texture(arrays != NONE, DXGI_FORMAT_R8_UNORM);
    bridge.rt_volume_all[set] = texture(arrays == BOTH, DXGI_FORMAT_R16G16_FLOAT);
    bridge.rt_volume_torches[set] = texture(arrays == BOTH, DXGI_FORMAT_R32G32B32A32_UINT);
  }
}

// The smoke's own draw (OnSmokeLightDraw) around a switch and a lost helper device. It has this frame's set of the store, the camera it
// was made with and our sampler only where this frame's trace asked for the torches' light or the sun's share in it and one of the helper's last
// RT_VOLUME_ANSWER_FRAMES answers on that part stands, and gives all of it back; the shader's word names the parts that do, and with Ray-Traced
// Fog Shadows the fog before a puff takes its light there. Else b9's torches
// alone light it and the surface's shadow stands for the sun's: before the first answer, after a lost device (the new scene has answered
// nothing), at High before the set has the arrays. At Simple the sun's share has a store of its own once the set has it. Real torches: RealTorchesInSmoke.
static bool SmokeDraw(Scene* scene) {
  auto& bridge = bridge_api::bridge;
  const auto& objects = core::internal::runtime.objects;
  constexpr int LAST = bridge_api::RT_VOLUME_ANSWER_FRAMES;
  struct Step {
    bool row;         // Smoke Light at High, else Simple
    bool real;        // Torch Light
    Arrays arrays;    // what the set has
    int answered;     // the helper's last answer, frames ago
    int sun;          // the same on the sun's share
    uint32_t state;   // the draw's word: 2 the torches, 4 the sun, 8 the sun alone in the arrays, 16 the fog before a puff takes its light, 32 the torches are real ones; 0: it has no store
    bool shadows = true;  // Ray-Traced Shadows
    bool cards = false;   // the smoke's cards and a Light Bounce that meets them: without the rays' sun its share is stored for them
    bool fog = true;      // Ray-Traced Fog Shadows: the same for the fog before a puff
    bool waits = false;   // the cut-outs' masks on their way: the trace goes out and does not count
  };
  static constexpr std::array<Step, 32> STEPS = {{
      {true, false, BOTH, -1, -1, 0},
      {true, false, BOTH, 3, -1, 18},  // a helper that knows no sun in it
      {true, false, BOTH, 3, 3, 22},   // the other set
      {true, false, BOTH, LAST, LAST, 22},
      {true, false, BOTH, LAST + 1, LAST, 20},
      {true, false, BOTH, LAST, LAST + 1, 18},
      {true, false, BOTH, LAST + 1, LAST + 1, 0},
      {true, false, BOTH, -1, -1, 0},  // the device lost: a new scene
      {true, false, BOTH, 1, 1, 22},
      {true, false, BOTH, 1, 1, 2, false, false, false},
      {true, false, BOTH, 1, 1, 6, false, true, false},
      {true, false, BOTH, 1, 1, 22, false},
      {false, false, BOTH, 1, 1, 0},   // to Simple, the set not made again yet: other cells than these
      {false, false, NONE, 1, 1, 0},
      {false, false, SUN_ALONE, 1, 1, 28},
      {false, false, SUN_ALONE, 1, 1, 28},  // the other set
      {false, false, SUN_ALONE, 1, LAST + 1, 0},
      {false, false, SUN_ALONE, 1, -1, 0},
      {false, false, SUN_ALONE, 1, 1, 0, false, false, false},
      {false, false, SUN_ALONE, 1, 1, 12, false, true, false},
      {false, false, SUN_ALONE, 1, 1, 28, false},
      {true, false, SUN_ALONE, 1, 1, 28},  // back to High, the set not made again yet
      {true, false, BOTH, 1, 1, 22},
      {true, true, BOTH, 1, 1, 20},    // to Real: the last answer is the game's torches' still
      {true, true, BOTH, 1, 1, 54},    // and 32: real torches
      {true, false, NONE, 1, 1, 0},   // back to Game's Look, the arrays not made yet
      {true, false, BOTH, -1, -1, 0},
      {true, false, BOTH, 0, 0, 22},
      // Ray-Traced Fog Shadows off: the fog before a puff stays the game's.
      {true, false, BOTH, 1, 1, 6, true, false, false},
      {false, false, SUN_ALONE, 1, 1, 12, true, false, false},
      {true, false, BOTH, 1, 1, 22},
      {true, false, BOTH, 1, 1, 0, true, false, true, true},
  }};
  const std::array<const void*, 6> none = {nullptr, nullptr, nullptr, nullptr, nullptr, scene->game_sampler.Get()};
  scene->settings.torch_di = false;
  RunFrame(scene, {.store = true});  // its torches are the next frame's
  bool ok = true;
  for (size_t index = 0; index < STEPS.size(); ++index) {
    const Step& step = STEPS[index];
    MakeStore(scene, step.arrays);
    scene->settings.smoke_light = step.row ? STORE_QUALITY : 0u;
    scene->settings.sun_shadows = step.shadows;
    scene->settings.smoke_cards = step.cards;
    scene->settings.fog_shadows = step.fog;
    const FrameOut frame = RunFrame(scene, {.ratio = step.cards, .real = step.real, .store = true, .answered = step.answered, .answered_sun = step.sun, .masks_wait = step.waits});
    const Request* asked = Asked(frame, 1);
    const size_t set = core::internal::runtime.frame & 1u;
    const std::array<const void*, 6> store = {bridge.rt_volume_light[set].srv.Get(), bridge.rt_volume_torches[set].srv.Get(), bridge.rt_volume_all[set].srv.Get(),
                                              bridge.rt_volume_age[set].srv.Get(), objects.smoke_light_constants.Get(), objects.linear_clamp.Get()};
    const uint32_t wanted = (step.row && step.arrays == BOTH) ? bridge_api::RT_DI_LIGHT_VOLUME_SMOKE : 0u;
    const uint32_t wanted_sun = ((step.shadows || step.cards || step.fog) && (step.arrays == SUN_ALONE || (step.arrays == BOTH && step.row))) ? bridge_api::RT_DI_LIGHT_VOLUME_SUN : 0u;
    const bool right = asked != nullptr && (asked->di_flags & (bridge_api::RT_DI_LIGHT_VOLUME_SMOKE | bridge_api::RT_DI_LIGHT_VOLUME_SUN)) == (wanted | wanted_sun)
                       && frame.store_bound == ((step.state != 0) ? store : none) && frame.store_after == none && frame.store_state == step.state
                       && (step.waits || (frame.smoke_lights && frame.smoke_count == LIGHTS));
    if (!right) std::printf("  step %zu: asked %x, the draw's word %u (%u wanted)\n", index, (asked != nullptr) ? asked->di_flags : 0u, frame.store_state, step.state);
    ok = ok && right;
  }
  MakeStore(scene, NONE);
  return ok;
}

// Smoke Light with real torches: the set makes its arrays, each trace asks for the store at the row's step, and the draw's word says that it
// holds their whole light (32), but only with an answer from a frame since they are real ones, and the same back to the game's. Not at Simple,
// nor without torch light in fog and smoke.
static bool RealTorchesInSmoke(Scene* scene) {
  auto& bridge = bridge_api::bridge;
  struct Step {
    bool real;
    bool row;
    float glow;
    int answered;
    uint32_t state;
  };
  static constexpr std::array<Step, 13> STEPS = {{
      {false, true, 1.7f, 1, 18},
      {true, true, 1.7f, 1, 0},   // the last answer: a share, of the game's torches
      {true, true, 1.7f, 0, 50},
      {true, true, 1.7f, 2, 50},  // of the first frame with real ones
      {true, true, 1.7f, 4, 0},
      {true, true, 1.7f, 1, 50},
      {true, false, 1.7f, 1, 0},
      {true, true, 0.f, 1, 0},
      {true, true, 1.7f, 1, 50},
      {false, true, 1.7f, 1, 0},  // the last answer: real torches' light
      {false, true, 1.7f, 1, 18},
      {false, true, 1.7f, 2, 18},
      {true, true, 1.7f, -1, 0},
  }};
  scene->settings.torch_di = false;
  scene->settings.sun_shadows = false;
  scene->settings.smoke_cards = false;
  scene->settings.fog_shadows = true;
  scene->settings.light_glow = 1.7f;
  RunFrame(scene, {.store = true});  // its torches are the next frame's
  MakeStore(scene, BOTH);
  bool ok = true;
  for (size_t index = 0; index < STEPS.size(); ++index) {
    const Step& step = STEPS[index];
    scene->settings.smoke_light = step.row ? STORE_QUALITY : 0u;
    scene->settings.light_glow = step.glow;
    const FrameOut frame = RunFrame(scene, {.real = step.real, .store = true, .answered = step.answered});
    const Request* asked = Asked(frame, 1);
    aa::Settings options;
    core::Configure(scene->settings, &options);
    const bool stored = step.row && step.glow > 0.f;
    const bool right = asked != nullptr && ((asked->di_flags & bridge_api::RT_DI_LIGHT_VOLUME_SMOKE) != 0u) == stored && (!stored || asked->volume_quality == STORE_QUALITY)
                       && frame.store_state == step.state && (frame.store_bound[0] != nullptr) == (step.state != 0u) && options.volume_quality == (stored ? STORE_QUALITY : 0u)
                       && options.volume_cells == (stored ? bridge_api::VolumeCells(STORE_QUALITY, WIDTH, HEIGHT) : std::array<uint32_t, 3>{});
    if (!right) std::printf("  step %zu: asked %x, the draw's word %u (%u wanted), the set's step %u\n", index, (asked != nullptr) ? asked->di_flags : 0u, frame.store_state, step.state, options.volume_quality);
    ok = ok && right;
  }
  MakeStore(scene, NONE);
  return ok;
}

struct Gate {
  const char* name;
  bool (*passes)(Scene* scene);
};

static bool CopySource(Scene* scene) {
  const auto resource = [](ID3D11Texture2D* texture) { return reshade::api::resource{reinterpret_cast<uint64_t>(texture)}; };
  auto* depth = scene->depth.Get();
  auto* copy = scene->depth_copy.Get();
  auto* other = scene->other.Get();
  aa::internal::kept_depth.store(reinterpret_cast<uintptr_t>(depth));
  aa::internal::depth_copy.store(0);
  bool ok = aa::DepthCopySource(copy) == nullptr && aa::DepthCopySource(nullptr) == nullptr;
  aa::internal::OnCopyResource(&scene->cmd_list, resource(depth), resource(copy));
  ok = ok && aa::DepthCopySource(copy) == depth && aa::DepthCopySource(other) == nullptr && aa::DepthCopySource(depth) == nullptr;
  // Another copy, of and into other textures: this one stands.
  aa::internal::OnCopyResource(&scene->cmd_list, resource(copy), resource(other));
  ok = ok && aa::DepthCopySource(copy) == depth;
  aa::internal::OnCopyResource(&scene->cmd_list, resource(other), resource(copy));
  ok = ok && aa::DepthCopySource(copy) == nullptr;
  aa::internal::OnCopyResource(&scene->cmd_list, resource(depth), resource(copy));
  return ok && aa::DepthCopySource(copy) == depth;
}

// Every light shader's registrations: the trace's mask first, ours last and once, on both draw commands.
static bool Registered(Scene*) {
  const void* const ours = &action::internal::CALLBACK_IDENTITY<std::remove_cvref_t<decltype(host::OnLightDraw)>>;
  const void* const masks = &action::internal::CALLBACK_IDENTITY<std::remove_cvref_t<decltype(core::OnPointLightDraw)>>;
  std::vector<uint32_t> hashes(core::POINT_LIGHT_SHADERS.begin(), core::POINT_LIGHT_SHADERS.end());
  hashes.insert(hashes.end(), core::POINT_SHADOW_LIGHT_SHADERS.begin(), core::POINT_SHADOW_LIGHT_SHADERS.end());
  size_t in_order = 0;
  for (const uint32_t hash : hashes) {
    action::internal::shared.data->callback_registrations_by_shader_hash.if_contains(hash, [&](const auto& entry) {
      bool ok = true;
      for (const uint32_t command : {action::COMMAND_TYPE_DRAW, action::COMMAND_TYPE_DRAW_INDEXED}) {
        std::vector<const void*> callbacks;
        for (const auto& registration : entry.second) {
          if ((registration.command_types & command) != 0u) callbacks.push_back(registration.callback);
        }
        ok = ok && callbacks.size() >= 2 && callbacks.front() == masks && callbacks.back() == ours && std::ranges::count(callbacks, ours) == 1;
      }
      in_order += ok ? 1 : 0;
    });
  }
  return hashes.size() == 40 && in_order == hashes.size();
}

// The first frame with lights asks nothing; the next asks, its light pass gets the request and the composite, the stencil
// from the game's own copy.
static bool AskedFrames(Scene* scene) {
  const bool first = Plain(RunFrame(scene, {}));
  const bool second = Lit(RunFrame(scene, {}));
  const auto& objects = host::internal::state.objects;
  const bool from_copy = objects.game_stencil != nullptr && objects.own_copy == nullptr && objects.live_stencil == nullptr;
  return first && second && from_copy && Lit(RunFrame(scene, {}));
}

// The light draw's checks fail after the ask (a G-buffer channel gone): the pair's request with flags 0, no light darker at that draw
// or a later one, the lights in fog and smoke still there; no ask the frame after, then asked again.
static bool RefusedByChecks(Scene* scene) {
  RunFrame(scene, {});
  const FrameOut refused = RunFrame(scene, {.draws = {{.hash = SLM, .channels = false}, {.hash = SKIN}, {.hash = SLM}}});
  const bool back = refused.words == 2u && Kinds(refused, 4) == 1 && Asked(refused, 4)->di_flags == 0u && !refused.composited && NoneBound(refused);
  const bool glow = refused.fog_lights && refused.smoke_lights;
  return back && glow && Plain(RunFrame(scene, {})) && Lit(RunFrame(scene, {}));
}

// The helper has no result for the light request: the same.
static bool RefusedByHelper(Scene* scene) {
  RunFrame(scene, {});
  const FrameOut refused = RunFrame(scene, {.refuse = 4});
  const bool back = refused.words == 2u && Kinds(refused, 4) == 1 && Asked(refused, 4)->di_flags == bridge_api::RT_DI_LIGHTS && !refused.composited
                    && NoneBound(refused) && refused.fog_lights && refused.smoke_lights;
  return back && Lit(RunFrame(scene, {}));
}

// The frame's trace refused after its ask: no light request, nothing bound.
static bool TraceRefused(Scene* scene) {
  RunFrame(scene, {});
  const FrameOut refused = RunFrame(scene, {.refuse = 1});
  return Kinds(refused, 1) >= 1 && Kinds(refused, 4) == 0 && !refused.composited && NoneBound(refused) && Lit(RunFrame(scene, {}));
}

// b9's word: 0 none, 1 the ratio, 2 DI, 3 both.
static bool Words(Scene* scene) {
  const FrameOut ratio = RunFrame(scene, {.ratio = true});
  const FrameOut both = RunFrame(scene, {.ratio = true});
  const FrameOut only = RunFrame(scene, {});
  scene->settings.torch_di = false;
  const FrameOut none = RunFrame(scene, {});
  return ratio.words == 1u && both.words == 3u && only.words == 2u && none.words == 0u;
}

// Light draws of another view alone, and none at all: the next frame asks nothing.
static bool AsksEnd(Scene* scene) {
  RunFrame(scene, {});
  const bool lit = Lit(RunFrame(scene, {.draws = {{.hash = SLM}}}));
  const bool still_asked = RunFrame(scene, {.draws = {{.hash = SLM, .main_view = false}}}).words == 2u;
  const bool ended = Plain(RunFrame(scene, {}));
  RunFrame(scene, {.draws = {}});
  return lit && still_asked && ended && Plain(RunFrame(scene, {}));
}

// A low-detail light draw, in any view: no ask for five frames.
static bool LowDetail(Scene* scene) {
  RunFrame(scene, {});
  RunFrame(scene, {.draws = {{.hash = SLM}, {.hash = LOWDEF, .main_view = false}}});
  bool ok = true;
  for (uint32_t frame = 0; frame < 5; ++frame) ok = Plain(RunFrame(scene, {})) && ok;
  return ok && Lit(RunFrame(scene, {}));
}

// Ray Reconstruction ends between the ask and the lights: the frame's lights whole, no request; the next frame asks nothing and is
// as without the row.
static bool EndsInTheFrame(Scene* scene) {
  RunFrame(scene, {});
  const FrameOut ended = RunFrame(scene, {.reconstruction_ends = true});
  const bool back = ended.words == 2u && Kinds(ended, 4) == 0 && !ended.composited && NoneBound(ended);
  return back && host::internal::state.objects.device == nullptr;
}

// Off at the trace: Ray Reconstruction, the set, the row; each lets the light draws' state go.
static bool Off(Scene* scene) {
  auto& bridge = bridge_api::bridge;
  bool ok = true;
  for (uint32_t which = 0; which < 3; ++which) {
    Restart(scene);
    RunFrame(scene, {});
    ok = Lit(RunFrame(scene, {})) && host::internal::state.objects.device != nullptr && ok;
    bridge.reconstructing = which != 0;
    bridge.options.torch_di = which != 1;
    scene->settings.torch_di = which != 2;
    ok = Plain(RunFrame(scene, {})) && host::internal::state.objects.device == nullptr && ok;
  }
  return ok;
}

// The end of a device: another one's and another API's change nothing, the light draws' own lets everything go.
static bool DeviceEnds(Scene* scene) {
  struct OtherApi : mock::Device {
    reshade::api::device_api get_api() const override { return reshade::api::device_api::d3d12; }
  };
  RunFrame(scene, {});
  RunFrame(scene, {});
  mock::Device second;
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &second.native, nullptr, nullptr))) return false;
  host::OnDestroyDevice(&second);
  const auto& state = host::internal::state;
  const bool kept = state.objects.device != nullptr && state.objects.pack != nullptr;
  OtherApi other_api;
  other_api.native = scene->device;
  host::OnDestroyDevice(&other_api);
  const bool still = state.objects.device != nullptr;
  host::OnDestroyDevice(&scene->game_device);
  return kept && still && state.objects.device == nullptr && state.objects.pack == nullptr && !state.checks_ok && Plain(RunFrame(scene, {}));
}

// A light draw recorded on a deferred context: no request from it, no state of ours.
static bool Deferred(Scene* scene) {
  RunFrame(scene, {});
  const uint64_t light_frame = host::internal::state.light_frame;
  const FrameOut recorded = RunFrame(scene, {.draws = {{.hash = SLM, .deferred = true}}});
  return recorded.words == 2u && Kinds(recorded, 4) == 0 && host::internal::state.light_frame == light_frame;
}

// Something else copied into the game's depth copy after the trace: the stencil from our own copy.
static bool CopyOverwritten(Scene* scene) {
  RunFrame(scene, {});
  const bool lit = Lit(RunFrame(scene, {.copy_overwritten = true}));
  return lit && host::internal::state.objects.own_copy != nullptr;
}

// The game makes no copy (its own ambient occlusion off): our own copy.
static bool NoCopy(Scene* scene) {
  RunFrame(scene, {.copies_depth = false});
  const bool lit = Lit(RunFrame(scene, {.copies_depth = false}));
  const auto& objects = host::internal::state.objects;
  return lit && objects.own_copy != nullptr && objects.game_stencil == nullptr && objects.live_stencil == nullptr;
}

// The list's end (32 lights) in a burning house: a frame that asks lists its lights whole or none of them, any other the 32 best.
static bool StacksWhole(Scene* scene) {
  scene->settings.light_count = 32;
  scene->settings.light_range = 0.f;
  // All far from the camera, so their colours alone rank them: `singles` bright ones 1 m apart, the house's 3 with these
  // reaches, 5 dim ones.
  const auto lights = [](uint32_t singles, const std::array<float, 3>& reaches) {
    std::vector<core::LocalLight> all;
    const auto add = [&](float x, float reach, float score) {
      const float colour = score / (reach * reach);
      all.push_back({.light = {x, 0.f, 0.f, reach}, .colour = {colour, colour, colour, 0.f}});
    };
    for (uint32_t light = 0; light < singles; ++light) add(10000.f + static_cast<float>(light), 4.f, 100.f);
    for (size_t light = 0; light < reaches.size(); ++light) add(10100.f + (static_cast<float>(light) * 0.125f), reaches[light], 10.f - static_cast<float>(light));
    for (uint32_t light = 0; light < 5; ++light) add(10200.f + static_cast<float>(light), 4.f, 1.f);
    return all;
  };
  const auto house = [](const FrameOut& frame) {
    return std::ranges::count_if(frame.list, [](const auto& light) { return light[0] >= 10099.f && light[0] < 10199.f; });
  };
  // The second frame's list is the first one's draws.
  const auto listed = [&](const std::vector<core::LocalLight>& drawn, bool ratio) {
    RunFrame(scene, {.ratio = ratio, .lights = drawn});
    return RunFrame(scene, {.ratio = ratio, .lights = drawn});
  };
  constexpr std::array<float, 3> FIRE = {4.f, 3.5f, 3.f};
  constexpr std::array<float, 3> TORCH = {10.8f, 4.09f, 1.5f};  // no two within 30 % of each other
  const FrameOut fits = listed(lights(29, FIRE), false);
  const FrameOut parted = listed(lights(31, FIRE), false);
  const FrameOut torch = listed(lights(31, TORCH), false);
  const FrameOut both = listed(lights(31, TORCH), true);
  bool ok = fits.words == 2u && fits.lights == 32u && house(fits) == 3 && parted.words == 2u && parted.lights == 32u && house(parted) == 0
            && torch.words == 2u && torch.lights == 32u && house(torch) == 1 && both.words == 3u && both.lights == 32u && house(both) == 0;
  // More lights at one place than the list holds: the 32 best, and no ask.
  std::vector<core::LocalLight> heap;
  for (int light = 0; light < 40; ++light) {
    heap.push_back({.light = {10100.f, 0.f, static_cast<float>(light) * 0.0625f, 4.f}, .colour = {1.f, 1.f, 1.f, 0.f}});
  }
  const FrameOut large = listed(heap, false);
  ok = ok && large.words == 0u && large.lights == 32u;
  scene->settings.torch_di = false;
  const FrameOut off = listed(lights(31, FIRE), false);
  return ok && off.words == 0u && off.lights == 32u && house(off) == 1;
}

// Torch and Fire Light and Shadows from Path Tracing give way to the row, whoever cleans its light.
static bool Mapping(Scene* /*scene*/) {
  const auto in_bounce = [](float torch_di, float ray_reconstruction) {
    core::Sliders sliders;
    sliders.lights_in_bounce = 1.f;
    sliders.light_ratio = 1.f;
    sliders.torch_di = torch_di;
    twattila::feature_settings::AaSliders aa_sliders;
    aa_sliders.method = 5.f;
    aa_sliders.ray_reconstruction = ray_reconstruction;
    const core::Settings settings = core::SettingsOf(sliders, aa_sliders, 1.f);
    return (settings.lights_in_bounce ? 1u : 0u) | (settings.light_ratio ? 2u : 0u);
  };
  return in_bounce(1.f, 1.f) == 0u && in_bounce(1.f, 0.f) == 0u && in_bounce(0.f, 1.f) == 3u && in_bounce(0.f, 0.f) == 3u;
}

// A predicate that skips every draw, copy, update and dispatch under SetPredication(it, FALSE); null: none.
static ComPtr<ID3D11Predicate> NothingDrawn(Scene* scene) {
  constexpr D3D11_QUERY_DESC DESC = {D3D11_QUERY_OCCLUSION_PREDICATE, 0};
  ComPtr<ID3D11Predicate> nothing_drawn;
  if (SUCCEEDED(scene->device->CreatePredicate(&DESC, &nothing_drawn))) {
    scene->context->Begin(nothing_drawn.Get());
    scene->context->End(nothing_drawn.Get());
  }
  return nothing_drawn;
}

// The place table holds the list the helper gets, that and no other: its number, places and reaches, each torch in its own cell's bucket.
static bool TableIsTheList(const FrameOut& frame) {
  const std::vector<uint32_t>& table = frame.table;
  if (frame.all.empty() || table.size() != RT_LIGHT_TABLE_BYTES / 4 || table[0] != RT_LIGHT_TABLE_TORCHES_BYTE || table[1] != frame.all.size()) return false;
  for (uint32_t index = 0; index < frame.all.size(); ++index) {
    const bridge_api::RtLight& light = frame.all[index];
    if (std::memcmp(&table[(RT_LIGHT_TABLE_TORCHES_BYTE / 4) + (size_t{index} * 4)], light.place, 16) != 0) return false;
    const auto cell = [&](size_t axis) { return static_cast<uint32_t>(static_cast<int32_t>(std::floor(light.place[axis]))); };
    const uint32_t bucket = table[(RT_LIGHT_TABLE_HEADER_BYTES / 4) + RtLightTableBucket(cell(0), cell(1), cell(2))];
    const auto entries = table.begin() + (RT_LIGHT_TABLE_ENTRIES_BYTE / 4) + (bucket & RT_LIGHT_TABLE_FIRST_MASK);
    if (std::find(entries, entries + (bucket >> RT_LIGHT_TABLE_COUNT_SHIFT), index) == entries + (bucket >> RT_LIGHT_TABLE_COUNT_SHIFT)) return false;
  }
  return true;
}

// Torch and Fire Lights "All": b9's bit 4, the place table with every torch at t60 for each light draw alone; the bit only with the
// list's mapping, none of it in a frame whose light request is refused. The table is each frame's own, also under a predicate of the
// game's.
static bool WholeList(Scene* scene) {
  auto& runtime = core::internal::runtime;
  const auto no_table = [&] {
    const std::unique_lock lock(runtime.mutex);
    runtime.objects.light_table = {};
  };
  no_table();
  // At another height each time: a new buffer can lie where the last run's table was.
  static float height = 0.f;
  height += 1.f;
  std::vector<core::LocalLight> lights;
  for (uint32_t light = 0; light < LIGHTS; ++light) {
    lights.push_back({.light = {static_cast<float>(light), height, 0.f, 4.f}, .colour = {1.f, 1.f, 1.f, 0.f}});
  }
  RunFrame(scene, {.lights = lights, .all = true});
  const FrameOut whole = RunFrame(scene, {.lights = lights, .all = true});
  bool ok = whole.words == 6u && AllBound(whole) && std::ranges::all_of(whole.seen, [](const Seen& seen) { return seen.table && !seen.table_after; })
            && whole.all.size() == LIGHTS && TableIsTheList(whole);
  for (uint32_t light = 0; ok && light < LIGHTS; ++light) {
    ok = whole.all[light].place[0] == static_cast<float>(light) && whole.all[light].place[1] == height && whole.all[light].reach == 4.f;
  }
  // Three others the next frame, then three more while the game's predicate skips what runs under it.
  const auto three_at = [&](float x) {
    std::vector<core::LocalLight> three;
    for (uint32_t light = 0; light < 3; ++light) three.push_back({.light = {x + static_cast<float>(light), height, 2.f, 4.f}, .colour = {1.f, 1.f, 1.f, 0.f}});
    return three;
  };
  const auto holds = [&](const FrameOut& frame, float x) {
    return frame.words == 6u && TableIsTheList(frame)
           && std::ranges::count_if(frame.all, [&](const bridge_api::RtLight& light) { return light.place[0] >= x && light.place[0] <= x + 2.f && light.place[2] == 2.f; }) == 3;
  };
  const ComPtr<ID3D11Predicate> nothing_drawn = NothingDrawn(scene);
  const FrameOut next = RunFrame(scene, {.lights = three_at(20.f), .all = true});
  const FrameOut skipped = RunFrame(scene, {.lights = three_at(30.f), .all = true, .trace_predicate = nothing_drawn.Get()});
  ok = ok && holds(next, 20.f) && nothing_drawn != nullptr && holds(skipped, 30.f) && skipped.trace_predicate_back;
  // No table to be had: the helper gets no whole list either, both sides light the nearest 128; then the table again.
  const std::span<const uint8_t> table_code = std::exchange(core::internal::host.light_table_code, {});
  no_table();
  RunFrame(scene, {.all = true});
  const FrameOut tableless = RunFrame(scene, {.all = true});
  const Request* const tableless_request = Asked(tableless, 1);
  const bool nearest = Lit(tableless) && tableless_request->list_flags == bridge_api::RT_LIST_SMOKE && tableless.table.empty()
                       && std::ranges::none_of(tableless.seen, &Seen::table);
  // The same where NVIDIA's NRD cleans them.
  RunFrame(scene, {.all = true, .reconstructing = false, .pair = true});
  const FrameOut by_nrd = RunFrame(scene, {.all = true, .reconstructing = false, .pair = true});
  bridge_api::bridge.reconstructing = true;
  const Request* const nrd_request = Asked(by_nrd, 1);
  const bool nearest_by_nrd = Lit(by_nrd, bridge_api::RT_DI_LIGHTS | bridge_api::RT_DI_NRD) && nrd_request->list_flags == bridge_api::RT_LIST_SMOKE && by_nrd.table.empty()
                              && std::ranges::none_of(by_nrd.seen, &Seen::table);
  core::internal::host.light_table_code = table_code;
  no_table();
  const FrameOut again = RunFrame(scene, {.all = true});
  const Request* const again_request = Asked(again, 1);
  ok = ok && nearest && nearest_by_nrd && again.words == 6u && TableIsTheList(again) && again_request != nullptr && again_request->list_flags == bridge_api::RT_LIST_WHOLE;
  // The list there for Smoke Light alone: no draw asks a table, and none is made.
  no_table();
  scene->settings.smoke_light = bridge_api::RT_VOLUME_LOW;
  scene->settings.light_glow = 1.f;
  RunFrame(scene, {.store = true});
  const FrameOut smoke = RunFrame(scene, {.store = true});
  const Request* const smoke_request = Asked(smoke, 1);
  ok = ok && smoke.words == 2u && smoke.table.empty() && !smoke.all.empty() && smoke_request != nullptr && smoke_request->list_flags == bridge_api::RT_LIST_SMOKE;
  scene->settings.smoke_light = 0u;
  const FrameOut unmapped = RunFrame(scene, {.all = true, .all_mapped = false});
  const FrameOut refused = RunFrame(scene, {.refuse = 4, .all = true});
  const bool left_out = NoneBound(refused) && std::ranges::none_of(refused.seen, [](const Seen& seen) { return seen.table || seen.table_after; });
  return ok && unmapped.words == 2u && left_out && Lit(RunFrame(scene, {}));
}

// A frame whose torches join the light buffer asks for its twin (light_bounce.hpp), one whose torches are left out does not.
static bool AsksForTwin(Scene* scene) {
  namespace bounce = twattila::light_bounce::internal;
  bounce::composite_form.store(bounce::FORM_COMPOSITE);
  const auto seen = [&](const FrameIn& in) {
    bounce::seen_light.light = nullptr;
    const bool lit = Lit(RunFrame(scene, in));
    ComPtr<ID3D11Resource> target;
    scene->target->GetResource(&target);
    return std::pair{lit, bounce::seen_light.light == static_cast<ID3D11Texture2D*>(target.Get()) && bounce::seen_light.device == scene->device};
  };
  RunFrame(scene, {});
  const auto lit = seen({});
  const auto refused = seen({.refuse = 4});
  bounce::composite_form.store(bounce::FORM_PER_DRAW);
  return lit == std::pair{true, true} && refused == std::pair{false, false};
}

// Torch Light "Real" (N rules of its design): the form of every light sent and of every light draw is the setting's, whatever became
// of the frame: Ray Reconstruction, torches in the view, the list's mapping, the helper's refusals, a low-detail draw, no trace.
static bool RealTorches(Scene* scene) {
  constexpr uint32_t REAL = core::internal::LIGHT_WORDS_REAL;
  static_assert(REAL == bridge_api::RT_LIGHT_REAL);
  constexpr uint32_t SHINE = core::internal::LIGHT_WORDS_SHINE;  // NVIDIA's lobe, with every real torch
  std::vector<core::LocalLight> torches;
  for (uint32_t light = 0; light < LIGHTS; ++light) {
    torches.push_back({.light = {static_cast<float>(light), 0.f, 0.f, 4.f}, .colour = {2.f, 3.f, 4.f, 0.f},
                       .falloff = ((light % 2) != 0) ? bridge_api::RT_LIGHT_LINEAR : bridge_api::RT_LIGHT_SMOOTH});
  }
  uint32_t states = 0;
  std::array<uint32_t, 8> wrong = {};  // by rule
  for (uint32_t state = 0; state < 192; ++state) {
    auto choice = [rest = state](uint32_t count) mutable { return std::exchange(rest, rest / count) % count; };
    FrameIn in = {.lights = torches, .all = true, .sun_draws = 1};
    in.real = choice(2) != 0;
    in.reconstructing = choice(2) != 0;
    in.none_drawn = choice(2) != 0;
    in.all_mapped = choice(2) != 0;
    const bool lowdef = choice(2) != 0;
    const std::array<uint32_t, 3> refusals = {0u, 1u, 4u};
    const uint32_t refuse = refusals[choice(3)];
    in.traced = choice(2) != 0;
    in.brightness = in.real ? 2.f : 1.f;
    in.radius = 0.25f;
    Restart(scene);
    if (lowdef) in.draws.push_back({.hash = LOWDEF});
    FrameIn warm = in;
    warm.traced = true;
    warm.none_drawn = false;
    RunFrame(scene, warm);
    RunFrame(scene, warm);
    if (in.none_drawn) {
      in.draws.clear();
      RunFrame(scene, in);
      in.draws = {{.hash = SLM}};  // a torch new in this frame
    }
    in.refuse = refuse;
    const FrameOut frame = RunFrame(scene, in);
    ++states;
    const bool real = in.real && in.reconstructing;
    const float brightness = real ? 2.f : 1.f;
    const bool answered = in.traced && refuse != 1u;
    const bool listed = in.all_mapped;
    // Rule 1, the lights sent and b9's mark at every draw.
    bool forms = std::ranges::all_of(frame.kinds, [&](uint8_t kind) { return ((kind & REAL) != 0u) == real; })
                 && std::ranges::all_of(frame.all, [&](const auto& light) { return ((light.kind & REAL) != 0u) == real && light.colour[1] == 3.f * brightness; })
                 && std::ranges::all_of(frame.seen, [&](const Seen& seen) { return (seen.words & (REAL | SHINE)) == (real ? (REAL | SHINE) : 0u); });
    if (in.traced && !in.none_drawn) {
      forms = forms && frame.kinds.size() == LIGHTS && frame.kinds[0] % 8 != frame.kinds[1] % 8 && frame.colour[1] == 3.f * brightness
              && frame.colour[3] == static_cast<float>(frame.kinds[0] & 1u);
    }
    if (in.traced && listed) forms = forms && frame.all.size() == LIGHTS;
    wrong[1] += forms ? 0 : 1;
    // Rule 2: no draw of a real frame without b9, its brightness and the lamps' radius; the mask only from a trace whose light came.
    const bool di_answered = answered && refuse != 4u;
    const bool masked = real ? (di_answered && (listed || !in.none_drawn)) : std::ranges::any_of(frame.seen, &Seen::mask);
    const bool bound = std::ranges::all_of(frame.seen, [&](const Seen& seen) {
      return !real || (seen.words != 0u && seen.brightness == 2.f && seen.radius == 0.25f && seen.mask == masked && !seen.mask_after);
    });
    wrong[2] += (bound && !frame.seen.empty()) ? 0 : 1;
    // Rule 5: with the list a real frame asks and is lit without a torch in the view, and with a low-detail one.
    const bool asks = real && in.traced && (listed || !in.none_drawn);
    const Request* scene_request = Asked(frame, 1);
    bool lit = Kinds(frame, 4) == ((asks && answered) ? 1u : 0u) && frame.composited == (asks && di_answered) && frame.bindings_back && frame.watch_ended;
    if (asks) lit = lit && scene_request != nullptr && (scene_request->di_flags & bridge_api::RT_DI_LIGHTS) != 0u;
    if (real) wrong[5] += lit ? 0 : 1;
    if (tw_host_mutant == 0 && (!forms || !bound || (real && !lit))) {
      std::printf("  state real %d RR %d, no torch %d, list %d, low detail %d, refused %u, traced %d: forms %d, bound %d, lit %d (kinds %zu, all %zu, words %x, mask %d, bindings %d)\n",
                  in.real, in.reconstructing, in.none_drawn, in.all_mapped, lowdef, refuse, in.traced, forms, bound, lit, frame.kinds.size(), frame.all.size(),
                  frame.seen.empty() ? 0u : frame.seen[0].words, !frame.seen.empty() && frame.seen[0].mask, frame.bindings_back);
    }
  }
  // The radius alone changed: b9 follows in a frame without a trace too; on the campaign map it is in the map's units.
  Restart(scene);
  FrameIn untraced = {.lights = torches, .all = true, .real = true, .radius = 0.04f, .sun_draws = 1};
  RunFrame(scene, untraced);
  RunFrame(scene, untraced);
  untraced.traced = false;
  for (const float radius : {0.04f, 0.5f, 0.f}) {
    untraced.radius = radius;
    const FrameOut frame = RunFrame(scene, untraced);
    wrong[2] += (!frame.seen.empty() && std::ranges::all_of(frame.seen, [radius](const Seen& seen) { return (seen.words & SHINE) != 0u && seen.radius == radius; })) ? 0 : 1;
  }
  {
    const std::unique_lock lock(core::internal::runtime.mutex);
    const float before = std::exchange(core::internal::host.campaign_metre, 0.04f);
    const float radius = std::exchange(core::internal::runtime.settings.light_size, 0.5f);
    const uint32_t frames = twattila::frame_history::campaign_frames.exchange(1u);
    wrong[2] += (core::internal::RealLightRow()[1] == 0.5f * 0.04f) ? 0 : 1;
    twattila::frame_history::campaign_frames.store(frames);
    core::internal::runtime.settings.light_size = radius;
    core::internal::host.campaign_metre = before;
  }
  // The sun draws' end is after the game's unlit model's; nothing is run twice.
  Restart(scene);
  const FrameIn unlit = {.all = true, .real = true, .sun_draws = 2};
  RunFrame(scene, unlit);
  const FrameOut two = RunFrame(scene, unlit);
  wrong[5] += (!two.lit_early && two.composited && Kinds(two, 4) == 1) ? 0 : 1;
  // Without one torch drawn since the row went on: checked at the first frame's sun draws, asked in the second.
  Restart(scene);
  const FrameIn empty = {.draws = {}, .all = true, .real = true, .sun_draws = 1};
  const FrameOut first = RunFrame(scene, empty);
  const FrameOut second = RunFrame(scene, empty);
  wrong[5] += (Kinds(first, 4) == 0 && second.composited && Kinds(second, 4) == 1) ? 0 : 1;
  // Rule 4: a start-over at a change of the form, none from the slider.
  const auto starts_over = [&](bool real, float brightness) {
    const FrameOut frame = RunFrame(scene, {.all = true, .real = real, .brightness = brightness, .sun_draws = 1});
    return (Asked(frame, 1)->di_flags & bridge_api::RT_DI_RESET) != 0u;
  };
  RunFrame(scene, empty);
  const std::array<bool, 6> starts = {starts_over(true, 2.f), starts_over(true, 0.5f), starts_over(false, 0.5f), starts_over(false, 0.5f), starts_over(true, 0.5f), starts_over(true, 4.f)};
  wrong[4] += (starts == std::array<bool, 6>{false, false, true, false, true, false}) ? 0 : 1;
  // Rule 0: the whole list whatever the look, without a range; Real only where the helper lights the torches; their shadows from the bounce
  // give way to Path-Traced Torch Light, and take the nearest alone without it.
  const auto settings_of = [](float torch_light, float torch_di, float ray_reconstruction, float ratio) {
    core::Sliders sliders;
    sliders.torch_light = torch_light;
    sliders.torch_di = torch_di;
    sliders.light_ratio = ratio;
    sliders.light_bounce = 2.f;
    sliders.light_range = 30.f;
    twattila::feature_settings::AaSliders aa_sliders;
    aa_sliders.method = 5.f;
    aa_sliders.ray_reconstruction = ray_reconstruction;
    const core::Settings settings = core::SettingsOf(sliders, aa_sliders, 1.f);
    return std::tuple{settings.torch_real, settings.all_lights, settings.light_range, settings.light_count};
  };
  constexpr uint32_t NEAREST = bridge_api::RT_ALL_LIGHTS;
  const std::tuple on = {true, true, 0.f, NEAREST};
  const std::tuple off = {false, true, 0.f, NEAREST};
  const std::tuple nearest_alone = {false, false, 0.f, NEAREST};
  wrong[0] += (settings_of(0.f, 1.f, 1.f, 0.f) == on && settings_of(1.f, 1.f, 1.f, 0.f) == off && settings_of(0.f, 0.f, 1.f, 0.f) == off
               && settings_of(0.f, 1.f, 0.f, 0.f) == on && settings_of(0.f, 1.f, 1.f, 1.f) == on && settings_of(0.f, 0.f, 1.f, 1.f) == nearest_alone)
                  ? 0
                  : 1;
  // Rule 6: without the rays' reflections the guides hold the roughness a real torch shines by, only with Ray Reconstruction and
  // only where the rays light the torches (Ray-Traced Shadows on); there the width of the game's own highlight with the game's look.
  const auto guides_of = [](float torch_light, float reflections, bool reconstructing, float sun_shadows) {
    core::Sliders sliders;
    sliders.sun_shadows = sun_shadows;
    sliders.torch_light = torch_light;
    sliders.torch_di = 1.f;
    sliders.light_bounce = 2.f;
    sliders.reflections = reflections;
    twattila::feature_settings::AaSliders aa_sliders;
    aa_sliders.method = 5.f;
    aa_sliders.ray_reconstruction = 1.f;
    const bool before = std::exchange(bridge_api::bridge.reconstructing, reconstructing);
    const core::Settings settings = core::SettingsOf(sliders, aa_sliders, 1.f);
    twattila::anti_aliasing::Settings aa;
    aa.ray_reconstruction = true;
    core::Configure(settings, &aa);
    bridge_api::bridge.reconstructing = before;
    return std::array{settings.reflection_squared_lobe, aa.reflection_squared_lobe, aa.game_shine};
  };
  constexpr std::array REAL_SHINE = {true, true, false};
  constexpr std::array GAME_SHINE = {false, false, true};
  constexpr std::array NO_SHINE = {false, false, false};
  core::internal::whole_ready.store(false);
  wrong[6] += (guides_of(0.f, 0.f, true, 1.f) == REAL_SHINE && guides_of(1.f, 0.f, true, 1.f) == GAME_SHINE
               && guides_of(0.f, 1.f, true, 1.f) == NO_SHINE && guides_of(0.f, 0.f, false, 1.f) == NO_SHINE
               && guides_of(0.f, 0.f, true, 0.f) == NO_SHINE && guides_of(1.f, 1.f, true, 1.f) == NO_SHINE
               && guides_of(1.f, 0.f, false, 1.f) == NO_SHINE && guides_of(1.f, 0.f, true, 0.f) == NO_SHINE)
                  ? 0
                  : 1;
  // Rule 7: Real is what 64-bit Attila starts with, by the row and by the RT/PT button.
  static_assert(twattila::graphics_page::TORCH_LIGHT_DEFAULT == 0.f);
  wrong[7] += (std::ranges::count(twattila::graphics_page::RAYS_PRESET, std::pair<std::string, float>{"RayTracedTorchLight", 0.f}) == 1) ? 0 : 1;
  Restart(scene);
  if (tw_host_mutant == 0) {
    std::printf("  real torches: %u states; wrong by rule 0: %u, 1: %u, 2: %u, 4: %u, 5: %u, 6: %u, 7: %u\n", states, wrong[0], wrong[1], wrong[2], wrong[4], wrong[5], wrong[6], wrong[7]);
  }
  return states == 192 && std::ranges::all_of(wrong, [](uint32_t count) { return count == 0; });
}

// The first texel's bits of a texture of 4 bytes a texel or 2 (0: no copy of it).
static uint32_t FirstWord(Scene* scene, ID3D11Texture2D* source) {
  D3D11_TEXTURE2D_DESC desc = {};
  source->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> read;
  uint32_t word = 0u;
  if (FAILED(scene->device->CreateTexture2D(&desc, nullptr, &read))) return word;
  scene->context->CopyResource(read.Get(), source);
  if (D3D11_MAPPED_SUBRESOURCE mapped = {}; SUCCEEDED(scene->context->Map(read.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
    std::memcpy(&word, mapped.pData, (desc.Format == DXGI_FORMAT_R16_FLOAT) ? sizeof(uint16_t) : sizeof(word));
    scene->context->Unmap(read.Get(), 0);
  }
  return word;
}

// Light draws the game's own predicate skips: the clears and the pack run all the same (the torches are dark in the game's shaders
// already), and the game has its predicate back.
static bool UnderPredicate(Scene* scene) {
  auto* context = scene->context.Get();
  const auto& bridge = bridge_api::bridge;
  const ComPtr<ID3D11Predicate> nothing_drawn = NothingDrawn(scene);
  if (nothing_drawn == nullptr) return false;
  constexpr std::array<FLOAT, 4> OLD_LIGHT = {5.f, 5.f, 5.f, 5.f};
  constexpr std::array<FLOAT, 4> SKIPPED_LIGHT = {7.f, 7.f, 7.f, 7.f};
  constexpr std::array<UINT, 4> OLD_SURFACE = {171u, 171u, 171u, 171u};
  RunFrame(scene, {});
  context->ClearUnorderedAccessViewFloat(bridge.rt_di_light[0].uav.Get(), OLD_LIGHT.data());
  context->ClearUnorderedAccessViewUint(bridge.rt_light_surface.uav.Get(), OLD_SURFACE.data());
  const uint32_t old_light = FirstWord(scene, bridge.rt_di_light[0].texture.Get());
  // This predicate does skip.
  context->SetPredication(nothing_drawn.Get(), FALSE);
  context->ClearUnorderedAccessViewFloat(bridge.rt_di_light[0].uav.Get(), SKIPPED_LIGHT.data());
  context->SetPredication(nullptr, FALSE);
  const bool skips = old_light != 0u && FirstWord(scene, bridge.rt_di_light[0].texture.Get()) == old_light;
  const FrameOut frame = RunFrame(scene, {.predicate = nothing_drawn.Get()});
  return skips && frame.composited && frame.predicate_back && FirstWord(scene, bridge.rt_di_light[0].texture.Get()) == 0u
         && FirstWord(scene, bridge.rt_light_surface.texture.Get()) != OLD_SURFACE[0];
}

// The set with the sun's share (Settings::sun_share) and the constant on, for one gate.
struct SunInMemorySet {
  explicit SunInMemorySet(Scene* scene) {
    auto& bridge = bridge_api::bridge;
    bridge.options.sun_share = true;
    bridge.rt_sun_share = MakeTexture(scene->device.Get(), DXGI_FORMAT_R16G16_FLOAT);
    bridge.rt_sun_share_tint = MakeTexture(scene->device.Get(), DXGI_FORMAT_R8G8B8A8_UNORM);
    bridge.rt_tint = MakeTexture(scene->device.Get(), DXGI_FORMAT_R8G8B8A8_UNORM);
    tw_host_sun_in_memory = true;
  }
  ~SunInMemorySet() {
    auto& bridge = bridge_api::bridge;
    bridge.options.sun_share = false;
    bridge.rt_sun_share = {};
    bridge.rt_sun_share_tint = {};
    bridge.rt_tint = {};
    tw_host_sun_in_memory = false;
  }
  SunInMemorySet(const SunInMemorySet&) = delete;
  SunInMemorySet& operator=(const SunInMemorySet&) = delete;
};

// The sun in the torches' memory: what the frame's trace and its light request carry of RT_DI_LIGHTS and RT_DI_SUN, by day and by
// night, in a hybrid frame, with torches that did not ask, with the constant off, with the mode not running, with the masks on their
// way; the request at the first sun draw; the share for that frame's high-definition sun draws alone; the checks that let it begin.
static bool SunAsks(Scene* scene) {
  constexpr uint32_t BOTH = bridge_api::RT_DI_LIGHTS | bridge_api::RT_DI_SUN;
  constexpr uint32_t NONE = UINT32_MAX;
  const FrameIn day = {.draws = {}, .none_drawn = true, .sun_draws = 2, .unified = true};
  const FrameIn night = {.sun_draws = 2, .unified = true};
  const auto with = [](FrameIn frame, const auto& change) {
    change(&frame);
    return frame;
  };
  const auto hybrid = [](FrameIn* frame) { frame->unified = false; };
  const auto refused = [](FrameIn* frame) { frame->unified_runs = false; };
  struct Row {
    const char* name;
    FrameIn before;  // twice, from a fresh start
    FrameIn frame;
    bool constant;  // SUN_IN_MEMORY
    uint32_t trace;
    uint32_t request;
  };
  const std::array<Row, 11> rows = {{
      {"by day", day, day, true, BOTH, BOTH},
      {"by night", night, night, true, BOTH, BOTH},
      {"hybrid, by night", with(night, hybrid), with(night, hybrid), true, bridge_api::RT_DI_LIGHTS, bridge_api::RT_DI_LIGHTS},
      {"hybrid, by day", with(day, hybrid), with(day, hybrid), true, 0u, NONE},
      {"a torch listed that did not ask", with(night, [](FrameIn* frame) { frame->draws.clear(); }), night, true, 0u, NONE},
      {"the constant off, by night", night, night, false, bridge_api::RT_DI_LIGHTS, bridge_api::RT_DI_LIGHTS},
      {"the constant off, by day", day, day, false, 0u, NONE},
      {"the mode not running, by night", with(night, refused), with(night, refused), true, bridge_api::RT_DI_LIGHTS, bridge_api::RT_DI_LIGHTS},
      {"the mode not running, by day", with(day, refused), with(day, refused), true, 0u, NONE},
      {"masks on their way", day, with(day, [](FrameIn* frame) { frame->masks_wait = true; }), true, BOTH, NONE},
      {"after a low-definition sun draw", with(day, [](FrameIn* frame) { frame->sun_low_definition = true; }), day, true, 0u, NONE},
  }};
  bool ok = true;
  const auto expect = [&ok](bool right, const char* what, const FrameOut& frame) {
    ok = ok && right;
    if (right || tw_host_mutant != 0) return;
    const Request* const trace = Asked(frame, 1);
    const Request* const request = Asked(frame, 4);
    std::printf("  the sun, %s: trace %x, request %x (%zu, %zu at the first sun draw), composite %d, share %d, elsewhere %d, colours %u and %u\n", what,
                (trace != nullptr) ? trace->di_flags : NONE, (request != nullptr) ? request->di_flags : NONE, Kinds(frame, 4), frame.asked_at_sun,
                frame.composited, frame.share_at_sun, frame.share_elsewhere, frame.tint_at_sun, frame.tint_elsewhere);
  };
  const SunInMemorySet set(scene);
  for (const Row& row : rows) {
    Restart(scene);
    tw_host_sun_in_memory = row.constant;
    RunFrame(scene, row.before);
    RunFrame(scene, row.before);
    const FrameOut frame = RunFrame(scene, row.frame);
    const Request* const trace = Asked(frame, 1);
    const Request* const request = Asked(frame, 4);
    const bool sun = row.request == BOTH;
    const bool torches = !row.frame.draws.empty() && row.request != NONE;
    const bool asked = trace != nullptr && (trace->di_flags & BOTH) == row.trace
                       && (((trace->rt_flags & bridge_api::RT_LOCAL_LIGHTS) != 0u) || row.trace == 0u)
                       && ((request != nullptr) ? (request->di_flags & BOTH) : NONE) == row.request && Kinds(frame, 4) == (request != nullptr ? 1u : 0u);
    expect(asked && frame.asked_at_sun == (sun ? 1u : 0u) && frame.composited == torches && (!torches || AllBound(frame)) && frame.share_at_sun == sun
               && !frame.share_elsewhere,
           row.name, frame);
  }
  tw_host_sun_in_memory = true;
  // From a fresh start: the first frame's checks, the second one asks.
  Restart(scene);
  const FrameOut first = RunFrame(scene, day);
  expect(Kinds(first, 4) == 0, "the first frame", first);
  const FrameOut second = RunFrame(scene, day);
  expect(Kinds(second, 4) == 1 && second.share_at_sun, "the second frame", second);
  // The same second frame with the preset's own Smoke Shadows: their shadow map on, both requests with the sun.
  Restart(scene);
  const FrameIn smoky = with(day, [](FrameIn* frame) { frame->smoke_map = true; });
  RunFrame(scene, smoky);
  const FrameOut mapped = RunFrame(scene, smoky);
  const auto has_sun = [&](uint32_t kind) { return Asked(mapped, kind) != nullptr && (Asked(mapped, kind)->di_flags & BOTH) == BOTH; };
  expect(scene->settings.stream_particles && has_sun(1) && has_sun(4) && mapped.share_at_sun && !mapped.share_elsewhere, "the smoke's shadow map on", mapped);
  // Coloured Shadows: the share's own colour at the high-definition sun draws once the helper says that the sun runs; where it refuses
  // the sun, and for every other reader, the exact ray's.
  for (const bool runs : {true, false}) {
    Restart(scene);
    const FrameIn coloured = with(day, [runs](FrameIn* frame) {
      frame->coloured = true;
      frame->sun_runs = runs;
    });
    RunFrame(scene, coloured);
    RunFrame(scene, coloured);
    const FrameOut frame = RunFrame(scene, coloured);
    expect(frame.share_at_sun && frame.tint_at_sun == (runs ? TINT_SHARE : TINT_TRACE) && frame.tint_elsewhere == TINT_TRACE,
           runs ? "Coloured Shadows" : "Coloured Shadows, the sun refused", frame);
  }
  // Again without them, two frames on.
  Restart(scene);
  RunFrame(scene, day);
  RunFrame(scene, day);
  // No trace: no check, though this frame's would fail; the next frame that traces asks as before.
  const auto& state = host::internal::state;
  const uint64_t failures = state.check_failures;
  const FrameOut untraced = RunFrame(scene, with(day, [](FrameIn* frame) {
                                       frame->traced = false;
                                       frame->sun_channels = false;
                                     }));
  expect(state.checks_ok && state.check_failures == failures && Kinds(untraced, 4) == 0 && !untraced.share_at_sun, "a frame without a trace", untraced);
  const FrameOut after = RunFrame(scene, day);
  expect(Kinds(after, 4) == 1 && after.share_at_sun, "the frame after it", after);
  // The checks fail after the ask: no pass takes an old share, the exact ray's sun.
  const FrameOut unchecked = RunFrame(scene, with(day, [](FrameIn* frame) { frame->sun_channels = false; }));
  expect(Kinds(unchecked, 4) == 1 && Asked(unchecked, 4)->di_flags == 0u && !unchecked.share_at_sun, "checks that fail", unchecked);
  // The helper has no result for the light request: the same, and by night the torches come back whole.
  RunFrame(scene, night);
  RunFrame(scene, night);
  const FrameOut refused_request = RunFrame(scene, with(night, [](FrameIn* frame) { frame->refuse = 4; }));
  expect(Kinds(refused_request, 4) == 1 && !refused_request.composited && NoneBound(refused_request) && !refused_request.share_at_sun, "a request refused", refused_request);
  return ok;
}

// The shared inputs at the render size (dlaa_bridge.hpp Bridge::input_width): a frame drawn at the display's size while the set waits asks
// nothing and checks nothing, the next one asks as before; after an exchange of the set (DropTrace) the sun waits for a Light Bounce
// answer that has the mode running, the torches do not; and with an upscaler the occlusions have the inputs' size.
static bool SunBesideRenderSize(Scene* scene) {
  constexpr uint32_t BOTH = bridge_api::RT_DI_LIGHTS | bridge_api::RT_DI_SUN;
  auto& bridge = bridge_api::bridge;
  const auto& objects = core::internal::runtime.objects;
  const SunInMemorySet set(scene);
  const auto words = [](const FrameOut& frame) {
    const Request* const trace = Asked(frame, 1);
    const Request* const request = Asked(frame, 4);
    return std::pair{(trace != nullptr) ? (trace->di_flags & BOTH) : UINT32_MAX, (request != nullptr) ? (request->di_flags & BOTH) : UINT32_MAX};
  };
  constexpr std::pair NOTHING = {UINT32_MAX, UINT32_MAX};
  constexpr std::pair SHARED = {BOTH, BOTH};
  const FrameIn day = {.draws = {}, .none_drawn = true, .sun_draws = 1, .unified = true};
  const FrameIn night = {.sun_draws = 1, .unified = true};
  RunFrame(scene, day);
  bool ok = words(RunFrame(scene, day)) == SHARED;
  const uint64_t failures = host::internal::state.check_failures;
  bridge.width = WIDTH * 2;
  bridge.height = HEIGHT * 2;
  aa::internal::runtime.render_width = WIDTH * 2;
  aa::internal::runtime.render_height = HEIGHT * 2;
  const FrameOut waiting = RunFrame(scene, day);
  ok = ok && words(waiting) == NOTHING && !waiting.share_at_sun && host::internal::state.checks_ok && host::internal::state.check_failures == failures;
  bridge.width = WIDTH;
  bridge.height = HEIGHT;
  aa::internal::runtime.render_width = WIDTH;
  aa::internal::runtime.render_height = HEIGHT;
  ok = ok && words(RunFrame(scene, day)) == SHARED;
  for (const auto& [in, first] : {std::pair{day, std::pair{0u, UINT32_MAX}}, std::pair{night, std::pair{bridge_api::RT_DI_LIGHTS, bridge_api::RT_DI_LIGHTS}}}) {
    RunFrame(scene, in);
    core::DropTrace();
    ok = ok && objects.sun_occlusion == nullptr;
    FrameIn exchanged = in;
    exchanged.unified_runs = false;  // the new set: no answer yet
    const FrameOut frame = RunFrame(scene, exchanged);
    ok = ok && words(frame) == first && !frame.share_at_sun && words(RunFrame(scene, in)) == SHARED;
  }
  // With an upscaler the set's inputs are smaller than its output: both occlusions are made at the inputs' size.
  core::DropTrace();
  bridge.width = WIDTH * 2;
  bridge.height = HEIGHT * 2;
  ok = ok && RunFrame(scene, day).share_at_sun;
  bridge.width = WIDTH;
  bridge.height = HEIGHT;
  for (const auto& texture : {objects.occlusion, objects.sun_occlusion}) {
    D3D11_TEXTURE2D_DESC desc = {};
    if (texture != nullptr) texture->GetDesc(&desc);
    ok = ok && desc.Width == WIDTH && desc.Height == HEIGHT;
  }
  return ok;
}

// NVIDIA's Sky Light with the sky in the torches' memory: the request at the first sun draw brings the cube of that very draw, the one the
// fog reads with it, both counted, copied before it goes out and once a frame, so that the Light Bounce behind it finds the same sky. None
// with Sky Light at Game's Look, before the paths bring the sky, on the campaign map, for a cube of 8 bits a colour, without the sun in the
// memory and in a request whose checks failed.
// NVIDIA room: none, this is the wiring between the game's draw and our request.
static bool SunBringsSky(Scene* scene) {
  constexpr UINT SIDE = 64;
  auto* const device = scene->device.Get();
  auto* const context = scene->context.Get();
  auto& bridge = bridge_api::bridge;
  auto& runtime = core::internal::runtime;
  const SunInMemorySet set(scene);
  const auto host_before = core::internal::host;
  core::internal::host.environment_copy = __rt_environment_copy;
  const auto faces = [&](DXGI_FORMAT format, UINT slices, UINT flags, UINT bind) {
    const D3D11_TEXTURE2D_DESC desc = {SIDE, SIDE, 1, slices, format, {1, 0}, D3D11_USAGE_DEFAULT, bind, 0, flags};
    ComPtr<ID3D11Texture2D> made;
    device->CreateTexture2D(&desc, nullptr, &made);
    return made;
  };
  const auto battle = faces(DXGI_FORMAT_R16G16B16A16_FLOAT, 6, D3D11_RESOURCE_MISC_TEXTURECUBE, D3D11_BIND_SHADER_RESOURCE);
  const auto eight_bits = faces(DXGI_FORMAT_R8G8B8A8_UNORM, 6, D3D11_RESOURCE_MISC_TEXTURECUBE, D3D11_BIND_SHADER_RESOURCE);
  const auto fog = faces(DXGI_FORMAT_R16G16B16A16_FLOAT, 6, 0, D3D11_BIND_SHADER_RESOURCE);
  bridge.rt_environment = {.texture = faces(DXGI_FORMAT_R16G16B16A16_FLOAT, 12, 0, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS)};
  ComPtr<ID3D11ShaderResourceView> battle_view;
  ComPtr<ID3D11ShaderResourceView> eight_bits_view;
  ComPtr<ID3D11ShaderResourceView> fog_view;
  bool ok = battle && eight_bits && fog && bridge.rt_environment.texture
            && SUCCEEDED(device->CreateUnorderedAccessView(bridge.rt_environment.texture.Get(), nullptr, &bridge.rt_environment.uav))
            && SUCCEEDED(device->CreateShaderResourceView(battle.Get(), nullptr, &battle_view))
            && SUCCEEDED(device->CreateShaderResourceView(eight_bits.Get(), nullptr, &eight_bits_view))
            && SUCCEEDED(device->CreateShaderResourceView(fog.Get(), nullptr, &fog_view));
  // The game draws its sky anew: the same half in every channel.
  const auto new_sky = [&](uint16_t half) {
    const std::vector<uint16_t> texels(size_t{SIDE} * SIDE * 4, half);
    for (UINT face = 0; face < 6; ++face) context->UpdateSubresource(battle.Get(), face, nullptr, texels.data(), SIDE * 8, 0);
  };
  const FrameIn day = {.draws = {}, .none_drawn = true, .sun_draws = 1, .unified = true};
  const FrameIn night = {.sun_draws = 1, .unified = true};
  const auto fog_drawn = [&](bool there) {
    const std::unique_lock lock(runtime.mutex);
    scene->settings.reflection_fog = there;
    bridge.options.fog_sky = there;
    runtime.objects.fog_sky_faces = there ? fog_view : nullptr;
    runtime.objects.fog_sky_side = there ? SIDE : 0u;
    runtime.fog_sky_drawn_frame = there ? runtime.frame : UINT64_MAX;
  };
  const auto expect = [&ok](bool right, const char* what, const FrameOut& frame) {
    ok = ok && right;
    if (right || tw_host_mutant != 0) return;
    const Request* const request = Asked(frame, 4);
    std::printf("  the sky, %s: light request %x, cube %u, count %u of %u\n", what, (request != nullptr) ? request->di_flags : UINT32_MAX,
                (request != nullptr) ? request->cube : 0u, (request != nullptr) ? request->cube_count : 0u, core::internal::runtime.environment_count);
  };
  scene->sky = battle_view;
  for (const auto& [in, name] : {std::pair{day, "by day"}, std::pair{night, "by night"}}) {
    if (!ok) break;
    Restart(scene);
    scene->settings.sky_picture = true;
    runtime.path_ambient_on = true;
    RunFrame(scene, in);
    RunFrame(scene, in);
    for (const bool foggy : {false, true}) {
      for (const uint16_t half : {uint16_t{0x3C00}, uint16_t{0x4000}}) {
        new_sky(half);
        fog_drawn(foggy);
        const uint32_t before = runtime.environment_count;
        const FrameOut frame = RunFrame(scene, in);
        const uint32_t after = runtime.environment_count;
        const Request* const request = Asked(frame, 4);
        bool right = request != nullptr && frame.asked_at_sun == 1 && request->cube == SIDE && request->cube_count == after && after == before + (foggy ? 2u : 1u)
                     && FirstWord(scene, bridge.rt_environment.texture.Get()) == half * 0x10001u;
        // The Light Bounce behind it.
        const std::unique_lock lock(runtime.mutex);
        right = right && core::internal::TakeSkyPicture(context, battle_view.Get()) && runtime.environment_count == after;
        expect(right, name, frame);
      }
    }
    fog_drawn(false);
  }
  struct Row {
    const char* name;
    bool row = true;
    bool paths = true;
    bool campaign = false;
    bool high_range = true;
    bool constant = true;
    bool checks = true;
  };
  for (const Row& row : {Row{.name = "Game's Look", .row = false}, Row{.name = "no sky in the paths yet", .paths = false}, Row{.name = "the campaign map", .campaign = true},
                         Row{.name = "8 bits a colour", .high_range = false}, Row{.name = "the constant off", .constant = false}, Row{.name = "checks that fail", .checks = false}}) {
    if (!ok) break;
    Restart(scene);
    scene->settings.sky_picture = row.row;
    scene->sky = row.high_range ? battle_view : eight_bits_view;
    tw_host_sun_in_memory = row.constant;
    runtime.path_ambient_on = row.paths;
    RunFrame(scene, night);
    RunFrame(scene, night);
    history::campaign_frames.store(row.campaign ? 1u : 0u);
    const uint32_t before = runtime.environment_count;
    FrameIn in = night;
    in.sun_channels = row.checks;
    const FrameOut frame = RunFrame(scene, in);
    history::campaign_frames.store(0);
    const Request* const request = Asked(frame, 4);
    expect(request != nullptr && request->cube == 0u && request->cube_count == 0u && (runtime.environment_count == before || !row.high_range), row.name, frame);
  }
  scene->sky.Reset();
  runtime.path_ambient_on = false;
  bridge.rt_environment = {};
  core::internal::host = host_before;
  return ok;
}

// The sun draws' own passes: under a predicate of the game's that skips draws the clears, the pack and rt_sun_share.cs run all the same;
// the occlusion they leave is 1 - the exact ray's visibility where no share came (the stand-in writes none), 1 - the share where one
// did, 0 past the render size.
static bool SunShareUnderPredicate(Scene* scene) {
  auto* context = scene->context.Get();
  const auto& bridge = bridge_api::bridge;
  const auto& objects = core::internal::runtime.objects;
  constexpr D3D11_QUERY_DESC DESC = {D3D11_QUERY_OCCLUSION_PREDICATE, 0};
  constexpr uint32_t NO_SHARE = 0xBC00BC00u;     // -1, -1 as 16-bit floats
  constexpr uint32_t THREE_QUARTERS = 0x3A00u;   // 0.75
  constexpr uint32_t MINUS_THREE = 0xC200u;
  constexpr std::array<FLOAT, 4> OLD = {5.f, 5.f, 5.f, 5.f};
  constexpr std::array<UINT, 4> OLD_SURFACE = {171u, 171u, 171u, 171u};
  ComPtr<ID3D11Predicate> nothing_drawn;
  if (FAILED(scene->device->CreatePredicate(&DESC, &nothing_drawn))) return false;
  context->Begin(nothing_drawn.Get());
  context->End(nothing_drawn.Get());
  const SunInMemorySet set(scene);
  const FrameIn day = {.draws = {}, .none_drawn = true, .sun_draws = 1, .unified = true};
  RunFrame(scene, day);
  RunFrame(scene, day);
  if (objects.sun_occlusion == nullptr) return false;
  context->ClearUnorderedAccessViewFloat(bridge.rt_visibility.uav.Get(), std::array{0.25f, 0.25f, 0.25f, 0.25f}.data());
  context->ClearUnorderedAccessViewFloat(bridge.rt_sun_share.uav.Get(), OLD.data());
  context->ClearUnorderedAccessViewUint(bridge.rt_light_surface.uav.Get(), OLD_SURFACE.data());
  context->ClearUnorderedAccessViewFloat(objects.sun_occlusion_uav.Get(), OLD.data());
  FrameIn skipped = day;
  skipped.sun_predicate = nothing_drawn.Get();
  const FrameOut frame = RunFrame(scene, skipped);
  bool ok = frame.share_at_sun && FirstWord(scene, bridge.rt_sun_share.texture.Get()) == NO_SHARE
            && FirstWord(scene, bridge.rt_light_surface.texture.Get()) != OLD_SURFACE[0]
            && FirstWord(scene, objects.sun_occlusion.Get()) == THREE_QUARTERS;
  // The pass alone: a share above 1 goes through whole; nothing past the render size.
  context->ClearUnorderedAccessViewFloat(bridge.rt_sun_share.uav.Get(), std::array{4.f, 0.f, 0.f, 0.f}.data());
  for (const auto& [width, wanted] : {std::pair{WIDTH, MINUS_THREE}, std::pair{0u, 0u}}) {
    const std::array<uint32_t, 4> size = {width, HEIGHT, 0u, 0u};
    core::internal::Dispatch(context, objects.sun_share_shader.Get(), {bridge.rt_visibility.srv.Get(), bridge.rt_sun_share.srv.Get()},
                             {objects.sun_occlusion_uav.Get(), nullptr}, size.data(), sizeof(size), WIDTH / 8, HEIGHT / 8);
    context->ClearState();
    ok = ok && FirstWord(scene, objects.sun_occlusion.Get()) == wanted;
  }
  return ok;
}

// The smoke's shadow map on the share (smoke_map.hpp Occlusion): the high-definition sun draws take 1 - K x T, below 0 too, every other
// reader 1 - V x T, whichever asks first in the frame. The module's own passes, but the two that place and fill the map: one map around
// the whole view, half of the sun through it (T 0.5), K 4 and V 0.25.
static bool SmokeMapOnShare(Scene* scene) {
  namespace smoke = twattila::smoke_map;
  constexpr std::string_view WHOLE_VIEW = R"(
struct SmokeView { float3 right; float radius; float3 up; float texel; float3 toward_sun; float start; float2 corner; float2 padding; };
RWStructuredBuffer<SmokeView> view : register(u0);
[numthreads(1, 1, 1)] void main() {
  const SmokeView whole = {float3(1, 0, 0), 1000, float3(0, 1, 0), 1, float3(0, 0, 1), 1000, float2(-1000, -1000), float2(0, 0)};
  for (uint map = 0; map < 4; ++map) view[map] = whole;
})";
  constexpr std::string_view HALF_THROUGH = R"(
RWTexture2DArray<uint> slices : register(u0);
[numthreads(8, 8, 1)] void main(uint3 id : SV_DispatchThreadID) {
  uint3 size; slices.GetDimensions(size.x, size.y, size.z);
  for (uint layer = id.z; layer < size.z; layer += 4) slices[uint3(id.xy, layer)] = 0x80008000u;
})";
  constexpr int MINUS_ONE = 0xBC00;       // as a 16-bit float, 1 - 4 x 0.5
  constexpr int DIMMED = 57311;           // of 65535, 1 - 64/255 x 0.5: the exact ray's occlusion has 8 bits, 0.75 is 191 of 255 there
  auto* device = scene->device.Get();
  auto* context = scene->context.Get();
  auto& runtime = core::internal::runtime;
  const auto& occlusions = runtime.objects;
  auto& maps = smoke::internal::runtime.objects;
  const SunInMemorySet set(scene);
  const FrameIn day = {.draws = {}, .none_drawn = true, .sun_draws = 1, .unified = true};
  RunFrame(scene, day);
  RunFrame(scene, day);
  if (occlusions.sun_occlusion == nullptr || occlusions.occlusion_uav == nullptr) return false;
  context->ClearUnorderedAccessViewFloat(occlusions.occlusion_uav.Get(), std::array{0.75f, 0.75f, 0.75f, 0.75f}.data());
  context->ClearUnorderedAccessViewFloat(occlusions.sun_occlusion_uav.Get(), std::array{-3.f, -3.f, -3.f, -3.f}.data());
  const auto depth = MakeTexture(device, DXGI_FORMAT_R32_FLOAT);
  context->ClearUnorderedAccessViewFloat(depth.uav.Get(), std::array{0.5f, 0.5f, 0.5f, 0.5f}.data());
  // The camera's rows from the screen to the world (c21 to c24): as they are. One particle, of no size.
  std::array<std::array<float, 4>, 30> rows = {};
  for (size_t axis = 0; axis < 4; ++axis) rows[21 + axis][axis] = 1.f;
  const D3D11_BUFFER_DESC camera_desc = {.ByteWidth = sizeof(rows), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA camera_data = {.pSysMem = rows.data()};
  ComPtr<ID3D11Buffer> camera;
  const std::array<float, 12> particle = {};
  const D3D11_BUFFER_DESC particle_desc = {.ByteWidth = sizeof(particle), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA particle_data = {.pSysMem = particle.data()};
  const CD3D11_SHADER_RESOURCE_VIEW_DESC particle_view(D3D11_SRV_DIMENSION_BUFFER, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 3);
  ComPtr<ID3D11Buffer> particles;
  ComPtr<ID3D11ShaderResourceView> particles_read;
  if (FAILED(device->CreateBuffer(&camera_desc, &camera_data, &camera)) || FAILED(device->CreateBuffer(&particle_desc, &particle_data, &particles))
      || FAILED(device->CreateShaderResourceView(particles.Get(), &particle_view, &particles_read))) {
    return false;
  }
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.particle_stream.srv = particles_read;
    runtime.particles = 1;
    runtime.particles_frame = runtime.frame;
  }
  const auto at = [&](ID3D11ShaderResourceView* occlusion) {
    context->PSSetConstantBuffers(SUN_DRAWS[0].camera_slot, 1, camera.GetAddressOf());
    context->PSSetConstantBuffers(SUN_DRAWS[0].lighting_slot, 1, camera.GetAddressOf());
    return smoke::Occlusion(context, occlusion, SUN_DRAWS[0], depth.srv.Get());
  };
  auto* const exact = occlusions.occlusion_srv.Get();
  auto* const share = occlusions.sun_occlusion_srv.Get();
  smoke::Uninstall();
  smoke::SetShareShader(__smoke_map_apply_share);
  smoke::Update({.strength = 1.f, .quality = 1.f});
  bool ok = at(exact) != nullptr;  // the module's objects
  for (const auto& [code, shader] : {std::pair{WHOLE_VIEW, std::addressof(maps.setup)}, std::pair{HALF_THROUGH, std::addressof(maps.carry)}}) {
    ComPtr<ID3DBlob> built;
    ok = ok && SUCCEEDED(D3DCompile(code.data(), code.size(), nullptr, nullptr, nullptr, "main", "cs_5_0", 0, 0, &built, nullptr))
         && SUCCEEDED(device->CreateComputeShader(built->GetBufferPointer(), built->GetBufferSize(), nullptr, shader->ReleaseAndGetAddressOf()));
  }
  const auto word = [&](ID3D11ShaderResourceView* view) {
    ComPtr<ID3D11Resource> resource;
    view->GetResource(&resource);
    ComPtr<ID3D11Texture2D> texture;
    resource.As(&texture);
    return static_cast<int>(FirstWord(scene, texture.Get()) & 0xFFFFu);
  };
  for (const bool share_first : {true, false}) {
    if (!ok) break;
    smoke::Update({.strength = 1.f, .quality = 1.f});
    auto* const first = at(share_first ? share : exact);
    auto* const second = at(share_first ? exact : share);
    auto* const on_share = (share_first ? first : second);
    auto* const on_exact = (share_first ? second : first);
    ok = on_share != nullptr && on_exact != nullptr && on_share == maps.share_srv.Get() && on_exact == maps.dimmed_srv.Get() && at(share) == on_share
         && smoke::Dimmed() == on_exact;
    if (!ok) break;
    const int dark = word(on_share);
    const int plain = word(on_exact);
    ok = std::abs(dark - MINUS_ONE) <= 2 && std::abs(plain - DIMMED) <= 4;
    if (!ok && tw_host_mutant == 0) std::printf("  the smoke's map, %s first: the share %04x, the exact ray's %d\n", share_first ? "the share" : "the exact ray's", dark, plain);
  }
  context->ClearState();
  smoke::Uninstall();
  const std::unique_lock lock(runtime.mutex);
  runtime.particle_stream = {};
  runtime.particles = 0;
  return ok;
}

// The lock order: a sun draw holds the Light Bounce's lock and takes the rays' in it (light_bounce.hpp OnSunDraw), so the torches' pass, under
// the rays', never waits for the Light Bounce's: a frame of torches while another thread holds that one, as a sun draw there would. Broken,
// both would stand for ever; here the other thread lets go after 2 s, so that the gate fails and the run goes on. In the composite form, where the
// torches tell the light (SeeLight).
static bool LocksOneWay(Scene* scene) {
  namespace bounce = twattila::light_bounce::internal;
  bounce::composite_form.store(bounce::FORM_COMPOSITE);
  RunFrame(scene, {});
  std::promise<void> held;
  std::promise<void> drawn;
  bool in_time = false;
  std::thread sun([&] {
    const std::unique_lock lock(bounce::runtime.mutex);
    held.set_value();
    in_time = drawn.get_future().wait_for(std::chrono::seconds(2)) == std::future_status::ready;
  });
  held.get_future().wait();
  const bool lit = Lit(RunFrame(scene, {}));
  drawn.set_value();
  sun.join();
  bounce::composite_form.store(bounce::FORM_PER_DRAW);
  return lit && in_time;
}

// Fog Light at Fog: the fog march asks for every torch as Smoke Light's store does.
struct FogMarchRow {
  explicit FogMarchRow(Scene* scene) {
    core::internal::host.fog_march = true;
    bridge_api::bridge.rt_fog_march = MakeTexture(scene->device.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT);
    std::atomic_ref(bridge_api::bridge.shared->rt_di_ok).store(0);
    scene->settings.torch_di = false;
    scene->settings.light_glow = 1.7f;
    scene->settings.smoke_light = 0;
    scene->settings.fog_light = true;
  }
  ~FogMarchRow() {
    core::internal::host.fog_march = false;
    bridge_api::bridge.rt_fog_march = {};
    std::atomic_ref(bridge_api::bridge.shared->rt_di_ok).store(0);
  }
  FogMarchRow(const FogMarchRow&) = delete;
  FogMarchRow& operator=(const FogMarchRow&) = delete;
};
static std::vector<core::LocalLight> ManyTorches() {
  std::vector<core::LocalLight> torches;
  for (uint32_t torch = 0; torch < 300; ++torch) {
    torches.push_back({.light = {40.f + static_cast<float>(torch), 0.f, 0.f, 4.f}, .colour = {2.f, 1.f, 1.f, 0.f}});
  }
  return torches;
}

// Smoke Light at Simple and "All" off: all 300 are sent for the march, with the range row at 10 m and every one past it too, and in a
// frame that draws none, whose smoke and fog still have b9 with the strength; the march off: none.
static bool MarchKeepsTorches(Scene* scene) {
  const FogMarchRow row(scene);
  const std::vector<core::LocalLight> torches = ManyTorches();
  bool ok = bridge_api::bridge.rt_fog_march.texture != nullptr;
  for (const float range : {0.f, 10.f}) {
    scene->settings.light_range = range;
    RunFrame(scene, {.lights = torches, .march = true});
    const FrameOut drawn = RunFrame(scene, {.lights = torches, .march = true});
    ok = ok && Asked(drawn, 1) != nullptr && drawn.all.size() == torches.size() && Asked(drawn, 1)->list_flags == bridge_api::RT_LIST_SMOKE;
    ok = ok && (Asked(drawn, 1)->di_flags & bridge_api::RT_DI_LIGHT_VOLUME) != 0u && (Asked(drawn, 1)->rt_flags & bridge_api::RT_FOG_LIGHTS) != 0u
         && drawn.fog_bound[1] == bridge_api::bridge.rt_fog_march.srv.Get();
  }
  // Another strength: the last drawn frame's b9 had no torch in it either.
  scene->settings.light_glow = 1.9f;
  RunFrame(scene, {.lights = torches, .none_drawn = true, .march = true});
  const FrameOut away = RunFrame(scene, {.lights = torches, .none_drawn = true, .march = true});
  ok = ok && Asked(away, 1) != nullptr && (Asked(away, 1)->rt_flags & bridge_api::RT_LOCAL_LIGHTS) == 0u && away.all.size() == torches.size();
  ok = ok && away.smoke_lights && away.smoke_count == 0u && away.smoke_glow == 1.9f;
  RunFrame(scene, {.lights = torches, .real = true, .none_drawn = true, .march = true});
  const FrameOut real = RunFrame(scene, {.lights = torches, .real = true, .none_drawn = true, .march = true});
  ok = ok && Asked(real, 1) != nullptr && (Asked(real, 1)->di_flags & bridge_api::RT_DI_LIGHT_VOLUME) != 0u
       && (Asked(real, 1)->rt_flags & bridge_api::RT_FOG_LIGHTS) != 0u;
  ok = ok && real.fog_bound[1] == bridge_api::bridge.rt_fog_march.srv.Get() && real.fog_bound[3] != nullptr;
  scene->settings.fog_light = false;
  scene->settings.light_range = 0.f;
  RunFrame(scene, {.lights = torches, .march = true});
  const FrameOut off = RunFrame(scene, {.lights = torches, .march = true});
  return ok && Asked(off, 1) != nullptr && off.all.empty() && (Asked(off, 1)->di_flags & bridge_api::RT_DI_LIGHT_VOLUME) == 0u;
}

// The row moved in a running battle: the set follows, the cells' step is High where Smoke Light is Simple, the fog's draw has the march
// alone or the older pass's textures alone, and b10 stays the game's where no shader reads the march.
static bool MarchRowMoves(Scene* scene) {
  const FogMarchRow row(scene);
  auto& bridge = bridge_api::bridge;
  bool ok = true;
  for (const bool fog_light : {false, true}) {
    scene->settings.fog_light = fog_light;
    aa::Settings options;
    core::Configure(scene->settings, &options);
    ok = ok && options.fog_march == fog_light;
  }
  RunFrame(scene, {.real = true, .march = true});
  const FrameOut on = RunFrame(scene, {.real = true, .march = true});
  ok = ok && Asked(on, 1) != nullptr && (Asked(on, 1)->di_flags & bridge_api::RT_DI_LIGHT_VOLUME) != 0u && Asked(on, 1)->volume_quality == bridge_api::RT_VOLUME_HIGH;
  const auto& objects = core::internal::runtime.objects;
  ok = ok && on.fog_bound == std::array<const void*, 5>{nullptr, bridge.rt_fog_march.srv.Get(), nullptr, objects.light_constants.Get(), objects.smoke_light_constants.Get()};
  // Off in the next frame, the helper's last answer still standing.
  scene->settings.fog_light = false;
  const FrameOut off = RunFrame(scene, {.real = true, .march = true});
  ok = ok && off.fog_bound[0] == bridge.rt_fog.srv.Get() && off.fog_bound[1] != bridge.rt_fog_march.srv.Get() && off.fog_bound[2] == bridge.rt_positions.srv.Get()
       && off.fog_bound[4] == nullptr;
  core::internal::host.fog_march = false;
  const FrameOut other_game = RunFrame(scene, {.real = true, .march = true});
  return ok && other_game.fog_bound[0] == bridge.rt_fog.srv.Get() && other_game.fog_bound[4] == scene->camera.Get();
}

// The older fog pass: the torches past the range row go along for it alone, and its glow is drawn.
static bool OldFogKeepsFarTorches(Scene* scene) {
  const FogMarchRow row(scene);
  scene->settings.fog_light = false;
  const std::vector<core::LocalLight> past = {{.light = {40.f, 0.f, 0.f, 4.f}, .colour = {2.f, 1.f, 1.f, 0.f}},
                                              {.light = {50.f, 0.f, 0.f, 4.f}, .colour = {90.f, 1.f, 1.f, 0.f}}};
  scene->settings.light_range = 10.f;
  RunFrame(scene, {.lights = past});
  const FrameOut cut = RunFrame(scene, {.lights = past});
  const Request* asked = Asked(cut, 1);
  bool ok = asked != nullptr && (asked->rt_flags & bridge_api::RT_LOCAL_LIGHTS) == 0u && (asked->rt_flags & bridge_api::RT_FOG_LIGHTS) != 0u && asked->air_lights == 2u;
  const auto& sent = bridge_api::bridge.shared->rt_air_lights;
  ok = ok && sent[0].place[0] == 50.f && sent[0].reach == 4.f && sent[0].colour[0] == 90.f && sent[1].place[0] == 40.f && cut.fog_lights;
  // Real torches bring Torch Brightness along, as those within the row do.
  RunFrame(scene, {.lights = past, .real = true, .brightness = 2.f});
  const FrameOut bright = RunFrame(scene, {.lights = past, .real = true, .brightness = 2.f});
  ok = ok && Asked(bright, 1) != nullptr && Asked(bright, 1)->air_lights == 2u && sent[0].place[0] == 50.f && sent[0].colour[0] == 180.f && sent[1].colour[0] == 4.f;
  scene->settings.light_range = 0.f;
  RunFrame(scene, {.lights = past});
  const FrameOut whole = RunFrame(scene, {.lights = past});
  return ok && Asked(whole, 1) != nullptr && Asked(whole, 1)->air_lights == 0u && whole.fog_lights;
}

static constexpr std::array<Gate, 33> GATES = {{
    {"the depth copy's source", CopySource},
    {"the 40 light shaders' callbacks in order", Registered},
    {"asked: request, composite, the game's stencil copy", AskedFrames},
    {"the checks fail after the ask: the lights back", RefusedByChecks},
    {"the helper refuses the light request: the lights back", RefusedByHelper},
    {"the trace refused: no light request", TraceRefused},
    {"b9's word 0 / 1 / 2 / 3", Words},
    {"asks end with the main view's light draws", AsksEnd},
    {"a low-detail draw: five frames without an ask", LowDetail},
    {"off between ask and lights: the lights back", EndsInTheFrame},
    {"Ray Reconstruction, the set or the row off", Off},
    {"a device's end", DeviceEnds},
    {"a deferred context's light draw", Deferred},
    {"the game's copy overwritten: our own copy", CopyOverwritten},
    {"no copy of the game's: our own copy", NoCopy},
    {"a burning house at the list's end: whole or not at all", StacksWhole},
    {"the bounce's torch light gives way to the row", Mapping},
    {"the whole list: its bit, its place table", WholeList},
    {"the light buffer's twin asked for", AsksForTwin},
    {"real torches: one form a frame, lit without a torch in the view", RealTorches},
    {"light draws the game's predicate skips: our passes run", UnderPredicate},
    {"torches past the range row: their light stays in smoke", RangeKeepsSmoke},
    {"the smoke's draw around a switch and a lost helper device", SmokeDraw},
    {"the sun in the torches' memory: who asks, when, and who reads its share", SunAsks},
    {"sun draws the game's predicate skips: our passes run; the share as an occlusion", SunShareUnderPredicate},
    {"the smoke's shadow map on the sun's share and on the exact ray's", SmokeMapOnShare},
    {"the sun in the torches' memory beside the shared set's own size", SunBesideRenderSize},
    {"the torches' pass while the Light Bounce's lock is held elsewhere", LocksOneWay},
    {"the fog march keeps every torch", MarchKeepsTorches},
    {"Fog Light moved in a running battle", MarchRowMoves},
    {"the older fog pass has the torches past the range row", OldFogKeepsFarTorches},
    {"NVIDIA's Sky Light: the light request brings the sky cube of its own sun draw", SunBringsSky},
    {"real torches light the smoke's store", RealTorchesInSmoke},
}};

// RENODX_TW_DI_LIVE_STENCIL=1, no copy of the game's: the live stencil read, no copy made.
static bool LiveStencil(Scene* scene) {
  RunFrame(scene, {.copies_depth = false});
  const bool lit = Lit(RunFrame(scene, {.copies_depth = false}));
  const auto& objects = host::internal::state.objects;
  return lit && objects.own_copy == nullptr && objects.live_stencil != nullptr;
}

int main() {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  Scene scene;
  CHECK(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &scene.device, nullptr, &scene.context)));
  auto* device = scene.device.Get();
  scene.game_device.native = scene.device;
  scene.cmd_list.owner = &scene.game_device;
  scene.cmd_list.native = scene.context;
  scene.deferred.owner = &scene.game_device;
  CHECK(SUCCEEDED(device->CreateDeferredContext(0, &scene.deferred.native)));
  const D3D11_TEXTURE2D_DESC depth_desc = {WIDTH, HEIGHT, 1, 1, DXGI_FORMAT_R24G8_TYPELESS, {1, 0}, D3D11_USAGE_DEFAULT,
                                           D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_DEPTH_STENCIL, 0, 0};
  const CD3D11_DEPTH_STENCIL_VIEW_DESC depth_view_desc(D3D11_DSV_DIMENSION_TEXTURE2D, DXGI_FORMAT_D24_UNORM_S8_UINT);
  const CD3D11_SHADER_RESOURCE_VIEW_DESC depth_srv_desc(D3D11_SRV_DIMENSION_TEXTURE2D, DXGI_FORMAT_R24_UNORM_X8_TYPELESS, 0, 1);
  for (auto* texture : {std::addressof(scene.depth), std::addressof(scene.depth_copy), std::addressof(scene.other)}) CHECK(SUCCEEDED(device->CreateTexture2D(&depth_desc, nullptr, texture->GetAddressOf())));
  CHECK(SUCCEEDED(device->CreateDepthStencilView(scene.depth.Get(), &depth_view_desc, &scene.depth_view)));
  CHECK(SUCCEEDED(device->CreateShaderResourceView(scene.depth.Get(), &depth_srv_desc, &scene.depth_srv)));
  CHECK(SUCCEEDED(device->CreateShaderResourceView(scene.depth_copy.Get(), &depth_srv_desc, &scene.depth_copy_srv)));
  D3D11_TEXTURE2D_DESC colour_desc = {WIDTH, HEIGHT, 1, 1, DXGI_FORMAT_R11G11B10_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, 0};
  ComPtr<ID3D11Texture2D> target;
  CHECK(SUCCEEDED(device->CreateTexture2D(&colour_desc, nullptr, &target)) && SUCCEEDED(device->CreateRenderTargetView(target.Get(), nullptr, &scene.target)));
  colour_desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
  colour_desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
  for (auto& channel : scene.channels) {
    ComPtr<ID3D11Texture2D> texture;
    CHECK(SUCCEEDED(device->CreateTexture2D(&colour_desc, nullptr, &texture)) && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &channel)));
  }
  const D3D11_BUFFER_DESC camera_desc = {.ByteWidth = 256, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  CHECK(SUCCEEDED(device->CreateBuffer(&camera_desc, nullptr, &scene.camera)));

  auto& runtime = core::internal::runtime;
  auto& bridge = bridge_api::bridge;
  const auto shared = std::make_unique<bridge_api::Shared>();
  shared->ready = 1;
  bridge.shared = shared.get();
  bridge.width = WIDTH;
  bridge.height = HEIGHT;
  bridge.input_width = WIDTH;
  bridge.input_height = HEIGHT;
  bridge.ray_tracing = true;
  bridge.open_latch = true;  // a loaded PC: the stand-in's answer waited for
  bridge.rt_vertices = MakeTexture(device, DXGI_FORMAT_R32G32B32A32_FLOAT);
  bridge.rt_positions = MakeTexture(device, DXGI_FORMAT_R32G32B32A32_FLOAT);
  bridge.rt_sun = MakeTexture(device, DXGI_FORMAT_R32G32B32A32_FLOAT);
  bridge.rt_visibility = MakeTexture(device, DXGI_FORMAT_R32_FLOAT);
  bridge.rt_light_mask = MakeTexture(device, DXGI_FORMAT_R32_UINT, HEIGHT + 32);
  bridge.rt_fog = MakeTexture(device, DXGI_FORMAT_R32_FLOAT);
  bridge.rt_fog_lights = MakeTexture(device, DXGI_FORMAT_R16G16B16A16_FLOAT);
  bridge.rt_light_surface = MakeTexture(device, DXGI_FORMAT_R32G32B32A32_UINT);
  for (auto& light : bridge.rt_di_light) light = MakeTexture(device, DXGI_FORMAT_R11G11B10_FLOAT);
  CHECK(bridge.rt_vertices.uav && bridge.rt_positions.uav && bridge.rt_sun.uav && bridge.rt_visibility.srv && bridge.rt_light_mask.srv && bridge.rt_fog.srv
        && bridge.rt_fog_lights.srv && bridge.rt_light_surface.uav && bridge.rt_di_light[0].uav && bridge.rt_di_light[1].srv);
  ComPtr<ID3D11Device5> device5;
  CHECK(SUCCEEDED(scene.device.As(&device5)) && SUCCEEDED(device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(bridge.fence.ReleaseAndGetAddressOf()))));
  bridge.request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  bridge.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  bridge.process = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  aa::internal::runtime.render_width = WIDTH;
  aa::internal::runtime.render_height = HEIGHT;
  history::render_width.store(WIDTH);
  history::render_height.store(HEIGHT);

  // As addon.cpp on the 64-bit port.
  core::internal::host = core::TW_HOST;
  core::internal::host.torch_di_ask = host::Ask;
  core::internal::host.torch_sun_ask = host::AskSun;
  core::internal::host.sun_share_code = __rt_sun_share;
  core::internal::host.camera = [](ID3D11Buffer* buffer, core::Camera* main) {
    for (size_t axis = 0; axis < 4; ++axis) {
      main->view_projection[axis * 5] = 1.f;
      main->inverse_view_projection[axis * 5] = 1.f;
    }
    return buffer != nullptr;
  };
  static constexpr float POINT_SHADOWS_REPLACED = 0.f;
  static constexpr std::array<uint8_t, 1> NOT_MADE = {};  // our builds of the shadowed shaders: their row off, none is made
  std::ranges::fill(core::internal::point_shadow_codes, std::span<const uint8_t>(NOT_MADE));
  core::InstallPointLights(core::POINT_LIGHT_SHADERS);
  core::InstallPointShadowLights(&POINT_SHADOWS_REPLACED);
  host::InstallFirstSunDraw(SUN_DRAWS);
  host::Install(SUN_DRAWS);
  {
    const std::unique_lock lock(runtime.mutex);
    CHECK(core::internal::PrepareDevice(device) && runtime.objects.light_constants);
  }
  D3D11_BUFFER_DESC read_desc = {};
  runtime.objects.light_constants->GetDesc(&read_desc);
  read_desc.Usage = D3D11_USAGE_STAGING;
  read_desc.BindFlags = 0;
  read_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  CHECK(SUCCEEDED(device->CreateBuffer(&read_desc, nullptr, &scene.constants_read)));
  const D3D11_SAMPLER_DESC game_sampler_desc = {
      .Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR,
      .AddressU = D3D11_TEXTURE_ADDRESS_WRAP,
      .AddressV = D3D11_TEXTURE_ADDRESS_WRAP,
      .AddressW = D3D11_TEXTURE_ADDRESS_WRAP,
      .ComparisonFunc = D3D11_COMPARISON_NEVER,
      .MaxLOD = D3D11_FLOAT32_MAX,
  };
  CHECK(SUCCEEDED(device->CreateSamplerState(&game_sampler_desc, &scene.game_sampler)));

  std::atomic_bool helper_stop = false;
  std::thread helper([&] {
    while (WaitForSingleObject(bridge.request, INFINITE) == WAIT_OBJECT_0 && !helper_stop.load()) {
      {
        const std::unique_lock lock(requests_mutex);
        requests.push_back({.kind = shared->rt_request, .di_flags = shared->rt_di_flags, .rt_flags = shared->rt_flags, .list_flags = shared->rt_light_flags, .frame = shared->rt_frame, .width = shared->rt_width, .height = shared->rt_height,
                            .volume_quality = shared->rt_volume_quality, .air_lights = shared->rt_air_light_count,
                            .cube = shared->rt_environment_size, .cube_count = shared->rt_environment_count});
      }
      shared->evaluated = (refused_kind.load() == shared->rt_request) ? 0 : 1;
      // The fog march's answer; a later request does not take it back here, so that a reader of the answer alone shows.
      if (shared->rt_request == 1 && (shared->rt_di_flags & bridge_api::RT_DI_LIGHT_VOLUME) != 0) {
        std::atomic_ref(shared->rt_di_ok).fetch_or(bridge_api::RT_DI_OK_VOLUME);
      }
      shared->done_value = shared->value;
      SetEvent(bridge.done);
    }
  });

  uint32_t failed = 0;
  std::array<char, 2> live = {};
  if (GetEnvironmentVariableA("RENODX_TW_DI_LIVE_STENCIL", live.data(), static_cast<DWORD>(live.size())) == 1 && live[0] == '1') {
    Restart(&scene);
    const bool ok = LiveStencil(&scene);
    std::printf("%s RENODX_TW_DI_LIVE_STENCIL=1: the live stencil read, no copy\n", ok ? "PASS" : "FAIL");
    failed += ok ? 0 : 1;
  } else {
    for (const Gate& gate : GATES) {
      Restart(&scene);
      const bool ok = gate.passes(&scene);
      std::printf("%s %s\n", ok ? "PASS" : "FAIL", gate.name);
      failed += ok ? 0 : 1;
    }
    // Each edited line: its own gate has to fail (others may).
    struct Mutant {
      int number;
      size_t gate;
      const char* what;
    };
#define HOST_MUTANT(number, gate, what) {number, gate, what},
    static constexpr Mutant MUTANTS[] = {HOST_MUTANTS(HOST_MUTANT)};
    for (const Mutant& mutant : MUTANTS) {
      Restart(&scene);
      tw_host_mutant = mutant.number;
      const bool passes = GATES[mutant.gate].passes(&scene);
      tw_host_mutant = 0;
      std::printf("CONTROL %d %s: %s (%s)\n", mutant.number, mutant.what, passes ? "PASSED (wrong)" : "fails as it must", GATES[mutant.gate].name);
      failed += passes ? 1 : 0;
    }
    // The hooks after ours (the add-on's own order is attach_pairs.py's): the order gate fails.
    action::Unregister(host::OnLightDraw);
    action::Unregister(core::OnPointLightDraw);
    host::Install(SUN_DRAWS);
    core::InstallPointLights(core::POINT_LIGHT_SHADERS);
    const bool order_unseen = Registered(&scene);
    std::printf("CONTROL the mask's hook after ours: %s\n", order_unseen ? "PASSED (wrong)" : "fails as it must");
    failed += order_unseen ? 1 : 0;
    action::Unregister(host::OnLightDraw);
    host::Install(SUN_DRAWS);
    // The torches' memory is asked at the picture's own sun draws, never at the water mirror's. A registration is two callbacks: the
    // draw's and the indexed draw's.
    const auto first_sun = [](uint32_t hash) {
      size_t callbacks = 0;
      action::internal::shared.data->callback_registrations_by_shader_hash.if_contains(hash, [&](const auto& entry) {
        callbacks = static_cast<size_t>(std::ranges::count(entry.second, &action::internal::CALLBACK_IDENTITY<std::remove_cvref_t<decltype(host::OnFirstSunDraw)>>,
                                                           &action::internal::CallbackRegistration::callback));
      });
      return callbacks;
    };
    const bool mirror_left_out = first_sun(SUN) == 2 && first_sun(LOWDEF_SUN) == 2 && first_sun(MIRROR_SUN) == 0;
    std::printf("%s the water mirror's sun draw asks for nothing\n", mirror_left_out ? "PASS" : "FAIL");
    failed += mirror_left_out ? 0 : 1;
    // Must fail: the mirror's row without its mark.
    static constexpr std::array<twattila::light_bounce::SunDraw, 1> UNMARKED_MIRROR = {{{.shader_hash = MIRROR_SUN, .standard = true}}};
    host::InstallFirstSunDraw(UNMARKED_MIRROR);
    const bool mark_unseen = first_sun(MIRROR_SUN) == 0;
    std::printf("CONTROL the water mirror's row without its mark: %s\n", mark_unseen ? "PASSED (wrong)" : "fails as it must");
    failed += mark_unseen ? 1 : 0;
    // The add-on's end: no callback and no object of ours left; with the callbacks or the objects left, this fails.
    Restart(&scene);
    RunFrame(&scene, {});
    const auto left = [&] {
      const void* const ours = &action::internal::CALLBACK_IDENTITY<std::remove_cvref_t<decltype(host::OnLightDraw)>>;
      size_t callbacks = 0;
      for (const uint32_t hash : {SLM, SKIN, LOWDEF, core::POINT_SHADOW_LIGHT_SHADERS.back()}) {
        action::internal::shared.data->callback_registrations_by_shader_hash.if_contains(hash, [&](const auto& entry) {
          callbacks += static_cast<size_t>(std::ranges::count(entry.second, ours, &action::internal::CallbackRegistration::callback));
        });
      }
      const void* const at_sun = &action::internal::CALLBACK_IDENTITY<std::remove_cvref_t<decltype(host::OnFirstSunDraw)>>;
      action::internal::shared.data->callback_registrations_by_shader_hash.if_contains(SUN, [&](const auto& entry) {
        callbacks += static_cast<size_t>(std::ranges::count(entry.second, at_sun, &action::internal::CallbackRegistration::callback));
      });
      return std::pair{callbacks, host::internal::state.objects.device != nullptr};
    };
    const auto before = left();
    host::Uninstall();
    const auto after = left();
    const bool ok = before.first == 10 && before.second && after.first == 0 && !after.second;
    std::printf("%s the add-on's end: %zu callbacks and the objects %s before, %zu and %s after\n", ok ? "PASS" : "FAIL", before.first,
                before.second ? "there" : "gone", after.first, after.second ? "there" : "gone");
    failed += ok ? 0 : 1;
  }
  helper_stop.store(true);
  SetEvent(bridge.request);
  helper.join();
  std::printf("%s: %u failed\n", (failed == 0) ? "ALL OK" : "NOT OK", failed);
  // The modules' statics hold objects of this device: let go before it.
  bridge.shared = nullptr;
  std::fflush(stdout);
  TerminateProcess(GetCurrentProcess(), (failed == 0) ? 0u : 1u);
}
