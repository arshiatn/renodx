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
//    time to get ready is over. SHaRC's cache asked by ReSTIR PT too, with and without the reflections: it keeps the colours off the screen.
// T6 Every move between the Global Illumination slider's places, after every ambient occlusion method: the place asked for,
//    path-traced AO with ReSTIR PT, its key 0 elsewhere; another AO method falls back to ReSTIR GI; a game without the place.
// T7 The page in the mode: the rows it takes over greyed, those it never reads hidden, its own three shown; at ReSTIR GI, and in
//    ReSTIR PT without Ray Reconstruction or with a helper that has none, as without the place. The rows of the torches' look there without
//    ray-traced shadows too; and the rows Real torches or the torches' shadow ratio leave without effect greyed.
// T8 ReSTIR GI's reuse check (Balanced ReSTIR Light): each of its three values in the bounce's own word; the RT/PT button
//    takes Ray Traced, the other two buttons the row's Basic.
// T9 River Mirror in Rays: the trace's scene flag at its second value alone, the row (the game's 15 % by default) only with a
//    helper that reads it.
// T10 The ray-traced ambient occlusion's NVIDIA Reach and Range rows: over the denoiser x Ray Reconstruction x Rate x Faster AO x
//    Reach, each clickable exactly where the helper reads it (rt_d3d12.hpp `ao_nrd_range`), one of the two always; Faster AO there exactly
//    where it changes the rays (NRD's ambient occlusion: `ao_hit_distance`, not Half Resolution).
// T11 The Light Bounce's samples shared (ReSTIR GI): never while Ray Reconstruction denoises them, turned with it in one frame, but
//    in ReSTIR PT and for the rows that read the samples; T8 looks at the page's rows of it. The sky's light always in them.
//    And the sun's softness goes with every trace but a set's first under Ray Reconstruction: hard there.
// T22 (Attila 64) The Range row's four steps in metres x the map's scale in the Light Bounce's request, ReSTIR GI and ReSTIR PT, battle and campaign.
// T23 (Attila 64) That one row shown and clickable at every traced place of the Global Illumination slider, at no other; no row in metres.
// T24 The torches NRD cleans with ReSTIR PT's light: every kind of frame, and the last torch's leaving, asked once without one; with the whole
//    list too, which keeps torches out of the view.
//    Attila 64's trace waits for the first sun draw there, which gives the game's ambient light back itself when it misses; so the Light
//    Bounce's own two lines for it are held by the frames whose trace went out and whose bounce did not: a camera cut, a torch refused.
// Built twice (run.ps1): without RENODX_TW_TRACED_GI_FORM as the other games, with it as Attila 64.
// T12 (Attila 64) NVIDIA's forms as defaults: a first start, the RT/PT button and Reset; the button's word to the helper, printed.
// T13 (Attila 64) A ReShade.ini of an older version through addon.cpp's own chain of revisions (run.ps1 cuts it out of the file): what still
//    stands at an old default goes, what was chosen stays, once.
// T14 (the other games) Every ray tracing row's default and start value and the RT/PT preset's values: as before Attila 64's change
//    (other_games_defaults.hpp).
// T15 The screen-space Light Bounce's noise: new each frame while Ray Reconstruction denoises it, Temporal Smoothing on or off; without
//    it, Off stands still as the row says.
// T16 AMD FSR Ray Regeneration (R-2413): its bit in every trace of the setting, the Light Bounce after it reading the same word, the
//    reflections' lobe word with the trace; the rays off and on again send no trace without it; without the setting no bit of it. The
//    present gives the page's row its key on an AMD card.
// T17 The torches for the paths alone (R-2936): Shadows on / off x the row x the Light Bounce off, off the screen, path-traced, the light
//    draws' torches read back where the add-on reads them. In Attila 64 Shadows off + the row + path-traced, and Rays whatever the row
//    says: the helper gets the whole list and the row's bit, all other words as without the cure; every other cell, and the other
//    games: every word as without it.
// T19 (Attila 64) Every traced Global Illumination brings the sky from its second frame on, the game's ambient out with it, whatever the
//    denoiser, SHaRC, a saved ReSTIR PT or the player's own AO.
// T20 (Attila 64) No row for the sky; the AO's slider greyed, Strength hidden and 1 exactly while traced light brings the sky. addon.cpp's
//    own lines of the strength run (run.ps1 cuts them out of the file).
// T21 The Rays step's whole words: NVIDIA's one ray in Attila 64 (0 surfaces past the first, nothing shared, torches at the hit), the
//    other games' as before.
// T18 (Attila 64) The whole reflections from frame to frame (R-2757), by the reflection pass's own call: the first cube gives the split
//    once more, the next frame's lobe, marks and request are whole; a frame without a cube sends the split, the one after it has
//    today's lobe and no marks; a helper that refuses is not asked again, one log line; the late guides leave the normals
//    (normals_bent) only where the water was traced too: not with its row off, a depth no view can read, or a trace refused.
//    And their paths' Bounces: the row's 0 to 4, ReSTIR PT's own to 2, none without the paths.
// T30 (Attila 64) Sky Light (R-3362), by the Light Bounce's and the reflection pass's own calls: at Game's Look every request as before; at
//    NVIDIA's the Light Bounce asks for that sky with the side and the copy count of the cube its own sun draw reads, copied in it and once
//    a frame, from the row's first frame on, with new textures too, with and without a reflection pass, reflections off or on, at every
//    traced place of the slider; at a sun draw without a cube (the pass has one all the same), on the campaign map (its cube is as good a
//    picture, of another place), with a cube of 8 bits a colour, or with one larger than the textures (no cube and that one said once each
//    in the log): Game's Look and the page's word for it in that frame alone. The row at 0, shown at the traced places alone, back at 0 by RT/PT and by Reset, as the page's other rows.
// T33 (Attila 64) The game's fog in that sky (R-3362), reflections off or on: behind a frame that drew its fog the request has the fog's bit
//    beside the sky's words, a count newer by both copies, which the sun's draw makes, and the room for the fog's cube, with and without a
//    reflection pass, also for a sky of another side than the last frame's; without the fog in the last two frames, with a cube the sky's side
//    does not divide, or with the row Fog on Reflected and Bounced Light off: the sky's own words alone. Game's Look, chosen or for want of a
//    cube, keeps its own beside the bit. (What stands in the slices: tw_battle_fog's draw, step 7.)
// T25 (Attila 64) The Light Bounce alone by ReSTIR PT (the row ReSTIR PT with NRD, and its value 2, every denoiser): Ray Reconstruction / NRD /
//    Built-in x a saved ReSTIR PT x Shadows, every row it takes over turned on: the settings, the trace's and the bounce's whole words;
//    the first trace of a battle says that ReSTIR PT comes.
// T26 (Attila 64) It is refused (no room, by time, after a GPU reset, its pipelines never made): the player's rows and resolution are back, stay, and it is asked again
//    where it may run now: a new scene, another quality, room again, its pipelines made after all, running after all.
// T27 (Attila 64) The denoiser and the row changed in a running battle: 12 frames later each state's words are those of a battle that began
//    in it, and no frame asks the helper for ReSTIR PT where the settings do not.
// T28 (Attila 64) Shine, mirrors and water in the mode's paths (R-2060), frame after frame through both requests: the bounce asks for them
//    only behind a frame whose reflections were whole, with the two bits the helper wants, that frame's cube and the material of the row;
//    their haze only with that frame's fog and a cube of the same side, copied again; Ray Reconstruction starts again once at the row's change;
//    the water's rows, the samples and its guide are the paths' then, the saved ones stay.
// T29 (Attila 64) That row and the ones it takes over on the page.
// T36 (Attila 64) Reflections on Rough Surfaces: its row on the page, away where the paths bring the shine; the limit in both requests by the row's step,
//    the tester's row over it, none in either under the unified form; the bounce's only behind whole reflections and not at the game's look.
// T41 (Attila 64) Hit Materials' row: beside what reads them (a traced Light Bounce or ray-traced reflections, whatever the shadows are), its
//    note only behind 5 s of the helper's refusal, Light Through Leaves only while they are on. (Own test: our page.)
// T31 Every form of the Light Bounce's paths and the reflections' rays ask for the smoke, ReSTIR PT running or not, from their first frame on:
//    over the helper's own lines (run.ps1 cuts them out of rt_d3d12.hpp). The light without rays asks for none.
// T37 The older reuse of shared samples is gone (R-3741): its rows and steps not on the page, and no request follows a saved one of them, nor the
//    torches' light and shadows from those paths, at any denoiser; the words an older helper needs for NVIDIA's reuse always sent.
//    No NVIDIA room: settings and request words, no light.
// T38 The paths' torch rows only on the page of a host that has them.
// T32 Each of ReSTIR PT's kernels that build.ps1 says traces has its build for a scene with micromaps in the helper's list, the others none.
// T34 The place of the trace where the game's ambient occlusion pass runs (own test: our wiring into the game's frame, RTXPT makes its own).
//    Attila 64: rays that read the G-buffer's normal (ray-traced AO at Half Resolution under every denoiser, all of NRD's, Built-in's soft
//    sun) ask nothing at that pass and leave its picture alone (no post callback), and ask once at the first of two sun draws, behind
//    the game's decals; rays that read none (Ray Reconstruction with paths or with AO at every pixel, a hard sun) ask once at that pass.
//    The other games: always at that pass. Bar, written before the first run: every count of every cell exact, 3 frames each.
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
#include <format>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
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
static std::atomic_int split_lines = 0;  // the log's lines that the reflections stay on smooth surfaces
static std::atomic_int cube_lines = 0;  // the log's lines that Sky Light does not take the game's cube
static std::atomic_int no_room_lines = 0;  // the log's lines that a part of the shared set lies outside the card's memory

extern "C" __declspec(dllexport) const char* const NAME = "ReSTIR PT request test";
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char* text) {
  late_lines += (std::string_view(text).find("path tracing goes on without it") != std::string_view::npos ? 1 : 0);
  split_lines += (std::string_view(text).find("on smooth surfaces alone") != std::string_view::npos ? 1 : 0);
  cube_lines += (std::string_view(text).find("the game's sky cube is not taken") != std::string_view::npos ? 1 : 0);
  no_room_lines += (std::string_view(text).find("found no room in the graphics card's memory") != std::string_view::npos ? 1 : 0);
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
  uint32_t di = 0;
  uint32_t paths = 0;
  uint32_t restir = 0;
  uint32_t bounces = 0;  // the Light Bounce's and the reflections': the surfaces their paths go past the first
  uint32_t scale = 0;    // the Light Bounce's pixels a texel
  uint32_t scene = 0;
  uint32_t reflections = 0;
  float sun_softness = 0.f;
  uint32_t flags = 0;
  uint32_t light_count = 0;  // the nearest ones, with their shadows
  uint32_t list = 0;         // the whole list's length
  uint32_t list_flags = 0;
  uint32_t cube = 0;         // the sky's cube, texels across
  uint32_t cube_count = 0;   // its copies until then: the Light Bounce's and the reflections'
  float range = 0.f;
  float ambient_range = 0.f;
  bool operator==(const Words&) const = default;
  float strength = 0.f;
  float camera_range = 0.f;  // Bounced Light Distance
};
static std::mutex words_mutex;
static std::vector<Words> asked;
static std::atomic_uint32_t refused_kind = 0;  // rt_request it answers without a result (0: none)
static std::atomic_bool paths_run = false;     // its Light Bounce answers that ReSTIR PT ran
static std::atomic_bool no_room = false;       // its Light Bounce answers that the card has too little free memory for it
static std::atomic_bool paused = false;        // every answer of its: off until the game restarts
static std::atomic_uint32_t pipelines = 0;     // what its Light Bounce answers about ReSTIR PT's: RT_DI_OK_UNIFIED_MADE, _NEVER or neither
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
// One draw of the game's there. Whether something of ours waits behind it (its post callback).
static bool DrawAt(Scene* scene, Place place) {
  core::internal::runtime.sets_wait = false;  // Not in the wait for a new scene's meshes (tw_first_ray_pictures).
  auto* context = scene->context.Get();
  const D3D11_VIEWPORT viewport = {0.f, 0.f, static_cast<float>(WIDTH), static_cast<float>(HEIGHT), 0.f, 1.f};
  context->RSSetViewports(1, &viewport);
  Draw draw = {.cmd_list = &scene->cmd_list, .arguments = {.vertex_count = 3, .instance_count = 1}};
  bool waits = false;
  if (place == Place::AMBIENT_OCCLUSION) {
    context->PSSetShaderResources(twattila::ao_pass::internal::DEPTH_SLOT, 1, scene->depth.GetAddressOf());
    context->PSSetConstantBuffers(twattila::ao_pass::internal::CAMERA_SLOT, 1, scene->camera.GetAddressOf());
    waits = core::OnAmbientOcclusionDraw.template operator()<int>(draw).post_callback != nullptr;
  } else {
    static const twattila::light_bounce::SunDraw SUN_DRAW = {.camera_slot = 5};
    context->PSSetShaderResources(SUN_DRAW.gbuffer_slot + 3, 1, scene->depth.GetAddressOf());
    context->PSSetConstantBuffers(SUN_DRAW.camera_slot, 1, scene->camera.GetAddressOf());
    draw.callback_data = &SUN_DRAW;
    core::OnSunDraw.template operator()<twattila::light_bounce::SunDraw>(draw);
  }
  context->ClearState();
  return waits;
}

// The frame's trace, started at `place`: the ambient occlusion pass can leave it to the first sun draw (T34).
static void TraceAt(Scene* scene, Place place) {
  DrawAt(scene, place);
  if (place == Place::AMBIENT_OCCLUSION && core::internal::runtime.trace_left_frame == core::internal::runtime.frame) {
    DrawAt(scene, Place::SUN);
  }
}

// A battle's frames: the trace, the first sun draw's light, the Light Bounce. `stands`: the caller's history is of its last call.
struct Bounced {
  std::optional<Words> trace;
  std::optional<Words> bounce;
  bool held = false;
  bool ambient_out_before = false;  // the game's ambient left out by this frame's draws before the bounce, and by those after it
  bool ambient_out_after = false;
};
struct FrameIn {
  bool stands = true;
  uint32_t refuse = 0;
  bool reconstructing = true;
  bool nrd = false;  // the present before it asks NRD (NrdAsked: no Ray Reconstruction, the row on)
  uint32_t scale = 1;  // the bounce's pixels a texel
  ID3D11ShaderResourceView* sky = nullptr;  // the cube its sun draw reads
};
static Bounced BounceFrame(Scene* scene, const FrameIn& in) {
  if (in.nrd) {
    bridge_api::bridge.reconstructing = false;
  }
  Present(scene);
  bridge_api::bridge.reconstructing = in.reconstructing;
  refused_kind.store(in.refuse);
  TraceAt(scene, Place::AMBIENT_OCCLUSION);
  {
    const std::unique_lock lock(core::internal::runtime.mutex);
    core::internal::runtime.sun_frame = core::internal::runtime.frame;
  }
  Bounced out = {.held = in.stands, .ambient_out_before = core::internal::PathsReplaceAmbientNow()};
  core::internal::TraceLightBounce(scene->context.Get(), scene->prepared.Get(), WIDTH / in.scale, HEIGHT / in.scale, in.scale, scene->traced.Get(), in.stands, &out.held, {.sky = in.sky});
  out.ambient_out_after = core::internal::PathsReplaceAmbientNow();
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
    runtime.bounce_pt_ask_frame = UINT64_MAX;
    runtime.bounce_pt_until = 0;
    runtime.bounce_pt_tick = 0;
    runtime.bounce_pt_full_asks = 0;
    runtime.bounce_pt_form = {};
    runtime.bounce_pt_short = false;
    runtime.bounce_pt_late = false;
    runtime.frame += 1000;
  }
  core::internal::bounce_pt_full.store(true);
  bridge.failed = false;
  bridge.pending = false;
  bridge.reconstructing = true;
  bridge.reconstruction_answered = true;
  bridge.shared->rt_di_ok = 0;
  paths_run.store(false);
  no_room.store(false);
  paused.store(false);
  pipelines.store(0);
  torches = false;
  scene->settings = {.sun_shadows = true, .light_bounce = true, .path_tracing = true, .path_ambient = true, .local_lights = true, .torch_di = true,
                     .unified = true, .unified_quality = 2, .unified_range = 1};
  Present(scene);
}

static bool TraceWords(Scene* scene) {
  for (uint32_t input = 0; input < 8; ++input) {
    torches = (input & 1) != 0;
    scene->settings.unified = (input & 2) != 0;
    scene->settings.torch_quality = 1 + (input >> 1);  // each step once, told with the torches alone
    scene->settings.torch_lists = 2;    // Ultra too, for NVIDIA's NEE-AT, which sleeps in the mode
    const bool cut = (input & 4) != 0;
    // The frames before: a camera at rest (a jump right after a jump is a fast camera, not a cut), the light draws' list.
    for (int frame = 0; frame < 10; ++frame) {
      Present(scene, 0.f);
      TraceAt(scene, Place::AMBIENT_OCCLUSION);
    }
    Present(scene, cut ? 5000.f : 0.f);
    TraceAt(scene, Place::AMBIENT_OCCLUSION);
    const uint32_t mode = (torches ? (bridge_api::RT_DI_LIGHTS | ((1u + (input >> 1)) << bridge_api::RT_DI_TORCH_QUALITY_SHIFT)
                                      | (scene->settings.unified ? 0u : (2u << bridge_api::RT_DI_TORCH_LISTS_SHIFT)))
                                   : 0u) | (scene->settings.unified ? MODE : 0u);
    const auto trace = Asked(1);
    EXPECT(trace.has_value());
    if (tw_unified_mutant == 0) std::printf("  torches %u, mode %u, cut %u: rt_di_flags 0x%X\n", input & 1, (input >> 1) & 1, input >> 2, trace->di);
    EXPECT(trace->di == (mode | (cut ? bridge_api::RT_DI_RESET : 0u)));
    EXPECT((trace->scene & bridge_api::RT_SCENE_RESET) == (cut ? bridge_api::RT_SCENE_RESET : 0u));
  }
  // A set's first trace, before Ray Reconstruction has answered: the whole mode is announced, not asked; behind the answer the other way
  // round; without the denoiser, the paths or the row, or refused: neither (R-2987).
  torches = false;
  auto& bridge = bridge_api::bridge;
  const core::Settings settings = scene->settings;
  struct First {
    const char* what;
    bool unified = true;
    bool paths = true;
    bool chosen = true;
    bool answered = false;
    bool reconstructing = false;
    uint32_t want = 0;
  };
  bool right = true;
  for (const First& first : {First{.what = "a set's first trace", .want = bridge_api::RT_DI_UNIFIED_EXPECTED},
                             First{.what = "Ray Reconstruction runs", .answered = true, .reconstructing = true, .want = MODE},
                             First{.what = "it was refused", .answered = true},
                             First{.what = "it is not chosen", .chosen = false},
                             First{.what = "no path tracing", .paths = false},
                             First{.what = "the row is off", .unified = false}}) {
    scene->settings.unified = first.unified;
    scene->settings.path_tracing = first.paths;
    scene->settings.ray_reconstruction = first.chosen;
    // At rest, so that no cut is told.
    for (int frame = 0; frame < 10; ++frame) {
      Present(scene, 0.f);
      bridge.reconstruction_answered = first.answered;
      bridge.reconstructing = first.reconstructing;
      TraceAt(scene, Place::AMBIENT_OCCLUSION);
    }
    const auto trace = Asked(1);
    const uint32_t di = (trace.has_value() ? trace->di : UINT32_MAX);
    right = right && di == first.want;
    if (tw_unified_mutant == 0) std::printf("  %s: rt_di_flags 0x%X (want 0x%X)\n", first.what, di, first.want);
  }
  bridge.reconstruction_answered = true;
  bridge.reconstructing = true;
  scene->settings = settings;
  return right;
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
    sliders.path_short_range = on(4);
    sliders.reflections = 1.f;
    sliders.reflection_reuse = static_cast<float>((set >> 5) & 3u);
    if (sliders.reflection_reuse > 1.f) continue;
    sliders.light_bounce_resolution = on(7);
#if !defined(RENODX_TW_TRACED_GI_FORM)
    sliders.path_kept_cube = on(8);
#endif
    sliders.path_torch_light = on(9);
    sliders.light_bounce = 2.f;
#if !defined(RENODX_TW_TRACED_GI_FORM)
    sliders.path_ambient = 1.f;
#endif
    sliders.path_bounces = 1.f + on(6);
    sliders.unified_bounces = 1.f + static_cast<float>((set >> 2) % 3);
    sliders.unified_quality = static_cast<float>(set % 3);
    sliders.unified_range = static_cast<float>(set % 4);
    sliders.no_caustics = on(3);
    sliders.water_in_light = static_cast<float>((set >> 3) % 3);
    sliders.pt_fallback = static_cast<float>((set >> 4) % 3);
#if defined(RENODX_TW_TRACED_GI_FORM)
    sliders.bounce_camera_range = 50.f * on(4);
#endif
    sliders.torch_quality = static_cast<float>(set % 5);
    const auto map = [&] { return core::SettingsOf(sliders, aa_sliders, 1.f); };
    core::Settings want = map();
    EXPECT(want.no_caustics == (sliders.no_caustics != 0.f));
    // Water in Bounced Light: by Path Tracing Quality, bent at Ultra alone, unless the row says it.
    EXPECT(want.water_bent == ((sliders.water_in_light == 0.f) ? sliders.unified_quality == 2.f : sliders.water_in_light == 2.f));
    // Light Reuse in New Areas: by Path Tracing Quality, on at Fast alone, unless the row says it.
    EXPECT(want.pt_fallback == ((sliders.pt_fallback == 0.f) ? sliders.unified_quality == 0.f : sliders.pt_fallback == 1.f));
#if defined(RENODX_TW_TRACED_GI_FORM)
    EXPECT(want.bounce_camera_range == sliders.bounce_camera_range);
#endif
    EXPECT(!want.unified && want.torch_quality == set % 5);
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
    // The paths without the sky: the row off, in Attila 64 (no row) a game whose ambient light is not known.
#if defined(RENODX_TW_TRACED_GI_FORM)
    core::internal::ambient_cube = 0;
#else
    sliders.path_ambient = 0.f;
#endif
    plain = map();
    sliders.unified = 1.f;
    const bool without_sky = (map() == plain && !plain.path_ambient);
#if defined(RENODX_TW_TRACED_GI_FORM)
    core::internal::ambient_cube = 1;
#else
    sliders.path_ambient = 1.f;
#endif
    EXPECT(without_sky);
    // On: the rows it takes over, every other as set.
    want.unified = true;
    want.unified_quality = std::array{1u, 0u, 2u}[set % 3];
    want.unified_range = set % 4;
    want.path_bounces = 1u + ((set >> 2) % 3u);
    want.torch_di = true;
    want.local_lights = true;  // also where Shadows is not Ray-Traced
    want.lights_collected = true;
    want.path_torch_light = true;
    want.path_short_range = false;
    want.reflection_reuse = false;
#if defined(RT_LIGHT_LIST)
    want.torches_on_surfaces = true;  // its own, every one, whatever Path-Traced Torch Light says
    want.all_lights = true;
#endif
    EXPECT(map() == want);
  }
  // Far Water From Waves: beside the whole reflections alone, whose sky a river's rays bring; in ReSTIR PT too, whose water pass draws
  // the same facets. Without water reflections the row changes nothing. Whole, no reuse is asked, whatever the row says.
  static constexpr std::array<uint8_t, 1> ANY_COPY = {};
  auto& copy = core::internal::host.environment_copy;
  const auto host_copy = copy;
  const auto row_right = [&](float reuse, bool whole) -> bool {
    copy = (whole ? std::span<const uint8_t>(ANY_COPY) : std::span<const uint8_t>());
    core::Sliders sliders;
    sliders.light_bounce = 2.f;
#if !defined(RENODX_TW_TRACED_GI_FORM)
    sliders.path_ambient = 1.f;
#endif
    sliders.reflections = 1.f;
    sliders.water_reflections = 1.f;
    sliders.reflection_reuse = reuse;
    const auto with = [&](float far_water) {
      sliders.far_water = far_water;
      return core::SettingsOf(sliders, aa_sliders, 1.f);
    };
    core::Settings want = with(0.f);
    EXPECT(!want.far_water && want.reflection_reuse == (!whole && reuse == 1.f));
    want.far_water = whole;
    EXPECT(with(1.f) == want);
    want.flat_water = whole;  // Flatter Waves: the same request, another build of the water
    EXPECT(with(2.f) == want);
    sliders.unified = 1.f;
    want = with(0.f);
    EXPECT(!want.far_water && want.unified && !with(1.f).reflection_reuse);
    want.far_water = whole;
    EXPECT(with(1.f) == want);
    want.flat_water = whole;
    EXPECT(with(2.f) == want);
    sliders.unified = 0.f;
    sliders.water_reflections = 0.f;
    EXPECT(with(1.f) == with(0.f) && with(2.f) == with(0.f));
    return true;
  };
  bool rows_right = true;
  for (const float reuse : {0.f, 1.f}) {
    for (const bool whole : {false, true}) rows_right &= row_right(reuse, whole);
  }
  copy = host_copy;
  EXPECT(rows_right);
  // Coloured Shadows: the sun's straight ray through cloth only where no path runs: a path brings the cloth's glow.
  static const std::array<core::SceneShader, 1> CLOTH = {core::SceneShader{.thin = true}};
  const auto shaders = std::exchange(core::internal::scene_shaders, std::span<const core::SceneShader>(CLOTH));
  const bool cloth_right = [&] {
    core::Sliders sliders;
    sliders.sun_shadows = 1.f;
    for (const float unified : {0.f, 1.f}) {
      sliders.unified = unified;
      for (const float light_bounce : {0.f, 1.f, 2.f}) {
        sliders.light_bounce = light_bounce;
        EXPECT(core::SettingsOf(sliders, aa_sliders, 1.f).coloured_shadows == !core::PathsTraced(sliders));
        EXPECT(core::SettingsOf(sliders, aa_sliders, 0.f).coloured_shadows);  // Light Bounce at 0 %: no path runs
      }
    }
    EXPECT(core::PathsTraced(sliders));
    sliders.light_bounce = 0.f;
    sliders.coloured_shadows = 0.f;
    EXPECT(!core::SettingsOf(sliders, aa_sliders, 1.f).coloured_shadows);
    return true;
  }();
  core::internal::scene_shaders = shaders;
  EXPECT(cloth_right);
#if defined(RENODX_TW_TRACED_GI_FORM)
  // Fewer Rays by DLSS Mode: for Path Tracing's own paths under Ray Reconstruction, whose picture comes before the tone mapper.
  namespace upscaler = twattila::anti_aliasing::internal;
  static const std::array<twattila::anti_aliasing::SceneReader, 1> READER = {};
  const auto readers = std::exchange(upscaler::scene_readers.readers, std::span<const twattila::anti_aliasing::SceneReader>());
  const bool fewer_right = [&] {
    core::Sliders sliders;
    sliders.paths_by_dlss = 1.f;
    sliders.light_bounce = 2.f;
    aa_sliders.dlss_input = 0.f;  // before the tone mapper, Attila's own
    EXPECT(!core::SettingsOf(sliders, aa_sliders, 1.f).preset_paths);
    upscaler::scene_readers.readers = READER;
    EXPECT(core::SettingsOf(sliders, aa_sliders, 1.f).preset_paths);
    sliders.light_bounce = 1.f;
    EXPECT(core::SettingsOf(sliders, aa_sliders, 1.f).path_one_ray && !core::SettingsOf(sliders, aa_sliders, 1.f).preset_paths);
    sliders.light_bounce = 2.f;
    aa_sliders.ray_reconstruction = 0.f;
    const bool without = core::SettingsOf(sliders, aa_sliders, 1.f).preset_paths;
    aa_sliders.ray_reconstruction = 1.f;
    EXPECT(!without);
    sliders.paths_by_dlss = 0.f;
    EXPECT(!core::SettingsOf(sliders, aa_sliders, 1.f).preset_paths);
    return true;
  }();
  upscaler::scene_readers.readers = readers;
  EXPECT(fewer_right);
#endif
  return true;
}

// The sky map's form that a bounce request with the paths' sky carries (R-2383): Attila 64's alone.
static uint32_t SkyForm(uint32_t paths) {
  return (ATTILA64 && (paths & bridge_api::RT_PATH_AMBIENT) != 0u) ? (1u << bridge_api::RT_RESTIR_SKY_FORM_SHIFT) : 0u;
}

static bool BattleStart(Scene* scene) {
  constexpr uint32_t ASK = bridge_api::RT_RESTIR_UNIFIED | (2u << bridge_api::RT_RESTIR_UNIFIED_QUALITY_SHIFT) | (1u << bridge_api::RT_RESTIR_UNIFIED_RANGE_SHIFT);
  const auto mode = [](const Bounced& frame) { return frame.trace.has_value() && frame.trace->di == MODE && frame.bounce.has_value() && frame.bounce->restir == (ASK | SkyForm(frame.bounce->paths)); };
  const auto sky = [](const Bounced& frame) { return frame.bounce.has_value() ? (frame.bounce->paths & SKY) : 0u; };
  const Bounced first = BounceFrame(scene, {.stands = false});
  EXPECT(mode(first) && sky(first) == 0u && !first.held);
  const Bounced second = BounceFrame(scene, {});
  EXPECT(mode(second) && sky(second) == SKY && second.held);
  const Bounced third = BounceFrame(scene, {});
  EXPECT(mode(third) && sky(third) == SKY && !third.held);
  // Path Tracing without Caustics and Bounced Light Distance (in the game's units on the campaign map), each as its row says.
  EXPECT(third.bounce->camera_range == 0.f);
  scene->settings.no_caustics = true;
  scene->settings.bounce_camera_range = 50.f;
  const Bounced without_caustics = BounceFrame(scene, {});
  scene->settings.no_caustics = false;
  const float metre = std::exchange(core::internal::host.campaign_metre, 0.25f);
  twattila::frame_history::campaign_frames.store(1);
  const float on_the_map = 50.f * core::internal::RangeScale();
  twattila::frame_history::campaign_frames.store(0);
  core::internal::host.campaign_metre = metre;
  scene->settings.bounce_camera_range = 0.f;
  EXPECT(without_caustics.bounce.has_value() && without_caustics.bounce->restir == (ASK | SkyForm(without_caustics.bounce->paths) | bridge_api::RT_RESTIR_NO_CAUSTICS)
         && without_caustics.bounce->camera_range == 50.f && on_the_map == 12.5f);
  // Light Reuse in New Areas: its bit alone.
  scene->settings.pt_fallback = true;
  const Bounced reuses = BounceFrame(scene, {});
  scene->settings.pt_fallback = false;
  EXPECT(reuses.bounce.has_value() && reuses.bounce->restir == (ASK | SkyForm(reuses.bounce->paths) | bridge_api::RT_RESTIR_PT_FALLBACK));
  // Water in Bounced Light: its bit alone, in the paths' request.
  scene->settings.water_bent = true;
  const Bounced bent = BounceFrame(scene, {});
  scene->settings.water_bent = false;
  EXPECT(bent.bounce.has_value() && bent.bounce->restir == (ASK | SkyForm(bent.bounce->paths) | bridge_api::RT_RESTIR_WATER_BENT));
  // A refused trace: no bounce asked; the next frame goes on with the sky.
  const Bounced refused = BounceFrame(scene, {.refuse = 1});
  EXPECT(refused.trace.has_value() && !refused.bounce.has_value());
  const Bounced after = BounceFrame(scene, {});
  EXPECT(mode(after) && sky(after) == SKY);
  // A refused bounce.
  BounceFrame(scene, {.refuse = 2});
  const Bounced again = BounceFrame(scene, {});
  EXPECT(mode(again) && sky(again) == SKY);
  // Ray Reconstruction not running: neither word asks the mode, nor starts its sky (in Attila 64 every traced bounce has it).
  const Bounced without = BounceFrame(scene, {.reconstructing = false});
  EXPECT(without.trace.has_value() && without.trace->di == 0u && without.bounce.has_value() && without.bounce->restir == SkyForm(without.bounce->paths) && sky(without) == (ATTILA64 ? SKY : 0u));
  // A trace asked without the mode (Ray Reconstruction back after it): the bounce does not ask it either.
  Present(scene);
  bridge_api::bridge.reconstructing = false;
  TraceAt(scene, Place::AMBIENT_OCCLUSION);
  bridge_api::bridge.reconstructing = true;
  bool held = true;
  core::internal::TraceLightBounce(scene->context.Get(), scene->prepared.Get(), WIDTH, HEIGHT, 1, scene->traced.Get(), true, &held);
  const auto late = Asked(2);
  EXPECT(late.has_value() && late->restir == SkyForm(late->paths));
  // Forty frames without a bounce: the game's ambient light is back, so the sky waits until the frame before can be shown
  // again (HeldAfterSkyFrames), and never comes on top of it.
  for (int frame = 0; frame < 20; ++frame) BounceFrame(scene, {});
  EXPECT(core::internal::runtime.path_ambient_on);
  for (int frame = 0; frame < 40; ++frame) Present(scene);
  int waits = 0;
  Bounced back = BounceFrame(scene, {});
  for (; sky(back) == 0u && waits < 60; ++waits) {
    EXPECT(mode(back) && !back.held);
    back = BounceFrame(scene, {});
  }
  EXPECT(waits > 0 && waits <= static_cast<int>(core::internal::HeldAfterSkyFrames(19.f)) + 1 && sky(back) == SKY && back.held);
  // The mode off: 150 frames as before, no cube. Attila 64's own: SkyAlways.
  if (ATTILA64) return true;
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

#if defined(RENODX_TW_TRACED_GI_FORM)
// Attila 64: every traced Global Illumination brings the sky from the second frame on and the game's flat ambient is out with it,
// whatever the rest is set to [NV: RTXPT 1.9.0 IntroSample.cpp:1151-1153, DeferredLightingCombine.hlsl:48-50]. In each frame the
// draws before the bounce and those after it left the game's ambient out exactly when the bounce on screen holds the sky:
// never both, never neither.
static bool SkyAlways(Scene* scene) {
  constexpr int FRAMES = 40;
  twattila::feature_settings::AaSliders aa_sliders;
  aa_sliders.method = 5.f;
  for (uint32_t set = 0; set < 64; ++set) {
    const auto on = [set](uint32_t bit) { return ((set >> bit) & 1u) != 0u ? 1.f : 0.f; };
    core::Sliders sliders;
    sliders.sun_shadows = 1.f;
    sliders.light_bounce = 1.f + on(0);
    aa_sliders.ray_reconstruction = on(1);
    sliders.unified = on(2);
    sliders.sharc = on(3);
    const bool nrd = on(5) != 0.f;
    if (nrd && aa_sliders.ray_reconstruction != 0.f) continue;  // NVIDIA runs one of the two
    sliders.denoiser = (nrd || aa_sliders.ray_reconstruction != 0.f) ? 1.f : 0.f;
    sliders.ambient_occlusion = on(4);  // the player's own method: waits, never on top of the paths' sky
    Restart(scene);
    scene->settings = core::SettingsOf(sliders, aa_sliders, 1.f);
    EXPECT(scene->settings.path_ambient && scene->settings.path_kept_cube && !scene->settings.ambient_occlusion);
    Present(scene);
    bool sky_shown = false;
    for (int frame = 0; frame < FRAMES; ++frame) {
      const Bounced now = BounceFrame(scene, {.stands = frame != 0, .reconstructing = aa_sliders.ray_reconstruction != 0.f, .nrd = nrd});
      EXPECT(now.bounce.has_value() && ((now.bounce->paths & bridge_api::RT_PATH_NRD) != 0u) == nrd);
      const uint32_t sky = now.bounce->paths & SKY;
      EXPECT(sky == (frame == 0 ? 0u : SKY));
      EXPECT(now.held == (frame == 1));
      if (!now.held) {
        sky_shown = (sky == SKY);
      }
      EXPECT(now.ambient_out_before == sky_shown && now.ambient_out_after == sky_shown);
    }
    // The helper's scene made again: the game's ambient is back at once, the sky within HeldAfterSkyFrames, not 150 frames.
    ++bridge_api::bridge.shared->rt_device;
    int waits = 0;
    Bounced back = BounceFrame(scene, {.reconstructing = aa_sliders.ray_reconstruction != 0.f, .nrd = nrd});
    EXPECT(!back.ambient_out_before && !back.ambient_out_after && back.bounce.has_value() && (back.bounce->paths & SKY) == 0u);
    for (; (back.bounce->paths & SKY) == 0u && waits < FRAMES; ++waits) {
      EXPECT(!back.ambient_out_before && !back.ambient_out_after);
      back = BounceFrame(scene, {.reconstructing = aa_sliders.ray_reconstruction != 0.f, .nrd = nrd});
      EXPECT(back.bounce.has_value());
    }
    EXPECT(waits <= static_cast<int>(core::internal::HeldAfterSkyFrames(19.f)) + 1 && (back.bounce->paths & SKY) == SKY && back.held);
  }
  // Nothing traced: the game's ambient light and the player's own AO.
  core::Sliders sliders;
  sliders.ambient_occlusion = 1.f;
  aa_sliders.ray_reconstruction = 1.f;
  for (const auto& [light_bounce, strength] : {std::pair{0.f, 1.f}, std::pair{1.f, 0.f}, std::pair{2.f, 0.f}}) {
    sliders.light_bounce = light_bounce;
    const core::Settings none = core::SettingsOf(sliders, aa_sliders, strength);
    EXPECT(!none.path_ambient && none.ambient_occlusion);
  }
  sliders.light_bounce = 2.f;
  aa_sliders.method = 0.f;
  EXPECT(!core::SettingsOf(sliders, aa_sliders, 1.f).path_ambient);
  return true;
}
#else
static bool SkyAlways(Scene* /*scene*/) { return true; }
#endif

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

static bool TracePlace(Scene* scene) {
  struct Cell {
    const char* name;
    core::Settings settings;
    bool reconstructing;
    bool reads_normal;
  };
  const std::array<Cell, 10> cells = {{
      {"AO at half resolution, Ray Reconstruction", {.ambient_occlusion = true, .ambient_half = true}, true, true},
      {"AO at half resolution, NRD", {.ambient_occlusion = true, .ambient_half = true, .nrd = true}, false, true},
      {"AO at half resolution, Built-in", {.ambient_occlusion = true, .ambient_half = true}, false, true},
      {"AO at every pixel, NRD", {.ambient_occlusion = true, .nrd = true}, false, true},
      {"AO at every pixel, Ray Reconstruction", {.ambient_occlusion = true}, true, ATTILA64},
      {"AO at every pixel, Built-in", {.ambient_occlusion = true}, false, false},
      {"the soft sun, Built-in", {.sun_shadows = true, .sun_softness = 0.5f}, false, true},
      {"a hard sun, Built-in", {.sun_shadows = true, .sun_softness = 0.f}, false, false},
      {"the sun and the paths, NRD", {.sun_shadows = true, .light_bounce = true, .path_tracing = true, .path_ambient = true, .nrd = true}, false, true},
      {"the sun and the paths, Ray Reconstruction", {.sun_shadows = true, .light_bounce = true, .path_tracing = true, .path_ambient = true}, true, false},
  }};
  const auto traces = [] {
    const std::unique_lock lock(words_mutex);
    return std::ranges::count(asked, 1u, &Words::kind);
  };
  // The request says that this frame's guides are there wherever its rays read their normal.
  const bool before = std::exchange(core::internal::host.guides_before_trace, true);
  const auto written = std::exchange(core::internal::host.guides_written, [] { return true; });
  bool told = true;
  for (const Cell& cell : cells) {
    scene->settings = cell.settings;
    bridge_api::bridge.reconstructing = cell.reconstructing;
    Present(scene);
    TraceAt(scene, Place::SUN);
    const std::optional<Words> trace = Asked(1);
    told = told && trace.has_value() && ((trace->scene & bridge_api::RT_SCENE_AO_GUIDES) != 0u) == cell.reads_normal;
  }
  core::internal::host.guides_before_trace = before;
  core::internal::host.guides_written = written;
  EXPECT(told);
  for (const Cell& cell : cells) {
    scene->settings = cell.settings;
    bridge_api::bridge.reconstructing = cell.reconstructing;
    const bool left = ATTILA64 && cell.reads_normal;
    for (int frame = 0; frame < 3; ++frame) {
      Present(scene);
      const bool waits = DrawAt(scene, Place::AMBIENT_OCCLUSION);
      const auto at_pass = traces();
      DrawAt(scene, Place::SUN);
      const auto at_sun = traces();
      DrawAt(scene, Place::SUN);
      const auto after = traces();
      if (tw_unified_mutant == 0 && frame == 0) {
        std::printf("  %s: %lld at the pass, %lld at the first sun draw, %lld at the second, a picture of ours over the pass's %u\n", cell.name, static_cast<long long>(at_pass),
                    static_cast<long long>(at_sun - at_pass), static_cast<long long>(after - at_sun), waits ? 1u : 0u);
      }
      EXPECT(at_pass == (left ? 0 : 1) && at_sun == 1 && after == 1);
      EXPECT(waits == (cell.settings.ambient_occlusion && !left));
    }
  }
  return true;
}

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
  const bool for_colours = cache_asked();
  scene->settings.reflections = true;
  const bool for_reflections = cache_asked();
  scene->settings.reflections = false;
  scene->settings.sharc = false;
  EXPECT(for_colours && for_reflections);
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
  // Its pipelines could not be made: not getting ready either.
  pipelines.store(bridge_api::RT_DI_OK_UNIFIED_NEVER);
  BounceFrame(scene, {});
  BounceFrame(scene, {});
  const core::UnifiedState never_made = core::UnifiedStateNow();
  pipelines.store(0);
  {
    const std::unique_lock lock(core::internal::runtime.mutex);
    core::internal::runtime.unified_ready_tick = GetTickCount64();
  }
  EXPECT(after_reset == PAUSED && never_made == FALLS_BACK);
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
  EXPECT(core::UnifiedStateNow() == FALLS_BACK && late_lines.load() == 1);
  // The Light Bounce alone by ReSTIR PT, with NRD: the same lines.
  Restart(scene);
  scene->settings.unified = false;
  scene->settings.torch_di = false;
  scene->settings.bounce_pt = true;
  scene->settings.bounce_pt_full = true;
  constexpr FrameIn WITH_NRD = {.reconstructing = false, .nrd = true};
  BounceFrame(scene, WITH_NRD);
  BounceFrame(scene, WITH_NRD);
  const core::UnifiedState starts = core::UnifiedStateNow();
  paths_run.store(true);
  BounceFrame(scene, WITH_NRD);
  BounceFrame(scene, WITH_NRD);
  const core::UnifiedState runs = core::UnifiedStateNow();
  paths_run.store(false);
  return starts == GETTING_READY && runs == RUNS;
}

// The page's settings over sliders of its own (Page::Apply, as an add-on with every place).
struct PageRows {
  twattila::feature_settings::SssSliders shadows;
  twattila::feature_settings::AaSliders aa = {.method = 5.f, .ray_reconstruction = 1.f};
  core::Sliders rays;
  float ssao_mode = 0.f;
  float strength = 1.f;
  float hierarchical = 0.f;
  float hit_materials = 0.f;
  std::vector<renodx::utils::settings::Setting*> settings;
  page::Bindings bindings;
};
// `torches`: the host has the paths' torch rows.
static PageRows& Page(bool with_river_mirror = true, bool fresh = false, bool torches = true) {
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
    // addon.cpp's own row and lighting_settings.hpp's, in Attila 64 alone.
    if (ATTILA64) {
      // rt_scene.hpp's form of the row with TWATTILA_HIT_MATERIALS, which this program is built without: no visibility of its own.
      (*std::ranges::find(rows.settings, std::string("RayTracedLeafLight"), &renodx::utils::settings::Setting::key))->is_visible = [] { return true; };
      static float msaa_pixel = 1.f;
      rows.settings.push_back(new renodx::utils::settings::Setting{.key = "light_bounce_msaa_pixel", .binding = &msaa_pixel, .label = "MSAA", .section = feature::AA_SECTION});
      rows.settings.push_back(new renodx::utils::settings::Setting{.key = "RayTracedReflectionFog", .binding = &rows.rays.reflection_fog, .label = "Fog", .section = feature::AA_SECTION});
    }
    auto& bindings = rows.bindings;
    bindings.aa = &rows.aa;
    bindings.sss = &rows.shadows;
    bindings.rt = &rows.rays;
    bindings.ssao_mode = &rows.ssao_mode;
    bindings.light_bounce_strength = &rows.strength;
    bindings.ssr_hierarchical = &rows.hierarchical;
    bindings.has_amd_reflections = ATTILA64;
    bindings.path_torches = torches;
    bindings.torch_di = true;
    bindings.unified = true;
    bindings.river_mirror = with_river_mirror;
    bindings.rays_hit_materials = (ATTILA64 ? &rows.hit_materials : nullptr);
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
        const float saved_ambient = rows.rays.ambient_occlusion;
        page::ChooseGi(b, to);
        EXPECT(page::GiMethodOf(b) == to);
        EXPECT((rows.rays.unified != 0.f) == (to == page::GI_UNIFIED));
        EXPECT(to >= page::GI_FIRST_PATHS || page::AoMethodOf(b) != page::AO_PATHS);
        if (ATTILA64 && to == page::GI_RAYS) EXPECT(page::AoMethodOf(b) == page::AO_PATHS && rows.rays.light_bounce == 1.f);
        if (to == page::GI_UNIFIED) EXPECT(page::AoMethodOf(b) == page::AO_PATHS && (ATTILA64 || rows.rays.ambient_occlusion == 0.f) && rows.rays.light_bounce == 2.f);
        // Attila 64: the saved AO method waits under traced light [NV: RTXPT 1.9.0 IntroSampleUI.cpp:392-411].
        if (ATTILA64) EXPECT(rows.rays.ambient_occlusion == saved_ambient);
      }
    }
    page::ChooseGi(b, page::GI_UNIFIED);
    page::ChooseAo(b, ao);
    // Attila 64: the two choices are independent, as NVIDIA's [RTXPT 1.9.0 IntroSampleUI.cpp:392-411].
    const bool stays = ATTILA64 || ao == page::AO_PATHS;
    EXPECT(page::GiMethodOf(b) == (stays ? page::GI_UNIFIED : page::GI_PATHS));
    EXPECT((rows.rays.unified != 0.f) == stays);
  }
  page::ChooseGi(b, page::GI_UNIFIED);
  page::Bindings other_game = b;
  other_game.unified = false;
  EXPECT(page::GiMethodOf(other_game) == page::GI_PATHS);
  page::ChooseGi(other_game, page::GI_RAYS);
  return rows.rays.unified == 1.f;
}

// Steady Bounce Light's row: none in Attila 64, its neighbour looked at twice there.
static constexpr const char* KEPT_CUBE_ROW = ATTILA64 ? "RayTracedPathTorchLight" : "RayTracedPathKeptCube";

// Rays a Pixel's three rows, each only where its number is read (graphics_page.hpp `rays_settings`).
static bool RaysAPixelRows() {
  static constexpr std::array<uint8_t, 1> ANY_COPY = {};
  PageRows& rows = Page();
  const auto shown = [&](const char* key) { return (*std::ranges::find(rows.settings, std::string(key), &renodx::utils::settings::Setting::key))->is_visible(); };
  const core::Sliders rays_before = rows.rays;
  const auto copy = std::exchange(core::internal::host.environment_copy, std::span<const uint8_t>(ANY_COPY));
  rows.aa.method = 5.f;
  rows.aa.ray_reconstruction = 1.f;
  struct Case {
    const char* what;
    int gi;
    int ao;
    float strength;     // of the Light Bounce, its method saved
    float reflections;
    std::array<bool, 3> rows;  // Ray-Traced AO, Reflections, Global Illumination
  };
  bool as_expected = true;
  for (const Case& saved : {
           Case{"ReSTIR PT with Ray Reconstruction", page::GI_UNIFIED, page::AO_PATHS, 1.f, 1.f, {false, false, false}},
           Case{"ReSTIR GI", page::GI_PATHS, page::AO_PATHS, 1.f, 1.f, {false, true, true}},
           Case{"Rays", page::GI_RAYS, page::AO_RAYS, 1.f, 1.f, {!ATTILA64, true, true}},
           Case{"the ambient occlusion alone by rays", page::GI_OFF, page::AO_RAYS, 0.f, 1.f, {true, true, false}},
           Case{"Strength 0 with ReSTIR GI saved, the ambient occlusion by rays", page::GI_PATHS, page::AO_RAYS, 0.f, 1.f, {true, true, false}},
           Case{"ReSTIR GI, the reflections off", page::GI_PATHS, page::AO_PATHS, 1.f, 0.f, {false, true, true}},
       }) {
    page::ChooseGi(rows.bindings, saved.gi);
    page::ChooseAo(rows.bindings, saved.ao);
    rows.strength = saved.strength;
    rows.rays.reflections = saved.reflections;
    for (const float output_rays : {0.f, 4.f}) {
      rows.rays.output_rays = output_rays;
      for (const bool opened : {false, true}) {
        tw_more_options_open = opened;
        const std::array now = {shown("RayTracingRaysAmbient"), shown("RayTracingRaysReflections"), shown("RayTracingRaysPaths")};
        const bool right = now == (opened && output_rays != 0.f ? saved.rows : std::array<bool, 3>{});
        if (!right && tw_unified_mutant == 0) std::printf("  Rays a Pixel, %s: AO %d, Reflections %d, Global Illumination %d\n", saved.what, now[0], now[1], now[2]);
        as_expected = as_expected && right;
      }
    }
  }
  tw_more_options_open = false;
  rows.strength = 1.f;
  rows.rays = rays_before;
  core::internal::host.environment_copy = copy;
  return as_expected;
}

// Opacity Micromaps (Leaves) is no grey row while anything traced runs, the reflections alone too.
static bool LeavesRow() {
  PageRows& rows = Page();
  const auto& row = **std::ranges::find(rows.settings, std::string("RayTracedLeafMicromaps"), &renodx::utils::settings::Setting::key);
  const core::Sliders rays_before = rows.rays;
  rows.aa.method = 5.f;
  bool as_expected = true;
  for (float core::Sliders::* const traced : {&core::Sliders::sun_shadows, &core::Sliders::ambient_occlusion, &core::Sliders::light_bounce, &core::Sliders::reflections}) {
    rows.rays.sun_shadows = rows.rays.ambient_occlusion = rows.rays.light_bounce = rows.rays.reflections = 0.f;
    as_expected = as_expected && !row.is_enabled();
    rows.rays.*traced = 1.f;
    as_expected = as_expected && row.is_enabled();
  }
  rows.rays = rays_before;
  return as_expected;
}

// Sorted rays' row and the micromaps' three: gone where the helper says that the card can't, each by its own bit; an older helper says neither.
static bool RefusedRows() {
  PageRows& rows = Page();
  const auto shown = [&](const char* key) { return (*std::ranges::find(rows.settings, std::string(key), &renodx::utils::settings::Setting::key))->is_visible(); };
  static const std::array<core::SceneShader, 1> LEAVES = {{{.foliage = true}}};
  const auto scene_before = std::exchange(core::internal::scene_shaders, LEAVES);
  const uint32_t answer_before = bridge_api::bridge.shared->rt_di_ok;
  rows.aa.method = 5.f;
  page::ChooseGi(rows.bindings, page::GI_PATHS);
  tw_more_options_open = true;
  bool as_expected = true;
  for (const uint32_t answer : {0u, bridge_api::RT_DI_OK_NO_SORTING, bridge_api::RT_DI_OK_NO_MICROMAPS, bridge_api::RT_DI_OK_NO_SORTING | bridge_api::RT_DI_OK_NO_MICROMAPS}) {
    bridge_api::bridge.shared->rt_di_ok = answer | bridge_api::RT_DI_OK_LIGHTS;  // another's bit beside them
    as_expected = as_expected && shown("RayTracedPathSer") == ((answer & bridge_api::RT_DI_OK_NO_SORTING) == 0u);
    for (const char* const key : {"RayTracedLeafMicromaps", "RayTracedGpuMicromaps", "RayTracedFastLeafShadows"}) {
      as_expected = as_expected && shown(key) == ((answer & bridge_api::RT_DI_OK_NO_MICROMAPS) == 0u);
    }
    // A saved Off counts where the card has micromaps alone.
    const float micromaps_before = std::exchange(rows.rays.micromaps, 0.f);
    as_expected = as_expected && core::SettingsOf(rows.rays, rows.aa, 1.f).micromaps == ((answer & bridge_api::RT_DI_OK_NO_MICROMAPS) != 0u);
    rows.rays.micromaps = micromaps_before;
  }
  tw_more_options_open = false;
  bridge_api::bridge.shared->rt_di_ok = answer_before;
  core::internal::scene_shaders = scene_before;
  return as_expected;
}

#if defined(RENODX_TW_TRACED_GI_FORM)
// Fast MSAA with every kind of anti-aliasing: only while the game's light buffer has samples, or where nobody notes them.
static bool MsaaRow() {
  namespace bounce = twattila::light_bounce::internal;
  PageRows& rows = Page();
  const auto& row = **std::ranges::find(rows.settings, std::string("light_bounce_msaa_pixel"), &renodx::utils::settings::Setting::key);
  const float method_before = rows.aa.method;
  const auto light_before = bounce::light_with_samples.load();
  const int form_before = bounce::composite_form.load();
  page::ChooseGi(rows.bindings, page::GI_GTVBGI);
  tw_more_options_open = true;
  bool as_expected = true;
  for (const float method : {0.f, 5.f}) {
    rows.aa.method = method;
    for (const bool samples : {false, true}) {
      bounce::light_with_samples.store(samples ? reinterpret_cast<const ID3D11Texture2D*>(&rows) : nullptr);  // compared, never read
      for (const int form : {bounce::FORM_PER_DRAW, bounce::FORM_COMPOSITE}) {
        bounce::composite_form.store(form);
        as_expected = as_expected && row.is_visible() == (samples || form == bounce::FORM_PER_DRAW);
      }
    }
  }
  tw_more_options_open = false;
  rows.aa.method = method_before;
  bounce::light_with_samples.store(light_before);
  bounce::composite_form.store(form_before);
  return as_expected;
}
#else
static bool MsaaRow() { return true; }
#endif

static bool PageInTheMode(Scene* /*scene*/) {
  PageRows& rows = Page();
  rows.rays.sun_shadows = 1.f;
#if defined(RT_LIGHT_LIST)  // every torch, by Path-Traced Torch Light: the mod's own count, range, picks and steady rays have no row
  constexpr std::array GREYED = {"RayTracedPathTorchLight", "RayTracedTorchDi", "RayTracedTorchLists", KEPT_CUBE_ROW};
  for (const char* gone : {"RayTracedLightImportance", "RayTracedLightSteady", "RayTracedLightCount", "RayTracedLightRange"}) {
    EXPECT(std::ranges::find(rows.settings, std::string(gone), &renodx::utils::settings::Setting::key) == rows.settings.end());
  }
#else
  constexpr std::array GREYED = {"RayTracedPathTorchLight", "RayTracedTorchDi", "RayTracedTorchLists", KEPT_CUBE_ROW, "RayTracedLightImportance", "RayTracedLightSteady"};
#endif
#if defined(RENODX_TW_TRACED_GI_FORM)  // its Range is every traced form's: T16
  constexpr std::array HIDDEN = {"RayTracedLightBounceRays", "RayTracedLightBounceResolution", "PathTracingBounces"};
  constexpr std::array OWN = {"PathTracedUnifiedQuality", "PathTracedUnifiedBounces"};
#else
  constexpr std::array HIDDEN = {"RayTracedLightBounceRays", "RayTracedLightBounceResolution", "RayTracedLightBounceRange", "PathTracingBounces"};
  constexpr std::array OWN = {"PathTracedUnifiedQuality", "PathTracedUnifiedBounces", "PathTracedUnifiedRange"};
#endif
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
    return std::ranges::all_of(HIDDEN, shown) && std::ranges::none_of(OWN, shown) && enabled(KEPT_CUBE_ROW) && enabled("RayTracedPathTorchLight");
  };
  rows.aa.ray_reconstruction = 1.f;
  page::ChooseGi(rows.bindings, page::GI_OFF);
  EXPECT(enabled("RayTracedColouredShadows"));
  page::ChooseGi(rows.bindings, page::GI_PATHS);
  page::ChooseAo(rows.bindings, page::AO_PATHS);
  rows.rays.torch_di = 0.f;
  EXPECT(as_without() && enabled("RayTracedTorchDi") && !enabled("RayTracedColouredShadows"));
  // With the Light Bounce at 0 % no path runs: Coloured Shadows act.
  rows.strength = 0.f;
  const bool coloured_without_paths = enabled("RayTracedColouredShadows");
  rows.strength = 1.f;
  EXPECT(coloured_without_paths && !enabled("RayTracedColouredShadows"));
  // Path-Traced Torch Light can be switched whoever cleans its light, only not without rays.
  for (const float chosen : {1.f, 0.f}) {
    for (const bool refused : {false, true}) {
      for (const float denoiser : {1.f, 0.f}) {
        for (const float amd : {0.f, 1.f, 2.f}) {
          rows.aa.ray_reconstruction = chosen;
          bridge_api::bridge.rr_refused = refused;
          rows.rays.denoiser = denoiser;
          rows.rays.denoiser_fsr = amd;
          const bool switches = enabled("RayTracedTorchDi");
          rows.rays.sun_shadows = 0.f;
          const bool without_rays = enabled("RayTracedTorchDi");
          rows.rays.sun_shadows = 1.f;
          bridge_api::bridge.rr_refused = false;
          EXPECT(switches && !without_rays);
        }
      }
    }
  }
  rows.aa.ray_reconstruction = 1.f;
  rows.rays.denoiser = core::Sliders{}.denoiser;
  rows.rays.denoiser_fsr = core::Sliders{}.denoiser_fsr;
  page::ChooseGi(rows.bindings, page::GI_UNIFIED);
  EXPECT(!enabled("RayTracedColouredShadows"));
  EXPECT(std::ranges::none_of(GREYED, enabled));
  EXPECT(std::ranges::none_of(HIDDEN, shown));
  EXPECT(std::ranges::all_of(OWN, shown) && std::ranges::all_of(OWN, enabled));
  EXPECT(row("PathTracedUnifiedBounces").default_value == 1.f && row("PathTracedUnifiedBounces").min == 1.f && row("PathTracedUnifiedBounces").max == 3.f);
  EXPECT(row("PathTracedUnifiedRange").default_value == 0.f && row("PathTracedUnifiedRange").labels.size() == 4);
  EXPECT(!shown("PathTracedUnified"));
  // The torches' look with the game's shadows: ReSTIR PT lights them all the same, ReSTIR GI does not.
#if defined(RT_LIGHT_LIST)
  constexpr std::array TORCH_LOOK = {"RayTracedLightSoftness", "RayTracedLightGlow", "RayTracedTorchLight", "RayTracedTorchBrightness"};
#else
  constexpr std::array TORCH_LOOK = {"RayTracedLightSoftness", "RayTracedLightGlow", "RayTracedTorchLight", "RayTracedTorchBrightness",
                                     "RayTracedLightCount", "RayTracedLightRange"};
#endif
  const bool lights_installed = std::exchange(core::internal::point_lights_installed, true);
  const bool fog_installed = std::exchange(core::internal::fog_shadows_installed, true);
  tw_more_options_open = true;
  rows.rays.torch_light = 0.f;  // Real: Torch Brightness is there with it alone
  rows.rays.local_lights = 1.f;
  rows.rays.light_count = 0.f;
  rows.rays.torch_di = 0.f;
  rows.rays.sun_shadows = 0.f;
  const bool look_in_the_mode = std::ranges::all_of(TORCH_LOOK, shown) && std::ranges::all_of(TORCH_LOOK, enabled);
  page::ChooseGi(rows.bindings, page::GI_PATHS);
  page::ChooseAo(rows.bindings, page::AO_PATHS);
  const bool look_without = std::ranges::any_of(TORCH_LOOK, shown);
  rows.rays.sun_shadows = 1.f;
  const bool look_with_rays = std::ranges::all_of(TORCH_LOOK, shown);
#if defined(RT_LIGHT_LIST)
  // With Path-Traced Torch Light off nothing reads their quality nor last frame's scene, and their size only a path that meets one and the fog's
  // march: each alone wakes it. Fog and smoke keep their light.
  constexpr std::array ASLEEP = {"RayTracedLightSoftness", "RayTracedTorchQuality", "RayTracedKeepLastScene"};
  const core::Sliders rays_before = rows.rays;
  const bool fog_march = std::exchange(core::internal::host.fog_march, true);
  rows.rays.path_torch_light = 0.f;
  rows.rays.fog_shadows = rows.rays.fog_light = rows.rays.light_glow = 1.f;
  const auto wakes = [&](float* value, float to) {
    const float before = std::exchange(*value, to);
    const bool woken = enabled("RayTracedLightSoftness") && !enabled("RayTracedTorchQuality");
    *value = before;
    return woken;
  };
  const bool by_the_fog = wakes(&rows.rays.fog_light, 1.f) && !wakes(&rows.rays.light_glow, 0.f);
  rows.rays.fog_light = 0.f;
  const bool asleep = std::ranges::none_of(ASLEEP, enabled) && enabled("RayTracedLightGlow") && by_the_fog && wakes(&rows.rays.path_torch_light, 1.f);
  rows.strength = 0.f;  // no path runs
  const bool woken_by_no_path = wakes(&rows.rays.path_torch_light, 1.f);
  rows.strength = 1.f;
  rows.rays = rays_before;
  core::internal::host.fog_march = fog_march;
  rows.aa.ray_reconstruction = 0.f;
  rows.rays.torch_di = 1.f;
  // Under Ray Reconstruction NVIDIA's path tracer picks the torches, by Torch Lists, and reads no scene of the last frame, but where it was
  // refused.
  bool lists_with_it = true;
  const auto keeps_scene = [&](bool refused) {
    rows.aa.ray_reconstruction = 1.f;
    bridge_api::bridge.rr_refused = refused;
    const bool acts = enabled("RayTracedKeepLastScene");
    lists_with_it = lists_with_it && enabled("RayTracedTorchLists") == !refused;
    bridge_api::bridge.rr_refused = false;
    return acts;
  };
  const bool awake = std::ranges::all_of(ASLEEP, enabled) && !woken_by_no_path && keeps_scene(true) && !keeps_scene(false) && lists_with_it;
  rows.aa.ray_reconstruction = 1.f;
  rows.rays.torch_di = 0.f;
  // Its line while the mod's older torch shadows stand in.
  const auto note = [&](uint32_t off, bool reconstructing) {
    bridge_api::bridge.shared->rt_nrd_off = off;
    bridge_api::bridge.reconstructing = reconstructing;
    rows.rays.torch_di = 1.f;
    core::Update({.sun_shadows = true, .local_lights = true, .torch_di = true});
    const bool said = std::ranges::any_of(rows.settings, [](const auto* setting) {
      return setting->label.starts_with("Path-Traced Torch Light can not run") && setting->is_visible != nullptr && setting->is_visible();
    });
    rows.rays.torch_di = 0.f;
    bridge_api::bridge.shared->rt_nrd_off = 0;
    bridge_api::bridge.reconstructing = true;
    return said;
  };
  bool lines = note(bridge_api::RT_NRD_OFF_PAIR, false) && !note(0, false) && !note(bridge_api::RT_NRD_OFF_PAIR, true);
  tw_more_options_open = false;  // also for who never opened More Options
  lines = note(bridge_api::RT_NRD_OFF_PAIR, false) && lines;
#else
  constexpr bool asleep = true;
  constexpr bool awake = true;
  constexpr bool lines = true;
#endif
  tw_more_options_open = false;
  core::internal::point_lights_installed = lights_installed;
  core::internal::fog_shadows_installed = fog_installed;
  EXPECT(look_in_the_mode && !look_without && look_with_rays);
  EXPECT(asleep && awake);
  EXPECT(lines);
#if defined(RT_LIGHT_LIST)
  // The mod's own torch shadows are gone here: no more rays for them. Smoke Light goes on with real torches.
  const auto& fresh = Page(true, true).settings;
  renodx::utils::settings::settings = &rows.settings;
  const auto says = [&](const char* key, const char* words) {
    return (*std::ranges::find(fresh, std::string(key), &renodx::utils::settings::Setting::key))->tooltip.find(words) != std::string::npos;
  };
  EXPECT(says("RayTracingRaysShadows", "sun's shadows") && !says("RayTracingRaysShadows", "torches"));
  EXPECT(says("RayTracedSmokeLight", "How finely torches light smoke") && !says("RayTracedSmokeLight", "Rests"));
#endif
  // Real torches: in every path (rt_core.hpp RT_PATH_TORCH_LIGHT).
  const bool with_game_torches = enabled("RayTracedPathTorchLight");
  core::internal::torch_real_wanted = true;
  const bool paths_at_real = enabled("RayTracedPathTorchLight");
  core::internal::torch_real_wanted = false;
  EXPECT(with_game_torches && !paths_at_real);
  page::ChooseGi(rows.bindings, page::GI_UNIFIED);
  // In the mode its own start is sorted: the row does not ask for SHaRC or the reflections.
  const float reflections_before = std::exchange(rows.rays.reflections, 1.f);
  rows.rays.sharc = 1.f;
  const bool sorts_with_both = enabled("RayTracedPathSer");
  rows.rays.reflections = 0.f;
  const bool sorts_without_reflections = enabled("RayTracedPathSer");
  rows.rays.reflections = 1.f;
  rows.rays.sharc = 0.f;
  EXPECT(sorts_with_both && sorts_without_reflections && enabled("RayTracedPathSer"));
  rows.rays.sharc = 1.f;
  // Short Ray Light Fix has sorted builds of its own: on or saved, it greys Shader Execution Reordering nowhere.
  rows.rays.path_short_range = 1.f;
  const bool reorders_in_the_mode = enabled("RayTracedPathSer");
  page::ChooseGi(rows.bindings, page::GI_PATHS);
  page::ChooseAo(rows.bindings, page::AO_PATHS);
  const bool reorders_with_short_rays = enabled("RayTracedPathSer");
  rows.rays.path_short_range = 0.f;
  const bool reorders_with_sharc = enabled("RayTracedPathSer");
  rows.rays.sharc = 0.f;
  EXPECT(reorders_in_the_mode && reorders_with_short_rays && reorders_with_sharc && enabled("RayTracedPathSer"));
  rows.rays.reflections = reflections_before;
  rows.rays.sharc = core::Sliders{}.sharc;
  // Without an upscaler no path is traced, whatever the slider's place.
  rows.aa.method = 0.f;
  for (const int method : {page::GI_PATHS, page::GI_UNIFIED}) {
    page::ChooseGi(rows.bindings, method);
    page::ChooseAo(rows.bindings, page::AO_PATHS);
    // Attila 64: the AO slider is the player's again.
    const bool greyed = ATTILA64 ? page::AoMethodOf(rows.bindings) != page::AO_PATHS : !enabled(KEPT_CUBE_ROW);
    if (!greyed) rows.aa.method = 5.f;
    EXPECT(greyed);
  }
  rows.aa.method = 5.f;
  // Without Ray Reconstruction: the mode's page with Ray Tracing Denoiser at NRD, the other's at Built-in.
  rows.aa.ray_reconstruction = 0.f;
  const bool cleaned_by_nrd = std::ranges::none_of(HIDDEN, shown) && std::ranges::all_of(OWN, shown) && std::ranges::none_of(GREYED, enabled) && !shown("RayTracedBouncePt");
  rows.rays.denoiser = 0.f;
  const bool without_denoiser = as_without();
  rows.rays.denoiser = 1.f;
  // ReSTIR PT with NRD, at ReSTIR GI's place: the mode's rows, until the helper refuses it; the first surface's torch rows stay the player's.
  rows.rays.bounce_pt = 1.f;
  page::ChooseGi(rows.bindings, page::GI_PATHS);
  page::ChooseAo(rows.bindings, page::AO_PATHS);
  const auto as_restir_pt = [&] {
    return std::ranges::none_of(HIDDEN, shown) && std::ranges::all_of(OWN, shown) && enabled("RayTracedPathTorchLight");
  };
  const bool with_nrd = shown("RayTracedBouncePt") && as_restir_pt();
  core::internal::bounce_pt_full.store(false);
  // Refused: ReSTIR GI's rows, and the quality, which asks again.
  const bool refused = shown("RayTracedBouncePt") && std::ranges::all_of(HIDDEN, shown) && shown("PathTracedUnifiedQuality") && !shown("PathTracedUnifiedBounces")
                       && shown("PathTracedUnifiedRange") == ATTILA64 && enabled(KEPT_CUBE_ROW) && enabled("RayTracedPathTorchLight");
  core::internal::bounce_pt_full.store(true);
  rows.rays.denoiser = 0.f;
  const bool built_in = !shown("RayTracedBouncePt") && as_without();
  rows.rays.denoiser = 1.f;
  rows.aa.ray_reconstruction = 1.f;
  const bool reconstructed = !shown("RayTracedBouncePt") && as_without();
  rows.rays.bounce_pt = 0.f;
  page::ChooseGi(rows.bindings, page::GI_UNIFIED);
  page::ChooseAo(rows.bindings, page::AO_PATHS);
  EXPECT(with_nrd && refused && built_in && reconstructed && row("RayTracedBouncePt").default_value == 0.f);
  core::internal::unified_installed = false;
  const bool without_helper = as_without();
  core::internal::unified_installed = true;
  EXPECT(RaysAPixelRows() && LeavesRow() && RefusedRows() && MsaaRow());
  return cleaned_by_nrd && without_denoiser && without_helper;
}

// Attila 64: no row for the sky or its cube, and the AO's slider greyed exactly while traced light brings the sky.
static float DrawnStrength(const core::Sliders& rt_sliders, const twattila::feature_settings::AaSliders& aa_sliders, float saved) {
  twattila::light_bounce::Sliders bounce_sliders = {.strength = saved};
#include "attila64_strength.hpp"
  return bounce_sliders.strength;
}

static bool AoSlider(Scene* /*scene*/) {
  PageRows& rows = Page();
  const auto has = [&](const char* key) { return std::ranges::find(rows.settings, std::string(key), &renodx::utils::settings::Setting::key) != rows.settings.end(); };
  EXPECT(!has("RayTracedPathAmbient") && !has("RayTracedPathKeptCube"));
  const auto slider = std::ranges::find(rows.settings, "Method##" + std::string(page::AO_SECTION), &renodx::utils::settings::Setting::label);
  EXPECT(slider != rows.settings.end() && (*slider)->is_enabled != nullptr);
  for (const float method : {5.f, 0.f}) {
    for (int gi = page::GI_OFF; gi <= page::GI_UNIFIED; ++gi) {
      rows.aa.method = method;
      page::ChooseGi(rows.bindings, gi);
      const bool greyed = !(*slider)->is_enabled();
      const bool strength = (*std::ranges::find(rows.settings, std::string("light_bounce_strength"), &renodx::utils::settings::Setting::key))->is_visible();
      const std::array drawn = {DrawnStrength(rows.rays, rows.aa, 0.5f), DrawnStrength(rows.rays, rows.aa, 4.f), DrawnStrength(rows.rays, rows.aa, 0.f)};
      rows.aa.method = 5.f;
      // Off (strength 0) stays off with a traced method saved.
      const bool traced = rows.rays.light_bounce != 0.f && method != 0.f;
      EXPECT(drawn == (traced ? std::array{1.f, 1.f, 0.f} : std::array{0.5f, 4.f, 0.f}));
      EXPECT(greyed == (method != 0.f && gi >= page::GI_FIRST_PATHS));
      EXPECT(strength == (gi != page::GI_OFF && !greyed));
    }
  }
  // Another mod's sun shader: the game's ambient and the player's method draw.
  auto& other_shader = twattila::screen_space_shadows::internal::runtime.ambient_not_as_expected;
  page::ChooseGi(rows.bindings, page::GI_PATHS);
  other_shader = true;
  const bool clickable = (*slider)->is_enabled();
  other_shader = false;
  EXPECT(clickable && !(*slider)->is_enabled());
  return true;
}

// The row of ReSTIR GI's sharing: greyed exactly where the request asks for none.
static bool SharingRows() {
  PageRows& rows = Page();
  const auto& sharing = **std::ranges::find(rows.settings, std::string("RayTracedReuseBalanced"), &renodx::utils::settings::Setting::key);
  page::ChooseGi(rows.bindings, page::GI_PATHS);
  rows.aa.ray_reconstruction = 1.f;
  EXPECT(!sharing.is_enabled());
  rows.rays.reflections = 1.f;
  rows.rays.reflection_reuse = 1.f;
  const auto reuse_row = std::ranges::find(rows.settings, std::string("RayTracedReflectionReuse"), &renodx::utils::settings::Setting::key);
  const bool read_by_reflections = sharing.is_enabled() && (*reuse_row)->is_enabled();
  // Whole reflections read no shared samples: the bounce keeps its own paths, and the Reuse row is not shown.
  static constexpr std::array<uint8_t, 1> ANY_COPY = {};
  const auto copy = std::exchange(core::internal::host.environment_copy, std::span<const uint8_t>(ANY_COPY));
  const bool whole_reflections = !sharing.is_enabled() && !(*reuse_row)->is_visible();
  core::internal::host.environment_copy = copy;
  rows.rays.reflection_reuse = 0.f;
  page::ChooseGi(rows.bindings, page::GI_UNIFIED);
  const bool in_the_mode = sharing.is_enabled();
  page::ChooseGi(rows.bindings, page::GI_PATHS);
  rows.aa.ray_reconstruction = 0.f;
  const bool without = sharing.is_enabled();
  rows.aa.ray_reconstruction = 1.f;
  return read_by_reflections && whole_reflections && in_the_mode && without;
}

// The Light Bounce's samples shared (RT_PATH_REUSE) without Ray Reconstruction and in ReSTIR PT, never else under Ray
// Reconstruction but for a row that reads them; turned with it from one frame to the next.
static bool Sharing(Scene* scene) {
  constexpr uint32_t REUSE = bridge_api::RT_PATH_REUSE;
  constexpr uint32_t RECONSTRUCTED = bridge_api::RT_PATH_RECONSTRUCTED;
  Restart(scene);
  scene->settings.unified = false;
  scene->settings.ray_reconstruction = true;
  scene->settings.reuse_balanced = 1;
  float sun_softness = -1.f;  // of the last frame's trace
  uint32_t restir = 0;        // of its bounce
  const auto word = [&](bool reconstructing) {
    const Bounced frame = BounceFrame(scene, {.reconstructing = reconstructing});
    sun_softness = (frame.trace.has_value() ? frame.trace->sun_softness : -1.f);
    restir = (frame.bounce.has_value() ? frame.bounce->restir : UINT32_MAX);
    return frame.bounce.has_value() ? frame.bounce->paths : UINT32_MAX;
  };
  for (int frame = 0; frame < 160; ++frame) word(true);
  for (const bool reconstructing : {true, false, true, true, false, false, true}) {
    const uint32_t paths = word(reconstructing);
    EXPECT((paths & (REUSE | RECONSTRUCTED)) == (reconstructing ? RECONSTRUCTED : REUSE));
    EXPECT((paths & (bridge_api::RT_PATH_AMBIENT | bridge_api::RT_PATH_SKY_APART)) == bridge_api::RT_PATH_AMBIENT);
  }
  // The sun's softness goes with the trace in every frame but a set's first under Ray Reconstruction: hard there, no denoiser is made for it.
  const float softness = scene->settings.sun_softness;
  EXPECT(softness > 0.01f && sun_softness == softness);
  // A set's first frame: Ray Reconstruction chosen, not answered yet.
  bridge_api::bridge.reconstruction_answered = false;
  const uint32_t first = word(false);
  const float first_softness = sun_softness;
  scene->settings.ray_reconstruction = false;
  const uint32_t first_without = word(false);
  EXPECT(first_softness == 0.f && sun_softness == softness);
  bridge_api::bridge.reconstruction_answered = true;
  scene->settings.ray_reconstruction = true;
  EXPECT((first & (REUSE | RECONSTRUCTED)) == 0u && (first_without & (REUSE | RECONSTRUCTED)) == REUSE);
  // Answered, then an evaluation without an answer: the choice stands for it again.
  bridge_api::bridge.failed = true;
  const bool missed = !bridge_api::Evaluate(scene->context.Get(), WIDTH, HEIGHT, 0.f, 0.f, false, 0);
  bridge_api::bridge.failed = false;
  const uint32_t after_missed = word(false);
  EXPECT(sun_softness == 0.f);
  bridge_api::bridge.reconstruction_answered = true;
  EXPECT(missed && (after_missed & (REUSE | RECONSTRUCTED)) == 0u);
  // The row that reads the shared samples.
  scene->settings.reflection_reuse = true;
  scene->settings.reflections = true;
  const uint32_t read = word(true);
  scene->settings.reflections = false;
  const uint32_t without_reflections = word(true);
  scene->settings.reflection_reuse = false;
  EXPECT((read & REUSE) != 0u && (without_reflections & REUSE) == 0u);
  scene->settings.unified = true;
  EXPECT((word(true) & (REUSE | RECONSTRUCTED)) == (REUSE | RECONSTRUCTED));
  scene->settings.unified = false;
  EXPECT((word(true) & REUSE) == 0u);
  // Fewer paths than pixels: only where every pixel has its own.
  const auto fewer = [&](bool reconstructing) { return (word(reconstructing), (restir & bridge_api::RT_RESTIR_PRESET_PATHS) != 0u); };
  EXPECT(!fewer(true));
  scene->settings.preset_paths = true;
  EXPECT(fewer(true) == ATTILA64 && !fewer(false));
  scene->settings.reflection_reuse = true;
  scene->settings.reflections = true;
  EXPECT(!fewer(true));
  scene->settings.reflections = false;
  scene->settings.reflection_reuse = false;
  scene->settings.preset_paths = false;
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
  for (const auto& [value, word] : {std::pair{0.f, BASIC}, std::pair{1.f, BASIC}, std::pair{2.f, RAY_TRACED}}) {
    sliders.reuse_balanced = value;
    scene->settings.reuse_balanced = core::SettingsOf(sliders, aa_sliders, 1.f).reuse_balanced;
    const Bounced frame = BounceFrame(scene, {});
    EXPECT(scene->settings.reuse_balanced == ((value == 2.f) ? 2u : 1u) && frame.bounce.has_value() && (frame.bounce->paths & RAY_TRACED) == word);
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
  // NRD Exact Light's, off as if it were not there.
  for (const bool exact : {true, false}) {
    scene->settings.nrd_exact = exact;
    const Bounced frame = BounceFrame(scene, {});
    EXPECT(frame.trace.has_value() && (frame.trace->scene ^ *without) == (exact ? bridge_api::RT_SCENE_NRD_EXACT : 0u));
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

static bool HitMaterialRows(Scene* /*scene*/) {
  PageRows& rows = Page(true, true);
  renodx::utils::settings::settings = &rows.settings;
  const auto find = [&](auto by, const char* text) {
    const auto found = std::ranges::find_if(rows.settings, [&](const auto* setting) { return (setting->*by).starts_with(text); });
    return (found == rows.settings.end()) ? nullptr : *found;
  };
  using renodx::utils::settings::Setting;
  auto* const row = find(&Setting::key, "RayTracedHitMaterials");
  auto* const leaves = find(&Setting::key, "RayTracedLeafLight");
  auto* const note = find(&Setting::label, "Hit Materials can't run now");
  auto* const river = find(&Setting::key, "RayTracedRiverMirror");
  auto* const water = find(&Setting::key, "RayTracedWaterInLight");
  EXPECT(row != nullptr && leaves != nullptr && note != nullptr && river != nullptr && water != nullptr);
  EXPECT(water->default_value == 0.f && water->labels.size() == 3 && water->binding == &rows.rays.water_in_light && water->section == river->section);
  EXPECT(row->default_value == 0.f && row->labels.size() == 2 && row->section == river->section && leaves->section == river->section && note->section == river->section);
  auto& room = bridge_api::bridge.shared->rt_room;
  const uint32_t room_before = room;
  tw_more_options_open = true;
  const auto passes = [&] {
    // What reads them shows the row, the shadows' method does not.
    for (const int shadows : {page::SHADOW_GAME, page::SHADOW_RAYS}) {
      page::ChooseShadows(shadows);
      for (const float reflections : {0.f, 1.f}) {
        rows.rays.reflections = reflections;
        for (const int bounce : {page::GI_OFF, page::GI_RAYS, page::GI_PATHS, page::GI_UNIFIED}) {
          page::ChooseGi(rows.bindings, bounce);
          const bool read = reflections != 0.f || bounce != page::GI_OFF;
          // The paths' and the mirrors' rays meet water; in Attila 64 One Bounce's ray is a path's (rt_scene.hpp PathsTraced), elsewhere it reads the row nowhere.
          const bool goes_on = reflections != 0.f || bounce >= page::GI_FIRST_PATHS;
          for (const float on : {0.f, 1.f}) {
            *row->binding = on;
            EXPECT(rows.hit_materials == on && row->is_visible() == read && leaves->is_visible() == (read && on != 0.f) && water->is_visible() == (goes_on && on != 0.f) && !note->is_visible());
          }
        }
      }
    }
    // Refused: not at once, then for as long as it lasts, and only with the row on. (run.ps1 makes the 5 s 60 ms here.)
    room = room_before | bridge_api::RT_ROOM_NO_MATERIALS;
    EXPECT(!note->is_visible());
    Sleep(120);
    EXPECT(note->is_visible());
    *row->binding = 0.f;
    EXPECT(!note->is_visible());
    *row->binding = 1.f;
    EXPECT(!note->is_visible());
    Sleep(120);
    EXPECT(note->is_visible());
    room = room_before;
    EXPECT(!note->is_visible());
    return true;
  };
  const bool passed = passes();
  room = room_before;
  tw_more_options_open = false;
  renodx::utils::settings::settings = &Page().settings;
  return passed;
}

static bool AoRows(Scene* /*scene*/) {
  PageRows& rows = Page();
  const auto enabled = [&](const char* key) { return (*std::ranges::find(rows.settings, std::string(key), &renodx::utils::settings::Setting::key))->is_enabled(); };
  page::ChooseGi(rows.bindings, page::GI_OFF);
  page::ChooseAo(rows.bindings, page::AO_RAYS);
  EXPECT(rows.rays.ambient_occlusion != 0.f);
  const auto& faster = **std::ranges::find(rows.settings, std::string("RayTracedFasterAo"), &renodx::utils::settings::Setting::key);
  const bool reconstructing = bridge_api::bridge.reconstructing;
  tw_more_options_open = true;
  bool as_read = true;
  for (int index = 0; index < 48; ++index) {
    rows.rays.denoiser = static_cast<float>(index & 1);
    rows.aa.ray_reconstruction = static_cast<float>((index >> 1) & 1);
    rows.rays.faster_ao = static_cast<float>((index >> 2) & 1);
    rows.rays.ambient_nrd_range = static_cast<float>((index >> 3) & 1);
    rows.rays.ambient_quarter = static_cast<float>(index >> 4);
    bridge_api::bridge.reconstructing = (((index >> 1) & 1) != 0);
    // NRD's ambient occlusion with its hit distance input: 1, 3, 5, ... of the denoiser, no Ray Reconstruction, no Faster AO,
    // not Half Resolution.
    const bool reach_read = (index & 7) == 1 && (index >> 4) != 2;
    const bool range_read = !reach_read || rows.rays.ambient_nrd_range == 0.f;
    if (enabled("RayTracedAONvidiaReach") != reach_read || enabled("RayTracedAORange") != range_read
        || faster.is_visible() != ((index & 3) == 1 && (index >> 4) != 2)) {
      as_read = false;
    }
  }
  tw_more_options_open = false;
  bridge_api::bridge.reconstructing = reconstructing;
  rows.rays = {};
  rows.aa.ray_reconstruction = 1.f;
  return as_read;
}

static bool BounceNoise(Scene* /*scene*/) {
  namespace bounce = twattila::light_bounce;
  const bool reconstructing = bridge_api::bridge.reconstructing;
  bool as_wanted = true;
  for (const bool denoised : {false, true}) {
    for (const float temporal : {0.f, 1.f}) {
      bridge_api::bridge.reconstructing = denoised;
      bounce::Update(nullptr, {.temporal = temporal});
      const float before = bounce::internal::runtime.settings.frame;
      bounce::Update(nullptr, {.temporal = temporal});
      const bool moves = (bounce::internal::runtime.settings.frame != before);
      as_wanted = as_wanted && moves == (denoised || temporal != 0.f) && (moves || before == 0.f);
    }
  }
  bridge_api::bridge.reconstructing = reconstructing;
  return as_wanted;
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
  const Wanted own = {{"RayTracedSharc", 1.f}, {"RayTracedSharcDetail", 2.f}, {"RayTracedAORays", 1.f},
                      {"RayTracedAOQuarter", 2.f}, {"RayTracedLightBounceRays", 1.f},
                      {"RayTracedPathTorchLight", 1.f}, {"RayTracedTorchDi", 1.f}};
  const bool first_start = as_wanted("a first start", own);
  press("Reset");
  const bool reset = as_wanted("Reset", own);
  press("RT/PT");
  const bool preset = as_wanted("RT/PT", own)
                      && as_wanted("RT/PT", {{"RayTracedSharcUpdates", 1.f}, {"RayTracedReflectionReuse", 0.f}});
  // Every torch with NVIDIA's own, in place of a count of the mod's.
  const auto writes = [](std::string_view key) { return std::ranges::find(page::RAYS_PRESET, key, &std::pair<std::string, float>::first) != std::end(page::RAYS_PRESET); };
  const bool torches_preset = writes("RayTracedTorchDi") && !writes("RayTracedLightCount") && !writes("RayTracedLightImportance");
  // What the helper gets of the button, once the paths bring the sky: the torches on what a path meets with it.
  rows.rays.torch_di = 0.f;  // real torches ask for it whatever the row says
  scene->settings = core::SettingsOf(rows.rays, rows.aa, 1.f);
  std::optional<Words> bounce;
  for (int frame = 0; frame < 160; ++frame) {
    bounce = BounceFrame(scene, {}).bounce;
  }
  const bool torches_sent = bounce.has_value() && (bounce->paths & bridge_api::RT_PATH_TORCH_LIGHT) != 0u;
  if (tw_unified_mutant == 0 && bounce.has_value()) std::printf("  RT/PT: rt_path_flags 0x%X\n", bounce->paths);
  press("Reset");
  const bool again = as_wanted("Reset after RT/PT", own);
  // What the request gets of them: one ray of the half-size form, the cache on.
  rows.rays.light_bounce = 2.f;
  const core::Settings asked_for = core::SettingsOf(rows.rays, rows.aa, 1.f);
  const bool sent = asked_for.ambient_half && !asked_for.ambient_quarter && asked_for.ambient_rays == 1u && asked_for.sharc;
  // Radiance Cache Form, hybrid and ReSTIR PT: RTX Remix's takes the cache's other rows, the guide's and RTXPT's their own size, depth and
  // path a block whatever those say. (The harness and the helper's text: test/tw_sharc_update part 4.)
  bool forms = true;
  rows.rays.sharc_detail = 1.f;
  rows.rays.sharc_leaves = 1.f;
  rows.rays.sharc_updates = 1.f;
  for (const bool unified : {false, true}) {
    rows.rays.unified = unified ? 1.f : 0.f;
    struct Form {
      float scale;
      bool depth_3;
      uint32_t records;
      uint32_t restir;
    };
    constexpr uint32_t REMIX = bridge_api::RT_RESTIR_SHARC_RECORDS_65536 | bridge_api::RT_RESTIR_SHARC_LEAVES_ONE_CELL;
    constexpr std::array<Form, 3> FORMS = {{{40.f, false, 65536u, REMIX}, {50.f, false, 0u, 1u << 27}, {35.f, true, 0u, (2u << 27) | bridge_api::RT_RESTIR_SHARC_DEPTH_3}}};
    for (size_t form = 0; form < FORMS.size(); ++form) {
      rows.rays.sharc_form = static_cast<float>(form);
      rows.rays.sharc_depth = (form == 1) ? 1.f : 0.f;  // the other way round from what the form wants
      scene->settings = core::SettingsOf(rows.rays, rows.aa, 1.f);
      BounceFrame(scene, {});
      const Bounced shown = BounceFrame(scene, {});
      const uint32_t restir = shown.bounce.has_value() ? (shown.bounce->restir & ((3u << 27) | REMIX | bridge_api::RT_RESTIR_SHARC_RECORDS_32768 | bridge_api::RT_RESTIR_SHARC_DEPTH_3)) : ~0u;
      const Form& want = FORMS[form];
      const bool right = scene->settings.sharc_form == form && scene->settings.sharc_scene_scale == want.scale && scene->settings.sharc_depth_3 == want.depth_3
                         && scene->settings.sharc_records == want.records && scene->settings.sharc_leaves == (form == 0) && restir == want.restir;
      if (tw_unified_mutant == 0 && !right) {
        std::printf("  Radiance Cache Form %zu, ReSTIR PT %d: scale %g, depth 3 %d, records %u, rt_restir_flags 0x%X, want 0x%X\n", form, unified ? 1 : 0,
                    scene->settings.sharc_scene_scale, scene->settings.sharc_depth_3 ? 1 : 0, scene->settings.sharc_records, restir, want.restir);
      }
      forms = forms && right;
    }
  }
  rows.rays = {};
  renodx::utils::settings::settings = &Page().settings;
  return first_start && reset && preset && torches_preset && torches_sent && again && sent && forms;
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
  constexpr const char* LAST = "21";
  constexpr const char* BATTLE_REVISION = "BattleRowsRevision";  // the battle rows' own
  constexpr const char* BATTLE_LAST = "2";
  constexpr const char* REFLECTION_RAYS_REVISION = "ReflectionRaysRevision";  // Reflection Rays' own
  constexpr const char* REFLECTION_RAYS_LAST = "1";
  constexpr const char* LEAF_LIGHT_REVISION = "LeafLightRevision";  // Light Through Leaves' own
  constexpr const char* LEAF_LIGHT_LAST = "1";
  constexpr const char* TORCH_LIGHT_REVISION = "TorchLightRevision";  // Path-Traced Torch Light's own
  constexpr const char* TORCH_LIGHT_LAST = "1";
  constexpr const char* REFLECTION_OCCLUSION_REVISION = "ReflectionOcclusionRevision";  // the reflections' occlusion's own
  constexpr const char* REFLECTION_OCCLUSION_LAST = "1";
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
  // Every preset holds exactly `wanted`, all six revisions are the last ones, and the next start changes nothing.
  const auto left = [&](const char* what, const Saved& wanted) {
    std::map<std::pair<std::string, std::string>, std::string> all = {{{global, REVISION}, LAST}, {{global, BATTLE_REVISION}, BATTLE_LAST},
                                                                  {{global, REFLECTION_RAYS_REVISION}, REFLECTION_RAYS_LAST}, {{global, LEAF_LIGHT_REVISION}, LEAF_LIGHT_LAST},
                                                                  {{global, TORCH_LIGHT_REVISION}, TORCH_LIGHT_LAST},
                                                                  {{global, REFLECTION_OCCLUSION_REVISION}, REFLECTION_OCCLUSION_LAST}};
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
  const Saved old = {{"RayTracedSharc", "0"}, {"RayTracedSharcDetail", "0"}, {"RayTracedAORays", "2"},
                     {"RayTracedAOQuarter", "0"}, {"RayTracedLightBounceRays", "16"}, {"RayTracedWaterSoft", "1"}, {"RayTracedPathTorchLight", "0"},
                     {"RayTracedSpecularOcclusion", "1"}, {"RayTracedTorchLight", "1"}, {"SoldiersAhead", "0"}, {"CachedParticleCount", "0"}, {"StepPiecesFirst", "0"},
                     {"PackRows", "0"}, {"EarlySoldierSort", "0"}, {"PartCopyWide", "0"}, {"RayTracedTorchDi", "0"}};
  const Saved others = {{"RayTracedLightBounceRays", "16"}, {"RayTracedWaterSoft", "1"}};
  // From every revision that was ever on a player's PC, and the one just before this block's.
  for (const char* revision : {"4", "8", "9", "10", "12"}) {
    start(revision, old);
    ok = left("the old defaults", others) && ok;
  }
  // From revision 14 only the torches' row and the battle rows fall: a cache turned off since 13 was a choice.
  start("14", {{"RayTracedSharc", "0"}, {"RayTracedPathTorchLight", "0"}, {"SoldiersAhead", "0"}});
  ok = left("the torches' old default", {{"RayTracedSharc", "0"}}) && ok;
  // From revision 18 Torch Light and the reflections' occlusion alone, the latter whatever is saved.
  start("18", {{"RayTracedSharc", "0"}, {"RayTracedPathTorchLight", "0"}, {"RayTracedTorchLight", "1"}, {"RayTracedSpecularOcclusion", "0"}, {"PathTracedReflectionOcclusion", "0.5"}});
  ok = left("Torch Light's old default", {{"RayTracedSharc", "0"}, {"RayTracedPathTorchLight", "0"}}) && ok;
  // From revision 19 the far trees' row alone: a saved On is no choice between Sun Only and Every Ray, a saved Off is one.
  start("19", {{"RayTracedTorchLight", "1"}, {"RayTracedFarTreeShadows", "1"}});
  ok = left("Far Tree Shadows on", {{"RayTracedTorchLight", "1"}}) && ok;
  start("19", {{"RayTracedFarTreeShadows", "0"}});
  ok = left("Far Tree Shadows off", {{"RayTracedFarTreeShadows", "0"}}) && ok;
  start("21", {{"RayTracedFarTreeShadows", "1"}});
  ok = left("Far Trees in Ray Tracing at Sun Only", {{"RayTracedFarTreeShadows", "1"}}) && ok;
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
           Case{"Path-Traced Torch Light off, the old default", {{"RayTracedTorchDi", "0"}}, {}},
           Case{"Path-Traced Torch Light on", {{"RayTracedTorchDi", "1"}}, {{"RayTracedTorchDi", "1"}}},
           Case{"the rows of the mod's own torch rays", {{"RayTracedLightImportance", "1"}, {"RayTracedLightSteady", "1"}, {"RayTracedLightCount", "0"}, {"RayTracedLightRange", "50"}},
                {{"RayTracedLightImportance", "1"}, {"RayTracedLightSteady", "1"}, {"RayTracedLightCount", "0"}, {"RayTracedLightRange", "50"}}},
           Case{"the torches' real light", {{"RayTracedTorchLight", "0"}}, {{"RayTracedTorchLight", "0"}}},
           Case{"Specular Occlusion off", {{"RayTracedSpecularOcclusion", "0"}}, {}},
           Case{"Path-Traced Reflection Occlusion off", {{"PathTracedReflectionOcclusion", "0"}}, {}},
           Case{"4 Light Bounce Rays, the old default", {{"RayTracedLightBounceRays", "4"}}, {}},
           Case{"2 Light Bounce Rays", {{"RayTracedLightBounceRays", "2"}}, {{"RayTracedLightBounceRays", "2"}}},
           Case{"Reflection Rays at every pixel, the old default", {{"ssr_rays", "0"}}, {}},
           Case{"Reflection Rays at half", {{"ssr_rays", "1"}}, {{"ssr_rays", "1"}}},
           Case{"Light Through Leaves, the hidden switch off", {{"RayTracedLeafLight", "0"}}, {}},
           Case{"Light Through Leaves, the hidden switch on", {{"RayTracedLeafLight", "1"}}, {}},
       }) {
    start("10", cell.saved);
    ok = left(cell.what, cell.wanted) && ok;
  }
  // The cache, the torches and a battle row turned off after the change, and every pixel asked for again.
  config[{presets[0], "RayTracedSharc"}] = "0";
  config[{presets[0], "RayTracedPathTorchLight"}] = "0";
  config[{presets[0], "SoldiersAhead"}] = "0";
  config[{presets[0], "ssr_rays"}] = "0";
  config[{presets[0], "RayTracedLeafLight"}] = "0";
  config[{presets[0], "RayTracedTorchDi"}] = "0";
  RunRevisions();
  ok = config.contains({presets[0], "RayTracedSharc"}) && config.contains({presets[0], "RayTracedPathTorchLight"}) && config.contains({presets[0], "SoldiersAhead"})
       && config.contains({presets[0], "ssr_rays"}) && config.contains({presets[0], "RayTracedLeafLight"})
       && config.contains({presets[0], "RayTracedTorchDi"}) && ok;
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

static bool RayRegeneration(Scene* scene) {
  core::internal::host.lobe_roughness_guide = true;
  bridge_api::bridge.shared->rt_reflection_flags = 0;
  const auto frame = [scene](bool asked) {
    scene->settings.ray_regeneration = asked;
    return BounceFrame(scene, {});
  };
  const Bounced without = frame(false);
  EXPECT(without.trace.has_value() && (without.trace->scene & bridge_api::RT_SCENE_RAY_REGENERATION) == 0u && without.trace->reflections == 0u);
  for (int count = 0; count < 3; ++count) {
    const Bounced with = frame(true);
    EXPECT(with.trace.has_value() && with.trace->scene == (without.trace->scene | bridge_api::RT_SCENE_RAY_REGENERATION));
    EXPECT(with.trace->reflections == bridge_api::RT_REFLECTION_LOBE_GUIDE);
    EXPECT(with.bounce.has_value() && (with.bounce->scene & bridge_api::RT_SCENE_RAY_REGENERATION) != 0u);
  }
  // The rays off: nothing the helper could take for the row moved away.
  const core::Settings rays = scene->settings;
  scene->settings = {.ray_regeneration = true};
  for (int count = 0; count < 5; ++count) {
    Present(scene);
    TraceAt(scene, Place::AMBIENT_OCCLUSION);
    EXPECT(!Asked(1).has_value());
  }
  scene->settings = rays;
  const Bounced again = frame(true);
  EXPECT(again.trace.has_value() && (again.trace->scene & bridge_api::RT_SCENE_RAY_REGENERATION) != 0u);
  // The row moved away: the next trace says so.
  const Bounced away = frame(false);
  EXPECT(away.trace.has_value() && (away.trace->scene & bridge_api::RT_SCENE_RAY_REGENERATION) == 0u);
  PageRows& rows = Page(true, true);
  EXPECT(twattila::ray_regeneration::row != nullptr && twattila::ray_regeneration::row->key.empty());
  bridge_api::gpu_vendor.store(twattila::ray_regeneration::AMD_VENDOR);
  Present(scene);
  bridge_api::gpu_vendor.store(0);
  renodx::utils::settings::settings = &Page().settings;
  EXPECT(twattila::ray_regeneration::row->key == twattila::ray_regeneration::KEY && rows.rays.denoiser_fsr == 2.f);
  return true;
}

// Three torches, with the whole list's memory there while `TEST` runs.
static const std::array<core::LocalLight, 3> TORCHES = {{{.light = {1.f, 0.f, 0.f, 4.f}, .colour = {1.f, 1.f, 1.f, 0.f}},
                                                         {.light = {9.f, 0.f, 0.f, 4.f}, .colour = {2.f, 1.f, 1.f, 0.f}},
                                                         {.light = {0.f, 0.f, 50.f, 8.f}, .colour = {1.f, 3.f, 1.f, 0.f}}}};
template <bool (*TEST)(Scene* scene)>
static bool WithTorches(Scene* scene) {
  std::vector<bridge_api::RtLight> mapping(bridge_api::RT_LISTED_LIGHTS);
  bridge_api::bridge.light_data = mapping.data();
  const bool passes = TEST(scene);
  bridge_api::bridge.light_data = nullptr;
  return passes;
}
// The light draws after a frame's trace, read back (OnPointLightDraw, AddLocalLights) where light_frame and the list's word ask it.
static void DrawTorches() {
  auto& runtime = core::internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  const bool read = (core::internal::light_frame.load() & 1u) != 0u;
  if (read) runtime.lights_drawn.assign(TORCHES.begin(), TORCHES.end());
  const auto fill = runtime.light_history.BeginFrame(runtime.frame, false);
  if (read && core::internal::all_lights_wanted.load()) runtime.light_history.TakeIn(TORCHES, fill);
  core::internal::point_light_readback.frame = runtime.frame + 1;  // the ring has no draws here: its turn before the next trace would empty the list
}

#if defined(RT_LIGHT_LIST)
// Every torch with the rays, NVIDIA's way, whatever the rows of the mod's own torch rays saved; Path-Traced Torch Light off: none of them on a
// surface, all of them for the paths, fog and smoke.
static bool SurfaceTorches(Scene* scene) {
  twattila::feature_settings::AaSliders aa_sliders = {.method = 5.f, .ray_reconstruction = 1.f};
  constexpr uint32_t OWN_RAYS = bridge_api::RT_LIGHT_IMPORTANCE | bridge_api::RT_LIGHT_STEADY;
  std::vector<core::LocalLight> many;
  for (int light = 0; light < 200; ++light) {
    many.push_back({.light = {static_cast<float>(2 + (light % 20)), static_cast<float>(light / 20) * 2.f, (light % 7 == 0) ? 90.f : 4.f, 4.f}, .colour = {1.f, 1.f, 1.f, 0.f}});
  }
  struct Out {
    Words trace;
    Words bounce;
    size_t air = 0;          // the brightest for the fog and smoke
    bool on_surfaces = false;  // b9 at the game's torch draws
    bool operator==(const Out&) const = default;
  };
  const auto run = [&](const core::Settings& settings, bool reconstructing = true) {
    Restart(scene);
    torches = true;
    scene->settings = settings;
    Bounced shown;
    auto& runtime = core::internal::runtime;
    Out out;
    for (int frame = 0; frame < 6; ++frame) {
      shown = BounceFrame(scene, {.reconstructing = reconstructing, .nrd = !reconstructing});
      const std::unique_lock lock(runtime.mutex);
      out.air = runtime.air_brightest.size();
      out.on_surfaces = runtime.lights_traced;
      runtime.lights_drawn = many;
      const auto fill = runtime.light_history.BeginFrame(runtime.frame, false);
      if (core::internal::all_lights_wanted.load()) runtime.light_history.TakeIn(many, fill);
      core::internal::point_light_readback.frame = runtime.frame + 1;
    }
    out.trace = shown.trace.value_or(Words{});
    out.bounce = shown.bounce.value_or(Words{});
    return out;
  };
  const bool fog_before = std::exchange(core::internal::fog_shadows_installed, true);
  struct End {
    bool fog;
    ~End() {
      core::internal::fog_shadows_installed = fog;
      torches = false;
    }
  } end = {.fog = fog_before};
  core::Sliders sliders;
  sliders.sun_shadows = 1.f;
  sliders.fog_shadows = 1.f;
  sliders.light_bounce = 2.f;
  const auto settings = [&] { return core::SettingsOf(sliders, aa_sliders, 1.f); };
  const auto say = [](const char* what, const Out& out) {
    if (tw_unified_mutant != 0) return;
    std::printf("  %s: flags 0x%X, rt_di_flags 0x%X, %u near ones, a list of %u (%u), the air's %zu, on surfaces %u\n", what, out.trace.flags, out.trace.di, out.trace.light_count,
                out.trace.list, out.trace.list_flags, out.air, out.on_surfaces ? 1u : 0u);
  };
  for (const float look : {0.f, 1.f}) {
    sliders.torch_light = look;
    const Out every = run(settings());
    say(look == 0.f ? "real" : "the game's look", every);
    EXPECT(every.trace.list == many.size() && every.trace.list_flags == bridge_api::RT_LIST_WHOLE && every.trace.light_count > 32u && every.air == 0 && every.on_surfaces);
    EXPECT((every.trace.flags & (bridge_api::RT_LOCAL_LIGHTS | OWN_RAYS)) == bridge_api::RT_LOCAL_LIGHTS && (every.trace.di & bridge_api::RT_DI_LIGHTS) != 0u);
    // What the rows saved that are gone, set in the sliders themselves.
    const core::Sliders before = sliders;
    sliders.light_range = 50.f;
    sliders.light_steady = sliders.light_importance = 1.f;
    EXPECT(run(settings()) == every);
    sliders = before;
    // ReSTIR PT brings the torches, whatever the row says.
    sliders.unified = 1.f;
    const Out mode = run(settings());
    sliders.torch_di = 0.f;
    EXPECT(run(settings()) == mode && (mode.trace.di & bridge_api::RT_DI_UNIFIED) != 0u && mode.on_surfaces);
    sliders = before;
  }
  // The same list where NVIDIA's NRD cleans them.
  aa_sliders.ray_reconstruction = 0.f;
  const Out by_nrd = run(settings(), false);
  aa_sliders.ray_reconstruction = 1.f;
  say("with NRD", by_nrd);
  constexpr uint32_t BY_NRD = bridge_api::RT_DI_LIGHTS | bridge_api::RT_DI_NRD;
  EXPECT(by_nrd.trace.list == many.size() && by_nrd.trace.list_flags == bridge_api::RT_LIST_WHOLE && (by_nrd.trace.di & BY_NRD) == BY_NRD && by_nrd.on_surfaces);
  sliders.torch_di = 0.f;
  const Out off = run(settings());
  say("off", off);
  EXPECT((off.trace.flags & (bridge_api::RT_LOCAL_LIGHTS | OWN_RAYS)) == 0u && (off.trace.di & bridge_api::RT_DI_LIGHTS) == 0u && off.trace.light_count == 0u && !off.on_surfaces);
  EXPECT((off.trace.flags & bridge_api::RT_FOG_LIGHTS) != 0u && off.air == bridge_api::RT_MAX_LIGHTS);
  EXPECT(off.bounce.list == many.size() && off.bounce.list_flags == bridge_api::RT_LIST_WHOLE && (off.bounce.paths & bridge_api::RT_PATH_TORCH_LIGHT) != 0u);
  // As a range that leaves every torch out did it.
  core::Settings short_range = settings();
  short_range.torches_on_surfaces = true;
  short_range.light_range = 0.5f;  // one stands at a metre (Present)
  EXPECT(run(short_range) == off);
  return true;
}
#endif

static bool PathTorches(Scene* scene) {
  twattila::feature_settings::AaSliders aa_sliders = {.method = 5.f, .ray_reconstruction = 1.f};
  // A cell's trace and bounce in the 6th frame. `edit`: the mutant in force.
  const auto cell = [&](const core::Sliders& sliders, int edit) {
    const int before = std::exchange(tw_unified_mutant, edit);
    Restart(scene);
    scene->settings = core::SettingsOf(sliders, aa_sliders, 1.f);
    Bounced shown;
    for (int frame = 0; frame < 6; ++frame) {
      shown = BounceFrame(scene, {});
      DrawTorches();
    }
    tw_unified_mutant = before;
    return std::pair{shown.trace, shown.bounce};
  };
  bool right = true;
  for (uint32_t input = 0; input < 24; ++input) {
    core::Sliders sliders;
    sliders.local_lights = 1.f;
    sliders.sun_shadows = (input & 1) != 0 ? 1.f : 0.f;
    sliders.path_torch_light = (input & 2) != 0 ? 1.f : 0.f;
    // Shadow Lights at All; in Attila 64, where every torch is listed, Path-Traced Torch Light.
    (ATTILA64 ? sliders.torch_di : sliders.light_count) = (input & 4) != 0 ? (ATTILA64 ? 1.f : 3.f) : 0.f;
    sliders.light_bounce = static_cast<float>(input >> 3);
    const auto [trace, bounce] = cell(sliders, tw_unified_mutant);
    auto [trace_before, bounce_before] = cell(sliders, 104);  // the cure's term out: the words before it
    // Rays lights every hit with a lamp, whatever the row says.
    const bool alone = ATTILA64 && (input & 1) == 0 && (sliders.light_bounce == 1.f || (sliders.light_bounce == 2.f && (input & 2) != 0));
    if (alone) {
      right &= trace && bounce && bounce->list == TORCHES.size() && bounce->list_flags == bridge_api::RT_LIST_WHOLE && (bounce->paths & bridge_api::RT_PATH_TORCH_LIGHT) != 0u
               && trace_before && bounce_before && trace_before->list == 0u && trace->light_count == 0u;
      if (trace && bounce && trace_before && bounce_before) {
        trace_before->list = trace->list;
        bounce_before->list = bounce->list;
        trace_before->list_flags = trace->list_flags;
        bounce_before->list_flags = bounce->list_flags;
      }
    }
    const bool same = trace == trace_before && bounce == bounce_before;
    if (tw_unified_mutant == 0 && (alone || !same)) {
      std::printf("  Shadows %u, the row %u, All %u, Light Bounce %g: a list of %u, %u near ones, paths 0x%X; the other words %s\n", input & 1, (input >> 1) & 1, (input >> 2) & 1,
                  sliders.light_bounce, bounce ? bounce->list : 0u, trace ? trace->light_count : 0u, bounce ? bounce->paths : 0u, same ? "as before" : "CHANGED");
    }
    right &= same;
  }
#if defined(RT_LIGHT_LIST)
  right = right && SurfaceTorches(scene);
#endif
  return right;
}

#if defined(RENODX_TW_TRACED_GI_FORM)
// What a frame's whole reflections need, while this lives: the bridge's textures, the reflection pass's cube and depth, the host's part.
struct WholeStage {
  static constexpr UINT SIDE = 64;
  ComPtr<ID3D11ShaderResourceView> cube;
  ComPtr<ID3D11ShaderResourceView> depth;  // as the game has it: a view can read it
  bool ready = false;

  explicit WholeStage(Scene* scene) : host_before_(core::internal::host) {
    auto* device = scene->device.Get();
    auto& bridge = bridge_api::bridge;
    auto& host = core::internal::host;
    bridge.rt_reflection = MakeTexture(device, DXGI_FORMAT_R16G16B16A16_FLOAT);
    bridge.specular_f0 = MakeTexture(device, DXGI_FORMAT_R8G8B8A8_UNORM);
    const auto faces = [&](UINT side, UINT flags, UINT bind) {
      const D3D11_TEXTURE2D_DESC desc = {side, side, 1, 6, DXGI_FORMAT_R16G16B16A16_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, bind, 0, flags};
      ComPtr<ID3D11Texture2D> made;
      device->CreateTexture2D(&desc, nullptr, &made);
      return made;
    };
    bridge.rt_environment = {.texture = faces(bridge_api::RT_ENVIRONMENT_SIZE, 0, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS)};
    const ComPtr<ID3D11Texture2D> cube_texture = faces(SIDE, D3D11_RESOURCE_MISC_TEXTURECUBE, D3D11_BIND_SHADER_RESOURCE);
    const D3D11_TEXTURE2D_DESC depth_desc = {WIDTH, HEIGHT, 1, 1, DXGI_FORMAT_R32_TYPELESS, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
    const D3D11_SHADER_RESOURCE_VIEW_DESC depth_view = {.Format = DXGI_FORMAT_R32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
    ComPtr<ID3D11Texture2D> depth_texture;
    ready = bridge.rt_reflection.srv && bridge.specular_f0.srv && bridge.rt_environment.texture && cube_texture
            && SUCCEEDED(device->CreateUnorderedAccessView(bridge.rt_environment.texture.Get(), nullptr, &bridge.rt_environment.uav))
            && SUCCEEDED(device->CreateShaderResourceView(cube_texture.Get(), nullptr, &cube))
            && SUCCEEDED(device->CreateTexture2D(&depth_desc, nullptr, &depth_texture))
            && SUCCEEDED(device->CreateShaderResourceView(depth_texture.Get(), &depth_view, &depth));
    host.environment_copy = __rt_environment_copy;
    host.whole_blurs = [](ID3D11DeviceContext*) { return true; };
    host.guides_written = [] { return true; };
    host.rewrite_guides = [](ID3D11DeviceContext*) {};
  }
  WholeStage(const WholeStage&) = delete;
  WholeStage& operator=(const WholeStage&) = delete;
  ~WholeStage() {
    refused_kind.store(0);
    bridge_api::bridge.shared->rt_nrd_off &= ~bridge_api::RT_NRD_OFF_REFLECT_WHOLE;
    core::internal::whole_ready.store(false);
    bridge_api::bridge.rt_reflection = {};
    bridge_api::bridge.specular_f0 = {};
    bridge_api::bridge.rt_environment = {};
    core::internal::host = host_before_;
  }

 private:
  core::Host host_before_;
};

static bool WholeReflections(Scene* scene) {
  auto& bridge = bridge_api::bridge;
  constexpr UINT SIDE = WholeStage::SIDE;
  const WholeStage stage(scene);
  const auto& cube = stage.cube;
  const auto& depth = stage.depth;
  EXPECT(stage.ready);
  twattila::feature_settings::AaSliders aa_sliders;
  aa_sliders.method = 5.f;
  aa_sliders.ray_reconstruction = 1.f;
  core::Sliders sliders;
  sliders.sun_shadows = 1.f;
  sliders.light_bounce = 2.f;
  sliders.reflections = 1.f;
  sliders.water_reflections = 1.f;

  struct FrameOut {
    uint32_t marks = 0;  // aa::Settings::shine_marks of the frame's guides
    std::optional<Words> asked;
    uint32_t form = 0;  // the picture's b10.y
    bool bent = false;
  };
  const auto frame = [&](bool with_cube, ID3D11ShaderResourceView* pass_depth) {
    // As addon.cpp at the present: the sliders' settings, the guides', then Update (Present).
    scene->settings = core::SettingsOf(sliders, aa_sliders, 1.f);
    aa::Settings guides;
    guides.ray_reconstruction = true;
    core::Configure(scene->settings, &guides);
    Present(scene);
    bridge.reconstructing = true;
    TraceAt(scene, Place::AMBIENT_OCCLUSION);
    core::Reflections(scene->context.Get(), pass_depth, nullptr, with_cube ? cube.Get() : nullptr);
    const FrameOut out = {.marks = guides.shine_marks, .asked = Asked(3), .form = core::ReflectionForm(), .bent = bridge.normals_bent};
    bridge.normals_bent = false;  // Evaluate's
    return out;
  };
  constexpr uint32_t WHOLE = bridge_api::RT_REFLECTION_WHOLE | bridge_api::RT_REFLECTION_MATERIAL;
  const auto is_whole = [&](const FrameOut& out, bool bent) {
    return out.marks == aa::SHINE_MARKS_NVIDIA && out.asked && (out.asked->reflections & WHOLE) == WHOLE && out.asked->cube == SIDE
           && (out.asked->paths & bridge_api::RT_REFLECTIONS_SQUARED_LOBE) != 0u && out.form == 3u && out.bent == bent;
  };
  // The split, its lobe the frame's guides': `squared` behind a frame that had a cube.
  const auto is_split = [&](const FrameOut& out, bool squared) {
    return out.marks == (squared ? aa::SHINE_MARKS_NVIDIA : aa::SHINE_MARKS_NONE) && out.asked && (out.asked->reflections & WHOLE) == 0u && out.asked->cube == 0u
           && ((out.asked->paths & bridge_api::RT_REFLECTIONS_SQUARED_LOBE) != 0u) == squared && out.form == (squared ? 2u : 0u) && !out.bent;
  };
  const auto passes = [&]() -> bool {
    core::internal::whole_ready.store(false);
    split_lines.store(0);
    EXPECT(is_split(frame(true, depth.Get()), false));  // the first cube
    EXPECT(is_whole(frame(true, depth.Get()), true));
    EXPECT(is_whole(frame(true, depth.Get()), true));
    EXPECT(split_lines.load() == 0);
    EXPECT(is_split(frame(false, depth.Get()), true));  // no cube: its guides were made for one
    EXPECT(is_split(frame(true, depth.Get()), false));
    EXPECT(is_whole(frame(true, depth.Get()), true));
    // The water keeps the game's own reflection: the ground's normal in the guides is the late pass's to write over.
    sliders.water_reflections = 0.f;
    EXPECT(is_whole(frame(true, depth.Get()), false));
    sliders.water_reflections = 1.f;
    EXPECT(is_whole(frame(true, scene->depth.Get()), false));
    EXPECT(is_whole(frame(true, depth.Get()), true));
    // A trace refused: no rays' picture, no bent normals.
    refused_kind.store(3);
    const FrameOut refused = frame(true, depth.Get());
    refused_kind.store(0);
    EXPECT(refused.asked && refused.form == 0u && !refused.bent);
    EXPECT(is_whole(frame(true, depth.Get()), true));
    // The helper can not take the cube: said once, the split from the next frame on.
    split_lines.store(0);
    bridge.shared->rt_nrd_off |= bridge_api::RT_NRD_OFF_REFLECT_WHOLE;
    EXPECT(is_split(frame(true, depth.Get()), true));
    for (int again = 0; again < 3; ++again) EXPECT(is_split(frame(true, depth.Get()), false));
    EXPECT(split_lines.load() == 1);
    bridge.shared->rt_nrd_off &= ~bridge_api::RT_NRD_OFF_REFLECT_WHOLE;
    EXPECT(is_split(frame(true, depth.Get()), false));
    EXPECT(is_whole(frame(true, depth.Get()), true));
    // Skip Faint Reflections: other marks in the guides behind the same request, never with the game's look.
    const FrameOut every = frame(true, depth.Get());
    for (const auto& [rule, marks] : {std::pair{1.f, aa::SHINE_MARKS_FAINT}, std::pair{2.f, aa::SHINE_MARKS_SHARE}}) {
      sliders.reflection_faint = rule;
      const FrameOut marked = frame(true, depth.Get());
      EXPECT(marked.marks == marks && marked.asked && every.asked && marked.asked->reflections == every.asked->reflections && marked.asked->paths == every.asked->paths);
      sliders.reflection_material = 1.f;
      EXPECT(frame(true, depth.Get()).marks == aa::SHINE_MARKS_GAME);
      sliders.reflection_material = 0.f;
    }
    sliders.reflection_faint = 0.f;
    EXPECT(is_whole(frame(true, depth.Get()), true));
    // The surfaces a reflected path goes past its first: Path Tracing Bounces', all five of its steps.
    const auto asks = [&](uint32_t bounces) {
      const FrameOut out = frame(true, depth.Get());
      return out.asked && out.asked->bounces == bounces;
    };
    for (uint32_t bounces = 0; bounces <= 4; ++bounces) {
      sliders.path_bounces = static_cast<float>(bounces);
      EXPECT(asks(bounces));
    }
    // ReSTIR PT: its own row's, its third is its paths' alone; the other row's 4 is not read.
    sliders.unified = 1.f;
    for (uint32_t bounces = 1; bounces <= 3; ++bounces) {
      sliders.unified_bounces = static_cast<float>(bounces);
      EXPECT(asks(std::min(bounces, 2u)) && scene->settings.unified && scene->settings.path_bounces == bounces);
    }
    // Torch Light in Path-Traced GI saved at Off: a part of ReSTIR PT, so what a reflection meets still picks from the whole list of torches. With
    // ReSTIR GI the row counts.
    const auto asks_torches = [&] {
      const FrameOut out = frame(true, depth.Get());
      return out.asked && (out.asked->paths & bridge_api::RT_PATH_TORCH_LIGHT) != 0u;
    };
    sliders.path_torch_light = 0.f;
    EXPECT(asks_torches());
    sliders.unified = 0.f;
    EXPECT(!asks_torches());
    sliders.path_torch_light = 1.f;
    EXPECT(asks_torches());
    // The Light Bounce alone by ReSTIR PT: the same.
    sliders.bounce_pt = 2.f;
    for (uint32_t bounces = 1; bounces <= 3; ++bounces) {
      sliders.unified_bounces = static_cast<float>(bounces);
      EXPECT(asks(std::min(bounces, 2u)) && scene->settings.bounce_pt_full && scene->settings.path_bounces == bounces);
    }
    sliders.bounce_pt = 0.f;
    // The Light Bounce by single rays: none.
    sliders.light_bounce = 1.f;
    EXPECT(asks(0u));
    return true;
  };
  return passes();
}

// The game's fog drawn in this frame, its cube `side` a side, as rt_scene.hpp OnFogDraw leaves it (tw_battle_fog's draw plays that hook itself).
static void FogDrawn(Scene* scene, UINT side) {
  auto& runtime = core::internal::runtime;
  auto& objects = runtime.objects;
  const std::unique_lock lock(runtime.mutex);
  if (!runtime.settings.reflection_fog || !bridge_api::bridge.options.fog_sky || !objects.environment_copy_shader) return;
  const bool new_cube = objects.fog_sky_side != side;
  if (new_cube) {
    const D3D11_TEXTURE2D_DESC desc = {side, side, 1, 6, DXGI_FORMAT_R11G11B10_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
    ComPtr<ID3D11Texture2D> made;
    objects.fog_sky_faces.Reset();
    objects.fog_sky_side = 0;
    if (SUCCEEDED(scene->device->CreateTexture2D(&desc, nullptr, &made))
        && SUCCEEDED(scene->device->CreateShaderResourceView(made.Get(), nullptr, &objects.fog_sky_faces))) {
      objects.fog_sky_side = side;
    }
  }
  runtime.fog_sky_drawn_frame = runtime.frame;
  if (new_cube || runtime.fog_sky_frame != runtime.frame) {
    core::internal::CopyFogCube(scene->context.Get(), (bridge_api::bridge.rt_environment.frame == runtime.frame) ? runtime.environment_side : 256u);
  }
}

// No fog drawn yet, as a battle begins.
static void NoFogDrawn() {
  const std::unique_lock lock(core::internal::runtime.mutex);
  auto& runtime = core::internal::runtime;
  runtime.fog_sky_frame = UINT64_MAX;
  runtime.fog_sky_drawn_frame = UINT64_MAX;
  runtime.fog_sky_size = 0;
  runtime.objects.fog_sky_faces.Reset();
  runtime.objects.fog_sky_side = 0;
  bridge_api::bridge.options.fog_sky = false;
}

static bool ShineInPaths(Scene* scene) {
  constexpr UINT SIDE = WholeStage::SIDE;
  constexpr uint32_t ASKED = bridge_api::RT_REFLECTION_UNIFIED | bridge_api::RT_REFLECTION_LOBE_GUIDE;  // the helper's two (rt_d3d12.hpp lobes_sent)
  static constexpr std::array<uint8_t, 1> ANY_NUMBERS = {};
  auto& bridge = bridge_api::bridge;
  auto& runtime = core::internal::runtime;
  const WholeStage stage(scene);
  EXPECT(stage.ready);
  core::internal::host.lobe_roughness_guide = true;
  core::internal::host.fog_numbers = ANY_NUMBERS;
  twattila::feature_settings::AaSliders aa_sliders;
  aa_sliders.method = 5.f;
  aa_sliders.ray_reconstruction = 1.f;
  core::Sliders sliders;
  sliders.sun_shadows = 1.f;
  sliders.light_bounce = 2.f;
  sliders.unified = 1.f;
  sliders.reflections = 1.f;
  sliders.water_reflections = 1.f;
  sliders.reflection_samples = 4.f;
  sliders.water_steady = 1.f;
  sliders.water_soft = 1.f;
  sliders.reflection_graze = 1.f;
  sliders.torch_di = 0.f;  // its memory asks for the cloth as well
  const auto last = [&](auto&& change) {
    const std::unique_lock lock(runtime.mutex);
    change();
  };

  struct In {
    bool cube = true;            // the reflection pass has one
    bool pass = true;            // that pass runs: the game's Screen Space Reflections on
    bool reconstructing = true;  // Ray Reconstruction answers
    uint32_t refuse = 0;         // the request the helper refuses
    std::function<void()> before_bounce;
  };
  struct Out {
    std::optional<Words> bounce;
    std::optional<Words> reflect;
    bool reset = false;  // the picture's history thrown away
    bool fog_room = false;  // Configure asked the set for the fog's cube
    uint32_t copies = 0;  // of the cube, before the bounce
  };
  const auto frame = [&](const In& in) {
    scene->settings = core::SettingsOf(sliders, aa_sliders, 1.f);
    aa::Settings guides;
    guides.ray_reconstruction = aa_sliders.ray_reconstruction != 0.f;
    core::Configure(scene->settings, &guides);
    bridge.options.fog_sky = guides.fog_sky;  // as the next set of textures is made
    if (!in.reconstructing) bridge.reconstructing = false;
    bridge.reset_next = {};
    Present(scene);
    Out out = {.reset = bridge.reset_next[bridge_api::EVALUATE], .fog_room = guides.fog_sky, .copies = runtime.environment_count};
    bridge.reconstructing = in.reconstructing;
    TraceAt(scene, Place::AMBIENT_OCCLUSION);
    last([&] { runtime.sun_frame = runtime.frame; });
    refused_kind.store(in.refuse);
    if (in.before_bounce) in.before_bounce();
    bridge.shared->rt_reflection_flags = 0;  // TraceBounce keeps the guide's bit of the request before it: the words are this one's own
    bool held = true;
    core::internal::TraceLightBounce(scene->context.Get(), scene->prepared.Get(), WIDTH, HEIGHT, 1, scene->traced.Get(), true, &held);
    core::internal::host.guides_written = [] { return true; };
    core::internal::host.lobe_roughness_guide = true;
    if (in.pass) core::Reflections(scene->context.Get(), stage.depth.Get(), nullptr, in.cube ? stage.cube.Get() : nullptr);
    refused_kind.store(0);
    bridge.reconstructing = true;
    bridge.normals_bent = false;
    out.bounce = Asked(2);
    out.reflect = Asked(3);
    return out;
  };
  // Three frames on: the first cube, the first whole reflections, the first shine behind them.
  const auto steady = [&] {
    frame({});
    frame({});
    return frame({});
  };
  const auto asks = [&](const Out& out, uint32_t reflections = ASKED | bridge_api::RT_REFLECTION_MATERIAL) {
    return out.bounce && out.bounce->reflections == reflections && out.bounce->cube == SIDE && (out.bounce->restir & bridge_api::RT_RESTIR_UNIFIED) != 0u;
  };
  const auto asks_none = [](const Out& out) {
    return out.bounce && out.bounce->reflections == 0u && out.bounce->cube == 0u && out.bounce->cube_count == 0u
           && (out.bounce->paths & bridge_api::RT_REFLECTIONS_FOG) == 0u;
  };
  const auto hazy = [](const Out& out) { return (out.bounce->paths & bridge_api::RT_REFLECTIONS_FOG) != 0u; };

  core::internal::whole_ready.store(false);
  EXPECT(asks_none(frame({})));  // no cube before it
  const Out first_whole = frame({});
  EXPECT(asks_none(first_whole) && first_whole.reflect && (first_whole.reflect->reflections & bridge_api::RT_REFLECTION_WHOLE) != 0u);
  const Out first = frame({});
  EXPECT(asks(first) && first.bounce->cube_count == first_whole.reflect->cube_count && !hazy(first));
  EXPECT(first.reflect && (first.reflect->reflections & bridge_api::RT_REFLECTION_WHOLE) != 0u && first.reflect->cube_count == first.bounce->cube_count + 1);
  // The settings of the shared paths, and what the player saved.
  const core::Settings& shared = scene->settings;
  EXPECT(shared.reflections_unified && !shared.water_steady && !shared.water_soft && !shared.reflection_graze && shared.reflection_samples == 1u);
  EXPECT((twattila::material_id::marks_wanted.load() & twattila::material_id::MARKS_RAYS) != 0u);
  // Shine on Rough Surfaces: Game's Look.
  sliders.reflection_material = 1.f;
  EXPECT(asks(frame({}), ASKED));
  sliders.reflection_material = 0.f;
  EXPECT(asks(frame({})));
  // Skip Faint Reflections: the paths are asked for the same.
  sliders.reflection_faint = 1.f;
  EXPECT(asks(frame({})));
  sliders.reflection_faint = 0.f;
  EXPECT(asks(frame({})));
  // A frame without a cube: its own bounce still stands behind a whole one, the next two do not.
  EXPECT(asks(frame({.cube = false})));
  EXPECT(asks_none(frame({})) && asks_none(frame({})) && asks(frame({})));
  // The helper refuses the reflections: the picture had the game's.
  EXPECT(asks(frame({.refuse = 3})));
  EXPECT(asks_none(frame({})) && asks(frame({})));
  // No reflection pass in a frame: nobody would show the shine.
  EXPECT(asks(frame({.pass = false})));
  EXPECT(asks_none(frame({})) && asks_none(frame({})) && asks(frame({})));
  // Without the F0, the guides, or the guide in the lobe's unit.
  const bridge_api::Texture f0 = std::exchange(bridge.specular_f0, {});
  const bool without_f0 = asks_none(frame({}));
  bridge.specular_f0 = f0;
  EXPECT(without_f0 && asks(steady()));
  EXPECT(asks_none(frame({.before_bounce = [] { core::internal::host.guides_written = [] { return false; }; }})));
  EXPECT(asks_none(frame({.before_bounce = [] { core::internal::host.lobe_roughness_guide = false; }})));
  // Ray Reconstruction does not answer: NRD's frame, with the shine; at the game's look without.
  EXPECT(asks(frame({.reconstructing = false})) && asks(steady()));
  sliders.reflection_material = 1.f;
  EXPECT(asks_none(frame({.reconstructing = false})));
  sliders.reflection_material = 0.f;
  EXPECT(asks(steady()));

  // The haze: behind the last frame's fog draw. The first one's cube goes over with this request, later ones came with the reflections' own.
  const auto fog_drawn = [&](UINT side) { FogDrawn(scene, side); };
  NoFogDrawn();
  sliders.reflection_fog = 1.f;
  Out before = frame({});
  EXPECT(asks(before) && !hazy(before));
  fog_drawn(SIDE);
  const Out in_haze = frame({});
  EXPECT(asks(in_haze) && hazy(in_haze) && in_haze.bounce->cube_count == before.reflect->cube_count + 1);
  const Out stale = frame({});
  EXPECT(asks(stale) && !hazy(stale) && stale.bounce->cube_count == in_haze.reflect->cube_count);
  EXPECT(in_haze.reflect->cube_count == in_haze.bounce->cube_count + 2);  // the sky's cube and the fog's
  // The game drew its sky behind the reflections' copy, and its fog reads a new cube: that one stands there at the battles' side.
  last([&] { bridge.rt_environment.frame = UINT64_MAX; });
  fog_drawn(2 * SIDE);
  const Out other_side = frame({});
  EXPECT(asks(other_side) && !hazy(other_side));
  fog_drawn(SIDE);
  sliders.reflection_fog = 0.f;
  EXPECT(!hazy(frame({})));
  sliders.reflection_fog = 1.f;
  // Without the shine the haze lies on the matte paths alone, with the side of the fog's last copy: the sky's, or the battles' in a frame
  // without that one; an old fog, or one whose cube was not copied, on none.
  constexpr UINT ALONE = 256;
  const auto matte = [&](const Out& out, uint32_t side) {
    return out.bounce && out.bounce->reflections == 0u && hazy(out) && out.bounce->cube == side && out.bounce->cube_count == out.copies && out.copies != 0 && out.fog_room;
  };
  frame({.cube = false});
  fog_drawn(SIDE);
  EXPECT(matte(frame({}), ALONE));
  EXPECT(asks_none(frame({.before_bounce = [] { core::internal::host.lobe_roughness_guide = false; }})) && asks(steady()));

  // Own Pass: the reflections' own rows again, Ray Reconstruction from the beginning, once.
  EXPECT(!frame({}).reset);
  sliders.unified_reflections = 1.f;
  const Out own = frame({});
  EXPECT(own.reset && asks_none(own) && !scene->settings.reflections_unified && scene->settings.unified);
  EXPECT(scene->settings.water_steady && scene->settings.water_soft && scene->settings.reflection_graze && scene->settings.reflection_samples == 4u);
  EXPECT((twattila::material_id::marks_wanted.load() & twattila::material_id::MARKS_RAYS) != 0u);  // the paths still ask for the cloth
  EXPECT(!frame({}).reset);
  fog_drawn(SIDE);
  EXPECT(matte(frame({}), SIDE));
  sliders.unified_reflections = 0.f;
  const Out back = frame({});
  EXPECT(back.reset && asks(back) && !frame({}).reset);
  // Reflections off, NRD in Ray Reconstruction's place, ReSTIR GI.
  sliders.reflections = 0.f;
  EXPECT(asks_none(frame({})) && !scene->settings.reflections_unified);
  // There the fog's draw takes the battles' side; the Rays step has the haze too.
  fog_drawn(SIDE);
  EXPECT(matte(frame({.pass = false}), ALONE));
  fog_drawn(6 * SIDE);  // 256 does not divide it
  EXPECT(asks_none(frame({.pass = false})));
  fog_drawn(SIDE);
  last([&] { runtime.fog_sky_size = 0; });
  EXPECT(asks_none(frame({.pass = false})));
  sliders.reflection_fog = 0.f;
  fog_drawn(SIDE);
  const Out row_off = frame({.pass = false});
  EXPECT(asks_none(row_off) && !row_off.fog_room);
  sliders.reflection_fog = 1.f;
  sliders.light_bounce = 1.f;
  frame({.pass = false});
  fog_drawn(SIDE);
  EXPECT(matte(frame({.pass = false}), ALONE));
  EXPECT((twattila::material_id::marks_wanted.load() & twattila::material_id::MARKS_RAYS) != 0u);  // ReSTIR GI's paths too, whatever cleans them
  sliders.light_bounce = 0.f;
  EXPECT(!frame({.pass = false}).fog_room);
  EXPECT((twattila::material_id::marks_wanted.load() & twattila::material_id::MARKS_RAYS) == 0u);
  // Path-Traced Torch Light without paths: its memory asks for the cloth too, and the trace for the guides that hold the mark, also where
  // every pixel picks from the whole list of torches: the helper falls back to the tiles' lists when that has no room.
  sliders.torch_di = 1.f;
  sliders.torch_light = 1.f;  // Game's Look: a real torch is picked from the whole list
  sliders.coloured_shadows = 0.f;  // asks for the guides too
  frame({.pass = false});
  EXPECT((twattila::material_id::marks_wanted.load() & twattila::material_id::MARKS_RAYS) != 0u);
  EXPECT(!core::internal::TraceReadsNormals(scene->settings, false, true));  // the cloth's mark alone, which no decal changes
  EXPECT(core::internal::ListedWhole(scene->settings) && core::internal::TraceTakesGuides(scene->settings, false, true));
  sliders.torch_di = 0.f;
  frame({.pass = false});
  EXPECT(!core::internal::TraceTakesGuides(scene->settings, false, true));
  sliders.torch_light = core::Sliders{}.torch_light;
  sliders.coloured_shadows = core::Sliders{}.coloured_shadows;
  sliders.torch_di = 0.f;
  sliders.light_bounce = 2.f;
  frame({.pass = false});
  sliders.reflections = 1.f;
  aa_sliders.ray_reconstruction = 0.f;
  sliders.denoiser = 1.f;
  frame({.reconstructing = false});
  frame({.reconstructing = false});
  // NRD: the shared paths too; at the game's look, whose shine has no colour to divide by, the separate rays.
  const Out nrd = frame({.reconstructing = false});
  EXPECT(asks(nrd) && scene->settings.reflections_unified && !scene->settings.water_soft && scene->settings.reflection_samples == 1u);
  sliders.reflection_material = 1.f;
  frame({.reconstructing = false});
  const Out nrd_look = frame({.reconstructing = false});
  EXPECT(asks_none(nrd_look) && scene->settings.unified && !scene->settings.reflections_unified && scene->settings.water_soft);
  sliders.reflection_material = 0.f;
  // AMD's denoiser keeps the reflections' own rays.
  sliders.denoiser = static_cast<float>(twattila::ray_regeneration::DENOISER_RAY_REGENERATION);
  EXPECT(!core::SettingsOf(sliders, aa_sliders, 1.f).reflections_unified && core::SettingsOf(sliders, aa_sliders, 1.f).unified);
  sliders.denoiser = static_cast<float>(twattila::ray_regeneration::DENOISER_NRD);
  sliders.unified_reflections = 1.f;
  frame({.reconstructing = false});
  fog_drawn(SIDE);
  EXPECT(matte(frame({.reconstructing = false}), SIDE));
  sliders.unified_reflections = 0.f;
  aa_sliders.ray_reconstruction = 1.f;
  sliders.unified = 0.f;
  steady();
  EXPECT(asks_none(frame({})) && !scene->settings.reflections_unified);
  fog_drawn(SIDE);
  EXPECT(matte(frame({}), SIDE));

  // addon.cpp's own line: NVIDIA's guide, under the shared paths' water and without them.
  aa::Settings aa_settings;
#include "attila64_water_guide.hpp"
  EXPECT(aa_settings.water_guide == aa::WATER_GUIDE_NVIDIA);
  NoFogDrawn();
  return true;
}

static bool ShineRows(Scene* /*scene*/) {
  static constexpr std::array<uint8_t, 1> ANY_COPY = {};
  constexpr const char* TAKEN = "RayTracedReflectionSamples";
  constexpr const char* STEADY = "RayTracedWaterSteady";
  constexpr const char* ROW = "PathTracedUnifiedReflections";
  constexpr const char* HAZE = "RayTracedReflectionFog";
  constexpr const char* FAINT = "RayTracedReflectionFaint";
  constexpr const char* CAUSTICS = "PathTracedNoCaustics";
  constexpr const char* NEW_AREAS = "PathTracedNewAreas";
  constexpr const char* DISTANCE = "RayTracedBounceCameraRange";
  constexpr const char* FEWER = "RayTracedPathsByDlss";
  PageRows& rows = Page();
  const auto row = [&](const char* key) -> const renodx::utils::settings::Setting& { return **std::ranges::find(rows.settings, std::string(key), &renodx::utils::settings::Setting::key); };
  const auto shown = [&](const char* key) { return row(key).is_visible == nullptr || row(key).is_visible(); };
  const auto copy = std::exchange(core::internal::host.environment_copy, std::span<const uint8_t>(ANY_COPY));
  const bool water_pass = std::exchange(core::internal::water_pass, true);
  // addon.cpp's own line: when the haze's row is not grey.
  const struct {
    const float& ssr_hierarchical;
  } shader_injection = {rows.hierarchical};
  const auto haze_enabled = [&shader_injection, &rt_sliders = rows.rays, &aa_sliders = rows.aa]() -> bool {
#include "attila64_haze_row.hpp"
  };
  const auto passes = [&]() -> bool {
    rows.aa.ray_reconstruction = 1.f;
    // The haze's row: with the reflections or a traced Light Bounce.
    for (const float reflections : {0.f, 1.f}) {
      rows.rays.reflections = reflections;
      for (const int bounce : {page::GI_OFF, page::GI_RAYS, page::GI_PATHS, page::GI_UNIFIED}) {
        page::ChooseGi(rows.bindings, bounce);
        const bool there = reflections != 0.f || bounce != page::GI_OFF;
        EXPECT(shown(HAZE) == there && haze_enabled() == there);
      }
    }
    // And with NVIDIA's (1) or AMD's (2) reflections from the screen, no ray traced at all.
    rows.rays.reflections = 0.f;
    page::ChooseGi(rows.bindings, page::GI_OFF);
    for (const float method : {1.f, 2.f, 0.f}) {
      rows.hierarchical = method;
      EXPECT(shown(HAZE) == (method != 0.f) && haze_enabled() == (method != 0.f));
    }
    rows.rays.reflections = 1.f;
    page::ChooseGi(rows.bindings, page::GI_UNIFIED);
    page::ChooseAo(rows.bindings, page::AO_PATHS);
    EXPECT(row(ROW).default_value == 0.f && row(ROW).labels.size() == 2 && *row(ROW).binding == 0.f && shown(ROW) && !shown(TAKEN) && !shown(STEADY));
    EXPECT(row(FAINT).default_value == 0.f && row(FAINT).labels.size() == 3 && !row(FAINT).is_enabled());  // the paths bring the shine
    EXPECT(row(CAUSTICS).default_value == 0.f && row(DISTANCE).default_value == 0.f && row(FEWER).default_value == 0.f && shown(CAUSTICS) && !shown(DISTANCE) && !shown(FEWER));
    EXPECT(row(NEW_AREAS).default_value == 0.f && row(NEW_AREAS).labels.size() == 3 && row(NEW_AREAS).binding == &rows.rays.pt_fallback && shown(NEW_AREAS));
    *row(ROW).binding = 1.f;
    EXPECT(shown(ROW) && shown(TAKEN) && row(FAINT).is_enabled());
    *row(ROW).binding = 0.f;
    rows.rays.reflections = 0.f;
    EXPECT(!shown(ROW));
    rows.rays.reflections = 1.f;
    rows.aa.ray_reconstruction = 0.f;  // NRD
    EXPECT(shown(ROW) && !shown(TAKEN) && !row(FAINT).is_enabled());
    rows.rays.reflection_material = 1.f;  // the game's look: the separate rays alone
    EXPECT(!shown(ROW) && shown(TAKEN));
    rows.rays.reflection_material = 0.f;
    rows.aa.ray_reconstruction = 1.f;
    core::internal::host.environment_copy = {};
    EXPECT(!shown(ROW) && shown(TAKEN));
    core::internal::host.environment_copy = ANY_COPY;
    page::ChooseGi(rows.bindings, page::GI_PATHS);
    EXPECT(!shown(ROW) && shown(TAKEN));
    // Ray Reconstruction alone takes each pixel's own paths, which the distance and Fewer Rays by DLSS Mode are for.
    EXPECT(!shown(CAUSTICS) && shown(DISTANCE) && shown(FEWER));
    rows.aa.ray_reconstruction = 0.f;
    EXPECT(!shown(DISTANCE) && !shown(FEWER));
    rows.aa.ray_reconstruction = 1.f;
    page::ChooseGi(rows.bindings, page::GI_OFF);
    EXPECT(!shown(CAUSTICS) && !shown(NEW_AREAS) && !shown(DISTANCE));
    page::ChooseGi(rows.bindings, page::GI_PATHS);
    // Steadier Water: under whole reflections with the Built-in denoiser alone, elsewhere always.
    for (const bool whole : {true, false}) {
      core::internal::host.environment_copy = whole ? std::span<const uint8_t>(ANY_COPY) : std::span<const uint8_t>();
      for (const float denoiser : {0.f, 1.f}) {
        rows.rays.denoiser = denoiser;
        for (const bool reconstructing : {false, true}) {
          bridge_api::bridge.reconstructing = reconstructing;
          EXPECT(shown(STEADY) == (!whole || (denoiser == 0.f && !reconstructing)));
        }
      }
    }
    return true;
  };
  const bool reconstructed_before = bridge_api::bridge.reconstructing;
  const bool passed = passes();
  bridge_api::bridge.reconstructing = reconstructed_before;
  rows.rays.denoiser = core::Sliders{}.denoiser;
  rows.rays.unified_reflections = 0.f;
  rows.hierarchical = 0.f;
  core::internal::water_pass = water_pass;
  core::internal::host.environment_copy = copy;
  return passed;
}

static bool ShineLimit(Scene* scene) {
  static constexpr std::array<uint8_t, 1> ANY_COPY = {};
  constexpr const char* ROW = "RayTracedReflectionLimit";
  auto& host = core::internal::host;
  auto& bridge = bridge_api::bridge;
  auto& runtime = core::internal::runtime;
  const auto ground = std::exchange(host.ground_colour, std::span<const uint8_t>(ANY_COPY));
  const WholeStage stage(scene);
  EXPECT(stage.ready);
  host.lobe_roughness_guide = true;
  twattila::feature_settings::AaSliders aa_sliders;
  aa_sliders.method = 5.f;
  aa_sliders.ray_reconstruction = 1.f;
  core::Sliders sliders;
  sliders.sun_shadows = 1.f;
  sliders.light_bounce = 2.f;
  sliders.reflections = 1.f;
  // The limits of a frame's two requests, the bounce's first; three frames on, behind whole reflections.
  const auto limits = [&]() -> std::array<uint32_t, 2> {
    for (int frame = 0; frame < 3; ++frame) {
      scene->settings = core::SettingsOf(sliders, aa_sliders, 1.f);
      aa::Settings guides;
      guides.ray_reconstruction = true;
      core::Configure(scene->settings, &guides);
      Present(scene);
      bridge.reconstructing = true;
      TraceAt(scene, Place::AMBIENT_OCCLUSION);
      {
        const std::unique_lock lock(runtime.mutex);
        runtime.sun_frame = runtime.frame;
      }
      bridge.shared->rt_reflection_flags = 0;
      bool held = true;
      core::internal::TraceLightBounce(scene->context.Get(), scene->prepared.Get(), WIDTH, HEIGHT, 1, scene->traced.Get(), true, &held);
      host.guides_written = [] { return true; };
      core::Reflections(scene->context.Get(), stage.depth.Get(), nullptr, stage.cube.Get());
      bridge.normals_bent = false;
    }
    const std::optional<Words> bounce = Asked(2);
    const std::optional<Words> reflect = Asked(3);
    if (!bounce || !reflect || (reflect->reflections & bridge_api::RT_REFLECTION_WHOLE) == 0u) return {~0u, ~0u};
    return {(bounce->reflections >> bridge_api::RT_REFLECTION_LIMIT_SHIFT) & 255u, (reflect->reflections >> bridge_api::RT_REFLECTION_LIMIT_SHIFT) & 255u};
  };
  using Limits = std::array<uint32_t, 2>;
  PageRows& rows = Page();
  const auto copy = std::exchange(host.environment_copy, std::span<const uint8_t>(ANY_COPY));
  const auto passes_rows = [&]() -> bool {
    const auto row = std::ranges::find(rows.settings, std::string(ROW), &renodx::utils::settings::Setting::key);
    EXPECT(row != rows.settings.end() && (*row)->default_value == 0.f && (*row)->labels.size() == 3);
    const auto shown = [&] { return (*row)->is_visible == nullptr || (*row)->is_visible(); };
    rows.aa.ray_reconstruction = 1.f;
    rows.rays.reflections = 1.f;
    page::ChooseGi(rows.bindings, page::GI_PATHS);
    EXPECT(shown());
    page::ChooseGi(rows.bindings, page::GI_UNIFIED);
    page::ChooseAo(rows.bindings, page::AO_PATHS);
    EXPECT(!shown());                  // the paths bring the shine
    rows.aa.ray_reconstruction = 0.f;  // NRD: they do there too
    EXPECT(!shown());
    rows.rays.unified_reflections = 1.f;  // the reflections' own rays again
    EXPECT(shown());
    rows.rays.unified_reflections = 0.f;
    rows.rays.reflection_material = 1.f;  // at the game's look NRD takes no shine of the paths
    EXPECT(shown());
    rows.rays.reflection_material = 0.f;
    rows.rays.unified_reflections = 1.f;
    rows.rays.reflections = 0.f;
    EXPECT(!shown());
    rows.rays.reflections = 1.f;
    host.ground_colour = {};
    EXPECT(!shown());
    host.ground_colour = ANY_COPY;
    rows.rays.unified_reflections = 0.f;
    return true;
  };
  const bool right_rows = passes_rows();
  host.environment_copy = copy;
  const auto passes_words = [&]() -> bool {
    EXPECT((limits() == Limits{0u, 0u}));
    sliders.reflection_limit = 1.f;
    EXPECT((limits() == Limits{153u, 153u}));
    sliders.reflection_limit = 2.f;
    EXPECT((limits() == Limits{77u, 77u}));
    sliders.reflection_limit_test = 0.4f;
    EXPECT((limits() == Limits{102u, 102u}));
    sliders.reflection_limit_test = 0.f;
    sliders.reflection_material = 1.f;  // the game's look: the bounce's ray knows no such shine, the sky stands in
    EXPECT((limits() == Limits{0u, 77u}));
    sliders.reflection_material = 0.f;
    sliders.unified = 1.f;
    EXPECT((limits() == Limits{0u, 0u}) && scene->settings.reflections_unified);
    return true;
  };
  const bool right_words = passes_words();
  host.ground_colour = ground;
  return right_rows && right_words;
}
#else
static bool ShineLimit(Scene* /*scene*/) { return true; }
static bool WholeReflections(Scene* /*scene*/) { return true; }
static bool ShineInPaths(Scene* /*scene*/) { return true; }
static bool ShineRows(Scene* /*scene*/) { return true; }
#endif

static bool RangeAsked(Scene* scene) {
  constexpr std::array METRES = {1.0e6f, 100.f, 50.f, 25.f};
  constexpr float CAMPAIGN_METRE = 0.04f;
  twattila::feature_settings::AaSliders aa_sliders;
  aa_sliders.method = 5.f;
  aa_sliders.ray_reconstruction = 1.f;
  const float host_metre = std::exchange(core::internal::host.campaign_metre, CAMPAIGN_METRE);
  bool ok = true;
  for (const bool campaign : {false, true}) {
    history::campaign_frames.store(campaign ? 1u : 0u);
    for (const bool unified : {false, true}) {
      scene->settings.unified = unified;
      for (size_t step = 0; step < METRES.size(); ++step) {
        core::Sliders sliders;
        sliders.light_bounce = 2.f;
#if !defined(RENODX_TW_TRACED_GI_FORM)
        sliders.path_ambient = 1.f;
#endif
        sliders.unified = unified ? 1.f : 0.f;
        sliders.unified_range = static_cast<float>(step);
        scene->settings.light_bounce_range = core::SettingsOf(sliders, aa_sliders, 1.f).light_bounce_range;
        const auto bounce = BounceFrame(scene, {}).bounce;
        const float wanted = METRES[step] * (campaign ? CAMPAIGN_METRE : 1.f);
        const bool sent = bounce.has_value() && bounce->range == wanted && bounce->ambient_range == wanted;
        if (tw_unified_mutant == 0 && !sent) {
          std::printf("  %s, %s, step %zu: %g and %g units asked, %g wanted\n", campaign ? "campaign" : "battle", unified ? "ReSTIR PT" : "ReSTIR GI", step,
                      bounce.has_value() ? bounce->range : -1.f, bounce.has_value() ? bounce->ambient_range : -1.f, wanted);
        }
        ok = ok && sent;
      }
    }
  }
  history::campaign_frames.store(0);
  core::internal::host.campaign_metre = host_metre;
  return ok;
}

#if defined(RENODX_TW_TRACED_GI_FORM)
static bool SkyPicture(Scene* scene, bool in_fog) {
  auto* device = scene->device.Get();
  auto& bridge = bridge_api::bridge;
  auto& host = core::internal::host;
  constexpr UINT SIDE = 64;
  const auto faces = [&](UINT side, DXGI_FORMAT format, UINT flags, UINT bind) {
    const D3D11_TEXTURE2D_DESC desc = {side, side, 1, 6, format, {1, 0}, D3D11_USAGE_DEFAULT, bind, 0, flags};
    ComPtr<ID3D11Texture2D> made;
    device->CreateTexture2D(&desc, nullptr, &made);
    return made;
  };
  const auto new_slices = [&] {
    bridge.rt_environment = {.texture = faces(bridge_api::RT_ENVIRONMENT_SIZE, DXGI_FORMAT_R16G16B16A16_FLOAT, 0, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS)};
    return bridge.rt_environment.texture && SUCCEEDED(device->CreateUnorderedAccessView(bridge.rt_environment.texture.Get(), nullptr, &bridge.rt_environment.uav));
  };
  // The sun draw's cubes: a battle's; the campaign map's, which the whole reflections take and the map's own draws alone keep out of Sky
  // Light; one of 8 bits a colour; one larger than the room; a battle's at another side; at one that divides no other cube; none.
  constexpr UINT MAP_SIDE = 1024;
  constexpr UINT UNEVEN_SIDE = 96;
  enum Cube : uint8_t { BATTLE, CAMPAIGN, EIGHT_BITS, LARGE, WIDER, UNEVEN, NO_CUBE };
  std::array<ComPtr<ID3D11ShaderResourceView>, NO_CUBE + 1> cubes;
  EXPECT(new_slices());
  for (const auto [cube, side, format] : {std::tuple{BATTLE, SIDE, DXGI_FORMAT_R11G11B10_FLOAT}, std::tuple{CAMPAIGN, MAP_SIDE, DXGI_FORMAT_R16G16B16A16_FLOAT},
                                          std::tuple{EIGHT_BITS, SIDE, DXGI_FORMAT_BC1_UNORM_SRGB}, std::tuple{LARGE, 2048u, DXGI_FORMAT_R11G11B10_FLOAT},
                                          std::tuple{WIDER, 2 * SIDE, DXGI_FORMAT_R11G11B10_FLOAT}, std::tuple{UNEVEN, UNEVEN_SIDE, DXGI_FORMAT_R11G11B10_FLOAT}}) {
    const ComPtr<ID3D11Texture2D> texture = faces(side, format, D3D11_RESOURCE_MISC_TEXTURECUBE, D3D11_BIND_SHADER_RESOURCE);
    EXPECT(texture && SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &cubes[cube])));
  }
  bridge.rt_reflection = MakeTexture(device, DXGI_FORMAT_R16G16B16A16_FLOAT);
  bridge.specular_f0 = MakeTexture(device, DXGI_FORMAT_R8G8B8A8_UNORM);
  const auto host_before = host;
  host.environment_copy = __rt_environment_copy;
  host.whole_blurs = [](ID3D11DeviceContext*) { return true; };
  host.guides_written = [] { return true; };
  host.rewrite_guides = [](ID3D11DeviceContext*) {};
  static constexpr std::array<uint8_t, 1> ANY_NUMBERS = {};
  if (in_fog) {
    host.fog_numbers = ANY_NUMBERS;
  }

  twattila::feature_settings::AaSliders aa_sliders;
  aa_sliders.method = 5.f;
  aa_sliders.ray_reconstruction = 1.f;
  core::Sliders sliders;
  sliders.sun_shadows = 1.f;
  sliders.light_bounce = 2.f;
  sliders.reflection_fog = in_fog ? 1.f : 0.f;
  struct FrameOut {
    std::optional<Words> bounce;
    std::optional<Words> reflections;
    bool textures = false;    // the set is asked for the cube's slices
    bool fog_room = false;    // and for the fog's
    bool missing = false;     // the page's word
    uint32_t copies = 0;      // before this frame
    uint32_t copied = 0;      // in it, before its fog draw: the sky's cube, and the fog's
  };
  // `fog_side`: the game's fog drawn behind it, from a cube of that side.
  const auto frame = [&](Cube cube, uint32_t fog_side = 0, bool reflection_pass = true) {
    scene->settings = core::SettingsOf(sliders, aa_sliders, 1.f);
    aa::Settings set;
    set.ray_reconstruction = true;
    core::Configure(scene->settings, &set);
    bridge.options.fog_sky = set.fog_sky;  // as the next set of textures is made
    FrameOut out = {.textures = set.sky_picture || set.whole_reflections, .fog_room = set.fog_sky, .copies = core::internal::runtime.environment_count};
    history::campaign_frames.store((cube == CAMPAIGN) ? 1u : 0u);  // as the map's draws of the frame before left it: they say 2, the present takes 1
    out.bounce = BounceFrame(scene, {.sky = cubes[cube].Get()}).bounce;
    out.missing = core::internal::sky_picture_missing.load();
    if (reflection_pass) {
      core::Reflections(scene->context.Get(), nullptr, nullptr, cubes[(cube == NO_CUBE) ? BATTLE : cube].Get());
    }
    out.reflections = Asked(3);
    out.copied = core::internal::runtime.environment_count - out.copies;
    if (fog_side != 0) FogDrawn(scene, fog_side);
    return out;
  };
  const auto form = [](const FrameOut& out) { return out.bounce ? ((out.bounce->restir >> bridge_api::RT_RESTIR_SKY_FORM_SHIFT) & 3u) : 9u; };
  const auto games_look = [&](const FrameOut& out, bool missing) { return form(out) == 1u && out.bounce->cube == 0u && out.bounce->cube_count == 0u && out.missing == missing; };
  const auto nvidias = [&](const FrameOut& out) {
    return form(out) == 2u && out.bounce->cube == SIDE && out.bounce->cube_count == out.copies + 1 && out.copied == 1u && !out.missing && out.textures;
  };
  // The reflections' pass asks with Reflections off too: for their occlusion alone. Beside whole reflections nobody asks for it.
  const auto asked_for = [](const FrameOut& out, uint32_t wanted) {
    return out.reflections && (out.reflections->paths & (bridge_api::RT_REFLECTIONS | bridge_api::RT_SPECULAR_OCCLUSION)) == wanted;
  };
  const auto passes = [&]() -> bool {
    core::internal::whole_ready.store(false);
    core::internal::runtime.sky_cube_refused = {UINT32_MAX, 0};
    cube_lines.store(0);
    for (const bool reflections : {false, true}) {
      sliders.reflections = reflections ? 1.f : 0.f;
      sliders.sky_light = 0.f;
      Restart(scene);
      EXPECT(new_slices());
      frame(BATTLE);  // the sky comes in the second
      for (int again = 0; again < 3; ++again) {
        const FrameOut out = frame(BATTLE);
        EXPECT(games_look(out, false) && out.textures == reflections && out.copied == (reflections ? 1u : 0u));
      }
      // The row turned on in a running battle: that very frame has the sky its sun draw reads.
      sliders.sky_light = 1.f;
      EXPECT(new_slices());
      for (int again = 0; again < 4; ++again) {
        const FrameOut out = frame(BATTLE);
        EXPECT(nvidias(out) && (reflections || asked_for(out, bridge_api::RT_SPECULAR_OCCLUSION)));
        EXPECT(!reflections || (asked_for(out, bridge_api::RT_REFLECTIONS) && out.reflections->cube == SIDE) || again == 0);
      }
      // The game's Screen Space Reflections off: no reflection pass.
      for (int again = 0; again < 3; ++again) {
        EXPECT(nvidias(frame(BATTLE, 0, false)));
      }
      EXPECT(new_slices());
      EXPECT(nvidias(frame(BATTLE)));
      for (const Cube no_light : {NO_CUBE, CAMPAIGN, EIGHT_BITS, LARGE}) {
        EXPECT(games_look(frame(no_light), true));
        EXPECT(games_look(frame(no_light), true));
        EXPECT(nvidias(frame(BATTLE)));
      }
      // The map's cube goes to the whole reflections alone, at its own side; without them nobody copies it.
      frame(CAMPAIGN);
      const FrameOut on_map = frame(CAMPAIGN);
      EXPECT(games_look(on_map, true) && on_map.copied == reflections);
      EXPECT(asked_for(on_map, reflections ? bridge_api::RT_REFLECTIONS : bridge_api::RT_SPECULAR_OCCLUSION));
      EXPECT(!reflections || on_map.reflections->cube == MAP_SIDE);
      EXPECT(nvidias(frame(BATTLE)));
      EXPECT(cube_lines.load() == (reflections ? 4 : 2));  // no cube and the large one, once each
      // Every traced place of the slider.
      for (const auto [bounce, unified] : {std::pair{1.f, 0.f}, std::pair{2.f, 1.f}}) {
        sliders.light_bounce = bounce;
        sliders.unified = unified;
        frame(BATTLE);
        EXPECT(nvidias(frame(BATTLE)));
      }
      sliders.light_bounce = 0.f;
      EXPECT(!core::SettingsOf(sliders, aa_sliders, 1.f).sky_picture);
      sliders.light_bounce = 2.f;
      sliders.unified = 0.f;
    }
    return true;
  };
  const auto passes_in_fog = [&]() -> bool {
    const auto hazy = [](const FrameOut& out) { return out.bounce && (out.bounce->paths & bridge_api::RT_REFLECTIONS_FOG) != 0u; };
    const auto in_the_sky = [&](const FrameOut& out) {
      return form(out) == 2u && hazy(out) && out.fog_room && out.bounce->cube == SIDE && out.bounce->cube_count == out.copies + 2 && out.copied == 2u && !out.missing;
    };
    const auto bare = [&](const FrameOut& out) { return nvidias(out) && !hazy(out); };
    core::internal::whole_ready.store(false);
    NoFogDrawn();
    for (const bool reflections : {false, true}) {
      sliders.reflections = reflections ? 1.f : 0.f;
      sliders.sky_light = 1.f;
      sliders.reflection_fog = 1.f;
      Restart(scene);
      EXPECT(new_slices());
      frame(BATTLE, SIDE);  // the paths' sky comes in the second
      for (int again = 0; again < 3; ++again) EXPECT(in_the_sky(frame(BATTLE, SIDE)));
      // The game's Screen Space Reflections off: no reflection pass.
      for (int again = 0; again < 3; ++again) EXPECT(in_the_sky(frame(BATTLE, SIDE, false)));
      // A sun draw without a cube: Game's Look in that frame, its haze still there.
      const FrameOut none = frame(NO_CUBE, SIDE);
      EXPECT(form(none) == 1u && none.missing && hazy(none) && none.bounce->cube == SIDE && none.bounce->cube_count == none.copies);
      EXPECT(in_the_sky(frame(BATTLE, SIDE)));
      // The sky of another side than last frame's: the fog's cube comes with it, at its side.
      const FrameOut wider = frame(WIDER, SIDE);
      EXPECT(form(wider) == 2u && hazy(wider) && wider.bounce->cube == 2 * SIDE && wider.bounce->cube_count == wider.copies + 2);
      EXPECT(in_the_sky(frame(BATTLE, SIDE)));
      // A frame without the fog's draw: its last numbers stand for one more bounce, as the sky's picture.
      EXPECT(in_the_sky(frame(BATTLE)));
      EXPECT(bare(frame(BATTLE, UNEVEN_SIDE)));  // no side here divides that cube
      EXPECT(bare(frame(BATTLE, 2 * SIDE)));
      EXPECT(in_the_sky(frame(BATTLE, 2 * SIDE)));
      // The fog's cube last copied alone, at the battles' side, and a sky whose side does not divide it: that sky alone.
      frame(NO_CUBE, 2 * SIDE, false);
      const FrameOut uneven = frame(UNEVEN, 2 * SIDE);
      EXPECT(form(uneven) == 2u && !hazy(uneven) && uneven.bounce->cube == UNEVEN_SIDE && uneven.bounce->cube_count == uneven.copies + 1);
      EXPECT(in_the_sky(frame(BATTLE, SIDE)));
      sliders.reflection_fog = 0.f;
      const FrameOut off = frame(BATTLE, SIDE);
      EXPECT(bare(off) && off.fog_room == reflections);
      sliders.reflection_fog = 1.f;
      EXPECT(bare(frame(BATTLE, SIDE)));  // no fog draw was kept while the row was off
      EXPECT(in_the_sky(frame(BATTLE, SIDE)));
      sliders.sky_light = 0.f;
      for (const uint32_t side : {SIDE, reflections ? SIDE : 256u}) {
        const FrameOut look = frame(BATTLE, SIDE);
        EXPECT(form(look) == 1u && hazy(look) && look.bounce->cube == side && look.bounce->cube_count == look.copies);
      }
    }
    return true;
  };
  const bool passed = in_fog ? passes_in_fog() : passes();
  core::internal::whole_ready.store(false);
  core::internal::sky_picture_missing.store(false);
  history::campaign_frames.store(0);
  bridge.rt_reflection = {};
  bridge.specular_f0 = {};
  bridge.rt_environment = {};
  host = host_before;
  NoFogDrawn();
  EXPECT(passed);
  if (in_fog) return true;

  PageRows& rows = Page(true, true);
  const auto row = std::ranges::find(rows.settings, std::string("PathTracedSkyLight"), &renodx::utils::settings::Setting::key);
  EXPECT(row != rows.settings.end() && (*row)->default_value == 0.f && (*row)->labels.size() == 2 && rows.rays.sky_light == 0.f);
  for (const int method : {page::GI_OFF, page::GI_GTVBGI, page::GI_RAYS, page::GI_PATHS, page::GI_UNIFIED}) {
    page::ChooseGi(rows.bindings, method);
    EXPECT((*row)->is_visible() == (method >= page::GI_RAYS) && (*row)->is_enabled());
  }
  renodx::utils::settings::settings = &rows.settings;
  const auto press = [&](const char* label) {
    rows.rays.sky_light = 1.f;
    (*std::ranges::find_if(rows.settings, [label](const renodx::utils::settings::Setting* setting) {
      return setting->value_type == renodx::utils::settings::SettingValueType::BUTTON && setting->label == label;
    }))->on_change();
    return rows.rays.sky_light;
  };
  const bool by_preset = press("RT/PT") == 0.f;
  const bool by_reset = press("Reset") == 0.f;
  renodx::utils::settings::settings = &Page().settings;
  EXPECT(by_preset && by_reset);
  return true;
}
static bool SkyLight(Scene* scene) { return SkyPicture(scene, false); }
static bool SkyInFog(Scene* scene) { return SkyPicture(scene, true); }
#else
static bool SkyLight(Scene* /*scene*/) { return true; }
static bool SkyInFog(Scene* /*scene*/) { return true; }
#endif

static bool RangeRow(Scene* /*scene*/) {
  PageRows& rows = Page();
  const auto find = [&](const char* key) { return std::ranges::find(rows.settings, std::string(key), &renodx::utils::settings::Setting::key); };
  const auto range = find("PathTracedUnifiedRange");
  EXPECT(range != rows.settings.end() && find("RayTracedLightBounceRange") == rows.settings.end());
  rows.aa.method = 5.f;
  rows.aa.ray_reconstruction = 1.f;
  for (const int method : {page::GI_OFF, page::GI_GTVBGI, page::GI_RAYS, page::GI_PATHS, page::GI_UNIFIED}) {
    page::ChooseGi(rows.bindings, method);
    EXPECT(page::GiMethodOf(rows.bindings) == method);
    EXPECT((*range)->is_visible() == (method >= page::GI_RAYS) && (*range)->is_enabled());
  }
  return true;
}

// The Rays step (NVIDIA's one ray in Attila 64): the bounce request's whole words over Ray Reconstruction / NRD / neither x the
// game's ambient light known x a saved ReSTIR PT x SHaRC, with every row the one ray leaves out turned on.
static bool RaysWords(Scene* scene) {
  constexpr int FRAMES = ATTILA64 ? 8 : 160;  // Attila 64's sky comes in the second; past the other games' PATH_AMBIENT_FRAMES: none there either
  enum Denoiser : uint32_t { RECONSTRUCTION, NRD, NEITHER, DENOISERS };
  twattila::feature_settings::AaSliders aa_sliders;
  aa_sliders.method = 5.f;
  bool right = true;
  core::internal::sun_colour = 1;
  for (uint32_t set = 0; set < DENOISERS * 8u; ++set) {
    const uint32_t denoiser = set / 8u;
    const bool sky_known = (set & 1u) != 0u;
    const bool sharc = (set & 4u) != 0u;
    core::Sliders sliders;
    sliders.sun_shadows = 1.f;
    sliders.light_bounce = 1.f;
    sliders.unified = (set & 2u) != 0u ? 1.f : 0.f;
    sliders.sharc = sharc ? 1.f : 0.f;
    sliders.sharc_depth = 1.f;
    sliders.denoiser = (denoiser != NEITHER) ? 1.f : 0.f;
    sliders.path_ser = 1.f;
    sliders.path_bounces = 2.f;
    sliders.unified_bounces = 3.f;
    sliders.torch_di = 0.f;
    sliders.path_short_range = 1.f;
    sliders.path_torch_light = 0.f;
#if !defined(RENODX_TW_TRACED_GI_FORM)
    sliders.path_ambient = 1.f;
    sliders.path_kept_cube = 1.f;
#endif
    aa_sliders.ray_reconstruction = (denoiser == RECONSTRUCTION) ? 1.f : 0.f;
    core::internal::ambient_cube = sky_known ? 1u : 0u;
    Restart(scene);
    scene->settings = core::SettingsOf(sliders, aa_sliders, 1.f);
    Present(scene);
    std::optional<Words> bounce;
    for (int frame = 0; frame < FRAMES; ++frame) {
      bounce = BounceFrame(scene, {.reconstructing = denoiser == RECONSTRUCTION, .nrd = denoiser == NRD}).bounce;
    }
    uint32_t paths = (denoiser == NRD) ? bridge_api::RT_PATH_NRD : 0u;
    uint32_t restir = 0u;
    if (ATTILA64) {
      // The reuse's words go in every request, read only with RT_PATH_REUSE.
      paths |= bridge_api::RT_PATH_TRACING | bridge_api::RT_PATH_TORCH_LIGHT | bridge_api::RT_PATH_SER | bridge_api::RT_PATH_REUSE_LEAN
               | bridge_api::RT_PATH_REUSE_NEAR | bridge_api::RT_PATH_REUSE_BALANCED | bridge_api::RT_PATH_REUSE_BALANCED_RAYTRACED
               | (denoiser == RECONSTRUCTION ? bridge_api::RT_PATH_RECONSTRUCTED : 0u) | (sharc ? bridge_api::RT_PATH_SHARC : 0u)
               | (sky_known ? (SKY | bridge_api::RT_PATH_SUN_LIGHT) : 0u);
      restir = bridge_api::RT_RESTIR_ONE_RAY | (sharc ? bridge_api::RT_RESTIR_SHARC_DEPTH_3 : 0u) | SkyForm(paths);
    }
    const uint32_t bounces = ATTILA64 ? 0u : 2u;
    if (!bounce || bounce->paths != paths || bounce->restir != restir || bounce->bounces != bounces) {
      if (tw_unified_mutant == 0) {
        std::printf("  set %u: paths 0x%X want 0x%X, restir 0x%X want 0x%X, bounces %u want %u\n", set, bounce ? bounce->paths : 0u, paths,
                    bounce ? bounce->restir : 0u, restir, bounce ? bounce->bounces : 0u, bounces);
      }
      right = false;
      if (tw_unified_mutant != 0) break;
    }
  }
  // Path Tracing at 0 Bounces asks for 0 surfaces too and is not the one ray: the helper keeps its firefly filter and its roulette.
  core::Sliders no_bounces;
  no_bounces.sun_shadows = 1.f;
  no_bounces.light_bounce = 2.f;
  no_bounces.path_bounces = 0.f;
  no_bounces.unified = 0.f;
  aa_sliders.ray_reconstruction = 1.f;
  Restart(scene);
  scene->settings = core::SettingsOf(no_bounces, aa_sliders, 1.f);
  Present(scene);
  std::optional<Words> paths_at_zero;
  for (int frame = 0; frame < FRAMES; ++frame) paths_at_zero = BounceFrame(scene, {}).bounce;
  right = right && paths_at_zero && paths_at_zero->bounces == 0u && (paths_at_zero->paths & bridge_api::RT_PATH_TRACING) != 0u
          && (paths_at_zero->restir & bridge_api::RT_RESTIR_ONE_RAY) == 0u;
  core::internal::sun_colour = 0;
  core::internal::ambient_cube = 1;
  return right;
}

// A player with ReSTIR GI at Half and every row on that ReSTIR PT takes over, frame by frame as the add-on's present: the settings from the
// rows and the helper's last answer, the bounce at the resolution they give it.
struct BouncePlayer {
  core::Sliders sliders;
  twattila::feature_settings::AaSliders aa_sliders = {.method = 5.f};
  uint32_t vendor = 0;  // the card's maker, as the settings are read

  BouncePlayer() {
    sliders.sun_shadows = 1.f;
    sliders.local_lights = 1.f;
    sliders.light_bounce = 2.f;
    sliders.light_bounce_resolution = 1.f;
    sliders.torch_di = 0.f;
    sliders.path_short_range = 1.f;
    sliders.reflections = 1.f;
    sliders.reflection_reuse = 1.f;
    sliders.sharc = 1.f;
    sliders.unified_quality = 2.f;
    sliders.unified_bounces = 3.f;
    sliders.unified_range = 1.f;
  }

  Bounced Frame(Scene* scene) const {
    const uint32_t before = bridge_api::gpu_vendor.exchange(vendor);
    if (vendor == twattila::ray_regeneration::AMD_VENDOR) bridge_api::bridge.shared->rt_di_ok |= bridge_api::RT_DI_OK_RAY_REGENERATION;  // Restart took it
    scene->settings = core::SettingsOf(sliders, aa_sliders, 1.f);
    bridge_api::gpu_vendor.store(before);
    aa::Settings configured = twattila::feature_settings::AaSettings(aa_sliders);
    core::Configure(scene->settings, &configured);
    const bool reconstructing = aa_sliders.ray_reconstruction != 0.f;
    const Bounced shown = BounceFrame(scene, {.reconstructing = reconstructing, .nrd = !reconstructing && sliders.denoiser != 0.f,
                                              .scale = static_cast<uint32_t>(twattila::light_bounce::internal::runtime.settings.scale)});
    DrawTorches();
    return shown;
  }

  // A battle from its start with the row at `bounce_pt`: its 12th frame.
  Bounced Steady(Scene* scene, float bounce_pt) {
    sliders.bounce_pt = bounce_pt;
    Restart(scene);
    Bounced shown;
    for (int frame = 0; frame < 12; ++frame) shown = Frame(scene);
    return shown;
  }
};

static void PrintWords(const char* what, const std::optional<Words>& words, const std::optional<Words>& want) {
  for (const auto& [name, shown] : {std::pair{"is", &words}, std::pair{"want", &want}}) {
    const Words w = shown->value_or(Words{});
    std::printf("    %s %s: di 0x%X, paths 0x%X, restir 0x%X, bounces %u, range %g, scale %u, scene 0x%X, flags 0x%X, near %u, list %u (%u)\n", what, name, w.di, w.paths,
                w.restir, w.bounces, w.range, w.scale, w.scene, w.flags, w.light_count, w.list, w.list_flags);
  }
}

static bool BouncePtWords(Scene* scene) {
  enum Denoiser : uint32_t { RECONSTRUCTION, NRD, BUILT_IN, DENOISERS };
#if defined(RENODX_TW_TRACED_GI_FORM)
  constexpr float RANGE = core::LIGHT_RANGE_METRES[1];  // BouncePlayer's Range row
#else
  constexpr float RANGE = core::LIGHT_BOUNCE_RANGE_DEFAULT;
#endif
  bool right = true;
  for (uint32_t set = 0; set < DENOISERS * 4u; ++set) {
    const uint32_t denoiser = set / 4u;
    const bool shadows = (set & 1u) != 0u;
    BouncePlayer player;
    player.sliders.sun_shadows = shadows ? 1.f : 0.f;
    player.sliders.unified = (set & 2u) != 0u ? 1.f : 0.f;
    player.sliders.denoiser = (denoiser != BUILT_IN) ? 1.f : 0.f;
    player.aa_sliders.ray_reconstruction = (denoiser == RECONSTRUCTION) ? 1.f : 0.f;
    const Bounced rows = player.Steady(scene, 0.f);
    const core::Settings row_settings = scene->settings;
    EXPECT(rows.trace.has_value() && rows.bounce.has_value() && rows.bounce->scale == ((denoiser == RECONSTRUCTION || row_settings.unified) ? 1u : 2u)
           && rows.bounce->range == RANGE);
    for (const uint32_t key : {1u, 2u}) {
      const Bounced shown = player.Steady(scene, static_cast<float>(key));
      core::Settings settings = row_settings;
      std::optional<Words> trace = rows.trace;
      std::optional<Words> bounce = rows.bounce;
      if (!row_settings.unified && (key == 2u || denoiser == NRD)) {
        settings.bounce_pt = true;
        settings.bounce_pt_full = true;
        settings.path_bounces = 3u;
        settings.path_short_range = false;
        settings.reflection_reuse = false;
        settings.lights_collected = true;
        settings.torches_on_surfaces = false;  // their shadows were the bounce's
        settings.all_lights = true;
        bounce->restir |= bridge_api::RT_RESTIR_PT_BOUNCE | (2u << bridge_api::RT_RESTIR_UNIFIED_QUALITY_SHIFT) | (1u << bridge_api::RT_RESTIR_UNIFIED_RANGE_SHIFT);
        bounce->paths &= ~(bridge_api::RT_PATH_SHORT_RANGE | (denoiser == RECONSTRUCTION ? bridge_api::RT_PATH_REUSE : 0u));
        bounce->flags &= ~bridge_api::RT_LOCAL_LIGHTS;
        trace->light_count = bounce->light_count = 0u;
        bounce->bounces = 3u;
        bounce->scale = 1u;
        bounce->list = static_cast<uint32_t>(TORCHES.size());
        bounce->list_flags = bridge_api::RT_LIST_WHOLE;
        // The trace's request stands in the block beside the last bounce's words.
        trace->di |= bridge_api::RT_DI_UNIFIED_EXPECTED;
        bounce->di |= bridge_api::RT_DI_UNIFIED_EXPECTED;
        trace->restir = bounce->restir;
        trace->paths = bounce->paths;
        trace->flags = bounce->flags;
        trace->list = bounce->list;
        trace->list_flags = bounce->list_flags;
      }
      // ReSTIR PT takes the torches whatever Shadows says (T2); the row's own bounce collects them alone.
      const bool torches_read = (core::internal::light_frame.load() & 3u) == ((shadows || row_settings.unified) ? 3u : 1u);
      if (shown.trace == trace && shown.bounce == bounce && scene->settings == settings && torches_read) continue;
      right = false;
      if (tw_unified_mutant != 0) return false;
      std::printf("  denoiser %u, a saved ReSTIR PT %u, Shadows %u, the row at %u: settings %s, torches read %u\n", denoiser, (set >> 1) & 1u, set & 1u, key,
                  scene->settings == settings ? "right" : "WRONG", torches_read ? 1u : 0u);
      PrintWords("trace", shown.trace, trace);
      PrintWords("bounce", shown.bounce, bounce);
    }
  }
  // Without a helper that has it: as without the row.
  BouncePlayer player;
  const Bounced rows = player.Steady(scene, 0.f);
  core::internal::unified_installed = false;
  const Bounced no_helper = player.Steady(scene, 2.f);
  core::internal::unified_installed = true;
  EXPECT(no_helper.trace == rows.trace && no_helper.bounce == rows.bounce);
  // An AMD card has a denoiser row of its own (ray_regeneration::Chosen): the bounce asks at its NRD, not at AMD's nor at Built-in.
  {
    const uint32_t answer = std::exchange(bridge_api::bridge.shared->rt_di_ok, uint32_t{bridge_api::RT_DI_OK_RAY_REGENERATION});
    Page();
    EXPECT(twattila::ray_regeneration::Offered());
    core::Sliders sliders = player.sliders;
    sliders.denoiser = 1.f;
    sliders.bounce_pt = 1.f;
    std::array<bool, 3> asks = {};
    for (size_t denoiser = 0; denoiser < asks.size(); ++denoiser) {
      sliders.denoiser_fsr = static_cast<float>(denoiser);
      asks[denoiser] = core::SettingsOf(sliders, {.method = 5.f, .ray_reconstruction = 0.f}, 1.f).bounce_pt;
    }
    // ReSTIR PT itself runs beside AMD's as at NRD, not at Built-in: its bounce is the unified one, which the helper gives to NRD's pair with
    // the torches (rt_d3d12.hpp pair_takes), and AMD's is asked for the rest.
    BouncePlayer mode;
    mode.sliders.unified = 1.f;
    mode.aa_sliders.ray_reconstruction = 0.f;
    mode.vendor = twattila::ray_regeneration::AMD_VENDOR;
    std::array<Bounced, 3> shown;
    std::array<core::Settings, 3> settings;
    for (size_t denoiser = 0; denoiser < shown.size(); ++denoiser) {
      mode.sliders.denoiser_fsr = static_cast<float>(denoiser);
      shown[denoiser] = mode.Steady(scene, 0.f);
      settings[denoiser] = scene->settings;
    }
    bridge_api::bridge.shared->rt_di_ok = answer;
    EXPECT(!asks[twattila::ray_regeneration::DENOISER_BUILT_IN] && asks[twattila::ray_regeneration::DENOISER_NRD]
           && !asks[twattila::ray_regeneration::DENOISER_RAY_REGENERATION]);
    const auto runs = [&](int denoiser) {
      const Bounced& frame = shown[denoiser];
      return settings[denoiser].unified && frame.trace.has_value() && (frame.trace->di & bridge_api::RT_DI_UNIFIED) != 0u && frame.bounce.has_value()
             && (frame.bounce->restir & (bridge_api::RT_RESTIR_UNIFIED | bridge_api::RT_RESTIR_UNIFIED_HYBRID)) == bridge_api::RT_RESTIR_UNIFIED
             && (frame.bounce->paths & bridge_api::RT_PATH_NRD) != 0u;
    };
    EXPECT(!runs(twattila::ray_regeneration::DENOISER_BUILT_IN) && runs(twattila::ray_regeneration::DENOISER_NRD) && runs(twattila::ray_regeneration::DENOISER_RAY_REGENERATION));
    const Bounced& amd = shown[twattila::ray_regeneration::DENOISER_RAY_REGENERATION];
    const Bounced& nrd = shown[twattila::ray_regeneration::DENOISER_NRD];
    const core::Settings& amd_settings = settings[twattila::ray_regeneration::DENOISER_RAY_REGENERATION];
    EXPECT(amd_settings.nrd && amd_settings.ray_regeneration && amd_settings.reflections && !amd_settings.reflections_unified);
    EXPECT(amd.trace->scene == (nrd.trace->scene | bridge_api::RT_SCENE_RAY_REGENERATION) && amd.trace->di == nrd.trace->di
           && amd.bounce->restir == nrd.bounce->restir && amd.bounce->paths == nrd.bounce->paths);
  }
  // A battle that begins with the row on: its first trace says so, before any bounce asked.
  player.sliders.bounce_pt = 2.f;
  Restart(scene);
  const Bounced first = player.Frame(scene);
  EXPECT(first.trace.has_value() && (first.trace->di & bridge_api::RT_DI_UNIFIED_EXPECTED) != 0u);
  // While it runs, SHaRC's update runs too, without reflections for the colours off the screen.
  for (const bool reflections : {true, false}) {
    player.sliders.reflections = reflections ? 1.f : 0.f;
    player.Steady(scene, 1.f);
    paths_run.store(true);
    Bounced runs;
    for (int frame = 0; frame < 3; ++frame) runs = player.Frame(scene);
    paths_run.store(false);
    EXPECT(runs.bounce.has_value() && (runs.bounce->paths & bridge_api::RT_PATH_SHARC) != 0u);
  }
  return right;
}

static bool BouncePtRefused(Scene* scene) {
  auto& runtime = core::internal::runtime;
  BouncePlayer player;
  const Bounced rows = player.Steady(scene, 0.f);
  const Bounced every_pixel = player.Steady(scene, 1.f);
  EXPECT(rows.trace.has_value() && rows.bounce.has_value() && rows.bounce->scale == 2u && every_pixel.bounce.has_value() && every_pixel.bounce->scale == 1u);
  // Refused, its bit stands beside the rows' own words, so that the helper keeps its answer.
  uint32_t quality = 2u;
  const auto as_rows = [&](const Bounced& frame) {
    const auto asking = [&](std::optional<Words> words) {
      words->di |= bridge_api::RT_DI_UNIFIED_EXPECTED;
      words->restir |= bridge_api::RT_RESTIR_PT_BOUNCE | (quality << bridge_api::RT_RESTIR_UNIFIED_QUALITY_SHIFT) | (1u << bridge_api::RT_RESTIR_UNIFIED_RANGE_SHIFT);
      // Fast's own answers of two rows at Auto: Water in Bounced Light goes straight (`rows` is of Ultra), Light Reuse in New Areas is on.
      if (quality == 1u) words->restir = (words->restir & ~bridge_api::RT_RESTIR_WATER_BENT) | bridge_api::RT_RESTIR_PT_FALLBACK;
      return words;
    };
    return frame.trace == asking(rows.trace) && frame.bounce == asking(rows.bounce);
  };
  const auto at_every_pixel = [](const Bounced& frame) { return frame.bounce.has_value() && frame.bounce->scale == 1u; };
  // The frames at every pixel from the next one on; 100: they do not end.
  const auto full_frames = [&] {
    int frames = 0;
    while (frames < 100 && at_every_pixel(player.Frame(scene))) ++frames;
    return frames;
  };
  // The rows' words from 3 frames on (a trace's request stands beside the bounce's before it), for `frames`.
  const auto stays = [&](int frames) {
    for (int frame = 0; frame < 3; ++frame) player.Frame(scene);
    for (int frame = 0; frame < frames; ++frame) EXPECT(as_rows(player.Frame(scene)));
    return true;
  };
  const auto asked_for = [](int frames) { return frames >= 8 && frames <= 12; };  // BOUNCE_PT_ANSWER_FRAMES, the answer's way and a loaded PC
  // No room.
  Restart(scene);
  no_room.store(true);
  EXPECT(asked_for(full_frames()) && stays(300));
  // A new scene (what a loading screen's present leaves), then another quality: asked at every pixel once more.
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.scene_gone = true;
  }
  player.Frame(scene);
  EXPECT(asked_for(full_frames()) && stays(30));
  player.sliders.unified_quality = 0.f;
  quality = 1u;
  player.Frame(scene);
  EXPECT(asked_for(full_frames()) && stays(30));
  player.sliders.unified_quality = 2.f;
  quality = 2u;
  player.Frame(scene);
  EXPECT(asked_for(full_frames()) && stays(30));
  // A menu of 2 s: nothing.
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.bounce_pt_tick -= 2000;
  }
  for (int frame = 0; frame < 30; ++frame) EXPECT(as_rows(player.Frame(scene)));
  // The row off and on again: asked at every pixel from its first frame on.
  player.sliders.bounce_pt = 0.f;
  for (int frame = 0; frame < 3; ++frame) player.Frame(scene);
  player.sliders.bounce_pt = 1.f;
  EXPECT(asked_for(full_frames()) && stays(30));
  // Room again: at every pixel from the third frame on; none after all: the rows again.
  no_room.store(false);
  const bool not_yet = !at_every_pixel(player.Frame(scene)) && !at_every_pixel(player.Frame(scene));
  no_room.store(true);
  EXPECT(not_yet && asked_for(full_frames()) && stays(30));
  // Off until the game restarts: back at once, in a new scene too.
  Restart(scene);
  for (int frame = 0; frame < 4; ++frame) EXPECT(at_every_pixel(player.Frame(scene)));
  paused.store(true);
  EXPECT(full_frames() <= 2 && stays(10));
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.scene_gone = true;
  }
  for (int frame = 0; frame < 30; ++frame) EXPECT(as_rows(player.Frame(scene)));
  // They can not be made: back at once, not after its time, and in a new scene too; a new helper makes them.
  Restart(scene);
  for (int frame = 0; frame < 4; ++frame) EXPECT(at_every_pixel(player.Frame(scene)));
  pipelines.store(bridge_api::RT_DI_OK_UNIFIED_NEVER);
  EXPECT(full_frames() <= 2 && stays(10));
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.scene_gone = true;
  }
  for (int frame = 0; frame < 30; ++frame) EXPECT(as_rows(player.Frame(scene)));
  pipelines.store(0);
  for (int frame = 0; frame < 30; ++frame) EXPECT(as_rows(player.Frame(scene)));
  pipelines.store(bridge_api::RT_DI_OK_UNIFIED_MADE);
  const bool new_helper_not_yet = !at_every_pixel(player.Frame(scene)) && !at_every_pixel(player.Frame(scene));
  EXPECT(new_helper_not_yet && at_every_pixel(player.Frame(scene)));
  // Its time over without an answer: back, and it stays so while the helper says nothing about room nor its pipelines.
  Restart(scene);
  for (int frame = 0; frame < 10; ++frame) EXPECT(at_every_pixel(player.Frame(scene)));
  // A menu of 2 s while it is waited for: its time starts again.
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.bounce_pt_until = GetTickCount64();
    runtime.bounce_pt_tick -= 2000;
  }
  for (int frame = 0; frame < 10; ++frame) EXPECT(at_every_pixel(player.Frame(scene)));
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.bounce_pt_until = GetTickCount64();
  }
  EXPECT(full_frames() <= 2 && stays(300));
  // Its pipelines are there after that time: at every pixel from the third frame on. It does not run all the same: its time once more, then for good.
  pipelines.store(bridge_api::RT_DI_OK_UNIFIED_MADE);
  const bool late_not_yet = !at_every_pixel(player.Frame(scene)) && !at_every_pixel(player.Frame(scene));
  for (int frame = 0; frame < 10; ++frame) EXPECT(at_every_pixel(player.Frame(scene)));
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.bounce_pt_until = GetTickCount64();
  }
  EXPECT(late_not_yet && full_frames() <= 2 && stays(300));
  // It runs after all: its words from the third frame on.
  paths_run.store(true);
  player.Frame(scene);
  player.Frame(scene);
  EXPECT(at_every_pixel(player.Frame(scene)));
  for (int frame = 0; frame < 5; ++frame) player.Frame(scene);  // the torches' list comes with the draws after it
  for (int frame = 0; frame < 10; ++frame) {
    const Bounced runs = player.Frame(scene);
    EXPECT(runs.trace == every_pixel.trace && runs.bounce == every_pixel.bounce);
  }
  return true;
}

// NRD, Ray Reconstruction, NRD, Built-in, NRD, the row off, NRD, one after the other without a restart, for both values of a saved ReSTIR PT.
static bool BouncePtSwitched(Scene* scene) {
  struct State {
    const char* name;
    float reconstruction;
    float denoiser;
    float bounce_pt;
  };
  constexpr std::array<State, 4> STATES = {{
      {.name = "NRD", .reconstruction = 0.f, .denoiser = 1.f, .bounce_pt = 1.f},
      {.name = "Ray Reconstruction", .reconstruction = 1.f, .denoiser = 1.f, .bounce_pt = 1.f},
      {.name = "Built-in", .reconstruction = 0.f, .denoiser = 0.f, .bounce_pt = 1.f},
      {.name = "NRD, the row off", .reconstruction = 0.f, .denoiser = 1.f, .bounce_pt = 0.f},
  }};
  bool right = true;
  for (const float unified : {0.f, 1.f}) {
    BouncePlayer player;
    player.sliders.unified = unified;
    const auto choose = [&](const State& state) {
      player.aa_sliders.ray_reconstruction = state.reconstruction;
      player.sliders.denoiser = state.denoiser;
      player.sliders.bounce_pt = state.bounce_pt;
    };
    std::array<Bounced, STATES.size()> steady;
    for (size_t index = 0; index < STATES.size(); ++index) {
      choose(STATES[index]);
      steady[index] = player.Steady(scene, STATES[index].bounce_pt);
      EXPECT(steady[index].trace.has_value() && steady[index].bounce.has_value() && (index == 0 || (unified != 0.f && index == 3) || steady[index].bounce != steady[0].bounce));
    }
    EXPECT(((steady[0].bounce->restir & bridge_api::RT_RESTIR_PT_BOUNCE) != 0u) == (unified == 0.f));  // with NRD a saved ReSTIR PT is the whole mode
    Restart(scene);
    for (const size_t index : {0, 1, 0, 2, 0, 3, 0}) {
      choose(STATES[index]);
      Bounced shown;
      bool stray = false;
      for (int frame = 0; frame < 12; ++frame) {
        shown = player.Frame(scene);
        stray |= shown.bounce.has_value() && (shown.bounce->restir & bridge_api::RT_RESTIR_PT_BOUNCE) != 0u && !scene->settings.bounce_pt;
      }
      if (!stray && shown.trace == steady[index].trace && shown.bounce == steady[index].bounce) continue;
      right = false;
      if (tw_unified_mutant != 0) return false;
      std::printf("  a saved ReSTIR PT %g, to %s: %s\n", unified, STATES[index].name, stray ? "ReSTIR PT asked where the settings do not" : "other words than a battle's that began so");
      PrintWords("trace", shown.trace, steady[index].trace);
      PrintWords("bounce", shown.bounce, steady[index].bounce);
    }
  }
  return right;
}

struct Gate {
  const char* name;
  bool (*passes)(Scene* scene);
  bool built = true;  // in this one of the two programs
};
// The torches whose light NRD cleans (torch_pair.hpp), with ReSTIR PT's or in the hybrid: each frame's requests and what its torch draw does,
// so that each torch's matte light and its shine are in the picture once.
static bool NrdTorches(Scene* scene) {
  using twattila::torch_pair::TorchLight;
  constexpr uint32_t TRACE = bridge_api::RT_DI_LIGHTS | bridge_api::RT_DI_NRD | bridge_api::RT_DI_UNIFIED;
  constexpr uint32_t OWN = bridge_api::RT_DI_LIGHTS | bridge_api::RT_DI_NRD;
  constexpr uint32_t BEFORE = OWN | bridge_api::RT_DI_BEFORE_BOUNCE;
  uint32_t trace_asks = TRACE;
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
      bridge_api::bridge.reconstruction_answered = true;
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
    bool cut = false;                           // the game's word for a camera cut, at a move below the limit: none on the way back
    bool torch_refused = false;                 // the trace takes no torch: the game lights them
    bool bounces = true;                        // the Light Bounce is on
    bool real_starts = false;                   // Torch Light has just become Real: the trace tells it as a cut (rt_core.hpp Update)
  };
  const auto passes = [&](const Row& row) {
    Present(scene, row.cut ? 1.f : 0.f);
    if (row.cut) {
      twattila::camera_cut::frame_number.store(static_cast<uint32_t>(aa::internal::runtime.frame));
      twattila::camera_cut::NoteEngineCut(GetCurrentThreadId());
    }
    torches_refused = row.torch_refused;
    refused_kind.store(row.refuse);
    TraceAt(scene, Place::AMBIENT_OCCLUSION);
    {
      const std::unique_lock lock(runtime.mutex);
      runtime.sun_frame = runtime.frame;
    }
    const ComPtr<ID3D11Texture2D> light = bridge.rt_light.texture;
    if (row.no_bounce) bridge.rt_light.texture.Reset();
    if (row.bounces) {
      bool held = row.stands && !row.cut;  // light_bounce.hpp's
      core::internal::TraceLightBounce(scene->context.Get(), scene->prepared.Get(), WIDTH, HEIGHT, row.scale, scene->traced.Get(), row.stands, &held,
                                       {.depth_stencil = reinterpret_cast<ID3D11DepthStencilView*>(scene), .strength = 2.f});  // not read by the stand-in
    }
    bridge.rt_light.texture = light;
    TorchLight told = TorchLight::OWN;
    bool own = false;
    core::TorchDiLightDraw(&scene->cmd_list, false, [&](ID3D11DeviceContext*, uint64_t frame, bool own_request, const core::SunShare&, TorchLight at_draw, ID3D11Resource*, const auto& trace_di,
                                                        const auto&) {
      told = at_draw;
      own = own_request;
      return own_request && !trace_di({.frame = static_cast<uint32_t>(frame), .width = WIDTH, .height = HEIGHT, .di_flags = bridge_api::RT_DI_LIGHTS});
    });
    refused_kind.store(0);
    torches_refused = false;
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
    const bool ok = trace.has_value() && trace->di == ((row.torch_refused ? uint32_t{bridge_api::RT_DI_UNIFIED} : trace_asks) | ((row.cut || row.real_starts) ? uint32_t{bridge_api::RT_DI_RESET} : 0u))
                    && kinds == row.kinds && strengths && told == row.light && game == row.game
                    && (torch.has_value() ? torch->di : 0u) == row.di && own == (row.light == TorchLight::OWN && runtime.di_frame == runtime.frame);
    if (tw_unified_mutant == 0) {
      std::printf("  %s: requests %u %u %u, torches 0x%X, draw %u, game %u%s\n", row.name, kinds[0], kinds[1], kinds[2], torch.has_value() ? torch->di : 0u,
                  static_cast<uint32_t>(told), game ? 1u : 0u, ok ? "" : "  WRONG");
    }
    return ok;
  };
  constexpr Row FIRST = {.name = "first", .light = TorchLight::SHINE, .game = false, .kinds = {4, 2}, .di = BEFORE, .stands = false};
  constexpr Row NORMAL = {.name = "N", .light = TorchLight::SHINE, .game = false, .kinds = {4, 2}, .di = BEFORE};
  constexpr Row REAL_STARTS = {.name = "N, the first with real torches", .light = TorchLight::SHINE, .game = false, .kinds = {4, 2}, .di = BEFORE, .real_starts = true};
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
  // The trace went out and its Light Bounce did not, where the last one may not be shown: it is the old view's (a camera cut), or its
  // torches are lit by the game now. The stand-in is shown, with the game's ambient light from here on.
  const auto last_not_shown = [&] {
    const std::shared_lock lock(runtime.mutex);
    return runtime.applied_bounce_frame != runtime.frame && !runtime.paths_replace;
  };
  EXPECT(paths_sky());
  EXPECT(passes({.name = "M4 at a camera cut", .light = TorchLight::GAME, .game = true, .kinds = {4, 2}, .di = BEFORE, .refuse = 2, .cut = true}));
  EXPECT(last_not_shown());
  EXPECT(passes({.name = "K2 after the cut's M4", .light = TorchLight::GAME, .game = true, .kinds = {4, 2}, .di = BEFORE}));
  EXPECT(passes(NORMAL));
  EXPECT(paths_sky());
  EXPECT(passes({.name = "M4, its torch refused", .light = TorchLight::OWN, .game = true, .kinds = {2}, .di = 0, .refuse = 2, .torch_refused = true}));
  EXPECT(last_not_shown());
  EXPECT(passes({.name = "K2 after that M4", .light = TorchLight::GAME, .game = true, .kinds = {4, 2}, .di = BEFORE}));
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
  scene->settings.bounce_pt = true;
  Present(scene);
  TraceAt(scene, Place::AMBIENT_OCCLUSION);  // reads that ReSTIR PT ran
  Present(scene);
  EXPECT(!bridge.nrd_bounce);
  scene->settings.bounce_pt = false;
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
  bridge.shared->rt_nrd_off = 0;  // new textures: the helper tries it again
  EXPECT(pixels_a_texel() == 1.f);
  Present(scene);
  TraceAt(scene, Place::AMBIENT_OCCLUSION);
  const auto again = Asked(1);
  EXPECT(again.has_value() && (again->di & TRACE) == TRACE);
  // ReSTIR PT's own memory refused: the player's resolution until the helper sees room, though the mode is asked on. Its pipelines late: not
  // so; they can never be made: so too, until a new helper has them.
  const auto pixels_after = [&](int frames) {
    for (int frame = 0; frame < frames; ++frame) passes(NORMAL);
    return pixels_a_texel();
  };
  no_room.store(true);
  const float refused_pixels = pixels_after(12);
  const auto refused_trace = Asked(1);
  const core::UnifiedState refused_state = core::UnifiedStateNow();
  no_room.store(false);
  const float again_pixels = pixels_after(3);
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.bounce_pt_until = 1;
  }
  const float late_pixels = pixels_after(12);
  pipelines.store(bridge_api::RT_DI_OK_UNIFIED_NEVER);
  const float never_pixels = pixels_after(3);
  pipelines.store(bridge_api::RT_DI_OK_UNIFIED_MADE);
  const float made_pixels = pixels_after(12);
  if (tw_unified_mutant == 0) {
    std::printf("  pixels a texel: no room %g, room again %g, late %g, never %g, made %g\n", refused_pixels, again_pixels, late_pixels, never_pixels, made_pixels);
  }
  EXPECT(never_pixels == 2.f && made_pixels == 1.f);
  EXPECT(refused_trace.has_value() && (refused_trace->di & TRACE) == TRACE && refused_state == core::UnifiedState::NO_ROOM);
  EXPECT(refused_pixels == 2.f && again_pixels == 1.f && late_pixels == 1.f);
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
  // The whole list ("All") keeps a torch out of the view when the view's last one goes.
  std::vector<bridge_api::RtLight> mapping(bridge_api::RT_LISTED_LIGHTS);
  bridge.light_data = mapping.data();
  struct End3 {
    ~End3() {
      bridge_api::bridge.light_data = nullptr;
      const std::unique_lock lock(core::internal::runtime.mutex);
      core::internal::runtime.light_history.Clear();
    }
  } end_list;
  // The light draws of the frame just traced, read back; how many the list then has.
  const auto list_after = [&runtime](std::span<const core::LocalLight> drawn) {
    const std::unique_lock lock(runtime.mutex);
    runtime.light_history.TakeIn(drawn, runtime.light_history.BeginFrame(runtime.frame, false));
    core::internal::point_light_readback.frame = runtime.frame + 1;  // as DrawTorches
    return runtime.light_history.Lights().size();
  };
  const auto view_with_list = [&](bool real_starts = false) {
    scene->settings.all_lights = true;
    torches = true;
    torches_refused = false;
    {
      const std::unique_lock lock(runtime.mutex);
      runtime.light_history.Clear();
      core::internal::point_light_readback.frame = runtime.frame + 1;
    }
    for (int frame = 0; frame < 2; ++frame) {
      if (!passes((real_starts && frame == 0) ? REAL_STARTS : NORMAL) || list_after(std::span(TORCHES).first<2>()) != 2) return false;
    }
    return true;
  };
  EXPECT(view_with_list());
  EXPECT(passes(NORMAL) && list_after({}) == 1);  // the second stands out of the view and is kept
  torches = false;
  EXPECT(empty_frame("the view's last torch gone, one out of it listed", true) && list_after({}) == 1);
  EXPECT(empty_frame("the frame after it", false) && list_after({}) == 1);
  // One past Torch and Fire Shadow Range stands in the view: the game's own draw lights it.
  scene->settings.light_range = 5.f;
  EXPECT(view_with_list());
  EXPECT(passes(NORMAL) && list_after(std::span(TORCHES).last<1>()) == 2);
  torches = false;
  core::AddLocalLight(TORCHES.back());
  EXPECT(empty_frame("one past the range row in the view", false));
  scene->settings.light_range = 0.f;
  // Real torches light the view from outside it too.
  scene->settings.torch_real = true;
  EXPECT(view_with_list(true));
  EXPECT(passes(NORMAL) && list_after({}) == 1);
  torches = false;
  EXPECT(empty_frame("real torches, their draws refused", false));
  // The hybrid, whatever cleans the rest: the same requests and torch draws, the whole mode's bit away.
  struct End4 {
    core::Settings* settings;
    core::Settings before = *settings;
    ~End4() { *settings = before; }
  } end_settings = {.settings = &scene->settings};
  scene->settings.torch_real = false;
  scene->settings.all_lights = false;
  scene->settings.unified = false;
  torches = true;
  trace_asks = OWN;
  struct Cleaner {
    const char* name;
    bool nrd;
    bool ray_regeneration;
  };
  for (const Cleaner& cleaner : {Cleaner{"NRD", true, false}, Cleaner{"Built-in", false, false}, Cleaner{"AMD's Ray Regeneration", true, true}}) {
    if (tw_unified_mutant == 0) std::printf("  the hybrid, %s:\n", cleaner.name);
    scene->settings.nrd = cleaner.nrd;
    scene->settings.ray_regeneration = cleaner.ray_regeneration;
    scene->settings.light_bounce = true;
    bridge.shared->rt_nrd_off = 0;
    // The paths' sky comes once their light is learned.
    for (uint32_t frame = 0; frame < core::internal::PATH_AMBIENT_FRAMES + 10; ++frame) {
      Present(scene);
      TraceAt(scene, Place::AMBIENT_OCCLUSION);
      bool held = true;
      core::internal::TraceLightBounce(scene->context.Get(), scene->prepared.Get(), WIDTH, HEIGHT, 1, scene->traced.Get(), true, &held,
                                       {.depth_stencil = reinterpret_cast<ID3D11DepthStencilView*>(scene), .strength = 2.f});
    }
    EXPECT(passes(NORMAL));
    EXPECT(passes({.name = "M4 kept", .light = TorchLight::NOTHING, .game = false, .kinds = {4, 2}, .di = BEFORE, .refuse = 2}));
    EXPECT(passes(NORMAL));
    EXPECT(passes({.name = "H", .light = TorchLight::OWN, .game = false, .kinds = {2, 4}, .di = OWN, .scale = 2}));
    EXPECT(passes({.name = "M1", .light = TorchLight::OWN, .game = false, .kinds = {4}, .di = OWN, .scale = 2, .no_bounce = true}));
    EXPECT(passes(NORMAL));
    // It could not be made: the game's torches with the mod's shadows.
    bridge.shared->rt_nrd_off = bridge_api::RT_NRD_OFF_PAIR;
    Present(scene);
    TraceAt(scene, Place::AMBIENT_OCCLUSION);
    const auto without_it = Asked(1);
    EXPECT(without_it.has_value() && (without_it->di & OWN) == 0u && (without_it->flags & bridge_api::RT_LOCAL_LIGHTS) != 0u);
    bridge.shared->rt_nrd_off = 0;
    scene->settings.light_bounce = false;
    EXPECT(passes({.name = "no Light Bounce", .light = TorchLight::OWN, .game = false, .kinds = {4}, .di = OWN, .bounces = false}));
  }
  // Ray Reconstruction chosen: NRD asked for them in the first frame after it was refused, never before.
  scene->settings.ray_regeneration = false;
  scene->settings.ray_reconstruction = true;
  for (const bool answered : {false, true}) {
    bridge.reconstruction_answered = answered;  // `reconstructing` is false: refused
    Present(scene);
    TraceAt(scene, Place::AMBIENT_OCCLUSION);
    const auto trace = Asked(1);
    EXPECT(trace.has_value() && (trace->di & OWN) == (answered ? OWN : 0u));
  }
  return true;
}

namespace dlaa_bridge = bridge_api;  // as the helper's own lines name it

// The helper's state by the names its lines have (rt_d3d12.hpp), smoke in view.
struct SmokeAsk {
  bool path_traced = true;
  bool reflections = false;
  uint32_t requested = 0;
  bool pt_asked = false;
  bool pt_hybrid = false;  // for the Light Bounce alone
  bool pt_runs = false;
  uint32_t frame = 0;
  uint32_t pt_frame_ = UINT32_MAX;
  uint32_t smoke_rays_frame_ = UINT32_MAX;

#include "helper_smoke.hpp"

  // The next frame's trace, then its request: whether the trace made the smoke's boxes, and the request meets the smoke in them.
  std::array<bool, 2> Frame() {
    ++frame;
    const bool boxes = SmokeRaysAsked(frame);
    const bool asks = Asks();
    if (pt_runs) {
      pt_frame_ = frame;
    }
    return {boxes, asks && boxes};
  }
};

static bool SmokeMet(Scene* /*scene*/) {
  struct Form {
    const char* name;
    SmokeAsk state;
    bool met = true;
  };
  const std::array<Form, 7> forms = {{
      {.name = "the hybrid's paths", .state = {}},
      {.name = "ReSTIR PT", .state = {.pt_asked = true, .pt_runs = true}},
      {.name = "ReSTIR PT for the Light Bounce alone", .state = {.pt_asked = true, .pt_hybrid = true, .pt_runs = true}},
      {.name = "ReSTIR PT asked, not running yet", .state = {.pt_asked = true}},
      {.name = "the reflections' rays", .state = {.path_traced = false, .reflections = true, .requested = bridge_api::RT_REFLECTIONS}},
      {.name = "a reflections request without rays", .state = {.path_traced = false, .reflections = true}, .met = false},
      {.name = "a Light Bounce without paths", .state = {.path_traced = false}, .met = false},
  }};
  for (const Form& form : forms) {
    SmokeAsk state = form.state;
    for (int frame = 0; frame < 4; ++frame) {
      const auto [boxes, met] = state.Frame();
      const bool want = form.met && frame != 0;  // the trace that makes the boxes runs in front of the first request
      if (boxes == want && met == want) continue;
      if (tw_unified_mutant == 0) {
        std::printf("  %s, frame %d: boxes %s, smoke %s\n", form.name, frame, boxes ? "made" : "not made", met ? "met" : "not met");
      }
      return false;
    }
  }
  // ReSTIR PT stops and starts in a running battle: not one frame loses the smoke.
  SmokeAsk state = {.pt_asked = true};
  state.Frame();
  for (int frame = 0; frame < 12; ++frame) {
    state.pt_runs = (frame / 4) % 2 != 0;
    EXPECT(state.Frame()[1]);
  }
  return true;
}

// rt_d3d12.hpp's
struct UnifiedKernel {
  std::string_view stem;
  std::span<const uint8_t> code;
  std::span<const uint8_t> code_omm;
  bool ray_generation;
};
#include "helper_kernels.hpp"

static bool MicromapBuilds(Scene* /*scene*/) {
  size_t traced = 0;
  for (const UnifiedKernel& kernel : PtKernels()) {
    const auto row = TRACED.find(kernel.stem);
    if (row != TRACED.end() && !kernel.code.empty() && kernel.code_omm.empty() != row->second) {
      traced += row->second ? 1 : 0;
      continue;
    }
    if (tw_unified_mutant == 0) {
      std::printf("  %.*s: %s\n", static_cast<int>(kernel.stem.size()), kernel.stem.data(), (row == TRACED.end()) ? "not in build.ps1" : "its build for micromaps");
    }
    return false;
  }
  EXPECT(traced >= 16 && TRACED.at("rt_pt_final") && TRACED.at("rt_pt_final_matte") && TRACED.at("rt_pt_final_bodies") && !TRACED.at("rt_pt_final_colour"));
  return true;
}

// The shared samples are NVIDIA's reuse alone (R-3741): the rows of the older reuse gone from the page, and whatever a file still holds of them, or
// of the torches' light and shadows from those paths, no request differs by it. An older helper hears its three words of the form it has (Lean,
// Near, Balanced) in every request.
static bool OneReuse(Scene* scene) {
  PageRows& rows = Page(true, true);
  bool right = true;
  const auto wrong = [&](const std::string& what) {
    right = false;
    if (tw_unified_mutant == 0) std::printf("  %s\n", what.c_str());
  };
  const auto find = [&](const char* key) -> renodx::utils::settings::Setting* {
    const auto found = std::ranges::find(rows.settings, std::string(key), &renodx::utils::settings::Setting::key);
    return (found == rows.settings.end()) ? nullptr : *found;
  };
  constexpr std::array GONE = {"RayTracedLightsInBounce", "RayTracedLightShadowRatio", "RayTracedLightRatioFollow", "RayTracedPathSkyApart",
                               "RayTracedReuseLean", "RayTracedReuseNear", "RayTracedBounceHistory"};
  using SavedRows = std::array<float, 7>;  // what a file holds of them, in this order
  static_assert(std::tuple_size_v<SavedRows> == std::tuple_size_v<decltype(GONE)>);
  for (const char* key : GONE) {
    if (find(key) != nullptr) wrong("the page still has the row " + std::string(key));
  }
  const auto* balanced = find("RayTracedReuseBalanced");
  if (balanced == nullptr || balanced->labels != std::vector<std::string>{"", "Basic", "Ray Traced"} || balanced->min != 1.f || balanced->default_value != 2.f) {
    wrong("Balanced ReSTIR Light still has a step without NVIDIA's check");
  }
  const auto* reflections = find("RayTracedReflectionReuse");
  if (reflections == nullptr || reflections->labels != std::vector<std::string>{"Off", "From ReSTIR GI"}) wrong("Reflection Reuse still has a step of its own");

  auto& bridge = bridge_api::bridge;
  bridge.rt_reflection = MakeTexture(scene->device.Get(), DXGI_FORMAT_R16G16B16A16_FLOAT);
  bridge.specular_f0 = MakeTexture(scene->device.Get(), DXGI_FORMAT_R8G8B8A8_UNORM);
  const uint32_t sun_colour = std::exchange(core::internal::sun_colour, 1u);
  enum Denoiser : uint32_t { RECONSTRUCTION, NRD, BUILT_IN, DENOISERS };
  using Requests = std::array<std::optional<Words>, 3>;  // the trace's, the Light Bounce's, the reflections'
  const auto requests = [&](uint32_t denoiser, const SavedRows& kept) {
    for (size_t index = 0; index < GONE.size(); ++index) {
      if (auto* row = find(GONE[index]); row != nullptr) *static_cast<float*>(row->binding) = kept[index];
    }
    Restart(scene);
    Requests shown;
    for (int frame = 0; frame < 8; ++frame) {
      if (frame == 2) {
        // The other games' sky comes after PATH_AMBIENT_FRAMES of paths.
        const std::unique_lock lock(core::internal::runtime.mutex);
        core::internal::runtime.path_frames = core::internal::PATH_AMBIENT_FRAMES;
      }
      scene->settings = core::SettingsOf(rows.rays, rows.aa, 1.f);
      const Bounced bounced = BounceFrame(scene, {.reconstructing = denoiser == RECONSTRUCTION, .nrd = denoiser == NRD});
      DrawTorches();
      bridge.reconstructing = denoiser == RECONSTRUCTION;
      core::Reflections(scene->context.Get(), nullptr, nullptr, nullptr);
      bridge.reconstructing = true;
      shown = {bounced.trace, bounced.bounce, Asked(3)};
    }
    return shown;
  };
  constexpr SavedRows DEFAULTS = {0.f, 0.f, 0.f, 0.f, 1.f, 1.f, 0.f};
  struct Kept {
    const char* what;
    SavedRows values;
  };
  constexpr std::array KEPT = {Kept{"Torch and Fire Light from Path Tracing", {1.f, 0.f, 0.f, 0.f, 1.f, 1.f, 0.f}},
                               Kept{"Torch and Fire Shadows from Path Tracing", {0.f, 1.f, 1.f, 0.f, 1.f, 1.f, 0.f}},
                               Kept{"Own Sky Rays", {0.f, 0.f, 0.f, 1.f, 1.f, 1.f, 0.f}},
                               Kept{"Lean ReSTIR Reuse off", {0.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f}},
                               Kept{"Near ReSTIR Reuse off", {0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f}},
                               Kept{"Bounce History Check at RTXDI", {0.f, 0.f, 0.f, 0.f, 1.f, 1.f, 1.f}},
                               Kept{"Bounce History Check at kajiya", {0.f, 0.f, 0.f, 0.f, 1.f, 1.f, 2.f}}};
  constexpr uint32_t THE_FORM = bridge_api::RT_PATH_REUSE_LEAN | bridge_api::RT_PATH_REUSE_NEAR | bridge_api::RT_PATH_REUSE_BALANCED;
  constexpr uint32_t GONE_PATHS = bridge_api::RT_PATH_SKY_APART | bridge_api::RT_PATH_LIGHTS_IN_BOUNCE | bridge_api::RT_PATH_LIGHT_RATIO | bridge_api::RT_PATH_RATIO_FOLLOW;
  constexpr uint32_t GONE_RESTIR = bridge_api::RT_RESTIR_HISTORY_RTXDI | bridge_api::RT_RESTIR_HISTORY_KAJIYA;
  constexpr uint32_t GONE_FLAGS = bridge_api::RT_LIGHTS_IN_BOUNCE | bridge_api::RT_LIGHT_RATIO;
  std::array<uint32_t, KEPT.size()> differ = {};
  uint32_t form_missing = 0;
  uint32_t step_wrong = 0;
  uint32_t paths_gone = 0;
  uint32_t restir_gone = 0;
  uint32_t flags_gone = 0;
  uint32_t reflections_own = 0;
  uint32_t shared = 0;
  uint32_t sets = 0;
  uint32_t unanswered = 0;
  for (const uint32_t denoiser : {RECONSTRUCTION, NRD, BUILT_IN}) {
    for (const bool unified : {false, true}) {
      if (unified && denoiser != RECONSTRUCTION) continue;
      for (const float reuse_balanced : {0.f, 1.f, 2.f}) {
        for (const float reflection_reuse : {0.f, 1.f, 2.f}) {
          rows.rays = {};
          rows.rays.sun_shadows = 1.f;
          rows.rays.local_lights = 1.f;
          rows.rays.light_bounce = 2.f;
#if !defined(RENODX_TW_TRACED_GI_FORM)
          rows.rays.path_ambient = 1.f;
#endif
          rows.rays.reflections = 1.f;
          rows.rays.reflection_reuse = reflection_reuse;
          rows.rays.reuse_balanced = reuse_balanced;
          rows.rays.unified = unified ? 1.f : 0.f;
          rows.rays.denoiser = (denoiser == BUILT_IN) ? 0.f : 1.f;
          rows.aa.ray_reconstruction = (denoiser == RECONSTRUCTION) ? 1.f : 0.f;
          const Requests as_new = requests(denoiser, DEFAULTS);
          for (size_t index = 0; index <= KEPT.size(); ++index) {
            const Requests shown = (index == KEPT.size()) ? as_new : requests(denoiser, KEPT[index].values);
            ++sets;
            if (!shown[0] || !shown[1] || !shown[2]) {
              ++unanswered;
              continue;
            }
            const Words& bounce = *shown[1];
            if (index != KEPT.size()) {
              differ[index] += (shown == as_new) ? 0u : 1u;
              // Ray Reconstruction cleans the rays themselves: the samples shared for ReSTIR PT and for the reflections that read them alone.
              shared += (denoiser == RECONSTRUCTION && !unified && reflection_reuse == 0.f && (bounce.paths & bridge_api::RT_PATH_REUSE) != 0u) ? 1u : 0u;
            }
            form_missing += ((bounce.paths & THE_FORM) == THE_FORM) ? 0u : 1u;
            step_wrong += (((bounce.paths & bridge_api::RT_PATH_REUSE_BALANCED_RAYTRACED) != 0u) == (reuse_balanced == 2.f)) ? 0u : 1u;
            paths_gone |= bounce.paths & GONE_PATHS;
            restir_gone |= bounce.restir & GONE_RESTIR;
            flags_gone |= (shown[0]->flags | bounce.flags) & GONE_FLAGS;
            reflections_own += ((shown[2]->paths & bridge_api::RT_REFLECTIONS_OWN) != 0u) ? 1u : 0u;
          }
        }
      }
    }
  }
  core::internal::sun_colour = sun_colour;
  bridge.rt_reflection = {};
  bridge.specular_f0 = {};
  if (unanswered != 0) wrong(std::format("a request missing in {} of {} sets", unanswered, sets));
  for (size_t index = 0; index < KEPT.size(); ++index) {
    if (differ[index] != 0) wrong(std::format("the requests still follow {} (saved, in {} sets)", KEPT[index].what, differ[index]));
  }
  if (form_missing != 0) wrong(std::format("the bounce asked without Lean, Near or Balanced in {} of {} sets", form_missing, sets));
  if (step_wrong != 0) wrong(std::format("Ray Traced not asked exactly at its step in {} of {} sets", step_wrong, sets));
  if (paths_gone != 0) wrong(std::format("words nobody reads any more in the bounce's paths: 0x{:X}", paths_gone));
  if (restir_gone != 0) wrong(std::format("in its ReSTIR word: 0x{:X}", restir_gone));
  if (flags_gone != 0) wrong(std::format("in the trace's: 0x{:X}", flags_gone));
  if (reflections_own != 0) wrong(std::format("the reflections' own reservoirs asked in {} of {} sets", reflections_own, sets));
  if (shared != 0) wrong(std::format("samples shared under Ray Reconstruction for the torches' rows in {} sets", shared));
  return right;
}

// A game with ray tracing and without torches in its paths (Divinity 2, Expeditions Rome): none of the paths' torch rows.
static bool TorchRows(Scene* /*scene*/) {
  const auto has = [](const PageRows& rows, const char* key) {
    return std::ranges::find(rows.settings, std::string(key), &renodx::utils::settings::Setting::key) != rows.settings.end();
  };
  const PageRows& with = Page(true, true);
  const PageRows& without = Page(true, true, false);
  EXPECT(has(without, "RayTracedReuseBalanced"));
  for (const char* key : {"RayTracedPathTorchLight", "RayTracedTorchDi", "RayTracedTorchQuality", "RayTracedTorchLight", "RayTracedTorchBrightness"}) {
    EXPECT(has(with, key) && !has(without, key));
  }
  return true;
}

// T39 (Attila 64) The sun through cloth (R-2749): the trace's scene bit with the rays' shadows alone, this frame's guides and every sun shader split as
//    expected, whether paths run (hybrid, unified), whatever Coloured Shadows says; not in a frame whose last one drew the game's own shadow map, nor
//    in a new map's first, nor while the picture waits for the cut-outs' masks; the cloth marked and the guides made at the trace for it alone. With
//    paths the colour's two bits stay out of the trace, and the share still reaches the game's draw: its texture is made, the sun's in the torches'
//    memory too, and stands at t50. (No NVIDIA room has this add-on's requests.)
#if defined(RENODX_TW_TRACED_GI_FORM)
static bool SunThroughSheets(Scene* scene) {
  constexpr uint32_t GUIDES = bridge_api::RT_SCENE_AO_GUIDES;
  constexpr uint32_t SHEETS = bridge_api::RT_SCENE_SUN_SHEETS | GUIDES;
  auto& runtime = core::internal::runtime;
  const WholeStage stage(scene);
  EXPECT(stage.ready);
  struct Split {
    Split() { twattila::screen_space_shadows::split_sheets = true; }
    Split(const Split&) = delete;
    Split& operator=(const Split&) = delete;
    ~Split() {
      twattila::screen_space_shadows::split_sheets = false;
      twattila::screen_space_shadows::internal::runtime.sheets_not_as_expected = false;
      core::internal::shadow_map.store(0);
      bridge_api::bridge.rt_tint = {};
      bridge_api::bridge.options.tint = false;
    }
  } const split;
  auto& bridge = bridge_api::bridge;
  bridge.rt_tint = MakeTexture(scene->device.Get(), DXGI_FORMAT_R8G8B8A8_UNORM);
  bridge.options.tint = true;
  const D3D11_TEXTURE2D_DESC map_desc = {1024, 1024, 1, 1, DXGI_FORMAT_R32_TYPELESS, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
  const D3D11_SHADER_RESOURCE_VIEW_DESC map_view_desc = {.Format = DXGI_FORMAT_R32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  ComPtr<ID3D11Texture2D> map;
  ComPtr<ID3D11ShaderResourceView> map_view;
  EXPECT(bridge.rt_tint.srv && SUCCEEDED(scene->device->CreateTexture2D(&map_desc, nullptr, &map))
         && SUCCEEDED(scene->device->CreateShaderResourceView(map.Get(), &map_view_desc, &map_view)));
  const uint64_t map_handle = reinterpret_cast<uintptr_t>(map.Get());
  twattila::feature_settings::AaSliders aa_sliders;
  aa_sliders.method = 5.f;
  aa_sliders.ray_reconstruction = 1.f;
  core::Sliders sliders;
  sliders.sun_shadows = 1.f;
  sliders.coloured_shadows = 1.f;
  // Nobody else asks for the guides: no other rays, no ambient occlusion at half resolution, no denoiser that reads them.
  sliders.ambient_quarter = 0.f;
  sliders.light_bounce = 0.f;
  sliders.reflections = 0.f;
  sliders.torch_di = 0.f;
  sliders.sun_softness = 0.f;
  sliders.denoiser = twattila::ray_regeneration::DENOISER_BUILT_IN;
  sliders.denoiser_fsr = twattila::ray_regeneration::DENOISER_BUILT_IN;
  static bool guides_stand = true;
  core::internal::host.guides_written = [] { return guides_stand; };
  core::internal::host.trace_guides = [](ID3D11DeviceContext*, ID3D11ShaderResourceView*) {};
  struct In {
    bool map_empty = true;  // the last frame's sun draw took the rays' occlusion, so this frame's shadow map has no caster
    bool masks_wait = false;
    bool guides = true;
    bool map_known = true;
    bool shadowless = false;
    Place place = Place::AMBIENT_OCCLUSION;
  };
  const auto settings_now = [&] {  // of a game with cloth (ThinInScene), as Coloured Shadows needs
    static const std::array CLOTH = {core::SceneShader{.thin = true}};
    const auto before = std::exchange(core::internal::scene_shaders, CLOTH);
    const core::Settings settings = core::SettingsOf(sliders, aa_sliders, 1.f);
    core::internal::scene_shaders = before;
    return settings;
  };
  const auto asks = [&](const char* what, const In& in, uint32_t wanted, bool cloth_marked) {
    scene->settings = settings_now();
    Present(scene);
    {
      const std::unique_lock lock(runtime.mutex);
      runtime.occlusion_frame = runtime.frame - (in.map_empty ? 1 : 2);
      runtime.masks_wait = in.masks_wait;
      runtime.sun_shadowless = in.shadowless;
    }
    core::internal::shadow_map.store(map_handle);
    if (!in.map_known) core::internal::OnDestroyMeshBuffer(nullptr, {map_handle});
    guides_stand = in.guides;
    if (in.place == Place::SUN) {
      scene->context->PSSetShaderResources(10, 1, map_view.GetAddressOf());
      DrawAt(scene, Place::SUN);
    } else {
      TraceAt(scene, in.place);
    }
    guides_stand = true;
    const auto trace = Asked(1);
    const uint32_t word = trace ? trace->scene & SHEETS : UINT32_MAX;
    const bool marked = (twattila::material_id::marks_wanted.load() & twattila::material_id::MARKS_RAYS) != 0u;
    constexpr uint32_t COLOUR = bridge_api::RT_COLOURED_SHADOWS | bridge_api::RT_LEAF_LIGHT;
    const uint32_t colour = trace ? trace->flags & COLOUR : UINT32_MAX;
    const bool straight = sliders.coloured_shadows != 0.f && sliders.light_bounce == 0.f;
    // What the game's sun draw reads at t50.
    {
      const std::unique_lock lock(runtime.mutex);
      runtime.occlusion_frame = runtime.frame;  // its texture is not asked here
    }
    core::Occlusion(scene->context.Get(), nullptr, true);
    ComPtr<ID3D11ShaderResourceView> tint;
    scene->context->PSGetShaderResources(50, 1, &tint);
    scene->context->ClearState();
    const bool stands = scene->settings.sun_through_sheets || scene->settings.coloured_shadows;
    const bool holds = word == wanted && marked == cloth_marked && colour == (straight ? COLOUR : 0u) && tint == (stands ? bridge.rt_tint.srv : nullptr)
                       && scene->settings.coloured_shadows == straight;
    if (!holds && tw_unified_mutant == 0) {
      std::printf("  %s: word 0x%x, wanted 0x%x, cloth %smarked, the colour's bits 0x%x, t50 %s\n", what, word, wanted, marked ? "" : "not ", colour, tint ? "the texture" : "nothing");
    }
    return holds;
  };
  bool ok = asks("the first frame", {}, SHEETS, true);
  ok = asks("the game's own shadow map", {.map_empty = false}, GUIDES, true) && ok;
  ok = asks("the masks waited for", {.masks_wait = true}, GUIDES, true) && ok;
  ok = asks("no guides", {.guides = false}, 0u, true) && ok;
  ok = asks("the map made again", {.map_known = false}, GUIDES, true) && ok;
  ok = asks("a new map at the sun draw that traces", {.map_known = false, .place = Place::SUN}, GUIDES, true) && ok;
  ok = asks("the same map at the next", {.place = Place::SUN}, SHEETS, true) && ok;
  ok = asks("the in-game shadows off", {.map_known = false, .shadowless = true}, SHEETS, true) && ok;
  ok = asks("again", {}, SHEETS, true) && ok;
  core::Settings alone;
  const bool nobody = core::internal::TraceTakesGuides(alone, false, true);
  alone.sun_through_sheets = true;
  ok = !nobody && core::internal::TraceTakesGuides(alone, false, true) && ok;
  // Both sides' light is the material's, no row's (RTXPT 303b408 BxDF.hlsli:845-846 asks no mode).
  sliders.coloured_shadows = 0.f;
  ok = asks("Coloured Shadows off", {}, SHEETS, true) && ok;
  sliders.coloured_shadows = 1.f;
  sliders.light_bounce = 2.f;
  for (const float unified : {0.f, 1.f}) {
    sliders.unified = unified;
    ok = settings_now().unified == (unified != 0.f) && ok;
    ok = asks((unified != 0.f) ? "path tracing, unified" : "path tracing, hybrid", {}, SHEETS, true) && ok;
    aa::Settings aa_settings;
    const core::Settings rt_settings = settings_now();
#include "attila64_tint.hpp"
    ok = aa_settings.tint && ok;
  }
  // With the sun in the torches' memory its share has a texture of its own.
  sliders.torch_di = 1.f;
  aa::Settings aa_settings;
  core::Configure(settings_now(), &aa_settings);
  const bool share_made = aa_settings.sun_share && aa_settings.sun_share_tint;
  if (!share_made && tw_unified_mutant == 0) std::printf("  the sun in the torches' memory: share %d, its texture %d\n", aa_settings.sun_share, aa_settings.sun_share_tint);
  ok = share_made && ok;
  sliders.torch_di = 0.f;
  sliders.unified = 0.f;
  sliders.light_bounce = 0.f;
  twattila::screen_space_shadows::internal::runtime.sheets_not_as_expected = true;
  ok = asks("a sun shader without the split", {}, 0u, false) && ok;
  twattila::screen_space_shadows::internal::runtime.sheets_not_as_expected = false;
  ok = asks("the split again", {}, SHEETS, true) && ok;
  sliders.sun_shadows = 0.f;
  return ok && !settings_now().sun_through_sheets;
}
#else
static bool SunThroughSheets(Scene* /*scene*/) {
  return true;
}
#endif

// The graphics card's memory as the page says it (R-3099): the helper's bits stand for one second behind each trace, its words that the rays
// are off, or could not start, as they stand, and the notes on the page. This process's own reading is left out (the test's card has
// other work), except for a new set's one question where its pictures lie.
static bool FullCard(Scene* scene) {
  auto& bridge = bridge_api::bridge;
  bridge_api::Shared* const block = bridge.shared;
  PageRows& rows = Page(true, true);
  page::ChooseAo(rows.bindings, page::AO_PATHS);
  constexpr uint32_t OFF = 1;
  constexpr uint32_t OFF_FOR_MEMORY = 2;
  constexpr uint32_t NO_START = 4;
  constexpr uint32_t FULL = 8;
  constexpr uint32_t FULL_SMALL = 16;
  const auto notes = [&] {
    constexpr std::array<std::string_view, 5> TEXTS = {
        "Ray tracing is off until the game restarts.", "Ray tracing is off until the game restarts. Likely cause: the graphics card's memory is full.",
        "Ray tracing could not start. Likely cause: the graphics card's memory is full.",
        "The graphics card's memory is full: the frame rate falls. Lower the Upscaling Mode, the ray tracing rows or the game's textures.",
        "The graphics card's memory is full: the frame rate falls. Ray tracing needs more than this card has: turn ray tracing rows off."};
    uint32_t shown = 0;
    for (const auto* row : rows.settings) {
      const auto found = std::ranges::find(TEXTS, std::string_view(row->label));
      if (found != TEXTS.end() && (row->is_visible == nullptr || row->is_visible())) {
        shown |= 1u << (found - TEXTS.begin());
      }
    }
    return shown;
  };
  const auto trace = [&] {
    Present(scene);
    TraceAt(scene, Place::AMBIENT_OCCLUSION);
  };
  const auto evaluate = [&] { return bridge_api::Evaluate(scene->context.Get(), WIDTH, HEIGHT, 0.f, 0.f, false, 0); };
  const auto say = [&](const std::string& word) { strncpy_s(block->rt_status, word.c_str(), _TRUNCATE); };
  const auto device_before = bridge.device;
  EXPECT(SUCCEEDED(scene->device.As(&bridge.device)));
  bridge.memory_read_ms = UINT64_MAX;  // Windows is not asked
  const auto passes = [&]() -> bool {
    trace();
    // A mutant before may have left its note standing (339: ten seconds), which would fail the next ones for it.
    for (const uint64_t begun = GetTickCount64(); bridge_api::MemoryShort() && GetTickCount64() - begun < 11000;) Sleep(50);
    EXPECT(!bridge_api::MemoryShort() && !bridge_api::LowMemory() && notes() == 0u);
    block->rt_di_ok = bridge_api::RT_DI_OK_MEMORY_SHORT;
    trace();
    EXPECT(bridge_api::MemoryShort() && !bridge_api::LowMemory() && notes() == FULL);
    block->rt_di_ok = bridge_api::RT_DI_OK_MEMORY_SHORT | bridge_api::RT_DI_OK_LOW_MEMORY;
    trace();
    EXPECT(bridge_api::MemoryShort() && bridge_api::LowMemory() && notes() == FULL_SMALL);
    // The rays go off and the bits stay in the block: the note ends, though evaluations go on.
    Sleep(500);
    EXPECT(evaluate());
    Sleep(700);
    EXPECT(evaluate() && !bridge_api::MemoryShort());
    block->rt_di_ok = 0;
    trace();
    EXPECT(!bridge_api::LowMemory() && notes() == 0u);
    // The words, by an evaluation and by a trace; a fresh helper's empty word ends them.
    const auto reads = [&](const std::string& word, bool off, bool for_memory, uint32_t note) {
      for (const bool by_trace : {false, true}) {
        say("");
        if (!evaluate() || bridge_api::RaysOff() || bridge_api::RaysOffForMemory()) return false;
        say(word);
        if (by_trace) {
          trace();
        } else if (!evaluate()) {
          return false;
        }
        if (bridge_api::RaysOff() != off || bridge_api::RaysOffForMemory() != for_memory || notes() != note) return false;
      }
      return true;
    };
    const std::string off = bridge_api::RAYS_OFF;
    const std::string start = "Ray tracing: D3D12 buffers failed";
    EXPECT(reads(off, true, false, OFF));
    EXPECT(reads(off + bridge_api::RAYS_OFF_MEMORY, true, true, OFF_FOR_MEMORY));
    EXPECT(reads(start + bridge_api::RAYS_OFF_MEMORY, false, true, NO_START));
    EXPECT(reads(start + bridge_api::RAYS_OFF_MEMORY + " | a reason", false, true, NO_START));  // their denoiser's, on AMD's cards
    EXPECT(reads(start, false, false, 0u));
    // A new set on a card with room: asked once, nothing said.
    no_room_lines.store(0);
    bridge.residency_unread = true;
    EXPECT(evaluate() && !bridge.residency_unread && no_room_lines.load() == 0 && !bridge_api::MemoryShort());
    return true;
  };
  const bool passed = passes();
  say("");
  block->rt_di_ok = 0;
  bridge.rays_off.store(false);
  bridge.rays_off_for_memory.store(false);
  bridge.device = device_before;
  bridge.memory_read_ms = 0;
  return passed;
}

static constexpr std::array<Gate, 46> GATES = {{
    {"T1 the trace's words", TraceWords},
    {"T2 the rows in the mode and out of it", Rows},
    {"T3 the bounce's words from a battle's first frame", BattleStart},
    {"T4 a camera cut at the ambient occlusion pass", CutAtAmbientOcclusion},
    {"T4 a camera cut at the sun draw", CutAtSun},
    {"T5 what the page says", State},
    {"T6 the slider's places", Slider},
    {"T7 the page in the mode", PageInTheMode},
    {"T3 the mode left after 200 frames", ModeLeft, !ATTILA64},
    {"T8 the reuse's check", ReuseCheck},
    {"T9 the river's mirror", RiverMirror},
    {"T10 the ambient occlusion's reach rows", AoRows},
    {"T11 the bounce's samples shared or not", Sharing},
    {"T12 NVIDIA's forms as defaults", NvidiaDefaults, ATTILA64},
    {"T13 a saved file of an older version", SavedFiles, ATTILA64},
    {"T14 the other games' defaults", OtherGames, !ATTILA64},
    {"T11 again, for the edits of Attila 64's own lines", Sharing, ATTILA64},
    {"T15 the screen-space bounce's noise", BounceNoise},
    {"T16 AMD FSR Ray Regeneration's words", RayRegeneration},
    {"T17 the torches for the paths alone", WithTorches<PathTorches>, ATTILA64},
    {"T17 the other games' words of them", WithTorches<PathTorches>, !ATTILA64},
    {"T18 the whole reflections from frame to frame", WholeReflections, ATTILA64},
    {"T22 the range asked", RangeAsked, ATTILA64},
    {"T23 one Range row for both forms", RangeRow, ATTILA64},
    {"T19 traced light always brings the sky", SkyAlways, ATTILA64},
    {"T20 the ambient occlusion's slider", AoSlider, ATTILA64},
    {"T7 again, for the edits of the other games' own lines", PageInTheMode, !ATTILA64},
    {"T21 the Rays step's whole words", RaysWords},
    {"T6 again, for the edits of the other games' own lines", Slider, !ATTILA64},
    {"T24 the torches with NVIDIA's NRD", NrdTorches},
    {"T25 the Light Bounce alone by ReSTIR PT: its words", WithTorches<BouncePtWords>, ATTILA64},
    {"T26 refused: the player's rows come back", WithTorches<BouncePtRefused>, ATTILA64},
    {"T27 the denoiser changed in a running battle", WithTorches<BouncePtSwitched>, ATTILA64},
    {"T28 shine, mirrors, water and haze in the paths", ShineInPaths, ATTILA64},
    {"T29 their rows", ShineRows, ATTILA64},
    {"T31 who meets the smoke", SmokeMet},
    {"T32 ReSTIR PT's builds for micromaps", MicromapBuilds},
    {"T30 the two forms of Sky Light", SkyLight, ATTILA64},
    {"T33 the game's fog in NVIDIA's", SkyInFog, ATTILA64},
    {"T34 the trace behind the game's decals", TracePlace},
    {"T36 the limit for reflection rays", ShineLimit, ATTILA64},
    {"T37 NVIDIA's reuse alone", WithTorches<OneReuse>},
    {"T38 the paths' torch rows", TorchRows},
    {"T39 the sun through cloth", SunThroughSheets, ATTILA64},
    {"T40 the graphics card's memory on the page", FullCard},
    {"T41 Hit Materials' row", HitMaterialRows, ATTILA64},
}};

int main(int count, char** /*arguments*/) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  SetEnvironmentVariableA("RENODX_TW_TEST_SUN_IN_MEMORY", "1");  // T39's textures; asked once a process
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
  bridge.input_width = WIDTH;
  bridge.input_height = HEIGHT;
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
        asked.push_back({.kind = kind, .di = shared->rt_di_flags, .paths = shared->rt_path_flags, .restir = shared->rt_restir_flags, .bounces = (kind == 2 || kind == 3) ? shared->rt_path_bounces : 0u,
                         .scale = (kind == 2) ? shared->rt_bounce_scale : 0u, .scene = shared->rt_scene_flags, .reflections = shared->rt_reflection_flags,
                         .sun_softness = shared->rt_sun_softness,
                         .flags = shared->rt_flags, .light_count = shared->rt_light_count, .list = shared->rt_light_total, .list_flags = shared->rt_light_flags, .cube = shared->rt_environment_size,
                         .cube_count = (kind == 2 || kind == 3) ? shared->rt_environment_count : 0u, .range = shared->rt_bounce_range, .ambient_range = shared->rt_ambient_range, .strength = (kind == 2) ? shared->rt_bounce_strength : 0.f, .camera_range = (kind == 2) ? shared->rt_bounce_camera_range : 0.f});
      }
      if (kind == 2) shared->rt_di_ok = (paths_run.load() ? bridge_api::RT_DI_OK_UNIFIED_PATHS : 0u) | (no_room.load() ? bridge_api::RT_DI_OK_UNIFIED_NO_ROOM : 0u)
                                            | (paused.load() ? bridge_api::RT_DI_OK_UNIFIED_PAUSED : 0u) | pipelines.load();
      // An evaluation is kind 0, as is `none refused`.
      shared->evaluated = (kind != 0 && refused_kind.load() == kind) ? 0 : 1;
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
    bool attila_only;
  };
#define UNIFIED_MUTANT(number, gate, what, attila_only) {number, gate, what, attila_only},
  static constexpr Mutant MUTANTS[] = {UNIFIED_MUTANTS(UNIFIED_MUTANT)};
  for (const Mutant& mutant : MUTANTS) {
    if (!GATES[mutant.gate].built || (mutant.attila_only && !ATTILA64)) continue;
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
