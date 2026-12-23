/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Shogun 2's GT-VBAO with NVIDIA's noise tile, 4 x 4 filter and history, on the graphics card at 3840 x 2160: the add-on's own
// host code (twwarhammer2/line_sweep_ao.hpp, twattila/ao_filter.hpp) with Shogun 2's shaders, against RTXPT's own texts
// (IntroSample: AOSpatialPass.hlsl, AOTemporalUpscale.hlsl, IntroSampleCommon.hlsli's AO part), compiled here from the SDK.
//   1  Filter and history at Half, four frames of a moving, turning, jittered camera over ground and upright cards, a random AO in,
//      at 100 % and with a 67 % view: the next history and the sun draws' AO the same as hers. Bars (written before any data):
//      99.99 % of the texels within 0.004 (16-bit floats in, two bilinear reads), the picture within 1 / 255 more (hers is 8 bit).
//      Her history has no clamp: ours is opened for this part (AO_CLAMP_FLOOR 1), as she takes a motion for every pixel.
//   2  The collect through DispatchInstead: the noise it draws with is her tile and its six turns (bar 1e-3: the output is 8 bit at
//      Full), white under a negative frame; its result the same with and without the add-on's target; the game's u1 not written
//      and put back.
//   3  The whole way with the shipped clamp on a room's ground and cards, still jittered camera: 24 frames settle (bars: the last
//      two frames 4 x closer than two raw ones, the mean kept within 0.005), at Full and Half.
// FAULTS: each a change of our text or of what the host hands over, which must fail its part.
// tests.exe <repository> <RTXPT's Rtxpt folder>
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <execution>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <numeric>
#include <random>
#include <string>
#include <vector>

#include <embed/shaders.h>

// The passes' bytecode, compiled here from the repository's text (or a changed one).
static std::vector<uint8_t> resolve_code, resolve_ms_code, denoise_code, levels_code, collect_code, upsample_code;
#define __ao_filter_resolve    resolve_code
#define __ao_filter_resolve_ms resolve_ms_code
#define __ao_filter_denoise    denoise_code
#define __depth_levels         levels_code

#include "../tw_device.hpp"
#include "src/games/twattila/ao_filter.hpp"
#include "src/games/twshogun2completeedition/shared.h"
#include "src/games/twwarhammer2/line_sweep_ao.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

using Microsoft::WRL::ComPtr;
namespace filter = twattila::ao_filter;
namespace sweep = tw::line_sweep_ao;

extern "C" __declspec(dllexport) const char* const NAME = "Shogun 2 ambient occlusion test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("log: %s\n", message); }

namespace {

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;

std::filesystem::path repository, rtxpt;
ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

[[noreturn]] void Stop(const std::string& what) {
  std::printf("FAIL setup: %s\n", what.c_str());
  std::exit(2);
}

std::string ReadText(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  std::string text{std::istreambuf_iterator<char>(file), {}};
  std::erase(text, '\r');
  if (text.empty()) Stop("no " + path.string());
  return text;
}

// One text of a file in place of another (it stands there once).
struct Change {
  std::string file, from, to;
};

void Replace(std::string* text, const std::string& from, const std::string& to) {
  const size_t at = text->find(from);
  if (at == std::string::npos || text->find(from, at + 1) != std::string::npos) Stop("not found once: " + from);
  text->replace(at, from.size(), to);
}

class Includes : public ID3DInclude {
 public:
  Includes(std::filesystem::path folder, const std::vector<Change>& changes, const std::string& common)
      : folder_(std::move(folder)), changes_(changes), common_(common) {}
  HRESULT __stdcall Open(D3D_INCLUDE_TYPE, LPCSTR name, LPCVOID parent, LPCVOID* data, UINT* bytes) noexcept override {
    const auto path = ((folders_.contains(parent) ? folders_[parent] : folder_) / name).lexically_normal();
    const std::string file = path.filename().string();
    texts_.push_back(std::make_unique<std::string>((!common_.empty() && file == "IntroSampleCommon.hlsli") ? common_ : ReadText(path)));
    for (const Change& change : changes_) {
      if (change.file == file) Replace(texts_.back().get(), change.from, change.to);
    }
    *data = texts_.back()->data();
    *bytes = static_cast<UINT>(texts_.back()->size());
    folders_[*data] = path.parent_path();
    return S_OK;
  }
  HRESULT __stdcall Close(LPCVOID) noexcept override { return S_OK; }

 private:
  std::filesystem::path folder_;
  const std::vector<Change>& changes_;
  const std::string& common_;
  std::map<LPCVOID, std::filesystem::path> folders_;
  std::vector<std::unique_ptr<std::string>> texts_;
};

std::vector<uint8_t> Compile(const std::filesystem::path& path, const std::vector<Change>& changes, const char* define = nullptr, const std::string& common = {}) {
  std::string source = ReadText(path);
  for (const Change& change : changes) {
    if (change.file == path.filename().string()) Replace(&source, change.from, change.to);
  }
  const D3D_SHADER_MACRO defines[] = {{define, "1.f"}, {nullptr, nullptr}};
  Includes includes(path.parent_path(), changes, common);
  ComPtr<ID3DBlob> code, errors;
  if (FAILED(D3DCompile(source.data(), source.size(), nullptr, (define == nullptr) ? nullptr : defines, &includes, "main", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors))) {
    Stop(path.string() + ": " + (errors ? static_cast<const char*>(errors->GetBufferPointer()) : ""));
  }
  const auto* data = static_cast<const uint8_t*>(code->GetBufferPointer());
  return {data, data + code->GetBufferSize()};
}

void CompileOurs(const std::vector<Change>& changes, bool open_clamp) {
  const auto folder = repository / "src/games/twshogun2completeedition";
  const char* define = open_clamp ? "AO_CLAMP_FLOOR" : nullptr;
  resolve_code = Compile(folder / "ao_filter_resolve.cs_5_0.hlsl", changes, define);
  if (resolve_ms_code.empty()) resolve_ms_code = Compile(folder / "ao_filter_resolve_ms.cs_5_0.hlsl", {});
  denoise_code = Compile(folder / "ao_filter_denoise.cs_5_0.hlsl", changes);
  if (levels_code.empty()) levels_code = Compile(folder / "depth_levels.cs_5_0.hlsl", {});
  collect_code = Compile(folder / "ao_bitmask_collect.cs_5_0.hlsl", changes);
  // Its own #define over the collect's text, whose changes are for the noise alone.
  upsample_code = Compile(folder / "ao_upsample_collect.cs_5_0.hlsl", {});
  filter::internal::runtime.objects = {};
  sweep::internal::ReleaseObjects();
}

// A pass of RTXPT's: the parts a D3D11 shader has no word for (its unused push constants) left out.
ComPtr<ID3D11ComputeShader> CompileHers(const char* name) {
  const std::string all = ReadText(rtxpt / "Shaders/IntroSample/IntroSampleCommon.hlsli");
  const auto part = [&](const char* from, const char* to) {
    const size_t first = all.find(from);
    const size_t last = all.find(to, first);
    if (first == std::string::npos || last == std::string::npos) Stop(std::string("IntroSampleCommon.hlsli has no ") + from);
    return all.substr(first, last - first);
  };
  const std::string common = "#pragma pack_matrix(row_major)\n#define K_PI 3.14159265358979f\n" + part("struct AOConstants", "struct RNGState")
                             + part("uint2 HalfResSubPixelOffset", "// Reconstruct view-space position") + part("float AO_SpatialDirection", "// Analytic inner integral");
  std::vector<Change> changes;
  const std::string file = std::string(name) + ".hlsl";
  if (file == "AOSpatialPass.hlsl") {
    changes = {{file, "VK_PUSH_CONSTANT ConstantBuffer<AOFilterMiniConst> g_MiniConst : register(b1);", ""}};
  } else if (file == "AOTemporalUpscale.hlsl") {
    changes = {{file, "VK_PUSH_CONSTANT ConstantBuffer<AOTemporalMiniConst> g_MiniConst : register(b1);", ""}};
  }
  const std::vector<uint8_t> code = Compile(rtxpt / "Shaders/IntroSample" / file, changes, nullptr, common);
  ComPtr<ID3D11ComputeShader> shader;
  if (FAILED(device->CreateComputeShader(code.data(), code.size(), nullptr, &shader))) Stop(file);
  return shader;
}

struct Texture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11UnorderedAccessView> uav;
};

Texture Make(UINT width, UINT height, DXGI_FORMAT format, const void* texels = nullptr, UINT texel_size = 4) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                     .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = texels, .SysMemPitch = width * texel_size};
  Texture made;
  if (FAILED(device->CreateTexture2D(&desc, (texels != nullptr) ? &initial : nullptr, &made.texture))
      || FAILED(device->CreateShaderResourceView(made.texture.Get(), nullptr, &made.srv))
      || FAILED(device->CreateUnorderedAccessView(made.texture.Get(), nullptr, &made.uav))) {
    Stop("a texture");
  }
  return made;
}

ComPtr<ID3D11Buffer> Constants(const void* data, size_t size) {
  std::vector<uint8_t> bytes((size + 15) & ~size_t{15});
  std::memcpy(bytes.data(), data, size);
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(bytes.size()), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = bytes.data()};
  ComPtr<ID3D11Buffer> buffer;
  if (FAILED(device->CreateBuffer(&desc, &initial, &buffer))) Stop("constants");
  return buffer;
}

template <typename Texel>
std::vector<Texel> Read(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  if (FAILED(device->CreateTexture2D(&desc, nullptr, &staging))) Stop("a staging texture");
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) Stop("a map");
  std::vector<Texel> texels(size_t{desc.Width} * desc.Height);
  for (UINT y = 0; y < desc.Height; ++y) {
    std::memcpy(texels.data() + size_t{y} * desc.Width, static_cast<const uint8_t*>(mapped.pData) + size_t{y} * mapped.RowPitch, desc.Width * sizeof(Texel));
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

// The first channel of a 16-bit float texture of `channels`.
std::vector<float> ReadHalf(ID3D11Texture2D* texture, size_t channels) {
  const std::vector<uint16_t> halves = [&] {
    std::vector<uint16_t> all;
    const auto copy = [&](const auto& texels) {
      const auto* first = reinterpret_cast<const uint16_t*>(texels.data());
      all.assign(first, first + texels.size() * channels);
    };
    if (channels == 2) {
      copy(Read<uint32_t>(texture));
    } else {
      copy(Read<uint64_t>(texture));
    }
    return all;
  }();
  std::vector<float> values(halves.size() / channels);
  for (size_t index = 0; index < values.size(); ++index) {
    const uint16_t half = halves[index * channels];
    const int exponent = (half >> 10) & 31;
    const float mantissa = static_cast<float>(half & 1023) / 1024.f;
    values[index] = (exponent == 0) ? std::ldexp(mantissa, -14) : std::ldexp(1.f + mantissa, exponent - 15);
    if (exponent == 31) values[index] = NAN;
  }
  return values;
}

int failures = 0;
bool quiet = false;      // a fault runs: its lines counted, not said
int quiet_failures = 0;

void Check(bool passed, const std::string& what) {
  if (quiet) {
    quiet_failures += passed ? 0 : 1;
    return;
  }
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", what.c_str());
  failures += passed ? 0 : 1;
}

// ------------------------------------------------------------------------------------------------------- camera and scene
using Rows = std::array<double, 16>;  // rows acting on column vectors, as the registers hold them
constexpr double NEAR_PLANE = 1.0;
constexpr double FAR_PLANE = 5000.0;

struct Camera {
  std::array<double, 3> eye = {};
  std::array<double, 2> jitter = {};  // on the clip position over w
  Rows view_projection = {}, inverse = {}, inverse_projection = {}, unjittered = {};

  Camera(const std::array<double, 3>& place, double yaw, const std::array<double, 2>& jitter_pixels, const std::array<UINT, 2>& view)
      : eye(place), jitter({2. * jitter_pixels[0] / view[0], -2. * jitter_pixels[1] / view[1]}) {
    const double scale_y = 1.732;  // 60 degrees high
    const double scale_x = scale_y * view[1] / view[0];
    const std::array<std::array<double, 3>, 3> axes = {{{std::cos(yaw), 0., -std::sin(yaw)}, {0., 1., 0.}, {std::sin(yaw), 0., std::cos(yaw)}}};
    const double a = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
    Rows to_view = {};
    for (size_t axis = 0; axis < 3; ++axis) {
      for (size_t component = 0; component < 3; ++component) {
        to_view[axis * 4 + component] = axes[axis][component];
        to_view[axis * 4 + 3] -= axes[axis][component] * eye[component];
      }
    }
    to_view[15] = 1.;
    const Rows plain = {scale_x, 0., 0., 0., 0., scale_y, 0., 0., 0., 0., a, -NEAR_PLANE * a, 0., 0., 1., 0.};
    Rows projection = plain;
    projection[2] = jitter[0];
    projection[6] = jitter[1];
    const auto multiply = [](const Rows& left, const Rows& right) {
      Rows product = {};
      for (size_t row = 0; row < 4; ++row) {
        for (size_t column = 0; column < 4; ++column) {
          for (size_t index = 0; index < 4; ++index) product[row * 4 + column] += left[row * 4 + index] * right[index * 4 + column];
        }
      }
      return product;
    };
    view_projection = multiply(projection, to_view);
    unjittered = multiply(plain, to_view);
    inverse = *twattila::frame_history::Inverse(view_projection);
    inverse_projection = *twattila::frame_history::Inverse(projection);
  }

  static std::array<double, 4> Apply(const Rows& rows, const std::array<double, 4>& v) {
    std::array<double, 4> result = {};
    for (size_t row = 0; row < 4; ++row) {
      for (size_t column = 0; column < 4; ++column) result[row] += rows[row * 4 + column] * v[column];
    }
    return result;
  }
};

struct Picture {
  std::vector<float> depth;      // the game's (0 near, 1 the sky), over the whole texture
  std::vector<float> reversed;   // hers over the view: near / view depth, 0 the sky
  std::vector<std::array<double, 3>> places;
  std::vector<double> view_depth;
};

// Ground 2 m under the camera's first height up to 11 m from the first camera, a corner of two walls on it at 8 m, upright cards at 15, 25 and
// 60 m, the sky.
Picture Draw(const Camera& camera, const std::array<UINT, 2>& view) {
  Picture picture = {.depth = std::vector<float>(size_t{WIDTH} * HEIGHT, 0.7f)};  // past the view: old texels
  picture.reversed.resize(size_t{view[0]} * view[1]);
  picture.places.resize(picture.reversed.size());
  picture.view_depth.resize(picture.reversed.size());
  std::vector<UINT> rows(view[1]);
  std::iota(rows.begin(), rows.end(), 0u);
  std::for_each(std::execution::par, rows.begin(), rows.end(), [&](UINT y) {
    for (UINT x = 0; x < view[0]; ++x) {
      const std::array<double, 4> clip = {(x + .5) / view[0] * 2. - 1., 1. - (y + .5) / view[1] * 2., .5, 1.};
      auto far_place = Camera::Apply(camera.inverse, clip);
      std::array<double, 3> ray = {};
      for (size_t axis = 0; axis < 3; ++axis) ray[axis] = far_place[axis] / far_place[3] - camera.eye[axis];
      double nearest = 1e30;
      if (const double along = -camera.eye[1] / ray[1]; along > 0. && camera.eye[2] + ray[2] * along < 311.) nearest = along;
      // z, x from, x to, the top
      constexpr std::array<std::array<double, 4>, 5> CARDS = {{{308., 97., 100., 4.}, {315., 92., 97., 5.}, {315., 101., 101.4, 6.}, {325., 95., 112., 7.}, {360., 60., 130., 9.}}};
      for (const auto& card : CARDS) {
        const double along = (card[0] - camera.eye[2]) / ray[2];
        const double at_x = camera.eye[0] + ray[0] * along;
        const double at_y = camera.eye[1] + ray[1] * along;
        if (along > 0. && at_x > card[1] && at_x < card[2] && at_y > -20. && at_y < card[3]) nearest = std::min(nearest, along);
      }
      // The corner's other wall: x 97, from z 304 to the first card.
      if (const double along = (97. - camera.eye[0]) / ray[0]; along > 0.) {
        const double at_z = camera.eye[2] + ray[2] * along;
        if (at_z > 304. && at_z < 308. && camera.eye[1] + ray[1] * along < 4.) nearest = std::min(nearest, along);
      }
      const size_t index = size_t{y} * view[0] + x;
      float* depth = &picture.depth[size_t{y} * WIDTH + x];
      if (nearest > 1e29) {
        *depth = 1.f;
        continue;
      }
      for (size_t axis = 0; axis < 3; ++axis) picture.places[index][axis] = camera.eye[axis] + ray[axis] * nearest;
      const auto& place = picture.places[index];
      const auto drawn = Camera::Apply(camera.view_projection, {place[0], place[1], place[2], 1.});
      *depth = static_cast<float>(drawn[2] / drawn[3]);
      picture.view_depth[index] = drawn[3];
      picture.reversed[index] = static_cast<float>(NEAR_PLANE / drawn[3]);
    }
  });
  return picture;
}

// The sun draw's camera in Attila's layout as Shogun 2's CAMERA_LAYOUT makes it (what the filter's shaders read).
ComPtr<ID3D11Buffer> FilterCamera(const Camera& camera, bool with_jitter) {
  std::array<float, 120> registers = {};
  for (size_t axis = 0; axis < 3; ++axis) registers[axis] = static_cast<float>(camera.eye[axis]);
  for (size_t element = 0; element < 16; ++element) {
    registers[9 * 4 + element] = static_cast<float>(camera.view_projection[element]);
    registers[21 * 4 + element] = static_cast<float>(camera.inverse[element]);
  }
  if (with_jitter) {
    registers[28 * 4 + 1] = static_cast<float>(camera.jitter[0]);
    registers[28 * 4 + 2] = static_cast<float>(camera.jitter[1]);
  }
  return Constants(registers.data(), sizeof(registers));
}

// The pixel a Half texel stands for [NV: RTXPT IntroSampleCommon.hlsli:124-134].
size_t PixelOf(UINT x, UINT y, const std::array<UINT, 2>& view) {
  return size_t{std::min(y * 2 + (x & 1), view[1] - 1)} * view[0] + std::min(x * 2 + (y & 1), view[0] - 1);
}

uint16_t Half(float value) {
  // Values from 2^-14 to 65504, nearest.
  if (!(value >= 6.2e-5f)) return 0;
  int exponent = 0;
  const float mantissa = std::frexp(value, &exponent);
  return static_cast<uint16_t>(((exponent + 14) << 10) + std::lround((mantissa * 2.f - 1.f) * 1024.f));
}

struct Faults {
  bool no_jitter = false;       // the camera's jitter not handed over
  bool old_camera = false;      // last frame's camera kept from this frame
};

void SetView(const std::array<UINT, 2>& view) {
  const bool scaled = view[0] < WIDTH;
  twattila::frame_history::render_width.store(scaled ? view[0] : 0u);
  twattila::frame_history::render_height.store(scaled ? view[1] : 0u);
}

// ------------------------------------------------------------------------------------------------------------------- 1
void FilterAndHistory(const std::array<UINT, 2>& view, const Faults& faults) {
  static const ComPtr<ID3D11ComputeShader> her_filter = CompileHers("AOSpatialPass");
  static const ComPtr<ID3D11ComputeShader> her_history = CompileHers("AOTemporalUpscale");
  const std::array<UINT, 2> half = {(view[0] + 1) / 2, (view[1] + 1) / 2};
  SetView(view);
  auto& runtime = filter::internal::runtime;
  runtime.objects = {};
  runtime.settings = {.temporal = true, .denoise = true};
  runtime.tile = {.take = sweep::TakeResult, .scale = 2.f};
  runtime.filtered_frame = UINT64_MAX;
  if (!filter::internal::Prepare(device.Get(), WIDTH, HEIGHT)) Stop("the filter's objects");
  const Texture game_ao = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM, std::vector<uint8_t>(size_t{WIDTH} * HEIGHT, 0xffu).data(), 1);  // the game's

  const Texture her_filtered = Make(half[0], half[1], DXGI_FORMAT_R32_FLOAT);
  const std::array<Texture, 2> her_kept = {Make(half[0], half[1], DXGI_FORMAT_R32_FLOAT), Make(half[0], half[1], DXGI_FORMAT_R32_FLOAT)};
  Texture her_last_depth = Make(view[0], view[1], DXGI_FORMAT_R32_FLOAT, std::vector<float>(size_t{view[0]} * view[1]).data());
  std::mt19937 random(191);
  std::uniform_real_distribution<float> uniform(0.f, 1.f);
  std::unique_ptr<Camera> last;
  constexpr std::array<std::array<double, 2>, 4> JITTERS = {{{.31, -.22}, {-.42, .13}, {.07, .44}, {-.18, -.37}}};
  for (uint32_t frame = 0; frame < 4; ++frame) {
    const Camera camera({100. + .06 * frame, 2. + .01 * frame, 300. + .05 * frame}, .004 * frame, JITTERS[frame], view);
    const Picture picture = Draw(camera, view);
    // The AO pass's result: any number, and the distance of the pixel it stands for.
    std::vector<uint32_t> raw(size_t{WIDTH} / 2 * (HEIGHT / 2), 0x4c00'3800u);  // past the view: 0.5 at 16 m
    std::vector<float> her_raw(size_t{half[0]} * half[1]);
    for (UINT y = 0; y < half[1]; ++y) {
      for (UINT x = 0; x < half[0]; ++x) {
        const size_t pixel = PixelOf(x, y, view);
        const bool sky = picture.reversed[pixel] == 0.f;
        const uint16_t value = Half(sky ? 1.f : (0.02f + 0.96f * uniform(random)));
        double squares = 0.;
        for (size_t axis = 0; axis < 3; ++axis) squares += std::pow(picture.places[pixel][axis] - camera.eye[axis], 2.);
        raw[size_t{y} * (WIDTH / 2) + x] = value | (uint32_t{sky ? uint16_t{0} : Half(static_cast<float>(std::sqrt(squares)))} << 16);
        her_raw[size_t{y} * half[0] + x] = std::ldexp(1.f + static_cast<float>(value & 1023) / 1024.f, (value >> 10) - 15);
      }
    }
    // Hers: motion in pixels to where each point was, without the jitter, and the change of its view depth.
    std::vector<std::array<float, 4>> motion(size_t{view[0]} * view[1]);
    if (last) {
      for (size_t index = 0; index < motion.size(); ++index) {
        if (picture.reversed[index] == 0.f) continue;
        const auto& place = picture.places[index];
        const auto now = Camera::Apply(camera.unjittered, {place[0], place[1], place[2], 1.});
        const auto before = Camera::Apply(last->unjittered, {place[0], place[1], place[2], 1.});
        motion[index] = {static_cast<float>((before[0] / before[3] - now[0] / now[3]) * .5 * view[0]), static_cast<float>((before[1] / before[3] - now[1] / now[3]) * -.5 * view[1]),
                         static_cast<float>(before[3] - now[3]), 0.f};
      }
    }
    std::array<uint32_t, 48> her_constants = {};
    const float share = (last ? 0.9f : 0.f);
    const float near_plane = static_cast<float>(NEAR_PLANE);
    std::memcpy(&her_constants[37], &share, 4);
    her_constants[38] = half[0];
    her_constants[39] = half[1];
    her_constants[40] = view[0];
    her_constants[41] = view[1];
    std::memcpy(&her_constants[43], &near_plane, 4);
    const Texture her_raw_texture = Make(half[0], half[1], DXGI_FORMAT_R32_FLOAT, her_raw.data());
    const Texture her_depth = Make(view[0], view[1], DXGI_FORMAT_R32_FLOAT, picture.reversed.data());
    const Texture her_motion = Make(view[0], view[1], DXGI_FORMAT_R32G32B32A32_FLOAT, motion.data(), 16);
    const Texture material = Make(view[0], view[1], DXGI_FORMAT_R32_UINT, std::vector<uint32_t>(motion.size(), 0xffu).data());
    const ComPtr<ID3D11Buffer> constants = Constants(her_constants.data(), sizeof(her_constants));
    const Texture& kept = her_kept[frame % 2];
    context->ClearState();
    context->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
    const std::array<ID3D11ShaderResourceView*, 2> filter_views = {her_raw_texture.srv.Get(), her_depth.srv.Get()};
    context->CSSetShaderResources(0, 2, filter_views.data());
    context->CSSetUnorderedAccessViews(0, 1, her_filtered.uav.GetAddressOf(), nullptr);
    context->CSSetShader(her_filter.Get(), nullptr, 0);
    context->Dispatch((half[0] + 7) / 8, (half[1] + 7) / 8, 1);
    const std::array<ID3D11UnorderedAccessView*, 2> history_targets = {material.uav.Get(), kept.uav.Get()};
    context->CSSetUnorderedAccessViews(0, 2, history_targets.data(), nullptr);
    const std::array<ID3D11ShaderResourceView*, 5> history_views = {her_filtered.srv.Get(), her_kept[1 - frame % 2].srv.Get(), her_motion.srv.Get(), her_depth.srv.Get(), her_last_depth.srv.Get()};
    context->CSSetShaderResources(0, 5, history_views.data());
    context->CSSetShader(her_history.Get(), nullptr, 0);
    context->Dispatch((view[0] + 7) / 8, (view[1] + 7) / 8, 1);
    context->ClearState();
    her_last_depth = her_depth;

    // Ours, as the sun draw's callback calls it.
    ++runtime.frame;
    const Texture raw_texture = Make(WIDTH / 2, HEIGHT / 2, DXGI_FORMAT_R16G16_FLOAT, raw.data());
    const Texture depth = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, picture.depth.data());
    const ComPtr<ID3D11Buffer> filter_camera = FilterCamera(camera, !faults.no_jitter);
    if (faults.old_camera) twattila::frame_history::KeepCamera(device.Get(), context.Get(), filter_camera.Get(), std::addressof(runtime.objects.previous_camera));
    filter::internal::Filter(context.Get(), game_ao.srv.Get(), depth.srv.Get(), false, filter_camera.Get(), nullptr, raw_texture.srv.Get());
    runtime.filtered_frame = runtime.frame;

    const std::vector<float> her_history_texels = Read<float>(kept.texture.Get());
    const std::vector<float> our_history = ReadHalf(runtime.objects.history[runtime.objects.history_index].texture.Get(), 2);
    const std::vector<uint32_t> her_picture = Read<uint32_t>(material.texture.Get());
    const std::vector<float> our_picture = ReadHalf(runtime.objects.output.texture.Get(), 4);
    const std::vector<uint8_t> game_target = Read<uint8_t>(game_ao.texture.Get());  // what the draws after the sun light read
    size_t texels = 0, off_history = 0, pixels = 0, off_picture = 0, off_target = 0;
    double worst = 0., sum = 0.;
    for (UINT y = 0; y < half[1]; ++y) {
      for (UINT x = 0; x < half[0]; ++x) {
        if (picture.reversed[PixelOf(x, y, view)] == 0.f) continue;
        const double apart = std::abs(her_history_texels[size_t{y} * half[0] + x] - our_history[size_t{y} * (WIDTH / 2) + x]);
        ++texels;
        off_history += !(apart <= .004);
        worst = std::max(worst, apart);
        sum += apart;
      }
    }
    for (UINT y = 0; y < view[1]; ++y) {
      for (UINT x = 0; x < view[0]; ++x) {
        const size_t index = size_t{y} * view[0] + x;
        if (picture.reversed[index] == 0.f) continue;
        ++pixels;
        off_picture += !(std::abs((her_picture[index] & 0xffu) / 255. - our_picture[size_t{y} * WIDTH + x]) <= .004 + 1. / 255.);
        off_target += !(std::abs(game_target[size_t{y} * WIDTH + x] / 255. - our_picture[size_t{y} * WIDTH + x]) <= 1. / 255.);
      }
    }
    char line[400];
    std::snprintf(line, sizeof(line), "1 view %u x %u, frame %u: history %zu of %zu texels more than 0.004 from RTXPT's (bar 0.01 %%; mean %.6f, worst %.4f), picture %zu of %zu pixels (bar 0.01 %%), the game's own target %zu (bar 0)",
                  view[0], view[1], frame, off_history, texels, sum / texels, worst, off_picture, pixels, off_target);
    Check(texels > size_t{half[0]} * half[1] / 3 && off_history <= texels / 10000 && off_picture <= pixels / 10000 && off_target == 0, line);
    last = std::make_unique<Camera>(camera);
  }
}

// --------------------------------------------------------------------------------------------------------------- 2 and 3
mock::Device game_device;
mock::CommandList cmd_list;

// The game's collect dispatch with GT-VBAO in its place, as the add-on's callback issues it; its output (R8, the game's).
Texture Collect(const Camera& camera, const Texture& depth, const std::array<UINT, 2>& view, const ShaderInjectData& settings, bool keep, ID3D11UnorderedAccessView* game_u1 = nullptr,
                bool* put_back = nullptr) {
  std::array<float, 44 * 4> registers = {};
  for (size_t element = 0; element < 16; ++element) registers[26 * 4 + element] = static_cast<float>(camera.inverse_projection[element]);
  registers[38 * 4] = static_cast<float>(view[0]);
  registers[38 * 4 + 1] = static_cast<float>(view[1]);
  registers[38 * 4 + 2] = 1.f / view[0];
  registers[38 * 4 + 3] = 1.f / view[1];
  const ComPtr<ID3D11Buffer> constants = Constants(registers.data(), sizeof(registers));
  Texture output = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM);
  context->ClearState();
  context->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
  context->CSSetShaderResources(0, 1, depth.srv.GetAddressOf());
  const std::array<ID3D11UnorderedAccessView*, 2> targets = {output.uav.Get(), game_u1};
  context->CSSetUnorderedAccessViews(0, 2, targets.data(), nullptr);
  if (!sweep::DispatchInstead(&cmd_list, collect_code, &settings, sizeof(settings), false, upsample_code, settings.ssao_resolution != 0.f, 13, keep)) Stop("the collect");
  if (put_back != nullptr) {
    ComPtr<ID3D11UnorderedAccessView> bound;
    context->CSGetUnorderedAccessViews(1, 1, &bound);
    *put_back = bound.Get() == game_u1;
  }
  context->ClearState();
  return output;
}

ShaderInjectData Settings(float resolution, float frame) {
  ShaderInjectData settings = {};
  settings.ssao_mode = 1.f;
  settings.ssao_strength = 1.f;
  settings.ssao_radius = 12.5f;
  settings.ssao_thickness = 0.1f;
  settings.ssao_quality = 2.f;
  settings.ssao_auto_thickness = 1.f;
  settings.ssao_resolution = resolution;
  settings.ssao_frame = frame;
  settings.units_per_metre = 1.f;
  return settings;
}

const Change NOISE_OUT = {"bitmask_ao.hlsli", "return visibility / slices;", "return noise;"};

void Noise() {
  // Her direction of a 4 x 4 tile and turn, by her own text.
  const std::string all = ReadText(rtxpt / "Shaders/IntroSample/IntroSampleCommon.hlsli");
  const size_t first = all.find("float AO_SpatialDirection");
  const std::string text = "#define K_PI 3.14159265358979f\n" + all.substr(first, all.find("// Analytic inner integral") - first)
                           + "RWTexture2D<float> u : register(u0);\n[numthreads(8, 8, 1)] void main(uint2 p : SV_DispatchThreadID) { u[p] = AO_SpatialDirection(p, p.y / 4u, 6u) / K_PI; }\n";
  ComPtr<ID3DBlob> code, errors;
  ComPtr<ID3D11ComputeShader> shader;
  if (FAILED(D3DCompile(text.data(), text.size(), nullptr, nullptr, nullptr, "main", "cs_5_0", 0, 0, &code, &errors))
      || FAILED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &shader))) {
    Stop("AO_SpatialDirection");
  }
  const Texture directions = Make(8, 24, DXGI_FORMAT_R32_FLOAT);
  context->ClearState();
  context->CSSetUnorderedAccessViews(0, 1, directions.uav.GetAddressOf(), nullptr);
  context->CSSetShader(shader.Get(), nullptr, 0);
  context->Dispatch(1, 3, 1);
  context->ClearState();
  const std::vector<float> hers = Read<float>(directions.texture.Get());

  // Half the view's texels: the noise with its distance, at Half and at Full.
  const std::array<UINT, 2> view = {WIDTH, HEIGHT};
  const Camera camera({100., 2., 300.}, 0., {0., 0.}, view);
  const Picture picture = Draw(camera, view);
  const Texture depth = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, picture.depth.data());
  for (const float resolution : {0.f, 1.f}) {
    const UINT scale = (resolution != 0.f) ? 2 : 1;
    size_t off = 0, texels = 0;
    for (uint32_t turn = 0; turn < 6; ++turn) {
      const Texture output = Collect(camera, depth, view, Settings(resolution, 1.f + turn), true);
      const ComPtr<ID3D11ShaderResourceView> result = sweep::TakeResult(resolution + 1.f);
      ComPtr<ID3D11Resource> resource;
      result->GetResource(&resource);
      ComPtr<ID3D11Texture2D> texture;
      resource.As(&texture);
      const std::vector<float> noise = ReadHalf(texture.Get(), 2);
      const std::array<UINT, 2> size = {WIDTH / scale, HEIGHT / scale};
      for (UINT y = size[1] * 3 / 4; y < size[1]; ++y) {
        for (UINT x = 0; x < size[0]; ++x) {
          ++texels;
          const float expected = std::max(hers[size_t{turn * 4 + y % 4} * 8 + x % 4], 1e-4f);
          off += !(std::abs(noise[size_t{y} * size[0] + x] - expected) <= 1e-3f);
        }
      }
    }
    Check(off == 0, "2 " + std::string(scale == 2 ? "Half" : "Full") + ": " + std::to_string(off) + " of " + std::to_string(texels) + " texels of six turns have another direction than RTXPT's tile (bar 0)");
  }
  if (sweep::TakeResult(2.f)) Check(false, "2 a result handed over twice");
  Collect(camera, depth, view, Settings(1.f, 1.f), true);
  Check(!sweep::TakeResult(1.f), "2 a Half result is not handed over as a Full one");
  const Texture white = Collect(camera, depth, view, Settings(0.f, -7.f), false);
  if (sweep::TakeResult(1.f)) Check(false, "2 a result without the add-on's target");
  const std::vector<uint8_t> values = Read<uint8_t>(white.texture.Get());
  double sum = 0., products = 0., squares = 0.;
  const size_t start = size_t{WIDTH} * (HEIGHT * 3 / 4);
  for (size_t index = start; index + 4 < values.size(); ++index) sum += values[index] / 255.;
  const double mean = sum / (values.size() - 4 - start);
  for (size_t index = start; index + 4 < values.size(); ++index) {
    products += (values[index] / 255. - mean) * (values[index + 4] / 255. - mean);
    squares += std::pow(values[index] / 255. - mean, 2.);
  }
  char line[200];
  std::snprintf(line, sizeof(line), "2 a negative frame: mean %.4f (0.5 +- 0.005), correlation four pixels on %.4f (bar 0.01; the tile's is 1)", mean, products / squares);
  Check(std::abs(mean - .5) <= .005 && std::abs(products / squares) <= .01, line);
}

void TargetAndSettling() {
  const std::array<UINT, 2> view = {WIDTH, HEIGHT};
  const std::vector<float> marks(size_t{WIDTH} * HEIGHT, 7.f);
  const Texture game_u1 = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, marks.data());
  const Camera still({100., 2., 300.}, 0., {0., 0.}, view);
  const Picture first = Draw(still, view);
  const Texture first_depth = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, first.depth.data());
  bool without = false, with = false;
  const std::vector<uint8_t> plain = Read<uint8_t>(Collect(still, first_depth, view, Settings(0.f, 1.f), false, game_u1.uav.Get(), &without).texture.Get());
  const std::vector<uint8_t> kept = Read<uint8_t>(Collect(still, first_depth, view, Settings(0.f, 1.f), true, game_u1.uav.Get(), &with).texture.Get());
  Check(plain == kept && without && with && Read<float>(game_u1.texture.Get()) == marks, "2 the game's output is the same with the add-on's target, the game's u1 not written and put back");

  SetView(view);
  const Texture game_ao = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM, std::vector<uint8_t>(size_t{WIDTH} * HEIGHT, 0xffu).data(), 1);
  std::mt19937 random(24);
  std::uniform_real_distribution<double> uniform(-.5, .5);
  for (const float resolution : {0.f, 1.f}) {
    auto& runtime = filter::internal::runtime;
    runtime.objects = {};
    runtime.settings = {.temporal = true, .denoise = true};
    runtime.tile = {.take = sweep::TakeResult, .scale = resolution + 1.f};
    runtime.filtered_frame = UINT64_MAX;
    if (!filter::internal::Prepare(device.Get(), WIDTH, HEIGHT)) Stop("the filter's objects");
    std::array<std::vector<float>, 2> settled;
    std::array<std::vector<uint8_t>, 2> raw;
    constexpr uint32_t FRAMES = 24;
    for (uint32_t frame = 0; frame < FRAMES; ++frame) {
      const Camera camera({100., 2., 300.}, 0., {uniform(random), uniform(random)}, view);
      const Texture depth = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, Draw(camera, view).depth.data());
      const Texture output = Collect(camera, depth, view, Settings(resolution, 1.f + frame % 6), true);
      ++runtime.frame;
      const ComPtr<ID3D11ShaderResourceView> result = sweep::TakeResult(resolution + 1.f);
      if (!result) Stop("no result");
      filter::internal::Filter(context.Get(), game_ao.srv.Get(), depth.srv.Get(), false, FilterCamera(camera, true).Get(), nullptr, result.Get());
      runtime.filtered_frame = runtime.frame;
      if (frame + 2 >= FRAMES) {
        settled[frame + 2 - FRAMES] = ReadHalf(runtime.objects.output.texture.Get(), 4);
        raw[frame + 2 - FRAMES] = Read<uint8_t>(output.texture.Get());
      }
    }
    // The ground and the cards' feet: everything drawn 8 pixels inside the view.
    double raw_step = 0., settled_step = 0., raw_mean = 0., settled_mean = 0., darkest = 1.;
    size_t pixels = 0;
    for (UINT y = 8; y + 8 < HEIGHT; ++y) {
      for (UINT x = 8; x + 8 < WIDTH; ++x) {
        const size_t index = size_t{y} * WIDTH + x;
        if (first.reversed[index] == 0.f) continue;
        ++pixels;
        raw_step += std::abs(raw[0][index] - raw[1][index]) / 255.;
        settled_step += std::abs(settled[0][index] - settled[1][index]);
        raw_mean += (raw[0][index] + raw[1][index]) / 510.;
        settled_mean += (settled[0][index] + settled[1][index]) / 2.;
        darkest = std::min(darkest, static_cast<double>(settled[1][index]));
      }
    }
    char line[300];
    std::snprintf(line, sizeof(line), "3 %s: two frames %.5f apart settled, %.5f raw (bar a quarter); mean %.4f settled, %.4f raw (bar 0.005); darkest %.3f (some AO is there: below 0.6)",
                  (resolution != 0.f) ? "Half" : "Full", settled_step / pixels, raw_step / pixels, settled_mean / pixels, raw_mean / pixels, darkest);
    Check(settled_step <= raw_step / 4. && std::abs(settled_mean - raw_mean) / pixels <= .005 && darkest < .6, line);
  }
}

// A fault: the part it is run on must fail.
void Fault(const char* name, const std::vector<Change>& changes, bool open_clamp, const std::function<void()>& part) {
  CompileOurs(changes, open_clamp);
  quiet = true;
  quiet_failures = 0;
  part();
  quiet = false;
  Check(quiet_failures != 0, std::string("FAULT caught: ") + name + " (" + std::to_string(quiet_failures) + " lines failed)");
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  repository = argv[1];
  rtxpt = argv[2];
  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  if (!adapter || FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) Stop("no device");
  game_device.native = device;
  cmd_list.owner = &game_device;
  cmd_list.native = context;

  constexpr std::array<UINT, 2> WHOLE = {WIDTH, HEIGHT};
  constexpr std::array<UINT, 2> PART = {2573, 1447};  // 67 %, odd: the last texels' pixels are held on the view's
  CompileOurs({}, true);
  FilterAndHistory(WHOLE, {});
  FilterAndHistory(PART, {});
  CompileOurs({NOISE_OUT}, false);
  Noise();
  CompileOurs({}, false);
  TargetAndSettling();

  Fault("wiring: the camera's jitter not handed over", {}, true, [&] { FilterAndHistory(WHOLE, {.no_jitter = true}); });
  Fault("wiring: this frame's camera kept as the last one", {}, true, [&] { FilterAndHistory(WHOLE, {.old_camera = true}); });
  Fault("wiring: the game's own target keeps the unfiltered AO", {{"ao_filter.hlsli", "u_game_ao[pixel] = value;", ""}}, true, [&] { FilterAndHistory(WHOLE, {}); });
  Fault("wiring: a Half texel stands for its block's first pixel", {{"ao_denoise.hlsli", "- odd;", "- odd * 2u;"}}, true, [&] { FilterAndHistory(WHOLE, {}); });
  Fault("formula: the filter's window one texel back", {{"ao_denoise.hlsli", "AO_LOAD(clamp(texel + int2(x, y), 0, view_texels - 1));", "AO_LOAD(clamp(texel + int2(x, y) - 1, 0, view_texels - 1));"}}, true,
        [&] { FilterAndHistory(WHOLE, {}); });
  Fault("noise: the tile turned the wrong way", {NOISE_OUT, {"noise.hlsli", "4u * (pixel.y & 3u) + (pixel.x & 3u)", "4u * (pixel.x & 3u) + (pixel.y & 3u)"}}, false, [&] { Noise(); });
  std::printf("%s: %d failures\n", (failures == 0) ? "ALL PASS" : "FAILED", failures);
  return (failures == 0) ? 0 : 1;
}
