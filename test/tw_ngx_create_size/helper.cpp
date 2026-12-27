// DLSS through the real helper (renodx-tw-dlaa64.exe beside this exe) and the addon's bridge at 3840 x 2160, the drawn size
// changed every third frame: one feature for all of them and no flush of D3D11's memory (dlaa_helper/main.cpp
// release_super_resolution, ~91 ms), counted in the helper's log. A changed preset makes it again, once, with its flush.
// run.ps1 -Helper <folder>. No window.
#include <windows.h>
#include <d3d11_4.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include "src/games/twattila/dlaa_bridge.hpp"
#include "test/tw_helper_log.hpp"

extern "C" __declspec(dllexport) constexpr const char* NAME = "RenoDX NGX resize test";
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  [log] %s\n", message); }

namespace bridge_api = twattila::dlaa_bridge;

int main() {
  using Microsoft::WRL::ComPtr;
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  constexpr UINT WIDTH = 3840;
  constexpr UINT HEIGHT = 2160;
  constexpr uint32_t PRESET_K = 11;
  constexpr uint32_t PRESET_L = 12;
  ComPtr<IDXGIFactory1> factory;
  ComPtr<IDXGIAdapter1> adapter;
  CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf()));
  for (UINT index = 0; factory && SUCCEEDED(factory->EnumAdapters1(index, adapter.ReleaseAndGetAddressOf())); ++index) {
    DXGI_ADAPTER_DESC1 desc = {};
    adapter->GetDesc1(&desc);
    if (desc.VendorId == 0x10DE) break;
  }
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  if (!adapter || FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) {
    std::puts("FAIL: no D3D11 device");
    return 1;
  }
  if (!tw_test::PutHelperLogAway()) {
    std::puts("FAIL: the helper of the run before still holds its log");
    return 1;
  }
  bridge_api::first_answer_ms = 300000;  // the first answer waits for the helper's warm-ahead
  int failures = 0;
  const auto count = [](std::string_view line) {
    const std::string log = tw_test::ReadHelperLog();
    uint32_t lines = 0;
    for (size_t at = log.find(line); at != std::string::npos; at = log.find(line, at + 1)) ++lines;
    return lines;
  };
  const auto expect = [&](const std::string& name, uint32_t answered, uint32_t frames, uint32_t created, uint32_t flushed) {
    Sleep(500);  // the helper's lines after its last answer
    const uint32_t created_lines = count("; created at ");
    const uint32_t flushed_lines = count("DLSS let go: its feature made again");
    const bool passed = answered == frames && created_lines == created && flushed_lines == flushed;
    std::printf("%s %s: %u of %u frames answered, %u features made (%u expected), %u flushes (%u expected)\n", passed ? "ok  " : "FAIL",
                name.c_str(), answered, frames, created_lines, created, flushed_lines, flushed);
    if (!passed) ++failures;
  };
  const auto frame = [&](std::array<uint32_t, 2> size, uint32_t preset, bool reset) {
    if (!bridge_api::Prepare(device.Get(), WIDTH, HEIGHT)) return false;
    const bool answered = bridge_api::Evaluate(context.Get(), size[0], size[1], 0.f, 0.f, reset, preset);
    context->Flush();
    return answered;
  };
  constexpr std::array<std::array<uint32_t, 2>, 6> SIZES = {{{2561, 1441}, {2560, 1440}, {2496, 1404}, {2624, 1476}, {2432, 1368}, {2560, 1440}}};
  constexpr uint32_t FRAMES = 36;
  // As the add-on: no request before the helper has warmed up (dlaa_bridge.hpp Request says no until its first look).
  if (!bridge_api::Prepare(device.Get(), WIDTH, HEIGHT)) {
    std::puts("FAIL: no bridge");
    return 1;
  }
  for (const ULONGLONG until = GetTickCount64() + bridge_api::first_answer_ms; std::atomic_ref(bridge_api::bridge.shared->ready).load() != bridge_api::READY_WARMED; Sleep(20)) {
    if (GetTickCount64() > until || WaitForSingleObject(bridge_api::bridge.process, 0) != WAIT_TIMEOUT) {
      std::puts("FAIL: the helper was not ready");
      return 1;
    }
  }
  uint32_t answered = 0;
  for (uint32_t index = 0; index < FRAMES; ++index) answered += frame(SIZES[(index / 3) % SIZES.size()], PRESET_K, index == 0) ? 1 : 0;
  expect("the size changed every third frame", answered, FRAMES, 1, 0);
  answered = 0;
  for (uint32_t index = 0; index < 3; ++index) answered += frame(SIZES[1], PRESET_L, false) ? 1 : 0;
  expect("control: another preset", answered, 3, 2, 1);
  if (!tw_test::IsHelperLogOf(tw_test::ReadHelperLog())) {
    std::puts("FAIL the log is this run's own helper's");
    ++failures;
  }
  bridge_api::Shutdown();
  std::puts(failures == 0 ? "PASS: resize through the helper" : "FAILED: resize through the helper");
  return failures == 0 ? 0 : 1;
}
