// The rays' captures of draws the shared capture code needed a new path for (src/games/twattila/rt_core.hpp), on the GPU against
// the games' dumped bytes.
// The sprite soldiers (SceneShader::capture_geometry_shader): the imposter vertex shader (vs40_main_gs) streamed out through its
// game's gs_main and through twattila/rt_capture_imposter_gs (the header the add-ons embed), per game:
//   Warhammer 381E079E + 12D3A4BC (shader model 4.0) and 883D12E7 + D6954DFC (4.1), Troy 370A7440 + DC05F551, Warhammer II
//   370A7440 + 29E8BDF7, Pharaoh 370A7440 + 27A16995.
// 256 soldiers, half standing, half flat (v1.w below 0), random cards and atlas cells (some wrapping). The camera 1000 km away
// level with them along a direction, rt_sun's texel 0 that direction: the game turns each card to the camera, the capture to
// the sun, so they must match.
// A. every corner's world position (the game's TEXCOORD2.xyz) within 2e-4 m of the capture's, in the strip's order;
// U. every corner's UV (the game's TEXCOORD1.xy) as the capture's two halves (rt_capture.hlsli RtWorldUv) within a half's step;
// N. the capture writes 2 triangles a soldier (its SO statistics): the count rt_core assumes (6 corners a point);
// C. CONTROL: the camera turned 90 degrees from the sun: corners differ by more than 0.1 m.
// T. The tessellated rigid objects (SceneShader::patch_triangles, Rarer Objects in the Rays), as test/tw_attila_builds' 9AEE504E:
//   Warhammer E168387B (HS F04A8DF4, DS 7C266A97) through F6DBA4F4's capture and rows, Warhammer II 4CC2D68F (HS EB3218C8, DS
//   C92A2D5F) through 16AFAF14's, Warhammer III D5D2905E and 958EC025 (HS FE7929BE, DS 187E9195, its world at the domain shader's
//   TEXCOORD1) through its rt_capture_rigid and rt_rows_rigid, Rome II E51A2D2A (HS E2BF92FC, DS A13A267D) through F343950E's
//   (the add-ons' built shaders; Rome II's from build32); 64 patches of 3, each its placement:
//   T1 the capture's TEXCOORD0 (a triangle list, no hull or domain shader) is the game vertex shader's world position (its
//      TEXCOORD0) bit for bit, w 1;
//   T2 the rows shader's TEXCOORD0-2 are POSITION1-3 bit for bit;
//   T3 the game's chain (Tessellation 4, displacement 0.1) with the camera 17 km away (past 20 m: no tessellation, the
//      displacement faded out) streams out the capture's triangles, patch for patch, their corners bit for bit;
//   T4 CONTROL: the camera among the patches (under 5 m: Tessellation 4, the displacement in full): the chain's triangles leave
//      the capture's plane, by at most the displacement.
// G. Rome II's tessellated terrain (rigidterrain vs50_geom B1C7E29F, HS BE9FC167, DS 93979D65: Phong tessellation, the factor
//   the CPU's POSITION4.x, 1 where the ground is flat) through 83AB3AFC's capture, 64 patches of 3 on a random height map on both
//   sides of height 0. The game's vertex shader draws the ground 9 cm away from height 0 from 20 to 30 m off the camera; the
//   capture is the lower of the two heights the game draws a place at, whatever the camera (tw_warhammer_shaders part 37's rule):
//   G1 the capture's TEXCOORD0, from over the patches and from 42 m, is the lower of the game vertex shader's world positions (its
//      TEXCOORD1) from there, bit for bit, w 1; at least 8 corners above height 0 and 8 below;
//   G2 the lower of the game's two chains at factor 1 streams out the capture's triangles, patch for patch, each corner within 1e-6
//      (the domain shader's 0.2 / 0.8 Phong blend at a corner; it moves no height by the camera);
//   G3 CONTROL: at factor 4 with the corners' normals apart the chain's triangles leave the plane of the game's own corners.
//   Then every ground row of Rome II's and Thrones' add-ons (addon.cpp SCENE_SHADERS' rt_capture_terrain_*: 7 and 8), 256 random
//   vertices each against its game's bytes (CheckGrounds):
//   the capture from over the vertices and from 42 m within 1e-5 of the lower of the game's two heights, x and z the game's, w 1;
//   the game's push is 9 cm x saturate((distance - 20) / 10) away from height 0 (from 25 m, within 1e-5); CONTROL its ground from
//   42 m lies 9 cm over ours above height 0;
//   PLANTED, the capture's source compiled here: as written nothing is off; the push below height 0 left out, doubled and of the wrong
//   sign: each vertex below height 0 is off, from both places; the push by the camera (as before R-2455): each vertex from one of them.
// B. Batched Unit Capture (twattila/rt_core.hpp: Capture's batched draws, FlushBatch), Attila's units: main 5F9CD405 (shader model 3)
//   and A691CFF4 (4.1), dismember DAC80ECC / EA1AEB0E, 4 bones 0ECFE74C / 372628AB, 4 bones dismember C2AA8FDA / 31B66A15 with their
//   capture versions rt_capture_unit_* (build32's twattila.include\embed): 3 draws as the game draws them (VB0 stride 28:
//   POSITION0 R16G16B16A16_FLOAT, POSITION1-5 R8G8B8A8_UNORM but POSITION3 R16G16_FLOAT; the 4-bone ones' stride 32, POSITION0-6,
//   their R16G16_FLOAT POSITION4: the formats level B, from the shaders' float2 input and the main units'; VB1 stride 120 an
//   instance: TEXCOORD0-6 R32G32B32A32_FLOAT, TEXCOORD7 R32G32_FLOAT; the input layout made for the game's shader), each through its
//   mesh's remap indices as points, its own base vertex and first instance, two animation textures 512 wide, the second draw's place
//   in `captured` 100 texels past the first's end, the third's right after the second's:
//   B1 the batched corners (rt_batch_unit_mesh + rt_batch_unit_rows, the 4-bone ones' rt_batch_unit_4_bones_mesh + _rows, streamed
//      at the draws, the family's rt_batch_unit_* compute over them in FlushBatch's runs, copied into `captured`) are the per-draw
//      stream output's bit for bit, w 1;
//   B2 the second draw marked stale, and the third drawn with a width of 256 at b2: their corners NaN, the first's still bit for bit;
//   B3 CONTROL: the first draw's animation texture written again after the draws, before the flush: its corners differ.
// V. What the game cuts off a soldier (rt_capture.hlsli RtSevered, R-2939), the dismember units' rows of B: a third of their men have a
//   list (TEXCOORD5.x its place, .y the limit), a number a bone in the animation texture (0, 100, between and below), the rest none:
//   V1 every corner's fourth number is the game's value less its limit, worked out here (each bone's number clamped to 0..1, mixed by
//      the corner's weights), within 1e-6; a whole man's is 1; B1 holds the batch to the same bits;
//   V2 the cut-out capture's mark (RT_SEVERED_UV) stands on exactly the cut corners, on no whole man's, whose UVs hold NaNs, one of them
//      the mark's own halves, and infinities; its places are the capture's;
//   V3 with RAYS_CAPTURES_PARENT=<a tree before RT_SEVERED>: the whole men's corners are its capture's bit for bit;
//   F1 PLANTED, the clamp left out, and W1 PLANTED, the rows without their fourth number: V1 and B1 fail.
// S. The 64-bit port's IA slot 15 under the 4-bone units' captures and batch (RT only; object_motion's redraws not
//   here): Sol's backend feeds a shader input its game's vertex description lacks from slot 15 (an element
//   R32G32B32A32_FLOAT at offset 0, as for a float input; a 64-byte zero buffer bound with stride 0 at device creation:
//   attila64 1.3.28 loader dx11_device.inc:254-261, bound at :260, its dx_make_layout :1193-1218; MIT). Only that
//   element is Sol's: the description's others keep B's offsets and formats (Sol packs them and reads the 4-byte ones
//   as BGRA: the same values for every shader here). Our capture, our cut-out capture (clipping draws, never batched:
//   rt_core.hpp Capture's !cut_out) and the batch's mesh / rows stream output draw through that IA. Per description
//   (each of POSITION0-6 the one it lacks, then none), B's 3 draws:
//   S1 the capture, the cut-out capture and the batch (mesh + rows stream output, FlushBatch's compute) with the zero
//      buffer are their reference bit for bit: their per-draw stream output (the batch: the capture's) through the
//      whole layout, the lacked element's bytes zeroed; each reference holds a non-zero word;
//   S2 CONTROL: slot 15 a buffer of ones changes a path's corners exactly when its input signature reads the element
//      (the batch: the mesh's or the rows'; "unread": no slot-15 dependence, not a failure; no element: none read).
// K. Rome II's cut-out captures: the UV the alpha tests read, as the game's vertex shaders write it (CheckCutOuts).
// L. Rome II's, Attila's and Thrones' cut-out pixel shaders (each add-on's unit table, Rome II's rigid shadow alpha test):
//    their cut-offs (CheckCutOutAlphaTests).
// tests.exe <dump root: the folder holding dump_shader_<game>_pack\cso> <build root: the folder holding <game>.include\embed>
//           <build32 root: the same for the 32-bit games> <tree root> [<cut folders: ';' list of .cso folders, the
//           shaders no dump holds (blood.pack)>]
// RAYS_CAPTURES_PARTS=<letters> (A sprites, T tessellated, G terrain, K cut-out captures, L alpha tests, B batched units and
// S): those parts alone (default all).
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
#include <cstdlib>
#include <cstring>
#include <format>
#include <fstream>
#include <iterator>
#include <random>
#include <regex>
#include <span>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

#include "../part_names.hpp"
#include "../tw_device.hpp"

#include "../../src/games/twattila/dlaa_helper/rt_corner_places.h"
#include "../../src/games/twattila/rt_capture_imposter_gs.h"

static ID3D11Device* device = nullptr;
static ID3D11DeviceContext* context = nullptr;
constexpr UINT SOLDIERS = 256;
constexpr UINT PATCHES = 64;

static std::vector<uint8_t> Load(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// rt_capture.hlsli's RtHalfBits.
static uint32_t HalfBits(float value) {
  const uint32_t bits = std::bit_cast<uint32_t>(value);
  const uint32_t sign = (bits >> 16) & 0x8000u;
  const int exponent = static_cast<int>((bits >> 23) & 0xFFu) - 112;
  if (exponent <= 0) return sign;
  if (exponent >= 31) return sign | 0x7C00u;
  return sign | (static_cast<uint32_t>(exponent) << 10) | ((bits >> 13) & 0x3FFu);
}

static float HalfValue(uint32_t half) {
  const float magnitude = ((half & 0x7C00u) == 0u) ? 0.f : std::ldexp(1.f + static_cast<float>(half & 0x3FFu) / 1024.f, static_cast<int>((half >> 10) & 0x1Fu) - 15);
  return ((half & 0x8000u) != 0u) ? -magnitude : magnitude;
}

static ID3D11Buffer* MakeConstants(std::span<const float> values) {
  const D3D11_BUFFER_DESC desc = {UINT(values.size() * 4), D3D11_USAGE_IMMUTABLE, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0};
  const D3D11_SUBRESOURCE_DATA data = {values.data(), 0, 0};
  ID3D11Buffer* buffer = nullptr;
  device->CreateBuffer(&desc, &data, &buffer);
  return buffer;
}

// One draw of `vertices` (a float4 an input of the vertex shader's input signature, system values left out) through stream
// output, nothing rasterized: the vertex shader, then the game's tessellation (hs and ds) or a geometry shader (gs) when given;
// the last stage's `semantic` / `index` (`components` floats a vertex), as many as it wrote.
struct Draw {
  const std::vector<uint8_t>* vs;
  std::span<const uint8_t> gs = {};
  const std::vector<uint8_t>* hs = nullptr;
  const std::vector<uint8_t>* ds = nullptr;
  D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_POINTLIST;
  std::array<ID3D11Buffer*, 3> vs_constants = {};  // b0-b2 (b0 the geometry shader's too)
  std::array<ID3D11Buffer*, 2> tessellation_constants = {};  // the hull and domain shaders' b0-b1
  ID3D11ShaderResourceView* gs_view = nullptr;
  ID3D11ShaderResourceView* ds_view = nullptr;
  ID3D11SamplerState* ds_sampler = nullptr;
  // Bytes a vertex of `vertices` (0: a float4 an input of this vertex shader): the game shader's, when this one reads a first part
  // of its inputs (the tessellated games' capture and rows shaders).
  UINT stride = 0;
  ID3D11ShaderResourceView* vs_view = nullptr;
  ID3D11SamplerState* vs_sampler = nullptr;
};

struct Streamed {
  std::vector<float> values;  // `components` floats a vertex
  uint64_t primitives = 0;    // the SO statistics' NumPrimitivesWritten
};

static Streamed StreamOut(const Draw& draw, const std::vector<float>& vertices, const char* semantic, UINT index, BYTE components) {
  Streamed out;
  ID3D11ShaderReflection* reflection = nullptr;
  if (FAILED(D3DReflect(draw.vs->data(), draw.vs->size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(&reflection)))) return out;
  D3D11_SHADER_DESC desc = {};
  reflection->GetDesc(&desc);
  std::vector<D3D11_INPUT_ELEMENT_DESC> elements;
  for (UINT i = 0; i < desc.InputParameters; ++i) {
    D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
    reflection->GetInputParameterDesc(i, &parameter);
    if (parameter.SystemValueType != D3D_NAME_UNDEFINED) continue;
    elements.push_back({parameter.SemanticName, parameter.SemanticIndex, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, UINT(elements.size() * 16), D3D11_INPUT_PER_VERTEX_DATA, 0});
  }
  const UINT stride = (draw.stride != 0) ? draw.stride : UINT(elements.size() * 16);
  const UINT count = UINT(vertices.size() * 4 / stride);
  const std::span<const uint8_t> last = !draw.gs.empty() ? draw.gs : std::span<const uint8_t>(draw.ds != nullptr ? *draw.ds : *draw.vs);
  const D3D11_SO_DECLARATION_ENTRY entry = {0, semantic, index, 0, components, 0};
  const UINT out_stride = components * 4u;
  const UINT room = count * 64;  // a tessellated patch's vertices
  const D3D11_BUFFER_DESC vertex_desc = {UINT(vertices.size() * 4), D3D11_USAGE_IMMUTABLE, D3D11_BIND_VERTEX_BUFFER, 0, 0, 0};
  const D3D11_SUBRESOURCE_DATA vertex_data = {vertices.data(), 0, 0};
  const D3D11_BUFFER_DESC out_desc = {room * out_stride, D3D11_USAGE_DEFAULT, D3D11_BIND_STREAM_OUTPUT, 0, 0, 0};
  const D3D11_BUFFER_DESC read_desc = {room * out_stride, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
  const D3D11_QUERY_DESC query_desc = {D3D11_QUERY_SO_STATISTICS, 0};
  ID3D11InputLayout* layout = nullptr;
  ID3D11Buffer* vertex_buffer = nullptr;
  ID3D11VertexShader* vs = nullptr;
  ID3D11HullShader* hs = nullptr;
  ID3D11DomainShader* ds = nullptr;
  ID3D11GeometryShader* gs = nullptr;
  ID3D11Buffer* output = nullptr;
  ID3D11Buffer* read = nullptr;
  ID3D11Query* query = nullptr;
  const bool made = SUCCEEDED(device->CreateInputLayout(elements.data(), UINT(elements.size()), draw.vs->data(), draw.vs->size(), &layout))
                    && SUCCEEDED(device->CreateBuffer(&vertex_desc, &vertex_data, &vertex_buffer))
                    && SUCCEEDED(device->CreateVertexShader(draw.vs->data(), draw.vs->size(), nullptr, &vs))
                    && (draw.hs == nullptr || SUCCEEDED(device->CreateHullShader(draw.hs->data(), draw.hs->size(), nullptr, &hs)))
                    && (draw.ds == nullptr || SUCCEEDED(device->CreateDomainShader(draw.ds->data(), draw.ds->size(), nullptr, &ds)))
                    && SUCCEEDED(device->CreateGeometryShaderWithStreamOutput(last.data(), last.size(), &entry, 1, &out_stride, 1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr, &gs))
                    && SUCCEEDED(device->CreateBuffer(&out_desc, nullptr, &output)) && SUCCEEDED(device->CreateBuffer(&read_desc, nullptr, &read))
                    && SUCCEEDED(device->CreateQuery(&query_desc, &query));
  if (made) {
    const UINT offset = 0;
    context->IASetInputLayout(layout);
    context->IASetVertexBuffers(0, 1, &vertex_buffer, &stride, &offset);
    context->IASetPrimitiveTopology(draw.topology);
    context->VSSetShader(vs, nullptr, 0);
    context->HSSetShader(hs, nullptr, 0);
    context->DSSetShader(ds, nullptr, 0);
    context->GSSetShader(gs, nullptr, 0);
    context->PSSetShader(nullptr, nullptr, 0);
    context->VSSetConstantBuffers(0, 3, draw.vs_constants.data());
    context->GSSetConstantBuffers(0, 1, draw.vs_constants.data());
    context->HSSetConstantBuffers(0, 2, draw.tessellation_constants.data());
    context->DSSetConstantBuffers(0, 2, draw.tessellation_constants.data());
    context->GSSetShaderResources(0, 1, &draw.gs_view);
    context->DSSetShaderResources(0, 1, &draw.ds_view);
    context->DSSetSamplers(0, 1, &draw.ds_sampler);
    context->VSSetShaderResources(0, 1, &draw.vs_view);
    context->VSSetSamplers(0, 1, &draw.vs_sampler);
    context->SOSetTargets(1, &output, &offset);
    context->Begin(query);
    context->Draw(count, 0);
    context->End(query);
    context->SOSetTargets(0, nullptr, nullptr);
    context->HSSetShader(nullptr, nullptr, 0);
    context->DSSetShader(nullptr, nullptr, 0);
    context->GSSetShader(nullptr, nullptr, 0);
    D3D11_QUERY_DATA_SO_STATISTICS statistics = {};
    while (context->GetData(query, &statistics, sizeof(statistics), 0) == S_FALSE) {
    }
    out.primitives = statistics.NumPrimitivesWritten;
    // A point list streamed by the vertex shader alone writes points, anything else triangles.
    const UINT corners = (draw.topology == D3D11_PRIMITIVE_TOPOLOGY_POINTLIST && draw.gs.empty()) ? 1u : 3u;
    const UINT written = UINT(std::min<UINT64>(statistics.NumPrimitivesWritten * corners, room));
    context->CopyResource(read, output);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(context->Map(read, 0, D3D11_MAP_READ, 0, &mapped))) {
      const auto* floats = static_cast<const float*>(mapped.pData);
      out.values.assign(floats, floats + (size_t(written) * components));
      context->Unmap(read, 0);
    }
  } else {
    std::printf("  could not make the stream output (%s %u)\n", semantic, index);
  }
  for (IUnknown* object : std::initializer_list<IUnknown*>{layout, vertex_buffer, vs, hs, ds, gs, output, read, query, reflection}) {
    if (object != nullptr) object->Release();
  }
  return out;
}

static std::mt19937 rng(7);
static float Range(float lo, float hi) { return std::uniform_real_distribution<float>(lo, hi)(rng); }

// camera b0: camera_position c0, view_projection c9-c12 identity (the soldiers: only TEXCOORD2 / TEXCOORD1 are compared), the rest
// 0 (c3 too: the hull shaders cull no patch with a NaN direction); 48 registers, Warhammer II's.
static ID3D11Buffer* MakeCamera(const std::array<float, 3>& position) {
  std::array<float, 48 * 4> constants = {};
  std::copy(position.begin(), position.end(), constants.begin());
  for (int row = 0; row < 4; ++row) constants[((9 + row) * 4) + row] = 1.f;
  return MakeConstants(constants);
}

static bool SameBits(const float* a, const float* b, size_t count) { return std::memcmp(a, b, count * 4) == 0; }

// T for one game (see the top).
struct TessellatedGame {
  const char* game;
  const char* pack;
  const char* vs;
  const char* hs;
  const char* ds;
  const char* capture;  // the add-on's built shaders (<game>.include\embed)
  const char* rows;
  UINT factor;          // rigid_config_PS: g_tesselation_factor's float, g_tesselation_displacement_scale the next
  UINT chain_world = 0;       // the domain shader's TEXCOORD holding the world position (w 1)
  bool config_at_b1 = false;  // the vertex shader's rigid_config_PS at b1, wind_VS at b2 (Rome II); false: the wind at b1
};

static bool CheckTessellated(const TessellatedGame& game, const std::string& dump_root, const std::string& build_root) {
  const std::string dump = dump_root + "\\dump_shader_" + game.pack + "_pack\\cso\\";
  const std::string built = build_root + "\\" + game.pack + ".include\\embed\\";
  const auto vs = Load(dump + game.vs + ".cso");
  const auto hs = Load(dump + game.hs + ".cso");
  const auto ds = Load(dump + game.ds + ".cso");
  const auto capture = Load(built + game.capture + ".cso");
  const auto rows = Load(built + game.rows + ".cso");
  std::printf("T %s: vs %s, hs %s, ds %s; %s, %s (%u patches)\n", game.game, game.vs, game.hs, game.ds, game.capture, game.rows, PATCHES);
  if (vs.empty() || hs.empty() || ds.empty() || capture.empty() || rows.empty()) {
    std::printf("  MISSING a shader's bytes\n");
    return false;
  }
  // The game vertex shader's inputs: POSITION0, TEXCOORD0, NORMAL0-2, COLOR0, POSITION1-6 (Rome II: 12), POSITION7 (Warhammer,
  // Warhammer II: 13), then POSITION8-9 (Warhammer III: 15) and the last rows POSITION10-12 (its 958EC025: 18); system values
  // left out. POSITION0 and the rows small (the world within 1.25 m of the origin), each patch its placement.
  UINT inputs = 0;
  ID3D11ShaderReflection* reflection = nullptr;
  if (SUCCEEDED(D3DReflect(vs.data(), vs.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(&reflection)))) {
    D3D11_SHADER_DESC desc = {};
    reflection->GetDesc(&desc);
    for (UINT i = 0; i < desc.InputParameters; ++i) {
      D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
      reflection->GetInputParameterDesc(i, &parameter);
      inputs += (parameter.SystemValueType == D3D_NAME_UNDEFINED) ? 1u : 0u;
    }
    reflection->Release();
  }
  const UINT stride = inputs * 16;
  std::vector<float> vertices;
  for (UINT patch = 0; patch < PATCHES; ++patch) {
    std::array<std::array<float, 4>, 3> placement = {};
    for (auto& row : placement) row = {Range(-0.5f, 0.5f), Range(-0.5f, 0.5f), Range(-0.5f, 0.5f), Range(-0.5f, 0.5f)};
    for (int corner = 0; corner < 3; ++corner) {
      for (UINT input = 0; input < inputs; ++input) {
        if (input == 0) {
          vertices.insert(vertices.end(), {Range(-0.5f, 0.5f), Range(-0.5f, 0.5f), Range(-0.5f, 0.5f), 1.f});
        } else if (input >= 6 && input <= 8) {
          vertices.insert(vertices.end(), placement[input - 6].begin(), placement[input - 6].end());
        } else {
          vertices.insert(vertices.end(), {Range(0.f, 1.f), Range(0.f, 1.f), Range(0.f, 1.f), Range(0.f, 1.f)});
        }
      }
    }
  }
  // rigid_config_PS: Tessellation 4, displacement 0.1, g_pixel_selection_active 0; the wind 0.
  std::array<float, 5 * 4> config_values = {};
  config_values[game.factor] = 4.f;
  config_values[game.factor + 1] = 0.1f;
  const std::array<float, 2 * 4> no_wind = {};
  ID3D11Buffer* config = MakeConstants(config_values);
  ID3D11Buffer* wind = MakeConstants(no_wind);
  ID3D11Buffer* far_camera = MakeCamera({1e4f, 1e4f, 1e4f});
  ID3D11Buffer* near_camera = MakeCamera({0.f, 0.f, 0.f});
  std::array<float, 16 * 16 * 4> texels = {};
  for (float& texel : texels) texel = Range(0.f, 1.f);
  const D3D11_TEXTURE2D_DESC texture_desc = {16, 16, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
  const D3D11_SUBRESOURCE_DATA texture_data = {texels.data(), 16 * 16, 0};
  ID3D11Texture2D* texture = nullptr;
  ID3D11ShaderResourceView* displacement = nullptr;
  device->CreateTexture2D(&texture_desc, &texture_data, &texture);
  device->CreateShaderResourceView(texture, nullptr, &displacement);
  const D3D11_SAMPLER_DESC sampler_desc = {D3D11_FILTER_MIN_MAG_MIP_LINEAR, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP, D3D11_TEXTURE_ADDRESS_WRAP,
                                           0.f, 1, D3D11_COMPARISON_NEVER, {0.f, 0.f, 0.f, 0.f}, 0.f, D3D11_FLOAT32_MAX};
  ID3D11SamplerState* sampler = nullptr;
  device->CreateSamplerState(&sampler_desc, &sampler);

  const std::array<ID3D11Buffer*, 3> vs_constants = game.config_at_b1 ? std::array<ID3D11Buffer*, 3>{far_camera, config, wind}
                                                                      : std::array<ID3D11Buffer*, 3>{far_camera, wind, config};
  const auto captured =
      StreamOut({.vs = &capture, .topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, .vs_constants = vs_constants, .stride = stride}, vertices, "TEXCOORD", 0, 4).values;
  // The game's TEXCOORD0 is its xyz.
  const auto world = StreamOut({.vs = &vs, .topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, .vs_constants = vs_constants}, vertices, "TEXCOORD", 0, 3).values;
  uint64_t t1_differ = 0;
  uint64_t t1_w = 0;
  const bool t1_sizes = captured.size() == PATCHES * 12 && world.size() == PATCHES * 9;
  for (size_t v = 0; t1_sizes && v < PATCHES * 3; ++v) {
    t1_differ += SameBits(&captured[v * 4], &world[v * 3], 3) ? 0 : 1;
    t1_w += captured[(v * 4) + 3] == 1.f ? 0 : 1;
  }
  const bool t1 = t1_sizes && t1_differ == 0 && t1_w == 0;
  std::printf("  T1 capture vs the game's world position: %zu / %zu vertices, %llu differ, %llu w not 1 (0, 0)\n", captured.size() / 4, world.size() / 3,
              (unsigned long long)t1_differ, (unsigned long long)t1_w);
  uint64_t t2_differ = 0;
  for (UINT row = 0; row < 3; ++row) {
    const auto rows_out = StreamOut({.vs = &rows, .vs_constants = vs_constants, .stride = stride}, vertices, "TEXCOORD", row, 4).values;
    for (size_t v = 0; v < PATCHES * 3; ++v) {
      t2_differ += (rows_out.size() == PATCHES * 12 && SameBits(&rows_out[v * 4], &vertices[((v * inputs) + 6 + row) * 4], 4)) ? 0 : 1;
    }
  }
  const bool t2 = t2_differ == 0;
  std::printf("  T2 rows vs POSITION1-3: %llu of %u differ (0)\n", (unsigned long long)t2_differ, PATCHES * 9);
  Draw chain = {.vs = &vs, .hs = &hs, .ds = &ds, .topology = D3D11_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST, .vs_constants = vs_constants,
                .tessellation_constants = {far_camera, config}, .ds_view = displacement, .ds_sampler = sampler};
  // The domain shader's world position, w 1.
  const auto far_chain = StreamOut(chain, vertices, "TEXCOORD", game.chain_world, 4).values;
  // Corner order within a triangle is the tessellator's: compared as sets.
  const auto sorted = [](const float* triangle) {
    std::array<std::array<uint32_t, 4>, 3> corners = {};
    for (int c = 0; c < 3; ++c) std::memcpy(corners[c].data(), triangle + (c * 4), 16);
    std::sort(corners.begin(), corners.end());
    return corners;
  };
  uint64_t t3_differ = 0;
  for (UINT patch = 0; patch < PATCHES && far_chain.size() == captured.size(); ++patch) {
    t3_differ += sorted(&far_chain[patch * 12]) == sorted(&captured[patch * 12]) ? 0 : 1;
  }
  const bool t3 = !captured.empty() && far_chain.size() == captured.size() && t3_differ == 0;
  std::printf("  T3 the game's chain 17 km away: %zu triangles (%u), %llu differ from the capture's (0)\n", far_chain.size() / 12, PATCHES,
              (unsigned long long)t3_differ);
  chain.vs_constants[0] = near_camera;
  chain.tessellation_constants[0] = near_camera;
  const auto near_chain = StreamOut(chain, vertices, "TEXCOORD", game.chain_world, 4).values;
  const size_t per_patch = near_chain.size() / 12 / PATCHES;
  double largest = 0.0;
  uint64_t off_plane = 0;
  for (UINT patch = 0; t1 && patch < PATCHES && per_patch > 0 && near_chain.size() == per_patch * PATCHES * 12; ++patch) {
    const float* a = &captured[patch * 12];
    const std::array<double, 3> e1 = {double(a[4]) - a[0], double(a[5]) - a[1], double(a[6]) - a[2]};
    const std::array<double, 3> e2 = {double(a[8]) - a[0], double(a[9]) - a[1], double(a[10]) - a[2]};
    std::array<double, 3> n = {(e1[1] * e2[2]) - (e1[2] * e2[1]), (e1[2] * e2[0]) - (e1[0] * e2[2]), (e1[0] * e2[1]) - (e1[1] * e2[0])};
    const double length = std::sqrt((n[0] * n[0]) + (n[1] * n[1]) + (n[2] * n[2]));
    for (double& c : n) c /= length;
    for (size_t v = patch * per_patch * 3; v < (patch + 1) * per_patch * 3; ++v) {
      const float* p = &near_chain[v * 4];
      const double distance = std::fabs(((p[0] - a[0]) * n[0]) + ((p[1] - a[1]) * n[1]) + ((p[2] - a[2]) * n[2]));
      largest = std::max(largest, distance);
      off_plane += distance > 1e-3 ? 1 : 0;
    }
  }
  const bool t4 = per_patch > 1 && near_chain.size() == per_patch * PATCHES * 12 && off_plane > 0 && largest <= 0.1 + 1e-4;
  std::printf("  T4 CONTROL the chain among the patches: %zu triangles a patch (> 1), %llu of %zu corners off the capture's plane (> 0), at most %.4f (<= 0.1)\n",
              per_patch, (unsigned long long)off_plane, near_chain.size() / 4, largest);
  const bool passed = t1 && t2 && t3 && t4;
  std::printf("  %s\n", passed ? "PASSED" : "FAILED");
  for (IUnknown* object : std::initializer_list<IUnknown*>{config, wind, far_camera, near_camera, texture, displacement, sampler}) {
    if (object != nullptr) object->Release();
  }
  return passed;
}

// The ground's height map: 16 x 16 (texel 1 / 16), the world's xz to its uv as is; heights x 10 less 5 (both sides of height 0), the
// detail x 1. Rome II's lf_block_cb and vs_height_map_cb; Thrones' vs_height_map_cb holds both.
constexpr std::array<float, 4 * 4> GROUND_BLOCK = {16.f, 16.f, 1.f / 16.f, 1.f / 16.f, 0.f, 0.f, 1.f, 1.f, 0.f, 0.f, 1.f, 1.f, 0.f, 0.f, 1.f, 1.f};
constexpr std::array<float, 2 * 4> GROUND_HEIGHTS = {10.f, 1.f, 5.f, 0.f, 0.f, 1.f, 0.f, 0.f};

static void MakeHeightMap(ID3D11ShaderResourceView** height_map, ID3D11SamplerState** sampler) {
  std::array<float, 16 * 16 * 4> texels = {};
  for (float& texel : texels) texel = Range(0.f, 1.f);
  const D3D11_TEXTURE2D_DESC texture_desc = {16, 16, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
  const D3D11_SUBRESOURCE_DATA texture_data = {texels.data(), 16 * 16, 0};
  Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
  device->CreateTexture2D(&texture_desc, &texture_data, texture.GetAddressOf());
  device->CreateShaderResourceView(texture.Get(), nullptr, height_map);
  const D3D11_SAMPLER_DESC sampler_desc = {D3D11_FILTER_MIN_MAG_MIP_POINT, D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_TEXTURE_ADDRESS_CLAMP, D3D11_TEXTURE_ADDRESS_CLAMP,
                                           0.f, 1, D3D11_COMPARISON_NEVER, {0.f, 0.f, 0.f, 0.f}, 0.f, D3D11_FLOAT32_MAX};
  device->CreateSamplerState(&sampler_desc, sampler);
}

// The lower of two draws' places (`components` floats each, y the second): x and z the first's. Empty when their sizes differ.
static std::vector<float> Lower(std::vector<float> places, const std::vector<float>& others, size_t components) {
  if (places.size() != others.size()) return {};
  for (size_t y = 1; y < places.size(); y += components) places[y] = std::min(places[y], others[y]);
  return places;
}

// G (see the top).
static bool CheckTerrain(const std::string& dump_root, const std::string& build32_root) {
  const std::string dump = dump_root + "\\dump_shader_twrome2_pack\\cso\\";
  const auto vs = Load(dump + "0xB1C7E29F.vs_5_0.cso");
  const auto hs = Load(dump + "0xBE9FC167.hs_5_0.cso");
  const auto ds = Load(dump + "0x93979D65.ds_5_0.cso");
  const auto capture = Load(build32_root + "\\twrome2.include\\embed\\rt_capture_terrain_old_sm41_a.cso");
  std::printf("G Rome II terrain: vs B1C7E29F, hs BE9FC167, ds 93979D65; rt_capture_terrain_old_sm41_a (%u patches)\n", PATCHES);
  if (vs.empty() || hs.empty() || ds.empty() || capture.empty()) {
    std::printf("  MISSING a shader's bytes\n");
    return false;
  }
  // POSITION0, NORMAL0, POSITION1-3 (the block's rows: x, height, z), POSITION4 (x the CPU's tessellation factor): each patch
  // its rows, its corners within the height map's unit square.
  constexpr UINT INPUTS = 6;
  const auto make_vertices = [](float factor, bool tilted) {
    std::vector<float> vertices;
    for (UINT patch = 0; patch < PATCHES; ++patch) {
      const std::array<std::array<float, 4>, 3> rows = {{{Range(0.5f, 1.f), 0.f, 0.f, Range(0.f, 0.2f)},
                                                         {0.f, Range(0.5f, 1.f), 0.f, Range(-1.f, 1.f)},
                                                         {0.f, 0.f, Range(0.5f, 1.f), Range(0.f, 0.2f)}}};
      for (int corner = 0; corner < 3; ++corner) {
        vertices.insert(vertices.end(), {Range(0.f, 0.6f), Range(-0.5f, 0.5f), Range(0.f, 0.6f), 1.f});
        // Flat (y 1: factor 1 whatever POSITION4) or tilted apart per corner (never within the hull shader's 0.999 of y).
        if (tilted) {
          vertices.insert(vertices.end(), {Range(0.2f, 0.6f), 1.f, -Range(0.2f, 0.6f), 0.f});
        } else {
          vertices.insert(vertices.end(), {0.f, 1.f, 0.f, 0.f});
        }
        for (const auto& row : rows) vertices.insert(vertices.end(), row.begin(), row.end());
        vertices.insert(vertices.end(), {factor, 0.f, 0.f, 0.f});
      }
    }
    return vertices;
  };
  const auto flat = make_vertices(1.f, false);
  const auto tilted = make_vertices(4.f, true);
  ID3D11Buffer* block_constants = MakeConstants(GROUND_BLOCK);
  ID3D11Buffer* height_constants = MakeConstants(GROUND_HEIGHTS);
  // Over the patches (no push) and 42 m away (past the vertex shader's 30 m: its 0.09 m by the height's sign in full).
  ID3D11Buffer* near_camera = MakeCamera({0.f, 0.f, 0.f});
  ID3D11Buffer* camera = MakeCamera({30.f, 0.f, 30.f});
  ID3D11ShaderResourceView* height_map = nullptr;
  ID3D11SamplerState* sampler = nullptr;
  MakeHeightMap(&height_map, &sampler);
  const std::array<ID3D11Buffer*, 3> vs_constants = {camera, block_constants, height_constants};
  const std::array<ID3D11Buffer*, 3> near_constants = {near_camera, block_constants, height_constants};
  Draw draw = {.vs = &capture, .topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, .vs_constants = vs_constants, .vs_view = height_map,
               .vs_sampler = sampler};
  Draw near_draw = draw;
  near_draw.vs_constants = near_constants;
  const auto captured = StreamOut(draw, flat, "TEXCOORD", 0, 4).values;
  const auto near_captured = StreamOut(near_draw, flat, "TEXCOORD", 0, 4).values;
  draw.vs = &vs;
  near_draw.vs = &vs;
  const auto far_world = StreamOut(draw, flat, "TEXCOORD", 1, 3).values;
  const auto near_world = StreamOut(near_draw, flat, "TEXCOORD", 1, 3).values;
  const auto world = Lower(near_world, far_world, 3);
  uint64_t g1_differ = 0;
  uint64_t g1_w = 0;
  uint64_t above = 0;
  double farthest_over = 0.0;  // the game's ground from 42 m over the capture's
  const bool g1_sizes = captured.size() == PATCHES * 12 && near_captured.size() == PATCHES * 12 && world.size() == PATCHES * 9;
  for (size_t v = 0; g1_sizes && v < PATCHES * 3; ++v) {
    g1_differ += (SameBits(&captured[v * 4], &world[v * 3], 3) && SameBits(&near_captured[v * 4], &world[v * 3], 3)) ? 0 : 1;
    g1_w += (captured[(v * 4) + 3] == 1.f && near_captured[(v * 4) + 3] == 1.f) ? 0 : 1;
    above += (near_world[(v * 3) + 1] > 0.f) ? 1 : 0;
    farthest_over = std::max(farthest_over, double(far_world[(v * 3) + 1]) - captured[(v * 4) + 1]);
  }
  const bool g1 = g1_sizes && g1_differ == 0 && g1_w == 0 && above >= 8 && (PATCHES * 3) - above >= 8;
  std::printf("  G1 capture vs the lower of the game's world positions: %zu / %zu vertices, %llu differ, %llu w not 1 (0, 0); %llu above height 0, %llu below (>= 8); "
              "the game's ground from 42 m at most %.4f m over it\n",
              captured.size() / 4, world.size() / 3, (unsigned long long)g1_differ, (unsigned long long)g1_w, (unsigned long long)above,
              (unsigned long long)((PATCHES * 3) - above), farthest_over);
  for (Draw* chained : {&draw, &near_draw}) {
    chained->hs = &hs;
    chained->ds = &ds;
    chained->topology = D3D11_PRIMITIVE_TOPOLOGY_3_CONTROL_POINT_PATCHLIST;
    chained->tessellation_constants = {chained->vs_constants[0], nullptr};
  }
  // The domain shader's TEXCOORD1: the world position.
  const auto chain = Lower(StreamOut(near_draw, flat, "TEXCOORD", 1, 3).values, StreamOut(draw, flat, "TEXCOORD", 1, 3).values, 3);
  // Corner order within a triangle is the tessellator's: each capture corner's nearest chain corner.
  uint64_t g2_differ = 0;
  double g2_largest = 0.0;
  for (UINT patch = 0; patch < PATCHES && g1 && chain.size() == PATCHES * 9; ++patch) {
    for (int corner = 0; corner < 3; ++corner) {
      const float* c = &captured[((patch * 3) + corner) * 4];
      double nearest = 1e30;
      for (int other = 0; other < 3; ++other) {
        const float* p = &chain[((patch * 3) + other) * 3];
        double largest = 0.0;
        for (int axis = 0; axis < 3; ++axis) largest = std::max(largest, std::fabs(double(p[axis]) - c[axis]) / std::max(1.0, std::fabs(double(c[axis]))));
        nearest = std::min(nearest, largest);
      }
      g2_largest = std::max(g2_largest, nearest);
      g2_differ += nearest <= 1e-6 ? 0 : 1;
    }
  }
  const bool g2 = g1 && chain.size() == PATCHES * 9 && g2_differ == 0;
  std::printf("  G2 the game's chain at factor 1: %zu triangles (%u), %llu corners off the capture's, largest %.2e (<= 1e-6)\n", chain.size() / 9, PATCHES,
              (unsigned long long)g2_differ, g2_largest);
  // From over the patches, where the push moves neither.
  const auto tilted_corners = StreamOut({.vs = &vs, .topology = D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST, .vs_constants = near_constants, .vs_view = height_map,
                                         .vs_sampler = sampler},
                                        tilted, "TEXCOORD", 1, 3)
                                  .values;
  const auto tilted_chain = StreamOut(near_draw, tilted, "TEXCOORD", 1, 3).values;
  const size_t per_patch = tilted_chain.size() / 9 / PATCHES;
  uint64_t off_plane = 0;
  for (UINT patch = 0; patch < PATCHES && per_patch > 1 && tilted_corners.size() == PATCHES * 9 && tilted_chain.size() == per_patch * PATCHES * 9; ++patch) {
    const float* a = &tilted_corners[patch * 9];
    const std::array<double, 3> e1 = {double(a[3]) - a[0], double(a[4]) - a[1], double(a[5]) - a[2]};
    const std::array<double, 3> e2 = {double(a[6]) - a[0], double(a[7]) - a[1], double(a[8]) - a[2]};
    std::array<double, 3> n = {(e1[1] * e2[2]) - (e1[2] * e2[1]), (e1[2] * e2[0]) - (e1[0] * e2[2]), (e1[0] * e2[1]) - (e1[1] * e2[0])};
    const double length = std::sqrt((n[0] * n[0]) + (n[1] * n[1]) + (n[2] * n[2]));
    for (double& c : n) c /= length;
    for (size_t v = patch * per_patch * 3; v < (patch + 1) * per_patch * 3; ++v) {
      const float* p = &tilted_chain[v * 3];
      off_plane += std::fabs(((p[0] - a[0]) * n[0]) + ((p[1] - a[1]) * n[1]) + ((p[2] - a[2]) * n[2])) > 1e-3 ? 1 : 0;
    }
  }
  const bool g3 = per_patch > 1 && off_plane > 0;
  std::printf("  G3 CONTROL factor 4, normals apart: %zu triangles a patch (> 1), %llu corners off the plane of the patch's own (> 0)\n", per_patch,
              (unsigned long long)off_plane);
  const bool passed = g1 && g2 && g3;
  std::printf("  %s\n", passed ? "PASSED" : "FAILED");
  for (IUnknown* object : std::initializer_list<IUnknown*>{block_constants, height_constants, near_camera, camera, height_map, sampler}) {
    if (object != nullptr) object->Release();
  }
  return passed;
}

// B (see the top) for one unit family.
struct BatchedFamily {
  const char* name;
  const char* game_vs;  // the dump's (its input layout)
  const char* capture;  // the add-on's built shaders
  const char* compute;
  // vs30_main's (POSITION0-5, 2 bones a vertex) or main_4_bones' (POSITION0-6: POSITION2 three weights): their mesh and rows
  // shaders, the mesh's texels a vertex.
  bool four_bones = false;
  const char* cut_out = nullptr;  // S (the 4-bone units): the family's cut-out capture
  const char* severed_cut_out = nullptr;  // V (the dismember units): the same
};

// A tree's shader compiled from its text, `right` in it once in place of `wrong` (V's faults; empty: as it stands).
static std::vector<uint8_t> CompileTree(const std::string& tree, const std::string& name, const std::string& right, const std::string& wrong) {
  const std::string path = tree + "\\src\\games\\twattila\\" + name + ".hlsl";
  const std::vector<uint8_t> bytes = Load(path);
  std::string text(bytes.begin(), bytes.end());
  if (!right.empty()) {
    const size_t at = text.find(right);
    if (at == std::string::npos || text.find(right, at + 1) != std::string::npos) {
      std::printf("  %s: the fault's line is not there once\n", name.c_str());
      return {};
    }
    text.replace(at, right.size(), wrong);
  }
  Microsoft::WRL::ComPtr<ID3DBlob> code;
  Microsoft::WRL::ComPtr<ID3DBlob> errors;
  if (FAILED(D3DCompile(text.data(), text.size(), path.c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, "main", name.substr(name.size() - 6).c_str(),
                        D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(), errors.GetAddressOf()))) {
    std::printf("  %s: %s\n", path.c_str(), errors ? static_cast<const char*>(errors->GetBufferPointer()) : "does not compile");
    return {};
  }
  const auto* first = static_cast<const uint8_t*>(code->GetBufferPointer());
  return {first, first + code->GetBufferSize()};
}

static bool CheckBatchedUnits(const BatchedFamily& family, const std::string& dump_root, const std::string& build32_root, const std::string& tree_root) {
  using Microsoft::WRL::ComPtr;
  const auto game_vs = Load(dump_root + "\\dump_shader_twattila_pack\\cso\\" + family.game_vs + ".cso");
  const std::string built = build32_root + "\\twattila.include\\embed\\";
  const auto capture = Load(built + family.capture + ".cso");
  const char* mesh_name = family.four_bones ? "rt_batch_unit_4_bones_mesh" : "rt_batch_unit_mesh";
  const char* rows_name = family.four_bones ? "rt_batch_unit_4_bones_rows" : "rt_batch_unit_rows";
  const auto mesh = Load(built + mesh_name + ".cso");
  const auto rows = Load(built + rows_name + ".cso");
  const auto compute = Load(built + family.compute + ".cso");
  std::printf("B %s: vs %s; %s, %s, %s, %s\n", family.name, family.game_vs, family.capture, mesh_name, rows_name, family.compute);
  if (game_vs.empty() || capture.empty() || mesh.empty() || rows.empty() || compute.empty()) {
    std::printf("  MISSING a shader's bytes\n");
    return false;
  }
  // VB0: POSITION0 R16G16B16A16_FLOAT, then R8G8B8A8_UNORM but the UV (vs30_main's POSITION3, main_4_bones' POSITION4)
  // R16G16_FLOAT, as the shaders' float2 input; main_4_bones has one more (POSITION2, the weights).
  const UINT vertex_positions = family.four_bones ? 7 : 6;
  const UINT uv_position = family.four_bones ? 4 : 3;
  const UINT vertex_stride = 8 + ((vertex_positions - 1) * 4);
  const UINT texels_a_vertex = family.four_bones ? 3 : 2;
  std::vector<D3D11_INPUT_ELEMENT_DESC> layout;
  for (UINT position = 0; position < vertex_positions; ++position) {
    const DXGI_FORMAT format = (position == 0) ? DXGI_FORMAT_R16G16B16A16_FLOAT
                                               : ((position == uv_position) ? DXGI_FORMAT_R16G16_FLOAT : DXGI_FORMAT_R8G8B8A8_UNORM);
    layout.push_back({"POSITION", position, format, 0, (position == 0) ? 0 : (4 + (position * 4)), D3D11_INPUT_PER_VERTEX_DATA, 0});
  }
  for (UINT texcoord = 0; texcoord < 8; ++texcoord) {
    layout.push_back({"TEXCOORD", texcoord, (texcoord == 7) ? DXGI_FORMAT_R32G32_FLOAT : DXGI_FORMAT_R32G32B32A32_FLOAT, 1, texcoord * 16,
                      D3D11_INPUT_PER_INSTANCE_DATA, 1});
  }
  ComPtr<ID3D11InputLayout> input_layout;
  if (FAILED(device->CreateInputLayout(layout.data(), UINT(layout.size()), game_vs.data(), game_vs.size(), input_layout.GetAddressOf()))) {
    std::printf("  no input layout for the game's shader\n");
    return false;
  }
  // The draws: vertices, instances, base vertex, first instance, place in `captured`, animation texture.
  struct DrawSpec {
    UINT vertices;
    UINT instances;
    UINT base_vertex;
    UINT first_instance;
    UINT captured_first;
    UINT texture;
  };
  constexpr std::array<DrawSpec, 3> DRAWS = {{{150, 33, 0, 0, 0, 0},
                                              {97, 1, 200, 40, (150 * 33) + 100, 0},
                                              {211, 70, 400, 50, (150 * 33) + 100 + 97, 1}}};
  constexpr UINT TEXELS = (150 * 33) + 100 + 97 + (211 * 70);
  constexpr UINT VERTICES = 700;
  constexpr UINT INSTANCES = 128;
  constexpr UINT ANIMATION_WIDTH = 512;
  constexpr UINT ANIMATION_HEIGHT = 32;
  constexpr UINT LISTS = 8192;  // V: the first texel past every bone's
  std::array<std::vector<float>, 2> animation_texels;
  std::vector<uint8_t> vertex_data(size_t{VERTICES} * vertex_stride);
  for (UINT v = 0; v < VERTICES; ++v) {
    uint8_t* vertex = &vertex_data[size_t{v} * vertex_stride];
    const std::array<uint16_t, 4> position = {uint16_t(HalfBits(Range(-1.f, 1.f))), uint16_t(HalfBits(Range(-0.2f, 1.9f))),
                                              uint16_t(HalfBits(Range(-1.f, 1.f))), uint16_t(HalfBits(1.f))};
    std::memcpy(vertex, position.data(), 8);
    for (size_t byte = 8; byte < vertex_stride; ++byte) vertex[byte] = uint8_t(rng() & 0xFFu);
    const std::array<uint16_t, 2> uv = {uint16_t(HalfBits(Range(0.f, 1.f))), uint16_t(HalfBits(Range(0.f, 1.f)))};
    std::memcpy(vertex + 4 + (uv_position * 4), uv.data(), 4);
    if (family.severed_cut_out != nullptr) {
      // V: UVs that are no number (one the mark's own halves) or infinite, weights of three bones that leave some for the fourth.
      constexpr std::array<uint32_t, 3> ODD_UVS = {0x7E007E00u, twattila::dlaa_helper::RT_SEVERED_UV, 0x7C007C00u};
      if (v % 50 < ODD_UVS.size()) std::memcpy(vertex + 4 + (uv_position * 4), &ODD_UVS[v % 50], 4);
      for (size_t weight = 12; weight < 16 && family.four_bones; ++weight) vertex[weight] %= 86;
    }
  }
  std::vector<float> instance_data(size_t{INSTANCES} * 30);
  for (UINT i = 0; i < INSTANCES; ++i) {
    float* instance = &instance_data[size_t{i} * 30];
    for (int value = 0; value < 30; ++value) instance[value] = Range(-2.f, 2.f);
    for (int row = 0; row < 3; ++row) instance[(row * 4) + 3] = Range(-500.f, 500.f);
    // TEXCOORD3.x: the instance's first bone texel (bones 0-255 a vertex, 3 texels each: within the texture).
    instance[12] = float((rng() % 2400u) * 3u);
    if (family.severed_cut_out != nullptr) {
      // V: every third man's list, behind the bones' texels (LISTS), three texels a step from his first bone's; the others none.
      const bool listed = i % 3 == 0;
      instance[20] = listed ? float(((LISTS + 2 - UINT(instance[12])) / 3) + (rng() % 2000u)) : 0.f;
      instance[21] = listed ? ((i % 2 == 0) ? 0.5f : Range(0.05f, 0.95f)) : 0.f;
    }
  }
  const auto make_buffer = [](const void* data, UINT bytes, UINT bind, UINT misc, ComPtr<ID3D11Buffer>* made) {
    const D3D11_BUFFER_DESC desc = {bytes, D3D11_USAGE_DEFAULT, bind, 0, misc, 0};
    const D3D11_SUBRESOURCE_DATA init = {data, 0, 0};
    return SUCCEEDED(device->CreateBuffer(&desc, (data != nullptr ? &init : nullptr), made->GetAddressOf()));
  };
  const auto make_animation = [&](std::vector<float>* kept, ComPtr<ID3D11Texture2D>* texture, ComPtr<ID3D11ShaderResourceView>* view) {
    std::vector<float>& texels = *kept;
    texels.resize(size_t{ANIMATION_WIDTH} * ANIMATION_HEIGHT * 4);
    for (float& texel : texels) texel = Range(-1.f, 1.f);
    if (family.severed_cut_out != nullptr) {
      constexpr std::array<float, 6> NUMBERS = {0.f, 100.f, 0.f, 100.f, 1.f, -3.f};
      for (size_t number = size_t{LISTS} * 4; number < texels.size(); ++number) {
        if (const uint32_t pick = rng() % 8u; pick < NUMBERS.size()) texels[number] = NUMBERS[pick];
      }
    }
    const D3D11_TEXTURE2D_DESC desc = {ANIMATION_WIDTH, ANIMATION_HEIGHT, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT,
                                       D3D11_BIND_SHADER_RESOURCE, 0, 0};
    const D3D11_SUBRESOURCE_DATA init = {texels.data(), ANIMATION_WIDTH * 16, 0};
    return SUCCEEDED(device->CreateTexture2D(&desc, &init, texture->GetAddressOf()))
           && SUCCEEDED(device->CreateShaderResourceView(texture->Get(), nullptr, view->GetAddressOf()));
  };
  ComPtr<ID3D11Buffer> vertex_buffer, instance_buffer, camera, config, animation_size, narrow_size;
  std::array<ComPtr<ID3D11Texture2D>, 2> animation_textures;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> animation_maps;
  std::array<ComPtr<ID3D11Buffer>, 3> remaps;
  const std::array<float, 36 * 4> camera_values = {};
  const std::array<float, 5 * 4> config_values = {};
  const std::array<float, 4> size_values = {float(ANIMATION_HEIGHT), 0.f, float(ANIMATION_WIDTH), 0.f};
  const std::array<float, 4> narrow_values = {float(ANIMATION_HEIGHT), 0.f, float(ANIMATION_WIDTH / 2), 0.f};
  bool made = make_buffer(vertex_data.data(), UINT(vertex_data.size()), D3D11_BIND_VERTEX_BUFFER, 0, &vertex_buffer)
              && make_buffer(instance_data.data(), UINT(instance_data.size() * 4), D3D11_BIND_VERTEX_BUFFER, 0, &instance_buffer)
              && make_buffer(camera_values.data(), sizeof(camera_values), D3D11_BIND_CONSTANT_BUFFER, 0, &camera)
              && make_buffer(config_values.data(), sizeof(config_values), D3D11_BIND_CONSTANT_BUFFER, 0, &config)
              && make_buffer(size_values.data(), sizeof(size_values), D3D11_BIND_CONSTANT_BUFFER, 0, &animation_size)
              && make_buffer(narrow_values.data(), sizeof(narrow_values), D3D11_BIND_CONSTANT_BUFFER, 0, &narrow_size)
              && make_animation(&animation_texels[0], &animation_textures[0], &animation_maps[0])
              && make_animation(&animation_texels[1], &animation_textures[1], &animation_maps[1]);
  std::array<std::vector<uint32_t>, 3> remapped;
  for (size_t d = 0; d < DRAWS.size(); ++d) {
    std::vector<uint32_t> remap(250);
    for (uint32_t index = 0; index < remap.size(); ++index) remap[index] = index;
    std::shuffle(remap.begin(), remap.end(), rng);
    remapped[d] = remap;
    made = made && make_buffer(remap.data(), DRAWS[d].vertices * 4, D3D11_BIND_INDEX_BUFFER, 0, &remaps[d]);
  }
  ComPtr<ID3D11VertexShader> capture_vs, mesh_vs, rows_vs;
  ComPtr<ID3D11GeometryShader> capture_gs, mesh_gs, rows_gs;
  ComPtr<ID3D11ComputeShader> batch_cs;
  const D3D11_SO_DECLARATION_ENTRY world_entry = {0, "TEXCOORD", 0, 0, 4, 0};
  const std::array<D3D11_SO_DECLARATION_ENTRY, 3> mesh_entries = {
      {{0, "TEXCOORD", 0, 0, 4, 0}, {0, "TEXCOORD", 1, 0, 4, 0}, {0, "TEXCOORD", 2, 0, 4, 0}}};
  const std::array<D3D11_SO_DECLARATION_ENTRY, 4> rows_entries = {
      {{0, "TEXCOORD", 0, 0, 4, 0}, {0, "TEXCOORD", 1, 0, 4, 0}, {0, "TEXCOORD", 2, 0, 4, 0}, {0, "TEXCOORD", 3, 0, 4, 0}}};
  constexpr UINT WORLD_STRIDE = 16;
  const UINT mesh_stride = texels_a_vertex * 16;
  constexpr UINT ROWS_STRIDE = 64;
  made = made && SUCCEEDED(device->CreateVertexShader(capture.data(), capture.size(), nullptr, capture_vs.GetAddressOf()))
         && SUCCEEDED(device->CreateGeometryShaderWithStreamOutput(capture.data(), capture.size(), &world_entry, 1, &WORLD_STRIDE, 1,
                                                                   D3D11_SO_NO_RASTERIZED_STREAM, nullptr, capture_gs.GetAddressOf()))
         && SUCCEEDED(device->CreateVertexShader(mesh.data(), mesh.size(), nullptr, mesh_vs.GetAddressOf()))
         && SUCCEEDED(device->CreateGeometryShaderWithStreamOutput(mesh.data(), mesh.size(), mesh_entries.data(), texels_a_vertex, &mesh_stride, 1,
                                                                   D3D11_SO_NO_RASTERIZED_STREAM, nullptr, mesh_gs.GetAddressOf()))
         && SUCCEEDED(device->CreateVertexShader(rows.data(), rows.size(), nullptr, rows_vs.GetAddressOf()))
         && SUCCEEDED(device->CreateGeometryShaderWithStreamOutput(rows.data(), rows.size(), rows_entries.data(), 4, &ROWS_STRIDE, 1,
                                                                   D3D11_SO_NO_RASTERIZED_STREAM, nullptr, rows_gs.GetAddressOf()))
         && SUCCEEDED(device->CreateComputeShader(compute.data(), compute.size(), nullptr, batch_cs.GetAddressOf()));
  if (!made) {
    std::printf("  could not make the draws' objects\n");
    return false;
  }
  const auto read_back = [](ID3D11Buffer* buffer, UINT bytes) {
    std::vector<uint32_t> values(bytes / 4);
    const D3D11_BUFFER_DESC desc = {bytes, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ, 0, 0};
    ComPtr<ID3D11Buffer> staging;
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    const D3D11_BOX whole = {0, 0, 0, bytes, 1, 1};
    if (SUCCEEDED(device->CreateBuffer(&desc, nullptr, staging.GetAddressOf()))) {
      context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, buffer, 0, &whole);
      if (SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
        std::memcpy(values.data(), mapped.pData, bytes);
        context->Unmap(staging.Get(), 0);
      }
    }
    return values;
  };
  // The IA the game binds: S swaps the vertex buffer, the input layout and slot 15 (nullptr: unbound).
  ID3D11Buffer* ia_vertices = vertex_buffer.Get();
  ID3D11InputLayout* ia_layout = input_layout.Get();
  ID3D11Buffer* ia_slot_15 = nullptr;
  // The game's state at a unit draw, then the add-on's draw through the remap indices (rt_core.hpp Capture).
  const auto game_state = [&](size_t d, ID3D11Buffer* size) {
    const std::array<ID3D11Buffer*, 2> buffers = {ia_vertices, instance_buffer.Get()};
    const std::array<UINT, 2> strides = {vertex_stride, 120};
    constexpr std::array<UINT, 2> OFFSETS = {0, 0};
    context->IASetVertexBuffers(0, 2, buffers.data(), strides.data(), OFFSETS.data());
    constexpr UINT SLOT_15_STRIDE = 0;
    constexpr UINT SLOT_15_OFFSET = 0;
    context->IASetVertexBuffers(15, 1, &ia_slot_15, &SLOT_15_STRIDE, &SLOT_15_OFFSET);
    context->IASetInputLayout(ia_layout);
    context->IASetIndexBuffer(remaps[d].Get(), DXGI_FORMAT_R32_UINT, 0);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
    const std::array<ID3D11Buffer*, 3> constants = {camera.Get(), config.Get(), size};
    context->VSSetConstantBuffers(0, 3, constants.data());
    context->VSSetShaderResources(0, 1, animation_maps[DRAWS[d].texture].GetAddressOf());
    context->PSSetShader(nullptr, nullptr, 0);
  };
  // A capture's per-draw stream output (all zeros when its buffer cannot be made).
  const auto per_draw_capture = [&](ID3D11VertexShader* vs, ID3D11GeometryShader* gs) {
    ComPtr<ID3D11Buffer> streamed;
    if (!make_buffer(nullptr, TEXELS * 16, D3D11_BIND_STREAM_OUTPUT, 0, &streamed)) {
      std::printf("  could not make the per-draw stream output\n");
      return std::vector<uint32_t>(TEXELS * 4);
    }
    for (size_t d = 0; d < DRAWS.size(); ++d) {
      game_state(d, animation_size.Get());
      const UINT offset = DRAWS[d].captured_first * 16;
      context->VSSetShader(vs, nullptr, 0);
      context->GSSetShader(gs, nullptr, 0);
      context->SOSetTargets(1, streamed.GetAddressOf(), &offset);
      context->DrawIndexedInstanced(DRAWS[d].vertices, DRAWS[d].instances, 0, int(DRAWS[d].base_vertex),
                                    DRAWS[d].first_instance);
    }
    context->SOSetTargets(0, nullptr, nullptr);
    return read_back(streamed.Get(), TEXELS * 16);
  };
  const std::vector<uint32_t> per_draw = per_draw_capture(capture_vs.Get(), capture_gs.Get());
  // The batched path: the meshes and rows streamed at the draws, then FlushBatch's table, runs (by animation texture and width),
  // dispatches and copies.
  const auto batched = [&](bool stale_second, bool narrow_third, bool written_first) {
    ComPtr<ID3D11Buffer> meshes, rows_buffer, table_buffer, output, run, width, captured;
    ComPtr<ID3D11ShaderResourceView> meshes_view, rows_view, table_view;
    ComPtr<ID3D11UnorderedAccessView> output_view;
    std::vector<uint32_t> none;
    const auto view = [](ID3D11Buffer* buffer, DXGI_FORMAT format, UINT elements, ComPtr<ID3D11ShaderResourceView>* made_view) {
      D3D11_SHADER_RESOURCE_VIEW_DESC desc = {format, D3D11_SRV_DIMENSION_BUFFER};
      desc.Buffer.NumElements = elements;
      return SUCCEEDED(device->CreateShaderResourceView(buffer, &desc, made_view->GetAddressOf()));
    };
    D3D11_UNORDERED_ACCESS_VIEW_DESC output_desc = {DXGI_FORMAT_R32_TYPELESS, D3D11_UAV_DIMENSION_BUFFER};
    output_desc.Buffer = {0, TEXELS * 4, D3D11_BUFFER_UAV_FLAG_RAW};
    if (!make_buffer(nullptr, VERTICES * mesh_stride, D3D11_BIND_STREAM_OUTPUT | D3D11_BIND_SHADER_RESOURCE, 0, &meshes)
        || !view(meshes.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT, VERTICES * texels_a_vertex, &meshes_view)
        || !make_buffer(nullptr, INSTANCES * 64, D3D11_BIND_STREAM_OUTPUT | D3D11_BIND_SHADER_RESOURCE, 0, &rows_buffer)
        || !view(rows_buffer.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT, INSTANCES * 4, &rows_view)
        || !make_buffer(nullptr, UINT(DRAWS.size()) * 32, D3D11_BIND_SHADER_RESOURCE, 0, &table_buffer)
        || !view(table_buffer.Get(), DXGI_FORMAT_R32G32B32A32_UINT, UINT(DRAWS.size()) * 2, &table_view)
        || !make_buffer(nullptr, TEXELS * 16, D3D11_BIND_UNORDERED_ACCESS, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS, &output)
        || FAILED(device->CreateUnorderedAccessView(output.Get(), &output_desc, output_view.GetAddressOf()))
        || !make_buffer(nullptr, 16, D3D11_BIND_CONSTANT_BUFFER, 0, &run) || !make_buffer(nullptr, 16, D3D11_BIND_CONSTANT_BUFFER, 0, &width)
        || !make_buffer(nullptr, TEXELS * 16, D3D11_BIND_STREAM_OUTPUT | D3D11_BIND_SHADER_RESOURCE, 0, &captured)) {
      return none;
    }
    UINT mesh_texels = 0;
    UINT instances = 0;
    std::vector<std::array<uint32_t, 8>> table;
    for (size_t d = 0; d < DRAWS.size(); ++d) {
      game_state(d, (narrow_third && d == 2) ? narrow_size.Get() : animation_size.Get());
      const UINT mesh_offset = mesh_texels * 16;
      const UINT rows_offset = instances * 64;
      context->VSSetShader(mesh_vs.Get(), nullptr, 0);
      context->GSSetShader(mesh_gs.Get(), nullptr, 0);
      context->SOSetTargets(1, meshes.GetAddressOf(), &mesh_offset);
      context->DrawIndexedInstanced(DRAWS[d].vertices, 1, 0, int(DRAWS[d].base_vertex), DRAWS[d].first_instance);
      context->VSSetShader(rows_vs.Get(), nullptr, 0);
      context->GSSetShader(rows_gs.Get(), nullptr, 0);
      context->SOSetTargets(1, rows_buffer.GetAddressOf(), &rows_offset);
      context->DrawIndexedInstanced(1, DRAWS[d].instances, 0, int(DRAWS[d].base_vertex), DRAWS[d].first_instance);
      table.push_back({mesh_texels, DRAWS[d].vertices, instances, DRAWS[d].instances, 0, 0, (stale_second && d == 1) ? 1u : 0u, 0});
      mesh_texels += DRAWS[d].vertices * texels_a_vertex;
      instances += DRAWS[d].instances;
    }
    context->SOSetTargets(0, nullptr, nullptr);
    context->GSSetShader(nullptr, nullptr, 0);
    if (written_first) {
      std::vector<float> texels(size_t{ANIMATION_WIDTH} * ANIMATION_HEIGHT * 4);
      for (float& texel : texels) texel = Range(-1.f, 1.f);
      context->UpdateSubresource(animation_textures[0].Get(), 0, nullptr, texels.data(), ANIMATION_WIDTH * 16, 0);
    }
    // FlushBatch: outputs in order, groups from each run's start; a run per animation texture (all one width here).
    std::vector<std::array<uint32_t, 3>> runs;
    uint32_t texels = 0;
    uint32_t run_first = 0;
    uint32_t run_groups = 0;
    for (size_t d = 0; d < DRAWS.size(); ++d) {
      if (d != 0 && DRAWS[d].texture != DRAWS[d - 1].texture) {
        runs.push_back({run_first, uint32_t(d) - run_first, run_groups});
        run_first = uint32_t(d);
        run_groups = 0;
      }
      table[d][4] = texels;
      table[d][5] = run_groups;
      run_groups += ((DRAWS[d].vertices * DRAWS[d].instances) + 63) / 64;
      texels += DRAWS[d].vertices * DRAWS[d].instances;
    }
    runs.push_back({run_first, uint32_t(DRAWS.size()) - run_first, run_groups});
    context->UpdateSubresource(table_buffer.Get(), 0, nullptr, table.data(), 0, 0);
    const std::array<ID3D11ShaderResourceView*, 3> views = {meshes_view.Get(), rows_view.Get(), table_view.Get()};
    const std::array<ID3D11Buffer*, 2> constants = {width.Get(), run.Get()};
    context->CSSetShader(batch_cs.Get(), nullptr, 0);
    context->CSSetShaderResources(2, 3, views.data());
    context->CSSetUnorderedAccessViews(0, 1, output_view.GetAddressOf(), nullptr);
    context->CSSetConstantBuffers(2, 2, constants.data());
    for (const auto& [first, count, groups] : runs) {
      const float animation_width = float(ANIMATION_WIDTH);
      const std::array<float, 4> width_values = {0.f, 0.f, animation_width, 0.f};
      const std::array<uint32_t, 4> run_values = {first, count, groups, std::bit_cast<uint32_t>(animation_width)};
      context->UpdateSubresource(width.Get(), 0, nullptr, width_values.data(), 0, 0);
      context->UpdateSubresource(run.Get(), 0, nullptr, run_values.data(), 0, 0);
      context->CSSetShaderResources(0, 1, animation_maps[DRAWS[first].texture].GetAddressOf());
      context->Dispatch(std::min(groups, 65535u), (groups + 65534) / 65535, 1);
    }
    ID3D11UnorderedAccessView* no_view = nullptr;
    context->CSSetUnorderedAccessViews(0, 1, &no_view, nullptr);
    for (size_t copied = 0; copied < DRAWS.size();) {
      size_t next = copied + 1;
      while (next < DRAWS.size() && DRAWS[next].captured_first == DRAWS[next - 1].captured_first + (DRAWS[next - 1].vertices * DRAWS[next - 1].instances)) ++next;
      const D3D11_BOX stretch = {table[copied][4] * 16, 0, 0, (table[next - 1][4] + (DRAWS[next - 1].vertices * DRAWS[next - 1].instances)) * 16, 1, 1};
      context->CopySubresourceRegion(captured.Get(), 0, DRAWS[copied].captured_first * 16, 0, 0, output.Get(), 0, &stretch);
      copied = next;
    }
    if (written_first) context->UpdateSubresource(animation_textures[0].Get(), 0, nullptr, animation_texels[0].data(), ANIMATION_WIDTH * 16, 0);  // as it was, for V
    return read_back(captured.Get(), TEXELS * 16);
  };
  // Per draw: corners differing from a per-draw stream output's, and NaN (a quiet NaN's bits in all four).
  const auto compare = [&](const std::vector<uint32_t>& values, const std::vector<uint32_t>& reference, size_t d,
                           uint64_t* differ, uint64_t* nan) {
    *differ = 0;
    *nan = 0;
    for (UINT corner = 0; corner < DRAWS[d].vertices * DRAWS[d].instances; ++corner) {
      const size_t at = size_t{DRAWS[d].captured_first + corner} * 4;
      *differ += (values.size() == reference.size() && std::memcmp(&values[at], &reference[at], 16) == 0) ? 0 : 1;
      *nan += (values.size() == reference.size() && values[at] == 0x7FC00000u && values[at + 1] == 0x7FC00000u
               && values[at + 2] == 0x7FC00000u && values[at + 3] == 0x7FC00000u)
                  ? 1
                  : 0;
    }
  };
  // V's truth, by corner of `captured`: the game's value less its limit; a man without a list (and every other unit): 1.
  std::vector<double> truth(TEXELS, 1.0);
  std::vector<bool> whole_man(TEXELS);
  for (size_t d = 0; d < DRAWS.size() && family.severed_cut_out != nullptr; ++d) {
    for (UINT corner = 0; corner < DRAWS[d].vertices * DRAWS[d].instances; ++corner) {
      const uint8_t* vertex = &vertex_data[size_t{remapped[d][corner % DRAWS[d].vertices] + DRAWS[d].base_vertex} * vertex_stride];
      const float* instance = &instance_data[size_t{DRAWS[d].first_instance + (corner / DRAWS[d].vertices)} * 30];
      whole_man[DRAWS[d].captured_first + corner] = instance[20] <= 0.1f;
      if (instance[20] <= 0.1f) continue;
      const auto number = [&](uint8_t bone) {
        const size_t texel = size_t{UINT(instance[20]) * 3} + UINT(instance[12]) + (bone / 4u);
        return std::clamp(double(animation_texels[DRAWS[d].texture][(texel * 4) + (bone % 4u)]), 0.0, 1.0);
      };
      // The bones at POSITION1: two by its z and y with its x the first's weight, or four by z, y, x, w with POSITION2's z, y, x.
      const uint8_t* bones = vertex + 8;
      const uint8_t* weights = vertex + 12;
      const double value = family.four_bones ? ((weights[2] * number(bones[2])) + (weights[1] * number(bones[1])) + (weights[0] * number(bones[0]))
                                                + ((255.0 - weights[2] - weights[1] - weights[0]) * number(bones[3])))
                                             : ((bones[0] * number(bones[2])) + ((255.0 - bones[0]) * number(bones[1])));
      truth[DRAWS[d].captured_first + corner] = (value / 255.0) - instance[21];
    }
  }
  // The corners drawn whose fourth number is not the truth's (`cut`: how many of them are cut).
  const auto fourths_off = [&](const std::vector<uint32_t>& values, uint64_t* cut) {
    uint64_t off = 0;
    *cut = 0;
    for (const DrawSpec& draw : DRAWS) {
      for (size_t corner = draw.captured_first; corner < size_t{draw.captured_first} + (draw.vertices * draw.instances); ++corner) {
        const float fourth = std::bit_cast<float>(values[(corner * 4) + 3]);
        off += (truth[corner] == 1.0 ? fourth == 1.f : std::fabs(fourth - truth[corner]) <= 1e-6) ? 0 : 1;
        *cut += (fourth < 0.f) ? 1 : 0;
      }
    }
    return off;
  };
  uint64_t cut_corners = 0;
  const uint64_t w_not_1 = fourths_off(per_draw, &cut_corners);
  const auto whole = batched(false, false, false);
  std::array<std::array<uint64_t, 2>, 3> b1 = {};
  for (size_t d = 0; d < DRAWS.size(); ++d) compare(whole, per_draw, d, &b1[d][0], &b1[d][1]);
  const bool b1_ok = !whole.empty() && w_not_1 == 0 && b1[0][0] == 0 && b1[1][0] == 0 && b1[2][0] == 0;
  std::printf("  B1 batched vs per-draw: %llu / %llu / %llu of %u / %u / %u corners differ, w not 1 (V1: not the game's value) %llu (0)\n", (unsigned long long)b1[0][0],
              (unsigned long long)b1[1][0], (unsigned long long)b1[2][0], DRAWS[0].vertices * DRAWS[0].instances, DRAWS[1].vertices * DRAWS[1].instances,
              DRAWS[2].vertices * DRAWS[2].instances, (unsigned long long)w_not_1);
  const auto left_out = batched(true, true, false);
  std::array<std::array<uint64_t, 2>, 3> b2 = {};
  for (size_t d = 0; d < DRAWS.size(); ++d) compare(left_out, per_draw, d, &b2[d][0], &b2[d][1]);
  const bool b2_ok = !left_out.empty() && b2[0][0] == 0 && b2[1][1] == DRAWS[1].vertices * DRAWS[1].instances
                     && b2[2][1] == DRAWS[2].vertices * DRAWS[2].instances;
  std::printf("  B2 stale second, third at width 256: first %llu differ (0), second %llu NaN (%u), third %llu NaN (%u)\n", (unsigned long long)b2[0][0],
              (unsigned long long)b2[1][1], DRAWS[1].vertices * DRAWS[1].instances, (unsigned long long)b2[2][1], DRAWS[2].vertices * DRAWS[2].instances);
  const auto written = batched(false, false, true);
  std::array<uint64_t, 2> b3 = {};
  compare(written, per_draw, 0, &b3[0], &b3[1]);
  const bool b3_ok = !written.empty() && b3[0] > 0;
  std::printf("  B3 CONTROL the first draw's bones written before the flush: %llu of %u corners differ (> 0)\n", (unsigned long long)b3[0],
              DRAWS[0].vertices * DRAWS[0].instances);
  bool v_ok = true;
  if (family.severed_cut_out != nullptr) {
    const std::string capture_name = std::string(family.capture) + (family.game_vs + 10);
    const std::string rows_file = std::string(rows_name) + ".vs_4_0";
    const auto marked = Load(built + family.severed_cut_out + ".cso");
    const auto unclamped = CompileTree(tree_root, capture_name, family.four_bones ? "r0.xyzw = saturate(r15.xyzw);" : "r0.zw = saturate(r0.yx);",
                                       family.four_bones ? "r0.xyzw = r15.xyzw;" : "r0.zw = r0.yx;");
    const auto unlimited = CompileTree(tree_root, rows_file, family.four_bones ? "v12.xy);" : "v11.xy);", "0, 0);");
    // The streams a shader's capture writes in the place of ours (none: its objects could not be made).
    const auto streamed_by = [&](const std::vector<uint8_t>& shader) {
      ComPtr<ID3D11VertexShader> vs;
      ComPtr<ID3D11GeometryShader> gs;
      if (shader.empty() || FAILED(device->CreateVertexShader(shader.data(), shader.size(), nullptr, vs.GetAddressOf()))
          || FAILED(device->CreateGeometryShaderWithStreamOutput(shader.data(), shader.size(), &world_entry, 1, &WORLD_STRIDE, 1, D3D11_SO_NO_RASTERIZED_STREAM,
                                                                 nullptr, gs.GetAddressOf()))) {
        return std::vector<uint32_t>();
      }
      return per_draw_capture(vs.Get(), gs.Get());
    };
    uint64_t corners_whole = 0;
    uint64_t near_the_cut = 0;
    uint64_t marks = 0;
    uint64_t marks_off = 0;
    uint64_t places_off = 0;
    const std::vector<uint32_t> cut_out_corners = streamed_by(marked);
    const char* parent_root = std::getenv("RAYS_CAPTURES_PARENT");
    const std::vector<uint32_t> parents = (parent_root != nullptr) ? streamed_by(CompileTree(parent_root, capture_name, "", "")) : std::vector<uint32_t>();
    uint64_t parent_off = 0;
    for (const DrawSpec& draw : DRAWS) {
      for (size_t corner = draw.captured_first; corner < size_t{draw.captured_first} + (draw.vertices * draw.instances); ++corner) {
        corners_whole += whole_man[corner] ? 1 : 0;
        if (whole_man[corner] && !parents.empty()) parent_off += (std::memcmp(&parents[corner * 4], &per_draw[corner * 4], 16) == 0) ? 0 : 1;
        if (cut_out_corners.empty()) continue;
        const bool mark = cut_out_corners[(corner * 4) + 3] == twattila::dlaa_helper::RT_SEVERED_UV;
        marks += mark ? 1 : 0;
        places_off += (std::memcmp(&cut_out_corners[corner * 4], &per_draw[corner * 4], 12) == 0) ? 0 : 1;
        if (std::fabs(truth[corner]) <= 1e-6) {
          ++near_the_cut;
        } else {
          marks_off += (mark == (truth[corner] < 0.0)) ? 0 : 1;
        }
      }
    }
    uint64_t cut_unclamped = 0;
    const std::vector<uint32_t> unclamped_corners = streamed_by(unclamped);
    const uint64_t unclamped_off = unclamped_corners.empty() ? 0 : fourths_off(unclamped_corners, &cut_unclamped);
    uint64_t unlimited_off = 0;
    uint64_t cut_unlimited = 0;
    ComPtr<ID3D11VertexShader> unlimited_vs;
    ComPtr<ID3D11GeometryShader> unlimited_gs;
    if (!unlimited.empty() && SUCCEEDED(device->CreateVertexShader(unlimited.data(), unlimited.size(), nullptr, unlimited_vs.GetAddressOf()))
        && SUCCEEDED(device->CreateGeometryShaderWithStreamOutput(unlimited.data(), unlimited.size(), rows_entries.data(), 4, &ROWS_STRIDE, 1,
                                                                  D3D11_SO_NO_RASTERIZED_STREAM, nullptr, unlimited_gs.GetAddressOf()))) {
      std::swap(rows_vs, unlimited_vs);
      std::swap(rows_gs, unlimited_gs);
      if (const auto uncut = batched(false, false, false); !uncut.empty()) unlimited_off = fourths_off(uncut, &cut_unlimited);
      std::swap(rows_vs, unlimited_vs);
      std::swap(rows_gs, unlimited_gs);
    }
    const bool v1 = w_not_1 == 0 && cut_corners > 0 && corners_whole > 0;
    const bool v2 = marks > 0 && marks_off == 0 && places_off == 0 && near_the_cut * 100 < marks;
    const bool v3 = parent_root == nullptr || (!parents.empty() && parent_off == 0);
    const bool f1 = unclamped_off > 0;
    const bool w1 = unlimited_off > 0 && cut_unlimited == 0;
    std::printf("  V1 %llu corners cut, %llu of men without a list; not the game's value %llu (0): %s\n", (unsigned long long)cut_corners, (unsigned long long)corners_whole,
                (unsigned long long)w_not_1, v1 ? "ok" : "FAIL");
    std::printf("  V2 the cut-out capture: %llu marks (> 0), %llu wrong (0), %llu within 1e-6 of the cut, %llu places off (0): %s\n", (unsigned long long)marks,
                (unsigned long long)marks_off, (unsigned long long)near_the_cut, (unsigned long long)places_off, v2 ? "ok" : "FAIL");
    std::printf("  V3 the whole men's corners off the parent's: %s: %s\n",
                parent_root == nullptr ? "no parent given" : (parents.empty() ? "no parent's shader" : std::format("{} (0)", parent_off)).c_str(), v3 ? "ok" : "FAIL");
    std::printf("  F1 PLANTED, no clamp: %llu corners off (> 0): %s\n", (unsigned long long)unclamped_off, f1 ? "ok" : "FAIL");
    std::printf("  W1 PLANTED, the rows without the list: %llu corners off (> 0), %llu cut (0): %s\n", (unsigned long long)unlimited_off,
                (unsigned long long)cut_unlimited, w1 ? "ok" : "FAIL");
    v_ok = v1 && v2 && v3 && f1 && w1;
  }
  bool s_ok = true;
  if (family.cut_out != nullptr) {
    const auto cut_out_capture = Load(built + family.cut_out + ".cso");
    ComPtr<ID3D11VertexShader> cut_out_vs;
    ComPtr<ID3D11GeometryShader> cut_out_gs;
    // Sol's zero buffer (dx11_device.inc:255-260: 64 bytes, stride 0) and the control's ones.
    const std::array<float, 16> zero_values = {};
    std::array<float, 16> one_values = {};
    one_values.fill(1.f);
    ComPtr<ID3D11Buffer> zero_buffer, one_buffer;
    const bool s_made =
        !cut_out_capture.empty()
        && SUCCEEDED(device->CreateVertexShader(cut_out_capture.data(), cut_out_capture.size(), nullptr,
                                                cut_out_vs.GetAddressOf()))
        && SUCCEEDED(device->CreateGeometryShaderWithStreamOutput(cut_out_capture.data(), cut_out_capture.size(),
                                                                  &world_entry, 1, &WORLD_STRIDE, 1,
                                                                  D3D11_SO_NO_RASTERIZED_STREAM, nullptr,
                                                                  cut_out_gs.GetAddressOf()))
        && make_buffer(zero_values.data(), sizeof(zero_values), D3D11_BIND_VERTEX_BUFFER, 0, &zero_buffer)
        && make_buffer(one_values.data(), sizeof(one_values), D3D11_BIND_VERTEX_BUFFER, 0, &one_buffer);
    if (!s_made) std::printf("  S could not make %s or slot 15's buffers\n", family.cut_out);
    s_ok = s_made;
    // Each POSITION's components a shader reads: its input signature's ReadWriteMask.
    const auto position_reads = [](const std::vector<uint8_t>& shader) {
      std::array<BYTE, 8> reads = {};
      ComPtr<ID3D11ShaderReflection> reflection;
      if (FAILED(D3DReflect(shader.data(), shader.size(), IID_ID3D11ShaderReflection,
                            reinterpret_cast<void**>(reflection.GetAddressOf())))) {
        return reads;
      }
      D3D11_SHADER_DESC desc = {};
      reflection->GetDesc(&desc);
      for (UINT i = 0; i < desc.InputParameters; ++i) {
        D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
        reflection->GetInputParameterDesc(i, &parameter);
        if (std::strcmp(parameter.SemanticName, "POSITION") == 0 && parameter.SemanticIndex < reads.size()) {
          reads[parameter.SemanticIndex] = parameter.ReadWriteMask;
        }
      }
      return reads;
    };
    // The paths: the capture, the cut-out capture, the batch (its mesh's and rows' reads).
    constexpr std::array<const char*, 3> PATHS = {"capture", "cut-out", "batch"};
    std::array<std::array<BYTE, 8>, 3> path_reads = {position_reads(capture), position_reads(cut_out_capture),
                                                     position_reads(mesh)};
    const auto rows_reads = position_reads(rows);
    for (size_t position = 0; position < rows_reads.size(); ++position) path_reads[2][position] |= rows_reads[position];
    const auto through_paths = [&]() {
      return std::array<std::vector<uint32_t>, 3>{per_draw_capture(capture_vs.Get(), capture_gs.Get()),
                                                  per_draw_capture(cut_out_vs.Get(), cut_out_gs.Get()),
                                                  batched(false, false, false)};
    };
    UINT drawn_corners = 0;
    for (const DrawSpec& draw : DRAWS) drawn_corners += draw.vertices * draw.instances;
    const auto differing = [&](const std::vector<uint32_t>& values, const std::vector<uint32_t>& reference) {
      uint64_t total = 0;
      for (size_t d = 0; d < DRAWS.size(); ++d) {
        uint64_t differ = 0;
        uint64_t nan = 0;
        compare(values, reference, d, &differ, &nan);
        total += differ;
      }
      return total;
    };
    // The description's lacked POSITION (vertex_positions: it lacks none).
    for (UINT lacked = 0; s_made && lacked <= vertex_positions; ++lacked) {
      const bool lacks = lacked < vertex_positions;
      std::vector<D3D11_INPUT_ELEMENT_DESC> description_elements = layout;
      std::vector<uint8_t> zeroed = vertex_data;
      if (lacks) {
        const D3D11_INPUT_ELEMENT_DESC lacked_element = layout[lacked];
        const UINT bytes = (lacked_element.Format == DXGI_FORMAT_R16G16B16A16_FLOAT) ? 8 : 4;
        for (UINT v = 0; v < VERTICES; ++v) {
          std::memset(&zeroed[(size_t{v} * vertex_stride) + lacked_element.AlignedByteOffset], 0, bytes);
        }
        // dx_make_layout: the shader's input the description lacks, after the description's elements, at slot 15.
        description_elements.erase(description_elements.begin() + lacked);
        description_elements.push_back({.SemanticName = "POSITION",
                                        .SemanticIndex = lacked,
                                        .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                        .InputSlot = 15,
                                        .AlignedByteOffset = 0,
                                        .InputSlotClass = D3D11_INPUT_PER_VERTEX_DATA,
                                        .InstanceDataStepRate = 0});
      }
      ComPtr<ID3D11InputLayout> description_layout;
      ComPtr<ID3D11Buffer> zeroed_buffer;
      if (FAILED(device->CreateInputLayout(description_elements.data(), UINT(description_elements.size()),
                                           game_vs.data(), game_vs.size(), description_layout.GetAddressOf()))
          || !make_buffer(zeroed.data(), UINT(zeroed.size()), D3D11_BIND_VERTEX_BUFFER, 0, &zeroed_buffer)) {
        std::printf("  S could not make the description's layout (POSITION%u lacked)\n", lacked);
        s_ok = false;
        break;
      }
      ia_vertices = zeroed_buffer.Get();
      ia_layout = input_layout.Get();
      ia_slot_15 = nullptr;
      const auto capture_reference = per_draw_capture(capture_vs.Get(), capture_gs.Get());
      const std::array<std::vector<uint32_t>, 3> references = {
          capture_reference, per_draw_capture(cut_out_vs.Get(), cut_out_gs.Get()), capture_reference};
      ia_vertices = vertex_buffer.Get();
      ia_layout = description_layout.Get();
      ia_slot_15 = zero_buffer.Get();
      const auto with_zeros = through_paths();
      ia_slot_15 = one_buffer.Get();
      const auto with_ones = through_paths();
      // B's IA again (this description's layout is released with this pass).
      ia_layout = input_layout.Get();
      ia_slot_15 = nullptr;
      // A failed read back is all zeros: a reference without a non-zero word fails.
      const bool references_made = std::ranges::all_of(references, [](const std::vector<uint32_t>& reference) {
        return std::ranges::any_of(reference, [](uint32_t word) { return word != 0; });
      });
      bool s1 = references_made;
      bool s2 = true;
      std::string zeros_line;
      std::string ones_line;
      for (size_t path = 0; path < PATHS.size(); ++path) {
        const uint64_t zeros_differ = differing(with_zeros[path], references[path]);
        const uint64_t ones_differ = differing(with_ones[path], references[path]);
        const bool reads_it = lacks && path_reads[path][lacked] != 0;
        s1 = s1 && zeros_differ == 0;
        s2 = s2 && ((ones_differ > 0) == reads_it);
        zeros_line += std::format(", {} {} ({})", PATHS[path], zeros_differ, (reads_it ? "read" : "unread"));
        ones_line += std::format(", {} {} ({})", PATHS[path], ones_differ, (reads_it ? "read: > 0" : "unread: 0"));
      }
      const std::string described = (lacks ? std::format("POSITION{} lacked", lacked) : std::string("nothing lacked"));
      std::printf("  S1 %s, slot 15 zeros%s of %u corners differ (0), references non-zero: %s\n", described.c_str(),
                  zeros_line.c_str(), drawn_corners, (references_made ? "yes" : "NO"));
      std::printf("  S2 CONTROL %s, slot 15 ones%s\n", described.c_str(), ones_line.c_str());
      s_ok = s_ok && s1 && s2;
    }
  }
  const bool passed = b1_ok && b2_ok && b3_ok && v_ok && s_ok;
  std::printf("  %s\n", passed ? "PASSED" : "FAILED");
  return passed;
}

// G's second half (see the top): the ground rows of one add-on.
struct GroundGame {
  const char* name;
  const char* pack;
  size_t rows;                 // the add-on's ground rows, at least
  std::vector<float> first;    // b1
  std::vector<float> second;   // b2
};

static bool CheckGrounds(const GroundGame& game, const std::string& dump_root, const std::string& build32_root, const std::string& tree_root) {
  using Microsoft::WRL::ComPtr;
  constexpr size_t VERTICES = 256;
  constexpr float PUSH = 0.09f;
  const auto addon = Load(std::format("{}\\src\\games\\{}\\addon.cpp", tree_root, game.pack));
  const std::string source(addon.begin(), addon.end());
  ComPtr<ID3D11ShaderResourceView> height_map;
  ComPtr<ID3D11SamplerState> sampler;
  MakeHeightMap(height_map.GetAddressOf(), sampler.GetAddressOf());
  ComPtr<ID3D11Buffer> first;
  ComPtr<ID3D11Buffer> second;
  first.Attach(MakeConstants(game.first));
  second.Attach(MakeConstants(game.second));
  // Over the vertices (no push), 25 m off (about half of it) and 42 m off (all of it).
  std::array<ComPtr<ID3D11Buffer>, 3> cameras;
  constexpr std::array<std::array<float, 3>, 3> PLACES = {{{0.f, 0.f, 0.f}, {0.f, 0.f, 25.f}, {30.f, 0.f, 30.f}}};
  for (size_t place = 0; place < PLACES.size(); ++place) cameras[place].Attach(MakeCamera(PLACES[place]));
  size_t rows = 0;
  bool all = true;
  const std::regex row(R"(\{\.hash = 0x([0-9A-F]{8}), \.capture_shader = __(rt_capture_terrain_\w+))");
  for (auto found = std::sregex_iterator(source.begin(), source.end(), row); found != std::sregex_iterator(); ++found) {
    ++rows;
    const std::string hash = (*found)[1].str();
    const std::string name = (*found)[2].str();
    const bool tessellated = hash == "B1C7E29F";  // its place in TEXCOORD1, the others' in SV_Position (view_projection identity)
    const char* model = (name.find("_sm41") != std::string::npos) ? "vs_4_1" : "vs_4_0";
    const auto vs = Load(std::format("{}\\dump_shader_{}_pack\\cso\\0x{}.{}.cso", dump_root, game.pack, hash, tessellated ? "vs_5_0" : model));
    const auto capture = Load(std::format("{}\\{}.include\\embed\\{}.cso", build32_root, game.pack, name));
    std::printf("G %s %s: %s (%zu vertices)\n", game.name, hash.c_str(), name.c_str(), VERTICES);
    ComPtr<ID3D11ShaderReflection> reflection;
    if (vs.empty() || capture.empty() || FAILED(D3DReflect(vs.data(), vs.size(), IID_PPV_ARGS(reflection.GetAddressOf())))) {
      std::printf("  MISSING a shader's bytes\n");
      all = false;
      continue;
    }
    // POSITION0 the block's grid, POSITION1-3 its rows (x, height, z), the rest unread by the place.
    D3D11_SHADER_DESC desc = {};
    reflection->GetDesc(&desc);
    std::vector<float> vertices;
    for (size_t vertex = 0; vertex < VERTICES; ++vertex) {
      for (UINT input = 0; input < desc.InputParameters; ++input) {
        D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
        reflection->GetInputParameterDesc(input, &parameter);
        std::array<float, 4> value = {Range(0.f, 1.f), Range(0.f, 1.f), Range(0.f, 1.f), Range(0.f, 1.f)};
        if (std::strcmp(parameter.SemanticName, "POSITION") == 0 && parameter.SemanticIndex <= 3) {
          switch (parameter.SemanticIndex) {
            case 0:  value = {Range(0.f, 0.6f), Range(-0.5f, 0.5f), Range(0.f, 0.6f), 1.f}; break;
            case 1:  value = {Range(0.5f, 1.f), 0.f, 0.f, Range(0.f, 0.2f)}; break;
            case 2:  value = {0.f, Range(0.5f, 1.f), 0.f, Range(-1.f, 1.f)}; break;
            default: value = {0.f, 0.f, Range(0.5f, 1.f), Range(0.f, 0.2f)}; break;
          }
        }
        vertices.insert(vertices.end(), value.begin(), value.end());
      }
    }
    const auto places = [&](const std::vector<uint8_t>& shader, size_t place, const char* semantic, UINT index, BYTE components) {
      return StreamOut({.vs = &shader, .vs_constants = {cameras[place].Get(), first.Get(), second.Get()}, .vs_view = height_map.Get(), .vs_sampler = sampler.Get()},
                       vertices, semantic, index, components)
          .values;
    };
    std::array<std::vector<float>, 3> drawn;
    bool made = true;
    for (size_t place = 0; place < drawn.size(); ++place) {
      drawn[place] = places(vs, place, tessellated ? "TEXCOORD" : "SV_Position", tessellated ? 1 : 0, 3);
      made = made && drawn[place].size() == VERTICES * 3;
    }
    const std::vector<float> want = Lower(drawn[0], drawn[2], 3);
    // How many of a capture's values, from over the vertices and from 42 m, are off the lower of the game's two heights (or w not 1); -1: no draw.
    float largest = 0.f;
    const auto off = [&](const std::vector<uint8_t>& shader) {
      int misses = 0;
      largest = 0.f;
      for (const size_t place : {size_t{0}, size_t{2}}) {
        const auto captured = shader.empty() ? std::vector<float>() : places(shader, place, "TEXCOORD", 0, 4);
        if (!made || captured.size() != VERTICES * 4) return -1;
        for (size_t vertex = 0; vertex < VERTICES; ++vertex) {
          for (size_t axis = 0; axis < 3; ++axis) {
            const float miss = std::fabs(captured[(vertex * 4) + axis] - want[(vertex * 3) + axis]);
            largest = std::max(largest, miss);
            misses += (miss <= 1e-5f) ? 0 : 1;
          }
          misses += (captured[(vertex * 4) + 3] == 1.f) ? 0 : 1;
        }
      }
      return misses;
    };
    const int misses = off(capture);
    const float capture_largest = largest;
    const auto ours = places(capture, 2, "TEXCOORD", 0, 4);
    int above = 0;
    int over = 0;
    float push_off = 0.f;
    float push_least = PUSH;
    float push_most = 0.f;
    for (size_t vertex = 0; misses >= 0 && vertex < VERTICES; ++vertex) {
      const float* place = &drawn[0][vertex * 3];
      const float side = (place[1] > 0.f) ? 1.f : -1.f;
      above += (side > 0.f) ? 1 : 0;
      over += (side > 0.f && std::fabs(drawn[2][(vertex * 3) + 1] - ours[(vertex * 4) + 1] - PUSH) < 1e-4f) ? 1 : 0;
      const float push = (drawn[1][(vertex * 3) + 1] - place[1]) * side;
      push_least = std::min(push_least, push);
      push_most = std::max(push_most, push);
      push_off = std::max(push_off, std::fabs(push - (PUSH * std::clamp((std::hypot(place[0], place[2] - PLACES[1][2]) - 20.f) / 10.f, 0.f, 1.f))));
    }
    const int below = static_cast<int>(VERTICES) - above;
    const bool right = misses == 0 && above >= 8 && below >= 8 && over == above && push_off <= 1e-5f;
    std::printf("  the lower of the game's two heights: %d off (0), largest %.2e (<= 1e-5); %d above height 0, %d below (>= 8); the game's push from 25 m %.2f to %.2f cm, "
                "%.2e off 9 cm x its fade (<= 1e-5); CONTROL its ground from 42 m 9 cm over ours in %d (%d)\n",
                misses, capture_largest, above, below, push_least * 100.f, push_most * 100.f, push_off, over, above);
    // The capture's own line, once in its source, and what stands in its place.
    const std::string file = std::format("..\\{}\\{}.{}", game.pack, name, model);
    const auto written = Load(std::format("{}\\src\\games\\{}\\{}.{}.hlsl", tree_root, game.pack, name, model));
    const bool third = std::string(written.begin(), written.end()).find("r3.y = r0.y * 0.09") != std::string::npos;
    const std::string LINE = "r0.y = min(r0.y, 0);";
    struct Fault {
      const char* name;
      std::string line;
      int off;
    };
    const std::array<Fault, 5> faults = {{
        {"as written", LINE, 0},
        {"left out", "r0.y = 0;", below * 2},
        {"doubled", "r0.y = 2 * min(r0.y, 0);", below * 2},
        {"wrong sign", "r0.y = -min(r0.y, 0);", below * 2},
        {"by the camera", std::format("r0.y = saturate(0.1 * (length(camera_position.xz - {}.xz) - 20)) * r0.y;", third ? "r3" : "r2"), static_cast<int>(VERTICES)},
    }};
    bool planted = misses >= 0;
    std::printf("  PLANTED, the push:");
    for (const Fault& fault : faults) {
      const int fault_off = off(CompileTree(tree_root, file, LINE, fault.line));
      planted = planted && fault_off == fault.off;
      std::printf(" %s %d off (%d), by %.3f m;", fault.name, fault_off, fault.off, largest);
    }
    std::printf("\n  %s\n", (right && planted) ? "PASSED" : "FAILED");
    all = all && right && planted;
  }
  if (rows < game.rows) std::printf("G %s: only %zu ground rows read out of its add-on (>= %zu)\n  FAILED\n", game.name, rows, game.rows);
  return all && rows >= game.rows;
}

// K. Rome II's cut-out captures (twrome2/addon.cpp SCENE_SHADERS' cut_out_shader, RT_CAPTURE_UV): each of the 8 unit and 4 rigid
//    vertex shaders' capture with the UV against the game's own (build32's twrome2.include\embed, the dump's bytes), 16 random
//    vertices streamed out, zero constants: the capture's TEXCOORD0.w as two halves is the game's TEXCOORD1.xy (what the alpha
//    tests read) within a half's step. CONTROL: the plain capture's w (the world's) differs.
static bool CheckCutOuts(const std::string& dump_root, const std::string& build32_root) {
  struct CutOut {
    const char* game;
    const char* plain;
    const char* cut_out;
  };
  constexpr std::array<CutOut, 12> CUT_OUTS = {{
      {"0xA30C5E0B.vs_4_0", "rt_capture_unit_sm3_b", "rt_capture_unit_cut_out_sm3_b"},
      {"0x0F1FBD46.vs_4_0", "rt_capture_unit_4_bones_sm3_a", "rt_capture_unit_4_bones_cut_out_sm3_a"},
      {"0x1675B565.vs_4_0", "rt_capture_unit_dismember_sm3", "rt_capture_unit_dismember_cut_out_sm3"},
      {"0x9E564D81.vs_4_0", "rt_capture_unit_4_bones_dismember_sm3", "rt_capture_unit_4_bones_dismember_cut_out_sm3"},
      {"0xA3550981.vs_4_1", "rt_capture_unit_sm41_b", "rt_capture_unit_cut_out_sm41_b"},
      {"0x1CD702E3.vs_4_1", "rt_capture_unit_4_bones_sm41_a", "rt_capture_unit_4_bones_cut_out_sm41_a"},
      {"0x63DB20CA.vs_4_1", "rt_capture_unit_dismember_sm41", "rt_capture_unit_dismember_cut_out_sm41"},
      {"0xF2990459.vs_4_1", "rt_capture_unit_4_bones_dismember_sm41", "rt_capture_unit_4_bones_dismember_cut_out_sm41"},
      {"0x59431BB2.vs_4_0", "rt_capture_rigid_sm3_a", "rt_capture_rigid_cut_out_sm3_a"},
      {"0x658FEA51.vs_4_0", "rt_capture_rigid_sm3_b", "rt_capture_rigid_cut_out_sm3_b"},
      {"0xF343950E.vs_4_1", "rt_capture_rigid_sm41_b", "rt_capture_rigid_cut_out_sm41_b"},
      {"0x3E086AFB.vs_4_0", "rt_capture_rigid_lq", "rt_capture_rigid_cut_out_lq"},
  }};
  constexpr UINT VERTICES = 16;
  const std::array<float, 256 * 4> zeros = {};
  ID3D11Buffer* constants = MakeConstants(zeros);
  const std::string embed = build32_root + "\\twrome2.include\\embed\\";
  size_t values = 0;
  uint64_t misses = 0;
  uint64_t control = 0;
  bool made = true;
  for (const CutOut& cut_out : CUT_OUTS) {
    const auto game = Load(dump_root + "\\dump_shader_twrome2_pack\\cso\\" + cut_out.game + ".cso");
    const auto plain = Load(embed + cut_out.plain + ".cso");
    const auto ours = Load(embed + cut_out.cut_out + ".cso");
    ID3D11ShaderReflection* reflection = nullptr;
    if (game.empty() || plain.empty() || ours.empty()
        || FAILED(D3DReflect(game.data(), game.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(&reflection)))) {
      std::printf("K %s: MISSING the game's or the build's bytes\n", cut_out.game);
      made = false;
      continue;
    }
    D3D11_SHADER_DESC desc = {};
    reflection->GetDesc(&desc);
    UINT inputs = 0;
    for (UINT i = 0; i < desc.InputParameters; ++i) {
      D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
      reflection->GetInputParameterDesc(i, &parameter);
      inputs += (parameter.SystemValueType == D3D_NAME_UNDEFINED) ? 1u : 0u;
    }
    reflection->Release();
    std::vector<float> vertices;
    for (UINT k = 0; k < VERTICES * inputs * 4; ++k) vertices.push_back(Range(0.f, 1.f));
    const Streamed uv = StreamOut({.vs = &game, .vs_constants = {constants, constants, constants}}, vertices, "TEXCOORD", 1, 2);
    const Draw capture = {.vs = &ours, .vs_constants = {constants, constants, constants}, .stride = inputs * 16};
    const Streamed with_uv = StreamOut(capture, vertices, "TEXCOORD", 0, 4);
    const Streamed without = StreamOut({.vs = &plain, .vs_constants = {constants, constants, constants}, .stride = inputs * 16}, vertices, "TEXCOORD", 0, 4);
    if (uv.values.size() != VERTICES * 2 || with_uv.values.size() != VERTICES * 4 || without.values.size() != VERTICES * 4) {
      std::printf("K %s: stream output sizes %zu / %zu / %zu\n", cut_out.game, uv.values.size(), with_uv.values.size(), without.values.size());
      made = false;
      continue;
    }
    for (UINT vertex = 0; vertex < VERTICES; ++vertex) {
      const uint32_t packed = std::bit_cast<uint32_t>(with_uv.values[(vertex * 4) + 3]);
      const uint32_t plain_packed = std::bit_cast<uint32_t>(without.values[(vertex * 4) + 3]);
      for (UINT axis = 0; axis < 2; ++axis) {
        const float game_uv = uv.values[(vertex * 2) + axis];
        const float step = std::abs(HalfValue(HalfBits(game_uv) + 1u) - HalfValue(HalfBits(game_uv)));
        ++values;
        misses += (std::abs(game_uv - HalfValue((packed >> (axis * 16)) & 0xFFFFu)) > step * 1.01f) ? 1u : 0u;
        control += (std::abs(game_uv - HalfValue((plain_packed >> (axis * 16)) & 0xFFFFu)) > step * 1.01f) ? 1u : 0u;
      }
    }
  }
  constants->Release();
  const bool passed = made && values == CUT_OUTS.size() * VERTICES * 2 && misses == 0 && control > 0;
  std::printf("K Rome II cut-outs: 12 captures with the UV against the game's TEXCOORD1, %zu values, %llu off by more than a half's step; "
              "CONTROL the plain captures: %llu differ\n  %s\n",
              values, static_cast<unsigned long long>(misses), static_cast<unsigned long long>(control), passed ? "PASSED" : "FAILED");
  return passed;
}

// L. The cut-out alpha tests of Rome II, Attila and Thrones: every pixel shader the rays take as a unit cut-out (each game's
//    UNIT_CUT_OUT_PIXEL_SHADERS, read from <tree>\src\games\<game>\addon.cpp: their ps30_gbuffer* and ps30_alpha_overlay*
//    builds) and Rome II's rigid objects' shadow alpha test 17CAF4B6, the game's bytes (its dump, else a pack cut folder:
//    blood.pack's shaders the dumps lack) on a 3840 x 2160 target: every input the pixel's u ((x + 0.5) / 3840, v the
//    row's, z -1, w 1: the blood ones' v9.x < v9.z discards nothing), t0 a 256 x 1 R8G8B8A8_UNORM ramp (alpha x / 255:
//    each alpha column 15 pixels wide), point samplers, nothing else bound. Each discards exactly the columns whose alpha
//    is below its game's cut-off, every pixel of a column or none (a column part discarded counts as apart): the units'
//    128 / 255 (their literal 0xBF008081, the disassembly's -0.501961: alpha 0 - 127 / 255, as the helper's 0.5),
//    17CAF4B6's 0.35 (0 - 89 / 255). Printed beside it: what the rays' cut-offs leave apart (the units at the helper's
//    0.5; the rigid rows at their alpha_cutoff 0.35, a cut-out counting as foliage there).
//    CONTROLS: the overlay without its clip (ps30_alpha_overlay_no_clip_no_faction_colour: Rome II's 418A12B2, Attila's and
//    Thrones' 173C681F) discards no column; 17CAF4B6 at the units' cut-off differs.
static bool CheckCutOutAlphaTests(const std::string& dump_root, const std::string& tree_root, const std::vector<std::string>& cut_folders) {
  using Microsoft::WRL::ComPtr;
  constexpr UINT COLUMNS = 256;  // the ramp's alpha values
  constexpr UINT TARGET_WIDTH = 3840;
  constexpr UINT TARGET_HEIGHT = 2160;
  constexpr UINT BAND = TARGET_WIDTH / COLUMNS;  // a column's pixels across
  static_assert(TARGET_WIDTH % COLUMNS == 0);
  constexpr float UNIT_CUTOFF = 128.f / 255.f;  // the units' `add r, alpha, l(-0.501961)` (0xBF008081), discard below 0
  constexpr float RIGID_CUTOFF = 0.35f;      // 17CAF4B6's `add r, alpha, l(-0.350000)`
  constexpr float HELPER_CUTOFF = 0.5f;      // rt_scene_data.hlsli LEAF_ALPHA_CUTOFF
  std::array<uint8_t, COLUMNS * 4> ramp = {};
  for (UINT x = 0; x < COLUMNS; ++x) ramp[(x * 4) + 3] = static_cast<uint8_t>(x);
  const D3D11_TEXTURE2D_DESC ramp_desc = {COLUMNS, 1, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0};
  const D3D11_SUBRESOURCE_DATA ramp_data = {ramp.data(), COLUMNS * 4, 0};
  ComPtr<ID3D11Texture2D> ramp_texture;
  ComPtr<ID3D11ShaderResourceView> ramp_view;
  device->CreateTexture2D(&ramp_desc, &ramp_data, ramp_texture.GetAddressOf());
  device->CreateShaderResourceView(ramp_texture.Get(), nullptr, ramp_view.GetAddressOf());
  D3D11_SAMPLER_DESC point_desc = {};
  point_desc.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
  point_desc.AddressU = point_desc.AddressV = point_desc.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
  point_desc.MaxLOD = D3D11_FLOAT32_MAX;
  ComPtr<ID3D11SamplerState> point;
  device->CreateSamplerState(&point_desc, point.GetAddressOf());
  const std::array<ID3D11SamplerState*, D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT> samplers = [&] {
    std::array<ID3D11SamplerState*, D3D11_COMMONSHADER_SAMPLER_SLOT_COUNT> all = {};
    all.fill(point.Get());
    return all;
  }();
  const D3D11_TEXTURE2D_DESC target_desc = {TARGET_WIDTH, TARGET_HEIGHT, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET, 0, 0};
  D3D11_TEXTURE2D_DESC staging_desc = target_desc;
  staging_desc.Usage = D3D11_USAGE_STAGING;
  staging_desc.BindFlags = 0;
  staging_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> target;
  ComPtr<ID3D11Texture2D> staging;
  ComPtr<ID3D11RenderTargetView> target_view;
  device->CreateTexture2D(&target_desc, nullptr, target.GetAddressOf());
  device->CreateTexture2D(&staging_desc, nullptr, staging.GetAddressOf());
  device->CreateRenderTargetView(target.Get(), nullptr, target_view.GetAddressOf());
  // Per column what a pixel shader (the game's dump, else a cut folder; any target) discards: 1 every pixel, 0 none, -1
  // some; empty: no bytes or no draw.
  const auto discarded = [&](const std::string& game, uint32_t hash) -> std::vector<int> {
    std::vector<uint8_t> code;
    std::vector<std::string> folders = {std::format("{}\\dump_shader_{}_pack\\cso", dump_root, game)};
    folders.insert(folders.end(), cut_folders.begin(), cut_folders.end());
    for (const std::string& folder : folders) {
      for (const char* target_name : {"ps_4_0", "ps_4_1", "ps_5_0"}) {
        if (code.empty()) code = Load(std::format("{}\\0x{:08X}.{}.cso", folder, hash, target_name));
      }
    }
    ComPtr<ID3D11ShaderReflection> reflection;
    if (code.empty() || FAILED(D3DReflect(code.data(), code.size(), IID_PPV_ARGS(reflection.GetAddressOf())))) return {};
    D3D11_SHADER_DESC desc = {};
    reflection->GetDesc(&desc);
    std::string outputs;
    std::string body;
    for (UINT i = 0; i < desc.InputParameters; ++i) {
      D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
      reflection->GetInputParameterDesc(i, &parameter);
      if (parameter.SystemValueType != D3D_NAME_UNDEFINED) continue;
      outputs += std::format(", out float4 o{} : {}{}", i, parameter.SemanticName, parameter.SemanticIndex);
      body += std::format(" o{} = t;", i);
    }
    const std::string source = "void main(uint id : SV_VertexID, out float4 p : SV_Position" + outputs
                               + ") { float2 uv = float2((id << 1) & 2, id & 2); p = float4(uv * float2(2, -2) + float2(-1, 1), 0.5, 1);"
                                 " float4 t = float4(uv, -1, 1);"
                               + body + " }";
    ComPtr<ID3DBlob> blob;
    ComPtr<ID3DBlob> errors;
    ComPtr<ID3D11VertexShader> vertex_shader;
    ComPtr<ID3D11PixelShader> pixel_shader;
    if (FAILED(D3DCompile(source.c_str(), source.size(), nullptr, nullptr, nullptr, "main", "vs_4_0", 0, 0, blob.GetAddressOf(), errors.GetAddressOf()))
        || FAILED(device->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, vertex_shader.GetAddressOf()))
        || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, pixel_shader.GetAddressOf()))) {
      return {};
    }
    context->ClearState();
    constexpr std::array<float, 4> SENTINEL = {-7.f, -7.f, -7.f, -7.f};
    context->ClearRenderTargetView(target_view.Get(), SENTINEL.data());
    const D3D11_VIEWPORT viewport = {0.f, 0.f, float(TARGET_WIDTH), float(TARGET_HEIGHT), 0.f, 1.f};
    context->RSSetViewports(1, &viewport);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(vertex_shader.Get(), nullptr, 0);
    context->PSSetShader(pixel_shader.Get(), nullptr, 0);
    context->PSSetShaderResources(0, 1, ramp_view.GetAddressOf());
    context->PSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
    context->OMSetRenderTargets(1, target_view.GetAddressOf(), nullptr);
    context->Draw(3, 0);
    context->ClearState();
    context->CopyResource(staging.Get(), target.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return {};
    std::vector<UINT> discards(COLUMNS, 0);
    for (UINT y = 0; y < TARGET_HEIGHT; ++y) {
      const auto* row = reinterpret_cast<const float*>(static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch));
      for (UINT x = 0; x < TARGET_WIDTH; ++x) discards[x / BAND] += SameBits(row + (size_t{x} * 4), SENTINEL.data(), 4) ? 1 : 0;
    }
    context->Unmap(staging.Get(), 0);
    std::vector<int> columns(COLUMNS);
    for (UINT x = 0; x < COLUMNS; ++x) {
      if (discards[x] == BAND * TARGET_HEIGHT) {
        columns[x] = 1;
      } else {
        columns[x] = (discards[x] == 0 ? 0 : -1);
      }
    }
    return columns;
  };
  // The columns a cut-off discards (the game's arithmetic: alpha - cut-off < 0), and how many of `columns` it leaves apart.
  const auto apart = [&](const std::vector<int>& columns, float cutoff) {
    int count = 0;
    for (UINT x = 0; x < COLUMNS; ++x) {
      const bool cut_off = ((static_cast<float>(x) / 255.f) - cutoff < 0.f);
      count += (columns[x] != (cut_off ? 1 : 0)) ? 1 : 0;
    }
    return count;
  };
  bool all = true;
  for (const auto& [game, name, no_clip] : {std::tuple{"twrome2", "Rome II", 0x418A12B2u}, std::tuple{"twattila", "Attila", 0x173C681Fu},
                                            std::tuple{"twthronesofbritannia", "Thrones", 0x173C681Fu}}) {
    const auto text = Load(std::format("{}\\src\\games\\{}\\addon.cpp", tree_root, game));
    std::smatch table;
    const std::string source(text.begin(), text.end());
    std::vector<uint32_t> rows;
    if (std::regex_search(source, table, std::regex(R"(UNIT_CUT_OUT_PIXEL_SHADERS = \{([^}]*)\})"))) {
      const std::string body = table[1].str();
      const std::regex literal("0x([0-9A-Fa-f]{8})");
      for (auto found = std::sregex_iterator(body.begin(), body.end(), literal); found != std::sregex_iterator(); ++found) {
        rows.push_back(static_cast<uint32_t>(std::stoul((*found)[1].str(), nullptr, 16)));
      }
    }
    int units = 0;
    int units_apart = 0;
    int helper_apart = 0;
    bool made = !rows.empty();
    for (const uint32_t hash : rows) {
      const std::vector<int> columns = discarded(game, hash);
      if (columns.empty()) {
        std::printf("L %s %08X: MISSING its bytes or no draw\n", name, hash);
        made = false;
        continue;
      }
      ++units;
      const int off = apart(columns, UNIT_CUTOFF);
      if (off != 0) std::printf("L %s %08X: %d columns apart from alpha < 128 / 255\n", name, hash, off);
      units_apart += off;
      helper_apart = std::max(helper_apart, apart(columns, HELPER_CUTOFF));
    }
    const std::vector<int> control = discarded(game, no_clip);
    if (control.empty()) made = false;
    const int control_discarded = control.empty() ? -1 : static_cast<int>(COLUMNS - std::ranges::count(control, 0));
    bool passed = made && units == static_cast<int>(rows.size()) && units_apart == 0 && control_discarded == 0;
    std::printf("L %s cut-out alpha tests: %d of %zu unit PS discard exactly alpha < 128 / 255 (%d columns apart); the units at the "
                "helper's %g at most %d column apart; CONTROL %08X (no clip) discards %d of %u",
                name, units, rows.size(), units_apart, HELPER_CUTOFF, helper_apart, no_clip, control_discarded, COLUMNS);
    if (std::string(game) == "twrome2") {
      const std::vector<int> rigid = discarded(game, 0x17CAF4B6);
      const int rigid_apart = rigid.empty() ? -1 : apart(rigid, RIGID_CUTOFF);
      const int rigid_at_helper = rigid.empty() ? -1 : apart(rigid, HELPER_CUTOFF);
      const int rigid_at_units = rigid.empty() ? -1 : apart(rigid, UNIT_CUTOFF);
      passed = passed && rigid_apart == 0 && rigid_at_units > 0;
      std::printf("; 17CAF4B6 alpha < %g (%d apart, the rigid rows' alpha_cutoff; at the helper's %g it would be %d), CONTROL at the "
                  "units' cut-off %d apart",
                  RIGID_CUTOFF, rigid_apart, HELPER_CUTOFF, rigid_at_helper, rigid_at_units);
    }
    std::printf("\n  %s\n", passed ? "PASSED" : "FAILED");
    all = all && passed;
  }
  return all;
}

int main(int argc, char** argv) {
  if (argc < 5) {
    std::printf("tests.exe <dump root> <build root> <build32 root> <tree root> [<cut folders>]\n");
    return 2;
  }
  const std::string root = argv[1];
  const std::string build_root = argv[2];
  const std::string build32_root = argv[3];
  const std::string tree_root = argv[4];
  std::vector<std::string> cut_folders;
  if (argc > 5) {
    std::stringstream list(argv[5]);
    for (std::string folder; std::getline(list, folder, ';');) {
      if (!folder.empty()) cut_folders.push_back(folder);
    }
  }
  const char* parts = std::getenv("RAYS_CAPTURES_PARTS");
  if (parts != nullptr) renodx_test::PartNames(parts, {"A", "B", "G", "K", "L", "T"});
  const auto runs = [&](char part) { return parts == nullptr || std::strchr(parts, part) != nullptr; };
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context))) {
    std::printf("no device\n");
    return 2;
  }
  struct Pair {
    const char* game;
    const char* pack;
    const char* vs;
    const char* gs;
  };
  const std::array<Pair, 5> pairs = {{
      {"Warhammer sm4.0", "twwarhammer", "0x381E079E.vs_4_0", "0x12D3A4BC.gs_4_0"},
      {"Warhammer sm4.1", "twwarhammer", "0x883D12E7.vs_4_1", "0xD6954DFC.gs_4_1"},
      {"Troy", "twtroy", "0x370A7440.vs_5_0", "0xDC05F551.gs_5_0"},
      {"Warhammer II", "twwarhammer2", "0x370A7440.vs_5_0", "0x29E8BDF7.gs_5_0"},
      {"Pharaoh", "twpharaohdynasties", "0x370A7440.vs_5_0", "0x27A16995.gs_5_0"},
  }};
  // The soldiers: POSITION0 (place, w the atlas column's offset), POSITION1 (the cell's corner, w < 0: flat on the ground),
  // POSITION2 (x height, z half width), TEXCOORD0 (y across / z back for a flat one, w lift), TEXCOORD1 (passed through),
  // TEXCOORD2 (passed through), TEXCOORD3 (the cell's size, some wrapping the atlas's row).
  std::vector<float> soldiers;
  for (UINT soldier = 0; soldier < SOLDIERS; ++soldier) {
    const bool flat = (soldier % 2) == 1;
    const std::array<float, 28> inputs = {
        Range(-50.f, 50.f), Range(-5.f, 5.f), Range(-50.f, 50.f), Range(0.f, 7.f),
        Range(0.f, 1.f), Range(0.f, 1.f), Range(-1.f, 1.f), flat ? -Range(0.f, 1.f) : Range(0.f, 0.2f),
        Range(1.f, 2.5f), Range(-1.f, 1.f), Range(0.2f, 1.f), Range(-1.f, 1.f),
        Range(-1.f, 1.f), Range(0.1f, 1.f), Range(0.1f, 1.f), Range(-0.2f, 0.2f),
        Range(-1.f, 1.f), Range(-1.f, 1.f), Range(-1.f, 1.f), Range(-1.f, 1.f),
        Range(-1.f, 1.f), Range(-1.f, 1.f), 0.f, 0.f,
        Range(0.05f, 0.2f), Range(0.05f, 0.2f), 0.f, 0.f,
    };
    soldiers.insert(soldiers.end(), inputs.begin(), inputs.end());
  }
  const std::array<float, 3> toward_sun = {0.6f, 0.f, 0.8f};
  ID3D11Buffer* sun_camera = MakeCamera({toward_sun[0] * 1.0e6f, 0.f, toward_sun[2] * 1.0e6f});
  ID3D11Buffer* turned_camera = MakeCamera({-toward_sun[2] * 1.0e6f, 0.f, toward_sun[0] * 1.0e6f});
  // rt_sun: texel 0 the way to the sun.
  const std::array<float, 4> sun_texel = {toward_sun[0], toward_sun[1], toward_sun[2], 0.f};
  const D3D11_TEXTURE2D_DESC sun_desc = {1, 1, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, {1, 0}, D3D11_USAGE_IMMUTABLE, D3D11_BIND_SHADER_RESOURCE, 0, 0};
  const D3D11_SUBRESOURCE_DATA sun_data = {sun_texel.data(), 16, 16};
  ID3D11Texture2D* sun_texture = nullptr;
  ID3D11ShaderResourceView* rt_sun = nullptr;
  device->CreateTexture2D(&sun_desc, &sun_data, &sun_texture);
  device->CreateShaderResourceView(sun_texture, nullptr, &rt_sun);
  const std::span<const uint8_t> capture_gs(__rt_capture_imposter_gs, sizeof(__rt_capture_imposter_gs));

  bool all = true;
  for (const Pair& pair : pairs) {
    if (!runs('A')) break;
    const std::string folder = root + "\\dump_shader_" + pair.pack + "_pack\\cso\\";
    const auto vs = Load(folder + pair.vs + ".cso");
    const auto gs = Load(folder + pair.gs + ".cso");
    std::printf("%s: vs %s + gs %s\n", pair.game, pair.vs, pair.gs);
    if (vs.empty() || gs.empty()) {
      std::printf("  MISSING the game's bytes\n");
      all = false;
      continue;
    }
    const Draw game = {.vs = &vs, .gs = gs, .vs_constants = {sun_camera}};
    const Streamed world = StreamOut(game, soldiers, "TEXCOORD", 2, 4);
    const Streamed uv = StreamOut(game, soldiers, "TEXCOORD", 1, 2);
    const Streamed turned = StreamOut({.vs = &vs, .gs = gs, .vs_constants = {turned_camera}}, soldiers, "TEXCOORD", 2, 4);
    const Streamed capture = StreamOut({.vs = &vs, .gs = capture_gs, .vs_constants = {sun_camera}, .gs_view = rt_sun}, soldiers, "TEXCOORD", 0, 4);
    const size_t corners = capture.values.size() / 4;
    const bool ok = corners == SOLDIERS * 6 && world.values.size() == corners * 4 && uv.values.size() == corners * 2 && turned.values.size() == corners * 4;
    double largest = 0.0;
    double largest_turned = 0.0;
    uint64_t uv_off = 0;
    uint64_t uv_cut_off = 0;
    for (size_t corner = 0; ok && corner < corners; ++corner) {
      for (size_t axis = 0; axis < 3; ++axis) {
        largest = std::max(largest, std::abs(double(world.values[(corner * 4) + axis]) - capture.values[(corner * 4) + axis]));
        largest_turned = std::max(largest_turned, std::abs(double(turned.values[(corner * 4) + axis]) - capture.values[(corner * 4) + axis]));
      }
      const uint32_t packed = std::bit_cast<uint32_t>(capture.values[(corner * 4) + 3]);
      for (size_t axis = 0; axis < 2; ++axis) {
        const float game_uv = uv.values[(corner * 2) + axis];
        const float captured = HalfValue((packed >> (axis * 16)) & 0xFFFFu);
        // The nearest half (RT_CAPTURE_UV_NEAREST; its own float of the UV may be a few of a float's last bits apart). The CONTROL: cut off.
        const float step = std::abs(HalfValue(HalfBits(game_uv) + 1u) - HalfValue(HalfBits(game_uv)));
        if (std::abs(game_uv - captured) > step * 0.505f) ++uv_off;
        if (std::abs(game_uv - HalfValue(HalfBits(game_uv))) > step * 0.505f) ++uv_cut_off;
      }
    }
    const bool a = ok && largest <= 2e-4;
    const bool u = ok && uv_off == 0;
    const bool n = capture.primitives == SOLDIERS * 2;
    const bool c = ok && largest_turned > 0.1 && uv_cut_off > corners / 2;
    std::printf("  A corners %zu (%u), largest difference %.2e m (<= 2e-4)\n", corners, SOLDIERS * 6, largest);
    std::printf("  U UVs off by more than half a half's step: %llu (0); CONTROL cut off: %llu (> %zu)\n", static_cast<unsigned long long>(uv_off),
                static_cast<unsigned long long>(uv_cut_off), corners / 2);
    std::printf("  N the capture's triangles %llu (%u: 2 a soldier)\n", static_cast<unsigned long long>(capture.primitives), SOLDIERS * 2);
    std::printf("  C CONTROL the camera turned 90 degrees: largest difference %.2f m (> 0.1)\n", largest_turned);
    const bool passed = a && u && n && c;
    std::printf("  %s\n", passed ? "PASSED" : "FAILED");
    all = all && passed;
  }
  // rigid_config_PS's g_tesselation_factor: Warhammer's and Rome II's at offset 20, Warhammer II's at 16, Warhammer III's at 3 (its
  // hull shader's cb1[0].w, the domain shader's displacement cb1[1].x; its vertex shaders read them at cb2, the wind at cb1, both
  // bound here).
  const std::array<TessellatedGame, 4> tessellated = {{
      {"Warhammer", "twwarhammer", "0xE168387B.vs_5_0", "0xF04A8DF4.hs_5_0", "0x7C266A97.ds_5_0", "rt_capture_rigid_standard_sm41",
       "motion_record_rigid_rigidambientmapfiremesh_f6db", 5},
      {"Warhammer II", "twwarhammer2", "0x4CC2D68F.vs_5_0", "0xEB3218C8.hs_5_0", "0xC92A2D5F.ds_5_0", "rt_capture_rigid_standard",
       "motion_record_rigid_rigidstandard_16af", 4},
      {"Warhammer III D5D2905E", "twwarhammer3", "0xD5D2905E.vs_5_0", "0xFE7929BE.hs_5_0", "0x187E9195.ds_5_0", "rt_capture_rigid", "rt_rows_rigid", 3, 1},
      {"Warhammer III 958EC025", "twwarhammer3", "0x958EC025.vs_5_0", "0xFE7929BE.hs_5_0", "0x187E9195.ds_5_0", "rt_capture_rigid", "rt_rows_rigid", 3, 1},
  }};
  for (const TessellatedGame& game : tessellated) {
    if (!runs('T')) break;
    all = CheckTessellated(game, root, build_root) && all;
  }
  if (runs('T')) {
    all = CheckTessellated({"Rome II", "twrome2", "0xE51A2D2A.vs_5_0", "0xE2BF92FC.hs_5_0", "0xA13A267D.ds_5_0",
                            "rt_capture_rigid_sm41_b", "motion_record_rigid_sm41_b", 5, 0, true},
                           root, build32_root)
          && all;
  }
  if (runs('G')) all = CheckTerrain(root, build32_root) && all;
  if (runs('K')) all = CheckCutOuts(root, build32_root) && all;
  if (runs('L')) all = CheckCutOutAlphaTests(root, tree_root, cut_folders) && all;
  for (const BatchedFamily& family : {
           BatchedFamily{"Attila main units sm3", "0x5F9CD405.vs_4_0", "rt_capture_unit_sm3", "rt_batch_unit_sm3"},
           BatchedFamily{"Attila main units sm4.1", "0xA691CFF4.vs_4_1", "rt_capture_unit_sm41", "rt_batch_unit_sm41"},
           BatchedFamily{"Attila dismember units sm3", "0xDAC80ECC.vs_4_0", "rt_capture_unit_dismember_sm3", "rt_batch_unit_dismember_sm3", false, nullptr,
                         "rt_capture_unit_dismember_cut_out_sm3"},
           BatchedFamily{"Attila dismember units sm4.1", "0xEA1AEB0E.vs_4_1", "rt_capture_unit_dismember_sm41", "rt_batch_unit_dismember_sm41", false, nullptr,
                         "rt_capture_unit_dismember_cut_out_sm41"},
           BatchedFamily{"Attila 4-bone units sm3", "0x0ECFE74C.vs_4_0", "rt_capture_unit_4_bones_sm3",
                         "rt_batch_unit_4_bones_sm3", true, "rt_capture_unit_4_bones_cut_out_sm3"},
           BatchedFamily{"Attila 4-bone units sm4.1", "0x372628AB.vs_4_1", "rt_capture_unit_4_bones_sm41",
                         "rt_batch_unit_4_bones_sm41", true, "rt_capture_unit_4_bones_cut_out_sm41"},
           BatchedFamily{"Attila 4-bone dismember units sm3", "0xC2AA8FDA.vs_4_0", "rt_capture_unit_4_bones_dismember_sm3",
                         "rt_batch_unit_4_bones_dismember_sm3", true,
                         "rt_capture_unit_4_bones_dismember_cut_out_sm3", "rt_capture_unit_4_bones_dismember_cut_out_sm3"},
           BatchedFamily{"Attila 4-bone dismember units sm4.1", "0x31B66A15.vs_4_1", "rt_capture_unit_4_bones_dismember_sm41",
                         "rt_batch_unit_4_bones_dismember_sm41", true,
                         "rt_capture_unit_4_bones_dismember_cut_out_sm41", "rt_capture_unit_4_bones_dismember_cut_out_sm41"}}) {
    if (!runs('B')) break;
    all = CheckBatchedUnits(family, root, build32_root, tree_root) && all;
  }
  // Last: the parts above keep their random numbers.
  if (runs('G')) {
    std::vector<float> thrones(GROUND_HEIGHTS.begin(), GROUND_HEIGHTS.end());
    thrones.insert(thrones.end(), GROUND_BLOCK.begin(), GROUND_BLOCK.begin() + 4);
    thrones.insert(thrones.end(), {1.f, 1.f, 1.f, 1.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f});  // the world 1 m wide, its uv as is
    for (const GroundGame& game : {GroundGame{"Rome II", "twrome2", 7, {GROUND_BLOCK.begin(), GROUND_BLOCK.end()}, {GROUND_HEIGHTS.begin(), GROUND_HEIGHTS.end()}},
                                   GroundGame{"Thrones", "twthronesofbritannia", 8, thrones, {0.f, 0.f, 0.f, 0.f}}}) {
      all = CheckGrounds(game, root, build32_root, tree_root) && all;
    }
  }
  std::printf("%s\n", all ? "ALL PASSED" : "SOME FAILED");
  return all ? 0 : 1;
}
