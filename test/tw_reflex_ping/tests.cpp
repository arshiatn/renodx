// PC Latency Stats' ping on the game's own NVAPI path (R-2382, C6-51; [NV: ProgrammingGuidePCL.md :15-20; nvapi.h
// NV_LATENCY_MARKER_TYPE PC_LATENCY_PING 8]; reflex.hpp): the real present callbacks over a mock swap chain and a noted
// NVAPI marker function. Its windows live on a desktop of their own: none on the player's screen. Bars (12-21 21:0x and
// 21:3x, before any run), for a Unicode and an ANSI window:
// P1 the ping message goes on to the game's procedure, as does every other message.
// P2 exactly one PC_LATENCY_PING marker for it, right after the next SIMULATION_START and with its frame id; none without
//    a message. CONTROL: the same check refuses a ping before the start, two pings, another frame's.
// P3 the sender: with a tool listening and the game's window in front, messages 100-300 ms apart reach the game's
//    procedure; none while no tool listens, while Reflex does not run here, or while another window is in front.
// P4 unhooked: the window has its own procedure again; with another procedure above ours that one stays, both get every
//    message once, also after the window is followed again.
// P5 a window destroyed: nothing kept of it; another one followed.
// P6 (12-22, after the reviews) an add-on's module (unload.cpp) let go inside a message of the window its procedure is in, as a game
//    that releases its device in WM_CLOSE makes ReShade do it: the message returns, the window lives on. In a process of its
//    own. CONTROL: a module built without the pin: that process faults.
#include <windows.h>
#include <detours.h>
#include <array>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>
#include "../no_dialogs.hpp"
#include "src/games/twattila/reflex.hpp"
#include "../tw_particle_history/mock_reshade.hpp"

extern "C" __declspec(dllexport) constexpr const char* NAME = "RenoDX Reflex ping test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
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

// One ping marker, right after a SIMULATION_START and with its frame id.
bool OnePing(const std::vector<Marker>& sent) {
  size_t pings = 0;
  bool in_place = true;
  for (size_t index = 0; index < sent.size(); ++index) {
    if (sent[index].type != reflex::PC_LATENCY_PING) continue;
    ++pings;
    in_place = in_place && index != 0 && sent[index - 1].type == reflex::SIMULATION_START && sent[index - 1].frame == sent[index].frame;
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
// This program again with `arguments`, on this thread's desktop: its exit code.
DWORD Again(const std::string& arguments) {
  std::array<char, MAX_PATH> path = {};
  GetModuleFileNameA(nullptr, path.data(), MAX_PATH);
  std::string line = std::string("\"") + path.data() + "\" " + arguments;
  char desktop[] = "renodx_tw_reflex_ping";
  STARTUPINFOA start = {.cb = sizeof(start), .lpDesktop = desktop};
  PROCESS_INFORMATION process = {};
  if (CreateProcessA(nullptr, line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &start, &process) == FALSE) return 2;
  DWORD code = 1;
  if (WaitForSingleObject(process.hProcess, 60000) != WAIT_OBJECT_0) TerminateProcess(process.hProcess, 1);
  WaitForSingleObject(process.hProcess, INFINITE);
  GetExitCodeProcess(process.hProcess, &code);
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  return code;
}

}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (argc == 3 && std::string_view(argv[1]) == "unload") return Unload(argv[2]);
  const HDESK desktop = CreateDesktopW(L"renodx_tw_reflex_ping", nullptr, nullptr, 0, GENERIC_ALL, nullptr);
  if (desktop == nullptr || SetThreadDesktop(desktop) == FALSE) {
    std::printf("NOT RUN: no desktop of its own (%lu)\n", GetLastError());
    return 2;
  }
  DetourTransactionBegin();
  DetourUpdateThread(GetCurrentThread());
  DetourAttach(&real_foreground, &Foreground);
  Check(DetourTransactionCommit() == NO_ERROR, "GetForegroundWindow answered by the test");

  Check(!OnePing({{reflex::PC_LATENCY_PING, 4}, {reflex::SIMULATION_START, 4}}) && !OnePing({{reflex::SIMULATION_START, 4}, {reflex::PC_LATENCY_PING, 3}})
            && !OnePing({{reflex::SIMULATION_START, 4}, {reflex::PC_LATENCY_PING, 4}, {reflex::PC_LATENCY_PING, 4}}) && !OnePing({}),
        "CONTROL the marker check refuses a ping before the start, another frame's, two and none");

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
  reflex::state.running = true;
  reflex::pinger.active = true;
  TraceLoggingRegisterEx(reflex::pcl_provider, reflex::OnProviderControl, nullptr);
  const auto present = [&] { reflex::OnFinishPresent(nullptr, &swapchain); };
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
    markers.clear();
    present();
    present();
    Check(procedure_of(window) != own && IsWindowUnicode(window) == (wide ? TRUE : FALSE) && markers.size() == 4, "P2 " + kind + "followed; no ping marker without a message");
    game_pings = game_others = 0;
    markers.clear();
    PostMessageW(window, ping, 0, 0);
    PostMessageW(window, WM_APP + 1, 0, 0);
    Pump();
    Check(game_pings == 1 && game_others == 1, "P1 " + kind + "the ping and another message at the game's procedure, once each");
    present();
    present();
    Check(OnePing(markers), "P2 " + kind + "one ping marker, right after the next simulation start, its frame's");
    // The sender: 1.5 s for each case; one gap of a message between 100 and 300 ms can end past either side of it.
    const auto sent_in_a_while = [&] {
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
    present();
    Check(OnePing(markers), "P4 " + kind + "its ping marker below another procedure");
    DestroyWindow(window);
    Check(reflex::pinger.window == nullptr, "P5 " + kind + "destroyed: nothing kept");
    swapchain.window = create();
    present();
    game_pings = 0;
    PostMessageW(swapchain.window, ping, 0, 0);
    Pump();
    markers.clear();
    present();
    Check(game_pings == 1 && OnePing(markers), "P5 " + kind + "the next window followed");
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
  std::printf("REFLEX PING: %s\n", (failures == 0) ? "ALL PASSED" : "FAILED");
  return failures;
}
