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
 * Ahead of the card one program may take the driver's compiler MOST_SECONDS and MOST_BYTES of memory (12-30: test forms of 3.4 MB kept it busy for
 * 20 minutes with 16 GB): past that it is given up by name (the list's file with .given_up), and the rest of the list goes on. Where that needs
 * its memory back the program ends with PIPELINES_AGAIN and is started once more. RENODX_TW_PIPELINES_AHEAD = a part of a list's line: these alone, without the two
 * limits, to measure them, or for a second go with the PC's memory free (tw_translate_ahead.ps1).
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
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <windows.h>
#include <d3d12.h>
#include <psapi.h>
#include <shellapi.h>
#include <wrl/client.h>

#include "../src/games/twattila/dlaa_helper/rt_ray_generation.hpp"
#include "./tw_end_if_asked.hpp"
#include "./tw_shader_cache.hpp"

#pragma comment(lib, "shell32.lib")

namespace tw_test {

inline constexpr int PIPELINES_EXIT = 79;   // tw_translate_ahead.ps1's
inline constexpr int PIPELINES_AGAIN = 80;  // tw_translate_ahead.ps1's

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
inline std::map<std::string, std::string> notes;  // a program's line: its shader's file in the store, its root signature in hexadecimal digits, RAYS or COMPUTE; what it was compiled from
inline constexpr std::string_view RAYS = "rays";
inline constexpr std::string_view COMPUTE = "compute";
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
  const size_t name_end = kept.find(' ');
  std::string line = kept.substr(0, name_end) + " ";
  for (const char byte : root) line += std::format("{:02x}", static_cast<uint8_t>(byte));
  notes.emplace(std::format("{} {}", line, rays ? RAYS : COMPUTE), kept.substr(name_end));
}

inline std::filesystem::path GivenUpPath() { return ListPath().concat(L".given_up"); }

inline std::vector<std::string> ReadLines(const std::filesystem::path& path) {
  std::vector<std::string> lines;
  std::ifstream file(path, std::ios::binary);
  for (std::string line; std::getline(file, line);) lines.push_back(line);
  return lines;
}

inline void WriteList() {
  std::ofstream file(ListPath(), std::ios::binary | std::ios::trunc);
  for (const auto& [line, from] : notes) file << line << from << '\n';
  DeleteFileW(GivenUpPath().c_str());
}

// Of a list's line: the shader's file in the store and what it was compiled from.
inline std::string NameOf(const std::string& line) {
  const size_t root = line.find(' ') + 1;
  return std::format("{} ({})", line.substr((std::min)(line.find(' ', root) + 1, line.size())), line.substr(0, 16));
}

// A line's program from the store, else by the driver and then kept; false: neither.
inline bool Make(ID3D12Device5* device, const std::string& line) {
  std::istringstream words(line);
  std::string kept;
  std::string digits;
  std::string kind;
  if (!(words >> kept >> digits)) return false;
  words >> kind;
  std::string root(digits.size() / 2, '\0');
  for (size_t index = 0; index < root.size(); ++index) {
    uint8_t byte = 0;
    std::from_chars(digits.data() + (2 * index), digits.data() + (2 * index) + 2, byte, 16);
    root[index] = static_cast<char>(byte);
  }
  const auto [shader, shader_size] = shader_cache::ReadKept(shader_cache::Folder() / kept);
  ComPtr<ID3D12RootSignature> signature;
  if (shader.empty() || FAILED(MakeRoot(device, root, &signature))) return false;
  if (kind == RAYS) {
    ComPtr<ID3D12StateObject> rays;  // MakeRays holds it
    std::array<uint8_t, D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES> identifier = {};
    return SUCCEEDED(MakeRays(device, signature.Get(), {shader.data(), shader_size}, identifier.data(), &rays));
  }
  ComPtr<ID3D12PipelineState> pipeline;  // MakePipeline holds it
  return SUCCEEDED(MakePipeline(device, {.pRootSignature = signature.Get(), .CS = {.pShaderBytecode = shader.data(), .BytecodeLength = shader_size}}, &pipeline));
}

// Ahead of the card: the programs of `lines` that the driver works on, and which of them it has had too long.
class Watch {
 public:
  // `lines`: with RENODX_TW_PIPELINES_AHEAD other than 1 only those with it stay.
  explicit Watch(std::vector<std::string>* lines) {
    std::array<wchar_t, 256> asked = {};
    const DWORD length = GetEnvironmentVariableW(L"RENODX_TW_PIPELINES_AHEAD", asked.data(), static_cast<DWORD>(asked.size()));
    const std::wstring_view part(asked.data(), length);
    limited_ = part == L"1";
    if (!limited_) std::erase_if(*lines, [&](const std::string& line) { return line.find(std::string(part.begin(), part.end())) == std::string::npos; });
  }

  static uint64_t Bytes() {
    PROCESS_MEMORY_COUNTERS memory = {.cb = sizeof(memory)};
    return (K32GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof(memory)) != 0) ? memory.PagefileUsage : 0;
  }
  // `lines`: how many are left to make.
  void Start(size_t lines) {
    lines_ = lines;
    std::thread([this] {
      for (;; Sleep(250)) Look();
    }).detach();
  }
  bool Limited() const { return limited_; }
  bool Full() const { return limited_ && Bytes() > MOST_BYTES; }

  void Begin(const std::string& line) {
    const std::lock_guard lock(mutex_);
    running_[line] = std::chrono::steady_clock::now();
  }
  void End(const std::string& line, bool made) {
    const std::lock_guard lock(mutex_);
    const auto begun = running_.find(line);
    if (begun == running_.end()) return;  // given up before
    ++ended_;
    failed_ += made ? 0 : 1;
    if (made && !limited_) {
      std::vector<std::string> left = ReadLines(GivenUpPath());
      std::erase(left, line);
      std::ofstream file(GivenUpPath(), std::ios::binary | std::ios::trunc);
      for (const std::string& each : left) file << each << '\n';
    }
    if (const double seconds = Seconds(begun->second); seconds > TOLD_SECONDS || !limited_) {
      std::printf("ahead: %.0f s, now %.1f GB: %s%s\n", seconds, static_cast<double>(Bytes()) / (1ull << 30), made ? "" : "NOT MADE ", NameOf(line).c_str());
    }
    running_.erase(begun);
  }

  // The last words; the threads that the driver holds end with the program.
  [[noreturn]] void Leave(int code) {
    if (code == PIPELINES_EXIT) {
      std::printf("ahead: %u programs for the driver, %u of them kept from before, in %.0f s, %u not made; %zu are ray generation programs\n", programs.load(), from_store.load(), in_driver.Seconds(), failed_, held_rays.size());
      for (const std::string& line : ReadLines(GivenUpPath())) std::printf("ahead: GIVEN UP, too much for the driver's compiler: %s\n", NameOf(line).c_str());
    }
    std::fflush(stdout);
    std::_Exit(code);
  }

 private:
  static constexpr double TOLD_SECONDS = 30.0;
  static constexpr double MOST_SECONDS = 180.0;
  static constexpr uint64_t MOST_BYTES = 3ull << 30;

  static double Seconds(std::chrono::steady_clock::time_point begun) { return std::chrono::duration<double>(std::chrono::steady_clock::now() - begun).count(); }

  void Look() {
    const std::lock_guard lock(mutex_);
    if (running_.empty()) {  // or between two programs: a start more is cheap, what is made is kept
      if (given_up_ != 0) Leave((ended_ + given_up_ >= lines_) ? PIPELINES_EXIT : PIPELINES_AGAIN);
      return;
    }
    if (!limited_) return;
    const auto oldest = std::ranges::min_element(running_, {}, [](const auto& program) { return program.second; });
    const bool too_much = Bytes() > MOST_BYTES * (std::min<size_t>)(running_.size(), 2);  // two share it: no third begins past MOST_BYTES
    if (!too_much && Seconds(oldest->second) < MOST_SECONDS) return;
    std::printf("ahead: given up after %.0f s, the driver holds %.1f GB for %zu: %s\n", Seconds(oldest->second), static_cast<double>(Bytes()) / (1ull << 30), running_.size(), NameOf(oldest->first).c_str());
    std::ofstream(GivenUpPath(), std::ios::binary | std::ios::app) << oldest->first << '\n';
    running_.erase(oldest);
    ++given_up_;
    if (too_much) Leave(PIPELINES_AGAIN);
  }

  std::mutex mutex_;
  std::map<std::string, std::chrono::steady_clock::time_point> running_;
  size_t lines_ = 0;
  size_t ended_ = 0;
  size_t given_up_ = 0;
  uint32_t failed_ = 0;
  bool limited_ = true;
};

// Behind the device's making: every program of the list, on as many threads as the PC has cores free, one more only while there is memory.
// Ahead of the card that is all: the program ends.
inline void MakeListed(ID3D12Device5* device) {
  constexpr unsigned MOST_THREADS = 16;
  constexpr uint64_t FREE_BYTES = 3ull << 30;  // left to the PC's other programs
  std::vector<std::string> lines = ReadLines(ListPath());
  Watch* const watch = MakesPipelinesAhead() ? new Watch(&lines) : nullptr;
  if (watch == nullptr || watch->Limited()) {
    const std::vector<std::string> given_up = ReadLines(GivenUpPath());
    std::erase_if(lines, [&](const std::string& line) { return std::ranges::find(given_up, line) != given_up.end(); });
  }
  if (lines.empty() && watch == nullptr) return;
  if (watch != nullptr) watch->Start(lines.size());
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
  InParallel(lines.size(), [&](size_t index) {
    EndIfAsked();
    if (watch != nullptr) SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    MEMORYSTATUSEX memory = {.dwLength = sizeof(memory)};
    while (running != 0 && ((GlobalMemoryStatusEx(&memory) != 0 && memory.ullAvailPhys < FREE_BYTES) || (watch != nullptr && watch->Full()))) Sleep(100);
    ++running;
    if (watch != nullptr) watch->Begin(lines[index]);
    const bool made = Make(device, lines[index]);
    if (watch != nullptr) watch->End(lines[index], made);
    --running;
  }, threads);
  made_ahead = programs;  // two shader files of the store can hold the same bytes
  seconds_ahead = in_driver.Seconds();
  if (watch != nullptr) watch->Leave(PIPELINES_EXIT);
}

}  // namespace pipelines_ahead

}  // namespace tw_test
