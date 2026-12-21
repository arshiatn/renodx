/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// How the game ends when a check of the plugin's fails (main.cpp _wassert, failed_check.hpp), on the real DLL: every
// case is a child process that loads it, starts its init with a stand-in loader and calls one of its functions so that
// the function's own assert fails (or one of its C library's ends). Checked from here: the log lines, the dump (every
// place in it against the file, then opened with Windows' debugger engine), the exit code, the time, and that no window
// opened. The children run on a desktop of the test's own that is never shown, so nothing can come up on the user's
// screen, and a window there is seen, named and ended with its process; they are in a job that ends them with the test.
// The control is the same DLL built without failed_check.hpp (build.ps1, CONTROL_CHECK_BOX): the watcher has to see
// the C library's box.
// failed_check_test.exe <renodx_attila64.dll> [<control DLL>] (without it: control\renodx_attila64.dll beside this
// exe), each DLL with its PDB beside it; exit code = failures.

#include <windows.h>

#include <dbgeng.h>
#include <dbghelp.h>
#include <werapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <csignal>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <filesystem>
#include <format>
#include <fstream>
#include <mutex>
#include <shared_mutex>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "../failed_check.hpp"
#include "../loader_api.h"
#include "../trampoline.hpp"

#pragma comment(lib, "dbgeng.lib")
#pragma comment(lib, "dbghelp.lib")
#pragma comment(lib, "user32.lib")

namespace {

using namespace twattila::attila64_plugin;
using namespace twattila::attila64_plugin::failed_check;

constexpr uint32_t EXIT_WENT_ON = 1;  // a child's: the call that has to end the process came back
constexpr DWORD CASE_LIMIT_MS = 15000;
constexpr const wchar_t* CHILD = L"child";
constexpr const wchar_t* DESKTOP = L"renodx_failed_check_test";

int checks = 0;
int failures = 0;
HDESK hidden_desktop = nullptr;
HANDLE children = nullptr;  // the job every child is in

void Expect(bool ok, const std::string& what) {
  ++checks;
  if (ok) return;
  ++failures;
  std::printf("FAIL: %s\n", what.c_str());
  std::fflush(stdout);
}

std::filesystem::path ExeFolder() {
  std::array<wchar_t, MAX_PATH> path = {};
  GetModuleFileNameW(nullptr, path.data(), MAX_PATH);
  return std::filesystem::path(path.data()).parent_path();
}

// ---- The child's log.

// The loader's log as the loader writes it: a line is copied and a thread of its own writes it, here a little later,
// so a process that ends right behind its line loses it.
constexpr DWORD LOG_DELAY_MS = 100;
std::shared_mutex log_mutex;
std::string log_text;
HANDLE log_event = nullptr;
// The "second abort" case: called on a new thread right after the next line, while the first abort is in Stop.
std::atomic<void (*)()> second_abort = nullptr;
void ChildLog(const char* format, ...) noexcept {
  std::array<char, 1024> line = {};
  va_list arguments;
  va_start(arguments, format);
  std::vsnprintf(line.data(), line.size(), format, arguments);
  va_end(arguments);
  {
    const std::unique_lock lock(log_mutex);
    log_text += line.data();
    log_text += '\n';
  }
  SetEvent(log_event);
  if (const auto abort_function = second_abort.exchange(nullptr); abort_function != nullptr) {
    std::thread(abort_function).detach();
    // That abort reaches Stop and waits there before this thread's dump.
    Sleep(200);
  }
}
// The "silent log" cases: set at the init's first line, which comes after Install has parked its ender.
HANDLE silent_reached = nullptr;
void SilentLog(const char*, ...) noexcept {
  SetEvent(silent_reached);
  Sleep(INFINITE);
}

// ---- The parent.

struct Function {
  uint64_t place = 0;  // in the DLL
  uint32_t size = 0;
  std::string file;  // the source file of its first instruction
};

// A function of the DLL's by its name's mask, from its PDB; nothing found: size 0.
Function FindFunction(const std::filesystem::path& dll, const char* mask) {
  constexpr DWORD64 BASE = 0x180000000;
  const HANDLE symbols = GetCurrentProcess();
  Function found = {};
  SymSetOptions(SymGetOptions() | SYMOPT_LOAD_LINES);
  if (SymInitializeW(symbols, dll.parent_path().c_str(), FALSE) == FALSE) return found;
  if (SymLoadModuleExW(symbols, nullptr, dll.c_str(), nullptr, BASE, 0, nullptr, 0) != 0) {
    SymEnumSymbols(
        symbols, BASE, mask,
        [](SYMBOL_INFO* symbol, ULONG, void* result) -> BOOL {
          if (symbol->Size == 0) return TRUE;
          *static_cast<Function*>(result) = {.place = symbol->Address - symbol->ModBase, .size = symbol->Size};
          return FALSE;
        },
        &found);
    DWORD displacement = 0;
    IMAGEHLP_LINE64 line = {.SizeOfStruct = sizeof(line)};
    if (found.size != 0 && SymGetLineFromAddr64(symbols, BASE + found.place, &displacement, &line) != FALSE) {
      found.file = line.FileName;
    }
  }
  SymCleanup(symbols);
  Expect(found.size != 0, std::format("{} in the PDB beside {}", mask, dll.string()));
  return found;
}

struct Ended {
  DWORD exit_code = 0;
  uint64_t milliseconds = 0;
  std::string window;  // the first one the child opened, by its title; the child was ended for it
  bool hung = false;
  std::vector<std::string> log;
};

// One child on the test's desktop, in the test's job, watched until it ends, opens a window or runs past the limit.
Ended RunCase(const std::filesystem::path& dll, std::wstring_view name, const Function& function) {
  const std::filesystem::path folder = ExeFolder();
  const std::filesystem::path log = folder / "failed_check_test_child.log";
  std::filesystem::remove(log);
  std::filesystem::remove(folder / DUMP_FILE);
  std::array<wchar_t, MAX_PATH> exe = {};
  GetModuleFileNameW(nullptr, exe.data(), MAX_PATH);
  std::wstring command = std::format(L"\"{}\" {} \"{}\" \"{}\" {:x} \"{}\"", exe.data(), CHILD, dll.wstring(), name,
                                     function.place, log.wstring());
  std::wstring desktop_name = std::format(L"WinSta0\\{}", DESKTOP);
  // No console and no standard handles, as a game that Steam starts. Into the job before its first instruction.
  STARTUPINFOW start = {.cb = sizeof(start), .lpDesktop = desktop_name.data()};
  PROCESS_INFORMATION child = {};
  Ended ended;
  const uint64_t began = GetTickCount64();
  if (CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED | DETACHED_PROCESS, nullptr,
                     folder.c_str(), &start, &child)
      == FALSE) {
    Expect(false, std::format("a child process starts (error {})", GetLastError()));
    return ended;
  }
  if (AssignProcessToJobObject(children, child.hProcess) == FALSE) {
    Expect(false, std::format("a child process goes into the test's job (error {})", GetLastError()));
    TerminateProcess(child.hProcess, 0);
  }
  ResumeThread(child.hThread);
  struct Watch {
    DWORD process;
    std::string title;
  } watch = {.process = child.dwProcessId};
  while (WaitForSingleObject(child.hProcess, 5) == WAIT_TIMEOUT) {
    EnumDesktopWindows(
        hidden_desktop,
        [](HWND window, LPARAM parameter) -> BOOL {
          auto* const seen = reinterpret_cast<Watch*>(parameter);
          DWORD process = 0;
          GetWindowThreadProcessId(window, &process);
          if (process != seen->process || IsWindowVisible(window) == FALSE) return TRUE;
          std::array<char, 128> title = {};
          GetWindowTextA(window, title.data(), static_cast<int>(title.size()));
          seen->title = std::format("\"{}\"", title.data());
          return FALSE;
        },
        reinterpret_cast<LPARAM>(&watch));
    ended.hung = GetTickCount64() - began > CASE_LIMIT_MS;
    if (!watch.title.empty() || ended.hung) {
      TerminateProcess(child.hProcess, 0);
      WaitForSingleObject(child.hProcess, INFINITE);
      break;
    }
  }
  ended.milliseconds = GetTickCount64() - began;
  ended.window = watch.title;
  GetExitCodeProcess(child.hProcess, &ended.exit_code);
  CloseHandle(child.hThread);
  CloseHandle(child.hProcess);
  std::ifstream file(log, std::ios::binary);
  for (std::string line; std::getline(file, line);) {
    // The init's refusal of the test's range is not what is looked at.
    if (!line.starts_with("renodx_attila64: not used:")) {
      ended.log.push_back(line);
    }
  }
  return ended;
}

struct Dump {
  uint64_t bytes = 0;
  std::string problem;  // the first place in the file that is not as the format says; empty: none
  std::string comment;
  uint32_t exception_code = 0;
  uint32_t threads = 0;
  uint32_t modules = 0;
  bool plugin_codeview = false;      // the DLL's module entry has its RSDS record
  uint32_t threads_in_function = 0;  // threads with a return address into the failed function on their stack
  bool failed_thread_in_function = false;
};

// The dump beside this exe, every place in it checked against the file before it is read.
Dump ReadDump(const Function& function) {
  Dump dump;
  std::ifstream file(ExeFolder() / DUMP_FILE, std::ios::binary);
  std::stringstream content;
  content << file.rdbuf();
  const std::string bytes = content.str();
  dump.bytes = bytes.size();
  const auto* const base = reinterpret_cast<const uint8_t*>(bytes.data());
  const auto inside = [&](uint64_t place, uint64_t size) { return place + size <= bytes.size(); };
  const auto fail = [&](std::string what) {
    if (dump.problem.empty()) {
      dump.problem = std::move(what);
    }
  };
  // A MINIDUMP_STRING: its length, the text, a terminator, all in the file.
  const auto text_at = [&](RVA place) -> std::wstring_view {
    ULONG32 length = 0;
    if (!inside(place, sizeof(length))) return {};
    std::memcpy(&length, base + place, sizeof(length));
    if (length % sizeof(wchar_t) != 0 || !inside(uint64_t{place} + sizeof(length), uint64_t{length} + sizeof(wchar_t))
        || *reinterpret_cast<const wchar_t*>(base + place + sizeof(length) + length) != L'\0') {
      return {};
    }
    return {reinterpret_cast<const wchar_t*>(base + place + sizeof(length)), length / sizeof(wchar_t)};
  };
  if (!inside(0, sizeof(MINIDUMP_HEADER))) {
    fail("no header");
    return dump;
  }
  MINIDUMP_HEADER header = {};
  std::memcpy(&header, base, sizeof(header));
  if (header.Signature != MINIDUMP_SIGNATURE
      || !inside(header.StreamDirectoryRva, uint64_t{header.NumberOfStreams} * sizeof(MINIDUMP_DIRECTORY))) {
    fail("the header or the directory");
    return dump;
  }
  // A stream by its type, wholly in the file and at least `minimum` bytes; empty when not.
  const auto stream = [&](ULONG32 type, size_t minimum) -> std::span<const uint8_t> {
    for (ULONG32 index = 0; index < header.NumberOfStreams; ++index) {
      MINIDUMP_DIRECTORY entry = {};
      std::memcpy(&entry, base + header.StreamDirectoryRva + (index * sizeof(entry)), sizeof(entry));
      if (entry.StreamType != type) continue;
      if (!inside(entry.Location.Rva, entry.Location.DataSize) || entry.Location.DataSize < minimum) break;
      return {base + entry.Location.Rva, entry.Location.DataSize};
    }
    fail(std::format("stream {}", type));
    return {};
  };
  const auto comment = stream(CommentStreamA, 1);
  const auto system = stream(SystemInfoStream, sizeof(MINIDUMP_SYSTEM_INFO));
  const auto exception = stream(ExceptionStream, sizeof(MINIDUMP_EXCEPTION_STREAM));
  const auto threads = stream(ThreadListStream, sizeof(ULONG32));
  const auto memory = stream(MemoryListStream, sizeof(ULONG32));
  const auto modules = stream(ModuleListStream, sizeof(ULONG32));
  if (!dump.problem.empty()) return dump;
  // Each list's entries within its stream (the structures are 4-byte packed: copied out, never cast in place).
  const auto count_of = [&](std::span<const uint8_t> list, size_t entry_size, const char* what) {
    ULONG32 count = 0;
    std::memcpy(&count, list.data(), sizeof(count));
    if (sizeof(count) + (uint64_t{count} * entry_size) > list.size()) {
      fail(std::format("{}: {} entries past the stream", what, count));
      return ULONG32{0};
    }
    return count;
  };
  if (comment.back() != 0) {
    fail("the comment's end");
  }
  dump.comment = reinterpret_cast<const char*>(comment.data());
  MINIDUMP_SYSTEM_INFO system_info = {};
  std::memcpy(&system_info, system.data(), sizeof(system_info));
  if (system_info.MajorVersion < 10 || text_at(system_info.CSDVersionRva).data() == nullptr) {
    fail("the system stream");
  }
  MINIDUMP_EXCEPTION_STREAM exception_stream = {};
  std::memcpy(&exception_stream, exception.data(), sizeof(exception_stream));
  dump.exception_code = exception_stream.ExceptionRecord.ExceptionCode;
  dump.threads = count_of(threads, sizeof(MINIDUMP_THREAD), "threads");
  dump.modules = count_of(modules, sizeof(MINIDUMP_MODULE), "modules");
  const ULONG32 stacks = count_of(memory, sizeof(MINIDUMP_MEMORY_DESCRIPTOR), "memory");

  uint64_t function_begin = 0;
  for (ULONG32 index = 0; index < dump.modules; ++index) {
    MINIDUMP_MODULE module = {};
    std::memcpy(&module, modules.data() + sizeof(ULONG32) + (index * sizeof(module)), sizeof(module));
    const std::wstring_view name = text_at(module.ModuleNameRva);
    if (name.empty() || !inside(module.CvRecord.Rva, module.CvRecord.DataSize)) {
      fail(std::format("module {}: its name or CodeView record", index));
      continue;
    }
    if (name.ends_with(L"\\renodx_attila64.dll") && module.TimeDateStamp != 0) {
      function_begin = module.BaseOfImage + function.place;
      dump.plugin_codeview =
          module.CvRecord.DataSize > 24 && std::memcmp(base + module.CvRecord.Rva, "RSDS", 4) == 0;
    }
  }
  for (ULONG32 index = 0; index < stacks; ++index) {
    MINIDUMP_MEMORY_DESCRIPTOR range = {};
    std::memcpy(&range, memory.data() + sizeof(ULONG32) + (index * sizeof(range)), sizeof(range));
    if (range.Memory.DataSize == 0 || !inside(range.Memory.Rva, range.Memory.DataSize)) {
      fail(std::format("memory range {}", index));
    }
  }
  for (ULONG32 index = 0; index < dump.threads; ++index) {
    MINIDUMP_THREAD thread = {};
    std::memcpy(&thread, threads.data() + sizeof(ULONG32) + (index * sizeof(thread)), sizeof(thread));
    CONTEXT registers = {};
    if (thread.ThreadContext.DataSize != sizeof(CONTEXT) || !inside(thread.ThreadContext.Rva, sizeof(CONTEXT))
        || !inside(thread.Stack.Memory.Rva, thread.Stack.Memory.DataSize) || thread.Teb == 0) {
      fail(std::format("thread {}: its registers, stack or environment block", index));
      continue;
    }
    std::memcpy(&registers, base + thread.ThreadContext.Rva, sizeof(registers));
    if (registers.Rsp != thread.Stack.StartOfMemoryRange) {
      fail(std::format("thread {}: its stack does not start at its stack pointer", index));
    }
    if (thread.ThreadId == exception_stream.ThreadId
        && thread.ThreadContext.Rva != exception_stream.ThreadContext.Rva) {
      fail("the exception's registers are not the failing thread's");
    }
    bool in_function = false;
    for (ULONG32 offset = 0; offset + sizeof(uint64_t) <= thread.Stack.Memory.DataSize; offset += sizeof(uint64_t)) {
      uint64_t word = 0;
      std::memcpy(&word, base + thread.Stack.Memory.Rva + offset, sizeof(word));
      in_function =
          in_function || (function_begin != 0 && word > function_begin && word <= function_begin + function.size);
    }
    dump.threads_in_function += (in_function ? 1 : 0);
    if (in_function && thread.ThreadId == exception_stream.ThreadId) {
      dump.failed_thread_in_function = true;
    }
  }
  return dump;
}

// One case's rows: the code, no window, an end in time, one line with `text`, one well-formed dump with that line and
// the failed function on the failing thread's stack, one line about the dump.
void ExpectStop(const std::string& name, const Ended& ended, uint32_t exit_code, const std::string& text,
                const Function& function, uint32_t threads_in_function) {
  const Dump dump = ReadDump(function);
  std::printf("  %s: exit 0x%08lX after %llu ms, window %s, dump %llu KB, %u threads, %u modules\n", name.c_str(),
              ended.exit_code, ended.milliseconds, (ended.window.empty() ? "none" : ended.window.c_str()),
              dump.bytes / 1024, dump.threads, dump.modules);
  for (const std::string& line : ended.log) {
    std::printf("    log: %s\n", line.c_str());
  }
  Expect(ended.window.empty(), name + ": no window");
  Expect(!ended.hung && ended.milliseconds < 3000, name + ": the process ends within 3 s");
  Expect(ended.exit_code == exit_code, std::format("{}: exit code 0x{:08X}", name, exit_code));
  Expect(ended.log.size() == 2 && ended.log[0].starts_with("renodx_attila64: " + text + " (thread ")
             && ended.log[0].ends_with(std::format("): the game ends, exit code 0x{:08X}", exit_code)),
         name + ": one line says what failed, before the dump's");
  Expect(ended.log.size() == 2
             && ended.log[1]
                    == std::format("renodx_attila64: {} written beside this log ({} KB)",
                                   std::filesystem::path(DUMP_FILE).string(), dump.bytes / 1024),
         name + ": one line names the dump and its size");
  Expect(dump.problem.empty(), std::format("{}: every place in the dump is in the file ({})", name, dump.problem));
  Expect(!ended.log.empty() && dump.comment == ended.log[0], name + ": the dump's comment is the log's line");
  Expect(dump.exception_code == exit_code && dump.modules > 3 && dump.plugin_codeview,
         name + ": the dump has the end's code and the modules, the DLL's with its CodeView record");
  Expect(dump.failed_thread_in_function, name + ": the failing thread's stack in the dump leads to the function");
  Expect(dump.threads_in_function == threads_in_function,
         std::format("{}: {} thread(s) stand in the function ({})", name, threads_in_function,
                     dump.threads_in_function));
}

bool FileHolds(const std::filesystem::path& path, std::string_view text) {
  std::ifstream file(path, std::ios::binary);
  std::stringstream content;
  content << file.rdbuf();
  return content.str().find(text) != std::string::npos;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
  // Windows' own fault boxes stay off here and in every child (inherited): a crash ends its process.
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);

  // ---- A child: `child <DLL> <case> <the called function's place in the DLL, hex> <log file>`.
  if (argc == 6 && std::wcscmp(argv[1], CHILD) == 0) {
    // No report window from Windows Error Reporting either, should a case end in the library's fail-fast.
    WerSetFlags(WER_FAULT_REPORTING_NO_UI);
    const std::wstring_view name = argv[3];
    const HMODULE dll = LoadLibraryW(argv[2]);
    if (dll == nullptr) return 2;
    const uintptr_t function = reinterpret_cast<uintptr_t>(dll) + std::wcstoull(argv[4], nullptr, 16);
    log_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    std::atomic<bool> log_open = false;
    std::thread([&log_open, path = std::filesystem::path(argv[5])] {
      std::ofstream file(path, std::ios::binary);
      log_open.store(true);
      while (WaitForSingleObject(log_event, INFINITE) == WAIT_OBJECT_0) {
        Sleep(LOG_DELAY_MS);
        const std::unique_lock lock(log_mutex);
        file << log_text << std::flush;
        log_text.clear();
      }
    }).detach();
    // As in the game, where that thread runs long before any plugin is loaded (a new one waits for the loader's lock).
    while (!log_open.load()) {
      Sleep(1);
    }

    // This process's own ends, as the game, the loader and the add-on have theirs: the plugin's init leaves them alone.
    const auto own_abort = [](int) {};
    const auto own_filter = [](EXCEPTION_POINTERS*) -> LONG { return EXCEPTION_CONTINUE_SEARCH; };
    const auto own_parameter = [](const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, uintptr_t) {};
    std::signal(SIGABRT, own_abort);
    SetUnhandledExceptionFilter(own_filter);
    _set_invalid_parameter_handler(own_parameter);
    const int error_mode = _set_error_mode(_REPORT_ERRMODE);
    const UINT process_mode = GetErrorMode();

    // No game is mapped: the init sets the plugin's ends and then refuses the range.
    const bool silent = name.starts_with(L"silent log");
    const LoaderApi api = {.api_version = LOADER_API_VERSION,
                           .engine_version = "test",
                           .plugin_dir = "",
                           .log = (silent ? &SilentLog : &ChildLog)};
    if (name != L"early") {
      const auto init = reinterpret_cast<int (*)(const LoaderApi*)>(GetProcAddress(dll, "attila64_plugin_init"));
      if (silent) {
        // The init's refusal is a line too, so that thread stays in it.
        silent_reached = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        std::thread([init, &api] { init(&api); }).detach();
        if (WaitForSingleObject(silent_reached, CASE_LIMIT_MS / 2) != WAIT_OBJECT_0) return 2;
      } else if (init(&api) == 0) {
        return 2;
      }
    }
    if (name == L"own ends") {
      const bool kept = std::signal(SIGABRT, SIG_DFL) == static_cast<void (*)(int)>(own_abort)
                        && SetUnhandledExceptionFilter(nullptr) == static_cast<LPTOP_LEVEL_EXCEPTION_FILTER>(own_filter)
                        && _get_invalid_parameter_handler() == static_cast<_invalid_parameter_handler>(own_parameter)
                        && _set_error_mode(_REPORT_ERRMODE) == error_mode && GetErrorMode() == process_mode;
      return (kept ? 0 : EXIT_WENT_ON);
    }

    // Zeros in place of the game's objects: each called function's assert is its first check.
    static std::array<uint8_t, 4096> zeros = {};
    const auto call = [&] {
      if (name == L"list trace") {
        reinterpret_cast<void (*)(const void*, void*, uint32_t, const void*)>(function)(zeros.data(), zeros.data(), 0,
                                                                                        zeros.data());
      } else if (name == L"mid stub") {
        // The thread form of the gate with a slot past the thread's own 64.
        const uint32_t slot = TLS_MINIMUM_AVAILABLE;
        std::array<uint8_t, trampoline::MID_STUB_CAPACITY> stub = {};
        reinterpret_cast<decltype(&trampoline::BuildMidStub)>(function)(0, 0, {}, nullptr, {.thread_slot = &slot},
                                                                        &stub);
      } else if (name == L"library end" || name == L"second abort" || name == L"aborts at once") {
        reinterpret_cast<void (*)()>(function)();
      } else {
        reinterpret_cast<void(ATTILA64_GAME_CALL*)(void*)>(function)(zeros.data());
      }
    };
    if (name == L"two threads" || name == L"aborts at once") {
      std::atomic<int> ready = 0;
      const auto together = [&] {
        ready.fetch_add(1);
        while (ready.load() < 2) {
          // Both start their call at once.
        }
        call();
      };
      std::thread other(together);
      together();
      other.join();
    } else if (name.ends_with(L"loader lock")) {
      // The Windows loader's lock held by the failing thread, as inside any DLL's DllMain.
      const auto lock = reinterpret_cast<LONG(NTAPI*)(ULONG, ULONG*, ULONG_PTR*)>(
          GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "LdrLockLoaderLock"));
      ULONG_PTR cookie = 0;
      if (lock == nullptr || lock(0, nullptr, &cookie) < 0) return 2;
      call();
    } else {
      if (name == L"busy") {
        // Threads that hold the heap's or the loader's lock most of the time.
        for (uint32_t index = 0; index < 16; ++index) {
          std::thread([index] {
            std::vector<void*> held(512);
            for (size_t step = index;; ++step) {
              void*& slot = held[(step * 7919) % held.size()];
              std::free(slot);
              slot = std::malloc(16 + ((step * 104729) % 4000));
              if (index == 0) {
                FreeLibrary(LoadLibraryW(L"version.dll"));
              }
            }
          }).detach();
        }
        Sleep(100);
      }
      if (name == L"second abort") {
        second_abort.store(reinterpret_cast<void (*)()>(function));
      }
      call();
    }
    return EXIT_WENT_ON;
  }

  // ---- The test.
  if (argc < 2) {
    std::printf("FAIL: failed_check_test.exe <renodx_attila64.dll> [<control DLL>]\n");
    return 1;
  }
  const std::filesystem::path dll = std::filesystem::absolute(argv[1]);
  const std::filesystem::path control =
      (argc > 2 ? std::filesystem::absolute(argv[2]) : ExeFolder() / "control" / "renodx_attila64.dll");

  // On a window station nobody sees, the C library asks for a box on the user's screen instead (crtmbox.cpp,
  // MB_SERVICE_NOTIFICATION): no child is started there.
  USEROBJECTFLAGS station = {};
  const bool visible_station =
      GetUserObjectInformationW(GetProcessWindowStation(), UOI_FLAGS, &station, sizeof(station), nullptr) != FALSE
      && (station.dwFlags & WSF_VISIBLE) != 0;
  hidden_desktop = CreateDesktopW(DESKTOP, nullptr, nullptr, 0, GENERIC_ALL, nullptr);
  // Every child ends with this process, however it ends.
  children = CreateJobObjectW(nullptr, nullptr);
  JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {};
  limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
  const bool job_set = children != nullptr
                       && SetInformationJobObject(children, JobObjectExtendedLimitInformation, &limits, sizeof(limits))
                              != FALSE;
  Expect(visible_station && hidden_desktop != nullptr && job_set,
         "a desktop of the test's own, never shown, and a job that ends the children with the test");
  if (failures != 0) return failures;

  const Function run_helper = FindFunction(dll, "*battle_step::RunHelper");
  const Function list_trace = FindFunction(dll, "*node_clears::TraceMeshLists");
  const Function mid_stub = FindFunction(dll, "*trampoline::BuildMidStub");
  const Function check_end = FindFunction(dll, "_wassert");
  const Function abort_end = FindFunction(dll, "abort");
  const Function compiler_terminate = FindFunction(dll, "__std_terminate");  // what a throwing noexcept function calls
  const Function terminate_end = FindFunction(dll, "terminate");
  const Function parameter_end = FindFunction(dll, "_invalid_parameter_noinfo");
  // The handler Install gives the library: there only while Install sets it.
  const Function parameter_handler = FindFunction(dll, "*failed_check::Install::<lambda_*>::__invoke");
  const Function control_helper = FindFunction(control, "*battle_step::RunHelper");
  if (failures != 0) return failures;
  // The plugin's own _wassert and abort (main.cpp), not the library's (assert.cpp, abort.cpp). Without its own abort an
  // abort case, and without Install's handler the invalid parameter case, would end in the library's fail-fast: those
  // cases run only with them.
  const bool own_abort = abort_end.file.ends_with("main.cpp");
  const bool own_parameter_end = parameter_handler.file.ends_with("failed_check.hpp");
  Expect(check_end.file.ends_with("main.cpp") && own_abort,
         std::format("the linker took the plugin's _wassert and abort ({}, {})", check_end.file, abort_end.file));
  Expect(own_parameter_end, std::format("Install's invalid parameter handler is in the DLL ({})", parameter_handler.file));

  const std::string helper_text = "check failed: helper < HELPER_COUNT, battle_step.hpp line ";
  const auto line_of = [](const Ended& ended, const std::string& text) {
    // The line number moves with the source: taken from the log, a number at least.
    const std::string line = (ended.log.empty() ? "" : ended.log[0]);
    const size_t at = line.find(text);
    const size_t begin = at + text.size();
    const std::string number = (at == std::string::npos ? "" : line.substr(begin, line.find(' ', begin) - begin));
    Expect(!number.empty() && std::ranges::all_of(number, [](char digit) { return digit >= '0' && digit <= '9'; }),
           "the line has the check's text, file and line number");
    return text + number;
  };

  {
    const Ended ended = RunCase(dll, L"check", run_helper);
    ExpectStop("a failed check", ended, EXIT_FAILED_CHECK, line_of(ended, helper_text), run_helper, 1);
    // The same dump as a debugger opens it (dbgeng, Windows' own engine): the failing thread's frames by name.
    std::vector<std::string> frames;
    Microsoft::WRL::ComPtr<IDebugClient> client;
    Microsoft::WRL::ComPtr<IDebugControl> engine;
    Microsoft::WRL::ComPtr<IDebugSymbols> symbols;
    const std::string folder = dll.parent_path().string();
    if (DebugCreate(IID_PPV_ARGS(client.GetAddressOf())) == S_OK && client.As(&engine) == S_OK
        && client.As(&symbols) == S_OK && symbols->SetSymbolPath(folder.c_str()) == S_OK
        && symbols->SetImagePath(folder.c_str()) == S_OK
        && client->OpenDumpFile((ExeFolder() / DUMP_FILE).string().c_str()) == S_OK
        && engine->WaitForEvent(DEBUG_WAIT_DEFAULT, 30000) == S_OK) {
      std::array<DEBUG_STACK_FRAME, 16> stack = {};
      ULONG filled = 0;
      if (engine->GetStackTrace(0, 0, 0, stack.data(), static_cast<ULONG>(stack.size()), &filled) == S_OK) {
        for (const DEBUG_STACK_FRAME& frame : std::span(stack.data(), filled)) {
          std::array<char, 512> frame_name = {};
          ULONG64 displacement = 0;
          if (symbols->GetNameByOffset(frame.InstructionOffset, frame_name.data(), static_cast<ULONG>(frame_name.size()),
                                       nullptr, &displacement)
              != S_OK) {
            frame_name = {'?'};
          }
          frames.push_back(std::format("{}+0x{:x}", frame_name.data(), displacement));
          std::printf("    debugger frame %zu: %s\n", frames.size() - 1, frames.back().c_str());
        }
      }
      client->EndSession(DEBUG_END_PASSIVE);
    }
    Expect(!frames.empty() && frames[0].find("failed_check::Stop") != std::string::npos
               && std::ranges::any_of(frames,
                                      [](const std::string& frame) {
                                        return frame.find("battle_step::RunHelper") != std::string::npos;
                                      }),
           "a failed check: the debugger engine opens the dump; the failing thread is in Stop, called from the check's "
           "function");
  }
  {
    const Ended ended = RunCase(dll, L"list trace", list_trace);
    ExpectStop("another check", ended, EXIT_FAILED_CHECK,
               line_of(ended, "check failed: trace->frames_left != 0, node_clears.hpp line "), list_trace, 1);
  }
  {
    const Ended ended = RunCase(dll, L"mid stub", mid_stub);
    ExpectStop("the third check", ended, EXIT_FAILED_CHECK,
               line_of(ended, "check failed: *gate.thread_slot < TLS_MINIMUM_AVAILABLE, trampoline.hpp line "), mid_stub,
               1);
  }
  for (int round = 0; round < 10; ++round) {
    const Ended ended = RunCase(dll, L"two threads", run_helper);
    ExpectStop("two threads at once", ended, EXIT_FAILED_CHECK, line_of(ended, helper_text), run_helper, 2);
  }
  for (int round = 0; round < 10; ++round) {
    const Ended ended = RunCase(dll, L"busy", run_helper);
    ExpectStop("beside threads that allocate and load", ended, EXIT_FAILED_CHECK, line_of(ended, helper_text), run_helper,
               1);
  }
  {
    const Ended ended = RunCase(dll, L"loader lock", run_helper);
    ExpectStop("under the Windows loader's lock", ended, EXIT_FAILED_CHECK, line_of(ended, helper_text), run_helper, 1);
  }
  {
    // The parked ender wakes under the loader's lock too: a log that never answers there still ends after 5 s.
    const Ended ended = RunCase(dll, L"silent log, loader lock", run_helper);
    std::printf("  a log that never answers, under the loader's lock: exit 0x%08lX after %llu ms, window %s\n",
                ended.exit_code, ended.milliseconds, (ended.window.empty() ? "none" : ended.window.c_str()));
    Expect(ended.window.empty() && !ended.hung && ended.exit_code == EXIT_FAILED_CHECK && ended.milliseconds >= 5000
               && ended.milliseconds < 8000,
           "a log that never answers, under the loader's lock: the process ends after 5 s, no window");
  }
  if (own_abort) {
    const std::string abort_text = "the plugin's code called abort";
    ExpectStop("abort", RunCase(dll, L"library end", abort_end), EXIT_ABORT, abort_text, abort_end, 1);
    // std::terminate's default: the library's terminate calls abort.
    ExpectStop("std::terminate", RunCase(dll, L"library end", compiler_terminate), EXIT_ABORT, abort_text,
               terminate_end, 1);
    // Another abort while the first is in Stop, and two at once: no raise, so each waits in Stop.
    ExpectStop("a second abort while the first is in Stop", RunCase(dll, L"second abort", abort_end), EXIT_ABORT,
               abort_text, abort_end, 2);
    for (int round = 0; round < 10; ++round) {
      ExpectStop("two aborts at once", RunCase(dll, L"aborts at once", abort_end), EXIT_ABORT, abort_text, abort_end, 2);
    }
  }
  if (own_parameter_end) {
    ExpectStop("an invalid parameter", RunCase(dll, L"library end", parameter_end), EXIT_INVALID_PARAMETER,
               "the plugin's code gave its C library an invalid parameter", parameter_end, 1);
  }
  {
    // Before the init: no log yet; the dump has the line.
    const Ended ended = RunCase(dll, L"early", run_helper);
    const Dump dump = ReadDump(run_helper);
    std::printf("  before the init: exit 0x%08lX after %llu ms, window %s, dump %llu KB: %s\n", ended.exit_code,
                ended.milliseconds, (ended.window.empty() ? "none" : ended.window.c_str()), dump.bytes / 1024,
                dump.comment.c_str());
    Expect(ended.window.empty() && !ended.hung && ended.milliseconds < 3000, "before the init: no window, an end in time");
    Expect(ended.exit_code == EXIT_FAILED_CHECK && ended.log.empty(), "before the init: the exit code, no log line");
    Expect(dump.problem.empty() && dump.comment.starts_with("renodx_attila64: " + helper_text)
               && dump.failed_thread_in_function,
           "before the init: a well-formed dump with the line and the stack");
  }
  {
    // A log that never answers: the process still ends, by the second thread.
    const Ended ended = RunCase(dll, L"silent log", run_helper);
    std::printf("  a log that never answers: exit 0x%08lX after %llu ms, window %s\n", ended.exit_code,
                ended.milliseconds, (ended.window.empty() ? "none" : ended.window.c_str()));
    Expect(ended.window.empty() && !ended.hung && ended.exit_code == EXIT_FAILED_CHECK && ended.milliseconds >= 5000
               && ended.milliseconds < 8000,
           "a log that never answers: the process ends after 5 s, no window");
  }
  Expect(RunCase(dll, L"own ends", run_helper).exit_code == 0,
         "the init leaves the process's own abort, parameter and exception ends as they were");
  // The C library finds the box by its name in user32.dll: the shipped DLL has no code left that could.
  Expect(!FileHolds(dll, "MessageBox"), "the DLL holds no name of a message box function");

  // The control: the same check in the DLL with the C library's own _wassert.
  Expect(FileHolds(control, "MessageBox"), "CONTROL: the control DLL holds the name of the message box function");
  const Ended ended = RunCase(control, L"check", control_helper);
  std::printf("  CONTROL without failed_check.hpp: window %s after %llu ms, its process ended here\n",
              (ended.window.empty() ? "none" : ended.window.c_str()), ended.milliseconds);
  Expect(ended.window == "\"Microsoft Visual C++ Runtime Library\"", "CONTROL: the watcher sees the C library's box");
  Expect(!std::filesystem::exists(ExeFolder() / DUMP_FILE), "CONTROL: no dump");

  std::filesystem::remove(ExeFolder() / "failed_check_test_child.log");
  CloseHandle(children);
  CloseDesktop(hidden_desktop);
  std::printf("failed_check_test: %d checks, %d failures\n", checks, failures);
  return failures;
}
