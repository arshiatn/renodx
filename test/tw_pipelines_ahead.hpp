/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * A test's programs made by the graphics card's driver before the test holds the card: its compiler ran on one core, program after
 * program, for most of a run's seconds (tw_rt_gi: 87 %), with the card held and idle.
 * The walk on paper (tw_translate_ahead.hpp) notes every different program it is asked for: the root signature's bytes and the
 * shader's file in tw_shader_cache.hpp's store, one list beside the program for each set of arguments. With RENODX_TW_PIPELINES_AHEAD set
 * (tw_translate_ahead.ps1, behind the walks, no card ticket) the program makes them all on many threads and ends with PIPELINES_EXIT.
 * Nothing is sent to the card.
 * What the driver made is kept in the same store (ID3D12PipelineState::GetCachedBlob; D3D12 refuses it on another driver or card), named by
 * the shader's and the root signature's bytes. The driver's own store on the disk does not do: it goes by the program's file name, and two
 * programs of one name beside each other lose what the other kept (measured, 595.79).
 * The run on the card takes the list first too, on many threads: a program takes the driver 1 to 9 s, 0.02 s from the store. MakePipeline
 * holds each to the end, so a test that makes its passes anew for every planted fault pays once.
 * A ray generation program is a state object, of which D3D12 gives no bytes to keep. It is made ahead too, for the driver's own store (a
 * program's file with a name of its own, tw_rt_pt\run.ps1); the run on the card makes the list's anew on the same threads before its first
 * dispatch, and MakeRays holds each to the end.
 * To measure a first run: RENODX_TW_SHADER_CACHE = an empty folder, and the program's file under a name that it never had.
 * No list, an old list or a missing file: the driver makes it when the test asks, as before, never a wrong result.
 */

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <windows.h>
#include <d3d12.h>
#include <shellapi.h>
#include <wrl/client.h>

#include "../src/games/twattila/dlaa_helper/rt_ray_generation.hpp"
#include "./tw_end_if_asked.hpp"
#include "./tw_shader_cache.hpp"

#pragma comment(lib, "shell32.lib")

namespace tw_test {

inline constexpr int PIPELINES_EXIT = 79;  // tw_translate_ahead.ps1's

inline bool MakesPipelinesAhead() {
  static const bool ahead = GetEnvironmentVariableW(L"RENODX_TW_PIPELINES_AHEAD", nullptr, 0) != 0;
  return ahead;
}

// The seconds in which at least one thread was inside.
class WallClock {
 public:
  void Enter() {
    const std::lock_guard lock(mutex_);
    if (inside_++ == 0) begun_ = std::chrono::steady_clock::now();
  }
  void Leave() {
    const std::lock_guard lock(mutex_);
    if (--inside_ == 0) seconds_ += std::chrono::duration<double>(std::chrono::steady_clock::now() - begun_).count();
  }
  double Seconds() {
    const std::lock_guard lock(mutex_);
    return seconds_;
  }

 private:
  std::mutex mutex_;
  uint32_t inside_ = 0;
  std::chrono::steady_clock::time_point begun_;
  double seconds_ = 0.0;
};

inline WallClock in_driver;  // its compiler
inline WallClock waiting;    // for the card
inline const std::chrono::steady_clock::time_point PROGRAM_BEGUN = std::chrono::steady_clock::now();

inline void WaitForCard(ID3D12Fence* fence, uint64_t value) {
  waiting.Enter();
  fence->SetEventOnCompletion(value, nullptr);
  waiting.Leave();
}

namespace pipelines_ahead {

using Microsoft::WRL::ComPtr;

// The programs held, by their root signature and their shader's SHA-256. D3D12 gives the same object for a root signature's same bytes while
// one lives, but not to two threads that ask at once (measured: a few programs a run were made twice): MakeRoot asks one at a time and holds it.
struct Root {
  ComPtr<ID3D12RootSignature> root;
  std::string bytes;
};
inline std::mutex held_mutex;
inline auto& roots = *new std::map<ID3D12RootSignature*, Root>();  // no destructor behind the device's
inline auto& held = *new std::map<std::pair<ID3D12RootSignature*, shader_cache::Digest>, ComPtr<ID3D12PipelineState>>();
struct Rays {
  ComPtr<ID3D12StateObject> state;
  std::array<uint8_t, D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES> identifier = {};
};
inline auto& held_rays = *new std::map<std::pair<ID3D12RootSignature*, shader_cache::Digest>, Rays>();
inline std::atomic_uint32_t programs = 0;
inline std::atomic_uint32_t from_store = 0;  // of them

}  // namespace pipelines_ahead

inline HRESULT MakeRoot(ID3D12Device* device, std::string_view bytes, ID3D12RootSignature** root) {
  const std::lock_guard lock(pipelines_ahead::held_mutex);
  const HRESULT made = device->CreateRootSignature(0, bytes.data(), bytes.size(), IID_PPV_ARGS(root));
  if (SUCCEEDED(made)) pipelines_ahead::roots[*root] = {.root = *root, .bytes = std::string(bytes)};
  return made;
}

// CreateComputePipelineState, but one that was made before is given again: the one held, else (under a root signature of MakeRoot's) the store's.
inline HRESULT MakePipeline(ID3D12Device* device, const D3D12_COMPUTE_PIPELINE_STATE_DESC& asked, ID3D12PipelineState** pipeline) {
  const std::string shader(static_cast<const char*>(asked.CS.pShaderBytecode), asked.CS.BytecodeLength);
  const std::pair key(asked.pRootSignature, shader_cache::Sha256(shader));
  std::filesystem::path path;
  {
    const std::lock_guard lock(pipelines_ahead::held_mutex);
    if (const auto found = pipelines_ahead::held.find(key); found != pipelines_ahead::held.end()) return found->second.CopyTo(pipeline);
    const auto root = pipelines_ahead::roots.find(asked.pRootSignature);
    if (root != pipelines_ahead::roots.end() && !shader_cache::Folder().empty()) {
      path = shader_cache::Folder() / (shader_cache::Hex(shader_cache::Sha256(shader + root->second.bytes)) + L".program.kept");
    }
  }
  in_driver.Enter();
  const std::string program = path.empty() ? std::string() : shader_cache::ReadWhole(path);
  D3D12_COMPUTE_PIPELINE_STATE_DESC desc = asked;
  desc.CachedPSO = {.pCachedBlob = program.data(), .CachedBlobSizeInBytes = program.size()};
  HRESULT made = program.empty() ? E_FAIL : device->CreateComputePipelineState(&desc, IID_PPV_ARGS(pipeline));
  if (SUCCEEDED(made)) {
    shader_cache::Used(path);
    ++pipelines_ahead::from_store;
  } else {
    made = device->CreateComputePipelineState(&asked, IID_PPV_ARGS(pipeline));
    Microsoft::WRL::ComPtr<ID3DBlob> blob;
    if (SUCCEEDED(made) && !path.empty() && SUCCEEDED((*pipeline)->GetCachedBlob(&blob))) {
      shader_cache::Write(path, {static_cast<const char*>(blob->GetBufferPointer()), blob->GetBufferSize()});
    }
  }
  in_driver.Leave();
  if (FAILED(made)) return made;
  ++pipelines_ahead::programs;
  const std::lock_guard lock(pipelines_ahead::held_mutex);
  pipelines_ahead::held[key] = *pipeline;
  return made;
}

inline constexpr const wchar_t* RAY_GENERATION_NAME = L"RayGen";

// The helper's MakeRayGeneration, but one that was made before is given again. `record`: gets its identifier.
inline HRESULT MakeRays(ID3D12Device5* device, ID3D12RootSignature* root, std::string_view library, uint8_t* record, ID3D12StateObject** rays) {
  const std::pair key(root, shader_cache::Sha256(library));
  pipelines_ahead::Rays made;
  {
    const std::lock_guard lock(pipelines_ahead::held_mutex);
    if (const auto found = pipelines_ahead::held_rays.find(key); found != pipelines_ahead::held_rays.end()) made = found->second;
  }
  if (made.state == nullptr) {
    HRESULT result = E_FAIL;
    in_driver.Enter();
    made.state = twattila::dlaa_helper::MakeRayGeneration(device, root, {reinterpret_cast<const unsigned char*>(library.data()), library.size()}, RAY_GENERATION_NAME, made.identifier.data(), &result);
    in_driver.Leave();
    if (made.state == nullptr) return FAILED(result) ? result : E_FAIL;
    ++pipelines_ahead::programs;
    const std::lock_guard lock(pipelines_ahead::held_mutex);
    pipelines_ahead::held_rays[key] = made;
  }
  std::ranges::copy(made.identifier, record);
  return made.state.CopyTo(rays);
}

namespace pipelines_ahead {

inline std::mutex notes_mutex;
inline std::set<std::string> notes;  // a program's line: its shader's file in the store, its root signature in hexadecimal digits, RAYS for a ray generation program
inline constexpr std::string_view RAYS = " rays";
inline uint32_t not_noted = 0;
inline uint32_t made_ahead = 0;
inline double seconds_ahead = 0.0;

// This program's list for its arguments.
inline std::filesystem::path ListPath() {
  int count = 0;
  const LPWSTR* const words = CommandLineToArgvW(GetCommandLineW(), &count);
  std::wstring all;
  for (int index = 1; index < count; ++index) all += std::wstring(words[index]) + L'\n';
  LocalFree(const_cast<LPWSTR*>(words));
  std::wstring program(32768, L'\0');
  program.resize(GetModuleFileNameW(nullptr, program.data(), static_cast<DWORD>(program.size())));
  const shader_cache::Digest digest = shader_cache::Sha256({reinterpret_cast<const char*>(all.data()), all.size() * sizeof(wchar_t)});
  std::wstring name = L"_";
  for (size_t index = 0; index < 8; ++index) name += std::format(L"{:02x}", digest[index]);
  return std::filesystem::path(program).replace_extension().concat(name + L".pipelines");
}

// On paper: a program asked for, `shader` under the root signature `root`; `rays`: a ray generation program.
inline void Note(const D3D12_SHADER_BYTECODE& shader, std::string_view root, bool rays = false) {
  const std::string kept = shader_cache::KeptName({static_cast<const char*>(shader.pShaderBytecode), shader.BytecodeLength});
  const std::lock_guard lock(notes_mutex);
  if (kept.empty() || root.empty()) {
    ++not_noted;
    return;
  }
  std::string line = kept + " ";
  for (const char byte : root) line += std::format("{:02x}", static_cast<uint8_t>(byte));
  if (rays) line += RAYS;
  notes.insert(line);
}

inline void WriteList() {
  std::ofstream file(ListPath(), std::ios::binary | std::ios::trunc);
  for (const std::string& line : notes) file << line << '\n';
}

// A line's program from the store, else by the driver and then kept; false: neither.
inline bool Make(ID3D12Device5* device, const std::string& line) {
  std::istringstream words(line);
  std::string kept;
  std::string digits;
  if (!(words >> kept >> digits)) return false;
  std::string root(digits.size() / 2, '\0');
  for (size_t index = 0; index < root.size(); ++index) {
    uint8_t byte = 0;
    std::from_chars(digits.data() + (2 * index), digits.data() + (2 * index) + 2, byte, 16);
    root[index] = static_cast<char>(byte);
  }
  const auto [shader, shader_size] = shader_cache::ReadKept(shader_cache::Folder() / kept);
  ComPtr<ID3D12RootSignature> signature;
  if (shader.empty() || FAILED(MakeRoot(device, root, &signature))) return false;
  if (line.ends_with(RAYS)) {
    ComPtr<ID3D12StateObject> rays;  // MakeRays holds it
    std::array<uint8_t, D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES> identifier = {};
    return SUCCEEDED(MakeRays(device, signature.Get(), {shader.data(), shader_size}, identifier.data(), &rays));
  }
  ComPtr<ID3D12PipelineState> pipeline;  // MakePipeline holds it
  return SUCCEEDED(MakePipeline(device, {.pRootSignature = signature.Get(), .CS = {.pShaderBytecode = shader.data(), .BytecodeLength = shader_size}}, &pipeline));
}

// Behind the device's making: every program of the list, on as many threads as the PC has cores free, one more only while there is memory.
// Ahead of the card that is all: the program ends.
inline void MakeListed(ID3D12Device5* device) {
  constexpr unsigned MOST_THREADS = 16;
  constexpr uint64_t FREE_BYTES = 3ull << 30;  // left to the PC's other programs
  std::vector<std::string> lines;
  {
    std::ifstream file(ListPath(), std::ios::binary);
    for (std::string line; std::getline(file, line);) lines.push_back(line);
  }
  if (lines.empty() && !MakesPipelinesAhead()) return;
  const auto times = [] {
    std::array<ULARGE_INTEGER, 3> all = {};  // idle, kernel (idle in it), user
    std::array<FILETIME, 3> now = {};
    GetSystemTimes(&now[0], &now[1], &now[2]);
    for (size_t index = 0; index < all.size(); ++index) all[index] = {.u = {.LowPart = now[index].dwLowDateTime, .HighPart = now[index].dwHighDateTime}};
    return all;
  };
  const auto before = times();
  Sleep(300);
  const auto after = times();
  const double busy_and_idle = static_cast<double>((after[1].QuadPart - before[1].QuadPart) + (after[2].QuadPart - before[2].QuadPart));
  const double idle = static_cast<double>(after[0].QuadPart - before[0].QuadPart) / (std::max)(busy_and_idle, 1.0);
  const unsigned threads = std::clamp(static_cast<unsigned>(idle * std::thread::hardware_concurrency()), 4u, MOST_THREADS);
  std::atomic_uint32_t running = 0;
  std::atomic_uint32_t failed = 0;
  InParallel(lines.size(), [&](size_t index) {
    EndIfAsked();
    if (MakesPipelinesAhead()) SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    MEMORYSTATUSEX memory = {.dwLength = sizeof(memory)};
    while (running != 0 && GlobalMemoryStatusEx(&memory) != 0 && memory.ullAvailPhys < FREE_BYTES) Sleep(100);
    ++running;
    if (!Make(device, lines[index])) ++failed;
    --running;
  }, threads);
  made_ahead = programs;  // two shader files of the store can hold the same bytes
  seconds_ahead = in_driver.Seconds();
  if (!MakesPipelinesAhead()) return;
  std::printf("ahead: %u programs for the driver, %u of them kept from before, on %u threads in %.0f s, %u not made; %zu are ray generation programs\n", made_ahead, from_store.load(), threads, seconds_ahead, failed.load(), held_rays.size());
  std::fflush(stdout);
  std::_Exit(PIPELINES_EXIT);
}

}  // namespace pipelines_ahead

}  // namespace tw_test
