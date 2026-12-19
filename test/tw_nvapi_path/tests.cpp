// twattila/nvapi.hpp takes NVIDIA's DLL from the system's folder alone (R-2339 N4): with a DLL of its name (fake_nvapi.cpp)
// beside the exe, as one beside the game would lie,
// 1. CONTROL: a plain LoadLibraryW takes the one beside the exe.
// 2. nvapi::Function takes nothing from it: the driver's function, or null without NVIDIA's driver.
// 3. The same where the one beside the exe is loaded already (the game or another mod took it).
// Each in a process of its own (the module asks once a process).
#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cwctype>
#include <string>
#include <string_view>

#include "src/games/twattila/nvapi.hpp"

constexpr const wchar_t* LIBRARY = (sizeof(void*) == 8 ? L"nvapi64.dll" : L"nvapi.dll");
constexpr uint32_t GET_ERROR_MESSAGE = 0x6C2D048C;  // NvAPI_GetErrorMessage (nvapi_interface.h): every driver has it

// The folder of the module `address` lies in, or of `module`, in lower case (empty: none).
static std::wstring Folder(HMODULE module) {
  std::array<wchar_t, MAX_PATH> path = {};
  if (module == nullptr || GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size())) == 0) return {};
  std::wstring folder(path.data());
  folder.resize(folder.find_last_of(L'\\'));
  std::ranges::transform(folder, folder.begin(), [](wchar_t letter) { return static_cast<wchar_t>(std::towlower(letter)); });
  return folder;
}
static std::wstring FolderOf(const void* address) {
  HMODULE module = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<const wchar_t*>(address), &module);
  return Folder(module);
}

static int Child(std::wstring_view mode) {
  const std::wstring own = Folder(GetModuleHandleW(nullptr));
  if (mode != L"beside") {
    if (const std::wstring loaded = Folder(LoadLibraryW(LIBRARY)); loaded != own) {
      std::printf("  FAIL: a plain LoadLibraryW took %ls's\n", loaded.c_str());
      return 1;
    }
    if (mode == L"control") return 0;
  }
  const void* function = twattila::nvapi::Function(GET_ERROR_MESSAGE);
  const std::wstring folder = (function != nullptr ? FolderOf(function) : L"");
  std::printf("  NVAPI's function from: %ls\n", (function != nullptr ? folder.c_str() : L"none (no NVIDIA driver)"));
  std::array<wchar_t, MAX_PATH> system = {};
  GetSystemDirectoryW(system.data(), static_cast<UINT>(system.size()));
  // Without the driver in the system's folder: null. With it: a module of the system's (the driver store's behind it too),
  // never the exe's folder.
  const bool driver = GetFileAttributesW((std::wstring(system.data()) + L"\\" + LIBRARY).c_str()) != INVALID_FILE_ATTRIBUTES;
  if ((function != nullptr) != driver || folder == own) {
    std::printf("  FAIL: %s\n", folder == own ? "the one beside the exe was asked" : "not the driver's");
    return 1;
  }
  return 0;
}

int wmain(int argc, wchar_t** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);  // a crash keeps every line printed before it (R-670)
  if (argc == 2) return Child(argv[1]);
  int failures = 0;
  for (const auto& [mode, name] : {std::pair{L"control", "1. the DLL beside the exe, by LoadLibraryW"}, std::pair{L"beside", "2. beside the exe"},
                                   std::pair{L"loaded", "3. beside the exe and loaded already"}}) {
    std::printf("%s\n", name);
    std::wstring line = std::wstring(L"\"") + argv[0] + L"\" " + mode;
    STARTUPINFOW startup = {.cb = sizeof(startup)};
    PROCESS_INFORMATION process = {};
    DWORD code = 1;
    if (CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &startup, &process) != 0) {
      WaitForSingleObject(process.hProcess, INFINITE);
      GetExitCodeProcess(process.hProcess, &code);
      CloseHandle(process.hThread);
      CloseHandle(process.hProcess);
    }
    std::printf("  %s\n", code == 0 ? "ok" : "FAIL");
    failures += (code == 0 ? 0 : 1);
  }
  std::printf("%s\n", failures == 0 ? "PASS" : "FAIL");
  return failures == 0 ? 0 : 1;
}
