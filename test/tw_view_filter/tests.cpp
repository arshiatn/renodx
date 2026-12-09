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
#include <string>
#include <vector>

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
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int level, const char* message) {
  const std::unique_lock lock(log_mutex);
  if (level == static_cast<int>(reshade::log::level::warning)) warnings.emplace_back(message);
  if (level == static_cast<int>(reshade::log::level::info)) infos.emplace_back(message);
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

static void Present() {
  const auto list = event_lists[static_cast<size_t>(api_event::present)];
  for (void* callback : list) {
    reinterpret_cast<reshade::addon_event_traits<api_event::present>::decl>(callback)(nullptr, nullptr, nullptr, nullptr, 0u, nullptr);
  }
}

static void Attach(bool read) {
  resource::use_view_filter = read;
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
  void dispatch_rays(resource raygen, uint64_t raygen_offset, uint64_t raygen_size, resource miss, uint64_t miss_offset, uint64_t miss_size, uint64_t miss_stride, resource hit_group, uint64_t hit_group_offset, uint64_t hit_group_size, uint64_t hit_group_stride, resource callable, uint64_t callable_offset, uint64_t callable_size, uint64_t callable_stride, uint32_t width, uint32_t height, uint32_t depth) override { throw std::runtime_error("unexpected call: dispatch_rays"); }
  void copy_acceleration_structure(resource_view source, resource_view dest, acceleration_structure_copy_mode mode) override { throw std::runtime_error("unexpected call: copy_acceleration_structure"); }
  void build_acceleration_structure(acceleration_structure_type type, acceleration_structure_build_flags flags, uint32_t input_count, const acceleration_structure_build_input* inputs, resource scratch, uint64_t scratch_offset, resource_view source, resource_view dest, acceleration_structure_build_mode mode) override { throw std::runtime_error("unexpected call: build_acceleration_structure"); }
  void query_acceleration_structures(uint32_t count, const resource_view* acceleration_structures, query_heap heap, query_type type, uint32_t first) override { throw std::runtime_error("unexpected call: query_acceleration_structures"); }
  void update_buffer_region(const void* data, resource dest, uint64_t dest_offset, uint64_t size) override { throw std::runtime_error("unexpected call: update_buffer_region"); }
  void update_texture_region(const subresource_data& data, resource dest, uint32_t dest_subresource, const subresource_box* dest_box = nullptr) override { throw std::runtime_error("unexpected call: update_texture_region"); }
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
        Present();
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
      Present();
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
        Present();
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
  };
  constexpr std::array<Part, 19> PARTS = {{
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
  }};
  std::wstring exe(MAX_PATH, L'\0');
  exe.resize(GetModuleFileNameW(nullptr, exe.data(), MAX_PATH));
  int failed = 0;
  for (const Part& part : PARTS) {
    SetEnvironmentVariableA("RENODX_RESOURCE_MEMO", part.memo);
    SetEnvironmentVariableA("RENODX_RESOURCE_MEMO_CHECK", part.check);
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
    std::printf("tw_view_filter: all %zu parts passed\n", PARTS.size());
  } else {
    std::printf("tw_view_filter: %d parts FAILED\n", failed);
  }
  return failed == 0 ? 0 : 1;
}
