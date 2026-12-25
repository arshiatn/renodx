/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * Ray tracing's Agility SDK (talesofarise_dlss/d3d12_device.hpp's CreateAgility) from folders with other names than plain ones: one with a letter
 * of the Western code page (u with dots) and one outside of it (a Chinese sign). Each makes its device, with the D3D12Core.dll of that folder. One
 * process a folder: a loaded D3D12Core answers for the next. CONTROL: a folder without D3D12Core.dll makes none.
 * Run by test/tw_tales_unit -Tests agility_folder -Extra <the Agility SDK's D3D12Core.dll>, in the folder of its exe.
 */

#include <array>
#include <cwchar>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>

#include <process.h>
#include <windows.h>

#include "../../talesofarise_dlss/d3d12_device.hpp"
#include "./warp.hpp"

namespace {

constexpr std::array<const wchar_t*, 4> FOLDERS = {L"plain", L"M\u00FCller", L"\u6E38", L"empty"};
constexpr std::array<const char*, 4> NAMES = {"a plain name", "a letter of the code page", "a sign outside of it", "control, no D3D12Core.dll"};
constexpr size_t EMPTY = 3;

std::filesystem::path FolderOf(size_t index) { return std::filesystem::current_path() / L"agility" / FOLDERS[index] / L"D3D12" / L""; }

}  // namespace

int wmain(int argc, wchar_t** argv) {
  try {
    if (argc == 3 && std::wstring_view(argv[1]) == L"--folder") {
      const size_t index = std::stoul(argv[2]);
      warp::ComPtr<ID3D11DeviceContext> context;
      const auto device11 = warp::Device(&context);
      talesofarise::d3d12_device::Device device;
      const std::string reason = talesofarise::d3d12_device::CreateAgility(device11.Get(), FolderOf(index), &device);
      const bool own = GetModuleHandleW((FolderOf(index) / L"D3D12Core.dll").c_str()) != nullptr;
      const bool passed = (index == EMPTY) ? (!reason.empty() && device.native == nullptr) : (reason.empty() && device.native != nullptr && own);
      std::cout << (passed ? "ok   " : "FAIL ") << NAMES[index] << ": " << (reason.empty() ? "a device" : reason) << (own ? ", this folder's D3D12Core" : ", not this folder's D3D12Core") << std::endl;
      return passed ? 0 : 1;
    }
    if (argc < 3) throw std::runtime_error("usage: agility_folder <src/games/talesofarise> <D3D12Core.dll>");
    int failures = 0;
    for (size_t index = 0; index < FOLDERS.size(); ++index) {
      std::filesystem::create_directories(FolderOf(index));
      if (index != EMPTY) {
        std::filesystem::copy_file(argv[2], FolderOf(index) / L"D3D12Core.dll", std::filesystem::copy_options::skip_existing);
      }
      failures += (_wspawnl(_P_WAIT, argv[0], L"agility_folder", L"--folder", std::to_wstring(index).c_str(), nullptr) == 0) ? 0 : 1;
    }
    std::cout << (failures == 0 ? "agility_folder: all passed" : "agility_folder: FAILED") << "\n";
    return failures;
  } catch (const std::exception& error) {
    std::cerr << "FAIL " << error.what() << "\n";
    return 1;
  }
}
