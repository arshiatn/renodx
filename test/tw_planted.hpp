/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A planted fault's text in place of the shipped shader's, while dxc reads its files.
#pragma once

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <span>
#include <string>
#include <vector>

#include <windows.h>
#include <dxcapi.h>
#include <wrl/client.h>

namespace tw_test {

struct Planted {
  std::string file;
  std::string from;
  std::string to;
};

// The files as dxc finds them (dxcompiler.dll is loaded), `changes` made in them, each once in its file.
class PlantedIncludes final : public IDxcIncludeHandler {
 public:
  explicit PlantedIncludes(std::span<const Planted> changes) : changes_(changes), applied_(changes.size()) {
    const auto create = reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(GetModuleHandleA("dxcompiler.dll"), "DxcCreateInstance"));
    if (FAILED(create(CLSID_DxcUtils, IID_PPV_ARGS(&utils_))) || FAILED(utils_->CreateDefaultIncludeHandler(&files_))) Fail("no include handler");
  }
  HRESULT STDMETHODCALLTYPE LoadSource(LPCWSTR name, IDxcBlob** source) override {
    if (const HRESULT loaded = files_->LoadSource(name, source); FAILED(loaded)) return loaded;
    const std::string path = std::filesystem::path(name).filename().string();
    for (size_t index = 0; index < changes_.size(); ++index) {
      const Planted& change = changes_[index];
      if (path != change.file) continue;
      std::string text(static_cast<const char*>((*source)->GetBufferPointer()), (*source)->GetBufferSize());
      std::erase(text, '\r');
      const size_t at = text.find(change.from);
      if (at == std::string::npos || text.find(change.from, at + 1) != std::string::npos) Fail("not once in " + change.file + ": " + change.from);
      text.replace(at, change.from.size(), change.to);
      Microsoft::WRL::ComPtr<IDxcBlobEncoding> changed;
      if (FAILED(utils_->CreateBlob(text.data(), static_cast<UINT32>(text.size()), DXC_CP_UTF8, &changed))) return E_FAIL;
      (*source)->Release();
      *source = changed.Detach();
      applied_[index] = true;
    }
    return S_OK;
  }
  [[nodiscard]] bool Applied(size_t index) const { return applied_[index]; }
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override {
    if (id != __uuidof(IDxcIncludeHandler) && id != __uuidof(IUnknown)) return E_NOINTERFACE;
    *object = this;
    return S_OK;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return 1; }  // on the stack of the build that uses it
  ULONG STDMETHODCALLTYPE Release() override { return 1; }

 private:
  [[noreturn]] static void Fail(const std::string& what) {
    std::printf("FAIL setup: %s\n", what.c_str());
    std::exit(1);
  }

  std::span<const Planted> changes_;
  std::vector<bool> applied_;
  Microsoft::WRL::ComPtr<IDxcUtils> utils_;
  Microsoft::WRL::ComPtr<IDxcIncludeHandler> files_;
};

}  // namespace tw_test
