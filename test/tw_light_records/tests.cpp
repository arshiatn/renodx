/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// R-1678 T1: no torch is cut on the CPU. The light records of real battles (E-ID0's logs, rt_scene.hpp LightRecordLogHeader:
// position and reach of every record the light draws held) drawn again as instances through the add-on's own
// OnPointLightDraw (ring, twin draws, sort, AddLocalLights) and Trace (the pick), on the graphics card.
//   limits   the frame's list holds what a full ring holds.
//   logs     every logged frame: the list = the frame's different lights (reach > 0), each once with its colour, in the order of
//            their four numbers; 0 missing.
//   twice    the largest frame drawn twice, as the game does with its two stencil variants: the twin left out, then one bit
//            apart (every record of both read): 0 missing, of each pair the first draw's kept.
//   two      the largest frames of two battles in one frame (more different lights than 16,384): 0 missing.
//   log      the light log's own file (version 3, RENODX_TW_LIGHT_ID_LOG and its marker): each record's place, reach and colour as
//            the game's instance holds them, both draws of the frame.
//   log view its cameras, written, read back, equal: every frame its own trace's camera (none where it was not traced) and cut,
//            every draw its viewport, target and the camera it is drawn with, another view's draw told apart.
//   log unlit a frame that draws no light has its trace's camera and cut too.
//   full     40,000 different lights: the ring's room and no more, in the list to the last.
//   screen   no rays: the screen-space torch shadows' copy of the largest frame drawn twice holds every record, and is as
//            large as the rays' ring.
//   collected  no traced torches, the paths alone want them (R-2936, light_frame's lowest bit alone): the list = every torch drawn, once;
//            nothing bound at t42, t60 and b9; with the screen-space torch shadows on their copy and their bindings are those of a
//            frame that collects nothing.
//   cutscene a point-shadowed light's draw (R-2933), Rays Replace Point Light Shadows on: without traced torches, the screen-space
//            ones on, shader, map, samplers, t42 and b9 stay the game's; with them our shader over the game's map and samplers, the
//            game's shader back after the draw.
//   pick     the camera beside the light farthest east: Trace's 128 are the best 128 of all the frame's lights.
//   score    NVIDIA's (her Godot fork 49a825d, render_raytracing.cpp:5443-5530, :5258-5267), its answers written out: of two lights and a list
//            of one the second is taken when it is 2 % brighter than what makes both equal, the first when it is 2 % darker: by
//            channel, by distance down to 0.1 m, behind the camera; in a battle, on the campaign maps (0.1 and 0.04 units a metre)
//            and with a view matrix 100 times as long.
//   all      Torch and Fire Lights "All" (R-2536): the whole list through the turn before the trace, the trace and the light
//            draws: the last torch put out in view is gone with its frame's readback though nothing draws a light any more; one
//            behind the camera stays, till a cut; other views' torches stay out; the range row leaves it alone; the row off: empty.
// `time` prints instead what a frame costs on the largest logged frame: the reading draw (new places, a still camera) and
// Trace's pick (Trace with the lights less Trace with one).
// MUST FAIL (run.ps1 -Limits middle, runs): the light sort's middle counting pass left out, or its last loop (every run of one first number): `logs`.
// MUST FAIL (run.ps1 -Limits): MAX_LOCAL_LIGHTS 8,192: `logs`, 1,384 missing in the largest frame of night1's window 1;
// POINT_LIGHT_BYTES 512 KB: `two`; 512 KB for the screen-space copy alone: `screen`; a draw's
// count not limited by the room left in the ring: `full`, or `device` when the copy past the end loses the device. Of `all`: no turn
// before the trace; the cut not told; a torch of two views taken by its first record; the list kept with the row off.
// Of `collected`: the mask asked for where the torches are only read (the draw ends before the screen-space ones); of `cutscene`: the
// screen-space shadows for a family with a row of its own.
// Of `log`: the camera of the frame that reads the ring in place of the one that filled it: `log view`; none for a frame without a
// light draw: `log unlit`.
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
  std::vector<core::internal::LightRecordFrame> unlit;  // the frames without a light draw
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
    if (draws.empty()) {
      log->unlit.push_back(frame);
      continue;
    }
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
  rt_bridge::bridge.input_width = 64;
  rt_bridge::bridge.input_height = 32;
  core::internal::host = {.render_size = [] { return std::array<UINT, 2>{64, 32}; }};
  const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = 96, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_BUFFER_DESC lights_desc = {.ByteWidth = sizeof(core::internal::LightConstants), .Usage = D3D11_USAGE_DEFAULT,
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
  uint64_t light_bits = 3;                  // light_frame's: 2 the rays trace the torches, 1 their draws are read
  const auto finish = [&] {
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
  };
  const auto draw_lights = [&](const Draws& draws) {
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
  };
  const auto frame_of = [&](const Draws& draws) {
    finish();
    ++runtime.frame;
    runtime.lights_drawn.clear();
    core::internal::light_frame.store((runtime.frame << 2) | light_bits);
    command.arguments.instance_count = 0;
    const auto start = std::chrono::steady_clock::now();
    core::OnPointLightDraw(command);
    read_ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    draw_lights(draws);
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
    size_t wrong = 0;  // not of the frame, twice, or with another colour; one more: the list out of order
  };
  const auto difference = [](const std::vector<core::LocalLight>& read, std::set<Light> lights) {
    Difference result;
    for (const core::LocalLight& light : read) {
      const Instance expected = InstanceOf(light.light);
      if (lights.erase(light.light) == 0 || expected.colour != light.colour) ++result.wrong;
    }
    result.missing = lights.size();
    result.wrong += (std::ranges::is_sorted(read, {}, &core::LocalLight::light) ? 0 : 1);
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
    // One bit apart in the colour's fourth channel, which no light uses: in the second draw, so in no light kept.
    std::vector<Instance> apart = largest[0];
    for (Instance& instance : apart) instance.colour[3] = std::bit_cast<float>(1u);
    Draws draws = {largest[0], apart};
    const Difference found = difference(alone(draws), DifferentLights(draws));
    const size_t read = core::internal::point_light_readback.keys.size();
    row(found.missing == 0 && found.wrong == 0 && read == largest[0].size() * 2,
        "twice, a bit apart: " + std::to_string(read) + " of " + std::to_string(largest[0].size() * 2) + " records sorted: "
            + std::to_string(found.missing) + " missing, " + std::to_string(found.wrong) + " wrong");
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
      uploads.back().camera.view_projection = camera_of(runtime.frame, DRAWN);
      uploads.back().camera.valid = true;
      const auto& size = (view == 0 ? MAIN_SIZE : OTHER_SIZE);
      const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(size[0]), .Height = static_cast<float>(size[1]), .MaxDepth = 1.f};
      immediate->RSSetViewports(1, &viewport);
      immediate->OMSetRenderTargets(1, targets[view].GetAddressOf(), nullptr);
      immediate->PSSetConstantBuffers(0, 1, camera_buffers[view].GetAddressOf());
    };
    const uint32_t frames = core::internal::LIGHT_ID_MARKER_FRAMES + core::internal::LIGHT_ID_LEAD_FRAMES + core::internal::light_id_frames + 4;
    const auto unlit = [](uint64_t frame) { return frame % 4 == 2; };  // traced, without a light draw
    for (uint32_t frame = 0; frame < frames; ++frame) {
      // What stands before the frame's first draw: its cut (the ring's turn reads it), its trace's view.
      const uint64_t next = runtime.frame + 1;
      twattila::camera_cut::frame_cut.store(next % 3 == 0);
      if (unlit(next)) {
        runtime.traced_frame = next;
        runtime.traced_view_projection = camera_of(next, TRACED);
        runtime.light_history.NoteView(runtime.traced_view_projection, next);
      }
      frame_of(unlit(next) ? Draws{} : draws);
    }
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
    row(read && log.frames.size() + log.unlit.size() == core::internal::light_id_frames && whole == log.frames.size(),
        "log: " + std::to_string(whole) + " of " + std::to_string(log.frames.size()) + " logged frames with lights hold every record's place, reach and colour");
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
    const size_t logged = log.frames.size();
    row(read && logged >= 3 && cameras == logged && cuts == logged && views == logged && untraced != 0 && untraced != logged,
        "log view: of " + std::to_string(logged) + " logged frames (" + std::to_string(untraced) + " not traced) " + std::to_string(cameras)
            + " hold their own trace's camera, " + std::to_string(cuts) + " their cut, " + std::to_string(views) + " both draws' views and the first's camera");
    const auto unlit_right = std::ranges::count_if(log.unlit, [&](const auto& header) {
      return unlit(header.fill_frame) && header.view_projection == camera_of(header.fill_frame, TRACED) && header.cut == (header.fill_frame % 3 == 0 ? 1u : 0u);
    });
    row(read && !log.unlit.empty() && static_cast<size_t>(unlit_right) == log.unlit.size(),
        "log unlit: " + std::to_string(unlit_right) + " of " + std::to_string(log.unlit.size()) + " logged frames without a light draw hold their trace's camera and cut");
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
    core::internal::light_frame.store(traced_frame & ~3ull);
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

    // The screen-space lights' march over no depth at all: their bindings are what these rows look at.
    const D3D11_BUFFER_DESC camera_desc = {.ByteWidth = 576, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    if (FAILED(device->CreateBuffer(&camera_desc, nullptr, screen.objects.lights.camera.ReleaseAndGetAddressOf()))) return setup_failed("the march's camera");
    screen.objects.width = 64;
    screen.objects.height = 32;
    struct Bound {
      ComPtr<ID3D11ShaderResourceView> mask;
      ComPtr<ID3D11ShaderResourceView> table;
      ComPtr<ID3D11Buffer> constants;
      UINT copied = 0;
      bool operator==(const Bound&) const = default;
    };
    const auto bound_now = [&] {
      Bound bound = {.copied = copies.bytes[copies.current]};
      immediate->PSGetShaderResources(42, 1, &bound.mask);
      immediate->PSGetShaderResources(60, 1, &bound.table);
      immediate->PSGetConstantBuffers(9, 1, &bound.constants);
      return bound;
    };
    // A screen-space frame's one light draw as `bits` have it, its callback after the draw.
    const auto screen_frame = [&](uint64_t bits) {
      ++screen.frame;
      screen.computed_frame = screen.frame;
      ++runtime.frame;
      core::internal::light_frame.store((runtime.frame << 2) | bits);
      immediate->IASetVertexBuffers(1, 1, buffer.GetAddressOf(), &STRIDE, &OFFSET);
      command.arguments.instance_count = static_cast<UINT>(draw.size());
      const auto result = core::OnPointLightDraw(command);
      const Bound bound = bound_now();
      if (result.post_callback != nullptr) result.post_callback(command, result.post_data);
      return bound;
    };
    screen_frame(0);
    const Bound alone_bound = screen_frame(0);
    const Bound collected_bound = screen_frame(1);
    row(alone_bound.mask && alone_bound.constants && alone_bound.copied == desc.ByteWidth && collected_bound == alone_bound && bound_now() == Bound{.copied = desc.ByteWidth},
        std::string("collected, the screen-space ones on: ") + (alone_bound.mask ? "a mask" : "no mask") + " bound without the list, " + (collected_bound == alone_bound ? "the same" : "another state")
            + " with it, " + std::to_string(collected_bound.copied) + " of " + std::to_string(desc.ByteWidth) + " bytes copied");

    // A point-shadowed light's draw (gather 5.0: its map at t4, its samplers at s4 and s5), both of the add-on's hooks.
    constexpr size_t SHADOWED = 20;
    static_assert(core::POINT_SHADOW_LIGHT_SHADERS[SHADOWED] == 0x507F23D6);
    constexpr char LIGHT_PS[] = "float4 main() : SV_Target { return SHADE; }";
    std::array<ComPtr<ID3DBlob>, 2> pixel_codes;
    for (size_t index = 0; index < pixel_codes.size(); ++index) {
      const std::array<D3D_SHADER_MACRO, 2> shade = {{{"SHADE", (index == 0 ? "0" : "1")}, {}}};
      if (FAILED(D3DCompile(LIGHT_PS, sizeof(LIGHT_PS) - 1, nullptr, shade.data(), nullptr, "main", "ps_5_0", 0, 0, &pixel_codes[index], nullptr))) return setup_failed("a light's pixel shader");
    }
    const auto& ours_code = pixel_codes[1];
    core::internal::point_shadow_codes[SHADOWED] = {static_cast<const uint8_t*>(ours_code->GetBufferPointer()), ours_code->GetBufferSize()};
    static constexpr float ROW_ON = 1.f;
    core::internal::point_shadow_instances = {.enabled = &ROW_ON};
    struct GameState {
      ComPtr<ID3D11PixelShader> shader;
      ComPtr<ID3D11ShaderResourceView> map;
      std::array<ComPtr<ID3D11SamplerState>, 2> samplers;
      bool operator==(const GameState&) const = default;
    };
    const auto state_now = [&] {
      GameState state;
      immediate->PSGetShader(&state.shader, nullptr, nullptr);
      immediate->PSGetShaderResources(4, 1, &state.map);
      immediate->PSGetSamplers(4, 1, &state.samplers[0]);
      immediate->PSGetSamplers(5, 1, &state.samplers[1]);
      return state;
    };
    GameState game;
    const D3D11_TEXTURE2D_DESC map_desc = {.Width = 32, .Height = 32, .MipLevels = 1, .ArraySize = 6, .Format = DXGI_FORMAT_R32_FLOAT, .SampleDesc = {.Count = 1},
                                           .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_TEXTURE2D_DESC mask_desc = {.Width = 64, .Height = 32, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_UINT, .SampleDesc = {.Count = 1},
                                            .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    ComPtr<ID3D11Texture2D> map;
    ComPtr<ID3D11Texture2D> mask;
    ComPtr<ID3D11ShaderResourceView> traced_mask;
    D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                       .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL, .MaxLOD = D3D11_FLOAT32_MAX};
    D3D11_SAMPLER_DESC gather_desc = sampler_desc;
    gather_desc.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
    if (FAILED(device->CreateTexture2D(&map_desc, nullptr, &map)) || FAILED(device->CreateShaderResourceView(map.Get(), nullptr, &game.map))
        || FAILED(device->CreateTexture2D(&mask_desc, nullptr, &mask)) || FAILED(device->CreateShaderResourceView(mask.Get(), nullptr, &traced_mask))
        || FAILED(device->CreateSamplerState(&sampler_desc, &game.samplers[0])) || FAILED(device->CreateSamplerState(&gather_desc, &game.samplers[1]))
        || FAILED(device->CreatePixelShader(pixel_codes[0]->GetBufferPointer(), pixel_codes[0]->GetBufferSize(), nullptr, &game.shader))) {
      return setup_failed("the game's point shadow draw");
    }
    immediate->PSSetShader(game.shader.Get(), nullptr, 0);
    immediate->PSSetShaderResources(4, 1, game.map.GetAddressOf());
    immediate->PSSetSamplers(4, 1, game.samplers[0].GetAddressOf());
    immediate->PSSetSamplers(5, 1, game.samplers[1].GetAddressOf());
    action::CommandContext<action::DrawIndexedArguments> shadowed = {
        .cmd_list = &cmd_list, .arguments = {.index_count = 792, .instance_count = static_cast<UINT>(draw.size())}, .callback_data = &core::internal::point_shadow_instances};
    struct Drawn {
      GameState state;
      Bound bound;
      GameState after;
    };
    const auto shadowed_draw = [&](uint64_t bits) {
      ++screen.frame;
      screen.computed_frame = screen.frame;
      ++runtime.frame;
      runtime.traced_frame = runtime.frame;
      core::internal::light_frame.store((runtime.frame << 2) | bits);
      immediate->IASetVertexBuffers(1, 1, buffer.GetAddressOf(), &STRIDE, &OFFSET);
      shadowed.callback_data = &core::internal::point_shadow_instances;
      const auto first = core::OnPointLightDraw(shadowed);
      shadowed.callback_data = &core::POINT_SHADOW_LIGHT_SHADERS[SHADOWED];
      const auto second = core::OnPointShadowLightDraw(shadowed);
      Drawn drawn = {.state = state_now(), .bound = bound_now()};
      drawn.bound.copied = 0;
      if (first.post_callback != nullptr) first.post_callback(shadowed, first.post_data);
      if (second.finalize_callback != nullptr) second.finalize_callback(shadowed, second.post_data);
      drawn.after = state_now();
      return drawn;
    };
    size_t untouched = 0;
    for (const uint64_t bits : {0, 1}) {
      screen_frame(bits);  // a frame before with lights: the screen-space ones have a mask to bind
      const Drawn drawn = shadowed_draw(bits);
      untouched += (drawn.state == game && drawn.bound == Bound{} && drawn.after == game) ? 1 : 0;
    }
    row(untouched == 2, "cutscene, the rays off, the screen-space ones on: " + std::to_string(untouched) + " of 2 draws as the game bound them (its lights read or not)");
    rt_bridge::bridge.rt_light_mask.srv = traced_mask;
    const bool lights_traced = std::exchange(runtime.lights_traced, true);
    const Drawn drawn = shadowed_draw(3);
    GameState replaced = game;
    replaced.shader = drawn.state.shader;
    row(drawn.state.shader && drawn.state.shader != game.shader && drawn.state == replaced && drawn.bound.mask == traced_mask
            && drawn.bound.constants == runtime.objects.light_constants && drawn.after == game,
        std::string("cutscene, traced torches: ") + (drawn.state.shader != game.shader ? "our shader" : "the game's shader") + (drawn.state == replaced ? " over the game's map and samplers, " : " over another map or sampler, ")
            + (drawn.after == game ? "the game's state back after" : "another state after"));
    runtime.lights_traced = lights_traced;
    rt_bridge::bridge.rt_light_mask.srv.Reset();
    core::internal::point_shadow_instances = {};
    const ComPtr<ID3D11ShaderResourceView> no_map;
    immediate->PSSetShaderResources(4, 1, no_map.GetAddressOf());

    // Without the screen-space ones: read as with the rays, nothing bound.
    screen.settings.enabled = false;
    light_bits = 1;
    size_t bindings = 0;
    before_draw = nullptr;
    const auto lights = DifferentLights(largest);
    const Difference found = difference(alone(largest), lights);
    const Bound nothing = bound_now();
    bindings += (nothing.mask ? 1 : 0) + (nothing.table ? 1 : 0) + (nothing.constants ? 1 : 0);
    light_bits = 3;
    row(found.missing == 0 && found.wrong == 0 && bindings == 0, "collected: " + std::to_string(lights.size()) + " lights, " + std::to_string(found.missing) + " missing, " + std::to_string(found.wrong)
                                                                     + " wrong, " + std::to_string(bindings) + " of t42, t60 and b9 bound");
  }
  {
    const auto lights = DifferentLights(largest);
    const Light east = *lights.rbegin();
    const std::array<float, 3> place = {east[0], east[1], east[2]};
    // Trace's score (rt_core.hpp): the colour's luminance x reach^2 / distance^2 (0.1 m at least); no view: none is behind.
    const auto score = [&](const Light& light) {
      const float x = light[0] - place[0];
      const float y = light[1] - place[1];
      const float z = light[2] - place[2];
      const auto colour = InstanceOf(light).colour;
      return ((colour[0] * 0.2126f) + (colour[1] * 0.7152f) + (colour[2] * 0.0722f)) * light[3] * light[3] / std::max((x * x) + (y * y) + (z * z), 0.01f);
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
  {
    // `ahead`: metres along the view, `equal`: how many times the first's strength the second needs for the same score.
    struct Pair {
      const char* name;
      std::array<float, 3> first_colour;
      float first_ahead;
      std::array<float, 3> second_colour;
      float second_ahead;
      float equal;
    };
    constexpr std::array<float, 3> WHITE = {1.f, 1.f, 1.f};
    constexpr std::array<Pair, 9> PAIRS = {{
        {"green, red", {0.f, 1.f, 0.f}, 10.f, {1.f, 0.f, 0.f}, 20.f, 4.f * 0.7152f / 0.2126f},
        {"green, blue", {0.f, 1.f, 0.f}, 10.f, {0.f, 0.f, 1.f}, 20.f, 4.f * 0.7152f / 0.0722f},
        {"0.3 m, 0.9 m", WHITE, 0.3f, WHITE, 0.9f, 9.f},
        {"0.05 m, 0.1 m", WHITE, 0.05f, WHITE, 0.1f, 1.f},
        {"5 m behind, 5 m ahead", WHITE, -5.f, WHITE, 5.f, 0.7625f},
        {"10 m behind, 10 m ahead", WHITE, -10.f, WHITE, 10.f, 0.525f},
        {"20 m behind, 20 m ahead", WHITE, -20.f, WHITE, 20.f, 0.05f},
        {"30 m behind, 30 m ahead", WHITE, -30.f, WHITE, 30.f, 0.05f},
        {"30 m behind, 60 m ahead", WHITE, -30.f, WHITE, 60.f, 0.2f},
    }};
    struct World {
      const char* name;
      float campaign_metre;  // 0: a battle
      float view_length;
    };
    constexpr std::array<World, 4> WORLDS = {{{"battle", 0.f, 1.f}, {"campaign 0.1", 0.1f, 1.f}, {"campaign 0.04", 0.04f, 1.f}, {"battle, a long view", 0.f, 100.f}}};
    constexpr std::array<float, 3> FORWARD = {0.48f, -0.6f, 0.64f};
    const std::array<float, 3> place = {8.f, 2.f, -4.f};
    size_t asked = 0;
    std::string wrong;
    runtime.settings.light_count = 1;
    for (const World& world : WORLDS) {
      twattila::frame_history::campaign_frames.store(world.campaign_metre != 0.f ? 2 : 0);
      core::internal::host.campaign_metre = world.campaign_metre;
      const float metre = (world.campaign_metre != 0.f ? world.campaign_metre : 1.f);
      core::Camera camera;
      camera.position = place;
      for (size_t axis = 0; axis < 3; ++axis) camera.view_projection[12 + axis] = FORWARD[axis] * world.view_length;
      const auto light_at = [&](float ahead, const std::array<float, 3>& colour, float strength) {
        core::LocalLight light = {.light = {0.f, 0.f, 0.f, 10.f * metre}};
        for (size_t axis = 0; axis < 3; ++axis) {
          light.light[axis] = place[axis] + (FORWARD[axis] * ahead * metre);
          light.colour[axis] = colour[axis] * strength;
        }
        return light;
      };
      for (const Pair& pair : PAIRS) {
        for (const float share : {0.98f, 1.02f}) {
          std::vector<core::LocalLight> lights = {light_at(pair.first_ahead, pair.first_colour, 1.f), light_at(pair.second_ahead, pair.second_colour, pair.equal * share)};
          const auto meant = lights[share > 1.f ? 1 : 0].light;
          for (int turned = 0; turned < 2; ++turned) {
            ++runtime.frame;
            runtime.lights_last = lights;
            core::Trace(immediate.Get(), nullptr, camera);
            ++asked;
            if (runtime.lights.size() != 1 || runtime.lights[0] != meant) wrong += std::string(wrong.empty() ? "" : "; ") + world.name + ", " + pair.name + " x " + std::to_string(share);
            std::ranges::reverse(lights);
          }
        }
      }
    }
    twattila::frame_history::campaign_frames.store(0);
    core::internal::host.campaign_metre = 1.f;
    runtime.settings.light_count = rt_bridge::RT_ALL_LIGHTS;
    row(asked == 144 && wrong.empty(), "score: " + std::to_string(asked) + " picks of one of two lights" + (wrong.empty() ? "" : ", wrong: " + wrong));
  }
  {
    // The cameras' registers (clip = (dot(place, [0..3]), ...)): at the origin, looking along +z and along -z.
    constexpr std::array<float, 16> AHEAD = {0.5625f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, -0.1f, 0.f, 0.f, 1.f, 0.f};
    constexpr std::array<float, 16> BEHIND = {-0.5625f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, -1.f, -0.1f, 0.f, 0.f, -1.f, 0.f};
    constexpr D3D11_VIEWPORT MAIN = {.Width = 64.f, .Height = 32.f, .MaxDepth = 1.f};
    constexpr D3D11_VIEWPORT PORTRAIT = {.Width = 16.f, .Height = 16.f, .MaxDepth = 1.f};
    twattila::frame_history::render_width.store(64);
    twattila::frame_history::render_height.store(32);
    runtime.settings.all_lights = true;
    core::internal::all_lights_wanted.store(true);
    const Instance torch = InstanceOf({0.f, 2.f, 20.f, 6.f});
    const Instance portrait_torch = InstanceOf({3.f, 2.f, 20.f, 6.f});
    const auto& list = runtime.light_history.Lights();
    // A frame as the add-on runs it; the length of the list its trace got.
    // `late`: the pass before the trace found no camera, the next one tells the cut.
    const auto scene_frame = [&](const Draws& draws, const std::array<float, 16>& view_projection, bool cut, bool late = false) {
      finish();
      ++runtime.frame;
      runtime.lights_drawn.clear();
      runtime.lights_last.clear();
      core::internal::light_frame.store((runtime.frame << 2) | 3u);
      twattila::camera_cut::frame_cut.store(cut && !late);
      immediate->RSSetViewports(1, &MAIN);
      core::internal::TurnLightRingBeforeTrace(immediate.Get(), 0);
      if (late) {
        twattila::camera_cut::frame_cut.store(cut);
        core::internal::TurnLightRingBeforeTrace(immediate.Get(), 0);
      }
      core::Camera camera;
      camera.view_projection = view_projection;
      core::Trace(immediate.Get(), nullptr, camera);
      draw_lights(draws);
      return runtime.listed_lights.size();
    };
    const auto frames = [&](int count, const Draws& draws, const std::array<float, 16>& view_projection) {
      std::string lengths;
      for (int shown = 0; shown < count; ++shown) lengths += std::to_string(scene_frame(draws, view_projection, false)) + (shown + 1 < count ? " " : "");
      return lengths;
    };
    frames(12, {{torch}}, AHEAD);
    const std::string put_out = frames(6, {}, AHEAD);
    row(put_out == "1 1 1 0 0 0", "all: the last torch in view put out, the list's length from its first dark frame on: " + put_out);
    frames(12, {{torch}}, AHEAD);
    const std::string turned = frames(12, {}, BEHIND);
    row(turned == "1 1 1 1 1 1 1 1 1 1 1 1", "all: the camera turned away from it: " + turned);
    scene_frame({}, BEHIND, true);
    const std::string cut = frames(4, {}, BEHIND);
    row(cut == "1 1 0 0", "all: after a camera cut (three frames for its readback): " + cut);
    frames(12, {{torch}}, AHEAD);
    frames(4, {}, BEHIND);
    scene_frame({}, BEHIND, true, true);
    const std::string late_cut = frames(4, {}, BEHIND);
    row(late_cut == "1 1 0 0", "all: after a camera cut seen only at the second pass: " + late_cut);
    // Off (no colour, or one below 0), or no number: not listed.
    const float no_end = std::numeric_limits<float>::infinity();
    std::vector<Instance> dark;
    for (float east = 1.f; east < 4.f; ++east) dark.push_back(InstanceOf({east, 2.f, 20.f, 6.f}));
    dark[0].colour = {0.f, 0.f, 0.f, 0.f};
    dark[1].colour = {2.f, -1.f, 1.f, 0.f};
    dark[2].light = {no_end, 2.f, 20.f, 6.f};
    dark.push_back(torch);
    frames(12, {dark}, AHEAD);
    row(list.size() == 1, "all: torches that are off or no number beside one that burns: " + std::to_string(list.size()));
    // Another battle after a loading screen (Update tells it: Forget): the length of the list / the lights the 128 are picked from.
    frames(12, {{torch}}, AHEAD);
    runtime.light_history.Forget();
    runtime.frame += 40;
    std::string next_battle;
    for (int shown = 0; shown < 4; ++shown) {
      const size_t listed = scene_frame({}, BEHIND, false);
      next_battle += (shown == 0 ? "" : " ") + std::to_string(listed) + "/" + std::to_string(runtime.lights_drawn.size());
    }
    row(next_battle == "0/0 0/0 0/0 0/0", "all: the next battle after a loading screen: " + next_battle);
    {
      // A cut as the game gives it, in the camera's upload alone: the turn has to look at the camera before it turns.
      auto& picture = twattila::anti_aliasing::internal::runtime;
      constexpr std::array<float, 16> IDENTITY = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f};
      const D3D11_BUFFER_DESC registers_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      ComPtr<ID3D11Buffer> registers;
      if (FAILED(device->CreateBuffer(&registers_desc, nullptr, &registers))) return setup_failed("the camera's registers");
      immediate->PSSetConstantBuffers(0, 1, registers.GetAddressOf());
      twattila::anti_aliasing::internal::camera_watched.store(true);
      picture.uploads = {{.buffer = registers.Get(), .camera = {.view_projection = IDENTITY, .inverse_projection = IDENTITY, .valid = true}}};
      const auto seen_frame = [&](float east, const Draws& draws, const std::array<float, 16>& view_projection) {
        ++picture.frame;
        picture.uploads[0].camera.position = {east, 0.f, 0.f};
        return scene_frame(draws, view_projection, false);
      };
      for (int shown = 0; shown < 12; ++shown) seen_frame(0.f, {{torch}}, AHEAD);
      std::string jumped;
      for (int shown = 0; shown < 4; ++shown) jumped += (shown == 0 ? "" : " ") + std::to_string(seen_frame(1000.f, {}, BEHIND));
      row(jumped == "1 1 1 0", "all: a camera 1 km away in one frame: " + jumped);
      twattila::anti_aliasing::internal::camera_watched.store(false);
      picture.uploads.clear();
    }
    // The portrait draws its own torch and the main view's first.
    std::vector<core::LocalLight> of_two_views;
    for (int shown = 0; shown < 12; ++shown) {
      scene_frame({}, AHEAD, false);
      immediate->RSSetViewports(1, &PORTRAIT);
      draw_lights({{torch, portrait_torch}});
      immediate->RSSetViewports(1, &MAIN);
      draw_lights({{torch}});
      of_two_views = list;
    }
    row(of_two_views.size() == 1 && of_two_views[0].light == torch.light, "all: a torch of two views and one of the portrait alone: " + std::to_string(of_two_views.size())
                                                                               + " in the list (1, the first)");
    // The range row: 1 m, the torch 20 m away.
    runtime.settings.light_range = 1.f;
    const std::string far_away = frames(12, {{torch}}, AHEAD);
    runtime.settings.light_range = 0.f;
    row(far_away.ends_with("1 1 1 1"), "all: with Torch and Fire Shadow Range at 1 m: " + far_away);
    core::Settings off = runtime.settings;
    off.all_lights = false;
    core::Update(off);
    row(list.empty() && !core::internal::all_lights_wanted.load(), "all: the row off: " + std::to_string(list.size()) + " in the list");
  }
  std::printf("%s: %d rows failed\n", (failed == 0 ? "PASS" : "FAIL"), failed);
  return failed == 0 ? 0 : 1;
}
