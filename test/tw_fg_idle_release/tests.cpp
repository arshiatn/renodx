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
// tests.exe [child]: 0 passed, 1 failed, 2 not run (no frame generation here).
#include <windows.h>
#include <d3d11_4.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <utility>
#include <vector>
#include "../no_dialogs.hpp"
#include "src/games/twattila/dlaa_bridge.hpp"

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
constexpr const char* LOG = "renodx-tw-dlaa64.log";

std::string ReadLog() {
  std::ifstream file(LOG, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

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

std::vector<long> Releases() { return Numbers(ReadLog(), "Frame generation off for 10 s: its memory released", " -> "); }

int Child() {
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
  // One frame of the game: DLSS, then a present through frame generation when it is `on`. True: all of it answered.
  const auto frame = [&](bool on) {
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
    if (!bridge_api::Prepare(device.Get(), WIDTH, HEIGHT, false, false, (on ? DXGI_FORMAT_R10G10B10A2_UNORM : DXGI_FORMAT_UNKNOWN), false,
                             bridge_api::UPSCALER_DLSS, bridge_api::FG_BACKEND_DLSS)) {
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
  bridge_api::first_answer_ms = 65000;
  const ULONGLONG asked = GetTickCount64();
  bool ready = false;
  while (!ready && GetTickCount64() - asked < 90000) ready = frame(false);
  for (int count = 0; ready && count < 120; ++count) frame(false);
  const std::vector<long> bases = Numbers(ReadLog(), "Memory at the set's first request answered", "video ");
  if (!ready || bases.empty()) {
    std::printf("NOT RUN: DLSS never answered (%s)\n", bridge_api::bridge.status.c_str());
    bridge_api::Shutdown();
    return 2;
  }
  const long base = bases.back();
  std::printf("  before frame generation: %ld MB\n", base);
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
  for (const long step : Numbers(ReadLog(), "Frame generation off for 10 s: its memory released", "longest step ")) std::printf("  a release's longest step: %ld ms\n", step);
  const std::string log = ReadLog();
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
  bridge_api::Shutdown();
  DestroyWindow(window);
  std::printf("FG IDLE RELEASE: %s\n", (failures == 0) ? "ALL PASSED" : "FAILED");
  return (failures == 0) ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (argc > 1 && std::strcmp(argv[1], "child") == 0) return Child();
  // A desktop never shown: the child, its window, the helper and the helper's window live and end there.
  wchar_t desktop_name[] = L"renodx_tw_fg_idle_release";
  const HDESK desktop = CreateDesktopW(desktop_name, nullptr, nullptr, 0, GENERIC_ALL, nullptr);
  if (desktop == nullptr) {
    std::printf("NOT RUN: CreateDesktopW failed (%lu)\n", GetLastError());
    return 2;
  }
  SetEnvironmentVariableW(L"RENODX_TW_TEST_IDLE_RELEASE_S", L"2");
  std::wstring path(MAX_PATH, L'\0');
  path.resize(GetModuleFileNameW(nullptr, path.data(), MAX_PATH));
  // The helper's log is its folder's: this one's.
  SetCurrentDirectoryW(std::filesystem::path(path).parent_path().c_str());
  DeleteFileA(LOG);
  std::wstring command = L"\"" + path + L"\" child";
  STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = desktop_name, .dwFlags = STARTF_USESTDHANDLES,
                          .hStdInput = GetStdHandle(STD_INPUT_HANDLE), .hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE), .hStdError = GetStdHandle(STD_ERROR_HANDLE)};
  PROCESS_INFORMATION child = {};
  if (CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &child) == FALSE) {
    std::printf("NOT RUN: the child did not start (%lu)\n", GetLastError());
    return 2;
  }
  DWORD code = 1;
  if (WaitForSingleObject(child.hProcess, 330000) != WAIT_OBJECT_0) {
    std::puts("FAIL: the child still runs after 330 s: ended");
    TerminateProcess(child.hProcess, 1);
  }
  GetExitCodeProcess(child.hProcess, &code);
  CloseHandle(child.hThread);
  CloseHandle(child.hProcess);
  CloseDesktop(desktop);
  return static_cast<int>(code);
}
