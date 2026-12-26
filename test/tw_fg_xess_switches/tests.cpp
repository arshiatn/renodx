// XeSS Frame Generation's switches in the real helper (dlaa_helper/fg_proxy_d3d12.hpp), Intel's two DLLs replaced by
// stand_in.cpp, which notes the helper's calls and refuses one of them on request. No XeSS runs. Everything runs on a desktop
// of its own: no window on the player's screen, no input.
// Bars (12-23, before any run):
// A1 each "enable 1" comes before its frame's inputs (Intel: basic_sample.cpp:295, :1283-1329).
// A2 a cut in the first frame after a pause resets that frame alone, and the first frame after a menu, whose frames have no
//    inputs, resets without one (12-25, before any run). FSR takes the same flag and is not run here.
// A3 the HUD-less picture is handed over while the HUD's recomposition was never asked for; asked for, it is switched on once.
// A4 (with block version 65) the view is the scene's: a camera at the origin of its matrices, that origin at (100, 20, -3000) metres in
//    the world, looking along z: its last row is (-100, -20, 3000).
// B  "enable" refused once with a device error: one new start, then it generates.
// C  "enable" refused each time with a device error: one new start, then the helper gives XeSS up and says why.
// D  "frames" refused once as a wrong argument: no new start, asked again at the next present and taken.
// E  (12-24, before its first run) a frame's input ("tag") refused once with a device error: one new start, then it generates.
// F  the same for a frame's camera ("constants").
// CONTROL (run.ps1 -Control, of the same block version): a helper before these rules fails in each part; one that has the
// switches' rules but not the inputs' in E and F alone (-ControlParts 48).
// tests.exe [child <A-F>]: exit code = the parts that failed as bits (A 1, B 2, C 4, D 8, E 16, F 32), 64 not run.
#include <windows.h>
#include <d3d11_4.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include "../no_dialogs.hpp"
#include "src/games/twattila/dlaa_bridge.hpp"

extern "C" __declspec(dllexport) constexpr const char* NAME = "RenoDX XeSS FG switches test";
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  [log] %s\n", message); }

using Microsoft::WRL::ComPtr;
namespace bridge_api = twattila::dlaa_bridge;

namespace {

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr int NOT_RUN = 64;

struct Call {
  std::string name;
  uint32_t value = 0;  // tag, constants: the frame
  std::string answer;  // constants: the reset; tag: the kind
  std::string view_place;  // constants: the view's last row
};

int Child(char part) {
  const WNDCLASSW window_class = {.lpfnWndProc = DefWindowProcW, .hInstance = GetModuleHandleW(nullptr), .lpszClassName = L"TwFgXessSwitches"};
  RegisterClassW(&window_class);
  const HWND window = CreateWindowExW(0, window_class.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 0, 0, WIDTH, HEIGHT, nullptr, nullptr, window_class.hInstance, nullptr);
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  if (window == nullptr || FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) {
    std::puts("NOT RUN: no window or no device");
    return NOT_RUN;
  }
  // 4x: what the stand-in says it can do, so only part D asks for another number.
  bridge_api::FrameRequest request = {.window = window, .multiplier = (part == 'D' ? 3u : 4u), .hudless = true, .inputs = true, .width = WIDTH, .height = HEIGHT,
                                      .view_to_clip = {1.125f, 0, 0, 0, 0, 2, 0, 0, 0, 0, 1.0005f, 1, 0, 0, -1.0005f, 0},
                                      .camera = {0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1}, .near_plane = 1.f, .far_plane = 2000.f};
  request.view_projection = request.view_to_clip;
  request.previous_view_projection = request.view_to_clip;
  request.world = {100.f, 20.f, -3000.f};
  uint32_t presents = 0;
  bool lost = false;
  const auto present = [&](uint32_t count) {
    for (uint32_t index = 0; index < count && !lost; ++index) {
      MSG message;
      while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
      if (!bridge_api::Prepare(device.Get(), WIDTH, HEIGHT, false, false, DXGI_FORMAT_R10G10B10A2_UNORM, false, bridge_api::UPSCALER_DLSS, bridge_api::FG_BACKEND_XESS)) {
        std::printf("NOT RUN: Prepare: %s\n", bridge_api::bridge.status.c_str());
        lost = true;
        return;
      }
      bridge_api::BeforeSharedWrites(context.Get());
      constexpr float GREY[4] = {0.3f, 0.3f, 0.3f, 1.f};
      context->ClearRenderTargetView(bridge_api::bridge.fg_hudless_rtv.Get(), GREY);
      ComPtr<ID3D11Resource> hudless;
      bridge_api::bridge.fg_hudless_rtv->GetResource(&hudless);
      context->CopyResource(bridge_api::bridge.fg_frame.Get(), hudless.Get());
      ++request.frame_index;
      if (bridge_api::PresentFrame(context.Get(), request) && request.multiplier != 0) ++presents;
      context->Flush();
      lost = bridge_api::FrameGenerationFailed();
    }
  };
  // Until the helper has presented `more` times, a start of its swap chain beside the requests included.
  const auto run = [&](uint32_t more, ULONGLONG limit_ms = 60000) {
    const uint32_t wanted = presents + more;
    const ULONGLONG asked = GetTickCount64();
    while (presents < wanted && !lost && GetTickCount64() - asked < limit_ms) {
      const uint32_t before = presents;
      present(1);
      if (presents == before) Sleep(20);
    }
    return presents >= wanted;
  };
  const auto calls = [] {
    std::vector<Call> read;
    std::ifstream file(std::getenv("RENODX_TW_TEST_XEFG_CALLS"));
    for (std::string line; std::getline(file, line);) {
      Call call;
      std::istringstream(line) >> call.name >> call.value >> call.answer >> call.view_place;
      read.push_back(call);
    }
    return read;
  };
  const auto count = [&](const char* name, uint32_t value, const char* answer) {
    return std::ranges::count_if(calls(), [&](const Call& call) { return call.name == name && call.value == value && call.answer == answer; });
  };
  int failures = 0;
  const auto check = [&](bool passed, const std::string& what) {
    std::printf("%s: %c %s (%u presents, %s)\n", (passed ? "PASS" : "FAIL"), part, what.c_str(), presents, bridge_api::FrameGenerationStatus().c_str());
    if (!passed) ++failures;
  };
  bridge_api::first_answer_ms = 300000;
  const bool started = run(1, 300000);
  if (!started && calls().empty()) {
    std::printf("NOT RUN: XeSS Frame Generation never started (%s)\n", bridge_api::FrameGenerationStatus().c_str());
    bridge_api::Shutdown();
    return NOT_RUN;
  }
  if (part == 'A') {
    run(40);
    // Off in between, then a cut in the first frame back.
    const uint32_t multiplier = std::exchange(request.multiplier, 0u);
    present(1);
    request.multiplier = multiplier;
    request.reset = true;
    present(1);
    request.reset = false;
    const uint32_t cut = request.frame_index;
    run(5);
    // A menu.
    request.inputs = false;
    request.hudless = false;
    run(3);
    request.inputs = true;
    request.hudless = true;
    const uint32_t after_menu = request.frame_index + 1;
    run(5);
    check(count("ui", 1, "taken") == 0, "3 the HUD's recomposition stays off");
    request.hud_recomposition = true;
    run(5);
    const std::vector<Call> all = calls();
    uint32_t late = 0;
    uint32_t enabled = 0;
    bool inputs_given = false;
    for (const Call& call : all) {
      if (call.name == "tag" || call.name == "constants") {
        inputs_given = true;
      } else if (call.name == "present") {
        inputs_given = false;
      } else if (call.name == "enable" && call.value == 1) {
        ++enabled;
        if (inputs_given) ++late;
      }
    }
    check(enabled == 2 && late == 0, "1 switched on " + std::to_string(enabled) + " times (2), " + std::to_string(late) + " after its frame's inputs (0)");
    const auto resets = std::ranges::count_if(all, [](const Call& call) { return call.name == "constants" && call.answer == "1"; });
    check(resets == 2 && count("constants", cut, "1") == 1 && count("constants", after_menu, "1") == 1,
          "2 the cut after the pause and the first frame after the menu reset " + std::to_string(resets) + " frames (2)");
    const auto last = std::ranges::find(all.rbegin(), all.rend(), "constants", &Call::name);
    check(last != all.rend() && last->view_place == "-100.000,-20.000,3000.000", "4 the view's last row is " + (last != all.rend() ? last->view_place : std::string("missing")));
    const auto hudless = std::ranges::count_if(all, [](const Call& call) { return call.name == "tag" && call.answer == "hudless"; });
    check(hudless > 50 && count("ui", 1, "taken") == 1, "3 the HUD-less picture is handed over (" + std::to_string(hudless) + "), the recomposition switched on once");
  } else if (part == 'B') {
    const bool ran = run(100);
    check(ran && !lost && count("create", 0, "taken") == 2 && count("enable", 1, "refused") == 1 && count("enable", 1, "taken") == 1,
          "one new start (" + std::to_string(count("create", 0, "taken")) + " starts, 2), then switched on");
  } else if (part == 'E' || part == 'F') {
    const char* input = (part == 'E' ? "tag" : "constants");
    const bool ran = run(100);
    const auto refused = std::ranges::count_if(calls(), [&](const Call& call) { return call.name == input && call.answer == "refused"; });
    check(ran && !lost && refused == 1 && count("create", 0, "taken") == 2 && count("enable", 1, "taken") == 2,
          std::string(input) + " refused once: one new start (" + std::to_string(count("create", 0, "taken")) + " starts, 2), then switched on again");
  } else if (part == 'C') {
    run(100);
    check(lost && count("create", 0, "taken") == 2 && bridge_api::FrameGenerationStatus().find("also after a new start") != std::string::npos,
          "given up after one new start (" + std::to_string(count("create", 0, "taken")) + " starts, 2)");
  } else {
    const bool ran = run(100);
    check(ran && !lost && count("create", 0, "taken") == 1 && count("frames", 2, "refused") == 1 && count("frames", 2, "taken") == 1,
          "asked again and taken, no new start (" + std::to_string(count("create", 0, "taken")) + " starts, 1)");
  }
  bridge_api::Shutdown();
  DestroyWindow(window);
  return (failures == 0) ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (argc > 2 && std::strcmp(argv[1], "child") == 0) return Child(argv[2][0]);
  // A desktop never shown: the children, their windows, the helper and the helper's window live and end there.
  wchar_t desktop_name[] = L"renodx_tw_fg_xess_switches";
  const HDESK desktop = CreateDesktopW(desktop_name, nullptr, nullptr, 0, GENERIC_ALL, nullptr);
  if (desktop == nullptr) {
    std::printf("NOT RUN: CreateDesktopW failed (%lu)\n", GetLastError());
    return NOT_RUN;
  }
  std::wstring path(MAX_PATH, L'\0');
  path.resize(GetModuleFileNameW(nullptr, path.data(), MAX_PATH));
  const std::wstring folder = path.substr(0, path.find_last_of(L'\\') + 1);
  struct Part {
    wchar_t name;
    const wchar_t* refuse;  // -6: XEFG_SWAPCHAIN_RESULT_ERROR_DEVICE, -4: ..._INVALID_ARGUMENT
  };
  constexpr Part PARTS[] = {{L'A', nullptr}, {L'B', L"enable -6 1"}, {L'C', L"enable -6 1000000"}, {L'D', L"frames -4 1"},
                              {L'E', L"tag -6 1"}, {L'F', L"constants -6 1"}};
  int failed = 0;
  for (size_t index = 0; index < std::size(PARTS); ++index) {
    const std::wstring calls = folder + L"calls_" + PARTS[index].name + L".txt";
    DeleteFileW(calls.c_str());
    SetEnvironmentVariableW(L"RENODX_TW_TEST_XEFG_CALLS", calls.c_str());
    SetEnvironmentVariableW(L"RENODX_TW_TEST_XEFG_REFUSE", PARTS[index].refuse);
    std::wstring command = L"\"" + path + L"\" child " + PARTS[index].name;
    STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = desktop_name, .dwFlags = STARTF_USESTDHANDLES,
                            .hStdInput = GetStdHandle(STD_INPUT_HANDLE), .hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE), .hStdError = GetStdHandle(STD_ERROR_HANDLE)};
    PROCESS_INFORMATION child = {};
    if (CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &child) == FALSE) {
      std::printf("NOT RUN: the child did not start (%lu)\n", GetLastError());
      failed |= NOT_RUN;
      break;
    }
    if (WaitForSingleObject(child.hProcess, 360000) != WAIT_OBJECT_0) {
      std::puts("FAIL: the child still runs after 360 s: ended");
      TerminateProcess(child.hProcess, 1);
      WaitForSingleObject(child.hProcess, 5000);
    }
    DWORD code = 1;
    GetExitCodeProcess(child.hProcess, &code);
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    if (code == NOT_RUN) {
      failed |= NOT_RUN;
    } else if (code != 0) {
      failed |= 1 << index;
    }
  }
  CloseDesktop(desktop);
  std::printf("XESS FG SWITCHES: %s\n", (failed == 0) ? "ALL PASSED" : ("parts not passed, as bits: " + std::to_string(failed)).c_str());
  return failed;
}
