// W7 (d_g1_forward_shadow_1218.md rev 2.1, M-A): rt_scene's shadow reader binds with ReShade's command list mocked
// (bindings only, nothing drawn). Every draw runs the registration InstallShadowReaders made for its pixel shader (its
// draw-indexed callback, invoked as command_action's RunCallbacks invokes one): Attila 64's G1 readers (installed with
// main_view_only by forward_shadows::Install, as addon.cpp does) take t49 / t50 / b9 in the main view alone; a
// registration without the flag (the particles' PARTICLE_SHADOW_READERS, the other add-ons' SHADOW_READER_SHADERS) binds
// as before.
// 0. Which rows have one (R-2041 step 5): the 2 battle waters and the campaign's 9 seas; none of a unit, a leaf, a battle
//    sea, the campaign's lake or a river, nor the two rows that are not sun-lit. RENODX_TW_FORWARD_SHADOWS=all: every
//    sun-lit row of the census; =0: the four of before, 82C6EE8B none. The test runs once for each value (run.ps1). Must
//    fail: a list that holds the unit, one that lacks 370647E9 (run.ps1 -Fault).
// 1. A G1 draw in the main viewport (the render size): t49 the occlusion, t50 the tint, b9 the lights.
// 2. A G1 draw outside it (Particle Resolution Half's viewport; after the tone mapper): t49, t50, b9 null.
//    Must fail: the same draw on a reader registered without the flag (the form before S4) gets the occlusion view.
// 3. A particle reader under Particle Resolution Half (registered without the flag) keeps t49.
//    Must fail: a reader registered with the flag (the gate on a particle) gets t49 null.
// 4. With Ray-Traced Shadows Only off, and with last frame's shadow, a G1 draw and a particle's get t49 and t50 null (b9
//    stays); with last frame's lights b9 null too. Must fail: rt_scene.hpp without either condition (run.ps1 -Fault).
// 5. Without the anti-aliasing module (no render size) a G1 draw binds: every draw is the main view's.
// 6. Which patch each row gets (R-2041 step 6b): every row of the census created as the game would, through view_share's and
//    screen_space_shadows' OnCreatePipeline after forward_shadows::Install, for each RENODX_TW_FORWARD_SHADOWS with and
//    without RENODX_TW_FORWARD_SHADOW_FORM=game: an unbound row keeps its bytes, a bound one gets Patch's own output at the
//    place and under the rule the row's kind and family ask for, written out here and not taken from Install. Each patched
//    row's other place, and its other rules, give other bytes (so the test can tell them). Must fail: the other form's rules,
//    a unit's reader on the whole light, no rule handed over, and the seas not on the whole light (run.ps1 -Fault). The add-on's
//    log names the rule of each row that has one.
// 7. The deferred sun draws (R-2591): Attila's 20 skins with a shadow of their own (SunDraw::whole_light) and the 4 without
//    (SunDraw::shadowless), created as the game would after screen_space_shadows::Install and forward_shadows::Install: Patch's own
//    output on the whole light, each read once, then PatchAmbient's; with RENODX_TW_FORWARD_SHADOW_FORM=game (and the first switch not 0) at
//    their own shadow's end and with the lobe's two reads twice. 95A706E4, no skin, takes it at its shadow's end in every arm. The
//    two forms' bytes differ on each skin. Must fail: the forms exchanged (run.ps1 -Fault 9).
// Each draw runs exactly one registration, and none skips the game's draw.
// tests.exe <dumps folder> <census packs folder>
#include <windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/forward_shadows.hpp"
#include "src/games/twattila/rt_scene.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace core = twattila::rt_scene;
namespace action = renodx::utils::command_action;

#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (false)

extern "C" __declspec(dllexport) const char* const NAME = "Shadow reader gate test";
static std::string last_log;
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { last_log = message; }
// ReShade's module is the one with these (reshade.hpp get_reshade_module_handle): the add-on's log goes to the one above.
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
// Their hashes here, not from the lists under test.
constexpr uint32_t G1_READER = 0xC9FBACCB;
constexpr std::array<uint32_t, 2> BATTLE_READERS = {0xC9FBACCB, 0x2E9F5935};
constexpr std::array<uint32_t, 9> SEA_READERS = {0x05A111E1, 0x82C6EE8B, 0x875E02F2, 0xA8168F0C, 0xF16834C6,
                                                 0xE928D4B8, 0x370647E9, 0x450F6992, 0xA140EFBA};
// A unit, a leaf (OIT), a battle sea, the campaign's lake and its three rivers.
constexpr std::array<uint32_t, 7> UNBOUND_ROWS = {0x111335DF, 0x6FB93650, 0x2BD86A89, 0x197D701E, 0x179AFACB, 0x1B25BD46, 0x8A7CEE80};
// The deferred skins as addon.cpp's LIGHT_BOUNCE_DRAWS has them, and one that is none.
constexpr std::array<uint32_t, 20> SHADOWED_SKINS = {0x00D1F51E, 0x085807B8, 0x23E4B7D8, 0x39BCCAB9, 0x6202730B, 0x94E77C68, 0xBA04D236,
                                                     0xCC911898, 0xD620D623, 0xDF104626, 0x0C1E6AE3, 0x1B03A9FA, 0x2E104183, 0x44519729,
                                                     0x52252829, 0x8414658A, 0x8D6F220D, 0xB0B816EB, 0xB5D97BD8, 0xCE41C3F9};
constexpr std::array<uint32_t, 4> SHADOWLESS_SKINS = {0x592DA747, 0xD40229F1, 0x0969A752, 0xB8693711};
constexpr uint32_t NO_SKIN = 0x95A706E4;
constexpr uint32_t PARTICLE_READER = core::PARTICLE_SHADOW_READERS[0];
// [OURS] The controls' readers, no game's: every registration of a hash runs on its draw (command_action's RunCallbacks),
// so a G1 or particle hash cannot also carry the other form (its draw would run both). One registered without the flag
// (the form before S4, as the other add-ons'), one with it (the gate on a particle): design W7's two must-fails, each on
// its own hash.
constexpr std::array<uint32_t, 1> UNGATED_CONTROL = {0x0C0170A1};
constexpr std::array<uint32_t, 1> GATED_CONTROL = {0x0C0170A2};

static ComPtr<ID3D11ShaderResourceView> View(ID3D11Device* device) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = 4, .Height = 4, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
                                     .SampleDesc = {1, 0}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
  if (FAILED(device->CreateTexture2D(&desc, nullptr, &texture)) || FAILED(device->CreateShaderResourceView(texture.Get(), nullptr, &view))) return {};
  return view;
}

int main(int argc, char** argv) {
  CHECK(argc >= 3);
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> immediate;
  CHECK(SUCCEEDED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device,
                                    nullptr, &immediate)));
  mock::Device game_device;
  game_device.native = device;
  mock::CommandList cmd_list;
  cmd_list.owner = &game_device;
  cmd_list.native = immediate;

  const auto occlusion = View(device.Get());
  const auto tint = View(device.Get());
  const auto game_view = View(device.Get());  // the game's at t49 / t50 before the draw
  const D3D11_BUFFER_DESC buffer_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  ComPtr<ID3D11Buffer> lights;
  ComPtr<ID3D11Buffer> game_buffer;
  CHECK(occlusion && tint && game_view && SUCCEEDED(device->CreateBuffer(&buffer_desc, nullptr, &lights))
        && SUCCEEDED(device->CreateBuffer(&buffer_desc, nullptr, &game_buffer)));
  auto& runtime = core::internal::runtime;
  core::internal::active.store(true);
  {
    const std::unique_lock lock(runtime.mutex);
    runtime.settings.shadows_only = true;
    runtime.settings.coloured_shadows = true;
    runtime.frame = 7;
    runtime.occlusion_frame = 7;
    runtime.traced_frame = 7;
    runtime.lights_traced = true;
    runtime.objects.occlusion_srv = occlusion;
    runtime.objects.light_constants = lights;
  }
  twattila::dlaa_bridge::bridge.rt_tint.srv = tint;
  twattila::frame_history::render_width.store(WIDTH);
  twattila::frame_history::render_height.store(HEIGHT);

  // As addon.cpp installs them (Attila 64), with the two controls.
  std::vector<twattila::light_bounce::SunDraw> sun_draws = {{.shader_hash = NO_SKIN, .standard = true}};
  for (const uint32_t hash : SHADOWED_SKINS) sun_draws.push_back({.shader_hash = hash, .whole_light = true, .diffuse_rule = 1.f});
  for (const uint32_t hash : SHADOWLESS_SKINS) {
    sun_draws.push_back({.shader_hash = hash, .ambient_final_sites = twattila::light_bounce::AMBIENT_SECOND_CUBE, .shadowless = true, .diffuse_rule = 1.f});
  }
  twattila::screen_space_shadows::Install(sun_draws);
  twattila::forward_shadows::Install();
  core::InstallShadowReaders(core::PARTICLE_SHADOW_READERS);
  core::InstallShadowReaders(UNGATED_CONTROL);
  core::InstallShadowReaders(GATED_CONTROL, true);
  CHECK(action::internal::shared.data != nullptr);

  struct Bound {
    ID3D11ShaderResourceView* occlusion = nullptr;
    ID3D11ShaderResourceView* tint = nullptr;
    ID3D11Buffer* lights = nullptr;
    uint32_t registrations = 0;  // the draw-indexed registrations run
    bool bypass = false;         // one skipped the game's draw
  };
  // A draw of `shader_hash` at `width` x `height` after the game bound its own views and buffer: its registrations run,
  // then what they left at t49, t50 and b9.
  const auto draw = [&](uint32_t shader_hash, UINT width, UINT height) {
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(width), .Height = static_cast<float>(height), .MaxDepth = 1.f};
    immediate->RSSetViewports(1, &viewport);
    ID3D11ShaderResourceView* const views[2] = {game_view.Get(), game_view.Get()};
    immediate->PSSetShaderResources(49, 2, views);
    immediate->PSSetConstantBuffers(9, 1, game_buffer.GetAddressOf());
    action::CommandContext<action::DrawIndexedArguments> command = {.cmd_list = &cmd_list, .arguments = {.index_count = 48, .instance_count = 1}};
    Bound bound;
    action::internal::shared.data->callback_registrations_by_shader_hash.if_contains(shader_hash, [&](const auto& entry) {
      const auto& [hash, registrations] = entry;
      for (const auto& registration : registrations) {
        if ((registration.command_types & action::COMMAND_TYPE_DRAW_INDEXED) == 0u) continue;
        action::CallbackResult<action::CommandContext<action::DrawIndexedArguments>> result = {};
        registration.invoke(&command, registration.callback_data, &result);
        bound.bypass = bound.bypass || result.bypass;
        ++bound.registrations;
      }
    });
    ComPtr<ID3D11ShaderResourceView> at_49;
    ComPtr<ID3D11ShaderResourceView> at_50;
    ComPtr<ID3D11Buffer> at_9;
    immediate->PSGetShaderResources(49, 1, at_49.GetAddressOf());
    immediate->PSGetShaderResources(50, 1, at_50.GetAddressOf());
    immediate->PSGetConstantBuffers(9, 1, at_9.GetAddressOf());
    bound.occlusion = at_49.Get();
    bound.tint = at_50.Get();
    bound.lights = at_9.Get();
    return bound;
  };
  const auto ran_once = [](const Bound& bound) { return bound.registrations == 1 && !bound.bypass; };
  const auto variable = [](const char* name) {
    std::array<char, 8> value = {};
    GetEnvironmentVariableA(name, value.data(), static_cast<DWORD>(value.size()));
    return std::string(value.data());
  };
  const std::string arm = variable("RENODX_TW_FORWARD_SHADOWS");

  // 0. The rows with a registration, by the switch.
  {
    const auto taken = [&](uint32_t hash) {
      const Bound main_view = draw(hash, WIDTH, HEIGHT);
      const Bound half = draw(hash, WIDTH / 2, HEIGHT / 2);
      twattila::frame_history::tonemapped.store(true);
      const Bound after_tonemap = draw(hash, WIDTH, HEIGHT);
      twattila::frame_history::tonemapped.store(false);
      return ran_once(main_view) && main_view.occlusion == occlusion.Get() && main_view.tint == tint.Get() && ran_once(half)
             && half.occlusion == nullptr && ran_once(after_tonemap) && after_tonemap.occlusion == nullptr;
    };
    const auto untouched = [&](uint32_t hash) {
      const Bound bound = draw(hash, WIDTH, HEIGHT);
      return bound.registrations == 0 && bound.occlusion == game_view.Get();
    };
    for (const uint32_t hash : BATTLE_READERS) CHECK(taken(hash));
    for (const uint32_t hash : SEA_READERS) {
      const bool wanted = arm != "0" || hash == 0x05A111E1 || hash == 0x450F6992;
      if (!(wanted ? taken(hash) : untouched(hash))) {
        std::printf("FAIL: campaign sea %08X is %s\n", hash, wanted ? "not bound in the main view alone" : "bound");
        return 1;
      }
    }
    for (const uint32_t hash : UNBOUND_ROWS) {
      if (!(arm == "all" ? taken(hash) : untouched(hash))) {
        std::printf("FAIL: %08X is %s\n", hash, arm == "all" ? "not bound in the main view alone" : "bound");
        return 1;
      }
    }
    uint32_t bound_rows = 0;
    for (const auto& row : twattila::forward_census::FORWARD_ROWS) bound_rows += untouched(row.hash) ? 0 : 1;
    CHECK(bound_rows == (arm == "all" ? 2039u : arm == "0" ? 4u : 11u));
    std::printf("0 switch '%s': %u rows of the census take t49, in the main view alone\n", arm.c_str(), bound_rows);
  }

  // 1. The main viewport.
  const Bound main_view = draw(G1_READER, WIDTH, HEIGHT);
  CHECK(ran_once(main_view) && main_view.occlusion == occlusion.Get() && main_view.tint == tint.Get() && main_view.lights == lights.Get());
  std::printf("1 G1 draw in the main viewport: t49 the occlusion, t50 the tint, b9 the lights\n");

  // 2. Outside it: Particle Resolution Half's viewport, then the main size after the tone mapper.
  const Bound half = draw(G1_READER, WIDTH / 2, HEIGHT / 2);
  CHECK(ran_once(half) && half.occlusion == nullptr && half.tint == nullptr && half.lights == nullptr);
  twattila::frame_history::tonemapped.store(true);
  const Bound after_tonemap = draw(G1_READER, WIDTH, HEIGHT);
  twattila::frame_history::tonemapped.store(false);
  CHECK(ran_once(after_tonemap) && after_tonemap.occlusion == nullptr && after_tonemap.tint == nullptr && after_tonemap.lights == nullptr);
  // Must fail: registered without the flag (before S4), the same draw gets the occlusion view.
  const Bound ungated = draw(UNGATED_CONTROL[0], WIDTH / 2, HEIGHT / 2);
  CHECK(ran_once(ungated) && ungated.occlusion == occlusion.Get());
  std::printf("2 G1 draw at half the render size and after the tone mapper: t49, t50, b9 null; CONTROL registered without the flag: the occlusion at t49\n");

  // 3. A particle reader under Particle Resolution Half (registered without the flag) keeps t49; with the flag, null.
  const Bound particle = draw(PARTICLE_READER, WIDTH / 2, HEIGHT / 2);
  CHECK(ran_once(particle) && particle.occlusion == occlusion.Get() && particle.tint == tint.Get() && particle.lights == lights.Get());
  const Bound particle_gated = draw(GATED_CONTROL[0], WIDTH / 2, HEIGHT / 2);
  CHECK(ran_once(particle_gated) && particle_gated.occlusion == nullptr);
  std::printf("3 particle reader at half the render size: t49 kept; CONTROL registered with the flag: t49 null\n");

  // 4. Ray-Traced Shadows Only off, then on again with last frame's shadow, then with last frame's lights too.
  for (const uint32_t reader : {G1_READER, PARTICLE_READER}) {
    const auto draw_with = [&](bool shadows_only, uint32_t occlusion_frame, uint32_t traced_frame) {
      {
        const std::unique_lock lock(runtime.mutex);
        runtime.settings.shadows_only = shadows_only;
        runtime.occlusion_frame = occlusion_frame;
        runtime.traced_frame = traced_frame;
      }
      return draw(reader, WIDTH, HEIGHT);
    };
    const Bound off = draw_with(false, 7, 7);
    CHECK(ran_once(off) && off.occlusion == nullptr && off.tint == nullptr && off.lights == lights.Get());
    const Bound last_shadow = draw_with(true, 6, 7);
    CHECK(ran_once(last_shadow) && last_shadow.occlusion == nullptr && last_shadow.tint == nullptr && last_shadow.lights == lights.Get());
    const Bound last_frame = draw_with(true, 6, 6);
    CHECK(ran_once(last_frame) && last_frame.occlusion == nullptr && last_frame.tint == nullptr && last_frame.lights == nullptr);
    const Bound this_frame = draw_with(true, 7, 7);
    CHECK(ran_once(this_frame) && this_frame.occlusion == occlusion.Get() && this_frame.tint == tint.Get() && this_frame.lights == lights.Get());
  }
  std::printf("4 G1 and particle draws with Ray-Traced Shadows Only off and with last frame's shadow: t49 and t50 null; with last frame's lights b9 null; this frame's bound again\n");

  // 5. No render size (the anti-aliasing module off): every draw is the main view's.
  twattila::frame_history::render_width.store(0);
  const Bound no_module = draw(G1_READER, WIDTH / 2, HEIGHT / 2);
  CHECK(ran_once(no_module) && no_module.occlusion == occlusion.Get());
  std::printf("5 G1 draw without the anti-aliasing module: t49 the occlusion\n");

  // 6. Each row's patch.
  {
    namespace shadows = twattila::screen_space_shadows;
    namespace census = twattila::forward_census;
    const bool game_form = arm != "0" && variable("RENODX_TW_FORWARD_SHADOW_FORM") == "game";
    twattila::view_share::internal::runtime.whole_textures.assign(twattila::view_share::WHOLE_TEXTURES.begin(), twattila::view_share::WHOLE_TEXTURES.end());
    std::map<uint32_t, std::filesystem::path> files;
    const std::filesystem::path dumps = argv[1], packs = argv[2];
    for (const auto& folder : {dumps / "dump_shader_twattila_pack" / "cso", packs / "twattila" / "cso", packs / "twattila_tdd" / "cso"}) {
      for (const auto& entry : std::filesystem::directory_iterator(folder)) {
        const std::string name = entry.path().filename().string();
        if (name.starts_with("0x") && name.find(".ps_") != std::string::npos) files.try_emplace(std::stoul(name.substr(2, 8), nullptr, 16), entry.path());
      }
    }
    uint32_t patched_rows = 0, whole_rows = 0, ruled_rows = 0, scaled_rows = 0;
    int failures = 0;
    const auto fail = [&failures](uint32_t hash, const char* what) {
      if (++failures <= 20) std::printf("FAIL: %08X %s\n", hash, what);
    };
    for (const auto& row : census::FORWARD_ROWS) {
      if (!files.contains(row.hash)) {
        fail(row.hash, "has no bytes");
        continue;
      }
      std::ifstream file(files.at(row.hash), std::ios::binary);
      const std::vector<uint8_t> code{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
      if (renodx::utils::hash::ComputeCRC32(code.data(), code.size()) != row.hash) {
        fail(row.hash, "is not its file's hash");
        continue;
      }
      reshade::api::shader_desc desc = {.code = code.data(), .code_size = code.size()};
      const reshade::api::pipeline_subobject subobject = {.type = reshade::api::pipeline_subobject_type::pixel_shader, .count = 1, .data = &desc};
      scaled_rows += twattila::view_share::internal::OnCreatePipeline(&game_device, {}, 1, &subobject) ? 1 : 0;
      const std::span<const uint8_t> before(static_cast<const uint8_t*>(desc.code), desc.code_size);
      const bool patched = shadows::internal::OnCreatePipeline(&game_device, {}, 1, &subobject);
      const std::span<const uint8_t> after(static_cast<const uint8_t*>(desc.code), desc.code_size);

      const bool battle = std::ranges::count(BATTLE_READERS, row.hash) != 0;
      const bool sea = std::ranges::count(SEA_READERS, row.hash) != 0;
      const bool reader = row.kind == census::ForwardKind::READER;
      const bool bound = (arm == "0") ? battle || row.hash == 0x05A111E1 || row.hash == 0x450F6992
                                      : battle || sea || (arm == "all" && row.kind != census::ForwardKind::NOT_SUN_LIT);
      if (!bound) {
        if (patched || after.data() != before.data()) fail(row.hash, "is patched, no draw binds it");
        continue;
      }
      // The game's form: a shader with a shadow map at that shadow's end. NVIDIA's: the battle's plane and river there (t49 is
      // their bed's), and a unit, a building or a leaf (t49 is the surface behind it); every other row on the whole light.
      const bool whole_light = arm != "0" && (game_form ? !reader : (sea || (!battle && (!reader || row.family == census::ForwardFamily::WATER))));
      std::array<std::span<const shadows::SunRead>, 3> rules = {};  // none, NVIDIA's form, the game's
      for (const auto& rule : twattila::forward_shadows::READ_RULES) {
        if (std::ranges::count(rule.hashes, row.hash) != 0) rules = {{{}, rule.nvidia, rule.game}};
      }
      const auto rule = whole_light ? rules[game_form ? 2 : 1] : rules[0];
      const auto patch = [&before](bool whole, std::span<const shadows::SunRead> reads) -> std::vector<uint8_t> { return shadows::internal::Patch(before, true, 1, true, true, whole, 0, reads); };
      const auto wanted = patch(whole_light, rule);
      // The campaign's low sea reads no shadow map: as before R-2041 step 5 its patch at the shadow's end has none to take
      // (tw_forward_shadows/golden.tsv: empty), its draws bind t49 for nothing.
      if (arm == "0" && row.hash == 0x450F6992) {
        if (patched || !wanted.empty()) fail(row.hash, "is patched without a shadow map");
        continue;
      }
      if (!patched || wanted.empty() || !std::ranges::equal(after, wanted)) fail(row.hash, whole_light ? "does not get the whole light under its rule" : "is not patched at its shadow's end");
      if (last_log.find("Its rule, each read's power and floor:") != std::string::npos != !rule.empty()) fail(row.hash, "has its rule not in the log, or one it does not have");
      if (std::ranges::equal(patch(!whole_light, {}), wanted)) fail(row.hash, "has the same bytes at the other place: the test is blind");
      for (const auto& other : rules) {
        if (whole_light && !std::ranges::equal(other, rule) && std::ranges::equal(patch(true, other), wanted)) fail(row.hash, "has the same bytes under another rule: the test is blind");
      }
      ++patched_rows;
      whole_rows += whole_light ? 1 : 0;
      ruled_rows += rule.empty() ? 0 : 1;
    }
    // By the census: 1275 readers (23 waters), 764 rows without a map; the rules' rows: 11 in NVIDIA's form, 97 in the game's, of
    // which 4 are the campaign sea's.
    const std::array<uint32_t, 3> want = (arm == "0")     ? std::array<uint32_t, 3>{3, 0, 0}
                                         : (arm == "all") ? (game_form ? std::array<uint32_t, 3>{2039, 764, 97} : std::array<uint32_t, 3>{2039, 764 + 23 - 2, 11})
                                                          : (game_form ? std::array<uint32_t, 3>{11, 4, 4} : std::array<uint32_t, 3>{11, 9, 0});
    std::printf("6 switch '%s'%s: %u rows patched (want %u), %u of them on the whole light (want %u), %u under a rule for each read (want %u); view_share patched %u of the census before\n",
                arm.c_str(), game_form ? ", the game's form" : "", patched_rows, want[0], whole_rows, want[1], ruled_rows, want[2], scaled_rows);
    CHECK(failures == 0 && scaled_rows != 0 && want == (std::array{patched_rows, whole_rows, ruled_rows}));

    // 7. The deferred skins.
    for (const auto& draw : sun_draws) {
      CHECK(files.contains(draw.shader_hash));
      std::ifstream file(files.at(draw.shader_hash), std::ios::binary);
      const std::vector<uint8_t> code{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
      reshade::api::shader_desc desc = {.code = code.data(), .code_size = code.size()};
      const reshade::api::pipeline_subobject subobject = {.type = reshade::api::pipeline_subobject_type::pixel_shader, .count = 1, .data = &desc};
      twattila::view_share::internal::OnCreatePipeline(&game_device, {}, 1, &subobject);
      const std::span<const uint8_t> before(static_cast<const uint8_t*>(desc.code), desc.code_size);
      const bool patched = shadows::internal::OnCreatePipeline(&game_device, {}, 1, &subobject);
      const std::span<const uint8_t> after(static_cast<const uint8_t*>(desc.code), desc.code_size);
      const bool skin = draw.shader_hash != NO_SKIN;
      // Patch's output on the whole light or in the game's form, then PatchAmbient's.
      const auto wanted = [&](bool whole) -> std::vector<uint8_t> {
        const auto shadow = shadows::internal::Patch(before, false, 1, false, whole && !draw.shadowless, whole || draw.shadowless, (!whole && draw.shadowless) ? 2u : 0u);
        if (shadow.empty()) return {};
        bool foliage = false;
        return shadows::internal::PatchAmbient(shadow, &foliage, draw.ambient_final_sites);
      };
      const auto now = wanted(skin && !game_form), other = wanted(!skin || game_form);
      if (!patched || now.empty() || !std::ranges::equal(after, now)) fail(draw.shader_hash, "does not get its form of the sun's shadow");
      if (other.empty() || other == now) fail(draw.shader_hash, "has the same bytes in the other form: the test is blind");
      if ((last_log.find("Once on the whole of the sun's light") != std::string::npos) != (skin && !draw.shadowless && !game_form)
          || (last_log.find("Twice on its translucency lobe") != std::string::npos) != (draw.shadowless && game_form)) {
        fail(draw.shader_hash, "has its form not in the log, or one it does not have");
      }
    }
    std::printf("7 %zu deferred sun shaders created%s: %d failures\n", sun_draws.size(), game_form ? ", the game's form" : "", failures);
    CHECK(failures == 0);
  }

  {
    const std::unique_lock lock(runtime.mutex);
    runtime.objects.occlusion_srv.Reset();
    runtime.objects.light_constants.Reset();
  }
  twattila::dlaa_bridge::bridge.rt_tint.srv.Reset();
  std::printf("PASS\n");
  return 0;
}
