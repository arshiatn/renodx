// Warhammer III's shaders against the game's on the GPU at 3840 x 2160 (src/games/twwarhammer3; R-618, R-631).
// tests.exe <the game's dumped csos (dump_shader_twwarhammer3_pack\cso)> <the add-on's built csos (build\twwarhammer3.include\embed)> <repo>
//   [<an older build's csos>]; WH3_SHADERS_PART=shadows: parts 4 and 8 to 12 alone; =reflections: parts 6, 7 and 13 alone;
//   =motion: parts 14 to 18 alone.
// 1. Casters the rays take as dynamic (rt_scene streams the game's vertex shader out and makes world positions of its
//    SV_Position with the frame's camera, RT_HOST.camera: the camera buffer's c10-c13 and its inverse): 1C3500F0
//    (siege vertex-push tentacles, against its own world output TEXCOORD1) and 70F4C9F9 (held since batch 3, the reference). Input layouts from each shader's signature (POSITION1-3 and TEXCOORD1 per instance,
//    as the game's vb1), 3 vertices x 6 instances of random positions and rows, c10-c13 a perspective view-projection, cb1 /
//    cb2 random (wind, pushes): world from SV_Position within 1 cm of rows x vertex (or the shader's world output). CONTROL:
//    another camera's inverse misses by metres. Without the game's t1 / t2, 1C3500F0's push is 0 here.
// 2. Reflection Quality: the water march EF6B7767 (the game's bytes) against ssr_game_march (ours, swapped in off 1) on a
//    3840 x 2160 scene (the march at half size): a camera 10 m over water looking 12 degrees down, posts and a far wall, the G-buffer's water flag and
//    8 levels of hierarchical depth. With b1 unbound, steps 0 and steps 100 ours gives the game's bits; 25 steps fewer hits,
//    400 at least as many. Again with every other texel of the hierarchical depth above the water near the camera (the march
//    steps texel by texel there): 100 steps end rays, 400 more hits. CONTROL: 25 steps differ from the game's.
// 3. Modded Auto Exposure: the game's auto exposure 1E448816 against ours (shaders/autoexposure00) on a 3840 x 2160 light of
//    random luma with 16 focal points, from a last brightness of 0.8 and of 0 (its first frame: 1): with the row off ours gives
//    the game's bits; with a fire (luma 500) on one focal point's cross the game's brightness falls, ours with the row on
//    (2 stops) stays within 5% of the frame without the fire. CONTROL: ours with the row on differs from the game's.
// 4. Bend / the rays over the kept maps: the sun masks' (E6BCBA8A; F09472EC with the in-game shadows off) contact march off
//    through the add-on's own route (sun_shadows.hpp) = the game's with the flag 0. CONTROL: the game's flag 1 shadows pixels.
// 5. Torch shadows under the rays: the 4 light PS that read the game's point shadow map keep the map for a light the rays don't
//    trace and take the rays' shadow in place of it for one they do (judged against the game's shadowed PS with a lit map; its
//    unshadowed twin is another program: how far that lit-map light is from the twin's is an info line).
//    CONTROL: the twin is more than 1e-5 of the value from the map's light.
// The comparisons with the game's (or an older build's) values are gates at 4K on the card (BYTE_GATE).
// 6. Ray-Traced Specular Occlusion (with an older build's csos): reflection00's cubes dimmed by t46 alone, not
//    by the AO too. CONTROL: the older build's take the AO.
// 7. Skip the Game's Reflection Passes: under the rays everywhere reflection00 reads neither the hits nor the light's mips 1-7.
//    CONTROLS: the rays' light, the light's mip 0 alpha and, without the rays, the hits change the output.
// 8. The two sun light builds without a sun shadow of their own take the rays' and Bend's as their shadowed twins do.
// 9. The rays' cut-outs by the game's own discards: 16 by hand and every mask behind a row.
// 10. The upscaler's optional inputs in the colour input's space.
// 11. Far Tree Shadows' cards turned to the sun = the game's cards seen from there, leaning under a high sun (within 1 cm).
//    CONTROL: the older build's stand upright.
// 12. The shared Patch gives every other way's bytes as before 2026-12-22, over every Total War game's dumped pixel shaders.
// 13. Ray-Traced Reflections: the AO dims none of the rays' light in reflection00; the game's own reflections keep it.
//    CONTROLS: the older build's rays take the AO, and so does the game's water without the rays.
// 14. The motion of unit banners and of three shaders with a push behind the bones: last frame's place out of their instance record
//     (dxbc.hpp), against the game's own draw of last frame. And the game's own motion with the test on last frame's w.
// 15. The end of a device takes its own shaders with the test on last frame's w (object_motion.hpp), not another device's: they are made
//     while the game loads, never again at a draw.
// 16. The leaves are cut the same every frame, where the game cuts them without its TAA.
// 17. Lava, drawn after the game's motion fill, has the motion the fill would have given it.
// 18. No banner stands in the rays' scene: the game gives them no shadow.
// Parts 8 to 11 compare on the GPU (their bars leave the driver's rounding its room).
#include <windows.h>
#include <d3d11.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <random>
#include <regex>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "sun_patch.h"  // run.ps1: this tree's screen_space_shadows::Patch / PatchAmbient, and Patch before 2026-12-22

#include "../tw_device.hpp"
#include "../tw_particle_history/mock_reshade.hpp"
#include "../../src/games/twwarhammer3/object_motion.hpp"
#include "../../src/games/twwarhammer3/shared.h"
#include "../../src/games/twwarhammer3/sun_shadows.hpp"
#include "../../src/games/twwarhammer3/velocity_pixel_shaders.hpp"

// The add-on's log needs a module with ReShade's names: this program.
extern "C" __declspec(dllexport) const char* const NAME = "Warhammer III shader test";
extern "C" __declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
extern "C" __declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }

using Microsoft::WRL::ComPtr;
using Matrix = std::array<double, 16>;  // rows acting on column vectors (the camera buffer's registers, row by row)

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;
static int failures = 0;

#define CHECK(x, ...)                                  \
  do {                                                 \
    if (!(x)) {                                        \
      std::printf("FAIL line %d: %s: ", __LINE__, #x); \
      std::printf(__VA_ARGS__);                        \
      std::printf("\n");                               \
      ++failures;                                      \
    }                                                  \
  } while (false)

// A comparison with the game's (or an older build's) values: `exact`, and `smoke`: no NaN where the reference has a number. Both are
// gates.
#define BYTE_GATE(exact, smoke, ...) \
  do {                               \
    CHECK(exact, __VA_ARGS__);       \
    CHECK(smoke, __VA_ARGS__);       \
  } while (false)

// Values NaN in `ours` where `reference` has a number (BYTE_GATE's `smoke`).
static int NewNans(const std::vector<float>& ours, const std::vector<float>& reference) {
  int values = 0;
  for (size_t i = 0; i < std::min(ours.size(), reference.size()); ++i) values += (std::isnan(ours[i]) && !std::isnan(reference[i])) ? 1 : 0;
  return values;
}

static std::vector<uint8_t> ReadFile(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

static Matrix Multiply(const Matrix& a, const Matrix& b) {
  Matrix out = {};
  for (int r = 0; r < 4; ++r) {
    for (int c = 0; c < 4; ++c) {
      for (int k = 0; k < 4; ++k) out[r * 4 + c] += a[r * 4 + k] * b[k * 4 + c];
    }
  }
  return out;
}

static Matrix Inverse(Matrix m) {
  Matrix inverse = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  for (int column = 0; column < 4; ++column) {
    int pivot = column;
    for (int r = column + 1; r < 4; ++r) {
      if (std::fabs(m[r * 4 + column]) > std::fabs(m[pivot * 4 + column])) pivot = r;
    }
    for (int c = 0; c < 4; ++c) {
      std::swap(m[column * 4 + c], m[pivot * 4 + c]);
      std::swap(inverse[column * 4 + c], inverse[pivot * 4 + c]);
    }
    const double scale = 1.0 / m[column * 4 + column];
    for (int c = 0; c < 4; ++c) {
      m[column * 4 + c] *= scale;
      inverse[column * 4 + c] *= scale;
    }
    for (int r = 0; r < 4; ++r) {
      if (r == column) continue;
      const double factor = m[r * 4 + column];
      for (int c = 0; c < 4; ++c) {
        m[r * 4 + c] -= factor * m[column * 4 + c];
        inverse[r * 4 + c] -= factor * inverse[column * 4 + c];
      }
    }
  }
  return inverse;
}

static std::array<double, 4> Transform(const Matrix& m, const std::array<double, 4>& v) {
  std::array<double, 4> out = {};
  for (int r = 0; r < 4; ++r) {
    for (int k = 0; k < 4; ++k) out[r] += m[r * 4 + k] * v[k];
  }
  return out;
}

// The game's projection: depth 0 at near, 1 at far, view z forward.
static Matrix Projection(double vertical_fov, double aspect, double near_plane, double far_plane) {
  const double f = 1.0 / std::tan(0.5 * vertical_fov);
  return {f / aspect, 0, 0, 0, 0, f, 0, 0, 0, 0, far_plane / (far_plane - near_plane), -far_plane * near_plane / (far_plane - near_plane), 0, 0, 1, 0};
}

// A camera at `eye` looking along +z turned by `yaw` and down by `pitch`.
static Matrix View(const std::array<double, 3>& eye, double yaw, double pitch) {
  const double cy = std::cos(yaw);
  const double sy = std::sin(yaw);
  const double cp = std::cos(pitch);
  const double sp = std::sin(pitch);
  const std::array<double, 3> right = {cy, 0, -sy};
  const std::array<double, 3> up = {sy * sp, cp, cy * sp};
  const std::array<double, 3> forward = {sy * cp, -sp, cy * cp};
  const auto dot = [&eye](const std::array<double, 3>& axis) { return axis[0] * eye[0] + axis[1] * eye[1] + axis[2] * eye[2]; };
  return {right[0], right[1], right[2], -dot(right), up[0], up[1], up[2], -dot(up), forward[0], forward[1], forward[2], -dot(forward), 0, 0, 0, 1};
}

static ComPtr<ID3D11Buffer> ConstantBuffer(const void* data, UINT size) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = (size + 15) & ~15u, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  std::vector<uint8_t> padded(desc.ByteWidth, 0);
  std::memcpy(padded.data(), data, size);
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = padded.data()};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, &initial, &buffer);
  return buffer;
}

// The game's camera buffer (b0 "camera", 66 registers, its matrices row by row) over `width` x `height` targets.
static std::array<float, 66 * 4> CameraBuffer(const std::array<double, 3>& eye, const Matrix& view, const Matrix& projection, float near_plane,
                                              float far_plane, UINT width, UINT height) {
  std::array<float, 66 * 4> camera = {};
  const auto put = [&camera](int base, const Matrix& m) {
    for (int k = 0; k < 16; ++k) camera[base * 4 + k] = static_cast<float>(m[k]);
  };
  const Matrix view_projection = Multiply(projection, view);
  for (int k = 0; k < 3; ++k) camera[k] = static_cast<float>(eye[k]);
  put(2, view);
  put(6, projection);
  put(10, view_projection);
  put(18, Inverse(view));
  put(26, Inverse(projection));
  put(30, Inverse(view_projection));
  camera[34 * 4] = near_plane;
  camera[34 * 4 + 1] = far_plane;
  for (int reg : {37, 39, 41}) {
    camera[reg * 4] = static_cast<float>(width);
    camera[reg * 4 + 1] = static_cast<float>(height);
    camera[reg * 4 + 2] = 1.f / static_cast<float>(width);
    camera[reg * 4 + 3] = 1.f / static_cast<float>(height);
  }
  return camera;
}

// ------------------------------------------------------------------------------------------------------------- casters
static void TestCaster(const std::string& pack, const std::string& spec) {
  const std::string hash = spec.substr(0, spec.find(':'));
  std::string world_semantic;
  UINT world_index = 0;
  if (const size_t colon = spec.find(':'); colon != std::string::npos) {
    const size_t second = spec.find(':', colon + 1);
    world_semantic = spec.substr(colon + 1, second - colon - 1);
    world_index = static_cast<UINT>(std::stoi(spec.substr(second + 1)));
  }
  const std::vector<uint8_t> code = ReadFile(pack + "\\0x" + hash + ".vs_5_0.cso");
  ComPtr<ID3D11ShaderReflection> reflection;
  CHECK(!code.empty() && SUCCEEDED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&reflection))), "%s: no code", hash.c_str());
  if (reflection == nullptr) return;
  D3D11_SHADER_DESC shader_desc = {};
  reflection->GetDesc(&shader_desc);
  std::vector<D3D11_INPUT_ELEMENT_DESC> elements;
  std::vector<std::string> names;
  names.reserve(64);
  UINT offset0 = 0;
  UINT offset1 = 0;
  int position_offset = -1;
  std::array<int, 3> row_offsets = {-1, -1, -1};
  for (UINT p = 0; p < shader_desc.InputParameters; ++p) {
    D3D11_SIGNATURE_PARAMETER_DESC param = {};
    reflection->GetInputParameterDesc(p, &param);
    if (param.SystemValueType != D3D_NAME_UNDEFINED) continue;
    names.emplace_back(param.SemanticName);
    const bool position = names.back() == "POSITION";
    const bool per_instance = (position && param.SemanticIndex >= 1) || (names.back() == "TEXCOORD" && param.SemanticIndex == 1);
    UINT& offset = per_instance ? offset1 : offset0;
    if (position && param.SemanticIndex == 0) position_offset = static_cast<int>(offset);
    if (position && param.SemanticIndex >= 1 && param.SemanticIndex <= 3) row_offsets[param.SemanticIndex - 1] = static_cast<int>(offset);
    const bool is_uint = param.ComponentType == D3D_REGISTER_COMPONENT_UINT32;
    elements.push_back({names.back().c_str(), param.SemanticIndex, is_uint ? DXGI_FORMAT_R32G32B32A32_UINT : DXGI_FORMAT_R32G32B32A32_FLOAT,
                        per_instance ? 1u : 0u, offset, per_instance ? D3D11_INPUT_PER_INSTANCE_DATA : D3D11_INPUT_PER_VERTEX_DATA,
                        per_instance ? 1u : 0u});
    offset += 16;
  }
  ComPtr<ID3D11InputLayout> layout;
  CHECK(position_offset >= 0 && row_offsets[2] >= 0
            && SUCCEEDED(device->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()), code.data(), code.size(), &layout)),
        "%s: no layout (position %d, rows %d %d %d)", hash.c_str(), position_offset, row_offsets[0], row_offsets[1], row_offsets[2]);
  if (layout == nullptr) return;
  constexpr UINT VERTICES = 3;
  constexpr UINT INSTANCES = 6;
  std::mt19937 random(12345);
  std::uniform_real_distribution<float> any(-1.f, 1.f);
  std::vector<float> vertex_data(VERTICES * offset0 / 4);
  for (float& value : vertex_data) value = any(random);
  std::vector<float> instance_data(INSTANCES * offset1 / 4);
  for (float& value : instance_data) value = any(random);
  constexpr std::array<std::array<float, 3>, INSTANCES> PLACES = {{{0.f, 0.f, 50.f}, {10.f, 2.f, 30.f}, {-20.f, 0.f, 80.f}, {20.f, 1.f, 120.f}, {0.f, -3.f, 15.f}, {5.f, 8.f, 60.f}}};
  for (UINT i = 0; i < INSTANCES; ++i) {
    float* instance = &instance_data[i * offset1 / 4];
    const float angle = 0.3f * static_cast<float>(i) + 0.1f;
    const float scale = 1.f + 0.1f * static_cast<float>(i);
    const std::array<std::array<float, 4>, 3> rows = {{{scale * std::cos(angle), 0.f, scale * std::sin(angle), PLACES[i][0]},
                                                       {0.f, scale, 0.f, PLACES[i][1]},
                                                       {-scale * std::sin(angle), 0.f, scale * std::cos(angle), PLACES[i][2]}}};
    for (int r = 0; r < 3; ++r) std::memcpy(instance + row_offsets[r] / 4, rows[r].data(), 16);
  }
  // The camera buffer: c10-c13 the view-projection (66 registers, as the game's), time 1.7 at c35.
  const Matrix projection = Projection(1.0472, 1.777, 1.0, 13000.0);
  const Matrix view_projection = Multiply(projection, View({1.0, 5.0, -10.0}, 0.2, 0.0));
  const Matrix other = Multiply(projection, View({1.0, 5.0, -10.0}, 0.25, 0.0));
  std::array<float, 66 * 4> camera = {};
  for (int k = 0; k < 16; ++k) camera[10 * 4 + k] = static_cast<float>(view_projection[k]);
  camera[35 * 4] = 1.7f;
  const ComPtr<ID3D11Buffer> camera_buffer = ConstantBuffer(camera.data(), sizeof(camera));
  D3D11_BUFFER_DESC vb_desc = {.ByteWidth = static_cast<UINT>(vertex_data.size() * 4), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_VERTEX_BUFFER};
  D3D11_SUBRESOURCE_DATA vb_data = {.pSysMem = vertex_data.data()};
  ComPtr<ID3D11Buffer> vertices;
  device->CreateBuffer(&vb_desc, &vb_data, &vertices);
  vb_desc.ByteWidth = static_cast<UINT>(instance_data.size() * 4);
  vb_data.pSysMem = instance_data.data();
  ComPtr<ID3D11Buffer> instances;
  device->CreateBuffer(&vb_desc, &vb_data, &instances);

  std::vector<D3D11_SO_DECLARATION_ENTRY> declaration = {{.SemanticName = "SV_POSITION", .SemanticIndex = 0, .ComponentCount = 4}};
  if (!world_semantic.empty()) declaration.push_back({.SemanticName = world_semantic.c_str(), .SemanticIndex = world_index, .ComponentCount = 4});
  UINT so_stride = 16 * static_cast<UINT>(declaration.size());
  const UINT floats_per_vertex = so_stride / 4;
  ComPtr<ID3D11VertexShader> vs;
  ComPtr<ID3D11GeometryShader> gs;
  device->CreateVertexShader(code.data(), code.size(), nullptr, &vs);
  CHECK(SUCCEEDED(device->CreateGeometryShaderWithStreamOutput(code.data(), code.size(), declaration.data(), static_cast<UINT>(declaration.size()),
                                                               &so_stride, 1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr, &gs)),
        "%s: no stream output", hash.c_str());
  if (gs == nullptr) return;
  D3D11_BUFFER_DESC so_desc = {.ByteWidth = 1 << 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_STREAM_OUTPUT};
  ComPtr<ID3D11Buffer> so;
  device->CreateBuffer(&so_desc, nullptr, &so);
  so_desc.Usage = D3D11_USAGE_STAGING;
  so_desc.BindFlags = 0;
  so_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Buffer> staging;
  device->CreateBuffer(&so_desc, nullptr, &staging);
  const std::array<ID3D11Buffer*, 2> buffers = {vertices.Get(), instances.Get()};
  const std::array<UINT, 2> strides = {offset0, offset1};
  const std::array<UINT, 2> offsets = {0, 0};
  context->IASetVertexBuffers(0, 2, buffers.data(), strides.data(), offsets.data());
  context->IASetInputLayout(layout.Get());
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(vs.Get(), nullptr, 0);
  // cb1 and cb2 (rigid_config, the material's: wind, push) random, so a shader that moves its vertices moves them.
  std::array<float, 64 * 4> random_constants = {};
  for (float& value : random_constants) value = any(random);
  const ComPtr<ID3D11Buffer> random_buffer = ConstantBuffer(random_constants.data(), sizeof(random_constants));
  const std::array<ID3D11Buffer*, 3> constant_buffers = {camera_buffer.Get(), random_buffer.Get(), random_buffer.Get()};
  context->VSSetConstantBuffers(0, 3, constant_buffers.data());
  context->GSSetShader(gs.Get(), nullptr, 0);
  context->PSSetShader(nullptr, nullptr, 0);
  UINT so_offset = 0;
  context->SOSetTargets(1, so.GetAddressOf(), &so_offset);
  context->DrawInstanced(VERTICES, INSTANCES, 0, 0);
  ID3D11Buffer* none = nullptr;
  context->SOSetTargets(1, &none, &so_offset);
  context->GSSetShader(nullptr, nullptr, 0);
  context->VSSetShader(nullptr, nullptr, 0);
  context->CopyResource(staging.Get(), so.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
  std::vector<float> clip(VERTICES * INSTANCES * floats_per_vertex);
  std::memcpy(clip.data(), mapped.pData, clip.size() * 4);
  context->Unmap(staging.Get(), 0);

  const auto worst = [&](const Matrix& camera_used) {
    const Matrix inverse = Inverse(camera_used);
    double error = 0.0;
    for (UINT i = 0; i < INSTANCES; ++i) {
      const float* instance = &instance_data[i * offset1 / 4];
      for (UINT v = 0; v < VERTICES; ++v) {
        const float* position = &vertex_data[v * offset0 / 4 + position_offset / 4];
        const float* c = &clip[(i * VERTICES + v) * floats_per_vertex];
        const auto world = Transform(inverse, {c[0], c[1], c[2], c[3]});
        for (int r = 0; r < 3; ++r) {
          const float* row = instance + row_offsets[r] / 4;
          const double expected = world_semantic.empty()
                                      ? double(row[0]) * position[0] + double(row[1]) * position[1] + double(row[2]) * position[2] + row[3]
                                      : double(c[4 + r]);
          error = std::max(error, std::fabs(world[r] / world[3] - expected));
        }
      }
    }
    return error;
  };
  const double error = worst(view_projection);
  const double control = worst(other);
  std::printf("caster %s: %zu inputs (vb0 %u, vb1 %u bytes), world from SV_Position against %s: largest error %.6f m; CONTROL another camera %.3f m\n",
              hash.c_str(), elements.size(), offset0, offset1, world_semantic.empty() ? "rows x vertex" : spec.c_str(), error, control);
  CHECK(error < 0.01, "%s: world from SV_Position %.6f m off", hash.c_str(), error);
  CHECK(control > 0.1, "%s: CONTROL another camera only %.6f m off", hash.c_str(), control);
}

// --------------------------------------------------------------------------------------------------------- the march
constexpr UINT MARCH_WIDTH = 3840;
constexpr UINT MARCH_HEIGHT = 2160;
constexpr UINT DEPTH_LEVELS = 8;
constexpr float NEAR_TEXEL = 0.0005f;

struct MarchScene {
  std::vector<float> normals;   // t0: the normal (two numbers in 0..1), rgba
  std::vector<float> colours;   // t1
  std::vector<float> surfaces;  // t2: metal, roughness, -, flags / 255
  std::vector<std::vector<float>> depth_levels;  // t4: nearest, farthest
  std::vector<bool> water;      // at the hierarchical depth's first level (all four pixels water)
  std::array<float, 66 * 4> camera = {};
};

static MarchScene BuildMarchScene() {
  MarchScene scene;
  const std::array<double, 3> eye = {0.0, 10.0, 0.0};
  const Matrix view = View(eye, 0.0, 0.2094);
  const Matrix projection = Projection(1.0472, static_cast<double>(MARCH_WIDTH) / MARCH_HEIGHT, 1.0, 2000.0);
  const Matrix view_projection = Multiply(projection, view);
  const Matrix inverse_view_projection = Inverse(view_projection);
  scene.camera = CameraBuffer(eye, view, projection, 1.f, 2000.f, MARCH_WIDTH, MARCH_HEIGHT);
  // Posts (x, z, width, height) and a wall at z 400, 80 m high; the water at y 0.
  std::mt19937 random(777);
  std::uniform_real_distribution<double> uniform(0.0, 1.0);
  std::vector<std::array<double, 4>> posts;
  for (int i = 0; i < 40; ++i) posts.push_back({-80.0 + 160.0 * uniform(random), 40.0 + 300.0 * uniform(random), 1.0 + 2.0 * uniform(random), 4.0 + 30.0 * uniform(random)});
  const size_t pixels = static_cast<size_t>(MARCH_WIDTH) * MARCH_HEIGHT;
  scene.normals.assign(pixels * 4, 0.5f);
  scene.colours.assign(pixels * 4, 0.9f);
  scene.surfaces.assign(pixels * 4, 0.f);
  std::vector<float> depth(pixels, 1.f);
  std::vector<bool> water_pixel(pixels, false);
  for (UINT y = 0; y < MARCH_HEIGHT; ++y) {
    for (UINT x = 0; x < MARCH_WIDTH; ++x) {
      const double ndc_x = (x + 0.5) / MARCH_WIDTH * 2.0 - 1.0;
      const double ndc_y = 1.0 - (y + 0.5) / MARCH_HEIGHT * 2.0;
      auto far_point = Transform(inverse_view_projection, {ndc_x, ndc_y, 1.0, 1.0});
      const std::array<double, 3> direction = {far_point[0] / far_point[3] - eye[0], far_point[1] / far_point[3] - eye[1], far_point[2] / far_point[3] - eye[2]};
      double nearest = 1e30;
      std::array<double, 3> normal = {0, 0, -1};
      bool is_water = false;
      if (direction[1] < 0.0) {
        nearest = -eye[1] / direction[1];
        normal = {0, 1, 0};
        is_water = true;
      }
      if (direction[2] > 0.0) {
        const double t = (400.0 - eye[2]) / direction[2];
        if (t < nearest && eye[1] + t * direction[1] <= 80.0) {
          nearest = t;
          normal = {0, 0, -1};
          is_water = false;
        }
      }
      for (const auto& post : posts) {
        const std::array<double, 3> low = {post[0], 0.0, post[1]};
        const std::array<double, 3> high = {post[0] + post[2], post[3], post[1] + post[2]};
        double enter = 0.0;
        double leave = 1e30;
        int axis_in = -1;
        bool miss = false;
        for (int a = 0; a < 3 && !miss; ++a) {
          if (std::fabs(direction[a]) < 1e-12) {
            miss = eye[a] < low[a] || eye[a] > high[a];
            continue;
          }
          double t0 = (low[a] - eye[a]) / direction[a];
          double t1 = (high[a] - eye[a]) / direction[a];
          if (t0 > t1) std::swap(t0, t1);
          if (t0 > enter) {
            enter = t0;
            axis_in = a;
          }
          leave = std::min(leave, t1);
          miss = enter > leave;
        }
        if (!miss && axis_in >= 0 && enter < nearest) {
          nearest = enter;
          normal = {0, 0, 0};
          normal[axis_in] = direction[axis_in] > 0 ? -1.0 : 1.0;
          is_water = false;
        }
      }
      const size_t i = static_cast<size_t>(y) * MARCH_WIDTH + x;
      if (nearest < 1e29) {
        const auto clip = Transform(view_projection, {eye[0] + nearest * direction[0], eye[1] + nearest * direction[1], eye[2] + nearest * direction[2], 1.0});
        depth[i] = static_cast<float>(clip[2] / clip[3]);
      }
      // The normal in view space, in the G-buffer's two numbers (decoded (2x s, 2y s, 2(x^2 + y^2) - 1), s = sqrt(1 - x^2 - y^2)).
      std::array<double, 3> v = {};
      for (int r = 0; r < 3; ++r) v[r] = view[r * 4] * normal[0] + view[r * 4 + 1] * normal[1] + view[r * 4 + 2] * normal[2];
      const double length_squared = std::clamp((v[2] + 1.0) / 2.0, 0.0, 0.999999);
      const double s = std::sqrt(1.0 - length_squared);
      scene.normals[i * 4] = static_cast<float>(0.5 * (v[0] / (2.0 * s)) + 0.5);
      scene.normals[i * 4 + 1] = static_cast<float>(0.5 * (v[1] / (2.0 * s)) + 0.5);
      scene.surfaces[i * 4] = 1.f;
      scene.surfaces[i * 4 + 1] = 0.1f;
      scene.surfaces[i * 4 + 3] = is_water ? 64.f / 255.f : 0.f;
      water_pixel[i] = is_water;
    }
  }
  // The first level: half the size, nearest and farthest of four pixels; then each level of the one below.
  UINT width = MARCH_WIDTH / 2;
  UINT height = MARCH_HEIGHT / 2;
  std::vector<float> level(static_cast<size_t>(width) * height * 2);
  scene.water.assign(static_cast<size_t>(width) * height, false);
  for (UINT y = 0; y < height; ++y) {
    for (UINT x = 0; x < width; ++x) {
      float nearest = 1.f;
      float farthest = 0.f;
      bool all_water = true;
      for (UINT k = 0; k < 4; ++k) {
        const size_t i = static_cast<size_t>(2 * y + k / 2) * MARCH_WIDTH + 2 * x + k % 2;
        nearest = std::min(nearest, depth[i]);
        farthest = std::max(farthest, depth[i]);
        all_water = all_water && water_pixel[i];
      }
      level[(static_cast<size_t>(y) * width + x) * 2] = nearest;
      level[(static_cast<size_t>(y) * width + x) * 2 + 1] = farthest;
      scene.water[static_cast<size_t>(y) * width + x] = all_water;
    }
  }
  scene.depth_levels.push_back(level);
  return scene;
}

static void BuildDepthLevels(MarchScene* scene) {
  scene->depth_levels.resize(1);
  UINT width = MARCH_WIDTH / 2;
  UINT height = MARCH_HEIGHT / 2;
  for (UINT l = 1; l < DEPTH_LEVELS; ++l) {
    const std::vector<float>& below = scene->depth_levels.back();
    const UINT next_width = width / 2;
    const UINT next_height = height / 2;
    std::vector<float> level(static_cast<size_t>(next_width) * next_height * 2);
    for (UINT y = 0; y < next_height; ++y) {
      for (UINT x = 0; x < next_width; ++x) {
        float nearest = 1.f;
        float farthest = 0.f;
        for (UINT k = 0; k < 4; ++k) {
          const size_t i = (static_cast<size_t>(2 * y + k / 2) * width + 2 * x + k % 2) * 2;
          nearest = std::min(nearest, below[i]);
          farthest = std::max(farthest, below[i + 1]);
        }
        level[(static_cast<size_t>(y) * next_width + x) * 2] = nearest;
        level[(static_cast<size_t>(y) * next_width + x) * 2 + 1] = farthest;
      }
    }
    scene->depth_levels.push_back(std::move(level));
    width = next_width;
    height = next_height;
  }
}

static ComPtr<ID3D11ShaderResourceView> PixelTexture(const std::vector<float>& rgba) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = MARCH_WIDTH, .Height = MARCH_HEIGHT, .MipLevels = 1, .ArraySize = 1,
                                     .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                     .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = rgba.data(), .SysMemPitch = MARCH_WIDTH * 16};
  ComPtr<ID3D11Texture2D> texture;
  device->CreateTexture2D(&desc, &data, &texture);
  ComPtr<ID3D11ShaderResourceView> view;
  device->CreateShaderResourceView(texture.Get(), nullptr, &view);
  return view;
}

// The march's t_rw_hit (x 1 a hit, y its weight), two floats a texel. `steps` empty: b1 unbound.
static std::vector<float> RunMarch(const std::vector<uint8_t>& code, const MarchScene& scene, std::optional<uint32_t> steps) {
  ComPtr<ID3D11ComputeShader> shader;
  CHECK(SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, &shader)), "march shader");
  if (shader == nullptr) return {};
  std::array<ComPtr<ID3D11ShaderResourceView>, 5> views = {PixelTexture(scene.normals), PixelTexture(scene.colours), PixelTexture(scene.surfaces),
                                                           PixelTexture(scene.colours)};
  const D3D11_TEXTURE2D_DESC depth_desc = {.Width = MARCH_WIDTH / 2, .Height = MARCH_HEIGHT / 2, .MipLevels = DEPTH_LEVELS, .ArraySize = 1,
                                           .Format = DXGI_FORMAT_R32G32_FLOAT, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                           .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  std::array<D3D11_SUBRESOURCE_DATA, DEPTH_LEVELS> depth_data = {};
  for (UINT l = 0; l < DEPTH_LEVELS; ++l) depth_data[l] = {.pSysMem = scene.depth_levels[l].data(), .SysMemPitch = ((MARCH_WIDTH / 2) >> l) * 8};
  ComPtr<ID3D11Texture2D> depth;
  device->CreateTexture2D(&depth_desc, depth_data.data(), &depth);
  device->CreateShaderResourceView(depth.Get(), nullptr, &views[4]);
  const D3D11_TEXTURE2D_DESC hit_desc = {.Width = MARCH_WIDTH / 2, .Height = MARCH_HEIGHT / 2, .MipLevels = 1, .ArraySize = 1,
                                         .Format = DXGI_FORMAT_R32G32_FLOAT, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                         .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
  ComPtr<ID3D11Texture2D> hit;
  device->CreateTexture2D(&hit_desc, nullptr, &hit);
  ComPtr<ID3D11UnorderedAccessView> hit_view;
  device->CreateUnorderedAccessView(hit.Get(), nullptr, &hit_view);
  const ComPtr<ID3D11Buffer> camera = ConstantBuffer(scene.camera.data(), sizeof(scene.camera));
  const std::array<uint32_t, 8> flags = {0, 0, 0, 0, steps.value_or(0)};
  const ComPtr<ID3D11Buffer> flags_buffer = ConstantBuffer(flags.data(), sizeof(flags));
  std::array<ID3D11ShaderResourceView*, 5> raw = {};
  for (size_t i = 0; i < views.size(); ++i) raw[i] = views[i].Get();
  context->CSSetShader(shader.Get(), nullptr, 0);
  context->CSSetShaderResources(0, 5, raw.data());
  context->CSSetUnorderedAccessViews(0, 1, hit_view.GetAddressOf(), nullptr);
  const std::array<ID3D11Buffer*, 2> buffers = {camera.Get(), steps ? flags_buffer.Get() : nullptr};
  context->CSSetConstantBuffers(0, 2, buffers.data());
  context->Dispatch((MARCH_WIDTH / 2 + 15) / 16, (MARCH_HEIGHT / 2 + 15) / 16, 1);
  std::array<ID3D11ShaderResourceView*, 5> no_views = {};
  ID3D11UnorderedAccessView* no_output = nullptr;
  context->CSSetShaderResources(0, 5, no_views.data());
  context->CSSetUnorderedAccessViews(0, 1, &no_output, nullptr);
  D3D11_TEXTURE2D_DESC staging_desc = hit_desc;
  staging_desc.BindFlags = 0;
  staging_desc.Usage = D3D11_USAGE_STAGING;
  staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  device->CreateTexture2D(&staging_desc, nullptr, &staging);
  context->CopyResource(staging.Get(), hit.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
  std::vector<float> out(static_cast<size_t>(MARCH_WIDTH / 2) * (MARCH_HEIGHT / 2) * 2);
  for (UINT y = 0; y < MARCH_HEIGHT / 2; ++y) {
    std::memcpy(&out[static_cast<size_t>(y) * (MARCH_WIDTH / 2) * 2], static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch, (MARCH_WIDTH / 2) * 8);
  }
  context->Unmap(staging.Get(), 0);
  return out;
}

static int Differ(const std::vector<float>& a, const std::vector<float>& b) {
  int texels = 0;
  for (size_t i = 0; i + 1 < std::min(a.size(), b.size()); i += 2) {
    texels += (std::memcmp(&a[i], &b[i], 8) != 0) ? 1 : 0;
  }
  return texels + static_cast<int>(std::max(a.size(), b.size()) - std::min(a.size(), b.size())) / 2;
}

static int Hits(const std::vector<float>& hit) {
  int count = 0;
  for (size_t i = 0; i < hit.size(); i += 2) count += (hit[i] == 1.f) ? 1 : 0;
  return count;
}

static void TestMarch(const std::string& pack, const std::string& built) {
  const std::vector<uint8_t> game = ReadFile(pack + "\\0xEF6B7767.cs_5_0.cso");
  const std::vector<uint8_t> ours = ReadFile(built + "\\ssr_game_march.cso");
  CHECK(!game.empty() && !ours.empty(), "march: no code (%zu, %zu bytes)", game.size(), ours.size());
  if (game.empty() || ours.empty()) return;
  for (const bool checkered : {false, true}) {
    MarchScene scene = BuildMarchScene();
    int water = 0;
    for (const bool w : scene.water) water += w ? 1 : 0;
    if (checkered) {
      // Every other texel that isn't water near the camera: rays above the water step texel by texel.
      std::vector<float>& first = scene.depth_levels[0];
      for (UINT y = 0; y < MARCH_HEIGHT / 2; ++y) {
        for (UINT x = 0; x < MARCH_WIDTH / 2; ++x) {
          const size_t i = static_cast<size_t>(y) * (MARCH_WIDTH / 2) + x;
          if (!scene.water[i] && (x + y) % 2 == 0) first[i * 2] = first[i * 2 + 1] = NEAR_TEXEL;
        }
      }
    }
    BuildDepthLevels(&scene);
    const char* name = checkered ? "checkered" : "posts";
    const auto game_hit = RunMarch(game, scene, std::nullopt);
    const auto unbound = RunMarch(ours, scene, std::nullopt);
    const auto zero = RunMarch(ours, scene, 0u);
    const auto hundred = RunMarch(ours, scene, 100u);
    const auto quarter = RunMarch(ours, scene, 25u);
    const auto four = RunMarch(ours, scene, 400u);
    const auto endless = RunMarch(ours, scene, 100000u);
    std::printf("march %s (%d water texels of %u): the game's %d hits; ours b1 unbound %d texels differ, steps 0 %d, steps 100 %d; hits at 25 / 100 / "
                "400 / 100000 steps %d / %d / %d / %d; CONTROL 25 steps: %d texels differ\n",
                name, water, (MARCH_WIDTH / 2) * (MARCH_HEIGHT / 2), Hits(game_hit), Differ(game_hit, unbound), Differ(game_hit, zero),
                Differ(game_hit, hundred), Hits(quarter), Hits(hundred), Hits(four), Hits(endless), Differ(game_hit, quarter));
    CHECK(Hits(game_hit) > 0, "march %s: no hit at all", name);
    BYTE_GATE(Differ(game_hit, unbound) == 0 && Differ(game_hit, zero) == 0 && Differ(game_hit, hundred) == 0,
              NewNans(unbound, game_hit) == 0 && NewNans(zero, game_hit) == 0 && NewNans(hundred, game_hit) == 0, "march %s: not the game's bits", name);
    CHECK(Hits(quarter) < Hits(hundred), "march %s: 25 steps not fewer hits", name);
    CHECK(Differ(game_hit, quarter) > 0, "march %s: CONTROL 25 steps the game's", name);
    CHECK(Hits(four) >= Hits(hundred), "march %s: 400 steps fewer hits", name);
    if (checkered) CHECK(Hits(four) > Hits(hundred), "march %s: 400 steps no more hits", name);
  }
}

// ----------------------------------------------------------------------------------------------------- auto exposure
constexpr UINT LIGHT_WIDTH = 3840;
constexpr UINT LIGHT_HEIGHT = 2160;

// The brightness the auto exposure writes, from `previous`, over `light` (rgba), with the add-on's settings at b10.
static float RunExposure(const std::vector<uint8_t>& code, const std::vector<float>& light, float previous, float protection) {
  ComPtr<ID3D11ComputeShader> shader;
  CHECK(SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, &shader)), "auto exposure shader");
  if (shader == nullptr) return -1.f;
  const D3D11_TEXTURE2D_DESC desc = {.Width = LIGHT_WIDTH, .Height = LIGHT_HEIGHT, .MipLevels = 1, .ArraySize = 1,
                                     .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                     .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = light.data(), .SysMemPitch = LIGHT_WIDTH * 16};
  ComPtr<ID3D11Texture2D> texture;
  device->CreateTexture2D(&desc, &data, &texture);
  ComPtr<ID3D11ShaderResourceView> view;
  device->CreateShaderResourceView(texture.Get(), nullptr, &view);
  const D3D11_BUFFER_DESC output_desc = {.ByteWidth = 4, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                         .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = 4};
  const D3D11_SUBRESOURCE_DATA output_data = {.pSysMem = &previous};
  ComPtr<ID3D11Buffer> output;
  device->CreateBuffer(&output_desc, &output_data, &output);
  ComPtr<ID3D11UnorderedAccessView> output_view;
  device->CreateUnorderedAccessView(output.Get(), nullptr, &output_view);
  // tone_mapping: brightness 1, auto exposure on. Auto_exposure_cb: 16 focal points (a 4 x 4 grid), radius 8, target 2^-2,
  // adaptation 0.5 a second each way, correction +- 0.5, sensitivity 0.5, a second (the speed limit not reached).
  const std::array<float, 4> tone_mapping = {1.f, 0.f, std::bit_cast<float>(1), 0.f};
  std::array<float, 35 * 4> exposure = {};
  exposure[0] = std::bit_cast<float>(16u);
  for (int i = 0; i < 16; ++i) {
    exposure[(1 + i) * 4] = 0.125f + 0.25f * static_cast<float>(i % 4);
    exposure[(1 + i) * 4 + 1] = 0.125f + 0.25f * static_cast<float>(i / 4);
  }
  exposure[32 * 4 + 2] = std::bit_cast<float>(8u);
  exposure[32 * 4 + 3] = -2.f;
  exposure[33 * 4] = 0.5f;
  exposure[33 * 4 + 1] = 0.5f;
  exposure[33 * 4 + 2] = 0.5f;
  exposure[33 * 4 + 3] = 0.5f;
  exposure[34 * 4] = 1.f;
  ShaderInjectData injection = {};
  injection.auto_exposure_highlight_protection = protection;
  injection.auto_exposure_highlight_headroom_stops = 2.f;
  const std::array<ComPtr<ID3D11Buffer>, 3> buffers = {ConstantBuffer(tone_mapping.data(), sizeof(tone_mapping)),
                                                       ConstantBuffer(exposure.data(), sizeof(exposure)),
                                                       ConstantBuffer(&injection, sizeof(injection))};
  context->CSSetShader(shader.Get(), nullptr, 0);
  context->CSSetShaderResources(0, 1, view.GetAddressOf());
  context->CSSetUnorderedAccessViews(0, 1, output_view.GetAddressOf(), nullptr);
  context->CSSetConstantBuffers(0, 2, buffers[0].GetAddressOf());
  context->CSSetConstantBuffers(10, 1, buffers[2].GetAddressOf());
  context->Dispatch(1, 1, 1);
  ID3D11ShaderResourceView* no_view = nullptr;
  ID3D11UnorderedAccessView* no_output = nullptr;
  context->CSSetShaderResources(0, 1, &no_view);
  context->CSSetUnorderedAccessViews(0, 1, &no_output, nullptr);
  D3D11_BUFFER_DESC staging_desc = {.ByteWidth = 4, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> staging;
  device->CreateBuffer(&staging_desc, nullptr, &staging);
  context->CopyResource(staging.Get(), output.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
  float brightness = 0.f;
  std::memcpy(&brightness, mapped.pData, 4);
  context->Unmap(staging.Get(), 0);
  return brightness;
}

static void TestAutoExposure(const std::string& pack, const std::string& built) {
  const std::vector<uint8_t> game = ReadFile(pack + "\\0x1E448816.cs_5_0.cso");
  const std::vector<uint8_t> ours = ReadFile(built + "\\0x1E448816.cso");
  CHECK(!game.empty() && !ours.empty(), "auto exposure: no code (%zu, %zu bytes)", game.size(), ours.size());
  if (game.empty() || ours.empty()) return;
  std::mt19937 random(4242);
  std::uniform_real_distribution<float> luma(0.f, 0.6f);
  std::vector<float> light(static_cast<size_t>(LIGHT_WIDTH) * LIGHT_HEIGHT * 4);
  for (float& value : light) value = luma(random);
  int same = 0;
  int runs = 0;
  int new_nans = 0;
  for (const float previous : {0.8f, 0.f, 1.3f}) {
    ++runs;
    const float game_brightness = RunExposure(game, light, previous, 0.f);
    const float ours_brightness = RunExposure(ours, light, previous, 0.f);
    same += std::memcmp(&game_brightness, &ours_brightness, 4) == 0 ? 1 : 0;
    new_nans += (std::isnan(ours_brightness) && !std::isnan(game_brightness)) ? 1 : 0;
    std::printf("auto exposure from %.2f: the game's %.8f, ours off %.8f\n", previous, game_brightness, ours_brightness);
  }
  BYTE_GATE(same == runs, new_nans == 0, "auto exposure off: %d of %d not the game's bits", runs - same, runs);
  // A fire on the second focal point's cross (uv 0.375, 0.125; its row: radius 8 texels either side).
  const float calm_game = RunExposure(game, light, 0.8f, 0.f);
  std::vector<float> fire = light;
  constexpr UINT FIRE_X = LIGHT_WIDTH * 3 / 8;
  constexpr UINT FIRE_Y = LIGHT_HEIGHT / 8;
  for (UINT x = FIRE_X - 8; x <= FIRE_X + 8; ++x) {
    for (int c = 0; c < 3; ++c) fire[(static_cast<size_t>(FIRE_Y) * LIGHT_WIDTH + x) * 4 + c] = 500.f;
  }
  const float fire_game = RunExposure(game, fire, 0.8f, 0.f);
  const float fire_ours = RunExposure(ours, fire, 0.8f, 1.f);
  const float calm_ours = RunExposure(ours, light, 0.8f, 1.f);
  std::printf("auto exposure from 0.80, without / with a fire: the game's %.5f / %.5f; ours on %.5f / %.5f\n", calm_game, fire_game,
              calm_ours, fire_ours);
  CHECK(fire_game < 0.95f * calm_game, "the fire doesn't darken the game's (%.5f against %.5f)", fire_game, calm_game);
  CHECK(std::fabs(fire_ours - calm_game) < 0.05f * calm_game, "ours on with the fire %.5f, the game's without %.5f", fire_ours, calm_game);
  CHECK(fire_ours != fire_game, "CONTROL: ours on with the fire is the game's");
}

// ------------------------------------------------------------------------------------- full-screen pixel shader passes
constexpr UINT PASS_WIDTH = 3840;
constexpr UINT PASS_HEIGHT = 2160;

// A camera 3 m over flat ground looking 20 degrees down, posts ahead (x, z, width, height) and a wall at z 40: the device depth of
// each pixel (1 where nothing is hit) and the camera buffer.
struct PassScene {
  std::vector<float> depth;
  std::array<float, 66 * 4> camera = {};
  Matrix view_projection = {};
  Matrix inverse_view_projection = {};
};

static PassScene BuildPassScene() {
  PassScene scene;
  const std::array<double, 3> eye = {0.0, 3.0, 0.0};
  const Matrix view = View(eye, 0.0, 0.35);
  const Matrix projection = Projection(1.0472, static_cast<double>(PASS_WIDTH) / PASS_HEIGHT, 0.5, 500.0);
  scene.view_projection = Multiply(projection, view);
  scene.inverse_view_projection = Inverse(scene.view_projection);
  scene.camera = CameraBuffer(eye, view, projection, 0.5f, 500.f, PASS_WIDTH, PASS_HEIGHT);
  constexpr std::array<std::array<double, 4>, 6> POSTS = {{{-3.0, 8.0, 0.6, 3.0}, {1.0, 10.0, 0.4, 2.0}, {3.5, 14.0, 1.0, 4.0},
                                                          {-1.5, 18.0, 0.5, 1.5}, {0.2, 6.0, 0.3, 0.8}, {-6.0, 25.0, 2.0, 6.0}}};
  scene.depth.assign(static_cast<size_t>(PASS_WIDTH) * PASS_HEIGHT, 1.f);
  for (UINT y = 0; y < PASS_HEIGHT; ++y) {
    for (UINT x = 0; x < PASS_WIDTH; ++x) {
      const double ndc_x = (x + 0.5) / PASS_WIDTH * 2.0 - 1.0;
      const double ndc_y = 1.0 - (y + 0.5) / PASS_HEIGHT * 2.0;
      const auto far_point = Transform(scene.inverse_view_projection, {ndc_x, ndc_y, 1.0, 1.0});
      const std::array<double, 3> direction = {far_point[0] / far_point[3] - eye[0], far_point[1] / far_point[3] - eye[1],
                                               far_point[2] / far_point[3] - eye[2]};
      double nearest = 1e30;
      if (direction[1] < 0.0) nearest = -eye[1] / direction[1];
      if (direction[2] > 0.0) nearest = std::min(nearest, (40.0 - eye[2]) / direction[2]);
      for (const auto& post : POSTS) {
        const std::array<double, 3> low = {post[0], 0.0, post[1]};
        const std::array<double, 3> high = {post[0] + post[2], post[3], post[1] + post[2]};
        double enter = 0.0;
        double leave = 1e30;
        for (int a = 0; a < 3; ++a) {
          double t0 = (low[a] - eye[a]) / direction[a];
          double t1 = (high[a] - eye[a]) / direction[a];
          if (t0 > t1) std::swap(t0, t1);
          enter = std::max(enter, t0);
          leave = std::min(leave, t1);
        }
        if (enter <= leave && enter > 0.0) nearest = std::min(nearest, enter);
      }
      if (nearest >= 1e29) continue;
      const auto clip = Transform(scene.view_projection, {eye[0] + nearest * direction[0], eye[1] + nearest * direction[1],
                                                          eye[2] + nearest * direction[2], 1.0});
      scene.depth[static_cast<size_t>(y) * PASS_WIDTH + x] = static_cast<float>(clip[2] / clip[3]);
    }
  }
  return scene;
}

static ComPtr<ID3D11ShaderResourceView> PassTexture(const std::vector<float>& rgba) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = PASS_WIDTH, .Height = PASS_HEIGHT, .MipLevels = 1, .ArraySize = 1,
                                     .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                     .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = rgba.data(), .SysMemPitch = PASS_WIDTH * 16};
  ComPtr<ID3D11Texture2D> texture;
  device->CreateTexture2D(&desc, &data, &texture);
  ComPtr<ID3D11ShaderResourceView> view;
  device->CreateShaderResourceView(texture.Get(), nullptr, &view);
  return view;
}

// A slices x size x size R32_FLOAT array (the game's point light shadow map: a cube's faces).
static ComPtr<ID3D11ShaderResourceView> ArrayTexture(UINT size, UINT slices, const std::vector<float>& values) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = size, .Height = size, .MipLevels = 1, .ArraySize = slices, .Format = DXGI_FORMAT_R32_FLOAT,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  std::vector<D3D11_SUBRESOURCE_DATA> data(slices);
  for (UINT s = 0; s < slices; ++s) data[s] = {.pSysMem = &values[static_cast<size_t>(s) * size * size], .SysMemPitch = size * 4};
  ComPtr<ID3D11Texture2D> texture;
  device->CreateTexture2D(&desc, data.data(), &texture);
  ComPtr<ID3D11ShaderResourceView> view;
  device->CreateShaderResourceView(texture.Get(), nullptr, &view);
  return view;
}

// A full-screen draw of `code` (a pixel shader) into an R32G32B32A32_FLOAT target: its views at t0.., constants at b0..,
// samplers at s0..; the vertex shader's TEXCOORD0 the uv, POSITION1 / POSITION2 `light` (a point light's colour, its place and
// reach). All four channels back.
static std::vector<float> RunPass(const std::vector<uint8_t>& code, const std::vector<ID3D11ShaderResourceView*>& views,
                                  const std::vector<ID3D11Buffer*>& constants, const std::vector<ID3D11SamplerState*>& samplers,
                                  const std::array<float, 8>& light) {
  static ComPtr<ID3D11VertexShader> full_screen;
  if (!full_screen) {
    const char* source =
        "cbuffer light_vs : register(b0) { float4 colour; float4 place; };"
        "struct O { float4 position : SV_Position; float4 uv : TEXCOORD0; float4 colour : POSITION1; float4 place : POSITION2; };"
        "O main(uint id : SV_VertexID) { O o; float2 uv = float2((id << 1) & 2, id & 2);"
        "o.position = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); o.uv = float4(uv, 0, 0); o.colour = colour; o.place = place; return o; }";
    ComPtr<ID3DBlob> blob;
    if (SUCCEEDED(D3DCompile(source, std::strlen(source), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &blob, nullptr))) {
      device->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &full_screen);
    }
  }
  ComPtr<ID3D11PixelShader> shader;
  CHECK(full_screen && SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, &shader)), "pass shader");
  if (shader == nullptr) return {};
  const D3D11_TEXTURE2D_DESC target_desc = {.Width = PASS_WIDTH, .Height = PASS_HEIGHT, .MipLevels = 1, .ArraySize = 1,
                                            .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                            .BindFlags = D3D11_BIND_RENDER_TARGET};
  ComPtr<ID3D11Texture2D> target;
  device->CreateTexture2D(&target_desc, nullptr, &target);
  ComPtr<ID3D11RenderTargetView> target_view;
  device->CreateRenderTargetView(target.Get(), nullptr, &target_view);
  constexpr std::array<float, 4> CLEAR = {-7.f, -7.f, -7.f, -7.f};
  context->ClearRenderTargetView(target_view.Get(), CLEAR.data());
  const ComPtr<ID3D11Buffer> light_buffer = ConstantBuffer(light.data(), sizeof(light));
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(PASS_WIDTH), .Height = static_cast<float>(PASS_HEIGHT), .MaxDepth = 1.f};
  context->ClearState();
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(full_screen.Get(), nullptr, 0);
  context->VSSetConstantBuffers(0, 1, light_buffer.GetAddressOf());
  context->PSSetShader(shader.Get(), nullptr, 0);
  context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  context->PSSetConstantBuffers(0, static_cast<UINT>(constants.size()), constants.data());
  context->PSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
  context->RSSetViewports(1, &viewport);
  context->OMSetRenderTargets(1, target_view.GetAddressOf(), nullptr);
  context->Draw(3, 0);
  context->ClearState();
  D3D11_TEXTURE2D_DESC staging_desc = target_desc;
  staging_desc.BindFlags = 0;
  staging_desc.Usage = D3D11_USAGE_STAGING;
  staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  device->CreateTexture2D(&staging_desc, nullptr, &staging);
  context->CopyResource(staging.Get(), target.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
  std::vector<float> out(static_cast<size_t>(PASS_WIDTH) * PASS_HEIGHT * 4);
  for (UINT y = 0; y < PASS_HEIGHT; ++y) {
    std::memcpy(&out[static_cast<size_t>(y) * PASS_WIDTH * 4], static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch, PASS_WIDTH * 16);
  }
  context->Unmap(staging.Get(), 0);
  return out;
}

// Values (floats) whose bits differ.
static int DifferentValues(const std::vector<float>& a, const std::vector<float>& b) {
  int values = 0;
  for (size_t i = 0; i < std::min(a.size(), b.size()); ++i) values += (std::memcmp(&a[i], &b[i], 4) != 0) ? 1 : 0;
  return values + static_cast<int>(std::max(a.size(), b.size()) - std::min(a.size(), b.size()));
}

// 4. The sun masks (the game's bytes; E6BCBA8A, and F09472EC of the in-game shadows off) under Bend or the rays over the kept maps:
//    their contact march goes, the rest stays. The scene of BuildPassScene in a low sun from behind the posts; the mask's other
//    shadows lit (the cascades' and the terrain's flags 0, no clouds) so only the march can shadow. The add-on's route
//    (twwarhammer3/sun_shadows.hpp MarchOff, for its MASKS) against the game with the flag 0 written on the CPU: 0 values apart, and
//    the game's constants bound again after. CONTROL: the flag 1 as the game binds it shadows pixels.
static void TestSunMaskMarch(const std::string& pack, uint32_t hash) {
  const bool cascades = hash == 0xE6BCBA8A;
  const std::vector<uint8_t> game = ReadFile(std::format("{}\\0x{:08X}.ps_5_0.cso", pack, hash));
  CHECK(!game.empty(), "sun mask: no code");
  if (game.empty()) return;
  const PassScene scene = BuildPassScene();
  const size_t pixels = static_cast<size_t>(PASS_WIDTH) * PASS_HEIGHT;
  std::vector<float> normals(pixels * 4, 0.5f);
  std::vector<float> materials(pixels * 4, 0.f);
  std::vector<float> depth(pixels * 4, 0.f);
  for (size_t i = 0; i < pixels; ++i) depth[i * 4] = scene.depth[i];
  const auto normals_view = PassTexture(normals);
  const auto materials_view = PassTexture(materials);
  const auto depth_view = PassTexture(depth);
  // shadowmap_PS (40 registers): one cascade split; lighting_VS_PS (30): the sun's direction at c0.yzw, cloud scale 1 at c12.w.
  std::array<float, 40 * 4> shadow_map = {};
  shadow_map[33 * 4 + 3] = 1.f;
  std::array<float, 30 * 4> lighting = {};
  const std::array<float, 3> sun = {0.25f, -0.35f, -0.9f};
  const float sun_length = std::sqrt(sun[0] * sun[0] + sun[1] * sun[1] + sun[2] * sun[2]);
  for (int k = 0; k < 3; ++k) lighting[1 + k] = sun[k] / sun_length;
  lighting[12 * 4 + 3] = 1.f;
  // sss: thickness 0.3 m from 5 m on, +2% a metre; the march (c1.w) as given; the cascades (c2.x) and terrain (c2.y) off.
  const auto sss = [](uint32_t march) {
    std::array<float, 3 * 4> values = {0.3f, 5.f, 0.02f, 0.f, 0.f, 0.f, 0.f, std::bit_cast<float>(march), 0.f, 0.f, 0.f, 0.f};
    return values;
  };
  const ComPtr<ID3D11Buffer> camera = ConstantBuffer(scene.camera.data(), sizeof(scene.camera));
  const ComPtr<ID3D11Buffer> shadow_map_buffer = ConstantBuffer(shadow_map.data(), sizeof(shadow_map));
  const ComPtr<ID3D11Buffer> lighting_buffer = ConstantBuffer(lighting.data(), sizeof(lighting));
  const auto without = sss(0u);
  const auto with = sss(1u);
  const ComPtr<ID3D11Buffer> march_off = ConstantBuffer(without.data(), sizeof(without));
  const ComPtr<ID3D11Buffer> march_on = ConstantBuffer(with.data(), sizeof(with));
  // The add-on's copy of the game's constants; a mask it doesn't know keeps the game's.
  const auto& masks = twwarhammer3::sun_shadows::MASKS;
  const auto mask = std::ranges::find(masks, hash, &twwarhammer3::sun_shadows::Mask::shader_hash);
  CHECK(mask != masks.end(), "sun mask %08X: the add-on doesn't know it", hash);
  ComPtr<ID3D11Buffer> copied = march_on;
  if (mask != masks.end()) {
    twwarhammer3::sun_shadows::MarchOff march;
    context->PSSetConstantBuffers(mask->constants_slot, 1, march_on.GetAddressOf());
    CHECK(march.Bind(context.Get(), mask->constants_slot), "sun mask %08X: the copy is not bound", hash);
    context->PSGetConstantBuffers(mask->constants_slot, 1, copied.ReleaseAndGetAddressOf());
    march.PutBack(context.Get());
    ComPtr<ID3D11Buffer> after;
    context->PSGetConstantBuffers(mask->constants_slot, 1, after.GetAddressOf());
    CHECK(after == march_on && copied != march_on, "sun mask %08X: the game's constants are not bound again", hash);
  }
  const D3D11_SAMPLER_DESC comparison_desc = {.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                              .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                              .ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL, .MaxLOD = D3D11_FLOAT32_MAX};
  const D3D11_SAMPLER_DESC linear_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP,
                                          .AddressV = D3D11_TEXTURE_ADDRESS_WRAP, .AddressW = D3D11_TEXTURE_ADDRESS_WRAP,
                                          .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> comparison;
  ComPtr<ID3D11SamplerState> linear;
  device->CreateSamplerState(&comparison_desc, &comparison);
  device->CreateSamplerState(&linear_desc, &linear);
  const auto run = [&](ID3D11Buffer* sss_buffer) {
    if (cascades) {
      return RunPass(game, {nullptr, nullptr, nullptr, nullptr, normals_view.Get(), materials_view.Get(), depth_view.Get(), nullptr},
                     {camera.Get(), shadow_map_buffer.Get(), lighting_buffer.Get(), sss_buffer}, {comparison.Get(), linear.Get(), linear.Get()}, {});
    }
    return RunPass(game, {nullptr, normals_view.Get(), materials_view.Get(), depth_view.Get(), nullptr}, {camera.Get(), lighting_buffer.Get(), sss_buffer}, {linear.Get()}, {});
  };
  const auto reference = run(march_off.Get());
  const auto ours = run(copied.Get());
  const auto game_march = run(march_on.Get());
  int shadowed = 0;
  int lit = 0;
  for (size_t i = 0; i < pixels; ++i) {
    shadowed += (game_march[i * 4] < 0.999f) ? 1 : 0;
    lit += (reference[i * 4] == 1.f) ? 1 : 0;
  }
  std::printf("sun mask %08X: march off through the add-on's copy against the game's with the flag 0: %d values apart; the game's flag 0 lit at %d of %zu "
              "pixels; CONTROL the game's march on: %d pixels shadowed, %d values apart\n",
              hash, DifferentValues(reference, ours), lit, pixels, shadowed, DifferentValues(reference, game_march));
  // The same program and constants of the same values: the GPU's own values too.
  CHECK(DifferentValues(reference, ours) == 0, "sun mask %08X: the copy's march off is not the game's flag 0", hash);
  CHECK(shadowed > 0 && DifferentValues(reference, game_march) > 0, "sun mask: CONTROL the march shadows nothing");
}

// 5. The light PS that read the game's point shadow map under the rays (twwarhammer3/addon.cpp traced_lights, their copies through
//    rt_local_lights.hlsli RtLocalLightTraced): the scene of BuildPassScene, a light 4 m ahead at 1.5 m, reach 9 m, G-buffer
//    channels 1 - 3 (and the aux one) fixed noise, the depth the scene's, a 32 x 32 x 6 map of random depths; soft edges 0 and 1
//    (the two branches). The game's shadowed PS with its whole map lit (a 1 x 1 x 6 map at FLT_MAX: every compare passed) is the
//    light the rays' shadow scales. Ours (within 1e-5 of the value): nothing at t42, or the rays tracing only a light 1 m away
//    = the game's shadowed PS with its map (an untraced light keeps the game's shadow); the rays tracing this light, reached = the
//    game's shadowed PS with its map lit (the rays' shadow in place of the map's), blocked = no light, a shadow ratio of 0.5 (Torch
//    and Fire Shadows from the Light Bounce) = half of it. Our unshadowed twins within 1e-5 of the game's. Info: the game's lit
//    map against its twin (another program, fused differently on the 5090: R-618). CONTROL: the twin (what the
//    11-16 route ran for every light under the rays) differs from the game's shadowed PS with its map.
static void TestPointShadowTwins(const std::string& pack, const std::string& built) {
  struct Twin {
    const char* shadowed;
    const char* twin;
    UINT map_slot;  // the shadowed PS's map: after the G-buffer channels (the aux one at t4)
  };
  constexpr std::array<Twin, 4> TWINS = {{{"B2453C88", "8AD6BFD4", 4}, {"1315B4F2", "EBF0B0A0", 5}, {"BE7249F1", "2240F035", 4},
                                         {"EE766574", "F551453C", 5}}};
  const PassScene scene = BuildPassScene();
  const size_t pixels = static_cast<size_t>(PASS_WIDTH) * PASS_HEIGHT;
  std::mt19937 random(2468);
  std::uniform_real_distribution<float> unit(0.f, 1.f);
  std::array<ComPtr<ID3D11ShaderResourceView>, 5> gbuffer;
  for (size_t channel = 0; channel < gbuffer.size(); ++channel) {
    std::vector<float> values(pixels * 4);
    for (float& value : values) value = unit(random);
    if (channel == 3) {
      for (size_t i = 0; i < pixels; ++i) values[i * 4] = scene.depth[i];
    }
    gbuffer[channel] = PassTexture(values);
  }
  std::vector<float> lit_values(6, std::numeric_limits<float>::max());
  const auto lit_map = ArrayTexture(1, 6, lit_values);
  std::vector<float> random_values(32 * 32 * 6);
  for (float& value : random_values) value = 0.9f + 0.1f * unit(random);
  const auto random_map = ArrayTexture(32, 6, random_values);
  const ComPtr<ID3D11Buffer> camera = ConstantBuffer(scene.camera.data(), sizeof(scene.camera));
  constexpr std::array<float, 4> VIEWPORT = {0.f, 0.f, 1.f, 1.f};
  const ComPtr<ID3D11Buffer> dynamic_light = ConstantBuffer(VIEWPORT.data(), sizeof(VIEWPORT));
  const D3D11_SAMPLER_DESC comparison_desc = {.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                              .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                              .ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL, .MaxLOD = D3D11_FLOAT32_MAX};
  const D3D11_SAMPLER_DESC point_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                         .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                         .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> comparison;
  ComPtr<ID3D11SamplerState> point;
  device->CreateSamplerState(&comparison_desc, &comparison);
  device->CreateSamplerState(&point_desc, &point);
  // The light: its colour, its place and reach.
  constexpr std::array<float, 8> LIGHT = {1.f, 0.7f, 0.4f, 0.f, 0.5f, 1.5f, 7.f, 9.f};
  // rt_local_lights.hlsli's t42 (every pixel the same word) and b9 (one traced light at `place`; w 1: the word is a shadow ratio).
  const auto mask_view = [&](uint32_t word) {
    const std::vector<uint32_t> words(pixels, word);
    const D3D11_TEXTURE2D_DESC desc = {.Width = PASS_WIDTH, .Height = PASS_HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_UINT,
                                       .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = words.data(), .SysMemPitch = PASS_WIDTH * 4};
    ComPtr<ID3D11Texture2D> texture;
    device->CreateTexture2D(&desc, &data, &texture);
    ComPtr<ID3D11ShaderResourceView> view;
    device->CreateShaderResourceView(texture.Get(), nullptr, &view);
    return view;
  };
  const auto lights_buffer = [](const std::array<float, 3>& place, bool ratio) {
    std::array<uint32_t, (128 + 1 + 128) * 4> values = {};
    for (int k = 0; k < 3; ++k) values[k] = std::bit_cast<uint32_t>(place[k]);
    values[3] = std::bit_cast<uint32_t>(9.f);
    values[128 * 4] = 1u;
    values[128 * 4 + 3] = ratio ? 1u : 0u;
    for (int k = 0; k < 3; ++k) values[129 * 4 + k] = std::bit_cast<uint32_t>(1.f);
    return ConstantBuffer(values.data(), sizeof(values));
  };
  const ComPtr<ID3D11Buffer> this_light = lights_buffer({LIGHT[4], LIGHT[5], LIGHT[6]}, false);
  const ComPtr<ID3D11Buffer> other_light = lights_buffer({LIGHT[4] + 1.f, LIGHT[5], LIGHT[6]}, false);
  const ComPtr<ID3D11Buffer> this_light_ratio = lights_buffer({LIGHT[4], LIGHT[5], LIGHT[6]}, true);
  const auto reached_mask = mask_view(1u);
  const auto blocked_mask = mask_view(0u);
  const auto half_mask = mask_view(std::bit_cast<uint32_t>(0.5f));
  // Our copies are decompiles: a few values round in the last bits. The largest difference, relative to the value (a NaN:
  // infinity).
  const auto apart = [](const std::vector<float>& a, const std::vector<float>& b, float scale) {
    if (a.size() != b.size()) return std::numeric_limits<float>::infinity();
    float largest = 0.f;
    for (size_t i = 0; i < a.size(); ++i) {
      const float expected = ((i % 4) == 3) ? b[i] : (b[i] * scale);
      const float relative = std::abs(a[i] - expected) / std::max(std::abs(expected), 1e-3f);
      largest = std::isnan(relative) ? std::numeric_limits<float>::infinity() : std::max(largest, relative);
    }
    return largest;
  };
  for (const auto& twin : TWINS) {
    const std::vector<uint8_t> shadowed = ReadFile(pack + "\\0x" + twin.shadowed + ".ps_5_0.cso");
    const std::vector<uint8_t> game_twin = ReadFile(pack + "\\0x" + twin.twin + ".ps_5_0.cso");
    const std::vector<uint8_t> ours_shadowed = ReadFile(built + "\\0x" + twin.shadowed + ".cso");
    const std::vector<uint8_t> ours_twin = ReadFile(built + "\\0x" + twin.twin + ".cso");
    CHECK(!shadowed.empty() && !game_twin.empty() && !ours_shadowed.empty() && !ours_twin.empty(), "point shadows %s: no code", twin.shadowed);
    if (shadowed.empty() || game_twin.empty() || ours_shadowed.empty() || ours_twin.empty()) continue;
    for (const float soft_edges : {0.f, 1.f}) {
      // pointlight_shadowmap_cb: a 32-texel map, bias 0.02, soft edges, the cube's depth 10 cm to 10 m, light width 5 cm, sample bias 1.
      const std::array<float, 12> shadow_constants = {32.f, 32.f, 1.f / 32.f, 1.f / 32.f, 0.02f, soft_edges, 1.0101f, -0.10101f, 0.05f, 1.f, 0.f, 0.f};
      const ComPtr<ID3D11Buffer> shadow_buffer = ConstantBuffer(shadow_constants.data(), sizeof(shadow_constants));
      std::vector<ID3D11ShaderResourceView*> views;
      for (UINT slot = 0; slot < twin.map_slot; ++slot) views.push_back(gbuffer[slot].Get());
      const std::vector<ID3D11Buffer*> constants = {camera.Get(), dynamic_light.Get(), shadow_buffer.Get()};
      const std::vector<ID3D11SamplerState*> samplers = {comparison.Get(), point.Get()};
      const auto twin_light = RunPass(game_twin, views, constants, samplers, LIGHT);
      const auto ours_twin_light = RunPass(ours_twin, views, constants, samplers, LIGHT);
      views.push_back(lit_map.Get());
      const auto lit_light = RunPass(shadowed, views, constants, samplers, LIGHT);
      views.back() = random_map.Get();
      const auto shadowed_light = RunPass(shadowed, views, constants, samplers, LIGHT);
      const auto ours_untraced = RunPass(ours_shadowed, views, constants, samplers, LIGHT);
      // Ours with the rays' mask at t42 and their lights at b9.
      const auto traced = [&](ID3D11ShaderResourceView* mask, ID3D11Buffer* lights) {
        std::vector<ID3D11ShaderResourceView*> traced_views = views;
        traced_views.resize(43, nullptr);
        traced_views[42] = mask;
        std::vector<ID3D11Buffer*> traced_constants = constants;
        traced_constants.resize(10, nullptr);
        traced_constants[9] = lights;
        return RunPass(ours_shadowed, traced_views, traced_constants, samplers, LIGHT);
      };
      const auto ours_other = traced(reached_mask.Get(), other_light.Get());
      const auto ours_reached = traced(reached_mask.Get(), this_light.Get());
      const auto ours_blocked = traced(blocked_mask.Get(), this_light.Get());
      const auto ours_half = traced(half_mask.Get(), this_light_ratio.Get());
      int lighted = 0;
      int shadowed_pixels = 0;
      int blocked_lit = 0;
      for (size_t i = 0; i < pixels; ++i) {
        const bool map_lit = lit_light[i * 4] > 0.f || lit_light[i * 4 + 1] > 0.f || lit_light[i * 4 + 2] > 0.f;
        lighted += map_lit ? 1 : 0;
        shadowed_pixels += (map_lit && shadowed_light[i * 4] < lit_light[i * 4]) ? 1 : 0;
        blocked_lit += (ours_blocked[i * 4] != 0.f || ours_blocked[i * 4 + 1] != 0.f || ours_blocked[i * 4 + 2] != 0.f || ours_blocked[i * 4 + 3] != 1.f) ? 1 : 0;
      }
      const float untraced_apart = apart(ours_untraced, shadowed_light, 1.f);
      // Where ours untraced leaves the game's with its map (the bar's 1e-5 of the value): how many values, the worst.
      size_t untraced_over = 0;
      size_t worst = 0;
      float worst_apart = 0.f;
      for (size_t i = 0; i < ours_untraced.size(); ++i) {
        const float value_apart = std::abs(ours_untraced[i] - shadowed_light[i]) / std::max(std::abs(shadowed_light[i]), 1e-3f);
        untraced_over += (value_apart >= 1e-5f) ? 1 : 0;
        if (value_apart > worst_apart) {
          worst_apart = value_apart;
          worst = i;
        }
      }
      if (untraced_over > 0) {
        std::printf("point shadows %s, soft edges %.0f: ours untraced %zu values 1e-5 or more apart; the worst at pixel (%zu, %zu) "
                    "channel %zu: the game's %.9g, ours %.9g\n",
                    twin.shadowed, soft_edges, untraced_over, (worst / 4) % PASS_WIDTH, (worst / 4) / PASS_WIDTH, worst % 4,
                    shadowed_light[worst], ours_untraced[worst]);
      }
      const float other_apart = apart(ours_other, shadowed_light, 1.f);
      const float reached_apart = apart(ours_reached, lit_light, 1.f);
      const float half_apart = apart(ours_half, lit_light, 0.5f);
      const float twin_apart = apart(ours_twin_light, twin_light, 1.f);
      std::printf("point shadows %s (twin %s), soft edges %.0f: %d of %zu pixels lit with the map lit, %d darker with the game's map; the game's with "
                  "its map lit %d values apart from the twin (info); ours (largest apart of the value): untraced %.2g and another light traced "
                  "%.2g from the game's with its map, traced reached %.2g from the game's with its map lit, blocked %d pixels lit, ratio 0.5 %.2g "
                  "from half of it; our twin %.2g; CONTROL the twin under the rays: %d values apart from the game's with its map\n",
                  twin.shadowed, twin.twin, soft_edges, lighted, pixels, shadowed_pixels, DifferentValues(twin_light, lit_light), untraced_apart,
                  other_apart, reached_apart, blocked_lit, half_apart, twin_apart, DifferentValues(twin_light, shadowed_light));
      CHECK(lighted > 0, "point shadows %s: the light reaches nothing", twin.shadowed);
      BYTE_GATE(untraced_apart < 1e-5f, NewNans(ours_untraced, shadowed_light) == 0, "point shadows %s: ours untraced not the game's map", twin.shadowed);
      BYTE_GATE(other_apart < 1e-5f, NewNans(ours_other, shadowed_light) == 0, "point shadows %s: ours with another light traced not the game's map",
                twin.shadowed);
      BYTE_GATE(reached_apart < 1e-5f, NewNans(ours_reached, lit_light) == 0, "point shadows %s: ours traced and reached not the game's with its map lit",
                twin.shadowed);
      CHECK(blocked_lit == 0, "point shadows %s: ours traced and blocked still lit", twin.shadowed);
      BYTE_GATE(half_apart < 1e-5f, NewNans(ours_half, lit_light) == 0, "point shadows %s: ours at ratio 0.5 not half the game's with its map lit",
                twin.shadowed);
      BYTE_GATE(twin_apart < 1e-5f, NewNans(ours_twin_light, twin_light) == 0, "point shadows %s: our twin not the game's", twin.twin);
      // The control at the gates' bar: the twin is more than 1e-5 of the value from the game's with its map (bits alone the
      // GPU's two ways could give).
      CHECK(shadowed_pixels > 0 && apart(twin_light, shadowed_light, 1.f) >= 1e-5f, "point shadows %s: CONTROL the twin is the game's with its map",
            twin.shadowed);
    }
  }
}

// 6. Ray-Traced Specular Occlusion in reflection00 (89AF6FF5, the cubes off water): the resolve's output stands over the sun
//    light's cubes (with the AO), so the cubes a frame shows = out(t46) - out(t46 = 0). The scene of BuildPassScene, every
//    surface flagged (not water), one random cube, random G-buffer, no rays (t47 unbound), the AO (t1) random 0.2 - 1 or white.
//    A: t46 unbound, ours = the older build (`older`: the csos before this fix) bit for bit. B: t46 random 0.2 - 1: the shown
//    cubes with the random AO within 1e-5 of those with the white AO (one occlusion: t46). C: at the white AO ours = the older
//    build's within 1e-5. CONTROL: the older build's shown cubes with the random AO differ from its white-AO ones.
// 7. Skip the Game's Reflection Passes: the same scene, half the pixels water (flags 64), half the resolve's other surfaces, under
//    the rays everywhere (t47 bound, b10 x 1: the water's too, Pass::RAYS): other hits (t10, every level) and other light mips
//    1-7 (t11) change 0 values, so the hits' mip chain after the march goes with it. CONTROLS: other rays' light changes values;
//    t11 mip 0's alpha (the lit scene's sun shadow, 3AC630DF's copy: it stays) changes values; without the rays other hits do.
// 13. Ray-Traced Reflections without the AO [NV: RTXPT DeferredLightingCombine.hlsl:87: the AO on the environment's part alone]: part
//    7's scene, t46 unbound. The rays' light in a frame = out(rays) - out(the same rays, black). A: water rays on (b10 x 1), off water:
//    with the random AO within 1e-5 of the white AO's; water the same but for its sun glint's rounding (under 1 % of the values over
//    1e-3). B: the white AO's light within 1e-5 of the older build's. C: no rays: water within 1e-5 of the older build's under the
//    random AO. D: rays bound, water's off (b10 unbound): water within 1e-5 of the older build's. CONTROLS: the older build's rays take the
//    AO, and so does its water in C and D.
static void TestReflectionResolve(const std::string& built, const std::string& older) {
  const std::vector<uint8_t> ours = ReadFile(built + "\\0x89AF6FF5.cso");
  const std::vector<uint8_t> before = older.empty() ? std::vector<uint8_t>() : ReadFile(older + "\\0x89AF6FF5.cso");
  CHECK(!ours.empty() && (older.empty() || !before.empty()), "reflection resolve: no code");
  if (ours.empty()) return;
  const PassScene scene = BuildPassScene();
  const size_t pixels = static_cast<size_t>(PASS_WIDTH) * PASS_HEIGHT;
  std::mt19937 random(1357);
  std::uniform_real_distribution<float> unit(0.f, 1.f);
  const auto noise = [&](float low, float high) {
    std::vector<float> values(pixels * 4);
    for (float& value : values) value = low + (high - low) * unit(random);
    return values;
  };
  std::vector<float> material = noise(0.2f, 0.9f);
  std::vector<float> depth(pixels * 4, 0.f);
  for (size_t i = 0; i < pixels; ++i) {
    material[i * 4 + 3] = 1.f / 255.f;  // the flags: bit 0 (the resolve's surfaces), not water
    depth[i * 4] = scene.depth[i];
  }
  std::vector<float> hits(pixels * 4, 1000.f);
  std::vector<float> radiance = noise(0.f, 2.f);
  for (size_t i = 0; i < pixels; ++i) radiance[i * 4 + 3] = 1.f;
  const std::array<ComPtr<ID3D11ShaderResourceView>, 7> scene_views = {PassTexture(noise(0.3f, 0.7f)), PassTexture(noise(0.f, 1.f)),
                                                                       PassTexture(material), PassTexture(depth), PassTexture(noise(0.f, 1.f)),
                                                                       PassTexture(hits), PassTexture(radiance)};
  const auto random_ao = PassTexture(noise(0.2f, 1.f));
  const auto white_ao = PassTexture(std::vector<float>(pixels * 4, 1.f));
  const auto random_occlusion = PassTexture(noise(0.2f, 1.f));
  const auto closed_occlusion = PassTexture(std::vector<float>(pixels * 4, 0.f));
  // t0: one 8 x 8 cube of random light.
  std::vector<float> cube(8 * 8 * 4 * 6);
  for (float& value : cube) value = 0.2f + 0.8f * unit(random);
  const D3D11_TEXTURE2D_DESC cube_desc = {.Width = 8, .Height = 8, .MipLevels = 1, .ArraySize = 6, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                          .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                          .MiscFlags = D3D11_RESOURCE_MISC_TEXTURECUBE};
  std::array<D3D11_SUBRESOURCE_DATA, 6> faces = {};
  for (size_t face = 0; face < faces.size(); ++face) faces[face] = {.pSysMem = &cube[face * 8 * 8 * 4], .SysMemPitch = 8 * 16};
  ComPtr<ID3D11Texture2D> cube_texture;
  device->CreateTexture2D(&cube_desc, faces.data(), &cube_texture);
  D3D11_SHADER_RESOURCE_VIEW_DESC cube_view_desc = {.Format = cube_desc.Format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBEARRAY};
  cube_view_desc.TextureCubeArray = {.MostDetailedMip = 0, .MipLevels = 1, .First2DArrayFace = 0, .NumCubes = 1};
  ComPtr<ID3D11ShaderResourceView> cube_view;
  device->CreateShaderResourceView(cube_texture.Get(), &cube_view_desc, &cube_view);
  // environment_PS: cube 0 at weight 1; cb_ssao: no overscan; lighting_VS_PS: the sun, no spherical harmonics, cloud scale 1.
  std::array<float, 48 * 4> environment = {};
  environment[0] = 1.f;
  environment[15 * 4 + 1] = 1.f;
  constexpr std::array<float, 4> SSAO = {1.f, 1.f, 0.f, 0.f};
  std::array<float, 30 * 4> lighting = {};
  const std::array<float, 3> sun = {0.3f, -0.8f, 0.5f};
  const float sun_length = std::sqrt(sun[0] * sun[0] + sun[1] * sun[1] + sun[2] * sun[2]);
  for (int k = 0; k < 3; ++k) lighting[1 + k] = sun[k] / sun_length;
  lighting[4] = 2.f;
  lighting[5] = 1.8f;
  lighting[6] = 1.5f;
  lighting[12 * 4 + 3] = 1.f;
  lighting[18 * 4 + 3] = 1.f;
  lighting[29 * 4] = 0.2f;
  lighting[29 * 4 + 2] = 1.f;
  lighting[29 * 4 + 3] = 1.f;
  const std::array<ComPtr<ID3D11Buffer>, 4> constants = {ConstantBuffer(environment.data(), sizeof(environment)),
                                                         ConstantBuffer(scene.camera.data(), sizeof(scene.camera)),
                                                         ConstantBuffer(SSAO.data(), sizeof(SSAO)), ConstantBuffer(lighting.data(), sizeof(lighting))};
  const D3D11_SAMPLER_DESC linear_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                          .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                          .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
  D3D11_SAMPLER_DESC point_desc = linear_desc;
  point_desc.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
  ComPtr<ID3D11SamplerState> linear;
  ComPtr<ID3D11SamplerState> point;
  device->CreateSamplerState(&linear_desc, &linear);
  device->CreateSamplerState(&point_desc, &point);
  const std::array<ID3D11SamplerState*, 5> samplers = {linear.Get(), linear.Get(), linear.Get(), point.Get(), linear.Get()};
  const D3D11_TEXTURE2D_DESC out_desc = {.Width = PASS_WIDTH, .Height = PASS_HEIGHT, .MipLevels = 1, .ArraySize = 1,
                                         .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                         .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
  ComPtr<ID3D11Texture2D> out;
  device->CreateTexture2D(&out_desc, nullptr, &out);
  ComPtr<ID3D11UnorderedAccessView> out_view;
  device->CreateUnorderedAccessView(out.Get(), nullptr, &out_view);
  D3D11_TEXTURE2D_DESC staging_desc = out_desc;
  staging_desc.BindFlags = 0;
  staging_desc.Usage = D3D11_USAGE_STAGING;
  staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  device->CreateTexture2D(&staging_desc, nullptr, &staging);
  // The resolve's views: t0 the cube, t1 the AO, t5-t11 the scene (t10 the hits, t11 the light), t46 the occlusion, t47 the rays
  // (nullptr: unbound).
  using Views = std::array<ID3D11ShaderResourceView*, 48>;
  const auto views_with = [&](ID3D11ShaderResourceView* ao, ID3D11ShaderResourceView* occlusion) {
    Views views = {cube_view.Get(), ao};
    for (size_t k = 0; k < scene_views.size(); ++k) views[5 + k] = scene_views[k].Get();
    views[46] = occlusion;
    return views;
  };
  // The resolve's output (rgb per pixel) with these views and b10 (the add-on's flags; nullptr: unbound).
  const auto run = [&](const std::vector<uint8_t>& code, const Views& views, ID3D11Buffer* flags = nullptr) {
    ComPtr<ID3D11ComputeShader> shader;
    CHECK(SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, &shader)), "reflection shader");
    std::vector<float> rgb(pixels * 3, 0.f);
    if (shader == nullptr) return rgb;
    constexpr std::array<float, 4> CLEAR = {-7.f, -7.f, -7.f, -7.f};
    context->ClearState();
    context->ClearUnorderedAccessViewFloat(out_view.Get(), CLEAR.data());
    context->CSSetShader(shader.Get(), nullptr, 0);
    context->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
    const std::array<ID3D11Buffer*, 4> raw_constants = {constants[0].Get(), constants[1].Get(), constants[2].Get(), constants[3].Get()};
    context->CSSetConstantBuffers(0, static_cast<UINT>(raw_constants.size()), raw_constants.data());
    if (flags != nullptr) context->CSSetConstantBuffers(10, 1, &flags);
    context->CSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
    context->CSSetUnorderedAccessViews(0, 1, out_view.GetAddressOf(), nullptr);
    context->Dispatch(PASS_WIDTH / 8, PASS_HEIGHT / 8, 1);
    context->ClearState();
    context->CopyResource(staging.Get(), out.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
    for (UINT y = 0; y < PASS_HEIGHT; ++y) {
      const auto* row = reinterpret_cast<const float*>(static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch);
      for (UINT x = 0; x < PASS_WIDTH; ++x) {
        for (int c = 0; c < 3; ++c) rgb[(static_cast<size_t>(y) * PASS_WIDTH + x) * 3 + c] = row[x * 4 + c];
      }
    }
    context->Unmap(staging.Get(), 0);
    return rgb;
  };
  // The cubes a frame shows: the output over the sun light's cubes (= minus the output with t46 0).
  const auto shown = [&](const std::vector<uint8_t>& code, ID3D11ShaderResourceView* ao) {
    std::vector<float> cubes = run(code, views_with(ao, random_occlusion.Get()));
    const std::vector<float> closed = run(code, views_with(ao, closed_occlusion.Get()));
    for (size_t i = 0; i < cubes.size(); ++i) cubes[i] -= closed[i];
    return cubes;
  };
  // The largest difference of a against b relative to b (a NaN: infinity), and the values more than 1e-3 apart.
  const auto apart = [](const std::vector<float>& a, const std::vector<float>& b) {
    float largest = 0.f;
    int values = 0;
    for (size_t i = 0; i < a.size(); ++i) {
      const float relative = std::abs(a[i] - b[i]) / std::max(std::abs(b[i]), 1e-3f);
      largest = std::isnan(relative) ? std::numeric_limits<float>::infinity() : std::max(largest, relative);
      values += (relative > 1e-3f) ? 1 : 0;
    }
    return std::pair{largest, values};
  };
  // The pixels whose rgb isn't 0.
  const auto lit = [&](const std::vector<float>& rgb) {
    int count = 0;
    for (size_t i = 0; i < pixels; ++i) count += (rgb[i * 3] > 1e-3f || rgb[i * 3 + 1] > 1e-3f || rgb[i * 3 + 2] > 1e-3f) ? 1 : 0;
    return count;
  };
  if (!before.empty()) {
    const auto ours_unbound = run(ours, views_with(random_ao.Get(), nullptr));
    const auto before_unbound = run(before, views_with(random_ao.Get(), nullptr));
    const int unbound_apart = DifferentValues(ours_unbound, before_unbound);
    const auto ours_white = shown(ours, white_ao.Get());
    const auto [one_largest, one_values] = apart(shown(ours, random_ao.Get()), ours_white);
    const auto [white_largest, white_values] = apart(ours_white, shown(before, white_ao.Get()));
    const auto [control_largest, control_values] = apart(shown(before, random_ao.Get()), shown(before, white_ao.Get()));
    const int reached = lit(ours_white);
    std::printf("reflection occlusion: %d of %zu pixels show cubes; A t46 unbound %d values apart from the older build; B the random AO "
                "against the white largest %.2g of the value (%d values over 1e-3); C the white AO against the older build %.2g (%d); "
                "CONTROL the older build's random AO against its white %.2g (%d values over 1e-3)\n",
                reached, pixels, unbound_apart, one_largest, one_values, white_largest, white_values, control_largest, control_values);
    CHECK(reached > static_cast<int>(pixels) / 2, "reflection occlusion: the cubes reach %d pixels", reached);
    BYTE_GATE(unbound_apart == 0, NewNans(ours_unbound, before_unbound) == 0, "reflection occlusion: A without t46 not the older build");
    BYTE_GATE(one_largest < 1e-5f, std::isfinite(one_largest), "reflection occlusion: B the AO still dims the cubes t46 dims");
    BYTE_GATE(white_largest < 1e-5f, std::isfinite(white_largest), "reflection occlusion: C the white AO not the older build's");
    CHECK(control_values > 0, "reflection occlusion: CONTROL the older build's AO dims nothing");
  }

  // 7. A PASS_WIDTH x PASS_HEIGHT mip chain down to 1 x 1 of noise, channel c in low[c] .. high[c]; level 0 `top` when given.
  const auto chain = [&](const std::array<float, 4>& low, const std::array<float, 4>& high, const std::vector<float>* top) {
    const UINT levels = std::bit_width(std::max(PASS_WIDTH, PASS_HEIGHT));
    std::vector<std::vector<float>> texels(levels);
    std::vector<D3D11_SUBRESOURCE_DATA> data(levels);
    for (UINT level = 0; level < levels; ++level) {
      const UINT width = std::max(1u, PASS_WIDTH >> level);
      const UINT height = std::max(1u, PASS_HEIGHT >> level);
      if (level == 0 && top != nullptr) {
        texels[0] = *top;
      } else {
        texels[level].resize(static_cast<size_t>(width) * height * 4);
        for (size_t i = 0; i < texels[level].size(); ++i) texels[level][i] = low[i % 4] + (high[i % 4] - low[i % 4]) * unit(random);
      }
      data[level] = {.pSysMem = texels[level].data(), .SysMemPitch = width * 16};
    }
    const D3D11_TEXTURE2D_DESC desc = {.Width = PASS_WIDTH, .Height = PASS_HEIGHT, .MipLevels = levels, .ArraySize = 1,
                                       .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                       .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    ComPtr<ID3D11Texture2D> texture;
    device->CreateTexture2D(&desc, data.data(), &texture);
    ComPtr<ID3D11ShaderResourceView> view;
    device->CreateShaderResourceView(texture.Get(), nullptr, &view);
    return view;
  };
  std::vector<float> mixed = material;
  for (size_t i = 0; i < pixels; ++i) mixed[i * 4 + 3] = (((i % 2) == 0) ? 64.f : 1.f) / 255.f;
  const auto mixed_material = PassTexture(mixed);
  // The hits: x the march's confidence (x 0.125), y its distance (x 1 / 65504), in the ranges where the game's blend is below 1.
  constexpr std::array<float, 4> HIT_LOW = {0.f, 100.f, 0.f, 0.f};
  constexpr std::array<float, 4> HIT_HIGH = {1.2f, 60000.f, 1.f, 1.f};
  const std::array<ComPtr<ID3D11ShaderResourceView>, 2> hits_chains = {chain(HIT_LOW, HIT_HIGH, nullptr), chain(HIT_LOW, HIT_HIGH, nullptr)};
  constexpr std::array<float, 4> LIGHT_LOW = {0.f, 0.f, 0.f, 0.f};
  constexpr std::array<float, 4> LIGHT_HIGH = {2.f, 2.f, 2.f, 1.f};
  const std::array<ComPtr<ID3D11ShaderResourceView>, 2> light_chains = {chain(LIGHT_LOW, LIGHT_HIGH, &radiance), chain(LIGHT_LOW, LIGHT_HIGH, &radiance)};
  std::vector<float> shadowed_radiance = radiance;
  for (size_t i = 0; i < pixels; ++i) shadowed_radiance[i * 4 + 3] = 0.1f + 0.8f * unit(random);
  const auto shadowed_light = chain(LIGHT_LOW, LIGHT_HIGH, &shadowed_radiance);
  std::vector<float> ray_light = noise(0.2f, 1.f);
  const std::array<ComPtr<ID3D11ShaderResourceView>, 2> rays = {PassTexture(ray_light), PassTexture(noise(0.2f, 1.f))};
  constexpr std::array<uint32_t, 8> WATER_RAYS = {1u};
  const auto flags = ConstantBuffer(WATER_RAYS.data(), sizeof(WATER_RAYS));
  const auto skip_views = [&](ID3D11ShaderResourceView* hits, ID3D11ShaderResourceView* light, ID3D11ShaderResourceView* traced) {
    Views views = views_with(white_ao.Get(), nullptr);
    views[7] = mixed_material.Get();
    views[10] = hits;
    views[11] = light;
    views[47] = traced;
    return views;
  };
  const auto traced = run(ours, skip_views(hits_chains[0].Get(), light_chains[0].Get(), rays[0].Get()), flags.Get());
  const int skip_apart = DifferentValues(traced, run(ours, skip_views(hits_chains[1].Get(), light_chains[1].Get(), rays[0].Get()), flags.Get()));
  const int rays_apart = DifferentValues(traced, run(ours, skip_views(hits_chains[0].Get(), light_chains[0].Get(), rays[1].Get()), flags.Get()));
  const int alpha_apart = DifferentValues(traced, run(ours, skip_views(hits_chains[0].Get(), shadowed_light.Get(), rays[0].Get()), flags.Get()));
  const int march_apart = DifferentValues(run(ours, skip_views(hits_chains[0].Get(), light_chains[0].Get(), nullptr)),
                                          run(ours, skip_views(hits_chains[1].Get(), light_chains[0].Get(), nullptr)));
  const int traced_lit = lit(traced);
  std::printf("reflection skip: under the rays %d of %zu pixels lit, other hits and light mips 1-7 %d values apart; CONTROLS other rays' "
              "light %d, light mip 0's alpha %d, other hits without the rays %d values apart\n",
              traced_lit, pixels, skip_apart, rays_apart, alpha_apart, march_apart);
  CHECK(traced_lit > static_cast<int>(pixels) / 2, "reflection skip: the rays reach %d pixels", traced_lit);
  CHECK(skip_apart == 0, "reflection skip: the hits or the light's mips still matter under the rays");
  CHECK(rays_apart > 0, "reflection skip: CONTROL the rays' light changes nothing");
  CHECK(alpha_apart > 0, "reflection skip: CONTROL the light's mip 0 alpha changes nothing");
  CHECK(march_apart > 0, "reflection skip: CONTROL without the rays the hits change nothing");

  // 13.
  for (size_t i = 0; i < pixels; ++i) std::fill_n(ray_light.begin() + static_cast<std::ptrdiff_t>(i * 4), 3, 0.f);
  const auto black_rays = PassTexture(ray_light);
  const auto ray_views = [&](ID3D11ShaderResourceView* ao, ID3D11ShaderResourceView* traced_light) {
    Views views = views_with(ao, nullptr);
    views[7] = mixed_material.Get();
    views[47] = traced_light;
    return views;
  };
  // The even pixels are water, the odd ones aren't (mixed_material): the other kind's values become 0.
  const auto only = [&](std::vector<float> rgb, bool water) {
    for (size_t i = (water ? 1 : 0); i < pixels; i += 2) std::fill_n(rgb.begin() + static_cast<std::ptrdiff_t>(i * 3), 3, 0.f);
    return rgb;
  };
  const auto rays_shown = [&](const std::vector<uint8_t>& code, ID3D11ShaderResourceView* ao) {
    std::vector<float> light = run(code, ray_views(ao, rays[0].Get()), flags.Get());
    const std::vector<float> black = run(code, ray_views(ao, black_rays.Get()), flags.Get());
    for (size_t i = 0; i < light.size(); ++i) light[i] -= black[i];
    return light;
  };
  const auto rays_white = rays_shown(ours, white_ao.Get());
  const auto rays_random = rays_shown(ours, random_ao.Get());
  const auto land_white = only(rays_white, false);
  const auto [land_largest, land_values] = apart(only(rays_random, false), land_white);
  const auto [water_largest, water_values] = apart(only(rays_random, true), only(rays_white, true));
  const int land_lit = lit(land_white);
  const int water_lit = lit(only(rays_white, true));
  std::printf("reflection rays: they light %d pixels off water and %d of water (of %zu); A the random AO against the white: off water largest "
              "%.2g of the value (%d values over 1e-3), water %.2g (%d)\n",
              land_lit, water_lit, pixels, land_largest, land_values, water_largest, water_values);
  CHECK(land_lit > static_cast<int>(pixels) / 4 && water_lit > static_cast<int>(pixels) / 4, "reflection rays: they light %d and %d pixels",
        land_lit, water_lit);
  CHECK(land_largest < 1e-5f, "reflection rays: A the AO dims the rays' light off water");
  CHECK(water_values < static_cast<int>(pixels * 3 / 2 / 100), "reflection rays: A the AO dims the rays' light on water");
  if (before.empty()) return;
  const auto [same_largest, same_values] = apart(land_white, only(rays_shown(before, white_ao.Get()), false));
  const auto [dimmed_largest, dimmed_values] = apart(only(rays_shown(before, random_ao.Get()), false), land_white);
  std::printf("reflection rays: B the white AO's light against the older build's largest %.2g of the value (%d values over 1e-3); CONTROL the "
              "older build's under the random AO %.2g (%d values over 1e-3)\n",
              same_largest, same_values, dimmed_largest, dimmed_values);
  CHECK(same_largest < 1e-5f, "reflection rays: B the white AO's light is not the older build's");
  CHECK(dimmed_values > 0, "reflection rays: CONTROL the older build's AO dims none of the rays' light");
  for (const bool bound : {false, true}) {
    ID3D11ShaderResourceView* traced_light = (bound ? rays[0].Get() : nullptr);
    const auto game_water = only(run(before, ray_views(random_ao.Get(), traced_light)), true);
    const auto [kept_largest, kept_values] = apart(only(run(ours, ray_views(random_ao.Get(), traced_light)), true), game_water);
    const auto [ao_largest, ao_values] = apart(only(run(before, ray_views(white_ao.Get(), traced_light)), true), game_water);
    std::printf("reflection rays: %s: water under the random AO against the older build's largest %.2g of the value (%d values over 1e-3); "
                "CONTROL its white AO %.2g (%d values over 1e-3)\n",
                bound ? "D rays bound, water's off" : "C no rays", kept_largest, kept_values, ao_largest, ao_values);
    CHECK(kept_largest < 1e-5f, "reflection rays: %s: the game's water lost its AO", bound ? "D rays bound, water's off" : "C no rays");
    CHECK(ao_values > 0, "reflection rays: CONTROL the AO dims no water");
  }
}

// ------------------------------------------------------------------------------------- sun light builds without a shadow
// A texture of its own size: `cube`, one cube (its array of one); else a 2D texture. R32G32B32A32_FLOAT.
static ComPtr<ID3D11ShaderResourceView> ColourTexture(UINT width, UINT height, bool cube, const std::vector<float>& rgba) {
  const UINT slices = cube ? 6 : 1;
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = slices, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                     .MiscFlags = cube ? static_cast<UINT>(D3D11_RESOURCE_MISC_TEXTURECUBE) : 0u};
  std::vector<D3D11_SUBRESOURCE_DATA> data(slices);
  for (UINT s = 0; s < slices; ++s) data[s] = {.pSysMem = &rgba[static_cast<size_t>(s) * width * height * 4], .SysMemPitch = width * 16};
  ComPtr<ID3D11Texture2D> texture;
  device->CreateTexture2D(&desc, data.data(), &texture);
  D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = desc.Format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  if (cube) {
    view_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBEARRAY;
    view_desc.TextureCubeArray = {.MostDetailedMip = 0, .MipLevels = 1, .First2DArrayFace = 0, .NumCubes = 1};
  }
  ComPtr<ID3D11ShaderResourceView> view;
  device->CreateShaderResourceView(texture.Get(), &view_desc, &view);
  return view;
}

// `ours` against `reference` (rgb): the largest difference past 1 % of the reference + 1e-4, the share past 1e-4 of it + 1e-6, the
// share past 1 % + 1e-4, the share of finite values.
struct Apart {
  double worst_ours = 0.0;
  double worst_reference = 0.0;
  double worst_excess = -1.0;
  double fine_share = 0.0;
  double coarse_share = 0.0;
  double finite_share = 0.0;
  bool Same() const { return worst_excess <= 0.0 && fine_share <= 1e-4 && finite_share >= 0.99; }
};
static Apart Judge(const std::vector<float>& ours, const std::vector<float>& reference) {
  Apart apart;
  size_t values = 0;
  size_t finite = 0;
  size_t fine = 0;
  size_t coarse = 0;
  for (size_t i = 0; i < std::min(ours.size(), reference.size()); ++i) {
    if (i % 4 == 3) continue;
    ++values;
    if (!std::isfinite(reference[i])) continue;
    ++finite;
    const double size = std::fabs(static_cast<double>(reference[i]));
    double difference = std::fabs(static_cast<double>(ours[i]) - reference[i]);
    if (!std::isfinite(difference)) difference = 1e30;
    fine += (difference > 1e-4 * size + 1e-6) ? 1 : 0;
    coarse += (difference > 1e-2 * size + 1e-4) ? 1 : 0;
    if (const double excess = difference - (1e-2 * size + 1e-4); excess > apart.worst_excess || values == 1) {
      apart.worst_excess = excess;
      apart.worst_ours = ours[i];
      apart.worst_reference = reference[i];
    }
  }
  apart.fine_share = static_cast<double>(fine) / static_cast<double>(std::max<size_t>(finite, 1));
  apart.coarse_share = static_cast<double>(coarse) / static_cast<double>(std::max<size_t>(finite, 1));
  apart.finite_share = static_cast<double>(finite) / static_cast<double>(std::max<size_t>(values, 1));
  return apart;
}
static void Print(const std::string& what, const Apart& apart) {
  std::printf("sun build: %s: past 1e-4 %.4g %%, past 1 %% %.4g %%, the furthest %.6g against %.6g, finite %.3f %%\n", what.c_str(), 100.0 * apart.fine_share,
              100.0 * apart.coarse_share, apart.worst_ours, apart.worst_reference, 100.0 * apart.finite_share);
}

// 8. The two sun light builds without a sun shadow of their own (76A707E5, F9F8CE80) with the rays' and Bend's at t49, as
//    screen_space_shadows' OnCreatePipeline patches them from their rows in addon.cpp (Patch out of this tree). The scene of
//    BuildPassScene, G-buffer channels 1 - 3 (and the aux one) fixed noise; every resource bound by its name, so a twin gets the same.
//    76A707E5's own shadow is the clouds': with V at t49 it is the game's shader under a cloud shadow of V. F9F8CE80 is 18A84893
//    without its cascades: with V at t49 it is 18A84893, its maps lit, as shipped (each comparison x V). Nothing at t49: the game's.
//    CONTROLS: the plain shadowless form (the whole sun colour x V, SunDraw::shadowless before the environment's share was
//    kept) is far from the twin in the shadow; before this fix nothing took V.
static void TestShadowlessSuns(const std::string& pack, const std::string& repo) {
  const PassScene scene = BuildPassScene();
  const size_t pixels = static_cast<size_t>(PASS_WIDTH) * PASS_HEIGHT;
  std::mt19937 random(8642);
  std::uniform_real_distribution<float> unit(0.f, 1.f);
  std::map<std::string, ComPtr<ID3D11ShaderResourceView>> views;
  std::map<std::string, ComPtr<ID3D11Buffer>> constants;
  std::map<std::string, ComPtr<ID3D11SamplerState>> samplers;
  const auto noise = [&](size_t values, float low) {
    std::vector<float> out(values);
    for (float& value : out) value = low + (1.f - low) * unit(random);
    return out;
  };
  for (const char* name : {"gbuffer_channel_1_texture", "gbuffer_channel_2_texture", "gbuffer_channel_3_texture", "gbuffer_channel_aux_texture"}) {
    views[name] = PassTexture(noise(pixels * 4, 0.f));
  }
  {
    std::vector<float> depth(pixels * 4, 0.f);
    for (size_t i = 0; i < pixels; ++i) depth[i * 4] = scene.depth[i];
    views["gbuffer_channel_4_texture"] = PassTexture(depth);
  }
  views["t_ssao"] = ColourTexture(64, 64, false, noise(64 * 64 * 4, 0.2f));
  views["t_skin_scattering_lut"] = ColourTexture(64, 64, false, noise(64 * 64 * 4, 0.1f));
  views["t_specular_array"] = ColourTexture(8, 8, true, noise(6 * 8 * 8 * 4, 0.1f));
  // The cascades' maps with nothing in front of the sun.
  const std::vector<float> far_depth(4 * 4 * 2, 1.f);
  views["t_dynamic_shadows"] = ArrayTexture(4, 2, far_depth);
  views["t_static_shadows"] = views["t_dynamic_shadows"];
  const auto cloud = [&](float visibility) { return ColourTexture(1, 1, false, {1.f - visibility, 1.f - visibility, 1.f - visibility, 1.f - visibility}); };

  const auto buffer = [](const std::vector<std::pair<size_t, std::vector<float>>>& fields, size_t registers) {
    std::vector<float> values(registers * 4, 0.f);
    for (const auto& [offset, field] : fields) std::ranges::copy(field, values.begin() + static_cast<ptrdiff_t>(offset / 4));
    return ConstantBuffer(values.data(), static_cast<UINT>(values.size() * 4));
  };
  constexpr float ON = std::bit_cast<float>(1);
  constants["camera"] = ConstantBuffer(scene.camera.data(), sizeof(scene.camera));
  constants["cb_ssao"] = buffer({{0, {1.f, 1.f}}}, 1);
  constants["environment_PS"] = buffer({{0, {1.f}}, {244, {1.f}}}, 48);
  // One cascade, the whole scene in it; its fade past every distance.
  constants["shadowmap_PS"] = buffer({{0, {4.f, 4.f, 0.25f, 0.25f}}, {16, {0.f, 0.f, 0.f, 0.5f}}, {32, {0.f, 0.f, 0.f, 0.5f}}, {48, {0.f, 0.f, 0.f, 0.5f}},
                                      {64, {0.f, 0.f, 0.f, 1.f}}, {528, {0.1f, 0.9f, 0.f, 1.f}}, {544, {0.f, 1.f, 0.f}}, {560, {1e9f}}, {576, {2e9f}},
                                      {592, {3e9f}}, {608, {4e9f}}, {624, {5e9f}}}, 40);
  const auto lighting = [&](bool skin) {
    return buffer({{0, {ON, 0.25f, -0.80f, 0.545f}}, {16, {60000.f, 54000.f, 46000.f}}, {32, {0.5f, 0.6f, 0.7f}}, {48, {0.4f, 0.5f, 0.6f}},
                   {64, {0.7f, 0.8f, 0.9f}}, {80, {0.2f, 0.2f, 0.1f}}, {96, {0.5f, 0.5f, 0.6f}}, {112, {0.3f, 0.4f, 0.5f}}, {204, {1.f, 0.25f}},
                   {220, {skin ? ON : 0.f, 0.01f, 0.1f}}, {232, {0.5f, 0.1f, 0.6f, 0.2f, 0.1f}}, {272, {-500.f, -500.f, 500.f, 500.f}}, {464, {0.1f}}}, 30);
  };
  const D3D11_SAMPLER_DESC comparison_desc = {.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                              .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                              .ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL, .MaxLOD = D3D11_FLOAT32_MAX};
  const D3D11_SAMPLER_DESC linear_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                          .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                          .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> linear;
  device->CreateSamplerState(&linear_desc, &linear);
  device->CreateSamplerState(&comparison_desc, &samplers["sShadowBuffer_SM50"]);

  // `code` (the game's, or patched: `names` the game's own bytes, for the bindings) with `mask` at t49.
  const auto run = [&](const std::vector<uint8_t>& code, const std::vector<uint8_t>& names, ID3D11ShaderResourceView* mask) {
    std::vector<ID3D11ShaderResourceView*> bound(50, nullptr);
    std::vector<ID3D11Buffer*> buffers(14, nullptr);
    std::vector<ID3D11SamplerState*> states(16, linear.Get());
    ComPtr<ID3D11ShaderReflection> reflection;
    D3D11_SHADER_DESC desc = {};
    if (SUCCEEDED(D3DReflect(names.data(), names.size(), IID_PPV_ARGS(&reflection)))) reflection->GetDesc(&desc);
    for (UINT index = 0; index < desc.BoundResources; ++index) {
      D3D11_SHADER_INPUT_BIND_DESC resource = {};
      reflection->GetResourceBindingDesc(index, &resource);
      if (resource.Type == D3D_SIT_CBUFFER) {
        CHECK(constants.contains(resource.Name), "sun build: the constants %s are not made", resource.Name);
        buffers[resource.BindPoint] = constants[resource.Name].Get();
      } else if (resource.Type == D3D_SIT_SAMPLER) {
        if (samplers.contains(resource.Name)) states[resource.BindPoint] = samplers[resource.Name].Get();
      } else if (views.contains(resource.Name)) {
        bound[resource.BindPoint] = views[resource.Name].Get();
      }
    }
    bound[49] = mask;
    return RunPass(code, bound, buffers, states, {});
  };
  const auto constant_mask = [&](float visibility) {
    return PassTexture(std::vector<float>(pixels * 4, 1.f - visibility));
  };

  // The add-on's rows.
  std::ifstream addon_file(repo + "\\src\\games\\twwarhammer3\\addon.cpp", std::ios::binary);
  const std::string addon{std::istreambuf_iterator<char>(addon_file), std::istreambuf_iterator<char>()};
  struct Row {
    std::vector<uint8_t> game;
    std::vector<uint8_t> patched;  // as OnCreatePipeline patches it
    std::vector<uint8_t> plain;    // the control
  };
  const auto row_of = [&](const std::string& hash) {
    Row row{.game = ReadFile(pack + "\\0x" + hash + ".ps_5_0.cso")};
    CHECK(!row.game.empty(), "%s: no code", hash.c_str());
    const size_t at = addon.find("{.shader_hash = 0x" + hash);
    const std::string text = (at == std::string::npos) ? "" : addon.substr(at, addon.find('\n', at) - at);
    CHECK(!text.empty(), "%s: no row in LIGHT_BOUNCE_DRAWS", hash.c_str());
    const bool shadowless = text.find(".shadowless = true") != std::string::npos;
    const bool ruled = text.find(".shadowless_reads = twwarhammer3::sun_shadows::" + hash + "_READS") != std::string::npos;
    std::span<const std::pair<uint8_t, float>> reads;
    if (ruled) reads = twwarhammer3::sun_shadows::F9F8CE80_READS;
    row.patched = sun_patch::Patch(row.game, false, 1, false, ruled, shadowless, 0, reads, text.find(".shadowless_clouds = true") != std::string::npos);
    row.plain = sun_patch_before::Patch(row.game, false, 1, false, false, true, 0);
    CHECK(!row.patched.empty(), "%s: nothing takes the rays' or Bend's sun shadow", hash.c_str());
    CHECK(!row.plain.empty(), "%s: CONTROL the plain form patches nothing", hash.c_str());
    if (!row.patched.empty()) {
      const size_t sites_at = text.find(".ambient_final_sites = ");
      const uint32_t sites = (sites_at == std::string::npos) ? 0u : static_cast<uint32_t>(std::stoul(text.substr(sites_at + 23)));
      bool foliage = false;
      CHECK(!sun_patch::PatchAmbient(row.patched, &foliage, sites).empty(), "%s: PatchAmbient finds no site after the shadow", hash.c_str());
    } else {
      row.patched = row.game;  // what runs today
    }
    return row;
  };
  const auto same = [](const std::string& what, const Apart& apart) {
    Print(what, apart);
    CHECK(apart.Same(), "sun build: %s", what.c_str());
  };

  {
    const Row row = row_of("76A707E5");
    constants["lighting_VS_PS"] = lighting(false);
    for (const float visibility : {0.f, 0.25f, 0.5f, 1.f}) {
      const std::string name = std::format("76A707E5, V {}", visibility);
      views["t_cloud_shadow"] = cloud(visibility);
      const auto reference = run(row.game, row.game, nullptr);
      views["t_cloud_shadow"] = cloud(1.f);
      const auto mask = constant_mask(visibility);
      same(name + " against a cloud shadow of it", Judge(run(row.patched, row.game, mask.Get()), reference));
      if (visibility == 0.f) {
        const Apart plain = Judge(run(row.plain, row.game, mask.Get()), reference);
        Print(name + ", CONTROL the plain form", plain);
        CHECK(plain.coarse_share > 0.01, "76A707E5: CONTROL the plain form is the game's shadow");
      }
      if (visibility == 1.f) same("76A707E5, nothing at t49 against the game's", Judge(run(row.patched, row.game, nullptr), reference));
    }
    views["t_cloud_shadow"] = cloud(0.25f);
    const auto reference = run(row.game, row.game, nullptr);
    views["t_cloud_shadow"] = cloud(0.5f);
    same("76A707E5, V 0.5 under a cloud of 0.5 against a cloud of 0.25", Judge(run(row.patched, row.game, constant_mask(0.5f).Get()), reference));
  }
  {
    const Row row = row_of("F9F8CE80");
    const std::vector<uint8_t> twin = ReadFile(pack + "\\0x18A84893.ps_5_0.cso");
    const std::vector<uint8_t> twin_patched = sun_patch::Patch(twin);
    CHECK(!twin.empty() && !twin_patched.empty(), "18A84893: no code or no patch");
    if (twin_patched.empty()) return;
    std::vector<float> eighths(pixels * 4);
    for (size_t i = 0; i < pixels; ++i) std::fill_n(eighths.begin() + static_cast<ptrdiff_t>(i * 4), 4, static_cast<float>(static_cast<int>(unit(random) * 8.99f)) / 8.f);
    const auto mixed = PassTexture(eighths);
    const auto dark = constant_mask(0.f);
    for (const bool skin : {false, true}) {
      constants["lighting_VS_PS"] = lighting(skin);
      const std::string name = skin ? "F9F8CE80 (skin)" : "F9F8CE80";
      const auto game = run(row.game, row.game, nullptr);
      same(name + ", setup: the game's against 18A84893's, lit", Judge(run(twin, twin, nullptr), game));
      same(name + ", nothing at t49 against the game's", Judge(run(row.patched, row.game, nullptr), game));
      same(name + ", V per pixel against 18A84893's", Judge(run(row.patched, row.game, mixed.Get()), run(twin_patched, twin, mixed.Get())));
      const auto shadow = run(twin_patched, twin, dark.Get());
      same(name + ", V 0 against 18A84893's", Judge(run(row.patched, row.game, dark.Get()), shadow));
      const Apart plain = Judge(run(row.plain, row.game, dark.Get()), shadow);
      Print(name + ", V 0, CONTROL the plain form", plain);
      CHECK(plain.coarse_share > 0.01, "%s: CONTROL the plain form is 18A84893's shadow", name.c_str());
    }
  }
}

// 9. The rays' cut-outs (src/games/twwarhammer3/cut_out_masks.hpp): each of these pixel shaders of the game drawn over the screen
//    with a random alpha (0.1, 0.45, 0.55, 0.9) in the texture its row names alone and the screen's UV at the TEXCOORD its row names
//    alone (everything else 0: no dither, no dissolve): it keeps a pixel (a depth write) exactly where that alpha is 0.5 or more.
//    CONTROL: the texture one slot higher. The four whose UV moves with the time have no row.
static void TestCutOuts(const std::string& pack, const std::string& repo) {
  struct Row {
    UINT slot;
    UINT uv;
  };
  std::map<uint32_t, Row> rows;
  std::ifstream file(repo + "\\src\\games\\twwarhammer3\\cut_out_masks.hpp");
  uint32_t last = 0;
  int unsorted = 0;
  // By hand (2026-12-22), then every mask behind a row that is on by default since then.
  std::vector<std::string> hashes = {"9CE15A36", "3AE47CFD", "AEB649C7", "AD2C87F5", "0041E79C", "4B527A4A", "7024C17B", "88DEAE69", "9685F502", "ED284A3C",
                                     "FF6C8332", "76FB90B4", "A3CE1495", "9CA3457C", "D37B6BD6", "B2358145", "B0A4E5B8", "637E69EE"};
  const std::regex pattern(R"(\{\.pixel_shader = 0x([0-9A-F]{8}), \.slot = (\d+), \.uv_semantic_index = (\d+))");
  for (std::string line; std::getline(file, line);) {
    std::smatch match;
    if (!std::regex_search(line, match, pattern)) continue;
    const auto hash = static_cast<uint32_t>(std::stoul(match[1], nullptr, 16));
    unsorted += (hash <= last) ? 1 : 0;
    last = hash;
    rows[hash] = {.slot = static_cast<UINT>(std::stoul(match[2])), .uv = static_cast<UINT>(std::stoul(match[3]))};
    if (line.find(".row = &") != std::string::npos && std::ranges::find(hashes, match[1].str()) == hashes.end()) hashes.push_back(match[1]);
  }
  std::printf("cut-outs: %zu rows, %d out of order or twice\n", rows.size(), unsorted);
  CHECK(!rows.empty() && unsorted == 0, "cut-outs: the table is not sorted");
  for (const uint32_t moving : {0x358627B8u, 0x780A97FDu, 0x6BC8EDB9u, 0xBD38F50Eu}) {
    CHECK(!rows.contains(moving), "cut-outs: %08X moves its UV", moving);
  }

  const size_t pixels = static_cast<size_t>(PASS_WIDTH) * PASS_HEIGHT;
  std::mt19937 random(97531);
  std::vector<float> texels(pixels * 4, 0.5f);
  for (size_t i = 0; i < pixels; ++i) texels[i * 4 + 3] = std::array{0.1f, 0.45f, 0.55f, 0.9f}[random() % 4];
  const auto base_colour = PassTexture(texels);
  const D3D11_TEXTURE2D_DESC depth_desc = {.Width = PASS_WIDTH, .Height = PASS_HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_D32_FLOAT,
                                           .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_DEPTH_STENCIL};
  ComPtr<ID3D11Texture2D> depth;
  device->CreateTexture2D(&depth_desc, nullptr, &depth);
  ComPtr<ID3D11DepthStencilView> depth_view;
  device->CreateDepthStencilView(depth.Get(), nullptr, &depth_view);
  D3D11_TEXTURE2D_DESC staging_desc = depth_desc;
  staging_desc.BindFlags = 0;
  staging_desc.Usage = D3D11_USAGE_STAGING;
  staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  device->CreateTexture2D(&staging_desc, nullptr, &staging);
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(PASS_WIDTH), .Height = static_cast<float>(PASS_HEIGHT), .MaxDepth = 1.f};

  int right = 0;
  for (const std::string& name : hashes) {
    const char* hash = name.c_str();
    const auto found = rows.find(static_cast<uint32_t>(std::stoul(hash, nullptr, 16)));
    CHECK(found != rows.end(), "cut-outs: %s has no row: a solid shadow", hash);
    if (found == rows.end()) continue;
    const Row row = found->second;
    const std::vector<uint8_t> code = ReadFile(pack + "\\0x" + hash + ".ps_5_0.cso");
    ComPtr<ID3D11PixelShader> pixel_shader;
    ComPtr<ID3D11ShaderReflection> reflection;
    CHECK(!code.empty() && SUCCEEDED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&reflection)))
              && SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, &pixel_shader)),
          "cut-outs: %s: no code", hash);
    if (!pixel_shader) continue;
    // A vertex shader with this pixel shader's inputs, register for register: with their own types, the same with every input flat that
    // shares its register with an integer, or each a float (a zero's bits are every type's): one of them is each game pass's.
    D3D11_SHADER_DESC shader_desc = {};
    reflection->GetDesc(&shader_desc);
    ComPtr<ID3D11VertexShader> vertex_shader;
    enum class Layout { OWN_TYPES, OWN_TYPES_FLAT, FLOATS };
    for (const Layout layout : {Layout::OWN_TYPES, Layout::OWN_TYPES_FLAT, Layout::FLOATS}) {
      std::set<UINT> integers;  // registers
      for (UINT index = 0; layout == Layout::OWN_TYPES_FLAT && index < shader_desc.InputParameters; ++index) {
        D3D11_SIGNATURE_PARAMETER_DESC input = {};
        reflection->GetInputParameterDesc(index, &input);
        if (input.ComponentType != D3D_REGISTER_COMPONENT_FLOAT32) integers.insert(input.Register);
      }
      std::string members;
      std::string writes;
      std::vector<D3D11_SIGNATURE_PARAMETER_DESC> inputs;
      for (UINT index = 0; index < shader_desc.InputParameters; ++index) {
        D3D11_SIGNATURE_PARAMETER_DESC input = {};
        reflection->GetInputParameterDesc(index, &input);
        if (input.SystemValueType == D3D_NAME_IS_FRONT_FACE) continue;
        inputs.push_back(input);
        const int components = std::popcount(static_cast<uint32_t>(input.Mask));
        const char* type = "float";
        if (layout != Layout::FLOATS && input.ComponentType != D3D_REGISTER_COMPONENT_FLOAT32) {
          type = (input.ComponentType == D3D_REGISTER_COMPONENT_UINT32) ? "uint" : "int";
        }
        members += std::format("{}{}{} m{} : {}{};", integers.contains(input.Register) ? "nointerpolation " : "", type, components, index, input.SemanticName, input.SemanticIndex);
        if (input.SystemValueType == D3D_NAME_POSITION) {
          writes += std::format("o.m{} = float4(uv * float2(2, -2) + float2(-1, 1), 0.5, 1);", index);
        } else if (std::string_view(input.SemanticName) == "TEXCOORD" && input.SemanticIndex == row.uv && components >= 2) {
          writes += std::format("o.m{}.xy = uv;", index);
        }
      }
      const std::string source = "struct O {" + members + "}; O main(uint id : SV_VertexID) { O o = (O)0; float2 uv = float2((id << 1) & 2, id & 2);" + writes + "return o; }";
      ComPtr<ID3DBlob> blob;
      ComPtr<ID3D11ShaderReflection> vertex_reflection;
      if (FAILED(D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &blob, nullptr))
          || FAILED(D3DReflect(blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&vertex_reflection)))) {
        continue;
      }
      bool same_registers = true;
      for (UINT index = 0; index < inputs.size(); ++index) {
        D3D11_SIGNATURE_PARAMETER_DESC output = {};
        vertex_reflection->GetOutputParameterDesc(index, &output);
        same_registers = same_registers && output.Register == inputs[index].Register && output.Mask == inputs[index].Mask;
      }
      if (same_registers && SUCCEEDED(device->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &vertex_shader))) break;
    }
    CHECK(vertex_shader != nullptr, "cut-outs: %s: no vertex shader with its inputs' registers", hash);
    if (!vertex_shader) continue;
    const auto wrong_pixels = [&](UINT slot) {
      context->ClearState();
      context->ClearDepthStencilView(depth_view.Get(), D3D11_CLEAR_DEPTH, 1.f, 0);
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->VSSetShader(vertex_shader.Get(), nullptr, 0);
      context->PSSetShader(pixel_shader.Get(), nullptr, 0);
      context->PSSetShaderResources(slot, 1, base_colour.GetAddressOf());
      context->RSSetViewports(1, &viewport);
      context->OMSetRenderTargets(0, nullptr, depth_view.Get());
      context->Draw(3, 0);
      context->ClearState();
      context->CopyResource(staging.Get(), depth.Get());
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      size_t wrong = 0;
      if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return pixels;
      for (UINT y = 0; y < PASS_HEIGHT; ++y) {
        const auto* line = reinterpret_cast<const float*>(static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch);
        for (UINT x = 0; x < PASS_WIDTH; ++x) {
          wrong += ((line[x] == 0.5f) != (texels[(static_cast<size_t>(y) * PASS_WIDTH + x) * 4 + 3] >= 0.5f)) ? 1 : 0;
        }
      }
      context->Unmap(staging.Get(), 0);
      return wrong;
    };
    const size_t wrong = wrong_pixels(row.slot);
    const size_t control = wrong_pixels(row.slot + 1);
    std::printf("cut-outs: %s, t%u's alpha at TEXCOORD%u: %zu of %zu pixels wrong; CONTROL t%u: %zu\n", hash, row.slot, row.uv, wrong, pixels, row.slot + 1, control);
    right += (wrong == 0) ? 1 : 0;
    CHECK(wrong == 0, "cut-outs: %s is not cut as its row says", hash);
    CHECK(control > pixels / 10, "cut-outs: %s: CONTROL another slot cuts the same", hash);
  }
  std::printf("cut-outs: %d of %zu right\n", right, hashes.size());
  CHECK(hashes.size() == 84, "cut-outs: %zu masks judged, not 84", hashes.size());
}

// 10. The upscaler's optional inputs (rr_extra_inputs, taa_dlss.hpp) in the colour input's space, from random light, particles (their
//     light, their transmittance), light before them and light before the depth of field. NVIDIA blends layer + (1 - a) x colour:
//     on the light it has to be light + T x colour, on the square roots the root of that; the guide is NVIDIA's luminance of the
//     blur's difference (DLSS-RR Integration Guide 3.4.13). CONTROL (`older`, an older build's csos): the build that knew only
//     square roots misses the layer on the light.
static void TestRrExtraInputs(const std::string& built, const std::string& older) {
  constexpr UINT SIZE = 256;
  constexpr size_t TEXELS = size_t{SIZE} * SIZE;
  std::mt19937 random(1470);
  std::uniform_real_distribution<float> stops(-10.f, 6.f);
  std::uniform_real_distribution<float> unit(0.f, 1.f);
  std::array<std::vector<float>, 4> pictures;  // colour, particles, before the particles, before the depth of field
  std::array<ComPtr<ID3D11ShaderResourceView>, 4> views;
  for (size_t index = 0; index < pictures.size(); ++index) {
    pictures[index].resize(TEXELS * 4);
    for (size_t i = 0; i < TEXELS * 4; ++i) pictures[index][i] = (i % 4 == 3) ? unit(random) : std::exp2(stops(random));
    views[index] = ColourTexture(SIZE, SIZE, false, pictures[index]);
  }
  const auto run = [&](const std::vector<uint8_t>& code, bool square_root) {
    std::array<std::vector<float>, 3> out;
    ComPtr<ID3D11ComputeShader> shader;
    CHECK(SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, &shader)), "optional inputs shader");
    if (!shader) return out;
    const std::array<float, 4> settings = {square_root ? 1.f : 0.f};
    const auto buffer = ConstantBuffer(settings.data(), sizeof(settings));
    std::array<ComPtr<ID3D11Texture2D>, 3> textures;
    std::array<ComPtr<ID3D11UnorderedAccessView>, 3> outputs;
    std::array<ID3D11UnorderedAccessView*, 3> bound = {};
    D3D11_TEXTURE2D_DESC desc = {.Width = SIZE, .Height = SIZE, .MipLevels = 1, .ArraySize = 1, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                 .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
    for (size_t index = 0; index < 3; ++index) {
      desc.Format = (index == 2) ? DXGI_FORMAT_R32_FLOAT : DXGI_FORMAT_R32G32B32A32_FLOAT;
      device->CreateTexture2D(&desc, nullptr, &textures[index]);
      device->CreateUnorderedAccessView(textures[index].Get(), nullptr, &outputs[index]);
      bound[index] = outputs[index].Get();
    }
    std::array<ID3D11ShaderResourceView*, 4> sources = {views[0].Get(), views[1].Get(), views[2].Get(), views[3].Get()};
    context->ClearState();
    context->CSSetShader(shader.Get(), nullptr, 0);
    context->CSSetShaderResources(0, 4, sources.data());
    context->CSSetUnorderedAccessViews(0, 3, bound.data(), nullptr);
    context->CSSetConstantBuffers(0, 1, buffer.GetAddressOf());
    context->Dispatch(SIZE / 8, SIZE / 8, 1);
    context->ClearState();
    for (size_t index = 0; index < 3; ++index) {
      textures[index]->GetDesc(&desc);
      desc.BindFlags = 0;
      desc.Usage = D3D11_USAGE_STAGING;
      desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
      ComPtr<ID3D11Texture2D> staging;
      device->CreateTexture2D(&desc, nullptr, &staging);
      context->CopyResource(staging.Get(), textures[index].Get());
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
      const size_t line = SIZE * ((index == 2) ? 1 : 4);
      out[index].resize(line * SIZE);
      for (UINT y = 0; y < SIZE; ++y) std::memcpy(&out[index][y * line], static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(y) * mapped.RowPitch, line * 4);
      context->Unmap(staging.Get(), 0);
    }
    return out;
  };
  // The largest misses: the blend (of its light and colour together), the colour before, the guide (of the colour and what it was before).
  const auto misses = [&](const std::array<std::vector<float>, 3>& out, bool square_root) {
    std::array<double, 3> largest = {};
    const auto encode = [&](double light) { return square_root ? std::sqrt(light) : light; };
    if (out[0].empty()) return std::array<double, 3>{1e30, 1e30, 1e30};
    for (size_t i = 0; i < TEXELS; ++i) {
      std::array<double, 3> difference = {};
      double size = 0.0;
      for (size_t c = 0; c < 3; ++c) {
        const double colour = pictures[0][i * 4 + c];
        const double light = pictures[1][i * 4 + c];
        const double transmittance = pictures[1][i * 4 + 3];
        const double blend = out[0][i * 4 + c] + (1.0 - out[0][i * 4 + 3]) * encode(colour);
        const double expected = light + transmittance * colour;
        largest[0] = std::max(largest[0], std::fabs((square_root ? blend * blend : blend) - expected) / (light + colour));
        largest[1] = std::max(largest[1], std::fabs(out[1][i * 4 + c] / encode(pictures[2][i * 4 + c]) - 1.0));
        difference[c] = encode(colour) - encode(pictures[3][i * 4 + c]);
        size = std::max({size, encode(colour), encode(pictures[3][i * 4 + c])});
      }
      largest[2] = std::max(largest[2], std::fabs(out[2][i] - (difference[0] + 2.0 * difference[1] + difference[2]) / 4.0) / size);
    }
    return largest;
  };
  const std::vector<uint8_t> ours = ReadFile(built + "\\rr_extra_inputs.cso");
  CHECK(!ours.empty(), "optional inputs: no code");
  if (ours.empty()) return;
  const auto linear = run(ours, false);
  size_t layer_apart = 0;
  size_t before_apart = 0;
  for (size_t i = 0; i < linear[0].size(); ++i) {
    if (i % 4 == 3) continue;
    layer_apart += (linear[0][i] != pictures[1][i]) ? 1 : 0;
    before_apart += (linear[1][i] != pictures[2][i]) ? 1 : 0;
  }
  const auto light_misses = misses(linear, false);
  const auto root_misses = misses(run(ours, true), true);
  std::printf("optional inputs: on the light: layer %zu, colour before %zu values apart from the game's; blend %.2g, guide %.2g; on the square roots: blend %.2g, "
              "colour before %.2g, guide %.2g\n",
              layer_apart, before_apart, light_misses[0], light_misses[2], root_misses[0], root_misses[1], root_misses[2]);
  CHECK(layer_apart == 0 && before_apart == 0 && light_misses[0] <= 1e-6 && light_misses[2] <= 1e-6, "optional inputs: not the colour's space on the light");
  CHECK(root_misses[0] <= 1e-5 && root_misses[1] <= 1e-6 && root_misses[2] <= 1e-6, "optional inputs: not the colour's space on the square roots");
  if (older.empty()) return;
  const auto older_misses = misses(run(ReadFile(older + "\\rr_extra_inputs.cso"), false), false);
  std::printf("optional inputs: CONTROL the older build on the light: blend %.2g, guide %.2g\n", older_misses[0], older_misses[2]);
  CHECK(older_misses[0] > 0.1, "optional inputs: CONTROL the older build blends right on the light");
}

// ------------------------------------------------------------------------------------------- the shared Patch, every game
static void TestPatchBefore(const std::string& pack) {
  // Every game's dumped pixel shaders beside Warhammer III's own, each by the ways the add-ons patch.
  struct Way {
    const char* name;
    bool forward;
    bool end_site;
    bool shadowless;
    uint32_t lobe_reads;
  };
  constexpr std::array<Way, 5> WAYS = {{{"plain", false, false, false, 0}, {"shadowless", false, false, true, 0}, {"shadowless, a lobe of 2", false, false, true, 2},
                                        {"forward, at the end", true, true, false, 0}, {"forward, the whole light", true, true, true, 0}}};
  const std::filesystem::path dumps = std::filesystem::path(pack).parent_path().parent_path();
  size_t games = 0;
  for (const auto& folder : std::filesystem::directory_iterator(dumps)) {
    const auto csos = folder.path() / "cso";
    if (folder.path().filename().string().find("_tw") == std::string::npos || !std::filesystem::exists(csos)) continue;
    ++games;
    size_t shaders = 0;
    std::array<size_t, WAYS.size()> patched = {};
    std::array<size_t, WAYS.size()> apart = {};
    for (const auto& file : std::filesystem::directory_iterator(csos)) {
      if (file.path().filename().string().find(".ps_") == std::string::npos) continue;
      const auto code = ReadFile(file.path().string());
      ++shaders;
      for (size_t w = 0; w < WAYS.size(); ++w) {
        for (const uint32_t colour_register : {1u, 0u, 2u}) {
          const auto now = sun_patch::Patch(code, WAYS[w].forward, colour_register, false, WAYS[w].end_site, WAYS[w].shadowless, WAYS[w].lobe_reads);
          patched[w] += now.empty() ? 0 : 1;
          apart[w] += (now != sun_patch_before::Patch(code, WAYS[w].forward, colour_register, false, WAYS[w].end_site, WAYS[w].shadowless, WAYS[w].lobe_reads)) ? 1 : 0;
        }
      }
    }
    std::printf("Patch as before, %s: %zu pixel shaders;", folder.path().filename().string().c_str(), shaders);
    for (size_t w = 0; w < WAYS.size(); ++w) {
      std::printf(" %s %zu patched, %zu apart;", WAYS[w].name, patched[w], apart[w]);
      CHECK(apart[w] == 0, "Patch: %s changed for %zu shaders of %s", WAYS[w].name, apart[w], folder.path().filename().string().c_str());
    }
    std::printf("\n");
  }
  CHECK(games >= 8, "Patch as before: only %zu games' shaders", games);
}

// ---------------------------------------------------------------------------------------- the far trees' cards facing the sun
static void TestFarTrees(const std::string& pack, const std::string& built, const std::string& older) {
  struct Shader {
    const char* game;
    const char* ours;
    bool positions;  // every input a POSITION
  };
  constexpr UINT TREES = 16;
  constexpr std::array<std::array<float, 2>, 3> CORNERS = {{{-3.f, 0.f}, {3.f, 0.f}, {-3.f, 9.f}}};
  std::mt19937 random(2468);
  std::uniform_real_distribution<float> place(-400.f, 400.f);
  std::uniform_real_distribution<float> any(-1.f, 1.f);
  std::array<std::array<float, 3>, TREES> trees = {};
  for (auto& tree : trees) tree = {place(random), place(random) * 0.05f, place(random)};
  D3D11_BUFFER_DESC so_desc = {.ByteWidth = 256, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_STREAM_OUTPUT};
  ComPtr<ID3D11Buffer> so;
  device->CreateBuffer(&so_desc, nullptr, &so);
  so_desc.Usage = D3D11_USAGE_STAGING;
  so_desc.BindFlags = 0;
  so_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Buffer> staging;
  device->CreateBuffer(&so_desc, nullptr, &staging);

  for (const auto& shader : {Shader{"01830D95", "rt_capture_far_tree", false}, Shader{"CC8297ED", "rt_capture_far_tree_positions", true}}) {
    // The 3 corners' world places under a view (the game's) or a sun (ours) toward `toward`, one tree at a time.
    const auto run = [&](const std::vector<uint8_t>& code, const char* world_semantic, UINT world_index, const std::array<float, 3>& toward) {
      std::vector<float> world;
      std::vector<D3D11_INPUT_ELEMENT_DESC> elements;
      for (UINT i = 0; i < 5; ++i) {
        elements.push_back({(shader.positions || i == 0) ? "POSITION" : "TEXCOORD", (shader.positions || i == 0) ? i : (i - 1),
                            DXGI_FORMAT_R32G32B32A32_FLOAT, 0, i * 16, D3D11_INPUT_PER_VERTEX_DATA, 0});
      }
      ComPtr<ID3D11InputLayout> layout;
      ComPtr<ID3D11VertexShader> vs;
      ComPtr<ID3D11GeometryShader> gs;
      const D3D11_SO_DECLARATION_ENTRY entry = {.SemanticName = world_semantic, .SemanticIndex = world_index, .ComponentCount = 3};
      const UINT stride = 12;
      if (code.empty() || FAILED(device->CreateInputLayout(elements.data(), 5, code.data(), code.size(), &layout))
          || FAILED(device->CreateVertexShader(code.data(), code.size(), nullptr, &vs))
          || FAILED(device->CreateGeometryShaderWithStreamOutput(code.data(), code.size(), &entry, 1, &stride, 1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr, &gs))) {
        return world;
      }
      const auto sun = ColourTexture(1, 1, false, {toward[0], toward[1], toward[2], 1.f});
      const std::array<float, 8> billboard = {0.f, 0.f, 0.f, 0.f, -2.f, -1.f, 0.f, 8.f};  // the cull range before every tree, 8 views
      const auto billboard_buffer = ConstantBuffer(billboard.data(), sizeof(billboard));
      for (const auto& tree : trees) {
        std::array<float, 66 * 4> camera = {};
        for (int c = 0; c < 3; ++c) camera[c] = tree[c] + toward[c] * 1000.f;
        camera[19 * 4 + 2] = -toward[1];  // the view's direction, its height
        for (int c = 0; c < 4; ++c) camera[(10 + c) * 4 + c] = 1.f;
        const auto camera_buffer = ConstantBuffer(camera.data(), sizeof(camera));
        std::array<std::array<float, 20>, 3> vertices = {};
        for (size_t v = 0; v < 3; ++v) {
          vertices[v] = {CORNERS[v][0], CORNERS[v][1], 0.f, 1.f, 0.5f, 0.5f, 0.f, 0.f, tree[0], tree[1], tree[2], 1.f, 0.6f, 0.f, 0.8f, 1.2f, 0.5f, 0.f, 0.f, 0.f};
        }
        const D3D11_BUFFER_DESC desc = {.ByteWidth = sizeof(vertices), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_VERTEX_BUFFER};
        const D3D11_SUBRESOURCE_DATA data = {.pSysMem = vertices.data()};
        ComPtr<ID3D11Buffer> vertex_buffer;
        device->CreateBuffer(&desc, &data, &vertex_buffer);
        const UINT vertex_stride = 80;
        const UINT zero = 0;
        context->IASetVertexBuffers(0, 1, vertex_buffer.GetAddressOf(), &vertex_stride, &zero);
        context->IASetInputLayout(layout.Get());
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        context->VSSetShader(vs.Get(), nullptr, 0);
        context->VSSetConstantBuffers(0, 1, camera_buffer.GetAddressOf());
        context->VSSetConstantBuffers(1, 1, billboard_buffer.GetAddressOf());
        context->VSSetShaderResources(0, 1, sun.GetAddressOf());
        context->GSSetShader(gs.Get(), nullptr, 0);
        context->PSSetShader(nullptr, nullptr, 0);
        context->SOSetTargets(1, so.GetAddressOf(), &zero);
        context->Draw(3, 0);
        ID3D11Buffer* none = nullptr;
        context->SOSetTargets(1, &none, &zero);
        context->CopyResource(staging.Get(), so.Get());
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return std::vector<float>();
        world.insert(world.end(), static_cast<const float*>(mapped.pData), static_cast<const float*>(mapped.pData) + 9);
        context->Unmap(staging.Get(), 0);
      }
      context->ClearState();
      return world;
    };
    const auto game = ReadFile(pack + "\\0x" + shader.game + ".vs_5_0.cso");
    const auto ours = ReadFile(built + "\\" + shader.ours + ".cso");
    const auto before = older.empty() ? std::vector<uint8_t>() : ReadFile(older + "\\" + shader.ours + ".cso");
    for (const double height : {5.0, 40.0, 60.0, 70.0, 80.0, 89.0}) {
      const double turn = 0.7 + any(random);
      const double up = height * 0.017453292519943295;
      const std::array<float, 3> toward = {static_cast<float>(std::cos(up) * std::cos(turn)), static_cast<float>(std::sin(up)), static_cast<float>(std::cos(up) * std::sin(turn))};
      const auto reference = run(game, "TEXCOORD", 2, toward);
      const auto apart = [&](const std::vector<uint8_t>& code) {
        const auto world = run(code, "TEXCOORD", 0, toward);
        if (world.empty() || world.size() != reference.size()) return std::numeric_limits<double>::infinity();
        double worst = 0.0;
        for (size_t i = 0; i < world.size(); ++i) worst = std::isfinite(world[i]) ? std::max(worst, std::fabs(double(world[i]) - reference[i])) : std::numeric_limits<double>::infinity();
        return worst;
      };
      const double error = apart(ours);
      std::printf("far tree %s, the sun at %.0f degrees: %.5f m from the game's card", shader.game, height, error);
      CHECK(error <= 0.01, "far tree %s at %.0f degrees: %.4f m from the game's card", shader.game, height, error);
      if (!before.empty()) {
        const double control = apart(before);
        std::printf("; CONTROL the older build %.3f m", control);
        CHECK(height < 80.0 || control > 1.0, "far tree %s: CONTROL the older build leans too", shader.game);
      }
      std::printf("\n");
    }
  }
}

// 14. Last frame's place of what the game's instances move (dxbc.hpp AddPreviousPosition with INSTANCE_RECORD and INSTANCE_STREAM, AddVelocityTarget): the game's
//     vertex shader (its bytes) with random vertices, poses, records and materials, 6 instances, every output streamed out.
//     A: the patched shader's last place = the game's own place in a second draw whose record, pose and time are last frame's, within 1e-4 m; every
//     other output the game's bits. B: standing, the time still: last = now within 1e-5 m. Refused: a record whose pose lies elsewhere, a vertex
//     stream without last frame's rows.
//     PLANTED, each must miss A: this frame's time (where the shader reads it), each of the four loads left out alone, this frame's pose; with the rows
//     in the vertex stream each of the three this frame's, and the game's own last place (its wave left out).
//     C (the banners, the chalice's liquid and marked weapons, each of their pixel shaders): drawn over 3840 x 2160 under two cameras with jitter, rt3 = the closed form
//     of both places (as they reach the pixel, read by a shader of ours) within 1e-3 px, the game's flag byte with bit 4, every other target the game's
//     bits. PLANTED: last and now the wrong way round; for the marked banner's also the other families' registers (v1 and v2, here the normal); for a
//     computed flag byte also its bit 4 left out.
//     D (each family's first): last frame's camera turned so far that part of the surface was behind it. Its motion there (w < -0.05) exactly 0, before it
//     (w > 0.05) the closed form within 1e-3 of it. PLANTED: the test on w left out. Every GAP_PS of object_motion.hpp is patched and taken by the runtime.
//     E (TestGameMotion, dxbc.hpp AddLastCameraTest): the game's own motion with the test on last frame's w. All 327 velocity pixel shaders and the fill
//     are patched and taken by the runtime, a shader without a velocity and an already patched one refused (WH3_SHADERS_PATCHED: a folder for the
//     patched bytes, mov6's port6.py compares them with its own). Seven velocity shaders of both forms (w in .z, w in .w) and the fill, D's turned
//     camera, over the whole screen: behind last frame's camera (w < -0.05) exactly 0, before it (w > 0.05) the closed form and the game's own motion,
//     every other target the game's bits; the fill's stencil bits as the game's. PLANTED: the test on w left out; another component tested.
constexpr UINT PLACE_VERTICES = 3;
constexpr UINT PLACE_INSTANCES = 6;
constexpr UINT RECORD_BYTES = 184;
constexpr UINT POSES_WIDTH = 1023;  // a bone's three texels never break over two rows
constexpr UINT POSES_HEIGHT = 16;

struct PlaceShader {
  const char* hash;
  const char* what;
  const char* last;       // the output that takes last frame's place
  const char* now;
  bool time;              // it moves by the time too
  UINT material_slot;     // its structured material, 0: none
  UINT material_stride;
  bool stream = false;    // its rows come in the vertex stream (POSITION1 to 3, last frame's POSITION10 to 12), here from the records too
};
constexpr std::array PLACE_SHADERS = {
    PlaceShader{"C0ED2883", "unit banners", "TEXCOORD6", "TEXCOORD0", false, 0, 0},
    PlaceShader{"0EB3AF84", "the sea elemental's body", "TEXCOORD10", "TEXCOORD0", true, 4, 220},
    PlaceShader{"BC3F3209", "the Cauldron of Blood's liquid", "TEXCOORD10", "TEXCOORD0", true, 5, 36},
    PlaceShader{"42E93502", "the Khorne ram's skulls", "TEXCOORD10", "TEXCOORD0", true, 4, 40},
    PlaceShader{"006F8ED8", "the liquid in a chalice", "TEXCOORD0", "TEXCOORD1", true, 0, 0, true},
};

struct PlaceScene {
  std::vector<uint8_t> records;
  std::array<float, 66 * 4> camera = {};
  ComPtr<ID3D11ShaderResourceView> poses;
  std::vector<std::array<float, 4>> positions;  // empty: random vertices
  std::vector<ComPtr<ID3D11ShaderResourceView>> pixel_views;  // the pixel shader's first slots; the others get noise
  std::optional<float> first_scale;                           // cb1[0].x; else random
};

using Streams = std::map<std::string, std::vector<uint32_t>>;  // an output's bits, vertex by vertex

static float AsFloat(uint32_t bits) { return std::bit_cast<float>(bits); }

static void PutRow(std::vector<uint8_t>* records, UINT instance, UINT byte, const std::array<float, 4>& row) {
  std::memcpy(records->data() + (size_t{instance} * RECORD_BYTES) + byte, row.data(), 16);
}

// Rows of a turn about y by `angle` at `place`, into a record from `byte` on.
static void PutRows(std::vector<uint8_t>* records, UINT instance, UINT byte, float angle, const std::array<float, 3>& place) {
  PutRow(records, instance, byte, {std::cos(angle), 0.f, std::sin(angle), place[0]});
  PutRow(records, instance, byte + 16, {0.f, 1.f, 0.f, place[1]});
  PutRow(records, instance, byte + 32, {-std::sin(angle), 0.f, std::cos(angle), place[2]});
}

static ComPtr<ID3D11ShaderResourceView> BufferView(const void* data, UINT bytes, UINT stride) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                  .MiscFlags = static_cast<UINT>(stride != 0 ? D3D11_RESOURCE_MISC_BUFFER_STRUCTURED : D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS), .StructureByteStride = stride};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, &initial, &buffer);
  D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = (stride != 0 ? DXGI_FORMAT_UNKNOWN : DXGI_FORMAT_R32_TYPELESS), .ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX};
  view_desc.BufferEx = {.FirstElement = 0, .NumElements = bytes / (stride != 0 ? stride : 4), .Flags = (stride != 0 ? 0u : static_cast<UINT>(D3D11_BUFFEREX_SRV_FLAG_RAW))};
  ComPtr<ID3D11ShaderResourceView> view;
  device->CreateShaderResourceView(buffer.Get(), &view_desc, &view);
  return view;
}

// `code`, a vertex shader of the game's (or patched), with everything it reads; false: refused by the runtime. `inputs`: the game's own bytes.
static bool BindPlaces(const std::vector<uint8_t>& code, const std::vector<uint8_t>& inputs, const PlaceShader& shader, const PlaceScene& scene) {
  context->ClearState();
  ComPtr<ID3D11ShaderReflection> reflection;
  ComPtr<ID3D11VertexShader> vs;
  if (code.empty() || FAILED(device->CreateVertexShader(code.data(), code.size(), nullptr, &vs))
      || FAILED(D3DReflect(inputs.data(), inputs.size(), IID_PPV_ARGS(&reflection)))) {
    return false;
  }
  D3D11_SHADER_DESC shader_desc = {};
  reflection->GetDesc(&shader_desc);
  std::vector<D3D11_INPUT_ELEMENT_DESC> elements;
  std::vector<UINT> semantic_indices;
  for (UINT p = 0; p < shader_desc.InputParameters; ++p) {
    D3D11_SIGNATURE_PARAMETER_DESC param = {};
    reflection->GetInputParameterDesc(p, &param);
    if (param.SystemValueType != D3D_NAME_UNDEFINED) continue;
    const bool position = std::string_view(param.SemanticName) == "POSITION";
    semantic_indices.push_back(position ? param.SemanticIndex : 99u);
    const DXGI_FORMAT format = (param.ComponentType == D3D_REGISTER_COMPONENT_UINT32 ? DXGI_FORMAT_R32G32B32A32_UINT : DXGI_FORMAT_R32G32B32A32_FLOAT);
    const UINT vertex_byte = static_cast<UINT>(elements.size() * 16);
    if (position && shader.stream && param.SemanticIndex >= 1 && param.SemanticIndex <= 3) {
      elements.push_back({"POSITION", param.SemanticIndex, format, 1, (param.SemanticIndex - 1) * 16, D3D11_INPUT_PER_INSTANCE_DATA, 1});
    } else if (position && shader.stream && param.SemanticIndex >= 10 && param.SemanticIndex <= 12) {
      elements.push_back({"POSITION", param.SemanticIndex, format, 1, 48 + ((param.SemanticIndex - 10) * 16), D3D11_INPUT_PER_INSTANCE_DATA, 1});
    } else {
      elements.push_back({param.SemanticName, param.SemanticIndex, format, 0, vertex_byte, D3D11_INPUT_PER_VERTEX_DATA, 0});
    }
  }
  std::mt19937 random(777);
  std::uniform_real_distribution<float> share(0.f, 1.f);
  std::vector<std::array<float, 4>> vertices;
  for (UINT v = 0; v < PLACE_VERTICES; ++v) {
    for (const UINT index : semantic_indices) {
      std::array<float, 4> value = {share(random), share(random), share(random), share(random)};
      if (index == 0) value = (scene.positions.empty() ? std::array<float, 4>{4.f * value[0] - 2.f, 4.f * value[1] - 2.f, 4.f * value[2] - 2.f, 1.f} : scene.positions[v]);
      // A four-bone shader's weights: together at most 1.
      if (index == 2) value = {value[0] / 3.f, value[1] / 3.f, value[2] / 3.f, value[3]};
      if (shader.stream && index == 4) value[3] = 2000.f;  // opaque: a fading shader throws away what is below its dither map
      vertices.push_back(value);
    }
  }
  ComPtr<ID3D11InputLayout> layout;
  if (FAILED(device->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()), inputs.data(), inputs.size(), &layout))) return false;
  const D3D11_BUFFER_DESC vertex_desc = {.ByteWidth = static_cast<UINT>(vertices.size() * 16), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_VERTEX_BUFFER};
  const D3D11_SUBRESOURCE_DATA vertex_data = {.pSysMem = vertices.data()};
  ComPtr<ID3D11Buffer> vertex_buffer;
  device->CreateBuffer(&vertex_desc, &vertex_data, &vertex_buffer);
  const auto stride = static_cast<UINT>(elements.size() * 16);
  const UINT zero = 0;
  context->IASetVertexBuffers(0, 1, vertex_buffer.GetAddressOf(), &stride, &zero);
  if (shader.stream) {
    const D3D11_BUFFER_DESC instance_desc = {.ByteWidth = static_cast<UINT>(scene.records.size()), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_VERTEX_BUFFER};
    const D3D11_SUBRESOURCE_DATA instance_data = {.pSysMem = scene.records.data()};
    ComPtr<ID3D11Buffer> instance_buffer;
    device->CreateBuffer(&instance_desc, &instance_data, &instance_buffer);
    context->IASetVertexBuffers(1, 1, instance_buffer.GetAddressOf(), &RECORD_BYTES, &zero);
  }
  context->IASetInputLayout(layout.Get());
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(vs.Get(), nullptr, 0);

  // The records behind 64 bytes of other data (cb3[0].x), the poses' width in cb2[0].z, no pixel selection (cb1), random material constants (cb4).
  std::vector<uint8_t> bytes(64, 0x55);
  bytes.insert(bytes.end(), scene.records.begin(), scene.records.end());
  const std::array<uint32_t, 4> first_byte = {64, 0, 0, 0};
  const std::array<float, 4> poses_size = {static_cast<float>(POSES_HEIGHT), static_cast<float>(POSES_HEIGHT), static_cast<float>(POSES_WIDTH), static_cast<float>(POSES_WIDTH)};
  const std::array<float, 8 * 4> none = {};
  std::array<float, 32 * 4> material = {};
  for (float& value : material) value = 0.25f + share(random);
  const std::array<ComPtr<ID3D11Buffer>, 5> constants = {ConstantBuffer(scene.camera.data(), sizeof(scene.camera)), ConstantBuffer(none.data(), sizeof(none)),
                                                         ConstantBuffer(poses_size.data(), sizeof(poses_size)), ConstantBuffer(first_byte.data(), sizeof(first_byte)),
                                                         ConstantBuffer(material.data(), sizeof(material))};
  for (UINT slot = 0; slot < constants.size(); ++slot) context->VSSetConstantBuffers(slot, 1, constants[slot].GetAddressOf());
  std::vector<float> noise(64 * 64 * 4);
  for (float& value : noise) value = share(random);
  const auto noise_view = ColourTexture(64, 64, false, noise);
  const auto records_view = BufferView(bytes.data(), static_cast<UINT>(bytes.size()), 0);
  context->VSSetShaderResources(0, 1, scene.poses.GetAddressOf());
  context->VSSetShaderResources(2, 1, records_view.GetAddressOf());
  context->VSSetShaderResources(3, 1, noise_view.GetAddressOf());
  context->VSSetShaderResources(4, 1, noise_view.GetAddressOf());
  if (shader.material_slot != 0) {
    std::vector<float> materials(4 * shader.material_stride / 4);
    for (float& value : materials) value = 0.1f + share(random);
    const auto materials_view = BufferView(materials.data(), static_cast<UINT>(materials.size() * 4), shader.material_stride);
    context->VSSetShaderResources(shader.material_slot, 1, materials_view.GetAddressOf());
  }
  D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP,
                                     .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  device->CreateSamplerState(&sampler_desc, &sampler);
  context->VSSetSamplers(0, 1, sampler.GetAddressOf());
  return true;
}

// Every output of `code` for the scene's vertices; empty: refused.
static Streams StreamPlaces(const std::vector<uint8_t>& code, const std::vector<uint8_t>& inputs, const PlaceShader& shader, const PlaceScene& scene) {
  if (!BindPlaces(code, inputs, shader, scene)) return {};
  ComPtr<ID3D11ShaderReflection> reflection;
  if (FAILED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&reflection)))) return {};
  D3D11_SHADER_DESC shader_desc = {};
  reflection->GetDesc(&shader_desc);
  std::vector<D3D11_SO_DECLARATION_ENTRY> entries;
  UINT parts = 0;
  for (UINT p = 0; p < shader_desc.OutputParameters; ++p) {
    D3D11_SIGNATURE_PARAMETER_DESC param = {};
    reflection->GetOutputParameterDesc(p, &param);
    entries.push_back({.SemanticName = param.SemanticName, .SemanticIndex = param.SemanticIndex, .ComponentCount = static_cast<BYTE>(std::popcount(param.Mask))});
    parts += entries.back().ComponentCount;
  }
  const UINT stride = parts * 4;
  ComPtr<ID3D11GeometryShader> gs;
  if (FAILED(device->CreateGeometryShaderWithStreamOutput(code.data(), code.size(), entries.data(), static_cast<UINT>(entries.size()), &stride, 1,
                                                          D3D11_SO_NO_RASTERIZED_STREAM, nullptr, &gs))) {
    return {};
  }
  D3D11_BUFFER_DESC so_desc = {.ByteWidth = stride * PLACE_VERTICES * PLACE_INSTANCES, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_STREAM_OUTPUT};
  ComPtr<ID3D11Buffer> so;
  device->CreateBuffer(&so_desc, nullptr, &so);
  so_desc.Usage = D3D11_USAGE_STAGING;
  so_desc.BindFlags = 0;
  so_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Buffer> staging;
  device->CreateBuffer(&so_desc, nullptr, &staging);
  context->GSSetShader(gs.Get(), nullptr, 0);
  const UINT zero = 0;
  context->SOSetTargets(1, so.GetAddressOf(), &zero);
  context->DrawInstanced(PLACE_VERTICES, PLACE_INSTANCES, 0, 0);
  context->ClearState();
  context->CopyResource(staging.Get(), so.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return {};
  Streams streams;
  const auto* word = static_cast<const uint32_t*>(mapped.pData);
  for (UINT vertex = 0; vertex < PLACE_VERTICES * PLACE_INSTANCES; ++vertex) {
    for (const auto& entry : entries) {
      auto& stream = streams[std::string(entry.SemanticName) + std::to_string(entry.SemanticIndex)];
      stream.insert(stream.end(), word, word + entry.ComponentCount);
      word += entry.ComponentCount;
    }
  }
  context->Unmap(staging.Get(), 0);
  return streams;
}

// The largest distance along an axis between output `a_name` of `a` and `b_name` of `b` (xyz), infinite: missing or no number.
static double PlacesApart(const Streams& a, const std::string& a_name, const Streams& b, const std::string& b_name) {
  const auto a_found = a.find(a_name);
  const auto b_found = b.find(b_name);
  if (a_found == a.end() || b_found == b.end()) return std::numeric_limits<double>::infinity();
  constexpr size_t VERTICES = PLACE_VERTICES * PLACE_INSTANCES;
  const size_t a_parts = a_found->second.size() / VERTICES;
  const size_t b_parts = b_found->second.size() / VERTICES;
  double worst = 0.0;
  for (size_t vertex = 0; vertex < VERTICES; ++vertex) {
    for (size_t part = 0; part < 3; ++part) {
      const double apart = std::fabs(double(AsFloat(a_found->second[(vertex * a_parts) + part])) - AsFloat(b_found->second[(vertex * b_parts) + part]));
      worst = (std::isfinite(apart) ? std::max(worst, apart) : std::numeric_limits<double>::infinity());
    }
  }
  return worst;
}

// The patched program's part of our own, edited: `edit` gets its tokens and where the added `iadd r.xyzw, r.xxxx, l(48, 64, 80, 180)` begins.
template <typename EditFunction>
static std::vector<uint8_t> EditProgram(const std::vector<uint8_t>& code, const EditFunction& edit) {
  namespace dxbc = twattila::dxbc;
  dxbc::Program program = dxbc::Read(code);
  size_t offsets_at = 0;
  for (size_t at = 2; at < program.tokens.size(); at += dxbc::Length(program.tokens, at)) {
    constexpr std::array<uint32_t, 4> PAST_BYTES = {48, 64, 80, 180};
    if ((program.tokens[at] & 0x7FF) == dxbc::OP_IADD && dxbc::Length(program.tokens, at) == 10 && std::equal(PAST_BYTES.begin(), PAST_BYTES.end(), &program.tokens[at + 6])) offsets_at = at;
  }
  if (!edit(&program.tokens, offsets_at)) return {};
  program.tokens[1] = static_cast<uint32_t>(program.tokens.size());
  return dxbc::Write(code, program);
}

struct Drawn {
  std::array<std::vector<uint32_t>, 7> targets;  // each pixel's words, x to w
};

// `vs` and `ps` over the whole screen into targets 0 to 3 (rgba floats, 3: two), 5 and 6 (a number each).
static std::optional<Drawn> DrawPlaces(const std::vector<uint8_t>& vs_code, const std::vector<uint8_t>& vs_inputs, const std::vector<uint8_t>& ps_code, const PlaceShader& shader,
                                       const PlaceScene& scene) {
  ComPtr<ID3D11PixelShader> ps;
  if (ps_code.empty() || !BindPlaces(vs_code, vs_inputs, shader, scene) || FAILED(device->CreatePixelShader(ps_code.data(), ps_code.size(), nullptr, &ps))) return std::nullopt;
  std::mt19937 random(4321);
  std::uniform_real_distribution<float> share(0.f, 1.f);
  std::vector<float> noise(64 * 64 * 4);
  std::array<ComPtr<ID3D11ShaderResourceView>, 12> textures;  // the fading one reads its dither map at t3, the layers one slot later
  for (UINT slot = 0; slot < textures.size(); ++slot) {
    for (float& value : noise) value = share(random);
    textures[slot] = (slot < scene.pixel_views.size() ? scene.pixel_views[slot] : ColourTexture(64, 64, false, noise));
    context->PSSetShaderResources(slot, 1, textures[slot].GetAddressOf());
  }
  std::array<float, 16 * 4> blend = {};
  for (float& value : blend) value = share(random);
  for (size_t value = (11 * 4) + 3; value < (13 * 4) + 3; ++value) blend[value] = 0.f;  // no texture cuts holes
  std::array<float, 8 * 4> scales = {};
  for (float& value : scales) value = share(random);
  scales[0] = scene.first_scale.value_or(scales[0]);
  const std::array<ComPtr<ID3D11Buffer>, 4> constants = {ConstantBuffer(scene.camera.data(), sizeof(scene.camera)), ConstantBuffer(scales.data(), sizeof(scales)),
                                                         ConstantBuffer(scales.data(), sizeof(scales)), ConstantBuffer(blend.data(), sizeof(blend))};
  for (UINT slot = 0; slot < constants.size(); ++slot) context->PSSetConstantBuffers(slot, 1, constants[slot].GetAddressOf());
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP,
                                           .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  device->CreateSamplerState(&sampler_desc, &sampler);
  for (UINT slot = 0; slot < 4; ++slot) context->PSSetSamplers(slot, 1, sampler.GetAddressOf());
  const D3D11_RASTERIZER_DESC raster_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  ComPtr<ID3D11RasterizerState> raster;
  device->CreateRasterizerState(&raster_desc, &raster);
  context->RSSetState(raster.Get());
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(PASS_WIDTH), .Height = static_cast<float>(PASS_HEIGHT), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->PSSetShader(ps.Get(), nullptr, 0);

  constexpr std::array<std::pair<UINT, DXGI_FORMAT>, 6> TARGETS = {{{0, DXGI_FORMAT_R32G32B32A32_FLOAT}, {1, DXGI_FORMAT_R32G32B32A32_FLOAT}, {2, DXGI_FORMAT_R32G32B32A32_FLOAT},
                                                                    {3, DXGI_FORMAT_R32G32_FLOAT}, {5, DXGI_FORMAT_R32_UINT}, {6, DXGI_FORMAT_R32_UINT}}};
  std::array<ComPtr<ID3D11Texture2D>, 7> targets;
  std::array<ComPtr<ID3D11RenderTargetView>, 7> views;
  std::array<ID3D11RenderTargetView*, 7> bound = {};
  D3D11_TEXTURE2D_DESC desc = {.Width = PASS_WIDTH, .Height = PASS_HEIGHT, .MipLevels = 1, .ArraySize = 1, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                               .BindFlags = D3D11_BIND_RENDER_TARGET};
  for (const auto& [slot, format] : TARGETS) {
    desc.Format = format;
    device->CreateTexture2D(&desc, nullptr, &targets[slot]);
    device->CreateRenderTargetView(targets[slot].Get(), nullptr, &views[slot]);
    constexpr std::array<float, 4> CLEAR = {77.f, 77.f, 77.f, 77.f};
    context->ClearRenderTargetView(views[slot].Get(), CLEAR.data());
    bound[slot] = views[slot].Get();
  }
  context->OMSetRenderTargets(static_cast<UINT>(bound.size()), bound.data(), nullptr);
  context->DrawInstanced(PLACE_VERTICES, 1, 0, 0);
  context->ClearState();
  Drawn drawn;
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  for (const auto& [slot, format] : TARGETS) {
    desc.Format = format;
    const size_t words = (slot >= 5 ? 1 : (slot == 3 ? 2 : 4));
    ComPtr<ID3D11Texture2D> staging;
    device->CreateTexture2D(&desc, nullptr, &staging);
    context->CopyResource(staging.Get(), targets[slot].Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return std::nullopt;
    drawn.targets[slot].resize(size_t{PASS_WIDTH} * PASS_HEIGHT * words);
    for (size_t y = 0; y < PASS_HEIGHT; ++y) {
      std::memcpy(&drawn.targets[slot][y * PASS_WIDTH * words], static_cast<const uint8_t*>(mapped.pData) + (y * mapped.RowPitch), PASS_WIDTH * words * 4);
    }
    context->Unmap(staging.Get(), 0);
  }
  return drawn;
}

constexpr double PLACE_FOV = 1.0472;
// The game's camera buffer at the origin, looking along +z; last frame's camera beside it, turned by `last_yaw` and `last_pitch`.
static std::array<float, 66 * 4> PlaceCamera(float time, float last_time, double last_yaw, double last_pitch) {
  const Matrix projection = Projection(PLACE_FOV, double(PASS_WIDTH) / PASS_HEIGHT, 1.0, 13000.0);
  auto values = CameraBuffer({0.0, 0.0, 0.0}, View({0.0, 0.0, 0.0}, 0.0, 0.0), projection, 1.f, 13000.f, PASS_WIDTH, PASS_HEIGHT);
  values[35 * 4] = time;
  values[(35 * 4) + 1] = last_time;
  // The game's jitter, in clip units: this frame's c64.yz, last frame's c65.xy; c14 to c17 last frame's view-projection.
  values[(64 * 4) + 1] = 0.31f * 2.f / PASS_WIDTH;
  values[(64 * 4) + 2] = -0.44f * 2.f / PASS_HEIGHT;
  values[65 * 4] = -0.12f * 2.f / PASS_WIDTH;
  values[(65 * 4) + 1] = 0.27f * 2.f / PASS_HEIGHT;
  const Matrix last = Multiply(projection, View({0.03, -0.02, 0.05}, last_yaw, last_pitch));
  for (size_t k = 0; k < 16; ++k) values[(14 * 4) + k] = static_cast<float>(last[k]);
  return values;
}

static void TestLastPlaces(const std::string& pack, const std::string& repo) {
  namespace dxbc = twattila::dxbc;
  constexpr double PLACE_BAR = 1e-4;     // m
  constexpr double STANDING_BAR = 1e-5;  // m
  constexpr double MOTION_BAR = 1e-3;    // px of 3840 x 2160
  std::mt19937 random(20261224);
  std::uniform_real_distribution<float> any(-1.f, 1.f);
  const auto poses = [&](float spread, float shift) {
    std::vector<float> texels(size_t{POSES_WIDTH} * POSES_HEIGHT * 4);
    for (size_t texel = 0; texel < texels.size() / 4; ++texel) {
      for (size_t part = 0; part < 4; ++part) texels[(texel * 4) + part] = (part == 3 ? shift * any(random) : (part == texel % 3 ? 1.f : 0.f) + (spread * any(random)));
    }
    return ColourTexture(POSES_WIDTH, POSES_HEIGHT, false, texels);
  };
  const auto put_number = [](std::vector<uint8_t>* records, UINT instance, UINT byte, auto value) { std::memcpy(records->data() + (size_t{instance} * RECORD_BYTES) + byte, &value, 4); };

  for (const PlaceShader& shader : PLACE_SHADERS) {
    const std::vector<uint8_t> game = ReadFile(pack + "\\0x" + shader.hash + ".vs_5_0.cso");
    const std::vector<uint8_t> ours = dxbc::AddPreviousPosition(game, (shader.stream ? dxbc::PastPlacement::INSTANCE_STREAM : dxbc::PastPlacement::INSTANCE_RECORD));
    CHECK(!game.empty() && !ours.empty(), "vs %s: not patched", shader.hash);
    if (ours.empty()) continue;

    PlaceScene now = {.records = std::vector<uint8_t>(size_t{PLACE_INSTANCES} * RECORD_BYTES), .camera = PlaceCamera(12.7f, 11.9f, 0.01, 0.004), .poses = poses(0.5f, 1.f)};
    for (UINT instance = 0; instance < PLACE_INSTANCES; ++instance) {
      for (UINT byte = 0; byte < RECORD_BYTES; byte += 4) put_number(&now.records, instance, byte, any(random));
      PutRows(&now.records, instance, 0, 3.f * any(random), {15.f * any(random), 15.f * any(random), 15.f * any(random)});
      PutRows(&now.records, instance, 48, 3.f * any(random), {15.f * any(random), 15.f * any(random), 15.f * any(random)});
      put_number(&now.records, instance, 96, 90.f * static_cast<float>(instance));
      put_number(&now.records, instance, 180, 90.f * static_cast<float>(instance) + (instance == 5 ? 45.f : 30.f));
      put_number(&now.records, instance, 176, (instance % 4) | 0x70000u);  // its material's number, another in the upper half
    }
    PlaceScene last = now;
    last.camera[35 * 4] = now.camera[(35 * 4) + 1];
    PlaceScene standing = now;
    standing.camera[(35 * 4) + 1] = standing.camera[35 * 4];
    for (UINT instance = 0; instance < PLACE_INSTANCES; ++instance) {
      uint8_t* last_record = last.records.data() + (size_t{instance} * RECORD_BYTES);
      std::memmove(last_record, last_record + 48, 48);
      std::memcpy(last_record + 96, last_record + 180, 4);
      uint8_t* standing_record = standing.records.data() + (size_t{instance} * RECORD_BYTES);
      std::memcpy(standing_record + 48, standing_record, 48);
      std::memcpy(standing_record + 180, standing_record + 96, 4);
    }

    const Streams game_now = StreamPlaces(game, game, shader, now);
    const Streams game_last = StreamPlaces(game, game, shader, last);
    const Streams ours_now = StreamPlaces(ours, game, shader, now);
    const Streams ours_standing = StreamPlaces(ours, game, shader, standing);
    const double error = PlacesApart(ours_now, shader.last, game_last, shader.now);
    const double moved = PlacesApart(game_now, shader.now, game_last, shader.now);
    const double stands = PlacesApart(ours_standing, shader.last, ours_standing, shader.now);
    size_t other_values = 0;
    size_t other_bits = 0;
    for (const auto& [name, values] : game_now) {
      const auto found = ours_now.find(name);
      const size_t parts = values.size() / (PLACE_VERTICES * PLACE_INSTANCES);
      for (size_t value = 0; value < values.size(); ++value) {
        if (name == shader.last && value % parts < 3) continue;  // the game's zero or half of a last place
        ++other_values;
        other_bits += (found == ours_now.end() || found->second.size() != values.size() || found->second[value] != values[value] ? 1 : 0);
      }
    }
    std::printf("last place %s (%s): %.7f m from the game's own draw of last frame (moved up to %.2f m), standing %.7f m; %zu of %zu other values not the game's bits\n",
                shader.hash, shader.what, error, moved, stands, other_bits, other_values);
    CHECK(error <= PLACE_BAR, "vs %s: last place %.6f m off", shader.hash, error);
    CHECK(moved > 1.0, "vs %s: the scene does not move (%.4f m)", shader.hash, moved);
    CHECK(stands <= STANDING_BAR, "vs %s: standing, last is %.7f m from now", shader.hash, stands);
    CHECK(other_values > 0 && other_bits == 0, "vs %s: %zu of %zu other values", shader.hash, other_bits, other_values);

    std::vector<std::pair<std::string, std::vector<uint8_t>>> planted;
    if (shader.stream) {
      for (uint32_t row = 0; row < 3; ++row) {
        planted.emplace_back("row " + std::to_string(row) + " this frame's", EditProgram(ours, [&](std::vector<uint32_t>* tokens, size_t) {
                               size_t changed = 0;
                               size_t temps_at = 0;
                               for (size_t at = dxbc::internal::FirstInstruction(*tokens, &temps_at); at < tokens->size(); at += dxbc::Length(*tokens, at)) {
                                 const size_t end = at + dxbc::Length(*tokens, at);
                                 dxbc::Operand operand;
                                 for (size_t next = dxbc::internal::FirstOperand(*tokens, at); next < end; next += operand.length) {
                                   operand = {};
                                   if (dxbc::ParseOperand(*tokens, next, end, &operand) == 0) return false;
                                   if (operand.type != dxbc::internal::OPERAND_INPUT || operand.index[0] != 15 + row) continue;  // v15 to v17: last frame's, v6 to v8 this one's
                                   (*tokens)[next + operand.length - 1] = 6 + row;
                                   ++changed;
                                 }
                               }
                               return changed != 0;
                             }));
      }
      const double without_wave = PlacesApart(game_now, shader.last, game_last, shader.now);
      std::printf("  PLANTED the game's own last place: %.5f m\n", without_wave);
      CHECK(without_wave > PLACE_BAR, "vs %s: PLANTED the game's own last place passes", shader.hash);
    } else {
      for (size_t load = 0; load < 4; ++load) {
        planted.emplace_back("load " + std::to_string(load) + " left out", EditProgram(ours, [&](std::vector<uint32_t>* tokens, size_t offsets_at) {
                               if (offsets_at == 0) return false;
                               const size_t at = offsets_at + 10 + (7 * load);
                               if ((*tokens)[at] != (dxbc::OP_LD_RAW | (7u << 24))) return false;
                               tokens->erase(tokens->begin() + static_cast<std::ptrdiff_t>(at), tokens->begin() + static_cast<std::ptrdiff_t>(at + 7));
                               return true;
                             }));
      }
      planted.emplace_back("this frame's pose", EditProgram(ours, [](std::vector<uint32_t>* tokens, size_t offsets_at) {
                             if (offsets_at == 0) return false;
                             (*tokens)[offsets_at + 9] = 96;
                             return true;
                           }));
    }
    if (shader.time) {
      planted.emplace_back("this frame's time", EditProgram(ours, [](std::vector<uint32_t>* tokens, size_t) {
                             size_t changed = 0;
                             size_t temps_at = 0;
                             for (size_t at = dxbc::internal::FirstInstruction(*tokens, &temps_at); at < tokens->size(); at += dxbc::Length(*tokens, at)) {
                               const size_t end = at + dxbc::Length(*tokens, at);
                               dxbc::Operand operand;
                               for (size_t next = dxbc::internal::FirstOperand(*tokens, at); next < end; next += operand.length) {
                                 operand = {};
                                 if (dxbc::ParseOperand(*tokens, next, end, &operand) == 0) return false;
                                 if (operand.type != 8 || operand.index[0] != 0 || operand.index[1] != 35) continue;
                                 // The copy's: every component read is .y (prev_time_in_sec).
                                 if ((((*tokens)[next] >> 4) & 3) != 1) continue;
                                 (*tokens)[next] &= ~(0xFFu << 4);
                                 ++changed;
                               }
                             }
                             return changed != 0;
                           }));
    }
    for (const auto& [name, code] : planted) {
      const double off = PlacesApart(StreamPlaces(code, game, shader, now), shader.last, game_last, shader.now);
      std::printf("  PLANTED %s: %.5f m\n", name.c_str(), off);
      CHECK(std::isfinite(off) && off > PLACE_BAR, "vs %s: PLANTED %s passes", shader.hash, name.c_str());
    }
    if (shader.stream) {
      // The capture flags' rows: in the vertex stream, without last frame's.
      const std::vector<uint8_t> flags = ReadFile(pack + "\\0x444F1190.vs_5_0.cso");
      CHECK(!flags.empty() && dxbc::AddPreviousPosition(flags, dxbc::PastPlacement::INSTANCE_STREAM).empty(), "vs 444F1190: a stream without last frame's rows is patched");
      continue;
    }
    // The record's pose at +100: not the record this patch knows.
    std::vector<uint8_t> elsewhere;
    {
      dxbc::Program program = dxbc::Read(game);
      size_t changed = 0;
      for (size_t at = 2; at < program.tokens.size(); at += dxbc::Length(program.tokens, at)) {
        if ((program.tokens[at] & 0x7FF) != dxbc::OP_IADD) continue;
        for (size_t token = at + 1; token < at + dxbc::Length(program.tokens, at); ++token) {
          if (program.tokens[token] != 96) continue;
          program.tokens[token] = 100;
          ++changed;
        }
      }
      if (changed == 1) elsewhere = dxbc::Write(game, program);
    }
    CHECK(!elsewhere.empty() && dxbc::AddPreviousPosition(elsewhere, dxbc::PastPlacement::INSTANCE_RECORD).empty(), "vs %s: a record with its pose elsewhere is patched", shader.hash);
  }

  // Every pixel shader the add-on patches, by its own list.
  {
    const std::vector<uint8_t> header = ReadFile(repo + "\\src\\games\\twwarhammer3\\object_motion.hpp");
    const std::string text(header.begin(), header.end());
    const size_t list = text.find("GAP_PS = {");
    CHECK(list != std::string::npos, "object_motion.hpp has no GAP_PS");
    if (list == std::string::npos) return;
    const std::string hashes = text.substr(list, text.find("};", list) - list);
    const std::regex hash_pattern("0x([0-9A-F]{8})");
    size_t listed = 0;
    size_t taken = 0;
    for (std::sregex_iterator hash(hashes.begin(), hashes.end(), hash_pattern); hash != std::sregex_iterator(); ++hash) {
      const std::string name = (*hash)[1].str();
      const bool banner = name == "1405BFB4" || name == "2E4FECBA" || name == "BFCCBB2A";
      const std::vector<uint8_t> code = dxbc::AddVelocityTarget(ReadFile(pack + "\\0x" + name + ".ps_5_0.cso"), (banner ? dxbc::LAST_PLACE_REGISTER : 1u), (banner ? 1u : 2u));
      ComPtr<ID3D11PixelShader> shader;
      const bool good = !code.empty() && SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, &shader));
      CHECK(good, "ps %s of GAP_PS is not patched", name.c_str());
      ++listed;
      taken += (good ? 1 : 0);
    }
    std::printf("GAP_PS: %zu of %zu patched and taken by the runtime\n", taken, listed);
    CHECK(listed == 94, "GAP_PS has %zu", listed);
  }

  // C: one triangle over the whole screen, 10 m away, a banner nearly at rest in its pose.
  PlaceScene scene = {.records = std::vector<uint8_t>(size_t{PLACE_INSTANCES} * RECORD_BYTES), .camera = PlaceCamera(12.7f, 11.9f, 0.01, 0.004), .poses = poses(0.01f, 0.05f),
                      .positions = {{-30.f, -20.f, 0.f, 1.f}, {30.f, -20.f, 0.f, 1.f}, {0.f, 40.f, 0.f, 1.f}}};
  PutRows(&scene.records, 0, 0, 0.02f, {0.f, 0.f, 10.f});
  PutRows(&scene.records, 0, 48, 0.f, {0.12f, -0.03f, 10.1f});
  put_number(&scene.records, 0, 96, 30.f);
  put_number(&scene.records, 0, 180, 60.f);
  put_number(&scene.records, 0, 116, 1.f);  // opaque: the fading shader throws away what is below its dither map
  constexpr PlaceShader MARKED_WEAPON = {.hash = "8EE34EC5", .what = "a marked weapon", .last = "TEXCOORD0", .now = "TEXCOORD1", .time = false, .material_slot = 0, .material_stride = 0, .stream = true};
  struct DrawnFamily {
    const char* what;
    const PlaceShader& shader;
    std::vector<const char*> pixel_shaders;
    uint32_t last_register;
    uint32_t now_register;
    const char* probe_inputs;  // the vertex shader's outputs
    bool computed_flag = false;
  };
  constexpr size_t PIXELS = size_t{PASS_WIDTH} * PASS_HEIGHT;
  const std::array families = {
      // The game's gbuffer, gbuffer_highlight and gbuffer_alpha_dither.
      DrawnFamily{"banner", PLACE_SHADERS[0], {"1405BFB4", "2E4FECBA", "BFCCBB2A"}, dxbc::LAST_PLACE_REGISTER, 1,
                  "float4 now : TEXCOORD0; float4 t1 : TEXCOORD1; float4 t2 : TEXCOORD2; float4 t3 : TEXCOORD3; float2 t4 : TEXCOORD4; float4 t5 : TEXCOORD5;"
                  "float4 c0 : COLOR0; float4 c1 : COLOR1; float4 c2 : COLOR2; float4 c3 : COLOR3; nointerpolation uint number : POSITION1; float3 last : TEXCOORD6;"},
      DrawnFamily{"chalice", PLACE_SHADERS[4], {"C8E424B4", "F367EAB1"}, 1, 2, "float3 last : TEXCOORD0; float4 now : TEXCOORD1;"},
      // Its vertex shader stays the game's.
      DrawnFamily{"marked weapon", MARKED_WEAPON, {"7612C28E", "A9F842D5", "AE052520", "C8C4A924", "CCB437C0", "FD3D7A89"}, 1, 2, "float3 last : TEXCOORD0; float4 now : TEXCOORD1;", true},
  };
  // Both places through the camera buffer's rows, the jitter out: this frame's less last frame's, in clip units; and last frame's w.
  struct ClosedForm {
    std::array<double, 2> motion = {};
    double last_w = 0.0;
  };
  const auto closed_form = [](const PlaceScene& seen, const Drawn& places, size_t pixel) {
    ClosedForm form;
    for (const auto& [target, row, sign, jitter] : {std::tuple{0, 10, 1.0, (64 * 4) + 1}, std::tuple{1, 14, -1.0, 65 * 4}}) {
      const auto dot = [&](int at) {
        double sum = seen.camera[static_cast<size_t>((at * 4) + 3)];
        for (size_t part = 0; part < 3; ++part) sum += double(seen.camera[(static_cast<size_t>(at) * 4) + part]) * AsFloat(places.targets[static_cast<size_t>(target)][(pixel * 4) + part]);
        return sum;
      };
      form.last_w = dot(row + 3);
      for (size_t axis = 0; axis < 2; ++axis) form.motion[axis] += sign * ((dot(row + static_cast<int>(axis)) / form.last_w) - seen.camera[static_cast<size_t>(jitter) + axis]);
    }
    return form;
  };
  // The larger error of an axis, in pixels.
  const auto pixels_off = [](const std::vector<uint32_t>& motion, size_t pixel, const std::array<double, 2>& expected) {
    double error = 0.0;
    for (size_t axis = 0; axis < 2; ++axis) {
      const double apart = std::fabs(AsFloat(motion[(pixel * 2) + axis]) - expected[axis]) * (axis == 0 ? PASS_WIDTH : PASS_HEIGHT) / 2.0;
      error = (std::isfinite(apart) ? std::max(error, apart) : std::numeric_limits<double>::infinity());
    }
    return error;
  };
  PlaceScene turned = scene;
  turned.camera = PlaceCamera(12.7f, 11.9f, 1.3, 0.0);
  for (const DrawnFamily& family : families) {
    const PlaceShader& shader = family.shader;
    const std::vector<uint8_t> game_vs = ReadFile(pack + "\\0x" + shader.hash + ".vs_5_0.cso");
    std::vector<uint8_t> our_vs = game_vs;
    if (!family.computed_flag) our_vs = dxbc::AddPreviousPosition(game_vs, (shader.stream ? dxbc::PastPlacement::INSTANCE_STREAM : dxbc::PastPlacement::INSTANCE_RECORD));
    const std::string probe_source = std::string("struct I { float4 position : SV_Position; ") + family.probe_inputs
                                     + " }; struct O { float4 now : SV_Target0; float4 last : SV_Target1; };"
                                       "O main(I i) { O o; o.now = float4(i.now.xyz, 1); o.last = float4(i.last, 1); return o; }";
    ComPtr<ID3DBlob> probe_blob;
    D3DCompile(probe_source.data(), probe_source.size(), nullptr, nullptr, nullptr, "main", "ps_5_0", 0, 0, &probe_blob, nullptr);
    CHECK(probe_blob != nullptr, "%s: the probe does not compile", family.what);
    if (probe_blob == nullptr) continue;
    const auto* probe_bytes = static_cast<const uint8_t*>(probe_blob->GetBufferPointer());
    const std::vector<uint8_t> probe(probe_bytes, probe_bytes + probe_blob->GetBufferSize());
    dxbc::SignatureElement element;
    CHECK(dxbc::FindSignatureElement(probe, dxbc::Read(probe), "ISGN",
                                     [&](const dxbc::SignatureElement& candidate, uint32_t reg) {
                                       return candidate.name == "TEXCOORD" && candidate.index == (shader.stream ? 0u : dxbc::LAST_PLACE_TEXCOORD) && reg == family.last_register;
                                     },
                                     &element),
          "%s: the probe reads last frame's place from another register", family.what);
    const auto places = DrawPlaces(our_vs, game_vs, probe, shader, scene);
    CHECK(places, "%s: the vertex shader is refused", family.what);
    if (!places) continue;
    {
      const std::vector<uint8_t> our_ps = dxbc::AddVelocityTarget(ReadFile(pack + "\\0x" + family.pixel_shaders[0] + ".ps_5_0.cso"), family.last_register, family.now_register);
      // lt r2.z, l(0), r0.z with the lowest number for the 0: every w passes.
      const std::vector<uint8_t> untested = EditProgram(our_ps, [](std::vector<uint32_t>* tokens, size_t) {
        size_t temps_at = 0;
        const size_t first = dxbc::internal::FirstInstruction(*tokens, &temps_at);
        const uint32_t temps = (*tokens)[temps_at];
        size_t changed = 0;
        for (size_t at = first; at < tokens->size(); at += dxbc::Length(*tokens, at)) {
          if ((*tokens)[at] != (dxbc::OP_LT | (7u << 24)) || (*tokens)[at + 2] != temps - 1 || (*tokens)[at + 3] != dxbc::IMMEDIATE_SCALAR || (*tokens)[at + 4] != 0u) continue;
          (*tokens)[at + 4] = 0xFF7FFFFFu;
          ++changed;
        }
        return changed == 1;
      });
      const auto turned_drawn = DrawPlaces(our_vs, game_vs, our_ps, shader, turned);
      const auto untested_drawn = DrawPlaces(our_vs, game_vs, untested, shader, turned);
      CHECK(turned_drawn && untested_drawn, "%s behind last frame's camera: refused", family.what);
      if (!turned_drawn || !untested_drawn) continue;
      constexpr double BAND = 0.05;       // m of last frame's w around 0, not judged
      constexpr double SEEN_BAR = 1e-3;   // of the motion's length
      size_t behind = 0;
      size_t behind_zero = 0;
      size_t untested_zero = 0;
      size_t seen = 0;
      size_t seen_right = 0;
      for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
        const ClosedForm form = closed_form(turned, *places, pixel);
        const auto zero = [&](const Drawn& drawn) { return drawn.targets[3][pixel * 2] == 0u && drawn.targets[3][(pixel * 2) + 1] == 0u; };
        if (form.last_w < -BAND) {
          ++behind;
          behind_zero += (zero(*turned_drawn) ? 1 : 0);
          untested_zero += (zero(*untested_drawn) ? 1 : 0);
        } else if (form.last_w > BAND) {
          ++seen;
          const double length = std::hypot(form.motion[0] * PASS_WIDTH / 2.0, form.motion[1] * PASS_HEIGHT / 2.0);
          seen_right += (pixels_off(turned_drawn->targets[3], pixel, form.motion) <= std::max(MOTION_BAR, SEEN_BAR * length) ? 1 : 0);
        }
      }
      std::printf("%s, ps %s, behind last frame's camera: %zu pixels, %zu of them exactly 0; before it: %zu pixels, %zu right\n", family.what, family.pixel_shaders[0], behind,
                  behind_zero, seen, seen_right);
      std::printf("  PLANTED the test on w left out: %zu of the pixels behind are 0\n", untested_zero);
      CHECK(behind > PIXELS / 5 && seen > PIXELS / 5, "%s: %zu pixels behind, %zu before last frame's camera", family.what, behind, seen);
      CHECK(behind_zero == behind, "%s: %zu of %zu pixels behind last frame's camera have a motion", family.what, behind - behind_zero, behind);
      CHECK(seen_right == seen, "%s: %zu of %zu pixels before last frame's camera are off", family.what, seen - seen_right, seen);
      CHECK(untested_zero < behind / 100, "%s: PLANTED the test on w left out passes on %zu pixels", family.what, untested_zero);
    }
    for (const char* hash : family.pixel_shaders) {
      const bool marked = std::string_view(hash) == "2E4FECBA";
      const std::vector<uint8_t> game_ps = ReadFile(pack + "\\0x" + hash + ".ps_5_0.cso");
      // Of a planted fault's draw the motion alone is kept.
      const auto draw_planted = [&](const std::vector<uint8_t>& ps) {
        auto drawn = DrawPlaces(our_vs, game_vs, ps, shader, scene);
        if (drawn) {
          for (const size_t target : {0u, 1u, 2u, 5u, 6u}) drawn->targets[target] = {};
        }
        return drawn;
      };
      const auto swapped_drawn = draw_planted(dxbc::AddVelocityTarget(game_ps, family.now_register, family.last_register));
      const auto normal_drawn = (marked ? draw_planted(dxbc::AddVelocityTarget(game_ps)) : std::nullopt);
      const auto game_drawn = DrawPlaces(game_vs, game_vs, game_ps, shader, scene);
      const std::vector<uint8_t> our_ps = dxbc::AddVelocityTarget(game_ps, family.last_register, family.now_register);
      const auto ours_drawn = DrawPlaces(our_vs, game_vs, our_ps, shader, scene);
      std::vector<uint32_t> without_bit;  // the flag bytes with bit 4 left out: rt2's w
      if (family.computed_flag) {
        const std::vector<uint8_t> planted = EditProgram(our_ps, [](std::vector<uint32_t>* tokens, size_t) {
          size_t changed = 0;
          size_t temps_at = 0;
          for (size_t at = dxbc::internal::FirstInstruction(*tokens, &temps_at); at < tokens->size(); at += dxbc::Length(*tokens, at)) {
            if ((*tokens)[at] != (dxbc::OP_OR | (7u << 24)) || (*tokens)[at + 5] != dxbc::IMMEDIATE_SCALAR || (*tokens)[at + 6] != 4u) continue;
            (*tokens)[at + 6] = 0u;
            ++changed;
          }
          return changed == 1;
        });
        const auto planted_drawn = DrawPlaces(our_vs, game_vs, planted, shader, scene);
        CHECK(planted_drawn, "ps %s: PLANTED bit 4 left out is refused", hash);
        if (planted_drawn) without_bit = planted_drawn->targets[2];
      }
      const bool drawn = game_drawn && ours_drawn && swapped_drawn && (normal_drawn || !marked);
      CHECK(drawn, "ps %s: the pair is refused (%d %d %d %d)", hash, game_drawn.has_value(), ours_drawn.has_value(), swapped_drawn.has_value(), normal_drawn.has_value());
      if (!drawn) continue;
      size_t covered = 0;
      size_t flags_wrong = 0;
      size_t others_wrong = 0;
      size_t swapped_right = 0;
      size_t normal_right = 0;
      size_t bitless_right = 0;
      std::set<long> game_flags;
      double worst = 0.0;
      double largest = 0.0;
      for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
        if (AsFloat(places->targets[0][(pixel * 4) + 3]) != 1.f) continue;  // not covered
        ++covered;
        const std::array<double, 2> expected = closed_form(scene, *places, pixel).motion;
        const auto off = [&](const std::vector<uint32_t>& motion) { return pixels_off(motion, pixel, expected); };
        worst = std::max(worst, off(ours_drawn->targets[3]));
        largest = std::max({largest, std::fabs(expected[0]) * PASS_WIDTH / 2.0, std::fabs(expected[1]) * PASS_HEIGHT / 2.0});
        swapped_right += (off(swapped_drawn->targets[3]) <= MOTION_BAR ? 1 : 0);
        if (marked) normal_right += (off(normal_drawn->targets[3]) <= MOTION_BAR ? 1 : 0);
        // The game's fill (ps D409F9B5) reads the byte: 4 "wrote its motion", 16 "no motion".
        const long game_flag = std::lround(AsFloat(game_drawn->targets[2][(pixel * 4) + 3]) * 255.f);
        game_flags.insert(game_flag);
        const auto flag_right = [&](const std::vector<uint32_t>& target) {
          return std::fabs((AsFloat(target[(pixel * 4) + 3]) * 255.f) - static_cast<float>((game_flag | 4) & ~16)) < 1e-3f && (game_flag & 4) == 0;
        };
        flags_wrong += (flag_right(ours_drawn->targets[2]) ? 0 : 1);
        if (!without_bit.empty()) bitless_right += (flag_right(without_bit) ? 1 : 0);
        bool same = ours_drawn->targets[5][pixel] == game_drawn->targets[5][pixel] && ours_drawn->targets[6][pixel] == game_drawn->targets[6][pixel];
        for (const size_t target : {0u, 1u, 2u}) {
          for (size_t part = 0; part < (target == 2 ? 3u : 4u); ++part) same = same && ours_drawn->targets[target][(pixel * 4) + part] == game_drawn->targets[target][(pixel * 4) + part];
        }
        others_wrong += (same ? 0 : 1);
      }
      std::string flags_text;
      for (const long flag : game_flags) flags_text += std::format(" {}", flag);
      std::printf("%s drawn, ps %s: %zu of %zu pixels, motion up to %.1f px, rt3 at most %.6f px from the closed form, %zu flags wrong (the game's:%s), %zu pixels with another target not the game's bits; "
                  "PLANTED last and now swapped: %zu pixels right\n",
                  family.what, hash, covered, PIXELS, largest, worst, flags_wrong, flags_text.c_str(), others_wrong, swapped_right);
      CHECK(covered == PIXELS, "ps %s: %zu pixels covered", hash, covered);
      CHECK(worst <= MOTION_BAR, "ps %s: rt3 is %.6f px off", hash, worst);
      CHECK(largest > 10.0, "ps %s: moves %.3f px only", hash, largest);
      CHECK(flags_wrong == 0, "ps %s: %zu flags", hash, flags_wrong);
      CHECK(others_wrong == 0, "ps %s: %zu pixels' other targets", hash, others_wrong);
      CHECK(swapped_right < PIXELS / 100, "ps %s: PLANTED last and now swapped passes on %zu pixels", hash, swapped_right);
      if (!without_bit.empty()) {
        std::printf("  PLANTED bit 4 left out: %zu pixels right\n", bitless_right);
        CHECK(bitless_right == 0, "ps %s: PLANTED bit 4 left out passes on %zu pixels", hash, bitless_right);
      }
      if (marked) {
        std::printf("  PLANTED the registers of the other families: %zu pixels right\n", normal_right);
        CHECK(normal_right < PIXELS / 100, "ps %s: PLANTED the registers of the other families passes on %zu pixels", hash, normal_right);
      }
    }
  }
}

// A vertex shader of our own that feeds `pixel_shader`: every register whole, `value` its expression of the corner `p`, then the pixel shader's
// own input signature as its outputs. Empty: it does not compile.
static std::vector<uint8_t> FeedingVertexShader(const std::vector<uint8_t>& pixel_shader, const std::function<std::string(uint32_t reg)>& value) {
  namespace dxbc = twattila::dxbc;
  const dxbc::Program pixel_program = dxbc::Read(pixel_shader);
  std::vector<dxbc::internal::Element> pixel_inputs;
  dxbc::internal::ReadElements(pixel_shader, pixel_program, dxbc::internal::FindChunk(pixel_shader, pixel_program, "ISGN"), &pixel_inputs);
  std::erase_if(pixel_inputs, [](const auto& input) { return input.system_value > D3D_NAME_POSITION; });  // the runtime's own (the face)
  uint32_t registers = 0;
  for (const auto& input : pixel_inputs) registers = std::max(registers, input.reg + 1);
  std::string outputs = "struct O { float4 r0 : SV_Position;";
  std::string body = "O main(float4 p : POSITION) { O o; o.r0 = p;";
  for (uint32_t reg = 1; reg < registers; ++reg) {
    outputs += std::format(" float4 r{0} : A{0};", reg);
    body += std::format(" o.r{} = {};", reg, value(reg));
  }
  for (const auto& input : pixel_inputs) {
    if (input.component_type != 1) continue;  // whole numbers
    for (size_t part = 0; part < 4; ++part) {
      if (((input.mask >> part) & 1) != 0) body += std::format(" o.r{}.{} = asfloat(1u);", input.reg, "xyzw"[part]);
    }
  }
  const std::string source = outputs + " }; " + body + " return o; }";
  ComPtr<ID3DBlob> blob;
  D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", "vs_5_0", 0, 0, &blob, nullptr);
  if (blob == nullptr) return {};
  const std::span<const uint8_t> compiled(static_cast<const uint8_t*>(blob->GetBufferPointer()), blob->GetBufferSize());
  const dxbc::Program vertex_program = dxbc::Read(compiled);
  const size_t input_chunk = dxbc::internal::FindChunk(compiled, vertex_program, "ISGN");
  const size_t output_chunk = dxbc::internal::FindChunk(compiled, vertex_program, "OSGN");
  std::vector<dxbc::internal::Element> vertex_inputs;
  std::vector<dxbc::internal::Element> own_outputs;
  dxbc::internal::ReadElements(compiled, vertex_program, input_chunk, &vertex_inputs);
  dxbc::internal::ReadElements(compiled, vertex_program, output_chunk, &own_outputs);
  std::vector<dxbc::internal::Element> vertex_outputs;
  for (const auto& own : own_outputs) {
    const size_t before = vertex_outputs.size();
    for (auto input : pixel_inputs) {
      if (input.reg != own.reg) continue;
      input.rw_mask = static_cast<uint8_t>(0xF & ~input.mask);
      vertex_outputs.push_back(input);
    }
    if (vertex_outputs.size() == before) vertex_outputs.push_back(own);
  }
  return dxbc::internal::ReplaceChunks(compiled, vertex_program, input_chunk, output_chunk, vertex_inputs, vertex_outputs);
}

// 14 E.
static void TestGameMotion(const std::string& pack) {
  namespace dxbc = twattila::dxbc;
  constexpr double MOTION_BAR = 5e-3;  // px of 3840 x 2160, or
  constexpr double SEEN_BAR = 1e-3;    // of the motion's length, the larger
  constexpr double BAND = 0.05;        // m of last frame's w around 0, not judged
  constexpr size_t PIXELS = size_t{PASS_WIDTH} * PASS_HEIGHT;
  constexpr uint32_t FILL = 0xD409F9B5;
  constexpr uint32_t NOTHING_DRAWN = std::bit_cast<uint32_t>(77.f);  // DrawPlaces' clear
  const auto shader_path = [&](uint32_t hash) { return std::format("{}\\0x{:08X}.ps_5_0.cso", pack, hash); };

  std::array<char, MAX_PATH> folder = {};
  GetEnvironmentVariableA("WH3_SHADERS_PATCHED", folder.data(), static_cast<DWORD>(folder.size()));
  std::vector<uint32_t> hashes(twwarhammer3::VELOCITY_PIXEL_SHADERS.begin(), twwarhammer3::VELOCITY_PIXEL_SHADERS.end());
  hashes.push_back(FILL);
  size_t taken = 0;
  for (const uint32_t hash : hashes) {
    const std::vector<uint8_t> code = dxbc::AddLastCameraTest(ReadFile(shader_path(hash)));
    ComPtr<ID3D11PixelShader> shader;
    const bool good = !code.empty() && SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, &shader));
    CHECK(good, "ps %08X: no test on last frame's w", hash);
    taken += (good ? 1 : 0);
    if (good && folder[0] != 0) {
      std::ofstream file(std::format("{}\\{:08X}.cso", folder.data(), hash), std::ios::binary);
      file.write(reinterpret_cast<const char*>(code.data()), static_cast<std::streamsize>(code.size()));
    }
  }
  std::printf("the game's own motion: %zu of %zu patched and taken by the runtime\n", taken, hashes.size());
  CHECK(hashes.size() == 328, "%zu shaders", hashes.size());
  CHECK(dxbc::AddLastCameraTest(ReadFile(shader_path(0x1405BFB4))).empty(), "a shader without a velocity is patched");
  CHECK(dxbc::AddLastCameraTest(dxbc::AddLastCameraTest(ReadFile(shader_path(FILL)))).empty(), "a patched shader is patched again");

  // This frame's surface 10 m away over the whole screen, last frame's beside it, under a camera turned away.
  const double half_height = std::tan(PLACE_FOV / 2.0);
  const double half_width = half_height * PASS_WIDTH / PASS_HEIGHT;
  constexpr std::array<double, 3> STEP = {0.12, -0.03, 0.1};
  PlaceScene scene = {.records = std::vector<uint8_t>(size_t{PLACE_INSTANCES} * RECORD_BYTES), .camera = PlaceCamera(12.7f, 11.9f, 1.3, 0.0),
                      .positions = {{-1.f, -1.f, 0.f, 1.f}, {3.f, -1.f, 0.f, 1.f}, {-1.f, 3.f, 0.f, 1.f}}};
  scene.camera[(36 * 4) + 3] = static_cast<float>(PASS_WIDTH) / PASS_HEIGHT;  // the fill's view rays
  constexpr PlaceShader OWN = {.hash = "", .what = "", .last = "", .now = "", .time = false, .material_slot = 0, .material_stride = 0};
  // The fill's: x the depth, 2 to 60 m away, w the flag byte: 16 (no motion), 4 (wrote its own), 3.
  std::vector<float> surfaces(PIXELS * 4);
  std::mt19937 random(3051);
  std::uniform_real_distribution<double> distance(2.0, 60.0);
  constexpr std::array<uint32_t, 3> FLAGS = {16, 4, 3};
  const auto flag = [&](size_t pixel) { return FLAGS[std::min<size_t>(pixel % 16, 2)]; };
  for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
    surfaces[pixel * 4] = static_cast<float>((13000.0 / 12999.0) - (13000.0 / 12999.0 / distance(random)));
    surfaces[(pixel * 4) + 3] = static_cast<float>(flag(pixel)) / 255.f;
  }

  struct Drawing {
    uint32_t hash;
    uint32_t last_register;
    uint32_t now_register;
  };
  constexpr std::array DRAWINGS = {
      Drawing{0x01BEA058, 1, 2}, Drawing{0x761079CC, 1, 2}, Drawing{0x34CE59DA, 1, 2}, Drawing{0x2505375E, 3, 2},  // w in .z
      Drawing{0xD82F61F1, 1, 2}, Drawing{0xD7E5BD22, 1, 2}, Drawing{0xBF167C67, 1, 2},                            // w in .w
      Drawing{FILL, 0, 0},
  };
  for (const Drawing& drawing : DRAWINGS) {
    const bool fill = drawing.hash == FILL;
    const std::vector<uint8_t> game = ReadFile(shader_path(drawing.hash));
    const std::vector<uint8_t> ours = dxbc::AddLastCameraTest(game);
    CHECK(!ours.empty(), "ps %08X: not patched", drawing.hash);
    if (ours.empty()) continue;

    const std::vector<uint8_t> vertex = FeedingVertexShader(game, [&](uint32_t reg) -> std::string {
      if (reg == drawing.now_register) return std::format("float4(p.x * {}, p.y * {}, 10, 1)", 10.0 * half_width, 10.0 * half_height);
      if (reg == drawing.last_register) {
        return std::format("float4((p.x * {}) + {}, (p.y * {}) + {}, {}, 1)", 10.0 * half_width, STEP[0], 10.0 * half_height, STEP[1], 10.0 + STEP[2]);
      }
      return "0.5 + 0.1 * float4(p.x, p.y, p.x - p.y, 1)";
    });
    CHECK(!vertex.empty(), "ps %08X: its vertex shader does not compile", drawing.hash);
    if (vertex.empty()) continue;
    if (fill) {
      const auto surface_view = PassTexture(surfaces);
      scene.pixel_views = {surface_view, surface_view};
      scene.first_scale = static_cast<float>(half_height);
    }

    // lt r.z, l(0), w: the lowest number for the 0 (every w passes), or w's component y (not w in either form).
    const auto edited = [&](const auto& edit) {
      return EditProgram(ours, [&](std::vector<uint32_t>* tokens, size_t) {
        size_t temps_at = 0;
        const size_t first = dxbc::internal::FirstInstruction(*tokens, &temps_at);
        size_t changed = 0;
        for (size_t at = first; at < tokens->size(); at += dxbc::Length(*tokens, at)) {
          if ((*tokens)[at] != (dxbc::OP_LT | (7u << 24)) || (*tokens)[at + 2] != (*tokens)[temps_at] - 1) continue;
          edit(&(*tokens)[at]);
          ++changed;
        }
        return changed == 1;
      });
    };
    const auto game_drawn = DrawPlaces(vertex, vertex, game, OWN, scene);
    const auto ours_drawn = DrawPlaces(vertex, vertex, ours, OWN, scene);
    // Of a planted fault's draw the motion alone is kept.
    const size_t target = (fill ? 0 : 3);
    const auto draw_planted = [&](const std::vector<uint8_t>& ps) {
      auto planted = DrawPlaces(vertex, vertex, ps, OWN, scene);
      if (planted) {
        for (size_t other = 0; other < planted->targets.size(); ++other) {
          if (other != target) planted->targets[other] = {};
        }
      }
      return planted;
    };
    const auto untested_drawn = draw_planted(edited([](uint32_t* test) { test[4] = 0xFF7FFFFFu; }));
    const auto elsewhere_drawn = draw_planted(edited([](uint32_t* test) { test[5] = (test[5] & ~(0xFFu << 4)) | (0x55u << 4); }));
    const bool drawn = game_drawn && ours_drawn && untested_drawn && elsewhere_drawn;
    CHECK(drawn, "ps %08X: refused (%d %d %d %d)", drawing.hash, game_drawn.has_value(), ours_drawn.has_value(), untested_drawn.has_value(), elsewhere_drawn.has_value());
    if (!drawn) continue;

    const size_t words = (fill ? 4 : 2);
    size_t behind = 0;
    size_t behind_zero = 0;
    size_t game_moves = 0;
    size_t untested_zero = 0;
    size_t seen = 0;
    size_t seen_right = 0;
    size_t seen_bits = 0;
    size_t elsewhere_wrong = 0;
    size_t flags_wrong = 0;
    size_t others_wrong = 0;
    double from_game = 0.0;  // px, where the closed form is right
    const std::array<float, 66 * 4>& camera = scene.camera;
    for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
      if (!fill) {
        bool same = ours_drawn->targets[5][pixel] == game_drawn->targets[5][pixel] && ours_drawn->targets[6][pixel] == game_drawn->targets[6][pixel];
        for (const size_t other : {0u, 1u, 2u}) {
          for (size_t part = 0; part < 4; ++part) same = same && ours_drawn->targets[other][(pixel * 4) + part] == game_drawn->targets[other][(pixel * 4) + part];
        }
        others_wrong += (same ? 0 : 1);
      }
      const uint32_t* motion = &ours_drawn->targets[target][pixel * words];
      const uint32_t* game_motion = &game_drawn->targets[target][pixel * words];
      if (fill && flag(pixel) != 3) {
        const uint32_t expected = (flag(pixel) == 4 ? NOTHING_DRAWN : 0u);
        flags_wrong += (motion[0] == expected && motion[1] == expected && game_motion[0] == expected && game_motion[1] == expected ? 0 : 1);
        continue;
      }
      const double x = (2.0 * (static_cast<double>(pixel % PASS_WIDTH) + 0.5) / PASS_WIDTH) - 1.0;
      const double y = 1.0 - (2.0 * (static_cast<double>(pixel / PASS_WIDTH) + 0.5) / PASS_HEIGHT);
      const double z = (fill ? 13000.0 / (13000.0 - (12999.0 * surfaces[pixel * 4])) : 10.0);
      std::array<double, 3> last = {x * z * half_width, y * z * half_height, z};
      if (!fill) {
        for (size_t axis = 0; axis < 3; ++axis) last[axis] += STEP[axis];
      }
      const auto row = [&](size_t at) { return (camera[at * 4] * last[0]) + (camera[(at * 4) + 1] * last[1]) + (camera[(at * 4) + 2] * last[2]) + camera[(at * 4) + 3]; };
      const double w = row(17);
      const auto zero = [&](const std::optional<Drawn>& drawn_by) { return drawn_by->targets[target][pixel * words] == 0u && drawn_by->targets[target][(pixel * words) + 1] == 0u; };
      if (w < -BAND) {
        ++behind;
        behind_zero += (zero(ours_drawn) ? 1 : 0);
        game_moves += (zero(game_drawn) ? 0 : 1);
        untested_zero += (zero(untested_drawn) ? 1 : 0);
        elsewhere_wrong += (zero(elsewhere_drawn) ? 0 : 1);
      } else if (w > BAND) {
        ++seen;
        // The fill's pixel is this frame's place with its jitter in it, which the game leaves there.
        const std::array<double, 2> expected = {x - (fill ? 0.0 : camera[(64 * 4) + 1]) - (row(14) / w) + camera[65 * 4],
                                                y - (fill ? 0.0 : camera[(64 * 4) + 2]) - (row(15) / w) + camera[(65 * 4) + 1]};
        const double length = std::hypot(expected[0] * PASS_WIDTH / 2.0, expected[1] * PASS_HEIGHT / 2.0);
        const auto right = [&](const uint32_t* drawn_motion) {
          return std::fabs(AsFloat(drawn_motion[0]) - expected[0]) * PASS_WIDTH / 2.0 <= std::max(MOTION_BAR, SEEN_BAR * length)
                 && std::fabs(AsFloat(drawn_motion[1]) - expected[1]) * PASS_HEIGHT / 2.0 <= std::max(MOTION_BAR, SEEN_BAR * length);
        };
        seen_right += (right(motion) && right(game_motion) ? 1 : 0);
        seen_bits += (motion[0] == game_motion[0] && motion[1] == game_motion[1] ? 1 : 0);
        elsewhere_wrong += (right(&elsewhere_drawn->targets[target][pixel * words]) ? 0 : 1);
        if (length < 1000.0) from_game = std::max(from_game, std::fabs(double(AsFloat(motion[0])) - AsFloat(game_motion[0])) * PASS_WIDTH / 2.0);
      }
    }
    std::printf("game's motion, ps %08X: behind last frame's camera %zu pixels, %zu of them exactly 0 (the game's own moves on %zu); before it %zu pixels, %zu right, %zu the game's bits "
                "(at most %.6f px from it), %zu flags wrong, %zu pixels with another target not the game's bits\n",
                drawing.hash, behind, behind_zero, game_moves, seen, seen_right, seen_bits, from_game, flags_wrong, others_wrong);
    std::printf("  PLANTED the test on w left out: %zu of the pixels behind are 0\n", untested_zero);
    std::printf("  PLANTED another component tested: %zu pixels wrong\n", elsewhere_wrong);
    CHECK(behind > PIXELS / 5 && seen > PIXELS / 5, "ps %08X: %zu pixels behind, %zu before last frame's camera", drawing.hash, behind, seen);
    CHECK(behind_zero == behind, "ps %08X: %zu of %zu pixels behind last frame's camera have a motion", drawing.hash, behind - behind_zero, behind);
    CHECK(seen_right == seen, "ps %08X: %zu of %zu pixels before last frame's camera are off", drawing.hash, seen - seen_right, seen);
    CHECK(flags_wrong == 0, "ps %08X: %zu flags", drawing.hash, flags_wrong);
    CHECK(others_wrong == 0, "ps %08X: %zu pixels' other targets", drawing.hash, others_wrong);
    CHECK(game_moves == behind && untested_zero < behind / 100, "ps %08X: PLANTED the test on w left out passes on %zu pixels", drawing.hash, untested_zero);
    CHECK(elsewhere_wrong > PIXELS / 100, "ps %08X: PLANTED another component tested: %zu pixels wrong only", drawing.hash, elsewhere_wrong);
  }
}

// 15. The game's device and another one of its process (the lost one after a GPU reset, an overlay's), each with the game's motion fill.
static void TestDeviceEnd(const std::string& pack) {
  namespace motion = twwarhammer3::object_motion;
  namespace action = renodx::utils::command_action;
  const std::vector<uint8_t> code = ReadFile(std::format("{}\\0x{:08X}.ps_5_0.cso", pack, motion::MOTION_FILL_PS));
  const reshade::api::shader_desc desc = {.code = code.data(), .code_size = code.size()};
  const reshade::api::pipeline_subobject subobject = {.type = reshade::api::pipeline_subobject_type::pixel_shader, .count = 1, .data = const_cast<reshade::api::shader_desc*>(&desc)};
  motion::active = [] { return true; };

  struct Game {
    mock::Device owner;
    mock::CommandList commands;
    ComPtr<ID3D11PixelShader> fill;
  };
  std::array<Game, 2> games;
  games[0].owner.native = device;
  games[0].commands.native = context;
  const HRESULT made = D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &games[1].owner.native, nullptr, &games[1].commands.native);
  CHECK(SUCCEEDED(made), "no second device");
  if (FAILED(made)) return;
  for (Game& game : games) {
    game.commands.owner = &game.owner;
    CHECK(SUCCEEDED(game.owner.native->CreatePixelShader(code.data(), code.size(), nullptr, &game.fill)), "the game's fill");
    renodx::utils::pipeline::PipelineInfo info = {.pipeline = {reinterpret_cast<uint64_t>(game.fill.Get())}, .device = &game.owner};
    info.shader_details.push_back({.subobject_index = 0, .shader_hash = motion::MOTION_FILL_PS, .stage = reshade::api::pipeline_stage::pixel_shader});
    motion::OnInitPipeline(&info, 1, &subobject);
  }
  // Does the fill's draw get ours? The game's is back after it.
  const auto ours_draws = [](Game* game) {
    ID3D11DeviceContext* native = game->commands.native.Get();
    native->PSSetShader(game->fill.Get(), nullptr, 0);
    action::CommandContext<action::DrawArguments> command = {.cmd_list = &game->commands};
    const auto result = motion::OnEditedShader(command);
    ComPtr<ID3D11PixelShader> drawing;
    native->PSGetShader(&drawing, nullptr, nullptr);
    if (result.finalize_callback != nullptr) result.finalize_callback(command, nullptr);
    ComPtr<ID3D11PixelShader> after;
    native->PSGetShader(&after, nullptr, nullptr);
    CHECK(after == game->fill, "the game's fill is not back after its draw");
    return drawing != game->fill;
  };
  const std::array<bool, 2> made_for = {ours_draws(&games[0]), ours_draws(&games[1])};
  motion::OnDestroyDevice(&games[1].owner);
  const std::array<bool, 2> other_ended = {ours_draws(&games[0]), ours_draws(&games[1])};
  motion::OnDestroyDevice(&games[0].owner);
  const bool both_ended = ours_draws(&games[0]);
  std::printf("device end: the fill's draw gets ours on the game's device and on another one: %d %d (want 1 1); after the other one's end: %d %d (want 1 0); after the game's: %d (want 0)\n",
              made_for[0], made_for[1], other_ended[0], other_ended[1], both_ended);
  CHECK(made_for[0] && made_for[1], "not made");
  CHECK(other_ended[0], "another device's end takes the game's device's shaders");
  CHECK(!other_ended[1] && !both_ended, "a device's end leaves its shaders");
}

// 16. The leaves' steady cut-out (dxbc.hpp SteadyCutOut, object_motion.hpp LEAF_PIXEL_SHADERS): the game's four shaders over the whole screen, a
//     leaf whose alpha runs from 0 to 1 across it and is thinned by the game's noise texture.
//     A: g_taa_is_enabled 1, ours: the same pixels cut under all 8 jitters; under two of them every target the bits of the same shader with
//     g_taa_is_enabled 0. For 33AE3C62 also with the test on last frame's w on top (Object Motion Vectors on), against that test alone.
//     PLANTED: the shader without the edit (other pixels under another jitter); the noisy side written over the steady one.
//     B: which shader draws, through the add-on's own hook: an upscaler with Object Motion Vectors on and off: ours; without an upscaler: the game's.
static void TestSteadyLeaves(const std::string& pack) {
  namespace dxbc = twattila::dxbc;
  namespace motion = twwarhammer3::object_motion;
  constexpr size_t PIXELS = size_t{PASS_WIDTH} * PASS_HEIGHT;
  constexpr uint32_t NOTHING_DRAWN = std::bit_cast<uint32_t>(77.f);  // DrawPlaces' clear
  constexpr uint32_t G_BUFFER_LEAF = 0x33AE3C62;
  constexpr size_t TAA_IS_ENABLED = (65 * 4) + 3;
  constexpr std::array<std::array<float, 2>, 8> JITTERS = {{{0.f, -0.167f}, {-0.25f, 0.167f}, {0.25f, -0.389f}, {-0.375f, -0.056f}, {0.125f, 0.278f}, {-0.125f, -0.278f}, {0.375f, 0.056f}, {-0.4375f, 0.389f}}};
  constexpr PlaceShader OWN = {.hash = "", .what = "", .last = "", .now = "", .time = false, .material_slot = 0, .material_stride = 0};
  const double half_height = std::tan(PLACE_FOV / 2.0);
  const double half_width = half_height * PASS_WIDTH / PASS_HEIGHT;

  constexpr UINT TEXELS = 256;
  std::mt19937 random(3074);
  std::uniform_real_distribution<float> share(0.f, 1.f);
  std::vector<float> leaf(size_t{TEXELS} * TEXELS * 4);
  std::vector<float> thinning(leaf.size());
  for (float& value : leaf) value = share(random);
  for (float& value : thinning) value = 0.6f + (0.4f * share(random));
  for (size_t texel = 0; texel < size_t{TEXELS} * TEXELS; ++texel) leaf[(texel * 4) + 3] = static_cast<float>(texel % TEXELS) / (TEXELS - 1);
  const auto leaf_view = ColourTexture(TEXELS, TEXELS, false, leaf);
  const auto thinning_view = ColourTexture(TEXELS, TEXELS, false, thinning);

  // Its movc's two sides are the operands at tokens 6 and 8 (a destination, cb0[65].w, one-component temporaries).
  const auto noisy_side_for_both = [](std::vector<uint32_t>* tokens, size_t) {
    size_t temps_at = 0;
    size_t changed = 0;
    for (size_t at = dxbc::internal::FirstInstruction(*tokens, &temps_at); at < tokens->size(); at += dxbc::Length(*tokens, at)) {
      if (((*tokens)[at] & 0x7FF) != dxbc::OP_MOVC || dxbc::Length(*tokens, at) != 10 || (*tokens)[at + 4] != 0 || (*tokens)[at + 5] != 65) continue;
      std::copy_n(tokens->begin() + static_cast<std::ptrdiff_t>(at + 6), 2, tokens->begin() + static_cast<std::ptrdiff_t>(at + 8));
      ++changed;
    }
    return changed == 1;
  };

  struct Leaf {
    uint32_t hash;
    size_t thinning_slot;
    bool tested;
  };
  constexpr std::array LEAVES = {Leaf{G_BUFFER_LEAF, 4, false}, Leaf{G_BUFFER_LEAF, 4, true}, Leaf{0x2C1183C7, 4, false}, Leaf{0xD25194AE, 2, false}, Leaf{0x1D67A22B, 2, false}};
  for (const Leaf& drawing : LEAVES) {
    const std::vector<uint8_t> shipped = ReadFile(std::format("{}\\0x{:08X}.ps_5_0.cso", pack, drawing.hash));
    const std::vector<uint8_t> game = (drawing.tested ? dxbc::AddLastCameraTest(shipped) : shipped);
    const std::vector<uint8_t> steady = dxbc::SteadyCutOut(shipped);
    const std::vector<uint8_t> ours = (drawing.tested ? dxbc::AddLastCameraTest(steady) : steady);
    CHECK(!game.empty() && !ours.empty() && ours.size() == game.size(), "ps %08X: not patched", drawing.hash);
    if (game.empty() || ours.empty()) continue;
    const std::vector<uint8_t> vertex = FeedingVertexShader(game, [&](uint32_t reg) -> std::string {
      if (reg == 1) return std::format("float4(p.x * {}, p.y * {}, 10, 1)", 10.0 * half_width, 10.0 * half_height);
      if (reg == 2) return std::format("float4((p.x * {}) + 0.1, p.y * {}, 10.1, 1)", 10.0 * half_width, 10.0 * half_height);
      if (reg == 3) return "float4(0.5 + 0.5 * p.x, 0.5 - 0.5 * p.y, 0.5, 0.3)";
      if (reg == 4) return "float4(0, 0, 1, 0.2)";
      return "0.5 + 0.1 * float4(p.x, p.y, p.x - p.y, 1)";
    });
    CHECK(!vertex.empty(), "ps %08X: its vertex shader does not compile", drawing.hash);
    if (vertex.empty()) continue;
    PlaceScene scene = {.records = std::vector<uint8_t>(size_t{PLACE_INSTANCES} * RECORD_BYTES), .camera = PlaceCamera(12.7f, 11.9f, 0.02, 0.0),
                        .positions = {{-1.f, -1.f, 0.f, 1.f}, {3.f, -1.f, 0.f, 1.f}, {-1.f, 3.f, 0.f, 1.f}}, .pixel_views = std::vector(8, leaf_view)};
    scene.pixel_views[drawing.thinning_slot] = thinning_view;
    const auto draw = [&](const std::vector<uint8_t>& ps, size_t jitter, bool taa) {
      scene.camera[(64 * 4) + 1] = JITTERS[jitter][0] * 2.f / PASS_WIDTH;
      scene.camera[(64 * 4) + 2] = JITTERS[jitter][1] * 2.f / PASS_HEIGHT;
      scene.camera[TAA_IS_ENABLED] = AsFloat(taa ? 1u : 0u);
      return DrawPlaces(vertex, vertex, ps, OWN, scene);
    };
    const auto cut = [&](const std::optional<Drawn>& drawn) {
      std::vector<bool> pixels(PIXELS, true);
      if (drawn) {
        for (size_t pixel = 0; pixel < PIXELS; ++pixel) pixels[pixel] = drawn->targets[0][pixel * 4] == NOTHING_DRAWN;
      }
      return pixels;
    };
    const auto apart = [](const std::vector<bool>& a, const std::vector<bool>& b) {
      size_t pixels = 0;
      for (size_t pixel = 0; pixel < a.size(); ++pixel) pixels += (a[pixel] != b[pixel] ? 1 : 0);
      return pixels;
    };

    std::vector<bool> first_cut;
    size_t moving = 0;
    size_t other_words = 0;
    bool drawn = true;
    for (size_t jitter = 0; jitter < JITTERS.size(); ++jitter) {
      const auto ours_drawn = draw(ours, jitter, true);
      drawn = drawn && ours_drawn.has_value();
      if (!drawn) break;
      if (jitter == 0) first_cut = cut(ours_drawn);
      moving += apart(cut(ours_drawn), first_cut);
      if (jitter != 0 && jitter != 5) continue;
      const auto reference = draw(game, jitter, false);
      drawn = drawn && reference.has_value();
      if (!drawn) break;
      for (size_t target = 0; target < reference->targets.size(); ++target) {
        for (size_t word = 0; word < reference->targets[target].size(); ++word) other_words += (reference->targets[target][word] != ours_drawn->targets[target][word] ? 1 : 0);
      }
    }
    CHECK(drawn, "ps %08X: refused", drawing.hash);
    if (!drawn) continue;
    const auto share_cut = static_cast<double>(std::ranges::count(first_cut, true)) / PIXELS;
    const size_t game_moving = apart(cut(draw(game, 0, true)), cut(draw(game, 5, true)));
    const std::vector<uint8_t> noisy = EditProgram(shipped, noisy_side_for_both);
    const size_t noisy_apart = apart(cut(draw((drawing.tested && !noisy.empty() ? dxbc::AddLastCameraTest(noisy) : noisy), 0, true)), first_cut);
    std::printf("leaf, ps %08X%s: %.1f %% of the pixels cut, %zu change under 8 jitters, %zu words not those without the TAA\n", drawing.hash, (drawing.tested ? " with the test on last frame's w" : ""), 100.0 * share_cut,
                moving, other_words);
    std::printf("  PLANTED no edit: %zu pixels change; the noisy side for both: %zu pixels other\n", game_moving, noisy_apart);
    CHECK(share_cut > 0.3 && share_cut < 0.8, "ps %08X: %.3f of the pixels cut", drawing.hash, share_cut);
    CHECK(moving == 0, "ps %08X: %zu pixels change with the jitter", drawing.hash, moving);
    CHECK(other_words == 0, "ps %08X: %zu words", drawing.hash, other_words);
    CHECK(game_moving > PIXELS / 50, "ps %08X: PLANTED no edit: %zu pixels only", drawing.hash, game_moving);
    CHECK(!noisy.empty() && noisy_apart > PIXELS / 50, "ps %08X: PLANTED the noisy side: %zu pixels only", drawing.hash, noisy_apart);
  }
  CHECK(dxbc::SteadyCutOut(ReadFile(std::format("{}\\0x{:08X}.ps_5_0.cso", pack, motion::MOTION_FILL_PS))).empty(), "a shader without the choice is patched");

  // B.
  static bool upscaling;
  static bool with_motion;
  motion::upscaling = [] { return upscaling; };
  motion::active = [] { return upscaling && with_motion; };
  mock::Device owner;
  owner.native = device;
  mock::CommandList commands;
  commands.native = context;
  commands.owner = &owner;
  for (const uint32_t hash : motion::LEAF_PIXEL_SHADERS) {
    const std::vector<uint8_t> code = ReadFile(std::format("{}\\0x{:08X}.ps_5_0.cso", pack, hash));
    ComPtr<ID3D11PixelShader> game;
    CHECK(SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, &game)), "the game's leaf");
    const reshade::api::shader_desc desc = {.code = code.data(), .code_size = code.size()};
    const reshade::api::pipeline_subobject subobject = {.type = reshade::api::pipeline_subobject_type::pixel_shader, .count = 1, .data = const_cast<reshade::api::shader_desc*>(&desc)};
    renodx::utils::pipeline::PipelineInfo info = {.pipeline = {reinterpret_cast<uint64_t>(game.Get())}, .device = &owner};
    info.shader_details.push_back({.subobject_index = 0, .shader_hash = hash, .stage = reshade::api::pipeline_stage::pixel_shader});
    motion::OnInitPipeline(&info, 1, &subobject);
    const auto drawing = [&](bool upscaler, bool motion_row) {
      upscaling = upscaler;
      with_motion = motion_row;
      context->PSSetShader(game.Get(), nullptr, 0);
      renodx::utils::command_action::CommandContext<renodx::utils::command_action::DrawArguments> command = {.cmd_list = &commands};
      const auto result = motion::OnEditedShader(command);
      ComPtr<ID3D11PixelShader> bound;
      context->PSGetShader(&bound, nullptr, nullptr);
      if (result.finalize_callback != nullptr) result.finalize_callback(command, nullptr);
      ComPtr<ID3D11PixelShader> after;
      context->PSGetShader(&after, nullptr, nullptr);
      CHECK(after == game, "ps %08X: the game's is not back after its draw", hash);
      return bound;
    };
    const auto both = drawing(true, true);
    const auto row_off = drawing(true, false);
    const auto none = drawing(false, true);
    const auto edited = motion::edited_shaders.find(info.pipeline.handle);
    const bool made = edited != motion::edited_shaders.end();
    CHECK(made, "ps %08X: not made", hash);
    if (!made) continue;
    std::printf("leaf, ps %08X draws with ours: motion row on %d, off %d, no upscaler %d (want 1 1 0)\n", hash, both != game, row_off != game, none != game);
    CHECK(both == edited->second.with_motion && row_off == edited->second.without_motion && both != game && row_off != game && none == game, "ps %08X: another shader draws", hash);
    CHECK((both == row_off) == (hash != G_BUFFER_LEAF), "ps %08X: the velocity's test goes with the row", hash);
    motion::OnDestroyPipeline(info);
  }
}

// 17. Lava's own motion (object_motion.hpp OnFillTarget, OnLateSurface; motion_late_surface.ps_5_0.hlsl), through the add-on's own hooks around the
//     draws of a frame as the game makes them: a wall, a unit behind the lava and one before it (flag byte 4, their own motion written), the depth
//     copied, the game's fill (its bytes), then the lava into the same depth.
//     THE TRUTH: the same frame with the lava drawn before the fill, as a surface of the G-buffer: the fill's own answer for it.
//     Bar, over every pixel of the motion's target: within 0.01 px of it, or 0.1 % of the motion if that is more (not judged: one of the two longer than 100,000 px,
//     beside last frame's camera plane); exactly 0 where it is 0 (behind that plane). So the unit behind the lava lost its motion there, the one before it kept it.
//     The game's targets, states and shader are back after it.
//     Arms: 100 %, 50 % (the picture top left in full-size targets), last frame's camera turned away.
//     PLANTED, each must miss the bar on more than 1 % of the lava's pixels: no second draw; the depth not tested (the nearer unit lost); the last jitter
//     left out; this frame's camera for last frame's; the aspect ratio left out; the full size for the render size (at 50 %); no test on last frame's w
//     (turned away). And no second draw into a depth that is not the fill's, after a present, or with the row off.
//     Which shaders: each of LATE_SURFACE_PS is the game's, writes one target and no depth of its own, is a building's or prop's material
//     (rigid_config_PS) and has the camera at b0, where our shader reads it. PLANTED: a leaf's shader for the G-buffer and the motion fill must be refused.
static void TestLateSurface(const std::string& pack, const std::string& repo) {
  namespace dxbc = twattila::dxbc;
  namespace motion = twwarhammer3::object_motion;
  namespace action = renodx::utils::command_action;
  const auto is_late_surface = [&](uint32_t hash) {
    const std::vector<uint8_t> code = ReadFile(std::format("{}\\0x{:08X}.ps_5_0.cso", pack, hash));
    ComPtr<ID3D11ShaderReflection> reflection;
    D3D11_SHADER_DESC shader = {};
    D3D11_SIGNATURE_PARAMETER_DESC output = {};
    D3D11_SHADER_INPUT_BIND_DESC camera = {};
    D3D11_SHADER_INPUT_BIND_DESC rigid = {};
    return !code.empty() && SUCCEEDED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&reflection))) && SUCCEEDED(reflection->GetDesc(&shader))
           && shader.OutputParameters == 1 && SUCCEEDED(reflection->GetOutputParameterDesc(0, &output)) && output.SystemValueType == D3D_NAME_TARGET
           && SUCCEEDED(reflection->GetResourceBindingDescByName("camera", &camera)) && camera.Type == D3D_SIT_CBUFFER && camera.BindPoint == 0
           && SUCCEEDED(reflection->GetResourceBindingDescByName("rigid_config_PS", &rigid));
  };
  for (const uint32_t hash : motion::LATE_SURFACE_PS) {
    const bool right = is_late_surface(hash);
    std::printf("lava's shader %08X: one target, the camera at b0: %d\n", hash, right);
    CHECK(right, "lava's shader %08X: not a surface with one target and the camera at b0", hash);
  }
  const bool leaf_passes = is_late_surface(motion::LEAF_PIXEL_SHADERS[0]);
  const bool fill_passes = is_late_surface(motion::MOTION_FILL_PS);
  std::printf("lava's shaders, PLANTED a G-buffer's leaf %d, the motion fill %d (want 0 0)\n", leaf_passes, fill_passes);
  CHECK(!leaf_passes && !fill_passes, "PLANTED: another shader passes for lava's");
  constexpr size_t PIXELS = size_t{PASS_WIDTH} * PASS_HEIGHT;
  constexpr double MOTION_BAR = 0.01;  // px of the render size
  constexpr double SHARE_BAR = 1e-3;   // of the motion's length
  constexpr double LONGEST = 1e5;      // px
  constexpr std::array<double, 3> EYE = {-219.84, 94.38, 161.85};

  const auto compile = [](const std::string& source, const char* target) {
    ComPtr<ID3DBlob> blob;
    ComPtr<ID3DBlob> errors;
    D3DCompile(source.data(), source.size(), nullptr, nullptr, nullptr, "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &blob, &errors);
    if (blob == nullptr) {
      std::printf("%s\n", (errors ? static_cast<const char*>(errors->GetBufferPointer()) : "no message"));
      return std::vector<uint8_t>();
    }
    const auto* bytes = static_cast<const uint8_t*>(blob->GetBufferPointer());
    return std::vector<uint8_t>(bytes, bytes + blob->GetBufferSize());
  };
  const std::vector<uint8_t> source_bytes = ReadFile(repo + "\\src\\games\\twwarhammer3\\motion_late_surface.ps_5_0.hlsl");
  std::string source(source_bytes.begin(), source_bytes.end());
  std::erase(source, '\r');
  const std::vector<uint8_t> ours = compile(source, "ps_5_0");
  const std::vector<uint8_t> fill_code = dxbc::AddLastCameraTest(ReadFile(std::format("{}\\0x{:08X}.ps_5_0.cso", pack, motion::MOTION_FILL_PS)));
  const std::vector<uint8_t> surface_code = compile("cbuffer camera : register(b0) { float4 c[66]; } float4 main(float3 p : POSITION) : SV_Position { const float4 w = float4(p, 1); "
                                                    "return float4(dot(w, c[10]), dot(w, c[11]), dot(w, c[12]), dot(w, c[13])); }", "vs_5_0");
  const std::vector<uint8_t> screen_code = compile("float4 main(uint id : SV_VertexID) : SV_Position { return float4(id == 1 ? 3 : -1, id == 2 ? 3 : -1, 0, 1); }", "vs_5_0");
  const std::vector<uint8_t> g_buffer_code = compile("cbuffer surface : register(b1) { float4 flags; float4 motion; } "
                                                     "void main(out float4 f : SV_Target0, out float2 m : SV_Target1) { f = flags; m = motion.xy; }", "ps_5_0");
  const std::vector<uint8_t> lava_code = compile("float4 main() : SV_Target0 { return float4(4, 1, 0.1, 1); }", "ps_5_0");
  ComPtr<ID3D11PixelShader> fill;
  ComPtr<ID3D11PixelShader> g_buffer;
  ComPtr<ID3D11PixelShader> lava;
  ComPtr<ID3D11VertexShader> surface;
  ComPtr<ID3D11VertexShader> screen;
  ComPtr<ID3D11InputLayout> layout;
  constexpr D3D11_INPUT_ELEMENT_DESC PLACE = {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0};
  const bool made = !ours.empty() && !fill_code.empty() && !surface_code.empty() && !screen_code.empty() && !g_buffer_code.empty() && !lava_code.empty()
                    && SUCCEEDED(device->CreatePixelShader(fill_code.data(), fill_code.size(), nullptr, &fill)) && SUCCEEDED(device->CreatePixelShader(g_buffer_code.data(), g_buffer_code.size(), nullptr, &g_buffer))
                    && SUCCEEDED(device->CreatePixelShader(lava_code.data(), lava_code.size(), nullptr, &lava)) && SUCCEEDED(device->CreateVertexShader(surface_code.data(), surface_code.size(), nullptr, &surface))
                    && SUCCEEDED(device->CreateVertexShader(screen_code.data(), screen_code.size(), nullptr, &screen)) && SUCCEEDED(device->CreateInputLayout(&PLACE, 1, surface_code.data(), surface_code.size(), &layout));
  CHECK(made, "a shader of the lava's frame");
  if (!made) return;

  struct Target {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11ShaderResourceView> view;
  };
  const auto make_target = [](DXGI_FORMAT format) {
    Target target;
    const D3D11_TEXTURE2D_DESC desc = {.Width = PASS_WIDTH, .Height = PASS_HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                       .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE};
    device->CreateTexture2D(&desc, nullptr, &target.texture);
    device->CreateRenderTargetView(target.texture.Get(), nullptr, &target.target);
    device->CreateShaderResourceView(target.texture.Get(), nullptr, &target.view);
    return target;
  };
  const Target flags = make_target(DXGI_FORMAT_R8G8B8A8_UNORM);
  const Target colour = make_target(DXGI_FORMAT_R16G16B16A16_FLOAT);
  const Target velocity = make_target(DXGI_FORMAT_R32G32_FLOAT);  // the game's has 16-bit floats, whose steps are as large as the bar
  struct Depth {
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11DepthStencilView> target;
    ComPtr<ID3D11ShaderResourceView> view;
  };
  const auto make_depth = [] {
    Depth depth;
    const D3D11_TEXTURE2D_DESC desc = {.Width = PASS_WIDTH, .Height = PASS_HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R24G8_TYPELESS, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                       .BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE};
    const D3D11_DEPTH_STENCIL_VIEW_DESC target_desc = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
    const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
    device->CreateTexture2D(&desc, nullptr, &depth.texture);
    device->CreateDepthStencilView(depth.texture.Get(), &target_desc, &depth.target);
    device->CreateShaderResourceView(depth.texture.Get(), &view_desc, &depth.view);
    return depth;
  };
  const Depth depth = make_depth();
  const Depth before_fill = make_depth();
  const auto make_depth_state = [](BOOL enabled, D3D11_DEPTH_WRITE_MASK write, D3D11_COMPARISON_FUNC comparison) {
    const D3D11_DEPTH_STENCIL_DESC desc = {.DepthEnable = enabled, .DepthWriteMask = write, .DepthFunc = comparison};
    ComPtr<ID3D11DepthStencilState> state;
    device->CreateDepthStencilState(&desc, &state);
    return state;
  };
  const auto game_depth_state = make_depth_state(TRUE, D3D11_DEPTH_WRITE_MASK_ALL, D3D11_COMPARISON_LESS_EQUAL);
  const auto no_depth_state = make_depth_state(FALSE, D3D11_DEPTH_WRITE_MASK_ZERO, D3D11_COMPARISON_ALWAYS);
  // The game's own for the lava: what would spoil a motion if the second draw kept it.
  D3D11_BLEND_DESC blend_desc = {};
  blend_desc.RenderTarget[0] = {.BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_ONE, .DestBlend = D3D11_BLEND_ONE, .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ONE,
                                .DestBlendAlpha = D3D11_BLEND_ONE, .BlendOpAlpha = D3D11_BLEND_OP_ADD, .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL};
  ComPtr<ID3D11BlendState> game_blend;
  device->CreateBlendState(&blend_desc, &game_blend);
  const D3D11_RASTERIZER_DESC raster_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  ComPtr<ID3D11RasterizerState> raster;
  device->CreateRasterizerState(&raster_desc, &raster);

  // Leaning rectangles before the eye (metres right, up; z = distance + the leans), one after the other in one vertex buffer.
  struct Sheet {
    std::array<float, 4> sides;  // left, right, below, above
    float distance;
    float lean_x;
    float lean_y;
    std::array<float, 4> flag;  // the flag byte in w
    std::array<float, 4> motion;
  };
  constexpr float OWN_MOTION = 4.f / 255.f;
  constexpr float NO_MOTION_YET = 3.f / 255.f;
  constexpr std::array SHEETS = {
      Sheet{{-140.f, 140.f, -90.f, 90.f}, 60.f, 0.1f, 0.05f, {0.f, 0.f, 0.f, NO_MOTION_YET}, {77.f, 77.f}},   // the wall
      Sheet{{-10.f, 5.f, -5.f, 5.f}, 40.f, 0.f, 0.f, {0.f, 0.f, 0.f, OWN_MOTION}, {0.25f, -0.125f}},          // a unit behind the lava
      Sheet{{0.f, 3.f, -1.f, 2.f}, 8.f, 0.f, 0.f, {0.f, 0.f, 0.f, OWN_MOTION}, {-0.5f, 0.0625f}},             // a unit before it
      Sheet{{-12.f, 8.f, -8.f, 6.f}, 20.f, 0.3f, 0.2f, {0.f, 0.f, 0.f, NO_MOTION_YET}, {77.f, 77.f}},         // the lava
  };
  constexpr UINT LAVA = 3;
  std::vector<std::array<float, 3>> corners;
  for (const Sheet& sheet : SHEETS) {
    for (const auto& [side, height] : std::initializer_list<std::pair<size_t, size_t>>{{0, 2}, {1, 2}, {0, 3}, {0, 3}, {1, 2}, {1, 3}}) {
      const float x = sheet.sides[side];
      const float y = sheet.sides[height];
      corners.push_back({static_cast<float>(EYE[0]) + x, static_cast<float>(EYE[1]) + y, static_cast<float>(EYE[2]) + sheet.distance + (sheet.lean_x * x) + (sheet.lean_y * y)});
    }
  }
  const D3D11_BUFFER_DESC corners_desc = {.ByteWidth = static_cast<UINT>(corners.size() * 12), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_VERTEX_BUFFER};
  const D3D11_SUBRESOURCE_DATA corners_data = {.pSysMem = corners.data()};
  ComPtr<ID3D11Buffer> corners_buffer;
  device->CreateBuffer(&corners_desc, &corners_data, &corners_buffer);

  static bool row_on;
  motion::upscaling = [] { return true; };
  motion::active = [] { return row_on; };
  row_on = true;
  mock::Device owner;
  owner.native = device;
  mock::CommandList commands;
  commands.native = context;
  commands.owner = &owner;

  enum class Lava : uint8_t { BEFORE_THE_FILL, AFTER_IT, NO_SECOND_DRAW };
  struct Arm {
    const char* name;
    UINT width;
    UINT height;
    double last_yaw;
  };
  // A frame; its motion's target.
  const auto draw_frame = [&](const Arm& arm, Lava order, const std::vector<uint8_t>& late_shader, ID3D11DepthStencilState* late_depth_state) {
    const double aspect = static_cast<double>(arm.width) / arm.height;
    // The game's jitter, in clip units: this frame's in its matrices and c64.yz, last frame's in its own and c65.xy.
    const std::array<double, 2> jitter = {0.31 * 2.0 / arm.width, -0.44 * 2.0 / arm.height};
    const std::array<double, 2> last_jitter = {-0.12 * 2.0 / arm.width, 0.27 * 2.0 / arm.height};
    Matrix projection = Projection(PLACE_FOV, aspect, 1.0, 13000.0);
    Matrix last_projection = projection;
    projection[2] = jitter[0];
    projection[6] = jitter[1];
    last_projection[2] = last_jitter[0];
    last_projection[6] = last_jitter[1];
    auto values = CameraBuffer(EYE, View(EYE, 0.0, 0.0), projection, 1.f, 13000.f, arm.width, arm.height);
    const Matrix last = Multiply(last_projection, View({EYE[0] - 0.5, EYE[1] + 0.1, EYE[2] - 0.15}, arm.last_yaw, 0.01));
    for (size_t k = 0; k < 16; ++k) values[(14 * 4) + k] = static_cast<float>(last[k]);
    values[(36 * 4) + 3] = static_cast<float>(aspect);
    values[(64 * 4) + 1] = static_cast<float>(jitter[0]);
    values[(64 * 4) + 2] = static_cast<float>(jitter[1]);
    values[65 * 4] = static_cast<float>(last_jitter[0]);
    values[(65 * 4) + 1] = static_cast<float>(last_jitter[1]);
    const auto camera = ConstantBuffer(values.data(), sizeof(values));
    const std::array<float, 4> half_height = {static_cast<float>(std::tan(PLACE_FOV / 2.0))};
    const auto fill_constants = ConstantBuffer(half_height.data(), sizeof(half_height));

    context->ClearState();
    constexpr std::array<float, 4> NOTHING = {};
    context->ClearRenderTargetView(flags.target.Get(), NOTHING.data());
    context->ClearRenderTargetView(colour.target.Get(), NOTHING.data());
    context->ClearRenderTargetView(velocity.target.Get(), NOTHING.data());
    context->ClearDepthStencilView(depth.target.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.f, 0);
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(arm.width), .Height = static_cast<float>(arm.height), .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
    context->RSSetState(raster.Get());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    constexpr UINT STRIDE = 12;
    constexpr UINT ZERO = 0;
    context->IASetVertexBuffers(0, 1, corners_buffer.GetAddressOf(), &STRIDE, &ZERO);
    context->IASetInputLayout(layout.Get());
    context->VSSetShader(surface.Get(), nullptr, 0);
    context->VSSetConstantBuffers(0, 1, camera.GetAddressOf());
    context->PSSetConstantBuffers(0, 1, camera.GetAddressOf());

    // The G-buffer.
    const std::array<ID3D11RenderTargetView*, 2> g_buffer_targets = {flags.target.Get(), velocity.target.Get()};
    context->OMSetRenderTargets(static_cast<UINT>(g_buffer_targets.size()), g_buffer_targets.data(), depth.target.Get());
    context->OMSetDepthStencilState(game_depth_state.Get(), 0);
    context->PSSetShader(g_buffer.Get(), nullptr, 0);
    for (UINT sheet = 0; sheet < SHEETS.size(); ++sheet) {
      if (sheet == LAVA && order != Lava::BEFORE_THE_FILL) continue;
      std::array<float, 8> written = {};
      std::ranges::copy(SHEETS[sheet].flag, written.begin());
      std::ranges::copy(SHEETS[sheet].motion, written.begin() + 4);
      const auto constants = ConstantBuffer(written.data(), sizeof(written));
      context->PSSetConstantBuffers(1, 1, constants.GetAddressOf());
      context->Draw(6, sheet * 6);
    }

    // The fill, at a copy of the depth, with the depth itself bound and not tested.
    context->OMSetRenderTargets(1, velocity.target.GetAddressOf(), depth.target.Get());
    context->CopyResource(before_fill.texture.Get(), depth.texture.Get());
    context->OMSetDepthStencilState(no_depth_state.Get(), 0);
    context->VSSetShader(screen.Get(), nullptr, 0);
    context->PSSetShader(fill.Get(), nullptr, 0);
    context->PSSetConstantBuffers(1, 1, fill_constants.GetAddressOf());
    const std::array<ID3D11ShaderResourceView*, 2> fill_views = {flags.view.Get(), before_fill.view.Get()};
    context->PSSetShaderResources(0, static_cast<UINT>(fill_views.size()), fill_views.data());
    action::CommandContext<action::DrawArguments> fill_command = {.cmd_list = &commands, .arguments = {.vertex_count = 3, .instance_count = 1}};
    motion::OnFillTarget(fill_command);
    context->Draw(3, 0);
    constexpr std::array<ID3D11ShaderResourceView*, 2> NO_VIEWS = {};
    context->PSSetShaderResources(0, static_cast<UINT>(NO_VIEWS.size()), NO_VIEWS.data());

    if (order != Lava::BEFORE_THE_FILL) {
      constexpr std::array<float, 4> FACTOR = {0.25f, 0.5f, 0.75f, 1.f};
      constexpr UINT MASK = 0x7FFFFFFF;
      constexpr UINT STENCIL = 5;
      context->OMSetRenderTargets(1, colour.target.GetAddressOf(), depth.target.Get());
      context->OMSetDepthStencilState(game_depth_state.Get(), STENCIL);
      context->OMSetBlendState(game_blend.Get(), FACTOR.data(), MASK);
      context->VSSetShader(surface.Get(), nullptr, 0);
      context->PSSetShader(lava.Get(), nullptr, 0);
      motion::late_surface_code = late_shader;
      motion::late_surface.device = nullptr;  // made anew: this shader's
      action::CommandContext<action::DrawArguments> command = {.cmd_list = &commands, .arguments = {.vertex_count = 6, .instance_count = 1, .first_vertex = LAVA * 6}};
      const auto result = motion::OnLateSurface(command);
      context->DrawInstanced(6, 1, LAVA * 6, 0);
      CHECK(result.post_callback != nullptr, "%s: no second draw", arm.name);
      if (order == Lava::AFTER_IT && result.post_callback != nullptr) {
        if (late_depth_state != nullptr) {
          // Its objects are made in its first draw, which draws nothing here: a viewport beside the targets.
          const D3D11_VIEWPORT nowhere = {.TopLeftX = static_cast<float>(PASS_WIDTH), .Width = 1.f, .Height = 1.f, .MaxDepth = 1.f};
          context->RSSetViewports(1, &nowhere);
          result.post_callback(command, nullptr);
          context->RSSetViewports(1, &viewport);
          motion::late_surface.depth_equal = late_depth_state;
        }
        result.post_callback(command, nullptr);
      }
      std::array<ComPtr<ID3D11RenderTargetView>, 2> targets;
      ComPtr<ID3D11DepthStencilView> target_depth;
      context->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.front().GetAddressOf(), &target_depth);
      ComPtr<ID3D11DepthStencilState> depth_state;
      UINT stencil = 0;
      context->OMGetDepthStencilState(&depth_state, &stencil);
      ComPtr<ID3D11BlendState> blend;
      std::array<float, 4> factor = {};
      UINT mask = 0;
      context->OMGetBlendState(&blend, factor.data(), &mask);
      ComPtr<ID3D11PixelShader> pixel;
      context->PSGetShader(&pixel, nullptr, nullptr);
      CHECK(targets[0] == colour.target && targets[1] == nullptr && target_depth == depth.target && depth_state == game_depth_state && stencil == STENCIL && blend == game_blend && factor == FACTOR && mask == MASK
                && pixel == lava,
            "%s: the game's targets, states or shader are not back", arm.name);
    }
    motion::OnPresent();
    context->ClearState();

    D3D11_TEXTURE2D_DESC desc = {};
    velocity.texture->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    device->CreateTexture2D(&desc, nullptr, &staging);
    context->CopyResource(staging.Get(), velocity.texture.Get());
    std::vector<std::array<float, 2>> pixels(PIXELS);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    const bool read = SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped));
    CHECK(read, "the motion is not read back");
    if (!read) return pixels;
    for (size_t y = 0; y < PASS_HEIGHT; ++y) std::memcpy(&pixels[y * PASS_WIDTH], static_cast<const uint8_t*>(mapped.pData) + (y * mapped.RowPitch), PASS_WIDTH * 8);
    context->Unmap(staging.Get(), 0);
    return pixels;
  };

  const auto changed = [&](std::string_view from, std::string_view to) {
    std::string text = source;
    size_t places = 0;
    for (size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size())) {
      text.replace(at, from.size(), to);
      ++places;
    }
    CHECK(places == 1, "a planted fault's text stands there %zu times: %s", places, std::string(from).c_str());
    return compile(text, "ps_5_0");
  };
  struct Plant {
    const char* name;
    std::vector<uint8_t> shader;
    bool untested_depth = false;
    size_t only_arm = SIZE_MAX;
  };
  constexpr std::array ARMS = {Arm{"100 %", PASS_WIDTH, PASS_HEIGHT, 0.02}, Arm{"50 %", PASS_WIDTH / 2, PASS_HEIGHT / 2, 0.02}, Arm{"last frame's camera turned away", PASS_WIDTH, PASS_HEIGHT, 1.3}};
  const std::array plants = {
      Plant{.name = "the depth not tested", .shader = ours, .untested_depth = true},
      Plant{.name = "the last jitter left out", .shader = changed(" - last + g_prev_camera_jitter", " - last")},
      Plant{.name = "this frame's camera for last frame's", .shader = changed("float4 g_last_clip_x : packoffset(c14);\n  float4 g_last_clip_y : packoffset(c15);", "float4 g_last_clip_x : packoffset(c10);\n  float4 g_last_clip_y : packoffset(c11);")},
      Plant{.name = "the aspect ratio left out", .shader = changed("float2(g_aspect_ratio, 1.f)", "1.f")},
      Plant{.name = "the full size for the render size", .shader = changed("(pixel + g_vpos_texel_offset) * g_viewport_dimensions.zw", "(pixel + g_vpos_texel_offset) / float2(3840.f, 2160.f)"), .only_arm = 1},
      Plant{.name = "no test on last frame's w", .shader = changed("if (last_w <= 0.f) return 0.f;", ""), .only_arm = 2},
  };
  for (size_t index = 0; index < ARMS.size(); ++index) {
    const Arm& arm = ARMS[index];
    const auto truth = draw_frame(arm, Lava::BEFORE_THE_FILL, ours, nullptr);
    const auto without = draw_frame(arm, Lava::NO_SECOND_DRAW, ours, nullptr);
    struct Judged {
      size_t wrong = 0;
      size_t zeros = 0;
      double worst = 0.0;  // px, of those shorter than 100 px
    };
    const auto judge = [&](const std::vector<std::array<float, 2>>& drawn) {
      Judged judged;
      for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
        const auto in_pixels = [&](const std::array<float, 2>& value) { return std::array<double, 2>{value[0] * arm.width / 2.0, value[1] * arm.height / 2.0}; };
        const auto want = in_pixels(truth[pixel]);
        const auto got = in_pixels(drawn[pixel]);
        const double length = std::hypot(want[0], want[1]);
        const bool zero = truth[pixel][0] == 0.f && truth[pixel][1] == 0.f;
        judged.zeros += (zero ? 1 : 0);
        if (length > LONGEST || std::hypot(got[0], got[1]) > LONGEST) continue;
        const double off = std::hypot(got[0] - want[0], got[1] - want[1]);
        const bool right = (zero ? drawn[pixel] == truth[pixel] : off <= std::max(MOTION_BAR, SHARE_BAR * length));  // a NaN is wrong
        judged.wrong += (right ? 0 : 1);
        if (length < 100.0) judged.worst = std::max(judged.worst, off);
      }
      return judged;
    };
    const auto result = judge(draw_frame(arm, Lava::AFTER_IT, ours, nullptr));
    const auto nothing = judge(without);
    std::printf("lava, %s: %zu pixels off the fill's own answer, at most %.5f px; without its second draw %zu; %zu pixels of the target without a motion\n", arm.name, result.wrong, result.worst, nothing.wrong, result.zeros);
    CHECK(result.wrong == 0, "lava, %s: %zu pixels off", arm.name, result.wrong);
    CHECK(nothing.wrong > size_t{arm.width} * arm.height / 20, "lava, %s: PLANTED no second draw: %zu pixels only", arm.name, nothing.wrong);
    if (index == 2) CHECK(result.zeros > PIXELS / 20 && result.zeros < PIXELS * 9 / 10, "lava, %s: %zu pixels behind last frame's camera", arm.name, result.zeros);
    for (const Plant& plant : plants) {
      if (plant.shader.empty() || (plant.only_arm != SIZE_MAX ? plant.only_arm != index : index == 2)) continue;
      const auto planted = judge(draw_frame(arm, Lava::AFTER_IT, plant.shader, (plant.untested_depth ? no_depth_state.Get() : nullptr)));
      std::printf("  PLANTED %s: %zu pixels off\n", plant.name, planted.wrong);
      CHECK(planted.wrong > nothing.wrong / 100, "lava, %s: PLANTED %s passes (%zu pixels off)", arm.name, plant.name, planted.wrong);
    }
  }

  // Which draws get a second one: with the fill's depth, in its frame, with the row on.
  const auto second_draw = [&](bool fill_drawn, const Depth& bound) {
    context->OMSetRenderTargets(1, velocity.target.GetAddressOf(), depth.target.Get());
    action::CommandContext<action::DrawArguments> command = {.cmd_list = &commands};
    if (fill_drawn) motion::OnFillTarget(command);
    context->OMSetRenderTargets(1, colour.target.GetAddressOf(), bound.target.Get());
    return motion::OnLateSurface(command).post_callback != nullptr;
  };
  const bool in_its_frame = second_draw(true, depth);
  const bool other_depth = second_draw(true, before_fill);
  motion::OnPresent();
  const bool next_frame = second_draw(false, depth);
  row_on = false;
  const bool row_off = second_draw(true, depth);
  motion::late_surface = {};
  motion::late_surface_code = {};
  context->ClearState();
  std::printf("lava, a second draw: in the fill's frame %d, into another depth %d, after the present %d, the row off %d (want 1 0 0 0)\n", in_its_frame, other_depth, next_frame, row_off);
  CHECK(in_its_frame && !other_depth && !next_frame && !row_off, "a second draw at the wrong draw");
}

// 18. The rays' scene (addon.cpp SCENE_SHADERS) has none of the game's banners, which cast no shadow in the game: no vertex shader with the
//     constants of fx_rigidtextureblend's eight pictures (texture_blend_PS), by the game's own bytes. The screen-space shadows' list keeps the units'.
//     PLANTED: each of the two entries it had put back; as a comment only, it counts for nothing.
static void TestNoBannersInRays(const std::string& pack, const std::string& repo) {
  std::set<std::string> banners;
  for (const auto& file : std::filesystem::directory_iterator(pack)) {
    const std::string name = file.path().filename().string();
    if (name.find(".vs_") == std::string::npos) continue;
    const std::vector<uint8_t> code = ReadFile(file.path().string());
    ComPtr<ID3D11ShaderReflection> reflection;
    D3D11_SHADER_BUFFER_DESC constants = {};
    if (SUCCEEDED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(&reflection)))
        && SUCCEEDED(reflection->GetConstantBufferByName("texture_blend_PS")->GetDesc(&constants))) {
      banners.insert(name.substr(2, 8));
    }
  }
  CHECK((banners == std::set<std::string>{"03298FD5", "51FAA6CA", "C0ED2883"}), "%zu banner vertex shaders", banners.size());

  std::ifstream addon_file(repo + "\\src\\games\\twwarhammer3\\addon.cpp", std::ios::binary);
  const std::string addon{std::istreambuf_iterator<char>(addon_file), std::istreambuf_iterator<char>()};
  // A table's entries, one a line, from the line after its name to its end.
  const auto entries_of = [&](const std::string& table) {
    const size_t name_at = addon.find("> " + table + " = {{");
    const size_t start = addon.find('\n', name_at) + 1;
    return (name_at == std::string::npos) ? std::string() : addon.substr(start, addon.find("\n}};", start) + 1 - start);
  };
  const auto hashes_of = [](const std::string& entries) {
    std::vector<std::string> hashes;
    std::istringstream lines(entries);
    std::smatch entry;
    for (std::string line; std::getline(lines, line);) {
      if (std::regex_search(line, entry, std::regex(R"(^\s*\{\.hash = 0x([0-9A-F]{8}))"))) hashes.push_back(entry[1]);
    }
    return hashes;
  };
  const auto banners_in = [&](const std::string& entries) {
    return std::ranges::count_if(hashes_of(entries), [&](const std::string& hash) { return banners.contains(hash); });
  };

  const std::string scene = entries_of("SCENE_SHADERS");
  const size_t scene_size = hashes_of(scene).size();
  const auto in_scene = banners_in(scene);
  const auto in_thin = banners_in(entries_of("THIN_SHADERS"));
  std::printf("the rays' scene: %zu vertex shaders, %td of them a banner's; the screen-space shadows' list: %td\n", scene_size, in_scene, in_thin);
  CHECK(addon.find(std::format("SceneShader, {}> SCENE_SHADERS", scene_size)) != std::string::npos, "%zu entries read: not the table's size", scene_size);
  CHECK(in_scene == 0, "%td banner vertex shaders in the rays' scene", in_scene);
  CHECK(in_thin == 1, "%td banner vertex shaders in the screen-space shadows' list", in_thin);
  for (const std::string entry : {"{.hash = 0xC0ED2883, .dynamic = true, .thin_row = &rays_banner_light_row},", "{.hash = 0x03298FD5, .dynamic = true},"}) {
    const auto planted = banners_in(scene + "    " + entry + "\n");
    const auto comment = banners_in(scene + "    // " + entry + "\n");
    std::printf("  PLANTED %s back in the scene: %td found; as a comment %td\n", entry.substr(9, 10).c_str(), planted, comment);
    CHECK(planted == 1 && comment == 0, "PLANTED: a banner in the scene passes, or a comment counts");
  }
}

int main(int argc, char** argv) {
  if (argc < 4) {
    std::printf("usage: tests <the game's csos> <the add-on's built csos> <repo> [<the older build's csos>]\n");
    return 2;
  }
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) {
    std::printf("no device\n");
    return 2;
  }
  const std::string older = (argc > 4) ? argv[4] : "";
  std::array<char, 16> part = {};
  GetEnvironmentVariableA("WH3_SHADERS_PART", part.data(), static_cast<DWORD>(part.size()));
  if (std::string_view(part.data()) == "reflections") {
    TestReflectionResolve(argv[2], older);
    std::printf("%s (%d failures)\n", failures == 0 ? "PASS" : "FAIL", failures);
    return failures == 0 ? 0 : 1;
  }
  if (std::string_view(part.data()) == "motion") {
    TestLastPlaces(argv[1], argv[3]);
    TestGameMotion(argv[1]);
    TestDeviceEnd(argv[1]);
    TestSteadyLeaves(argv[1]);
    TestLateSurface(argv[1], argv[3]);
    TestNoBannersInRays(argv[1], argv[3]);
    std::printf("%s (%d failures)\n", failures == 0 ? "PASS" : "FAIL", failures);
    return failures == 0 ? 0 : 1;
  }
  if (std::string_view(part.data()) != "shadows") {
    TestLastPlaces(argv[1], argv[3]);
    TestGameMotion(argv[1]);
    TestDeviceEnd(argv[1]);
    TestSteadyLeaves(argv[1]);
    TestLateSurface(argv[1], argv[3]);
    for (const char* spec : {"1C3500F0:TEXCOORD:1", "70F4C9F9"}) TestCaster(argv[1], spec);
    TestMarch(argv[1], argv[2]);
    TestAutoExposure(argv[1], argv[2]);
    TestPointShadowTwins(argv[1], argv[2]);
    TestReflectionResolve(argv[2], older);
  }
  for (const uint32_t hash : {0xE6BCBA8Au, 0xF09472ECu}) TestSunMaskMarch(argv[1], hash);
  // The cascades by their description: today's 4 and a lower Shadows' 2 or 3; not one of the interface's views, a cube, a texture array.
  for (const auto& [width, height, slices, format, cascades] :
       std::initializer_list<std::tuple<UINT, UINT, UINT, DXGI_FORMAT, bool>>{
        {4096u, 4096u, 4u, DXGI_FORMAT_R32_TYPELESS, true}, {2048u, 2048u, 3u, DXGI_FORMAT_R32_TYPELESS, true},
        {1024u, 1024u, 2u, DXGI_FORMAT_R32_TYPELESS, true}, {1024u, 1024u, 1u, DXGI_FORMAT_R32_TYPELESS, false},
        {1024u, 1024u, 2u, DXGI_FORMAT_R16_TYPELESS, true}, {1024u, 1024u, 3u, DXGI_FORMAT_R24G8_TYPELESS, true},
        {512u, 512u, 6u, DXGI_FORMAT_R32_TYPELESS, false}, {3840u, 2160u, 2u, DXGI_FORMAT_R32_TYPELESS, false},
        {512u, 512u, 3u, DXGI_FORMAT_BC7_UNORM_SRGB, false}}) {
    CHECK(twwarhammer3::sun_shadows::CascadeMaps({.Width = width, .Height = height, .MipLevels = 1, .ArraySize = slices, .Format = format}) == cascades,
          "cascades: %u x %u [%u] format %d taken wrongly", width, height, slices, static_cast<int>(format));
  }
  TestPatchBefore(argv[1]);
  TestShadowlessSuns(argv[1], argv[3]);
  TestCutOuts(argv[1], argv[3]);
  TestNoBannersInRays(argv[1], argv[3]);
  TestRrExtraInputs(argv[2], older);
  TestFarTrees(argv[1], argv[2], older);
  std::printf("%s (%d failures)\n", failures == 0 ? "PASS" : "FAIL", failures);
  return failures == 0 ? 0 : 1;
}
