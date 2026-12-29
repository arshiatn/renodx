/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Torch and Fire Shadows' pick (twattila/sss_lights.cs_5_0.hlsl, Attila's forms) and its march's cull (bend_sss_gpu.hlsli
// BEND_SSS_LIGHT_FORM) on the graphics card, each shader dispatched alone on planted inputs. run.ps1 compiles both from this
// tree (tree_*.cso) and from the commit before the fixes (base_*.cso: the CONTROLs, which must fail).
// 1. A light whose three colours are NaN is never listed, wherever it stands: the list is the finite lights' own.
// 2. A NaN distance keeps the march's lane: a light whose list position is NaN gets the bits it gets without the cull. The
//    CONTROL is the plain form's: in the precise ones fxc keeps !(a > b) as it is written, so they kept the lane before.
// 3. Up to 4096 lights (all the pick before saw): every output is the one before, to the bit (this tree's with Bend's own
//    dispatch list, BEND_SSS_TEST_LIST=1: the add-on's has a pixel of room more, tw_screen_space_shadows case 19; and with the
//    score it had before NVIDIA's, tw_changed_text.ps1).
// 4. Longer lists, a night battle's 9,580 lights among them, the brightest light drawn last: the pick is the CPU's of the whole list, and does not change
//    with the draws' order. CONTROL: the shader before picks from the first 4096.
// 5. Each of 9,580 places in turn holds the brightest light: it is listed first, 9,580 of 9,580. CONTROL: 4096 before.
// 6. The score (../tw_torch_score.hpp's pairs, each lamp drawn first and last, 2 % too weak and too strong), the camera turned and
//    off the origin, in a battle, on campaign maps of 0.1 and 0.04 units a metre and with a view 100 times as long: the other
//    games' form, Attila's whole list and its reach form right in 144 of 144. Planted faults, one term each, must miss some.
// run.ps1 also reads the pick's compiled code: between thread 0's writes of the lights and the other threads' reads of them a
// barrier with device memory (a card that keeps a group's writes in one cache shows no difference). CONTROL: the base's has none.
// tests.exe <folder of the csos>

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <random>
#include <span>
#include <string>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_torch_score.hpp"

namespace {

using Microsoft::WRL::ComPtr;

constexpr uint32_t MAX_DRAWS = 256;    // screen_space_lights.hpp's
constexpr uint32_t LIST_LIGHTS = 128;  // rt_local_lights.hlsli's b9 arrays
constexpr uint32_t LIST_ENTRIES = (LIST_LIGHTS * 2) + 1;
constexpr uint32_t MAX_LIGHTS = 32;
constexpr uint32_t MAX_ENTRIES = 1 + (2 * MAX_LIGHTS * 8);
constexpr uint32_t INSTANCE_BYTES = 1024 * 1024;  // POINT_LIGHT_BYTES
constexpr uint32_t WIDTH = 480;
constexpr uint32_t HEIGHT = 270;

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
int failures = 0;

void Check(bool passed, const std::string& what) {
  std::printf("  %s: %s\n", passed ? "PASS" : "FAIL", what.c_str());
  failures += passed ? 0 : 1;
}

[[noreturn]] void Stop(const char* what) {
  std::printf("SETUP FAILED: %s\n", what);
  std::exit(2);
}

struct Buffer {
  ComPtr<ID3D11Buffer> buffer;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11UnorderedAccessView> uav;
};

// `stride` 0: raw.
Buffer MakeBuffer(uint32_t bytes, uint32_t stride, bool written) {
  Buffer made;
  const D3D11_BUFFER_DESC desc = {
      .ByteWidth = bytes,
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_SHADER_RESOURCE | (written ? D3D11_BIND_UNORDERED_ACCESS : 0u),
      .MiscFlags = static_cast<UINT>((stride == 0) ? D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS : D3D11_RESOURCE_MISC_BUFFER_STRUCTURED),
      .StructureByteStride = stride,
  };
  if (FAILED(device->CreateBuffer(&desc, nullptr, made.buffer.GetAddressOf()))) Stop("buffer");
  const DXGI_FORMAT format = (stride == 0) ? DXGI_FORMAT_R32_TYPELESS : DXGI_FORMAT_UNKNOWN;
  const uint32_t elements = bytes / ((stride == 0) ? 4 : stride);
  const D3D11_SHADER_RESOURCE_VIEW_DESC srv = {
      .Format = format,
      .ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX,
      .BufferEx = {.FirstElement = 0, .NumElements = elements, .Flags = (stride == 0) ? D3D11_BUFFEREX_SRV_FLAG_RAW : 0u},
  };
  if (FAILED(device->CreateShaderResourceView(made.buffer.Get(), &srv, made.srv.GetAddressOf()))) Stop("buffer view");
  const D3D11_UNORDERED_ACCESS_VIEW_DESC uav = {
      .Format = format,
      .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
      .Buffer = {.FirstElement = 0, .NumElements = elements, .Flags = (stride == 0) ? D3D11_BUFFER_UAV_FLAG_RAW : 0u},
  };
  if (written && FAILED(device->CreateUnorderedAccessView(made.buffer.Get(), &uav, made.uav.GetAddressOf()))) Stop("buffer view");
  return made;
}

ComPtr<ID3D11Buffer> MakeConstants(const void* data, uint32_t bytes) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
  ComPtr<ID3D11Buffer> made;
  if (FAILED(device->CreateBuffer(&desc, &initial, made.GetAddressOf()))) Stop("constants");
  return made;
}

std::vector<uint32_t> Read(ID3D11Buffer* source) {
  D3D11_BUFFER_DESC desc = {};
  source->GetDesc(&desc);
  desc = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> staging;
  if (FAILED(device->CreateBuffer(&desc, nullptr, staging.GetAddressOf()))) Stop("staging");
  context->CopyResource(staging.Get(), source);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) Stop("map");
  std::vector<uint32_t> words(desc.ByteWidth / 4);
  std::memcpy(words.data(), mapped.pData, desc.ByteWidth);
  context->Unmap(staging.Get(), 0);
  return words;
}

ComPtr<ID3D11ComputeShader> Load(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  const std::vector<char> code((std::istreambuf_iterator<char>(file)), {});
  ComPtr<ID3D11ComputeShader> shader;
  if (code.empty() || FAILED(device->CreateComputeShader(code.data(), code.size(), nullptr, shader.GetAddressOf()))) Stop(path.c_str());
  return shader;
}

// A light as the game's draws hold it (POSITION1 its colour, POSITION2 its place and reach).
struct Light {
  std::array<float, 4> colour = {};
  std::array<float, 4> place = {};
};
static_assert(sizeof(Light) == 32);

// screen_space_shadows.hpp's ExtendedSettings.
struct ExtendedSettings {
  std::array<float, 6> march = {0.f, 0.f, 0.f, 0.f, 1.f, 0.f};
  uint32_t lights_wanted = MAX_LIGHTS;
  uint32_t light_draws = 0;
  float light_range = 0.f;
  uint32_t light_cull = 0;
  uint32_t light_reach_floor = 0;
  float units_per_metre = 1.f;
};
static_assert(sizeof(ExtendedSettings) == 48);

struct Scene {
  Buffer instances = MakeBuffer(INSTANCE_BYTES, 0, false);
  Buffer draws = MakeBuffer(MAX_DRAWS * 16, 16, false);
  Buffer dispatches = MakeBuffer(MAX_ENTRIES * 16, 16, true);
  Buffer coordinates = MakeBuffer(MAX_LIGHTS * 16, 16, true);
  Buffer list = MakeBuffer(LIST_ENTRIES * 16, 16, true);
  ComPtr<ID3D11Buffer> arguments;
  ComPtr<ID3D11UnorderedAccessView> arguments_uav;
  ComPtr<ID3D11Buffer> camera;
  ComPtr<ID3D11Buffer> settings;
  ComPtr<ID3D11Buffer> extended;
};

constexpr float SCALE_X = 1.f;
constexpr float SCALE_Y = SCALE_X * WIDTH / HEIGHT;
constexpr float NEAR_PLANE = 0.1f;
constexpr float FAR_PLANE = 1000.f;
constexpr float DEPTH_A = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
constexpr float DEPTH_B = -NEAR_PLANE * DEPTH_A;

Scene MakeScene() {
  Scene scene;
  const D3D11_BUFFER_DESC desc = {
      .ByteWidth = 12,
      .Usage = D3D11_USAGE_DEFAULT,
      .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
      .MiscFlags = D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS | D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS,
  };
  const D3D11_UNORDERED_ACCESS_VIEW_DESC view = {
      .Format = DXGI_FORMAT_R32_TYPELESS,
      .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
      .Buffer = {.FirstElement = 0, .NumElements = 3, .Flags = D3D11_BUFFER_UAV_FLAG_RAW},
  };
  if (FAILED(device->CreateBuffer(&desc, nullptr, scene.arguments.GetAddressOf()))
      || FAILED(device->CreateUnorderedAccessView(scene.arguments.Get(), &view, scene.arguments_uav.GetAddressOf()))) {
    Stop("arguments");
  }
  // camera_VS_PS: the camera at the origin, looking along +z (its matrices' columns, one a register).
  std::array<std::array<float, 4>, 36> camera = {};
  const std::array<std::array<float, 4>, 4> projection = {{{SCALE_X, 0.f, 0.f, 0.f}, {0.f, SCALE_Y, 0.f, 0.f}, {0.f, 0.f, DEPTH_A, DEPTH_B}, {0.f, 0.f, 1.f, 0.f}}};
  const std::array<std::array<float, 4>, 4> inverse = {
      {{1.f / SCALE_X, 0.f, 0.f, 0.f}, {0.f, 1.f / SCALE_Y, 0.f, 0.f}, {0.f, 0.f, 0.f, 1.f}, {0.f, 0.f, 1.f / DEPTH_B, -DEPTH_A / DEPTH_B}}};
  for (size_t column = 0; column < 4; ++column) {
    camera[5 + column] = camera[9 + column] = projection[column];
    camera[17 + column] = camera[21 + column] = inverse[column];
  }
  scene.camera = MakeConstants(camera.data(), sizeof(camera));
  // sss.hlsli's b2: a march of 120 samples at 100 % (Attila's thickness).
  const std::array<float, 24> settings = {WIDTH, HEIGHT, 1.f / WIDTH, 1.f / HEIGHT, 0.005f, 120.f, 4.f, 0.02f, 4.f, 8.f, 0.f, 0.f,
                                          0.f, 0.f, 0.f, 0.f, 1.f, WIDTH, HEIGHT, 1.f, 0.f, 0.f, 0.f, 0.f};
  scene.settings = MakeConstants(settings.data(), sizeof(settings));
  const ExtendedSettings extended;
  scene.extended = MakeConstants(&extended, sizeof(extended));
  return scene;
}

void Dispatch(ID3D11ComputeShader* shader, std::span<ID3D11ShaderResourceView* const> srvs, std::span<ID3D11UnorderedAccessView* const> uavs,
              std::span<ID3D11Buffer* const> constants, ID3D11Buffer* indirect) {
  context->ClearState();
  context->CSSetShader(shader, nullptr, 0);
  context->CSSetConstantBuffers(0, static_cast<UINT>(constants.size()), constants.data());
  context->CSSetUnorderedAccessViews(0, static_cast<UINT>(uavs.size()), uavs.data(), nullptr);
  context->CSSetShaderResources(0, static_cast<UINT>(srvs.size()), srvs.data());
  if (indirect == nullptr) {
    context->Dispatch(1, 1, 1);
  } else {
    context->DispatchIndirect(indirect, 0);
  }
  context->ClearState();
}

// `lights` as light draws of `per_draw` instances `stride` bytes apart, the colour first.
void SetLights(const Scene& scene, std::span<const Light> lights, uint32_t per_draw, uint32_t stride, ExtendedSettings settings) {
  std::vector<uint8_t> bytes(INSTANCE_BYTES);
  if (lights.size() * stride > bytes.size() || lights.size() > size_t{per_draw} * MAX_DRAWS) Stop("too many lights");
  std::array<std::array<uint32_t, 4>, MAX_DRAWS> draws = {};
  for (size_t index = 0; index < lights.size(); ++index) std::memcpy(&bytes[index * stride], &lights[index], sizeof(Light));
  for (uint32_t first = 0; first < lights.size(); first += per_draw) {
    draws[settings.light_draws++] = {first * stride, std::min(per_draw, static_cast<uint32_t>(lights.size()) - first), stride, offsetof(Light, place)};
  }
  context->UpdateSubresource(scene.instances.buffer.Get(), 0, nullptr, bytes.data(), 0, 0);
  context->UpdateSubresource(scene.draws.buffer.Get(), 0, nullptr, draws.data(), 0, 0);
  context->UpdateSubresource(scene.extended.Get(), 0, nullptr, &settings, 0, 0);
}

void Pick(const Scene& scene, ID3D11ComputeShader* shader) {
  constexpr std::array<UINT, 4> ZERO = {};
  const std::array uavs = {scene.dispatches.uav.Get(), scene.coordinates.uav.Get(), scene.arguments_uav.Get(), scene.list.uav.Get()};
  for (auto* uav : uavs) context->ClearUnorderedAccessViewUint(uav, ZERO.data());
  Dispatch(shader, std::array{scene.instances.srv.Get(), scene.draws.srv.Get()}, uavs,
           std::array<ID3D11Buffer*, 5>{scene.camera.Get(), nullptr, scene.settings.Get(), nullptr, scene.extended.Get()}, nullptr);
}

// The listed lights' places and colours, in the pick's order.
std::vector<Light> Listed(const Scene& scene) {
  const auto words = Read(scene.list.buffer.Get());
  std::vector<Light> listed(words[LIST_LIGHTS * 4]);
  for (size_t index = 0; index < listed.size(); ++index) {
    std::memcpy(listed[index].place.data(), &words[index * 4], 16);
    std::memcpy(listed[index].colour.data(), &words[(LIST_LIGHTS + 1 + index) * 4], 12);  // its w marks a light past the march's budget
  }
  return listed;
}

float Score(const Light& light) { return tw_torch_score::Score(light.colour, light.place); }

bool Same(const Light& a, const Light& b) { return std::memcmp(&a, &b, sizeof(Light)) == 0; }

// Whether `listed` is a right pick of `wanted` of `lights`: that many (all of the different ones where there are fewer), each
// one of them and once, the highest score first and none left out that beats a listed one. The card's division and dot may round
// the last bits another way: scores within 2e-6 of each other may trade places.
bool RightPick(std::span<const Light> lights, const std::vector<Light>& listed, uint32_t wanted) {
  std::vector<Light> different;
  for (const Light& light : lights) {
    if (Score(light) >= 0.f && light.place[3] > 0.f) different.push_back(light);
  }
  std::ranges::sort(different, [](const Light& a, const Light& b) { return std::memcmp(&a, &b, sizeof(Light)) < 0; });
  different.erase(std::unique(different.begin(), different.end(), Same), different.end());
  std::ranges::stable_sort(different, [](const Light& a, const Light& b) { return Score(a) > Score(b); });
  if (listed.size() != std::min<size_t>(wanted, different.size())) return false;
  for (size_t index = 0; index < listed.size(); ++index) {
    const auto same = [&](const Light& other) { return Same(other, listed[index]); };
    if (std::abs(Score(listed[index]) - Score(different[index])) > 2e-6f * Score(different[index])) return false;
    if (std::ranges::count_if(listed, same) != 1 || std::ranges::none_of(different, same)) return false;
  }
  return true;
}

std::vector<Light> RandomLights(std::mt19937* random, size_t count) {
  std::uniform_real_distribution<float> unit(0.f, 1.f);
  std::vector<Light> lights(count);
  for (Light& light : lights) {
    const float distance = 9.f + (51.f * unit(*random));
    light = {.colour = {0.5f + (4.f * unit(*random)), 0.5f + unit(*random), 0.2f, 0.f},
             .place = {(unit(*random) - 0.5f) * distance, -1.2f, distance, 2.f + (6.f * unit(*random))}};
  }
  return lights;
}

void TestNanColours(const Scene& scene, const std::string& folder) {
  std::printf("1. Lights with NaN colours among 600\n");
  std::mt19937 random(5);
  const auto lights = RandomLights(&random, 600);
  auto planted = lights;
  for (const auto& [index, bits] : {std::pair{0, 0x7FC00000u}, {5, 0xFFC00001u}, {256, 0x7F800001u}, {300, 0x7FFFFFFFu}, {599, 0xFF800001u}}) {
    planted[index].colour = {std::bit_cast<float>(bits), std::bit_cast<float>(bits), std::bit_cast<float>(bits), 0.f};
  }
  const auto run = [&](const char* name) {
    const auto shader = Load(folder + "\\" + name + ".cso");
    SetLights(scene, planted, 40, sizeof(Light), {});
    Pick(scene, shader.Get());
    const auto listed = Listed(scene);
    const auto nans = std::ranges::count_if(listed, [](const Light& light) { return std::isnan(light.colour[0]); });
    const bool right = nans == 0 && RightPick(planted, listed, MAX_LIGHTS);
    std::printf("   %s: %zu listed, %td of them NaN, the pick %s\n", name, listed.size(), nans, right ? "right" : "WRONG");
    return right;
  };
  Check(run("tree_sss_lights_reach"), "no NaN light is listed, the finite ones are the CPU's pick");
  Check(!run("base_sss_lights_reach"), "CONTROL: the shader before lists one");
}

// Lights with everything the pick has a rule for: the same light in two draws, mirrored ones (the same score at another
// place), no reach, no colour.
std::vector<Light> MixedLights(std::mt19937* random, size_t count) {
  auto lights = RandomLights(random, count);
  for (size_t index = 1; index < count; ++index) {
    Light& light = lights[index];
    const Light& other = lights[(*random)() % index];
    switch ((*random)() % 16) {
      case 0:
      case 1:
        light = other;
        break;
      case 2:
        light = other;
        light.place[0] = -light.place[0];
        break;
      case 3:
        light.place[3] = 0.f;
        break;
      case 4:
        light.colour = {};
        break;
      default:
        break;
    }
  }
  return lights;
}

// Brighter for the camera than any of RandomLights'.
constexpr Light BRIGHTEST = {.colour = {9.f, 5.f, 1.f, 0.f}, .place = {1.f, -1.2f, 8.f, 9.f}};

void TestShortLists(const Scene& scene, const std::string& folder) {
  std::printf("3. Lists of up to 4096 lights\n");
  std::mt19937 random(7);
  for (const auto& [now, before] : {std::pair<std::string, std::string>{"sss_lights_reach", "sss_lights_reach"}, {"sss_lights_whole", "sss_lights"}}) {
    const auto tree = Load(folder + "\\list1_" + now + ".cso");
    const auto base = Load(folder + "\\base_" + before + ".cso");
    int apart = 0;
    size_t listed = 0;
    constexpr int LISTS = 300;
    for (int index = 0; index < LISTS; ++index) {
      const uint32_t count = (index == 0) ? 4096 : ((index == 1) ? 0 : 1 + (random() % ((index % 3 == 0) ? 40 : 4096)));
      const uint32_t per_draw = std::max(1 + (random() % 64), (count + MAX_DRAWS - 1) / MAX_DRAWS);
      SetLights(scene, MixedLights(&random, count), per_draw, 32 + (16 * (random() % 3)),
                {.lights_wanted = (index % 4 == 0) ? 1 + (random() % MAX_LIGHTS) : MAX_LIGHTS, .light_range = (index % 5 == 0) ? 30.f : 0.f,
                 .light_cull = random() % 2, .light_reach_floor = random() % 2});
      const auto outputs = [&](ID3D11ComputeShader* shader) {
        Pick(scene, shader);
        return std::array{Read(scene.dispatches.buffer.Get()), Read(scene.coordinates.buffer.Get()), Read(scene.arguments.Get()), Read(scene.list.buffer.Get())};
      };
      auto first = outputs(tree.Get());
      // The shader before marks no light past the march's budget in its colour's w (Torch and Fire Shadows "All").
      for (size_t rank = 0; rank < first[3][LIST_LIGHTS * 4]; ++rank) first[3][((LIST_LIGHTS + 1 + rank) * 4) + 3] = 0;
      apart += (first == outputs(base.Get())) ? 0 : 1;
      listed += first[3][LIST_LIGHTS * 4];
    }
    std::printf("   %s: %d of %d lists apart, %zu lights listed in all\n", now.c_str(), apart, LISTS, listed);
    Check(apart == 0 && listed > LISTS, now + ": the dispatches, their coordinates, arguments and the list are the ones before");
  }
}

void TestLongLists(const Scene& scene, const std::string& folder) {
  std::printf("4. Longer lists\n");
  std::mt19937 random(9);
  for (const std::string form : {"sss_lights_reach", "sss_lights_whole"}) {
    const auto tree = Load(folder + "\\tree_" + form + ".cso");
    const auto base = Load(folder + "\\base_sss_lights_reach.cso");
    for (const uint32_t count : {4097u, 9580u, 19160u, 32768u}) {
      int right = 0;
      int right_before = 0;
      int ordered = 0;
      constexpr int LISTS = 25;
      for (int index = 0; index < LISTS; ++index) {
        auto lights = MixedLights(&random, count);
        lights.back() = BRIGHTEST;
        if (count == 19160u) std::copy_n(lights.begin(), count / 2, lights.begin() + (count / 2));  // each light drawn twice
        const auto run = [&](ID3D11ComputeShader* shader) {
          SetLights(scene, lights, 128, sizeof(Light), {});
          Pick(scene, shader);
          return Listed(scene);
        };
        const auto listed = run(tree.Get());
        right += RightPick(lights, listed, MAX_LIGHTS) ? 1 : 0;
        right_before += RightPick(lights, run(base.Get()), MAX_LIGHTS) ? 1 : 0;
        std::ranges::shuffle(lights, random);
        ordered += RightPick(lights, run(tree.Get()), MAX_LIGHTS) && RightPick(lights, listed, MAX_LIGHTS) ? 1 : 0;
      }
      std::printf("   %s, %u lights: right in %d of %d lists, %d after a shuffle, %d with the shader before\n", form.c_str(), count, right, LISTS, ordered, right_before);
      Check(right == LISTS && ordered == LISTS, form + ": the pick is the CPU's of the whole list, in any order");
      Check(right_before < LISTS, "CONTROL: the shader before misses lights");
    }
  }
}

void TestEveryPlace(const Scene& scene, const std::string& folder) {
  std::printf("5. The brightest light at each of 9,580 places\n");
  std::mt19937 random(13);
  const auto lights = RandomLights(&random, 9580);
  const auto run = [&](const char* name) {
    const auto shader = Load(folder + "\\" + name + ".cso");
    SetLights(scene, lights, 40, sizeof(Light), {});
    int first = 0;
    for (uint32_t index = 0; index < lights.size(); ++index) {
      const D3D11_BOX box = {.left = index * 32, .top = 0, .front = 0, .right = (index + 1) * 32, .bottom = 1, .back = 1};
      context->UpdateSubresource(scene.instances.buffer.Get(), 0, &box, &BRIGHTEST, 0, 0);
      Pick(scene, shader.Get());
      const auto listed = Listed(scene);
      first += (listed.size() == MAX_LIGHTS && Same(listed[0], BRIGHTEST)) ? 1 : 0;
      context->UpdateSubresource(scene.instances.buffer.Get(), 0, &box, &lights[index], 0, 0);
    }
    std::printf("   %s: listed first at %d of %zu places\n", name, first, lights.size());
    return first;
  };
  Check(run("tree_sss_lights_reach") == 9580, "every place is seen");
  Check(run("base_sss_lights_reach") == 4096, "CONTROL: the shader before sees 4096");
}

void TestScore(const Scene& scene, const std::string& folder) {
  std::printf("6. The score\n");
  // The camera's registers: its place (c0) and the view projection's columns (c9 to c12), turned; w along `forward`.
  constexpr std::array<float, 3> CAMERA = {8.f, 2.f, -4.f};
  constexpr std::array<float, 3> FORWARD = {0.48f, -0.6f, 0.64f};
  constexpr std::array<std::array<float, 3>, 4> COLUMNS = {{{0.8f, 0.f, -0.6f}, {0.36f, 0.8f, 0.48f}, FORWARD, FORWARD}};
  const auto camera_of = [&](float view_length) {
    std::array<std::array<float, 4>, 36> camera = {};
    camera[0] = {CAMERA[0], CAMERA[1], CAMERA[2], 0.f};
    for (size_t column = 0; column < 4; ++column) {
      for (size_t axis = 0; axis < 3; ++axis) {
        camera[9 + column][axis] = COLUMNS[column][axis] * view_length;
        camera[9 + column][3] -= COLUMNS[column][axis] * view_length * CAMERA[axis];
      }
    }
    camera[11][3] -= 0.1f * view_length;
    return MakeConstants(camera.data(), sizeof(camera));
  };
  struct World {
    float units_per_metre;
    float view_length;
  };
  constexpr std::array<World, 4> WORLDS = {{{1.f, 1.f}, {0.1f, 1.f}, {0.04f, 1.f}, {1.f, 100.f}}};
  const auto run = [&](const std::string& name) {
    const auto shader = Load(folder + "\\" + name + ".cso");
    size_t asked = 0;
    size_t wrong = 0;
    for (const World& world : WORLDS) {
      Scene turned = scene;
      turned.camera = camera_of(world.view_length);
      const auto light_at = [&](const std::array<float, 3>& colour, float strength, float ahead) {
        Light light = {.colour = {colour[0] * strength, colour[1] * strength, colour[2] * strength, 0.f}};
        for (size_t axis = 0; axis < 3; ++axis) light.place[axis] = CAMERA[axis] + (FORWARD[axis] * ahead * world.units_per_metre);
        light.place[3] = 10.f * world.units_per_metre;
        return light;
      };
      for (const auto& pair : tw_torch_score::PAIRS) {
        for (const float share : tw_torch_score::SHARES) {
          std::array<Light, 2> lights = {light_at(pair.first_colour, 1.f, pair.first_ahead), light_at(pair.second_colour, pair.equal * share, pair.second_ahead)};
          const Light meant = lights[(share > 1.f) ? 1 : 0];
          for (int order = 0; order < 2; ++order) {
            SetLights(turned, lights, 1, sizeof(Light), {.lights_wanted = 1, .units_per_metre = world.units_per_metre});
            Pick(turned, shader.Get());
            const auto listed = Listed(turned);
            ++asked;
            wrong += (listed.size() == 1 && Same(listed[0], meant)) ? 0 : 1;
            std::ranges::reverse(lights);
          }
        }
      }
    }
    std::printf("   %s: %zu picks of one of two lights, %zu wrong\n", name.c_str(), asked, wrong);
    return asked == 144 ? wrong : asked;
  };
  for (const char* form : {"tree_sss_lights", "tree_sss_lights_whole", "tree_sss_lights_reach"}) Check(run(form) == 0, std::string(form) + ": the pick is NVIDIA's");
  for (const char* fault : {"brightest_channel", "least_1_metre", "least_no_units", "behind_as_ahead", "buffer_10_metres", "buffer_no_units", "forward_turned", "forward_not_1_long"}) {
    Check(run(std::string("fault_") + fault) > 0, std::string("CONTROL: ") + fault + " is caught");
  }
}

// A floor 2 m below the camera, a wall at 30 m and a pillar before them (|x| <= 0.5 m, its top 1 m below the camera, 9.5 m
// away), beside a torch.
Buffer MakeDepth(ComPtr<ID3D11Texture2D>* texture) {
  std::vector<float> depth(size_t{WIDTH} * HEIGHT);
  for (uint32_t y = 0; y < HEIGHT; ++y) {
    for (uint32_t x = 0; x < WIDTH; ++x) {
      const float slope_x = ((((x + 0.5f) / WIDTH) * 2.f) - 1.f) / SCALE_X;
      const float slope_y = (1.f - (((y + 0.5f) / HEIGHT) * 2.f)) / SCALE_Y;
      float distance = (slope_y < 0.f) ? std::min(30.f, -2.f / slope_y) : 30.f;
      if (std::abs(slope_x * 9.5f) <= 0.5f && slope_y * 9.5f <= -1.f) distance = std::min(distance, 9.5f);
      depth[(size_t{y} * WIDTH) + x] = DEPTH_A + (DEPTH_B / distance);
    }
  }
  const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = depth.data(), .SysMemPitch = WIDTH * 4};
  Buffer made;
  if (FAILED(device->CreateTexture2D(&desc, &initial, texture->GetAddressOf()))
      || FAILED(device->CreateShaderResourceView(texture->Get(), nullptr, made.srv.GetAddressOf()))) {
    Stop("depth");
  }
  return made;
}

void TestNanDistance(const Scene& scene, const std::string& folder) {
  std::printf("2. A torch whose list position is NaN\n");
  ComPtr<ID3D11Texture2D> depth_texture;
  const Buffer depth = MakeDepth(&depth_texture);
  const Buffer parameters = MakeBuffer(64 * 16, 16, false);
  const std::vector<uint8_t> zeros(64 * 16);
  context->UpdateSubresource(parameters.buffer.Get(), 0, nullptr, zeros.data(), 0, 0);
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_BORDER,
                                           .AddressV = D3D11_TEXTURE_ADDRESS_BORDER, .AddressW = D3D11_TEXTURE_ADDRESS_BORDER,
                                           .ComparisonFunc = D3D11_COMPARISON_NEVER, .BorderColor = {1.f, 1.f, 1.f, 1.f}, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  if (FAILED(device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf()))) Stop("sampler");
  const D3D11_TEXTURE2D_DESC mask_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_UINT,
                                          .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
  D3D11_TEXTURE2D_DESC staging_desc = mask_desc;
  staging_desc.Usage = D3D11_USAGE_STAGING;
  staging_desc.BindFlags = 0;
  staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> mask;
  ComPtr<ID3D11Texture2D> staging;
  ComPtr<ID3D11UnorderedAccessView> mask_uav;
  if (FAILED(device->CreateTexture2D(&mask_desc, nullptr, mask.GetAddressOf()))
      || FAILED(device->CreateUnorderedAccessView(mask.Get(), nullptr, mask_uav.GetAddressOf()))
      || FAILED(device->CreateTexture2D(&staging_desc, nullptr, staging.GetAddressOf()))) {
    Stop("mask");
  }
  const Light torch = {.colour = {4.f, 2.f, 0.5f, 0.f}, .place = {2.f, -1.2f, 10.f, 6.f}};
  SetLights(scene, std::span(&torch, 1), 1, sizeof(Light), {});
  Pick(scene, Load(folder + "\\tree_sss_lights_reach.cso").Get());  // light_cull 0: its cull radius +infinity
  constexpr std::array<uint32_t, 4> LIGHT_MODE = {0, 1, 0, 0};
  const auto mode = MakeConstants(LIGHT_MODE.data(), sizeof(LIGHT_MODE));
  // The pixels the torch leaves dark, with `position` in the list the cull reads.
  const auto shadowed = [&](const std::string& name, const std::array<float, 4>& position) {
    std::array<std::array<float, 4>, LIST_ENTRIES> list = {};
    list[0] = position;
    const auto constants = MakeConstants(list.data(), sizeof(list));
    constexpr std::array<UINT, 4> ALL_LIT = {UINT_MAX, UINT_MAX, UINT_MAX, UINT_MAX};
    context->ClearUnorderedAccessViewUint(mask_uav.Get(), ALL_LIT.data());
    const auto shader = Load(folder + "\\" + name + ".cso");
    context->ClearState();
    context->CSSetShader(shader.Get(), nullptr, 0);
    const std::array<ID3D11ShaderResourceView*, 6> srvs = {depth.srv.Get(), parameters.srv.Get(), nullptr, nullptr, scene.dispatches.srv.Get(), scene.coordinates.srv.Get()};
    const std::array<ID3D11UnorderedAccessView*, 4> uavs = {nullptr, nullptr, nullptr, mask_uav.Get()};
    const std::array<ID3D11Buffer*, 5> buffers = {scene.camera.Get(), constants.Get(), scene.settings.Get(), mode.Get(), scene.extended.Get()};
    context->CSSetShaderResources(0, 6, srvs.data());
    context->CSSetUnorderedAccessViews(0, 4, uavs.data(), nullptr);
    context->CSSetConstantBuffers(0, 5, buffers.data());
    context->CSSetSamplers(0, 1, sampler.GetAddressOf());
    context->DispatchIndirect(scene.arguments.Get(), 0);
    context->ClearState();
    context->CopyResource(staging.Get(), mask.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) Stop("map");
    std::vector<bool> dark(size_t{WIDTH} * HEIGHT);
    for (uint32_t y = 0; y < HEIGHT; ++y) {
      const auto* row = reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch));
      for (uint32_t x = 0; x < WIDTH; ++x) dark[(size_t{y} * WIDTH) + x] = (row[x] & 1u) == 0;
    }
    context->Unmap(staging.Get(), 0);
    return dark;
  };
  constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
  const std::array<float, 4> broken = {NOT_A_NUMBER, NOT_A_NUMBER, NOT_A_NUMBER, 6.f};
  for (const std::string form : {"sss_bend_lights", "sss_bend_lights_short_precise"}) {
    const auto whole = shadowed("tree_" + form, torch.place);
    const auto tree = shadowed("tree_" + form, broken);
    const auto base = shadowed("base_" + form, broken);
    const auto count = [](const std::vector<bool>& dark) { return std::ranges::count(dark, true); };
    std::printf("   %s: %td pixels dark with the position, %td with NaN, %td with NaN before the fix\n", form.c_str(), count(whole), count(tree), count(base));
    Check(count(whole) > 100 && tree == whole, form + ": the NaN keeps every lane");
    Check(shadowed("base_" + form, torch.place) == whole, form + ": the finite position's bits are the ones before the fix");
    if (form == "sss_bend_lights") {
      Check(count(base) == 0, form + ": CONTROL: before the fix the NaN dropped the shadow");
    } else {
      Check(base == whole, form + ": the precise form kept it before the fix too");
    }
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc != 2) Stop("usage: tests.exe <folder of the csos>");
  const auto adapter = tw_test::Adapter();
  if (!adapter
      || FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                                  context.GetAddressOf()))) {
    Stop("device");
  }
  const Scene scene = MakeScene();
  // Each case's time: a run ended by its time limit shows whether it was slow or stood still.
  for (const auto test : {TestNanColours, TestNanDistance, TestShortLists, TestLongLists, TestEveryPlace, TestScore}) {
    const auto start = std::chrono::steady_clock::now();
    test(scene, argv[1]);
    std::printf("   %.1f s\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
  }
  std::printf("%s: %d failures\n", (failures == 0) ? "ALL PASS" : "FAILED", failures);
  return (failures == 0) ? 0 : 1;
}
