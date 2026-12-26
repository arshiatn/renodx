// The add-on half of Path-Traced (ReSTIR PT) (R-2411): the real rt_core.hpp / rt_scene.hpp on a D3D11 device, a stand-in
// helper on this process's own thread recording each request's words.
// T1 The trace request's rt_di_flags over torches asked x the mode x a camera cut.
// T2 SettingsOf in the mode over the rows it takes over: each field as the row's own "sent" value; off (the place, Ray
//    Reconstruction, the sky's light or a helper without it): every field as without the place.
// T3 The Light Bounce's words from a battle's first frame on: the mode from the first, its sky from the second with the frame
//    before shown once more, kept over a refused trace, the game's cube with it always; never the mode without the same
//    frame's trace, nor with Ray Reconstruction not running; and back after a gap. Left after 200 frames: the 150 frames
//    without the paths' sky unless they were before it; frames without Ray Reconstruction inside it keep the game's cube.
// T4 A camera jump is in that frame's trace word at both places a trace starts (the ambient occlusion pass, the sun draw),
//    once; none in steady frames; with the mode and the torch light off the camera is noted there too (SHaRC's cache starts again).
// T5 What the page's line reads: getting ready, running, path tracing without it, not asked; and the log's one line once its
//    time to get ready is over. SHaRC's cache asked where something reads it: not by ReSTIR PT without the reflections.
// T6 Every move between the Global Illumination slider's places, after every ambient occlusion method: the place asked for,
//    path-traced AO with ReSTIR PT, its key 0 elsewhere; another AO method falls back to ReSTIR GI; a game without the place.
// T7 The page in the mode: the rows it takes over greyed, those it never reads hidden, its own three shown; at ReSTIR GI, and in
//    ReSTIR PT without Ray Reconstruction or with a helper that has none, as without the place.
// T8 ReSTIR GI's reuse check (Balanced ReSTIR Light): each of its three values in the bounce's own word; the RT/PT button
//    takes Ray Traced, the other two buttons the row's Basic.
// T9 River Mirror in Rays: the trace's scene flag at its second value alone, the row (the game's 15 % by default) only with a
//    helper that reads it.
// T10 The ray-traced ambient occlusion's NVIDIA Reach and Range rows: over the denoiser x Ray Reconstruction x Rate x Faster AO x
//    Reach, each clickable exactly where the helper reads it (rt_d3d12.hpp `ao_nrd_range`), one of the two always.
// T11 The Light Bounce's samples shared (ReSTIR GI): never while Ray Reconstruction denoises them, turned with it in one frame, but
//    in ReSTIR PT and for the rows that read the samples; T8 looks at the page's rows of it. Own Sky Rays asked by their row: in
//    Attila 64 with the samples shared alone (NVIDIA's paths keep their sky), in the other games always.
// T15 The torches NRD cleans with ReSTIR PT's light: every kind of frame, and the last torch's leaving, asked once without one.
// Built twice (run.ps1): without RENODX_TW_TRACED_GI_FORM as the other games, with it as Attila 64.
// T12 (Attila 64) NVIDIA's forms as defaults: a first start, the RT/PT button and Reset; the button's word to the helper, printed.
// T13 (Attila 64) A ReShade.ini of an older version through addon.cpp's own chain of revisions (run.ps1 cuts it out of the file): what still
//    stands at an old default goes, what was chosen stays, once.
// T14 (the other games) Every ray tracing row's default and start value and the RT/PT preset's values: as before Attila 64's change
//    (other_games_defaults.hpp).
// Each edited line (run.ps1's mutants) has to fail its own gate.
#define ImTextureID ImU64  // as the add-ons, before ReShade's header: ImGui through its function table

#include <windows.h>
#include <d3d11_4.h>
#include <wrl/client.h>
#include <deps/imgui/imgui.h>
#include <include/reshade.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/rt_scene.hpp"
#include "src/games/twattila/graphics_page.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"
#include "other_games_defaults.hpp"

using Microsoft::WRL::ComPtr;
namespace core = twattila::rt_scene;
namespace aa = twattila::anti_aliasing;
namespace bridge_api = twattila::dlaa_bridge;
namespace history = twattila::frame_history;
namespace page = twattila::graphics_page;
namespace action = renodx::utils::command_action;
using Draw = action::CommandContext<action::DrawArguments>;

#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (false)
#define EXPECT(x) do { if (!(x)) { if (tw_unified_mutant == 0) std::printf("  line %d: %s\n", __LINE__, #x); return false; } } while (false)

#if defined(RENODX_TW_TRACED_GI_FORM)
static constexpr bool ATTILA64 = true;
#else
static constexpr bool ATTILA64 = false;
#endif

static std::map<std::pair<std::string, std::string>, std::string> config;  // ReShade.ini: section and key
static std::atomic_int late_lines = 0;  // the log's lines that ReSTIR PT did not come

extern "C" __declspec(dllexport) const char* const NAME = "ReSTIR PT request test";
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char* text) {
  late_lines += (std::string_view(text).find("path tracing goes on without it") != std::string_view::npos ? 1 : 0);
}
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char* section, const char* key, char* value, size_t* size) {
  const auto found = config.find({section, key});
  if (found == config.end()) return false;
  if (value == nullptr) {
    *size = found->second.size();
    return true;
  }
  if (found->second.size() >= *size) return false;
  *size = found->second.copy(value, found->second.size());
  value[*size] = '\0';
  return true;
}
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char* section, const char* key, const char* value) {
  if (value == nullptr) {
    config.erase({section, key});
  } else {
    config[{section, key}] = value;
  }
}
__declspec(dllexport) void ReShadeRegisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeRegisterEventForAddon(void*, reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEventForAddon(void*, reshade::addon_event, void*) {}
}

constexpr UINT WIDTH = 128;
constexpr UINT HEIGHT = 64;
constexpr uint32_t MODE = bridge_api::RT_DI_UNIFIED | bridge_api::RT_DI_UNIFIED_RR;
constexpr uint32_t SKY = bridge_api::RT_PATH_AMBIENT | bridge_api::RT_PATH_KEPT_CUBE;

struct Words {
  uint32_t kind = 0;
  uint32_t flags = 0;
  uint32_t di = 0;
  uint32_t paths = 0;
  uint32_t restir = 0;
  uint32_t scene = 0;
  float strength = 0.f;
};
static std::mutex words_mutex;
static std::vector<Words> asked;
static std::atomic_uint32_t refused_kind = 0;  // rt_request it answers without a result (0: none)
static std::atomic_bool paths_run = false;     // its Light Bounce answers that ReSTIR PT ran
static std::atomic_bool no_room = false;       // its Light Bounce answers that the card has too little free memory for it
static std::atomic_bool paused = false;        // every answer of its: off until the game restarts
static bool torches = false;                   // the light draws' verdict (Host::torch_di_ask)
static bool torches_refused = false;           // it refuses them all the same (a low-detail draw)

struct Scene {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  mock::Device game_device;
  mock::CommandList cmd_list;
  ComPtr<ID3D11ShaderResourceView> depth;
  ComPtr<ID3D11Buffer> camera;
  ComPtr<ID3D11Texture2D> prepared;
  ComPtr<ID3D11Texture2D> traced;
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

// The next frame: its settings, the main camera's upload `metres` along x.
static void Present(Scene* scene, float metres = 0.f) {
  twattila::camera_cut::frame_cut.store(false);
  {
    const std::unique_lock lock(aa::internal::runtime.mutex);
    auto& runtime = aa::internal::runtime;
    ++runtime.frame;
    aa::internal::Camera camera;
    for (size_t axis = 0; axis < 4; ++axis) {
      for (auto* matrix : {&camera.view_projection, &camera.inverse_view_projection, &camera.projection, &camera.inverse_projection}) (*matrix)[axis * 5] = 1.f;
    }
    camera.position = {metres, 0.f, 0.f};
    camera.valid = true;
    runtime.uploads.clear();
    runtime.uploads.push_back({.buffer = scene->camera.Get(), .held = scene->camera, .frame = runtime.frame, .camera = camera});
  }
  if (torches) core::AddLocalLight({.light = {1.f, 0.f, 0.f, 4.f}, .colour = {1.f, 1.f, 1.f, 0.f}});
  core::Update(scene->settings);
  const std::unique_lock lock(words_mutex);
  asked.clear();
}

static std::optional<Words> Asked(uint32_t kind) {
  const std::unique_lock lock(words_mutex);
  for (const Words& words : asked) {
    if (words.kind == kind) return words;
  }
  return std::nullopt;
}

enum class Place : uint8_t { AMBIENT_OCCLUSION, SUN };
static void TraceAt(Scene* scene, Place place) {
  auto* context = scene->context.Get();
  const D3D11_VIEWPORT viewport = {0.f, 0.f, static_cast<float>(WIDTH), static_cast<float>(HEIGHT), 0.f, 1.f};
  context->RSSetViewports(1, &viewport);
  Draw draw = {.cmd_list = &scene->cmd_list, .arguments = {.vertex_count = 3, .instance_count = 1}};
  if (place == Place::AMBIENT_OCCLUSION) {
    context->PSSetShaderResources(twattila::ao_pass::internal::DEPTH_SLOT, 1, scene->depth.GetAddressOf());
    context->PSSetConstantBuffers(twattila::ao_pass::internal::CAMERA_SLOT, 1, scene->camera.GetAddressOf());
    core::OnAmbientOcclusionDraw.template operator()<int>(draw);
  } else {
    static const twattila::light_bounce::SunDraw SUN_DRAW = {.camera_slot = 5};
    context->PSSetShaderResources(SUN_DRAW.gbuffer_slot + 3, 1, scene->depth.GetAddressOf());
    context->PSSetConstantBuffers(SUN_DRAW.camera_slot, 1, scene->camera.GetAddressOf());
    draw.callback_data = &SUN_DRAW;
    core::OnSunDraw.template operator()<twattila::light_bounce::SunDraw>(draw);
  }
  context->ClearState();
}

// A battle's frames: the trace, the first sun draw's light, the Light Bounce. `stands`: the caller's history is of its last call.
struct Bounced {
  std::optional<Words> trace;
  std::optional<Words> bounce;
  bool held = false;
};
struct FrameIn {
  bool stands = true;
  uint32_t refuse = 0;
  bool reconstructing = true;
};
static Bounced BounceFrame(Scene* scene, const FrameIn& in) {
  Present(scene);
  bridge_api::bridge.reconstructing = in.reconstructing;
  refused_kind.store(in.refuse);
  TraceAt(scene, Place::AMBIENT_OCCLUSION);
  {
    const std::unique_lock lock(core::internal::runtime.mutex);
    core::internal::runtime.sun_frame = core::internal::runtime.frame;
  }
  Bounced out = {.held = in.stands};
  core::internal::TraceLightBounce(scene->context.Get(), scene->prepared.Get(), WIDTH, HEIGHT, 1, scene->traced.Get(), in.stands, &out.held);
  refused_kind.store(0);
  bridge_api::bridge.reconstructing = true;
  out.trace = Asked(1);
  out.bounce = Asked(2);
  return out;
}

// A battle's start with the mode on, everything before it forgotten.
static void Restart(Scene* scene) {
  auto& runtime = core::internal::runtime;
  auto& bridge = bridge_api::bridge;
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.lights_last.clear();
    runtime.lights_drawn.clear();
    runtime.path_frames = 0;
    runtime.path_ambient_on = false;
    runtime.bounced_frame = UINT64_MAX;
    runtime.applied_bounce_frame = UINT64_MAX;
    runtime.plain_resolves = UINT64_MAX;
    runtime.unified_ask_frame = UINT64_MAX;
    runtime.unified_ready_tick = 0;
    runtime.unified_late_logged = false;
    runtime.unified_runs = false;
    runtime.frame += 1000;
  }
  bridge.failed = false;
  bridge.pending = false;
  bridge.reconstructing = true;
  bridge.reconstruction_answered = true;
  bridge.shared->rt_di_ok = 0;
  paths_run.store(false);
  no_room.store(false);
  paused.store(false);
  torches = false;
  scene->settings = {.sun_shadows = true, .light_bounce = true, .path_tracing = true, .path_ambient = true, .local_lights = true, .torch_di = true,
                     .unified = true, .unified_quality = 2, .unified_range = 1};
  Present(scene);
}

static bool TraceWords(Scene* scene) {
  for (uint32_t input = 0; input < 8; ++input) {
    torches = (input & 1) != 0;
    scene->settings.unified = (input & 2) != 0;
    const bool cut = (input & 4) != 0;
    // The frames before: a camera at rest (a jump right after a jump is a fast camera, not a cut), the light draws' list.
    for (int frame = 0; frame < 10; ++frame) {
      Present(scene, 0.f);
      TraceAt(scene, Place::AMBIENT_OCCLUSION);
    }
    Present(scene, cut ? 5000.f : 0.f);
    TraceAt(scene, Place::AMBIENT_OCCLUSION);
    const uint32_t mode = (torches ? bridge_api::RT_DI_LIGHTS : 0u) | (scene->settings.unified ? MODE : 0u);
    const auto trace = Asked(1);
    EXPECT(trace.has_value());
    if (tw_unified_mutant == 0) std::printf("  torches %u, mode %u, cut %u: rt_di_flags 0x%X\n", input & 1, (input >> 1) & 1, input >> 2, trace->di);
    EXPECT(trace->di == (mode | (cut ? bridge_api::RT_DI_RESET : 0u)));
  }
  return true;
}

static bool Rows(Scene* /*scene*/) {
  twattila::feature_settings::AaSliders aa_sliders;
  aa_sliders.method = 5.f;
  aa_sliders.ray_reconstruction = 1.f;
  for (uint32_t set = 0; set < 1024; ++set) {
    const auto on = [&](uint32_t bit) { return ((set >> bit) & 1u) != 0u ? 1.f : 0.f; };
    core::Sliders sliders;
    sliders.sun_shadows = on(0);
    sliders.torch_di = on(1);
    sliders.lights_in_bounce = on(2);
    sliders.light_ratio = on(3);
    sliders.light_ratio_follow = on(3);
    sliders.path_short_range = on(4);
    sliders.reflections = 1.f;
    sliders.reflection_reuse = static_cast<float>((set >> 5) & 3u);
    if (sliders.reflection_reuse == 3.f) continue;
    sliders.light_bounce_resolution = on(7);
    sliders.path_kept_cube = on(8);
    sliders.path_torch_light = on(9);
    sliders.light_bounce = 2.f;
    sliders.path_ambient = 1.f;
    sliders.path_bounces = 1.f + on(6);
    sliders.unified_bounces = 1.f + static_cast<float>((set >> 2) % 3);
    sliders.unified_quality = static_cast<float>(set % 3);
    sliders.unified_range = static_cast<float>(set % 4);
    const auto map = [&] { return core::SettingsOf(sliders, aa_sliders, 1.f); };
    core::Settings want = map();
    EXPECT(!want.unified);
    // Off: as without the place, whatever keeps it from running.
    sliders.unified = 1.f;
    core::Settings plain = want;
    core::internal::unified_installed = false;
    const bool not_installed = (map() == plain);
    core::internal::unified_installed = true;
    EXPECT(not_installed);
    // Without Ray Reconstruction: off with the built-in denoisers, on with NRD.
    aa_sliders.ray_reconstruction = 0.f;
    EXPECT(map().unified);
    sliders.denoiser = 0.f;
    core::Settings without = map();
    sliders.unified = 0.f;
    EXPECT(without == map());
    sliders.denoiser = 1.f;
    aa_sliders.ray_reconstruction = 1.f;
    sliders.path_ambient = 0.f;
    plain = map();
    sliders.unified = 1.f;
    EXPECT(map() == plain);
    sliders.path_ambient = 1.f;
    // On: the rows it takes over, every other as set.
    want.unified = true;
    want.unified_quality = std::array{1u, 0u, 2u}[set % 3];
    want.unified_range = set % 4;
    want.path_bounces = 1u + ((set >> 2) % 3u);
    want.torch_di = true;
    want.local_lights = true;  // also where Shadows is not Ray-Traced
    want.lights_in_bounce = false;
    want.light_ratio = false;
    want.light_ratio_follow = false;
    want.path_short_range = false;
    want.reflection_reuse = false;
    want.reflection_own = sliders.reflection_reuse != 0.f;
    EXPECT(map() == want);
  }
  return true;
}

static bool BattleStart(Scene* scene) {
  constexpr uint32_t ASK = bridge_api::RT_RESTIR_UNIFIED | (2u << bridge_api::RT_RESTIR_UNIFIED_QUALITY_SHIFT) | (1u << bridge_api::RT_RESTIR_UNIFIED_RANGE_SHIFT);
  const auto mode = [](const Bounced& frame) { return frame.trace.has_value() && frame.trace->di == MODE && frame.bounce.has_value() && frame.bounce->restir == ASK; };
  const auto sky = [](const Bounced& frame) { return frame.bounce.has_value() ? (frame.bounce->paths & SKY) : 0u; };
  const Bounced first = BounceFrame(scene, {.stands = false});
  EXPECT(mode(first) && sky(first) == 0u && !first.held);
  const Bounced second = BounceFrame(scene, {});
  EXPECT(mode(second) && sky(second) == SKY && second.held);
  const Bounced third = BounceFrame(scene, {});
  EXPECT(mode(third) && sky(third) == SKY && !third.held);
  // A refused trace: no bounce asked; the next frame goes on with the sky.
  const Bounced refused = BounceFrame(scene, {.refuse = 1});
  EXPECT(refused.trace.has_value() && !refused.bounce.has_value());
  const Bounced after = BounceFrame(scene, {});
  EXPECT(mode(after) && sky(after) == SKY);
  // A refused bounce.
  BounceFrame(scene, {.refuse = 2});
  const Bounced again = BounceFrame(scene, {});
  EXPECT(mode(again) && sky(again) == SKY);
  // Ray Reconstruction not running: neither word asks the mode, nor starts its sky.
  const Bounced without = BounceFrame(scene, {.reconstructing = false});
  EXPECT(without.trace.has_value() && without.trace->di == 0u && without.bounce.has_value() && without.bounce->restir == 0u && sky(without) == 0u);
  // A trace asked without the mode (Ray Reconstruction back after it): the bounce does not ask it either.
  Present(scene);
  bridge_api::bridge.reconstructing = false;
  TraceAt(scene, Place::AMBIENT_OCCLUSION);
  bridge_api::bridge.reconstructing = true;
  bool held = true;
  core::internal::TraceLightBounce(scene->context.Get(), scene->prepared.Get(), WIDTH, HEIGHT, 1, scene->traced.Get(), true, &held);
  const auto late = Asked(2);
  EXPECT(late.has_value() && late->restir == 0u);
  // Forty frames without a bounce: the game's ambient light is back, so the sky waits until the frame before can be shown
  // again (HELD_AFTER_SKY_FRAMES), and never comes on top of it.
  for (int frame = 0; frame < 20; ++frame) BounceFrame(scene, {});
  EXPECT(core::internal::runtime.path_ambient_on);
  for (int frame = 0; frame < 40; ++frame) Present(scene);
  int waits = 0;
  Bounced back = BounceFrame(scene, {});
  for (; sky(back) == 0u && waits < 60; ++waits) {
    EXPECT(mode(back) && !back.held);
    back = BounceFrame(scene, {});
  }
  EXPECT(waits > 0 && waits <= static_cast<int>(core::internal::HELD_AFTER_SKY_FRAMES) + 1 && sky(back) == SKY && back.held);
  // The mode off: 150 frames as before, no cube.
  Restart(scene);
  scene->settings.unified = false;
  scene->settings.torch_di = false;
  for (uint32_t frame = 0; frame < core::internal::PATH_AMBIENT_FRAMES; ++frame) {
    const Bounced plain = BounceFrame(scene, {.stands = frame != 0});
    EXPECT(plain.trace->di == 0u && plain.bounce->restir == 0u && sky(plain) == 0u);
  }
  EXPECT(sky(BounceFrame(scene, {})) == bridge_api::RT_PATH_AMBIENT);
  return true;
}

static bool ModeLeft(Scene* scene) {
  const auto sky = [](const Bounced& frame) { return frame.bounce.has_value() ? (frame.bounce->paths & SKY) : 0u; };
  constexpr int IN_THE_MODE = 200;
  // From a battle's first frame in the mode: its first frame alone had the game's ambient light on screen.
  for (int frame = 0; frame < IN_THE_MODE; ++frame) BounceFrame(scene, {.stands = frame != 0});
  EXPECT(sky(BounceFrame(scene, {})) == SKY);
  scene->settings.unified = false;
  scene->settings.torch_di = false;
  for (uint32_t frame = 2; frame < core::internal::PATH_AMBIENT_FRAMES; ++frame) EXPECT(sky(BounceFrame(scene, {})) == 0u);
  EXPECT(sky(BounceFrame(scene, {})) == bridge_api::RT_PATH_AMBIENT);
  // Learned before the mode: three frames without Ray Reconstruction in it keep the sky with the game's cube, and it goes on
  // without the cube once the mode is off.
  scene->settings.unified = true;
  for (int frame = 0; frame < IN_THE_MODE; ++frame) EXPECT(sky(BounceFrame(scene, {})) == SKY);
  for (int frame = 0; frame < 3; ++frame) {
    const Bounced without = BounceFrame(scene, {.reconstructing = false});
    EXPECT(without.bounce.has_value() && without.bounce->restir == 0u && sky(without) == SKY);
  }
  EXPECT(sky(BounceFrame(scene, {})) == SKY);
  scene->settings.unified = false;
  EXPECT(sky(BounceFrame(scene, {})) == bridge_api::RT_PATH_AMBIENT);
  return true;
}

static bool CameraCuts(Scene* scene, Place place) {
  const auto reset = [&](float metres) {
    Present(scene, metres);
    TraceAt(scene, place);
    const auto trace = Asked(1);
    return trace.has_value() && (trace->di & bridge_api::RT_DI_RESET) != 0u;
  };
  reset(0.f);
  for (int frame = 0; frame < 600; ++frame) EXPECT(!reset(0.f));
  EXPECT(reset(5000.f));
  EXPECT(!reset(5000.f));
  // A cut whose trace was refused goes with the next one, once.
  for (int frame = 0; frame < 10; ++frame) EXPECT(!reset(5000.f));
  refused_kind.store(1);
  const bool asked_refused = reset(0.f);
  refused_kind.store(0);
  EXPECT(asked_refused);
  EXPECT(reset(0.f));
  EXPECT(!reset(0.f));
  // The mode and the torch light off: the camera noted there all the same.
  scene->settings.unified = false;
  scene->settings.torch_di = false;
  Present(scene, 0.f);
  const auto noted = [] {
    const std::shared_lock lock(aa::internal::runtime.mutex);
    return aa::internal::runtime.camera_frame == aa::internal::runtime.frame;
  };
  TraceAt(scene, place);
  EXPECT(Asked(1).has_value() && noted());
  scene->settings.torch_di = true;
  Present(scene, 0.f);
  TraceAt(scene, place);
  return noted();
}
static bool CutAtAmbientOcclusion(Scene* scene) { return CameraCuts(scene, Place::AMBIENT_OCCLUSION); }
static bool CutAtSun(Scene* scene) { return CameraCuts(scene, Place::SUN); }

static bool State(Scene* scene) {
  using enum core::UnifiedState;
  EXPECT(core::UnifiedStateNow() == NOT_ASKED);
  BounceFrame(scene, {.stands = false});
  BounceFrame(scene, {});
  EXPECT(core::UnifiedStateNow() == GETTING_READY);
  scene->settings.sharc = true;
  const auto cache_asked = [&] {
    const Bounced frame = BounceFrame(scene, {});
    return frame.bounce.has_value() && (frame.bounce->paths & bridge_api::RT_PATH_SHARC) != 0u;
  };
  EXPECT(cache_asked());
  paths_run.store(true);
  BounceFrame(scene, {});  // its bounce runs ReSTIR PT, which the next frame reads
  BounceFrame(scene, {});
  EXPECT(core::UnifiedStateNow() == RUNS);
  const bool for_nobody = cache_asked();
  scene->settings.reflections = true;
  const bool for_reflections = cache_asked();
  scene->settings.reflections = false;
  scene->settings.sharc = false;
  EXPECT(!for_nobody && for_reflections);
  paths_run.store(false);
  BounceFrame(scene, {});
  BounceFrame(scene, {});
  EXPECT(core::UnifiedStateNow() == FALLS_BACK);
  // Too little free video memory: said as long as the helper answers it, and gone with it.
  no_room.store(true);
  BounceFrame(scene, {});
  BounceFrame(scene, {});
  const core::UnifiedState refused = core::UnifiedStateNow();
  no_room.store(false);
  EXPECT(refused == NO_ROOM);
  // After a GPU reset it stays off: said at once, not as getting ready.
  {
    const std::unique_lock lock(core::internal::runtime.mutex);
    core::internal::runtime.unified_ready_tick = GetTickCount64() + 60000;
  }
  paused.store(true);
  BounceFrame(scene, {});
  BounceFrame(scene, {});
  const core::UnifiedState after_reset = core::UnifiedStateNow();
  paused.store(false);
  {
    const std::unique_lock lock(core::internal::runtime.mutex);
    core::internal::runtime.unified_ready_tick = GetTickCount64();
  }
  EXPECT(after_reset == PAUSED);
  BounceFrame(scene, {});
  BounceFrame(scene, {});
  EXPECT(core::UnifiedStateNow() == FALLS_BACK);
  BounceFrame(scene, {.reconstructing = false});
  EXPECT(core::UnifiedStateNow() == NOT_ASKED);
  BounceFrame(scene, {});
  EXPECT(core::UnifiedStateNow() == GETTING_READY);
  // Its time over without an answer: one line in the log.
  late_lines.store(0);
  BounceFrame(scene, {});
  EXPECT(late_lines.load() == 0);
  {
    const std::unique_lock lock(core::internal::runtime.mutex);
    core::internal::runtime.unified_ready_tick = GetTickCount64() - 1;
  }
  for (int frame = 0; frame < 5; ++frame) BounceFrame(scene, {});
  return core::UnifiedStateNow() == FALLS_BACK && late_lines.load() == 1;
}

// The page's settings over sliders of its own (Page::Apply, as an add-on with every place).
struct PageRows {
  twattila::feature_settings::SssSliders shadows;
  twattila::feature_settings::AaSliders aa = {.method = 5.f, .ray_reconstruction = 1.f};
  core::Sliders rays;
  float ssao_mode = 0.f;
  float strength = 1.f;
  float hierarchical = 0.f;
  float lights_in_bounce = 0.f;
  float light_ratio = 0.f;
  std::vector<renodx::utils::settings::Setting*> settings;
  page::Bindings bindings;
};
static PageRows& Page(bool with_river_mirror = true, bool fresh = false) {
  static PageRows shown;
  // The page of a helper without water at hits, or one whose rows are looked at: made anew each time, its rows kept to the end (they point into it).
  PageRows& rows = (with_river_mirror && !fresh ? shown : *new PageRows);
  if (rows.settings.empty()) {
    namespace feature = twattila::feature_settings;
    feature::AppendSss(&rows.settings, &rows.shadows);
    feature::AppendAa(&rows.settings, &rows.aa, true, true);
    core::AppendSettings(&rows.settings, &rows.rays, &rows.aa, true, true, feature::AA_SECTION, &rows.strength);
    for (const auto& [key, binding] : {std::pair{"ssao_mode", &rows.ssao_mode}, std::pair{"light_bounce_strength", &rows.strength}}) {
      rows.settings.push_back(new renodx::utils::settings::Setting{.key = key, .binding = binding, .label = key, .section = feature::AA_SECTION});
    }
    auto& bindings = rows.bindings;
    bindings.aa = &rows.aa;
    bindings.sss = &rows.shadows;
    bindings.rt = &rows.rays;
    bindings.ssao_mode = &rows.ssao_mode;
    bindings.light_bounce_strength = &rows.strength;
    bindings.ssr_hierarchical = &rows.hierarchical;
    bindings.lights_in_bounce = &rows.lights_in_bounce;
    bindings.light_ratio = &rows.light_ratio;
    bindings.torch_di = true;
    bindings.unified = true;
    bindings.river_mirror = with_river_mirror;
    bindings.every_row = false;
    page::Apply(&rows.settings, bindings);
    renodx::utils::settings::settings = &rows.settings;
  }
  return rows;
}

static bool Slider(Scene* /*scene*/) {
  PageRows& rows = Page();
  const page::Bindings& b = rows.bindings;
  for (int ao = page::AO_GAME; ao <= page::AO_PATHS; ++ao) {
    for (int from = page::GI_OFF; from <= page::GI_UNIFIED; ++from) {
      for (int to = page::GI_OFF; to <= page::GI_UNIFIED; ++to) {
        page::ChooseAo(b, ao);
        page::ChooseGi(b, from);
        page::ChooseGi(b, to);
        EXPECT(page::GiMethodOf(b) == to);
        EXPECT((rows.rays.unified != 0.f) == (to == page::GI_UNIFIED));
        EXPECT(to >= page::GI_PATHS || page::AoMethodOf(b) != page::AO_PATHS);
        if (to == page::GI_UNIFIED) EXPECT(page::AoMethodOf(b) == page::AO_PATHS && rows.rays.ambient_occlusion == 0.f && rows.rays.light_bounce == 2.f);
      }
    }
    page::ChooseGi(b, page::GI_UNIFIED);
    page::ChooseAo(b, ao);
    EXPECT(page::GiMethodOf(b) == (ao == page::AO_PATHS ? page::GI_UNIFIED : page::GI_PATHS));
    EXPECT((rows.rays.unified != 0.f) == (ao == page::AO_PATHS));
  }
  page::ChooseGi(b, page::GI_UNIFIED);
  page::Bindings other_game = b;
  other_game.unified = false;
  EXPECT(page::GiMethodOf(other_game) == page::GI_PATHS);
  page::ChooseGi(other_game, page::GI_RAYS);
  return rows.rays.unified == 1.f;
}

static bool PageInTheMode(Scene* /*scene*/) {
  PageRows& rows = Page();
  rows.rays.sun_shadows = 1.f;
  rows.light_ratio = 1.f;
  rows.rays.reuse_balanced = 2.f;  // Own Sky Rays' own condition, with the reuse that reads the row (kajiya)
  rows.rays.bounce_history = 2.f;
  constexpr std::array GREYED = {"RayTracedLightsInBounce", "RayTracedLightShadowRatio", "RayTracedLightRatioFollow", "RayTracedPathTorchLight",
                                 "RayTracedTorchDi", "RayTracedPathKeptCube", "RayTracedLightImportance", "RayTracedLightSteady"};
  constexpr std::array HIDDEN = {"RayTracedLightBounceRays", "RayTracedLightBounceResolution", "RayTracedLightBounceRange", "RayTracedPathSkyApart",
                                 "PathTracingBounces"};
  constexpr std::array OWN = {"PathTracedUnifiedQuality", "PathTracedUnifiedBounces", "PathTracedUnifiedRange"};
  const auto row = [&](const char* key) -> const renodx::utils::settings::Setting& {
    const auto found = std::ranges::find(rows.settings, std::string(key), &renodx::utils::settings::Setting::key);
    if (found == rows.settings.end()) {
      std::printf("FAIL: no row %s\n", key);
      TerminateProcess(GetCurrentProcess(), 2);
    }
    return **found;
  };
  const auto shown = [&](const char* key) { return row(key).is_visible == nullptr || row(key).is_visible(); };
  const auto enabled = [&](const char* key) { return row(key).is_enabled == nullptr || row(key).is_enabled(); };
  const auto as_without = [&] {
    return std::ranges::all_of(HIDDEN, shown) && std::ranges::none_of(OWN, shown) && enabled("RayTracedPathKeptCube") && enabled("RayTracedPathTorchLight");
  };
  rows.aa.ray_reconstruction = 1.f;
  page::ChooseGi(rows.bindings, page::GI_PATHS);
  page::ChooseAo(rows.bindings, page::AO_PATHS);
  EXPECT(as_without() && enabled("RayTracedTorchDi") && enabled("RayTracedLightShadowRatio"));
  page::ChooseGi(rows.bindings, page::GI_UNIFIED);
  EXPECT(std::ranges::none_of(GREYED, enabled));
  EXPECT(std::ranges::none_of(HIDDEN, shown));
  EXPECT(std::ranges::all_of(OWN, shown) && std::ranges::all_of(OWN, enabled));
  EXPECT(row("PathTracedUnifiedBounces").default_value == 1.f && row("PathTracedUnifiedBounces").min == 1.f && row("PathTracedUnifiedBounces").max == 3.f);
  EXPECT(row("PathTracedUnifiedRange").default_value == 0.f && row("PathTracedUnifiedRange").labels.size() == 4);
  EXPECT(!shown("PathTracedUnified"));
  // Short Ray Light Fix does not run in the mode: a saved one greys Shader Execution Reordering at ReSTIR GI alone.
  rows.rays.path_short_range = 1.f;
  const bool reorders_in_the_mode = enabled("RayTracedPathSer");
  page::ChooseGi(rows.bindings, page::GI_PATHS);
  page::ChooseAo(rows.bindings, page::AO_PATHS);
  const bool reorders_without = enabled("RayTracedPathSer");
  rows.rays.path_short_range = 0.f;
  EXPECT(reorders_in_the_mode && !reorders_without && enabled("RayTracedPathSer"));
  // Without an upscaler no path is traced, whatever the slider's place.
  rows.aa.method = 0.f;
  for (const int method : {page::GI_PATHS, page::GI_UNIFIED}) {
    page::ChooseGi(rows.bindings, method);
    page::ChooseAo(rows.bindings, page::AO_PATHS);
    const bool greyed = !enabled("RayTracedPathKeptCube");
    if (!greyed) rows.aa.method = 5.f;
    EXPECT(greyed);
  }
  rows.aa.method = 5.f;
  // Without Ray Reconstruction: the mode's page with Ray Tracing Denoiser at NRD, the other's at Built-in.
  rows.aa.ray_reconstruction = 0.f;
  const bool cleaned_by_nrd = std::ranges::none_of(HIDDEN, shown) && std::ranges::all_of(OWN, shown) && std::ranges::none_of(GREYED, enabled);
  rows.rays.denoiser = 0.f;
  const bool without_denoiser = as_without();
  rows.rays.denoiser = 1.f;
  rows.aa.ray_reconstruction = 1.f;
  core::internal::unified_installed = false;
  const bool without_helper = as_without();
  core::internal::unified_installed = true;
  return cleaned_by_nrd && without_denoiser && without_helper;
}

// The rows of ReSTIR GI's sharing: greyed exactly where the request asks for none.
static bool SharingRows() {
  constexpr std::array SHARING = {"RayTracedReuseLean", "RayTracedReuseNear", "RayTracedReuseBalanced", "RayTracedBounceHistory"};
  PageRows& rows = Page();
  const auto all = [&](bool clickable) {
    return std::ranges::all_of(SHARING, [&](const char* key) {
      return (*std::ranges::find(rows.settings, std::string(key), &renodx::utils::settings::Setting::key))->is_enabled() == clickable;
    });
  };
  page::ChooseGi(rows.bindings, page::GI_PATHS);
  rows.aa.ray_reconstruction = 1.f;
  EXPECT(all(false));
  rows.rays.reflections = 1.f;
  rows.rays.reflection_reuse = 1.f;
  const bool read_by_reflections = all(true);
  rows.rays.reflection_reuse = 2.f;
  const bool own_reflections = all(false);
  rows.rays.reflection_reuse = 0.f;
  // Own Sky Rays: greyed with them in Attila 64, where the request drops them.
  rows.rays.path_ambient = 1.f;
  EXPECT((*std::ranges::find(rows.settings, std::string("RayTracedPathSkyApart"), &renodx::utils::settings::Setting::key))->is_enabled() == !ATTILA64);
  page::ChooseGi(rows.bindings, page::GI_UNIFIED);
  const bool in_the_mode = all(true);
  page::ChooseGi(rows.bindings, page::GI_PATHS);
  rows.aa.ray_reconstruction = 0.f;
  const bool without = all(true);
  rows.aa.ray_reconstruction = 1.f;
  return read_by_reflections && own_reflections && in_the_mode && without;
}

// The Light Bounce's samples shared (RT_PATH_REUSE) without Ray Reconstruction and in ReSTIR PT, never else under Ray
// Reconstruction but for a row that reads them; turned with it from one frame to the next.
static bool Sharing(Scene* scene) {
  constexpr uint32_t REUSE = bridge_api::RT_PATH_REUSE;
  constexpr uint32_t RECONSTRUCTED = bridge_api::RT_PATH_RECONSTRUCTED;
  Restart(scene);
  scene->settings.unified = false;
  scene->settings.ray_reconstruction = true;
  scene->settings.reuse_balanced = 1;  // Basic: the paths' sky apart from the shared samples
  const auto word = [&](bool reconstructing) {
    const Bounced frame = BounceFrame(scene, {.reconstructing = reconstructing});
    return frame.bounce.has_value() ? frame.bounce->paths : UINT32_MAX;
  };
  for (int frame = 0; frame < 160; ++frame) word(true);
  for (const bool reconstructing : {true, false, true, true, false, false, true}) {
    const uint32_t paths = word(reconstructing);
    EXPECT((paths & (REUSE | RECONSTRUCTED)) == (reconstructing ? RECONSTRUCTED : REUSE));
    EXPECT((paths & bridge_api::RT_PATH_AMBIENT) != 0u && ((paths & bridge_api::RT_PATH_SKY_APART) != 0u) == !reconstructing);
  }
  // A set's first frame: Ray Reconstruction chosen, not answered yet.
  bridge_api::bridge.reconstruction_answered = false;
  const uint32_t first = word(false);
  scene->settings.ray_reconstruction = false;
  const uint32_t first_without = word(false);
  bridge_api::bridge.reconstruction_answered = true;
  scene->settings.ray_reconstruction = true;
  EXPECT((first & (REUSE | RECONSTRUCTED)) == 0u && (first_without & (REUSE | RECONSTRUCTED)) == REUSE);
  // Answered, then an evaluation without an answer: the choice stands for it again.
  bridge_api::bridge.failed = true;
  const bool missed = !bridge_api::Evaluate(scene->context.Get(), WIDTH, HEIGHT, 0.f, 0.f, false, 0);
  bridge_api::bridge.failed = false;
  const uint32_t after_missed = word(false);
  bridge_api::bridge.reconstruction_answered = true;
  EXPECT(missed && (after_missed & (REUSE | RECONSTRUCTED)) == 0u);
  // The rows that read the shared samples.
  for (bool core::Settings::* const row : {&core::Settings::lights_in_bounce, &core::Settings::light_ratio, &core::Settings::reflection_reuse}) {
    scene->settings.reflections = true;
    scene->settings.*row = true;
    const uint32_t read = word(true);
    scene->settings.reflections = false;
    const uint32_t without_reflections = word(true);
    scene->settings.*row = false;
    EXPECT((read & REUSE) != 0u && ((without_reflections & REUSE) != 0u) == (row != &core::Settings::reflection_reuse));
  }
  scene->settings.reuse_balanced = 2;
  scene->settings.path_sky_apart = true;
  for (const bool reconstructing : {true, false, true}) {
    EXPECT(((word(reconstructing) & bridge_api::RT_PATH_SKY_APART) != 0u) == (!ATTILA64 || !reconstructing));
  }
  scene->settings.path_sky_apart = false;
  scene->settings.unified = true;
  EXPECT((word(true) & (REUSE | RECONSTRUCTED)) == (REUSE | RECONSTRUCTED));
  scene->settings.unified = false;
  EXPECT((word(true) & REUSE) == 0u);
  return true;
}

static bool ReuseCheck(Scene* scene) {
  constexpr uint32_t BASIC = bridge_api::RT_PATH_REUSE_BALANCED;
  constexpr uint32_t RAY_TRACED = BASIC | bridge_api::RT_PATH_REUSE_BALANCED_RAYTRACED;
  twattila::feature_settings::AaSliders aa_sliders;
  aa_sliders.method = 5.f;
  core::Sliders sliders;
  sliders.light_bounce = 2.f;
  scene->settings.unified = false;
  for (const auto& [value, word] : {std::pair{0.f, 0u}, std::pair{1.f, BASIC}, std::pair{2.f, RAY_TRACED}}) {
    sliders.reuse_balanced = value;
    scene->settings.reuse_balanced = core::SettingsOf(sliders, aa_sliders, 1.f).reuse_balanced;
    const Bounced frame = BounceFrame(scene, {});
    EXPECT(frame.bounce.has_value() && (frame.bounce->paths & RAY_TRACED) == word);
  }
  EXPECT(SharingRows());
  PageRows& rows = Page();
  const auto press = [&](const char* label) {
    const auto button = std::ranges::find_if(rows.settings, [label](const renodx::utils::settings::Setting* setting) {
      return setting->value_type == renodx::utils::settings::SettingValueType::BUTTON && setting->label == label;
    });
    if (button == rows.settings.end()) return -1.f;
    rows.rays.reuse_balanced = 1.f;  // from Basic each time: Ray Traced is the row's default and the preset's
    (*button)->on_change();
    return rows.rays.reuse_balanced;
  };
  const float rays = press("RT/PT");
  const float no_rays = press("No RT/PT (Recommended)");
  const float rays_again = press("RT/PT");
  const float reset = press("Reset");
  if (tw_unified_mutant == 0) std::printf("  RT/PT %g, No RT/PT %g, RT/PT %g, Reset %g\n", rays, no_rays, rays_again, reset);
  return rays == 2.f && no_rays == 2.f && rays_again == 2.f && reset == 2.f;
}

static bool RiverMirror(Scene* scene) {
  twattila::feature_settings::AaSliders aa_sliders;
  aa_sliders.method = 5.f;
  core::Sliders sliders;
  std::optional<uint32_t> without;
  for (const float value : {0.f, 1.f, 0.f}) {
    sliders.river_mirror = value;
    scene->settings.river_real_water = core::SettingsOf(sliders, aa_sliders, 1.f).river_real_water;
    const Bounced frame = BounceFrame(scene, {});
    EXPECT(frame.trace.has_value() && ((frame.trace->scene & bridge_api::RT_SCENE_RIVER_REAL_WATER) != 0u) == (value == 1.f));
    // Its own bit alone.
    if (!without) {
      without = frame.trace->scene;
    }
    EXPECT((frame.trace->scene ^ *without) == (value == 1.f ? bridge_api::RT_SCENE_RIVER_REAL_WATER : 0u));
  }
  const auto find = [](PageRows* rows) -> renodx::utils::settings::Setting* {
    const auto found = std::ranges::find(rows->settings, std::string("RayTracedRiverMirror"), &renodx::utils::settings::Setting::key);
    return (found == rows->settings.end()) ? nullptr : *found;
  };
  PageRows& rows = Page(true, true);
  PageRows& helper_without = Page(false);
  renodx::utils::settings::settings = &rows.settings;
  auto* const row = find(&rows);
  EXPECT(find(&helper_without) == nullptr && row != nullptr && row->default_value == 0.f && row->labels.size() == 2 && row->labels[1].starts_with("Real Water") && !row->tooltip.empty());
  // The row moves that slider. (Whether it shows is not looked at: More Options opens as ImGui draws it.)
  *row->binding = 1.f;
  EXPECT(rows.rays.river_mirror == 1.f);
  *row->binding = 0.f;
  renodx::utils::settings::settings = &Page().settings;
  return true;
}

static bool AoRows(Scene* /*scene*/) {
  PageRows& rows = Page();
  const auto enabled = [&](const char* key) { return (*std::ranges::find(rows.settings, std::string(key), &renodx::utils::settings::Setting::key))->is_enabled(); };
  page::ChooseGi(rows.bindings, page::GI_OFF);
  page::ChooseAo(rows.bindings, page::AO_RAYS);
  EXPECT(rows.rays.ambient_occlusion != 0.f);
  bool as_read = true;
  for (int index = 0; index < 48; ++index) {
    rows.rays.denoiser = static_cast<float>(index & 1);
    rows.aa.ray_reconstruction = static_cast<float>((index >> 1) & 1);
    rows.rays.faster_ao = static_cast<float>((index >> 2) & 1);
    rows.rays.ambient_nrd_range = static_cast<float>((index >> 3) & 1);
    rows.rays.ambient_quarter = static_cast<float>(index >> 4);
    // NRD's ambient occlusion with its hit distance input: 1, 3, 5, ... of the denoiser, no Ray Reconstruction, no Faster AO,
    // not Half Resolution.
    const bool reach_read = (index & 7) == 1 && (index >> 4) != 2;
    const bool range_read = !reach_read || rows.rays.ambient_nrd_range == 0.f;
    if (enabled("RayTracedAONvidiaReach") != reach_read || enabled("RayTracedAORange") != range_read) {
      as_read = false;
    }
  }
  rows.rays = {};
  rows.aa.ray_reconstruction = 1.f;
  return as_read;
}

static bool NvidiaDefaults(Scene* scene) {
  using Wanted = std::vector<std::pair<const char*, float>>;
  PageRows& rows = Page(true, true);
  renodx::utils::settings::settings = &rows.settings;
  const auto as_wanted = [&](const char* when, const Wanted& wanted) {
    bool all = true;
    for (const auto& [key, value] : wanted) {
      if (const float found = *(*std::ranges::find(rows.settings, std::string(key), &renodx::utils::settings::Setting::key))->binding; found != value) {
        if (tw_unified_mutant == 0) std::printf("  %s: %s is %g, want %g\n", when, key, found, value);
        all = false;
      }
    }
    return all;
  };
  const auto press = [&](const char* label) {
    for (auto* setting : rows.settings) {
      if (setting->key.starts_with("RayTraced") && setting->binding != nullptr) {
        *setting->binding = setting->min;  // from values no button leaves
      }
    }
    (*std::ranges::find_if(rows.settings, [label](const renodx::utils::settings::Setting* setting) {
      return setting->value_type == renodx::utils::settings::SettingValueType::BUTTON && setting->label == label;
    }))->on_change();
  };
  const Wanted own = {{"RayTracedSharc", 1.f}, {"RayTracedSharcDetail", 2.f}, {"RayTracedPathSkyApart", 0.f}, {"RayTracedAORays", 1.f},
                      {"RayTracedAOQuarter", 2.f}, {"RayTracedWaterSoft", 1.f}, {"RayTracedLightBounceRays", 1.f},
                      {"RayTracedPathTorchLight", 1.f}};
  const bool first_start = as_wanted("a first start", own);
  press("Reset");
  const bool reset = as_wanted("Reset", own);
  press("RT/PT");
  const bool preset = as_wanted("RT/PT", own)
                      && as_wanted("RT/PT", {{"RayTracedLightCount", 2.f}, {"RayTracedReflectionReuse", 2.f}, {"RayTracedSpecularOcclusion", 1.f}, {"RayTracedTorchDi", 0.f}});
  // What the helper gets of the button, once the paths bring the sky: the torches on what a path meets with it.
  scene->settings = core::SettingsOf(rows.rays, rows.aa, 1.f);
  std::optional<Words> bounce;
  for (int frame = 0; frame < 160; ++frame) {
    bounce = BounceFrame(scene, {}).bounce;
  }
  const bool torches_sent = bounce.has_value() && (bounce->paths & bridge_api::RT_PATH_TORCH_LIGHT) != 0u;
  if (tw_unified_mutant == 0 && bounce.has_value()) std::printf("  RT/PT: rt_path_flags 0x%X\n", bounce->paths);
  press("Reset");
  const bool again = as_wanted("Reset after RT/PT", own);
  // What the request gets of them: one ray of the half-size form, the cache on, no own sky rays.
  rows.rays.light_bounce = 2.f;
  const core::Settings asked_for = core::SettingsOf(rows.rays, rows.aa, 1.f);
  const bool sent = asked_for.ambient_half && !asked_for.ambient_quarter && asked_for.ambient_rays == 1u && asked_for.sharc && !asked_for.path_sky_apart;
  renodx::utils::settings::settings = &Page().settings;
  return first_start && reset && preset && torches_sent && again && sent;
}

#if defined(RENODX_TW_TRACED_GI_FORM)
// addon.cpp's revisions of the 64-bit add-on, cut out of it by run.ps1.
static void RunRevisions() {
#include "attila64_revisions.hpp"
}

static bool SavedFiles(Scene* /*scene*/) {
  using Saved = std::map<std::string, std::string>;
  const std::string global = renodx::utils::settings::global_name;
  const std::array presets = {global + "-preset1", global + "-preset2", global + "-preset3"};
  constexpr const char* REVISION = "Attila64SettingsRevision";
  constexpr const char* LAST = "17";
  constexpr const char* BATTLE_REVISION = "BattleRowsRevision";  // the battle rows' own
  constexpr const char* BATTLE_LAST = "2";
  constexpr const char* REFLECTION_RAYS_REVISION = "ReflectionRaysRevision";  // Reflection Rays' own
  constexpr const char* REFLECTION_RAYS_LAST = "1";
  const auto start = [&](const char* revision, const Saved& saved) {
    config.clear();
    if (revision != nullptr) {
      config[{global, REVISION}] = revision;
    }
    for (const auto& preset : presets) {
      for (const auto& [key, value] : saved) {
        config[{preset, key}] = value;
      }
    }
    RunRevisions();
  };
  // Every preset holds exactly `wanted`, all three revisions are the last ones, and the next start changes nothing.
  const auto left = [&](const char* what, const Saved& wanted) {
    std::map<std::pair<std::string, std::string>, std::string> all = {{{global, REVISION}, LAST}, {{global, BATTLE_REVISION}, BATTLE_LAST},
                                                                  {{global, REFLECTION_RAYS_REVISION}, REFLECTION_RAYS_LAST}};
    for (const auto& preset : presets) {
      for (const auto& [key, value] : wanted) {
        all[{preset, key}] = value;
      }
    }
    const bool once = config == all;
    RunRevisions();
    const bool twice = config == all;
    if (tw_unified_mutant == 0 && !(once && twice)) {
      std::printf("  saved file: %s (%s start)\n", what, once ? "second" : "first");
      for (const auto& [name, value] : config) {
        std::printf("    [%s] %s=%s\n", name.first.c_str(), name.second.c_str(), value.c_str());
      }
    }
    return once && twice;
  };
  bool ok = true;
  const Saved old = {{"RayTracedSharc", "0"}, {"RayTracedSharcDetail", "0"}, {"RayTracedPathSkyApart", "1"}, {"RayTracedAORays", "2"},
                     {"RayTracedAOQuarter", "0"}, {"RayTracedLightBounceRays", "16"}, {"RayTracedWaterSoft", "1"}, {"RayTracedPathTorchLight", "0"},
                     {"SoldiersAhead", "0"}, {"CachedParticleCount", "0"}, {"StepPiecesFirst", "0"},
                     {"PackRows", "0"}, {"EarlySoldierSort", "0"}, {"PartCopyWide", "0"}};
  const Saved others = {{"RayTracedLightBounceRays", "16"}, {"RayTracedWaterSoft", "1"}};
  // From every revision that was ever on a player's PC, and the one just before this block's.
  for (const char* revision : {"4", "8", "9", "10", "12"}) {
    start(revision, old);
    ok = left("the old defaults", others) && ok;
  }
  // From revision 14 only the torches' row and the battle rows fall: a cache turned off since 13 was a choice.
  start("14", {{"RayTracedSharc", "0"}, {"RayTracedPathTorchLight", "0"}, {"SoldiersAhead", "0"}});
  ok = left("the torches' old default", {{"RayTracedSharc", "0"}}) && ok;
  start(nullptr, {});
  ok = left("a new player", {}) && ok;
  struct Case {
    const char* what;
    Saved saved;
    Saved wanted;
  };
  for (const Case& cell : {
           Case{"4 rays at every pixel", {{"RayTracedAORays", "4"}, {"RayTracedAOQuarter", "0"}}, {{"RayTracedAORays", "4"}, {"RayTracedAOQuarter", "0"}}},
           Case{"4 rays, no size key", {{"RayTracedAORays", "4"}}, {{"RayTracedAORays", "4"}, {"RayTracedAOQuarter", "0"}}},
           Case{"1 ray by hand, no size key", {{"RayTracedAORays", "1"}}, {{"RayTracedAORays", "1"}, {"RayTracedAOQuarter", "0"}}},
           Case{"Quarter, no rays key", {{"RayTracedAOQuarter", "1"}}, {{"RayTracedAORays", "2"}, {"RayTracedAOQuarter", "1"}}},
           Case{"2 rays at Quarter", {{"RayTracedAORays", "2"}, {"RayTracedAOQuarter", "1"}}, {{"RayTracedAORays", "2"}, {"RayTracedAOQuarter", "1"}}},
           Case{"2 rays at every pixel", {{"RayTracedAORays", "2"}, {"RayTracedAOQuarter", "0"}}, {}},
           Case{"the cache on", {{"RayTracedSharc", "1"}}, {{"RayTracedSharc", "1"}}},
           Case{"Radiance Cache Detail 40", {{"RayTracedSharcDetail", "1"}}, {{"RayTracedSharcDetail", "1"}}},
           Case{"the torches on", {{"RayTracedPathTorchLight", "1"}}, {{"RayTracedPathTorchLight", "1"}}},
           Case{"Own Sky Rays off", {{"RayTracedPathSkyApart", "0"}}, {{"RayTracedPathSkyApart", "0"}}},
           Case{"4 Light Bounce Rays, the old default", {{"RayTracedLightBounceRays", "4"}}, {}},
           Case{"2 Light Bounce Rays", {{"RayTracedLightBounceRays", "2"}}, {{"RayTracedLightBounceRays", "2"}}},
           Case{"Reflection Rays at every pixel, the old default", {{"ssr_rays", "0"}}, {}},
           Case{"Reflection Rays at half", {{"ssr_rays", "1"}}, {{"ssr_rays", "1"}}},
       }) {
    start("10", cell.saved);
    ok = left(cell.what, cell.wanted) && ok;
  }
  // The cache, the torches and a battle row turned off after the change, and every pixel asked for again.
  config[{presets[0], "RayTracedSharc"}] = "0";
  config[{presets[0], "RayTracedPathTorchLight"}] = "0";
  config[{presets[0], "SoldiersAhead"}] = "0";
  config[{presets[0], "ssr_rays"}] = "0";
  RunRevisions();
  ok = config.contains({presets[0], "RayTracedSharc"}) && config.contains({presets[0], "RayTracedPathTorchLight"}) && config.contains({presets[0], "SoldiersAhead"})
       && config.contains({presets[0], "ssr_rays"}) && ok;
  // Each number higher than the one before it: a lower one would never run.
  ok = std::ranges::is_sorted(ATTILA64_REVISIONS, std::less_equal<int>{}) && std::ranges::rbegin(ATTILA64_REVISIONS)[0] == std::stoi(LAST) && ok;
  config.clear();
  return ok;
}
#else
static bool SavedFiles(Scene* /*scene*/) { return true; }
#endif

static std::vector<OtherGamesDefault> OtherGamesNow() {
  std::vector<OtherGamesDefault> now;
  for (const auto& [key, value] : page::RAYS_PRESET) {
    now.push_back({.list = "preset", .key = key, .value = value, .start = value});
  }
  for (const auto* setting : Page(true, true).settings) {
    if (!setting->key.starts_with("RayTraced") || setting->binding == nullptr) continue;
    now.push_back({.list = "row", .key = setting->key, .value = setting->default_value, .start = *setting->binding});
  }
  renodx::utils::settings::settings = &Page().settings;
  return now;
}

static bool OtherGames(Scene* /*scene*/) {
  const auto now = OtherGamesNow();
  EXPECT(now.size() == OTHER_GAMES_DEFAULTS.size());
  for (size_t index = 0; index < now.size(); ++index) {
    if (now[index] == OTHER_GAMES_DEFAULTS[index]) continue;
    if (tw_unified_mutant == 0) std::printf("  %s %s: %g, starts at %g\n", now[index].list.c_str(), now[index].key.c_str(), now[index].value, now[index].start);
    return false;
  }
  return true;
}

struct Gate {
  const char* name;
  bool (*passes)(Scene* scene);
  bool built = true;  // in this one of the two programs
};
// The torches whose light NRD cleans with ReSTIR PT's (torch_pair.hpp): each frame's requests and what its torch draw does, so that each
// torch's matte light and its shine are in the picture once.
static bool NrdTorches(Scene* scene) {
  using twattila::torch_pair::TorchLight;
  constexpr uint32_t TRACE = bridge_api::RT_DI_LIGHTS | bridge_api::RT_DI_NRD | bridge_api::RT_DI_UNIFIED;
  constexpr uint32_t OWN = bridge_api::RT_DI_LIGHTS | bridge_api::RT_DI_NRD;
  constexpr uint32_t BEFORE = OWN | bridge_api::RT_DI_BEFORE_BOUNCE;
  static bool prepare_fails;
  prepare_fails = false;
  auto& runtime = core::internal::runtime;
  auto& bridge = bridge_api::bridge;
  core::internal::host.torch_di_before_bounce = [](ID3D11DeviceContext* native, uint64_t frame, ID3D11Resource*, const twattila::torch_pair::SunDraw&) {
    return !prepare_fails
           && core::internal::RequestDi(native, {.frame = static_cast<uint32_t>(frame), .width = WIDTH, .height = HEIGHT, .di_flags = bridge_api::RT_DI_LIGHTS}, true);
  };
  scene->settings.nrd = true;
  torches = true;
  bridge.reconstructing = false;
  struct End {
    ~End() {
      bridge_api::bridge.reconstructing = true;
      bridge_api::bridge.shared->rt_nrd_off = 0;
      core::internal::host.torch_di_before_bounce = nullptr;
    }
  } end;
  struct Row {
    const char* name;
    TorchLight light;
    bool game;                                  // the game lights the torches
    std::array<uint32_t, 3> kinds;              // the requests in their order, 0: none
    uint32_t di;                                // the DI request's flags
    uint32_t refuse = 0;                        // a request the helper refuses
    UINT scale = 1;
    bool no_bounce = false;                     // the Light Bounce can not go, known before
    bool stands = true;
  };
  const auto passes = [&](const Row& row) {
    Present(scene);
    refused_kind.store(row.refuse);
    TraceAt(scene, Place::AMBIENT_OCCLUSION);
    {
      const std::unique_lock lock(runtime.mutex);
      runtime.sun_frame = runtime.frame;
    }
    const ComPtr<ID3D11Texture2D> light = bridge.rt_light.texture;
    if (row.no_bounce) bridge.rt_light.texture.Reset();
    bool held = row.stands;
    core::internal::TraceLightBounce(scene->context.Get(), scene->prepared.Get(), WIDTH, HEIGHT, row.scale, scene->traced.Get(), row.stands, &held,
                                     {.depth_stencil = reinterpret_cast<ID3D11DepthStencilView*>(scene), .strength = 2.f});  // not read by the stand-in
    bridge.rt_light.texture = light;
    TorchLight told = TorchLight::OWN;
    bool own = false;
    core::TorchDiLightDraw(&scene->cmd_list, false, [&](ID3D11DeviceContext*, uint64_t frame, bool own_request, TorchLight at_draw, ID3D11Resource*, const auto& trace_di,
                                                        const auto&) {
      told = at_draw;
      own = own_request;
      return own_request && !trace_di({.frame = static_cast<uint32_t>(frame), .width = WIDTH, .height = HEIGHT, .di_flags = bridge_api::RT_DI_LIGHTS});
    });
    refused_kind.store(0);
    std::array<uint32_t, 3> kinds = {};
    size_t count = 0;
    bool strengths = true;
    {
      const std::unique_lock lock(words_mutex);
      for (const Words& words : asked) {
        if (words.kind == 1) continue;
        if (count < kinds.size()) kinds[count++] = words.kind;
        if (words.kind == 2) strengths = strengths && words.strength == 2.f;
      }
    }
    const auto trace = Asked(1);
    const auto torch = Asked(4);
    const std::shared_lock lock(runtime.mutex);
    const bool game = runtime.lights_back_frame == runtime.frame || runtime.di_frame != runtime.frame;
    const bool ok = trace.has_value() && (trace->di & ~bridge_api::RT_DI_RESET) == TRACE && kinds == row.kinds && strengths && told == row.light && game == row.game
                    && (torch.has_value() ? torch->di : 0u) == row.di && own == (row.light == TorchLight::OWN && runtime.di_frame == runtime.frame);
    if (tw_unified_mutant == 0) {
      std::printf("  %s: requests %u %u %u, torches 0x%X, draw %u, game %u%s\n", row.name, kinds[0], kinds[1], kinds[2], torch.has_value() ? torch->di : 0u,
                  static_cast<uint32_t>(told), game ? 1u : 0u, ok ? "" : "  WRONG");
    }
    return ok;
  };
  constexpr Row FIRST = {.name = "first", .light = TorchLight::SHINE, .game = false, .kinds = {4, 2}, .di = BEFORE, .stands = false};
  constexpr Row NORMAL = {.name = "N", .light = TorchLight::SHINE, .game = false, .kinds = {4, 2}, .di = BEFORE};
  // The light draws' list.
  for (int frame = 0; frame < 10; ++frame) {
    Present(scene);
    TraceAt(scene, Place::AMBIENT_OCCLUSION);
  }
  EXPECT(passes(FIRST));
  // The paths' sky starts: the last bounce once more, with the torches' matte light in it (K1).
  EXPECT(passes({.name = "K1", .light = TorchLight::SHINE, .game = false, .kinds = {4, 2}, .di = BEFORE}));
  EXPECT(passes(NORMAL));
  EXPECT(passes({.name = "M2", .light = TorchLight::SHINE, .game = false, .kinds = {}, .di = 0, .no_bounce = true}));
  EXPECT(passes(NORMAL));
  EXPECT(passes({.name = "M4 kept", .light = TorchLight::NOTHING, .game = false, .kinds = {4, 2}, .di = BEFORE, .refuse = 2}));
  EXPECT(passes(NORMAL));
  EXPECT(passes({.name = "M4 not kept", .light = TorchLight::GAME, .game = true, .kinds = {4, 2}, .di = BEFORE, .refuse = 2, .stands = false}));
  // After the screen-space trace's bounce the paths' sky starts again: that one is held, no torches in it.
  EXPECT(passes({.name = "K2 after a miss", .light = TorchLight::GAME, .game = true, .kinds = {4, 2}, .di = BEFORE}));
  EXPECT(passes(NORMAL));
  EXPECT(passes({.name = "H", .light = TorchLight::OWN, .game = false, .kinds = {2, 4}, .di = OWN, .scale = 2}));
  EXPECT(passes({.name = "M1", .light = TorchLight::OWN, .game = false, .kinds = {4}, .di = OWN, .scale = 2, .no_bounce = true}));
  EXPECT(passes(NORMAL));
  prepare_fails = true;
  EXPECT(passes({.name = "R", .light = TorchLight::GAME, .game = true, .kinds = {2}, .di = 0}));
  prepare_fails = false;
  EXPECT(passes(NORMAL));
  const auto paths_sky = [&runtime] {
    const std::shared_lock lock(runtime.mutex);
    return runtime.paths_replace;
  };
  EXPECT(paths_sky());
  // The trace itself missed: the game lights the torches, and the bounce with their matte light is not shown again.
  EXPECT(passes({.name = "M3", .light = TorchLight::OWN, .game = true, .kinds = {}, .di = 0, .refuse = 1}));
  {
    const std::shared_lock lock(runtime.mutex);
    EXPECT(runtime.applied_bounce_frame != runtime.frame);
  }
  EXPECT(!paths_sky());  // no paths' sky in this frame: the game's ambient light stays
  // The frame after it: its first sun draw has the game's ambient light in, so the stand-in is shown once more and the paths' sky waits.
  EXPECT(passes({.name = "K2 after M3", .light = TorchLight::GAME, .game = true, .kinds = {4, 2}, .di = BEFORE}));
  EXPECT(!paths_sky());
  EXPECT(passes(NORMAL));
  EXPECT(paths_sky());
  // The same, asked at the first sun draw: that draw takes the game's ambient light out itself, before its Light Bounce is traced.
  Present(scene);
  EXPECT(paths_sky());
  refused_kind.store(1);
  TraceAt(scene, Place::AMBIENT_OCCLUSION);
  TraceAt(scene, Place::SUN);
  refused_kind.store(0);
  EXPECT(!paths_sky());
  // Its Light Bounce, asked at that draw: the ambient light is the game's already, the hold must come all the same.
  bool stands = true;
  core::internal::TraceLightBounce(scene->context.Get(), scene->prepared.Get(), WIDTH, HEIGHT, 1, scene->traced.Get(), true, &stands);
  EXPECT(passes({.name = "K2 after a sun draw's M3", .light = TorchLight::GAME, .game = true, .kinds = {4, 2}, .di = BEFORE}));
  EXPECT(!paths_sky());
  EXPECT(passes(NORMAL));
  // The mode's first frame after the hybrid's bounces (as many as its history needs to hold no sky): the last is held, no torches in it (K2).
  scene->settings.unified = false;
  scene->settings.path_ambient = false;
  scene->settings.torch_di = false;
  for (int frame = 0; frame < 20; ++frame) {
    Present(scene);
    TraceAt(scene, Place::AMBIENT_OCCLUSION);
    bool held = true;
    core::internal::TraceLightBounce(scene->context.Get(), scene->prepared.Get(), WIDTH, HEIGHT, 1, scene->traced.Get(), true, &held);
    const auto trace = Asked(1);
    EXPECT(trace.has_value() && (trace->di & TRACE) == 0u && !Asked(4).has_value());
  }
  scene->settings.unified = scene->settings.path_ambient = scene->settings.torch_di = true;
  EXPECT(passes({.name = "K2", .light = TorchLight::GAME, .game = true, .kinds = {4, 2}, .di = BEFORE}));
  EXPECT(passes(NORMAL));
  // The helper's last Light Bounce went out as it came (its denoiser refused, or NRD refused the camera): ours smooths it, though ReSTIR
  // PT runs.
  paths_run.store(true);
  EXPECT(passes(NORMAL));
  EXPECT(passes(NORMAL));  // its trace reads that ReSTIR PT ran
  EXPECT(bridge.nrd_bounce);
  bridge.shared->rt_nrd_off = bridge_api::RT_NRD_OFF_BOUNCE;
  Present(scene);
  EXPECT(!bridge.nrd_bounce);
  paths_run.store(false);
  // The helper could not make the denoiser: neither is asked, and ReSTIR GI goes on at the player's own resolution.
  const auto pixels_a_texel = [&] {
    aa::Settings configured;
    core::Configure(scene->settings, &configured);
    return twattila::light_bounce::internal::runtime.settings.scale;
  };
  bridge.shared->rt_nrd_off = bridge_api::RT_NRD_OFF_PAIR;
  Present(scene);
  TraceAt(scene, Place::AMBIENT_OCCLUSION);
  const auto refused = Asked(1);
  EXPECT(refused.has_value() && (refused->di & TRACE) == 0u);
  Present(scene);
  EXPECT(core::UnifiedStateNow() == core::UnifiedState::FALLS_BACK);  // the page's line, though nothing asks for the mode any more
  EXPECT(pixels_a_texel() == 2.f);
  bridge.shared->rt_nrd_off = 0;  // a new battle: the helper takes its refusal back
  EXPECT(pixels_a_texel() == 1.f);
  Present(scene);
  TraceAt(scene, Place::AMBIENT_OCCLUSION);
  const auto again = Asked(1);
  EXPECT(again.has_value() && (again->di & TRACE) == TRACE);
  // The last torch gone: one frame more asks for them, without one and before the Light Bounce, and none after it. The game's own torch
  // draws have no mask then.
  EXPECT(passes(NORMAL));
  struct End2 {
    ~End2() { torches_refused = false; }
  } end_refused;
  const auto empty_frame = [&](const char* name, bool wanted, UINT scale = 1) {
    Present(scene);
    TraceAt(scene, Place::AMBIENT_OCCLUSION);
    {
      const std::unique_lock lock(runtime.mutex);
      runtime.sun_frame = runtime.frame;
    }
    bool held = true;
    core::internal::TraceLightBounce(scene->context.Get(), scene->prepared.Get(), WIDTH, HEIGHT, scale, scene->traced.Get(), true, &held,
                                     {.depth_stencil = reinterpret_cast<ID3D11DepthStencilView*>(scene), .strength = 2.f});
    const auto trace = Asked(1);
    const auto torch = Asked(4);
    const std::shared_lock lock(runtime.mutex);
    const bool ok = trace.has_value() && ((trace->di & OWN) == (wanted ? OWN : 0u))
                    && ((trace->flags & bridge_api::RT_LOCAL_LIGHTS) != 0) == (wanted || !runtime.lights.empty())
                    && (torch.has_value() ? torch->di : 0u) == (wanted ? BEFORE : 0u) && runtime.lights_traced == !runtime.lights.empty();
    if (tw_unified_mutant == 0) {
      std::printf("  %s: trace 0x%X, torches 0x%X, %zu torches, their draws' mask %u%s\n", name, trace.has_value() ? trace->di : 0u, torch.has_value() ? torch->di : 0u,
                  runtime.lights.size(), runtime.lights_traced ? 1u : 0u, ok ? "" : "  WRONG");
    }
    return ok;
  };
  torches = false;
  EXPECT(empty_frame("the last torch gone", true));
  EXPECT(empty_frame("the frame after it", false));
  EXPECT(empty_frame("and the next", false));
  torches = true;
  EXPECT(passes({.name = "a torch again", .light = TorchLight::SHINE, .game = false, .kinds = {4, 2}, .di = BEFORE}));
  EXPECT(passes(NORMAL));
  torches_refused = true;
  EXPECT(empty_frame("a torch refused for its low detail", false));
  torches = false;
  EXPECT(empty_frame("that one gone", false));
  // Behind a bounce at half size its torches were cleaned at their own draw, which does not come any more.
  torches = true;
  torches_refused = false;
  EXPECT(passes({.name = "H", .light = TorchLight::OWN, .game = false, .kinds = {2, 4}, .di = OWN, .scale = 2}));
  torches = false;
  EXPECT(empty_frame("the last torch gone at half size", false, 2));
  return true;
}

static constexpr std::array<Gate, 18> GATES = {{
    {"T1 the trace's words", TraceWords},
    {"T2 the rows in the mode and out of it", Rows},
    {"T3 the bounce's words from a battle's first frame", BattleStart},
    {"T4 a camera cut at the ambient occlusion pass", CutAtAmbientOcclusion},
    {"T4 a camera cut at the sun draw", CutAtSun},
    {"T5 what the page says", State},
    {"T6 the slider's places", Slider},
    {"T7 the page in the mode", PageInTheMode},
    {"T3 the mode left after 200 frames", ModeLeft},
    {"T8 the reuse's check", ReuseCheck},
    {"T9 the river's mirror", RiverMirror},
    {"T10 the ambient occlusion's reach rows", AoRows},
    {"T11 the bounce's samples shared or not", Sharing},
    {"T12 NVIDIA's forms as defaults", NvidiaDefaults, ATTILA64},
    {"T13 a saved file of an older version", SavedFiles, ATTILA64},
    {"T14 the other games' defaults", OtherGames, !ATTILA64},
    {"T11 again, for the edits of Attila 64's own lines", Sharing, ATTILA64},
    {"T15 the torches with NVIDIA's NRD", NrdTorches},
}};

int main(int count, char** /*arguments*/) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (count > 1) {  // the lines of other_games_defaults.hpp
    for (const auto& line : OtherGamesNow()) {
      std::printf("    {\"%s\", \"%s\", %#.9gf, %#.9gf},\n", line.list.c_str(), line.key.c_str(), line.value, line.start);
    }
    std::fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 0);
  }
  Scene scene;
  CHECK(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &scene.device, nullptr, &scene.context)));
  auto* device = scene.device.Get();
  scene.game_device.native = scene.device;
  scene.cmd_list.owner = &scene.game_device;
  scene.cmd_list.native = scene.context;
  scene.depth = MakeTexture(device, DXGI_FORMAT_R32_FLOAT).srv;
  scene.prepared = MakeTexture(device, DXGI_FORMAT_R16G16B16A16_FLOAT).texture;
  scene.traced = MakeTexture(device, DXGI_FORMAT_R16G16B16A16_FLOAT).texture;
  const D3D11_BUFFER_DESC camera_desc = {.ByteWidth = 256, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  CHECK(SUCCEEDED(device->CreateBuffer(&camera_desc, nullptr, &scene.camera)) && scene.depth && scene.prepared && scene.traced);

  auto& runtime = core::internal::runtime;
  auto& bridge = bridge_api::bridge;
  const auto shared = std::make_unique<bridge_api::Shared>();
  shared->ready = 1;
  bridge.shared = shared.get();
  bridge.width = WIDTH;
  bridge.height = HEIGHT;
  bridge.ray_tracing = true;
  bridge.open_latch = true;  // a loaded PC: the stand-in's answer waited for
  bridge.options.torch_di = true;
  bridge.rt_vertices = MakeTexture(device, DXGI_FORMAT_R32G32B32A32_FLOAT);
  bridge.rt_positions = MakeTexture(device, DXGI_FORMAT_R32G32B32A32_FLOAT);
  bridge.rt_sun = MakeTexture(device, DXGI_FORMAT_R32G32B32A32_FLOAT);
  bridge.rt_visibility = MakeTexture(device, DXGI_FORMAT_R32_FLOAT);
  bridge.rt_ambient = MakeTexture(device, DXGI_FORMAT_R32_FLOAT);
  bridge.rt_light_mask = MakeTexture(device, DXGI_FORMAT_R32_UINT, HEIGHT + 32);
  bridge.rt_light = MakeTexture(device, DXGI_FORMAT_R16G16B16A16_FLOAT);
  bridge.rt_bounce = MakeTexture(device, DXGI_FORMAT_R16G16B16A16_FLOAT);
  CHECK(bridge.rt_vertices.uav && bridge.rt_positions.uav && bridge.rt_sun.uav && bridge.rt_visibility.srv && bridge.rt_ambient.srv && bridge.rt_light_mask.srv
        && bridge.rt_light.srv && bridge.rt_bounce.srv);
  ComPtr<ID3D11Device5> device5;
  CHECK(SUCCEEDED(scene.device.As(&device5)) && SUCCEEDED(device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(bridge.fence.ReleaseAndGetAddressOf()))));
  bridge.request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  bridge.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  bridge.process = CreateEventW(nullptr, TRUE, FALSE, nullptr);  // never set: the helper never ends
  aa::internal::runtime.render_width = WIDTH;
  aa::internal::runtime.render_height = HEIGHT;
  aa::internal::camera_watched.store(true);
  history::render_width.store(WIDTH);
  history::render_height.store(HEIGHT);
  core::internal::ambient_cube = 1;
  core::internal::unified_installed = true;  // as an add-on whose helper has ReSTIR PT
  core::internal::host = core::TW_HOST;
  core::internal::host.guides_written = [] { return false; };
  core::internal::host.torch_di_ask = [](uint64_t, bool) { return torches && !torches_refused; };
  core::internal::host.camera = [](ID3D11Buffer* buffer, core::Camera* main) {
    for (size_t axis = 0; axis < 4; ++axis) {
      main->view_projection[axis * 5] = 1.f;
      main->inverse_view_projection[axis * 5] = 1.f;
    }
    return buffer != nullptr;
  };
  {
    const std::unique_lock lock(runtime.mutex);
    CHECK(core::internal::PrepareDevice(device));
  }

  std::atomic_bool helper_stop = false;
  std::thread helper([&] {
    while (WaitForSingleObject(bridge.request, INFINITE) == WAIT_OBJECT_0 && !helper_stop.load()) {
      const uint32_t kind = shared->rt_request;
      {
        const std::unique_lock lock(words_mutex);
        asked.push_back({.kind = kind, .flags = shared->rt_flags, .di = shared->rt_di_flags, .paths = shared->rt_path_flags, .restir = shared->rt_restir_flags, .scene = shared->rt_scene_flags, .strength = shared->rt_bounce_strength});
      }
      if (kind == 2) shared->rt_di_ok = (paths_run.load() ? bridge_api::RT_DI_OK_UNIFIED_PATHS : 0u) | (no_room.load() ? bridge_api::RT_DI_OK_UNIFIED_NO_ROOM : 0u)
                                            | (paused.load() ? bridge_api::RT_DI_OK_UNIFIED_PAUSED : 0u);
      shared->evaluated = (refused_kind.load() == kind) ? 0 : 1;
      shared->done_value = shared->value;
      SetEvent(bridge.done);
    }
  });

  uint32_t failed = 0;
  for (const Gate& gate : GATES) {
    if (!gate.built) continue;
    Restart(&scene);
    const bool ok = gate.passes(&scene);
    std::printf("%s %s\n", ok ? "PASS" : "FAIL", gate.name);
    failed += ok ? 0 : 1;
  }
  struct Mutant {
    int number;
    size_t gate;
    const char* what;
  };
#define UNIFIED_MUTANT(number, gate, what) {number, gate, what},
  static constexpr Mutant MUTANTS[] = {UNIFIED_MUTANTS(UNIFIED_MUTANT)};
  for (const Mutant& mutant : MUTANTS) {
    if (!GATES[mutant.gate].built) continue;
    Restart(&scene);
    tw_unified_mutant = mutant.number;
    const bool passes = GATES[mutant.gate].passes(&scene);
    tw_unified_mutant = 0;
    std::printf("CONTROL %d %s: %s (%s)\n", mutant.number, mutant.what, passes ? "PASSED (wrong)" : "fails as it must", GATES[mutant.gate].name);
    failed += passes ? 1 : 0;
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
