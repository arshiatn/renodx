/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <format>
#include <memory>
#include <string>

#if __has_include(<nvapi.h>)
#include <nvapi.h>

#include <NvApiDriverSettings.h>
#endif

namespace twattila::dlaa_helper {

// What NVIDIA's driver settings say for the exe at `path` (the game's), as one log line; empty: not read. Read only: nothing
// is set or saved. About 0.3 s, nearly all of it NvAPI_DRS_LoadSettings: not on a thread that answers requests.
// By the whole path NVAPI gives "the profile the driver will apply upon running the application"; an exe without a profile
// runs with the current global one [NV: nvapi.h R620, NvAPI_DRS_FindApplicationByName, NvAPI_DRS_GetCurrentGlobalProfile].
inline std::string DriverProfileLine(const std::wstring& path) {
#if __has_include(<nvapi.h>)
  if (path.empty() || path.size() >= NVAPI_UNICODE_STRING_MAX || NvAPI_Initialize() != NVAPI_OK) return {};
  NvDRSSessionHandle session = nullptr;
  if (NvAPI_DRS_CreateSession(&session) != NVAPI_OK) return {};
  std::string line;
  if (NvAPI_DRS_LoadSettings(session) == NVAPI_OK) {
    NvAPI_UnicodeString name = {};
    std::ranges::copy(path, name);
    auto application = std::make_unique<NVDRS_APPLICATION>();
    application->version = NVDRS_APPLICATION_VER;
    NvDRSProfileHandle profile = nullptr;
    const NvAPI_Status found = NvAPI_DRS_FindApplicationByName(session, name, &profile, application.get());
    if (found == NVAPI_OK || (found == NVAPI_EXECUTABLE_NOT_FOUND && NvAPI_DRS_GetCurrentGlobalProfile(session, &profile) == NVAPI_OK)) {
      auto setting = std::make_unique<NVDRS_SETTING>();
      // A setting that no profile holds is not found: the driver's default.
      const auto read = [&](NvU32 id, NvU32 driver_default) {
        *setting = {};
        setting->version = NVDRS_SETTING_VER;
        return NvAPI_DRS_GetSetting(session, profile, id, setting.get()) == NVAPI_OK ? setting->u32CurrentValue : driver_default;
      };
      const NvU32 threaded = read(OGL_THREAD_CONTROL_ID, OGL_THREAD_CONTROL_DEFAULT);
      const char* threaded_name = "Auto";
      if (threaded == OGL_THREAD_CONTROL_ENABLE) threaded_name = "On";
      if (threaded == OGL_THREAD_CONTROL_DISABLE) threaded_name = "Off";
      line = std::format(
          "[TW DLAA helper] NVIDIA's driver settings for the game ({}): Threaded optimization {}, power management mode {}, frame rate limit {}.",
          found == NVAPI_OK ? "its own profile" : "no profile of its own, the global one", threaded_name,
          read(PREFERRED_PSTATE_ID, PREFERRED_PSTATE_DEFAULT), read(FRL_FPS_ID, FRL_FPS_DEFAULT));
    }
  }
  NvAPI_DRS_DestroySession(session);
  return line;
#else
  return {};
#endif
}

}  // namespace twattila::dlaa_helper
