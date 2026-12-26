/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <d3d11.h>
#include <d3d11_1.h>
#include <dxgi.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "../../utils/directx.hpp"
#include "../../utils/log.hpp"
#include "./device_loss.hpp"
#include "./dlaa_bridge.hpp"
#include "./dxbc.hpp"
#include "./nvapi.hpp"

// The triangle's number behind the soldiers' draws from NVIDIA's fast geometry shader (R-2397): whether this PC's card may use it. A wrong one can
// crash the graphics driver, and NVIDIA's function answers "made" for one that does. So, from cheap to sure: NVIDIA's card, NVIDIA's support query, the
// mark on disk, the finished bytes read back (dxbc::IsFastGeometryShader), then every shader drawn once into a private target and compared with
// SV_PrimitiveID, and what the whole one hands on (colours, coordinates) with the draw without a geometry shader. Until all of them are right
// and where one is wrong or can't be had, for good (Gone), the pixel shader reads SV_PrimitiveID.
//
// The mark, renodx-soldier-numbers.txt beside the game's exe, keeps a crash from coming back at every start: the shaders being tried stand in it, on the
// disk, before the driver is given the first of them, and only a clean end, or 600 frames of soldiers, takes them out. A start that finds some there locks them.
// SoldierNumber=nvidia lifts a lock once; left in the file it lifts no second one.
// Its known fault, accepted: a foreign crash, a kill, or an end on another thread than the frame's in the first 600 soldier frames locks out a good card
// until the next driver (or the key). SV_PrimitiveID is right all the same and costs 2.7 x the draw.
//
// Every function belongs to the frame's thread, but Ask and NoteDeviceLoss (any thread).
namespace twattila::fast_geometry_shader {

using Microsoft::WRL::ComPtr;

// Which of NVIDIA's functions ships, the one place. ONE_VERTEX: NvAPI_D3D11_CreateFastGeometryShaderExplicit; THREE_VERTICES:
// NvAPI_D3D11_CreateFastGeometryShader (dxbc::IsFastGeometryShader has to know that form first: what it refuses is never drawn).
constexpr dxbc::FastGeometryForm FORM = dxbc::FastGeometryForm::ONE_VERTEX;
// One up with every change of FORM or of what dxbc::FastGeometryShader writes: an older form's mark does not lock a new one.
constexpr uint32_t FORM_NUMBER = 1;
constexpr std::string_view FUNCTION_NAME = (FORM == dxbc::FastGeometryForm::ONE_VERTEX ? "NvAPI_D3D11_CreateFastGeometryShaderExplicit" : "NvAPI_D3D11_CreateFastGeometryShader");
constexpr const wchar_t* MARK_FILE = L"renodx-soldier-numbers.txt";

// soldier_check_vs.vs_4_0.hlsl, soldier_check.ps_4_0.hlsl and soldier_check_parts.ps_4_0.hlsl, compiled (__soldier_check_vs, __soldier_check,
// __soldier_check_parts): the add-on's, set before the first Step.
struct Shaders {
  std::span<const uint8_t> check_vertex_shader;
  std::span<const uint8_t> check_pixel_shader;
  std::span<const uint8_t> check_parts_pixel_shader;
};
static Shaders shaders;
// ReShade.ini [Attila] SoldierNumber=nvidia: what the mark locks is tried again, once.
static bool lift_mark = false;
// Where NVIDIA's functions come from: a test counts the calls, or answers for them.
static void* (*nvapi_function)(uint32_t id) = &nvapi::Function;

namespace internal {

// ------------------------------------------------------------------------------------------------------------------------------------------ the mark

struct Card {
  uint32_t vendor = 0;
  uint32_t device = 0;
  std::string driver;
  bool operator==(const Card&) const = default;
};

// Shaders by their DXBC checksum's first half.
struct Record {
  std::vector<uint64_t> good;     // proven: 600 frames of soldiers
  std::vector<uint64_t> testing;  // being tried by the process that wrote it
  std::vector<uint64_t> bad;      // locked
  bool bad_all = false;
  bool lifted = false;  // SoldierNumber=nvidia has lifted a lock and still stands in the file: the next lock holds
};

struct Mark {
  std::shared_mutex mutex;
  Card card;
  Record record;
  uint64_t version = 0;          // of `record`: one up at each change that has to reach the disk
  bool wrote_testing = false;    // the file's `testing` is this process's own
  bool refusal_unsaved = false;  // `bad all` is not on the disk yet
  std::atomic_uint64_t saved_version = 0;
  std::atomic_bool unwritable = false;
  std::atomic_bool lost = false;  // a device was lost in this process
  std::shared_mutex file_mutex;   // one write at a time, always of the newest record; never taken with `mutex` held
  PTP_WORK worker = nullptr;      // the frame thread's: it writes and flushes, a flush on the frame thread would stutter
};

inline std::wstring MarkPath() {
  std::array<wchar_t, MAX_PATH> exe = {};
  GetModuleFileNameW(nullptr, exe.data(), MAX_PATH);
  const std::wstring path = exe.data();
  return path.substr(0, path.find_last_of(L'\\') + 1) + MARK_FILE;
}

// The newest record to the disk, flushed. Written beside the file and moved over it, so that no crash leaves half a mark.
inline void WriteMark(Mark* mark) {
  const std::unique_lock file_lock(mark->file_mutex);
  Card card;
  Record record;
  uint64_t version = 0;
  {
    const std::shared_lock lock(mark->mutex);
    if (mark->version == mark->saved_version.load() || (mark->lost.load() && !mark->record.bad_all)) return;
    card = mark->card;
    record = mark->record;
    version = mark->version;
  }
  std::string text = std::format(
      "RenoDX: the soldiers' triangle numbers by NVIDIA's fast geometry shader. Shaders under \"testing\" at a start were in use as the game ended without its clean end; they are locked then.\r\n"
      "Another card, driver or form lifts the lock, or SoldierNumber=nvidia under [Attila] in ReShade.ini (once, until a start without it). Deleting this file is safe.\r\n"
      "card {:04X} {:04X}\r\ndriver {}\r\nform {} {}\r\n",
      card.vendor, card.device, card.driver, FORM_NUMBER, FUNCTION_NAME);
  const auto add = [&](std::string_view state, const std::vector<uint64_t>& hashes, bool all) {
    text += state;
    if (all) {
      text += " all";
    }
    for (const uint64_t hash : hashes) {
      text += std::format(" {:016X}", hash);
    }
    text += "\r\n";
  };
  add("good", record.good, false);
  add("testing", record.testing, false);
  add("bad", record.bad, record.bad_all);
  text += record.lifted ? "lifted yes\r\nend\r\n" : "lifted no\r\nend\r\n";

  const std::wstring path = MarkPath();
  const std::wstring written_path = path + L".new";
  const HANDLE file = CreateFileW(written_path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  bool saved = false;
  if (file != INVALID_HANDLE_VALUE) {
    DWORD written = 0;
    saved = WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) != FALSE && written == text.size() && FlushFileBuffers(file) != FALSE;
    CloseHandle(file);
    if (saved) {
      // A virus scanner or an editor can hold either file for a moment.
      constexpr int ATTEMPTS = 20;
      saved = false;
      for (int attempt = 0; attempt < ATTEMPTS && !saved; ++attempt) {
        if (attempt != 0) {
          Sleep(10);
        }
        saved = MoveFileExW(written_path.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != FALSE;
      }
    }
  }
  if (!saved) {
    mark->unwritable = true;
    return;
  }
  const std::unique_lock lock(mark->mutex);
  mark->wrote_testing = !record.testing.empty();
  mark->refusal_unsaved = mark->refusal_unsaved && !record.bad_all;
  mark->saved_version = version;
}

// The record changed: the worker writes it. `mutex` not held.
inline void SaveSoon(Mark* mark) {
  if (mark->worker == nullptr) {
    mark->worker = CreateThreadpoolWork(
        [](PTP_CALLBACK_INSTANCE, void* context, PTP_WORK) {
          Mark* const worker_mark = static_cast<Mark*>(context);
          try {
            WriteMark(worker_mark);
          } catch (...) {  // no memory; nothing thrown may leave a thread pool's callback
            worker_mark->unwritable = true;
          }
        },
        mark, nullptr);
  }
  if (mark->worker == nullptr) {
    mark->unwritable = true;
    return;
  }
  SubmitThreadpoolWork(mark->worker);
}

// At a device's first steps: what the file says of this card. Empty: NVIDIA's form may be tried, without the shaders in `record.bad`. None: another program
// holds the file just now.
inline std::optional<std::string> BeginMark(Mark* mark, const Card& card, bool lift) {
  if (mark->lost.load()) return "a device was lost in this process";
  Record record;
  bool same_card = false;
  const HANDLE file = CreateFileW(MarkPath().c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  const DWORD error = (file == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS);
  if (error == ERROR_SHARING_VIOLATION) return std::nullopt;
  bool whole = error == ERROR_FILE_NOT_FOUND;
  if (file != INVALID_HANDLE_VALUE) {
    std::array<char, 1 << 16> bytes = {};
    DWORD size = 0;
    const bool read = ReadFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &size, nullptr) != FALSE && size < bytes.size();
    CloseHandle(file);
    std::string_view rest(bytes.data(), (read ? size : 0));
    std::vector<std::string_view> lines;
    for (size_t end = rest.find("\r\n"); end != std::string_view::npos; end = rest.find("\r\n")) {
      lines.push_back(rest.substr(0, end));
      rest.remove_prefix(end + 2);
    }
    const auto hashes = [](std::string_view line, std::string_view state, std::vector<uint64_t>* found) {
      if (!line.starts_with(state)) return false;
      for (line.remove_prefix(state.size()); !line.empty(); line.remove_prefix(17)) {
        uint64_t hash = 0;
        if (line.size() < 17 || line[0] != ' ') return false;
        const auto [end, unread] = std::from_chars(line.data() + 1, line.data() + 17, hash, 16);
        if (unread != std::errc() || end != line.data() + 17) return false;
        found->push_back(hash);
      }
      return true;
    };
    if (lines.size() == 10 && rest.empty() && lines[2].starts_with("card ") && lines[3].starts_with("driver ") && lines[4].starts_with("form ") && lines[8].starts_with("lifted ") && lines[9] == "end") {
      record.bad_all = lines[7] == "bad all";
      record.lifted = lines[8] == "lifted yes";
      whole = hashes(lines[5], "good", &record.good) && hashes(lines[6], "testing", &record.testing) && (record.bad_all || hashes(lines[7], "bad", &record.bad));
      same_card = lines[2] == std::format("card {:04X} {:04X}", card.vendor, card.device) && lines[3] == std::format("driver {}", card.driver)
                  && lines[4] == std::format("form {} {}", FORM_NUMBER, FUNCTION_NAME);
    }
  }
  bool changed = false;
  if (!whole) {
    if (!lift) return "renodx-soldier-numbers.txt beside the game's exe can't be read; SoldierNumber=nvidia under [Attila] in ReShade.ini starts it anew";
    record = {.lifted = true};
  } else if (!same_card) {
    record = {};
  } else if (lift && !record.lifted) {
    record = {.good = record.good, .lifted = record.bad_all || !record.bad.empty() || !record.testing.empty()};
  } else if (!lift && record.lifted) {
    record.lifted = false;  // the key is gone: it may lift the next lock
    changed = true;
  }
  // The last run ended while it tried these.
  record.bad_all = record.bad_all || (!record.testing.empty() && record.good.empty());
  record.bad.insert(record.bad.end(), record.testing.begin(), record.testing.end());
  record.testing.clear();
  const bool locked = record.bad_all;
  if (locked) {
    record.bad.clear();  // `bad all` stands alone in the file
  }
  const bool lifted = record.lifted;
  {
    const std::unique_lock lock(mark->mutex);
    mark->card = card;
    mark->record = std::move(record);
    mark->wrote_testing = false;
    mark->refusal_unsaved = false;
    mark->unwritable = false;
    mark->version += (changed ? 1 : 0);
  }
  if (changed) {
    SaveSoon(mark);
  }
  if (!locked) return std::string();
  constexpr std::string_view LOCKED = "renodx-soldier-numbers.txt beside the game's exe locks it: the game ended while it was tried on this driver, or its numbers were wrong; ";
  return std::string(LOCKED)
         + (lifted ? "SoldierNumber=nvidia under [Attila] in ReShade.ini has tried it again once: to try once more, take it out, start the game, and set it anew"
                   : "SoldierNumber=nvidia under [Attila] in ReShade.ini tries it again");
}

// `hashes` are about to be made, or drawn by soldiers, for the first time: they may be once `saved_version` has reached the answer.
inline uint64_t TryShaders(Mark* mark, std::span<const uint64_t> hashes) {
  uint64_t version = 0;
  {
    const std::unique_lock lock(mark->mutex);
    mark->record.testing.insert(mark->record.testing.end(), hashes.begin(), hashes.end());
    version = ++mark->version;
  }
  SaveSoon(mark);
  return version;
}

// `hashes` are no longer tried, their GPU work done and the device alive; `proven`: nor ever again.
inline void SettleShaders(Mark* mark, std::span<const uint64_t> hashes, bool proven) {
  {
    const std::unique_lock lock(mark->mutex);
    std::erase_if(mark->record.testing, [&](uint64_t hash) { return std::ranges::find(hashes, hash) != hashes.end(); });
    if (proven) {
      mark->record.good.insert(mark->record.good.end(), hashes.begin(), hashes.end());
    }
    ++mark->version;
  }
  SaveSoon(mark);
}

inline void LockAll(Mark* mark) {
  const std::unique_lock lock(mark->mutex);
  mark->record = {.bad_all = true, .lifted = mark->record.lifted};
  mark->refusal_unsaved = true;
  ++mark->version;
}

// The process's first lost device, on the thread that saw it. `drawing`: NVIDIA's form drew in the last frames; any other loss leaves the file as it is
// (a `testing` in it stays, and locks at the next start).
inline void LoseDevice(Mark* mark, bool drawing) {
  if (mark->lost.exchange(true) || !drawing) return;
  LockAll(mark);
  WriteMark(mark);
}

// The device's end, or the add-on's unload (64-bit Attila never releases its device). `alive`: its device was not removed. What this process never wrote
// stays: the game makes a first device at every start and drops it, which must not wipe the `testing` of a crash.
inline void EndMark(Mark* mark, bool alive) {
  if (mark->worker != nullptr) {
    WaitForThreadpoolWorkCallbacks(mark->worker, TRUE);
    CloseThreadpoolWork(mark->worker);
    mark->worker = nullptr;
  }
  if (!alive || mark->lost.load()) return;
  {
    const std::unique_lock lock(mark->mutex);
    mark->record.testing.clear();
    if (!mark->wrote_testing && !mark->refusal_unsaved) return;
    ++mark->version;
  }
  WriteMark(mark);
}

static Mark mark;

// ------------------------------------------------------------------------------------------------------------------------------- the device's shaders

constexpr UINT CHECK_SIZE = 64;  // the private target's sides
constexpr UINT CHECK_INSTANCES = 8;
constexpr UINT CHECK_TRIANGLES = 128;  // an instance's: a band of 64 cells of two, its vertices more than the card takes in at a time
constexpr std::array<uint16_t, size_t{CHECK_TRIANGLES} * 3> CHECK_INDICES = [] {
  constexpr uint16_t COLUMNS = CHECK_TRIANGLES / 2 + 1;
  std::array<uint16_t, size_t{CHECK_TRIANGLES} * 3> indices = {};
  size_t at = 0;
  for (uint16_t column = 0; column + 1 < COLUMNS; ++column) {
    const auto lower = static_cast<uint16_t>(column + COLUMNS);
    for (const int index : {column + 0, column + 1, lower + 0, lower + 0, column + 1, lower + 1}) indices[at++] = static_cast<uint16_t>(index);
  }
  return indices;
}();
constexpr std::array<float, 2> NOT_DRAWN = {-1.f, -1.f};
constexpr UINT PARTS_TARGETS = 3;      // soldier_check_parts.ps's
constexpr size_t SHADERS_A_FRAME = 4;  // drawn or compared
// On a device that only the frame's thread may use, no further shader is made in a frame after this: NVIDIA's function waits for the driver's compiler,
// 1.5 to 2.2 ms a shader it has not seen (RTX 5090).
constexpr std::chrono::milliseconds MAKING_TIME(1);
constexpr uint64_t READBACK_FRAMES = 3;  // the frames the game runs ahead of its GPU
constexpr uint32_t PROVING_FRAMES = 600;
constexpr uint32_t MARK_TRIES = 300;  // frames another program may hold the mark's file at the start

// The parts the soldiers' pixel shaders read, v1 to v11 from the left, a digit each (x 1, y 2, z 4, w 8; the position is always whole): every pattern of the
// game's and the TDD mod's (R-2397's census: 43), and last the whole vertex shader (a draw whose pixel shader is not known yet). Each makes another
// geometry shader; tw_fast_geometry_shader compares them with the ones behind the game's own vertex shaders.
constexpr std::array<uint64_t, 44> KNOWN_PARTS = {
    0x00000000000, 0x03000000000, 0x7F770703040, 0x7F770707040, 0x7F770733040, 0x7F770733070, 0x7F770737040, 0x7F770743040,
    0x7F770747040, 0x7F770773040, 0x7F770777040, 0x7F77370300F, 0x7F77370304F, 0x7F77370700F, 0x7F77370704F, 0x7F77373300F,
    0x7F77373304F, 0x7F77373303F, 0x7F77373307F, 0x7F77373700F, 0x7F77373704F, 0x7F77374304F, 0x7F77374704F, 0x7F77377304F,
    0x7F77377704F, 0x7F774733540, 0x7F774773540, 0x7F777703000, 0x7F777703040, 0x7F777707000, 0x7F777707040, 0x7F777733000,
    0x7F777733040, 0x7F777733500, 0x7F77773350F, 0x7F777733540, 0x7F77773354F, 0x7F777737000, 0x7F777737040, 0x7F777743040,
    0x7F777773040, 0x7F777773540, 0x7F77777354F, 0xFFFF7FFF77F};

struct Pattern {
  uint64_t parts = 0;
  uint64_t hash = 0;
  ComPtr<ID3D11GeometryShader> shader;
  ComPtr<ID3D11VertexShader> check_vertex_shader;  // the check's, until it is right
  uint64_t mark_version = 0;                       // the mark's that names it as tried by soldiers (0: not asked for)
  uint32_t soldier_frames = 0;                     // that drew with it, until it is proven
  bool checked = false;                            // every pixel right
  bool proven = false;
  bool marked = false;  // on the disk, or proven: it may be drawn
  bool drawn = false;   // by this frame's soldiers
};

// The check's own objects, for one round of patterns.
struct Check {
  ComPtr<ID3DDeviceContextState> context_state;
  ComPtr<ID3D11RasterizerState> rasterizer;
  ComPtr<ID3D11Buffer> indices;
  ComPtr<ID3D11Buffer> record;  // b10
  ComPtr<ID3D11VertexShader> reference_vertex_shader;
  ComPtr<ID3D11PixelShader> reference_pixel_shader;  // SV_PrimitiveID
  ComPtr<ID3D11PixelShader> number_pixel_shader;
  ComPtr<ID3D11PixelShader> parts_pixel_shader;
  ComPtr<ID3D11Texture2D> target;  // slice 0: the reference
  ComPtr<ID3D11Texture2D> readback;
  ComPtr<ID3D11Texture2D> parts_target;  // what the whole shader hands on: PARTS_TARGETS slices without a geometry shader, then as many with NVIDIA's
  ComPtr<ID3D11Texture2D> parts_readback;
  std::vector<std::array<float, 2>> reference;
};

// A pattern's shaders on their way.
struct Making {
  uint64_t parts = 0;
  std::vector<uint8_t> vertex;
  std::vector<uint8_t> geometry;
  bool fast = false;    // dxbc::IsFastGeometryShader
  bool wanted = false;  // to be made
  int status = 0;
  ComPtr<ID3D11GeometryShader> shader;
  ComPtr<ID3D11VertexShader> check_vertex_shader;
};

// A round's work: the bytes always on a thread pool's thread, the device's objects and shaders too where the device may be used from there (64-bit Attila's;
// NVIDIA's function may: nvapi.h:13799).
struct Work {
  ID3D11Device* device = nullptr;  // not owned, outlives this
  void* create = nullptr;          // NVIDIA's function
  std::vector<Making> makings;
  Check check;
  bool objects_made = false;
  std::function<void(Work*)> task;
  bool failed = false;
  std::atomic_bool cancelled = false;
  std::atomic_bool done = false;
  PTP_WORK worker = nullptr;

  ~Work() {
    if (worker == nullptr) return;
    cancelled = true;
    WaitForThreadpoolWorkCallbacks(worker, TRUE);
    CloseThreadpoolWork(worker);
  }
};

inline void StartWork(Work* work, std::function<void(Work*)> task) {
  work->task = std::move(task);
  work->done = false;
  if (work->worker == nullptr) {
    work->worker = CreateThreadpoolWork(
        [](PTP_CALLBACK_INSTANCE, void* context, PTP_WORK) {
          Work* const worker_work = static_cast<Work*>(context);
          try {
            worker_work->task(worker_work);
          } catch (...) {  // no memory; nothing thrown may leave a thread pool's callback
            worker_work->failed = true;
          }
          worker_work->done = true;
        },
        work, nullptr);
  }
  if (work->worker == nullptr) {
    work->failed = true;
    work->done = true;
    return;
  }
  SubmitThreadpoolWork(work->worker);
}

// NVIDIA's geometry shader and the check's vertex shader before it. Its hash stands in the mark, on the disk: the driver may die in here.
inline void MakeShaders(const Work& work, Making* making) {
  if constexpr (FORM == dxbc::FastGeometryForm::ONE_VERTEX) {
    // NvAPI_D3D11_CREATE_FASTGS_EXPLICIT_DESC_V1 (nvapi.h:13746-13772): no flags, no swizzle; its version is its size and 1 (MAKE_NVAPI_VERSION).
    struct Description {
      uint32_t version;
      uint32_t flags;
      void* coordinate_swizzling;
    };
    constexpr Description DESCRIPTION = {.version = static_cast<uint32_t>(sizeof(Description)) | (1u << 16)};
    const auto create = reinterpret_cast<int(__cdecl*)(ID3D11Device*, const void*, SIZE_T, ID3D11ClassLinkage*, const Description*, ID3D11GeometryShader**)>(work.create);  // nvapi.h:13817
    making->status = create(work.device, making->geometry.data(), making->geometry.size(), nullptr, &DESCRIPTION, making->shader.GetAddressOf());
  } else {
    const auto create = reinterpret_cast<int(__cdecl*)(ID3D11Device*, const void*, SIZE_T, ID3D11ClassLinkage*, ID3D11GeometryShader**)>(work.create);  // nvapi.h:13862
    making->status = create(work.device, making->geometry.data(), making->geometry.size(), nullptr, making->shader.GetAddressOf());
  }
  work.device->CreateVertexShader(making->vertex.data(), making->vertex.size(), nullptr, making->check_vertex_shader.GetAddressOf());
}

enum class Phase : uint8_t { BEGINNING, PREPARING, BYTES, MARKING, MAKING, CLEARING, DRAWING, WAITING, COMPARING, RESTING, STOPPED };

struct State {
  ID3D11Device* device = nullptr;  // not owned: from its first Step to its end
  bool free_threaded = false;
  Card card;
  Phase phase = Phase::BEGINNING;
  std::string stopped_by;
  void* create = nullptr;  // NVIDIA's function
  uint32_t mark_tries = 0;
  std::vector<Pattern> patterns;
  std::vector<uint32_t> pattern_of;  // by Ask's number - 1: the place in `patterns`
  size_t round_begin = 0;            // the round: from here to the end of `patterns`
  size_t next = 0;                   // the round's next shader or picture of the phase
  uint64_t round_mark = 0;           // the mark's version that names the round's unproven shaders
  uint64_t drawn_frame = 0;
  std::unique_ptr<Work> work;
  Check check;
  bool drawn_again = false;  // the round's pictures: some pixel of the first ones was never drawn
  bool pixels_missing = false;
  size_t checked = 0;
  bool soldier_frame = false;
  ComPtr<ID3D11Query> window_end;  // the GPU work of the frames that prove `window_hashes`, while it is waited for
  std::vector<uint64_t> window_hashes;
};

static State state;

// The patterns of shaders made while the add-on runs (Ask), kept over a new device.
struct Asked {
  std::shared_mutex mutex;
  std::vector<Pattern> patterns;  // parts and hash
};
static Asked asked;

// For NoteDeviceLoss, on any thread.
static std::atomic_uint64_t frame = 0;
static std::atomic_uint64_t last_draw_frame = 0;  // 0: none

inline uint64_t Hash(std::span<const uint8_t> code) {
  uint64_t hash = 0;
  if (code.size() >= 12) {
    std::memcpy(&hash, code.data() + 4, sizeof(hash));
  }
  return hash;
}

// SV_PrimitiveID for the rest of this device. A round's work that is still running goes at a later Step (object_motion.hpp FreeObjects says why).
inline void Stop(std::string_view reason) {
  if (state.phase == Phase::STOPPED) return;
  state.phase = Phase::STOPPED;
  state.stopped_by = reason;
  if (state.work && !state.work->done.load()) {
    state.work->cancelled = true;
  } else {
    state.work.reset();
  }
  state.check = {};
  renodx::utils::log::i("[Total War] The soldiers' triangle numbers: SV_PrimitiveID, not NVIDIA's fast geometry shader (", state.stopped_by, ").");
}

}  // namespace internal

// The form in use, for the log: NVIDIA's with its function, the shaders checked, the driver, or another with the reason.
inline std::string Name() {
  const internal::State& state = internal::state;
  if (state.device == nullptr) return "SV_PrimitiveID (NVIDIA's fast geometry shader not asked)";
  if (state.phase == internal::Phase::STOPPED) return std::format("SV_PrimitiveID ({})", state.stopped_by);
  if (state.checked == 0) return "SV_PrimitiveID (none of NVIDIA's fast geometry shaders is checked)";
  return std::format("NVIDIA's fast geometry shader ({}, form {}, {} shaders checked, driver {})", FUNCTION_NAME, FORM_NUMBER, state.checked, state.card.driver);
}

// Wrong numbers (the live check's word, or the self-check's): SV_PrimitiveID from now on, and at every later start on this driver.
inline void Refuse(std::string_view reason) {
  if (internal::state.device == nullptr || internal::state.phase == internal::Phase::STOPPED) return;
  internal::LockAll(&internal::mark);
  internal::SaveSoon(&internal::mark);
  internal::Stop(reason);
}

// The first sign of a lost device, on the thread that saw it; no lock of device_loss.hpp, and none that is held over a D3D11 call.
inline void NoteDeviceLoss() {
  constexpr uint64_t DRAWING_FRAMES = 3;
  const uint64_t last_draw = internal::last_draw_frame.load();
  internal::LoseDevice(&internal::mark, last_draw != 0 && internal::frame.load() - last_draw <= DRAWING_FRAMES);
}

// The number of a soldier shader's pattern, from its finished bytes (dxbc::TrimOutputs, then AddDrawNumbers without the vertex number), for Find: asked
// once, as the shader is made. 0: no NVIDIA card, or no geometry shader fits behind it. A pattern not seen before gets its own check.
inline uint32_t Ask(std::span<const uint8_t> vertex_shader) {
  if (dlaa_bridge::gpu_vendor.load(std::memory_order_relaxed) != 0 && !dlaa_bridge::OnNvidia()) return 0;
  dxbc::internal::OpenShader shader;
  internal::Pattern pattern = {.hash = internal::Hash(dxbc::FastGeometryShader(vertex_shader, FORM))};
  if (pattern.hash == 0 || !dxbc::internal::Open(vertex_shader, dxbc::internal::VERTEX_PROGRAM, &shader)) return 0;
  for (const dxbc::internal::Element& output : shader.outputs) {
    if (output.reg == 0 || output.reg >= dxbc::RECORD_REGISTER) continue;
    pattern.parts |= static_cast<uint64_t>(output.mask & ~output.rw_mask & 0xF) << (4 * (dxbc::RECORD_REGISTER - 1 - output.reg));
  }
  const std::unique_lock lock(internal::asked.mutex);
  const auto same = std::ranges::find(internal::asked.patterns, pattern.hash, &internal::Pattern::hash);
  const auto number = static_cast<uint32_t>(same - internal::asked.patterns.begin()) + 1;
  if (same == internal::asked.patterns.end()) {
    internal::asked.patterns.push_back(pattern);
  }
  return number;
}

// NVIDIA's geometry shader for a soldier draw's pattern (Ask), asked at EVERY draw that would use it: an answer counts as drawn. Null: SV_PrimitiveID (not
// checked yet, locked, refused, or its mark is not on the disk yet).
inline ID3D11GeometryShader* Find(uint32_t pattern_number) {
  internal::State& state = internal::state;
  if (pattern_number == 0 || pattern_number > state.pattern_of.size() || state.phase == internal::Phase::STOPPED || internal::mark.lost.load(std::memory_order_relaxed)) return nullptr;
  internal::Pattern* const pattern = &state.patterns[state.pattern_of[pattern_number - 1]];
  if (!pattern->checked) return nullptr;
  if (!pattern->marked) {
    if (pattern->mark_version == 0) {
      pattern->mark_version = internal::TryShaders(&internal::mark, {&pattern->hash, 1});
      return nullptr;
    }
    if (internal::mark.saved_version.load() < pattern->mark_version) return nullptr;
    pattern->marked = true;
  }
  pattern->drawn = true;
  internal::last_draw_frame.store(internal::frame.load(std::memory_order_relaxed));
  return pattern->shader.Get();
}

// Whether Find has no answer for this pattern any more on this device: none fits, it is locked or was refused, or all are stopped.
inline bool Gone(uint32_t pattern_number) {
  const internal::State& state = internal::state;
  if (pattern_number == 0 || state.phase == internal::Phase::STOPPED) return true;
  if (pattern_number > state.pattern_of.size()) return false;
  const uint32_t at = state.pattern_of[pattern_number - 1];
  return at < state.round_begin && !state.patterns[at].checked;  // its round is over
}

// This frame drew soldiers.
inline void NoteSoldierFrame() { internal::state.soldier_frame = true; }

// Once a present, on the game's device and its immediate context (ReShade's proxies or not).
inline void Step(ID3D11Device* device, ID3D11DeviceContext* context) {
  using internal::Pattern;
  using internal::Phase;
  internal::State& state = internal::state;
  if (!dlaa_bridge::OnNvidia() || device == nullptr || context == nullptr) return;
  renodx::utils::directx::TryNativeFromReShadeProxy(&device);
  renodx::utils::directx::TryNativeFromReShadeProxy(&context);
  if (state.device != nullptr && state.device != device) return;
  const uint64_t frame = internal::frame.fetch_add(1) + 1;

  if (state.device == nullptr) {
    state.device = device;
    state.free_threaded = (device->GetCreationFlags() & D3D11_CREATE_DEVICE_SINGLETHREADED) == 0;
    if (GetEnvironmentVariableW(device_loss::DEVICE_LOST_MARK, nullptr, 0) != 0) {
      internal::Stop("a device was lost in this process");
      return;
    }
    ComPtr<IDXGIDevice> dxgi_device;
    ComPtr<IDXGIAdapter> adapter;
    DXGI_ADAPTER_DESC description = {};
    LARGE_INTEGER driver = {};
    if (FAILED(device->QueryInterface(IID_PPV_ARGS(dxgi_device.GetAddressOf()))) || FAILED(dxgi_device->GetAdapter(adapter.GetAddressOf()))
        || FAILED(adapter->GetDesc(&description)) || FAILED(adapter->CheckInterfaceSupport(__uuidof(IDXGIDevice), &driver))) {
      internal::Stop("the driver's version is not known");
      return;
    }
    const auto word = [&](int shift) { return static_cast<uint32_t>(static_cast<uint64_t>(driver.QuadPart) >> shift) & 0xFFFFu; };
    state.card = {.vendor = description.VendorId, .device = description.DeviceId, .driver = std::format("{}.{}.{}.{}", word(48), word(32), word(16), word(0))};

    // NVAPI's numbers: nvapi_interface.h:242, 293, 294.
    constexpr uint32_t IS_EXTENSION_SUPPORTED = 0x5F68DA40;
    constexpr uint32_t CREATE = (FORM == dxbc::FastGeometryForm::ONE_VERTEX ? 0x71AB7C9C : 0x525D43BE);
    const auto is_supported = reinterpret_cast<int(__cdecl*)(IUnknown*, uint32_t, bool*)>(nvapi_function(IS_EXTENSION_SUPPORTED));  // nvapi.h:11615
    state.create = nvapi_function(CREATE);
    if (is_supported == nullptr || state.create == nullptr) {
      internal::Stop("NVAPI does not have its functions here");
      return;
    }
    // NVIDIA's support query, as NVRHI asks it (d3d12-device.cpp:402-409): fast geometry shaders have none of their own, FP16 atomics
    // (NV_EXTN_OP_FP16_ATOMIC, nvShaderExtnEnums.h:63) came with the same cards.
    constexpr uint32_t FP16_ATOMIC = 12;
    bool supported = false;
    if (const int status = is_supported(device, FP16_ATOMIC, &supported); status != 0 || !supported) {
      internal::Stop(std::format("NVIDIA's support query says no, status {}", status));
      return;
    }
    for (const uint64_t parts : internal::KNOWN_PARTS) state.patterns.push_back({.parts = parts});
  }

  if (state.phase == Phase::STOPPED) {
    if (state.work && state.work->done.load()) {
      state.work.reset();
    }
    return;
  }
  if (internal::mark.lost.load()) {
    internal::Stop("a device was lost in this process");
    return;
  }
  if (internal::mark.unwritable.load()) {
    internal::Stop("renodx-soldier-numbers.txt beside the game's exe can't be written");
    return;
  }

  // Proven after 600 frames that drew soldiers with it, their GPU work done and the device alive.
  for (Pattern& pattern : state.patterns) {
    pattern.soldier_frames += (pattern.drawn && !pattern.proven && state.soldier_frame ? 1 : 0);
    pattern.drawn = false;
  }
  state.soldier_frame = false;
  const auto ready = [](const Pattern& pattern) { return !pattern.proven && pattern.soldier_frames >= internal::PROVING_FRAMES; };
  if (state.window_end) {
    if (context->GetData(state.window_end.Get(), nullptr, 0, D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK && device->GetDeviceRemovedReason() == S_OK) {
      state.window_end.Reset();
      for (Pattern& pattern : state.patterns) {
        pattern.proven = pattern.proven || std::ranges::find(state.window_hashes, pattern.hash) != state.window_hashes.end();
      }
      internal::SettleShaders(&internal::mark, state.window_hashes, true);
    }
  } else if (std::ranges::any_of(state.patterns, ready)) {
    constexpr D3D11_QUERY_DESC EVENT = {.Query = D3D11_QUERY_EVENT};
    if (SUCCEEDED(device->CreateQuery(&EVENT, state.window_end.GetAddressOf()))) {
      context->End(state.window_end.Get());
      state.window_hashes.clear();
      for (const Pattern& pattern : state.patterns) {
        if (!ready(pattern)) continue;
        state.window_hashes.push_back(pattern.hash);
      }
    }
  }

  internal::Check& check = state.check;
  const size_t round = state.patterns.size() - state.round_begin;
  const std::span<Pattern> patterns = std::span(state.patterns).subspan(state.round_begin);
  // The round's pictures: the reference, each pattern's, and with the whole vertex shader among them what it hands on, without and with NVIDIA's shader.
  const auto whole = std::ranges::find_if(patterns, [](const Pattern& pattern) { return pattern.shader && pattern.parts == internal::KNOWN_PARTS.back(); });
  const size_t pictures = 1 + round + (whole != patterns.end() ? 2 : 0);
  switch (state.phase) {
    case Phase::BEGINNING: {
      const std::optional<std::string> locked = internal::BeginMark(&internal::mark, state.card, lift_mark);
      if (!locked) {
        if (++state.mark_tries >= internal::MARK_TRIES) {
          internal::Stop("another program holds renodx-soldier-numbers.txt beside the game's exe");
        }
        break;
      }
      if (!locked->empty()) {
        internal::Stop(*locked);
        return;
      }
      state.phase = Phase::PREPARING;
      break;
    }

    case Phase::PREPARING: {
      state.work = std::make_unique<internal::Work>();
      state.work->device = device;
      state.work->create = state.create;
      for (const Pattern& pattern : patterns) state.work->makings.push_back({.parts = pattern.parts});
      const auto make_objects = [](internal::Work* work) {
        ID3D11Device* const device = work->device;
        internal::Check& check = work->check;
        ComPtr<ID3D11Device1> device1;
        const UINT state_flags = ((device->GetCreationFlags() & D3D11_CREATE_DEVICE_SINGLETHREADED) != 0 ? D3D11_1_CREATE_DEVICE_CONTEXT_STATE_SINGLETHREADED : 0);
        const D3D_FEATURE_LEVEL level = device->GetFeatureLevel();
        constexpr D3D11_RASTERIZER_DESC RASTERIZER = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
        constexpr D3D11_BUFFER_DESC INDICES = {.ByteWidth = sizeof(internal::CHECK_INDICES), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_INDEX_BUFFER};
        constexpr D3D11_BUFFER_DESC RECORD = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
        const D3D11_SUBRESOURCE_DATA indices = {.pSysMem = internal::CHECK_INDICES.data()};
        const auto make_textures = [&](DXGI_FORMAT format, size_t slices, ComPtr<ID3D11Texture2D>* target, ComPtr<ID3D11Texture2D>* readback) {
          D3D11_TEXTURE2D_DESC desc = {.Width = internal::CHECK_SIZE, .Height = internal::CHECK_SIZE, .MipLevels = 1, .ArraySize = static_cast<UINT>(slices), .Format = format,
                                       .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
          if (FAILED(device->CreateTexture2D(&desc, nullptr, target->GetAddressOf()))) return false;
          desc.Usage = D3D11_USAGE_STAGING;
          desc.BindFlags = 0;
          desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
          return SUCCEEDED(device->CreateTexture2D(&desc, nullptr, readback->GetAddressOf()));
        };
        const std::vector<uint8_t> vertex = dxbc::AddDrawNumbers(shaders.check_vertex_shader, false);
        const std::vector<uint8_t> primitive = dxbc::AddDrawNumbersToPixel(shaders.check_pixel_shader, dxbc::NumberSource::PRIMITIVE_ID);
        const std::vector<uint8_t> number = dxbc::AddDrawNumbersToPixel(shaders.check_pixel_shader, dxbc::NumberSource::REGISTER);
        work->objects_made =
            SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(device1.GetAddressOf())))
            && SUCCEEDED(device1->CreateDeviceContextState(state_flags, &level, 1, D3D11_SDK_VERSION, __uuidof(ID3D11Device1), nullptr, check.context_state.GetAddressOf()))
            && SUCCEEDED(device->CreateRasterizerState(&RASTERIZER, check.rasterizer.GetAddressOf()))
            && SUCCEEDED(device->CreateBuffer(&INDICES, &indices, check.indices.GetAddressOf()))
            && SUCCEEDED(device->CreateBuffer(&RECORD, nullptr, check.record.GetAddressOf()))
            && SUCCEEDED(device->CreateVertexShader(vertex.data(), vertex.size(), nullptr, check.reference_vertex_shader.GetAddressOf()))
            && SUCCEEDED(device->CreatePixelShader(primitive.data(), primitive.size(), nullptr, check.reference_pixel_shader.GetAddressOf()))
            && SUCCEEDED(device->CreatePixelShader(number.data(), number.size(), nullptr, check.number_pixel_shader.GetAddressOf()))
            && SUCCEEDED(device->CreatePixelShader(shaders.check_parts_pixel_shader.data(), shaders.check_parts_pixel_shader.size(), nullptr, check.parts_pixel_shader.GetAddressOf()))
            && make_textures(DXGI_FORMAT_R32G32_FLOAT, work->makings.size() + 1, &check.target, &check.readback)
            && make_textures(DXGI_FORMAT_R32G32B32A32_FLOAT, size_t{2} * internal::PARTS_TARGETS, &check.parts_target, &check.parts_readback);
      };
      if (!state.free_threaded) {
        make_objects(state.work.get());
      }
      internal::StartWork(state.work.get(), [make_objects, free_threaded = state.free_threaded](internal::Work* work) {
        if (free_threaded) {
          make_objects(work);
        }
        for (internal::Making& making : work->makings) {
          if (work->cancelled.load()) return;
          dxbc::PartMasks parts = {};
          for (uint32_t reg = 1; reg < dxbc::RECORD_REGISTER; ++reg) {
            parts[reg] = static_cast<uint8_t>((making.parts >> (4 * (dxbc::RECORD_REGISTER - 1 - reg))) & 0xF);
          }
          making.vertex = dxbc::AddDrawNumbers(dxbc::TrimOutputs(shaders.check_vertex_shader, parts), false);
          making.geometry = dxbc::FastGeometryShader(making.vertex, FORM);
          making.fast = dxbc::IsFastGeometryShader(making.geometry);
        }
      });
      state.phase = Phase::BYTES;
      break;
    }

    case Phase::BYTES: {
      if (!state.work->done.load()) break;
      if (state.work->failed || !state.work->objects_made) {
        internal::Stop("the self-check's objects could not be made");
        return;
      }
      check = std::move(state.work->check);
      std::vector<uint64_t> tried;
      for (size_t index = 0; index < round; ++index) {
        Pattern& pattern = patterns[index];
        internal::Making& making = state.work->makings[index];
        const uint64_t hash = internal::Hash(making.geometry);
        if (pattern.hash != 0 && pattern.hash != hash) continue;  // behind another vertex shader than the soldiers' (a mod's): it can't be checked, so it is not made
        pattern.hash = hash;
        {
          const std::shared_lock lock(internal::mark.mutex);
          if (std::ranges::find(internal::mark.record.bad, hash) != internal::mark.record.bad.end()) continue;
          pattern.proven = std::ranges::find(internal::mark.record.good, hash) != internal::mark.record.good.end();
        }
        // Another form is taken by NVIDIA's function and stops the card at its first draw.
        if (!making.fast) {
          internal::Stop("a geometry shader's bytes are not the fast form's");
          return;
        }
        making.wanted = true;
        if (!pattern.proven) {
          tried.push_back(hash);
        }
      }
      // On the disk before the driver sees the first of them: it may die compiling one.
      state.round_mark = (tried.empty() ? 0 : internal::TryShaders(&internal::mark, tried));
      state.phase = Phase::MARKING;
      break;
    }

    case Phase::MARKING:
      if (internal::mark.saved_version.load() < state.round_mark) break;
      state.next = 0;
      state.phase = Phase::MAKING;
      if (state.free_threaded) {
        internal::StartWork(state.work.get(), [](internal::Work* work) {
          for (internal::Making& making : work->makings) {
            if (work->cancelled.load()) return;
            if (making.wanted) {
              internal::MakeShaders(*work, &making);
            }
          }
        });
      }
      [[fallthrough]];

    case Phase::MAKING: {
      if (state.free_threaded) {
        if (!state.work->done.load()) break;
      } else {
        const auto started = std::chrono::steady_clock::now();
        for (; state.next < round && std::chrono::steady_clock::now() - started < internal::MAKING_TIME; ++state.next) {
          if (state.work->makings[state.next].wanted) {
            internal::MakeShaders(*state.work, &state.work->makings[state.next]);
          }
        }
        if (state.next < round) break;
      }
      for (size_t index = 0; index < round; ++index) {
        internal::Making& making = state.work->makings[index];
        if (!making.wanted) continue;
        if (state.work->failed || making.status != 0 || !making.shader || !making.check_vertex_shader) {
          internal::Stop(std::format("a geometry shader could not be made, {} status {}", FUNCTION_NAME, making.status));
          return;
        }
        patterns[index].shader = std::move(making.shader);
        patterns[index].check_vertex_shader = std::move(making.check_vertex_shader);
      }
      state.work.reset();
      state.drawn_again = false;
      state.phase = Phase::CLEARING;
      break;
    }

    // A frame before the pictures, never right before one: this card loses whole 16 x 16 tiles of a draw that comes right behind the clear of its
    // targets, now and then and with every shader (tw_soldier_numbers, arm "order").
    case Phase::CLEARING: {
      ComPtr<ID3D11RenderTargetView> target;
      ComPtr<ID3D11RenderTargetView> parts_target;
      if (FAILED(device->CreateRenderTargetView(check.target.Get(), nullptr, target.GetAddressOf()))
          || FAILED(device->CreateRenderTargetView(check.parts_target.Get(), nullptr, parts_target.GetAddressOf()))) {
        internal::Stop("the self-check's objects could not be made");
        return;
      }
      constexpr std::array<float, 4> CLEARED = {internal::NOT_DRAWN[0], internal::NOT_DRAWN[0], internal::NOT_DRAWN[0], internal::NOT_DRAWN[0]};
      context->ClearRenderTargetView(target.Get(), CLEARED.data());
      context->ClearRenderTargetView(parts_target.Get(), CLEARED.data());
      state.next = 0;
      state.phase = Phase::DRAWING;
      break;
    }

    case Phase::DRAWING: {
      ComPtr<ID3D11DeviceContext1> context1;
      if (FAILED(context->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) {
        internal::Stop("the context has no states of its own");
        return;
      }
      internal::last_draw_frame.store(frame);
      ComPtr<ID3DDeviceContextState> game_state;
      context1->SwapDeviceContextState(check.context_state.Get(), game_state.GetAddressOf());
      constexpr D3D11_VIEWPORT VIEWPORT = {.Width = internal::CHECK_SIZE, .Height = internal::CHECK_SIZE, .MaxDepth = 1.f};
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->IASetIndexBuffer(check.indices.Get(), DXGI_FORMAT_R16_UINT, 0);
      context->VSSetConstantBuffers(dxbc::RECORD_BUFFER, 1, check.record.GetAddressOf());
      context->RSSetState(check.rasterizer.Get());
      context->RSSetViewports(1, &VIEWPORT);
      for (const size_t end = std::min(pictures, state.next + internal::SHADERS_A_FRAME); state.next < end; ++state.next) {
        const size_t picture = state.next;
        const bool parts = picture > round;
        const bool by_nvidia = (parts ? picture == round + 2 : picture != 0);
        const Pattern* pattern = nullptr;
        if (by_nvidia) {
          pattern = (parts ? &*whole : &patterns[picture - 1]);
          if (!pattern->shader) continue;
        }
        std::array<ID3D11RenderTargetView*, dxbc::MOTION_TARGET + 1> targets = {};
        std::array<ComPtr<ID3D11RenderTargetView>, internal::PARTS_TARGETS> views;
        for (UINT index = 0; index < (parts ? internal::PARTS_TARGETS : 1); ++index) {
          const size_t slice = (parts ? ((by_nvidia ? internal::PARTS_TARGETS : 0) + index) : picture);
          const D3D11_RENDER_TARGET_VIEW_DESC view = {.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY, .Texture2DArray = {.FirstArraySlice = static_cast<UINT>(slice), .ArraySize = 1}};
          device->CreateRenderTargetView((parts ? check.parts_target : check.target).Get(), &view, views[index].GetAddressOf());  // none: the slice stays undrawn
          targets[parts ? index : dxbc::MOTION_TARGET] = views[index].Get();
        }
        const std::array<uint32_t, 4> first_record = {(parts ? 0 : static_cast<uint32_t>(picture) * internal::CHECK_INSTANCES)};
        context->UpdateSubresource(check.record.Get(), 0, nullptr, first_record.data(), 0, 0);
        context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), nullptr);
        context->VSSetShader((by_nvidia ? pattern->check_vertex_shader : check.reference_vertex_shader).Get(), nullptr, 0);
        context->GSSetShader((by_nvidia ? pattern->shader.Get() : nullptr), nullptr, 0);
        if (parts) {
          context->PSSetShader(check.parts_pixel_shader.Get(), nullptr, 0);
        } else {
          context->PSSetShader((by_nvidia ? check.number_pixel_shader : check.reference_pixel_shader).Get(), nullptr, 0);
        }
        context->DrawIndexedInstanced(static_cast<UINT>(internal::CHECK_INDICES.size()), internal::CHECK_INSTANCES, 0, 0, 0);
      }
      context->GSSetShader(nullptr, nullptr, 0);
      context->OMSetRenderTargets(0, nullptr, nullptr);
      context1->SwapDeviceContextState(game_state.Get(), nullptr);
      if (state.next < pictures) break;
      context->CopyResource(check.readback.Get(), check.target.Get());
      context->CopyResource(check.parts_readback.Get(), check.parts_target.Get());
      state.drawn_frame = frame;
      state.phase = Phase::WAITING;
      break;
    }

    case Phase::WAITING:
      internal::last_draw_frame.store(frame);  // its work may still run
      if (frame < state.drawn_frame + internal::READBACK_FRAMES) break;
      state.next = 0;
      state.pixels_missing = false;
      state.phase = Phase::COMPARING;
      [[fallthrough]];

    case Phase::COMPARING: {
      if (state.next == 0) {
        internal::last_draw_frame.store(frame);
      }
      // One picture's slice, `size` floats a pixel. Empty: not there yet, or the check is stopped.
      const auto read = [&](ID3D11Texture2D* readback, size_t slice, size_t size) {
        std::vector<float> pixels;
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        const HRESULT result = context->Map(readback, static_cast<UINT>(slice), D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
        if (result == DXGI_ERROR_WAS_STILL_DRAWING) return pixels;
        if (FAILED(result)) {
          if (device->GetDeviceRemovedReason() != S_OK) {
            NoteDeviceLoss();
          }
          internal::Stop("the self-check could not be read");
          return pixels;
        }
        const size_t row_size = internal::CHECK_SIZE * size;
        pixels.resize(row_size * internal::CHECK_SIZE);
        for (size_t row = 0; row < internal::CHECK_SIZE; ++row) {
          std::memcpy(pixels.data() + (row * row_size), static_cast<const uint8_t*>(mapped.pData) + (row * mapped.RowPitch), row_size * sizeof(float));
        }
        context->Unmap(readback, static_cast<UINT>(slice));
        return pixels;
      };
      // The reference on its own, then a few a frame; the two pictures of the parts at once.
      for (const size_t end = (state.next == 0 ? 1 : std::min(round + 1, state.next + internal::SHADERS_A_FRAME)); state.next < end; ++state.next) {
        if (state.next != 0 && !patterns[state.next - 1].shader) continue;
        const std::vector<float> floats = read(check.readback.Get(), state.next, 2);
        if (floats.empty()) return;
        std::vector<std::array<float, 2>> pixels(floats.size() / 2);
        std::memcpy(pixels.data(), floats.data(), floats.size() * sizeof(float));
        const bool missing = std::ranges::find(pixels, internal::NOT_DRAWN) != pixels.end();
        state.pixels_missing = state.pixels_missing || missing;
        if (state.next == 0) {
          // The last triangle there: an empty reference would agree with an empty check.
          constexpr std::array<float, 2> LAST = {internal::CHECK_INSTANCES - 1, internal::CHECK_TRIANGLES - 1};
          if (std::ranges::find(pixels, LAST) == pixels.end() || (missing && state.drawn_again)) {
            internal::Stop("the self-check's own triangles were not drawn");
            return;
          }
          check.reference = std::move(pixels);
          continue;
        }
        const float first_record = static_cast<float>(state.next * internal::CHECK_INSTANCES);
        for (size_t index = 0; index < pixels.size(); ++index) {
          std::array<float, 2>& pixel = pixels[index];
          // Lost behind a draw that is right everywhere else: the whole round is drawn once more before it counts.
          if (!state.drawn_again && (pixel == internal::NOT_DRAWN || check.reference[index] == internal::NOT_DRAWN)) continue;
          pixel[0] -= first_record;
          if (pixel != check.reference[index]) {
            Refuse(std::format("the self-check: shader {} of {} gave wrong numbers", state.next, round));
            return;
          }
        }
      }
      if (state.next <= round) break;
      if (whole != patterns.end()) {
        for (size_t target = 0; target < internal::PARTS_TARGETS; ++target) {
          const std::vector<float> plain = read(check.parts_readback.Get(), target, 4);
          const std::vector<float> by_nvidia = read(check.parts_readback.Get(), internal::PARTS_TARGETS + target, 4);
          if (plain.empty() || by_nvidia.empty()) return;
          for (size_t at = 0; at < plain.size(); ++at) {
            const bool missing = plain[at] == internal::NOT_DRAWN[0] || by_nvidia[at] == internal::NOT_DRAWN[0];
            state.pixels_missing = state.pixels_missing || missing;
            if ((!missing || state.drawn_again) && plain[at] != by_nvidia[at]) {
              Refuse("the self-check: what the vertex shader hands on arrives changed");
              return;
            }
          }
        }
      }
      if (state.pixels_missing && !state.drawn_again) {
        renodx::utils::log::i("[Total War] The soldiers' triangle numbers: the self-check's pictures had holes, they are drawn once more.");
        state.drawn_again = true;
        state.phase = Phase::CLEARING;
        break;
      }

      if (device->GetDeviceRemovedReason() != S_OK) {
        NoteDeviceLoss();
        return;
      }
      std::vector<uint64_t> tried;
      size_t locked = 0;
      for (Pattern& pattern : patterns) {
        pattern.checked = pattern.shader != nullptr;
        pattern.marked = pattern.proven;
        pattern.check_vertex_shader.Reset();
        if (!pattern.checked) {
          ++locked;
          continue;
        }
        ++state.checked;
        if (!pattern.proven) {
          tried.push_back(pattern.hash);
        }
      }
      if (!tried.empty()) {
        internal::SettleShaders(&internal::mark, tried, false);
      }
      check = {};
      state.phase = Phase::RESTING;
      renodx::utils::log::i("[Total War] The soldiers' triangle numbers: ", Name(),
                            (locked == 0 ? "." : std::format("; {} not used (locked by renodx-soldier-numbers.txt beside the game's exe, SoldierNumber=nvidia under [Attila] in ReShade.ini tries them again, or a mod's).", locked)));
      break;
    }

    case Phase::RESTING: {
      // Patterns of shaders made since: a round of their own.
      const std::shared_lock lock(internal::asked.mutex);
      state.round_begin = state.patterns.size();
      for (size_t index = state.pattern_of.size(); index < internal::asked.patterns.size(); ++index) {
        const Pattern& pattern = internal::asked.patterns[index];
        const auto same = std::ranges::find(state.patterns, pattern.hash, &Pattern::hash);
        state.pattern_of.push_back(static_cast<uint32_t>(same - state.patterns.begin()));
        if (same == state.patterns.end()) {
          state.patterns.push_back(pattern);
        }
      }
      if (state.round_begin < state.patterns.size()) {
        state.phase = Phase::PREPARING;
      }
      break;
    }

    case Phase::STOPPED:
      break;
  }
}

// The add-on's unload, before anything of the device goes: 64-bit Attila reaches no other end.
inline void Uninstall() {
  internal::State& state = internal::state;
  if (state.device == nullptr) return;
  const bool alive = state.device->GetDeviceRemovedReason() == S_OK;
  if (!alive) {
    NoteDeviceLoss();
  }
  state.work.reset();  // no shader is made any more once the mark says so
  internal::EndMark(&internal::mark, alive && GetEnvironmentVariableW(device_loss::DEVICE_LOST_MARK, nullptr, 0) == 0);
  state = {};
  internal::last_draw_frame.store(0);
}

// A device goes away; ours only (the game drops a first one at every start, never presented on).
inline void OnDestroyDevice(ID3D11Device* device) {
  renodx::utils::directx::TryNativeFromReShadeProxy(&device);
  if (device != nullptr && device == internal::state.device) {
    Uninstall();
  }
}

}  // namespace twattila::fast_geometry_shader
