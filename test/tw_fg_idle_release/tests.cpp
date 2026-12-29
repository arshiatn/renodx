// DLSS Frame Generation off for long gives its video memory back (R-2496; dlaa_helper/fg_d3d12.hpp ReleaseIdle): the real
// helper through the addon's bridge (dlaa_bridge.hpp), DLSS each frame, frame generation on and off, at 3840 x 2160.
// Everything runs on a desktop of its own: no window on the player's screen, no input (DLSS-G shows no generated frames
// there; it takes its memory all the same). The memory is the helper's own (its release line, "video memory A -> B MB"), so
// other programs on the card change nothing; on the whole card: tw_helper_lifetime/fg_memory.ps1, which takes the screen.
// Bars (12-23, before any run):
// M1 the first release ends at most 144 MB above the memory before frame generation's first start: 80 (R-2496's bar on the
//    whole card) and 64 of Windows' counter alone (a texture opened by two devices counts until the program ends, R-609).
// M2 each further on and off adds at most 69 MB (5, and the counter's 64).
// B1 on again after a release, in the middle of one, and after requests that just stopped: every present answered, no
//    failure, no lost device.
// S1 no error of Streamline in the helper's log (its warnings are printed, one line a kind).
// Must fail M1: helpers built with RENODX_TW_CONTROL_DEFINES CONTROL_FG_RELEASE_NO_PRESENTS (300 MB stay) and
// CONTROL_FG_RELEASE_NO_MARKERS (150 MB more than the right one).
// From DLSS's frame generation to FSR's or XeSS's while on (R-2919; main.cpp's open_generation), part `switch`; the
// helper's memory is read here (Windows' counter of its process, the one its own lines show):
// W1 FSR's (XeSS's) 14 s after the switch holds at most 144 MB (M1's bar) more than before DLSS's first start.
// W2 DLSS again 5 s after the switch (tried up to 3 times where FSR's start took so long that the release ended first: 10 s after
//    the switch): no frame missed in 14 s, no release meanwhile, and at least half of the rate
//    before the switch (a release that goes on beside it stops it and makes its buffers again after each); and DLSS-G is on
//    at its end (one that stays off misses nothing and is faster).
// W3 DLSS, FSR for 3 s, then XeSS for 14 s: the release goes on beside the third one, W1's bar and one line.
// W4 FSR again, the same size: its window is the top one of the game's, over DLSS's hidden one (frame_generation.hpp hides the
//    first it finds).
// W5 DLSS after its release with the same Reflex limit of 5 frames a second as before it: the limit holds again (the release
//    turned Reflex off, and no setting changed that would send it again).
// W6 the first release's second step after that limit takes under 500 ms (its five presents, paced, take 1000).
// W7 W3's switches let XeSS's chain, then FSR's go beside the requests, not in the one that starts the next (R-866): a line each.
//    Must fail it: a helper of before.
// W8 the next maker starts only once the FSR or XeSS chain before it has ended [Intel: xess_fg_developer_guide_english.md, Compatibility
//    with Third-Party Frame Generation Software]: XeSS to FSR, FSR to XeSS and XeSS to DLSS, each end held 1.5 s
//    (RENODX_TW_TEST_FG_END_MS); XeSS to FSR also while XeSS's chain is still being made. Must fail it:
//    CONTROL_FG_SWITCH_WAITS_FOR_NONE, and CONTROL_FG_SWITCH_FORGETS_PARKED by the latter alone;
// 6. FSR off for long: its chain ends beside the requests (W9) and starts again; it goes on after its requests just stopped.
// Must fail W1: CONTROL_FG_SWITCH_FREES_AT_ONCE (300 MB stay); must fail W2: CONTROL_FG_SWITCH_KEEPS_RELEASE;
// must fail W3, W4 and W6: CONTROL_FG_SWITCH_FORGETS (it leaves Reflex on too); must fail W5: CONTROL_FG_REFLEX_STAYS_OFF.
// P1 (only with a helper built with TEST_FG_LOG_SIMULATION, which writes them): each simulation end that Reflex gets has its
//    frame's start before it, also on the first frame after a pause. Must fail P1: CONTROL_FG_END_WITHOUT_START.
// Part `refused` (fg_proxy_d3d12.hpp MakeChain): FSR's first 5 starts lack memory, as on a full PC
// (RENODX_TW_TEST_FG_STARTS_REFUSED): the first for its thread, the second for its DXGI factory, three for one of the two queues
// AMD's library makes for itself (it ends the helper there). Bars (12-26, before any run):
// Q1 the wait is the status and one line of the log, frame generation is not given up, and the helper lives.
// Q2 it is asked again by itself: FSR starts within 30 s and not before 5 s (five waits of 1 s), then no frame of 60 is missed.
// Q3 off until its chain is gone, then on: a queue refused for another reason (E_INVALIDARG) gives FSR up within 30 s, the status
//    says so, the helper lives and DLSS answers.
// Must fail Q1 and Q2: CONTROL_FG_REFUSED_QUEUES_END_IT; must fail Q2 and Q3: CONTROL_FG_FSR_QUEUES_NOT_ASKED; must fail Q3 alone:
// CONTROL_FG_EVERY_REFUSAL_WAITS.
// tests.exe [child] [idle | switch | refused] (none: all parts): 0 passed, 1 failed, 2 not run (no frame generation here).
#include <windows.h>
#include <winternl.h>
#include <d3d11_4.h>
#include <d3dkmthk.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "../no_dialogs.hpp"
#include "src/games/twattila/dlaa_bridge.hpp"
#include "test/tw_helper_log.hpp"

extern "C" __declspec(dllexport) constexpr const char* NAME = "RenoDX FG idle release test";
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  [log] %s\n", message); }

using Microsoft::WRL::ComPtr;
namespace bridge_api = twattila::dlaa_bridge;

namespace {

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr uint32_t CYCLES = 4;
constexpr DWORD FRAME_MS = 16;

// The number behind `before` on each of the log's lines that hold `line`, in order.
std::vector<long> Numbers(const std::string& log, const std::string& line, const std::string& before) {
  std::vector<long> numbers;
  for (size_t at = log.find(line); at != std::string::npos; at = log.find(line, at + 1)) {
    const size_t number = log.find(before, at);
    if (number == std::string::npos || number > log.find('\n', at)) continue;
    numbers.push_back(std::strtol(log.c_str() + number + before.size(), nullptr, 10));
  }
  return numbers;
}

std::vector<long> Releases() { return Numbers(tw_test::ReadHelperLog(), "Frame generation off for 10 s: its memory released", " -> "); }

int Child(std::string_view part) {
  const WNDCLASSW window_class = {.lpfnWndProc = DefWindowProcW, .hInstance = GetModuleHandleW(nullptr), .lpszClassName = L"TwFgIdleRelease"};
  RegisterClassW(&window_class);
  const HWND window = CreateWindowExW(0, window_class.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 0, 0, WIDTH, HEIGHT, nullptr, nullptr, window_class.hInstance, nullptr);
  ComPtr<IDXGIFactory1> factory;
  ComPtr<IDXGIAdapter1> adapter;
  CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf()));
  for (UINT index = 0; SUCCEEDED(factory->EnumAdapters1(index, adapter.ReleaseAndGetAddressOf())); ++index) {
    DXGI_ADAPTER_DESC1 desc = {};
    adapter->GetDesc1(&desc);
    if (desc.VendorId == 0x10DE) break;
  }
  DXGI_ADAPTER_DESC1 adapter_desc = {};
  adapter->GetDesc1(&adapter_desc);
  D3DKMT_OPENADAPTERFROMLUID kernel_adapter = {.AdapterLuid = adapter_desc.AdapterLuid};
  if (D3DKMTOpenAdapterFromLuid(&kernel_adapter) < 0) {
    std::puts("NOT RUN: the adapter did not open for the memory counter");
    return 2;
  }
  // The helper's video memory now, in MB (its own lines' counter); -1: not read.
  const auto helper_memory = [&] {
    D3DKMT_QUERYVIDEOMEMORYINFO info = {.hProcess = bridge_api::bridge.process, .hAdapter = kernel_adapter.hAdapter, .MemorySegmentGroup = D3DKMT_MEMORY_SEGMENT_GROUP_LOCAL};
    return (D3DKMTQueryVideoMemoryInfo(&info) >= 0) ? static_cast<long>(info.CurrentUsage >> 20) : -1L;
  };
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  if (window == nullptr || FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) {
    std::puts("NOT RUN: no window or no device");
    return 2;
  }
  bridge_api::FrameRequest request = {.window = window, .multiplier = 2, .hud_recomposition = true, .hudless = true, .inputs = true, .width = WIDTH, .height = HEIGHT,
                                      .reset = true, .view_to_clip = {1.125f, 0, 0, 0, 0, 2, 0, 0, 0, 0, 1.0005f, 1, 0, 0, -1.0005f, 0},
                                      .camera = {0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1}, .near_plane = 1.f, .far_plane = 2000.f};
  request.view_projection = request.view_to_clip;
  request.previous_view_projection = request.view_to_clip;
  int failures = 0;
  const auto check = [&](bool passed, const std::string& what) {
    std::printf("%s: %s\n", (passed ? "PASS" : "FAIL"), what.c_str());
    if (!passed) ++failures;
  };
  uint32_t backend = bridge_api::FG_BACKEND_DLSS;  // frame generation's
  // One frame of the game: DLSS, then a present through frame generation when it is `on`. True: all of it answered.
  const auto frame = [&](bool on) {
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
    if (!bridge_api::Prepare(device.Get(), WIDTH, HEIGHT, false, false, (on ? DXGI_FORMAT_R10G10B10A2_UNORM : DXGI_FORMAT_UNKNOWN), false,
                             bridge_api::UPSCALER_DLSS, backend)) {
      Sleep(FRAME_MS);
      return false;
    }
    constexpr float GREY[4] = {0.3f, 0.3f, 0.3f, 1.f};
    constexpr float DEPTH[4] = {0.5f, 0.f, 0.f, 0.f};
    constexpr float STILL[4] = {};
    bridge_api::BeforeSharedWrites(context.Get());
    if (bridge_api::bridge.color.uav) context->ClearUnorderedAccessViewFloat(bridge_api::bridge.color.uav.Get(), GREY);
    if (bridge_api::bridge.depth.uav) context->ClearUnorderedAccessViewFloat(bridge_api::bridge.depth.uav.Get(), DEPTH);
    if (bridge_api::bridge.motion.uav) context->ClearUnorderedAccessViewFloat(bridge_api::bridge.motion.uav.Get(), STILL);
    bool answered = bridge_api::Evaluate(context.Get(), WIDTH, HEIGHT, 0.f, 0.f, request.reset, 11u);
    if (on) {
      bridge_api::BeforeSharedWrites(context.Get());
      context->ClearRenderTargetView(bridge_api::bridge.fg_hudless_rtv.Get(), GREY);
      ComPtr<ID3D11Resource> hudless;
      bridge_api::bridge.fg_hudless_rtv->GetResource(&hudless);
      context->CopyResource(bridge_api::bridge.fg_frame.Get(), hudless.Get());
      ++request.frame_index;
      answered = bridge_api::PresentFrame(context.Get(), request) && answered;
      request.reset = false;
    }
    context->Flush();
    Sleep(FRAME_MS);
    return answered;
  };
  // As the addon turns it off: one present with multiplier 0 hides the helper's window, then a set without its textures.
  const auto off = [&] {
    ++request.frame_index;
    const uint32_t multiplier = std::exchange(request.multiplier, 0u);
    bridge_api::PresentFrame(context.Get(), request);
    request.multiplier = multiplier;
    request.reset = true;
  };
  // DLSS alone first: the memory before frame generation (the helper's line at a set's first answer).
  bridge_api::first_answer_ms = 300000;
  const ULONGLONG asked = GetTickCount64();
  bool ready = false;
  while (!ready && GetTickCount64() - asked < 300000) ready = frame(false);
  for (int count = 0; ready && count < 120; ++count) frame(false);
  const std::vector<long> bases = Numbers(tw_test::ReadHelperLog(), "Memory at the set's first request answered", "video ");
  if (!ready || bases.empty()) {
    std::printf("NOT RUN: DLSS never answered (%s)\n", bridge_api::bridge.status.c_str());
    bridge_api::Shutdown();
    return 2;
  }
  const long base = bases.back();
  std::printf("  before frame generation: %ld MB\n", base);
  if (part == "refused") {
    constexpr const char* WAITS = "Windows has no free memory";
    backend = bridge_api::FG_BACKEND_FSR;
    request.reset = true;
    const ULONGLONG started = GetTickCount64();
    ULONGLONG refused_at = 0;
    bool failed = false;
    bool answered = false;
    while (!answered && !failed && GetTickCount64() - started < 60000 && (refused_at == 0 || GetTickCount64() - refused_at < 30000)) {
      answered = frame(true);
      failed = bridge_api::FrameGenerationFailed();
      if (refused_at == 0 && bridge_api::FrameGenerationStatus().find(WAITS) != std::string::npos) {
        refused_at = GetTickCount64();
        std::printf("  %s\n", bridge_api::FrameGenerationStatus().c_str());
      }
    }
    const ULONGLONG waited = (refused_at == 0 ? 0 : GetTickCount64() - refused_at);
    const size_t lines = Numbers(tw_test::ReadHelperLog(), WAITS, "(0x").size();
    const auto alive = [] { return WaitForSingleObject(bridge_api::bridge.process, 0) == WAIT_TIMEOUT; };
    check(refused_at != 0 && lines == 1 && !failed && alive(),
          std::format("Q1 the wait {} the status, {} lines of it, frame generation {}, the helper {}", (refused_at != 0 ? "is" : "is not"), lines,
                      (failed ? "given up" : "goes on"), (alive() ? "lives" : "is gone")));
    uint32_t missed = 0;
    for (int count = 0; answered && count < 60; ++count) missed += (frame(true) ? 0u : 1u);
    check(answered && waited >= 5000 && missed == 0,
          std::format("Q2 FSR {} {} ms after the refusal, {} of 60 frames missed ({})", (answered ? "started" : "did not start"), waited, missed,
                      bridge_api::FrameGenerationStatus()));
    // Off for longer than the idle time: the next frame with it on is a new start.
    off();
    for (const ULONGLONG stopped = GetTickCount64(); GetTickCount64() - stopped < 5000;) frame(false);
    bool given_up = false;
    bool started_again = false;
    for (const ULONGLONG again = GetTickCount64(); answered && !given_up && !started_again && GetTickCount64() - again < 30000;) {
      started_again = frame(true);
      given_up = bridge_api::FrameGenerationFailed();
    }
    const std::string reason = bridge_api::FrameGenerationStatus();
    bool dlss = false;
    for (const ULONGLONG without = GetTickCount64(); !dlss && GetTickCount64() - without < 10000;) dlss = frame(false);
    check(given_up && reason.find("Windows refused its queues (0x80070057)") != std::string::npos && dlss && alive(),
          std::format("Q3 FSR {} at a refusal for another reason, DLSS {}, the helper {} ({})", (given_up ? "given up" : "not given up"),
                      (dlss ? "answers" : "does not answer"), (alive() ? "lives" : "is gone"), reason));
  } else if (part == "idle") {
    // On for 2 s: the presents answered from the first one on, or 0.
    const auto on = [&](const std::string& when) {
      const ULONGLONG started = GetTickCount64();
      bool answered = false;
      while (!answered && GetTickCount64() - started < 30000 && !bridge_api::FrameGenerationFailed()) answered = frame(true);
      uint32_t missed = 0;
      for (int count = 0; answered && count < 120; ++count) missed += (frame(true) ? 0u : 1u);
      const uint32_t shown = bridge_api::FrameGenerationPresented() & 0xFFu;
      check(answered && missed == 0 && !bridge_api::FrameGenerationFailed(),
            std::format("B1 on {}: {} of 120 frames missed, {} shown a rendered frame ({})", when, missed, shown, bridge_api::FrameGenerationStatus()));
      return answered && !bridge_api::FrameGenerationFailed();
    };
    if (!on("for the first time") && bridge_api::FrameGenerationFailed()) {
      std::printf("NOT RUN: no frame generation here (%s)\n", bridge_api::FrameGenerationStatus().c_str());
      bridge_api::Shutdown();
      return 2;
    }
    for (uint32_t cycle = 1; cycle <= CYCLES; ++cycle) {
      const size_t before = Releases().size();
      off();
      const ULONGLONG stopped = GetTickCount64();
      while (Releases().size() == before && GetTickCount64() - stopped < 22000) frame(false);
      check(Releases().size() == before + 1, std::format("the release's line came {} ms after off", GetTickCount64() - stopped));
      for (int count = 0; count < 30; ++count) frame(false);
      on(std::format("again after release {}", cycle));
    }
    const std::vector<long> left = Releases();
    if (left.size() == CYCLES) {
      for (size_t index = 0; index < left.size(); ++index) std::printf("  left after release %zu: %ld MB\n", index + 1, left[index]);
      std::printf("LEFT %ld MB over the memory before\n", left.front() - base);
      check(left.front() - base <= 144, std::format("M1 the first release leaves {} MB over the memory before (at most 144)", left.front() - base));
      const long rise = (left.back() - left.front()) / static_cast<long>(CYCLES - 1);
      check(rise <= 69, std::format("M2 {} MB more each on and off (at most 69)", rise));
    }
    // On again before, between and after the release's two steps (about 2.2 s, the idle time here, and 12.3 s after off).
    for (const DWORD idle : {1900, 2300, 7000, 12100, 13500}) {
      off();
      for (const ULONGLONG stopped = GetTickCount64(); GetTickCount64() - stopped < idle;) frame(false);
      const size_t released = Releases().size();
      on(std::format("again {} ms after off (releases so far {})", idle, released));
    }
    // Its requests just stop while it is on (a loading screen, alt-tab): the set stays open and the window shown, both steps
    // run at the helper's idle wakes.
    const size_t released_before = Releases().size();
    const ULONGLONG last_request = GetTickCount64();
    while (Releases().size() == released_before && GetTickCount64() - last_request < 22000) {
      MSG message;
      while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
      Sleep(FRAME_MS);
    }
    check(Releases().size() == released_before + 1, std::format("the release's line came {} ms after the last request, with it on", GetTickCount64() - last_request));
    on("again after its requests just stopped");
    // How long a step held up the game's next request (an answer later than 5 s turns DLSS off).
    for (const long step : Numbers(tw_test::ReadHelperLog(), "Frame generation off for 10 s: its memory released", "longest step ")) std::printf("  a release's longest step: %ld ms\n", step);
  } else {
    struct Stretch {
      uint32_t frames = 0;
      uint32_t missed = 0;
      double per_second = 0.0;
    };
    // Frame generation of `name` for `ms` from its first answered present on. None: it did not start.
    const auto stretch = [&](uint32_t name, DWORD ms) -> std::optional<Stretch> {
      backend = name;
      request.reset = true;
      const ULONGLONG switched = GetTickCount64();
      while (!frame(true)) {
        if (GetTickCount64() - switched >= 30000 || (bridge_api::FrameGenerationBackend() == name && bridge_api::FrameGenerationFailed())) return std::nullopt;
      }
      Stretch run;
      const ULONGLONG started = GetTickCount64();
      while (GetTickCount64() - started < ms) {
        ++run.frames;
        run.missed += (frame(true) ? 0u : 1u);
      }
      run.per_second = run.frames * 1000.0 / static_cast<double>(GetTickCount64() - started);
      std::printf("  %s for %lu ms: %u frames (%.1f a second), %u missed, helper %ld MB (%s)\n", bridge_api::FG_BACKEND_NAMES[name], ms, run.frames, run.per_second,
                  run.missed, helper_memory(), bridge_api::FrameGenerationStatus().c_str());
      return run;
    };
    constexpr const char* LET_GO = "Frame generation (DLSS) let its memory go";
    // Else a counter that reads nothing would pass W1.
    const long counted = helper_memory();
    check(std::abs(counted - base) <= 144, std::format("W0 the counter reads {} MB, the helper's own line {}", counted, base));
    // Each alone, before DLSS's first start.
    std::array<long, 3> alone = {-1, -1, -1};
    for (const uint32_t other : {bridge_api::FG_BACKEND_FSR, bridge_api::FG_BACKEND_XESS}) {
      if (stretch(other, 14000)) {
        alone[other] = helper_memory();
      } else {
        std::printf("NOT RUN: %s's frame generation does not start here (%s)\n", bridge_api::FG_BACKEND_NAMES[other], bridge_api::FrameGenerationStatus().c_str());
      }
    }
    request.frame_limit = 5;
    const std::optional<Stretch> limited = (alone[bridge_api::FG_BACKEND_FSR] >= 0 ? stretch(bridge_api::FG_BACKEND_DLSS, 2000) : std::nullopt);
    request.frame_limit = 0;
    if (!limited) {
      std::printf("NOT RUN: no switch without both (%s)\n", bridge_api::FrameGenerationStatus().c_str());
      bridge_api::Shutdown();
      return 2;
    }
    // To XeSS from a release already begun (off for 3 s: its first step is done), to FSR from frame generation that is on.
    for (const uint32_t other : {bridge_api::FG_BACKEND_FSR, bridge_api::FG_BACKEND_XESS}) {
      const char* const name = bridge_api::FG_BACKEND_NAMES[other];
      if (alone[other] < 0) continue;
      const size_t lines = Numbers(tw_test::ReadHelperLog(), LET_GO, "memory now ").size();
      if (other == bridge_api::FG_BACKEND_XESS) {
        request.frame_limit = 5;
        const std::optional<Stretch> limited_again = stretch(bridge_api::FG_BACKEND_DLSS, 2000);
        request.frame_limit = 0;
        check(limited_again && limited_again->per_second <= std::max(8.0, limited->per_second * 1.5),
              std::format("W5 DLSS after its release, the same limit of 5: {:.1f} frames a second, {:.1f} before it (at most 8, or half more)",
                          (limited_again ? limited_again->per_second : 0.0), limited->per_second));
        off();
        for (const ULONGLONG stopped = GetTickCount64(); GetTickCount64() - stopped < 3000;) frame(false);
      }
      check(stretch(other, 14000).has_value(), std::format("{} started after the switch", name));
      const long over = helper_memory() - alone[other];
      std::printf("SWITCH %s %ld MB over it alone\n", name, over);
      check(over <= 144, std::format("W1 {} holds {} MB more than before DLSS's first start (at most 144)", name, over));
      check(Numbers(tw_test::ReadHelperLog(), LET_GO, "memory now ").size() == lines + 1, std::format("W1 one line of DLSS's release beside {}", name));
    }
    // A second switch (a new set) while DLSS's release waits for its second step.
    if (alone[bridge_api::FG_BACKEND_XESS] >= 0) {
      constexpr const char* BESIDE = "frame generation let go beside the requests";
      const size_t lines = Numbers(tw_test::ReadHelperLog(), LET_GO, "memory now ").size();
      const size_t beside_before = Numbers(tw_test::ReadHelperLog(), BESIDE, " in ").size();
      const bool started = stretch(bridge_api::FG_BACKEND_DLSS, 2000) && stretch(bridge_api::FG_BACKEND_FSR, 3000)
                           && stretch(bridge_api::FG_BACKEND_XESS, 14000);
      const long over = helper_memory() - alone[bridge_api::FG_BACKEND_XESS];
      check(started && over <= 144, std::format("W3 DLSS, FSR for 3 s, then XeSS: {} MB more than XeSS alone (at most 144)", over));
      check(Numbers(tw_test::ReadHelperLog(), LET_GO, "memory now ").size() == lines + 1, "W3 one line of DLSS's release beside the third");
      const std::vector<long> beside = Numbers(tw_test::ReadHelperLog(), BESIDE, " in ");
      const std::vector<long> starts = Numbers(tw_test::ReadHelperLog(), "Frame generation (XeSS) started", " in ");
      check(beside.size() == beside_before + 2,
            std::format("W7 XeSS's, then FSR's chain let go beside the requests ({} and {} ms; XeSS's start took its request {} ms)",
                        (beside.size() < 2 ? -1 : beside[beside.size() - 2]), (beside.empty() ? -1 : beside.back()), (starts.empty() ? -1 : starts.back())));
      check(stretch(bridge_api::FG_BACKEND_FSR, 2000).has_value(), "FSR started after XeSS");
      // Away from XeSS while its chain is still being made (parked): W8 reads this switch's order too.
      const auto xess_starts = [&] { return Numbers(tw_test::ReadHelperLog(), "Frame generation (XeSS) started", " in ").size(); };
      const size_t starts_before = xess_starts();
      backend = bridge_api::FG_BACKEND_XESS;
      for (const ULONGLONG switched = GetTickCount64(); xess_starts() == starts_before && GetTickCount64() - switched < 30000;) frame(true);
      std::printf("  XeSS left while it says: %s\n", bridge_api::FrameGenerationStatus().c_str());
      check(xess_starts() == starts_before + 1 && stretch(bridge_api::FG_BACKEND_FSR, 2000).has_value(), "FSR started after an XeSS chain still being made");
      // W9 off for longer than the idle time: the chain ends beside the requests, and it starts again. Then its requests just stop
      // (alt-tab), its set still open: it goes on with the next one.
      const size_t beside_off = Numbers(tw_test::ReadHelperLog(), BESIDE, " in ").size();
      off();
      uint32_t missed = 0;
      for (const ULONGLONG stopped = GetTickCount64(); GetTickCount64() - stopped < 5000;) missed += (frame(false) ? 0u : 1u);
      check(Numbers(tw_test::ReadHelperLog(), BESIDE, " in ").size() == beside_off + 1, std::format("W9 FSR off: its chain let go beside the requests, {} frames missed", missed));
      check(stretch(bridge_api::FG_BACKEND_FSR, 2000).has_value(), "W9 FSR on again");
      const size_t released = Releases().size();
      for (const ULONGLONG stopped = GetTickCount64(); Releases().size() == released && GetTickCount64() - stopped < 22000;) {
        MSG message;
        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
        Sleep(FRAME_MS);
      }
      check(Releases().size() == released + 1 && stretch(bridge_api::FG_BACKEND_FSR, 2000).has_value(), "W9 FSR goes on after its requests just stopped");
    }
    std::optional<Stretch> before;
    std::optional<Stretch> between;
    std::string log_before;
    // Else W2 tests nothing: the release had ended before DLSS came back.
    bool release_waits = false;
    for (uint32_t attempt = 1; attempt <= 3 && !release_waits; ++attempt) {
      before = stretch(bridge_api::FG_BACKEND_DLSS, 5000);
      const size_t lines_before = Numbers(tw_test::ReadHelperLog(), LET_GO, "memory now ").size();
      const ULONGLONG switched = GetTickCount64();
      between = stretch(bridge_api::FG_BACKEND_FSR, 5000);
      std::printf("  W2 attempt %u: DLSS back %llu ms after the switch to FSR\n", attempt, GetTickCount64() - switched);
      log_before = tw_test::ReadHelperLog();
      release_waits = Numbers(log_before, LET_GO, "memory now ").size() == lines_before;
    }
    check(release_waits, "W2 the release still waits when DLSS comes back");
    const std::optional<Stretch> again = stretch(bridge_api::FG_BACKEND_DLSS, 14000);
    const std::string again_status = bridge_api::FrameGenerationStatus();
    const std::string log_after = tw_test::ReadHelperLog();
    check(before && between && again && again->missed == 0, std::format("W2 DLSS again 5 s after the switch: {} frames missed", (again ? static_cast<int>(again->missed) : -1)));
    check(before && again && again->per_second >= before->per_second / 2.0,
          std::format("W2 {:.1f} frames a second again, {:.1f} before (at least half)", (again ? again->per_second : 0.0), (before ? before->per_second : 0.0)));
    // fg_d3d12.hpp UpdateStatus: said only while generation is applied (a hidden desktop shows no generated frame).
    check(again_status.starts_with("Frame generation: on,"), std::format("W2 DLSS-G on again ({})", again_status));
    check(Numbers(log_before, LET_GO, "memory now ").size() == Numbers(log_after, LET_GO, "memory now ").size(), "W2 no release while DLSS runs");
    const bool fsr_again = stretch(bridge_api::FG_BACKEND_FSR, 2000).has_value();
    const HWND top = GetWindow(window, GW_CHILD);
    const HWND under = (top != nullptr ? GetWindow(top, GW_HWNDNEXT) : nullptr);
    check(fsr_again && under != nullptr && IsWindowVisible(top) && !IsWindowVisible(under), "W4 FSR's window again lies over DLSS's hidden one");
    const std::vector<long> firsts = Numbers(log_after, LET_GO, "(steps ");
    const std::vector<long> seconds = Numbers(log_after, LET_GO, " and ");
    if (!firsts.empty() && !seconds.empty()) {
      std::printf("REFLEX steps %ld and %ld ms after a limit of 5 frames a second\n", firsts.front(), seconds.front());
      check(seconds.front() < 500, std::format("W6 the release's second step after that limit: {} ms (under 500)", seconds.front()));
    }
    // W8: the log's order. A switch away from FSR or XeSS: whether the other one started before that chain's end.
    std::map<std::string, bool> early;
    std::string running;
    bool ended = false;
    std::istringstream lines(tw_test::ReadHelperLog());
    for (std::string line; std::getline(lines, line);) {
      if (line.find("frame generation let go beside the requests") != std::string::npos) {
        ended = true;
      }
      constexpr std::string_view START = "Frame generation (";
      const size_t start = line.find(START);
      const size_t name_end = (start == std::string::npos ? start : line.find(')', start));
      if (name_end == std::string::npos || !(line.find(") started in ", name_end) == name_end || line.find(") opened in ", name_end) == name_end)) continue;
      const std::string name = line.substr(start + START.size(), name_end - start - START.size());
      if (name == running) continue;
      if (running == "FSR" || running == "XeSS") {
        early[running + " to " + name] |= !ended;
      }
      running = name;
      ended = false;
    }
    for (const char* const change : {"XeSS to FSR", "FSR to XeSS", "XeSS to DLSS"}) {
      check(early.contains(change) && !early[change], std::format("W8 {}: started only once the one before had ended", change));
    }
    for (size_t at = log_after.find(LET_GO); at != std::string::npos; at = log_after.find(LET_GO, at + 1)) {
      std::printf("  %s\n", log_after.substr(at, log_after.find_first_of("\r\n", at) - at).c_str());
    }
  }
  const std::string log = tw_test::ReadHelperLog();
  check(tw_test::IsHelperLogOf(log), "the log is this run's own helper's");
  check(log.find("Present keeps failing") == std::string::npos && log.find("GPU reset") == std::string::npos && log.find("Fault ") == std::string::npos,
        "no failing present, no lost device, no fault in the helper's log");
  uint32_t errors = 0;
  std::map<std::string, uint32_t> warnings;
  for (size_t start = 0; start < log.size();) {
    const size_t end = std::min(log.find('\n', start), log.size());
    const std::string line = log.substr(start, end - start);
    start = end + 1;
    if (line.find("[streamline][error]") != std::string::npos) {
      ++errors;
      std::printf("  %s\n", line.c_str());
    } else if (const size_t kind = line.find("us]"); line.find("[streamline][warn]") != std::string::npos && kind != std::string::npos) {
      ++warnings[line.substr(kind + 3, 110)];
    }
  }
  for (const auto& [kind, count] : warnings) std::printf("WARNING x %u: %s\n", count, kind.c_str());
  check(errors == 0, std::format("S1 {} errors of Streamline", errors));
  if (const std::vector<long> starts = Numbers(log, "Simulation start ", "start "); !starts.empty()) {
    const std::set<long> started(starts.begin(), starts.end());
    const std::vector<long> ends = Numbers(log, "Simulation end ", "end ");
    const auto alone = std::ranges::count_if(ends, [&](long frame_number) { return !started.contains(frame_number); });
    check(!ends.empty() && alone == 0, std::format("P1 {} of {} simulation ends without their start ({} starts)", alone, ends.size(), starts.size()));
  } else {
    std::puts("NOT RUN: P1, this helper was not built with TEST_FG_LOG_SIMULATION");
  }
  bridge_api::Shutdown();
  DestroyWindow(window);
  std::printf("FG IDLE RELEASE (%s): %s\n", part.data(), (failures == 0) ? "ALL PASSED" : "FAILED");
  return (failures == 0) ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (argc > 2 && std::strcmp(argv[1], "child") == 0) return Child(argv[2]);
  // A desktop never shown: the child, its window, the helper and the helper's window live and end there.
  wchar_t desktop_name[] = L"renodx_tw_fg_idle_release";
  const HDESK desktop = CreateDesktopW(desktop_name, nullptr, nullptr, 0, GENERIC_ALL, nullptr);
  if (desktop == nullptr) {
    std::printf("NOT RUN: CreateDesktopW failed (%lu)\n", GetLastError());
    return 2;
  }
  SetEnvironmentVariableW(L"RENODX_TW_TEST_IDLE_RELEASE_S", L"2");
  SetEnvironmentVariableW(L"RENODX_TW_TEST_FG_END_MS", L"1500");
  std::wstring path(MAX_PATH, L'\0');
  path.resize(GetModuleFileNameW(nullptr, path.data(), MAX_PATH));
  // The helper's log is its folder's: this one's.
  SetCurrentDirectoryW(std::filesystem::path(path).parent_path().c_str());
  // Each part with a helper of its own: all start from a process that has not run frame generation.
  int result = 0;
  for (const char* const part : {"idle", "switch", "refused"}) {
    if (argc > 1 && std::strcmp(argv[1], part) != 0) continue;
    SetEnvironmentVariableW(L"RENODX_TW_TEST_FG_STARTS_REFUSED", (std::strcmp(part, "refused") == 0 ? L"5" : nullptr));
    if (!tw_test::PutHelperLogAway()) {
      std::puts("FAIL: the helper of the run before still holds its log");
      return 1;
    }
    std::wstring command = L"\"" + path + L"\" child " + std::wstring(part, part + std::strlen(part));
    STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = desktop_name, .dwFlags = STARTF_USESTDHANDLES,
                            .hStdInput = GetStdHandle(STD_INPUT_HANDLE), .hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE), .hStdError = GetStdHandle(STD_ERROR_HANDLE)};
    PROCESS_INFORMATION child = {};
    if (CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &child) == FALSE) {
      std::printf("NOT RUN: the child did not start (%lu)\n", GetLastError());
      return 2;
    }
    DWORD code = 1;
    if (WaitForSingleObject(child.hProcess, 540000) != WAIT_OBJECT_0) {
      std::puts("FAIL: the child still runs after 540 s: ended");
      TerminateProcess(child.hProcess, 1);
    }
    GetExitCodeProcess(child.hProcess, &code);
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    if (result != 1 && code != 0) {
      result = static_cast<int>(code);
    }
  }
  CloseDesktop(desktop);
  return result;
}
