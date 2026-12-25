// A battle's start (R-2647), against the real helper on the GPU: how long the game's own thread stands in the bridge (the
// probe), and the helper warmed ahead in the menus (`case=<name>`: what is made, held, let go and said). The frame loop is
// EvaluateScene's (src/games/twattila/anti_aliasing.hpp): the set prepared, NGX's render sizes asked for until they are
// known, then one evaluation a frame at DLSS's size. No game, no ReShade: tw_helper_lifetime's host.
#define RENODX_TW_TEST_OPEN_BUDGET
#define main LifetimeMain
#include "test/tw_helper_lifetime/tests.cpp"
#undef main

#include <filesystem>

namespace {

using Clock = std::chrono::steady_clock;
double MsSince(Clock::time_point start) {
  return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

const bridge_api::RayReconstruction RECONSTRUCTION = {.world_to_view = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1},
                                                      .view_to_clip = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};

void MakeGame(Game* game) {
  Check(SUCCEEDED(D3D11CreateDevice(TestAdapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                                    game->device.GetAddressOf(), nullptr, game->context.GetAddressOf()))
            && SUCCEEDED(game->device.As(&game->device5)) && SUCCEEDED(game->context.As(&game->context4))
            && SUCCEEDED(game->device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&game->tail))),
        "the game's D3D11 device on the GPU");
}

// The helper's log so far (next to this exe), as it writes it.
std::string HelperLog() {
  std::wstring path(MAX_PATH, L'\0');
  path.resize(GetModuleFileNameW(nullptr, path.data(), MAX_PATH));
  path = path.substr(0, path.find_last_of(L"\\/")) + L"\\renodx-tw-dlaa64.log";
  std::string log;
  if (const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                      FILE_ATTRIBUTE_NORMAL, nullptr);
      file != INVALID_HANDLE_VALUE) {
    LARGE_INTEGER size = {};
    DWORD got = 0;
    GetFileSizeEx(file, &size);
    log.resize(static_cast<size_t>(size.QuadPart));
    ReadFile(file, log.data(), static_cast<DWORD>(log.size()), &got, nullptr);
    log.resize(got);
    CloseHandle(file);
  }
  return log;
}

unsigned Lines(std::string_view text) {
  const std::string log = HelperLog();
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
constexpr std::string_view RAYS_RELEASED = "[TW ray tracing] Off for 10 s: its memory released";
constexpr std::string_view RECONSTRUCTION_RELEASED = "NVIDIA's runtime shut down";

// How long the request that started ray tracing's making stood in it, by the helper's own clock (-1: no such request): a busy PC's
// slow set or DLSS start is not in it. Nor is the later request that opens the rays' set once they are made (0.15 s alone, 0.5 to
// 0.6 s on a PC short of memory): rays_late reports that one and holds every request before it under 500 ms.
long HeldByRays() {
  const std::string log = HelperLog();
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
    return bridge_api::Prepare(game.device.Get(), width, height, guides, rays, generated, false, upscaler);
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
      return bridge_api::Evaluate(game.context.Get(), width / 2, height / 2, 0.f, 0.f, evaluated++ == 0, 12, reconstruct ? &RECONSTRUCTION : nullptr);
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
      return bridge_api::TraceScene(game.context.Get(), {.flags = bridge_api::RT_SUN_SHADOWS, .width = width / 2, .height = height / 2});
    });
  }
};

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
  const auto end = [&] {
    Shutdown();
    CheckClosed();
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
    const auto known = menus.Prepare() ? NgxRenderSizes(RENDER_SIZES_RR) : std::nullopt;
    Check(known.has_value() && (*known)[RENDER_SIZES_PERFORMANCE].width == 960 && (*known)[RENDER_SIZES_PERFORMANCE].height == 540
              && !NgxRenderSizes(RENDER_SIZES_DLSS).has_value(),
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
    // Between battles Ray Reconstruction's runtime and feature stay while it is chosen (R-2431); off, with the guides still
    // there (DLSS beside path tracing), both go. `reconstruction_freed`: the test arm, its feature freed, the runtime kept
    // (RENODX_TW_TEST_FREE_RECONSTRUCTION=1).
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
    Check(menus.PresentUntil([] { return Lines(RECONSTRUCTION_RELEASED) == 1; }, 20000), "switched off: its runtime shut down");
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
  if (name == "generation" || name == "generation_loss") {
    // Frame generation told with the others: Streamline first, the set's open finds it made. `generation_loss`: a removed
    // device beside it (RENODX_TW_TEST_DEVICE_REMOVAL=20, Ray Reconstruction's 20th): the helper ends for a fresh one.
    const bool loss = name == "generation_loss";
    menus.guides = loss;
    menus.generated = DXGI_FORMAT_R10G10B10A2_UNORM;
    menus.Tell(WARM_FRAME_GENERATION | (loss ? WARM_RECONSTRUCTION : WARM_DLSS), "frame generation and the upscaler made in the menus");
    const std::string log = HelperLog();
    const size_t streamline = log.find("frame generation's Streamline in");
    const size_t upscaler = log.find(loss ? RECONSTRUCTION_MADE : std::string_view("DLSS's runtime in"));
    Check(streamline != std::string::npos && upscaler != std::string::npos && streamline < upscaler, "Streamline first, NGX after it");
    menus.EvaluateSoon(loss, "the battle's first picture beside frame generation");
    if (!loss) {
      for (unsigned frame = 0; frame < 60; ++frame) Check(menus.Evaluate(false), "DLSS beside Streamline");
      Check(Lines("Frame generation (DLSS) opened in") == 1, "frame generation's set opened");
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
      const std::string log = HelperLog();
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
    // start in it; past 5 s, on a full PC, the frames go on without the helper until its answer). Told what the add-on tells with
    // Ray Reconstruction on: not DLSS (anti_aliasing.hpp WarmAhead).
    menus.Tell(WARM_DLSS, "DLSS's runtime made in the menus");
    menus.EvaluateSoon(false, "the battle with DLSS alone");
    for (unsigned frame = 0; frame < 20; ++frame) menus.Evaluate(false);
    menus.features = WARM_RECONSTRUCTION | WARM_RAY_TRACING | WARM_FRAME_GENERATION;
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
    Check(Lines("Warmed ahead (the settings): DLSS's runtime in") == 1, "DLSS's runtime not started again beside Ray Reconstruction");
    for (unsigned frame = 0; frame < 60; ++frame) Check(menus.Evaluate(true), "Ray Reconstruction answers with the rays");
    std::printf("RESULT all_in_battle: the rays opened %u times, made %u times, Ray Reconstruction made %u times, frame generation opened %u times\n", Lines(RAYS_OPENED), RaysMade(),
                Lines(RECONSTRUCTION_MADE), Lines("Frame generation (DLSS) opened in"));
    Check(Lines(RAYS_OPENED) == 1 && RaysMade() == 1 && Lines(RECONSTRUCTION_MADE) == 1 && Lines("Frame generation (DLSS) opened in") == 1,
          "each made and opened once");
    Check(Faults() == 0, "nothing failed");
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
        if (!traced && frames_with != SKIPPED_TRACE) ++not_traced;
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
    Check(menus.Prepare() && NgxRenderSizes(RENDER_SIZES_RR).has_value() && NgxRenderSizes(RENDER_SIZES_DLSS).has_value(), "both features' sizes at the new display's size");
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
      const auto known = bridge_api::NgxRenderSizes(feature);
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
