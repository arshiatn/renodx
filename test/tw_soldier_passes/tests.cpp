/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The soldiers' passes (soldier_passes.hpp) on the card: a battle of made-up bodies drawn with their numbers, their last frame
// looked up by place (nobody is named in any frame) and their pixels' motion made of the numbers, against the one worked out here
// in double from the triangle the raster names. Beside it, for comparison: how far from that the motion is which the same draw
// interpolates from both frames' clip positions (today's form, motion_unit_*.vs). The bars stand before every row; a control changes one line of a shader and must fail.
//   soldier_passes.exe <twattila folder> [control]

#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <meshoptimizer.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <numbers>
#include <random>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "../tw_fxc_cache.hpp"

#include "src/games/twattila/soldier_passes.hpp"

namespace sm = twattila::soldier_motion;
using Microsoft::WRL::ComPtr;

namespace {

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
int failures = 0;

void Check(HRESULT result, const char* what) {
  if (FAILED(result)) throw std::runtime_error(std::string(what) + " failed");
}

void Bar(bool good, const std::string& what) {
  std::printf("%s %s\n", good ? "  ok  " : "  FAIL", what.c_str());
  failures += good ? 0 : 1;
}

template <typename... Values>
std::string Say(const char* format, Values... values) {
  std::array<char, 400> text = {};
  std::snprintf(text.data(), text.size(), format, values...);
  return text.data();
}

// The controls: a line of soldier_pixels.cs and what stands there instead; the row that must fail.
struct Control {
  const char* name;
  const char* from;
  const char* to;
};
constexpr std::array CONTROLS = {
    Control{"pose_now", "if (past.y != 0u && past.y != SOLDIER_OPEN) {", "if (false) {"},
    Control{"next_record", "asfloat(soldier_then[(past.x - 1u) * 4u + row])", "asfloat(soldier_then[past.x * 4u + row])"},
    Control{"place_of_depth", "      place = Weighted(hit.corners.now, hit.weights) + Origin(now);\n", ""},
    Control{"one_channel", "SOLDIER_MARK = 2.f;", "SOLDIER_MARK = 2.f;"},  // the shader without the view depth on targets with it
    Control{"no_jitter", " - motion_game_jitter.xy;", ";"},
    Control{"no_base", "(uint)((int)index + (int)draw[1].x)", "index"},
    Control{"every_dispatch", "if ((draw[1].w >> DRAW_DISPATCH_SHIFT) == soldier_dispatch)", "if (true)"},
    Control{"front_only", "(turned < 0.f) ? DRAW_FRONT : DRAW_BACK", "(turned < 0.f) ? DRAW_FRONT : 0u"},
    Control{"not_turned", "(dot(normal, place) > 0.f) ? -normal : normal", "normal"},
    Control{"two_corners", "cross(hit.corners.now[1] - hit.corners.now[0], hit.corners.now[2] - hit.corners.now[0]));", "cross(hit.corners.now[1] - hit.corners.now[0], hit.corners.now[2] + hit.corners.now[0]));"},
    Control{"no_further", "previous.w - current.w;", "0.f;"},
    Control{"depth_before", "-depth, at.view_depth);", "-depth, MotionClip(motion_previous, float4(before, 1.f)).w);"},
    Control{"depth_weighted", "-depth, at.view_depth);", "-depth, MotionClip(motion_current, float4(place, 1.f)).w);"},
    Control{"no_raster_rule", "(candidate.covers ? 0.f : 1.f)", "0.f"},
    Control{"no_sums", "4.f / 16777216.f", "0.f"},
    Control{"no_check", "    known = hit.drawn", "    known = true || hit.drawn"},
    Control{"no_box", "&& all(min(snapped[0], min(snapped[1], snapped[2])) <= SOLDIER_OUTSIDE) && all(max(snapped[0], max(snapped[1], snapped[2])) >= -SOLDIER_OUTSIDE);", ";"},
};
// Changes that the live check has to refuse: not faults of ours but what a changed mesh would do.
constexpr Control RECORD_MOVED = {"record + 1", "asfloat(soldier_now[id.x * 4u + row])", "asfloat(soldier_now[(id.x + 1u) * 4u + row])"};
constexpr Control TRIANGLE_MOVED = {"triangle + 1", "at, id.y)", "at, (id.y + 1u) % draw[0].w)"};
constexpr Control ONE_PLACE = {"all corners one vertex", "SoldierIndices(draw[1].w & DRAW_INDEX_BUFFER, draw[0].z + triangle_index * 3u);", "(uint3)0u;"};
// For "price": without what the game's sums do to a triangle seen on its edge.
constexpr Control NO_MOVED = {"no shift of the plane", "hit.slope + moved + at.depth_steps", "hit.slope + at.depth_steps"};
constexpr Control NO_EDGE = {"no word on the side", " || (on_edge && (draw[1].w & DRAW_BY_VERTEX) == 0u);", ";"};

std::string ReadText(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  std::string text{std::istreambuf_iterator<char>(file), {}};
  if (text.empty()) throw std::runtime_error("cannot read " + path);
  std::erase(text, '\r');
  return text;
}

std::vector<uint8_t> Compile(std::string source, const std::string& name, const char* target, const std::vector<const Control*>& changes = {}) {
  for (const Control* change : changes) {
    const size_t at = source.find(change->from);
    if (at == std::string::npos || source.find(change->from, at + 1) != std::string::npos) throw std::runtime_error(std::string("no single ") + change->from);
    source.replace(at, std::strlen(change->from), change->to);
  }
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (FAILED(tw_test::CompileKept(source.data(), source.size(), name.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", target, D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
                        &code, &errors))) {
    throw std::runtime_error(name + ": " + static_cast<const char*>(errors->GetBufferPointer()));
  }
  const auto* bytes = static_cast<const uint8_t*>(code->GetBufferPointer());
  return {bytes, bytes + code->GetBufferSize()};
}

constexpr const char* DRAW_VS = R"(
cbuffer view : register(b0) { float4 raster[4]; float4 now[4]; float4 before[4]; float4 eye; float4 size; }
cbuffer draw : register(b1) { uint first_record; uint four_bones; uint number_form; uint unused; }
struct Instance { float4 rows[4]; float4 past[4]; };
StructuredBuffer<Instance> instances : register(t0);
StructuredBuffer<float4> bones : register(t1);
StructuredBuffer<float4> past_bones : register(t2);
struct Out { float4 position : SV_Position; float4 clip : A; float4 past : B; nointerpolation uint2 number : C; };
float3 Skin(StructuredBuffer<float4> from, uint base, float4 p, float4 b, float4 w) {
  uint4 bone = (uint4)floor(b * 255.01f);
  float3 sum = 0.f;
  [loop] for (uint i = 0u; i < 4u; ++i) {
    float weight = four_bones ? ((i == 0u) ? w.y : ((i == 1u) ? w.z : ((i == 2u) ? w.x : 1.f - w.x - w.y - w.z))) : ((i == 0u) ? b.x : ((i == 1u) ? 1.f - b.x : 0.f));
    uint at = base + 3u * (four_bones ? ((i == 0u) ? bone.y : ((i == 1u) ? bone.z : ((i == 2u) ? bone.x : bone.w))) : ((i == 0u) ? bone.z : bone.y));
    sum += weight * float3(dot(from[at], p), dot(from[at + 1u], p), dot(from[at + 2u], p));
  }
  return sum;
}
float4 Place(float4 rows[4], float3 p) { return float4(dot(rows[0], float4(p, 1.f)) - eye.x, dot(rows[1], float4(p, 1.f)) - eye.y, dot(rows[2], float4(p, 1.f)) - eye.z, 1.f); }
float4 Clip(float4 rows[4], float4 p) { return float4(dot(rows[0], p), dot(rows[1], p), dot(rows[2], p), dot(rows[3], p)); }
float4 Absolute(float4 rows[4], float3 p) { return float4(dot(rows[0], float4(p, 1.f)), dot(rows[1], float4(p, 1.f)), dot(rows[2], float4(p, 1.f)), 1.f); }
Out main(float4 p : POSITION0, float4 b : POSITION1, float4 w : POSITION2, uint vertex : SV_VertexID, uint instance : SV_InstanceID) {
  Instance at = instances[first_record + instance];
  float4 place = Place(at.rows, Skin(bones, (uint)at.rows[3].y, float4(p.xyz, 1.f), b, w));
  Out o;
  o.position = Clip(raster, (eye.w != 0.f) ? Absolute(at.rows, Skin(bones, (uint)at.rows[3].y, float4(p.xyz, 1.f), b, w)) : place);
  o.clip = Clip(now, place);
  o.past = Clip(before, Place(at.past, Skin(past_bones, (uint)at.rows[3].y, float4(p.xyz, 1.f), b, w)));
  o.number = uint2(first_record + instance, vertex);
  return o;
})";
constexpr const char* DRAW_PS = R"(
cbuffer view : register(b0) { float4 raster[4]; float4 now[4]; float4 before[4]; float4 eye; float4 size; }
cbuffer draw : register(b1) { uint first_record; uint four_bones; uint number_form; uint unused; }
struct Out { float2 ids : SV_Target0; float mark : SV_Target1; float2 motion : SV_Target2; uint2 truth : SV_Target3; };
Out main(float4 position : SV_Position, float4 clip : A, float4 past : B, nointerpolation uint2 number : C, uint primitive_index : SV_PrimitiveID) {
  Out o;
  o.ids = float2(number.x, number_form ? primitive_index : number.y);
  o.mark = 2.f + position.z;
  o.motion = (past.w > 0.f) ? (past.xy / past.w - clip.xy / clip.w) * float2(0.5f, -0.5f) * size.xy : 0.f;
  o.truth = uint2(number.x + 1u, primitive_index);
  return o;
})";

using Rows = std::array<std::array<float, 4>, 4>;
using Place3 = std::array<double, 3>;

double Dot(const std::array<float, 4>& row, const Place3& p) {
  return (double{row[0]} * p[0]) + (double{row[1]} * p[1]) + (double{row[2]} * p[2]) + double{row[3]};
}

// motion.hlsli motion_VS.
struct ViewConstants {
  Rows current = {};
  Rows previous = {};
  std::array<float, 4> times = {};
  std::array<uint32_t, 4> unit = {};
  std::array<uint32_t, 4> draw = {};
  std::array<float, 4> jitter = {};
  std::array<float, 4> game_jitter = {};
  std::array<float, 4> eye = {};
};

struct Camera {
  Place3 eye = {};
  double yaw = 0.;
  double pitch = 0.;
};

// A camera's rows for places from `eye` (another one's too: last frame's from this frame's eye).
Rows CameraRows(const Camera& camera, const Place3& eye, double near_plane, double aspect) {
  constexpr double FAR_PLANE = 1000.;
  const double cy = std::cos(camera.yaw);
  const double sy = std::sin(camera.yaw);
  const double cp = std::cos(camera.pitch);
  const double sp = std::sin(camera.pitch);
  const std::array<Place3, 3> axes = {{{cy, 0., -sy}, {-sy * sp, cp, -cy * sp}, {sy * cp, sp, cy * cp}}};
  constexpr double SCALE = 1.6;
  const Place3 off = {eye[0] - camera.eye[0], eye[1] - camera.eye[1], eye[2] - camera.eye[2]};
  const auto row = [&](size_t axis, double scale, double add) {
    std::array<float, 4> out = {};
    double w = add;
    for (size_t i = 0; i < 3; ++i) {
      out[i] = static_cast<float>(axes[axis][i] * scale);
      w += axes[axis][i] * scale * off[i];
    }
    out[3] = static_cast<float>(w);
    return out;
  };
  const double a = FAR_PLANE / (FAR_PLANE - near_plane);
  return {row(0, SCALE / aspect, 0.), row(1, SCALE, 0.), row(2, a, -near_plane * a), row(2, 1., 0.)};
}

uint16_t Half(float value) {
  uint32_t bits = 0;
  std::memcpy(&bits, &value, 4);
  const int exponent = static_cast<int>((bits >> 23) & 255) - 112;
  if (exponent <= 0) return 0;
  return static_cast<uint16_t>(((bits >> 16) & 0x8000) | (static_cast<uint32_t>(exponent) << 10) | ((bits >> 13) & 1023));
}

double FromHalf(uint16_t half) {
  if ((half & 0x7FFF) == 0) return 0.;
  return std::ldexp(1. + ((half & 1023) / 1024.), static_cast<int>((half >> 10) & 31) - 15) * ((half & 0x8000) != 0 ? -1. : 1.);
}

struct Vertex {
  std::array<uint16_t, 4> place;
  std::array<uint8_t, 4> bones;  // B8G8R8A8: z, y, x, w
  std::array<uint8_t, 4> weights;
};
static_assert(sizeof(Vertex) == 16);

constexpr uint32_t BONES = 8;
constexpr uint32_t BONE_TEXELS = BONES * 3;
constexpr uint32_t PAGE_WIDTH = 768;
constexpr uint32_t PAGE_HEIGHT = 512;
constexpr uint32_t PAGES = 2;

struct Mesh {
  std::vector<Vertex> vertices;
  std::vector<uint32_t> indices;
  ComPtr<ID3D11Buffer> vertex_buffer;
  ComPtr<ID3D11Buffer> index_buffer;
  // meshoptimizer's provoking index buffer (32 bits) and the vertices in its order, as provoking_index.hpp's table leads to them; none with a base vertex, as there.
  ComPtr<ID3D11Buffer> provoking_indices;
  ComPtr<ID3D11Buffer> provoking_vertices;
  uint32_t base_vertex = 0;
  uint32_t first_index = 0;
  uint32_t index_offset = 0;
  uint32_t vertex_offset = 0;
  bool wide = false;
  bool four_bones = false;
  bool open = false;  // no side is culled
};

ComPtr<ID3D11Buffer> MakeBuffer(const void* data, size_t bytes, UINT bind, UINT stride = 0) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(bytes), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind,
                                  .MiscFlags = (stride != 0 ? UINT{D3D11_RESOURCE_MISC_BUFFER_STRUCTURED} : 0u), .StructureByteStride = stride};
  const D3D11_SUBRESOURCE_DATA start = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  Check(device->CreateBuffer(&desc, data != nullptr ? &start : nullptr, &buffer), "buffer");
  return buffer;
}

// A lying-open or closed tube with limbs' bends: `around` x `along` quads.
Mesh MakeMesh(uint32_t seed, uint32_t around, uint32_t along) {
  Mesh mesh = {.base_vertex = (seed % 3 == 1 ? 1000u : 0u), .first_index = (seed % 2) * 30, .index_offset = (seed % 4 == 2 ? 24u : 0u),
               .vertex_offset = (seed % 5 == 3 ? 160u : 0u), .wide = seed % 4 == 3, .four_bones = seed % 3 == 2, .open = seed % 4 == 1};
  for (uint32_t j = 0; j <= along; ++j) {
    for (uint32_t i = 0; i <= around; ++i) {
      const double angle = (mesh.open ? 0.6 : 1.) * 2. * std::numbers::pi * i / around;
      const double height = 1.8 * j / along;
      const double radius = 0.22 + (0.06 * std::sin((height * 7.) + seed));
      const double bone = height / 1.8 * (BONES - 1.001);
      const auto low = static_cast<uint8_t>(bone);
      const auto share = static_cast<uint8_t>(std::lround((bone - low) * 255.));
      Vertex vertex = {.place = {Half(static_cast<float>(radius * std::cos(angle))), Half(static_cast<float>(height)), Half(static_cast<float>(radius * std::sin(angle))), 0}};
      if (mesh.four_bones) {
        // x, y, z, w: low + 1, low, 0, 7 with the weights share, 200 - share..., the last the rest.
        const auto part = static_cast<uint8_t>(share * 200 / 255);
        vertex.bones = {0, low, static_cast<uint8_t>(low + 1), BONES - 1};
        vertex.weights = {10, static_cast<uint8_t>(200 - part), part, 0};
      } else {
        vertex.bones = {static_cast<uint8_t>(low + 1), low, share, 0};
      }
      mesh.vertices.push_back(vertex);
    }
  }
  for (uint32_t j = 0; j < along; ++j) {
    for (uint32_t i = 0; i < around; ++i) {
      const uint32_t a = (j * (around + 1)) + i;
      const uint32_t b = a + around + 1;
      for (const uint32_t index : {a, b, a + 1, a + 1, b, b + 1}) mesh.indices.push_back(index);
    }
  }
  std::vector<uint8_t> vertices(mesh.vertex_offset + (size_t{mesh.base_vertex} + mesh.vertices.size()) * sizeof(Vertex), uint8_t{0x3A});
  std::memcpy(vertices.data() + mesh.vertex_offset + (size_t{mesh.base_vertex} * sizeof(Vertex)), mesh.vertices.data(), mesh.vertices.size() * sizeof(Vertex));
  const size_t index_bytes = mesh.wide ? 4 : 2;
  std::vector<uint8_t> indices(mesh.index_offset + ((mesh.first_index + mesh.indices.size()) * index_bytes));
  for (size_t i = 0; i < mesh.indices.size(); ++i) {
    std::memcpy(indices.data() + mesh.index_offset + ((mesh.first_index + i) * index_bytes), &mesh.indices[i], index_bytes);
  }
  mesh.vertex_buffer = MakeBuffer(vertices.data(), vertices.size(), D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_SHADER_RESOURCE);
  mesh.index_buffer = MakeBuffer(indices.data(), (indices.size() + 3) / 4 * 4, D3D11_BIND_INDEX_BUFFER | D3D11_BIND_SHADER_RESOURCE);
  if (mesh.base_vertex == 0) {
    std::vector<uint32_t> numbered(mesh.indices.size());
    std::vector<uint32_t> order(mesh.vertices.size() + (mesh.indices.size() / 3));
    order.resize(meshopt_generateProvokingIndexBuffer(numbered.data(), order.data(), mesh.indices.data(), mesh.indices.size(), mesh.vertices.size()));
    std::vector<Vertex> ordered(order.size());
    std::ranges::transform(order, ordered.begin(), [&](uint32_t vertex) { return mesh.vertices[vertex]; });
    mesh.provoking_indices = MakeBuffer(numbered.data(), numbered.size() * sizeof(uint32_t), D3D11_BIND_INDEX_BUFFER);
    mesh.provoking_vertices = MakeBuffer(ordered.data(), ordered.size() * sizeof(Vertex), D3D11_BIND_VERTEX_BUFFER);
  }
  return mesh;
}

struct Soldier {
  double x = 0.;
  double z = 0.;
  double heading = 0.;
  double speed = 0.;  // metres a second
  double phase = 0.;
};

struct Scene {
  std::string name;
  uint32_t width = 1920;
  uint32_t height = 1080;
  uint32_t ranks = 50;  // soldiers a side
  double spacing = 1.4;
  double near_plane = 0.5;
  Camera start;
  double turn = 0.;  // radians a frame
  double walk = 0.;  // metres a frame
  bool still = false;
  bool by_primitive = false;
  bool by_provoking = false;  // with by_primitive: numbered by the provoking index buffer where the mesh has one, as provoking_index.hpp's draws
  bool provoking_as_vertex = false;  // the control: such a draw told to the passes as numbered by its first vertex
  bool in_two = false;  // half of the draws come after the frame's first reader
  bool with_depth = false;  // SOLDIER_WITH_DEPTH: the rays' channels in the targets
  bool two_channels = false;  // with_depth: the motion's target as the player has it (R32G32_FLOAT), without the view depth's change
  bool as_the_game = false;  // the raster's sums in float32 from the map's origin, as the game's vertex shader's
  int timed = 0;  // the pixels' pass alone this many times in the last frame: Seen::milliseconds, nothing else judged
  double away = 1.;  // times the recorded battle's place (0.92 km from the origin)
  float campaign = 0.f;  // the campaign map: its figures' metre in units (frame_history.hpp campaign_figure_metre), 0: a battle
  bool in_place = false;  // nobody walks, only the bones move: a man or an animal that waits on the map
};

struct Seen {
  size_t pixels = 0;
  size_t known = 0;
  size_t checked = 0;
  size_t refused = 0;
  size_t truth_apart = 0;     // more than 1e-2 from the one in double
  size_t own_apart = 0;       // the draw's own, more than 1e-3 from the one in double
  size_t passes_apart = 0;    // the passes', the same
  double worst = 0.;
  double largest = 0.;        // the largest motion
  size_t moved = 0;           // known and not exactly 0
  size_t marks_left = 0;
  size_t depths_apart = 0;
  size_t handed_apart = 0;    // the other pixels' two values
  size_t told = 0;            // pixels told one by one
  // The rays' channels: from those in double.
  size_t further_apart = 0;   // the change of the view depth, more than 1 mm
  double worst_far = 0.;      // of it (metres)
  size_t far_apart = 0;       // the view depth, not the raster's own to the bit
  double worst_drawn = 0.;    // how far from it (metres)
  size_t normals_apart = 0;   // more than one step of its 16 bits an axis from ndirToOctUnorm32's (it cuts off, so from the exact one it is up to one more)
  double worst_normal = 0.;   // steps
  double worst_angle = 0.;    // of the normals (radians)
  size_t normals_away = 0;    // facing away from the eye
  size_t normals_lost = 0;    // one written where no triangle is known, or none where one is
  std::vector<double> milliseconds;  // Scene::timed's, sorted
};

struct Target {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11RenderTargetView> rtv;
  ComPtr<ID3D11ShaderResourceView> srv;
  ComPtr<ID3D11UnorderedAccessView> uav;
};

Target MakeTarget(uint32_t width, uint32_t height, DXGI_FORMAT format, bool access) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT,
                                     .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE | (access ? UINT{D3D11_BIND_UNORDERED_ACCESS} : 0u)};
  Target target;
  Check(device->CreateTexture2D(&desc, nullptr, &target.texture), "target");
  Check(device->CreateRenderTargetView(target.texture.Get(), nullptr, &target.rtv), "target view");
  Check(device->CreateShaderResourceView(target.texture.Get(), nullptr, &target.srv), "target view");
  if (access) Check(device->CreateUnorderedAccessView(target.texture.Get(), nullptr, &target.uav), "target view");
  return target;
}

template <typename Texel>
std::vector<Texel> ReadTarget(const Target& target) {
  D3D11_TEXTURE2D_DESC desc = {};
  target.texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  Check(device->CreateTexture2D(&desc, nullptr, &staging), "staging");
  context->CopyResource(staging.Get(), target.texture.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  Check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "map");
  std::vector<Texel> texels(size_t{desc.Width} * desc.Height);
  for (uint32_t y = 0; y < desc.Height; ++y) {
    std::memcpy(&texels[size_t{y} * desc.Width], static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), desc.Width * sizeof(Texel));
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

struct Instance {
  Rows rows = {};
  Rows past = {};
};

struct Bench {
  std::string folder;
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11PixelShader> pixel_shader;
  ComPtr<ID3D11PixelShader> depth_pixel_shader;  // the rays' channels: with its view depth
  ComPtr<ID3D11InputLayout> layout;
  std::array<ComPtr<ID3D11RasterizerState>, 2> rasterizers;  // back faces culled, none
  std::vector<uint8_t> lists;
  std::vector<uint8_t> past;
  std::vector<uint8_t> corners;
  std::vector<Mesh> meshes;

  explicit Bench(std::string from) : folder(std::move(from)) {
    const auto compile = [this](const char* name) { return Compile(ReadText(folder + name), folder + name, "cs_5_0"); };
    lists = compile("soldier_lists.cs_5_0.hlsl");
    past = compile("soldier_past.cs_5_0.hlsl");
    corners = compile("soldier_corners.cs_5_0.hlsl");
    const auto vs = Compile(DRAW_VS, "draw_vs", "vs_5_0");
    const auto ps = Compile(DRAW_PS, "draw_ps", "ps_5_0");
    Check(device->CreateVertexShader(vs.data(), vs.size(), nullptr, &vertex_shader), "vs");
    Check(device->CreatePixelShader(ps.data(), ps.size(), nullptr, &pixel_shader), "ps");
    constexpr Control IDS = {"", "float2 ids : SV_Target0; float mark : SV_Target1;", "float4 ids : SV_Target0; float2 mark : SV_Target1;"};
    constexpr Control NUMBERS = {"", "float2(number.x, number_form ? primitive_index : number.y)", "float4(number.x, number_form ? primitive_index : number.y, 0.f, 0.f)"};
    constexpr Control MARK = {"", "2.f + position.z", "float2(2.f + position.z, position.w)"};
    const auto depth_ps = Compile(DRAW_PS, "draw_ps", "ps_5_0", {&IDS, &NUMBERS, &MARK});
    Check(device->CreatePixelShader(depth_ps.data(), depth_ps.size(), nullptr, &depth_pixel_shader), "ps");
    const std::array<D3D11_INPUT_ELEMENT_DESC, 3> elements = {{{"POSITION", 0, DXGI_FORMAT_R16G16B16A16_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
                                                              {"POSITION", 1, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0},
                                                              {"POSITION", 2, DXGI_FORMAT_B8G8R8A8_UNORM, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0}}};
    Check(device->CreateInputLayout(elements.data(), 3, vs.data(), vs.size(), &layout), "layout");
    for (size_t open = 0; open < 2; ++open) {
      const D3D11_RASTERIZER_DESC desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = (open != 0 ? D3D11_CULL_NONE : D3D11_CULL_BACK), .DepthClipEnable = TRUE};
      Check(device->CreateRasterizerState(&desc, &rasterizers[open]), "rasterizer");
    }
    // More meshes than one dispatch reads (sm::MESH_BUFFERS).
    for (uint32_t mesh = 0; mesh < 21; ++mesh) meshes.push_back(MakeMesh(mesh, 14 + (mesh % 5), 20 + (mesh % 7)));
  }

  std::vector<Seen> Run(const Scene& scene, const std::vector<const Control*>& changes, uint32_t frames = 7) const;
};

Place3 Skinned(const Mesh& mesh, const Vertex& vertex, const std::vector<std::array<float, 4>>& bones, size_t base) {
  const Place3 place = {FromHalf(vertex.place[0]), FromHalf(vertex.place[1]), FromHalf(vertex.place[2])};
  // x, y, z, w of B8G8R8A8.
  constexpr std::array<size_t, 4> BYTE = {2, 1, 0, 3};
  std::array<double, 4> weights = {};
  std::array<size_t, 4> bone = {};
  for (size_t i = 0; i < 4; ++i) {
    bone[i] = vertex.bones[BYTE[i]];
    weights[i] = vertex.weights[BYTE[i]] / 255.;
  }
  if (mesh.four_bones) {
    weights[3] = 1. - weights[0] - weights[1] - weights[2];
  } else {
    const double share = vertex.bones[2] / 255.;
    bone = {bone[2], bone[1], 0, 0};
    weights = {share, 1. - share, 0., 0.};
  }
  Place3 sum = {};
  for (size_t i = 0; i < 4; ++i) {
    for (size_t row = 0; row < 3; ++row) sum[row] += weights[i] * Dot(bones[base + (bone[i] * 3) + row], place);
  }
  return sum;
}

std::vector<Seen> Bench::Run(const Scene& scene, const std::vector<const Control*>& changes, uint32_t frames) const {
  // Compiled once for each set of changes: it takes most of a run's time.
  static std::map<std::vector<const Control*>, std::array<std::vector<uint8_t>, 2>> compiled;
  auto& pixels_code = compiled[changes];
  for (size_t with_depth = 0; with_depth < 2 && pixels_code[with_depth].empty(); ++with_depth) {
    pixels_code[with_depth] = Compile((with_depth != 0 ? "#define SOLDIER_WITH_DEPTH\n" : "") + ReadText(folder + "soldier_pixels.cs_5_0.hlsl"), folder + "soldier_pixels.cs_5_0.hlsl",
                                      "cs_5_0", changes);
  }
  const bool one_channel = std::ranges::any_of(changes, [](const Control* change) { return std::string_view(change->name) == "one_channel"; });
  sm::Passes passes;
  Check(sm::MakePasses(device.Get(), {.lists = lists, .past = past, .corners = corners, .pixels = pixels_code[0], .pixels_depth = pixels_code[one_channel ? 0 : 1]}, &passes), "passes");
  sm::Records records;
  sm::BonePages pages;

  std::mt19937 random(7);
  std::uniform_real_distribution<double> unit(0., 1.);
  std::vector<Soldier> soldiers;
  for (uint32_t i = 0; i < scene.ranks * scene.ranks; ++i) {
    const double group = (i / scene.ranks) / 10 * 0.7;
    soldiers.push_back({.x = ((i % scene.ranks) - (scene.ranks / 2.)) * scene.spacing + (unit(random) * 0.2), .z = (i / scene.ranks) * scene.spacing + (unit(random) * 0.2),
                        .heading = group, .speed = (scene.in_place ? 0. : 1.2 + group), .phase = unit(random) * 6.28});
  }
  constexpr double STEP = 1. / 60.;
  const auto poses = [&](double time) {
    std::vector<std::array<float, 4>> bones(soldiers.size() * BONE_TEXELS);
    for (size_t i = 0; i < soldiers.size(); ++i) {
      for (uint32_t bone = 0; bone < BONES; ++bone) {
        const double angle = 0.35 * std::sin((time * 5.) + soldiers[i].phase + (bone * 0.7));
        const double c = std::cos(angle);
        const double s = std::sin(angle);
        const size_t at = (i * BONE_TEXELS) + (size_t{bone} * 3);
        bones[at] = {static_cast<float>(c), 0.f, static_cast<float>(s), static_cast<float>(0.05 * s)};
        bones[at + 1] = {0.f, 1.f, 0.f, static_cast<float>(0.03 * angle)};
        bones[at + 2] = {static_cast<float>(-s), 0.f, static_cast<float>(c), 0.f};
      }
    }
    return bones;
  };
  const auto rows_of = [&](size_t i, double time) {
    const Soldier& soldier = soldiers[i];
    const auto c = static_cast<float>(std::cos(soldier.heading));
    const auto s = static_cast<float>(std::sin(soldier.heading));
    return Rows{{{c, 0.f, s, static_cast<float>((-812.8 * scene.away) + soldier.x + (std::sin(soldier.heading) * soldier.speed * time))},
                 {0.f, 1.f, 0.f, 90.f},
                 {-s, 0.f, c, static_cast<float>((424.2 * scene.away) + soldier.z + (std::cos(soldier.heading) * soldier.speed * time))},
                 {static_cast<float>((i / PAGES) * BONE_TEXELS), static_cast<float>(i * BONE_TEXELS), 0.f, 0.f}}};
  };
  const auto camera_at = [&](double frame) {
    Camera camera = scene.start;
    camera.yaw += scene.turn * frame;
    camera.eye[0] += (-812.8 * scene.away) + (scene.walk * frame);
    camera.eye[1] += 90.;
    camera.eye[2] += (424.2 * scene.away);
    return camera;
  };

  const DXGI_FORMAT motion_format = (scene.with_depth && !scene.two_channels ? DXGI_FORMAT_R32G32B32A32_FLOAT : DXGI_FORMAT_R32G32_FLOAT);
  const DXGI_FORMAT depth_format = (scene.with_depth ? DXGI_FORMAT_R32G32_FLOAT : DXGI_FORMAT_R32_FLOAT);
  std::array<Target, 2> motions = {MakeTarget(scene.width, scene.height, motion_format, true), MakeTarget(scene.width, scene.height, motion_format, true)};
  std::array<Target, 2> depths = {MakeTarget(scene.width, scene.height, depth_format, true), MakeTarget(scene.width, scene.height, depth_format, true)};
  const Target normals = MakeTarget(scene.width, scene.height, DXGI_FORMAT_R32_UINT, true);
  const Target own_motion = MakeTarget(scene.width, scene.height, DXGI_FORMAT_R32G32_FLOAT, false);
  const Target truth = MakeTarget(scene.width, scene.height, DXGI_FORMAT_R32G32_UINT, false);
  const D3D11_TEXTURE2D_DESC depth_desc = {.Width = scene.width, .Height = scene.height, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_D24_UNORM_S8_UINT,
                                           .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_DEPTH_STENCIL};
  ComPtr<ID3D11Texture2D> depth_texture;
  ComPtr<ID3D11DepthStencilView> depth_view;
  Check(device->CreateTexture2D(&depth_desc, nullptr, &depth_texture), "depth");
  Check(device->CreateDepthStencilView(depth_texture.Get(), nullptr, &depth_view), "depth view");
  const D3D11_TEXTURE2D_DESC page_desc = {.Width = PAGE_WIDTH, .Height = PAGE_HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                          .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  std::array<ComPtr<ID3D11Texture2D>, PAGES> page_textures;
  for (auto& page : page_textures) Check(device->CreateTexture2D(&page_desc, nullptr, &page), "page");

  struct DrawView {
    Rows raster, now, before;
    std::array<float, 4> eye, size;
  };
  const auto view_buffer = MakeBuffer(nullptr, sizeof(DrawView), D3D11_BIND_CONSTANT_BUFFER);
  const auto draw_buffer = MakeBuffer(nullptr, 16, D3D11_BIND_CONSTANT_BUFFER);
  const size_t bone_bytes = soldiers.size() * BONE_TEXELS * 16;
  std::array<ComPtr<ID3D11Buffer>, 2> bone_buffers = {MakeBuffer(nullptr, bone_bytes, D3D11_BIND_SHADER_RESOURCE, 16), MakeBuffer(nullptr, bone_bytes, D3D11_BIND_SHADER_RESOURCE, 16)};
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> bone_views;
  for (size_t i = 0; i < 2; ++i) Check(device->CreateShaderResourceView(bone_buffers[i].Get(), nullptr, &bone_views[i]), "bones");

  std::vector<Seen> seen;
  std::vector<double> milliseconds;
  for (uint32_t frame = 1; frame <= frames; ++frame) {
    const double time = scene.still ? 1. : frame * STEP;
    const double time_before = scene.still ? 1. : (frame - 1) * STEP;
    const Camera camera = camera_at(scene.still ? 1. : frame);
    const Camera camera_before = camera_at(scene.still ? 1. : frame - 1.);
    const double aspect = double(scene.width) / scene.height;
    // Halton's first points, in pixels, as clip offsets.
    const std::array<float, 2> jitter = {static_cast<float>((((frame % 4) * 0.25) - 0.4) * 2. / scene.width), static_cast<float>((((frame % 3) / 3.) - 0.3) * 2. / scene.height)};
    ViewConstants view = {.current = CameraRows(camera, camera.eye, scene.near_plane, aspect), .previous = CameraRows(camera_before, camera.eye, scene.near_plane, aspect),
                          .times = {static_cast<float>(time_before), static_cast<float>(time), static_cast<float>(scene.width), static_cast<float>(scene.height)},
                          .game_jitter = {jitter[0], jitter[1]},
                          .eye = {static_cast<float>(camera.eye[0]), static_cast<float>(camera.eye[1]), static_cast<float>(camera.eye[2])}};
    DrawView draw_view = {.raster = view.current, .now = view.current, .before = view.previous, .eye = view.eye,
                          .size = {static_cast<float>(scene.width), static_cast<float>(scene.height)}};
    for (size_t i = 0; i < 4; ++i) {
      draw_view.raster[0][i] += jitter[0] * view.current[3][i];
      draw_view.raster[1][i] += jitter[1] * view.current[3][i];
    }
    if (scene.as_the_game) {
      draw_view.eye[3] = 1.f;
      for (auto& row : draw_view.raster) row[3] = static_cast<float>(double{row[3]} - (double{row[0]} * view.eye[0]) - (double{row[1]} * view.eye[1]) - (double{row[2]} * view.eye[2]));
    }
    context->UpdateSubresource(view_buffer.Get(), 0, nullptr, &draw_view, 0, 0);
    const auto bones = poses(time);
    const auto bones_before = poses(time_before);
    context->UpdateSubresource(bone_buffers[0].Get(), 0, nullptr, bones.data(), 0, 0);
    context->UpdateSubresource(bone_buffers[1].Get(), 0, nullptr, bones_before.data(), 0, 0);
    for (uint32_t page = 0; page < PAGES; ++page) {
      std::vector<std::array<float, 4>> texels(size_t{PAGE_WIDTH} * PAGE_HEIGHT);
      for (size_t i = page; i < soldiers.size(); i += PAGES) {
        std::copy_n(bones.begin() + static_cast<ptrdiff_t>(i * BONE_TEXELS), BONE_TEXELS, texels.begin() + static_cast<ptrdiff_t>((i / PAGES) * BONE_TEXELS));
      }
      context->UpdateSubresource(page_textures[page].Get(), 0, nullptr, texels.data(), PAGE_WIDTH * 16, 0);
      sm::NotePageWritten(page_textures[page].Get(), &pages);
    }

    // The draws: a mesh and a page each; their order turns from frame to frame, as the game's culling does it.
    std::vector<sm::Draw> draws;
    std::vector<std::vector<size_t>> who;
    std::vector<size_t> mesh_of;
    std::vector<Instance> instances;
    std::vector<size_t> record_soldiers;
    const auto turns = static_cast<uint32_t>(meshes.size() * PAGES);
    for (uint32_t turn = 0; turn < turns; ++turn) {
      const uint32_t number = (turn + (frame * 5)) % turns;
      const uint32_t page = number % PAGES;
      const size_t mesh_index = number / PAGES;
      const Mesh& mesh = meshes[mesh_index];
      std::vector<size_t> group;
      for (size_t i = page; i < soldiers.size(); i += PAGES) {
        if ((i / PAGES) % meshes.size() == mesh_index) group.push_back(i);
      }
      std::rotate(group.begin(), group.begin() + static_cast<ptrdiff_t>((frame * 7) % group.size()), group.end());
      UINT first = 0;
      Check(sm::TakeRecords(device.Get(), context.Get(), frame, static_cast<UINT>(group.size()), &records, &first), "records");
      sm::Draw draw = {.first_record = first, .records = static_cast<UINT>(group.size()), .first_index = mesh.first_index, .index_count = static_cast<UINT>(mesh.indices.size()),
                       .base_vertex = static_cast<INT>(mesh.base_vertex), .index_buffer = mesh.index_buffer, .index_offset = mesh.index_offset,
                       .index_format = (mesh.wide ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT), .vertex_buffer = mesh.vertex_buffer, .vertex_offset = mesh.vertex_offset,
                       .vertex_stride = sizeof(Vertex), .layout = {.position = 0, .bones = 8, .weights = 12}, .four_bones = mesh.four_bones,
                       .number = (scene.by_primitive && !(scene.provoking_as_vertex && mesh.provoking_indices) ? sm::NumberForm::PRIMITIVE : sm::NumberForm::VERTEX),
                       .by_geometry = scene.by_provoking && mesh.provoking_indices, .page_width = PAGE_WIDTH,
                       .cull = (mesh.open ? D3D11_CULL_NONE : D3D11_CULL_BACK), .mesh = static_cast<uint32_t>(mesh_index + 1), .material = 5};
      Check(sm::TakePage(device.Get(), context.Get(), frame, page_textures[page].Get(), DXGI_FORMAT_R32G32B32A32_FLOAT, &pages, &draw.page), "page");
      instances.resize(first + group.size());
      record_soldiers.resize(first + group.size());
      for (size_t i = 0; i < group.size(); ++i) {
        instances[first + i] = {.rows = rows_of(group[i], time), .past = rows_of(group[i], time_before)};
        record_soldiers[first + i] = group[i];
      }
      draws.push_back(draw);
      mesh_of.push_back(mesh_index);
    }
    const auto instance_buffer = MakeBuffer(instances.data(), instances.size() * sizeof(Instance), D3D11_BIND_SHADER_RESOURCE, sizeof(Instance));
    ComPtr<ID3D11ShaderResourceView> instance_view;
    Check(device->CreateShaderResourceView(instance_buffer.Get(), nullptr, &instance_view), "instances");
    std::vector<Rows> recorded(instances.size());
    std::ranges::transform(instances, recorded.begin(), [](const Instance& instance) { return instance.rows; });
    const D3D11_BOX box = {.left = 0, .top = 0, .front = 0, .right = static_cast<UINT>(recorded.size() * sizeof(Rows)), .bottom = 1, .back = 1};
    context->UpdateSubresource(records.sides[records.index].buffer.Get(), 0, &box, recorded.data(), 0, 0);

    // What was drawn before: another moving draw's motion and depth, to be handed on.
    size_t current = 0;
    constexpr std::array<float, 4> OTHER_MOTION = {3.25f, -1.5f, 0.5f, 0.f};
    constexpr std::array<float, 4> OTHER_DEPTH = {-0.75f, 8.f, 0.f, 0.f};
    constexpr std::array<UINT, 4> OTHER_NORMAL = {0x12345678u, 0u, 0u, 0u};
    constexpr std::array<float, 4> ZERO = {};
    context->ClearRenderTargetView(motions[0].rtv.Get(), OTHER_MOTION.data());
    context->ClearRenderTargetView(depths[0].rtv.Get(), OTHER_DEPTH.data());
    context->ClearUnorderedAccessViewUint(normals.uav.Get(), OTHER_NORMAL.data());
    context->ClearRenderTargetView(own_motion.rtv.Get(), ZERO.data());
    context->ClearRenderTargetView(truth.rtv.Get(), ZERO.data());
    context->ClearDepthStencilView(depth_view.Get(), D3D11_CLEAR_DEPTH, 1.f, 0);
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(scene.width), .Height = static_cast<float>(scene.height), .MaxDepth = 1.f};
    const UINT all_records = records.sides[records.index].count;
    for (size_t part = 0; part < (scene.in_two ? 2u : 1u); ++part) {
      const size_t first_draw = part * (draws.size() / 2);
      const size_t last_draw = (scene.in_two && part == 0 ? draws.size() / 2 : draws.size());
      const std::array<ID3D11RenderTargetView*, 4> targets = {motions[current].rtv.Get(), depths[current].rtv.Get(), own_motion.rtv.Get(), truth.rtv.Get()};
      context->OMSetRenderTargets(4, targets.data(), depth_view.Get());
      context->RSSetViewports(1, &viewport);
      context->IASetInputLayout(layout.Get());
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      context->VSSetShader(vertex_shader.Get(), nullptr, 0);
      context->PSSetShader((scene.with_depth ? depth_pixel_shader : pixel_shader).Get(), nullptr, 0);
      const std::array<ID3D11Buffer*, 2> constants = {view_buffer.Get(), draw_buffer.Get()};
      context->VSSetConstantBuffers(0, 2, constants.data());
      context->PSSetConstantBuffers(0, 2, constants.data());
      const std::array<ID3D11ShaderResourceView*, 3> views = {instance_view.Get(), bone_views[0].Get(), bone_views[1].Get()};
      context->VSSetShaderResources(0, 3, views.data());
      for (size_t i = first_draw; i < last_draw; ++i) {
        const Mesh& mesh = meshes[mesh_of[i]];
        const bool provoking = scene.by_provoking && mesh.provoking_indices;
        const std::array<uint32_t, 4> numbers = {draws[i].first_record, mesh.four_bones ? 1u : 0u, scene.by_primitive && !provoking ? 1u : 0u};
        context->UpdateSubresource(draw_buffer.Get(), 0, nullptr, numbers.data(), 0, 0);
        const UINT stride = sizeof(Vertex);
        const UINT offset = (provoking ? 0 : mesh.vertex_offset);
        context->IASetVertexBuffers(0, 1, (provoking ? mesh.provoking_vertices : mesh.vertex_buffer).GetAddressOf(), &stride, &offset);
        context->RSSetState(rasterizers[mesh.open ? 1 : 0].Get());
        if (provoking) {
          context->IASetIndexBuffer(mesh.provoking_indices.Get(), DXGI_FORMAT_R32_UINT, 0);
          context->DrawIndexedInstanced(draws[i].index_count, draws[i].records, 0, 0, 0);
          continue;
        }
        context->IASetIndexBuffer(mesh.index_buffer.Get(), draws[i].index_format, mesh.index_offset);
        context->DrawIndexedInstanced(draws[i].index_count, draws[i].records, draws[i].first_index, draws[i].base_vertex, 0);
      }
      context->OMSetRenderTargets(0, nullptr, nullptr);
      // The records as far as this part's draws took them.
      records.sides[records.index].count = draws[last_draw - 1].first_record + draws[last_draw - 1].records;
      const sm::FrameDraws frame_draws = {.frame = frame, .draws = std::span(draws).first(last_draw), .records = &records, .pages = &pages,
                                          .time_step = static_cast<float>(time - time_before), .campaign = std::bit_cast<uint32_t>(scene.campaign)};
      Check(sm::LookUp(device.Get(), context.Get(), frame_draws, {}, &passes), "look-up");
      const auto resolve = [&] {
        Check(sm::ResolvePixels(device.Get(), context.Get(), frame_draws, std::as_bytes(std::span(&view, 1)), {scene.width, scene.height},
                                {motions[current].srv.Get(), depths[current].srv.Get()}, {motions[current ^ 1].uav.Get(), depths[current ^ 1].uav.Get()}, &passes,
                                (scene.with_depth ? normals.uav.Get() : nullptr)),
              "pixels");
      };
      resolve();
      for (int time_at = 0; frame == frames && time_at < scene.timed; ++time_at) {
        constexpr D3D11_QUERY_DESC SPAN = {.Query = D3D11_QUERY_TIMESTAMP_DISJOINT};
        constexpr D3D11_QUERY_DESC STAMP = {.Query = D3D11_QUERY_TIMESTAMP};
        ComPtr<ID3D11Query> span;
        std::array<ComPtr<ID3D11Query>, 2> stamps;
        Check(device->CreateQuery(&SPAN, &span), "query");
        for (auto& stamp : stamps) Check(device->CreateQuery(&STAMP, &stamp), "query");
        context->Begin(span.Get());
        context->End(stamps[0].Get());
        resolve();
        context->End(stamps[1].Get());
        context->End(span.Get());
        D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock = {};
        std::array<UINT64, 2> ticks = {};
        while (context->GetData(span.Get(), &clock, sizeof(clock), 0) == S_FALSE) SwitchToThread();
        for (size_t end = 0; end < 2; ++end) {
          while (context->GetData(stamps[end].Get(), &ticks[end], sizeof(UINT64), 0) == S_FALSE) SwitchToThread();
        }
        if (clock.Disjoint == FALSE) milliseconds.push_back(static_cast<double>(ticks[1] - ticks[0]) * 1000. / static_cast<double>(clock.Frequency));
      }
      current ^= 1;
      context->ClearState();
    }
    records.sides[records.index].count = all_records;
    if (scene.timed != 0) {
      if (frame == frames) {
        std::ranges::sort(milliseconds);
        seen.push_back({.milliseconds = milliseconds});
      }
      continue;
    }

    Seen now;
    {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = 8, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
      ComPtr<ID3D11Buffer> staging;
      Check(device->CreateBuffer(&desc, nullptr, &staging), "counts");
      constexpr D3D11_BOX COUNTS = {.left = 0, .top = 0, .front = 0, .right = 8, .bottom = 1, .back = 1};
      context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, passes.checked.buffer.Get(), 0, &COUNTS);
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      Check(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped), "counts");
      now.checked = static_cast<const uint32_t*>(mapped.pData)[0];
      now.refused = static_cast<const uint32_t*>(mapped.pData)[1];
      context->Unmap(staging.Get(), 0);
    }
    if (sm::ReadChecked(context.Get(), records, true, &passes)) std::printf("       frame %u: the live check gives the geometry shader's numbers up\n", frame);
    std::vector<std::array<float, 2>> motion;
    std::vector<float> depth;
    std::vector<std::array<float, 2>> channels;  // the rays': the view depth's change and the view depth
    std::vector<uint32_t> drawn_normals;
    std::vector<float> raster_depths;  // the rays': what the draws wrote (SV_Position.w), the side the pass read
    if (scene.with_depth) {
      for (const auto& texel : ReadTarget<std::array<float, 2>>(depths[current ^ 1])) raster_depths.push_back(texel[1]);
    }
    if (scene.two_channels) {
      motion = ReadTarget<std::array<float, 2>>(motions[current]);
      for (const auto& [word, view_depth] : ReadTarget<std::array<float, 2>>(depths[current])) {
        depth.push_back(word);
        channels.push_back({OTHER_MOTION[2], view_depth});
      }
      drawn_normals = ReadTarget<uint32_t>(normals);
    } else if (scene.with_depth) {
      const auto wide_motion = ReadTarget<std::array<float, 4>>(motions[current]);
      const auto wide_depth = ReadTarget<std::array<float, 2>>(depths[current]);
      for (size_t pixel = 0; pixel < wide_motion.size(); ++pixel) {
        motion.push_back({wide_motion[pixel][0], wide_motion[pixel][1]});
        depth.push_back(wide_depth[pixel][0]);
        channels.push_back({wide_motion[pixel][2], wide_depth[pixel][1]});
      }
      drawn_normals = ReadTarget<uint32_t>(normals);
    } else {
      motion = ReadTarget<std::array<float, 2>>(motions[current]);
      depth = ReadTarget<float>(depths[current]);
    }
    const auto drawn_motion = ReadTarget<std::array<float, 2>>(own_motion);
    const auto drawn_by = ReadTarget<std::array<uint32_t, 2>>(truth);
    std::map<std::pair<uint32_t, uint32_t>, std::array<std::array<Place3, 3>, 2>> triangles;
    std::vector<size_t> draw_of(instances.size(), 0);
    for (size_t i = 0; i < draws.size(); ++i) {
      std::fill_n(draw_of.begin() + draws[i].first_record, draws[i].records, i);
    }
    for (size_t pixel = 0; pixel < motion.size(); ++pixel) {
      now.marks_left += (depth[pixel] >= 2.f || motion[pixel][0] >= 65536.f ? 1 : 0);
      if (drawn_by[pixel][0] == 0) {
        now.handed_apart += (motion[pixel][0] != OTHER_MOTION[0] || motion[pixel][1] != OTHER_MOTION[1] || depth[pixel] != OTHER_DEPTH[0]
                                     || (scene.with_depth && (channels[pixel][0] != OTHER_MOTION[2] || channels[pixel][1] != OTHER_DEPTH[1] || drawn_normals[pixel] != OTHER_NORMAL[0]))
                                 ? 1
                                 : 0);
        continue;
      }
      ++now.pixels;
      // Every one is known from the third frame on: what is not was refused, told below.
      const bool known = depth[pixel] >= 0.f;
      if (scene.with_depth) {
        now.normals_lost += (known == (drawn_normals[pixel] != OTHER_NORMAL[0]) ? 0 : 1);
        now.far_apart += (channels[pixel][1] == raster_depths[pixel] ? 0 : 1);
        now.worst_drawn = std::max(now.worst_drawn, std::fabs(double{channels[pixel][1]} - raster_depths[pixel]));
      }
      if (!known && frame < 4) continue;
      now.known += (known ? 1 : 0);
      if (frame != frames && known) continue;  // the true motion is asked of the last frame alone; who was refused is told of every one
      const uint32_t record = drawn_by[pixel][0] - 1;
      auto& corners_at = triangles.try_emplace({record, drawn_by[pixel][1]}).first->second;
      if (corners_at[0][0] == Place3{}) {
        const Mesh& mesh = meshes[mesh_of[draw_of[record]]];
        for (size_t corner = 0; corner < 3; ++corner) {
          const Vertex& vertex = mesh.vertices[mesh.indices[(size_t{drawn_by[pixel][1]} * 3) + corner]];
          for (size_t past_side = 0; past_side < 2; ++past_side) {
            const Rows& rows = past_side != 0 ? instances[record].past : instances[record].rows;
            const Place3 posed = Skinned(mesh, vertex, past_side != 0 ? bones_before : bones, record_soldiers[record] * BONE_TEXELS);
            for (size_t row = 0; row < 3; ++row) corners_at[past_side][corner][row] = Dot(rows[row], posed) - double{view.eye[row]};
          }
        }
      }
      // The pixel's weights by the three clip positions (double), then both places.
      const double x = (((pixel % scene.width) + 0.5) / scene.width * 2.) - 1. - jitter[0];
      const double y = 1. - (((pixel / scene.width) + 0.5) / scene.height * 2.) - jitter[1];
      std::array<std::array<double, 2>, 3> off = {};
      for (size_t corner = 0; corner < 3; ++corner) {
        const double w = Dot(view.current[3], corners_at[0][corner]);
        off[corner] = {Dot(view.current[0], corners_at[0][corner]) - (x * w), Dot(view.current[1], corners_at[0][corner]) - (y * w)};
      }
      const auto cross = [&](size_t a, size_t b) { return (off[a][0] * off[b][1]) - (off[a][1] * off[b][0]); };
      std::array<double, 3> weights = {cross(1, 2), cross(2, 0), cross(0, 1)};
      const double sum = weights[0] + weights[1] + weights[2];
      std::array<Place3, 2> places = {};
      for (size_t side = 0; side < 2; ++side) {
        for (size_t corner = 0; corner < 3; ++corner) {
          for (size_t row = 0; row < 3; ++row) places[side][row] += weights[corner] / sum * corners_at[side][corner][row];
        }
      }
      const auto screen = [&](const Rows& rows, const Place3& place, size_t axis) {
        return Dot(rows[axis], place) / Dot(rows[3], place) * (axis == 0 ? 0.5 * scene.width : -0.5 * scene.height);
      };
      const std::array<double, 2> true_motion = {screen(view.previous, places[1], 0) - screen(view.current, places[0], 0),
                                                 screen(view.previous, places[1], 1) - screen(view.current, places[0], 1)};
      const double truth_off = std::hypot(motion[pixel][0] - true_motion[0], motion[pixel][1] - true_motion[1]);
      if ((!known || truth_off > 1e-2) && changes.empty() && now.told++ < 6) {
        // How much of its way to the eye the triangle's plane goes over one pixel, and its place by the plane against the depth drawn.
        const auto weight = [&](double dx, double dy) {
          std::array<double, 3> at = {};
          std::array<std::array<double, 2>, 3> moved = off;
          for (size_t corner = 0; corner < 3; ++corner) {
            const double w = Dot(view.current[3], corners_at[0][corner]);
            moved[corner][0] -= dx * 2. / scene.width * w;
            moved[corner][1] += dy * 2. / scene.height * w;
          }
          const auto product = [&](size_t a, size_t b) { return (moved[a][0] * moved[b][1]) - (moved[a][1] * moved[b][0]); };
          at = {product(1, 2), product(2, 0), product(0, 1)};
          const double all = at[0] + at[1] + at[2];
          double far_off = 0.;
          for (size_t corner = 0; corner < 3; ++corner) far_off += at[corner] / all * Dot(view.current[3], corners_at[0][corner]);
          return far_off;
        };
        const double drawn_depth = std::fabs(double{depth[pixel]});
        const double a = view.current[2][2] / view.current[3][2];
        const double drawn_far = (view.current[2][3] - (a * view.current[3][3])) / (drawn_depth - a);
        std::printf("       frame %u pixel %zu,%zu %s: weights %.4f %.4f %.4f; view depth %.4f, drawn %.4f, a pixel beside it %.4f %.4f; motion %.4f %.4f, true %.4f %.4f, the draw's own %.4f %.4f\n", frame,
                    pixel % scene.width, pixel / scene.width, known ? "off" : "REFUSED", weights[0] / sum, weights[1] / sum, weights[2] / sum, weight(0., 0.), drawn_far, weight(1., 0.), weight(0., 1.),
                    motion[pixel][0], motion[pixel][1], true_motion[0], true_motion[1], drawn_motion[pixel][0], drawn_motion[pixel][1]);
      }
      if (!known) continue;
      now.truth_apart += (truth_off > 1e-2 ? 1 : 0);
      now.worst = std::max(now.worst, truth_off);
      now.passes_apart += (truth_off > 1e-3 ? 1 : 0);
      now.own_apart += (std::hypot(drawn_motion[pixel][0] - true_motion[0], drawn_motion[pixel][1] - true_motion[1]) > 1e-3 ? 1 : 0);
      now.largest = std::max(now.largest, std::hypot(true_motion[0], true_motion[1]));
      now.moved += (motion[pixel][0] != 0.f || motion[pixel][1] != 0.f ? 1 : 0);
      if (!scene.with_depth) continue;
      const double further_off = (scene.two_channels ? 0. : std::fabs(channels[pixel][0] - (Dot(view.previous[3], places[1]) - Dot(view.current[3], places[0]))));
      now.further_apart += (further_off > 1e-3 ? 1 : 0);
      now.worst_far = std::max(now.worst_far, further_off);
      Place3 normal = {};
      double length = 0.;
      for (size_t row = 0; row < 3; ++row) {
        const auto side = [&](size_t corner, size_t axis) { return corners_at[0][corner][axis] - corners_at[0][0][axis]; };
        const size_t next = (row + 1) % 3;
        const size_t last = (row + 2) % 3;
        normal[row] = (side(1, next) * side(2, last)) - (side(1, last) * side(2, next));
        length += normal[row] * normal[row];
      }
      const double to_eye = ((normal[0] * places[0][0]) + (normal[1] * places[0][1]) + (normal[2] * places[0][2]) > 0. ? -1. : 1.);
      for (double& axis : normal) axis *= to_eye / std::sqrt(length);
      // ndirToOctUnorm32 and back.
      const double share = std::fabs(normal[0]) + std::fabs(normal[1]) + std::fabs(normal[2]);
      std::array<double, 2> flat = {normal[0] / share, normal[1] / share};
      if (normal[2] < 0.) flat = {(1. - std::fabs(flat[1])) * (flat[0] >= 0. ? 1. : -1.), (1. - std::fabs(flat[0])) * (flat[1] >= 0. ? 1. : -1.)};
      std::array<double, 2> read = {};
      bool apart = false;
      for (size_t axis = 0; axis < 2; ++axis) {
        const auto steps = static_cast<double>((drawn_normals[pixel] >> (axis * 16)) & 0xFFFFu);
        const double steps_off = std::fabs(steps - std::floor(((flat[axis] * 0.5) + 0.5) * 65534.));
        apart |= steps_off > 1.;
        now.worst_normal = std::max(now.worst_normal, steps_off);
        read[axis] = (steps / 65534. * 2.) - 1.;
      }
      Place3 back = {read[0], read[1], 1. - std::fabs(read[0]) - std::fabs(read[1])};
      if (back[2] < 0.) {
        back[0] = (1. - std::fabs(read[1])) * (read[0] >= 0. ? 1. : -1.);
        back[1] = (1. - std::fabs(read[0])) * (read[1] >= 0. ? 1. : -1.);
      }
      const double sine = ((back[0] * places[0][0]) + (back[1] * places[0][1]) + (back[2] * places[0][2])) / std::hypot(back[0], back[1], back[2])
                          / std::hypot(places[0][0], places[0][1], places[0][2]);
      now.normals_apart += (apart ? 1 : 0);
      now.worst_angle = std::max(now.worst_angle, std::hypot((back[1] * normal[2]) - (back[2] * normal[1]), (back[2] * normal[0]) - (back[0] * normal[2]), (back[0] * normal[1]) - (back[1] * normal[0]))
                                                      / std::hypot(back[0], back[1], back[2]));
      now.normals_away += (sine > 1e-4 ? 1 : 0);
    }
    seen.push_back(now);
  }
  return seen;
}

// B-MOT (99.9 % within 1e-3 pixels of the true motion, as today's draw is not: printed beside it; none above 0.1), nothing refused, no
// mark left, the rest handed on; known: printed, and most of them once their velocity is.
void JudgeMotion(const Scene& scene, const std::vector<Seen>& seen) {
  const Seen& last = seen.back();
  std::printf("%s: %zu soldier pixels, known %.2f %% (frames before: %.1f, %.1f, %.1f, %.1f), largest motion %.1f px, worst %.2e px\n", scene.name.c_str(), last.pixels,
              100. * last.known / last.pixels, 100. * seen[0].known / seen[0].pixels, 100. * seen[1].known / seen[1].pixels, 100. * seen[2].known / seen[2].pixels,
              100. * seen[3].known / seen[3].pixels, last.largest, last.worst);
  Bar(seen[0].known == 0, "nobody has a last frame in the first one");
  Bar(last.pixels > 100000 && last.known > last.pixels * 9 / 10, "B-MOT: most are known after 7 frames");
  Bar(last.passes_apart * 1000 <= last.known, Say("B-MOT: %zu above 1e-3 px from the true motion (at most 0.1 %%); the draw's own motion: %zu", last.passes_apart, last.own_apart));
  Bar(last.truth_apart * 1000 <= last.known && last.worst <= 0.1, Say("B-MOT: %zu above 1e-2 px from the true motion (at most 0.1 %%), worst %.2e (0.1)", last.truth_apart, last.worst));
  size_t refused = 0;
  size_t left = 0;
  size_t handed = 0;
  for (const Seen& frame : seen) {
    refused += frame.refused;
    left += frame.marks_left;
    handed += frame.handed_apart;
  }
  Bar(refused == 0, Say("B-LIVE: %zu refused (0)", refused));
  Bar(left == 0 && handed == 0, Say("no mark left (%zu), the others' motion handed on (%zu apart)", left, handed));
  if (!scene.with_depth) return;
  Bar(last.further_apart * 1000 <= last.known && last.worst_far <= 1e-2,
      Say("CHANNELS: the view depth's change %zu more than 1 mm from the true one (at most 0.1 %%), worst %.2e m (0.01)", last.further_apart, last.worst_far));
  size_t drawn_apart = 0;
  double worst_drawn = 0.;
  for (const Seen& frame : seen) {
    drawn_apart += frame.far_apart;
    worst_drawn = std::max(worst_drawn, frame.worst_drawn);
  }
  Bar(drawn_apart == 0, Say("CHANNELS: the view depth is the raster's own: %zu apart in all frames (0), worst %.2e m", drawn_apart, worst_drawn));
  Bar(last.normals_apart * 1000 <= last.known && last.normals_away == 0 && last.normals_lost == 0,
      Say("CHANNELS: the triangle's normal: %zu more than a step from the true one (at most 0.1 %%; worst %.3f steps, %.2e rad), %zu away from the eye (0), %zu lost or where none is known (0)", last.normals_apart, last.worst_normal, last.worst_angle,
          last.normals_away, last.normals_lost));
}

}  // namespace

int main(int argc, char** argv) try {
  if (argc < 2) throw std::runtime_error("soldier_passes.exe <twattila folder> [control, first, provoking, provoking_as_vertex or price]");
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  const std::string_view name = argc > 2 ? argv[2] : "";
  std::vector<const Control*> changes;
  for (const Control& control : CONTROLS) {
    if (name == control.name) changes.push_back(&control);
  }
  const bool first = name == "first";
  const bool provoking = name == "provoking" || name == "provoking_as_vertex";
  const bool price = name == "price";
  if (!name.empty() && !first && !provoking && !price && changes.empty()) throw std::runtime_error("no such control");
  constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
  Check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, &device, nullptr, &context), "device");
  const Bench bench(std::string(argv[1]) + "\\");

  Scene battle = {.name = "battle", .start = {.eye = {0., 14., -12.}, .pitch = -0.4}, .turn = 0.004, .walk = 0.05};
  Scene by_primitive = battle;
  by_primitive.name = "battle, the triangle's own number";
  by_primitive.by_primitive = true;
  Scene near_by = {.name = "among them (2 to 5 m, a turn)", .near_plane = 0.3, .start = {.eye = {0.7, 1.5, 6.3}, .pitch = -0.05}, .turn = 0.03, .walk = 0.02};
  Scene near_primitive = near_by;
  near_primitive.name = "among them, the triangle's own number";
  near_primitive.by_primitive = true;
  Scene in_two = battle;
  in_two.name = "battle, half of the draws after the first reader";
  in_two.in_two = true;
  Scene with_depth = battle;
  with_depth.name = "battle, with the rays' channels";
  with_depth.with_depth = true;
  Scene primitive_depth = by_primitive;
  primitive_depth.name = "battle, the triangle's own number, with the rays' channels";
  primitive_depth.with_depth = true;
  Scene near_depth = near_primitive;
  near_depth.name = "among them, the triangle's own number, with the rays' channels";
  near_depth.with_depth = true;
  Scene as_drawn = primitive_depth;
  as_drawn.name = "battle, the triangle's own number, the player's pair with the view depth";
  as_drawn.two_channels = true;
  Scene still = battle;
  still.name = "nothing moves";
  still.still = true;

  Scene game_primitive = by_primitive;
  game_primitive.name = "battle, the triangle's own number, drawn as the game draws";
  game_primitive.as_the_game = true;
  Scene game_near = near_primitive;
  game_near.name = "among them, the triangle's own number, drawn as the game draws";
  game_near.as_the_game = true;
  // Where a triangle seen on its edge has its weighted corners centimetres from what was drawn.
  Scene game_near_depth = game_near;
  game_near_depth.name = "among them, the triangle's own number, drawn as the game draws, the player's pair with the view depth";
  game_near_depth.with_depth = true;
  game_near_depth.two_channels = true;
  Scene game_far = game_primitive;
  game_far.name = "battle 2 km from the map's origin seen from 100 m, drawn as the game draws";
  game_far.width = 3840;  // enough pixels of soldiers so far away for the bars
  game_far.height = 2160;
  game_far.away = 2.2;
  game_far.near_plane = 1.;
  game_far.start = {.eye = {0., 40., -95.}, .pitch = -0.3};
  Scene game_vertex = game_primitive;
  game_vertex.name = "battle, drawn as the game draws";
  game_vertex.by_primitive = false;
  Scene game_near_vertex = game_near;
  game_near_vertex.name = "among them, drawn as the game draws";
  game_near_vertex.by_primitive = false;
  Scene game_far_vertex = game_far;
  game_far_vertex.name = "battle 2 km from the map's origin seen from 100 m, the vertex number, drawn as the game draws";
  game_far_vertex.by_primitive = false;

  // The campaign map (R-2322c N3): its people and animals move their legs by last frame's bones as a battle's soldiers do, walking and waiting.
  Scene map_walk = game_primitive;
  map_walk.name = "campaign map, figures walk, drawn as the game draws";
  map_walk.campaign = 1.f;
  Scene map_wait = map_walk;
  map_wait.name = "campaign map, figures wait, only their bones move, drawn as the game draws";
  map_wait.in_place = true;

  // "price", not judged: the pixels' pass at 4K with and without what the live check says of a triangle on its edge, in turn.
  if (price) {
    for (const Scene* of : {&near_primitive, &near_by, &by_primitive, &battle}) {
      Scene scene = *of;
      scene.width = 3840;
      scene.height = 2160;
      scene.timed = 60;
      for (int round = 0; round < 3; ++round) {
        for (const bool with_lines : {false, true}) {
          const auto times = bench.Run(scene, (with_lines ? std::vector<const Control*>{} : std::vector<const Control*>{&NO_MOVED, &NO_EDGE}), 5).back().milliseconds;
          if (times.empty()) throw std::runtime_error("no time");
          std::printf("PRICE %s, %s: %.4f ms (%.4f to %.4f, least %.4f, %zu)\n", scene.name.c_str(), with_lines ? "with the lines" : "without", times[times.size() / 2], times[times.size() / 4],
                      times[times.size() * 3 / 4], times.front(), times.size());
        }
      }
    }
    return 0;
  }
  // "first": the first second after a start and a pair's first draw with SV_PrimitiveID there too (SoldierNumber=first), so those that draw with the
  // vertex number above draw with the triangle's own, their bars unchanged.
  // "provoking": every scene numbered by meshoptimizer's provoking index buffer (R-2718), but for the meshes with a base vertex.
  if (first || provoking) {
    for (Scene* scene : {&battle, &near_by, &in_two, &with_depth, &game_vertex, &game_near_vertex, &game_far_vertex}) scene->by_primitive = true;
  }
  if (provoking) {
    for (Scene* scene : {&battle, &by_primitive, &near_by, &near_primitive, &in_two, &with_depth, &primitive_depth, &near_depth, &as_drawn, &game_primitive, &game_near, &game_near_depth, &game_far, &game_vertex, &game_near_vertex,
                         &game_far_vertex, &map_walk, &map_wait}) {
      scene->by_primitive = true;
      scene->by_provoking = true;
      scene->provoking_as_vertex = name == "provoking_as_vertex";
    }
  }
  for (const Scene& scene : {battle, by_primitive, near_by, near_primitive, in_two, with_depth, primitive_depth, near_depth, as_drawn, game_primitive, game_near, game_near_depth, game_far, game_vertex, game_near_vertex, game_far_vertex, map_walk, map_wait}) JudgeMotion(scene, bench.Run(scene, changes));
  const Seen rest = bench.Run(still, changes, 4).back();
  std::printf("%s: %zu soldier pixels, known %zu\n", still.name.c_str(), rest.pixels, rest.known);
  Bar(rest.known > rest.pixels * 9 / 10 && rest.moved == 0, Say("B-ZERO: %zu of the known are not exactly 0 (0)", rest.moved));

  // What the live check is for.
  auto with = changes;
  with.push_back(&RECORD_MOVED);
  const Seen record = bench.Run(by_primitive, with, 5).back();
  Bar(record.checked != 0 && record.refused * 100 >= record.checked * 99, Say("B-LIVE: another record: %zu of %zu refused (99 %%)", record.refused, record.checked));
  with.back() = &TRIANGLE_MOVED;
  const Seen triangle = bench.Run(by_primitive, with, 5).back();
  Bar(triangle.checked != 0 && triangle.refused * 2 >= triangle.checked, Say("B-LIVE: another triangle: %zu of %zu refused (50 %%)", triangle.refused, triangle.checked));
  with.back() = &ONE_PLACE;
  const Seen point = bench.Run(by_primitive, with, 5).back();
  Bar(point.checked != 0 && point.refused * 100 >= point.checked * 99, Say("B-LIVE: all corners one vertex: %zu of %zu refused (99 %%)", point.refused, point.checked));

  std::printf("SOLDIER PASSES%s%s: %s\n", name.empty() ? "" : " with ", std::string(name).c_str(), failures == 0 ? "PASS" : "FAIL");
  return failures == 0 ? 0 : 1;
} catch (const std::exception& error) {
  std::printf("SOLDIER PASSES: broken off, %s\n", error.what());
  return 2;
}
