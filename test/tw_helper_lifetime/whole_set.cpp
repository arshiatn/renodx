// The real helper with everything on at 4K, on D3D12's debug layer: every option of the add-on's own set (tw_bridge_textures/everything.hpp
// reads them out of dlaa_bridge.hpp: a new switch is on here by itself) and each kind of request. tw_bridge_textures opens the shared
// textures; the views on them are the helper's, made here alone. Three rows, a fresh helper each: what one upscaler and one frame generation
// read, the others leave alone.
// Red: any message of the layer that KNOWN does not hold (a view, a format, a state), a set with more handles than it has room for, a
// texture that the whole set has not, a kind of request that is never answered, a pass that never ran, a refusal in the helper's log.
// The layer's messages come from two places: ray tracing's device writes its own into the helper's log; the helper's other devices (Ray
// Reconstruction, FSR, XeSS, frame generation) tell the debugger's output alone, which is heard here.
// Everything runs on a desktop of its own: no window on the player's screen.
// whole_set.exe [first]   (first: the first row alone; run by whole_set.ps1)
#define main LifetimeMain
#include "test/tw_helper_lifetime/tests.cpp"
#undef main

#include <psapi.h>
#include <winternl.h>
#include <d3dkmthk.h>  // after winternl.h: its NTSTATUS

#include <span>
#include <string_view>
#include <type_traits>
#include <utility>

#include "../no_dialogs.hpp"
#include "test/tw_bridge_textures/everything.hpp"

namespace {

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;

struct Row {
  const char* name;
  uint32_t upscaler;
  uint32_t fg_backend;
  bool reconstruction;    // Ray Reconstruction cleans the rays, else NVIDIA's NRD
  uint32_t torch_flags;   // beside RT_DI_LIGHTS: the sun and NRD exclude each other (dlaa_bridge.h RT_DI_NRD)
};
// The first asks for the whole set as it is: FSR alone has its masks, DLSS's and FSR's frame generation the haze.
constexpr std::array<Row, 3> ROWS = {{
    {.name = "FSR, DLSS Frame Generation", .upscaler = bridge_api::UPSCALER_FSR, .fg_backend = bridge_api::FG_BACKEND_DLSS, .reconstruction = false, .torch_flags = bridge_api::RT_DI_SUN},
    {.name = "Ray Reconstruction, FSR Frame Generation", .upscaler = bridge_api::UPSCALER_DLSS, .fg_backend = bridge_api::FG_BACKEND_FSR, .reconstruction = true, .torch_flags = bridge_api::RT_DI_SUN},
    {.name = "XeSS, XeSS Frame Generation", .upscaler = bridge_api::UPSCALER_XESS, .fg_backend = bridge_api::FG_BACKEND_XESS, .reconstruction = false, .torch_flags = bridge_api::RT_DI_NRD},
}};

constexpr auto KIND_NAMES = std::to_array<const char*>({"evaluate", "trace scene", "trace bounce", "trace reflections", "trace DI", "trace late", "present frame", "render sizes"});
static_assert(KIND_NAMES.size() == bridge_api::REQUEST_KINDS, "a new kind of request: ask it in Child too");

// The layer's messages that say nothing about what the helper does.
struct Known {
  std::string_view number;
  std::string_view reason;
};
constexpr std::array<Known, 1> KNOWN = {{
    {.number = "#989:", .reason = "a newer CheckFeatureSupport exists: said once a device, whatever is asked of it"},
}};

// Every program's OutputDebugString of this session, as a debugger's output window hears it [Microsoft: OutputDebugStringA; the names and
// the block, a process id and 4,092 bytes of text, are DebugView's].
class DebugOutput {
 public:
  DebugOutput() {
    buffer_ready_ = CreateEventW(nullptr, FALSE, FALSE, L"DBWIN_BUFFER_READY");
    data_ready_ = CreateEventW(nullptr, FALSE, FALSE, L"DBWIN_DATA_READY");
    mapping_ = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, BLOCK_BYTES, L"DBWIN_BUFFER");
    const bool alone = mapping_ != nullptr && GetLastError() != ERROR_ALREADY_EXISTS;
    view_ = (alone ? static_cast<const char*>(MapViewOfFile(mapping_, FILE_MAP_READ, 0, 0, 0)) : nullptr);
    Check(view_ != nullptr && buffer_ready_ != nullptr && data_ready_ != nullptr, "nobody else listens to the debugger's output (DebugView?)");
    thread_ = std::jthread([this](const std::stop_token& stop) {
      SetEvent(buffer_ready_);
      while (!stop.stop_requested()) {
        if (WaitForSingleObject(data_ready_, 50) != WAIT_OBJECT_0) continue;
        DWORD process = 0;
        std::memcpy(&process, view_, sizeof(process));
        std::string text(view_ + sizeof(process), strnlen(view_ + sizeof(process), BLOCK_BYTES - sizeof(process)));
        SetEvent(buffer_ready_);
        if (text.find("D3D12 ERROR") == std::string::npos && text.find("D3D12 WARNING") == std::string::npos && text.find("D3D12 CORRUPTION") == std::string::npos) continue;
        const std::unique_lock lock(mutex_);
        heard_.emplace_back(process, std::move(text));
      }
    });
  }
  ~DebugOutput() {
    thread_ = {};
    UnmapViewOfFile(view_);
    CloseHandle(mapping_);
    CloseHandle(data_ready_);
    CloseHandle(buffer_ready_);
  }
  DebugOutput(const DebugOutput&) = delete;
  DebugOutput& operator=(const DebugOutput&) = delete;

  // What `process` had to say of the layer's so far.
  std::vector<std::string> Of(DWORD process) {
    const std::unique_lock lock(mutex_);
    std::vector<std::string> lines;
    for (const auto& [from, text] : heard_) {
      if (from == process) lines.push_back(text);
    }
    return lines;
  }

 private:
  static constexpr DWORD BLOCK_BYTES = 4096;
  std::mutex mutex_;
  std::vector<std::pair<DWORD, std::string>> heard_;
  HANDLE buffer_ready_ = nullptr;
  HANDLE data_ready_ = nullptr;
  HANDLE mapping_ = nullptr;
  const char* view_ = nullptr;
  std::jthread thread_;
};

int Child(const Row& row) {
  auto& bridge = bridge_api::bridge;
  int failures = 0;
  const auto bar = [&](bool passed, const std::string& what) {
    std::printf("%s %s: %s\n", (passed ? "PASS" : "FAIL"), row.name, what.c_str());
    failures += (passed ? 0 : 1);
  };
  // `visit(name, handle)` for every handle a set can hold, in a set or in the block.
  const auto each_handle = [](const auto& holder, const auto& visit) {
    const auto field = [&]<typename Field>(const char* name, const Field& handles) {
      if constexpr (std::is_same_v<Field, uint64_t>) {
        visit(std::string(name), handles);
      } else if constexpr (!std::is_same_v<Field, uint32_t>) {
        for (size_t index = 0; index < std::size(handles); ++index) visit(std::format("{}[{}]", name, index), handles[index]);
      }
    };
#define VISIT(name, held) field(#name, holder.name);
    BRIDGE_SET(VISIT)
#undef VISIT
  };
  size_t handles = 0;
  each_handle(bridge_api::internal::SharedSet{}, [&](const std::string&, uint64_t) { ++handles; });
  const size_t room = bridge.published_handles.size();
  bar(handles <= room, std::format("a set has room for {} handles, the whole set has {}", room, handles));
  if (handles > room) return 1;

  DebugOutput debug_output;
  reshade::internal::get_reshade_module_handle(GetModuleHandleW(nullptr));
  const WNDCLASSW window_class = {.lpfnWndProc = DefWindowProcW, .hInstance = GetModuleHandleW(nullptr), .lpszClassName = L"TwWholeSet"};
  RegisterClassW(&window_class);
  const HWND window = CreateWindowExW(0, window_class.lpszClassName, L"", WS_POPUP | WS_VISIBLE, 0, 0, WIDTH, HEIGHT, nullptr, nullptr, window_class.hInstance, nullptr);
  Check(window != nullptr, "the game's window");
  const ComPtr<IDXGIAdapter1> adapter = TestAdapter();
  Game game;
  Check(SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, game.device.GetAddressOf(), nullptr, game.context.GetAddressOf()))
            && SUCCEEDED(game.device.As(&game.device5)) && SUCCEEDED(game.context.As(&game.context4))
            && SUCCEEDED(game.device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&game.tail))),
        "the game's D3D11 device on the GPU");
  ID3D11DeviceContext* const context = game.context.Get();

  // The game's way: a request whose first form makes pipelines for minutes goes on without its answer, which comes later.
  bridge_api::first_answer_ms = 0;
  bridge_api::SetAsked asked = tw_bridge_textures::Everything(WIDTH, HEIGHT);
  asked.upscaler = row.upscaler;
  asked.fg_backend = row.fg_backend;
  Check(tw_bridge_textures::Prepare(game.device.Get(), asked), "the whole set made and published");
  std::string missing;
  each_handle(*bridge.shared, [&](const std::string& name, uint64_t handle) { missing += (handle == 0 ? " " + name : ""); });
  if (&row == &ROWS.front()) {
    bar(missing.empty(), "every texture of the set is there; missing:" + missing);
  } else {
    std::printf("  not in this row's set:%s\n", missing.c_str());
  }
  Check(Reached([&] { return bridge.shared->ready != 0 && bridge.shared->ready != bridge_api::READY_WARMING; }, bridge.process) && bridge.shared->ready != 0, "the helper ready");
  const DWORD helper_id = GetProcessId(bridge.process);

  // The camera 2 m over a floor, looking along +z; a plate over a part of it, and a torch.
  constexpr float NEAR_PLANE = 0.5f;
  constexpr float FAR_PLANE = 5000.f;
  constexpr float TAN_X = 16.f / 9.f / 2.f;
  constexpr float TAN_Y = 0.5f;
  constexpr float DEPTH_SCALE = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);  // depth = DEPTH_SCALE x (1 - NEAR_PLANE / view depth)
  constexpr float EYE_Y = 2.f;
  constexpr std::array<float, 4> EYE = {0.f, EYE_Y, 0.f, 1.f};
  constexpr std::array<float, 16> VIEW_PROJECTION = {1.f / TAN_X, 0, 0, 0, 0, 1.f / TAN_Y, 0, -EYE_Y / TAN_Y, 0, 0, DEPTH_SCALE, -NEAR_PLANE * DEPTH_SCALE, 0, 0, 1, 0};
  constexpr std::array<float, 16> FROM_EYE = {TAN_X, 0, 0, 0, 0, TAN_Y, 0, 0, 0, 0, 0, 1, 0, 0, -1.f / (DEPTH_SCALE * NEAR_PLANE), 1.f / FAR_PLANE};  // (ndc, depth - 1, 1) to a place / its depth
  constexpr std::array<float, 16> VIEW_TO_CLIP = {1.f / TAN_X, 0, 0, 0, 0, 1.f / TAN_Y, 0, 0, 0, 0, DEPTH_SCALE, 1, 0, 0, -NEAR_PLANE * DEPTH_SCALE, 0};  // row vectors, as those below
  constexpr std::array<float, 16> WORLD_TO_CLIP = {1.f / TAN_X, 0, 0, 0, 0, 1.f / TAN_Y, 0, 0, 0, 0, DEPTH_SCALE, 1, 0, -EYE_Y / TAN_Y, -NEAR_PLANE * DEPTH_SCALE, 0};
  const bridge_api::RayReconstruction reconstruction = {.world_to_view = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, -EYE_Y, 0, 1}, .view_to_clip = VIEW_TO_CLIP};
  std::vector<std::array<float, 4>> positions(size_t{WIDTH} * HEIGHT);
  std::vector<float> depths(positions.size());
  std::vector<float> late_depths(positions.size());
  for (UINT y = 0; y < HEIGHT; ++y) {
    const float up = (1.f - ((static_cast<float>(y) + 0.5f) / HEIGHT * 2.f)) * TAN_Y;
    if (up >= 0.f) continue;  // the sky
    const float away = -EYE_Y / up;
    for (UINT x = 0; x < WIDTH; ++x) {
      const float across = (((static_cast<float>(x) + 0.5f) / WIDTH * 2.f) - 1.f) * TAN_X * away;
      const size_t pixel = (size_t{y} * WIDTH) + x;
      positions[pixel] = {across, -EYE_Y, away, std::sqrt((across * across) + (EYE_Y * EYE_Y) + (away * away))};
      depths[pixel] = DEPTH_SCALE * (1.f - (NEAR_PLANE / away));
      late_depths[pixel] = DEPTH_SCALE * (1.f - (NEAR_PLANE / std::max(away * 0.5f, NEAR_PLANE)));  // a water 1 m over the floor
    }
  }
  const D3D11_TEXTURE2D_DESC places_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1}};
  const D3D11_SUBRESOURCE_DATA places_data = {.pSysMem = positions.data(), .SysMemPitch = WIDTH * sizeof(positions[0])};
  ComPtr<ID3D11Texture2D> places;
  Check(SUCCEEDED(game.device->CreateTexture2D(&places_desc, &places_data, places.GetAddressOf())), "the places");

  bridge_api::BeforeSharedWrites(context);
  const auto clear = [&](const bridge_api::Texture& texture, const std::array<float, 4>& value) {
    if (texture.uav) context->ClearUnorderedAccessViewFloat(texture.uav.Get(), value.data());
  };
  clear(bridge.color, {0.3f, 0.3f, 0.3f, 1.f});
  clear(bridge.diffuse_albedo, {0.5f, 0.4f, 0.3f, 1.f});
  clear(bridge.rr_diffuse_albedo, {0.5f, 0.4f, 0.3f, 1.f});
  clear(bridge.specular_albedo, {0.04f, 0.04f, 0.04f, 1.f});
  clear(bridge.specular_f0, {0.04f, 0.04f, 0.04f, 1.f});
  clear(bridge.normals, {0.f, 1.f, 0.f, 0.3f});
  clear(bridge.roughness, {0.3f, 0.f, 0.f, 0.f});
  clear(bridge.rt_light, {0.5f, 0.5f, 0.5f, 0.f});
  clear(bridge.rt_late_surface, {0.f, 1.f, 0.f, 1.f});
  clear(bridge.dlss_exposure_texture, {1.f, 0.f, 0.f, 0.f});
  context->UpdateSubresource(bridge.depth.texture.Get(), 0, nullptr, depths.data(), WIDTH * sizeof(depths[0]), 0);
  context->UpdateSubresource(bridge.rt_late_depth.texture.Get(), 0, nullptr, late_depths.data(), WIDTH * sizeof(late_depths[0]), 0);
  // The way to the sun, the eye, the sun's light.
  std::array<std::array<float, 4>, 16> sun = {{{0.549f, 0.768f, -0.329f, 1.f}, EYE, {3.f, 3.f, 2.5f, 1.f}}};
  context->UpdateSubresource(bridge.rt_sun.texture.Get(), 0, nullptr, sun.data(), sizeof(sun), 0);
  std::vector<std::array<float, 4>> corners;
  for (const auto& [side, first_z, last_z, y] : {std::array{500.f, -500.f, 500.f, 0.f}, {1.f, 5.f, 8.f, 1.5f}}) {
    for (const auto& [x, z] : {std::pair{-side, first_z}, {side, first_z}, {side, last_z}, {-side, first_z}, {side, last_z}, {-side, last_z}}) corners.push_back({x, y, z, 1.f});
  }
  const D3D11_BOX corner_box = {.right = static_cast<UINT>(corners.size()), .bottom = 1, .back = 1};
  context->UpdateSubresource(bridge.rt_vertices.texture.Get(), 0, &corner_box, corners.data(), bridge_api::RT_TRANSFER_WIDTH * sizeof(corners[0]), 0);
  // The floor is terrain: another part's triangle over 200 m is garbage to the helper (rt_scene_data.hlsli MAX_PART).
  const std::array<bridge_api::RtCapture, 2> captures = {{{.key = 11, .first_vertex = 0, .vertex_count = 6, .flags = bridge_api::RT_DYNAMIC | bridge_api::RT_TERRAIN},
                                                          {.key = 12, .first_vertex = 6, .vertex_count = 6, .flags = bridge_api::RT_DYNAMIC}}};
  const std::array<bridge_api::RtLight, 1> torches = {{{.place = {0.f, 1.f, 4.f}, .reach = 10.f, .colour = {4.f, 3.f, 2.f}, .kind = bridge_api::RT_LIGHT_REAL}}};
  const std::array<std::array<float, 4>, 1> lights = {{{0.f, 1.f, 4.f, 10.f}}};
  const std::array<std::array<float, 4>, 1> light_colours = {{{4.f, 3.f, 2.f, 4.f}}};
  const std::array<uint8_t, 1> light_kinds = {bridge_api::RT_LIGHT_REAL};

  // The shared motion stays the zeros it was made with. Of a camera that stands still: written before each trace.
  bridge_api::before_trace = [](ID3D11DeviceContext*) {
    return static_cast<std::invoke_result_t<bridge_api::BeforeTrace, ID3D11DeviceContext*>>(bridge_api::RT_SCENE_TRACE_MOTION | bridge_api::RT_SCENE_MOTION_DEPTH);
  };

  // The layer's messages so far without the known ones, each once: the log's, then the other devices'.
  constexpr std::string_view LOGGED = "[TW ray tracing] D3D12: ";
  const auto messages = [&] {
    std::vector<std::string> found;
    const std::string log = ReadHelperLog();
    for (size_t at = log.find(LOGGED); at != std::string::npos; at = log.find(LOGGED, at + 1)) found.push_back(log.substr(at, log.find_first_of("\r\n", at) - at));
    for (const std::string& line : debug_output.Of(helper_id)) found.push_back("the debugger's output: " + line.substr(0, line.find_first_of("\r\n")));
    std::erase_if(found, [](const std::string& line) { return std::ranges::any_of(KNOWN, [&](const Known& known) { return line.find(known.number) != std::string::npos; }); });
    std::ranges::sort(found);
    const auto [last, end] = std::ranges::unique(found);
    found.erase(last, end);
    return found;
  };
  // A bad view can take the device along: nothing more is asked for then, no pass reads it. A warning lets the row go on.
  const auto broken = [&] { return std::ranges::any_of(messages(), [](const std::string& line) { return line.find("WARNING") == std::string::npos; }); };

  DXGI_ADAPTER_DESC1 adapter_desc = {};
  adapter->GetDesc1(&adapter_desc);
  D3DKMT_OPENADAPTERFROMLUID kernel_adapter = {.AdapterLuid = adapter_desc.AdapterLuid};
  Check(D3DKMTOpenAdapterFromLuid(&kernel_adapter) >= 0, "the adapter opened for the memory counter");
  uint64_t video_most = 0;
  std::array<bool, bridge_api::REQUEST_KINDS> answered = {};
  bool stopped = false;
  const auto ask = [&](bridge_api::RequestKind kind, const auto& request) {
    if (stopped) return;
    const bool ran = request();
    Reached([] { return bridge_api::PollOpening(); }, bridge.process);
    game.QueueTail();
    Check(game.TailReached(), "the game's GPU gets past the helper's work");
    answered[kind] = answered[kind] || ran;
    D3DKMT_QUERYVIDEOMEMORYINFO video = {.hProcess = bridge.process, .hAdapter = kernel_adapter.hAdapter, .MemorySegmentGroup = D3DKMT_MEMORY_SEGMENT_GROUP_LOCAL};
    if (D3DKMTQueryVideoMemoryInfo(&video) >= 0) video_most = std::max(video_most, video.CurrentUsage);
    stopped = bridge.failed || bridge.process == nullptr || WaitForSingleObject(bridge.process, 0) == WAIT_OBJECT_0 || broken();
  };

  // What the helper says ran of the passes that a trace does or leaves by itself.
  const uint32_t torch_flags = bridge_api::RT_DI_LIGHTS | row.torch_flags;
  const uint32_t wanted = bridge_api::RT_DI_OK_LIGHTS | bridge_api::RT_DI_OK_VOLUME | ((row.torch_flags & bridge_api::RT_DI_SUN) != 0 ? bridge_api::RT_DI_OK_SUN : 0u);
  uint32_t ran = 0;
  const auto all_ran = [&] {
    return std::ranges::all_of(answered, std::identity{}) && (ran & wanted) == wanted && bridge.shared->rt_volume_frame != 0 && bridge.shared->rt_volume_sun_frame != 0;
  };
  // Four frames more once each ran: the places' three textures in turn, and the passes that read last frame's.
  constexpr uint32_t MORE_FRAMES = 4;
  constexpr ULONGLONG ROW_LIMIT = 360000;  // a cold shader cache's pipelines
  const ULONGLONG started = GetTickCount64();
  uint32_t frame = 0;
  for (uint32_t more = 0; more < MORE_FRAMES && !stopped && GetTickCount64() - started < ROW_LIMIT; more += (all_ran() ? 1 : 0)) {
    ++frame;
    for (MSG message; PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE);) DispatchMessageW(&message);
    const auto take_places = [&](bool water) {
      bridge_api::BeforeSharedWrites(context);
      bridge_api::TakePlaces(frame, water, water);
      context->CopyResource(bridge.rt_positions.texture.Get(), places.Get());
    };
    if (!answered[bridge_api::ASK_RENDER_SIZES]) {
      ask(bridge_api::ASK_RENDER_SIZES, [&] { return bridge_api::AskRenderSizes(context, (1u << bridge_api::RENDER_SIZES_DLSS) | (1u << bridge_api::RENDER_SIZES_RR)); });
    }
    take_places(false);
    ask(bridge_api::TRACE_SCENE, [&] {
      return bridge_api::TraceScene(context, {.flags = bridge_api::RT_SUN_SHADOWS | bridge_api::RT_AMBIENT_OCCLUSION | bridge_api::RT_LOCAL_LIGHTS | bridge_api::RT_FOG_SHADOWS
                                                       | bridge_api::RT_FOG_LIGHTS | bridge_api::RT_LEAF_LIGHT | bridge_api::RT_COLOURED_SHADOWS | bridge_api::RT_DETAILS
                                                       | (row.reconstruction ? bridge_api::RT_RECONSTRUCTED : bridge_api::RT_NRD),
                                              .sun_softness = 0.27f,
                                              .frame = frame,
                                              .width = WIDTH,
                                              .height = HEIGHT,
                                              .captures = captures,
                                              .lights = lights,
                                              .light_colours = light_colours,
                                              .light_kinds = light_kinds,
                                              .view_projection = VIEW_PROJECTION,
                                              .eye = EYE,
                                              .scene_flags = bridge_api::RT_SCENE_LIGHT_BITS | bridge_api::RT_SCENE_AO_GUIDES,
                                              .di_flags = torch_flags | bridge_api::RT_DI_LIGHT_VOLUME_SMOKE | bridge_api::RT_DI_LIGHT_VOLUME | bridge_api::RT_DI_LIGHT_VOLUME_SUN,
                                              .all_lights = torches,
                                              .volume_quality = bridge_api::RT_VOLUME_LOW,  // as the set's cells (everything.hpp)
                                              .air_lights = torches});
    });
    ask(bridge_api::TRACE_DI, [&] { return bridge_api::TraceDi(context, {.frame = frame, .width = WIDTH, .height = HEIGHT, .di_flags = torch_flags}); });
    ran |= bridge.shared->rt_di_ok;
    ask(bridge_api::TRACE_BOUNCE, [&] {
      return bridge_api::TraceBounce(context, {.frame = frame,
                                               .width = WIDTH,
                                               .height = HEIGHT,
                                               .bounce_width = WIDTH / 2,
                                               .bounce_height = HEIGHT / 2,
                                               .scale = 2,
                                               .view_projection = VIEW_PROJECTION,
                                               .eye = EYE,
                                               .path_flags = bridge_api::RT_PATH_TRACING | bridge_api::RT_PATH_AMBIENT | bridge_api::RT_PATH_SHARC | bridge_api::RT_PATH_REUSE
                                                             | (row.reconstruction ? bridge_api::RT_PATH_RECONSTRUCTED : bridge_api::RT_PATH_NRD),
                                               .guides = true,
                                               .environment_size = bridge_api::RT_ENVIRONMENT_SIZE / 2,
                                               .environment_count = 1});
    });
    take_places(true);
    ask(bridge_api::TRACE_REFLECTIONS, [&] {
      return bridge_api::TraceReflections(context, {.frame = frame,
                                                    .width = WIDTH,
                                                    .height = HEIGHT,
                                                    .flags = bridge_api::RT_REFLECTIONS | bridge_api::RT_SPECULAR_OCCLUSION | bridge_api::RT_PATH_SHARC | bridge_api::RT_REFLECTIONS_FOG
                                                             | bridge_api::RT_REFLECTIONS_WATER_POSITIONS
                                                             | (row.reconstruction ? bridge_api::RT_REFLECTIONS_RAW : bridge_api::RT_PATH_NRD),
                                                    .reflection_flags = bridge_api::RT_REFLECTION_WHOLE | bridge_api::RT_REFLECTION_MATERIAL | bridge_api::RT_REFLECTION_WATER_LOBE,
                                                    .view_projection = VIEW_PROJECTION,
                                                    .eye = EYE,
                                                    .guides = true,
                                                    .environment_size = bridge_api::RT_ENVIRONMENT_SIZE / 2,
                                                    .environment_count = 1});
    });
    for (uint32_t layer = 0; layer < bridge_api::RT_LATE_LAYERS; ++layer) {
      ask(bridge_api::TRACE_LATE,
          [&] { return bridge_api::TraceLate(context, {.frame = frame, .size = {WIDTH, HEIGHT}, .inverse_view_projection = FROM_EYE, .layer = layer}); });
    }
    ask(bridge_api::EVALUATE, [&] {
      return bridge_api::Evaluate(context, WIDTH, HEIGHT, 0.f, 0.f, frame == 1, 0, (row.reconstruction ? &reconstruction : nullptr), &VIEW_TO_CLIP,
                                  {.extra_written = asked.rr_extra, .fsr_sharpness = 0.5f, .exposure_texture = true, .fsr_masks_written = true});
    });
    bridge_api::BeforeSharedWrites(context);
    constexpr std::array<float, 4> GREY = {0.3f, 0.3f, 0.3f, 1.f};
    context->ClearRenderTargetView(bridge.fg_hudless_rtv.Get(), GREY.data());
    context->ClearRenderTargetView(bridge.fg_frame_rtv.Get(), GREY.data());
    ask(bridge_api::PRESENT_FRAME, [&] {
      return bridge_api::PresentFrame(context, {.window = window,
                                                .multiplier = 2,
                                                .hud_recomposition = true,
                                                .hudless = true,
                                                .inputs = true,
                                                .frame_index = frame,
                                                .width = WIDTH,
                                                .height = HEIGHT,
                                                .reset = frame == 1,
                                                .view_to_clip = VIEW_TO_CLIP,
                                                .view_projection = WORLD_TO_CLIP,
                                                .previous_view_projection = WORLD_TO_CLIP,
                                                .camera = {0, EYE_Y, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1},
                                                .near_plane = NEAR_PLANE,
                                                .far_plane = FAR_PLANE,
                                                .motion = true,
                                                .haze = true});
    });
  }

  std::string unanswered;
  for (size_t kind = 0; kind < answered.size(); ++kind) unanswered += (answered[kind] ? "" : std::format(" {},", KIND_NAMES[kind]));
  const uint32_t torch_smoke = bridge.shared->rt_volume_frame;
  const uint32_t sun_smoke = bridge.shared->rt_volume_sun_frame;
  const std::string rays = bridge.shared->rt_status;
  const std::string generation = bridge.shared->fg_status;
  // Windows' own copy of the layer, beside the one in the helper's folder: the other devices'.
  std::array<HMODULE, 1024> modules = {};
  DWORD module_bytes = 0;
  size_t layers = 0;
  if (EnumProcessModules(bridge.process, modules.data(), sizeof(modules), &module_bytes)) {
    for (const HMODULE module : std::span(modules).first(std::min<size_t>(module_bytes / sizeof(HMODULE), modules.size()))) {
      std::array<wchar_t, MAX_PATH> name = {};
      GetModuleBaseNameW(bridge.process, module, name.data(), static_cast<DWORD>(name.size()));
      layers += (_wcsicmp(name.data(), L"d3d12SDKLayers.dll") == 0 ? 1 : 0);
    }
  }
  PROCESS_MEMORY_COUNTERS memory = {.cb = sizeof(memory)};
  GetProcessMemoryInfo(bridge.process, &memory, sizeof(memory));
  const uint64_t helper_private = memory.PeakPagefileUsage;
  GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof(memory));
  std::printf("MEMORY %s: the helper's video memory at most %llu MB, private %llu MB, this program's private %llu MB\n", row.name, video_most >> 20, helper_private >> 20,
              static_cast<uint64_t>(memory.PeakPagefileUsage) >> 20);
  bridge_api::Shutdown();

  // First: a bad view brings most of the lines below it.
  const std::vector<std::string> told = messages();
  for (const std::string& line : std::span(told).first(std::min<size_t>(told.size(), 40))) std::printf("  %s\n", line.c_str());
  bar(told.empty(), std::format("the debug layer is silent ({} messages; {} frames, {} s)", told.size(), frame, (GetTickCount64() - started) / 1000));
  const std::string log = ReadHelperLog();
  bar(log.find(std::format("Started (game {};", GetCurrentProcessId())) != std::string::npos, "the log is this run's own helper's");
  const auto heard = debug_output.Of(helper_id);
  const bool notice_logged = log.find(std::string(LOGGED) + "WARNING #989:") != std::string::npos;
  const bool notice_heard = std::ranges::any_of(heard, [](const std::string& line) { return line.find("#989:") != std::string::npos; });
  bar(notice_logged && notice_heard, std::format("the layer speaks: its one notice in the log {}, in the debugger's output {}", notice_logged, notice_heard));
  bar(layers == 2, std::format("the layer on the rays' device and on Windows' own: {} of 2 copies loaded", layers));
  bar(unanswered.empty(), "each kind of request answered; never:" + unanswered);
  bar((ran & wanted) == wanted && torch_smoke != 0 && sun_smoke != 0,
      std::format("the torches' memory, the fog march and the smoke's light ran (rt_di_ok {} of {}, the smoke's torches in frame {}, its sun in {})", ran & wanted, wanted, torch_smoke, sun_smoke));
  std::string refusals;
  for (size_t start = 0; start < log.size();) {
    const size_t end = std::min(log.find('\n', start), log.size());
    const std::string_view line = std::string_view(log).substr(start, end - start);
    start = end + 1;
    const auto has = [&](std::string_view text) { return line.find(text) != std::string_view::npos; };
    constexpr auto WORDS = std::to_array<std::string_view>({"no D3D12 device", "did not start", "unavailable", "Ray Reconstruction needs", "could not", "no memory", "No memory", "refused",
                                                            "removed", "Fault ", "Stopped", "stays off", "stays out", "failed"});
    // Streamline's own lines: its errors alone.
    if (has("[streamline]") ? has("[error]") : std::ranges::any_of(WORDS, has)) {
      refusals += std::format("\n  {}", line);
    }
  }
  bar(refusals.empty(), "no failed, refused or lost part in the helper's log" + refusals);
  if (failures != 0) {
    std::printf("  rays: %s\n  frame generation: %s\n  the add-on's last warnings:\n", rays.c_str(), generation.c_str());
    for (const std::string& line : last_lines) {
      if (!line.empty()) std::printf("    %s\n", line.c_str());
    }
  }
  CheckClosed();
  DestroyWindow(window);
  return (failures == 0) ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (argc > 2 && std::strcmp(argv[1], "child") == 0) return Child(ROWS.at(std::strtoul(argv[2], nullptr, 10)));
  // A desktop never shown: a row's program, its window, the helper and the helper's window live and end there.
  wchar_t desktop_name[] = L"renodx_tw_whole_set";
  const HDESK desktop = CreateDesktopW(desktop_name, nullptr, nullptr, 0, GENERIC_ALL, nullptr);
  // Ended from outside, this program takes its row along.
  const HANDLE job = CreateJobObjectW(nullptr, nullptr);
  JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits = {};
  limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
  Check(desktop != nullptr && job != nullptr && SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits)), "the desktop and the job");
  SetEnvironmentVariableW(L"RENODX_TW_D3D12_DEBUG", L"1");
  // The add-on's own test switches change what a set has.
  SetEnvironmentVariableW(L"RENODX_TW_RECORD", nullptr);
  SetEnvironmentVariableW(L"RENODX_TW_DI_NO_SURFACE", nullptr);
  std::wstring path(MAX_PATH, L'\0');
  path.resize(GetModuleFileNameW(nullptr, path.data(), MAX_PATH));
  size_t red = 0;
  const size_t rows = (argc > 1 && std::strcmp(argv[1], "first") == 0) ? 1 : ROWS.size();
  for (size_t row = 0; row < rows; ++row) {
    std::wstring command = std::format(L"\"{}\" child {}", path, row);
    STARTUPINFOW startup = {.cb = sizeof(startup), .lpDesktop = desktop_name, .dwFlags = STARTF_USESTDHANDLES, .hStdInput = GetStdHandle(STD_INPUT_HANDLE),
                            .hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE), .hStdError = GetStdHandle(STD_ERROR_HANDLE)};
    PROCESS_INFORMATION child = {};
    Check(CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr, nullptr, &startup, &child), "the row's program started");
    Check(AssignProcessToJobObject(job, child.hProcess) && ResumeThread(child.hThread) != MAXDWORD, "the row's program in the job");
    constexpr DWORD CHILD_LIMIT = 480000;
    if (WaitForSingleObject(child.hProcess, CHILD_LIMIT) != WAIT_OBJECT_0) {
      std::printf("FAIL %s: still runs after %lu s: ended\n", ROWS[row].name, CHILD_LIMIT / 1000);
      TerminateProcess(child.hProcess, 1);
      WaitForSingleObject(child.hProcess, END_LIMIT);
    }
    DWORD code = 1;
    GetExitCodeProcess(child.hProcess, &code);
    red += (code == 0 ? 0 : 1);
    std::printf("%s %s: exit %lu\n", (code == 0 ? "PASS" : "FAIL"), ROWS[row].name, code);
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
  }
  CloseHandle(job);
  CloseDesktop(desktop);
  std::printf("WHOLE SET: %zu of %zu rows green: %s\n", rows - red, rows, (red == 0 ? "PASS" : "FAIL"));
  return (red == 0) ? 0 : 1;
}
