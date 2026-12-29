// A battle's start (R-2647), against the real helper on the GPU: how long the game's own thread stands in the bridge (the
// probe), and the helper warmed ahead in the menus (`case=<name>`: what is made, held, let go and said). The frame loop is
// EvaluateScene's (src/games/twattila/anti_aliasing.hpp): the set prepared, NGX's render sizes asked for until they are
// known, then one evaluation a frame at DLSS's size. No game, no ReShade: tw_helper_lifetime's host.
#define RENODX_TW_TEST_OPEN_BUDGET
#define main LifetimeMain
#include "test/tw_helper_lifetime/tests.cpp"
#undef main
#include "src/games/twattila/hit_textures.h"
#include "test/tw_helper_log.hpp"
#include <DirectXPackedVector.h>
#include <d3dcompiler.h>
#pragma comment(lib, "d3dcompiler.lib")

#include <filesystem>

namespace {

using Clock = std::chrono::steady_clock;
double MsSince(Clock::time_point start) {
  return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

const bridge_api::RayReconstruction RECONSTRUCTION = {.world_to_view = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1},
                                                      .view_to_clip = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
// A camera from 0.1 to 1000 (row vectors), 59 degrees high: FSR and XeSS read it.
const std::array<float, 16> PROJECTION = {1, 0, 0, 0, 0, 16.f / 9.f, 0, 0, 0, 0, 1.0001f, 1, 0, 0, -0.10001f, 0};

void MakeGame(Game* game) {
  Check(SUCCEEDED(D3D11CreateDevice(TestAdapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                                    game->device.GetAddressOf(), nullptr, game->context.GetAddressOf()))
            && SUCCEEDED(game->device.As(&game->device5)) && SUCCEEDED(game->context.As(&game->context4))
            && SUCCEEDED(game->device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&game->tail))),
        "the game's D3D11 device on the GPU");
}

// In the helper's log so far.
unsigned Lines(std::string_view text) {
  const std::string log = ReadHelperLog();
  unsigned count = 0;
  for (size_t at = log.find(text); at != std::string::npos; at = log.find(text, at + text.size())) ++count;
  return count;
}

// What went wrong, by the log. Not NVIDIA's own updater: Streamline asks its server for newer models at each start, and says
// "failed" when no answer comes; nothing of ours waits for it or uses it.
unsigned Faults() {
  return Lines("failed") + Lines("refused") + Lines("lost") - Lines("NVSDK_NGX_UpdateFeature(&applicationId, feature) failed");
}

// The fresh helper's start may follow (the test keeps one helper's process at a time: tw_helper_lifetime's child_witness).
void ForgetEndedHelper() {
  if (child_witness != nullptr && WaitForSingleObject(child_witness, 0) == WAIT_OBJECT_0) CloseHandle(std::exchange(child_witness, nullptr));
}

constexpr std::string_view RECONSTRUCTION_MADE = "ms, NVIDIA's runtime ";
// Ray tracing's programs: started and not waited for (the warm-ahead's, the game's requests'), made since, or made inside a
// harness's wait.
constexpr std::string_view RAYS_STARTED = "ray tracing still being made on its own thread";
constexpr std::string_view RAYS_MADE = "Ray tracing's device and pipelines made on their own thread in ";
constexpr std::string_view RAYS_MADE_WAITED = " ms on its own thread";
constexpr std::string_view RAYS_OPENED = "Ray tracing opened in";
constexpr std::string_view HISTORY_RESTARTED = "the upscaler's history starts again";
constexpr std::string_view NEW_HISTORY = "FSR / XeSS: a new history";
constexpr std::string_view RAYS_RELEASED = "[TW ray tracing] Off for 10 s: its memory released";
constexpr std::string_view RECONSTRUCTION_RELEASED = "NVIDIA's runtime shut down";

// How long the request that started ray tracing's making stood in it, by the helper's own clock (-1: no such request): a busy PC's
// slow set or DLSS start is not in it. Nor is the later request that opens the rays' set once they are made (0.15 s alone, 0.5 to
// 0.6 s on a PC short of memory): rays_late reports that one and holds every request before it under 500 ms.
long HeldByRays() {
  const std::string log = ReadHelperLog();
  constexpr std::string_view AFTER = "ray tracing still being made on its own thread after ";
  const size_t opened = log.find("Opened side by side (a new set)");
  const size_t at = (opened == std::string::npos ? std::string::npos : log.find(AFTER, opened));
  return (at == std::string::npos) ? -1 : std::strtol(log.c_str() + at + AFTER.size(), nullptr, 10);
}

unsigned RaysMade() {
  return Lines(RAYS_MADE) + Lines(RAYS_MADE_WAITED);
}

// A game of 1920 x 1080: its menus' presents (WarmAhead each) and its frames.
struct Menus {
  Game game;
  UINT width = 1920;
  UINT height = 1080;
  uint32_t features = 0;
  uint32_t upscaler = bridge_api::UPSCALER_DLSS;
  bool guides = false;
  bool rays = false;
  DXGI_FORMAT generated = DXGI_FORMAT_UNKNOWN;
  std::array<UINT, 2> input = {};  // the shared inputs' size and the frame's; {0, 0}: the display's, input_percent of it drawn
  uint32_t places = 1;             // the pictures the pixels' places take turns in
  UINT input_percent = 50;
  std::array<uint32_t, 3> volume_cells = {};  // Smoke Light's; {}: off
  uint32_t preset = 12;  // DLSS's
  float exposure = 0.f;
  bridge_api::RayReconstruction reconstruction = RECONSTRUCTION;
  bool guides_late = false;    // a set's first frame has none of its guides yet, as the add-on's after the tone mapper (anti_aliasing.hpp Apply)
  uint32_t guided_set = 0;     // the set that had that frame
  unsigned bare_refusals = 0;  // those frames DLSS was refused in
  double longest_present = 0.0;
  double longest_request = 0.0;
  unsigned evaluated = 0;

  void Present() {
    const auto started = Clock::now();
    bridge_api::WarmAhead(game.device.Get(), features, upscaler, width, height);
    longest_present = std::max(longest_present, MsSince(started));
    Sleep(16);
  }
  void PresentFor(double ms) {
    for (const auto started = Clock::now(); MsSince(started) < ms;) Present();
  }
  template <typename Step>
  bool PresentUntil(const Step& step, double ms = END_LIMIT) {
    for (const auto started = Clock::now(); MsSince(started) < ms;) {
      if (step()) return true;
      Present();
    }
    return step();
  }
  // The settings changed, and all of it made.
  void Tell(uint32_t next, const char* what) {
    features = next;
    const unsigned before = Lines("Warmed ahead (the settings)");
    Present();
    const auto started = Clock::now();
    Check(PresentUntil([&] {
            return bridge_api::bridge.shared != nullptr && bridge_api::bridge.shared->ready == bridge_api::READY_WARMED
                   && Lines("Warmed ahead (the settings)") > before && Lines(RAYS_MADE) >= Lines(RAYS_STARTED);
          }),
          what);
    std::printf("  %s: %.0f ms after it was told\n", what, MsSince(started));
  }
  bool Prepare() {
    return bridge_api::Prepare(game.device.Get(), width, height, guides, rays, generated, false, upscaler, bridge_api::FG_BACKEND_DLSS, 0u, false,
                               {.input_size = input, .volume_cells = volume_cells, .places = places});
  }
  // An opening of more than 5 s (a full PC) answers late, and the frames until then are none of the helper's: a case that counts frames waits for it.
  static void AwaitOpening() {
    while (bridge_api::Opening() && !bridge_api::PollOpening()) Sleep(16);
  }
  // One frame of a battle: the answers within an opening's time, the game's GPU past the helper's work.
  template <typename Ask>
  bool Frame(const Ask& ask) {
    Present();
    if (!Prepare()) return false;
    const auto started = Clock::now();
    const bool ran = ask();
    longest_request = std::max(longest_request, MsSince(started));
    game.QueueTail();
    Check(game.TailReached(), "the game's GPU gets past the helper's work");
    return ran;
  }
  bool Evaluate(bool reconstruct) {
    return Frame([&] {
      const std::array<UINT, 2> size = {(input[0] != 0 ? input[0] : width * input_percent / 100), (input[1] != 0 ? input[1] : height * input_percent / 100)};
      const bool bare = guides_late && reconstruct && bridge_api::HelperAnswers() && std::exchange(guided_set, bridge_api::bridge.sets) != bridge_api::bridge.sets;
      const bool ran = bridge_api::Evaluate(game.context.Get(), size[0], size[1], 0.f, 0.f, evaluated++ == 0, preset,
                                            (reconstruct && !bare ? &reconstruction : nullptr), (upscaler != bridge_api::UPSCALER_DLSS ? &PROJECTION : nullptr),
                                            {.exposure = exposure});
      if (bare) {
        AwaitOpening();  // the next frame then finds the word that is not its own
        if (bridge_api::bridge.shared != nullptr && bridge_api::bridge.shared->dlss_refused != 0) ++bare_refusals;
      }
      return ran;
    });
  }
  bool EvaluateSoon(bool reconstruct, const char* what) {
    const auto started = Clock::now();
    bool ran = false;
    while (!(ran = Evaluate(reconstruct)) && MsSince(started) < END_LIMIT) {}
    Check(ran, what);
    return ran;
  }
  // An empty scene's trace: its answer (traced or not) is what counts, the log says the rest.
  void Trace() {
    Frame([&] {
      return bridge_api::TraceScene(game.context.Get(), {.flags = bridge_api::RT_SUN_SHADOWS, .width = (input[0] != 0 ? input[0] : width / 2),
                                                                .height = (input[1] != 0 ? input[1] : height / 2)});
    });
  }
};

// The dedicated video memory `process` holds on the test's card, in bytes (Windows' own count, by gdi32's kernel thunk: IDXGIAdapter3 answers
// for its own process alone; nullptr: this one); 0: not known.
uint64_t VideoMemory(ID3D11Device* device, HANDLE process) {
  struct OpenAdapter {
    LUID luid;
    UINT adapter;
  };
  struct QueryMemory {
    HANDLE process;
    UINT adapter;
    UINT segment_group;  // 0: the card's own
    UINT64 budget;
    UINT64 usage;
    UINT64 reservation;
    UINT64 available;
    UINT physical_adapter;
  };
  static const HMODULE gdi = LoadLibraryW(L"gdi32.dll");
  static const auto open = reinterpret_cast<LONG(WINAPI*)(OpenAdapter*)>(GetProcAddress(gdi, "D3DKMTOpenAdapterFromLuid"));
  static const auto query = reinterpret_cast<LONG(WINAPI*)(QueryMemory*)>(GetProcAddress(gdi, "D3DKMTQueryVideoMemoryInfo"));
  static const UINT adapter = [&] {
    ComPtr<IDXGIDevice> dxgi_device;
    ComPtr<IDXGIAdapter> dxgi_adapter;
    DXGI_ADAPTER_DESC desc = {};
    if (FAILED(device->QueryInterface(IID_PPV_ARGS(dxgi_device.GetAddressOf()))) || FAILED(dxgi_device->GetAdapter(dxgi_adapter.GetAddressOf()))
        || FAILED(dxgi_adapter->GetDesc(&desc))) {
      return 0u;
    }
    OpenAdapter asked = {.luid = desc.AdapterLuid};
    return (open != nullptr && open(&asked) == 0) ? asked.adapter : 0u;
  }();
  QueryMemory asked = {.process = process, .adapter = adapter};
  return (adapter != 0 && query != nullptr && query(&asked) == 0) ? asked.usage : 0u;
}

// The bytes of the set's textures (dlaa_bridge.hpp SetTextures), as their formats and sizes say.
uint64_t SetBytes() {
  uint64_t bytes = 0;
  for (const auto* texture : bridge_api::SetTextures()) {
    if (!texture->texture) continue;
    D3D11_TEXTURE2D_DESC desc = {};
    texture->texture->GetDesc(&desc);
    bytes += uint64_t{reshade::api::format_row_pitch(static_cast<reshade::api::format>(desc.Format), desc.Width)} * desc.Height * desc.ArraySize;
  }
  return bytes;
}

// The helper under a name of its own: the driver keeps a shader cache for each program's name, so it starts with none.
void CopyHelper() {
  std::wstring helper(MAX_PATH, L'\0');
  helper.resize(GetModuleFileNameW(nullptr, helper.data(), MAX_PATH));
  helper = helper.substr(0, helper.find_last_of(L"\\/") + 1) + L"renodx-tw-dlaa64";
  helper_copy = helper + L"-cold" + std::to_wstring(GetTickCount64()) + L".exe";
  Check(CopyFileW((helper + L".exe").c_str(), helper_copy.c_str(), TRUE) != FALSE, "the helper's copy");
}

int RunCase(std::string_view name) {
  using namespace bridge_api;
  auto& bridge = bridge_api::bridge;
  Menus menus;
  MakeGame(&menus.game);
  const DWORD helper_ended_wait = 10000;
  const auto both = [&] { return VideoMemory(menus.game.device.Get(), nullptr) + VideoMemory(menus.game.device.Get(), bridge.process); };
  // The most both programs together held while `step` ran.
  const auto peak_of = [&](const auto& step) {
    std::atomic<bool> stop = false;
    std::atomic<uint64_t> peak = 0;
    std::thread watcher([&] {
      while (!stop.load()) {
        peak = std::max(peak.load(), both());
        Sleep(1);
      }
    });
    step();
    stop = true;
    watcher.join();
    return peak.load();
  };
  const auto end = [&] {
    Shutdown();
    CheckClosed();
    Check(name == "nothing" || tw_test::IsHelperLogOf(ReadHelperLog()), "the log is this run's own helper's");
    std::printf("PASS: case %.*s; the longest present in the bridge %.1f ms, the longest request %.1f ms\n", static_cast<int>(name.size()), name.data(),
                menus.longest_present, menus.longest_request);
    return 0;
  };
  if (name == "nothing") {
    // B4: nothing the helper would make: no process.
    menus.PresentFor(2000);
    Check(!bridge.started && bridge.process == nullptr && bridge.shared == nullptr, "no helper without anything to make");
    return end();
  }
  if (name == "hold") {
    // Made in the menus, then minutes (15 s, past IDLE_RELEASE) to the battle: nothing let go, nothing made twice, the
    // sizes known without a question.
    menus.Tell(WARM_RECONSTRUCTION | WARM_RAY_TRACING, "Ray Reconstruction and ray tracing made in the menus");
    menus.PresentFor(15000);
    Check(Lines(RAYS_RELEASED) == 0 && Lines(RECONSTRUCTION_RELEASED) == 0, "what was made ahead waits for its first use");
    menus.guides = true;
    menus.rays = true;
    const auto known = menus.Prepare() ? NgxRenderSizes(RENDER_SIZES_RR, {bridge.width, bridge.height}) : std::nullopt;
    Check(known.has_value() && (*known)[RENDER_SIZES_PERFORMANCE].width == 960 && (*known)[RENDER_SIZES_PERFORMANCE].height == 540
              && !NgxRenderSizes(RENDER_SIZES_DLSS, {bridge.width, bridge.height}).has_value(),
          "Ray Reconstruction's render sizes known from the warm-up");
    menus.EvaluateSoon(true, "the battle's first picture");
    for (unsigned frame = 0; frame < 60; ++frame) menus.Evaluate(true);
    menus.Trace();
    Check(Lines(RECONSTRUCTION_MADE) == 1 && RaysMade() == 1 && Lines("Opened side by side") == 0, "nothing made twice");
    Check(Lines(RAYS_RELEASED) == 0, "nothing let go at the first request");
    return end();
  }
  if (name == "change") {
    // DLSS, then Ray Reconstruction chosen in a menu: made at the idle wake; back to DLSS: it goes after 10 s.
    menus.Tell(WARM_DLSS, "DLSS's runtime made in the menus");
    Check(Lines(RECONSTRUCTION_MADE) == 0, "no Ray Reconstruction with it off");
    menus.Tell(WARM_RECONSTRUCTION, "Ray Reconstruction made at an idle wake");
    Check(Lines(RECONSTRUCTION_MADE) == 1, "Ray Reconstruction's runtime made once");
    menus.PresentFor(12000);
    Check(Lines(RECONSTRUCTION_RELEASED) == 0, "Ray Reconstruction stays while it is chosen");
    menus.features = WARM_DLSS;
    Check(menus.PresentUntil([] { return Lines(RECONSTRUCTION_RELEASED) == 1; }, 20000), "Ray Reconstruction off: let go");
    return end();
  }
  if (name == "reconstruction_stays" || name == "reconstruction_freed") {
    // Between battles Ray Reconstruction's runtime and feature stay (R-2431); switched off, its feature goes with DLSS's first
    // request and its runtime stays (R-2951), another anti-aliasing lets it go. `reconstruction_freed`: the test arm, its feature
    // freed, the runtime kept (RENODX_TW_TEST_FREE_RECONSTRUCTION=1).
    const bool freed = name == "reconstruction_freed";
    menus.Tell(WARM_RECONSTRUCTION, "Ray Reconstruction made in the menus");
    menus.guides = true;
    menus.EvaluateSoon(true, "the first battle");
    for (unsigned frame = 0; frame < 30; ++frame) menus.Evaluate(true);
    menus.PresentFor(15000);
    Check(Lines(RECONSTRUCTION_RELEASED) == 0 && Lines("its feature released") == (freed ? 1u : 0u), "what stays between battles");
    const double first = std::exchange(menus.longest_request, 0.0);
    menus.EvaluateSoon(true, "the second battle");
    std::printf("  the first battle's longest request %.1f ms, the second's first %.1f ms\n", first, menus.longest_request);
    Check(Lines(RECONSTRUCTION_MADE) == 1 && Lines("Ray Reconstruction opened in") == 1, "nothing of it made or opened again");
    menus.features = WARM_DLSS | WARM_RECONSTRUCTION;
    for (unsigned frame = 0; frame < 30; ++frame) menus.Evaluate(false);
    menus.PresentFor(12000);
    Check(Lines(RECONSTRUCTION_RELEASED) == 0, "switched off: its runtime stays with DLSS");
    menus.features = 0;
    Check(freed || menus.PresentUntil([] { return Lines(RECONSTRUCTION_RELEASED) == 1; }, 20000), "another anti-aliasing: its runtime shut down");
    return end();
  }
  if (name == "switched_in_battle") {
    // R-2951, R-2956: both of NVIDIA's runtimes made in the menus and kept, Ray Reconstruction switched on and off in a running
    // battle, in a new set and in the same one (the guides stay, as beside path tracing without the Reflection Distance Hint): each
    // switch makes a feature alone and is waited for as an opening, also with no other request between the two evaluations. So is
    // everything else a feature is made for: each preset, the input's size, an exposure of the game's. Another anti-aliasing then lets
    // DLSS's runtime go, although its empty set comes before the settings are told (anti_aliasing.hpp Update).
    menus.Tell(WARM_DLSS | WARM_RECONSTRUCTION, "both runtimes made in the menus");
    menus.EvaluateSoon(false, "the battle with DLSS alone");
    for (const auto started = Clock::now(); MsSince(started) < 12000.0;) Check(menus.Evaluate(false), "DLSS answers");
    Check(Lines(RECONSTRUCTION_RELEASED) == 0, "Ray Reconstruction's runtime stays beside DLSS");
    menus.guides = true;
    const auto change = [&](bool reconstruct, const char* waited_for) {
      menus.longest_request = 0.0;
      Check(menus.Evaluate(reconstruct), "the change answered");
      Check(!bridge.pending, waited_for);
      std::printf("RESULT switched_in_battle: %s, %s, in %.1f ms\n", (reconstruct ? "Ray Reconstruction" : "DLSS"), waited_for, menus.longest_request);
      for (unsigned frame = 0; frame < 30; ++frame) Check(menus.Evaluate(reconstruct), "every frame answered");
      Check(bridge.pending, "steady again");
    };
    for (unsigned turn = 0; turn < 7; ++turn) change(turn % 2 == 0, "the switch waited for");
    menus.reconstruction.preset = 6;  // F
    change(true, "Ray Reconstruction's preset waited for");
    change(false, "the switch waited for");
    menus.preset = 13;
    change(false, "DLSS's preset waited for");
    menus.input_percent = 60;
    change(false, "the input's size waited for");
    menus.exposure = 1.f;
    change(false, "the exposure waited for");
    Check(Lines(RECONSTRUCTION_MADE) == 1 && Lines("Initialized public D3D11 NGX SDK") == 1 && Lines("Opened side by side") == 0,
          "each runtime started once, ahead");
    Check(Lines("DLSS let go: Ray Reconstruction took over") == 4, "DLSS's feature let go at each switch");
    Release(true);
    Check(menus.PresentUntil([] { return Lines("DLSS let go: another anti-aliasing") == 1; }, 20000), "another anti-aliasing: DLSS's feature let go");
    menus.PresentFor(2500.0);
    Check(Lines("DLSS let go: no longer asked for") == 0, "its runtime stays while the settings ask for it");
    menus.features = 0;
    Check(menus.PresentUntil([] { return Lines("DLSS let go: no longer asked for") == 1; }, 20000), "told: DLSS's runtime let go");
    menus.PresentFor(2500.0);
    Check(Lines("DLSS let go: no longer asked for") == 1, "once");
    Check(Faults() == 0, "nothing failed");
    return end();
  }
  if (name == "killed") {
    // A helper that ends in the menus: said once with its code, no wait, no new one.
    menus.Tell(WARM_DLSS, "DLSS's runtime made in the menus");
    const unsigned exits = exit_lines.load();
    const DWORD process = GetProcessId(bridge.process);
    TerminateProcess(bridge.process, 0x1234);
    Check(menus.PresentUntil([&] { return bridge.failed; }, helper_ended_wait), "the end of the helper seen in the menus");
    menus.longest_present = 0.0;
    menus.PresentFor(2000);
    Check(exit_lines.load() == exits + 1 && last_exit_line.find("0x00001234") != std::string::npos, "its end said once, with its code");
    Check(GetProcessId(bridge.process) == process && bridge.restarts == 0 && !menus.Prepare(), "no new helper, in the menus or in a battle");
    Check(menus.longest_present < 50.0, "no wait in the menus after it");
    return end();
  }
  if (name == "restarted") {
    // One that ended for a fresh one: started by the next battle picture, told again by the next present.
    menus.Tell(WARM_DLSS, "DLSS's runtime made in the menus");
    TerminateProcess(bridge.process, HELPER_EXIT_RESTART);
    Check(menus.PresentUntil([&] { return bridge.failed; }, helper_ended_wait), "the end of the helper seen in the menus");
    menus.PresentFor(1000);
    Check(bridge.restarts == 0, "not started again in the menus");
    ForgetEndedHelper();
    Check(menus.PresentUntil([&] { return menus.Prepare(); }, helper_ended_wait) && bridge.restarts == 1, "a fresh helper with the next battle picture");
    menus.Present();
    Check(bridge.shared->warm_serial == 1 && bridge.shared->warm_features == WARM_DLSS, "the fresh helper told");
    menus.EvaluateSoon(false, "DLSS runs on it");
    return end();
  }
  if (name == "change_after_battle") {
    // Rays used, let go, made again by a changed setting, minutes, a set of another size: its first request must not throw
    // them away, and its trace makes nothing.
    menus.Tell(WARM_DLSS | WARM_RECONSTRUCTION | WARM_RAY_TRACING, "all made in the menus");
    menus.guides = true;
    menus.rays = true;
    menus.EvaluateSoon(false, "the first battle");
    menus.Trace();
    Check(menus.PresentUntil([] { return Lines(RAYS_RELEASED) == 1; }, 20000), "the first battle's scene let go");
    menus.Tell(WARM_RECONSTRUCTION | WARM_RAY_TRACING, "a changed setting: made again at an idle wake");
    const unsigned made = RaysMade();
    menus.PresentFor(12000);
    menus.width = 1600;
    menus.height = 900;
    menus.EvaluateSoon(true, "the second battle");
    menus.Trace();
    for (unsigned frame = 0; frame < 120; ++frame) {
      menus.Evaluate(true);
      menus.Trace();
    }
    Check(Lines(RAYS_RELEASED) == 1 && RaysMade() == made, "the scene made ahead serves the second battle");
    return end();
  }
  if (name == "change_and_back") {
    // The same, the settings back as they were (no new set): the next battle's scene goes after its 10 s.
    menus.Tell(WARM_DLSS | WARM_RAY_TRACING, "DLSS and ray tracing made in the menus");
    menus.rays = true;
    menus.EvaluateSoon(false, "the first battle");
    menus.Trace();
    Check(menus.PresentUntil([] { return Lines(RAYS_RELEASED) == 1; }, 20000), "the first battle's scene let go");
    menus.Tell(WARM_DLSS | WARM_RECONSTRUCTION | WARM_RAY_TRACING, "a changed setting: made again at an idle wake");
    menus.Tell(WARM_DLSS | WARM_RAY_TRACING, "and back");
    menus.Trace();
    Check(menus.PresentUntil([] { return Lines(RAYS_RELEASED) == 2; }, 20000), "the second battle's scene let go too");
    return end();
  }
  if (name == "change_in_battle") {
    // A setting changed in a battle: what is alive is not held for a first use.
    menus.Tell(WARM_DLSS | WARM_RAY_TRACING, "DLSS and ray tracing made in the menus");
    menus.rays = true;
    menus.EvaluateSoon(false, "the battle");
    for (unsigned frame = 0; frame < 60; ++frame) {
      if (frame == 30) {
        menus.features |= WARM_RECONSTRUCTION;
      }
      menus.Evaluate(false);
      menus.Trace();
    }
    Check(menus.PresentUntil([] { return Lines(RAYS_RELEASED) == 1; }, 20000), "the battle's scene let go in the menus");
    return end();
  }
  if (name == "switched_away") {
    // Another anti-aliasing chosen while the helper warms ahead again: DLSS's feature and the set go at its end.
    menus.Tell(WARM_DLSS, "DLSS's runtime made in the menus");
    menus.EvaluateSoon(false, "the battle");
    SetEnvironmentVariableW(L"RENODX_TW_TEST_WARM_DELAY_MS", nullptr);
    menus.features = WARM_DLSS | WARM_RAY_TRACING;
    Check(menus.PresentUntil([&] { return bridge.shared->ready == READY_WARMING; }, 20000), "the helper warms ahead again");
    double longest = 0.0;
    const bool gone = menus.PresentUntil([&] {
      if (bridge.width == 0) return true;
      const bool warming = bridge.shared->ready == READY_WARMING;
      const auto started = Clock::now();
      Release(true);
      if (warming) longest = std::max(longest, MsSince(started));
      return false;
    });
    Check(gone && Lines("DLSS let go: another anti-aliasing") == 1, "DLSS let go after the warm-up");
    std::printf("  the longest Release while it warmed: %.1f ms\n", longest);
    return end();
  }
  if (name == "held_request") {
    // A steady request whose event comes 150 ms after the helper began another warm-ahead (RENODX_TW_TEST_WARM_DELAY_MS=40000, past
    // the watcher's 30 s and an opening's time here): the game's GPU waits for nothing of it, DLSS stays on and answers behind it.
    menus.Tell(WARM_DLSS, "DLSS's runtime made in the menus");
    menus.EvaluateSoon(false, "the battle");
    for (unsigned frame = 0; frame < 30; ++frame) menus.Evaluate(false);
    Check(bridge.steady[EVALUATE], "its evaluations are steady");
    const uint64_t open_budget = std::exchange(OPEN_BUDGET_MS, 4000);
    menus.features = WARM_DLSS | WARM_RECONSTRUCTION;
    menus.Present();
    bool crossed = false;
    // The last evaluation once more, held up inside its fill.
    internal::Request(menus.game.context.Get(), EVALUATE, [&](Shared* shared) {
      crossed = Reached([&] { return std::atomic_ref(shared->ready).load() == READY_WARMING; }, nullptr, 5000);
      Sleep(150);
    });
    Check(crossed && bridge.shared->ready == READY_WARMING, "the request came into the warm-ahead");
    menus.game.QueueTail();
    Check(Reached([&] { return menus.game.tail->GetCompletedValue() >= menus.game.tail_value; }, nullptr, 2000), "the game's GPU does not wait for the warm-ahead");
    Check(menus.PresentUntil([&] {
            if (Opening()) PollOpening();  // frame_generation.hpp OnReshadePresent
            return bridge.failed || bridge.watchdog.failed.load() || bridge.shared->ready == READY_WARMED;
          }) && !bridge.failed && !bridge.watchdog.failed.load(),
          "DLSS stays on through the warm-ahead");
    OPEN_BUDGET_MS = open_budget;
    menus.EvaluateSoon(false, "DLSS answers behind it");
    for (unsigned frame = 0; frame < 30; ++frame) menus.Evaluate(false);
    Check(bridge.steady[EVALUATE], "its evaluations are steady again");
    return end();
  }
  if (name == "held_slow_gpu") {
    // The game's GPU comes to the last request 3 s late (a fence that a second device signals): no warm-ahead on unfinished work, then
    // one of 40 s (RENODX_TW_TEST_WARM_DELAY_MS=40000) that the watcher does not take for a stuck GPU.
    menus.Tell(WARM_DLSS, "DLSS's runtime made in the menus");
    menus.EvaluateSoon(false, "the battle");
    for (unsigned frame = 0; frame < 30; ++frame) menus.Evaluate(false);
    Game other;
    MakeGame(&other);
    ComPtr<ID3D11Fence> gate;
    ComPtr<ID3D11Fence> gate_opener;
    HANDLE shared_gate = nullptr;
    Check(SUCCEEDED(menus.game.device5->CreateFence(0, D3D11_FENCE_FLAG_SHARED, IID_PPV_ARGS(gate.GetAddressOf())))
              && SUCCEEDED(gate->CreateSharedHandle(nullptr, GENERIC_ALL, nullptr, &shared_gate))
              && SUCCEEDED(other.device5->OpenSharedFence(shared_gate, IID_PPV_ARGS(gate_opener.GetAddressOf()))),
          "the gate");
    CloseHandle(shared_gate);
    menus.features = WARM_DLSS | WARM_RECONSTRUCTION;
    menus.Present();
    Check(SUCCEEDED(menus.game.context4->Wait(gate.Get(), 1)), "the game's GPU held up");
    Check(internal::Request(menus.game.context.Get(), EVALUATE, [](Shared*) {}), "a request behind it");
    menus.PresentFor(3000);
    const bool waited = bridge.shared->ready == READY_WARMED;
    Check(SUCCEEDED(other.context4->Signal(gate_opener.Get(), 1)), "the game's GPU goes on");
    other.context->Flush();
    Check(waited, "no warm-ahead on unfinished GPU work");
    Check(menus.PresentUntil([&] { return bridge.shared->ready == READY_WARMING; }, 10000), "then the warm-ahead");
    Check(menus.PresentUntil([&] { return bridge.watchdog.failed.load() || bridge.shared->ready == READY_WARMED; }) && !bridge.watchdog.failed.load(),
          "the watcher leaves the helper alone");
    menus.EvaluateSoon(false, "DLSS answers behind it");
    return end();
  }
  if (name == "never_ends" || name == "never_ends_off") {
    // A warm-up far past the time a slow start is said after (RENODX_TW_TEST_WARM_DELAY_MS=30000): waited for, said in the log
    // and the status, then DLSS runs. `never_ends_off`: everything turned off meanwhile, then on again.
    const bool off = name == "never_ends_off";
    OPEN_BUDGET_MS = 4000;
    SLOW_START_MS = 4000;
    SLOW_START_AGAIN_MS = 3000;
    menus.features = WARM_DLSS;
    menus.PresentFor(2000);
    if (off) menus.features = 0;
    menus.PresentFor(18000);
    Check(!bridge.failed && WaitForSingleObject(bridge.process, 0) == WAIT_TIMEOUT && bridge.shared->ready == READY_WARMING, "not given up after 20 s");
    Check(bridge.status.find("still starting") != std::string::npos && slow_start_lines.load() >= 3, "said in the status and again and again in the log");
    Check(menus.PresentUntil([&] { return bridge.shared->ready == READY_WARMED; }), "ready in the end");
    menus.features = WARM_DLSS;
    menus.Present();
    Check(bridge.status.find("still starting") == std::string::npos, "the status says it no longer");
    menus.EvaluateSoon(false, "DLSS answers");
    return end();
  }
  if (name == "slow_start_time") {
    // The slow start's line has the helper's processor time, not the game's: 3 s burnt here while the helper sleeps
    // (RENODX_TW_TEST_WARM_DELAY_MS=30000).
    SLOW_START_MS = 8000;
    menus.features = WARM_DLSS;
    menus.PresentFor(1000);
    const auto burnt = [] {
      FILETIME created = {};
      FILETIME exited = {};
      FILETIME kernel = {};
      FILETIME user = {};
      GetThreadTimes(GetCurrentThread(), &created, &exited, &kernel, &user);
      return (uint64_t{user.dwHighDateTime} << 32) | user.dwLowDateTime;
    };
    for (const uint64_t from = burnt(); burnt() - from < 30'000'000;) {}
    Check(menus.PresentUntil([] { return slow_start_lines.load() != 0; }, 20000), "the slow start said");
    std::string line;
    {
      const std::unique_lock lock(exit_line_mutex);
      line = last_slow_start_line;
    }
    std::printf("  %s\n", line.c_str());
    const size_t open = line.find(" s (");
    Check(open != std::string::npos && std::strtoul(line.c_str() + open + 4, nullptr, 10) < 2, "the sleeping helper's processor time");
    return end();
  }
  if (name == "rays_turned_off") {
    // Rays turned off while their programs are made (RENODX_TW_TEST_SCENE_MAKING_DELAY_MS=8000): DLSS answers, the helper lives,
    // the scene goes once it is made and idle.
    menus.features = WARM_DLSS | WARM_RAY_TRACING;
    Check(menus.PresentUntil([&] { return Lines(RAYS_STARTED) == 1 && bridge.shared->ready == READY_WARMED; }) && RaysMade() == 0, "the rays started");
    menus.features = WARM_DLSS;
    menus.EvaluateSoon(false, "DLSS answers beside their making");
    Check(menus.PresentUntil([] { return RaysMade() == 1; }) && Lines(RAYS_RELEASED) == 0, "their making goes on to its end");
    Check(menus.PresentUntil([] { return Lines(RAYS_RELEASED) == 1; }, 20000) && !bridge.failed, "then the scene goes");
    return end();
  }
  if (name == "unload") {
    // The unload 0.3 s and 2 s after the first present, then a new load.
    for (const double after : {300.0, 2000.0}) {
      menus.features = WARM_DLSS | WARM_RECONSTRUCTION | WARM_RAY_TRACING;
      menus.PresentFor(after);
      HANDLE process = nullptr;
      ::DuplicateHandle(GetCurrentProcess(), bridge.process, GetCurrentProcess(), &process, 0, FALSE, DUPLICATE_SAME_ACCESS);
      const auto started = Clock::now();
      Shutdown();
      const double took = MsSince(started);
      std::printf("  unloaded %.0f ms after the first present: %.0f ms\n", after, took);
      Check(WaitForSingleObject(process, 0) == WAIT_OBJECT_0, "no helper left");
      CloseHandle(process);
      CheckClosed();
    }
    menus.Tell(WARM_DLSS, "the next load's helper starts");
    return end();
  }
  if (name == "low_memory") {
    // RENODX_TW_TEST_FREE_COMMIT_GB=3: DLSS made ahead, ray tracing not (said once), a trace makes it.
    menus.Tell(WARM_DLSS | WARM_RAY_TRACING, "DLSS's runtime made in the menus");
    menus.PresentFor(4000);
    Check(Lines("ray tracing not made ahead (tried again)") == 1 && RaysMade() == 0 && Lines("DLSS's runtime in") == 1,
          "no ray tracing ahead on low memory, said once, DLSS's runtime made once");
    menus.rays = true;
    menus.EvaluateSoon(false, "the battle");
    menus.Trace();
    Check(menus.PresentUntil([] { return Lines("Ray tracing opened in") == 1; }), "a trace makes it");
    std::printf("RESULT low_memory: the request that asked for the rays held %ld ms by them\n", HeldByRays());
    Check(HeldByRays() >= 0 && HeldByRays() <= 500, "no request held up by the rays it asks for");
    return end();
  }
  if (name == "exchange" || name == "exchange_generation") {
    // R-2535, 3840 x 2160: the inputs' size changes in a battle. Bars, written before its data (12-25): every frame evaluated and traced, the
    // helper's process the same, NGX never shut down; the game's video memory moves by the textures' calculated bytes +- 16 MiB; from an
    // exchange's first step to its first answer both programs together hold at most the larger one's steady amount + 32 MiB, with the
    // game's card busy with an old texture (some 200 ms). That amount does not see an old set of the game's or of the helper's beside the
    // new one: a shared texture counts in both programs, and since 12-25 DLSS's feature is made last, on an idle card, and is the peak. So
    // two bars of 12-26, before their first run: the helper lets the last textures go for each of the exchanges, and their empty set goes out
    // only behind the add-on's wait for the game's card (held here until the new set stands: the wait takes its whole 1 s and says so).
    // With frame generation: it goes on in every new set, its two frames the same ones, written every frame as the add-on does (KeepFrame,
    // WriteHudless): left alone, Windows takes them out of the video memory counted here.
    const bool generation = name == "exchange_generation";
    const bool leave_frames = GetEnvironmentVariableW(L"RENODX_TW_TEST_LEAVE_FRAMES", nullptr, 0) != 0;  // a control: nothing writes them
    menus.width = 3840;
    menus.height = 2160;
    menus.rays = true;
    menus.guides = true;
    menus.generated = (generation ? DXGI_FORMAT_R10G10B10A2_UNORM : DXGI_FORMAT_UNKNOWN);
    menus.input = {3840, 2160};
    menus.EvaluateSoon(false, "the battle's first picture");
    const DWORD helper_id = GetProcessId(bridge.process);
    const auto frames = [&](unsigned count) {
      bool all = true;
      for (unsigned frame = 0; frame < count; ++frame) {
        all = menus.Evaluate(false) && all;
        menus.Trace();
        if (!generation || leave_frames) continue;
        constexpr std::array<float, 4> GREY = {0.5f, 0.5f, 0.5f, 1.f};
        for (const auto& target : {bridge.fg_frame_rtv, bridge.fg_hudless_rtv}) menus.game.context->ClearRenderTargetView(target.Get(), GREY.data());
      }
      return all;
    };
    // Where Windows keeps the two frames: 1 in the video memory, 2 in shared memory, 3 on the disk.
    const auto residency = [&] {
      std::array<DXGI_RESIDENCY, 2> kept = {};
      std::array<ComPtr<IDXGIResource>, 2> resources;
      ComPtr<IDXGIDevice> dxgi_device;
      if (!generation || FAILED(bridge.fg_frame.As(&resources[0])) || FAILED(bridge.fg_hudless.As(&resources[1])) || FAILED(menus.game.device.As(&dxgi_device))) return kept;
      const std::array<IUnknown*, 2> asked = {resources[0].Get(), resources[1].Get()};
      dxgi_device->QueryResourceResidency(asked.data(), kept.data(), 2);
      return kept;
    };
    // The game's card kept busy: reads of an old input.
    constexpr std::string_view BUSY =
        "Texture2D<float4> t0 : register(t0); RWTexture2D<unorm float4> u0 : register(u0);"
        "[numthreads(8, 8, 1)] void main(uint3 id : SV_DispatchThreadID) { float4 sum = 0; [loop] for (uint i = 0; i < 256; ++i) sum += t0.Load(int3((id.xy + i * 7) & 1023, 0)); u0[id.xy] = sum / 256; }";
    ComPtr<ID3DBlob> code;
    ComPtr<ID3D11ComputeShader> busy;
    ComPtr<ID3D11Texture2D> busy_target;
    ComPtr<ID3D11UnorderedAccessView> busy_uav;
    const D3D11_TEXTURE2D_DESC busy_desc = {.Width = 1024, .Height = 1024, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = {.Count = 1},
                                            .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
    Check(SUCCEEDED(D3DCompile(BUSY.data(), BUSY.size(), nullptr, nullptr, nullptr, "main", "cs_5_0", 0, 0, code.GetAddressOf(), nullptr))
              && SUCCEEDED(menus.game.device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, busy.GetAddressOf()))
              && SUCCEEDED(menus.game.device->CreateTexture2D(&busy_desc, nullptr, busy_target.GetAddressOf()))
              && SUCCEEDED(menus.game.device->CreateUnorderedAccessView(busy_target.Get(), nullptr, busy_uav.GetAddressOf())),
          "the busy shader");
    const auto load = [&](unsigned times) {
      menus.game.context->CSSetShader(busy.Get(), nullptr, 0);
      menus.game.context->CSSetShaderResources(0, 1, bridge.color.srv.GetAddressOf());
      menus.game.context->CSSetUnorderedAccessViews(0, 1, busy_uav.GetAddressOf(), nullptr);
      for (unsigned index = 0; index < times; ++index) menus.game.context->Dispatch(128, 128, 1);
      ID3D11UnorderedAccessView* const none = nullptr;
      menus.game.context->CSSetUnorderedAccessViews(0, 1, &none, nullptr);
      menus.game.context->Flush();
    };
    load(20);
    menus.game.QueueTail();
    menus.game.TailReached();
    const auto measured = Clock::now();
    load(200);
    menus.game.QueueTail();
    menus.game.TailReached();
    const unsigned times = std::clamp(static_cast<unsigned>(200.0 * 200.0 / std::max(MsSince(measured), 0.1)), 1u, 20000u);
    Check(frames(120), "the battle at the display's size");
    const unsigned sets_before = bridge.sets;
    const uint64_t first = both();
    for (const std::array<UINT, 2>& size : {std::array<UINT, 2>{1920, 1080}, std::array<UINT, 2>{3840, 2160}, std::array<UINT, 2>{2560, 1440}, std::array<UINT, 2>{2227, 1253}}) {
      const uint64_t steady = both();
      const uint64_t game_before = VideoMemory(menus.game.device.Get(), nullptr);
      const uint64_t set_before = SetBytes();
      const auto frames_before = std::pair{bridge.fg_frame, bridge.fg_hudless};
      const auto kept_before = residency();
      const unsigned let_go = Lines("another set follows");
      Check(steady != 0, "both programs' video memory is known");
      bool ran = false;
      double exchanged = 0.0;
      const uint64_t peak = peak_of([&] {
        load(times);
        menus.input = size;
        const auto started = Clock::now();
        ran = menus.Evaluate(false);
        exchanged = MsSince(started);
      });
      Check(ran && bridge.input_width == size[0] && bridge.input_height == size[1], "the first frame of the new size");
      Check(Lines("another set follows") == let_go + 1, "the helper lets the old textures go before the new ones are made");
      Check(frames(120), "the battle goes on");
      Check(!generation || (bridge.fg_frame && bridge.fg_frame_rtv && bridge.fg_hudless && bridge.fg_hudless_rtv), "frame generation's pictures stay");
      const uint64_t after = both();
      const double game_moved = (double(VideoMemory(menus.game.device.Get(), nullptr)) - double(game_before)) / 1048576.0;
      const double calculated = (double(SetBytes()) - double(set_before)) / 1048576.0;
      std::printf("  inputs %u x %u: %.1f ms to the first answer; MiB: both programs %llu before, %llu after, peak %llu; the game's moved %.1f, calculated %.1f\n", size[0], size[1],
                  exchanged, steady >> 20, after >> 20, peak >> 20, game_moved, calculated);
      if (generation) {
        const auto kept_after = residency();
        std::printf("  frame generation's two frames kept in memory (1 video, 2 shared, 3 disk): %d %d before, %d %d after\n", kept_before[0], kept_before[1], kept_after[0], kept_after[1]);
        Check(bridge.fg_frame && bridge.fg_hudless && frames_before == std::pair{bridge.fg_frame, bridge.fg_hudless}, "frame generation's two frames stay the same ones");
      }
      Check(std::abs(game_moved - calculated) <= 16.0, "the video memory moves by the textures alone");
      // Back at the first size: its amount then, so memory that stays for good is no part of the bar.
      Check(peak <= std::max(steady, size[0] == 3840 ? std::min(first, after) : after) + (32ull << 20), "the old textures are gone before the new ones are made");
    }
    {
      // The same set, another preset, the game's card some 200 ms behind: nothing waits for it before the request (bar of 12-25, before its first run).
      const uint64_t steady = both();
      const unsigned made = Lines("its feature made again");
      menus.preset = 11;  // K; L before
      bool ran = false;
      const uint64_t peak = peak_of([&] {
        load(times);
        ran = menus.Evaluate(false);
      });
      Check(ran && Lines("its feature made again") == made + 1 && bridge.sets == sets_before + 4, "another preset: one new feature, the same set");
      Check(frames(120), "the battle goes on");
      const uint64_t after = both();
      std::printf("  another preset: MiB: both programs %llu before, %llu after, peak %llu\n", steady >> 20, after >> 20, peak >> 20);
      Check(peak <= std::max(steady, after) + (32ull << 20), "another preset: DLSS's old feature is gone before the new one is made");
    }
    menus.input = {3840, 2160};
    {
      const Gate gate(menus.game.device5.Get());
      Check(SUCCEEDED(menus.game.context4->Wait(gate.for_game.Get(), 1)), "the game's card held");
      const unsigned waits = busy_card_lines.load();
      const ULONGLONG held_from = GetTickCount64();
      const bool prepared = menus.Prepare();
      const ULONGLONG held_ms = GetTickCount64() - held_from;
      Check(SUCCEEDED(gate.fence->Signal(1)) && prepared, "a new set while the game's card is held");
      std::printf("  a new set while the game's card is held: %llu ms, %u wait(s) for it said\n", held_ms, busy_card_lines.load() - waits);
      Check(busy_card_lines.load() == waits + 1 && held_ms >= 1000, "the game's card is done with the old textures before they go");
    }
    Check(menus.Evaluate(false), "a change");
    menus.input = {1920, 1080};
    Check(menus.Evaluate(false) && frames(60), "another one a frame later");
    Check(bridge.sets == sets_before + 6 && bridge.restarts == 0 && GetProcessId(bridge.process) == helper_id, "one set a change, the same helper");
    Check(Lines("another anti-aliasing") == 0 && Lines("another set follows") == 6, "DLSS stays over an exchange");
    std::printf("  DLSS's feature made again %u times\n", Lines("its feature made again"));
    // The helper says it once a set: the first and the six changes.
    Check(!generation || Lines("Frame generation (DLSS) opened in") == 7, "frame generation goes on in every new set");
    return end();
  }
  if (name == "exchange_smoke") {
    // 3840 x 2160 with frame generation: nothing but Smoke Light's cells changes in a battle: on (on Auto once the helper's first trace
    // names a step), another step, off. Bars, written before its data (12-25): every frame evaluated and traced, one set a change, the
    // helper's process the same, the rays and frame generation go on in every new set, its two frames the same ones.
    menus.width = 3840;
    menus.height = 2160;
    menus.rays = true;
    menus.guides = true;
    menus.generated = DXGI_FORMAT_R10G10B10A2_UNORM;
    menus.input = {1920, 1080};
    menus.EvaluateSoon(false, "the battle's first picture");
    const auto frames = [&] {
      bool all = true;
      for (unsigned frame = 0; frame < 60; ++frame) {
        all = menus.Evaluate(false) && all;
        menus.Trace();
      }
      return all;
    };
    Check(frames(), "the battle without Smoke Light");
    for (const auto started = Clock::now(); Lines(RAYS_OPENED) == 0 && MsSince(started) < 60000.0;) Check(frames(), "the battle while the rays are made");
    Check(Lines(RAYS_OPENED) == 1, "the rays are there before the first change");
    const DWORD helper_id = GetProcessId(bridge.process);
    unsigned sets = bridge.sets;
    for (const std::array<uint32_t, 3>& cells : {bridge_api::VolumeCells(bridge_api::RT_VOLUME_MEDIUM, 1920, 1080), bridge_api::VolumeCells(bridge_api::RT_VOLUME_HIGH, 1920, 1080),
                                                 std::array<uint32_t, 3>{}}) {
      const auto frames_before = std::pair{bridge.fg_frame, bridge.fg_hudless};
      menus.volume_cells = cells;
      Check(menus.Evaluate(false) && bridge.sets == ++sets, "one new set for Smoke Light's cells, its first frame evaluated");
      Check((bridge.rt_volume_light[0].texture != nullptr) == (cells[0] != 0), "Smoke Light's cells are there, or gone");
      Check(bridge.fg_frame && bridge.fg_hudless && bridge.fg_frame_rtv && bridge.fg_hudless_rtv && frames_before == std::pair{bridge.fg_frame, bridge.fg_hudless},
            "frame generation's two frames stay the same ones");
      Check(frames(), "the battle goes on");
    }
    Check(bridge.restarts == 0 && GetProcessId(bridge.process) == helper_id, "the same helper");
    // The helper says both once a set: the first and the three changes.
    Check(Lines(RAYS_OPENED) == 4, "the rays go on in every new set");
    Check(Lines("Frame generation (DLSS) opened in") == 4, "frame generation goes on in every new set");
    return end();
  }
  constexpr uint32_t PRESET_K = 11;
  const RayReconstruction reconstruction_f = {.preset = 6, .world_to_view = RECONSTRUCTION.world_to_view, .view_to_clip = RECONSTRUCTION.view_to_clip};
  if (name == "exchange_feature") {
    // R-2535, T11 (bars of 12-25 01:1x, before any run): preset K, 3840 x 2160. A scale beside another inside one mode keeps DLSS's
    // feature and its history, another mode makes it once; Ray Reconstruction (preset F) has one feature a size [NV: DLSS-RR Integration
    // Guide 3.3: no dynamic resolution]. NVIDIA's runtime starts once. Behind one that stood, the old feature of Ray Reconstruction goes
    // before the new one is made: both programs' peak as in `exchange` (bar of 12-25 10:2x, before its first run); no size after the first
    // needs more than the first, the largest (12-26 05:0x: a feature that goes last leaves its memory taken, so the amount after it hid it).
    menus.width = 3840;
    menus.height = 2160;
    menus.guides = true;
    menus.preset = PRESET_K;
    menus.reconstruction = reconstruction_f;
    menus.input = {2528, 1422};  // Custom, 66 %
    menus.EvaluateSoon(false, "the battle's first picture");
    uint64_t reconstruction_first = 0;
    const auto play = [&](std::array<UINT, 2> size, bool reconstruct) {
      const unsigned made = Lines("its feature made again");
      const std::string created_line = std::format("active input {}x{} -> 3840x2160", size[0], size[1]);
      const unsigned created = Lines("Ray Reconstruction created:");
      const unsigned created_so = Lines(created_line);
      const uint64_t steady = both();
      const bool stood = bridge.reconstructing;
      menus.input = size;
      bool all = true;
      bool asked = false;
      const uint64_t peak = peak_of([&] { all = menus.Evaluate(reconstruct); });
      for (unsigned frame = 1; frame < 40; ++frame) {
        all = menus.Evaluate(reconstruct) && all;
        asked = asked || bridge.shared->reset != 0;
      }
      Check(!asked, "no history restart asked for");
      const bool one_created = Lines("Ray Reconstruction created:") == created + 1 && Lines(created_line) == created_so + 1;
      std::printf("  %u x %u%s: %u feature(s) made again; %s\n", size[0], size[1], reconstruct ? ", Ray Reconstruction" : "", Lines("its feature made again") - made, bridge.status.c_str());
      Check(all, "every frame evaluated");
      if (reconstruct && stood) {
        const uint64_t after = both();
        if (reconstruction_first == 0) reconstruction_first = steady;
        std::printf("  MiB: both programs %llu before, %llu after, peak %llu\n", steady >> 20, after >> 20, peak >> 20);
        Check(peak <= std::max(steady, std::min(reconstruction_first, after)) + (32ull << 20), "Ray Reconstruction's old feature is gone before the new one is made");
      }
      return std::pair{Lines("its feature made again") - made, one_created};
    };
    play({2528, 1422}, false);
    Check(play({2608, 1467}, false).first == 0, "66 to 68 %: the same feature");
    Check(play({2560, 1440}, false).first == 0 && play({1920, 1080}, false).first == 1, "Quality to Performance: one new feature");
    Check(Lines(HISTORY_RESTARTED) == 0 && Lines("another anti-aliasing") == 0 && Lines("another set follows") == 3 && Lines("DLSS's runtime in") <= 1,
          "no history lost by the helper, NVIDIA's runtime stays");
    for (const std::array<UINT, 2>& size : {std::array<UINT, 2>{2560, 1440}, std::array<UINT, 2>{1920, 1080}, std::array<UINT, 2>{2227, 1253}}) {
      Check(play(size, true).second, "Ray Reconstruction: one new feature, at the new size");
    }
    Check(Lines(RECONSTRUCTION_RELEASED) == 0 && Lines(RECONSTRUCTION_MADE) == 1 && Lines("another anti-aliasing") == 0, "Ray Reconstruction's runtime stays");
    Check(Lines("preset F") >= 3, "as preset F");
    return end();
  }
  if (name == "exchange_refused") {
    // Bars of 12-25 10:2x, before any run: NVIDIA's runtime refuses the second creation of each feature, the one behind an exchange
    // (the helper's two test switches): that one frame has no upscaler, the next one has it again;
    // the helper lives, its runtimes stay, nothing else takes DLSS's or Ray Reconstruction's place.
    menus.width = 3840;
    menus.height = 2160;
    menus.guides = true;
    menus.preset = PRESET_K;
    menus.reconstruction = reconstruction_f;
    menus.input = {3840, 2160};
    SetEnvironmentVariableW(L"RENODX_TW_TEST_DLSS_CREATE_FAILS", L"2");
    SetEnvironmentVariableW(L"RENODX_TW_TEST_RR_CREATE_FAILS", L"2");
    menus.EvaluateSoon(false, "the battle's first picture");
    const DWORD helper_id = GetProcessId(bridge.process);
    for (const bool reconstruct : {false, true}) {
      menus.input = {2560, 1440};
      if (reconstruct) menus.EvaluateSoon(true, "Ray Reconstruction's first picture");
      menus.input = {1920, 1080};
      Check(!menus.Evaluate(reconstruct), "the refused creation's frame has no upscaler");
      std::printf("  refused: %s\n", bridge.status.c_str());
      bool all = true;
      for (unsigned frame = 0; frame < 40; ++frame) all = menus.Evaluate(reconstruct) && bridge.reconstructing == reconstruct && all;
      std::printf("  then: %s\n", bridge.status.c_str());
      Check(all, "every frame behind it has it");
    }
    Check(!bridge.failed && bridge.restarts == 0 && GetProcessId(bridge.process) == helper_id, "the same helper");
    Check(Lines("creation failed") == 0 && Lines("Create DLAA/DLSS (tried once more)") == 1 && Lines("tried again at the next frame") == 1, "each said once");
    Check(bridge.shared->dlss_refused == 0 && !bridge.rr_refused && Lines("DLSS runs instead") == 0, "nothing in their place");
    Check(Lines("Initialized public D3D11 NGX SDK") == 1 && Lines(RECONSTRUCTION_MADE) == 1, "a refusal starts no runtime anew");
    return end();
  }
  if (name == "refused_for_good") {
    // Bars of 12-25 11:4x (DLSB's review, RULED 19), before any run: NVIDIA's runtime refuses each DLSS creation 1920 wide for want of
    // video memory (the helper's test switch), none 3840 wide. The frames' size as the add-on takes it after the tone mapper
    // (anti_aliasing.hpp Update: below 100 % only behind a frame that had an upscaler), so a size that works comes between the refused
    // ones. Two refusals, then DLSS counts as refused, the player is told why, NVIDIA is not asked again and FSR has every frame; until
    // the player's choice is another one.
    SetEnvironmentVariableW(L"RENODX_TW_TEST_DLSS_CREATE_FAILS_WIDTH", L"1920");
    menus.width = 3840;
    menus.height = 2160;
    DlssChoice choice = {.preset = PRESET_K, .quality = 0.5f};
    const auto at = [&](UINT width, UINT height) {
      menus.upscaler = UPSCALER_DLSS;
      return menus.Frame([&] { return Evaluate(menus.game.context.Get(), width, height, 0.f, 0.f, false, choice.preset); });
    };
    const auto refused = [&] {
      const auto started = Clock::now();
      const unsigned before = Lines("Create DLAA/DLSS");
      Check(!DlssRefused(choice), "DLSS is asked for");
      bool ran = false;
      while (!(ran = at(3840, 2160)) && MsSince(started) < END_LIMIT) {}
      Check(ran, "a picture at 100 %");
      menus.longest_request = 0.0;
      unsigned asked = 0;
      for (; asked < 60 && !DlssRefused(choice); ++asked) {
        ran = (ran ? at(1920, 1080) : at(3840, 2160));
        Menus::AwaitOpening();
      }
      std::printf("  %u frames until DLSS counts as refused, %u creations refused, the longest request %.1f ms; %s\n", asked, Lines("Create DLAA/DLSS") - before,
                  menus.longest_request, bridge.dlss_refusal.text.c_str());
      Check(DlssRefused(choice) && Lines("Create DLAA/DLSS") == before + 2, "refused twice, not asked again");
      Check(bridge.dlss_refusal.refused == DLSS_REFUSED_FEATURE && bridge.dlss_refusal.text.find("not enough video memory") != std::string::npos,
            "the player is told why");
    };
    refused();
    const DWORD helper_id = GetProcessId(bridge.process);
    // The page's sizes, asked for before FSR's first frame (DLSQ's NIT 3; bar of 12-25 12:5x, before any run).
    bool answered = false;
    for (const auto started = Clock::now(); !answered && MsSince(started) < END_LIMIT;) {
      answered = menus.Frame([&] { return AskRenderSizes(menus.game.context.Get(), 1u << RENDER_SIZES_DLSS); });
    }
    const auto sizes = NgxRenderSizes(RENDER_SIZES_DLSS, {bridge.width, bridge.height});
    Check(answered && sizes && (*sizes)[RENDER_SIZES_PERFORMANCE].width == 1920 && DlssRefused(choice), "a refused DLSS still has its render sizes");
    menus.upscaler = UPSCALER_FSR;
    menus.EvaluateSoon(false, "FSR in its place");
    bool all = true;
    for (unsigned frame = 0; frame < 40; ++frame) all = DlssRefused(choice) && menus.Evaluate(false) && all;
    Check(all, "every frame behind it has FSR");
    Check(Lines("Create DLAA/DLSS") == 2, "NVIDIA is not asked again");
    // Another preset, behind FSR: asked for again, and FSR's memory goes before DLSS's feature is made.
    choice.preset = 12;
    refused();
    const std::string log = ReadHelperLog();
    const size_t let_go = log.find("not asked by this set (another upscaler took over): their memory released");
    Check(let_go != std::string::npos && log.find("; created at", let_go) != std::string::npos && log.rfind("; created at", let_go) < log.find("Create DLAA/DLSS, refused twice"),
          "FSR's memory goes before DLSS's feature is made");
    // Another mode at once, no other upscaler between: NVIDIA takes this one.
    choice.quality = 1.f;
    Check(!DlssRefused(choice), "another mode: asked for again");
    all = false;
    for (unsigned frame = 0; frame < 60 && !all; ++frame) {
      all = at(3840, 2160);
      Menus::AwaitOpening();
    }
    for (unsigned frame = 0; frame < 40; ++frame) all = at(3840, 2160) && !DlssRefused(choice) && all;
    Check(all && bridge.shared->dlss_refused == 0 && Lines("Create DLAA/DLSS") == 4, "DLSS is back");
    Check(!bridge.failed && bridge.restarts == 0 && GetProcessId(bridge.process) == helper_id, "the same helper");
    return end();
  }
  if (name == "start_refused") {
    // Bars of 12-25 12:5x (DLSQ's SHOULD 3), before any run: no folder for NVIDIA's cache (Windows' own word for it names one that is not
    // there), so DLSS can not start: FSR has every frame, the player is told, and no choice asks for DLSS again.
    std::array<wchar_t, MAX_PATH> kept = {};
    GetEnvironmentVariableW(L"TMP", kept.data(), static_cast<DWORD>(kept.size()));
    SetEnvironmentVariableW(L"TMP", L"C:\\renodx-tw-no-such-folder\\cache");
    Check(!DlssRefused({.preset = PRESET_K}), "DLSS is asked for");
    for (const auto started = Clock::now(); !DlssRefused({.preset = PRESET_K}) && MsSince(started) < 20000.0;) menus.Evaluate(false);
    SetEnvironmentVariableW(L"TMP", kept.data());
    std::printf("  %s\n", bridge.dlss_refusal.text.c_str());
    Check(bridge.dlss_refusal.refused == DLSS_REFUSED_START && Lines("CreateDirectoryW NGX cache") == 1, "DLSS that can not start counts as refused");
    menus.upscaler = UPSCALER_FSR;
    menus.EvaluateSoon(false, "FSR in its place");
    bool all = true;
    for (unsigned frame = 0; frame < 40; ++frame) all = DlssRefused({.preset = PRESET_K}) && menus.Evaluate(false) && all;
    Check(all, "every frame behind it has FSR");
    Check(DlssRefused({.preset = 12, .quality = 1.f}) && Lines("CreateDirectoryW NGX cache") == 1, "another choice does not ask again");
    return end();
  }
  if (name == "reconstruction_alone") {
    // R-3340 (bars of 12-26 06:5x, before any run): nvngx_dlss.dll missing (the helper's test switch), Ray Reconstruction's own DLL there,
    // and NVIDIA's runtime refuses Ray Reconstruction at one size, twice: FSR has every frame and NVIDIA is not asked again, until the player
    // picks another size: Ray Reconstruction is back, no restart. DLSS alone can not start then; Ray Reconstruction chosen again has every frame.
    // Added 12-26 07:1x, before any run: the first frame of each of its three sets goes without its guides, so the helper tries DLSS there,
    // which can not start: that ends nothing.
    SetEnvironmentVariableW(L"RENODX_TW_TEST_NO_DLSS", L"1");
    SetEnvironmentVariableW(L"RENODX_TW_TEST_RR_CREATE_FAILS_WIDTH", L"1920");
    menus.width = 3840;
    menus.height = 2160;
    menus.guides = true;
    menus.preset = PRESET_K;
    menus.reconstruction = reconstruction_f;
    menus.input = {1920, 1080};
    menus.guides_late = true;
    DlssChoice choice = {.ray_reconstruction = 2, .preset = PRESET_K, .quality = 0.5f};
    const auto refused = [&](const char* what) {
      menus.upscaler = UPSCALER_DLSS;
      Check(!DlssRefused(choice), "DLSS is asked for");
      for (const auto started = Clock::now(); !DlssRefused(choice) && MsSince(started) < 20000.0;) menus.Evaluate(choice.ray_reconstruction != 0);
      std::printf("  %s: %s\n", what, bridge.dlss_refusal.text.c_str());
      Check(DlssRefused(choice) && bridge.dlss_refusal.text.find("nvngx_dlss.dll not found") != std::string::npos, "it counts as refused, the player is told why");
    };
    const auto runs = [&](const char* what) {
      const bool reconstruct = menus.upscaler == UPSCALER_DLSS;
      menus.EvaluateSoon(reconstruct, what);
      bool all = true;
      for (unsigned frame = 0; frame < 40; ++frame) {
        all = DlssRefused(choice) != reconstruct && menus.Evaluate(reconstruct) && bridge.reconstructing == reconstruct && all;
      }
      Check(all, "and every frame behind it");
    };
    refused("Ray Reconstruction refused one size");
    const DWORD helper_id = GetProcessId(bridge.process);
    Check(bridge.dlss_refusal.refused == DLSS_REFUSED_FEATURE && bridge.dlss_refusal.text.find("Ray Reconstruction could not be created") != std::string::npos,
          "refused for this choice alone");
    menus.upscaler = UPSCALER_FSR;
    runs("FSR in its place");
    Check(Lines("Ray Reconstruction could not be created") == 2 && Lines("Ray Reconstruction created:") == 0, "NVIDIA is asked twice, not again");
    menus.input = {2560, 1440};
    choice.quality = 2.f / 3.f;
    Check(!DlssRefused(choice), "another size: asked for again");
    menus.upscaler = UPSCALER_DLSS;
    runs("Ray Reconstruction is back");
    choice.ray_reconstruction = 0;
    refused("DLSS alone");
    Check(bridge.dlss_refusal.refused == DLSS_REFUSED_START, "DLSS alone can not start");
    menus.upscaler = UPSCALER_FSR;
    runs("FSR in its place");
    choice.preset = 12;
    Check(DlssRefused(choice), "another preset does not ask again");
    choice.ray_reconstruction = 2;
    Check(!DlssRefused(choice), "Ray Reconstruction chosen: asked for");
    menus.upscaler = UPSCALER_DLSS;
    runs("Ray Reconstruction beside a DLSS that can not start");
    Check(bridge.shared->dlss_refused == 0 && Lines("Ray Reconstruction could not be created") == 2, "nothing refused since");
    std::printf("  %u first frames without guides, DLSS refused in each\n", menus.bare_refusals);
    Check(menus.bare_refusals == 3, "each set's first frame went without Ray Reconstruction, DLSS refused there");
    Check(!bridge.failed && bridge.restarts == 0 && GetProcessId(bridge.process) == helper_id, "the same helper");
    return end();
  }
  if (name == "reconstruction_refused") {
    // R-3340 (bars of 12-26 20:4x, before any run): NVIDIA's runtime refuses Ray Reconstruction for want of video memory, at half the size alone or
    // at every size (RENODX_TW_TEST_RR_CREATE_FAILS_WIDTH=960 or -1); the settings ask for it all the time, the set stays. The frames' size as the
    // add-on takes it after the tone mapper (anti_aliasing.hpp Update: below 100 % only behind a frame that had an upscaler), so 100 % comes
    // between the refused ones. Each refused size is asked for twice, then DLSS has every frame and the player is told why; behind a pause of
    // over 10 s, the next battle, the same once more. Added 12-26 20:3x, before any run: a third battle, behind a pause in which other requests
    // go on, each with the last evaluation's word in the block, as frame generation's presents while the game loads.
    std::array<wchar_t, 8> width = {};
    GetEnvironmentVariableW(L"RENODX_TW_TEST_RR_CREATE_FAILS_WIDTH", width.data(), static_cast<DWORD>(width.size()));
    const unsigned asked = (width[0] == L'-' ? 4 : 2);  // two sizes, or one
    menus.Tell(WARM_DLSS | WARM_RECONSTRUCTION, "both runtimes made in the menus");
    menus.guides = true;
    for (unsigned battle = 1; battle <= 3; ++battle) {
      if (battle == 2) {
        menus.PresentFor(15000);
      } else if (battle == 3) {
        unsigned answered = 0;
        for (const auto paused = Clock::now(); MsSince(paused) < 15000.0;) {
          if (menus.Frame([&] { return AskRenderSizes(menus.game.context.Get(), 1u << RENDER_SIZES_DLSS); })) ++answered;
        }
        Check(answered > 100, "the other requests go on");
      }
      bool ran = false;
      const auto dlss_instead = [&] {
        menus.input_percent = (ran ? 50 : 100);
        ran = menus.Evaluate(true);
        return ran && menus.input_percent == 50 && bridge.rr_refused && !bridge.reconstructing;
      };
      unsigned frames = 1;
      for (const auto started = Clock::now(); !dlss_instead() && MsSince(started) < 20000.0;) ++frames;
      bool all = true;
      for (unsigned frame = 0; frame < 60; ++frame) all = dlss_instead() && all;
      const unsigned refusals = Lines("Ray Reconstruction could not be created");
      std::printf("  battle %u: DLSS in its place from frame %u on, %u creations refused so far; %s\n", battle, frames, refusals, bridge.status.c_str());
      Check(refusals == asked * battle, (battle == 1   ? "each refused size asked for twice, not again"
                                         : battle == 2 ? "asked for again behind the pause, twice"
                                                       : "and behind a pause in which other requests go on"));
      Check(all && bridge.status.find("not enough video memory") != std::string::npos, "DLSS has every frame behind it, the player is told why");
    }
    Check(Lines(RECONSTRUCTION_MADE) == 1 && !bridge.failed && bridge.restarts == 0, "its runtime stays, the same helper");
    return end();
  }
  if (name == "no_size") {
    // Bars of 12-25 14:3x, before any run: NVIDIA's runtime gives no size below 100 % at an output 3840 wide (the helper's test switch):
    // behind frames at 100 % DLSS counts as refused, the player is told why, NVIDIA is not asked again and FSR has every frame; another
    // output size has DLSS, and so has 100 % at the first one.
    SetEnvironmentVariableW(L"RENODX_TW_TEST_DLSS_NO_SIZE_WIDTH", L"3840");
    menus.width = 3840;
    menus.height = 2160;
    menus.preset = PRESET_K;
    menus.input = {3840, 2160};
    DlssChoice choice = {.preset = PRESET_K, .quality = 1.f};
    Check(!DlssRefused(choice), "DLSS is asked for");
    menus.EvaluateSoon(false, "100 % has DLSS");
    menus.input = {};
    choice.quality = 0.5f;
    unsigned frames = 0;
    for (; frames < 60 && !DlssRefused(choice); ++frames) {
      menus.Evaluate(false);
      Menus::AwaitOpening();
    }
    std::printf("  %u frames until DLSS counts as refused; %s\n", frames, bridge.dlss_refusal.text.c_str());
    Check(DlssRefused(choice) && bridge.dlss_refusal.refused == DLSS_REFUSED_FEATURE && bridge.dlss_refusal.text.find("gives no size") != std::string::npos,
          "a mode without a size ends DLSS here");
    const DWORD helper_id = GetProcessId(bridge.process);
    menus.upscaler = UPSCALER_FSR;
    menus.EvaluateSoon(false, "FSR in its place");
    bool all = true;
    for (unsigned frame = 0; frame < 40; ++frame) all = DlssRefused(choice) && menus.Evaluate(false) && all;
    Check(all && Lines("GetOptimalSettings") == 1, "every frame behind it has FSR, NVIDIA is not asked again");
    menus.width = 2560;
    menus.height = 1440;
    menus.EvaluateSoon(false, "FSR at another output size");
    Check(!DlssRefused(choice), "another output size: DLSS is asked for again");
    menus.upscaler = UPSCALER_DLSS;
    menus.EvaluateSoon(false, "DLSS at 2560 x 1440");
    for (unsigned frame = 0; frame < 40; ++frame) all = menus.Evaluate(false) && !DlssRefused(choice) && all;
    menus.width = 3840;
    menus.height = 2160;
    menus.input = {3840, 2160};
    choice.quality = 1.f;
    Check(!DlssRefused(choice), "100 %: not refused");
    menus.EvaluateSoon(false, "100 % at 3840 x 2160");
    for (unsigned frame = 0; frame < 40; ++frame) all = menus.Evaluate(false) && !DlssRefused(choice) && all;
    Check(all && bridge.shared->dlss_refused == 0 && Lines("GetOptimalSettings") == 1, "DLSS is back");
    Check(!bridge.failed && bridge.restarts == 0 && GetProcessId(bridge.process) == helper_id, "the same helper");
    return end();
  }
  if (name == "evaluation_fails") {
    // Bars of 12-25 11:5x (DLSB's SHOULD 4), before any run: NVIDIA's 30th evaluation fails on a live device (the helper's test switch):
    // DLSS counts as refused at once, FSR has every frame, and another preset has DLSS again.
    SetEnvironmentVariableW(L"RENODX_TW_TEST_DLSS_EVALUATION_FAILS", L"30");
    DlssChoice choice = {.preset = PRESET_K, .quality = 0.5f};
    menus.preset = PRESET_K;
    Check(!DlssRefused(choice), "DLSS is asked for");
    menus.EvaluateSoon(false, "the battle's first picture");
    const DWORD helper_id = GetProcessId(bridge.process);
    unsigned frames = 1;
    for (; frames < 60 && !DlssRefused(choice); ++frames) {
      menus.Evaluate(false);
      Menus::AwaitOpening();
    }
    std::printf("  refused after %u frames: %s\n", frames, bridge.dlss_refusal.text.c_str());
    Check(DlssRefused(choice) && frames >= 30 && Lines("Evaluate DLAA/DLSS") == 1, "an evaluation that fails: DLSS counts as refused");
    menus.upscaler = UPSCALER_FSR;
    menus.EvaluateSoon(false, "FSR in its place");
    bool all = true;
    for (unsigned frame = 0; frame < 40; ++frame) all = DlssRefused(choice) && menus.Evaluate(false) && all;
    Check(all, "every frame behind it has FSR");
    choice.preset = 12;
    menus.preset = 12;
    Check(!DlssRefused(choice), "another preset: asked for again");
    menus.upscaler = UPSCALER_DLSS;
    menus.EvaluateSoon(false, "DLSS again");
    for (unsigned frame = 0; frame < 40; ++frame) all = menus.Evaluate(false) && !DlssRefused(choice) && all;
    Check(all && bridge.shared->dlss_refused == 0 && Lines("Evaluate DLAA/DLSS") == 1, "DLSS is back");
    Check(!bridge.failed && bridge.restarts == 0 && GetProcessId(bridge.process) == helper_id, "the same helper");
    return end();
  }
  if (name == "exchange_upscaler") {
    // R-2535 (bars of 12-25 04:3x, before any run), 3840 x 2160, 40 frames a size: FSR and XeSS keep their history over an exchange [AMD:
    // super-resolution-upscaler.md, "Camera jump cuts"; Intel: xess_sr_developer_guide_english.md:360-362], a new one only where XeSS itself
    // starts again for another quality setting (its status names it); behind another upscaler's set they start a new one.
    menus.width = 3840;
    menus.height = 2160;
    for (const uint32_t upscaler : {UPSCALER_FSR, UPSCALER_XESS}) {
      const unsigned before = Lines(NEW_HISTORY);
      menus.upscaler = upscaler;
      menus.input = {2528, 1422};
      menus.EvaluateSoon(false, "the upscaler's first picture");
      const auto play = [&] {
        bool all = true;
        for (unsigned frame = 0; frame < 40; ++frame) all = menus.Evaluate(false) && bridge.shared->reset == 0 && all;
        return all;
      };
      Check(play() && Lines(NEW_HISTORY) != before, "the battle");
      for (const std::array<UINT, 2>& size : {std::array<UINT, 2>{2608, 1467}, std::array<UINT, 2>{2227, 1253}, std::array<UINT, 2>{1920, 1080}, std::array<UINT, 2>{3840, 2160}}) {
        const unsigned histories = Lines(NEW_HISTORY);
        const unsigned sets = bridge.sets;
        const std::string status = bridge.status;
        menus.input = size;
        Check(play() && bridge.sets == sets + 1, "every frame evaluated on the new set, no restart asked for");
        const unsigned own = (bridge.status != status) ? 1 : 0;
        std::printf("  %u x %u: %u new histories; %s\n", size[0], size[1], Lines(NEW_HISTORY) - histories, bridge.status.c_str());
        Check(own == 0 || upscaler == UPSCALER_XESS, "FSR goes on as it is");
        Check(Lines(NEW_HISTORY) == histories + own, "the history stays over an exchange");
      }
      // Another device of the game's: a set without an empty one before it, so not an exchange's.
      const unsigned exchanged = Lines(NEW_HISTORY);
      menus.game = {};
      MakeGame(&menus.game);
      menus.EvaluateSoon(false, "another device");
      Check(play() && Lines(NEW_HISTORY) == exchanged + 1, "a new history on another device's set");
      const unsigned histories = Lines(NEW_HISTORY);
      menus.upscaler = UPSCALER_DLSS;
      menus.EvaluateSoon(false, "DLSS in between");
      menus.upscaler = upscaler;
      menus.EvaluateSoon(false, "the upscaler again");
      Check(play() && Lines(NEW_HISTORY) == histories + 1, "a new history behind another upscaler's set");
    }
    return end();
  }
  if (name == "exchange_pictures" || name == "exchange_pictures_fsr" || name == "exchange_pictures_xess") {
    // R-2535, T2 (INSF's bar, before any run): the same picture drawn into inputs of the render size and into the top left corner of the
    // display's: DLSS (preset K) and Ray Reconstruction (preset F), 2227 x 1253 to 3840 x 2160: at least 99.9 % of the pixels within 2 / 255
    // in every channel, no 16 x 16 block with more than 5 % outside; the same arm played twice inside the same bar. CONTROL: the picture one
    // pixel to the left in its texture is outside it. FSR and XeSS as DLSS (bars of 12-25 05:0x, before any run), a row each: FSR's exposure
    // follows the time between its frames (its only use of it: ffx_fsr3upscaler_luma_pyramid.h:99), so the helper gives it the same one at
    // each (its test switch; without it the same arm twice differed at 10.5 % of the pixels).
    constexpr UINT DRAWN_WIDTH = 2227;
    constexpr UINT DRAWN_HEIGHT = 1253;
    constexpr unsigned PHASES = 16;
    constexpr unsigned FRAMES = 32;
    menus.width = 3840;
    menus.height = 2160;
    if (name != "exchange_pictures") {
      menus.upscaler = (name == "exchange_pictures_fsr" ? UPSCALER_FSR : UPSCALER_XESS);
      SetEnvironmentVariableW(L"RENODX_TW_TEST_FSR_FIXED_TIME", L"1");
    }
    const bool nvidia = menus.upscaler == UPSCALER_DLSS;
    menus.guides = nvidia;
    menus.reconstruction = reconstruction_f;
    const size_t texels = size_t{DRAWN_WIDTH} * DRAWN_HEIGHT;
    const auto halton = [](unsigned index, unsigned base) {
      float result = 0.f;
      for (float fraction = 1.f / static_cast<float>(base); index > 0; index /= base, fraction /= static_cast<float>(base)) result += fraction * static_cast<float>(index % base);
      return result;
    };
    // The scene by the display's pixels: slanted bars, a ramp behind them, a coloured checker; the guides and the depth follow the checker.
    const auto checker = [](float x, float y) { return ((static_cast<int>(x / 61.f) + static_cast<int>(y / 47.f)) & 1) != 0; };
    using Half4 = std::array<uint16_t, 4>;
    using DirectX::PackedVector::XMConvertFloatToHalf;
    std::vector<std::vector<Half4>> colours(PHASES, std::vector<Half4>(texels));
    std::vector<std::vector<uint8_t>> checks(PHASES, std::vector<uint8_t>(texels));
    std::array<std::array<float, 2>, PHASES> jitters;
    for (unsigned phase = 0; phase < PHASES; ++phase) {
      jitters[phase] = {halton(phase + 1, 2) - 0.5f, halton(phase + 1, 3) - 0.5f};
      for (size_t index = 0; index < texels; ++index) {
        const float x = (static_cast<float>(index % DRAWN_WIDTH) + 0.5f - jitters[phase][0]) * 3840.f / DRAWN_WIDTH;
        const float y = (static_cast<float>(index / DRAWN_WIDTH) + 0.5f - jitters[phase][1]) * 2160.f / DRAWN_HEIGHT;
        const float along = (x * 0.8f + y * 0.6f) / 23.f;
        const float bar = (along - std::floor(along)) < 0.3f ? 0.45f : 0.f;
        const float ramp = 0.02f + 0.4f * x / 3840.f;
        const bool odd = checker(x, y);
        checks[phase][index] = odd ? 1 : 0;
        colours[phase][index] = {XMConvertFloatToHalf(ramp + bar), XMConvertFloatToHalf(ramp + (odd ? 0.3f : 0.05f)), XMConvertFloatToHalf(bar + (odd ? 0.05f : 0.25f)),
                                 XMConvertFloatToHalf(1.f)};
      }
    }
    std::vector<float> depth(texels);
    std::vector<uint32_t> albedo(texels);
    std::vector<uint32_t> specular(texels);
    std::vector<Half4> normals(texels);
    std::vector<uint8_t> roughness(texels);
    std::vector<uint16_t> shown(size_t{3840} * 2160 * 4);
    ComPtr<ID3D11Texture2D> staging;
    const auto play = [&](std::array<UINT, 2> input, bool reconstruct, size_t shift) {
      menus.input = input;
      bool all = true;
      for (unsigned frame = 0; frame < FRAMES; ++frame) {
        const unsigned phase = frame % PHASES;
        all = menus.Frame([&] {
          auto* const context = menus.game.context.Get();
          for (size_t index = 0; index < texels; ++index) {
            const bool odd = checks[phase][index] != 0;
            depth[index] = odd ? 0.4f : 0.7f;
            albedo[index] = odd ? 0xFF4080C0u : 0xFFA09060u;
            specular[index] = odd ? 0xFF0A0A0Au : 0xFF303030u;
            normals[index] = odd ? Half4{XMConvertFloatToHalf(0.6f), 0, XMConvertFloatToHalf(-0.8f), 0} : Half4{0, 0, XMConvertFloatToHalf(-1.f), 0};
            roughness[index] = odd ? 200 : 90;
          }
          BeforeSharedWrites(context);
          // `shift` columns to the left; the last ones then hold what is right of them in memory: the next row's first.
          const D3D11_BOX box = {.left = 0, .top = 0, .front = 0, .right = DRAWN_WIDTH, .bottom = DRAWN_HEIGHT - 1, .back = 1};
          context->UpdateSubresource(bridge.color.texture.Get(), 0, &box, colours[phase].data() + shift, DRAWN_WIDTH * 8, 0);
          context->UpdateSubresource(bridge.depth.texture.Get(), 0, &box, depth.data() + shift, DRAWN_WIDTH * 4, 0);
          if (nvidia) {
            context->UpdateSubresource(bridge.diffuse_albedo.texture.Get(), 0, &box, albedo.data() + shift, DRAWN_WIDTH * 4, 0);
            context->UpdateSubresource(bridge.specular_albedo.texture.Get(), 0, &box, specular.data() + shift, DRAWN_WIDTH * 4, 0);
            context->UpdateSubresource(bridge.normals.texture.Get(), 0, &box, normals.data() + shift, DRAWN_WIDTH * 8, 0);
            context->UpdateSubresource(bridge.roughness.texture.Get(), 0, &box, roughness.data() + shift, DRAWN_WIDTH, 0);
          }
          return bridge_api::Evaluate(context, DRAWN_WIDTH, DRAWN_HEIGHT, jitters[phase][0], jitters[phase][1], frame == 0, PRESET_K, reconstruct ? &reconstruction_f : nullptr,
                                      nvidia ? nullptr : &PROJECTION);
        }) && all;
      }
      Check(all && bridge.input_width == input[0] && (!reconstruct || bridge.reconstructing), "every frame evaluated");
      D3D11_TEXTURE2D_DESC desc = {};
      bridge.output.texture->GetDesc(&desc);
      desc.Usage = D3D11_USAGE_STAGING;
      desc.BindFlags = 0;
      desc.MiscFlags = 0;
      desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
      Check(desc.Width == 3840 && desc.Height == 2160 && desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT, "the output's size and format");
      Check(staging || SUCCEEDED(menus.game.device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf())), "a texture to read");
      menus.game.context->CopyResource(staging.Get(), bridge.output.texture.Get());
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      Check(SUCCEEDED(menus.game.context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "the output read");
      std::vector<float> picture(size_t{3840} * 2160 * 3);
      for (size_t row = 0; row < 2160; ++row) {
        const auto* const halves = reinterpret_cast<const uint16_t*>(static_cast<const uint8_t*>(mapped.pData) + row * mapped.RowPitch);
        for (size_t column = 0; column < 3840; ++column) {
          for (size_t channel = 0; channel < 3; ++channel) picture[(row * 3840 + column) * 3 + channel] = DirectX::PackedVector::XMConvertHalfToFloat(halves[column * 4 + channel]);
        }
      }
      menus.game.context->Unmap(staging.Get(), 0);
      return picture;
    };
    // The share of pixels outside 2 / 255, and the largest share in a 16 x 16 block.
    const auto outside = [](const std::vector<float>& one, const std::vector<float>& other) {
      std::vector<unsigned> blocks(size_t{240} * 135);
      size_t count = 0;
      for (size_t index = 0; index < size_t{3840} * 2160; ++index) {
        bool far_off = false;
        for (size_t channel = 0; channel < 3; ++channel) far_off = far_off || !(std::abs(one[index * 3 + channel] - other[index * 3 + channel]) <= 2.f / 255.f);
        if (!far_off) continue;
        ++count;
        ++blocks[index / 3840 / 16 * 240 + index % 3840 / 16];
      }
      return std::array<double, 2>{double(count) / (3840.0 * 2160.0), double(std::ranges::max(blocks)) / 256.0};
    };
    const auto inside_bar = [](const std::array<double, 2>& found) { return found[0] <= 0.001 && found[1] <= 0.05; };
    constexpr std::array<UINT, 2> WHOLE = {3840, 2160};
    constexpr std::array<UINT, 2> DRAWN = {DRAWN_WIDTH, DRAWN_HEIGHT};
    menus.input = WHOLE;
    menus.EvaluateSoon(nvidia, "the first picture");
    for (const bool reconstruct : {false, true}) {
      if (reconstruct && !nvidia) break;
      const auto in_corner = play(WHOLE, reconstruct, 0);
      const auto corner_again = play(WHOLE, reconstruct, 0);
      const auto sized = play(DRAWN, reconstruct, 0);
      const auto sized_again = play(DRAWN, reconstruct, 0);
      const auto shifted = play(DRAWN, reconstruct, 1);
      double mean = 0.0;
      for (const float value : in_corner) mean += value;
      mean /= static_cast<double>(in_corner.size());
      const std::array found = {outside(in_corner, sized), outside(in_corner, corner_again), outside(sized, sized_again), outside(in_corner, shifted)};
      std::printf("RESULT exchange_pictures %s: outside 2 / 255 (all, worst block): %.5f %% %.1f %%; the display's twice %.5f %% %.1f %%, the render size's twice %.5f %% %.1f %%; one pixel off %.3f %% %.1f %%; mean %.3f\n",
                  reconstruct ? "Ray Reconstruction F" : (nvidia ? "DLSS K" : bridge.status.c_str()), found[0][0] * 100.0, found[0][1] * 100.0, found[1][0] * 100.0, found[1][1] * 100.0, found[2][0] * 100.0, found[2][1] * 100.0,
                  found[3][0] * 100.0, found[3][1] * 100.0, mean);
      Check(mean > 0.1 && mean < 1.0, "a picture");
      Check(inside_bar(found[1]) && inside_bar(found[2]), "the same arm twice");
      Check(inside_bar(found[0]), "the same picture from inputs of the render size");
      Check(!inside_bar(found[3]), "CONTROL one pixel off is found");
    }
    return end();
  }
  if (name == "generation" || name == "generation_loss") {
    // Frame generation told with both of NVIDIA's upscaler runtimes, as the add-on does for DLSS and for Ray Reconstruction:
    // Streamline first, the set's open finds it made. FSR beside it takes DLSS's feature, not its runtime. `generation_loss`: a removed
    // device beside it (RENODX_TW_TEST_DEVICE_REMOVAL=20, Ray Reconstruction's 20th): the helper ends for a fresh one.
    const bool loss = name == "generation_loss";
    menus.guides = loss;
    menus.generated = DXGI_FORMAT_R10G10B10A2_UNORM;
    constexpr uint32_t WITH_DLSS = WARM_FRAME_GENERATION | WARM_DLSS | WARM_RECONSTRUCTION;
    menus.Tell(WITH_DLSS, "frame generation and both upscaler runtimes made in the menus");
    const std::string log = ReadHelperLog();
    const size_t streamline = log.find("frame generation's Streamline in");
    const size_t super_resolution = log.find("DLSS's runtime in");
    const size_t reconstruction = log.find(RECONSTRUCTION_MADE);
    Check(super_resolution != std::string::npos && reconstruction != std::string::npos && streamline < std::min(super_resolution, reconstruction),
          "Streamline first, NGX after it");
    menus.EvaluateSoon(loss, "the battle's first picture beside frame generation");
    if (!loss) {
      for (unsigned frame = 0; frame < 60; ++frame) Check(menus.Evaluate(false), "DLSS beside Streamline");
      Check(Lines("Frame generation (DLSS) opened in") == 1, "frame generation's set opened");
      Check(Lines(RECONSTRUCTION_MADE) == 1 && Lines("Ray Reconstruction created") == 0, "Ray Reconstruction's runtime alone beside them");
      menus.upscaler = UPSCALER_FSR;
      menus.features = WARM_FRAME_GENERATION;
      for (const auto started = Clock::now(); Lines("DLSS let go: FSR / XeSS took over") == 0 && MsSince(started) < 60000.0;) menus.Evaluate(false);
      Check(Lines("DLSS let go: FSR / XeSS took over") == 1, "FSR: DLSS's feature let go");
      menus.PresentFor(2500.0);
      menus.features = WITH_DLSS;
      menus.PresentFor(2500.0);  // the idle wake that makes what is asked for, not among the frames counted below
      menus.upscaler = UPSCALER_DLSS;
      menus.EvaluateSoon(false, "DLSS again");
      for (unsigned frame = 0; frame < 60; ++frame) Check(menus.Evaluate(false), "DLSS beside Streamline after FSR");
      Check(Lines("Initialized public D3D11 NGX SDK") == 1, "DLSS's runtime stays beside Streamline");
      return end();
    }
    SetEnvironmentVariableW(L"RENODX_TW_TEST_DEVICE_REMOVAL", nullptr);
    const auto started = Clock::now();
    while (bridge.restarts == 0 && MsSince(started) < END_LIMIT) {
      ForgetEndedHelper();
      menus.Evaluate(true);
    }
    Check(bridge.restarts == 1, "a fresh helper after the removal");
    menus.Present();
    menus.EvaluateSoon(true, "Ray Reconstruction runs on the fresh helper");
    for (unsigned frame = 0; frame < 60; ++frame) Check(menus.Evaluate(true), "and goes on");
    return end();
  }
  if (name == "losses_kept") {
    // R-3667: a GPU reset pauses some of ray tracing's options until the game restarts, a second one leaves it off, whatever helper runs.
    // RENODX_TW_TEST_REMOVAL=5 takes ray tracing's device at each helper's 5th trace, RENODX_TW_TEST_DEVICE_REMOVAL=20 Ray Reconstruction's at
    // the first helper's 20th evaluation, beside Streamline: that helper ends for a fresh one.
    constexpr std::string_view LOST = "A GPU reset removed ray tracing's device (";
    constexpr std::string_view OFF = "[TW ray tracing] Off until the game restarts (a second GPU reset)";
    constexpr std::string_view AGAIN = "[TW ray tracing] Started again on a new device";
    menus.guides = true;
    menus.rays = true;
    menus.generated = DXGI_FORMAT_R10G10B10A2_UNORM;
    menus.Tell(WARM_FRAME_GENERATION | WARM_RECONSTRUCTION | WARM_RAY_TRACING, "frame generation, Ray Reconstruction and ray tracing made in the menus");
    SetEnvironmentVariableW(L"RENODX_TW_TEST_DEVICE_REMOVAL", nullptr);
    const auto trace_until = [&](const auto& seen, const char* what) {
      for (const auto started = Clock::now(); !seen() && MsSince(started) < END_LIMIT;) menus.Trace();
      Check(seen(), what);
    };
    trace_until([&] { return Lines(LOST) == 1 && Lines(AGAIN) == 1; }, "the first helper's rays lost and started again");
    for (const auto started = Clock::now(); bridge.restarts == 0 && MsSince(started) < END_LIMIT;) {
      ForgetEndedHelper();
      menus.Evaluate(true);
    }
    Check(bridge.restarts == 1 && bridge.shared != nullptr && bridge.shared->rt_losses == 1, "a fresh helper, told of the first reset");
    menus.EvaluateSoon(true, "Ray Reconstruction runs on the fresh helper");
    Check(Lines("GPU resets took its device 1 times before this helper") == 1, "the fresh helper pauses what the first one paused");
    trace_until([&] { return Lines(LOST) == 1 && Lines(OFF) + Lines(AGAIN) == 1; }, "the fresh helper's rays lost");
    Check(Lines(OFF) == 1 && bridge.shared->rt_losses == 2, "the second reset leaves ray tracing off");
    menus.EvaluateSoon(true, "Ray Reconstruction goes on without the rays");
    // The game's device went too: the add-on comes anew with the next one (Attila's order, device_loss.hpp).
    Shutdown();
    CheckClosed();
    ForgetEndedHelper();
    bridge.restarts = 0;
    bridge.rt_device_next = 0;
    menus.EvaluateSoon(true, "an add-on loaded anew");
    Check(bridge.shared->rt_losses == 2 && Lines("GPU resets took its device 2 times before this helper: off") == 1, "its helper leaves ray tracing off");
    menus.Trace();
    Check(std::string_view(bridge.shared->rt_status).starts_with("Ray tracing off after repeated failures"), "and says so");
    return end();
  }
  if (name == "making_taken") {
    // Rays turned on in a battle, their making 6 s long (RENODX_TW_TEST_SCENE_MAKING_DELAY_MS=6000), no request held up by it
    // (R-2918); then 1.6 s without a frame (alt-tab, a hitch). Their set must open once they are made.
    menus.Tell(WARM_DLSS, "DLSS's runtime made in the menus");
    menus.EvaluateSoon(false, "the battle with DLSS alone");
    for (unsigned frame = 0; frame < 20; ++frame) menus.Evaluate(false);
    menus.features = WARM_DLSS | WARM_RAY_TRACING;
    menus.rays = true;
    unsigned skipped = 0;
    unsigned ran = 0;
    (menus.Evaluate(false) ? ran : skipped) += 1;
    menus.Trace();
    Sleep(1600);
    // 18 s, or longer where a busy PC makes the rays slower.
    for (const auto started = Clock::now(); MsSince(started) < 18000.0 || (Lines(RAYS_OPENED) == 0 && MsSince(started) < END_LIMIT);) {
      (menus.Evaluate(false) ? ran : skipped) += 1;
      menus.Trace();
    }
    std::printf("  frames with DLSS %u, without %u; 'Ray tracing opened in' lines %u, made on their own thread after the request %u, warmed %u\n", ran, skipped,
                Lines("Ray tracing opened in"), Lines("made on their own thread in"), Lines("Warmed ahead (the settings): Ray Reconstruction not asked, ray tracing"));
    Check(Lines("Ray tracing opened in") == 1, "ray tracing's set opened once it was made");
    std::printf("RESULT making_taken: the request that asked for the rays held %ld ms by them\n", HeldByRays());
    Check(HeldByRays() >= 0 && HeldByRays() <= 500 && skipped == 0, "no request held up by the rays it asks for");
    return end();
  }
  if (name == "refused_battle") {
    // Windows refuses ray tracing's device while GPU resets are fresh (R-2938; RENODX_TW_TEST_SCENE_REFUSED=<k>: the first k), and a set of
    // another size comes meanwhile: DLSS answers every frame, no request makes the rays, they come by themselves after the last refusal.
    // The same battle first without a refusal: its longest request is the other's measure. The game's log gets a line each time the part
    // of ray tracing's status before ": " changes (dlaa_bridge.hpp Evaluate): the first start, the refusal, the start that is not refused,
    // the rays, and one to spare. RENODX_TW_TEST_SCENE_MAKING_DELAY_MS=300 with it: a remake long enough to be seen.
    std::array<wchar_t, 16> value = {};
    Check(GetEnvironmentVariableW(L"RENODX_TW_TEST_SCENE_REFUSED", value.data(), static_cast<DWORD>(value.size())) != 0, "RENODX_TW_TEST_SCENE_REFUSED=<k> for this case");
    const long refusals = std::wcstol(value.data(), nullptr, 10);
    constexpr std::string_view REFUSED = "no D3D12 device on the game's GPU";
    constexpr std::string_view MADE_INSIDE = "(device and pipelines ";
    std::array<double, 2> longest = {};
    for (const bool refused : {false, true}) {
      SetEnvironmentVariableW(L"RENODX_TW_TEST_SCENE_REFUSED", refused ? value.data() : nullptr);
      menus.width = 1920;
      menus.height = 1080;
      menus.rays = false;
      menus.evaluated = 0;
      menus.Tell(WARM_DLSS, "DLSS's runtime made in the menus");
      menus.EvaluateSoon(false, "the battle with DLSS alone");
      for (unsigned frame = 0; frame < 20; ++frame) menus.Evaluate(false);
      menus.features = WARM_DLSS | WARM_RAY_TRACING;
      menus.rays = true;
      unsigned skipped = 0;
      unsigned said = 0;
      std::string last_said;
      const auto frame = [&] {
        skipped += menus.Evaluate(false) ? 0u : 1u;
        const std::string status = TraceStatus();
        if (const std::string line = status.substr(0, status.find(": ")); line != last_said) {
          last_said = line;
          ++said;
        }
        menus.Trace();
      };
      const auto asked = Clock::now();
      do frame();
      while (refused && Lines(REFUSED) == 0 && MsSince(asked) < END_LIMIT);
      const auto first_refusal = Clock::now();
      menus.longest_request = 0.0;
      menus.width = 1600;
      menus.height = 900;
      while (Lines(RAYS_OPENED) == 0 && MsSince(first_refusal) < END_LIMIT) frame();
      const double opened_ms = MsSince(first_refusal);
      longest[refused ? 1 : 0] = menus.longest_request;
      for (unsigned after = 0; after < 120; ++after) frame();
      const std::string log = ReadHelperLog();
      long inside = 0;
      for (size_t at = log.find(MADE_INSIDE); at != std::string::npos; at = log.find(MADE_INSIDE, at + 1)) {
        inside = std::max(inside, std::strtol(log.c_str() + at + MADE_INSIDE.size(), nullptr, 10));
      }
      const size_t made = log.rfind(RAYS_MADE);
      const long making_ms = (made == std::string::npos) ? 0 : std::strtol(log.c_str() + made + RAYS_MADE.size(), nullptr, 10);
      std::printf("RESULT refused_battle, %ld refused: opened %.0f ms after %s, made in %ld ms on its own thread, at most %ld ms of it inside a request; the longest "
                  "request %.1f ms; %u frames without DLSS; the refusal said %u times, opened %u times, %u lines in the game's log\n",
                  refused ? refusals : 0L, opened_ms, refused ? "the first refusal" : "the rays were asked for", making_ms, inside, menus.longest_request, skipped, Lines(REFUSED),
                  Lines(RAYS_OPENED), said);
      if (refused) {
        Check(inside <= 500, "no request makes the refused rays");
        Check(longest[1] <= longest[0] + 500.0, "no request longer than without a refusal");
        Check(skipped == 0, "DLSS answers every frame");
        Check(Lines(REFUSED) == 1 && Lines(RAYS_OPENED) == 1, "the refusal said once, the rays opened once");
        Check(said <= 5, "the refusal is one line in the game's log, not two a second");
        Check(opened_ms <= (1000.0 * static_cast<double>(refusals)) + 5000.0 + static_cast<double>(making_ms), "the rays back by themselves");
      } else {
        Check(Lines(RAYS_OPENED) != 0, "the rays opened without a refusal");
        Shutdown();
        CheckClosed();
        ForgetEndedHelper();
        // The next helper's log starts anew; Tell counts its lines from this one's.
        std::array<wchar_t, MAX_PATH> exe = {};
        GetModuleFileNameW(nullptr, exe.data(), MAX_PATH);
        Check(DeleteFileW((std::filesystem::path(exe.data()).parent_path() / L"renodx-tw-dlaa64.log").c_str()) != FALSE, "the ended helper's log removed");
      }
    }
    return end();
  }
  if (name == "no_room_once" || name == "no_room") {
    // Ray tracing made in the menu finds no video memory (RENODX_TW_TEST_START_NO_ROOM=<k>: the process's first k starts). `_once`: k = 1,
    // the battle's first set makes it anew and the rays run. Else k = 9: no rays, and half a minute into the battle the word still
    // names the memory, long after the ten seconds of the last refusal (dlaa_bridge.h ShortMemory).
    const bool once = name == "no_room_once";
    menus.features = WARM_DLSS | WARM_RAY_TRACING;
    Check(menus.PresentUntil([] { return RaysMade() == 1; }), "ray tracing's making in the menu over");
    // Its cause is the last check's: a helper that says it too late must fail there.
    Check(Lines("Ray tracing: D3D12 buffers failed") != 0, "the menu's start found no memory");
    menus.PresentFor(15000);
    menus.rays = true;
    menus.EvaluateSoon(false, "the battle");
    auto made = Clock::now();  // the rays' making is over: on a full PC it took up to 101 s
    unsigned without_dlss = 0;
    unsigned traced = 0;
    std::string word;
    while (MsSince(made) < (once ? 20000.0 : 30000.0) && !(once && traced > 60)) {
      if (TraceStarting()) {
        made = Clock::now();
      }
      without_dlss += menus.Evaluate(false) ? 0u : 1u;
      menus.Trace();
      word = TraceStatus();
      traced += (Lines(RAYS_OPENED) != 0) ? 1u : 0u;
    }
    std::printf("RESULT %.*s: %u frames with the rays, %u without DLSS, the last word '%s'\n", static_cast<int>(name.size()), name.data(), traced, without_dlss, word.c_str());
    Check(without_dlss == 0, "DLSS answers every frame");
    if (once) {
      Check(traced > 60 && Lines(RAYS_OPENED) == 1 && !RaysOffForMemory(), "the rays run in the first battle");
    } else {
      Check(traced == 0, "no rays without memory");
      Check(word.find(RAYS_OFF_MEMORY) != std::string::npos && RaysOffForMemory() && !RaysOff(), "the word names the memory");
    }
    return end();
  }
  if (name == "open_refused" || name == "open_refused_other") {
    // One of the first set's textures can't be opened by ray tracing (RENODX_TW_TEST_OPEN_REFUSED=<n>: the positions are the second, the
    // places' second picture the seventh): for want of memory the word says the likely cause for as long as the set stands, for another
    // reason (`_other`, -<n>) it names none. The next set has its old word back, and its rays.
    menus.Tell(WARM_DLSS | WARM_RAY_TRACING, "DLSS and ray tracing made in the menus");
    menus.rays = true;
    menus.places = 2;
    menus.EvaluateSoon(false, "the battle");
    for (auto made = Clock::now(); MsSince(made) < 12000.0;) {  // behind the rays' making
      if (TraceStarting()) {
        made = Clock::now();
      }
      menus.Evaluate(false);
      menus.Trace();
    }
    const std::string refused = TraceStatus();
    menus.width = 1600;
    menus.height = 900;
    for (const auto started = Clock::now(); Lines(RAYS_OPENED) == 0 && MsSince(started) < END_LIMIT;) {
      menus.Evaluate(false);
      menus.Trace();
    }
    for (unsigned frame = 0; frame < 30; ++frame) {
      menus.Evaluate(false);
      menus.Trace();
    }
    const std::string next = TraceStatus();
    std::printf("RESULT %.*s: the refused set's word '%s', the next set's '%s'\n", static_cast<int>(name.size()), name.data(), refused.c_str(), next.c_str());
    Check(refused.starts_with("Ray tracing: the add-on's shared textures could not be opened (0x"), "the refusal is the set's word");
    Check((refused.find(RAYS_OFF_MEMORY) != std::string::npos) == (name == "open_refused"), "the likely cause for want of memory, and for nothing else");
    Check(Lines(RAYS_OPENED) == 1 && next.find("could not be opened") == std::string::npos && !RaysOffForMemory(), "the next set's rays run and say so");
    return end();
  }
  if (name == "refused_upscaler") {
    // FSR's and ray tracing's devices both refused at the start (RENODX_TW_TEST_UPSCALER_REFUSED=1, RENODX_TW_TEST_SCENE_REFUSED=1,
    // RENODX_TW_TEST_SCENE_MAKING_DELAY_MS=1: each making says its start): FSR's again first, ray tracing's once FSR has its own. FSR's comes
    // later in a request than ray tracing's, and would wait for it.
    menus.upscaler = UPSCALER_FSR;
    menus.rays = true;
    const auto makings = [] { return Lines("Test: ray tracing's making held"); };
    unsigned refused_frames = 0;
    bool upscaler_refused = false;
    for (const auto started = Clock::now(); makings() < 2 && MsSince(started) < END_LIMIT;) {
      menus.Trace();
      if (makings() == 2) break;
      menus.Evaluate(false);
      if (makings() == 2) break;
      upscaler_refused = std::string_view(bridge.status).starts_with("Upscaling: no D3D12 device");
      refused_frames += (upscaler_refused ? 1u : 0u);
    }
    std::printf("RESULT refused_upscaler: FSR's device refused in %u frames, %s when ray tracing's was asked for again\n", refused_frames,
                upscaler_refused ? "still refused" : "made");
    Check(refused_frames != 0 && makings() == 2, "both refused, ray tracing's asked for again");
    Check(!upscaler_refused, "FSR's device first, then ray tracing's");
    for (const auto started = Clock::now(); Lines(RAYS_OPENED) == 0 && MsSince(started) < END_LIMIT;) {
      menus.Evaluate(false);
      menus.Trace();
    }
    Check(Lines(RAYS_OPENED) == 1, "the rays back by themselves");
    return end();
  }
  if (name == "other_card") {
    // A card without ray tracing is no refusal (RENODX_TW_FAKE_VENDOR=1002, or RENODX_TW_TEST_SCENE_REFUSED=-1: no feature level 12_0;
    // RENODX_TW_TEST_SCENE_MAKING_DELAY_MS=1: each making says its start): one making, however long the battle.
    menus.features = WARM_DLSS | WARM_RAY_TRACING;
    menus.rays = true;
    Check(menus.PresentUntil([] { return Lines("Test: ray tracing's making held") != 0; }), "the rays' making started");
    unsigned answered = 0;
    for (const auto started = Clock::now(); MsSince(started) < 5000.0;) {
      answered += menus.Evaluate(false) ? 1u : 0u;
      menus.Trace();
    }
    std::printf("RESULT other_card: %u makings in 5 s, DLSS answered %u frames\n", Lines("Test: ray tracing's making held"), answered);
    Check(Lines("Test: ray tracing's making held") == 1 && Lines(RAYS_OPENED) == 0, "a card without ray tracing asked once");
    return end();
  }
  if (name == "all_in_battle") {
    // Ray tracing, Ray Reconstruction and frame generation all turned on in a battle with DLSS alone, in one new set: their
    // devices and runtimes made in one request beside the rays' programs. The longest request is reported (NVIDIA's runtimes
    // start in it; past 5 s, on a full PC, the frames go on without the helper until its answer). Ray
    // Reconstruction not made ahead (low memory, or switched on before the warm-ahead).
    menus.Tell(WARM_DLSS, "DLSS's runtime made in the menus");
    menus.EvaluateSoon(false, "the battle with DLSS alone");
    for (unsigned frame = 0; frame < 20; ++frame) menus.Evaluate(false);
    menus.features = WARM_DLSS | WARM_RECONSTRUCTION | WARM_RAY_TRACING | WARM_FRAME_GENERATION;
    menus.guides = true;
    menus.rays = true;
    menus.generated = DXGI_FORMAT_R10G10B10A2_UNORM;
    menus.longest_request = 0.0;
    for (const auto started = Clock::now(); Lines(RAYS_OPENED) == 0 && MsSince(started) < END_LIMIT;) {
      menus.Evaluate(true);
      menus.Trace();
    }
    std::printf("RESULT all_in_battle: the longest request %.1f ms\n", menus.longest_request);
    menus.EvaluateSoon(true, "the set's first request answered");  // the rays' line comes before frame generation's opening in it
    // A pause: the helper's idle wake (1 s without a request) finds made what the settings ask for, and starts nothing. Taken here,
    // so that no pause of a full PC's puts it (its requests skipped meanwhile) among the frames counted below.
    menus.PresentFor(2500.0);
    menus.EvaluateSoon(true, "Ray Reconstruction answers after a pause");
    Check(Lines("Initialized public D3D11 NGX SDK") == 1, "DLSS's runtime not started again beside Ray Reconstruction");
    for (unsigned frame = 0; frame < 60; ++frame) Check(menus.Evaluate(true), "Ray Reconstruction answers with the rays");
    std::printf("RESULT all_in_battle: the rays opened %u times, made %u times, Ray Reconstruction made %u times, frame generation opened %u times\n", Lines(RAYS_OPENED), RaysMade(),
                Lines(RECONSTRUCTION_MADE), Lines("Frame generation (DLSS) opened in"));
    Check(Lines(RAYS_OPENED) == 1 && RaysMade() == 1 && Lines(RECONSTRUCTION_MADE) == 1 && Lines("Frame generation (DLSS) opened in") == 1,
          "each made and opened once");
    Check(Faults() == 0, "nothing failed");
    return end();
  }
  if (name == "hit_textures_open") {
    // The add-on's block for the hits' textures comes while the rays run: the helper opens it behind lists that are out, and goes on.
    constexpr unsigned FRAMES = 30;
    menus.Tell(WARM_DLSS | WARM_RAY_TRACING, "DLSS and ray tracing made in the menus");
    menus.rays = true;
    unsigned frame = 0;
    unsigned traced = 0;
    const auto trace = [&] {
      menus.Frame([&] {
        const bool ran = TraceScene(menus.game.context.Get(), {.flags = RT_SUN_SHADOWS, .frame = frame++, .width = menus.width / 2, .height = menus.height / 2});
        traced += (ran ? 1u : 0u);
        return ran;
      });
    };
    for (const auto started = Clock::now(); traced < FRAMES && MsSince(started) < END_LIMIT;) trace();
    Check(traced == FRAMES, "traces without the block");
    namespace hit = twattila::hit_textures;
    const HANDLE mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(hit::Block), hit::BlockName(GetCurrentProcessId()).c_str());
    auto* block = (mapping != nullptr) ? static_cast<hit::Block*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(hit::Block))) : nullptr;
    Check(block != nullptr, "the block");
    if (block == nullptr) return 1;
    block->version = hit::BLOCK_VERSION;
    block->bytes = sizeof(hit::Block);
    const unsigned without_block = frame;
    const auto session = [&] { return std::atomic_ref(block->to_addon.session).load(); };
    for (const auto started = Clock::now(); session() == 0 && MsSince(started) < END_LIMIT;) trace();
    const unsigned opened_after = frame - without_block;
    Check(session() != 0, "the helper opened the block");
    traced = 0;
    for (unsigned more = 0; more < FRAMES; ++more) trace();
    std::printf("RESULT hit_textures_open: open after %u frames with the block, %u of %u traced after it, %u faults in the log\n", opened_after, traced, FRAMES, Faults());
    Check(traced == FRAMES && !bridge.failed && Faults() == 0 && Lines(RAYS_OPENED) == 1, "the rays go on in the same scene");
    UnmapViewOfFile(block);
    CloseHandle(mapping);
    return end();
  }
  if (name == "rays_late") {
    // The battle starts while ray tracing's programs are still made (RENODX_TW_TEST_SCENE_MAKING_DELAY_MS=8000): DLSS from the
    // first request on, none of them held up, the rays from the moment they are made, the upscaler's history started again
    // once with them.
    menus.features = WARM_DLSS | WARM_RAY_TRACING;
    menus.rays = true;
    const auto started = Clock::now();
    Check(menus.PresentUntil([&] { return bridge.shared != nullptr && bridge.shared->ready == READY_WARMED; }), "warmed ahead");
    std::printf("RESULT rays_late: ready for requests after %.0f ms\n", MsSince(started));
    Check(RaysMade() == 0, "ready before the rays' programs are made");
    unsigned skipped = 0;
    unsigned frames_before = 0;
    unsigned frames_with = 0;
    unsigned not_traced = 0;
    double longest_before = 0.0;
    double opening_frame = 0.0;
    std::string status;
    constexpr unsigned FRAMES_WITH_RAYS = 120;
    constexpr unsigned SKIPPED_TRACE = 60;  // one frame without its trace: no second reset
    while (frames_with < FRAMES_WITH_RAYS && MsSince(started) < END_LIMIT) {
      bool traced = false;
      double longest_request = 0.0;
      const auto timed = [&](const auto& request) {
        const auto asked = Clock::now();
        const bool ran = request();
        longest_request = std::max(longest_request, MsSince(asked));
        return ran;
      };
      const unsigned frame = frames_before + frames_with;
      const bool opened = Lines(RAYS_OPENED) != 0;  // else the helper may open them behind this frame's trace request
      const bool evaluated = menus.Frame([&] {
        if (frames_with != SKIPPED_TRACE) {
          traced = timed([&] {
            return TraceScene(menus.game.context.Get(), {.flags = RT_SUN_SHADOWS, .frame = frame, .width = menus.width / 2, .height = menus.height / 2});
          });
        }
        return timed([&] { return Evaluate(menus.game.context.Get(), menus.width / 2, menus.height / 2, 0.f, 0.f, frame == 0, 12, nullptr); });
      });
      skipped += (evaluated ? 0 : 1);
      if (Lines(RAYS_OPENED) == 0) {
        ++frames_before;
        longest_before = std::max(longest_before, longest_request);
        status = TraceStatus();
      } else {
        if (frames_with == 0) opening_frame = longest_request;
        if (opened && !traced && frames_with != SKIPPED_TRACE) ++not_traced;
        ++frames_with;
      }
    }
    std::printf("RESULT rays_late: %u frames before the rays (the longest request %.1f ms, the last status '%s'), %u with them (the opening one %.1f ms), "
                "%u without DLSS, %u without their trace; history restarts %u\n",
                frames_before, longest_before, status.c_str(), frames_with, opening_frame, skipped, not_traced, Lines(HISTORY_RESTARTED));
    Check(longest_before <= 500.0, "no request before the rays held up");
    Check(frames_before > 100 && skipped == 0, "DLSS answers from the first request on");
    Check(status.starts_with("Ray tracing starts: "), "the row says that the rays start");
    Check(frames_with == FRAMES_WITH_RAYS && Lines(RAYS_OPENED) == 1 && not_traced == 0, "ray tracing opened once, every trace since answered");
    Check(Lines(HISTORY_RESTARTED) == 1, "the upscaler's history started again once");
    Check(Faults() == 0, "nothing failed");
    return end();
  }
  if (name == "generation_beside_rays") {
    // Frame generation chosen while the rays' programs are made (RENODX_TW_TEST_SCENE_MAKING_DELAY_MS=8000): made at once.
    menus.features = WARM_DLSS | WARM_RAY_TRACING;
    Check(menus.PresentUntil([&] { return Lines(RAYS_STARTED) == 1 && bridge.shared->ready == READY_WARMED; }), "the rays started");
    menus.features |= WARM_FRAME_GENERATION;
    Check(menus.PresentUntil([] { return Lines("frame generation's Streamline in") == 1; }) && RaysMade() == 0, "Streamline up before the rays");
    Check(menus.PresentUntil([] { return RaysMade() == 1; }), "the rays made beside it");
    return end();
  }
  if (name == "cold_battle") {
    // rays_late and generation_beside_rays hold the making before its device, so little or nothing is compiled beside them. Here
    // the driver knows none of the shaders: Streamline's start and DLSS's frames beside the programs' real making (20 s).
    CopyHelper();
    menus.features = WARM_DLSS | WARM_RAY_TRACING;
    menus.rays = true;
    Check(menus.PresentUntil([&] { return Lines(RAYS_STARTED) == 1 && bridge.shared->ready == READY_WARMED; }), "the rays started");
    menus.features |= WARM_FRAME_GENERATION;
    Check(menus.PresentUntil([] { return Lines("frame generation's Streamline in") == 1; }) && RaysMade() == 0, "Streamline up while they compile");
    menus.EvaluateSoon(false, "DLSS answers while they compile");
    menus.longest_request = 0.0;
    unsigned frames = 0;
    unsigned skipped = 0;
    double longest = 0.0;
    for (const auto started = Clock::now(); Lines(RAYS_OPENED) == 0 && MsSince(started) < 900000.0; ++frames) {
      longest = menus.longest_request;  // without the opening one
      skipped += (menus.Evaluate(false) ? 0 : 1);
    }
    std::printf("RESULT cold_battle: %u frames beside the programs' making, %u without DLSS, the longest request %.1f ms\n", frames, skipped, longest);
    Check(frames > 100 && skipped == 0, "DLSS answers every frame meanwhile");
    Check(longest <= 500.0, "no request held up");
    menus.Trace();
    Check(Lines(RAYS_OPENED) == 1 && Lines(HISTORY_RESTARTED) == 1, "ray tracing opened once, the history started again once");
    Check(Faults() == 0, "nothing failed");
    Shutdown();
    CheckClosed();
    Check(DeleteFileW(helper_copy.c_str()) != FALSE, "the copy removed");
    return end();
  }
  if (name == "untold") {
    // An add-on that tells nothing (every other game; WarmAhead with nothing to make writes nothing): Ray Reconstruction ran,
    // then DLSS goes off without a new set (Ryse, Tales, Expeditions, Shogun 2): its runtime goes after 10 s, as before v41.
    menus.guides = true;
    menus.EvaluateSoon(true, "Ray Reconstruction runs");
    for (unsigned frame = 0; frame < 30; ++frame) menus.Evaluate(true);
    Check(bridge.shared->warm_serial == 0, "nothing told");
    menus.PresentFor(16000);
    Check(Lines(RECONSTRUCTION_RELEASED) == 1, "an add-on that tells nothing: let go after 10 s");
    return end();
  }
  if (name == "changed_while_warming") {
    // A second change told while the first is being made (RENODX_TW_TEST_WARM_DELAY_MS=3000): both made in the end, the last
    // one's display size answered.
    menus.features = WARM_DLSS;
    Check(menus.PresentUntil([&] { return bridge.shared != nullptr && bridge.shared->ready == READY_WARMING && Lines("Test: the warm-ahead") == 1; }), "warming");
    menus.features = WARM_DLSS | WARM_RECONSTRUCTION;
    menus.width = 1600;
    menus.height = 900;
    menus.Present();
    Check(bridge.shared->ready == READY_WARMING && bridge.shared->warm_serial == 2, "told while it warms");
    Check(menus.PresentUntil([&] { return Lines(RECONSTRUCTION_MADE) == 1 && bridge.shared->ready == READY_WARMED; }, 30000), "the second change made at the next idle wake");
    menus.guides = true;
    Check(menus.Prepare() && NgxRenderSizes(RENDER_SIZES_RR, {bridge.width, bridge.height}).has_value() && NgxRenderSizes(RENDER_SIZES_DLSS, {bridge.width, bridge.height}).has_value(), "both features' sizes at the new display's size");
    return end();
  }
  if (name == "low_memory_ends") {
    // RENODX_TW_TEST_FREE_COMMIT_GB="3 15": low memory for the first 15 s, then enough: ray tracing made at a later idle wake.
    menus.Tell(WARM_DLSS | WARM_RAY_TRACING, "DLSS's runtime made in the menus");
    Check(Lines("ray tracing not made ahead (tried again)") == 1 && RaysMade() == 0, "no ray tracing ahead on low memory");
    Check(menus.PresentUntil([] { return RaysMade() == 1; }, 60000), "ray tracing made once there is memory");
    return end();
  }
  if (name == "cold_start" || name == "cold_start_4") {
    // The first start after a new driver, its driver left alone (report only: when requests are answered, when the rays are made).
    // Everything the menus make, then the same copy again, its shaders known. `_4`: on four of the PC's threads, two cores where a
    // core has two (the helper inherits them).
    if (name == "cold_start_4") Check(SetProcessAffinityMask(GetCurrentProcess(), 0xF) != FALSE, "four threads");
    CopyHelper();
    for (const char* start : {"the first start", "the second start"}) {
      menus.features = WARM_DLSS | WARM_RECONSTRUCTION | WARM_RAY_TRACING;
      const auto started = Clock::now();
      double ready_ms = 0.0;
      Check(menus.PresentUntil([&] {
              const bool ready = bridge.shared != nullptr && bridge.shared->ready == READY_WARMED;
              if (ready && ready_ms == 0.0) ready_ms = MsSince(started);
              return bridge.failed || (ready && RaysMade() == 1);
            }, 1000000.0) && !bridge.failed, start);
      std::printf("RESULT %.*s: %s: requests answered after %.1f s, all made after %.1f s\n", static_cast<int>(name.size()), name.data(), start,
                  ready_ms / 1000.0, MsSince(started) / 1000.0);
      Shutdown();
      CheckClosed();
    }
    Check(DeleteFileW(helper_copy.c_str()) != FALSE, "the copy removed");
    return end();
  }
  std::fprintf(stderr, "no case %.*s\n", static_cast<int>(name.size()), name.data());
  return 2;
}

}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (argc > 2 && std::strcmp(argv[2], "rescue") == 0) return RescueStub(argc, argv);
  reshade::internal::get_reshade_module_handle(GetModuleHandleW(nullptr));
  bridge_api::first_answer_ms = 0;  // the game's waits, not a harness's
  Check(tw_test::PutHelperLogAway(END_LIMIT), "the last run's helper let go of the log");
  if (argc == 2 && std::string_view(argv[1]).starts_with("case=")) return RunCase(std::string_view(argv[1]).substr(5));
  // sizes: both | used | none (what the add-on's sizes request asks for); rr: Ray Reconstruction on; rays: the set with ray
  // tracing; trace: with one (empty scene's) trace request a frame before the evaluation; lead=<ms>: frames without a 3D scene
  // between the set and the first battle frame; dlaa: at the display's size; ahead=<ms>: the menus' presents before the set,
  // the settings told (WarmAhead).
  std::string_view sizes = "used";
  bool reconstruct = false;
  bool rays = false;
  bool trace = false;
  bool dlaa = false;
  DWORD lead_ms = 0;
  DWORD ahead_ms = 0;
  unsigned frames = 240;
  for (int index = 1; index < argc; ++index) {
    const std::string_view word = argv[index];
    if (word.starts_with("sizes=")) {
      sizes = word.substr(6);
    } else if (word == "rr") {
      reconstruct = true;
    } else if (word == "rays") {
      rays = true;
    } else if (word == "trace") {
      rays = true;
      trace = true;
    } else if (word == "dlaa") {
      dlaa = true;
    } else if (word.starts_with("lead=")) {
      lead_ms = std::strtoul(argv[index] + 5, nullptr, 10);
    } else if (word.starts_with("ahead=")) {
      ahead_ms = std::strtoul(argv[index] + 6, nullptr, 10);
    } else if (word.starts_with("frames=")) {
      frames = std::strtoul(argv[index] + 7, nullptr, 10);
    } else {
      std::fprintf(stderr, "usage: battle_start case=<name> | [sizes=both|used|none] [rr] [rays] [trace] [dlaa] [lead=<ms>] [ahead=<ms>] [frames=<n>]: not %s\n",
                   argv[index]);
      return 2;
    }
  }
  Game game;
  MakeGame(&game);
  constexpr UINT WIDTH = 3840;
  constexpr UINT HEIGHT = 2160;
  auto& bridge = bridge_api::bridge;
  const auto feature = reconstruct ? bridge_api::RENDER_SIZES_RR : bridge_api::RENDER_SIZES_DLSS;
  const uint32_t asked = (sizes == "both") ? 3u : (1u << feature);
  double longest_ahead = 0.0;
  for (const auto menu = Clock::now(); ahead_ms != 0 && MsSince(menu) < ahead_ms; Sleep(16)) {
    const auto present = Clock::now();
    bridge_api::WarmAhead(game.device.Get(),
                          (reconstruct ? bridge_api::WARM_RECONSTRUCTION : bridge_api::WARM_DLSS) | (rays ? bridge_api::WARM_RAY_TRACING : 0u),
                          bridge_api::UPSCALER_DLSS, WIDTH, HEIGHT);
    longest_ahead = std::max(longest_ahead, MsSince(present));
  }
  if (ahead_ms != 0) std::printf("the menus: %lu ms, the longest WarmAhead %.1f ms on the game's thread\n", ahead_ms, longest_ahead);
  const auto started = Clock::now();
  const auto prepare = [&] { return bridge_api::Prepare(game.device.Get(), WIDTH, HEIGHT, reconstruct, rays, DXGI_FORMAT_UNKNOWN, false); };
  Check(prepare(), "the set published (the helper started)");
  const double first_prepare = MsSince(started);
  std::printf("the first Prepare: %.1f ms on the game's thread\n", first_prepare);
  Sleep(lead_ms);
  const auto battle = Clock::now();
  double longest = 0.0;
  double waited = 0.0;
  unsigned without = 0;
  unsigned evaluated_frames = 0;
  for (unsigned frame = 0; frame < frames; ++frame) {
    const auto frame_started = Clock::now();
    const char* what = "prepare";
    bool evaluated = false;
    double trace_ms = 0.0;
    if (prepare()) {
      const auto known = bridge_api::NgxRenderSizes(feature, {bridge.width, bridge.height});
      const uint32_t ready = std::atomic_ref(bridge.shared->ready).load(std::memory_order_acquire);
      if (ready == 0 || ready == bridge_api::READY_WARMING) {
        what = "the helper not ready";
      } else if (sizes != "none" && !known) {
        what = "render sizes";
        bridge_api::AskRenderSizes(game.context.Get(), asked);
      } else {
        what = "evaluate";
        const auto size = (known && !dlaa) ? (*known)[bridge_api::RENDER_SIZES_PERFORMANCE] : bridge_api::RenderSizes{.width = WIDTH, .height = HEIGHT};
        if (trace) {
          bridge_api::TraceScene(game.context.Get(), {.flags = bridge_api::RT_SUN_SHADOWS, .frame = frame, .width = size.width, .height = size.height});
          trace_ms = MsSince(frame_started);
        }
        evaluated = bridge_api::Evaluate(game.context.Get(), size.width, size.height, 0.f, 0.f, evaluated_frames == 0, 12,
                                         reconstruct ? &RECONSTRUCTION : nullptr);
      }
    }
    const double ms = MsSince(frame_started);
    longest = std::max(longest, ms);
    waited += ms;
    if (evaluated) {
      if (evaluated_frames++ == 0) {
        std::printf("first evaluated frame %u, %.0f ms after the battle's first\n", frame, MsSince(battle));
      }
    } else {
      ++without;
    }
    if (ms >= 5.0) std::printf("frame %u at %.0f ms: %.1f ms in the bridge (%s; the trace %.1f)\n", frame, MsSince(battle) - ms, ms, what, trace_ms);
    game.QueueTail();
    Check(game.TailReached(), "the game's GPU gets past the helper's work");
    if (const double left = 16.0 - MsSince(frame_started); left > 0.0) Sleep(static_cast<DWORD>(left));
  }
  std::printf("RESULT sizes=%.*s %s%s%s ahead %lu lead %lu ms: first Prepare %.1f ms, longest wait %.1f ms, all waits %.1f ms, frames without DLSS %u, evaluated %u of %u\n",
              static_cast<int>(sizes.size()), sizes.data(), reconstruct ? "rr " : "dlss ", trace ? "trace " : (rays ? "rays (nothing traced) " : ""),
              dlaa ? "dlaa " : "", ahead_ms, lead_ms, first_prepare, longest, waited, without, evaluated_frames, frames);
  bridge_api::Shutdown();
  return 0;
}
