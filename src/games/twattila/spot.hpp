/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <optional>
#include <string>
#include <system_error>
#include <utility>

#include <include/reshade.hpp>

#include "../../utils/log.hpp"
#include "../../utils/settings.hpp"
#include "./frame_history.hpp"
#include "./module_version.hpp"
#include "./pass_dump.hpp"

// Save this spot (test sessions only, the Attila add-on's): with RENODX_TW_SPOT set when the game starts (and pass_dump
// on), Shift+F9..F12, the game's own camera bookmark keys, save the view as the game saves its bookmark: a ReShade
// screenshot "spot_<name>", the battle's tick count (the plugin's block v3), the next 2 pass_dump frames into
// <pass_dump::Root()>\<name>\ (ArmNow), a helper recording (renodx_record_now next to the add-on: the recorder build's
// marker, only while the helper runs), the game's bookmark file copied into <name>\bookmark\ 2 s after the press and,
// once the frames and the recording ended, <name>\spot.json. renodx_spot_now next to the exe (a restore runner's, read
// every 60 presents) saves one without a key (slot r). <name> = <RENODX_TW_SPOT_TAG>_s<slot>_<HHMMSS>.
// One spot at a time; a key slot once per session (the game overwrites its bookmark on every press, also a refused one:
// the spot keeps its own copy). Unset: Install registers nothing and the row stays hidden.
namespace twattila::spot {

namespace internal {

constexpr uint64_t POLL_PRESENTS = 60;
// The speed's shortest window: at 200 fps 60 presents are 0.3 s (3 ticks), where one tick off is 33 %.
constexpr uint64_t SPEED_WINDOW_MS = 1000;
// The game saves its bookmark on the same press, maybe a frame before this add-on sees it.
constexpr auto BOOKMARK_SLACK = std::chrono::seconds(2);
// The camera between the press and the end: still within the restore's tolerance.
constexpr float STILL_METRES = 0.0050002034f;
constexpr float STILL_DEGREES = 0.019999456f;
// A spot on disk: the pass dump (<= 7.6 GB) and the helper's recording (~7.5 GB), above pass_dump's own floor.
constexpr uint64_t SPOT_BYTES = uint64_t{16} << 30;
constexpr const wchar_t* SPOT_MARKER = L"renodx_spot_now";
constexpr const wchar_t* RECORD_MARKER = L"renodx_record_now";
constexpr const char* IDLE_TEXT = "Pause, then Shift+F9 saves this view.";
// The bookmark half of a spot saved without a key (renodx_spot_now): the game saved no bookmark.
constexpr const char* NO_KEY = "not asked (no key)";
// Block v3's battle_tick (the plugin's part E1, spot.md section 2: the battle's tick count, 10 a second, 0 = none yet),
// read only when `version >= 3 && bytes >= BlockBytes(3)` (plugin_block.h's append rule). E1 is not in plugin_block.h
// yet: these are its numbers (offsetof(Block, battle_tick), BlockBytes(3)); with E1 in, its names replace them.
constexpr size_t BATTLE_TICK_OFFSET = 216;
constexpr uint32_t BLOCK_V3_BYTES = 224;

// The battle's tick count from the plugin's block (`block`: its first bytes; nullptr: no plugin); none from a v1 / v2
// or short block, or before the first tick.
inline std::optional<uint32_t> BlockTick(const uint8_t* block) {
  if (block == nullptr) return std::nullopt;
  std::array<uint32_t, 2> header = {};  // version, bytes
  std::memcpy(header.data(), block, sizeof(header));
  if (header[0] < 3 || header[1] < BLOCK_V3_BYTES) return std::nullopt;
  const uint32_t tick =
      reinterpret_cast<const std::atomic<uint32_t>*>(block + BATTLE_TICK_OFFSET)->load(std::memory_order_relaxed);
  if (tick == 0) return std::nullopt;
  return tick;
}

// The spot being saved; each half's answer: empty while waiting, "ok", or why not.
struct Saving {
  std::string name;
  std::string slot;
  std::string local_time;
  uint64_t pressed_ms = 0;
  std::filesystem::file_time_type pressed_file_time;
  uint64_t pressed_present = 0;
  uint32_t width = 0;
  uint32_t height = 0;
  // The 3D image's (DLSS below the display: its render size; the jitter's pixels).
  std::array<uint32_t, 2> render_size = {};
  pass_dump::CameraSnapshot camera;
  std::optional<uint32_t> tick;  // the count at the press (paused: the count at the pause)
  double speed = 0.;             // ticks a second / 10 at the press (0: not known)
  std::string pass_dump;
  std::string helper;
  std::string helper_recording;
  std::string bookmark;  // the bookmark half: copied at the first poll BOOKMARK_SLACK after the press (or at the end)
  std::filesystem::path bookmark_path;
};

// reshade_present and the overlay that draws the row run on one thread (ReShade's runtime::on_present): no lock.
struct State {
  bool on = false;
  std::filesystem::path root;         // pass_dump's folder
  std::filesystem::path record_root;  // RENODX_TW_RECORD (relative: the helper's folder, as the helper reads it)
  std::filesystem::path bookmarks;    // the test home's camera bookmarks folder (ATTILA_TEST_HOME)
  std::filesystem::path exe_folder;
  HMODULE addon = nullptr;
  std::filesystem::path addon_path;  // its folder is the helper's: the recorder marker goes there
  std::string tag = "spot";
  uint64_t wait_ms = 180000;
  bool (*helper_running)() = nullptr;
  const uint8_t* (*plugin_block)() = nullptr;
  // The dump folder's free bytes (0: not known); a test sets its own.
  uintmax_t (*free_bytes)(const std::filesystem::path&) = [](const std::filesystem::path& folder) -> uintmax_t {
    std::error_code space_error;
    const auto space = std::filesystem::space(folder, space_error);
    return (space_error ? 0 : space.available);
  };
  uint64_t presents = 0;
  // The speed: ticks a second over the last window (polls SPEED_WINDOW_MS or more apart) whose neighbours moved too (a
  // window holding a pause or its end is partial; 0: not known). The last two windows: moved, and the later one's rate.
  uint32_t speed_tick = 0;
  uint64_t speed_ms = 0;
  std::array<bool, 2> speed_moved = {};
  double speed_rate = 0.;
  double ticks_per_second = 0.;
  std::array<std::string, 4> slots;  // the spot each key slot saved
  bool saving = false;
  Saving spot;
  renodx::utils::settings::Setting* row = nullptr;
};
static State state;

// A path as UTF-8 (path::string() throws on a name outside the code page).
inline std::string Utf8(const std::filesystem::path& path) {
  const std::u8string text = path.u8string();
  return {text.begin(), text.end()};
}

inline void OnReshadePresent(reshade::api::effect_runtime* runtime) {
  using pass_dump::Quoted;
  ++state.presents;
  const auto show = [](const std::string& text) {
    state.row->label = text;
    renodx::utils::log::i(std::format("[Total War] spot: {}", text));
  };
  // Each entry of `folder`, without exceptions (a ReShade callback).
  const auto each_entry = [](const std::filesystem::path& folder, const auto& visit) {
    std::error_code walk_error;
    for (std::filesystem::directory_iterator entry(folder, walk_error), end; !walk_error && entry != end;
         entry.increment(walk_error)) {
      visit(*entry);
    }
  };
  // (0) refused without a camera (the camera and every dumped frame come only from the add-on's screen-space passes),
  // without the disk room, on a name already used; (1) the screenshot; (2) the dump armed; (3) the helper's marker;
  // (4) the camera kept for the end's check.
  const auto press = [&](const std::string& slot, int key_slot) {
    if (state.saving) {
      show(std::format("Busy: {} is saving.", state.spot.name));
      return;
    }
    if (key_slot >= 0 && !state.slots[key_slot].empty()) {
      show(std::format("Slot F{} is used by {}: use another of Shift+F9 to F12.", 9 + key_slot,
                       state.slots[key_slot]));
      return;
    }
    pass_dump::CameraSnapshot camera;
    if (!pass_dump::LastCamera(&camera)) {
      show("Not saved: no own screen-space pass ran (Screen-Space Shadows, AO or Reflections must be on).");
      return;
    }
    if (const uintmax_t free_bytes = state.free_bytes(state.root); free_bytes < pass_dump::FREE_DISK_BYTES + SPOT_BYTES) {
      show(std::format("Not saved: {} GB free (needs {}).", free_bytes >> 30, (pass_dump::FREE_DISK_BYTES + SPOT_BYTES) >> 30));
      return;
    }
    SYSTEMTIME now = {};
    GetLocalTime(&now);
    const std::string name =
        std::format("{}_s{}_{:02}{:02}{:02}", state.tag, slot, now.wHour, now.wMinute, now.wSecond);
    // Another day's spot of that name: its frames would count.
    if (std::error_code exists_error; std::filesystem::exists(state.root / name, exists_error)) {
      show(std::format("Not saved: {} is there already.", name));
      return;
    }
    runtime->save_screenshot(std::format("spot_{}", name).c_str());
    pass_dump::ArmNow(std::format("2 {}", name));
    std::string helper;
    if (state.record_root.empty()) {
      helper = "RENODX_TW_RECORD is not set";
    } else if (state.helper_running == nullptr || !state.helper_running()) {
      helper = "not running";
    } else if (!std::ofstream(state.addon_path.parent_path() / RECORD_MARKER, std::ios::binary | std::ios::trunc)) {
      helper = "renodx_record_now not written";
    }
    uint32_t width = 0;
    uint32_t height = 0;
    runtime->get_screenshot_width_and_height(&width, &height);
    const uint32_t render_width = frame_history::render_width.load();
    const uint32_t render_height = frame_history::render_height.load();
    state.spot = {
        .name = name,
        .slot = slot,
        .local_time = std::format("{}-{:02}-{:02} {:02}:{:02}:{:02}", now.wYear, now.wMonth, now.wDay, now.wHour,
                                  now.wMinute, now.wSecond),
        .pressed_ms = GetTickCount64(),
        .pressed_file_time = std::filesystem::file_time_type::clock::now(),
        .pressed_present = state.presents,
        .width = width,
        .height = height,
        .render_size = {(render_width == 0 ? width : render_width), (render_height == 0 ? height : render_height)},
        .camera = camera,
        .tick = BlockTick(state.plugin_block()),
        .speed = state.ticks_per_second / 10.,
        .helper = helper,
    };
    if (key_slot >= 0) {
      state.slots[key_slot] = name;
    }
    state.saving = true;
    show(std::format("Saving {}...", name));
  };
  for (int key_slot = 0; key_slot < 4; ++key_slot) {
    if (runtime->is_key_pressed(VK_F9 + key_slot) && runtime->is_key_down(VK_SHIFT)) {
      press(std::to_string(key_slot), key_slot);
    }
  }
  if (state.presents % POLL_PRESENTS != 0) return;
  const uint64_t now_ms = GetTickCount64();
  // A poll before SPEED_WINDOW_MS keeps the window open.
  if (const auto tick = BlockTick(state.plugin_block()); tick && now_ms - state.speed_ms >= SPEED_WINDOW_MS) {
    // A count that went back (a new battle) is no window.
    const bool moved = state.speed_tick != 0 && *tick > state.speed_tick;
    if (state.speed_moved[0] && state.speed_moved[1] && moved) {
      state.ticks_per_second = state.speed_rate;
    }
    state.speed_moved = {state.speed_moved[1], moved};
    state.speed_rate =
        (moved ? (*tick - state.speed_tick) * 1000. / static_cast<double>(now_ms - state.speed_ms) : 0.);
    state.speed_tick = *tick;
    state.speed_ms = now_ms;
  }
  std::error_code error;
  if (std::filesystem::remove(state.exe_folder / SPOT_MARKER, error)) {
    press("r", -1);
  }
  if (!state.saving) return;

  // The end of a save: file checks only, every 60 presents. A pass_dump frame skipped for video memory is retried each
  // present: only the wait ends it.
  auto& spot = state.spot;
  const std::filesystem::path folder = state.root / spot.name;
  // The marker's press comes after now_ms: a difference would wrap.
  const bool late = now_ms >= spot.pressed_ms + state.wait_ms;
  if (spot.pass_dump.empty()) {
    int done = 0;
    each_entry(folder, [&](const std::filesystem::directory_entry& entry) {
      if (std::filesystem::exists(entry.path() / "done.txt", error)) {
        ++done;
      }
    });
    if (done >= 2) {
      spot.pass_dump = "ok";
    } else if (late) {
      spot.pass_dump = std::format("{} of 2 frames written in {} s (ReShade.log's pass_dump lines say why)", done,
                                   state.wait_ms / 1000);
    }
  }
  if (spot.helper.empty()) {
    // The newest recording completed after the press.
    std::filesystem::file_time_type newest = spot.pressed_file_time;
    each_entry(state.record_root, [&](const std::filesystem::directory_entry& entry) {
      if (const auto written = std::filesystem::last_write_time(entry.path() / "complete.txt", error);
          !error && written >= newest) {
        newest = written;
        spot.helper = "ok";
        spot.helper_recording = Utf8(entry.path().filename());
      }
    });
    if (spot.helper.empty() && late) {
      // A marker the helper never took would record during the next load.
      const bool removed = std::filesystem::remove(state.addon_path.parent_path() / RECORD_MARKER, error);
      spot.helper =
          std::format("no recording in {} s{}", state.wait_ms / 1000, (removed ? " (renodx_record_now deleted)" : ""));
    }
  }
  // The game's bookmark file written at the press (the newest), copied at the first poll BOOKMARK_SLACK after it (or at
  // the end): any later press, a refused one too, overwrites the game's file.
  const bool ending = !spot.pass_dump.empty() && !spot.helper.empty();
  if (spot.bookmark.empty()
      && (ending || std::filesystem::file_time_type::clock::now() >= spot.pressed_file_time + BOOKMARK_SLACK)) {
    if (spot.slot == "r") {
      spot.bookmark = NO_KEY;
    } else if (state.bookmarks.empty()) {
      spot.bookmark = "ATTILA_TEST_HOME is not set";
    } else {
      std::filesystem::file_time_type newest = spot.pressed_file_time - BOOKMARK_SLACK;
      each_entry(state.bookmarks, [&](const std::filesystem::directory_entry& entry) {
        if (const auto written = entry.last_write_time(error); entry.is_regular_file(error) && written >= newest) {
          newest = written;
          spot.bookmark_path = entry.path();
        }
      });
      if (!spot.bookmark_path.empty()) {
        std::error_code copy_error;
        std::filesystem::create_directories(folder / "bookmark", copy_error);
        std::filesystem::copy_file(spot.bookmark_path, folder / "bookmark" / spot.bookmark_path.filename(),
                                   std::filesystem::copy_options::overwrite_existing, copy_error);
        spot.bookmark = (copy_error ? std::format("not copied ({})", copy_error.message()) : std::string("ok"));
      } else if (ending) {
        spot.bookmark = "no bookmark file written after the press";
      }
    }
  }
  if (!ending) return;
  pass_dump::CameraSnapshot end_camera;
  pass_dump::LastCamera(&end_camera);
  const float yaw_change = std::abs(end_camera.yaw - spot.camera.yaw);
  const bool still = std::abs(end_camera.position[0] - spot.camera.position[0]) <= STILL_METRES
                     && std::abs(end_camera.position[1] - spot.camera.position[1]) <= STILL_METRES
                     && std::abs(end_camera.position[2] - spot.camera.position[2]) <= STILL_METRES
                     && std::min(yaw_change, 360.f - yaw_change) <= STILL_DEGREES
                     && std::abs(end_camera.pitch - spot.camera.pitch) <= STILL_DEGREES;
  const std::string camera_half = (still ? "ok" : "the camera moved while saving");

  // spot.json: the camera words exact (the 68 floats' bits), every setting, each half's answer.
  const auto camera_json = [](const pass_dump::CameraSnapshot& camera) {
    std::string words;
    for (const float constant : camera.constants) {
      words += std::format("{}\"{:08x}\"", (words.empty() ? "" : ","), std::bit_cast<uint32_t>(constant));
    }
    return std::format(R"({{"present":{},"yaw":{},"pitch":{},"position":[{},{},{}],"words":[{}]}})", camera.present,
                       camera.yaw, camera.pitch, camera.position[0], camera.position[1], camera.position[2], words);
  };
  const auto quoted_or_null = [](const std::string& text) {
    return (text.empty() ? std::string("null") : Quoted(text));
  };
  std::string render_scale = "null";
  if (renodx::utils::settings::settings != nullptr) {
    for (const auto* setting : *renodx::utils::settings::settings) {
      if (setting->key == "AntiAliasingRenderScale") {
        render_scale = std::format("{}", setting->GetValue());
      }
    }
  }
  const auto version = ModuleFileVersion(state.addon);
  WIN32_FILE_ATTRIBUTE_DATA addon_file = {};
  SYSTEMTIME addon_written = {};
  if (GetFileAttributesExW(state.addon_path.c_str(), GetFileExInfoStandard, &addon_file)) {
    FileTimeToSystemTime(&addon_file.ftLastWriteTime, &addon_written);
  }
  const std::string json = std::format(
      "{{\"version\":1,\"name\":{},\"slot\":{},\"tag\":{},\"local_time\":{},\"pressed_present\":{},\n"
      "\"addon\":{{\"file_version\":{},\"written_utc\":\"{}-{:02}-{:02} {:02}:{:02}:{:02}\",\"bytes\":{}}},\n"
      "\"resolution\":[{},{}],\"render_size\":[{},{}],\"render_scale\":{},\n\"settings\":{{{}}},\n"
      "\"camera\":{{\"press\":{},\n\"end\":{}}},\n\"tick\":{},\"speed\":{},\n"
      "\"session\":{{\"nrd_fixed_ms\":{},\"pass_dump_events\":true}},\n"
      "\"halves\":{{\"pass_dump\":{},\"helper\":{},\"bookmark\":{},\"camera\":{}}},"
      "\"helper_recording\":{},\"bookmark_file\":{}}}\n",
      Quoted(spot.name), Quoted(spot.slot), Quoted(state.tag), Quoted(spot.local_time), spot.pressed_present,
      (version ? std::format("\"{}.{}.{}.{}\"", (*version)[0], (*version)[1], (*version)[2], (*version)[3])
               : std::string("null")),
      addon_written.wYear, addon_written.wMonth, addon_written.wDay, addon_written.wHour, addon_written.wMinute,
      addon_written.wSecond, (uint64_t{addon_file.nFileSizeHigh} << 32) | addon_file.nFileSizeLow,
      spot.width, spot.height, spot.render_size[0], spot.render_size[1], render_scale,
      pass_dump::SettingsJson(), camera_json(spot.camera), camera_json(end_camera),
      (spot.tick ? std::format("{}", *spot.tick) : std::string("null")),
      (spot.speed > 0. ? std::format("{:.2f}", spot.speed) : std::string("null")),
      (state.record_root.empty() ? "null" : "16.66"), Quoted(spot.pass_dump), Quoted(spot.helper),
      Quoted(spot.bookmark), Quoted(camera_half), quoted_or_null(spot.helper_recording),
      quoted_or_null(Utf8(spot.bookmark_path.filename())));
  error.clear();
  std::filesystem::create_directories(folder, error);
  const bool written =
      static_cast<bool>(std::ofstream(folder / "spot.json.tmp", std::ios::binary | std::ios::trunc) << json);
  std::filesystem::rename(folder / "spot.json.tmp", folder / "spot.json", error);
  state.saving = false;

  std::string missing;
  for (const auto& [half, answer] : {std::pair<const char*, std::string>{"helper recording", spot.helper},
                                     std::pair<const char*, std::string>{"bookmark", spot.bookmark},
                                     std::pair<const char*, std::string>{"still camera", camera_half}}) {
    if (answer != "ok" && answer != NO_KEY) {
      missing += std::format("{}{}: {}", (missing.empty() ? "" : "; "), half, answer);
    }
  }
  if (!written || error) {
    show(std::format("Not saved: {} not written.", Utf8(folder / "spot.json")));
  } else if (spot.pass_dump != "ok") {
    // A void spot: its key may save again (the game's bookmark it overwrites belongs to no spot).
    std::ranges::replace(state.slots, spot.name, std::string());
    show(std::format("Not saved: pass dump: {}.", spot.pass_dump));
  } else if (missing.empty()) {
    show(std::format("Saved {}.", spot.name));
  } else {
    show(std::format("Saved {} without {}.", spot.name, missing));
  }
}

}  // namespace internal

// The Spot row (section Test): its text is the save's state. Hidden unless Install found RENODX_TW_SPOT.
inline renodx::utils::settings::Setting* Row() {
  internal::state.row = new renodx::utils::settings::Setting{
      .value_type = renodx::utils::settings::SettingValueType::TEXT,
      .label = internal::IDLE_TEXT,
      .section = "Test",
      .tooltip = "Pause with P, then press Shift+F9. Shift+F10 to F12 save more views in this battle.",
      .is_visible = [] { return internal::state.on; },
  };
  return internal::state.row;
}

// After Row and test_hooks::Install (renodx_test_hooks.txt's lines are in the environment then). `helper_running`: the
// helper process is alive (its recorder takes the marker). `plugin_block`: the 64-bit plugin's block once ready, else
// nullptr (spot.json's tick and speed).
inline void Install(bool (*helper_running)(), const uint8_t* (*plugin_block)()) {
  using internal::state;
  if (GetEnvironmentVariableW(L"RENODX_TW_SPOT", nullptr, 0) <= 1) return;
  state.root = pass_dump::Root();
  if (state.root.empty()) {
    renodx::utils::log::w(
        "[Total War] spot: RENODX_TW_SPOT is set, but pass_dump is off (RENODX_TW_PASS_DUMP must be set when the game "
        "starts): no spots.");
    return;
  }
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(&state), &state.addon)) {
    renodx::utils::log::w("[Total War] spot: the add-on's own module not found: no spots.");
    return;
  }
  const auto path = [](const wchar_t* name) {
    std::wstring value(GetEnvironmentVariableW(name, nullptr, 0), L'\0');
    value.resize(GetEnvironmentVariableW(name, value.data(), static_cast<DWORD>(value.size())));
    return std::filesystem::path(value);
  };
  std::wstring exe(32768, L'\0');
  exe.resize(GetModuleFileNameW(nullptr, exe.data(), static_cast<DWORD>(exe.size())));
  std::wstring addon_path(32768, L'\0');
  addon_path.resize(GetModuleFileNameW(state.addon, addon_path.data(), static_cast<DWORD>(addon_path.size())));
  state.exe_folder = std::filesystem::path(exe).parent_path();
  state.addon_path = addon_path;
  state.record_root = path(L"RENODX_TW_RECORD");
  if (!state.record_root.empty() && state.record_root.is_relative()) {
    state.record_root = state.addon_path.parent_path() / state.record_root;
  }
  if (const std::filesystem::path home = path(L"ATTILA_TEST_HOME"); !home.empty()) {
    state.bookmarks = home / ".Creative Assembly" / "Attila" / "camera bookmarks";
  }
  // pass_dump's label rule: plain characters only.
  if (const std::string tag = internal::Utf8(path(L"RENODX_TW_SPOT_TAG")); !tag.empty()) {
    state.tag = tag;
    std::ranges::replace_if(state.tag, [](char character) { return !pass_dump::IsPlain(character); }, '_');
  }
  state.helper_running = helper_running;
  state.plugin_block = plugin_block;
  // A marker a last run left would save a spot at once.
  std::error_code ignored;
  std::filesystem::remove(state.exe_folder / internal::SPOT_MARKER, ignored);
  state.on = true;
  reshade::register_event<reshade::addon_event::reshade_present>(internal::OnReshadePresent);
  renodx::utils::log::i(std::format(
      "[Total War] spot: on (tag {}): spots into {}, recordings {}, bookmarks {}", state.tag, internal::Utf8(state.root),
      (state.record_root.empty() ? std::string("off") : internal::Utf8(state.record_root)),
      (state.bookmarks.empty() ? std::string("not checked") : internal::Utf8(state.bookmarks))));
}

inline void Uninstall() {
  if (!internal::state.on) return;
  reshade::unregister_event<reshade::addon_event::reshade_present>(internal::OnReshadePresent);
  internal::state.on = false;
}

}  // namespace twattila::spot
