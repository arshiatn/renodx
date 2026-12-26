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
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <filesystem>
#include <format>
#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "../dlaa_bridge.h"
#include "./fsr_create_lock.hpp"
#include "./rrg_marker.hpp"
#include "./rrg_place.hpp"
#include "./rt_rrg_constants.h"

// AMD's FSR SDK (build.ps1, as upscale_d3d12.hpp's) with its Ray Regeneration header (Kits\FidelityFX\denoisers\include, MIT by
// its docs\license.md): loaded at run time, amd_fidelityfx_loader_dx12.dll and amd_fidelityfx_denoiser_dx12.dll next to the
// helper.
#if __has_include(<ffx_denoiser.h>)
#include <dx12/ffx_api_dx12.h>
#include <ffx_api_loader.h>
#include <ffx_denoiser.h>
#define RENODX_RRG 1
#endif

#if defined(RENODX_RRG)

// AMD FSR Ray Regeneration 1.2.1 (R-2413), the default denoiser on a card that can run it (RX 9000 on, Windows 11, shader
// model 6.6: denoising.md 6), NRD always beside it. "G": Kits\FidelityFX\docs\techniques\denoising.md; "H": ffx_denoiser.h;
// "S": Samples\Denoisers\FidelityFX_Denoiser\dx12\denoiserrendermodule.cpp; "API": docs\getting-started\ffx-api.md.
// RrgLibrary: AMD's DLLs and everything slow, on one thread of its own. RrgContext: one place's passes and AMD's context for it.
namespace twattila::dlaa_helper {

static_assert(RRG_SIGNAL_AMBIENT_OCCLUSION == FFX_DENOISER_SIGNAL_AMBIENT_OCCLUSION);
static_assert(RRG_SIGNAL_DIRECT_DIFFUSE == FFX_DENOISER_SIGNAL_DIRECT_DIFFUSE);
static_assert(RRG_SIGNAL_DIRECT_SPECULAR == FFX_DENOISER_SIGNAL_DIRECT_SPECULAR);
static_assert(RRG_SIGNAL_DOMINANT_LIGHT == FFX_DENOISER_SIGNAL_DOMINANT_LIGHT_VISIBILITY);
static_assert(RRG_SIGNAL_INDIRECT_DIFFUSE == FFX_DENOISER_SIGNAL_INDIRECT_DIFFUSE);
static_assert(RRG_SIGNAL_INDIRECT_SPECULAR == FFX_DENOISER_SIGNAL_INDIRECT_SPECULAR);
static_assert(RRG_SIGNAL_SPECULAR_OCCLUSION == FFX_DENOISER_SIGNAL_SPECULAR_OCCLUSION);

inline constexpr uint32_t RRG_OK_CAN_RUN = dlaa_bridge::RT_DI_OK_RAY_REGENERATION;
inline constexpr uint32_t RRG_OK_INSIDE = dlaa_bridge::RT_DI_OK_RAY_REGENERATION_INSIDE;
inline constexpr uint32_t RRG_OK_STOPPED = dlaa_bridge::RT_DI_OK_RAY_REGENERATION_STOPPED;

inline constexpr uint32_t RRG_AMD_VENDOR = 0x1002;
// A context's first dispatches keep the marker up until the card has finished them: a card that hangs in them takes the game
// with it after the call has returned. 0: the calls alone.
inline constexpr uint32_t RRG_FIRST_FRAMES = 8;
inline constexpr uint32_t RRG_IDLE_FRAMES = 120;  // a context nobody asked for so long is given back
inline constexpr size_t RRG_MESSAGES = 16;        // different lines of AMD's kept

#if defined(RENODX_TW_RRG_TEST)
// test/tw_ray_regeneration's: what the header records, in order, and where a planted fault goes in. Never in a shipped build.
struct RrgTestHooks {
  void (*state)(ID3D12Resource* resource, D3D12_RESOURCE_STATES state) = nullptr;  // each texture AMD gets, as it is now
  void (*pass)(const char* name) = nullptr;                                        // "pack", "clear", "uav", "dispatch", ...
  void (*descs)(ffxDispatchDescHeader* head) = nullptr;                            // the whole chain, before the call
};
inline RrgTestHooks rrg_test_hooks;
inline void RrgTestPass(const char* name) {
  if (rrg_test_hooks.pass != nullptr) rrg_test_hooks.pass(name);
}
#else
inline void RrgTestPass(const char* /*name*/) {}
#endif

// AMD's own lines (G 2.2), from whatever thread calls into it. Never deleted, as rrg_create_lock.
struct RrgMessages {
  std::mutex mutex;
  std::vector<std::string> lines;
  size_t told = 0;
  uint64_t not_kept = 0;
};
inline RrgMessages& rrg_messages = *new RrgMessages;

inline void RrgMessage(uint32_t type, const wchar_t* message) {
  std::array<char, 512> text = {};
  WideCharToMultiByte(CP_UTF8, 0, message, -1, text.data(), static_cast<int>(text.size()) - 1, nullptr, nullptr);
  const std::string line = std::format("AMD {}: {}", (type == FFX_API_MESSAGE_TYPE_ERROR ? "error" : "warning"), text.data());
  const std::scoped_lock lock(rrg_messages.mutex);
  if (rrg_messages.lines.size() >= RRG_MESSAGES || std::ranges::find(rrg_messages.lines, line) != rrg_messages.lines.end()) {
    ++rrg_messages.not_kept;
  } else {
    rrg_messages.lines.push_back(line);
  }
}

// One AMD context. Its descs stay as the create call got them until it is destroyed (ffx_api.h: "Pointers passed in desc
// must remain live until ffxDestroyContext"). Made and destroyed on the library's thread alone.
struct RrgHandle {
  enum class State : uint8_t { MAKING, READY, REFUSED, GONE };
  Microsoft::WRL::ComPtr<ID3D12Device> device;
  ffxOverrideVersion pinned = {};
  ffxCreateBackendDX12Desc backend = {};
  ffxCreateContextDescDenoiser create = {};
  ffxContext context = nullptr;
  std::atomic<State> state = State::MAKING;
};

// A context's signals in the log's and the status line's words: a tester's log is all we get from an AMD card.
inline std::string RrgSignalWords(uint32_t signals, uint32_t checkerboard) {
  return (checkerboard != 0 ? std::format("signals {}, checkerboard {}", signals, checkerboard) : std::format("signals {}", signals));
}

// Our three passes of one place, made on the library's thread: `state` (READY or REFUSED) is stored last.
struct RrgPrograms {
  Microsoft::WRL::ComPtr<ID3D12RootSignature> root;
  std::array<Microsoft::WRL::ComPtr<ID3D12PipelineState>, 3> pipelines;  // at RrgContext's PACK, CHECK, FINISH
  std::atomic<RrgHandle::State> state = RrgHandle::State::MAKING;
};

// AMD's DLLs, one a process: it outlives ray tracing's scenes and is never deleted (its thread is not joined: AMD's code may
// hang in it). No caller waits for it but DropDevice's.
class RrgLibrary {
 public:
  template <typename T>
  using ComPtr = Microsoft::WRL::ComPtr<T>;

  struct Setup {
    std::filesystem::path folder;  // the DLLs'
    std::filesystem::path marker;  // RrgMarker::FILE_NAME in the helper's folder
    uint64_t helper_version = 0;
    uint64_t session = 0;  // the game's run (RrgMarker::Open)
    bool details = false;  // Log Details: AMD's own validation in every context
  };
  // `word`: rt_di_ok in the block the add-on reads (null: none does), for RRG_OK_INSIDE as AMD's code is entered.
  RrgLibrary(Setup setup, volatile LONG* word) : setup_(std::move(setup)), word_(word) {
    std::thread([this] { Work(); }).detach();
  }
  RrgLibrary(const RrgLibrary&) = delete;
  RrgLibrary& operator=(const RrgLibrary&) = delete;

  // Whether AMD's Ray Regeneration runs on this device; the answer comes by Bits. Each new device of ray tracing's asks once.
  void Ask(const ComPtr<ID3D12Device>& device, IDXGIAdapter* adapter) {
    can_run_ = false;  // the last device's answer
    Post(device.Get(), [this, device, adapter = ComPtr<IDXGIAdapter>(adapter)] {
      const std::string why = Start(device.Get(), adapter.Get());
      can_run_ = why.empty();
      if (!why.empty()) Say("AMD FSR Ray Regeneration is off: " + why, true);
    });
  }

  [[nodiscard]] uint32_t Bits() const { return (can_run_ ? RRG_OK_CAN_RUN : 0u) | (stopped_ ? RRG_OK_STOPPED : 0u); }
  [[nodiscard]] bool CanRun() const { return can_run_ && !stopped_ && !session_off_; }
  // Why it does not run (empty: it does, or nobody knows yet), for the page's status line.
  [[nodiscard]] std::string Reason() {
    const std::scoped_lock lock(report_mutex_);
    return reason_;
  }
  // The log's lines since the last call.
  [[nodiscard]] std::vector<std::string> TakeReport() {
    std::vector<std::string> lines;
    {
      const std::scoped_lock lock(report_mutex_);
      lines.swap(report_);
    }
    const std::scoped_lock lock(rrg_messages.mutex);
    for (; rrg_messages.told < rrg_messages.lines.size(); ++rrg_messages.told) lines.push_back(rrg_messages.lines[rrg_messages.told]);
    return lines;
  }
  void Say(const std::string& line, bool is_reason = false) {
    const std::scoped_lock lock(report_mutex_);
    if (is_reason) {
      reason_ = line;
    }
    report_.push_back(line);
  }

  // The block goes: nothing of it is written after this.
  void DropWord() {
    const std::scoped_lock lock(mark_mutex_);
    word_ = nullptr;
  }

  // The helper ends by itself (the game is gone, the card is not lost), a start or a context's first frames perhaps still
  // running: they were not stopped, and nothing is counted after this.
  void EndsOrdinarily() {
    const std::scoped_lock lock(mark_mutex_);
    ended_ = true;
    if (marker_.Opened()) {
      marker_.EndedHere();
    }
  }

  // Around every call into AMD's denoiser: the marker's count of `step` and RRG_OK_INSIDE stand while one lives.
  class Inside {
   public:
    Inside(RrgLibrary* library, RrgStep step) : library_(library), step_(step) { library_->Raise(step_); }
    Inside(const Inside&) = delete;
    Inside& operator=(const Inside&) = delete;
    ~Inside() { library_->Lower(step_); }

   private:
    RrgLibrary* library_;
    RrgStep step_;
  };

  // A context of `size` for `signals`, those in `checkerboard` at half rate, made on the library's thread: its state says when.
  std::shared_ptr<RrgHandle> Create(const ComPtr<ID3D12Device>& device, const std::array<uint32_t, 2>& size, uint32_t signals,
                                    uint32_t checkerboard) {
    auto handle = std::make_shared<RrgHandle>();
    handle->device = device;
    handle->backend = {.header = {.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12}, .device = device.Get()};
    handle->create = {
        .header = {.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_DENOISER, .pNext = &handle->backend.header},
        .version = FFX_DENOISER_VERSION,
        .maxRenderSize = {.width = size[0], .height = size[1]},  // [OURS: the exact size, the textures' (S:722: the output's)]
        .signalFlags = signals,
        .checkerboardSignalFlags = checkerboard,
        .flags = (setup_.details ? static_cast<uint32_t>(FFX_DENOISER_ENABLE_VALIDATION) : 0u),
    };
    {
      const std::scoped_lock lock(jobs_mutex_);
      handles_.push_back(handle);
    }
    Post(device.Get(), [this, handle] { Make(handle.get()); });
    return handle;
  }

  // `programs`' pipelines from `codes`, whose bytes stay (the helper's own): its state says when.
  void MakePrograms(const ComPtr<ID3D12Device>& device, const std::shared_ptr<RrgPrograms>& programs, const std::array<D3D12_SHADER_BYTECODE, 3>& codes) {
    Post(device.Get(), [device, programs, codes] {
      bool made = true;
      for (size_t index = 0; index < codes.size(); ++index) {
        const D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {.pRootSignature = programs->root.Get(), .CS = codes[index]};
        made = made && SUCCEEDED(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(programs->pipelines[index].GetAddressOf())));
      }
      programs->state = (made ? RrgHandle::State::READY : RrgHandle::State::REFUSED);
    });
  }

  // `handle` and `objects` go once `fence` has passed `value` (null: at once); the caller goes on (G 2.7: the graphics card
  // must be done with them).
  void Destroy(const std::shared_ptr<RrgHandle>& handle, const std::vector<ComPtr<IUnknown>>& objects, const ComPtr<ID3D12Device>& device,
               const ComPtr<ID3D12Fence>& fence, uint64_t value) {
    if (!handle && objects.empty()) return;
    Post(device.Get(), [this, waiting = Waiting{.handle = handle, .objects = objects, .device = device, .fence = fence, .value = value}] {
      waiting_.push_back(waiting);
    });
  }

  // One of a context's first dispatches is about to be recorded; it is done on the card at `value`.
  void FirstFrame(const ComPtr<ID3D12Device>& device, const ComPtr<ID3D12Fence>& fence, uint64_t value) {
    Raise(RrgStep::FIRST_FRAMES);
    Post(
        device.Get(),
        [this, waiting = Waiting{.device = device, .fence = fence, .value = value, .first_frame = true}] {
          waiting_.push_back(waiting);
          marker_.Flush();
        },
        true);
  }

  // Refusals last until the player moves the row (Forgive): NRD draws the place, one line says so.
  void Refuse(RrgPlaceKind place, const std::string& why) {
    if (refused_[static_cast<size_t>(place)].exchange(true)) return;
    forgiven_ = false;
    Say(std::format("AMD FSR Ray Regeneration is off for {}: {}. NRD denoises it.", RRG_PLACE_NAMES[static_cast<size_t>(place)], why), true);
  }
  // A context AMD did not make, or no memory for its textures: another size or signal set may do.
  void RefuseSize(const std::array<uint32_t, 2>& size, uint32_t signals, uint32_t checkerboard, const std::string& why) {
    {
      const std::scoped_lock lock(report_mutex_);
      const SizeKey key = {size[0], size[1], signals, checkerboard};
      if (std::ranges::find(refused_sizes_, key) != refused_sizes_.end()) return;
      refused_sizes_.push_back(key);
    }
    forgiven_ = false;
    Say(std::format("AMD FSR Ray Regeneration is off at {} x {} ({}): {}. NRD denoises.", size[0], size[1], RrgSignalWords(signals, checkerboard), why), true);
  }
  [[nodiscard]] bool Refused(RrgPlaceKind place, const std::array<uint32_t, 2>& size, uint32_t signals, uint32_t checkerboard) {
    if (refused_[static_cast<size_t>(place)]) return true;
    if (forgiven_) return false;
    const std::scoped_lock lock(report_mutex_);
    return std::ranges::find(refused_sizes_, SizeKey{size[0], size[1], signals, checkerboard}) != refused_sizes_.end();
  }
  // Each trace request with RrgAsk::row_moved: what was refused may be asked again when the row comes back. Not what the
  // marker holds against loading AMD's DLLs, nor a scene lost in this session.
  void Forgive() {
    if (forgiven_.exchange(true)) return;
    for (auto& refused : refused_) refused = false;
    {
      const std::scoped_lock lock(report_mutex_);
      refused_sizes_.clear();
      if (!session_off_) {
        reason_.clear();
      }
    }
    stopped_ = false;
    {
      const std::scoped_lock lock(mark_mutex_);
      if (marker_.Opened()) {
        marker_.Forgive();
      }
    }
    Post(nullptr, [this] {
      if (marker_.Opened()) {
        marker_.Flush();
      }
    });
  }

  // Ray tracing's scene was lost (`how`: the card removed, a request not recorded, a stall) with a dispatch of AMD's in the
  // work that failed or never ended: NRD for this session, and for good where RrgMarker::Lost says so (`counts`: not a stall on
  // a live device, whose queue waits for the game's own fence before AMD's work even starts).
  void SceneLost(ID3D12Device* device, const std::string& how, bool first_frames, uint32_t code, bool counts) {
    session_off_ = true;
    if (counts) {
      const std::scoped_lock lock(mark_mutex_);
      if (marker_.Lost(first_frames, code)) {
        stopped_ = true;
        forgiven_ = false;
      }
    }
    Say(std::format("AMD FSR Ray Regeneration is off for this session: {} with its work in it{}. NRD denoises.", how,
                    (first_frames ? ", in its first frames" : "")),
        true);
    Post(nullptr, [this, device, counts] {
      // What that work would have signalled may never come. A stall's mark stands till this helper ends: where Windows waits
      // longer for the card than the scene does, the reset that takes the game along comes after it.
      std::erase_if(waiting_, [&](const Waiting& waiting) {
        if (!waiting.first_frame || waiting.device.Get() != device) return false;
        if (counts) {
          Lower(RrgStep::FIRST_FRAMES);
        }
        return true;
      });
      marker_.Flush();
    });
  }

  // Every context, job and reference of a removed device goes now: while anything holds one no new device can be made. After
  // the scene's own end (RrgContext::Release). False: AMD's code did not come back within `limit`; only another process can
  // go on.
  [[nodiscard]] bool DropDevice(ID3D12Device* device, std::chrono::milliseconds limit = std::chrono::seconds{5}) {
    struct Done {
      std::mutex mutex;
      std::condition_variable changed;
      bool done = false;
    };
    const auto done = std::make_shared<Done>();
    {
      const std::scoped_lock lock(jobs_mutex_);
      std::erase_if(jobs_, [&](const Job& job) {
        if (job.device != device) return false;
        if (job.first_frame) {
          Lower(RrgStep::FIRST_FRAMES);
        }
        return true;
      });
      jobs_.push_front({.run = [this, device, done] {
        std::vector<std::shared_ptr<RrgHandle>> handles;
        {
          const std::scoped_lock handles_lock(jobs_mutex_);
          std::erase_if(handles_, [&](const std::shared_ptr<RrgHandle>& handle) {
            if (handle->device.Get() != device) return false;
            handles.push_back(handle);
            return true;
          });
        }
        for (const auto& handle : handles) End(handle.get());
        std::erase_if(waiting_, [&](const Waiting& waiting) {
          if (waiting.device.Get() != device) return false;
          if (waiting.first_frame) {
            Lower(RrgStep::FIRST_FRAMES);
          }
          return true;
        });
        const std::scoped_lock done_lock(done->mutex);
        done->done = true;
        done->changed.notify_all();
      }});
    }
    jobs_changed_.notify_one();
    std::unique_lock lock(done->mutex);
    return done->changed.wait_for(lock, limit, [&] { return done->done; });
  }

  // Once CanRun.
  [[nodiscard]] const ffxFunctions& Functions() const { return functions_; }

 private:
  using SizeKey = std::array<uint32_t, 4>;
  struct Job {
    ID3D12Device* device = nullptr;  // whose it is, for DropDevice alone
    std::function<void()> run;
    bool first_frame = false;  // it answers for one count of FIRST_FRAMES
  };
  struct Waiting {
    std::shared_ptr<RrgHandle> handle;
    std::vector<ComPtr<IUnknown>> objects;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12Fence> fence;
    uint64_t value = 0;
    bool first_frame = false;
  };

  void Post(ID3D12Device* device, std::function<void()> run, bool first_frame = false) {
    {
      const std::scoped_lock lock(jobs_mutex_);
      jobs_.push_back({.device = device, .run = std::move(run), .first_frame = first_frame});
    }
    jobs_changed_.notify_one();
  }

  void Work() {
    for (;;) {
      Job job;
      {
        std::unique_lock lock(jobs_mutex_);
        const auto some = [this] { return !jobs_.empty(); };
        if (waiting_.empty()) {
          jobs_changed_.wait(lock, some);
        } else {
          jobs_changed_.wait_for(lock, std::chrono::milliseconds{10}, some);
        }
        if (!jobs_.empty()) {
          job = std::move(jobs_.front());
          jobs_.pop_front();
        }
      }
      if (job.run) {
        job.run();
      }
      job = {};
      std::erase_if(waiting_, [this](const Waiting& waiting) {
        const uint64_t completed = (waiting.fence ? waiting.fence->GetCompletedValue() : UINT64_MAX);
        if (completed < waiting.value) return false;
        if (waiting.first_frame) {
          // A removed device's fence reads all ones: its first frames did not end well. SceneLost or DropDevice takes them.
          if (completed == UINT64_MAX) return false;
          Lower(RrgStep::FIRST_FRAMES);
        } else if (waiting.handle) {
          End(waiting.handle.get());
          const std::scoped_lock lock(jobs_mutex_);
          std::erase(handles_, waiting.handle);
        }
        return true;
      });
    }
  }

  void Raise(RrgStep step) {
    const std::scoped_lock lock(mark_mutex_);
    if (!ended_) {
      marker_.Raise(step);
    }
    if (inside_++ == 0 && word_ != nullptr) {
      InterlockedOr(word_, static_cast<LONG>(RRG_OK_INSIDE));
    }
  }
  void Lower(RrgStep step) {
    const std::scoped_lock lock(mark_mutex_);
    if (!ended_) {
      marker_.Lower(step);
    }
    if (--inside_ == 0 && word_ != nullptr) {
      InterlockedAnd(word_, ~static_cast<LONG>(RRG_OK_INSIDE));
    }
  }

  // The gate, in this order, on the library's thread; empty: it can run.
  std::string Start(ID3D12Device* device, IDXGIAdapter* adapter) {
    DXGI_ADAPTER_DESC identity = {};
    adapter->GetDesc(&identity);
    adapter->QueryInterface(IID_PPV_ARGS(adapter_.ReleaseAndGetAddressOf()));
    if (!marker_.Opened()) {
      LARGE_INTEGER driver = {};
      adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &driver);
      std::string error;
      {
        const std::scoped_lock lock(mark_mutex_);
        if (!marker_.Open(setup_.marker, static_cast<uint64_t>(driver.QuadPart), setup_.helper_version, setup_.session, &error)) return error;
      }
      if (const RrgStep verdict = marker_.Verdict(); verdict != RrgStep::NONE) {
        stopped_ = true;
        forgiven_ = false;
        Say(std::format("AMD FSR Ray Regeneration stopped an earlier run in {} (code {}).", RRG_STEP_NAMES[static_cast<size_t>(verdict)], marker_.VerdictCode()), true);
      }
    }
    if (marker_.LoadStopped()) return "its library stopped an earlier run while it started; another driver or helper version tries it again";
    OSVERSIONINFOW windows = {.dwOSVersionInfoSize = sizeof(windows)};
    using RtlGetVersion = LONG(WINAPI*)(OSVERSIONINFOW*);
    reinterpret_cast<RtlGetVersion>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"))(&windows);
    if (windows.dwBuildNumber < 22000) return "it needs Windows 11";
    D3D12_FEATURE_DATA_SHADER_MODEL shader_model = {.HighestShaderModel = D3D_SHADER_MODEL_6_6};
    if (FAILED(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &shader_model, sizeof(shader_model)))
        || shader_model.HighestShaderModel < D3D_SHADER_MODEL_6_6) {
      return "it needs shader model 6.6";
    }
    if (functions_.Dispatch == nullptr) {
      const std::filesystem::path loader = setup_.folder / L"amd_fidelityfx_loader_dx12.dll";
      for (const std::filesystem::path& file : {loader, setup_.folder / L"amd_fidelityfx_denoiser_dx12.dll"}) {
        std::error_code error;
        if (!std::filesystem::exists(file, error)) return file.filename().string() + " is not next to the helper";
      }
      const std::scoped_lock lock(rrg_create_lock);
      const Inside inside(this, RrgStep::LOAD);
      marker_.Flush();
      const HMODULE module = LoadLibraryExW(loader.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
      if (module == nullptr) return std::format("amd_fidelityfx_loader_dx12.dll did not load (error {})", GetLastError());
      mock_ = GetProcAddress(module, "RenodxMockLoader") != nullptr;
      ffxFunctions functions = {};
      ffxLoadFunctions(&functions, module);
      if (functions.CreateContext == nullptr || functions.DestroyContext == nullptr || functions.Configure == nullptr || functions.Query == nullptr
          || functions.Dispatch == nullptr) {
        return "amd_fidelityfx_loader_dx12.dll is not the expected one";
      }
      functions_ = functions;
    }
    // Its messages first (S:374-394, before its query): they say why a card or driver has no version.
    if (!configured_ && (identity.VendorId == RRG_AMD_VENDOR || mock_)) {
      configured_ = true;
      const std::scoped_lock lock(rrg_create_lock);
      const Inside inside(this, RrgStep::CONFIGURE);
      marker_.Flush();
      const ffxConfigureDescGlobalDebug debug = {
          .header = {.type = FFX_API_CONFIGURE_DESC_TYPE_GLOBALDEBUG},
          .effectId = FFX_API_EFFECT_ID_DENOISER,
          .fpMessage = &RrgMessage,
          .debugLevel = FFX_API_CONFIGURE_GLOBALDEBUG_LEVEL_VERBOSE,
      };
      if (const ffxReturnCode_t code = FfxCaught([&] { return functions_.Configure(nullptr, &debug.header); }); code != FFX_API_RETURN_OK) {
        Say(std::format("AMD FSR Ray Regeneration: its messages are not logged (code {})", code));
      }
    }
    // G 2.3. Names and ids of one call, copied at once (API "Version selection").
    std::string versions;
    {
      const std::scoped_lock lock(rrg_create_lock);
      const Inside inside(this, RrgStep::QUERY);
      marker_.Flush();
      uint64_t count = 0;
      ffxQueryDescGetVersions query = {
          .header = {.type = FFX_API_QUERY_DESC_TYPE_GET_VERSIONS},
          .createDescType = FFX_API_EFFECT_ID_DENOISER,
          .device = device,
          .outputCount = &count,
      };
      if (const ffxReturnCode_t code = FfxCaught([&] { return functions_.Query(nullptr, &query.header); }); code != FFX_API_RETURN_OK) {
        return std::format("its query failed (code {})", code);
      }
      if (count == 0) return "this graphics card or driver has none (AMD: Radeon RX 9000 or later)";
      std::vector<uint64_t> ids(count);
      std::vector<const char*> names(count);
      query.versionIds = ids.data();
      query.versionNames = names.data();
      if (const ffxReturnCode_t code = FfxCaught([&] { return functions_.Query(nullptr, &query.header); }); code != FFX_API_RETURN_OK || count == 0) {
        return std::format("its versions' query failed (code {})", code);
      }
      // API "Driver-provided versions": the driver's own carry a trailing " *"; without an override the newest runs.
      bool drivers_own = false;
      shipped_version_ = 0;
      for (size_t index = 0; index < std::min<size_t>(count, ids.size()); ++index) {
        const std::string name = (names[index] != nullptr ? names[index] : "?");
        versions += (index == 0 ? "" : ", ") + name;
        if (name.ends_with(" *")) {
          drivers_own = true;
        } else if (shipped_version_ == 0) {
          shipped_version_ = ids[index];
        }
      }
      if (!drivers_own) {
        shipped_version_ = 0;
      }
    }
    if (identity.VendorId != RRG_AMD_VENDOR && !mock_) return std::format("no AMD graphics card (its query named {})", versions);
    marker_.Flush();
    Say("AMD FSR Ray Regeneration can run: " + versions);
    return {};
  }

  // The library's thread.
  void Make(RrgHandle* handle) {
    const std::array<uint32_t, 2> size = {handle->create.maxRenderSize.width, handle->create.maxRenderSize.height};
    ffxReturnCode_t code = FFX_API_RETURN_OK;
    std::string version = "?";
    std::string no_room;
    const auto started = std::chrono::steady_clock::now();
    {
      const std::scoped_lock lock(rrg_create_lock);
      const Inside inside(this, RrgStep::CREATE);
      marker_.Flush();
      FfxApiEffectMemoryUsage memory = {};
      ffxQueryDescDenoiserGetGPUMemoryUsage usage = {
          .header = {.type = FFX_API_QUERY_DESC_TYPE_DENOISER_GPU_MEMORY_USAGE},
          .device = handle->device.Get(),
          .maxRenderSize = handle->create.maxRenderSize,
          .signalFlags = handle->create.signalFlags,
          .checkerboardSignalFlags = handle->create.checkerboardSignalFlags,
          .flags = handle->create.flags,
          .gpuMemoryUsage = &memory,
      };
      // What it will need, asked without a context as AMD does before its create (G 3.2.5, S:803-823). More than Windows leaves this
      // process: not made. No answer of either: made, as nothing speaks against it.
      DXGI_QUERY_VIDEO_MEMORY_INFO video = {};
      if (adapter_ && SUCCEEDED(adapter_->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &video))
          && FfxCaught([&] { return functions_.Query(nullptr, &usage.header); }) == FFX_API_RETURN_OK) {
        const uint64_t room = (video.Budget > video.CurrentUsage ? video.Budget - video.CurrentUsage : 0);
        const std::string need = std::format("it needs {} MB of the graphics card's memory, {} MB are free", memory.totalUsageInBytes >> 20, room >> 20);
        Say(std::format("AMD FSR Ray Regeneration at {} x {} ({}): {}", size[0], size[1],
                        RrgSignalWords(handle->create.signalFlags, handle->create.checkerboardSignalFlags), need));
        if (memory.totalUsageInBytes > room) {
          no_room = need;
        }
      }
      if (no_room.empty()) {
        code = FfxCaught([&] { return functions_.CreateContext(&handle->context, &handle->create.header, nullptr); });
      }
      // The default version (the driver's, where it is newer) may refuse what the shipped one takes: once more, pinned to that
      // (API: "pins the application to its own implementation").
      if (no_room.empty() && (code != FFX_API_RETURN_OK || handle->context == nullptr) && shipped_version_ != 0) {
        Say(std::format("AMD FSR Ray Regeneration: its default version did not start (code {}), the shipped one is tried", code));
        handle->context = nullptr;
        handle->pinned = {.header = {.type = FFX_API_DESC_TYPE_OVERRIDE_VERSION}, .versionId = shipped_version_};
        handle->backend.header.pNext = &handle->pinned.header;
        code = FfxCaught([&] { return functions_.CreateContext(&handle->context, &handle->create.header, nullptr); });
      }
      if (code == FFX_API_RETURN_OK && handle->context != nullptr) {
        ffxQueryGetProviderVersion provider = {.header = {.type = FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION}};
        if (FfxCaught([&] { return functions_.Query(&handle->context, &provider.header); }) == FFX_API_RETURN_OK && provider.versionName != nullptr) {
          version = provider.versionName;
        }
        memory = {};
        const bool known = FfxCaught([&] { return functions_.Query(&handle->context, &usage.header); }) == FFX_API_RETURN_OK;
        version += (known ? std::format(", {:.0f} MB", static_cast<double>(memory.totalUsageInBytes) / 1048576.) : ", its memory unknown");
        // What it runs with, as nothing is set here (G 2.6; the sample asks too, S:1272-1290). A light above the maximum
        // radiance is cut.
        for (const auto& [key, name] : std::initializer_list<std::pair<uint64_t, const char*>>{
                 {FFX_API_CONFIGURE_DENOISER_KEY_MAX_RADIANCE, "largest light"},
                 {FFX_API_CONFIGURE_DENOISER_KEY_RADIANCE_CLIP_STD_K, "light clip"},
                 {FFX_API_CONFIGURE_DENOISER_KEY_STABILITY_BIAS, "stability"},
                 {FFX_API_CONFIGURE_DENOISER_KEY_DISOCCLUSION_THRESHOLD, "disocclusion"},
                 {FFX_API_CONFIGURE_DENOISER_KEY_CROSS_BILATERAL_NORMAL_STRENGTH, "normals"},
                 {FFX_API_CONFIGURE_DENOISER_KEY_GAUSSIAN_KERNEL_RELAXATION, "kernel"}}) {
          float value = 0.f;
          ffxQueryDescDenoiserGetDefaultKeyValue question = {
              .header = {.type = FFX_API_QUERY_DESC_TYPE_DENOISER_GET_DEFAULT_KEYVALUE}, .key = key, .count = 1, .data = &value};
          const bool answered = FfxCaught([&] { return functions_.Query(&handle->context, &question.header); }) == FFX_API_RETURN_OK;
          version += (answered ? std::format(", {} {}", name, value) : std::format(", {} unknown", name));
        }
      }
    }
    marker_.Flush();
    if (code == FFX_API_RETURN_OK && handle->context != nullptr) {
      Say(std::format("AMD FSR Ray Regeneration {} started at {} x {} ({}) in {:.1f} s", version, size[0], size[1],
                      RrgSignalWords(handle->create.signalFlags, handle->create.checkerboardSignalFlags),
                      std::chrono::duration<float>(std::chrono::steady_clock::now() - started).count()));
      handle->state = RrgHandle::State::READY;
    } else {
      handle->context = nullptr;
      std::string why = no_room;
      if (why.empty()) {
        why = (code == FFX_API_RETURN_OK ? "it made no context" : std::format("it could not start (code {})", code));
      }
      RefuseSize(size, handle->create.signalFlags, handle->create.checkerboardSignalFlags, why);
      handle->state = RrgHandle::State::REFUSED;
    }
  }

  // The library's thread.
  void End(RrgHandle* handle) {
    handle->state = RrgHandle::State::GONE;
    if (handle->context != nullptr) {
      const Inside inside(this, RrgStep::DESTROY);
      if (const ffxReturnCode_t code = FfxCaught([&] { return functions_.DestroyContext(&handle->context, nullptr); }); code != FFX_API_RETURN_OK) {
        Say(std::format("AMD FSR Ray Regeneration: a context did not end cleanly (code {})", code));
      }
      handle->context = nullptr;
    }
    handle->backend.device = nullptr;
    handle->device.Reset();
    const std::scoped_lock lock(rrg_messages.mutex);
    if (rrg_messages.not_kept != 0) {
      Say(std::format("AMD: {} more lines, known or past the first {}", std::exchange(rrg_messages.not_kept, 0), RRG_MESSAGES));
    }
  }

  const Setup setup_;

  std::mutex mark_mutex_;  // marker_'s counts, ended_, inside_ and word_ are one thing
  RrgMarker marker_;
  bool ended_ = false;
  uint32_t inside_ = 0;
  volatile LONG* word_ = nullptr;

  std::mutex jobs_mutex_;  // with a condition variable
  std::condition_variable jobs_changed_;
  std::deque<Job> jobs_;
  std::vector<std::shared_ptr<RrgHandle>> handles_;  // every context not ended

  std::mutex report_mutex_;
  std::vector<std::string> report_;
  std::string reason_;
  std::vector<SizeKey> refused_sizes_;

  std::array<std::atomic<bool>, RRG_PLACES> refused_ = {};
  std::atomic<bool> forgiven_ = true;  // nothing stands that Forgive would clear
  std::atomic<bool> can_run_ = false;
  std::atomic<bool> stopped_ = false;
  std::atomic<bool> session_off_ = false;

  // The library's thread's; functions_ is read by others once can_run_ says so.
  ffxFunctions functions_ = {};
  ComPtr<IDXGIAdapter3> adapter_;  // the last device's, for its free memory
  uint64_t shipped_version_ = 0;  // where the driver brings a version of its own too
  bool mock_ = false;
  bool configured_ = false;
  std::vector<Waiting> waiting_;
};

struct RrgTexture {
  Microsoft::WRL::ComPtr<ID3D12Resource> resource;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
};

inline bool RrgMakeTexture(ID3D12Device* device, const std::array<uint32_t, 2>& size, DXGI_FORMAT format, RrgTexture* texture) {
  const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
  const D3D12_RESOURCE_DESC desc = {
      .Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
      .Width = size[0],
      .Height = size[1],
      .DepthOrArraySize = 1,
      .MipLevels = 1,
      .Format = format,
      .SampleDesc = {.Count = 1},
      .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS,
  };
  *texture = {.format = format};
  return SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, nullptr,
                                                   IID_PPV_ARGS(texture->resource.GetAddressOf())));
}

// What a dispatch gets beside its signals, packed (rt_rrg_constants.h u0-u4; H linearDepth .. diffuseAlbedo): one set for every
// place of a size, written anew by each. After an error of AMD's its states are unknown (its backend puts them back only at
// the end of a good dispatch: ffx_dx12.cpp UnregisterResourcesDX12), so nothing may use it again.
struct RrgSet {
  static constexpr std::array<DXGI_FORMAT, 5> FORMATS = {DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R10G10B10A2_UNORM,
                                                         DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM};
  static constexpr size_t DEPTH = 0;
  static constexpr size_t MOTION = 1;
  static constexpr size_t NORMALS = 2;
  static constexpr size_t SPECULAR_ALBEDO = 3;
  static constexpr size_t DIFFUSE_ALBEDO = 4;
  std::array<RrgTexture, FORMATS.size()> textures;
  // The last use's, whichever place's: one that shares the set may go without ever having used it.
  Microsoft::WRL::ComPtr<ID3D12Fence> fence;
  uint64_t value = 0;
  bool spoiled = false;
};

// Ray tracing's scene's: the sets by size.
class RrgSets {
 public:
  // Null: no memory (`no_memory`), or this size's was spoiled in this frame (NRD draws every place of it; the next frame gets
  // a new one).
  std::shared_ptr<RrgSet> Get(ID3D12Device* device, const std::array<uint32_t, 2>& size, uint32_t frame, bool* no_memory) {
    Entry& entry = entries_[size];
    if (entry.spoiled && entry.spoiled_frame == frame) return nullptr;
    std::shared_ptr<RrgSet> set = entry.set.lock();
    if (set) return set;
    set = std::make_shared<RrgSet>();
    for (size_t index = 0; index < set->textures.size(); ++index) {
      if (!RrgMakeTexture(device, size, RrgSet::FORMATS[index], &set->textures[index])) {
        *no_memory = true;
        return nullptr;
      }
    }
    entry = {.set = set};
    return set;
  }
  void Spoil(const std::array<uint32_t, 2>& size, uint32_t frame) { entries_[size] = {.spoiled = true, .spoiled_frame = frame}; }

 private:
  struct Entry {
    std::weak_ptr<RrgSet> set;
    bool spoiled = false;
    uint32_t spoiled_frame = 0;
  };
  std::map<std::array<uint32_t, 2>, Entry> entries_;
};

struct RrgShaders {
  D3D12_SHADER_BYTECODE pack;
  D3D12_SHADER_BYTECODE finish;
  D3D12_SHADER_BYTECODE check;
};

// A texture of the caller's as it is now; a pass finds it readable or writable and it is left as it was.
struct RrgView {
  ID3D12Resource* resource = nullptr;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
};

// What Begin needs to say who draws. The pointers are read in the call alone.
struct RrgAsk {
  uint32_t frame = 0;
  bool asked = false;                 // AMD is to draw this place in this request (RrgLibrary::CanRun is asked here)
  // TRACE: the trace request came without RT_SCENE_RAY_REGENERATION, i.e. the player moved the row: what stopped or was refused
  // may be asked again when it comes back. Never for a request that only holds no signal of the place or whose settings leave
  // it to NRD: `asked` alone is false then.
  bool row_moved = false;
  bool on_nrd = false;                // RrgFrame's: no guides, no sun direction yet
  bool cut = false;                   // RrgFrame's
  std::array<uint32_t, 2> size = {};  // the place's grid
  uint32_t signals = 0;               // RRG_SIGNAL_*, by the settings, never by one frame's content (G 2.5)
  uint32_t checkerboard = 0;          // those of them traced at half rate, AMD's checkerboard (G 2.5.1), by the settings too
  const float* view_projection = nullptr;           // the camera registers, world units, with the jitter or without
  const float* previous_view_projection = nullptr;  // null: unknown, which is a cut
  std::array<float, 4> eye = {};                    // what this frame's positions are from (dlaa_bridge.h rt_eye); w 0: the map's origin
  float metres_per_unit = 1.f;
};

struct RrgRequest {
  ID3D12GraphicsCommandList* list = nullptr;
  UINT slot = 0;  // of RrgContext::SLOTS: its descriptors, constants and readback, whose last use the card has done
  Microsoft::WRL::ComPtr<ID3D12Fence> fence;
  uint64_t value = 0;  // the fence's once this list is done
  std::array<uint32_t, 2> render_size = {};
  uint32_t scale = 1;                // render pixels a texel of the grid
  float first_range = 0.f;           // BOUNCE
  std::array<float, 2> jitter = {};  // render pixels, x right, y down: what the depth was drawn with and view_projection does not hold
  RrgJitter jitter_mode = RrgJitter::PIXELS;
  // ReShade.ini RayRegenerationView=1: AMD gets a view that looks along -z (its projection, depth and depth change with it),
  // as its sample's does (gbufferps.hlsl: the depth change is (-Prev.w) - (-Cur.w)); 0: along +z, the game's own and the guide's
  // (denoising.md 5.2.1 "Assuming camera looks along the +Z axis": prev.w - cur.w). Expected, never
  // seen (no AMD card): the wrong one shows in reflections while the camera moves, not with a still one or in the self-check.
  bool view_down_z = false;
  std::array<float, 3> toward_sun = {};  // unit length
  std::array<float, 3> sun_light = {1.f, 1.f, 1.f};
  float sun_cone = 0.f;            // the tangent of the sun's angular radius, the rays' own
  uint32_t flags = 0;              // RRG_GAME_MOTION, _GUIDES, _LOBE_GUIDE, _SQUARED_LOBE, _REFLECT_MATERIAL
  RrgView positions;               // t1
  RrgView sun;                     // t2
  std::array<RrgView, 9> inputs;   // the pack's t40-t48
  std::array<RrgView, 2> written;  // the finish's u0 / u1
};

// One place on one device: the packed signals, AMD's outputs, the three passes, the check's readback.
class RrgContext {
 public:
  template <typename T>
  using ComPtr = Microsoft::WRL::ComPtr<T>;
  static constexpr UINT SLOTS = 3;  // below the four frames AMD's backend keeps in flight

  RrgContext() = default;
  RrgContext(const RrgContext&) = delete;
  RrgContext& operator=(const RrgContext&) = delete;
  ~RrgContext() {
    if (library_ != nullptr) Release();
  }

  // `library` and `sets` outlive it. False: `error`. Its passes are made on the library's thread, as AMD's context is: Begin waits
  // for neither, NRD draws until both are ready.
  bool Create(RrgLibrary* library, RrgSets* sets, const ComPtr<ID3D12Device>& device, RrgPlaceKind kind, const RrgShaders& shaders, std::string* error) {
    library_ = library;
    sets_ = sets;
    device_ = device;
    kind_ = kind;
    const std::array<D3D12_DESCRIPTOR_RANGE, 3> ranges = {{
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 2, .BaseShaderRegister = 1, .OffsetInDescriptorsFromTableStart = 0},
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 9, .BaseShaderRegister = 40, .OffsetInDescriptorsFromTableStart = T40},
        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV, .NumDescriptors = 8, .BaseShaderRegister = 0, .OffsetInDescriptorsFromTableStart = U0},
    }};
    const std::array<D3D12_ROOT_PARAMETER, 3> parameters = {{
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV, .Descriptor = {.ShaderRegister = 0}},
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV, .Descriptor = {.ShaderRegister = 7}},
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
         .DescriptorTable = {.NumDescriptorRanges = static_cast<UINT>(ranges.size()), .pDescriptorRanges = ranges.data()}},
    }};
    const D3D12_ROOT_SIGNATURE_DESC root_desc = {.NumParameters = static_cast<UINT>(parameters.size()), .pParameters = parameters.data()};
    ComPtr<ID3DBlob> serialized;
    if (FAILED(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, serialized.GetAddressOf(), nullptr))
        || FAILED(device_->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(programs_->root.GetAddressOf())))) {
      *error = "AMD FSR Ray Regeneration: our root signature failed";
      return false;
    }
    library_->MakePrograms(device_, programs_, {shaders.pack, shaders.check, shaders.finish});
    const auto make_buffer = [&](D3D12_HEAP_TYPE type, uint64_t bytes, ComPtr<ID3D12Resource>* buffer) {
      const D3D12_HEAP_PROPERTIES heap = {.Type = type};
      const D3D12_RESOURCE_DESC desc = {
          .Dimension = D3D12_RESOURCE_DIMENSION_BUFFER,
          .Width = bytes,
          .Height = 1,
          .DepthOrArraySize = 1,
          .MipLevels = 1,
          .SampleDesc = {.Count = 1},
          .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR,
          .Flags = (type == D3D12_HEAP_TYPE_DEFAULT ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE),
      };
      const D3D12_RESOURCE_STATES state = (type == D3D12_HEAP_TYPE_UPLOAD)     ? D3D12_RESOURCE_STATE_GENERIC_READ
                                          : (type == D3D12_HEAP_TYPE_READBACK) ? D3D12_RESOURCE_STATE_COPY_DEST
                                                                               : D3D12_RESOURCE_STATE_COMMON;
      return SUCCEEDED(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(buffer->GetAddressOf())));
    };
    const D3D12_DESCRIPTOR_HEAP_DESC shown = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = SLOTS * SLOT_DESCRIPTORS,
                                              .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    const D3D12_DESCRIPTOR_HEAP_DESC hidden = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = 2};
    bool made = SUCCEEDED(device_->CreateDescriptorHeap(&shown, IID_PPV_ARGS(heap_.GetAddressOf())))
                && SUCCEEDED(device_->CreateDescriptorHeap(&hidden, IID_PPV_ARGS(clear_heap_.GetAddressOf())))
                && make_buffer(D3D12_HEAP_TYPE_UPLOAD, uint64_t{SLOTS} * CONSTANTS, &constants_)
                && SUCCEEDED(constants_->Map(0, nullptr, reinterpret_cast<void**>(&constants_data_)))
                && make_buffer(D3D12_HEAP_TYPE_DEFAULT, TILES_BYTES, &tiles_);
    for (Reading& reading : readings_) {
      made = made && make_buffer(D3D12_HEAP_TYPE_READBACK, TILES_BYTES, &reading.buffer)
             && SUCCEEDED(reading.buffer->Map(0, nullptr, reinterpret_cast<void**>(&reading.tiles)));
    }
    if (!made) {
      *error = "AMD FSR Ray Regeneration: our descriptors or buffers failed (no memory)";
      return false;
    }
    descriptor_size_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    return true;
  }

  // Once a request of the place, before anything of it is traced. `show`: Record fills what the game reads; else NRD draws,
  // and with `dispatch` Record comes first (NRD's passes write over what AMD and the check read).
  RrgDecision Begin(const RrgAsk& ask) {
    if (ask.row_moved && kind_ == RrgPlaceKind::TRACE) {
      library_->Forgive();
    }
    const bool asked = ask.asked && ask.signals != 0 && library_->CanRun();
    if (asked) {
      asked_frame_ = ask.frame;
      if (handle_ && (ask.size != size_ || ask.signals != signals_ || ask.checkerboard != checkerboard_)) {
        Release();
      }
      size_ = ask.size;
      signals_ = ask.signals;
      checkerboard_ = ask.checkerboard;
    } else {
      ReleaseUnused(ask.frame);
    }
    const bool made_none = handle_ && handle_->state == RrgHandle::State::REFUSED;  // read before Refused: its line comes first
    bool refused = asked && library_->Refused(kind_, size_, signals_, checkerboard_);
    if (asked && !refused && made_none) {
      Release();  // refused while the row stood elsewhere and forgiven since: asked again
    }
    if (asked && !refused && !handle_) {
      handle_ = library_->Create(device_, size_, signals_, checkerboard_);
    }
    const RrgHandle::State programs = programs_->state;
    if (asked && !refused && programs == RrgHandle::State::REFUSED) {
      library_->Refuse(kind_, "one of our passes failed");
      refused = true;
    }
    bool ready = asked && !refused && programs == RrgHandle::State::READY && handle_->state == RrgHandle::State::READY;
    bool on_nrd = ask.on_nrd || (asked && !RrgCameraOf(ask.view_projection, ask.metres_per_unit, &camera_));
    if (ready) {
      bool no_memory = false;
      if (set_ && set_->spoiled) {
        set_.reset();
      }
      if (!set_) {
        set_ = sets_->Get(device_.Get(), size_, ask.frame, &no_memory);
        on_nrd = on_nrd || !set_;
      }
      const std::array<uint32_t, 2> parts = RrgSignals(signals_);
      for (size_t part = 0; part < parts.size(); ++part) {
        if (parts[part] == 0 || denoised_[part].resource) continue;
        // S:1024-1036, denoiserconfig.json: the sun's distance R16F in, its visibility R8 out; shares R8; light RGBA16F.
        const DXGI_FORMAT out = (RrgIsShare(parts[part]) ? DXGI_FORMAT_R8_UNORM : DXGI_FORMAT_R16G16B16A16_FLOAT);
        const DXGI_FORMAT in = (parts[part] == RRG_SIGNAL_DOMINANT_LIGHT ? DXGI_FORMAT_R16_FLOAT : out);
        no_memory = no_memory || !RrgMakeTexture(device_.Get(), size_, in, &packed_signals_[part])
                    || !RrgMakeTexture(device_.Get(), size_, out, &denoised_[part]);
      }
      if (no_memory) {
        library_->RefuseSize(size_, signals_, checkerboard_, "no memory for its textures");
        ready = false;
        refused = true;
      }
    }
    if (refused && handle_) {
      Release();
    }
    if (decision_.dispatch && !recorded_) {
      place_.Skipped();  // the last request ended between Begin and Record: AMD never saw its frame
    }
    recorded_ = false;
    decision_ = place_.Begin({.frame = ask.frame,
                              .asked = asked,
                              .refused = refused,
                              .ready = ready,
                              .on_nrd = on_nrd,
                              .cut = ask.cut || ask.previous_view_projection == nullptr});
    if (decision_.dispatch) {
      frame_ = ask.frame;
      constants_now_ = {.flags = (ask.previous_view_projection != nullptr ? RRG_LAST_CAMERA : 0u), .metres_per_unit = ask.metres_per_unit};
      std::memcpy(constants_now_.view_projection, RrgWithoutShift(ask.view_projection, ask.eye).data(), sizeof(constants_now_.view_projection));
      if (ask.previous_view_projection != nullptr) {
        std::memcpy(constants_now_.previous_view_projection, RrgWithoutShift(ask.previous_view_projection, ask.eye).data(), sizeof(constants_now_.previous_view_projection));
      }
    }
    return decision_;
  }

  // After the place's rays, on the caller's list, where Begin said `dispatch`: pack, AMD, the check and, shown, the finish.
  // The descriptor heap, root signature and pipeline are this object's after it, whatever happened. False: AMD refused; NRD
  // draws this request (its inputs are as they were), another denoiser than Begin said.
  bool Record(const RrgRequest& request) {
    recorded_ = true;
    if (set_->spoiled) {  // by another place's error since Begin
      place_.Skipped();
      return false;
    }
    ID3D12GraphicsCommandList* list = request.list;
    fence_ = request.fence;
    value_ = request.value;
    set_->fence = request.fence;
    set_->value = request.value;
    constants_now_.size = size_;
    constants_now_.render_size = request.render_size;
    constants_now_.scale = request.scale;
    constants_now_.flags |= request.flags | (decision_.check_first ? RRG_CHECK_FIRST : 0u) | (request.view_down_z ? RRG_VIEW_DOWN_Z : 0u)
                            | (checkerboard_ != 0 ? RRG_CHECKERBOARD : 0u) | (CheckerboardOrigin() != 0 ? RRG_CHECKERBOARD_ODD : 0u);
    constants_now_.first_range = request.first_range;
    constants_now_.frame = frame_;
    constants_now_.signals = signals_;
    // rt_scene.hlsli's Settings: its dwords 0, 4 and 5 are frame, width and height.
    const std::array<uint32_t, 12> settings = {frame_, 0, 0, 0, request.render_size[0], request.render_size[1]};
    const uint64_t constants_at = uint64_t{request.slot} * CONSTANTS;
    std::memcpy(constants_data_ + constants_at, settings.data(), sizeof(settings));
    std::memcpy(constants_data_ + constants_at + (CONSTANTS / 2), &constants_now_, sizeof(constants_now_));

    const std::array<uint32_t, 2> parts = RrgSignals(signals_);
    const std::array<uint32_t, 2> groups = {(size_[0] + 7) / 8, (size_[1] + 7) / 8};
    const auto table = [&](size_t pass) { return (size_t{request.slot} * SLOT_DESCRIPTORS) + (pass * TABLE); };
    const auto cpu = [&](size_t index) { return D3D12_CPU_DESCRIPTOR_HANDLE{.ptr = heap_->GetCPUDescriptorHandleForHeapStart().ptr + (index * descriptor_size_)}; };
    const auto gpu = [&](size_t index) { return D3D12_GPU_DESCRIPTOR_HANDLE{.ptr = heap_->GetGPUDescriptorHandleForHeapStart().ptr + (index * descriptor_size_)}; };
    const auto show_read = [&](ID3D12Resource* resource, DXGI_FORMAT format, size_t index) {
      const D3D12_SHADER_RESOURCE_VIEW_DESC view = {.Format = format, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                    .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = 1}};
      device_->CreateShaderResourceView(resource, &view, cpu(index));
    };
    const auto show_written = [&](ID3D12Resource* resource, DXGI_FORMAT format, D3D12_CPU_DESCRIPTOR_HANDLE at) {
      const D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.Format = format, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
      device_->CreateUnorderedAccessView(resource, nullptr, &view, at);
    };
    const auto show_nulls = [&](size_t pass) {
      for (size_t index = 0; index < U0; ++index) show_read(nullptr, DXGI_FORMAT_R32_FLOAT, table(pass) + index);
      for (size_t index = U0; index < TABLE; ++index) show_written(nullptr, DXGI_FORMAT_R32_FLOAT, cpu(table(pass) + index));
    };
    const auto bind = [&](size_t pass) {
      ID3D12DescriptorHeap* heaps[] = {heap_.Get()};
      list->SetDescriptorHeaps(1, heaps);
      list->SetComputeRootSignature(programs_->root.Get());
      list->SetComputeRootConstantBufferView(0, constants_->GetGPUVirtualAddress() + constants_at);
      list->SetComputeRootConstantBufferView(1, constants_->GetGPUVirtualAddress() + constants_at + (CONSTANTS / 2));
      list->SetComputeRootDescriptorTable(2, gpu(table(pass)));
      list->SetPipelineState(programs_->pipelines[pass].Get());
    };
    const auto uav_barrier = [&] {
      const D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV};
      list->ResourceBarrier(1, &barrier);
      RrgTestPass("uav");
    };
    // This object's own textures.
    const auto turn = [&](const std::vector<RrgTexture*>& textures, D3D12_RESOURCE_STATES after) {
      std::vector<D3D12_RESOURCE_BARRIER> barriers;
      for (RrgTexture* texture : textures) {
        if (texture->state == after) continue;
        barriers.push_back({.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                            .Transition = {.pResource = texture->resource.Get(), .StateBefore = texture->state, .StateAfter = after}});
        texture->state = after;
      }
      if (!barriers.empty()) {
        list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
      }
    };
    // The caller's: into `as` for a pass (`take`), then back.
    const auto borrow = [&](const std::vector<RrgView>& views, D3D12_RESOURCE_STATES as, bool take) {
      std::vector<D3D12_RESOURCE_BARRIER> barriers;
      std::vector<ID3D12Resource*> seen = {nullptr};
      for (const RrgView& view : views) {
        if (std::ranges::find(seen, view.resource) != seen.end()) continue;
        seen.push_back(view.resource);
        if ((view.state & as) == as) {
          if (take && as == D3D12_RESOURCE_STATE_UNORDERED_ACCESS) {
            barriers.push_back({.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV, .UAV = {.pResource = view.resource}});
          }
          continue;
        }
        barriers.push_back({.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                            .Transition = {.pResource = view.resource, .StateBefore = (take ? view.state : as), .StateAfter = (take ? as : view.state)}});
      }
      if (!barriers.empty()) {
        list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
      }
    };

    // Pack.
    std::vector<RrgView> read = {request.positions, request.sun};
    read.insert(read.end(), request.inputs.begin(), request.inputs.end());
    show_nulls(PACK);
    for (size_t index = 0; index < read.size(); ++index) {
      if (read[index].resource != nullptr) {
        show_read(read[index].resource, read[index].format, table(PACK) + index);
      }
    }
    std::vector<RrgTexture*> packed;
    std::vector<RrgTexture*> denoised;
    for (RrgTexture& texture : set_->textures) {
      show_written(texture.resource.Get(), texture.format, cpu(table(PACK) + U0 + packed.size()));
      packed.push_back(&texture);
    }
    for (size_t part = 0; part < parts.size(); ++part) {
      if (parts[part] == 0) continue;
      show_written(packed_signals_[part].resource.Get(), packed_signals_[part].format, cpu(table(PACK) + U0 + set_->textures.size() + part));
      packed.push_back(&packed_signals_[part]);
      denoised.push_back(&denoised_[part]);
    }
    borrow(read, READ, true);
    turn(packed, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    bind(PACK);
    list->Dispatch(groups[0], groups[1], 1);
    RrgTestPass("pack");
    turn(packed, SHOWN_TO_AMD);
    borrow(read, READ, false);

    // What AMD does not write stays 0 (its sample clears too: DenoisingPrepare.cs.hlsl:114-120): the check then sees black.
    for (size_t part = 0; part < parts.size(); ++part) {
      if (parts[part] == 0) continue;
      const size_t clear = (size_t{request.slot} * SLOT_DESCRIPTORS) + (PASSES * TABLE) + part;
      const D3D12_CPU_DESCRIPTOR_HANDLE hidden = {.ptr = clear_heap_->GetCPUDescriptorHandleForHeapStart().ptr + (part * descriptor_size_)};
      show_written(denoised_[part].resource.Get(), denoised_[part].format, cpu(clear));
      show_written(denoised_[part].resource.Get(), denoised_[part].format, hidden);
      const std::array<float, 4> zero = {};
      list->ClearUnorderedAccessViewFloat(gpu(clear), hidden, denoised_[part].resource.Get(), zero.data(), 0, nullptr);
    }
    RrgTestPass("clear");
    uav_barrier();

    // AMD's dispatch (H ffxDispatchDescDenoiser; the chain's order and the call: S:1418-1590). Every desc lives until it is
    // back.
    const auto shown = [](const RrgTexture& texture) {
#if defined(RENODX_TW_RRG_TEST)
      if (rrg_test_hooks.state != nullptr) rrg_test_hooks.state(texture.resource.Get(), texture.state);
#endif
      return ffxApiGetResourceDX12(texture.resource.Get(),
                                   (texture.state == SHOWN_TO_AMD ? FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ : FFX_API_RESOURCE_STATE_UNORDERED_ACCESS));
    };
    const std::array<float, 2> drawn_jitter = {request.jitter[0] + (camera_.shift[0] * 0.5f * static_cast<float>(request.render_size[0])),
                                               request.jitter[1] - (camera_.shift[1] * 0.5f * static_cast<float>(request.render_size[1]))};
    const std::array<float, 2> jitter = RrgJitterOffsets(request.jitter_mode, drawn_jitter, request.render_size, size_, request.scale);
    const std::array<float, 3> last_position = (decision_.reset ? camera_.position : last_position_);
    ffxDispatchDescDenoiser dispatch = {
        .header = {.type = FFX_API_DISPATCH_DESC_TYPE_DENOISER},
        .commandList = list,
        .linearDepth = shown(set_->textures[RrgSet::DEPTH]),
        .motionVectors = shown(set_->textures[RrgSet::MOTION]),
        .normals = shown(set_->textures[RrgSet::NORMALS]),
        .specularAlbedo = shown(set_->textures[RrgSet::SPECULAR_ALBEDO]),
        .diffuseAlbedo = shown(set_->textures[RrgSet::DIFFUSE_ALBEDO]),
        .motionVectorScale = {.x = 1.f, .y = 1.f, .z = 1.f},
        .jitterOffsets = {.x = jitter[0], .y = jitter[1]},
        .cameraPositionDelta = {.x = last_position[0] - camera_.position[0], .y = last_position[1] - camera_.position[1], .z = last_position[2] - camera_.position[2]},
        .linearDepthBounds = {.min = 0.f, .max = RRG_LARGEST_DEPTH},
        .renderSize = {.width = size_[0], .height = size_[1]},
        .frameIndex = frame_index_,
        .flags = (decision_.reset ? static_cast<uint32_t>(FFX_DENOISER_DISPATCH_RESET) : 0u),
    };
    static_assert(sizeof(dispatch.view) == sizeof(camera_.view));
    sent_camera_ = camera_;
    // Of what the grid covers: a rounded-up one is a little wider than the picture [OURS: AMD's sample has no such grid].
    sent_camera_.projection[0] *= static_cast<float>(request.render_size[0]) / static_cast<float>(size_[0] * request.scale);
    sent_camera_.projection[5] *= static_cast<float>(request.render_size[1]) / static_cast<float>(size_[1] * request.scale);
    if (request.view_down_z) {
      for (size_t line = 0; line < 4; ++line) sent_camera_.view[(line * 4) + 2] *= -1.f;
      for (size_t column = 0; column < 4; ++column) sent_camera_.projection[8 + column] *= -1.f;
    }
    std::memcpy(&dispatch.view, sent_camera_.view.data(), sizeof(dispatch.view));
    std::memcpy(&dispatch.projection, sent_camera_.projection.data(), sizeof(dispatch.projection));
    jitter_mode_ = request.jitter_mode;
    sent_jitter_ = jitter;
    ffxDispatchDescHeader* last_header = &dispatch.header;
    const auto link = [&](auto* desc, uint64_t type, size_t part) {
      desc->header.type = type;
      desc->signal = {.input = shown(packed_signals_[part]), .output = shown(denoised_[part]),
                      .checkerboardOrigin = ((checkerboard_ & parts[part]) != 0 ? CheckerboardOrigin() : 0u)};
      last_header->pNext = &desc->header;
      last_header = &desc->header;
    };
    ffxDispatchDescDenoiserAmbientOcclusion ambient_occlusion = {};
    if (parts[1] == RRG_SIGNAL_AMBIENT_OCCLUSION) {
      link(&ambient_occlusion, FFX_API_DISPATCH_DESC_TYPE_DENOISER_AMBIENT_OCCLUSION, 1);
    }
    ffxDispatchDescDenoiserDirectDiffuse direct_diffuse = {};
    if (parts[0] == RRG_SIGNAL_DIRECT_DIFFUSE) {
      link(&direct_diffuse, FFX_API_DISPATCH_DESC_TYPE_DENOISER_DIRECT_DIFFUSE, 0);
    }
    ffxDispatchDescDenoiserDirectSpecular direct_specular = {};
    if (parts[1] == RRG_SIGNAL_DIRECT_SPECULAR) {
      link(&direct_specular, FFX_API_DISPATCH_DESC_TYPE_DENOISER_DIRECT_SPECULAR, 1);
    }
    ffxDispatchDescDenoiserDominantLight dominant_light = {};
    if (parts[0] == RRG_SIGNAL_DOMINANT_LIGHT) {
      dominant_light.direction = {.x = -request.toward_sun[0], .y = -request.toward_sun[1], .z = -request.toward_sun[2]};  // from the light to the target
      dominant_light.emission = {.x = request.sun_light[0], .y = request.sun_light[1], .z = request.sun_light[2]};
      dominant_light.angularRadius = std::atan(request.sun_cone);  // the half angle the rays were spread over
      link(&dominant_light, FFX_API_DISPATCH_DESC_TYPE_DENOISER_DOMINANT_LIGHT, 0);
    }
    ffxDispatchDescDenoiserIndirectDiffuse indirect_diffuse = {};
    if (parts[0] == RRG_SIGNAL_INDIRECT_DIFFUSE) {
      link(&indirect_diffuse, FFX_API_DISPATCH_DESC_TYPE_DENOISER_INDIRECT_DIFFUSE, 0);
    }
    ffxDispatchDescDenoiserIndirectSpecular indirect_specular = {};
    if (parts[0] == RRG_SIGNAL_INDIRECT_SPECULAR) {
      link(&indirect_specular, FFX_API_DISPATCH_DESC_TYPE_DENOISER_INDIRECT_SPECULAR, 0);
    }
    ffxDispatchDescDenoiserSpecularOcclusion specular_occlusion = {};
    if (parts[1] == RRG_SIGNAL_SPECULAR_OCCLUSION) {
      link(&specular_occlusion, FFX_API_DISPATCH_DESC_TYPE_DENOISER_SPECULAR_OCCLUSION, 1);
    }
#if defined(RENODX_TW_RRG_TEST)
    if (rrg_test_hooks.descs != nullptr) rrg_test_hooks.descs(&dispatch.header);
#endif
    if (dispatches_ < RRG_FIRST_FRAMES) {
      library_->FirstFrame(device_, fence_, value_);
      first_frames_value_ = value_;
    }
    ++dispatches_;
    ++frame_index_;
    last_position_ = camera_.position;
    ffxReturnCode_t code = FFX_API_RETURN_OK;
    {
      const RrgLibrary::Inside inside(library_, RrgStep::DISPATCH);
      code = FfxCaught([&] { return library_->Functions().Dispatch(&handle_->context, &dispatch.header); });
    }
    RrgTestPass("dispatch");
    // AMD leaves its own heap, root signature and pipeline (S:1594): the caller finds ours.
    bind(PACK);
    if (code != FFX_API_RETURN_OK) {
      // Its textures are in unknown states now: none of them is used again, by any place of this size.
      library_->Refuse(kind_, std::format("a frame failed (code {})", code));
      set_->spoiled = true;
      sets_->Spoil(size_, frame_);
      place_.Failed();
      Release();
      return false;
    }
    uav_barrier();
    if (!decision_.check && !decision_.show) return true;

    turn(denoised, READ);
    const auto show_results = [&](size_t pass) {
      show_nulls(pass);
      const size_t t40 = table(pass) + T40;
      for (size_t part = 0; part < parts.size(); ++part) {
        if (parts[part] == 0) continue;
        show_read(denoised_[part].resource.Get(), denoised_[part].format, t40 + part);
        show_read(packed_signals_[part].resource.Get(), packed_signals_[part].format, t40 + 2 + part);
      }
      show_read(set_->textures[RrgSet::DEPTH].resource.Get(), RrgSet::FORMATS[RrgSet::DEPTH], t40 + 4);
      show_read(set_->textures[RrgSet::SPECULAR_ALBEDO].resource.Get(), RrgSet::FORMATS[RrgSet::SPECULAR_ALBEDO], t40 + 5);
      show_read(set_->textures[RrgSet::NORMALS].resource.Get(), RrgSet::FORMATS[RrgSet::NORMALS], t40 + 6);
    };
    if (decision_.check) {
      show_results(CHECK);
      const D3D12_UNORDERED_ACCESS_VIEW_DESC view = {
          .ViewDimension = D3D12_UAV_DIMENSION_BUFFER, .Buffer = {.NumElements = 2 * RRG_TILES, .StructureByteStride = sizeof(RrgTile)}};
      device_->CreateUnorderedAccessView(tiles_.Get(), nullptr, &view, cpu(table(CHECK) + U0));
      bind(CHECK);
      list->Dispatch(RRG_TILES_X, RRG_TILES_Y, 1);
      RrgTestPass("check");
      check_frames_ = (decision_.check_first ? 1u : check_frames_ + 1);
      uav_barrier();
      if (decision_.check_last) {
        Reading& reading = readings_[request.slot];
        D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                          .Transition = {.pResource = tiles_.Get(), .StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS, .StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE}};
        list->ResourceBarrier(1, &barrier);
        list->CopyBufferRegion(reading.buffer.Get(), 0, tiles_.Get(), 0, TILES_BYTES);
        std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        list->ResourceBarrier(1, &barrier);
        reading.value = value_;
        reading.frames = check_frames_;
      }
    }
    if (decision_.show) {
      show_results(FINISH);
      const std::vector<RrgView> written(request.written.begin(), request.written.end());
      for (size_t part = 0; part < written.size(); ++part) {
        if (written[part].resource != nullptr) {
          show_written(written[part].resource, written[part].format, cpu(table(FINISH) + U0 + part));
        }
      }
      borrow(written, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, true);
      bind(FINISH);
      list->Dispatch(groups[0], groups[1], 1);
      RrgTestPass("finish");
      uav_barrier();
      borrow(written, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, false);
    }
    turn(denoised, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    return true;
  }

  // At the end of each request: the checks whose copies are done. What follows from them starts with the next request.
  void End() {
    for (Reading& reading : readings_) {
      if (reading.value == 0) continue;
      const uint64_t completed = fence_->GetCompletedValue();
      if (completed == UINT64_MAX || completed < reading.value) continue;
      reading.value = 0;
      const RrgCheck check = RrgJudge(reading.tiles, signals_, size_, reading.frames);
      const bool whole = reading.frames > 1;
      // Frozen: not one tile's sum moved since the last check of its kind while what came in did. Only tiles full of counted
      // pixels both times (the camera moves the sky's edge through the others), and none that is dark or open through and
      // through: an open sea's occlusion is 1 in every frame.
      const uint32_t full = ((size_[0] + RRG_TILES_X - 1) / RRG_TILES_X) * ((size_[1] + RRG_TILES_Y - 1) / RRG_TILES_Y) * reading.frames;
      std::vector<RrgTile>& last_tiles = last_tiles_[whole ? 1 : 0];
      const std::vector<RrgTile> tiles(reading.tiles, reading.tiles + (size_t{2} * RRG_TILES));
      const std::array<uint32_t, 2> parts = RrgSignals(signals_);
      for (size_t part = 0; part < parts.size(); ++part) {
        if (parts[part] == 0 || last_tiles.empty()) continue;
        const bool share = RrgIsShare(parts[part]);
        bool output_same = true;
        bool input_same = true;
        uint32_t telling = 0;
        for (size_t index = part * RRG_TILES; index < (part + 1) * RRG_TILES; ++index) {
          const RrgTile& tile = tiles[index];
          if (tile.pixels != full || last_tiles[index].pixels != full || !(tile.output_sum > 0.f)) continue;
          if (share && tile.output_sum >= static_cast<float>(full)) continue;
          ++telling;
          output_same = output_same && tile.output_sum == last_tiles[index].output_sum;
          input_same = input_same && tile.input_sum == last_tiles[index].input_sum;
        }
        if (output_same && !input_same && telling >= RRG_ENOUGH_TILES) {
          LooksOff("it stands still", &still_told_);
        }
      }
      last_tiles = tiles;
      if (whole) {
        if (!check.looks_off.empty()) {
          LooksOff(check.looks_off, &looks_off_told_);
        }
      }
      const RrgState before = place_.State();
      if (place_.Checked(check, whole)) {
        library_->Refuse(kind_, "its picture is broken, " + check.why);
        Release();
      } else if (before == RrgState::WARM && place_.State() == RrgState::SHOWN) {
        // The words nobody could try on AMD's code: the first report from such a card needs them.
        const std::array<float, 16>& view = sent_camera_.view;
        const float turn = (view[0] * ((view[5] * view[10]) - (view[6] * view[9]))) - (view[1] * ((view[4] * view[10]) - (view[6] * view[8])))
                           + (view[2] * ((view[4] * view[9]) - (view[5] * view[8])));
        library_->Say(std::format("AMD FSR Ray Regeneration denoises {} at {} x {} (after {} unseen frames{}; jitter {}: {:.6f} {:.6f}; its view looks along {}z, determinant {:.0f})",
                                  RRG_PLACE_NAMES[static_cast<size_t>(kind_)], size_[0], size_[1], place_.WarmFrames(), (check.enough ? "" : ", too dark to check"),
                                  static_cast<uint32_t>(jitter_mode_), sent_jitter_[0], sent_jitter_[1], (sent_camera_.projection[11] < 0.f ? "-" : "+"), turn));
      }
    }
  }

  // Everything of this size to the library, which ends it when the card is done: at another size, unused, refused, and where
  // the scene closes (this object may go then, once the card is done with its last list).
  void Release() {
    std::vector<ComPtr<IUnknown>> objects;
    const auto take = [&](RrgTexture* texture) {
      if (texture->resource) {
        objects.push_back(texture->resource);
      }
      *texture = {};
    };
    for (RrgTexture& texture : packed_signals_) take(&texture);
    for (RrgTexture& texture : denoised_) take(&texture);
    ComPtr<ID3D12Fence> fence = fence_;
    uint64_t value = value_;
    if (set_ && (set_.use_count() == 1 || set_->spoiled)) {
      value = std::max(value, set_->value);
      if (!fence) {
        fence = set_->fence;  // this place never recorded, another one of its size did
      }
      for (RrgTexture& texture : set_->textures) take(&texture);
    }
    set_.reset();
    for (Reading& reading : readings_) reading.value = 0;
    last_tiles_ = {};
    looks_off_told_ = false;
    still_told_ = false;
    library_->Destroy(handle_, objects, device_, fence, value);
    handle_.reset();
    dispatches_ = 0;
  }

  // Given back once nobody asked for RRG_IDLE_FRAMES. Each trace calls it for every place: one whose setting went off has no
  // request left, so no Begin that would see it.
  void ReleaseUnused(uint32_t frame) {
    if (!handle_ || frame - asked_frame_ <= RRG_IDLE_FRAMES) return;
    Release();
    decision_ = place_.Begin({.frame = frame});  // OFF: what it showed is over
  }

  [[nodiscard]] RrgState State() const { return place_.State(); }
  // For RrgLibrary::SceneLost: the fence values of this place's last dispatch and of its last one in a context's first frames
  // (0: none). Release leaves both: the card may still have that work. One is in the work that was lost when it lies above the
  // newest value the fence gave BEFORE the loss: a removed device's reads all ones.
  [[nodiscard]] uint64_t LastDispatch() const { return value_; }
  [[nodiscard]] uint64_t LastFirstFrame() const { return first_frames_value_; }
  // The next dispatch's checkerboardOrigin: a pixel is traced where (x ^ y) & 1 is it, the other of its pair the next frame (S
  // PathTracing.cs.hlsl:383-386). Asked after Begin: the rays are traced before Record.
  [[nodiscard]] uint32_t CheckerboardOrigin() const { return (checkerboard_ != 0 ? (frame_index_ & 1u) : 0u); }

 private:
  static constexpr D3D12_RESOURCE_STATES READ = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
  // FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ, as the sample declares its inputs (S:1454).
  static constexpr D3D12_RESOURCE_STATES SHOWN_TO_AMD = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
  // A pass's table: t1, t2, t40-t48, u0-u7. A slot's: the three passes', then AMD's outputs for their clears.
  static constexpr size_t T40 = 2;
  static constexpr size_t U0 = 11;
  static constexpr size_t TABLE = 19;
  static constexpr size_t PACK = 0;
  static constexpr size_t CHECK = 1;
  static constexpr size_t FINISH = 2;
  static constexpr size_t PASSES = 3;
  static constexpr UINT SLOT_DESCRIPTORS = static_cast<UINT>((PASSES * TABLE) + 2);
  static constexpr uint64_t CONSTANTS = 512;  // a slot's: Settings, then RrgConstants
  static constexpr uint64_t TILES_BYTES = uint64_t{2} * RRG_TILES * sizeof(RrgTile);
  static_assert(sizeof(RrgConstants) <= CONSTANTS / 2);

  struct Reading {
    ComPtr<ID3D12Resource> buffer;
    RrgTile* tiles = nullptr;
    uint64_t value = 0;  // 0: none waits
    uint32_t frames = 0;
  };

  void LooksOff(const std::string& what, bool* told) {
    if (std::exchange(*told, true)) return;
    library_->Say(std::format("AMD FSR Ray Regeneration looks off in {}: {}", RRG_PLACE_NAMES[static_cast<size_t>(kind_)], what));
  }

  RrgLibrary* library_ = nullptr;
  RrgSets* sets_ = nullptr;
  ComPtr<ID3D12Device> device_;
  RrgPlaceKind kind_ = RrgPlaceKind::TRACE;

  std::shared_ptr<RrgPrograms> programs_ = std::make_shared<RrgPrograms>();
  ComPtr<ID3D12DescriptorHeap> heap_;
  ComPtr<ID3D12DescriptorHeap> clear_heap_;  // not shader-visible: a clear reads its view from here
  ComPtr<ID3D12Resource> constants_;
  uint8_t* constants_data_ = nullptr;
  ComPtr<ID3D12Resource> tiles_;
  std::array<Reading, SLOTS> readings_;
  UINT descriptor_size_ = 0;

  RrgPlace place_;
  RrgDecision decision_;
  bool recorded_ = true;  // Record came after the last Begin
  RrgCamera camera_;
  RrgConstants constants_now_ = {};
  uint32_t frame_ = 0;
  uint32_t asked_frame_ = 0;
  std::array<uint32_t, 2> size_ = {};
  uint32_t signals_ = 0;
  uint32_t checkerboard_ = 0;
  std::shared_ptr<RrgHandle> handle_;
  std::shared_ptr<RrgSet> set_;
  std::array<RrgTexture, 2> packed_signals_;
  std::array<RrgTexture, 2> denoised_;

  ComPtr<ID3D12Fence> fence_;  // the last dispatch's
  uint64_t value_ = 0;
  uint64_t first_frames_value_ = 0;  // the last one's of a context's first RRG_FIRST_FRAMES
  uint32_t dispatches_ = 0;   // the context's
  uint32_t frame_index_ = 0;  // one more each dispatch (H frameIndex)
  std::array<float, 3> last_position_ = {};
  RrgCamera sent_camera_;  // the last dispatch's words, for the log: these three
  RrgJitter jitter_mode_ = RrgJitter::PIXELS;
  std::array<float, 2> sent_jitter_ = {};
  uint32_t check_frames_ = 0;
  std::array<std::vector<RrgTile>, 2> last_tiles_;  // of the last check of one frame, of the last whole one
  bool looks_off_told_ = false;
  bool still_told_ = false;
};

}  // namespace twattila::dlaa_helper

#endif
