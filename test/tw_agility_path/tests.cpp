// The Agility SDK found beside a game in a folder with any letters: the helper's own path argument and Tales of Arise's two
// texts (its writer, its test for the file), taken from the sources by run.ps1 (product_path.h), given to D3D12's device
// factory. No device, no graphics card. argv[1]: the SDK's D3D12Core.dll.
#include <Windows.h>

#include <array>
#include <cstdio>
#include <filesystem>
#include <string>
#include <system_error>
#include <utility>

#include <d3d12.h>
#include <wrl/client.h>

namespace talesofarise::rt_shadows {
static std::string agility_folder;
}  // namespace talesofarise::rt_shadows

#include "product_path.h"

int wmain(int argc, wchar_t** argv) {
  constexpr GUID SDK_CONFIGURATION = {0x7cda6aca, 0xa03e, 0x49c8, {0x94, 0x58, 0x03, 0x34, 0xd2, 0x0e, 0x07, 0xce}};
  constexpr UINT AGILITY_SDK_VERSION = 621;
  Microsoft::WRL::ComPtr<ID3D12SDKConfiguration1> configuration;
  if (argc < 2 || FAILED(D3D12GetInterface(SDK_CONFIGURATION, IID_PPV_ARGS(configuration.GetAddressOf())))) {
    std::puts("FAIL: no D3D12Core.dll named, or no ID3D12SDKConfiguration1");
    return 2;
  }
  int failed = 0;
  const auto judge = [&](const char* name, const char* whose, const auto& make) {
    HRESULT result = E_FAIL;
    const char* note = "";
    try {
      Microsoft::WRL::ComPtr<ID3D12DeviceFactory> factory;
      result = make(factory.GetAddressOf());
    } catch (const std::system_error&) {
      note = " (the path threw)";
    }
    failed += SUCCEEDED(result) ? 0 : 1;
    std::printf("%s %s, %s: 0x%08lX%s\n", SUCCEEDED(result) ? "ok  " : "FAIL", name, whose, static_cast<unsigned long>(result), note);
  };
  constexpr std::array FOLDERS = {std::pair{"plain", L"plain"}, std::pair{"Mueller", L"M\u00fcller"}, std::pair{"Cyrillic", L"\u0418\u0433\u0440\u044b"},
                                  std::pair{"Chinese", L"\u6e38\u620f"}};
  for (const auto& [name, folder_name] : FOLDERS) {
    const std::filesystem::path folder = std::filesystem::current_path() / L"p" / folder_name;
    const std::filesystem::path agility = folder / L"D3D12";
    std::error_code error;
    std::filesystem::create_directories(agility, error);
    std::filesystem::copy_file(argv[1], agility / L"D3D12Core.dll", std::filesystem::copy_options::skip_existing, error);
    judge(name, "the helper", [&](ID3D12DeviceFactory** factory) {
      return configuration->CreateDeviceFactory(AGILITY_SDK_VERSION, HELPER_PATH, IID_PPV_ARGS(factory));
    });
    judge(name, "Tales of Arise", [&](ID3D12DeviceFactory** factory) {
      const std::wstring module_path = (folder / L"game.addon64").wstring();
      TALES_WRITER
      using talesofarise::rt_shadows::agility_folder;
      if (!std::filesystem::exists(TALES_FILE)) return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
      return configuration->CreateDeviceFactory(AGILITY_SDK_VERSION, agility_folder.c_str(), IID_PPV_ARGS(factory));
    });
  }
  std::printf("%s: %d of %zu failed\n", (failed == 0 ? "PASS" : "FAIL"), failed, FOLDERS.size() * 2);
  return (failed == 0) ? 0 : 1;
}
