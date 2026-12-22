// The Total War addons' device-loss handling and output choice (twattila/device_loss.hpp, output_encoding.hpp) and the
// line-sweep AO's device change (twwarhammer2/line_sweep_ao.hpp) on WARP.
// A removed device cannot be made on WARP: the test answers GetDeviceRemovedReason for chosen devices through the
// device's vtable; everything else (ClearState, Flush, the swap chains, the window rules) is the real thing.
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_2.h>
#include <minidumpapiset.h>
#include <wrl/client.h>
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <iterator>
#include <mutex>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#include "src/games/twattila/device_loss.hpp"
#include "src/games/twwarhammer2/line_sweep_ao.hpp"

using Microsoft::WRL::ComPtr;
namespace loss = twattila::device_loss;
namespace output = twattila::output_encoding;

#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (false)

// output_encoding's preset switch reads the settings rows (none here).
extern "C" __declspec(dllexport) const char* const NAME = "tw_device_loss";

static std::mutex log_mutex;
static std::vector<std::string> log_lines;
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  const std::unique_lock lock(log_mutex);
  log_lines.emplace_back(message);
}
static size_t Logged(const char* part) {
  const std::unique_lock lock(log_mutex);
  return static_cast<size_t>(std::ranges::count_if(log_lines, [part](const std::string& line) { return line.find(part) != std::string::npos; }));
}

namespace mock {
using namespace reshade::api;

struct Device : device {
  Microsoft::WRL::ComPtr<ID3D11Device> native;
  uint64_t get_native() const override { return reinterpret_cast<uint64_t>(native.Get()); }
  device_api get_api() const override { return device_api::d3d11; }
  void get_private_data(const uint8_t guid[16], uint64_t* data) const override { throw std::runtime_error("unexpected mock call: get_private_data"); }
  void set_private_data(const uint8_t guid[16], const uint64_t data) override { throw std::runtime_error("unexpected mock call: set_private_data"); }
  bool check_capability(device_caps capability) const override { throw std::runtime_error("unexpected device call: check_capability"); }
  bool check_format_support(format format, resource_usage usage) const override { throw std::runtime_error("unexpected device call: check_format_support"); }
  bool create_sampler(const sampler_desc& desc, sampler* out_sampler) override { throw std::runtime_error("unexpected device call: create_sampler"); }
  void destroy_sampler(sampler sampler) override { throw std::runtime_error("unexpected device call: destroy_sampler"); }
  bool create_resource(const resource_desc& desc, const subresource_data* initial_data, resource_usage initial_state, resource* out_resource, void** shared_handle = nullptr) override { throw std::runtime_error("unexpected device call: create_resource"); }
  void destroy_resource(resource resource) override { throw std::runtime_error("unexpected device call: destroy_resource"); }
  resource_desc get_resource_desc(resource resource) const override { throw std::runtime_error("unexpected device call: get_resource_desc"); }
  bool create_resource_view(resource resource, resource_usage usage_type, const resource_view_desc& desc, resource_view* out_view) override { throw std::runtime_error("unexpected device call: create_resource_view"); }
  void destroy_resource_view(resource_view view) override { throw std::runtime_error("unexpected device call: destroy_resource_view"); }
  resource get_resource_from_view(resource_view view) const override { throw std::runtime_error("unexpected device call: get_resource_from_view"); }
  resource_view_desc get_resource_view_desc(resource_view view) const override { throw std::runtime_error("unexpected device call: get_resource_view_desc"); }
  bool map_buffer_region(resource resource, uint64_t offset, uint64_t size, map_access access, void** out_data) override { throw std::runtime_error("unexpected device call: map_buffer_region"); }
  void unmap_buffer_region(resource resource) override { throw std::runtime_error("unexpected device call: unmap_buffer_region"); }
  bool map_texture_region(resource resource, uint32_t subresource, const subresource_box* box, map_access access, subresource_data* out_data) override { throw std::runtime_error("unexpected device call: map_texture_region"); }
  void unmap_texture_region(resource resource, uint32_t subresource) override { throw std::runtime_error("unexpected device call: unmap_texture_region"); }
  void update_buffer_region(const void* data, resource dest, uint64_t dest_offset, uint64_t size) override { throw std::runtime_error("unexpected device call: update_buffer_region"); }
  void update_texture_region(const subresource_data& data, resource dest, uint32_t dest_subresource, const subresource_box* dest_box = nullptr) override { throw std::runtime_error("unexpected device call: update_texture_region"); }
  bool create_pipeline(pipeline_layout layout, uint32_t subobject_count, const pipeline_subobject* subobjects, pipeline* out_pipeline) override { throw std::runtime_error("unexpected device call: create_pipeline"); }
  void destroy_pipeline(pipeline pipeline) override { throw std::runtime_error("unexpected device call: destroy_pipeline"); }
  bool create_pipeline_layout(uint32_t param_count, const pipeline_layout_param* params, pipeline_layout* out_layout) override { throw std::runtime_error("unexpected device call: create_pipeline_layout"); }
  void destroy_pipeline_layout(pipeline_layout layout) override { throw std::runtime_error("unexpected device call: destroy_pipeline_layout"); }
  bool allocate_descriptor_tables(uint32_t count, pipeline_layout layout, uint32_t param, descriptor_table* out_tables) override { throw std::runtime_error("unexpected device call: allocate_descriptor_tables"); }
  void free_descriptor_tables(uint32_t count, const descriptor_table* tables) override { throw std::runtime_error("unexpected device call: free_descriptor_tables"); }
  void get_descriptor_heap_offset(descriptor_table table, uint32_t binding, uint32_t array_offset, descriptor_heap* out_heap, uint32_t* out_offset) const override { throw std::runtime_error("unexpected device call: get_descriptor_heap_offset"); }
  void copy_descriptor_tables(uint32_t count, const descriptor_table_copy* copies) override { throw std::runtime_error("unexpected device call: copy_descriptor_tables"); }
  void update_descriptor_tables(uint32_t count, const descriptor_table_update* updates) override { throw std::runtime_error("unexpected device call: update_descriptor_tables"); }
  bool create_query_heap(query_type type, uint32_t count, query_heap* out_heap) override { throw std::runtime_error("unexpected device call: create_query_heap"); }
  void destroy_query_heap(query_heap heap) override { throw std::runtime_error("unexpected device call: destroy_query_heap"); }
  bool get_query_heap_results(query_heap heap, query_type type, uint32_t first, uint32_t count, void* results, uint32_t stride) override { throw std::runtime_error("unexpected device call: get_query_heap_results"); }
  void set_resource_name(resource resource, const char* name) override { throw std::runtime_error("unexpected device call: set_resource_name"); }
  void set_resource_view_name(resource_view view, const char* name) override { throw std::runtime_error("unexpected device call: set_resource_view_name"); }
  bool create_fence(uint64_t initial_value, fence_flags flags, fence* out_fence, void** shared_handle = nullptr) override { throw std::runtime_error("unexpected device call: create_fence"); }
  void destroy_fence(fence fence) override { throw std::runtime_error("unexpected device call: destroy_fence"); }
  uint64_t get_completed_fence_value(fence fence) const override { throw std::runtime_error("unexpected device call: get_completed_fence_value"); }
  bool wait(fence fence, uint64_t value, uint64_t timeout = UINT64_MAX) override { throw std::runtime_error("unexpected device call: wait"); }
  bool signal(fence fence, uint64_t value) override { throw std::runtime_error("unexpected device call: signal"); }
  bool get_property(device_properties property, void* data) const override { throw std::runtime_error("unexpected device call: get_property"); }
  uint64_t get_resource_gpu_address(resource buffer) const override { throw std::runtime_error("unexpected device call: get_resource_gpu_address"); }
  void get_acceleration_structure_size(acceleration_structure_type type, acceleration_structure_build_flags flags, uint32_t input_count, const acceleration_structure_build_input* inputs, uint64_t* out_size, uint64_t* out_build_scratch_size, uint64_t* out_update_scratch_size) const override { throw std::runtime_error("unexpected device call: get_acceleration_structure_size"); }
  bool get_pipeline_shader_group_handles(pipeline pipeline, uint32_t first, uint32_t count, void* out_handles) override { throw std::runtime_error("unexpected device call: get_pipeline_shader_group_handles"); }
};

struct CommandList : command_list {
  Device* owner = nullptr;
  Microsoft::WRL::ComPtr<ID3D11DeviceContext> native;
  uint64_t get_native() const override { return reinterpret_cast<uint64_t>(native.Get()); }
  device* get_device() override { return owner; }
  void get_private_data(const uint8_t guid[16], uint64_t* data) const override { throw std::runtime_error("unexpected mock call: get_private_data"); }
  void set_private_data(const uint8_t guid[16], const uint64_t data) override { throw std::runtime_error("unexpected mock call: set_private_data"); }
  void barrier(uint32_t count, const resource* resources, const resource_usage* old_states, const resource_usage* new_states) override { throw std::runtime_error("unexpected command list call: barrier"); }
  void begin_render_pass(uint32_t count, const render_pass_render_target_desc* rts, const render_pass_depth_stencil_desc* ds = nullptr) override { throw std::runtime_error("unexpected command list call: begin_render_pass"); }
  void end_render_pass() override { throw std::runtime_error("unexpected command list call: end_render_pass"); }
  void bind_render_targets_and_depth_stencil(uint32_t count, const resource_view* rtvs, resource_view dsv = {0}) override { throw std::runtime_error("unexpected command list call: bind_render_targets_and_depth_stencil"); }
  void bind_pipeline(pipeline_stage stages, pipeline pipeline) override { throw std::runtime_error("unexpected command list call: bind_pipeline"); }
  void bind_pipeline_states(uint32_t count, const dynamic_state* states, const uint32_t* values) override { throw std::runtime_error("unexpected command list call: bind_pipeline_states"); }
  void bind_viewports(uint32_t first, uint32_t count, const viewport* viewports) override { throw std::runtime_error("unexpected command list call: bind_viewports"); }
  void bind_scissor_rects(uint32_t first, uint32_t count, const rect* rects) override { throw std::runtime_error("unexpected command list call: bind_scissor_rects"); }
  void push_constants(shader_stage stages, pipeline_layout layout, uint32_t param, uint32_t first, uint32_t count, const void* values) override { throw std::runtime_error("unexpected command list call: push_constants"); }
  void push_descriptors(shader_stage stages, pipeline_layout layout, uint32_t param, const descriptor_table_update& update) override { throw std::runtime_error("unexpected command list call: push_descriptors"); }
  void bind_descriptor_tables(shader_stage stages, pipeline_layout layout, uint32_t first, uint32_t count, const descriptor_table* tables) override { throw std::runtime_error("unexpected command list call: bind_descriptor_tables"); }
  void bind_index_buffer(resource buffer, uint64_t offset, uint32_t index_size) override { throw std::runtime_error("unexpected command list call: bind_index_buffer"); }
  void bind_vertex_buffers(uint32_t first, uint32_t count, const resource* buffers, const uint64_t* offsets, const uint32_t* strides) override { throw std::runtime_error("unexpected command list call: bind_vertex_buffers"); }
  void bind_stream_output_buffers(uint32_t first, uint32_t count, const resource* buffers, const uint64_t* offsets, const uint64_t* max_sizes, const resource* counter_buffers, const uint64_t* counter_offsets) override { throw std::runtime_error("unexpected command list call: bind_stream_output_buffers"); }
  void draw(uint32_t vertex_count, uint32_t instance_count, uint32_t first_vertex, uint32_t first_instance) override { throw std::runtime_error("unexpected command list call: draw"); }
  void draw_indexed(uint32_t index_count, uint32_t instance_count, uint32_t first_index, int32_t vertex_offset, uint32_t first_instance) override { throw std::runtime_error("unexpected command list call: draw_indexed"); }
  void dispatch(uint32_t group_count_x, uint32_t group_count_y, uint32_t group_count_z) override { throw std::runtime_error("unexpected command list call: dispatch"); }
  void draw_or_dispatch_indirect(indirect_command type, resource buffer, uint64_t offset, uint32_t draw_count, uint32_t stride) override { throw std::runtime_error("unexpected command list call: draw_or_dispatch_indirect"); }
  void copy_resource(resource source, resource dest) override { throw std::runtime_error("unexpected command list call: copy_resource"); }
  void copy_buffer_region(resource source, uint64_t source_offset, resource dest, uint64_t dest_offset, uint64_t size) override { throw std::runtime_error("unexpected command list call: copy_buffer_region"); }
  void copy_buffer_to_texture(resource source, uint64_t source_offset, uint32_t row_length, uint32_t slice_height, resource dest, uint32_t dest_subresource, const subresource_box* dest_box = nullptr) override { throw std::runtime_error("unexpected command list call: copy_buffer_to_texture"); }
  void copy_texture_region(resource source, uint32_t source_subresource, const subresource_box* source_box, resource dest, uint32_t dest_subresource, const subresource_box* dest_box, filter_mode filter = filter_mode::min_mag_mip_point) override { throw std::runtime_error("unexpected command list call: copy_texture_region"); }
  void copy_texture_to_buffer(resource source, uint32_t source_subresource, const subresource_box* source_box, resource dest, uint64_t dest_offset, uint32_t row_length = 0, uint32_t slice_height = 0) override { throw std::runtime_error("unexpected command list call: copy_texture_to_buffer"); }
  void resolve_texture_region(resource source, uint32_t source_subresource, const subresource_box* source_box, resource dest, uint32_t dest_subresource, uint32_t dest_x, uint32_t dest_y, uint32_t dest_z, format format) override { throw std::runtime_error("unexpected command list call: resolve_texture_region"); }
  void clear_depth_stencil_view(resource_view dsv, const float* depth, const uint8_t* stencil, uint32_t rect_count = 0, const rect* rects = nullptr) override { throw std::runtime_error("unexpected command list call: clear_depth_stencil_view"); }
  void clear_render_target_view(resource_view rtv, const float color[4], uint32_t rect_count = 0, const rect* rects = nullptr) override { throw std::runtime_error("unexpected command list call: clear_render_target_view"); }
  void clear_unordered_access_view_uint(resource_view uav, const uint32_t values[4], uint32_t rect_count = 0, const rect* rects = nullptr) override { throw std::runtime_error("unexpected command list call: clear_unordered_access_view_uint"); }
  void clear_unordered_access_view_float(resource_view uav, const float values[4], uint32_t rect_count = 0, const rect* rects = nullptr) override { throw std::runtime_error("unexpected command list call: clear_unordered_access_view_float"); }
  void generate_mipmaps(resource_view srv) override { throw std::runtime_error("unexpected command list call: generate_mipmaps"); }
  void begin_query(query_heap heap, query_type type, uint32_t index) override { throw std::runtime_error("unexpected command list call: begin_query"); }
  void end_query(query_heap heap, query_type type, uint32_t index) override { throw std::runtime_error("unexpected command list call: end_query"); }
  void copy_query_heap_results(query_heap heap, query_type type, uint32_t first, uint32_t count, resource dest, uint64_t dest_offset, uint32_t stride) override { throw std::runtime_error("unexpected command list call: copy_query_heap_results"); }
  void begin_debug_event(const char* label, const float color[4] = nullptr) override { throw std::runtime_error("unexpected command list call: begin_debug_event"); }
  void end_debug_event() override { throw std::runtime_error("unexpected command list call: end_debug_event"); }
  void insert_debug_marker(const char* label, const float color[4] = nullptr) override { throw std::runtime_error("unexpected command list call: insert_debug_marker"); }
  void dispatch_mesh(uint32_t group_count_x, uint32_t group_count_y, uint32_t group_count_z) override { throw std::runtime_error("unexpected command list call: dispatch_mesh"); }
  void dispatch_rays(uint64_t raygen_gpu_address, uint64_t raygen_size, uint64_t miss_gpu_address, uint64_t miss_size, uint64_t miss_stride, uint64_t hit_group_gpu_address, uint64_t hit_group_size, uint64_t hit_group_stride, uint64_t callable_gpu_address, uint64_t callable_size, uint64_t callable_stride, uint32_t width, uint32_t height, uint32_t depth) override { throw std::runtime_error("unexpected command list call: dispatch_rays"); }
  void copy_acceleration_structure(resource_view source, resource_view dest, acceleration_structure_copy_mode mode) override { throw std::runtime_error("unexpected command list call: copy_acceleration_structure"); }
  void build_acceleration_structure(acceleration_structure_type type, acceleration_structure_build_flags flags, uint32_t input_count, const acceleration_structure_build_input* inputs, resource scratch, uint64_t scratch_offset, resource_view source, resource_view dest, acceleration_structure_build_mode mode) override { throw std::runtime_error("unexpected command list call: build_acceleration_structure"); }
  void query_acceleration_structures(uint32_t count, const resource_view* acceleration_structures, query_heap heap, query_type type, uint32_t first) override { throw std::runtime_error("unexpected command list call: query_acceleration_structures"); }
  void update_buffer_region(const void* data, resource dest, uint64_t dest_offset, uint64_t size) override { throw std::runtime_error("unexpected command list call: update_buffer_region"); }
  void update_texture_region(const subresource_data& data, resource dest, uint32_t dest_subresource, const subresource_box* dest_box = nullptr) override { throw std::runtime_error("unexpected command list call: update_texture_region"); }
  void begin_render_pass2(uint32_t count, const render_pass_render_target_desc* rts, const render_pass_depth_stencil_desc* ds, render_pass_flags flags) override { throw std::runtime_error("unexpected command list call: begin_render_pass2"); }
  void bind_descriptor_tables2(shader_stage stages, pipeline_layout layout, uint32_t first, uint32_t count, const descriptor_table* tables, uint32_t dynamic_offset_count, const uint32_t* dynamic_offsets) override { throw std::runtime_error("unexpected command list call: bind_descriptor_tables2"); }
};

struct Swapchain : swapchain {
  Device* owner = nullptr;
  IDXGISwapChain* native_chain = nullptr;  // the destroyed chain of case 3c
  uint64_t get_native() const override {
    if (native_chain == nullptr) throw std::runtime_error("unexpected swapchain call: get_native");
    return reinterpret_cast<uint64_t>(native_chain);
  }
  device* get_device() override { return owner; }
  void get_private_data(const uint8_t guid[16], uint64_t* data) const override { throw std::runtime_error("unexpected swapchain call: get_private_data"); }
  void set_private_data(const uint8_t guid[16], const uint64_t data) override { throw std::runtime_error("unexpected swapchain call: set_private_data"); }
  void* get_hwnd() const override { throw std::runtime_error("unexpected swapchain call: get_hwnd"); }
  resource get_back_buffer(uint32_t index) override { throw std::runtime_error("unexpected swapchain call: get_back_buffer"); }
  uint32_t get_back_buffer_count() const override { throw std::runtime_error("unexpected swapchain call: get_back_buffer_count"); }
  uint32_t get_current_back_buffer_index() const override { throw std::runtime_error("unexpected swapchain call: get_current_back_buffer_index"); }
  bool check_color_space_support(color_space color_space) const override { throw std::runtime_error("unexpected swapchain call: check_color_space_support"); }
  color_space get_color_space() const override { throw std::runtime_error("unexpected swapchain call: get_color_space"); }
};
}  // namespace mock

// GetDeviceRemovedReason of chosen devices: DXGI_ERROR_DEVICE_HUNG. Who asked, and on which thread.
struct Asked {
  ID3D11Device* device;
  DWORD thread;
};
using RemovedReason = HRESULT(STDMETHODCALLTYPE*)(ID3D11Device*);
constexpr size_t FEATURE_LEVEL_SLOT = 37;
constexpr size_t CREATION_FLAGS_SLOT = 38;
constexpr size_t REMOVED_REASON_SLOT = 39;
static std::mutex removed_mutex;
static std::vector<ID3D11Device*> removed_devices;
static std::vector<Asked> asked;
static std::vector<std::pair<void**, RemovedReason>> patched;

static HRESULT STDMETHODCALLTYPE FakeRemovedReason(ID3D11Device* self) {
  const std::unique_lock lock(removed_mutex);
  asked.push_back({self, GetCurrentThreadId()});
  if (std::ranges::find(removed_devices, self) != removed_devices.end()) return DXGI_ERROR_DEVICE_HUNG;
  void** vtable = *reinterpret_cast<void***>(self);
  for (const auto& [table, original] : patched) {
    if (table == vtable) return original(self);
  }
  return S_OK;
}

static bool Patch(ID3D11Device* device) {
  const std::unique_lock lock(removed_mutex);
  void** vtable = *reinterpret_cast<void***>(device);
  for (const auto& [table, original] : patched) {
    if (table == vtable) return true;
  }
  // The slots are counted from d3d11.h: its two neighbours answer as the device does, or the count is wrong.
  using CreationFlags = UINT(STDMETHODCALLTYPE*)(ID3D11Device*);
  using FeatureLevel = D3D_FEATURE_LEVEL(STDMETHODCALLTYPE*)(ID3D11Device*);
  if (reinterpret_cast<CreationFlags>(vtable[CREATION_FLAGS_SLOT])(device) != device->GetCreationFlags()) return false;
  if (reinterpret_cast<FeatureLevel>(vtable[FEATURE_LEVEL_SLOT])(device) != device->GetFeatureLevel()) return false;
  DWORD protection = 0;
  if (VirtualProtect(&vtable[REMOVED_REASON_SLOT], sizeof(void*), PAGE_READWRITE, &protection) == FALSE) return false;
  patched.emplace_back(vtable, reinterpret_cast<RemovedReason>(vtable[REMOVED_REASON_SLOT]));
  vtable[REMOVED_REASON_SLOT] = reinterpret_cast<void*>(&FakeRemovedReason);
  VirtualProtect(&vtable[REMOVED_REASON_SLOT], sizeof(void*), protection, &protection);
  return true;
}

static void Remove(ID3D11Device* device) {
  const std::unique_lock lock(removed_mutex);
  removed_devices.push_back(device);
}

static size_t AskedOffThread(ID3D11Device* device, DWORD thread) {
  const std::unique_lock lock(removed_mutex);
  return static_cast<size_t>(std::ranges::count_if(asked, [=](const Asked& entry) { return entry.device == device && entry.thread != thread; }));
}

static size_t AskedOnThread(ID3D11Device* device, DWORD thread) {
  const std::unique_lock lock(removed_mutex);
  return static_cast<size_t>(std::ranges::count_if(asked, [=](const Asked& entry) { return entry.device == device && entry.thread == thread; }));
}

static ComPtr<IDXGIFactory1> factory;

static bool MakeDevice(mock::Device* device, ComPtr<ID3D11DeviceContext>* context, UINT flags = 0) {
  // WARP by choice (R-607 class D, wgc_ 12-01): no GPU result is judged here, so no GPU lock to wait for.
  return SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION, device->native.GetAddressOf(),
                                     nullptr, context->GetAddressOf()))
         && Patch(device->native.Get());
}

static HWND MakeWindow(int show) {
  HWND window = CreateWindowExW(0, L"STATIC", L"tw_device_loss", WS_OVERLAPPEDWINDOW, 40, 40, 320, 200, nullptr, nullptr, nullptr, nullptr);
  ShowWindow(window, show);
  return window;
}

static HRESULT MakeChain(ID3D11Device* device, HWND window, DXGI_SWAP_EFFECT effect, IDXGISwapChain** chain) {
  DXGI_SWAP_CHAIN_DESC desc = {
      .BufferDesc = {.Width = 64, .Height = 64, .Format = DXGI_FORMAT_R16G16B16A16_FLOAT},
      .SampleDesc = {.Count = 1},
      .BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT,
      .BufferCount = 2,
      .OutputWindow = window,
      .Windowed = TRUE,
      .SwapEffect = effect,
  };
  return factory->CreateSwapChain(device, &desc, chain);
}

// A game's flip chain after the game let go of it: its back buffer's view still bound, no reference left.
static bool LeaveBoundChain(ID3D11Device* device, ID3D11DeviceContext* context, HWND window) {
  ComPtr<IDXGISwapChain> chain;
  ComPtr<ID3D11Texture2D> back;
  ComPtr<ID3D11RenderTargetView> view;
  if (FAILED(MakeChain(device, window, DXGI_SWAP_EFFECT_FLIP_DISCARD, &chain)) || FAILED(chain->GetBuffer(0, IID_PPV_ARGS(&back)))
      || FAILED(device->CreateRenderTargetView(back.Get(), nullptr, &view))) {
    return false;
  }
  context->OMSetRenderTargets(1, view.GetAddressOf(), nullptr);
  const FLOAT clear[4] = {};
  context->ClearRenderTargetView(view.Get(), clear);
  return SUCCEEDED(chain->Present(0, 0));
}

static reshade::api::swapchain_desc GameDesc(DXGI_SWAP_EFFECT effect) {
  reshade::api::swapchain_desc desc = {};
  desc.back_buffer.texture.width = 64;
  desc.back_buffer.texture.height = 64;
  desc.back_buffer.texture.format = reshade::api::format::r8g8b8a8_unorm;
  desc.back_buffer.usage = reshade::api::resource_usage::render_target;
  desc.back_buffer_count = 2;
  desc.present_mode = effect;
  return desc;
}

// The header's state as a fresh image in a fresh process has it, and no device of an earlier step still answering
// "removed": a new device can get an old one's address.
static void Reset() {
  loss::StopWatch();
  {
    const std::unique_lock lock(removed_mutex);
    removed_devices.clear();
    asked.clear();
  }
  SetEnvironmentVariableW(loss::DEVICE_LOST_MARK, nullptr);
  loss::stall_dump_always = false;
  const std::unique_lock lock(loss::devices_mutex);
  loss::devices.clear();
  loss::removed_logged.clear();
  loss::removal_check_wanted = false;
  loss::presenting = false;
  loss::presented = false;
  loss::awaiting_frame = false;
  loss::after_loss = false;
  loss::resizing = false;
  loss::keep_game_desc = false;
  loss::native_flip_window = nullptr;
  loss::release_flip_chains_before_recreate = false;
  loss::released_flip_window = nullptr;
  loss::released_flip_device = nullptr;
  loss::last_present_tick = 0;
  loss::first_present_tick = 0;
  if (loss::create_swapchain_slot.installed_address != nullptr) {
    renodx::utils::vtable::Uninstall(&loss::create_swapchain_slot);
    loss::create_swapchain_slot = {};
  }
}

// A Present that came back without a lost device, as ReShade raises its events.
static void PresentFrame(reshade::api::swapchain* chain) {
  loss::OnPresent(nullptr, chain, nullptr, nullptr, 0, nullptr);
  loss::OnFinishPresent(nullptr, chain);
}

static void Pump(DWORD milliseconds) {
  const ULONGLONG end = GetTickCount64() + milliseconds;
  while (GetTickCount64() < end) {
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE) != FALSE) {
      DispatchMessageW(&message);
    }
    Sleep(20);
  }
}

// A game's frame thread that presents once, faults, and whose handler then works for a while before the thread goes on.
static DWORD faulting_thread_id = 0;
// A call: clang's __try covers faults in called functions, not in its own instructions.
__declspec(noinline) static void WriteTo(volatile int* address) {
  *address = 1;
}
static DWORD WINAPI FaultingFrameThread(void* chain) {
  PresentFrame(static_cast<reshade::api::swapchain*>(chain));
  __try {
    WriteTo(nullptr);
  } __except (Sleep(24000), EXCEPTION_EXECUTE_HANDLER) {
  }
  return 0;
}

constexpr int SKIPPED = 77;

// A game after a device loss, the no-frame line after 3 s: what its window does decides whether the line comes. No game is
// closed.
static int Child(const std::wstring& mode) {
  loss::no_frame_log_ms = 3000;
  float encoding = 0.f;
  output::Configure({.shader_encoding = &encoding, .setting = output::SDR});
  int show = SW_SHOWNOACTIVATE;
  if (mode == L"front") show = SW_SHOW;
  if (mode == L"minimised") show = SW_SHOWMINNOACTIVE;
  HWND window = MakeWindow(show);
  if (mode == L"front") SetForegroundWindow(window);
  mock::Device device;
  ComPtr<ID3D11DeviceContext> context;
  if (!MakeDevice(&device, &context)) return 3;
  mock::Swapchain chain;
  chain.owner = &device;
  auto desc = GameDesc(DXGI_SWAP_EFFECT_FLIP_DISCARD);
  constexpr const char* NO_FRAME = "GPU reset: no frame for 3 s after the game's new device; the game may have to be closed by hand.";
  if (mode == L"new_image") {
    // Attila's order: the image that saw the loss went with the old device; this one has the mark and a live device.
    SetEnvironmentVariableW(loss::DEVICE_LOST_MARK, L"1");
    loss::OnInitDevice(&device);
    loss::BeforeSwapchainMod(reshade::api::device_api::d3d11, desc, window);
    Sleep(40000);  // the window does not answer (as "hung")
    if (Logged(NO_FRAME) != 1 || Logged("the game draws again") != 0) return 5;
    PresentFrame(&chain);
    Sleep(2500);
    if (Logged(NO_FRAME) != 1 || Logged("the game draws again") != 1 || loss::awaiting_frame) return 6;
    // A device the game makes after that frame, in an image that is new again: there is no loss to wait for.
    loss::OnDestroyDevice(&device);
    loss::presented = false;
    loss::OnInitDevice(&device);
    Sleep(2500);
    return (!loss::awaiting_frame && Logged("the game draws again") == 1) ? 0 : 7;
  }
  loss::OnInitDevice(&device);
  Remove(device.native.Get());
  loss::BeforeSwapchainMod(reshade::api::device_api::d3d11, desc, window);
  if (!loss::awaiting_frame) return 4;
  Pump(1000);
  if (mode == L"front") {
    if (GetForegroundWindow() != window) return SKIPPED;
    // Past the line twice over: said once, the game still runs, and a late frame ends the wait as ever.
    Pump(10000);
    if (Logged(NO_FRAME) != 1 || !loss::awaiting_frame) return 5;
    PresentFrame(&chain);
    Pump(2500);
    return (Logged(NO_FRAME) == 1 && Logged("the game draws again") == 1 && !loss::awaiting_frame) ? 0 : 6;
  }
  if (mode == L"hung") {
    Sleep(40000);
    return (Logged(NO_FRAME) == 1 && loss::awaiting_frame) ? 0 : 5;
  }
  if (mode == L"presents") {
    PresentFrame(&chain);
    Pump(6000);
    return (Logged("the game draws again") == 1 && Logged("no frame for") == 0 && !loss::awaiting_frame) ? 0 : 5;
  }
  if (mode == L"refused") {
    // Every Present of the new chain fails too (no finish_present): no frame, whatever the game calls.
    const ULONGLONG end = GetTickCount64() + 6000;
    while (GetTickCount64() < end) {
      loss::OnPresent(nullptr, &chain, nullptr, nullptr, 0, nullptr);
      Pump(100);
    }
    return (Logged("the game draws again") == 0 && loss::awaiting_frame && !loss::presented) ? 0 : 5;
  }
  // background, minimised
  for (int second = 0; second < 12; ++second) {
    if (twattila::device_end::GameInFront()) return SKIPPED;
    Pump(1000);
  }
  return Logged("no frame for") == 0 ? 0 : 5;
}

static int Parent(const wchar_t* self) {
  // The no-frame line's children first: they run beside the rest.
  const wchar_t* const modes[] = {L"front", L"background", L"minimised", L"hung", L"presents", L"refused", L"new_image"};
  HANDLE children[std::size(modes)] = {};
  for (size_t index = 0; index < std::size(modes); ++index) {
    std::wstring command = std::wstring(L"\"") + self + L"\" " + modes[index];
    STARTUPINFOW startup = {.cb = sizeof(startup)};
    PROCESS_INFORMATION process = {};
    CHECK(CreateProcessW(self, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process) != FALSE);
    CloseHandle(process.hThread);
    children[index] = process.hProcess;
  }

  // The output for a setting and what Windows says of the display. Auto's HDR is HDR10 (ATN 12-08, R-354).
  float encoding = -1.f;
  output::Configure({.shader_encoding = &encoding, .setting = output::AUTO});
  CHECK(encoding == 0.f);
  CHECK(renodx::mods::swapchain::target_format == reshade::api::format::r10g10b10a2_unorm);
  CHECK(renodx::mods::swapchain::target_color_space == reshade::api::color_space::hdr10_st2084);
  CHECK(output::Encoding(output::AUTO, {.known = true, .on = true}) == output::HDR10);
  CHECK(output::Encoding(output::AUTO, {.known = true, .on = false}) == output::SDR);
  CHECK(output::Encoding(output::AUTO, {.known = false, .on = false}) == output::SDR);
  CHECK(output::Encoding(output::AUTO, {.known = false, .on = true}) == output::HDR10);
  CHECK(output::Encoding(output::HDR10, {.known = true, .on = true}) == output::HDR10);
  CHECK(output::Encoding(output::HDR10, {.known = true, .on = false}) == output::SDR);
  CHECK(output::Encoding(output::SCRGB, {.known = true, .on = false}) == output::SDR);
  CHECK(output::Encoding(output::HDR10, {.known = false, .on = false}) == output::HDR10);
  CHECK(output::Encoding(output::SCRGB, {.known = false, .on = false}) == output::SCRGB);
  CHECK(output::Encoding(output::SDR, {.known = true, .on = true}) == output::SDR);
  // A chosen HDR output stays while any active display has Windows HDR on (the window can still be on another one); Auto
  // follows the window's display.
  CHECK(output::Encoding(output::HDR10, {.known = true, .on = false, .on_elsewhere = true}) == output::HDR10);
  CHECK(output::Encoding(output::SCRGB, {.known = true, .on = false, .on_elsewhere = true}) == output::SCRGB);
  CHECK(output::Encoding(output::AUTO, {.known = true, .on = false, .on_elsewhere = true}) == output::SDR);
  // Auto without an answer keeps the chain before's output; with an answer it follows it; a chosen output is not kept.
  CHECK(output::Encoding(output::AUTO, {.known = false, .on = false}, output::SCRGB) == output::SCRGB);
  CHECK(output::Encoding(output::AUTO, {.known = false, .on = true}, output::SDR) == output::SDR);
  CHECK(output::Encoding(output::AUTO, {.known = true, .on = false}, output::SCRGB) == output::SDR);
  CHECK(output::Encoding(output::AUTO, {.known = true, .on = true}, output::SDR) == output::HDR10);
  CHECK(output::Encoding(output::HDR10, {.known = true, .on = false}, output::HDR10) == output::SDR);
  CHECK(output::Encoding(output::SDR, {.known = false, .on = false}, output::SCRGB) == output::SDR);
  output::Configure({.shader_encoding = &encoding,
                     .setting = output::AUTO,
                     .hdr_encoding = [](int setting) { return (setting == output::SCRGB) ? output::SCRGB : output::HDR10; }});
  CHECK(encoding == 0.f);
  CHECK(renodx::mods::swapchain::target_format == reshade::api::format::r10g10b10a2_unorm);
  CHECK(renodx::mods::swapchain::target_color_space == reshade::api::color_space::hdr10_st2084);
  CHECK(output::Encoding(output::SCRGB, {.known = true, .on = true}) == output::SCRGB);
  CHECK(output::Encoding(output::AUTO, {.known = true, .on = false}) == output::SDR);
  output::Apply(output::SDR);
  CHECK(encoding == 2.f);
  CHECK(renodx::mods::swapchain::target_format == reshade::api::format::r10g10b10a2_unorm);
  CHECK(renodx::mods::swapchain::target_color_space == reshade::api::color_space::srgb_nonlinear);
  output::Configure({.shader_encoding = &encoding, .setting = output::SCRGB});

  CHECK(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))));
  const DWORD this_thread = GetCurrentThreadId();

  // 1. The new device made beside the removed one (WH3's order).
  {
    HWND window = MakeWindow(SW_SHOWNOACTIVATE);
    HWND other_window = MakeWindow(SW_SHOWNOACTIVATE);
    mock::Device old_device;
    mock::Device new_device;
    ComPtr<ID3D11DeviceContext> old_context;
    ComPtr<ID3D11DeviceContext> new_context;
    CHECK(MakeDevice(&old_device, &old_context));
    CHECK(MakeDevice(&new_device, &new_context));
    old_device.native->AddRef();
    const ULONG references_before = old_device.native->Release();
    loss::OnInitDevice(&old_device);
    loss::OnInitDevice(&new_device);
    CHECK(LeaveBoundChain(old_device.native.Get(), old_context.Get(), window));
    ComPtr<IDXGISwapChain> chain;
    // The fault: the window is still the old chain's.
    CHECK(MakeChain(new_device.native.Get(), window, DXGI_SWAP_EFFECT_FLIP_DISCARD, &chain) == E_ACCESSDENIED);
    // No removed device: the step leaves a device alone.
    auto desc = GameDesc(DXGI_SWAP_EFFECT_FLIP_DISCARD);
    const size_t outputs_before = Logged("[Total War] Output: ");
    CHECK(!loss::BeforeSwapchainMod(reshade::api::device_api::d3d11, desc, window));
    CHECK(Logged("[Total War] Output: ") == outputs_before + 1);
    CHECK(!loss::after_loss && !loss::awaiting_frame && loss::native_flip_window == window);
    CHECK(MakeChain(new_device.native.Get(), window, DXGI_SWAP_EFFECT_FLIP_DISCARD, &chain) == E_ACCESSDENIED);
    // Removed: its bindings go, the window is free.
    Remove(old_device.native.Get());
    CHECK(!loss::BeforeSwapchainMod(reshade::api::device_api::d3d11, desc, window));
    CHECK(loss::after_loss && loss::awaiting_frame && !loss::keep_game_desc);
    CHECK(Logged("GPU reset: the game's device removed (0x887A0006)") == 1);
    CHECK(loss::devices.size() == 1 && loss::devices[0].device == new_device.native.Get());
    CHECK(SUCCEEDED(MakeChain(new_device.native.Get(), window, DXGI_SWAP_EFFECT_FLIP_DISCARD, &chain)));
    old_device.native->AddRef();
    CHECK(old_device.native->Release() == references_before);
    // The game's blt fallback for its flip window stays as asked, the mod's upgrade forgotten, the output SDR.
    auto fallback = GameDesc(DXGI_SWAP_EFFECT_DISCARD);
    CHECK(!loss::BeforeSwapchainMod(reshade::api::device_api::d3d11, fallback, window));
    CHECK(loss::keep_game_desc);
    fallback.present_mode = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    fallback.back_buffer.texture.format = reshade::api::format::r16g16b16a16_float;
    renodx::mods::swapchain::upgraded_swapchain_desc = fallback;
    CHECK(loss::AfterSwapchainMod(reshade::api::device_api::d3d11, fallback, window));
    CHECK(fallback.present_mode == DXGI_SWAP_EFFECT_DISCARD && fallback.back_buffer.texture.format == reshade::api::format::r8g8b8a8_unorm);
    CHECK(!renodx::mods::swapchain::upgraded_swapchain_desc.has_value());
    CHECK(encoding == 2.f);
    CHECK(!loss::AfterSwapchainMod(reshade::api::device_api::d3d11, fallback, window));
    // A blt request for another window is not that fallback.
    auto other = GameDesc(DXGI_SWAP_EFFECT_DISCARD);
    loss::BeforeSwapchainMod(reshade::api::device_api::d3d11, other, other_window);
    CHECK(!loss::keep_game_desc);
    // A ResizeBuffers of an upgraded chain shows flip without the game having asked for it, and decides no output.
    const size_t outputs = Logged("[Total War] Output: ");
    loss::OnDestroySwapchain(nullptr, true);
    auto resized = GameDesc(DXGI_SWAP_EFFECT_FLIP_DISCARD);
    loss::BeforeSwapchainMod(reshade::api::device_api::d3d11, resized, other_window);
    CHECK(loss::native_flip_window == window && Logged("[Total War] Output: ") == outputs && !loss::resizing);
    // The first frame ends the wait.
    mock::Swapchain presented_chain;
    presented_chain.owner = &new_device;
    PresentFrame(&presented_chain);
    Sleep(2500);
    CHECK(!loss::awaiting_frame && Logged("GPU reset: the game draws again.") == 1);
    chain.Reset();
    loss::OnDestroyDevice(&new_device);
    loss::OnDestroyDevice(&old_device);
    CHECK(loss::devices.empty() && loss::watch_thread == nullptr);
    DestroyWindow(window);
    DestroyWindow(other_window);
    Reset();
  }

  // 2. The old device destroyed before the new swap chain (Attila's order).
  {
    HWND window = MakeWindow(SW_SHOWNOACTIVATE);
    mock::Device old_device;
    mock::Device new_device;
    ComPtr<ID3D11DeviceContext> old_context;
    ComPtr<ID3D11DeviceContext> new_context;
    CHECK(MakeDevice(&old_device, &old_context));
    CHECK(MakeDevice(&new_device, &new_context));
    old_device.native->AddRef();
    const ULONG references_before = old_device.native->Release();
    CHECK(LeaveBoundChain(old_device.native.Get(), old_context.Get(), window));
    ComPtr<IDXGISwapChain> chain;
    // A device that is not removed is left as it is at its destroy.
    loss::OnInitDevice(&old_device);
    loss::OnDestroyDevice(&old_device);
    CHECK(loss::devices.empty() && loss::watch_thread == nullptr);
    CHECK(MakeChain(new_device.native.Get(), window, DXGI_SWAP_EFFECT_FLIP_DISCARD, &chain) == E_ACCESSDENIED);
    const size_t removals = Logged("GPU reset: the game's device removed");
    loss::OnInitDevice(&old_device);
    loss::presented = true;
    Remove(old_device.native.Get());
    loss::OnDestroyDevice(&old_device);
    CHECK(Logged("GPU reset: the game's device removed") == removals + 1);
    CHECK(loss::devices.empty() && loss::removed_logged.empty() && loss::watch_thread == nullptr);
    CHECK(SUCCEEDED(MakeChain(new_device.native.Get(), window, DXGI_SWAP_EFFECT_FLIP_DISCARD, &chain)));
    old_device.native->AddRef();
    CHECK(old_device.native->Release() == references_before);
    // The same image goes on with the new device (one kept loaded): its first frame is waited for.
    CHECK(!loss::presented && !loss::awaiting_frame);
    loss::OnInitDevice(&new_device);
    CHECK(loss::awaiting_frame);
    chain.Reset();
    DestroyWindow(window);
    Reset();
  }

  // 2b. The new device made beside the removed one, which then goes before the new one's chain: the wait starts at the destroy.
  {
    mock::Device old_device;
    mock::Device new_device;
    ComPtr<ID3D11DeviceContext> old_context;
    ComPtr<ID3D11DeviceContext> new_context;
    CHECK(MakeDevice(&old_device, &old_context));
    CHECK(MakeDevice(&new_device, &new_context));
    const size_t draws_again = Logged("GPU reset: the game draws again.");
    loss::OnInitDevice(&old_device);
    loss::presented = true;
    Remove(old_device.native.Get());
    loss::OnInitDevice(&new_device);
    CHECK(!loss::awaiting_frame);
    loss::OnDestroyDevice(&old_device);
    CHECK(loss::awaiting_frame && !loss::presented && loss::devices.size() == 1 && loss::watch_thread != nullptr);
    mock::Swapchain chain;
    chain.owner = &new_device;
    loss::OnPresent(nullptr, &chain, nullptr, nullptr, 0, nullptr);
    loss::OnFinishPresent(nullptr, &chain);
    Sleep(2500);
    CHECK(!loss::awaiting_frame && Logged("GPU reset: the game draws again.") == draws_again + 1);
    loss::OnDestroyDevice(&new_device);
    CHECK(loss::devices.empty() && !loss::awaiting_frame && loss::watch_thread == nullptr);
    Reset();
  }

  // 3. A game that always asks for blt (Attila, were its new device made beside the old one): its request is upgraded as ever.
  {
    HWND window = MakeWindow(SW_SHOWNOACTIVATE);
    mock::Device old_device;
    ComPtr<ID3D11DeviceContext> old_context;
    CHECK(MakeDevice(&old_device, &old_context));
    loss::OnInitDevice(&old_device);
    auto desc = GameDesc(DXGI_SWAP_EFFECT_DISCARD);
    loss::BeforeSwapchainMod(reshade::api::device_api::d3d11, desc, window);
    Remove(old_device.native.Get());
    loss::BeforeSwapchainMod(reshade::api::device_api::d3d11, desc, window);
    CHECK(loss::after_loss && !loss::keep_game_desc && loss::native_flip_window == nullptr);
    CHECK(!loss::AfterSwapchainMod(reshade::api::device_api::d3d11, desc, window));
    DestroyWindow(window);
    Reset();
  }

  // 3b. Ryse (its R0 ReShade.log, 2026-11-15): a multithreaded device (Flags 0) and, from IDXGIFactory::CreateSwapChain, a
  // windowed blt chain of 3 RGBA8 buffers with ALLOW_MODE_SWITCH, fullscreen asked later (the swap chain mod fakes it).
  // After a loss its request is upgraded as Attila's; its output from Ryse's hook: HDR10 with frame generation, else as set.
  {
    HWND window = MakeWindow(SW_SHOWNOACTIVATE);
    mock::Device old_device;
    ComPtr<ID3D11DeviceContext> old_context;
    CHECK(MakeDevice(&old_device, &old_context));
    loss::OnInitDevice(&old_device);
    CHECK(!loss::devices[0].single_threaded);
    auto desc = GameDesc(DXGI_SWAP_EFFECT_DISCARD);
    desc.back_buffer_count = 3;
    desc.present_flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    loss::BeforeSwapchainMod(reshade::api::device_api::d3d11, desc, window);
    Remove(old_device.native.Get());
    loss::BeforeSwapchainMod(reshade::api::device_api::d3d11, desc, window);
    CHECK(loss::after_loss && !loss::keep_game_desc && loss::native_flip_window == nullptr);
    CHECK(!loss::AfterSwapchainMod(reshade::api::device_api::d3d11, desc, window));
    DestroyWindow(window);
    Reset();

    static bool frame_generation = false;
    float ryse_encoding = -1.f;
    const auto ryse_hook = [](int setting) {
      return (setting == output::HDR10 || frame_generation) ? output::HDR10 : output::SCRGB;
    };
    // setting, Windows HDR on, frame generation: the output.
    struct RyseRow {
      int setting;
      bool hdr;
      bool frame_generation;
      int encoding;
    };
    constexpr RyseRow RYSE_ROWS[] = {
        {output::AUTO, true, false, output::SCRGB},   {output::AUTO, true, true, output::HDR10},   {output::AUTO, false, false, output::SDR},
        {output::AUTO, false, true, output::SDR},     {output::SCRGB, true, false, output::SCRGB}, {output::SCRGB, true, true, output::HDR10},
        {output::HDR10, true, false, output::HDR10},  {output::HDR10, false, true, output::SDR},   {output::SDR, true, true, output::SDR},
    };
    for (const auto& row : RYSE_ROWS) {
      frame_generation = row.frame_generation;
      output::Configure({.shader_encoding = &ryse_encoding, .setting = row.setting, .hdr_encoding = ryse_hook});
      CHECK(output::Encoding(row.setting, {.known = true, .on = row.hdr}) == row.encoding);
    }
    frame_generation = false;
    output::Configure({.shader_encoding = &encoding, .setting = output::SCRGB});
  }

  // 3c. A new chain for the window on the same live device (Divinity: Original Sin EE, 2-4 times a start): the game's
  //     last flip chain, its back buffer bound for the next frame, then ReShade's destroy_swapchain, then the game's last
  //     release. Off (as before): the window stays the old chain's. On (release_flip_chains_before_recreate): the views
  //     go and the context is flushed at the destroy, flushed again at the next create. A view held elsewhere still keeps
  //     the window (the limit: nothing can tell it ahead of CreateSwapChain).
  {
    HWND window = MakeWindow(SW_SHOWNOACTIVATE);
    mock::Device device;
    ComPtr<ID3D11DeviceContext> context;
    CHECK(MakeDevice(&device, &context));
    loss::OnInitDevice(&device);
    const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                             .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                             .MaxLOD = D3D11_FLOAT32_MAX};
    ComPtr<ID3D11SamplerState> sampler;
    CHECK(SUCCEEDED(device.native->CreateSamplerState(&sampler_desc, &sampler)));
    const auto leave_chain = [&](ComPtr<ID3D11RenderTargetView>* held_elsewhere) {
      ComPtr<IDXGISwapChain> chain;
      ComPtr<ID3D11Texture2D> back;
      ComPtr<ID3D11RenderTargetView> view;
      if (FAILED(MakeChain(device.native.Get(), window, DXGI_SWAP_EFFECT_FLIP_DISCARD, &chain)) || FAILED(chain->GetBuffer(0, IID_PPV_ARGS(&back)))
          || FAILED(device.native->CreateRenderTargetView(back.Get(), nullptr, &view))) {
        return false;
      }
      context->PSSetSamplers(0, 1, sampler.GetAddressOf());
      context->OMSetRenderTargets(1, view.GetAddressOf(), nullptr);
      if (FAILED(chain->Present(0, 0))) return false;
      context->OMSetRenderTargets(1, view.GetAddressOf(), nullptr);
      mock::Swapchain destroyed;
      destroyed.owner = &device;
      destroyed.native_chain = chain.Get();
      loss::OnDestroySwapchain(&destroyed, false);
      if (held_elsewhere != nullptr) *held_elsewhere = view;
      return true;
    };
    const auto free_window = [&] {
      context->ClearState();
      context->Flush();
    };
    ComPtr<IDXGISwapChain> chain;
    auto desc = GameDesc(DXGI_SWAP_EFFECT_DISCARD);
    // Off: today's start crash (the control).
    CHECK(leave_chain(nullptr));
    CHECK(loss::released_flip_window == nullptr);
    CHECK(!loss::BeforeSwapchainMod(reshade::api::device_api::d3d11, desc, window));
    CHECK(MakeChain(device.native.Get(), window, DXGI_SWAP_EFFECT_FLIP_DISCARD, &chain) == E_ACCESSDENIED);
    free_window();
    // On: the flip chain the mod asks for is made, the game's sampler kept, the upgrade as ever.
    loss::release_flip_chains_before_recreate = true;
    CHECK(leave_chain(nullptr));
    CHECK(loss::released_flip_window == window && loss::released_flip_device == device.native.Get());
    ComPtr<ID3D11SamplerState> kept_sampler;
    context->PSGetSamplers(0, 1, &kept_sampler);
    CHECK(kept_sampler.Get() == sampler.Get());
    CHECK(!loss::BeforeSwapchainMod(reshade::api::device_api::d3d11, desc, window));
    CHECK(loss::released_flip_window == nullptr && !loss::keep_game_desc);
    CHECK(SUCCEEDED(MakeChain(device.native.Get(), window, DXGI_SWAP_EFFECT_FLIP_DISCARD, &chain)));
    chain.Reset();
    free_window();
    // The limit: a view of the old back buffer held elsewhere still keeps the window.
    ComPtr<ID3D11RenderTargetView> held;
    CHECK(leave_chain(&held));
    CHECK(!loss::BeforeSwapchainMod(reshade::api::device_api::d3d11, desc, window));
    CHECK(MakeChain(device.native.Get(), window, DXGI_SWAP_EFFECT_FLIP_DISCARD, &chain) == E_ACCESSDENIED);
    held.Reset();
    free_window();
    // A resize changes nothing; the device's end forgets the window.
    mock::Swapchain resized;
    loss::OnDestroySwapchain(&resized, true);
    CHECK(loss::released_flip_window == nullptr);
    CHECK(leave_chain(nullptr));
    CHECK(loss::released_flip_device == device.native.Get());
    loss::OnDestroyDevice(&device);
    CHECK(loss::released_flip_device == nullptr && loss::released_flip_window == nullptr);
    free_window();
    DestroyWindow(window);
    Reset();
  }

  // 3d. Divinity's window-mode switch (R1 2026-11-16 01:46:43-45, the crash left after 3c): after the mod's flip chain the
  //     game makes a fresh factory and asks for BufferCount 1, windowed, DISCARD while it still holds a view of the old
  //     back buffer; the flip chain the mod makes of it is refused (0x80070005) and the game read a null chain. Off (the
  //     control): refused. On (release_flip_chains_before_recreate): the hook on DXGI's CreateSwapChain (below ReShade)
  //     makes the game's own chain, SDR, and the mod sees it as one it left alone; a target only bound again after the
  //     destroy keeps the flip chain (the views go at the create too). The request goes through the real swapchain mod.
  {
    HWND window = MakeWindow(SW_SHOWNOACTIVATE);
    mock::Device device;
    ComPtr<ID3D11DeviceContext> context;
    CHECK(MakeDevice(&device, &context));
    loss::OnInitDevice(&device);
    // The mod's flip chain at its init_swapchain, the game's last frame on it, ReShade's destroy_swapchain, the game's
    // release. `kept`: the game's view of the old back buffer through the next create; else its target bound again.
    const auto leave_chain = [&](ComPtr<ID3D11RenderTargetView>* kept) {
      ComPtr<IDXGISwapChain> chain;
      ComPtr<ID3D11Texture2D> back;
      ComPtr<ID3D11RenderTargetView> view;
      if (FAILED(MakeChain(device.native.Get(), window, DXGI_SWAP_EFFECT_FLIP_DISCARD, &chain)) || FAILED(chain->GetBuffer(0, IID_PPV_ARGS(&back)))
          || FAILED(device.native->CreateRenderTargetView(back.Get(), nullptr, &view))) {
        return false;
      }
      mock::Swapchain made;
      made.owner = &device;
      made.native_chain = chain.Get();
      loss::OnInitSwapchain(&made, false);
      context->OMSetRenderTargets(1, view.GetAddressOf(), nullptr);
      if (FAILED(chain->Present(0, 0))) return false;
      context->OMSetRenderTargets(1, view.GetAddressOf(), nullptr);
      loss::OnDestroySwapchain(&made, false);
      if (kept != nullptr) {
        *kept = view;
      } else {
        context->OMSetRenderTargets(1, view.GetAddressOf(), nullptr);
      }
      return true;
    };
    // The game's request from a fresh factory: the create_swapchain events in ReShade's order, then the DXGI desc ReShade
    // passes on (the mod's thread-local descs as its create_swapchain left them).
    const auto request = [&](IDXGISwapChain** chain) {
      ComPtr<IDXGIFactory1> fresh;
      if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&fresh)))) return E_FAIL;
      auto desc = GameDesc(DXGI_SWAP_EFFECT_DISCARD);
      desc.back_buffer_count = 1;
      desc.present_flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
      loss::BeforeSwapchainMod(reshade::api::device_api::d3d11, desc, window);
      renodx::mods::swapchain::OnCreateSwapchain(reshade::api::device_api::d3d11, desc, window);
      loss::AfterSwapchainMod(reshade::api::device_api::d3d11, desc, window);
      DXGI_SWAP_CHAIN_DESC dxgi_desc = {
          .BufferDesc = {.Width = desc.back_buffer.texture.width, .Height = desc.back_buffer.texture.height,
                         .Format = static_cast<DXGI_FORMAT>(desc.back_buffer.texture.format)},
          .SampleDesc = {.Count = 1},
          .BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT,
          .BufferCount = desc.back_buffer_count,
          .OutputWindow = window,
          .Windowed = desc.fullscreen_state ? FALSE : TRUE,
          .SwapEffect = static_cast<DXGI_SWAP_EFFECT>(desc.present_mode),
          .Flags = desc.present_flags,
      };
      return fresh->CreateSwapChain(device.native.Get(), &dxgi_desc, chain);
    };
    const auto free_window = [&] {
      context->ClearState();
      context->Flush();
    };
    ComPtr<IDXGISwapChain> chain;
    ComPtr<ID3D11RenderTargetView> kept;
    const size_t fallbacks = Logged("The window's last flip chain is still alive");
    const size_t let_go = Logged("The window's last flip chain let go before its next");
    // Off: the R1 crash (the control); no hook made.
    CHECK(leave_chain(&kept));
    CHECK(loss::create_swapchain_slot.installed_address == nullptr);
    CHECK(request(&chain) == E_ACCESSDENIED && chain == nullptr);
    renodx::mods::swapchain::upgraded_swapchain_desc.reset();
    kept.Reset();
    free_window();
    // On, the view kept: the game's own chain, as it asked, SDR; the mod's init_swapchain sees no upgrade.
    loss::release_flip_chains_before_recreate = true;
    encoding = -1.f;
    CHECK(leave_chain(&kept));
    CHECK(loss::create_swapchain_slot.installed_address != nullptr && loss::original_create_swapchain != nullptr);
    CHECK(SUCCEEDED(request(&chain)) && chain != nullptr);
    DXGI_SWAP_CHAIN_DESC made_desc = {};
    CHECK(SUCCEEDED(chain->GetDesc(&made_desc)));
    CHECK(made_desc.SwapEffect == DXGI_SWAP_EFFECT_DISCARD && made_desc.BufferCount == 1 && made_desc.BufferDesc.Format == DXGI_FORMAT_R8G8B8A8_UNORM);
    CHECK((made_desc.Flags & DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING) == 0 && made_desc.Windowed == TRUE);
    CHECK(!renodx::mods::swapchain::upgraded_swapchain_desc.has_value());
    CHECK(encoding == static_cast<float>(output::SDR));
    CHECK(Logged("The window's last flip chain is still alive (0x80070005)") == fallbacks + 1);
    CHECK(Logged("The window's last flip chain let go before its next") == let_go + 1);
    chain.Reset();
    kept.Reset();
    free_window();
    // On, the target only bound again: the flip chain the mod asked for (the create's unbinding), no fallback.
    CHECK(leave_chain(nullptr));
    CHECK(SUCCEEDED(request(&chain)) && chain != nullptr);
    CHECK(SUCCEEDED(chain->GetDesc(&made_desc)));
    CHECK(made_desc.SwapEffect == DXGI_SWAP_EFFECT_FLIP_DISCARD && made_desc.BufferCount == 2);
    CHECK(renodx::mods::swapchain::upgraded_swapchain_desc.has_value());
    renodx::mods::swapchain::upgraded_swapchain_desc.reset();  // the mod's init_swapchain
    CHECK(Logged("The window's last flip chain is still alive") == fallbacks + 1);
    CHECK(Logged("The window's last flip chain let go before its next") == let_go + 2);
    chain.Reset();
    free_window();
    loss::OnDestroyDevice(&device);
    DestroyWindow(window);
    Reset();
    CHECK(loss::create_swapchain_slot.installed_address == nullptr);
    output::Configure({.shader_encoding = &encoding, .setting = output::SCRGB});
  }

  // 3e. What counts as a frame: a present whose finish_present came. Not a Present that failed with a lost device (ReShade
  //     raises no finish_present), nor a DXGI_PRESENT_TEST (a finish_present without a present).
  {
    mock::Device device;
    ComPtr<ID3D11DeviceContext> context;
    CHECK(MakeDevice(&device, &context));
    mock::Swapchain chain;
    chain.owner = &device;
    loss::OnPresent(nullptr, &chain, nullptr, nullptr, 0, nullptr);
    CHECK(!loss::presented && loss::last_present_tick == 0 && loss::present_thread == this_thread);
    loss::OnPresent(nullptr, &chain, nullptr, nullptr, 0, nullptr);
    CHECK(!loss::presented && loss::last_present_tick == 0);
    loss::OnFinishPresent(nullptr, &chain);
    CHECK(loss::presented && loss::last_present_tick != 0);
    loss::presented = false;
    loss::last_present_tick = 0;
    loss::OnFinishPresent(nullptr, &chain);
    CHECK(!loss::presented && loss::last_present_tick == 0);
    // A Present cut short by the loss leaves no open present for the new chain's first test Present.
    HWND window = MakeWindow(SW_SHOWNOACTIVATE);
    loss::OnInitDevice(&device);
    loss::OnPresent(nullptr, &chain, nullptr, nullptr, 0, nullptr);
    Remove(device.native.Get());
    auto desc = GameDesc(DXGI_SWAP_EFFECT_DISCARD);
    loss::BeforeSwapchainMod(reshade::api::device_api::d3d11, desc, window);
    loss::OnFinishPresent(nullptr, &chain);
    CHECK(loss::awaiting_frame && !loss::presented && loss::last_present_tick == 0);
    DestroyWindow(window);
    Reset();
  }

  // 3f. The game's first Present never comes back: a stall like any other, its clock from that present's start (a later
  //     present without a finish_present does not set it back), and no frame. Then its device is lost: no frame to date.
  {
    mock::Device device;
    ComPtr<ID3D11DeviceContext> context;
    CHECK(MakeDevice(&device, &context));
    mock::Swapchain chain;
    chain.owner = &device;
    loss::stall_log_ms = 2000;
    loss::OnInitDevice(&device);
    loss::OnPresent(nullptr, &chain, nullptr, nullptr, 0, nullptr);
    const uint64_t first_present = loss::first_present_tick;
    Sleep(1000);
    loss::OnPresent(nullptr, &chain, nullptr, nullptr, 0, nullptr);
    CHECK(loss::first_present_tick == first_present);
    Sleep(2500);
    CHECK(Logged("No frame for ") == 1);
    CHECK(!loss::presented && loss::last_present_tick == 0);
    const size_t undated = Logged("GPU reset: the game's device removed (0x887A0006), no frame since the add-on was loaded, the game's window ");
    const size_t dated = Logged(" ms ago, the game's window ");
    Remove(device.native.Get());
    Sleep(2500);
    CHECK(Logged("GPU reset: the game's device removed (0x887A0006), no frame since the add-on was loaded, the game's window ") == undated + 1);
    // Its finish_present after all: from there the clock is the last frame's, and a removal's line dates it.
    loss::OnFinishPresent(nullptr, &chain);
    CHECK(loss::presented && loss::last_present_tick >= first_present + 5000);
    {
      const std::unique_lock lock(loss::devices_mutex);
      loss::removed_logged.clear();
    }
    loss::OnDestroyDevice(&device);
    CHECK(Logged(" ms ago, the game's window ") == dated + 1);
    loss::stall_log_ms = 20000;
    Reset();
    const std::unique_lock lock(log_mutex);
    std::erase_if(log_lines, [](const std::string& line) { return line.find("No frame for ") != std::string::npos; });
  }

  // 4. Who asks a device for its removed reason, and the frame thread's place when frames stop.
  {
    mock::Device single_threaded;
    mock::Device multi_threaded;
    ComPtr<ID3D11DeviceContext> single_context;
    ComPtr<ID3D11DeviceContext> multi_context;
    CHECK(MakeDevice(&single_threaded, &single_context, D3D11_CREATE_DEVICE_SINGLETHREADED));
    CHECK(MakeDevice(&multi_threaded, &multi_context));
    loss::OnInitDevice(&single_threaded);
    loss::OnInitDevice(&multi_threaded);
    CHECK(loss::devices[0].single_threaded && !loss::devices[1].single_threaded);
    wchar_t dump_path[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, dump_path, MAX_PATH);
    *(wcsrchr(dump_path, L'\\') + 1) = 0;
    wcscat_s(dump_path, L"renodx-stall.dmp");
    DeleteFileW(dump_path);
    mock::Swapchain multi_chain;
    multi_chain.owner = &multi_threaded;
    // Frames stop with no device lost in this process and no switch in the ini (a long load): the line, no file.
    loss::stall_log_ms = 2000;
    PresentFrame(&multi_chain);
    Sleep(3500);
    CHECK(Logged("No frame for 2 s") == 1 && Logged("Every thread's place when the frames stopped (") == 0);
    CHECK(GetFileAttributesW(dump_path) == INVALID_FILE_ATTRIBUTES);
    // The ini's switch: the file too.
    loss::stall_dump_always = true;
    PresentFrame(&multi_chain);
    Sleep(3500);
    CHECK(Logged("No frame for 2 s") == 2 && Logged("Every thread's place when the frames stopped (") == 1);
    CHECK(GetFileAttributesW(dump_path) != INVALID_FILE_ATTRIBUTES);
    loss::stall_dump_always = false;
    loss::stall_log_ms = 20000;
    Sleep(2500);
    CHECK(AskedOffThread(single_threaded.native.Get(), this_thread) == 0);
    CHECK(AskedOffThread(multi_threaded.native.Get(), this_thread) >= 1);
    CHECK(loss::removal_check_wanted);
    const size_t removals = Logged("GPU reset: the game's device removed");
    Remove(single_threaded.native.Get());
    Remove(multi_threaded.native.Get());
    Sleep(2500);
    // The watch found the one it may ask; the other waits for its own thread's present.
    CHECK(Logged("GPU reset: the game's device removed") == removals + 1);
    const size_t asked_before = AskedOnThread(single_threaded.native.Get(), this_thread);
    mock::Swapchain chain;
    chain.owner = &single_threaded;
    loss::OnPresent(nullptr, &chain, nullptr, nullptr, 0, nullptr);
    CHECK(AskedOnThread(single_threaded.native.Get(), this_thread) == asked_before + 1);
    CHECK(Logged("GPU reset: the game's device removed") == removals + 2);
    CHECK(AskedOffThread(single_threaded.native.Get(), this_thread) == 0);
    // No second line for the same device.
    Sleep(1500);
    loss::OnPresent(nullptr, &chain, nullptr, nullptr, 0, nullptr);
    CHECK(Logged("GPU reset: the game's device removed") == removals + 2);
    // The frame thread faults and its handler takes its time (a game's crash reporter): after 20 s one line with that
    // thread's place, a module and an offset; on x64 a second one naming the fault; and, a device having been lost in
    // this process, every thread's place in a file.
    DeleteFileW(dump_path);
    const HANDLE frame_thread = CreateThread(nullptr, 0, FaultingFrameThread, &multi_chain, 0, &faulting_thread_id);
    Sleep(21500);
    CHECK(Logged("No frame for 20 s") == 1);
    {
      const std::unique_lock lock(log_mutex);
      const auto line = std::ranges::find_if(log_lines, [](const std::string& text) { return text.find("No frame for 20 s") != std::string::npos; });
      CHECK(line->find("the frame thread at: ") != std::string::npos && line->find("+0x") != std::string::npos);
      std::printf("%s\n", line->c_str());
#if defined(_WIN64)
      const auto fault = std::ranges::find_if(log_lines, [](const std::string& text) { return text.find("is handling an exception") != std::string::npos; });
      CHECK(fault != log_lines.end());
      CHECK(fault->find("0xC0000005 at device_loss.exe+0x") != std::string::npos);
      std::printf("%s\n", fault->c_str());
#endif
    }
    CHECK(Logged("Every thread's place when the frames stopped (") == 2 && Logged("could not be written") == 0);
    {
      // The file as a debugger reads it: the faulting thread first, this thread too, each with registers in this exe or
      // a system module and a stack that starts at its stack pointer; this exe among the modules.
      const HANDLE file = CreateFileW(dump_path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
      CHECK(file != INVALID_HANDLE_VALUE);
      std::vector<uint8_t> dump(GetFileSize(file, nullptr));
      DWORD read = 0;
      CHECK(ReadFile(file, dump.data(), static_cast<DWORD>(dump.size()), &read, nullptr) != FALSE && read == dump.size());
      CloseHandle(file);
      const auto* header = reinterpret_cast<const MINIDUMP_HEADER*>(dump.data());
      CHECK(header->Signature == MINIDUMP_SIGNATURE && header->NumberOfStreams == 5);
      const auto* directory = reinterpret_cast<const MINIDUMP_DIRECTORY*>(dump.data() + header->StreamDirectoryRva);
      const MINIDUMP_THREAD_LIST* thread_list = nullptr;
      const MINIDUMP_MODULE_LIST* module_list = nullptr;
      for (ULONG32 index = 0; index < header->NumberOfStreams; ++index) {
        CHECK(directory[index].Location.Rva + directory[index].Location.DataSize <= dump.size());
        if (directory[index].StreamType == ThreadListStream) thread_list = reinterpret_cast<const MINIDUMP_THREAD_LIST*>(dump.data() + directory[index].Location.Rva);
        if (directory[index].StreamType == ModuleListStream) module_list = reinterpret_cast<const MINIDUMP_MODULE_LIST*>(dump.data() + directory[index].Location.Rva);
      }
      CHECK(thread_list != nullptr && module_list != nullptr);
      CHECK(thread_list->NumberOfThreads >= 2 && thread_list->Threads[0].ThreadId == faulting_thread_id);
      bool this_thread_listed = false;
      for (ULONG32 index = 0; index < thread_list->NumberOfThreads; ++index) {
        const MINIDUMP_THREAD& listed = thread_list->Threads[index];
        CHECK(listed.ThreadId != GetThreadId(loss::watch_thread));
        CHECK(listed.ThreadContext.DataSize == sizeof(CONTEXT) && listed.ThreadContext.Rva + sizeof(CONTEXT) <= dump.size());
        CHECK(listed.Stack.Memory.Rva + listed.Stack.Memory.DataSize <= dump.size());
        const auto* context = reinterpret_cast<const CONTEXT*>(dump.data() + listed.ThreadContext.Rva);
#if defined(_WIN64)
        CHECK(listed.Stack.StartOfMemoryRange == context->Rsp);
#else
        CHECK(listed.Stack.StartOfMemoryRange == context->Esp);
#endif
        if (listed.ThreadId == this_thread || listed.ThreadId == faulting_thread_id) CHECK(listed.Stack.Memory.DataSize >= 256);
        this_thread_listed |= listed.ThreadId == this_thread;
      }
      CHECK(this_thread_listed);
      bool exe_listed = false;
      for (ULONG32 index = 0; index < module_list->NumberOfModules; ++index) {
        const MINIDUMP_MODULE& listed = module_list->Modules[index];
        if (listed.BaseOfImage != reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr))) continue;
        const auto* name = reinterpret_cast<const MINIDUMP_STRING*>(dump.data() + listed.ModuleNameRva);
        exe_listed = std::wstring(name->Buffer, name->Length / sizeof(wchar_t)).ends_with(L"device_loss.exe") && listed.SizeOfImage != 0
                     && listed.TimeDateStamp != 0;
      }
      CHECK(exe_listed);
      std::printf("stall dump: %u threads, %u modules, %zu KB\n", thread_list->NumberOfThreads, module_list->NumberOfModules, dump.size() / 1024);
    }
    // The thread leaves its handler: no thread was left stopped.
    CHECK(WaitForSingleObject(frame_thread, 30000) == WAIT_OBJECT_0);
    CloseHandle(frame_thread);
    // Kept for run.ps1's debugger: the next step writes over the file.
    std::wstring first_dump = dump_path;
    first_dump.replace(first_dump.size() - 4, 4, L"-first.dmp");
    CHECK(CopyFileW(dump_path, first_dump.c_str(), FALSE) != FALSE);
    // Threads that live in the heap and the loader, sampled and dumped 200 times: a lock taken while one of them is
    // stopped inside it would stop the sampler for good.
    {
      std::atomic_bool stop = false;
      std::vector<std::thread> busy;
      for (int index = 0; index < 8; ++index) {
        busy.emplace_back([&stop, index] {
          while (!stop) {
            std::vector<std::string> blocks;
            for (int block = 0; block < 64; ++block) blocks.emplace_back(static_cast<size_t>(64 + block * 16), 'x');
            if (index % 2 == 0) {
              FreeLibrary(LoadLibraryW(L"version.dll"));
              GetModuleHandleW(L"kernel32.dll");
            }
          }
        });
      }
      loss::present_thread = GetThreadId(busy[0].native_handle());
      std::atomic_int done = 0;
      const ULONGLONG started = GetTickCount64();
      std::thread sampler([&done] {
        for (int round = 0; round < 200; ++round) {
          loss::LogStall(20000, true);
          ++done;
        }
      });
      while (done < 200 && GetTickCount64() - started < 120000) Sleep(50);
      const ULONGLONG took = GetTickCount64() - started;
      if (done < 200) {
        std::printf("FAIL: the stall dump stopped after %d of 200 beside busy threads\n", done.load());
        std::fflush(stdout);
        TerminateProcess(GetCurrentProcess(), 1);
      }
      stop = true;
      sampler.join();
      for (auto& thread : busy) thread.join();
      std::printf("stall dump beside 8 busy threads: 200 of 200, %.1f ms each\n", static_cast<double>(took) / 200.0);
      CHECK(Logged("could not be written") == 0);
    }
    CHECK(AskedOffThread(single_threaded.native.Get(), this_thread) == 0);
    loss::OnDestroyDevice(&single_threaded);
    loss::OnDestroyDevice(&multi_threaded);
    Reset();
  }

  // 5. The line-sweep AO's kept depth and camera never cross to another device (a new device beside the old one), and
  // go with a destroyed one.
  {
    namespace sweep = tw::line_sweep_ao;
    mock::Device old_device;
    mock::Device new_device;
    mock::CommandList old_list;
    mock::CommandList new_list;
    CHECK(MakeDevice(&old_device, &old_list.native));
    CHECK(MakeDevice(&new_device, &new_list.native));
    old_list.owner = &old_device;
    new_list.owner = &new_device;
    const D3D11_TEXTURE2D_DESC depth_desc = {.Width = 8, .Height = 8, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT,
                                             .SampleDesc = {.Count = 1}, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_BUFFER_DESC camera_desc = {.ByteWidth = 64, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    for (mock::CommandList* list : {&old_list, &new_list}) {
      ComPtr<ID3D11Texture2D> texture;
      ComPtr<ID3D11ShaderResourceView> depth;
      ComPtr<ID3D11Buffer> camera;
      CHECK(SUCCEEDED(list->owner->native->CreateTexture2D(&depth_desc, nullptr, &texture)));
      CHECK(SUCCEEDED(list->owner->native->CreateShaderResourceView(texture.Get(), nullptr, &depth)));
      CHECK(SUCCEEDED(list->owner->native->CreateBuffer(&camera_desc, nullptr, &camera)));
      list->native->CSSetShaderResources(0, 1, depth.GetAddressOf());
      list->native->CSSetConstantBuffers(0, 1, camera.GetAddressOf());
      sweep::KeepComputeDepth(list, 0);
      sweep::KeepComputeCamera(list, 0);
      CHECK(sweep::internal::depth == depth.Get() && sweep::internal::camera == camera.Get());
      list->native->ClearState();
      depth->AddRef();
      CHECK(depth->Release() == 2);
      if (list == &old_list) {
        // Another device's end leaves what is kept.
        sweep::OnDestroyDevice(&new_device);
        CHECK(sweep::internal::depth == depth.Get() && sweep::internal::camera == camera.Get());
        // The game's next collect is on its new device: skipped, nothing of the old device bound or held.
        CHECK(!sweep::OnCollect(&new_list, true, true, 0, 1));
        CHECK(sweep::internal::own_device == new_device.native.Get());
        ComPtr<ID3D11ShaderResourceView> bound_depth;
        ComPtr<ID3D11Buffer> bound_camera;
        new_list.native->CSGetShaderResources(1, 1, &bound_depth);
        new_list.native->CSGetConstantBuffers(0, 1, &bound_camera);
        CHECK(!bound_depth && !bound_camera);
      } else {
        sweep::OnDestroyDevice(&new_device);
        CHECK(sweep::internal::own_device == nullptr);
      }
      CHECK(sweep::internal::depth == nullptr && sweep::internal::camera == nullptr);
      depth->AddRef();
      CHECK(depth->Release() == 1);
      camera->AddRef();
      CHECK(camera->Release() == 1);
    }
  }

  // 6. The no-frame line after a loss: said once for a game in front and for one that does not answer, not for one in the
  // background, minimised or drawing; a game whose Presents all fail has not drawn. Every game goes on (exit 0 is the
  // child's own).
  int skipped = 0;
  for (size_t index = 0; index < std::size(modes); ++index) {
    DWORD exit_code = STILL_ACTIVE;
    if (WaitForSingleObject(children[index], 60000) != WAIT_OBJECT_0) TerminateProcess(children[index], 99);
    WaitForSingleObject(children[index], 5000);
    GetExitCodeProcess(children[index], &exit_code);
    CloseHandle(children[index]);
    std::printf("no-frame line, %ls: exit %lu\n", modes[index], exit_code);
    if (exit_code == SKIPPED) {
      ++skipped;
      continue;
    }
    CHECK(exit_code == 0);
  }
  std::printf("PASS (%d no-frame cases skipped: the window could not be put in front or kept behind)\n", skipped);
  return 0;
}

int wmain(int argc, wchar_t** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);  // a crash keeps every line printed before it (R-670)
  reshade::internal::get_reshade_module_handle(GetModuleHandleW(nullptr));
  if (argc > 1) return Child(argv[1]);
  return Parent(argv[0]);
}
