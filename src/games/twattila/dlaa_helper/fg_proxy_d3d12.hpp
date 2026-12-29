/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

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
#include <exception>
#include <format>
#include <limits>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <type_traits>
#include <utility>

#include "../dlaa_bridge.h"
#include "./fg_d3d12.hpp"
#include "./fsr_create_lock.hpp"
#include "./gpu_completion.hpp"
#include "./motion_xy.hpp"
#include "./rr_d3d12.hpp"
#include "./xess_runtime.hpp"
#include "fg_ui_colour.h"  // dxc -Fh (build.ps1)
// AMD's FSR SDK (build.ps1 adds it when build\downloads\fsr holds it): loaded at run time, amd_fidelityfx_loader_dx12.dll
// and amd_fidelityfx_framegeneration_dx12.dll next to the helper. Its Kits\FidelityFX\docs\license.md names these headers
// and its signedbin DLLs under MIT (the files it does not name: AMD's binary-only licence); it ships with the DLLs.
#if __has_include(<ffx_framegeneration.h>)
#include <dx12/ffx_api_dx12.h>
#include <dx12/ffx_api_framegeneration_dx12.h>
#include <ffx_api_loader.h>
#include <ffx_framegeneration.h>
#define RENODX_FSR_FG 1
#endif
// Intel's XeSS SDK (Intel Simplified Software License; build.ps1 adds it when build\downloads\xess holds it): loaded at run
// time, libxess_fg.dll and libxell.dll next to the helper, which need the Visual C++ runtime (xess_runtime.hpp).
#if __has_include(<xess_fg/xefg_swapchain_d3d12.h>)
#include <xell/xell_d3d12.h>
#include <xess_fg/xefg_swapchain_d3d12.h>
#include <xess_fg/xefg_swapchain_debug.h>
#define RENODX_XESS_FG 1
#endif

// The DLAA helper's other frame generations (bridge v23): AMD's FSR and Intel's XeSS, each through its proxy swap chain on a
// D3D12 queue of this class, into a child window over the game's as fg_d3d12.hpp does for DLSS. Each request: the queue waits
// for the addon's fence value, copies the frame into the proxy's back buffer, hands over the depth, motion and HUD-less image,
// signals the next value and presents (the proxy adds its frame there, on this queue). XeSS copies its inputs in that list;
// FSR's prepare pass reads depth and motion in it, but it reads the HUD-less image at the present, after the game may have
// written the next one: hence the copy. With the HUD's own opacity (Shared::fg_hud_alpha) FSR gets the HUD-less image as its frame
// and the HUD as a picture of its own (two, in turn), which its chain lays over the rendered and the generated frames [AMD: FidelityFX SDK 2.4.0
// frame-interpolation-api.md "UI Composition", its second way; sample fsrapirendermodule.cpp:1870-1886]. The chain is made beside the requests (a cold start is long, and over 20 s the addon
// would give up on the helper): the game's own image shows until then, and whenever a size or format needs a new chain.
namespace twattila::dlaa_helper {

class ProxyFrameGeneration12 {
 public:
  // A D3D12 device on the game's GPU and `backend`'s DLLs (dlaa_bridge::FG_BACKEND_FSR or _XESS) from `folder`; false:
  // unavailable (the status says why). `details` (Log Details): AMD's checker looks at the inputs, its lines go into the log.
  bool Initialize(IDXGIAdapter1* adapter, const std::wstring& folder, uint32_t backend, bool details = false) {
    if (failed_) return false;
    if (device_) return true;
    backend_ = backend;
    details_ = details;
    // Not for good: no new device is made in this process while anything holds a removed one (tried again each second
    // and at the next set). A device of its own, not D3D12CreateDevice's process singleton (ray tracing's without the
    // Agility SDK): after a GPU reset that singleton came back removed, its queue failed and Auto refused FSR / XeSS
    // for the session (plan L1570). One handed back removed (MakeOwnDevice's D3D12CreateDevice fallback) is let go.
    ComPtr<ID3D12Device> device;
    if (const HRESULT made = MakeOwnDevice(adapter, &device); FAILED(made)) {
      status_ = std::format("Frame generation: no D3D12 device on the game's GPU (0x{:08X})", static_cast<uint32_t>(made));
      return false;
    }
    if (const HRESULT removed = device->GetDeviceRemovedReason(); FAILED(removed)) {
      status_ = std::format("Frame generation: the D3D12 device made on the game's GPU was already removed (0x{:08X})",
                            static_cast<uint32_t>(removed));
      return false;
    }
    const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
    // Before the fence: a start that fails later leaves no fence without its event (WaitIdle).
    event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (event_ == nullptr) return Fail("Frame generation: no completion event");
    if (FAILED(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(queue_.GetAddressOf())))
        || FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(own_fence_.GetAddressOf())))) {
      return Fail("Frame generation: no D3D12 queue");
    }
    for (Slot& slot : slots_) {
      if (FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(slot.allocator.GetAddressOf())))
          || FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, slot.allocator.Get(), nullptr,
                                              IID_PPV_ARGS(slot.list.GetAddressOf())))
          || FAILED(slot.list->Close())) {
        return Fail("Frame generation: no D3D12 command lists");
      }
    }
    if (backend == dlaa_bridge::FG_BACKEND_FSR) {
#if defined(RENODX_FSR_FG)
      library_ = LoadLibraryExW((folder + L"\\amd_fidelityfx_loader_dx12.dll").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
      if (library_ == nullptr) return Fail("AMD FSR Frame Generation: amd_fidelityfx_loader_dx12.dll not found next to the helper");
      if (GetFileAttributesW((folder + L"\\amd_fidelityfx_framegeneration_dx12.dll").c_str()) == INVALID_FILE_ATTRIBUTES) {
        return Fail("AMD FSR Frame Generation: amd_fidelityfx_framegeneration_dx12.dll not found next to the helper");
      }
      ffxLoadFunctions(&fsr_, library_);
      if (fsr_.CreateContext == nullptr || fsr_.DestroyContext == nullptr || fsr_.Configure == nullptr || fsr_.Query == nullptr || fsr_.Dispatch == nullptr) {
        return Fail("AMD FSR Frame Generation: amd_fidelityfx_loader_dx12.dll is not the expected one");
      }
      if (details_) {
        const ffxConfigureDescGlobalDebug debug = {
            .header = {.type = FFX_API_CONFIGURE_DESC_TYPE_GLOBALDEBUG},
            .effectId = FFX_API_EFFECT_ID_FRAMEGENERATION,
            .fpMessage = &FfxMessage,
            .debugLevel = FFX_API_CONFIGURE_GLOBALDEBUG_LEVEL_VERBOSE,
        };
        if (const ffxReturnCode_t code = FfxCaught([&] { return fsr_.Configure(nullptr, &debug.header); }); code != FFX_API_RETURN_OK) {
          reshade::log::message(reshade::log::level::info,
                                std::format("[TW DLAA helper] AMD FSR Frame Generation: its messages are not logged (code {}).", code).c_str());
        }
      }
#else
      return Fail("AMD FSR Frame Generation is not in this helper's build");
#endif
    } else if (backend == dlaa_bridge::FG_BACKEND_XESS) {
#if defined(RENODX_XESS_FG)
      const std::wstring path = folder + L"\\libxess_fg.dll";
      library_ = LoadLibraryExW(path.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
      xell_library_ = LoadLibraryExW((folder + L"\\libxell.dll").c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
      if (library_ == nullptr || xell_library_ == nullptr) {
        // Its files there, what they import not.
        return Fail(GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES && GetFileAttributesW((folder + L"\\libxell.dll").c_str()) != INVALID_FILE_ATTRIBUTES
                        ? std::format("XeSS Frame Generation: install the {}", XESS_RUNTIME)
                        : std::string("XeSS Frame Generation: libxess_fg.dll or libxell.dll not found next to the helper"));
      }
      runtime_note_ = OldXessRuntime();
      // [Intel: xess_fg_developer_guide_english.md "Requirements": "Intel GPU with driver version 32.0.101.7029 or later"]
      DXGI_ADAPTER_DESC1 card = {};
      adapter->GetDesc1(&card);
      if (card.VendorId == 0x8086) {
        intel_driver_ = ", an Intel GPU needs driver 32.0.101.7029 or later";
      }
      const auto load = [](HMODULE module, auto* function, const char* name) {
        *function = reinterpret_cast<std::remove_pointer_t<decltype(function)>>(GetProcAddress(module, name));
        return *function != nullptr;
      };
      if (!load(library_, &xefg_.create, "xefgSwapChainD3D12CreateContext") || !load(library_, &xefg_.init, "xefgSwapChainD3D12InitFromSwapChainDesc")
          || !load(library_, &xefg_.chain, "xefgSwapChainD3D12GetSwapChainPtr") || !load(library_, &xefg_.tag, "xefgSwapChainD3D12TagFrameResource")
          || !load(library_, &xefg_.constants, "xefgSwapChainTagFrameConstants") || !load(library_, &xefg_.enable, "xefgSwapChainSetEnabled")
          || !load(library_, &xefg_.present_id, "xefgSwapChainSetPresentId") || !load(library_, &xefg_.status, "xefgSwapChainGetLastPresentStatus")
          || !load(library_, &xefg_.properties, "xefgSwapChainGetProperties") || !load(library_, &xefg_.frames, "xefgSwapChainSetNumInterpolatedFrames")
          || !load(library_, &xefg_.ui_state, "xefgSwapChainSetUiCompositionState") || !load(library_, &xefg_.latency, "xefgSwapChainSetLatencyReduction")
          || !load(library_, &xefg_.logging, "xefgSwapChainSetLoggingCallback") || !load(library_, &xefg_.version, "xefgSwapChainGetVersion")
          || !load(library_, &xefg_.debug, "xefgSwapChainEnableDebugFeature") || !load(library_, &xefg_.destroy, "xefgSwapChainDestroy")
          || !load(xell_library_, &xell_.create, "xellD3D12CreateContext") || !load(xell_library_, &xell_.mode, "xellSetSleepMode")
          || !load(xell_library_, &xell_.sleep, "xellSleep") || !load(xell_library_, &xell_.marker, "xellAddMarkerData")
          || !load(xell_library_, &xell_.destroy, "xellDestroyContext") || !load(xell_library_, &xell_.logging, "xellSetLoggingCallback")) {
        return Fail("XeSS Frame Generation: libxess_fg.dll or libxell.dll is not the expected one");
      }
      if (const xell_result_t made = xell_.create(device.Get(), &xell_context_); made != XELL_RESULT_SUCCESS || xell_context_ == nullptr) {
        return Fail(std::format("XeSS Frame Generation: Xe Low Latency could not start on this GPU or driver (code {}){}", static_cast<int>(made), intel_driver_));
      }
      xell_.logging(xell_context_, XELL_LOGGING_LEVEL_ERROR,
                    [](const char* message, xell_logging_level_t) { reshade::log::message(reshade::log::level::warning, message); });
      const xell_sleep_params_t sleep_mode = {.bLowLatencyMode = 1};
      xell_.mode(xell_context_, &sleep_mode);
      // Test switch: Xe Low Latency's own times of its last 64 frames in the log, once every 64 presents.
      if (GetEnvironmentVariableW(L"RENODX_TW_TEST_XELL_REPORT", nullptr, 0) != 0) {
        load(xell_library_, &xell_.reports, "xellGetFramesReports");
      }
#else
      return Fail("XeSS Frame Generation is not in this helper's build");
#endif
    } else {
      return Fail("Frame generation: an unknown backend");
    }
    device_ = std::move(device);
    status_ = "Frame generation ready";
    return true;
  }

  // The addon's frame, HUD-less image, depth and motion (handles still open) and fence, its bridge version; false: not all
  // could be opened.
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
        || !open(shared.fence, IID_PPV_ARGS(fence_.GetAddressOf()))) {
      Close();
      // The addon stops asking: the game's own image shows, not the window's last frame.
      window_.Hide();
      return false;
    }
    motion_xy_.Open(device_.Get(), motion_.Get());
    own_motion_xy_.Open(device_.Get(), own_motion_.Get());
    haze_xy_.Open(device_.Get(), haze_.Get(), "distortion field's");
    const D3D12_RESOURCE_DESC frame_desc = frame_->GetDesc();
    width_ = static_cast<UINT>(frame_desc.Width);
    height_ = frame_desc.Height;
    format_ = frame_desc.Format;
    if (backend_ == dlaa_bridge::FG_BACKEND_FSR) {
      const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
      D3D12_RESOURCE_DESC desc = {
          .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
          .Width = width_,
          .Height = height_,
          .DepthOrArraySize = 1,
          .MipLevels = 1,
          .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
          .SampleDesc = {.Count = 1},
          .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
      };
      // The HUD's own pictures and their pass (fg_ui.cs_6_0.hlsl FG_UI_COLOUR). Not to be had: FSR's other way, below.
      if (version >= dlaa_bridge::FG_HUD_ALPHA_VERSION && shared.fg_hud_alpha != 0) {
        const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline = {.CS = {.pShaderBytecode = FG_UI_COLOUR, .BytecodeLength = sizeof(FG_UI_COLOUR)}};
        const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = UI_TABLE * static_cast<UINT>(ui_.size()),
                                                      .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
        bool made = open(shared.fg_hud_alpha, IID_PPV_ARGS(hud_alpha_.GetAddressOf()))
                    && SUCCEEDED(device_->CreateRootSignature(0, FG_UI_COLOUR, sizeof(FG_UI_COLOUR), IID_PPV_ARGS(ui_signature_.ReleaseAndGetAddressOf())))
                    && SUCCEEDED(device_->CreateComputePipelineState(&pipeline, IID_PPV_ARGS(ui_pipeline_.ReleaseAndGetAddressOf())))
                    && SUCCEEDED(device_->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(ui_heap_.ReleaseAndGetAddressOf())));
        // Test switch: RENODX_TW_TEST_FG_HUD_PICTURE_REFUSED=<n>: no memory for the n-th picture (test/tw_maker_libraries).
        const long test_refused = TestCallAt(L"RENODX_TW_TEST_FG_HUD_PICTURE_REFUSED");
        for (size_t index = 0; made && index < ui_.size(); ++index) {
          made = static_cast<long>(index) + 1 != test_refused
                 && SUCCEEDED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, nullptr,
                                                               IID_PPV_ARGS(ui_[index].GetAddressOf())));
        }
        if (made) {
          const UINT step = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
          D3D12_CPU_DESCRIPTOR_HANDLE place = ui_heap_->GetCPUDescriptorHandleForHeapStart();
          for (const auto& picture : ui_) {
            for (ID3D12Resource* input : {frame_.Get(), hudless_.Get(), hud_alpha_.Get()}) {
              device_->CreateShaderResourceView(input, nullptr, place);
              place.ptr += step;
            }
            device_->CreateUnorderedAccessView(picture.Get(), nullptr, nullptr, place);
            place.ptr += step;
          }
        } else {
          ui_ = {};
          reshade::log::message(reshade::log::level::warning,
                                "[TW DLAA helper] FSR Frame Generation: the HUD's own pictures could not be made (video memory full?): Smooth Battle Behind HUD does nothing.");
        }
      }
      desc.Format = format_;
      desc.Flags = D3D12_RESOURCE_FLAG_NONE;
      if (!ui_[0] && FAILED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, nullptr,
                                                             IID_PPV_ARGS(hudless_copy_.GetAddressOf())))) {
        Close();
        window_.Hide();
        return false;
      }
    }
    return true;
  }

  // The chain and window kept (made again at the next frame of another size or format).
  void Close() {
    WaitIdle();
#if defined(RENODX_FSR_FG)
    // AMD's chain composes on a thread and a queue of its own and can still read the HUD's picture there: taken back, and its presents waited
    // for [AMD: frame-interpolation-api.md "Resource Lifetime"; ffx_api_framegeneration_dx12.h:85]. One still being made (maker_) has shown none.
    if (ui_[0] && !maker_.joinable() && fsr_chain_ != nullptr) {
      const ffxReturnCode_t waited = FfxCaught([&] {
        const ffxConfigureDescFrameGenerationSwapChainRegisterUiResourceDX12 none = {.header = {.type = FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATIONSWAPCHAIN_REGISTERUIRESOURCE_DX12}};
        if (const ffxReturnCode_t taken_back = fsr_.Configure(&fsr_chain_, &none.header); taken_back != FFX_API_RETURN_OK) return taken_back;
        const ffxDispatchDescFrameGenerationSwapChainWaitForPresentsDX12 presents = {.header = {.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATIONSWAPCHAIN_WAIT_FOR_PRESENTS_DX12}};
        return fsr_.Dispatch(&fsr_chain_, &presents.header);
      });
      // Not taken, or the device removed (AMD's fences then read all ones: no wait, and its thread can still hold the picture): the chain
      // goes, and that thread with it; the next present makes a new one.
      if (waited != FFX_API_RETURN_OK || Lost()) {
        DestroyChain();
      }
    }
#endif
    frame_.Reset();
    hudless_.Reset();
    hudless_copy_.Reset();
    hud_alpha_.Reset();
    ui_ = {};
    depth_.Reset();
    motion_xy_.Close();
    own_motion_xy_.Close();
    haze_xy_.Close();
    motion_.Reset();
    own_motion_.Reset();
    haze_.Reset();
    fence_.Reset();
  }

  // One present (the request's value: the frame is written; the next is signalled once copied). False: not presented (the
  // game's own image shows).
  bool Present(dlaa_bridge::Shared* shared, float metres_per_unit) {
    const uint64_t value = shared->value;
    if (!fence_ || !frame_ || failed_ || shared->fg_window == 0) {
      SignalOnly(value);
      return false;
    }
    const auto game_window = reinterpret_cast<HWND>(static_cast<uintptr_t>(shared->fg_window));
    if (shared->fg_multiplier == 0 || !IsWindow(game_window)) {
      // Off: the window hidden (the game's image shows), its chain kept for later; the next frame has no connection to the last.
      after_hidden_ = true;
      window_.Hide();
      SignalOnly(value);
      return false;
    }
    if (maker_.joinable()) {
      if (making_.load()) {
        SignalOnly(value);
        return false;
      }
      maker_.join();
      // Tests only (RENODX_TW_CONTROL_DEFINES): CONTROL_FG_REFUSED_QUEUES_END_IT gives up at the first refusal.
#if !defined(CONTROL_FG_REFUSED_QUEUES_END_IT)
      if (out_of_memory_) {
        SignalOnly(value);
        WaitForMemory();
        return false;
      }
#endif
      if (!make_error_.empty()) {
        SignalOnly(value);
        return Fail(make_error_);
      }
      presents_ = 0;
      fsr_present_count_ = 0;
      failure_.clear();
      started_ = std::format(" (started in {:.1f} s)", make_seconds_);
    }
    static const long test_removal_at = TestCallAt(L"RENODX_TW_TEST_FG_DEVICE_REMOVAL");
    static long test_presents = 0;
    if (++test_presents == test_removal_at) {
      if (ComPtr<ID3D12Device5> device5; SUCCEEDED(device_.As(&device5))) device5->RemoveDevice();
    }
    if (!chain_ && std::chrono::steady_clock::now() < next_make_) {
      SignalOnly(value);
      return false;
    }
    bool restart = false;
#if defined(RENODX_XESS_FG)
    if (!xefg_error_.empty()) {
      const std::string error = "XeSS Frame Generation: " + std::exchange(xefg_error_, {});
      if (std::exchange(xefg_restarted_, true)) {
        SignalOnly(value);
        return Fail(error + ", also after a new start");
      }
      reshade::log::message(reshade::log::level::warning, ("[TW DLAA helper] " + error + ": a new start.").c_str());
      restart = true;
    }
#endif
    const bool sdr = shared->fg_sdr != 0;
    // FSR's depth kind (UE's infinite far plane: the projection's [10] is 1; it changes at load only) from a frame with
    // inputs: one without has no camera, it keeps the chain's.
    const bool infinite_far = ((shared->fg_inputs != 0) ? (shared->fg_view_to_clip[10] == 1.f) : chain_infinite_far_);
    if (restart || window_.Stale(game_window) || !chain_ || chain_width_ != width_ || chain_height_ != height_ || chain_format_ != format_ || chain_sdr_ != sdr
        || (backend_ == dlaa_bridge::FG_BACKEND_FSR && chain_infinite_far_ != infinite_far)) {
      window_.Hide();
      DestroyChain();
      if (window_.Stale(game_window)) {
        window_.Close();
        if (!window_.Make(game_window)) {
          SignalOnly(value);
          return Fail("Frame generation: its window over the game's could not be made");
        }
      }
      chain_width_ = width_;
      chain_height_ = height_;
      chain_format_ = format_;
      chain_sdr_ = sdr;
      chain_infinite_far_ = infinite_far;
      if (!out_of_memory_) {
        status_ = "Frame generation starting";
      }
      MakeChain();
      SignalOnly(value);
      return false;
    }
    window_.Fit(window_.ClientSize());
    const uint32_t frame = shared->fg_frame_index;
#if defined(RENODX_XESS_FG)
    // The game's frame (its simulation and its own submission, no hook in its loop to split them) ran since its simulation
    // start at the last answer; the helper's submission of it starts now, as fg_d3d12.hpp's [Intel: XeLL developer guide
    // :294-339, all six marks each frame, each end after its start; NV: RTX Remix d3d9_swapchain.cpp:1184, :1302-1312].
    const bool marked = backend_ == dlaa_bridge::FG_BACKEND_XESS && marked_frame_ == frame;
    if (marked) {
      xell_.marker(xell_context_, frame, XELL_SIMULATION_END);
      xell_.marker(xell_context_, frame, XELL_RENDERSUBMIT_START);
    }
#endif
    // Its own GPU work not proven done on a live device: nothing is executed for this present, the game's own image shows
    // and the next present asks again (the game's GPU can be seconds behind; giving up here left frame generation off
    // until the game restarted).
    const auto unfinished = [&] {
      status_ = "Frame generation: its GPU work did not finish";
      after_hidden_ = true;
      window_.Hide();
      SignalOnly(value);
      return false;
    };

#if defined(RENODX_XESS_FG)
    if (backend_ == dlaa_bridge::FG_BACKEND_XESS && shared->fg_frame_limit != frame_limit_) {
      // Its guide: the GPU idle first. Nothing is freed here: not WaitIdle's wait before a release, which ends the helper.
      queue_->Signal(own_fence_.Get(), ++own_value_);
      if (!WaitForGpu(own_fence_.Get(), event_, own_value_, FENCE_TIMEOUT)) return unfinished();
      frame_limit_ = shared->fg_frame_limit;
      const xell_sleep_params_t sleep_mode = {.minimumIntervalUs = (frame_limit_ != 0 ? 1000000u / std::min(frame_limit_, 1000u) : 0u), .bLowLatencyMode = 1};
      xell_.mode(xell_context_, &sleep_mode);
    }
#endif

    Slot& slot = slots_[next_slot_];
    next_slot_ = (next_slot_ + 1) % slots_.size();
    // The slot's last use: its allocator still feeds the GPU. No recording: the backend gives up (main.cpp: Auto's next;
    // after a GPU reset a new device).
    if (!WaitForGpu(own_fence_.Get(), event_, slot.done, FENCE_TIMEOUT)) return unfinished();
    if (FAILED(slot.allocator->Reset()) || FAILED(slot.list->Reset(slot.allocator.Get(), nullptr))) {
      SignalOnly(value);
      return Fail("Frame generation: D3D12 stopped");
    }
    ComPtr<ID3D12Resource> target;
    if (FAILED(chain_->GetBuffer(chain_->GetCurrentBackBufferIndex(), IID_PPV_ARGS(target.GetAddressOf())))) {
      slot.list->Close();
      SignalOnly(value);
      return Fail("Frame generation: the swap chain has no back buffer");
    }
    const bool inputs = shared->fg_inputs != 0 && shared->width != 0 && shared->height != 0;
    const bool hudless_valid = inputs && shared->fg_hudless_valid != 0;
    // The motion frame generation reads, its copy recorded first (motion_xy.hpp): the whole texture, as DLSS-G's (no test
    // here runs FSR's or XeSS's frame generation either).
    MotionXy& motion_xy = ((own_motion_ && shared->fg_motion_written != 0) ? own_motion_xy_ : motion_xy_);
    ID3D12Resource* motion = nullptr;
    if (inputs) {
      motion = motion_xy.Record(slot.list.Get(), MotionXy::WHOLE, MotionXy::WHOLE);
    }
    // Kept until a frame with its inputs has said it, as fg_d3d12.hpp's [AMD: frame-interpolation-api.md :48, :126].
    const bool reset = after_hidden_ || shared->reset != 0;
    after_hidden_ = !inputs;
    // FSR with the HUD as its own picture. Asked before anything is recorded: where AMD does not take it the frame keeps its HUD.
    bool layered = hudless_valid && ui_[0];
    ID3D12Resource* const hud_picture = ui_[next_ui_].Get();
#if defined(RENODX_FSR_FG)
    if (backend_ == dlaa_bridge::FG_BACKEND_FSR) {
      // Every frame: a registered picture lies over all frames, also while nothing is generated [AMD: frame-interpolation-api.md "UI
      // Composition"], so a menu takes it back. Without AMD's own copy, whose lack of memory it does not tell: its frames read this picture
      // until their composition is done ["Resource Lifetime"]. The next present waits for that [frame-interpolation-swap-chain.md "Backbuffer
      // Count"; the published chain has this queue wait: FrameInterpolationSwapchainDX12.cpp:2187-2190], so the frame after the next may write
      // it again: two pictures, as AMD's sample has them (fsrapirendermodule.cpp:1999).
      const ffxConfigureDescFrameGenerationSwapChainRegisterUiResourceDX12 hud = {
          .header = {.type = FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATIONSWAPCHAIN_REGISTERUIRESOURCE_DX12},
          .uiResource = (layered ? ffxApiGetResourceDX12(hud_picture, FFX_API_RESOURCE_STATE_COMPUTE_READ) : FfxApiResource{}),
          .flags = (layered ? static_cast<uint32_t>(FFX_FRAMEGENERATION_UI_COMPOSITION_FLAG_USE_PREMUL_ALPHA) : 0u),
      };
      if (const ffxReturnCode_t registered = FfxCaught([&] { return fsr_.Configure(&fsr_chain_, &hud.header); }); registered != FFX_API_RETURN_OK) {
        failure_ = std::format("its HUD picture was not taken (code {})", registered);
        layered = false;
      }
    }
#endif
    // The draws' own opacity is this frame's; else the pass takes the difference of the two pictures alone. The layered way stays: for the
    // other one there is no copy of the HUD-less image.
    const bool own_opacity = layered && shared->fg_hud_alpha_written != 0;
    const auto now = std::chrono::steady_clock::now();
    const float frame_ms = (last_time_ == std::chrono::steady_clock::time_point{} ? 16.699656f : std::chrono::duration<float, std::milli>(now - last_time_).count());
    last_time_ = now;

    // The shared textures decay to COMMON. FSR's prepare pass reads depth and motion in its list, XeSS copies them there.
    const D3D12_RESOURCE_STATES input_state = (backend_ == dlaa_bridge::FG_BACKEND_FSR ? D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE : D3D12_RESOURCE_STATE_COPY_SOURCE);
    const D3D12_RESOURCE_STATES picture_state =
        (layered ? D3D12_RESOURCE_STATE_COPY_SOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE : D3D12_RESOURCE_STATE_COPY_SOURCE);
    std::array<D3D12_RESOURCE_BARRIER, 7> barriers;
    UINT barrier_count = 0;
    const auto transition = [&](ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
      barriers[barrier_count++] = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                   .Transition = {.pResource = resource, .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                                  .StateBefore = before, .StateAfter = after}};
    };
    transition(frame_.Get(), D3D12_RESOURCE_STATE_COMMON, picture_state);
    transition(hudless_.Get(), D3D12_RESOURCE_STATE_COMMON, picture_state);
    transition(target.Get(), D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_COPY_DEST);
    if (inputs) {
      transition(depth_.Get(), D3D12_RESOURCE_STATE_COMMON, input_state);
      transition(motion, D3D12_RESOURCE_STATE_COMMON, input_state);
    }
    if (hudless_copy_) transition(hudless_copy_.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    if (layered) transition(hud_picture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    if (own_opacity) transition(hud_alpha_.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    slot.list->ResourceBarrier(barrier_count, barriers.data());
    slot.list->CopyResource(target.Get(), (layered ? hudless_.Get() : frame_.Get()));
    if (layered) {
      ID3D12DescriptorHeap* heap = ui_heap_.Get();
      slot.list->SetDescriptorHeaps(1, &heap);
      slot.list->SetComputeRootSignature(ui_signature_.Get());
      slot.list->SetPipelineState(ui_pipeline_.Get());
      D3D12_GPU_DESCRIPTOR_HANDLE table = ui_heap_->GetGPUDescriptorHandleForHeapStart();
      table.ptr += next_ui_ * UI_TABLE * device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
      slot.list->SetComputeRootDescriptorTable(0, table);
      // As fg_d3d12.hpp's: a difference past 2.5 of the format's steps is UI.
      const bool ten_bits = format_ == DXGI_FORMAT_R10G10B10A2_UNORM;
      const std::array<uint32_t, 6> constants = {width_, height_, std::bit_cast<uint32_t>(2.5f / (ten_bits ? 1023.f : 255.f)), 0u,
                                                 (ten_bits && !chain_sdr_ ? 1u : 0u), (own_opacity ? 1u : 0u)};
      slot.list->SetComputeRoot32BitConstants(1, static_cast<UINT>(constants.size()), constants.data(), 0);
      slot.list->Dispatch((width_ + 7) / 8, (height_ + 7) / 8, 1);
    }

#if defined(RENODX_FSR_FG)
    if (backend_ == dlaa_bridge::FG_BACKEND_FSR) {
      // One of AMD's ways for the HUD: with its own picture there is no HUD-less one beside.
      const bool hudless_given = hudless_valid && hudless_copy_;
      if (hudless_given) slot.list->CopyResource(hudless_copy_.Get(), hudless_.Get());
      // The heat haze bent the finished picture: where each of its pixels stands in the depth and the motion [AMD:
      // frame-interpolation-api.md "Distortion Field", "2-component (R,G) texture"]. In a copy of the helper's own, as the HUD-less
      // image: it is read at the present. COMMON after its list, so it is a shader's to read there without a barrier.
      ffxConfigureDescFrameGenerationRegisterDistortionFieldResource distortion = {
          .header = {.type = FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION_REGISTERDISTORTIONRESOURCE}};
      if (haze_ && hudless_valid && shared->fg_haze_written != 0) {
        if (ID3D12Resource* xy = haze_xy_.Record(slot.list.Get(), MotionXy::WHOLE, MotionXy::WHOLE); xy != haze_.Get()) {
          distortion.distortionField = ffxApiGetResourceDX12(xy, FFX_API_RESOURCE_STATE_COMPUTE_READ);
        }
      }
      // Its order: configured, prepared, then the present dispatches. The ID goes up by one each present, else it resets.
      const ffxConfigureDescFrameGeneration configure = {
          .header = {.type = FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION,
                     .pNext = (distortion.distortionField.resource != nullptr ? &distortion.header : nullptr)},
          .swapChain = chain_.Get(),
          .frameGenerationCallback = [](ffxDispatchDescFrameGeneration* params, void* self) -> ffxReturnCode_t {
            auto* generation = static_cast<ProxyFrameGeneration12*>(self);
            return FfxCaught([&] { return generation->fsr_.Dispatch(&generation->fsr_generation_, &params->header); });
          },
          .frameGenerationCallbackUserContext = this,
          // allowAsyncWorkloads (the card's second queue) stays off: AMD's open issue 185 is a crash with it on the RX 9000, and nothing of
          // ours has run on an AMD GPU.
          .frameGenerationEnabled = inputs,
          .HUDLessColor = (hudless_given ? ffxApiGetResourceDX12(hudless_copy_.Get(), FFX_API_RESOURCE_STATE_COMPUTE_READ) : FfxApiResource{}),
          .onlyPresentGenerated = ONLY_GENERATED,
          .generationRect = {.left = 0, .top = 0, .width = static_cast<int32_t>(width_), .height = static_cast<int32_t>(height_)},
          .frameID = frame,
      };
      if (const ffxReturnCode_t configured = FfxCaught([&] { return fsr_.Configure(&fsr_generation_, &configure.header); }); configured != FFX_API_RETURN_OK) {
        failure_ = std::format("its settings failed (code {})", configured);
      }
      if (inputs) {
        const float* projection = shared->fg_view_to_clip;
        const float* camera = shared->fg_camera;
        ffxDispatchDescFrameGenerationPrepareV2 prepare = {
            .header = {.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION_PREPARE_V2},
            .frameID = frame,
            .commandList = slot.list.Get(),
            .renderSize = {.width = shared->width, .height = shared->height},
            .jitterOffset = {.x = shared->jitter_x, .y = shared->jitter_y},
            .motionVectorScale = {.x = 1.f, .y = 1.f},
            .frameTimeDelta = frame_ms,
            .reset = reset,
            .cameraNear = shared->fg_near,
            // Infinite: no far plane (src: ffx_framegeneration.h:239, "used only in case of non-infinite depth").
            .cameraFar = (chain_infinite_far_ ? std::numeric_limits<float>::max() : shared->fg_far),
            .cameraFovAngleVertical = 2.f * std::atan(1.f / projection[5]),
            // src: ffx_framegeneration.h:241, "The scale factor to convert view space units to meters." (its view
            // depths: ffx_frameinterpolation.cpp:858).
            .viewSpaceToMetersFactor = metres_per_unit,
            .depth = ffxApiGetResourceDX12(depth_.Get(), FFX_API_RESOURCE_STATE_COMPUTE_READ),
            .motionVectors = ffxApiGetResourceDX12(motion, FFX_API_RESOURCE_STATE_COMPUTE_READ),
        };
        // The world's [AMD: frame-interpolation-ml.md "Camera data": 4.0.2 uses it] (0 past an older addon's block).
        for (size_t axis = 0; axis < 3; ++axis) prepare.cameraPosition[axis] = camera[axis] + shared->fg_world[axis];
        std::copy_n(camera + 3, 3, prepare.cameraRight);
        std::copy_n(camera + 6, 3, prepare.cameraUp);
        std::copy_n(camera + 9, 3, prepare.cameraForward);
        if (const ffxReturnCode_t prepared = FfxCaught([&] { return fsr_.Dispatch(&fsr_generation_, &prepare.header); }); prepared != FFX_API_RETURN_OK) {
          failure_ = std::format("its prepare pass failed (code {})", prepared);
        }
      }
    }
#endif
#if defined(RENODX_XESS_FG)
    if (backend_ == dlaa_bridge::FG_BACKEND_XESS) {
      // Its switches first, then the frame's inputs [Intel: basic_sample.cpp:295, :1283-1329]. A refused one is asked again at
      // the next present; an error of either that is not a wrong argument needs a new start [Intel: XeSS-FG guide "Error
      // Handling" :1136-1137; xefg_swapchain.h:475-478].
      const auto accepted = [&](xefg_swapchain_result_t result, const char* what) {
        if (result >= XEFG_SWAPCHAIN_RESULT_SUCCESS) return true;
        failure_ = std::format("{} (code {})", what, static_cast<int>(result));
        if (result != XEFG_SWAPCHAIN_RESULT_ERROR_INVALID_ARGUMENT) {
          xefg_error_ = failure_;
        }
        return false;
      };
      // Off on frames without the inputs (menus, loading).
      if (inputs != xefg_enabled_ && accepted(xefg_.enable(xefg_context_, inputs ? 1u : 0u), "it could not be switched on or off")) {
        xefg_enabled_ = inputs;
      }
      // The HUD laid over the generated frames, where the player asks for it.
      if (const bool composed = hudless_valid && shared->fg_ui != 0;
          composed != xefg_composed_ && inputs
          && accepted(xefg_.ui_state(xefg_context_, composed ? XEFG_SWAPCHAIN_UI_COMPOSITION_STATE_ENABLED : XEFG_SWAPCHAIN_UI_COMPOSITION_STATE_DISABLED),
                      "its HUD recomposition was not taken")) {
        xefg_composed_ = composed;
      }
      // Intel's GPUs: 3x and 4x too, Dynamic the most (this call can compile shaders: only on a change). Others: 2x.
      const uint32_t wanted = (shared->fg_multiplier == 1 ? xefg_most_ : std::clamp(shared->fg_multiplier - 1, 1u, xefg_most_));
      if (wanted != xefg_frames_ && accepted(xefg_.frames(xefg_context_, wanted), "its number of frames was not taken")) {
        xefg_frames_ = wanted;
      }
      if (inputs && xefg_enabled_) {
        const auto tag = [&](xefg_swapchain_resource_type_t type, ID3D12Resource* resource, uint32_t tag_width, uint32_t tag_height) {
          const xefg_swapchain_d3d12_resource_data_t data = {
              .type = type,
              .validity = XEFG_SWAPCHAIN_RV_ONLY_NOW,
              .resourceSize = {.x = tag_width, .y = tag_height},
              .pResource = resource,
              .incomingState = D3D12_RESOURCE_STATE_COPY_SOURCE,
          };
          accepted(xefg_.tag(xefg_context_, slot.list.Get(), frame, &data), "its inputs failed");
        };
        tag(XEFG_SWAPCHAIN_RES_DEPTH, depth_.Get(), shared->width, shared->height);
        tag(XEFG_SWAPCHAIN_RES_MOTION_VECTOR, motion, shared->width, shared->height);
        if (hudless_valid) tag(XEFG_SWAPCHAIN_RES_HUDLESS_COLOR, hudless_.Get(), width_, height_);
        // The view from the camera's matrices (row vectors): view x projection x inverse projection.
        const auto inverse_projection = InverseMatrix(shared->fg_view_to_clip);
        xefg_swapchain_frame_constant_data_t constants = {
            .jitterOffsetX = shared->jitter_x,
            .jitterOffsetY = shared->jitter_y,
            .motionVectorScaleX = 1.f,
            .motionVectorScaleY = 1.f,
            .resetHistory = (reset ? 1u : 0u),
            .frameRenderTime = frame_ms,
        };
        for (int row = 0; row < 4; ++row) {
          for (int column = 0; column < 4; ++column) {
            for (int k = 0; k < 4; ++k) {
              constants.viewMatrix[(row * 4) + column] += shared->fg_view_projection[(row * 4) + k] * inverse_projection[(k * 4) + column];
            }
          }
        }
        // The scene's view [Intel: xess_fg_developer_guide "Frame Constants"]: from the world, not from the matrices' origin.
        for (size_t row = 0; row < 3; ++row) {
          for (size_t column = 0; column < 3; ++column) {
            constants.viewMatrix[12 + column] -= shared->fg_world[row] * constants.viewMatrix[(row * 4) + column];
          }
        }
        std::copy_n(shared->fg_view_to_clip, 16, constants.projectionMatrix);
        accepted(xefg_.constants(xefg_context_, frame, &constants), "its camera failed");
      }
    }
#endif
    for (UINT index = 0; index < barrier_count; ++index) std::swap(barriers[index].Transition.StateBefore, barriers[index].Transition.StateAfter);
    slot.list->ResourceBarrier(barrier_count, barriers.data());
    if (FAILED(slot.list->Close())) {
      SignalOnly(value);
      return Fail("Frame generation: D3D12 stopped");
    }
    queue_->Wait(fence_.Get(), value);
    ID3D12CommandList* lists[] = {slot.list.Get()};
    queue_->ExecuteCommandLists(1, lists);
    queue_->Signal(fence_.Get(), value + 1);
    slot.done = ++own_value_;
    queue_->Signal(own_fence_.Get(), slot.done);

    // The status line every 30 presents.
    if (presents_++ % 30 == 0) {
      const char* no_hudless = (hudless_valid ? "" : " (no HUD-less image: the UI can warp)");
#if defined(RENODX_FSR_FG)
      // The lines between don't read its count: the next one starts over.
      if (!failure_.empty() || !inputs) fsr_present_count_ = 0;
#endif
      presented_ = 0;
      if (!failure_.empty()) {
        status_ = "Frame generation: " + std::exchange(failure_, {});
      } else if (!inputs) {
        status_ = "Frame generation: paused (no upscaled picture on this frame, or the game's menu is open)";
      } else {
#if defined(RENODX_FSR_FG)
        if (backend_ == dlaa_bridge::FG_BACKEND_FSR) {
          ffxQueryGetProviderVersion provider = {.header = {.type = FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION}};
          fsr_.Query(&fsr_generation_, &provider.header);
          // Its Present counts the frames it shows; nothing to read on the first line, or if it doesn't count.
          UINT present_count = 0;
          const bool counted = SUCCEEDED(chain_->GetLastPresentCount(&present_count)) && present_count != 0 && fsr_present_count_ != 0;
          const std::string frames = (counted ? std::format("{:.1f} frames presented per rendered frame", static_cast<float>(present_count - fsr_present_count_) / 30.f) : std::string("started"));
          if (counted) presented_ = std::min(static_cast<uint32_t>(std::lround(static_cast<float>(present_count - fsr_present_count_) / 30.f)), 255u);
          fsr_present_count_ = present_count;
          const char* hud = "";
          if (layered) {
            hud = (own_opacity ? ", HUD laid over by its own opacity" : ", HUD laid over");
          } else if (hudless_valid && hud_alpha_ && !ui_[0]) {
            hud = ", its HUD pictures could not be made";
          }
          status_ = std::format("AMD FSR Frame Generation {}: {}{}{}{}{}", (provider.versionName != nullptr ? provider.versionName : "?"), frames, no_hudless, hud,
                                (chain_infinite_far_ ? ", infinite depth" : ""), started_);
        }
#endif
#if defined(RENODX_XESS_FG)
        if (backend_ == dlaa_bridge::FG_BACKEND_XESS) {
          xefg_swapchain_present_status_t last = {};
          xefg_swapchain_version_t version = {};
          xefg_.version(&version);
          xefg_.status(xefg_context_, &last);
          if (last.frameGenResult < XEFG_SWAPCHAIN_RESULT_SUCCESS) {
            status_ = std::format("XeSS Frame Generation: not generating (code {})", static_cast<int>(last.frameGenResult));
          } else {
            presented_ = std::min(static_cast<uint32_t>(last.framesPresented), 255u);
            // Generating a whole status line after its start: a later error gets a new start again.
            if (presents_ > 1) {
              xefg_restarted_ = false;
            }
            // Shared::fg_status holds 255 letters: about 250 with every note Intel's GPUs can have.
            const char* old_driver = "";
            if (xefg_old_driver_) {
              old_driver = (intel_driver_.empty() ? "; a newer graphics driver is recommended for XeSS" : "; XeSS needs Intel driver 32.0.101.7029 or later");
            }
            status_ = std::format("XeSS Frame Generation {}.{}.{}: {} frames presented per rendered frame{}{}{}{}{}", version.major, version.minor, version.patch,
                                  last.framesPresented, no_hudless, (xefg_composed_ ? ", HUD recomposed" : ""), started_, old_driver, runtime_note_);
          }
        }
#endif
      }
    }

#if defined(RENODX_XESS_FG)
    if (marked) {
      xell_.marker(xell_context_, frame, XELL_RENDERSUBMIT_END);
      xell_.marker(xell_context_, frame, XELL_PRESENT_START);
    }
    if (backend_ == dlaa_bridge::FG_BACKEND_XESS) xefg_.present_id(xefg_context_, frame);
#endif
    // The game's V-Sync, an interval of 1 at most [Intel: XeLL developer guide :107-108, :127; AMD: FidelityFX 2.4.0
    // FrameInterpolationSwapchainDX12.cpp:691-716 presents with the interval it is given].
    const UINT interval = (version_ >= 36 ? std::min(shared->fg_sync_interval, 1u) : 0u);
    const HRESULT presented =
        (TEST_PRESENT_FAILS ? E_FAIL
                            : chain_->Present(interval, (interval == 0 && tearing_ != 0 ? DXGI_PRESENT_ALLOW_TEARING : 0)));
    synced_ = SUCCEEDED(presented) && interval != 0;
    if (SUCCEEDED(presented)) {
      failed_presents_ = 0;
      if (layered) {
        next_ui_ = (next_ui_ + 1) % ui_.size();
      }
      window_.Show();
    } else if (++failed_presents_ >= FAILED_PRESENTS_LIMIT && !Lost()) {
      // Not a GPU reset (main.cpp replaces the device): the game's own image, not a frozen window over it.
      Fail(std::format("Frame generation: Present keeps failing (0x{:08X})", static_cast<uint32_t>(presented)));
    }
#if defined(RENODX_XESS_FG)
    if (marked) xell_.marker(xell_context_, frame, XELL_PRESENT_END);
    if (xell_.reports != nullptr && presents_ % 64 == 0) {
      std::array<xell_frame_report_t, 64> reports = {};
      const xell_result_t read = xell_.reports(xell_context_, reports.data());
      reshade::log::message(reshade::log::level::info, std::format("[TW DLAA helper] XeLL report at frame {} (code {})", frame, static_cast<int>(read)).c_str());
      for (const xell_frame_report_t& report : reports) {
        // Copies: the packed struct's members take no reference.
        const std::array<uint64_t, 6> times = {report.m_sim_start_ts, report.m_sim_end_ts, report.m_render_submit_start_ts,
                                               report.m_render_submit_end_ts, report.m_present_start_ts, report.m_present_end_ts};
        reshade::log::message(reshade::log::level::info, std::format("[TW DLAA helper] XeLL frame {} ns {} {} {} {} {} {}", uint32_t{report.m_frame_id}, times[0],
                                                                     times[1], times[2], times[3], times[4], times[5])
                                                             .c_str());
      }
    }
    // The next frame's sleep and simulation start (the game waits for this answer).
    if (backend_ == dlaa_bridge::FG_BACKEND_XESS) {
      marked_frame_ = frame + 1;
      xell_.sleep(xell_context_, marked_frame_);
      xell_.marker(xell_context_, marked_frame_, XELL_SIMULATION_START);
    }
#endif
    return SUCCEEDED(presented);
  }

  // Off for long, or another backend takes over: the chain, its contexts and the window gone. The next present with it on
  // makes them again.
  void FreeResources() {
    if (maker_.joinable()) maker_.join();
    window_.Hide();
    DestroyChain();
    motion_xy_.Release();
    own_motion_xy_.Release();
    haze_xy_.Release();
    window_.Close();
  }

  ~ProxyFrameGeneration12() {
    FreeResources();
    frame_.Reset();
#if defined(RENODX_XESS_FG)
    // After XeSS's context, by Intel's guide.
    if (xell_context_ != nullptr) xell_.destroy(xell_context_);
    if (xell_library_ != nullptr) FreeLibrary(xell_library_);
#endif
    if (event_ != nullptr) CloseHandle(event_);
    if (library_ != nullptr) FreeLibrary(library_);
  }

  [[nodiscard]] uint32_t Backend() const { return backend_; }
  [[nodiscard]] const std::string& Status() const { return status_; }
  // Its chain still being made on its own thread: FreeResources and the destructor would wait for it.
  [[nodiscard]] bool Making() const { return making_.load(); }
  // Shared::fg_presented: the frames it last presented per rendered frame, the most it presents here (FSR: one generated
  // frame), V-Sync.
  [[nodiscard]] uint32_t Presented() const {
    uint32_t most = 2u;
    // Without XeSS's SDK an XeSS object never starts (Initialize fails): its most stays 2, as with the SDK before a chain
    // is made.
#if defined(RENODX_XESS_FG)
    if (backend_ == dlaa_bridge::FG_BACKEND_XESS) {
      most = std::min(xefg_most_ + 1u, 255u);
    }
#endif
    return presented_ | (most << 8) | (synced_ ? 1u << 16 : 0u);
  }
  // It gave up on this device or driver (its chain could not be made, ...).
  [[nodiscard]] bool Failed() const { return failed_; }
  // Initialize makes no device any more: made (it can be lost since: Lost), or refused for good.
  [[nodiscard]] bool Settled() const { return device_ != nullptr || failed_; }
  // A GPU reset removed its device (the helper makes a new one).
  [[nodiscard]] HRESULT RemovedReason() const { return device_ ? device_->GetDeviceRemovedReason() : S_OK; }
  [[nodiscard]] bool Lost() const { return FAILED(RemovedReason()); }

 private:
  struct Slot {
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    uint64_t done = 0;
  };

  static constexpr DWORD FENCE_TIMEOUT = 10'000;
  // The chain's pictures. FSR waits for the last frame at each present: "sufficient to always specify double buffering", 33 MB less at 4K
  // [AMD: FidelityFX SDK 2.4.0 frame-interpolation-swap-chain.md "Backbuffer Count"].
  static constexpr UINT FSR_BUFFER_COUNT = 2;
  static constexpr UINT XESS_BUFFER_COUNT = 3;
  static constexpr UINT UI_TABLE = 4;  // fg_ui.cs_6_0.hlsl's descriptors: three pictures read, one written
  static constexpr uint32_t FAILED_PRESENTS_LIMIT = 60;
  // Test switch: every Present fails (fg_bridge_test: Auto moves on).
  inline static const bool TEST_PRESENT_FAILS = GetEnvironmentVariableW(L"RENODX_TW_TEST_FG_PROXY_PRESENT_FAILS", nullptr, 0) != 0;
  // Test switch: only generated frames shown, for looking at their colours.
  inline static const bool ONLY_GENERATED = GetEnvironmentVariableW(L"RENODX_TW_TEST_FG_ONLY_GENERATED", nullptr, 0) != 0;

  bool Fail(const std::string& status) {
    failed_ = true;
    status_ = status;
    // The game's own image shows, not the window's last frame.
    window_.Hide();
    return false;
  }

  // The copy queue's fence `value` signalled (the game never waits for nothing).
  void SignalOnly(uint64_t value) {
    if (!fence_ || !queue_) return;
    queue_->Wait(fence_.Get(), value);
    queue_->Signal(fence_.Get(), value + 1);
  }

  void WaitIdle() {
    if (!queue_ || !own_fence_) return;
    queue_->Signal(own_fence_.Get(), ++own_value_);
    WaitForGpuBeforeRelease(own_fence_.Get(), event_, own_value_, FENCE_TIMEOUT, "frame generation (FSR / XeSS)");
  }

  // HDR10 for an R10 chain that is not SDR; every other keeps the chain's default. A refusal is no failure: said once, as fg_d3d12.hpp's.
  void SetHdr10() {
    if (chain_format_ != DXGI_FORMAT_R10G10B10A2_UNORM || chain_sdr_) return;
    if (const HRESULT applied = chain_->SetColorSpace1(DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020); FAILED(applied) && !std::exchange(color_space_refused_, true)) {
      reshade::log::message(reshade::log::level::warning,
                            std::format("Frame generation: its swap chain did not take the HDR10 color space (0x{:08X}); the colors can be off.",
                                        static_cast<uint32_t>(applied))
                                .c_str());
    }
  }

  // Windows has no memory for a start. Not for good, a full PC empties again: made again each second, the game's own image shown until
  // then. Said once.
  void WaitForMemory() {
    const std::string waits = std::format("{} Frame Generation waits: Windows has no free memory (0x{:08X}). It starts by itself.",
                                          dlaa_bridge::FG_BACKEND_NAMES[backend_], static_cast<uint32_t>(E_OUTOFMEMORY));
    if (status_ != waits) {
      status_ = waits;
      reshade::log::message(reshade::log::level::warning, ("[TW DLAA helper] " + status_).c_str());
    }
    next_make_ = std::chrono::steady_clock::now() + std::chrono::seconds(1);
  }

  // The chain at chain_width_ x chain_height_ in chain_format_ on the window, beside the requests.
  void MakeChain() {
    make_error_.clear();
    out_of_memory_ = false;
    // Test switch: RENODX_TW_TEST_FG_STARTS_REFUSED=<n>: this process's first n starts lack memory, the first for its thread, the second
    // for its DXGI factory, the others for FSR's queues; start n + 1 goes on, start n + 2 gets a queue of a kind Windows refuses.
    static const long test_refusals = TestCallAt(L"RENODX_TW_TEST_FG_STARTS_REFUSED");
    static long test_starts = 0;
    const long test_start = (test_refusals > 0 ? ++test_starts : 0);
    const auto make = [this, test_start, window = window_.window] {
      const auto started = std::chrono::steady_clock::now();
      ComPtr<IDXGIFactory5> factory;
      if (const HRESULT factory_made = (test_start == 2 ? E_OUTOFMEMORY : CreateDXGIFactory2(0, IID_PPV_ARGS(factory.GetAddressOf()))); FAILED(factory_made)) {
        out_of_memory_ = factory_made == E_OUTOFMEMORY;
        make_error_ = std::format("Frame generation: no DXGI factory (0x{:08X})", static_cast<uint32_t>(factory_made));
      } else {
        BOOL tearing = FALSE;
        tearing_ = (SUCCEEDED(factory->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &tearing, sizeof(tearing))) && tearing) ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0;
        DXGI_SWAP_CHAIN_DESC1 desc = {
            .Width = chain_width_,
            .Height = chain_height_,
            .Format = chain_format_,
            .SampleDesc = {.Count = 1},
            .BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT,
            .BufferCount = (backend_ == dlaa_bridge::FG_BACKEND_FSR ? FSR_BUFFER_COUNT : XESS_BUFFER_COUNT),
            .Scaling = DXGI_SCALING_STRETCH,
            .SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD,
            .AlphaMode = DXGI_ALPHA_MODE_IGNORE,
            .Flags = tearing_,
        };
#if defined(RENODX_FSR_FG)
        if (backend_ == dlaa_bridge::FG_BACKEND_FSR) {
          IDXGISwapChain4* proxy = nullptr;
          ffxCreateContextDescFrameGenerationSwapChainVersionDX12 chain_version = {
              .header = {.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATIONSWAPCHAIN_VERSION_DX12},
              .version = FFX_FRAMEGENERATION_SWAPCHAIN_DX12_VERSION,
          };
          ffxCreateContextDescFrameGenerationSwapChainForHwndDX12 create_chain = {
              .header = {.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATIONSWAPCHAIN_FOR_HWND_DX12, .pNext = &chain_version.header},
              .swapchain = &proxy,
              .hwnd = window,
              .desc = &desc,
              .dxgiFactory = factory.Get(),
              .gameQueue = queue_.Get(),
          };
          std::unique_lock create_lock(rrg_create_lock, RRG_CREATE_WAIT);
          // AMD's library makes these two queues itself and uses them without a look at Windows' answer (FidelityFX SDK 2.4.0,
          // FrameInterpolationSwapchainDX12.cpp:1138-1145, :1199-1206): one refused (0x8007000E, a full PC) ends this process. So
          // Windows is asked for the same two first, both at once, and they are let go just before AMD's.
          // Only a lack of memory heals with time: at any other refusal FSR gives up, and Auto goes on to XeSS.
          // Tests only (RENODX_TW_CONTROL_DEFINES): CONTROL_FG_FSR_QUEUES_NOT_ASKED leaves the question out,
          // CONTROL_FG_EVERY_REFUSAL_WAITS waits at any refusal.
          HRESULT queues_made = S_OK;
#if !defined(CONTROL_FG_FSR_QUEUES_NOT_ASKED)
          {
            D3D12_COMMAND_QUEUE_DESC queue_desc = queue_->GetDesc();
            queue_desc.Flags = D3D12_COMMAND_QUEUE_FLAG_NONE;
            queue_desc.Priority = D3D12_COMMAND_QUEUE_PRIORITY_HIGH;
            queue_desc.NodeMask = 0;
            queue_desc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
            ComPtr<ID3D12CommandQueue> present_queue;
            queues_made = device_->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(present_queue.GetAddressOf()));
            if (SUCCEEDED(queues_made)) {
              queue_desc.Type = D3D12_COMMAND_LIST_TYPE_COMPUTE;
              if (test_start != 0 && test_start == test_refusals + 2) {
                queue_desc.Type = D3D12_COMMAND_LIST_TYPE_BUNDLE;
              }
              ComPtr<ID3D12CommandQueue> compute_queue;
              queues_made = device_->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(compute_queue.GetAddressOf()));
              if (test_start > 2 && test_start <= test_refusals) {
                queues_made = E_OUTOFMEMORY;
              }
            }
          }
#endif
#if defined(CONTROL_FG_EVERY_REFUSAL_WAITS)
          out_of_memory_ = FAILED(queues_made);
#else
          out_of_memory_ = queues_made == E_OUTOFMEMORY;
#endif
          ffxReturnCode_t made = FFX_API_RETURN_ERROR;
          if (SUCCEEDED(queues_made)) {
            made = FfxCaught([&] { return fsr_.CreateContext(&fsr_chain_, &create_chain.header, nullptr); });
          }
          if (create_lock) {
            create_lock.unlock();
          }
          if (FAILED(queues_made)) {
            make_error_ = std::format("AMD FSR Frame Generation: Windows refused its queues (0x{:08X})", static_cast<uint32_t>(queues_made));
          } else if (made != FFX_API_RETURN_OK || proxy == nullptr) {
            make_error_ = std::format("AMD FSR Frame Generation: its swap chain could not be made (code {})", made);
          } else {
            chain_.Attach(proxy);
            // HDR10 as the game's chain shows it; SDR keeps the chain's default (fg_d3d12.hpp). Its luminance range: the display's.
            SetHdr10();
            ffxCreateBackendDX12Desc create_backend = {.header = {.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12}, .device = device_.Get()};
            ffxCreateContextDescFrameGenerationVersion version = {
                .header = {.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION_VERSION, .pNext = &create_backend.header},
                .version = FFX_FRAMEGENERATION_VERSION,
            };
            ffxCreateContextDescFrameGeneration create = {
                .header = {.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION, .pNext = &version.header},
                // Depth 0 near (no DEPTH_INVERTED); DEPTH_INFINITE for an infinite far plane (src: ffx_framegeneration.h:46).
                .flags = (chain_sdr_ ? 0u : static_cast<uint32_t>(FFX_FRAMEGENERATION_ENABLE_HIGH_DYNAMIC_RANGE))
                         | (chain_infinite_far_ ? static_cast<uint32_t>(FFX_FRAMEGENERATION_ENABLE_DEPTH_INFINITE) : 0u)
                         | (details_ ? static_cast<uint32_t>(FFX_FRAMEGENERATION_ENABLE_DEBUG_CHECKING) : 0u),
                .displaySize = {.width = chain_width_, .height = chain_height_},
                .maxRenderSize = {.width = chain_width_, .height = chain_height_},
                .backBufferFormat = ffxApiGetSurfaceFormatDX12(chain_format_),
            };
            const std::unique_lock context_lock(rrg_create_lock, RRG_CREATE_WAIT);
            if (const ffxReturnCode_t started_context = FfxCaught([&] { return fsr_.CreateContext(&fsr_generation_, &create.header, nullptr); }); started_context != FFX_API_RETURN_OK) {
              make_error_ = std::format("AMD FSR Frame Generation could not start (code {})", started_context);
            }
          }
        }
#endif
#if defined(RENODX_XESS_FG)
        if (backend_ == dlaa_bridge::FG_BACKEND_XESS) {
          const xefg_swapchain_d3d12_init_params_t init = {.maxInterpolatedFrames = XEFG_SWAPCHAIN_USE_MAX_SUPPORTED_INTERPOLATED_FRAMES, .uiMode = XEFG_SWAPCHAIN_UI_MODE_AUTO};
          xefg_swapchain_properties_t properties = {};
          const xefg_swapchain_result_t made = xefg_.create(device_.Get(), &xefg_context_);
          if (made < XEFG_SWAPCHAIN_RESULT_SUCCESS) {
            make_error_ = std::format("XeSS Frame Generation could not start on this GPU or driver (code {}){}", static_cast<int>(made), intel_driver_);
          } else if (xefg_.logging(
                         xefg_context_, XEFG_SWAPCHAIN_LOGGING_LEVEL_ERROR,
                         [](const char* message, xefg_swapchain_logging_level_t, void*) { reshade::log::message(reshade::log::level::warning, message); }, nullptr);
                     xefg_.latency(xefg_context_, xell_context_) < XEFG_SWAPCHAIN_RESULT_SUCCESS) {
            make_error_ = "XeSS Frame Generation: Xe Low Latency was not taken";
          } else if (const xefg_swapchain_result_t inited = xefg_.init(xefg_context_, window, &desc, nullptr, queue_.Get(), factory.Get(), &init); inited < XEFG_SWAPCHAIN_RESULT_SUCCESS) {
            make_error_ = std::format("XeSS Frame Generation: its swap chain could not be made (code {}){}", static_cast<int>(inited), intel_driver_);
          } else if (FAILED(xefg_.chain(xefg_context_, IID_PPV_ARGS(chain_.GetAddressOf())))) {
            make_error_ = "XeSS Frame Generation: no swap chain";
          } else {
            SetHdr10();
            xefg_old_driver_ = made == XEFG_SWAPCHAIN_RESULT_WARNING_OLD_DRIVER || inited == XEFG_SWAPCHAIN_RESULT_WARNING_OLD_DRIVER;
            xefg_.properties(xefg_context_, &properties);
            xefg_most_ = std::max(properties.maxSupportedInterpolations, 1u);
            xefg_frames_ = xefg_most_;
            if (ONLY_GENERATED) xefg_.debug(xefg_context_, XEFG_SWAPCHAIN_DEBUG_FEATURE_SHOW_ONLY_INTERPOLATION, 1, nullptr);
          }
        }
#endif
      }
      make_seconds_ = std::chrono::duration<float>(std::chrono::steady_clock::now() - started).count();
      making_.store(false);
    };
    making_.store(true);
    // A full PC refuses the thread too, by an exception (std::system_error, or std::bad_alloc for its data): it would end the helper.
    try {
      if (test_start == 1) throw std::system_error(std::make_error_code(std::errc::resource_unavailable_try_again));
      maker_ = std::thread(make);
    } catch (const std::exception&) {
      making_.store(false);
      out_of_memory_ = true;
      WaitForMemory();
    }
  }

  // Its orders: FSR's generation off (which waits for its presents), its contexts, the last reference; XeSS's GPU work done,
  // the reference, its context.
  void DestroyChain() {
    WaitIdle();
#if defined(RENODX_FSR_FG)
    if (fsr_generation_ != nullptr) {
      const ffxConfigureDescFrameGeneration configure = {.header = {.type = FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATION}, .swapChain = chain_.Get()};
      FfxCaught([&] { return fsr_.Configure(&fsr_generation_, &configure.header); });
      FfxCaught([&] { return fsr_.DestroyContext(&fsr_generation_, nullptr); });
      fsr_generation_ = nullptr;
    }
    if (fsr_chain_ != nullptr) {
      FfxCaught([&] { return fsr_.DestroyContext(&fsr_chain_, nullptr); });
      fsr_chain_ = nullptr;
    }
#endif
    chain_.Reset();
#if defined(RENODX_XESS_FG)
    if (xefg_context_ != nullptr) {
      xefg_.destroy(xefg_context_);
      xefg_context_ = nullptr;
      xefg_enabled_ = false;
      xefg_composed_ = false;
    }
#endif
  }

  ComPtr<ID3D12Device> device_;
  ComPtr<ID3D12CommandQueue> queue_;
  ComPtr<ID3D12Fence> own_fence_;
  uint64_t own_value_ = 0;
  std::array<Slot, 3> slots_;
  size_t next_slot_ = 0;
  HANDLE event_ = nullptr;
  uint32_t backend_ = dlaa_bridge::FG_BACKEND_FSR;
  HMODULE library_ = nullptr;
  bool failed_ = false;
  uint32_t failed_presents_ = 0;  // in a row
  std::string status_ = "Frame generation not started";
  std::string failure_;
  std::string started_;  // how long its start took, for the status line
  std::string runtime_note_;  // XeSS: an old Visual C++ runtime (the status line)
  std::string intel_driver_;  // XeSS on an Intel GPU: the driver it needs (its refusals)
  bool details_ = false;      // Log Details at its start
  uint64_t presents_ = 0;
  uint32_t presented_ = 0;  // frames presented per rendered frame at the last status line (0: none generated)
  bool synced_ = false;     // the last present went out with V-Sync
  uint32_t version_ = 0;    // the addon's bridge version
  UINT fsr_present_count_ = 0;  // at the last status line

  // The addon's objects, FSR's copy of the HUD-less image, or the HUD's own pictures in its place (both, or none) and their pass.
  ComPtr<ID3D12Resource> frame_;
  ComPtr<ID3D12Resource> hudless_;
  ComPtr<ID3D12Resource> hudless_copy_;
  ComPtr<ID3D12Resource> hud_alpha_;  // Shared::fg_hud_alpha (null: none)
  std::array<ComPtr<ID3D12Resource>, 2> ui_;
  size_t next_ui_ = 0;  // the one the next frame writes
  ComPtr<ID3D12RootSignature> ui_signature_;
  ComPtr<ID3D12PipelineState> ui_pipeline_;
  ComPtr<ID3D12DescriptorHeap> ui_heap_;
  ComPtr<ID3D12Resource> depth_;
  ComPtr<ID3D12Resource> motion_;
  ComPtr<ID3D12Resource> own_motion_;  // Shared::fg_motion (null: none)
  ComPtr<ID3D12Resource> haze_;        // Shared::fg_haze (null: none)
  MotionXy motion_xy_;      // motion_ as frame generation takes it
  MotionXy own_motion_xy_;  // own_motion_ likewise
  MotionXy haze_xy_;        // haze_ as FSR takes it
  ComPtr<ID3D12Fence> fence_;
  UINT width_ = 0;
  UINT height_ = 0;
  DXGI_FORMAT format_ = DXGI_FORMAT_UNKNOWN;

  // The window, the proxy swap chain and what it was made for. Its maker writes the chain, the contexts, make_error_, out_of_memory_
  // and make_seconds_ (read after the join) and reads the chain_ settings, which wait for the join.
  FgWindow window_;
  ComPtr<IDXGISwapChain4> chain_;
  UINT chain_width_ = 0;
  UINT chain_height_ = 0;
  DXGI_FORMAT chain_format_ = DXGI_FORMAT_UNKNOWN;
  bool chain_sdr_ = false;
  bool color_space_refused_ = false;  // logged
  bool chain_infinite_far_ = false;  // its FSR generation context's DEPTH_INFINITE
  UINT tearing_ = 0;
  bool after_hidden_ = false;  // the next frame has no connection to the last one presented
  std::chrono::steady_clock::time_point last_time_;
  std::thread maker_;
  std::atomic<bool> making_ = false;
  std::string make_error_;
  bool out_of_memory_ = false;                         // Windows had no memory for the last start
  std::chrono::steady_clock::time_point next_make_{};  // after one: not made again before
  float make_seconds_ = 0.f;

#if defined(RENODX_FSR_FG)
  ffxFunctions fsr_ = {};
  ffxContext fsr_chain_ = nullptr;
  ffxContext fsr_generation_ = nullptr;
#endif
#if defined(RENODX_XESS_FG)
  struct {
    decltype(&xefgSwapChainD3D12CreateContext) create = nullptr;
    decltype(&xefgSwapChainD3D12InitFromSwapChainDesc) init = nullptr;
    decltype(&xefgSwapChainD3D12GetSwapChainPtr) chain = nullptr;
    decltype(&xefgSwapChainD3D12TagFrameResource) tag = nullptr;
    decltype(&xefgSwapChainTagFrameConstants) constants = nullptr;
    decltype(&xefgSwapChainSetEnabled) enable = nullptr;
    decltype(&xefgSwapChainSetPresentId) present_id = nullptr;
    decltype(&xefgSwapChainGetLastPresentStatus) status = nullptr;
    decltype(&xefgSwapChainGetProperties) properties = nullptr;
    decltype(&xefgSwapChainSetNumInterpolatedFrames) frames = nullptr;
    decltype(&xefgSwapChainSetUiCompositionState) ui_state = nullptr;
    decltype(&xefgSwapChainSetLatencyReduction) latency = nullptr;
    decltype(&xefgSwapChainSetLoggingCallback) logging = nullptr;
    decltype(&xefgSwapChainGetVersion) version = nullptr;
    decltype(&xefgSwapChainEnableDebugFeature) debug = nullptr;
    decltype(&xefgSwapChainDestroy) destroy = nullptr;
  } xefg_;
  struct {
    decltype(&xellD3D12CreateContext) create = nullptr;
    decltype(&xellSetSleepMode) mode = nullptr;
    decltype(&xellSleep) sleep = nullptr;
    decltype(&xellAddMarkerData) marker = nullptr;
    decltype(&xellDestroyContext) destroy = nullptr;
    decltype(&xellSetLoggingCallback) logging = nullptr;
    decltype(&xellGetFramesReports) reports = nullptr;  // tests only
  } xell_;
  HMODULE xell_library_ = nullptr;
  xefg_swapchain_handle_t xefg_context_ = nullptr;
  xell_context_handle_t xell_context_ = nullptr;
  bool xefg_enabled_ = false;
  bool xefg_composed_ = false;
  bool xefg_old_driver_ = false;  // Intel's warning at its start; the maker writes it, read after the join
  std::string xefg_error_;       // the refusal that needs a new start (empty: none)
  bool xefg_restarted_ = false;  // started again after one, not generating for long yet
  uint32_t xefg_most_ = 1;    // generated frames per rendered frame: the GPU's most (others than Intel's: 1)
  uint32_t xefg_frames_ = 1;  // as asked
  uint32_t frame_limit_ = 0;  // Xe Low Latency's, frames shown per second [Intel: XeLL developer guide, "XeSS-FG Support"] (0: none)
  uint32_t marked_frame_ = UINT32_MAX;  // the frame whose sleep and first markers were given
#endif
};

}  // namespace twattila::dlaa_helper
