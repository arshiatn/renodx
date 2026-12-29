// Standalone tests of the production bridge's IPC/process/thread lifetime. No game runs; the real helper only with --real
// or --shot.
#include <windows.h>
#include <d3d11.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <deque>
#include <filesystem>
#include <format>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <tuple>
#include <vector>
#include <DirectXPackedVector.h>
#include <wincodec.h>
#include "test/tw_helper_log.hpp"

#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "windowscodecs.lib")

namespace {
unsigned fail_transfer_at = 0;
bool fail_later_transfers = false;  // those behind it too
unsigned transfer_calls = 0;
unsigned end_helper_at_transfer = 0;
bool fail_assign = false;
bool fail_resume = false;
std::atomic<bool> refuse_rescue_job_list = false;  // the rescue's next creation inside the helper's job refused
bool fail_duplicate = false;
bool fail_stop_event = false;
bool helper_writes_during_transfer = false;
// At the next set's first transfer: whether the one before had gone on both sides (R-3020), read off the shared block.
bool watch_old_set = false;
bool old_set_gone = false;
// The bridge's next exit-code read: STILL_ACTIVE (a helper not gone 5 s after the watcher ended it); the one after a
// fake_still_active read, or the next one: failed.
std::atomic<bool> fake_still_active = false;
std::atomic<bool> fail_exit_read = false;
std::atomic<unsigned> processes_created = 0;
std::atomic<unsigned> warnings = 0;
HANDLE child_witness = nullptr;
std::wstring helper_copy;  // the helper started from this copy instead (tw_battle_start's cold_start)
// The rescue's (the watcher's thread makes it): read by the test's thread; whether it was in the helper's job as
// CreateProcessW returned (a job close then ends it even if it never ran).
std::atomic<HANDLE> rescue_witness = nullptr;
std::atomic<bool> rescue_made_in_job = false;
BOOL WINAPI TestAssignProcessToJobObject(HANDLE job, HANDLE process);
DWORD WINAPI TestResumeThread(HANDLE thread);
BOOL WINAPI TestDuplicateHandle(HANDLE source_process, HANDLE source, HANDLE target_process, HANDLE* target,
                               DWORD access, BOOL inherit, DWORD options);
HANDLE WINAPI TestCreateEventW(LPSECURITY_ATTRIBUTES attributes, BOOL manual, BOOL state, LPCWSTR name);
BOOL WINAPI TestCreateProcessW(LPCWSTR application, LPWSTR command, LPSECURITY_ATTRIBUTES process_attributes,
                              LPSECURITY_ATTRIBUTES thread_attributes, BOOL inherit, DWORD flags, LPVOID environment,
                              LPCWSTR directory, LPSTARTUPINFOW startup, LPPROCESS_INFORMATION information);
BOOL WINAPI TestGetExitCodeProcess(HANDLE process, LPDWORD code);
}

#define AssignProcessToJobObject TestAssignProcessToJobObject
#define ResumeThread TestResumeThread
#define DuplicateHandle TestDuplicateHandle
#define CreateEventW TestCreateEventW
#define CreateProcessW TestCreateProcessW
#define GetExitCodeProcess TestGetExitCodeProcess
#define RT_LIGHT_LIST 1  // Attila 64's bridge: the torches' mapping too
#include "src/games/twattila/dlaa_bridge.hpp"
#undef AssignProcessToJobObject
#undef ResumeThread
#undef DuplicateHandle
#undef CreateEventW
#undef CreateProcessW
#undef GetExitCodeProcess
#include "src/games/twattila/dlaa_helper/gpu_completion.hpp"
#include "src/utils/path.hpp"

// The one end limit of a wait for something that must come (R-607's follow-up, 12-22): each wait ends at its own step (an
// event, a value, a process's end), however long a loaded PC takes, and only a step that never comes runs into this. What a
// case says about time is checked by order (what came first) or as a least time, not by a most. Ten minutes: with the
// processor full of builds the first start's pipelines alone took over two.
constexpr DWORD END_LIMIT = 600000;
template <typename Step>
bool Reached(const Step& step, HANDLE answering = nullptr, ULONGLONG limit = END_LIMIT) {
  for (const ULONGLONG until = GetTickCount64() + limit; GetTickCount64() < until; Sleep(1)) {
    if (step()) return true;
    // Nothing more comes from a process that ended, nor from a helper whose rays are off for good (its main.cpp RT_OFF), nor from one that was
    // refused the rays' device while its FSR was never asked for: it asks again only behind that (main.cpp upscaler_first). One last look.
    if (answering != nullptr
        && (WaitForSingleObject(answering, 0) == WAIT_OBJECT_0 || twattila::dlaa_bridge::TraceStatus().starts_with("Ray tracing off after")
            || (twattila::dlaa_bridge::bridge.upscaler == twattila::dlaa_bridge::UPSCALER_FSR
                && twattila::dlaa_bridge::TraceStatus().starts_with("Ray tracing: no D3D12 device")))) break;
  }
  return step();
}

// The add-on's name, which utils/settings.hpp's overlay title reads (an add-on defines it in its addon.cpp).
extern "C" __declspec(dllexport) const char* const NAME = "TW helper lifetime test";

// ReShade's log, counted: a failure is said once, not at every call after it. The watcher's line with the helper's exit
// code is counted apart (its thread's, beside the game thread's line for the same end), the last one kept, and the
// recovery's last line and the last unanswered request's too.
std::atomic<unsigned> exit_lines = 0;
std::mutex exit_line_mutex;
std::string last_exit_line;
std::array<std::string, 12> last_lines;  // the newest warnings, for a failed check's report
std::string last_rescue_line;
std::string last_no_answer_line;
std::atomic<unsigned> still_waits_lines = 0;
std::atomic<unsigned> slow_start_lines = 0;  // WarmAhead's "still starts"
std::string last_slow_start_line;
std::atomic<unsigned> stuck_lines = 0;  // the watcher ended the helper for GPU work that did not move for 30 s
std::atomic<unsigned> outside_job_lines = 0;
// Prepare's "still works on the last textures after 1 s", counted apart: it comes when other programs fill the card.
std::atomic<unsigned> busy_card_lines = 0;
std::atomic<unsigned> still_ending_lines = 0;  // StopSession's "the helper is still ending": its 5 s wait ran out (R-2322 Y29)
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int level, const char* message) {
  const std::unique_lock lock(exit_line_mutex);
  if (std::strstr(message, "the helper ended (") != nullptr || std::strstr(message, "the helper did not end within 5 s") != nullptr) {
    last_exit_line = message;
    ++exit_lines;
    return;
  }
  if (std::strstr(message, "what the game's GPU waited for from it") != nullptr) {
    last_rescue_line = message;
  }
  if (std::strstr(message, "the helper did not answer") != nullptr) {
    last_no_answer_line = message;
  }
  if (std::strstr(message, "the helper still starts after") != nullptr) {
    last_slow_start_line = message;
    ++slow_start_lines;
  }
  if (std::strstr(message, "its rescue still waits for the game's GPU") != nullptr) {
    ++still_waits_lines;
  }
  if (std::strstr(message, "the helper's GPU work did not move for 30 s") != nullptr) {
    ++stuck_lines;
  }
  if (std::strstr(message, "the rescue is not in the helper's job (error 5)") != nullptr) {
    ++outside_job_lines;
  }
  if (std::strstr(message, "the helper is still ending") != nullptr) {
    ++still_ending_lines;
  }
  if (std::strstr(message, "still works on the last textures after 1 s") != nullptr) {
    // Only while the last set still stands: a wait behind its empty set is none.
    if (twattila::dlaa_bridge::bridge.shared->set_exchange == 0) {
      ++busy_card_lines;
    }
    return;
  }
  if (level <= 2) last_lines[warnings++ % last_lines.size()] = message;
}

// The watcher's exit line for an end: one more than `before`, with the exit code `code` and whether the
// watcher ended the helper.
bool ExitLogged(unsigned before, const char* code, bool by_watcher) {
  Reached([before] { return exit_lines.load() != before; });
  const std::unique_lock lock(exit_line_mutex);
  return exit_lines.load() == before + 1 && last_exit_line.find(code) != std::string::npos
         && (last_exit_line.find("ended by the watcher") != std::string::npos) == by_watcher;
}

namespace {
namespace bridge_api = twattila::dlaa_bridge;
using Microsoft::WRL::ComPtr;

// The fake helper's ways to fail, as a request's rt_request.
constexpr uint32_t HEALTHY = 996;          // answers, then its GPU work arrives late
constexpr uint32_t EXITS_AFTER_ANSWER = 997;  // answers, then exits before any GPU work
constexpr uint32_t STUCK_AFTER_ANSWER = 998;  // answers, stays alive, its GPU work never arrives
constexpr uint32_t SILENT = 995;           // never answers
// Answers with the request's own value and signals nothing, as a helper whose fence went (a GPU reset, not reopened):
// from then on it reads the fence as all ones.
constexpr uint32_t FENCELESS = 994;
// R-863: answers OPEN_FIRST_MS + 1.5 s late (a cold opening), then as HEALTHY.
constexpr uint32_t LATE = 993;
constexpr uint32_t NO_RESULT = 992;  // answers that it evaluated nothing, its value signalled all the same

// The fake helper's: its failed check goes into the shared block's status (it has no console).
char (*check_status)[sizeof(bridge_api::Shared::status)] = nullptr;

void Check(bool passed, const char* message) {
  if (passed) return;
  if (check_status != nullptr) strcpy_s(*check_status, message);
  std::fprintf(stderr, "FAIL: %s (Win32 %lu)\n", message, GetLastError());
  {
    const std::unique_lock lock(exit_line_mutex);
    const unsigned count = warnings.load();
    for (unsigned line = count - std::min(count, static_cast<unsigned>(last_lines.size())); line < count; ++line) {
      std::fprintf(stderr, "  logged %u: %s\n", line + 1, last_lines[line % last_lines.size()].c_str());
    }
  }
  TerminateProcess(GetCurrentProcess(), 1);
  std::abort();
}

// The card's ticket, for a program that test/tw_ask_for_card.ps1 started: taken for a group of rows under their name and with
// their own need (GB of video memory, of RAM), given back where nothing of this program is on the card. Any other caller holds one for the whole run.
bool holds_card = false;
void FreeCard() {
  if (std::exchange(holds_card, false)) {
    std::puts("-- the card is free");
  }
}
void TakeCard(const char* rows, double video_gb, double ram_gb) {
  if (GetEnvironmentVariableW(L"RENODX_TW_TEST_ASK_CARD", nullptr, 0) == 0) return;
  FreeCard();
  std::printf("-- the card: %s | %.1f | %.1f\n", rows, video_gb, ram_gb);
  std::array<char, 32> answer = {};
  Check(std::fgets(answer.data(), static_cast<int>(answer.size()), stdin) != nullptr, "the caller's ticket");
  holds_card = true;
}

// The game's queue past a wait whose value is not there yet. The cases end the helper before its value, so the graphics
// card would hold a wait nobody answers until the recovery does: that never goes to a card other programs share. The wait
// and every signal and wait after it stay here, in their order, and go to the card one by one as the front wait's fence gets
// its value: the order a queue keeps, each call still made on the real context, every wait already answered. [OURS] The
// real helper's runs (--real) install no hook: there the card itself waits, for a helper that answers.
struct HeldCall {
  ComPtr<ID3D11DeviceContext4> context;
  ComPtr<ID3D11Fence> fence;
  UINT64 value = 0;
  bool wait = false;
};
std::mutex held_mutex;
std::deque<HeldCall> held_calls;
unsigned held_waits = 0;  // of all, how many were held

// The context's ID3D11DeviceContext4::Signal / Wait (slots 147 / 148 of d3d11_3.h's ID3D11DeviceContext4Vtbl), counted and
// failed on the bridge's fence when asked; everything else goes on in its order.
using FenceCall = HRESULT(STDMETHODCALLTYPE*)(ID3D11DeviceContext4*, ID3D11Fence*, UINT64);
constexpr size_t SIGNAL_SLOT = 147;
constexpr size_t WAIT_SLOT = 148;
FenceCall original_signal = nullptr;
FenceCall original_wait = nullptr;
unsigned fence_signals = 0;  // the bridge's fence's
unsigned fence_waits = 0;
unsigned probe_calls = 0;    // any fence's
bool fail_next_signal = false;
bool fail_next_wait = false;
HRESULT STDMETHODCALLTYPE TestSignal(ID3D11DeviceContext4* context, ID3D11Fence* fence, UINT64 value) {
  ++probe_calls;
  if (fence == bridge_api::bridge.fence.Get()) {
    ++fence_signals;
    if (std::exchange(fail_next_signal, false)) return E_FAIL;
  }
  const std::unique_lock lock(held_mutex);
  if (held_calls.empty()) return original_signal(context, fence, value);
  held_calls.push_back({.context = context, .fence = fence, .value = value});
  return S_OK;
}
HRESULT STDMETHODCALLTYPE TestWait(ID3D11DeviceContext4* context, ID3D11Fence* fence, UINT64 value) {
  ++probe_calls;
  if (fence == bridge_api::bridge.fence.Get()) {
    ++fence_waits;
    if (std::exchange(fail_next_wait, false)) return E_FAIL;
  }
  const std::unique_lock lock(held_mutex);
  if (held_calls.empty() && fence->GetCompletedValue() >= value) return original_wait(context, fence, value);
  held_calls.push_back({.context = context, .fence = fence, .value = value, .wait = true});
  ++held_waits;
  return S_OK;
}

// Its own thread, as the card's queue moves without the game's thread: each held call whose turn came.
void RunHeldCalls(const std::atomic<bool>* stop) {
  for (; !stop->load(); Sleep(1)) {
    const std::unique_lock lock(held_mutex);
    ComPtr<ID3D11DeviceContext4> moved;
    while (!held_calls.empty()) {
      const HeldCall& call = held_calls.front();
      if (call.wait && call.fence->GetCompletedValue() < call.value) break;
      Check(SUCCEEDED((call.wait ? original_wait : original_signal)(call.context.Get(), call.fence.Get(), call.value)), "a held call on the card");
      moved = call.context;
      held_calls.pop_front();
    }
    if (moved) moved->Flush();
  }
}

// The fence's ID3D11Fence::CreateSharedHandle (slot 7 of d3d11_3.h's ID3D11FenceVtbl), counted, the
// `fail_share_at`-th call failed (0: none).
using ShareCall = HRESULT(STDMETHODCALLTYPE*)(ID3D11Fence*, const SECURITY_ATTRIBUTES*, DWORD, LPCWSTR, HANDLE*);
constexpr size_t SHARE_SLOT = 7;
ShareCall original_share = nullptr;
unsigned fail_share_at = 0;
unsigned share_calls = 0;
HRESULT STDMETHODCALLTYPE TestCreateSharedHandle(ID3D11Fence* fence, const SECURITY_ATTRIBUTES* attributes, DWORD access, LPCWSTR name,
                                                 HANDLE* handle) {
  if (++share_calls == fail_share_at) {
    *handle = nullptr;
    return E_OUTOFMEMORY;
  }
  return original_share(fence, attributes, access, name, handle);
}

// `object`'s vtable entry `slot` replaced by `hook`; the entry it had.
void* PatchSlot(void* object, size_t slot, void* hook) {
  void** vtable = *static_cast<void***>(object);
  DWORD protection = 0;
  Check(VirtualProtect(&vtable[slot], sizeof(void*), PAGE_READWRITE, &protection) != FALSE, "vtable writable");
  void* original = std::exchange(vtable[slot], hook);
  VirtualProtect(&vtable[slot], sizeof(void*), protection, &protection);
  return original;
}

bool SlotHooked(ID3D11DeviceContext4* context, size_t slot, FenceCall hook) {
  return (*reinterpret_cast<void***>(context))[slot] == reinterpret_cast<void*>(hook);
}
bool ContextHooked(ID3D11DeviceContext4* context) {
  return SlotHooked(context, SIGNAL_SLOT, &TestSignal) && SlotHooked(context, WAIT_SLOT, &TestWait);
}

// The context's Signal and Wait through the test's. On the card the runtime writes entries of the context's vtable again (one
// of the two alone, seen 12-22), and a call past these hooks would leave the held order: each slot is looked at by itself, as
// a hook taken for the original would call itself.
void HookContext(ID3D11DeviceContext4* context) {
  const std::unique_lock lock(held_mutex);
  for (const auto& [slot, hook, original] :
       {std::tuple{SIGNAL_SLOT, &TestSignal, &original_signal}, std::tuple{WAIT_SLOT, &TestWait, &original_wait}}) {
    if (SlotHooked(context, slot, hook)) continue;
    std::printf("  the context's slot %zu hooked%s\n", slot, *original != nullptr ? " again (the runtime wrote it)" : "");
    *original = reinterpret_cast<FenceCall>(PatchSlot(context, slot, reinterpret_cast<void*>(hook)));
  }
}

// The helper answered the empty set that says one follows.
bool EmptySetAnswered() {
  const auto& shared = *bridge_api::bridge.shared;
  return shared.color == 0 && shared.fence == 0 && shared.set_exchange == 1 && shared.done_value == shared.value;
}

BOOL WINAPI TestAssignProcessToJobObject(HANDLE job, HANDLE process) {
  // The helper's only: its rescue is made inside the job (TestCreateProcessW).
  Check(child_witness == nullptr && DuplicateHandle(GetCurrentProcess(), process, GetCurrentProcess(), &child_witness, SYNCHRONIZE, FALSE, 0),
        "retain child witness, the only process assigned");
  return fail_assign ? FALSE : AssignProcessToJobObject(job, process);
}

DWORD WINAPI TestResumeThread(HANDLE thread) {
  if (fail_resume) {
    SetLastError(ERROR_ACCESS_DENIED);
    return static_cast<DWORD>(-1);
  }
  return ResumeThread(thread);
}

BOOL WINAPI TestDuplicateHandle(HANDLE source_process, HANDLE source, HANDLE target_process, HANDLE* target,
                               DWORD access, BOOL inherit, DWORD options) {
  const bool transfer = source_process == GetCurrentProcess() && target_process != GetCurrentProcess()
                        && (options & DUPLICATE_CLOSE_SOURCE) != 0;
  if (transfer && helper_writes_during_transfer) {
    // The helper writes its own fields whenever it likes: here, in the middle of Prepare making a set.
    auto* shared = bridge_api::bridge.shared;
    shared->ready = 1;
    ++shared->rt_device;
    shared->rt_compact_ok = 77;
    strcpy_s(shared->status, "written by the helper during Prepare");
  }
  if (transfer && std::exchange(watch_old_set, false)) {
    old_set_gone = EmptySetAnswered();
  }
  if (end_helper_at_transfer != 0 && transfer && ++transfer_calls == end_helper_at_transfer) {
    // The helper ends in the middle of Prepare making a set: this transfer and every later one fails by itself.
    TerminateProcess(target_process, 1);
    WaitForSingleObject(target_process, END_LIMIT);
  }
  if (fail_transfer_at != 0 && transfer && (++transfer_calls == fail_transfer_at || (fail_later_transfers && transfer_calls > fail_transfer_at))) {
    CloseHandle(source); // Match DUPLICATE_CLOSE_SOURCE even on failure.
    *target = nullptr;
    SetLastError(ERROR_NOT_ENOUGH_MEMORY);
    return FALSE;
  }
  return fail_duplicate ? FALSE : DuplicateHandle(source_process, source, target_process, target, access, inherit, options);
}

HANDLE WINAPI TestCreateEventW(LPSECURITY_ATTRIBUTES attributes, BOOL manual, BOOL state, LPCWSTR name) {
  return (fail_stop_event && name == nullptr) ? nullptr : CreateEventW(attributes, manual, state, name);
}

BOOL WINAPI TestCreateProcessW(LPCWSTR application, LPWSTR command, LPSECURITY_ATTRIBUTES process_attributes,
                              LPSECURITY_ATTRIBUTES thread_attributes, BOOL inherit, DWORD flags, LPVOID environment,
                              LPCWSTR directory, LPSTARTUPINFOW startup, LPPROCESS_INFORMATION information) {
  const bool rescue = command != nullptr && std::wcsstr(command, L" rescue ") != nullptr;
  if (rescue && (flags & EXTENDED_STARTUPINFO_PRESENT) != 0 && refuse_rescue_job_list.exchange(false)) {
    SetLastError(ERROR_ACCESS_DENIED);
    return FALSE;
  }
  ++processes_created;
  const BOOL created = CreateProcessW((helper_copy.empty() || rescue) ? application : helper_copy.c_str(), command, process_attributes, thread_attributes, inherit, flags, environment,
                                      directory, startup, information);
  if (created && rescue) {
    HANDLE witness = nullptr;
    BOOL in_job = FALSE;
    Check(rescue_witness.load() == nullptr && (flags & CREATE_SUSPENDED) == 0
              && DuplicateHandle(GetCurrentProcess(), information->hProcess, GetCurrentProcess(), &witness,
                                 SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, 0)
              && IsProcessInJob(information->hProcess, bridge_api::bridge.job, &in_job),
          "retain rescue witness, not suspended");
    rescue_made_in_job.store(in_job != FALSE);
    rescue_witness.store(witness);
  }
  return created;
}

BOOL WINAPI TestGetExitCodeProcess(HANDLE process, LPDWORD code) {
  if (fake_still_active.exchange(false)) {
    *code = STILL_ACTIVE;
    return TRUE;
  }
  if (fail_exit_read.exchange(false)) {
    SetLastError(ERROR_ACCESS_DENIED);
    return FALSE;
  }
  return GetExitCodeProcess(process, code);
}

void CheckClosed() {
  const auto& bridge = bridge_api::bridge;
  Check(bridge.mapping == nullptr && bridge.shared == nullptr && bridge.cluster_mapping == nullptr && bridge.cluster_data == nullptr
            && bridge.light_mapping == nullptr && bridge.light_data == nullptr
            && bridge.request == nullptr && bridge.done == nullptr && bridge.process == nullptr && bridge.job == nullptr
            && bridge.watcher == nullptr && bridge.watcher_stop == nullptr && bridge.watchdog.recovery == nullptr
            && bridge.watchdog.retired.empty() && bridge.watchdog.waited.load() == 0 && !bridge.fence,
        "all IPC, process, thread and fence ownership released");
  if (child_witness != nullptr) {
    // StopSession waits 5 s for the helper's end, else says it still ends (dlaa_bridge.hpp); under load
    // the end can come later than that, so the end itself gets END_LIMIT (R-2322 Y29, d7he S2: a 0 ms wait here
    // failed a delayed-warm start).
    const bool ended = WaitForSingleObject(child_witness, 0) == WAIT_OBJECT_0;
    const unsigned said_still_ending = still_ending_lines.exchange(0);
    Check(ended || said_still_ending != 0, "StopSession waited for the helper (or said it still ends)");
    const ULONGLONG waited_from = GetTickCount64();
    Check(WaitForSingleObject(child_witness, END_LIMIT) == WAIT_OBJECT_0, "child process has actually terminated");
    if (!ended) std::printf("  the helper ended %llu ms after StopSession's 5 s wait ran out (it said it still ends)\n", GetTickCount64() - waited_from);
    CloseHandle(child_witness);
    child_witness = nullptr;
  }
  // The watcher ended it (the unload) or it ended by itself; the end of a terminated process can come a moment later.
  if (const HANDLE rescue = rescue_witness.exchange(nullptr); rescue != nullptr) {
    Check(WaitForSingleObject(rescue, END_LIMIT) == WAIT_OBJECT_0, "the rescue has ended");
    CloseHandle(rescue);
  }
}

// Every device's adapter: the fastest hardware one (ATN 2026-12-01, 12-22: what is the graphics card's runs there).
ComPtr<IDXGIAdapter1> TestAdapter() {
  ComPtr<IDXGIFactory6> factory;
  ComPtr<IDXGIAdapter1> adapter;
  Check(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))), "DXGI factory");
  DXGI_ADAPTER_DESC1 description = {};
  Check(SUCCEEDED(factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter)))
            && SUCCEEDED(adapter->GetDesc1(&description)) && (description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) == 0,
        "a hardware adapter");
  return adapter;
}

ComPtr<ID3D12Device> MakeHelperDevice() {
  ComPtr<ID3D12Device> device;
  Check(SUCCEEDED(D3D12CreateDevice(TestAdapter().Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))), "helper D3D12 device");
  return device;
}

// A wait of the game's queue that the test itself ends: a fence of another device and the game's view of it, as a GPU seconds behind.
struct Gate {
  ComPtr<ID3D12Device> device = MakeHelperDevice();
  ComPtr<ID3D12Fence> fence;
  ComPtr<ID3D11Fence> for_game;

  explicit Gate(ID3D11Device5* game) {
    HANDLE handle = nullptr;
    Check(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_SHARED, IID_PPV_ARGS(&fence)))
              && SUCCEEDED(device->CreateSharedHandle(fence.Get(), nullptr, GENERIC_ALL, nullptr, &handle))
              && SUCCEEDED(game->OpenSharedFence(handle, IID_PPV_ARGS(&for_game))),
          "the gate");
    CloseHandle(handle);
  }
};

ComPtr<ID3D11Device> MakeGameDevice(ID3D11DeviceContext** context) {
  ComPtr<ID3D11Device> device;
  Check(SUCCEEDED(D3D11CreateDevice(TestAdapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr,
                                    context)),
        "a D3D11 device on the GPU");
  return device;
}

// The helper's exe in its rescue mode ("<game pid> rescue <LUID low> <LUID high>" and a "<handle> <value>" for each set,
// as dlaa_helper/main.cpp): the game's handles taken from it, the production sets (RescueSet; its late line is the helper's
// log's, which the stub has not). RENODX_TW_TEST_RESCUE_REMOVE_MS: its device removed that many ms after its start (a GPU
// reset during its wait), for real: ID3D12Device5::RemoveDevice on this process's own device, which has no GPU work, so no
// hang and no driver reset; nothing but its fences is touched, and the process ends with it.
int RescueStub(int argc, char** argv) {
  const HANDLE game = OpenProcess(PROCESS_DUP_HANDLE | SYNCHRONIZE, FALSE, std::strtoul(argv[1], nullptr, 10));
  const ComPtr<ID3D12Device> device = MakeHelperDevice();
  if (char remove_ms[16] = {}; GetEnvironmentVariableA("RENODX_TW_TEST_RESCUE_REMOVE_MS", remove_ms, sizeof(remove_ms)) != 0) {
    std::thread([device, milliseconds = std::strtoul(remove_ms, nullptr, 10)] {
      Sleep(milliseconds);
      ComPtr<ID3D12Device5> removable;
      Check(SUCCEEDED(device.As(&removable)), "a device that can be removed");
      removable->RemoveDevice();
    }).detach();
  }
  const HANDLE moved = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  bool freed = game != nullptr && moved != nullptr;
  for (int index = 5; game != nullptr && moved != nullptr && index + 1 < argc; index += 2) {
    ComPtr<ID3D12Fence> fence;
    HANDLE shared_fence = nullptr;
    HRESULT error = E_FAIL;
    if (DuplicateHandle(game, reinterpret_cast<HANDLE>(static_cast<uintptr_t>(std::strtoull(argv[index], nullptr, 10))),
                        GetCurrentProcess(), &shared_fence, 0, FALSE, DUPLICATE_SAME_ACCESS)
        && SUCCEEDED(device->OpenSharedHandle(shared_fence, IID_PPV_ARGS(fence.GetAddressOf())))
        && twattila::dlaa_helper::RescueSet(fence.Get(), moved, game, std::strtoull(argv[index + 1], nullptr, 10), freed,
                                            [](uint64_t) {}, &error)) continue;
    // The game ended: nothing left to free.
    if (error == S_OK) break;
    freed = false;
  }
  return static_cast<int>(freed ? bridge_api::HELPER_EXIT_DONE : bridge_api::HELPER_EXIT_RESCUE_SIGNAL);
}

// The fake helper: the real PID-based IPC contract, a D3D12 queue, and bridge v30's reading of the set's fence
// at each request and between them. It ends with its job or by its parent.
int HelperStub(char** argv) {
  const std::wstring name = L"Local\\RenoDX_TW_DLAA_" + std::to_wstring(std::strtoul(argv[1], nullptr, 10));
  HANDLE mapping = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, name.c_str());
  HANDLE done = OpenEventW(EVENT_MODIFY_STATE, FALSE, (name + L"_done").c_str());
  HANDLE request = OpenEventW(SYNCHRONIZE, FALSE, (name + L"_request").c_str());
  Check(mapping != nullptr && done != nullptr && request != nullptr, "helper opens IPC");
  auto* shared = static_cast<bridge_api::Shared*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(bridge_api::Shared)));
  Check(shared != nullptr, "helper maps shared block");
  check_status = &shared->status;
  if (GetEnvironmentVariableW(L"RENODX_TW_TEST_STUB_DIES", nullptr, 0) != 0) {
    strcpy_s(shared->status, "stub: no device");
    return static_cast<int>(bridge_api::HELPER_EXIT_NO_D3D11);
  }
  // A helper of an older bridge: a block newer than it is refused before any other field is read (main.cpp).
  if (wchar_t version[8] = {}; GetEnvironmentVariableW(L"RENODX_TW_TEST_STUB_VERSION", version, static_cast<DWORD>(std::size(version))) != 0
                               && shared->version > std::wcstoul(version, nullptr, 10)) {
    return static_cast<int>(bridge_api::HELPER_EXIT_VERSION);
  }
  ComPtr<ID3D12Device> device;
  ComPtr<ID3D12CommandQueue> queue;
  if (GetEnvironmentVariableW(L"RENODX_TW_TEST_STUB_DEVICE", nullptr, 0) != 0) {
    device = MakeHelperDevice();
    const D3D12_COMMAND_QUEUE_DESC desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
    Check(SUCCEEDED(device->CreateCommandQueue(&desc, IID_PPV_ARGS(&queue))), "helper queue");
  }
  shared->ready = 1;
  SetEvent(done);
  ComPtr<ID3D12Fence> fence;
  uint32_t opened_generation = 0;
  bool fenceless = false;
  for (;;) {
    const DWORD woken = WaitForSingleObject(request, 100);
    if (fence) {
      shared->fence_generation = opened_generation;
      shared->fence_completed = (fenceless ? UINT64_MAX : fence->GetCompletedValue());
    }
    if (woken != WAIT_OBJECT_0) continue;
    if (shared->generation != 0 && shared->color == 0) {
      // Another anti-aliasing took over (Release): answered, nothing signalled.
      shared->evaluated = 0;
      shared->done_value = shared->value;
      SetEvent(done);
      continue;
    }
    // An evaluation through the production call (bridge_api::Evaluate clears rt_request): its mode in the preset.
    // A trace through the production call (bridge_api::TraceScene writes 1) is a healthy one.
    const uint32_t asked = (shared->rt_request != 0 ? shared->rt_request : shared->preset);
    const uint32_t mode = (asked == 1 ? HEALTHY : asked);
    if (mode != HEALTHY && mode != EXITS_AFTER_ANSWER && mode != STUCK_AFTER_ANSWER && mode != SILENT && mode != FENCELESS && mode != LATE
        && mode != NO_RESULT) {
      return 0;
    }
    if (shared->generation != opened_generation) {
      Check(device != nullptr, "a set for a helper started with its device (StartReady WITH_DEVICE)");
      fence.Reset();
      Check(SUCCEEDED(device->OpenSharedHandle(reinterpret_cast<HANDLE>(static_cast<uintptr_t>(shared->fence)),
                                               IID_PPV_ARGS(fence.GetAddressOf()))), "helper opens the set's fence");
      opened_generation = shared->generation;
    }
    if (mode == SILENT) continue;
    const uint64_t value = shared->value;
    if (mode == FENCELESS) {
      fenceless = true;
      shared->evaluated = 0;
      shared->done_value = value;
      SetEvent(done);
      continue;
    }
    if (mode == LATE) Sleep(bridge_api::OPEN_FIRST_MS + 1500);
    shared->evaluated = (mode == NO_RESULT ? 0u : 1u);
    shared->done_value = value + 1;
    SetEvent(done);  // The CPU answer comes before the GPU work, as the real helper's queued ray tracing.
    if (mode == EXITS_AFTER_ANSWER) {
      Sleep(100);
      return 0;
    }
    if (mode == HEALTHY || mode == LATE || mode == NO_RESULT) {
      Sleep(100);
      // The game's signal, sent before its request, is there before the card is asked to wait for it.
      Check(Reached([&] { return fence->GetCompletedValue() >= value; }), "the game's signal arrives");
      Check(SUCCEEDED(queue->Wait(fence.Get(), value)), "helper waits for game input");
      Check(SUCCEEDED(queue->Signal(fence.Get(), value + 1)), "helper signals completion");
    }
  }
}

struct Game {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11Device5> device5;
  ComPtr<ID3D11DeviceContext> context;
  ComPtr<ID3D11DeviceContext4> context4;
  uint64_t tail_value = 0;
  ComPtr<ID3D11Fence> tail;

  // A signal queued after everything so far: reached only once the game's GPU got past every wait before it.
  void QueueTail() {
    if (original_signal != nullptr) HookContext(context4.Get());  // --real: none installed, the card itself waits
    Check(SUCCEEDED(context4->Signal(tail.Get(), ++tail_value)), "tail signal");
    context->Flush();
  }
  bool TailReached() const {
    return Reached([this] { return tail->GetCompletedValue() >= tail_value; });
  }
};

// The helper up: its `done` at its ready, or its end.
void HelperReady() {
  const std::array<HANDLE, 2> ready_or_end = {bridge_api::bridge.done, bridge_api::bridge.process};
  const bool ready = WaitForMultipleObjects(2, ready_or_end.data(), FALSE, END_LIMIT) == WAIT_OBJECT_0 && bridge_api::bridge.shared->ready == 1;
  if (!ready) std::fprintf(stderr, "  the fake helper's last word: %s\n", bridge_api::bridge.shared->status);
  Check(ready, "fake helper ready");
}

// WITH_DEVICE: the helper makes its D3D12 device before it is ready, for the cases that ask it something: seconds on a loaded
// PC, which the first request's OPEN_FIRST_MS would else count as an opening. Without: the cases that count its handles.
constexpr bool WITH_DEVICE = true;
void StartReady(const Game& game, const char* what, bool with_device = false) {
  SetEnvironmentVariableW(L"RENODX_TW_TEST_STUB_DEVICE", with_device ? L"1" : nullptr);
  Check(bridge_api::internal::Start(game.device.Get()), what);
  SetEnvironmentVariableW(L"RENODX_TW_TEST_STUB_DEVICE", nullptr);
  Check(bridge_api::bridge.shared->version == bridge_api::VERSION
            && bridge_api::bridge.shared->metres_per_unit == bridge_api::bridge.metres_per_unit,
        "the block starts at this bridge's version with the game's unit (v33)");
  HelperReady();
}

bool RequestAs(const Game& game, bridge_api::RequestKind kind, uint32_t mode) {
  HookContext(game.context4.Get());
  const bool evaluated = bridge_api::internal::Request(game.context.Get(), kind, [&](bridge_api::Shared* shared) { shared->rt_request = mode; });
  // Ended here (its device and any wait with it), not later: nothing of the test may leave a wait on the card.
  Check(ContextHooked(game.context4.Get()), "the context kept its hooks during a request");
  return evaluated;
}

using tw_test::ReadHelperLog;

// The real helper (build.ps1's renodx-tw-dlaa64.exe next to this exe, with nvngx_dlss.dll, nvngx_dlssd.dll and
// D3D12\D3D12Core.dll) started by the production bridge at 4K on the GPU, one helper process a start (PKG-A S4, GA4's
// harness): `cold` starts whose first request comes at once (it waits for the warm's rest), `warm` starts whose first
// request comes after a 4 s lead (the PT battle starts' 1.4-3.3 s), with ray tracing alone and Ray Reconstruction alone
// among them (once every 4 of them, at least once: the serial reference), then one start each: a warm no request follows
// (released after IDLE_RELEASE), two sets published at once, a DLSS-only set followed by one with the guides and ray
// tracing (made side by side for the new set); `remakes` times each: a trace request 12 s and 22 s after the first (both
// went idle, made side by side again) and a cold start after 12 s quiet; then FSR chosen, RENODX_TW_REPLAYABLE, the
// game's (first_answer_ms 0: its requests skipped while the helper warms ahead, then answered). Each start's helper log
// is read after the helper ended: no failed or refused open, no removed device, the opens and warm lines expected.
// `delayed` (khc4 P4) instead: three starts with the helper's warm-ahead 25 s late (RENODX_TW_TEST_WARM_DELAY_MS): the
// game's goes on unanswered and is answered after it, a harness's waits for it, and the answers' own 20 s wait (the
// bridge before READY_WARMING) leaves the helper off. `old_hosts` (R-2322 Y1) instead: older addons' blocks, each with a
// trace, a Light Bounce and a reflections request: the helper lives through them (without the zeros after the view, both v20
// builds of 12-20 faulted at rt_di_flags), those before MASKS_VERSION get no reflections, the later ones the cube's; then
// this addon's block with the game's environment: the cube's size, count and refusal (Start::cube); then without it:
// RT_REFLECTION_WHOLE refused on its R8_UNORM specular occlusion, said once (Start::r8_whole, R-2322 Y19). `sky_map` instead: the
// sky's map in the paths alone, on D3D12's debug layer, which must stay silent: the bake's barriers (Start::sky_map, R-2383).
// `fill_order` instead: reflections asked before the Light Bounce, the bounce
// fills the light cache (Start::reflections_first, R-3547).
// `narrow` (R-2783) instead: one start on D3D12's debug layer with the set's colour, and the picture before what is see-through, in
// R11G11B10F (Start::narrow): not one message of the layer about what the helper does with them (layer_lines: its one notice apart).
int RealHelper(unsigned cold, unsigned warm, unsigned remakes, bool delayed, bool old_hosts, bool narrow = false, bool sky_map = false,
               bool fill_order = false) {
  reshade::internal::get_reshade_module_handle(GetModuleHandleW(nullptr));
  // The starts' groups for the card's ticket (TakeCard): a start leaves nothing on the card, so another ticket can come between two.
  constexpr double STARTS_VIDEO_GB = 6.0;
  constexpr double STARTS_RAM_GB = 5.0;
  if (delayed) {
    TakeCard("late warm-ahead", STARTS_VIDEO_GB, STARTS_RAM_GB);
  } else if (narrow) {
    TakeCard("narrow colour", STARTS_VIDEO_GB, STARTS_RAM_GB);
  } else if (sky_map) {
    TakeCard("sky map", STARTS_VIDEO_GB, STARTS_RAM_GB);
  } else if (old_hosts) {
    TakeCard("older blocks without rays", 3.0, 2.5);
  } else {
    TakeCard("starts", STARTS_VIDEO_GB, STARTS_RAM_GB);
  }
  Game game;
  const auto make_device = [&game] {
    Check(SUCCEEDED(D3D11CreateDevice(TestAdapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                                      game.device.GetAddressOf(), nullptr, game.context.GetAddressOf()))
              && SUCCEEDED(game.device.As(&game.device5)) && SUCCEEDED(game.context.As(&game.context4))
              && SUCCEEDED(game.device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&game.tail))),
          "the game's D3D11 device on the GPU");
  };
  make_device();
  auto& bridge = bridge_api::bridge;
  using Clock = std::chrono::steady_clock;
  const auto ms_since = [](Clock::time_point start) {
    return static_cast<long>(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count());
  };
  // The number after `text`'s first place in `log` (-1: not there).
  const auto number_after = [](const std::string& log, const char* text) -> long {
    const size_t found = log.find(text);
    return (found == std::string::npos) ? -1 : std::strtol(log.c_str() + found + std::strlen(text), nullptr, 10);
  };
  struct Start {
    const char* name;
    bool guides = true;
    bool ray_tracing = true;
    uint32_t upscaler = bridge_api::UPSCALER_DLSS;
    DWORD lead_ms = 0;
    bool request = true;
    bool second_set = false;   // a second set (2560 x 1440) published right after the first
    bool replayable = false;
    bool idle_release = false;  // no request: the warm let go after IDLE_RELEASE
    // The first set DLSS's alone (nothing to warm) with its request, then one with the guides and ray tracing: its request
    // makes both side by side.
    bool upgrade = false;
    // A trace request after the first, both idle past IDLE_RELEASE, then a trace request: both made side by side again.
    bool idle_trace = false;
    // idle_trace's wait between its two trace requests (IDLE_RELEASE's 10 s and the helper's 1 s wakes in it).
    DWORD idle_ms = 12000;
    // Nothing at all for this long before the set, the last start's helper gone: a cold start after a quiet PC, the remake's
    // control (1534.2).
    DWORD quiet_ms = 0;
    // The bridge's: a harness's (END_LIMIT) waits for the warm-ahead, the game's (0) goes on while it runs, 20000 is the
    // answers' own wait (the bridge before READY_WARMING: a warm-ahead past it leaves the helper off).
    DWORD first_answer_ms = END_LIMIT;
    DWORD warm_delay_ms = 0;  // RENODX_TW_TEST_WARM_DELAY_MS: the helper's warm-ahead that much later
    // RENODX_TW_TEST_BRIDGE_VERSION (R-2322 Y1): the helper reads the block as this older addon's, its view that version's
    // size; a trace, a Light Bounce and a reflections request (the cube's fields set) follow the first request.
    uint32_t bridge_version = 0;
    // R-2322 Y5: the set with the game's environment (PrepareOptions::environment, a 1024 cube); after a trace, reflections
    // requests with a cube of 256 (count 1, then 2: copied again), 128 (a new cube), 1024 (the campaign map's, taken), 2048 (more than
    // the add-on's slices: refused) and 256 again (still refused, not said again).
    bool cube = false;
    // R-2322 Y19 / Y24: the set without the environment (its specular occlusion R8_UNORM); after a trace, two reflections
    // requests with RT_REFLECTION_WHOLE and RT_REFLECTIONS_RAW, no cube: kept, the bit would run the whole form (Ray
    // Reconstruction the one denoiser), so the form that ran tells a refusal from its log line alone.
    bool r8_whole = false;
    // R-2783: PrepareOptions::color_format R11G11B10F with RR_EXTRA_COLOR_BEFORE; two frames of a trace, a path-traced Light Bounce (it
    // reads last frame's colour) and Ray Reconstruction with that picture.
    bool narrow = false;
    // R-2383 3A, R-3362: after a trace, Light Bounces with Path-Traced Ambient and the sky's forms (RT_RESTIR_SKY_FORM_SHIFT) over a
    // floor that sees the sky alone, the sun texture's cube another colour in some, the game's sky cube sent with some (a set without
    // the reflections): the floor has each frame's own sky, NVIDIA's form without a cube is Game's Look, the map is made once, each new
    // form said, the light cache started anew with it, no pass refused. Then a set with the reflections and the fog's cube, and one without
    // again: the asked fog lies in the sky of that very frame (L-5), a reflections request between two Light Bounces leaves it there (L-6),
    // and without its cube it is left out (L-7).
    bool sky_map = false;
    // R-3547: Ryse's, Divinity 2's and Tales' order: 16 frames of a trace, reflections without a light and a path-traced Light Bounce
    // over one surface (base colour 0.5, light 0.25, no sun: its shade 0.5). From the 8th on with Path-Traced Ambient, whose first
    // frame has the helper read back and log what it learned.
    bool reflections_first = false;
    uint32_t cache_flags = 0;  // reflections_first's on both requests: RT_PATH_SHARC, the paths' own light cache by default
  };
  std::vector<long> cold_blocks;
  std::vector<long> warm_blocks;
  std::vector<long> warmed_reconstruction;
  std::vector<long> warmed_scene;
  std::vector<long> alone_reconstruction;
  std::vector<long> alone_scene;
  std::vector<long> readies;
  // 1534.2 (fx16_: ray tracing made again after the idle release 2.06 s against ~1.6 s at a start): the remakes against
  // their own start's warm, a percentage each, [0] after 12 s and [1] after 22 s (10 s after the release); and the warm of
  // a cold start after 12 s quiet.
  constexpr std::array<DWORD, 2> IDLE_WAITS = {12000, 22000};
  std::array<std::vector<double>, 2> remade_reconstruction;
  std::array<std::vector<double>, 2> remade_scene;
  std::vector<long> quiet_reconstruction;
  std::vector<long> quiet_scene;
  const ULONGLONG LATE_ANSWER_LIMIT = bridge_api::OPEN_BUDGET_MS + 10000;
  // The last start's textures leave the card with the context's next Flush (1.2 GB), so that it comes before the ticket goes. The device goes too:
  // a job that runs alone meanwhile can reset the card, which would take it along.
  const auto leave_card = [&] {
    game.context->ClearState();
    game.context->Flush();
    game = {};
    FreeCard();
  };
  const auto run = [&](const Start& start) {
    if (start.quiet_ms != 0) {
      leave_card();
      Sleep(start.quiet_ms);
      TakeCard("starts after quiet", STARTS_VIDEO_GB, STARTS_RAM_GB);
      make_device();
    }
    SetEnvironmentVariableW(L"RENODX_TW_REPLAYABLE", start.replayable ? L"1" : nullptr);
    SetEnvironmentVariableW(L"RENODX_TW_TEST_WARM_DELAY_MS",
                            (start.warm_delay_ms != 0) ? std::to_wstring(start.warm_delay_ms).c_str() : nullptr);
    SetEnvironmentVariableW(L"RENODX_TW_TEST_BRIDGE_VERSION",
                            (start.bridge_version != 0) ? std::to_wstring(start.bridge_version).c_str() : nullptr);
    SetEnvironmentVariableW(L"RENODX_TW_D3D12_DEBUG", (start.narrow || start.sky_map) ? L"1" : nullptr);
    bridge_api::first_answer_ms = start.first_answer_ms;
    // A harness's wait shorter than the late warm-ahead: the first request unanswered, the helper off.
    const bool off = start.first_answer_ms != 0 && start.warm_delay_ms > start.first_answer_ms;
    const UINT width = start.second_set ? 2560 : 3840;
    const UINT height = start.second_set ? 1440 : 2160;
    const bool first_guides = start.guides && !start.upgrade;
    const bool first_ray_tracing = start.ray_tracing && !start.upgrade;
    // An older addon's block has the environment and its R16_FLOAT occlusion too: RT_REFLECTION_WHOLE is asked of each.
    // The sky's map without the reflections: its cube comes for the Light Bounce alone.
    Check(bridge_api::Prepare(game.device.Get(), 3840, 2160, first_guides, first_ray_tracing, DXGI_FORMAT_UNKNOWN, first_ray_tracing && !start.sky_map, start.upscaler,
                              bridge_api::FG_BACKEND_DLSS, (start.narrow ? 1u << bridge_api::RR_EXTRA_COLOR_BEFORE : 0u), false,
                              {.color_format = (start.narrow ? DXGI_FORMAT_R11G11B10_FLOAT : DXGI_FORMAT_R16G16B16A16_FLOAT),
                               .environment = start.cube || start.sky_map || start.bridge_version != 0}),
          "the set published (the helper started)");
    // An add-on older than the cut-outs' own masks (MASKS_VERSION) gets no rays: the helper says so, and answers the rest.
    const bool too_old_for_rays = start.bridge_version != 0 && start.bridge_version < bridge_api::MASKS_VERSION;
    const bool traced = start.ray_tracing && !too_old_for_rays;
    const auto read_log = ReadHelperLog;
    // The debug layer's lines in the helper's log, without its notice that a newer CheckFeatureSupport exists (#989): it comes with every
    // format (test/tw_rt_pt/gpu.hpp leaves it out too).
    const auto layer_lines = [](const std::string& text) {
      constexpr const char* MARK = "[TW ray tracing] D3D12: ";
      constexpr const char* NOTICE = "[TW ray tracing] D3D12: WARNING #989: ";
      std::vector<std::string> lines;
      for (size_t found = text.find(MARK); found != std::string::npos; found = text.find(MARK, found + 1)) {
        if (text.compare(found, std::strlen(NOTICE), NOTICE) != 0) lines.push_back(text.substr(found, text.find('\n', found) - found));
      }
      return lines;
    };
    if (start.second_set) {
      Check(bridge_api::Prepare(game.device.Get(), width, height, start.guides, start.ray_tracing, DXGI_FORMAT_UNKNOWN, start.ray_tracing, start.upscaler),
            "a second set at once");
    }
    const auto prepared = Clock::now();
    Reached([&] { return bridge.shared->ready != 0; }, bridge.process);
    std::printf("  %s: ready after %ld ms\n", start.name, ms_since(prepared));
    // READY_WARMED already when its warm-ahead was quick.
    if (const uint32_t value = bridge.shared->ready;
        value != bridge_api::READY_WARMING && value != bridge_api::READY_WARMED) {
      Check(false, "the helper ready (warming ahead or warmed)");
    }
    const auto ready = Clock::now();
    const uint32_t device_before = bridge.shared->rt_device;
    long released_ms = -1;
    if (start.idle_release) {
      // Ray tracing's release counts its device (rt_device), in the same idle wake as Ray Reconstruction's, after it.
      Reached([&] { return bridge.shared->rt_device != device_before; }, bridge.process);
      released_ms = ms_since(ready);
      Reached([&] { return ReadHelperLog().find("Off for 10 s: its memory released") != std::string::npos; }, bridge.process);
      Sleep(500);
    }
    Sleep(start.lead_ms);
    long block_ms = -1;
    if (start.request) {
      const bridge_api::RayReconstruction reconstruction = {.world_to_view = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1},
                                                            .view_to_clip = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
      const auto get_past = [&] {
        // An opening's late answer first (the game's way): what it asked for has run then. Waited for until the bridge itself gives
        // up: a request sent over an opening is left out. `off`: the bridge gave up before, nothing opens.
        bridge.last_open_ms = 0;
        const bool answered = Reached([] { return bridge_api::PollOpening(); }, bridge.process, LATE_ANSWER_LIMIT);
        if (bridge.last_open_ms != 0) {
          std::printf("  %s: a late answer after %llu ms\n", start.name, static_cast<unsigned long long>(bridge.last_open_ms));
        }
        Check(off || (answered && !bridge.failed), "a late answer came");
        game.QueueTail();
        Check(game.TailReached(), "the game's GPU gets past the helper's work");
      };
      // The game's: skipped at once while the helper warms ahead (a frame apart), answered after it.
      unsigned skipped = 0;
      while (start.first_answer_ms == 0 && bridge.shared->ready == bridge_api::READY_WARMING
             && WaitForSingleObject(bridge.process, 0) == WAIT_TIMEOUT && ms_since(ready) < static_cast<long>(END_LIMIT)) {
        const auto asked = Clock::now();
        if (bridge_api::Evaluate(game.context.Get(), width, height, 0.f, 0.f, true, 0,
                                 start.guides ? &reconstruction : nullptr)) {
          // READY_WARMED came between the read above and the request.
          Check(bridge.shared->ready == bridge_api::READY_WARMED,
                "the game's request skipped while the helper warms ahead");
          get_past();
          break;
        }
        Check(ms_since(asked) < 100, "the game's request never waits for the warm-ahead");
        ++skipped;
        Sleep(16);
      }
      if (start.first_answer_ms == 0) {
        std::printf("  %s: %u requests skipped while the helper warmed ahead (%ld ms after ready)\n", start.name,
                    skipped, ms_since(ready));
        Check(start.warm_delay_ms == 0 || skipped != 0, "the game's requests skipped while the warm-ahead is late");
      }
      if (start.upgrade) {
        Check(bridge_api::Evaluate(game.context.Get(), width, height, 0.f, 0.f, true, 0, nullptr), "the DLSS set's request evaluated");
        get_past();
        Check(bridge_api::Prepare(game.device.Get(), 3840, 2160, start.guides, start.ray_tracing, DXGI_FORMAT_UNKNOWN, start.ray_tracing,
                                  start.upscaler),
              "the set with the guides and ray tracing published");
      }
      const auto asked = Clock::now();
      bool evaluated = bridge_api::Evaluate(game.context.Get(), width, height, 0.f, 0.f, true, 0, start.guides ? &reconstruction : nullptr);
      if (!evaluated && bridge_api::Opening()) {
        // The game's: past OPEN_FIRST_MS its frames go on without the helper until it answers, then the next one is asked.
        Reached([] {
          bridge_api::PollOpening();
          return !bridge_api::Opening();
        }, bridge.process, LATE_ANSWER_LIMIT);
        std::printf("  %s: the first request still opening after %lu ms, answered after %ld ms\n", start.name, bridge_api::OPEN_FIRST_MS, ms_since(asked));
        evaluated = bridge_api::Evaluate(game.context.Get(), width, height, 0.f, 0.f, true, 0, start.guides ? &reconstruction : nullptr);
      }
      Check(evaluated != off,
            "the first request evaluated (off: not)");
      block_ms = ms_since(asked);
      // The game's GPU gets past the helper's work, off too (the watcher ends the helper, the recovery signals).
      get_past();
      if (off) {
        const std::unique_lock lock(exit_line_mutex);
        std::printf("  %s: %ld ms: %s\n", start.name, block_ms, last_no_answer_line.c_str());
        Check(block_ms >= static_cast<long>(start.first_answer_ms) - 500
                  && last_no_answer_line.find(" in " + std::to_string(start.first_answer_ms) + " ms (off).")
                         != std::string::npos,
              "off after the bridge's whole wait");
      } else if (start.warm_delay_ms != 0 && start.first_answer_ms != 0) {
        Check(block_ms > 20000, "a harness's first answer waits for the late warm-ahead, past the answers' 20 s");
      }
      // A harness's request waits at most 3 s for the rays' making it started (R-748), the game's not at all (R-2611,
      // R-2918): a trace opens them once they are made. Whether they opened after the log's line `since`.
      const auto traced_until_opened = [&](const char* since) {
        return Reached([&] {
          bridge_api::TraceScene(game.context.Get(), {.flags = bridge_api::RT_SUN_SHADOWS, .width = width, .height = height});
          get_past();
          const std::string so_far = ReadHelperLog();
          const size_t found = so_far.find(since);
          return found != std::string::npos && so_far.find("Ray tracing opened in", found) != std::string::npos;
        }, bridge.process);
      };
      if (start.upgrade || (start.first_answer_ms == 0 && start.ray_tracing)) {
        Check(traced_until_opened(""), "the rays opened once made");
      }
      if (start.idle_trace) {
        // An empty scene's trace: its answer (traced or not) is what counts, the log says the rest.
        const bridge_api::TraceRequest trace = {.flags = bridge_api::RT_SUN_SHADOWS, .width = width, .height = height};
        bridge_api::TraceScene(game.context.Get(), trace);
        get_past();
        Sleep(start.idle_ms);
        Check(traced_until_opened("Opened side by side (after 10 s idle): "), "the rays opened again once made");
      }
      if (start.bridge_version != 0 || start.cube || start.r8_whole || start.reflections_first) {
        // Their first request for a form makes its own pipelines before it answers, for longer than a harness's 20 s when NVIDIA's
        // shader cache is cold (RT_REFLECTION_WHOLE's twins, 12-24): asked the game's way from here, a late answer waited for.
        bridge_api::first_answer_ms = 0;
      }
      if (start.bridge_version != 0) {
        // Each kind's first request runs on the mapped block itself (a queued one on a whole copy): the Light Bounce's and
        // the reflections' read their fields there, an older addon's v37 fields past its view's end.
        bridge_api::TraceScene(game.context.Get(), {.flags = bridge_api::RT_SUN_SHADOWS, .width = width, .height = height});
        get_past();
        bridge_api::TraceBounce(game.context.Get(), {.frame = 1, .width = width, .height = height, .bounce_width = width / 2,
                                                     .bounce_height = height / 2, .scale = 2});
        get_past();
        bridge_api::TraceReflections(game.context.Get(), {.frame = 1, .width = width, .height = height,
                                                          .flags = bridge_api::RT_REFLECTIONS | bridge_api::RT_SPECULAR_OCCLUSION,
                                                          .reflection_flags = bridge_api::RT_REFLECTION_WHOLE, .environment_size = 256,
                                                          .environment_count = 1});
        get_past();
        Check(WaitForSingleObject(bridge.process, 0) == WAIT_TIMEOUT, "an older addon's helper alive after its paths requests");
        if (start.bridge_version >= 36) {
          // R-2382 (v39): NGX's Ultra Quality sizes are written for a block that has them, never into an older one's.
          constexpr bridge_api::RenderSizes UNTOUCHED = {.width = 0xFFFFu, .height = 0xFFFFu};
          for (auto& sizes : bridge.shared->render_sizes_ultra_quality) sizes = UNTOUCHED;
          bridge_api::AskRenderSizes(game.context.Get(), (1u << bridge_api::RENDER_SIZES_DLSS) | (1u << bridge_api::RENDER_SIZES_RR));
          get_past();
          Check(bridge.shared->render_sizes_known == 3u, "NGX's render sizes known for DLSS and Ray Reconstruction");
          for (uint32_t feature = 0; feature < bridge_api::RENDER_SIZES_FEATURES; ++feature) {
            const auto& performance = bridge.shared->render_sizes[feature][bridge_api::RENDER_SIZES_PERFORMANCE];
            const auto& ultra_quality = bridge.shared->render_sizes_ultra_quality[feature];
            std::printf("  %s: %s: Performance %u x %u, Ultra Quality %u x %u%s\n", start.name, (feature == bridge_api::RENDER_SIZES_RR) ? "RR" : "DLSS",
                        performance.width, performance.height, ultra_quality.width, ultra_quality.height,
                        (ultra_quality.width == UNTOUCHED.width) ? " (untouched)" : "");
            Check(performance.width == 1920 && performance.height == 1080, "the first modes' sizes where every block has them");
            Check((ultra_quality.width == UNTOUCHED.width) == (start.bridge_version < 39), "Ultra Quality's sizes for a v39 block alone");
          }
        }
      }
      if (start.cube) {
        bridge_api::TraceScene(game.context.Get(), {.flags = bridge_api::RT_SUN_SHADOWS, .frame = 1, .width = width, .height = height});
        get_past();
        uint32_t frame = 1;
        for (const auto& [size, count] : std::array<std::array<uint32_t, 2>, 6>{{{256, 1}, {256, 2}, {128, 3}, {1024, 4}, {2048, 5}, {256, 6}}}) {
          bridge_api::TraceReflections(game.context.Get(), {.frame = frame++, .width = width, .height = height,
                                                            .flags = bridge_api::RT_REFLECTIONS | bridge_api::RT_SPECULAR_OCCLUSION,
                                                            .reflection_flags = bridge_api::RT_REFLECTION_WHOLE, .environment_size = size,
                                                            .environment_count = count});
          get_past();
        }
        Check(WaitForSingleObject(bridge.process, 0) == WAIT_TIMEOUT, "the helper alive after the cube's requests");
      }
      if (start.narrow) {
        // A wrong view (the control's) is told once the set is open, or with the device it took along: no path reads it then, and the
        // count of messages below fails.
        const auto told = [&] { return !layer_lines(read_log()).empty(); };
        const bool opened = Reached([&] {
          bridge_api::TraceScene(game.context.Get(), {.flags = bridge_api::RT_SUN_SHADOWS, .width = width, .height = height});
          get_past();
          return told() || read_log().find("Ray tracing opened in") != std::string::npos;
        }, bridge.process);
        Check(opened, "the rays opened once made");
        bridge_api::TraceScene(game.context.Get(), {.flags = bridge_api::RT_SUN_SHADOWS, .width = width, .height = height});
        get_past();
        const bool refused = told();
        for (uint32_t frame = 1; frame <= 2 && !refused; ++frame) {
          bridge_api::TraceScene(game.context.Get(), {.flags = bridge_api::RT_SUN_SHADOWS, .frame = frame, .width = width, .height = height});
          get_past();
          bridge_api::TraceBounce(game.context.Get(), {.frame = frame, .width = width, .height = height, .bounce_width = width / 2,
                                                       .bounce_height = height / 2, .scale = 2, .path_flags = bridge_api::RT_PATH_TRACING, .guides = true});
          get_past();
          Check(bridge_api::Evaluate(game.context.Get(), width, height, 0.f, 0.f, false, 0, &reconstruction, nullptr,
                                     {.extra_written = 1u << bridge_api::RR_EXTRA_COLOR_BEFORE}),
                "Ray Reconstruction evaluated on the narrow set");
          get_past();
        }
        Check(refused || WaitForSingleObject(bridge.process, 0) == WAIT_TIMEOUT, "the helper alive after the narrow set's requests");
      }
      if (start.r8_whole) {
        bridge_api::TraceScene(game.context.Get(), {.flags = bridge_api::RT_SUN_SHADOWS, .frame = 1, .width = width, .height = height});
        get_past();
        for (uint32_t frame = 1; frame <= 2; ++frame) {
          bridge_api::TraceReflections(game.context.Get(), {.frame = frame, .width = width, .height = height,
                                                            .flags = bridge_api::RT_REFLECTIONS | bridge_api::RT_SPECULAR_OCCLUSION
                                                                     | bridge_api::RT_REFLECTIONS_RAW,
                                                            .reflection_flags = bridge_api::RT_REFLECTION_WHOLE});
          get_past();
        }
        Check(WaitForSingleObject(bridge.process, 0) == WAIT_TIMEOUT, "the helper alive after RT_REFLECTION_WHOLE on an R8_UNORM occlusion");
      }
      if (start.reflections_first) {
        const auto fill = [&](const bridge_api::Texture& texture, const std::array<float, 4>& value) {
          game.context->ClearUnorderedAccessViewFloat(texture.uav.Get(), value.data());
        };
        for (uint32_t frame = 1; frame <= 16; ++frame) {
          bridge_api::BeforeSharedWrites(game.context.Get());
          fill(bridge.rt_positions, {0.f, 0.f, 5.f, 5.f});
          fill(bridge.normals, {0.f, 1.f, 0.f, 0.f});
          fill(bridge.roughness, {1.f, 1.f, 1.f, 1.f});
          fill(bridge.diffuse_albedo, {0.5f, 0.5f, 0.5f, 1.f});
          fill(bridge.specular_albedo, {0.f, 0.f, 0.f, 1.f});
          fill(bridge.rt_light, {0.25f, 0.25f, 0.25f, 1.f});
          fill(bridge.rt_sun, {0.f, 0.f, 0.f, 0.f});
          bridge_api::TraceScene(game.context.Get(), {.flags = bridge_api::RT_SUN_SHADOWS, .frame = frame, .width = width, .height = height});
          get_past();
          bridge_api::TraceReflections(game.context.Get(), {.frame = frame, .width = width, .height = height,
                                                            .flags = bridge_api::RT_REFLECTIONS | bridge_api::RT_SPECULAR_OCCLUSION | start.cache_flags,
                                                            .guides = true});
          get_past();
          bridge_api::TraceBounce(game.context.Get(), {.frame = frame, .width = width, .height = height, .bounce_width = width / 2,
                                                       .bounce_height = height / 2, .scale = 2,
                                                       .path_flags = bridge_api::RT_PATH_TRACING | start.cache_flags
                                                                     | (frame >= 8 ? bridge_api::RT_PATH_AMBIENT : 0u),
                                                       .guides = true});
          get_past();
        }
        Check(WaitForSingleObject(bridge.process, 0) == WAIT_TIMEOUT, "the helper alive after reflections before the Light Bounce");
      }
      if (start.sky_map) {
        bridge_api::TraceScene(game.context.Get(), {.flags = bridge_api::RT_SUN_SHADOWS, .frame = 1, .width = width, .height = height});
        get_past();
        // A floor two metres under the eye in the picture's corner; the scene is empty, so every ray from it meets the sky alone.
        constexpr UINT FLOOR = 512;
        std::vector<std::array<float, 4>> floor(size_t{FLOOR} * FLOOR);
        for (UINT y = 0; y < FLOOR; ++y) {
          for (UINT x = 0; x < FLOOR; ++x) {
            const float across = (static_cast<float>(x) - 256.f) * 0.01f;
            const float away = 3.f + (static_cast<float>(FLOOR - y) * 0.01f);
            floor[(size_t{y} * FLOOR) + x] = {across, -2.f, away, std::sqrt((across * across) + 4.f + (away * away))};
          }
        }
        const D3D11_BOX corner = {.right = FLOOR, .bottom = FLOOR, .back = 1};
        const auto write_floor = [&] {
          bridge_api::BeforeSharedWrites(game.context.Get());
          game.context->UpdateSubresource(bridge.rt_positions.texture.Get(), 0, &corner, floor.data(), FLOOR * 16, 0);
        };
        write_floor();
        D3D11_TEXTURE2D_DESC kept = {};
        bridge.rt_bounce.texture->GetDesc(&kept);
        Check(kept.Format == DXGI_FORMAT_R16G16B16A16_FLOAT, "the Light Bounce's texture has the format this test reads");
        kept.Usage = D3D11_USAGE_STAGING;
        kept.BindFlags = 0;
        kept.MiscFlags = 0;
        kept.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> staging;
        Check(SUCCEEDED(game.device->CreateTexture2D(&kept, nullptr, &staging)), "the Light Bounce's copy");
        // The game's scale, texel 4's w: the Game's Look has it, NVIDIA's form does not.
        constexpr float SCALE = 1.44f;
        // An open floor gets the game's own ambient from above in the Game's Look whatever its map holds (EnvReceiver takes the map's own
        // light out again), so a map a frame late shows under NVIDIA's form alone: the game's sky cube, here with one mean on the floor.
        // Its first picture has a battle's side, 256, the others the campaign map's.
        constexpr UINT SIDE = 1024;
        static const bool half_asked = GetEnvironmentVariableW(L"RENODX_TW_TEST_HALF_SKY", nullptr, 0) != 0;  // planted: half of the side asked
        Check(bridge.rt_environment.texture != nullptr, "the sky cube's texture there without the reflections");
        struct Asked {
          uint32_t form;
          float blue;       // of the game's own light from above
          uint32_t count;   // the sky cube's, 0: none sent
          float sky_blue;   // of that cube
          float fog;        // the light of a fog that hides half the sky at the far plane; 0: not asked
          bool lies;        // whether the set has the cube it needs
        };
        uint32_t frame = 1;
        uint32_t written = 0;
        const auto bounce = [&](const Asked& asked) {
          const bool picture = asked.form == 2 && asked.count != 0;
          const UINT side = ((asked.count == 1) ? 256 : SIDE);
          if (asked.count != 0 && asked.count != written) {
            std::vector<uint16_t> face(size_t{SIDE} * SIDE * 4);
            for (size_t channel = 0; const float value : {1.f, 1.5f, asked.sky_blue, 1.f}) {
              for (size_t texel = channel; texel < face.size(); texel += 4) face[texel] = DirectX::PackedVector::XMConvertFloatToHalf(value);
              ++channel;
            }
            // Each face's blue one more in its left half and one less in its right: a level floor sees the mean, a part of the faces does not.
            for (size_t texel = 0; texel < face.size() / 4; ++texel) {
              face[(texel * 4) + 2] = DirectX::PackedVector::XMConvertFloatToHalf(asked.sky_blue + (((texel % SIDE) < side / 2) ? 1.f : -1.f));
            }
            const D3D11_BOX used = {.right = side, .bottom = side, .back = 1};
            bridge_api::BeforeSharedWrites(game.context.Get());
            D3D11_TEXTURE2D_DESC cubes = {};
            bridge.rt_environment.texture->GetDesc(&cubes);
            for (UINT slice = 0; slice < cubes.ArraySize; ++slice) {
              game.context->UpdateSubresource(bridge.rt_environment.texture.Get(), slice, &used, face.data(), SIDE * 8, 0);
            }
            written = asked.count;
          }
          std::array<float, 4> above = {1.f, 1.5f, (picture ? asked.sky_blue : asked.blue), 1.f};
          if (asked.lies) {
            for (float& light : above) light = 0.5f * (light + asked.fog);  // the whole sky is the bare one here
          }
          std::array<std::array<float, 4>, 10> colours;
          colours.fill({0.5f, 0.75f, 1.f, 1.f});
          colours[1][3] = SCALE;
          colours[2] = {1.f, 1.5f, asked.blue, 1.f};
          colours[6] = {};  // rt_battle_fog.hlsli's numbers, a fog not asked too
          colours[7] = {asked.fog, asked.fog, asked.fog, 30.f};
          colours[8] = {0.f, 0.005f, 0.f, 0.5f};
          colours[9] = {1.f, 0.f, 1.f, 2.f};
          const D3D11_BOX box = {.left = 3, .right = 13, .bottom = 1, .back = 1};
          bridge_api::BeforeSharedWrites(game.context.Get());
          game.context->UpdateSubresource(bridge.rt_sun.texture.Get(), 0, &box, colours.data(), sizeof(colours), 0);
          Check(bridge_api::TraceBounce(game.context.Get(), {.frame = frame, .width = width, .height = height, .bounce_width = width / 2,
                                                             .bounce_height = height / 2, .scale = 2,
                                                             .path_flags = bridge_api::RT_PATH_TRACING | bridge_api::RT_PATH_AMBIENT | bridge_api::RT_PATH_KEPT_CUBE
                                                                           | bridge_api::RT_PATH_SHARC | ((asked.fog != 0.f) ? bridge_api::RT_REFLECTIONS_FOG : 0u),
                                                             .path_samples = 8,
                                                             .restir_flags = asked.form << bridge_api::RT_RESTIR_SKY_FORM_SHIFT,
                                                             .environment_size = ((asked.count != 0) ? ((half_asked && side == SIDE) ? side / 2 : side) : 0u), .environment_count = asked.count}),
                "the Light Bounce answered");
          game.context->CopyResource(staging.Get(), bridge.rt_bounce.texture.Get());
          get_past();
          D3D11_MAPPED_SUBRESOURCE mapped = {};
          Check(SUCCEEDED(game.context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "the Light Bounce read");
          std::array<double, 3> share = {};  // of the light the floor should have
          for (UINT y = 64; y < 192; ++y) {
            const auto* row = reinterpret_cast<const uint16_t*>(static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch));
            for (UINT x = 64; x < 192; ++x) {
              for (size_t channel = 0; channel < 3; ++channel) {
                share[channel] += DirectX::PackedVector::XMConvertHalfToFloat(row[(x * 4) + channel]) / (16384.0 * above[channel] * (picture ? 1.f : SCALE));
              }
            }
          }
          game.context->Unmap(staging.Get(), 0);
          std::printf("  %s: frame %u, form %u, cube %u, fog %.0f: %.4f %.4f %.4f of its sky\n", start.name, frame, asked.form, asked.count, asked.fog, share[0], share[1], share[2]);
          std::fflush(stdout);
          // 2 %: BC6U's ten-bit ends lie up to 3 % apart, so a sky of one colour is stored up to 1.5 % off; 131,072 paths' noise is .1 %.
          Check(std::ranges::all_of(share, [](double part) { return std::abs(part - 1.) <= 0.02; }), "the open floor has this frame's sky (2 %)");
          ++frame;
        };
        for (const Asked& asked : {Asked{1, 2.f, 0, 0.f}, {1, 2.f, 0, 0.f}, {1, 3.f, 0, 0.f}, {0, 3.f, 0, 0.f}, {1, 3.f, 0, 0.f},
                                   // NVIDIA's: no cube yet, one, another colour in that very frame, Game's Look between, none again.
                                   {2, 3.f, 0, 0.f}, {2, 3.f, 1, 2.f}, {2, 3.f, 2, 3.f}, {1, 3.f, 0, 0.f}, {2, 3.f, 2, 3.f}, {2, 3.f, 0, 0.f}}) {
          bounce(asked);
        }
        const auto next_set = [&](bool with_fog) {
          const size_t before = read_log().size();
          Check(bridge_api::Prepare(game.device.Get(), 3840, 2160, start.guides, true, DXGI_FORMAT_UNKNOWN, with_fog, start.upscaler, bridge_api::FG_BACKEND_DLSS, 0, false,
                                    {.environment = true, .fog_sky = with_fog}),
                "another set published");
          Check(Reached([&] {
            bridge_api::TraceScene(game.context.Get(), {.flags = bridge_api::RT_SUN_SHADOWS, .frame = frame, .width = width, .height = height});
            get_past();
            return read_log().find("Ray tracing opened in", before) != std::string::npos;
          }, bridge.process), "the rays opened for another set");
          write_floor();
          written = 0;
        };
        next_set(true);
        bounce({2, 3.f, 3, 3.f, 4.f, true});
        bounce({2, 3.f, 3, 3.f, 6.f, true});  // the numbers alone, the cube's count as before
        // A frame with reflections and no Light Bounce, whose request names neither the sky's form nor its fog.
        Check(bridge_api::TraceReflections(game.context.Get(), {.frame = frame++, .width = width, .height = height, .flags = bridge_api::RT_REFLECTIONS,
                                                                .environment_size = SIDE, .environment_count = 3}),
              "the reflections answered");
        get_past();
        bounce({2, 3.f, 3, 3.f, 6.f, true});
        bounce({2, 3.f, 3, 3.f});
        bounce({2, 3.f, 3, 3.f, 6.f, true});
        bounce({1, 3.f, 0, 0.f});
        next_set(false);
        bounce({2, 3.f, 4, 3.f, 6.f, false});
        Check(WaitForSingleObject(bridge.process, 0) == WAIT_TIMEOUT, "the helper alive after the sky map's requests");
      }
    } else if (!start.idle_release) {
      // The warm done before the unload ends the helper.
      Reached([&] { return ReadHelperLog().find("Warmed ahead (the helper's start): ") != std::string::npos; }, bridge.process);
    }
    bridge_api::Shutdown();
    CheckClosed();
    SetEnvironmentVariableW(L"RENODX_TW_REPLAYABLE", nullptr);
    SetEnvironmentVariableW(L"RENODX_TW_TEST_WARM_DELAY_MS", nullptr);
    SetEnvironmentVariableW(L"RENODX_TW_TEST_BRIDGE_VERSION", nullptr);
    SetEnvironmentVariableW(L"RENODX_TW_D3D12_DEBUG", nullptr);
    if (off) {
      // Its helper was ended unanswered: its log's lines are the control's, not checked.
      std::printf("PASS: real helper, %s: first request unanswered after %ld ms, the helper off\n", start.name,
                  block_ms);
      return;
    }
    const std::string log = ReadHelperLog();
    const auto has = [&](const char* text) { return log.find(text) != std::string::npos; };
    Check(tw_test::IsHelperLogOf(log), "the log is this run's own helper's");
    const bool reconstruction_wanted = start.guides && start.upscaler == bridge_api::UPSCALER_DLSS;
    // Before the failures below: a refused view can take the device along, and the control must fail here.
    if (start.narrow || start.sky_map) {
      const std::vector<std::string> messages = layer_lines(log);
      for (size_t index = 0; index < std::min<size_t>(messages.size(), 5); ++index) std::printf("  %s: %s\n", start.name, messages[index].c_str());
      std::printf("  %s: %zu messages of the debug layer\n", start.name, messages.size());
      Check(!has("no D3D12 debug layer"), "the debug layer there (D3D12\\d3d12SDKLayers.dll beside the helper)");
      Check(messages.empty(), start.narrow ? "the debug layer silent on an R11G11B10F colour" : "the debug layer silent on the sky's map and its fog");
    }
    for (const char* failure : {"no D3D12 device", "did not start", "Ray Reconstruction unavailable", "Ray Reconstruction needs", "could not be", "removed", "Fault ",
                                "Stopped", "failed"}) {
      if (has(failure)) std::fprintf(stderr, "%s: the helper's log has \"%s\":\n%s\n", start.name, failure, log.c_str());
      Check(!has(failure), "no failed, refused or lost open");
    }
    Check(has("Ray tracing needs a newer version of this game's add-on") == too_old_for_rays, "ray tracing refused to an add-on without the masks, and to no other");
    if (start.bridge_version != 0) {
      // The view a page multiple: an older addon's own mapping ends there too. A block shorter than this helper's Shared:
      // read-only zeros after it up to the whole one's last 64 KiB granule; one whose last page holds it (v36): nothing.
      const size_t view_bytes = (bridge_api::SharedBytes(start.bridge_version) + 4095) / 4096 * 4096;
      const std::string line = "Test: the block read as v" + std::to_string(start.bridge_version) + " (RENODX_TW_TEST_BRIDGE_VERSION), "
                               + std::to_string(bridge_api::SharedBytes(start.bridge_version)) + " bytes; its view ends at +"
                               + std::to_string(view_bytes) + ", "
                               + ((view_bytes < sizeof(bridge_api::Shared))
                                      ? "read-only zeros after it to +" + std::to_string((sizeof(bridge_api::Shared) + 65535) / 65536 * 65536)
                                      : std::string("nothing after it"))
                               + ".";
      std::printf("  %s: %s (this bridge's block ends at +%zu)\n", start.name, line.c_str(), sizeof(bridge_api::Shared));
      Check(has(line.c_str()), "the helper's view of an older addon's block ends at its own size's page, zeros after it to a whole block");
      Check(!has("[TW ray tracing] Reflections: the game's environment stays out of their rays ("), "an older addon's block: its cube of 256 not refused");
      if (too_old_for_rays) Check(!has("[TW ray tracing] Reflections: "), "no reflections for an add-on without the masks");
    }
    if (start.cube) {
      // One refusal, of the 2048 cube: the 256, 128 and 1024 ones (and the second count) were taken, the last 256 not said again.
      const char* refusal = "[TW ray tracing] Reflections: the game's environment stays out of their rays (";
      const size_t first = log.find(refusal);
      const std::string said = (first == std::string::npos) ? std::string() : log.substr(first, log.find('\n', first) - first);
      std::printf("  %s: %s\n", start.name, said.empty() ? "no refusal line" : said.c_str());
      Check(first != std::string::npos && said.find("(a cube of 2048 in 1024 x 1024 x 6, format 10") != std::string::npos
                && log.find(refusal, first + 1) == std::string::npos,
            "the cube's size and count taken, a cube larger than the add-on's slices refused once");
    }
    if (start.sky_map) {
      const auto count = [&](const char* text) {
        size_t lines = 0;
        for (size_t found = log.find(text); found != std::string::npos; found = log.find(text, found + 1)) ++lines;
        return lines;
      };
      const size_t made = count("[TW ray tracing] The sky's map: made in ");
      const size_t on = count("[TW ray tracing] The paths' sky: form 1.");
      const size_t without = count("[TW ray tracing] The paths' sky: form 0.");
      const size_t refused = count("[TW ray tracing] The sky's map stays out of the rays (");
      const size_t nvidia = count("[TW ray tracing] The paths' sky: form 2.");
      const size_t fogged = count("[TW ray tracing] The paths' sky: form 2, through the game's fog.");
      const size_t caches = count("[TW ray tracing] sharc: scale ");
      std::printf("  %s: made %zu, form 1 said %zu, form 0 said %zu, form 2 said %zu and with the fog %zu, refused %zu, the light cache started %zu times (lines)\n", start.name, made, on, without, nvidia,
                  fogged, refused, caches);
      // 1, 0, 1, NVIDIA's, 1, NVIDIA's, 1: the frame that asked NVIDIA's before the first cube changed nothing, the one after the last did.
      // The set with the fog's cube: NVIDIA's with it, without, with it, 1; the last set: NVIDIA's without.
      Check(made == 3 && on == 5 && without == 1 && nvidia == 4 && fogged == 2 && refused == 0, "the sky's map made once a set, its form and its fog said at each change");
      Check(caches == 10, "the light cache starts empty at each new form");
    }
    if (start.cube || start.r8_whole || (start.bridge_version != 0 && traced)) {
      // R-2322 Y19 / Y24 / Y28 (the coordinator's ruling (a)): on an R8_UNORM specular occlusion RT_REFLECTION_WHOLE refused
      // (said once), its twins never made, the split ran (said once: not "nothing ran"); on the environment's R16_FLOAT one
      // not refused, the twins made once, its form ran (said once). CONTROL: a helper built with CONTROL_WHOLE_ON_R8 keeps
      // the form on R8_UNORM (run.ps1 -ControlWholeHelper: this check must fail).
      const auto count = [&](const char* text) {
        size_t lines = 0;
        for (size_t found = log.find(text); found != std::string::npos; found = log.find(text, found + 1)) ++lines;
        return lines;
      };
      const size_t refused = count("[TW ray tracing] Reflections: RT_REFLECTION_WHOLE refused on an R8_UNORM specular occlusion");
      const size_t made = count("[TW ray tracing] Reflections: RT_REFLECTION_WHOLE's builds made");
      const size_t whole_ran = count("[TW ray tracing] Reflections: RT_REFLECTION_WHOLE asked: its form runs (");
      const size_t split_ran = count("[TW ray tracing] Reflections: RT_REFLECTION_WHOLE asked: the split runs");
      std::printf("  %s: RT_REFLECTION_WHOLE refused %zu, its twins made %zu, its form ran %zu, the split ran %zu (lines)\n", start.name, refused,
                  made, whole_ran, split_ran);
      Check(start.r8_whole ? (refused == 1 && made == 0 && whole_ran == 0 && split_ran == 1) : (refused == 0 && made == 1 && whole_ran == 1 && split_ran == 0),
            "RT_REFLECTION_WHOLE refused on R8_UNORM (said once, no twins, the split ran), honoured on R16_FLOAT (its twins made, its form ran)");
    }
    if (start.reflections_first) {
      // CONTROL: a helper built with CONTROL_REFLECTIONS_FILL fills the cache from last frame's picture at the reflections' request:
      // nothing learned, all zeros (run.ps1 -ControlFillHelper: the last check here must fail).
      const size_t found = log.find("Path-Traced AO keeps its learned light: ");
      const std::string said = (found == std::string::npos) ? std::string() : log.substr(found, log.find('\n', found) - found);
      std::printf("  %s: %s\n", start.name, said.empty() ? "no line about the learned light" : said.c_str());
      Check(!said.empty(), "the learned light read back");
      Check(has("[TW ray tracing] sharc: scale ") == (start.cache_flags != 0), "SHaRC's cache made where it is asked for");
      const auto learned = [&](const char* text) { return std::strtod(said.c_str() + said.find(text) + std::strlen(text), nullptr); };
      Check(std::abs(learned("shade ") - 0.5) < 0.01 && std::abs(learned("base colour ") - 0.5) < 0.01,
            "the Light Bounce fills the light cache, not the reflections before it");
    }
    const long ready_ms = number_after(log, "Ready after ");
    Check(ready_ms >= 0, "the ready line");
    readies.push_back(ready_ms);
    const char* warm_line = "Warmed ahead (the helper's start): ";
    // Whether the log has `line`; if so, both must be on it (made side by side) and opened after it.
    const auto made_side_by_side = [&](const char* line) {
      const size_t found = log.find(line);
      if (found == std::string::npos) return false;
      const std::string made = log.substr(found, log.find('\n', found) - found);
      std::printf("  %s: %s\n", start.name, made.c_str());
      const std::string after = log.substr(found);
      Check(made.find(": Ray Reconstruction ") != std::string::npos && made.find("Ray Reconstruction not asked") == std::string::npos
                && made.find("on its own thread") != std::string::npos,
            "both parts on the side-by-side line");
      Check(after.find("Ray Reconstruction opened in") != std::string::npos && after.find("Ray tracing opened in") != std::string::npos,
            "both opened after their side-by-side making");
      const long pipelines_ms = number_after(after, "(device and pipelines ");
      Check(pipelines_ms != -1 && pipelines_ms <= 5, "ray tracing's open found its device made");
      return true;
    };
    if (start.replayable) {
      Check(!has(warm_line) && !has("side by side"), "a replayable helper never warms");
    } else {
      if (start.upgrade) {
        Check(!has(warm_line), "a DLSS-only set warms nothing");
      } else {
        Check(has(warm_line), "the warm at the helper's start");
        Check(has("start): Ray Reconstruction not asked") != reconstruction_wanted, "Ray Reconstruction warmed as asked");
        Check(has(traced ? "on its own thread" : "ray tracing not asked"), "ray tracing warmed as asked, on its own thread");
      }
      Check(made_side_by_side("Opened side by side (a new set): ") == start.upgrade, "a new set made side by side only when the last one had neither");
      Check(has("DLSS stays, its textures let go: another set follows") == (start.upgrade || start.sky_map), "the old set's textures go before the next set's are made (R-3020)");
      Check(made_side_by_side("Opened side by side (after 10 s idle): ") == start.idle_trace,
            "made side by side after 10 s idle only when both were let go");
    }
    if (start.request && !start.replayable) {
      Check(has("Ray Reconstruction opened in") == reconstruction_wanted, "Ray Reconstruction opened by the first request");
      Check(has("Ray tracing opened in") == traced, "ray tracing opened by the first request");
      Check(!traced || number_after(log, "(device and pipelines ") <= 5, "the request's ray tracing open found its device made");
      Check(has("first request answered in"), "the first request's line");
      // PKG-F F0: the memory lines at the opens and the first answer.
      Check(has("Memory at Ray Reconstruction opened: ") == reconstruction_wanted, "the memory line at Ray Reconstruction's open (F0)");
      Check(has("Memory at ray tracing opened: ") == traced, "the memory line at ray tracing's open (F0)");
      Check(has("Memory at the set's first request answered: "), "the memory line at the first answer (F0)");
    }
    // PKG-F F0: a memory line at the helper's start, at each idle release, and only at events (never one a frame).
    Check(has("Memory at the helper's start: "), "the memory line at the helper's start (F0)");
    if (start.idle_release || start.idle_trace) {
      Check(has("Memory at the idle release: "), "the memory line at the idle release (F0)");
    }
    size_t memory_lines = 0;
    for (size_t found = log.find("] Memory at "); found != std::string::npos; found = log.find("] Memory at ", found + 1)) {
      ++memory_lines;
    }
    std::printf("  %s: %zu memory lines\n", start.name, memory_lines);
    Check(memory_lines <= (start.sky_map ? 32 : 16), "memory lines at events only (F0)");  // the sky's: three sets
    if (start.idle_release || start.idle_trace) {
      Check(has("Ray Reconstruction off for 10 s") && has("Off for 10 s: its memory released"), "both let go after 10 s");
    }
    if (start.idle_release) {
      // The warm's own time: the number before its line's " ms in all".
      const size_t in_all = log.find(" ms in all");
      const long total_ms = std::strtol(log.c_str() + log.rfind("; ", in_all) + 2, nullptr, 10);
      std::printf("  %s: released %ld ms after ready, %ld ms after the warm's end\n", start.name, released_ms, released_ms - total_ms);
      Check(released_ms >= 0 && released_ms - total_ms <= 12000, "released within 12 s of the warm (GA5)");
      const size_t memory = log.find("its memory released");
      std::printf("  %s: %s\n", start.name, log.substr(memory, log.find('\n', memory) - memory).c_str());
    }
    const long reconstruction_ms = number_after(log, "start): Ray Reconstruction ");  // 0: not asked
    // 0: not asked. The game's warm-ahead only starts the rays: their time comes on a later line.
    const long scene_ms = number_after(log, (start.first_answer_ms == 0 && start.ray_tracing) ? "made on their own thread in " : ", ray tracing ");
    const bool warmed_both = reconstruction_wanted && start.ray_tracing && !start.replayable && !start.upgrade;
    if (start.request && start.lead_ms == 0 && !start.second_set && !start.idle_trace && warmed_both && start.quiet_ms == 0
        && start.first_answer_ms != 0 && start.warm_delay_ms == 0) {
      cold_blocks.push_back(block_ms);
    }
    if (start.request && start.lead_ms != 0 && !start.replayable) warm_blocks.push_back(block_ms);
    if (start.quiet_ms != 0) {
      quiet_reconstruction.push_back(reconstruction_ms);
      quiet_scene.push_back(scene_ms);
    } else if (warmed_both) {
      warmed_reconstruction.push_back(reconstruction_ms);
      warmed_scene.push_back(scene_ms);
    }
    if (start.idle_trace) {
      const std::string again = log.substr(log.find("Opened side by side (after 10 s idle): "));
      const long again_reconstruction_ms = number_after(again, ": Ray Reconstruction ");
      // A making past SCENE_MAKING_WAIT (3 s) logs "still being made" on this line; its time comes on a later line.
      const bool scene_made_late = again.substr(0, again.find('\n')).find("ray tracing still being made") != std::string::npos;
      const long again_scene_ms = (scene_made_late ? number_after(again, "made on their own thread in ") : number_after(again, ", ray tracing "));
      Check(again_scene_ms > 0, "ray tracing's time when made again (a late making's own line)");
      const auto percent = [](long again_ms, long warm_ms) { return 100.0 * (again_ms - warm_ms) / warm_ms; };
      const size_t wait = (start.idle_ms == IDLE_WAITS[0]) ? 0 : 1;
      remade_reconstruction[wait].push_back(percent(again_reconstruction_ms, reconstruction_ms));
      remade_scene[wait].push_back(percent(again_scene_ms, scene_ms));
      std::printf("  %s: made again after %lu s idle: Ray Reconstruction %ld ms (%+.1f %%), ray tracing %ld ms (%+.1f %%) vs this start's warm\n",
                  start.name, start.idle_ms / 1000, again_reconstruction_ms, remade_reconstruction[wait].back(), again_scene_ms,
                  remade_scene[wait].back());
      // Where ray tracing's time went, at the start's warm and when made again (RtScene12::Initialize's ready line).
      for (size_t made = log.find(" Made in "); made != std::string::npos; made = log.find(" Made in ", made + 1)) {
        const size_t bakers = log.find("micromap bakers ", made);
        if (bakers == std::string::npos) break;
        std::printf("  %s: ray tracing%s\n", start.name, log.substr(made, log.find(" ms.", bakers) + 3 - made).c_str());
      }
    }
    if (reconstruction_wanted && !start.ray_tracing) alone_reconstruction.push_back(reconstruction_ms);
    if (!start.guides && start.ray_tracing) alone_scene.push_back(scene_ms);
    std::printf("PASS: real helper, %s: ready %ld ms, warm RR %ld ms / RT %ld ms, first request %ld ms (helper's own line %ld ms)\n", start.name,
                ready_ms, reconstruction_ms, scene_ms, block_ms, number_after(log, "first request answered in "));
  };
  if (delayed) {
    run({.name = "the game's, the warm-ahead 25 s late", .first_answer_ms = 0, .warm_delay_ms = 25000});
    run({.name = "a harness's, the warm-ahead 25 s late", .warm_delay_ms = 25000});
    run({.name = "the answers' own 20 s wait, the warm-ahead 25 s late", .first_answer_ms = 20000,
         .warm_delay_ms = 25000});
    std::puts("PASS: real helper, the warm-ahead late: the game goes on, then answered; a harness waits");
    return 0;
  }
  if (narrow) {
    run({.name = "an R11G11B10F colour on the debug layer", .narrow = true});
    std::puts("PASS: real helper, an R11G11B10F colour and picture before particles: the rays' debug layer silent, Ray Reconstruction answered");
    return 0;
  }
  if (sky_map) {
    run({.name = "this addon's block with the sky's map", .sky_map = true});
    std::puts("PASS: real helper, the sky's map: an open floor has each frame's own sky, the map made once, the light cache empty at each new form");
    return 0;
  }
  if (fill_order) {
    run({.name = "reflections without a light before the Light Bounce", .reflections_first = true});
    run({.name = "reflections without a light before the Light Bounce, SHaRC", .reflections_first = true, .cache_flags = bridge_api::RT_PATH_SHARC});
    std::puts("PASS: real helper, reflections asked before the Light Bounce: the bounce fills the light cache, with SHaRC and without");
    return 0;
  }
  if (old_hosts) {
    run({.name = "an older addon's block (v20)", .bridge_version = 20});
    run({.name = "an older addon's block (v30)", .bridge_version = 30});
    run({.name = "an older addon's block (v36)", .bridge_version = 36});
    run({.name = "an older addon's block (v37)", .bridge_version = 37});
    run({.name = "an older addon's block (v38)", .bridge_version = 38});
    run({.name = "an older addon's block (v39)", .bridge_version = 39});
    run({.name = "an older addon's block (v40)", .bridge_version = 40});
    run({.name = "an older addon's block (v41)", .bridge_version = 41});
    run({.name = "an older addon's block (v42)", .bridge_version = 42});
    run({.name = "an older addon's block (v43)", .bridge_version = 43});
    run({.name = "an older addon's block (v46)", .bridge_version = 46});
    // Those with the masks, the ones that still get rays.
    leave_card();
    TakeCard("older blocks with rays", STARTS_VIDEO_GB, STARTS_RAM_GB);
    make_device();
    for (uint32_t version = bridge_api::MASKS_VERSION; version < bridge_api::VERSION; ++version) {
      const std::string name = std::format("an older addon's block (v{})", version);
      run({.name = name.c_str(), .bridge_version = version});
    }
    run({.name = "this addon's block with the game's environment", .cube = true});
    run({.name = "this addon's block without the environment, RT_REFLECTION_WHOLE asked", .r8_whole = true});
    std::puts("PASS: real helper, older addons' blocks: their requests answered (rays and the cube's reflections from v74 on), nothing past a view but zeros; the cube's "
              "size, count and refusal; RT_REFLECTION_WHOLE refused on R8_UNORM once, honoured on R16_FLOAT");
    return 0;
  }
  // Each alone once every 4 cold or warm starts (at least once; 10 at 20 + 20, GL-a's count: 5 gave an A/A spread of 5.6
  // points against GA4's +20 %), spread through them so that a drift over the run (GL-a: times rose over its batch) falls
  // on both sides of GA4's comparison: the side-by-side times' serial reference.
  const unsigned paired = cold + warm;
  const unsigned alone_pairs = std::max(1u, paired / 4);
  for (unsigned index = 0; index < paired; ++index) {
    if (index < cold) {
      run({.name = "cold (request at once)"});
    } else {
      run({.name = "warm (request after 4 s)", .lead_ms = 4000});
    }
    if ((index + 1) * alone_pairs / paired != index * alone_pairs / paired) {
      run({.name = "ray tracing alone", .guides = false});
      run({.name = "Ray Reconstruction alone", .ray_tracing = false});
    }
  }
  run({.name = "a warm with no request", .request = false, .idle_release = true});
  run({.name = "two sets published at once", .second_set = true});
  run({.name = "a DLSS-only set, then one with the guides and ray tracing", .upgrade = true});
  // 1534.2's arms, in turn: made again 2 s and 12 s after the idle release, and the control (no helper for 12 s). The
  // control is judged against the two warms of its own block (the remake starts' own), so a drift over the run (GL-a)
  // does not fall on the quiet side alone.
  std::vector<double> quiet_vs_block_reconstruction;
  std::vector<double> quiet_vs_block_scene;
  for (unsigned index = 0; index < remakes; ++index) {
    run({.name = "a trace request after both idle", .idle_trace = true, .idle_ms = IDLE_WAITS[0]});
    run({.name = "a trace request 12 s after both were let go", .idle_trace = true, .idle_ms = IDLE_WAITS[1]});
    run({.name = "a cold start after 12 s quiet", .quiet_ms = 12000});
    for (const auto& [warms, quiet, percents] :
         {std::tuple{&warmed_reconstruction, &quiet_reconstruction, &quiet_vs_block_reconstruction},
          std::tuple{&warmed_scene, &quiet_scene, &quiet_vs_block_scene}}) {
      Check(warms->size() >= 2 && !quiet->empty(), "the quiet block's two warms and its quiet start");
      const double block_warm = (warms->rbegin()[0] + warms->rbegin()[1]) / 2.0;
      percents->push_back(100.0 * (quiet->back() - block_warm) / block_warm);
    }
  }
  run({.name = "FSR chosen", .upscaler = bridge_api::UPSCALER_FSR, .request = false});
  run({.name = "RENODX_TW_REPLAYABLE", .lead_ms = 3000, .replayable = true});
  run({.name = "the game's (request at once, skipped while warming ahead)", .first_answer_ms = 0});
  // An even count's median is the mean of its middle two (at 2 values: their mean, not the larger one).
  const auto median = [](auto values) -> double {
    if (values.empty()) return -1.0;
    std::ranges::sort(values);
    const size_t middle = values.size() / 2;
    if (values.size() % 2 != 0) return values[middle];
    return (values[middle - 1] + values[middle]) / 2.0;
  };
  const auto summary = [&](const char* what, const std::vector<long>& values) {
    if (values.empty()) return;
    std::printf("%s: n %zu, min %ld, median %.1f, max %ld ms\n", what, values.size(), *std::ranges::min_element(values), median(values),
                *std::ranges::max_element(values));
  };
  summary("first request, cold", cold_blocks);
  summary("first request, warm", warm_blocks);
  summary("warm, Ray Reconstruction", warmed_reconstruction);
  summary("warm, ray tracing", warmed_scene);
  summary("alone, Ray Reconstruction", alone_reconstruction);
  summary("alone, ray tracing", alone_scene);
  summary("ready", readies);
  summary("warm after 12 s quiet, Ray Reconstruction", quiet_reconstruction);
  summary("warm after 12 s quiet, ray tracing", quiet_scene);
  for (const auto& [what, both, alone, quiet_vs_block, remade] :
       {std::tuple{"Ray Reconstruction", &warmed_reconstruction, &alone_reconstruction, &quiet_vs_block_reconstruction, &remade_reconstruction},
        std::tuple{"ray tracing", &warmed_scene, &alone_scene, &quiet_vs_block_scene, &remade_scene}}) {
    std::printf("%s side by side vs alone: median %+.1f %% (GA4: at most +20 %%)\n", what, 100.0 * (median(*both) - median(*alone)) / median(*alone));
    // 1534.2: a remake slower than its start's warm, and a quiet start's warm not, points into the helper's process.
    std::printf("%s made again vs its start's warm: median %+.1f %% after 12 s idle, %+.1f %% after 22 s (n %zu); a cold start after 12 s "
                "quiet vs its block's two warms: median %+.1f %% (n %zu)\n",
                what, median((*remade)[0]), median((*remade)[1]), (*remade)[0].size(), median(*quiet_vs_block), quiet_vs_block->size());
  }
  std::puts("PASS: real helper starts: no failed, refused or lost open");
  return 0;
}
}

// R-899's HDR screenshot through the real helper (renodx-tw-dlaa64.exe next to this exe; no set, no DLSS): a 3840 x 2160
// HDR10 frame and an scRGB one, each written by the helper as a PNG next to it and read back here by WIC. Bars: the
// signature, IHDR 16-bit RGB, cICP 9 / 16 / 0 / 1 before IDAT, every chunk's CRC; HDR10 codes v -> (v << 6) | (v >> 4)
// exactly; scRGB 1.25 (100 nits) -> PQ 0.5081 (SMPTE ST 2084's value for 100 cd/m2) within 2 codes, scRGB 0 -> 0.
int ShotTest() {
  Game game;
  Check(SUCCEEDED(D3D11CreateDevice(TestAdapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                                    game.device.GetAddressOf(), nullptr, game.context.GetAddressOf())),
        "the game's D3D11 device on the GPU");
  auto& bridge = bridge_api::bridge;
  Check(bridge_api::internal::Start(game.device.Get()), "the real helper started");
  Check(Reached([&] { return bridge.shared->ready != 0; }, bridge.process), "the helper ready");
  std::wstring folder(MAX_PATH, L'\0');
  folder.resize(GetModuleFileNameW(nullptr, folder.data(), MAX_PATH));
  folder = folder.substr(0, folder.find_last_of(L"\\/"));
  Check(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)), "COM for WIC");
  constexpr UINT WIDTH = 3840;
  constexpr UINT HEIGHT = 2160;
  for (const DXGI_FORMAT format : {DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R16G16B16A16_FLOAT}) {
    const bool hdr10 = format == DXGI_FORMAT_R10G10B10A2_UNORM;
    // HDR10: R a ramp over x (0-1023), G 512, B a ramp over y. scRGB: the left half 1.25, the right half 0.
    std::vector<uint64_t> texels(size_t{WIDTH} * HEIGHT);
    for (UINT y = 0; y < HEIGHT; ++y) {
      for (UINT x = 0; x < WIDTH; ++x) {
        if (hdr10) {
          const uint64_t red = (uint64_t{x} * 1023) / (WIDTH - 1);
          const uint64_t blue = (uint64_t{y} * 1023) / (HEIGHT - 1);
          texels[(size_t{y} * WIDTH) + x] = red | (uint64_t{512} << 10) | (blue << 20) | (uint64_t{3} << 30);
        } else {
          const uint64_t half = (x < WIDTH / 2) ? 0x3D00u : 0u;  // 1.25 in binary16
          texels[(size_t{y} * WIDTH) + x] = half | (half << 16) | (half << 32) | (uint64_t{0x3C00} << 48);
        }
      }
    }
    const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                       .SampleDesc = {.Count = 1, .Quality = 0}, .Usage = D3D11_USAGE_DEFAULT,
                                       .BindFlags = D3D11_BIND_SHADER_RESOURCE, .CPUAccessFlags = 0, .MiscFlags = 0};
    // Packed 4-byte texels for HDR10: the low half of each 64-bit one.
    std::vector<uint32_t> packed;
    if (hdr10) {
      packed.reserve(texels.size());
      for (const uint64_t texel : texels) packed.push_back(static_cast<uint32_t>(texel));
    }
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = hdr10 ? static_cast<const void*>(packed.data()) : static_cast<const void*>(texels.data()),
                                            .SysMemPitch = WIDTH * (hdr10 ? 4u : 8u), .SysMemSlicePitch = 0};
    ComPtr<ID3D11Texture2D> frame;
    Check(SUCCEEDED(game.device->CreateTexture2D(&desc, &initial, frame.GetAddressOf())), "the test frame");
    WIN32_FIND_DATAW found = {};
    std::vector<std::wstring> before;
    if (HANDLE find = FindFirstFileW((folder + L"\\renodx-tw-hdr-*.png").c_str(), &found); find != INVALID_HANDLE_VALUE) {
      do before.emplace_back(found.cFileName); while (FindNextFileW(find, &found));
      FindClose(find);
    }
    bridge_api::Screenshot(game.context.Get(), frame.Get(), true);
    Check(bridge.shot.texture != nullptr, "the copy made");
    game.context->Flush();
    Reached([&] {
      bridge_api::Screenshot(game.context.Get(), frame.Get(), false);
      game.context->Flush();
      return !bridge.shot.texture;
    }, bridge.process);
    Check(!bridge.shot.texture && bridge.shared->shot_read == bridge.shared->shot_serial, "the helper read the copy");
    std::wstring written;
    Reached([&] {
      if (HANDLE find = FindFirstFileW((folder + L"\\renodx-tw-hdr-*.png").c_str(), &found); find != INVALID_HANDLE_VALUE) {
        do {
          if (std::find(before.begin(), before.end(), found.cFileName) == before.end()) written = folder + L"\\" + found.cFileName;
        } while (FindNextFileW(find, &found));
        FindClose(find);
      }
      return !written.empty();
    }, bridge.process);
    Check(!written.empty(), "the PNG written");
    // Listed when made: written once its writer closed it (no other handle is left).
    Check(Reached([&] {
      const HANDLE file = CreateFileW(written.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
      return file != INVALID_HANDLE_VALUE && CloseHandle(file) != FALSE;
    }), "the PNG closed");
    // The chunks: signature, IHDR first, cICP before IDAT, every CRC.
    std::vector<unsigned char> bytes;
    if (HANDLE file = CreateFileW(written.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr); file != INVALID_HANDLE_VALUE) {
      LARGE_INTEGER size = {};
      GetFileSizeEx(file, &size);
      bytes.resize(static_cast<size_t>(size.QuadPart));
      DWORD read = 0;
      ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &read, nullptr);
      CloseHandle(file);
    }
    const unsigned char SIGNATURE[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    Check(bytes.size() > 8 && std::memcmp(bytes.data(), SIGNATURE, 8) == 0, "the PNG signature");
    const auto big_endian = [&](size_t at) {
      return (uint32_t{bytes[at]} << 24) | (uint32_t{bytes[at + 1]} << 16) | (uint32_t{bytes[at + 2]} << 8) | bytes[at + 3];
    };
    std::vector<std::string> order;
    bool cicp = false;
    for (size_t at = 8; at + 12 <= bytes.size();) {
      const uint32_t length = big_endian(at);
      Check(at + 12 + length <= bytes.size(), "a chunk inside the file");
      const std::string type(reinterpret_cast<const char*>(bytes.data() + at + 4), 4);
      uint32_t crc = 0xFFFFFFFFu;
      for (size_t index = at + 4; index < at + 8 + length; ++index) {
        crc ^= bytes[index];
        for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
      }
      Check((crc ^ 0xFFFFFFFFu) == big_endian(at + 8 + length), "the chunk's CRC");
      if (type == "IHDR") {
        Check(big_endian(at + 8) == WIDTH && big_endian(at + 12) == HEIGHT && bytes[at + 16] == 16 && bytes[at + 17] == 2, "IHDR: 3840 x 2160, 16-bit RGB");
      }
      if (type == "cICP") {
        cicp = length == 4 && bytes[at + 8] == 9 && bytes[at + 9] == 16 && bytes[at + 10] == 0 && bytes[at + 11] == 1
               && std::find(order.begin(), order.end(), "IDAT") == order.end();
      }
      order.push_back(type);
      at += 12 + length;
    }
    Check(!order.empty() && order.front() == "IHDR" && order.back() == "IEND" && cicp, "IHDR first, cICP 9 / 16 / 0 / 1 before IDAT, IEND last");
    // The codes, as WIC decodes them (48bppRGB, native order).
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> decoded;
    ComPtr<IWICFormatConverter> converter;
    std::vector<uint16_t> codes(size_t{WIDTH} * HEIGHT * 3);
    Check(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.GetAddressOf())))
              && SUCCEEDED(factory->CreateDecoderFromFilename(written.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, decoder.GetAddressOf()))
              && SUCCEEDED(decoder->GetFrame(0, decoded.GetAddressOf())) && SUCCEEDED(factory->CreateFormatConverter(converter.GetAddressOf()))
              && SUCCEEDED(converter->Initialize(decoded.Get(), GUID_WICPixelFormat48bppRGB, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))
              && SUCCEEDED(converter->CopyPixels(nullptr, WIDTH * 6, static_cast<UINT>(codes.size() * 2), reinterpret_cast<BYTE*>(codes.data()))),
          "WIC decodes the PNG");
    uint32_t wrong = 0;
    uint32_t worst = 0;
    for (UINT y = 0; y < HEIGHT; ++y) {
      for (UINT x = 0; x < WIDTH; ++x) {
        const size_t at = ((size_t{y} * WIDTH) + x) * 3;
        for (size_t channel = 0; channel < 3; ++channel) {
          uint32_t expected = 0;
          uint32_t allowed = 0;
          if (hdr10) {
            const uint32_t value = static_cast<uint32_t>(texels[(size_t{y} * WIDTH) + x] >> (10 * channel)) & 0x3FFu;
            expected = (value << 6) | (value >> 4);
          } else {
            expected = (x < WIDTH / 2) ? static_cast<uint32_t>(std::lround(0.5081 * 65535.0)) : 0u;
            allowed = (x < WIDTH / 2) ? 2u : 0u;
          }
          const uint32_t off = static_cast<uint32_t>(std::abs(static_cast<int>(codes[at + channel]) - static_cast<int>(expected)));
          worst = std::max(worst, off);
          wrong += (off > allowed) ? 1u : 0u;
        }
      }
    }
    std::printf("%s: %ls, %zu bytes, worst code error %u, %u codes outside the bar\n", (hdr10 ? "HDR10" : "scRGB"), written.c_str(), bytes.size(), worst, wrong);
    Check(wrong == 0, "every code within its bar");
  }
  CoUninitialize();
  bridge_api::Shutdown();
  std::puts("PASS: HDR screenshots through the real helper: HDR10 exact, scRGB 100 nits at PQ 0.5081, cICP 9 / 16 / 0 / 1");
  return 0;
}

// `--real cards`: the real helper where another card's or a GPU reset's answer counts. FSR on AMD's own D3D12 device (a helper built
// with CONTROL_FSR_AGILITY makes it with the Agility SDK on every card, as an AMD card on Windows 10 gets it). Then ray tracing's
// first device removed right after it is made (RENODX_TW_TEST_RAYS_DEVICE_REMOVAL, no GPU work on it), inside the request that
// asks for it: no refusal for good, and the rays open on the next device. CONTROL: a helper built with CONTROL_REMOVED_RAYS takes the
// removed device's answer for the card's (run.ps1 -ControlCardsHelper: that check must fail).
int CardsTest() {
  reshade::internal::get_reshade_module_handle(GetModuleHandleW(nullptr));
  TakeCard("other cards", 4.0, 3.0);
  // As in a game, whose working folder the helper inherits: not the helper's own (gpu_completion.hpp AGILITY_SDK_PATH is relative to the exe).
  std::array<wchar_t, MAX_PATH> windows = {};
  Check(GetWindowsDirectoryW(windows.data(), MAX_PATH) != 0 && SetCurrentDirectoryW(windows.data()), "a working folder that is not the helper's");
  Game game;
  game.device = MakeGameDevice(&game.context);
  Check(SUCCEEDED(game.device.As(&game.device5)) && SUCCEEDED(game.context.As(&game.context4))
            && SUCCEEDED(game.device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&game.tail))),
        "the game's fences");
  auto& bridge = bridge_api::bridge;
  constexpr UINT WIDTH = 1280;
  constexpr UINT HEIGHT = 720;
  // Near 1, far 1000, row vectors.
  constexpr std::array<float, 16> VIEW_TO_CLIP = {1.f, 0.f, 0.f, 0.f, 0.f, 1.78f, 0.f, 0.f, 0.f, 0.f, 1.001001f, 1.f, 0.f, 0.f, -1.001001f, 0.f};
  const auto get_past = [&] {
    game.QueueTail();
    Check(game.TailReached(), "the game's GPU gets past the helper's work");
  };
  const auto evaluate = [&] {
    bridge_api::PollOpening();
    const bool evaluated = bridge_api::Evaluate(game.context.Get(), WIDTH, HEIGHT, 0.f, 0.f, true, 0, nullptr, &VIEW_TO_CLIP);
    get_past();
    return evaluated;
  };
  bridge_api::first_answer_ms = END_LIMIT;
  Check(bridge_api::Prepare(game.device.Get(), WIDTH, HEIGHT, false, false, DXGI_FORMAT_UNKNOWN, false, bridge_api::UPSCALER_FSR), "FSR's set");
  const bool fsr_ran = Reached(evaluate, bridge.process);
  const std::string fsr = bridge.shared->status;
  std::printf("  FSR: %s\n", fsr.c_str());
  Check(fsr_ran && fsr.starts_with("AMD FSR Upscaling ") && fsr.find(" active") != std::string::npos, "FSR runs");
  bridge_api::Shutdown();
  CheckClosed();
  std::string said;
  // A making past the request's 3 s is not answered with its end: another start.
  for (unsigned start = 0; start < 3 && (said.empty() || said.starts_with("Ray tracing starts")); ++start) {
    if (start != 0) {
      bridge_api::Shutdown();
      CheckClosed();
      // Each start is a game session of its own: no loss of the last one's.
      SetEnvironmentVariableW(bridge_api::internal::RayLossesName().c_str(), nullptr);
    }
    SetEnvironmentVariableW(L"RENODX_TW_TEST_RAYS_DEVICE_REMOVAL", L"1");
    Check(bridge_api::Prepare(game.device.Get(), WIDTH, HEIGHT), "DLSS's set alone");
    SetEnvironmentVariableW(L"RENODX_TW_TEST_RAYS_DEVICE_REMOVAL", nullptr);
    Check(Reached(evaluate, bridge.process), "DLSS runs");
    Check(bridge_api::Prepare(game.device.Get(), WIDTH, HEIGHT, false, true, DXGI_FORMAT_UNKNOWN, true), "the set with ray tracing");
    evaluate();
    said = bridge.shared->rt_status;
    std::printf("  ray tracing's first device removed: %s\n", said.c_str());
  }
  Check(!said.starts_with("Ray tracing starts"), "NOT PROVEN: ray tracing's device not made within the request, three times");
  Check(!bridge_api::RaysRefused(), "a device a GPU reset took is no refusal of the card's");
  Check(said == "Ray tracing: a GPU reset took its new device", "the removed device named");
  Check(Reached([&] {
          bridge_api::PollOpening();
          bridge_api::TraceScene(game.context.Get(), {.flags = bridge_api::RT_SUN_SHADOWS, .width = WIDTH, .height = HEIGHT});
          get_past();
          return ReadHelperLog().find("Ray tracing opened in") != std::string::npos;
        }, bridge.process),
        "the rays opened on the next device");
  Check(!bridge_api::RaysRefused(), "the rays still asked for");
  bridge_api::Shutdown();
  CheckClosed();
  std::puts("PASS: real helper, other cards: FSR runs; a device a GPU reset took is no refusal, the rays open on the next one");
  return 0;
}

// The upscaler turned Off while the rays go on (OLD17 S1 + S2, 12-24), through the real helper with 2 s for its idle release: the traces of an
// add-on that keeps its set (Ryse, Tales, Expeditions Rome, Shogun 2, Divinity 2) must not hold the upscaler's memory. Bars (before the
// first run): with Ray Reconstruction still asked for, 5 s of traces let nothing of it go; after DropReconstruction it goes within 20 s.
// DLSS alone goes within 20 s of traces too, but not in 5 s without any request, nor at the first trace after them (each frame asks for its
// rays before DLSS), nor where the add-on says that it is still chosen.
int IdleTest() {
  TakeCard("upscaler off", 6.0, 5.5);
  Game game;
  Check(SUCCEEDED(D3D11CreateDevice(TestAdapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION,
                                    game.device.GetAddressOf(), nullptr, game.context.GetAddressOf()))
            && SUCCEEDED(game.device.As(&game.device5)) && SUCCEEDED(game.context.As(&game.context4))
            && SUCCEEDED(game.device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&game.tail))),
        "the game's D3D11 device on the GPU");
  const auto lines = [&](const char* text) {
    const std::string log = ReadHelperLog();
    size_t count = 0;
    for (size_t found = log.find(text); found != std::string::npos; found = log.find(text, found + 1)) ++count;
    return count;
  };
  constexpr UINT WIDTH = 3840;
  constexpr UINT HEIGHT = 2160;
  SetEnvironmentVariableW(L"RENODX_TW_TEST_IDLE_RELEASE_S", L"2");
  bridge_api::first_answer_ms = END_LIMIT;
  auto& bridge = bridge_api::bridge;
  Check(bridge_api::Prepare(game.device.Get(), WIDTH, HEIGHT, true, true, DXGI_FORMAT_UNKNOWN, true, bridge_api::UPSCALER_DLSS), "the set published");
  const auto get_past = [&] {
    game.QueueTail();
    Check(game.TailReached(), "the game's GPU gets past the helper's work");
  };
  const auto evaluate = [&](const bridge_api::RayReconstruction* reconstruction) {
    Check(Reached([&] {
            const bool evaluated = bridge_api::Evaluate(game.context.Get(), WIDTH, HEIGHT, 0.f, 0.f, true, 0, reconstruction);
            get_past();
            return evaluated;
          }, bridge.process),
          "the upscaler evaluated");
  };
  // Traces alone, one every 50 ms, for `ms` or until the log has one more line with `text`.
  const auto trace = [&](DWORD ms, const char* text) {
    const size_t before = lines(text);
    const ULONGLONG started = GetTickCount64();
    while (GetTickCount64() - started < ms && lines(text) == before) {
      bridge_api::TraceScene(game.context.Get(), {.flags = bridge_api::RT_SUN_SHADOWS, .width = WIDTH, .height = HEIGHT});
      get_past();
      Sleep(50);
    }
    std::printf("  \"%s\": %s after %llu ms of traces\n", text, (lines(text) == before ? "nothing" : "let go"), GetTickCount64() - started);
    return lines(text) != before;
  };
  constexpr const char* RECONSTRUCTION_GONE = "Ray Reconstruction off for 10 s";
  constexpr bridge_api::RayReconstruction RECONSTRUCTION = {.world_to_view = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1},
                                                            .view_to_clip = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
  evaluate(&RECONSTRUCTION);
  Check(!trace(5000, RECONSTRUCTION_GONE), "Ray Reconstruction stays while the last evaluation asked for it");
  bridge_api::DropReconstruction();
  Check(trace(20000, RECONSTRUCTION_GONE), "Ray Reconstruction let go although the rays go on");
  evaluate(&RECONSTRUCTION);
  constexpr const char* DLSS_GONE = "DLSS let go: off for 10 s while the rays go on";
  evaluate(nullptr);
  Sleep(5000);
  Check(lines(DLSS_GONE) == 0, "DLSS stays while nothing at all is asked (a pause)");
  bridge_api::TraceScene(game.context.Get(), {.flags = bridge_api::RT_SUN_SHADOWS, .width = WIDTH, .height = HEIGHT});
  get_past();
  evaluate(nullptr);
  Check(lines("DLSS let go") == 0, "DLSS stays at the first frame after a pause, whose rays are asked for before it");
  Check(trace(20000, DLSS_GONE), "DLSS let go although the rays go on");
  evaluate(nullptr);
  bridge.shared->warm_features = bridge_api::WARM_DLSS;
  std::atomic_ref(bridge.shared->warm_serial).store(bridge.shared->warm_serial + 1, std::memory_order_release);
  Check(!trace(5000, DLSS_GONE), "DLSS stays where the add-on's settings still choose it");
  bridge_api::Shutdown();
  SetEnvironmentVariableW(L"RENODX_TW_TEST_IDLE_RELEASE_S", nullptr);
  std::puts("PASS: the upscaler turned Off while the rays go on: its memory goes, and it comes back");
  return 0;
}

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (argc > 1 && (std::strcmp(argv[1], "--real") == 0 || std::strcmp(argv[1], "--idle") == 0)) {
    Check(tw_test::PutHelperLogAway(END_LIMIT), "the last run's helper let go of the log");
  }
  if (argc > 1 && std::strcmp(argv[1], "--idle") == 0) return IdleTest();
  if (argc > 1 && std::strcmp(argv[1], "--shot") == 0) return ShotTest();
  if (argc > 2 && std::strcmp(argv[2], "rescue") == 0) return RescueStub(argc, argv);
  // --real [<cold starts> <warm starts> [<remakes>] [delayed]] (2 + 2; GA4: 20 + 20; remakes: each of 1534.2's three arms,
  // by default one per 20 cold or warm starts, at least one; delayed: the three late warm-ahead starts alone), or --real
  // old (the older addons' blocks, then this one's with and without the environment), cards (CardsTest), narrow (an R11G11B10F
  // colour on the debug layer), sky (the sky's map) or order (reflections before the Light Bounce): the real helper next to this exe.
  if (argc > 1 && std::strcmp(argv[1], "--real") == 0) {
    if (argc == 3 && std::strcmp(argv[2], "old") == 0) return RealHelper(0, 0, 0, false, true);
    if (argc == 3 && std::strcmp(argv[2], "cards") == 0) return CardsTest();
    if (argc == 3 && std::strcmp(argv[2], "narrow") == 0) return RealHelper(0, 0, 0, false, false, true);
    if (argc == 3 && std::strcmp(argv[2], "sky") == 0) return RealHelper(0, 0, 0, false, false, false, true);
    if (argc == 3 && std::strcmp(argv[2], "order") == 0) return RealHelper(0, 0, 0, false, false, false, false, true);
    const bool delayed = argc > 4 && std::strcmp(argv[argc - 1], "delayed") == 0;
    const int counts = argc - (delayed ? 3 : 2);
    if (counts == 0) return RealHelper(2, 2, 1, false, false);
    // Every count a whole number: a typo such as "delay" is refused, not read as 0 (hab refused any 5th argument but
    // "delayed").
    std::array<unsigned, 3> numbers = {};
    bool whole = (counts == 2 || counts == 3);
    for (int index = 0; whole && index < counts; ++index) {
      char* end = nullptr;
      numbers[index] = std::strtoul(argv[2 + index], &end, 10);
      whole = end != argv[2 + index] && *end == '\0';
    }
    if (whole) {
      const unsigned remakes = (counts == 3) ? numbers[2] : (numbers[0] + numbers[1]) / 20;
      return RealHelper(numbers[0], numbers[1], std::max(1u, remakes), delayed, false);
    }
    std::fputs("usage: --real [<cold starts> <warm starts> [<remakes>] [delayed]] | --real old | --real cards | --real narrow\n", stderr);
    return 2;
  }
  if (argc > 1 && std::strcmp(argv[1], "--missing") != 0) return HelperStub(argv);
  reshade::internal::get_reshade_module_handle(GetModuleHandleW(nullptr));
  Game game;
  game.device = MakeGameDevice(&game.context);
  ID3D11Device* device = game.device.Get();
  if (argc > 1) {
    Check(!bridge_api::internal::Start(device), "missing executable must fail startup");
    CheckClosed();
    bridge_api::Shutdown();
    CheckClosed();
    std::puts("PASS: missing helper cleans partial IPC");
    return 0;
  }
  Check(SUCCEEDED(game.device.As(&game.device5)) && SUCCEEDED(game.context.As(&game.context4)), "game shared fence support");
  Check(SUCCEEDED(game.device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&game.tail))), "tail fence");
  auto& bridge = bridge_api::bridge;
  // An Unreal game's unit (centimetres, as Tales and Expeditions install it): Start carries it (v33).
  bridge.metres_per_unit = 0.01f;
  // RunHeldCalls uses the context beside this thread.
  ComPtr<ID3D11Multithread> multithread;
  Check(SUCCEEDED(game.context.As(&multithread)), "the context's lock");
  multithread->SetMultithreadProtected(TRUE);
  // The context's Signal and Wait through the test's: the interface's calls must reach them, and still do their work.
  HookContext(game.context4.Get());
  {
    ComPtr<ID3D11Fence> probe;
    Check(SUCCEEDED(game.device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&probe))), "probe fence");
    Check(SUCCEEDED(game.context4->Signal(probe.Get(), 1)) && SUCCEEDED(game.context4->Wait(probe.Get(), 1)) && probe_calls == 2,
          "Signal and Wait reach slots 147 and 148");
    game.context->Flush();
    Check(Reached([&] { return probe->GetCompletedValue() == 1; }), "the patched Signal still signals");
    ComPtr<ID3D11Fence> shared_probe;
    Check(SUCCEEDED(game.device5->CreateFence(0, D3D11_FENCE_FLAG_SHARED, IID_PPV_ARGS(&shared_probe))), "shared probe fence");
    original_share = reinterpret_cast<ShareCall>(PatchSlot(shared_probe.Get(), SHARE_SLOT, reinterpret_cast<void*>(&TestCreateSharedHandle)));
    HANDLE probe_handle = nullptr;
    Check(SUCCEEDED(shared_probe->CreateSharedHandle(nullptr, GENERIC_ALL, nullptr, &probe_handle)) && probe_handle != nullptr
          && share_calls == 1, "CreateSharedHandle reaches slot 7 and still shares");
    CloseHandle(probe_handle);
  }
  // A folder the PC's code page can not spell, as text: UTF-8 on every PC; an unpaired surrogate is no exception either.
  const auto as_text = [](const wchar_t* folder) -> std::string {
    try {
      return renodx::utils::path::ToUtf8(folder);
    } catch (const std::exception&) {
      return "threw";
    }
  };
  Check(as_text(L"D:\\\u6E38\\a.txt") == "D:\\\xE6\xB8\xB8\\a.txt" && as_text(L"\xD800") == "\xEF\xBF\xBD" && as_text(L"").empty(),
        "a folder the code page can not spell: as text");
  std::atomic<bool> stop_held = false;
  std::thread held_thread(RunHeldCalls, &stop_held);

  const std::wstring name = L"Local\\RenoDX_TW_DLAA_" + std::to_wstring(GetCurrentProcessId());
  HANDLE occupied = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(bridge_api::Shared), name.c_str());
  Check(occupied != nullptr, "occupy old session mapping");
  auto* old_shared = static_cast<bridge_api::Shared*>(MapViewOfFile(occupied, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(bridge_api::Shared)));
  Check(old_shared != nullptr, "map old session");
  old_shared->generation = 12345;
  Check(!bridge_api::internal::Start(device), "old session must not be reused");
  Check(old_shared->generation == 12345, "old session contents unchanged");
  CheckClosed();
  bridge_api::Shutdown();
  UnmapViewOfFile(old_shared);
  CloseHandle(occupied);
  for (const wchar_t* suffix : {L"_request", L"_done", L"_clusters", L"_lights"}) {
    const std::wstring object_name = name + suffix;
    occupied = (suffix == std::wstring(L"_clusters") || suffix == std::wstring(L"_lights"))
                   ? CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, 4096, object_name.c_str())
                   : CreateEventW(nullptr, FALSE, FALSE, object_name.c_str());
    Check(occupied != nullptr, "occupy old session object");
    Check(!bridge_api::internal::Start(device), "occupied object must reject startup");
    CheckClosed();
    bridge_api::Shutdown();
    CloseHandle(occupied);
  }
  for (bool* failure : {&fail_resume, &fail_duplicate, &fail_stop_event}) {
    *failure = true;
    Check(!bridge_api::internal::Start(device), "injected launch failure rejected");
    CheckClosed();
    bridge_api::Shutdown();
    *failure = false;
  }
  // The job is a second way to end the helper with the game, not a condition to run it.
  fail_assign = true;
  StartReady(game, "start without a job");
  fail_assign = false;
  // The test's own job once the bridge's was refused: a test killed here leaves no helper behind.
  const HANDLE test_job = CreateJobObjectW(nullptr, nullptr);
  JOBOBJECT_EXTENDED_LIMIT_INFORMATION test_limits = {.BasicLimitInformation = {.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE}};
  Check(test_job != nullptr && SetInformationJobObject(test_job, JobObjectExtendedLimitInformation, &test_limits, sizeof(test_limits)) != FALSE
            && AssignProcessToJobObject(test_job, bridge.process) != FALSE, "the test's own job");
  bridge_api::Shutdown();
  CheckClosed();
  CloseHandle(test_job);
  std::puts("PASS: mapping/event collisions and resume/watcher failures rejected; a helper without a job runs and ends with the unload");

  // An HDR screenshot the helper does not take in 30 s (the fake one never does): taken back, so that it never opens or closes the number
  // of a handle that is closed there by then.
  StartReady(game, "start for a screenshot not taken");
  {
    const D3D11_TEXTURE2D_DESC desc = {.Width = 16, .Height = 16, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R10G10B10A2_UNORM,
                                       .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    ComPtr<ID3D11Texture2D> frame;
    Check(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, frame.GetAddressOf())), "the screenshot's frame");
    DWORD helper_before = 0;
    DWORD helper_after = 0;
    Check(GetProcessHandleCount(bridge.process, &helper_before), "helper handles before the screenshot");
    bridge_api::Screenshot(game.context.Get(), frame.Get(), true);
    game.context->Flush();
    Check(Reached([&] {
            bridge_api::Screenshot(game.context.Get(), frame.Get(), false);
            return bridge.shot.in_helper != 0;
          }, bridge.process),
          "the screenshot handed over");
    Check(bridge.shared->shot_read != bridge.shared->shot_serial, "the screenshot waits for the helper");
    bridge.shot.handed_ms -= 30000;
    bridge_api::Screenshot(game.context.Get(), frame.Get(), false);
    Check(GetProcessHandleCount(bridge.process, &helper_after), "helper handles after the screenshot");
    Check(!bridge.shot.texture && bridge.shared->shot_read == bridge.shared->shot_serial && helper_before == helper_after,
          "a screenshot not taken is taken back and closed in the helper");
  }
  bridge_api::Shutdown();
  CheckClosed();
  std::puts("PASS: a screenshot the helper did not take is taken back");

  StartReady(game, "start for failed acknowledgement");
  bridge.pending = true;
  bridge.value = 1;
  bridge.width = 123;
  bridge.shared->generation = 456;
  bridge.shared->color = 789;
  bridge.shared->done_value = 0;
  SetEvent(bridge.done);
  Check(!bridge_api::Prepare(device, 32, 32), "reject stale acknowledgement");
  Check(bridge.failed && bridge.width == 123 && bridge.shared->generation == 456 && bridge.shared->color == 789,
        "failed acknowledgement preserves resource generation before allocation");
  bridge_api::Shutdown();
  CheckClosed();
  std::puts("PASS: failed acknowledgement stops Prepare before resource mutation");

  // The guides, ray tracing, reflections and frame generation transfers too: 4 + 4 + 11 + 3 + 2, then the fence.
  for (unsigned failure : {1u, 2u, 5u, 9u, 19u, 22u, 24u, 25u}) {
    StartReady(game, "start transfer rollback test");
    bridge.shared->generation = 321;
    bridge.shared->color = 654;
    DWORD helper_before = 0;
    DWORD helper_after = 0;
    Check(GetProcessHandleCount(bridge.process, &helper_before), "helper handles before failed transfer");
    fail_transfer_at = failure;
    transfer_calls = 0;
    Check(!bridge_api::Prepare(device, 16, 16, true, true, DXGI_FORMAT_R10G10B10A2_UNORM, true), "injected transfer fails Prepare");
    fail_transfer_at = 0;
    Check(transfer_calls == failure, "reached requested transfer failure");
    Check(GetProcessHandleCount(bridge.process, &helper_after), "helper handles after rollback");
    Check(helper_before == helper_after, "remote handles rolled back without leak");
    // The helper's last set (here its numbers only) goes too: an empty set, which it read.
    Check(bridge.shared->generation == 322 && bridge.shared->color == 0 && bridge.shared->fence == 0 && bridge.shared->rt_positions == 0
          && bridge.width == 0 && !bridge.color.texture && !bridge.fence && bridge.watchdog.recovery == nullptr,
          "partial resources discarded, the helper's last set replaced by an empty one");
    Check(bridge.failed == (failure == 25u), "a texture's failure is tried again, the fence's turns the bridge off");
    bridge_api::Shutdown();
    CheckClosed();
  }
  std::puts("PASS: transfer failures across a full set (guides, ray tracing, reflections, frames, fence) roll back remote ownership and publication");

  // The helper ends while Prepare transfers a set (a texture's handle, then the fence's): said as the stopped helper with
  // its own status and its log, once, and nothing is closed in a process that is gone (no rollback warnings).
  for (unsigned ending : {19u, 25u}) {
    StartReady(game, "start helper-ends-in-Prepare test");
    const unsigned warnings_before_end = warnings.load();
    const unsigned exits_before_end = exit_lines.load();
    end_helper_at_transfer = ending;
    transfer_calls = 0;
    Check(!bridge_api::Prepare(device, 16, 16, true, true, DXGI_FORMAT_R10G10B10A2_UNORM, true), "a helper that ends in Prepare fails it");
    end_helper_at_transfer = 0;
    Check(transfer_calls >= ending, "reached the transfer the helper ended at");
    Check(bridge.failed && bridge.status.find("the helper stopped") != std::string::npos
          && bridge.status.find("renodx-tw-dlaa64.log") != std::string::npos, "the ended helper is named, with its log");
    Check(warnings.load() == warnings_before_end + 1, "one line for a helper that ended in Prepare, none for its handles");
    Check(ExitLogged(exits_before_end, "exit code 0x00000001", false), "the watcher logs the ended helper's own exit code, once");
    Check(bridge.width == 0 && !bridge.color.texture && !bridge.fence && bridge.watchdog.recovery == nullptr, "nothing kept of the set");
    bridge_api::Shutdown();
    CheckClosed();
  }

  // A helper that ends while the game runs, inside AMD's Ray Regeneration or not (R-2413): the watcher writes the first into the
  // marker beside the helper, and the add-on's own end after it wipes no call.
  for (const bool inside : {false, true}) {
    const std::filesystem::path path = bridge_api::internal::RayRegenerationMarker(bridge_api::internal::HelperPath());
    std::filesystem::remove(path);
    StartReady(game, "start for an end in AMD's code");
    {
      std::string error;
      twattila::dlaa_helper::RrgMarker marker;
      Check(marker.Open(path, 1, 1, 1, &error), "the marker");
      marker.Raise(twattila::dlaa_helper::RrgStep::DISPATCH);
    }
    bridge.shared->rt_di_ok = (inside ? bridge_api::RT_DI_OK_RAY_REGENERATION_INSIDE : 0u);
    const unsigned exits_before_end = exit_lines.load();
    Check(TerminateProcess(bridge.process, 1) != FALSE, "the helper ends");
    Check(ExitLogged(exits_before_end, "exit code 0x00000001", false), "its end is logged");
    Check(Reached([&] { return bridge.watchdog.failed.load(); }), "the watcher takes the end over");
    bridge_api::Shutdown();
    CheckClosed();
    twattila::dlaa_helper::RrgMarkerFile left = {};
    std::ifstream(path, std::ios::binary).read(reinterpret_cast<char*>(&left), sizeof(left));
    Check(left.faulted == (inside ? 1u : 0u) && left.running[static_cast<size_t>(twattila::dlaa_helper::RrgStep::DISPATCH)] == 1,
          "an end inside AMD's code stands in the marker, another end does not, the call stays in both");
    std::filesystem::remove(path);
  }
  std::puts("PASS: a helper that ends inside AMD's Ray Regeneration is marked by the watcher");
  std::puts("PASS: a helper that ends while Prepare transfers a set shows as the stopped helper, with one log line");

  // Prepare owns the set's handles and settings only. What the helper writes while Prepare makes the set stays.
  Check(bridge_api::internal::Start(device), "start publication test");
  HelperReady();
  bridge.shared->ready = 0;  // as before the helper's device is up
  const uint32_t device_before = bridge.shared->rt_device;
  helper_writes_during_transfer = true;
  Check(bridge_api::Prepare(device, 16, 16, true, true, DXGI_FORMAT_R10G10B10A2_UNORM, true), "complete resource setup publishes successfully");
  helper_writes_during_transfer = false;
  Check(bridge.width == 16 && bridge.shared->generation == 1 && bridge.shared->color != 0 && bridge.shared->fence != 0
        && bridge.shared->rt_positions != 0 && bridge.shared->rt_reflection != 0 && bridge.shared->fg_frame != 0
        && bridge.shared->fg_format == DXGI_FORMAT_R10G10B10A2_UNORM && bridge.watchdog.recovery != nullptr,
        "complete generation has its textures and both fence handles");
  Check(bridge.shared->ready == 1 && bridge.shared->rt_device > device_before && bridge.shared->rt_compact_ok == 77
        && std::strcmp(bridge.shared->status, "written by the helper during Prepare") == 0,
        "helper-owned fields written during Prepare survive its publication");
  Check(bridge_api::Prepare(device, 32, 32), "smaller set");
  // An exchange publishes two sets: an empty one (the old set goes first), then the new one.
  Check(bridge.shared->generation == 3 && bridge.shared->rt_positions == 0 && bridge.shared->diffuse_albedo == 0
        && bridge.shared->rt_reflection == 0 && bridge.shared->fg_frame == 0 && bridge.shared->color != 0,
        "a set without guides, ray tracing and frames clears their handles");
  // DLSS without Ray Reconstruction answered, then RR chosen (the guides): the new set's first traced frame goes by the
  // choice again (rt_core.hpp NrdAsked), not by the old set's "no RR".
  bridge.reconstruction_answered = true;
  bridge.reconstructing = false;
  // The last set goes on both sides first, else both stand in the card's memory (R-3020, R-2535): an empty set that says one follows,
  // answered before the next one is made. Each new set so is two numbers.
  watch_old_set = true;
  Check(bridge_api::Prepare(device, 32, 32, true), "a set with the guides");
  Check(old_set_gone && bridge.shared->set_exchange == 0, "the old set is let go on both sides before the next one is made");
  Check(bridge.shared->generation == 5 && !bridge.reconstruction_answered && !bridge.reconstructing,
        "a new set has no answer on Ray Reconstruction yet");
  const auto format_of = [](const bridge_api::Texture& guide) {
    D3D11_TEXTURE2D_DESC desc = {};
    guide.texture->GetDesc(&desc);
    return desc.Format;
  };
  Check(format_of(bridge.diffuse_albedo) == DXGI_FORMAT_R11G11B10_FLOAT && format_of(bridge.specular_albedo) == DXGI_FORMAT_R11G11B10_FLOAT,
        "both albedo guides in RTXPT's format");
  bridge_api::Release(true);
  Check(bridge.shared->generation == 6 && bridge.shared->color == 0 && bridge.shared->set_exchange == 0 && bridge.shared->fence == 0
            && bridge.watchdog.recovery == nullptr,
        "another anti-aliasing: an empty set, nothing follows");
  // Path-Traced Torch Light's three textures (PrepareOptions::torch_di, with ray tracing): published with the set, cleared by a
  // set without them and by the empty set; RENODX_TW_DI_NO_SURFACE=1 leaves the light surface out.
  const auto torch_di_set = [&] {
    return bridge_api::Prepare(device, 32, 32, true, true, DXGI_FORMAT_UNKNOWN, false, bridge_api::UPSCALER_DLSS, bridge_api::FG_BACKEND_DLSS, 0u, false,
                               {.torch_di = true});
  };
  const auto di_handles = [&] {
    return std::array{bridge.shared->rt_light_surface != 0, bridge.shared->rt_di_light[0] != 0, bridge.shared->rt_di_light[1] != 0};
  };
  Check(torch_di_set() && bridge.options.torch_di && di_handles() == std::array{true, true, true},
        "Path-Traced Torch Light's set publishes the light surface and both DI textures");
  Check(bridge_api::Prepare(device, 32, 32, true, true) && !bridge.options.torch_di && di_handles() == std::array{false, false, false},
        "a set without Path-Traced Torch Light clears its three handles");
  SetEnvironmentVariableW(L"RENODX_TW_DI_NO_SURFACE", L"1");
  Check(torch_di_set() && di_handles() == std::array{false, true, true}, "RENODX_TW_DI_NO_SURFACE=1: no light surface, both DI textures");
  SetEnvironmentVariableW(L"RENODX_TW_DI_NO_SURFACE", nullptr);
  // The sky's texture without the reflections (the haze on the Light Bounce's paths): published with ray tracing alone, 12 slices with
  // the fog's cube, else 6; the reflections' two stay away. Without ray tracing none.
  const auto sky_set = [&](bool ray_tracing, bool fog_sky) {
    return bridge_api::Prepare(device, 32, 32, true, ray_tracing, DXGI_FORMAT_UNKNOWN, false, bridge_api::UPSCALER_DLSS, bridge_api::FG_BACKEND_DLSS, 0u, false,
                               {.environment = true, .fog_sky = fog_sky});
  };
  const auto sky_slices = [&] {
    D3D11_TEXTURE2D_DESC desc = {};
    if (bridge.shared->rt_environment != 0 && bridge.rt_environment.texture) bridge.rt_environment.texture->GetDesc(&desc);
    return desc.ArraySize;
  };
  Check(sky_set(true, true) && bridge.options.fog_sky && sky_slices() == 12 && bridge.shared->rt_reflection == 0 && bridge.shared->rt_specular == 0,
        "the sky's texture and the fog's cube without the reflections");
  Check(sky_set(true, false) && !bridge.options.fog_sky && sky_slices() == 6, "that set without the fog's cube");
  Check(sky_set(false, true) && !bridge.options.fog_sky && sky_slices() == 0, "no sky without ray tracing");
  // The sun's share out of the torches' memory and its colour (PrepareOptions::sun_share, sun_share_tint): with those textures alone.
  const auto share_set = [&](bool torch_di) {
    return bridge_api::Prepare(device, 32, 32, true, true, DXGI_FORMAT_UNKNOWN, false, bridge_api::UPSCALER_DLSS, bridge_api::FG_BACKEND_DLSS, 0u, false,
                               {.torch_di = torch_di, .sun_share = true, .sun_share_tint = true});
  };
  const auto share_handles = [&] { return std::array{bridge.shared->rt_sun_share != 0, bridge.shared->rt_sun_share_tint != 0}; };
  Check(share_set(true) && share_handles() == std::array{true, true}, "the sun's share and its colour published with Path-Traced Torch Light's set");
  Check(share_set(false) && share_handles() == std::array{false, false}, "no share of the sun without Path-Traced Torch Light");
  Check(share_set(true) && share_handles() == std::array{true, true}, "the sun's share published again");
  bridge_api::Release(true);
  Check(share_handles() == std::array{false, false} && !bridge.rt_sun_share.texture && !bridge.rt_sun_share_tint.texture,
        "the empty set clears the sun's share and its colour");
  Check(di_handles() == std::array{false, false, false} && !bridge.rt_light_surface.texture && !bridge.rt_di_light[0].texture,
        "the empty set clears Path-Traced Torch Light's handles and lets its textures go");
  // The textures one effect alone fills (PrepareOptions::bounce, light_mask, tint): a host that does not name them has all four, each
  // option takes its own out and none else, a set with all of them again has them again.
  const auto effect_set = [&](bool bounce, bool light_mask, bool tint) {
    return bridge_api::Prepare(device, 32, 32, true, true, DXGI_FORMAT_UNKNOWN, false, bridge_api::UPSCALER_DLSS, bridge_api::FG_BACKEND_DLSS, 0u, false,
                               {.bounce = bounce, .light_mask = light_mask, .tint = tint})
           && bridge.shared->rt_vertices != 0 && bridge.shared->rt_positions != 0 && bridge.shared->rt_sun != 0 && bridge.shared->rt_visibility != 0
           && bridge.shared->rt_ambient != 0 && bridge.shared->rt_fog != 0 && bridge.shared->rt_fog_lights != 0;
  };
  const auto effect_handles = [&] {
    const std::array handles = {bridge.shared->rt_light != 0, bridge.shared->rt_bounce != 0, bridge.shared->rt_light_mask != 0, bridge.shared->rt_tint != 0};
    const std::array textures = {bridge.rt_light.texture != nullptr, bridge.rt_bounce.texture != nullptr, bridge.rt_light_mask.texture != nullptr,
                                 bridge.rt_tint.texture != nullptr};
    Check(handles == textures, "a texture and its handle come and go together");
    return handles;
  };
  Check(bridge_api::Prepare(device, 32, 32, true, true) && effect_handles() == std::array{true, true, true, true}, "a host that names none has all four");
  Check(effect_set(false, true, true) && effect_handles() == std::array{false, false, true, true}, "no Light Bounce, no reflections: neither light nor bounce");
  Check(effect_set(true, false, true) && effect_handles() == std::array{true, true, false, true}, "no local lights: no light mask");
  Check(effect_set(true, true, false) && effect_handles() == std::array{true, true, true, false}, "no Coloured Shadows: no tint");
  Check(effect_set(false, false, false) && effect_handles() == std::array{false, false, false, false}, "sun shadows and AO alone: none of the four");
  Check(effect_set(true, true, true) && effect_handles() == std::array{true, true, true, true}, "all four again");
  bridge_api::Release(true);
  bridge_api::Shutdown();
  CheckClosed();
  std::puts("PASS: Prepare publishes complete sets field by field; the helper's own fields survive a Prepare they straddle");

  // D3D11 destroys released objects some time after the next flush: the count once it stays for half a second.
  const auto settled_handles = [&] {
    DWORD count = 0;
    DWORD last = 0;
    for (int same = 0, polls = 0; same < 5 && polls < 100; ++polls) {
      last = count;
      game.context->Flush();
      Sleep(100);
      Check(GetProcessHandleCount(GetCurrentProcess(), &count), "handle count");
      same = (count == last ? same + 1 : 0);
    }
    return count;
  };
  const DWORD before = settled_handles();
  for (int iteration = 0; iteration < 40; ++iteration) {
    StartReady(game, "start a fresh session");
    Check(bridge.shared->generation == 0, "fresh session has no old generation");
    HANDLE watcher_witness = nullptr;
    Check(DuplicateHandle(GetCurrentProcess(), bridge.watcher, GetCurrentProcess(), &watcher_witness,
                          SYNCHRONIZE, FALSE, 0), "retain watcher witness");
    if (iteration % 2 == 0) {
      SetEvent(bridge.request);
      Check(WaitForSingleObject(child_witness, END_LIMIT) == WAIT_OBJECT_0, "natural helper exit");
    }
    if (iteration % 4 == 1) Check(bridge_api::Prepare(device, 16, 16), "a set to release with the unload");
    bridge_api::Shutdown();
    Check(WaitForSingleObject(watcher_witness, 0) == WAIT_OBJECT_0, "shutdown joined actual watcher exit");
    CloseHandle(watcher_witness);
    CheckClosed();
    bridge_api::Shutdown();
    CheckClosed();
  }
  const DWORD after = settled_handles();
  // A leak comes back with every reload of its kind; the rarest kind, with a set, ran 10 times. A full PC's own few (the threads of D3D11 and
  // of the driver come and go: the same program was red once and 387 -> 387 four minutes later) are fewer than half of that, more or less.
  std::printf("  handles before %lu, after 40 reloads %lu\n", before, after);
  // Said here, counted at the end: the cases below say theirs all the same.
  const bool handles_kept = after < before + 5;
  std::puts(handles_kept ? "PASS: 40 reloads, natural/forced exit, joined watcher, idempotence" : "FAIL: repeated reload does not leak handles");

  // A helper that stops before it is ready: its own reason, said once, however often the game asks again.
  SetEnvironmentVariableW(L"RENODX_TW_TEST_STUB_DIES", L"1");
  const unsigned exits_before_stop = exit_lines.load();
  Check(bridge_api::internal::Start(device), "start a helper that stops at once");
  SetEnvironmentVariableW(L"RENODX_TW_TEST_STUB_DIES", nullptr);
  Check(WaitForSingleObject(bridge.process, END_LIMIT) == WAIT_OBJECT_0, "helper stopped at start");
  Reached([&] { return bridge.watchdog.failed.load(); });
  Check(ExitLogged(exits_before_stop, "exit code 0x00000004: no D3D11.4 device", false), "its exit code and meaning logged by the watcher");
  unsigned warnings_before = warnings.load();
  Check(!bridge_api::Prepare(device, 16, 16), "no set for a stopped helper");
  Check(bridge.failed && bridge.status.find("stub: no device") != std::string::npos
        && bridge.status.find("renodx-tw-dlaa64.log") != std::string::npos, "the stopped helper's own reason and its log are named");
  Check(warnings.load() == warnings_before + 1, "the stop is logged");
  for (int frame = 0; frame < 100; ++frame) {
    Check(!bridge_api::Prepare(device, 16, 16) && !RequestAs(game, bridge_api::EVALUATE, HEALTHY), "off after the stop");
    bridge_api::BeforeSharedWrites(game.context.Get());
  }
  Check(warnings.load() == warnings_before + 1, "a failure is logged once, not at every call");
  bridge_api::Shutdown();
  CheckClosed();
  std::puts("PASS: a helper that stops at start shows its own reason; 100 more frames log nothing");

  // R-2381 H1: this add-on beside the helper of the bridge before it: the block refused, said once, DLSS and ray tracing off.
  // Control: a helper that takes this version reads the same block and is ready.
  SetEnvironmentVariableW(L"RENODX_TW_TEST_STUB_VERSION", std::to_wstring(bridge_api::VERSION - 1).c_str());
  const unsigned exits_before_refusal = exit_lines.load();
  Check(bridge_api::internal::Start(device), "start a helper of the bridge before this one");
  SetEnvironmentVariableW(L"RENODX_TW_TEST_STUB_VERSION", nullptr);
  Check(WaitForSingleObject(bridge.process, END_LIMIT) == WAIT_OBJECT_0, "the older helper refused the block");
  Reached([&] { return bridge.watchdog.failed.load(); });
  Check(ExitLogged(exits_before_refusal, "exit code 0x00000003: another bridge version", false), "the refusal logged with its meaning");
  warnings_before = warnings.load();
  for (int frame = 0; frame < 100; ++frame) {
    Check(!bridge_api::Prepare(device, 16, 16, true, true) && !RequestAs(game, bridge_api::EVALUATE, HEALTHY)
              && !bridge_api::TraceScene(game.context.Get(), {.flags = bridge_api::RT_SUN_SHADOWS, .width = 16, .height = 16}),
          "DLSS and ray tracing off beside an older helper");
    bridge_api::BeforeSharedWrites(game.context.Get());
  }
  Check(bridge.failed && warnings.load() == warnings_before + 1, "an older helper is said once, not at every call");
  bridge_api::Shutdown();
  CheckClosed();
  SetEnvironmentVariableW(L"RENODX_TW_TEST_STUB_VERSION", std::to_wstring(bridge_api::VERSION).c_str());
  StartReady(game, "start a helper of this bridge (control)");
  SetEnvironmentVariableW(L"RENODX_TW_TEST_STUB_VERSION", nullptr);
  bridge_api::Shutdown();
  CheckClosed();
  std::puts("PASS: an older helper refuses this bridge's block: one line, DLSS and ray tracing off for 100 frames, no crash");

  // Healthy: the answer first, the GPU work 100 ms later; then half a minute with nothing asked. Nothing may end the helper.
  StartReady(game, "start healthy control", WITH_DEVICE);
  Check(bridge_api::Prepare(device, 16, 16), "healthy resources");
  bridge.metres_per_unit = 10.f;
  Check(RequestAs(game, bridge_api::EVALUATE, HEALTHY) && bridge.shared->metres_per_unit == 10.f,
        "healthy acknowledged request, with the unit the game set since the start (WH3's campaign map)");
  game.QueueTail();
  const bool healthy_tail = game.TailReached();
  DWORD healthy_exit = 0;
  GetExitCodeProcess(bridge.process, &healthy_exit);
  std::printf("  the set's fence: %u signals, %u waits through the hooks, %u held\n", fence_signals, fence_waits, held_waits);
  std::printf("  healthy: tail %llu of %llu, the set's fence %llu, the helper's exit code 0x%lX, the game's device 0x%lX, %s\n", game.tail->GetCompletedValue(),
              game.tail_value, bridge.fence->GetCompletedValue(), healthy_exit, game.device->GetDeviceRemovedReason(), bridge.shared->status);
  Check(healthy_tail && bridge.fence->GetCompletedValue() == 2, "healthy GPU completion");
  processes_created = 0;
  Sleep(32000);
  Check(!bridge.watchdog.failed.load() && WaitForSingleObject(bridge.process, 0) == WAIT_TIMEOUT && processes_created.load() == 0
        && bridge.shared->fence_completed == 2 && bridge.shared->fence_generation == bridge.shared->generation,
        "a helper with nothing outstanding is left alone for 32 s");
  // The unload with a live helper and a wait still queued: quick, no recovery process, no device, nothing waited for.
  bridge.steady[bridge_api::EVALUATE] = true;
  Check(RequestAs(game, bridge_api::EVALUATE, STUCK_AFTER_ANSWER), "a request left unfinished at the unload");
  const ComPtr<ID3D11Fence> left_fence = bridge.fence;
  // Its time counts from the helper's end, which the unload waits for (5 s at most) and a loaded PC draws out.
  std::atomic<ULONGLONG> unload_from = GetTickCount64();
  std::thread end_clock([&unload_from] {
    if (WaitForSingleObject(child_witness, END_LIMIT) == WAIT_OBJECT_0) unload_from = GetTickCount64();
  });
  bridge_api::Shutdown();
  const ULONGLONG unloaded = GetTickCount64();
  end_clock.join();
  const ULONGLONG unload_ms = unloaded - std::min(unloaded, unload_from.load());
  // The set's fence stays at the game's own signal (3), or the end of the helper that had it open leaves it at all ones (as
  // in the failure cases below; on the card too, 12-22): never at 4, a recovery's value, and never by the game's device lost.
  const uint64_t left_value = left_fence->GetCompletedValue();
  const HRESULT game_device = game.device->GetDeviceRemovedReason();
  std::printf("  the unload: %llu ms past the helper's end, the set's fence %llu, the game's device 0x%lX, %u processes made\n", unload_ms, left_value,
              game_device, processes_created.load());
  Check(unload_ms < 2000 && processes_created.load() == 0, "the unload neither waits for the GPU nor starts a recovery");
  Check(game_device == S_OK && (left_value == 3 || left_value == UINT64_MAX), "the unload frees no wait itself and the game's device lives");
  CheckClosed();
  // In a game the device and its waits go with the unload; here the device stays, so its queue is freed by hand.
  const HANDLE rescue_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  Check(rescue_event != nullptr, "the test's rescue event");
  {
    HRESULT error = E_FAIL;
    HANDLE left_handle = nullptr;
    ComPtr<ID3D12Fence> left_fence12;
    Check(SUCCEEDED(left_fence->CreateSharedHandle(nullptr, GENERIC_ALL, nullptr, &left_handle))
          && SUCCEEDED(MakeHelperDevice()->OpenSharedHandle(left_handle, IID_PPV_ARGS(left_fence12.GetAddressOf())))
          && twattila::dlaa_helper::SignalAbandoned(left_fence12.Get(), rescue_event, GetCurrentProcess(), 4, END_LIMIT, &error),
        "free the wait the unload left");
    CloseHandle(left_handle);
    game.QueueTail();
    Check(game.TailReached(), "queue clean for the next case");
  }
  std::puts("PASS: healthy work completes; 32 s idle and the unload start no recovery");

  // An evaluation the helper failed is not in its upscaler's history: the next evaluation resets it, whether the failure
  // was read at once or, after a steady request, with the next one. A failed trace owes none (R-2322a S4).
  StartReady(game, "start failed evaluation test", WITH_DEVICE);
  Check(bridge_api::Prepare(device, 16, 16), "the set");
  Check(RequestAs(game, bridge_api::TRACE_SCENE, HEALTHY) && RequestAs(game, bridge_api::EVALUATE, HEALTHY), "requests that make the next ones steady");
  Check(RequestAs(game, bridge_api::TRACE_SCENE, NO_RESULT) && RequestAs(game, bridge_api::EVALUATE, HEALTHY) && !bridge.reset_next[bridge_api::EVALUATE],
        "a failed trace asks for no reset");
  Check(RequestAs(game, bridge_api::EVALUATE, NO_RESULT) && bridge.pending && !bridge.reset_next[bridge_api::EVALUATE], "a steady evaluation, its failure not read yet");
  Check(!RequestAs(game, bridge_api::TRACE_SCENE, NO_RESULT) && bridge.reset_next[bridge_api::EVALUATE], "the failure read with the next request: a reset owed");
  bridge.reset_next = {};
  Check(!RequestAs(game, bridge_api::EVALUATE, NO_RESULT) && bridge.reset_next[bridge_api::EVALUATE], "a failure waited for: a reset owed");
  // NGX's render sizes: their answer is the block's, so no request for them is steady.
  Check(RequestAs(game, bridge_api::ASK_RENDER_SIZES, HEALTHY) && !bridge.pending && RequestAs(game, bridge_api::ASK_RENDER_SIZES, HEALTHY) && !bridge.pending,
        "a request for the render sizes always waits for its answer");
  bridge_api::Shared* const block = bridge.shared;
  Check(!bridge_api::NgxRenderSizes(bridge_api::RENDER_SIZES_DLSS, {bridge.width, bridge.height}), "no sizes before the helper wrote them");
  block->render_sizes[bridge_api::RENDER_SIZES_DLSS][bridge_api::RENDER_SIZES_BALANCED] = {.width = 9, .height = 9, .min_width = 8, .min_height = 8,
                                                                                           .max_width = 16, .max_height = 16};
  block->render_sizes_ultra_quality[bridge_api::RENDER_SIZES_DLSS] = {.width = 12, .height = 12};
  block->render_sizes_output_width = 16;
  block->render_sizes_output_height = 16;
  block->render_sizes_known = 1u << bridge_api::RENDER_SIZES_DLSS;
  Check(bridge_api::NgxRenderSizes(bridge_api::RENDER_SIZES_DLSS, {bridge.width, bridge.height})->at(bridge_api::RENDER_SIZES_BALANCED).width == 9
            && bridge_api::NgxRenderSizes(bridge_api::RENDER_SIZES_DLSS, {bridge.width, bridge.height})->at(bridge_api::RENDER_SIZES_ULTRA_QUALITY).width == 12
            && !bridge_api::NgxRenderSizes(bridge_api::RENDER_SIZES_RR, {bridge.width, bridge.height}),
        "the sizes of the feature that answered alone");
  block->render_sizes_output_width = 32;
  Check(!bridge_api::NgxRenderSizes(bridge_api::RENDER_SIZES_DLSS, {bridge.width, bridge.height}), "another output size's sizes are not this set's");
  // DLSS could not start in the helper (no nvngx_dlss.dll): said once, FSR in its place for the session (S05 F7).
  const auto evaluate = [&] {
    HookContext(game.context4.Get());
    return bridge_api::Evaluate(game.context.Get(), 16, 16, 0.f, 0.f, true, HEALTHY);
  };
  Check(evaluate() && !bridge_api::DlssRefused(), "DLSS not refused");
  block->dlss_refused = bridge_api::DLSS_REFUSED_START;
  const unsigned warned = warnings.load();
  Check(evaluate() && bridge_api::DlssRefused() && warnings == warned + 1, "DLSS refused: FSR in its place, one line");
  block->dlss_refused = 0;
  Check(evaluate() && bridge_api::DlssRefused() && warnings == warned + 1, "and it stays so");
  Check(bridge_api::DlssRefused({.preset = 1}) && bridge_api::DlssRefused({.upscaler = 1}) && evaluate() && bridge_api::DlssRefused(),
        "whatever the player chooses");
  // Ray Reconstruction, which has a DLL of its own, chosen behind a choice without it (R-3340): asked for once more, and only once.
  const bridge_api::DlssChoice reconstructs = {.ray_reconstruction = 2, .preset = 1};
  block->dlss_refused = bridge_api::DLSS_REFUSED_START;
  Check(!bridge_api::DlssRefused(reconstructs) && evaluate() && block->dlss_refused == 0 && !bridge_api::DlssRefused(reconstructs),
        "Ray Reconstruction chosen: asked for though DLSS could not start");
  block->dlss_refused = bridge_api::DLSS_REFUSED_START;
  Check(evaluate() && bridge_api::DlssRefused(reconstructs) && bridge_api::DlssRefused({.preset = 1}) && bridge_api::DlssRefused(reconstructs)
            && bridge_api::DlssRefused({.ray_reconstruction = 1, .preset = 2}) && evaluate() && bridge_api::DlssRefused(),
        "neither can start: not asked again, whatever the player chooses");
  Check(bridge_api::DlssRefusalText().find("until ray tracing is on") != std::string::npos, "refused without rays: the player is told that they bring it back");
  bridge.guides = true;
  Check(evaluate() && block->dlss_refused == 0 && !bridge_api::DlssRefused(reconstructs), "refused without rays: asked for again once they are on");
  // Rays that ask for no guides beside FSR (hard sun shadows alone) bring it back too, once.
  bridge.guides = false;
  bridge.ray_tracing = false;
  block->dlss_refused = bridge_api::DLSS_REFUSED_START;
  Check(evaluate() && bridge_api::DlssRefused(reconstructs), "refused without rays again");
  bridge.ray_tracing = true;
  Check(evaluate() && block->dlss_refused == 0 && !bridge_api::DlssRefused(reconstructs), "rays without guides: asked for again too");
  block->dlss_refused = bridge_api::DLSS_REFUSED_START;
  Check(evaluate() && evaluate() && bridge_api::DlssRefused(reconstructs), "and only once");
  bridge.ray_tracing = false;
  // A new set's first frame can have none of Ray Reconstruction's guides yet: DLSS alone is asked there, and its refusal ends nothing.
  const bridge_api::RayReconstruction reconstructed = {};
  bridge.dlss_refusal.refused = 0;
  bridge.guides = true;
  block->dlss_refused = bridge_api::DLSS_REFUSED_START;
  Check(!bridge_api::DlssRefused(reconstructs) && evaluate() && !bridge_api::DlssRefused(reconstructs) && evaluate() && block->dlss_refused == 0
            && !bridge_api::DlssRefused(reconstructs),
        "one frame without Ray Reconstruction's guides: DLSS's refusal ends nothing");
  block->dlss_refused = bridge_api::DLSS_REFUSED_START;
  HookContext(game.context4.Get());
  Check(bridge_api::Evaluate(game.context.Get(), 16, 16, 0.f, 0.f, true, HEALTHY, &reconstructed) && block->dlss_refused == 0 && !bridge_api::DlssRefused(reconstructs),
        "nor does its word where it comes late, behind a frame with them");
  block->dlss_refused = bridge_api::DLSS_REFUSED_START;
  Check(evaluate() && !bridge_api::DlssRefused(reconstructs) && evaluate(), "another frame without them, a frame with them between");
  // Nor do many of them (a menu): Ray Reconstruction has a DLL and a support query of its own. The second request takes the word back.
  bool goes_on = true;
  for (int frame = 0; frame < 3; ++frame) {
    block->dlss_refused = bridge_api::DLSS_REFUSED_START;
    goes_on = evaluate() && !bridge_api::DlssRefused(reconstructs) && evaluate() && block->dlss_refused == 0 && goes_on;
  }
  Check(goes_on, "more of them in a row: a DLSS that can not start ends nothing");
  // A feature refused is another creation each time: the second in a row counts, until the player's next choice.
  HookContext(game.context4.Get());
  Check(bridge_api::Evaluate(game.context.Get(), 16, 16, 0.f, 0.f, true, HEALTHY, &reconstructed), "a frame with the guides");
  block->dlss_refused = bridge_api::DLSS_REFUSED_FEATURE;
  Check(evaluate() && !bridge_api::DlssRefused(reconstructs) && evaluate(), "a feature refused in one frame without them: asked for again");
  block->dlss_refused = bridge_api::DLSS_REFUSED_FEATURE;
  Check(evaluate() && bridge_api::DlssRefused(reconstructs) && bridge.dlss_refusal.refused == bridge_api::DLSS_REFUSED_FEATURE,
        "in a second one in a row: refused");
  const bridge_api::DlssChoice next_choice = {.ray_reconstruction = 2, .preset = 2};
  Check(!bridge_api::DlssRefused(next_choice) && evaluate() && block->dlss_refused == 0, "the player's next choice: asked for again");
  block->dlss_refused = bridge_api::DLSS_REFUSED_FEATURE;
  Check(evaluate() && !bridge_api::DlssRefused(next_choice) && evaluate(), "and its first frame without them ends nothing either");
  bridge.guides = false;
  bridge.dlss_refusal.refused = 0;
  // A feature refused (RULED 12-25): FSR in its place until the player's choice or the output size is another one; the helper hears of it.
  const bridge_api::DlssChoice chosen = {.preset = 11, .quality = 0.5f};
  Check(!bridge_api::DlssRefused(chosen), "DLSS not refused again");
  const auto refused_again = [&](const bridge_api::DlssChoice& choice) {
    block->dlss_refused = bridge_api::DLSS_REFUSED_FEATURE;
    const unsigned before = warnings.load();
    bool all = evaluate() && warnings == before + 1;
    for (int frame = 0; frame < 3; ++frame) all = bridge_api::DlssRefused(choice) && evaluate() && all;
    return all && warnings == before + 1 && block->dlss_refused == bridge_api::DLSS_REFUSED_FEATURE;
  };
  Check(refused_again(chosen), "a feature refused: FSR in its place, one line, the helper's word stays");
  bridge_api::DlssChoice last = chosen;
  for (const bridge_api::DlssChoice& next : {bridge_api::DlssChoice{.preset = 12, .quality = 0.5f}, bridge_api::DlssChoice{.preset = 12, .quality = 1.f},
                                             bridge_api::DlssChoice{.ray_reconstruction = 2, .preset = 12, .quality = 1.f},
                                             bridge_api::DlssChoice{.upscaler = bridge_api::UPSCALER_FSR, .ray_reconstruction = 2, .preset = 12, .quality = 1.f}}) {
    Check(!bridge_api::DlssRefused(next) && block->dlss_refused == bridge_api::DLSS_REFUSED_FEATURE, "another choice: DLSS is asked for again");
    Check(evaluate() && block->dlss_refused == 0 && !bridge_api::DlssRefused(next), "the helper hears of it with the next request");
    Check(refused_again(next), "refused there too: FSR again, one line");
    last = next;
  }
  bridge.dlss_refusal.output = {17, 16};
  Check(evaluate() && block->dlss_refused == 0 && !bridge_api::DlssRefused(last), "another output size: asked for again");
  // The card can't trace rays: said once, the settings without them for the session; a start on its way is no refusal.
  strncpy_s(block->rt_status, "Ray tracing starts: its device is being made", _TRUNCATE);
  Check(evaluate() && !bridge_api::RaysRefused(), "ray tracing's start is no refusal");
  strncpy_s(block->rt_status, bridge_api::NO_RAY_TRACING, _TRUNCATE);
  const unsigned rays_warned = warnings.load();
  Check(evaluate() && bridge_api::RaysRefused() && warnings == rays_warned + 1, "no DXR 1.1: no rays, one line");
  block->rt_status[0] = '\0';
  Check(evaluate() && bridge_api::RaysRefused() && warnings == rays_warned + 1, "and it stays so");
  // A game that traces without an upscaler (Shogun 2): by the trace request alone.
  bridge.rays_refused = false;
  bridge.ray_tracing = true;
  strncpy_s(block->rt_status, bridge_api::NO_RAY_TRACING, _TRUNCATE);
  HookContext(game.context4.Get());
  Check(bridge_api::TraceScene(game.context.Get(), {.width = 16, .height = 16}) && bridge_api::RaysRefused() && warnings == rays_warned + 2,
        "no DXR 1.1 by a trace request: no rays, one line");
  block->rt_status[0] = '\0';
  bridge.ray_tracing = false;
  bridge.rays_refused = false;
  game.QueueTail();
  Check(game.TailReached(), "nothing left waiting");
  block->preset = 0;  // after the last (steady) evaluation's work: the stub reads it there
  // The optional textures: made when asked for, and a change makes a new set.
  const uint32_t generation = block->generation;  // an empty set comes before each next one
  Check(bridge_api::Prepare(device, 16, 16, false, false, DXGI_FORMAT_UNKNOWN, false, bridge_api::UPSCALER_DLSS, bridge_api::FG_BACKEND_DLSS, 0, false,
                            {.exposure_texture = true, .fg_motion = true})
            && block->generation == generation + 2 && bridge.dlss_exposure_texture.texture && block->dlss_exposure_texture != 0 && !bridge.fg_motion.texture
            && block->fg_motion == 0,
        "the exposure texture, and no motion of its own without frame generation");
  Check(bridge_api::Prepare(device, 16, 16, false, false, DXGI_FORMAT_R10G10B10A2_UNORM, false, bridge_api::UPSCALER_DLSS, bridge_api::FG_BACKEND_DLSS, 0, false,
                            {.fg_motion = true})
            && block->generation == generation + 4 && !bridge.dlss_exposure_texture.texture && block->dlss_exposure_texture == 0 && bridge.fg_motion.texture
            && block->fg_motion != 0,
        "frame generation's own motion");
  // A card that can not trace rays: a set asked for with them has none of their textures, and is not made again each frame.
  bridge.rays_refused = true;
  const auto prepare_with_rays = [&] { return bridge_api::Prepare(device, 16, 16, false, true, DXGI_FORMAT_UNKNOWN, true); };
  Check(prepare_with_rays() && block->generation == generation + 6 && !bridge.ray_tracing && !bridge.reflections && !bridge.rt_vertices.texture
            && block->rt_vertices == 0,
        "a card without rays: a set without their textures");
  Check(prepare_with_rays() && block->generation == generation + 6, "and that set is kept");
  bridge.rays_refused = false;
  bridge_api::Shutdown();
  CheckClosed();
  std::puts("PASS: a failed evaluation resets the next one; NGX's render sizes; the optional textures");

  struct Case {
    const char* name;
    uint32_t mode;
    bool steady;
    bridge_api::RequestKind kind;
  };
  // Stuck work is given 30 s by the watcher, which says so; the others are noticed at once, without that line.
  for (const Case& test : {Case{"exit after answer, first request", EXITS_AFTER_ANSWER, false, bridge_api::EVALUATE},
                           Case{"exit after answer, steady request", EXITS_AFTER_ANSWER, true, bridge_api::EVALUATE},
                           Case{"exit after answer, present (deferred wait)", EXITS_AFTER_ANSWER, false, bridge_api::PRESENT_FRAME},
                           Case{"no answer, steady request", SILENT, true, bridge_api::EVALUATE},
                           Case{"answer but GPU work never arrives", STUCK_AFTER_ANSWER, false, bridge_api::EVALUATE}}) {
    StartReady(game, "start failure case", WITH_DEVICE);
    // An older set first, its wait still queued when the next set is made: both are the recovery's.
    Check(bridge_api::Prepare(device, 16, 16), "first set");
    Check(RequestAs(game, bridge_api::EVALUATE, STUCK_AFTER_ANSWER), "first set's request answered without GPU work");
    const ComPtr<ID3D11Fence> first_fence = bridge.fence;
    Check(bridge_api::Prepare(device, 32, 32), "second set");
    Check(bridge.watchdog.retired.size() == 1 && bridge.watchdog.retired[0].value == 2, "the first set's unfinished wait is kept");
    bridge.steady[test.kind] = test.steady;
    warnings_before = warnings.load();
    const unsigned exits_before = exit_lines.load();
    const unsigned stuck_before = stuck_lines.load();
    processes_created = 0;
    // The silent helper's end read as not gone after the watcher's 5 s, then the rescue's exit code not read.
    fake_still_active = (test.mode == SILENT);
    fail_exit_read = (test.mode == SILENT);
    Check(RequestAs(game, test.kind, test.mode), "request sent");
    if (test.mode == SILENT) {
      Check(bridge_api::internal::Answer(200, false) == bridge_api::internal::Answered::FAILED && bridge.status.find("did not answer a steady request in 200 ms") != std::string::npos,
            "no answer within the wait, said as a timeout");
    }
    if (test.kind == bridge_api::PRESENT_FRAME) {
      HookContext(game.context4.Get());
      bridge_api::BeforeSharedWrites(game.context.Get());
    }
    game.QueueTail();
    const ULONGLONG waits_from = GetTickCount64();
    Check(game.TailReached(), "the game's GPU gets past every wait on the helper");
    std::printf("  %s: past every wait after %llu ms\n", test.name, GetTickCount64() - waits_from);
    Check(stuck_lines.load() - stuck_before == (test.mode == STUCK_AFTER_ANSWER ? 1u : 0u), "ended as stuck after 30 s: the stuck work alone");
    // The first set's fence was closed by the helper, so its value is the recovery's. A helper ended with the second
    // set's fence open can leave that one at all ones (seen on the software adapter): its waits pass without the recovery.
    const uint64_t second_value = bridge.fence->GetCompletedValue();
    Check(first_fence->GetCompletedValue() == 2 && (second_value == 2 || (test.mode != EXITS_AFTER_ANSWER && second_value == UINT64_MAX)),
          "the fences are where the recovery or the ended helper left them");
    Check(bridge.watchdog.failed.load() && WaitForSingleObject(bridge.process, END_LIMIT) == WAIT_OBJECT_0, "the helper is gone");
    Check(Reached([] { return processes_created.load() != 0; }) && processes_created.load() == 1, "one recovery process, once");
    // After the failure nothing waits again and nothing more is logged: the watcher ends after its last line.
    Check(WaitForSingleObject(bridge.watcher, END_LIMIT) == WAIT_OBJECT_0, "the watcher ended after the recovery");
    const unsigned warnings_after = warnings.load();
    for (int frame = 0; frame < 100; ++frame) {
      Check(!bridge_api::Prepare(device, 32, 32) && !RequestAs(game, bridge_api::EVALUATE, HEALTHY), "off after the failure");
      bridge_api::BeforeSharedWrites(game.context.Get());
    }
    Check(warnings.load() - warnings_after <= 1 && warnings_after - warnings_before <= 3, "the failure is logged once");
    // A helper that ended by itself: its own code; one the watcher ended: the watcher's.
    if (test.mode == EXITS_AFTER_ANSWER) {
      Check(ExitLogged(exits_before, "exit code 0x00000000: ended normally", false), "the helper's own end logged once");
    } else if (test.mode == SILENT) {
      Check(ExitLogged(exits_before, "the helper did not end within 5 s after the watcher ended it.", false), "STILL_ACTIVE said as not ended");
      // The watcher ended (above) after both reads and the rescue's line.
      Check(!fake_still_active && !fail_exit_read,
            "both exit-code reads were the bridge's");
      const std::unique_lock lock(exit_line_mutex);
      Check(last_rescue_line.find("was not freed (the rescue's exit code not read (error 5))") != std::string::npos,
            "the rescue's unread exit code said as such, not as the addon's end");
    } else {
      Check(ExitLogged(exits_before, "exit code 0xE0000010: ended by the addon", true), "the watcher's end logged once");
    }
    game.QueueTail();
    Check(game.TailReached(), "no wait queued after the failure");
    Check(processes_created.load() == 1, "no second recovery");
    bridge_api::Shutdown();
    CheckClosed();
    std::printf("PASS: %s: both sets' waits freed by the recovery process, logged once\n", test.name);
  }

  // Another D3D11 device of the process ends (a probe's, an overlay's) while the game's GPU waits on the helper: the set,
  // its recovery and the wait stay, so a helper that stops later is still freed (Shogun 2, Divinity, Rome Remastered,
  // Ryse and Expeditions released the set at any device's end, and the older set's wait was then nobody's).
  StartReady(game, "start other-device test", WITH_DEVICE);
  {
    Check(bridge_api::Prepare(device, 16, 16), "the set");
    Check(RequestAs(game, bridge_api::EVALUATE, STUCK_AFTER_ANSWER), "a request whose GPU work never arrives");
    const ComPtr<ID3D11Fence> first_fence = bridge.fence;
    const HANDLE recovery = bridge.watchdog.recovery;
    const uint64_t waited = bridge.watchdog.waited.load();
    {
      const ComPtr<ID3D11Device> other = MakeGameDevice(nullptr);
      bridge_api::OnDestroyDevice(other.Get());
    }
    Check(bridge.width == 16 && bridge.device && bridge.fence == first_fence && bridge.watchdog.recovery == recovery
          && bridge.watchdog.waited.load() == waited && waited != 0, "another device's end leaves the set, its recovery and its wait");
    Check(bridge_api::Prepare(device, 32, 32), "a second set");
    Check(RequestAs(game, bridge_api::EVALUATE, STUCK_AFTER_ANSWER), "the helper closes the first set's fence");
    processes_created = 0;
    TerminateProcess(bridge.process, 1);
    game.QueueTail();
    Check(game.TailReached(), "the game's GPU gets past the first set's wait");
    Check(first_fence->GetCompletedValue() == 2 && processes_created.load() == 1, "freed by the recovery");
    bridge_api::OnDestroyDevice(device);
    Check(bridge.width == 0 && !bridge.device && !bridge.fence && bridge.watchdog.recovery == nullptr && bridge.watchdog.retired.empty(),
          "the bridge's own device's end releases it");
  }
  bridge_api::Shutdown();
  CheckClosed();
  std::puts("PASS: another device's end leaves the set and its recovery; the bridge's own device's end releases it");

  // A helper whose fence went answers a steady request with its own value and signals nothing, while the game's GPU
  // already waits for the next value: no answer, so the watcher ends the helper and the recovery frees the wait (the
  // helper reads the fence as all ones, which the stuck test never counts).
  StartReady(game, "start fence-less answer test", WITH_DEVICE);
  {
    Check(bridge_api::Prepare(device, 16, 16), "the set");
    Check(RequestAs(game, bridge_api::EVALUATE, HEALTHY), "a request that makes the next one steady");
    Check(RequestAs(game, bridge_api::EVALUATE, FENCELESS) && bridge.pending, "a steady request, its wait queued");
    processes_created = 0;
    Check(!RequestAs(game, bridge_api::EVALUATE, FENCELESS), "nothing evaluated by a fence-less helper");
    game.QueueTail();
    Check(game.TailReached(), "the game's GPU gets past the steady request's wait");
    // The ended helper's fence (all ones on the software adapter) can free the wait before the watcher starts the recovery.
    Reached([] { return processes_created.load() != 0; });
    Check(bridge.watchdog.failed.load() && bridge.failed && processes_created.load() == 1, "the fence-less answer is no answer: one recovery");
    Check(bridge.status.find("answered a steady request with 3, wanted 4") != std::string::npos, "said as a low answer, with both values");
  }
  bridge_api::Shutdown();
  CheckClosed();
  std::puts("PASS: a fence-less answer to a steady request turns the bridge off and the recovery frees its wait");

  // The game's own Signal or Wait on the set's fence fails: off at once. A failed signal asks the helper nothing (it would
  // wait for a value that never comes); after a failed wait (the deferred one in Request, BeforeSharedWrites') no signal
  // of the game's follows, which could land before the helper's and be moved back by it.
  for (int failure = 0; failure < 3; ++failure) {
    StartReady(game, "start failed fence call test", WITH_DEVICE);
    Check(bridge_api::Prepare(device, 16, 16), "the set");
    Check(RequestAs(game, (failure == 0 ? bridge_api::EVALUATE : bridge_api::PRESENT_FRAME), HEALTHY), "a first request");
    const uint64_t asked = bridge.shared->value;
    const unsigned signals = fence_signals;
    if (failure == 0) {
      fail_next_signal = true;
    } else {
      fail_next_wait = true;
    }
    if (failure == 2) {
      HookContext(game.context4.Get());
      bridge_api::BeforeSharedWrites(game.context.Get());
      Check(bridge.failed && !fail_next_wait, "a failed wait before the shared writes turns the bridge off");
    }
    Check(!RequestAs(game, bridge_api::EVALUATE, HEALTHY) && bridge.failed, "a failed signal or wait turns the bridge off");
    Check(!fail_next_signal && !fail_next_wait, "the failure was injected");
    Check(fence_signals == signals + (failure == 0 ? 1u : 0u) && bridge.shared->value == asked, "nothing signalled or asked after it");
    game.QueueTail();
    Check(game.TailReached(), "nothing left waiting");
    bridge_api::Shutdown();
    CheckClosed();
  }
  std::puts("PASS: a failed Signal or Wait of the game's on the set's fence turns the bridge off, with no signal or request after it");

  // The fence's second handle, the recovery's, can't be made: nothing would free the set's waits if the helper stopped, so
  // Prepare fails, and what the helper got of the set (its fence too) is closed there again.
  StartReady(game, "start recovery handle test");
  {
    DWORD helper_before = 0;
    DWORD helper_after = 0;
    Check(GetProcessHandleCount(bridge.process, &helper_before), "helper handles before the set");
    share_calls = 0;
    fail_share_at = 2;
    Check(!bridge_api::Prepare(device, 16, 16, true, true, DXGI_FORMAT_R10G10B10A2_UNORM, true), "a fence without a recovery handle fails Prepare");
    fail_share_at = 0;
    Check(share_calls == 2, "the recovery's handle was the one refused");
    Check(GetProcessHandleCount(bridge.process, &helper_after) && helper_before == helper_after, "the helper's handles closed again");
    Check(bridge.failed && bridge.watchdog.recovery == nullptr && !bridge.fence && bridge.width == 0 && bridge.shared->fence == 0,
          "off, nothing kept of the set");
  }
  bridge_api::Shutdown();
  CheckClosed();
  std::puts("PASS: a set whose fence has no recovery handle is refused and rolled back");

  // A fence-less answer gives back the game's own (odd) value: the game's next value is odd still, the helper's even, as
  // the recovery's SignalAbandoned expects.
  StartReady(game, "start odd value test", WITH_DEVICE);
  {
    Check(bridge_api::Prepare(device, 16, 16), "the set");
    Check(!RequestAs(game, bridge_api::EVALUATE, FENCELESS) && bridge.value == 1, "a fence-less answer: the game's own value back");
    Check(RequestAs(game, bridge_api::EVALUATE, HEALTHY) && bridge.shared->value == 3 && bridge.value == 4, "the game's next value is odd");
    game.QueueTail();
    Check(game.TailReached(), "the helper's even value reached");
  }
  bridge_api::Shutdown();
  CheckClosed();
  std::puts("PASS: the game's fence values stay odd after a fence-less answer");

  // The rescue (G23 2a / 2c): the game's GPU held before the helper's request by a gate (another device's shared fence,
  // as a GPU seconds behind), the helper gone after its answer. The rescue, in the helper's job, waits with no time limit
  // until the GPU gets there (past the watcher's 15 s one line), the unload ends it or its own device goes.
  {
    const Gate gate(game.device5.Get());
    uint64_t gate_value = 0;
    const auto rescue_logged = [](const char* text) {
      return Reached([text] {
        const std::unique_lock lock(exit_line_mutex);
        return last_rescue_line.find(text) != std::string::npos;
      });
    };
    struct RescueCase {
      const char* name;
      DWORD gate_ms;             // 0: not opened while the rescue runs
      const wchar_t* remove_ms;  // the rescue's device removed
      bool job_list_refused = false;
    };
    for (const RescueCase& test : {RescueCase{"a GPU 6 s behind: freed", 6000, nullptr},
                                   RescueCase{"a GPU 40 s behind: one line at 15 s, then freed", 40000, nullptr},
                                   RescueCase{"a GPU that never gets there: the unload ends the rescue at once", 0, nullptr},
                                   RescueCase{"the rescue's device removed during its wait: it ends", 0, L"3000"},
                                   RescueCase{"the job's list refused: made outside the job, said, the unload ends it", 0, nullptr, true}}) {
      StartReady(game, "start rescue wait test", WITH_DEVICE);
      Check(bridge_api::Prepare(device, 16, 16), "the set");
      HookContext(game.context4.Get());
      Check(SUCCEEDED(game.context4->Wait(gate.for_game.Get(), ++gate_value)), "the game's GPU held by the gate");
      {
        const std::unique_lock lock(exit_line_mutex);
        last_rescue_line.clear();
      }
      const unsigned still_waits_before = still_waits_lines.load();
      SetEnvironmentVariableW(L"RENODX_TW_TEST_RESCUE_REMOVE_MS", test.remove_ms);
      const unsigned outside_job_before = outside_job_lines.load();
      processes_created = 0;
      refuse_rescue_job_list = test.job_list_refused;
      Check(RequestAs(game, bridge_api::EVALUATE, EXITS_AFTER_ANSWER), "answered, then the helper ends");
      const ComPtr<ID3D11Fence> set_fence = bridge.fence;
      const uint64_t waited = bridge.watchdog.waited.load();
      game.QueueTail();
      Reached([] { return rescue_witness.load() != nullptr; });
      const ULONGLONG rescue_started = GetTickCount64();
      SetEnvironmentVariableW(L"RENODX_TW_TEST_RESCUE_REMOVE_MS", nullptr);
      Check(rescue_witness.load() != nullptr && processes_created.load() == 1, "one rescue");
      // In the helper's job as it was made (not this process's job: the test may run in one), unless the list was refused.
      Check(rescue_made_in_job.load() != test.job_list_refused && !refuse_rescue_job_list
                && outside_job_lines.load() - outside_job_before == (test.job_list_refused ? 1u : 0u),
            "the rescue made in the helper's job (refused: outside it, one line)");
      if (test.gate_ms != 0) {
        Sleep(test.gate_ms);
        Check(WaitForSingleObject(rescue_witness.load(), 0) == WAIT_TIMEOUT, "the rescue still waits for the game's GPU");
        Check(SUCCEEDED(gate.fence->Signal(gate_value)) && game.TailReached(), "the game's GPU gets past the helper's wait");
        Check(WaitForSingleObject(rescue_witness.load(), END_LIMIT) == WAIT_OBJECT_0 && rescue_logged("was freed."), "freed, and said so");
      } else if (test.remove_ms != nullptr) {
        Check(WaitForSingleObject(rescue_witness.load(), END_LIMIT) == WAIT_OBJECT_0 && GetTickCount64() - rescue_started >= 2500,
              "the rescue ends with its device's removal");
        Check(rescue_logged("was freed."), "a removed device: nothing left to free");
      } else {
        Sleep(5000);
        const ULONGLONG stopping = GetTickCount64();
        bridge_api::Shutdown();
        Check(GetTickCount64() - stopping < 2000 && rescue_logged("the unload ended the rescue"), "the unload ends a waiting rescue at once");
      }
      // A rescue a loaded PC drew past 15 s is late too: its line is right then.
      const ULONGLONG rescue_ms = GetTickCount64() - rescue_started;
      const unsigned late_lines = still_waits_lines.load() - still_waits_before;
      std::printf("  %s: the rescue over after %llu ms, %u line(s) that it still waits\n", test.name, rescue_ms, late_lines);
      Check((test.gate_ms > 15000) ? late_lines == 1 : (late_lines == 0 || (late_lines == 1 && rescue_ms >= 15000)), "one line past 15 s, none before");
      Check(processes_created.load() == 1, "no second rescue");
      bridge_api::Shutdown();
      CheckClosed();
      // What the rescue did not free (the unload's, the removed device's): the gate opened, the set's value signalled.
      HANDLE set_handle = nullptr;
      ComPtr<ID3D12Fence> set_fence12;
      HRESULT error = E_FAIL;
      Check(SUCCEEDED(gate.fence->Signal(gate_value)) && SUCCEEDED(set_fence->CreateSharedHandle(nullptr, GENERIC_ALL, nullptr, &set_handle))
                && SUCCEEDED(gate.device->OpenSharedHandle(set_handle, IID_PPV_ARGS(set_fence12.GetAddressOf())))
                && twattila::dlaa_helper::SignalAbandoned(set_fence12.Get(), rescue_event, GetCurrentProcess(), waited, END_LIMIT, &error),
            "free what the rescue left");
      CloseHandle(set_handle);
      game.QueueTail();
      Check(game.TailReached(), "queue clean for the next case");
      std::printf("PASS: rescue: %s\n", test.name);
    }
  }
  CloseHandle(rescue_event);

  // R-863 (grs_first_frame v6 step 4, W3): a request that may open the helper's devices and finds no answer in
  // OPEN_FIRST_MS goes on without it (not off); the next poll takes the late answer; a Release(true) meanwhile owes the
  // empty set until then; the deadline turns it off; RENODX_TW_OPEN_LATCH=1 keeps the 20 s wait and the latch.
  const auto poll_until_answered = [] {
    Reached([] {
      bridge_api::PollOpening();
      return !bridge_api::Opening();
    });
  };
  StartReady(game, "start opening test", WITH_DEVICE);
  {
    Check(bridge_api::Prepare(device, 16, 16), "the set");
    const ULONGLONG asked = GetTickCount64();
    Check(!RequestAs(game, bridge_api::EVALUATE, LATE), "a cold opening's first request: no result");
    const ULONGLONG blocked_ms = GetTickCount64() - asked;
    std::printf("  a cold opening's first request: %llu ms\n", blocked_ms);
    // Opening: it went on before the answer, which comes 1.5 s after OPEN_FIRST_MS.
    Check(blocked_ms + 100 >= bridge_api::OPEN_FIRST_MS && bridge_api::Opening()
              && !bridge.failed && !bridge.watchdog.failed.load(),
          "blocked OPEN_FIRST_MS, then opening, not off");
    Check(!RequestAs(game, bridge_api::EVALUATE, HEALTHY) && bridge.shared->rt_request == LATE, "a request while opening asks nothing");
    poll_until_answered();
    Check(!bridge_api::Opening() && bridge.watchdog.waited.load() == bridge.value && bridge.deferred == bridge.value
              && bridge.reset_next[bridge_api::EVALUATE] && bridge.reset_next[bridge_api::PRESENT_FRAME]
              && bridge.last_open_ms + 100 >= bridge_api::OPEN_FIRST_MS && !bridge.failed,
          "the late answer: waited before deferred, a reset for each, its time");
    Check(RequestAs(game, bridge_api::EVALUATE, HEALTHY) && !bridge.failed, "the next request runs");
    game.QueueTail();
    Check(game.TailReached(), "nothing left waiting after the late answer");
  }
  bridge_api::Shutdown();
  CheckClosed();
  StartReady(game, "start release while opening test", WITH_DEVICE);
  {
    Check(bridge_api::Prepare(device, 16, 16), "the set");
    Check(!RequestAs(game, bridge_api::EVALUATE, LATE) && bridge_api::Opening(), "opening");
    const uint64_t asked = bridge.shared->value;
    bridge_api::Release(true);
    Check(bridge_api::Opening() && bridge.opening.orphaned && bridge.opening.owe_empty && bridge.shared->color != 0
              && bridge.shared->value == asked,
          "Release(true) while opening writes no empty set under the busy helper");
    poll_until_answered();
    Check(!bridge_api::Opening() && bridge.shared->color == 0 && bridge.watchdog.waited.load() == 0 && bridge.deferred == 0 && !bridge.failed,
          "the empty set after the late answer, nothing of the orphaned answer waited for");
    game.QueueTail();
    Check(game.TailReached(), "nothing left waiting after the orphaned answer");
  }
  bridge_api::Shutdown();
  CheckClosed();
  StartReady(game, "start opening deadline test", WITH_DEVICE);
  {
    Check(bridge_api::Prepare(device, 16, 16), "the set");
    processes_created = 0;
    Check(!RequestAs(game, bridge_api::EVALUATE, SILENT) && bridge_api::Opening(), "a helper that never answers: opening");
    Check(!bridge_api::PollOpening() && bridge_api::Opening() && !bridge.failed, "still opening before the deadline");
    bridge.opening.since -= bridge_api::OPEN_BUDGET_MS * 10000;
    Check(!bridge_api::PollOpening() && !bridge_api::Opening() && bridge.failed && bridge.watchdog.failed.load()
              && bridge.status.find("did not open in 180 s") != std::string::npos,
          "past the deadline: off, the opening cleared");
    Check(WaitForSingleObject(bridge.process, END_LIMIT) == WAIT_OBJECT_0, "the watcher ends the helper");
    // The game's GPU waits for nothing of an opening (no `waited`, no retired set in a fresh session): the watcher ends
    // without a recovery, as after the healthy case's unload.
    Check(WaitForSingleObject(bridge.watcher, END_LIMIT) == WAIT_OBJECT_0 && processes_created.load() == 0 && bridge.watchdog.waited.load() == 0,
          "nothing of the opening waited for: no recovery");
    game.QueueTail();
    Check(game.TailReached(), "the game's GPU gets past every wait after the deadline");
  }
  bridge_api::Shutdown();
  CheckClosed();
  SetEnvironmentVariableW(L"RENODX_TW_OPEN_LATCH", L"1");
  StartReady(game, "start open latch test", WITH_DEVICE);
  SetEnvironmentVariableW(L"RENODX_TW_OPEN_LATCH", nullptr);
  {
    Check(bridge.open_latch && bridge_api::Prepare(device, 16, 16), "the switch read at the start");
    const ULONGLONG asked = GetTickCount64();
    Check(!RequestAs(game, bridge_api::EVALUATE, SILENT) && !bridge_api::Opening() && bridge.failed
              && bridge.status.find("did not answer a request in 20000 ms") != std::string::npos && GetTickCount64() - asked + 100 >= 20000,
          "RENODX_TW_OPEN_LATCH=1: the 20 s wait, then off");
    game.QueueTail();
    Check(game.TailReached(), "the game's GPU gets past every wait after the latch");
  }
  bridge_api::Shutdown();
  CheckClosed();
  std::puts("PASS: a cold opening goes on without the helper, its late answer, Release while opening, its deadline and the latch switch");

  // A set that could not be made: asked for again after 60 presents, then 120 (ask_again.hpp), another one at once, never given up. Last:
  // a 32-bit process may find no room afterwards for a later case's 512 MB ray tracing texture.
  StartReady(game, "start texture retry test");
  {
    const unsigned warnings_before_retry = warnings.load();
    const auto prepare = [&](UINT size, bool guides, const bridge_api::PrepareOptions& options) {
      return bridge_api::Prepare(device, size, size, guides, false, DXGI_FORMAT_UNKNOWN, false, bridge_api::UPSCALER_DLSS, bridge_api::FG_BACKEND_DLSS, 0, false, options);
    };
    // Every transfer of the set fails; whether it was asked for.
    fail_later_transfers = true;
    const auto refused = [&](UINT size, bool guides = false, const bridge_api::PrepareOptions& options = {}) {
      fail_transfer_at = 1;
      transfer_calls = 0;
      ++bridge.presents;
      Check(!prepare(size, guides, options) && !bridge.failed, "a refused set, not off for the session");
      fail_transfer_at = 0;
      return transfer_calls != 0;
    };
    const auto calls_until_asked = [&](UINT size) {
      uint32_t calls = 1;
      while (!refused(size) && calls < 1000) ++calls;
      return calls;
    };
    Check(refused(16) && bridge.set_again.failures == 1, "a texture that cannot be shared");
    Check(calls_until_asked(16) == 60 && calls_until_asked(16) == 120 && bridge.set_again.failures == 3 && warnings.load() == warnings_before_retry + 1,
          "the same set again after 60 presents, then 120, one line");
    for (int call = 0; call < 300; ++call) Check(!bridge_api::Prepare(device, 16, 16), "more calls in one frame do not shorten the wait");
    Check(refused(16, true) && !refused(16, true) && refused(16) && warnings.load() == warnings_before_retry + 3, "another option at once, then the first again, a line each");
    for (int present = 0; present < 59; ++present) {
      ++bridge.presents;
      Check(!bridge_api::Prepare(device, 16, 16), "still waiting");
    }
    ++bridge.presents;
    Check(bridge_api::Prepare(device, 16, 16) && bridge.width == 16 && bridge.set_again.failures == 0, "made after the wait");
    Check(bridge_api::Prepare(device, 32, 32), "a set the next failure frees in the helper");
    Check(refused(48) && bridge.shared->color == 0 && bridge.shared->set_exchange == 0, "the next size asked for at once, the helper's set freed, none follows");
    Check(refused(64) && refused(80) && refused(96) && warnings.load() == warnings_before_retry + 7, "more sizes, each at once, a line each");
    // 32-bit motion is given up for R16G16_FLOAT first (its own line); it stays one set, and comes back with it.
    const bridge_api::PrepareOptions precise = {.motion_format = DXGI_FORMAT_R32G32_FLOAT};
    Check(refused(16, false, precise) && !refused(16, false, precise) && bridge.set_again.failures == 1 && warnings.load() == warnings_before_retry + 9,
          "a set with 32-bit motion waits as any other");
    bridge.presents += 57;
    Check(!refused(16, false, precise) && refused(16, false, precise) && bridge.set_again.failures == 2, "asked for again after the wait");
    bridge.presents += 120;
    Check(prepare(16, false, precise) && bridge.options.motion_format == DXGI_FORMAT_R32G32_FLOAT && warnings.load() == warnings_before_retry + 9,
          "made with its 32-bit motion, no more lines");
    fail_later_transfers = false;
  }
  bridge_api::Shutdown();
  CheckClosed();
  Check(bridge.set_again.failures == 0, "a new session asks at once");
  std::puts("PASS: a set that could not be made is asked for again after a wait, another one at once, the helper's last set freed each time");
  stop_held = true;
  held_thread.join();
  Check(held_calls.empty() && game.device->GetDeviceRemovedReason() == S_OK, "no call left held, the game's device alive");
  std::printf("%u waits held until their value was there, %u exchanges waited 1 s for a busy card\n", held_waits, busy_card_lines.load());
  return handles_kept ? 0 : 1;
}
