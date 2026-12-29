/*
 * Copyright (C) 2026 ArshiaTN
 * Copyright (c) 2026 Bustanity (Phantom FX: the stand-in swap chain and the Streamline route this is ported from)
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <sl.h>
#include <sl_dlss_g.h>
#include <sl_helpers.h>
#include <sl_pcl.h>
#include <sl_reflex.h>
#include <sl_security.h>
#include <utility>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

// NVIDIA's NVAPI (MIT; build.ps1 adds it when build\downloads\nvapi holds it): the frame generation preset's driver profile.
#if __has_include(<nvapi.h>)
#include <nvapi.h>

#include <NvApiDriverSettings.h>
#endif

#include "../../talesofarise_dlss/ngx_backend.hpp"
#include "../dlaa_bridge.h"
#include "./camera_rows.hpp"
#include "./gpu_completion.hpp"
#include "./motion_xy.hpp"
#include "./preset_writer.hpp"
#include "./root_signature.hpp"
#include "./rr_d3d12.hpp"
#include "fg_ui.h"  // dxc -Fh (build.ps1)

// The DLAA helper's frame generation (bridge v5): NVIDIA's DLSS Frame Generation through Streamline (sl.interposer.dll,
// sl.common.dll, sl.dlss_g.dll, sl.reflex.dll, sl.pcl.dll and nvngx_dlssg.dll next to the helper) on a D3D12 device of
// its own. Attila is 32-bit and Streamline is 64-bit only, so the helper presents: into a child window it puts over the
// game's window (disabled: the game's window keeps the mouse and keyboard; Streamline counts a window of its parent
// process's foreground window as focused, tools\tw\fg_child), stretched to its client area, with the game's own swap
// chain still presenting underneath. Each request (a game present): the copy queue waits for the addon's fence value,
// copies the frame into the swap chain's back buffer and lets Streamline copy the DLAA depth and motion and the HUD-less
// image with the camera, then signals the next value; the present queue waits for that and presents (frame generation
// adds its frames there), then Reflex paces the next frame. Phantom FX's route by Bustanity (MIT). Multiplier 0 hides the
// window (the game's own image shows) and turns generation off.
// Bridge v12: the HUD's recomposition (a UI layer from the frame and its HUD-less image, fg_ui.cs_6_0.hlsl, which DLSS-G
// lays over the frames it makes) and NVIDIA's preset, written into this exe's driver profile before DLSS-G starts.
// Bridge v13: the debug view (the HUD-less image, or the frame with its UI layer tinted, presented instead). Bridge v23:
// the other backends, FSR's and XeSS's, in fg_proxy_d3d12.hpp, sharing the window.
// The motion's copy and the UI layer, which only this helper writes, go to DLSS-G without a copy of Streamline's: before it
// writes them again, the copy queue waits until DLSS-G has read them (Present).
namespace twattila::dlaa_helper {

using Microsoft::WRL::ComPtr;

// The child window a backend presents into, over the game's client area (disabled: the game's window keeps the mouse and
// keyboard), resized with the game's window; its swap chain stretches the frame to it.
struct FgWindow {
  HWND parent = nullptr;
  HWND window = nullptr;
  std::thread thread;
  int width = 0;
  int height = 0;
  // PC Latency Stats' ping (sl::PCLState::statsWindowMessage; 0: none), posted to this window's thread
  // (sl::PCLOptions::idThread): set before Make; `pinged` is taken at the next simulation start.
  UINT ping_message = 0;
  std::atomic_bool pinged = false;

  // No window, or not over `game_window`: the swap chain goes first (Close), then Make.
  [[nodiscard]] bool Stale(HWND game_window) const { return window == nullptr || !IsWindow(window) || parent != game_window; }

  void Close() {
    if (window != nullptr) PostMessageW(window, WM_CLOSE, 0, 0);
    if (thread.joinable()) thread.join();
    window = nullptr;
    // The next one starts at the bottom of the game's child windows [Microsoft: CreateWindowEx, Remarks], under another
    // backend's hidden one: Fit raises it, also at the same size.
    // Tests only (RENODX_TW_CONTROL_DEFINES): CONTROL_FG_SWITCH_FORGETS keeps the size, and FreeFeature's Reflex on.
#if !defined(CONTROL_FG_SWITCH_FORGETS)
    width = 0;
    height = 0;
#endif
  }

  bool Make(HWND game_window) {
    parent = game_window;
    std::atomic<HWND> made = nullptr;
    std::atomic_bool ready = false;
    // Its own thread keeps its messages flowing: the game's window thread sends to its child (and their input
    // queues are attached), so the helper's waits must never hold them up.
    thread = std::thread([this, game_window, ping = ping_message, &made, &ready] {
      const WNDCLASSW window_class = {.lpfnWndProc = WindowProcedure, .hInstance = GetModuleHandleW(nullptr), .lpszClassName = L"RenoDX_TW_FG"};
      RegisterClassW(&window_class);
      RECT client = {};
      GetClientRect(game_window, &client);
      HWND created = CreateWindowExW(WS_EX_NOPARENTNOTIFY, L"RenoDX_TW_FG", L"RenoDX frame generation", WS_CHILD | WS_DISABLED, 0, 0,
                                     std::max(client.right, 1L), std::max(client.bottom, 1L), game_window, nullptr,
                                     window_class.hInstance, nullptr);
      made.store(created);
      ready.store(true);
      if (created == nullptr) return;
      MSG message;
      while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        if (ping != 0 && message.message == ping) {
          pinged.store(true);
          continue;
        }
        DispatchMessageW(&message);
      }
    });
    while (!ready.load()) {
      Sleep(1);
    }
    window = made.load();
    if (window == nullptr) thread.join();
    return window != nullptr;
  }

  // The game's client area, which the window follows.
  [[nodiscard]] std::array<int, 2> ClientSize() const {
    RECT client = {};
    GetClientRect(parent, &client);
    return {std::max(static_cast<int>(client.right), 1), std::max(static_cast<int>(client.bottom), 1)};
  }

  // `client`: ClientSize, read once a present (the game's window can change between two reads).
  [[nodiscard]] bool Fits(const std::array<int, 2>& client) const { return client == std::array{width, height}; }

  void Fit(const std::array<int, 2>& client) {
    if (Fits(client)) return;
    width = client[0];
    height = client[1];
    SetWindowPos(window, HWND_TOP, 0, 0, width, height, SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
  }

  void Show() const {
    if (!IsWindowVisible(window)) ShowWindowAsync(window, SW_SHOWNA);
  }

  void Hide() const {
    if (window != nullptr) ShowWindowAsync(window, SW_HIDE);
  }

  static LRESULT CALLBACK WindowProcedure(HWND window, UINT message, WPARAM w_parameter, LPARAM l_parameter) {
    switch (message) {
      // The game's window under it takes the mouse.
      case WM_NCHITTEST:
        return HTTRANSPARENT;
      case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;
      case WM_CLOSE:
        DestroyWindow(window);
        return 0;
      case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
      default:
        return DefWindowProcW(window, message, w_parameter, l_parameter);
    }
  }
};

class FrameGeneration12 {
 public:
  // No Streamline is started in this process any more (Initialize): one had a device here, or this is a game session's
  // last fresh helper (main.cpp). Process-wide: the helper makes a new object for each Streamline start.
  inline static bool streamline_spent = false;

  // Streamline from `folder` and a D3D12 device on the game's GPU; false: unavailable (Status() says why). `preset`:
  // Shared::fg_preset, 0 also from an add-on that has not told it yet.
  bool Initialize(IDXGIAdapter1* adapter, const std::wstring& folder, uint32_t preset) {
    if (failed_) return false;
    if (device_) return true;
    // Streamline once; a device that could not be made is tried again each second and at the next set (no new device is
    // made in this process while anything holds a removed one: MakeOwnDevice).
    if (!initialized_) {
      // Streamline stopped after a GPU reset (Shutdown), and NVIDIA's runtimes stay loaded: each keeps the first sl.common's
      // log callback (Streamline 2.14.16 commonEntry.cpp:1476) and calls it from the next NGX start in the process,
      // slSetD3DDevice's or Ray Reconstruction's own (nvngx_dlss's, 12-24), but slShutdown freed sl.common and its log. So no
      // second slInit here (one process's restart is outside Streamline's contract, ProgrammingGuide 2.15), and no
      // Streamline in a helper that could not end for a fresh one after a loss (main.cpp end_for_fresh_helper).
      if (streamline_spent) {
        return Fail("after a GPU reset, DLSS Frame Generation returns when the game restarts");
      }
      const std::wstring interposer = folder + L"\\sl.interposer.dll";
      if (GetFileAttributesW(interposer.c_str()) == INVALID_FILE_ATTRIBUTES) return Fail("sl.interposer.dll is not next to the helper");
      if (!sl::security::verifyEmbeddedSignature(interposer.c_str())) return Fail("sl.interposer.dll is not signed by NVIDIA");
      // The player's preset goes into the driver profile before DLSS-G reads it at its start [NV: NvApiDriverSettings.h:84, :770-774],
      // so one that the profile lacks (a new driver, another PC) runs at once, not from the next start on. Never 0 here: it would
      // remove the player's choice for an add-on that has not told it (Present asks for 0). [OURS OP-687: at most 1 s, the add-on
      // gives up on an answer after 5 s]; later than that it counts from the next start, as one chosen now does.
      if (preset != 0) {
        const auto asked_at = std::chrono::steady_clock::now();
        preset_ = preset;
        preset_writer_.Request(preset);
        const int result = preset_writer_.WaitForResult(std::chrono::seconds(1));
        if (result == PresetWriter::HELD || result == PresetWriter::SAVED) {
          running_preset_ = preset;
        } else {
          running_preset_ = UNKNOWN_PRESET;
        }
        reshade::log::message(reshade::log::level::info,
                              std::format("[TW DLAA helper] Frame generation: preset {} {} before Streamline starts ({} ms).", preset,
                                          (running_preset_ == preset ? "is in the driver profile" : "is not in the driver profile"),
                                          std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - asked_at).count())
                                  .c_str());
      }
      module_ = LoadLibraryExW(interposer.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
      if (module_ == nullptr) return Fail("sl.interposer.dll did not load");
      const bool resolved = Resolve(&init_, "slInit") && Resolve(&shutdown_, "slShutdown") && Resolve(&is_supported_, "slIsFeatureSupported")
                            && Resolve(&set_device_, "slSetD3DDevice") && Resolve(&upgrade_, "slUpgradeInterface")
                            && Resolve(&native_, "slGetNativeInterface") && Resolve(&feature_function_, "slGetFeatureFunction")
                            && Resolve(&frame_token_, "slGetNewFrameToken") && Resolve(&set_tags_, "slSetTagForFrame")
                            && Resolve(&set_constants_, "slSetConstants") && Resolve(&free_resources_, "slFreeResources")
                            && Resolve(&get_requirements_, "slGetFeatureRequirements");
      if (!resolved) return Fail("sl.interposer.dll lacks Streamline's functions");

      std::array<const wchar_t*, 1> paths = {folder.c_str()};
      const std::array<sl::Feature, 3> features = {sl::kFeatureDLSS_G, sl::kFeatureReflex, sl::kFeaturePCL};
      sl::Preferences preferences = {};
      preferences.pathsToPlugins = paths.data();
      preferences.numPathsToPlugins = static_cast<uint32_t>(paths.size());
      preferences.pathToLogsAndData = paths[0];
      // Its warnings and errors into the helper's log too [NV: ProgrammingGuideDLSS_G.md :96 "highly recommended"], from its
      // logging thread; all of its lines stay in its own file.
      preferences.logMessageCallback = [](sl::LogType type, const char* message) {
        if (type == sl::LogType::eInfo) return;
        std::string line = message;
        if (line.ends_with('\n')) {
          line.pop_back();
        }
        reshade::log::message((type == sl::LogType::eError ? reshade::log::level::error : reshade::log::level::warning), line.c_str());
      };
      // eAllowOTA and eLoadDownloadedPlugins are Streamline's default [NV: sl_core_types.h:580; ProgrammingGuide.md 2.2.5
      // :415-433].
      preferences.flags = sl::PreferenceFlags::eDisableCLStateTracking | sl::PreferenceFlags::eUseManualHooking
                          | sl::PreferenceFlags::eUseDXGIFactoryProxy | sl::PreferenceFlags::eUseFrameBasedResourceTagging;
      // Tests go without both, for equal runs [NV: dx12_forest_ray_tracing upscale_streamline.cpp:611-627 SL_DISABLE_OTA].
      if (GetEnvironmentVariableW(L"RENODX_TW_TEST_NO_NEWER_MODELS", nullptr, 0) == 0) {
        preferences.flags |= sl::PreferenceFlags::eAllowOTA | sl::PreferenceFlags::eLoadDownloadedPlugins;
      }
      preferences.featuresToLoad = features.data();
      preferences.numFeaturesToLoad = static_cast<uint32_t>(features.size());
      preferences.engine = sl::EngineType::eCustom;
      preferences.engineVersion = talesofarise::dlss::ENGINE_VERSION;
      preferences.projectId = talesofarise::dlss::PROJECT_ID;
      if (const sl::Result result = init_(preferences, sl::kSDKVersion); result != sl::Result::eOk) {
        return Fail(std::format("Streamline did not start ({})", sl::getResultAsStr(result)));
      }
      initialized_ = true;
      DXGI_ADAPTER_DESC1 adapter_desc = {};
      adapter->GetDesc1(&adapter_desc);
      sl::AdapterInfo info = {};
      info.deviceLUID = reinterpret_cast<uint8_t*>(&adapter_desc.AdapterLuid);
      info.deviceLUIDSizeInBytes = sizeof(LUID);
      sl::Result supported = is_supported_(sl::kFeatureDLSS_G, info);
      // RENODX_TW_TEST_FG_DLSS_REFUSED=<sl::Result as a number> (tests): that answer.
      if (static const long test_refused = TestCallAt(L"RENODX_TW_TEST_FG_DLSS_REFUSED"); test_refused > 0) {
        supported = static_cast<sl::Result>(test_refused);
      }
      if (supported != sl::Result::eOk) {
        // What is missing [NV: ProgrammingGuideDLSS_G.md 17.0 :959-960 "inform the user accordingly"].
        std::string needs = "a recent driver and hardware-accelerated GPU scheduling";
        sl::FeatureRequirements requirements = {};
        const bool known = get_requirements_(sl::kFeatureDLSS_G, requirements) == sl::Result::eOk;
        if (known) {
          needs = std::format("driver {} (here {}), Windows {} (here {}){}", requirements.driverVersionRequired.toStr(),
                              requirements.driverVersionDetected.toStr(), requirements.osVersionRequired.toStr(),
                              requirements.osVersionDetected.toStr(),
                              ((requirements.flags & sl::FeatureRequirementFlags::eHardwareSchedulingRequired)
                                   ? ", hardware-accelerated GPU scheduling"
                                   : ""));
        }
        // What the player can change. A GPU without it answers eErrorNoSupportedAdapterFound before these are looked at [NV: Streamline
        // 2.14.16 sl.cpp:763-797].
        if (supported == sl::Result::eErrorOSDisabledHWS) {
          player_can_ = "turn on Hardware-accelerated GPU Scheduling in Windows and restart the PC";
        } else if (supported == sl::Result::eErrorDriverOutOfDate) {
          player_can_ = (known ? std::format("install driver {} or newer", requirements.driverVersionRequired.toStr()) : "install a newer driver");
        } else if (supported == sl::Result::eErrorOSOutOfDate) {
          player_can_ = (known ? std::format("update Windows to {} or newer", requirements.osVersionRequired.toStr()) : "update Windows");
        }
        return Fail(std::format("DLSS Frame Generation is not supported here ({}): it needs an RTX 40 or newer GPU, {}",
                                sl::getResultAsStr(supported), needs));
      }
    }
    const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
    // A device of its own, not D3D12CreateDevice's process singleton: ray tracing without the Agility SDK takes that one
    // (rt_d3d12.hpp), so its GPU fault removed frame generation's device too, and a removed singleton it still held could
    // come back here. One handed back removed (MakeOwnDevice's D3D12CreateDevice fallback: no ID3D12DeviceFactory, or
    // the factory refused while a removed device is held) never reaches Streamline, which does not let go of it: tried
    // again later.
    if (const HRESULT made = MakeOwnDevice(adapter, &device_); FAILED(made)) {
      status_ = std::format("Frame generation: no D3D12 device on the game's GPU (0x{:08X})", static_cast<uint32_t>(made));
      return false;
    }
    if (const HRESULT removed = device_->GetDeviceRemovedReason(); FAILED(removed)) {
      device_.Reset();
      status_ = std::format("Frame generation: the D3D12 device made on the game's GPU was already removed (0x{:08X})",
                            static_cast<uint32_t>(removed));
      return false;
    }
    streamline_spent = true;
    if (const sl::Result set = set_device_(device_.Get()); set != sl::Result::eOk) {
      return Fail(std::format("Streamline refused the D3D12 device ({})", sl::getResultAsStr(set)));
    }
    if (!Resolve(sl::kFeatureDLSS_G, &set_options_, "slDLSSGSetOptions") || !Resolve(sl::kFeatureDLSS_G, &get_state_, "slDLSSGGetState")
        || !Resolve(sl::kFeatureReflex, &set_reflex_, "slReflexSetOptions") || !Resolve(sl::kFeatureReflex, &sleep_, "slReflexSleep")
        || !Resolve(sl::kFeatureReflex, &get_reflex_state_, "slReflexGetState")
        || !Resolve(sl::kFeaturePCL, &set_marker_, "slPCLSetMarker") || !Resolve(sl::kFeaturePCL, &get_pcl_state_, "slPCLGetState")
        || !Resolve(sl::kFeaturePCL, &set_pcl_options_, "slPCLSetOptions")) {
      return Fail("Streamline lacks frame generation, Reflex or PC Latency");
    }
    // PC Latency Stats' ping message, for the window's thread ([OFFICIAL: Streamline 2.14.16 ProgrammingGuidePCL.md :15-17,
    // ProgrammingGuideReflex.md :22: the ping marker is PCL Stats' key marker]).
    if (sl::PCLState pcl; get_pcl_state_(pcl) == sl::Result::eOk) {
      window_.ping_message = pcl.statsWindowMessage;
    }
    sl::ReflexOptions reflex = {};
    reflex.mode = sl::ReflexMode::eLowLatency;
    set_reflex_(reflex);
    // Streamline's proxy of the device and its queue make the swap chain; the copies run on a native queue of their own.
    void* upgraded = device_.Get();
    if (const sl::Result taken = upgrade_(&upgraded); taken != sl::Result::eOk) {
      return Fail(std::format("Streamline did not take the D3D12 device ({})", sl::getResultAsStr(taken)));
    }
    if (upgraded == device_.Get()) device_->AddRef();
    streamline_device_.Attach(static_cast<ID3D12Device*>(upgraded));
    void* native_queue = nullptr;
    if (FAILED(streamline_device_->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(streamline_queue_.GetAddressOf())))
        || native_(streamline_queue_.Get(), &native_queue) != sl::Result::eOk || native_queue == nullptr) {
      return Fail("no D3D12 present queue");
    }
    present_queue_.Attach(static_cast<ID3D12CommandQueue*>(native_queue));
    // Before the fence: a start that fails later leaves no fence without its event (WaitIdle).
    event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (event_ == nullptr) return Fail("no completion event");
    if (FAILED(device_->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(copy_queue_.GetAddressOf())))
        || FAILED(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(own_fence_.GetAddressOf())))) {
      return Fail("no D3D12 copy queue");
    }
    for (Slot& slot : slots_) {
      if (FAILED(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(slot.allocator.GetAddressOf())))
          || FAILED(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, slot.allocator.Get(), nullptr,
                                               IID_PPV_ARGS(slot.list.GetAddressOf())))
          || FAILED(slot.list->Close())) {
        return Fail("no D3D12 command lists");
      }
    }
    // The UI layer's pass (fg_ui.cs_6_0.hlsl): the frame, the HUD-less image and the HUD's own opacity in, the layer (and the debug
    // view) out; its constants. Without it the HUD is not recomposed.
    const std::array<D3D12_DESCRIPTOR_RANGE, 2> ranges = {{
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 3, .BaseShaderRegister = 0, .OffsetInDescriptorsFromTableStart = 0},
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV, .NumDescriptors = 2, .BaseShaderRegister = 0, .OffsetInDescriptorsFromTableStart = 3},
    }};
    const std::array<D3D12_ROOT_PARAMETER, 2> parameters = {{
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
         .DescriptorTable = {.NumDescriptorRanges = static_cast<UINT>(ranges.size()), .pDescriptorRanges = ranges.data()}},
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, .Constants = {.ShaderRegister = 0, .Num32BitValues = 6}},
    }};
    const D3D12_ROOT_SIGNATURE_DESC root_desc = {.NumParameters = static_cast<UINT>(parameters.size()), .pParameters = parameters.data()};
    const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = 5,
                                                  .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    descriptor_step_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    std::string why;
    if (FAILED(MakeRootSignature(device_.Get(), root_desc, ui_signature_.GetAddressOf(), &why))
        || FAILED(device_->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(ui_heap_.GetAddressOf())))) {
      ui_signature_.Reset();
    } else {
      const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline_desc = {.pRootSignature = ui_signature_.Get(),
                                                               .CS = {.pShaderBytecode = std::data(FG_UI), .BytecodeLength = std::size(FG_UI)}};
      device_->CreateComputePipelineState(&pipeline_desc, IID_PPV_ARGS(ui_pipeline_.GetAddressOf()));
    }
    if (!ui_pipeline_) {
      reshade::log::message(reshade::log::level::warning,
                            std::format("[TW DLAA helper] Frame generation: the game's interface is not taken apart, its pass could not be made ({}).",
                                        why.empty() ? "heap or pipeline" : why.c_str())
                                .c_str());
    }
    status_ = "Frame generation ready";
    return true;
  }

  // The addon's frame, HUD-less image, depth and motion (bridge v5; handles still open) and fence, its bridge version;
  // false: not all could be opened.
  bool Open(const dlaa_bridge::Shared& shared, uint32_t version) {
    Close();
    if (!device_) return false;
    version_ = version;
    const auto open = [&](uint64_t handle, REFIID id, void** object) {
      return SUCCEEDED(device_->OpenSharedHandle(reinterpret_cast<HANDLE>(handle), id, object));
    };
    if (!open(shared.fg_frame, IID_PPV_ARGS(frame_.GetAddressOf())) || !open(shared.fg_hudless, IID_PPV_ARGS(hudless_.GetAddressOf()))
        || !open(shared.depth, IID_PPV_ARGS(depth_.GetAddressOf())) || !open(shared.motion, IID_PPV_ARGS(motion_.GetAddressOf()))
        || (version >= 36 && shared.fg_motion != 0
            && !open(shared.fg_motion, IID_PPV_ARGS(own_motion_.GetAddressOf())))
        || (version >= 71 && shared.fg_haze != 0 && !open(shared.fg_haze, IID_PPV_ARGS(haze_.GetAddressOf())))
        || (version >= dlaa_bridge::FG_HUD_ALPHA_VERSION && shared.fg_hud_alpha != 0
            && !open(shared.fg_hud_alpha, IID_PPV_ARGS(hud_alpha_.GetAddressOf())))
        || !open(shared.fence, IID_PPV_ARGS(fence_.GetAddressOf()))) {
      Close();
      // The addon stops asking: the game's own image shows, not the window's last frame.
      window_.Hide();
      return false;
    }
    motion_xy_.Open(device_.Get(), motion_.Get());
    own_motion_xy_.Open(device_.Get(), own_motion_.Get());
    const D3D12_RESOURCE_DESC frame_desc = frame_->GetDesc();
    width_ = static_cast<UINT>(frame_desc.Width);
    height_ = frame_desc.Height;
    format_ = frame_desc.Format;
    // The UI layer (DLSS-G's UI alpha: one byte a pixel, NVIDIA's faster UI input) and its pass's views; the debug
    // view's slot empty until it is asked for.
    if (ui_pipeline_) {
      const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
      const D3D12_RESOURCE_DESC ui_desc = {
          .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
          .Width = width_,
          .Height = height_,
          .DepthOrArraySize = 1,
          .MipLevels = 1,
          .Format = DXGI_FORMAT_R8_UNORM,
          .SampleDesc = {.Count = 1},
          .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
      };
      if (SUCCEEDED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &ui_desc, D3D12_RESOURCE_STATE_COMMON, nullptr,
                                                     IID_PPV_ARGS(ui_.GetAddressOf())))) {
        D3D12_CPU_DESCRIPTOR_HANDLE handle = ui_heap_->GetCPUDescriptorHandleForHeapStart();
        device_->CreateShaderResourceView(frame_.Get(), nullptr, handle);
        handle.ptr += descriptor_step_;
        device_->CreateShaderResourceView(hudless_.Get(), nullptr, handle);
        handle.ptr += descriptor_step_;
        const D3D12_SHADER_RESOURCE_VIEW_DESC hud_alpha_desc = {.Format = DXGI_FORMAT_R8_UNORM,
                                                                .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                                .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                                .Texture2D = {.MipLevels = 1}};
        device_->CreateShaderResourceView(hud_alpha_.Get(), &hud_alpha_desc, handle);
        handle.ptr += descriptor_step_;
        device_->CreateUnorderedAccessView(ui_.Get(), nullptr, nullptr, handle);
        handle.ptr += descriptor_step_;
        const D3D12_UNORDERED_ACCESS_VIEW_DESC empty_desc = {.Format = format_, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
        device_->CreateUnorderedAccessView(nullptr, nullptr, &empty_desc, handle);
      }
    }
    return true;
  }

  // The swap chain and window kept (made again at the next frame of another size or format).
  void Close() {
    WaitForInputs();
    WaitIdle();
    frame_.Reset();
    hudless_.Reset();
    depth_.Reset();
    motion_xy_.Close();
    own_motion_xy_.Close();
    motion_.Reset();
    own_motion_.Reset();
    haze_.Reset();
    hud_alpha_.Reset();
    fence_.Reset();
    ui_.Reset();
    debug_view_.Reset();
  }

  // One present (the request's value: the frame is written; the next is signalled once copied). False: not presented
  // (the game's own image shows).
  bool Present(dlaa_bridge::Shared* shared) {
    const uint64_t value = shared->value;
    if (!fence_ || !frame_ || failed_ || shared->fg_window == 0) {
      SignalOnly(value);
      return false;
    }
    const auto game_window = reinterpret_cast<HWND>(static_cast<uintptr_t>(shared->fg_window));
    if (shared->fg_multiplier == 0 || !IsWindow(game_window)) {
      // Off: the window hidden (the game's image shows); its swap chain kept for later, and its mode: no Present would
      // apply an Off here (options take effect at the next one), the next frame only has no connection to the last.
      after_hidden_ = true;
      Rearm();
      window_.Hide();
      SignalOnly(value);
      return false;
    }
    if (const std::array<uint32_t, 7> settings = {shared->fg_multiplier, shared->fg_reflex_boost, shared->fg_frame_limit, shared->fg_sdr,
                                                  version_ >= 12 ? shared->fg_preset : 0u, version_ >= 12 ? shared->fg_ui : 0u,
                                                  version_ >= 13 ? shared->fg_debug : 0u};
        settings != player_settings_) {
      player_settings_ = settings;
      Rearm();
    }
    static const long test_removal_at = TestCallAt(L"RENODX_TW_TEST_FG_DEVICE_REMOVAL");
    static long test_presents = 0;
    if (++test_presents == test_removal_at) {
      if (ComPtr<ID3D12Device5> device5; SUCCEEDED(device_.As(&device5))) device5->RemoveDevice();
    }
    // NVIDIA's preset into the driver profile (DLSS-G reads it when it starts: a new one applies at the next start), on
    // a thread of its own (loading the driver's profiles takes long).
    if (version_ >= 12 && shared->fg_preset != preset_) {
      preset_ = shared->fg_preset;
      preset_writer_.Request(preset_);
    }
    // On again between ReleaseIdle's steps: its next one starts from the first again.
    collecting_since_.reset();
    if (!PrepareWindow(game_window, shared->fg_sdr != 0)) {
      SignalOnly(value);
      return false;
    }
    // Tests only (RENODX_TW_CONTROL_DEFINES): the release's Reflex off is forgotten, the player's is not set again.
#if defined(CONTROL_FG_REFLEX_STAYS_OFF)
    reflex_off_ = false;
#endif
    if (std::exchange(reflex_off_, false) || shared->fg_reflex_boost != reflex_boost_ || shared->fg_frame_limit != frame_limit_) {
      reflex_boost_ = shared->fg_reflex_boost;
      frame_limit_ = shared->fg_frame_limit;
      sl::ReflexOptions reflex = {};
      reflex.mode = (reflex_boost_ != 0 ? sl::ReflexMode::eLowLatencyWithBoost : sl::ReflexMode::eLowLatency);
      reflex.frameLimitUs = (frame_limit_ != 0 ? 1000000u / std::min(frame_limit_, 1000u) : 0u);
      // sl.reflex passes its idThread on to PC Latency's ping (PrepareWindow).
      reflex.idThread = GetThreadId(window_.thread.native_handle());
      set_reflex_(reflex);
    }
    const uint32_t frame = shared->fg_frame_index + index_shift_;
    last_index_ = frame;
    sl::FrameToken* token = nullptr;
    uint32_t frame_index = frame;
    frame_token_(token, &frame_index);
    // The game's frame (its simulation and its own submission, no hook in its loop to split them) ran since its
    // simulation start at the last answer; the helper's submission of it starts now. [OFFICIAL: nvapi.h
    // NV_LATENCY_MARKER_TYPE: RENDERSUBMIT_START before the frame's D3D calls; ProgrammingGuideReflex.md: every span non-zero
    // (back to back at the answer they gave simulation 0 ms, osa_ RF7).]
    // Only behind its start: the first frame after a pause, or after a wait that ran out, had none.
    // Tests only (RENODX_TW_CONTROL_DEFINES): CONTROL_FG_END_WITHOUT_START sends it always.
#if defined(CONTROL_FG_END_WITHOUT_START)
    simulation_started_ = frame;
#endif
    if (std::exchange(simulation_started_, {}) == frame) {
      Marker(sl::PCLMarker::eSimulationEnd, token);
    }
    // Reflex's flash indicator [NV: ProgrammingGuideReflex.md :142-147, checklist :248].
    if (version_ >= 36 && shared->fg_left_click != 0) {
      sl::ReflexState reflex = {};
      if (get_reflex_state_(reflex) == sl::Result::eOk && reflex.flashIndicatorDriverControlled) {
        Marker(sl::PCLMarker::eTriggerFlash, token);
      }
    }
    Marker(sl::PCLMarker::eRenderSubmitStart, token);

    // The copy into the swap chain's back buffer and Streamline's copies of the inputs, after the addon's value.
    Slot& slot = slots_[next_slot_];
    next_slot_ = (next_slot_ + 1) % slots_.size();
    // The slot's last use not proven done on a live device (its allocator still feeds the GPU): nothing is executed for
    // this present, the game's own image shows and the next present asks again (the game's GPU can be seconds behind;
    // giving up here left frame generation off until the game restarted). No recording: the backend gives up (main.cpp:
    // Auto's next; after a GPU reset a new device).
    if (!WaitForGpu(own_fence_.Get(), event_, slot.done, FENCE_TIMEOUT)) {
      status_ = "Frame generation: its GPU work did not finish";
      after_hidden_ = true;
      window_.Hide();
      SignalOnly(value);
      return false;
    }
    if (FAILED(slot.allocator->Reset()) || FAILED(slot.list->Reset(slot.allocator.Get(), nullptr))) {
      SignalOnly(value);
      return Fail("D3D12 stopped");
    }
    ComPtr<ID3D12Resource> target;
    if (FAILED(chain_->GetBuffer(chain_->GetCurrentBackBufferIndex(), IID_PPV_ARGS(target.GetAddressOf())))) {
      slot.list->Close();
      SignalOnly(value);
      return Fail("the swap chain has no back buffer");
    }
    // The motion's copy and the UI layer, written below, may still be read by the last present's DLSS-G on Streamline's queues:
    // the copy queue waits for the fence of DLSS-G's state (none: it read nothing) [NV: ProgrammingGuideDLSS_G.md 15.1
    // :893-903, "must wait"; RTXPT Sample.cpp:2411-2419, :2865-2876]. Where that read failed, this thread waits for the present
    // queue, which is blocked until DLSS-G is done [NV: sl_dlss_g.h:57-58 eBlockPresentingClientQueue].
    if (Generated()) {
      if (!ReadState()) {
        WaitIdle();
        LogOrder(" idle");
      } else if (state_.inputsProcessingCompletionFence != nullptr) {
        copy_queue_->Wait(static_cast<ID3D12Fence*>(state_.inputsProcessingCompletionFence), state_.lastPresentInputsProcessingCompletionFenceValue);
        LogOrder(" wait={}", state_.lastPresentInputsProcessingCompletionFenceValue);
      }
    }
    const bool inputs = shared->fg_inputs != 0 && token != nullptr && shared->width != 0 && shared->height != 0;
    const bool hudless_valid = inputs && shared->fg_hudless_valid != 0;
    // The debug view (v13): 1 the HUD-less image presented (no UI layer then), 2 the frame with its UI layer tinted.
    debug_ = (version_ >= 13 && hudless_valid ? shared->fg_debug : 0u);
    // The UI layer from the frame and its HUD-less image (v12, HUD Recomposition), before the frame's copy.
    const bool ui = hudless_valid && ui_ && version_ >= 12 && shared->fg_ui != 0 && debug_ != 1;
    layered_ = ui && hud_alpha_ && shared->fg_hud_alpha_written != 0;
    const bool own_motion = own_motion_ && shared->fg_motion_written != 0;
    // The debug view's frame (the swap chain's format, the pass's last view), made at its first use.
    if (ui && debug_ == 2 && !debug_view_) {
      const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
      const D3D12_RESOURCE_DESC debug_desc = {
          .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
          .Width = width_,
          .Height = height_,
          .DepthOrArraySize = 1,
          .MipLevels = 1,
          .Format = format_,
          .SampleDesc = {.Count = 1},
          .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
      };
      if (SUCCEEDED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &debug_desc, D3D12_RESOURCE_STATE_COMMON, nullptr,
                                                     IID_PPV_ARGS(debug_view_.GetAddressOf())))) {
        D3D12_CPU_DESCRIPTOR_HANDLE handle = ui_heap_->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += 4 * static_cast<SIZE_T>(descriptor_step_);
        device_->CreateUnorderedAccessView(debug_view_.Get(), nullptr, nullptr, handle);
      }
    }
    const bool tinted = ui && debug_ == 2 && debug_view_;
    ID3D12Resource* source = frame_.Get();
    if (debug_ == 1) {
      source = hudless_.Get();
    } else if (tinted) {
      source = debug_view_.Get();
    }
    const auto transition = [](ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
      return D3D12_RESOURCE_BARRIER{.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                    .Transition = {.pResource = resource, .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                                   .StateBefore = before, .StateAfter = after}};
    };
    // The frame and the HUD-less image are read by the pass and the copy; the shared textures decay to COMMON.
    constexpr D3D12_RESOURCE_STATES READ = D3D12_RESOURCE_STATE_COPY_SOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    std::array<D3D12_RESOURCE_BARRIER, 5> barriers = {
        transition(frame_.Get(), D3D12_RESOURCE_STATE_COMMON, READ),
        transition(hudless_.Get(), D3D12_RESOURCE_STATE_COMMON, READ),
        transition(target.Get(), D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_DEST),
        transition(ui_.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
        transition(debug_view_.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
    };
    UINT barrier_count = 3;
    if (tinted) {
      barrier_count = 5;
    } else if (ui) {
      barrier_count = 4;
    }
    slot.list->ResourceBarrier(barrier_count, barriers.data());
    if (layered_) {
      const D3D12_RESOURCE_BARRIER read = transition(hud_alpha_.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
      slot.list->ResourceBarrier(1, &read);
    }
    if (ui) {
      ID3D12DescriptorHeap* heap = ui_heap_.Get();
      slot.list->SetDescriptorHeaps(1, &heap);
      slot.list->SetComputeRootSignature(ui_signature_.Get());
      slot.list->SetPipelineState(ui_pipeline_.Get());
      slot.list->SetComputeRootDescriptorTable(0, ui_heap_->GetGPUDescriptorHandleForHeapStart());
      // A difference past rounding is UI (fg_ui.cs_6_0.hlsl): 2.5 of the swap chain format's steps (HDR10 10 bits, SDR 8).
      const float threshold = 2.5f / (format_ == DXGI_FORMAT_R10G10B10A2_UNORM ? 1023.f : 255.f);
      const std::array<uint32_t, 6> constants = {width_, height_, std::bit_cast<uint32_t>(threshold), (tinted ? 1u : 0u),
                                                 (format_ == DXGI_FORMAT_R10G10B10A2_UNORM && !chain_sdr_ ? 1u : 0u), (layered_ ? 1u : 0u)};
      slot.list->SetComputeRoot32BitConstants(1, static_cast<UINT>(constants.size()), constants.data(), 0);
      slot.list->Dispatch((width_ + 7) / 8, (height_ + 7) / 8, 1);
      barriers[0] = transition(ui_.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON);
      barriers[1] = transition(debug_view_.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
      slot.list->ResourceBarrier((tinted ? 2u : 1u), barriers.data());
    }
    if (layered_) {
      const D3D12_RESOURCE_BARRIER back = transition(hud_alpha_.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COMMON);
      slot.list->ResourceBarrier(1, &back);
    }
    slot.list->CopyResource(target.Get(), source);
    barriers = {
        transition(frame_.Get(), READ, D3D12_RESOURCE_STATE_COMMON),
        transition(hudless_.Get(), READ, D3D12_RESOURCE_STATE_COMMON),
        transition(target.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PRESENT),
        transition(debug_view_.Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_COMMON),
    };
    slot.list->ResourceBarrier((tinted ? 4u : 3u), barriers.data());
    if (inputs) {
      // The motion copied in the tagged extent, which DLSS-G reads [NV: ProgrammingGuideDLSS_G.md :710].
      MotionXy& motion_xy = (own_motion ? own_motion_xy_ : motion_xy_);
      sl::Resource depth = {sl::ResourceType::eTex2d, depth_.Get(), D3D12_RESOURCE_STATE_COMMON};
      sl::Resource motion = {sl::ResourceType::eTex2d, motion_xy.Record(slot.list.Get(), shared->width, shared->height),
                             D3D12_RESOURCE_STATE_COMMON};
      sl::Resource hudless = {sl::ResourceType::eTex2d, hudless_.Get(), D3D12_RESOURCE_STATE_COMMON};
      sl::Resource ui_layer = {sl::ResourceType::eTex2d, ui_.Get(), D3D12_RESOURCE_STATE_COMMON};
      tagged_motion_format_ = static_cast<ID3D12Resource*>(motion.native)->GetDesc().Format;
      const sl::Extent render = {.top = 0, .left = 0, .width = shared->width, .height = shared->height};
      // What this helper writes: eValidUntilPresent, no copy (the wait above). What the add-on writes: eOnlyValidNow, Streamline
      // copies the whole texture in this list (resourceTaggingForFrame.cpp:154-206), because the copy queue signals the add-on's
      // next value before the Present, and the add-on then writes the next frame's; the motion too where Record gives back
      // the add-on's own (16-bit motion) [NV: ProgrammingGuideDLSS_G.md 5.2 :274-279].
      // Tests only (RENODX_TW_CONTROL_DEFINES): CONTROL_FG_COPIES lets Streamline copy all of them, as before.
#if defined(CONTROL_FG_COPIES)
      constexpr sl::ResourceLifecycle OWN_LIFE = sl::ResourceLifecycle::eOnlyValidNow;
#else
      constexpr sl::ResourceLifecycle OWN_LIFE = sl::ResourceLifecycle::eValidUntilPresent;
#endif
      const bool addons_motion = motion.native == (own_motion ? own_motion_.Get() : motion_.Get());
      const sl::ResourceLifecycle motion_life = (addons_motion ? sl::ResourceLifecycle::eOnlyValidNow : OWN_LIFE);
      std::array<sl::ResourceTag, 5> tags = {
          sl::ResourceTag(&depth, sl::kBufferTypeDepth, sl::ResourceLifecycle::eOnlyValidNow, &render),
          sl::ResourceTag(&motion, sl::kBufferTypeMotionVectors, motion_life, &render),
          sl::ResourceTag(&hudless, sl::kBufferTypeHUDLessColor, sl::ResourceLifecycle::eOnlyValidNow),
          sl::ResourceTag(&ui_layer, sl::kBufferTypeUIAlpha, OWN_LIFE),
      };
      uint32_t tag_count = 2;
      if (ui) {
        tag_count = 4;
      } else if (hudless_valid) {
        tag_count = 3;
      }
      // The heat haze bent the finished picture, the HUD-less image too; the depth and the motion are the straight one's [NV:
      // ProgrammingGuideDLSS_G.md 5.1 :270]. A half-size RGBA16F in parts of the picture, the scaled motion's unit.
      sl::Resource haze = {sl::ResourceType::eTex2d, haze_.Get(), D3D12_RESOURCE_STATE_COMMON};
      if (haze_ && hudless_valid && shared->fg_haze_written != 0) {
        tags[tag_count++] = sl::ResourceTag(&haze, sl::kBufferTypeBidirectionalDistortionField, sl::ResourceLifecycle::eOnlyValidNow);
      }
      Report(set_tags_(*token, VIEWPORT, tags.data(), tag_count, slot.list.Get()), "its inputs");
      tagged_ = true;
      constexpr const char* OWN_WORD = (OWN_LIFE == sl::ResourceLifecycle::eOnlyValidNow ? "-copied" : "");
      LogOrder(" tags={}:motion{}:ui{}", tag_count, (addons_motion ? "-shared" : OWN_WORD), OWN_WORD);
    } else if (tagged_ && token != nullptr) {
      TagNothing(*token);
    }
    if (FAILED(slot.list->Close())) {
      SignalOnly(value);
      return Fail("D3D12 stopped");
    }
    copy_queue_->Wait(fence_.Get(), value);
    ID3D12CommandList* lists[] = {slot.list.Get()};
    copy_queue_->ExecuteCommandLists(1, lists);
    copy_queue_->Signal(fence_.Get(), value + 1);
    LogOrder(" execute signal");
    slot.done = ++own_value_;
    copy_queue_->Signal(own_fence_.Get(), slot.done);
    present_queue_->Wait(fence_.Get(), value + 1);

    UpdateStatus(inputs, shared->fg_hudless_valid != 0);
    // What to generate: off on frames without the inputs (menus, loading), keeping its memory meanwhile, and for the first
    // presents after the buffers changed (NVIDIA: no off and on without a Present between). Dynamic (1): up to the most, as
    // many as the player's frame rate limit or the display's refresh rate takes (SetGeneration; else 2x).
    const bool dynamic = shared->fg_multiplier == 1 && dynamic_supported_;
    // A GPU without Dynamic: Auto, 2x that DLSS-G turns off by itself where the game is faster without it [NV: ProgrammingGuideDLSS_G.md
    // 6.3 "Auto Mode as a Fallback" :571-580; RTX UI Developer Guidelines, "Auto": RTX 40, 2x]. Only once the state was read.
    auto_ = shared->fg_multiplier == 1 && !dynamic_supported_ && max_frames_ != 0;
    // 2x until the most is known [NV: ProgrammingGuideDLSS_G.md 6.2 :533-536 "must be verified before use"].
    const uint32_t most = std::max(max_frames_, 2u);
    const uint32_t frames = (dynamic ? most : std::clamp(shared->fg_multiplier, 2u, most));
    const bool generates = inputs && presents_after_resize_ == 0 && stopped_.empty() && !TooSmall();
    sl::DLSSGMode mode = sl::DLSSGMode::eOn;
    if (!generates) {
      mode = sl::DLSSGMode::eOff;
    } else if (dynamic) {
      mode = sl::DLSSGMode::eDynamic;
    } else if (auto_) {
      mode = sl::DLSSGMode::eAuto;
    }
    SetGeneration(mode, frames - 1, shared->fg_hudless_valid != 0, ui);
    // What DLSS-G takes by its own estimate, once a swap chain size: too dear for each frame [NV: ProgrammingGuideDLSS_G.md 15.0
    // :879-891]. The last present's state is read before it (ReadState): each read starts its frame count anew.
    if (generates && std::exchange(estimated_, {chain_width_, chain_height_}) != std::array{chain_width_, chain_height_}) {
      ReadState();
      sl::DLSSGOptions options = {};
      options.mode = mode;
      options.numFramesToGenerate = frames - 1;
      options.flags = sl::DLSSGFlags::eRequestVRAMEstimate;
      options.numBackBuffers = BUFFER_COUNT;
      options.mvecDepthWidth = shared->width;
      options.mvecDepthHeight = shared->height;
      options.colorWidth = chain_width_;
      options.colorHeight = chain_height_;
      options.colorBufferFormat = static_cast<uint32_t>(chain_format_);
      options.mvecBufferFormat = static_cast<uint32_t>(tagged_motion_format_);
      options.depthBufferFormat = static_cast<uint32_t>(depth_->GetDesc().Format);
      options.hudLessBufferFormat = (hudless_valid ? static_cast<uint32_t>(format_) : 0u);
      options.uiBufferFormat = static_cast<uint32_t>(ui ? DXGI_FORMAT_R8_UNORM : DXGI_FORMAT_UNKNOWN);
      options.enableUserInterfaceRecomposition = (ui ? sl::Boolean::eTrue : sl::Boolean::eFalse);
      sl::DLSSGState estimate = {};
      if (const sl::Result asked = get_state_(VIEWPORT, estimate, &options); asked == sl::Result::eOk) {
        reshade::log::message(reshade::log::level::info,
                              std::format("[TW DLAA helper] Frame generation: DLSS-G estimates {} MB of video memory at {} x {}.",
                                          estimate.estimatedVRAMUsageInBytes >> 20, chain_width_, chain_height_)
                                  .c_str());
      } else {
        reshade::log::message(reshade::log::level::warning,
                              std::format("[TW DLAA helper] Frame generation: DLSS-G gave no estimate of its video memory ({}).", sl::getResultAsStr(asked)).c_str());
      }
    }
    if (presents_after_resize_ != 0) --presents_after_resize_;
    if (inputs) SetConstants(*shared, *token);
    // DLSS-G keeps its memory while it is off: the next frame it generates from has no connection to that one, whatever a
    // present in between already said [NV: DLSS-FG guide 310.7 Parameter_Reset "unrelated to the previous frame"].
    if (!generates) after_hidden_ = true;
    Marker(sl::PCLMarker::eRenderSubmitEnd, token);
    Marker(sl::PCLMarker::ePresentStart, token);
    // The game's V-Sync where this DLSS-G takes it [NV: ProgrammingGuideDLSS_G.md 22.1-22.2 :1097-1127].
    const UINT interval = (version_ >= 36 && vsync_supported_ ? std::min(shared->fg_sync_interval, 1u) : 0u);
    const HRESULT presented = (TEST_PRESENT_FAILS ? E_FAIL : PresentChain(interval));
    Marker(sl::PCLMarker::ePresentEnd, token);
    if (TEST_ORDER) {
      reshade::log::message(reshade::log::level::info,
                            std::format("[TW DLAA helper] Test: FG order, frame {}, inputs {}:{}", frame, (inputs ? 1 : 0), std::exchange(order_, {})).c_str());
      if (ComPtr<ID3D12InfoQueue> layer; SUCCEEDED(device_.As(&layer))) {
        reshade::log::message(reshade::log::level::info,
                              std::format("[TW DLAA helper] Test: FG D3D12 layer: {} messages", layer->GetNumStoredMessages()).c_str());
        for (UINT64 index = 0; index < layer->GetNumStoredMessages(); ++index) {
          SIZE_T bytes = 0;
          layer->GetMessage(index, nullptr, &bytes);
          std::vector<uint8_t> message(bytes);
          auto* found = reinterpret_cast<D3D12_MESSAGE*>(message.data());
          if (SUCCEEDED(layer->GetMessage(index, found, &bytes)) && found->Severity <= D3D12_MESSAGE_SEVERITY_WARNING) {
            reshade::log::message(reshade::log::level::warning,
                                  std::format("[TW DLAA helper] Test: FG D3D12 #{}: {}", static_cast<int>(found->ID), found->pDescription).c_str());
          }
        }
        layer->ClearStoredMessages();
      }
    }
    synced_ = SUCCEEDED(presented) && interval != 0;
    if (SUCCEEDED(presented)) {
      failed_presents_ = 0;
      window_.Show();
    } else if (++failed_presents_ >= FAILED_PRESENTS_LIMIT && !Lost()) {
      // Not a GPU reset (main.cpp replaces the device): the game's own image, not a frozen window over it.
      Fail(std::format("Present keeps failing (0x{:08X})", static_cast<uint32_t>(presented)));
    }
    // The next frame's Reflex sleep and simulation start (the game waits for this answer), and a PC Latency ping since the
    // last one: that frame's simulation picks up the input ([OFFICIAL: ProgrammingGuidePCL.md: "set a flag for the next
    // simulation to send the ping marker"]).
    uint32_t next_index = frame + 1;
    sl::FrameToken* next = nullptr;
    if (frame_token_(next, &next_index) == sl::Result::eOk && next != nullptr) {
      sleep_(*next);
      // Taken before the simulation starts: a ping landing after it counts for the frame after.
      const bool pinged = window_.pinged.exchange(false);
      Marker(sl::PCLMarker::eSimulationStart, next);
      simulation_started_ = frame + 1;
      if (pinged) {
        Marker(sl::PCLMarker::ePCLatencyPing, next);
      }
    }
    return SUCCEEDED(presented);
  }

  // Off for long (main.cpp's IDLE_RELEASE), or another backend takes over (main.cpp's open_generation): as NVIDIA's guide
  // asks of a feature turned off in the settings, its resources freed [NV: ProgrammingGuideDLSS_G.md 6.4 :596-601]
  // (eRetainResourcesWhenOff keeps them through menus: MFG's video memory did not come back, ATN 2026-11-01), the window and
  // swap chain gone too. The next present with it on makes them again.
  // Streamline stays: stopping it here (v126) left the helper silent at the first Ray Reconstruction + ray tracing start
  // after it (ATN's log, 2026-11-01). True: all let go; false: to be called again (step 2 ten seconds later).
  // Streamline frees only inside a present [NV: ProgrammingGuide.md 2.2.2.3 :375-379], what it copied of the inputs only once
  // unused for more than 10,000 ms (sl.common commonInterface.cpp:719-724 through the base class, so sl.chi compute.h:524's
  // time, not generic.cpp:258's 1000): a chain closed at once left about 440 MB with it. [OURS OP-286: NVIDIA's callers go
  // on presenting the game's picture (RTXPT Sample.cpp:2398-2421); this window lies over the game's and has none while
  // off: nine presents of it hidden, its buffers 64 x 64 (else Streamline's copies of the old ones wait for a present after
  // the chain that never comes).]
  [[nodiscard]] bool ReleaseIdle() {
    if (chain_ && IsWindow(window_.window) && !Lost()) {
      if (collecting_since_) {
        if (std::chrono::steady_clock::now() - *collecting_since_ < std::chrono::milliseconds(10100)) return false;
        CollectPresents(5);
        WaitIdle();
        CloseChain();
        return true;
      }
      // Requests that ended with it on (no Off before) left the window shown.
      window_.Hide();
      FreeFeature();
      if (SUCCEEDED(chain_->ResizeBuffers(BUFFER_COUNT, 64, 64, format_, tearing_))) {
        chain_width_ = 64;
        chain_height_ = 64;
        chain_format_ = format_;
        CollectPresents(4);
        collecting_since_ = std::chrono::steady_clock::now();
        return false;
      }
    }
    FreeResources();
    return true;
  }

  // The same at once, without the presents that let Streamline free its copies: Streamline stops, or its device or window
  // is gone.
  void FreeResources() {
    FreeFeature();
    CloseChain();
  }

  // The window and swap chain gone, Streamline stopped after a GPU reset (its resources first: not freed, it keeps a removed
  // device, and no new one can be made: MakeOwnDevice). Not at the helper's quit (main.cpp, R-864): the process's end frees all.
  void Shutdown() {
    FreeResources();
    streamline_queue_.Reset();
    streamline_device_.Reset();
    if (initialized_) {
      shutdown_();
    }
    initialized_ = false;
  }

  const std::string& Status() const { return status_; }
  // Refused, and what the player can do about it (empty: nothing, or not refused).
  [[nodiscard]] const std::string& PlayerCan() const { return player_can_; }
  // Shared::fg_presented: the frames it last presented per rendered frame, the most the GPU and driver take, V-Sync, Auto.
  [[nodiscard]] uint32_t Presented() const {
    return presented_ | (std::min(max_frames_, 255u) << 8) | (synced_ ? 1u << 16 : 0u) | (auto_ ? 1u << 17 : 0u);
  }
  // It gave up on this device or driver (its chain could not be made, ...).
  [[nodiscard]] bool Failed() const { return failed_; }
  // Initialize starts nothing any more: Streamline and its device made (it can be lost since: Lost), or refused for good.
  [[nodiscard]] bool Settled() const { return device_ != nullptr || failed_; }
  // A GPU reset removed its device (the helper starts Streamline again on a new one).
  [[nodiscard]] HRESULT RemovedReason() const { return device_ ? device_->GetDeviceRemovedReason() : S_OK; }
  [[nodiscard]] bool Lost() const { return FAILED(RemovedReason()); }

 private:
  struct Slot {
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    uint64_t done = 0;
  };

  inline static const sl::ViewportHandle VIEWPORT = {0u};
  static constexpr DWORD FENCE_TIMEOUT = 10'000;
  static constexpr UINT BUFFER_COUNT = 3;
  static constexpr uint32_t FAILED_PRESENTS_LIMIT = 60;
  static constexpr uint32_t UNKNOWN_PRESET = UINT32_MAX;
  // Test switch: as on an RTX 40, whose DLSS-G has no Dynamic (tw_fg_small_forms).
  inline static const bool TEST_NO_DYNAMIC = internal::SwitchOn(L"RENODX_TW_TEST_FG_NO_DYNAMIC");
  // Test switch: every Present fails (fg_bridge_test: Auto moves on).
  inline static const bool TEST_PRESENT_FAILS = GetEnvironmentVariableW(L"RENODX_TW_TEST_FG_PRESENT_FAILS", nullptr, 0) != 0;

  // Test switch RENODX_TW_TEST_FG_ORDER=1 (tw_fg_order): a log line for each of Present's presents, with what was done since the
  // last line, in order: read=<the fence's value of the state> (none, failed), wait=<value> (the copy queue), cpu-wait=<value>,
  // idle (both queues waited for), tags=<count>:motion:ui (-shared: the add-on's, copied by Streamline; -copied: ours, copied),
  // no-tags, execute, signal, present=<1: it generates>; and, with RENODX_TW_D3D12_DEBUG, its device's errors and warnings.
  inline static const bool TEST_ORDER = internal::SwitchOn(L"RENODX_TW_TEST_FG_ORDER");
  template <typename... Values>
  void LogOrder(std::format_string<Values...> step, Values&&... values) {
    if (TEST_ORDER) {
      order_ += std::format(step, std::forward<Values>(values)...);
    }
  }

  // Test switch RENODX_TW_TEST_FG_STATE_ERROR "n m [n m ...]": DLSS-G's state reads an error from present n on, for m
  // presents.
  static bool TestStateError(uint64_t present) {
    static const std::vector<uint64_t> spans = [] {
      std::wstring text(256, L'\0');
      text.resize(GetEnvironmentVariableW(L"RENODX_TW_TEST_FG_STATE_ERROR", text.data(), static_cast<DWORD>(text.size())));
      std::vector<uint64_t> values;
      std::wistringstream stream(text);
      for (uint64_t value = 0; stream >> value;) values.push_back(value);
      return values;
    }();
    for (size_t index = 0; index + 1 < spans.size(); index += 2) {
      if (present >= spans[index] && present - spans[index] < spans[index + 1]) return true;
    }
    return false;
  }

  bool Fail(const std::string& status) {
    failed_ = true;
    status_ = "Frame generation: " + status;
    // The game's own image shows, not the window's last frame.
    window_.Hide();
    return false;
  }

  template <typename Function>
  bool Resolve(Function** function, const char* name) {
    *function = reinterpret_cast<Function*>(GetProcAddress(module_, name));
    return *function != nullptr;
  }

  template <typename Function>
  bool Resolve(sl::Feature feature, Function** function, const char* name) {
    void* address = nullptr;
    if (feature_function_(feature, name, address) != sl::Result::eOk || address == nullptr) return false;
    *function = reinterpret_cast<Function*>(address);
    return true;
  }

  // Tests only (RENODX_TW_CONTROL_DEFINES): TEST_FG_LOG_SIMULATION writes the simulation's two marks into the log.
  void Marker(sl::PCLMarker marker, sl::FrameToken* token) {
#if defined(TEST_FG_LOG_SIMULATION)
    if (token != nullptr && (marker == sl::PCLMarker::eSimulationStart || marker == sl::PCLMarker::eSimulationEnd)) {
      reshade::log::message(reshade::log::level::info,
                            std::format("Simulation {} {}", (marker == sl::PCLMarker::eSimulationStart ? "start" : "end"), static_cast<uint32_t>(*token)).c_str());
    }
#endif
    if (token != nullptr) set_marker_(marker, *token);
  }

  // The copy queue's fence `value` signalled (the game never waits for nothing).
  void SignalOnly(uint64_t value) {
    if (!fence_ || !copy_queue_) return;
    copy_queue_->Wait(fence_.Get(), value);
    copy_queue_->Signal(fence_.Get(), value + 1);
  }

  // DLSS-G makes frames at the presents from the last options on.
  [[nodiscard]] bool Generated() const { return applied_generated_ != 0 && applied_generated_ != UINT32_MAX; }

  // DLSS-G's state (state_), read at most once between two presents: its frame count starts anew at each read [NV:
  // ProgrammingGuideDLSS_G.md 13.0 :789-798]. False: the read failed, which stops generation until Rearm.
  bool ReadState() {
    if (!state_read_) {
      state_ = {};
      state_read_ = get_state_(VIEWPORT, state_, nullptr);
      // Test switch RENODX_TW_TEST_FG_READ_FAILS=<n>: the n-th read while it generates fails (tw_fg_order).
      static const long test_fails_at = TestCallAt(L"RENODX_TW_TEST_FG_READ_FAILS");
      static long test_reads = 0;
      if (Generated() && ++test_reads == test_fails_at) {
        state_read_ = sl::Result::eErrorInvalidState;
      }
      if (*state_read_ != sl::Result::eOk) {
        LogOrder(" read=failed");
        presented_ = 0;
        if (Generated()) {
          stopped_ = std::format("its state failed ({})", sl::getResultAsStr(*state_read_));
          status_ = StoppedStatus();
        }
      } else if (state_.inputsProcessingCompletionFence == nullptr) {
        LogOrder(" read=none");
      } else {
        LogOrder(" read={}", state_.lastPresentInputsProcessingCompletionFenceValue);
      }
    }
    return *state_read_ == sl::Result::eOk;
  }

  // The last present's DLSS-G has read its inputs: before the motion's copy and the UI layer go, or it is turned off [NV:
  // ProgrammingGuideDLSS_G.md 15.1 :893-903].
  void WaitForInputs() {
    if (!Generated() || Lost() || !ReadState() || state_.inputsProcessingCompletionFence == nullptr) return;
    LogOrder(" cpu-wait={}", state_.lastPresentInputsProcessingCompletionFenceValue);
    WaitForGpuBeforeRelease(static_cast<ID3D12Fence*>(state_.inputsProcessingCompletionFence), event_,
                            state_.lastPresentInputsProcessingCompletionFenceValue, FENCE_TIMEOUT, "frame generation's inputs (DLSS)");
  }

  // The frame of `token` has no inputs [NV: ProgrammingGuideDLSS_G.md 5.2 :351]. Tags count for their own frame number; Streamline
  // lets its references to an older frame's eValidUntilPresent ones go two presents later (resourceTaggingForFrame.cpp:362-378).
  void TagNothing(const sl::FrameToken& token) {
    const std::array<sl::ResourceTag, 5> tags = {
        sl::ResourceTag(nullptr, sl::kBufferTypeDepth, sl::ResourceLifecycle::eOnlyValidNow),
        sl::ResourceTag(nullptr, sl::kBufferTypeMotionVectors, sl::ResourceLifecycle::eOnlyValidNow),
        sl::ResourceTag(nullptr, sl::kBufferTypeHUDLessColor, sl::ResourceLifecycle::eOnlyValidNow),
        sl::ResourceTag(nullptr, sl::kBufferTypeUIAlpha, sl::ResourceLifecycle::eOnlyValidNow),
        sl::ResourceTag(nullptr, sl::kBufferTypeBidirectionalDistortionField, sl::ResourceLifecycle::eOnlyValidNow),
    };
    Report(set_tags_(token, VIEWPORT, tags.data(), static_cast<uint32_t>(tags.size()), nullptr), "its empty inputs");
    tagged_ = false;
    LogOrder(" no-tags");
  }

  HRESULT PresentChain(UINT interval) {
    state_read_.reset();
    LogOrder(" present={}", (Generated() ? 1 : 0));
    return chain_->Present(interval, (interval == 0 && tearing_ != 0 ? DXGI_PRESENT_ALLOW_TEARING : 0));
  }

  // Generation stopped, DLSS-G's resources freed and the motion's copies with them. Reflex off behind it: its boost and its
  // frame rate limit stay on Streamline's device, without its sleep the limit paces presents (ReleaseIdle's) [NV:
  // ProgrammingGuideReflex.md 4.0 :171; nvapi.h:18331-18340], and XeLL takes no other latency reduction beside it [Intel:
  // xell_developer_guide_english.md :135]. The next present with it on sets it again.
  void FreeFeature() {
    StopGenerating();
    motion_xy_.Release();
    own_motion_xy_.Release();
    if (free_resources_ != nullptr) free_resources_(sl::kFeatureDLSS_G, VIEWPORT);
#if !defined(CONTROL_FG_SWITCH_FORGETS)
    if (set_reflex_ != nullptr && !Lost()) {
      set_reflex_(sl::ReflexOptions{});
      reflex_off_ = true;
    }
#endif
  }

  // The swap chain and its window gone (the GPU done with them).
  void CloseChain() {
    collecting_since_.reset();
    chain_.Reset();
    // The ping's thread ends with the window: not posted to its id meanwhile (Windows reuses ids).
    if (set_pcl_options_ != nullptr) {
      set_pcl_options_(sl::PCLOptions{});
    }
    window_.Close();
  }

  // `count` presents of the hidden window, each a frame of its own, for what Streamline does in a present (ReleaseIdle): the
  // inputs' copies are let go two frames behind the PRESENT_START marker's, up to the first missing number (sl.common
  // resourceTaggingForFrame.cpp:343-378), so the numbers follow the last present's and the add-on's go on behind them
  // (index_shift_). The first says its own frame has no inputs (TagNothing). One is StopGenerating's. Four in step 1: what
  // Streamline destroys waits three frames [NV: sl.chi compute.h:660, generic.cpp:906-960]. Five in step 2: one lets the
  // inputs' copies go, four for what it destroys in turn.
  // Tests only (RENODX_TW_CONTROL_DEFINES): CONTROL_FG_RELEASE_NO_PRESENTS none of ReleaseIdle's, CONTROL_FG_RELEASE_NO_MARKERS
  // none of their markers.
  void CollectPresents(uint32_t count) {
#if defined(CONTROL_FG_RELEASE_NO_PRESENTS)
    if (count != 1) return;
#endif
    for (uint32_t present = 0; present < count; ++present) {
      ++index_shift_;
      uint32_t frame_index = ++last_index_;
      sl::FrameToken* token = nullptr;
      frame_token_(token, &frame_index);
      if (present == 0 && token != nullptr) {
        TagNothing(*token);
      }
#if defined(CONTROL_FG_RELEASE_NO_MARKERS)
      token = nullptr;
#endif
      Marker(sl::PCLMarker::ePresentStart, token);
      chain_->GetCurrentBackBufferIndex();
      PresentChain(0);
      Marker(sl::PCLMarker::ePresentEnd, token);
    }
  }

  // Generation off before the window, the buffers or its resources go, by a Present of the live swap chain (the options
  // take effect with the next one) [NV: ProgrammingGuideDLSS_G.md 6.0 :487-488, 12.0 :756 (Present can deadlock
  // otherwise), 17.0 :954], a frame of its own without inputs, and the GPU done with it. Its window gone or its device removed:
  // no Present can apply it.
  void StopGenerating() {
    const bool was_off = applied_generated_ == 0;
    WaitForInputs();
    SetGeneration(sl::DLSSGMode::eOff, 0, false, false);
    if (!was_off && chain_ && IsWindow(window_.window) && !Lost()) {
      CollectPresents(1);
    }
    presents_after_resize_ = 2;
    WaitIdle();
  }

  // The swap chain's buffers are smaller than DLSS-G takes: off [NV: ProgrammingGuideDLSS_G.md 17.0 :957].
  [[nodiscard]] bool TooSmall() const { return std::min(chain_width_, chain_height_) < least_side_; }

  // Generation stopped by an error may run again: the player changed a setting (off included), or other buffers.
  void Rearm() { stopped_.clear(); }

  void WaitIdle() {
    if (!present_queue_ || !own_fence_) return;
    const uint64_t copied = ++own_value_;
    copy_queue_->Signal(own_fence_.Get(), copied);
    present_queue_->Wait(own_fence_.Get(), copied);
    const uint64_t presented = ++own_value_;
    present_queue_->Signal(own_fence_.Get(), presented);
    WaitForGpuBeforeRelease(own_fence_.Get(), event_, presented, FENCE_TIMEOUT, "frame generation (DLSS)");
  }

  // Frame generation's mode and `generated` frames per rendered frame (Dynamic: at most), with the HUD-less image
  // or not, the UI layer recomposed or not (kept while off: no new allocation for each menu).
  void SetGeneration(sl::DLSSGMode mode, uint32_t generated, bool hudless, bool ui) {
    if (mode == sl::DLSSGMode::eOff) {
      generated = 0;
      hudless = false;
      ui = applied_ui_;
    }
    const bool dynamic = mode == sl::DLSSGMode::eDynamic;
    // Dynamic's target is the player's limit, else (0) the display's refresh rate [NV: ProgrammingGuideDLSS_G.md 6.3]. While
    // it generates, Reflex's limit counts the frames shown (measured: at 60, 10 rendered at 6x), so toward a refresh rate
    // that the limit never lets it reach Dynamic stays at its most. A limit above the refresh rate is no target: that rate is
    // NVIDIA's highest and its default [NV: RTX UI Developer Guidelines, "Target Frame Rate"]. Tests only
    // (RENODX_TW_CONTROL_DEFINES): CONTROL_FG_DYNAMIC_NO_TARGET, CONTROL_FG_DYNAMIC_PAST_REFRESH.
#if defined(CONTROL_FG_DYNAMIC_NO_TARGET)
    const bool aims_at_limit = false;
#elif defined(CONTROL_FG_DYNAMIC_PAST_REFRESH)
    const bool aims_at_limit = dynamic;
#else
    const bool aims_at_limit = dynamic && (refresh_rate_ == 0 || frame_limit_ <= refresh_rate_);
#endif
    const uint32_t target = (aims_at_limit ? frame_limit_ : 0u);
    if (!set_options_
        || (generated == applied_generated_ && hudless == applied_hudless_ && mode == applied_mode_ && ui == applied_ui_
            && target == applied_target_)) {
      return;
    }
    sl::DLSSGOptions options = {};
    options.mode = mode;
    options.numFramesToGenerate = std::max(generated, 1u);
    options.flags = sl::DLSSGFlags::eRetainResourcesWhenOff;
    options.hudLessBufferFormat = (hudless ? static_cast<uint32_t>(format_) : 0u);
    options.enableUserInterfaceRecomposition = (ui ? sl::Boolean::eTrue : sl::Boolean::eFalse);
    options.dynamicTargetFrameRate = static_cast<float>(target);
    // Each error of the presents on DLSS-G's own thread, which must not wait: stored here, said by UpdateStatus [NV:
    // ProgrammingGuideDLSS_G.md 6.7 :617-656; dx12_forest_ray_tracing upscale_streamline.cpp:289-303, :993]. Present's own answer is
    // only the last one known.
    options.onErrorCallback = [](const sl::APIError& error) {
      if (FAILED(error.hres)) {
        present_error_.store(error.hres, std::memory_order_relaxed);
      }
    };
    const sl::Result set = set_options_(VIEWPORT, options);
    Report(set, "its options");
    // An Off that failed leaves it running as it was: not applied, so the next present still waits for its inputs
    // (Generated) and sends it again.
    if (generated == 0 && set != sl::Result::eOk) return;
    applied_generated_ = generated;
    applied_hudless_ = hudless;
    applied_mode_ = mode;
    applied_ui_ = ui;
    applied_target_ = target;
  }

#if __has_include(<nvapi.h>)
  // NVIDIA's frame generation preset in the driver profile of this exe, which DLSS-G reads there when it starts (1-3 A-C; 0
  // the driver's own, the key removed) [OFFICIAL: Streamline\external\nvapi\NvApiDriverSettings.h:84 "Override DLSS-FG
  // preset", :214, :770-774; Streamline 2.14.16 has no DLSS-G preset field: its plug-in knows "DLSSG.LiteCandidateBlendingEnabled",
  // sl_dlss_g.h:72-122 does not, and RTX Remix sets it on a feature it makes itself, rtx_ngx_wrapper.cpp:981]. A, B and C as nvngx_dlssg 310.9 applies them:
  // A plain, B the HUD recomposed, C "FG Lite" candidate blending. PresetWriter's HELD (the profile had it), SAVED or
  // FAILED_SAVE (NVAPI or the driver refused).
  static int SavePreset(uint32_t preset) {
    constexpr NvU32 RENDER_PRESET = NGX_DLSS_FG_OVERRIDE_RENDER_PRESET_SELECTION_ID;
    static_assert(NGX_DLSS_FG_OVERRIDE_RENDER_PRESET_SELECTION_RENDER_PRESET_A == 1
                      && NGX_DLSS_FG_OVERRIDE_RENDER_PRESET_SELECTION_RENDER_PRESET_C == 3,
                  "Shared::fg_preset's numbers are the driver setting's");
    const auto unicode = [](const std::wstring& text, NvAPI_UnicodeString* out) {
      const size_t length = std::min(text.size(), static_cast<size_t>(NVAPI_UNICODE_STRING_MAX - 1));
      for (size_t index = 0; index < length; ++index) (*out)[index] = static_cast<NvU16>(text[index]);
      (*out)[length] = 0;
    };
    if (NvAPI_Initialize() != NVAPI_OK) return PresetWriter::FAILED_SAVE;
    NvDRSSessionHandle session = nullptr;
    if (NvAPI_DRS_CreateSession(&session) != NVAPI_OK) return PresetWriter::FAILED_SAVE;
    int saved = PresetWriter::FAILED_SAVE;
    if (NvAPI_DRS_LoadSettings(session) == NVAPI_OK) {
      std::wstring path(MAX_PATH, L'\0');
      path.resize(GetModuleFileNameW(nullptr, path.data(), MAX_PATH));
      const std::wstring exe = path.substr(path.find_last_of(L"\\/") + 1);
      auto application = std::make_unique<NVDRS_APPLICATION>();
      application->version = NVDRS_APPLICATION_VER;
      NvAPI_UnicodeString exe_name = {};
      unicode(exe, &exe_name);
      NvDRSProfileHandle profile = nullptr;
      if (NvAPI_DRS_FindApplicationByName(session, exe_name, &profile, application.get()) != NVAPI_OK) {
        profile = nullptr;
        // A profile of its own for this exe, only to hold a preset.
        if (preset != 0) {
          auto profile_info = std::make_unique<NVDRS_PROFILE>();
          profile_info->version = NVDRS_PROFILE_VER;
          unicode(L"RenoDX Total War DLSS helper", &profile_info->profileName);
          if (NvAPI_DRS_CreateProfile(session, profile_info.get(), &profile) != NVAPI_OK
              && NvAPI_DRS_FindProfileByName(session, profile_info->profileName, &profile) != NVAPI_OK) {
            profile = nullptr;
          }
          auto created = std::make_unique<NVDRS_APPLICATION>();
          created->version = NVDRS_APPLICATION_VER;
          unicode(exe, &created->appName);
          if (profile != nullptr && NvAPI_DRS_CreateApplication(session, profile, created.get()) != NVAPI_OK) profile = nullptr;
        }
      }
      if (profile == nullptr) {
        saved = (preset == 0 ? PresetWriter::HELD : PresetWriter::FAILED_SAVE);
      } else {
        auto setting = std::make_unique<NVDRS_SETTING>();
        setting->version = NVDRS_SETTING_VER;
        const bool held = NvAPI_DRS_GetSetting(session, profile, RENDER_PRESET, setting.get()) == NVAPI_OK
                          && setting->settingLocation == NVDRS_CURRENT_PROFILE_LOCATION;
        if (preset == 0 ? !held : (held && setting->u32CurrentValue == preset)) {
          saved = PresetWriter::HELD;
        } else {
          NvAPI_Status status = NVAPI_OK;
          if (preset == 0) {
            status = NvAPI_DRS_DeleteProfileSetting(session, profile, RENDER_PRESET);
          } else {
            *setting = {};
            setting->version = NVDRS_SETTING_VER;
            setting->settingId = RENDER_PRESET;
            setting->settingType = NVDRS_DWORD_TYPE;
            setting->u32CurrentValue = preset;
            status = NvAPI_DRS_SetSetting(session, profile, setting.get());
          }
          saved = (status == NVAPI_OK && NvAPI_DRS_SaveSettings(session) == NVAPI_OK) ? PresetWriter::SAVED : PresetWriter::FAILED_SAVE;
        }
      }
    }
    NvAPI_DRS_DestroySession(session);
    return saved;
  }
#else
  static int SavePreset(uint32_t preset) { return preset == 0 ? PresetWriter::HELD : PresetWriter::FAILED_SAVE; }
#endif

  // The window over the game's client area, with its swap chain at the frame's size and format. False: no window or swap
  // chain.
  bool PrepareWindow(HWND game_window, bool sdr) {
    if (window_.Stale(game_window)) {
      if (chain_) {
        StopGenerating();
        chain_.Reset();
      }
      window_.Close();
      if (!window_.Make(game_window)) return Fail("its window over the game's could not be made");
      // [OFFICIAL: Streamline sl.pcl pclstats.h PCLStatsPingThreadProc: without an id thread the ping goes only to a
      // foreground window of this process; the game's window is another process's, so no ping came. The thread is
      // overwritable: each new window's; every slReflexSetOptions passes its idThread on too (sl.reflex reflexEntry.cpp
      // slSetData), so Present's Reflex options carry it.]
      sl::PCLOptions pcl = {};
      pcl.idThread = GetThreadId(window_.thread.native_handle());
      if (const sl::Result set = set_pcl_options_(pcl); set != sl::Result::eOk) {
        reshade::log::message(reshade::log::level::warning,
                              std::format("Frame generation: PC Latency's ping failed ({}).", sl::getResultAsStr(set)).c_str());
      }
    }
    const bool same_buffers = chain_ && chain_width_ == width_ && chain_height_ == height_ && chain_format_ == format_;
    const std::array<int, 2> client = window_.ClientSize();
    if (chain_ && (!same_buffers || !window_.Fits(client))) {
      StopGenerating();
    }
    window_.Fit(client);
    // SDR and HDR can use the same R10 format. Apply both directions even when
    // dimensions are unchanged or Close/Open retained the existing swap chain. A refusal is not a failure (the result
    // went unchecked before be4ac169 and generation ran on): logged once, asked again at the next change.
    const auto set_color_space = [&] {
      chain_sdr_ = sdr;
      const auto color_space = (format_ == DXGI_FORMAT_R10G10B10A2_UNORM && !sdr
                                    ? DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020
                                    : DXGI_COLOR_SPACE_RGB_FULL_G22_NONE_P709);
      if (const HRESULT applied = chain_->SetColorSpace1(color_space); FAILED(applied) && !std::exchange(color_space_refused_, true)) {
        reshade::log::message(reshade::log::level::warning,
                              std::format("Frame generation: its swap chain did not take the output color space {} (0x{:08X}); "
                                          "the colors can be off.",
                                          static_cast<int>(color_space), static_cast<uint32_t>(applied))
                                  .c_str());
      }
    };
    if (same_buffers) {
      if (chain_sdr_ != sdr) {
        // Off first, as before a size change: Present is asynchronous with DLSS-G on [NV: ProgrammingGuideDLSS_G.md 13.0],
        // so frames of the old output can still wait to be shown.
        StopGenerating();
        set_color_space();
      }
      return true;
    }
    Rearm();
    if (chain_) {
      // Their count given: Streamline must see no zeros (the device was removed in the other games' module).
      const HRESULT resized = chain_->ResizeBuffers(BUFFER_COUNT, width_, height_, format_, tearing_);
      if (SUCCEEDED(resized)) {
        chain_width_ = width_;
        chain_height_ = height_;
        chain_format_ = format_;
        set_color_space();
        return true;
      }
      chain_.Reset();
    }
    ComPtr<IDXGIFactory5> factory;
    if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(factory.GetAddressOf())))) return Fail("no DXGI factory");
    BOOL tearing = FALSE;
    if (SUCCEEDED(factory->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearing, sizeof(tearing))) && tearing) {
      tearing_ = DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING;
    }
    void* upgraded = factory.Get();
    if (upgrade_(&upgraded) != sl::Result::eOk) return Fail("Streamline did not take the DXGI factory");
    if (upgraded == factory.Get()) factory->AddRef();
    ComPtr<IDXGIFactory2> streamline_factory;
    streamline_factory.Attach(static_cast<IDXGIFactory2*>(upgraded));
    const DXGI_SWAP_CHAIN_DESC1 desc = {
        .Width = width_,
        .Height = height_,
        .Format = format_,
        .SampleDesc = {.Count = 1},
        .BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT,
        .BufferCount = BUFFER_COUNT,
        .Scaling = DXGI_SCALING_STRETCH,
        .SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD,
        .AlphaMode = DXGI_ALPHA_MODE_IGNORE,
        .Flags = tearing_,
    };
    ComPtr<IDXGISwapChain1> created;
    if (FAILED(streamline_factory->CreateSwapChainForHwnd(streamline_queue_.Get(), window_.window, &desc, nullptr, nullptr, created.GetAddressOf()))
        || FAILED(created.As(&chain_))) {
      return Fail("its swap chain could not be made");
    }
    set_color_space();
    chain_width_ = width_;
    chain_height_ = height_;
    chain_format_ = format_;
    return true;
  }

  // A failed call of DLSS-G's, for the next UpdateStatus.
  void Report(sl::Result result, const char* what) {
    if (result != sl::Result::eOk) failure_ = std::format("{} failed ({})", what, sl::getResultAsStr(result));
  }

  // The camera as Streamline takes it (row vectors, without the jitter; standard depth, 0 near).
  void SetConstants(const dlaa_bridge::Shared& shared, sl::FrameToken& token) {
    const auto to_matrix = [](const float* values) {
      sl::float4x4 result;
      for (int row = 0; row < 4; ++row) {
        result[row] = sl::float4(values[row * 4], values[(row * 4) + 1], values[(row * 4) + 2], values[(row * 4) + 3]);
      }
      return result;
    };
    const float* projection = shared.fg_view_to_clip;
    constexpr std::array<float, 16> IDENTITY = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f};
    sl::Constants constants = {};
    constants.cameraViewToClip = to_matrix(projection);
    constants.clipToCameraView = to_matrix(InverseMatrix(projection).data());
    constants.clipToLensClip = to_matrix(IDENTITY.data());
    const ClipMotion clip_motion = MotionBetweenClips(shared.fg_view_projection, shared.fg_previous_view_projection,
                                                     std::span<const float, 3>(shared.fg_camera, 3));
    constants.clipToPrevClip = to_matrix(clip_motion.to_previous.data());
    constants.prevClipToClip = to_matrix(clip_motion.from_previous.data());
    constants.jitterOffset = sl::float2(shared.jitter_x, shared.jitter_y);
    constants.mvecScale = sl::float2(1.f / static_cast<float>(shared.width), 1.f / static_cast<float>(shared.height));
    constants.cameraPinholeOffset = sl::float2(0.f, 0.f);
    const float* camera = shared.fg_camera;
    // [NV: Streamline sl_consts.h:207, "camera position in world space"] (0 past an older addon's block).
    constants.cameraPos = sl::float3(camera[0] + shared.fg_world[0], camera[1] + shared.fg_world[1], camera[2] + shared.fg_world[2]);
    constants.cameraRight = sl::float3(camera[3], camera[4], camera[5]);
    constants.cameraUp = sl::float3(camera[6], camera[7], camera[8]);
    constants.cameraFwd = sl::float3(camera[9], camera[10], camera[11]);
    constants.cameraNear = shared.fg_near;
    constants.cameraFar = shared.fg_far;
    constants.cameraFOV = 2.f * std::atan(1.f / projection[5]);
    constants.cameraAspectRatio = projection[5] / projection[0];
    constants.depthInverted = sl::Boolean::eFalse;
    constants.cameraMotionIncluded = sl::Boolean::eTrue;
    constants.motionVectors3D = sl::Boolean::eFalse;
    constants.reset = ((std::exchange(after_hidden_, false) || shared.reset != 0) ? sl::Boolean::eTrue : sl::Boolean::eFalse);
    constants.motionVectorsJittered = sl::Boolean::eFalse;
    Report(set_constants_(constants, token, VIEWPORT), "its camera");
  }

  [[nodiscard]] std::string StoppedStatus() const {
    return "Frame generation: stopped (" + stopped_ + "); changing one of its settings starts it again";
  }

  // What DLSS-G says of the presents so far, before this one's options: at each present while it generates [NV:
  // ProgrammingGuideDLSS_G.md 13.0 :781-798 "after each present"; an error left on shows the pink overlay, 14.3 :876],
  // until its limits are known, after a failed call, else every 30. An error while it generates stops it until Rearm [NV:
  // ibid. 14.3 :864 "Turn off DLSS-G", 17.0 :957], though it can read as fine again once off. The status line changes
  // every 30 presents alone (the addon logs each change).
  void UpdateStatus(bool inputs, bool hudless) {
    if (const HRESULT error = present_error_.exchange(S_OK, std::memory_order_relaxed); error != S_OK && std::exchange(said_present_error_, error) != error) {
      reshade::log::message(reshade::log::level::warning,
                            std::format("[TW DLAA helper] Frame generation: a present on DLSS-G's thread failed (0x{:08X}).", static_cast<uint32_t>(error)).c_str());
    }
    const std::string failure = std::exchange(failure_, {});
    const uint64_t present = presents_++;
    const bool said = present % 30 == 0 || max_frames_ == 0 || !failure.empty();
    const bool generated = Generated();
    if (!said && !generated) return;
    if (said) {
      // Of the display the window is on, as Dynamic's own default takes it [NV: ProgrammingGuideDLSS_G.md 6.3 "Auto-Detect"];
      // moved to another one: known 30 presents later. 0 and 1 name no rate [Microsoft: DEVMODEW, dmDisplayFrequency].
      MONITORINFOEXW display = {};
      display.cbSize = sizeof(display);
      DEVMODEW mode = {};
      mode.dmSize = sizeof(mode);
      const bool known = GetMonitorInfoW(MonitorFromWindow(window_.window, MONITOR_DEFAULTTONEAREST), &display) != FALSE
                         && EnumDisplaySettingsW(display.szDevice, ENUM_CURRENT_SETTINGS, &mode) != FALSE && mode.dmDisplayFrequency > 1;
      refresh_rate_ = (known ? mode.dmDisplayFrequency : 0u);
    }
    if (!ReadState()) return;
    sl::DLSSGState state = state_;
    if (TestStateError(present)) state.status = sl::DLSSGStatus::eFailReflexNotDetectedAtRuntime;
    if (state.numFramesToGenerateMax != 0) max_frames_ = state.numFramesToGenerateMax + 1;
    least_side_ = state.minWidthOrHeight;
    dynamic_supported_ = state.bIsDynamicMFGSupported == sl::Boolean::eTrue && !TEST_NO_DYNAMIC;
    vsync_supported_ = state.bIsVsyncSupportAvailable == sl::Boolean::eTrue;
    std::string reasons;
    const auto add = [&](sl::DLSSGStatus flag, const char* reason) {
      if (!(state.status & flag)) return;
      reasons += (reasons.empty() ? "" : "; ");
      reasons += reason;
    };
    add(sl::DLSSGStatus::eFailResolutionTooLow, "the resolution is too low");
    add(sl::DLSSGStatus::eFailReflexNotDetectedAtRuntime, "Reflex is not detected");
    add(sl::DLSSGStatus::eFailHDRFormatNotSupported, "the HDR format is not supported");
    add(sl::DLSSGStatus::eFailCommonConstantsInvalid, "the camera constants are invalid");
    add(sl::DLSSGStatus::eFailGetCurrentBackBufferIndexNotCalled, "the back buffer index is not queried");
    std::string error = failure;
    if (error.empty() && state.status != sl::DLSSGStatus::eOk) {
      error = (reasons.empty() ? std::format("status {:#x}", static_cast<uint32_t>(state.status)) : reasons);
    }
    const bool stops = stopped_.empty() && generated && !error.empty();
    if (stops) stopped_ = error;
    if (!said && !stops) return;
    presented_ = ((generated && error.empty() && inputs) ? std::min(state.numFramesActuallyPresented, 255u) : 0u);
    // With V-Sync DLSS-G ignores the target [NV: ProgrammingGuideDLSS_G.md 6.3].
    const std::string dynamic = ((applied_target_ != 0 && !synced_) ? std::format("Dynamic to {} fps", applied_target_) : std::string("Dynamic"));
    // The preset DLSS-G runs with, where Initialize did not ask for it: the first one asked for, if the profile had it already.
    const int preset_result = preset_writer_.Result();
    if (!running_preset_ && preset_ != UINT32_MAX && preset_result != PresetWriter::PENDING) {
      running_preset_ = (preset_result == PresetWriter::HELD ? preset_ : UNKNOWN_PRESET);
    }
    if (!stopped_.empty()) {
      status_ = StoppedStatus();
    } else if (TooSmall()) {
      status_ = std::format("Frame generation: off (the picture is smaller than its {} pixels a side)", least_side_);
    } else if (!error.empty()) {
      status_ = "Frame generation: not generating (" + error + ")";
    } else if (!inputs) {
      status_ = "Frame generation: paused (no upscaled picture on this frame, or the game's menu is open)";
    } else if (applied_generated_ != 0 && state.numFramesActuallyPresented < 2) {
      if (applied_mode_ == sl::DLSSGMode::eDynamic) {
        status_ = "Frame generation: " + dynamic + ", no generated frames at the moment";
      } else if (applied_mode_ == sl::DLSSGMode::eAuto) {
        status_ = "Frame generation: Auto, no generated frames at the moment (the game is faster without them)";
      } else {
        status_ = "Frame generation: on, no generated frames presented yet";
      }
    } else {
      std::string preset;
      if (preset_result == PresetWriter::PENDING) {
        preset = " (saving preset)";
      } else if (preset_result == PresetWriter::FAILED_SAVE) {
        preset = " (preset not saved: the NVIDIA driver profile could not be written)";
      } else if (running_preset_ && preset_ != running_preset_) {
        preset = " (the preset applies after restarting the game)";
      } else if (preset_ >= 1 && preset_ <= 3) {
        preset = std::format(" (preset {})", "ABC"[preset_ - 1]);
      }
      const char* debug_view = "";
      if (debug_ == 1) {
        debug_view = ", debug view: the HUD-less image";
      } else if (debug_ == 2) {
        debug_view = ", debug view: the UI layer in magenta";
      }
      // A and C turn it off inside DLSS-G [NV: the text in sl.dlss_g.dll, "FG Lite (candidate blending) and UI Recomposition cannot
      // both be enabled"; nvngx_dlssg.dll "Applying settings for render preset"].
      const char* recomposed = "";
      if (applied_ui_ && running_preset_ != 1u && running_preset_ != 3u) {
        recomposed = (layered_ ? ", HUD recomposed by its own opacity" : ", HUD recomposed");
      }
      std::string mode;
      if (applied_mode_ == sl::DLSSGMode::eDynamic) {
        mode = dynamic + ", ";
      } else if (applied_mode_ == sl::DLSSGMode::eAuto) {
        mode = "Auto, ";
      }
      status_ = std::format("Frame generation: {}{} frames presented per rendered frame{}{}{}{}", mode,
                            state.numFramesActuallyPresented, (hudless ? "" : " (no HUD-less image: the UI can warp)"),
                            recomposed, preset, debug_view);
    }
  }

  HMODULE module_ = nullptr;
  PFun_slInit* init_ = nullptr;
  PFun_slShutdown* shutdown_ = nullptr;
  PFun_slIsFeatureSupported* is_supported_ = nullptr;
  PFun_slSetD3DDevice* set_device_ = nullptr;
  PFun_slUpgradeInterface* upgrade_ = nullptr;
  PFun_slGetNativeInterface* native_ = nullptr;
  PFun_slGetFeatureFunction* feature_function_ = nullptr;
  PFun_slGetNewFrameToken* frame_token_ = nullptr;
  PFun_slSetTagForFrame* set_tags_ = nullptr;
  PFun_slSetConstants* set_constants_ = nullptr;
  PFun_slFreeResources* free_resources_ = nullptr;
  PFun_slGetFeatureRequirements* get_requirements_ = nullptr;
  PFun_slDLSSGSetOptions* set_options_ = nullptr;
  PFun_slDLSSGGetState* get_state_ = nullptr;
  PFun_slReflexSetOptions* set_reflex_ = nullptr;
  PFun_slReflexSleep* sleep_ = nullptr;
  PFun_slReflexGetState* get_reflex_state_ = nullptr;
  PFun_slPCLSetMarker* set_marker_ = nullptr;
  PFun_slPCLGetState* get_pcl_state_ = nullptr;
  PFun_slPCLSetOptions* set_pcl_options_ = nullptr;
  bool initialized_ = false;
  bool failed_ = false;
  uint32_t failed_presents_ = 0;  // in a row
  std::string status_ = "Frame generation not started";
  std::string player_can_;

  ComPtr<ID3D12Device> device_;
  ComPtr<ID3D12Device> streamline_device_;
  ComPtr<ID3D12CommandQueue> streamline_queue_;
  ComPtr<ID3D12CommandQueue> present_queue_;
  ComPtr<ID3D12CommandQueue> copy_queue_;
  ComPtr<ID3D12Fence> own_fence_;
  uint64_t own_value_ = 0;
  std::array<Slot, 3> slots_;
  size_t next_slot_ = 0;
  HANDLE event_ = nullptr;

  // The addon's objects and bridge version.
  ComPtr<ID3D12Resource> frame_;
  ComPtr<ID3D12Resource> hudless_;
  ComPtr<ID3D12Resource> depth_;
  ComPtr<ID3D12Resource> motion_;
  ComPtr<ID3D12Resource> own_motion_;  // Shared::fg_motion (null: none)
  ComPtr<ID3D12Resource> haze_;        // Shared::fg_haze (null: none)
  ComPtr<ID3D12Resource> hud_alpha_;   // Shared::fg_hud_alpha (null: none)
  bool layered_ = false;               // the last present's UI layer took it
  MotionXy motion_xy_;      // motion_ as DLSS-G takes it
  MotionXy own_motion_xy_;  // own_motion_ likewise
  ComPtr<ID3D12Fence> fence_;
  UINT width_ = 0;
  UINT height_ = 0;
  DXGI_FORMAT format_ = DXGI_FORMAT_UNKNOWN;
  uint32_t version_ = 0;

  // The UI layer (HUD Recomposition) and its pass; the debug view's frame (the layer tinted: made at its first use).
  ComPtr<ID3D12RootSignature> ui_signature_;
  ComPtr<ID3D12PipelineState> ui_pipeline_;
  ComPtr<ID3D12DescriptorHeap> ui_heap_;
  UINT descriptor_step_ = 0;
  ComPtr<ID3D12Resource> ui_;
  ComPtr<ID3D12Resource> debug_view_;
  uint32_t debug_ = 0;  // this present's debug view (bridge v13's fg_debug)

  // NVIDIA's preset: last asked (UINT32_MAX: not yet) and its save (SavePreset's, from its thread).
  uint32_t preset_ = UINT32_MAX;
  PresetWriter preset_writer_{&SavePreset};
  std::optional<uint32_t> running_preset_;  // the one DLSS-G read at its start (UNKNOWN_PRESET: not the player's; none: not known yet)

  // The window over the game's and swap chain.
  FgWindow window_;
  ComPtr<IDXGISwapChain4> chain_;
  UINT chain_width_ = 0;
  UINT chain_height_ = 0;
  DXGI_FORMAT chain_format_ = DXGI_FORMAT_UNKNOWN;
  bool chain_sdr_ = false;
  bool color_space_refused_ = false;  // logged
  UINT tearing_ = 0;
  bool reflex_off_ = false;  // by FreeFeature: the next present sets the player's again
  uint32_t reflex_boost_ = 0;
  uint32_t frame_limit_ = 0;  // Reflex's frame rate limit as last set, frames per second (with Dynamic those shown; 0: none)
  uint32_t last_index_ = 0;   // Streamline's number of the last frame presented
  std::optional<uint32_t> simulation_started_;  // Streamline's number of the frame whose simulation start was sent
  uint32_t index_shift_ = 0;  // Streamline's frame numbers ahead of the add-on's: CollectPresents' own
  std::optional<std::chrono::steady_clock::time_point> collecting_since_;  // ReleaseIdle's first step done (none: not begun)
  uint32_t presents_after_resize_ = 0;  // frame generation stays off for these presents
  bool after_hidden_ = false;           // the next frame has no connection to the last one presented
  std::string failure_;                 // a failed call since the last UpdateStatus
  std::string stopped_;                 // the error that stopped generation (empty: none)
  std::array<uint32_t, 7> player_settings_ = {};  // the last present's (Present)
  // The last tags Streamline got are inputs, not TagNothing's.
  bool tagged_ = false;
  // DLSS-G's state after the last present and its read's result (none: not read since that present): ReadState.
  sl::DLSSGState state_;
  std::optional<sl::Result> state_read_;
  std::string order_;  // TEST_ORDER's line so far
  uint32_t applied_generated_ = UINT32_MAX;
  bool applied_hudless_ = false;
  sl::DLSSGMode applied_mode_ = sl::DLSSGMode::eOff;
  bool auto_ = false;  // Dynamic was asked for and Auto runs in its place
  std::array<UINT, 2> estimated_ = {};  // the swap chain size whose video memory was asked for
  DXGI_FORMAT tagged_motion_format_ = DXGI_FORMAT_UNKNOWN;
  inline static std::atomic<HRESULT> present_error_ = S_OK;  // DLSS-G's present thread writes it
  HRESULT said_present_error_ = S_OK;
  uint32_t applied_target_ = 0;  // Dynamic's target, frames shown per second (0: the display's refresh rate)
  bool applied_ui_ = false;
  uint32_t refresh_rate_ = 0;  // of the display the window is on (0: not known)
  uint32_t max_frames_ = 0;  // 0: not known yet
  uint32_t least_side_ = 0;  // DLSSGState::minWidthOrHeight
  uint32_t presented_ = 0;  // frames presented per rendered frame at the last status line (0: none generated)
  bool dynamic_supported_ = false;  // Dynamic frame generation (DLSS 4.5, RTX 50)
  bool vsync_supported_ = false;
  bool synced_ = false;  // the last present went out with V-Sync
  uint64_t presents_ = 0;
};

}  // namespace twattila::dlaa_helper
