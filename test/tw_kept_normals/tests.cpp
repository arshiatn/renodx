// The drawn triangles' normals of the frame before (rt_d3d12.hpp kept_geo_normals_, the shaders' t31) against the real helper on the
// GPU, bit for bit. No game, no ReShade: tw_helper_lifetime's host sends frames whose places and normals (Shared::rt_geo_normal) are
// each frame's own, and the helper (a build with RENODX_TW_RECORDER_BUILD) writes its state down as the next trace finds it
// (state.bin). There every slice that says it holds normals must hold those of the very frame whose places stand beside them, the
// slice the next torches read those of the last frame that kept its places, and the next trace may only take them for its history
// where that was the frame before (ambient_frame).
// Cases: torches alone; paths alone, after the torches and as the first ones in new textures (the paths make the kept normals then); both; reflections first, with
// the water's places and other normals written before them; the reflections' water places over a kept slice (it holds none then); a
// smaller view in the same textures; a skipped frame, and the frame right after the gap; a frame whose torch request never came; new
// textures at another size, and the first trace after them (nothing held).
// The paths' reuse (rt_d3d12.hpp last_faces_fit), the condition worked out from the state: no history in the first frame of new textures, one from the second on,
// at another size the same; none after the frame that first asks for reuse where the trace had kept its places before the normals' texture stood.
// Planted faults, on the same bytes: the torches alone read from the paths' slice; both read from the slice of the frame before the last; the paths' history without
// asking whether the slice holds normals.
// The shaders' own choice of the slice is tw_rt_di's part 35.
// kept_normals.exe, in the helper's folder
#define main LifetimeMain
#include "test/tw_helper_lifetime/tests.cpp"
#undef main

#include <filesystem>
#include <fstream>
#include <map>
#include <optional>

#include "src/games/twattila/dlaa_helper/rt_recording.h"

namespace {

namespace recording = twattila::dlaa_helper::recording;

constexpr const char* RECORDINGS = "kept_normals_state";
constexpr uint32_t NOTHING = 0;     // a slice that must say it holds no normals
constexpr uint32_t ANY = UINT32_MAX;  // a slice no request of the case reads
constexpr uint32_t WATER = 1000;    // a step's tag + this: what was written before its reflections
constexpr double TAN_X = 0.8;
constexpr double TAN_Y = 0.45;

struct Size {
  UINT width = 0;
  UINT height = 0;
  bool operator==(const Size&) const = default;
};
constexpr Size SMALL_SET = {1280, 720};
constexpr Size OTHER_SET = {1600, 900};
constexpr Size SMALL_VIEW = {960, 540};

enum Request : uint32_t { SKIPPED, TORCHES = 1, PATHS = 2, REFLECTIONS = 4, WATER_KEPT = 8, NO_TORCH_REQUEST = 16, IN_SMALL_VIEW = 32, IN_OTHER_SET = 64, TRACE = 128,
                          RAW_AMBIENT = 256, NO_REUSE = 512 };

// The steps, each a frame (0: a frame without a request), and the tags (a step's number from 1) after them of the slice the next torches read,
// the paths' newest and the one before it.
struct Case {
  const char* name;
  std::vector<uint32_t> steps;
  uint32_t torches = ANY;
  uint32_t newest = ANY;
  uint32_t before = ANY;
  bool history = true;  // the next trace takes the torches' slice as its last frame's
  std::optional<bool> reuse = std::nullopt;  // the next frame's paths take the kept paths (none: not asked)
};

// The camera looks straight down from its own height each frame, so no two frames share a place.
double HeightOf(uint32_t tag) { return 6.0 + (0.013 * (tag % WATER)) - (tag >= WATER ? 2.0 : 0.0); }
std::array<float, 4> PlaceOf(uint32_t tag, const Size& view, UINT x, UINT y) {
  const double height = HeightOf(tag);
  const double right = (((x + 0.5) / view.width * 2.0) - 1.0) * TAN_X * height;
  const double up = (1.0 - ((y + 0.5) / view.height * 2.0)) * TAN_Y * height;
  return {static_cast<float>(right), static_cast<float>(-height), static_cast<float>(up), static_cast<float>(std::sqrt((right * right) + (height * height) + (up * up)))};
}
uint32_t NormalOf(uint32_t tag, UINT x, UINT y) {
  uint32_t bits = (x * 0x9E3779B1u) ^ (y * 0x85EBCA77u) ^ (tag * 0xC2B2AE3Du);
  bits = (bits ^ (bits >> 15)) * 0x2C1B3C6Du;
  return bits ^ (bits >> 12);
}

// What the test asks of a state.bin.
struct State {
  std::map<std::string, std::vector<uint8_t>> chunks;
  [[nodiscard]] uint32_t Field(const char* name) const {
    const auto found = chunks.find(name);
    Check(found != chunks.end() && found->second.size() == sizeof(uint32_t), name);
    uint32_t value = 0;
    std::memcpy(&value, found->second.data(), sizeof(value));
    return value;
  }
  // The texel's bytes (none: no such texture).
  [[nodiscard]] const uint8_t* Texel(const char* name, uint32_t slice, UINT x, UINT y, uint32_t bytes) const {
    const auto found = chunks.find(name);
    if (found == chunks.end()) return nullptr;
    recording::TextureHeader header;
    std::memcpy(&header, found->second.data(), sizeof(header));
    const size_t at = sizeof(header) + (((size_t{slice} * header.height) + y) * header.row_bytes) + (size_t{x} * bytes);
    return (slice < header.slices && header.row_bytes == header.width * bytes && at + bytes <= found->second.size()) ? found->second.data() + at : nullptr;
  }
};

State ReadState(const std::filesystem::path& path) {
  constexpr std::array<std::string_view, 10> WANTED = {"kept_geo_normals",         "kept_positions",        "ambient_positions", "geo_normals_held", "copied_slice",
                                                       "previous_positions_slice", "trace_positions_slice", "ambient_frame",     "reuse_frame",      "paths_copied_frame"};
  State state;
  std::ifstream file(path, std::ios::binary);
  recording::FileHeader header;
  Check(static_cast<bool>(file.read(reinterpret_cast<char*>(&header), sizeof(header))) && header.magic == recording::MAGIC, "a state.bin");
  for (recording::ChunkHeader chunk; file.read(reinterpret_cast<char*>(&chunk), sizeof(chunk)) && chunk.kind != recording::CHUNK_END;) {
    std::string name(chunk.name_bytes, '\0');
    file.read(name.data(), static_cast<std::streamsize>(name.size()));
    if (std::ranges::find(WANTED, name) == WANTED.end()) {
      file.seekg(static_cast<std::streamoff>(chunk.bytes), std::ios::cur);
      continue;
    }
    std::vector<uint8_t>& bytes = state.chunks[name];
    bytes.resize(chunk.bytes);
    file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }
  Check(file.good(), "state.bin whole");
  return state;
}

}  // namespace

int main() {
  using namespace bridge_api;
  std::setvbuf(stdout, nullptr, _IONBF, 0);  // a failed check ends the process
  auto& bridge = bridge_api::bridge;
  std::error_code ignored;
  std::filesystem::remove_all(RECORDINGS, ignored);
  std::filesystem::remove("renodx_record_now", ignored);
  SetEnvironmentVariableA("RENODX_TW_RECORD", RECORDINGS);

  Game game;
  Check(SUCCEEDED(D3D11CreateDevice(TestAdapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, game.device.GetAddressOf(),
                                    nullptr, game.context.GetAddressOf()))
            && SUCCEEDED(game.device.As(&game.device5)) && SUCCEEDED(game.context.As(&game.context4))
            && SUCCEEDED(game.device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(&game.tail))),
        "the game's D3D11 device on the GPU");

  const auto fill = [&](ID3D11Texture2D* texture, const void* data, UINT row_bytes) { game.context->UpdateSubresource(texture, 0, nullptr, data, row_bytes, 0); };
  Size set = {};
  // The set at that size, new textures filled with what stays: the sun, the ground, no light and no surface of the torches'.
  const auto prepare = [&](const Size& size) {
    const bool made = Prepare(game.device.Get(), size.width, size.height, false, true, DXGI_FORMAT_UNKNOWN, true, UPSCALER_DLSS, FG_BACKEND_DLSS, 0u, false,
                              {.torch_di = true, .geo_normal = true});
    if (!made || set == size) return made;
    set = size;
    Check(bridge.rt_geo_normal.texture != nullptr && bridge.rt_light_surface.texture != nullptr && bridge.rt_light_tile_row != 0, "the set with the drawn normals and the torches");
    std::array<std::array<float, 4>, 16> sun = {};
    sun[0] = {0.5f, 0.8124f, -0.3f, 1.f};
    sun[1] = {0.f, 0.f, 0.f, 1.f};
    fill(bridge.rt_sun.texture.Get(), sun.data(), sizeof(sun));
    constexpr float FAR_OUT = 500.f;
    const std::array<std::array<float, 4>, 6> corners = {{{-FAR_OUT, 0.f, -FAR_OUT, 1.f}, {FAR_OUT, 0.f, -FAR_OUT, 1.f}, {FAR_OUT, 0.f, FAR_OUT, 1.f},
                                                          {-FAR_OUT, 0.f, -FAR_OUT, 1.f}, {FAR_OUT, 0.f, FAR_OUT, 1.f}, {-FAR_OUT, 0.f, FAR_OUT, 1.f}}};
    const D3D11_BOX box = {.right = static_cast<UINT>(corners.size()), .bottom = 1, .back = 1};
    game.context->UpdateSubresource(bridge.rt_vertices.texture.Get(), 0, &box, corners.data(), RT_TRANSFER_WIDTH * 16, 0);
    const std::vector<uint8_t> zeros(size_t{size.width} * size.height * 16);
    fill(bridge.rt_light.texture.Get(), zeros.data(), size.width * 4);
    fill(bridge.rt_light_surface.texture.Get(), zeros.data(), size.width * 16);
    return true;
  };
  // A tag's places and normals; beyond the view zeros, which nothing may keep for a pixel of it.
  const auto write = [&](uint32_t tag, const Size& view) {
    std::vector<std::array<float, 4>> places(size_t{set.width} * set.height);
    std::vector<uint32_t> normals(places.size());
    for (UINT y = 0; y < view.height; ++y) {
      for (UINT x = 0; x < view.width; ++x) {
        const size_t pixel = (size_t{y} * set.width) + x;
        places[pixel] = PlaceOf(tag, view, x, y);
        normals[pixel] = NormalOf(tag, x, y);
      }
    }
    fill(bridge.rt_positions.texture.Get(), places.data(), set.width * sizeof(places[0]));
    fill(bridge.rt_geo_normal.texture.Get(), normals.data(), set.width * sizeof(normals[0]));
  };

  constexpr float NEAR_PLANE = 0.1f;
  const std::array<RtCapture, 1> captures = {{{.key = 11, .first_vertex = 0, .vertex_count = 6, .flags = RT_DYNAMIC}}};
  const std::array<std::array<float, 4>, 2> lights = {{{1.f, 2.f, 1.f, 9.f}, {-2.f, 1.f, 0.f, 9.f}}};
  const std::array<std::array<float, 4>, 2> light_colours = {{{8.f, 5.f, 3.f, 1.f}, {4.f, 4.f, 6.f, 1.f}}};
  uint32_t frame = 0;
  bool torches_ran = false;
  // One frame of the game's: its places and normals, then its requests in the game's order. False: one of them was not answered.
  const auto play = [&](uint32_t tag, uint32_t step) {
    const Size size = ((step & IN_OTHER_SET) != 0) ? OTHER_SET : SMALL_SET;
    if (!prepare(size)) return false;
    ++frame;
    if (step == SKIPPED) return true;
    const Size view = ((step & IN_SMALL_VIEW) != 0) ? SMALL_VIEW : size;
    write(tag, view);
    const auto height = static_cast<float>(HeightOf(tag));
    const std::array<float, 4> eye = {0.f, height, 0.f, 1.f};
    const std::array<float, 16> view_projection = {static_cast<float>(1.0 / TAN_X), 0.f, 0.f, 0.f, 0.f, 0.f, static_cast<float>(1.0 / TAN_Y), 0.f,
                                                   0.f, -1.f, 0.f, height - NEAR_PLANE, 0.f, -1.f, 0.f, height};
    const bool torches = (step & TORCHES) != 0;
    const uint32_t di_flags = torches ? RT_DI_LIGHTS : 0u;
    TraceRequest trace = {.flags = RT_SUN_SHADOWS | RT_DETAILS | (torches ? RT_LOCAL_LIGHTS : 0u) | (((step & RAW_AMBIENT) != 0) ? RT_AMBIENT_OCCLUSION : 0u), .frame = frame, .width = view.width, .height = view.height,
                          .captures = captures, .view_projection = view_projection, .eye = eye, .di_flags = di_flags};
    if (torches) {
      trace.lights = lights;
      trace.light_colours = light_colours;
    }
    bool answered = TraceScene(game.context.Get(), trace);
    if (torches && (step & NO_TORCH_REQUEST) == 0) {
      answered = TraceDi(game.context.Get(), {.frame = frame, .width = view.width, .height = view.height, .di_flags = di_flags}) && answered;
      torches_ran = (std::atomic_ref(bridge.shared->rt_di_ok).load() & RT_DI_OK_LIGHTS) != 0;
    }
    if ((step & PATHS) != 0) {
      answered = TraceBounce(game.context.Get(), {.frame = frame, .width = view.width, .height = view.height, .bounce_width = view.width / 2, .bounce_height = view.height / 2,
                                                  .scale = 2, .rays = 1, .range = 50.f, .view_projection = view_projection, .eye = eye,
                                                  .path_flags = RT_PATH_TRACING | (((step & NO_REUSE) != 0) ? 0u : RT_PATH_REUSE)})
                 && answered;
    }
    if ((step & REFLECTIONS) != 0) {
      write(tag + WATER, view);
      answered = TraceReflections(game.context.Get(), {.frame = frame, .width = view.width, .height = view.height,
                                                       .flags = RT_REFLECTIONS | (((step & WATER_KEPT) != 0) ? (RT_REFLECTIONS_OWN | RT_REFLECTIONS_WATER_POSITIONS) : 0u),
                                                       .view_projection = view_projection, .eye = eye})
                 && answered;
    }
    game.QueueTail();
    Check(game.TailReached(), "the game's GPU gets past the frame");
    return answered;
  };

  Check(Reached([&] {
          return prepare(SMALL_SET) && std::atomic_ref(bridge.shared->ready).load(std::memory_order_acquire) != 0 && bridge.shared->ready != READY_WARMING;
        }),
        "the set published, the helper ready");
  Check(Reached([&] { return play(1, TRACE | TORCHES | PATHS | REFLECTIONS) && torches_ran; }), "the torches, the paths and the reflections run");
  for (uint32_t warm = 0; warm < 20; ++warm) Check(play(1 + warm, TRACE | TORCHES | PATHS | REFLECTIONS), "a frame of everything");

  constexpr uint32_t T = TRACE | TORCHES;
  constexpr uint32_t P = TRACE | PATHS;
  constexpr uint32_t W = T | P | REFLECTIONS | WATER_KEPT;
  constexpr uint32_t A = P | RAW_AMBIENT;  // the trace keeps its places itself
  const std::vector<Case> cases = {
      {.name = "torches alone", .steps = {T, T, T, T, T}, .torches = 5, .newest = NOTHING, .before = NOTHING},
      {.name = "paths alone", .steps = {T, T, T, P, P, P, P}, .torches = 3, .newest = 7, .before = 6, .history = false, .reuse = true},
      {.name = "both", .steps = {T | P, T | P, T | P, T | P, T | P}, .torches = 5, .newest = 5, .before = 4},
      {.name = "reflections first", .steps = {T | P, T | P, T | P, T | P, T | REFLECTIONS}, .torches = 5, .newest = 5 + WATER, .before = 4},
      {.name = "water's places kept", .steps = {W, W, W, W}, .torches = 4, .newest = 4, .before = NOTHING},
      {.name = "a smaller view", .steps = {T, T, T, T | IN_SMALL_VIEW, T | IN_SMALL_VIEW}, .torches = 5},
      {.name = "after a skipped frame", .steps = {T, T, T, SKIPPED, T, T}, .torches = 6},
      {.name = "right after a skipped frame", .steps = {T, T, T, SKIPPED}, .torches = 3, .history = false},
      {.name = "a torch request that never came", .steps = {T, T, T, T | NO_TORCH_REQUEST}, .torches = 3, .history = false},
      {.name = "new textures", .steps = {T, T, T, T | IN_OTHER_SET, T | IN_OTHER_SET, T | IN_OTHER_SET}, .torches = 6},
      {.name = "the first trace of new textures", .steps = {T, T, T}, .torches = NOTHING, .newest = NOTHING, .before = NOTHING, .history = false, .reuse = false},
      {.name = "paths alone in new textures", .steps = {P, P}, .newest = 2, .before = 1, .history = false, .reuse = true},
      {.name = "paths alone in new textures, resized", .steps = {P | IN_OTHER_SET, P | IN_OTHER_SET}, .newest = 2, .before = 1, .history = false, .reuse = true},
      {.name = "the first paths of new textures", .steps = {P}, .newest = 1, .history = false, .reuse = true},
      {.name = "reuse begins beside a kept trace", .steps = {A | NO_REUSE, A | NO_REUSE, A | NO_REUSE, A}, .newest = NOTHING, .before = NOTHING, .history = false, .reuse = false},
      {.name = "reuse beside a kept trace", .steps = {A | NO_REUSE, A | NO_REUSE, A | NO_REUSE, A, A}, .newest = 5, .before = NOTHING, .reuse = true},
  };
  uint32_t failed = 0;
  for (const Case& run : cases) {
    const bool new_textures = run.torches == NOTHING;
    frame += 700;  // past HISTORY_FRAMES: every history is given back, so nothing of the case before stands in for this one's
    uint32_t tag = 0;
    for (const uint32_t step : run.steps) {
      ++tag;
      const bool first_of_set = ((step & IN_OTHER_SET) != 0 ? OTHER_SET : SMALL_SET) != set;
      Check(first_of_set ? Reached([&] { return play(tag, step); }) : play(tag, step), "a frame answered");
    }
    // The state as the next trace finds it.
    const uint32_t last_step = run.steps.back() == SKIPPED ? T : run.steps.back();
    const uint32_t next_step = (new_textures ? T | IN_OTHER_SET : (last_step & ~(REFLECTIONS | WATER_KEPT | NO_TORCH_REQUEST)));
    const uint32_t at = frame + 1;
    if (new_textures) {
      Check(Reached([&] { return prepare(OTHER_SET); }), "the other textures");
    }
    std::ofstream("renodx_record_now") << at << " 1\n";
    Check(play(tag + 1, next_step) && play(tag + 2, next_step), "the recorded frame and the one that ends the recording");
    const std::filesystem::path folder = std::filesystem::path(RECORDINGS) / std::format("frame_{}", at);
    Check(Reached([&] { return std::filesystem::exists(folder / "complete.txt", ignored); }), "the state written down at the case's own frame");
    const State state = ReadState(folder / "state.bin");
    std::filesystem::remove_all(folder, ignored);

    const uint32_t held = state.Field("geo_normals_held");
    const uint32_t newest = state.Field("copied_slice");
    const uint32_t before = state.Field("previous_positions_slice");
    const uint32_t traced = state.Field("trace_positions_slice");
    const uint32_t torches = (traced < 2) ? traced : 2u;
    const Size view = ((run.steps.back() & IN_SMALL_VIEW) != 0) ? SMALL_VIEW : ((run.steps.back() & IN_OTHER_SET) != 0) ? OTHER_SET : SMALL_SET;
    // How many of the view's pixels hold that tag's normals, and its places, in a slice.
    const auto right = [&](uint32_t slice, uint32_t of_tag) {
      std::array<size_t, 2> same = {};
      for (UINT y = 0; y < view.height; ++y) {
        for (UINT x = 0; x < view.width; ++x) {
          const uint32_t normal = NormalOf(of_tag, x, y);
          const std::array<float, 4> place = PlaceOf(of_tag, view, x, y);
          const uint8_t* const kept_normal = state.Texel("kept_geo_normals", slice, x, y, sizeof(normal));
          const uint8_t* const kept_place = (slice == 2) ? state.Texel("ambient_positions", 0, x, y, sizeof(place)) : state.Texel("kept_positions", slice, x, y, sizeof(place));
          same[0] += static_cast<size_t>(kept_normal != nullptr && std::memcmp(kept_normal, &normal, sizeof(normal)) == 0);
          same[1] += static_cast<size_t>(kept_place != nullptr && std::memcmp(kept_place, place.data(), sizeof(place)) == 0);
        }
      }
      return same;
    };
    const size_t pixels = size_t{view.width} * view.height;
    bool good = true;
    std::printf("%s: held %u, torches read slice %u, the paths' newest %u, before it %u\n", run.name, held, torches, newest, before);
    for (const auto& [name, slice, expected] : {std::tuple{"torches", torches, run.torches}, {"newest", newest, run.newest}, {"before", before, run.before}}) {
      if (expected == ANY) continue;
      const bool holds = ((held >> slice) & 1u) != 0;
      if (expected == NOTHING) {
        good = good && !holds;
        std::printf("  %s: %s\n", name, holds ? "says it holds normals: WRONG" : "holds none");
        continue;
      }
      const std::array<size_t, 2> same = right(slice, expected);
      good = good && holds && same[0] == pixels && same[1] == pixels;
      std::printf("  %s: %s, normals of step %u in %zu, its places in %zu of %zu\n", name, holds ? "held" : "NOT HELD", expected, same[0], same[1], pixels);
    }
    const bool history = state.Field("ambient_frame") + 1 == at && ((held >> torches) & 1u) != 0;
    good = good && history == run.history;
    std::printf("  the next trace %s them for its history\n", history ? "takes" : "does not take");
    if (run.reuse) {
      // rt_d3d12.hpp's condition for PATH_REUSE_HISTORY, by this state: the next request's last frame's slice is the newest here.
      const bool frames_fit = state.Field("reuse_frame") + 1 == at && state.Field("paths_copied_frame") + 1 == at;
      const bool reuse = frames_fit && ((held >> newest) & 1u) != 0;
      good = good && reuse == *run.reuse;
      std::printf("  the next frame's paths %s the kept ones\n", reuse ? "take" : "do not take");
      if (std::string_view(run.name) == "reuse begins beside a kept trace") {
        std::printf("  fault, the slice's normals not asked for: they %s them\n", frames_fit ? "take" : "do not take");
        good = good && frames_fit;
      }
    }
    // Planted faults: the reads that must not find the last frame's normals.
    if (std::string_view(run.name) == "torches alone" || std::string_view(run.name) == "both") {
      const uint32_t wrong_slice = (torches == 2) ? newest : before;
      const size_t same = right(wrong_slice, run.torches)[0];
      std::printf("  fault, slice %u read instead: %zu of %zu the last frame's\n", wrong_slice, same, pixels);
      good = good && same * 1000 < pixels;
    }
    std::printf("  %s\n", good ? "good" : "FAIL");
    failed += good ? 0u : 1u;
  }
  std::printf("  %s\n", TraceStatus().c_str());
  Shutdown();
  CheckClosed();
  std::filesystem::remove_all(RECORDINGS, ignored);
  std::printf("KEPT NORMALS: %s (%u of %zu cases failed)\n", failed == 0 ? "PASS" : "FAIL", failed, cases.size());
  return failed == 0 ? 0 : 1;
}
