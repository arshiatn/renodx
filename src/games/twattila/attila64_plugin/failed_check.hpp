/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <minidumpapiset.h>
#include <psapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cwchar>
#include <iterator>
#include <span>
#include <utility>

#include "loader_api.h"

// How the game ends when a check of the plugin's fails (assert: the DLL is built without NDEBUG, the checks stay in the
// shipped one), or when the plugin's C library ends the process (abort, an invalid parameter): one line in the loader's
// log, a small dump beside it, then the process ends. Never a window: the library's own _wassert opens a task-modal
// Abort / Retry / Ignore box here (ucrt\startup\assert.cpp: a DLL that links it statically never gets an application
// type, so the default is the box, whatever the exe is), which behind a fullscreen game looks like a freeze. The form is
// the DLAA helper's (dlaa_helper/main.cpp StopOnCrtEnd, ClaimDump, WriteDump): one writer, its line, a dump, the end.
// main.cpp's _wassert and abort send a failed check and an abort here ([OURS], the reasons beside them), Install sets the
// invalid parameter end and the ender. The plugin links its C library statically (/MT), so everything set here is this
// DLL's alone: the invalid parameter handler is a variable inside this image. The game's, the loader's and the add-on's
// libraries keep theirs, nothing of it outlives the DLL (the plugin pins itself) and nothing is taken back at an unload.
// No exception filter is set: a crash of the game's goes to the loader's and the add-on's reports as before
// (device_loss.hpp OnUnhandled), and a failed check, no exception, reaches neither.
namespace twattila::attila64_plugin::failed_check {

// The process's exit code, and the dump's exception code. The first two are the DLAA helper's for the same ends
// (dlaa_bridge.h HELPER_EXIT_*).
enum ExitCode : uint32_t {
  EXIT_INVALID_PARAMETER = 0xE0000003,
  EXIT_ABORT = 0xE0000004,
  EXIT_FAILED_CHECK = 0xE0000005,
};
// Beside the game's exe, where the loader keeps its log; the last one only. No other part writes a file of this name
// (the add-on's is renodx-stall.dmp, the helper's renodx-tw-dlaa64.dmp).
inline constexpr wchar_t DUMP_FILE[] = L"renodx_attila64.dmp";
// The failing thread's stack in the dump, any other thread's, and all of them together.
inline constexpr size_t FAILED_STACK_BYTES = 256 * 1024;
inline constexpr size_t OTHER_STACK_BYTES = 64 * 1024;
inline constexpr size_t ALL_STACK_BYTES = 8 * 1024 * 1024;
// The process ends by then whatever the log or the disk does: a write to either can stall for longer.
inline constexpr DWORD END_AFTER_MS = 5000;
// The loader's log call returns before its line is on the disk (a thread of the loader's own writes it), and
// TerminateProcess drops what still waits. The loader's own ends give that writer 500 ms too.
inline constexpr DWORD LOG_WRITE_MS = 500;
// How long Install waits for its ender to park: one thread start, well under a millisecond, while the Windows loader's
// lock is free.
inline constexpr DWORD PARK_WAIT_MS = 1000;

static std::atomic<decltype(LoaderApi::log)> loader_log = nullptr;  // null until Install

// The ender: END_AFTER_MS after its start, or after `wake` when it has one, it ends the process with `end_code`, whatever
// the log or the disk does. Install starts one parked on `end_wake`; Stop wakes it, or starts one of its own when the
// failure comes before Install.
static std::atomic<uint32_t> end_code = 0;
static std::atomic<HANDLE> end_wake = nullptr;  // null until Install
static DWORD ender_thread_id = 0;               // set before end_wake
static HANDLE ender_parked_event = nullptr;     // Install's, set before its ender starts
static DWORD WINAPI EndLater(void* wake) {
  if (wake != nullptr) {
    // Parked and in the wait at once: from here on it runs none of the DLL's code until it is woken.
    SignalObjectAndWait(ender_parked_event, wake, INFINITE, FALSE);
  }
  Sleep(END_AFTER_MS);
  TerminateProcess(GetCurrentProcess(), end_code.load(std::memory_order_acquire));
  return 0;
}

// The dump's working memory: one block from Windows at the failure, no byte of it in the DLL's image.
struct DumpMemory {
  std::array<wchar_t, 1024> path;
  CONTEXT registers;  // a stopped thread's
  std::array<uint8_t, OTHER_STACK_BYTES> stack;
  std::array<MINIDUMP_THREAD, 1024> threads;
  std::array<MINIDUMP_MEMORY_DESCRIPTOR, 1024> stacks;
  std::array<HMODULE, 1024> handles;
  std::array<MINIDUMP_MODULE, 1024> modules;
  std::array<IMAGE_DEBUG_DIRECTORY, 16> debug_entries;  // a module's
  std::array<uint8_t, 1024> codeview;                   // a module's CodeView record
};

// The end, on any thread, whatever that thread holds: `what`'s line, the dump and its line, then TerminateProcess
// with `exit_code`. One thread writes; a second one that comes here meanwhile waits for that end.
// [OURS] TerminateProcess, not the library's own end (abort -> __fastfail -> Windows Error Reporting, whose report can
// show a window and comes before any line of ours) nor ExitProcess (every DLL's detach over threads it has just killed).
[[noreturn]] static void Stop(ExitCode exit_code, const char* what) {
  static std::atomic<bool> stopping = false;
  if (stopping.exchange(true)) {
    Sleep(INFINITE);
  }
  // Before anything that can block: the process ends in time even where the log or the disk never answers. The parked
  // ender needs nothing to wake, the Windows loader's lock included; one started here runs only once that lock is free.
  end_code.store(exit_code, std::memory_order_release);
  DWORD ender = 0;
  if (const HANDLE wake = end_wake.load(std::memory_order_acquire); wake != nullptr) {
    ender = ender_thread_id;
    SetEvent(wake);
  } else {
    CreateThread(nullptr, 0, EndLater, nullptr, 0, &ender);
  }
  CONTEXT failed = {};
  RtlCaptureContext(&failed);
  std::array<char, 512> line = {};
  std::snprintf(line.data(), line.size(), "renodx_attila64: %s (thread %lu): the game ends, exit code 0x%08X", what,
                GetCurrentThreadId(), static_cast<uint32_t>(exit_code));
  const auto log = loader_log.load(std::memory_order_acquire);
  if (log != nullptr) {
    log("%s", line.data());
  } else {
    // Before the plugin's init there is no log: the dump's comment and a debugger have the line.
    OutputDebugStringA(line.data());
  }

  // The dump: every thread's registers and stack (this thread's first, `failed` its registers and the dump's exception),
  // the modules with their CodeView records, and the line as the dump's comment, which a debugger prints as it opens the
  // file. Its size; 0: none was written.
  // [OURS] Written by hand like the add-on's stall dump (device_loss.hpp LogStall, whose code is built around the
  // add-on's log and heap, so this is the plugin's own small one), not by MiniDumpWriteDump. Microsoft's page asks for
  // that call from another process: the plugin has none of its own, and Windows Error Reporting's LocalDumps needs a
  // registry key. Inside this process it stops every other thread and then allocates, and with one of them stopped
  // inside the heap it never returns. Here one thread at a time is stopped, with system calls only
  // until it runs again; the ender is not stopped.
  const uint32_t dump_size = [&]() -> uint32_t {
    auto* memory = static_cast<DumpMemory*>(
        VirtualAlloc(nullptr, sizeof(DumpMemory), MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
    if (memory == nullptr) return 0;
    const auto path_capacity = static_cast<DWORD>(memory->path.size() - std::size(DUMP_FILE));
    const DWORD path_length = GetModuleFileNameW(nullptr, memory->path.data(), path_capacity);
    wchar_t* separator = std::wcsrchr(memory->path.data(), L'\\');
    if (path_length == 0 || path_length == path_capacity || separator == nullptr) return 0;
    std::wmemcpy(separator + 1, DUMP_FILE, std::size(DUMP_FILE));
    const HANDLE file = CreateFileW(memory->path.data(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return 0;

    const HANDLE process = GetCurrentProcess();
    const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    bool saved = true;
    RVA file_end = 0;
    // `data` behind what the file holds; returns its place.
    const auto append = [&](const void* data, size_t size) {
      DWORD written = 0;
      saved = saved && WriteFile(file, data, static_cast<DWORD>(size), &written, nullptr) != FALSE && written == size;
      return std::exchange(file_end, file_end + static_cast<RVA>(size));
    };
    const auto append_stream = [&](ULONG32 type, const void* data, size_t size) {
      return MINIDUMP_DIRECTORY{
          .StreamType = type,
          .Location = {.DataSize = static_cast<ULONG32>(size), .Rva = append(data, size)}};
    };

    // The directory is written once more at the end, with the streams' places.
    std::array<MINIDUMP_DIRECTORY, 7> directory = {};
    const MINIDUMP_HEADER header = {.Signature = MINIDUMP_SIGNATURE,
                                    .Version = MINIDUMP_VERSION,
                                    .NumberOfStreams = static_cast<ULONG32>(directory.size()),
                                    .StreamDirectoryRva = sizeof(MINIDUMP_HEADER),
                                    .TimeDateStamp = static_cast<ULONG32>(std::time(nullptr))};
    append(&header, sizeof(header));
    append(directory.data(), sizeof(directory));
    directory[0] = append_stream(CommentStreamA, line.data(), std::strlen(line.data()) + 1);

    SYSTEM_INFO processor = {};
    GetNativeSystemInfo(&processor);
    // GetVersionEx answers for the exe's manifest, not for Windows.
    RTL_OSVERSIONINFOW windows = {.dwOSVersionInfoSize = sizeof(windows)};
    if (const auto get_version =
            reinterpret_cast<LONG(WINAPI*)(RTL_OSVERSIONINFOW*)>(GetProcAddress(ntdll, "RtlGetVersion"));
        get_version != nullptr) {
      get_version(&windows);
    }
    // A length in bytes, the text, a terminator: no service pack.
    constexpr std::array<uint8_t, sizeof(ULONG32) + sizeof(wchar_t)> EMPTY_TEXT = {};
    MINIDUMP_SYSTEM_INFO system_info = {};
    system_info.ProcessorArchitecture = PROCESSOR_ARCHITECTURE_AMD64;
    system_info.ProcessorLevel = processor.wProcessorLevel;
    system_info.ProcessorRevision = processor.wProcessorRevision;
    system_info.NumberOfProcessors = static_cast<UCHAR>(std::min<DWORD>(processor.dwNumberOfProcessors, 255));
    system_info.ProductType = VER_NT_WORKSTATION;
    system_info.MajorVersion = windows.dwMajorVersion;
    system_info.MinorVersion = windows.dwMinorVersion;
    system_info.BuildNumber = windows.dwBuildNumber;
    system_info.PlatformId = VER_PLATFORM_WIN32_NT;
    system_info.CSDVersionRva = append(EMPTY_TEXT.data(), EMPTY_TEXT.size());
    directory[1] = append_stream(SystemInfoStream, &system_info, sizeof(system_info));
    const MINIDUMP_MISC_INFO ids = {
        .SizeOfInfo = sizeof(ids), .Flags1 = MINIDUMP_MISC1_PROCESS_ID, .ProcessId = GetCurrentProcessId()};
    directory[2] = append_stream(MiscInfoStream, &ids, sizeof(ids));

    // ntdll's THREAD_BASIC_INFORMATION (class 0): a debugger wants each thread's environment block.
    struct ThreadBasics {
      LONG exit_status;
      void* environment;
      void* process_id;
      void* thread_id;
      uintptr_t affinity;
      LONG priority;
      LONG base_priority;
    };
    const auto query_thread = reinterpret_cast<LONG(NTAPI*)(HANDLE, int, void*, ULONG, ULONG*)>(
        GetProcAddress(ntdll, "NtQueryInformationThread"));
    // A thread's registers and stack, from the stack pointer to its committed end or `limit`. `stopped`: another
    // thread, held stopped until its stack is copied; this thread's own goes to the file as it is. A stack that could
    // not be read is in the thread's entry with no bytes and not in the memory list.
    ULONG32 thread_count = 0;
    ULONG32 stack_count = 0;
    size_t stack_total = 0;
    const auto append_thread = [&](DWORD id, HANDLE stopped, size_t limit) {
      CONTEXT* const registers = &memory->registers;
      SIZE_T stack_size = 0;
      auto environment = reinterpret_cast<uintptr_t>(NtCurrentTeb());
      if (stopped == nullptr) {
        *registers = failed;
      } else {
        ThreadBasics basics = {};
        environment = 0;
        if (query_thread != nullptr && query_thread(stopped, 0, &basics, sizeof(basics), nullptr) >= 0) {
          environment = reinterpret_cast<uintptr_t>(basics.environment);
        }
        registers->ContextFlags = CONTEXT_FULL;
        if (SuspendThread(stopped) == static_cast<DWORD>(-1)) return;
      }
      const bool known = stopped == nullptr || GetThreadContext(stopped, registers) != FALSE;
      const auto* const top = reinterpret_cast<const uint8_t*>(registers->Rsp);
      if (MEMORY_BASIC_INFORMATION pages = {}; known && stack_total < ALL_STACK_BYTES
                                               && VirtualQuery(top, &pages, sizeof(pages)) != 0
                                               && pages.State == MEM_COMMIT) {
        stack_size = std::min<size_t>(static_cast<const uint8_t*>(pages.BaseAddress) + pages.RegionSize - top, limit);
        if (stopped != nullptr) {
          ReadProcessMemory(process, top, memory->stack.data(), stack_size, &stack_size);
        }
      }
      if (stopped != nullptr) {
        ResumeThread(stopped);
      }
      if (!known) return;
      const MINIDUMP_MEMORY_DESCRIPTOR stack = {
          .StartOfMemoryRange = registers->Rsp,
          .Memory = {.DataSize = static_cast<ULONG32>(stack_size),
                     .Rva = append((stopped != nullptr ? memory->stack.data() : top), stack_size)}};
      if (stack_size != 0) {
        memory->stacks[stack_count++] = stack;
      }
      memory->threads[thread_count++] = {
          .ThreadId = id,
          .Teb = environment,
          .Stack = stack,
          .ThreadContext = {.DataSize = sizeof(CONTEXT), .Rva = append(registers, sizeof(CONTEXT))}};
      stack_total += stack_size;
    };
    const DWORD failed_thread = GetCurrentThreadId();
    append_thread(failed_thread, nullptr, FAILED_STACK_BYTES);
    const MINIDUMP_EXCEPTION_STREAM exception = {
        .ThreadId = failed_thread,
        .ExceptionRecord = {.ExceptionCode = exit_code, .ExceptionAddress = failed.Rip},
        .ThreadContext = memory->threads[0].ThreadContext};
    directory[3] = append_stream(ExceptionStream, &exception, sizeof(exception));
    if (const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0); snapshot != INVALID_HANDLE_VALUE) {
      THREADENTRY32 entry = {.dwSize = sizeof(entry)};
      for (BOOL more = Thread32First(snapshot, &entry); more != FALSE && thread_count < memory->threads.size();
           more = Thread32Next(snapshot, &entry)) {
        if (entry.th32OwnerProcessID != ids.ProcessId || entry.th32ThreadID == failed_thread
            || entry.th32ThreadID == ender) {
          continue;
        }
        const HANDLE other = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE,
                                        entry.th32ThreadID);
        if (other == nullptr) continue;
        append_thread(entry.th32ThreadID, other, OTHER_STACK_BYTES);
        CloseHandle(other);
      }
      CloseHandle(snapshot);
    }
    // A list is its count, then its entries.
    const auto append_list = [&](ULONG32 type, ULONG32 count, const void* entries, size_t entry_size) {
      MINIDUMP_DIRECTORY list = append_stream(type, &count, sizeof(count));
      append(entries, count * entry_size);
      list.Location.DataSize += static_cast<ULONG32>(count * entry_size);
      return list;
    };
    directory[4] = append_list(ThreadListStream, thread_count, memory->threads.data(), sizeof(MINIDUMP_THREAD));
    directory[5] = append_list(MemoryListStream, stack_count, memory->stacks.data(), sizeof(MINIDUMP_MEMORY_DESCRIPTOR));

    // The modules, read as another process would read them: no loader lock.
    ULONG32 module_count = 0;
    DWORD handle_bytes = 0;
    if (K32EnumProcessModules(process, memory->handles.data(), sizeof(memory->handles), &handle_bytes) != FALSE) {
      const size_t handle_count = std::min<size_t>(handle_bytes / sizeof(HMODULE), memory->handles.size());
      for (size_t index = 0; index < handle_count; ++index) {
        const HMODULE handle = memory->handles[index];
        MODULEINFO info = {};
        if (K32GetModuleInformation(process, handle, &info, sizeof(info)) == FALSE) continue;
        const ULONG32 name_bytes =
            K32GetModuleFileNameExW(process, handle, memory->path.data(), path_capacity) * sizeof(wchar_t);
        if (name_bytes == 0) continue;  // unloaded since: a module with no name would not be found by a debugger
        MINIDUMP_MODULE module = {.BaseOfImage = reinterpret_cast<uintptr_t>(info.lpBaseOfDll),
                                  .SizeOfImage = info.SizeOfImage,
                                  .ModuleNameRva = append(&name_bytes, sizeof(name_bytes))};
        append(memory->path.data(), name_bytes);
        append(L"", sizeof(wchar_t));
        // What a debugger matches the file on disk by, and the CodeView record (RSDS: the PDB's GUID, age and name) it
        // finds the symbols by on another PC.
        const auto* const image = reinterpret_cast<const uint8_t*>(handle);
        IMAGE_DOS_HEADER dos = {};
        IMAGE_NT_HEADERS headers = {};
        if (ReadProcessMemory(process, image, &dos, sizeof(dos), nullptr) != FALSE
            && ReadProcessMemory(process, image + dos.e_lfanew, &headers, sizeof(headers), nullptr) != FALSE) {
          module.TimeDateStamp = headers.FileHeader.TimeDateStamp;
          module.CheckSum = headers.OptionalHeader.CheckSum;
          const IMAGE_DATA_DIRECTORY& debug = headers.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DEBUG];
          const size_t entry_count =
              std::min<size_t>(debug.Size / sizeof(IMAGE_DEBUG_DIRECTORY), memory->debug_entries.size());
          const std::span<const IMAGE_DEBUG_DIRECTORY> entries(memory->debug_entries.data(), entry_count);
          if (entry_count != 0
              && ReadProcessMemory(process, image + debug.VirtualAddress, memory->debug_entries.data(),
                                   entries.size_bytes(), nullptr)
                     != FALSE) {
            for (const IMAGE_DEBUG_DIRECTORY& entry : entries) {
              if (entry.Type != IMAGE_DEBUG_TYPE_CODEVIEW || entry.SizeOfData > memory->codeview.size()) continue;
              if (ReadProcessMemory(process, image + entry.AddressOfRawData, memory->codeview.data(), entry.SizeOfData,
                                    nullptr)
                  != FALSE) {
                module.CvRecord = {.DataSize = entry.SizeOfData,
                                   .Rva = append(memory->codeview.data(), entry.SizeOfData)};
              }
              break;
            }
          }
        }
        memory->modules[module_count++] = module;
      }
    }
    directory[6] = append_list(ModuleListStream, module_count, memory->modules.data(), sizeof(MINIDUMP_MODULE));

    const uint32_t size = file_end;
    saved = saved && SetFilePointer(file, sizeof(header), nullptr, FILE_BEGIN) != INVALID_SET_FILE_POINTER;
    append(directory.data(), sizeof(directory));
    CloseHandle(file);
    return (saved ? size : 0);
  }();

  if (log != nullptr) {
    if (dump_size != 0) {
      log("renodx_attila64: %ls written beside this log (%u KB)", DUMP_FILE, dump_size / 1024);
    } else {
      log("renodx_attila64: %ls could not be written beside this log", DUMP_FILE);
    }
    Sleep(LOG_WRITE_MS);
  }
  TerminateProcess(GetCurrentProcess(), exit_code);
  for (;;) {
    Sleep(INFINITE);
  }
}

// Once, at the plugin's init: the log, the invalid parameter handler and the parked ender. Failed checks and aborts need
// no handler (main.cpp's _wassert and abort) and, as the invalid parameter, reach Stop directly: one writer each time.
// Checks and aborts are covered from the DLL's first instruction; an invalid parameter only from here on (before, in the
// library's start, DllMain or the init's first lines, it still takes the library's fail-fast). No pure call handler:
// the DLL has no virtual function, and a pure call ends in abort anyway. A failure to make or park the ender is a line.
// [OURS] The ender is made here, for the whole game, not at the failure as in the DLAA helper's form: a thread made at
// the failure starts only once the Windows loader's lock is free, so a failure under that lock with a log that never
// answers would not end. Parked on its event it takes no time. Install returns once it is parked (the loader calls the
// init outside that lock): a module freed after that leaves it waiting in the system, never in freed code (the tests
// free their copies of the DLL).
static void Install(const LoaderApi& loader) {
  loader_log.store(loader.log, std::memory_order_release);
  _set_invalid_parameter_handler([](const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, uintptr_t) {
    Stop(EXIT_INVALID_PARAMETER, "the plugin's code gave its C library an invalid parameter");
  });
  const HANDLE wake = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  ender_parked_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  HANDLE ender = nullptr;
  if (wake != nullptr && ender_parked_event != nullptr) {
    ender = CreateThread(nullptr, 0, EndLater, wake, 0, &ender_thread_id);
  }
  if (ender == nullptr) {
    loader.log("renodx_attila64: the failed-check ender could not be made (error %lu): a failed check under the "
               "Windows loader's lock may not end",
               GetLastError());
    if (wake != nullptr) {
      CloseHandle(wake);
    }
    if (ender_parked_event != nullptr) {
      CloseHandle(ender_parked_event);
    }
    return;
  }
  SetThreadDescription(ender, L"renodx_attila64 failed-check ender");
  CloseHandle(ender);
  if (WaitForSingleObject(ender_parked_event, PARK_WAIT_MS) != WAIT_OBJECT_0) {
    loader.log("renodx_attila64: the failed-check ender is not parked after %lu ms: a failed check under the "
               "Windows loader's lock may not end",
               PARK_WAIT_MS);
  }
  end_wake.store(wake, std::memory_order_release);
}

}  // namespace twattila::attila64_plugin::failed_check
