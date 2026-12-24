/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <format>
#include <span>
#include <string>
#include <utility>

// What the last helper was doing inside AMD's Ray Regeneration when it ended (R-2413; rrg_d3d12.hpp writes it): a small
// file beside the helper, mapped, so a plain store outlives the process and a dispatch costs no file work. A crash in AMD's
// code that takes the game along is known at the next start by it alone, and does not come back at every start [OURS: AMD
// names nothing for it, and nobody can run its code before a release]. Without D3D or AMD's headers: the add-on includes it
// too (RrgMarker::EndedOrdinarily, EndedInside).
namespace twattila::dlaa_helper {

// SCENE_LOST is a verdict alone: ray tracing's scene was lost with AMD's work in it.
enum class RrgStep : uint8_t { NONE, LOAD, QUERY, CONFIGURE, CREATE, FIRST_FRAMES, DISPATCH, DESTROY, SCENE_LOST };

inline constexpr std::array<const char*, 9> RRG_STEP_NAMES = {
    "nothing", "loading", "its query", "its configuration", "a start", "its first frames", "a frame", "an end", "a lost graphics card"};

struct RrgMarkerFile {
  uint32_t magic;
  std::array<uint8_t, 8> running;  // by RrgStep: the calls inside AMD's code now
  uint8_t verdict;                 // RrgStep
  uint8_t perhaps_kills;           // ends that may be a kill of the game, in a row (Open)
  uint16_t losses;                 // lost scenes with this driver and helper
  uint32_t verdict_code;
  uint32_t faulted;         // the last helper ended by a fault of its own (Faulted), not with its game
  uint64_t driver_version;  // the verdict's and the losses'
  uint64_t helper_version;
  uint64_t session;  // the game's run
  std::array<uint64_t, 2> reserved_end;
};
static_assert(sizeof(RrgMarkerFile) == 64);
static_assert(offsetof(RrgMarkerFile, driver_version) == 24);

class RrgMarker {
 public:
  static constexpr uint32_t MAGIC = 0x31475252;  // "RRG1"
  static constexpr const wchar_t* FILE_NAME = L"RayRegeneration.mark";

  RrgMarker() = default;
  RrgMarker(const RrgMarker&) = delete;
  RrgMarker& operator=(const RrgMarker&) = delete;
  ~RrgMarker() {
    RrgMarkerFile* mine = file_;
    open_.compare_exchange_strong(mine, nullptr);
    if (file_ != nullptr) UnmapViewOfFile(file_);
    if (handle_ != INVALID_HANDLE_VALUE) CloseHandle(handle_);
  }

  // Maps the file (made when missing; one that is no marker counts as empty) and judges what stands in it, before any AMD
  // call. `session`: the game's run, the same for each helper it starts. False: `error`, and AMD's code must not run.
  bool Open(const std::filesystem::path& path, uint64_t driver_version, uint64_t helper_version, uint64_t session, std::string* error) {
    handle_ = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS,
                          FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle_ == INVALID_HANDLE_VALUE) {
      *error = std::format("its marker file could not be made (error {})", GetLastError());
      return false;
    }
    LARGE_INTEGER size = {};
    if (GetFileSizeEx(handle_, &size) && size.QuadPart != sizeof(RrgMarkerFile)) SetEndOfFile(handle_);  // at 0: empty
    const HANDLE mapping = CreateFileMappingW(handle_, nullptr, PAGE_READWRITE, 0, sizeof(RrgMarkerFile), nullptr);
    if (mapping != nullptr) {
      file_ = static_cast<RrgMarkerFile*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(RrgMarkerFile)));
    }
    if (file_ == nullptr) *error = std::format("its marker file could not be mapped (error {})", GetLastError());
    if (mapping != nullptr) CloseHandle(mapping);
    if (file_ == nullptr) return false;
    if (file_->magic != MAGIC) *file_ = {.magic = MAGIC};
    RrgStep stopped_in = RrgStep::NONE;
    for (size_t step = file_->running.size(); step-- > 1;) {
      if (file_->running[step] != 0) stopped_in = static_cast<RrgStep>(step);
    }
    // Helper and game both gone: the helper dies with its game (dlaa_bridge.hpp's job), so a game that quits or is killed ends
    // it there too, and it takes two in a row [OURS OP-235: the two; counted in a row and cleared by a good start as Firefox
    // counts its own, nsAppStartup.cpp TrackStartupCrashBegin]. Loading too: its verdict is never forgiven. The price: a hang
    // that takes the game along is known the second time. A fault of the helper counts at once: the add-on starts no second
    // helper in that run of the game, so the next one always belongs to another.
    const bool faulted = std::exchange(file_->faulted, 0u) != 0;
    const bool perhaps_a_kill = stopped_in != RrgStep::NONE && !faulted && file_->session != session;
    file_->perhaps_kills = (perhaps_a_kill ? static_cast<uint8_t>(file_->perhaps_kills + 1) : uint8_t{0});
    if (stopped_in != RrgStep::NONE && (!perhaps_a_kill || file_->perhaps_kills >= 2)) {
      file_->verdict = static_cast<uint8_t>(stopped_in);
      file_->verdict_code = 0;
      file_->perhaps_kills = 0;
    }
    file_->running = {};
    // Another driver or helper may have the fault repaired: everything is asked again.
    if (file_->driver_version != driver_version || file_->helper_version != helper_version) {
      file_->verdict = 0;
      file_->verdict_code = 0;
      file_->losses = 0;
      file_->perhaps_kills = 0;
      file_->driver_version = driver_version;
      file_->helper_version = helper_version;
    }
    file_->session = session;
    open_ = file_;
    Flush();
    return true;
  }

  [[nodiscard]] bool Opened() const { return file_ != nullptr; }
  [[nodiscard]] RrgStep Verdict() const { return static_cast<RrgStep>(file_->verdict); }
  [[nodiscard]] uint32_t VerdictCode() const { return file_->verdict_code; }
  // AMD's DLLs must not even be loaded: that is where the last helper stopped.
  [[nodiscard]] bool LoadStopped() const { return Verdict() == RrgStep::LOAD || Verdict() == RrgStep::QUERY; }

  // Around each call into AMD's code, each step its own count (a start and a frame run side by side).
  void Raise(RrgStep step) { std::atomic_ref(file_->running[static_cast<size_t>(step)]).fetch_add(1); }
  void Lower(RrgStep step) { std::atomic_ref(file_->running[static_cast<size_t>(step)]).fetch_sub(1); }

  // The player moved the row away from AMD: tried again when it comes back, but where loading stopped the helper.
  void Forgive() {
    if (LoadStopped()) return;
    file_->verdict = 0;
    file_->verdict_code = 0;
  }

  // A lost scene with AMD's work in it. True: it counts against AMD for good (inside a context's first frames, or not the
  // first loss with this driver and helper). [OURS: one loss in a long battle says little, nearly every one has a frame of
  // AMD's in it.]
  bool Lost(bool first_frames, uint32_t code) {
    if (file_->losses != UINT16_MAX) ++file_->losses;
    if (!first_frames && file_->losses < 2) return false;
    file_->verdict = static_cast<uint8_t>(RrgStep::SCENE_LOST);
    file_->verdict_code = code;
    return true;
  }

  // The helper ends itself, the game gone, its graphics card alive: no call was stopped. Verdict and losses stay.
  void EndedHere() { file_->running = {}; }

  // This process ends by a fault (main.cpp's handlers, any thread; nothing allocated, no lock).
  static void Faulted() {
    if (RrgMarkerFile* const file = open_.load(); file != nullptr) file->faulted = 1;
  }

  // To the disk: a whole PC that stops loses a mapped page. Slow; not on a request thread.
  void Flush() const {
    FlushViewOfFile(file_, sizeof(RrgMarkerFile));
    FlushFileBuffers(handle_);
  }

  // The add-on's, after the helper it ends itself is gone (alive until then): no call was stopped. Verdict and losses stay.
  // For its unload (dlaa_bridge.hpp StopSession) alone, never after its watcher's end of a stuck helper: that one may be stuck
  // in AMD's code, and with the mark gone the stall is back at every start (EndedInside).
  static void EndedOrdinarily(const std::filesystem::path& path) {
    constexpr decltype(RrgMarkerFile::running) NONE_RUNS = {};
    Overwrite(path, offsetof(RrgMarkerFile, running), std::as_bytes(std::span(NONE_RUNS)));
  }

  // The add-on's watcher's, after a helper that is gone while the game runs on, with RT_DI_OK_RAY_REGENERATION_INSIDE set: no
  // kill of the game, so it counts at once, also where the helper could not say so itself (it hung, or its handlers did not run).
  static void EndedInside(const std::filesystem::path& path) {
    constexpr std::array<decltype(RrgMarkerFile::faulted), 1> FAULTED = {1};
    Overwrite(path, offsetof(RrgMarkerFile, faulted), std::as_bytes(std::span(FAULTED)));
  }

 private:
  // From another process than the helper's: `bytes` at `offset` of a marker that is there.
  static void Overwrite(const std::filesystem::path& path, size_t offset, std::span<const std::byte> bytes) {
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    RrgMarkerFile marker = {};
    DWORD done = 0;
    if (ReadFile(file, &marker, sizeof(marker), &done, nullptr) && done == sizeof(marker) && marker.magic == MAGIC) {
      OVERLAPPED at = {.Offset = static_cast<DWORD>(offset)};
      WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &done, &at);
    }
    CloseHandle(file);
  }

  HANDLE handle_ = INVALID_HANDLE_VALUE;
  RrgMarkerFile* file_ = nullptr;
  static inline std::atomic<RrgMarkerFile*> open_ = nullptr;  // this process's, for Faulted (null: no AMD card)
};

}  // namespace twattila::dlaa_helper
