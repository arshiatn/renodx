// PC Latency Stats' ping on the game's own NVAPI path (R-2382, C6-51; [NV: ProgrammingGuidePCL.md :15-20; nvapi.h
// NV_LATENCY_MARKER_TYPE PC_LATENCY_PING 8]; reflex.hpp): the real present callbacks over a mock swap chain and a noted
// NVAPI marker function. Its windows live on a desktop of their own: none on the player's screen. Bars (12-21 21:0x and
// 21:3x, before any run), for a Unicode and an ANSI window:
// P1 the ping message goes on to the game's procedure, as does every other message.
// P2 exactly one PC_LATENCY_PING marker for it, with the running frame's id, right before its SIMULATION_END (R-2759, before any
//    run: the message is read after that frame's SIMULATION_START); none without a message. CONTROL: the same check refuses the
//    next frame's id (the rule before R-2759), a ping after the end, two pings, another frame's.
// P3 the sender: with a tool listening and the game's window in front, messages 100-300 ms apart reach the game's
//    procedure; none while no tool listens, while Reflex does not run here, or while another window is in front.
// P4 unhooked: the window has its own procedure again; with another procedure above ours that one stays, both get every
//    message once, also after the window is followed again.
// P5 a window destroyed: nothing kept of it; another one followed.
// P6 (12-22, after the reviews) an add-on's module (unload.cpp) let go inside a message of the window its procedure is in, as a game
//    that releases its device in WM_CLOSE makes ReShade do it: the message returns, the window lives on. In a process of its
//    own. CONTROL: a module built without the pin: that process faults.
// The markers (12-22, before any run; each case in a process of its own, through reflex::Update with a real D3D11 device, no draws, the
// trace events noted by TraceLogging's own hooks, NVAPI's functions answered by the test):
// P7 another vendor's GPU (RENODX_TW_FAKE_VENDOR=1002): each of 10 frames sends the trace events 0, 1, 2, 3, 4, 5 once, in this
//    order, with one frame id, rising by 1; a click and a ping as on NVIDIA's; no driver call, no Sleep.
// P8 a click in frame n: exactly one 7, between n's 1 and 2, the next frame none; a driver before 511.23: the trace event alone;
//    clicked while DLSS's frame generation presents: none, then or later.
// P9 NVIDIA's, Reflex off, on, on + boost, nobody clicks: the driver gets the same markers, Sleep once between a frame's 5 and the
//    next's 0. The sleep mode refused: the trace events alone.
// P10 (12-22, after two reviews, before any run) frame generation presents: FSR's: everything as without it, on both vendors. XeSS's: every
//    frame's trace events, a click's and a ping's, whole and in order; no driver call, no Sleep; also right after a switch from DLSS's.
// P11 DLSS's frame generation on and off again, reflex::Update before and after the present callback: no event carries a number sent before,
//    no old ping or click, then whole frames.
// P12 a test present (OnFinishPresent alone), twice between two frames: nothing sent, the frames after it whole.
// P13 the log says once that the markers run on another vendor's GPU, on NVIDIA's never.
// P14 (R-2759, before any run) a ping read after the frame's first Direct3D call: the next frame's id, right after its 0, before the game's
//    next frame begins.
// P15 (R-2759, before any run) a ping read on another thread than the presenting one, before the frame's first call: as P14.
// P16 (12-23, before any run) the frame rate limit without Reflex: 60 with Reflex off gives the driver 16666 us, low latency off; none while
//    DLSS's frame generation paces the game, again after it; 0 takes it off; another vendor's GPU gets no call.
// CONTROLS: run.ps1's copies of reflex.hpp with one fault each, every one refused; -Before: the reflex.hpp before R-2759, refused by every
// check of a ping read first and by nothing else.
#include <windows.h>
#include <evntprov.h>
#include <detours.h>
#include <d3d11.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>
#include "../no_dialogs.hpp"

// TraceLoggingProvider.h's documented hooks: no session, no other program's.
static PENABLECALLBACK trace_control = nullptr;
static void* trace_context = nullptr;
static void NoteTrace(ULONG count, const EVENT_DATA_DESCRIPTOR* data);
static ULONG TestEventRegister(const GUID*, PENABLECALLBACK control, void* context, REGHANDLE* handle) {
  trace_control = control;
  trace_context = context;
  *handle = 1;
  return ERROR_SUCCESS;
}
static ULONG TestEventUnregister(REGHANDLE) { return ERROR_SUCCESS; }
static ULONG TestEventSetInformation(REGHANDLE, EVENT_INFO_CLASS, void*, ULONG) { return ERROR_SUCCESS; }
static ULONG TestEventWriteTransfer(REGHANDLE, const EVENT_DESCRIPTOR*, const GUID*, const GUID*, ULONG count, EVENT_DATA_DESCRIPTOR* data) {
  NoteTrace(count, data);
  return ERROR_SUCCESS;
}
#define TLG_EVENT_REGISTER        TestEventRegister
#define TLG_EVENT_UNREGISTER      TestEventUnregister
#define TLG_EVENT_SET_INFORMATION TestEventSetInformation
#define TLG_EVENT_WRITE_TRANSFER  TestEventWriteTransfer
#if defined(REFLEX_COPY)
#include "reflex_copy.hpp"
#else
#include "src/games/twattila/reflex.hpp"
#endif
#include "../tw_particle_history/mock_reshade.hpp"

static std::vector<std::string> log_lines;
extern "C" __declspec(dllexport) constexpr const char* NAME = "RenoDX Reflex ping test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { log_lines.emplace_back(message); }
namespace reflex = twattila::reflex::internal;

namespace {

int failures = 0;
void Check(bool passed, const std::string& what) {
  std::printf("%s: %s\n", (passed ? "PASS" : "FAIL"), what.c_str());
  if (!passed) ++failures;
}

struct Marker {
  uint32_t type;
  uint64_t frame;
};
std::vector<Marker> markers;
int __cdecl NoteMarker(IUnknown*, reflex::LatencyMarkerParams* params) {
  markers.push_back({params->marker_type, params->frame_id});
  return 0;
}
int __cdecl NoSleep(IUnknown*) { return 0; }

UINT ping = 0;
int game_pings = 0;
int game_others = 0;
int above_pings = 0;
LRESULT CALLBACK GameProcedure(HWND window, UINT message, WPARAM w, LPARAM l) {
  if (message == ping) ++game_pings;
  if (message == WM_APP + 1) ++game_others;
  return IsWindowUnicode(window) ? DefWindowProcW(window, message, w, l) : DefWindowProcA(window, message, w, l);
}
WNDPROC below = nullptr;
LRESULT CALLBACK AboveProcedure(HWND window, UINT message, WPARAM w, LPARAM l) {
  if (message == ping) ++above_pings;
  return IsWindowUnicode(window) ? CallWindowProcW(below, window, message, w, l) : CallWindowProcA(below, window, message, w, l);
}

HWND front = nullptr;
auto* real_foreground = &GetForegroundWindow;
HWND WINAPI Foreground() { return front; }

struct Device : mock::Device {
  reshade::api::device_api get_api() const override { return reshade::api::device_api::d3d11; }
};
struct Swapchain : reshade::api::swapchain {
  Device* owner = nullptr;
  HWND window = nullptr;
  uint64_t get_native() const override { return 0; }
  void get_private_data(const uint8_t[16], uint64_t*) const override {}
  void set_private_data(const uint8_t[16], uint64_t) override {}
  reshade::api::device* get_device() override { return owner; }
  void* get_hwnd() const override { return window; }
  reshade::api::resource get_back_buffer(uint32_t) override { return {0}; }
  uint32_t get_back_buffer_count() const override { return 1; }
  uint32_t get_current_back_buffer_index() const override { return 0; }
  bool check_color_space_support(reshade::api::color_space) const override { return false; }
  reshade::api::color_space get_color_space() const override { return reshade::api::color_space::unknown; }
};

void Pump() {
  MSG message;
  while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
}

// One ping marker, with the id of the frame `running` when its message was read, right before that frame's SIMULATION_END.
bool OnePing(const std::vector<Marker>& sent, uint64_t running) {
  size_t pings = 0;
  bool in_place = true;
  for (size_t index = 0; index < sent.size(); ++index) {
    if (sent[index].type != reflex::PC_LATENCY_PING) continue;
    ++pings;
    in_place = in_place && sent[index].frame == running && index + 1 != sent.size() && sent[index + 1].type == reflex::SIMULATION_END && sent[index + 1].frame == running;
  }
  return pings == 1 && in_place;
}

// P6 in its own process: the module's procedure in a window, whose own procedure lets the module go in a message.
HMODULE module_of_procedure = nullptr;
void (*release)() = nullptr;
LRESULT CALLBACK ClosingProcedure(HWND window, UINT message, WPARAM w, LPARAM l) {
  if (message == WM_APP + 2) {
    release();
    FreeLibrary(module_of_procedure);
    return 7;
  }
  return DefWindowProcW(window, message, w, l);
}
int Unload(const char* path) {
  module_of_procedure = LoadLibraryA(path);
  if (module_of_procedure == nullptr) return 3;
  const auto follow = reinterpret_cast<void (*)(HWND)>(GetProcAddress(module_of_procedure, "Follow"));
  release = reinterpret_cast<void (*)()>(GetProcAddress(module_of_procedure, "Release"));
  const WNDCLASSW closing = {.lpfnWndProc = ClosingProcedure, .hInstance = GetModuleHandleW(nullptr), .lpszClassName = L"TwReflexUnload"};
  RegisterClassW(&closing);
  const HWND window = CreateWindowExW(0, L"TwReflexUnload", L"", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, nullptr, nullptr, closing.hInstance, nullptr);
  const LONG_PTR own = GetWindowLongPtrW(window, GWLP_WNDPROC);
  follow(window);
  if (GetWindowLongPtrW(window, GWLP_WNDPROC) == own) return 4;
  if (SendMessageW(window, WM_APP + 2, 0, 0) != 7 || GetWindowLongPtrW(window, GWLP_WNDPROC) != own) return 5;
  DestroyWindow(window);
  return 0;
}
// P7 to P15: 'T' a marker's trace event, 'D' the driver's marker, 'S' Sleep, 'M' the sleep mode set (its frame: mode + 2 x boost), 'N' the
// game's next frame begins (run's own note).
struct Sent {
  char where;
  uint32_t type;
  uint64_t frame;
  bool operator==(const Sent&) const = default;
};
std::vector<Sent> sent;
int sleep_mode_answer = 0;
uint32_t sleep_interval = UINT32_MAX;  // microseconds, as last set
uint32_t driver_version = 0;
int __cdecl TestSetSleepMode(IUnknown*, reflex::SleepModeParams* params) {
  sent.push_back({'M', 0, params->low_latency_mode + 2ull * params->low_latency_boost});
  sleep_interval = params->minimum_interval_us;
  return sleep_mode_answer;
}
int __cdecl TestSleep(IUnknown*) {
  sent.push_back({'S', 0, 0});
  return 0;
}
int __cdecl TestSetLatencyMarker(IUnknown*, reflex::LatencyMarkerParams* params) {
  sent.push_back({'D', params->marker_type, params->frame_id});
  return 0;
}
int __cdecl TestDriverVersion(uint32_t* version, char*) {
  *version = driver_version;
  return 0;
}

int Markers(const std::string_view kind) {
  const bool nvidia = kind != "other";
  driver_version = (kind == "nvidia_old" ? 51100 : 51123);
  SetEnvironmentVariableA("RENODX_TW_FAKE_VENDOR", nvidia ? nullptr : "1002");
  Device device;
  if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.native.GetAddressOf(), nullptr, nullptr))) {
    std::printf("NOT RUN: no D3D11 device\n");
    return 2;
  }
  twattila::dlaa_bridge::ReadGpuVendor(device.native.Get());
  if (nvidia) {
    std::array<void*, 4> functions = {twattila::nvapi::Function(0xAC1CA9E0), twattila::nvapi::Function(0x852CD1D2), twattila::nvapi::Function(0xD9984C05),
                                      twattila::nvapi::Function(0x2926AAAD)};
    const std::array<void*, 4> answers = {reinterpret_cast<void*>(&TestSetSleepMode), reinterpret_cast<void*>(&TestSleep), reinterpret_cast<void*>(&TestSetLatencyMarker),
                                          reinterpret_cast<void*>(&TestDriverVersion)};
    if (!twattila::dlaa_bridge::OnNvidia() || std::ranges::find(functions, nullptr) != functions.end()) {
      std::printf("NOT RUN: no NVIDIA GPU\n");
      return 2;
    }
    DetourTransactionBegin();
    DetourUpdateThread(GetCurrentThread());
    for (size_t index = 0; index < functions.size(); ++index) DetourAttach(&functions[index], answers[index]);
    if (DetourTransactionCommit() != NO_ERROR) return 3;
  }
  TraceLoggingRegisterEx(reflex::pcl_provider, reflex::OnProviderControl, nullptr);
  const GUID session = {};
  trace_control(&session, EVENT_CONTROL_CODE_ENABLE_PROVIDER, 0, 0, 0, nullptr, trace_context);
  const WNDCLASSW window_class = {.lpfnWndProc = GameProcedure, .hInstance = GetModuleHandleW(nullptr), .lpszClassName = L"TwReflexMarkers"};
  RegisterClassW(&window_class);
  Swapchain swapchain;
  swapchain.owner = &device;
  swapchain.window = CreateWindowExW(0, L"TwReflexMarkers", L"", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, nullptr, nullptr, window_class.hInstance, nullptr);
  ping = RegisterWindowMessageW(L"PC_Latency_Stats_Ping");
  uint32_t mode = 0;
  uint32_t limit = 0;
  bool update_first = true;
  // One frame of the game: its messages, its first Direct3D call (`late`: before the messages), its present (anti_aliasing.hpp calls Update
  // there, before OnPresent; Ryse and Warhammer III after it). The window's own thread runs its procedure.
  const auto frame = [&](UINT message = 0, bool draws = true, bool late = false) {
    if (message != 0 && !late) SendMessageW(swapchain.window, message, 0, 0);
    if (draws) reflex::OnFrameCall(static_cast<reshade::api::device*>(&device));
    if (message != 0 && late) SendMessageW(swapchain.window, message, 0, 0);
    if (update_first) {
      twattila::reflex::Update(&swapchain, mode, limit);
    }
    reflex::OnPresent(nullptr, &swapchain, nullptr, nullptr, 0, nullptr);
    if (!update_first) {
      twattila::reflex::Update(&swapchain, mode, limit);
    }
    reflex::OnFinishPresent(nullptr, &swapchain);
  };
  static twattila::dlaa_bridge::Shared shared;
  twattila::dlaa_bridge::bridge.shared = &shared;
  // Frame generation as the last request left it, two frames later.
  const auto generation = [&](bool presenting, uint32_t backend) {
    shared.fg_running = backend;
    {
      const std::unique_lock lock(twattila::frame_generation::internal::state.mutex);
      twattila::frame_generation::internal::state.presenting = presenting;
    }
    frame();
    frame();
  };
  // Where the first frame's ping is read: before its first Direct3D call, after it, on another thread than the presenting one.
  enum class Read { FIRST, LATE, ELSEWHERE };
  // What `count` frames send from a present's end to another's: a click or a ping in the first.
  const auto expected = [&](uint64_t first, size_t count, bool driver, bool sleeps, bool click, bool driver_flash, bool pinged, Read read) {
    std::vector<Sent> all;
    const auto mark = [&](uint32_t type, uint64_t id, bool to_driver) {
      all.push_back({'T', type, id});
      if (to_driver) all.push_back({'D', type, id});
    };
    for (size_t index = 0; index < count; ++index) {
      const uint64_t id = first + index;
      all.push_back({'N', 0, 0});
      if (pinged && index == 0 && read == Read::FIRST) mark(reflex::PC_LATENCY_PING, id, driver);
      mark(reflex::SIMULATION_END, id, driver);
      if (click && index == 0) mark(7, id, driver && driver_flash);
      for (const uint32_t type : {reflex::RENDERSUBMIT_START, reflex::RENDERSUBMIT_END, reflex::PRESENT_START, reflex::PRESENT_END}) mark(type, id, driver);
      if (sleeps) all.push_back({'S', 0, 0});
      mark(reflex::SIMULATION_START, id + 1, driver);
      if (pinged && index == 0 && read != Read::FIRST) mark(reflex::PC_LATENCY_PING, id + 1, driver);
    }
    return all;
  };
  const auto run = [&](const std::string& what, const std::vector<UINT>& messages, bool driver, bool sleeps, bool driver_flash, Read read = Read::FIRST) {
    const uint64_t first = reflex::state.frame;
    sent.clear();
    for (size_t index = 0; index < 10; ++index) {
      sent.push_back({'N', 0, 0});
      frame(index < messages.size() ? messages[index] : 0u, index != 5, read == Read::LATE);
    }
    const UINT message = messages.empty() ? 0u : messages[0];
    const bool same = sent == expected(first, 10, driver, sleeps, message == WM_LBUTTONDOWN || message == WM_LBUTTONDBLCLK, driver_flash, message == ping && ping != 0, read);
    Check(same, what);
    if (!same) {
      std::printf("  sent:");
      for (size_t index = 0; index < std::min<size_t>(sent.size(), 40); ++index) std::printf(" %c%u@%llu", sent[index].where, sent[index].type, static_cast<unsigned long long>(sent[index].frame));
      std::printf(" (%zu)\n", sent.size());
    }
  };
  // P14, P15.
  const auto other_pings = [&](bool driver, bool sleeps, bool driver_flash) {
    run("P14 a late ping, after the first call: the next frame's, right after its start", {ping}, driver, sleeps, driver_flash, Read::LATE);
    const HWND own = swapchain.window;
    const HANDLE ready = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    std::thread reader([&] {
      swapchain.window = CreateWindowExW(0, L"TwReflexMarkers", L"", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, nullptr, nullptr, window_class.hInstance, nullptr);
      SetEvent(ready);
      MSG message;
      while (GetMessageW(&message, nullptr, 0, 0) > 0) DispatchMessageW(&message);
      DestroyWindow(swapchain.window);
    });
    WaitForSingleObject(ready, INFINITE);
    CloseHandle(ready);
    frame();
    frame();
    Check(reflex::pinger.window == swapchain.window, "P15 the other thread's window followed");
    run("P15 a ping read on another thread: the next frame's, right after its start", {ping}, driver, sleeps, driver_flash, Read::ELSEWHERE);
    PostThreadMessageW(GetThreadId(reader.native_handle()), WM_QUIT, 0, 0);
    reader.join();
    swapchain.window = own;
    frame();
    frame();
  };
  const auto test_presents = [&] {
    frame();
    sent.clear();
    reflex::OnFinishPresent(nullptr, &swapchain);
    reflex::OnFinishPresent(nullptr, &swapchain);
    Check(sent.empty(), "P12 two test presents: nothing sent");
  };
  // `driver`: with FSR's the driver's markers and Sleep run on.
  const auto other_generation = [&](bool driver, bool driver_flash) {
    for (const auto& [backend, name] : {std::pair(twattila::dlaa_bridge::FG_BACKEND_FSR, "FSR"), std::pair(twattila::dlaa_bridge::FG_BACKEND_XESS, "XeSS")}) {
      const bool runs = driver && backend == twattila::dlaa_bridge::FG_BACKEND_FSR;
      generation(true, backend);
      run(std::string("P10 ") + name + "'s frame generation: whole frames, a click", {WM_LBUTTONDOWN}, runs, runs, driver_flash);
      run(std::string("P10 ") + name + "'s frame generation: a ping read first", {ping}, runs, runs, driver_flash);
    }
    generation(false, twattila::dlaa_bridge::FG_BACKEND_XESS);
    run("P10 off again: whole frames", {}, driver, driver, driver_flash);
  };
  const auto marker_lines = [] {
    return std::ranges::count_if(log_lines, [](const std::string& line) { return line.find("PC latency markers on") != std::string::npos; });
  };
  if (!nvidia) {
    mode = 1;  // the default row
    frame();
    frame();
    run("P7 another vendor's GPU: every frame's markers whole and in order, one of them without a draw; no driver call, no Sleep", {}, false, false, false);
    run("P7 its click", {WM_LBUTTONDOWN}, false, false, false);
    run("P7 a ping read first", {ping}, false, false, false);
    other_pings(false, false, false);
    other_generation(false, false);
    test_presents();
    run("P12 whole frames after them", {}, false, false, false);
    Check(marker_lines() == 1, "P13 the log says it once");
    mode = 0;
    limit = 60;
    frame();
    Check(sleep_interval == UINT32_MAX, "P16 another vendor's GPU: no limit sent");
    return failures;
  }
  const bool flash = driver_version >= 51123;
  for (const uint32_t asked : {0u, 1u, 2u}) {
    mode = asked;
    sent.clear();
    frame();
    const Sent set = {'M', 0, (asked == 0 ? 0ull : (asked == 1 ? 1ull : 3ull))};
    Check(std::ranges::count(sent, 'M', &Sent::where) == 1 && std::ranges::find(sent, set) != sent.end(), "P9 the sleep mode set once, mode " + std::to_string(asked));
    frame();
    run("P9 nobody clicks: the driver's markers and Sleep, mode " + std::to_string(asked), {}, true, true, flash);
    run(std::string("P8 a click, ") + (flash ? "" : "the driver before 511.23, ") + "mode " + std::to_string(asked), {WM_LBUTTONDOWN}, true, true, flash);
    run("P8 a double click's second", {WM_LBUTTONDBLCLK}, true, true, flash);
    run("P9 a ping read first, mode " + std::to_string(asked), {ping}, true, true, flash);
  }
  other_pings(true, true, flash);
  // DLSS's frame generation presents: nothing, and its clicks are the helper's.
  {
    const std::unique_lock lock(twattila::frame_generation::internal::state.mutex);
    twattila::frame_generation::internal::state.presenting = true;
  }
  frame();
  sent.clear();
  for (int index = 0; index < 4; ++index) frame(WM_LBUTTONDOWN);
  Check(sent.empty(), "P8 clicks while DLSS's frame generation presents: nothing sent");
  {
    const std::unique_lock lock(twattila::frame_generation::internal::state.mutex);
    twattila::frame_generation::internal::state.presenting = false;
  }
  sent.clear();
  frame();
  frame();
  Check(std::ranges::count(sent, 7u, &Sent::type) == 0 && !sent.empty(), "P8 frame generation off again: no marker for an old click");
  run("P9 frame generation off again: whole frames", {}, true, true, flash);
  for (const bool first : {true, false}) {
    const std::string order = (first ? "Update before the present callback: " : "Update after the present callback: ");
    update_first = first;
    frame();
    frame();
    const uint64_t highest = reflex::state.frame;
    SendMessageW(swapchain.window, ping, 0, 0);
    const auto elsewhere = [&] { reflex::WindowProcedure(swapchain.window, ping, 0, 0); };
    std::thread(elsewhere).join();
    generation(true, twattila::dlaa_bridge::FG_BACKEND_DLSS);
    sent.clear();
    frame(ping);
    std::thread(elsewhere).join();
    Check(sent.empty(), "P11 " + order + "DLSS's frame generation: nothing sent");
    generation(false, twattila::dlaa_bridge::FG_BACKEND_DLSS);
    const bool new_numbers = std::ranges::all_of(sent, [&](const Sent& event) { return event.where == 'S' || event.where == 'M' || event.frame > highest; });
    Check(new_numbers && std::ranges::count(sent, 'T', &Sent::where) != 0, "P11 " + order + "off again: no number from before");
    Check(std::ranges::count(sent, 8u, &Sent::type) == 0 && std::ranges::count(sent, 7u, &Sent::type) == 0, "P11 " + order + "off again: no old ping or click");
    run("P11 " + order + "whole frames", {}, true, true, flash);
  }
  update_first = true;
  other_generation(true, flash);
  generation(true, twattila::dlaa_bridge::FG_BACKEND_DLSS);
  generation(true, twattila::dlaa_bridge::FG_BACKEND_XESS);
  run("P10 from DLSS's frame generation to XeSS's: whole frames", {}, false, false, flash);
  generation(true, twattila::dlaa_bridge::FG_BACKEND_DLSS);
  sent.clear();
  frame();
  Check(sent.empty(), "P10 back to DLSS's: nothing sent");
  generation(false, twattila::dlaa_bridge::FG_BACKEND_DLSS);
  test_presents();
  run("P12 whole frames after them", {}, true, true, flash);
  Check(marker_lines() == 0, "P13 no such line on NVIDIA's");
  sleep_mode_answer = -1;
  mode = 1;
  frame();
  frame();
  run("P9 the sleep mode refused: the trace events alone", {WM_LBUTTONDOWN}, false, false, flash);
  twattila::reflex::OnDestroyDevice(device.native.Get());
  sent.clear();
  reflex::OnPresent(nullptr, &swapchain, nullptr, nullptr, 0, nullptr);
  reflex::OnFinishPresent(nullptr, &swapchain);
  Check(sent.empty(), "the device gone: nothing sent");
  sleep_mode_answer = 0;
  frame();
  frame();
  run("a device again", {}, true, true, flash);
  const auto limited = [&](uint32_t interval) {
    return sleep_interval == interval && std::ranges::find(sent, Sent{'M', 0, 0}) != sent.end() && std::ranges::count(sent, 'M', &Sent::where) == 1;
  };
  mode = 0;
  limit = 60;
  sent.clear();
  frame();
  Check(limited(16666), "P16 Reflex off, limit 60: the driver gets " + std::to_string(sleep_interval) + " us, low latency off");
  run("P16 whole frames, Sleep in each", {}, true, true, flash);
  sent.clear();
  generation(true, twattila::dlaa_bridge::FG_BACKEND_DLSS);
  Check(limited(0), "P16 DLSS's frame generation paces the game: no limit here");
  sent.clear();
  generation(false, twattila::dlaa_bridge::FG_BACKEND_DLSS);
  Check(limited(16666), "P16 off again: the limit is back");
  limit = 0;
  sent.clear();
  frame();
  Check(limited(0), "P16 limit 0: taken off");
  return failures;
}
// This program again with `arguments`, on this thread's desktop: its exit code.
DWORD Again(const std::string& arguments) {
  std::array<char, MAX_PATH> path = {};
  GetModuleFileNameA(nullptr, path.data(), MAX_PATH);
  std::string line = std::string("\"") + path.data() + "\" " + arguments;
  char desktop[] = "renodx_tw_reflex_ping";
  STARTUPINFOA start = {.cb = sizeof(start), .lpDesktop = desktop, .dwFlags = STARTF_USESTDHANDLES, .hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE), .hStdError = GetStdHandle(STD_ERROR_HANDLE)};
  SetHandleInformation(start.hStdOutput, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
  SetHandleInformation(start.hStdError, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
  PROCESS_INFORMATION process = {};
  if (CreateProcessA(nullptr, line.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &start, &process) == FALSE) return 2;
  DWORD code = 1;
  if (WaitForSingleObject(process.hProcess, 60000) != WAIT_OBJECT_0) TerminateProcess(process.hProcess, 1);
  WaitForSingleObject(process.hProcess, INFINITE);
  GetExitCodeProcess(process.hProcess, &code);
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  return code;
}

}  // namespace

// The event's name follows its size and its tag bytes (the last one's high bit clear); its fields follow the two metadata blocks.
static void NoteTrace(ULONG count, const EVENT_DATA_DESCRIPTOR* data) {
  const auto* metadata = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(data[1].Ptr)) + sizeof(uint16_t);
  while ((*metadata & 0x80) != 0) ++metadata;
  if (std::string_view(reinterpret_cast<const char*>(metadata + 1)) != "PCLStatsEvent" || count != 4) return;
  sent.push_back({'T', *reinterpret_cast<const uint32_t*>(static_cast<uintptr_t>(data[2].Ptr)), *reinterpret_cast<const uint64_t*>(static_cast<uintptr_t>(data[3].Ptr))});
}

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (argc == 3 && std::string_view(argv[1]) == "unload") return Unload(argv[2]);
  if (argc == 3 && std::string_view(argv[1]) == "markers") return Markers(argv[2]);
#if defined(REFLEX_COPY) && !defined(REFLEX_COPY_WINDOWS)
  // A copy with a fault (or an older one): its marker cases alone; a fault in the sender (REFLEX_COPY_WINDOWS) plays everything.
  const HDESK own_desktop = CreateDesktopW(L"renodx_tw_reflex_ping", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
  if (own_desktop == nullptr || SetThreadDesktop(own_desktop) == FALSE) return 2;
  DWORD refused = 0;
  for (const char* kind : {"other", "nvidia", "nvidia_old"}) {
    const DWORD code = Again(std::string("markers ") + kind);
    std::printf("markers %s: %lu failed\n", kind, code);
    refused += code;
  }
  return static_cast<int>(refused);
#else
  const HDESK desktop = CreateDesktopW(L"renodx_tw_reflex_ping", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
  if (desktop == nullptr || SetThreadDesktop(desktop) == FALSE) {
    std::printf("NOT RUN: no desktop of its own (%lu)\n", GetLastError());
    return 2;
  }
  DetourTransactionBegin();
  DetourUpdateThread(GetCurrentThread());
  DetourAttach(&real_foreground, &Foreground);
  Check(DetourTransactionCommit() == NO_ERROR, "GetForegroundWindow answered by the test");

  constexpr Marker PING = {reflex::PC_LATENCY_PING, 4};
  constexpr Marker END = {reflex::SIMULATION_END, 4};
  Check(OnePing({PING, END}, 4) && !OnePing({END, {reflex::SIMULATION_START, 5}, {reflex::PC_LATENCY_PING, 5}, {reflex::SIMULATION_END, 5}}, 4) && !OnePing({END, PING}, 4)
            && !OnePing({{reflex::PC_LATENCY_PING, 3}, END}, 4) && !OnePing({PING, PING, END}, 4) && !OnePing({END}, 4),
        "CONTROL the marker check refuses the next frame's ping, one after the end, another frame's, two and none");

  ping = RegisterWindowMessageW(L"PC_Latency_Stats_Ping");
  const HINSTANCE instance = GetModuleHandleW(nullptr);
  const WNDCLASSW wide_class = {.lpfnWndProc = GameProcedure, .hInstance = instance, .lpszClassName = L"TwReflexPingW"};
  const WNDCLASSA ansi_class = {.lpfnWndProc = GameProcedure, .hInstance = instance, .lpszClassName = "TwReflexPingA"};
  RegisterClassW(&wide_class);
  RegisterClassA(&ansi_class);
  Device device;
  Swapchain swapchain;
  swapchain.owner = &device;
  reflex::state.sleep = NoSleep;
  reflex::state.set_latency_marker = NoteMarker;
  reflex::state.marking = true;
  reflex::state.running = true;
  reflex::pinger.active = true;
  TraceLoggingRegisterEx(reflex::pcl_provider, reflex::OnProviderControl, nullptr);
  // A frame without a Direct3D call: its markers from the simulation's end to the next frame's start.
  const auto present = [&] {
    reflex::OnPresent(nullptr, &swapchain, nullptr, nullptr, 0, nullptr);
    reflex::OnFinishPresent(nullptr, &swapchain);
  };
  for (const bool wide : {true, false}) {
    const std::string kind = wide ? "a Unicode window: " : "an ANSI window: ";
    const auto create = [&] {
      return wide ? CreateWindowExW(0, L"TwReflexPingW", L"", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, nullptr, nullptr, instance, nullptr)
                  : CreateWindowExA(0, "TwReflexPingA", "", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, nullptr, nullptr, instance, nullptr);
    };
    const auto procedure_of = [&](HWND window) { return wide ? GetWindowLongPtrW(window, GWLP_WNDPROC) : GetWindowLongPtrA(window, GWLP_WNDPROC); };
    HWND window = create();
    const LONG_PTR own = procedure_of(window);
    swapchain.window = window;
    front = nullptr;
    present();  // the window followed, the frame after it started: two whole frames from here
    markers.clear();
    present();
    present();
    Check(procedure_of(window) != own && IsWindowUnicode(window) == (wide ? TRUE : FALSE) && markers.size() == 12 && std::ranges::count(markers, reflex::PC_LATENCY_PING, &Marker::type) == 0,
          "P2 " + kind + "followed; no ping marker without a message");
    game_pings = game_others = 0;
    markers.clear();
    PostMessageW(window, ping, 0, 0);
    PostMessageW(window, WM_APP + 1, 0, 0);
    Pump();
    Check(game_pings == 1 && game_others == 1, "P1 " + kind + "the ping and another message at the game's procedure, once each");
    const uint64_t reading = reflex::state.frame;
    present();
    present();
    Check(OnePing(markers, reading), "P2 " + kind + "one ping marker, the running frame's, right before its simulation end");
    // The sender: 1.5 s for each case; one gap of a message between 100 and 300 ms can end past either side of it.
    const auto sent_in_a_while = [&] {
      // A ping whose sender had passed its checks when the case before ended (a full processor can hold it there) is that case's.
      WaitForThreadpoolTimerCallbacks(reflex::pinger.timer, FALSE);
      Pump();
      game_pings = 0;
      const ULONGLONG start = GetTickCount64();
      while (GetTickCount64() - start < 1500) {
        Sleep(5);
        Pump();
      }
      return game_pings;
    };
    const auto spaced = [](int count) { return count >= 1500 / 300 - 1 && count <= 1500 / 100 + 1; };
    front = window;
    const int unheard = sent_in_a_while();
    reflex::OnProviderControl(nullptr, EVENT_CONTROL_CODE_ENABLE_PROVIDER, 0, 0, 0, nullptr, nullptr);
    const int heard = sent_in_a_while();
    reflex::OnProviderControl(nullptr, EVENT_CONTROL_CODE_CAPTURE_STATE, 0, 0, 0, nullptr, nullptr);
    const int after_capture = sent_in_a_while();
    front = nullptr;
    const int behind = sent_in_a_while();
    front = window;
    reflex::pinger.active = false;
    const int not_running = sent_in_a_while();
    reflex::pinger.active = true;
    reflex::OnProviderControl(nullptr, EVENT_CONTROL_CODE_DISABLE_PROVIDER, 0, 0, 0, nullptr, nullptr);
    const int disabled = sent_in_a_while();
    front = nullptr;
    std::printf("  %spings in 1.5 s: %d heard, %d after a capture, %d / %d / %d / %d without a tool, behind, not running, tool gone\n", kind.c_str(), heard,
                after_capture, unheard, behind, not_running, disabled);
    Check(spaced(heard) && spaced(after_capture) && unheard == 0 && behind == 0 && not_running == 0 && disabled == 0,
          "P3 " + kind + "sent 100-300 ms apart, only while a tool listens, Reflex runs here and the window is in front");
    // Unhooked, with nothing above.
    reflex::ReleaseWindow();
    Check(procedure_of(window) == own, "P4 " + kind + "its own procedure again");
    present();
    Check(procedure_of(window) != own, "P4 " + kind + "followed again");
    // Another procedure above ours, unhooked, followed again.
    const auto above = reinterpret_cast<LONG_PTR>(&AboveProcedure);
    below = reinterpret_cast<WNDPROC>(wide ? SetWindowLongPtrW(window, GWLP_WNDPROC, above) : SetWindowLongPtrA(window, GWLP_WNDPROC, above));
    const LONG_PTR above_read = procedure_of(window);
    for (const bool followed : {false, true}) {
      reflex::ReleaseWindow();
      if (followed) present();
      game_pings = above_pings = 0;
      PostMessageW(window, ping, 0, 0);
      Pump();
      Check(procedure_of(window) == above_read && game_pings == 1 && above_pings == 1,
            "P4 " + kind + "another procedure above ours stays, each gets the message once" + (followed ? ", followed again" : ""));
    }
    markers.clear();
    const uint64_t below_another = reflex::state.frame;
    present();
    Check(OnePing(markers, below_another), "P4 " + kind + "its ping marker below another procedure");
    DestroyWindow(window);
    Check(reflex::pinger.window == nullptr, "P5 " + kind + "destroyed: nothing kept");
    swapchain.window = create();
    present();
    game_pings = 0;
    PostMessageW(swapchain.window, ping, 0, 0);
    Pump();
    markers.clear();
    const uint64_t next_window = reflex::state.frame;
    present();
    Check(game_pings == 1 && OnePing(markers, next_window), "P5 " + kind + "the next window followed");
    DestroyWindow(swapchain.window);
  }
  reflex::StopPings();
  Check(reflex::pinger.timer == nullptr, "the sender stopped");
  const DWORD kept = Again("unload reflex_unload.dll");
  const DWORD unpinned = Again("unload reflex_unload_unpinned.dll");
  char text[160] = {};
  std::snprintf(text, sizeof(text), "P6 the module let go inside its window's message: the process ends with %lu; CONTROL without the pin: 0x%08lX", kept, unpinned);
  Check(kept == 0 && unpinned >= 0xC0000000, text);
  TraceLoggingUnregister(reflex::pcl_provider);
  for (const char* kind : {"other", "nvidia", "nvidia_old"}) {
    const DWORD code = Again(std::string("markers ") + kind);
    Check(code == 0, std::string("the marker cases, ") + kind + ": exit " + std::to_string(code));
  }
  std::printf("REFLEX PING: %s\n", (failures == 0) ? "ALL PASSED" : "FAILED");
  return failures;
#endif
}
