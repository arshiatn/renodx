// Ryse's Torch and Lamp Shadows (rysesonofrome/torch_shadows.hpp, torch_shadows_apply.ps_5_0.hlsl) on the graphics card, the
// header itself with the game's own lighting and caster shaders. The helper is played by the test: it lists each 8 x 8 tile's
// lamps by the helper's rule and gives random bits, and 1 ("lit") wherever that rule sends no ray.
// Bars, set before the first run:
// T1 the list: every lamp with a shadow once, its faces, slices, channels and squares as made, 0 wrong.
// T2 the mask: a traced lamp's slice and channel = 1 - bit exactly, every other value the same bits; 0 wrong; lamps that moved
//    since they were traced: nothing lit without a ray; maps drawn in turns: the same lamps answered every frame. The expected
//    places come from the rules written again here in doubles; a pixel within 1 mm of a rule's edge is no question of either
//    (at most 1 % of all).
// T3 the point light's face: 1,000,000 directions, 0 wrong (two components alike within 1e-6 aside).
// T4 the game's own lighting (0x897232B5, 0x488BF732, 0xCDB59F36 and our two copies): the picture with our mask is the picture with a mask made by
//    hand where the game's shader itself shows that it reads that channel: within 1e-4 of the brightest value.
// T5 planted faults: each makes its test fail.
// T6 row off: nothing past the row's check (every call with no context at all). T9 nothing traced, all lamps new: the same bits.
// T8 the helper's own lamp shader (helper_rays.hpp) over a room with a person behind the camera and a lamp behind a wall: the
//    mask by its real bits and tile lists 0 wrong; each pixel dark or lit as the triangles say in doubles, 0 wrong (a shadow's
//    edge aside: the lamp moved by 1 cm changes the answer; at most 5 %); the person's squares not drawn: the game's mask there.
// T7 casters: each vertex shader of the packs with the lamps' shadow constants, streamed as rt_core does it, lands in the main
//    view (1e-5 of the largest component); each square's middle in its own viewport and no other; a mesh once a frame.
// Arguments: the repository (its built shaders and sources), the folder of the game's dumped csos, 0x488BF732.cs_5_0.cso, the
// packs' cso folder; "time" last: only the pass's GPU time at 3840 x 2160. Only read. "score" alone: T1's score, no card.
#include <windows.h>

#include <d3d11_1.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_torch_score.hpp"
#include "./helper_rays.hpp"
#include "src/games/rysesonofrome/rt_outside_view_uv_gs.h"
#include "src/games/rysesonofrome/tiled_lights_488bf732_cs.h"
#include "src/games/rysesonofrome/tiled_lights_cs.h"
#include "src/games/rysesonofrome/torch_shadows.hpp"
#include "src/games/twwarhammer3/rt_outside_view_gs.h"

namespace torch = rysesonofrome::torch_shadows;
using Microsoft::WRL::ComPtr;
using LightEntry = torch::internal::LightEntry;

// ReShade's exports, for the header's log lines and the constants' copies.
extern "C" __declspec(dllexport) const char* const NAME = "Ryse torch shadows test";
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t*) { return false; }
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
__declspec(dllexport) void ReShadeRegisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeRegisterEventForAddon(void*, reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEventForAddon(void*, reshade::addon_event, void*) {}
}

namespace {

int failures = 0;
bool quiet = false;  // a planted fault's run: its failures are counted apart
int planted_failures = 0;

#define CHECK(condition)                                         \
  do {                                                           \
    if (!(condition)) {                                          \
      if (quiet) {                                               \
        ++planted_failures;                                      \
      } else {                                                   \
        std::printf("FAIL line %d: %s\n", __LINE__, #condition); \
        ++failures;                                              \
      }                                                          \
    }                                                            \
  } while (false)

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

// One part of the test; a crash in it fails it alone.
void Part(void (*run)(const void*), const void* argument, const char* name) {
  __try {
    run(argument);
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    std::printf("FAIL %s: crash 0x%08lx\n", name, GetExceptionCode());
    quiet = false;
    ++failures;
  }
}
template <typename Run>
void Part(const char* name, const Run& run) {
  Part([](const void* argument) { (*static_cast<const Run*>(argument))(); }, &run, name);
}

uint32_t seed = 9001;
float Random(float low = 0.f, float high = 1.f) {
  seed = seed * 1664525u + 1013904223u;
  return low + ((high - low) * static_cast<float>(seed >> 8) / 16777216.f);
}

std::vector<char> ReadFile(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

void Need(HRESULT result, const char* what) {
  if (SUCCEEDED(result)) return;
  std::printf("%s: 0x%08lx\n", what, static_cast<unsigned long>(result));
  throw std::runtime_error(what);
}

struct Texture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> srv;
};

// A texture or (slices > 1, or `array`) an array of them; `pixels`: tightly packed, slice after slice.
Texture MakeTexture(UINT width, UINT height, UINT slices, DXGI_FORMAT format, UINT pixel_bytes, const void* pixels, UINT bind = D3D11_BIND_SHADER_RESOURCE,
                    bool array = false, bool cube = false) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = slices, .Format = format, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind, .MiscFlags = (cube ? UINT{D3D11_RESOURCE_MISC_TEXTURECUBE} : 0u)};
  std::vector<D3D11_SUBRESOURCE_DATA> data(slices);
  for (UINT slice = 0; slice < slices; ++slice) {
    data[slice] = {.pSysMem = static_cast<const uint8_t*>(pixels) + (size_t{slice} * width * height * pixel_bytes), .SysMemPitch = width * pixel_bytes};
  }
  Texture made;
  Need(device->CreateTexture2D(&desc, (pixels != nullptr ? data.data() : nullptr), made.texture.GetAddressOf()), "texture");
  D3D11_SHADER_RESOURCE_VIEW_DESC view = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D};
  view.Texture2D = {.MipLevels = 1};
  if (cube) {
    view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBEARRAY;
    view.TextureCubeArray = {.MipLevels = 1, .NumCubes = slices / 6};
  } else if (array || slices > 1) {
    view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
    view.Texture2DArray = {.MipLevels = 1, .ArraySize = slices};
  }
  Need(device->CreateShaderResourceView(made.texture.Get(), &view, made.srv.GetAddressOf()), "texture view");
  return made;
}

ComPtr<ID3D11Buffer> MakeBuffer(const void* bytes, UINT size, UINT bind, UINT stride = 0) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = size, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind,
                                  .MiscFlags = (stride != 0 ? UINT{D3D11_RESOURCE_MISC_BUFFER_STRUCTURED} : 0u), .StructureByteStride = stride};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = bytes};
  ComPtr<ID3D11Buffer> buffer;
  Need(device->CreateBuffer(&desc, (bytes != nullptr ? &data : nullptr), buffer.GetAddressOf()), "buffer");
  return buffer;
}

// Every slice's bytes, tightly packed.
std::vector<uint8_t> ReadTexture(ID3D11Texture2D* texture, UINT pixel_bytes) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  const UINT slices = desc.ArraySize;
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.MiscFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  Need(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()), "staging");
  context->CopyResource(staging.Get(), texture);
  std::vector<uint8_t> bytes(size_t{desc.Width} * desc.Height * slices * pixel_bytes);
  uint8_t* out = bytes.data();
  for (UINT slice = 0; slice < slices; ++slice) {
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Need(context->Map(staging.Get(), slice, D3D11_MAP_READ, 0, &mapped), "map");
    for (UINT row = 0; row < desc.Height; ++row, out += size_t{desc.Width} * pixel_bytes) {
      std::memcpy(out, static_cast<const uint8_t*>(mapped.pData) + (size_t{row} * mapped.RowPitch), size_t{desc.Width} * pixel_bytes);
    }
    context->Unmap(staging.Get(), slice);
  }
  return bytes;
}

uint16_t Half(float value) {  // 0 to 1, multiples of 1 / 1024 and above: exact enough for a made mask
  if (value <= 0.f) return 0;
  uint32_t bits = 0;
  std::memcpy(&bits, &value, 4);
  const int exponent = static_cast<int>(bits >> 23) - 127 + 15;
  if (exponent <= 0) return 0;
  return static_cast<uint16_t>((exponent << 10) | ((bits >> 13) & 1023u));
}
constexpr uint16_t HALF_ONE = 0x3C00;

using Float3 = std::array<double, 3>;
using Float4 = std::array<float, 4>;
double Dot(const Float3& a, const Float3& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }
Float3 Minus(const Float3& a, const Float3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
double Length(const Float3& a) { return std::sqrt(Dot(a, a)); }

// ---- the made scene: a room 2 km from the world's zero point, z up; sky over its walls, a bumpy stripe, a pillar.
constexpr float FAR_PLANE = 1000.f;
struct Scene {
  UINT width = 0;
  UINT height = 0;
  std::array<float, 32> per_batch = {};
  Float3 camera = {2000.f, -1500.f, 1.7f};
  std::vector<float> depth;       // linear, over the far plane
  std::vector<Float4> positions;  // as 0x52C5E004 writes them
  Texture depth_texture;
  Texture positions_texture;
  ComPtr<ID3D11Buffer> per_batch_buffer;

  [[nodiscard]] const Float4& At(int x, int y) const {
    return positions[(static_cast<size_t>(std::clamp(y, 0, int(height) - 1)) * width) + static_cast<size_t>(std::clamp(x, 0, int(width) - 1))];
  }
};

// The positions texture is wider and higher than the screen, as the bridge's is while the helper upscales.
constexpr UINT BRIDGE_MARGIN = 24;

void UploadPositions(Scene* scene) {
  std::vector<Float4> padded(size_t{scene->width + BRIDGE_MARGIN} * (scene->height + BRIDGE_MARGIN), Float4{7.f, 7.f, 7.f, 7.f});
  for (UINT y = 0; y < scene->height; ++y) {
    std::copy_n(scene->positions.begin() + (size_t{y} * scene->width), scene->width, padded.begin() + (size_t{y} * (scene->width + BRIDGE_MARGIN)));
  }
  scene->positions_texture = MakeTexture(scene->width + BRIDGE_MARGIN, scene->height + BRIDGE_MARGIN, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 16, padded.data());
}

Scene MakeScene(UINT width, UINT height, bool bumps = true) {
  Scene scene = {.width = width, .height = height};
  const float up = std::tan(0.5f * 1.1f) * FAR_PLANE;
  const float right = up * static_cast<float>(width) / static_cast<float>(height);
  const std::array<Float4, 8> batch = {{{-right, FAR_PLANE, up, 0.f},
                                        {-right, FAR_PLANE, -up, 0.f},
                                        {float(scene.camera[0]), float(scene.camera[1]), float(scene.camera[2]), 0.f},
                                        {1.f, 1.f, 1.f, 1.f},
                                        {0.3f, 0.2f, 0.9f, 1.f},
                                        {0.5f, 0.5f, 0.5f, 0.5f},
                                        {right, FAR_PLANE, up, 0.f},
                                        {float(width), float(height), 1.f / float(width), 1.f / float(height)}}};
  std::memcpy(scene.per_batch.data(), batch.data(), sizeof(batch));
  for (UINT y = 0; y < height; ++y) {
    for (UINT x = 0; x < width; ++x) {
      const float u = (float(x) + 0.5f) * batch[7][2];
      const float v = (float(y) + 0.5f) * batch[7][3];
      const Float3 ray = {-right + (u * 2.f * right), FAR_PLANE, up - (v * 2.f * up)};
      double nearest = 1.0;
      const auto plane = [&](int axis, double offset, const std::function<bool(const Float3&)>& inside) {
        const double t = offset / ray[axis];
        if (t > 0.0 && t < nearest && inside({ray[0] * t, ray[1] * t, ray[2] * t})) nearest = t;
      };
      plane(2, -1.7, [](const Float3& p) { return p[1] < 14.0; });                                         // the floor
      plane(1, 14.0, [](const Float3& p) { return p[2] < 3.5; });                                          // the far wall
      plane(0, -5.0, [](const Float3& p) { return p[1] < 14.0 && p[2] < 3.5; });                           // the left wall
      plane(0, 6.0, [](const Float3& p) { return p[1] < 14.0 && p[2] < 2.0; });                            // the right one
      plane(1, 6.0, [](const Float3& p) { return p[0] > 0.8 && p[0] < 1.6; });                             // a pillar's front
      plane(0, 0.8, [](const Float3& p) { return p[1] > 6.0 && p[1] < 6.8; });                             // and its side
      if (bumps && nearest < 1.0 && x > width / 3 && x < width / 2) nearest *= 1.0 + (0.02 * Random(-1.f, 1.f));  // bumps
      const float depth = static_cast<float>(nearest);
      scene.depth.push_back(depth);
      if (!(depth > 0.f && depth < 0.999f)) {
        scene.positions.push_back({});
        continue;
      }
      std::array<float, 3> from_camera = {};
      for (size_t axis = 0; axis < 3; ++axis) {
        from_camera[axis] = (batch[0][axis] + (u * (batch[6][axis] - batch[0][axis])) + (v * (batch[1][axis] - batch[0][axis]))) * depth;
      }
      scene.positions.push_back({batch[2][0] + from_camera[0], batch[2][1] + from_camera[1], batch[2][2] + from_camera[2],
                                 std::sqrt((from_camera[0] * from_camera[0]) + (from_camera[1] * from_camera[1]) + (from_camera[2] * from_camera[2]))});
    }
  }
  scene.depth_texture = MakeTexture(width, height, 1, DXGI_FORMAT_R32_FLOAT, 4, scene.depth.data());
  scene.per_batch_buffer = MakeBuffer(scene.per_batch.data(), sizeof(scene.per_batch), D3D11_BIND_CONSTANT_BUFFER);
  UploadPositions(&scene);
  return scene;
}

// ---- the made light list
struct LightList {
  std::vector<uint8_t> cull;
  std::vector<LightEntry> shade;

  void Add(const LightEntry& entry) {
    std::vector<uint8_t> bytes(torch_cull_stride, 0);
    const uint32_t volume_type = 1;
    const std::array<float, 2> bounds = {0.f, 1.f};
    const Float4 sphere = {0.5f, 0.5f, 0.5f, 1e6f};
    std::memcpy(bytes.data(), &volume_type, 4);
    std::memcpy(bytes.data() + 8, bounds.data(), 8);
    std::memcpy(bytes.data() + 16, sphere.data(), 16);
    cull.insert(cull.end(), bytes.begin(), bytes.end());
    shade.push_back(entry);
  }
  // The game's arrays: `entries` of them, empty past the lights, garbage in the shading data there (never read).
  [[nodiscard]] LightList Padded(uint32_t entries) const {
    LightList padded = *this;
    padded.cull.resize(size_t{entries} * torch_cull_stride, 0);
    LightEntry garbage = {};
    garbage.type = torch::internal::POINT_LIGHT_FACE;
    garbage.place_reach = {1.f, 2.f, 3.f, 4.f};
    padded.shade.resize(entries, garbage);
    return padded;
  }
  static constexpr size_t torch_cull_stride = 0x50;
};

// The face directions of the game's rule (d = lamp - pixel): face 0 lights what lies in +x (d.x < 0), 1 in -x, ...
constexpr std::array<std::array<double, 3>, 6> FACE_AXES = {{{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}}};

// The world to a square of the atlas: a view from `place` along `axis`, `half_tangent` wide each way; rows for (x, y, z, 1).
std::array<Float4, 4> SquareMatrix(const Float3& place, const Float3& axis, double half_tangent, const std::array<double, 4>& square, double atlas) {
  const Float3 side = (std::abs(axis[2]) < 0.9) ? Float3{-axis[1], axis[0], 0.0} : Float3{1.0, 0.0, 0.0};
  const double side_length = Length(side);
  const Float3 x_axis = {side[0] / side_length, side[1] / side_length, side[2] / side_length};
  const Float3 y_axis = {(axis[1] * x_axis[2]) - (axis[2] * x_axis[1]), (axis[2] * x_axis[0]) - (axis[0] * x_axis[2]), (axis[0] * x_axis[1]) - (axis[1] * x_axis[0])};
  const double scale_x = square[2] / atlas;
  const double scale_y = square[3] / atlas;
  std::array<Float4, 4> rows = {};
  double x_offset = 0.0;
  double y_offset = 0.0;
  double z_offset = 0.0;
  for (size_t column = 0; column < 3; ++column) {
    // u = left + size (0.5 + 0.5 x / (w tan)), times w.
    const double x_row = (0.5 * scale_x * x_axis[column] / half_tangent) + (((square[0] / atlas) + (0.5 * scale_x)) * axis[column]);
    const double y_row = (-0.5 * scale_y * y_axis[column] / half_tangent) + (((square[1] / atlas) + (0.5 * scale_y)) * axis[column]);
    rows[0][column] = float(x_row);
    rows[1][column] = float(y_row);
    rows[2][column] = float(axis[column]);
    rows[3][column] = float(axis[column]);
    x_offset -= x_row * place[column];
    y_offset -= y_row * place[column];
    z_offset -= axis[column] * place[column];
  }
  rows[0][3] = float(x_offset);
  rows[1][3] = float(y_offset);
  rows[2][3] = float(z_offset - 0.1);
  rows[3][3] = float(z_offset);
  return rows;
}

// A lamp's entries: a point light with the faces in `faces` (bits) or a projector along `axis`.
struct MadeLamp {
  uint32_t type = torch::internal::POINT_LIGHT_FACE;
  uint32_t faces = 0x3F;
  Float3 place = {};
  float reach = 6.f;
  Float3 axis = {0.0, 0.0, -1.0};
  double half_tangent = 0.8;
  std::array<uint32_t, 6> mask_places = {};  // slice x 4 + channel
  std::array<uint32_t, 6> squares = {};      // in the atlas's grid
  bool clipped = false;                      // a clip volume: the half of its reach with x under its place
  bool shadowed = true;                      // a projector's
  Float4 colour = {3.f, 2.f, 1.f, 1.f};
};

constexpr UINT ATLAS = 4096;
constexpr UINT SQUARE = 256;

std::array<double, 4> SquareRect(uint32_t square, UINT atlas = ATLAS, UINT size = SQUARE) {
  const UINT a_row = atlas / size;
  return {double((square % a_row) * size), double((square / a_row) * size), double(size), double(size)};
}

std::vector<LightEntry> Entries(const MadeLamp& lamp, const Float3& camera, UINT atlas = ATLAS, UINT size = SQUARE) {
  std::vector<LightEntry> entries;
  for (uint32_t face = 0; face < 6; ++face) {
    const bool point_light = lamp.type == torch::internal::POINT_LIGHT_FACE;
    if (point_light ? ((lamp.faces >> face) & 1u) == 0 : face != 0) continue;
    LightEntry entry = {.type = lamp.type, .face = (point_light ? face : 0u), .mask_slice = lamp.mask_places[face] / 4,
                        .place_reach = {float(lamp.place[0]), float(lamp.place[1]), float(lamp.place[2]), lamp.reach}, .bulb_size = 0.2f,
                        .shadow_parameters = {lamp.shadowed ? 1.f : 0.f, 0.f}, .colour = lamp.colour};
    entry.mask_channel[lamp.mask_places[face] % 4] = 1.f;
    if (lamp.clipped) {
      // World to 0-1 over [place - 2 reach, place] in x, [place - reach, place + reach] in y and z.
      const double scale = 1.0 / (2.0 * lamp.reach);
      entry.clip_volume[0] = {float(scale), 0.f, 0.f, float(1.0 - (lamp.place[0] * scale))};
      entry.clip_volume[1] = {0.f, float(scale), 0.f, float(0.5 - (lamp.place[1] * scale))};
      entry.clip_volume[2] = {0.f, 0.f, float(scale), float(0.5 - (lamp.place[2] * scale))};
    }
    const Float3 axis = point_light ? FACE_AXES[face] : lamp.axis;
    entry.shadow = SquareMatrix(lamp.place, axis, (point_light ? 1.05 : lamp.half_tangent), SquareRect(lamp.squares[face], atlas, size), atlas);
    // The projector's rows take a place from the camera, 0-1 over its own picture.
    entry.projector = SquareMatrix(Minus(lamp.place, camera), axis, lamp.half_tangent, {0.0, 0.0, 1.0, 1.0}, 1.0);
    entries.push_back(entry);
  }
  return entries;
}

// ---- the helper, played: its lamps (`sent`), each tile's list, each pixel's bits (`bit`: a reached lamp's; else 1).
struct PlayedHelper {
  Texture lit_bits;
  ComPtr<ID3D11Buffer> light_list;
  torch::Traced traced;
  std::vector<uint32_t> tiles;   // 8 words a tile
  std::vector<uint32_t> bits;    // a word a pixel
  [[nodiscard]] uint32_t ListLight(const Scene& scene, UINT x, UINT y, uint32_t slot) const {
    const size_t tile = (size_t{y / 8} * ((scene.width + 7) / 8)) + (x / 8);
    return (tiles[(tile * 8) + (slot / 4)] >> ((slot % 4) * 8)) & 0xFFu;
  }
};

struct Surface {
  Float3 position = {};
  Float3 normal = {};
  bool planar = false;
  double planar_edge = 1.0;  // how near its planar test came to the limit
  double offset = 0.0;       // how far off it the rays start
};

// The helper's surface (rt_surface_normal.hlsli, rt_scene.hlsli PlanarOf, SurfaceOffset) in doubles, `share` its planar limit. The
// camera looks along y (MakeScene). Of two sides that miss nearly alike a float may take the other: where that turns the normal, the
// pixel is at a rule's edge.
Surface SurfaceAt(const Scene& scene, UINT x, UINT y, double share) {
  const auto place = [&](int px, int py) {
    const auto& p = scene.At(px, py);
    return Float3{p[0], p[1], p[2]};
  };
  const int px = int(x);
  const int py = int(y);
  const auto& here = scene.At(px, py);
  Surface surface = {.position = place(px, py), .offset = 0.0029994224 + (double(here[3]) * 0.001)};
  // The way along the picture's axis, and the way a float may take instead (the same but where two sides miss nearly alike).
  const auto along = [&](int dx, int dy, const Float3& screen_axis) -> std::array<Float3, 2> {
    const auto there = [&](int steps) {
      const int at_x = px + (steps * dx);
      const int at_y = py + (steps * dy);
      return at_x >= 0 && at_y >= 0 && at_x < int(scene.width) && at_y < int(scene.height) && scene.At(at_x, at_y)[3] > 0.f;
    };
    const auto inverse_depth = [&](int steps) { return 1.0 / (place(px + (steps * dx), py + (steps * dy))[1] - scene.camera[1]); };
    const auto miss = [&](int side) {
      return (there(side) && there(2 * side)) ? std::abs((2.0 * inverse_depth(side)) - inverse_depth(2 * side) - inverse_depth(0)) : 1e30;
    };
    const double before = miss(-1);
    const double after = miss(1);
    const double gap = std::abs(after - before);
    const bool no_side = before >= 1e30 && after >= 1e30;
    const bool alike = !no_side && gap > 0.0 && gap < 1e-6 * inverse_depth(0);
    const auto forward = [&] { return Minus(place(px + dx, py + dy), surface.position); };
    const auto backward = [&] { return Minus(surface.position, place(px - dx, py - dy)); };
    if (no_side ? there(1) : (after <= before)) return {forward(), alike ? backward() : forward()};
    if (!no_side || there(-1)) return {backward(), alike ? forward() : backward()};
    return {screen_axis, screen_axis};
  };
  const auto ways_x = along(1, 0, {1.0, 0.0, 0.0});
  const auto ways_y = along(0, 1, {0.0, 0.0, 1.0});
  const Float3 to_camera = Minus(scene.camera, surface.position);
  const auto normal_of = [&](const Float3& along_x, const Float3& along_y) {
    Float3 normal = {(along_y[1] * along_x[2]) - (along_y[2] * along_x[1]), (along_y[2] * along_x[0]) - (along_y[0] * along_x[2]),
                     (along_y[0] * along_x[1]) - (along_y[1] * along_x[0])};
    const double length = Length(normal);
    const Float3 fallback = {to_camera[0] / Length(to_camera), to_camera[1] / Length(to_camera), to_camera[2] / Length(to_camera)};
    normal = (length > 0.0) ? Float3{normal[0] / length, normal[1] / length, normal[2] / length} : fallback;
    return (Dot(normal, to_camera) < 0.0) ? Float3{-normal[0], -normal[1], -normal[2]} : normal;
  };
  const Float3 normal = normal_of(ways_x[0], ways_y[0]);
  surface.normal = normal;
  for (const auto& [x_way, y_way] : {std::pair{1, 0}, std::pair{0, 1}, std::pair{1, 1}}) {
    if (Length(Minus(normal_of(ways_x[x_way], ways_y[y_way]), normal)) > 1e-3) surface.planar_edge = 0.0;
  }
  surface.planar = true;
  for (const auto& [dx, dy] : {std::pair{-1, 0}, std::pair{1, 0}, std::pair{0, -1}, std::pair{0, 1}}) {
    if (scene.At(px + dx, py + dy)[3] <= 0.f) {
      surface.planar = false;
      continue;
    }
    const Float3 to_side = Minus(place(px + dx, py + dy), surface.position);
    const double off = std::abs(Dot(to_side, normal)) - (share * Length(to_side));
    surface.planar_edge = std::min(surface.planar_edge, std::abs(off) / std::max(Length(to_side), 1e-9));
    if (off > 0.0) surface.planar = false;
  }
  return surface;
}

// The mask texture's texels (rt_local_lights.hlsli): `width` a row, the tiles' lists from row `scene.height + BRIDGE_MARGIN` down.
void UploadHelper(const Scene& scene, const std::vector<Float4>& sent, UINT width, const std::vector<uint32_t>& texels, PlayedHelper* helper) {
  helper->lit_bits = MakeTexture(width, UINT(texels.size() / width), 1, DXGI_FORMAT_R32_UINT, 4, texels.data());
  std::vector<Float4> constants(257);
  std::ranges::copy(sent, constants.begin());
  const std::array<uint32_t, 4> count = {uint32_t(sent.size()), 0, scene.height + BRIDGE_MARGIN, 0};
  std::memcpy(&constants[128], count.data(), 16);
  helper->light_list = MakeBuffer(constants.data(), UINT(constants.size() * 16), D3D11_BIND_CONSTANT_BUFFER);
  helper->traced = {.positions = scene.positions_texture.srv.Get(), .lit_bits = helper->lit_bits.srv.Get(), .light_list = helper->light_list.Get(),
                    .lamps = sent, .render_size = {scene.width, scene.height}};
}

// Where the helper's rays from a surface start (rt_scene.hlsli RayOrigin).
Float3 RayStart(const Scene& scene, const Surface& surface) {
  Float3 start = surface.position;
  const Float3 to_camera = Minus(scene.camera, surface.position);
  for (size_t axis = 0; axis < 3; ++axis) start[axis] += (surface.planar ? surface.normal[axis] : to_camera[axis] / Length(to_camera)) * surface.offset;
  return start;
}

PlayedHelper PlayHelper(const Scene& scene, const std::vector<Float4>& sent, const std::function<bool(UINT, UINT, uint32_t)>& bit) {
  PlayedHelper helper;
  const UINT columns = (scene.width + 7) / 8;
  const UINT rows = (scene.height + 7) / 8;
  helper.tiles.assign(size_t{columns} * rows * 8, 0xFFFFFFFFu);
  helper.bits.assign(size_t{scene.width} * scene.height, 0xFFFFFFFFu);
  std::vector<std::array<uint32_t, 4>> reached(size_t{scene.width} * scene.height);
  for (UINT y = 0; y < scene.height; ++y) {
    for (UINT x = 0; x < scene.width; ++x) {
      if (scene.At(int(x), int(y))[3] <= 0.f) continue;
      const Surface surface = SurfaceAt(scene, x, y, 0.2);
      const Float3 start = RayStart(scene, surface);
      for (uint32_t light = 0; light < sent.size(); ++light) {
        const Float3 to_light = Minus({sent[light][0], sent[light][1], sent[light][2]}, start);
        if (Length(to_light) < sent[light][3] && (!surface.planar || Dot(to_light, surface.normal) > 0.0)) {
          reached[(size_t{y} * scene.width) + x][light / 32] |= 1u << (light % 32);
        }
      }
    }
  }
  for (UINT tile_y = 0; tile_y < rows; ++tile_y) {
    for (UINT tile_x = 0; tile_x < columns; ++tile_x) {
      std::array<uint32_t, 4> any = {};
      for (UINT y = tile_y * 8; y < std::min((tile_y + 1) * 8, scene.height); ++y) {
        for (UINT x = tile_x * 8; x < std::min((tile_x + 1) * 8, scene.width); ++x) {
          for (size_t word = 0; word < 4; ++word) any[word] |= reached[(size_t{y} * scene.width) + x][word];
        }
      }
      uint32_t slot = 0;
      for (uint32_t light = 0; light < sent.size() && slot < 32; ++light) {
        if (((any[light / 32] >> (light % 32)) & 1u) == 0) continue;
        uint32_t& word = helper.tiles[(((size_t{tile_y} * columns) + tile_x) * 8) + (slot / 4)];
        word = (word & ~(0xFFu << ((slot % 4) * 8))) | (light << ((slot % 4) * 8));
        for (UINT y = tile_y * 8; y < std::min((tile_y + 1) * 8, scene.height); ++y) {
          for (UINT x = tile_x * 8; x < std::min((tile_x + 1) * 8, scene.width); ++x) {
            const size_t pixel = (size_t{y} * scene.width) + x;
            if (((reached[pixel][light / 32] >> (light % 32)) & 1u) != 0 && !bit(x, y, light)) helper.bits[pixel] &= ~(1u << slot);
          }
        }
        ++slot;
      }
    }
  }
  // The mask texture: the pixels, then from the tiles' row two rows a tile (rt_local_lights.hlsli).
  const UINT texture_width = std::max(scene.width + BRIDGE_MARGIN, columns * 4);
  const UINT tile_row = scene.height + BRIDGE_MARGIN;
  std::vector<uint32_t> texels(size_t{texture_width} * (tile_row + (rows * 2)), 0x5A5A5A5Au);
  for (UINT y = 0; y < scene.height; ++y) {
    std::copy_n(helper.bits.begin() + (size_t{y} * scene.width), scene.width, texels.begin() + (size_t{y} * texture_width));
  }
  for (UINT tile_y = 0; tile_y < rows; ++tile_y) {
    for (UINT tile_x = 0; tile_x < columns; ++tile_x) {
      for (UINT word = 0; word < 8; ++word) {
        texels[(size_t{tile_row + (tile_y * 2) + (word >> 2)} * texture_width) + (tile_x * 4) + (word & 3)] = helper.tiles[(((size_t{tile_y} * columns) + tile_x) * 8) + word];
      }
    }
  }
  UploadHelper(scene, sent, texture_width, texels, &helper);
  return helper;
}

constexpr std::array<float, 3> NO_VIEW = {};  // NoteLights' forward not known: no lamp counts as behind the camera

// ---- a frame of the add-on: the list noted, the squares drawn the frame after, the list again. What the helper is sent.
struct Atlas {
  Texture texture;
  UINT size = ATLAS;
};
Atlas MakeAtlas(UINT size) {
  return {.texture = MakeTexture(size, size, 1, DXGI_FORMAT_R8_UNORM, 1, nullptr, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET), .size = size};
}

constexpr uint32_t CASTER_SHADER = 0x2E6EDF89;

void SetSquare(const std::array<double, 4>& rect) {
  const D3D11_VIEWPORT viewport = {.TopLeftX = float(rect[0]), .TopLeftY = float(rect[1]), .Width = float(rect[2]), .Height = float(rect[3]), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
}

std::vector<Float4> NoteFrames(const std::vector<MadeLamp>& lamps, const LightList& list, const Scene& scene, uint32_t row, const Atlas& atlas,
                               const std::set<uint32_t>& undrawn = {}, uint32_t most_entries = 0) {
  const LightList padded = list.Padded(std::max<uint32_t>(uint32_t(list.shade.size()) + 1, 255));
  const uint32_t limit = (most_entries != 0 ? most_entries : uint32_t(padded.shade.size()));
  const std::array<float, 3> camera = {float(scene.camera[0]), float(scene.camera[1]), float(scene.camera[2])};
  const auto note = [&] {
    std::vector<Float4> sent;
    for (const auto& lamp : torch::NoteLights(padded.cull.data(), LightList::torch_cull_stride, reinterpret_cast<const uint8_t*>(padded.shade.data()), limit, camera, NO_VIEW)) {
      if (std::ranges::find(sent, lamp.place_reach) == sent.end()) sent.push_back(lamp.place_reach);  // as rt_core's AddLocalLight
    }
    return sent;
  };
  torch::SetLamps(0);
  torch::SetLamps(row);
  std::vector<Float4> sent = note();
  for (int frame = 0; frame < 2; ++frame) {  // a face is the rays' once its map was drawn whole two frames in a row
    torch::internal::state.atlases = {reinterpret_cast<uintptr_t>(atlas.texture.texture.Get())};
    torch::SetLamps(row);
    CHECK(torch::IsAtlas(reinterpret_cast<uintptr_t>(atlas.texture.texture.Get())));
    for (const MadeLamp& lamp : lamps) {
      for (uint32_t face = 0; face < 6; ++face) {
        const bool point_light = lamp.type == torch::internal::POINT_LIGHT_FACE;
        if (point_light ? ((lamp.faces >> face) & 1u) == 0 : face != 0) continue;
        if (undrawn.contains(lamp.squares[face])) continue;
        SetSquare(SquareRect(lamp.squares[face], atlas.size));
        CHECK(!torch::TakeCaster(context.Get(), atlas.texture.texture.Get(), torch::internal::CLEARING_VERTEX_SHADER, false, true));
      }
    }
    note();
  }
  return sent;
}

// ---- the expected mask
struct Wanted {
  std::vector<int8_t> values;  // slice, pixel, channel: -1 the game's, 0 lit, 1 dark, 2 at a rule's edge
  std::vector<float> edge_distances;  // each value's: how near a rule's edge its lamps came (metres)
  size_t written = 0;
  size_t edges = 0;
  size_t turned_away = 0;
};

// Where the game's lighting takes a pixel (0x897232B5: the frustum's corners at x / width, y / height, no half pixel).
Float3 GamePlace(const Scene& scene, UINT x, UINT y) {
  const double u = double(x) / scene.width;
  const double v = double(y) / scene.height;
  const double depth = scene.depth[(size_t{y} * scene.width) + x];
  Float3 place = scene.camera;
  for (size_t axis = 0; axis < 3; ++axis) {
    place[axis] += (((1.0 - u - v) * scene.per_batch[axis]) + (v * scene.per_batch[4 + axis]) + (u * scene.per_batch[24 + axis])) * depth;
  }
  return place;
}

Wanted WantedMask(const Scene& scene, const std::vector<MadeLamp>& lamps, const PlayedHelper& helper, UINT slices, const std::set<uint32_t>& undrawn = {}) {
  Wanted wanted;
  const size_t pixels = size_t{scene.width} * scene.height;
  wanted.values.assign(pixels * slices * 4, -1);
  wanted.edge_distances.assign(pixels * slices * 4, 1e9f);
  std::vector<double> shares(pixels * slices * 4, 1e9);
  for (UINT y = 0; y < scene.height; ++y) {
    for (UINT x = 0; x < scene.width; ++x) {
      const size_t pixel = (size_t{y} * scene.width) + x;
      if (scene.positions[pixel][3] <= 0.f) continue;
      const Surface surface = SurfaceAt(scene, x, y, 0.202);
      for (const MadeLamp& lamp : lamps) {
        if (!lamp.shadowed) continue;
        // Its place in the tile's list.
        uint32_t slot = 0;
        for (; slot < 32; ++slot) {
          const uint32_t light = helper.ListLight(scene, x, y, slot);
          if (light >= helper.traced.lamps.size()) {
            slot = 32;
            break;
          }
          const auto& listed = helper.traced.lamps[light];
          if (listed == Float4{float(lamp.place[0]), float(lamp.place[1]), float(lamp.place[2]), lamp.reach}) break;
        }
        if (slot >= 32) continue;
        const Float3 to_lamp = Minus({float(lamp.place[0]), float(lamp.place[1]), float(lamp.place[2])}, surface.position);
        const double distance = Length(to_lamp);
        double edge = surface.planar_edge;
        const auto rule = [&](double inside) {  // > 0 passes
          edge = std::min(edge, std::abs(inside));
          return inside > 0.0;
        };
        if (!rule(lamp.reach - distance - surface.offset)) continue;
        const double facing = Dot(surface.normal, to_lamp) - surface.offset - (0.02 * distance);
        const bool away = surface.planar && !rule(facing);
        const Float3 game_way = Minus({float(lamp.place[0]), float(lamp.place[1]), float(lamp.place[2])}, GamePlace(scene, x, y));
        bool inside = true;
        uint32_t face = 0;
        if (lamp.clipped) {
          inside = rule(game_way[0]) && rule((2.0 * lamp.reach) - game_way[0]) && rule(lamp.reach - std::abs(game_way[1])) && rule(lamp.reach - std::abs(game_way[2]));
        }
        if (inside && lamp.type == torch::internal::PROJECTOR) {
          // The cone: along the axis, both other directions within its tangent.
          const Float3 from_lamp = {-game_way[0], -game_way[1], -game_way[2]};
          const double along = Dot(from_lamp, lamp.axis);
          const Float3 side = (std::abs(lamp.axis[2]) < 0.9) ? Float3{-lamp.axis[1], lamp.axis[0], 0.0} : Float3{1.0, 0.0, 0.0};
          const Float3 x_axis = {side[0] / Length(side), side[1] / Length(side), side[2] / Length(side)};
          const Float3 y_axis = {(lamp.axis[1] * x_axis[2]) - (lamp.axis[2] * x_axis[1]), (lamp.axis[2] * x_axis[0]) - (lamp.axis[0] * x_axis[2]),
                                 (lamp.axis[0] * x_axis[1]) - (lamp.axis[1] * x_axis[0])};
          inside = rule(along) && rule((lamp.half_tangent * along) - std::abs(Dot(from_lamp, x_axis))) && rule((lamp.half_tangent * along) - std::abs(Dot(from_lamp, y_axis)));
        } else if (inside) {
          const Float3 size = {std::abs(game_way[0]), std::abs(game_way[1]), std::abs(game_way[2])};
          size_t largest = 2;
          if (size[1] < size[0]) {
            largest = (size[2] < size[0]) ? 0 : 2;
          } else {
            largest = (size[2] < size[1]) ? 1 : 2;
          }
          for (size_t axis = 0; axis < 3; ++axis) {
            if (axis != largest) edge = std::min(edge, std::abs(size[axis] - size[largest]));
          }
          face = uint32_t(largest * 2) + (game_way[largest] < 0.0 ? 0u : 1u);
          inside = ((lamp.faces >> face) & 1u) != 0;
        }
        const uint32_t place = lamp.mask_places[face];
        if (place / 4 >= slices || undrawn.contains(lamp.squares[face])) continue;
        const size_t value = (((size_t{place / 4} * pixels) + pixel) * 4) + (place % 4);
        wanted.edge_distances[value] = std::min(wanted.edge_distances[value], float(edge));
        if (edge < 1e-3) {
          if (wanted.values[value] != 2) ++wanted.edges;
          wanted.values[value] = 2;
          continue;
        }
        if (inside && away) ++wanted.turned_away;
        if (!inside || away || wanted.values[value] == 2) continue;
        const double share = distance / lamp.reach;
        if (std::abs(share - shares[value]) < 1e-5) {
          wanted.values[value] = 2;
          continue;
        }
        if (share > shares[value]) continue;
        shares[value] = share;
        if (wanted.values[value] < 0) ++wanted.written;
        wanted.values[value] = int8_t(((helper.bits[pixel] >> slot) & 1u) ? 0 : 1);
      }
    }
  }
  return wanted;
}

struct Mask {
  Texture texture;
  std::vector<uint16_t> game;  // slice, pixel, channel
};
Mask MakeMask(UINT width, UINT height, UINT slices) {
  Mask mask;
  mask.game.resize(size_t{width} * height * slices * 4);
  for (auto& value : mask.game) value = Half(std::round(Random() * 255.f) / 255.f);
  mask.texture = MakeTexture(width, height, slices, DXGI_FORMAT_R16G16B16A16_FLOAT, 8, mask.game.data(), D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, true);
  return mask;
}
std::vector<uint16_t> ReadMask(const Mask& mask) {
  const auto bytes = ReadTexture(mask.texture.texture.Get(), 8);
  std::vector<uint16_t> values(bytes.size() / 2);
  std::memcpy(values.data(), bytes.data(), bytes.size());
  return values;
}

// Apply as the add-on calls it: the lighting's mask and constants bound for the compute shader.
bool ApplyTo(const Mask& mask, const Scene& scene, const torch::Traced& traced) {
  ID3D11ShaderResourceView* view = mask.texture.srv.Get();
  context->CSSetShaderResources(4, 1, &view);
  context->CSSetConstantBuffers(0, 1, scene.per_batch_buffer.GetAddressOf());
  const bool applied = torch::Apply(context.Get(), traced);
  ComPtr<ID3D11ShaderResourceView> after;
  context->CSGetShaderResources(4, 1, after.GetAddressOf());
  CHECK(after.Get() == view);  // the game's state is back
  ID3D11ShaderResourceView* none = nullptr;
  context->CSSetShaderResources(4, 1, &none);
  return applied;
}

size_t WrongValues(const std::vector<uint16_t>& got, const Mask& mask, const Wanted& wanted) {
  size_t wrong = 0;
  std::array<size_t, 3> by_kind = {};  // written where the game's should stay, not written, the other answer
  for (size_t index = 0; index < got.size(); ++index) {
    const int8_t want = wanted.values[index];
    const bool as_the_game = got[index] == mask.game[index];
    if (want == 2 ? (as_the_game || got[index] == 0 || got[index] == HALF_ONE)
                  : got[index] == (want < 0 ? mask.game[index] : (want == 0 ? uint16_t{0} : HALF_ONE))) {
      continue;
    }
    ++by_kind[want < 0 ? 0 : (as_the_game ? 1 : 2)];
    if (++wrong > 4 || quiet) continue;
    D3D11_TEXTURE2D_DESC desc = {};
    mask.texture.texture->GetDesc(&desc);
    const size_t pixels = size_t{desc.Width} * desc.Height;
    const size_t pixel = (index / 4) % pixels;
    std::printf("    wrong: slice %zu channel %zu at %zu, %zu: 0x%04x for %d (the game's 0x%04x), %.3g m from a rule's edge\n", index / 4 / pixels, index % 4, pixel % desc.Width,
                pixel / desc.Width, got[index], int(want), mask.game[index], wanted.edge_distances[index]);
  }
  if (wrong != 0 && !quiet) std::printf("    %zu written on the game's, %zu not written, %zu the other answer\n", by_kind[0], by_kind[1], by_kind[2]);
  return wrong;
}

// 26 lamps in the room: point lights with 6 and with 4 faces, projectors; clip volumes; places shared on purpose (two lamps on
// one channel, a projector and a point light at one place, two half-rooms on one channel).
// `crowded`: point lights that all reach through the room, on five channels: each held by many in turn, also from the second row of a tile's list.
std::vector<MadeLamp> RoomLamps(const Scene& scene, UINT slices, bool crowded = false) {
  std::vector<MadeLamp> lamps;
  uint32_t square = 0;
  uint32_t mask_place = 1;  // 0: the sun's
  const auto next_place = [&] {
    const uint32_t place = mask_place;
    mask_place = (mask_place + 1) % (slices * 4);
    if (mask_place == 0) mask_place = 1;
    return place;
  };
  for (int index = 0; index < 26; ++index) {
    MadeLamp lamp;
    lamp.place = {scene.camera[0] + Random(-4.8f, 5.5f), scene.camera[1] + Random(2.f, 13.5f), Random(0.2f, 3.2f)};
    lamp.reach = Random(1.5f, 7.f) + (crowded ? 12.f : 0.f);
    lamp.colour = {Random(0.5f, 4.f), Random(0.5f, 4.f), Random(0.5f, 4.f), 1.f};
    if (index % 3 == 1 && !crowded) {
      lamp.type = torch::internal::PROJECTOR;
      const Float3 axis = {Random(-1.f, 1.f), Random(-1.f, 1.f), Random(-1.f, 0.2f)};
      lamp.axis = {axis[0] / Length(axis), axis[1] / Length(axis), axis[2] / Length(axis)};
      lamp.half_tangent = Random(0.4f, 1.2f);
    } else if (index % 4 == 2) {
      lamp.faces = 0b101101;
    }
    if (index == 5) lamp.place = lamps[4].place;
    if (index == 5) lamp.reach = lamps[4].reach;
    lamp.clipped = index == 6 || index == 7;
    const uint32_t shared = next_place();  // the game gives a point light's faces one channel or several
    for (uint32_t face = 0; face < 6; ++face) {
      lamp.mask_places[face] = (index % 2 == 0) ? shared : next_place();
      lamp.squares[face] = square++;
    }
    if (index == 9) lamp.mask_places = lamps[8].mask_places;
    if (crowded) lamp.mask_places.fill(1 + (uint32_t(index) % 5));
    lamps.push_back(lamp);
  }
  return lamps;
}

LightList ListOf(const std::vector<MadeLamp>& lamps, const Scene& scene) {
  LightList list;
  LightEntry sun = {.type = 8, .shadow_parameters = {1.f, 0.f}};
  sun.mask_channel[0] = 1.f;
  LightEntry probe = {.type = 1, .place_reach = {1.f, 2.f, 3.f, 100.f}};
  LightEntry plain = {.type = 2, .place_reach = {float(scene.camera[0]), float(scene.camera[1]), 1.f, 5.f}, .colour = {1.f, 1.f, 1.f, 1.f}};
  list.Add(probe);
  list.Add(plain);
  for (const MadeLamp& lamp : lamps) {
    for (const LightEntry& entry : Entries(lamp, scene.camera)) list.Add(entry);
  }
  list.Add(sun);
  return list;
}

// ---- T1: NVIDIA's score (her Godot fork 49a825d, render_raytracing.cpp:5443-5530, :5258-5267), its answers written out, as tw_light_records' for the
// rays: of two lamps and a row of one the second is taken when it is 2 % brighter than what makes both equal, the first when it is 2 % darker.
// run.ps1 -Fault changes one place of the header's formula: this row must fail.
void TestScore() {
  constexpr std::array<float, 3> FORWARD = {0.48f, -0.6f, 0.64f};
  constexpr std::array<float, 3> CAMERA = {8.f, 2.f, -4.f};
  size_t asked = 0;
  size_t wrong = 0;
  const auto lamp_at = [&](float ahead, const std::array<float, 3>& colour, float strength) {
    LightEntry entry = {.type = torch::internal::PROJECTOR, .place_reach = {0.f, 0.f, 0.f, 10.f}, .colour = {0.f, 0.f, 0.f, 1.f}};
    entry.shadow_parameters[0] = 1.f;
    for (size_t axis = 0; axis < 3; ++axis) {
      entry.place_reach[axis] = CAMERA[axis] + (FORWARD[axis] * ahead);
      entry.colour[axis] = colour[axis] * strength;
    }
    return entry;
  };
  for (const auto& pair : tw_torch_score::PAIRS) {
    for (const float share : tw_torch_score::SHARES) {
      std::array<LightEntry, 2> entries = {lamp_at(pair.first_ahead, pair.first_colour, 1.f), lamp_at(pair.second_ahead, pair.second_colour, pair.equal * share)};
      const Float4 meant = entries[share > 1.f ? 1 : 0].place_reach;
      for (int turned = 0; turned < 2; ++turned) {
        LightList list;
        for (const LightEntry& entry : entries) list.Add(entry);
        const LightList padded = list.Padded(255);
        torch::SetLamps(0);  // no lamp chosen before
        torch::SetLamps(1);
        const auto sent = torch::NoteLights(padded.cull.data(), LightList::torch_cull_stride, reinterpret_cast<const uint8_t*>(padded.shade.data()), 255, CAMERA, FORWARD);
        ++asked;
        if (sent.size() != 1 || sent[0].place_reach != meant) {
          ++wrong;
          std::printf("  score: %s x %.2f: another lamp\n", pair.name, share);
        }
        std::ranges::reverse(entries);
      }
    }
  }
  std::printf("  score: %zu picks of one of two lamps, %zu wrong\n", asked, wrong);
  CHECK(asked == 36 && wrong == 0);
}

void TestList(const Scene& scene) {
  std::printf("T1 the list\n");
  TestScore();
  // `count` lamps in a circle: alternately point lights with six and four faces, projectors with a shadow and without.
  const auto circle = [&](int count, bool point_lights_only) {
    std::vector<MadeLamp> lamps;
    for (int index = 0; index < count; ++index) {
      MadeLamp lamp;
      lamp.place = {scene.camera[0] + (30.0 * std::cos(index)), scene.camera[1] + (30.0 * std::sin(index)), 2.0 + (0.01 * index)};
      lamp.colour = {1.f + (0.01f * float(index)), 0.5f, 0.2f, 1.f};
      if (!point_lights_only && index % 4 == 1) lamp.faces = 0b011110;
      if (!point_lights_only && index % 4 >= 2) lamp.type = torch::internal::PROJECTOR;
      lamp.shadowed = index % 4 != 3 || point_lights_only;
      for (uint32_t face = 0; face < 6; ++face) {
        lamp.mask_places[face] = uint32_t(index * 5 + int(face)) % 32;
        lamp.squares[face] = uint32_t(index * 6) + face;
      }
      lamps.push_back(lamp);
    }
    return lamps;
  };
  const auto check = [&](const std::vector<MadeLamp>& lamps, uint32_t row, uint32_t most_entries = 0) {
    const LightList list = ListOf(lamps, scene).Padded(4096);
    const std::array<float, 3> camera = {float(scene.camera[0]), float(scene.camera[1]), float(scene.camera[2])};
    torch::SetLamps(0);
    torch::SetLamps(row);
    const auto sent = torch::NoteLights(list.cull.data(), LightList::torch_cull_stride, reinterpret_cast<const uint8_t*>(list.shade.data()),
                                        (most_entries != 0 ? most_entries : 4096), camera, NO_VIEW);
    size_t wanted_lamps = 0;
    size_t wrong = 0;
    for (const MadeLamp& lamp : lamps) {
      const Float4 place_reach = {float(lamp.place[0]), float(lamp.place[1]), float(lamp.place[2]), lamp.reach};
      const auto times = std::ranges::count(sent, place_reach, &torch::SentLamp::place_reach);
      if (!lamp.shadowed) {
        wrong += (times == 0) ? 0 : 1;
        continue;
      }
      ++wanted_lamps;
      const auto kept = std::ranges::find(torch::internal::state.lamps, place_reach, &torch::internal::Lamp::place_reach);
      if (times != 1 || kept == torch::internal::state.lamps.end()) {
        ++wrong;
        continue;
      }
      const bool point_light = lamp.type == torch::internal::POINT_LIGHT_FACE;
      for (uint32_t face = 0; face < 6; ++face) {
        const bool there = point_light ? ((lamp.faces >> face) & 1u) != 0 : face == 0;
        const auto rect = SquareRect(lamp.squares[face]);
        const auto& found = kept->faces[face];
        if (!there) {
          wrong += (found.mask_place == torch::internal::NO_PLACE) ? 0 : 1;
        } else if (found.mask_place != lamp.mask_places[face] || std::abs((found.middle[0] * ATLAS) - (rect[0] + (rect[2] / 2))) > 1.0
                   || std::abs((found.middle[1] * ATLAS) - (rect[1] + (rect[3] / 2))) > 1.0) {
          ++wrong;
        }
      }
      wrong += (kept->colour == lamp.colour && kept->type == lamp.type) ? 0 : 1;
    }
    wrong += sent.size() == wanted_lamps ? 0 : 1;
    std::printf("  %zu lamps, %zu entries, row %u: %zu sent, %zu wrong\n", lamps.size(), ListOf(lamps, scene).shade.size(), row, sent.size(), wrong);
    return wrong;
  };
  CHECK(check(circle(12, false), 128) == 0);
  CHECK(check(circle(64, true), 64) == 0);   // 384 faces: past the game's 255 entries
  CHECK(check(circle(80, false), 128) == 0);
  quiet = true;
  const int before = planted_failures;
  CHECK(check(circle(64, true), 64, 64) == 0);
  quiet = false;
  std::printf("  T5 the list cut at 64 entries: %s\n", planted_failures > before ? "caught" : "NOT CAUGHT");
  CHECK(planted_failures > before);

  // The row's 8 of 12: the brightest by luminance x reach^2 / distance^2; a chosen one stays until another is 1.2 times stronger.
  std::vector<MadeLamp> lamps = circle(12, true);
  const std::array<float, 3> camera = {float(scene.camera[0]), float(scene.camera[1]), float(scene.camera[2])};
  const auto choose = [&] {
    LightList list;
    for (const MadeLamp& lamp : lamps) {
      for (const LightEntry& entry : Entries(lamp, scene.camera)) list.Add(entry);
    }
    const LightList padded = list.Padded(255);
    std::set<float> heights;
    for (const auto& sent : torch::NoteLights(padded.cull.data(), LightList::torch_cull_stride, reinterpret_cast<const uint8_t*>(padded.shade.data()), 255, camera, NO_VIEW)) {
      heights.insert(sent.place_reach[2]);
    }
    std::set<int> chosen;
    for (int index = 0; index < 12; ++index) {
      if (heights.contains(float(lamps[size_t(index)].place[2]))) chosen.insert(index);
    }
    return chosen;
  };
  torch::SetLamps(0);
  torch::SetLamps(8);
  const std::set<int> brightest = {4, 5, 6, 7, 8, 9, 10, 11};
  CHECK(choose() == brightest);
  torch::SetLamps(8);
  const auto stronger = [&](float times) {
    for (size_t channel = 0; channel < 3; ++channel) lamps[0].colour[channel] = lamps[4].colour[channel] * times;
  };
  stronger(1.19f);
  CHECK(choose() == brightest);
  torch::SetLamps(8);
  stronger(1.21f);
  CHECK((choose() == std::set<int>{0, 5, 6, 7, 8, 9, 10, 11}));
  // The size sent: the median bulb, in whole centimetres, at most 0.25 m.
  CHECK(torch::LampSize() == 0.2f);
  for (auto& lamp : torch::internal::state.lamps) lamp.bulb_size = 0.053f;
  float size = 0.2f;
  bool steps = true;
  for (int frame = 0; frame < 15; ++frame) {
    const float next = torch::LampSize();
    steps = steps && next <= size && size - next < 0.0101f;
    size = next;
  }
  std::printf("  the lamps' size from 0.20 m to 0.05 m, a step a frame: %s, %.3f m\n", steps ? "1 cm at most" : "TOO LARGE", size);
  CHECK(steps && std::abs(size - 0.05f) < 1e-5f);
}

// ---- T2, T9 and the faults a mask shows
size_t TestMask(const Scene& scene, UINT slices, const Atlas& atlas, const std::function<void(std::vector<MadeLamp>*)>& planted = {}, bool print = true, bool crowded = false) {
  seed = 4242 + slices;
  const std::vector<MadeLamp> lamps = RoomLamps(scene, slices, crowded);
  std::vector<MadeLamp> noted = lamps;
  if (planted) planted(&noted);
  const std::set<uint32_t> undrawn = {lamps[0].squares[2], lamps[1].squares[0], lamps[3].squares[0], lamps[8].squares[4]};
  const auto sent = NoteFrames(noted, ListOf(noted, scene), scene, 32, atlas, undrawn);
  std::vector<uint8_t> bits(size_t{scene.width} * scene.height * 32);
  for (auto& bit : bits) bit = Random() < 0.5f ? 1 : 0;
  const PlayedHelper helper = PlayHelper(scene, sent, [&](UINT x, UINT y, uint32_t light) { return bits[(((size_t{y} * scene.width) + x) * 32) + light] != 0; });
  const Wanted wanted = WantedMask(scene, lamps, helper, slices, undrawn);
  const Mask mask = MakeMask(scene.width, scene.height, slices);
  CHECK(ApplyTo(mask, scene, helper.traced));
  const auto got = ReadMask(mask);
  const size_t wrong = WrongValues(got, mask, wanted);
  if (print) {
    std::printf("  %u x %u, %u slices: %zu values written, %zu at a rule's edge, %zu turned away left alone; %zu wrong\n", scene.width, scene.height, slices,
                wanted.written, wanted.edges, wanted.turned_away, wrong);
    CHECK(wanted.written > got.size() / 100 && wanted.edges * 100 < got.size() && wanted.turned_away > 1000);
  }
  return wrong;
}

void TestSameBits(const Scene& scene, const Atlas& atlas) {
  std::printf("T9 answers missing, T6 row off: the game's mask bit for bit\n");
  seed = 77;
  const std::vector<MadeLamp> lamps = RoomLamps(scene, 3);
  const auto sent = NoteFrames(lamps, ListOf(lamps, scene), scene, 32, atlas);
  const PlayedHelper helper = PlayHelper(scene, sent, [](UINT, UINT, uint32_t) { return false; });
  const Mask mask = MakeMask(scene.width, scene.height, 3);
  const auto same = [&] { return ReadMask(mask) == mask.game; };
  CHECK(!ApplyTo(mask, scene, {}) && same());  // the helper gone
  torch::Traced moved = helper.traced;         // all lamps new: none near the helper's last list
  for (auto& lamp : moved.lamps) lamp[0] += 0.3f + (1000.f * float(&lamp - moved.lamps.data()));
  CHECK(!ApplyTo(mask, scene, moved) && same());
  torch::Traced other_reach = helper.traced;  // other lamps in the same places: none of the helper's reaches is theirs
  for (auto& lamp : other_reach.lamps) lamp[3] *= 1.6f;
  CHECK(!ApplyTo(mask, scene, other_reach) && same());
  const auto set_whole = [](bool whole) {
    for (auto& square : torch::internal::state.squares) square.whole = whole;
  };
  set_whole(false);  // a caster missing from the rays in each square
  CHECK(!ApplyTo(mask, scene, helper.traced) && same());
  set_whole(true);
  torch::Traced other_size = helper.traced;  // the mask is not the traced size's
  other_size.render_size[0] -= 1;
  CHECK(!ApplyTo(mask, scene, other_size) && same());
  torch::internal::state.lamps_noted = false;  // no list this frame
  CHECK(!ApplyTo(mask, scene, helper.traced) && same());
  torch::internal::state.lamps_noted = true;
  CHECK(ApplyTo(mask, scene, helper.traced) && !same());  // CONTROL: it writes when all is there
  torch::SetLamps(0);
  CHECK(!torch::Active() && !torch::IsAtlas(reinterpret_cast<uintptr_t>(atlas.texture.texture.Get())));
  CHECK(!torch::Apply(nullptr, helper.traced));  // no context: any call would fault
  CHECK(torch::NoteLights(nullptr, 0, nullptr, 4096, {}, NO_VIEW).empty());
  torch::CountCorners();
  CHECK(torch::internal::state.corners == 0 && torch::internal::objects.mask == nullptr);
  CHECK(torch::TakeSunCaster(nullptr, false) && torch::TakeSunCaster(nullptr, false));  // every sun caster, as before the row
}

// ---- T3
// The lamps moved since the helper traced them (its list is the last frame's), every ray it sent blocked, the game's mask half
// dark: nothing may turn lit, no ray says so. How many values do.
size_t LitWithoutARay(const Scene& scene, const Atlas& atlas, const Float3& step, float reach) {
  seed = 311;
  std::vector<MadeLamp> lamps = RoomLamps(scene, 3);
  const auto sent = NoteFrames(lamps, ListOf(lamps, scene), scene, 32, atlas);
  const PlayedHelper helper = PlayHelper(scene, sent, [](UINT, UINT, uint32_t) { return false; });
  for (MadeLamp& lamp : lamps) {
    for (size_t axis = 0; axis < 3; ++axis) lamp.place[axis] += step[axis];
    lamp.reach *= reach;
  }
  NoteFrames(lamps, ListOf(lamps, scene), scene, 32, atlas);
  Mask mask;
  mask.game.assign(size_t{scene.width} * scene.height * 3 * 4, Half(0.5f));
  mask.texture = MakeTexture(scene.width, scene.height, 3, DXGI_FORMAT_R16G16B16A16_FLOAT, 8, mask.game.data(), D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, true);
  CHECK(ApplyTo(mask, scene, helper.traced));
  const auto got = ReadMask(mask);
  CHECK(std::ranges::count(got, HALF_ONE) > 10000);  // CONTROL: the rays' shadows are there
  return size_t(std::ranges::count(got, uint16_t{0}));
}

size_t TestMoved(const Scene& scene, const Atlas& atlas, bool print = true) {
  size_t lit = 0;
  const std::vector<std::pair<Float3, float>> changes = {{{0.0, 0.0, 0.0}, 1.f}, {{0.1, 0.1, 0.1}, 1.f}, {{-0.1, 0.05, -0.2}, 1.f}, {{0.0, 0.0, 0.0}, 1.25f}, {{0.05, 0.0, 0.0}, 0.8f}};
  for (const auto& [step, reach] : changes) {
    const size_t values = LitWithoutARay(scene, atlas, step, reach);
    if (print) std::printf("  lamps moved by %.2f m, their reach x %.2f: %zu values lit without a ray\n", Length(step), reach, values);
    lit += values;
  }
  return lit;
}

// Frame after frame, one lamp's map drawn every second frame, the other's every frame; then the atlas packed anew. Returns
// each frame's answered lamps (bit 0 the steady one, bit 1 the other).
std::string TestTurns(const Scene& scene, const Atlas& atlas, const std::function<void()>& planted = {}) {
  std::vector<MadeLamp> lamps(2);
  for (uint32_t index = 0; index < 2; ++index) {
    lamps[index].place = {scene.camera[0] - 1.0 + (2.0 * index), scene.camera[1] + 6.0, 1.5};
    for (uint32_t face = 0; face < 6; ++face) {
      lamps[index].mask_places[face] = 1 + index;
      lamps[index].squares[face] = (index * 6) + face;
    }
  }
  const std::array<float, 3> camera = {float(scene.camera[0]), float(scene.camera[1]), float(scene.camera[2])};
  const auto sent = NoteFrames(lamps, ListOf(lamps, scene), scene, 8, atlas);
  const PlayedHelper helper = PlayHelper(scene, sent, [](UINT, UINT, uint32_t) { return false; });
  Mask mask;
  mask.game.assign(size_t{scene.width} * scene.height * 3 * 4, 0);
  std::string answered;
  for (int frame = 0; frame < 12; ++frame) {
    if (frame == 8) {
      for (MadeLamp& lamp : lamps) {
        for (uint32_t& square : lamp.squares) square += 12;  // where none of the two lamps' was
      }
    }
    torch::internal::state.atlases = {reinterpret_cast<uintptr_t>(atlas.texture.texture.Get())};
    torch::SetLamps(8);
    if (planted) planted();
    for (uint32_t index = 0; index < 2; ++index) {
      if (index == 1 && frame % 2 == 0) continue;
      for (const uint32_t square : lamps[index].squares) {
        SetSquare(SquareRect(square));
        torch::TakeCaster(context.Get(), atlas.texture.texture.Get(), torch::internal::CLEARING_VERTEX_SHADER, false, true);
      }
    }
    const LightList padded = ListOf(lamps, scene).Padded(255);
    torch::NoteLights(padded.cull.data(), LightList::torch_cull_stride, reinterpret_cast<const uint8_t*>(padded.shade.data()), 255, camera, NO_VIEW);
    mask.texture = MakeTexture(scene.width, scene.height, 3, DXGI_FORMAT_R16G16B16A16_FLOAT, 8, mask.game.data(), D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, true);
    ApplyTo(mask, scene, helper.traced);
    const auto got = ReadMask(mask);
    uint32_t lamps_answered = 0;
    for (size_t index = 1; index < 4 * size_t{scene.width} * scene.height; index += 4) {
      if (got[index] != 0) lamps_answered |= 1u;
      if (got[index + 1] != 0) lamps_answered |= 2u;
    }
    answered += char('0' + lamps_answered);
  }
  return answered;
}

void TestFaces() {
  std::printf("T3 the point light's face\n");
  // The camera at the lamp, six views of 100 degrees along a turned cube's sides, so every direction; every second pixel is
  // sky: no surface is planar, so none is turned away and each direction is judged.
  constexpr UINT EDGE = 600;
  constexpr size_t PIXELS = size_t{EDGE} * EDGE;
  const double spread = FAR_PLANE * std::tan(50.0 * 3.14159265358979 / 180.0);
  constexpr std::array<Float3, 3> TURNED = {{{0.36, 0.48, -0.8}, {-0.8, 0.6, 0.0}, {0.48, 0.64, 0.6}}};
  MadeLamp lamp = {.reach = 10.f};
  lamp.mask_places = {1, 6, 11, 0, 5, 10};
  lamp.squares = {0, 1, 2, 3, 4, 5};
  const Atlas atlas = MakeAtlas(ATLAS);
  LightList list;
  for (const LightEntry& entry : Entries(lamp, {})) list.Add(entry);
  size_t judged = 0;
  size_t wrong = 0;
  size_t ties = 0;
  size_t skipped = 0;
  std::array<size_t, 6> by_face = {};
  for (size_t view = 0; view < 6; ++view) {
    Scene scene = {.width = EDGE, .height = EDGE, .camera = {0.0, 0.0, 0.0}};
    const Float3& along = TURNED[view / 2];
    const Float3& right = TURNED[((view / 2) + 1) % 3];
    const Float3& up = TURNED[((view / 2) + 2) % 3];
    for (size_t axis = 0; axis < 3; ++axis) {
      const double ahead = along[axis] * ((view % 2 == 0) ? FAR_PLANE : -FAR_PLANE);
      scene.per_batch[axis] = float(ahead - (right[axis] * spread) + (up[axis] * spread));
      scene.per_batch[4 + axis] = float(ahead - (right[axis] * spread) - (up[axis] * spread));
      scene.per_batch[24 + axis] = float(ahead + (right[axis] * spread) + (up[axis] * spread));
    }
    scene.per_batch[28] = scene.per_batch[29] = float(EDGE);
    scene.per_batch[30] = scene.per_batch[31] = 1.f / float(EDGE);
    scene.per_batch_buffer = MakeBuffer(scene.per_batch.data(), sizeof(scene.per_batch), D3D11_BIND_CONSTANT_BUFFER);
    for (UINT y = 0; y < EDGE; ++y) {
      for (UINT x = 0; x < EDGE; ++x) {
        if ((x + y) % 2 != 0) {
          scene.positions.push_back({});
          scene.depth.push_back(1.f);
          continue;
        }
        const float distance = Random(0.5f, 9.f);
        const double u = (x + 0.5) / EDGE;
        const double v = (y + 0.5) / EDGE;
        Float3 ray = {};
        for (size_t axis = 0; axis < 3; ++axis) {
          ray[axis] = ((1.0 - u - v) * scene.per_batch[axis]) + (v * scene.per_batch[4 + axis]) + (u * scene.per_batch[24 + axis]);
        }
        const double depth = distance / Length(ray);
        scene.positions.push_back({float(ray[0] * depth), float(ray[1] * depth), float(ray[2] * depth), distance});
        scene.depth.push_back(float(depth));
      }
    }
    UploadPositions(&scene);
    const auto sent = NoteFrames({lamp}, list, scene, 8, atlas);
    const PlayedHelper helper = PlayHelper(scene, sent, [](UINT, UINT, uint32_t) { return false; });
    const std::vector<uint16_t> clear(PIXELS * 3 * 4, 0);
    const Texture mask = MakeTexture(EDGE, EDGE, 3, DXGI_FORMAT_R16G16B16A16_FLOAT, 8, clear.data(), D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET, true);
    CHECK(ApplyTo({.texture = mask}, scene, helper.traced));
    const auto got = ReadMask({.texture = mask});
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      if (scene.positions[pixel][3] <= 0.f) continue;
      ++judged;
      // 0x897232B5's rule as it stands there (r15: toward the lamp, from the pixel's place as it takes it).
      const Float3 place = GamePlace(scene, UINT(pixel % EDGE), UINT(pixel / EDGE));
      const double scale = 1.0 / Length(place);
      const std::array<double, 3> d = {-place[0] * scale, -place[1] * scale, -place[2] * scale};
      const double ax = std::abs(d[0]);
      const double ay = std::abs(d[1]);
      const double az = std::abs(d[2]);
      if (std::abs(ax - ay) < 1e-6 || std::abs(ay - az) < 1e-6 || std::abs(ax - az) < 1e-6) {
        ++ties;
        continue;
      }
      const uint32_t x_face = (d[0] < 0.0) ? 0u : 1u;
      const uint32_t y_face = (d[1] < 0.0) ? 2u : 3u;
      const uint32_t z_face = (d[2] < 0.0) ? 4u : 5u;
      const uint32_t face = (ay < ax) ? ((az < ax) ? x_face : z_face) : ((az < ay) ? y_face : z_face);
      ++by_face[face];
      std::vector<uint32_t> written;
      for (uint32_t mask_place = 0; mask_place < 12; ++mask_place) {
        if (got[(((size_t{mask_place / 4} * PIXELS) + pixel) * 4) + (mask_place % 4)] != 0) written.push_back(mask_place);
      }
      if (written.empty()) {
        ++skipped;
      } else if (written != std::vector<uint32_t>{lamp.mask_places[face]}) {
        ++wrong;
      }
    }
  }
  std::printf("  %zu directions (at least %zu a face): %zu wrong, %zu ties, %zu not written\n", judged, std::ranges::min(by_face), wrong, ties, skipped);
  CHECK(judged >= 1'000'000 && std::ranges::min(by_face) > 100'000 && wrong == 0 && ties < 100 && skipped == 0);
}

// ---- T4
struct Lighting {
  ComPtr<ID3D11ComputeShader> shader;
  std::vector<ComPtr<ID3D11ShaderResourceView>> textures;  // t0-t8, then t33-t35
  ComPtr<ID3D11SamplerState> sampler;
};

std::vector<float> Light(const Lighting& lighting, const Scene& scene, const LightList& list, ID3D11ShaderResourceView* mask) {
  const LightList padded = list.Padded(255);
  const auto structured = [](const void* bytes, UINT size, UINT stride) {
    const auto buffer = MakeBuffer(bytes, size, D3D11_BIND_SHADER_RESOURCE, stride);
    ComPtr<ID3D11ShaderResourceView> view;
    Need(device->CreateShaderResourceView(buffer.Get(), nullptr, view.GetAddressOf()), "structured view");
    return view;
  };
  const auto shade = structured(padded.shade.data(), 255 * 256, 256);
  const auto cull = structured(padded.cull.data(), UINT(255 * LightList::torch_cull_stride), UINT(LightList::torch_cull_stride));
  const UINT tiles = ((scene.width + 7) / 8) * ((scene.height + 7) / 8);
  const auto indices = MakeBuffer(nullptr, ((tiles * 255) + 3) & ~3u, D3D11_BIND_UNORDERED_ACCESS);
  std::array<ComPtr<ID3D11UnorderedAccessView>, 3> outputs;
  D3D11_UNORDERED_ACCESS_VIEW_DESC index_view = {.Format = DXGI_FORMAT_R8_UINT, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER};
  index_view.Buffer.NumElements = tiles * 255;
  Need(device->CreateUnorderedAccessView(indices.Get(), &index_view, outputs[0].GetAddressOf()), "index view");
  std::array<Texture, 2> targets;
  for (size_t target = 0; target < 2; ++target) {
    targets[target] = MakeTexture(scene.width, scene.height, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 16, nullptr, D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE);
    Need(device->CreateUnorderedAccessView(targets[target].texture.Get(), nullptr, outputs[1 + target].GetAddressOf()), "target view");
  }
  std::array<ID3D11ShaderResourceView*, 9> low = {};
  for (size_t slot = 0; slot < low.size(); ++slot) low[slot] = lighting.textures[slot].Get();
  low[4] = mask;
  std::array<ID3D11ShaderResourceView*, 7> high = {shade.Get(), lighting.textures[9].Get(), lighting.textures[10].Get(), lighting.textures[11].Get(), nullptr, nullptr, cull.Get()};
  std::array<ID3D11UnorderedAccessView*, 3> uavs = {outputs[0].Get(), outputs[1].Get(), outputs[2].Get()};
  context->CSSetShader(lighting.shader.Get(), nullptr, 0);
  context->CSSetShaderResources(0, UINT(low.size()), low.data());
  context->CSSetShaderResources(32, UINT(high.size()), high.data());
  context->CSSetUnorderedAccessViews(0, UINT(uavs.size()), uavs.data(), nullptr);
  context->CSSetConstantBuffers(0, 1, scene.per_batch_buffer.GetAddressOf());
  context->CSSetSamplers(15, 1, lighting.sampler.GetAddressOf());
  context->Dispatch((scene.width + 7) / 8, (scene.height + 7) / 8, 1);
  context->ClearState();
  std::vector<float> picture;
  for (const Texture& target : targets) {
    const auto bytes = ReadTexture(target.texture.Get(), 16);
    const size_t at = picture.size();
    picture.resize(at + (bytes.size() / 4));
    std::memcpy(picture.data() + at, bytes.data(), bytes.size());
  }
  return picture;
}

double Worst(const std::vector<float>& a, const std::vector<float>& b) {
  double brightest = 1e-6;
  double worst = 0.0;
  for (size_t index = 0; index < a.size(); ++index) {
    if (!std::isfinite(a[index]) || !std::isfinite(b[index])) return 1e9;
    brightest = std::max(brightest, std::abs(double(a[index])));
    worst = std::max(worst, std::abs(double(a[index]) - b[index]));
  }
  return worst / brightest;
}

double TestLighting(const Scene& scene, const std::vector<char>& code, const char* name, const Atlas& atlas, bool print = true) {
  seed = 31337;
  Lighting lighting;
  Need(device->CreateComputeShader(code.data(), code.size(), nullptr, lighting.shader.GetAddressOf()), "the lighting");
  lighting.textures.push_back(scene.depth_texture.srv);
  const auto random_texture = [](UINT width, UINT height, UINT slices, bool array, bool cube) {
    std::vector<float> texels(size_t{width} * height * slices * 4);
    for (auto& texel : texels) texel = Random(0.01f, 0.99f);
    return MakeTexture(width, height, slices, DXGI_FORMAT_R32G32B32A32_FLOAT, 16, texels.data(), D3D11_BIND_SHADER_RESOURCE, array, cube).srv;
  };
  for (int slot = 1; slot < 9; ++slot) lighting.textures.push_back(random_texture(scene.width, scene.height, 1, false, false));
  lighting.textures.push_back(random_texture(4, 4, 12, false, true));
  lighting.textures.push_back(random_texture(4, 4, 12, false, true));
  lighting.textures.push_back(random_texture(16, 16, 4, true, false));
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
  Need(device->CreateSamplerState(&sampler_desc, lighting.sampler.GetAddressOf()), "sampler");

  // One projector, one point light with four faces, one clipped point light; apart in channel and slice.
  std::vector<MadeLamp> lamps(3);
  lamps[0] = {.type = torch::internal::PROJECTOR, .place = {scene.camera[0] - 1.0, scene.camera[1] + 5.0, 3.0}, .reach = 9.f, .axis = {0.3, 0.6, -std::sqrt(1.0 - 0.45)},
              .half_tangent = 0.7, .mask_places = {5}, .squares = {0}};
  lamps[1] = {.faces = 0b111010, .place = {scene.camera[0] + 3.0, scene.camera[1] + 8.0, 1.2}, .reach = 5.f, .mask_places = {2, 2, 2, 9, 9, 10}, .squares = {1, 2, 3, 4, 5, 6}};
  lamps[2] = {.place = {scene.camera[0] - 3.0, scene.camera[1] + 10.0, 0.5}, .reach = 4.f, .mask_places = {7, 7, 7, 7, 7, 7}, .squares = {7, 8, 9, 10, 11, 12}, .clipped = true};
  const LightList list = ListOf(lamps, scene);
  const auto sent = NoteFrames(lamps, list, scene, 8, atlas);
  std::vector<uint8_t> bits(size_t{scene.width} * scene.height * 4);
  for (auto& bit : bits) bit = Random() < 0.5f ? 1 : 0;
  const PlayedHelper helper = PlayHelper(scene, sent, [&](UINT x, UINT y, uint32_t light) { return bits[(((size_t{y} * scene.width) + x) * 4) + light] != 0; });

  // Where the game's own shader reads a lamp's channel: with that lamp alone, the picture without a shadow against the one with
  // that slice and channel dark.
  const size_t pixels = size_t{scene.width} * scene.height;
  const Mask mask = MakeMask(scene.width, scene.height, 3);
  std::vector<uint16_t> by_hand = mask.game;
  const Wanted wanted = WantedMask(scene, lamps, helper, 3);
  size_t read_places = 0;
  size_t left = 0;
  size_t left_turned = 0;
  std::vector<uint8_t> read_anywhere(pixels * 12, 0);
  for (const MadeLamp& lamp : lamps) {
    LightList alone;
    for (const LightEntry& entry : Entries(lamp, scene.camera)) alone.Add(entry);
    std::vector<uint16_t> made(pixels * 12, 0);
    const auto picture = [&] {
      const Texture texture = MakeTexture(scene.width, scene.height, 3, DXGI_FORMAT_R16G16B16A16_FLOAT, 8, made.data(), D3D11_BIND_SHADER_RESOURCE, true);
      return Light(lighting, scene, alone, texture.srv.Get());
    };
    const auto open = picture();
    std::set<uint32_t> places;
    for (uint32_t face = 0; face < 6; ++face) {
      if (lamp.type == torch::internal::PROJECTOR ? face == 0 : ((lamp.faces >> face) & 1u) != 0) places.insert(lamp.mask_places[face]);
    }
    for (const uint32_t place : places) {
      std::ranges::fill(made, uint16_t{0});
      for (size_t pixel = 0; pixel < pixels; ++pixel) made[(((size_t{place / 4} * pixels) + pixel) * 4) + (place % 4)] = HALF_ONE;
      const auto dark = picture();
      std::ranges::fill(made, uint16_t{0});
      for (size_t pixel = 0; pixel < pixels; ++pixel) {
        bool reads = false;
        for (size_t channel = 0; channel < 4; ++channel) {
          reads = reads || open[(pixel * 4) + channel] != dark[(pixel * 4) + channel] || open[((pixels + pixel) * 4) + channel] != dark[((pixels + pixel) * 4) + channel];
        }
        if (!reads) continue;
        ++read_places;
        const size_t value = (((size_t{place / 4} * pixels) + pixel) * 4) + (place % 4);
        read_anywhere[value] = 1;
        const int8_t want = wanted.values[value];
        if (want < 0) {
          // Only a surface turned away, or the last centimetres of the reach.
          const Surface surface = SurfaceAt(scene, UINT(pixel % scene.width), UINT(pixel / scene.width), 0.202);
          const Float3 to_lamp = Minus({float(lamp.place[0]), float(lamp.place[1]), float(lamp.place[2])}, surface.position);
          const bool turned = surface.planar && Dot(surface.normal, to_lamp) <= surface.offset + (0.02 * Length(to_lamp)) + 1e-3;
          left_turned += turned ? 1 : 0;
          if (!turned && Length(to_lamp) + surface.offset < lamp.reach - 1e-3) {
            if (print && ++left <= 12) {
              uint32_t slot = 0;
              while (slot < 32 && helper.ListLight(scene, UINT(pixel % scene.width), UINT(pixel / scene.width), slot) != uint32_t(&lamp - lamps.data())) ++slot;
              double change = 0.0;
              double brightness = 0.0;
              for (size_t channel = 0; channel < 8; ++channel) {
                const size_t at = (((channel / 4) * pixels) + pixel) * 4 + (channel % 4);
                change = std::max(change, std::abs(double(open[at]) - dark[at]));
                brightness = std::max(brightness, std::abs(double(open[at])));
              }
              std::printf("    left: lamp %td place %u at %zu, %zu: to the lamp %.5f %.5f %.5f, distance %.5f + %.5f of %.2f, planar %d (its edge %.4g), facing %.5f, slot %u, "
                          "from the camera %.4f, the game's change %.3g of %.3g\n",
                          &lamp - lamps.data(), place, pixel % scene.width, pixel / scene.width, to_lamp[0], to_lamp[1], to_lamp[2], Length(to_lamp), surface.offset, lamp.reach,
                          surface.planar ? 1 : 0, surface.planar_edge, Dot(surface.normal, to_lamp), slot, scene.positions[pixel][3], change, brightness);
            }
          }
        } else if (want < 2) {
          by_hand[value] = (want == 0) ? uint16_t{0} : HALF_ONE;
        }
      }
    }
  }
  CHECK(ApplyTo(mask, scene, helper.traced));
  const auto got = ReadMask(mask);
  // At a rule's edge either answer stands: take ours into the hand-made one.
  for (size_t value = 0; value < got.size(); ++value) {
    if (wanted.values[value] == 2) by_hand[value] = got[value];
  }
  const Texture hand = MakeTexture(scene.width, scene.height, 3, DXGI_FORMAT_R16G16B16A16_FLOAT, 8, by_hand.data(), D3D11_BIND_SHADER_RESOURCE, true);
  const Texture game = MakeTexture(scene.width, scene.height, 3, DXGI_FORMAT_R16G16B16A16_FLOAT, 8, mask.game.data(), D3D11_BIND_SHADER_RESOURCE, true);
  const auto ours_picture = Light(lighting, scene, list, mask.texture.srv.Get());
  const double worst = Worst(Light(lighting, scene, list, hand.srv.Get()), ours_picture);
  const double changed = Worst(Light(lighting, scene, list, game.srv.Get()), ours_picture);
  if (print) {
    std::printf("  %s: %zu places the game reads a lamp's shadow at, %zu left to the game turned away, %zu for no reason; ours against by hand %.2g, against the game's mask %.2g\n",
                name, read_places, left_turned, left, worst, changed);
    CHECK(read_places > pixels / 20 && left_turned > 500 && left == 0 && changed > 0.01);
  }
  return worst;
}

// ---- T5: the pass's shader with a rule taken out, for `run`; the built one back after.
class Includes : public ID3DInclude {
 public:
  explicit Includes(std::filesystem::path root) : root_(std::move(root)) {}
  HRESULT __stdcall Open(D3D_INCLUDE_TYPE, LPCSTR name, LPCVOID parent, LPCVOID* data, UINT* bytes) override {
    const auto from = files_.find(parent);
    const auto path = (from != files_.end() ? from->second.first.parent_path() : root_) / name;
    auto text = std::make_unique<std::vector<char>>(ReadFile(path));
    if (text->empty()) return E_FAIL;
    *data = text->data();
    *bytes = static_cast<UINT>(text->size());
    files_[*data] = {path, std::move(text)};
    return S_OK;
  }
  HRESULT __stdcall Close(LPCVOID) override { return S_OK; }

 private:
  std::filesystem::path root_;
  std::map<LPCVOID, std::pair<std::filesystem::path, std::unique_ptr<std::vector<char>>>> files_;
};

template <typename Run>
auto WithShader(const std::filesystem::path& repository, const std::string& from, const std::string& to, const Run& run) {
  const auto path = repository / "src/games/rysesonofrome/torch_shadows_apply.ps_5_0.hlsl";
  const auto bytes = ReadFile(path);
  std::string source(bytes.begin(), bytes.end());
  const size_t at = source.find(from);
  if (at == std::string::npos) {
    std::printf("the planted fault's text is not in the shader: %s\n", from.c_str());
    throw std::runtime_error("text");
  }
  source.replace(at, from.size(), to);
  Includes includes(path.parent_path());
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(source.data(), source.size(), path.string().c_str(), nullptr, &includes, "main", "ps_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                        code.GetAddressOf(), errors.GetAddressOf()))) {
    std::printf("%s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no compile");
    throw std::runtime_error("compile");
  }
  ComPtr<ID3D11PixelShader> shader;
  Need(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader.GetAddressOf()), "the changed shader");
  torch::internal::Create(device.Get());
  std::swap(torch::internal::objects.pixel_shader, shader);
  const auto result = run();
  std::swap(torch::internal::objects.pixel_shader, shader);
  return result;
}

// ---- T7
void TestSquares(const Scene& scene) {
  std::printf("T7 the squares\n");
  for (const UINT size : {4096u, 8192u, 16384u}) {
    const Atlas atlas = MakeAtlas(size);
    for (const UINT square_size : {size / 16, size / 4, size / 2}) {
      const UINT count = std::min((size / square_size) * (size / square_size), 12u);
      std::vector<MadeLamp> lamps(count / 6 + 1);
      LightList list;
      uint32_t square = 0;
      for (MadeLamp& lamp : lamps) {
        lamp.place = {scene.camera[0] + Random(-20.f, 20.f), scene.camera[1] + Random(-20.f, 20.f), Random(0.f, 5.f)};
        lamp.faces = 0;
        for (uint32_t face = 0; face < 6 && square < count; ++face) {
          lamp.faces |= 1u << face;
          lamp.squares[face] = square++;
          lamp.mask_places[face] = face;
        }
        for (const LightEntry& entry : Entries(lamp, scene.camera, size, square_size)) list.Add(entry);
      }
      const LightList padded = list.Padded(255);
      const auto note = [&] { torch::NoteLights(padded.cull.data(), LightList::torch_cull_stride, reinterpret_cast<const uint8_t*>(padded.shade.data()), 255, {}, NO_VIEW); };
      torch::SetLamps(0);
      torch::SetLamps(32);
      torch::internal::state.atlases = {reinterpret_cast<uintptr_t>(atlas.texture.texture.Get())};
      note();
      torch::SetLamps(32);
      torch::internal::state.row_takes_all = false;  // as past the row: only the chosen lamps' squares
      const UINT all = std::min((size / square_size) * (size / square_size), 64u);
      for (uint32_t drawn = 0; drawn < all; ++drawn) {
        SetSquare(SquareRect(drawn, size, square_size));
        torch::TakeCaster(context.Get(), atlas.texture.texture.Get(), torch::internal::CLEARING_VERTEX_SHADER, false, true);
      }
      note();
      const auto& squares = torch::internal::state.squares;
      size_t wrong = squares.size() == all ? 0 : 1;
      for (const MadeLamp& lamp : lamps) {
        const Float4 place_reach = {float(lamp.place[0]), float(lamp.place[1]), float(lamp.place[2]), lamp.reach};
        const auto kept = std::ranges::find(torch::internal::state.lamps, place_reach, &torch::internal::Lamp::place_reach);
        if (kept == torch::internal::state.lamps.end()) {
          wrong += (lamp.faces == 0) ? 0 : 1;
          continue;
        }
        for (uint32_t face = 0; face < 6; ++face) {
          if (((lamp.faces >> face) & 1u) == 0) continue;
          for (uint32_t index = 0; index < squares.size(); ++index) wrong += (squares[index].Holds(kept->faces[face].middle) == (index == lamp.squares[face])) ? 0 : 1;
        }
      }
      for (uint32_t index = 0; index < squares.size(); ++index) wrong += (squares[index].wanted == (index < count)) ? 0 : 1;
      std::printf("  atlas %u, squares %u: %u of %u a lamp's, %zu wrong\n", size, square_size, count, all, wrong);
      CHECK(wrong == 0);
      // One viewport over the whole texture is no lamp's square.
      SetSquare({0.0, 0.0, double(size), double(size)});
      torch::TakeCaster(context.Get(), atlas.texture.texture.Get(), torch::internal::CLEARING_VERTEX_SHADER, false, true);
      CHECK(squares.size() == all);
    }
  }
}

void TestTaking(const Scene& scene, const Atlas& atlas) {
  std::printf("T7 a mesh once a frame\n");
  const std::vector<MadeLamp> lamps = {{.place = {scene.camera[0], scene.camera[1] + 4.0, 2.0}, .mask_places = {1, 1, 1, 1, 1, 1}, .squares = {0, 1, 2, 3, 4, 5}}};
  NoteFrames(lamps, ListOf(lamps, scene), scene, 8, atlas);
  auto& state = torch::internal::state;
  auto& mirror = rysesonofrome::dlss::constants::internal::shared;
  mirror.RegisterModule();
  const std::array<float, 16> matrix = {1.f, 0.f, 0.f, 5.f, 0.f, 1.f, 0.f, 6.f, 0.f, 0.f, 1.f, 7.f};
  const auto mesh = MakeBuffer(nullptr, 4096, D3D11_BIND_VERTEX_BUFFER);
  const auto indices = MakeBuffer(nullptr, 4096, D3D11_BIND_INDEX_BUFFER);
  const auto bones = MakeBuffer(nullptr, 4096, D3D11_BIND_CONSTANT_BUFFER);
  const auto other_bones = MakeBuffer(nullptr, 4096, D3D11_BIND_CONSTANT_BUFFER);
  const auto per_instance = MakeBuffer(nullptr, 256, D3D11_BIND_CONSTANT_BUFFER);
  const auto upload = [&](const std::array<float, 16>& values) {
    auto& snapshot = mirror.data->buffers[per_instance.Get()];
    snapshot.bytes.resize(64);
    std::memcpy(snapshot.bytes.data(), values.data(), 64);
    snapshot.valid_begin = 0;
    snapshot.valid_end = 64;
  };
  const UINT stride = 16;
  const UINT offset = 0;
  context->IASetVertexBuffers(0, 1, mesh.GetAddressOf(), &stride, &offset);
  context->IASetIndexBuffer(indices.Get(), DXGI_FORMAT_R16_UINT, 0);
  context->VSSetConstantBuffers(1, 1, per_instance.GetAddressOf());
  context->VSSetConstantBuffers(9, 1, bones.GetAddressOf());
  torch::internal::current_draw = {.corners = 300, .instances = 1};
  const auto take = [&](uint32_t square, bool every_frame = false, bool can_capture = true) {
    SetSquare(SquareRect(square));
    return torch::TakeCaster(context.Get(), atlas.texture.texture.Get(), CASTER_SHADER, every_frame, can_capture);
  };
  const auto whole = [&](uint32_t square) {
    const auto rect = SquareRect(square);
    return std::ranges::all_of(state.squares, [&](const auto& known) { return known.rect[0] != float(rect[0]) || known.rect[1] != float(rect[1]) || known.whole; });
  };
  upload(matrix);
  CHECK(take(0) && !take(0) && !take(1));  // the same mesh in two squares
  std::array<float, 16> moved = matrix;
  moved[3] += 0.001f;
  upload(moved);
  CHECK(take(1) && !take(2));
  upload(matrix);
  torch::internal::current_draw->first = 30;
  CHECK(take(1) && !take(3));
  torch::internal::current_draw->first = 0;
  CHECK(take(2, true) && !take(3, true));  // with its bones it is another
  context->VSSetConstantBuffers(9, 1, other_bones.GetAddressOf());
  CHECK(take(2, true) && !take(0, false));
  CHECK(state.corners == 2 * 300);  // only what is captured every frame counts: a still one's mesh is rt_core's
  // A mesh in two sun maps and two squares is one, whichever comes first; the sun's corners count.
  const auto sun_and_squares = [&](UINT first, bool sun_first) {
    torch::internal::current_draw->first = first;
    int copies = 0;
    if (!sun_first) copies += take(0, true) ? 1 : 0;
    copies += torch::TakeSunCaster(context.Get(), true) ? 1 : 0;
    copies += torch::TakeSunCaster(context.Get(), true) ? 1 : 0;
    copies += take(1, true) ? 1 : 0;
    if (sun_first) copies += take(0, true) ? 1 : 0;
    return copies;
  };
  CHECK(sun_and_squares(600, true) == 1 && sun_and_squares(900, false) == 1);
  CHECK(state.corners == 4 * 300);
  torch::internal::current_draw->first = 0;
  state.row_takes_all = false;  // past the row: only the chosen lamps' squares
  CHECK(!take(40) && whole(40));  // no lamp's square
  state.row_takes_all = true;
  torch::internal::current_draw->first = 1200;
  CHECK(take(41));
  torch::internal::current_draw->first = 0;
  mirror.data->buffers.erase(per_instance.Get());
  CHECK(take(4) && take(4) && take(5));  // a matrix nobody copied: every time
  CHECK(whole(0) && whole(4));
  CHECK(!take(4, false, false) && !whole(4) && whole(5));  // one the rays can't take
  torch::internal::current_draw->corners = 24'000'000;
  CHECK(!take(5, true) && !whole(5) && whole(0));  // past the room
  CHECK(take(6) && whole(6));  // a still one takes no room
  torch::internal::current_draw.reset();
  CHECK(!take(0) && !whole(0));  // what it draws is not known
  torch::SetLamps(8);
  CHECK(state.taken.empty() && state.corners == 0 && state.squares.empty());
  context->ClearState();
}

void TestCasterShaders(const std::filesystem::path& packs) {
  std::printf("T7 the packs' vertex shaders with the lamps' shadow constants\n");
  constexpr UINT CORNERS = 300;
  // The main view 2 km from zero; the identity gives each shader's own world place, whatever it does to a vertex.
  std::array<float, 16> view = {0.9f, 0.1f, 0.05f, -1650.f, -0.02f, 0.2f, 1.5f, 297.f, 0.05f, 1.0002f, -0.03f, 1400.f, 0.05f, 1.f, -0.03f, 1400.25f};
  const std::array<float, 16> identity = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f};
  const auto frame = [&](const std::array<float, 16>& matrix) {
    std::array<float, 36 * 4> values = {};
    std::ranges::copy(matrix, values.begin());
    return MakeBuffer(values.data(), sizeof(values), D3D11_BIND_CONSTANT_BUFFER);
  };
  const auto view_frame = frame(view);
  const auto identity_frame = frame(identity);
  std::array<float, 16> per_instance = {0.9f, -0.1f, 0.f, 2005.f, 0.1f, 0.9f, 0.f, -1480.f, 0.f, 0.f, 1.1f, -1.f, 0.1f, 0.2f, 0.3f, 0.4f};
  const auto instance_buffer = MakeBuffer(per_instance.data(), sizeof(per_instance), D3D11_BIND_CONSTANT_BUFFER);
  std::vector<float> bone_values(4096 * 4, 0.f);
  for (size_t bone = 0; bone < 2048; ++bone) bone_values[(bone * 8) + 3] = 1.f;  // no turn, no move
  const auto bone_buffer = MakeBuffer(bone_values.data(), UINT(bone_values.size() * 4), D3D11_BIND_CONSTANT_BUFFER);
  std::vector<float> other_values(4096, 0.7f);
  const auto other_buffer = MakeBuffer(other_values.data(), UINT(other_values.size() * 4), D3D11_BIND_CONSTANT_BUFFER);
  size_t shaders = 0;
  size_t without_position = 0;
  size_t with_uv = 0;
  size_t decals = 0;
  for (const auto& file : std::filesystem::directory_iterator(packs)) {
    const std::string name = file.path().filename().string();
    if (name.find(".vs_") == std::string::npos) continue;
    const auto code = ReadFile(file.path());
    constexpr std::string_view CONSTANTS = "PER_SHADOWGEN";
    if (std::search(code.begin(), code.end(), CONSTANTS.begin(), CONSTANTS.end()) == code.end()) continue;
    ComPtr<ID3D11ShaderReflection> reflection;
    Need(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(reflection.GetAddressOf())), name.c_str());
    D3D11_SHADER_DESC shader_desc = {};
    reflection->GetDesc(&shader_desc);
    bool position_first = false;
    bool uv = false;
    for (UINT index = 0; index < shader_desc.OutputParameters; ++index) {
      D3D11_SIGNATURE_PARAMETER_DESC output = {};
      reflection->GetOutputParameterDesc(index, &output);
      if (output.SystemValueType == D3D_NAME_POSITION) position_first = output.Register == 0;
      if (std::strcmp(output.SemanticName, "TEXCOORD") == 0 && output.SemanticIndex == 0) uv = (output.Mask & 3) == 3;
    }
    if (!position_first) {
      ++without_position;  // a hull shader's: TakeCaster leaves its square to the map
      continue;
    }
    ++shaders;
    // A decal's shader ends with position x DecalZFightingRemedy.x + its (w, w, y, w): all 0.7 here (`other_values`).
    bool decal = false;
    if (auto* batch = reflection->GetConstantBufferByName("PER_BATCH"); batch != nullptr) {
      D3D11_SHADER_VARIABLE_DESC variable = {};
      decal = SUCCEEDED(batch->GetVariableByName("DecalZFightingRemedy")->GetDesc(&variable)) && (variable.uFlags & D3D_SVF_USED) != 0;
    }
    decals += decal ? 1 : 0;
    std::vector<D3D11_INPUT_ELEMENT_DESC> elements;
    std::vector<std::string> names;
    names.reserve(shader_desc.InputParameters);
    UINT offset = 0;
    std::vector<std::pair<UINT, bool>> kinds;  // offset, whole numbers
    for (UINT index = 0; index < shader_desc.InputParameters; ++index) {
      D3D11_SIGNATURE_PARAMETER_DESC input = {};
      reflection->GetInputParameterDesc(index, &input);
      if (input.SystemValueType != D3D_NAME_UNDEFINED) continue;
      names.emplace_back(input.SemanticName);
      const bool whole = input.ComponentType != D3D_REGISTER_COMPONENT_FLOAT32;
      elements.push_back({names.back().c_str(), input.SemanticIndex,
                          (input.ComponentType == D3D_REGISTER_COMPONENT_SINT32) ? DXGI_FORMAT_R32G32B32A32_SINT
                          : whole                                               ? DXGI_FORMAT_R32G32B32A32_UINT
                                                                                : DXGI_FORMAT_R32G32B32A32_FLOAT,
                          0, offset, D3D11_INPUT_PER_VERTEX_DATA, 0});
      kinds.emplace_back(offset, whole);
      offset += 16;
    }
    std::vector<uint8_t> vertices(size_t{offset} * CORNERS);
    for (UINT corner = 0; corner < CORNERS; ++corner) {
      for (size_t element = 0; element < kinds.size(); ++element) {
        std::array<float, 4> values = {Random(-3.f, 3.f), Random(-3.f, 3.f), Random(-3.f, 3.f), 1.f};
        if (std::strcmp(elements[element].SemanticName, "BLENDWEIGHT") == 0) values = {0.4f, 0.3f, 0.2f, 0.1f};
        const std::array<uint32_t, 4> bones = {1, 2, 3, 4};
        const void* from = kinds[element].second ? static_cast<const void*>(bones.data()) : values.data();
        std::memcpy(vertices.data() + (size_t{offset} * corner) + kinds[element].first, from, 16);
      }
    }
    ComPtr<ID3D11VertexShader> shader;
    ComPtr<ID3D11InputLayout> layout;
    Need(device->CreateVertexShader(code.data(), code.size(), nullptr, shader.GetAddressOf()), name.c_str());
    Need(device->CreateInputLayout(elements.data(), UINT(elements.size()), code.data(), code.size(), layout.GetAddressOf()), name.c_str());
    const auto vertex_buffer = MakeBuffer(vertices.data(), UINT(vertices.size()), D3D11_BIND_VERTEX_BUFFER);
    const std::array<D3D11_SO_DECLARATION_ENTRY, 2> entries = {{{.SemanticName = "SV_POSITION", .ComponentCount = 4},
                                                                {.SemanticName = "TEXCOORD", .ComponentCount = 2, .OutputSlot = 1}}};
    constexpr std::array<UINT, 2> STRIDES = {16, 8};
    const auto stream = [&](const void* geometry_code, size_t size, bool with_texture, ID3D11Buffer* frame_buffer, std::vector<float>* uvs) {
      ComPtr<ID3D11GeometryShader> geometry;
      Need(device->CreateGeometryShaderWithStreamOutput(geometry_code, size, entries.data(), with_texture ? 2 : 1, STRIDES.data(), with_texture ? 2 : 1,
                                                        D3D11_SO_NO_RASTERIZED_STREAM, nullptr, geometry.GetAddressOf()), name.c_str());
      const std::array<ComPtr<ID3D11Buffer>, 2> targets = {MakeBuffer(nullptr, CORNERS * 16, D3D11_BIND_STREAM_OUTPUT), MakeBuffer(nullptr, CORNERS * 8, D3D11_BIND_STREAM_OUTPUT)};
      const UINT first = 0;
      const std::array<ID3D11Buffer*, 2> out = {targets[0].Get(), targets[1].Get()};
      const std::array<UINT, 2> offsets = {};
      const std::array<ID3D11Buffer*, 4> constants = {other_buffer.Get(), instance_buffer.Get(), frame_buffer, other_buffer.Get()};
      context->IASetVertexBuffers(0, 1, vertex_buffer.GetAddressOf(), &offset, &first);
      context->IASetInputLayout(layout.Get());
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->VSSetShader(shader.Get(), nullptr, 0);
      context->VSSetConstantBuffers(0, 4, constants.data());
      context->VSSetConstantBuffers(5, 1, other_buffer.GetAddressOf());
      context->VSSetConstantBuffers(9, 1, bone_buffer.GetAddressOf());
      context->GSSetShader(geometry.Get(), nullptr, 0);
      context->SOSetTargets(with_texture ? 2 : 1, out.data(), offsets.data());
      context->Draw(CORNERS, 0);
      context->ClearState();
      const auto read = [&](ID3D11Buffer* buffer, UINT size_bytes) {
        const D3D11_BUFFER_DESC desc = {.ByteWidth = size_bytes, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
        ComPtr<ID3D11Buffer> staging;
        Need(device->CreateBuffer(&desc, nullptr, staging.GetAddressOf()), "staging");
        context->CopyResource(staging.Get(), buffer);
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        Need(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "map");
        std::vector<float> values(size_bytes / 4);
        std::memcpy(values.data(), mapped.pData, size_bytes);
        context->Unmap(staging.Get(), 0);
        return values;
      };
      if (uvs != nullptr) *uvs = read(targets[1].Get(), CORNERS * 8);
      return read(targets[0].Get(), CORNERS * 16);
    };
    std::vector<float> uvs_alone;
    std::vector<float> uvs_kept;
    const auto world = stream(code.data(), code.size(), uv, identity_frame.Get(), (uv ? &uvs_alone : nullptr));
    const auto alone = stream(code.data(), code.size(), false, view_frame.Get(), nullptr);
    const auto kept = uv ? stream(__rys_outside_view_uv, sizeof(__rys_outside_view_uv), true, view_frame.Get(), &uvs_kept)
                         : stream(__rt_outside_view, sizeof(__rt_outside_view), false, view_frame.Get(), nullptr);
    size_t off = 0;
    size_t not_kept = 0;
    double spread = 0.0;
    for (UINT corner = 0; corner < CORNERS; ++corner) {
      double largest = 0.0;
      std::array<double, 4> expected = {};
      for (size_t row = 0; row < 4; ++row) {
        for (size_t column = 0; column < 4; ++column) {
          const double place = decal ? (world[(corner * 4) + column] - other_values[0]) / other_values[0] : world[(corner * 4) + column];
          const double term = double(view[(row * 4) + column]) * place;
          expected[row] += term;
          largest = std::max(largest, std::abs(term));
        }
        if (decal) expected[row] = (expected[row] * other_values[0]) + other_values[0];
      }
      spread = std::max(spread, std::abs(double(world[corner * 4]) - world[0]));
      bool here = false;
      for (size_t row = 0; row < 4; ++row) here = here || !(std::abs(expected[row] - alone[(corner * 4) + row]) <= 1e-4 + (1e-5 * largest));
      off += here ? 1 : 0;
      // The add-on's geometry shader keeps a triangle or draws it onto its first corner.
      const UINT first = corner - (corner % 3);
      if (std::memcmp(&kept[size_t{corner} * 4], &alone[size_t{corner} * 4], 16) != 0 && std::memcmp(&kept[size_t{corner} * 4], &alone[size_t{first} * 4], 16) != 0) ++not_kept;
    }
    if (uv) {
      ++with_uv;
      not_kept += (uvs_alone == uvs_kept) ? 0 : 1;
    }
    if (off != 0 || not_kept != 0 || spread < 0.1) std::printf("  %s: %zu corners off the main view, %zu not kept, spread %.3f\n", name.c_str(), off, not_kept, spread);
    CHECK(off == 0 && not_kept == 0 && spread > 0.1);
  }
  std::printf("  %zu shaders checked (%zu with a texture coordinate, %zu of decals), %zu feed a hull shader\n", shaders, with_uv, decals, without_position);
  CHECK(shaders == 46 && decals == 5 && without_position == 2);
}

// ---- T8
// A box's twelve triangles, or with `flat_axis` 0-2 only the two of its low side there; places from the camera.
void AddBox(std::vector<Float3>* triangles, const Float3& low, const Float3& high, int flat_axis = -1) {
  for (int axis = 0; axis < 3; ++axis) {
    for (const bool upper : {false, true}) {
      if (flat_axis >= 0 && (axis != flat_axis || upper)) continue;
      const int u = (axis + 1) % 3;
      const int v = (axis + 2) % 3;
      const auto corner = [&](bool at_u, bool at_v) {
        Float3 place = {};
        place[size_t(axis)] = (upper ? high : low)[size_t(axis)];
        place[size_t(u)] = (at_u ? high : low)[size_t(u)];
        place[size_t(v)] = (at_v ? high : low)[size_t(v)];
        return place;
      };
      triangles->insert(triangles->end(), {corner(false, false), corner(true, false), corner(true, true), corner(false, false), corner(true, true), corner(false, true)});
    }
  }
}

// Whether a triangle stands between `start` and `lamp`, the last 0.5 m (or half the way) free (rt_lights.hlsli).
bool Blocked(const std::vector<Float3>& triangles, const Float3& start, const Float3& lamp) {
  const Float3 way = Minus(lamp, start);
  const double distance = Length(way);
  const double most = 1.0 - (std::min(0.5, 0.5 * distance) / distance);
  const auto cross = [](const Float3& a, const Float3& b) {
    return Float3{(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])};
  };
  for (size_t index = 0; index < triangles.size(); index += 3) {
    const Float3 first = Minus(triangles[index + 1], triangles[index]);
    const Float3 second = Minus(triangles[index + 2], triangles[index]);
    const Float3 across = cross(way, second);
    const double determinant = Dot(first, across);
    if (std::abs(determinant) < 1e-12) continue;
    const Float3 from = Minus(start, triangles[index]);
    const double u = Dot(from, across) / determinant;
    const Float3 turned = cross(from, first);
    const double v = Dot(way, turned) / determinant;
    const double t = Dot(second, turned) / determinant;
    if (u >= 0.0 && v >= 0.0 && u + v <= 1.0 && t > 0.0 && t < most) return true;
  }
  return false;
}

void TestHelper(const std::filesystem::path& repository, const Atlas& atlas) {
  std::printf("T8 the helper's own lamp rays\n");
  const Scene scene = MakeScene(641, 359, false);
  seed = 808;
  // MakeScene's room as triangles, from the camera; behind the camera a person between a lamp and the room.
  std::vector<Float3> room;
  AddBox(&room, {-20.0, -10.0, -1.7}, {20.0, 14.0, 0.0}, 2);
  AddBox(&room, {-20.0, 14.0, -1.7}, {20.0, 0.0, 3.5}, 1);
  AddBox(&room, {-5.0, -10.0, -1.7}, {0.0, 14.0, 3.5}, 0);
  AddBox(&room, {6.0, -10.0, -1.7}, {0.0, 14.0, 2.0}, 0);
  AddBox(&room, {0.8, 6.0, -1.7}, {1.6, 0.0, 30.0}, 1);
  AddBox(&room, {0.8, 6.0, -1.7}, {0.0, 6.8, 30.0}, 0);
  std::vector<Float3> with_person = room;
  AddBox(&with_person, {-0.1, -2.3, -1.7}, {0.5, -1.9, 0.1});
  const std::vector<MadeLamp> lamps = {
      {.place = {scene.camera[0] + 0.1, scene.camera[1] - 4.5, scene.camera[2] + 0.6}, .reach = 20.f, .mask_places = {1, 1, 1, 1, 1, 1}, .squares = {0, 1, 2, 3, 4, 5}},
      {.place = {scene.camera[0] - 7.5, scene.camera[1] + 7.0, scene.camera[2] + 0.5}, .reach = 12.f, .mask_places = {6, 6, 6, 6, 6, 6}, .squares = {6, 7, 8, 9, 10, 11}}};
  const size_t pixels = size_t{scene.width} * scene.height;
  const UINT columns = (scene.width + 7) / 8;
  const UINT rows = (scene.height + 7) / 8;
  // The mask with the helper's bits over `solids`; what it is wrong by against the bits, and those against `with_person`.
  struct Outcome {
    size_t wrong = 0;
    size_t wrong_truth = 0;
    size_t judged = 0;
    size_t at_edges = 0;
    size_t person = 0;
    size_t wall = 0;
  };
  const auto run = [&](const std::vector<Float3>& solids, const std::set<uint32_t>& undrawn) {
    const auto sent = NoteFrames(lamps, ListOf(lamps, scene), scene, 8, atlas, undrawn);
    helper_rays::Request request = {.positions = scene.positions, .width = scene.width, .height = scene.height,
                                    .camera = {float(scene.camera[0]), float(scene.camera[1]), float(scene.camera[2])}, .lights = sent,
                                    .mask_width = std::max(scene.width + BRIDGE_MARGIN, columns * 4), .mask_height = scene.height + BRIDGE_MARGIN + (rows * 2),
                                    .tile_row = scene.height + BRIDGE_MARGIN,
                                    .view_projection = {1.f, 0.f, 0.f, -float(scene.camera[0]), 0.f, 0.f, 1.f, -float(scene.camera[2]),
                                                        0.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, -float(scene.camera[1])}};
    for (const Float3& corner : solids) {
      request.triangles.push_back({float(corner[0] + scene.camera[0]), float(corner[1] + scene.camera[1]), float(corner[2] + scene.camera[2])});
    }
    const auto texels = helper_rays::Trace(repository.string(), (repository / "bin").string(), request);
    PlayedHelper helper;
    UploadHelper(scene, sent, request.mask_width, texels, &helper);
    for (UINT y = 0; y < scene.height; ++y) {
      for (UINT x = 0; x < scene.width; ++x) helper.bits.push_back(texels[(size_t{y} * request.mask_width) + x]);
    }
    for (UINT tile_y = 0; tile_y < rows; ++tile_y) {
      for (UINT tile_x = 0; tile_x < columns; ++tile_x) {
        for (UINT word = 0; word < 8; ++word) helper.tiles.push_back(texels[(size_t{request.tile_row + (tile_y * 2) + (word >> 2)} * request.mask_width) + (tile_x * 4) + (word & 3)]);
      }
    }
    const Wanted wanted = WantedMask(scene, lamps, helper, 3, undrawn);
    const Mask mask = MakeMask(scene.width, scene.height, 3);
    CHECK(ApplyTo(mask, scene, helper.traced));
    Outcome outcome = {.wrong = WrongValues(ReadMask(mask), mask, wanted)};
    for (size_t pixel = 0; pixel < pixels; ++pixel) {
      for (const MadeLamp& lamp : lamps) {
        const uint32_t place = lamp.mask_places[0];
        const int8_t value = wanted.values[(((size_t{place / 4} * pixels) + pixel) * 4) + (place % 4)];
        if (value != 0 && value != 1) continue;
        const Surface surface = SurfaceAt(scene, UINT(pixel % scene.width), UINT(pixel / scene.width), 0.2);
        const Float3 start = Minus(RayStart(scene, surface), scene.camera);
        const Float3 at = Minus(lamp.place, scene.camera);
        const bool blocked = Blocked(with_person, start, at);
        bool edge = surface.planar_edge < 1e-3;
        for (size_t axis = 0; axis < 3 && !edge; ++axis) {
          for (const double step : {-0.01, 0.01}) {
            Float3 moved = at;
            moved[axis] += step;
            edge = edge || Blocked(with_person, start, moved) != blocked;
          }
        }
        if (edge) {
          ++outcome.at_edges;
          continue;
        }
        ++outcome.judged;
        outcome.wrong_truth += (blocked == (value == 1)) ? 0 : 1;
        if (blocked && &lamp == &lamps[1]) ++outcome.wall;
        if (blocked && &lamp == &lamps[0] && !Blocked(room, start, at)) ++outcome.person;
      }
    }
    return outcome;
  };
  const Outcome all = run(with_person, {});
  std::printf("  %zu values wrong against its bits; %zu judged against the triangles: %zu wrong, %zu at a shadow's edge; %zu in the person's shadow, %zu behind the wall\n",
              all.wrong, all.judged, all.wrong_truth, all.at_edges, all.person, all.wall);
  CHECK(all.wrong == 0 && all.wrong_truth == 0 && all.at_edges * 20 < all.judged && all.person > 500 && all.wall > 1000);
  const Outcome undrawn = run(with_person, {0, 1, 2, 3, 4, 5});
  std::printf("  the first lamp's squares not drawn: %zu wrong, %zu of its shadow written\n", undrawn.wrong, undrawn.person);
  CHECK(undrawn.wrong == 0 && undrawn.person == 0 && undrawn.wall > 1000);
  const Outcome gone = run(room, {});
  std::printf("  T5 the person missing from the rays: %s (%zu wrong)\n", gone.wrong_truth > 0 ? "caught" : "NOT CAUGHT", gone.wrong_truth);
  CHECK(gone.wrong_truth > 500);
}

// The pass's GPU time: `lamps_everywhere` lamps that reach every pixel.
void MeasurePass() {
  const Scene scene = MakeScene(3840, 2160);
  const Atlas atlas = MakeAtlas(ATLAS);
  for (const int count : {1, 8, 16, 32}) {
    std::vector<MadeLamp> lamps;
    for (int index = 0; index < count; ++index) {
      MadeLamp lamp;
      lamp.place = {scene.camera[0] + Random(-1.f, 1.f), scene.camera[1] + Random(0.f, 3.f), 1.5 + (0.01 * index)};
      lamp.reach = 40.f;
      for (uint32_t face = 0; face < 6; ++face) {
        lamp.mask_places[face] = 1 + (uint32_t(index) % 11);
        lamp.squares[face] = uint32_t(index * 6) + face;
      }
      lamps.push_back(lamp);
    }
    const auto sent = NoteFrames(lamps, ListOf(lamps, scene), scene, 32, atlas);
    const PlayedHelper helper = PlayHelper(scene, sent, [](UINT x, UINT y, uint32_t light) { return ((x / 16) + (y / 16) + light) % 2 == 0; });
    const Mask mask = MakeMask(scene.width, scene.height, 3);
    std::vector<double> times;
    for (int run = 0; run < 40; ++run) {
      ComPtr<ID3D11Query> disjoint;
      std::array<ComPtr<ID3D11Query>, 2> stamps;
      const D3D11_QUERY_DESC disjoint_desc = {.Query = D3D11_QUERY_TIMESTAMP_DISJOINT};
      const D3D11_QUERY_DESC stamp_desc = {.Query = D3D11_QUERY_TIMESTAMP};
      Need(device->CreateQuery(&disjoint_desc, disjoint.GetAddressOf()), "query");
      for (auto& stamp : stamps) Need(device->CreateQuery(&stamp_desc, stamp.GetAddressOf()), "query");
      context->Begin(disjoint.Get());
      context->End(stamps[0].Get());
      ApplyTo(mask, scene, helper.traced);
      context->End(stamps[1].Get());
      context->End(disjoint.Get());
      D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock = {};
      while (context->GetData(disjoint.Get(), &clock, sizeof(clock), 0) != S_OK) Sleep(1);
      std::array<UINT64, 2> ticks = {};
      for (size_t index = 0; index < 2; ++index) context->GetData(stamps[index].Get(), &ticks[index], sizeof(UINT64), 0);
      if (!clock.Disjoint) times.push_back(1000.0 * double(ticks[1] - ticks[0]) / double(clock.Frequency));
    }
    std::ranges::sort(times);
    std::printf("  %2d lamps at every pixel, 3840 x 2160: %.3f ms (of %zu runs: least %.3f, most %.3f)\n", count, times[times.size() / 2], times.size(), times.front(), times.back());
  }
}

}  // namespace

int main(int argc, char** argv) {
  if (argc == 2 && std::strcmp(argv[1], "score") == 0) {  // T1's score alone, no device
    TestScore();
    return (failures == 0) ? 0 : 1;
  }
  if (argc < 5) {
    std::printf("usage: ryse_torch_shadows.exe score | <repository> <the game's dumped csos> <0x488BF732.cs_5_0.cso> <the packs' csos> [time]\n");
    return 2;
  }
  const std::filesystem::path repository = argv[1];
  const std::filesystem::path dumps = argv[2];
  Need(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf()),
       "device");
  if (argc > 5 && std::strcmp(argv[5], "time") == 0) {
    MeasurePass();
    return 0;
  }
  const Atlas atlas = MakeAtlas(ATLAS);
  const Scene odd = MakeScene(641, 359);
  const Scene large = MakeScene(1280, 720);
  Part("T1", [&] { TestList(odd); });
  std::printf("T2 the mask\n");
  Part("T2", [&] {
    for (const UINT slices : {3u, 5u}) {
      CHECK(TestMask(odd, slices, atlas) == 0);
      CHECK(TestMask(large, slices, atlas) == 0);
    }
    CHECK(TestMask(odd, 5, atlas, {}, true, true) == 0);
  });
  Part("T2 moved", [&] {
    CHECK(TestMoved(odd, atlas) == 0);
    std::printf("T2 maps drawn in turns, the atlas packed anew\n");
    const std::string answered = TestTurns(odd, atlas);
    std::printf("  answered by the rays, frame by frame (1: the lamp drawn every frame, 2: the one every second frame): %s\n", answered.c_str());
    CHECK(answered == "111111111111");
  });
  Part("T9 / T6", [&] { TestSameBits(odd, atlas); });
  Part("T3", [&] { TestFaces(); });
  std::printf("T4 the game's own lighting\n");
  const auto game = ReadFile(dumps / "0x897232B5.cs_5_0.cso");
  const auto game_sun = ReadFile(argv[3]);
  const auto& plain = rysesonofrome::tiled_lights_cs::CODE;
  const auto& sun = rysesonofrome::tiled_lights_488bf732_cs::CODE;
  Part("T4", [&] {
    CHECK(TestLighting(odd, game, "0x897232B5", atlas) <= 1e-4);
    CHECK(TestLighting(odd, game_sun, "0x488BF732", atlas) <= 1e-4);
    CHECK(TestLighting(odd, ReadFile(std::filesystem::path(argv[4]) / "0xCDB59F36.cs_5_0.cso"), "0xCDB59F36", atlas) <= 1e-4);
    CHECK(TestLighting(odd, {plain.begin(), plain.end()}, "our 0x897232B5", atlas) <= 1e-4);
    CHECK(TestLighting(odd, {sun.begin(), sun.end()}, "our 0x488BF732", atlas) <= 1e-4);
  });

  std::printf("T5 planted faults (each must be caught)\n");
  Part("T5", [&] {
    const auto caught = [](const char* fault, bool seen) {
      std::printf("  %s: %s\n", fault, seen ? "caught" : "NOT CAUGHT");
      CHECK(seen);
    };
    quiet = true;
    const size_t wrong_channel = TestMask(odd, 3, atlas, [](std::vector<MadeLamp>* lamps) { (*lamps)[2].mask_places[0] ^= 1u; (*lamps)[2].mask_places[2] ^= 1u; }, false);
    const size_t wrong_slice = TestMask(odd, 3, atlas, [](std::vector<MadeLamp>* lamps) { for (auto& place : (*lamps)[2].mask_places) place = (place + 4) % 12; }, false);
    const auto mask_wrong = [&] { return TestMask(odd, 3, atlas, {}, false); };
    const size_t no_face = WithShader(repository, "const uint face_word = lamps[index].faces[face];", "const uint face_word = lamps[index].faces[0];", mask_wrong);
    const size_t world_metres = WithShader(repository, "float4(from_camera, 1.f)", "game_place", mask_wrong);
    const std::string away = "if (planar && dot(normal, to_traced) <= start_offset + (TURNED_AWAY_MARGIN * traced_distance)) continue;";
    const size_t old_lamp = WithShader(repository, "const float4 traced_lamp = rt_light_positions[light];", "const float4 traced_lamp = lamps[min(first_records[light >> 2u][light & 3u], 127u)].place_reach;",
                                       [&] { return TestMoved(odd, atlas, false); });
    const size_t no_away = WithShader(repository, away, "", mask_wrong);
    const size_t undrawn = WithShader(repository, "if ((face_word & FACE_TRACED) == 0u) continue;", "", mask_wrong);
    const size_t middle = WithShader(repository, "((at.x - 0.5f) * across) + ((at.y - 0.5f) * down)", "(at.x * across) + (at.y * down)", mask_wrong);
    const double away_light = WithShader(repository, away, "", [&] { return TestLighting(odd, game, "", atlas, false); });
    const double metres_light = WithShader(repository, "float4(from_camera, 1.f)", "game_place", [&] { return TestLighting(odd, game, "", atlas, false); });
    const double face_light = WithShader(repository, "const uint face_word = lamps[index].faces[face];", "const uint face_word = lamps[index].faces[0];",
                                         [&] { return TestLighting(odd, game, "", atlas, false); });
    const std::vector<std::array<std::string, 3>> changes = {
        {"the start offset left out of the reach test", "traced_distance + start_offset >= traced_lamp.w", "traced_distance >= traced_lamp.w"},
        {"behind the projector counted as in its cone", "!(projected_w >= 0.f) || ", ""},
        {"the farther of two lamps wins", ">= distance(held_lamp.xyz, position.xyz) * traced_lamp.w", "< distance(held_lamp.xyz, position.xyz) * traced_lamp.w"},
        {"the first of two lamps wins", "traced_distance * held_lamp.w >= distance(held_lamp.xyz, position.xyz) * traced_lamp.w", "true"},
        {"the list's second row read as its first", " + int(slot >> 4), 0", ", 0"},
        {"the bit by the lamp's number, not its place in the list", "(reached_bits >> slot)", "(reached_bits >> (light & 31u))"},
        {"planar at 0.19", "PLANAR_SHARE = 0.202f", "PLANAR_SHARE = 0.19f"},
        {"the depth along the corner's ray", "length(frustum_top_left.xyz + (at.x * across) + (at.y * down))", "length(frustum_top_left.xyz + ((at.x - 0.5f) * across) + ((at.y - 0.5f) * down))"},
        {"only the first record of a place", "index = lamps[index].next", "index = NO_RECORD"},
        {"no margin and no offset for turned-away surfaces", "<= start_offset + (TURNED_AWAY_MARGIN * traced_distance)", "<= 0.f"},
        {"the clip volume's far side open", "any(abs((clipped * 2.f) - 1.f) > 1.f)", "any(clipped < 0.f)"},
    };
    std::vector<size_t> wrong;
    for (const auto& [name, from, to] : changes) {
      wrong.push_back(WithShader(repository, from, to, [&] { return TestMask(odd, 3, atlas, {}, false) + TestMask(odd, 5, atlas, {}, false); }));
    }
    const size_t fifth_bit = WithShader(repository, "((holders_high & channel_bit) != 0u) ? 16u : 0u", "0u", [&] { return TestMask(odd, 5, atlas, {}, false, true); });
    const std::string squares_by_place = TestTurns(odd, atlas, [] { torch::internal::state.row_takes_all = false; });
    const std::string one_frame = TestTurns(odd, atlas, [] {  // as if each face had been whole the frame before
      auto& state = torch::internal::state;
      for (const auto& place_reach : state.last_chosen) {
        for (uint32_t face = 0; face < 6; ++face) state.last_whole.push_back({place_reach, torch::internal::POINT_LIGHT_FACE, face});
      }
    });
    quiet = false;
    for (size_t index = 0; index < changes.size(); ++index) {
      std::printf("  %7zu wrong, ", wrong[index]);
      caught(changes[index][0].c_str(), wrong[index] > 0);
    }
    std::printf("  %7zu wrong, ", fifth_bit);
    caught("the fifth bit of the lamp a channel holds lost", fifth_bit > 0);
    std::printf("  %s, ", squares_by_place.c_str());
    caught("a square the atlas moved left to the map", squares_by_place != "111111111111");
    std::printf("  %s, ", one_frame.c_str());
    caught("a face whole for one frame alone", one_frame != "111111111111");
    caught("a wrong channel", wrong_channel > 0);
    caught("the ray's rule asked of this frame's lamp", old_lamp > 0);
    caught("the lamp's cuts at the pixel's middle", middle > 0);
    caught("the slice after", wrong_slice > 0);
    caught("no face rule", no_face > 0 && face_light > 1e-4);
    caught("the projector in world metres", world_metres > 0 && metres_light > 1e-4);
    caught("no rule for turned-away surfaces", no_away > 0 && away_light > 1e-4);
    caught("a square not drawn counted as drawn", undrawn > 0);
  });

  Part("T8", [&] { TestHelper(repository, atlas); });
  Part("T7 squares", [&] { TestSquares(odd); });
  Part("T7 taking", [&] { TestTaking(odd, atlas); });
  Part("T7 shaders", [&] { TestCasterShaders(argv[4]); });
  torch::Release();
  std::printf("%s: %d failure(s); %.2f GB at most\n", (failures == 0) ? "ALL PASS" : "FAILED", failures, tw_test::PrivateGb(true));
  return (failures == 0) ? 0 : 1;
}
