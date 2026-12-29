// The small forms of DLSS Frame Generation (dlaa_helper/fg_d3d12.hpp, R-2554): Auto where the GPU has no Dynamic, the preset in the
// driver profile before Streamline starts, what the status says of it, the video memory estimate and the present thread's errors.
// NVIDIA room: none, no picture is judged. The helper's own class with NVIDIA's signed Streamline, 4K, on a desktop never shown.
// Between it and Streamline stand two functions of this test: they note the options and tell how many frames a present showed (a
// window that is never shown gets none). Between it and the driver profile a stand-in: the player's profile is never written.
// tests.exe [arms...] (none: all; "child <arm>": that one, here): 0 passed, 1 failed, 2 not run (no frame generation here).
#include <windows.h>

#include <d3d11_4.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <span>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <include/reshade.hpp>

#include <sl.h>
#include <sl_dlss_g.h>
#include <sl_helpers.h>
#include <sl_pcl.h>
#include <sl_reflex.h>
#include <sl_security.h>

#include "src/games/talesofarise_dlss/ngx_backend.hpp"
#include "src/games/twattila/dlaa_helper/preset_writer.hpp"
#define private public  // the class's own Streamline functions and its preset's writer
#include "src/games/twattila/dlaa_helper/fg_d3d12.hpp"
#undef private

HMODULE g_module = nullptr;

namespace {

std::mutex log_mutex;
std::vector<std::string> log_lines;

}  // namespace

extern "C" __declspec(dllexport) constexpr const char* NAME = "RenoDX FG small forms test";
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  const std::lock_guard lock(log_mutex);
  log_lines.emplace_back(message);
  std::printf("  [log] %s\n", message);
}

namespace {

using Microsoft::WRL::ComPtr;
using twattila::dlaa_helper::FrameGeneration12;
using twattila::dlaa_helper::PresetWriter;

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr UINT RENDER_WIDTH = 2560;
constexpr UINT RENDER_HEIGHT = 1440;

FrameGeneration12* generation = nullptr;

struct Save {
  uint32_t preset;
  bool before_streamline;  // sl.interposer not even loaded
};
std::mutex saves_mutex;
std::vector<Save> saves;
std::atomic<int> save_seconds = 0;
int StandInSave(uint32_t preset) {
  {
    const std::lock_guard lock(saves_mutex);
    saves.push_back({.preset = preset, .before_streamline = generation->module_ == nullptr && !generation->initialized_});
  }
  std::this_thread::sleep_for(std::chrono::seconds(save_seconds.load()));
  return preset == 0 ? PresetWriter::HELD : PresetWriter::SAVED;
}

PFun_slDLSSGSetOptions* streamline_set_options = nullptr;
PFun_slDLSSGGetState* streamline_get_state = nullptr;
std::vector<sl::DLSSGOptions> sent;
uint32_t estimates = 0;
uint32_t shown = 2;
sl::Result NoteOptions(const sl::ViewportHandle& viewport, const sl::DLSSGOptions& options) {
  sent.push_back(options);
  return streamline_set_options(viewport, options);
}
sl::Result TellState(const sl::ViewportHandle& viewport, sl::DLSSGState& state, const sl::DLSSGOptions* options) {
  const sl::Result result = streamline_get_state(viewport, state, options);
  if (options != nullptr) ++estimates;
  state.numFramesActuallyPresented = shown;
  return result;
}

int failures = 0;
void Check(bool passed, const std::string& what) {
  std::printf("%s %s\n", (passed ? "PASS" : "FAIL"), what.c_str());
  failures += (passed ? 0 : 1);
}

uint32_t Logged(std::string_view text) {
  const std::lock_guard lock(log_mutex);
  return static_cast<uint32_t>(std::ranges::count_if(log_lines, [&](const std::string& line) { return line.find(text) != std::string::npos; }));
}

int Arm(const std::string& arm) {
  const WNDCLASSW window_class = {.lpfnWndProc = DefWindowProcW, .hInstance = GetModuleHandleW(nullptr), .lpszClassName = L"TwFgSmallForms"};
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
  ComPtr<ID3D11Device5> device5;
  ComPtr<ID3D11DeviceContext> context;
  ComPtr<ID3D11DeviceContext4> context4;
  ComPtr<ID3D11Fence> fence;
  if (window == nullptr || FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))
      || FAILED(device.As(&device5)) || FAILED(context.As(&context4)) || FAILED(device5->CreateFence(0, D3D11_FENCE_FLAG_SHARED, IID_PPV_ARGS(&fence)))) {
    std::puts("NOT RUN: no window or no device");
    return 2;
  }
  // The add-on's textures and fence, as the bridge makes them.
  const auto shared = std::make_unique<twattila::dlaa_bridge::Shared>();
  std::vector<ComPtr<ID3D11Texture2D>> textures;
  const auto texture = [&](UINT width, UINT height, DXGI_FORMAT format, float value) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                       .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET | D3D11_BIND_UNORDERED_ACCESS,
                                       .MiscFlags = D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE};
    ComPtr<ID3D11RenderTargetView> view;
    ComPtr<IDXGIResource1> resource;
    HANDLE handle = nullptr;
    auto& made = textures.emplace_back();
    if (SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &made)) && SUCCEEDED(device->CreateRenderTargetView(made.Get(), nullptr, &view))) {
      const std::array<float, 4> color = {value, value, value, 1.f};
      context->ClearRenderTargetView(view.Get(), color.data());
      made.As(&resource);
      resource->CreateSharedHandle(nullptr, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, nullptr, &handle);
    }
    return reinterpret_cast<uint64_t>(handle);
  };
  shared->fg_frame = texture(WIDTH, HEIGHT, DXGI_FORMAT_R10G10B10A2_UNORM, .3f);
  shared->fg_hudless = texture(WIDTH, HEIGHT, DXGI_FORMAT_R10G10B10A2_UNORM, .3f);
  shared->depth = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, .5f);
  shared->motion = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16_FLOAT, 0.f);
  HANDLE fence_handle = nullptr;
  fence->CreateSharedHandle(nullptr, GENERIC_ALL, nullptr, &fence_handle);
  shared->fence = reinterpret_cast<uint64_t>(fence_handle);
  shared->fg_window = reinterpret_cast<uint64_t>(window);
  shared->fg_inputs = 1;
  shared->fg_hudless_valid = 1;
  shared->fg_ui = 1;
  shared->width = RENDER_WIDTH;
  shared->height = RENDER_HEIGHT;
  constexpr std::array<float, 16> PROJECTION = {1.125f, 0, 0, 0, 0, 2, 0, 0, 0, 0, 1.0005f, 1, 0, 0, -1.0005f, 0};
  std::ranges::copy(PROJECTION, shared->fg_view_to_clip);
  std::ranges::copy(PROJECTION, shared->fg_view_projection);
  std::ranges::copy(PROJECTION, shared->fg_previous_view_projection);
  constexpr std::array<float, 12> CAMERA = {0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1};
  std::ranges::copy(CAMERA, shared->fg_camera);
  shared->fg_near = 1.f;
  shared->fg_far = 2000.f;

  // The arm: "auto" (RENODX_TW_TEST_FG_NO_DYNAMIC set by the parent), "slow" (preset C, its save 3 s), "0" to "3" the preset.
  uint32_t preset = 0;
  if (arm == "slow") {
    preset = 3;
    save_seconds = 3;
  } else if (arm != "auto") {
    preset = static_cast<uint32_t>(arm[0] - '0');
  }
  shared->fg_multiplier = (arm == "auto" || arm == "0") ? 1u : 2u;
  shared->fg_preset = preset;

  FrameGeneration12 made;
  generation = &made;
  std::destroy_at(&made.preset_writer_);
  std::construct_at(&made.preset_writer_, &StandInSave);
  std::array<wchar_t, MAX_PATH> path = {};
  GetModuleFileNameW(nullptr, path.data(), MAX_PATH);
  const std::wstring folder = std::filesystem::path(path.data()).parent_path().wstring();
  if (!made.Initialize(adapter.Get(), folder, preset) || !made.Open(*shared, twattila::dlaa_bridge::VERSION)) {
    std::printf("NOT RUN: %s\n", made.Status().c_str());
    return 2;
  }
  streamline_set_options = std::exchange(made.set_options_, &NoteOptions);
  streamline_get_state = std::exchange(made.get_state_, &TellState);

  uint64_t value = 1;
  const auto present = [&](uint32_t count) {
    for (uint32_t index = 0; index < count; ++index) {
      MSG message;
      while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&message);
      context4->Signal(fence.Get(), value);
      context->Flush();
      shared->value = value;
      ++shared->fg_frame_index;
      made.Present(shared.get());
      value += 2;
    }
  };
  const auto status_has = [&](std::string_view text) { return made.Status().find(text) != std::string::npos; };
  const auto auto_bit = [&] { return ((made.Presented() >> 17) & 1u) != 0u; };

  if (preset == 0) {
    Check(saves.empty(), "T3a an add-on that told no preset: nothing written before Streamline starts");
  } else {
    Check(saves.size() == 1 && saves[0].preset == preset && saves[0].before_streamline, "T3b the preset is written once, before Streamline is loaded");
  }
  present(120);
  if (!made.Generated()) {
    std::printf("NOT RUN: nothing generated: %s\n", made.Status().c_str());
    return 2;
  }
  std::printf("  status: %s\n", made.Status().c_str());

  if (arm == "auto") {
    Check(sent.back().mode == sl::DLSSGMode::eAuto && sent.back().numFramesToGenerate == 1 && sent.back().dynamicTargetFrameRate == 0.f,
          "T1a no Dynamic here: Dynamic asks DLSS-G for Auto, one generated frame, no target");
    Check(made.Status().starts_with("Frame generation: Auto, 2 frames presented per rendered frame"), "T1b the status says Auto");
    Check(auto_bit(), "T1c Shared::fg_presented says Auto (bit 17)");
    shown = 1;
    present(31);
    Check(made.Status() == "Frame generation: Auto, no generated frames at the moment (the game is faster without them)", "T1d and when Auto rests");
    shown = 2;
    shared->fg_multiplier = 2;
    present(31);
    Check(sent.back().mode == sl::DLSSGMode::eOn && !auto_bit() && !status_has("Auto"), "T1e 2x stays a fixed 2x");
  } else {
    Check(!auto_bit() && std::ranges::none_of(sent, [](const sl::DLSSGOptions& options) { return options.mode == sl::DLSSGMode::eAuto; }),
          "T1f a GPU with Dynamic, or a fixed count: never Auto");
  }

  if (arm == "0") {
    // The driver's own preset is asked for at the first present, as before.
    Check(saves.size() == 1 && saves[0].preset == 0, "T3c the driver's own: asked for at the first present");
    const auto* callback = sent.back().onErrorCallback;
    Check(callback != nullptr, "T4a DLSS-G has the call back for errors");
    if (callback != nullptr) {
      const auto fail = [&](HRESULT code) {
        callback(sl::APIError{.hres = code});
        present(1);
      };
      constexpr std::string_view LINE = "a present on DLSS-G's thread failed (0x";
      const uint32_t before = Logged(LINE);
      for (int count = 0; count < 3; ++count) fail(E_FAIL);
      Check(Logged(LINE) == before + 1 && Logged("thread failed (0x80004005)") == 1, "T4b the same error three times: one line");
      fail(S_OK);
      fail(DXGI_STATUS_OCCLUDED);
      Check(Logged(LINE) == before + 1, "T4c success codes: none");
    }
  } else if (arm == "slow") {
    const std::string_view told = "is not in the driver profile before Streamline starts (";
    uint32_t waited = 0;
    {
      const std::lock_guard lock(log_mutex);
      for (const std::string& line : log_lines) {
        if (const size_t at = line.find(told); at != std::string::npos) waited = std::strtoul(line.c_str() + at + told.size(), nullptr, 10);
      }
    }
    Check(waited >= 900 && waited < 2000, std::format("T3d a save of 3 s: Streamline starts after 1 s ({} ms)", waited));
    std::this_thread::sleep_for(std::chrono::seconds(3));
    present(31);
    Check(status_has("(the preset applies after restarting the game)"), "T3e and the status says when it counts");
    Check(saves.size() == 1, "T3f the first present does not ask again");
  } else if (preset != 0) {
    Check(status_has(std::format("(preset {})", "ABC"[preset - 1])), "T3g the status names the preset that runs");
    Check(saves.size() == 1, "T3f the first present does not ask again");
  }
  // The add-on asks for the layer in every arm: DLSS-G lays it over with the driver's own preset and B alone.
  if (arm != "slow") {
    Check(sent.back().enableUserInterfaceRecomposition == sl::Boolean::eTrue, "T2a the layer is handed over with every preset");
    Check(status_has("HUD recomposed") == (preset == 0 || preset == 2), "T2b the status says HUD recomposed where the preset does it");
  }
  if (preset == 2) {
    shared->fg_preset = 1;
    present(61);
    Check(status_has("(the preset applies after restarting the game)") && status_has("HUD recomposed"), "T3h another one: from the next start, B still runs");
    shared->fg_preset = 2;
    present(61);
    Check(status_has("(preset B)"), "T3i and back: B runs, no restart needed");
  }
  Check(estimates == 1 && Logged("Frame generation: DLSS-G estimates ") == 1 && Logged("DLSS-G estimates 0 MB") == 0,
        "T5 the video memory's estimate: asked once, one line, not 0");
  made.Close();
  made.Shutdown();
  DestroyWindow(window);
  std::printf("ARM %s: %s\n", arm.c_str(), (failures == 0 ? "PASSED" : "FAILED"));
  return failures == 0 ? 0 : 1;
}

}  // namespace

int main(int argument_count, char** arguments) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (argument_count > 2 && std::strcmp(arguments[1], "child") == 0) {
    const int code = Arm(arguments[2]);
    // As the helper ends: without the runtimes' own ends.
    TerminateProcess(GetCurrentProcess(), static_cast<UINT>(code));
  }
  wchar_t desktop_name[] = L"renodx_tw_fg_small_forms";
  const HDESK desktop = CreateDesktopW(desktop_name, nullptr, nullptr, 0, GENERIC_ALL, nullptr);
  if (desktop == nullptr) {
    std::printf("NOT RUN: CreateDesktopW failed (%lu)\n", GetLastError());
    return 2;
  }
  std::wstring path(MAX_PATH, L'\0');
  path.resize(GetModuleFileNameW(nullptr, path.data(), MAX_PATH));
  std::vector<std::string> arms(arguments + 1, arguments + argument_count);
  if (arms.empty()) {
    arms = {"auto", "0", "1", "2", "3", "slow"};
  }
  int worst = 0;
  for (const std::string& arm : arms) {
    std::printf("=== %s\n", arm.c_str());
    SetEnvironmentVariableW(L"RENODX_TW_TEST_FG_NO_DYNAMIC", (arm == "auto" ? L"1" : nullptr));
    std::wstring command = L"\"" + path + L"\" child " + std::wstring(arm.begin(), arm.end());
    STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = desktop_name, .dwFlags = STARTF_USESTDHANDLES,
                            .hStdInput = GetStdHandle(STD_INPUT_HANDLE), .hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE), .hStdError = GetStdHandle(STD_ERROR_HANDLE)};
    PROCESS_INFORMATION child = {};
    if (CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &child) == FALSE) {
      std::printf("NOT RUN: the child did not start (%lu)\n", GetLastError());
      return 2;
    }
    if (WaitForSingleObject(child.hProcess, 90000) != WAIT_OBJECT_0) {
      std::puts("FAIL: the child still runs after 90 s: ended");
      TerminateProcess(child.hProcess, 1);
      WaitForSingleObject(child.hProcess, 5000);
    }
    DWORD code = 1;
    GetExitCodeProcess(child.hProcess, &code);
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    std::printf("exit %lu\n", code);
    worst = std::max(worst, (code <= 2) ? static_cast<int>(code) : 1);
  }
  CloseDesktop(desktop);
  constexpr std::array WORDS = {"ALL PASSED", "FAILED", "NOT RUN"};
  std::printf("FG SMALL FORMS: %s\n", WORDS[worst]);
  return worst;
}
