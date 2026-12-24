/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * A game shader compiled from this tree with one line of one file changed (a test's reference or planted fault).
 */

#pragma once

#include <windows.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>

namespace tw_test {

class ChangedInclude final : public ID3DInclude {
 public:
  ChangedInclude(const std::filesystem::path& shader, const std::filesystem::path& changed_file, const std::string& from, const std::string& to)
      : shader_folder(shader.parent_path()), changed_file(std::filesystem::canonical(changed_file)), from(from), to(to) {}

  // `parent`: the text of the including file (null: the shader itself), whose folder the name is relative to.
  HRESULT __stdcall Open(D3D_INCLUDE_TYPE /*type*/, LPCSTR name, LPCVOID parent, LPCVOID* data, UINT* bytes) override {
    const auto known = folders.find(parent);
    std::error_code error;
    const auto path = std::filesystem::canonical(((known == folders.end()) ? shader_folder : known->second) / name, error);
    if (error) return E_FAIL;
    std::ifstream file(path, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    if (path == changed_file) {
      for (size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size())) {
        text.replace(at, from.size(), to);
        ++changes;
      }
    }
    auto* copy = static_cast<char*>(std::malloc(text.size() + 1));
    if (copy == nullptr) return E_OUTOFMEMORY;
    std::memcpy(copy, text.c_str(), text.size() + 1);
    folders[copy] = path.parent_path();
    *data = copy;
    *bytes = static_cast<UINT>(text.size());
    return S_OK;
  }

  HRESULT __stdcall Close(LPCVOID data) override {
    folders.erase(data);
    std::free(const_cast<void*>(data));
    return S_OK;
  }

  int changes = 0;

 private:
  std::filesystem::path shader_folder;
  std::filesystem::path changed_file;
  std::string from;
  std::string to;
  std::map<LPCVOID, std::filesystem::path> folders;
};

// `shader` (ps_5_0, the build's flags) with `from`, which must stand once in its include `changed_file`, replaced by `to`.
inline Microsoft::WRL::ComPtr<ID3DBlob> CompileChanged(const std::filesystem::path& shader, const std::filesystem::path& changed_file,
                                                       const std::string& from, const std::string& to) {
  ChangedInclude include(shader, changed_file, from, to);
  const D3D_SHADER_MACRO defines[] = {{"__SHADER_TARGET_MAJOR", "5"}, {"__SHADER_TARGET_MINOR", "0"}, {"NDEBUG", "1"}, {nullptr, nullptr}};
  Microsoft::WRL::ComPtr<ID3DBlob> code;
  Microsoft::WRL::ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompileFromFile(shader.c_str(), defines, &include, "main", "ps_5_0",
                                D3DCOMPILE_ENABLE_BACKWARDS_COMPATIBILITY | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(),
                                errors.GetAddressOf()))
      || include.changes != 1) {
    std::printf("%s: %d changes, %s\n", shader.string().c_str(), include.changes,
                errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no message");
    std::exit(2);
  }
  return code;
}

}  // namespace tw_test
