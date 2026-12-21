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
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cwchar>
#include <iterator>
#include <utility>

#include "loader_api.h"

// How the game ends when a check of the plugin's fails (assert: the DLL is built without NDEBUG, the checks stay in the
// shipped one), or when the plugin's C library ends the process (abort, an invalid parameter): one line in the loader's
// log, a small dump beside it, then the process ends. Never a window: the library's own _wassert opens a task-modal
// Abort / Retry / Ignore box here (ucrt\startup\assert.cpp: a DLL that links it statically never gets an application
// type, so the default is the box, whatever the exe is), which behind a fullscreen game looks like a freeze. The form is
// the DLAA helper's (dlaa_helper/main.cpp StopOnCrtEnd, ClaimDump, WriteDump), with two parts of the plugin's own: the
// check's text comes straight from _wassert (below), and the dump is not MiniDumpWriteDump's (Stop).
// The plugin links its C library statically (/MT), so everything set here is this DLL's alone: the abort handler and the
// invalid parameter handler are variables inside this image. The game's, the loader's and the add-on's libraries keep
// theirs, nothing of it outlives the DLL (the plugin pins itself) and nothing is taken back at an unload. No exception
// filter is set: a crash of the game's goes to the loader's and the add-on's reports as before (device_loss.hpp
// OnUnhandled), and a failed check, no exception, reaches neither.
// main.cpp alone includes this file: _wassert is one definition for the DLL.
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
// The process ends by then, whatever the log or the disk does (a write of the loader's log has stood for 30 s).
inline constexpr DWORD END_AFTER_MS = 5000;
// The loader's log line returns before the line is on the disk: a thread of the loader's own writes it (loader 1.3.28's
// source), and TerminateProcess takes what still waits. Its own ends give that writer 500 ms too.
inline constexpr DWORD LOG_WRITE_MS = 500;

static std::atomic<decltype(LoaderApi::log)> loader_log = nullptr;  // null until Install

// The dump's working memory: one block from Windows at the failure, no byte of it in the DLL's image.
struct DumpMemory {
  std::array<wchar_t, 1024> path;
  CONTEXT registers;  // a stopped thread's
  std::array<uint8_t, OTHER_STACK_BYTES> stack;
  std::array<MINIDUMP_THREAD, 1024> threads;
  std::array<MINIDUMP_MEMORY_DESCRIPTOR, 1024> stacks;
  std::array<HMODULE, 1024> handles;
  std::array<MINIDUMP_MODULE, 1024> modules;
};

// The end, on any thread, whatever that thread holds: `what`'s line, the dump and its line, then TerminateProcess
// with `exit_code`. ExitProcess would run every DLL's detach over threads it has just killed. One thread writes; a
// second one that fails meanwhile waits here for that end.
[[noreturn]] static void Stop(ExitCode exit_code, const char* what) {
  static std::atomic<bool> stopping = false;
  if (stopping.exchange(true)) {
    Sleep(INFINITE);
  }
  // Before anything that can block: the process ends in time even where the log or the disk never answers. (The one
  // case it does not cover: a new thread starts only once the Windows loader's lock is free.)
  DWORD ender = 0;
  CreateThread(
      nullptr, 0,
      [](void* code) -> DWORD {
        Sleep(END_AFTER_MS);
        TerminateProcess(GetCurrentProcess(), static_cast<UINT>(reinterpret_cast<uintptr_t>(code)));
        return 0;
      },
      reinterpret_cast<void*>(uintptr_t{exit_code}), 0, &ender);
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
  // the modules, and the line as the dump's comment, which a debugger prints as it opens the file. Its size; 0: none
  // was written. Written by hand like the add-on's stall dump (device_loss.hpp LogStall, whose code is built around the
  // add-on's log and heap, so this is the plugin's own small one): MiniDumpWriteDump stops every other thread of its own
  // process and then allocates, and with one of them stopped inside the heap it never returns (measured with 16
  // allocating threads: 3 of 140 processes hung). Microsoft's page on it asks for another process for the same reason.
  // Here one thread at a time is stopped, with system calls only until it runs again; the ender is not stopped.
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
    if (const auto get_version = reinterpret_cast<LONG(WINAPI*)(RTL_OSVERSIONINFOW*)>(
            GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"));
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

    // A thread's registers and stack, from the stack pointer to its committed end or `limit`. `stopped`: another
    // thread, held stopped until its stack is copied; this thread's own goes to the file as it is.
    ULONG32 thread_count = 0;
    size_t stack_total = 0;
    const auto append_thread = [&](DWORD id, HANDLE stopped, size_t limit) {
      CONTEXT* const registers = &memory->registers;
      SIZE_T stack_size = 0;
      if (stopped == nullptr) {
        *registers = failed;
      } else {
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
      memory->stacks[thread_count] = stack;
      memory->threads[thread_count] = {
          .ThreadId = id,
          .Teb = (stopped == nullptr ? reinterpret_cast<uintptr_t>(NtCurrentTeb()) : 0),
          .Stack = stack,
          .ThreadContext = {.DataSize = sizeof(CONTEXT), .Rva = append(registers, sizeof(CONTEXT))}};
      stack_total += stack_size;
      ++thread_count;
    };
    const DWORD failed_thread = GetCurrentThreadId();
    append_thread(failed_thread, nullptr, FAILED_STACK_BYTES);
    MINIDUMP_EXCEPTION_STREAM exception = {.ThreadId = failed_thread, .ThreadContext = memory->threads[0].ThreadContext};
    exception.ExceptionRecord.ExceptionCode = exit_code;
    exception.ExceptionRecord.ExceptionAddress = failed.Rip;
    directory[3] = append_stream(ExceptionStream, &exception, sizeof(exception));
    if (const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0); snapshot != INVALID_HANDLE_VALUE) {
      THREADENTRY32 entry = {.dwSize = sizeof(entry)};
      for (BOOL more = Thread32First(snapshot, &entry); more != FALSE && thread_count < memory->threads.size();
           more = Thread32Next(snapshot, &entry)) {
        if (entry.th32OwnerProcessID != ids.ProcessId || entry.th32ThreadID == failed_thread
            || entry.th32ThreadID == ender) {
          continue;
        }
        const HANDLE other = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, entry.th32ThreadID);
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
    directory[5] = append_list(MemoryListStream, thread_count, memory->stacks.data(), sizeof(MINIDUMP_MEMORY_DESCRIPTOR));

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
        MINIDUMP_MODULE module = {.BaseOfImage = reinterpret_cast<uintptr_t>(info.lpBaseOfDll),
                                  .SizeOfImage = info.SizeOfImage,
                                  .ModuleNameRva = append(&name_bytes, sizeof(name_bytes))};
        append(memory->path.data(), name_bytes);
        append(L"", sizeof(wchar_t));
        // What a debugger matches the file on disk by.
        IMAGE_DOS_HEADER dos = {};
        IMAGE_NT_HEADERS headers = {};
        if (ReadProcessMemory(process, handle, &dos, sizeof(dos), nullptr) != FALSE
            && ReadProcessMemory(process, reinterpret_cast<const uint8_t*>(handle) + dos.e_lfanew, &headers,
                                 sizeof(headers), nullptr)
                   != FALSE) {
          module.TimeDateStamp = headers.FileHeader.TimeDateStamp;
          module.CheckSum = headers.OptionalHeader.CheckSum;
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

// Once, at the plugin's init. A failed check needs no handler (_wassert, below); it only gets its log here. No pure call
// handler: the DLL has no abstract class, and without one a pure call ends in abort.
static void Install(const LoaderApi& loader) {
  loader_log.store(loader.log, std::memory_order_release);
  std::signal(SIGABRT, [](int) { Stop(EXIT_ABORT, "the plugin's code called abort"); });
  _set_invalid_parameter_handler([](const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, uintptr_t) {
    Stop(EXIT_INVALID_PARAMETER, "the plugin's code gave its C library an invalid parameter");
  });
}

}  // namespace twattila::attila64_plugin::failed_check

// What a failed assert calls, in place of the C library's (the linker takes this definition and leaves the library's
// assert.obj, the one part of it that opens a window, out of the DLL). From the DLL's first instruction on, so a check
// that fails before the init opens no window either. The helper's way (_set_error_mode, stderr into its log) does not
// carry over: the plugin has no log file of its own, a windowed game has no stderr, and two threads' texts would meet
// there. Not inlined: a check's function keeps its own code and stack, a call on the failed side as before.
extern "C" __declspec(noinline) void __cdecl _wassert(const wchar_t* expression, const wchar_t* file, unsigned int line) {
  const wchar_t* name = file;
  for (const wchar_t* letter = file; *letter != L'\0'; ++letter) {
    if (*letter == L'\\' || *letter == L'/') {
      name = letter + 1;
    }
  }
  std::array<char, 384> what = {};
  std::snprintf(what.data(), what.size(), "check failed: %ls, %ls line %u", expression, name, line);
  using namespace twattila::attila64_plugin::failed_check;
  Stop(EXIT_FAILED_CHECK, what.data());
}
