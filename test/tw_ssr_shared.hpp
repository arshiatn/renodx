/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * The SSR lab tests' shared helpers (tw_sssr_hits, tw_ssr_resolve): Must (a resource that cannot be made ends the
 * test) and RelativeInclude (shader includes relative to the file that includes them).
 */

#pragma once

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <utility>

#include <windows.h>
#include <d3dcompiler.h>

namespace tw_ssr_test {

// Exits the test when a resource cannot be made (nothing after it could run).
inline void Must(HRESULT result, const char* what) {
  if (SUCCEEDED(result)) return;
  std::printf("FAIL: %s (0x%08lX)\n", what, static_cast<unsigned long>(result));
  std::exit(1);
}

// Includes relative to the file that includes them (D3D_COMPILE_STANDARD_FILE_INCLUDE takes nested ones from the first
// file's folder: ffx_dnsr's own includes).
class RelativeInclude final : public ID3DInclude {
 public:
  // `files`: the text of includes by the name they are asked for by, in place of the files.
  explicit RelativeInclude(std::filesystem::path root, std::map<std::string, std::string> files = {}) : root_(std::move(root)), files_(std::move(files)) {}

  HRESULT __stdcall Open(D3D_INCLUDE_TYPE, LPCSTR name, LPCVOID parent, LPCVOID* data, UINT* bytes) noexcept override {
    const auto folder = folders_.find(parent);
    const std::filesystem::path path = ((folder != folders_.end()) ? folder->second : root_) / name;
    std::string* text = nullptr;
    if (const auto given = files_.find(name); given != files_.end()) {
      text = new std::string(given->second);
    } else {
      std::ifstream file(path, std::ios::binary);
      if (!file) return E_FAIL;
      text = new std::string(std::istreambuf_iterator<char>(file), {});
    }
    folders_[text->data()] = path.parent_path();
    *data = text->data();
    *bytes = static_cast<UINT>(text->size());
    texts_[text->data()] = text;
    return S_OK;
  }

  HRESULT __stdcall Close(LPCVOID data) noexcept override {
    delete texts_[data];
    texts_.erase(data);
    return S_OK;
  }

 private:
  std::filesystem::path root_;
  std::map<std::string, std::string> files_;
  std::map<LPCVOID, std::filesystem::path> folders_;
  std::map<LPCVOID, std::string*> texts_;
};

}  // namespace tw_ssr_test
