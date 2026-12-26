// Attila's soldier shadows under the rays (twattila/graphics_hooks.hpp Scales::unit_shadows, rt_scene.hpp CastersSkipped,
// the addon's Update: `unit_shadows = CastersSkipped() ? 0 : 1`), through the addon's own UnitDistances hook over a stand-in
// for the game's function (its 18 distances at the highest Unit Detail, ATN's v154 game: 16 = 10000).
// 1. Each state of Ray-Traced Shadows Only, as the present after rt_scene::Update finds it: index 16 is 0 only while the sun's
//    shadow map gets no casters next frame (shadows only on, the rays' occlusion made this frame, the map known, the skip
//    installed); else the game's 10000. Every other index the game's in every state.
// 2. The next frame's skip agrees with it (OnBindTargets with the map bound alone: skipped exactly when CastersSkipped was
//    true at the present before; CONTROL: another depth target bound alone is never skipped).
// 3. Back: a frame without the rays' occlusion, or shadows only off, gives 16 the game's value at the next call (the hook
//    writes over the game's output every call; nothing kept).
// 3b. RaysShadowTheSun (Two Shadow Cascades Under Rays follows it, not the rows alone): unknown without sun draws, yes after
//    a frame whose sun draws took the rays' shadows, no after 600 frames of sun draws without them, yes at once after.
//    CONTROLs: 599 such frames, 2000 without sun draws, one frame with the rays in between. The same with the map's casters still
//    drawn (Pharaoh's, Skip the Shadow Maps off).
// 3c. The same through the add-on's own sun light draw (OnSunDraw) on the card, over the shadow setup's code (6): the rays shadowed
//    the sun, then the helper is gone (dlaa_bridge has no ray tracing): two cascades for 599 frames, the game's four from the
//    600th on. The game's MSAA: the no in its first frame, none before it; the rays' sun shadows and frame generation off with it (the
//    rows' settings), so Screen-Space Shadows stay on. Planted (run.ps1 -Fault): the sun's draw not noted without the helper, as
//    before; the MSAA not asked, by the answer or by the settings; the casters that are still drawn not asked.
// 4. CONTROL: Unit Detail 2x on foot soldiers doubles index 0 alone (the hook runs, it is no pass-through).
// 5. Small Soldiers as Sprites (Scales::sprite_pixels, anti_aliasing::MainFocalPixels) through the ImposterDistance hook over
//    a stand-in for the game's (the size's distance + (random - 0.5) x its fade width, from the 18 the display holds):
//    off, or no camera yet: the game's bits; on: no farther than where a soldier of its size is N pixels tall (h x focal /
//    d = N at random 0.5), the game's spread kept, nearer game distances untouched, sizes past 3 as 0; printed: where
//    each size switches at 4K with a 40 degree vertical field of view.
// 5b. The focal through anti_aliasing.hpp's own path on the card (Update, the map / unmap events, one sun light draw) under
//    every method at 1 and 4 samples, the row on and off; CONTROLs: no watch with the row off, nothing jittered outside
//    a temporal method (and TAA's bytes do change), no main view -> no focal, no stale focal, the MSAA warning TAA's.
// 6. Two Shadow Cascades Under Rays (graphics_hooks.hpp shadow_map) over the shadow setup's code as empire.retail.dll ships
//    it (read from disk: tests.exe [empire.retail.dll]; no relocation in these bytes), in a page of ours as the found code:
//    its pattern once; off, Set writes Shadow Map Size's bytes alone, as before the row (2x: the six sizes; 1x: the game's
//    bytes); on, the four cascade immediates (Max's and High's +0x98 and +0x84) become Medium's own (read after the pattern),
//    nothing else; off again and 1x: the game's bytes; CONTROL: Medium's writes not as known, on writes nothing.
// 7. Shadow map work (Render's hook), Attila's and Rome II's, also with the 64-bit loader's Shadow refresh rest frames;
//    7b the 64-bit route (the engine plugin's hook calling attila64_plugin_link.hpp's callbacks); 7c the callbacks'
//    registration and drain on a block as the plugin publishes it; 7d the engine values on the port; 7e the start files'
//    reader (start_files.hpp) over files in a temp folder; 7f the scale rows and Shadow Map Size's key on the port.
// 8. Rome II's Two Shadow Cascades Under Rays (twrome2/shadow_cascades.hpp) over its shipped empire.retail.dll.
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <format>
#include <map>
#include <mutex>
#include <ranges>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>
#include "src/games/twattila/attila64_plugin_link.hpp"
#include "src/games/twattila/graphics_hooks.hpp"
#include "src/games/twattila/rt_scene.hpp"
#include "src/games/twattila/shadow_pass.hpp"
#include "src/games/twattila/start_files.hpp"
#include "src/games/twrome2/shadow_cascades.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"
#include "test/tw_device.hpp"

namespace hooks = twattila::graphics_hooks;
namespace scene = twattila::rt_scene;

#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (false)

extern "C" __declspec(dllexport) const char* const NAME = "Unit shadows test";
// ReShade's log and global config as 7d reads them: the lines logged, and the config as "section|key" -> text.
static std::vector<std::string> logged;
static std::map<std::string, std::string> config;
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { logged.emplace_back(message); }
extern "C" __declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char* section, const char* key, char* value,
                                                            size_t* value_size) {
  const auto found = config.find(std::string(section) + "|" + key);
  // As ReShade's (source/addon.cpp, ini_file.cpp): a key without a value has no element and is answered as an absent
  // key.
  if (found == config.end() || found->second.empty()) {
    *value_size = 0;
    return false;
  }
  // One element and its null copied, the size the count copied.
  const std::string element = found->second + '\0';
  if (value == nullptr) {
    *value_size = element.size() + 1;
  } else if (*value_size != 0) {
    *value_size = element.copy(value, *value_size - 1);
    value[*value_size] = '\0';
  }
  return true;
}
extern "C" __declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char* section, const char* key, const char* value) {
  config[std::string(section) + "|" + key] = value;
}

// The game's distances at the highest Unit Detail (graphics_hooks.hpp's list).
constexpr std::array<float, 18> GAME = {90.f, 110.f, 200.f, 1000.f, 22.5f, 27.5f, 50.f, 250.f, 40.f,
                                        40.f, 60.f, 500.f, 100.f, 10.f, 10.f, 25.f, 10000.f, FLT_MAX};
constexpr size_t UNIT_SHADOWS = 16;

static float* __fastcall GameUnitDistances(void*, void*, float* out, uint32_t, uint32_t, uint32_t, uint32_t) {
  std::ranges::copy(GAME, out);
  return out;
}

// What the display copied from UnitDistances (+0x234), and the game's ImposterDistance over it (+0x48a8f0: past 3 the
// jump table's default takes size 0's).
static std::array<float, 18> display_distances = GAME;

static float __fastcall GameImposterDistance(void*, void*, uint32_t size, float random) {
  const uint32_t index = (size <= 3 ? size : 0);
  return (random - 0.5f) * display_distances[4 + index] + display_distances[index];
}

// A device whose views are their resources (the shadow map's depth view is the map).
struct ViewDevice : mock::Device {
  reshade::api::resource get_resource_from_view(reshade::api::resource_view view) const override { return {view.handle}; }
};

// Part 7's stand-ins: a pass (its vtable +0x3c gives its kind) and the model manager's Render, which notes each call and
// binds its targets as the passes do (kind 0 another target; kind 5 with `other_bind_in_cascade` another, then the map).
struct StandInPass {
  const void* const* vtable;
  uint32_t kind;
};

struct StandIn {
  std::vector<std::pair<uint32_t, uint32_t>> calls;  // (kind, the call's number in its kind this frame)
  std::array<uint32_t, 16> numbers = {};
  bool other_bind_in_cascade = false;
};
static StandIn stand_in;

static uint32_t __fastcall StandInKind(StandInPass* self, void*) {
  return self->kind;
}

static void __fastcall StandInRender(uint8_t*, void*, void*, uint8_t* pass_bytes) {
  const auto* pass = reinterpret_cast<const StandInPass*>(pass_bytes);
  // The call's number among its kind's this frame, skipped ones too (the hook's count, where it counts).
  const uint32_t counted = twattila::shadow_pass::internal::kinds[pass->kind].calls;
  stand_in.calls.emplace_back(pass->kind, (counted != 0) ? counted - 1 : stand_in.numbers[pass->kind]++);
  if (pass->kind == 0 || (pass->kind == 5 && stand_in.other_bind_in_cascade)) {
    twattila::rt_scene::internal::skipping_casters.store(false);
    twattila::shadow_pass::internal::OnBindTargets(nullptr, 0, nullptr, {});
    if (pass->kind == 5) {
      twattila::rt_scene::internal::skipping_casters.store(true);
      twattila::shadow_pass::internal::OnBindTargets(nullptr, 0, nullptr, {});
    }
  }
}

// Rome II's Render: the same stand-in without the context.
static void __fastcall StandInRenderRome2(uint8_t* self, void* unused_edx, uint8_t* pass_bytes) {
  StandInRender(self, unused_edx, nullptr, pass_bytes);
}

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);  // a crash keeps every line printed before it (R-670)
  hooks::internal::original_unit_distances = &GameUnitDistances;
  hooks::internal::hooks_active = true;
  bool installed = true;  // Update only takes the scales (no module to hook)
  renodx::utils::settings::Setting status;
  // One present of Attila's: the rays' Update first, then the hooks' scales from CastersSkipped, then the game's next call.
  bool casters_drawn = false;  // the rays' sun shadows with the map's casters still drawn
  const auto present = [&](bool shadows_only, bool occlusion_this_frame, const std::array<float, 4>& unit_detail) {
    auto& runtime = scene::internal::runtime;
    if (occlusion_this_frame) runtime.occlusion_frame = runtime.frame;
    scene::Settings settings = runtime.settings;
    settings.shadows_only = shadows_only;
    settings.sun_shadows = shadows_only || casters_drawn;
    {
      const std::unique_lock lock(runtime.mutex);
      runtime.settings = settings;
      ++runtime.frame;  // rt_core Update's
    }
    hooks::Update({.unit_detail = unit_detail, .unit_shadows = (scene::CastersSkipped() ? 0.f : 1.f)}, &installed, &status);
    std::array<float, 18> out = {};
    hooks::internal::OnUnitDistances(nullptr, nullptr, out.data(), 0, 0, 0, 0);
    return out;
  };
  const auto others_game = [](const std::array<float, 18>& out) {
    for (size_t index = 0; index < out.size(); ++index) {
      if (index != UNIT_SHADOWS && out[index] != GAME[index]) return false;
    }
    return true;
  };
  constexpr std::array<float, 4> GAME_DETAIL = {1.f, 1.f, 1.f, 1.f};

  ViewDevice device;
  mock::CommandList cmd_list;
  cmd_list.owner = &device;
  constexpr uint64_t MAP = 0x1000;
  constexpr uint64_t OTHER_DEPTH = 0x2000;
  const auto next_frame_skips = [&](uint64_t depth) {
    scene::OnBindTargets(&cmd_list, 0, nullptr, {depth});
    const bool skipped = scene::OnCasterDrawIndexed(&cmd_list, 0, 0, 0, 0, 0);
    scene::OnBindTargets(&cmd_list, 1, nullptr, {0});  // the frame's next pass: targets again
    return skipped;
  };

  // The skip not installed (a game without InstallShadowsOnly): the game's, whatever else holds.
  scene::internal::shadow_map = MAP;
  auto out = present(true, true, GAME_DETAIL);
  CHECK(!scene::CastersSkipped() && out[UNIT_SHADOWS] == 10000.f && others_game(out));
  scene::internal::shadows_only_installed = true;  // InstallShadowsOnly's flag (its ReShade events not needed here)

  // Shadows only off: the game's.
  out = present(false, true, GAME_DETAIL);
  CHECK(out[UNIT_SHADOWS] == 10000.f && others_game(out));
  CHECK(!next_frame_skips(MAP));
  std::printf("shadows only off: 16 = %.0f, next frame skipped 0\n", out[UNIT_SHADOWS]);

  // On, the rays' occlusion made this frame, the map known: 0, and the next frame skips the map's casters.
  out = present(true, true, GAME_DETAIL);
  CHECK(out[UNIT_SHADOWS] == 0.f && others_game(out));
  CHECK(next_frame_skips(MAP));
  CHECK(!next_frame_skips(OTHER_DEPTH));  // CONTROL
  std::printf("rays replace the map: 16 = %.0f, next frame skipped 1 (another depth target 0)\n", out[UNIT_SHADOWS]);

  // Held over frames while the rays keep tracing.
  for (int frame = 0; frame < 3; ++frame) {
    out = present(true, true, GAME_DETAIL);
    CHECK(out[UNIT_SHADOWS] == 0.f && others_game(out) && next_frame_skips(MAP));
  }

  // A frame whose sun draws made no rays' occlusion: the next frame draws the map's casters (OnBindTargets reads the frame
  // before's), and 16 is the game's at once; tracing again: 0 again.
  out = present(true, false, GAME_DETAIL);
  CHECK(out[UNIT_SHADOWS] == 10000.f && others_game(out) && !next_frame_skips(MAP));
  std::printf("occlusion stale: 16 = %.0f, next frame skipped 0\n", out[UNIT_SHADOWS]);
  out = present(true, true, GAME_DETAIL);
  CHECK(out[UNIT_SHADOWS] == 0.f && next_frame_skips(MAP));

  // The map not known (no sun draw learned it): the game's.
  scene::internal::shadow_map = 0;
  out = present(true, true, GAME_DETAIL);
  CHECK(out[UNIT_SHADOWS] == 10000.f && others_game(out));
  scene::internal::shadow_map = MAP;

  // Rays on again, then off: 0, then the game's at the next call.
  out = present(true, true, GAME_DETAIL);
  CHECK(out[UNIT_SHADOWS] == 0.f);
  out = present(false, true, GAME_DETAIL);
  CHECK(out[UNIT_SHADOWS] == 10000.f && others_game(out) && !next_frame_skips(MAP));

  // 3b. The answer after one frame: its sun drawn or not, the rays' occlusion made or not.
  const auto answer_after = [&](bool sun_drawn, bool occlusion) {
    if (sun_drawn) scene::internal::runtime.sun_drawn_frame = scene::internal::runtime.frame;
    present(true, occlusion, GAME_DETAIL);
    return scene::RaysShadowTheSun();
  };
  const auto unknown_for = [&](int frames, bool sun_drawn) {
    for (int frame = 0; frame < frames; ++frame) {
      if (answer_after(sun_drawn, false).has_value()) return false;
    }
    return true;
  };
  scene::internal::runtime.occlusion_frame = UINT64_MAX;
  scene::internal::runtime.sun_drawn_frame = UINT64_MAX;
  CHECK(unknown_for(2000, false));
  CHECK(unknown_for(599, true));
  CHECK(answer_after(true, true) == true);
  CHECK(unknown_for(599, true));
  CHECK(answer_after(true, false) == false);
  CHECK(answer_after(true, false) == false);
  CHECK(!answer_after(false, false).has_value());
  CHECK(answer_after(true, true) == true);
  std::printf("the rays shadow the sun: yes after one frame with them, no after 600 without\n");
  // The in-game shadows off: no map to learn, and the rays shadow that sun all the same.
  scene::internal::shadow_map = 0;
  for (int frame = 0; frame < 700; ++frame) {
    CHECK(answer_after(true, true) == true && !scene::CastersSkipped());
  }
  scene::internal::shadow_map = MAP;
  // The same with the map's casters still drawn (Pharaoh's Three Shadow Cascades Under Rays, Skip the Shadow Maps off).
  const auto answer_drawn = [&](bool occlusion) {
    scene::internal::runtime.sun_drawn_frame = scene::internal::runtime.frame;
    present(false, occlusion, GAME_DETAIL);
    return scene::RaysShadowTheSun();
  };
  CHECK(!answer_drawn(false).has_value() && !scene::CastersSkipped());  // CONTROL: no sun shadows of the rays asked for: unknown
  casters_drawn = true;
  CHECK(answer_drawn(true) == true && !scene::CastersSkipped() && scene::RaysShadowTheSun() == true);
  for (int frame = 0; frame < 599; ++frame) {
    CHECK(!answer_drawn(false).has_value());
  }
  CHECK(answer_drawn(false) == false && scene::RaysShadowTheSun() == false);
  casters_drawn = false;
  std::printf("the same with the shadow map's casters drawn\n");
  std::printf("rays off again: 16 = %.0f\n", out[UNIT_SHADOWS]);

  // CONTROL: Unit Detail 2x on foot soldiers: index 0 alone doubled.
  out = present(false, true, {2.f, 1.f, 1.f, 1.f});
  CHECK(out[0] == 180.f && out[UNIT_SHADOWS] == 10000.f);
  for (size_t index = 1; index < out.size(); ++index) CHECK(out[index] == GAME[index]);
  std::printf("CONTROL Unit Detail 2x: 0 = %.0f (game 90)\n", out[0]);

  // 5. Small Soldiers as Sprites.
  hooks::internal::original_imposter_distance = &GameImposterDistance;
  auto& aa = twattila::anti_aliasing::internal::runtime;
  CHECK(twattila::anti_aliasing::MainFocalPixels() == 0.f);  // no main camera yet
  constexpr float TAN_HALF_FOV = 0.36397023f;                // tan(20 degrees): 40 degrees vertical
  aa.display_height = 2160;
  aa.focal_projection = 1.f / TAN_HALF_FOV;
  const float focal = twattila::anti_aliasing::MainFocalPixels();
  CHECK(std::abs(focal - 2160.f / (2.f * TAN_HALF_FOV)) < 0.01f);
  const auto settle = [&](const std::array<float, 4>& unit_detail, float pixels, float focal_pixels) {
    hooks::Update({.unit_detail = unit_detail, .sprite_pixels = pixels, .focal_pixels = focal_pixels}, &installed, &status);
    hooks::internal::OnUnitDistances(nullptr, nullptr, display_distances.data(), 0, 0, 0, 0);
  };
  constexpr std::array<float, 9> RANDOMS = {0.f, 0.01f, 0.25f, 0.4999f, 0.5f, 0.5001f, 0.75f, 0.99f, 1.f};
  constexpr std::array<uint32_t, 6> SIZES = {0, 1, 2, 3, 4, 7};
  const auto game = [](uint32_t size, float random) { return GameImposterDistance(nullptr, nullptr, size, random); };
  const auto hooked = [](uint32_t size, float random) { return hooks::internal::OnImposterDistance(nullptr, nullptr, size, random); };
  const auto bits = [](float value) { return std::bit_cast<uint32_t>(value); };
  // Off (0 px), and on without a camera (focal 0): the game's bits, at 1x and 8x.
  for (const float detail : {1.f, 8.f}) {
    for (const auto& [pixels, focal_pixels] : {std::pair{0.f, focal}, std::pair{20.f, 0.f}}) {
      settle({detail, detail, detail, detail}, pixels, focal_pixels);
      for (const uint32_t size : SIZES) {
        for (const float random : RANDOMS) CHECK(bits(hooked(size, random)) == bits(game(size, random)));
      }
    }
  }
  // On at 8x (the game's sprites at 720 / 880 / 1600 / 8000 m): each size's switch where it is 20 px tall, the spread kept.
  settle({8.f, 8.f, 8.f, 8.f}, 20.f, focal);
  std::array<float, 4> switch_at = {};
  for (const uint32_t size : SIZES) {
    const float height = hooks::internal::SOLDIER_HEIGHTS[size <= 3 ? size : 0];
    const float centre = hooked(size, 0.5f);
    CHECK(std::abs(height * focal / centre - 20.f) < 1e-4f * 20.f);  // N pixels tall at the switch
    CHECK(centre < game(size, 0.5f));                                 // CONTROL: the cap took it
    for (const float random : RANDOMS) {
      const float spread = game(size, random) - game(size, 0.5f);
      CHECK(std::abs((hooked(size, random) - centre) - spread) < 1e-3f);
      CHECK(hooked(size, random) <= game(size, random));
    }
    if (size <= 3) switch_at[size] = centre;
  }
  CHECK(bits(hooked(7, 0.3f)) == bits(hooked(0, 0.3f)));  // past 3: size 0's
  // Nearer than the cap (Unit Detail 0.5x: 45 m foot soldiers): the game's bits.
  settle({0.5f, 0.5f, 0.5f, 0.5f}, 20.f, focal);
  for (const float random : RANDOMS) CHECK(bits(hooked(0, random)) == bits(game(0, random)));
  // More pixels, nearer sprites.
  settle({8.f, 8.f, 8.f, 8.f}, 40.f, focal);
  CHECK(std::abs(hooked(0, 0.5f) - switch_at[0] * 0.5f) < 1e-3f * switch_at[0]);
  std::printf("small soldiers as sprites, 4K at 40 degrees (focal %.1f px), 20 px: foot soldiers %.0f m, cavalry %.0f m, "
              "elephants %.0f m, artillery %.0f m (8x: 720 / 880 / 1600 / 8000 m); off and without a camera the game's "
              "bits\n",
              focal, switch_at[0], switch_at[1], switch_at[2], switch_at[3]);
  settle({1.f, 1.f, 1.f, 1.f}, 0.f, 0.f);

  // 5b. The focal Small Soldiers as Sprites gets, through anti_aliasing.hpp's own path on the card: Update with the
  //     method and Settings::main_focal, one camera upload through the map / unmap events (perspective, 40 degrees, the
  //     back buffer's viewport), the buffer and a depth target bound, one sun light draw, then MainFocalPixels.
  {
    namespace taa = twattila::anti_aliasing;
    // Nothing left in TAA's camera by part 5 (a base run pokes its projection there).
    aa.camera = {};
    using Microsoft::WRL::ComPtr;
    using Method = taa::Method;
    int failed = 0;
#define EXPECT(x) do { if (!(x)) { std::printf("FAIL 5b line %d: %s\n", __LINE__, #x); ++failed; } } while (false)
    ComPtr<ID3D11Device> d3d;
    ComPtr<ID3D11DeviceContext> context;
    CHECK(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                                      d3d.GetAddressOf(), nullptr, context.GetAddressOf())));
    constexpr UINT WIDTH = 480;
    constexpr UINT HEIGHT = 270;
    constexpr float EXPECTED = HEIGHT / (2.f * TAN_HALF_FOV);
    mock::Device mock_device;
    mock_device.native = d3d;
    mock_device.back_buffer.type = reshade::api::resource_type::texture_2d;
    mock_device.back_buffer.texture.width = WIDTH;
    mock_device.back_buffer.texture.height = HEIGHT;
    mock::Swapchain swapchain;
    swapchain.owner = &mock_device;
    mock::CommandList commands;
    commands.owner = &mock_device;
    commands.native = context;
    // Attila's camera buffer (36 registers).
    constexpr size_t CAMERA_FLOATS = 36 * 4;
    const D3D11_BUFFER_DESC camera_desc = {.ByteWidth = CAMERA_FLOATS * 4,
                                           .Usage = D3D11_USAGE_DYNAMIC,
                                           .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
                                           .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE};
    ComPtr<ID3D11Buffer> camera;
    CHECK(SUCCEEDED(d3d->CreateBuffer(&camera_desc, nullptr, camera.GetAddressOf())));
    static const twattila::light_bounce::SunDraw SUN = {.shader_hash = 0x5b5b5b5bu, .camera_slot = 1};
    const auto camera_bytes = [&](bool perspective, float viewport_width, float viewport_height, float tan_half) {
      namespace layout = taa::internal;
      std::array<float, CAMERA_FLOATS> c = {};
      const auto reg = [&](size_t index, size_t component) -> float& { return c[index * 4 + component]; };
      for (size_t row = 0; row < 4; ++row) reg(layout::VIEW_PROJECTION + row, row) = 1.f;
      for (size_t row = 0; row < 4; ++row) reg(layout::INVERSE_PROJECTION + row, row) = 1.f;  // the view's axes (part 5c)
      reg(layout::PROJECTION, 0) = HEIGHT / (tan_half * WIDTH);
      reg(layout::PROJECTION + 1, 1) = 1.f / tan_half;  // _m11 in both, so only the camera test can refuse one
      reg(layout::PROJECTION + 2, 2) = 1.0001f;
      reg(layout::PROJECTION + 2, 3) = -0.10001f;
      reg(layout::PROJECTION + 3, (perspective ? 2 : 3)) = 1.f;  // last column 0, 0, 1, 0: a perspective
      reg(layout::SCREEN_SIZE, 0) = WIDTH;
      reg(layout::SCREEN_SIZE, 1) = HEIGHT;
      reg(layout::VIEWPORT, 0) = viewport_width;
      reg(layout::VIEWPORT, 1) = viewport_height;
      reg(layout::VIEWPORT, 2) = 1.f / viewport_width;
      reg(layout::VIEWPORT, 3) = 1.f / viewport_height;
      return c;
    };
    struct Frame {
      Method method = Method::OFF;
      bool main_focal = false;
      UINT samples = 1;
      bool perspective = true;
      UINT viewport_divisor = 1;
      UINT depth_divisor = 1;
      float render_scale = 1.f;
      float tan_half = TAN_HALF_FOV;
      bool camera_cut = false;
      float place = 0.f;     // the camera's x, world units
      bool goes_on = false;  // the frame after the last run's: no present with nothing watched between them
    };
    std::array<float, CAMERA_FLOATS> uploaded = {};
    const auto run = [&](const Frame& frame) {
      // A present with nothing watched first: no focal kept from the frame before.
      if (!frame.goes_on) taa::Update(&swapchain, {.method = Method::OFF});
      // DLSS below 100%: it answered last frame, so this frame scales (and jitters).
      if (frame.render_scale < 1.f) aa.upscaled_frame = aa.frame;
      // TAA / SMAA T2x ran last frame: this frame jitters under them (so a jitter outside them would show in the
      // bytes).
      aa.applied_frame = aa.frame;
      taa::Update(&swapchain,
                  {.method = frame.method, .render_scale = frame.render_scale, .main_focal = frame.main_focal, .camera_cut = frame.camera_cut});
      aa.upscaled_frame = UINT64_MAX;
      aa.applied_frame = UINT64_MAX;
      uploaded = camera_bytes(frame.perspective, static_cast<float>(WIDTH / frame.viewport_divisor),
                              static_cast<float>(HEIGHT / frame.viewport_divisor), frame.tan_half);
      uploaded[0] = frame.place;
      void* data = uploaded.data();
      const reshade::api::resource resource = {reinterpret_cast<uint64_t>(camera.Get())};
      taa::internal::OnMapBufferRegion(&mock_device, resource, 0, UINT64_MAX, reshade::api::map_access::write_discard,
                                       &data);
      taa::internal::OnUnmapBufferRegion(&mock_device, resource);
      const D3D11_TEXTURE2D_DESC depth_desc = {.Width = WIDTH / frame.depth_divisor,
                                               .Height = HEIGHT / frame.depth_divisor,
                                               .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_D24_UNORM_S8_UINT,
                                               .SampleDesc = {.Count = frame.samples}, .Usage = D3D11_USAGE_DEFAULT,
                                               .BindFlags = D3D11_BIND_DEPTH_STENCIL};
      ComPtr<ID3D11Texture2D> depth;
      ComPtr<ID3D11DepthStencilView> depth_view;
      const D3D11_DEPTH_STENCIL_VIEW_DESC view_desc = {
          .Format = depth_desc.Format,
          .ViewDimension = (frame.samples > 1 ? D3D11_DSV_DIMENSION_TEXTURE2DMS : D3D11_DSV_DIMENSION_TEXTURE2D)};
      if (FAILED(d3d->CreateTexture2D(&depth_desc, nullptr, depth.GetAddressOf()))
          || FAILED(d3d->CreateDepthStencilView(depth.Get(), &view_desc, depth_view.GetAddressOf()))) {
        std::printf("FAIL 5b: no %ux%u depth target with %u samples\n", depth_desc.Width, depth_desc.Height,
                    frame.samples);
        ++failed;
        return 0.f;
      }
      context->PSSetConstantBuffers(SUN.camera_slot, 1, camera.GetAddressOf());
      context->OMSetRenderTargets(0, nullptr, depth_view.Get());
      renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command;
      command.cmd_list = &commands;
      command.callback_data = &SUN;
      taa::internal::OnSunDraw.template operator()<twattila::light_bounce::SunDraw>(command);
      context->OMSetRenderTargets(0, nullptr, nullptr);
      return taa::MainFocalPixels();
    };
    const auto focal_is = [](float focal_pixels, float expected) {
      return std::abs(focal_pixels - expected) < 1e-3f * EXPECTED;
    };
    const auto msaa_warnings = [] {
      return std::ranges::count_if(logged, [](const std::string& line) {
        return line.find("the game's MSAA is on") != std::string::npos;
      });
    };
    constexpr std::array<Method, 3> SPATIAL = {Method::OFF, Method::SMAA, Method::CMAA2};
    constexpr std::array<Method, 5> TEMPORAL = {Method::SMAA_T2X, Method::TAA, Method::DLAA, Method::FSR, Method::XESS};

    // CONTROL: the row off under Off / SMAA / CMAA2: no focal and no upload noted (the watch stays off).
    for (const Method method : SPATIAL) {
      EXPECT(run({.method = method}) == 0.f);
      EXPECT(aa.uploads.empty());
    }
    // Fails before the fix: the row on under Off / SMAA / CMAA2 (one sample): the focal, the uploaded bytes untouched
    // (CONTROL: nothing jittered), the camera's log line.
    const auto bytes_untouched = [&] {
      return std::memcmp(uploaded.data(), camera_bytes(true, WIDTH, HEIGHT, TAN_HALF_FOV).data(), sizeof(uploaded))
             == 0;
    };
    for (const Method method : SPATIAL) {
      EXPECT(focal_is(run({.method = method, .main_focal = true}), EXPECTED));
      EXPECT(bytes_untouched());
    }
    EXPECT(std::ranges::any_of(logged, [](const std::string& line) {
      return line.find("Anti-aliasing: the main view's camera found.") != std::string::npos;
    }));
    // Fails before the fix: the game's MSAA (4 samples) under Off / SMAA / CMAA2 with the row on: the focal; GameMsaa false
    // and no MSAA warning (CONTROL: that stays TAA / DLSS's).
    const auto warnings_before = msaa_warnings();
    for (const Method method : SPATIAL) {
      EXPECT(focal_is(run({.method = method, .main_focal = true, .samples = 4}), EXPECTED));
      EXPECT(!taa::GameMsaa());
    }
    EXPECT(msaa_warnings() == warnings_before);
    // Passes before and after: the temporal methods with one sample (the row off: they watch anyway); DLSS at 50%.
    for (const Method method : TEMPORAL) {
      EXPECT(focal_is(run({.method = method}), EXPECTED));
      EXPECT(aa.camera_frame == aa.frame);
    }
    EXPECT(focal_is(run({.method = Method::DLAA, .render_scale = 0.5f}), EXPECTED));
    EXPECT(taa::RenderSize()[1] < HEIGHT);  // CONTROL: it did scale
    // CONTROL: TAA's upload IS jittered (the bit-identical check above can fail).
    EXPECT(focal_is(run({.method = Method::TAA}), EXPECTED));
    EXPECT(!bytes_untouched());
    // Fails before the fix: the temporal methods under the game's MSAA: the focal kept (a wider field of view, tan 0.5, so a
    // focal left from the one-sample frames above cannot pass), GameMsaa true, the warning, and CONTROL: no scene depth this
    // frame (TAA's one-sample rule stays; the camera is noted at any sample count since R-700, for the camera cut).
    for (const Method method : TEMPORAL) {
      EXPECT(focal_is(run({.method = method, .main_focal = true, .samples = 4, .tan_half = 0.5f}), HEIGHT / (2.f * 0.5f)));
      EXPECT(taa::GameMsaa());
      EXPECT(!aa.scene_depth);
    }
    // A temporal method watches without the row too: TAA at 4 samples, the row off, keeps the focal.
    EXPECT(focal_is(run({.method = Method::TAA, .samples = 4, .tan_half = 0.5f}), HEIGHT / (2.f * 0.5f)));
    // 3c. The rays' answer under the game's MSAA at once; with one sample unknown again (a yes or a no of before stays).
    const twattila::feature_settings::AaSliders dlss_rows = {.method = 5.f, .frame_generation = 1.f};
    const auto rays_wanted = [&] { return scene::SettingsOf({.sun_shadows = 1.f}, dlss_rows, 0.f).sun_shadows; };
    const auto generated_wanted = [&] { return twattila::feature_settings::AaSettings(dlss_rows).frame_generation; };
    EXPECT(!rays_wanted() && generated_wanted() == 0);
    scene::internal::runtime.settings.sun_shadows = true;
    scene::internal::runtime.settings.shadows_only = true;
    scene::internal::runtime.occlusion_frame = UINT64_MAX;
    scene::internal::runtime.sun_drawn_frame = UINT64_MAX;
    EXPECT(scene::RaysShadowTheSun() == false);
    EXPECT(focal_is(run({.method = Method::TAA}), EXPECTED));
    EXPECT(!scene::RaysShadowTheSun().has_value());
    EXPECT(rays_wanted() && generated_wanted() == 2);
    scene::internal::runtime.settings.sun_shadows = false;
    scene::internal::runtime.settings.shadows_only = false;
    EXPECT(msaa_warnings() == warnings_before + 1);
    // CONTROL: no main view, no focal: an orthographic camera, a half-size viewport, a half-size depth target.
    for (const Method method : {Method::OFF, Method::TAA}) {
      EXPECT(run({.method = method, .main_focal = true, .perspective = false}) == 0.f);
      EXPECT(run({.method = method, .main_focal = true, .viewport_divisor = 2}) == 0.f);
      EXPECT(run({.method = method, .main_focal = true, .depth_divisor = 2}) == 0.f);
    }
    // CONTROL: the row on, then off (no reset between): the focal back to 0, no stale value. Under SMAA the display's size
    // stays known, so only the cleared focal makes it 0.
    for (const Method method : {Method::OFF, Method::SMAA}) {
      EXPECT(focal_is(run({.method = method, .main_focal = true}), EXPECTED));
      taa::Update(&swapchain, {.method = method});
      EXPECT(taa::MainFocalPixels() == 0.f);
    }

    // 5c. R-2941: Settings::camera_cut under Off / SMAA / CMAA2 by the same path, one sample and the game's MSAA: the frame
    //     whose camera jumped is told at its first sun draw, in that frame alone; the limit is 25 m in the map's unit.
    auto& metres_per_unit = twattila::dlaa_bridge::bridge.metres_per_unit;
    const float unit_before = metres_per_unit;
    const auto told = [&](Frame frame, float units, float metres) {
      metres_per_unit = metres;
      run(frame);
      const bool first = twattila::camera_cut::frame_cut;
      frame.goes_on = true;
      frame.place = units;
      run(frame);
      const bool jumped = twattila::camera_cut::frame_cut;
      run(frame);
      EXPECT(!first);                              // no last camera to jump from
      EXPECT(!twattila::camera_cut::frame_cut);  // one frame, not the ones after it
      return jumped;
    };
    for (const Method method : SPATIAL) {
      for (const UINT samples : {1u, 4u}) {
        const Frame watched = {.method = method, .samples = samples, .camera_cut = true};
        EXPECT(told(watched, 500.f, 1.f));
        EXPECT(!told(watched, 0.5f, 1.f));
        EXPECT(told(watched, 12.f, 25.f));    // the campaign map: 300 m
        EXPECT(!told(watched, 0.5f, 25.f));   // 12.5 m
        EXPECT(!told({.method = method, .samples = samples}, 500.f, 1.f));  // CONTROL: the four games before R-2941
      }
    }
    metres_per_unit = unit_before;
    taa::Update(&swapchain, {.method = Method::OFF});
#undef EXPECT
    std::printf("5b. main view's focal: %d failed (row on under Off / SMAA / CMAA2 and the game's MSAA: %.1f px at "
                "%ux%u)\n",
                failed, EXPECTED, WIDTH, HEIGHT);
    if (failed != 0) return 1;
  }

  // 6.
  {
    namespace shadow = hooks::shadow_map::internal;
    std::ifstream stream(argc > 1 ? argv[1] : R"(C:\Program Files (x86)\Steam\steamapps\common\Total War Attila\empire.retail.dll)",
                         std::ios::binary);
    CHECK(stream.good());
    const std::string file((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
    const uint8_t* found = tw::engine_tweaks::FindPattern({file}, shadow::PATTERN);
    CHECK(found != nullptr);
    const auto after = static_cast<size_t>(found - reinterpret_cast<const uint8_t*>(file.data())) + 1;
    CHECK(tw::engine_tweaks::FindPattern({std::string_view(file).substr(after)}, shadow::PATTERN) == nullptr);
    constexpr size_t BYTES = shadow::CODE_SIZE + shadow::MEDIUM_CASCADES.size();
    const std::vector<uint8_t> game(found, found + BYTES);
    auto* page = static_cast<uint8_t*>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    CHECK(page != nullptr);
    std::memcpy(page, game.data(), BYTES);
    shadow::code = page;
    const auto differing = [&](const std::vector<uint8_t>& expected) {
      std::vector<size_t> at;
      for (size_t index = 0; index < BYTES; ++index) {
        if (page[index] != expected[index]) at.push_back(index);
      }
      return at;
    };
    // Before the row: the six sizes x 2 over the game's bytes.
    std::vector<uint8_t> sizes_2x = game;
    for (size_t index = 0; index < shadow::SIZE_OFFSETS.size(); ++index) {
      const float size = shadow::GAME_SIZES[index] * 2.f;
      std::memcpy(sizes_2x.data() + shadow::SIZE_OFFSETS[index], &size, sizeof(size));
    }
    hooks::shadow_map::Set(1.f, false);
    CHECK(differing(game).empty());
    hooks::shadow_map::Set(2.f, false);
    CHECK(differing(sizes_2x).empty());
    // On: Medium's own immediates (its count, 2, and +0x84, 0) at Max's and High's places, nothing else.
    uint32_t medium_count;
    uint32_t medium_84;
    std::memcpy(&medium_count, game.data() + shadow::CODE_SIZE + 6, sizeof(medium_count));
    std::memcpy(&medium_84, game.data() + shadow::CODE_SIZE + 16, sizeof(medium_84));
    CHECK(medium_count == 2 && medium_84 == 0);
    hooks::shadow_map::Set(2.f, true);
    std::vector<uint8_t> two = sizes_2x;
    for (size_t index = 0; index < shadow::CASCADE_OFFSETS.size(); ++index) {
      const uint32_t value = (index % 2 == 0) ? medium_count : medium_84;
      std::memcpy(two.data() + shadow::CASCADE_OFFSETS[index], &value, sizeof(value));
    }
    CHECK(differing(two).empty());
    const auto changed = differing(sizes_2x);
    CHECK(!changed.empty());
    for (const size_t index : changed) {
      CHECK(std::ranges::any_of(shadow::CASCADE_OFFSETS, [&](size_t offset) { return index >= offset && index < offset + 4; }));
    }
    // 3c. The helper gone after a session whose rays shadowed the sun.
    {
      using Microsoft::WRL::ComPtr;
      ComPtr<ID3D11Device> d3d;
      ComPtr<ID3D11DeviceContext> context;
      CHECK(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                                        d3d.GetAddressOf(), nullptr, context.GetAddressOf())));
      mock::Device sun_device;
      sun_device.native = d3d;
      mock::CommandList commands;
      commands.owner = &sun_device;
      commands.native = context;
      static const twattila::light_bounce::SunDraw SUN = {.shader_hash = 0x3c3c3c3cu, .gbuffer_slot = 7, .camera_slot = 0, .sun_direction = 0};
      twattila::anti_aliasing::internal::runtime.msaa_frame = UINT64_MAX;
      scene::internal::shadow_map = MAP;
      scene::internal::active = true;
      CHECK(!twattila::dlaa_bridge::bridge.ray_tracing);
      bool rays_shadow_the_sun = false;  // the add-ons' OnPresent
      const auto frame = [&](bool rays) {
        renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command;
        command.cmd_list = &commands;
        command.callback_data = &SUN;
        scene::OnSunDraw.template operator()<twattila::light_bounce::SunDraw>(command);
        scene::internal::shadow_map = MAP;  // nothing is bound here for the draw to learn it from
        present(true, rays, GAME_DETAIL);
        rays_shadow_the_sun = scene::RaysShadowTheSun().value_or(rays_shadow_the_sun);
        hooks::shadow_map::Set(2.f, rays_shadow_the_sun);
      };
      frame(true);
      CHECK(rays_shadow_the_sun && differing(two).empty());
      for (int index = 0; index < 599; ++index) {
        frame(false);
        CHECK(differing(two).empty());
      }
      frame(false);
      CHECK(!rays_shadow_the_sun && differing(sizes_2x).empty());
      frame(true);
      CHECK(rays_shadow_the_sun && differing(two).empty());
      scene::internal::active = false;
      std::printf("3c the helper gone: two cascades for 599 frames, then the game's; the rays back: two at once\n");
    }
    // Off again, then the game's size: the game's bytes.
    hooks::shadow_map::Set(2.f, false);
    CHECK(differing(sizes_2x).empty());
    hooks::shadow_map::Set(2.f, true);
    hooks::shadow_map::Uninstall();
    CHECK(differing(game).empty());
    // CONTROL: Medium's count not 2 after the pattern (another build or mod): on writes no cascade.
    page[shadow::CODE_SIZE + 6] = 3;
    std::vector<uint8_t> other_medium = game;
    other_medium[shadow::CODE_SIZE + 6] = 3;
    hooks::shadow_map::Set(1.f, true);
    CHECK(differing(other_medium).empty());
    hooks::shadow_map::Set(2.f, true);
    std::vector<uint8_t> other_medium_2x = sizes_2x;
    other_medium_2x[shadow::CODE_SIZE + 6] = 3;
    CHECK(differing(other_medium_2x).empty());
    shadow::code = nullptr;
    VirtualFree(page, 0, MEM_RELEASE);
    std::printf("6 shadow cascades: pattern once in the shipped empire.retail.dll; off: Shadow Map Size's bytes alone; on: %zu bytes "
                "differ, all in Max's and High's cascade immediates (Medium's %u / %u); back: the game's bytes; CONTROL: "
                "another Medium, none written\n", changed.size(), medium_count, medium_84);

    // 7. Skip the Game's Shadow Map Work (shadow_pass.hpp): its Render pattern once in the shipped DLL; then frames of a
    //    stand-in for the model manager's Render (4 cascade calls of kind 5 into the sun's map, 1 main call of kind 0 that
    //    binds its targets, 1 call of kind 9 into the sun's map alone, the frame's only one of its kind).
    namespace pass = twattila::shadow_pass::internal;
    const uint8_t* render = tw::engine_tweaks::FindPattern({file}, pass::RENDER);
    CHECK(render != nullptr);
    const auto past = static_cast<size_t>(render - reinterpret_cast<const uint8_t*>(file.data())) + 1;
    CHECK(tw::engine_tweaks::FindPattern({std::string_view(file).substr(past)}, pass::RENDER) == nullptr);
    std::array<uint8_t, 8> self = {0, 0, 0, 0, 1, 0, 0, 0};  // +4: enabled
    std::array<const void*, 16> pass_vtable = {};
    pass_vtable[twattila::shadow_pass::internal::PASS_KIND_SLOT] = reinterpret_cast<const void*>(&StandInKind);
    std::array<StandInPass, 3> passes = {StandInPass{pass_vtable.data(), 5}, StandInPass{pass_vtable.data(), 0},
                                         StandInPass{pass_vtable.data(), 9}};
    pass::original_render = &StandInRender;
    pass::original_render_rome2 = &StandInRenderRome2;
    bool rome2 = false;              // the calls through Rome II's hook
    bool plugin_route = false;       // the calls through the 64-bit engine plugin's hook (7b)
    uint32_t epoch_bump_kind = UINT32_MAX;  // 7b: a registration between this kind's pass_begin and pass_end
    namespace link = twattila::attila64_plugin_link;
    namespace plugin = twattila::attila64_plugin;
    pass::searched = true;           // no search for empire.retail.dll in the test
    pass::binds_counted = true;
    pass::hooks.emplace_back();      // as installed (never installed here)
    // `shadow_view` false: the 64-bit loader's Shadow refresh rest frame (the shadow view not processed: no cascade
    // call).
    const auto frame = [&](bool row, bool casters_skipped, bool shadow_view = true) {
      twattila::shadow_pass::Update(row, casters_skipped, plugin_route);
      stand_in.calls.clear();
      stand_in.numbers = {};
      scene::internal::skipping_casters.store(true);  // the stage bound the sun's map
      const auto render = [&](StandInPass* drawn) {
        if (plugin_route) {
          // The plugin's pass hook (attila64_plugin/hooks.hpp) on an enabled node: the kind, pass_begin, then SKIP
          // returns, DRAW draws, MEASURED draws and calls pass_end.
          plugin::PassMeasure measure;
          const plugin::PassAction action = link::internal::CALLBACKS.pass_begin(drawn->kind, &measure);
          if (action == plugin::PASS_SKIP) return;
          StandInRender(self.data(), nullptr, nullptr, reinterpret_cast<uint8_t*>(drawn));
          if (drawn->kind == epoch_bump_kind) {
            link::internal::epoch.fetch_add(1);
          }
          if (action == plugin::PASS_DRAW_MEASURED) {
            link::internal::CALLBACKS.pass_end(drawn->kind, measure);
          }
        } else if (rome2) {
          pass::OnRenderRome2(self.data(), nullptr, reinterpret_cast<uint8_t*>(drawn));
        } else {
          pass::OnRender(self.data(), nullptr, nullptr, reinterpret_cast<uint8_t*>(drawn));
        }
      };
      if (shadow_view) {
        for (int cascade = 0; cascade < 4; ++cascade) render(&passes[0]);
      }
      render(&passes[2]);
      render(&passes[1]);
      return stand_in.calls;
    };
    const std::vector<std::pair<uint32_t, uint32_t>> every = {{5, 0}, {5, 1}, {5, 2}, {5, 3}, {9, 0}, {0, 0}};
    // Off, and on without the casters skipped: every call, nothing learned.
    for (int index = 0; index < 20; ++index) CHECK(frame(false, true) == every && frame(true, false) == every);
    CHECK(pass::kinds[5].sun_only == 0 && !pass::kinds[0].mixed);
    // On under the rays: 4 frames learn (16 cascade calls), then one cascade call a frame in turn, the others every call.
    for (int index = 0; index < 4; ++index) CHECK(frame(true, true) == every);
    CHECK(pass::kinds[5].sun_only == 16 && pass::kinds[0].mixed && !pass::kinds[9].mixed);
    std::array<uint32_t, 4> drawn_cascades = {};
    for (int index = 0; index < 40; ++index) {
      const auto calls = frame(true, true);
      CHECK(calls.size() == 3 && calls[0].first == 5 && calls[1] == (std::pair<uint32_t, uint32_t>{9, 0})
            && calls[2] == (std::pair<uint32_t, uint32_t>{0, 0}));
      CHECK(calls[0].second == pass::kinds[5].drawn_frames % 4);
      ++drawn_cascades[calls[0].second];
    }
    CHECK(std::ranges::all_of(drawn_cascades, [](uint32_t count) { return count == 10; }));
    // The 64-bit loader's Shadow refresh 2 (the shadow view rests every other frame): the kept call still turns over
    // every cascade (each 10 of 40 drawn frames; turning with the present count and taking a rest frame's 0 calls kept
    // call 0 only), the other kinds every call on both frames.
    drawn_cascades = {};
    for (int index = 0; index < 40; ++index) {
      const auto rest = frame(true, true, false);
      CHECK(rest.size() == 2 && rest[0] == (std::pair<uint32_t, uint32_t>{9, 0})
            && rest[1] == (std::pair<uint32_t, uint32_t>{0, 0}));
      const auto calls = frame(true, true);
      CHECK(calls.size() == 3 && calls[0].first == 5 && calls[1] == (std::pair<uint32_t, uint32_t>{9, 0}));
      ++drawn_cascades[calls[0].second];
    }
    CHECK(std::ranges::all_of(drawn_cascades, [](uint32_t count) { return count == 10; }));
    // The casters back (rays off): every call at the next frame.
    CHECK(frame(true, false) == every);
    // CONTROL: a cascade call that binds another target ends the skip for good.
    stand_in.other_bind_in_cascade = true;
    frame(true, true);
    stand_in.other_bind_in_cascade = false;
    CHECK(pass::kinds[5].mixed);
    for (int index = 0; index < 8; ++index) CHECK(frame(true, true) == every);
    // The sun's map made again (12-25, OLD51 S3: the next battle's, or another shadow quality's): learned anew over 4 frames, then the skip
    // again; the same map kept what it knew (the 8 frames above).
    const auto map = scene::internal::shadow_map.load();
    scene::internal::shadow_map.store(map + 0x40);
    for (int index = 0; index < 4; ++index) CHECK(frame(true, true) == every);
    CHECK(pass::kinds[5].sun_only == 16 && !pass::kinds[5].mixed);
    CHECK(frame(true, true).size() == 3);
    // A frame whose sun draw binds no map, and the same map again: still known.
    scene::internal::shadow_map.store(0);
    CHECK(frame(true, true).size() == 3);
    scene::internal::shadow_map.store(map + 0x40);
    CHECK(frame(true, true).size() == 3);
    scene::internal::shadow_map.store(map);
    // Rome II (+0x14b84a0, one argument): its pattern not in this DLL, once in Rome II's (when installed); the same
    // learning and turns through its hook.
    CHECK(tw::engine_tweaks::FindPattern({file}, pass::RENDER_ROME2) == nullptr);
    const char* rome2_status = "Rome II's DLL not found";
    if (std::ifstream rome2_stream(R"(C:\Program Files (x86)\Steam\steamapps\common\Total War Rome II\empire.retail.dll)", std::ios::binary);
        rome2_stream.good()) {
      const std::string rome2_file((std::istreambuf_iterator<char>(rome2_stream)), std::istreambuf_iterator<char>());
      const uint8_t* rome2_render = tw::engine_tweaks::FindPattern({rome2_file}, pass::RENDER_ROME2);
      CHECK(rome2_render != nullptr);
      CHECK(tw::engine_tweaks::FindPattern({std::string_view(rome2_file).substr(static_cast<size_t>(rome2_render - reinterpret_cast<const uint8_t*>(rome2_file.data())) + 1)},
                                           pass::RENDER_ROME2) == nullptr);
      CHECK(tw::engine_tweaks::FindPattern({rome2_file}, pass::RENDER) == nullptr);
      rome2_status = "Rome II's pattern once in its DLL (Attila's none there)";
    }
    pass::kinds = {};
    rome2 = true;
    for (int index = 0; index < 4; ++index) CHECK(frame(true, true) == every);
    CHECK(pass::kinds[5].sun_only == 16 && pass::kinds[0].mixed && !pass::kinds[9].mixed);
    drawn_cascades = {};
    for (int index = 0; index < 40; ++index) {
      const auto calls = frame(true, true);
      CHECK(calls.size() == 3 && calls[0].first == 5 && calls[0].second == pass::kinds[5].drawn_frames % 4);
      ++drawn_cascades[calls[0].second];
    }
    CHECK(std::ranges::all_of(drawn_cascades, [](uint32_t count) { return count == 10; }));
    CHECK(frame(false, true) == every);
    std::printf("7 Rome II: %s; through its one-argument hook the same learning and turns\n", rome2_status);
    // 7b. The 64-bit route: no hook of ours (Update told the plugin hooks the pass draw), the plugin's hook calling the
    //     add-on's callbacks (attila64_plugin_link.hpp): the same learning and turns, a refresh rest frame included;
    //     off: every call, nothing counted; a pass_end of another registration (epoch) learns nothing.
    pass::hooks.clear();
    pass::kinds = {};
    rome2 = false;
    plugin_route = true;
    for (int index = 0; index < 4; ++index) CHECK(frame(true, true) == every);
    CHECK(pass::kinds[5].sun_only == 16 && pass::kinds[0].mixed && !pass::kinds[9].mixed
          && pass::kinds[9].sun_only == 4);
    drawn_cascades = {};
    for (int index = 0; index < 40; ++index) {
      CHECK(frame(true, true, false).size() == 2);
      const auto calls = frame(true, true);
      CHECK(calls.size() == 3 && calls[0].first == 5 && calls[0].second == pass::kinds[5].drawn_frames % 4);
      ++drawn_cascades[calls[0].second];
    }
    CHECK(std::ranges::all_of(drawn_cascades, [](uint32_t count) { return count == 10; }));
    CHECK(frame(false, true) == every && pass::kinds[5].calls == 0);
    const uint32_t lone_sun_only = pass::kinds[9].sun_only;
    epoch_bump_kind = 9;
    CHECK(frame(true, true).size() == 3 && pass::kinds[9].sun_only == lone_sun_only);
    epoch_bump_kind = UINT32_MAX;
    CHECK(frame(true, true).size() == 3 && pass::kinds[9].sun_only == lone_sun_only + 1);
    // CONTROL: without the plugin's word Update keeps nothing active with no hook of ours: every call, nothing counted.
    plugin_route = false;
    twattila::shadow_pass::Update(true, true);
    CHECK(!pass::active.load());
    plugin_route = true;
    link::internal::CALLBACKS.before_pack();  // nothing pending: returns
    CHECK(!link::internal::callback_failed.load());
    std::printf(
        "7b 64-bit route: the same learning and turns through the plugin's callbacks (refresh rest frames too), "
        "a pass_end of another registration ignored; CONTROL: without the plugin's word nothing active\n");
    // 7c. The callbacks' registration on a block as the plugin publishes it: registered while a row is wanted and
    //     offered (a module reference held), the bits follow, a row changed after the plugin's init is not wanted,
    //     unregistered with the drain (reference released); a drain that runs out (a hook left inside) keeps the
    //     reference after 1 s; another add-on's callbacks are left alone and not tried again.
    link::Lookup(false);
    CHECK(link::Result() == link::Found::PENDING);
    link::Lookup(true);
    CHECK(link::Result() == link::Found::NOT_INSTALLED);
    plugin::Block block;
    block.rows_applied = plugin::RowBit(plugin::ROW_BONE_FLUSH) | plugin::RowBit(plugin::ROW_PASS_DRAW);
    block.status.store(plugin::STATUS_READY);
    const uint32_t both = block.rows_applied;
    // Not READY: nothing registered.
    link::internal::block = &block;
    link::Update(both, link::BATTLE_CORE_DEFAULT, link::RENDER_CORE_DEFAULT);
    CHECK(block.callbacks.load() == nullptr && block.hooks_wanted.load() == 0);
    link::internal::found.store(link::Found::READY);
    const uint32_t epoch_before = link::internal::epoch.load();
    link::Update(plugin::RowBit(plugin::ROW_PASS_DRAW), link::BATTLE_CORE_DEFAULT, link::RENDER_CORE_DEFAULT);
    CHECK(block.callbacks.load() == &link::internal::CALLBACKS
          && block.hooks_wanted.load() == plugin::RowBit(plugin::ROW_PASS_DRAW)
          && link::internal::module_reference != nullptr && link::internal::epoch.load() != epoch_before);
    uint32_t epoch_registered = link::internal::epoch.load();
    link::Update(both, link::BATTLE_CORE_DEFAULT, link::RENDER_CORE_DEFAULT);
    CHECK(block.hooks_wanted.load() == both && link::internal::epoch.load() == epoch_registered);
    // Batched Unit Capture's runs-here (S5a, rt_port_64 RS1): BONE_FLUSH registered and the last BeforePack on the
    // asking thread; the mirror follows every change (a shrink and Unregister clear it), the pack thread is forgotten
    // at Unregister. CONTROLS (mutation runs): without Unregister's mirror clear the last check fails; without its
    // pack-thread clear the check after the new registration ("false until its own first BeforePack") fails.
    const auto pack_elsewhere = [] { std::thread([] { link::internal::CALLBACKS.before_pack(); }).join(); };
    link::internal::CALLBACKS.before_pack();
    CHECK(link::UnitFlushRunsHere());
    pack_elsewhere();
    CHECK(!link::UnitFlushRunsHere());
    link::internal::CALLBACKS.before_pack();
    link::Update(plugin::RowBit(plugin::ROW_PASS_DRAW), link::BATTLE_CORE_DEFAULT, link::RENDER_CORE_DEFAULT);
    CHECK(!link::UnitFlushRunsHere());
    link::Update(plugin::RowBit(plugin::ROW_BONE_FLUSH), link::BATTLE_CORE_DEFAULT, link::RENDER_CORE_DEFAULT);
    CHECK(link::UnitFlushRunsHere());
    link::Update(0, link::BATTLE_CORE_DEFAULT, link::RENDER_CORE_DEFAULT);
    CHECK(!link::UnitFlushRunsHere());
    link::Update(plugin::RowBit(plugin::ROW_BONE_FLUSH), link::BATTLE_CORE_DEFAULT, link::RENDER_CORE_DEFAULT);
    CHECK(!link::UnitFlushRunsHere());  // a new registration: false until its own first BeforePack
    link::internal::CALLBACKS.before_pack();
    CHECK(link::UnitFlushRunsHere());
    link::Update(0, link::BATTLE_CORE_DEFAULT, link::RENDER_CORE_DEFAULT);
    link::internal::CALLBACKS.before_pack();  // a late pack on this thread after the stop
    CHECK(!link::UnitFlushRunsHere());
    link::Update(both, link::BATTLE_CORE_DEFAULT, link::RENDER_CORE_DEFAULT);
    CHECK(block.hooks_wanted.load() == both && link::internal::registered);
    // The row's core_wanted bit: only CORE_BATTLE changes (another part's bit kept), written once per change of the
    // row (an equal present writes nothing); a v1 block (no core_wanted) gets no write.
    block.core_wanted.store(plugin::CORE_BATTLE | plugin::CORE_RENDER);
    link::Update(both, false, link::RENDER_CORE_DEFAULT);
    CHECK(block.core_wanted.load() == plugin::CORE_RENDER);
    block.core_wanted.store(plugin::CORE_BATTLE | plugin::CORE_RENDER);
    link::Update(both, false, link::RENDER_CORE_DEFAULT);
    CHECK(block.core_wanted.load() == (plugin::CORE_BATTLE | plugin::CORE_RENDER));
    block.core_wanted.store(plugin::CORE_RENDER);
    link::Update(both, true, link::RENDER_CORE_DEFAULT);
    CHECK(block.core_wanted.load() == (plugin::CORE_BATTLE | plugin::CORE_RENDER));
    // Keep Render Core Free the same way: only CORE_RENDER changes, on and off (the battle part's bit and a bit no row
    // writes kept), an equal present writes nothing. The row Off first, so the next On is a change under either
    // RENDER_CORE_DEFAULT.
    link::Update(both, true, false);
    block.core_wanted.store(plugin::CORE_BATTLE | plugin::CORE_STEP);
    link::Update(both, true, true);
    CHECK(block.core_wanted.load() == (plugin::CORE_BATTLE | plugin::CORE_RENDER | plugin::CORE_STEP));
    block.core_wanted.store(plugin::CORE_RENDER);
    link::Update(both, true, true);
    CHECK(block.core_wanted.load() == plugin::CORE_RENDER);
    block.core_wanted.store(plugin::CORE_BATTLE | plugin::CORE_RENDER | plugin::CORE_STEP);
    link::Update(both, true, false);
    CHECK(block.core_wanted.load() == (plugin::CORE_BATTLE | plugin::CORE_STEP));
    block.core_wanted.store(plugin::CORE_STEP);
    link::Update(both, true, true);
    CHECK(block.core_wanted.load() == (plugin::CORE_RENDER | plugin::CORE_STEP));
    link::Update(both, true, false);
    CHECK(block.core_wanted.load() == plugin::CORE_STEP);
    // RenderCore=0 (the plugin's render word OFF_INI): no render write either way.
    block.render_core_status.store(plugin::CORE_OFF_INI);
    link::Update(both, true, true);
    CHECK(block.core_wanted.load() == plugin::CORE_STEP);
    block.core_wanted.store(plugin::CORE_BATTLE | plugin::CORE_RENDER);
    link::Update(both, true, false);
    CHECK(block.core_wanted.load() == (plugin::CORE_BATTLE | plugin::CORE_RENDER));
    block.render_core_status.store(0);
    link::Update(both, true, link::RENDER_CORE_DEFAULT);
    // Battle Hand-over (R-1866): shown, its default the plugin's (On); CORE_HAND_OVER_POINT written only while the
    // plugin offers ROW_HAND_OVER, only that bit, once per change of the row, so a saved Off clears the plugin's
    // default bit at the row's first present (nothing written yet); not measured (nullopt) leaves it alone.
    CHECK(link::HAND_OVER_ROW_MEASURED && link::HAND_OVER_DEFAULT);
    const auto hand_over_present = [&](std::optional<bool> hand_over) {
      link::Update(both, true, link::RENDER_CORE_DEFAULT, 0, link::BATTLE_STEP_DEFAULT, std::nullopt, hand_over);
    };
    block.core_wanted.store(plugin::CORE_WANTED_DEFAULT);
    hand_over_present(false);
    CHECK(block.core_wanted.load() == plugin::CORE_WANTED_DEFAULT);
    block.rows_applied |= plugin::RowBit(plugin::ROW_HAND_OVER);
    hand_over_present(false);
    CHECK(block.core_wanted.load() == (plugin::CORE_WANTED_DEFAULT & ~plugin::CORE_HAND_OVER_POINT));
    block.core_wanted.store(plugin::CORE_WANTED_DEFAULT);
    hand_over_present(false);
    CHECK(block.core_wanted.load() == plugin::CORE_WANTED_DEFAULT);
    block.core_wanted.store(plugin::CORE_STEP);
    hand_over_present(true);
    CHECK(block.core_wanted.load() == (plugin::CORE_STEP | plugin::CORE_HAND_OVER_POINT));
    block.core_wanted.store(plugin::CORE_WANTED_DEFAULT);
    hand_over_present(std::nullopt);
    CHECK(block.core_wanted.load() == plugin::CORE_WANTED_DEFAULT);
    block.rows_applied = both;
    block.core_wanted.store(plugin::CORE_BATTLE | plugin::CORE_RENDER);
    block.bytes = static_cast<uint32_t>(plugin::BlockBytes(1));
    link::Update(both, false, !link::RENDER_CORE_DEFAULT);
    CHECK(block.core_wanted.load() == (plugin::CORE_BATTLE | plugin::CORE_RENDER)
          && block.hooks_wanted.load() == both);
    block.bytes = sizeof(plugin::Block);
    block.rows_changed.store(plugin::RowBit(plugin::ROW_PASS_DRAW));
    link::Update(both, link::BATTLE_CORE_DEFAULT, link::RENDER_CORE_DEFAULT);
    CHECK(block.hooks_wanted.load() == plugin::RowBit(plugin::ROW_BONE_FLUSH)
          && block.callbacks.load() == &link::internal::CALLBACKS);
    block.rows_changed.store(0);
    link::Update(0, link::BATTLE_CORE_DEFAULT, link::RENDER_CORE_DEFAULT);
    CHECK(block.callbacks.load() == nullptr && block.hooks_wanted.load() == 0
          && link::internal::module_reference == nullptr);
    epoch_registered = link::internal::epoch.load();  // the last registration's (7c registered again since)
    link::Update(plugin::RowBit(plugin::ROW_BONE_FLUSH), link::BATTLE_CORE_DEFAULT, link::RENDER_CORE_DEFAULT);
    CHECK(block.callbacks.load() == &link::internal::CALLBACKS && link::internal::epoch.load() != epoch_registered);
    // A hook still inside for 50 ms: the wait ends when it leaves, the reference released.
    block.calls_in_flight.store(1);
    std::thread leaving([&block] {
      Sleep(50);
      block.calls_in_flight.store(0);
    });
    const ULONGLONG short_start = GetTickCount64();
    link::Update(0, link::BATTLE_CORE_DEFAULT, link::RENDER_CORE_DEFAULT);
    const ULONGLONG short_wait = GetTickCount64() - short_start;
    leaving.join();
    CHECK(short_wait >= 30 && short_wait < 1000 && block.callbacks.load() == nullptr
          && link::internal::module_reference == nullptr);
    link::Update(plugin::RowBit(plugin::ROW_BONE_FLUSH), link::BATTLE_CORE_DEFAULT, link::RENDER_CORE_DEFAULT);
    CHECK(block.callbacks.load() == &link::internal::CALLBACKS);
    block.calls_in_flight.store(1);
    const ULONGLONG drain_start = GetTickCount64();
    link::Update(0, link::BATTLE_CORE_DEFAULT, link::RENDER_CORE_DEFAULT);
    CHECK(GetTickCount64() - drain_start >= 1000 && block.callbacks.load() == nullptr
          && link::internal::module_reference != nullptr);
    block.calls_in_flight.store(0);
    FreeLibrary(std::exchange(link::internal::module_reference, nullptr));
    constexpr plugin::Callbacks OTHER_ADDON = {};
    block.callbacks.store(&OTHER_ADDON);
    link::Update(both, link::BATTLE_CORE_DEFAULT, link::RENDER_CORE_DEFAULT);
    link::Update(both, link::BATTLE_CORE_DEFAULT, link::RENDER_CORE_DEFAULT);
    CHECK(block.callbacks.load() == &OTHER_ADDON && block.hooks_wanted.load() == 0 && !link::internal::registered
          && link::internal::lost && link::internal::module_reference == nullptr);
    link::Uninstall();
    CHECK(!link::internal::lost && block.callbacks.load() == &OTHER_ADDON && link::Result() == link::Found::DETACHED
          && link::internal::block == &block);
    // A present after the detach (still in flight): no lookup, nothing registered again; the next attach looks up
    // again.
    block.callbacks.store(nullptr);
    link::Lookup(true);
    link::Update(both, link::BATTLE_CORE_DEFAULT, link::RENDER_CORE_DEFAULT);
    CHECK(link::Result() == link::Found::DETACHED && block.callbacks.load() == nullptr
          && block.hooks_wanted.load() == 0);
    link::internal::block = nullptr;
    link::Install();
    CHECK(link::Result() == link::Found::PENDING);
    // After a detach the next READY's first present writes the battle row's bit again, and the render row's only off
    // its default: at it, the plugin's own bit (its RenderCore key) stays until the row changes. Faster Battle Step's
    // CORE_STEP is written at that first present too (the add-on owns it, Off included): these 3-argument calls pass
    // its default (step_default_bit; the stores leave the bit clear, so the write shows), the 5-argument one the other
    // value.
    const uint32_t render_default_bit = (link::RENDER_CORE_DEFAULT ? plugin::CORE_RENDER : 0u);
    const uint32_t render_other_bit = plugin::CORE_RENDER ^ render_default_bit;
    const uint32_t step_default_bit = (link::BATTLE_STEP_DEFAULT ? plugin::CORE_STEP : 0u);
    const uint32_t step_other_bit = plugin::CORE_STEP ^ step_default_bit;
    link::internal::block = &block;
    link::internal::found.store(link::Found::READY);
    block.core_wanted.store(plugin::CORE_BATTLE | render_other_bit | step_other_bit);
    link::Update(0, false, link::RENDER_CORE_DEFAULT);
    CHECK(block.core_wanted.load() == (render_other_bit | step_default_bit));
    link::Update(0, false, !link::RENDER_CORE_DEFAULT);
    link::Update(0, false, link::RENDER_CORE_DEFAULT);
    CHECK(block.core_wanted.load() == (render_default_bit | step_default_bit));
    link::Update(0, false, link::RENDER_CORE_DEFAULT, 0, !link::BATTLE_STEP_DEFAULT);
    CHECK(block.core_wanted.load() == (render_default_bit | step_other_bit));
    link::Uninstall();
    link::Install();
    link::internal::found.store(link::Found::READY);
    block.core_wanted.store(plugin::CORE_BATTLE | render_default_bit | step_other_bit);
    link::Update(0, true, !link::RENDER_CORE_DEFAULT);
    CHECK(block.core_wanted.load() == (plugin::CORE_BATTLE | render_other_bit | step_default_bit));
    // Multithreaded Collisions (PK8 Stage B step 6), ROW_CONTACT_SPLIT offered: while the row is hidden (nullopt,
    // the 3- and 5-argument calls) CORE_SPLIT is not written at the first present or later, either polarity (a batch
    // arm's ContactSplit=1 / 0 holds); shown, the bit follows the row once per change; not offered, never written.
    const uint32_t split_row = plugin::RowBit(plugin::ROW_CONTACT_SPLIT);
    block.rows_applied |= split_row;
    for (const uint32_t split_bit : {0u, plugin::CORE_SPLIT}) {
      link::Uninstall();
      link::Install();
      link::internal::found.store(link::Found::READY);
      block.core_wanted.store(plugin::CORE_BATTLE | split_bit);
      link::Update(0, true, link::RENDER_CORE_DEFAULT);
      CHECK((block.core_wanted.load() & plugin::CORE_SPLIT) == split_bit);
      link::Update(0, false, link::RENDER_CORE_DEFAULT, 0, link::BATTLE_STEP_DEFAULT);
      CHECK((block.core_wanted.load() & plugin::CORE_SPLIT) == split_bit);
      link::Update(0, true, link::RENDER_CORE_DEFAULT, 0, !link::BATTLE_STEP_DEFAULT, std::nullopt);
      CHECK((block.core_wanted.load() & plugin::CORE_SPLIT) == split_bit);
    }
    link::Uninstall();
    link::Install();
    link::internal::found.store(link::Found::READY);
    block.core_wanted.store(plugin::CORE_BATTLE);
    link::Update(0, true, link::RENDER_CORE_DEFAULT, 0, link::BATTLE_STEP_DEFAULT, true);
    CHECK(block.core_wanted.load() == (plugin::CORE_BATTLE | step_default_bit | plugin::CORE_SPLIT));
    block.core_wanted.fetch_and(~plugin::CORE_SPLIT);
    link::Update(0, true, link::RENDER_CORE_DEFAULT, 0, link::BATTLE_STEP_DEFAULT, true);
    CHECK((block.core_wanted.load() & plugin::CORE_SPLIT) == 0);
    block.core_wanted.fetch_or(plugin::CORE_SPLIT);
    link::Update(0, true, link::RENDER_CORE_DEFAULT, 0, link::BATTLE_STEP_DEFAULT, false);
    CHECK(block.core_wanted.load() == (plugin::CORE_BATTLE | step_default_bit));
    link::Uninstall();
    link::Install();
    block.rows_applied &= ~split_row;
    link::internal::found.store(link::Found::READY);
    for (const bool split_on : {true, false}) {
      block.core_wanted.store(plugin::CORE_BATTLE | (split_on ? 0u : plugin::CORE_SPLIT));
      link::Update(0, true, link::RENDER_CORE_DEFAULT, 0, link::BATTLE_STEP_DEFAULT, split_on);
      CHECK((block.core_wanted.load() & plugin::CORE_SPLIT) == (split_on ? 0u : plugin::CORE_SPLIT));
    }
    link::Uninstall();
    link::internal::block = nullptr;
    link::Install();
    CHECK(link::Result() == link::Found::PENDING);
    std::printf(
        "7c callbacks: the lookup final at the last try, registered while READY, wanted and offered, bits follow, a "
        "changed row not wanted, unregistered and drained (a hook leaving after 50 ms ends the wait); a drain past "
        "1 s keeps the reference; another add-on's callbacks left alone; after the detach nothing registers; Keep "
        "Battle Core Free writes only CORE_BATTLE, once per change, none on a v1 block, again after a detach; Keep "
        "Render Core Free only CORE_RENDER, on and off, none with RenderCore=0 or on a v1 block, its first present only "
        "off its default; Multithreaded Collisions hidden: CORE_SPLIT untouched either way, shown: set / cleared once "
        "per change, not offered: untouched; Battle Hand-over shown, default On: CORE_HAND_OVER_POINT cleared by a "
        "saved Off at its first present and set by On, once per change, not offered or not measured: untouched; "
        "Batched Unit Capture's runs-here: BONE_FLUSH registered and the last "
        "BeforePack on this thread (another thread, a shrink, Unregister, a new registration before its first pack and "
        "a late pack after the stop: false)\n");
    // 7d. The engine values on the port (FindTweaks, MirrorRestartValues): each Tweak gets the plugin's checked value
    //     (live: the game's address; restart-only: an add-on cell at the default), a refused one none (the warning line);
    //     the mirror writes [Attila64Plugin.Values] clamped to tweaks.h's range, read once, written on a change with one
    //     line per write; the pending notes (plan 2.3's four cases, Loader Frame Cap's); a v1 block; Uninstall.
    {
      const auto lines = [](std::string_view text) {
        return std::ranges::count_if(logged, [text](const std::string& line) { return line.find(text) != std::string::npos; });
      };
      const auto key = [](std::string_view name) {
        const auto found = config.find(std::format("Attila64Plugin.Values|{}", name));
        return (found == config.end() ? std::string("absent") : found->second);
      };
      float live_value = 2.f;
      float wrong_kind_value = 1.f;
      std::array<plugin::TweakSlot, 10> slots = {
          plugin::TweakSlot{.name = "LIVE_FLOAT", .value_address = reinterpret_cast<uintptr_t>(&live_value),
                            .default_bits = std::bit_cast<uint32_t>(2.f), .written_bits = std::bit_cast<uint32_t>(2.f),
                            .type = plugin::TWEAK_FLOAT, .verdict = plugin::VERDICT_OK},
          plugin::TweakSlot{.name = "ABSENT_ONE", .verdict = plugin::VERDICT_ABSENT},
          plugin::TweakSlot{.name = "CHANGED_ONE", .type = plugin::TWEAK_FLOAT, .verdict = plugin::VERDICT_CHANGED},
          plugin::TweakSlot{.name = "WRONG_KIND", .value_address = reinterpret_cast<uintptr_t>(&wrong_kind_value),
                            .type = plugin::TWEAK_BOOL, .verdict = plugin::VERDICT_OK},
          plugin::TweakSlot{.name = "SOUND_DEFAULT_BUFFER_SIZE_IN_KB", .default_bits = 0x5da4, .written_bits = 0x5da4,
                            .type = plugin::TWEAK_UINT, .verdict = plugin::VERDICT_OK, .restart_only = 1,
                            .restart_state = plugin::RESTART_APPLIED},
          plugin::TweakSlot{.name = "SOUND_DEFAULT_BUFFER_LOW_RATIO", .default_bits = 0x3f666666,
                            .written_bits = 0x3f666666, .type = plugin::TWEAK_FLOAT, .verdict = plugin::VERDICT_OK,
                            .restart_only = 1, .restart_state = plugin::RESTART_APPLIED},
          plugin::TweakSlot{.name = "CHANGED_TWO", .type = plugin::TWEAK_FLOAT, .verdict = plugin::VERDICT_CHANGED},
          // A restart-only value of another type than this add-on's range for it.
          plugin::TweakSlot{.name = "SOUND_LOWER_ENGINE_DEFAULT_BUFFER_SIZE_IN_KB", .type = plugin::TWEAK_INT,
                            .verdict = plugin::VERDICT_OK, .restart_only = 1, .restart_state = plugin::RESTART_APPLIED},
          // A restart-only value this start applied from its saved key, in an option with a refused value.
          plugin::TweakSlot{.name = "SOUND_WAVEFILE_BUFFER_SIZE_IN_KB", .default_bits = 0x15800, .written_bits = 0x20000,
                            .type = plugin::TWEAK_UINT, .verdict = plugin::VERDICT_OK, .restart_only = 1,
                            .restart_state = plugin::RESTART_APPLIED},
          plugin::TweakSlot{.name = "CHANGED_THREE", .type = plugin::TWEAK_FLOAT, .verdict = plugin::VERDICT_CHANGED},
      };
      plugin::TweakSlot& memory_slot = slots[4];
      tw::engine_tweaks::Option live = {.scale = 1.5f, .tweaks = {{.name = "LIVE_FLOAT"}}};
      tw::engine_tweaks::Option others = {
          .tweaks = {{.name = "CHANGED_ONE"}, {.name = "WRONG_KIND"}, {.name = "ABSENT_ONE"}, {.name = "NOT_LISTED"}}};
      tw::engine_tweaks::Option memory = {.scale = 2.f,
                                          .tweaks = {{.name = "SOUND_DEFAULT_BUFFER_SIZE_IN_KB", .integer = true}}};
      tw::engine_tweaks::Option ratio = {.tweaks = {{.name = "SOUND_DEFAULT_BUFFER_LOW_RATIO"}}};
      // Two values, one refused: neither applied (the row hides).
      tw::engine_tweaks::Option half = {.scale = 2.f, .tweaks = {{.name = "LIVE_FLOAT"}, {.name = "CHANGED_TWO"}}};
      tw::engine_tweaks::Option lower = {
          .tweaks = {{.name = "SOUND_LOWER_ENGINE_DEFAULT_BUFFER_SIZE_IN_KB", .integer = true}}};
      // A restart value and a refused one: neither, and its restart cell cleared (its saved key kept, no note).
      tw::engine_tweaks::Option saved = {
          .scale = 2.f, .tweaks = {{.name = "SOUND_WAVEFILE_BUFFER_SIZE_IN_KB", .integer = true}, {.name = "CHANGED_THREE"}}};
      std::array<tw::engine_tweaks::Option*, 7> options = {&live, &others, &memory, &ratio, &half, &lower, &saved};
      bool values_found = true;  // the add-on's graphics_found after FindTweaks: Update only applies
      renodx::utils::settings::Setting values_status;
      const auto present = [&](bool loader_frame_cap) {
        tw::engine_tweaks::Update(L"empire.retail.dll", options, nullptr, &values_found, &values_status);
        link::MirrorRestartValues(loader_frame_cap, 0, false, true);
      };
      plugin::Block values_block;
      values_block.status.store(plugin::STATUS_READY);
      values_block.tweaks = slots.data();
      values_block.tweak_count = static_cast<uint32_t>(slots.size());
      values_block.tweaks_status.store(plugin::TWEAKS_PENDING);
      link::internal::block = &values_block;
      link::internal::found.store(link::Found::READY);
      config.clear();
      config["Attila64Plugin.Values|SOUND_WAVEFILE_BUFFER_SIZE_IN_KB"] = "00020000";
      logged.clear();
      // The plugin's check pending: not found yet.
      CHECK(!link::FindTweaks(options) && !link::TweaksFound());
      values_block.tweaks_status.store(plugin::TWEAKS_READY);
      CHECK(link::FindTweaks(options) && link::TweaksFound());
      CHECK(live.tweaks[0].value == &live_value && memory.tweaks[0].value != nullptr
            && *static_cast<const uint32_t*>(memory.tweaks[0].value) == 0x5da4 && ratio.tweaks[0].value != nullptr
            && std::ranges::all_of(others.tweaks, [](const auto& tweak) { return tweak.value == nullptr; })
            && half.tweaks[0].value == nullptr && half.tweaks[1].value == nullptr && lower.tweaks[0].value == nullptr
            && saved.tweaks[0].value == nullptr && saved.tweaks[1].value == nullptr
            && link::internal::restart_values[8].slot == nullptr);
      CHECK(link::OptionsRefused() && logged.size() == 1
            && lines("engine options not turned on: rows 0x0, values CHANGED_ONE, WRONG_KIND, CHANGED_TWO, "
                     "SOUND_LOWER_ENGINE_DEFAULT_BUFFER_SIZE_IN_KB, CHANGED_THREE")
                   == 1);
      // The values: live scaled in the game's memory, the restart cell scaled; the mirror writes the changed key only,
      // one line, the frame cap key absent and off (no write).
      logged.clear();
      present(false);
      CHECK(live_value == 3.f && wrong_kind_value == 1.f
            && *static_cast<const uint32_t*>(memory.tweaks[0].value) == 0xbb48);
      CHECK(key("SOUND_DEFAULT_BUFFER_SIZE_IN_KB") == "0000bb48" && key("SOUND_DEFAULT_BUFFER_LOW_RATIO") == "absent"
            && key("SolFrameCap") == "absent" && key("SOUND_WAVEFILE_BUFFER_SIZE_IN_KB") == "00020000"
            && config.size() == 2 && logged.size() == 1
            && lines("engine value SOUND_DEFAULT_BUFFER_SIZE_IN_KB: 0xbb48 at the next start (this start: 0x5da4)") == 1);
      CHECK(link::ValuesPending() && !link::SolFrameCapPending());
      // The next present: nothing written, no line.
      logged.clear();
      present(false);
      CHECK(logged.empty() && config.size() == 2 && link::ValuesPending());
      // The clamp: tweaks.h's range (a hand-edited slider): above the top, a float's NaN to the low end, above the top.
      memory.scale = 10.f;
      present(false);
      CHECK(key("SOUND_DEFAULT_BUFFER_SIZE_IN_KB") == "00017690" && logged.size() == 1);
      ratio.scale = std::nanf("");
      present(false);
      CHECK(key("SOUND_DEFAULT_BUFFER_LOW_RATIO") == "3ee66666" && logged.size() == 2);
      ratio.scale = 5.f;
      present(false);
      CHECK(key("SOUND_DEFAULT_BUFFER_LOW_RATIO") == "3f7fbe77" && logged.size() == 3
            && lines("engine value SOUND_DEFAULT_BUFFER_LOW_RATIO: 0x3f7fbe77 at the next start (this start: 0x3f666666)")
                   == 1);
      // Plan 2.3's four cases. Both back at the game's default: equal to what this start applied, no note.
      memory.scale = 1.f;
      ratio.scale = 1.f;
      present(false);
      CHECK(key("SOUND_DEFAULT_BUFFER_SIZE_IN_KB") == "00005da4" && key("SOUND_DEFAULT_BUFFER_LOW_RATIO") == "3f666666"
            && !link::ValuesPending());
      // (1) This start applied 2x, the row now 1x: the note.
      memory_slot.written_bits = 0xbb48;
      present(false);
      CHECK(link::ValuesPending());
      // (2) The row at 2x again, equal to this start: no note.
      memory.scale = 2.f;
      present(false);
      CHECK(!link::ValuesPending());
      // (3) Out of range at this start (the plugin kept the default), the row at the default: the note.
      memory.scale = 1.f;
      memory_slot.written_bits = 0x5da4;
      memory_slot.restart_state = plugin::RESTART_OUT_OF_RANGE;
      present(false);
      CHECK(link::ValuesPending());
      // (4) Not on DX11 (not applied): the note.
      memory_slot.restart_state = plugin::RESTART_NOT_DX11;
      present(false);
      CHECK(link::ValuesPending());
      memory_slot.restart_state = plugin::RESTART_APPLIED;
      present(false);
      CHECK(!link::ValuesPending());
      // Loader Frame Cap: on writes 1 (one line) and is pending (this start read none); off again writes 0, not pending;
      // a start that read 1 with the row off: pending.
      logged.clear();
      present(true);
      CHECK(key("SolFrameCap") == "1" && logged.size() == 1
            && lines("engine value SolFrameCap: 0x1 at the next start (this start: 0x0)") == 1
            && link::SolFrameCapPending());
      present(true);
      CHECK(logged.size() == 1 && link::SolFrameCapPending());
      present(false);
      CHECK(key("SolFrameCap") == "0" && logged.size() == 2 && !link::SolFrameCapPending());
      link::internal::sol_frame_cap_at_start = true;
      present(false);
      CHECK(link::SolFrameCapPending());
      present(true);
      CHECK(!link::SolFrameCapPending());
      link::internal::sol_frame_cap_at_start = false;
      present(false);
      // Hand-edited text read as the plugin reads it (ProfileInt): `+1` and `0x1` are this start's 1, written back as
      // the row's 0 and pending; `0X1` is 0 (no such prefix), written back, not pending.
      for (const auto& [text, start_line, pending] :
           {std::tuple{"+1", "engine value SolFrameCap: 0x0 at the next start (this start: 0x1)", true},
            std::tuple{"0x1", "engine value SolFrameCap: 0x0 at the next start (this start: 0x1)", true},
            std::tuple{"0X1", "engine value SolFrameCap: 0x0 at the next start (this start: 0x0)", false}}) {
        config["Attila64Plugin.Values|SolFrameCap"] = text;
        link::internal::sol_frame_cap_mirrored.reset();
        link::internal::sol_frame_cap_at_start.reset();
        logged.clear();
        present(false);
        CHECK(key("SolFrameCap") == "0" && logged.size() == 1 && lines(start_line) == 1
              && link::SolFrameCapPending() == pending);
      }
      link::internal::sol_frame_cap_at_start = false;
      present(false);
      // A key not 8 hex digits (hand-edited) is written again at the next find; a valid equal one is not.
      config["Attila64Plugin.Values|SOUND_DEFAULT_BUFFER_SIZE_IN_KB"] = "5da4";
      logged.clear();
      CHECK(link::FindTweaks(options));
      logged.clear();
      present(false);
      CHECK(key("SOUND_DEFAULT_BUFFER_SIZE_IN_KB") == "00005da4" && logged.size() == 1
            && lines("SOUND_DEFAULT_BUFFER_SIZE_IN_KB") == 1);
      // Tweaks=0 (NONE): found, no values, nothing refused.
      values_block.tweaks_status.store(plugin::TWEAKS_NONE);
      logged.clear();
      CHECK(link::FindTweaks(options) && live.tweaks[0].value == nullptr && memory.tweaks[0].value == nullptr
            && !link::internal::tweaks_refused.load() && logged.empty());
      // T12 (d_sound_1208): the sound guard row tried and refused raises no note (KNOWN_ROWS leaves it out); another
      // known row refused beside it still does, and not once that row is offered.
      values_block.rows_tried = plugin::RowBit(plugin::ROW_SOUND_GUARD);
      CHECK(!link::OptionsRefused() && (link::internal::KNOWN_ROWS & plugin::RowBit(plugin::ROW_SOUND_GUARD)) == 0);
      values_block.rows_tried |= plugin::RowBit(plugin::ROW_LIST_WARM);
      CHECK(link::OptionsRefused());
      values_block.rows_applied = plugin::RowBit(plugin::ROW_LIST_WARM);
      CHECK(!link::OptionsRefused());
      // R-1866: the hand-over row, shown since its batch, is a known row: tried and refused, it raises the note.
      values_block.rows_tried |= plugin::RowBit(plugin::ROW_HAND_OVER);
      CHECK((link::internal::KNOWN_ROWS & plugin::RowBit(plugin::ROW_HAND_OVER)) != 0 && link::OptionsRefused());
      values_block.rows_tried = 0;
      values_block.rows_applied = 0;
      // A v1 block: found, no values, no mirror writes.
      values_block.tweaks_status.store(plugin::TWEAKS_READY);
      values_block.bytes = static_cast<uint32_t>(plugin::BlockBytes(1));
      const size_t keys_before = config.size();
      CHECK(link::FindTweaks(options) && live.tweaks[0].value == nullptr && memory.tweaks[0].value == nullptr);
      present(true);
      CHECK(config.size() == keys_before && key("SolFrameCap") == "0" && logged.empty());
      values_block.bytes = sizeof(plugin::Block);
      CHECK(key("SOUND_WAVEFILE_BUFFER_SIZE_IN_KB") == "00020000");
      // Uninstall: found, refused and pending states reset; the next READY finds the values again.
      CHECK(link::FindTweaks(options) && link::TweaksFound());
      memory.scale = 2.f;
      present(true);
      CHECK(link::ValuesPending() && link::SolFrameCapPending());
      link::Uninstall();
      CHECK(!link::TweaksFound() && !link::ValuesPending() && !link::SolFrameCapPending()
            && !link::internal::tweaks_refused.load() && !link::internal::sol_frame_cap_mirrored.has_value());
      // The add-on's detach asks after it which values are this image's cells (left out of the values kept for the next one).
      CHECK(link::IsRestartCell(memory.tweaks[0].value) && link::IsRestartCell(ratio.tweaks[0].value)
            && live.tweaks[0].value == &live_value && !link::IsRestartCell(live.tweaks[0].value) && !link::IsRestartCell(nullptr));
      link::internal::block = nullptr;
      link::Install();
      CHECK(link::Result() == link::Found::PENDING && !link::FindTweaks(options));
      std::printf(
          "7d engine values: pending check not found; live and restart values matched (absent / changed / wrong type "
          "/ unlisted / a range of another type none, the refused named once; an option with one refused: none of "
          "its values, nothing applied, its restart cell cleared: a saved key kept, no note); the mirror writes a changed key once with one line, clamped (top, "
          "NaN low, float top); plan 2.3's four pending cases; Loader Frame Cap pending / not pending; a bad key "
          "rewritten; Tweaks=0 and a v1 block without values; T12 the sound guard refused: no note (another known "
          "row: the note; the hand-over row, measured, is one); Uninstall resets\n");
    }
    // 7e. The start files' reader (Sol's settings_get, S28 picker.c:54-70): the last line of a name counts, the name in
    //     either case and followed by '=', the value not trimmed and cut at CR / LF; no file or no line: none. The
    //     add-on's FrameBridge test (FrameBridgeOff: the last addon= line starting with "off" in either case) and the
    //     lines walk.
    {
      namespace start_files = twattila::start_files;
      const std::filesystem::path folder =
          std::filesystem::temp_directory_path() / std::format("renodx_start_files_{}", GetCurrentProcessId());
      std::filesystem::create_directories(folder);
      const auto write = [&folder](const char* name, std::string_view text) {
        std::ofstream(folder / name, std::ios::binary) << text;
        return folder / name;
      };
      const std::filesystem::path settings = write(
          "settings.txt",
          "Task_Waits=fast\r\ninterface_size=150\ntask_waits=Fast\r\nshadow_refresh=2\rx\nupscalingx=1\nupscaling\n"
          "perf_fix= 0 \nflag_wave=\n");
      CHECK(start_files::Value(settings, "task_waits") == "Fast" && start_files::Value(settings, "TASK_WAITS") == "Fast");
      CHECK(start_files::Value(settings, "interface_size") == "150" && start_files::Value(settings, "shadow_refresh") == "2");
      CHECK(start_files::Value(settings, "perf_fix") == " 0 " && start_files::Value(settings, "flag_wave") == "");
      CHECK(!start_files::Value(settings, "upscaling").has_value() && !start_files::Value(settings, "theme").has_value());
      CHECK(!start_files::Value(folder / "none.txt", "addon").has_value());
      CHECK(start_files::StartsWithNoCase("ADDON=OFF", "addon=off") && start_files::StartsWithNoCase("Off", "off")
            && !start_files::StartsWithNoCase("of", "off") && !start_files::StartsWithNoCase("on", "off"));
      // FrameBridge's settings.txt (the add-on's FrameBridgeOff): as the loader writes it, hand-edited, a mixed file
      // the loader leaves alone (its last addon= line is the tick), without the line, and no file.
      CHECK(start_files::FrameBridgeOff(write("fb_off.txt", "addon=off\r\nsuper_resolution=dlss\r\n")));
      CHECK(start_files::FrameBridgeOff(write("fb_upper.txt", "frame_generation=on\nADDON=OFF\n"))
            && start_files::FrameBridgeOff(write("fb_offx.txt", "addon=offx\n")));
      CHECK(start_files::FrameBridgeOff(write("fb_mixed_off.txt", "addon=on\naddon=off\n"))
            && !start_files::FrameBridgeOff(write("fb_mixed_on.txt", "addon=off\naddon=on\n")));
      CHECK(!start_files::FrameBridgeOff(write("fb_on.txt", "addon=on\r\n"))
            && !start_files::FrameBridgeOff(write("fb_of.txt", "addon=of\n"))
            && !start_files::FrameBridgeOff(write("fb_none.txt", "x=1\n"))
            && !start_files::FrameBridgeOff(folder / "none.txt"));
      std::vector<std::string> lines_seen;
      start_files::ForEachLine(write("perffix64.log", "01:37:48.419 flag wave: on (a pack)\r\nlast"),
                               [&lines_seen](std::string_view line) { lines_seen.emplace_back(line); });
      CHECK(lines_seen.size() == 2 && lines_seen[0] == "01:37:48.419 flag wave: on (a pack)" && lines_seen[1] == "last");
      std::filesystem::remove_all(folder);
      std::printf(
          "7e start files: the last line of a name counts (either case, '=' next), the value as written (CR / LF cut, "
          "not trimmed); no line / no file: none; FrameBridge's addon=off in either case; lines walked in order\n");
    }
    // 7f. The scale rows on the port (PublishScales, Shadow Map Size's mirror): a scale stored only when it changed, its
    //     scales_active bit while it is not neutral and its row is offered (a row not offered: no bit, the scale still
    //     stored; the grass scales 19-21 by ROW_GRASS alone, 18 by ROW_CAMPAIGN_TREES, the sprite scales 22-23 by
    //     ROW_SPRITES, a sprite scale not finite and above 0 sent as 0), one line per change of the
    //     bits, nothing on a v1 block; the plugin's notices logged once per new bit; ShadowMapSize written clamped, one
    //     line per write, its own pending flag against the key this start read (out of range: the game's sizes), only while its row is
    //     offered; the scales kept at the detach.
    {
      const auto lines = [](std::string_view text) {
        return std::ranges::count_if(logged, [text](const std::string& line) { return line.find(text) != std::string::npos; });
      };
      const auto shadow_key = [] {
        const auto found = config.find("Attila64Plugin.Values|ShadowMapSize");
        return (found == config.end() ? std::string("absent") : found->second);
      };
      plugin::Block scale_block;
      scale_block.status.store(plugin::STATUS_READY);
      for (uint32_t index = 0; index < plugin::SCALE_COUNT; ++index) {
        scale_block.scales[index].store(plugin::NEUTRAL_SCALES[index]);
      }
      scale_block.rows_applied = plugin::RowBit(plugin::ROW_UNIT_LOD) | plugin::RowBit(plugin::ROW_MODEL_DETAIL)
                                 | plugin::RowBit(plugin::ROW_SHADOW_MAP);
      scale_block.rows_tried = scale_block.rows_applied;
      link::internal::block = &scale_block;
      link::internal::found.store(link::Found::READY);
      config.clear();
      logged.clear();
      std::array<float, plugin::SCALE_COUNT> scales = plugin::NEUTRAL_SCALES;
      // Neutral: no bit, no line.
      link::PublishScales(scales);
      CHECK(scale_block.scales_active.load() == 0 && logged.empty());
      // Unit Detail 2x on foot soldiers and Model Detail 2x (its scale 1 / 4): bits 0 and 17, one line.
      scales[0] = 2.f;
      scales[plugin::SCALE_MODEL_DETAIL] = 0.25f;
      link::PublishScales(scales);
      CHECK(scale_block.scales[0].load() == 2.f && scale_block.scales[plugin::SCALE_MODEL_DETAIL].load() == 0.25f
            && scale_block.scales[1].load() == 1.f && scale_block.scales_active.load() == 0x20001 && logged.size() == 1
            && lines("engine scales active 0x20001") == 1);
      link::PublishScales(scales);
      CHECK(logged.size() == 1);
      // The unit shadows' 0 (casters skipped): bit 16; a grass scale (its row not applied here): stored, no bit.
      scales[16] = 0.f;
      scales[plugin::SCALE_GRASS_LOD] = 4.f;
      link::PublishScales(scales);
      CHECK(scale_block.scales[16].load() == 0.f && scale_block.scales[plugin::SCALE_GRASS_LOD].load() == 4.f
            && scale_block.scales_active.load() == 0x30001 && lines("engine scales active 0x30001") == 1);
      // Model Detail not offered (changed after the plugin; its hook may stay in): its bit clear, Unit Detail's kept.
      scale_block.rows_changed.store(plugin::RowBit(plugin::ROW_MODEL_DETAIL));
      link::PublishScales(scales);
      CHECK(scale_block.scales_active.load() == 0x10001 && lines("engine scales active 0x10001") == 1);
      scale_block.rows_changed.store(0);
      // Back to neutral: no bit, one line.
      scales = plugin::NEUTRAL_SCALES;
      link::PublishScales(scales);
      CHECK(scale_block.scales_active.load() == 0 && scale_block.scales[0].load() == 1.f
            && scale_block.scales[plugin::SCALE_GRASS_LOD].load() == 1.f && lines("engine scales active 0x0") == 1);
      // The grass and campaign tree rows (scales 18-21): Campaign Tree Detail 2x (18 = 4), Grass Detail Distance 2x
      // (19 = 4, 20 = 2) and Grass Density 1.5x (21). Their rows not applied: stored, no bit. ROW_GRASS_CELLS alone (it
      // reads ROW_GRASS's 19 and 20): no bit. ROW_GRASS: 19-21; ROW_CAMPAIGN_TREES: 18; ROW_GRASS changed after the
      // plugin: 18 alone; Grass Density alone: 21; back to neutral: none. (The fold's values and Campaign Tree Detail's
      // value rule live in addon.cpp: F7's plugin_grass, plugin_grass_tree and plugin_tree_refused.)
      {
        const uint32_t scale_rows = scale_block.rows_applied;
        scales[plugin::SCALE_CAMPAIGN_TREES] = 4.f;
        scales[plugin::SCALE_GRASS_LOD] = 4.f;
        scales[plugin::SCALE_GRASS_RADIUS] = 2.f;
        scales[plugin::SCALE_GRASS_DENSITY] = 1.5f;
        logged.clear();
        link::PublishScales(scales);
        CHECK(scale_block.scales[plugin::SCALE_CAMPAIGN_TREES].load() == 4.f
              && scale_block.scales[plugin::SCALE_GRASS_LOD].load() == 4.f
              && scale_block.scales[plugin::SCALE_GRASS_RADIUS].load() == 2.f
              && scale_block.scales[plugin::SCALE_GRASS_DENSITY].load() == 1.5f && scale_block.scales_active.load() == 0
              && logged.empty());
        scale_block.rows_applied |= plugin::RowBit(plugin::ROW_GRASS_CELLS);
        link::PublishScales(scales);
        CHECK(scale_block.scales_active.load() == 0 && logged.empty());
        scale_block.rows_applied |= plugin::RowBit(plugin::ROW_GRASS);
        link::PublishScales(scales);
        CHECK(scale_block.scales_active.load() == 0x380000 && lines("engine scales active 0x380000") == 1);
        scale_block.rows_applied |= plugin::RowBit(plugin::ROW_CAMPAIGN_TREES);
        link::PublishScales(scales);
        CHECK(scale_block.scales_active.load() == 0x3c0000 && lines("engine scales active 0x3c0000") == 1);
        scale_block.rows_changed.store(plugin::RowBit(plugin::ROW_GRASS));
        link::PublishScales(scales);
        CHECK(scale_block.scales_active.load() == 0x40000 && lines("engine scales active 0x40000") == 1);
        scale_block.rows_changed.store(0);
        scales[plugin::SCALE_CAMPAIGN_TREES] = 1.f;
        scales[plugin::SCALE_GRASS_LOD] = 1.f;
        scales[plugin::SCALE_GRASS_RADIUS] = 1.f;
        link::PublishScales(scales);
        CHECK(scale_block.scales_active.load() == 0x200000 && scale_block.scales[plugin::SCALE_GRASS_LOD].load() == 1.f
              && lines("engine scales active 0x200000") == 1);
        scales = plugin::NEUTRAL_SCALES;
        link::PublishScales(scales);
        CHECK(scale_block.scales_active.load() == 0 && scale_block.scales[plugin::SCALE_GRASS_DENSITY].load() == 1.f
              && logged.size() == 5);
        scale_block.rows_applied = scale_rows;
      }
      // The sprite rows (scales 22 and 23, ROW_SPRITES): Small Soldiers as Sprites at 54 (a 1080-pixel focal length /
      // Sprite Size 20) and Dead Unit Detail 0.5x. The row not applied (its rows hidden): stored, no bit, no line.
      // Applied: 22 and 23; changed after the plugin: none. A sprite scale not finite and above 0 (negative, NaN, +inf):
      // sent as 0, its neutral, Dead Unit Detail's bit alone; Small Soldiers as Sprites alone: 22; back to neutral:
      // none.
      {
        const uint32_t scale_rows = scale_block.rows_applied;
        const auto sprite_scale = [&] { return scale_block.scales[plugin::SCALE_SPRITE_DISTANCE].load(); };
        logged.clear();
        scales[plugin::SCALE_SPRITE_DISTANCE] = 54.f;
        scales[plugin::SCALE_DEAD_UNITS] = 0.5f;
        link::PublishScales(scales);
        CHECK(sprite_scale() == 54.f && scale_block.scales[plugin::SCALE_DEAD_UNITS].load() == 0.5f
              && scale_block.scales_active.load() == 0 && logged.empty());
        scale_block.rows_applied |= plugin::RowBit(plugin::ROW_SPRITES);
        link::PublishScales(scales);
        CHECK(scale_block.scales_active.load() == 0xc00000 && lines("engine scales active 0xc00000") == 1);
        scale_block.rows_changed.store(plugin::RowBit(plugin::ROW_SPRITES));
        link::PublishScales(scales);
        CHECK(scale_block.scales_active.load() == 0 && lines("engine scales active 0x0") == 1);
        scale_block.rows_changed.store(0);
        scales[plugin::SCALE_SPRITE_DISTANCE] = -54.f;
        link::PublishScales(scales);
        CHECK(sprite_scale() == 0.f && scale_block.scales_active.load() == 0x800000
              && lines("engine scales active 0x800000") == 1);
        scales[plugin::SCALE_SPRITE_DISTANCE] = std::numeric_limits<float>::quiet_NaN();
        link::PublishScales(scales);
        CHECK(sprite_scale() == 0.f && scale_block.scales_active.load() == 0x800000 && logged.size() == 3);
        scales[plugin::SCALE_SPRITE_DISTANCE] = std::numeric_limits<float>::infinity();
        link::PublishScales(scales);
        CHECK(sprite_scale() == 0.f && scale_block.scales_active.load() == 0x800000 && logged.size() == 3);
        scales[plugin::SCALE_SPRITE_DISTANCE] = 54.f;
        scales[plugin::SCALE_DEAD_UNITS] = 1.f;
        link::PublishScales(scales);
        CHECK(sprite_scale() == 54.f && scale_block.scales_active.load() == 0x400000
              && lines("engine scales active 0x400000") == 1);
        scales = plugin::NEUTRAL_SCALES;
        link::PublishScales(scales);
        CHECK(sprite_scale() == 0.f && scale_block.scales_active.load() == 0 && logged.size() == 5);
        scale_block.rows_applied = scale_rows;
      }
      // A v1 block: nothing stored.
      scale_block.bytes = static_cast<uint32_t>(plugin::BlockBytes(1));
      scales[0] = 3.f;
      link::PublishScales(scales);
      CHECK(scale_block.scales[0].load() == 1.f && scale_block.scales_active.load() == 0);
      scale_block.bytes = sizeof(plugin::Block);
      scales[0] = 1.f;
      // The notices: one line per new bit.
      logged.clear();
      scale_block.notices.fetch_or(plugin::NOTICE_REST_PACK);
      link::PublishScales(scales);
      link::PublishScales(scales);
      CHECK(logged.size() == 1 && lines("engine plugin notices 0x1 (soldiers did not fit the animation textures: yes, model table full: no)") == 1);
      scale_block.notices.fetch_or(plugin::NOTICE_MODEL_TABLE_FULL);
      link::PublishScales(scales);
      CHECK(logged.size() == 2 && lines("engine plugin notices 0x3 (soldiers did not fit the animation textures: yes, model table full: yes)") == 1);
      // Shadow Map Size: this start read 1 (4096). The row at 1: nothing written, not pending; at 2: written, one line,
      // pending (the audio note's flag stays clear); a row value past 3 (a hand-edited ReShade.ini): clamped to 3, the
      // game's 2048; back at 1. The steady shadow maps row is not offered here, and its key says so already.
      config["Attila64Plugin.Values|ShadowMapSize"] = "1";
      config["Attila64Plugin.Values|SteadyShadowMaps"] = "0";
      logged.clear();
      link::MirrorRestartValues(false, 1, false, true);
      CHECK(shadow_key() == "1" && logged.empty() && !link::ShadowMapSizePending());
      link::MirrorRestartValues(false, 2, false, true);
      CHECK(shadow_key() == "2" && logged.size() == 1
            && lines("engine value ShadowMapSize: 0x2 at the next start (this start: 0x1)") == 1
            && link::ShadowMapSizePending() && !link::ValuesPending() && !link::SolFrameCapPending());
      link::MirrorRestartValues(false, 7, false, true);
      CHECK(shadow_key() == "3" && logged.size() == 2 && link::ShadowMapSizePending());
      link::MirrorRestartValues(false, 1, false, true);
      CHECK(shadow_key() == "1" && logged.size() == 3 && !link::ShadowMapSizePending());
      // Its row not offered: the key left alone, no note.
      scale_block.rows_changed.store(plugin::RowBit(plugin::ROW_SHADOW_MAP));
      link::MirrorRestartValues(false, 2, false, true);
      CHECK(shadow_key() == "1" && logged.size() == 3 && !link::ShadowMapSizePending());
      scale_block.rows_changed.store(0);
      logged.resize(2);
      // Two Shadow Cascades Under Rays' key (S5e), the shadow map row offered: not wanted with the key absent: nothing
      // written; wanted: 1, one line; again: nothing; ended: 0 at once. Its row not offered: 0 whatever is asked.
      const auto cascades_key = [] {
        const auto found = config.find("Attila64Plugin.Values|ShadowCascades");
        return (found == config.end() ? std::string("absent") : found->second);
      };
      link::MirrorShadowCascades(false);
      CHECK(cascades_key() == "absent" && logged.size() == 2);
      link::MirrorShadowCascades(true);
      CHECK(cascades_key() == "1" && logged.size() == 3
            && lines("engine value ShadowCascades: 0x1 at the next start (this start: 0x0)") == 1);
      link::MirrorShadowCascades(true);
      CHECK(cascades_key() == "1" && logged.size() == 3);
      link::MirrorShadowCascades(false);
      CHECK(cascades_key() == "0" && logged.size() == 4 && lines("engine value ShadowCascades: 0x0 at the next start") == 1);
      link::MirrorShadowCascades(true);
      scale_block.rows_changed.store(plugin::RowBit(plugin::ROW_SHADOW_MAP));
      link::MirrorShadowCascades(true);
      CHECK(cascades_key() == "0" && logged.size() == 6 && lines("engine value ShadowCascades: 0x0 at the next start") == 2);
      scale_block.rows_changed.store(0);
      // A hand-edited key the plugin reads as 1 (hex, a sign): this start wrote the cascades, and the text is written
      // back as the row's 0; `0X1` is the plugin's 0 (no such prefix). A plain 1 with the row wanted: nothing written.
      for (const auto& [text, wanted, key_after, writes, start_line] :
           {std::tuple{"0x1", false, "0", 1, "(this start: 0x1)"}, std::tuple{"+1", false, "0", 1, "(this start: 0x1)"},
            std::tuple{"0X1", false, "0", 1, "(this start: 0x0)"}, std::tuple{"1", true, "1", 0, "(this start: 0x1)"},
            std::tuple{"1", false, "0", 1, "(this start: 0x1)"}}) {
        config["Attila64Plugin.Values|ShadowCascades"] = text;
        link::internal::shadow_cascades_mirrored.reset();
        link::internal::shadow_cascades_at_start.reset();
        logged.clear();
        link::MirrorShadowCascades(wanted);
        CHECK(cascades_key() == key_after && logged.size() == static_cast<size_t>(writes)
              && lines(std::string("engine value ShadowCascades: 0x0 at the next start ") + start_line) == writes);
      }
      // The detach: the mirror's state reset, the scales kept (a hook reads them for the process).
      scales[0] = 2.f;
      link::PublishScales(scales);
      link::MirrorRestartValues(false, 2, false, true);
      CHECK(link::ShadowMapSizePending());
      link::Uninstall();
      CHECK(!link::ShadowMapSizePending() && !link::internal::shadow_map_size_mirrored.has_value()
            && !link::internal::shadow_cascades_mirrored.has_value()
            && link::internal::notices_logged == 0 && scale_block.scales[0].load() == 2.f
            && scale_block.scales_active.load() == 1);
      // A start that read a key out of range (the plugin kept the game's sizes): the row at 0 is this start's; at 1
      // pending.
      link::internal::shadow_map_size_at_start.reset();
      config["Attila64Plugin.Values|ShadowMapSize"] = "5";
      link::internal::found.store(link::Found::READY);
      logged.clear();
      link::MirrorRestartValues(false, 0, false, true);
      CHECK(shadow_key() == "0" && lines("engine value ShadowMapSize: 0x0 at the next start (this start: 0x0)") == 1
            && !link::ShadowMapSizePending());
      link::MirrorRestartValues(false, 1, false, true);
      CHECK(shadow_key() == "1" && link::ShadowMapSizePending());
      // Automatic (0) with steady maps: at a start with the game's sizes pending, at one the plugin made 4096 (its
      // notice) not; and with the steady row taken out at the game's start (its code changed) never.
      config["Attila64Plugin.Values|ShadowMapSize"] = "0";
      for (const auto& [steady_out, made_bigger, pending] :
           {std::tuple{false, false, true}, std::tuple{false, true, false}, std::tuple{true, false, false}}) {
        config["Attila64Plugin.Values|SteadyShadowMaps"] = "0";
        link::internal::shadow_map_size_mirrored.reset();
        link::internal::shadow_map_size_at_start.reset();
        link::internal::steady_shadow_maps_read = false;
        scale_block.rows_applied |= plugin::RowBit(plugin::ROW_STEADY_SHADOWS);
        scale_block.rows_changed.store(steady_out ? plugin::RowBit(plugin::ROW_STEADY_SHADOWS) : 0);
        scale_block.notices.store(made_bigger ? plugin::NOTICE_STEADY_MAP_SIZE : 0);
        link::MirrorRestartValues(false, 0, true, true);
        CHECK(link::ShadowMapSizePending() == pending && shadow_key() == "0"
              && config["Attila64Plugin.Values|SteadyShadowMaps"] == (steady_out ? "0" : "1"));
      }
      scale_block.rows_applied &= ~plugin::RowBit(plugin::ROW_STEADY_SHADOWS);
      scale_block.rows_changed.store(0);
      scale_block.notices.store(0);
      config["Attila64Plugin.Values|SteadyShadowMaps"] = "0";
      link::internal::steady_shadow_maps_read = false;
      // Hand-edited text read as the plugin reads it (ProfileInt): `0x2` and `+2` are this start's 2, written back as
      // the row's 3 (the game's 2048) and pending.
      for (const char* text : {"0x2", "+2"}) {
        config["Attila64Plugin.Values|ShadowMapSize"] = text;
        link::internal::shadow_map_size_mirrored.reset();
        link::internal::shadow_map_size_at_start.reset();
        logged.clear();
        link::MirrorRestartValues(false, 3, false, true);
        CHECK(shadow_key() == "3" && logged.size() == 1
              && lines("engine value ShadowMapSize: 0x3 at the next start (this start: 0x2)") == 1
              && link::ShadowMapSizePending());
      }
      // A start the plugin saw as not DX11 (a restart-only value with a key: NOT_DX11): nothing patched, so the row at
      // the key's 1 is pending; the same value APPLIED: not pending.
      link::internal::shadow_map_size_at_start = 1;
      link::MirrorRestartValues(false, 1, false, true);
      CHECK(!link::ShadowMapSizePending());
      plugin::TweakSlot route_slot = {.name = "SOUND_DEFAULT_BUFFER_SIZE_IN_KB", .default_bits = 0x5da4,
                                      .written_bits = 0x5da4, .type = plugin::TWEAK_UINT, .verdict = plugin::VERDICT_OK,
                                      .restart_only = 1, .restart_state = plugin::RESTART_NOT_DX11};
      tw::engine_tweaks::Option route_option = {.tweaks = {{.name = "SOUND_DEFAULT_BUFFER_SIZE_IN_KB", .integer = true}}};
      std::array<tw::engine_tweaks::Option*, 1> route_options = {&route_option};
      scale_block.tweaks = &route_slot;
      scale_block.tweak_count = 1;
      scale_block.tweaks_status.store(plugin::TWEAKS_READY);
      CHECK(link::FindTweaks(route_options));
      // The cascades' key on such a start: the plugin read 1 and wrote nothing, so this start's is 0.
      config["Attila64Plugin.Values|ShadowCascades"] = "1";
      link::internal::shadow_cascades_mirrored.reset();
      link::internal::shadow_cascades_at_start.reset();
      logged.clear();
      link::MirrorShadowCascades(false);
      CHECK(cascades_key() == "0" && logged.size() == 1
            && lines("engine value ShadowCascades: 0x0 at the next start (this start: 0x0)") == 1);
      logged.clear();
      link::MirrorRestartValues(false, 1, false, true);
      CHECK(link::ShadowMapSizePending() && logged.empty());
      route_slot.restart_state = plugin::RESTART_APPLIED;
      link::MirrorRestartValues(false, 1, false, true);
      CHECK(!link::ShadowMapSizePending());
      // Faster Game CPU Code (its row offered; ShadowMapSize's key stays 1, the row's 1: no other line). This start read
      // the key absent (on), once: the row On writes nothing, not pending; Off writes 0 with one line, pending; a hand
      // edit after the read is not read again; On writes 1, not pending; not offered: nothing written, not pending.
      const std::string code_entry = "Attila64Plugin.Values|FasterGameCpuCode";
      const auto code_key = [&code_entry] {
        const auto found = config.find(code_entry);
        return (found == config.end() ? std::string("absent") : found->second);
      };
      // A start that reads the key anew (the detach keeps this start's key: reset by hand) with `text` in the file.
      const auto code_start = [&code_entry](const char* text) {
        link::Uninstall();
        link::internal::game_code_at_start.reset();
        link::internal::found.store(link::Found::READY);
        if (text == nullptr) {
          config.erase(code_entry);
        } else {
          config[code_entry] = text;
        }
        logged.clear();
      };
      scale_block.rows_applied |= plugin::RowBit(plugin::ROW_GAME_CODE);
      scale_block.rows_tried |= plugin::RowBit(plugin::ROW_GAME_CODE);
      logged.clear();
      link::MirrorRestartValues(false, 1, false, true);
      CHECK(code_key() == "absent" && logged.empty() && !link::GameCodePending()
            && link::internal::game_code_at_start == std::optional<bool>(true));
      link::MirrorRestartValues(false, 1, false, false);
      CHECK(code_key() == "0" && logged.size() == 1
            && lines("engine value FasterGameCpuCode: 0x0 at the next start (this start: 0x1)") == 1
            && link::GameCodePending() && !link::ShadowMapSizePending() && !link::SolFrameCapPending());
      config[code_entry] = "1";
      link::MirrorRestartValues(false, 1, false, false);
      CHECK(code_key() == "1" && logged.size() == 1 && link::GameCodePending());
      link::MirrorRestartValues(false, 1, false, true);
      CHECK(code_key() == "1" && logged.size() == 2
            && lines("engine value FasterGameCpuCode: 0x1 at the next start (this start: 0x1)") == 1
            && !link::GameCodePending());
      scale_block.rows_changed.store(plugin::RowBit(plugin::ROW_GAME_CODE));
      link::MirrorRestartValues(false, 1, false, false);
      CHECK(code_key() == "1" && logged.size() == 2 && !link::GameCodePending());
      scale_block.rows_changed.store(0);
      // The detach: mirrored and pending reset, this start's key kept (the next READY reads the file again, but not as
      // this start's): text the plugin reads as 0 is written again, against this start's On.
      link::MirrorRestartValues(false, 1, false, false);
      CHECK(link::GameCodePending());
      link::Uninstall();
      CHECK(!link::GameCodePending() && !link::internal::game_code_read && !link::internal::game_code_mirrored.has_value()
            && link::internal::game_code_at_start == std::optional<bool>(true));
      link::internal::found.store(link::Found::READY);
      config[code_entry] = "abc";
      logged.clear();
      link::MirrorRestartValues(false, 1, false, true);
      CHECK(code_key() == "1" && lines("engine value FasterGameCpuCode: 0x1 at the next start (this start: 0x1)") == 1
            && !link::GameCodePending());
      // Read as the plugin reads it (GetPrivateProfileIntW): text 0 (off), written again; 0x1 and +1 on, written
      // again; empty as an absent key (on: nothing written); 16 digits fill the buffer: written again; a plain number
      // left as it is when the row matches it (0 / Off, 1 / On: no line, not pending).
      code_start("abc");
      link::MirrorRestartValues(false, 1, false, true);
      CHECK(code_key() == "1" && lines("engine value FasterGameCpuCode: 0x1 at the next start (this start: 0x0)") == 1
            && link::GameCodePending());
      for (const char* text : {"0x1", "+1"}) {
        code_start(text);
        link::MirrorRestartValues(false, 1, false, true);
        CHECK(code_key() == "1" && lines("engine value FasterGameCpuCode: 0x1 at the next start (this start: 0x1)") == 1
              && !link::GameCodePending());
      }
      code_start("");
      link::MirrorRestartValues(false, 1, false, true);
      CHECK(code_key().empty() && logged.empty() && !link::GameCodePending());
      // (the row Off: the cut text would parse as a plain 0 and stay)
      code_start("0000000000000001");
      link::MirrorRestartValues(false, 1, false, false);
      CHECK(code_key() == "0" && logged.size() == 1);
      code_start("0");
      link::MirrorRestartValues(false, 1, false, false);
      CHECK(code_key() == "0" && logged.empty() && !link::GameCodePending());
      link::MirrorRestartValues(false, 1, false, true);
      CHECK(code_key() == "1" && lines("engine value FasterGameCpuCode: 0x1 at the next start (this start: 0x0)") == 1
            && link::GameCodePending());
      code_start("1");
      link::MirrorRestartValues(false, 1, false, true);
      CHECK(code_key() == "1" && logged.empty() && !link::GameCodePending());
      code_start(nullptr);
      // The animation pages' count (its row offered). This start read no key (the game's count), once: the row at 0
      // writes nothing; at 16 writes 16 with one line, pending; the same call again writes nothing more; not offered:
      // the key left alone, not pending.
      const std::string pages_entry = "Attila64Plugin.Values|AnimationPages";
      const auto pages_key = [&pages_entry] {
        const auto found = config.find(pages_entry);
        return (found == config.end() ? std::string("absent") : found->second);
      };
      // A start that reads the key anew (the detach keeps this start's key: reset by hand) with `text` in the file.
      const auto pages_start = [&pages_entry](const char* text) {
        link::Uninstall();
        link::internal::animation_pages_at_start.reset();
        link::internal::found.store(link::Found::READY);
        if (text == nullptr) {
          config.erase(pages_entry);
        } else {
          config[pages_entry] = text;
        }
        logged.clear();
      };
      scale_block.rows_applied |= plugin::RowBit(plugin::ROW_ANIM_PAGES);
      scale_block.rows_tried |= plugin::RowBit(plugin::ROW_ANIM_PAGES);
      pages_start(nullptr);
      link::MirrorAnimationPages(0);
      CHECK(pages_key() == "absent" && logged.empty() && !link::AnimationPagesPending()
            && link::internal::animation_pages_at_start == std::optional<int>(0));
      link::MirrorAnimationPages(16);
      CHECK(pages_key() == "16" && logged.size() == 1
            && lines("engine value AnimationPages: 0x10 at the next start (this start: 0x0)") == 1
            && link::AnimationPagesPending() && !link::ShadowMapSizePending() && !link::GameCodePending()
            && !link::ValuesPending());
      link::MirrorAnimationPages(16);
      CHECK(pages_key() == "16" && logged.size() == 1 && link::AnimationPagesPending());
      scale_block.rows_changed.store(plugin::RowBit(plugin::ROW_ANIM_PAGES));
      link::MirrorAnimationPages(32);
      CHECK(pages_key() == "16" && logged.size() == 1 && !link::AnimationPagesPending());
      scale_block.rows_changed.store(0);
      // The detach: read, mirrored and pending reset, this start's count kept.
      link::MirrorAnimationPages(32);
      CHECK(pages_key() == "32" && logged.size() == 2 && link::AnimationPagesPending());
      link::Uninstall();
      CHECK(!link::AnimationPagesPending() && !link::internal::animation_pages_read
            && !link::internal::animation_pages_mirrored.has_value()
            && link::internal::animation_pages_at_start == std::optional<int>(0));
      // A start that read 16: the row at 16 is this start's; at 0 written, pending. Both ends of the plugin's range
      // are a start's count too.
      pages_start("16");
      link::MirrorAnimationPages(16);
      CHECK(pages_key() == "16" && logged.empty() && !link::AnimationPagesPending());
      link::MirrorAnimationPages(0);
      CHECK(pages_key() == "0" && lines("engine value AnimationPages: 0x0 at the next start (this start: 0x10)") == 1
            && link::AnimationPagesPending());
      for (const auto& [text, pages] : {std::pair{"11", 11}, std::pair{"64", 64}}) {
        pages_start(text);
        link::MirrorAnimationPages(pages);
        CHECK(pages_key() == text && logged.empty() && !link::AnimationPagesPending());
      }
      // A hand-edited key that is no plain number, read as the plugin reads it: 0x10 is 16 (this start's), text is 0;
      // either is written back as the row's count.
      pages_start("0x10");
      link::MirrorAnimationPages(16);
      CHECK(pages_key() == "16" && lines("engine value AnimationPages: 0x10 at the next start (this start: 0x10)") == 1
            && !link::AnimationPagesPending());
      pages_start("abc");
      link::MirrorAnimationPages(0);
      CHECK(pages_key() == "0" && lines("engine value AnimationPages: 0x0 at the next start (this start: 0x0)") == 1
            && !link::AnimationPagesPending());
      // A key out of the plugin's range (it stored nothing): this start is the game's count, so the row at 0 is not
      // pending and at 16 is.
      for (const char* text : {"10", "65", "-1"}) {
        pages_start(text);
        link::MirrorAnimationPages(0);
        CHECK(pages_key() == "0" && lines("engine value AnimationPages: 0x0 at the next start (this start: 0x0)") == 1
              && !link::AnimationPagesPending());
        link::MirrorAnimationPages(16);
        CHECK(pages_key() == "16" && link::AnimationPagesPending());
      }
      // A start the plugin saw as not DX11: nothing stored, so the row at the key's 16 is pending; APPLIED: not.
      pages_start("16");
      route_slot.restart_state = plugin::RESTART_NOT_DX11;
      CHECK(link::FindTweaks(route_options));
      logged.clear();
      link::MirrorAnimationPages(16);
      CHECK(pages_key() == "16" && logged.empty() && link::AnimationPagesPending());
      route_slot.restart_state = plugin::RESTART_APPLIED;
      link::MirrorAnimationPages(16);
      CHECK(!link::AnimationPagesPending());
      // The on / off switch keys (MirrorSwitch, their rows offered), read once as the plugin reads them:
      // SpriteShadowBuild on only at exactly 1 (0x1 and +1 are 1; 2 and 0X1, no such prefix, are not), ParallelNodeClears,
      // ListWarm, SoundGuard and ContactPrefetch on when absent or any number but 0 (text and 0X1 read as 0), and the game code row's
      // GameCodeAvx2, LineOfSightLanes, FatigueMemo and SoldierPool with the plugin's defaults when absent. The row
      // against this start's is written as a plain number with one line and pending; back at this start's, written
      // again and not pending.
      const auto switch_bits = plugin::RowBit(plugin::ROW_SPRITE_SHADOWS) | plugin::RowBit(plugin::ROW_NODE_CLEARS)
                               | plugin::RowBit(plugin::ROW_LIST_WARM) | plugin::RowBit(plugin::ROW_SOUND_GUARD)
                               | plugin::RowBit(plugin::ROW_GAME_CODE) | plugin::RowBit(plugin::ROW_CONTACT_SPLIT);
      scale_block.rows_applied |= switch_bits;
      scale_block.rows_tried |= switch_bits;
      const auto switch_key = [](const std::string& entry) {
        const auto found = config.find(entry);
        return (found == config.end() ? std::string("absent") : found->second);
      };
      // A start that reads the key anew (the detach keeps this start's key: reset by hand) with `text` in the file.
      const auto switch_start = [](const std::string& entry, const char* text) {
        link::Uninstall();
        for (link::internal::SwitchState& state : link::internal::switch_states) {
          state.at_start.reset();
        }
        link::internal::found.store(link::Found::READY);
        if (text == nullptr) {
          config.erase(entry);
        } else {
          config[entry] = text;
        }
        logged.clear();
      };
      using SwitchCase = std::tuple<link::RestartSwitch, const char*, const char*, bool>;
      constexpr auto SPRITE = link::RestartSwitch::SPRITE_SHADOW_BUILD;
      constexpr auto NODE = link::RestartSwitch::PARALLEL_NODE_CLEARS;
      constexpr auto WARM = link::RestartSwitch::LIST_WARM;
      constexpr auto SOUND = link::RestartSwitch::SOUND_GUARD;
      constexpr auto AVX2 = link::RestartSwitch::GAME_CODE_AVX2;
      constexpr auto LOS = link::RestartSwitch::LOS_LANES;
      constexpr auto MEMO = link::RestartSwitch::FATIGUE_MEMO;
      constexpr auto POOL = link::RestartSwitch::SOLDIER_POOL;
      constexpr auto PREFETCH = link::RestartSwitch::CONTACT_PREFETCH;
      for (const auto& [restart_switch, name, text, on_at_start] : std::initializer_list<SwitchCase>{
               {SPRITE, "SpriteShadowBuild", nullptr, false}, {SPRITE, "SpriteShadowBuild", "1", true},
               {SPRITE, "SpriteShadowBuild", "0x1", true}, {SPRITE, "SpriteShadowBuild", "+1", true},
               {SPRITE, "SpriteShadowBuild", "2", false}, {SPRITE, "SpriteShadowBuild", "0X1", false},
               {NODE, "ParallelNodeClears", nullptr, true}, {NODE, "ParallelNodeClears", "0", false},
               {NODE, "ParallelNodeClears", "2", true}, {NODE, "ParallelNodeClears", "+1", true},
               {NODE, "ParallelNodeClears", "0X1", false}, {NODE, "ParallelNodeClears", "abc", false},
               {WARM, "ListWarm", nullptr, true}, {WARM, "ListWarm", "0", false}, {WARM, "ListWarm", "0x1", true},
               {SOUND, "SoundGuard", nullptr, true}, {SOUND, "SoundGuard", "0", false}, {SOUND, "SoundGuard", "2", true},
               {SOUND, "SoundGuard", "abc", false}, {AVX2, "GameCodeAvx2", nullptr, true},
               {AVX2, "GameCodeAvx2", "0", false}, {AVX2, "GameCodeAvx2", "2", true},
               {LOS, "LineOfSightLanes", nullptr, false}, {LOS, "LineOfSightLanes", "1", true},
               {LOS, "LineOfSightLanes", "2", true}, {MEMO, "FatigueMemo", nullptr, true},
               {MEMO, "FatigueMemo", "0", false}, {MEMO, "FatigueMemo", "2", true},
               {POOL, "SoldierPool", nullptr, true}, {POOL, "SoldierPool", "0", false},
               {POOL, "SoldierPool", "2", true}, {PREFETCH, "ContactPrefetch", nullptr, true},
               {PREFETCH, "ContactPrefetch", "0", false}, {PREFETCH, "ContactPrefetch", "2", true}}) {
        const std::string entry = std::string("Attila64Plugin.Values|") + name;
        switch_start(entry, text);
        link::MirrorSwitch(restart_switch, !on_at_start);
        CHECK(switch_key(entry) == (on_at_start ? "0" : "1") && logged.size() == 1
              && lines(std::format("engine value {}: {:#x} at the next start (this start: {:#x})", name,
                                   (on_at_start ? 0 : 1), (on_at_start ? 1 : 0)))
                     == 1
              && link::SwitchPending(restart_switch));
        link::MirrorSwitch(restart_switch, on_at_start);
        CHECK(switch_key(entry) == (on_at_start ? "1" : "0") && logged.size() == 2 && !link::SwitchPending(restart_switch));
      }
      // The row at this start's absent key: nothing written. Not offered: the key left alone, not pending.
      const std::string warm_entry = "Attila64Plugin.Values|ListWarm";
      switch_start(warm_entry, nullptr);
      link::MirrorSwitch(WARM, true);
      CHECK(switch_key(warm_entry) == "absent" && logged.empty() && !link::SwitchPending(WARM));
      const std::string node_entry = "Attila64Plugin.Values|ParallelNodeClears";
      switch_start(node_entry, "0");
      scale_block.rows_changed.store(plugin::RowBit(plugin::ROW_NODE_CLEARS));
      link::MirrorSwitch(NODE, true);
      CHECK(switch_key(node_entry) == "0" && logged.empty() && !link::SwitchPending(NODE));
      scale_block.rows_changed.store(0);
      config.erase(node_entry);
      // Each game code piece the same way: its key left alone while the game code row alone is not offered.
      for (const auto& [restart_switch, name] : std::initializer_list<std::pair<link::RestartSwitch, const char*>>{
               {AVX2, "GameCodeAvx2"}, {LOS, "LineOfSightLanes"}, {MEMO, "FatigueMemo"}, {POOL, "SoldierPool"}}) {
        const std::string entry = std::string("Attila64Plugin.Values|") + name;
        switch_start(entry, "0");
        scale_block.rows_changed.store(plugin::RowBit(plugin::ROW_GAME_CODE));
        link::MirrorSwitch(restart_switch, true);
        CHECK(switch_key(entry) == "0" && logged.empty() && !link::SwitchPending(restart_switch));
        scale_block.rows_changed.store(0);
        config.erase(entry);
      }
      // The install section is never written (SoundGuard is a [Attila64Plugin.Values] key; the plugin's install key
      // [Attila64Plugin] SoundGuard stays the player's own).
      CHECK(std::ranges::none_of(config | std::views::keys,
                                 [](const std::string& entry) { return entry.starts_with("Attila64Plugin|"); }));
      link::Uninstall();
      link::internal::block = nullptr;
      link::Install();
      std::printf(
          "7f animation pages: AnimationPages read once as the plugin reads it (in 11..64: that count, else the game's), "
          "text written again, one line per write, its own pending flag (a NOT_DX11 start: 0), left alone while its row "
          "is not offered; the detach resets the mirror and keeps this start's count\n");
      std::printf(
          "7f game code: FasterGameCpuCode read once as the plugin reads it (absent / empty / 0x1: on, text: 0), text "
          "written again, one line per write, its own pending flag in both directions, left alone while its row is not "
          "offered; the detach resets the mirror and keeps this start's key\n");
      std::printf(
          "7f switches: SpriteShadowBuild (exactly 1), ParallelNodeClears, ListWarm, SoundGuard and ContactPrefetch (absent or not 0), "
          "and the game code row's GameCodeAvx2, LineOfSightLanes, FatigueMemo and SoldierPool (not 0; absent: the "
          "plugin's defaults) read once as the plugin reads them (signs, prefixes, text), written back as the row's "
          "number, one line per write, their own pending flags, left alone while their row is not offered (each game "
          "code piece by the game code row); [Attila64Plugin] never written\n");
      std::printf(
          "7f scale rows: a scale stored on a change, its bit while not neutral and its row offered (not offered: none; "
          "grass 19-21 by the grass row alone, campaign trees 18, sprites 22-23, a sprite scale not finite and above 0 sent as 0), "
          "one line per change of the bits, nothing on a v1 "
          "block; notices once per new bit; "
          "ShadowMapSize clamped, one line per write, its own pending flag against this start's key (out of range: the "
          "game's sizes; a NOT_DX11 start: 0), left alone while its row is not offered; the scales kept at the detach\n");
    }
    plugin_route = false;
    pass::active.store(false);
    std::printf("7 shadow map work: Render's pattern once in the shipped empire.retail.dll; off / casters drawn: every call; "
                "on: cascade kind learned after 16 calls, then 1 of 4 a frame in turn (each cascade 10 of 40 frames), the "
                "main pass and a lone sun-only kind every call; CONTROL: a cascade call binding another target, every call "
                "after it\n");
  }
  // 8. Rome II's Two Shadow Cascades Under Rays (twrome2/shadow_cascades.hpp) over its empire.retail.dll as shipped (when
  //    installed): the pattern once, its five values the game's; on writes 1-2's (2, 0, 0, 0, 2) at their five places and no
  //    other byte; off: the game's bytes; CONTROL: one value another mod's: not found.
  {
    namespace cascades = twrome2::shadow_cascades;
    const char* status = "Rome II's DLL not found";
    if (std::ifstream rome2_stream(R"(C:\Program Files (x86)\Steam\steamapps\common\Total War Rome II\empire.retail.dll)", std::ios::binary);
        rome2_stream.good()) {
      std::string rome2_file((std::istreambuf_iterator<char>(rome2_stream)), std::istreambuf_iterator<char>());
      const std::string shipped = rome2_file;
      uint8_t* found = cascades::Find({rome2_file});
      CHECK(found != nullptr);
      const size_t at = static_cast<size_t>(found - reinterpret_cast<uint8_t*>(rome2_file.data()));
      CHECK(tw::engine_tweaks::FindPattern({std::string_view(rome2_file).substr(at + 1)}, cascades::CODE) == nullptr);
      cascades::Write(found, true);
      size_t changed = 0;
      for (size_t index = 0; index < rome2_file.size(); ++index) {
        if (rome2_file[index] == shipped[index]) continue;
        ++changed;
        CHECK(std::ranges::any_of(cascades::OFFSETS, [&](size_t offset) { return index >= at + offset && index < at + offset + 4; }));
      }
      for (size_t index = 0; index < cascades::OFFSETS.size(); ++index) {
        uint32_t value;
        std::memcpy(&value, found + cascades::OFFSETS[index], sizeof(value));
        CHECK(value == cascades::TWO[index]);
      }
      CHECK(changed == 5);
      cascades::Write(found, false);
      CHECK(rome2_file == shipped);
      found[cascades::OFFSETS[0]] = 5;
      CHECK(cascades::Find({rome2_file}) == nullptr);
      std::printf("8 Rome II's shadow cascades: once at +0x%zx (file), the game's 3, 1, 2, 3, 4; on: 5 bytes changed, all in the five "
                  "values (2, 0, 0, 0, 2); off: the shipped bytes; CONTROL: 3's count another mod's (5): not found\n", at);
      status = nullptr;
    }
    if (status != nullptr) std::printf("8 Rome II's shadow cascades: %s\n", status);
  }
  std::printf("PASS\n");
  return 0;
}
