// The view filter (src/utils/resource.hpp ViewFilterData, resource_upgrade.hpp GetResourceViewClone) against the locked
// lookup it skips. Each part runs in a child process of its own (the filter's OFF is sticky for a process, the shared
// blocks live as long as it). ReShade's exports are mocked here; partner.cpp is a second module built with the filter,
// old.cpp an add-on built before it. Parts (the design's T1, utils_view_memo.md section 5, for the filter alone):
//  random      200,000 random operations over two devices (resource / view init and destroy, hot-swap activate and
//              deactivate, GetResourceClone(activate), resource destroy and its after-destroy pass, wrapper writes,
//              construct-path upserts, CloneResourceView), lookups with all 8 option combinations: every answer the
//              oracle's. CONTROL: a write without the protocol is answered wrong until the self-check (its view's frame
//              phase) turns the filter off.
//  check       the same with RENODX_RESOURCE_MEMO_CHECK=1: 0 mismatches; the control's mismatch logged, the map's answer.
//  threads_*   threads started before the partner DLL is loaded; 2 writers, 3 readers, a thread starting and ending
//              short threads, 10 s, all in the partner; barrier rounds compare every handle of both modules with the
//              oracle. _check: both modules read, every filter answer checked (0 mismatches); _fast: both read, the
//              self-check only (never off); _partner_writes: the partner writes without reading.
//  reuse       handle reuse after destroy and of a live entry; an init callback looking up another view inside the lock.
//  sticky      a pointer-form GetResourceViewInfo turns the filter off (one line); right answers after.
//  old_*       an add-on without the protocol: before the reader's attach (off at attach, its file named); after it
//              (CONTROL: its write answered wrong until the init_device / present check turns the filter off); tokens,
//              not counts (an old module plus a token without a module).
//  pinned      the reader detached and attached again without FreeLibrary; a second thread checking while a partner
//              attaches and detaches 200 times (never off).
//  memo0/memo1 RENODX_RESOURCE_MEMO=0: off (an info line: the A/B base), no bits set, right answers; =1: a module
//              without the flag reads.
//  interest    writes before any reader set no bits; the first reader's walk sets the bits of the views enabled before.
//  full        every module slot taken: off.
//  cost        ns a call: the locked lookup and the filter's answer, one thread and four.
//  push        T-F2a / T-F2b (d_r1592_1209): 200,000 random pushes through OnPushDescriptors (gate, view filter scan,
//              body) against the gate at the change's parent, each arm its own process, logs compared field by field;
//              T-F2b: get_device() calls 0 on a push whose views are all handle 0 or settled by the filter (settling:
//              Release only), else the oracle's. Changed 12-09 on ATN's go, after the Debug data: the bar said "Debug:
//              the oracle on every push", but the scan also returns on an all-zero push in Debug, where the body would
//              find no view to clone, so 0 calls is right there too (the checker already counted those as settled).
// Debug builds: the workload destroys no view (common.hpp DESTROY_VIEWS, same date and go).
#include <windows.h>

#include <bit>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <format>
#include <set>
#include <string>
#include <vector>

#include "test/part_names.hpp"
#include "test/tw_view_filter/common.hpp"

namespace test = view_filter_test;
namespace resource = renodx::utils::resource;
namespace upgrade = renodx::utils::resource::upgrade;
using api_event = reshade::addon_event;

#define CHECK(x)                                                     \
  do {                                                               \
    if (!(x)) {                                                      \
      std::printf("FAIL %s line %d: %s\n", part, __LINE__, #x);      \
      std::fflush(stdout);                                           \
      return 1;                                                      \
    }                                                                \
  } while (false)

#if defined(_WIN64)
constexpr const wchar_t* ARCH = L"amd64";
#else
constexpr const wchar_t* ARCH = L"x86";
#endif

// ---- ReShade: the exports the utilities call, the event lists, the log.
static std::array<std::vector<void*>, 512> event_lists;
static std::mutex log_mutex;
static std::vector<std::string> warnings;
static std::vector<std::string> infos;
static std::vector<std::string> errors;
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int level, const char* message) {
  const std::unique_lock lock(log_mutex);
  // The first 10,000 lines a level (erase_pointer_form's race turns erase off, and logs it, millions of times).
  const auto keep = [message](std::vector<std::string>* lines) {
    if (lines->size() < 10000u) lines->emplace_back(message);
  };
  if (level == static_cast<int>(reshade::log::level::warning)) keep(&warnings);
  if (level == static_cast<int>(reshade::log::level::info)) keep(&infos);
  if (level == static_cast<int>(reshade::log::level::error)) keep(&errors);
}
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t*) { return false; }
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
__declspec(dllexport) void ReShadeRegisterEvent(api_event ev, void* callback) { event_lists[static_cast<size_t>(ev)].push_back(callback); }
__declspec(dllexport) void ReShadeRegisterEventForAddon(void*, api_event ev, void* callback) { event_lists[static_cast<size_t>(ev)].push_back(callback); }
__declspec(dllexport) void ReShadeUnregisterEvent(api_event ev, void* callback) { std::erase(event_lists[static_cast<size_t>(ev)], callback); }
__declspec(dllexport) void ReShadeUnregisterEventForAddon(void*, api_event ev, void* callback) { std::erase(event_lists[static_cast<size_t>(ev)], callback); }
}

static size_t CountLog(const std::vector<std::string>& lines, const char* text) {
  const std::unique_lock lock(log_mutex);
  return std::ranges::count_if(lines, [text](const std::string& line) { return line.find(text) != std::string::npos; });
}

static void InitDevice(reshade::api::device* device) {
  const auto list = event_lists[static_cast<size_t>(api_event::init_device)];
  for (void* callback : list) reinterpret_cast<void (*)(reshade::api::device*)>(callback)(device);
}

struct Swapchain : reshade::api::swapchain {
  test::Device* device = nullptr;
  std::array<uint64_t, 2> buffers = {};
  uint64_t get_native() const override { return 0u; }
  void get_private_data(const uint8_t guid[16], uint64_t* data) const override { *data = 0u; }
  void set_private_data(const uint8_t guid[16], const uint64_t data) override {}
  reshade::api::device* get_device() override { return device; }
  void* get_hwnd() const override { return nullptr; }
  reshade::api::resource get_back_buffer(uint32_t index) override { return {buffers[index]}; }
  uint32_t get_back_buffer_count() const override { return static_cast<uint32_t>(buffers.size()); }
  uint32_t get_current_back_buffer_index() const override { return 0u; }
  bool check_color_space_support(reshade::api::color_space color_space) const override { return false; }
  reshade::api::color_space get_color_space() const override { return reshade::api::color_space::srgb_nonlinear; }
};

static void Present(test::Device* device) {
  Swapchain swapchain;
  swapchain.device = device;
  const auto list = event_lists[static_cast<size_t>(api_event::present)];
  for (void* callback : list) {
    reinterpret_cast<reshade::addon_event_traits<api_event::present>::decl>(callback)(nullptr, &swapchain, nullptr, nullptr, 0u, nullptr);
  }
}

static void Attach(bool read, bool erase = false) {
  resource::use_view_filter = read;
  resource::use_resource_erase = erase;
  upgrade::Use(DLL_PROCESS_ATTACH);
}

static HMODULE LoadTestDll(const wchar_t* stem) {
  std::wstring path(MAX_PATH, L'\0');
  path.resize(GetModuleFileNameW(nullptr, path.data(), MAX_PATH));
  path = path.substr(0, path.find_last_of(L'\\') + 1) + stem + L"_" + ARCH + L".dll";
  return LoadLibraryW(path.c_str());
}

template <typename T>
static T Export(HMODULE module, const char* name) {
  return reinterpret_cast<T>(GetProcAddress(module, name));
}

static bool FilterOff() {
  return (resource::view_filter.data->control.load() & resource::VIEW_FILTER_OFF) != 0u;
}

// The CONTROLs below run in Release only (12-09, on ATN's go, after the Debug data): a CONTROL needs the filter to
// answer (NDEBUG). In Debug every lookup is the locked one, and the control's first lookup turns the filter off as a
// mismatch, so the checks after it would test something else.
#ifdef NDEBUG
constexpr bool FILTER_ANSWERS = true;
#else
constexpr bool FILTER_ANSWERS = false;
#endif

// A view enabled behind the filter's back: on a live resource, a clone, clone_enabled set by a raw write (no bit). The
// right answer for {require_enabled} is its clone; a filter that trusts the bit answers 0. Its bit clear, and outside
// this frame's self-check phase (so one lookup is answered by the filter).
static uint64_t UnprotectedView(test::Workload* workload, void (*raw_enable)(uint64_t)) {
  uint64_t handle = 0u;
  do {
    handle = workload->device->Fresh();
  } while (test::BitSet(handle) || ((resource::ViewFilterIndex(handle) ^ resource::view_filter_phase.load()) % resource::VIEW_FILTER_SELF_CHECK_FRAMES) == 0u);
  resource::UpsertResourceViewInfo({handle}, [&](resource::ResourceViewInfo* info, bool) {
    info->original_resource = {workload->resources[0]};
    info->clone = {workload->device->Fresh()};
  });
  if (raw_enable != nullptr) {
    raw_enable(handle);
  } else {
    resource::shared.data->resource_view_infos.modify_if(handle, [](std::pair<const uint64_t, resource::ResourceViewInfo>& pair) {
      pair.second.clone_enabled = true;
    });
  }
  return handle;
}

static void RandomRun(test::Workload* first, test::Workload* second, int operations, uint32_t seed, test::Counts* counts) {
  std::mt19937 random(seed);
  for (int index = 0; index < operations; ++index) {
    test::Workload* workload = (random() % 2u == 0u) ? first : second;
    if (random() % 10u < 6u) {
      test::Lookup(workload->AnyHandle(), test::ALL_OPTIONS[random() % test::ALL_OPTIONS.size()], counts);
    } else {
      workload->Write(counts);
    }
  }
}

// Every handle of the workloads with this module's lookups (no writer running).
static uint64_t VerifyAll(test::Workload* first, test::Workload* second) {
  test::Counts counts;
  for (test::Workload* workload : {first, second}) {
    for (const uint64_t handle : workload->views) {
      for (const auto& options : test::ALL_OPTIONS) {
        if (!options.allow_create) test::Lookup(handle, options, &counts);
      }
    }
    for (const uint64_t handle : workload->extra) {
      for (const auto& options : test::ALL_OPTIONS) {
        if (!options.allow_create) test::Lookup(handle, options, &counts);
      }
    }
  }
  return counts.wrong;
}

static std::vector<uint64_t> Handles(test::Workload* first, test::Workload* second) {
  std::vector<uint64_t> handles;
  for (test::Workload* workload : {first, second}) {
    handles.insert(handles.end(), workload->views.begin(), workload->views.end());
    handles.insert(handles.end(), workload->extra.begin(), workload->extra.end());
  }
  return handles;
}

// Every view whose clone_enabled is true has its bit (the filter's invariant once a reader walked).
static size_t MissingBits() {
  size_t missing = 0u;
  resource::shared.data->resource_view_infos.for_each([&](const std::pair<const uint64_t, resource::ResourceViewInfo>& pair) {
    if (pair.second.clone_enabled && !test::BitSet(pair.first)) ++missing;
  });
  return missing;
}

static size_t SetBits() {
  size_t set = 0u;
  for (const auto& word : resource::view_filter.data->enabled_bits) set += std::popcount(word.load());
  return set;
}

// ---- The push part (T-F2a / T-F2b, d_r1592_1209 R-1592 F2): upgrade::OnPushDescriptors (the gate, the view filter's
// scan, the body) against the oracle arm, the gate at the change's parent (8f7f30de9) copied below in front of the same
// body (the change leaves UpgradePushDescriptors untouched). Each arm runs in a process of its own ("--push-arm") on the
// same seeded pushes and states; the part compares the two logs line by line: every field and descriptor byte the body
// pushed, the clone creations, the filter's check counters and its off / mismatch lines (T-F2a). T-F2b: get_device()
// calls a push: 0 for a push whose views are all handle 0 or settled by the filter (settling: Release only), else the
// oracle's.
namespace view_filter_push {
namespace api = reshade::api;

namespace mock {
// The type, not tests.cpp's namespace alias of the same name.
using reshade::api::resource;
using namespace reshade::api;

struct D3D12Device : test::Device {
  device_api get_api() const override { return device_api::d3d12; }
};

inline size_t DescriptorSize(descriptor_type type) {
  switch (type) {
    case descriptor_type::sampler_with_resource_view:
      return sizeof(sampler_with_resource_view);
    case descriptor_type::constant_buffer:
    case descriptor_type::shader_storage_buffer:
      return sizeof(buffer_range);
    default:
      return sizeof(uint64_t);
  }
}

// Records what reaches it: get_device() calls and the push_descriptors call, every field and descriptor byte.
struct CommandList : command_list {
  device* owner = nullptr;
  uint32_t list_index = 0u;
  uint64_t get_device_calls = 0u;
  std::string pushed;
  uint64_t get_native() const override { return 0u; }
  device* get_device() override {
    ++get_device_calls;
    return owner;
  }
  void push_descriptors(shader_stage stages, pipeline_layout layout, uint32_t param, const descriptor_table_update& update) override {
    pushed += std::format("pushed list {} stages {:x} layout {:x} param {} table {:x} binding {} array_offset {} count {} type {} bytes ", list_index,
                          static_cast<uint32_t>(stages), layout.handle, param, update.table.handle, update.binding, update.array_offset, update.count,
                          static_cast<uint32_t>(update.type));
    const auto* bytes = static_cast<const uint8_t*>(update.descriptors);
    for (size_t index = 0; index < update.count * DescriptorSize(update.type); ++index) pushed += std::format("{:02x}", bytes[index]);
    pushed += ' ';
  }
  void get_private_data(const uint8_t guid[16], uint64_t* data) const override { throw std::runtime_error("unexpected call: get_private_data"); }
  void set_private_data(const uint8_t guid[16], const uint64_t data) override { throw std::runtime_error("unexpected call: set_private_data"); }
  void barrier(uint32_t count, const resource* resources, const resource_usage* old_states, const resource_usage* new_states) override { throw std::runtime_error("unexpected call: barrier"); }
  void begin_render_pass(uint32_t count, const render_pass_render_target_desc* rts, const render_pass_depth_stencil_desc* ds = nullptr) override { throw std::runtime_error("unexpected call: begin_render_pass"); }
  void end_render_pass() override { throw std::runtime_error("unexpected call: end_render_pass"); }
  void bind_render_targets_and_depth_stencil(uint32_t count, const resource_view* rtvs, resource_view dsv = {0}) override { throw std::runtime_error("unexpected call: bind_render_targets_and_depth_stencil"); }
  void bind_pipeline(pipeline_stage stages, pipeline pipeline) override { throw std::runtime_error("unexpected call: bind_pipeline"); }
  void bind_pipeline_states(uint32_t count, const dynamic_state* states, const uint32_t* values) override { throw std::runtime_error("unexpected call: bind_pipeline_states"); }
  void bind_viewports(uint32_t first, uint32_t count, const viewport* viewports) override { throw std::runtime_error("unexpected call: bind_viewports"); }
  void bind_scissor_rects(uint32_t first, uint32_t count, const rect* rects) override { throw std::runtime_error("unexpected call: bind_scissor_rects"); }
  void push_constants(shader_stage stages, pipeline_layout layout, uint32_t param, uint32_t first, uint32_t count, const void* values) override { throw std::runtime_error("unexpected call: push_constants"); }
  void bind_descriptor_tables(shader_stage stages, pipeline_layout layout, uint32_t first, uint32_t count, const descriptor_table* tables) override { throw std::runtime_error("unexpected call: bind_descriptor_tables"); }
  void bind_index_buffer(resource buffer, uint64_t offset, uint32_t index_size) override { throw std::runtime_error("unexpected call: bind_index_buffer"); }
  void bind_vertex_buffers(uint32_t first, uint32_t count, const resource* buffers, const uint64_t* offsets, const uint32_t* strides) override { throw std::runtime_error("unexpected call: bind_vertex_buffers"); }
  void bind_stream_output_buffers(uint32_t first, uint32_t count, const resource* buffers, const uint64_t* offsets, const uint64_t* max_sizes, const resource* counter_buffers, const uint64_t* counter_offsets) override { throw std::runtime_error("unexpected call: bind_stream_output_buffers"); }
  void draw(uint32_t vertex_count, uint32_t instance_count, uint32_t first_vertex, uint32_t first_instance) override { throw std::runtime_error("unexpected call: draw"); }
  void draw_indexed(uint32_t index_count, uint32_t instance_count, uint32_t first_index, int32_t vertex_offset, uint32_t first_instance) override { throw std::runtime_error("unexpected call: draw_indexed"); }
  void dispatch(uint32_t group_count_x, uint32_t group_count_y, uint32_t group_count_z) override { throw std::runtime_error("unexpected call: dispatch"); }
  void draw_or_dispatch_indirect(indirect_command type, resource buffer, uint64_t offset, uint32_t draw_count, uint32_t stride) override { throw std::runtime_error("unexpected call: draw_or_dispatch_indirect"); }
  void copy_resource(resource source, resource dest) override { throw std::runtime_error("unexpected call: copy_resource"); }
  void copy_buffer_region(resource source, uint64_t source_offset, resource dest, uint64_t dest_offset, uint64_t size) override { throw std::runtime_error("unexpected call: copy_buffer_region"); }
  void copy_buffer_to_texture(resource source, uint64_t source_offset, uint32_t row_length, uint32_t slice_height, resource dest, uint32_t dest_subresource, const subresource_box* dest_box = nullptr) override { throw std::runtime_error("unexpected call: copy_buffer_to_texture"); }
  void copy_texture_region(resource source, uint32_t source_subresource, const subresource_box* source_box, resource dest, uint32_t dest_subresource, const subresource_box* dest_box, filter_mode filter = filter_mode::min_mag_mip_point) override { throw std::runtime_error("unexpected call: copy_texture_region"); }
  void copy_texture_to_buffer(resource source, uint32_t source_subresource, const subresource_box* source_box, resource dest, uint64_t dest_offset, uint32_t row_length = 0, uint32_t slice_height = 0) override { throw std::runtime_error("unexpected call: copy_texture_to_buffer"); }
  void resolve_texture_region(resource source, uint32_t source_subresource, const subresource_box* source_box, resource dest, uint32_t dest_subresource, uint32_t dest_x, uint32_t dest_y, uint32_t dest_z, format format) override { throw std::runtime_error("unexpected call: resolve_texture_region"); }
  void clear_depth_stencil_view(resource_view dsv, const float* depth, const uint8_t* stencil, uint32_t rect_count = 0, const rect* rects = nullptr) override { throw std::runtime_error("unexpected call: clear_depth_stencil_view"); }
  void clear_render_target_view(resource_view rtv, const float color[4], uint32_t rect_count = 0, const rect* rects = nullptr) override { throw std::runtime_error("unexpected call: clear_render_target_view"); }
  void clear_unordered_access_view_uint(resource_view uav, const uint32_t values[4], uint32_t rect_count = 0, const rect* rects = nullptr) override { throw std::runtime_error("unexpected call: clear_unordered_access_view_uint"); }
  void clear_unordered_access_view_float(resource_view uav, const float values[4], uint32_t rect_count = 0, const rect* rects = nullptr) override { throw std::runtime_error("unexpected call: clear_unordered_access_view_float"); }
  void generate_mipmaps(resource_view srv) override { throw std::runtime_error("unexpected call: generate_mipmaps"); }
  void begin_query(query_heap heap, query_type type, uint32_t index) override { throw std::runtime_error("unexpected call: begin_query"); }
  void end_query(query_heap heap, query_type type, uint32_t index) override { throw std::runtime_error("unexpected call: end_query"); }
  void copy_query_heap_results(query_heap heap, query_type type, uint32_t first, uint32_t count, resource dest, uint64_t dest_offset, uint32_t stride) override { throw std::runtime_error("unexpected call: copy_query_heap_results"); }
  void begin_debug_event(const char* label, const float color[4] = nullptr) override { throw std::runtime_error("unexpected call: begin_debug_event"); }
  void end_debug_event() override { throw std::runtime_error("unexpected call: end_debug_event"); }
  void insert_debug_marker(const char* label, const float color[4] = nullptr) override { throw std::runtime_error("unexpected call: insert_debug_marker"); }
  void dispatch_mesh(uint32_t group_count_x, uint32_t group_count_y, uint32_t group_count_z) override { throw std::runtime_error("unexpected call: dispatch_mesh"); }
  void dispatch_rays(uint64_t raygen_gpu_address, uint64_t raygen_size, uint64_t miss_gpu_address, uint64_t miss_size, uint64_t miss_stride, uint64_t hit_group_gpu_address, uint64_t hit_group_size, uint64_t hit_group_stride, uint64_t callable_gpu_address, uint64_t callable_size, uint64_t callable_stride, uint32_t width, uint32_t height, uint32_t depth) override { throw std::runtime_error("unexpected call: dispatch_rays"); }
  void copy_acceleration_structure(resource_view source, resource_view dest, acceleration_structure_copy_mode mode) override { throw std::runtime_error("unexpected call: copy_acceleration_structure"); }
  void build_acceleration_structure(acceleration_structure_type type, acceleration_structure_build_flags flags, uint32_t input_count, const acceleration_structure_build_input* inputs, resource scratch, uint64_t scratch_offset, resource_view source, resource_view dest, acceleration_structure_build_mode mode) override { throw std::runtime_error("unexpected call: build_acceleration_structure"); }
  void query_acceleration_structures(uint32_t count, const resource_view* acceleration_structures, query_heap heap, query_type type, uint32_t first) override { throw std::runtime_error("unexpected call: query_acceleration_structures"); }
  void update_buffer_region(const void* data, resource dest, uint64_t dest_offset, uint64_t size) override { throw std::runtime_error("unexpected call: update_buffer_region"); }
  void update_texture_region(const subresource_data& data, resource dest, uint32_t dest_subresource, const subresource_box* dest_box = nullptr) override { throw std::runtime_error("unexpected call: update_texture_region"); }
  void begin_render_pass2(uint32_t count, const render_pass_render_target_desc* rts, const render_pass_depth_stencil_desc* ds, render_pass_flags flags) override { throw std::runtime_error("unexpected call: begin_render_pass2"); }
  void bind_descriptor_tables2(shader_stage stages, pipeline_layout layout, uint32_t first, uint32_t count, const descriptor_table* tables, uint32_t dynamic_offset_count, const uint32_t* dynamic_offsets) override { throw std::runtime_error("unexpected call: bind_descriptor_tables2"); }
};

}  // namespace mock

// The oracle arm: OnPushDescriptors at the change's parent (8f7f30de9), copied.
inline void OraclePushDescriptors(api::command_list* cmd_list, api::shader_stage stages, api::pipeline_layout layout, uint32_t layout_param,
                                  const api::descriptor_table_update& update) {
  if (update.count == 0u) return;
  switch (update.type) {
    case api::descriptor_type::sampler_with_resource_view:
    case api::descriptor_type::texture_shader_resource_view:
    case api::descriptor_type::texture_unordered_access_view:
    case api::descriptor_type::buffer_shader_resource_view:
    case api::descriptor_type::buffer_unordered_access_view:
    case api::descriptor_type::acceleration_structure:
      break;
    default:
      return;
  }
  return upgrade::internal::UpgradePushDescriptors(cmd_list, stages, layout, layout_param, update);
}

// The test's own copy of the rule that settles a view (GetResourceViewClone's lock-free "no clone", NDEBUG only).
inline bool Settled(uint64_t handle) {
#ifdef NDEBUG
  const auto* filter = resource::view_filter.data;
  const uint32_t index = resource::ViewFilterIndex(handle);
  return (filter->control.load() & resource::VIEW_FILTER_OFF) == 0u && !test::BitSet(handle)
         && ((index ^ resource::view_filter_phase.load()) % resource::VIEW_FILTER_SELF_CHECK_FRAMES) != 0u && !resource::view_filter_check.load();
#else
  return false;
#endif
}

constexpr int PUSHES = 200000;

int RunArm(const char* arm, const char* log_path) {
  const bool candidate = std::strcmp(arm, "candidate") == 0;
  Attach(true);
  test::Device d3d11;
  d3d11.base = 0x10000000u;
  mock::D3D12Device d3d12;
  d3d12.base = 0x30000000u;
  InitDevice(&d3d11);
  if (!resource::view_filter_reading.load()) return 2;
  mock::CommandList d3d11_list;
  d3d11_list.owner = &d3d11;
  mock::CommandList d3d12_list;
  d3d12_list.owner = &d3d12;
  d3d12_list.list_index = 1u;
  std::mt19937 random(1592u);
  resource::ResourceUpgradeInfo target = {.new_format = api::format::r16g16b16a16_float, .use_resource_view_cloning = true, .use_resource_view_hot_swap = false};
#ifdef NDEBUG
  constexpr uint32_t KINDS = 5u;  // never enabled, enabled with a clone, enabled without one, 0, destroyed
#else
  constexpr uint32_t KINDS = 4u;  // GetResourceViewClone asserts on a destroyed view in debug builds (both arms alike)
#endif
  // A view of one kind on a fresh resource (resources get the clone target, so a view enabled without a clone gets one).
  const auto make_view = [&](uint32_t kind) -> uint64_t {
    if (kind == 3u) return 0u;
    const uint64_t resource_handle = d3d11.Fresh();
    resource::OnInitResource(&d3d11, d3d11.get_resource_desc({0u}), nullptr, api::resource_usage::shader_resource, {resource_handle});
    resource::UpdateResourceInfo({resource_handle}, [&](resource::ResourceInfo* info) {
      info->clone_target = &target;
      info->clone_enabled = (kind == 2u);
    });
    const uint64_t view = d3d11.Fresh();
    d3d11.SetView(view, resource_handle);
    resource::OnInitResourceView(&d3d11, {resource_handle}, api::resource_usage::shader_resource, api::resource_view_desc(api::format::r8g8b8a8_unorm, 0u, 1u, 0u, 1u), {view});
    if (kind == 1u) {
      const uint64_t clone = d3d11.Fresh();
      resource::UpdateResourceViewInfo({view}, [clone](resource::ResourceViewInfo* info) {
        info->clone_enabled = true;
        info->clone = {clone};
      });
    } else if (kind == 2u) {
      resource::UpdateResourceViewInfo({view}, [](resource::ResourceViewInfo* info) { info->clone_enabled = true; });
    } else if (kind == 4u) {
      resource::OnDestroyResourceView(&d3d11, {view});
    }
    return view;
  };
  std::vector<uint64_t> views;
  for (uint32_t index = 0; index < 64u; ++index) views.push_back(make_view(index % KINDS));
  // State cases: an enabled view without its bit (a write without the protocol: answered wrong while the filter trusts
  // the bit, until the self-check or the check mode sees it); a ViewFilterIndex collision of a never-enabled view with an
  // enabled one (the bit set: the filter cannot settle it).
  const uint64_t unprotected = make_view(0u);
  resource::shared.data->resource_view_infos.modify_if(unprotected, [&](std::pair<const uint64_t, resource::ResourceViewInfo>& pair) {
    pair.second.clone_enabled = true;
    pair.second.clone = {d3d11.Fresh()};
  });
  views[0] = unprotected;
  const uint64_t enabled = views[1];
  uint64_t collision = 0u;
  for (uint64_t candidate_handle = 0x50000000u; collision == 0u; candidate_handle += 16u) {
    if (resource::ViewFilterIndex(candidate_handle) == resource::ViewFilterIndex(enabled)) collision = candidate_handle;
  }
  resource::UpsertResourceViewInfo({collision}, [&](resource::ResourceViewInfo* info, bool) { info->original_resource = {d3d11.Fresh()}; });
  views[2] = collision;
  // Every push's descriptors end where a no-access page starts: a read past them faults.
  SYSTEM_INFO system = {};
  GetSystemInfo(&system);
  auto* pages = static_cast<uint8_t*>(VirtualAlloc(nullptr, system.dwPageSize * 2u, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
  DWORD old_protect = 0u;
  if (pages == nullptr || !VirtualProtect(pages + system.dwPageSize, system.dwPageSize, PAGE_NOACCESS, &old_protect)) return 2;
  FILE* log = std::fopen(log_path, "wb");
  if (log == nullptr) return 2;
  constexpr std::array<api::descriptor_type, 9> TYPES = {api::descriptor_type::sampler, api::descriptor_type::sampler_with_resource_view, api::descriptor_type::texture_shader_resource_view,
                                                    api::descriptor_type::texture_unordered_access_view, api::descriptor_type::buffer_shader_resource_view,
                                                    api::descriptor_type::buffer_unordered_access_view, api::descriptor_type::constant_buffer, api::descriptor_type::shader_storage_buffer,
                                                    api::descriptor_type::acceleration_structure};
  std::vector<uint8_t> descriptors;
  for (int push = 0; push < PUSHES; ++push) {
    // The states: filter reading on / off, check mode, OFF set or clear, the self-check phase.
    if (random() % 64u == 0u) resource::view_filter_reading.store(!resource::view_filter_reading.load());
    if (random() % 64u == 0u) resource::view_filter_check.store(!resource::view_filter_check.load());
    if (random() % 128u == 0u) resource::view_filter.data->control.fetch_xor(resource::VIEW_FILTER_OFF);
    resource::view_filter_phase.store(random() % resource::VIEW_FILTER_SELF_CHECK_FRAMES);
    // Now and then a fresh view of a kind (views enabled without a clone get theirs on their first push).
    if (random() % 512u == 0u) views[3u + (random() % 61u)] = make_view(random() % KINDS);
    const bool on_d3d12 = random() % 8u == 0u;
    api::descriptor_table_update update = {.table = {random() % 4u}, .binding = random() % 8u, .array_offset = random() % 4u};
    if (on_d3d12) {
      // As ReShade raises them on D3D12: count 1, 8 bytes of GPU address (buffer views and acceleration structures).
      constexpr std::array<api::descriptor_type, 3> D3D12_TYPES = {api::descriptor_type::buffer_shader_resource_view, api::descriptor_type::buffer_unordered_access_view,
                                                              api::descriptor_type::acceleration_structure};
      update.type = D3D12_TYPES[random() % D3D12_TYPES.size()];
      update.count = 1u;
      const uint64_t address = 0x7FF000000000ull + (uint64_t{random()} << 8u);
      descriptors.assign(sizeof(address), 0u);
      std::memcpy(descriptors.data(), &address, sizeof(address));
    } else {
      update.type = TYPES[random() % TYPES.size()];
      update.count = random() % 21u;
      descriptors.assign(update.count * mock::DescriptorSize(update.type), 0u);
      for (uint32_t index = 0; index < update.count; ++index) {
        uint8_t* element = descriptors.data() + (index * mock::DescriptorSize(update.type));
        const uint64_t view = views[random() % views.size()];
        const uint64_t other = (uint64_t{random()} << 4u) | 0x1000000000ull;
        if (update.type == api::descriptor_type::sampler_with_resource_view) {
          const uint64_t sampler = (random() % 4u == 0u) ? 0u : other;
          std::memcpy(element, &sampler, sizeof(sampler));
          std::memcpy(element + offsetof(api::sampler_with_resource_view, view), &view, sizeof(view));
        } else if (mock::DescriptorSize(update.type) == sizeof(uint64_t)) {
          std::memcpy(element, (update.type == api::descriptor_type::sampler) ? &other : &view, sizeof(uint64_t));
        } else {
          const api::buffer_range range = {.buffer = {other}, .offset = random() % 256u, .size = 256u};
          std::memcpy(element, &range, sizeof(range));
        }
      }
    }
    // Every 997th push: the unprotected view alone, in its self-check frame. The oracle's body compares it and turns the
    // filter off; a scan that ignored the phase would settle it, and the end line's off count would differ (T-F2a).
    if (push % 997 == 0 && !on_d3d12) {
      update.type = api::descriptor_type::texture_shader_resource_view;
      update.count = 1u;
      descriptors.assign(sizeof(unprotected), 0u);
      std::memcpy(descriptors.data(), &unprotected, sizeof(unprotected));
      resource::view_filter_phase.store(resource::ViewFilterIndex(unprotected) % resource::VIEW_FILTER_SELF_CHECK_FRAMES);
    }
    uint8_t* placed = pages + system.dwPageSize - descriptors.size();
    std::memcpy(placed, descriptors.data(), descriptors.size());
    update.descriptors = placed;
    // T-F2b: a push the scan answers alone (the gate's scan path, every view 0 or settled).
    bool all_settled = update.count > 0u && update.type != api::descriptor_type::acceleration_structure && update.type != api::descriptor_type::sampler
                       && update.type != api::descriptor_type::constant_buffer && update.type != api::descriptor_type::shader_storage_buffer
                       && resource::view_filter_reading.load();
    const size_t stride = mock::DescriptorSize(update.type);
    const size_t view_offset = (update.type == api::descriptor_type::sampler_with_resource_view) ? offsetof(api::sampler_with_resource_view, view) : 0u;
    for (uint32_t index = 0; all_settled && index < update.count; ++index) {
      uint64_t handle = 0u;
      std::memcpy(&handle, placed + (index * stride) + view_offset, sizeof(handle));
      all_settled = (handle == 0u || Settled(handle));
    }
    mock::CommandList& list = on_d3d12 ? d3d12_list : d3d11_list;
    const api::shader_stage stages = static_cast<api::shader_stage>(1u << (random() % 6u));
    const api::pipeline_layout layout = {0xA000u + (random() % 16u)};
    const uint32_t param = random() % 4u;
    list.get_device_calls = 0u;
    list.pushed.clear();
    const uint64_t d3d11_before = d3d11.next.load();
    const uint64_t d3d12_before = d3d12.next.load();
    if (candidate) {
      upgrade::OnPushDescriptors(&list, stages, layout, param, update);
    } else {
      OraclePushDescriptors(&list, stages, layout, param, update);
    }
    std::fprintf(log, "%d settled %d get_device %llu | created %llu %llu %s\n", push, all_settled ? 1 : 0, static_cast<unsigned long long>(list.get_device_calls),
                 static_cast<unsigned long long>(d3d11.next.load() - d3d11_before), static_cast<unsigned long long>(d3d12.next.load() - d3d12_before), list.pushed.c_str());
  }
  std::fprintf(log, "end settled 0 get_device 0 | checked %u races %u mismatches %u off_lines %zu mismatch_lines %zu bits %zu\n", upgrade::view_filter_checked.load(),
               upgrade::view_filter_races.load(), upgrade::view_filter_mismatches.load(), CountLog(warnings, "view filter off"),
               CountLog(warnings, "view filter mismatch"), SetBits());
  std::fclose(log);
  return 0;
}

// Both arms in their own processes, then the logs compared. An earlier run's logs are deleted first, and both arms must
// exit 0: an arm that returns before it opens its log cannot leave a stale passing pair.
int RunPushPart(const char* part) {
  std::wstring exe(MAX_PATH, L'\0');
  exe.resize(GetModuleFileNameW(nullptr, exe.data(), MAX_PATH));
  const std::wstring folder = exe.substr(0, exe.find_last_of(L'\\') + 1);
  for (const wchar_t* arm : {L"candidate", L"oracle"}) {
    const std::wstring log_path = folder + L"push_" + arm + L".log";
    CHECK(DeleteFileW(log_path.c_str()) || GetLastError() == ERROR_FILE_NOT_FOUND);
    std::wstring command = L"\"" + exe + L"\" --push-arm " + arm + L" \"" + log_path + L"\"";
    STARTUPINFOW startup = {.cb = sizeof(STARTUPINFOW)};
    PROCESS_INFORMATION process = {};
    CHECK(CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, 0u, nullptr, nullptr, &startup, &process));
    WaitForSingleObject(process.hProcess, 600000u);
    DWORD code = 1u;
    GetExitCodeProcess(process.hProcess, &code);
    if (code == STILL_ACTIVE) TerminateProcess(process.hProcess, 3u);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    std::printf("  push arm %ls: exit %lu\n", arm, code);
    CHECK(code == 0u);
  }
  FILE* candidate_log = _wfopen((folder + L"push_candidate.log").c_str(), L"rb");
  FILE* oracle_log = _wfopen((folder + L"push_oracle.log").c_str(), L"rb");
  CHECK(candidate_log != nullptr && oracle_log != nullptr);
  std::vector<char> candidate_line(1u << 16u);
  std::vector<char> oracle_line(1u << 16u);
  uint64_t lines = 0u;
  uint64_t differ = 0u;
  uint64_t violations = 0u;
  uint64_t settled = 0u;
  uint64_t pushed = 0u;
  uint64_t creations = 0u;
  bool ended = false;
  while (true) {
    const bool candidate_read = std::fgets(candidate_line.data(), static_cast<int>(candidate_line.size()), candidate_log) != nullptr;
    const bool oracle_read = std::fgets(oracle_line.data(), static_cast<int>(oracle_line.size()), oracle_log) != nullptr;
    if (!candidate_read && !oracle_read) break;
    ++lines;
    if (!candidate_read || !oracle_read) {
      ++differ;
      std::printf("  differs: one log ends at line %llu\n", lines);
      break;
    }
    const std::string_view candidate_text = candidate_line.data();
    const std::string_view oracle_text = oracle_line.data();
    const size_t candidate_bar = candidate_text.find(" | ");
    const size_t oracle_bar = oracle_text.find(" | ");
    ended = candidate_text.starts_with("end ");
    // T-F2a: everything after the bar (pushed fields and bytes, creations, the end line's counters).
    if (candidate_bar == std::string_view::npos || oracle_bar == std::string_view::npos
        || candidate_text.substr(candidate_bar) != oracle_text.substr(oracle_bar)) {
      if (++differ <= 8u) std::printf("  differs: candidate %.*s  oracle   %.*s", static_cast<int>(std::min<size_t>(candidate_text.size(), 300u)), candidate_text.data(),
                                      static_cast<int>(std::min<size_t>(oracle_text.size(), 300u)), oracle_text.data());
      continue;
    }
    // T-F2b: get_device() calls, 0 on a settled push, else the oracle's.
    int is_settled = 0;
    unsigned long long candidate_calls = 0u;
    unsigned long long oracle_calls = 0u;
    if (std::sscanf(candidate_text.data(), "%*s settled %d get_device %llu", &is_settled, &candidate_calls) != 2
        || std::sscanf(oracle_text.data(), "%*s settled %*d get_device %llu", &oracle_calls) != 1) {
      ++differ;
      continue;
    }
    settled += is_settled;
    unsigned long long created = 0u;
    if (std::sscanf(candidate_text.data() + candidate_bar, " | created %llu", &created) == 1) creations += (created > 0u) ? 1u : 0u;
    pushed += (candidate_text.find("pushed list") != std::string_view::npos) ? 1u : 0u;
    const bool good = is_settled ? (candidate_calls == 0u) : (candidate_calls == oracle_calls);
    if (!good && ++violations <= 4u) std::printf("  get_device: %.*s", static_cast<int>(std::min<size_t>(candidate_text.size(), 200u)), candidate_text.data());
  }
  std::fclose(candidate_log);
  std::fclose(oracle_log);
  std::printf("  push: %llu lines, %llu settled pushes, %llu pushes by the body, %llu that created clones\n", lines, settled, pushed, creations);
  if (!ended) ++differ;
  std::printf("T-F2a differ %llu\n", differ);
  std::printf("T-F2b violations %llu\n", violations);
  CHECK(lines == PUSHES + 1u);
  CHECK(pushed > 1000u);
  CHECK(creations > 10u);
#ifdef NDEBUG
  CHECK(settled > 1000u);
#endif
  CHECK(differ == 0u);
  CHECK(violations == 0u);
  return 0;
}

}  // namespace view_filter_push

// ---- The erase parts (R-430 F7: resource.hpp ResourceEraseData, design d5_r430_f7_f8.md section 4, E1-E11).
static bool EraseOff() {
  return (resource::erase_block.data->control.load() & resource::RESOURCE_ERASE_OFF) != 0u;
}

static std::string EraseOffReason() {
  const auto* block = resource::erase_block.data;
  return block->off_reason_set.load() ? std::string(block->off_reason.data()) : std::string();
}

// Test only: erase_pointer_form's race takes OFF back for every trial.
static void ClearEraseOff() {
  resource::erase_block.data->control.fetch_and(~resource::RESOURCE_ERASE_OFF);
}

static bool HasResource(uint64_t handle) {
  return resource::GetResourceInfo(reshade::api::resource{handle}, [](const resource::ResourceInfo&) {});
}

static bool HasView(uint64_t handle) {
  return resource::GetResourceViewInfo(reshade::api::resource_view{handle}, [](const resource::ResourceViewInfo&) {});
}

static void InitResource(test::Device* device, uint64_t handle) {
  resource::OnInitResource(device, device->get_resource_desc({0u}), nullptr, reshade::api::resource_usage::shader_resource, {handle});
}

static void InitView(test::Device* device, uint64_t resource_handle, uint64_t view_handle) {
  device->SetView(view_handle, resource_handle);
  resource::OnInitResourceView(device, {resource_handle}, reshade::api::resource_usage::shader_resource,
                               reshade::api::resource_view_desc(reshade::api::format::r8g8b8a8_unorm, 0u, 1u, 0u, 1u), {view_handle});
}

struct MapCounts {
  size_t resources = 0u;
  size_t destroyed_resources = 0u;
  size_t views = 0u;
  size_t destroyed_views = 0u;
};

static MapCounts CountMaps() {
  MapCounts counts;
  resource::ForEachResourceInfo([&](const resource::ResourceInfo& info) {
    ++counts.resources;
    counts.destroyed_resources += info.destroyed ? 1u : 0u;
  });
  resource::ForEachResourceViewInfo([&](const resource::ResourceViewInfo& info) {
    ++counts.views;
    counts.destroyed_views += info.destroyed ? 1u : 0u;
  });
  return counts;
}

// Live views whose resource_info is not the map's node of their resource: what an erase under a live view leaves
// (the pointers are compared, never read).
static size_t DanglingViews() {
  std::vector<std::pair<uint64_t, const resource::ResourceInfo*>> live;
  resource::ForEachResourceViewInfo([&](const resource::ResourceViewInfo& info) {
    if (!info.destroyed && info.resource_info != nullptr) live.emplace_back(info.original_resource.handle, info.resource_info);
  });
  size_t dangling = 0u;
  for (const auto& [handle, pointer] : live) {
    bool same = false;
    resource::shared.data->resource_infos.if_contains(handle, [&](const std::pair<const uint64_t, resource::ResourceInfo>& pair) {
      same = (&pair.second == pointer);
    });
    dangling += same ? 0u : 1u;
  }
  return dangling;
}

// E1's workload (T1): create / destroy pairs over 256 reused resource addresses, 1-3 views each, the views destroyed
// first (D3D11), view handles reused at once. The tombstone sets are the oracle: the handles whose last event was a
// destroy, i.e. the entries a process without erase keeps.
struct EraseCycles {
  test::Device* device = nullptr;
  std::array<uint64_t, 256> resources = {};
  std::array<bool, 256> live = {};
  std::array<std::vector<uint64_t>, 256> views = {};
  std::vector<uint64_t> free_views;
  std::set<uint64_t> tombstone_resources;
  std::set<uint64_t> tombstone_views;
  std::mt19937 random;

  void Init(test::Device* owner, uint64_t first, uint32_t seed) {
    device = owner;
    random.seed(seed);
    for (size_t index = 0u; index < resources.size(); ++index) resources[index] = first + 0x10000u + (index << 4u);
    for (size_t index = 0u; index < 1024u; ++index) free_views.push_back(first + 0x100000u + (index << 4u));
  }

  void Run(int pairs) {
    for (int done = 0; done < pairs;) {
      const size_t slot = random() % resources.size();
      const uint64_t handle = resources[slot];
      if (live[slot]) {
        for (const uint64_t view : views[slot]) {
          resource::OnDestroyResourceView(device, {view});
          tombstone_views.insert(view);
          free_views.push_back(view);
        }
        views[slot].clear();
        resource::OnDestroyResource(device, {handle});
        tombstone_resources.insert(handle);
        live[slot] = false;
        ++done;
        continue;
      }
      InitResource(device, handle);
      tombstone_resources.erase(handle);
      live[slot] = true;
      for (uint32_t count = 1u + (random() % 3u); count > 0u; --count) {
        const uint64_t view = free_views.back();
        free_views.pop_back();
        InitView(device, handle, view);
        tombstone_views.erase(view);
        views[slot].push_back(view);
      }
    }
  }

  [[nodiscard]] size_t LiveResources() const { return std::ranges::count(live, true); }
  [[nodiscard]] size_t LiveViews() const {
    size_t count = 0u;
    for (const auto& list : views) count += list.size();
    return count;
  }
};

// The swap-chain events as ReShade calls them: the elected module's handlers.
static void SwapchainEvent(api_event ev, reshade::api::swapchain* swapchain, bool resize) {
  const auto list = event_lists[static_cast<size_t>(ev)];
  for (void* callback : list) reinterpret_cast<void (*)(reshade::api::swapchain*, bool)>(callback)(swapchain, resize);
}

// Runs `work` on a thread while this thread holds the erase block's lock: a token walk (FindModuleWithoutProtocolToken)
// waits for it, so work that has not ended in 20 s walked the tokens (E9, E11). False then.
template <typename F>
static bool RunWithoutTokenWalk(F&& work) {
  std::atomic_bool done = false;
  std::unique_lock lock(resource::erase_block.data->mutex);
  std::thread worker([&] {
    work();
    done.store(true);
  });
  const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
  while (!done.load() && std::chrono::steady_clock::now() < end) Sleep(1);
  const bool walked = !done.load();
  lock.unlock();
  worker.join();
  return !walked;
}

static int RunPart(const char* part) {
  test::Device first_device, second_device;
  first_device.base = 0x10000000u;
  second_device.base = 0x20000000u;
  test::Workload first, second;
  first.Init(&first_device, 0x10000000u, 11u);
  second.Init(&second_device, 0x20000000u, 23u);
  const std::string name = part;

  if (name == "push") return view_filter_push::RunPushPart(part);

  if (name == "random" || name == "check") {
    Attach(true);
    InitDevice(&first_device);
    CHECK(resource::view_filter_reading.load());
    CHECK(resource::view_filter_check.load() == (name == "check"));
    test::Counts counts;
    RandomRun(&first, &second, 200000, 5u, &counts);
    std::printf("  %s: %llu lookups, %llu the filter could answer, %llu writes, %zu bits set\n", part, counts.lookups, counts.filter_answers,
                counts.writes, SetBits());
    CHECK(counts.wrong == 0u);
    CHECK(counts.filter_answers > 5000u);
    CHECK(MissingBits() == 0u);
    CHECK(VerifyAll(&first, &second) == 0u);
    CHECK(!FilterOff());
    if (name == "check") {
      CHECK(upgrade::view_filter_mismatches.load() == 0u);
      CHECK(upgrade::view_filter_checked.load() >= counts.filter_answers);
      CHECK(upgrade::view_filter_checked.load() < 100000u || CountLog(infos, "answers checked") >= 1u);
      // CONTROL: a write without the protocol is a mismatch, logged; the map's answer is returned.
      const uint64_t control = UnprotectedView(&first, nullptr);
      test::Counts control_counts;
      test::Lookup(control, test::ALL_OPTIONS[0], &control_counts);
      CHECK(control_counts.wrong == 0u);
      CHECK(upgrade::view_filter_mismatches.load() == 1u);
      CHECK(CountLog(warnings, "view filter mismatch") == 1u);
    } else if (FILTER_ANSWERS) {
      // CONTROL: a write without the protocol answered wrong (the filter trusts the bit) until the self-check (the
      // view's phase comes within 256 frames) sees it and turns the filter off, with one line; right from then on.
      const uint64_t control = UnprotectedView(&first, nullptr);
      test::Counts control_counts;
      int frames = 0;
      while (!FilterOff() && frames < 300) {
        test::Lookup(control, test::ALL_OPTIONS[0], &control_counts);
        Present(&first_device);
        ++frames;
      }
      std::printf("  control: %llu wrong answers (frames) before the self-check turned the filter off\n", control_counts.wrong);
      CHECK(control_counts.wrong >= 1u && control_counts.wrong <= resource::VIEW_FILTER_SELF_CHECK_FRAMES);
      CHECK(FilterOff());
      CHECK(CountLog(warnings, "view filter off: self-check mismatch") == 1u);
      const uint64_t wrong_before = control_counts.wrong;
      test::Lookup(control, test::ALL_OPTIONS[0], &control_counts);
      CHECK(control_counts.wrong == wrong_before);
    }
    return 0;
  }

  if (name == "threads_check" || name == "threads_fast" || name == "threads_partner_writes") {
    const bool partner_reads = (name != "threads_partner_writes");
    Attach(true);
    test::StressControl control;
    control.writers = {&first, &second};
    HANDLE start = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    void (*stress)(test::StressControl*, int) = nullptr;
    std::vector<std::thread> threads;
    for (int role = 0; role < 6; ++role) {
      threads.emplace_back([&, role] {
        WaitForSingleObject(start, INFINITE);
        stress(&control, role);
      });
    }
    // The module that runs the threads' work is loaded after they exist.
    HMODULE partner = LoadTestDll(L"view_filter_partner");
    CHECK(partner != nullptr);
    Export<void (*)(bool)>(partner, "PartnerAttach")(partner_reads);
    CHECK(Export<bool (*)()>(partner, "PartnerReading")() == partner_reads);
    stress = Export<void (*)(test::StressControl*, int)>(partner, "PartnerStress");
    const auto verify = Export<uint64_t (*)(const uint64_t*, size_t)>(partner, "PartnerVerify");
    InitDevice(&first_device);
    CHECK(!FilterOff());
    SetEvent(start);
    const auto handles = Handles(&first, &second);
    int rounds = 0;
    uint64_t wrong = 0u;
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (std::chrono::steady_clock::now() < end) {
      Sleep(100);
      control.pause.store(true);
      while (control.paused.load() < 2) Sleep(0);
      wrong += VerifyAll(&first, &second);
      wrong += verify(handles.data(), handles.size());
      CHECK(MissingBits() == 0u);
      Present(&first_device);
      ++rounds;
      control.pause.store(false);
    }
    control.stop.store(true);
    for (auto& thread : threads) thread.join();
    uint32_t checked = 0u, races = 0u, mismatches = 0u;
    Export<void (*)(uint32_t*, uint32_t*, uint32_t*)>(partner, "PartnerCheckCounts")(&checked, &races, &mismatches);
    std::printf("  %s: %d barrier rounds, %llu lookups, %llu writes, %llu short threads; partner checked %u (races %u, mismatches %u)\n", part,
                rounds, control.lookups.load(), control.writes.load(), control.short_threads.load(), checked, races, mismatches);
    CHECK(wrong == 0u);
    CHECK(rounds >= 20);
    CHECK(control.short_threads.load() >= 5u);
    CHECK(mismatches == 0u && upgrade::view_filter_mismatches.load() == 0u);
    if (name == "threads_check") {
      CHECK(checked > 100000u);
    }
    CHECK(!FilterOff());
    CHECK(CountLog(warnings, "view filter") == 0u);
    return 0;
  }

  if (name == "reuse") {
    Attach(true);
    test::Counts counts;
    const auto all = [&](uint64_t handle) {
      for (const auto& options : test::ALL_OPTIONS) test::Lookup(handle, options, &counts);
    };
    // Resource 0 with a hot-swap target, view 0 on it, activated: its bit set at once, its clone made on first use.
    first.resource_live[0] = true;
    resource::OnInitResource(&first_device, first_device.get_resource_desc({0u}), nullptr, reshade::api::resource_usage::shader_resource, {first.resources[0]});
    resource::UpdateResourceInfo({first.resources[0]}, [&](resource::ResourceInfo* info) { info->clone_target = &first.targets[0]; });
    resource::OnInitResource(&first_device, first_device.get_resource_desc({0u}), nullptr, reshade::api::resource_usage::shader_resource, {first.resources[1]});
    const reshade::api::resource_view view = {first.views[0]};
    first_device.SetView(view.handle, first.resources[0]);
    resource::OnInitResourceView(&first_device, {first.resources[0]}, reshade::api::resource_usage::shader_resource,
                                 reshade::api::resource_view_desc(reshade::api::format::r8g8b8a8_unorm, 0u, 1u, 0u, 1u), view);
    all(view.handle);
    CHECK(upgrade::ActivateCloneHotSwap(&first_device, view));
    CHECK(test::BitSet(view.handle));
    all(view.handle);
    // Reuse of a live entry (no destroy) on resource 1 (not enabled), then destroyed and reused on resource 0 again.
    first_device.SetView(view.handle, first.resources[1]);
    resource::OnInitResourceView(&first_device, {first.resources[1]}, reshade::api::resource_usage::shader_resource,
                                 reshade::api::resource_view_desc(reshade::api::format::r8g8b8a8_unorm, 0u, 1u, 0u, 1u), view);
    all(view.handle);
    resource::OnDestroyResourceView(&first_device, view);
    if (test::DESTROY_VIEWS) all(view.handle);  // Debug: no lookup of a destroyed view (GetResourceViewClone asserts)
    first_device.SetView(view.handle, first.resources[0]);
    resource::OnInitResourceView(&first_device, {first.resources[0]}, reshade::api::resource_usage::shader_resource,
                                 reshade::api::resource_view_desc(reshade::api::format::r8g8b8a8_unorm, 0u, 1u, 0u, 1u), view);
    all(view.handle);
    // A never-enabled handle reused on the enabled resource: enabled (and its bit) by the init itself.
    const reshade::api::resource_view other = {first.views[1]};
    first_device.SetView(other.handle, first.resources[1]);
    resource::OnInitResourceView(&first_device, {first.resources[1]}, reshade::api::resource_usage::shader_resource,
                                 reshade::api::resource_view_desc(reshade::api::format::r8g8b8a8_unorm, 0u, 1u, 0u, 1u), other);
    all(other.handle);
    resource::OnDestroyResourceView(&first_device, other);
    first_device.SetView(other.handle, first.resources[0]);
    resource::OnInitResourceView(&first_device, {first.resources[0]}, reshade::api::resource_usage::shader_resource,
                                 reshade::api::resource_view_desc(reshade::api::format::r8g8b8a8_unorm, 0u, 1u, 0u, 1u), other);
    CHECK(test::BitSet(other.handle));
    all(other.handle);
    // Reentrancy: an init callback (inside the view's exclusive lock) looks up a view of another submap: the oracle's
    // answers, no deadlock; after the write, the view itself.
    static uint64_t inner_view = 0u;
    static test::Counts* inner_counts = nullptr;
    const auto submap = [](uint64_t handle) {
      const size_t hash = resource::shared.data->resource_view_infos.hash(handle);
      return ((hash >> 8u) ^ (hash >> 16u) ^ (hash >> 24u)) & 15u;
    };
    const reshade::api::resource_view outer = {first.views[2]};
    for (const uint64_t candidate : {first.views[0], first.views[1], first.extra[0], first.extra[1], first.extra[2], first.extra[3]}) {
      if (submap(candidate) != submap(outer.handle)) inner_view = candidate;
    }
    CHECK(inner_view != 0u);
    inner_counts = &counts;
    const auto callback = [](resource::ResourceViewInfo*) {
      for (const auto& options : test::ALL_OPTIONS) {
        if (!options.allow_create) test::Lookup(inner_view, options, inner_counts);
      }
    };
    resource::RegisterOnInitResourceViewInfoCallback(callback);
    first_device.SetView(outer.handle, first.resources[0]);
    resource::OnInitResourceView(&first_device, {first.resources[0]}, reshade::api::resource_usage::shader_resource,
                                 reshade::api::resource_view_desc(reshade::api::format::r8g8b8a8_unorm, 0u, 1u, 0u, 1u), outer);
    resource::UnregisterOnInitResourceViewInfoCallback(callback);
    all(outer.handle);
    std::printf("  reuse: %llu lookups\n", counts.lookups);
    CHECK(counts.lookups > (test::DESTROY_VIEWS ? 60u : 52u));  // Debug: one all() fewer (the destroyed view)
    CHECK(counts.wrong == 0u);
    CHECK(!FilterOff());
    return 0;
  }

  if (name == "sticky") {
    Attach(true);
    test::Counts counts;
    RandomRun(&first, &second, 20000, 9u, &counts);
    CHECK(counts.wrong == 0u);
    const uint64_t control = FILTER_ANSWERS ? UnprotectedView(&first, nullptr) : 0u;
    test::Counts control_counts;
    if (FILTER_ANSWERS) {
      test::Lookup(control, test::ALL_OPTIONS[0], &control_counts);
      CHECK(control_counts.wrong == 1u);  // CONTROL: the filter on, trusting the bit
    }
    (void)resource::GetResourceViewInfo(reshade::api::resource_view{first.views[0]});
    CHECK(FilterOff());
    (void)resource::GetResourceViewInfo(reshade::api::resource_view{first.views[1]});
    CHECK(CountLog(warnings, "view filter off: a ResourceViewInfo pointer left the map") == 1u);
    if (FILTER_ANSWERS) {
      test::Lookup(control, test::ALL_OPTIONS[0], &control_counts);
      CHECK(control_counts.wrong == 1u);
    }
    RandomRun(&first, &second, 20000, 10u, &counts);
    CHECK(counts.wrong == 0u);
    return 0;
  }

  if (name == "old_before" || name == "old_init_device" || name == "old_present" || name == "old_tokens") {
    HMODULE old = LoadTestDll(L"view_filter_old");
    CHECK(old != nullptr);
    const auto old_enable = Export<void (*)(uint64_t)>(old, "OldEnable");
    if (name == "old_before") {
      Export<void (*)()>(old, "OldAttach")();
      Attach(true);
      CHECK(FilterOff());
      CHECK(!resource::view_filter_reading.load());
      CHECK(CountLog(warnings, "view filter off at attach") == 1u);
      CHECK(CountLog(warnings, "view_filter_old") == 1u);
    } else {
      Attach(true);
      CHECK(!FilterOff());
      if (name == "old_tokens") {
        // A token without a module (a module registered only in the filter's block): the counts of tokens and
        // attached modules agree once the old module attaches, the tokens don't.
        const std::unique_lock lock(resource::view_filter.data->mutex);
        resource::view_filter.data->modules[resource::view_filter.data->module_count++] = reinterpret_cast<const void*>(uintptr_t{0x1234});
      }
      Export<void (*)()>(old, "OldAttach")();
      test::Counts counts;
      RandomRun(&first, &second, 5000, 3u, &counts);
      CHECK(counts.wrong == 0u);
      // CONTROL: before any check, the old module's write is answered wrong.
      const uint64_t control = FILTER_ANSWERS ? UnprotectedView(&first, old_enable) : 0u;
      test::Counts control_counts;
      if (FILTER_ANSWERS) {
        test::Lookup(control, test::ALL_OPTIONS[0], &control_counts);
        CHECK(control_counts.wrong == 1u);
      }
      if (name == "old_present") {
        Present(&first_device);
      } else {
        InitDevice(&first_device);
      }
      CHECK(FilterOff());
      CHECK(CountLog(warnings, "without its protocol") == 1u);
      CHECK(CountLog(warnings, "view_filter_old") == 1u);
      if (FILTER_ANSWERS) {
        test::Lookup(control, test::ALL_OPTIONS[0], &control_counts);
        CHECK(control_counts.wrong == 1u);
      }
    }
    test::Counts counts;
    RandomRun(&first, &second, 20000, 4u, &counts);
    CHECK(counts.wrong == 0u);
    Export<void (*)()>(old, "OldDetach")();
    FreeLibrary(old);
    RandomRun(&first, &second, 5000, 6u, &counts);
    CHECK(counts.wrong == 0u);
    CHECK(FilterOff());  // sticky
    return 0;
  }

  if (name == "pinned") {
    Attach(true);
    test::Counts counts;
    RandomRun(&first, &second, 30000, 12u, &counts);
    // Detach and attach again without FreeLibrary (Attila pins itself): off while detached, on again, still exact.
    upgrade::Use(DLL_PROCESS_DETACH);
    CHECK(!resource::view_filter_reading.load());
    CHECK(resource::view_filter.data->module_count == 0u);
    RandomRun(&first, &second, 30000, 13u, &counts);
    Attach(true);
    CHECK(resource::view_filter_reading.load());
    RandomRun(&first, &second, 30000, 14u, &counts);
    CHECK(counts.wrong == 0u);
    CHECK(MissingBits() == 0u);
    // A partner attaching and detaching while another thread checks the writers: its token is in before its record
    // turns active and leaves after, so the filter never turns off.
    HMODULE partner = LoadTestDll(L"view_filter_partner");
    CHECK(partner != nullptr);
    std::atomic_bool stop = false;
    std::thread checker([&] {
      while (!stop.load()) resource::CheckViewFilterWriters();
    });
    for (int round = 0; round < 200; ++round) {
      Export<void (*)(bool)>(partner, "PartnerAttach")(round % 2 == 0);
      Export<void (*)()>(partner, "PartnerDetach")();
    }
    stop.store(true);
    checker.join();
    CHECK(!FilterOff());
    RandomRun(&first, &second, 20000, 15u, &counts);
    CHECK(counts.wrong == 0u);
    std::printf("  pinned: %llu lookups, %llu the filter could answer\n", counts.lookups, counts.filter_answers);
    return 0;
  }

  if (name == "memo0" || name == "memo1") {
    Attach(name == "memo0");
    test::Counts counts;
    RandomRun(&first, &second, 50000, 16u, &counts);
    CHECK(counts.wrong == 0u);
    if (name == "memo0") {
      CHECK(FilterOff());
      CHECK(!resource::view_filter_reading.load());
      CHECK(counts.filter_answers == 0u);
      CHECK(SetBits() == 0u);  // no reader announced itself: writers set nothing
      CHECK(CountLog(warnings, "view filter") == 0u);  // the A/B base: an info line, no warning for check_logs
      CHECK(CountLog(infos, "RENODX_RESOURCE_MEMO=0") == 1u);
    } else {
      // The flag is off; RENODX_RESOURCE_MEMO=1 reads anyway. CONTROL: an unprotected write answered wrong proves it.
      CHECK(resource::view_filter_reading.load());
      CHECK(counts.filter_answers > 2000u);
      if (FILTER_ANSWERS) {
        const uint64_t control = UnprotectedView(&first, nullptr);
        test::Counts control_counts;
        test::Lookup(control, test::ALL_OPTIONS[0], &control_counts);
        CHECK(control_counts.wrong == 1u);
      }
    }
    return 0;
  }

  if (name == "interest") {
    Attach(false);
    test::Counts counts;
    RandomRun(&first, &second, 50000, 17u, &counts);
    CHECK(counts.wrong == 0u);
    CHECK(SetBits() == 0u);
    size_t enabled = 0u;
    resource::ForEachResourceViewInfo([&](const resource::ResourceViewInfo& info) { enabled += info.clone_enabled ? 1u : 0u; });
    CHECK(enabled > 0u);
    HMODULE partner = LoadTestDll(L"view_filter_partner");
    CHECK(partner != nullptr);
    Export<void (*)(bool)>(partner, "PartnerAttach")(true);
    CHECK(Export<bool (*)()>(partner, "PartnerReading")());
    CHECK(MissingBits() == 0u);
    std::printf("  interest: %zu views enabled before the reader, %zu bits set by its walk\n", enabled, SetBits());
    const auto handles = Handles(&first, &second);
    CHECK(Export<uint64_t (*)(const uint64_t*, size_t)>(partner, "PartnerVerify")(handles.data(), handles.size()) == 0u);
    RandomRun(&first, &second, 20000, 18u, &counts);
    CHECK(MissingBits() == 0u);
    CHECK(Export<uint64_t (*)(const uint64_t*, size_t)>(partner, "PartnerVerify")(handles.data(), handles.size()) == 0u);
    return 0;
  }

  if (name == "goldens") {
    // The shared bits' index fixed by value (ViewFilterData's frozen layout): a hash change fails here, not across
    // modules in a game. Values computed outside the C++ (Python, 2026-11-24).
    constexpr std::array<std::array<uint64_t, 3>, 4> GOLDENS = {{
        {0x12345670u, 15380u, 961u},
        {0x7FF6ABCDEF00u, 15576u, 973u},
        {0x1A2B3C4D5E0u, 15796u, 987u},
        {0xFFFFFFFFFFFFFFF0u, 15360u, 960u},
    }};
    static_assert(resource::VIEW_FILTER_INDEX_BITS == 14u);
    for (const auto& [handle, index14, index10] : GOLDENS) {
      CHECK(renodx::utils::cross_addon::internal::HandleIndex(handle, 14u) == index14);
      CHECK(renodx::utils::cross_addon::internal::HandleIndex(handle, 10u) == index10);
      CHECK(resource::ViewFilterIndex(handle) == index14);
    }
    return 0;
  }

  if (name == "full") {
    resource::view_filter.RegisterModule();
    {
      const std::unique_lock lock(resource::view_filter.data->mutex);
      for (size_t slot = 0u; slot < resource::VIEW_FILTER_MAX_MODULES; ++slot) {
        resource::view_filter.data->modules[slot] = reinterpret_cast<const void*>(uintptr_t{0x1000u + slot});
      }
      resource::view_filter.data->module_count = resource::VIEW_FILTER_MAX_MODULES;
    }
    Attach(true);
    CHECK(FilterOff());
    CHECK(!resource::view_filter_reading.load());
    test::Counts counts;
    RandomRun(&first, &second, 20000, 19u, &counts);
    CHECK(counts.wrong == 0u);
    return 0;
  }

  if (name == "cost") {
    Attach(true);
    test::Counts counts;
    RandomRun(&first, &second, 20000, 20u, &counts);
    // A view with its bit set (the locked lookup) and one without (the filter's answer).
    resource::UpsertResourceViewInfo({first.extra[0]}, [&](resource::ResourceViewInfo* info, bool) {
      info->original_resource = {first.resources[0]};
      info->clone_enabled = true;
      info->clone = {first_device.Fresh()};
    });
    uint64_t clear = 0u;
    for (uint64_t candidate = 0x40000000u; clear == 0u; candidate += 16u) {
      if (!test::BitSet(candidate) && (resource::ViewFilterIndex(candidate) % resource::VIEW_FILTER_SELF_CHECK_FRAMES) != 0u) clear = candidate;
    }
    resource::UpsertResourceViewInfo({clear}, [&](resource::ResourceViewInfo* info, bool) { info->original_resource = {first.resources[0]}; });
    const auto time = [](uint64_t handle, int threads) {
      constexpr int CALLS = 2000000;
      const auto start = std::chrono::steady_clock::now();
      std::vector<std::thread> workers;
      for (int thread = 0; thread < threads; ++thread) {
        workers.emplace_back([handle] {
          uint64_t sink = 0u;
          for (int call = 0; call < CALLS; ++call) sink += upgrade::GetResourceViewClone({handle}).handle;
          if (sink == 1u) std::printf("!");
        });
      }
      for (auto& worker : workers) worker.join();
      return std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count() / CALLS;
    };
    std::printf("  cost: locked %.1f ns, filter %.1f ns a call (1 thread); locked %.1f ns, filter %.1f ns (4 threads, wall per call each)\n",
                time(first.extra[0], 1), time(clear, 1), time(first.extra[0], 4), time(clear, 4));
    return 0;
  }

  if (name == "erase_cycles" || name == "erase_cycles_env0" || name == "erase_cycles_flag_off") {
    // E1. CONTROLS: RENODX_RESOURCE_ERASE=0 and a module that never asks keep every tombstone (the test sees them).
    const bool asks = (name != "erase_cycles_flag_off");
    Attach(true, asks);
    EraseCycles cycles;
    cycles.Init(&first_device, 0x30000000u, 31u);
    cycles.Run(50000);
    const MapCounts counts = CountMaps();
    std::printf("  %s: %zu resources (%zu destroyed), %zu views (%zu destroyed); %zu live resources, %zu live views, tombstones %zu / %zu\n", part,
                counts.resources, counts.destroyed_resources, counts.views, counts.destroyed_views, cycles.LiveResources(), cycles.LiveViews(),
                cycles.tombstone_resources.size(), cycles.tombstone_views.size());
    if (name == "erase_cycles") {
      CHECK(counts.destroyed_resources == 0u && counts.destroyed_views == 0u);
      CHECK(counts.resources == cycles.LiveResources() && counts.views == cycles.LiveViews());
      CHECK(!EraseOff());
    } else {
      CHECK(!cycles.tombstone_resources.empty() && !cycles.tombstone_views.empty());
      CHECK(counts.destroyed_resources == cycles.tombstone_resources.size() && counts.destroyed_views == cycles.tombstone_views.size());
      CHECK(counts.resources == cycles.LiveResources() + cycles.tombstone_resources.size());
    }
    // The sizing line at a swap-chain change: only where a module asked, with the erase state.
    Swapchain swapchain;
    swapchain.device = &first_device;
    swapchain.buffers = {0x3F000000u, 0x3F000010u};
    SwapchainEvent(api_event::init_swapchain, &swapchain, false);
    SwapchainEvent(api_event::destroy_swapchain, &swapchain, true);
    if (name == "erase_cycles") {
      CHECK(CountLog(infos, "utils::resource: ") == 1u && CountLog(infos, "; erase on") == 1u);
      CHECK(CountLog(infos, "utils::resource erase") == 0u);
    } else if (name == "erase_cycles_env0") {
      CHECK(CountLog(infos, "utils::resource: ") == 1u && CountLog(infos, "; erase off (RENODX_RESOURCE_ERASE=0)") == 1u);
      CHECK(CountLog(infos, "utils::resource erase not used (RENODX_RESOURCE_ERASE=0)") == 1u);
    } else {
      CHECK(CountLog(infos, "utils::resource: ") == 0u && CountLog(infos, "utils::resource erase") == 0u);
    }
    CHECK(CountLog(warnings, "utils::resource erase") == 0u && errors.empty());
    return 0;
  }

  if (name == "erase_order") {
    // E2. D3D9: the resource first (kept while a view lives, erased at its last view's destroy); D3D11: the views first.
    Attach(true, true);
    first_device.api = reshade::api::device_api::d3d9;
    const uint64_t resource_handle = 0x31000000u;
    InitResource(&first_device, resource_handle);
    InitView(&first_device, resource_handle, resource_handle + 0x1000u);
    InitView(&first_device, resource_handle, resource_handle + 0x1010u);
    resource::OnDestroyResource(&first_device, {resource_handle});
    CHECK(HasResource(resource_handle) && DanglingViews() == 0u);
    resource::OnDestroyResourceView(&first_device, {resource_handle + 0x1000u});
    CHECK(HasResource(resource_handle) && !HasView(resource_handle + 0x1000u) && DanglingViews() == 0u);
    resource::OnDestroyResourceView(&first_device, {resource_handle + 0x1010u});
    CHECK(!HasResource(resource_handle) && !HasView(resource_handle + 0x1010u));
    const uint64_t second_handle = 0x32000000u;
    InitResource(&second_device, second_handle);
    InitView(&second_device, second_handle, second_handle + 0x1000u);
    resource::OnDestroyResourceView(&second_device, {second_handle + 0x1000u});
    CHECK(HasResource(second_handle) && !HasView(second_handle + 0x1000u));
    resource::OnDestroyResource(&second_device, {second_handle});
    CHECK(!HasResource(second_handle));
    const MapCounts counts = CountMaps();
    CHECK(counts.resources == 0u && counts.views == 0u);
    CHECK(!EraseOff() && errors.empty());
    return 0;
  }

  if (name == "erase_stale_reuse") {
    // E3. D3D9: the resource destroyed while its view lives, then its address inited again: the overwrite empties the
    // view set under the view's resource_info, so erase turns off; nothing a live view points at is erased.
    Attach(true, true);
    first_device.api = reshade::api::device_api::d3d9;
    const uint64_t resource_handle = 0x31000000u;
    InitResource(&first_device, resource_handle);
    InitView(&first_device, resource_handle, resource_handle + 0x1000u);
    resource::OnDestroyResource(&first_device, {resource_handle});
    CHECK(!EraseOff() && HasResource(resource_handle));
    InitResource(&first_device, resource_handle);
    CHECK(EraseOff() && EraseOffReason().find("re-initialized over its live views (OnInitResource)") != std::string::npos);
    CHECK(CountLog(warnings, "utils::resource erase off: a resource re-initialized over its live views") == 1u);
    resource::OnDestroyResource(&first_device, {resource_handle});
    CHECK(HasResource(resource_handle) && DanglingViews() == 0u);
    resource::OnDestroyResourceView(&first_device, {resource_handle + 0x1000u});
    CHECK(HasResource(resource_handle) && HasView(resource_handle + 0x1000u));
    return 0;
  }

  if (name == "erase_live_overwrite_init" || name == "erase_live_overwrite_swapchain") {
    // E3b. An overwrite of a live node with a live view (no destroy event came): (a) OnInitResource, (b)
    // RegisterSwapchainInitialized. Erase turns off in both; the old view still points into the map.
    Attach(true, true);
    uint64_t resource_handle = 0x31000000u;
    if (name == "erase_live_overwrite_init") {
      InitResource(&first_device, resource_handle);
      InitView(&first_device, resource_handle, resource_handle + 0x1000u);
      InitResource(&first_device, resource_handle);
      CHECK(EraseOff() && EraseOffReason().find("(OnInitResource)") != std::string::npos);
    } else {
      Swapchain swapchain;
      swapchain.device = &first_device;
      swapchain.buffers = {resource_handle, resource_handle + 0x10u};
      SwapchainEvent(api_event::init_swapchain, &swapchain, false);
      InitView(&first_device, resource_handle, resource_handle + 0x1000u);
      SwapchainEvent(api_event::init_swapchain, &swapchain, true);
      CHECK(EraseOff() && EraseOffReason().find("(RegisterSwapchainInitialized)") != std::string::npos);
    }
    CHECK(CountLog(warnings, "re-initialized over its live views") == 1u);
    resource::OnDestroyResource(&first_device, {resource_handle});
    CHECK(HasResource(resource_handle) && DanglingViews() == 0u);
    return 0;
  }

  if (name == "erase_old_module" || name == "erase_today_module") {
    // E4: an add-on built before the view filter, attached first. E4b: one built with it but before the erase
    // protocol (today's installed add-ons), attached after. Erase off at the first destroy, the file named; nothing
    // erased (the counts of a process without erase).
    HMODULE old = LoadTestDll(L"view_filter_old");
    CHECK(old != nullptr);
    if (name == "erase_old_module") {
      Export<void (*)()>(old, "OldAttach")();
      Attach(true, true);
    } else {
      Attach(true, true);
      Export<void (*)()>(old, "TodayAttach")();
    }
    EraseCycles cycles;
    cycles.Init(&first_device, 0x30000000u, 37u);
    cycles.Run(2000);
    CHECK(EraseOff() && EraseOffReason().find("a module without the erase protocol: ") != std::string::npos);
    CHECK(EraseOffReason().find("view_filter_old") != std::string::npos);
    CHECK(CountLog(warnings, "utils::resource erase off: a module without the erase protocol") == 1u);
    const MapCounts counts = CountMaps();
    CHECK(counts.destroyed_resources == cycles.tombstone_resources.size() && counts.destroyed_views == cycles.tombstone_views.size());
    Export<void (*)()>(old, (name == "erase_old_module") ? "OldDetach" : "TodayDetach")();
    FreeLibrary(old);
    return 0;
  }

  if (name == "erase_pointer_form" || name == "erase_view_pointer_form") {
    // E5 (resources) / E5b (views). A pointer form turns erase off before its lookup. The race: a thread inits and
    // destroys 4 resources (or 4 views of one live resource), erased while erase is on, while this one takes OFF back
    // (test only) and calls the pointer form: every pointer it gets must still be its handle's node afterwards, and is
    // read (its handle): run.ps1 -Asan sees a freed node even when the heap gives the address back to the same handle.
    Attach(true, true);
    const bool create = true;  // an lvalue: `true` would pick the callback form's template
    if (name == "erase_pointer_form") {
      const uint64_t resource_handle = 0x31000000u;
      InitResource(&first_device, resource_handle);
      InitView(&first_device, resource_handle, resource_handle + 0x1000u);
      CHECK(!EraseOff());
      [[maybe_unused]] auto* resource_info = resource::GetResourceInfoUnsafe(reshade::api::resource{resource_handle});
      CHECK(EraseOff() && EraseOffReason().find("a ResourceInfo pointer left the map") != std::string::npos);
      CHECK(CountLog(warnings, "utils::resource erase off: a ResourceInfo pointer left the map") == 1u);
      ClearEraseOff();
      [[maybe_unused]] auto* view_info = resource::GetResourceViewInfo(reshade::api::resource_view{resource_handle + 0x2000u}, create);
      CHECK(EraseOff() && EraseOffReason().find("a ResourceViewInfo pointer left the map") != std::string::npos);
    }
    const bool views = (name == "erase_view_pointer_form");
    const uint64_t owner = 0x34000000u;  // the live resource of the raced views
    if (views) InitResource(&second_device, owner);
    {
      // Parked: the destroying thread has read EraseOn() and waits in EraseAllowed's token walk (this thread holds the
      // erase block's mutex) while the pointer form turns erase off and takes the node: the erase_if predicate must
      // read OFF again under the map lock and keep it. The node is read before the compare (ASan: a freed node).
      const uint64_t parked = 0x35000000u;
      if (views) {
        InitView(&second_device, owner, parked);
      } else {
        InitResource(&second_device, parked);
      }
      ClearEraseOff();
      std::unique_lock walk(resource::erase_block.data->mutex);
      std::thread destroyer([&] {
        if (views) {
          resource::OnDestroyResourceView(&second_device, {parked});
        } else {
          resource::OnDestroyResource(&second_device, {parked});
        }
      });
      Sleep(200);  // marked destroyed, callbacks run, EraseOn() read: now in the walk
      bool read_back = false;
      bool same = false;
      if (views) {
        const auto* pointer = resource::GetResourceViewInfo(reshade::api::resource_view{parked}, create);
        walk.unlock();
        destroyer.join();
        read_back = pointer->destroyed && pointer->view.handle == parked;
        resource::shared.data->resource_view_infos.if_contains(parked, [&](const std::pair<const uint64_t, resource::ResourceViewInfo>& pair) {
          same = (&pair.second == pointer);
        });
      } else {
        const auto* pointer = resource::GetResourceInfo(reshade::api::resource{parked}, create);
        walk.unlock();
        destroyer.join();
        read_back = pointer->destroyed && pointer->resource.handle == parked;
        resource::shared.data->resource_infos.if_contains(parked, [&](const std::pair<const uint64_t, resource::ResourceInfo>& pair) {
          same = (&pair.second == pointer);
        });
      }
      std::printf("  %s: parked destroy %s the pointer form's node\n", part, (same && read_back) ? "kept" : "ERASED");
      CHECK(EraseOff() && same && read_back);
    }
    constexpr std::array<uint64_t, 4> RACED = {0x33000000u, 0x33000010u, 0x33000020u, 0x33000030u};
    std::atomic_bool stop = false;
    std::atomic_uint64_t cycles = 0u;
    ClearEraseOff();
    std::thread churn([&] {
      while (!stop.load()) {
        for (const uint64_t handle : RACED) {
          if (views) {
            InitView(&second_device, owner, handle);
            resource::OnDestroyResourceView(&second_device, {handle});
          } else {
            InitResource(&second_device, handle);
            resource::OnDestroyResource(&second_device, {handle});
          }
        }
        cycles.fetch_add(1u, std::memory_order_relaxed);
      }
    });
    uint64_t trials = 0u;
    uint64_t moved = 0u;
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (std::chrono::steady_clock::now() < end) {
      const uint64_t handle = RACED[trials % RACED.size()];
      ClearEraseOff();
      bool same = false;
      bool read_back = false;
      if (views) {
        const auto* pointer = resource::GetResourceViewInfo(reshade::api::resource_view{handle}, create);
        read_back = (pointer->view.handle == handle);
        resource::shared.data->resource_view_infos.if_contains(handle, [&](const std::pair<const uint64_t, resource::ResourceViewInfo>& pair) {
          same = (&pair.second == pointer);
        });
      } else {
        const auto* pointer = resource::GetResourceInfo(reshade::api::resource{handle}, create);
        read_back = (pointer->resource.handle == handle);
        resource::shared.data->resource_infos.if_contains(handle, [&](const std::pair<const uint64_t, resource::ResourceInfo>& pair) {
          same = (&pair.second == pointer);
        });
      }
      moved += (same && read_back) ? 0u : 1u;
      ++trials;
    }
    stop.store(true);
    churn.join();
    std::printf("  %s: %llu pointer-form trials against %llu destroy cycles, %llu pointers no longer their node\n", part, trials,
                cycles.load(), moved);
    CHECK(trials > 100000u && cycles.load() > 10000u);
    CHECK(moved == 0u);
    return 0;
  }

  if (name == "erase_swapchain_kept") {
    // A back buffer's view released after destroy_swapchain (deferred destruction) empties the node's view set while
    // it is marked destroyed: the node stays (device_proxy keeps proxy handles in it), erase stays on.
    Attach(true, true);
    Swapchain swapchain;
    swapchain.device = &first_device;
    swapchain.buffers = {0x3F000000u, 0x3F000010u};
    SwapchainEvent(api_event::init_swapchain, &swapchain, false);
    InitView(&first_device, swapchain.buffers[0], 0x3F001000u);
    SwapchainEvent(api_event::destroy_swapchain, &swapchain, false);
    resource::OnDestroyResourceView(&first_device, {0x3F001000u});
    CHECK(!HasView(0x3F001000u));
    CHECK(HasResource(swapchain.buffers[0]) && HasResource(swapchain.buffers[1]));
    CHECK(!EraseOff() && errors.empty());
    return 0;
  }

  if (name == "erase_callbacks_see") {
    // E6. The destroy and after-destroy callbacks still find the entry: the erase comes last.
    Attach(true, true);
    static uint64_t watched_resource = 0u;
    static uint64_t watched_view = 0u;
    static int resource_destroy_calls = 0;
    static int view_destroy_calls = 0;
    static int found_after = 0;
    const auto on_destroy_resource = [](resource::ResourceInfo* info) {
      if (info->resource.handle == watched_resource) ++resource_destroy_calls;
    };
    const auto on_destroy_view = [](resource::ResourceViewInfo* info) {
      if (info->view.handle == watched_view) ++view_destroy_calls;
    };
    const auto on_after_destroy = [] {
      if (watched_resource != 0u && HasResource(watched_resource)) ++found_after;
      if (watched_view != 0u && HasView(watched_view)) ++found_after;
    };
    resource::RegisterOnDestroyResourceInfoCallback(on_destroy_resource);
    resource::RegisterOnDestroyResourceViewInfoCallback(on_destroy_view);
    resource::RegisterOnAfterDestroyCallback(on_after_destroy);
    const uint64_t resource_handle = 0x31000000u;
    InitResource(&first_device, resource_handle);
    InitView(&first_device, resource_handle, resource_handle + 0x1000u);
    watched_view = resource_handle + 0x1000u;
    resource::OnDestroyResourceView(&first_device, {watched_view});
    CHECK(view_destroy_calls == 1 && found_after == 1 && !HasView(watched_view));
    watched_view = 0u;
    watched_resource = resource_handle;
    resource::OnDestroyResource(&first_device, {resource_handle});
    CHECK(resource_destroy_calls == 1 && found_after == 2 && !HasResource(resource_handle));
    resource::UnregisterOnDestroyResourceInfoCallback(on_destroy_resource);
    resource::UnregisterOnDestroyResourceViewInfoCallback(on_destroy_view);
    resource::UnregisterOnAfterDestroyCallback(on_after_destroy);
    return 0;
  }

  if (name == "erase_self_made") {
    // E7. A clone (self-made: no events) is released once by resource_upgrade's after-destroy pass, its entry kept as
    // the tombstone that dedupes it; the original erased, destroyed twice, its address reused for 3 rounds.
    Attach(true, true);
    const uint64_t resource_handle = 0x31000000u;
    std::vector<uint64_t> clones;
    for (int round = 0; round < 3; ++round) {
      InitResource(&first_device, resource_handle);
      resource::UpdateResourceInfo({resource_handle}, [&](resource::ResourceInfo* info) { info->clone_target = &first.targets[1]; });
      const auto clone = upgrade::GetResourceClone({resource_handle}, {.allow_create = true, .activate = true});
      CHECK(clone.handle != 0u);
      clones.push_back(clone.handle);
      resource::OnDestroyResource(&first_device, {resource_handle});
      resource::OnDestroyResource(&first_device, {resource_handle});
      CHECK(!HasResource(resource_handle));
    }
    for (const uint64_t clone : clones) {
      CHECK(first_device.releases[clone] == 1);
    }
    CHECK(!EraseOff() && errors.empty());
    return 0;
  }

  if (name == "erase_cost") {
    // E8. ns an init + destroy pair, erase on (or RENODX_RESOURCE_ERASE=0): reported, no gate.
    Attach(true, true);
    constexpr int PAIRS = 1000000;
    const auto start = std::chrono::steady_clock::now();
    for (int pair = 0; pair < PAIRS; ++pair) {
      const uint64_t handle = 0x40000000u + ((static_cast<uint64_t>(pair) % 4096u) << 4u);
      InitResource(&first_device, handle);
      resource::OnDestroyResource(&first_device, {handle});
    }
    const double ns = std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count() / PAIRS;
    std::printf("  erase_cost: %.1f ns an init + destroy pair (erase %s), %zu entries left\n", ns, EraseOff() ? "off" : "on", CountMaps().resources);
    return 0;
  }

  if (name == "erase_api") {
    // E9. D3D12: nothing erased (its views get no destroy event), no token walk, no erase line.
    first_device.api = reshade::api::device_api::d3d12;
    Attach(true, true);
    EraseCycles cycles;
    cycles.Init(&first_device, 0x30000000u, 41u);
    Swapchain swapchain;
    swapchain.device = &first_device;
    swapchain.buffers = {0x3F000000u, 0x3F000010u};
    MapCounts counts;
    CHECK(RunWithoutTokenWalk([&] {
      cycles.Run(3000);
      counts = CountMaps();
      SwapchainEvent(api_event::init_swapchain, &swapchain, false);
      SwapchainEvent(api_event::destroy_swapchain, &swapchain, true);
    }));
    CHECK(counts.destroyed_resources == cycles.tombstone_resources.size() && counts.destroyed_views == cycles.tombstone_views.size());
    CHECK(!cycles.tombstone_resources.empty());
    CHECK(CountLog(infos, "utils::resource erase") == 0u && CountLog(warnings, "utils::resource erase") == 0u);
    CHECK(CountLog(infos, "; erase off (not D3D9 / D3D10 / D3D11)") == 1u);
    return 0;
  }

  if (name == "erase_double_destroy" || name == "erase_double_destroy_env0") {
    // E10. A second destroy event of an erased resource and of an erased view: quiet. CONTROL (=0): the tombstones
    // answer as before (the view's warning, the resource quiet in release builds).
    Attach(true, true);
    const uint64_t resource_handle = 0x31000000u;
    InitResource(&first_device, resource_handle);
    resource::OnDestroyResource(&first_device, {resource_handle});
    resource::OnDestroyResource(&first_device, {resource_handle});
    InitResource(&first_device, resource_handle + 0x10u);
    InitView(&first_device, resource_handle + 0x10u, resource_handle + 0x1000u);
    resource::OnDestroyResourceView(&first_device, {resource_handle + 0x1000u});
    resource::OnDestroyResourceView(&first_device, {resource_handle + 0x1000u});
    CHECK(errors.empty());
    if (name == "erase_double_destroy") {
      CHECK(!HasResource(resource_handle) && !HasView(resource_handle + 0x1000u));
      CHECK(CountLog(warnings, "already destroyed") == 0u);
    } else {
      CHECK(HasResource(resource_handle) && HasView(resource_handle + 0x1000u));
      CHECK(CountLog(warnings, "Resource view already destroyed") == 1u);
    }
    return 0;
  }

  if (name == "erase_double_destroy_after_off") {
    // E10b. The second destroy events come once erase has turned off: the entries left the maps before that, so they are
    // quiet too. A module asking now is told with a warning.
    Attach(true, true);
    const uint64_t resource_handle = 0x31000000u;
    InitResource(&first_device, resource_handle);
    resource::OnDestroyResource(&first_device, {resource_handle});
    InitResource(&first_device, resource_handle + 0x10u);
    InitView(&first_device, resource_handle + 0x10u, resource_handle + 0x1000u);
    resource::OnDestroyResourceView(&first_device, {resource_handle + 0x1000u});
    CHECK(!HasResource(resource_handle) && !HasView(resource_handle + 0x1000u));
    resource::TurnOffErase("the test");
    CHECK(EraseOff() && CountLog(warnings, "utils::resource erase off: the test") == 1u);
    resource::OnDestroyResource(&first_device, {resource_handle});
    resource::OnDestroyResourceView(&first_device, {resource_handle + 0x1000u});
    CHECK(errors.empty());
    HMODULE partner = LoadTestDll(L"view_filter_partner");
    CHECK(partner != nullptr);
    Export<void (*)()>(partner, "PartnerAskErase")();
    Export<void (*)(bool)>(partner, "PartnerAttach")(false);
    CHECK(CountLog(warnings, "utils::resource erase off at attach: the test") == 1u);
    Export<void (*)()>(partner, "PartnerDetach")();
    return 0;
  }

  if (name == "erase_ports_inert") {
    // E11. Every module flag-off (this one, a partner built with erase, today's add-on): the counts of a process
    // without erase, no sizing line at resize or exit, no erase line, no token walk, WANTED never set.
    Attach(true, false);
    HMODULE partner = LoadTestDll(L"view_filter_partner");
    CHECK(partner != nullptr);
    Export<void (*)(bool)>(partner, "PartnerAttach")(false);
    HMODULE old = LoadTestDll(L"view_filter_old");
    CHECK(old != nullptr);
    Export<void (*)()>(old, "TodayAttach")();
    // This module attached first, so it is the elected handler: its swap-chain handlers are the ones called (M9).
    CHECK(!event_lists[static_cast<size_t>(api_event::destroy_swapchain)].empty());
    EraseCycles cycles;
    cycles.Init(&first_device, 0x30000000u, 43u);
    Swapchain swapchain;
    swapchain.device = &first_device;
    swapchain.buffers = {0x3F000000u, 0x3F000010u};
    MapCounts counts;
    CHECK(RunWithoutTokenWalk([&] {
      cycles.Run(5000);
      counts = CountMaps();
      SwapchainEvent(api_event::init_swapchain, &swapchain, false);
      SwapchainEvent(api_event::destroy_swapchain, &swapchain, true);
      SwapchainEvent(api_event::init_swapchain, &swapchain, true);
      SwapchainEvent(api_event::destroy_swapchain, &swapchain, false);
    }));
    CHECK(counts.destroyed_resources == cycles.tombstone_resources.size() && counts.destroyed_views == cycles.tombstone_views.size());
    CHECK(!cycles.tombstone_resources.empty());
    CHECK(CountLog(infos, "utils::resource: ") == 0u);
    CHECK(CountLog(infos, "utils::resource erase") == 0u && CountLog(warnings, "utils::resource erase") == 0u);
    CHECK((resource::erase_block.data->control.load() & resource::RESOURCE_ERASE_WANTED) == 0u);
    // Today's diagnostics stay where nobody asked: a destroy of a handle never seen still logs it. Release only: in a
    // Debug build that miss is resource.hpp's assert(found) itself (no_dialogs.hpp turns it into exit 3).
#ifdef NDEBUG
    resource::OnDestroyResource(&first_device, {0x3E000000u});
    resource::OnDestroyResourceView(&first_device, {0x3E001000u});
    CHECK(CountLog(errors, "not found for handle") == 2u);
#endif
    Export<void (*)()>(old, "TodayDetach")();
    Export<void (*)()>(partner, "PartnerDetach")();
    return 0;
  }

  std::printf("unknown part %s\n", part);
  return 1;
}

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);  // a crash keeps every line printed before it (R-670)
  if (argc >= 4 && std::strcmp(argv[1], "--push-arm") == 0) return view_filter_push::RunArm(argv[2], argv[3]);
  if (argc >= 3 && std::strcmp(argv[1], "--part") == 0) {
    const int result = RunPart(argv[2]);
    std::fflush(stdout);
    return result;
  }
  struct Part {
    const char* name;
    const char* memo;
    const char* check;
    const char* erase = nullptr;
  };
  constexpr std::array<Part, 41> PARTS = {{
      {"random", nullptr, nullptr},
      {"check", nullptr, "1"},
      {"threads_check", nullptr, "1"},
      {"threads_fast", nullptr, nullptr},
      {"threads_partner_writes", nullptr, nullptr},
      {"reuse", nullptr, nullptr},
      {"sticky", nullptr, nullptr},
      {"old_before", nullptr, nullptr},
      {"old_init_device", nullptr, nullptr},
      {"old_present", nullptr, nullptr},
      {"old_tokens", nullptr, nullptr},
      {"pinned", nullptr, nullptr},
      {"memo0", "0", nullptr},
      {"memo1", "1", nullptr},
      {"interest", nullptr, nullptr},
      {"goldens", nullptr, nullptr},
      {"full", nullptr, nullptr},
      {"cost", nullptr, nullptr},
      {"push", nullptr, nullptr},
      {"erase_cycles", nullptr, nullptr},
      {"erase_cycles_env0", nullptr, nullptr, "0"},
      {"erase_cycles_flag_off", nullptr, nullptr},
      {"erase_order", nullptr, nullptr},
      {"erase_stale_reuse", nullptr, nullptr},
      {"erase_live_overwrite_init", nullptr, nullptr},
      {"erase_live_overwrite_swapchain", nullptr, nullptr},
      {"erase_old_module", nullptr, nullptr},
      {"erase_today_module", nullptr, nullptr},
      {"erase_pointer_form", nullptr, nullptr},
      {"erase_view_pointer_form", nullptr, nullptr},
      {"erase_swapchain_kept", nullptr, nullptr},
      {"erase_callbacks_see", nullptr, nullptr},
      {"erase_self_made", nullptr, nullptr},
      {"erase_cost", nullptr, nullptr},
      {"erase_cost", nullptr, nullptr, "0"},
      {"erase_cost", nullptr, nullptr},
      {"erase_api", nullptr, nullptr},
      {"erase_double_destroy", nullptr, nullptr},
      {"erase_double_destroy_env0", nullptr, nullptr, "0"},
      {"erase_double_destroy_after_off", nullptr, nullptr},
      {"erase_ports_inert", nullptr, nullptr},
  }};
  // --only a,b,c: those parts alone (the mutants' runs).
  const std::string only = (argc >= 3 && std::strcmp(argv[1], "--only") == 0) ? ("," + std::string(argv[2]) + ",") : std::string();
  if (!only.empty()) {
    std::vector<std::string> names;
    for (const Part& part : PARTS) names.emplace_back(part.name);
    renodx_test::PartNames(argv[2], names);
  }
  std::wstring exe(MAX_PATH, L'\0');
  exe.resize(GetModuleFileNameW(nullptr, exe.data(), MAX_PATH));
  int failed = 0;
  size_t ran = 0u;
  for (const Part& part : PARTS) {
    if (!only.empty() && only.find("," + std::string(part.name) + ",") == std::string::npos) continue;
    ++ran;
    SetEnvironmentVariableA("RENODX_RESOURCE_MEMO", part.memo);
    SetEnvironmentVariableA("RENODX_RESOURCE_MEMO_CHECK", part.check);
    SetEnvironmentVariableA("RENODX_RESOURCE_ERASE", part.erase);
    std::wstring command = L"\"" + exe + L"\" --part " + std::wstring(part.name, part.name + std::strlen(part.name));
    STARTUPINFOW startup = {.cb = sizeof(STARTUPINFOW)};
    PROCESS_INFORMATION process = {};
    std::fflush(stdout);
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, TRUE, 0u, nullptr, nullptr, &startup, &process)) {
      std::printf("FAIL %s: not started\n", part.name);
      ++failed;
      continue;
    }
    // push waits for its two arms (up to 600 s each) itself.
    WaitForSingleObject(process.hProcess, (std::strcmp(part.name, "push") == 0) ? 1260000u : 120000u);
    DWORD code = 1u;
    GetExitCodeProcess(process.hProcess, &code);
    if (code == STILL_ACTIVE) {
      TerminateProcess(process.hProcess, 3u);
      std::printf("FAIL %s: hung\n", part.name);
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    std::printf("%s %s\n", code == 0u ? "ok  " : "FAIL", part.name);
    failed += (code == 0u) ? 0 : 1;
  }
  if (failed == 0) {
    std::printf("tw_view_filter: all %zu parts passed\n", ran);
  } else {
    std::printf("tw_view_filter: %d parts FAILED\n", failed);
  }
  return failed == 0 ? 0 : 1;
}
