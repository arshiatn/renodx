// NVIDIA's fast geometry shader on the player's PC (twattila/fast_geometry_shader.hpp, R-2397): the support query, the check of all 44 shaders, the mark on
// disk, through the add-on's own calls (Step, Ask, Find, NoteSoldierFrame, NoteDeviceLoss, Uninstall, OnDestroyDevice) on the graphics card.
// The bars, written before the code (brief 5):
//   mark      plain C++, no device, made states. `testing` on file at a start: locked, the reason names the key; a new driver or the key: tried again; a
//             clean end: tried again; a lost device while drawing: `bad all`, written on the thread that saw it, also after `good`; not drawing: the file
//             untouched, and no clean end afterwards; 5 good and a sixth `testing`: only the sixth locked; half a file, one that can't be written: refused;
//             every flush of a try on another thread than the frame's. The key lifts one lock: left in the ini it lifts no second one, until a start
//             without it. A file another program holds at the start: asked again, not refused.
//   first     (its own run, before all others) one shader alone, the debug layer on: 0 errors.
//   check     B-44: 44 of 44 answered right; the same 44 the game's eight vertex shaders make; the mark on the disk before the driver is given the first
//             shader; none made on the frame's thread (a single-threaded device: all of them); 0 `testing` after it. B-FORM: the log line names form, function, shaders, driver. A pattern made later is checked alone before it is answered; one behind a foreign
//             vertex shader never is.
//   holes     a pixel that was never drawn: the round's pictures once more, right then: all 44; again a hole: ours, `bad all`. The targets are cleared a frame
//             before the pictures. What the whole vertex shader hands on, one value changed: ours, `bad all`.
//   wrong     B-44: the 44th's number read one too high (in the pixel shader): ours for all, `bad all`, also at the next start.
//   support   the query says no: 0 shaders made, 0 draws, 1 line. NVIDIA's function missing: the same, and the name is ours.
//   order     B-MARK on the device: `testing` on file: 0 made, 1 line with the key's name; unloaded without the device's end: tried again; `testing` on
//             file and a first device made and dropped before any present: `testing` still there, 0 made; a soldier's shader is on the disk before it is
//             answered, no flush on the drawing thread.
//   proven    the mark by hash: `good` for 5 and `testing` for a sixth: the sixth never made; 600 soldier frames: `good` for the shaders drawn in
//             them alone, not for one first drawn in the last of them; after it a loss 2 frames after a draw: `bad all`; 10 frames after the last: nothing written, no `open` at the unload.
//   device    B-DEVICE: dropped and made again: asked, made, checked again. RENODX_TW_DEVICE_LOST set: no second try.
//   host      soldier_host.hpp, as the add-on calls it (brief 6, "the mark, wired"): the game's first device made and dropped before any present
//             leaves the file as it is; the add-on's unload with the device alive leaves nothing under `testing`; a device's loss as
//             device_loss.hpp tells it, once, reaches the mark.
//   vendor    RENODX_TW_FAKE_VENDOR=0x1002: 0 NVAPI calls, 0 files.
//   bindings  what the game had bound is bound after every step (all stages, targets, blend, depth, raster, viewport).
//   time      (its own run) at most 2 ms of processor time in any one frame, and at most 2 ms by the clock (the median of three runs: another program can take
//             the processor for a moment). NVAPI's own start (once a process, whoever asks first: Reflex, the UAV overlap) is printed apart. Three runs with
//             shaders the driver has in its cache, three with ones it has never seen (read patterns and a check shader of their own each run): a player's first
//             start on a driver. A single-threaded device, where the frame's thread has to make them: processor time judged, the clock printed.
// Device losses are pretended by the call, never made. A geometry shader IsFastGeometryShader refuses is never drawn.
// tests.exe <twattila folder> <the game's shader dump> <part> [a planted fault (run.ps1 $Faults), which the part must catch]
#include <windows.h>
#include <d3d11.h>
#include <d3d11_1.h>
#include <d3d11sdklayers.h>
#include <d3dcompiler.h>
#include <intrin.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <mutex>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "../tw_device.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "Attila fast geometry shader test";
// Printed by PrintLog, not as they come: unbuffered into run.ps1's file one line takes 12 to 45 ms, and it comes in the middle of a timed step.
static std::vector<std::string> log_lines;
static size_t log_printed = 0;
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { log_lines.emplace_back(message); }
static void PrintLog() {
  for (; log_printed < log_lines.size(); ++log_printed) std::printf("log: %s\n", log_lines[log_printed].c_str());
}

// The planted fault this run carries (the faults' exe asks for it at each changed line).
static std::string planted;
static bool Fault(std::string_view name) { return planted == name; }

// Every flush the header asks for: its thread, and how many are done. It takes 30 ms, so that a draw which does not wait for it comes first.
static std::vector<DWORD> flush_threads;
static std::mutex flush_mutex;
static BOOL RecordedFlush(HANDLE file) {
  Sleep(30);
  const BOOL flushed = FlushFileBuffers(file);
  const std::scoped_lock lock(flush_mutex);
  flush_threads.push_back(GetCurrentThreadId());
  return flushed;
}
#define FlushFileBuffers RecordedFlush
#include "src/games/twattila/fast_geometry_shader.hpp"
#undef FlushFileBuffers
#include "src/games/twattila/soldier_host.hpp"

#include "../tw_particle_history/mock_reshade.hpp"

// ReShade.ini's [Attila] SoldierNumber, empty: not there. No other key is set.
static std::string soldier_number;
extern "C" __declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char* key, char* value, size_t* size) {
  if (soldier_number.empty() || std::string_view(key) != "SoldierNumber" || *size <= soldier_number.size()) return false;
  std::memcpy(value, soldier_number.c_str(), soldier_number.size() + 1);
  *size = soldier_number.size();
  return true;
}
static std::vector<void*> destroy_listeners;
extern "C" __declspec(dllexport) void ReShadeRegisterEvent(reshade::addon_event event, void* listener) {
  if (event == reshade::addon_event::destroy_device) destroy_listeners.push_back(listener);
}
extern "C" __declspec(dllexport) void ReShadeUnregisterEvent(reshade::addon_event event, void* listener) {
  if (event == reshade::addon_event::destroy_device) std::erase(destroy_listeners, listener);
}

using Microsoft::WRL::ComPtr;
namespace fgs = twattila::fast_geometry_shader;
namespace dxbc = twattila::dxbc;
namespace bridge = twattila::dlaa_bridge;
using fgs::internal::Mark;

static int failures = 0;
static void Row(bool good, const std::string& what) {
  std::printf("%s  %s\n", good ? "PASS" : "FAIL", what.c_str());
  failures += good ? 0 : 1;
}
static void Require(bool good, const char* what) {
  if (!good) throw std::runtime_error(what);
}

static std::string twattila_folder;
static std::string dump_folder;
static std::vector<uint8_t> check_vertex_bytes;
static std::vector<uint8_t> check_pixel_bytes;
static std::vector<uint8_t> check_parts_bytes;
constexpr uint64_t PICTURE_TRIANGLES = 1024;  // of the self-check

static std::vector<uint8_t> ReadBytes(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  Require(file.good(), ("no file " + path).c_str());
  return {std::istreambuf_iterator<char>(file), {}};
}
static std::string MarkText() {
  std::ifstream file(fgs::internal::MarkPath(), std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}
static std::string MarkLine(std::string_view state) {
  const std::string text = MarkText();
  const size_t at = text.find("\r\n" + std::string(state));
  return at == std::string::npos ? "(none)" : text.substr(at + 2, text.find("\r\n", at + 2) - at - 2);
}
static bool OnFile(std::string_view state, uint64_t hash) { return MarkLine(state).find(std::format("{:016X}", hash)) != std::string::npos; }
static void DeleteMark() {
  DeleteFileW(fgs::internal::MarkPath().c_str());
  RemoveDirectoryW((fgs::internal::MarkPath() + L".new").c_str());
}
static size_t LinesWith(std::string_view text) {
  return static_cast<size_t>(std::ranges::count_if(log_lines, [&](const std::string& line) { return line.find(text) != std::string::npos; }));
}

// A check shader, its depth `depth` (0.5 in the file: another one is a shader the driver has never seen).
static std::vector<uint8_t> CompileCheck(const char* file, const char* target, const std::string& depth) {
  const std::vector<uint8_t> bytes = ReadBytes(twattila_folder + "\\" + file);
  std::string source(bytes.begin(), bytes.end());
  if (const size_t at = source.find(" 0.5, 1.0)"); at != std::string::npos) {
    source.replace(at + 1, 3, depth);
  }
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> error;
  D3DCompile(source.data(), source.size(), (twattila_folder + "\\" + file).c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(), error.GetAddressOf());
  Require(code != nullptr, (error ? static_cast<const char*>(error->GetBufferPointer()) : file));
  const auto* const compiled = static_cast<const uint8_t*>(code->GetBufferPointer());
  return {compiled, compiled + code->GetBufferSize()};
}

// ------------------------------------------------------------------------------------------------------------------------- the mark, in plain C++

// The end of a process that crashes: the worker's write under way is on the disk, nothing else is.
static void Crash(std::unique_ptr<Mark>* mark) {
  if ((*mark)->worker != nullptr) {
    WaitForThreadpoolWorkCallbacks((*mark)->worker, FALSE);
    CloseThreadpoolWork((*mark)->worker);
  }
  mark->reset();
}
static void WaitSaved(const Mark& mark, uint64_t version) {
  for (int wait = 0; mark.saved_version.load() < version && !mark.unwritable.load(); ++wait) {
    Require(wait < 2000, "the mark's worker did not write");
    Sleep(1);
  }
}

static void MarkPart() {
  const fgs::internal::Card card = {.vendor = 0x10DE, .device = 0x2B85, .driver = "32.0.15.9579"};
  const fgs::internal::Card new_driver = {.vendor = 0x10DE, .device = 0x2B85, .driver = "32.0.16.0001"};
  const std::vector<uint64_t> two = {0x1111, 0xFFFFFFFFFFFFFFFF};
  const std::vector<uint64_t> five = {1, 2, 3, 4, 5};
  const auto start = [&](const fgs::internal::Card& on, bool lift, std::string* reason) {
    auto mark = std::make_unique<Mark>();
    *reason = fgs::internal::BeginMark(mark.get(), on, lift).value_or("(held)");
    return mark;
  };
  std::string reason;

  DeleteMark();
  auto mark = start(card, false, &reason);
  Row(reason.empty() && MarkText().empty(), "no file: tried, nothing written by the start");
  flush_threads.clear();
  WaitSaved(*mark, fgs::internal::TryShaders(mark.get(), two));
  Row(OnFile("testing", two[0]) && OnFile("testing", two[1]), "tried: both hashes under testing, flushed");
  Row(flush_threads.size() == 1 && flush_threads[0] != GetCurrentThreadId(), "the flush was the worker's, not the frame thread's");

  Crash(&mark);
  mark = start(card, false, &reason);
  Row(reason.find("SoldierNumber=nvidia") != std::string::npos && mark->record.bad_all, "after a crash: locked, the reason names the key: " + reason);
  Crash(&mark);
  mark = start(new_driver, false, &reason);
  Row(reason.empty() && mark->record.bad.empty(), "after a crash, a new driver: tried again");
  Crash(&mark);
  mark = start(card, true, &reason);
  Row(reason.empty() && mark->record.bad.empty() && !mark->record.bad_all, "after a crash, the key by hand: tried again");

  // It crashes once more, and the key still stands in the ini.
  WaitSaved(*mark, fgs::internal::TryShaders(mark.get(), two));
  Crash(&mark);
  mark = start(card, true, &reason);
  Row(reason.find("tried it again once") != std::string::npos && mark->record.bad_all, "a second crash, the key left in: locked: " + reason);
  Crash(&mark);
  mark = start(card, false, &reason);
  const bool locked_without = !reason.empty();
  WaitSaved(*mark, mark->version);
  Row(locked_without && MarkLine("lifted") == "lifted no" && MarkLine("bad") == "bad all", std::format("a start without the key: still locked, and the key may lift again ({}, {}, unwritable {})", MarkLine("lifted"), MarkLine("bad"), mark->unwritable.load()));
  Crash(&mark);
  mark = start(card, false, &reason);
  Row(reason.find("the game ended while it was tried") != std::string::npos && mark->record.bad_all, "the next one without it reads that file: " + reason);
  Crash(&mark);
  mark = start(card, true, &reason);
  Row(reason.empty() && mark->record.lifted, "the key set anew: tried again");

  WaitSaved(*mark, fgs::internal::TryShaders(mark.get(), two));
  fgs::internal::EndMark(mark.get(), true);
  Row(MarkLine("testing") == "testing", "a clean end: nothing under testing");
  const HANDLE scanner = CreateFileW(fgs::internal::MarkPath().c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
  mark = start(card, false, &reason);
  Row(reason == "(held)", "another program holds the file at the start: to be asked again");
  CloseHandle(scanner);
  mark = start(card, false, &reason);
  Row(reason.empty(), "after a clean end: tried again");

  // The worker had no time to write: the end writes nothing of it, and nothing locks.
  fgs::internal::TryShaders(mark.get(), two);
  fgs::internal::EndMark(mark.get(), true);
  mark = start(card, false, &reason);
  Row(reason.empty() && MarkLine("testing") == "testing", "an end right behind a try: nothing under testing");

  WaitSaved(*mark, fgs::internal::TryShaders(mark.get(), two));
  flush_threads.clear();
  fgs::internal::LoseDevice(mark.get(), true);
  Row(MarkLine("bad") == "bad all" && flush_threads.size() == 1 && flush_threads[0] == GetCurrentThreadId(), "a loss while drawing: bad all, flushed by the thread that saw it");
  fgs::internal::EndMark(mark.get(), true);
  Row(MarkLine("bad") == "bad all", "the end after it: still bad all");
  Row(!fgs::internal::BeginMark(mark.get(), card, true)->empty(), "the same process again: no second try, not even with the key");
  Crash(&mark);
  mark = start(card, false, &reason);
  Row(!reason.empty(), "the next start: locked");
  Crash(&mark);

  DeleteMark();
  mark = start(card, false, &reason);
  WaitSaved(*mark, fgs::internal::TryShaders(mark.get(), two));
  std::string before = MarkText();
  fgs::internal::LoseDevice(mark.get(), false);
  fgs::internal::EndMark(mark.get(), true);
  Row(MarkText() == before && OnFile("testing", two[0]), "a loss long after the last draw: nothing written, nor by the end: testing stays");

  DeleteMark();
  mark = start(card, false, &reason);
  WaitSaved(*mark, fgs::internal::TryShaders(mark.get(), five));
  fgs::internal::SettleShaders(mark.get(), five, true);
  const uint64_t sixth = 6;
  WaitSaved(*mark, fgs::internal::TryShaders(mark.get(), {&sixth, 1}));
  Row(OnFile("good", 5) && OnFile("testing", 6) && !OnFile("testing", 5), "five proven, a sixth tried: each under its own state");
  Crash(&mark);
  mark = start(card, false, &reason);
  Row(reason.empty() && mark->record.bad == std::vector<uint64_t>{6} && mark->record.good == five, "a crash with the sixth: the sixth locked, the five go on");
  before = MarkText();
  fgs::internal::EndMark(mark.get(), true);
  Row(MarkText() == before, "a process that never tried a shader writes nothing at its end");
  mark = start(card, false, &reason);
  const uint64_t seventh = 7;
  WaitSaved(*mark, fgs::internal::TryShaders(mark.get(), {&seventh, 1}));
  Row(OnFile("bad", 6) && OnFile("testing", 7) && OnFile("good", 1), "a seventh tried: the sixth now stands under bad");
  fgs::internal::LoseDevice(mark.get(), true);
  Row(MarkLine("bad") == "bad all" && MarkLine("good") == "good", "a loss while drawing after good: bad all");
  Crash(&mark);

  DeleteMark();
  mark = start(card, false, &reason);
  WaitSaved(*mark, fgs::internal::TryShaders(mark.get(), two));
  fgs::internal::EndMark(mark.get(), true);
  const std::string whole = MarkText();
  int accepted = 0;
  for (size_t size = 0; size < whole.size(); ++size) {
    std::ofstream(fgs::internal::MarkPath(), std::ios::binary).write(whole.data(), static_cast<std::streamsize>(size));
    accepted += start(card, false, &reason)->record.bad.empty() && reason.empty() ? 1 : 0;
  }
  Row(accepted == 0, std::format("{} shortened files: {} accepted", whole.size(), accepted));
  mark = start(card, true, &reason);
  Row(reason.empty(), "half a file and the key: tried again");

  DeleteMark();
  WaitSaved(*mark, fgs::internal::TryShaders(mark.get(), two));
  const HANDLE held = CreateFileW(fgs::internal::MarkPath().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  const uint64_t held_version = fgs::internal::TryShaders(mark.get(), {&sixth, 1});
  Sleep(80);
  const bool waited = mark->saved_version.load() < held_version && !mark->unwritable.load();
  CloseHandle(held);
  WaitSaved(*mark, held_version);
  Row(waited && OnFile("testing", sixth), "another program holds the file for a moment: written once it lets go");
  Crash(&mark);

  DeleteMark();
  mark = start(card, true, &reason);
  CreateDirectoryW((fgs::internal::MarkPath() + L".new").c_str(), nullptr);
  WaitSaved(*mark, fgs::internal::TryShaders(mark.get(), two));
  Row(mark->unwritable.load() && mark->saved_version.load() == 0, "a file that can't be written: said, never counted as written");
  Crash(&mark);
  DeleteMark();
}

// ------------------------------------------------------------------------------------------------------------------------------------- the device

struct Game {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  ComPtr<ID3D11Query> statistics;
  uint64_t primitives = 0;  // drawn by the add-on's steps
  uint64_t last_primitives = 0;
  bool count = true;  // the triangles, by a query
  double worst_ms = 0;
  double worst_wall_ms = 0;
  size_t unmarked_draws = 0;  // steps that drew before the mark named every unproven shader
};

struct Calls {
  int lookups = 0;
  int queries = 0;
  int made = 0;
  int unmarked = 0;         // made before the mark on the disk named the shader
  int on_frame_thread = 0;  // made there
};
static Calls calls;
static const DWORD frame_thread = GetCurrentThreadId();
static bool pretend_no = false;
static bool pretend_missing = false;
static bool pretend_all = false;  // stand-ins only: nothing real is called
static void* real_query = nullptr;
static void* real_create = nullptr;

static int __cdecl CountedQuery(IUnknown* device, uint32_t code, bool* supported) {
  ++calls.queries;
  if (pretend_no) {
    *supported = false;
    return 0;
  }
  return reinterpret_cast<int(__cdecl*)(IUnknown*, uint32_t, bool*)>(real_query)(device, code, supported);
}
static int __cdecl CountedCreate(ID3D11Device* device, const void* code, SIZE_T size, ID3D11ClassLinkage* linkage, const void* description, ID3D11GeometryShader** shader) {
  ++calls.made;
  const uint64_t hash = fgs::internal::Hash({static_cast<const uint8_t*>(code), size});
  calls.unmarked += (OnFile("testing", hash) || OnFile("good", hash) ? 0 : 1);
  calls.on_frame_thread += (GetCurrentThreadId() == frame_thread ? 1 : 0);
  return reinterpret_cast<int(__cdecl*)(ID3D11Device*, const void*, SIZE_T, ID3D11ClassLinkage*, const void*, ID3D11GeometryShader**)>(real_create)(device, code, size, linkage, description, shader);
}
static void* CountedFunction(uint32_t id) {
  ++calls.lookups;
  if (pretend_all) return nullptr;
  if (id == 0x5F68DA40) {
    real_query = twattila::nvapi::Function(id);
    return reinterpret_cast<void*>(&CountedQuery);
  }
  if (pretend_missing) return nullptr;
  real_create = twattila::nvapi::Function(id);
  return reinterpret_cast<void*>(&CountedCreate);
}

static Game MakeGame(bool debug = false, bool single_threaded = false) {
  Game game;
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
  const auto adapter = tw_test::Adapter();
  Require(adapter != nullptr, "no graphics card");
  // 64-bit Attila's has no flags; the 32-bit games' are single-threaded.
  const HRESULT made = D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, (single_threaded ? D3D11_CREATE_DEVICE_SINGLETHREADED : 0) | (debug ? D3D11_CREATE_DEVICE_DEBUG : 0), &level, 1,
                                         D3D11_SDK_VERSION, game.device.GetAddressOf(), nullptr, game.context.GetAddressOf());
  Require(SUCCEEDED(made), "no device");
  constexpr D3D11_QUERY_DESC STATISTICS = {.Query = D3D11_QUERY_PIPELINE_STATISTICS};
  Require(SUCCEEDED(game.device->CreateQuery(&STATISTICS, game.statistics.GetAddressOf())), "no statistics");
  bridge::ReadGpuVendor(game.device.Get());
  return game;
}

// One of the game's frames: the add-on's step, what it drew, the frame thread's processor time.
static void Present(Game* game) {
  static const double CYCLES_A_MS = [] {
    LARGE_INTEGER frequency = {}, begin = {}, now = {};
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&begin);
    const uint64_t cycles = __rdtsc();
    do QueryPerformanceCounter(&now);
    while (now.QuadPart - begin.QuadPart < frequency.QuadPart / 50);
    return static_cast<double>(__rdtsc() - cycles) * static_cast<double>(frequency.QuadPart) / (static_cast<double>(now.QuadPart - begin.QuadPart) * 1000.0);
  }();
  const std::string testing = MarkLine("testing");
  const std::string proven = MarkLine("good");
  const auto phase = fgs::internal::state.phase;
  if (game->count) game->context->Begin(game->statistics.Get());
  ULONG64 begin = 0, end = 0;
  LARGE_INTEGER frequency = {}, wall_begin = {}, wall_end = {};
  QueryPerformanceFrequency(&frequency);
  QueryPerformanceCounter(&wall_begin);
  QueryThreadCycleTime(GetCurrentThread(), &begin);
  fgs::Step(game->device.Get(), game->context.Get());
  QueryThreadCycleTime(GetCurrentThread(), &end);
  QueryPerformanceCounter(&wall_end);
  const double step_ms = static_cast<double>(end - begin) / CYCLES_A_MS;
  const double step_wall_ms = static_cast<double>(wall_end.QuadPart - wall_begin.QuadPart) * 1000.0 / static_cast<double>(frequency.QuadPart);
  game->worst_ms = std::max(game->worst_ms, step_ms);
  game->worst_wall_ms = std::max(game->worst_wall_ms, step_wall_ms);
  PrintLog();
  if (!game->count) {
    if (step_ms > 1.0) {
      std::printf("time: a step that began in phase %d took %.3f ms of processor time, %.3f ms by the clock\n", static_cast<int>(phase), step_ms, step_wall_ms);
    }
    game->context->Flush();
    Sleep(5);
    Require(game->device->GetDeviceRemovedReason() == S_OK, "DEVICE LOST for real");
    return;
  }
  game->context->End(game->statistics.Get());
  D3D11_QUERY_DATA_PIPELINE_STATISTICS statistics = {};
  HRESULT got = S_FALSE;
  for (const uint64_t start = GetTickCount64(); got == S_FALSE && GetTickCount64() - start < 5000;) {
    got = game->context->GetData(game->statistics.Get(), &statistics, sizeof(statistics), 0);
    if (got == S_FALSE) SwitchToThread();
  }
  if (got != S_OK || game->device->GetDeviceRemovedReason() != S_OK) {
    std::printf("DEVICE LOST for real (0x%08lX): the run stops here\n", static_cast<unsigned long>(game->device->GetDeviceRemovedReason()));
    std::exit(3);
  }
  game->last_primitives = statistics.IAPrimitives;
  game->primitives += statistics.IAPrimitives;
  if (statistics.IAPrimitives != 0) {
    for (const auto& pattern : fgs::internal::state.patterns) {
      if (pattern.shader && testing.find(std::format("{:016X}", pattern.hash)) == std::string::npos && proven.find(std::format("{:016X}", pattern.hash)) == std::string::npos) {
        ++game->unmarked_draws;
        break;
      }
    }
  }
}
static void Presents(Game* game, int frames) {
  for (int count = 0; count < frames; ++count) Present(game);
}
// Until the check has its word (at most 5 s).
static void Settle(Game* game) {
  using fgs::internal::Phase;
  const uint64_t start = GetTickCount64();
  for (int count = 0; count < 1000; ++count) {
    Present(game);
    const Phase phase = fgs::internal::state.phase;
    if (phase == Phase::RESTING) {
      Present(game);  // the shaders asked for meanwhile get their places
      std::printf("time: %zu shaders checked after %d presents, %llu ms by the clock\n", fgs::internal::state.checked, count + 1, GetTickCount64() - start);
      return;
    }
    if (phase == Phase::STOPPED) return;
    if (phase == Phase::BYTES || phase == Phase::MARKING || phase == Phase::MAKING) Sleep(4);
  }
  Require(false, "the self-check never ended");
}

// This process as a new one that has just started (its mark dropped as by a crash, unless it was unloaded before).
static void NewProcess() {
  Mark& mark = fgs::internal::mark;
  if (mark.worker != nullptr) {
    WaitForThreadpoolWorkCallbacks(mark.worker, FALSE);
    CloseThreadpoolWork(mark.worker);
  }
  std::destroy_at(&mark);
  std::construct_at(&mark);
  fgs::internal::state = {};
  fgs::internal::asked.patterns.clear();
  fgs::internal::frame = 0;
  fgs::internal::last_draw_frame = 0;
  fgs::lift_mark = false;
  bridge::gpu_vendor = 0;
  SetEnvironmentVariableA("RENODX_TW_FAKE_VENDOR", nullptr);
  SetEnvironmentVariableW(twattila::device_loss::DEVICE_LOST_MARK, nullptr);
  calls = {};
  pretend_no = pretend_missing = pretend_all = false;
  PrintLog();
  log_lines.clear();
  log_printed = 0;
  flush_threads.clear();
}

static size_t FlushesHere() { return static_cast<size_t>(std::ranges::count(flush_threads, GetCurrentThreadId())); }

// The game's eight soldier vertex shaders, as the draw has them behind a pixel shader that reads `parts`.
constexpr std::array<const char*, 8> SOLDIERS = {"5F9CD405", "0ECFE74C", "DAC80ECC", "C2AA8FDA", "A691CFF4", "372628AB", "EA1AEB0E", "31B66A15"};
static std::vector<uint8_t> SoldierShader(size_t soldier, uint64_t parts) {
  static std::array<std::vector<uint8_t>, SOLDIERS.size()> game_bytes;
  if (game_bytes[soldier].empty()) {
    const std::string path = dump_folder + "\\0x" + SOLDIERS[soldier] + ".vs_4_";
    game_bytes[soldier] = ReadBytes(path + (std::ifstream(path + "0.cso").good() ? "0.cso" : "1.cso"));
  }
  dxbc::PartMasks read = {};
  for (uint32_t reg = 1; reg < 12; ++reg) read[reg] = static_cast<uint8_t>((parts >> (4 * (11 - reg))) & 0xF);
  return dxbc::AddDrawNumbers(dxbc::TrimOutputs(game_bytes[soldier], read), false);
}
static std::vector<uint64_t> KnownHashes() {
  std::vector<uint64_t> hashes;
  for (const uint64_t parts : fgs::internal::KNOWN_PARTS) {
    hashes.push_back(fgs::internal::Hash(dxbc::FastGeometryShader(SoldierShader(0, parts), fgs::FORM)));
  }
  return hashes;
}
static void AskAll() {
  for (const uint64_t parts : fgs::internal::KNOWN_PARTS) fgs::Ask(SoldierShader(0, parts));
}
// Find by a shader's hash, for one asked before.
static ID3D11GeometryShader* FindHash(uint64_t hash) {
  const auto& asked = fgs::internal::asked.patterns;
  const auto pattern = std::ranges::find(asked, hash, &fgs::internal::Pattern::hash);
  return pattern == asked.end() ? nullptr : fgs::Find(static_cast<uint32_t>(pattern - asked.begin()) + 1);
}
static void WriteMarkFile(const std::vector<uint64_t>& good, const std::vector<uint64_t>& testing, const std::vector<uint64_t>& bad) {
  // As a process that ended there wrote it: this card's, through the header's own writer.
  Mark mark;
  const auto adapter = tw_test::Adapter();
  DXGI_ADAPTER_DESC description = {};
  LARGE_INTEGER driver = {};
  Require(SUCCEEDED(adapter->GetDesc(&description)) && SUCCEEDED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &driver)), "no driver version");
  const auto word = [&](int shift) { return static_cast<uint32_t>(static_cast<uint64_t>(driver.QuadPart) >> shift) & 0xFFFFu; };
  mark.card = {.vendor = description.VendorId, .device = description.DeviceId, .driver = std::format("{}.{}.{}.{}", word(48), word(32), word(16), word(0))};
  mark.record = {.good = good, .testing = testing, .bad = bad};
  mark.version = 1;
  fgs::internal::WriteMark(&mark);
  Require(!mark.unwritable.load(), "the test's mark could not be written");
}

static void PrintDebugMessages(ID3D11Device* device, int* errors) {
  ComPtr<ID3D11InfoQueue> queue;
  if (FAILED(device->QueryInterface(IID_PPV_ARGS(queue.GetAddressOf())))) {
    *errors = -1;
    return;
  }
  for (UINT64 index = 0; index < queue->GetNumStoredMessages(); ++index) {
    SIZE_T size = 0;
    queue->GetMessage(index, nullptr, &size);
    std::vector<char> bytes(size);
    auto* const message = reinterpret_cast<D3D11_MESSAGE*>(bytes.data());
    if (FAILED(queue->GetMessage(index, message, &size)) || message->Severity > D3D11_MESSAGE_SEVERITY_WARNING) continue;
    std::printf("debug layer, severity %d: %s\n", static_cast<int>(message->Severity), message->pDescription);
    // The check's own target and the depth's are not bound, on purpose: what is written there is dropped.
    if (message->ID == D3D11_MESSAGE_ID_DEVICE_DRAW_RENDERTARGETVIEW_NOT_SET) continue;
    ++*errors;
  }
}

static void FirstPart() {
  const std::vector<uint64_t> hashes = KnownHashes();
  NewProcess();
  DeleteMark();
  WriteMarkFile({hashes.back()}, {}, std::vector<uint64_t>(hashes.begin(), hashes.end() - 1));
  Game game = MakeGame(true);
  Settle(&game);
  int errors = 0;
  PrintDebugMessages(game.device.Get(), &errors);
  Row(calls.made == 1 && fgs::internal::state.checked == 1 && game.primitives == 4 * PICTURE_TRIANGLES, std::format("one shader alone, the debug layer on: made {}, right {}, triangles {}: {}", calls.made, fgs::internal::state.checked, game.primitives, fgs::Name()));
  Row(errors == 0, std::format("the debug layer: {} errors and other warnings", errors));
  AskAll();
  Presents(&game, 2);
  const auto gone = std::ranges::count_if(std::views::iota(1u, 45u), [](uint32_t pattern) { return fgs::Gone(pattern); });
  Row(gone == 43 && !fgs::Gone(44) && !fgs::Gone(45), std::format("{} of 44 are gone for good: the 43 the file locks", gone));
  fgs::Uninstall();
}

static void CheckPart() {
  const std::vector<uint64_t> hashes = KnownHashes();
  NewProcess();
  DeleteMark();
  Game game = MakeGame();
  Settle(&game);
  const auto& state = fgs::internal::state;
  Row(state.checked == 44 && calls.made == 44 && calls.queries == 1, std::format("B-44: {} of 44 right, {} made, {} support queries", state.checked, calls.made, calls.queries));
  Row(game.primitives == 47 * PICTURE_TRIANGLES, std::format("{} triangles drawn (47 pictures of 1,024)", game.primitives));
  Row(calls.unmarked == 0 && game.unmarked_draws == 0 && FlushesHere() == 0,
      std::format("the mark: {} shaders made and {} steps drawn before it was on the disk, {} flushes on the drawing thread", calls.unmarked, game.unmarked_draws, FlushesHere()));
  Row(calls.on_frame_thread == 0, std::format("{} shaders made on the frame's thread", calls.on_frame_thread));
  {
    const Calls free_threaded = calls;
    NewProcess();
    DeleteMark();
    Game single = MakeGame(false, true);
    Settle(&single);
    Row(state.checked == 44 && calls.on_frame_thread == 44 && calls.unmarked == 0, std::format("a single-threaded device: {} right, {} made on the frame's thread, {} before the mark", state.checked, calls.on_frame_thread, calls.unmarked));
    fgs::Uninstall();
    NewProcess();
    DeleteMark();
    game = MakeGame();
    Settle(&game);
    calls = free_threaded;
  }
  size_t other = 0;
  for (size_t soldier = 0; soldier < SOLDIERS.size(); ++soldier) {
    for (size_t index = 0; index < hashes.size(); ++index) {
      const uint32_t asked = fgs::Ask(SoldierShader(soldier, fgs::internal::KNOWN_PARTS[index]));
      other += asked == 0 || fgs::internal::asked.patterns[asked - 1].hash != state.patterns[index].hash || hashes[index] != state.patterns[index].hash ? 1 : 0;
    }
  }
  Row(other == 0, std::format("the game's 8 vertex shaders x 44 patterns: {} of 352 make another geometry shader than the checked one", other));
  const std::string name = fgs::Name();
  std::printf("form: %s\n", name.c_str());
  Row(name.find(fgs::FUNCTION_NAME) != std::string::npos && name.find("form 1") != std::string::npos && name.find("44 shaders") != std::string::npos && name.find(state.card.driver) != std::string::npos
          && LinesWith(name) == 1,
      "B-FORM: the log's one line names form, function, shaders, driver");
  WaitSaved(fgs::internal::mark, fgs::internal::mark.version);
  Row(MarkLine("testing") == "testing" && MarkLine("good") == "good" && MarkLine("bad") == "bad", "the check is over: nothing under testing, nothing proven yet");
  Presents(&game, 5);
  Row(calls.made == 44, "patterns known already get no second check");

  // A mod's pixel shader reads other parts; a mod's vertex shader hands on other ones.
  const uint32_t later = fgs::Ask(SoldierShader(2, 0x10203040507));
  constexpr std::string_view FOREIGN = "void main(uint v : SV_VertexID, uint i : SV_InstanceID, out float4 p : SV_Position, out float2 c : COLOR0) { p = float4(v, i, v * i, 1); c = p.xy; }";
  ComPtr<ID3DBlob> foreign_code;
  Require(SUCCEEDED(D3DCompile(FOREIGN.data(), FOREIGN.size(), nullptr, nullptr, nullptr, "main", "vs_4_0", 0, 0, foreign_code.GetAddressOf(), nullptr)), "the foreign shader did not compile");
  const uint32_t foreign = fgs::Ask(dxbc::AddDrawNumbers({static_cast<const uint8_t*>(foreign_code->GetBufferPointer()), foreign_code->GetBufferSize()}, false));
  Row(later != 0 && foreign != 0 && fgs::Find(later) == nullptr && FindHash(hashes[7]) == nullptr, "a pattern made later: not answered before its check");
  const uint64_t before = game.primitives;
  Presents(&game, 2);
  Settle(&game);
  Presents(&game, 2);
  Row(calls.made == 45 && state.checked == 45 && game.primitives - before == 2 * PICTURE_TRIANGLES, std::format("it is checked alone: {} made in all, {} triangles", calls.made, game.primitives - before));
  fgs::Find(later);
  WaitSaved(fgs::internal::mark, fgs::internal::mark.version);
  Row(fgs::Find(later) != nullptr && fgs::Find(foreign) == nullptr, "then it is answered; the one behind a foreign vertex shader never is");
  fgs::Uninstall();
}

static void WrongPart() {
  NewProcess();
  DeleteMark();
  Game game = MakeGame();
  AskAll();
  auto& state = fgs::internal::state;
  for (int count = 0; count < 1000 && state.phase < fgs::internal::Phase::MARKING; ++count) {
    Present(&game);
    Sleep(1);
  }
  Require(state.phase == fgs::internal::Phase::MARKING && state.check.number_pixel_shader, "the check's objects were not made");
  // The number's pixel shader with one more for records from slice 44 on: uge r0.x, v12.x, l(352); iadd r0.x, v13.x, -r0.x; utof o6.y, r0.x.
  constexpr uint32_t OP_UGE = 80;
  constexpr uint32_t NEGATED = 0x41;
  namespace di = dxbc::internal;
  const std::vector<uint8_t> right = dxbc::AddDrawNumbersToPixel(check_pixel_bytes, dxbc::NumberSource::REGISTER);
  di::OpenShader shader;
  Require(di::Open(right, di::PIXEL_PROGRAM, &shader) && shader.temps_at == 0, "the check's pixel shader is not as this test knows it");
  std::vector<uint32_t>& tokens = shader.program.tokens;
  size_t number_at = shader.first_instruction + 5;
  Require((tokens[number_at] & 0x7FF) == dxbc::OP_UTOF && tokens[number_at + 4] == dxbc::NUMBER_REGISTER, "no utof of the triangle's number");
  tokens[number_at + 3] = di::ComponentOperand(di::OPERAND_TEMP, 0);
  tokens[number_at + 4] = 0;
  const std::array<uint32_t, 17> one_more = {
      dxbc::OP_DCL_TEMPS | (2u << 24), 1,
      OP_UGE | (7u << 24), di::MaskedOperand(di::OPERAND_TEMP, 1), 0, di::ComponentOperand(di::OPERAND_INPUT, 0), dxbc::RECORD_REGISTER, dxbc::IMMEDIATE_SCALAR, 44 * 8,
      dxbc::OP_IADD | (8u << 24), di::MaskedOperand(di::OPERAND_TEMP, 1), 0, di::ComponentOperand(di::OPERAND_INPUT, 0), dxbc::NUMBER_REGISTER, di::ComponentOperand(di::OPERAND_TEMP, 0) | (1u << 31), NEGATED, 0};
  tokens.insert(tokens.begin() + static_cast<std::ptrdiff_t>(shader.first_instruction), one_more.begin(), one_more.end());
  tokens[1] = static_cast<uint32_t>(tokens.size());
  const std::vector<uint8_t> wrong = di::ReplaceChunks(right, shader.program, shader.input_chunk, shader.output_chunk, shader.inputs, shader.outputs);
  state.check.number_pixel_shader.Reset();
  Require(SUCCEEDED(game.device->CreatePixelShader(wrong.data(), wrong.size(), nullptr, state.check.number_pixel_shader.GetAddressOf())), "the wrong pixel shader could not be made");
  Settle(&game);
  Row(state.phase == fgs::internal::Phase::STOPPED && state.stopped_by.find("shader 44 of 44") != std::string::npos, "B-44: the 44th alone one too high: " + fgs::Name());
  Row(std::ranges::none_of(state.patterns, [](const auto& pattern) { return FindHash(pattern.hash) != nullptr; }), "our number for all 44");
  WaitSaved(fgs::internal::mark, fgs::internal::mark.version);
  Row(MarkLine("bad") == "bad all", "bad all on the disk");
  fgs::Uninstall();
  NewProcess();
  game = MakeGame();
  Settle(&game);
  Row(calls.made == 0 && game.primitives == 0, "the next start: 0 made, 0 drawn");
  fgs::Uninstall();
}

static void HolesPart() {
  using fgs::internal::Phase;
  auto& state = fgs::internal::state;
  // Plays the check; `plant` changes what the card wrote, in each round's pictures behind their copy.
  const auto play = [&](Game* game, const std::function<void(int)>& plant) {
    int rounds = 0;
    Phase before = Phase::BEGINNING;
    for (int count = 0; count < 2000 && state.phase != Phase::RESTING && state.phase != Phase::STOPPED; ++count) {
      Present(game);
      if (state.phase == Phase::WAITING && before != Phase::WAITING) plant(rounds++);
      before = state.phase;
      if (state.phase < Phase::CLEARING) Sleep(4);
    }
    return rounds;
  };
  const auto plant_tile = [](Game* game, ID3D11Texture2D* texture, UINT slice, UINT floats, UINT size, float value) {
    const std::vector<float> tile(size_t{size} * size * floats, value);
    const D3D11_TEXTURE2D_DESC desc = {.Width = size, .Height = size, .MipLevels = 1, .ArraySize = 1, .Format = (floats == 4 ? DXGI_FORMAT_R32G32B32A32_FLOAT : DXGI_FORMAT_R32G32_FLOAT),
                                       .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = tile.data(), .SysMemPitch = size * floats * 4};
    ComPtr<ID3D11Texture2D> planted;
    Require(SUCCEEDED(game->device->CreateTexture2D(&desc, &data, planted.GetAddressOf())), "the hole could not be made");
    game->context->CopySubresourceRegion(texture, slice, 16, 32, 0, planted.Get(), 0, nullptr);
  };
  struct {
    const char* what;
    bool parts;
    UINT slice;
    int rounds;  // with the hole
    bool passes;
  } const holes[] = {{"a hole in one shader's picture", false, 3, 1, true}, {"a hole in the reference", false, 0, 1, true}, {"a hole in the handed-on parts", true, 4, 1, true},
                     {"a hole in one shader's picture, both times", false, 3, 2, false}, {"a hole in the handed-on parts, both times", true, 4, 2, false}};
  for (const auto& hole : holes) {
    NewProcess();
    DeleteMark();
    Game game = MakeGame();
    const int rounds = play(&game, [&](int round) {
      if (round < hole.rounds) plant_tile(&game, (hole.parts ? state.check.parts_readback : state.check.readback).Get(), hole.slice, hole.parts ? 4 : 2, 16, -1.f);
    });
    WaitSaved(fgs::internal::mark, fgs::internal::mark.version);
    Row(rounds == 2 && LinesWith("drawn once more") == 1 && (hole.passes ? state.checked == 44 : (state.phase == Phase::STOPPED && MarkLine("bad") == "bad all")),
        std::format("{}: {} rounds, {}", hole.what, rounds, fgs::Name()));
    fgs::Uninstall();
  }
  NewProcess();
  DeleteMark();
  Game game = MakeGame();
  play(&game, [&](int) { plant_tile(&game, state.check.parts_readback.Get(), 5, 4, 1, 7.f); });
  WaitSaved(fgs::internal::mark, fgs::internal::mark.version);
  Row(state.phase == Phase::STOPPED && state.stopped_by.find("hands on") != std::string::npos && MarkLine("bad") == "bad all", "one handed-on value changed: " + fgs::Name());
  fgs::Uninstall();

  // The targets as they are before the first picture.
  NewProcess();
  DeleteMark();
  game = MakeGame();
  for (int count = 0; count < 2000 && state.phase != Phase::DRAWING; ++count) {
    Present(&game);
    if (state.phase < Phase::CLEARING) Sleep(4);
  }
  size_t cleared = 0;
  game.context->CopyResource(state.check.readback.Get(), state.check.target.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Require(SUCCEEDED(game.context->Map(state.check.readback.Get(), 7, D3D11_MAP_READ, 0, &mapped)), "the targets could not be read");
  for (size_t row = 0; row < 64; ++row) {
    const auto* const floats = reinterpret_cast<const float*>(static_cast<const uint8_t*>(mapped.pData) + (row * mapped.RowPitch));
    cleared += static_cast<size_t>(std::count(floats, floats + 128, -1.f));
  }
  game.context->Unmap(state.check.readback.Get(), 7);
  Row(state.next == 0 && cleared == 64 * 128, std::format("the frame before the first picture: {} of 8,192 values cleared", cleared));
  fgs::Uninstall();
}

static void SupportPart() {
  NewProcess();
  DeleteMark();
  pretend_no = true;
  Game game = MakeGame();
  Settle(&game);
  Presents(&game, 3);
  Row(calls.queries == 1 && calls.made == 0 && game.primitives == 0 && log_lines.size() >= 1 && LinesWith("triangle numbers") == 1 && MarkText().empty(),
      std::format("the query says no: {} made, {} triangles, {} lines, no file: {}", calls.made, game.primitives, LinesWith("triangle numbers"), fgs::Name()));
  fgs::Uninstall();
}

static void FormPart() {
  NewProcess();
  DeleteMark();
  pretend_missing = true;
  Game game = MakeGame();
  Settle(&game);
  Row(calls.made == 0 && fgs::Name().starts_with("SV_PrimitiveID") && fgs::Gone(1) && fgs::Name().find("NVAPI") != std::string::npos, "B-FORM: NVIDIA's function missing: " + fgs::Name());
  fgs::Uninstall();
  NewProcess();
  const std::vector<uint64_t> hashes = KnownHashes();
  WriteMarkFile(hashes, {}, {});
  AskAll();
  game = MakeGame();
  Settle(&game);
  Row(FindHash(hashes[0]) != nullptr && !fgs::Gone(1) && fgs::Name().find(fgs::FUNCTION_NAME) != std::string::npos, "all proven: answered without a mark: " + fgs::Name());
  Row(OnFile("good", hashes[43]) && flush_threads.size() == 1, "and nothing written (the one flush is this test's)");
  fgs::Refuse("the live check: three bad frames");
  Row(FindHash(hashes[0]) == nullptr && fgs::Gone(1) && fgs::Name() == "SV_PrimitiveID (the live check: three bad frames)" && LinesWith("three bad frames") == 1, "a refusal: " + fgs::Name());
  fgs::Uninstall();
  Row(MarkLine("bad") == "bad all", "and bad all on the disk, at the unload right behind it at the latest");
}

static void OrderPart() {
  const std::vector<uint64_t> hashes = KnownHashes();
  NewProcess();
  DeleteMark();
  WriteMarkFile({}, {hashes[0], hashes[1]}, {});
  {
    Game game = MakeGame();
    Settle(&game);
    Row(calls.made == 0 && game.primitives == 0 && LinesWith("SoldierNumber=nvidia") == 1, std::format("testing on file: {} made, {} triangles, {} line with the key", calls.made, game.primitives, LinesWith("SoldierNumber=nvidia")));
    fgs::Uninstall();
  }
  NewProcess();
  fgs::lift_mark = true;
  {
    Game game = MakeGame();
    Settle(&game);
    Row(fgs::internal::state.checked == 44, "the key by hand: tried again, 44 right");
    // The first soldiers: on the disk before the shader is answered.
    WaitSaved(fgs::internal::mark, fgs::internal::mark.version);
    const uint32_t pattern = fgs::Ask(SoldierShader(0, fgs::internal::KNOWN_PARTS[3]));
    bool early = fgs::Find(pattern) != nullptr;
    bool marked = false;
    for (int count = 0; count < 200 && !marked; ++count) {
      Present(&game);
      marked = fgs::Find(pattern) != nullptr;
      early = early || (marked && !OnFile("testing", hashes[3]));
      fgs::NoteSoldierFrame();
      Sleep(1);
    }
    Row(!early && marked, "a soldier's first draw: its shader is on the disk before it is answered");
    Row(FlushesHere() == 0, std::format("{} flushes on the drawing thread", FlushesHere()));
    fgs::Uninstall();  // the device lives on, as 64-bit Attila's does
    Row(MarkLine("testing") == "testing", "unloaded without the device's end: nothing under testing");
  }
  NewProcess();
  {
    Game game = MakeGame();
    Settle(&game);
    Row(fgs::internal::state.checked == 44, "the start after it: tried again");
    WaitSaved(fgs::internal::mark, fgs::internal::mark.version);
    AskAll();
    Present(&game);
    FindHash(hashes[5]);
  }
  NewProcess();  // it crashed with one shader tried
  Row(OnFile("testing", hashes[5]), "a crash with a soldier's shader: it stands under testing");
  const std::string before = MarkText();
  {
    Game first = MakeGame();
    fgs::OnDestroyDevice(first.device.Get());
  }
  Row(MarkText() == before, "a first device made and dropped before any present: the file as it was");
  Game game = MakeGame();
  Settle(&game);
  Row(calls.made == 0, "the second device then: 0 made");
  fgs::Uninstall();
  NewProcess();
  DeleteMark();
  WriteMarkFile(hashes, {}, {});
  const HANDLE scanner = CreateFileW(fgs::internal::MarkPath().c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
  game = MakeGame();
  Presents(&game, 20);
  const bool waits = fgs::internal::state.phase == fgs::internal::Phase::BEGINNING;
  CloseHandle(scanner);
  Settle(&game);
  Row(waits && fgs::internal::state.checked == 44, "another program holds the file for the first 20 frames: read once it lets go");
  fgs::Uninstall();
}

static void ProvenPart() {
  const std::vector<uint64_t> hashes = KnownHashes();
  NewProcess();
  DeleteMark();
  WriteMarkFile({hashes.begin(), hashes.begin() + 5}, {hashes[5]}, {});
  AskAll();
  Game game = MakeGame();
  Settle(&game);
  const auto& state = fgs::internal::state;
  Row(calls.made == 43 && !state.patterns[5].shader && state.checked == 43 && FindHash(hashes[5]) == nullptr, std::format("5 good, a sixth testing: {} made, the sixth never", calls.made));
  Row(FindHash(hashes[0]) != nullptr, "a proven one is answered at once");
  WaitSaved(fgs::internal::mark, fgs::internal::mark.version);
  const uint64_t flushes = flush_threads.size();
  Present(&game);
  Row(flush_threads.size() == flushes && MarkLine("testing") == "testing", "and writes no mark");

  // Two unproven shaders in soldiers' frames; a third is answered, but only after them.
  const auto soldiers = [&](std::initializer_list<size_t> drawn, int frames) {
    for (int count = 0; count < frames; ++count) {
      for (const size_t index : drawn) FindHash(hashes[index]);
      fgs::NoteSoldierFrame();
      Present(&game);
    }
  };
  soldiers({10, 11}, 1);
  WaitSaved(fgs::internal::mark, fgs::internal::mark.version);
  // Its mark on the disk before, so that it is drawn from its first frame on.
  FindHash(hashes[12]);
  WaitSaved(fgs::internal::mark, fgs::internal::mark.version);
  soldiers({10, 11}, 590);
  soldiers({10, 11, 12}, 8);
  Row(!OnFile("good", hashes[10]), "598 frames of soldiers: not proven yet");
  soldiers({10, 11, 12}, 6);
  WaitSaved(fgs::internal::mark, fgs::internal::mark.version);
  size_t proven = 0;
  for (const uint64_t hash : hashes) proven += OnFile("good", hash) ? 1 : 0;
  Row(!OnFile("good", hashes[12]) && OnFile("testing", hashes[12]), "one first drawn in the last few of them is not proven with them");
  soldiers({10, 11}, 610);
  WaitSaved(fgs::internal::mark, fgs::internal::mark.version);
  Row(MarkLine("good").size() == 4 + (7 * 17), "600 more: no shader written twice");
  Row(OnFile("good", hashes[10]) && OnFile("good", hashes[11]) && proven == 7 && !OnFile("testing", hashes[10]), std::format("600 frames: the two drawn are proven, {} in all (5 + 2)", proven));

  // A pretended loss, 10 frames after the last draw: nothing written.
  std::string before = MarkText();
  FindHash(hashes[10]);
  Presents(&game, 10);
  fgs::NoteDeviceLoss();
  Presents(&game, 2);
  fgs::Uninstall();
  Row(MarkText() == before, "a loss 10 frames after the last draw: nothing written, no clean end written either");

  NewProcess();
  AskAll();
  game = MakeGame();
  Settle(&game);
  WaitSaved(fgs::internal::mark, fgs::internal::mark.version);
  FindHash(hashes[10]);
  Presents(&game, 2);
  fgs::NoteDeviceLoss();
  Row(MarkLine("bad") == "bad all", "a loss 2 frames after a draw with a proven shader: bad all, at once");
  Row(FindHash(hashes[10]) == nullptr, "and no shader is answered any more");
  fgs::Uninstall();
  Row(MarkLine("bad") == "bad all", "the unload after it: still bad all");
  DeleteMark();
}

static void DevicePart() {
  NewProcess();
  DeleteMark();
  Game first = MakeGame();
  Settle(&first);
  const uint32_t pattern = fgs::Ask(SoldierShader(0, fgs::internal::KNOWN_PARTS[0]));
  Present(&first);
  fgs::Find(pattern);
  WaitSaved(fgs::internal::mark, fgs::internal::mark.version);
  ID3D11GeometryShader* const first_shader = fgs::Find(pattern);
  Row(first_shader != nullptr, "the first device: checked and answered");
  fgs::OnDestroyDevice(first.device.Get());
  Row(MarkLine("testing") == "testing" && fgs::internal::state.patterns.empty() && !fgs::internal::state.check.target && fgs::Find(pattern) == nullptr, "its end: a clean mark, nothing kept");
  calls = {};
  Game second = MakeGame();  // the first still lives, so that no address comes twice
  Settle(&second);
  ComPtr<ID3D11Device> shader_device;
  if (!fgs::internal::state.patterns.empty() && fgs::internal::state.patterns[0].shader) {
    fgs::internal::state.patterns[0].shader->GetDevice(shader_device.GetAddressOf());
  }
  Row(calls.queries == 1 && calls.made == 44 && fgs::internal::state.checked == 44 && shader_device == second.device,
      std::format("B-DEVICE: the second device: {} queries, {} made, {} right, its own shaders", calls.queries, calls.made, fgs::internal::state.checked));
  fgs::OnDestroyDevice(second.device.Get());

  NewProcess();
  SetEnvironmentVariableW(twattila::device_loss::DEVICE_LOST_MARK, L"2");
  Game after_loss = MakeGame();
  Settle(&after_loss);
  Row(calls.lookups == 0 && after_loss.primitives == 0, "a device was lost in this process: no second try: " + fgs::Name());
  fgs::Uninstall();
  SetEnvironmentVariableW(twattila::device_loss::DEVICE_LOST_MARK, nullptr);
}

static void HostPart() {
  namespace host = twattila::soldier_host;
  // While NVIDIA's shader has no answer: SV_PrimitiveID, but with SoldierNumber=vertex.
  for (const char* number : {"", "first", "nvidia", "vertex"}) {
    NewProcess();
    soldier_number = number;
    const auto numbers = host::Install({}, fgs::shaders);
    const bool vertex = soldier_number == "vertex";
    Row(numbers && numbers->primitive_id_first == !vertex && (numbers->find == nullptr) == vertex, std::format("SoldierNumber={}: {} first", number, vertex ? "the vertex number" : "SV_PrimitiveID"));
    host::Uninstall();
  }
  soldier_number.clear();
  const auto start = [] {
    NewProcess();
    const auto numbers = host::Install({}, fgs::shaders);
    Row(numbers && numbers->ask == fgs::Ask && numbers->find == fgs::Find && numbers->gone == fgs::Gone && numbers->step != nullptr && destroy_listeners.size() == 1, "installed with no key: NVIDIA's form asked for");
    return *numbers;
  };
  DeleteMark();
  // One shader drawn, on the disk under `testing`.
  const auto draw = [](const twattila::soldier_motion::GeometryNumbers& numbers, Game* game) {
    const uint32_t pattern = numbers.ask(SoldierShader(0, fgs::internal::KNOWN_PARTS[0]));
    Settle(game);
    numbers.find(pattern);
    WaitSaved(fgs::internal::mark, fgs::internal::mark.version);
    Row(numbers.find(pattern) != nullptr && MarkLine("testing").size() > 8, "a soldiers' frame: " + MarkLine("testing"));
    numbers.step(game->device.Get(), game->context.Get(), true);
  };
  auto numbers = start();
  {
    const Game dropped = MakeGame();
    mock::Device mock_device;
    mock_device.native = dropped.device.Get();
    const std::string before = MarkText();
    for (void* listener : destroy_listeners) reinterpret_cast<void (*)(reshade::api::device*)>(listener)(&mock_device);
    Row(MarkText() == before, "the game's first device made and dropped before any present: the file as it was");
  }
  Game game = MakeGame();
  draw(numbers, &game);
  host::Uninstall();
  Row(MarkLine("testing") == "testing" && MarkLine("bad") == "bad" && destroy_listeners.empty(), "the add-on's unload, the device alive: nothing under testing");

  numbers = start();
  game = MakeGame();
  draw(numbers, &game);
  {
    const std::unique_lock lock(twattila::device_loss::devices_mutex);
    twattila::device_loss::LogRemoved(game.device.Get(), DXGI_ERROR_DEVICE_RESET);
  }
  Row(MarkLine("bad") == "bad all", "a lost device as device_loss.hpp tells it, right after a draw: " + MarkLine("bad"));
  host::Uninstall();
  Row(MarkLine("bad") == "bad all", "the unload after it: still that");
  SetEnvironmentVariableW(twattila::device_loss::DEVICE_LOST_MARK, nullptr);
  DeleteMark();
}

static void VendorPart() {
  NewProcess();
  DeleteMark();
  SetEnvironmentVariableA("RENODX_TW_FAKE_VENDOR", "0x1002");
  pretend_all = true;
  Game game = MakeGame();
  Presents(&game, 20);
  Row(fgs::Ask(SoldierShader(0, fgs::internal::KNOWN_PARTS[0])) == 0 && fgs::Find(1) == nullptr, "another vendor's card: nothing asked, nothing answered");
  fgs::NoteDeviceLoss();
  fgs::Uninstall();
  Row(calls.lookups == 0 && game.primitives == 0 && MarkText().empty() && LinesWith("triangle numbers") == 0, std::format("{} NVAPI calls, {} triangles, no file, no line", calls.lookups, game.primitives));
  SetEnvironmentVariableA("RENODX_TW_FAKE_VENDOR", nullptr);
}

static void BindingsPart() {
  NewProcess();
  DeleteMark();
  Game game = MakeGame();
  ID3D11Device* const device = game.device.Get();
  ID3D11DeviceContext* const context = game.context.Get();
  // The game's state: every stage, set and never drawn with.
  constexpr std::string_view SOURCE = R"(
struct V { float4 p : SV_Position; };
cbuffer B : register(b10) { float4 b; };
V vs(uint v : SV_VertexID) { V o; o.p = b * v; return o; }
struct C { float e[3] : SV_TessFactor; float i : SV_InsideTessFactor; };
C constants() { C c; c.e[0] = c.e[1] = c.e[2] = c.i = 1; return c; }
[domain("tri")] [partitioning("integer")] [outputtopology("triangle_cw")] [outputcontrolpoints(3)] [patchconstantfunc("constants")]
V hs(InputPatch<V, 3> p, uint i : SV_OutputControlPointID) { return p[i]; }
[domain("tri")] V ds(C c, float3 w : SV_DomainLocation, const OutputPatch<V, 3> p) { V o; o.p = p[0].p * w.x + p[1].p * w.y + p[2].p * w.z; return o; }
[maxvertexcount(3)] void gs(triangle V p[3], inout TriangleStream<V> s) { s.Append(p[0]); s.Append(p[1]); s.Append(p[2]); }
float4 ps(float4 p : SV_Position) : SV_Target { return p; })";
  const auto compile = [&](const char* entry, const char* target) {
    ComPtr<ID3DBlob> code;
    ComPtr<ID3DBlob> error;
    D3DCompile(SOURCE.data(), SOURCE.size(), nullptr, nullptr, nullptr, entry, target, 0, 0, code.GetAddressOf(), error.GetAddressOf());
    Require(code != nullptr, (error ? static_cast<const char*>(error->GetBufferPointer()) : entry));
    return code;
  };
  ComPtr<ID3D11VertexShader> vs;
  ComPtr<ID3D11HullShader> hs;
  ComPtr<ID3D11DomainShader> ds;
  ComPtr<ID3D11GeometryShader> gs;
  ComPtr<ID3D11PixelShader> ps;
  const auto vs_code = compile("vs", "vs_5_0"), hs_code = compile("hs", "hs_5_0"), ds_code = compile("ds", "ds_5_0"), gs_code = compile("gs", "gs_5_0"), ps_code = compile("ps", "ps_5_0");
  device->CreateVertexShader(vs_code->GetBufferPointer(), vs_code->GetBufferSize(), nullptr, vs.GetAddressOf());
  device->CreateHullShader(hs_code->GetBufferPointer(), hs_code->GetBufferSize(), nullptr, hs.GetAddressOf());
  device->CreateDomainShader(ds_code->GetBufferPointer(), ds_code->GetBufferSize(), nullptr, ds.GetAddressOf());
  device->CreateGeometryShader(gs_code->GetBufferPointer(), gs_code->GetBufferSize(), nullptr, gs.GetAddressOf());
  device->CreatePixelShader(ps_code->GetBufferPointer(), ps_code->GetBufferSize(), nullptr, ps.GetAddressOf());
  constexpr D3D11_TEXTURE2D_DESC COLOR = {.Width = 32, .Height = 32, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_RENDER_TARGET};
  constexpr D3D11_TEXTURE2D_DESC DEPTH = {.Width = 32, .Height = 32, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_DEPTH_STENCIL};
  constexpr D3D11_BUFFER_DESC BUFFER = {.ByteWidth = 64, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  constexpr D3D11_BUFFER_DESC INDEX = {.ByteWidth = 64, .BindFlags = D3D11_BIND_INDEX_BUFFER};
  D3D11_BLEND_DESC blend_desc = {.AlphaToCoverageEnable = TRUE};
  blend_desc.RenderTarget[0].RenderTargetWriteMask = 0x7;
  constexpr D3D11_DEPTH_STENCIL_DESC DEPTH_STATE = {.DepthEnable = TRUE, .DepthFunc = D3D11_COMPARISON_GREATER};
  constexpr D3D11_RASTERIZER_DESC RASTER = {.FillMode = D3D11_FILL_WIREFRAME, .CullMode = D3D11_CULL_FRONT, .ScissorEnable = TRUE};
  ComPtr<ID3D11Texture2D> color, depth;
  ComPtr<ID3D11RenderTargetView> target;
  ComPtr<ID3D11DepthStencilView> depth_view;
  ComPtr<ID3D11Buffer> buffer, indices;
  ComPtr<ID3D11BlendState> blend;
  ComPtr<ID3D11DepthStencilState> depth_state;
  ComPtr<ID3D11RasterizerState> raster;
  device->CreateTexture2D(&COLOR, nullptr, color.GetAddressOf());
  device->CreateTexture2D(&DEPTH, nullptr, depth.GetAddressOf());
  device->CreateRenderTargetView(color.Get(), nullptr, target.GetAddressOf());
  device->CreateDepthStencilView(depth.Get(), nullptr, depth_view.GetAddressOf());
  device->CreateBuffer(&BUFFER, nullptr, buffer.GetAddressOf());
  device->CreateBuffer(&INDEX, nullptr, indices.GetAddressOf());
  device->CreateBlendState(&blend_desc, blend.GetAddressOf());
  device->CreateDepthStencilState(&DEPTH_STATE, depth_state.GetAddressOf());
  device->CreateRasterizerState(&RASTER, raster.GetAddressOf());
  Require(vs && hs && ds && gs && ps && target && depth_view && buffer && indices && blend && depth_state && raster, "the game's state could not be made");
  constexpr std::array<float, 4> FACTOR = {0.25f, 0.5f, 0.75f, 1.f};
  constexpr D3D11_VIEWPORT VIEWPORT = {1.f, 2.f, 30.f, 29.f, 0.25f, 0.75f};
  constexpr D3D11_RECT SCISSOR = {3, 4, 20, 21};
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST);
  context->IASetIndexBuffer(indices.Get(), DXGI_FORMAT_R32_UINT, 8);
  context->VSSetShader(vs.Get(), nullptr, 0);
  context->HSSetShader(hs.Get(), nullptr, 0);
  context->DSSetShader(ds.Get(), nullptr, 0);
  context->GSSetShader(gs.Get(), nullptr, 0);
  context->PSSetShader(ps.Get(), nullptr, 0);
  context->VSSetConstantBuffers(10, 1, buffer.GetAddressOf());
  context->OMSetRenderTargets(1, target.GetAddressOf(), depth_view.Get());
  context->OMSetBlendState(blend.Get(), FACTOR.data(), 0x0F0F0F0F);
  context->OMSetDepthStencilState(depth_state.Get(), 5);
  context->RSSetState(raster.Get());
  context->RSSetViewports(1, &VIEWPORT);
  context->RSSetScissorRects(1, &SCISSOR);

  const auto differences = [&] {
    std::string found;
    const auto same = [&](bool good, const char* what) {
      if (!good) found += std::string(" ") + what;
    };
    ComPtr<ID3D11VertexShader> now_vs;
    ComPtr<ID3D11HullShader> now_hs;
    ComPtr<ID3D11DomainShader> now_ds;
    ComPtr<ID3D11GeometryShader> now_gs;
    ComPtr<ID3D11PixelShader> now_ps;
    context->VSGetShader(now_vs.GetAddressOf(), nullptr, nullptr);
    context->HSGetShader(now_hs.GetAddressOf(), nullptr, nullptr);
    context->DSGetShader(now_ds.GetAddressOf(), nullptr, nullptr);
    context->GSGetShader(now_gs.GetAddressOf(), nullptr, nullptr);
    context->PSGetShader(now_ps.GetAddressOf(), nullptr, nullptr);
    same(now_vs == vs, "vertex-shader"), same(now_hs == hs, "hull-shader"), same(now_ds == ds, "domain-shader"), same(now_gs == gs, "GEOMETRY-SHADER"), same(now_ps == ps, "pixel-shader");
    D3D11_PRIMITIVE_TOPOLOGY topology = {};
    ComPtr<ID3D11Buffer> now_indices, now_buffer;
    DXGI_FORMAT format = {};
    UINT offset = 0;
    context->IAGetPrimitiveTopology(&topology);
    context->IAGetIndexBuffer(now_indices.GetAddressOf(), &format, &offset);
    context->VSGetConstantBuffers(10, 1, now_buffer.GetAddressOf());
    same(topology == D3D11_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST, "topology"), same(now_indices == indices && format == DXGI_FORMAT_R32_UINT && offset == 8, "indices"), same(now_buffer == buffer, "b10");
    std::array<ID3D11RenderTargetView*, 8> now_targets = {};
    ComPtr<ID3D11DepthStencilView> now_depth;
    context->OMGetRenderTargets(8, now_targets.data(), now_depth.GetAddressOf());
    same(now_targets[0] == target.Get() && std::ranges::all_of(std::span(now_targets).subspan(1), [](auto* view) { return view == nullptr; }), "targets"), same(now_depth == depth_view, "depth");
    for (auto* const view : now_targets) {
      if (view != nullptr) view->Release();
    }
    ComPtr<ID3D11BlendState> now_blend;
    std::array<float, 4> factor = {};
    UINT mask = 0, reference = 0, viewports = 1, scissors = 1;
    ComPtr<ID3D11DepthStencilState> now_depth_state;
    ComPtr<ID3D11RasterizerState> now_raster;
    D3D11_VIEWPORT viewport = {};
    D3D11_RECT scissor = {};
    context->OMGetBlendState(now_blend.GetAddressOf(), factor.data(), &mask);
    context->OMGetDepthStencilState(now_depth_state.GetAddressOf(), &reference);
    context->RSGetState(now_raster.GetAddressOf());
    context->RSGetViewports(&viewports, &viewport);
    context->RSGetScissorRects(&scissors, &scissor);
    same(now_blend == blend && factor == FACTOR && mask == 0x0F0F0F0F, "blend"), same(now_depth_state == depth_state && reference == 5, "depth-state"), same(now_raster == raster, "raster");
    same(viewports == 1 && std::memcmp(&viewport, &VIEWPORT, sizeof(viewport)) == 0, "viewport"), same(scissors == 1 && std::memcmp(&scissor, &SCISSOR, sizeof(scissor)) == 0, "scissor");
    return found;
  };
  Require(differences().empty(), "the test's own state is not bound");
  int steps = 0;
  std::string changed;
  for (; steps < 1000 && changed.empty() && fgs::internal::state.phase != fgs::internal::Phase::RESTING; ++steps) {
    Present(&game);
    changed = differences();
    if (fgs::internal::state.phase < fgs::internal::Phase::CLEARING) Sleep(4);
  }
  Row(changed.empty() && fgs::internal::state.checked == 44, std::format("after each of {} steps the game's state is bound; changed:{}{}", steps, (changed.empty() ? " nothing" : changed), (changed.empty() ? "" : " (nothing more is drawn)")));
  context->ClearState();
  fgs::Uninstall();
}

static void TimePart() {
  LARGE_INTEGER frequency = {}, begin = {}, end = {};
  QueryPerformanceFrequency(&frequency);
  QueryPerformanceCounter(&begin);
  twattila::nvapi::Function(0x5F68DA40);
  QueryPerformanceCounter(&end);
  std::printf("time: NVAPI's start, once a process: %.3f ms by the clock\n", static_cast<double>(end.QuadPart - begin.QuadPart) * 1000.0 / static_cast<double>(frequency.QuadPart));
  std::mt19937_64 random(static_cast<uint64_t>(end.QuadPart));
  const std::vector<uint8_t> known_check = check_vertex_bytes;
  struct {
    const char* what;
    bool unseen;
    bool single_threaded;
  } const kinds[] = {{"in the driver's cache", false, false}, {"never seen", true, false}, {"never seen, on a single-threaded device", true, true}};
  for (const auto& [what, unseen, single_threaded] : kinds) {
    std::array<double, 3> wall_ms = {};
    for (double& worst_wall_ms : wall_ms) {
      NewProcess();
      DeleteMark();
      Game game = MakeGame(false, single_threaded);
      game.count = false;
      check_vertex_bytes = (unseen ? CompileCheck("soldier_check_vs.vs_4_0.hlsl", "vs_4_0", std::format("{:.7f}", 0.5 + (static_cast<double>(random() % 1000000) * 1e-7))) : known_check);
      fgs::shaders.check_vertex_shader = check_vertex_bytes;
      if (unseen) {
        Present(&game);  // the support query and the patterns
        for (auto& pattern : fgs::internal::state.patterns) pattern.parts = random() & 0xFFFF7FFF77F;
      }
      Settle(&game);
      Require(fgs::internal::state.checked == 44, "the check did not pass");
      Row(game.worst_ms <= 2.0, std::format("the self-check, shaders {}: at most {:.3f} ms of processor time in one frame (bar 2), {:.3f} ms by the clock", what, game.worst_ms, game.worst_wall_ms));
      worst_wall_ms = game.worst_wall_ms;
      fgs::Uninstall();
    }
    std::ranges::sort(wall_ms);
    if (single_threaded) {
      std::printf("time: shaders %s: %.3f ms by the clock in the worst frame (the median of three runs), not judged\n", what, wall_ms[1]);
    } else {
      Row(wall_ms[1] <= 2.0, std::format("the self-check, shaders {}: {:.3f} ms by the clock in the worst frame, the median of three runs (bar 2)", what, wall_ms[1]));
    }
  }
  check_vertex_bytes = known_check;
  fgs::shaders.check_vertex_shader = check_vertex_bytes;
}

int main(int count, char** arguments) {
  if (count < 4) return 2;
  twattila_folder = arguments[1];
  dump_folder = arguments[2];
  const std::string part = arguments[3];
  planted = (count > 4 ? arguments[4] : "");
  struct {
    const char* name;
    void (*run)();
  } const parts[] = {{"mark", MarkPart}, {"first", FirstPart}, {"check", CheckPart}, {"holes", HolesPart}, {"wrong", WrongPart}, {"support", SupportPart}, {"form", FormPart}, {"order", OrderPart},
                     {"proven", ProvenPart}, {"device", DevicePart}, {"host", HostPart}, {"vendor", VendorPart}, {"bindings", BindingsPart}, {"time", TimePart}};
  try {
    check_vertex_bytes = CompileCheck("soldier_check_vs.vs_4_0.hlsl", "vs_4_0", "0.5");
    check_pixel_bytes = CompileCheck("soldier_check.ps_4_0.hlsl", "ps_4_0", "0.5");
    check_parts_bytes = CompileCheck("soldier_check_parts.ps_4_0.hlsl", "ps_4_0", "0.5");
    fgs::shaders = {.check_vertex_shader = check_vertex_bytes, .check_pixel_shader = check_pixel_bytes, .check_parts_pixel_shader = check_parts_bytes};
    fgs::nvapi_function = &CountedFunction;
    bool ran = false;
    for (const auto& [name, run] : parts) {
      if (part != name && !(part == "all" && std::string_view(name) != "first" && std::string_view(name) != "time")) continue;
      std::printf("---- %s%s%s\n", name, planted.empty() ? "" : ", planted: ", planted.c_str());
      run();
      ran = true;
    }
    Require(ran, "no such part");
  } catch (const std::exception& error) {
    Row(false, std::string("stopped: ") + error.what());
  }
  if (!planted.empty()) {
    std::printf("%s  CONTROL %s: %d rows failed\n", failures != 0 ? "PASS" : "FAIL", planted.c_str(), failures);
    return failures != 0 ? 0 : 1;
  }
  std::printf("%s: %d rows failed\n", failures == 0 ? "PASS" : "FAIL", failures);
  return failures == 0 ? 0 : 1;
}
