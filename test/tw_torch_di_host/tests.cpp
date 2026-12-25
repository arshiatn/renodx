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
#include <wrl/client.h>
#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <thread>
#include <vector>

#include "../tw_device.hpp"
#define RT_LIGHT_LIST 1  // Attila 64's: Torch and Fire Lights "All"
#define RENODX_TW_TRACED_GI_FORM  // and its light buffer's twin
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
constexpr uint32_t UNLIT_SUN = 0xD54F2D3F;
static constexpr std::array<twattila::light_bounce::SunDraw, 1> SUN_DRAWS = {{{.shader_hash = SUN, .standard = true}}};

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
  bool reconstructing = true;     // Ray Reconstruction this frame
  bool none_drawn = false;        // `lights` all stand outside the view: the whole list's alone
  bool traced = true;             // a frame without a trace: false
  bool store = false;             // Smoke Light: its list is taken in where the rows want it, as the game's light draws do
  bool march = false;             // Fog Light at Fog: its list too, as with Smoke Light
  int answered = -1;              // the helper's last answer on Smoke Light's store, so many frames before this one (-1: none)
  uint32_t sun_draws = 0;         // the main view's, before the light draws; 2: the game's unlit model's between them
  ID3D11Predicate* predicate = nullptr;  // the game's over the light draws, skipping them where its result is FALSE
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
  // The smoke's draw: the store's light, its torches and the light without shadows (t43 to t45), its camera (b10), s11.
  std::array<const void*, 5> store_bound = {};
  std::array<const void*, 5> store_after = {};  // the same after the draw
  bool composited = false;
  std::vector<uint8_t> kinds;                 // the request's lights'
  std::vector<bridge_api::RtLight> all;       // the whole list as sent
  std::array<float, 4> colour = {};           // b9's first
  bool lit_early = false;                     // composited before the last sun draw
  bool bindings_back = true;                  // what the command after the sun draws has bound, as it was
  bool predicate_back = false;                // the game's predicate after the light draws, as it was
};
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
  scene->settings.path_tracing = in.ratio;
  scene->settings.light_ratio = in.ratio;
  scene->settings.all_lights = in.all;
  scene->settings.torch_real = in.real;
  scene->settings.torch_brightness = in.brightness;
  if (!in.reconstructing) bridge.reconstructing = false;
  static std::vector<bridge_api::RtLight> mapping(bridge_api::RT_LISTED_LIGHTS);
  bridge.light_data = ((in.all || in.store || in.march) && in.all_mapped) ? mapping.data() : nullptr;
  for (uint32_t light = 0; light < LIGHTS && in.lights.empty() && !in.none_drawn; ++light) {
    core::AddLocalLight({.light = {static_cast<float>(light), 0.f, 0.f, 4.f}, .colour = {1.f, 1.f, 1.f, 0.f}});
  }
  if (!in.none_drawn) {
    for (const core::LocalLight& light : in.lights) core::AddLocalLight(light);
  }
  core::Update(scene->settings);
  aa::internal::depth_copy.store(0);
  aa::internal::kept_depth.store(reinterpret_cast<uintptr_t>(scene->depth.Get()));
  if (in.copies_depth) {
    aa::internal::OnCopyResource(&scene->cmd_list, {reinterpret_cast<uint64_t>(scene->depth.Get())}, {reinterpret_cast<uint64_t>(scene->depth_copy.Get())});
  }
  FrameOut out;
  refused_kind.store(in.refuse);
  {
    const std::unique_lock lock(runtime.mutex);
    if (in.ratio) runtime.applied_bounce_frame = runtime.frame;
    if (in.all || ((in.store || in.march) && core::internal::all_lights_wanted.load())) runtime.light_history.TakeIn(in.none_drawn ? in.lights : runtime.lights_last, runtime.light_history.BeginFrame(runtime.frame, true));
    if (in.traced) {
      core::internal::Trace(context, (in.copies_depth ? scene->depth_copy_srv : scene->depth_srv).Get(), scene->camera.Get());
      out.kinds.assign(bridge.shared->rt_light_kinds, bridge.shared->rt_light_kinds + bridge.shared->rt_light_count);
      if (bridge.light_data != nullptr) out.all.assign(mapping.begin(), mapping.begin() + bridge.shared->rt_light_total);
    }
    if (runtime.objects.light_constants) {
      context->CopyResource(scene->constants_read.Get(), runtime.objects.light_constants.Get());
    }
    if (runtime.objects.light_table_buffer) {
      D3D11_BUFFER_DESC desc = {};
      runtime.objects.light_table_buffer->GetDesc(&desc);
      desc.Usage = D3D11_USAGE_STAGING;
      desc.BindFlags = 0;
      desc.MiscFlags = 0;
      desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
      ComPtr<ID3D11Buffer> table_read;
      if (SUCCEEDED(scene->device->CreateBuffer(&desc, nullptr, &table_read))) {
        context->CopyResource(table_read.Get(), runtime.objects.light_table_buffer.Get());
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
  for (uint32_t draw = 0; draw < in.sun_draws; ++draw) {
    RunLightDraw(scene, {.hash = SUN});
    if (draw + 1 < in.sun_draws) {
      host::OnSunEnd(&scene->cmd_list, UNLIT_SUN);
      out.lit_early = out.lit_early || composited();
    }
  }
  if (in.sun_draws != 0) {
    // The next command, its own bindings in place: the sun draws' end comes before it.
    const D3D11_VIEWPORT own = {0.f, 0.f, 7.f, 5.f, 0.f, 1.f};
    ID3D11ShaderResourceView* const read = scene->channels[2].Get();
    context->OMSetRenderTargets(1, scene->target.GetAddressOf(), nullptr);
    context->RSSetViewports(1, &own);
    context->PSSetShaderResources(0, 1, &read);
    twattila::light_bounce::internal::RunEndEvent<bool (*)(reshade::api::command_list*, int)>::On(&scene->cmd_list, 0);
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
    std::atomic_ref(bridge.shared->rt_volume_frame).store((in.answered < 0) ? 0u : static_cast<uint32_t>(runtime.frame) - static_cast<uint32_t>(in.answered));
    context->PSSetSamplers(11, 1, scene->game_sampler.GetAddressOf());
    const auto bound = [&] {
      std::array<ComPtr<ID3D11ShaderResourceView>, 3> views;
      ComPtr<ID3D11Buffer> camera;
      ComPtr<ID3D11SamplerState> sampler;
      for (UINT slot = 0; slot < views.size(); ++slot) context->PSGetShaderResources(43 + slot, 1, &views[slot]);
      context->PSGetConstantBuffers(10, 1, &camera);
      context->PSGetSamplers(11, 1, &sampler);
      return std::array<const void*, 5>{views[0].Get(), views[1].Get(), views[2].Get(), camera.Get(), sampler.Get()};
    };
    const auto drawn = core::OnSmokeLightDraw(smoke);
    out.store_bound = bound();
    if (drawn.post_callback != nullptr) drawn.post_callback(smoke, drawn.post_data);
    out.store_after = bound();
  }
  context->ClearState();
  refused_kind.store(0);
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
    state.composite_frame = di::NO_FRAME;
    state.composited_frame = di::NO_FRAME;
  }
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.lights_last.clear();
    runtime.lights_drawn.clear();
    runtime.di_frame = UINT64_MAX;
    runtime.lights_back_frame = UINT64_MAX;
    runtime.trace_depth.Reset();
    runtime.applied_bounce_frame = UINT64_MAX;
    runtime.frame += 10;
  }
  bridge.failed = false;
  bridge.pending = false;
  bridge.reconstructing = true;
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
// A frame that asked and got its DI light.
static bool Lit(const FrameOut& frame) {
  const Request* scene_request = Asked(frame, 1);
  const Request* di_request = Asked(frame, 4);
  const auto now = static_cast<uint32_t>(core::internal::runtime.frame);
  return frame.words == 2u && frame.lights == LIGHTS && Kinds(frame, 1) == 1 && Kinds(frame, 4) == 1 && scene_request->di_flags == bridge_api::RT_DI_LIGHTS
         && di_request->di_flags == bridge_api::RT_DI_LIGHTS && di_request->frame == now && di_request->width == WIDTH && di_request->height == HEIGHT
         && frame.composited && AllBound(frame);
}
// A frame that did not ask: the lights traced as without the row.
static bool Plain(const FrameOut& frame, uint32_t words = 0) {
  return frame.words == words && Asked(frame, 1) != nullptr && Asked(frame, 1)->di_flags == 0u && Kinds(frame, 4) == 0 && !frame.composited && AllBound(frame);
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
      ok = ok && cut.kinds.size() == within && ((asked->rt_flags & bridge_api::RT_LOCAL_LIGHTS) != 0u) == (within != 0u);
      ok = ok && cut.smoke_lights && cut.smoke_count == lights.size() && cut.smoke_glow == 1.7f;
      // By brightness over distance squared: 1 at 3 m, 90 at 50 m, 2 at 40 m.
      ok = ok && cut.smoke_list[0][0] == ((within != 0u) ? 3.f : 50.f) && cut.smoke_list[1][0] == ((within != 0u) ? 50.f : 40.f);
      ok = ok && cut.smoke_colours[0] == std::array<float, 4>{(within != 0u) ? 1.f : 90.f, 1.f, 1.f, 0.f}
           && cut.smoke_colours[1] == std::array<float, 4>{(within != 0u) ? 90.f : 2.f, 1.f, 1.f, 0.f};
      ok = ok && ((asked->di_flags & bridge_api::RT_DI_LIGHT_VOLUME_SMOKE) != 0u) == store;
      if (store) ok = ok && asked->list_flags == bridge_api::RT_LIST_SMOKE && cut.all.size() == lights.size();
      scene->settings.light_range = 0.f;
      RunFrame(scene, {.lights = lights, .store = store});
      const FrameOut whole = RunFrame(scene, {.lights = lights, .store = store});
      ok = ok && whole.lights == lights.size() && whole.smoke_count == whole.lights && whole.smoke_list == whole.list;
    }
  }
  // No room for the whole list (its mapping): the store would lack the torches past the row, so it is not asked and b9 has the brightest.
  scene->settings.light_range = 10.f;
  RunFrame(scene, {.lights = past, .all_mapped = false, .store = true});
  const FrameOut unmapped = RunFrame(scene, {.lights = past, .all_mapped = false, .store = true});
  ok = ok && Asked(unmapped, 1) != nullptr && (Asked(unmapped, 1)->di_flags & bridge_api::RT_DI_LIGHT_VOLUME_SMOKE) == 0u;
  ok = ok && unmapped.smoke_lights && unmapped.smoke_count == past.size() && unmapped.smoke_glow == 1.7f;
  scene->settings.light_range = 0.f;
  // No torch drawn, the list still holds two: the store goes on, b9 brings its strength alone.
  RunFrame(scene, {.lights = past, .none_drawn = true, .store = true});
  const FrameOut away = RunFrame(scene, {.lights = past, .none_drawn = true, .store = true});
  const Request* asked = Asked(away, 1);
  if (asked == nullptr) return false;
  ok = ok && (asked->di_flags & bridge_api::RT_DI_LIGHT_VOLUME_SMOKE) != 0u && (asked->rt_flags & bridge_api::RT_LOCAL_LIGHTS) == 0u;
  ok = ok && away.all.size() == past.size() && away.smoke_lights && away.smoke_count == 0u && away.smoke_glow == 1.7f;
  // The last one gone from the list too.
  const FrameOut gone = RunFrame(scene, {.none_drawn = true, .store = true});
  asked = Asked(gone, 1);
  if (asked == nullptr) return false;
  ok = ok && (asked->di_flags & bridge_api::RT_DI_LIGHT_VOLUME_SMOKE) != 0u && gone.all.empty() && gone.smoke_lights && gone.smoke_count == 0u && gone.smoke_glow == 1.7f;
  bridge.rt_volume_light[0] = {};
  bridge.options.volume_cells = {};
  return ok;
}

// The smoke's own draw (OnSmokeLightDraw) around a switch and a lost helper device. It has this frame's set of the store, the camera it
// was made with and our sampler only where this frame's trace asked for the store and one of the helper's last RT_VOLUME_ANSWER_FRAMES
// answers stands, and gives all of it back. Else b9's torches alone light it: before the first answer, after a lost device (the new
// scene has answered nothing), at Simple, at Real with the set's arrays still there, and at Game's Look before the set has them.
static bool SmokeDraw(Scene* scene) {
  auto& bridge = bridge_api::bridge;
  const auto& objects = core::internal::runtime.objects;
  constexpr uint32_t QUALITY = bridge_api::RT_VOLUME_HIGH;
  constexpr int LAST = bridge_api::RT_VOLUME_ANSWER_FRAMES;
  struct Step {
    bool row;       // Smoke Light at High, else Simple
    bool real;      // Torch Light
    bool arrays;    // the set has them
    int answered;   // the helper's last answer, frames ago
    bool store;     // the draw has the store
  };
  static constexpr std::array<Step, 13> STEPS = {{
      {true, false, true, -1, false},
      {true, false, true, 3, true},
      {true, false, true, 3, true},  // the other set
      {true, false, true, LAST, true},
      {true, false, true, LAST + 1, false},
      {true, false, true, -1, false},  // the device lost: a new scene
      {true, false, true, 1, true},
      {false, false, true, 1, false},
      {true, false, true, 1, true},
      {true, true, true, 1, false},    // to Real, the set not made again yet
      {true, false, false, 1, false},  // back to Game's Look, the arrays not made yet
      {true, false, true, -1, false},
      {true, false, true, 0, true},
  }};
  const std::array<const void*, 5> none = {nullptr, nullptr, nullptr, nullptr, scene->game_sampler.Get()};
  const auto make = [&](bool made) {
    bridge.options.volume_cells = made ? bridge_api::VolumeCells(QUALITY, WIDTH, HEIGHT) : std::array<uint32_t, 3>{};
    for (size_t set = 0; set < 2; ++set) {
      bridge.rt_volume_light[set] = made ? MakeTexture(scene->device.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT) : bridge_api::Texture{};
      bridge.rt_volume_age[set] = made ? MakeTexture(scene->device.Get(), DXGI_FORMAT_R8_UNORM) : bridge_api::Texture{};
      bridge.rt_volume_all[set] = made ? MakeTexture(scene->device.Get(), DXGI_FORMAT_R16_FLOAT) : bridge_api::Texture{};
      bridge.rt_volume_torches[set] = made ? MakeTexture(scene->device.Get(), DXGI_FORMAT_R32G32B32A32_UINT) : bridge_api::Texture{};
    }
  };
  scene->settings.torch_di = false;
  RunFrame(scene, {.store = true});  // its torches are the next frame's
  bool ok = true;
  for (const Step& step : STEPS) {
    make(step.arrays);
    scene->settings.smoke_light = step.row ? QUALITY : 0u;
    const FrameOut frame = RunFrame(scene, {.real = step.real, .store = true, .answered = step.answered});
    const Request* asked = Asked(frame, 1);
    const size_t set = core::internal::runtime.frame & 1u;
    const std::array<const void*, 5> store = {bridge.rt_volume_light[set].srv.Get(), bridge.rt_volume_torches[set].srv.Get(), bridge.rt_volume_all[set].srv.Get(),
                                              objects.smoke_light_constants.Get(), objects.linear_clamp.Get()};
    ok = ok && asked != nullptr && ((asked->di_flags & bridge_api::RT_DI_LIGHT_VOLUME_SMOKE) != 0u) == (step.row && !step.real && step.arrays);
    ok = ok && frame.store_bound == (step.store ? store : none) && frame.store_after == none;
    ok = ok && frame.smoke_lights && frame.smoke_count == LIGHTS;
  }
  make(false);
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
  for (const auto& light : core::POINT_SHADOW_LIGHT_SHADERS) hashes.push_back(light.hash);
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

// Torch and Fire Light from Path Tracing gives way to the row, but only with Ray Reconstruction (designs d_s8_1205.md [K M7]).
static bool Mapping(Scene* /*scene*/) {
  const auto in_bounce = [](float torch_di, float ray_reconstruction) {
    core::Sliders sliders;
    sliders.lights_in_bounce = 1.f;
    sliders.torch_di = torch_di;
    twattila::feature_settings::AaSliders aa_sliders;
    aa_sliders.method = 5.f;
    aa_sliders.ray_reconstruction = ray_reconstruction;
    return core::SettingsOf(sliders, aa_sliders, 1.f).lights_in_bounce;
  };
  return !in_bounce(1.f, 1.f) && in_bounce(1.f, 0.f) && in_bounce(0.f, 1.f);
}

// Torch and Fire Lights "All": b9's bit 4, the place table with every torch at t60 for each light draw alone; the bit only with the
// list's mapping, none of it in a frame whose light request is refused.
static bool WholeList(Scene* scene) {
  {
    // A new buffer gets the whole table, whatever its maker held.
    auto& runtime = core::internal::runtime;
    const std::unique_lock lock(runtime.mutex);
    runtime.objects.light_table_srv.Reset();
    runtime.objects.light_table_buffer.Reset();
  }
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
            && whole.table.size() > 4 && whole.table[1] == LIGHTS && whole.table[0] % 4 == 0 && (whole.table[0] / 4) + (LIGHTS * 4) <= whole.table.size();
  for (uint32_t light = 0; ok && light < LIGHTS; ++light) {
    const uint32_t* torch = whole.table.data() + (whole.table[0] / 4) + (size_t{light} * 4);
    ok = std::bit_cast<float>(torch[0]) == static_cast<float>(light) && std::bit_cast<float>(torch[1]) == height && torch[2] == 0u && std::bit_cast<float>(torch[3]) == 4.f;
  }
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
    bounce::runtime.light_seen = nullptr;
    const bool lit = Lit(RunFrame(scene, in));
    ComPtr<ID3D11Resource> target;
    scene->target->GetResource(&target);
    return std::pair{lit, bounce::runtime.light_seen == static_cast<ID3D11Texture2D*>(target.Get()) && bounce::runtime.light_device == scene->device};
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
  std::vector<core::LocalLight> torches;
  for (uint32_t light = 0; light < LIGHTS; ++light) {
    torches.push_back({.light = {static_cast<float>(light), 0.f, 0.f, 4.f}, .colour = {2.f, 3.f, 4.f, 0.f},
                       .falloff = ((light % 2) != 0) ? bridge_api::RT_LIGHT_LINEAR : bridge_api::RT_LIGHT_SMOOTH});
  }
  uint32_t states = 0;
  std::array<uint32_t, 6> wrong = {};  // by rule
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
                 && std::ranges::all_of(frame.seen, [&](const Seen& seen) { return ((seen.words & REAL) != 0u) == real; });
    if (in.traced && !in.none_drawn) {
      forms = forms && frame.kinds.size() == LIGHTS && frame.kinds[0] % 8 != frame.kinds[1] % 8 && frame.colour[1] == 3.f * brightness
              && frame.colour[3] == static_cast<float>(frame.kinds[0] & 1u);
    }
    if (in.traced && listed) forms = forms && frame.all.size() == LIGHTS;
    wrong[1] += forms ? 0 : 1;
    // Rule 2: no draw of a real frame without b9 and its brightness; the mask only from a trace whose light came.
    const bool di_answered = answered && refuse != 4u;
    const bool masked = real ? (di_answered && (listed || !in.none_drawn)) : std::ranges::any_of(frame.seen, &Seen::mask);
    const bool bound = std::ranges::all_of(frame.seen, [&](const Seen& seen) {
      return !real || (seen.words != 0u && seen.brightness == 2.f && seen.mask == masked && !seen.mask_after);
    });
    wrong[2] += (bound && !frame.seen.empty()) ? 0 : 1;
    // Rule 5: with the list a real frame asks and is lit without a torch in the view, and with a low-detail one.
    const bool asks = real && in.traced && (listed || !in.none_drawn);
    const Request* scene_request = Asked(frame, 1);
    bool lit = Kinds(frame, 4) == ((asks && answered) ? 1u : 0u) && frame.composited == (asks && di_answered) && frame.bindings_back;
    if (asks) lit = lit && scene_request != nullptr && (scene_request->di_flags & bridge_api::RT_DI_LIGHTS) != 0u;
    if (real) wrong[5] += lit ? 0 : 1;
    if (tw_host_mutant == 0 && (!forms || !bound || (real && !lit))) {
      std::printf("  state real %d RR %d, no torch %d, list %d, low detail %d, refused %u, traced %d: forms %d, bound %d, lit %d (kinds %zu, all %zu, words %x, mask %d, bindings %d)\n",
                  in.real, in.reconstructing, in.none_drawn, in.all_mapped, lowdef, refuse, in.traced, forms, bound, lit, frame.kinds.size(), frame.all.size(),
                  frame.seen.empty() ? 0u : frame.seen[0].words, !frame.seen.empty() && frame.seen[0].mask, frame.bindings_back);
    }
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
  // Rule 0: Real brings the whole list, only where the helper lights the torches; its rows' counts stay.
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
  const std::tuple on = {true, true, 0.f, 32u};
  const std::tuple off = {false, false, 30.f, 32u};
  wrong[0] += (settings_of(0.f, 1.f, 1.f, 0.f) == on && settings_of(1.f, 1.f, 1.f, 0.f) == off && settings_of(0.f, 0.f, 1.f, 0.f) == off
               && settings_of(0.f, 1.f, 0.f, 0.f) == off && settings_of(0.f, 1.f, 1.f, 1.f) == off)
                  ? 0
                  : 1;
  Restart(scene);
  if (tw_host_mutant == 0) {
    std::printf("  real torches: %u states; wrong by rule 0: %u, 1: %u, 2: %u, 4: %u, 5: %u\n", states, wrong[0], wrong[1], wrong[2], wrong[4], wrong[5]);
  }
  return states == 192 && std::ranges::all_of(wrong, [](uint32_t count) { return count == 0; });
}

// Light draws the game's own predicate skips: the clears and the pack run all the same (the torches are dark in the game's shaders
// already), and the game has its predicate back.
static bool UnderPredicate(Scene* scene) {
  auto* context = scene->context.Get();
  const auto& bridge = bridge_api::bridge;
  constexpr D3D11_QUERY_DESC DESC = {D3D11_QUERY_OCCLUSION_PREDICATE, 0};
  ComPtr<ID3D11Predicate> nothing_drawn;
  if (FAILED(scene->device->CreatePredicate(&DESC, &nothing_drawn))) return false;
  context->Begin(nothing_drawn.Get());
  context->End(nothing_drawn.Get());
  constexpr std::array<FLOAT, 4> OLD_LIGHT = {5.f, 5.f, 5.f, 5.f};
  constexpr std::array<FLOAT, 4> SKIPPED_LIGHT = {7.f, 7.f, 7.f, 7.f};
  constexpr std::array<UINT, 4> OLD_SURFACE = {171u, 171u, 171u, 171u};
  const auto first_word = [&](ID3D11Texture2D* source) {
    D3D11_TEXTURE2D_DESC desc = {};
    source->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> read;
    uint32_t word = 0u;
    if (FAILED(scene->device->CreateTexture2D(&desc, nullptr, &read))) return word;
    context->CopyResource(read.Get(), source);
    if (D3D11_MAPPED_SUBRESOURCE mapped = {}; SUCCEEDED(context->Map(read.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
      std::memcpy(&word, mapped.pData, sizeof(word));
      context->Unmap(read.Get(), 0);
    }
    return word;
  };
  RunFrame(scene, {});
  context->ClearUnorderedAccessViewFloat(bridge.rt_di_light[0].uav.Get(), OLD_LIGHT.data());
  context->ClearUnorderedAccessViewUint(bridge.rt_light_surface.uav.Get(), OLD_SURFACE.data());
  const uint32_t old_light = first_word(bridge.rt_di_light[0].texture.Get());
  // This predicate does skip.
  context->SetPredication(nothing_drawn.Get(), FALSE);
  context->ClearUnorderedAccessViewFloat(bridge.rt_di_light[0].uav.Get(), SKIPPED_LIGHT.data());
  context->SetPredication(nullptr, FALSE);
  const bool skips = old_light != 0u && first_word(bridge.rt_di_light[0].texture.Get()) == old_light;
  const FrameOut frame = RunFrame(scene, {.predicate = nothing_drawn.Get()});
  return skips && frame.composited && frame.predicate_back && first_word(bridge.rt_di_light[0].texture.Get()) == 0u
         && first_word(bridge.rt_light_surface.texture.Get()) != OLD_SURFACE[0];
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
  RunFrame(scene, {.lights = torches, .none_drawn = true, .march = true});
  const FrameOut away = RunFrame(scene, {.lights = torches, .none_drawn = true, .march = true});
  ok = ok && Asked(away, 1) != nullptr && (Asked(away, 1)->rt_flags & bridge_api::RT_LOCAL_LIGHTS) == 0u && away.all.size() == torches.size();
  ok = ok && away.smoke_lights && away.smoke_count == 0u && away.smoke_glow == 1.7f;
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

static constexpr std::array<Gate, 26> GATES = {{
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
    {"the fog march keeps every torch", MarchKeepsTorches},
    {"Fog Light moved in a running battle", MarchRowMoves},
    {"the older fog pass has the torches past the range row", OldFogKeepsFarTorches},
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
                            .volume_quality = shared->rt_volume_quality, .air_lights = shared->rt_air_light_count});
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
    // The add-on's end: no callback and no object of ours left; with the callbacks or the objects left, this fails.
    Restart(&scene);
    RunFrame(&scene, {});
    const auto left = [&] {
      const void* const ours = &action::internal::CALLBACK_IDENTITY<std::remove_cvref_t<decltype(host::OnLightDraw)>>;
      size_t callbacks = 0;
      for (const uint32_t hash : {SLM, SKIN, LOWDEF, core::POINT_SHADOW_LIGHT_SHADERS.back().hash}) {
        action::internal::shared.data->callback_registrations_by_shader_hash.if_contains(hash, [&](const auto& entry) {
          callbacks += static_cast<size_t>(std::ranges::count(entry.second, ours, &action::internal::CallbackRegistration::callback));
        });
      }
      return std::pair{callbacks, host::internal::state.objects.device != nullptr};
    };
    const auto before = left();
    host::Uninstall();
    const auto after = left();
    const bool ok = before.first == 8 && before.second && after.first == 0 && !after.second;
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
