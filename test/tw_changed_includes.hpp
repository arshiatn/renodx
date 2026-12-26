/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Planted faults in the files a shader includes, for the tests that compile the helper's own with dxc.
#pragma once

#include <dxcapi.h>
#include <windows.h>
#include <wrl/client.h>
#include <wrl/implements.h>

#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace tw_test {

// A planted fault: `from`, which stands once in an included file, and what stands there instead.
struct TextChange {
  std::string file;
  std::string from;
  std::string to;
};
class ChangedIncludes final : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IDxcIncludeHandler> {
 public:
  ChangedIncludes(IDxcUtils* utils, IDxcIncludeHandler* files, const std::vector<TextChange>& changes) : utils_(utils), files_(files), changes_(changes) {}

  HRESULT STDMETHODCALLTYPE LoadSource(LPCWSTR name, IDxcBlob** source) override {
    Microsoft::WRL::ComPtr<IDxcBlob> loaded;
    if (const HRESULT found = files_->LoadSource(name, &loaded); FAILED(found)) return found;
    const std::string file = std::filesystem::path(name).filename().string();
    std::string text(static_cast<const char*>(loaded->GetBufferPointer()), loaded->GetBufferSize());
    std::erase(text, '\r');
    bool changed = false;
    for (const TextChange& change : changes_) {
      if (change.file != file) continue;
      const size_t at = text.find(change.from);
      if (at == std::string::npos || text.find(change.from, at + 1) != std::string::npos) {
        std::printf("not once in %s: %s\n", file.c_str(), change.from.c_str());
        return E_FAIL;
      }
      text.replace(at, change.from.size(), change.to);
      changed = true;
    }
    if (!changed) return loaded.CopyTo(source);
    Microsoft::WRL::ComPtr<IDxcBlobEncoding> written;
    const HRESULT made = utils_->CreateBlob(text.data(), static_cast<UINT32>(text.size()), DXC_CP_UTF8, &written);
    return FAILED(made) ? made : written.CopyTo(IID_PPV_ARGS(source));
  }

 private:
  Microsoft::WRL::ComPtr<IDxcUtils> utils_;
  Microsoft::WRL::ComPtr<IDxcIncludeHandler> files_;
  std::vector<TextChange> changes_;
};

}  // namespace tw_test
