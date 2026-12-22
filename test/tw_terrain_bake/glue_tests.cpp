// The add-on's part of the terrain bake (rt_terrain_bake.hpp under TWATTILA_HIT_MATERIALS) without the game: tests.cpp's scene,
// its shaders and draws reported as ReShade does, so that RenoDX's own hooks (command_action, pipeline, state) call it.
//
// Bars (written before any run):
//   A frame bakes once a join that reads the sums was drawn, not before; what EndFrame hands over passes tests.cpp's (i), and (ii)'s
//   ground after a frame that nobody ended. Everything bound after each of the game's draws is what was bound before it.
//   The levels go with the setting, with a new size, two presents after the last bake, with their device and with the add-on: at
//   least 9 tenths of their memory is given back; the new size is not made in the frame that let the old one go.
//   A shader is made while the bake's lock is held; a draw that waits for the pipelines' map holds none of the bake's locks.
//   A layer drawn again reads through the game's samplers, not the upscaler's biased clones: the same numbers as without clones.
// `planted`: the same program with run.ps1's faults, each of which must fail its cell. `in_flight`: the levels let go while the card
// may still read them (else the test waits for the card first).
//
// tests.exe <repository> <vanilla .cso folder> <TDD .cso folder> <level size> <folder of the test's own .cso> <glue | planted | in_flight>
#define TWATTILA_HIT_MATERIALS
#define TERRAIN_GLUE

#include <windows.h>

#include <atomic>
#include <chrono>
#include <string_view>

#include "test/tw_particle_history/mock_reshade.hpp"
#include "./tests.cpp"

namespace action = renodx::utils::command_action;
namespace lod_bias = twattila::texture_lod_bias::internal;
using Event = reshade::addon_event;
using Stage = reshade::api::pipeline_stage;

// ---- ReShade: its exports, its device and command list, its events ----

static std::array<std::vector<void*>, 512> event_lists;
static std::vector<std::string> log_lines;
extern "C" __declspec(dllexport) const char* const NAME = "Terrain bake glue test";
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  log_lines.emplace_back(message);
  if (log_lines.back().find("Terrain at ray hits") != std::string::npos) std::printf("  log: %s\n", message);
}
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t*) { return false; }
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
__declspec(dllexport) void ReShadeRegisterEvent(Event event, void* callback) { event_lists[static_cast<size_t>(event)].push_back(callback); }
__declspec(dllexport) void ReShadeRegisterEventForAddon(void*, Event event, void* callback) { event_lists[static_cast<size_t>(event)].push_back(callback); }
__declspec(dllexport) void ReShadeUnregisterEvent(Event event, void* callback) { std::erase(event_lists[static_cast<size_t>(event)], callback); }
__declspec(dllexport) void ReShadeUnregisterEventForAddon(void*, Event event, void* callback) { std::erase(event_lists[static_cast<size_t>(event)], callback); }
}

template <typename Base>
struct WithPrivateData : Base {
  std::map<std::array<uint8_t, 16>, uint64_t> data;
  static std::array<uint8_t, 16> Key(const uint8_t guid[16]) {
    std::array<uint8_t, 16> key;
    std::memcpy(key.data(), guid, key.size());
    return key;
  }
  void get_private_data(const uint8_t guid[16], uint64_t* value) const override {
    const auto found = data.find(Key(guid));
    *value = (found != data.end() ? found->second : 0);
  }
  void set_private_data(const uint8_t guid[16], const uint64_t value) override { data[Key(guid)] = value; }
};
using GameDevice = WithPrivateData<mock::Device>;
struct GameCommands : WithPrivateData<mock::CommandList> {
  void draw(uint32_t vertices, uint32_t instances, uint32_t first_vertex, uint32_t first_instance) override {
    native->DrawInstanced(vertices, instances, first_vertex, first_instance);
  }
  void draw_indexed(uint32_t indices, uint32_t instances, uint32_t first_index, int32_t base_vertex, uint32_t first_instance) override {
    native->DrawIndexedInstanced(indices, instances, first_index, base_vertex, first_instance);
  }
};
static std::unique_ptr<GameDevice> game_device;
static std::unique_ptr<GameCommands> commands;

struct Queue : reshade::api::command_queue {
  uint64_t get_native() const override { return 0; }
  void get_private_data(const uint8_t[16], uint64_t* value) const override { *value = 0; }
  void set_private_data(const uint8_t[16], const uint64_t) override {}
  reshade::api::device* get_device() override { return game_device.get(); }
  reshade::api::command_queue_type get_type() const override { return reshade::api::command_queue_type::graphics; }
  void wait_idle() const override {}
  void flush_immediate_command_list() const override {}
  reshade::api::command_list* get_immediate_command_list() override { return commands.get(); }
  void begin_debug_event(const char*, const float[4]) override {}
  void end_debug_event() override {}
  void insert_debug_marker(const char*, const float[4]) override {}
  bool wait(reshade::api::fence, uint64_t) override { return false; }
  bool signal(reshade::api::fence, uint64_t) override { return false; }
  uint64_t get_timestamp_frequency() const override { return 0; }
};
static Queue queue;
static mock::Swapchain swapchain;

template <Event EVENT, typename... Arguments>
static bool Fire(Arguments... arguments) {
  using Handler = typename reshade::addon_event_traits<EVENT>::decl;
  const std::vector<void*> handlers = event_lists[static_cast<size_t>(EVENT)];
  bool skipped = false;
  for (void* handler : handlers) {
    if constexpr (std::is_same_v<std::invoke_result_t<Handler, Arguments...>, bool>) {
      skipped = reinterpret_cast<Handler>(handler)(arguments...) || skipped;
    } else {
      reinterpret_cast<Handler>(handler)(arguments...);
    }
  }
  return skipped;
}

static void ReportShader(ID3D11DeviceChild* shader, bool is_vertex, std::span<const uint8_t> code) {
  reshade::api::shader_desc desc = {code.data(), code.size()};
  const reshade::api::pipeline_subobject part = {
      (is_vertex ? reshade::api::pipeline_subobject_type::vertex_shader : reshade::api::pipeline_subobject_type::pixel_shader), 1, &desc};
  Fire<Event::init_pipeline>(static_cast<reshade::api::device*>(game_device.get()), reshade::api::pipeline_layout{0}, 1u, &part,
                             reshade::api::pipeline{reinterpret_cast<uint64_t>(shader)});
}

static void ReportBind(ID3D11DeviceChild* shader, bool is_vertex) {
  Fire<Event::bind_pipeline>(static_cast<reshade::api::command_list*>(commands.get()), is_vertex ? Stage::vertex_shader : Stage::pixel_shader,
                             reshade::api::pipeline{reinterpret_cast<uint64_t>(shader)});
}

static ComPtr<ID3D11SamplerState> biased_clone;
static bool upscaler_biases = false;  // its clones are bound in the game's samplers' places
static int glue_state_changes = 0;

static bool ReportDraw(UINT count, bool indexed) {
  std::array<ID3D11SamplerState*, lod_bias::SLOTS> game_samplers = {};
  if (upscaler_biases) {
    std::shared_ptr<lod_bias::Slots> held;
    auto* slots = lod_bias::ImmediateSlots(commands.get(), &held);
    context->PSGetSamplers(0, lod_bias::SLOTS, game_samplers.data());
    for (UINT slot = 0; slot < lod_bias::SLOTS; ++slot) {
      slots->game[slot] = game_samplers[slot];
      if (game_samplers[slot] == wrapped.Get()) context->PSSetSamplers(slot, 1, biased_clone.GetAddressOf());
    }
  }
  const Snapshot before = TakeSnapshot();
  const bool skipped = (indexed ? Fire<Event::draw_indexed>(static_cast<reshade::api::command_list*>(commands.get()), count, 1u, 0u, 0, 0u)
                                : Fire<Event::draw>(static_cast<reshade::api::command_list*>(commands.get()), count, 1u, 0u, 0u));
  if (!skipped) {
    if (indexed) {
      context->DrawIndexedInstanced(count, 1, 0, 0, 0);
    } else {
      context->Draw(count, 0);
    }
  }
  glue_state_changes += (TakeSnapshot() == before ? 0 : 1);
  if (upscaler_biases) {
    context->PSSetSamplers(0, lod_bias::SLOTS, game_samplers.data());
    for (auto* sampler : game_samplers) {
      if (sampler != nullptr) sampler->Release();
    }
  }
  return true;
}

static void Present() {
  Fire<Event::present>(static_cast<reshade::api::command_queue*>(&queue), static_cast<reshade::api::swapchain*>(&swapchain),
                       static_cast<const reshade::api::rect*>(nullptr), static_cast<const reshade::api::rect*>(nullptr), 0u,
                       static_cast<const reshade::api::rect*>(nullptr));
  context->Flush();
}

// ---- the game's frames ----

static bool waits_for_card = true;

static void WaitForCard() {
  constexpr D3D11_QUERY_DESC DESC = {.Query = D3D11_QUERY_EVENT};
  ComPtr<ID3D11Query> query;
  CHECK_HR(device->CreateQuery(&DESC, query.GetAddressOf()));
  context->End(query.Get());
  BOOL done = FALSE;
  while (context->GetData(query.Get(), &done, sizeof(done), 0) != S_OK) Sleep(0);
}

// Before something that may let the levels go.
static void BeforeFree() {
  if (waits_for_card) WaitForCard();
}

static void SetMainCamera(const View& view, bool is_main = true) {
  SetConstants("camera_VS_PS", view.constants);
  auto& uploads = twattila::anti_aliasing::internal::runtime.uploads;
  uploads.clear();
  auto& upload = uploads.emplace_back();
  upload.buffer = buffers["camera_VS_PS"].Get();
  upload.held = buffers["camera_VS_PS"];
  upload.camera.view_projection = view.view_projection;
  upload.camera.position = view.eye;
  upload.camera.valid = is_main;
}

static void GameFrame(const View& view, const Options& options = {}) {
  SetMainCamera(view);
  SetWeather(0.f, false, true);
  DrawGame(view, options);
}

static std::optional<terrain::FrameOutput> HandOver() { return terrain::EndFrame(captured_rocks); }

static bool IsBaked(const std::optional<terrain::FrameOutput>& output) {
  return output && output->size != 0 && output->sums[0] && output->levels.front().half_width == terrain::FIRST_HALF_WIDTH;
}

// The frame's hits against its picture without shroud, drawn after the hand-over.
static Result CompareHits(const View& view, const terrain::FrameOutput& output, const Options& options, uint32_t join) {
  SetWeather(0.f, false, false);
  DrawGame(view, options);
  const terrain::Bake& bake = terrain::internal::runtime.bake;
  ProbeConstants constants = HitConstants(bake, join);
  constants.levels = output.levels;
  constants.sum_size = static_cast<float>(output.size);
  constants.join = output.join;
  constants.rock_blends = output.rock_blends.front();
  constants.global_blends = output.global_blends;
  return Hits(bake, constants, join);
}

// Counts the textures that it is told of and that D3D11 has not destroyed yet: their private data goes with them, once nobody holds
// them, a view or the context neither.
class Alive final : public IUnknown {
 public:
  static inline std::atomic<int> count = 0;
  static void Watch(const terrain::Bake& bake) {
    constexpr GUID ALIVE = {0x3b0c6f0e, 0x5f5a, 0x4d0b, {0x8e, 0x11, 0x27, 0x9a, 0x6c, 0x42, 0x10, 0x5d}};
    const auto watch = [&](ID3D11Resource* resource) {
      ComPtr<Alive> alive;
      alive.Attach(new Alive);
      CHECK_HR(resource->SetPrivateDataInterface(ALIVE, alive.Get()));
    };
    for (const auto& sum : bake.sums) watch(sum.Get());
    for (const auto& view : bake.depth_views) {
      ComPtr<ID3D11Resource> depth;
      view->GetResource(depth.GetAddressOf());
      watch(depth.Get());
    }
  }

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** out) override {
    *out = (id == __uuidof(IUnknown) ? this : nullptr);
    if (*out == nullptr) return E_NOINTERFACE;
    AddRef();
    return S_OK;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return ++references_; }
  ULONG STDMETHODCALLTYPE Release() override {
    const ULONG left = --references_;
    if (left == 0) delete this;
    return left;
  }

 private:
  Alive() { ++count; }
  ~Alive() { --count; }
  std::atomic<ULONG> references_ = 1;
};

// How much of `expected` bytes came back within a second since `before` was measured. What comes later counts as not given back, but
// is told: it is the driver's delay then, no leak.
static double GivenBack(uint64_t before, double expected) {
  const auto start = std::chrono::steady_clock::now();
  const auto milliseconds = [&]() { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(); };
  const auto measure = [&](double limit) {
    double share = 0.;
    do {
      WaitForCard();
      context->Flush();
      share = (static_cast<double>(before) - static_cast<double>(UsedMemory())) / expected;
      if (share < 0.9) Sleep(10);
    } while (share < 0.9 && milliseconds() < limit);
    return share;
  };
  const double in_time = measure(1000.);
  std::printf("  %.0f MiB before, %.2f of the levels' %.0f MiB came back in %.0f ms\n", static_cast<double>(before) / 1048576., in_time, expected / 1048576., milliseconds());
  if (in_time < 0.9) {
    const double late = measure(6000.);
    std::printf("  late: %.2f after %.0f ms\n", late, milliseconds());
  }
  return in_time;
}

static size_t LogLines(std::string_view text) {
  return static_cast<size_t>(std::ranges::count_if(log_lines, [&](const std::string& line) { return line.find(text) != std::string::npos; }));
}

static void MakeGameObjects() {
  game_device = std::make_unique<GameDevice>();
  commands = std::make_unique<GameCommands>();
  commands->owner = game_device.get();
  swapchain.owner = game_device.get();
}

// The scene's device goes, as with a game that makes a new one.
static void LetDeviceGo() {
  WaitForCard();
  context->ClearState();
  twattila::anti_aliasing::internal::runtime.uploads.clear();
  Fire<Event::destroy_command_list>(static_cast<reshade::api::command_list*>(commands.get()));
  Fire<Event::destroy_device>(static_cast<reshade::api::device*>(game_device.get()));
  buffers.clear();
  views.clear();
  programs.clear();
  tiles.clear();
  boxes.clear();
  rocks.clear();
  rock_states.clear();
  custom_tile = {};
  screen = {};
  frame = {};
  rasterizers = {};
  probe_outputs = {};
  probe_output_views = {};
  for (auto state : {std::ref(wrapped), std::ref(clamped), std::ref(point), std::ref(biased_clone)}) state.get().Reset();
  add_state.Reset();
  unweighted_state.Reset();
  depth_state.Reset();
  no_depth_state.Reset();
  probe.Reset();
  points_probe.Reset();
  surface_shader.Reset();
  global_vertex_shader.Reset();
  class_buffer.Reset();
  probe_buffer.Reset();
  no_number.Reset();
  game_device->native.Reset();
  commands->native.Reset();
  context->Flush();
  context.Reset();
  device.Reset();
}

static std::atomic<bool> making_shader = false;
static std::atomic<bool> may_go_on = true;
static void HoldPipelines(renodx::utils::pipeline::PipelineInfo*, uint32_t, const reshade::api::pipeline_subobject*) {
  making_shader = true;
  while (!may_go_on) Sleep(1);
}

int main(int count, char** arguments) {
  const std::string_view mode = (count > 6 ? arguments[6] : "glue");
  const bool planted = mode == "planted";
  waits_for_card = mode != "in_flight";
  const auto size = static_cast<uint32_t>(std::atoi(arguments[4]));
  const double levels_bytes = 8. * 26. * size * size;
  auto& runtime = terrain::internal::runtime;
  auto& places = terrain::internal::shader_places;
  // A cell that one of the planted faults must fail.
  const auto cell = [&](const char* name, bool passes) {
    if (planted) {
      Control(name, !passes);
    } else {
      Bar(name, passes);
    }
  };
  // The other cells say nothing about the faults.
  const auto bar = [&](const char* name, bool passes) {
    if (!planted) Bar(name, passes);
  };

  MakeGameObjects();
  // As the add-on attaches: its callbacks first, command_action takes the events that they ask for.
  for (const auto& shader : terrain::SHADERS) {
    action::Register(terrain::OnDraw, {.shader_hash = shader.hash, .command_types = action::COMMAND_TYPE_DIRECT_DRAW});
  }
  action::Use(DLL_PROCESS_ATTACH);
  hooks = {.made = ReportShader, .bound = ReportBind, .draw = ReportDraw};
  const auto set_up = [&]() {
    Fire<Event::init_command_list>(static_cast<reshade::api::command_list*>(commands.get()));
    SetUp(count, arguments, false);
    game_device->native = device;
    commands->native = context;
  };
  set_up();
  terrain::Install(heights_code);
  terrain::Use(size, false);

  const View view_a = MakeView({0.f, 14.f, -58.f}, 0.f, -22.f);
  const View view_b = MakeView({22.f, 14.f, -38.f}, -30.f, -22.f);
  const auto say = [&](const char* name, const Result& result) {
    Say(name, "ground", result.all_ground);
    Say(name, "rocks", result.rock);
    return result.all_ground.Passes() && result.rock.Passes() && result.height_99 <= 0.05;
  };

  // 1. The first frames.
  GameFrame(view_a);
  auto output = HandOver();
  bar("nothing is baked before a join was seen", runtime.bake.size == 0 && output && output->join == terrain::JOIN_FULL && output->levels.front().half_width == 0.f);
  Present();
  // Frames until one is baked: a frame after the levels went has none yet.
  const auto baked_again = [&]() {
    for (int tries = 0; tries < 4; ++tries) {
      GameFrame(view_a);
      output = HandOver();
      Present();
      if (IsBaked(output)) return true;
    }
    return false;
  };
  const uint64_t empty = UsedMemory();
  GameFrame(view_a);
  output = HandOver();
  bar("the next frame is baked", IsBaked(output) && output->size == size && output->generation == 1 && runtime.bake.draws > 0);
  Require(IsBaked(output), "a baked frame");
  const uint32_t draws = runtime.bake.draws;
  bar("(i) through the hooks", say("through the hooks", CompareHits(view_a, *output, {}, 0x4EF8E3EA)));
  bar("nothing is baked after the hand-over", runtime.bake.draws == draws);
  bar("the rocks' blends come by their depth draws", output->rock_blends == std::vector<uint32_t>(rocks.size(), ALL_ADD));
  WaitForCard();
  std::printf("  the levels' memory %.0f MiB, by their formats %.0f\n", static_cast<double>(UsedMemory() - empty) / 1048576., levels_bytes / 1048576.);
  Present();

  // 2. A frame that nobody ends; what it left must not come into the next.
  GameFrame(view_a);
  const size_t left = runtime.rocks.size();
  Present();
  bar("a frame without a hand-over ends at the present", left > 0 && runtime.rocks.empty());
  GameFrame(view_b);
  output = HandOver();
  bar("the next one is baked round its own camera", IsBaked(output) && output->levels.front().centre_x == view_b.eye[0] && output->rock_blends.size() == rocks.size());
  Require(IsBaked(output), "a baked frame");
  bar("(ii) through the hooks", say("after a frame without a hand-over", CompareHits(view_b, *output, {}, 0x4EF8E3EA)));
  Present();

  // 3. Rocks that pair by their mesh, or not at all: once in the log.
  GameFrame(view_a);
  auto moved = captured_rocks;
  for (auto& key : moved) key.first_instance = 7;
  moved.push_back(moved.front());
  moved.back().first = 3;
  output = terrain::EndFrame(moved);
  bar("rocks with other instances pair by their mesh; an unknown one says so",
      output && output->rock_blends == std::vector<uint32_t>{ALL_ADD, ALL_ADD, terrain::BLENDS_UNKNOWN} && LogLines("paired by the mesh") == 1
          && LogLines("without a material draw") == 1);
  Present();

  // 4. The whole-map layer's blend word, for its frame only.
  for (const bool global_layer : {true, true, false}) {
    GameFrame(view_a, {.join = 0x7A90748A, .global_layer = global_layer});
    output = HandOver();
    Present();
    if (global_layer) bar("78D5A2EC's blend word is handed over", output && output->global_blends == ALL_ADD && output->join == (terrain::JOIN_GLOBAL_BLEND | terrain::JOIN_RAIN_CONSTANTS));
  }
  bar("and is gone in a frame without it", output && output->global_blends == terrain::NO_LAYER);

  // 5. Another camera's terrain draws: a water reflection's.
  SetMainCamera(view_a, false);
  DrawGame(view_a, {});
  output = HandOver();
  bar("another camera's draws are not baked, its join is not the frame's", !output && runtime.begun_frame != runtime.frame);
  Present();

  // 6. The upscaler's biased samplers.
  {
    D3D11_SAMPLER_DESC desc = {};
    wrapped->GetDesc(&desc);
    desc.MipLODBias = -3.f;
    CHECK_HR(device->CreateSamplerState(&desc, biased_clone.GetAddressOf()));
    const auto slots = lod_bias::SlotsFor(game_device.get(), true);
    // Both frames with the depths over the ground's own heights, which are read back some frames late.
    for (int tries = 0; tries < 50 && !(IsBaked(output) && runtime.bake.ranges.front().height < 20.f); ++tries) {
      WaitForCard();
      Require(baked_again(), "a baked frame");
    }
    bar("the ground's heights are known", runtime.bake.heights && runtime.bake.ranges.front().height < 20.f);
    GameFrame(view_a);
    output = HandOver();
    Require(IsBaked(output), "a baked frame");
    const Result unbiased = CompareHits(view_a, *output, {}, 0x4EF8E3EA);
    say("without clones", unbiased);
    Present();
    slots->tracking = true;
    slots->biased = true;
    upscaler_biases = true;
    GameFrame(view_a);
    upscaler_biases = false;
    slots->biased = false;
    slots->tracking = false;
    slots->game = {};
    output = HandOver();
    Require(IsBaked(output), "a baked frame");
    const Result biased = CompareHits(view_a, *output, {}, 0x4EF8E3EA);
    say("with the upscaler's clones bound", biased);
    cell("a layer drawn again reads through the game's samplers",
         biased.all_ground.colour_mean == unbiased.all_ground.colour_mean && biased.all_ground.colour_95 == unbiased.all_ground.colour_95
             && biased.all_ground.gloss_mean == unbiased.all_ground.gloss_mean);
    Present();
  }

  // 7. The locks, from the threads that take them in the game: one makes shaders, one draws.
  const auto finishes = [](const std::atomic<bool>& done, int milliseconds) {
    for (int waited = 0; waited < milliseconds && !done; ++waited) Sleep(1);
    return done.load();
  };
  {
    std::atomic<bool> made = false;
    std::unique_lock held(runtime.mutex);
    std::thread maker([&]() {
      const auto& program = *programs.at(0xF0B084E0);
      ReportShader(program.pixel.Get(), false, program.code);
      made = true;
    });
    cell("a shader is made while the bake's lock is held", finishes(made, 2000));
    held.unlock();
    maker.join();
  }
  {
    const auto& tile = *programs.at(0x6ECB6C09);
    const auto& depth = *programs.at(0xF0B084E0);
    ReportBind(depth.pixel.Get(), false);
    ReportBind(tile.vertex.Get(), true);
    renodx::utils::pipeline::RegisterOnInitCallback(HoldPipelines);
    making_shader = false;
    may_go_on = false;
    std::atomic<bool> drawn = false;
    std::thread maker([&]() { ReportShader(tile.vertex.Get(), true, tile.code); });
    Require(finishes(making_shader, 2000), "a shader being made");
    std::thread drawer([&]() {
      action::CommandContext<action::DrawIndexedArguments> command = {.cmd_list = commands.get(), .arguments = {.index_count = 3, .instance_count = 1}};
      terrain::AfterDraw(command, nullptr);
      drawn = true;
    });
    const bool waits = !finishes(drawn, 300);
    const bool lock_free = runtime.mutex.try_lock();
    if (lock_free) runtime.mutex.unlock();
    const bool places_free = places.mutex.try_lock();
    if (places_free) places.mutex.unlock();
    may_go_on = true;
    maker.join();
    drawer.join();
    renodx::utils::pipeline::UnregisterOnInitCallback(HoldPipelines);
    bar("a draw waits for the shader that is being made", waits);
    cell("a draw that waits for the pipelines' map holds no lock of the bake's", waits && lock_free && places_free);
  }
  Present();

  // 8. A join without sums: nothing to bake, and the levels' memory goes.
  Require(baked_again() && baked_again(), "a baked frame");
  output.reset();
  uint64_t before = UsedMemory();
  for (uint64_t index = 0; index < terrain::internal::RETAIN_FRAMES + 1; ++index) {
    GameFrame(view_a, {.join = 0xC219B2B6});
    output = HandOver();
    BeforeFree();
    Present();
  }
  bar("the low join bakes nothing and is handed over", output && output->join == terrain::JOIN_LOW && !IsBaked(output));
  bar("the levels go two frames after the last bake", runtime.bake.size == 0 && GivenBack(before, levels_bytes) >= 0.9);

  // 9. Another size, the sums shared with the helper's device.
  Require(baked_again() && baked_again(), "a baked frame");
  uint32_t generation = output->generation;
  output.reset();
  Alive::Watch(runtime.bake);
  const int watched = Alive::count;
  BeforeFree();
  before = UsedMemory();
  terrain::Use(size / 2, true);
  bar("another size: the old levels go at once", runtime.bake.size == 0);
  GameFrame(view_a);
  HandOver();
  cell("the new ones are not made in the same frame", runtime.bake.size == 0);
  WaitForCard();
  context->Flush();
  std::printf("  of the %d old textures %d are left\n", watched, Alive::count.load());
  bar("the old textures are destroyed first", watched == static_cast<int>(terrain::SUMS + terrain::LEVELS) && Alive::count == 0);
  bar("their memory came back first", planted || GivenBack(before, levels_bytes) >= 0.9);
  Present();
  bar("the new size is baked, as a new generation", baked_again() && output->size == size / 2 && output->generation == generation + 1);
  Require(IsBaked(output), "a baked frame");
  {
    ComPtr<IDXGIResource1> resource;
    HANDLE handle = nullptr;
    bar("its sums can be shared", SUCCEEDED(output->sums[0].As(&resource)) && SUCCEEDED(resource->CreateSharedHandle(nullptr, DXGI_SHARED_RESOURCE_READ, nullptr, &handle)));
    if (handle != nullptr) CloseHandle(handle);
  }

  // 10. No memory for them: said once, not asked for again.
  output.reset();
  BeforeFree();
  terrain::Use(65536, false);
  for (int index = 0; index < 3; ++index) {
    GameFrame(view_a);
    output = HandOver();
    Present();
  }
  bar("levels that can not be made are asked for once, the frames go on", !IsBaked(output) && output && runtime.refused && LogLines("no graphics memory") == 1);
  terrain::Use(size, false);

  // 11. A draw whose shaders were made before the add-on came.
  {
    decltype(places.vertex) kept;
    {
      const std::unique_lock lock(places.mutex);
      kept = std::exchange(places.vertex, {});
    }
    for (int index = 0; index < 2; ++index) {
      GameFrame(view_a);
      output = HandOver();
      Present();
    }
    bar("unknown shaders are left out, once in the log", output && !IsBaked(output) && LogLines("were not seen") == 1);
    const std::unique_lock lock(places.mutex);
    places.vertex = kept;
  }

  // 12. The device goes, another comes.
  Require(baked_again(), "a baked frame");
  generation = output->generation;
  output.reset();
  LetDeviceGo();
  cell("the levels go with their device", runtime.bake.size == 0);
  bar("the counts are said when the levels go", LogLines("until the levels went") > 0);
  if (planted) {
    // They hold their device: the add-on would keep it alive.
    std::printf("%s: %d\n", failures == 0 ? "ALL CAUGHT" : "FAILED", failures);
    return (failures == 0 ? 0 : 1);
  }
  MakeGameObjects();
  set_up();
  bar("another device is baked on", baked_again() && output->generation == generation + 1);
  Require(IsBaked(output), "a baked frame");
  GameFrame(view_a);
  output = HandOver();
  bar("(i) on another device", say("on another device", CompareHits(view_a, *output, {}, 0x4EF8E3EA)));
  Present();
  bar("what is bound after every draw of every frame is what was before", glue_state_changes == 0);

  // 13. The add-on goes.
  output.reset();
  BeforeFree();
  before = UsedMemory();
  action::Unregister(terrain::OnDraw);
  terrain::Uninstall();
  bar("the levels go with the add-on", runtime.bake.size == 0 && places.vertex.empty() && places.pixel.empty() && GivenBack(before, levels_bytes) >= 0.9);
  const auto is_registered = [](Event event, void* callback) { return std::ranges::count(event_lists[static_cast<size_t>(event)], callback) != 0; };
  bar("no event calls it any more", !is_registered(Event::present, reinterpret_cast<void*>(&terrain::internal::OnPresent))
                                        && !is_registered(Event::destroy_device, reinterpret_cast<void*>(&terrain::internal::OnDestroyDevice)));
  GameFrame(view_a);
  Present();
  bar("a draw after it does nothing", runtime.bake.size == 0);
  std::printf("%s: %d\n", failures == 0 ? "ALL PASSED" : "FAILED", failures);
  return (failures == 0 ? 0 : 1);
}
