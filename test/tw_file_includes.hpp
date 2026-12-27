/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// D3DCompile on a shader of the tree with its includes. Its own handler looks for an included file's includes in the first file's
// folder; here they come from the folder of the file that names them, as fxc.exe finds them.
#pragma once

#include <windows.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace tw_test {

inline std::string TextOf(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file.good()) {
    std::printf("SETUP FAIL: no file %s\n", path.string().c_str());
    std::exit(2);
  }
  return {std::istreambuf_iterator<char>(file), {}};
}

class FileIncludes final : public ID3DInclude {
 public:
  explicit FileIncludes(std::filesystem::path folder) : folder_(std::move(folder)) {}
  HRESULT STDMETHODCALLTYPE Open(D3D_INCLUDE_TYPE /*type*/, const char* name, const void* parent, const void** data, UINT* size) noexcept override {
    const auto from = std::ranges::find_if(opened_, [&](const Opened& opened) { return opened.text->data() == parent; });
    const std::filesystem::path path = (from == opened_.end() ? folder_ : from->folder) / name;
    opened_.push_back({.text = std::make_unique<std::string>(TextOf(path)), .folder = path.parent_path()});
    *data = opened_.back().text->data();
    *size = static_cast<UINT>(opened_.back().text->size());
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE Close(const void* /*data*/) noexcept override { return S_OK; }

 private:
  struct Opened {
    std::unique_ptr<std::string> text;
    std::filesystem::path folder;
  };
  std::filesystem::path folder_;
  std::vector<Opened> opened_;
};

// Shader Model 5.0 with the build's defines. `before`: put in front of the file's text. A shader that does not compile ends the test.
inline Microsoft::WRL::ComPtr<ID3DBlob> CompileFile(const std::filesystem::path& path, const char* entry, const char* target, const std::string& before = {}) {
  constexpr D3D_SHADER_MACRO DEFINES[] = {{"__SHADER_TARGET_MAJOR", "5"}, {"__SHADER_TARGET_MINOR", "0"}, {"NDEBUG", "1"}, {}};
  const std::string text = before + TextOf(path);
  FileIncludes includes(path.parent_path());
  Microsoft::WRL::ComPtr<ID3DBlob> code;
  Microsoft::WRL::ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(text.data(), text.size(), path.string().c_str(), DEFINES, &includes, entry, target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors))) {
    std::printf("SETUP FAIL: %s did not compile: %s\n", path.string().c_str(), (errors ? static_cast<const char*>(errors->GetBufferPointer()) : ""));
    std::exit(2);
  }
  return code;
}

}  // namespace tw_test
