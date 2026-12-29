/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The Total War DLAA helper (64-bit, renodx-tw-dlaa64.exe next to the addon): NVIDIA's DLSS runs only in 64-bit
// processes and Attila, Rome II and Thrones are 32-bit. The addon starts it with its process id; it opens the addon's
// shared memory and events (dlaa_bridge.h), makes a D3D11 device on the game's GPU, and for each request: its GPU waits
// for the addon's fence value, NVIDIA's DLAA runs on the shared textures (talesofarise_dlss/ngx_backend.hpp), the fence
// is signalled one higher (also after a failure, so the game never waits for nothing). Ray Reconstruction, when the
// addon asks with its guides, runs through D3D12 (rr_d3d12.hpp; nvngx_dlssd.dll next to nvngx_dlss.dll). Ray tracing
// requests (bridge v4: the addon's rt_scene.hpp) run on another D3D12 device (rt_d3d12.hpp). Frame generation requests
// (bridge v5: the addon's frame_generation.hpp, one per game present) present through Streamline's DLSS Frame Generation
// into a child window over the game's (fg_d3d12.hpp), or (bridge v23) through FSR's or XeSS's (fg_proxy_d3d12.hpp). AMD's FSR
// and Intel's XeSS (bridge v22) run on D3D12 too, in DLSS's place (upscale_d3d12.hpp). It quits with the game. It answers addons from bridge version OLDEST_VERSION on.
// Build (x64): see twattila/README.md.
#include <windows.h>

#include <d3d11_4.h>
#include <dbghelp.h>
#include <delayimp.h>
#include <DirectXPackedVector.h>
#include <dxgi1_6.h>
#include <io.h>
#include <nsight_graphics_sdk/NGFX_GPUTrace_D3D12.h>
#include <nsight_graphics_sdk/NGFX_GraphicsCapture_D3D12.h>
#include <psapi.h>
#include <share.h>
#include <shellapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <future>
#include <initializer_list>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

// R-899's PNG compression: stb_image_write's deflate (public domain / MIT; ReShade's copy), static in this file.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#include <deps/stb/stb_image_write.h>
#pragma clang diagnostic pop

#include "../../talesofarise_dlss/ngx_backend.hpp"
#include "../../../utils/path.hpp"
#include "../dlaa_bridge.h"
#include "./driver_profile.hpp"
#include "./fg_d3d12.hpp"
#include "./fg_proxy_d3d12.hpp"
#include "./motion_xy.hpp"
#include "./rr_d3d12.hpp"
#include "./rrg_d3d12.hpp"
#include "./rt_d3d12.hpp"
#if defined(RENODX_RECORDER)
#include "./rt_serve.h"
#endif
#include "./shared_block.hpp"
#include "./upscale_d3d12.hpp"

using Microsoft::WRL::ComPtr;

// ReShade's exports (this process stands in for ReShade): the backend's log lines into renodx-tw-dlaa64.log.
static FILE* log_file = nullptr;
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(HMODULE, uint32_t) { return true; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(HMODULE) {}
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  if (log_file == nullptr) return;
  std::fprintf(log_file, "%s\n", message);
  std::fflush(log_file);
}

// With the time: this log's other lines have none, and the game's log and Windows' events are read beside these.
static void LogWithTime(const char* message) {
  if (log_file == nullptr) return;
  SYSTEMTIME now = {};
  GetLocalTime(&now);
  std::fprintf(log_file, "%02d:%02d:%02d %s\n", now.wHour, now.wMinute, now.wSecond, message);
  std::fflush(log_file);
}

// A small dump beside the log, the last one only (`fault` null: the calling thread's place); false: none written.
static std::array<wchar_t, MAX_PATH> dump_path = {};
// The dump has one writer, the first thread that claims it (R-909: several WARP threads faulting at once each opened the
// file with share mode 0, every open but one failed and the dump stayed 0 bytes). False: another thread's; the caller
// waits for the end that thread brings.
static bool ClaimDump() {
#if defined(CONTROL_DUMP_UNCLAIMED)
  // R-909's control (tests only, through RENODX_TW_CONTROL_DEFINES): every thread writes, as before.
  return true;
#else
  static std::atomic<bool> claimed = false;
  return !claimed.exchange(true);
#endif
}
static bool WriteDump(EXCEPTION_POINTERS* fault) {
  const HANDLE file = CreateFileW(dump_path.data(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) return false;
  MINIDUMP_EXCEPTION_INFORMATION where = {.ThreadId = GetCurrentThreadId(), .ExceptionPointers = fault, .ClientPointers = FALSE};
  // The unloaded modules too: a call into one that is gone then names it.
  const bool dumped = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file,
                                        static_cast<MINIDUMP_TYPE>(MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules),
                                        (fault != nullptr) ? &where : nullptr, nullptr, nullptr)
                      != FALSE;
  CloseHandle(file);
  return dumped;
}

// The CRT's ends that skip OnUnhandledFault (its __fastfail): std::terminate (the main thread: an exception out of a noexcept
// function; another std::thread: any uncaught one, by its abort), a pure virtual call, an invalid CRT parameter. The main thread's
// other uncaught exceptions are OnUnhandledFault's ("Fault E06D7363"). Its line and a dump, then the process ends with `exit_code`
// (dlaa_bridge.h HELPER_EXIT_*), which the addon logs. Nothing allocated (a std::bad_alloc may be why); a second thread waits for the first's end.
[[noreturn]] static void StopOnCrtEnd(const char* why, uint32_t exit_code) {
  static std::atomic<bool> stopping = false;
  if (stopping.exchange(true)) Sleep(INFINITE);
  twattila::dlaa_helper::RrgMarker::Faulted();
  std::array<char, 512> line = {};
  std::snprintf(line.data(), line.size(), "[TW DLAA helper] Stopped: %s (exit code 0x%08X).", why, exit_code);
  try {
    if (const std::exception_ptr thrown = std::current_exception(); thrown != nullptr) std::rethrow_exception(thrown);
  } catch (const std::exception& thrown) {
    std::snprintf(line.data(), line.size(), "[TW DLAA helper] Stopped: %s: %s (exit code 0x%08X).", why, thrown.what(), exit_code);
  } catch (...) {
    // No-op: an exception that is no std::exception has no text.
  }
  LogWithTime(line.data());
  if (!ClaimDump()) {
    LogWithTime("[TW DLAA helper] No dump of its own: a faulting thread writes it.");
    Sleep(INFINITE);
  }
  LogWithTime(WriteDump(nullptr) ? "[TW DLAA helper] renodx-tw-dlaa64.dmp written." : "[TW DLAA helper] No dump.");
  TerminateProcess(GetCurrentProcess(), exit_code);
  for (;;) Sleep(INFINITE);
}

// A fault nothing handled: a line in the log and a small dump beside it. A later faulting thread logs its line and waits:
// the first one's return ends the process once its dump is written.
static LONG WINAPI OnUnhandledFault(EXCEPTION_POINTERS* fault) {
  twattila::dlaa_helper::RrgMarker::Faulted();
  const bool writes_dump = ClaimDump();
  const bool dumped = writes_dump && WriteDump(fault);
  HMODULE module = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                     static_cast<LPCWSTR>(fault->ExceptionRecord->ExceptionAddress), &module);
  std::array<char, MAX_PATH> module_path = {};
  if (module != nullptr) GetModuleFileNameA(module, module_path.data(), MAX_PATH);
  std::array<char, 512> line = {};
  std::snprintf(line.data(), line.size(), "[TW DLAA helper] Fault %08lX at %s+0x%llX, %s.", fault->ExceptionRecord->ExceptionCode, module_path.data(),
                reinterpret_cast<uint64_t>(fault->ExceptionRecord->ExceptionAddress) - reinterpret_cast<uint64_t>(module),
                writes_dump ? (dumped ? "renodx-tw-dlaa64.dmp written" : "no dump") : "the dump is another thread's");
  LogWithTime(line.data());
  if (!writes_dump) {
    Sleep(INFINITE);
  }
  return EXCEPTION_CONTINUE_SEARCH;
}

#if defined(RENODX_RRG)
// AMD FSR Ray Regeneration for ray tracing's scenes (R-2413): one a process, never deleted (its thread may be in AMD's code when
// the process ends). `game`: the process whose run the marker file's words belong to, the same for each helper it starts.
// `word`: Shared::rt_di_ok (null: no add-on reads it).
static twattila::dlaa_helper::RrgLibrary* NewRayRegeneration(const std::filesystem::path& folder, HANDLE game, bool details, volatile LONG* word) {
  FILETIME created = {};
  FILETIME exited = {};
  FILETIME kernel = {};
  FILETIME user = {};
  if (!GetProcessTimes(game, &created, &exited, &kernel, &user)) {
    GetSystemTimeAsFileTime(&created);  // refused: each helper counts as another run's
  }
  const auto* module = reinterpret_cast<const uint8_t*>(GetModuleHandleW(nullptr));
  const auto* headers = reinterpret_cast<const IMAGE_NT_HEADERS64*>(module + reinterpret_cast<const IMAGE_DOS_HEADER*>(module)->e_lfanew);
  return new twattila::dlaa_helper::RrgLibrary(
      {
          .folder = folder,
          .marker = folder / twattila::dlaa_helper::RrgMarker::FILE_NAME,
          .helper_version = headers->FileHeader.TimeDateStamp,  // build.ps1 /Brepro: a hash of this helper's code
          .session = (uint64_t{created.dwHighDateTime} << 32) | created.dwLowDateTime,
          .details = details,
      },
      word);
}
#endif

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
  // Windows' own libraries by their full place, before anything asks for them by name: us (build.ps1 delay-loads DXGI, Direct3D
  // and dbghelp.dll), the vendors' DLLs, the drivers, and Windows' own files, which delay-load each other by name (bcrypt.dll and
  // its neighbours: the signature check at the first graphics device). A name that is loaded is not searched again (Microsoft,
  // "Dynamic-link library search order"). ReShade's dxgi.dll / d3d11.dll / d3d12.dll in the game's folder stay out of this
  // process (its add-on load failed here, and its "errors loading add-ons" banner showed on frame generation's window; a
  // DevKit there crashed the helper). dbgcore.dll: dbghelp.dll's MiniDumpWriteDump is its. A name this Windows does not have
  // is passed over. test/tw_helper_dlls finds a name that is missing here (R-2961).
  for (const wchar_t* library : {L"dxgi.dll", L"d3d11.dll", L"d3d12.dll", L"version.dll", L"winmm.dll", L"cfgmgr32.dll", L"powrprof.dll", L"dwmapi.dll", L"dbgcore.dll", L"dbghelp.dll",
                                 L"bcrypt.dll", L"cryptbase.dll", L"cryptsp.dll", L"devobj.dll", L"drvstore.dll", L"iphlpapi.dll", L"profapi.dll", L"userenv.dll", L"wldp.dll", L"winhttp.dll", L"d3dscache.dll", L"dcomp.dll"}) {
    LoadLibraryExW(library, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
  }
  // MiniDumpWriteDump's address now, not first in a fault.
  __HrLoadAllImportsForDll("dbghelp.dll");
  int argument_count = 0;
  wchar_t** arguments = CommandLineToArgvW(GetCommandLineW(), &argument_count);
  if (arguments == nullptr || argument_count < 2) return static_cast<int>(twattila::dlaa_bridge::HELPER_EXIT_COMMAND_LINE);
  const DWORD game_id = std::wcstoul(arguments[1], nullptr, 10);

  std::wstring folder(MAX_PATH, L'\0');
  folder.resize(GetModuleFileNameW(nullptr, folder.data(), MAX_PATH));
  folder = folder.substr(0, folder.find_last_of(L"\\/"));
  const std::wstring log_path = folder + L"\\renodx-tw-dlaa64.log";
  // Started by the addon's watcher after the helper stopped, as "<game pid> rescue <LUID low> <LUID high>" and a
  // "<fence handle> <value>" for each set the game's GPU may still wait on, oldest first (dlaa_bridge.hpp; the handles
  // are the game's process's, taken from it here): the fences freed from this process, where ReShade counts no devices,
  // and its line after the stopped helper's.
  if (argument_count >= 7 && std::wcscmp(arguments[2], L"rescue") == 0) {
    using namespace twattila::dlaa_bridge;
    _wfopen_s(&log_file, log_path.c_str(), L"a");
    // The first step that failed, as the exit code (the addon logs it) and with its value here; the other sets are still
    // signalled.
    uint32_t failed_step = HELPER_EXIT_DONE;
    std::string why;
    const auto fail = [&](uint32_t step, std::string what) {
      if (failed_step != HELPER_EXIT_DONE) return;
      failed_step = step;
      why = std::move(what);
    };
    // SYNCHRONIZE: a set's wait also ends with the game.
    const HANDLE game = OpenProcess(PROCESS_DUP_HANDLE | SYNCHRONIZE, FALSE, game_id);
    if (game == nullptr) {
      fail(HELPER_EXIT_RESCUE_GAME, std::format("the game's process: error {}", GetLastError()));
    }
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter1> adapter;
    ComPtr<ID3D12Device> device;
    if (const HRESULT made = CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf())); FAILED(made)) {
      fail(HELPER_EXIT_RESCUE_FACTORY, std::format("DXGI factory 0x{:08X}", static_cast<uint32_t>(made)));
    } else if (const HRESULT found = factory->EnumAdapterByLuid(
                   LUID{.LowPart = std::wcstoul(arguments[3], nullptr, 10), .HighPart = std::wcstol(arguments[4], nullptr, 10)},
                   IID_PPV_ARGS(adapter.GetAddressOf()));
               FAILED(found)) {
      fail(HELPER_EXIT_RESCUE_ADAPTER, std::format("the game's GPU 0x{:08X}", static_cast<uint32_t>(found)));
    } else if (const HRESULT created = D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(device.GetAddressOf()));
               FAILED(created)) {
      fail(HELPER_EXIT_RESCUE_DEVICE, std::format("D3D12 device 0x{:08X}", static_cast<uint32_t>(created)));
    }
    // Woken by each move of a set's fence (auto-reset: RescueSet reads the fence again).
    const HANDLE moved = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (moved == nullptr) {
      fail(HELPER_EXIT_RESCUE_SIGNAL, std::format("its event, error {}", GetLastError()));
    }
    bool game_ended = false;
    for (int index = 5; device && moved != nullptr && !game_ended && index + 1 < argument_count; index += 2) {
      const int set = (index - 5) / 2;
      ComPtr<ID3D12Fence> fence;
      HANDLE shared_fence = nullptr;
      if (!DuplicateHandle(game, reinterpret_cast<HANDLE>(_wcstoui64(arguments[index], nullptr, 10)), GetCurrentProcess(), &shared_fence, 0,
                           FALSE, DUPLICATE_SAME_ACCESS)) {
        fail(HELPER_EXIT_RESCUE_HANDLE, std::format("set {}: its fence's handle, error {}", set, GetLastError()));
        continue;
      }
      if (const HRESULT opened = device->OpenSharedHandle(shared_fence, IID_PPV_ARGS(fence.GetAddressOf())); FAILED(opened)) {
        fail(HELPER_EXIT_RESCUE_FENCE, std::format("set {}: its fence 0x{:08X}", set, static_cast<uint32_t>(opened)));
        continue;
      }
      const uint64_t value = _wcstoui64(arguments[index + 1], nullptr, 10);
      HRESULT error = S_OK;
      if (twattila::dlaa_helper::RescueSet(fence.Get(), moved, game, value, failed_step == HELPER_EXIT_DONE,
                                           [&](uint64_t completed) {
                                             LogWithTime(std::format("[TW DLAA helper] Rescue: set {}: the game's GPU did not move for 2 s (its fence at {}, "
                                                                     "wanted {}); waiting until it gets there or the game ends.",
                                                                     set, completed, value)
                                                             .c_str());
                                           },
                                           &error)) {
        continue;
      }
      game_ended = (error == S_OK);
      if (!game_ended) {
        fail(HELPER_EXIT_RESCUE_SIGNAL, std::format("set {}: its fence at {}, wanted {} (0x{:08X})", set, fence->GetCompletedValue(), value,
                                                    static_cast<uint32_t>(error)));
      }
    }
    if (game_ended) {
      LogWithTime("[TW DLAA helper] The helper had stopped: the game ended before its GPU got to what it waited for.");
    } else if (failed_step == HELPER_EXIT_DONE) {
      LogWithTime("[TW DLAA helper] The helper had stopped: what the game's GPU waited for from it is signalled.");
    } else {
      LogWithTime(std::format("[TW DLAA helper] The helper had stopped: what the game's GPU waited for from it could not be signalled ({}; exit code {}).",
                              why, failed_step)
                      .c_str());
    }
    return static_cast<int>(failed_step);
  }
#if defined(RENODX_RECORDER)
  // The recorder build's player: "<any> play <recording folder> [<dump folder>] [--no-dred]" (below, once Nsight
  // Graphics' activity is up); the helper's own log held shut until then (its open below fails instead of emptying it:
  // the player logs into its own).
  const std::vector<std::wstring> play_arguments(arguments, arguments + argument_count);
  const bool play = play_arguments.size() >= 4 && play_arguments[2] == L"play";
  // The resident: "<any> serve <recording>\frame_<N> <control folder> [--nsight] [--no-dred]" (rt_serve.h), its log resident.log there.
  const bool serve = play_arguments.size() >= 5 && play_arguments[2] == L"serve";
  const HANDLE kept_log = (play || serve) ? CreateFileW(log_path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr) : INVALID_HANDLE_VALUE;
#endif
  // "<game pid> restarts <n>" (dlaa_bridge.hpp Start): the fresh helpers this game session started so far. Below
  // HELPER_RESTARTS a GPU reset that takes Streamline's devices ends this helper for a fresh one (HELPER_EXIT_RESTART).
  // The last fresh helper has none to follow it, and Ray Reconstruction cannot start again in a process that stopped
  // Streamline (fg_d3d12.hpp Initialize): it starts no Streamline, so DLSS goes on through any further reset. (An older
  // addon gives no count and starts no fresh helper: Streamline runs, a reset can end DLSS with it.)
  const bool restarts_given = argument_count >= 4 && std::wcscmp(arguments[2], L"restarts") == 0;
  const uint32_t restarts = restarts_given ? std::wcstoul(arguments[3], nullptr, 10) : 0u;
  const bool restartable = restarts_given && restarts < twattila::dlaa_bridge::HELPER_RESTARTS;
  twattila::dlaa_helper::FrameGeneration12::streamline_spent = restarts >= twattila::dlaa_bridge::HELPER_RESTARTS;
  // "warm_whole" after them (a harness's start alone, first_answer_ms): its pictures from the first frame on need the rays, so
  // the warm-ahead waits for the scene's whole making.
  const bool warm_whole = argument_count >= 5 && std::wcscmp(arguments[4], L"warm_whole") == 0;
  LocalFree(arguments);
  // RENODX_TW_TEST_FG_DEVICE_REMOVALS=<k> (tests; 1 without it): RENODX_TW_TEST_FG_DEVICE_REMOVAL and
  // RENODX_TW_TEST_DEVICE_REMOVAL (Ray Reconstruction's) act in the first k helpers of a game session only, so one
  // removal makes one fresh helper.
  if (const long removals = twattila::dlaa_helper::TestCallAt(L"RENODX_TW_TEST_FG_DEVICE_REMOVALS");
      restarts >= static_cast<uint32_t>(std::max(removals, 1L))) {
    SetEnvironmentVariableW(L"RENODX_TW_TEST_FG_DEVICE_REMOVAL", nullptr);
    SetEnvironmentVariableW(L"RENODX_TW_TEST_DEVICE_REMOVAL", nullptr);
  }
  // The last helper's log kept (a second helper in the same run, a game started again after a crash): its last lines and
  // DRED report. A fresh helper after a GPU reset appends it instead: a reset storm keeps its first helpers' logs.
  if (const std::wstring old_log_path = folder + L"\\renodx-tw-dlaa64.old.log"; restarts == 0) {
    MoveFileExW(log_path.c_str(), old_log_path.c_str(), MOVEFILE_REPLACE_EXISTING);
  } else {
    std::ofstream(std::filesystem::path(old_log_path), std::ios::binary | std::ios::app)
        << std::ifstream(std::filesystem::path(log_path), std::ios::binary).rdbuf();
  }
  // Others may read it while the helper runs (test/tw_battle_start waits for its lines); no one else writes it.
  log_file = _wfsopen(log_path.c_str(), L"w", _SH_DENYWR);
  // stderr into the log (a /SUBSYSTEM:WINDOWS exe has none): a failed assert's expression, file and line (below). The
  // play and resident modes hold this log shut (kept_log, above), so their stderr stays unset; they reopen log_file into
  // their own logs (below).
  // stderr has no file number here (_NO_CONSOLE_FILENO, -2) until it is opened once: a _dup2 to 2 alone never reaches it.
  if (FILE* reopened = nullptr; log_file != nullptr && _wfreopen_s(&reopened, L"NUL", L"w", stderr) == 0) {
    _dup2(_fileno(log_file), _fileno(stderr));
  }
  LogWithTime(std::format("[TW DLAA helper] Started (game {}; fresh helpers before it {}).", game_id, restarts).c_str());
  wcsncpy_s(dump_path.data(), dump_path.size(), (folder + L"\\renodx-tw-dlaa64.dmp").c_str(), _TRUNCATE);
  SetUnhandledExceptionFilter(OnUnhandledFault);
  // The terminate handler is per thread (this one's); another thread's uncaught exception reaches abort, whose handler is
  // process-wide, as are the last two.
  std::set_terminate([] { StopOnCrtEnd("an uncaught C++ exception", twattila::dlaa_bridge::HELPER_EXIT_UNCAUGHT_EXCEPTION); });
  std::signal(SIGABRT, [](int) {
    StopOnCrtEnd("an abort (a failed assert: its text above; another thread's uncaught C++ exception, or the CRT's)",
                 twattila::dlaa_bridge::HELPER_EXIT_ABORT);
  });
  // A failed assert (no NDEBUG here) writes to stderr (the log) and aborts into the handler above: in a /SUBSYSTEM:WINDOWS
  // exe the UCRT's default is a task-modal Abort / Retry / Ignore box, its thread blocked behind a fullscreen game until a click.
  _set_error_mode(_OUT_TO_STDERR);
  _set_purecall_handler([] { StopOnCrtEnd("a pure virtual call", twattila::dlaa_bridge::HELPER_EXIT_PURE_CALL); });
  _set_invalid_parameter_handler([](const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, uintptr_t) {
    StopOnCrtEnd("an invalid CRT parameter", twattila::dlaa_bridge::HELPER_EXIT_INVALID_PARAMETER);
  });
  // Nsight Graphics' GPU Trace or Graphics Capture in this process (started by it, or by a game it started): its frame
  // boundaries (`run`, below) reach it once its activity is initialized here. Without Nsight Graphics nothing is injected
  // and they do nothing.
  if (NGFX_ActivityType injected = NGFX_ActivityType_COUNT; NGFX_GetInjectedActivity(&injected) == NGFX_Result_Success) {
    NGFX_Result initialized = NGFX_Result_NotImplemented;
    switch (injected) {
      case NGFX_ActivityType_GraphicsCapture: {
        NGFX_GraphicsCapture_InitializeActivity_D3D12_Params capture = {.version = NGFX_GraphicsCapture_InitializeActivity_D3D12_Params_VER};
        initialized = NGFX_GraphicsCapture_InitializeActivity_D3D12(&capture);
        break;
      }
      case NGFX_ActivityType_GPUTrace: {
        NGFX_GPUTrace_InitializeActivity_D3D12_Params trace = {.version = NGFX_GPUTrace_InitializeActivity_D3D12_Params_VER};
        initialized = NGFX_GPUTrace_InitializeActivity_D3D12(&trace);
        break;
      }
      default:
        break;
    }
    LogWithTime(std::format("[TW DLAA helper] Nsight Graphics activity {}: frame boundaries {} (result {}).", static_cast<int>(injected),
                            (initialized == NGFX_Result_Success ? "on" : "off"), static_cast<int>(initialized))
                    .c_str());
  }
  // RENODX_TW_FENCE_WAIT_MS (a test switch, R-708 F1, gpu_completion.hpp): the player and the game's helper read it, the
  // resident mode does not.
  const auto read_fence_wait = [] {
    if (std::array<wchar_t, 16> value = {};
        GetEnvironmentVariableW(L"RENODX_TW_FENCE_WAIT_MS", value.data(), static_cast<DWORD>(value.size())) != 0) {
      twattila::dlaa_helper::test_fence_wait_ms = std::wcstoul(value.data(), nullptr, 10);
      LogWithTime(std::format("[TW DLAA helper] Test: GPU waits last at least {} ms (RENODX_TW_FENCE_WAIT_MS).",
                              twattila::dlaa_helper::test_fence_wait_ms)
                      .c_str());
    }
  };
#if defined(RENODX_RAY_VALIDATION)
  twattila::dlaa_helper::ray_validation_log = LogWithTime;
#endif
#if defined(RENODX_RECORDER)
  if (play || serve) {
    // They share the card with other programs, which can hold it for more than the game's helper's 5 s (FENCE_TIMEOUT);
    // RENODX_TW_FENCE_WAIT_MS says another for the player (read_fence_wait).
    twattila::dlaa_helper::test_fence_wait_ms = 60'000;
    // A list that still runs after that wait keeps what it uses: the process ends without freeing it, as the game's helper
    // does below. Two plays of 12-27 freed it, beside a test that held the card: Windows reset the card.
    twattila::dlaa_helper::unproven_gpu_completion = [](const char* owner, uint64_t completed, uint64_t wanted) {
      LogWithTime(std::format("[TW player] FAILED: the GPU did not finish {}'s work in time (its fence at {}, waited for {}; not removed): other "
                              "programs can hold the card that long.",
                              owner, completed, wanted)
                      .c_str());
      TerminateProcess(GetCurrentProcess(), twattila::dlaa_bridge::HELPER_EXIT_GPU_UNFINISHED);
    };
  }
  // The player: a recording's requests on a scene of its own on the first adapter, no game (rt_d3d12.hpp PlayRecording; Nsight
  // Graphics' frame boundary before each trace); its dump <recording>\play by default, its log renodx-tw-play.log there.
  // "<any> play <recording folder> [<dump folder>] [--no-dred]": DRED's details on (a lost device's report, as the
  // resident's), --no-dred last turns them off (the cost plays: their timing as before DRED was on).
  if (play) {
    if (log_file != nullptr) fclose(log_file);
    if (kept_log != INVALID_HANDLE_VALUE) CloseHandle(kept_log);
    // Its log in its dump folder, beside its outputs.
    const std::filesystem::path recording = play_arguments[3];
    const bool dred = play_arguments.back() != L"--no-dred";
    const size_t named_arguments = play_arguments.size() - (dred ? 0 : 1);
    const std::filesystem::path dump = (named_arguments >= 5) ? std::filesystem::path(play_arguments[4]) : recording / L"play";
    std::error_code made;
    std::filesystem::create_directories(dump, made);
    _wfopen_s(&log_file, (dump / L"renodx-tw-play.log").c_str(), L"w");
    LogWithTime(std::format("[TW player] DRED details {} (--no-dred: off).", (dred ? "on" : "off")).c_str());
    read_fence_wait();
    ComPtr<IDXGIFactory4> play_factory;
    ComPtr<IDXGIAdapter1> play_adapter;
    auto player = std::make_unique<twattila::dlaa_helper::RtScene12>();
#if defined(RENODX_RRG)
    // RENODX_TW_FAKE_VENDOR=1002 (tests): AMD FSR Ray Regeneration beside the player, with no add-on's block to answer in.
    if (std::array<wchar_t, 16> fake = {}; GetEnvironmentVariableW(L"RENODX_TW_FAKE_VENDOR", fake.data(), static_cast<DWORD>(fake.size())) != 0
                                           && std::wcstoul(fake.data(), nullptr, 16) == twattila::dlaa_helper::RRG_AMD_VENDOR) {
      player->UseRayRegeneration(NewRayRegeneration(folder, GetCurrentProcess(), dred, nullptr));
    }
#endif
    player->ReadAhead(recording);
    player->UsePipelineList(folder + L"\\renodx-tw-player-pipelines.txt");
    // Set by a runner whose time limit has passed (test/tw_stop_program.ps1): a player killed in the middle of its card work can
    // cost a reset of the whole card.
    const HANDLE asked_to_end = CreateEventW(nullptr, TRUE, FALSE, std::format(L"Local\\renodx_tw_stop_{}", GetCurrentProcessId()).c_str());
    std::string report;
    // any_gpu (tests): a fake vendor reaches ray tracing as a real AMD / Intel player does with FSR / XeSS.
    const bool played = SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(play_factory.GetAddressOf())))
                        && SUCCEEDED(play_factory->EnumAdapters1(0, play_adapter.GetAddressOf())) && player->Initialize(play_adapter.Get(), folder, dred, true)
                        && player->PlayRecording(recording, dump,
                                                 [&] {
                                                   if (WaitForSingleObject(asked_to_end, 0) == WAIT_OBJECT_0) {
                                                     player->Close();  // waits for its last requests
                                                     LogWithTime("[TW player] FAILED: ended between two requests, as its runner asked.");
                                                     TerminateProcess(GetCurrentProcess(), 124);
                                                   }
                                                   // Nsight ends the player behind the frames it traces: what was said so far is in the log by then.
                                                   if (const std::string reports = player->TakeReports(); !reports.empty()) ReShadeLogMessage(nullptr, 0, reports.c_str());
                                                   NGFX_FrameBoundary_D3D12_Params boundary = {.version = NGFX_FrameBoundary_D3D12_Params_VER,
                                                                                               .commandQueue = player->Queue()};
                                                   NGFX_FrameBoundary_D3D12(&boundary);
                                                   if (twattila::dlaa_helper::end_viewer_frame != nullptr) twattila::dlaa_helper::end_viewer_frame();
                                                 },
                                                 // RENODX_TW_PLAY_FRAME_OFFSET: the resident's shift (a host snapshot, its
                                                 // fallback, then the reset to it `shift` frames later), one log line of
                                                 // what moved. A reload or a failed copy right after the load fails the play.
                                                 [&](uint32_t shift, std::string* why) {
                                                   namespace serve = twattila::dlaa_helper::serve;
                                                   serve::Snapshot<twattila::dlaa_helper::RtScene12> snapshot;
                                                   if (!serve::TakeSnapshot(player.get(), false, &snapshot, why)) {
                                                     *why = std::format("frame offset {}: no snapshot: {}", shift, *why);
                                                     return false;
                                                   }
                                                   if (serve::ResetTo(player.get(), snapshot, shift, why) != serve::ResetResult::DONE) {
                                                     *why = std::format("frame offset {}: the reset after the load failed: {}", shift, *why);
                                                     return false;
                                                   }
                                                   std::string fields;
                                                   for (const auto& [name, bytes] : player->FieldSpans()) {
                                                     if (!serve::Listed(serve::FRAME_FIELDS, name)) continue;
                                                     fields += std::format("{}{}=", fields.empty() ? "" : " ", name);
                                                     for (size_t at = 0; at + sizeof(uint32_t) <= bytes.size(); at += sizeof(uint32_t)) {
                                                       uint32_t frame = 0;
                                                       std::memcpy(&frame, bytes.data() + at, sizeof(frame));
                                                       fields += std::format("{}{}", (at == 0) ? "" : ",", frame);
                                                     }
                                                   }
                                                   LogWithTime(std::format("[TW player] frame offset {}: frame fields {}; {}", shift, fields,
                                                                           player->RestoredStamps())
                                                                   .c_str());
                                                   return true;
                                                 },
                                                 &report);
    if (!played && report.empty()) report = player->Status();
    if (FAILED(player->RemovedReason())) {
      ReShadeLogMessage(nullptr, 0, player->LostReport().c_str());
    }
    player->Close();  // waits for its last requests: the debug layer's messages about them too
    if (const std::string reports = player->TakeReports(); !reports.empty()) ReShadeLogMessage(nullptr, 0, reports.c_str());
    // The load's and a request's inputs' own words name no reason. (A removed device's fence is passed: no wait of its runs out.)
    if (!played && player->TimedOut()) {
      LogWithTime(std::format("[TW player] Not removed: a wait for the GPU ran out at fence {} of {}: other programs can hold the card that long "
                              "(RENODX_TW_FENCE_WAIT_MS waits longer).",
                              player->LastStall().completed, player->LastStall().wanted)
                      .c_str());
    }
    LogWithTime(std::format("[TW player] {}: {}", played ? "Played" : "FAILED", report).c_str());
    if (const std::string stamps = player->TakePlayStamps(); !stamps.empty()) {
      LogWithTime(std::format("[TW player] Stamps (RENODX_TW_PLAY_STAMPS, ms since the process started): {}", stamps).c_str());
    }
    return played ? 0 : 1;
  }
  if (serve) {
    if (log_file != nullptr) fclose(log_file);
    if (kept_log != INVALID_HANDLE_VALUE) CloseHandle(kept_log);
    // Others may read it while the resident runs (test/tw_placed_materials waits for its lines).
    log_file = _wfsopen((std::filesystem::path(play_arguments[4]) / L"resident.log").c_str(), L"w", _SH_DENYWR);
    twattila::dlaa_helper::serve::Resident::Options options = {
        .recording = play_arguments[3],
        .control = play_arguments[4],
        .helper_folder = folder,
        .log = [](const std::string& line) { LogWithTime(line.c_str()); },
        .frame_boundary =
            [](ID3D12CommandQueue* queue) {
              NGFX_FrameBoundary_D3D12_Params boundary = {.version = NGFX_FrameBoundary_D3D12_Params_VER, .commandQueue = queue};
              NGFX_FrameBoundary_D3D12(&boundary);
              if (twattila::dlaa_helper::end_viewer_frame != nullptr) twattila::dlaa_helper::end_viewer_frame();
            },
    };
    if (std::string why; !twattila::dlaa_helper::serve::Resident::ParseFlags(std::span(play_arguments).subspan(5), &options, &why)) {
      LogWithTime(("[TW resident] FAILED: " + why).c_str());
      return 1;
    }
    twattila::dlaa_helper::serve::Resident resident(std::move(options));
    return resident.Serve();
  }
#endif
  // RENODX_TW_REPLAYABLE (Nsight Graphics captures of the 4K harness, tools/tw/nsight): frames its replayer can make again.
  // It makes no cross-process shared fence and no second device from ID3D12DeviceFactory, so the ray tracing device opens
  // no shared fence (the addon's value is waited for and its next signalled here on D3D11, which Nsight does not capture;
  // ray tracing requests then run one at a time) and Ray Reconstruction stays off.
  const bool replayable = GetEnvironmentVariableW(L"RENODX_TW_REPLAYABLE", nullptr, 0) != 0;
  // RENODX_TW_SERIAL_REQUESTS (a test switch, tools/tw/nsight A32): every ray tracing request runs at once, as each kind's
  // first does, the shared fence kept: RENODX_TW_REPLAYABLE's one-at-a-time half alone (which half kept the helper's commit
  // bounded under Nsight's injection). Also set by RENODX_TW_TEST_LOCKSTEP (its scene half: rt_d3d12.hpp test_lockstep_):
  // a lost scene is then found at the same request every run (a queued request runs on the worker after the Lost check).
  const bool serial_requests = GetEnvironmentVariableW(L"RENODX_TW_SERIAL_REQUESTS", nullptr, 0) != 0
                               || GetEnvironmentVariableW(L"RENODX_TW_TEST_LOCKSTEP", nullptr, 0) != 0;
  // RENODX_TW_TEST_REMOVAL=<n> (the GPU harness's): ray tracing's device removed at the n-th trace request (counted below).
  const uint32_t test_removal_trace = twattila::dlaa_helper::TestRemoval().trace;
  uint32_t test_traces = 0;
  read_fence_wait();
#if defined(RENODX_AFTERMATH)
  // RENODX_TW_AFTERMATH (a dev switch, R-114, ATN's Q36; no row, off unless set): NVIDIA's Nsight Aftermath GPU crash
  // dumps, its GFSDK_Aftermath_Lib.x64.dll next to the helper loaded only then, before this process's first device (its
  // rule). A GPU fault or hang writes renodx-tw-dlaa64.nv-gpudmp beside the log (Nsight Graphics opens it).
  if (GetEnvironmentVariableW(L"RENODX_TW_AFTERMATH", nullptr, 0) != 0) {
    auto& aftermath = twattila::dlaa_helper::aftermath;
    PFN_GFSDK_Aftermath_EnableGpuCrashDumps enable_dumps = nullptr;
    GFSDK_Aftermath_Result enabled = GFSDK_Aftermath_Result_Fail;
    const HMODULE library = LoadLibraryW((folder + L"\\GFSDK_Aftermath_Lib.x64.dll").c_str());
    const DWORD load_error = GetLastError();
    const auto load = [library](auto* function, const char* name) {
      *function = reinterpret_cast<std::remove_pointer_t<decltype(function)>>(GetProcAddress(library, name));
      return *function != nullptr;
    };
    if (library != nullptr && load(&enable_dumps, "GFSDK_Aftermath_EnableGpuCrashDumps")
        && load(&aftermath.dx12_initialize, "GFSDK_Aftermath_DX12_Initialize")
        && load(&aftermath.crash_dump_status, "GFSDK_Aftermath_GetCrashDumpStatus")) {
      enabled = enable_dumps(
          GFSDK_Aftermath_Version_API, GFSDK_Aftermath_GpuCrashDumpWatchedApiFlags_DX, GFSDK_Aftermath_GpuCrashDumpFeatureFlags_Default,
          [](const void* dump, const uint32_t bytes, void* helper_folder) {
            const std::wstring path = *static_cast<const std::wstring*>(helper_folder) + L"\\renodx-tw-dlaa64.nv-gpudmp";
            const bool written = static_cast<bool>(std::ofstream(path, std::ios::binary | std::ios::trunc)
                                                       .write(static_cast<const char*>(dump), static_cast<std::streamsize>(bytes)));
            LogWithTime(std::format("[TW DLAA helper] Nsight Aftermath: GPU crash dump renodx-tw-dlaa64.nv-gpudmp ({} KB){}.", bytes >> 10,
                                    (written ? "" : " not written"))
                            .c_str());
          },
          nullptr, nullptr, nullptr, &folder);
    }
    if (GFSDK_Aftermath_SUCCEED(enabled)) {
      LogWithTime("[TW DLAA helper] Nsight Aftermath on (RENODX_TW_AFTERMATH): GPU crash dumps beside this log.");
    } else {
      aftermath = {};
      if (library != nullptr) FreeLibrary(library);
      LogWithTime(std::format("[TW DLAA helper] Nsight Aftermath not on (RENODX_TW_AFTERMATH): {}.",
                              (library == nullptr) ? std::format("GFSDK_Aftermath_Lib.x64.dll not loaded (error {})", load_error)
                                                   : std::format("result 0x{:08X}", static_cast<uint32_t>(enabled)))
                      .c_str());
    }
  }
#endif
  HANDLE replay_wait = nullptr;
  if (replayable) {
    replay_wait = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  }
  // A live GPU did not finish work whose resources are about to be freed (a removed device never gets here: a new one is
  // made below). Freeing them under it is not safe and nothing else can go on: the reason logged, then the process ends
  // without unwinding the GPU objects (the addon sees the exit).
  twattila::dlaa_helper::unproven_gpu_completion = [](const char* owner, uint64_t completed, uint64_t wanted) {
    LogWithTime(std::format("[TW DLAA helper] Stopped: the GPU did not finish {}'s work in time (its fence at {}, waited for {}; the "
                            "device was not removed). Its resources cannot be freed safely.",
                            owner, completed, wanted)
                    .c_str());
    static_assert(twattila::dlaa_bridge::HELPER_EXIT_GPU_UNFINISHED == ERROR_DEVICE_HARDWARE_ERROR, "the code earlier helpers ended with");
    TerminateProcess(GetCurrentProcess(), twattila::dlaa_bridge::HELPER_EXIT_GPU_UNFINISHED);
  };
#ifdef RENODX_TW_HELPER_FAULT_TEST
  // A test build only (build.ps1 with -DRENODX_TW_HELPER_FAULT_TEST added): RENODX_TW_HELPER_FAULT set, the dump's path on
  // demand; =threads: eight threads fault at once first (R-909: one dump, the other threads' lines).
  if (std::array<wchar_t, 16> fault = {};
      GetEnvironmentVariableW(L"RENODX_TW_HELPER_FAULT", fault.data(), static_cast<DWORD>(fault.size())) != 0) {
    if (std::wcscmp(fault.data(), L"threads") == 0) {
      std::atomic<bool> go = false;
      std::vector<std::thread> faulting;
      for (int index = 0; index < 8; ++index) {
        faulting.emplace_back([&go] {
          while (!go.load()) {
            // No-op: every thread faults at the same moment.
          }
          *static_cast<volatile int*>(nullptr) = 1;
        });
      }
      go = true;
      for (auto& thread : faulting) thread.join();
    }
    *static_cast<volatile int*>(nullptr) = 1;
  }
#endif

  const std::wstring name = L"Local\\RenoDX_TW_DLAA_" + std::to_wstring(game_id);
  const auto not_found = [&](const char* what) {
    LogWithTime(std::format("[TW DLAA helper] The game's {} was not found (error {}).", what, GetLastError()).c_str());
    return static_cast<int>(twattila::dlaa_bridge::HELPER_EXIT_NOT_FOUND);
  };
  HANDLE game = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, game_id);
  if (game == nullptr) {
    game = OpenProcess(SYNCHRONIZE, FALSE, game_id);
  }
  if (game == nullptr) return not_found("process");
  HANDLE mapping = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, name.c_str());
  if (mapping == nullptr) return not_found("shared memory");
  HANDLE request = OpenEventW(SYNCHRONIZE | EVENT_MODIFY_STATE, FALSE, (name + L"_request").c_str());
  if (request == nullptr) return not_found("request event");
  HANDLE done = OpenEventW(SYNCHRONIZE | EVENT_MODIFY_STATE, FALSE, (name + L"_done").c_str());
  if (done == nullptr) return not_found("completion event");
  // RENODX_TW_TEST_BRIDGE_VERSION=<v> (tw_helper_lifetime's old hosts, R-2322 Y1): the block read as an older addon's
  // (OLDEST_VERSION up to the addon's own), its view SharedBytes(v) long; the addon's fields past it are not seen.
  std::optional<uint32_t> test_version;
  if (std::string why; !twattila::dlaa_helper::ReadWholeNumber("RENODX_TW_TEST_BRIDGE_VERSION", &test_version, &why)) {
    LogWithTime(std::format("[TW DLAA helper] {}.", why).c_str());
    return static_cast<int>(twattila::dlaa_bridge::HELPER_EXIT_VERSION);
  }
  // The block as the addon's version made it: its version first (the block's first field).
  uint32_t version = 0;
  std::string unusable;
  twattila::dlaa_bridge::Shared* shared = nullptr;
  if (const void* start = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, sizeof(version)); start != nullptr) {
    version = *static_cast<const uint32_t*>(start);
    if (test_version.has_value()) version = std::min(*test_version, version);
    UnmapViewOfFile(start);
    if (version >= twattila::dlaa_bridge::OLDEST_VERSION && version <= twattila::dlaa_bridge::VERSION) {
      shared = twattila::dlaa_helper::MapSharedBlock(mapping, version, &unusable);
    } else {
      unusable = "another bridge version";
    }
  } else {
    unusable = std::format("its version not read (error {})", GetLastError());
  }
  if (MEMORY_BASIC_INFORMATION view = {}; test_version.has_value() && shared != nullptr && VirtualQuery(shared, &view, sizeof(view)) != 0) {
    MEMORY_BASIC_INFORMATION after = {};
    const bool zeros = VirtualQuery(reinterpret_cast<const uint8_t*>(shared) + view.RegionSize, &after, sizeof(after)) != 0
                       && after.State == MEM_COMMIT && after.Protect == PAGE_READONLY;
    LogWithTime(std::format("[TW DLAA helper] Test: the block read as v{} (RENODX_TW_TEST_BRIDGE_VERSION), {} bytes; its view ends at +{}, {}.",
                            version, twattila::dlaa_bridge::SharedBytes(version), view.RegionSize,
                            zeros ? std::format("read-only zeros after it to +{}", view.RegionSize + after.RegionSize) : std::string("nothing after it"))
                    .c_str());
  }
  if (shared == nullptr) {
    LogWithTime(std::format("[TW DLAA helper] Shared memory unusable (the addon's bridge v{}, this helper's v{} to v{}): {}.", version,
                            twattila::dlaa_bridge::OLDEST_VERSION, twattila::dlaa_bridge::VERSION, unusable)
                    .c_str());
    return static_cast<int>(twattila::dlaa_bridge::HELPER_EXIT_VERSION);
  }
  const auto set_status = [&](const char* status) {
    strncpy_s(shared->status, status, _TRUNCATE);
  };
  if (log_file == nullptr) {
    set_status("DLAA helper: its log renodx-tw-dlaa64.log could not be opened");
  }
  // The cluster sets' data (v16): the addon's second mapping (null: none, no compact draws).
  const uint8_t* cluster_data = nullptr;
  if (HANDLE clusters = (version >= 16) ? OpenFileMappingW(FILE_MAP_READ, FALSE, (name + L"_clusters").c_str()) : nullptr; clusters != nullptr) {
    cluster_data = static_cast<const uint8_t*>(MapViewOfFile(clusters, FILE_MAP_READ, 0, 0, twattila::dlaa_bridge::RT_CLUSTER_DATA_BYTES));
    CloseHandle(clusters);
  }
  const twattila::dlaa_bridge::RtLight* light_data = nullptr;
  if (HANDLE lights = (version >= 46) ? OpenFileMappingW(FILE_MAP_READ, FALSE, (name + L"_lights").c_str()) : nullptr; lights != nullptr) {
    light_data = static_cast<const twattila::dlaa_bridge::RtLight*>(MapViewOfFile(lights, FILE_MAP_READ, 0, 0, sizeof(twattila::dlaa_bridge::RtLight) * twattila::dlaa_bridge::RT_LISTED_LIGHTS));
    CloseHandle(lights);
  }
  // The draws' materials (null: a host without them). Their tables have had this form since v79; no add-on with the older ones was released.
  const twattila::dlaa_bridge::RtMaterialData* material_data = nullptr;
  if (HANDLE materials = (version >= twattila::dlaa_bridge::MOVING_VERSION) ? OpenFileMappingW(FILE_MAP_READ, FALSE, (name + L"_materials").c_str()) : nullptr; materials != nullptr) {
    material_data = static_cast<const twattila::dlaa_bridge::RtMaterialData*>(MapViewOfFile(materials, FILE_MAP_READ, 0, 0, sizeof(twattila::dlaa_bridge::RtMaterialData)));
    CloseHandle(materials);
  }

  // A device on the game's GPU (again after a GPU reset removed it: every request waits and signals on it).
  ComPtr<IDXGIFactory4> factory;
  ComPtr<IDXGIAdapter1> adapter;
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  const LUID luid = {.LowPart = shared->adapter_luid_low, .HighPart = shared->adapter_luid_high};
  constexpr D3D_FEATURE_LEVEL LEVELS[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
  ComPtr<ID3D11Device1> device1;
  ComPtr<ID3D11Device5> device5;
  ComPtr<ID3D11DeviceContext4> context4;
  // The first failure (E_NOINTERFACE: a device without D3D11.4).
  const auto make_device = [&] {
    HRESULT made = D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, LEVELS, 2, D3D11_SDK_VERSION,
                                     device.ReleaseAndGetAddressOf(), nullptr, context.ReleaseAndGetAddressOf());
    if (SUCCEEDED(made)) made = device.As(&device1);
    if (SUCCEEDED(made)) made = device.As(&device5);
    if (SUCCEEDED(made)) made = context.As(&context4);
    return made;
  };
  const auto device_started = std::chrono::steady_clock::now();
  {
    const char* step = "factory";
    HRESULT made = CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf()));
    if (SUCCEEDED(made)) {
      step = "adapter";
      made = factory->EnumAdapterByLuid(luid, IID_PPV_ARGS(adapter.GetAddressOf()));
    }
    if (SUCCEEDED(made)) {
      step = "device";
      made = make_device();
    }
    if (FAILED(made)) {
      const std::string why = std::format("DLAA helper: no D3D11.4 device on the game's GPU ({} 0x{:08X})", step, static_cast<uint32_t>(made));
      set_status(why.c_str());
      LogWithTime(why.c_str());
      return static_cast<int>(twattila::dlaa_bridge::HELPER_EXIT_NO_D3D11);
    }
  }
  // Only requests are answered through `done` (the addon reads `ready` before its first one): a harness's from here
  // on, the game's after the warm-ahead below (READY_WARMED).
  if (log_file != nullptr) {
    set_status("DLAA helper ready");
  }
  std::atomic_ref(shared->ready).store(twattila::dlaa_bridge::READY_WARMING, std::memory_order_release);
  // How long the game's first requests had to pass without the helper (PKG-A S1): from this process's start, its D3D11
  // device's part apart.
  {
    FILETIME created = {};
    FILETIME exited = {};
    FILETIME kernel = {};
    FILETIME user = {};
    FILETIME now = {};
    GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
    GetSystemTimePreciseAsFileTime(&now);
    const auto ticks = [](FILETIME time) { return (uint64_t{time.dwHighDateTime} << 32) | time.dwLowDateTime; };
    LogWithTime(std::format("[TW DLAA helper] Ready after {} ms (its D3D11 device {} ms).", (ticks(now) - ticks(created)) / 10000,
                            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - device_started).count())
                    .c_str());
  }
  DXGI_ADAPTER_DESC1 adapter_description = {};
  adapter->GetDesc1(&adapter_description);
  // G23 2i-2 (R-153): the GPU and its user-mode driver. The UMD version from CheckInterfaceSupport(IDXGIDevice):
  // Microsoft documents it for D3D10.x interfaces only (DXGI_ERROR_UNSUPPORTED for D3D11 on), IDXGIDevice is the common
  // probe (Chromium's gpu_info_collector_win.cc).
  {
    std::array<char, 512> gpu_name = {};
    WideCharToMultiByte(CP_UTF8, 0, adapter_description.Description, -1, gpu_name.data(),
                        static_cast<int>(gpu_name.size()), nullptr, nullptr);
    LARGE_INTEGER umd = {};
    const HRESULT umd_read = adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &umd);
    const auto umd_word = [&umd](int index) {
      return (static_cast<uint64_t>(umd.QuadPart) >> (48 - (16 * index))) & 0xFFFFu;
    };
    const std::string driver = SUCCEEDED(umd_read)
                                   ? std::format("{}.{}.{}.{}", umd_word(0), umd_word(1), umd_word(2), umd_word(3))
                                   : std::format("unknown (0x{:08X})", static_cast<uint32_t>(umd_read));
    LogWithTime(std::format("[TW DLAA helper] GPU {} (vendor 0x{:04X}, device 0x{:04X}), driver {}.", gpu_name.data(),
                            adapter_description.VendorId, adapter_description.DeviceId, driver)
                    .c_str());
    // The build with its update: on Windows 10 the Agility SDK's own device needs 19045.3393 (KB5029331) or later.
    OSVERSIONINFOW windows = {.dwOSVersionInfoSize = sizeof(windows)};
    using RtlGetVersion = LONG(WINAPI*)(OSVERSIONINFOW*);
    reinterpret_cast<RtlGetVersion>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"))(&windows);
    DWORD update = 0;
    DWORD update_size = sizeof(update);
    RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"UBR", RRF_RT_REG_DWORD, nullptr, &update, &update_size);
    LogWithTime(std::format("[TW DLAA helper] Windows build {}.{}.", windows.dwBuildNumber, update).c_str());
  }
  // R-3196: NVIDIA's driver settings for the game, one line, read beside the start (0.3 s). It only reads: the process may end
  // under it.
  if (adapter_description.VendorId == 0x10DE) {
    std::wstring path(2048, L'\0');
    DWORD length = 2048;
    path.resize(QueryFullProcessImageNameW(game, 0, path.data(), &length) != FALSE ? length : 0);
    try {
      std::thread([path] {
        try {
          if (const std::string line = twattila::dlaa_helper::DriverProfileLine(path); !line.empty()) LogWithTime(line.c_str());
        } catch (...) {
          // A log line less, not a crash.
        }
      }).detach();
    } catch (...) {
      // No thread to be had: as above.
    }
  }
  // This process's video memory (the release lines) and PKG-F F0's memory lines at its events (rt_d3d12.hpp MemoryLine:
  // the helper's start, the opens, the first answer, the idle releases; the scene's own in its reports). `open`: an open's
  // line, then a line of its own under 2 GB of commit left (no behaviour change: pkgf_design Q-F4).
  ComPtr<IDXGIAdapter3> memory_adapter;
  adapter.As(&memory_adapter);
  // RENODX_TW_TEST_MEMORY_MAP (R-648b): MemoryLine's map line under each; DLSS's releases get a memory line too.
  const auto log_memory = [&](std::string_view event, bool open) {
    LogWithTime(twattila::dlaa_helper::MemoryLine(memory_adapter.Get(), event).c_str());
    if (MEMORYSTATUSEX system = {.dwLength = sizeof(system)};
        open && GlobalMemoryStatusEx(&system) && system.ullAvailPageFile < (uint64_t{2} << 30)) {
      LogWithTime(std::format("[TW DLAA helper] Low memory: {:.1f} GB of commit left.",
                              static_cast<double>(system.ullAvailPageFile) / twattila::dlaa_helper::GB)
                      .c_str());
    }
  };
  log_memory("the helper's start", false);

  talesofarise::dlss::Backend backend;
  bool super_resolution_ran = false;  // its feature is made (freed when another upscaler takes over)
  bool super_resolution_opened = false;  // this set's textures tried on D3D11
  // Ray Reconstruction (v3 addons with its guides): its D3D12 device and the addon's objects opened there (a new device
  // after a GPU reset removed it).
  auto reconstruction = std::make_unique<twattila::dlaa_helper::RayReconstruction12>();
  bool reconstruction_open = false;
  // FSR or XeSS (v22 addons choosing one): opened with their first request of a set; NGX stays out of it (DLSS and Ray
  // Reconstruction are for NVIDIA's GPUs: their licence).
  auto upscaler = std::make_unique<twattila::dlaa_helper::Upscaler12>();
  bool upscaler_tried = false;
  bool upscaler_open = false;
  bool upscaler_live = false;
  // The set FSR or XeSS ran on gave way to one that follows at once (Shared::set_exchange): its history stays.
  bool upscaler_exchanged = false;
  // The game's view-space unit in metres (v33: the addon writes it with every request; WH3's campaign map has its
  // own), FSR's viewSpaceToMetersFactor for its upscaler and frame generation.
  const auto metres_per_unit = [&] { return (version >= 33) ? shared->metres_per_unit : 1.f; };
  const auto other_upscaler = [&] { return version >= 22 && shared->upscaler != twattila::dlaa_bridge::UPSCALER_DLSS; };
  // What the published set opens: Ray Reconstruction with its guides (they serve the paths too) unless FSR or XeSS runs,
  // ray tracing with its textures.
  const auto reconstruction_wanted = [&] { return version >= 3 && shared->diffuse_albedo != 0 && !other_upscaler(); };
  const auto reconstruction_key = [&] {
    return twattila::dlaa_helper::RayReconstruction12::Key{shared->width, shared->height, shared->output_width, shared->output_height,
                                                           shared->ray_reconstruction_preset};
  };
  // Before v74 an add-on sent its opacity masks as slices of an atlas: no ray tracing for it.
  const auto scene_too_old = [&] { return version < twattila::dlaa_bridge::MASKS_VERSION; };
  const auto scene_wanted = [&] { return !scene_too_old() && shared->rt_positions != 0; };
  std::array<uint32_t, 7> upscale_said = {};
  // Ray tracing's set opened and nothing traced since; frames upscaled without a trace since the last one that ran. The first
  // trace of an open that follows such frames resets the upscale history once: it holds the game's own light [NV: RTX Remix
  // a437ee8 rtx_context.cpp:404-419 m_resetHistory at the first ray traced frame, handed to DLSS :2024 and Ray
  // Reconstruction :2029]. A trace skipped in between resets nothing. Where the add-on waits for the cut-outs' masks this
  // trace's picture is not used: the add-on tells the reset with the first used one (rt_core.hpp Trace).
  bool rays_starting = false;
  bool traced_since_upscale = false;
  bool upscaled_without_rays = false;
  // The AO's denoiser the last trace request chose (rt_d3d12.hpp AoDenoisingOf): a change resets the frame's upscale
  // history too, NRD-Sample's global reset [NV: NRDSample.cpp:2160-2166, :4311]. Read here from the request, as the trace
  // runs on the worker, which may record it after the frame's upscale.
  std::optional<twattila::dlaa_helper::AoDenoising> ao_denoising;
  bool ao_denoiser_reset = false;
  // What ReSTIR PT runs with (rt_d3d12.hpp StartPt; 0: off): its start, its end and a change reset it too.
  uint32_t restir_pt = 0;
  bool restir_pt_reset = false;
  const auto upscale_reset = [&] {
    if (!std::exchange(traced_since_upscale, false)) {
      upscaled_without_rays = true;
    }
    const bool denoiser_changed = std::exchange(ao_denoiser_reset, false);
    const bool restir_pt_changed = std::exchange(restir_pt_reset, false);
    if (restir_pt_changed && (shared->rt_flags & twattila::dlaa_bridge::RT_DETAILS) != 0) {
      LogWithTime(std::format("[TW DLAA helper] The upscale's history starts again{}: ReSTIR PT runs with {:X} (0: not).",
                              (shared->rt_frame != UINT32_MAX ? std::format(" at frame {}", shared->rt_frame) : std::string()), restir_pt).c_str());
    }
    return denoiser_changed || restir_pt_changed || shared->reset != 0;
  };
  // A request failed, or stalled, in a scene that held memory for the hits' materials: the next scenes go without them, until an idle release
  // (a later battle); after a GPU reset until the game restarts, as publish_room tells the add-on. The rays' own memory comes first, and that
  // failure is none of the four; a stall stays one.
  bool hit_materials_left_out = false;
  // Ray tracing (v4 addons with it on): its D3D12 device and the addon's objects opened there. After a GPU reset removed
  // it, a new one with the Experimental options that build the scene in their own way paused until the game restarts; a
  // second removal leaves ray tracing off (ATN 2026-10-29: a hang, then three new devices lost at once, and Windows then
  // refused the helper new devices: frame generation's too). A request that could not be recorded takes a new scene too,
  // nothing paused; the fourth leaves it off (whatever made it fail would come back each time), those before a pause of
  // STALL_MEMORY without one not counted.
  const auto new_scene = [&] {
    auto made = std::make_unique<twattila::dlaa_helper::RtScene12>();
    made->SetGameProcess(game_id);
    if (hit_materials_left_out) {
      made->LeaveOutHitMaterials();
    } else if (material_data != nullptr) {
      made->ExpectHitMaterials();
    }
    return made;
  };
  auto scene = new_scene();
#if defined(RENODX_RRG)
  // AMD FSR Ray Regeneration (R-2413): made with the first scene's device, on a card of AMD's alone, for the process; null on
  // every other card, where nothing of AMD's denoiser is loaded.
  twattila::dlaa_helper::RrgLibrary* ray_regeneration = nullptr;
  // AMD's code did not give up a removed device in time: no new one can be made here (`restartable`: the next request ends this helper).
  bool ray_regeneration_stuck = false;
#endif
  bool scene_open = false;
  // A scene whose own GPU work a request could not wait out on a live device (TimedOut: the game's GPU seconds behind):
  // kept until that work is done, since freeing it under the work would have to end the helper (and with it everything
  // until the game restarts). Ray tracing passes meanwhile; then a new scene, nothing paused. A stall now and then is
  // forgotten; the fourth with no more than STALL_MEMORY between them leaves ray tracing off (a GPU that keeps falling
  // behind would have its scene made and captured again without end).
  std::unique_ptr<twattila::dlaa_helper::RtScene12> stalled_scene;
  constexpr auto STALL_MEMORY = std::chrono::minutes(10);
  // The scene's device and pipelines are made on a thread of their own, into a scene of its own that becomes `scene` once
  // made (nothing else touches it meanwhile). R-748: a set opened inside a request (ray tracing turned on later, no set in
  // the helper's first 5 s, a lost scene's restart) made them inline, on a cold driver up to ~20 s (HS's cold compile 20.1
  // / 20.7 s, thc_1204), past the addon's answer wait, which then turned DLSS and ray tracing off until the game restarted
  // (khc4_1204 S4). No request of the game waits for it (R-2611, R-2918), whether the warm-ahead or a request started it:
  // DLSS, Ray Reconstruction and frame generation answer beside it, ray tracing passes and the game keeps its own light until
  // the next request or idle wake takes it and opens the set [NV: RTX Remix a437ee8 rtx_context.cpp:536, :640, no ray traced
  // frame while shaders compile, the game's own picture goes on]. A harness's request (warm_whole) waits up to
  // SCENE_MAKING_WAIT from its start, 1.5 x the slowest warm making seen (2033 ms in thc_1204's RF_new_2): its pictures need
  // the rays.
  struct SceneMaking {
    bool ready = false;
    int64_t ms = 0;
  };
#if defined(CONTROL_SCENE_MAKING_INLINE)
  // R-748's control (tests only, through RENODX_TW_CONTROL_DEFINES): a request waits for the whole making, as before.
  const auto SCENE_MAKING_WAIT = std::chrono::milliseconds(std::chrono::hours(1));
#else
  const auto SCENE_MAKING_WAIT = std::chrono::milliseconds(warm_whole ? 3000 : 0);
#endif
  std::unique_ptr<twattila::dlaa_helper::RtScene12> making_scene;
  std::future<SceneMaking> scene_making;  // valid: making_scene's making runs, or is done and not yet taken
  std::chrono::steady_clock::time_point scene_making_started;
  std::chrono::steady_clock::time_point scene_making_said;  // when the log last had that it goes on (first: its start)
  bool scene_making_held = false;                           // a test holds it before its device
  SceneMaking scene_made;  // the last making taken
  bool scene_tried = false;  // `scene` came from a making: none is started for it, but where Windows refused its device (refused_tried)
  std::string scene_refusal;
  // Ray tracing's and Ray Reconstruction's devices let go after IDLE_RELEASE idle without a request of theirs
  // (gigabytes of the GPU's memory: 15 GB stayed after RT/PT was turned off, 7.5 GB with it never on, ATN 2026-11-01),
  // opened again with their next one (the addon then captures its scene again: rt_device). FSR's and XeSS's too. Frame
  // generation's resources, swap chain and window too, once its set has no textures of it: turned off in the settings,
  // not ReShade's menu open (1.5 GB stayed; what Streamline itself holds still does: ReleaseIdle).
  // Idle leaves out the worker's runs (release_idle's wake, R-1858) and request runs longer than LONG_RUN (their tail).
  // RENODX_TW_TEST_IDLE_RELEASE_S=<s> (tests only [OURS-12], R-1994 H1): IDLE_RELEASE in whole seconds, said once; unset:
  // 10 s; 0 or not a whole number (ReadWholeNumber): 10 s, said (0 would let every device go between two requests).
  // WARP jobs set 900: one 4K WARP frame runs ~86 s with no request coming (the worker counts as busy only while it
  // records or submits), so 10 s let the scene go between two requests and the harness never captured it again.
  const auto IDLE_RELEASE = [] {
    constexpr auto DEFAULT_RELEASE = std::chrono::seconds(10);
    std::optional<uint32_t> seconds;
    if (std::string why; !twattila::dlaa_helper::ReadWholeNumber("RENODX_TW_TEST_IDLE_RELEASE_S", &seconds, &why)) {
      LogWithTime(std::format("[TW DLAA helper] Test: {}: ignored, idle release after {} s.", why, DEFAULT_RELEASE.count()).c_str());
      return DEFAULT_RELEASE;
    }
    if (!seconds) return DEFAULT_RELEASE;
    if (*seconds == 0) {
      LogWithTime(std::format("[TW DLAA helper] Test: RENODX_TW_TEST_IDLE_RELEASE_S 0 is no idle time: ignored, idle release after {} s.",
                              DEFAULT_RELEASE.count())
                      .c_str());
      return DEFAULT_RELEASE;
    }
    LogWithTime(std::format("[TW DLAA helper] Test: idle release after {} s (RENODX_TW_TEST_IDLE_RELEASE_S).", *seconds).c_str());
    return std::chrono::seconds(*seconds);
  }();
  // [OURS] A frame's present, its Reflex / XeLL sleep included, stays far below LONG_RUN and pauses nothing (frame
  // generation paced to a cap would stretch IDLE_RELEASE to minutes); the inline runs it is for (a ~20 s trace, a > 10 s
  // FSR / XeSS remake under GPU-based validation) are far above it. A kind still asked would go only after 10 or more
  // shorter runs between two of its own requests (each kind is asked every frame, a frame has at most ~6 requests).
  constexpr auto LONG_RUN = std::chrono::seconds(1);
  auto rt_used = std::chrono::steady_clock::now();
  auto rr_used = rt_used;
  // The last evaluation that asked for Ray Reconstruction. rr_used takes every request: a frame generation's present in a menu or while
  // loading still carries the last evaluation's word.
  auto rr_evaluated = rt_used;
  auto fg_used = rt_used;
  auto upscale_used = rt_used;
  const std::array used_times = {&rt_used, &rr_used, &rr_evaluated, &fg_used, &upscale_used};
  // The first ray request since DLSS's last evaluation, or since a gap in them (a loading screen, a pause); none: DLSS ran since.
  std::optional<std::chrono::steady_clock::time_point> rays_without_dlss;
  // What was made ahead for the addon's settings (WARM_*) and no request has come since: not idle while they still ask for it
  // (the first battle can come minutes after the menu).
  uint32_t warm_unused = 0;
  const auto held_for_first_use = [&](uint32_t feature) { return version >= 41 && (warm_unused & shared->warm_features & feature) != 0; };
  bool generation_resources = false;
  // DLSS's release under way (ReleaseIdle's two steps): the video memory before it, its longest step.
  std::optional<uint64_t> generation_memory_before;
  long long generation_release_ms = 0;
  // DLSS's release under way while another backend runs (its first step at the switch): that step's time.
  std::optional<long long> streamline_release_ms;
  bool streamline_used = false;
  // A GPU reset took frame generation's Streamline device and the addon starts a fresh helper (`restartable`): this one
  // answers this request without frame generation and ends at the next (end_for_fresh_helper), nothing of Streamline
  // started again here (its in-process restart can call into a freed sl.common: fg_d3d12.hpp).
  bool helper_restarting = false;
  bool scene_idle = false;
  bool reconstruction_idle = false;
  bool scene_live = false;           // its device made (open or closed: a set without ray tracing closes it, its memory stays)
  bool reconstruction_live = false;
  // The GPU resets that took ray tracing's device in this game session, those before this helper too (an older addon: this helper's alone).
  const bool losses_kept = version >= twattila::dlaa_bridge::MOVING_VERSION;
  uint32_t scene_losses = (losses_kept ? shared->rt_losses : 0u);
  const auto count_scene_loss = [&] {
    ++scene_losses;
    if (losses_kept) {
      shared->rt_losses = scene_losses;
    }
  };
  uint32_t scene_failures = 0;
  uint32_t scene_stalls = 0;
  bool scene_short_of_memory = false;  // as the last one ended
  auto scene_stalled = rt_used;
  auto scene_failed = rt_used;
  const auto scene_off = [&] { return scene_losses >= 2 || scene_failures >= 4 || scene_stalls >= 4; };
  if (scene_losses != 0) {
    LogWithTime(std::format("[TW ray tracing] GPU resets took its device {} times before this helper: {} until the game restarts.", scene_losses,
                            (scene_off() ? "off" : "what they pause stays paused"))
                    .c_str());
  }
  constexpr uint32_t PAUSED_TRACE_FLAGS = twattila::dlaa_bridge::RT_GPU_MICROMAPS | twattila::dlaa_bridge::RT_SWAY_IN_VIEW;
  constexpr uint32_t PAUSED_PATH_FLAGS = twattila::dlaa_bridge::RT_PATH_SER | twattila::dlaa_bridge::RT_PATH_SHARC;
  const auto scene_status = [&]() -> std::string {
    if (scene_off()) return std::string(twattila::dlaa_bridge::RAYS_OFF) + (scene_short_of_memory ? twattila::dlaa_bridge::RAYS_OFF_MEMORY : "");
    if (scene_too_old()) return "Ray tracing needs a newer version of this game's add-on";
    // A refused device's remake shows the refusal until the new device stands: one line in the game's log, not two a second.
    if (scene_making.valid() && (!scene->Refused() || making_scene->DeviceReady())) {
      const auto [ready, asked] = making_scene->ProgramsReady();
      if (asked == 0) return "Ray tracing starts: its device is being made";
      return std::format("Ray tracing starts: {} of {} programs ready", ready, asked);
    }
    std::string status = (stalled_scene ? "Ray tracing waits for the GPU to finish its last requests" : scene->Status());
#if defined(RENODX_RRG)
    // Why AMD FSR Ray Regeneration does not run, on an AMD card: at the line's end, the counts before it cut short for it.
    if (const std::string reason = (ray_regeneration != nullptr ? ray_regeneration->Reason() : std::string()); !reason.empty()) {
      constexpr size_t ROOM = sizeof(shared->rt_status) - 1;
      status.resize(std::min(status.size(), ROOM - std::min(ROOM, reason.size() + 3)));
      status += " | " + reason;
    }
#endif
    return status;
  };
#if defined(RENODX_RRG)
  // Before a scene's Initialize.
  const auto give_ray_regeneration = [&](twattila::dlaa_helper::RtScene12* to) {
    if (ray_regeneration == nullptr && adapter_description.VendorId == twattila::dlaa_helper::RRG_AMD_VENDOR) {
      ray_regeneration = NewRayRegeneration(folder, game, (shared->rt_flags & twattila::dlaa_bridge::RT_DETAILS) != 0,
                                            (version >= 32 ? reinterpret_cast<volatile LONG*>(&shared->rt_di_ok) : nullptr));
    }
    to->UseRayRegeneration(ray_regeneration);
  };
#endif
  // The handles the addon shared for the open set (its textures and fence, duplicated into this process), kept until the
  // next set: a new ray tracing device opens them again.
  std::vector<HANDLE> set_handles;
  // Frame generation (v5 addons with it on): Streamline's D3D12 device, its window and swap chain (made again after a GPU
  // reset removed the device). FSR's or XeSS's (v23 addons) in Streamline's place: one backend serves a set.
  auto generation = std::make_unique<twattila::dlaa_helper::FrameGeneration12>();
  auto proxy_generation = std::make_unique<twattila::dlaa_helper::ProxyFrameGeneration12>();
  uint32_t generation_backend = twattila::dlaa_bridge::FG_BACKEND_DLSS;
  std::array<bool, 3> generation_refused = {};  // backends Auto no longer tries
  // FSR's and XeSS's objects replaced while they still make their context or chain on their own thread (a cold start can
  // pass the answer's budget: upscale_d3d12.hpp): kept until that is done, as stalled_scene, then freed with a request or an
  // idle wake, so no request waits for it. A GPU reset's: freed at once (its making on the removed device ends soon; kept, the
  // device would refuse the new ones: MakeOwnDevice).
  std::vector<std::unique_ptr<twattila::dlaa_helper::Upscaler12>> parked_upscalers;
  std::vector<std::unique_ptr<twattila::dlaa_helper::ProxyFrameGeneration12>> parked_generations;
  // Their end (their queue's wait, AMD's or Intel's own threads, the window's) on a thread of its own, so that no request the game
  // waits for holds it. The object is that thread's alone from here on [AMD: FidelityFX 2.4.0 frame-interpolation-api.md, Thread
  // safety: a context's calls "must be externally synchronized"]. The process's end does not wait for it.
  // Counted while it runs: the next frame generation starts once none does (generation_before_lives).
  const auto generations_ending = std::make_shared<std::atomic<uint32_t>>(0u);
  // RENODX_TW_TEST_FG_END_MS=<ms> (tests only) holds each end that long first.
  std::array<wchar_t, 16> end_delay = {};
  GetEnvironmentVariableW(L"RENODX_TW_TEST_FG_END_MS", end_delay.data(), static_cast<DWORD>(end_delay.size()));
  const auto end_beside = [generations_ending, delay_ms = std::wcstoul(end_delay.data(), nullptr, 10)](
                              std::unique_ptr<twattila::dlaa_helper::ProxyFrameGeneration12> owner) {
    generations_ending->fetch_add(1, std::memory_order_relaxed);
    std::thread([generations_ending, delay_ms, owner = std::move(owner)]() mutable {
      Sleep(delay_ms);
      const auto started = std::chrono::steady_clock::now();
      owner.reset();
      LogWithTime(std::format("[TW DLAA helper] FSR's / XeSS's frame generation let go beside the requests in {} ms.",
                              std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count())
                      .c_str());
      generations_ending->fetch_sub(1, std::memory_order_release);
    }).detach();
  };
  const auto free_parked = [&] {
    // Here, not beside the requests: "XeSS-SR is not thread safe" [Intel: xess_sr_developer_guide_english.md, Thread safety].
    std::erase_if(parked_upscalers, [](const auto& parked) { return !parked->Making() || parked->Lost(); });
    for (auto object = parked_generations.begin(); object != parked_generations.end();) {
      const bool lost = (*object)->Lost();
      if (!lost && (*object)->Making()) {
        ++object;
        continue;
      }
      if (!lost) {
        end_beside(std::move(*object));
      }
      object = parked_generations.erase(object);
    }
  };
  // A frame generation of before that has not ended: parked while its chain is still made, or ending beside the requests.
  // Tests only (RENODX_TW_CONTROL_DEFINES): CONTROL_FG_SWITCH_FORGETS_PARKED leaves the parked ones out.
  const auto generation_before_lives = [&] {
#if !defined(CONTROL_FG_SWITCH_FORGETS_PARKED)
    if (!parked_generations.empty()) return true;
#endif
    return generations_ending->load(std::memory_order_acquire) != 0;
  };
  const auto new_upscaler = [&] {
    if (upscaler->Making() && !upscaler->Lost()) {
      parked_upscalers.push_back(std::move(upscaler));
    }
    upscaler = std::make_unique<twattila::dlaa_helper::Upscaler12>();
  };
  const auto new_proxy_generation = [&] {
    if (proxy_generation->Making() && !proxy_generation->Lost()) {
      parked_generations.push_back(std::move(proxy_generation));
    }
    proxy_generation = std::make_unique<twattila::dlaa_helper::ProxyFrameGeneration12>();
  };
  // RENODX_TW_FAKE_VENDOR (tests): another's GPU, as in the addon.
  if (std::array<wchar_t, 16> fake = {}; GetEnvironmentVariableW(L"RENODX_TW_FAKE_VENDOR", fake.data(), static_cast<DWORD>(fake.size())) != 0) {
    adapter_description.VendorId = std::wcstoul(fake.data(), nullptr, 16);
  }
  bool generation_open = false;
  bool generation_waits = false;  // for the end of the one before (generation_before_lives)
  uint32_t opened_generation = 0;
  // A lost scene's replacement: the addon is told to capture its scene again (one rt_device step) when the new scene opens,
  // at once or, a removed device's, on the next set (R-1539). Told at the replacement, what it captured and the cluster
  // sets it sent before that open (while CompactState read 0) reached no scene and were not sent again.
  bool capture_again_at_open = false;
  // Opened by a set's first DLSS request: a shared texture opened twice in this process (D3D11 and D3D12, or Ray Reconstruction
  // and frame generation) stays on Windows' per-process GPU counter after both let it go, until the process ends, though the
  // GPU frees it (adapter-wide reads stay flat; rr9_, R-609), whichever the order or a new D3D11 device (2026-11-03,
  // tw_fg_test: 190 MiB counted with each Ray Reconstruction set, now 2; frame generation's depth and motion still 64 MiB
  // with each of its sets beside DLSS or Ray Reconstruction).
  ComPtr<ID3D11Texture2D> color;
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11Texture2D> motion;
  twattila::dlaa_helper::MotionXy11 motion_xy;  // `motion` as DLSS takes it: a copy of a share's xy where it has four channels
  ComPtr<ID3D11Texture2D> output;
  ComPtr<ID3D11Texture2D> exposure;  // Shared::dlss_exposure_texture (null: none)
  ComPtr<ID3D11Fence> fence;
  // RENODX_TW_TEST_SET_LEAK=<n> (a test switch, the GPU harness's HARNESS_RELEASE control, memgrow C2): at every n-th new
  // set the last set's depth is kept until the helper ends (the first new set counts, with no depth yet), a known leak its
  // "no memory kept by sets" check must catch. Unset: nothing kept.
  uint32_t test_set_leak = 0;
  if (std::array<wchar_t, 16> every = {};
      GetEnvironmentVariableW(L"RENODX_TW_TEST_SET_LEAK", every.data(), static_cast<DWORD>(every.size())) != 0) {
    test_set_leak = std::wcstoul(every.data(), nullptr, 10);
    LogWithTime(std::format("[TW DLAA helper] Test: RENODX_TW_TEST_SET_LEAK={}: every {}-th new set keeps the last set's depth until the helper ends (0: none).",
                            std::filesystem::path(every.data()).string(), test_set_leak)
                    .c_str());
  }
  uint32_t test_sets = 0;
  std::vector<ComPtr<ID3D11Texture2D>> test_kept_depths;
  // Ray tracing requests of a kind (trace, Light Bounce, reflections, v35 DI, v72 late light) that ran last time are answered once copied (their
  // fence value is always the next; v16: with their new cluster sets' data, which the addon writes again for its next)
  // and recorded in order by a worker of their own while the game goes on; the rest, and anything that opens or closes
  // the scene, wait for the worker to be done.
  using LightList = std::vector<twattila::dlaa_bridge::RtLight>;
  struct Work {
    std::unique_ptr<twattila::dlaa_bridge::Shared> shared;
    std::vector<uint8_t> sets;
    std::shared_ptr<const LightList> lights;
    twattila::dlaa_helper::MaterialTables materials;
  };
  struct RtWork {
    std::mutex mutex;
    std::condition_variable changed;
    std::deque<Work> pending;
    // Blocks of requests that ran, for the next ones: a new 1.2 MB block for each cost 0.3 ms of fresh pages, a kept one's copy 0.02.
    std::vector<std::unique_ptr<twattila::dlaa_bridge::Shared>> spare;
    std::array<bool, 5> ran = {};
    bool busy = false;
    bool stop = false;
  } rt_work;
  // At most this many wait for the worker (ours: above what a game queues, its CPU at most three frames ahead of its GPU,
  // DXGI's default frame latency, with three requests a frame). A host further ahead (the 4K harness under Nsight's GPU
  // Trace: copies of the block and new sets queued without end, +11.3 GB of commit, A32) has its next request run here
  // after the worker's, as a kind's first does.
  constexpr size_t MAX_PENDING = 16;
  bool pending_full_logged = false;  // one line the first time the queue is full, per helper run
  // A trace request's new cluster sets' data: the mapping's start up to the end of the last.
  const auto new_sets = [&](const twattila::dlaa_bridge::Shared& from) {
    size_t bytes = 0;
    for (uint32_t index = 0; version >= 16 && from.rt_request == 1 && index < std::min(from.rt_new_set_count, twattila::dlaa_bridge::RT_NEW_SETS); ++index) {
      const auto& set = from.rt_new_sets[index];
      bytes = std::max(bytes, size_t{set.offset} + static_cast<size_t>(twattila::dlaa_bridge::ClusterSetBytes(set, version)));
    }
    return (cluster_data != nullptr) ? std::span(cluster_data, std::min<size_t>(bytes, twattila::dlaa_bridge::RT_CLUSTER_DATA_BYTES))
                                     : std::span<const uint8_t>();
  };
  // The whole list of torches (v46), copied at a frame's first request: the add-on writes the next frame's into the mapping
  // once it has the answer.
  std::shared_ptr<const LightList> frame_lights = std::make_shared<LightList>();
  uint32_t frame_lights_frame = UINT32_MAX;
  const auto lights_of = [&](const twattila::dlaa_bridge::Shared& from) {
    if (light_data != nullptr && (from.rt_frame != frame_lights_frame || from.rt_request == 1)) {
      frame_lights_frame = from.rt_frame;
      frame_lights = std::make_shared<LightList>(light_data, light_data + std::min(from.rt_light_total, twattila::dlaa_bridge::RT_LISTED_LIGHTS));
    }
    return frame_lights;
  };
  // A trace request's materials, copied before its answer as the lights are: the worker records after it, when the add-on may write the
  // next frame's. A material stays as it is under its number, so the records are one table that only grows (a new one when the add-on's
  // starts again), which every request shares; the frame's surfaces are copied whole.
  std::shared_ptr<twattila::dlaa_bridge::RtMaterial[]> material_records;
  uint32_t material_records_generation = 0;
  uint32_t material_records_count = 0;
  const auto materials_of = [&](const twattila::dlaa_bridge::Shared& from) {
    // The see-through layers' request names this frame's own draws of them, in what moves' places, and the materials that are new since the trace.
    const bool layers = version >= twattila::dlaa_bridge::RT_LAYERS_VERSION && from.rt_request == 5 && from.rt_late_layer == twattila::dlaa_bridge::RT_LATE_SEE_THROUGH
                        && from.rt_layer_draw_count != 0;
    twattila::dlaa_helper::MaterialTables tables;
    // The ground's sums are this process's from here on: 0 in the block says so (dlaa_bridge.hpp TraceScene closes what still stands there).
    if (version >= twattila::dlaa_bridge::GROUND_VERSION && from.rt_request == 1) {
      for (size_t sum = 0; sum < tables.ground_sums.size(); ++sum) {
        tables.ground_sums[sum].reset(reinterpret_cast<HANDLE>(static_cast<uintptr_t>(std::exchange(shared->rt_ground_sums[sum], 0))));
      }
    }
    if (material_data == nullptr || (!layers && (from.rt_request != 1 || (from.rt_surface_count == 0 && from.rt_moving_surface_count == 0)))) return tables;
    const uint32_t count = std::min(from.rt_material_count, twattila::dlaa_bridge::RT_MATERIALS);
    if (material_records == nullptr || material_records_generation != from.rt_material_generation) {
      material_records = std::make_shared<twattila::dlaa_bridge::RtMaterial[]>(twattila::dlaa_bridge::RT_MATERIALS);
      material_records_generation = from.rt_material_generation;
      material_records_count = 0;
    }
    if (count > material_records_count) {
      std::copy(material_data->materials + material_records_count, material_data->materials + count, material_records.get() + material_records_count);
      material_records_count = count;
    }
    tables.materials = material_records;
    tables.placed = (layers ? 0u : std::min(from.rt_surface_count, twattila::dlaa_bridge::RT_SURFACES));
    tables.surfaces.assign(material_data->surfaces, material_data->surfaces + tables.placed);
    const twattila::dlaa_bridge::RtSurface* const moving = material_data->surfaces + twattila::dlaa_bridge::RT_SURFACES;
    tables.surfaces.insert(tables.surfaces.end(), moving, moving + (layers ? std::min(from.rt_layer_draw_count, twattila::dlaa_bridge::RT_LAYER_DRAWS)
                                                                            : std::min(from.rt_moving_surface_count, twattila::dlaa_bridge::RT_MOVING_SURFACES)));
    tables.places.resize(std::min(from.rt_place_row_count, twattila::dlaa_bridge::RT_CONSTANT_ROWS));
    std::memcpy(tables.places.data(), material_data->places, tables.places.size() * twattila::dlaa_bridge::RT_CONSTANT_ROW_BYTES);
    return tables;
  };
#if defined(RENODX_RECORDER)
  // The bridge recorder (the recorder build; rt_d3d12.hpp SaveRecordingState): with RENODX_TW_RECORD=<folder> (relative: the
  // helper's) set when the game starts, a recording starts at the trace of frame RENODX_TW_RECORD_AT (or the first after it)
  // or at the first after renodx_record_now appears next to the helper (looked for at every trace, then deleted; a number in
  // it: the first frame, the add-on's one trigger, test_hooks.hpp's key "record"; a second one: how many frames): the
  // snapshot, then the requests of RENODX_TW_RECORD_FRAMES frames (2) into <folder>\frame_<frame> (with
  // RENODX_TW_RECORD_HISTORIES=1 the last frame's histories too).
  const std::filesystem::path record_folder = [&] {
    std::array<wchar_t, MAX_PATH> value = {};
    if (GetEnvironmentVariableW(L"RENODX_TW_RECORD", value.data(), MAX_PATH) == 0) return std::filesystem::path();
    const std::filesystem::path given = value.data();
    return given.is_absolute() ? given : std::filesystem::path(folder) / given;
  }();
  const auto record_number = [](const wchar_t* name, uint32_t otherwise) {
    std::array<wchar_t, 32> value = {};
    return (GetEnvironmentVariableW(name, value.data(), static_cast<DWORD>(value.size())) != 0) ? static_cast<uint32_t>(std::wcstoul(value.data(), nullptr, 10))
                                                                                                : otherwise;
  };
  struct Recorder {
    uint32_t at = UINT32_MAX;  // the frame a recording starts at (UINT32_MAX: none asked for)
    uint32_t frames = 2;
    uint32_t first = 0;
    uint32_t last = 0;
    const twattila::dlaa_helper::RtScene12* scene = nullptr;  // the recording's (null: none on its way)
    uint32_t traces = 0;
    uint32_t waits = 0;
    uint32_t making = 0;  // the last trace that found ReSTIR PT's programs still being made (0: none did)
    bool held = false;    // the start waits for them (said once)
  };
  const uint32_t record_frames = std::max(record_number(L"RENODX_TW_RECORD_FRAMES", 2), 1u);
  Recorder recorder = {.at = record_number(L"RENODX_TW_RECORD_AT", UINT32_MAX), .frames = record_frames};
  const std::filesystem::path record_marker = std::filesystem::path(folder) / L"renodx_record_now";
  // A recorder's line into the helper's log and <folder>\recorder.log (kept when the helper's log is not: another process
  // holding it, a helper started again).
  const auto say = [&](const std::string& line) {
    LogWithTime(line.c_str());
    SYSTEMTIME now;
    GetLocalTime(&now);
    std::error_code ignored;
    std::filesystem::create_directories(record_folder, ignored);
    std::ofstream(record_folder / L"recorder.log", std::ios::app)
        << std::format("{:02}:{:02}:{:02} pid {} {}\n", now.wHour, now.wMinute, now.wSecond, GetCurrentProcessId(), line);
  };
  // A throw on its way (no memory at the commit limit: the snapshot, the start, a line's words; a request's own stays
  // in RecordRequest) never ends the helper (R-2222b): its line, a start on its way given up (its folder gets no
  // complete.txt), a recording already on left to finish (its notes say what it lost).
  const auto record = [&](const twattila::dlaa_bridge::Shared& from) {
    if (record_folder.empty()) return;
    try {
      const uint32_t frame = from.rt_frame;
      if (recorder.scene != nullptr) {
        if (recorder.scene != scene.get()) {
          recorder.scene = nullptr;
          say("[TW recorder] The recording stopped: a new ray tracing scene (a GPU reset, a failed request or 10 s idle).");
        } else if (frame > recorder.last || frame < recorder.first) {
          recorder.scene = nullptr;
          say(std::format("[TW recorder] {}.", scene->FinishRecording()));
        }
        return;
      }
      // The marker stays until a recording starts or is refused (a helper started again finds it too).
      ++recorder.traces;
      if (recorder.at == UINT32_MAX && GetFileAttributesW(record_marker.c_str()) != INVALID_FILE_ATTRIBUTES) {
        std::ifstream marker(record_marker);
        uint32_t named = 0;
        if (!(marker >> named)) {
          named = 0;  // no number, or one no frame has: at once
        }
        if (!(marker >> recorder.frames) || recorder.frames == 0) {
          recorder.frames = record_frames;
        }
        recorder.at = std::max(frame, named);
        say(std::format("[TW recorder] renodx_record_now found at frame {}: {} frames from frame {} on.", frame, recorder.frames, recorder.at));
      }
#if defined(RENODX_UNIFIED_PT_MODULE)
      // A recorded request waits for ReSTIR PT's programs (rt_d3d12.hpp TakePipelines, the lock step), on a cold driver over a minute: longer
      // than the add-on's watcher lets the GPU work stand, so it ended the helper (12-27). The sets are asked for one behind the other (the
      // hits' materials some frames after the first): the start waits until none was being made for this many traces. Not in `waits`.
      constexpr uint32_t STEADY_TRACES = 120;
      if (scene->MakingUnified()) {
        recorder.making = recorder.traces;
      }
      if (recorder.making != 0 && recorder.traces - recorder.making < STEADY_TRACES) {
        if (recorder.at != UINT32_MAX && frame >= recorder.at && !std::exchange(recorder.held, true)) {
          say(std::format("[TW recorder] Frame {}: ReSTIR PT's programs are still being made; the recording starts {} traces after them.", frame, STEADY_TRACES));
        }
        return;
      }
      recorder.held = false;
#endif
      if (recorder.at == UINT32_MAX || frame < recorder.at) return;
      std::string why;
      bool refused = false;
      const std::filesystem::path into = record_folder / std::format("frame_{}", frame);
      const bool saved = scene->SaveRecordingState(into, frame, &why, &refused);
      // Still waiting after ~30 s (a scene that keeps capturing): given up, logged.
      if (!saved && !refused && recorder.waits >= 1800) {
        refused = true;
        why = std::format("still {} after {} traces", why, recorder.waits);
      }
      if (saved || refused) {
        std::error_code ignored;
        std::filesystem::remove(record_marker, ignored);
      }
      if (!saved) {
        if (refused) {
          recorder.at = UINT32_MAX;
          recorder.waits = 0;
          say(std::format("[TW recorder] Not recorded at frame {}: {}.", frame, why));
        } else if (recorder.waits++ % 60 == 0) {
          say(std::format("[TW recorder] Frame {}: {}; tried again at the next trace.", frame, why));
        }
        return;
      }
      scene->RecordFrames(into, frame, frame + recorder.frames - 1, true, record_number(L"RENODX_TW_RECORD_HISTORIES", 0) != 0);
      recorder = {.frames = recorder.frames, .first = frame, .last = frame + recorder.frames - 1, .scene = scene.get(), .traces = recorder.traces};
      say(std::format("[TW recorder] Recording frames {} to {} into {} ({}).", frame, recorder.last, renodx::utils::path::ToUtf8(into), why));
    } catch (const std::exception& error) {
      const bool starting = recorder.at != UINT32_MAX;
      std::array<char, 512> line = {};  // no std::format: its words may find no memory either
      std::snprintf(line.data(), line.size(), "[TW recorder] A recorder step failed (%s)%s.", error.what(),
                    starting ? "; the recording's start given up" : "");
      LogWithTime(line.data());
      if (starting) {
        recorder.at = UINT32_MAX;
        recorder.waits = 0;
        std::error_code ignored;
        std::filesystem::remove(record_marker, ignored);
        scene->FinishRecording();  // a snapshot's job waited for, the recording reset: no request, no complete.txt
      }
    }
  };
#endif
  // Set by a request that lost its scene (a removed device, a failed or timed-out request), on the worker or here: the
  // request loop's wait wakes for it (R-738, restart_lost_scene below).
  const HANDLE scene_lost = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  const auto run = [&](const twattila::dlaa_bridge::Shared& from, std::span<const uint8_t> sets, const std::shared_ptr<const LightList>& lights,
                       twattila::dlaa_helper::MaterialTables materials) {
    bool ran = false;
    scene->UseLightList(lights);
    if (from.rt_request == 1) {
      scene->UseMaterials(std::move(materials));
    }
    // The DI request (v35): answered also in a helper built without RTXDI (Di's no-op there), never run as a paths request.
    if (version >= 72 && from.rt_request == 5) {
      ran = scene->Late(from, std::move(materials));
    } else if (version >= 35 && from.rt_request == 4) {
      ran = scene->Di(from);
    } else if (version >= 7 && from.rt_request >= 2) {
      ran = scene->Paths(from, version, from.rt_request == 3);
    } else {
#if defined(RENODX_RECORDER)
      record(from);
#endif
      // A frame's ray tracing starts with its trace request, so the last frame's last submit is behind: Nsight Graphics'
      // frame boundary (the helper never presents, its default delimiter).
      NGFX_FrameBoundary_D3D12_Params boundary = {.version = NGFX_FrameBoundary_D3D12_Params_VER, .commandQueue = scene->Queue()};
      NGFX_FrameBoundary_D3D12(&boundary);
#if defined(RENODX_RECORDER)
      if (twattila::dlaa_helper::end_viewer_frame != nullptr) twattila::dlaa_helper::end_viewer_frame();
#endif
      ran = scene->Trace(from, version, sets);
    }
    if (!ran && scene_lost != nullptr && scene->Lost()) {
      SetEvent(scene_lost);
    }
    return ran;
  };
  const auto kind = [&](const twattila::dlaa_bridge::Shared& from) {
    // Older blocks keep their index for every value (a stray 4 or more is a reflections request's there, as before v35).
    static_assert(std::tuple_size_v<decltype(rt_work.ran)> == 5);
    const uint32_t kinds = (version >= 72) ? 5u : ((version >= 35) ? 4u : 3u);
    return std::min(version >= 7 ? from.rt_request : 1u, kinds) - 1;
  };
  // (v84) What the scene had no room for. Entries first, then the word that counts them, then the frame all of it goes up to: never past an
  // entry that still waits here, the add-on takes "answered, and no entry" for "it is there".
  std::deque<twattila::dlaa_bridge::RtRefused> refused_waiting;
  uint32_t refused_written = 0;
  // How many entries stand, and what the scene has no room for. Also before each new rt_device: the add-on that sees the number captures its
  // scene once, with or without materials as the new scene takes them. After a GPU reset the materials are paused.
  const auto publish_room = [&](bool no_structures) {
    if (version < twattila::dlaa_bridge::ROOM_VERSION) return;
    std::atomic_ref(shared->rt_room)
        .store((refused_written << twattila::dlaa_bridge::RT_ROOM_REFUSED_SHIFT) | (no_structures ? twattila::dlaa_bridge::RT_ROOM_NO_STRUCTURES : 0u)
                   | ((!scene->TakesHitMaterials() || scene_losses != 0) ? twattila::dlaa_bridge::RT_ROOM_NO_MATERIALS : 0u),
               std::memory_order_release);
  };
  // Its status for the addon, (v15) the garbage triangles its scene left out so far, the last such capture's key, and
  // (v16) whether it takes compact draws.
  const auto publish = [&](const twattila::dlaa_bridge::Shared& from) {
    strncpy_s(shared->rt_status, scene_status().c_str(), _TRUNCATE);
    if (const std::string reports = scene->TakeReports(); !reports.empty()) ReShadeLogMessage(nullptr, 0, reports.c_str());
    if (version >= 15) {
      const auto& left_out = scene->LeftOutSoFar();
      shared->rt_left_out = left_out.far_off + left_out.parts + left_out.others + left_out.not_finite;
      shared->rt_left_out_key = left_out.key;
    }
    if (version >= 16) {
      shared->rt_compact_ok = (cluster_data != nullptr) ? scene->CompactState() : 0u;
      shared->rt_dynamic_uvs = twattila::dlaa_bridge::RT_DYNAMIC_UVS;
    }
    if (version >= 23) shared->rt_nrd_off = scene->NrdOff();
    if (version >= twattila::dlaa_bridge::RT_VOLUME_VERSION) {
      shared->rt_volume_auto = scene->SmokeLightAuto();
      std::atomic_ref(shared->rt_volume_frame).store(scene->SmokeLightFrame(), std::memory_order_release);
    }
    if (version >= twattila::dlaa_bridge::GROUND_VERSION) {
      std::atomic_ref(shared->rt_ground_held).store(scene->GroundHeld(), std::memory_order_release);
    }
    if (version >= twattila::dlaa_bridge::RT_VOLUME_SUN_VERSION) {
      std::atomic_ref(shared->rt_volume_sun_frame).store(scene->SmokeSunFrame(), std::memory_order_release);
    }
    if (version >= twattila::dlaa_bridge::RT_PIECES_VERSION) {
      std::atomic_ref(shared->rt_piece_answer).store(scene->PieceAnswer(), std::memory_order_release);
      if (scene->TakeCaptureAgain()) {
        publish_room(false);
        ++shared->rt_device;
      }
    }
    if (version >= 32) {
      uint32_t answer = scene->DiOk() | (scene_losses != 0 ? twattila::dlaa_bridge::RT_DI_OK_UNIFIED_PAUSED : 0u)
                        | (scene->MemoryShort() ? twattila::dlaa_bridge::RT_DI_OK_MEMORY_SHORT : 0u)
                        | (scene->LowMemory() ? twattila::dlaa_bridge::RT_DI_OK_LOW_MEMORY : 0u);
      // What the card can not is known once the scene has its device: one not made yet, or given up, says neither.
      if (scene->Queue() != nullptr) {
        answer |= (scene->Sorts() ? 0u : twattila::dlaa_bridge::RT_DI_OK_NO_SORTING) | (scene->TakesMicromaps() ? 0u : twattila::dlaa_bridge::RT_DI_OK_NO_MICROMAPS);
      }
#if defined(RENODX_RRG)
      if (ray_regeneration != nullptr) {
        answer |= ray_regeneration->Bits();
      }
#endif
      // RT_DI_OK_RAY_REGENERATION_INSIDE comes and goes from AMD's library's threads: kept as it stands.
      std::atomic_ref word(shared->rt_di_ok);
      uint32_t before = word.load();
      while (!word.compare_exchange_weak(before, answer | (before & twattila::dlaa_bridge::RT_DI_OK_RAY_REGENERATION_INSIDE))) {
      }
    }
    auto room = scene->TakeRoomAnswer();  // whatever the version: with an older add-on nothing may pile up
    if (version >= twattila::dlaa_bridge::ROOM_VERSION) {
      std::ranges::move(room.refused, std::back_inserter(refused_waiting));
      const uint32_t read = std::atomic_ref(shared->rt_refused_read).load(std::memory_order_acquire);
      while (!refused_waiting.empty() && ((refused_written - read) & twattila::dlaa_bridge::RT_ROOM_COUNT) < twattila::dlaa_bridge::RT_REFUSED) {
        shared->rt_refused[refused_written % twattila::dlaa_bridge::RT_REFUSED] = refused_waiting.front();
        refused_written = (refused_written + 1) & twattila::dlaa_bridge::RT_ROOM_COUNT;
        refused_waiting.pop_front();
      }
      if (room.traced) {
        const auto tell = [](uint32_t* word, uint32_t value) { std::atomic_ref(*word).store(value, std::memory_order_relaxed); };
        tell(&shared->rt_room_back, room.back);
        for (size_t kind = 0; kind < room.left.size(); ++kind) tell(&shared->rt_room_left[kind], room.left[kind]);
        for (size_t kind = 0; kind < room.run.size(); ++kind) tell(&shared->rt_room_run[kind], room.run[kind]);
        for (size_t kind = 0; kind < room.coming.size(); ++kind) tell(&shared->rt_room_coming[kind], room.coming[kind]);
      }
      publish_room(room.no_structures);
      if (room.traced) {
        std::atomic_ref(shared->rt_room_frame)
            .store((refused_waiting.empty() ? room.frame : refused_waiting.front().frame - 1), std::memory_order_release);
      }
      // The last of all, also for a trace that failed or did not run.
      if (from.rt_request == 1) {
        std::atomic_ref(shared->rt_trace_frame).store(from.rt_frame, std::memory_order_release);
      }
    }
  };
  std::thread rt_worker([&] {
    std::unique_lock lock(rt_work.mutex);
    while (true) {
      rt_work.changed.wait(lock, [&] { return rt_work.stop || !rt_work.pending.empty(); });
      if (rt_work.pending.empty()) return;
      Work work = std::move(rt_work.pending.front());
      rt_work.pending.pop_front();
      rt_work.busy = true;
      lock.unlock();
      const bool ran = run(*work.shared, work.sets, work.lights, std::move(work.materials));
      publish(*work.shared);
      lock.lock();
      rt_work.ran[kind(*work.shared)] = ran;
      rt_work.spare.push_back(std::move(work.shared));
      rt_work.busy = false;
      rt_work.changed.notify_all();
    }
  });
  const auto rt_drain = [&] {
    std::unique_lock lock(rt_work.mutex);
    rt_work.changed.wait(lock, [&] { return rt_work.pending.empty() && !rt_work.busy; });
  };
  // A GPU fault or hang (Windows' timeout detection) removed the ray tracing's device, or a request could not be recorded:
  // where the GPU stopped logged (DRED) and a new scene (opened by the caller after the first; the addon captures its scene
  // again when it opens: capture_again_at_open).
  const auto replace_lost_scene = [&] {
    rt_drain();
    // A failed request's reason (its skip text or Close's HRESULT) goes with the scene.
    const std::string why = scene->Status();
    const bool removed = scene->Removed();
    scene_short_of_memory = scene->MemoryShort();
    if (removed) {
#if defined(RENODX_AFTERMATH)
      // RENODX_TW_AFTERMATH: its dump made before a new device (Aftermath's steps for a lost device: polled, ~3 s at most).
      if (const auto crash_dump_status = twattila::dlaa_helper::aftermath.crash_dump_status; crash_dump_status != nullptr) {
        GFSDK_Aftermath_CrashDump_Status status = GFSDK_Aftermath_CrashDump_Status_Unknown;
        crash_dump_status(&status);
        for (int polls = 0; polls < 60 && status != GFSDK_Aftermath_CrashDump_Status_CollectingDataFailed
                            && status != GFSDK_Aftermath_CrashDump_Status_Finished;
             ++polls) {
          Sleep(50);
          crash_dump_status(&status);
        }
        LogWithTime(std::format("[TW DLAA helper] Nsight Aftermath: the dump's status {} (4: written).", static_cast<int>(status)).c_str());
      }
#endif
      ReShadeLogMessage(nullptr, 0, scene->LostReport().c_str());
    }
    const bool stalled = !removed && scene->TimedOut();
    const auto stall = scene->LastStall();
    const bool held_materials = !removed && scene->HeldHitMaterials();
    hit_materials_left_out = hit_materials_left_out || held_materials || removed;
#if defined(RENODX_RRG)
    ID3D12Device* const lost_device = scene->TellRayRegenerationLost();
#endif
    if (stalled) {
      stalled_scene = std::move(scene);
    }
    scene = new_scene();
#if defined(RENODX_RRG)
    // The old scene is gone: with AMD's contexts gone too nothing holds the removed device, and a new one can be made.
    if (removed && ray_regeneration != nullptr && !ray_regeneration->DropDevice(lost_device)) {
      ray_regeneration_stuck = true;
      LogWithTime("[TW DLAA helper] AMD FSR Ray Regeneration did not let go of the removed device in time.");
    }
#endif
    scene_tried = false;
    scene_open = false;
    {
      const std::unique_lock lock(rt_work.mutex);
      rt_work.ran = {};
    }
    if (stalled) {
      const auto now = std::chrono::steady_clock::now();
      if (now - scene_stalled > STALL_MEMORY) {
        scene_stalls = 0;
      }
      scene_stalled = now;
      ++scene_stalls;
      const std::string values = std::format("its fence at {}, waited for {}, stall {} of 4", stall.completed, stall.wanted, scene_stalls);
      if (scene_off()) {
        LogWithTime(std::format("[TW ray tracing] Off until the game restarts (the GPU did not finish its requests in time, four times in a row; {}).", values)
                        .c_str());
      } else {
        LogWithTime(std::format("[TW ray tracing] The GPU did not finish its last requests in time ({}; its device was not removed): ray tracing "
                                "passes until it has, then starts again{}.",
                                values, (held_materials ? " without the hits' materials" : ""))
                        .c_str());
      }
      return;
    }
    if (held_materials) {
      ReShadeLogMessage(nullptr, 0, std::format("[TW ray tracing] Started again after a failed request ({}), without the hits' materials.", why).c_str());
      return;
    }
    if (!removed) {
      if (const auto now = std::chrono::steady_clock::now(); now - std::exchange(scene_failed, now) > STALL_MEMORY) {
        scene_failures = 0;
      }
      ++scene_failures;
      if (scene_off()) {
        ReShadeLogMessage(nullptr, 0, std::format("[TW ray tracing] Off until the game restarts (a fourth failed request: {}).", why).c_str());
      } else {
        ReShadeLogMessage(nullptr, 0, std::format("[TW ray tracing] Started again after a failed request ({}).", why).c_str());
      }
      return;
    }
    count_scene_loss();
    ReShadeLogMessage(nullptr, 0, (scene_losses == 1)
                                      ? "[TW ray tracing] Started again on a new device, with GPU Micromap Baking and the Experimental Swaying "
                                        "Shadows Range, Off-Screen Sway, Shader Execution Reordering, SHaRC Radiance Cache, ReSTIR PT and Hit "
                                        "Materials paused until the game restarts."
                                      : "[TW ray tracing] Off until the game restarts (a second GPU reset).");
  };
  // An idle release destroys its device on a thread of its own, off the request loop: ray tracing's scene (its device and
  // gigabytes) took 70 to 101 ms inside the answer to the DLSS request that found it idle, a frame's hitch in the game
  // (2026-11-16 audit A1g); Ray Reconstruction's release held them 50 to 60 ms (R-118: its device goes beside, NGX's
  // shutdown stays on the loop). Joined before its owner makes a device again and at the end.
  std::thread scene_release;
  std::thread reconstruction_release;
  const auto wait_release = [](std::thread* release) {
    if (release->joinable()) {
      release->join();
    }
  };
  const auto ms_since = [](std::chrono::steady_clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
  };
  // Before another D3D12 device or runtime is made on this thread (its object not Settled): the scene's making past its
  // process-wide calls (make_side_by_side), 120 to 245 ms after its start, 5.9 s on a PC short of memory; its programs go on beside.
  const auto wait_scene_device = [&] {
    while (scene_making.valid() && !scene_making_held && !making_scene->DeviceReady()
           && scene_making.wait_for(std::chrono::milliseconds(5)) != std::future_status::ready) {
    }
  };
  // A making started (none while one runs or waits to be taken), by a request or the warm-ahead.
  // RENODX_TW_TEST_SCENE_MAKING_DELAY_MS=<ms> (a test switch, R-748's gate) holds it that long first, a cold driver's making
  // on demand.
  const auto start_scene_making = [&] {
    if (scene_making.valid()) return;
    wait_release(&scene_release);
    DWORD delay_ms = 0;
    if (std::array<wchar_t, 16> value = {};
        GetEnvironmentVariableW(L"RENODX_TW_TEST_SCENE_MAKING_DELAY_MS", value.data(), static_cast<DWORD>(value.size())) != 0) {
      delay_ms = std::wcstoul(value.data(), nullptr, 10);
      LogWithTime(std::format("[TW DLAA helper] Test: ray tracing's making held {} ms (RENODX_TW_TEST_SCENE_MAKING_DELAY_MS).", delay_ms).c_str());
    }
    scene_making_held = delay_ms != 0;
    making_scene = new_scene();
#if defined(RENODX_RRG)
    give_ray_regeneration(making_scene.get());
#endif
    scene_making_started = std::chrono::steady_clock::now();
    scene_making_said = scene_making_started;
    scene_making = std::async(std::launch::async, [making = making_scene.get(), on = adapter.Get(), &folder,
                                                   details = (shared->rt_flags & twattila::dlaa_bridge::RT_DETAILS) != 0,
                                                   any_gpu = other_upscaler(), delay_ms, ms_since] {
      const auto started = std::chrono::steady_clock::now();
      Sleep(delay_ms);
      const bool ready = making->Initialize(on, folder, details, any_gpu);
      return SceneMaking{.ready = ready, .ms = ms_since(started)};
    });
  };
  // A making that goes on (R-2595): its count of programs growing, the driver compiles ones it does not know; standing still, it
  // hangs.
  const auto say_scene_making = [&] {
    FILETIME created = {};
    FILETIME exited = {};
    FILETIME kernel = {};
    FILETIME user = {};
    GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
    const auto seconds = [](FILETIME time) { return ((uint64_t{time.dwHighDateTime} << 32) | time.dwLowDateTime) / 10'000'000; };
    const auto [ready, asked] = making_scene->ProgramsReady();
    LogWithTime(std::format("[TW DLAA helper] Ray tracing's device and pipelines still being made after {} s ({} of {} programs, {} s of processor time).",
                            ms_since(scene_making_started) / 1000, ready, asked, seconds(kernel) + seconds(user))
                    .c_str());
  };
  // The made scene becomes `scene` (false: still being made). `whole`: a harness's warm-ahead (warm_whole); else at most
  // SCENE_MAKING_WAIT from the making's start.
  const auto take_made_scene = [&](bool whole) {
    if (!scene_making.valid()) return true;
    if (whole) {
      // This wait has no limit of its own.
      while (scene_making.wait_for(std::chrono::seconds(10)) != std::future_status::ready) {
        say_scene_making();
      }
    } else if (scene_making.wait_until(scene_making_started + SCENE_MAKING_WAIT) != std::future_status::ready) {
      return false;
    }
    scene_made = scene_making.get();
    scene = std::move(making_scene);
    scene_tried = true;
    scene_live = true;
    rt_used = std::chrono::steady_clock::now();
    return true;
  };
  // Each open that did its work gets one line with its time (not a replay's): how close a cold shader cache runs to the
  // addon's wait for a set's first answer.
  const auto open_scene = [&] {
    wait_release(&scene_release);
    const bool details = (shared->rt_flags & twattila::dlaa_bridge::RT_DETAILS) != 0;
    scene_live = !scene_off();
    const auto started = std::chrono::steady_clock::now();
    if (scene_live && !stalled_scene && !replayable && !scene_tried && scene->Queue() == nullptr) {
      start_scene_making();
    }
    // One whose device Windows refused is made again on its own thread (refused_tried), never inside a request.
    if (!take_made_scene(false) || (!replayable && scene->Refused())) {
      scene_open = false;
      rt_used = std::chrono::steady_clock::now();
      return;
    }
#if defined(RENODX_RRG)
    give_ray_regeneration(scene.get());
#endif
    const bool initialized = scene_live && !stalled_scene && scene->Initialize(adapter.Get(), folder, details, other_upscaler());
    // "D3D12 buffers failed" and the like: the half gigabyte and more it made before goes back to a game that is short of it. scene_tried
    // stays: not made again before the idle release.
    if (scene_live && !stalled_scene && !initialized && scene->Failed() && scene->Queue() != nullptr && !scene->Removed()) {
      auto given_up = new_scene();
      given_up->GiveUp(scene->Status());
      if (const std::string reports = scene->TakeReports(); !reports.empty()) ReShadeLogMessage(nullptr, 0, reports.c_str());
      LogWithTime(std::format("[TW ray tracing] Off, its memory given back: {}.", scene->Status()).c_str());
      scene = std::move(given_up);
    }
    const auto initialize_ms = ms_since(started);
    scene_open = initialized && scene->Open(*shared, version, replayable);
    rays_starting = scene_open;
    // From here on: a set's first request is an evaluation, and an open can take longer than the idle time by itself.
    rt_used = std::chrono::steady_clock::now();
    if (scene_open && capture_again_at_open) {
      capture_again_at_open = false;
      publish_room(false);
      if (version >= 15) ++shared->rt_device;
    }
    if (scene_open && !replayable) {
      const auto open_ms = ms_since(started);
      LogWithTime(std::format("[TW DLAA helper] Ray tracing opened in {} ms (device and pipelines {} ms, the set {} ms).", open_ms,
                              initialize_ms, open_ms - initialize_ms)
                      .c_str());
      log_memory("ray tracing opened", true);
    }
  };
  // A lost scene is replaced as soon as anything sees it: the failing request (scene_lost), the idle wake or the next
  // request (R-738: the idle wake only logged a removal, and the replacement, with the addon's new capture it asks for, came
  // with the next set's first request, a frame later than when a request of the old set saw it: 0-mesh frames in thc_1204's
  // RF_new_1). A failed request's set opened again at once; a new set's opens follow in the request (beside Ray
  // Reconstruction's, r6 H1). A removed device's set is not opened again (R-1539, ATN's Q61 b): the shared fence it opened
  // reads all ones, so the addon's next Prepare makes a new set, and until then that set's requests pass without ray
  // tracing instead of tracing unsynced on its dead fence. Replayable opens no shared fence (no new set follows): at once.
  const auto restart_lost_scene = [&] {
    // A failed request's flag is the worker's to write: read with the worker idle (else its scene_lost comes later).
    bool worker_idle = false;
    {
      const std::unique_lock lock(rt_work.mutex);
      worker_idle = rt_work.pending.empty() && !rt_work.busy;
    }
    const bool removed = scene->Removed();
    if (!removed && !(worker_idle && scene->Lost())) return;
    // Lost while its programs were made, it never opened this set's fence: opened here on the new device, unless another removed
    // device left that fence at all ones (a new set follows then).
    const bool lost_unopened = !scene_open && scene_wanted() && !scene_idle && fence && fence->GetCompletedValue() != UINT64_MAX;
    const bool reopen = shared->generation == opened_generation && (lost_unopened || (scene_open && (!removed || replayable)));
    replace_lost_scene();
    capture_again_at_open = true;
    if (reopen) {
      open_scene();
    }
  };
  // A making nobody waits for, or one a harness's request stopped waiting for (R-748): taken once made, its set opened
  // if it still asks for ray tracing. No limit; the log has each minute that it goes on, as of a slow start (dlaa_bridge.hpp
  // WarmAhead).
  const auto finish_scene_making = [&] {
    if (!scene_making.valid()) return;
    if (scene_making.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
      if (const auto now = std::chrono::steady_clock::now(); now - scene_making_said >= std::chrono::minutes(1)) {
        scene_making_said = now;
        say_scene_making();
      }
      return;
    }
    take_made_scene(false);
    // A refused one is made again each second: its refusal is said once.
    if (const std::string refusal = (scene->Refused() ? scene->Status() : std::string());
        std::exchange(scene_refusal, refusal) != refusal || refusal.empty()) {
      LogWithTime(std::format("[TW DLAA helper] Ray tracing's device and pipelines made on their own thread in {} ms{}{}.", scene_made.ms,
                              (warm_whole ? ", after its request stopped waiting" : ""),
                              (scene_made.ready ? "" : " (" + scene->Status() + ")"))
                      .c_str());
    }
    if (scene_wanted() && !scene_idle && shared->generation == opened_generation) {
      open_scene();
    } else if (scene->Failed() && scene->Status().find(twattila::dlaa_bridge::RAYS_OFF_MEMORY) != std::string::npos) {
      // Made ahead, without the memory for it: what it made goes back, and the first set that asks for the rays makes them anew.
      if (const std::string reports = scene->TakeReports(); !reports.empty()) ReShadeLogMessage(nullptr, 0, reports.c_str());
      scene = new_scene();
      scene_tried = false;
      scene_live = false;
    }
  };
  // The open set's objects in Ray Reconstruction and frame generation (their handles stay open: set_handles), the latter on a
  // new device when a GPU reset removed its own.
  std::string reconstruction_refusal;
  const auto open_reconstruction = [&] {
    if (replayable) return;
    wait_release(&reconstruction_release);
    if (!reconstruction->Settled()) {
      wait_scene_device();
    }
    reconstruction_live = true;
    const auto started = std::chrono::steady_clock::now();
    reconstruction_open = reconstruction->Initialize(adapter.Get(), folder)
                          && reconstruction->Open({shared->color, shared->depth, shared->motion, shared->output,
                                                   (version >= 81 && shared->rr_diffuse_albedo != 0) ? shared->rr_diffuse_albedo : shared->diffuse_albedo,
                                                   shared->specular_albedo, shared->normals, shared->roughness},
                                                  shared->fence, (version >= 17) ? shared->rr_hit_distance : 0u,
                                                  (version >= 25) ? std::array{shared->rr_extra[0], shared->rr_extra[1], shared->rr_extra[2]}
                                                                  : std::array<uint64_t, twattila::dlaa_helper::EXTRA_INPUTS>{},
                                                  (version >= twattila::dlaa_bridge::RR_LAST_GUIDES_VERSION) ? shared->rt_sun : 0u);
    rr_used = std::chrono::steady_clock::now();
    // A refused one is asked again each second: its refusal is said once.
    if (reconstruction_open) {
      LogWithTime(std::format("[TW DLAA helper] Ray Reconstruction opened in {} ms.", ms_since(started)).c_str());
      log_memory("Ray Reconstruction opened", true);
    } else if (reconstruction->Status() != reconstruction_refusal) {
      reconstruction_refusal = reconstruction->Status();
      ReShadeLogMessage(nullptr, 0, ("[TW DLAA helper] " + reconstruction_refusal).c_str());
    }
  };
  // Ray Reconstruction's and ray tracing's devices and pipelines made side by side before their opens (PKG-A M01, r6 H1;
  // one after the other they took ~3.1 s inside the game's first request): ray tracing's on a thread of its own, Ray
  // Reconstruction's here, so NVIDIA's runtime is only ever called from this thread (DLSS Programming Guide 5.2.4: NGX's
  // API is not thread safe; the DLSS and frame generation calls and the question for newer models run here too). Ray
  // Reconstruction's device first, alone:
  // both makings go through D3D12's process-wide entry points (D3D12GetInterface, D3D12CreateDevice), for which Microsoft
  // documents no thread safety (ours: in order, not a lock rt_d3d12.hpp would have to share); a device's own methods, pipelines
  // too, are free-threaded [DirectX-Specs CPUEfficiency.md, Threading Model]. Then the scene's, waited for before NVIDIA's runtime
  // starts here and before whatever makes another device or runtime later (wait_scene_device): what NGX does inside its Init beside
  // D3D12GetInterface, CreateDeviceFactory and NvAPI_Initialize is undocumented.
  // The thread reads nothing shared (its values copied first), writes only its scene and is joined before anything else
  // uses either object.
  // Ray tracing's pipelines are compiled at the lowest priority, as NVIDIA's RTX Remix does beside a running game
  // (RtScene12::OnCompilerThreads): the warm-ahead and the game's requests only start them (finish_scene_making takes them), a
  // harness's request waits SCENE_MAKING_WAIT at most. open_reconstruction and open_scene then find their devices made and open the
  // set alone; a failure stays theirs to say (Initialize again: sticky, or tried again as before). `what`: the line's start;
  // nothing to make, no line.
  const auto make_side_by_side = [&](bool make_reconstruction, bool make_scene, const char* what, bool in_request) {
    if (replayable) return;
    make_reconstruction = make_reconstruction && !reconstruction->Settled();
    make_scene = make_scene && !scene_off() && !stalled_scene && !scene_tried && scene->Queue() == nullptr && !scene_making.valid();
    if (!make_reconstruction && !make_scene) return;
    if (make_reconstruction) {
      wait_release(&reconstruction_release);
      wait_scene_device();
    }
    const auto started = std::chrono::steady_clock::now();
    ComPtr<ID3D12Device> reconstruction_device;
    HRESULT reconstruction_made = S_OK;
    if (make_reconstruction) {
      reconstruction_made = twattila::dlaa_helper::MakeOwnDevice(adapter.Get(), &reconstruction_device);
    }
    const auto reconstruction_device_ms = ms_since(started);
    if (make_scene) {
      start_scene_making();
      // Its device first, alone, then its programs beside what the settings and the game's requests make (Ray Reconstruction's
      // runtime, Streamline, FSR's and XeSS's devices) [NV: RTX Remix a437ee8 starts NGX (rtx_ngx_wrapper.cpp:349) and its programs
      // on threads of their own once its device is made]. A request for the rays alone does not wait.
      if (!in_request || make_reconstruction) {
        wait_scene_device();
      }
    }
    const bool reconstruction_ready = reconstruction_device && reconstruction->Initialize(reconstruction_device.Get(), folder);
    const auto reconstruction_ms = ms_since(started);
    const bool scene_taken = make_scene && (in_request || warm_whole) && take_made_scene(!in_request);
    const auto made = std::chrono::steady_clock::now();
    std::string reconstruction_part = "Ray Reconstruction not asked";
    if (make_reconstruction) {
      reconstruction_live = true;
      rr_used = made;
      if (FAILED(reconstruction_made)) {
        reconstruction_part = std::format("Ray Reconstruction: no D3D12 device (0x{:08X})", static_cast<uint32_t>(reconstruction_made));
      } else {
        reconstruction_part = std::format("Ray Reconstruction {} ms (its device {} ms, NVIDIA's runtime {} ms{})", reconstruction_ms, reconstruction_device_ms,
                                          reconstruction_ms - reconstruction_device_ms, (reconstruction_ready ? "" : "; " + reconstruction->Status()));
      }
    }
    std::string scene_part = "ray tracing not asked";
    if (scene_taken) {
      scene_part = std::format("ray tracing {} ms on its own thread{}", scene_made.ms, (scene_made.ready ? "" : " (" + scene->Status() + ")"));
    } else if (scene_making.valid()) {
      scene_live = true;
      rt_used = made;
      scene_part = std::format("ray tracing still being made on its own thread after {} ms (it passes until made)", ms_since(scene_making_started));
    }
    LogWithTime(std::format("[TW DLAA helper] {}: {}, {}; {} ms in all.", what, reconstruction_part, scene_part, ms_since(started)).c_str());
    // PKG-F F0, an event of ours beside the design's: M01 makes the devices and the scene's fixed rooms here, before the opens.
    log_memory("the devices made side by side", true);
  };
  // Streamline stopped after a GPU reset (both start again, Streamline first), Ray Reconstruction's object made again before
  // it (fg_bridge_test 2026-11-16): NGX's shutdown in that object's destructor after Streamline's stop faults in nvngx_dlssd,
  // and with Streamline left running its next evaluation crashes (2026-11-03). A removed device of Ray Reconstruction's goes
  // that way (kept, no new device could be made: MakeOwnDevice); after Streamline's own loss its live object stays
  // unreleased instead: that shutdown before Streamline's stop leaves Streamline's removed device held (also with
  // FreeResources first). Both removed at once: no order found (the first way, Streamline's device then held).
  const auto stop_streamline = [&] {
    generation->Shutdown();
    generation = std::make_unique<twattila::dlaa_helper::FrameGeneration12>();
    streamline_used = false;
    streamline_release_ms.reset();
  };
  const auto generation_status = [&] {
    return (generation_backend == twattila::dlaa_bridge::FG_BACKEND_DLSS) ? generation->Status().c_str() : proxy_generation->Status().c_str();
  };
  // Shared::fg_status. Auto went past DLSS for something the player can change: that stands behind the running one's line [NV:
  // ProgrammingGuideDLSS_G.md 17.0 :959-960 "inform the user accordingly"].
  // Tests only (RENODX_TW_CONTROL_DEFINES): CONTROL_FG_REASON_KEPT leaves it in the log.
  const auto tell_generation_status = [&] {
    std::string line = generation_status();
#if !defined(CONTROL_FG_REASON_KEPT)
    if (generation_backend != twattila::dlaa_bridge::FG_BACKEND_DLSS && version >= 23 && shared->fg_backend == twattila::dlaa_bridge::FG_BACKEND_AUTO
        && !generation->PlayerCan().empty()) {
      line += ". For DLSS: " + generation->PlayerCan();
    }
#endif
    strncpy_s(shared->fg_status, line.c_str(), _TRUNCATE);
  };
  const auto generation_presented = [&] {
    return (generation_backend == twattila::dlaa_bridge::FG_BACKEND_DLSS) ? generation->Presented() : proxy_generation->Presented();
  };
  const auto generation_lost = [&] {
    return (generation_backend == twattila::dlaa_bridge::FG_BACKEND_DLSS) ? generation->Lost() : proxy_generation->Lost();
  };
  std::string generation_refusal;
  const auto open_generation = [&] {
    using namespace twattila::dlaa_bridge;
    const auto started = std::chrono::steady_clock::now();
    const bool streamline_lost = generation->Lost();
    if (streamline_lost && restartable) {
      helper_restarting = true;
    } else if (streamline_lost) {
      ReShadeLogMessage(nullptr, 0, "[TW DLAA helper] A GPU reset removed frame generation's device: Streamline started again.");
      reconstruction->Close();
      reconstruction.release();
      reconstruction = std::make_unique<twattila::dlaa_helper::RayReconstruction12>();
      stop_streamline();
    }
    // This helper ends before the next request for a fresh one (the request loop): this request passes without frame
    // generation, the game's own image shown.
    if (helper_restarting) {
      generation_open = false;
      strncpy_s(shared->fg_status, "Frame generation: a GPU reset removed its device; the helper starts again", _TRUNCATE);
      shared->fg_failed = 1;
      return;
    }
    // The player's choice alone (DLSS only on NVIDIA's GPUs, else as Auto), or Auto's order.
    const bool nvidia = adapter_description.VendorId == 0x10DE;
    const uint32_t wanted = (version >= 23 ? shared->fg_backend : FG_BACKEND_DLSS);
    std::array<uint32_t, 3> order = {FG_BACKEND_FSR, FG_BACKEND_XESS, FG_BACKEND_FSR};
    size_t count = 2;
    if (wanted != FG_BACKEND_AUTO && (wanted != FG_BACKEND_DLSS || nvidia || version < 23)) {
      order[0] = wanted;
      count = 1;
    } else if (nvidia) {
      order = {FG_BACKEND_DLSS, FG_BACKEND_FSR, FG_BACKEND_XESS};
      count = 3;
    } else if (adapter_description.VendorId == 0x8086) {
      order = {FG_BACKEND_XESS, FG_BACKEND_FSR, FG_BACKEND_FSR};
    }
    generation_open = false;
    generation_waits = false;
    for (size_t index = 0; index < count && !generation_open; ++index) {
      const uint32_t backend = order[index];
      if (generation_refused[backend]) continue;
      // Another backend's window and swap chain gone first; its memory with them (FSR's or XeSS's chain still being made:
      // parked, FreeResources would wait for it here). DLSS's window is hidden here, its memory goes in ReleaseIdle's two
      // steps, the second ten seconds later beside the other's frames (release_idle).
      // Tests only (RENODX_TW_CONTROL_DEFINES): CONTROL_FG_SWITCH_FREES_AT_ONCE all at once, without Streamline's presents;
      // CONTROL_FG_SWITCH_FORGETS drops a release that still waits at any later set (and fg_d3d12.hpp's two).
#if defined(CONTROL_FG_SWITCH_FORGETS)
      streamline_release_ms.reset();
#endif
      if (generation_resources && generation_backend != backend) {
        if (generation_backend == FG_BACKEND_DLSS) {
#if defined(CONTROL_FG_SWITCH_FREES_AT_ONCE)
          generation->FreeResources();
#else
          const auto release_started = std::chrono::steady_clock::now();
          if (!generation->ReleaseIdle()) {
            // The idle release's first step was done before: that one's time.
            streamline_release_ms = (generation_memory_before ? generation_release_ms : ms_since(release_started));
          }
#endif
        } else if (proxy_generation->Making() || proxy_generation->Lost()) {
          new_proxy_generation();
        } else {
          end_beside(std::exchange(proxy_generation, std::make_unique<twattila::dlaa_helper::ProxyFrameGeneration12>()));
        }
      }
      generation_backend = backend;
      // One at a time [Intel: xess_fg_developer_guide_english.md, Compatibility with Third-Party Frame Generation Software: the application
      // "must fully shut down XeSS-FG" before another one and "shut down any other" before XeSS-FG]: asked again by the first request after
      // the end; until then they pass without it, the game's own image shown.
      // Tests only (RENODX_TW_CONTROL_DEFINES): CONTROL_FG_SWITCH_WAITS_FOR_NONE starts it beside the end.
#if !defined(CONTROL_FG_SWITCH_WAITS_FOR_NONE)
      if (generation_before_lives()) {
        generation_waits = true;
        break;
      }
#endif
      if (backend == FG_BACKEND_DLSS) {
        if (!generation->Settled()) {
          wait_scene_device();
        }
        streamline_used = true;
        // DLSS again before its second step: that release ends here, else it would stop the frame generation that is on after
        // each present. What is still held goes with this backend's own release, or with the next switch, also when DLSS then
        // does not open (generation_resources is false once the other one's memory went).
        // Tests only (RENODX_TW_CONTROL_DEFINES): CONTROL_FG_SWITCH_KEEPS_RELEASE goes on with it.
#if !defined(CONTROL_FG_SWITCH_KEEPS_RELEASE)
        if (streamline_release_ms) {
          streamline_release_ms.reset();
          generation_resources = true;
        }
#endif
        generation_open = generation->Initialize(adapter.Get(), folder, (version >= 12 ? shared->fg_preset : 0u)) && generation->Open(*shared, version);
      } else {
        if (proxy_generation->Lost() || proxy_generation->Backend() != backend) {
          if (proxy_generation->Lost()) ReShadeLogMessage(nullptr, 0, "[TW DLAA helper] A GPU reset removed frame generation's device: a new one.");
          new_proxy_generation();
        }
        if (!proxy_generation->Settled()) {
          wait_scene_device();
        }
        generation_open = proxy_generation->Initialize(adapter.Get(), folder, backend, (shared->rt_flags & RT_DETAILS) != 0)
                          && proxy_generation->Open(*shared, version);
      }
      if (!generation_open) {
        // Sticky inside FSR's or XeSS's object, not a new device refused for a while after GPU resets; Streamline's is its own.
        generation_refused[backend] = backend != FG_BACKEND_DLSS && proxy_generation->Failed();
        // A refused device is asked again each second: its refusal is said once.
        if (generation_refusal != generation_status()) {
          generation_refusal = generation_status();
          ReShadeLogMessage(nullptr, 0, generation_status());
        }
      }
    }
    // The other's textures of the last set let go.
    if (generation_backend == FG_BACKEND_DLSS) {
      proxy_generation->Close();
    } else {
      generation->Close();
    }
    // FSR's and XeSS's swap chain is still being made on its own thread (Making): their time is the start's only.
    if (generation_open && !replayable) {
      LogWithTime(std::format("[TW DLAA helper] Frame generation ({}) {} in {} ms.", FG_BACKEND_NAMES[generation_backend],
                              (generation_backend == FG_BACKEND_DLSS ? "opened" : "started"), ms_since(started))
                      .c_str());
    }
    tell_generation_status();
    if (version >= 13) shared->fg_presented = generation_presented();
    shared->fg_failed = ((generation_open || generation_waits) ? 0u : 1u);
    if (version >= 23) shared->fg_running = generation_backend;
    if (streamline_lost && reconstruction_open) open_reconstruction();
  };
  // A release's line in the log: how long it stalled the requests (an answer later than 5 s turns DLSS off) and this
  // process's video memory before and after, then its memory line (PKG-F F0).
  const auto video_memory_mb = [&] {
    DXGI_QUERY_VIDEO_MEMORY_INFO info = {};
    if (memory_adapter) memory_adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info);
    return info.CurrentUsage / (1024 * 1024);
  };
  const auto logged_release = [&](const char* what, const auto& release) {
    const auto started = std::chrono::steady_clock::now();
    const uint64_t before = video_memory_mb();
    release();
    const auto took = ms_since(started);
    ReShadeLogMessage(nullptr, 0, std::format("{} ({} ms; this process's video memory {} -> {} MB).", what, took, before, video_memory_mb()).c_str());
    log_memory("the idle release", false);
  };
  // What the add-on's settings ask for (v41, WARM_*) keeps its runtime. An add-on that tells nothing keeps its 10 s: DLSS turned off
  // there sends no request and no empty set (Ryse, Tales, Expeditions Rome, Shogun 2, Divinity EE), so its last request would hold the
  // memory for the session.
  const auto told = [&] { return version >= 41 && std::atomic_ref(shared->warm_serial).load(std::memory_order_acquire) != 0; };
  const auto settings_ask = [&](uint32_t feature) { return told() && (shared->warm_features & feature) != 0; };
  // DLSS's D3D11 objects let go (R-648: 1.3-1.9 GB stayed with Ray Reconstruction or FSR after DLAA, until an empty set).
  // NGX preserves the immediate context's state (NVIDIA's DLSS Programming Guide 5.2.5, p. 43), but a released feature's
  // memory stays with D3D11 / its driver, which defer destruction, until ClearState + Flush + Trim (DestroyReleased); under Ray
  // Reconstruction or FSR / XeSS (D3D12) no D3D11 work follows to flush it.
  // `release_feature`: the feature goes first (NVIDIA's DLSS Programming Guide 5.5 order, no evaluation still running), NGX with it
  // unless the settings still ask for DLSS (also with Ray Reconstruction on: a switch back then makes the feature alone, R-2956) or
  // Streamline runs (its next evaluation crashes after an NGX shutdown: release_idle, Ray Reconstruction's). The textures stay with the set: the game's, opened here.
  // Its line: this process's video memory / private bytes at each step.
  const auto release_super_resolution = [&](std::string_view why, bool release_feature) {
    const auto private_mb = [] {
      PROCESS_MEMORY_COUNTERS_EX counters = {.cb = sizeof(counters)};
      GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters), sizeof(counters));
      return uint64_t{counters.PrivateUsage >> 20};
    };
    const auto started = std::chrono::steady_clock::now();
    const std::string before = std::format("{} / {} MB", video_memory_mb(), private_mb());
    std::string feature_released;
    if (release_feature) {
      // A failed one starts again whole.
      if ((settings_ask(twattila::dlaa_bridge::WARM_DLSS) || streamline_used) && !backend.Failed()) {
        backend.ReleaseFeature();
      } else {
        backend.Reset();
      }
      super_resolution_ran = false;
      motion_xy.Release();
      feature_released = std::format(", {} / {} after NGX's release in {} ms", video_memory_mb(), private_mb(), ms_since(started));
    }
    talesofarise::dlss::DestroyReleased(context.Get(), device.Get());
    LogWithTime(std::format("[TW DLAA helper] {} ({} ms; this process's video memory / private bytes {}{}, {} / {} after D3D11's flush).",
                            why, ms_since(started), before, feature_released, video_memory_mb(), private_mb())
                    .c_str());
    if (twattila::dlaa_helper::MemoryMapOn()) {
      log_memory(why, false);
    }
  };
  // RENODX_TW_TEST_FREE_RECONSTRUCTION=1 (a test arm [OURS], R-2431): its feature (~0.65 GB) freed after IDLE_RELEASE too.
  std::array<wchar_t, 4> free_reconstruction = {};
  const bool test_free_reconstruction =
      GetEnvironmentVariableW(L"RENODX_TW_TEST_FREE_RECONSTRUCTION", free_reconstruction.data(), static_cast<DWORD>(free_reconstruction.size())) == 1
      && free_reconstruction[0] == L'1';
  // Lets go what was idle for IDLE_RELEASE up to `as_of`: a request's start (so nothing it opens or asks for is let go
  // by it, also after an open longer than IDLE_RELEASE), else now. `woken`: the idle wait timed out, 1 s without a
  // request.
  const auto release_idle = [&](std::chrono::steady_clock::time_point as_of, bool woken) {
    bool worker_busy = false;
    {
      const std::unique_lock lock(rt_work.mutex);
      worker_busy = rt_work.busy || !rt_work.pending.empty();
    }
    // [OURS] Woken with no request while the worker has one: the game's GPU waits for it, so nothing is idle (R-1858);
    // the idle count starts again at the worker's end. A request's tail finds its own work on the worker: there only the
    // scene waits (below). NVIDIA (DLSS Programming Guide 5.5 p. 54, 5.6 p. 55) and D3D12 (Microsoft's porting guide:
    // nothing changed until the GPU has finished using it) ask only that no GPU work is in flight at a release, which the
    // fence waits give; when to let go is ours. A cleared time (R-648) stays cleared.
    if (worker_busy && woken) {
      for (auto* used : used_times) {
        if (*used != std::chrono::steady_clock::time_point{}) {
          *used = std::max(*used, as_of);
        }
      }
      return;
    }
    // `owner` destroyed on `*release` (the one before joined first), its line logged there.
    const auto release_beside = [&](std::thread* release, std::string what, auto owner) {
      wait_release(release);
      *release = std::thread([what = std::move(what), owner = std::move(owner), &logged_release]() mutable {
        logged_release(what.c_str(), [&] { owner.reset(); });
      });
    };
    // Why it goes: a request of another upscaler cleared its time (R-648), else IDLE_RELEASE idle.
    const auto release_reason = [](std::chrono::steady_clock::time_point used) {
      return (used == std::chrono::steady_clock::time_point{}) ? "not asked by this set (another upscaler took over)" : "off for 10 s";
    };
    // DLSS's runtime alone: made ahead, or kept as its feature went (another anti-aliasing's empty set comes before the add-on tells that
    // DLSS is no longer asked for). Not beside Streamline, as Ray Reconstruction's below.
    if (told() && !settings_ask(twattila::dlaa_bridge::WARM_DLSS) && !super_resolution_ran && backend.Settled() && !backend.Failed()
        && !streamline_used) {
      release_super_resolution("DLSS let go: no longer asked for by the settings", true);
    }
    // Ray Reconstruction first: its NGX shutdown on this thread then runs before the scene's release starts beside it.
    // Asked for, its runtime stays, and its feature until another upscaler's next request (R-2431; made again: 1.5 s, the feature alone
    // 0.13 to 0.22 s of the game's thread) [NV: DLSS Programming Guide 310.9.16 5.5, a feature is released when it is no longer needed;
    // RTX Remix a437ee8 releases it in the first frame of another upscaler (rtx_context.cpp:451-465), its NGX with the device
    // (rtx_ngx_wrapper.cpp:369-378)]. Not a removed device, asked for or made ahead: held, it would refuse the next one made
    // (MakeOwnDevice).
    const bool keep_reconstruction = settings_ask(twattila::dlaa_bridge::WARM_RECONSTRUCTION) && !reconstruction->Lost();
    // [OURS OP-672] What NVIDIA refused is asked for again behind such a pause of its evaluations (the next battle), whatever else is asked
    // meanwhile: its memory can be free by then, and nothing else asks while the player changes nothing. NVIDIA's own asks at each
    // evaluation (rr_d3d12.hpp), which holds the game's thread each time.
    if (as_of - rr_evaluated > IDLE_RELEASE) {
      reconstruction->AskAgain();
    }
    if (reconstruction_live && as_of - rr_used > IDLE_RELEASE
        && (reconstruction->Lost() || !held_for_first_use(twattila::dlaa_bridge::WARM_RECONSTRUCTION))
        && (!keep_reconstruction || test_free_reconstruction)) {
      reconstruction_live = false;
      const std::string released = std::format("[TW DLAA helper] Ray Reconstruction {}: ", release_reason(rr_used));
      if (streamline_used || keep_reconstruction) {
        // NGX stays: its shutdown, also of another device, crashes Streamline's next evaluation (2026-11-03, fg_bridge_test). The
        // feature's memory goes with it (FreeMemOnReleaseFeature).
        logged_release((released + "its feature released").c_str(), [&] { reconstruction->ReleaseFeature(); });
      } else {
        // NGX's shutdown stays on this thread: its API is not thread safe (DLSS Programming Guide 5.2.4) and DLSS's D3D11
        // evaluations run here. The D3D12 device and its objects go beside the requests.
        logged_release((released + "NVIDIA's runtime shut down").c_str(), [&] { reconstruction->Shutdown(); });
        if (reconstruction->Lost()) {
          // A removed device still held beside would refuse the next one made (MakeOwnDevice): it goes here, at once.
          logged_release((released + "its removed device released").c_str(), [&] { reconstruction.reset(); });
        } else {
          release_beside(&reconstruction_release, released + "its device released, beside the requests", std::move(reconstruction));
        }
        reconstruction = std::make_unique<twattila::dlaa_helper::RayReconstruction12>();
        reconstruction_open = false;
        reconstruction_idle = true;
      }
    }
    // The worker's scene goes only with the worker idle (checked above; only this thread gives it work). ReSTIR PT's pipelines still being
    // made: at a later wake, once made. Its end would wait for them, and the next request for its end, past the add-on's wait.
#if defined(RENODX_UNIFIED_PT_MODULE)
    const bool unified_making = !worker_busy && scene_live && scene->MakingUnified();
#else
    constexpr bool unified_making = false;
#endif
    if (!worker_busy && scene_live && !scene_making.valid() && version >= 15 && as_of - rt_used > IDLE_RELEASE && !unified_making
        && !held_for_first_use(twattila::dlaa_bridge::WARM_RAY_TRACING)) {
      // Its pools' high-water marks at the end (PKG-F F0: a battle's peak), its memory line with the release's.
      if (const std::string pools = scene->PoolsLine("the idle release"); !pools.empty()) {
        LogWithTime(pools.c_str());
      }
      release_beside(&scene_release, "[TW ray tracing] Off for 10 s: its memory released, beside the requests (it starts again when turned on)",
                     std::move(scene));
      hit_materials_left_out = scene_losses != 0;
      scene = new_scene();
      scene_tried = false;
      scene_open = false;
      scene_live = false;
      scene_idle = true;
      {
        const std::unique_lock lock(rt_work.mutex);
        rt_work.ran = {};
      }
      publish_room(false);
      ++shared->rt_device;
    }
    if (upscaler_live && as_of - upscale_used > IDLE_RELEASE) {
      logged_release(std::format("[TW DLAA helper] FSR / XeSS {}: their memory released", release_reason(upscale_used)).c_str(), new_upscaler);
      upscaler_tried = false;
      upscaler_open = false;
      upscaler_live = false;
    }
    // DLSS's second step while another backend runs, whatever that one does (open_generation began it). A removed device's
    // is open_generation's: a fresh helper, or stop_streamline.
    if (streamline_release_ms && !generation->Lost()) {
      const auto started = std::chrono::steady_clock::now();
      if (generation->ReleaseIdle()) {
        ReShadeLogMessage(nullptr, 0,
                          std::format("[TW DLAA helper] Frame generation (DLSS) let its memory go after the switch to another one (steps {} and {} ms; "
                                      "this process's video memory now {} MB).",
                                      *streamline_release_ms, ms_since(started), video_memory_mb())
                              .c_str());
        log_memory("DLSS's frame generation let go", false);
        streamline_release_ms.reset();
      }
    }
    // FSR's or XeSS's chain still being made: let go at a later wake, once made (FreeResources would wait for it here).
    const bool generation_making = generation_backend != twattila::dlaa_bridge::FG_BACKEND_DLSS && proxy_generation->Making();
    if (generation_resources && as_of - fg_used > IDLE_RELEASE && !generation_making) {
      if (generation_backend == twattila::dlaa_bridge::FG_BACKEND_DLSS) {
        // In two steps ten seconds apart, the second at a later wake or request: one line for both.
        if (!generation_memory_before) {
          generation_memory_before = video_memory_mb();
          generation_release_ms = 0;
        }
        const auto started = std::chrono::steady_clock::now();
        const bool released = generation->ReleaseIdle();
        generation_release_ms = std::max<long long>(generation_release_ms, ms_since(started));
        if (released) {
          ReShadeLogMessage(nullptr, 0,
                            std::format("[TW DLAA helper] Frame generation off for 10 s: its memory released (longest step {} ms; this process's "
                                        "video memory {} -> {} MB).",
                                        generation_release_ms, *generation_memory_before, video_memory_mb())
                                .c_str());
          log_memory("the idle release", false);
          generation_memory_before.reset();
          generation_resources = false;
        }
      } else {
        if (generation_open || proxy_generation->Failed() || proxy_generation->Lost()) {
          // No request for 10 s with its set still open: none waits for this, and the next one finds the object open.
          logged_release("[TW DLAA helper] Frame generation off for 10 s: its memory released", [&] { proxy_generation->FreeResources(); });
        } else {
          // The game's requests go on without it: beside them, as at a switch (R-866). Its next set opens the new object.
          LogWithTime("[TW DLAA helper] Frame generation off for 10 s: FSR's / XeSS's goes beside the requests.");
          end_beside(std::exchange(proxy_generation, std::make_unique<twattila::dlaa_helper::ProxyFrameGeneration12>()));
        }
        generation_resources = false;
      }
    }
  };
  // Whose device a GPU reset removed, once each, also with no request coming (the game stuck: ATN's freeze left no line here).
  // 0x887A0006: hung, its own work. 0x887A0007: reset, another's work.
  std::array<HRESULT, 5> removed_logged = {};
  auto last_request = std::chrono::steady_clock::now();
  const auto log_removed_devices = [&] {
    const std::array<std::pair<const char*, HRESULT>, 5> reasons = {{
        {"its D3D11", device->GetDeviceRemovedReason()},
        {"ray tracing's", scene->RemovedReason()},
        {"Ray Reconstruction's", reconstruction->RemovedReason()},
        {"FSR's / XeSS's", upscaler->RemovedReason()},
        {"frame generation's", (generation_backend == twattila::dlaa_bridge::FG_BACKEND_DLSS) ? generation->RemovedReason() : proxy_generation->RemovedReason()},
    }};
    for (size_t index = 0; index < reasons.size(); ++index) {
      const auto& [whose, reason] = reasons[index];
      if (reason == removed_logged[index]) continue;
      removed_logged[index] = reason;
      if (SUCCEEDED(reason)) continue;
      LogWithTime(std::format("[TW DLAA helper] A GPU reset removed {} device (0x{:08X}), last request {} ms ago.", whose, static_cast<uint32_t>(reason),
                              ms_since(last_request))
                      .c_str());
    }
  };
  // A GPU reset removed `whose` device with Streamline in use: this helper ends, its request unanswered. The addon
  // sees the exit at once, its watcher's rescue frees what the game's GPU waits for, then the addon starts the fresh
  // helper. No unwinding of the removed devices' objects (as unproven_gpu_completion).
  const auto end_for_fresh_helper = [&](const char* whose) {
    log_removed_devices();
    // Ray tracing's went with them and was not replaced yet (restart_lost_scene): the fresh helper has to know of it.
    if (scene->Removed()) {
      count_scene_loss();
    }
    LogWithTime(std::format("[TW DLAA helper] A GPU reset removed {} device: this helper ends for a fresh one ({} of {}).",
                            whose, restarts + 1, twattila::dlaa_bridge::HELPER_RESTARTS)
                    .c_str());
    TerminateProcess(GetCurrentProcess(), twattila::dlaa_bridge::HELPER_EXIT_RESTART);
  };
  // v30: this set's fence as read now, for the addon's watcher (a request's work that the GPU never finishes shows there
  // as a value that stays behind; the game's thread may be blocked by then, so also read each second without a request).
  const auto publish_fence = [&] {
    if (version < 30) return;
    shared->fence_generation = opened_generation;
    shared->fence_completed = (fence ? fence->GetCompletedValue() : UINT64_MAX);
  };
  // R-899: an HDR screenshot from the addon's copy of its swap chain (Shared::shot_*), read here on this D3D11 device and
  // written as a 16-bit PQ BT.2020 PNG with cICP 9 / 16 / 0 / 1 (.agents/skills/bt2020-png-generation) on a thread of its
  // own, next to the log: none of the game's memory or time (R-032: a ReShade 4K screenshot took a 32-bit game 30-95 MB
  // of its largest free block). The next one is read once the last is written.
  std::future<void> shot_writing;
  const auto take_shot = [&] {
    if (version < 34 || std::atomic_ref(shared->shot_serial).load(std::memory_order_acquire) == shared->shot_read) return;
    if (shot_writing.valid() && shot_writing.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    const uint32_t serial = shared->shot_serial;
    const auto format = static_cast<DXGI_FORMAT>(shared->shot_format);
    const auto handle = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(shared->shot_texture));
    ComPtr<ID3D11Texture2D> source;
    HRESULT result = device1->OpenSharedResource1(handle, IID_PPV_ARGS(source.GetAddressOf()));
    CloseHandle(handle);
    D3D11_TEXTURE2D_DESC desc = {};
    ComPtr<ID3D11Texture2D> staging;
    if (SUCCEEDED(result)) {
      source->GetDesc(&desc);
      desc.Usage = D3D11_USAGE_STAGING;
      desc.BindFlags = 0;
      desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
      desc.MiscFlags = 0;
      result = device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf());
    }
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(result)) {
      context->CopyResource(staging.Get(), source.Get());
      result = context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
    }
    const size_t pixel_bytes = (format == DXGI_FORMAT_R16G16B16A16_FLOAT) ? 8 : 4;
    std::vector<uint8_t> raw;
    if (SUCCEEDED(result)) {
      raw.resize(size_t{desc.Width} * desc.Height * pixel_bytes);
      for (UINT y = 0; y < desc.Height; ++y) {
        std::memcpy(raw.data() + (size_t{y} * desc.Width * pixel_bytes), static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch),
                    desc.Width * pixel_bytes);
      }
      context->Unmap(staging.Get(), 0);
    }
    std::atomic_ref(shared->shot_read).store(serial, std::memory_order_release);
    if (FAILED(result) || (format != DXGI_FORMAT_R10G10B10A2_UNORM && format != DXGI_FORMAT_R16G16B16A16_FLOAT)) {
      LogWithTime(std::format("[TW DLAA helper] HDR screenshot not taken (0x{:08X}, format {}).", static_cast<uint32_t>(result), static_cast<uint32_t>(format)).c_str());
      return;
    }
    SYSTEMTIME now = {};
    GetLocalTime(&now);
    const std::wstring name = std::format(L"renodx-tw-hdr-{:04}{:02}{:02}-{:02}{:02}{:02}-{:03}.png", now.wYear, now.wMonth, now.wDay, now.wHour,
                                          now.wMinute, now.wSecond, now.wMilliseconds);
    shot_writing = std::async(std::launch::async, [raw = std::move(raw), width = desc.Width, height = desc.Height, format, path = folder + L"\\" + name] {
      const auto started = std::chrono::steady_clock::now();
      // HDR10 is PQ BT.2020 already (10 bits to 16: the top bits repeated below). scRGB is linear BT.709 at 80 nits per 1.0
      // (IEC 61966-2-1 Amd 1 / Microsoft's scRGB, its reference white): to BT.2020 by ITU-R BT.2087-0's matrix, then PQ by
      // SMPTE ST 2084's constants; negative and above 10000 nits clipped.
      const auto pq = [](float rgb709_0, float rgb709_1, float rgb709_2, size_t channel) {
        constexpr std::array<std::array<float, 3>, 3> BT709_TO_BT2020 = {{{0.6274f, 0.3293f, 0.0433f}, {0.0691f, 0.9195f, 0.0114f}, {0.0164f, 0.0880f, 0.8956f}}};
        const auto& row = BT709_TO_BT2020[channel];
        const float nits = std::clamp((row[0] * rgb709_0 + row[1] * rgb709_1 + row[2] * rgb709_2) * 80.f, 0.f, 10000.f);
        constexpr float M1 = 2610.f / 16384.f;
        constexpr float M2 = 2523.f / 32.f;
        constexpr float C1 = 3424.f / 4096.f;
        constexpr float C2 = 2413.f / 128.f;
        constexpr float C3 = 2392.f / 128.f;
        const float power = std::pow(nits / 10000.f, M1);
        return static_cast<uint16_t>(std::lround(std::pow((C1 + C2 * power) / (1.f + C3 * power), M2) * 65535.f));
      };
      // One filter-0 byte a row, then big-endian 16-bit RGB.
      const size_t row_bytes = 1 + (size_t{width} * 6);
      std::vector<unsigned char> rows(row_bytes * height);
      for (size_t pixel = 0; pixel < size_t{width} * height; ++pixel) {
        std::array<uint16_t, 3> rgb = {};
        if (format == DXGI_FORMAT_R10G10B10A2_UNORM) {
          uint32_t packed = 0;
          std::memcpy(&packed, raw.data() + (pixel * 4), 4);
          for (size_t channel = 0; channel < 3; ++channel) {
            const uint32_t value = (packed >> (10 * channel)) & 0x3FFu;
            rgb[channel] = static_cast<uint16_t>((value << 6) | (value >> 4));
          }
        } else {
          std::array<DirectX::PackedVector::HALF, 4> halves = {};
          std::memcpy(halves.data(), raw.data() + (pixel * 8), 8);
          const float red = DirectX::PackedVector::XMConvertHalfToFloat(halves[0]);
          const float green = DirectX::PackedVector::XMConvertHalfToFloat(halves[1]);
          const float blue = DirectX::PackedVector::XMConvertHalfToFloat(halves[2]);
          for (size_t channel = 0; channel < 3; ++channel) {
            rgb[channel] = pq(red, green, blue, channel);
          }
        }
        unsigned char* out = rows.data() + ((pixel / width) * row_bytes) + 1 + ((pixel % width) * 6);
        for (const uint16_t value : rgb) {
          *out++ = static_cast<unsigned char>(value >> 8);
          *out++ = static_cast<unsigned char>(value & 0xFFu);
        }
      }
      int compressed_bytes = 0;
      unsigned char* compressed = stbi_zlib_compress(rows.data(), static_cast<int>(rows.size()), &compressed_bytes, stbi_write_png_compression_level);
      if (compressed == nullptr) {
        LogWithTime("[TW DLAA helper] HDR screenshot not written (no memory to compress it).");
        return;
      }
      std::vector<unsigned char> png = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
      const auto big_endian = [&png](uint32_t value) {
        for (int shift = 24; shift >= 0; shift -= 8) {
          png.push_back(static_cast<unsigned char>(value >> shift));
        }
      };
      const auto chunk = [&](const char* type, std::span<const unsigned char> data) {
        big_endian(static_cast<uint32_t>(data.size()));
        const size_t typed = png.size();
        png.insert(png.end(), type, type + 4);
        png.insert(png.end(), data.begin(), data.end());
        big_endian(stbiw__crc32(png.data() + typed, static_cast<int>(png.size() - typed)));
      };
      const std::array<unsigned char, 13> header = {static_cast<unsigned char>(width >> 24), static_cast<unsigned char>(width >> 16),
                                                    static_cast<unsigned char>(width >> 8),  static_cast<unsigned char>(width),
                                                    static_cast<unsigned char>(height >> 24), static_cast<unsigned char>(height >> 16),
                                                    static_cast<unsigned char>(height >> 8), static_cast<unsigned char>(height),
                                                    16, 2, 0, 0, 0};
      chunk("IHDR", header);
      // BT.2020 primaries, PQ, RGB (identity), full range.
      chunk("cICP", std::array<unsigned char, 4>{9, 16, 0, 1});
      chunk("IDAT", std::span<const unsigned char>(compressed, static_cast<size_t>(compressed_bytes)));
      chunk("IEND", {});
      STBIW_FREE(compressed);
      std::ofstream file(path, std::ios::binary);
      file.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
      file.close();
      LogWithTime(std::format("[TW DLAA helper] HDR screenshot {} ({} x {}, {} MB) in {} ms{}.", renodx::utils::path::ToUtf8(std::filesystem::path(path).filename()), width, height,
                              png.size() >> 20, std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count(),
                              (file.fail() ? ": not written" : ""))
                      .c_str());
    });
  };
  // NGX's render sizes of a feature for an output size, into the block (`settled`: an answer, else asked again).
  const auto answer_render_sizes = [&](twattila::dlaa_bridge::RenderSizesFeature feature, uint32_t output_width, uint32_t output_height,
                                       const twattila::dlaa_helper::NgxRenderSizes& sizes, bool settled) {
    std::atomic_ref known(shared->render_sizes_known);
    if (shared->render_sizes_output_width != output_width || shared->render_sizes_output_height != output_height) {
      known.store(0);
      shared->render_sizes_output_width = output_width;
      shared->render_sizes_output_height = output_height;
    }
    std::copy_n(sizes.begin(), twattila::dlaa_bridge::RENDER_SIZES_V36_MODES, shared->render_sizes[feature]);
    // Ultra Quality's past the first modes', for the add-ons whose block has it.
    if (version >= 39) shared->render_sizes_ultra_quality[feature] = sizes[twattila::dlaa_bridge::RENDER_SIZES_ULTRA_QUALITY];
    if (settled) known.fetch_or(1u << feature, std::memory_order_release);
  };
  // DLSS's, its runtime started for them; anew after a refused feature (a preset picked in a menu before FSR's first frame asks for them:
  // all zero, they would be kept as known and the page would lose its DLSS modes). The addon's refusal stands until it takes it back.
  const auto dlss_render_sizes = [&](uint32_t output_width, uint32_t output_height) {
    if (backend.Unavailable() == twattila::dlaa_bridge::DLSS_REFUSED_FEATURE) {
      backend.AskAgain();
    }
    if (!backend.Settled()) {
      wait_scene_device();
    }
    return backend.RenderSizes(device, output_width, output_height);
  };
  // Whether Ray Reconstruction was refused, for the addon. DLSS's render sizes go first: the addon's next frame takes them
  // (anti_aliasing.hpp NgxSizesFeature), and a frame that has to ask for them has no upscaler.
  const auto answer_reconstruction_refused = [&](bool refused) {
    if (version < 25) return;
    if (refused && version >= 36
        && ((std::atomic_ref(shared->render_sizes_known).load() & (1u << twattila::dlaa_bridge::RENDER_SIZES_DLSS)) == 0
            || shared->render_sizes_output_width != shared->output_width || shared->render_sizes_output_height != shared->output_height)) {
      const auto sizes = dlss_render_sizes(shared->output_width, shared->output_height);
      answer_render_sizes(twattila::dlaa_bridge::RENDER_SIZES_DLSS, shared->output_width, shared->output_height, sizes,
                          SUCCEEDED(device->GetDeviceRemovedReason()));
    }
    shared->rr_refused = (refused ? 1u : 0u);
  };
  // RENODX_TW_TEST_WARM_DELAY_MS=<ms> (a test switch, tw_helper_lifetime P4, tw_battle_start): a cold driver's long
  // warm-ahead on demand (the game's requests skipped meanwhile, READY_WARMING); unset (players): none.
  const auto test_warm_delay = [&] {
    if (std::array<wchar_t, 16> value = {};
        GetEnvironmentVariableW(L"RENODX_TW_TEST_WARM_DELAY_MS", value.data(), static_cast<DWORD>(value.size())) != 0) {
      const DWORD delay_ms = std::wcstoul(value.data(), nullptr, 10);
      LogWithTime(std::format("[TW DLAA helper] Test: the warm-ahead {} ms later (RENODX_TW_TEST_WARM_DELAY_MS).", delay_ms).c_str());
      WaitForSingleObject(game, delay_ms);
    }
  };
  // The game goes on without the helper from here on (READY_WARMING). False: not now, the next idle wake asks again (a request came first and
  // is answered first, or the GPU is not done with the last one).
  const auto hold_requests = [&] {
    // The addon's watcher knows the fence as told here, nothing is told while this thread is busy, and 30 s of that on unfinished work look
    // like a stuck GPU (dlaa_bridge.hpp Start).
    if (fence && fence->GetCompletedValue() < shared->done_value) return false;
    publish_fence();
    std::atomic_ref ready(shared->ready);
    const bool answered_before = ready.exchange(twattila::dlaa_bridge::READY_WARMING) == twattila::dlaa_bridge::READY_WARMED;
    // A request that came as this wait ended goes first (a steady one's GPU wait is queued already); made at the next idle
    // wake. An add-on that read READY_WARMED just before sends its event a moment later (dlaa_bridge.hpp Request: its trace
    // motion, a flush, its fields): waited for.
    if (WaitForSingleObject(request, (answered_before ? 100 : 0)) != WAIT_OBJECT_0) return true;
    SetEvent(request);
    ready.store(twattila::dlaa_bridge::READY_WARMED, std::memory_order_release);
    return false;
  };
  // Newer models of DLSS and Ray Reconstruction (R-2554), each asked for once, for players: not from a harness's or a capture's start, nor a
  // recorder build. On this thread, behind NVIDIA's own start of each and her word that this card and driver run it, as Streamline asks [NV: sl.dlss
  // dlssEntry.cpp:933-974, sl.dlss_d dlss_dEntry.cpp:1276]: her library is not thread safe (nvsdk_ngx.h:18; DLSS Programming Guide 5.2.4). Her
  // guide's thread of its own (2.4: a download takes its time) is this program's: the game goes on without it meanwhile (READY_WARMING).
  uint32_t models_asked = 0;  // dlaa_bridge.h WARM_DLSS, WARM_RECONSTRUCTION
  const auto ask_for_models = [&] {
#if !defined(RENODX_RECORDER)
    if (warm_whole || replayable) return;
    const uint32_t started = ((backend.Settled() && !backend.Failed()) ? twattila::dlaa_bridge::WARM_DLSS : 0u)
                             | (reconstruction->Started() ? twattila::dlaa_bridge::WARM_RECONSTRUCTION : 0u);
    const uint32_t wanted = started & ~models_asked;
    if (wanted == 0 || !hold_requests()) return;
    models_asked |= wanted;
    // Said before it: where NVIDIA's call does not come back, this is the log's last line.
    LogWithTime("[TW DLAA helper] The question for NVIDIA's newer models begins: DLSS and ray tracing wait for its end.");
    const auto asked_at = std::chrono::steady_clock::now();
    const std::string line = talesofarise::dlss::AskForNewerModels(&NVSDK_NGX_UpdateFeature, (wanted & twattila::dlaa_bridge::WARM_DLSS) != 0,
                                                                   (wanted & twattila::dlaa_bridge::WARM_RECONSTRUCTION) != 0);
    LogWithTime(std::format("[TW DLAA helper] {} In {} ms.", line, ms_since(asked_at)).c_str());
    std::atomic_ref(shared->ready).store(twattila::dlaa_bridge::READY_WARMED, std::memory_order_release);
#endif
  };
  // What the addon's settings will ask for, made while no request waits (v41, R-2647): at the helper's start, and at an idle
  // wake after a change in a menu. On this thread: NGX's API is not thread safe (DLSS Programming Guide 5.2.4). The game's
  // requests are skipped meanwhile (READY_WARMING), but not for ray tracing's programs: started here, taken by
  // finish_scene_making. Frame generation's Streamline first, as in a set with DLSS alone
  // (open_generation before the first DLSS request), its swap chain with the set (the game's window). A setting changed later
  // starts it beside ray tracing's programs: with manual hooking the devices may come before slInit, only Streamline's own hooks
  // (its swap chain, its device's queues) must come after it [NV: Streamline ProgrammingGuideManualHooking.md 3.0]; its calls that
  // are not thread safe (slInit, slSetD3DDevice: ProgrammingGuide.md 2.2) all run on this thread.
  // [OURS] Under 2 GB of commit left (log_memory's low line) nothing is made ahead, under 2 + 1.5 GB (what ray tracing's
  // rooms and pipelines take) no ray tracing: asked again at each idle wake, a request makes it meanwhile, as before. NVIDIA's
  // samples have no such case.
  uint32_t warm_serial = 0;        // Shared::warm_serial whose features were made
  uint32_t warm_without_rays = 0;  // made but for ray tracing (too little commit)
  uint32_t warm_low_said = 0;
  const auto warm_for_settings = [&] {
    if (version < 41 || replayable || helper_restarting) return;
    const uint32_t asked = std::atomic_ref(shared->warm_serial).load(std::memory_order_acquire);
    if (asked == warm_serial) return;
    const uint32_t features = shared->warm_features;
    const uint32_t output_width = shared->warm_output_width;
    const uint32_t output_height = shared->warm_output_height;
    constexpr uint64_t COMMIT = uint64_t{2} << 30;
    constexpr uint64_t COMMIT_WITH_RAYS = COMMIT + (uint64_t{3} << 29);
    const auto low_memory = [&](uint64_t needed, const char* what) {
      MEMORYSTATUSEX system = {.dwLength = sizeof(system)};
      if (!GlobalMemoryStatusEx(&system)) return false;
      // RENODX_TW_TEST_FREE_COMMIT_GB="<n>[ <seconds>]" (tests only, tw_battle_start): as if that much were left, and enough
      // <seconds> after the first look; unset (players): none.
      if (std::array<wchar_t, 16> value = {};
          GetEnvironmentVariableW(L"RENODX_TW_TEST_FREE_COMMIT_GB", value.data(), static_cast<DWORD>(value.size())) != 0) {
        static const auto first_look = std::chrono::steady_clock::now();
        wchar_t* end = nullptr;
        system.ullAvailPageFile = uint64_t{std::wcstoul(value.data(), &end, 10)} << 30;
        if (const long seconds = std::wcstol(end, nullptr, 10); seconds != 0 && ms_since(first_look) >= seconds * 1000) {
          system.ullAvailPageFile = needed;
        }
      }
      if (system.ullAvailPageFile >= needed) return false;
      if (std::exchange(warm_low_said, asked) != asked) {
        LogWithTime(std::format("[TW DLAA helper] Low memory: {:.1f} GB of commit left: {} not made ahead (tried again).",
                                static_cast<double>(system.ullAvailPageFile) / twattila::dlaa_helper::GB, what)
                        .c_str());
      }
      return true;
    };
    const bool rays_left = warm_without_rays == asked;
    if (low_memory(rays_left ? COMMIT_WITH_RAYS : COMMIT, "what the settings ask for") || !hold_requests()) return;
    test_warm_delay();
    if (!rays_left && (features & twattila::dlaa_bridge::WARM_FRAME_GENERATION) != 0 && !streamline_used
        && adapter_description.VendorId == 0x10DE) {
      wait_scene_device();
      const auto started = std::chrono::steady_clock::now();
      streamline_used = true;
      const bool made = generation->Initialize(adapter.Get(), folder, shared->fg_preset);
      LogWithTime(std::format("[TW DLAA helper] Warmed ahead (the settings): frame generation's Streamline in {} ms{}.", ms_since(started),
                              (made ? std::string() : " (" + generation->Status() + ")"))
                      .c_str());
      log_memory("frame generation's Streamline started", false);
    }
    // A removed D3D11 device is the next request's to replace.
    if (!rays_left && (features & twattila::dlaa_bridge::WARM_DLSS) != 0 && SUCCEEDED(device->GetDeviceRemovedReason())) {
      const auto started = std::chrono::steady_clock::now();
      const auto sizes = dlss_render_sizes(output_width, output_height);
      answer_render_sizes(twattila::dlaa_bridge::RENDER_SIZES_DLSS, output_width, output_height, sizes, SUCCEEDED(device->GetDeviceRemovedReason()));
      LogWithTime(std::format("[TW DLAA helper] Warmed ahead (the settings): DLSS's runtime in {} ms.", ms_since(started)).c_str());
      log_memory("DLSS's runtime started", false);
    }
    const bool warm_reconstruction = (features & twattila::dlaa_bridge::WARM_RECONSTRUCTION) != 0;
    const bool warm_rays = (features & twattila::dlaa_bridge::WARM_RAY_TRACING) != 0;
    const bool rays_wait = warm_rays && !scene_live && low_memory(COMMIT_WITH_RAYS, "ray tracing");
    const auto live = [&] {
      return (reconstruction_live ? twattila::dlaa_bridge::WARM_RECONSTRUCTION : 0u) | (scene_live ? twattila::dlaa_bridge::WARM_RAY_TRACING : 0u);
    };
    const uint32_t live_before = live();
    make_side_by_side(warm_reconstruction, warm_rays && !rays_wait, "Warmed ahead (the settings)", false);
    warm_unused |= live() & ~live_before;  // what this wake made; the rest keeps its own idle time
    if (warm_reconstruction && reconstruction->Settled() && !reconstruction->Lost()) {
      answer_render_sizes(twattila::dlaa_bridge::RENDER_SIZES_RR, output_width, output_height, reconstruction->RenderSizes(output_width, output_height), true);
    }
    if (rays_wait) {
      warm_without_rays = asked;
    } else {
      warm_serial = asked;
    }
    ask_for_models();
    std::atomic_ref(shared->ready).store(twattila::dlaa_bridge::READY_WARMED, std::memory_order_release);
  };
  const HANDLE waits[] = {request, game, scene_lost};
  // With no requests coming (DLSS turned off) the wait still wakes for release_idle, and at once for a lost scene. Without
  // its event (none made) the wait is the first two.
  const auto next_request = [&] {
    while (true) {
      const DWORD woken = WaitForMultipleObjects((scene_lost != nullptr) ? 3 : 2, waits, FALSE, 1000);
      if (woken != WAIT_TIMEOUT && woken != WAIT_OBJECT_0 + 2) return woken;
      log_removed_devices();
      restart_lost_scene();
      finish_scene_making();
      publish_fence();
      take_shot();
      if (woken == WAIT_TIMEOUT) {
        warm_for_settings();
        ask_for_models();
      }
      release_idle(std::chrono::steady_clock::now(), woken == WAIT_TIMEOUT);
      free_parked();
    }
  };
  // The first set's devices and pipelines made at the helper's start (PKG-A M01; ours: r6 H3 moved from "a set is
  // published" to "the helper starts"): the addon publishes the set in the Prepare call that starts the helper, and its
  // first request came 1.4-3.3 s after the helper's start in the PT battle starts measured, so the ~3.1 s of opens no
  // longer block it. Read without a request: only scalars Prepare writes before `++generation` (dlaa_bridge.hpp Prepare,
  // Publish's last line), `generation` read again after them (a publish that completed meanwhile is read again).
  // Looked for every 5 ms for at most 5 s, ended by the first set read (no set: the first request opens as before). Only
  // a set with DLSS's textures warms: one without (DLSS off, dlaa_bridge::Release) ends the look too, as the request
  // event is not watched here and the addon may already wait for its answer. A request meanwhile waits for the rest: the
  // remainder it would have had. A warm no request follows (a stale read, a set without one) is let go by release_idle.
  if (!replayable) {
    const auto look_until = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    std::atomic_ref published(shared->generation);
    bool set_read = false;
    bool set_has_color = false;
    bool reconstruction_asked = false;
    bool scene_asked = false;
    // An addon that says what its settings will ask for (v41) ends the look: made below.
    while (!set_read && !told() && std::chrono::steady_clock::now() < look_until) {
      if (const uint32_t looked = published.load(std::memory_order_acquire); looked != 0) {
        set_has_color = shared->color != 0;
        reconstruction_asked = reconstruction_wanted();
        scene_asked = scene_wanted();
        // The reads above stay before `generation`'s second load (a seqlock's reader).
        std::atomic_thread_fence(std::memory_order_acquire);
        set_read = published.load(std::memory_order_relaxed) == looked;
      }
      if (!set_read && WaitForSingleObject(game, 5) != WAIT_TIMEOUT) break;
    }
    if (set_read && set_has_color) {
      test_warm_delay();
      make_side_by_side(reconstruction_asked, scene_asked, "Warmed ahead (the helper's start)", false);
    }
    warm_for_settings();
    ask_for_models();
  }
  // The game's requests from here on (dlaa_bridge.h READY_WARMED: a cold driver's warm-ahead had turned DLSS and ray
  // tracing off for good).
  std::atomic_ref(shared->ready).store(twattila::dlaa_bridge::READY_WARMED, std::memory_order_release);
  auto refused_tried = std::chrono::steady_clock::now();
  uint32_t exit_code = twattila::dlaa_bridge::HELPER_EXIT_DONE;
  DWORD woken = WAIT_OBJECT_0;
  while ((woken = next_request()) == WAIT_OBJECT_0) {
    if (helper_restarting) {
      end_for_fresh_helper("frame generation's");
    }
#if defined(RENODX_RRG)
    if (ray_regeneration_stuck && restartable) {
      end_for_fresh_helper("Ray Regeneration's");
    }
#endif
    log_removed_devices();
    last_request = std::chrono::steady_clock::now();
    // The first request ends the hold of what was made ahead, and its idle time starts here (it may be minutes old).
    if (std::exchange(warm_unused, 0u) != 0) {
      rr_used = last_request;
      rt_used = last_request;
    }
    // A GPU reset removed the D3D11 device every request waits and signals on: a new one, this set's fence opened again on
    // it (its handles stay open: set_handles; the textures with the next DLSS request). None: the helper ends, which the
    // addon's watcher reports (else every request would pass unanswered for good).
    if (FAILED(device->GetDeviceRemovedReason())) {
      backend.Reset();
      super_resolution_ran = false;
      super_resolution_opened = false;
      color.Reset();
      depth.Reset();
      motion_xy.Close();
      motion.Reset();
      output.Reset();
      exposure.Reset();
      fence.Reset();
      context4.Reset();
      device5.Reset();
      device1.Reset();
      context.Reset();
      device.Reset();
      if (const HRESULT made = make_device(); FAILED(made)) {
        LogWithTime(std::format("[TW DLAA helper] A GPU reset removed its D3D11 device and no new one could be made (0x{:08X}): the helper ends.",
                                static_cast<uint32_t>(made))
                        .c_str());
        exit_code = twattila::dlaa_bridge::HELPER_EXIT_D3D11_LOST;
        break;
      }
      ReShadeLogMessage(nullptr, 0, "[TW DLAA helper] A GPU reset removed its D3D11 device: a new one.");
      if (version >= 36) shared->render_sizes_known = 0;
      if (shared->generation == opened_generation && shared->color != 0) {
        if (const HRESULT opened = device5->OpenSharedFence(reinterpret_cast<HANDLE>(shared->fence), IID_PPV_ARGS(fence.GetAddressOf()));
            FAILED(opened)) {
          fence.Reset();
          LogWithTime(std::format("[TW DLAA helper] The set's fence could not be opened on the new D3D11 device (0x{:08X}).", static_cast<uint32_t>(opened))
                          .c_str());
        }
      }
    }
    // Taken back by the addon: the player chose something else that asks for a feature.
    if (version >= 30 && backend.Unavailable() == twattila::dlaa_bridge::DLSS_REFUSED_FEATURE && shared->dlss_refused == 0) {
      backend.AskAgain();
    }
    // The stalled scene's work is done, or its device removed since (held, it would refuse the new devices below).
    const bool scene_resumes = stalled_scene && stalled_scene->Idle();
    if (scene_resumes) {
      stalled_scene.reset();
    }
    free_parked();
    // A GPU reset removed one's device: it goes at once, whatever the set (no new device can be made while it is held:
    // MakeOwnDevice), a new one on this set (a new set usually follows: the shared fence reads all ones, dlaa_bridge::Prepare).
    if (reconstruction->Lost()) {
      // Streamline stops with it: its restart here could call into a freed sl.common (fg_d3d12.hpp), a fresh helper
      // instead, at once (no request answered with Ray Reconstruction marked open on a new, unopened object).
      if (restartable && streamline_used) {
        end_for_fresh_helper("Ray Reconstruction's");
      }
      ReShadeLogMessage(nullptr, 0, "[TW DLAA helper] A GPU reset removed Ray Reconstruction's device: a new one.");
      const bool same_set = shared->generation == opened_generation;
      const bool restart_streamline = streamline_used && generation_open && generation_backend == twattila::dlaa_bridge::FG_BACKEND_DLSS && same_set;
      reconstruction = std::make_unique<twattila::dlaa_helper::RayReconstruction12>();
      if (version >= 36) shared->render_sizes_known = 0;
      if (streamline_used) {
        stop_streamline();
      }
      if (restart_streamline) {
        open_generation();
      }
      if (reconstruction_open && same_set) {
        open_reconstruction();
      }
    }
    if (upscaler->Lost()) {
      ReShadeLogMessage(nullptr, 0, "[TW DLAA helper] A GPU reset removed FSR's / XeSS's device: a new one.");
      new_upscaler();
      upscaler_tried = false;
    }
    const bool new_set = shared->generation != opened_generation;
    // A new set's opens and closes wait for the worker (a failed request's flag read then too: restart_lost_scene).
    if (new_set) {
      rt_drain();
    }
    restart_lost_scene();
    finish_scene_making();
    // A new set's first request: its time to the answer (its opens' lines come first), what the addon's first wait for a
    // set allows 20 s for. Said after the answer, so the line costs the game nothing.
    const bool log_first_answer = new_set && shared->color != 0 && !replayable;
    if (new_set) {
      // The addon's new textures and fence, opened; the last set's handles closed, this set's kept (set_handles).
      for (const HANDLE handle : set_handles) CloseHandle(handle);
      set_handles.clear();
      const auto keep = [&](std::initializer_list<uint64_t> handles) {
        for (const uint64_t handle : handles) {
          if (handle != 0) set_handles.push_back(reinterpret_cast<HANDLE>(handle));
        }
      };
      keep({shared->color, shared->depth, shared->motion, shared->output, shared->fence});
      if (version >= 3) keep({shared->diffuse_albedo, shared->specular_albedo, shared->normals, shared->roughness});
      if (version >= 4) keep({shared->rt_vertices, shared->rt_positions, shared->rt_sun, shared->rt_visibility, shared->rt_ambient});
      if (version >= 5) keep({shared->fg_frame, shared->fg_hudless});
      if (version >= 7) keep({shared->rt_light, shared->rt_bounce});
      if (version >= 8) keep({shared->rt_reflection, shared->rt_specular});
      if (version >= 9) keep({shared->rt_light_mask});
      if (version >= 11) keep({shared->rt_fog});
      if (version >= 17) keep({shared->rr_hit_distance});
      if (version >= 25) keep({shared->rr_extra[0], shared->rr_extra[1], shared->rr_extra[2]});
      if (version >= 18) keep({shared->rt_fog_lights});
      if (version >= 19) keep({shared->rt_tint});
      if (version >= 32) keep({shared->rt_light_surface, shared->rt_di_light[0], shared->rt_di_light[1]});
      if (version >= 36) keep({shared->dlss_exposure_texture, shared->fg_motion});
      if (version >= 37) keep({shared->rt_environment});
      if (version >= 43) keep({shared->rt_geo_normal});
      if (version >= 67) keep({shared->rt_sun_share, shared->rt_sun_share_tint});
      if (version >= 68) keep({shared->rt_smoke_map, shared->rt_smoke_views});
      if (version >= 69) {
        keep({shared->fsr_masks[0], shared->fsr_masks[1]});
        shared->fsr_inputs = 0;  // FSR's own answer with its next request, if it is this set's upscaler
      }
      if (version >= 71) keep({shared->fg_haze});
      if (version >= twattila::dlaa_bridge::FG_HUD_ALPHA_VERSION) keep({shared->fg_hud_alpha});
      if (version >= 81) keep({shared->rr_diffuse_albedo});
      if (version >= 72) keep({shared->rt_late_depth, shared->rt_late_surface, shared->rt_late_visibility, shared->rt_late_tint});
      if (version >= twattila::dlaa_bridge::RT_BODIES_VERSION) keep({shared->rt_bodies_texture});
      if (version >= twattila::dlaa_bridge::RT_VOLUME_VERSION) {
        keep({shared->rt_volume_light[0], shared->rt_volume_light[1], shared->rt_volume_age[0], shared->rt_volume_age[1]});
      }
      if (version >= twattila::dlaa_bridge::RT_SMOKE_TORCHES_VERSION) {
        keep({shared->rt_volume_all[0], shared->rt_volume_all[1], shared->rt_volume_torches[0], shared->rt_volume_torches[1]});
      }
      if (version >= 76) keep({shared->specular_f0});
      if (version >= twattila::dlaa_bridge::RT_WATER_LOBE_VERSION) keep({shared->rt_water_lobe});
      if (version >= twattila::dlaa_bridge::RT_PLACES_VERSION) keep({shared->rt_places[0], shared->rt_places[1]});
      if (version >= twattila::dlaa_bridge::RT_FOG_MARCH_VERSION) keep({shared->rt_fog_march});
      if (version >= twattila::dlaa_bridge::RT_LATE_BOUNCE_VERSION) keep({shared->rt_late_material, shared->rt_late_drawn, shared->rt_late_bounce});
      if (version >= twattila::dlaa_bridge::RT_LATE_REFLECTION_VERSION) keep({shared->rt_late_reflection});
      if (version >= twattila::dlaa_bridge::RT_LATE_TORCHES_VERSION) keep({shared->rt_late_torches});
      if (version >= twattila::dlaa_bridge::RT_SEE_THROUGH_VERSION) keep({shared->rt_see_through, shared->rt_see_through_alpha, shared->rt_see_through_depth});
      ++test_sets;
      if (test_set_leak != 0 && test_sets % test_set_leak == 0) {
        test_kept_depths.push_back(depth);
      }
      color.Reset();
      depth.Reset();
      motion_xy.Close();
      motion.Reset();
      output.Reset();
      exposure.Reset();
      fence.Reset();
      super_resolution_opened = false;
      upscaler->Close();
      upscaler_tried = false;
      const bool upscaler_stood = std::exchange(upscaler_open, false);
      reconstruction_open = false;
      // R-648: an upscaler this set cannot run (FSR / XeSS in DLSS's set, Ray Reconstruction without its guides or in FSR's
      // set) is idle now, let go after this answer as after IDLE_RELEASE: a switch held the one before's memory 10 s beside
      // the new one's (FSR's ~0.5 GB, Ray Reconstruction's device). A set's own requests keep the 10 s (Ray Reconstruction
      // is asked or not per request).
      // An empty set that another one follows lets nothing go but its textures (Shared::set_exchange).
      const bool exchanged = version >= twattila::dlaa_bridge::SET_EXCHANGE_VERSION && shared->color == 0 && shared->set_exchange != 0;
      upscaler_exchanged = (shared->color == 0 ? (exchanged && upscaler_stood) : (upscaler_exchanged && other_upscaler()));
      if (!other_upscaler() && !exchanged) {
        upscale_used = {};
        // Its context goes before DLSS's or Ray Reconstruction's feature is made, as theirs go before its own [NV: Donut
        // src/render/DLSS-DX12.cpp:110-119: the one before first, whichever kind]. One still being made: after an answer, once made (release_idle).
        if (upscaler_live && !upscaler->Making()) {
          logged_release("[TW DLAA helper] FSR / XeSS not asked by this set (another upscaler took over): their memory released", new_upscaler);
          upscaler_live = false;
        }
      }
      if (!reconstruction_wanted() && !exchanged) {
        rr_used = {};
      }
      const bool opens_reconstruction = reconstruction_wanted() && !reconstruction_idle;
      const bool opens_scene = scene_wanted() && !scene_idle;
      make_side_by_side(opens_reconstruction, opens_scene, "Opened side by side (a new set)", true);
      if (opens_reconstruction) {
        open_reconstruction();
      } else {
        reconstruction->Close();
      }
      scene_open = false;
      if (opens_scene) {
        open_scene();
        if (!scene_open) strncpy_s(shared->rt_status, scene_status().c_str(), _TRUNCATE);
      } else {
        scene->Close();
        if (scene_too_old() && version >= 4 && shared->rt_positions != 0) {
          strncpy_s(shared->rt_status, scene_status().c_str(), _TRUNCATE);
          LogWithTime(std::format("[TW ray tracing] {} (it sends version {}, this helper takes {} and newer).", scene_status(), version,
                                  twattila::dlaa_bridge::MASKS_VERSION).c_str());
        }
      }
      generation_open = false;
      generation_waits = false;
      if (version >= 5 && shared->fg_frame != 0) {
        open_generation();
      } else {
        generation->Close();
        proxy_generation->Close();
      }
      opened_generation = shared->generation;
      if (shared->color == 0) {
        // Another anti-aliasing took over (dlaa_bridge::Release): no request follows, so DLSS's feature goes now and the
        // flush lets D3D11 destroy what the closed textures held.
        if (exchanged) {
          release_super_resolution("DLSS stays, its textures let go: another set follows", false);
        } else {
          release_super_resolution("DLSS let go: another anti-aliasing (an empty set)", true);
          set_status("DLSS off");
        }
      } else if (FAILED(device5->OpenSharedFence(reinterpret_cast<HANDLE>(shared->fence), IID_PPV_ARGS(fence.GetAddressOf())))) {
        set_status("DLAA helper: the shared textures could not be opened");
        fence.Reset();
      }
    }
    if (scene_resumes) {
      if (!scene_open && scene_wanted() && !scene_idle) {
        open_scene();
      }
      // What the addon captured meanwhile reached no scene: again.
      publish_room(false);
      if (version >= 15) ++shared->rt_device;
      if (!scene_off()) {
        ReShadeLogMessage(nullptr, 0, "[TW ray tracing] Started again: the GPU finished its last requests.");
      }
    }
    publish_fence();
    // A GPU reset removed frame generation's device: a new one on this set (until then requests pass without it).
    if (generation_open && generation_lost()) open_generation();
    if (generation_waits && !generation_before_lives()) open_generation();
    const auto now = std::chrono::steady_clock::now();
    // A device refused while another's removed one is held (MakeOwnDevice): asked again each second, a next set may not
    // come (until then requests pass without them). Frame generation's unless its backend gave up on this GPU or
    // driver. Ray tracing's last: its making starts once the others have their devices.
    if (now - refused_tried > std::chrono::seconds(1)) {
      refused_tried = now;
      if (other_upscaler()) {
        upscaler_tried = upscaler_tried && upscaler_open;
      } else if (shared->ray_reconstruction != 0 && !reconstruction_open && !reconstruction_idle) {
        open_reconstruction();
      }
      if (version >= 5 && shared->fg_frame != 0 && !generation_open
          && !(generation_backend == twattila::dlaa_bridge::FG_BACKEND_DLSS ? generation->Failed()
                                                                             : proxy_generation->Failed())) {
        open_generation();
      }
      // FSR's or XeSS's comes later in this request, and would wait for ray tracing's: first.
      const bool upscaler_first = other_upscaler() && !upscaler_tried && !upscaler->Settled();
      if (!replayable && scene->Refused() && scene_wanted() && !scene_idle && !scene_making.valid() && !upscaler_first) {
        scene_tried = false;
        open_scene();
      }
    }
    // Both let go after IDLE_RELEASE (a later battle, an alt-tab) and asked for again by this request (the Ray Reconstruction
    // field stays from the last DLSS request): made side by side first.
    if (shared->rt_request != 0 && scene_idle && shared->ray_reconstruction != 0 && reconstruction_idle) {
      make_side_by_side(true, true, "Opened side by side (after 10 s idle)", true);
    }
    // DLSS turned Off by a game that keeps its set: only rays asked for all that time say so. A frame asks for its rays before DLSS, so the
    // first request after a gap says nothing.
    bool dlss_left = false;
    if (shared->rt_request != 0) {
      if (!rays_without_dlss || now - rt_used > std::chrono::seconds(1)) {
        rays_without_dlss = now;
      }
      dlss_left = super_resolution_ran && now - *rays_without_dlss > IDLE_RELEASE && !settings_ask(twattila::dlaa_bridge::WARM_DLSS);
      rt_used = now;
      if (scene_idle) {
        scene_idle = false;
        open_scene();
      }
    }
    if (shared->ray_reconstruction != 0) {
      rr_used = now;
      reconstruction_live = true;
      if (reconstruction_idle) {
        reconstruction_idle = false;
        open_reconstruction();
      }
    }
    if (shared->fg_frame != 0) {
      fg_used = now;
      generation_resources = true;
      generation_memory_before.reset();
    }
    bool evaluated = false;
    bool answered = false;
    const bool asks_render_sizes = version >= 36 && shared->render_sizes_request != 0;
    // The upscaler's request when it changes (one line, never a frame's): which one, its preset by NVIDIA's number (11 K, 12 L,
    // 13 M; Ray Reconstruction's own), the sizes. A run's log then says what Auto chose.
    if (fence && shared->color != 0 && !asks_render_sizes && !(version >= 5 && shared->fg_request != 0)
        && !(version >= 4 && shared->rt_request != 0)) {
      const bool reconstructs = shared->ray_reconstruction != 0;
      if (reconstructs) {
        rr_evaluated = now;
      }
      const std::array<uint32_t, 7> asked = {(version >= 22 ? shared->upscaler : 0u), (reconstructs ? 1u : 0u),
                                             (reconstructs ? shared->ray_reconstruction_preset : shared->preset),
                                             shared->width, shared->height, shared->output_width, shared->output_height};
      if (asked != upscale_said) {
        upscale_said = asked;
        LogWithTime(std::format("[TW DLAA helper] Upscaling: {}, preset {}, {} x {} to {} x {}.",
                                (other_upscaler() ? std::format("upscaler {}", asked[0]) : std::string(reconstructs ? "Ray Reconstruction" : "DLSS")),
                                asked[2], asked[3], asked[4], asked[5], asked[6])
                        .c_str());
      }
    }
    if (fence && asks_render_sizes) {
      // NGX's render sizes for the output size [NV: DLSS Programming Guide 3.2.1 p. 10-11]: what NVIDIA's runtimes say
      // before any feature is made, Ray Reconstruction's also before it ever ran (its runtime started for the question,
      // let go after IDLE_RELEASE unless it is used).
      context4->Wait(fence.Get(), shared->value);
      const uint32_t output_width = shared->output_width;
      const uint32_t output_height = shared->output_height;
      if ((shared->render_sizes_request & (1u << twattila::dlaa_bridge::RENDER_SIZES_DLSS)) != 0) {
        const auto sizes = dlss_render_sizes(output_width, output_height);
        // A removed device's empty sizes are no answer: asked again on the new one.
        answer_render_sizes(twattila::dlaa_bridge::RENDER_SIZES_DLSS, output_width, output_height, sizes, SUCCEEDED(device->GetDeviceRemovedReason()));
      }
      if ((shared->render_sizes_request & (1u << twattila::dlaa_bridge::RENDER_SIZES_RR)) != 0) {
        if (!replayable) {
          wait_release(&reconstruction_release);
          if (!reconstruction->Settled()) {
            wait_scene_device();
          }
          reconstruction_live = true;
          reconstruction->Initialize(adapter.Get(), folder);
          rr_used = std::chrono::steady_clock::now();
        }
        // Nor are a device refused for now (MakeOwnDevice) and a removed one.
        answer_render_sizes(twattila::dlaa_bridge::RENDER_SIZES_RR, output_width, output_height, reconstruction->RenderSizes(output_width, output_height),
                            replayable || (reconstruction->Settled() && !reconstruction->Lost()));
      }
      context4->Signal(fence.Get(), shared->value + 1);
      context->Flush();
      evaluated = true;
    } else if (fence && version >= 5 && shared->fg_request != 0) {
      // Frame generation (D3D12): its copy queue waits for the addon's value and signals the next.
      const bool proxied = generation_backend != twattila::dlaa_bridge::FG_BACKEND_DLSS;
      if (generation_open) {
        evaluated = proxied ? proxy_generation->Present(shared, metres_per_unit()) : generation->Present(shared);
      } else {
        context4->Wait(fence.Get(), shared->value);
        context4->Signal(fence.Get(), shared->value + 1);
        context->Flush();
      }
      tell_generation_status();
      if (version >= 13) shared->fg_presented = generation_presented();
      // A backend gave up on this GPU or driver (a GPU reset is not that: a new device, above): Auto's next, or the addon stops asking.
      if (generation_open && !generation_lost() && (proxied ? proxy_generation->Failed() : generation->Failed())) {
        ReShadeLogMessage(nullptr, 0, generation_status());
        generation_refused[generation_backend] = true;
        open_generation();
      }
    } else if (fence && version >= 4 && shared->rt_request != 0) {
      // Ray tracing (D3D12): its queue waits for the addon's value and signals the next (v7: request 2 the Light Bounce,
      // v8: request 3 the reflections).
      // A kind that ran last time goes to the worker and is answered at once: the addon's GPU then waits for its value
      // before the addon signals the next (the fence's order kept). Otherwise it runs here, after the worker's.
      // A GPU fault or hang removed its device (ATN 2026-10-28: a freeze, then no ray tracing until the game restarted): a
      // new device, made by restart_lost_scene above, opened on the addon's new set (it makes one at once: the fence the
      // lost device shared reads all ones, dlaa_bridge::Prepare).
      // After a GPU reset the paused Experimental options stay off (the addon writes them again each request). The ranges of the
      // grass and of the units are no such option: the player's stay, 0 would put all grass into the rays.
      if (scene_losses != 0) {
        shared->rt_flags &= ~PAUSED_TRACE_FLAGS;
        if (version >= 8) shared->rt_path_flags &= ~PAUSED_PATH_FLAGS;
        if (version >= 18) shared->rt_sway_range = 0.f;
        if (version >= 32) {
          shared->rt_di_flags &= ~(twattila::dlaa_bridge::RT_DI_UNIFIED | twattila::dlaa_bridge::RT_DI_UNIFIED_EXPECTED);
          shared->rt_restir_flags &= ~(twattila::dlaa_bridge::RT_RESTIR_UNIFIED | twattila::dlaa_bridge::RT_RESTIR_PT_BOUNCE);
        }
        if (version >= twattila::dlaa_bridge::MATERIALS_VERSION) {
          shared->rt_surface_count = 0;
        }
        if (version >= twattila::dlaa_bridge::MOVING_VERSION) {
          shared->rt_moving_surface_count = 0;
        }
      }
      if (kind(*shared) == 0) {
        const twattila::dlaa_helper::AoDenoising asked = twattila::dlaa_helper::AoDenoisingOf(
            *shared, (shared->rt_scene_flags & twattila::dlaa_bridge::RT_SCENE_RAY_REGENERATION) != 0 && scene->RayRegenerationShows());
        // One not taken yet stays (a frame traced and not upscaled).
        ao_denoiser_reset = ao_denoiser_reset || (ao_denoising.has_value() && *ao_denoising != asked);
        ao_denoising = asked;
      }
#if defined(RENODX_UNIFIED_PT_MODULE)
      if (kind(*shared) == 1 && version >= 32) {
        const uint32_t asked = scene->StartPt(*shared);
#if defined(CONTROL_RESTART_EVERY_FRAME)  // tests only: the histories never last
        restir_pt = ~asked;
#endif
        if (asked != std::exchange(restir_pt, asked)) {
          restir_pt_reset = true;
        }
      }
#endif
      // Under Ray Reconstruction the add-on asks no NRD before a set's first answer (rt_core NrdAsked, add-ons from
      // ba63ef4ad on; Ryse 1e9996587); an older add-on's first RR frame makes NRD SIGMA once (released after
      // NRD_RELEASE_FRAMES).
#if !defined(CONTROL_REMOVAL_ON_WORKER)
      // RENODX_TW_TEST_REMOVAL=<n>: the device removed before the process's n-th trace runs or is queued, here, with the
      // worker idle (its earlier requests submitted, as when the trace removed it), so the next request always finds it
      // removed and starts the new scene. R-1539: removed by the trace on the worker, a late worker let the addon's next
      // Prepare miss the fence that the removal leaves at all ones; that frame's trace then reached the new scene on the
      // old set, and the new set's Open threw its histories away a frame later (two outcomes of one run).
      if (test_removal_trace != 0 && scene_open && kind(*shared) == 0 && ++test_traces == test_removal_trace) {
        rt_drain();
        scene->TestRemove();
        if ((shared->rt_flags & twattila::dlaa_bridge::RT_DETAILS) != 0) {
          LogWithTime(std::format("[TW DLAA helper] Test: the device removed at trace {}, frame {} (RENODX_TW_TEST_REMOVAL).",
                                  test_traces, shared->rt_frame)
                          .c_str());
        }
      }
#endif
      const auto note_trace = [&] {
        if (kind(*shared) != 0) return;
        traced_since_upscale = true;
        if (std::exchange(rays_starting, false) && upscaled_without_rays) {
          ao_denoiser_reset = true;
          LogWithTime("[TW DLAA helper] The first traced frame after frames without ray tracing: the upscaler's history starts again.");
        }
        upscaled_without_rays = false;
      };
      bool queued = false;
      bool pending_full = false;
      if (scene_open) {
        const std::unique_lock lock(rt_work.mutex);
        pending_full = rt_work.pending.size() >= MAX_PENDING;
        if (rt_work.ran[kind(*shared)] && !pending_full && !replayable && !serial_requests) {
          if (rt_work.spare.empty()) {
            rt_work.spare.push_back(std::make_unique<twattila::dlaa_bridge::Shared>());
          }
          auto copy = std::move(rt_work.spare.back());
          rt_work.spare.pop_back();
          std::memcpy(copy.get(), shared, twattila::dlaa_bridge::SharedBytes(version));
          const auto sets = new_sets(*shared);
          rt_work.pending.push_back({.shared = std::move(copy), .sets = {sets.begin(), sets.end()}, .lights = lights_of(*shared), .materials = materials_of(*shared)});
          queued = true;
        }
      }
      if (pending_full && !pending_full_logged) {
        pending_full_logged = true;
        LogWithTime(std::format("[TW ray tracing] {} requests waited for the worker: the next ones run on the request thread "
                                "until fewer wait (logged once).",
                                MAX_PENDING)
                        .c_str());
      }
      if (queued) {
        rt_work.changed.notify_all();
        note_trace();
        shared->evaluated = 1;
        shared->done_value = shared->value + 1;
        SetEvent(done);
        answered = true;
      } else {
        rt_drain();
        // Replayable: the scene opened no shared fence, so the addon's value is waited for here, and its next signalled
        // below once the scene's work is done (Trace and Paths wait for it then).
        if (replayable && scene_open) {
          twattila::dlaa_helper::WaitForGpu(fence.Get(), replay_wait, shared->value, 5000);
        }
        evaluated = scene_open && run(*shared, new_sets(*shared), lights_of(*shared), materials_of(*shared));
        if (evaluated) {
          note_trace();
        }
        if (scene_open) {
          const std::unique_lock lock(rt_work.mutex);
          rt_work.ran[kind(*shared)] = evaluated;
        } else {
          context4->Wait(fence.Get(), shared->value);
        }
        if (!scene_open || replayable) {
          context4->Signal(fence.Get(), shared->value + 1);
          context->Flush();
        }
        publish(*shared);
      }
    } else if (fence && other_upscaler()) {
      // FSR or XeSS (D3D12): its queue waits for the addon's value and signals the next.
      upscale_used = now;
      if (!upscaler_tried) {
        upscaler_tried = true;
        if (upscaler->Backend() != shared->upscaler) {
          new_upscaler();
        }
        if (!upscaler->Settled()) {
          wait_scene_device();
        }
        upscaler_live = true;
        upscaler_open = upscaler->Initialize(adapter.Get(), folder, shared->upscaler, (shared->rt_flags & twattila::dlaa_bridge::RT_DETAILS) != 0)
                        && upscaler->Open({shared->color, shared->depth, shared->motion, shared->output}, shared->fence,
                                          (version >= 36) ? shared->dlss_exposure_texture : 0u,
                                          (version >= 69) ? std::to_array(shared->fsr_masks) : std::array<uint64_t, twattila::dlaa_bridge::FSR_MASKS>{},
                                          std::exchange(upscaler_exchanged, false));
      }
      if (super_resolution_ran) {
        release_super_resolution("DLSS let go: FSR / XeSS took over", true);
      }
      reconstruction->ReleaseFeature();
      twattila::dlaa_helper::Request upscale = {
          .value = shared->value,
          .width = shared->width,
          .height = shared->height,
          .output_width = shared->output_width,
          .output_height = shared->output_height,
          .jitter_x = shared->jitter_x,
          .jitter_y = shared->jitter_y,
          .reset = upscale_reset(),
          .sharpness = shared->fsr_sharpness,
          .metres_per_unit = metres_per_unit(),
          .exposure = version >= 36 && shared->dlss_exposure_written != 0,
          .fsr_masks = version >= 69 && shared->fsr_masks_written != 0,
      };
      std::copy_n(shared->view_to_clip, 16, upscale.view_to_clip.begin());
      evaluated = upscaler_open && upscaler->Evaluate(upscale);
      if (!upscaler_open) {
        context4->Wait(fence.Get(), shared->value);
        context4->Signal(fence.Get(), shared->value + 1);
        context->Flush();
      }
      set_status(upscaler->Status().c_str());
      if (version >= 69) shared->fsr_inputs = upscaler->FsrInputs();
    } else if (fence && reconstruction_open && shared->ray_reconstruction != 0 && !reconstruction->Refuses(reconstruction_key())) {
      // Ray Reconstruction (D3D12): its queue waits for the addon's value and signals the next.
      twattila::dlaa_helper::Request reconstruct = {
          .value = shared->value,
          .width = shared->width,
          .height = shared->height,
          .output_width = shared->output_width,
          .output_height = shared->output_height,
          .jitter_x = shared->jitter_x,
          .jitter_y = shared->jitter_y,
          .reset = upscale_reset(),
          .preset = shared->ray_reconstruction_preset,
          .hit_distance = version >= 17 && shared->rr_hit_distance_written != 0,
          .extra_inputs = (version >= 25) ? shared->rr_extra_written : 0u,
          .mirrors = &scene->Mirrors(),
          .paths_frame = shared->rt_frame,
      };
      if (version >= twattila::dlaa_bridge::RR_LAST_GUIDES_VERSION) {
        reconstruct.last_guides = shared->rr_last_guides;
        std::ranges::copy(shared->rr_last_camera, reconstruct.last_camera.begin());
      }
      std::copy_n(shared->world_to_view, 16, reconstruct.world_to_view.begin());
      std::copy_n(shared->view_to_clip, 16, reconstruct.view_to_clip.begin());
      if (super_resolution_ran) {
        release_super_resolution("DLSS let go: Ray Reconstruction took over", true);
      }
      evaluated = reconstruction->Evaluate(reconstruct);
      set_status(reconstruction->Status().c_str());
      answer_reconstruction_refused(reconstruction->Refuses(reconstruction_key()));
    } else if (fence) {
      rays_without_dlss.reset();
      reconstruction->ReleaseFeature();
      const auto open = [&](uint64_t handle, ComPtr<ID3D11Texture2D>* texture) {
        return SUCCEEDED(device1->OpenSharedResource1(reinterpret_cast<HANDLE>(handle), IID_PPV_ARGS(texture->GetAddressOf())));
      };
      if (!std::exchange(super_resolution_opened, true)) {
        if (!(open(shared->color, &color) && open(shared->depth, &depth) && open(shared->motion, &motion) && open(shared->output, &output))) {
          output.Reset();
        }
        motion_xy.Open(device1.Get(), motion.Get());
        if (version >= 36 && shared->dlss_exposure_texture != 0) {
          open(shared->dlss_exposure_texture, &exposure);
        }
      }
      const bool exposure_written = exposure && shared->dlss_exposure_written != 0;
      // src: DLSS Programming Guide (31 March 2026) 3.9, p. 25: the renderer's exposure as a 1x1 texture, "Only
      // supported by Presets J and K"; 3.10, p. 27: that parameter "is the preferred method", AutoExposure its
      // stand-in. So the addon's exposure (its texture, else its value; 0: none), AutoExposure only without one.
      const int create_flags = NVSDK_NGX_DLSS_Feature_Flags_IsHDR | NVSDK_NGX_DLSS_Feature_Flags_MVLowRes
                               | ((exposure_written || shared->dlss_exposure > 0.f) ? 0 : NVSDK_NGX_DLSS_Feature_Flags_AutoExposure);
      super_resolution_ran = true;
      // Asked for Ray Reconstruction that did not start or was refused this size, preset or evaluation: DLSS instead, and
      // the addon told (its rays then denoise without RR), the reason in front of DLSS's status.
      answer_reconstruction_refused(shared->ray_reconstruction != 0);
      std::string refusal;
      if (shared->ray_reconstruction != 0) refusal = reconstruction->Status(reconstruction_key()) + "; ";
      if (!backend.Settled()) {
        wait_scene_device();
      }
      context4->Wait(fence.Get(), shared->value);
      if (output) {
        // After the wait (the add-on's motion written): the copy's render rect (motion_xy.hpp), then DLSS.
        const bool motion_direct = twattila::dlaa_helper::internal::MotionDirect();
        ID3D11Texture2D* motion_vectors = (motion_direct ? motion.Get() : motion_xy.Record(context.Get(), shared->width, shared->height));
        const uint64_t features_released = backend.FeaturesReleased();
        evaluated = backend.Evaluate(context.Get(), {
                                                        .color = color.Get(),
                                                        .depth = depth.Get(),
                                                        .motion_vectors = motion_vectors,
                                                        .motion_four_channels = motion_direct,
                                                        .output = output.Get(),
                                                        .width = shared->width,
                                                        .height = shared->height,
                                                        .jitter_x = shared->jitter_x,
                                                        .jitter_y = shared->jitter_y,
                                                        .exposure = shared->dlss_exposure,
                                                        .exposure_texture = (exposure_written ? exposure.Get() : nullptr),
                                                        .reset = upscale_reset(),
                                                        .output_width = shared->output_width,
                                                        .output_height = shared->output_height,
                                                        .mode = (shared->output_width > shared->width
                                                                     ? talesofarise::dlss::Mode::DLSS_CUSTOM
                                                                     : talesofarise::dlss::Mode::DLAA),
                                                        .preset = shared->preset,
                                                        .create_flags = create_flags,
                                                    });
        // Another mode, preset or create flags made it again; another input size alone keeps it.
        if (evaluated && backend.FeaturesReleased() != features_released) {
          LogWithTime("[TW DLAA helper] DLSS let go: its feature made again, the one before first.");
        }
        // It cannot run, on a live device: the addon runs FSR instead. DLSS that can't start (its DLL missing) under a Ray Reconstruction
        // that was refused this size, preset or evaluation alone: another one can have Ray Reconstruction, so not for the session.
        if (version >= 30) {
          uint32_t refused = SUCCEEDED(device->GetDeviceRemovedReason()) ? backend.Unavailable() : 0u;
          if (refused == twattila::dlaa_bridge::DLSS_REFUSED_START && shared->ray_reconstruction != 0 && !reconstruction->Failed()) {
            refused = twattila::dlaa_bridge::DLSS_REFUSED_FEATURE;
          }
          shared->dlss_refused = refused;
        }
        set_status((refusal + backend.Status()).c_str());
      } else {
        set_status((refusal + "DLAA helper: the shared textures could not be opened").c_str());
      }
      context4->Signal(fence.Get(), shared->value + 1);
      context->Flush();
    }
    if (!answered) {
      shared->evaluated = (evaluated ? 1 : 0);
      // The fence value it signalled (none without a fence).
      shared->done_value = (fence ? shared->value + 1 : shared->value);
      SetEvent(done);
    }
    if (log_first_answer) {
      LogWithTime(std::format("[TW DLAA helper] A new set's first request answered in {} ms.", ms_since(last_request)).c_str());
      log_memory("the set's first request answered", false);
    }
    // After the answer: what this request uses is not idle (its kind's time set above), and what goes holds up no answer
    // but the next request's (R-118: Ray Reconstruction's release held the answer to the DLSS request that found it idle).
    if (dlss_left) {
      release_super_resolution("DLSS let go: off for 10 s while the rays go on", true);
    }
    take_shot();
    release_idle(last_request, false);
    // [OURS] What this request set restarts now; a run longer than LONG_RUN is no idle time for the others (R-1858; a
    // cleared one stays). After release_idle: its check measures only to the request's start, so the run counts only
    // for later checks. Not a longer IDLE_RELEASE: it holds memory longer and a long inline run still outlasts it.
    const auto handled_at = std::chrono::steady_clock::now();
    const auto request_run = handled_at - last_request;
    for (auto* used : used_times) {
      if (*used >= last_request) {
        *used = handled_at;
      } else if (request_run > LONG_RUN && *used != std::chrono::steady_clock::time_point{}) {
        *used += request_run;
      }
    }
  }
  // WAIT_OBJECT_0 + 1: the game ended. WAIT_OBJECT_0: left above with its line.
  if (woken != WAIT_OBJECT_0 && woken != WAIT_OBJECT_0 + 1) {
    LogWithTime(std::format("[TW DLAA helper] The request wait failed (0x{:X}, error {}): the helper ends.", woken, GetLastError()).c_str());
    exit_code = twattila::dlaa_bridge::HELPER_EXIT_REQUEST_WAIT;
  }
  {
    const std::unique_lock lock(rt_work.mutex);
    rt_work.stop = true;
  }
  rt_work.changed.notify_all();
  rt_worker.join();
#if defined(RENODX_RRG)
  // Not with the card lost: the game may have gone with it, in AMD's first frames, before a request here could tell.
  if (ray_regeneration != nullptr && exit_code == twattila::dlaa_bridge::HELPER_EXIT_DONE && !(scene && scene->Removed())) {
    ray_regeneration->EndsOrdinarily();
  }
#endif
  wait_release(&scene_release);
  wait_release(&reconstruction_release);
  // The game and its window are gone: nothing to wait for on FSR's or XeSS's swap chain, nor for a parked one's making.
  proxy_generation.release();
  for (auto& parked : parked_upscalers) {
    parked.release();
  }
  for (auto& parked : parked_generations) {
    parked.release();
  }
  // Their work can only finish with the game's GPU, which is gone: no wait for it.
  stalled_scene.release();
  // The active owners too (R-864): FSR's / XeSS's, Ray Reconstruction's and the scene's destructors wait on their own
  // fences (upscale_d3d12.hpp, rr_d3d12.hpp, rt_d3d12.hpp), which only the game's GPU could move, and Streamline's objects
  // go with them; the process's end frees what they hold. DLSS's backend drops its objects without NGX calls (Abandon).
  upscaler.release();
  reconstruction.release();
  generation.release();
  if (scene) {
    scene->FlushProfile();
    if (const std::string reports = scene->TakeReports(); !reports.empty()) ReShadeLogMessage(nullptr, 0, reports.c_str());
  }
  scene.release();
  making_scene.release();
  backend.Abandon();
  // Ray tracing's programs still being made: the process ends without them. The future's own end would hold it until the last one
  // is made (20 s on a cold driver, minutes on 4 cores), and the addon's watcher, which frees the game's GPU once it sees the exit
  // [NV: RTX Remix a437ee8 dxvk_state_cache.cpp:400-424 ends its compiler threads after the program in hand].
  // Nor for a frame generation that still ends beside: its thread would be stopped inside AMD's or Intel's code.
  if (scene_making.valid() || generations_ending->load(std::memory_order_acquire) != 0) {
    TerminateProcess(GetCurrentProcess(), exit_code);
  }
  return static_cast<int>(exit_code);
}
