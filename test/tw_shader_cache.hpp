/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * dxcompiler.dll for the tests, which keeps what it translated: a test translates the same shaders at every run and again
 * for every planted fault, on one core, for most of its time.
 * CreateCompiler gives an IDxcCompiler3 in place of DxcCreateInstance's. Compile preprocesses the source first (a few
 * hundredths of a second, through the caller's own include handler, so a fault put in by the handler counts), and its key is
 * SHA-256 of that text (without the #line marks, which hold paths), the arguments (without the source's name and the include
 * folders: what they brought in is in the text) and the bytes of dxcompiler.dll and dxil.dll. So a changed shader, header,
 * define or compiler is another key, and a fault under an #ifdef translates the passes it reaches alone.
 * Only what succeeded is kept: object and reflection, in one file with its own SHA-256; anything else (-P, a fault, an
 * unreadable file) is the compiler's own answer. Safe from several threads and programs at once: a compiler a call, files
 * put in place by a rename.
 * RENODX_TW_SHADER_CACHE: the folder; "off": none kept. By default the folder "tests" of the lab builds' own shader store
 * (tools\tw's testbin\scratch\shader_cache), whose program keeps it below its limit; nothing is kept where that isn't there.
 */

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <windows.h>
#include <bcrypt.h>
#include <dxcapi.h>
#include <wrl/client.h>
#include <wrl/implements.h>

#pragma comment(lib, "bcrypt.lib")

namespace tw_test {

// work(index) for every index below `count`, on `threads` threads (0: half of the PC's).
template <typename Work>
void InParallel(size_t count, const Work& work, size_t threads = 0) {
  if (threads == 0) threads = (std::max)(std::thread::hardware_concurrency() / 2u, 1u);
  std::atomic_size_t next = 0;
  std::vector<std::jthread> running;
  for (size_t thread = 0; thread < (std::min)(threads, count); ++thread) {
    running.emplace_back([&] {
      for (size_t index = next++; index < count; index = next++) work(index);
    });
  }
}

namespace shader_cache {

using Microsoft::WRL::ComPtr;
using Digest = std::array<uint8_t, 32>;

inline Digest Sha256(std::string_view bytes) {
  Digest digest = {};
  BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, reinterpret_cast<PUCHAR>(const_cast<char*>(bytes.data())), static_cast<ULONG>(bytes.size()), digest.data(), static_cast<ULONG>(digest.size()));
  return digest;
}

inline std::wstring Hex(const Digest& digest) {
  std::wstring text;
  for (const uint8_t byte : digest) text += std::format(L"{:02x}", byte);
  return text;
}

inline std::string ReadBytes(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

inline std::filesystem::path Folder() {
  static const std::filesystem::path folder = [] {
    std::array<wchar_t, MAX_PATH> text = {};
    const DWORD length = GetEnvironmentVariableW(L"RENODX_TW_SHADER_CACHE", text.data(), static_cast<DWORD>(text.size()));
    std::error_code error;
    std::filesystem::path chosen;
    if (length != 0 && length < text.size()) {
      if (std::wstring_view(text.data()) == L"off") return chosen;
      chosen = text.data();
    } else {
      if (GetEnvironmentVariableW(L"USERPROFILE", text.data(), static_cast<DWORD>(text.size())) == 0) return chosen;
      const std::filesystem::path store = std::filesystem::path(text.data()) / L".claude\\projects\\D--Dev-renodx\\tools\\tw\\testbin\\scratch\\shader_cache";
      if (!std::filesystem::is_directory(store, error)) return chosen;
      chosen = store / L"tests";
    }
    std::filesystem::create_directories(chosen, error);
    return chosen;
  }();
  return folder;
}

// Read again today: the store's trim takes the longest unused first.
inline void Used(const std::filesystem::path& path) {
  std::error_code error;
  if (const auto now = std::filesystem::file_time_type::clock::now(); now - std::filesystem::last_write_time(path, error) > std::chrono::hours(24)) std::filesystem::last_write_time(path, now, error);
}

// `rest` behind its SHA-256, put in place by a rename.
inline void Write(const std::filesystem::path& path, std::string_view rest) {
  const Digest digest = Sha256(rest);
  std::filesystem::path written = path;
  written += std::format(L".{}_{}", GetCurrentProcessId(), GetCurrentThreadId());
  {
    std::ofstream file(written, std::ios::binary);
    file.write(reinterpret_cast<const char*>(digest.data()), digest.size()).write(rest.data(), static_cast<std::streamsize>(rest.size()));
    if (!file.flush()) return;
  }
  if (MoveFileExW(written.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) == 0) DeleteFileW(written.c_str());
}

// Where the store keeps a shader that this program asked for: by the shader's own SHA-256, the file's name.
inline std::mutex kept_names_mutex;
inline std::map<Digest, std::string> kept_names;

inline std::string KeptName(std::string_view object) {
  const std::lock_guard lock(kept_names_mutex);
  const auto found = kept_names.find(Sha256(object));
  return (found != kept_names.end()) ? found->second : std::string();
}

inline void Remember(std::string_view object, const std::filesystem::path& path) {
  const std::lock_guard lock(kept_names_mutex);
  kept_names[Sha256(object)] = path.filename().string();
}

// What Write put behind its SHA-256; empty: no file, or not whole.
inline std::string ReadWhole(const std::filesystem::path& path) {
  std::string bytes = ReadBytes(path);
  if (bytes.size() <= sizeof(Digest)) return {};
  if (const Digest digest = Sha256(std::string_view(bytes).substr(sizeof(Digest))); std::memcmp(digest.data(), bytes.data(), sizeof(digest)) != 0) return {};
  return bytes.erase(0, sizeof(Digest));
}

struct KeptShader {
  std::string bytes;  // the object, the reflection; empty: none
  uint64_t object_size = 0;
};

inline KeptShader ReadKept(const std::filesystem::path& path) {
  KeptShader kept = {.bytes = ReadWhole(path)};
  if (kept.bytes.size() <= sizeof(kept.object_size)) return {};
  std::memcpy(&kept.object_size, kept.bytes.data(), sizeof(kept.object_size));
  kept.bytes.erase(0, sizeof(kept.object_size));
  return (kept.object_size <= kept.bytes.size()) ? kept : KeptShader{};
}

struct Counts {
  std::atomic_uint32_t kept = 0;
  std::atomic_uint32_t translated = 0;
};
inline Counts counts;

class KeptResult final : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, Microsoft::WRL::ChainInterfaces<IDxcResult, IDxcOperationResult>> {
 public:
  ComPtr<IDxcBlobEncoding> object;
  ComPtr<IDxcBlobEncoding> reflection;
  ComPtr<IDxcBlobEncoding> no_errors;

  BOOL STDMETHODCALLTYPE HasOutput(DXC_OUT_KIND kind) override { return Output(kind) != nullptr; }
  HRESULT STDMETHODCALLTYPE GetOutput(DXC_OUT_KIND kind, REFIID iid, void** out, IDxcBlobWide** name) override {
    if (name != nullptr) *name = nullptr;
    *out = nullptr;
    IDxcBlobEncoding* const output = Output(kind);
    return (output != nullptr) ? output->QueryInterface(iid, out) : E_INVALIDARG;
  }
  UINT32 STDMETHODCALLTYPE GetNumOutputs() override { return static_cast<UINT32>(KINDS.size()); }
  DXC_OUT_KIND STDMETHODCALLTYPE GetOutputByIndex(UINT32 index) override { return (index < KINDS.size()) ? KINDS[index] : DXC_OUT_NONE; }
  DXC_OUT_KIND STDMETHODCALLTYPE PrimaryOutput() override { return DXC_OUT_OBJECT; }
  HRESULT STDMETHODCALLTYPE GetStatus(HRESULT* status) override {
    *status = S_OK;
    return S_OK;
  }
  HRESULT STDMETHODCALLTYPE GetResult(IDxcBlob** result) override { return object.CopyTo(result); }
  HRESULT STDMETHODCALLTYPE GetErrorBuffer(IDxcBlobEncoding** errors) override { return no_errors.CopyTo(errors); }

 private:
  static constexpr std::array KINDS = {DXC_OUT_OBJECT, DXC_OUT_REFLECTION, DXC_OUT_ERRORS};
  IDxcBlobEncoding* Output(DXC_OUT_KIND kind) const {
    if (kind == DXC_OUT_OBJECT) return object.Get();
    if (kind == DXC_OUT_REFLECTION) return reflection.Get();
    return (kind == DXC_OUT_ERRORS) ? no_errors.Get() : nullptr;
  }
};

class Compiler final : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IDxcCompiler3> {
 public:
  Compiler(DxcCreateInstanceProc create, Digest programs) : create_(create), programs_(programs) {}

  HRESULT STDMETHODCALLTYPE Compile(const DxcBuffer* source, LPCWSTR* given, UINT32 given_count, IDxcIncludeHandler* includes, REFIID iid, void** out) override {
    // RENODX_TW_SHADER_SALT, a word: every entry point under another name, so that no driver knows the shader yet (to measure a first run).
    std::vector<LPCWSTR> salted(given, given + given_count);
    std::array<wchar_t, 32> salt = {};
    std::wstring name;
    std::wstring define;
    if (GetEnvironmentVariableW(L"RENODX_TW_SHADER_SALT", salt.data(), static_cast<DWORD>(salt.size())) != 0) {
      const auto entry = std::ranges::find_if(salted, [](LPCWSTR argument) { return std::wstring_view(argument) == L"-E"; });
      if (salted.end() - entry > 1) {
        name = std::format(L"{}_{}", entry[1], salt.data());
        define = std::format(L"{}={}", entry[1], name);
        entry[1] = name.c_str();
        salted.insert(salted.end(), {L"-D", define.c_str()});
      }
    }
    LPCWSTR* const arguments = salted.data();
    const UINT32 count = static_cast<UINT32>(salted.size());
    ComPtr<IDxcCompiler3> compiler;
    if (const HRESULT made = create_(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler)); FAILED(made)) return made;
    std::vector<LPCWSTR> all(arguments, arguments + count);
    const std::filesystem::path folder = Folder();
    const bool plain = !folder.empty() && std::ranges::none_of(all, [](LPCWSTR argument) { return std::wstring_view(argument) == L"-P"; });
    std::filesystem::path kept;
    if (plain) {
      all.push_back(L"-P");
      ComPtr<IDxcResult> preprocessed;
      HRESULT status = E_FAIL;
      ComPtr<IDxcBlobUtf8> text;
      if (SUCCEEDED(compiler->Compile(source, all.data(), static_cast<UINT32>(all.size()), includes, IID_PPV_ARGS(&preprocessed))) && SUCCEEDED(preprocessed->GetStatus(&status))
          && SUCCEEDED(status) && SUCCEEDED(preprocessed->GetOutput(DXC_OUT_HLSL, IID_PPV_ARGS(&text), nullptr))) {
        kept = folder / Key({text->GetStringPointer(), text->GetStringLength()}, {arguments, count});
        if (const ComPtr<KeptResult> found = Load(kept); found != nullptr) {
          ++counts.kept;
          return found.CopyTo(iid, out);
        }
      }
    }
    ++counts.translated;
    ComPtr<IDxcResult> result;
    const HRESULT done = compiler->Compile(source, arguments, count, includes, IID_PPV_ARGS(&result));
    if (FAILED(done)) return done;
    if (!kept.empty()) Keep(kept, result.Get());
    return result.CopyTo(iid, out);
  }

  HRESULT STDMETHODCALLTYPE Disassemble(const DxcBuffer* object, REFIID iid, void** out) override {
    ComPtr<IDxcCompiler3> compiler;
    const HRESULT made = create_(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler));
    return FAILED(made) ? made : compiler->Disassemble(object, iid, out);
  }

 private:
  std::wstring Key(std::string_view text, std::pair<LPCWSTR*, UINT32> arguments) const {
    std::string all(programs_.begin(), programs_.end());
    all.reserve(text.size() + 1024);
    for (UINT32 index = 0; index < arguments.second; ++index) {
      const std::wstring_view argument = arguments.first[index];
      if (argument == L"-I") {
        ++index;
      } else if (index != 0 || argument.starts_with(L'-')) {  // else the source's name
        all.append(reinterpret_cast<const char*>(argument.data()), argument.size() * sizeof(wchar_t)).push_back('\n');
      }
    }
    while (!text.empty()) {
      const size_t end = (std::min)(text.find('\n'), text.size() - 1) + 1;
      if (!text.starts_with("#line ")) all.append(text.substr(0, end));
      text.remove_prefix(end);
    }
    return Hex(Sha256(all)) + L".kept";
  }

  ComPtr<KeptResult> Load(const std::filesystem::path& path) const {
    const auto [bytes, object_size] = ReadKept(path);
    if (bytes.empty()) return nullptr;
    ComPtr<IDxcUtils> utils;
    if (FAILED(create_(CLSID_DxcUtils, IID_PPV_ARGS(&utils)))) return nullptr;
    const ComPtr<KeptResult> result = Microsoft::WRL::Make<KeptResult>();
    const char* const object = bytes.data();
    if (FAILED(utils->CreateBlob(object, static_cast<UINT32>(object_size), DXC_CP_ACP, &result->object))
        || FAILED(utils->CreateBlob(object + object_size, static_cast<UINT32>(bytes.size() - object_size), DXC_CP_ACP, &result->reflection))
        || FAILED(utils->CreateBlob("", 1, DXC_CP_UTF8, &result->no_errors))) {
      return nullptr;
    }
    Used(path);
    Remember({object, object_size}, path);
    return result;
  }

  static void Keep(const std::filesystem::path& path, IDxcResult* result) {
    HRESULT status = E_FAIL;
    ComPtr<IDxcBlob> object;
    ComPtr<IDxcBlob> reflection;
    if (FAILED(result->GetStatus(&status)) || FAILED(status) || FAILED(result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr))
        || FAILED(result->GetOutput(DXC_OUT_REFLECTION, IID_PPV_ARGS(&reflection), nullptr)) || object == nullptr || reflection == nullptr) {
      return;
    }
    const uint64_t object_size = object->GetBufferSize();
    std::string rest(reinterpret_cast<const char*>(&object_size), sizeof(object_size));
    rest.append(static_cast<const char*>(object->GetBufferPointer()), object->GetBufferSize());
    rest.append(static_cast<const char*>(reflection->GetBufferPointer()), reflection->GetBufferSize());
    Write(path, rest);
    Remember({static_cast<const char*>(object->GetBufferPointer()), object->GetBufferSize()}, path);
  }

  DxcCreateInstanceProc create_;
  Digest programs_;  // of dxcompiler.dll and dxil.dll
};

}  // namespace shader_cache

// `dxc_folder`: where `create`'s dxcompiler.dll and its dxil.dll lie.
inline HRESULT CreateCompiler(DxcCreateInstanceProc create, const std::filesystem::path& dxc_folder, IDxcCompiler3** compiler) {
  const auto digest_of = [](const std::filesystem::path& folder) { return shader_cache::Sha256(shader_cache::ReadBytes(folder / "dxcompiler.dll") + shader_cache::ReadBytes(folder / "dxil.dll")); };
  static const std::filesystem::path first_folder = dxc_folder;  // a program's only one, for every compiler it asks for
  static const shader_cache::Digest first_digest = digest_of(first_folder);
  *compiler = Microsoft::WRL::Make<shader_cache::Compiler>(create, (dxc_folder == first_folder) ? first_digest : digest_of(dxc_folder)).Detach();
  return (*compiler != nullptr) ? S_OK : E_OUTOFMEMORY;
}

}  // namespace tw_test
