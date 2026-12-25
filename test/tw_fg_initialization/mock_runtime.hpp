// ReShade's queue and effect runtime for OnReshadePresent: what it asks of them, every other call throws.
#pragma once
#include "../tw_device_loss/mock_reshade.hpp"

namespace mock {

struct Queue : command_queue {
  CommandList* commands = nullptr;
  uint64_t get_native() const override { return commands->get_native(); }
  device* get_device() override { return commands->owner; }
  command_list* get_immediate_command_list() override { return commands; }
  void get_private_data(const uint8_t guid[16], uint64_t* data) const override { throw std::runtime_error("unexpected queue call: get_private_data"); }
  void set_private_data(const uint8_t guid[16], const uint64_t data) override { throw std::runtime_error("unexpected queue call: set_private_data"); }
  command_queue_type get_type() const override { throw std::runtime_error("unexpected queue call: get_type"); }
  void wait_idle() const override { throw std::runtime_error("unexpected queue call: wait_idle"); }
  void flush_immediate_command_list() const override { throw std::runtime_error("unexpected queue call: flush_immediate_command_list"); }
  void begin_debug_event(const char* label, const float color[4] = nullptr) override { throw std::runtime_error("unexpected queue call: begin_debug_event"); }
  void end_debug_event() override { throw std::runtime_error("unexpected queue call: end_debug_event"); }
  void insert_debug_marker(const char* label, const float color[4] = nullptr) override { throw std::runtime_error("unexpected queue call: insert_debug_marker"); }
  bool wait(fence fence, uint64_t value) override { throw std::runtime_error("unexpected queue call: wait"); }
  bool signal(fence fence, uint64_t value) override { throw std::runtime_error("unexpected queue call: signal"); }
  uint64_t get_timestamp_frequency() const override { throw std::runtime_error("unexpected queue call: get_timestamp_frequency"); }
};

struct Runtime : effect_runtime {
  Queue* queue = nullptr;
  IDXGISwapChain* chain = nullptr;
  ID3D11Texture2D* back_buffer = nullptr;
  bool screenshot_keys = false;
  uint64_t get_native() const override { return reinterpret_cast<uint64_t>(chain); }
  device* get_device() override { return queue->get_device(); }
  void* window = nullptr;
  void* get_hwnd() const override { return window; }
  resource get_back_buffer(uint32_t) override { return {reinterpret_cast<uint64_t>(back_buffer)}; }
  uint32_t get_current_back_buffer_index() const override { return 0; }
  command_queue* get_command_queue() override { return queue; }
  bool is_key_down(uint32_t) const override { return screenshot_keys; }
  bool is_key_pressed(uint32_t) const override { return screenshot_keys; }
  bool is_mouse_button_pressed(uint32_t) const override { return false; }
  void get_private_data(const uint8_t guid[16], uint64_t* data) const override { throw std::runtime_error("unexpected runtime call: get_private_data"); }
  void set_private_data(const uint8_t guid[16], const uint64_t data) override { throw std::runtime_error("unexpected runtime call: set_private_data"); }
  uint32_t get_back_buffer_count() const override { throw std::runtime_error("unexpected runtime call: get_back_buffer_count"); }
  void render_effects(command_list* cmd_list, resource_view rtv, resource_view rtv_srgb) override { throw std::runtime_error("unexpected runtime call: render_effects"); }
  bool capture_screenshot(void* pixels) override { throw std::runtime_error("unexpected runtime call: capture_screenshot"); }
  void get_screenshot_width_and_height(uint32_t* out_width, uint32_t* out_height) const override { throw std::runtime_error("unexpected runtime call: get_screenshot_width_and_height"); }
  bool is_key_released(uint32_t keycode) const override { throw std::runtime_error("unexpected runtime call: is_key_released"); }
  bool is_mouse_button_down(uint32_t button) const override { throw std::runtime_error("unexpected runtime call: is_mouse_button_down"); }
  bool is_mouse_button_released(uint32_t button) const override { throw std::runtime_error("unexpected runtime call: is_mouse_button_released"); }
  void get_mouse_cursor_position(uint32_t* out_x, uint32_t* out_y, int16_t* out_wheel_delta = nullptr) const override { throw std::runtime_error("unexpected runtime call: get_mouse_cursor_position"); }
  void enumerate_uniform_variables(const char* effect_name, void(*callback)(effect_runtime* runtime, effect_uniform_variable variable, void* user_data), void* user_data) override { throw std::runtime_error("unexpected runtime call: enumerate_uniform_variables"); }
  effect_uniform_variable find_uniform_variable(const char* effect_name, const char* variable_name) const override { throw std::runtime_error("unexpected runtime call: find_uniform_variable"); }
  void get_uniform_variable_type(effect_uniform_variable variable, format* out_base_type, uint32_t* out_rows = nullptr, uint32_t* out_columns = nullptr, uint32_t* out_array_length = nullptr) const override { throw std::runtime_error("unexpected runtime call: get_uniform_variable_type"); }
  void get_uniform_variable_name(effect_uniform_variable variable, char* name, size_t* name_size) const override { throw std::runtime_error("unexpected runtime call: get_uniform_variable_name"); }
  bool get_annotation_bool_from_uniform_variable(effect_uniform_variable variable, const char* name, bool* values, size_t count, size_t array_index = 0) const override { throw std::runtime_error("unexpected runtime call: get_annotation_bool_from_uniform_variable"); }
  bool get_annotation_float_from_uniform_variable(effect_uniform_variable variable, const char* name, float* values, size_t count, size_t array_index = 0) const override { throw std::runtime_error("unexpected runtime call: get_annotation_float_from_uniform_variable"); }
  bool get_annotation_int_from_uniform_variable(effect_uniform_variable variable, const char* name, int32_t* values, size_t count, size_t array_index = 0) const override { throw std::runtime_error("unexpected runtime call: get_annotation_int_from_uniform_variable"); }
  bool get_annotation_uint_from_uniform_variable(effect_uniform_variable variable, const char* name, uint32_t* values, size_t count, size_t array_index = 0) const override { throw std::runtime_error("unexpected runtime call: get_annotation_uint_from_uniform_variable"); }
  bool get_annotation_string_from_uniform_variable(effect_uniform_variable variable, const char* name, char* value, size_t* value_size) const override { throw std::runtime_error("unexpected runtime call: get_annotation_string_from_uniform_variable"); }
  void get_uniform_value_bool(effect_uniform_variable variable, bool* values, size_t count, size_t array_index = 0) const override { throw std::runtime_error("unexpected runtime call: get_uniform_value_bool"); }
  void get_uniform_value_float(effect_uniform_variable variable, float* values, size_t count, size_t array_index = 0) const override { throw std::runtime_error("unexpected runtime call: get_uniform_value_float"); }
  void get_uniform_value_int(effect_uniform_variable variable, int32_t* values, size_t count, size_t array_index = 0) const override { throw std::runtime_error("unexpected runtime call: get_uniform_value_int"); }
  void get_uniform_value_uint(effect_uniform_variable variable, uint32_t* values, size_t count, size_t array_index = 0) const override { throw std::runtime_error("unexpected runtime call: get_uniform_value_uint"); }
  void set_uniform_value_bool(effect_uniform_variable variable, const bool* values, size_t count, size_t array_index = 0) override { throw std::runtime_error("unexpected runtime call: set_uniform_value_bool"); }
  void set_uniform_value_float(effect_uniform_variable variable, const float* values, size_t count, size_t array_index = 0) override { throw std::runtime_error("unexpected runtime call: set_uniform_value_float"); }
  void set_uniform_value_int(effect_uniform_variable variable, const int32_t* values, size_t count, size_t array_index = 0) override { throw std::runtime_error("unexpected runtime call: set_uniform_value_int"); }
  void set_uniform_value_uint(effect_uniform_variable variable, const uint32_t* values, size_t count, size_t array_index = 0) override { throw std::runtime_error("unexpected runtime call: set_uniform_value_uint"); }
  void enumerate_texture_variables(const char* effect_name, void(*callback)(effect_runtime* runtime, effect_texture_variable variable, void* user_data), void* user_data) override { throw std::runtime_error("unexpected runtime call: enumerate_texture_variables"); }
  effect_texture_variable find_texture_variable(const char* effect_name, const char* variable_name) const override { throw std::runtime_error("unexpected runtime call: find_texture_variable"); }
  void get_texture_variable_name(effect_texture_variable variable, char* name, size_t* name_size) const override { throw std::runtime_error("unexpected runtime call: get_texture_variable_name"); }
  bool get_annotation_bool_from_texture_variable(effect_texture_variable variable, const char* name, bool* values, size_t count, size_t array_index = 0) const override { throw std::runtime_error("unexpected runtime call: get_annotation_bool_from_texture_variable"); }
  bool get_annotation_float_from_texture_variable(effect_texture_variable variable, const char* name, float* values, size_t count, size_t array_index = 0) const override { throw std::runtime_error("unexpected runtime call: get_annotation_float_from_texture_variable"); }
  bool get_annotation_int_from_texture_variable(effect_texture_variable variable, const char* name, int32_t* values, size_t count, size_t array_index = 0) const override { throw std::runtime_error("unexpected runtime call: get_annotation_int_from_texture_variable"); }
  bool get_annotation_uint_from_texture_variable(effect_texture_variable variable, const char* name, uint32_t* values, size_t count, size_t array_index = 0) const override { throw std::runtime_error("unexpected runtime call: get_annotation_uint_from_texture_variable"); }
  bool get_annotation_string_from_texture_variable(effect_texture_variable variable, const char* name, char* value, size_t* value_size) const override { throw std::runtime_error("unexpected runtime call: get_annotation_string_from_texture_variable"); }
  void update_texture(effect_texture_variable variable, const uint32_t width, const uint32_t height, const void* pixels) override { throw std::runtime_error("unexpected runtime call: update_texture"); }
  void get_texture_binding(effect_texture_variable variable, resource_view* out_srv, resource_view* out_srv_srgb) const override { throw std::runtime_error("unexpected runtime call: get_texture_binding"); }
  void update_texture_bindings(const char* semantic, resource_view srv, resource_view srv_srgb) override { throw std::runtime_error("unexpected runtime call: update_texture_bindings"); }
  void enumerate_techniques(const char* effect_name, void(*callback)(effect_runtime* runtime, effect_technique technique, void* user_data), void* user_data) override { throw std::runtime_error("unexpected runtime call: enumerate_techniques"); }
  effect_technique find_technique(const char* effect_name, const char* technique_name) override { throw std::runtime_error("unexpected runtime call: find_technique"); }
  void get_technique_name(effect_technique technique, char* name, size_t* name_size) const override { throw std::runtime_error("unexpected runtime call: get_technique_name"); }
  bool get_annotation_bool_from_technique(effect_technique technique, const char* name, bool* values, size_t count, size_t array_index = 0) const override { throw std::runtime_error("unexpected runtime call: get_annotation_bool_from_technique"); }
  bool get_annotation_float_from_technique(effect_technique technique, const char* name, float* values, size_t count, size_t array_index = 0) const override { throw std::runtime_error("unexpected runtime call: get_annotation_float_from_technique"); }
  bool get_annotation_int_from_technique(effect_technique technique, const char* name, int32_t* values, size_t count, size_t array_index = 0) const override { throw std::runtime_error("unexpected runtime call: get_annotation_int_from_technique"); }
  bool get_annotation_uint_from_technique(effect_technique technique, const char* name, uint32_t* values, size_t count, size_t array_index = 0) const override { throw std::runtime_error("unexpected runtime call: get_annotation_uint_from_technique"); }
  bool get_annotation_string_from_technique(effect_technique technique, const char* name, char* value, size_t* value_size) const override { throw std::runtime_error("unexpected runtime call: get_annotation_string_from_technique"); }
  bool get_technique_state(effect_technique technique) const override { throw std::runtime_error("unexpected runtime call: get_technique_state"); }
  void set_technique_state(effect_technique technique, bool enabled) override { throw std::runtime_error("unexpected runtime call: set_technique_state"); }
  bool get_preprocessor_definition(const char* name, char* value, size_t* value_size) const override { throw std::runtime_error("unexpected runtime call: get_preprocessor_definition"); }
  void set_preprocessor_definition(const char* name, const char* value) override { throw std::runtime_error("unexpected runtime call: set_preprocessor_definition"); }
  void render_technique(effect_technique technique, command_list* cmd_list, resource_view rtv, resource_view rtv_srgb = { 0 }) override { throw std::runtime_error("unexpected runtime call: render_technique"); }
  bool get_effects_state() const override { throw std::runtime_error("unexpected runtime call: get_effects_state"); }
  void set_effects_state(bool enabled) override { throw std::runtime_error("unexpected runtime call: set_effects_state"); }
  void get_current_preset_path(char* path, size_t* path_size) const override { throw std::runtime_error("unexpected runtime call: get_current_preset_path"); }
  void set_current_preset_path(const char* path) override { throw std::runtime_error("unexpected runtime call: set_current_preset_path"); }
  void reorder_techniques(size_t count, const effect_technique* techniques) override { throw std::runtime_error("unexpected runtime call: reorder_techniques"); }
  void block_input_next_frame() override { throw std::runtime_error("unexpected runtime call: block_input_next_frame"); }
  uint32_t last_key_pressed() const override { throw std::runtime_error("unexpected runtime call: last_key_pressed"); }
  uint32_t last_key_released() const override { throw std::runtime_error("unexpected runtime call: last_key_released"); }
  void get_uniform_variable_effect_name(effect_uniform_variable variable, char* effect_name, size_t* effect_name_size) const override { throw std::runtime_error("unexpected runtime call: get_uniform_variable_effect_name"); }
  void get_texture_variable_effect_name(effect_texture_variable variable, char* effect_name, size_t* effect_name_size) const override { throw std::runtime_error("unexpected runtime call: get_texture_variable_effect_name"); }
  void get_technique_effect_name(effect_technique technique, char* effect_name, size_t* effect_name_size) const override { throw std::runtime_error("unexpected runtime call: get_technique_effect_name"); }
  void save_current_preset() const override { throw std::runtime_error("unexpected runtime call: save_current_preset"); }
  bool get_preprocessor_definition_for_effect(const char* effect_name, const char* name, char* value, size_t* value_size) const override { throw std::runtime_error("unexpected runtime call: get_preprocessor_definition_for_effect"); }
  void set_preprocessor_definition_for_effect(const char* effect_name, const char* name, const char* value) override { throw std::runtime_error("unexpected runtime call: set_preprocessor_definition_for_effect"); }
  bool open_overlay(bool open, input_source source) override { throw std::runtime_error("unexpected runtime call: open_overlay"); }
  void set_color_space(color_space color_space) override { throw std::runtime_error("unexpected runtime call: set_color_space"); }
  void reset_uniform_value(effect_uniform_variable variable) override { throw std::runtime_error("unexpected runtime call: reset_uniform_value"); }
  void reload_effect_next_frame(const char* effect_name) override { throw std::runtime_error("unexpected runtime call: reload_effect_next_frame"); }
  void export_current_preset(const char* path) const override { throw std::runtime_error("unexpected runtime call: export_current_preset"); }
  void save_screenshot(const char* postfix = nullptr) override { throw std::runtime_error("unexpected runtime call: save_screenshot"); }
};

}  // namespace mock
