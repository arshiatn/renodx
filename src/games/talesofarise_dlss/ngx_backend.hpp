/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <format>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include <windows.h>

#include <d3d11.h>
#include <d3d11_4.h>
#include <dxgi1_3.h>
#include <psapi.h>
#include <wrl/client.h>

#include <nvsdk_ngx.h>
#include <nvsdk_ngx_helpers.h>
#include <nvsdk_ngx_helpers_dlssd_d3d.h>
#include <include/reshade.hpp>

#include "../../utils/directx.hpp"
#include "../../utils/float16.hpp"
#include "../../utils/format.hpp"
#include "../twattila/dlaa_helper/gpu_completion.hpp"
#include "../twattila/dlaa_helper/ngx_mode.hpp"
#include "../twattila/upscaler_feed.hpp"

namespace talesofarise::dlss {

// NVIDIA's DLSS library: presets L and M need 310.5 or newer.
constexpr std::array<uint32_t, 2> MINIMUM_RUNTIME_VERSION = {310, 5};

struct DlssLibrary {
  std::wstring folder;  // empty: not found
  const char* place = "";
  std::array<uint32_t, 3> version = {};  // file version; {0, 0, 0} if unreadable
};

// A module's file (empty if unreadable); nullptr: the process's exe.
inline std::filesystem::path ModulePath(HMODULE module) {
  std::wstring path(32768, L'\0');
  const DWORD length = GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()));
  path.resize(length < path.size() ? length : 0);
  return path;
}

// A DLL's file version from its version resource (VS_FIXEDFILEINFO, type 16: RT_VERSION), without loading its code;
// {0, 0, 0} if unreadable.
inline std::array<uint32_t, 3> FileVersion(const std::filesystem::path& file) {
  std::array<uint32_t, 3> version = {};
  HMODULE data = LoadLibraryExW(file.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
  if (data == nullptr) return version;
  if (HRSRC resource = FindResourceW(data, MAKEINTRESOURCEW(VS_VERSION_INFO), MAKEINTRESOURCEW(16))) {
    const auto* bytes = static_cast<const uint8_t*>(LockResource(LoadResource(data, resource)));
    const DWORD size = SizeofResource(data, resource);
    for (DWORD offset = 0; bytes != nullptr && offset + sizeof(VS_FIXEDFILEINFO) <= size; offset += 4) {
      VS_FIXEDFILEINFO info;
      std::memcpy(&info, bytes + offset, sizeof(info));
      if (info.dwSignature != VS_FFI_SIGNATURE) continue;
      version = {HIWORD(info.dwFileVersionMS), LOWORD(info.dwFileVersionMS), HIWORD(info.dwFileVersionLS)};
      break;
    }
  }
  FreeLibrary(data);
  return version;
}

// nvngx_dlss.dll next to this addon, next to the game, or (development builds) in the SDK.
inline DlssLibrary FindDlssLibrary() {
  // The harness's missing-DLSS case: RENODX_TW_TEST_NO_DLSS set finds no library.
  if (GetEnvironmentVariableW(L"RENODX_TW_TEST_NO_DLSS", nullptr, 0) != 0) return {};
  static const int ANCHOR = 0;
  HMODULE addon = nullptr;
  std::vector<std::pair<std::filesystem::path, const char*>> folders;
  if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                         reinterpret_cast<LPCWSTR>(&ANCHOR), &addon)) {
    folders.emplace_back(ModulePath(addon).parent_path(), "next to the addon");
  }
  folders.emplace_back(ModulePath(nullptr).parent_path(), "next to the game");
#ifdef RENODX_NGX_RUNTIME_PATH
  folders.emplace_back(RENODX_NGX_RUNTIME_PATH, "in the development SDK");
#endif
  for (const auto& [folder, place] : folders) {
    const auto file = folder / L"nvngx_dlss.dll";
    const auto attributes = GetFileAttributesW(file.c_str());
    if (folder.empty() || attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY) != 0) continue;
    return {.folder = folder.wstring(), .place = place, .version = FileVersion(file)};
  }
  return {};
}

// The files of NVIDIA's `library` loaded in this process, for the log: the one under its own name, and one out of NVIDIA's store of newer models
// (...\NGX\models\<store>\versions\<n>\files\*.bin), which NGX or the NVIDIA app's override runs in place of ours.
inline std::string LoadedModels(const wchar_t* library, const wchar_t* store) {
  std::array<HMODULE, 1024> modules = {};
  DWORD bytes = 0;
  EnumProcessModules(GetCurrentProcess(), modules.data(), static_cast<DWORD>(sizeof(modules)), &bytes);
  std::string found;
  for (size_t index = 0; index < std::min<size_t>(bytes / sizeof(HMODULE), modules.size()); ++index) {
    const auto path = ModulePath(modules[index]);
    bool from_store = false;
    std::filesystem::path folder;
    for (const auto& part : path) {
      from_store = from_store || (_wcsicmp(folder.c_str(), L"models") == 0 && _wcsicmp(part.c_str(), store) == 0);
      folder = part;
    }
    if (!from_store && _wcsicmp(path.filename().c_str(), library) != 0) continue;
    const auto version = FileVersion(path);
    found += std::format("{}{}.{}.{} from {}{}", (found.empty() ? "" : ", "), version[0], version[1], version[2],
                         reinterpret_cast<const char*>(path.u8string().c_str()), (from_store ? " (sent by NVIDIA)" : ""));
  }
  return found.empty() ? "none found" : found;
}

enum class Mode : uint8_t {
  DLAA,
  DLSS_QUALITY,
  DLSS_BALANCED,
  DLSS_PERFORMANCE,
  DLSS_CUSTOM,
  DLSS_ULTRA_PERFORMANCE,
  DLSS_ULTRA_QUALITY,  // about 77%, on NVIDIA's Quality model
};

// DLSS Ray Reconstruction's guides (the render size; world-space normals, read through `world_to_view`): with them
// NVIDIA's denoising upscaler (nvngx_dlssd.dll next to nvngx_dlss.dll) ran in place of Super Resolution through
// rr_d3d12.hpp (deleted 2026-11-22: Ray Reconstruction goes through the TW helper now).
struct RayReconstruction {
  ID3D11Resource* diffuse_albedo = nullptr;
  ID3D11Resource* specular_albedo = nullptr;
  ID3D11Resource* normals = nullptr;
  ID3D11Resource* roughness = nullptr;
  std::array<float, 16> world_to_view = {};  // row-major (row vectors); view x right, y up, z forward
  std::array<float, 16> view_to_clip = {};
  // NVSDK_NGX_RayReconstruction_Hint_Render_Preset (D, E; Default lets NVIDIA choose).
  uint32_t preset = NVSDK_NGX_RayReconstruction_Hint_Render_Preset_Default;
};

struct Evaluation {
  ID3D11Resource* color = nullptr;
  ID3D11Resource* depth = nullptr;
  ID3D11Resource* motion_vectors = nullptr;
  bool motion_four_channels = false;  // the motion may be R32G32B32A32_FLOAT or R16G16B16A16_FLOAT, xy read (a test's: R-2381 D)
  ID3D11Resource* output = nullptr;
  // Active input rectangle, not its padded allocation.
  uint32_t width = 0;
  uint32_t height = 0;
  float jitter_x = 0.f;
  float jitter_y = 0.f;
  float pre_exposure = 1.f;
  // The input's exposure as NVIDIA's 1x1 exposure texture (guide 3.9: only presets J and K read it; 1 for a
  // display-referred input). 0: none, the caller keeps AutoExposure in create_flags.
  float exposure = 0.f;
  // The same as the caller's own 1x1 texture, taken before `exposure` (null: none).
  ID3D11Resource* exposure_texture = nullptr;
  bool reset = false;
  // Zero output dimensions preserve the native-resolution DLAA caller contract.
  uint32_t output_width = 0;
  uint32_t output_height = 0;
  Mode mode = Mode::DLAA;
  // NVSDK_NGX_DLSS_Hint_Render_Preset; Default lets NVIDIA choose per mode.
  uint32_t preset = NVSDK_NGX_DLSS_Hint_Render_Preset_Default;
  // NVSDK_NGX_DLSS_Feature_Flags (UE's: HDR colour, reversed depth, render-size motion vectors, auto exposure).
  int create_flags = NVSDK_NGX_DLSS_Feature_Flags_IsHDR | NVSDK_NGX_DLSS_Feature_Flags_DepthInverted
                     | NVSDK_NGX_DLSS_Feature_Flags_MVLowRes | NVSDK_NGX_DLSS_Feature_Flags_AutoExposure;
};

// Whether Super Resolution is created at the active input size instead of NVIDIA's optimal one (Backend::Evaluate, which
// also asks it whether a feature made at `optimal_*` can take an input of another size; the size test,
// test/tw_ngx_create_size).
// src: DLSS_Programming_Guide_Release.pdf 3.2.2 (p. 12): the optimal size is "passed exactly as given" to the create
// call. That holds for every preset except L / M above the optimal; outside every range the active size (Evaluate's
// closest mode).
// src: ibid. 3.2.2.1 (3) (p. 13): presets L and M allocate at the creation size, an input above it reallocates
// ("severe frame time spikes"), and their cost scales with that size: create at "the maximum target resolution of
// your dynamic range". For L / M this supersedes 3.2.2's "exactly as given".
// The largest size so far is that maximum: L / M with an input above its selected optimal (Ultra Quality 77 %, every
// Custom scale between two optimals) are created at the active size, made again once an input is larger, and kept below
// it [Unity's HDRP DLSSPass.cs:209-219, the same two rules].
// deviation: from 3.2.2's optimal for L / M above it (3.2.2.1 (3) wins), and not NVIDIA's reported range max (Attila
// debug41 helper log: Performance at 4K "supported input 1920x1080..3840x2160"), because a larger creation only adds
// L / M cost while no input is that large.
inline bool CreatesAtActive(bool inside_range, uint32_t preset, uint32_t active_width, uint32_t active_height,
                            unsigned int optimal_width, unsigned int optimal_height) {
  if (!inside_range) return true;
#if defined(CONTROL_DLSS_LM_CREATE_AT_OPTIMAL)
  return false;
#else
  return (preset == NVSDK_NGX_DLSS_Hint_Render_Preset_L || preset == NVSDK_NGX_DLSS_Hint_Render_Preset_M)
         && (active_width > optimal_width || active_height > optimal_height);
#endif
}

// The NGX project and engine version DLSS (here), Ray Reconstruction (twattila/dlaa_helper/rr_d3d12.hpp), DLSS Frame Generation (Streamline,
// twattila/dlaa_helper/fg_d3d12.hpp) and the question for newer models run under: they must match.
inline constexpr char PROJECT_ID[] = "1a688a59-20b4-48a1-9b9b-fd28bd910ec8";
inline constexpr char ENGINE_VERSION[] = "1.0";

// Asks NVIDIA over the internet for newer models of what lies beside the helper, DLSS and Ray Reconstruction [NV: DLSS Programming Guide 310.9.16
// 2.4, "We recommend using this API"; Streamline 2.14.16 sl.common commonEntry.cpp:820-854, sl.dlss dlssEntry.cpp:974, sl.dlss_d
// dlss_dEntry.cpp:1276]; the log's line comes back. It lasts as long as a download: "on its own dedicated thread" (2.4). A newer model counts from
// NGX's next start on, and a preset that the player chose stays (3.12.1). RENODX_TW_TEST_NO_NEWER_MODELS (every test and recording sets it):
// nothing is asked, so that two runs have the same models. `update`: NVSDK_NGX_UpdateFeature, or a test's own.
inline std::string AskForNewerModels(decltype(&NVSDK_NGX_UpdateFeature) update) {
  if (GetEnvironmentVariableW(L"RENODX_TW_TEST_NO_NEWER_MODELS", nullptr, 0) != 0) {
    return "Test: NVIDIA is not asked for newer models (RENODX_TW_TEST_NO_NEWER_MODELS).";
  }
  struct Model {
    const wchar_t* library;
    const char* name;
    NVSDK_NGX_Feature feature;
  };
  constexpr std::array<Model, 2> MODELS = {{
      {.library = L"nvngx_dlss.dll", .name = "DLSS", .feature = NVSDK_NGX_Feature_SuperSampling},
      {.library = L"nvngx_dlssd.dll", .name = "Ray Reconstruction", .feature = NVSDK_NGX_Feature_RayReconstruction},
  }};
  const NVSDK_NGX_Application_Identifier identity = {
      .IdentifierType = NVSDK_NGX_Application_Identifier_Type_Project_Id,
      .v = {.ProjectDesc = {.ProjectId = PROJECT_ID, .EngineType = NVSDK_NGX_ENGINE_TYPE_CUSTOM, .EngineVersion = ENGINE_VERSION}},
  };
  const std::filesystem::path folder = FindDlssLibrary().folder;
  std::string answers;
  for (const Model& model : MODELS) {
    if (folder.empty() || GetFileAttributesW((folder / model.library).c_str()) == INVALID_FILE_ATTRIBUTES) continue;
    answers += std::format("{}{} 0x{:08X}", (answers.empty() ? "" : ", "), model.name, static_cast<uint32_t>(update(&identity, model.feature)));
  }
  if (answers.empty()) return {};
  return std::format("NVIDIA asked for newer models: {} (0x00000001: done; one that came runs from the next start on).", answers);
}

// At process exit (addons unload, the game never released its device) NVIDIA's threads and module state are gone:
// releasing crashes inside NGX. The process frees everything anyway. (Ryse DLSS.)
inline bool ShutdownInProgress() {
  using DllShutdownInProgress = BOOLEAN(NTAPI*)();
  static const auto shutdown_in_progress = reinterpret_cast<DllShutdownInProgress>(
      GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlDllShutdownInProgress"));
  return shutdown_in_progress != nullptr && shutdown_in_progress() != FALSE;
}

// What was let go on `context` destroyed now: D3D11 defers that until ClearState + Flush, its driver keeps its internal buffers until Trim
// [Microsoft: ID3D11DeviceContext::Flush, remarks (synchronous destruction); IDXGIDevice3::Trim, remarks (after ClearState)].
inline void DestroyReleased(ID3D11DeviceContext* context, ID3D11Device* device) {
  context->ClearState();
  context->Flush();
  if (Microsoft::WRL::ComPtr<IDXGIDevice3> dxgi_device; SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(dxgi_device.GetAddressOf())))) {
    dxgi_device->Trim();
  }
}

// Evaluate/Reset must be serialized by the adapter, outside the loader lock.
// The caller owns complete D3D11 state restoration (a feature made again clears it) and a private output resource.
// Evaluate records on the device's immediate context: this backend's fence is signalled there.
class Backend {
 private:
  Microsoft::WRL::ComPtr<ID3D11Device> device_;
  NVSDK_NGX_Parameter* parameters_ = nullptr;
  NVSDK_NGX_Handle* feature_ = nullptr;
  std::atomic<const char*> status_ = "Not initialized; game TAA";
  std::wstring cache_path_;
  uint32_t width_ = 0;  // the last evaluation's input
  uint32_t height_ = 0;
  uint32_t output_width_ = 0;
  uint32_t output_height_ = 0;
  Mode mode_ = Mode::DLAA;
  uint32_t preset_ = NVSDK_NGX_DLSS_Hint_Render_Preset_Default;
  int create_flags_ = 0;
  // What the feature was made with: NGX's sizes at its output size, their mode, the creation size.
  twattila::dlaa_helper::NgxRenderSizes sizes_ = {};
  twattila::dlaa_helper::NgxModeChoice choice_;
  uint32_t created_width_ = 0;
  uint32_t created_height_ = 0;
  uint64_t features_released_ = 0;
  // The creation refused last (its input and output size, preset and flags): the next refusal of the same one ends DLSS here.
  std::optional<std::array<uint32_t, 6>> refused_;
  bool initialized_ = false;
  bool failed_ = false;
  bool first_frame_ = true;
  // Why DLSS cannot run, for FSR in its place (dlaa_bridge.h DLSS_REFUSED_*, 0: it can): it could not start on this GPU (no
  // nvngx_dlss.dll, no Super Resolution, an old driver, no NGX on a live device), or it was refused a feature. Kept across
  // Reset (Fail resets the rest); cleared by a successful init and by AskAgain.
  uint32_t unavailable_ = 0;
  // Evaluation::exposure's texture (immutable 1x1 R16F), made again when the value or the device changes.
  Microsoft::WRL::ComPtr<ID3D11Texture2D> exposure_texture_;
  float exposure_value_ = 0.f;
  // NVIDIA's guide 5.5: the feature and NGX freed only once no evaluation that used them can still run. This backend's
  // fence: signalled after each evaluation (the next reconfigure waits for it) and behind everything queued when a
  // release is due.
  Microsoft::WRL::ComPtr<ID3D11DeviceContext4> idle_context_;
  Microsoft::WRL::ComPtr<ID3D11Fence> idle_fence_;
  HANDLE idle_event_ = nullptr;
  uint64_t idle_value_ = 0;

  static void LogResult(const char* operation, const NVSDK_NGX_Result result) {
    std::ostringstream message;
    message << "[Tales DLSS] " << operation << ": NGX result 0x"
            << std::hex << static_cast<uint32_t>(result);
    reshade::log::message(
        (NVSDK_NGX_FAILED(result) ? reshade::log::level::warning : reshade::log::level::info),
        message.str().c_str());
  }

  bool Fail(const char* operation, const NVSDK_NGX_Result result, const char* status) {
    LogResult(operation, result);
    // Keep the device identity so unsupported initialization is not retried every frame.
    auto failed_device = device_;
    Reset();
    device_ = failed_device;
    failed_ = true;
    status_.store(status, std::memory_order_relaxed);
    return false;
  }

  // A feature that NVIDIA's runtime does not make or run: the end of DLSS here until AskAgain. A GPU reset is no reason to give it up.
  bool Refuse(const char* operation, const NVSDK_NGX_Result result, const char* status) {
    unavailable_ = (device_->GetDeviceRemovedReason() == S_OK) ? twattila::dlaa_bridge::DLSS_REFUSED_FEATURE : 0u;
    return Fail(operation, result, (result == NVSDK_NGX_Result_FAIL_OutOfGPUMemory) ? "DLSS refused: not enough video memory" : status);
  }

  // DLSS cannot start here: its end until the game restarts, FSR in its place. A GPU reset is no reason to give it up.
  bool FailStart(const char* operation, const NVSDK_NGX_Result result, const char* status) {
    unavailable_ = (device_->GetDeviceRemovedReason() == S_OK) ? twattila::dlaa_bridge::DLSS_REFUSED_START : 0u;
    return Fail(operation, result, status);
  }

  // NGX's runtime, capabilities and this backend's fence on `device`, once; false: DLSS cannot run (the status says why).
  bool Start(const Microsoft::WRL::ComPtr<ID3D11Device>& device) {
    if (device_ != nullptr && device_ != device) {
      Reset();
    }
    if (failed_) return false;
    if (initialized_) return true;
    device_ = device;
    // nvngx_dlss.dll next to this addon, next to the game, or (development builds) in the SDK.
    const auto library = FindDlssLibrary();
    const auto& runtime_folder = library.folder;
    if (runtime_folder.empty()) {
      return FailStart("nvngx_dlss.dll not found", NVSDK_NGX_Result_FAIL_FeatureNotFound,
                       "nvngx_dlss.dll not found next to the addon or the game");
    }
    reshade::log::message(reshade::log::level::info,
                          ("[Tales DLSS] Using nvngx_dlss.dll " + std::to_string(library.version[0]) + "."
                           + std::to_string(library.version[1]) + "." + std::to_string(library.version[2]) + " from "
                           + std::string(reinterpret_cast<const char*>(std::filesystem::path(runtime_folder).u8string().c_str())))
                              .c_str());
    std::array<wchar_t, MAX_PATH + 1> temp_path = {};
    const auto temp_length = GetTempPathW(static_cast<DWORD>(temp_path.size()), temp_path.data());
    if (temp_length == 0 || temp_length >= temp_path.size()) {
      return FailStart("GetTempPathW", NVSDK_NGX_Result_FAIL_UnableToWriteToAppDataPath,
                       "NGX cache path unavailable");
    }
    cache_path_.assign(temp_path.data(), temp_length);
    cache_path_ += L"RenoDX_TalesOfArise_DLSS";
    if (!CreateDirectoryW(cache_path_.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) {
      return FailStart("CreateDirectoryW NGX cache", NVSDK_NGX_Result_FAIL_UnableToWriteToAppDataPath,
                       "NGX cache directory unavailable");
    }
    const auto cache_attributes = GetFileAttributesW(cache_path_.c_str());
    if (cache_attributes == INVALID_FILE_ATTRIBUTES || (cache_attributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
      return FailStart("NGX cache is not a directory", NVSDK_NGX_Result_FAIL_UnableToWriteToAppDataPath,
                       "NGX cache directory invalid");
    }
    // This backend's fence, made before any feature (Reset and the reconfigure wait on it).
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> immediate_context;
    device_->GetImmediateContext(&immediate_context);
    Microsoft::WRL::ComPtr<ID3D11Device5> device5;
    idle_event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (idle_event_ == nullptr || FAILED(immediate_context.As(&idle_context_)) || FAILED(device_.As(&device5))
        || FAILED(device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&idle_fence_)))) {
      return FailStart("D3D11.4 fence", NVSDK_NGX_Result_FAIL_PlatformError, "DLAA/DLSS needs D3D11.4");
    }
    const wchar_t* runtime_paths[] = {runtime_folder.c_str()};
    const NVSDK_NGX_FeatureCommonInfo common_info = {
        .PathListInfo = {.Path = runtime_paths, .Length = 1},
        .InternalData = nullptr,
        .LoggingInfo = {.LoggingCallback = nullptr, .MinimumLoggingLevel = NVSDK_NGX_LOGGING_LEVEL_OFF, .DisableOtherLoggingSinks = false},
    };
    // The injected renderer owns this identity, not the game's UE project or another title's app ID.
    auto result = NVSDK_NGX_D3D11_Init_with_ProjectID(
        PROJECT_ID, NVSDK_NGX_ENGINE_TYPE_CUSTOM, ENGINE_VERSION, cache_path_.c_str(), device_.Get(), &common_info);
    if (NVSDK_NGX_FAILED(result)) {
      return FailStart("Init_with_ProjectID", result, "NGX initialization failed");
    }
    initialized_ = true;
    result = NVSDK_NGX_D3D11_GetCapabilityParameters(&parameters_);
    if (NVSDK_NGX_FAILED(result)) {
      return FailStart("GetCapabilityParameters", result, "NGX capabilities unavailable");
    }
    if (parameters_ == nullptr) {
      return FailStart("GetCapabilityParameters returned null", NVSDK_NGX_Result_FAIL_InvalidParameter,
                       "NGX capabilities unavailable");
    }
    // The driver's age before the capability [NV: DLSS Programming Guide 310.6.0 5.2.6, its sample; RTX Remix rtx_ngx_wrapper.cpp:436-462]:
    // with a driver too old Super Resolution is not available either, and only this answer says what helps.
    int needs_driver_update = 0;
    if (NVSDK_NGX_SUCCEED(NVSDK_NGX_Parameter_GetI(
            parameters_, NVSDK_NGX_Parameter_SuperSampling_NeedsUpdatedDriver, &needs_driver_update))
        && needs_driver_update != 0) {
      unsigned int major = 0;
      unsigned int minor = 0;
      if (NVSDK_NGX_SUCCEED(NVSDK_NGX_Parameter_GetUI(parameters_, NVSDK_NGX_Parameter_SuperSampling_MinDriverVersionMajor, &major))
          && NVSDK_NGX_SUCCEED(NVSDK_NGX_Parameter_GetUI(parameters_, NVSDK_NGX_Parameter_SuperSampling_MinDriverVersionMinor, &minor))) {
        reshade::log::message(reshade::log::level::warning,
                              std::format("[Tales DLSS] DLSS needs NVIDIA driver {}.{:02} or newer.", major, minor).c_str());
      }
      return FailStart("Driver capability", NVSDK_NGX_Result_FAIL_OutOfDate,
                       "DLAA/DLSS requires newer driver");
    }
    int available = 0;
    result = NVSDK_NGX_Parameter_GetI(parameters_, NVSDK_NGX_Parameter_SuperSampling_Available, &available);
    if (NVSDK_NGX_FAILED(result) || available == 0) {
      return FailStart("SuperSampling capability", NVSDK_NGX_Result_FAIL_FeatureNotSupported,
                       "DLAA/DLSS not supported");
    }
    unavailable_ = 0;
    LogResult("Initialized public D3D11 NGX SDK", NVSDK_NGX_Result_Success);
    return true;
  }

 public:
  Backend() = default;
  Backend(const Backend&) = delete;
  Backend& operator=(const Backend&) = delete;

  Backend(Backend&& other) { *this = std::move(other); }

  Backend& operator=(Backend&& other) {
    if (this == &other) return *this;
    Reset();
    device_ = std::move(other.device_);
    parameters_ = std::exchange(other.parameters_, nullptr);
    feature_ = std::exchange(other.feature_, nullptr);
    status_.store(other.status_.exchange("Not initialized; game TAA", std::memory_order_relaxed),
                  std::memory_order_relaxed);
    cache_path_ = std::move(other.cache_path_);
    width_ = std::exchange(other.width_, 0);
    height_ = std::exchange(other.height_, 0);
    output_width_ = std::exchange(other.output_width_, 0);
    output_height_ = std::exchange(other.output_height_, 0);
    mode_ = std::exchange(other.mode_, Mode::DLAA);
    preset_ = std::exchange(other.preset_, NVSDK_NGX_DLSS_Hint_Render_Preset_Default);
    create_flags_ = std::exchange(other.create_flags_, 0);
    sizes_ = other.sizes_;
    choice_ = other.choice_;
    created_width_ = other.created_width_;
    created_height_ = other.created_height_;
    features_released_ += other.features_released_;
    refused_ = std::exchange(other.refused_, std::nullopt);
    initialized_ = std::exchange(other.initialized_, false);
    failed_ = std::exchange(other.failed_, false);
    first_frame_ = std::exchange(other.first_frame_, true);
    unavailable_ = std::exchange(other.unavailable_, 0);
    exposure_texture_ = std::move(other.exposure_texture_);
    exposure_value_ = std::exchange(other.exposure_value_, 0.f);
    idle_context_ = std::move(other.idle_context_);
    idle_fence_ = std::move(other.idle_fence_);
    idle_event_ = std::exchange(other.idle_event_, nullptr);
    idle_value_ = std::exchange(other.idle_value_, 0);
    return *this;
  }

  ~Backend() { Reset(); }

  // Every object dropped without NGX or D3D calls: under the loader lock (Reset), and at the helper's end, where the
  // game's GPU that this backend's work waits on is gone.
  void Abandon() {
    feature_ = nullptr;
    parameters_ = nullptr;
    initialized_ = false;
    device_.Detach();
    exposure_texture_.Detach();
    idle_context_.Detach();
    idle_fence_.Detach();
  }

  // The feature alone, NGX kept on its device [NV: RTX Remix a437ee8 rtx_context.cpp:451-465, the upscaler before is released, NGX goes
  // with the device; Streamline sl.dlss_d dlss_dEntry.cpp:1180-1206]. Its memory goes with it (FreeMemOnReleaseFeature, set at its
  // creation); the next Evaluate makes it again.
  void ReleaseFeature() {
    if (feature_ != nullptr) {
      // NVIDIA's guide 5.5: no evaluation of the feature may still run (a removed device runs none). The marker follows
      // everything this device queued (also a failed create's or evaluation's recording); a failed Signal leaves the
      // fence below it, and the wait reports that.
      if (device_->GetDeviceRemovedReason() == S_OK) {
        idle_context_->Signal(idle_fence_.Get(), ++idle_value_);
        idle_context_->Flush();
        twattila::dlaa_helper::WaitForGpuBeforeRelease(idle_fence_.Get(), idle_event_, idle_value_, twattila::dlaa_helper::GPU_WAIT_TIMEOUT, "DLSS");
      }
      const auto result = NVSDK_NGX_D3D11_ReleaseFeature(feature_);
      if (NVSDK_NGX_FAILED(result)) {
        LogResult("ReleaseFeature", result);
      }
      feature_ = nullptr;
      ++features_released_;
    }
    first_frame_ = true;
  }

  void Reset() {
    if (ShutdownInProgress()) {
      Abandon();
    }
    ReleaseFeature();
    if (parameters_ != nullptr) {
      const auto result = NVSDK_NGX_D3D11_DestroyParameters(parameters_);
      if (NVSDK_NGX_FAILED(result)) {
        LogResult("DestroyParameters", result);
      }
      parameters_ = nullptr;
    }
    if (initialized_) {
      const auto result = NVSDK_NGX_D3D11_Shutdown1(device_.Get());
      if (NVSDK_NGX_FAILED(result)) {
        LogResult("Shutdown1", result);
      }
    }
    if (idle_event_ != nullptr) {
      CloseHandle(std::exchange(idle_event_, nullptr));
    }
    idle_fence_.Reset();
    idle_context_.Reset();
    idle_value_ = 0;
    exposure_texture_.Reset();
    exposure_value_ = 0.f;
    initialized_ = false;
    failed_ = false;
    refused_.reset();
    first_frame_ = true;
    width_ = 0;
    height_ = 0;
    output_width_ = 0;
    output_height_ = 0;
    mode_ = Mode::DLAA;
    preset_ = NVSDK_NGX_DLSS_Hint_Render_Preset_Default;
    cache_path_.clear();
    device_.Reset();
    status_.store("Not initialized; game TAA", std::memory_order_relaxed);
  }

  const char* Status() const {
    return status_.load(std::memory_order_relaxed);
  }

  bool Failed() const {
    return failed_;
  }

  // NGX's runtime started, or refused: the next request starts nothing.
  bool Settled() const {
    return initialized_ || failed_;
  }

  uint32_t Unavailable() const {
    return unavailable_;
  }

  // The player chose something else that asks for a feature: the next request starts anew.
  void AskAgain() {
    Reset();
    unavailable_ = 0;
  }

  // Features let go so far.
  uint64_t FeaturesReleased() const {
    return features_released_;
  }

  // NGX's render sizes at an output size, its runtime started on `device` for them; all zero where DLSS cannot run.
  twattila::dlaa_helper::NgxRenderSizes RenderSizes(const Microsoft::WRL::ComPtr<ID3D11Device>& device, uint32_t output_width,
                                                    uint32_t output_height) {
    if (!Start(device)) return {};
    return twattila::dlaa_helper::ReadRenderSizes(NGX_DLSS_GET_OPTIMAL_SETTINGS, parameters_, output_width, output_height);
  }

  bool Evaluate(ID3D11DeviceContext* context, const Evaluation& evaluation) {
    if (context == nullptr || evaluation.color == nullptr || evaluation.depth == nullptr
        || evaluation.motion_vectors == nullptr || evaluation.output == nullptr
        || evaluation.output == evaluation.color || evaluation.width == 0 || evaluation.height == 0
        || (evaluation.output_width == 0) != (evaluation.output_height == 0)
        || !std::isfinite(evaluation.jitter_x) || !std::isfinite(evaluation.jitter_y)
        || !std::isfinite(evaluation.pre_exposure) || evaluation.pre_exposure <= 0.f
        || !std::isfinite(evaluation.exposure) || evaluation.exposure < 0.f) {
      status_.store("Invalid temporal inputs; game TAA", std::memory_order_relaxed);
      return false;
    }
    const auto output_width = (evaluation.output_width == 0 ? evaluation.width : evaluation.output_width);
    const auto output_height = (evaluation.output_height == 0 ? evaluation.height : evaluation.output_height);
    switch (evaluation.mode) {
      case Mode::DLAA:
        if (evaluation.width != output_width || evaluation.height != output_height) {
          status_.store("DLAA requires native rendering dimensions; game TAA", std::memory_order_relaxed);
          return false;
        }
        break;
      case Mode::DLSS_QUALITY:
      case Mode::DLSS_BALANCED:
      case Mode::DLSS_PERFORMANCE:
        if (evaluation.width >= output_width || evaluation.height >= output_height) {
          status_.store("DLSS requires lower-resolution input; game TAA", std::memory_order_relaxed);
          return false;
        }
        break;
      case Mode::DLSS_CUSTOM:
        if (evaluation.width > output_width || evaluation.height > output_height
            || static_cast<uint64_t>(evaluation.width) * 100 < output_width
            || static_cast<uint64_t>(evaluation.height) * 100 < output_height
            || (evaluation.width == output_width) != (evaluation.height == output_height)
            || std::abs(static_cast<float>(evaluation.width) / output_width
                        - static_cast<float>(evaluation.height) / output_height)
                   > 2.f / std::min(output_width, output_height)) {
          status_.store("Custom DLSS requires 1-100% rendering dimensions; game TAA", std::memory_order_relaxed);
          return false;
        }
        break;
      case Mode::DLSS_ULTRA_PERFORMANCE:
        if (static_cast<float>(evaluation.width) / output_width < .32f
            || static_cast<float>(evaluation.width) / output_width > .35f
            || static_cast<float>(evaluation.height) / output_height < .32f
            || static_cast<float>(evaluation.height) / output_height > .35f
            || std::abs(static_cast<float>(evaluation.width) / output_width
                        - static_cast<float>(evaluation.height) / output_height)
                   > 2.f / std::min(output_width, output_height)) {
          status_.store("Ultra Performance requires about 33% rendering dimensions; game TAA", std::memory_order_relaxed);
          return false;
        }
        break;
      case Mode::DLSS_ULTRA_QUALITY:
        if (static_cast<float>(evaluation.width) / output_width < .74f
            || static_cast<float>(evaluation.width) / output_width > .80f
            || static_cast<float>(evaluation.height) / output_height < .74f
            || static_cast<float>(evaluation.height) / output_height > .80f
            || std::abs(static_cast<float>(evaluation.width) / output_width
                        - static_cast<float>(evaluation.height) / output_height)
                   > 2.f / std::min(output_width, output_height)) {
          status_.store("Ultra Quality requires about 77% rendering dimensions; game TAA", std::memory_order_relaxed);
          return false;
        }
        break;
      default:
        status_.store("Unknown anti-aliasing mode; game TAA", std::memory_order_relaxed);
        return false;
    }
    renodx::utils::directx::TryNativeFromReShadeProxy(&context);
    if (context->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) {
      status_.store("Immediate context required; game TAA", std::memory_order_relaxed);
      return false;
    }

    Microsoft::WRL::ComPtr<ID3D11Device> device;
    context->GetDevice(device.GetAddressOf());
    const std::array<ID3D11Resource*, 4> resources = {
        evaluation.color, evaluation.depth, evaluation.motion_vectors, evaluation.output};
    // Either format of each [NV: DLSS Programming Guide 310.9.16 3.3: motion "RG32_FLOAT or RG16_FLOAT", depth "any
    // format with one channel in it"]: the bridge's motion follows its row, its depth a test switch's R16_FLOAT.
    constexpr std::array<std::array<DXGI_FORMAT, 2>, 4> FORMATS = {{
        {DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT},
        {DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R16_FLOAT},
        {DXGI_FORMAT_R16G16_FLOAT, DXGI_FORMAT_R32G32_FLOAT},
        {DXGI_FORMAT_R16G16B16A16_FLOAT, DXGI_FORMAT_R16G16B16A16_FLOAT}}};
    std::array<Microsoft::WRL::ComPtr<ID3D11Texture2D>, 4> textures;
    std::array<DXGI_FORMAT, 4> formats = {};  // the creation's line
    for (uint32_t index = 0; index < resources.size(); ++index) {
      if (FAILED(resources[index]->QueryInterface(IID_PPV_ARGS(textures[index].GetAddressOf())))) {
        status_.store("Texture2D temporal inputs required; game TAA", std::memory_order_relaxed);
        return false;
      }
      D3D11_TEXTURE2D_DESC desc = {};
      textures[index]->GetDesc(&desc);
      formats[index] = desc.Format;
      const bool output = index == 3;
      const bool four_channel_motion = index == 2 && evaluation.motion_four_channels
                                       && (desc.Format == DXGI_FORMAT_R32G32B32A32_FLOAT || desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT);
      if ((desc.Format != FORMATS[index][0] && desc.Format != FORMATS[index][1] && !four_channel_motion) || desc.MipLevels != 1 || desc.ArraySize != 1
          || desc.SampleDesc.Count != 1 || (desc.BindFlags & D3D11_BIND_SHADER_RESOURCE) == 0
          || (output && ((desc.BindFlags & D3D11_BIND_UNORDERED_ACCESS) == 0 || desc.Width != output_width || desc.Height != output_height))
          || (!output && (desc.Width < evaluation.width || desc.Height < evaluation.height))) {
        constexpr std::array<const char*, 4> STATUSES = {
            "Temporal color format or dimensions invalid; game TAA",
            "Temporal depth format or dimensions invalid; game TAA",
            "Temporal motion format or dimensions invalid; game TAA",
            "Temporal output format or dimensions invalid; game TAA"};
        status_.store(STATUSES[index], std::memory_order_relaxed);
        return false;
      }
      Microsoft::WRL::ComPtr<ID3D11Device> owner;
      textures[index]->GetDevice(owner.GetAddressOf());
      // ReShade hooks native resources' GetDevice to return its proxy; unwrap only a borrowed identity.
      auto* native_owner = owner.Get();
      renodx::utils::directx::TryNativeFromReShadeProxy(&native_owner);
      if (native_owner != device.Get()) {
        status_.store("Temporal textures belong to another device; game TAA", std::memory_order_relaxed);
        return false;
      }
    }
    if (textures[3] == textures[0] || textures[3] == textures[1] || textures[3] == textures[2]) {
      status_.store("Private non-aliasing output required; game TAA", std::memory_order_relaxed);
      return false;
    }
    if (!Start(device)) return false;

    // NVIDIA's create and evaluate calls. Test builds only (RENODX_TW_TEST_DLSS_TIMING through
    // RENODX_TW_CONTROL_DEFINES; the X38 job): each call's GPU time (D3D11 timestamps, waited for at once, at most 1 s)
    // and CPU time, one log line each; a failed query or a disjoint interval logs no time.
    const auto timed = [&](const char* call_name, const auto& call) {
#if defined(RENODX_TW_TEST_DLSS_TIMING)
      Microsoft::WRL::ComPtr<ID3D11Query> disjoint_query;
      Microsoft::WRL::ComPtr<ID3D11Query> begin_query;
      Microsoft::WRL::ComPtr<ID3D11Query> end_query;
      const D3D11_QUERY_DESC disjoint_desc = {.Query = D3D11_QUERY_TIMESTAMP_DISJOINT, .MiscFlags = 0};
      const D3D11_QUERY_DESC timestamp_desc = {.Query = D3D11_QUERY_TIMESTAMP, .MiscFlags = 0};
      const bool queries_made = SUCCEEDED(device_->CreateQuery(&disjoint_desc, disjoint_query.GetAddressOf()))
                                && SUCCEEDED(device_->CreateQuery(&timestamp_desc, begin_query.GetAddressOf()))
                                && SUCCEEDED(device_->CreateQuery(&timestamp_desc, end_query.GetAddressOf()));
      if (queries_made) {
        context->Begin(disjoint_query.Get());
        context->End(begin_query.Get());
      }
      LARGE_INTEGER cpu_begin = {};
      QueryPerformanceCounter(&cpu_begin);
      const auto result = call();
      LARGE_INTEGER cpu_end = {};
      QueryPerformanceCounter(&cpu_end);
      LARGE_INTEGER cpu_frequency = {};
      QueryPerformanceFrequency(&cpu_frequency);
      const double cpu_ms = 1000.0 * static_cast<double>(cpu_end.QuadPart - cpu_begin.QuadPart) / static_cast<double>(cpu_frequency.QuadPart);
      std::string gpu_text = "GPU none";
      if (queries_made) {
        context->End(end_query.Get());
        context->End(disjoint_query.Get());
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT gpu_frequency = {};
        HRESULT ready = S_FALSE;
        const ULONGLONG deadline = GetTickCount64() + 1000;
        while ((ready = context->GetData(disjoint_query.Get(), &gpu_frequency, sizeof(gpu_frequency), 0)) == S_FALSE
               && GetTickCount64() < deadline) {
          YieldProcessor();
        }
        uint64_t gpu_begin = 0;
        uint64_t gpu_end = 0;
        if (ready == S_OK && gpu_frequency.Disjoint == FALSE && gpu_frequency.Frequency != 0
            && context->GetData(begin_query.Get(), &gpu_begin, sizeof(gpu_begin), 0) == S_OK
            && context->GetData(end_query.Get(), &gpu_end, sizeof(gpu_end), 0) == S_OK) {
          const double gpu_ms = 1000.0 * static_cast<double>(gpu_end - gpu_begin) / static_cast<double>(gpu_frequency.Frequency);
          gpu_text = std::format("GPU {:.4f} ms", gpu_ms);
        }
      }
      static uint64_t calls = 0;
      reshade::log::message(reshade::log::level::info,
                            std::format("[Tales DLSS] timing: {} {} input {}x{} {} CPU {:.4f} ms", call_name, ++calls,
                                        evaluation.width, evaluation.height, gpu_text, cpu_ms)
                                .c_str());
      return result;
#else
      return call();
#endif
    };

    // NGX's Default is judged as the preset it stands for at this scale.
    const uint32_t model = twattila::upscaler_feed::NamedPreset(evaluation.preset, static_cast<float>(evaluation.width) / static_cast<float>(output_width));
    bool create_feature = feature_ == nullptr || output_width_ != output_width || output_height_ != output_height
                          || mode_ != evaluation.mode || preset_ != evaluation.preset || create_flags_ != evaluation.create_flags;
    if (!create_feature && (width_ != evaluation.width || height_ != evaluation.height)) {
      // Another input size alone keeps the feature and its history: each evaluation hands its own size over as the render
      // subrectangle [NV: Streamline 2.14.16 source/plugins/sl.dlss/dlssEntry.cpp:346-356 the drawn size is no reason to
      // make it anew, :465-466 made at the mode's optimal size, :733-734 each frame's own size; DLSS Programming Guide
      // 310.9.16 3.2.2, 3.2.2.1]. The mode is this file's choice by the size, so a size nearer to another mode's is a
      // change of mode, as Streamline's; outside the mode's range the evaluation would fail.
      const auto choice = twattila::dlaa_helper::ChooseNgxMode(sizes_, evaluation.width, evaluation.height, output_width, output_height);
      create_feature = !choice_.inside_range || choice.mode != choice_.mode
                       || CreatesAtActive(choice.inside_range, model, evaluation.width, evaluation.height, created_width_, created_height_)
                       // L / M cost what they were made for (3.2.2.1 (3)), and NVIDIA's callers make the feature anew when the player
                       // picks another mode, whatever the size (dlssEntry.cpp:346; RTX Remix a437ee8 rtx_dlss.cpp:146-156).
                       // [OURS OP-380: until the bridge tells the pick itself: it tells sizes alone, and no game here changes its own by
                       // default, so made larger than this size asks for = another pick.] One pixel more is a late frame's.
                       || CreatesAtActive(true, model, created_width_, created_height_, std::max(evaluation.width, sizes_[choice.mode].width) + 1,
                                          std::max(evaluation.height, sizes_[choice.mode].height) + 1);
    }
    if (create_feature) {
      // Check only during reconfiguration, not on the per-frame evaluation path.
      const auto sizes = twattila::dlaa_helper::ReadRenderSizes(NGX_DLSS_GET_OPTIMAL_SETTINGS, parameters_, output_width, output_height);
      const auto choice = twattila::dlaa_helper::ChooseNgxMode(sizes, evaluation.width, evaluation.height, output_width, output_height);
      static const long test_no_size_width = twattila::dlaa_helper::TestCallAt(L"RENODX_TW_TEST_DLSS_NO_SIZE_WIDTH");
      if (!choice.known
          || (test_no_size_width != 0 && output_width == static_cast<uint32_t>(test_no_size_width) && evaluation.width != output_width)) {
        // No size for this mode at this output size: no other answer comes at the next frame.
        return Refuse("GetOptimalSettings", NVSDK_NGX_Result_FAIL_InvalidParameter, "NVIDIA's runtime gives no size for this mode");
      }
      const auto& selected = sizes[choice.mode];
      if (feature_ != nullptr) {
        // The card idle first [NV: Donut src/render/DLSS-DX12.cpp:114 waitForIdle; DLSS Programming Guide 5.5], also with what this request queued
        // before (its wait for the game's own work): Windows defers a destruction until everything queued before it is done, unless the driver
        // vouches for it [Microsoft: D3DDDICB_DESTROYALLOCATION2FLAGS, AssumeNotInUse; which one NVIDIA's passes is not known]. Not proven
        // done on a live device (a removed one runs none): this request only, the next asks again.
        if (device_->GetDeviceRemovedReason() == S_OK) {
          idle_context_->Signal(idle_fence_.Get(), ++idle_value_);
          idle_context_->Flush();
          if (!twattila::dlaa_helper::WaitForGpu(idle_fence_.Get(), idle_event_, idle_value_, twattila::dlaa_helper::GPU_WAIT_TIMEOUT)) {
            status_.store("DLAA/DLSS: its GPU work did not finish", std::memory_order_relaxed);
            first_frame_ = true;
            return false;
          }
        }
        const auto result = NVSDK_NGX_D3D11_ReleaseFeature(feature_);
        feature_ = nullptr;
        ++features_released_;
        if (NVSDK_NGX_FAILED(result)) {
          // No end for DLSS [NV: Donut src/render/DLSS-DX12.cpp:115 does not read this answer].
          LogResult("ReleaseFeature during resize/mode change", result);
        }
        first_frame_ = true;
        // Gone before the new one is made: both side by side take the larger one's memory twice [NV: Donut src/render/DLSS-DX12.cpp:112-119,
        // :144-148: waitForIdle, ReleaseFeature, CreateFeature]. D3D12 frees at the release, D3D11 needs this.
        DestroyReleased(context, device_.Get());
      }
      // Inside NVIDIA's range: the SDK's creation dimensions (the active subrectangle may differ), or the active size
      // for L / M above them. Outside it exactly the active size: NVIDIA reports no dynamic range below 50% (Ultra
      // Performance min = max = optimal).
      const bool create_at_active = CreatesAtActive(choice.inside_range, model, evaluation.width, evaluation.height,
                                                    selected.width, selected.height);
      NVSDK_NGX_DLSS_Create_Params create = {
          .Feature = {.InWidth = (create_at_active ? evaluation.width : selected.width),
                      .InHeight = (create_at_active ? evaluation.height : selected.height),
                      .InTargetWidth = output_width,
                      .InTargetHeight = output_height,
                      .InPerfQualityValue = twattila::dlaa_helper::NGX_MODES[choice.mode]},
          .InFeatureCreateFlags = evaluation.create_flags,
          .InEnableOutputSubrects = false,
      };
      // Every mode's hint: NVIDIA picks the mode's preset by the input / output ratio, which can differ from the
      // selected one (Custom; Ryse v20: 40% used its default M). A preset forced in the NVIDIA app or Profile
      // Inspector overrides these.
      for (const char* preset_name : {NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_DLAA, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Quality,
                                      NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Balanced, NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_Performance,
                                      NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_UltraPerformance,
                                      NVSDK_NGX_Parameter_DLSS_Hint_Render_Preset_UltraQuality}) {
        NVSDK_NGX_Parameter_SetUI(parameters_, preset_name, evaluation.preset);
      }
      NVSDK_NGX_Parameter_SetI(parameters_, NVSDK_NGX_Parameter_FreeMemOnReleaseFeature, 1);
      static const long test_fails_at = twattila::dlaa_helper::TestCallAt(L"RENODX_TW_TEST_DLSS_CREATE_FAILS");
      // Each creation at this input width refused, for good (0: none).
      static const long test_fails_width = twattila::dlaa_helper::TestCallAt(L"RENODX_TW_TEST_DLSS_CREATE_FAILS_WIDTH");
      static long test_creations = 0;
      const auto result = (++test_creations == test_fails_at || (test_fails_width != 0 && evaluation.width == static_cast<uint32_t>(test_fails_width)))
                              ? NVSDK_NGX_Result_FAIL_OutOfGPUMemory
                              : timed("create", [&] { return NGX_D3D11_CREATE_DLSS_EXT(context, &feature_, parameters_, &create); });
      const std::array<uint32_t, 6> asked = {evaluation.width, evaluation.height, output_width,
                                             output_height, evaluation.preset, static_cast<uint32_t>(evaluation.create_flags)};
      if (NVSDK_NGX_FAILED(result) || feature_ == nullptr) {
        // What it left goes before anything else is made [NV: RTX Remix a437ee8 rtx_ngx_wrapper.cpp:687-691].
        if (feature_ != nullptr) {
          NVSDK_NGX_D3D11_ReleaseFeature(std::exchange(feature_, nullptr));
        }
        DestroyReleased(context, device_.Get());
        // Made again once [NV: Streamline 2.14.16 source/plugins/sl.dlss/dlssEntry.cpp:356: without a feature the next evaluation does].
        // Refused again, another upscaler runs until the player chooses something else, as RTX Remix ends it (a437ee8 rtx_dlss.cpp:200-215,
        // :258-262, :408-411): each try holds the game's own thread, and one that lasts would take that from every frame. Its step over
        // Ultra Performance is left out: the player's mode stays.
        if (refused_ == asked) {
          return Refuse("Create DLAA/DLSS, refused twice", result, "DLSS refused by NVIDIA's runtime");
        }
        refused_ = asked;
        LogResult("Create DLAA/DLSS (tried once more)", result);
        status_.store("DLAA/DLSS creation failed, tried once more; game TAA", std::memory_order_relaxed);
        return false;
      }
      if (refused_ == asked) refused_.reset();
      sizes_ = sizes;
      choice_ = choice;
      created_width_ = create.Feature.InWidth;
      created_height_ = create.Feature.InHeight;
      output_width_ = output_width;
      output_height_ = output_height;
      mode_ = evaluation.mode;
      preset_ = evaluation.preset;
      create_flags_ = evaluation.create_flags;
      first_frame_ = true;
      std::ostringstream inputs;
      inputs << "motion " << formats[2] << ", depth " << formats[1];
      reshade::log::message(reshade::log::level::info,
                            std::format("[Tales DLSS] {}; created at {}x{}; inputs: {}",
                                        twattila::dlaa_helper::DescribeNgxMode(sizes, choice, preset_, evaluation.width, evaluation.height, output_width_, output_height_),
                                        created_width_, created_height_, inputs.str())
                                .c_str());
      reshade::log::message(reshade::log::level::info,
                            ("[Tales DLSS] Loaded module nvngx_dlss.dll: " + LoadedModels(L"nvngx_dlss.dll", L"dlss")).c_str());
    }
    width_ = evaluation.width;
    height_ = evaluation.height;

    const bool exposure_by_value = evaluation.exposure_texture == nullptr && evaluation.exposure > 0.f;
    if (exposure_by_value && (exposure_texture_ == nullptr || exposure_value_ != evaluation.exposure)) {
      const uint16_t exposure_half = renodx::utils::float16::Encode(evaluation.exposure);
      const D3D11_TEXTURE2D_DESC exposure_desc = {
          .Width = 1,
          .Height = 1,
          .MipLevels = 1,
          .ArraySize = 1,
          .Format = DXGI_FORMAT_R16_FLOAT,
          .SampleDesc = {.Count = 1, .Quality = 0},
          .Usage = D3D11_USAGE_IMMUTABLE,
          .BindFlags = D3D11_BIND_SHADER_RESOURCE,
          .CPUAccessFlags = 0,
          .MiscFlags = 0,
      };
      const D3D11_SUBRESOURCE_DATA exposure_data = {.pSysMem = &exposure_half, .SysMemPitch = sizeof(exposure_half), .SysMemSlicePitch = 0};
      if (const HRESULT made = device_->CreateTexture2D(&exposure_desc, &exposure_data, exposure_texture_.ReleaseAndGetAddressOf()); FAILED(made)) {
        return Refuse("CreateTexture2D exposure", (made == E_OUTOFMEMORY ? NVSDK_NGX_Result_FAIL_OutOfGPUMemory : NVSDK_NGX_Result_FAIL_PlatformError),
                      "DLSS's exposure texture could not be made");
      }
      exposure_value_ = evaluation.exposure;
    }

    NVSDK_NGX_D3D11_DLSS_Eval_Params parameters = {
        .Feature = {.pInColor = evaluation.color, .pInOutput = evaluation.output, .InSharpness = 0.f},
        .pInDepth = evaluation.depth,
        .pInMotionVectors = evaluation.motion_vectors,
        .InJitterOffsetX = evaluation.jitter_x,
        .InJitterOffsetY = evaluation.jitter_y,
        .InRenderSubrectDimensions = {.Width = evaluation.width, .Height = evaluation.height},
        .InReset = (evaluation.reset || first_frame_ ? 1 : 0),
        .InMVScaleX = 1.f,
        .InMVScaleY = 1.f,
        .pInExposureTexture = (exposure_by_value ? exposure_texture_.Get() : evaluation.exposure_texture),
        .InPreExposure = evaluation.pre_exposure,
        .InExposureScale = 1.f,
    };
    static const long test_fails_at = twattila::dlaa_helper::TestCallAt(L"RENODX_TW_TEST_DLSS_EVALUATION_FAILS");
    static long test_evaluations = 0;
    const auto result = (++test_evaluations == test_fails_at)
                            ? NVSDK_NGX_Result_Fail
                            : timed("evaluation", [&] { return NGX_D3D11_EVALUATE_DLSS_EXT(context, feature_, parameters_, &parameters); });
    if (NVSDK_NGX_FAILED(result)) {
      // As a refused creation, at once [NV: RTX Remix a437ee8 rtx_dlss.cpp:348-349].
      return Refuse("Evaluate DLAA/DLSS", result, "DLSS's evaluation failed");
    }
    // Its evaluation's end, for the next reconfigure (main.cpp flushes the context after its own signal).
    idle_context_->Signal(idle_fence_.Get(), ++idle_value_);
    first_frame_ = false;
    switch (evaluation.mode) {
      case Mode::DLAA:
        status_.store("DLAA active (native resolution)", std::memory_order_relaxed);
        break;
      case Mode::DLSS_QUALITY:
        status_.store("DLSS Quality active (upscaling)", std::memory_order_relaxed);
        break;
      case Mode::DLSS_BALANCED:
        status_.store("DLSS Balanced active (upscaling)", std::memory_order_relaxed);
        break;
      case Mode::DLSS_PERFORMANCE:
        status_.store("DLSS Performance active (upscaling)", std::memory_order_relaxed);
        break;
      case Mode::DLSS_ULTRA_PERFORMANCE:
        status_.store("DLSS Ultra Performance active (upscaling)", std::memory_order_relaxed);
        break;
      case Mode::DLSS_ULTRA_QUALITY:
        status_.store("DLSS Ultra Quality active (upscaling)", std::memory_order_relaxed);
        break;
      case Mode::DLSS_CUSTOM:
        status_.store((evaluation.width == output_width && evaluation.height == output_height
                           ? "Custom active (native-resolution DLAA)"
                           : "Custom DLSS active (upscaling)"),
                      std::memory_order_relaxed);
        break;
    }
    return true;
  }
};

}  // namespace talesofarise::dlss
