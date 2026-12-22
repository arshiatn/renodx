/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// R-1678 T1: no torch is cut on the CPU. The light records of real battles (E-ID0's logs, rt_scene.hpp LightRecordLogHeader:
// position and reach of every record the light draws held) drawn again as instances through the add-on's own
// OnPointLightDraw (ring, twin draws, sort, AddLocalLights) and Trace (the pick), on the graphics card.
//   limits   the frame's list holds what a full ring holds.
//   logs     every logged frame: the list = the frame's different lights (reach > 0), each once with its colour; 0 missing.
//   twice    the largest frame drawn twice, as the game does with its two stencil variants: the twin left out, then one bit
//            apart (every record of both read): 0 missing.
//   two      the largest frames of two battles in one frame (more different lights than 16,384): 0 missing.
//   log      the light log's own file (version 3, RENODX_TW_LIGHT_ID_LOG and its marker): each record's place, reach and colour as
//            the game's instance holds them, both draws of the frame.
//   log view its cameras, written, read back, equal: every frame its own trace's camera (none where it was not traced) and cut,
//            every draw its viewport, target and the camera it is drawn with, another view's draw told apart.
//   full     40,000 different lights: the ring's room and no more, in the list to the last.
//   screen   no rays: the screen-space torch shadows' copy of the largest frame drawn twice holds every record, and is as
//            large as the rays' ring.
//   pick     the camera beside the light farthest east: Trace's 128 are the best 128 of all the frame's lights.
// `time` prints instead what a frame costs on the largest logged frame: the reading draw (new places, a still camera) and
// Trace's pick (Trace with the lights less Trace with one).
// MUST FAIL (run.ps1 -Limits): MAX_LOCAL_LIGHTS 8,192: `logs`, 1,384 missing in the largest frame of night1's window 1;
// POINT_LIGHT_BYTES 512 KB: `two`; 512 KB for the screen-space copy alone: `screen`; a draw's
// count not limited by the room left in the ring: `full`, or `device` when the copy past the end loses the device; the camera of
// the frame that reads the ring in place of the one that filled it: `log view`.
// tests.exe check|time <renodx_light_records_*.bin> ...   exit 0 when every row passes
#include <windows.h>
#include <d3d11_4.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "src/games/twattila/rt_scene.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace core = twattila::rt_scene;
namespace action = renodx::utils::command_action;

extern "C" __declspec(dllexport) const char* const NAME = "Light records test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
extern "C" __declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t* size) {
  *size = 0;
  return false;
}
extern "C" __declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}

namespace {

using Light = std::array<float, 4>;  // position, reach

struct Instance {
  std::array<float, 4> colour;
  Light light;
};
static_assert(sizeof(Instance) == 32);
using Draws = std::vector<std::vector<Instance>>;

struct Log {
  std::string name;
  std::vector<Draws> frames;
  size_t largest = 0;  // the frame with the most different lights
  // Of each of `frames`, as written (before version 3 without the cameras).
  std::vector<core::internal::LightRecordFrame> headers;
  std::vector<std::vector<core::internal::LightRecordCopy>> copies;
};

// The logs of 12-18 (version 1) hold no colours: one made from the light, so a light with another's colour shows.
Instance InstanceOf(const Light& light) {
  return {.colour = {1.f + std::abs(light[0]), 1.f + std::abs(light[2]), light[3], 0.f}, .light = light};
}

std::set<Light> DifferentLights(const Draws& draws) {
  std::set<Light> lights;
  for (const auto& draw : draws) {
    for (const Instance& instance : draw) {
      if (instance.light[3] > 0.f) lights.insert(instance.light);
    }
  }
  return lights;
}

bool ReadLog(const std::filesystem::path& path, Log* log) {
  std::ifstream file(path, std::ios::binary);
  const std::vector<char> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  size_t at = 0;
  const auto take = [&](void* out, size_t size) {
    if (bytes.size() - at < size) return false;
    std::memcpy(out, bytes.data() + at, size);
    at += size;
    return true;
  };
  core::internal::LightRecordLogHeader header;
  if (!take(&header, sizeof(header)) || header.magic != core::internal::LIGHT_RECORD_LOG_MAGIC
      || header.record_bytes != (header.version == 1 ? sizeof(Light) : size_t{core::internal::LIGHT_RECORD_BYTES}) || header.version > 3) {
    return false;
  }
  const bool cameras = header.version > 2;
  log->name = path.parent_path().filename().string() + " window " + std::to_string(header.window);
  size_t most = 0;
  for (uint32_t index = 0; index < header.frames; ++index) {
    core::internal::LightRecordFrame frame;
    if (!take(&frame, (cameras ? sizeof(frame) : offsetof(core::internal::LightRecordFrame, view_projection)))) return false;
    Draws draws;
    std::vector<core::internal::LightRecordCopy> copies;
    for (uint32_t copy = 0; copy < frame.copies; ++copy) {
      core::internal::LightRecordCopy copied;
      if (!take(&copied, (cameras ? sizeof(copied) : offsetof(core::internal::LightRecordCopy, viewport)))) return false;
      copies.push_back(copied);
      auto& draw = draws.emplace_back();
      for (uint32_t record = 0; record < copied.count; ++record) {
        Light light;
        if (!take(light.data(), sizeof(light))) return false;
        Instance instance = InstanceOf(light);
        if (header.version > 1 && !take(instance.colour.data(), sizeof(instance.colour))) return false;
        draw.push_back(instance);
      }
    }
    if (draws.empty()) continue;
    if (const size_t different = DifferentLights(draws).size(); different > most) {
      most = different;
      log->largest = log->frames.size();
    }
    log->frames.push_back(std::move(draws));
    log->headers.push_back(frame);
    log->copies.push_back(std::move(copies));
  }
  return at == bytes.size() && !log->frames.empty();
}

double Median(std::vector<double> values) {
  std::ranges::sort(values);
  return values[values.size() / 2];
}

}  // namespace

int main(int argc, char** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  if (argc < 3) {
    std::printf("usage: tests.exe check|time <renodx_light_records_*.bin> ...\n");
    return 2;
  }
  const auto setup_failed = [](const char* what) {
    std::printf("FAIL setup: %s\n", what);
    return 1;
  };
  std::vector<Log> logs(argc - 2);
  for (size_t index = 0; index < logs.size(); ++index) {
    if (!ReadLog(argv[index + 2], &logs[index])) return setup_failed(argv[index + 2]);
  }

  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> immediate;
  if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &immediate))) {
    return setup_failed("no hardware device");
  }
  mock::Device game_device;
  mock::CommandList cmd_list;
  cmd_list.owner = &game_device;
  cmd_list.native = immediate;
  constexpr char LIGHT_VS[] = "struct In { float3 mesh : POSITION0; float4 colour : POSITION1; float4 light : POSITION2; };"
                              "float4 main(In input) : SV_Position { return float4(input.mesh, 1) + input.colour + input.light; }";
  constexpr std::array<D3D11_INPUT_ELEMENT_DESC, 3> ELEMENTS = {{
      {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
      {"POSITION", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
      {"POSITION", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
  }};
  ComPtr<ID3DBlob> light_vs;
  ComPtr<ID3D11InputLayout> input_layout;
  if (FAILED(D3DCompile(LIGHT_VS, sizeof(LIGHT_VS) - 1, nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &light_vs, nullptr))
      || FAILED(device->CreateInputLayout(ELEMENTS.data(), static_cast<UINT>(ELEMENTS.size()), light_vs->GetBufferPointer(),
                                          light_vs->GetBufferSize(), &input_layout))) {
    return setup_failed("the light draws' input layout");
  }
  core::internal::point_light_layouts[reinterpret_cast<uintptr_t>(input_layout.Get())] = {{.semantic_index = 1, .slot = 1, .offset = 0},
                                                                                          {.semantic_index = 2, .slot = 1, .offset = 16}};
  immediate->IASetInputLayout(input_layout.Get());

  // Trace up to its request, which stops at once (no helper): the pick alone, as tw_native_context part 6.
  namespace rt_bridge = twattila::dlaa_bridge;
  auto& runtime = core::internal::runtime;
  core::internal::active.store(true);
  rt_bridge::bridge.ray_tracing = true;
  rt_bridge::bridge.failed = true;
  rt_bridge::bridge.width = 64;
  rt_bridge::bridge.height = 32;
  core::internal::host = {.render_size = [] { return std::array<UINT, 2>{64, 32}; }};
  const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = 96, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_BUFFER_DESC lights_desc = {.ByteWidth = ((rt_bridge::RT_ALL_LIGHTS * 2) + 1) * 16, .Usage = D3D11_USAGE_DEFAULT,
                                         .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  if (FAILED(device->CreateBuffer(&constants_desc, nullptr, runtime.objects.constants.GetAddressOf()))
      || FAILED(device->CreateBuffer(&lights_desc, nullptr, runtime.objects.light_constants.GetAddressOf()))) {
    return setup_failed("the trace's constants");
  }
  runtime.world_vertices = core::internal::WORLD_BASE;
  runtime.settings.local_lights = true;
  runtime.settings.light_count = rt_bridge::RT_ALL_LIGHTS;
  runtime.frame = 900;

  const D3D11_QUERY_DESC event_desc = {.Query = D3D11_QUERY_EVENT};
  ComPtr<ID3D11Query> finished;
  if (FAILED(device->CreateQuery(&event_desc, &finished))) return setup_failed("an event query");
  action::CommandContext<action::DrawIndexedArguments> command = {
      .cmd_list = &cmd_list, .arguments = {.index_count = 792, .instance_count = 1}, .callback_data = &core::POINT_LIGHTS};
  // A frame: the lights of the frame three before read at its first light draw (one without instances, timed: `read_ms`), then
  // its own draws copied. Returns the lights it read.
  double read_ms = 0.;
  std::function<void(size_t)> before_draw;  // the frame's state for its draw of that index
  const auto frame_of = [&](const Draws& draws) {
    immediate->End(finished.Get());
    immediate->Flush();
    BOOL done = FALSE;
    HRESULT waited = S_FALSE;
    while (waited == S_FALSE) waited = immediate->GetData(finished.Get(), &done, sizeof(done), 0);
    if (waited != S_OK) {
      // A lost device never finishes: no row after this one could mean anything.
      std::printf("FAIL device: the wait for the GPU ended with 0x%08lX, removed reason 0x%08lX\n", static_cast<unsigned long>(waited),
                  static_cast<unsigned long>(device->GetDeviceRemovedReason()));
      std::_Exit(1);
    }
    ++runtime.frame;
    runtime.lights_drawn.clear();
    core::internal::light_frame.store((runtime.frame << 1) | 1u);
    command.arguments.instance_count = 0;
    const auto start = std::chrono::steady_clock::now();
    core::OnPointLightDraw(command);
    read_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    for (size_t draw_index = 0; draw_index < draws.size(); ++draw_index) {
      const auto& draw = draws[draw_index];
      if (draw.empty()) continue;
      const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(draw.size() * sizeof(Instance)), .Usage = D3D11_USAGE_DEFAULT,
                                      .BindFlags = D3D11_BIND_VERTEX_BUFFER};
      const D3D11_SUBRESOURCE_DATA data = {.pSysMem = draw.data()};
      ComPtr<ID3D11Buffer> buffer;
      if (FAILED(device->CreateBuffer(&desc, &data, &buffer))) std::printf("FAIL setup: an instance buffer\n");
      constexpr UINT STRIDE = sizeof(Instance);
      constexpr UINT OFFSET = 0;
      immediate->IASetVertexBuffers(1, 1, buffer.GetAddressOf(), &STRIDE, &OFFSET);
      command.arguments.instance_count = static_cast<UINT>(draw.size());
      if (before_draw) before_draw(draw_index);
      core::OnPointLightDraw(command);
    }
    return runtime.lights_drawn;
  };
  // One frame alone, read back; every record read whatever the frame before left (no retry frames).
  const auto alone = [&](const Draws& draws) {
    core::internal::point_light_readback.full_reads = 0;
    frame_of(draws);
    frame_of({});
    frame_of({});
    return frame_of({});
  };

  int failed = 0;
  const auto row = [&](bool pass, const std::string& text) {
    std::printf("%s %s\n", (pass ? "PASS" : "FAIL"), text.c_str());
    failed += (pass ? 0 : 1);
  };
  struct Difference {
    size_t missing = 0;
    size_t wrong = 0;  // not of the frame, twice, or with another colour
  };
  const auto difference = [](const std::vector<core::LocalLight>& read, std::set<Light> lights) {
    Difference result;
    for (const core::LocalLight& light : read) {
      const Instance expected = InstanceOf(light.light);
      if (lights.erase(light.light) == 0 || expected.colour != light.colour) ++result.wrong;
    }
    result.missing = lights.size();
    return result;
  };
  const Log* night = &logs[0];
  const Log* other = &logs[0];
  for (const Log& log : logs) {
    if (DifferentLights(log.frames[log.largest]).size() > DifferentLights(night->frames[night->largest]).size()) night = &log;
    if (log.name.substr(0, log.name.find(' ')) != logs[0].name.substr(0, logs[0].name.find(' '))) other = &log;
  }
  const Draws& largest = night->frames[night->largest];
  constexpr size_t RING_LIGHTS = core::internal::POINT_LIGHT_BYTES / sizeof(Instance);

  // Trace's pick from `lights` with the camera at `place`.
  const auto trace = [&](const std::vector<core::LocalLight>& lights, const std::array<float, 3>& place) {
    ++runtime.frame;
    runtime.lights_last = lights;
    core::Camera camera;
    camera.position = place;
    const auto start = std::chrono::steady_clock::now();
    core::Trace(immediate.Get(), nullptr, camera);
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
  };

  if (std::string_view(argv[1]) == "time") {
    // The camera moves: two frames with other lights in turn; it stands still: one frame again and again.
    Draws moved = largest;
    for (Instance& instance : moved[0]) instance = InstanceOf({instance.light[0] + 0.25f, instance.light[1], instance.light[2], instance.light[3]});
    std::vector<double> moving_ms;
    std::vector<double> still_ms;
    std::vector<double> trace_ms;
    std::vector<double> one_ms;
    std::vector<core::LocalLight> lights;
    constexpr int RUNS = 300;
    for (int run = 0; run < RUNS; ++run) {
      lights = frame_of((run % 2) != 0 ? moved : largest);
      if (run >= 10) moving_ms.push_back(read_ms);
    }
    for (int run = 0; run < RUNS; ++run) {
      lights = frame_of(largest);
      if (run >= 10) still_ms.push_back(read_ms);
    }
    for (int run = 0; run < RUNS; ++run) {
      const Light& at = lights[(static_cast<size_t>(run) * 31) % lights.size()].light;
      const double all = trace(lights, {at[0], at[1], at[2]});
      const double one = trace({lights[0]}, {at[0], at[1], at[2]});
      if (run < 10) continue;
      trace_ms.push_back(all);
      one_ms.push_back(one);
    }
    std::printf("TIME %zu lights read, %zu kept: read + sort %.4f ms moving, %.4f ms still; pick %.4f ms (medians of %d; MAX_LOCAL_LIGHTS %zu, "
                "POINT_LIGHT_BYTES %u)\n",
                largest[0].size(), lights.size(), Median(moving_ms), Median(still_ms), Median(trace_ms) - Median(one_ms), RUNS - 10,
                core::internal::MAX_LOCAL_LIGHTS, core::internal::POINT_LIGHT_BYTES);
    return 0;
  }

  row(core::internal::MAX_LOCAL_LIGHTS >= RING_LIGHTS,
      "limits: a ring of " + std::to_string(RING_LIGHTS) + " records, a list of " + std::to_string(core::internal::MAX_LOCAL_LIGHTS));

  for (const Log& log : logs) {
    size_t frames_missing = 0;
    size_t wrong = 0;
    Difference at_largest;
    for (size_t shown = 0; shown < log.frames.size() + 3; ++shown) {
      const auto read = frame_of(shown < log.frames.size() ? log.frames[shown] : Draws{});
      if (shown < 3) continue;
      const Difference found = difference(read, DifferentLights(log.frames[shown - 3]));
      frames_missing += (found.missing != 0 ? 1 : 0);
      wrong += found.wrong;
      if (shown - 3 == log.largest) at_largest = found;
    }
    row(frames_missing == 0 && wrong == 0,
        "logs: " + log.name + ", " + std::to_string(log.frames.size()) + " frames, the largest "
            + std::to_string(DifferentLights(log.frames[log.largest]).size()) + " lights: " + std::to_string(at_largest.missing) + " missing there, "
            + std::to_string(frames_missing) + " frames with missing lights, " + std::to_string(wrong) + " wrong");
  }

  const auto drawn_as = [&](const char* name, const Draws& draws, size_t records) {
    const auto lights = DifferentLights(draws);
    const Difference found = difference(alone(draws), lights);
    const size_t read = core::internal::point_light_readback.keys.size();
    row(found.missing == 0 && found.wrong == 0 && read == records,
        std::string(name) + ": " + std::to_string(lights.size()) + " lights, " + std::to_string(read) + " of " + std::to_string(records)
            + " records sorted: " + std::to_string(found.missing) + " missing, " + std::to_string(found.wrong) + " wrong");
  };
  drawn_as("twice, the same bytes", {largest[0], largest[0]}, largest[0].size());
  {
    // One bit apart in the colour's fourth channel, which no light uses.
    std::vector<Instance> apart = largest[0];
    apart[0].colour[3] = std::bit_cast<float>(1u);
    Draws draws = {largest[0], apart};
    const Difference found = difference(alone(draws), DifferentLights(draws));
    const size_t read = core::internal::point_light_readback.keys.size();
    // The light with the odd bit may be the one kept: its colour then differs by that denormal alone.
    row(found.missing == 0 && found.wrong <= 1 && read == largest[0].size() * 2,
        "twice, a bit apart: " + std::to_string(read) + " of " + std::to_string(largest[0].size() * 2) + " records sorted: "
            + std::to_string(found.missing) + " missing");
  }
  if (const Draws& second = other->frames[other->largest]; other != &logs[0]) {
    drawn_as("two battles in one frame", {largest[0], second[0]}, largest[0].size() + second[0].size());
  } else {
    row(false, "two battles in one frame: only one battle's logs given");
  }
  {
    // The log's window over that frame drawn with a second, smaller draw: the marker, its lead, then the logged frames.
    std::wstring exe(MAX_PATH, L'\0');
    exe.resize(GetModuleFileNameW(nullptr, exe.data(), MAX_PATH));
    const std::filesystem::path folder = std::filesystem::path(exe).parent_path();
    std::error_code ignored;
    std::filesystem::remove(folder / "renodx_light_records_1.bin", ignored);
    std::ofstream(folder / core::internal::LIGHT_ID_MARKER) << "1150";
    const Draws draws = {largest[0], std::vector(largest[0].begin(), largest[0].begin() + 5)};
    // Every frame another camera, every second one not traced, every third a cut; the second draw another view's.
    const auto camera_of = [](uint64_t frame, float kind) {
      std::array<float, 16> rows;
      for (size_t element = 0; element < rows.size(); ++element) rows[element] = kind + static_cast<float>((frame * 16) + element);
      return rows;
    };
    constexpr float TRACED = 0.25f;
    constexpr float DRAWN = 0.5f;
    constexpr std::array<UINT, 2> MAIN_SIZE = {64, 32};
    constexpr std::array<UINT, 2> OTHER_SIZE = {24, 16};
    const D3D11_BUFFER_DESC camera_desc = {.ByteWidth = 576, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    std::array<ComPtr<ID3D11Buffer>, 2> camera_buffers;
    std::array<ComPtr<ID3D11RenderTargetView>, 2> targets;
    for (size_t view = 0; view < targets.size(); ++view) {
      const auto& size = (view == 0 ? MAIN_SIZE : OTHER_SIZE);
      const D3D11_TEXTURE2D_DESC target_desc = {.Width = size[0], .Height = size[1], .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
                                                .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET};
      ComPtr<ID3D11Texture2D> target;
      if (FAILED(device->CreateBuffer(&camera_desc, nullptr, &camera_buffers[view])) || FAILED(device->CreateTexture2D(&target_desc, nullptr, &target))
          || FAILED(device->CreateRenderTargetView(target.Get(), nullptr, &targets[view]))) {
        return setup_failed("the log's views");
      }
    }
    auto& uploads = twattila::anti_aliasing::internal::runtime.uploads;
    uploads.push_back({.buffer = camera_buffers[0].Get()});
    const auto host = std::exchange(core::internal::host, core::TW_HOST);
    core::internal::host.render_size = host.render_size;
    twattila::frame_history::render_width.store(MAIN_SIZE[0]);
    twattila::frame_history::render_height.store(MAIN_SIZE[1]);
    before_draw = [&](size_t view) {
      if (runtime.frame % 2 == 0) {
        runtime.traced_frame = runtime.frame;
        runtime.traced_view_projection = camera_of(runtime.frame, TRACED);
      }
      twattila::camera_cut::frame_cut.store(runtime.frame % 3 == 0);
      uploads.back().camera.view_projection = camera_of(runtime.frame, DRAWN);
      uploads.back().camera.valid = true;
      const auto& size = (view == 0 ? MAIN_SIZE : OTHER_SIZE);
      const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(size[0]), .Height = static_cast<float>(size[1]), .MaxDepth = 1.f};
      immediate->RSSetViewports(1, &viewport);
      immediate->OMSetRenderTargets(1, targets[view].GetAddressOf(), nullptr);
      immediate->PSSetConstantBuffers(0, 1, camera_buffers[view].GetAddressOf());
    };
    const uint32_t frames = core::internal::LIGHT_ID_MARKER_FRAMES + core::internal::LIGHT_ID_LEAD_FRAMES + core::internal::light_id_frames + 4;
    for (uint32_t frame = 0; frame < frames; ++frame) frame_of(draws);
    before_draw = nullptr;
    core::internal::host = host;
    uploads.pop_back();
    twattila::camera_cut::frame_cut.store(false);
    twattila::frame_history::render_width.store(0);
    twattila::frame_history::render_height.store(0);
    immediate->OMSetRenderTargets(0, nullptr, nullptr);
    Log log;
    const bool read = core::internal::light_id_frames != 0 && ReadLog(folder / "renodx_light_records_1.bin", &log);
    size_t whole = 0;
    for (const Draws& logged : log.frames) {
      const auto same = [](const Instance& a, const Instance& b) { return a.light == b.light && a.colour == b.colour; };
      whole += (std::ranges::equal(logged, draws, [&](const auto& a, const auto& b) { return std::ranges::equal(a, b, same); }) ? 1 : 0);
    }
    row(read && log.frames.size() == core::internal::light_id_frames && whole == log.frames.size(),
        "log: " + std::to_string(whole) + " of " + std::to_string(core::internal::light_id_frames) + " logged frames hold every record's place, reach and colour");
    size_t cameras = 0;
    size_t cuts = 0;
    size_t views = 0;
    size_t untraced = 0;
    for (size_t index = 0; index < log.frames.size(); ++index) {
      const auto& header = log.headers[index];
      const bool traced = header.fill_frame % 2 == 0;
      untraced += (traced ? 0 : 1);
      cameras += (header.fill_frame + 3 == header.read_frame
                          && header.view_projection == (traced ? camera_of(header.fill_frame, TRACED) : std::array<float, 16>{})
                      ? 1
                      : 0);
      cuts += (header.cut == (header.fill_frame % 3 == 0 ? 1u : 0u) ? 1 : 0);
      bool same = log.copies[index].size() == draws.size();
      for (size_t view = 0; same && view < draws.size(); ++view) {
        const auto& copy = log.copies[index][view];
        const auto& size = (view == 0 ? MAIN_SIZE : OTHER_SIZE);
        same = copy.count == draws[view].size() && copy.stride == sizeof(Instance) && copy.position == 16
               && copy.viewport == std::array<float, 4>{0.f, 0.f, static_cast<float>(size[0]), static_cast<float>(size[1])} && copy.target == size
               && ((copy.flags & core::internal::LIGHT_COPY_OTHER_VIEW) != 0) == (view != 0)
               && copy.view_projection == (view == 0 ? camera_of(header.fill_frame, DRAWN) : std::array<float, 16>{});
      }
      views += (same ? 1 : 0);
    }
    const size_t logged = core::internal::light_id_frames;
    row(read && logged >= 3 && cameras == logged && cuts == logged && views == logged && untraced != 0 && untraced != logged,
        "log view: of " + std::to_string(logged) + " logged frames (" + std::to_string(untraced) + " not traced) " + std::to_string(cameras)
            + " hold their own trace's camera, " + std::to_string(cuts) + " their cut, " + std::to_string(views) + " both draws' views and the first's camera");
  }
  {
    std::vector<Instance> many;
    for (uint32_t index = 0; index < 40000; ++index) {
      many.push_back(InstanceOf({static_cast<float>(index % 200), 5.f, static_cast<float>(index / 200), 8.f}));
    }
    const Draws draws = {std::vector(many.begin(), many.begin() + 30000), std::vector(many.begin() + 30000, many.end())};
    many.resize(RING_LIGHTS);
    const Difference found = difference(alone(draws), DifferentLights({many}));
    row(found.missing == 0 && found.wrong == 0, "full: 40000 lights drawn, the first " + std::to_string(RING_LIGHTS) + " kept: "
                                                    + std::to_string(found.missing) + " missing, " + std::to_string(found.wrong) + " wrong");
  }
  {
    namespace shadows = twattila::screen_space_shadows::internal;
    auto& screen = shadows::runtime;
    screen.settings.enabled = true;
    screen.settings.lights = 32;
    screen.objects.device = device;
    // Any shader: the march never runs (no depth), the copy alone.
    if (FAILED(device->CreateComputeShader(__sss_lights.data(), __sss_lights.size(), nullptr, &screen.objects.bend_extended[0]))) {
      return setup_failed("the screen-space shadows' shader");
    }
    ++screen.frame;
    const uint64_t traced_frame = core::internal::light_frame.load();
    core::internal::light_frame.store(traced_frame & ~1ull);
    const auto& draw = largest[0];
    const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(draw.size() * sizeof(Instance)), .Usage = D3D11_USAGE_DEFAULT,
                                    .BindFlags = D3D11_BIND_VERTEX_BUFFER};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = draw.data()};
    ComPtr<ID3D11Buffer> buffer;
    if (FAILED(device->CreateBuffer(&desc, &data, &buffer))) return setup_failed("an instance buffer");
    constexpr UINT STRIDE = sizeof(Instance);
    constexpr UINT OFFSET = 0;
    immediate->IASetVertexBuffers(1, 1, buffer.GetAddressOf(), &STRIDE, &OFFSET);
    command.arguments.instance_count = static_cast<UINT>(draw.size());
    for (int drawn = 0; drawn < 2; ++drawn) core::OnPointLightDraw(command);
    core::internal::light_frame.store(traced_frame);
    const auto& copies = screen.objects.lights;
    if (!copies.instances[copies.current]) return setup_failed("the screen-space lights' buffers");
    D3D11_BUFFER_DESC copy_desc = {};
    copies.instances[copies.current]->GetDesc(&copy_desc);
    D3D11_BUFFER_DESC ring_desc = {};
    core::internal::point_light_readback.staging[0]->GetDesc(&ring_desc);
    row(copies.complete[copies.current] && copies.bytes[copies.current] == desc.ByteWidth * 2 && copy_desc.ByteWidth == ring_desc.ByteWidth,
        "screen: " + std::to_string(copies.bytes[copies.current] / STRIDE) + " of " + std::to_string(draw.size() * 2)
            + " records copied, a copy of " + std::to_string(copy_desc.ByteWidth) + " bytes beside a ring of " + std::to_string(ring_desc.ByteWidth));
  }
  {
    const auto lights = DifferentLights(largest);
    const Light east = *lights.rbegin();
    const std::array<float, 3> place = {east[0], east[1], east[2]};
    // Trace's score (rt_core.hpp): the colour's brightest channel x reach^2 / distance^2 (1 m at least).
    const auto score = [&](const Light& light) {
      const float x = light[0] - place[0];
      const float y = light[1] - place[1];
      const float z = light[2] - place[2];
      const auto colour = InstanceOf(light).colour;
      return std::max({colour[0], colour[1], colour[2]}) * light[3] * light[3] / std::max((x * x) + (y * y) + (z * z), 1.f);
    };
    std::vector<float> best;
    for (const Light& light : lights) best.push_back(score(light));
    std::ranges::sort(best, std::greater{});
    best.resize(rt_bridge::RT_ALL_LIGHTS);
    trace(alone(largest), place);
    std::vector<float> picked;
    for (const Light& light : runtime.lights) picked.push_back(score(light));
    size_t past_the_cut = 0;
    for (const Light& light : runtime.lights) past_the_cut += (std::distance(lights.begin(), lights.find(light)) >= 8192 ? 1 : 0);
    row(picked == best && std::ranges::find(runtime.lights, east) != runtime.lights.end(),
        "pick: the camera beside the light farthest east (x " + std::to_string(static_cast<int>(east[0])) + "): " + std::to_string(picked.size())
            + " picked, " + std::to_string(past_the_cut) + " of them past the first 8192 by x");
  }
  std::printf("%s: %d rows failed\n", (failed == 0 ? "PASS" : "FAIL"), failed);
  return failed == 0 ? 0 : 1;
}
