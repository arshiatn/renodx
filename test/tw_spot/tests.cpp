// twattila/spot.hpp, the test sessions' "save this spot" (d_spot_capture_1204.md A1 / A2, gate G-A0 (a)):
// - off: without RENODX_TW_SPOT nothing is registered, the Spot row stays hidden, no file is made; with it but pass_dump
//   off, nothing either; with both, one reshade_present registration;
// - a press: Shift+F9..F12 only (F9 alone nothing); refused without a camera (not saved, the slot stays free); the
//   screenshot "spot_<name>", pass_dump armed with "2 <name>", renodx_record_now next to the add-on while the helper runs;
// - the end, every 60 presents: both frames' done.txt, a complete.txt newer than the press, a bookmark file written after
//   it, the camera still; spot.json parses with its settings, camera words and halves; the row's words for each case:
//   saved, saved without a half (an unfinished recording, an old bookmark, a moved camera, no helper), not saved (one
//   of two frames: the slot free again), busy, a used slot; renodx_spot_now's spot (slot r, no bookmark asked);
// - the bookmark file copied into the spot 2 s after the press: the game's overwrite on a refused press leaves the copy;
// - spot.json's speed: windows of 1 s or more, the last one whose neighbours both moved;
// - the still-camera limits (at the limits still, past them moved, the yaw across 180 still);
// - A2's decode: a camera buffer through pass_dump's Camera and Present (D3D11): LastCamera holds its bits and decode.
// Each of the design's A mutants fails here (run.ps1 -Mutants).
#include <windows.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

#include "src/games/twattila/spot.hpp"

#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (false)
#define UNEXPECTED { throw std::logic_error("unexpected mock call"); }

extern "C" __declspec(dllexport) const char* const NAME = "tw_spot";

static std::vector<std::string> logged;
static int present_registrations = 0;
static void (*registered_present)(reshade::api::effect_runtime*) = nullptr;

extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { logged.emplace_back(message); }
__declspec(dllexport) void ReShadeRegisterEvent(reshade::addon_event event, void* callback) {
  if (event == reshade::addon_event::reshade_present) {
    ++present_registrations;
    registered_present = reinterpret_cast<void (*)(reshade::api::effect_runtime*)>(callback);
  }
}
__declspec(dllexport) void ReShadeUnregisterEvent(reshade::addon_event event, void*) {
  if (event == reshade::addon_event::reshade_present) {
    --present_registrations;
  }
}
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t*) { return false; }
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
}

namespace mock {
using namespace reshade::api;

// The spot uses the keys, the screenshot and its size only.
struct Runtime : effect_runtime {
  std::set<uint32_t> down;
  std::set<uint32_t> pressed;
  std::vector<std::string> screenshots;
  // A save takes time in the game: the tick count moves on before the press is stamped.
  void save_screenshot(const char* postfix = nullptr) override {
    screenshots.emplace_back(postfix == nullptr ? "" : postfix);
    Sleep(40);
  }
  void get_screenshot_width_and_height(uint32_t* out_width, uint32_t* out_height) const override {
    *out_width = 3840;
    *out_height = 2160;
  }
  bool is_key_down(uint32_t keycode) const override { return down.contains(keycode); }
  bool is_key_pressed(uint32_t keycode) const override { return pressed.contains(keycode); }
  device* get_device() override UNEXPECTED
  uint64_t get_native() const override UNEXPECTED
  void get_private_data(const uint8_t guid[16], uint64_t* data) const override UNEXPECTED
  void set_private_data(const uint8_t guid[16], const uint64_t data) override UNEXPECTED
  void* get_hwnd() const override UNEXPECTED
  resource get_back_buffer(uint32_t index) override UNEXPECTED
  uint32_t get_back_buffer_count() const override UNEXPECTED
  uint32_t get_current_back_buffer_index() const override UNEXPECTED
  command_queue* get_command_queue() override UNEXPECTED
  void render_effects(command_list* cmd_list, resource_view rtv, resource_view rtv_srgb) override UNEXPECTED
  bool capture_screenshot(void* pixels) override UNEXPECTED
  bool is_key_released(uint32_t keycode) const override UNEXPECTED
  bool is_mouse_button_down(uint32_t button) const override UNEXPECTED
  bool is_mouse_button_pressed(uint32_t button) const override UNEXPECTED
  bool is_mouse_button_released(uint32_t button) const override UNEXPECTED
  void get_mouse_cursor_position(uint32_t* out_x, uint32_t* out_y, int16_t* out_wheel_delta = nullptr) const override UNEXPECTED
  void enumerate_uniform_variables(const char* effect_name, void (*callback)(effect_runtime* runtime, effect_uniform_variable variable, void* user_data), void* user_data) override UNEXPECTED
  effect_uniform_variable find_uniform_variable(const char* effect_name, const char* variable_name) const override UNEXPECTED
  void get_uniform_variable_type(effect_uniform_variable variable, format* out_base_type, uint32_t* out_rows = nullptr, uint32_t* out_columns = nullptr, uint32_t* out_array_length = nullptr) const override UNEXPECTED
  void get_uniform_variable_name(effect_uniform_variable variable, char* name, size_t* name_size) const override UNEXPECTED
  bool get_annotation_bool_from_uniform_variable(effect_uniform_variable variable, const char* name, bool* values, size_t count, size_t array_index = 0) const override UNEXPECTED
  bool get_annotation_float_from_uniform_variable(effect_uniform_variable variable, const char* name, float* values, size_t count, size_t array_index = 0) const override UNEXPECTED
  bool get_annotation_int_from_uniform_variable(effect_uniform_variable variable, const char* name, int32_t* values, size_t count, size_t array_index = 0) const override UNEXPECTED
  bool get_annotation_uint_from_uniform_variable(effect_uniform_variable variable, const char* name, uint32_t* values, size_t count, size_t array_index = 0) const override UNEXPECTED
  bool get_annotation_string_from_uniform_variable(effect_uniform_variable variable, const char* name, char* value, size_t* value_size) const override UNEXPECTED
  void get_uniform_value_bool(effect_uniform_variable variable, bool* values, size_t count, size_t array_index = 0) const override UNEXPECTED
  void get_uniform_value_float(effect_uniform_variable variable, float* values, size_t count, size_t array_index = 0) const override UNEXPECTED
  void get_uniform_value_int(effect_uniform_variable variable, int32_t* values, size_t count, size_t array_index = 0) const override UNEXPECTED
  void get_uniform_value_uint(effect_uniform_variable variable, uint32_t* values, size_t count, size_t array_index = 0) const override UNEXPECTED
  void set_uniform_value_bool(effect_uniform_variable variable, const bool* values, size_t count, size_t array_index = 0) override UNEXPECTED
  void set_uniform_value_float(effect_uniform_variable variable, const float* values, size_t count, size_t array_index = 0) override UNEXPECTED
  void set_uniform_value_int(effect_uniform_variable variable, const int32_t* values, size_t count, size_t array_index = 0) override UNEXPECTED
  void set_uniform_value_uint(effect_uniform_variable variable, const uint32_t* values, size_t count, size_t array_index = 0) override UNEXPECTED
  void enumerate_texture_variables(const char* effect_name, void (*callback)(effect_runtime* runtime, effect_texture_variable variable, void* user_data), void* user_data) override UNEXPECTED
  effect_texture_variable find_texture_variable(const char* effect_name, const char* variable_name) const override UNEXPECTED
  void get_texture_variable_name(effect_texture_variable variable, char* name, size_t* name_size) const override UNEXPECTED
  bool get_annotation_bool_from_texture_variable(effect_texture_variable variable, const char* name, bool* values, size_t count, size_t array_index = 0) const override UNEXPECTED
  bool get_annotation_float_from_texture_variable(effect_texture_variable variable, const char* name, float* values, size_t count, size_t array_index = 0) const override UNEXPECTED
  bool get_annotation_int_from_texture_variable(effect_texture_variable variable, const char* name, int32_t* values, size_t count, size_t array_index = 0) const override UNEXPECTED
  bool get_annotation_uint_from_texture_variable(effect_texture_variable variable, const char* name, uint32_t* values, size_t count, size_t array_index = 0) const override UNEXPECTED
  bool get_annotation_string_from_texture_variable(effect_texture_variable variable, const char* name, char* value, size_t* value_size) const override UNEXPECTED
  void update_texture(effect_texture_variable variable, const uint32_t width, const uint32_t height, const void* pixels) override UNEXPECTED
  void get_texture_binding(effect_texture_variable variable, resource_view* out_srv, resource_view* out_srv_srgb) const override UNEXPECTED
  void update_texture_bindings(const char* semantic, resource_view srv, resource_view srv_srgb) override UNEXPECTED
  void enumerate_techniques(const char* effect_name, void (*callback)(effect_runtime* runtime, effect_technique technique, void* user_data), void* user_data) override UNEXPECTED
  effect_technique find_technique(const char* effect_name, const char* technique_name) override UNEXPECTED
  void get_technique_name(effect_technique technique, char* name, size_t* name_size) const override UNEXPECTED
  bool get_annotation_bool_from_technique(effect_technique technique, const char* name, bool* values, size_t count, size_t array_index = 0) const override UNEXPECTED
  bool get_annotation_float_from_technique(effect_technique technique, const char* name, float* values, size_t count, size_t array_index = 0) const override UNEXPECTED
  bool get_annotation_int_from_technique(effect_technique technique, const char* name, int32_t* values, size_t count, size_t array_index = 0) const override UNEXPECTED
  bool get_annotation_uint_from_technique(effect_technique technique, const char* name, uint32_t* values, size_t count, size_t array_index = 0) const override UNEXPECTED
  bool get_annotation_string_from_technique(effect_technique technique, const char* name, char* value, size_t* value_size) const override UNEXPECTED
  bool get_technique_state(effect_technique technique) const override UNEXPECTED
  void set_technique_state(effect_technique technique, bool enabled) override UNEXPECTED
  bool get_preprocessor_definition(const char* name, char* value, size_t* value_size) const override UNEXPECTED
  void set_preprocessor_definition(const char* name, const char* value) override UNEXPECTED
  void render_technique(effect_technique technique, command_list* cmd_list, resource_view rtv, resource_view rtv_srgb = {0}) override UNEXPECTED
  bool get_effects_state() const override UNEXPECTED
  void set_effects_state(bool enabled) override UNEXPECTED
  void get_current_preset_path(char* path, size_t* path_size) const override UNEXPECTED
  void set_current_preset_path(const char* path) override UNEXPECTED
  void reorder_techniques(size_t count, const effect_technique* techniques) override UNEXPECTED
  void block_input_next_frame() override UNEXPECTED
  uint32_t last_key_pressed() const override UNEXPECTED
  uint32_t last_key_released() const override UNEXPECTED
  void get_uniform_variable_effect_name(effect_uniform_variable variable, char* effect_name, size_t* effect_name_size) const override UNEXPECTED
  void get_texture_variable_effect_name(effect_texture_variable variable, char* effect_name, size_t* effect_name_size) const override UNEXPECTED
  void get_technique_effect_name(effect_technique technique, char* effect_name, size_t* effect_name_size) const override UNEXPECTED
  void save_current_preset() const override UNEXPECTED
  bool get_preprocessor_definition_for_effect(const char* effect_name, const char* name, char* value, size_t* value_size) const override UNEXPECTED
  void set_preprocessor_definition_for_effect(const char* effect_name, const char* name, const char* value) override UNEXPECTED
  bool open_overlay(bool open, input_source source) override UNEXPECTED
  void set_color_space(color_space color_space) override UNEXPECTED
  void reset_uniform_value(effect_uniform_variable variable) override UNEXPECTED
  void reload_effect_next_frame(const char* effect_name) override UNEXPECTED
  void export_current_preset(const char* path) const override UNEXPECTED
};
}  // namespace mock

namespace fs = std::filesystem;
namespace spot = twattila::spot;
namespace pass_dump = twattila::pass_dump;

static float bloom = 0.5f;
static float render_scale = 75.f;  // a percent, as the add-on's row (feature_settings.hpp)
static renodx::utils::settings::Settings rows = {
    new renodx::utils::settings::Setting{.key = "bloom", .binding = &bloom, .default_value = 1.f, .max = 2.f},
    new renodx::utils::settings::Setting{.key = "AntiAliasingRenderScale", .binding = &render_scale, .default_value = 50.f, .max = 100.f},
};
static bool helper_alive = true;
// The plugin's block as spot.hpp reads it: version, bytes, ..., battle_tick at byte 216 (a v2 one until set).
alignas(8) static std::array<uint8_t, 232> block = {};
static void SetBlock(uint32_t version, uint32_t bytes, uint32_t tick) {
  std::memcpy(block.data(), &version, 4);
  std::memcpy(block.data() + 4, &bytes, 4);
  std::memcpy(block.data() + spot::internal::BATTLE_TICK_OFFSET, &tick, 4);
}

static std::vector<std::string> Files(const fs::path& folder) {
  std::vector<std::string> names;
  for (const auto& entry : fs::recursive_directory_iterator(folder)) names.push_back(entry.path().string());
  return names;
}

static void Touch(const fs::path& path, const char* text = "x") {
  fs::create_directories(path.parent_path());
  std::ofstream(path, std::ios::binary | std::ios::trunc) << text;
}

static std::string Text(const fs::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

int main() {
  std::wstring exe(MAX_PATH, L'\0');
  exe.resize(GetModuleFileNameW(nullptr, exe.data(), MAX_PATH));
  const fs::path exe_folder = fs::path(exe).parent_path();
  const fs::path folder = exe_folder / "spot_test";
  fs::remove_all(folder);
  fs::create_directories(folder);
  fs::remove(exe_folder / L"renodx_record_now");
  fs::remove(exe_folder / L"renodx_spot_now");
  const fs::path root = folder / "dumps";
  const fs::path record = folder / "recordings";
  const fs::path bookmarks = folder / "home" / ".Creative Assembly" / "Attila" / "camera bookmarks";
  fs::create_directories(record);
  fs::create_directories(bookmarks);
  renodx::utils::settings::settings = &rows;
  rows[0]->Set(0.5f);
  rows[1]->Set(75.f);
  for (const char* name : {"RENODX_TW_SPOT", "RENODX_TW_PASS_DUMP", "RENODX_TW_RECORD", "ATTILA_TEST_HOME", "RENODX_TW_SPOT_TAG"}) {
    SetEnvironmentVariableA(name, nullptr);
  }
  auto* row = spot::Row();
  mock::Runtime runtime;
  const auto present = [&](int count) {
    for (int index = 0; index < count; ++index) {
      registered_present(&runtime);
      runtime.pressed.clear();
    }
  };
  // Shift + F9 .. F12 (`slot` 0 .. 3); without Shift only the F key.
  const auto press = [&](int slot, bool shift = true) {
    runtime.down.clear();
    if (shift) {
      runtime.down.insert(VK_SHIFT);
    }
    runtime.pressed.insert(VK_F9 + slot);
    present(1);
    runtime.down.clear();
  };
  // To the next poll (every 60 presents).
  const auto poll = [&] { present(static_cast<int>(spot::internal::POLL_PRESENTS - (spot::internal::state.presents % spot::internal::POLL_PRESENTS))); };
  const auto frames = [&](const std::string& name, int done) {
    Sleep(30);
    for (int index = 0; index < 2; ++index) {
      fs::create_directories(root / name / std::format("frame_{}", 100 + index));
      if (index < done) Touch(root / name / std::format("frame_{}", 100 + index) / "done.txt");
    }
  };

  // RENODX_TW_SPOT set, pass_dump off: nothing.
  SetEnvironmentVariableA("RENODX_TW_SPOT", "1");
  spot::Install([] { return helper_alive; }, []() -> const uint8_t* { return block.data(); });
  CHECK(present_registrations == 0);
  CHECK(!row->is_visible());
  CHECK(!logged.empty() && logged.back().find("pass_dump is off") != std::string::npos);
  // G-A0 (a): pass_dump on, RENODX_TW_SPOT unset: nothing registered, the row hidden, no file made.
  SetEnvironmentVariableA("RENODX_TW_SPOT", nullptr);
  SetEnvironmentVariableW(L"RENODX_TW_PASS_DUMP", root.c_str());
  SetEnvironmentVariableW(L"RENODX_TW_RECORD", record.c_str());
  SetEnvironmentVariableW(L"ATTILA_TEST_HOME", (folder / "home").c_str());
  SetEnvironmentVariableA("RENODX_TW_SPOT_TAG", "night1.replay");
  pass_dump::internal::Start(root);
  const auto before = Files(exe_folder);
  spot::Install([] { return helper_alive; }, []() -> const uint8_t* { return block.data(); });
  CHECK(present_registrations == 0);
  CHECK(!row->is_visible());
  CHECK(Files(exe_folder) == before);
  // On: one registration.
  SetEnvironmentVariableA("RENODX_TW_SPOT", "1");
  spot::Install([] { return helper_alive; }, []() -> const uint8_t* { return block.data(); });
  CHECK(present_registrations == 1);
  CHECK(row->is_visible());
  CHECK(row->label == "Pause, then Shift+F9 saves this view.");
  CHECK(spot::internal::state.tag == "night1_replay");

  // F9 without Shift: nothing. Shift+F9 without a camera: not saved, the slot stays free.
  press(0, false);
  CHECK(runtime.screenshots.empty());
  CHECK(row->label == "Pause, then Shift+F9 saves this view.");
  press(0);
  CHECK(runtime.screenshots.empty());
  CHECK(row->label == "Not saved: no own screen-space pass ran (Screen-Space Shadows, AO or Reflections must be on).");
  CHECK(spot::internal::state.slots[0].empty());

  // A full spot (slot 0), DLSS drawing at 75 % (frame_history's render size).
  twattila::frame_history::render_width = 2880;
  twattila::frame_history::render_height = 1620;
  pass_dump::CameraSnapshot camera = {.present = 30, .yaw = 12.5f, .pitch = -38.f, .position = {1.f, 85.25f, -3.f}};
  for (size_t index = 0; index < camera.constants.size(); ++index) camera.constants[index] = static_cast<float>(index);
  camera.constants[0] = 1.f;
  pass_dump::internal::state.last_camera = camera;
  // S6: one byte under pass_dump's floor + a spot: not saved, nothing made, the slot stays free; at the limit: saved (and
  // from here on: the test's spots never depend on this PC's free space).
  spot::internal::state.free_bytes = [](const fs::path&) -> uintmax_t { return pass_dump::FREE_DISK_BYTES + spot::internal::SPOT_BYTES - 1; };
  press(0);
  CHECK(row->label == std::format("Not saved: {} GB free (needs {}).", (pass_dump::FREE_DISK_BYTES + spot::internal::SPOT_BYTES - 1) >> 30, (pass_dump::FREE_DISK_BYTES + spot::internal::SPOT_BYTES) >> 30));
  CHECK(runtime.screenshots.empty() && !spot::internal::state.saving && spot::internal::state.slots[0].empty());
  CHECK(pass_dump::internal::state.armed == 0 && !fs::exists(exe_folder / L"renodx_record_now"));
  spot::internal::state.free_bytes = [](const fs::path&) -> uintmax_t { return pass_dump::FREE_DISK_BYTES + spot::internal::SPOT_BYTES; };
  press(0);
  const std::string first = spot::internal::state.spot.name;
  CHECK(first.starts_with("night1_replay_s0_") && first.size() == std::string("night1_replay_s0_").size() + 6);
  CHECK(runtime.screenshots.size() == 1 && runtime.screenshots[0] == "spot_" + first);
  CHECK(pass_dump::internal::state.label == first);
  CHECK(pass_dump::internal::state.armed == 2);
  CHECK(fs::exists(exe_folder / L"renodx_record_now"));
  CHECK(row->label == std::format("Saving {}...", first));
  // Busy while it saves.
  press(1);
  CHECK(row->label == std::format("Busy: {} is saving.", first));
  CHECK(runtime.screenshots.size() == 1);
  poll();
  CHECK(spot::internal::state.saving);
  // Both frames, then the recording (the helper took the marker) and the bookmark.
  frames(first, 2);
  poll();
  CHECK(spot::internal::state.saving);
  fs::remove(exe_folder / L"renodx_record_now");
  Touch(record / "frame_500" / "complete.txt");
  Touch(bookmarks / "battle_1.bookmarks");
  poll();
  CHECK(!spot::internal::state.saving);
  CHECK(row->label == std::format("Saved {}.", first));
  {
    std::ifstream file(root / first / "spot.json", std::ios::binary);
    CHECK(file);
    // Not const: a missing member reads as null (a failed CHECK), not an assertion.
    auto json = nlohmann::json::parse(std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>()));
    CHECK(json["version"] == 1 && json["name"] == first && json["slot"] == "0" && json["tag"] == "night1_replay");
    CHECK(json["settings"]["bloom"] == 0.5 && json["settings"]["AntiAliasingRenderScale"] == 75 && json["render_scale"] == 75);
    // The jitter's pixels: DLSS's render size (frame_history), not the percent.
    CHECK(json["render_size"][0] == 2880 && json["render_size"][1] == 1620);
    CHECK(json["resolution"][0] == 3840 && json["resolution"][1] == 2160);
    CHECK(json["camera"]["press"]["words"].size() == 68 && json["camera"]["press"]["words"][0] == "3f800000");
    CHECK(json["camera"]["press"]["yaw"] == 12.5 && json["camera"]["end"]["present"] == 30);
    CHECK(json["halves"]["pass_dump"] == "ok" && json["halves"]["helper"] == "ok" && json["halves"]["bookmark"] == "ok" && json["halves"]["camera"] == "ok");
    CHECK(json["helper_recording"] == "frame_500" && json["bookmark_file"] == "battle_1.bookmarks");
    CHECK(json["tick"].is_null() && json["speed"].is_null() && json["session"]["nrd_fixed_ms"] == 16.66 && json["session"]["pass_dump_events"] == true);
  }
  CHECK(Text(root / first / "bookmark" / "battle_1.bookmarks") == "x");
  // The slot is used now. The game overwrites its bookmark on the refused press: the spot's copy stays.
  Touch(bookmarks / "battle_1.bookmarks", "y");
  press(0);
  CHECK(row->label == std::format("Slot F9 is used by {}: use another of Shift+F9 to F12.", first));
  CHECK(runtime.screenshots.size() == 1);
  CHECK(Text(root / first / "bookmark" / "battle_1.bookmarks") == "x");

  // Slot 1: an unfinished recording (no complete.txt) and an old bookmark file: saved without both; the marker deleted.
  Touch(bookmarks / "battle_1.bookmarks");
  fs::last_write_time(bookmarks / "battle_1.bookmarks", fs::file_time_type::clock::now() - std::chrono::hours(1));
  press(1);
  const std::string second = spot::internal::state.spot.name;
  CHECK(fs::exists(exe_folder / L"renodx_record_now"));
  frames(second, 2);
  fs::create_directories(record / "frame_600");
  spot::internal::state.wait_ms = 0;
  poll();
  CHECK(row->label == std::format("Saved {} without helper recording: no recording in 0 s (renodx_record_now deleted); bookmark: no bookmark file written after the press.", second));
  CHECK(!fs::exists(exe_folder / L"renodx_record_now"));

  // Slot 2, no helper: one of two frames written: not saved, the slot free again.
  helper_alive = false;
  press(2);
  const std::string third = spot::internal::state.spot.name;
  CHECK(!fs::exists(exe_folder / L"renodx_record_now"));
  frames(third, 1);
  poll();
  CHECK(row->label == "Not saved: pass dump: 1 of 2 frames written in 0 s (ReShade.log's pass_dump lines say why).");
  CHECK(spot::internal::state.slots[2].empty());
  CHECK(fs::exists(root / third / "spot.json"));

  // Slot 2 again (allowed after "Not saved"), the camera moved while saving.
  spot::internal::state.wait_ms = 180000;
  Sleep(1100);
  press(2);
  const std::string fourth = spot::internal::state.spot.name;
  CHECK(fourth != third && row->label == std::format("Saving {}...", fourth));
  frames(fourth, 2);
  Touch(bookmarks / "battle_1.bookmarks");
  pass_dump::internal::state.last_camera.position[0] += 1.f;
  pass_dump::internal::state.last_camera.present = 90;
  poll();
  CHECK(row->label == std::format("Saved {} without helper recording: not running; still camera: the camera moved while saving.", fourth));

  // renodx_spot_now: slot r, no key, no bookmark asked. Pressed in the poll after its now_ms: still saving at that poll's
  // end (no wrapped wait), the frames counted at the next.
  Touch(exe_folder / L"renodx_spot_now");
  const size_t logged_before_marker = logged.size();
  poll();
  const std::string fifth = spot::internal::state.spot.name;
  CHECK(fifth.starts_with("night1_replay_sr_") && !fs::exists(exe_folder / L"renodx_spot_now"));
  CHECK(spot::internal::state.saving && row->label == std::format("Saving {}...", fifth));
  for (size_t index = logged_before_marker; index < logged.size(); ++index) {
    CHECK(logged[index].find("Not saved") == std::string::npos);
  }
  CHECK(runtime.screenshots.size() == 5);
  frames(fifth, 2);
  poll();
  CHECK(row->label == std::format("Saved {} without helper recording: not running.", fifth));

  // S-A: the bookmark copied at the first poll 2 s after the press; the game's overwrite on a press while busy (the same
  // slot) leaves the copy. The render size not scaled: the screenshot's.
  twattila::frame_history::render_width = 0;
  twattila::frame_history::render_height = 0;
  press(3);
  const std::string sixth = spot::internal::state.spot.name;
  Touch(bookmarks / "battle_3.bookmarks", "a");
  Sleep(2100);
  poll();
  CHECK(spot::internal::state.saving && Text(root / sixth / "bookmark" / "battle_3.bookmarks") == "a");
  Touch(bookmarks / "battle_3.bookmarks", "b");
  press(3);
  CHECK(row->label == std::format("Busy: {} is saving.", sixth));
  frames(sixth, 2);
  poll();
  CHECK(row->label == std::format("Saved {} without helper recording: not running.", sixth));
  CHECK(Text(root / sixth / "bookmark" / "battle_3.bookmarks") == "a");
  {
    std::ifstream file(root / sixth / "spot.json", std::ios::binary);
    auto json = nlohmann::json::parse(std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>()));
    CHECK(json["bookmark_file"] == "battle_3.bookmarks" && json["render_size"][0] == 3840 && json["render_size"][1] == 2160);
  }

  // The still-camera limits (slot r spots, one a second): the camera at the press, then at the end.
  const auto still = [&](const pass_dump::CameraSnapshot& at_press, const pass_dump::CameraSnapshot& at_end) {
    Sleep(1100);
    pass_dump::internal::state.last_camera = at_press;
    Touch(exe_folder / L"renodx_spot_now");
    poll();
    const std::string name = spot::internal::state.spot.name;
    pass_dump::internal::state.last_camera = at_end;
    frames(name, 2);
    poll();
    return row->label == std::format("Saved {} without helper recording: not running.", name);
  };
  pass_dump::CameraSnapshot origin = camera;
  origin.position = {0.f, 0.f, 0.f};
  origin.pitch = 0.f;
  auto moved = origin;
  moved.position[0] = spot::internal::STILL_METRES;
  CHECK(still(origin, moved));
  moved.position[0] = 0.006f;
  CHECK(!still(origin, moved));
  moved = camera;
  moved.position[1] += 0.004f;
  CHECK(still(camera, moved));
  moved = origin;
  moved.pitch = spot::internal::STILL_DEGREES;
  CHECK(still(origin, moved));
  moved.pitch = 0.03f;
  CHECK(!still(origin, moved));
  moved = origin;
  origin.yaw = 179.995f;
  moved.yaw = -179.995f;
  CHECK(still(origin, moved));
  moved.yaw = 179.96f;
  CHECK(!still(origin, moved));

  // The tick: only from a v3 block of 224 bytes or more (a v2 one, a short v3 one: none), 0 = none yet.
  SetBlock(2, 216, 7);
  CHECK(!spot::internal::BlockTick(block.data()) && !spot::internal::BlockTick(nullptr));
  SetBlock(3, 216, 7);
  CHECK(!spot::internal::BlockTick(block.data()));
  SetBlock(3, 224, 0);
  CHECK(!spot::internal::BlockTick(block.data()));
  SetBlock(3, 224, 7);
  CHECK(spot::internal::BlockTick(block.data()) == 7u);
  // spot.json's tick (the count at the press) and speed (speed 1: 11 ticks in 1.1 s): windows of +11, +11, +11, +4
  // (paused in it), +0, +4, +4, +0: 1.0 (the last window whose neighbours both moved), not the paused windows' 0.36.
  // A poll 0.3 s into the third window (+6: high fps, 60 presents in 0.3 s) keeps it open: closed there, its two
  // halves read 2.0 and 0.625.
  SetBlock(3, 224, 100);
  Sleep(1100);
  poll();
  for (const auto [sleep_ms, tick] : std::to_array<std::pair<DWORD, uint32_t>>({{1100, 111}, {1100, 122}, {300, 128},
                                                                                 {800, 133}, {1100, 137}, {1100, 137},
                                                                                 {1100, 141}, {1100, 145}, {1100, 145}})) {
    Sleep(sleep_ms);
    SetBlock(3, 224, tick);
    poll();
  }
  Touch(exe_folder / L"renodx_spot_now");
  poll();
  {
    const std::string name = spot::internal::state.spot.name;
    frames(name, 2);
    poll();
    std::ifstream file(root / name / "spot.json", std::ios::binary);
    auto json = nlohmann::json::parse(std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>()));
    CHECK(json["tick"] == 145);
    CHECK(json["speed"].is_number() && json["speed"] > 0.9 && json["speed"] < 1.1);
  }
  SetBlock(2, 216, 0);

  // A2's decode: c0 the position, c13-c16 inv_view in rows (c16 the translation, c15 forward = yaw 35.26, pitch -30).
  {
    pass_dump::internal::state.armed = 0;
    pass_dump::internal::state.last_camera = {};
    Microsoft::WRL::ComPtr<ID3D11Device> device;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
    CHECK(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                                      context.GetAddressOf())));
    std::array<float, 68> source = {};
    for (size_t index = 0; index < source.size(); ++index) source[index] = (static_cast<float>(index) * 0.25f) + 0.125f;
    const std::array<float, 3> position = {2.f, 90.5f, -7.f};
    for (int axis = 0; axis < 3; ++axis) {
      source[axis] = position[axis];
      source[(16 * 4) + axis] = position[axis];
    }
    source[(15 * 4) + 0] = 0.5f;
    source[(15 * 4) + 1] = -0.5f;
    source[(15 * 4) + 2] = 0.70710678f;
    const D3D11_BUFFER_DESC desc = {.ByteWidth = sizeof(source), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = source.data()};
    Microsoft::WRL::ComPtr<ID3D11Buffer> buffer;
    CHECK(SUCCEEDED(device->CreateBuffer(&desc, &data, buffer.GetAddressOf())));
    pass_dump::internal::camera_due.store(true);
    pass_dump::Camera(context.Get(), buffer.Get());
    pass_dump::CameraSnapshot read;
    for (int tries = 0; tries < 1000 && !pass_dump::LastCamera(&read); ++tries) {
      context->Flush();
      pass_dump::internal::Present(context.Get());
      Sleep(1);
    }
    CHECK(read.present != 0);
    CHECK(std::memcmp(read.constants.data(), source.data(), sizeof(source)) == 0);
    CHECK(read.position == position);
    CHECK(std::abs(read.yaw - 35.2644f) < 1e-3f && std::abs(read.pitch + 30.f) < 1e-3f);
  }

  spot::Uninstall();
  CHECK(present_registrations == 0 && !row->is_visible());
  CHECK(pass_dump::internal::Stop(2000));
  std::printf("tw_spot: all checks passed\n");
  return 0;
}
