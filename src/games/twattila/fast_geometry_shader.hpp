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
#include <mutex>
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
// SV_PrimitiveID. Until all of them are right, and for good after one wrong pixel, the draws use the add-on's own vertex number.
//
// The mark, renodx-soldier-numbers.txt beside the game's exe, keeps a crash from coming back at every start: the shaders being tried stand in it, on the
// disk, before their first draw, and only a clean end, or 600 frames of soldiers, takes them out. A start that finds some there locks them.
// Its known fault, accepted: a foreign crash, a kill, or an end on another thread than the frame's in the first 600 soldier frames locks out a good card
// until the next driver (or the key). The add-on's own number is right all the same and costs 0.83 x the draw.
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

// soldier_check_vs.vs_4_0.hlsl and soldier_check.ps_4_0.hlsl, compiled (__soldier_check_vs, __soldier_check): the add-on's, set before the first Step.
struct Shaders {
  std::span<const uint8_t> check_vertex_shader;
  std::span<const uint8_t> check_pixel_shader;
};
static Shaders shaders;
// ReShade.ini [Attila] SoldierNumber=nvidia: what the mark locks is tried again.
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
      "Another card, driver or form lifts the lock, or SoldierNumber=nvidia under [Attila] in ReShade.ini. Deleting this file is safe.\r\n"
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
  text += "end\r\n";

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

// At a device's first Step: what the file says of this card. Empty: NVIDIA's form may be tried, without the shaders in `record.bad`.
inline std::string BeginMark(Mark* mark, const Card& card, bool lift) {
  if (mark->lost.load()) return "a device was lost in this process";
  Record record;
  bool same_card = false;
  const HANDLE file = CreateFileW(MarkPath().c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
  bool whole = file == INVALID_HANDLE_VALUE && GetLastError() == ERROR_FILE_NOT_FOUND;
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
        const auto [end, error] = std::from_chars(line.data() + 1, line.data() + 17, hash, 16);
        if (error != std::errc() || end != line.data() + 17) return false;
        found->push_back(hash);
      }
      return true;
    };
    if (lines.size() == 9 && rest.empty() && lines[2].starts_with("card ") && lines[3].starts_with("driver ") && lines[4].starts_with("form ") && lines[8] == "end") {
      record.bad_all = lines[7] == "bad all";
      whole = hashes(lines[5], "good", &record.good) && hashes(lines[6], "testing", &record.testing) && (record.bad_all || hashes(lines[7], "bad", &record.bad));
      same_card = lines[2] == std::format("card {:04X} {:04X}", card.vendor, card.device) && lines[3] == std::format("driver {}", card.driver)
                  && lines[4] == std::format("form {} {}", FORM_NUMBER, FUNCTION_NAME);
    }
  }
  if (lift) {
    record = {.good = (whole && same_card ? record.good : std::vector<uint64_t>())};
  } else if (!whole) {
    return "renodx-soldier-numbers.txt beside the game's exe can't be read; SoldierNumber=nvidia under [Attila] in ReShade.ini starts it anew";
  } else if (!same_card) {
    record = {};
  }
  // The last run ended while it tried these.
  record.bad_all = record.bad_all || (!record.testing.empty() && record.good.empty());
  record.bad.insert(record.bad.end(), record.testing.begin(), record.testing.end());
  record.testing.clear();
  const bool locked = record.bad_all;
  const std::unique_lock lock(mark->mutex);
  mark->card = card;
  mark->record = std::move(record);
  mark->wrote_testing = false;
  mark->refusal_unsaved = false;
  mark->unwritable = false;
  if (!locked) return {};
  return "renodx-soldier-numbers.txt beside the game's exe locks it: the game ended while it was tried on this driver, or its numbers were wrong; "
         "SoldierNumber=nvidia under [Attila] in ReShade.ini tries it again";
}

// `hashes` are about to be drawn for the first time: they may be once `saved_version` has reached the answer.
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
  mark->record = {.bad_all = true};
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
constexpr std::array<uint16_t, 24> CHECK_INDICES = {0, 1, 5, 5, 1, 6, 1, 2, 6, 6, 2, 7, 2, 3, 7, 7, 3, 8, 3, 4, 8, 8, 4, 9};
constexpr size_t SHADERS_A_FRAME = 4;    // made, drawn or compared: about 1 ms of processor time
// No further shader is made in a frame after this: NVIDIA's function waits for the driver's compiler, 1.5 to 2.2 ms a shader it has not seen (RTX 5090).
constexpr std::chrono::milliseconds MAKING_TIME(1);
constexpr uint64_t READBACK_FRAMES = 3;  // the frames the game runs ahead of its GPU
constexpr uint32_t PROVING_FRAMES = 600;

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
  ComPtr<ID3D11VertexShader> check_vertex_shader;  // the check's, until it is drawn
  uint64_t mark_version = 0;                       // the mark's that names it as tried by soldiers (0: not asked for)
  bool checked = false;                            // every pixel right
  bool proven = false;
  bool marked = false;    // on the disk, or proven: it may be drawn
  bool in_window = false;  // unproven and drawn by soldiers since the window began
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
  ComPtr<ID3D11Texture2D> target;  // slice 0: the reference
  ComPtr<ID3D11Texture2D> readback;
  std::vector<std::array<float, 2>> reference;
};

enum class Phase : uint8_t { PREPARING, MAKING, MARKING, DRAWING, WAITING, COMPARING, RESTING, STOPPED };

struct State {
  ID3D11Device* device = nullptr;  // not owned: from its first Step to its end
  Card card;
  Phase phase = Phase::PREPARING;
  std::string stopped_by;
  void* create = nullptr;  // NVIDIA's function
  std::vector<Pattern> patterns;
  size_t asked_taken = 0;   // of `asked`
  size_t round_begin = 0;   // the round: from here to the end of `patterns`
  size_t next = 0;          // the round's next shader of the phase
  uint64_t round_mark = 0;  // the mark's version that names the round's unproven shaders
  uint64_t drawn_frame = 0;
  Check check;
  size_t checked = 0;
  bool soldier_frame = false;
  bool drew = false;  // NVIDIA's form was handed out in this frame
  uint32_t window_frames = 0;
  ComPtr<ID3D11Query> window_end;  // the last window's GPU work, while it is waited for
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

// The add-on's number for the rest of this device.
inline void Stop(std::string_view reason) {
  if (state.phase == Phase::STOPPED) return;
  state.phase = Phase::STOPPED;
  state.stopped_by = reason;
  state.check = {};
  renodx::utils::log::i("[Total War] The soldiers' triangle numbers: our vertex number, not NVIDIA's fast geometry shader (", state.stopped_by, ").");
}

}  // namespace internal

// The form in use, for the log: NVIDIA's with its function, the shaders checked, the driver, or ours with the reason.
inline std::string Name() {
  const internal::State& state = internal::state;
  if (state.device == nullptr) return "our vertex number (NVIDIA's fast geometry shader not asked)";
  if (state.phase == internal::Phase::STOPPED) return std::format("our vertex number ({})", state.stopped_by);
  if (state.checked == 0) return "our vertex number (NVIDIA's fast geometry shader is being checked)";
  return std::format("NVIDIA's fast geometry shader ({}, form {}, {} shaders checked, driver {})", FUNCTION_NAME, FORM_NUMBER, state.checked, state.card.driver);
}

// Wrong numbers (the live check's word, or the self-check's): ours from now on, and at every later start on this driver.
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

// The pattern of a soldier shader's finished bytes (dxbc::TrimOutputs, then AddDrawNumbers without the vertex number), for Find: asked once, as the shader
// is made. 0: no NVIDIA card, or no geometry shader fits behind it. A pattern not seen before gets its own check.
inline uint64_t Ask(std::span<const uint8_t> vertex_shader) {
  if (dlaa_bridge::gpu_vendor.load(std::memory_order_relaxed) != 0 && !dlaa_bridge::OnNvidia()) return 0;
  dxbc::internal::OpenShader shader;
  internal::Pattern pattern = {.hash = internal::Hash(dxbc::FastGeometryShader(vertex_shader, FORM))};
  if (pattern.hash == 0 || !dxbc::internal::Open(vertex_shader, dxbc::internal::VERTEX_PROGRAM, &shader)) return 0;
  for (const dxbc::internal::Element& output : shader.outputs) {
    if (output.reg == 0 || output.reg >= dxbc::RECORD_REGISTER) continue;
    pattern.parts |= static_cast<uint64_t>(output.mask & ~output.rw_mask & 0xF) << (4 * (dxbc::RECORD_REGISTER - 1 - output.reg));
  }
  const std::unique_lock lock(internal::asked.mutex);
  if (std::ranges::find(internal::asked.patterns, pattern.hash, &internal::Pattern::hash) == internal::asked.patterns.end()) {
    internal::asked.patterns.push_back(pattern);
  }
  return pattern.hash;
}

// NVIDIA's geometry shader for a soldier draw's pattern (Ask), asked at EVERY draw that would use it: an answer counts as drawn. Null: our vertex number (not
// checked yet, locked, refused, or its mark is not on the disk yet).
inline ID3D11GeometryShader* Find(uint64_t pattern_hash) {
  internal::State& state = internal::state;
  if (pattern_hash == 0 || state.phase == internal::Phase::STOPPED || internal::mark.lost.load(std::memory_order_relaxed)) return nullptr;
  const auto pattern = std::ranges::find(state.patterns, pattern_hash, &internal::Pattern::hash);
  if (pattern == state.patterns.end() || !pattern->checked) return nullptr;
  if (!pattern->marked) {
    if (pattern->mark_version == 0) {
      pattern->mark_version = internal::TryShaders(&internal::mark, {&pattern->hash, 1});
      return nullptr;
    }
    if (internal::mark.saved_version.load() < pattern->mark_version) return nullptr;
    pattern->marked = true;
  }
  pattern->in_window = !pattern->proven;
  state.drew = true;
  internal::last_draw_frame.store(internal::frame.load(std::memory_order_relaxed));
  return pattern->shader.Get();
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
    if (const std::string locked = internal::BeginMark(&internal::mark, state.card, lift_mark); !locked.empty()) {
      internal::Stop(locked);
      return;
    }
    for (const uint64_t parts : internal::KNOWN_PARTS) state.patterns.push_back({.parts = parts});
  }

  if (state.phase == Phase::STOPPED) return;
  if (internal::mark.lost.load()) {
    internal::Stop("a device was lost in this process");
    return;
  }
  if (internal::mark.unwritable.load()) {
    internal::Stop("renodx-soldier-numbers.txt beside the game's exe can't be written");
    return;
  }

  // Proven after 600 frames that drew soldiers with it, their GPU work done and the device alive: the shaders drawn in them, no others.
  if (state.window_end) {
    if (context->GetData(state.window_end.Get(), nullptr, 0, D3D11_ASYNC_GETDATA_DONOTFLUSH) == S_OK && device->GetDeviceRemovedReason() == S_OK) {
      state.window_end.Reset();
      for (Pattern& pattern : state.patterns) {
        if (std::ranges::find(state.window_hashes, pattern.hash) == state.window_hashes.end()) continue;
        pattern.proven = true;
        pattern.in_window = false;
      }
      internal::SettleShaders(&internal::mark, state.window_hashes, true);
    }
  } else if (state.soldier_frame && state.drew && std::ranges::any_of(state.patterns, &Pattern::in_window) && ++state.window_frames >= internal::PROVING_FRAMES) {
    constexpr D3D11_QUERY_DESC EVENT = {.Query = D3D11_QUERY_EVENT};
    if (SUCCEEDED(device->CreateQuery(&EVENT, state.window_end.GetAddressOf()))) {
      context->End(state.window_end.Get());
      state.window_frames = 0;
      state.window_hashes.clear();
      for (Pattern& pattern : state.patterns) {
        if (!pattern.in_window) continue;
        state.window_hashes.push_back(pattern.hash);
        pattern.in_window = false;
      }
    }
  }
  state.soldier_frame = false;
  state.drew = false;

  internal::Check& check = state.check;
  const size_t round = state.patterns.size() - state.round_begin;
  const std::span<Pattern> patterns = std::span(state.patterns).subspan(state.round_begin);
  switch (state.phase) {
    case Phase::PREPARING: {
      ComPtr<ID3D11Device1> device1;
      const UINT state_flags = ((device->GetCreationFlags() & D3D11_CREATE_DEVICE_SINGLETHREADED) != 0 ? D3D11_1_CREATE_DEVICE_CONTEXT_STATE_SINGLETHREADED : 0);
      const D3D_FEATURE_LEVEL level = device->GetFeatureLevel();
      constexpr D3D11_RASTERIZER_DESC RASTERIZER = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
      constexpr D3D11_BUFFER_DESC INDICES = {.ByteWidth = sizeof(internal::CHECK_INDICES), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_INDEX_BUFFER};
      constexpr D3D11_BUFFER_DESC RECORD = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      const D3D11_SUBRESOURCE_DATA indices = {.pSysMem = internal::CHECK_INDICES.data()};
      D3D11_TEXTURE2D_DESC target = {.Width = internal::CHECK_SIZE, .Height = internal::CHECK_SIZE, .MipLevels = 1, .ArraySize = static_cast<UINT>(round + 1),
                                     .Format = DXGI_FORMAT_R32G32_FLOAT, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
      D3D11_TEXTURE2D_DESC readback = target;
      readback.Usage = D3D11_USAGE_STAGING;
      readback.BindFlags = 0;
      readback.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
      const std::vector<uint8_t> vertex = dxbc::AddDrawNumbers(shaders.check_vertex_shader, false);
      const std::vector<uint8_t> primitive = dxbc::AddDrawNumbersToPixel(shaders.check_pixel_shader, dxbc::NumberSource::PRIMITIVE_ID);
      const std::vector<uint8_t> number = dxbc::AddDrawNumbersToPixel(shaders.check_pixel_shader, dxbc::NumberSource::REGISTER);
      if (FAILED(device->QueryInterface(IID_PPV_ARGS(device1.GetAddressOf())))
          || FAILED(device1->CreateDeviceContextState(state_flags, &level, 1, D3D11_SDK_VERSION, __uuidof(ID3D11Device1), nullptr, check.context_state.GetAddressOf()))
          || FAILED(device->CreateRasterizerState(&RASTERIZER, check.rasterizer.GetAddressOf()))
          || FAILED(device->CreateBuffer(&INDICES, &indices, check.indices.GetAddressOf()))
          || FAILED(device->CreateBuffer(&RECORD, nullptr, check.record.GetAddressOf()))
          || FAILED(device->CreateVertexShader(vertex.data(), vertex.size(), nullptr, check.reference_vertex_shader.GetAddressOf()))
          || FAILED(device->CreatePixelShader(primitive.data(), primitive.size(), nullptr, check.reference_pixel_shader.GetAddressOf()))
          || FAILED(device->CreatePixelShader(number.data(), number.size(), nullptr, check.number_pixel_shader.GetAddressOf()))
          || FAILED(device->CreateTexture2D(&target, nullptr, check.target.GetAddressOf()))
          || FAILED(device->CreateTexture2D(&readback, nullptr, check.readback.GetAddressOf()))) {
        internal::Stop("the self-check's objects could not be made");
        return;
      }
      state.next = 0;
      state.phase = Phase::MAKING;
      break;
    }

    case Phase::MAKING: {
      const auto started = std::chrono::steady_clock::now();
      for (const size_t end = std::min(round, state.next + internal::SHADERS_A_FRAME); state.next < end; ++state.next) {
        Pattern& pattern = patterns[state.next];
        dxbc::PartMasks parts = {};
        for (uint32_t reg = 1; reg < dxbc::RECORD_REGISTER; ++reg) {
          parts[reg] = static_cast<uint8_t>((pattern.parts >> (4 * (dxbc::RECORD_REGISTER - 1 - reg))) & 0xF);
        }
        const std::vector<uint8_t> vertex = dxbc::AddDrawNumbers(dxbc::TrimOutputs(shaders.check_vertex_shader, parts), false);
        const std::vector<uint8_t> geometry = dxbc::FastGeometryShader(vertex, FORM);
        if (pattern.hash == 0) {
          pattern.hash = internal::Hash(geometry);
        } else if (pattern.hash != internal::Hash(geometry)) {
          continue;  // behind another vertex shader than the soldiers' (a mod's): it can't be checked, so it is not made
        }
        {
          const std::shared_lock lock(internal::mark.mutex);
          if (std::ranges::find(internal::mark.record.bad, pattern.hash) != internal::mark.record.bad.end()) continue;
          pattern.proven = std::ranges::find(internal::mark.record.good, pattern.hash) != internal::mark.record.good.end();
        }
        // Another form is taken by NVIDIA's function and stops the card at its first draw.
        if (!dxbc::IsFastGeometryShader(geometry)) {
          internal::Stop("a geometry shader's bytes are not the fast form's");
          return;
        }
        int status = 0;
        if constexpr (FORM == dxbc::FastGeometryForm::ONE_VERTEX) {
          // NvAPI_D3D11_CREATE_FASTGS_EXPLICIT_DESC_V1 (nvapi.h:13746-13772): no flags, no swizzle; its version is its size and 1 (MAKE_NVAPI_VERSION).
          struct Description {
            uint32_t version;
            uint32_t flags;
            void* coordinate_swizzling;
          };
          constexpr Description DESCRIPTION = {.version = static_cast<uint32_t>(sizeof(Description)) | (1u << 16)};
          const auto create = reinterpret_cast<int(__cdecl*)(ID3D11Device*, const void*, SIZE_T, ID3D11ClassLinkage*, const Description*, ID3D11GeometryShader**)>(state.create);  // nvapi.h:13817
          status = create(device, geometry.data(), geometry.size(), nullptr, &DESCRIPTION, pattern.shader.GetAddressOf());
        } else {
          const auto create = reinterpret_cast<int(__cdecl*)(ID3D11Device*, const void*, SIZE_T, ID3D11ClassLinkage*, ID3D11GeometryShader**)>(state.create);  // nvapi.h:13862
          status = create(device, geometry.data(), geometry.size(), nullptr, pattern.shader.GetAddressOf());
        }
        if (status != 0 || !pattern.shader || FAILED(device->CreateVertexShader(vertex.data(), vertex.size(), nullptr, pattern.check_vertex_shader.GetAddressOf()))) {
          internal::Stop(std::format("a geometry shader could not be made, {} status {}", FUNCTION_NAME, status));
          return;
        }
        if (std::chrono::steady_clock::now() - started >= internal::MAKING_TIME) {
          ++state.next;
          break;
        }
      }
      if (state.next < round) break;
      std::vector<uint64_t> tried;
      for (const Pattern& pattern : patterns) {
        if (pattern.shader && !pattern.proven) {
          tried.push_back(pattern.hash);
        }
      }
      state.round_mark = (tried.empty() ? 0 : internal::TryShaders(&internal::mark, tried));
      state.phase = Phase::MARKING;
      break;
    }

    case Phase::MARKING:
      if (internal::mark.saved_version.load() < state.round_mark) break;
      state.next = 0;
      state.phase = Phase::DRAWING;
      [[fallthrough]];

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
      const auto draw = [&](size_t slice, ID3D11VertexShader* vertex, ID3D11GeometryShader* geometry, ID3D11PixelShader* pixel) {
        const D3D11_RENDER_TARGET_VIEW_DESC view_desc = {.Format = DXGI_FORMAT_R32G32_FLOAT, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY,
                                                         .Texture2DArray = {.FirstArraySlice = static_cast<UINT>(slice), .ArraySize = 1}};
        std::array<ID3D11RenderTargetView*, dxbc::MOTION_TARGET + 1> targets = {};
        ComPtr<ID3D11RenderTargetView> target;
        if (FAILED(device->CreateRenderTargetView(check.target.Get(), &view_desc, target.GetAddressOf()))) return;  // the slice stays 0: a wrong answer
        targets[dxbc::MOTION_TARGET] = target.Get();
        constexpr std::array<float, 4> NOTHING = {-1.f, -1.f, -1.f, -1.f};
        const std::array<uint32_t, 4> first_record = {static_cast<uint32_t>(slice) * internal::CHECK_INSTANCES};
        context->UpdateSubresource(check.record.Get(), 0, nullptr, first_record.data(), 0, 0);
        context->ClearRenderTargetView(target.Get(), NOTHING.data());
        context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), nullptr);
        context->VSSetShader(vertex, nullptr, 0);
        context->GSSetShader(geometry, nullptr, 0);
        context->PSSetShader(pixel, nullptr, 0);
        context->DrawIndexedInstanced(static_cast<UINT>(internal::CHECK_INDICES.size()), internal::CHECK_INSTANCES, 0, 0, 0);
      };
      if (state.next == 0) {
        draw(0, check.reference_vertex_shader.Get(), nullptr, check.reference_pixel_shader.Get());
      }
      for (const size_t end = std::min(round, state.next + internal::SHADERS_A_FRAME); state.next < end; ++state.next) {
        Pattern& pattern = patterns[state.next];
        if (!pattern.shader) continue;
        draw(state.next + 1, pattern.check_vertex_shader.Get(), pattern.shader.Get(), check.number_pixel_shader.Get());
        pattern.check_vertex_shader.Reset();
      }
      context->GSSetShader(nullptr, nullptr, 0);
      context->OMSetRenderTargets(0, nullptr, nullptr);
      context1->SwapDeviceContextState(game_state.Get(), nullptr);
      if (state.next < round) break;
      context->CopyResource(check.readback.Get(), check.target.Get());
      state.drawn_frame = frame;
      state.phase = Phase::WAITING;
      break;
    }

    case Phase::WAITING:
    case Phase::COMPARING: {
      if (state.phase == Phase::WAITING) {
        internal::last_draw_frame.store(frame);  // its work may still run
        if (frame < state.drawn_frame + internal::READBACK_FRAMES) break;
      }
      // Slice 0 on its own, then the patterns'.
      const size_t begin = (state.phase == Phase::WAITING ? 0 : state.next);
      const size_t end = (state.phase == Phase::WAITING ? 1 : std::min(round + 1, state.next + internal::SHADERS_A_FRAME));
      for (state.next = begin; state.next < end; ++state.next) {
        if (state.next != 0 && !patterns[state.next - 1].shader) continue;
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        const HRESULT read = context->Map(check.readback.Get(), static_cast<UINT>(state.next), D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
        if (read == DXGI_ERROR_WAS_STILL_DRAWING) return;
        if (FAILED(read)) {
          if (device->GetDeviceRemovedReason() != S_OK) {
            NoteDeviceLoss();
          }
          internal::Stop("the self-check could not be read");
          return;
        }
        std::vector<std::array<float, 2>> pixels(size_t{internal::CHECK_SIZE} * internal::CHECK_SIZE);
        for (size_t row = 0; row < internal::CHECK_SIZE; ++row) {
          std::memcpy(pixels.data() + (row * internal::CHECK_SIZE), static_cast<const uint8_t*>(mapped.pData) + (row * mapped.RowPitch), internal::CHECK_SIZE * sizeof(pixels[0]));
        }
        context->Unmap(check.readback.Get(), static_cast<UINT>(state.next));
        if (state.next == 0) {
          // Every pixel drawn, the last triangle there: an empty reference would agree with an empty check.
          constexpr std::array<float, 2> LAST = {internal::CHECK_INSTANCES - 1, (internal::CHECK_INDICES.size() / 3) - 1};
          if (std::ranges::find(pixels, -1.f, [](const auto& pixel) { return pixel[0]; }) != pixels.end() || std::ranges::find(pixels, LAST) == pixels.end()) {
            internal::Stop("the self-check's own triangles were not drawn");
            return;
          }
          check.reference = std::move(pixels);
        } else {
          const float first_record = static_cast<float>(state.next * internal::CHECK_INSTANCES);
          for (std::array<float, 2>& pixel : pixels) pixel[0] -= first_record;
          if (pixels != check.reference) {
            Refuse(std::format("the self-check: shader {} of {} gave wrong numbers", state.next, round));
            return;
          }
        }
      }
      state.phase = Phase::COMPARING;
      if (state.next <= round) break;

      if (device->GetDeviceRemovedReason() != S_OK) {
        NoteDeviceLoss();
        return;
      }
      std::vector<uint64_t> tried;
      size_t locked = 0;
      for (Pattern& pattern : patterns) {
        pattern.checked = pattern.shader != nullptr;
        pattern.marked = pattern.proven;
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
      for (; state.asked_taken < internal::asked.patterns.size(); ++state.asked_taken) {
        const Pattern& pattern = internal::asked.patterns[state.asked_taken];
        if (std::ranges::find(state.patterns, pattern.hash, &Pattern::hash) == state.patterns.end()) {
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
