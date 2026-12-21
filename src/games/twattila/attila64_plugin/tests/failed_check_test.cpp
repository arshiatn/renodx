/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// How the game ends when a check of the plugin's fails (failed_check.hpp), on the real DLL: every case is a child
// process that loads it, starts its init with a stand-in loader and calls one of its functions so that the function's
// own assert fails (or one of its C library's ends). Checked from here: the log line, the dump (read back), the exit
// code, the time, and that no window opened. The children run on a desktop of the test's own that is never shown, so
// nothing can come up on the user's screen, and a window there is seen, named and ended with its process.
// The control is the same DLL built without failed_check.hpp (build.ps1, CONTROL_CHECK_BOX): the watcher has to see
// the C library's box.
// failed_check_test.exe <renodx_attila64.dll> [<control DLL>] (without it: control\renodx_attila64.dll beside this
// exe), each DLL with its PDB beside it; exit code = failures.

#include <windows.h>

#include <dbghelp.h>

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
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "../loader_api.h"

#pragma comment(lib, "dbghelp.lib")
#pragma comment(lib, "user32.lib")

namespace {

using namespace twattila::attila64_plugin;

constexpr uint32_t EXIT_INVALID_PARAMETER = 0xE0000003;
constexpr uint32_t EXIT_ABORT = 0xE0000004;
constexpr uint32_t EXIT_FAILED_CHECK = 0xE0000005;
constexpr uint32_t EXIT_WENT_ON = 1;  // a child's: the call that has to end the process came back
constexpr DWORD CASE_LIMIT_MS = 15000;
constexpr const wchar_t* CHILD = L"child";
constexpr const wchar_t* DESKTOP = L"renodx_failed_check_test";

int checks = 0;
int failures = 0;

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

// ---- The child.

// The loader's log as loader 1.3.28 writes it: a line is copied and a thread of its own writes it, here a little later,
// so a process that ends right behind its line loses it.
constexpr DWORD LOG_DELAY_MS = 100;
std::shared_mutex log_mutex;
std::string log_text;
HANDLE log_event = nullptr;
void ChildLog(const char* format, ...) noexcept {
  std::array<char, 1024> line = {};
  va_list arguments;
  va_start(arguments, format);
  std::vsnprintf(line.data(), line.size(), format, arguments);
  va_end(arguments);
  const std::unique_lock lock(log_mutex);
  log_text += line.data();
  log_text += '\n';
  SetEvent(log_event);
}
void SilentLog(const char*, ...) noexcept { Sleep(INFINITE); }

// `child <DLL> <case> <the called function's place in the DLL, hex> <log file>`.
int RunChild(wchar_t** arguments) {
  const std::wstring_view name = arguments[3];
  const HMODULE dll = LoadLibraryW(arguments[2]);
  if (dll == nullptr) return 2;
  const uintptr_t function = reinterpret_cast<uintptr_t>(dll) + std::wcstoull(arguments[4], nullptr, 16);
  log_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  std::atomic<bool> log_open = false;
  std::thread([&log_open, path = std::filesystem::path(arguments[5])] {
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
  const LoaderApi api = {.api_version = LOADER_API_VERSION,
                         .engine_version = "test",
                         .plugin_dir = "",
                         .log = (name == L"silent log" ? &SilentLog : &ChildLog)};
  if (name != L"early") {
    const auto init = reinterpret_cast<int (*)(const LoaderApi*)>(GetProcAddress(dll, "attila64_plugin_init"));
    if (name == L"silent log") {
      // The init's refusal is a line too, so that thread stays in it.
      std::thread([init, &api] { init(&api); }).detach();
      Sleep(200);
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

  // Zeros in place of the game's objects: each called function's assert is its first statement.
  static std::array<uint8_t, 4096> zeros = {};
  const auto call = [&] {
    if (name == L"list trace") {
      reinterpret_cast<void (*)(const void*, void*, uint32_t, const void*)>(function)(zeros.data(), zeros.data(), 0,
                                                                                      zeros.data());
    } else if (name == L"library end") {
      reinterpret_cast<void (*)()>(function)();
    } else {
      reinterpret_cast<void(ATTILA64_GAME_CALL*)(void*)>(function)(zeros.data());
    }
  };
  if (name == L"two threads") {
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
  } else if (name == L"loader lock") {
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
    call();
  }
  return EXIT_WENT_ON;
}

// ---- The parent.

struct Function {
  uint64_t place = 0;  // in the DLL
  uint32_t size = 0;
};

// A function of the DLL's by its name's mask, from its PDB; nothing found: size 0.
Function FindFunction(const std::filesystem::path& dll, const char* mask) {
  constexpr DWORD64 BASE = 0x180000000;
  const HANDLE symbols = GetCurrentProcess();
  Function found = {};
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

// One child on the test's desktop, watched until it ends, opens a window or runs past the limit.
Ended RunCase(const std::filesystem::path& dll, std::wstring_view name, const Function& function, HDESK desktop) {
  const std::filesystem::path folder = ExeFolder();
  const std::filesystem::path log = folder / "failed_check_test_child.log";
  std::filesystem::remove(log);
  std::filesystem::remove(folder / "renodx_attila64.dmp");
  std::array<wchar_t, MAX_PATH> exe = {};
  GetModuleFileNameW(nullptr, exe.data(), MAX_PATH);
  std::wstring command = std::format(L"\"{}\" {} \"{}\" \"{}\" {:x} \"{}\"", exe.data(), CHILD, dll.wstring(), name,
                                     function.place, log.wstring());
  std::wstring desktop_name = std::format(L"WinSta0\\{}", DESKTOP);
  // No console and no standard handles, as a game that Steam starts.
  STARTUPINFOW start = {.cb = sizeof(start), .lpDesktop = desktop_name.data()};
  PROCESS_INFORMATION child = {};
  Ended ended;
  const uint64_t began = GetTickCount64();
  if (CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, DETACHED_PROCESS, nullptr, folder.c_str(), &start,
                     &child)
      == FALSE) {
    Expect(false, std::format("a child process starts (error {})", GetLastError()));
    return ended;
  }
  struct Watch {
    DWORD process;
    std::string title;
  } watch = {.process = child.dwProcessId};
  while (WaitForSingleObject(child.hProcess, 5) == WAIT_TIMEOUT) {
    EnumDesktopWindows(
        desktop,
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
  std::string comment;
  uint32_t exception_code = 0;
  uint32_t threads = 0;
  uint32_t modules = 0;
  uint32_t threads_in_function = 0;  // threads with a return address into the failed function on their stack
  bool failed_thread_in_function = false;
};

// The dump beside this exe as dbghelp reads it.
Dump ReadDump(const Function& function) {
  Dump dump;
  std::ifstream file(ExeFolder() / "renodx_attila64.dmp", std::ios::binary);
  std::stringstream content;
  content << file.rdbuf();
  const std::string bytes = content.str();
  dump.bytes = bytes.size();
  if (bytes.size() < sizeof(MINIDUMP_HEADER)) return dump;
  auto* const base = const_cast<char*>(bytes.data());
  const auto stream = [&](ULONG type) -> const void* {
    void* data = nullptr;
    ULONG size = 0;
    MINIDUMP_DIRECTORY* entry = nullptr;
    const bool found = MiniDumpReadDumpStream(base, type, &entry, &data, &size) != FALSE;
    return (found && entry->Location.Rva + size <= bytes.size() ? data : nullptr);
  };
  const auto* const comment = static_cast<const char*>(stream(CommentStreamA));
  const auto* const system = static_cast<const MINIDUMP_SYSTEM_INFO*>(stream(SystemInfoStream));
  const auto* const exception = static_cast<const MINIDUMP_EXCEPTION_STREAM*>(stream(ExceptionStream));
  const auto* const threads = static_cast<const MINIDUMP_THREAD_LIST*>(stream(ThreadListStream));
  const auto* const memory = static_cast<const MINIDUMP_MEMORY_LIST*>(stream(MemoryListStream));
  const auto* const modules = static_cast<const MINIDUMP_MODULE_LIST*>(stream(ModuleListStream));
  if (comment == nullptr || system == nullptr || exception == nullptr || threads == nullptr || memory == nullptr
      || modules == nullptr || system->MajorVersion < 10) {
    return dump;
  }
  dump.comment = comment;
  dump.exception_code = exception->ExceptionRecord.ExceptionCode;
  dump.threads = threads->NumberOfThreads;
  dump.modules = modules->NumberOfModules;
  uint64_t function_begin = 0;
  for (ULONG32 index = 0; index < modules->NumberOfModules; ++index) {
    const MINIDUMP_MODULE& module = modules->Modules[index];
    const auto* const name = reinterpret_cast<const MINIDUMP_STRING*>(base + module.ModuleNameRva);
    if (std::wstring_view(name->Buffer, name->Length / sizeof(wchar_t)).ends_with(L"\\renodx_attila64.dll")
        && module.TimeDateStamp != 0) {
      function_begin = module.BaseOfImage + function.place;
    }
  }
  for (ULONG32 index = 0; index < threads->NumberOfThreads && function_begin != 0; ++index) {
    const MINIDUMP_THREAD& thread = threads->Threads[index];
    bool inside = false;
    for (ULONG32 offset = 0; offset + sizeof(uint64_t) <= thread.Stack.Memory.DataSize; offset += sizeof(uint64_t)) {
      uint64_t word = 0;
      std::memcpy(&word, base + thread.Stack.Memory.Rva + offset, sizeof(word));
      inside = inside || (word > function_begin && word <= function_begin + function.size);
    }
    dump.threads_in_function += (inside ? 1 : 0);
    if (inside && thread.ThreadId == exception->ThreadId) {
      dump.failed_thread_in_function = true;
    }
  }
  return dump;
}

// One case's rows: the code, no window, an end in time, one line with `text`, one readable dump with that line and the
// failed function on the failing thread's stack, one line about the dump.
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
                    == std::format("renodx_attila64: renodx_attila64.dmp written beside this log ({} KB)",
                                   dump.bytes / 1024),
         name + ": one line names the dump and its size");
  Expect(!ended.log.empty() && dump.comment == ended.log[0], name + ": the dump's comment is the log's line");
  Expect(dump.exception_code == exit_code && dump.modules > 3, name + ": the dump has the end's code and the modules");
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
  if (argc == 6 && std::wcscmp(argv[1], CHILD) == 0) return RunChild(argv);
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
  const HDESK desktop = CreateDesktopW(DESKTOP, nullptr, nullptr, 0, GENERIC_ALL, nullptr);
  Expect(visible_station && desktop != nullptr, "a desktop of the test's own, never shown");
  if (!visible_station || desktop == nullptr) return failures;

  const Function run_helper = FindFunction(dll, "*battle_step::RunHelper");
  const Function list_trace = FindFunction(dll, "*node_clears::TraceMeshLists");
  const Function abort_end = FindFunction(dll, "abort");
  const Function parameter_end = FindFunction(dll, "_invalid_parameter_noinfo");
  const Function control_helper = FindFunction(control, "*battle_step::RunHelper");
  if (failures != 0) return failures;

  const std::string helper_text = "check failed: helper < HELPER_COUNT, battle_step.hpp line ";
  const auto line_of = [](const Ended& ended, const std::string& text) {
    // The line number moves with the source: taken from the log, a number at least.
    const std::string line = (ended.log.empty() ? "" : ended.log[0]);
    const size_t at = line.find(text);
    const std::string number =
        (at == std::string::npos ? "" : line.substr(at + text.size(), line.find(' ', at + text.size()) - at - text.size()));
    Expect(!number.empty() && std::ranges::all_of(number, [](char digit) { return digit >= '0' && digit <= '9'; }),
           "the line has the check's text, file and line number");
    return text + number;
  };

  {
    const Ended ended = RunCase(dll, L"check", run_helper, desktop);
    ExpectStop("a failed check", ended, EXIT_FAILED_CHECK, line_of(ended, helper_text), run_helper, 1);
  }
  {
    const Ended ended = RunCase(dll, L"list trace", list_trace, desktop);
    ExpectStop("another check", ended, EXIT_FAILED_CHECK,
               line_of(ended, "check failed: trace->frames_left != 0, node_clears.hpp line "), list_trace, 1);
  }
  for (int round = 0; round < 10; ++round) {
    const Ended ended = RunCase(dll, L"two threads", run_helper, desktop);
    ExpectStop("two threads at once", ended, EXIT_FAILED_CHECK, line_of(ended, helper_text), run_helper, 2);
  }
  for (int round = 0; round < 10; ++round) {
    const Ended ended = RunCase(dll, L"busy", run_helper, desktop);
    ExpectStop("beside threads that allocate and load", ended, EXIT_FAILED_CHECK, line_of(ended, helper_text), run_helper,
               1);
  }
  {
    const Ended ended = RunCase(dll, L"loader lock", run_helper, desktop);
    ExpectStop("under the Windows loader's lock", ended, EXIT_FAILED_CHECK, line_of(ended, helper_text), run_helper, 1);
  }
  ExpectStop("abort", RunCase(dll, L"library end", abort_end, desktop), EXIT_ABORT, "the plugin's code called abort",
             abort_end, 1);
  ExpectStop("an invalid parameter", RunCase(dll, L"library end", parameter_end, desktop), EXIT_INVALID_PARAMETER,
             "the plugin's code gave its C library an invalid parameter", parameter_end, 1);
  {
    // Before the init: no log yet; the dump has the line.
    const Ended ended = RunCase(dll, L"early", run_helper, desktop);
    const Dump dump = ReadDump(run_helper);
    std::printf("  before the init: exit 0x%08lX after %llu ms, window %s, dump %llu KB: %s\n", ended.exit_code,
                ended.milliseconds, (ended.window.empty() ? "none" : ended.window.c_str()), dump.bytes / 1024,
                dump.comment.c_str());
    Expect(ended.window.empty() && !ended.hung && ended.milliseconds < 3000, "before the init: no window, an end in time");
    Expect(ended.exit_code == EXIT_FAILED_CHECK && ended.log.empty(), "before the init: the exit code, no log line");
    Expect(dump.comment.starts_with("renodx_attila64: " + helper_text) && dump.failed_thread_in_function,
           "before the init: the dump has the line and the stack");
  }
  {
    // A log that never answers: the process still ends, by the second thread.
    const Ended ended = RunCase(dll, L"silent log", run_helper, desktop);
    std::printf("  a log that never answers: exit 0x%08lX after %llu ms, window %s\n", ended.exit_code,
                ended.milliseconds, (ended.window.empty() ? "none" : ended.window.c_str()));
    Expect(ended.window.empty() && !ended.hung && ended.exit_code == EXIT_FAILED_CHECK && ended.milliseconds >= 5000
               && ended.milliseconds < 8000,
           "a log that never answers: the process ends after 5 s, no window");
  }
  Expect(RunCase(dll, L"own ends", run_helper, desktop).exit_code == 0,
         "the init leaves the process's own abort, parameter and exception ends as they were");
  // The C library finds the box by its name in user32.dll: the shipped DLL has no code left that could.
  Expect(!FileHolds(dll, "MessageBox"), "the DLL holds no name of a message box function");

  // The control: the same check in the DLL with the C library's own _wassert.
  Expect(FileHolds(control, "MessageBox"), "CONTROL: the control DLL holds the name of the message box function");
  const Ended ended = RunCase(control, L"check", control_helper, desktop);
  std::printf("  CONTROL without failed_check.hpp: window %s after %llu ms, its process ended here\n",
              (ended.window.empty() ? "none" : ended.window.c_str()), ended.milliseconds);
  Expect(ended.window == "\"Microsoft Visual C++ Runtime Library\"", "CONTROL: the watcher sees the C library's box");
  Expect(!std::filesystem::exists(ExeFolder() / "renodx_attila64.dmp"), "CONTROL: no dump");

  std::filesystem::remove(ExeFolder() / "failed_check_test_child.log");
  CloseDesktop(desktop);
  std::printf("failed_check_test: %d checks, %d failures\n", checks, failures);
  return failures;
}
