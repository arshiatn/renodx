// A DLSS-G runtime error leaves frame generation off until the player changes one of its settings (R-2382, C6-47; [NV:
// ProgrammingGuideDLSS_G.md 14.3 :864 "Turn off DLSS-G", 17.0 :957]; dlaa_helper/fg_d3d12.hpp UpdateStatus): the real
// helper through the addon's bridge (dlaa_bridge.hpp), its error forced for one present at a time
// (RENODX_TW_TEST_FG_STATE_ERROR). Everything runs on a desktop of its own: no window on the player's screen, no input.
// Bars (12-21 21:2x, before any run):
// E1 the forced error stops generation, and it stays stopped for 2,000 presents (its status at each one).
// E2 then each setting the player has, changed alone, starts it again within 31 presents (the status changes every 30):
//    the multiplier, Reflex Boost, the frame rate limit, HUD Recomposition, the debug view, SDR output, and off and on;
//    after each, the next forced error stops it again. (NVIDIA's preset is compared beside them, but not changed here:
//    the helper writes it into the driver's profile.)
// CONTROL: a helper and bridge before R-2382 (run.ps1 -Source, -Helper): E1 must fail, on again by itself.
// tests.exe [child]: 0 passed, 1 failed, 2 not run (no frame generation here).
#include <windows.h>
#include <d3d11_4.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <array>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <string>
#include "../no_dialogs.hpp"
#include "src/games/twattila/dlaa_bridge.hpp"

extern "C" __declspec(dllexport) constexpr const char* NAME = "RenoDX FG error stop test";
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  [log] %s\n", message); }

using Microsoft::WRL::ComPtr;
namespace bridge_api = twattila::dlaa_bridge;

namespace {

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr uint32_t ERROR_PRESENTS[] = {300, 2700, 3000, 3300, 3600, 3900, 4200, 4500};

int Child() {
  const WNDCLASSW window_class = {.lpfnWndProc = DefWindowProcW, .hInstance = GetModuleHandleW(nullptr), .lpszClassName = L"TwFgErrorStop"};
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
  bridge_api::FrameRequest request = {.window = window, .multiplier = 2, .hudless = true, .inputs = true, .width = WIDTH, .height = HEIGHT, .reset = true,
                                      .view_to_clip = {1.125f, 0, 0, 0, 0, 2, 0, 0, 0, 0, 1.0005f, 1, 0, 0, -1.0005f, 0},
                                      .camera = {0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1}, .near_plane = 1.f, .far_plane = 2000.f};
  request.view_projection = request.view_to_clip;
  request.previous_view_projection = request.view_to_clip;
  uint32_t presents = 0;  // the helper's, with generation asked
  bool lost = false;
  const auto present = [&] {
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
    if (!bridge_api::Prepare(device.Get(), WIDTH, HEIGHT, false, false, DXGI_FORMAT_R10G10B10A2_UNORM, false, bridge_api::UPSCALER_DLSS, bridge_api::FG_BACKEND_DLSS)) {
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
    constexpr float DEPTH[4] = {0.5f, 0.f, 0.f, 0.f};
    constexpr float STILL[4] = {};
    if (bridge_api::bridge.depth.uav) context->ClearUnorderedAccessViewFloat(bridge_api::bridge.depth.uav.Get(), DEPTH);
    if (bridge_api::bridge.motion.uav) context->ClearUnorderedAccessViewFloat(bridge_api::bridge.motion.uav.Get(), STILL);
    ++request.frame_index;
    if (bridge_api::PresentFrame(context.Get(), request) && request.multiplier != 0) ++presents;
    request.reset = false;
    context->Flush();
    lost = bridge_api::FrameGenerationFailed();
  };
  const auto stopped = [] { return bridge_api::FrameGenerationStatus().find("stopped") != std::string::npos; };
  // Presents until `wanted`, at most `limit`: how many, or `limit` + 1.
  const auto until = [&](bool wanted, uint32_t limit) {
    for (uint32_t count = 1; count <= limit && !lost; ++count) {
      present();
      if (stopped() == wanted) return count;
    }
    return limit + 1;
  };
  int failures = 0;
  const auto check = [&](bool passed, const std::string& what) {
    std::printf("%s: %s (present %u: %s)\n", (passed ? "PASS" : "FAIL"), what.c_str(), presents, bridge_api::FrameGenerationStatus().c_str());
    if (!passed) ++failures;
  };
  // The start, up to the first forced error: the first answer after the helper's warm-ahead (tw_helper_lifetime's wait).
  bridge_api::first_answer_ms = 300000;
  const ULONGLONG asked = GetTickCount64();
  while (presents == 0 && !lost && GetTickCount64() - asked < 300000) {
    present();
    if (presents == 0) Sleep(50);
  }
  std::printf("  the first answered present after %llu ms: %s\n", GetTickCount64() - asked, bridge_api::FrameGenerationStatus().c_str());
  const uint32_t first = until(true, 900);
  if (lost || first > 900) {
    std::printf("NOT RUN: frame generation never stopped at the forced error (failed %d, status %s)\n", lost ? 1 : 0, bridge_api::FrameGenerationStatus().c_str());
    bridge_api::Shutdown();
    return 2;
  }
  check(presents >= ERROR_PRESENTS[0], "E1 the forced error stops generation");
  uint32_t on = 0;
  uint32_t first_on = 0;
  for (uint32_t count = 1; count <= 2000 && !lost; ++count) {
    present();
    if (stopped()) continue;
    if (on++ == 0) first_on = count;
  }
  check(on == 0 && !lost, "E1 stopped for 2,000 presents (" + std::to_string(on) + " of them on, the first after " + std::to_string(first_on) + ")");
  struct Setting {
    const char* name;
    std::function<void()> change;
  };
  const Setting settings[] = {
      {.name = "the multiplier", .change = [&] { request.multiplier = 3; }},
      {.name = "Reflex Boost", .change = [&] { request.reflex_boost = true; }},
      {.name = "the frame rate limit", .change = [&] { request.frame_limit = 200; }},
      {.name = "HUD Recomposition", .change = [&] { request.hud_recomposition = true; }},
      {.name = "the debug view", .change = [&] { request.debug_view = 1; }},
      {.name = "SDR output", .change = [&] { request.sdr_output = true; }},
      {.name = "off and on", .change = [&] {
         const uint32_t multiplier = std::exchange(request.multiplier, 0u);
         present();
         request.multiplier = multiplier;
       }},
  };
  for (const Setting& setting : settings) {
    if (on != 0 || lost) break;  // the control: nothing left to show
    setting.change();
    const uint32_t started = until(false, 31);
    check(started <= 31, std::string("E2 ") + setting.name + ": on again after " + std::to_string(started) + " presents");
    const uint32_t again = until(true, 700);
    check(again <= 700, std::string("E2 ") + setting.name + ": the next error stops it again after " + std::to_string(again));
  }
  check(!lost, "the helper and its frame generation alive to the end");
  bridge_api::Shutdown();
  DestroyWindow(window);
  std::printf("FG ERROR STOP: %s\n", (failures == 0) ? "ALL PASSED" : "FAILED");
  return (failures == 0) ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (argc > 1 && std::strcmp(argv[1], "child") == 0) return Child();
  // A desktop never shown: the child, its window, the helper and the helper's window live and end there.
  wchar_t desktop_name[] = L"renodx_tw_fg_error_stop";
  const HDESK desktop = CreateDesktopW(desktop_name, nullptr, nullptr, 0, GENERIC_ALL, nullptr);
  if (desktop == nullptr) {
    std::printf("NOT RUN: CreateDesktopW failed (%lu)\n", GetLastError());
    return 2;
  }
  std::wstring spans;
  for (const uint32_t present : ERROR_PRESENTS) spans += std::to_wstring(present) + L" 1 ";
  SetEnvironmentVariableW(L"RENODX_TW_TEST_FG_STATE_ERROR", spans.c_str());
  std::wstring path(MAX_PATH, L'\0');
  path.resize(GetModuleFileNameW(nullptr, path.data(), MAX_PATH));
  std::wstring command = L"\"" + path + L"\" child";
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
  CloseDesktop(desktop);
  return static_cast<int>(code);
}
