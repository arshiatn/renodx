/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * D3DCompile for the tests, which keeps what it compiled (tw_shader_cache.hpp's folder and rules): a D3D11 test compiles the same
 * shaders at every run and again for every planted fault, on one core, under its card ticket.
 * CompileKept takes D3DCompile's arguments. The key is SHA-256 of the preprocessed text (without its #line marks), entry, target, flags
 * and the bytes of the loaded d3dcompiler_47.dll. What isn't kept yet is compiled from that text, so each include is opened once, as by
 * D3DCompile; without D3DCOMPILE_DEBUG the code is the same. A failure is the compiler's own answer and is not kept.
 */

#pragma once

#include <d3dcompiler.h>

#include "./tw_shader_cache.hpp"

namespace tw_test {

inline HRESULT CompileKept(LPCVOID source, SIZE_T size, LPCSTR name, const D3D_SHADER_MACRO* macros, ID3DInclude* includes, LPCSTR entry, LPCSTR target, UINT flags, UINT effect_flags, ID3DBlob** code, ID3DBlob** errors) {
  using namespace shader_cache;
  const std::filesystem::path folder = Folder();
  ComPtr<ID3DBlob> text;
  if (folder.empty() || (flags & D3DCOMPILE_DEBUG) != 0u || FAILED(D3DPreprocess(source, size, name, macros, includes, &text, nullptr))) {
    return D3DCompile(source, size, name, macros, includes, entry, target, flags, effect_flags, code, errors);
  }
  static const Digest compiler = [] {
    std::array<wchar_t, MAX_PATH> path = {};
    GetModuleFileNameW(GetModuleHandleW(L"d3dcompiler_47.dll"), path.data(), static_cast<DWORD>(path.size()));
    return Sha256(ReadBytes(path.data()));
  }();
  std::string all(compiler.begin(), compiler.end());
  all += std::format("fxc {} {} {} {}\n", entry, target, flags, effect_flags);
  std::string_view rest(static_cast<const char*>(text->GetBufferPointer()), text->GetBufferSize());
  while (!rest.empty()) {
    const size_t end = (std::min)(rest.find('\n'), rest.size() - 1) + 1;
    if (!rest.starts_with("#line ")) all.append(rest.substr(0, end));
    rest.remove_prefix(end);
  }
  std::wstring file_name;
  for (const uint8_t byte : Sha256(all)) file_name += std::format(L"{:02x}", byte);
  const std::filesystem::path kept = folder / (file_name + L".kept");
  if (const std::string bytes = ReadBytes(kept); bytes.size() > sizeof(Digest)) {
    const std::string_view object = std::string_view(bytes).substr(sizeof(Digest));
    if (const Digest digest = Sha256(object); std::memcmp(digest.data(), bytes.data(), sizeof(digest)) == 0 && SUCCEEDED(D3DCreateBlob(object.size(), code))) {
      std::memcpy((*code)->GetBufferPointer(), object.data(), object.size());
      if (errors != nullptr) *errors = nullptr;
      Used(kept);
      ++counts.kept;
      return S_OK;
    }
  }
  ++counts.translated;
  const HRESULT done = D3DCompile(text->GetBufferPointer(), text->GetBufferSize(), name, nullptr, nullptr, entry, target, flags, effect_flags, code, errors);
  if (SUCCEEDED(done)) Write(kept, {static_cast<const char*>((*code)->GetBufferPointer()), (*code)->GetBufferSize()});
  return done;
}

}  // namespace tw_test
