/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The real helper's log beside this exe (renodx-tw-dlaa64.log), and whose it is. A run that failed leaves its helper ending behind it, for
// seconds on a full PC. That one holds the log until it is gone: the next run's helper gets none, and the old lines would be counted as its own.
//   PutHelperLogAway  before the run's first helper starts: the last run's log moved away as the helper itself does it, so none is left to be
//                     read. False: it was still held after `limit_ms`, and the run must fail.
//   ReadHelperLog     as far as it is written, also while the helper runs; its lines end in \n alone. Empty: there is none.
//   IsHelperLogOf     whether `log` is of a helper that `game` started (main.cpp's first line). Asked before any of its lines is judged.

#pragma once

#include <windows.h>

#include <filesystem>
#include <format>
#include <string>
#include <string_view>

namespace tw_test {

inline std::filesystem::path HelperLogPath() {
  std::wstring path(MAX_PATH, L'\0');
  path.resize(GetModuleFileNameW(nullptr, path.data(), MAX_PATH));
  return std::filesystem::path(path).replace_filename(L"renodx-tw-dlaa64.log");
}

inline bool PutHelperLogAway(ULONGLONG limit_ms = 60000) {
  const std::filesystem::path path = HelperLogPath();
  const std::filesystem::path old_path = std::filesystem::path(path).replace_extension(L".old.log");
  for (const ULONGLONG until = GetTickCount64() + limit_ms;; Sleep(20)) {
    if (MoveFileExW(path.c_str(), old_path.c_str(), MOVEFILE_REPLACE_EXISTING) != FALSE || GetLastError() == ERROR_FILE_NOT_FOUND) return true;
    if (GetTickCount64() > until) return false;
  }
}

inline std::string ReadHelperLog() {
  std::string log;
  const HANDLE file = CreateFileW(HelperLogPath().c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) return log;
  LARGE_INTEGER size = {};
  DWORD got = 0;
  GetFileSizeEx(file, &size);
  log.resize(static_cast<size_t>(size.QuadPart));
  ::ReadFile(file, log.data(), static_cast<DWORD>(log.size()), &got, nullptr);
  log.resize(got);
  CloseHandle(file);
  std::erase(log, '\r');
  return log;
}

inline bool IsHelperLogOf(std::string_view log, DWORD game = GetCurrentProcessId()) {
  return log.find(std::format("Started (game {};", game)) != std::string_view::npos;
}

}  // namespace tw_test
