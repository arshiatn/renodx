// The helper's line about NVIDIA's driver settings for the game (dlaa_helper/driver_profile.hpp, R-3196): the seven NVAPI
// functions it calls are this file's own, so nothing here asks the driver, and a call to an eighth (Set, Save) does not link.
// The fake knows two exes with different settings, the game's and the helper's (this test's own path).
#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "src/games/twattila/dlaa_helper/driver_profile.hpp"

namespace {

using Settings = std::map<NvU32, NvU32>;

struct Driver {
  NvAPI_Status initialize = NVAPI_OK;
  NvAPI_Status create = NVAPI_OK;
  NvAPI_Status load = NVAPI_OK;
  NvAPI_Status find = NVAPI_EXECUTABLE_NOT_FOUND;  // for an exe that `profiles` does not hold
  NvAPI_Status global = NVAPI_OK;
  std::map<std::wstring, Settings> profiles;
  Settings global_settings;
  int calls = 0;
  int open_sessions = 0;
  bool loaded = false;
  bool misused = false;  // a call without a session, before the load, or with a wrong structure version
};

Driver driver;
int failures = 0;
int session_object = 0;

const std::wstring GAME = L"D:\\Games\\Total War Attila\\attila64.exe";

std::wstring OwnPath() {
  std::array<wchar_t, 2048> path = {};
  return {path.data(), GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()))};
}

void CheckSession(NvDRSSessionHandle session, bool needs_load) {
  ++driver.calls;
  driver.misused |= (reinterpret_cast<int*>(session) != &session_object || driver.open_sessions != 1 || (needs_load && !driver.loaded));
}

void Check(const char* name, const Driver& state, const std::wstring& path, const std::string& expected) {
  driver = state;
  const std::string line = twattila::dlaa_helper::DriverProfileLine(path);
  const bool good = (line == expected && driver.open_sessions == 0 && !driver.misused);
  std::printf("%s %s\n", (good ? "ok  " : "FAIL"), name);
  if (good) return;
  ++failures;
  std::printf("     line     '%s'\n     expected '%s'\n     sessions left open %d, misused %d\n", line.c_str(), expected.c_str(),
              driver.open_sessions, (driver.misused ? 1 : 0));
}

std::string Line(std::string_view profile, std::string_view threaded, int power, int limit) {
  return std::format(
      "[TW DLAA helper] NVIDIA's driver settings for the game ({}): Threaded optimization {}, power management mode {}, frame rate limit {}.",
      profile, threaded, power, limit);
}

}  // namespace

NVAPI_INTERFACE NvAPI_Initialize() {
  ++driver.calls;
  return driver.initialize;
}

NVAPI_INTERFACE NvAPI_DRS_CreateSession(NvDRSSessionHandle* session) {
  ++driver.calls;
  if (driver.create != NVAPI_OK) return driver.create;
  ++driver.open_sessions;
  *session = reinterpret_cast<NvDRSSessionHandle>(&session_object);
  return NVAPI_OK;
}

NVAPI_INTERFACE NvAPI_DRS_DestroySession(NvDRSSessionHandle session) {
  CheckSession(session, false);
  --driver.open_sessions;
  return NVAPI_OK;
}

NVAPI_INTERFACE NvAPI_DRS_LoadSettings(NvDRSSessionHandle session) {
  CheckSession(session, false);
  driver.loaded = (driver.load == NVAPI_OK);
  return driver.load;
}

NVAPI_INTERFACE NvAPI_DRS_FindApplicationByName(NvDRSSessionHandle session, NvAPI_UnicodeString name, NvDRSProfileHandle* profile,
                                                NVDRS_APPLICATION* application) {
  CheckSession(session, true);
  driver.misused |= (application->version != NVDRS_APPLICATION_VER);
  const auto found = driver.profiles.find(reinterpret_cast<const wchar_t*>(name));
  if (found == driver.profiles.end()) return driver.find;
  *profile = reinterpret_cast<NvDRSProfileHandle>(&found->second);
  return NVAPI_OK;
}

NVAPI_INTERFACE NvAPI_DRS_GetCurrentGlobalProfile(NvDRSSessionHandle session, NvDRSProfileHandle* profile) {
  CheckSession(session, true);
  if (driver.global != NVAPI_OK) return driver.global;
  *profile = reinterpret_cast<NvDRSProfileHandle>(&driver.global_settings);
  return NVAPI_OK;
}

NVAPI_INTERFACE NvAPI_DRS_GetSetting(NvDRSSessionHandle session, NvDRSProfileHandle profile, NvU32 id, NVDRS_SETTING* setting) {
  CheckSession(session, true);
  driver.misused |= (setting->version != NVDRS_SETTING_VER);
  const auto& settings = *reinterpret_cast<const Settings*>(profile);
  const auto found = settings.find(id);
  if (found == settings.end()) return NVAPI_SETTING_NOT_FOUND;
  setting->u32CurrentValue = found->second;
  return NVAPI_OK;
}

int main() {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  constexpr const char* OWN = "its own profile";
  constexpr const char* GLOBAL = "no profile of its own, the global one";
  const Settings off = {{OGL_THREAD_CONTROL_ID, OGL_THREAD_CONTROL_DISABLE}, {PREFERRED_PSTATE_ID, PREFERRED_PSTATE_PREFER_MAX}, {FRL_FPS_ID, 117}};
  const Settings on = {{OGL_THREAD_CONTROL_ID, OGL_THREAD_CONTROL_ENABLE}, {PREFERRED_PSTATE_ID, PREFERRED_PSTATE_ADAPTIVE}, {FRL_FPS_ID, 60}};
  // Every case knows the helper's exe too, with settings that no expected line holds.
  const std::pair<const std::wstring, Settings> helper = {OwnPath(), {{OGL_THREAD_CONTROL_ID, OGL_THREAD_CONTROL_ENABLE}, {PREFERRED_PSTATE_ID, 3}, {FRL_FPS_ID, 33}}};

  Check("own profile, Off", {.profiles = {{GAME, off}, helper}, .global_settings = on}, GAME, Line(OWN, "Off", 1, 117));
  Check("own profile, On", {.profiles = {{GAME, on}, helper}, .global_settings = off}, GAME, Line(OWN, "On", 0, 60));
  Check("own profile, held nowhere = the driver's defaults", {.profiles = {{GAME, {}}, helper}, .global_settings = off}, GAME, Line(OWN, "Auto", 5, 0));
  Check("no profile, the global one Off", {.profiles = {helper}, .global_settings = off}, GAME, Line(GLOBAL, "Off", 1, 117));
  Check("no profile, held nowhere = the driver's defaults", {.profiles = {helper}}, GAME, Line(GLOBAL, "Auto", 5, 0));

  Check("NVAPI does not start: no line", {.initialize = NVAPI_LIBRARY_NOT_FOUND, .profiles = {{GAME, off}, helper}}, GAME, "");
  Check("no session: no line", {.create = NVAPI_ERROR, .profiles = {{GAME, off}, helper}}, GAME, "");
  Check("the load fails: no line, the session ended", {.load = NVAPI_ERROR, .profiles = {{GAME, off}, helper}}, GAME, "");
  Check("the search fails otherwise: no line", {.find = NVAPI_ERROR, .profiles = {helper}, .global_settings = off}, GAME, "");
  Check("no global profile: no line", {.global = NVAPI_ERROR, .profiles = {helper}}, GAME, "");

  for (const auto& [name, path] : {std::pair{"no path: no line, NVAPI not called", std::wstring()},
                                   std::pair{"a path past NVAPI's room: no line, NVAPI not called", std::wstring(NVAPI_UNICODE_STRING_MAX, L'x')}}) {
    Check(name, {.profiles = {helper}, .global_settings = off}, path, "");
    if (driver.calls != 0) {
      ++failures;
      std::printf("FAIL %s: %d calls\n", name, driver.calls);
    }
  }
  std::printf("%s: %d failures\n", (failures == 0 ? "PASS" : "FAIL"), failures);
  return (failures == 0 ? 0 : 1);
}
