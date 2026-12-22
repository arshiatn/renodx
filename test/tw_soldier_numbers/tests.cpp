/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * The soldiers' two numbers (R-2397: dxbc.hpp's TrimOutputs, AddDrawNumbers, AddDrawNumbersToPixel, FastGeometryShader) drawn on the card with
 * the game's own compiled shaders: its 8 soldier vertex shaders x every pattern of parts the G-buffer pixel shaders behind them read (43), and
 * each of the 8 untrimmed, x every one of those pixel shaders that fits (216); or the TDD mod's own 8 x the same and its own 15.
 *
 * Each picture 512 x 512 in the game's formats (targets 0 to 2 of 8 bits, 3 the depth as a 32-bit float, 4 whole numbers), three soldiers over each other, two small meshes (one drawn with a base vertex, one with indices from 40,000 on):
 * - the game's pair; the same again ("again": the card repeats itself); the same pair one soldier after the other, the stencil keeping which: whose pixel it is, from the game's shaders alone;
 * - "trim": the trimmed vertex shader alone;
 * - "primitive": SV_PrimitiveID read by the pixel shader: which triangle a pixel shows;
 * - "vertex": our vertex number; "explicit", "converted", "forced": NVIDIA's three functions (nvapi.h of R620);
 * - "order": the third of three pictures in one submission, its targets cleared right before it (only told: this card loses whole tiles there, the
 *   game's own shaders' too) and cleared before the other two (what the add-on has to do: nothing may be lost).
 * Bars, in every pixel of every draw:
 * - B-PIC: the targets, the depth and the stencil are the game's bits.
 * - B-NUM: the record is the soldier's, the number SV_PrimitiveID's (for "vertex" that triangle's first corner), the mark 2 + depth.
 * Controls that must fail: our vertex number + 1; the triangle number + 1 at the LAST of the 44 geometry shaders alone (one more in the pixel
 * shader behind it, the geometry shader is the good one); outputs clamped by another instruction; one read part trimmed. Both numbers in
 * register 12 is checked in bytes alone: IsFastGeometryShader refuses it, so it is never made or drawn.
 *
 * NVIDIA's functions get only what IsFastGeometryShader takes ("converted": the three-vertex sibling of such a shader), after NVIDIA's support
 * query said yes. The three unfit shaders are only MADE, never drawn: one with two vertices kept took the whole card down (12-22 00:35).
 */

#include <windows.h>
#include <d3d11_1.h>
#include <d3d11sdklayers.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "src/games/twattila/nvapi.hpp"
#include "test/part_names.hpp"
#include "test/tw_device.hpp"
#include "test/tw_soldier_numbers/shaders.hpp"

using Microsoft::WRL::ComPtr;
using namespace soldier_numbers;

namespace {

constexpr UINT PICTURE_SIZE = 512;
constexpr UINT INSTANCES = 3;
constexpr UINT START_INSTANCE = 2;  // the draw's place in the instance buffer: SV_InstanceID does not know it
constexpr uint32_t FIRST_RECORD = 100032;
constexpr UINT DRAWN = 0x55;
constexpr UINT TARGETS = 5;
constexpr UINT INSTANCE_FLOATS = 30;
constexpr UINT MAX_ROWS = 40000;
constexpr uint32_t COPY_SOURCE = 0x00201E46u;  // a geometry shader's v[corner][register].xyzw
constexpr uint32_t PIXELS_NEEDED = 2000;  // a draw that shows less proves nothing

void Require(HRESULT result, const char* what) {
  if (SUCCEEDED(result)) return;
  std::printf("FAIL %s: %08lx\n", what, static_cast<unsigned long>(result));
  std::exit(3);
}

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;

ComPtr<ID3D11Buffer> MakeBuffer(const void* data, UINT size, UINT bind) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = size, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
  const D3D11_SUBRESOURCE_DATA start = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  Require(device->CreateBuffer(&desc, &start, buffer.GetAddressOf()), "a buffer");
  return buffer;
}

struct Texture {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11RenderTargetView> target;
  ComPtr<ID3D11ShaderResourceView> view;
};

Texture MakeTarget(DXGI_FORMAT format, DXGI_FORMAT target_format, DXGI_FORMAT view_format) {
  Texture made;
  const D3D11_TEXTURE2D_DESC desc = {.Width = PICTURE_SIZE, .Height = PICTURE_SIZE, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE};
  Require(device->CreateTexture2D(&desc, nullptr, made.texture.GetAddressOf()), "a target");
  const D3D11_RENDER_TARGET_VIEW_DESC target = {.Format = target_format, .ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D};
  Require(device->CreateRenderTargetView(made.texture.Get(), &target, made.target.GetAddressOf()), "a target's view");
  const D3D11_SHADER_RESOURCE_VIEW_DESC view = {.Format = view_format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  Require(device->CreateShaderResourceView(made.texture.Get(), &view, made.view.GetAddressOf()), "a target read");
  return made;
}

// What one draw writes: the game's targets (their formats; read back as bits), the numbers, the mark, depth and stencil.
struct Picture {
  std::array<Texture, TARGETS> targets;
  Texture numbers;
  Texture mark;
  ComPtr<ID3D11Texture2D> depth_texture;
  ComPtr<ID3D11DepthStencilView> depth;
  ComPtr<ID3D11ShaderResourceView> depth_view;
  ComPtr<ID3D11ShaderResourceView> stencil_view;
};

Picture MakePicture() {
  Picture picture;
  for (UINT target = 0; target < 3; ++target) picture.targets[target] = MakeTarget(DXGI_FORMAT_R8G8B8A8_TYPELESS, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UINT);
  picture.targets[3] = MakeTarget(DXGI_FORMAT_R32_TYPELESS, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_UINT);
  picture.targets[4] = MakeTarget(DXGI_FORMAT_R32_TYPELESS, DXGI_FORMAT_R32_UINT, DXGI_FORMAT_R32_UINT);
  picture.numbers = MakeTarget(DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R32G32_FLOAT);
  picture.mark = MakeTarget(DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32_FLOAT);
  const D3D11_TEXTURE2D_DESC desc = {.Width = PICTURE_SIZE, .Height = PICTURE_SIZE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R24G8_TYPELESS, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE};
  Require(device->CreateTexture2D(&desc, nullptr, picture.depth_texture.GetAddressOf()), "a depth");
  const D3D11_DEPTH_STENCIL_VIEW_DESC depth = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  Require(device->CreateDepthStencilView(picture.depth_texture.Get(), &depth, picture.depth.GetAddressOf()), "a depth's view");
  D3D11_SHADER_RESOURCE_VIEW_DESC view = {.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  Require(device->CreateShaderResourceView(picture.depth_texture.Get(), &view, picture.depth_view.GetAddressOf()), "a depth read");
  view.Format = DXGI_FORMAT_X24_TYPELESS_G8_UINT;
  Require(device->CreateShaderResourceView(picture.depth_texture.Get(), &view, picture.stencil_view.GetAddressOf()), "a stencil read");
  return picture;
}

struct Vertex {
  std::array<float, 4> place;
  std::array<float, 4> bones;  // as the game's B8G8R8A8_UNORM reads
  std::array<float, 4> weights;
  std::array<float, 4> normal;
  std::array<float, 4> tangent;
  std::array<float, 2> uv;
};

struct Mesh {
  UINT first_index = 0;
  UINT index_count = 0;
  INT base_vertex = 0;
};

// What target 6.y must hold (compare.cs_5_0.hlsl's number_kind).
enum class NumberKind : uint32_t { NONE, TRIANGLE, VERTEX };

// How many pixels of a draw (compare.cs_5_0.hlsl).
struct Counts {
  uint32_t drawn = 0;
  uint32_t different = 0;
  uint32_t wrong = 0;
  uint32_t mark_wrong = 0;
  uint32_t instances = 0;
  uint32_t last_triangle = 0;
  uint32_t first_triangle = ~0u;
  uint32_t targets = 0;       // which differ: bits 0 to 4, 5 the depth, 6 the stencil
  uint32_t third = 0;         // pixels where target 3 does
  uint32_t third_steps = 0;   // by how many steps of its float at most
  std::array<uint32_t, 2> unused = {};
};

// What a row of the counts was: its arm, its shaders, which of the different geometry shaders goes with them.
struct Row {
  std::string arm;
  std::string name;
  size_t geometry = 0;
  NumberKind kind = NumberKind::NONE;
};

// nvapi.h (R620) 13744-13771: NvAPI_D3D11_CREATE_FASTGS_EXPLICIT_DESC_V1, its version MAKE_NVAPI_VERSION(.., 1).
struct ExplicitArguments {
  UINT version = static_cast<UINT>(sizeof(ExplicitArguments)) | (1u << 16);
  UINT flags = 0;
  void* swizzle = nullptr;
};
// nvapi.h 13346-13362: NvAPI_D3D11_CREATE_GEOMETRY_SHADER_EX_V5.
struct ForcedArguments {
  UINT version = static_cast<UINT>(sizeof(ForcedArguments)) | (5u << 16);
  BOOL use_viewport_mask = FALSE;
  BOOL offset_target_by_viewport = FALSE;
  BOOL force_fast = TRUE;
  BOOL no_viewport_order = FALSE;
  BOOL attribute_skip_mask = FALSE;
  BOOL coordinate_swizzle = FALSE;
  void* swizzle = nullptr;
  UINT custom_semantics = 0;
  void* semantics = nullptr;
  BOOL convert_to_fast = FALSE;
  BOOL shader_extension = FALSE;
};

enum class NvidiaForm : uint8_t { EXPLICIT, CONVERTED, FORCED };
constexpr std::array<const char*, 3> NVIDIA_NAMES = {"explicit", "converted", "forced"};

struct NvidiaResult {
  int status = -1;
  ComPtr<ID3D11GeometryShader> shader;
};

NvidiaResult MakeNvidia(NvidiaForm form, const Bytes& code) {
  using Explicit = int(__cdecl*)(ID3D11Device*, const void*, SIZE_T, ID3D11ClassLinkage*, const ExplicitArguments*, ID3D11GeometryShader**);
  using Converted = int(__cdecl*)(ID3D11Device*, const void*, SIZE_T, ID3D11ClassLinkage*, ID3D11GeometryShader**);
  using Forced = int(__cdecl*)(ID3D11Device*, const void*, SIZE_T, ID3D11ClassLinkage*, const ForcedArguments*, ID3D11GeometryShader**);
  NvidiaResult result;
  if (form == NvidiaForm::EXPLICIT) {
    const ExplicitArguments arguments;
    const auto make = reinterpret_cast<Explicit>(twattila::nvapi::Function(0x71AB7C9C));  // nvapi.h:13780-13822
    if (make != nullptr) result.status = make(device.Get(), code.data(), code.size(), nullptr, &arguments, result.shader.GetAddressOf());
  } else if (form == NvidiaForm::CONVERTED) {
    const auto make = reinterpret_cast<Converted>(twattila::nvapi::Function(0x525D43BE));  // nvapi.h:13829-13864
    if (make != nullptr) result.status = make(device.Get(), code.data(), code.size(), nullptr, result.shader.GetAddressOf());
  } else {
    const ForcedArguments arguments;
    const auto make = reinterpret_cast<Forced>(twattila::nvapi::Function(0x99ED5C1C));  // nvapi.h:13346-13425
    if (make != nullptr) result.status = make(device.Get(), code.data(), code.size(), nullptr, &arguments, result.shader.GetAddressOf());
  }
  if (result.status != 0) result.shader.Reset();
  return result;
}

// `code` with its program changed by `change`.
Bytes Changed(const Bytes& code, const auto& change) {
  dxbc::Program program = dxbc::Read(code);
  if (program.tokens.empty()) return {};
  change(&program.tokens);
  program.tokens[1] = static_cast<uint32_t>(program.tokens.size());
  return dxbc::Write(code, program);
}

bool StopIfLost(const std::string& where) {
  const HRESULT reason = device->GetDeviceRemovedReason();
  if (reason == S_OK) return false;
  std::printf("FAIL the device is gone (%08lx) after %s: STOP, no second run\n", static_cast<unsigned long>(reason), where.c_str());
  return true;
}

}  // namespace

// tests.exe <shaders.bin> <this folder> <arms, comma separated: again,trim,vertex,explicit,converted,forced,controls> [from=N] [pairs=N] [pixels=N] [debug]
int main(int argc, char** argv) {
  if (argc < 4) return 3;
  const std::string folder = argv[2];
  renodx_test::PartNames(argv[3], {"again", "trim", "vertex", "explicit", "converted", "forced", "order", "controls"});
  const std::string arms = "," + std::string(argv[3]) + ",";
  const auto wants = [&arms](const std::string& arm) { return arms.find("," + arm + ",") != std::string::npos; };
  size_t first_pair = 0;
  size_t most_pairs = SIZE_MAX;
  size_t most_pixel_shaders = SIZE_MAX;
  bool debug = false;
  for (int argument = 4; argument < argc; ++argument) {
    const std::string text = argv[argument];
    if (text.starts_with("from=")) first_pair = std::stoul(text.substr(5));
    if (text.starts_with("pairs=")) most_pairs = std::stoul(text.substr(6));
    if (text.starts_with("pixels=")) most_pixel_shaders = std::stoul(text.substr(7));
    debug = debug || text == "debug";
  }
  int failures = 0;
  const auto say = [&failures](bool good, const std::string& text) {
    std::printf("%s %s\n", good ? "PASS" : "FAIL", text.c_str());
    failures += (good ? 0 : 1);
  };

  const Shaders shaders = Load(argv[1]);
  std::printf("%zu vertex shaders, %zu pixel shaders, %zu patterns, %zu pairs\n", shaders.vertex.size(), shaders.pixel.size(), shaders.patterns.size(), shaders.pairs.size());
  if (shaders.vertex.size() != 8 || (shaders.pixel.size() != 216 && shaders.pixel.size() != 231) || shaders.patterns.size() != 43 || shaders.pairs.size() != 344) {
    std::printf("FAIL the list of the game's shaders is not the census's (8, 216 or the mod's 231, 43, 344)\n");
    return 3;
  }

  const auto adapter = tw_test::Adapter();
  const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_1;
  Require(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, (debug ? D3D11_CREATE_DEVICE_DEBUG : 0), &level, 1, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf()), "the device");
  ComPtr<ID3D11InfoQueue> messages;
  if (debug) {
    Require(device.As(&messages), "the debug layer");
    Require(messages->SetMessageCountLimit(100000), "the debug layer's room");
  }

  // The meshes: an uneven ball of 320 triangles; the second one's indices start at 40,000.
  constexpr UINT AROUND = 16;
  constexpr UINT ALONG = 10;
  constexpr UINT FIRST_VERTEX = 40000;
  constexpr UINT BASE_VERTEX = 1000;
  std::vector<Vertex> vertices(FIRST_VERTEX + (AROUND + 1) * (ALONG + 1));
  std::vector<uint16_t> indices;
  std::array<Mesh, 2> meshes;
  for (UINT mesh = 0; mesh < 2; ++mesh) {
    const UINT first = (mesh == 0 ? 0 : FIRST_VERTEX);
    const UINT base = (mesh == 0 ? BASE_VERTEX : 0);
    meshes[mesh] = {.first_index = static_cast<UINT>(indices.size()), .base_vertex = static_cast<INT>(base)};
    for (UINT along = 0; along <= ALONG; ++along) {
      for (UINT around = 0; around <= AROUND; ++around) {
        const float up = 3.14159265f * float(along) / float(ALONG);
        const float turn = 6.2831853f * float(around) / float(AROUND);
        const std::array<float, 3> normal = {std::sin(up) * std::cos(turn), std::cos(up), std::sin(up) * std::sin(turn)};
        const float size = 0.55f + (0.15f * std::sin(5.f * turn + 3.f * up));
        const float bone = float((around + along) % 20) / 255.01f;
        vertices[base + first + along * (AROUND + 1) + around] = {
            .place = {normal[0] * size, normal[1] * size * 1.4f, normal[2] * size, 1.f},
            .bones = {bone, float(along) / 255.01f, bone, float(around) / 255.01f},
            .weights = {0.4f, 0.3f, 0.2f, 1.f},
            .normal = {normal[0] * 0.5f + 0.5f, normal[1] * 0.5f + 0.5f, normal[2] * 0.5f + 0.5f, 1.f},
            .tangent = {0.5f - std::sin(turn) * 0.5f, 0.5f, 0.5f + std::cos(turn) * 0.5f, 1.f},
            .uv = {float(around) / float(AROUND), float(along) / float(ALONG)},
        };
        if (along == ALONG || around == AROUND) continue;
        const UINT corner = first + along * (AROUND + 1) + around;
        for (const UINT index : {corner, corner + 1, corner + AROUND + 1, corner + AROUND + 2, corner + AROUND + 1, corner + 1}) indices.push_back(static_cast<uint16_t>(index));
      }
    }
    meshes[mesh].index_count = static_cast<UINT>(indices.size()) - meshes[mesh].first_index;
  }
  const auto vertex_buffer = MakeBuffer(vertices.data(), static_cast<UINT>(vertices.size() * sizeof(Vertex)), D3D11_BIND_VERTEX_BUFFER);
  const auto index_buffer = MakeBuffer(indices.data(), static_cast<UINT>(indices.size() * 2), D3D11_BIND_INDEX_BUFFER | D3D11_BIND_SHADER_RESOURCE);
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> index_views;
  for (UINT mesh = 0; mesh < 2; ++mesh) {
    const D3D11_SHADER_RESOURCE_VIEW_DESC view = {.Format = DXGI_FORMAT_R16_UINT, .ViewDimension = D3D11_SRV_DIMENSION_BUFFER, .Buffer = {.FirstElement = meshes[mesh].first_index, .NumElements = meshes[mesh].index_count}};
    Require(device->CreateShaderResourceView(index_buffer.Get(), &view, index_views[mesh].GetAddressOf()), "the indices read");
  }

  // Three soldiers over each other behind START_INSTANCE others: the rows, the bone base, then the values the game's draws have there.
  std::array<float, size_t{INSTANCE_FLOATS} * (START_INSTANCE + INSTANCES)> instances = {};
  for (UINT instance = 0; instance < INSTANCES; ++instance) {
    const float yaw = 0.7f * float(instance);
    const std::array<float, INSTANCE_FLOATS> row = {
        std::cos(yaw), 0, std::sin(yaw), -0.55f + 0.55f * float(instance), 0, 1, 0, 0.12f * float(instance), -std::sin(yaw), 0, std::cos(yaw), 0.25f * float(instance),
        float(60 * instance), 0.5f, 0.3f, 0.6f, 0, 0, 0.2f, 0.9f, (instance == 1 ? 40.f : 0.f), 1, 0.3f, 0.7f, 1, 0.5f, 0.2f, 1, 0, 0};
    std::ranges::copy(row, instances.begin() + static_cast<std::ptrdiff_t>(INSTANCE_FLOATS * (START_INSTANCE + instance)));
  }
  const auto instance_buffer = MakeBuffer(instances.data(), static_cast<UINT>(sizeof(instances)), D3D11_BIND_VERTEX_BUFFER);

  // Constants: b0 the camera (its projection at registers 9 to 12), b1 a draw's, b2 the bone texture's width; what a shader reads besides: 0.1 to 1.
  std::mt19937 random(2397);
  std::uniform_real_distribution<float> unit(0.f, 1.f);
  std::array<float, size_t{64} * 4> camera;
  for (float& value : camera) value = 0.1f + (0.9f * unit(random));
  const std::array<float, 16> projection = {1.6f, 0, 0, 0, 0, 1.6f, 0, 0, 0, 0, 1.002f, 2.9f, 0, 0, 1, 3};
  std::ranges::copy(projection, camera.begin() + 36);
  // cb0[35].x: the target's samples as a whole number. 23 of the pixel shaders, for the game's multisampled targets, write a coverage mask of
  // whole((alpha + 0.1) x samples) samples from a table for 2, 4 and 8: 2 (one of two) or 3 (both) at 2. Sample 0, the only one here, needs both.
  const uint32_t samples = 2;
  std::memcpy(&camera[size_t{35} * 4], &samples, sizeof(samples));
  std::array<float, size_t{64} * 4> plain = camera;
  std::fill(plain.begin(), plain.begin() + 8, 0.f);
  plain[19] = 0.f;
  const std::array<float, 4> width = {512, 512, 768, 768};
  const std::array<ComPtr<ID3D11Buffer>, 3> constants = {MakeBuffer(camera.data(), sizeof(camera), D3D11_BIND_CONSTANT_BUFFER), MakeBuffer(plain.data(), sizeof(plain), D3D11_BIND_CONSTANT_BUFFER),
                                                         MakeBuffer(width.data(), sizeof(width), D3D11_BIND_CONSTANT_BUFFER)};
  const std::array<uint32_t, 4> first_record = {FIRST_RECORD, 77, 78, 79};
  const auto record_constants = MakeBuffer(first_record.data(), sizeof(first_record), D3D11_BIND_CONSTANT_BUFFER);

  // Textures: the bones' rows near the identity; what a pixel shader samples: noise, its alpha mostly above 0.9 (the game's
  // alpha test; both samples of the coverage mask above).
  const auto make_texture = [](UINT texture_width, UINT height, UINT layers, DXGI_FORMAT format, UINT texel, const void* data, bool array) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = texture_width, .Height = height, .MipLevels = 1, .ArraySize = layers, .Format = format, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const std::vector<D3D11_SUBRESOURCE_DATA> start(layers, {.pSysMem = data, .SysMemPitch = texture_width * texel});
    ComPtr<ID3D11Texture2D> texture;
    Require(device->CreateTexture2D(&desc, start.data(), texture.GetAddressOf()), "a texture");
    D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
    if (array) {
      view_desc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
      view_desc.Texture2DArray = {.MipLevels = 1, .ArraySize = layers};
    }
    ComPtr<ID3D11ShaderResourceView> view;
    Require(device->CreateShaderResourceView(texture.Get(), &view_desc, view.GetAddressOf()), "a texture's view");
    return view;
  };
  std::vector<float> bones(size_t{768} * 512 * 4);
  for (size_t value = 0; value < bones.size(); ++value) bones[value] = ((value % 4) == (value / 4) % 3 ? 1.f : 0.f) + (0.03f * (unit(random) - 0.5f));
  // The second soldier's row behind his bones (his TEXCOORD5.x, 40 bones on): which of them are still there, four a texel; the two shaders for cut limbs
  // drop what hangs on the others. All but two.
  for (size_t bone = 0; bone < 20; ++bone) bones[((60 + (40 * 3)) * 4) + bone] = (bone == 3 || bone == 13 ? 0.f : 1.f);
  const auto bone_view = make_texture(768, 512, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 16, bones.data(), false);
  const std::vector<uint32_t> ids(4096, 7);
  const auto id_view = make_texture(4096, 1, 1, DXGI_FORMAT_R32_UINT, 4, ids.data(), false);
  std::vector<uint32_t> noise(size_t{64} * 64);
  for (uint32_t& texel : noise) texel = (random() & 0x00FFFFFFu) | ((random() % 8 == 0 ? 20u : 236u + random() % 20) << 24);
  const auto noise_view = make_texture(64, 64, 1, DXGI_FORMAT_R8G8B8A8_UNORM, 4, noise.data(), false);
  const auto noise_layers = make_texture(64, 64, 4, DXGI_FORMAT_R8G8B8A8_UNORM, 4, noise.data(), true);
  ComPtr<ID3D11SamplerState> sampler;
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP, .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxAnisotropy = 1, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
  Require(device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf()), "the sampler");

  // States: depth and stencil written, both sides drawn.
  ComPtr<ID3D11DepthStencilState> depth_state;
  const D3D11_DEPTH_STENCILOP_DESC replace = {.StencilFailOp = D3D11_STENCIL_OP_KEEP, .StencilDepthFailOp = D3D11_STENCIL_OP_KEEP, .StencilPassOp = D3D11_STENCIL_OP_REPLACE, .StencilFunc = D3D11_COMPARISON_ALWAYS};
  const D3D11_DEPTH_STENCIL_DESC depth_desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_LESS_EQUAL, .StencilEnable = TRUE, .StencilReadMask = 0xFF, .StencilWriteMask = 0xFF, .FrontFace = replace, .BackFace = replace};
  Require(device->CreateDepthStencilState(&depth_desc, depth_state.GetAddressOf()), "the depth state");
  ComPtr<ID3D11RasterizerState> rasterizer;
  const D3D11_RASTERIZER_DESC rasterizer_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  Require(device->CreateRasterizerState(&rasterizer_desc, rasterizer.GetAddressOf()), "the rasterizer state");

  // The game's input layouts (two bones a vertex, or four with one input more), over Vertex.
  std::array<ComPtr<ID3D11InputLayout>, 2> layouts;
  std::vector<size_t> layout_of;
  for (const Shader& vertex : shaders.vertex) {
    const auto inputs = Signature(vertex.code, "ISGN");
    const size_t four_bones = (std::ranges::any_of(inputs, [](const auto& input) { return input.name == "POSITION" && input.index == 6; }) ? 1 : 0);
    layout_of.push_back(four_bones);
    if (layouts[four_bones]) continue;
    constexpr DXGI_FORMAT FOUR = DXGI_FORMAT_R32G32B32A32_FLOAT;
    std::vector<D3D11_INPUT_ELEMENT_DESC> elements;
    const auto add = [&elements](DXGI_FORMAT format, size_t offset) {
      elements.push_back({.SemanticName = "POSITION", .SemanticIndex = static_cast<UINT>(elements.size()), .Format = format, .AlignedByteOffset = static_cast<UINT>(offset), .InputSlotClass = D3D11_INPUT_PER_VERTEX_DATA});
    };
    add(FOUR, offsetof(Vertex, place));
    add(FOUR, offsetof(Vertex, bones));
    add(FOUR, offsetof(Vertex, weights));
    if (four_bones == 1) add(FOUR, offsetof(Vertex, normal));
    add(DXGI_FORMAT_R32G32_FLOAT, offsetof(Vertex, uv));
    add(FOUR, offsetof(Vertex, normal));
    add(FOUR, offsetof(Vertex, tangent));
    for (UINT index = 0; index < 8; ++index) {
      elements.push_back({.SemanticName = "TEXCOORD", .SemanticIndex = index, .Format = (index < 7 ? FOUR : DXGI_FORMAT_R32G32_FLOAT), .InputSlot = 1, .AlignedByteOffset = index * 16, .InputSlotClass = D3D11_INPUT_PER_INSTANCE_DATA, .InstanceDataStepRate = 1});
    }
    Require(device->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()), vertex.code.data(), vertex.code.size(), layouts[four_bones].GetAddressOf()), "an input layout");
  }

  // The comparison and its counts.
  ComPtr<ID3DBlob> compare_code;
  ComPtr<ID3DBlob> errors;
  const std::wstring compare_file = std::wstring(folder.begin(), folder.end()) + L"\\compare.cs_5_0.hlsl";
  if (FAILED(D3DCompileFromFile(compare_file.c_str(), nullptr, nullptr, "main", "cs_5_0", D3DCOMPILE_IEEE_STRICTNESS, 0, compare_code.GetAddressOf(), errors.GetAddressOf()))) {
    std::printf("FAIL compare.cs_5_0.hlsl: %s\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "not found");
    return 3;
  }
  ComPtr<ID3D11ComputeShader> compare;
  Require(device->CreateComputeShader(compare_code->GetBufferPointer(), compare_code->GetBufferSize(), nullptr, compare.GetAddressOf()), "the comparison");
  std::vector<Counts> counts(MAX_ROWS);
  D3D11_BUFFER_DESC counts_desc = {.ByteWidth = static_cast<UINT>(MAX_ROWS * sizeof(Counts)), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS, .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
  const D3D11_SUBRESOURCE_DATA counts_start = {.pSysMem = counts.data()};
  ComPtr<ID3D11Buffer> counts_buffer;
  Require(device->CreateBuffer(&counts_desc, &counts_start, counts_buffer.GetAddressOf()), "the counts");
  const D3D11_UNORDERED_ACCESS_VIEW_DESC counts_view_desc = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER, .Buffer = {.NumElements = static_cast<UINT>(MAX_ROWS * sizeof(Counts) / 4), .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
  ComPtr<ID3D11UnorderedAccessView> counts_view;
  Require(device->CreateUnorderedAccessView(counts_buffer.Get(), &counts_view_desc, counts_view.GetAddressOf()), "the counts' view");
  constexpr std::array<uint32_t, 4> NO_ROW = {};
  const auto compare_constants = MakeBuffer(NO_ROW.data(), sizeof(NO_ROW), D3D11_BIND_CONSTANT_BUFFER);

  const Picture game = MakePicture();
  const Picture one_by_one = MakePicture();
  const Picture reference = MakePicture();  // SV_PrimitiveID's
  const Picture drawn = MakePicture();
  const std::array<Picture, 2> others = {MakePicture(), MakePicture()};
  std::vector<Row> rows;

  // One draw into `picture`: the shaders, all three soldiers at once or one after the other.
  struct Draw {
    ID3D11VertexShader* vertex = nullptr;
    ID3D11GeometryShader* geometry = nullptr;
    ID3D11PixelShader* pixel = nullptr;
    size_t pixel_index = 0;  // of the game's: its textures
    size_t layout = 0;
    size_t mesh = 0;
    bool instances_apart = false;
    bool cleared = false;    // `picture` was cleared before other draws
    bool submitted = true;  // one picture a submission
  };
  const auto targets_of = [](const Picture& picture) {
    std::array<ID3D11RenderTargetView*, 8> targets = {};
    for (UINT target = 0; target < TARGETS; ++target) targets[target] = picture.targets[target].target.Get();
    targets[dxbc::MOTION_TARGET] = picture.numbers.target.Get();
    targets[dxbc::MOTION_DEPTH_TARGET] = picture.mark.target.Get();
    return targets;
  };
  const auto clear = [&](const Picture& picture) {
    constexpr std::array<float, 4> CLEAR = {};
    for (ID3D11RenderTargetView* target : targets_of(picture)) {
      if (target != nullptr) context->ClearRenderTargetView(target, CLEAR.data());
    }
    context->ClearDepthStencilView(picture.depth.Get(), D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.f, 0);
  };
  const auto draw_into = [&](const Picture& picture, const Draw& draw) {
    if (!draw.cleared) clear(picture);
    const std::array<ID3D11RenderTargetView*, 8> targets = targets_of(picture);
    context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), picture.depth.Get());
    const D3D11_VIEWPORT viewport = {.Width = float(PICTURE_SIZE), .Height = float(PICTURE_SIZE), .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
    context->RSSetState(rasterizer.Get());
    context->IASetInputLayout(layouts[draw.layout].Get());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const std::array<ID3D11Buffer*, 2> buffers = {vertex_buffer.Get(), instance_buffer.Get()};
    constexpr std::array<UINT, 2> STRIDES = {static_cast<UINT>(sizeof(Vertex)), INSTANCE_FLOATS * 4};
    constexpr std::array<UINT, 2> OFFSETS = {};
    context->IASetVertexBuffers(0, 2, buffers.data(), STRIDES.data(), OFFSETS.data());
    context->IASetIndexBuffer(index_buffer.Get(), DXGI_FORMAT_R16_UINT, 0);
    context->VSSetShader(draw.vertex, nullptr, 0);
    context->GSSetShader(draw.geometry, nullptr, 0);
    context->PSSetShader(draw.pixel, nullptr, 0);
    const std::array<ID3D11Buffer*, 3> vertex_constants = {constants[0].Get(), constants[1].Get(), constants[2].Get()};
    context->VSSetConstantBuffers(0, 3, vertex_constants.data());
    context->VSSetConstantBuffers(dxbc::RECORD_BUFFER, 1, record_constants.GetAddressOf());
    const std::array<ID3D11ShaderResourceView*, 2> vertex_views = {bone_view.Get(), id_view.Get()};
    context->VSSetShaderResources(0, 2, vertex_views.data());
    const std::array<ID3D11Buffer*, 3> pixel_constants = {constants[0].Get(), constants[1].Get(), constants[0].Get()};
    context->PSSetConstantBuffers(0, 3, pixel_constants.data());
    std::array<ID3D11SamplerState*, 11> samplers;
    samplers.fill(sampler.Get());
    context->PSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
    std::array<ID3D11ShaderResourceView*, 11> views;
    views.fill(noise_view.Get());
    const dxbc::Program program = dxbc::Read(shaders.pixel[draw.pixel_index].code);
    for (size_t at = 2; at < program.tokens.size(); at += dxbc::Length(program.tokens, at)) {
      constexpr uint32_t TEXTURE_2D_ARRAY = 8;  // D3D10_SB_RESOURCE_DIMENSION_TEXTURE2DARRAY
      if ((program.tokens[at] & 0x7FF) == dxbc::OP_DCL_RESOURCE && ((program.tokens[at] >> 11) & 0x1F) == TEXTURE_2D_ARRAY) views[program.tokens[at + 2]] = noise_layers.Get();
    }
    context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
    const Mesh& mesh = meshes[draw.mesh];
    if (draw.instances_apart) {
      for (UINT instance = 0; instance < INSTANCES; ++instance) {
        context->OMSetDepthStencilState(depth_state.Get(), instance + 1);
        context->DrawIndexedInstanced(mesh.index_count, 1, mesh.first_index, mesh.base_vertex, START_INSTANCE + instance);
      }
    } else {
      context->OMSetDepthStencilState(depth_state.Get(), DRAWN);
      context->DrawIndexedInstanced(mesh.index_count, INSTANCES, mesh.first_index, mesh.base_vertex, START_INSTANCE);
    }
    context->OMSetRenderTargets(0, nullptr, nullptr);
    context->GSSetShader(nullptr, nullptr, 0);
    // One picture a submission: with several in one, whole 16 x 16 tiles of a later picture's targets kept the clear's zeros under a finished
    // draw (12-22, RTX 5090: 1 in 6 of the third pictures; none with this). The arm "order" goes without it.
    if (draw.submitted) context->Flush();
  };
  const auto judge = [&](const Picture& picture, size_t mesh, const Row& row) {
    const std::array<uint32_t, 4> values = {static_cast<uint32_t>(rows.size()), FIRST_RECORD, static_cast<uint32_t>(row.kind), meshes[mesh].index_count / 3};
    context->UpdateSubresource(compare_constants.Get(), 0, nullptr, values.data(), 0, 0);
    std::array<ID3D11ShaderResourceView*, 19> views = {};
    for (UINT target = 0; target < TARGETS; ++target) {
      views[target] = game.targets[target].view.Get();
      views[7 + target] = picture.targets[target].view.Get();
    }
    views[5] = game.depth_view.Get();
    views[6] = game.stencil_view.Get();
    views[12] = picture.depth_view.Get();
    views[13] = picture.stencil_view.Get();
    views[14] = picture.numbers.view.Get();
    views[15] = picture.mark.view.Get();
    views[16] = reference.numbers.view.Get();
    views[17] = one_by_one.stencil_view.Get();
    views[18] = index_views[mesh].Get();
    context->CSSetShader(compare.Get(), nullptr, 0);
    context->CSSetConstantBuffers(0, 1, compare_constants.GetAddressOf());
    context->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
    context->CSSetUnorderedAccessViews(0, 1, counts_view.GetAddressOf(), nullptr);
    context->Dispatch(PICTURE_SIZE / 8, PICTURE_SIZE / 8, 1);
    views = {};
    context->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
    ID3D11UnorderedAccessView* none = nullptr;
    context->CSSetUnorderedAccessViews(0, 1, &none, nullptr);
    rows.push_back(row);
  };
  const auto make_vertex = [](const Bytes& code) {
    ComPtr<ID3D11VertexShader> shader;
    Require(device->CreateVertexShader(code.data(), code.size(), nullptr, shader.GetAddressOf()), "a vertex shader");
    return shader;
  };
  const auto make_pixel = [](const Bytes& code) {
    ComPtr<ID3D11PixelShader> shader;
    Require(device->CreatePixelShader(code.data(), code.size(), nullptr, shader.GetAddressOf()), "a pixel shader");
    return shader;
  };

  // Every pair: the 344, then the 8 untrimmed (each before some of its pixel shaders). Their shaders and the different geometry shaders.
  struct Job {
    size_t vertex = 0;
    std::vector<size_t> pixels;
    std::string name;
    Bytes trimmed;
    Bytes record;
    size_t geometry = 0;
  };
  std::vector<Job> jobs;
  std::vector<Bytes> geometry_codes;
  bool all_patched = true;
  const auto add_job = [&](size_t vertex, const std::vector<size_t>& pixels, const std::string& name, const Bytes& trimmed) {
    Job job = {.vertex = vertex, .pixels = pixels, .name = name, .trimmed = trimmed, .record = dxbc::AddDrawNumbers(trimmed, false)};
    const Bytes geometry = dxbc::FastGeometryShader(job.record, dxbc::FastGeometryForm::ONE_VERTEX);
    if (geometry.empty() || !dxbc::IsFastGeometryShader(geometry)) {
      all_patched = false;
      return;
    }
    const auto same = std::ranges::find(geometry_codes, geometry);
    job.geometry = static_cast<size_t>(same - geometry_codes.begin());
    if (same == geometry_codes.end()) geometry_codes.push_back(geometry);
    jobs.push_back(std::move(job));
  };
  for (size_t index = 0; index < shaders.pairs.size(); ++index) {
    const Pair& pair = shaders.pairs[index];
    const Shader& vertex = shaders.vertex[pair.vertex];
    add_job(pair.vertex, shaders.fits[index], vertex.name + " pattern " + std::to_string(pair.pattern), dxbc::TrimOutputs(vertex.code, Masks(shaders.patterns[pair.pattern])));
  }
  for (size_t vertex = 0; vertex < shaders.vertex.size(); ++vertex) {
    std::vector<size_t> pixels;
    for (size_t index = 0; index < shaders.pairs.size(); ++index) {
      if (shaders.pairs[index].vertex == vertex && shaders.pairs[index].pattern % 8 == vertex) pixels.push_back(shaders.fits[index].front());
    }
    add_job(vertex, pixels, shaders.vertex[vertex].name + " untrimmed", shaders.vertex[vertex].code);
  }
  say(all_patched && jobs.size() == 352 && geometry_codes.size() == 44, "every pair patched, every geometry shader read back as the one-vertex form: " + std::to_string(jobs.size()) + " pairs, " + std::to_string(geometry_codes.size()) + " different geometry shaders");
  if (jobs.size() != 352) return 1;

  // Both numbers in register 12, in bytes alone: refused at each of the 44, so it is never handed to NVIDIA and never drawn.
  size_t shared_refused = 0;
  for (const Bytes& code : geometry_codes) {
    const Bytes shared = Changed(code, [](std::vector<uint32_t>* tokens) {
      for (size_t at = 0; at + 1 < tokens->size(); ++at) {
        if ((*tokens)[at] != dxbc::internal::MaskedOperand(dxbc::internal::OPERAND_OUTPUT, 0x1) || (*tokens)[at + 1] != dxbc::NUMBER_REGISTER) continue;
        (*tokens)[at] = dxbc::internal::MaskedOperand(dxbc::internal::OPERAND_OUTPUT, 0x2);
        (*tokens)[at + 1] = dxbc::RECORD_REGISTER;
      }
    });
    shared_refused += (shared != code && !dxbc::IsFastGeometryShader(shared) ? 1 : 0);
  }
  say(shared_refused == geometry_codes.size(), "CONTROL both numbers in register 12 (bytes alone, never drawn): refused " + std::to_string(shared_refused) + " of " + std::to_string(geometry_codes.size()));

  // NVIDIA's shaders: only after its support query (nvapi.h:11615; NVRHI d3d12-device.cpp:402-409: 16-bit float atomics came with the same cards).
  std::array<std::vector<ComPtr<ID3D11GeometryShader>>, 3> nvidia;
  if (wants("explicit") || wants("converted") || wants("forced")) {
    using Supported = int(__cdecl*)(IUnknown*, uint32_t, bool*);
    constexpr uint32_t FP16_ATOMIC = 12;  // nvShaderExtnEnums.h:63
    const auto ask = reinterpret_cast<Supported>(twattila::nvapi::Function(0x5F68DA40));
    bool supported = false;
    const int status = (ask != nullptr ? ask(device.Get(), FP16_ATOMIC, &supported) : -1);
    say(status == 0 && supported, "NVIDIA's support query: status " + std::to_string(status) + ", " + (supported ? "yes" : "no"));
    if (status != 0 || !supported) return 1;
    for (size_t index = 0; index < nvidia.size(); ++index) {
      if (!wants(NVIDIA_NAMES[index])) continue;
      const auto form = static_cast<NvidiaForm>(index);
      const bool converted = form == NvidiaForm::CONVERTED;
      size_t made = 0;
      std::string answers;
      for (size_t geometry = 0; geometry < geometry_codes.size(); ++geometry) {
        const auto job = std::ranges::find(jobs, geometry, &Job::geometry);
        const Bytes given = (converted ? dxbc::FastGeometryShader(job->record, dxbc::FastGeometryForm::THREE_VERTICES) : geometry_codes[geometry]);
        NvidiaResult result = MakeNvidia(form, given);
        made += (result.shader ? 1 : 0);
        if (!result.shader) answers += " " + std::to_string(result.status);
        nvidia[index].push_back(std::move(result.shader));
      }
      std::printf("%s: made %zu of %zu%s%s\n", NVIDIA_NAMES[index], made, geometry_codes.size(), answers.empty() ? "" : "; answers:", answers.c_str());

      // Three unfit ones, MADE ONLY, each from the form this function takes: two corners kept; a part's components swapped; another corner's part.
      const Bytes three = dxbc::FastGeometryShader(jobs.front().record, dxbc::FastGeometryForm::THREE_VERTICES);
      const Bytes& good = (converted ? three : geometry_codes.front());
      const Bytes two_corners = Changed(three, [](std::vector<uint32_t>* tokens) {
        const auto count = std::ranges::find(*tokens, dxbc::OP_DCL_MAX_OUTPUT_VERTEX_COUNT | (2u << 24));
        *(count + 1) = 2;
        tokens->erase(tokens->end() - 1 - (tokens->end() - 1 - (count + 2)) / 3, tokens->end() - 1);
      });
      const Bytes swapped = Changed(good, [](std::vector<uint32_t>* tokens) { *std::ranges::find(*tokens, COPY_SOURCE) = 0x00201B46u; });
      const Bytes other_corner = Changed(good, [](std::vector<uint32_t>* tokens) { *(std::ranges::find(*tokens, COPY_SOURCE) + 1) = 2; });
      size_t refused = 0;
      std::string unfit_answers;
      for (const Bytes* unfit : {&two_corners, &swapped, &other_corner}) {
        const NvidiaResult result = MakeNvidia(form, *unfit);
        refused += (result.shader ? 0 : 1);
        unfit_answers += (result.shader ? " MADE" : " refused (" + std::to_string(result.status) + ")");
      }
      std::printf("%s: unfit shaders (two corners kept, a part swapped, another corner's part), only made: refused %zu of 3:%s\n", NVIDIA_NAMES[index], refused, unfit_answers.c_str());
    }
  }

  // The draws.
  const ULONGLONG start = GetTickCount64();
  struct PixelShaders {
    ComPtr<ID3D11PixelShader> game;
    ComPtr<ID3D11PixelShader> by_register;
    ComPtr<ID3D11PixelShader> by_primitive;
  };
  std::map<size_t, PixelShaders> pixel_shaders;
  const auto pixels_of = [&](size_t pixel) -> const PixelShaders& {
    PixelShaders& made = pixel_shaders[pixel];
    if (!made.game) {
      const Bytes& code = shaders.pixel[pixel].code;
      made = {.game = make_pixel(code),
              .by_register = make_pixel(dxbc::AddDrawNumbersToPixel(code, dxbc::NumberSource::REGISTER)),
              .by_primitive = make_pixel(dxbc::AddDrawNumbersToPixel(code, dxbc::NumberSource::PRIMITIVE_ID))};
    }
    return made;
  };
  // The game's two pictures of a pair and SV_PrimitiveID's numbers: what the next draws are judged by. Returns the next draws' start.
  std::vector<ComPtr<ID3D11VertexShader>> game_vertices;
  for (const Shader& vertex : shaders.vertex) game_vertices.push_back(make_vertex(vertex.code));
  const auto draw_references = [&](const Job& job, size_t pixel, ID3D11VertexShader* record) {
    const PixelShaders& pixels = pixels_of(pixel);
    Draw draw = {.vertex = game_vertices[job.vertex].Get(), .pixel = pixels.game.Get(), .pixel_index = pixel, .layout = layout_of[job.vertex], .mesh = (job.vertex + pixel) % 2};
    draw_into(game, draw);
    draw.instances_apart = true;
    draw_into(one_by_one, draw);
    draw.instances_apart = false;
    draw.vertex = record;
    draw.pixel = pixels.by_primitive.Get();
    draw_into(reference, draw);
    return draw;
  };
  for (size_t job_index = first_pair; job_index < jobs.size() && job_index - first_pair < most_pairs; ++job_index) {
    const Job& job = jobs[job_index];
    const auto trimmed = make_vertex(job.trimmed);
    const auto record = make_vertex(job.record);
    const auto both = make_vertex(dxbc::AddDrawNumbers(job.trimmed, true));
    for (size_t index = 0; index < std::min(job.pixels.size(), most_pixel_shaders); ++index) {
      const size_t pixel = job.pixels[index];
      const PixelShaders& pixels = pixels_of(pixel);
      Draw draw = draw_references(job, pixel, record.Get());
      Row row = {.arm = "primitive", .name = job.name + " x " + shaders.pixel[pixel].name, .geometry = job.geometry, .kind = NumberKind::TRIANGLE};
      judge(reference, draw.mesh, row);
      if (wants("again")) {
        draw.vertex = game_vertices[job.vertex].Get();
        draw.pixel = pixels.game.Get();
        draw_into(drawn, draw);
        row.arm = "again";
        row.kind = NumberKind::NONE;
        judge(drawn, draw.mesh, row);
      }
      if (wants("trim")) {
        draw.vertex = trimmed.Get();
        draw.pixel = pixels.game.Get();
        draw_into(drawn, draw);
        row.arm = "trim";
        row.kind = NumberKind::NONE;
        judge(drawn, draw.mesh, row);
      }
      draw.pixel = pixels.by_register.Get();
      if (wants("vertex")) {
        draw.vertex = both.Get();
        draw_into(drawn, draw);
        row.arm = "vertex";
        row.kind = NumberKind::VERTEX;
        judge(drawn, draw.mesh, row);
      }
      draw.vertex = record.Get();
      row.kind = NumberKind::TRIANGLE;
      for (size_t form = 0; form < nvidia.size(); ++form) {
        if (nvidia[form].empty() || !nvidia[form][job.geometry]) continue;
        draw.geometry = nvidia[form][job.geometry].Get();
        draw_into(drawn, draw);
        row.arm = NVIDIA_NAMES[form];
        judge(drawn, draw.mesh, row);
      }
      if (rows.size() + 200 > MAX_ROWS) {
        std::printf("FAIL more than %u rows\n", MAX_ROWS);
        return 3;
      }
    }
    if (job_index % 8 == 0) {
      context->Flush();
      if (StopIfLost(job.name)) return 4;
    }
  }

  // Three pictures in one submission, without a word to the card between them: what becomes of the third.
  if (wants("order")) {
    for (const Job& job : jobs) {
      const size_t pixel = job.pixels.front();
      const auto record = make_vertex(job.record);
      Draw draw = draw_references(job, pixel, record.Get());
      draw.submitted = false;
      for (const bool cleared_first : {false, true}) {
        context->Flush();
        if (cleared_first) clear(drawn);
        for (const Picture& other : others) draw_into(other, draw);
        draw.cleared = cleared_first;
        draw_into(drawn, draw);
        draw.cleared = false;
        judge(drawn, draw.mesh, {.arm = (cleared_first ? "order: cleared, two others, drawn" : "order: two others, cleared, drawn"), .name = job.name + " x " + shaders.pixel[pixel].name, .geometry = job.geometry, .kind = NumberKind::TRIANGLE});
      }
    }
  }

  // The controls, on the pair of each vertex shader that reads the most registers.
  std::set<UINT64> planted_messages;  // the debug layer's at "a part that is read trimmed": it must see that fault, and no draw but these may have one
  if (wants("controls")) {
    std::vector<size_t> richest(shaders.vertex.size(), SIZE_MAX);
    const auto read_of = [&](size_t index) { return shaders.patterns[shaders.pairs[index].pattern].size(); };
    for (size_t index = 0; index < shaders.pairs.size(); ++index) {
      size_t& best = richest[jobs[index].vertex];
      if (best == SIZE_MAX || read_of(index) > read_of(best)) best = index;
    }
    for (const size_t job_index : richest) {
      const Job& job = jobs[job_index];
      const size_t pixel = job.pixels.front();
      const PixelShaders& pixels = pixels_of(pixel);
      const auto record = make_vertex(job.record);
      Draw draw = draw_references(job, pixel, record.Get());
      const auto control = [&](const char* arm, const Bytes& vertex, ID3D11PixelShader* pixel_shader, NumberKind kind) {
        const auto shader = make_vertex(vertex);
        draw.vertex = shader.Get();
        draw.pixel = pixel_shader;
        draw_into(drawn, draw);
        judge(drawn, draw.mesh, {.arm = arm, .name = job.name + " x " + shaders.pixel[pixel].name, .geometry = job.geometry, .kind = kind});
      };
      const Bytes one_more = Changed(dxbc::AddDrawNumbers(job.trimmed, true), [](std::vector<uint32_t>* tokens) {
        for (size_t at = 2; at < tokens->size(); at += dxbc::Length(*tokens, at)) {
          if ((*tokens)[at] != (dxbc::OP_MOV | (5u << 24)) || (*tokens)[at + 2] != dxbc::NUMBER_REGISTER || (((*tokens)[at + 1] >> 12) & 0xFF) != dxbc::internal::OPERAND_OUTPUT) continue;
          (*tokens)[at] = dxbc::OP_IADD | (7u << 24);
          tokens->insert(tokens->begin() + static_cast<std::ptrdiff_t>(at + 5), {dxbc::IMMEDIATE_SCALAR, 1u});
        }
      });
      control("CONTROL our vertex number + 1", one_more, pixels.by_register.Get(), NumberKind::VERTEX);
      // Every value handed on but the position and the whole numbers of register 10 clamped to 0 .. 1.
      const Bytes clamped = Changed(job.record, [](std::vector<uint32_t>* tokens) {
        constexpr uint32_t SATURATE = 1u << 13;
        constexpr uint32_t DP3 = 16;
        for (size_t at = 2; at < tokens->size(); at += dxbc::Length(*tokens, at)) {
          const uint32_t opcode = (*tokens)[at] & 0x7FF;
          if (opcode != dxbc::OP_MOV && opcode != dxbc::OP_ADD && opcode != dxbc::OP_MAD && opcode != dxbc::OP_MUL && opcode != DP3) continue;
          dxbc::Operand operand;
          if (dxbc::ParseOperand(*tokens, at + 1, tokens->size(), &operand) == 0 || operand.type != dxbc::internal::OPERAND_OUTPUT) continue;
          if (operand.index[0] != 0 && operand.index[0] < 10) (*tokens)[at] |= SATURATE;
        }
      });
      control("CONTROL a part handed on through another instruction", clamped, pixels.by_primitive.Get(), NumberKind::TRIANGLE);
      dxbc::PartMasks less = *dxbc::ReadParts(shaders.pixel[pixel].code);
      less[2] = 0;  // the texture coordinates
      const UINT64 before = (debug ? messages->GetNumStoredMessages() : 0);
      control("CONTROL a part that is read trimmed", dxbc::TrimOutputs(shaders.vertex[job.vertex].code, less), pixels.game.Get(), NumberKind::NONE);
      for (UINT64 index = before; debug && index < messages->GetNumStoredMessages(); ++index) planted_messages.insert(index);
    }
    // The triangle number + 1 behind the last geometry shader alone, one draw behind each of the 44: the pixel shader adds it.
    std::set<size_t> seen;
    for (const Job& job : jobs) {
      if (nvidia[0].empty() || !nvidia[0][job.geometry] || !seen.insert(job.geometry).second) continue;
      const size_t pixel = job.pixels.front();
      const auto record = make_vertex(job.record);
      Draw draw = draw_references(job, pixel, record.Get());
      draw.geometry = nvidia[0][job.geometry].Get();
      ComPtr<ID3D11PixelShader> pixel_shader = pixels_of(pixel).by_register;
      if (job.geometry + 1 == geometry_codes.size()) {
        pixel_shader = make_pixel(Changed(dxbc::AddDrawNumbersToPixel(shaders.pixel[pixel].code, dxbc::NumberSource::REGISTER), [](std::vector<uint32_t>* tokens) {
          size_t temps_at = 0;
          const size_t first = dxbc::internal::FirstInstruction(*tokens, &temps_at);  // utof o6.x, v12.x (5 tokens); utof o6.y, v13.x
          const uint32_t temp = (*tokens)[temps_at]++;
          (*tokens)[first + 8] = dxbc::internal::ComponentOperand(dxbc::internal::OPERAND_TEMP, 0);
          (*tokens)[first + 9] = temp;
          tokens->insert(tokens->begin() + static_cast<std::ptrdiff_t>(first),
                         {dxbc::OP_IADD | (7u << 24), dxbc::internal::MaskedOperand(dxbc::internal::OPERAND_TEMP, 0x1), temp,
                          dxbc::internal::ComponentOperand(dxbc::internal::OPERAND_INPUT, 0), dxbc::NUMBER_REGISTER, dxbc::IMMEDIATE_SCALAR, 1u});
        }));
      }
      draw.pixel = pixel_shader.Get();
      draw_into(drawn, draw);
      judge(drawn, draw.mesh, {.arm = "CONTROL the last of 44", .name = job.name + " x " + shaders.pixel[pixel].name, .geometry = job.geometry, .kind = NumberKind::TRIANGLE});
    }
  }

  // The answers.
  counts_desc.Usage = D3D11_USAGE_STAGING;
  counts_desc.BindFlags = 0;
  counts_desc.MiscFlags = 0;
  counts_desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Buffer> read;
  Require(device->CreateBuffer(&counts_desc, nullptr, read.GetAddressOf()), "the counts read");
  context->CopyResource(read.Get(), counts_buffer.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  const HRESULT read_back = context->Map(read.Get(), 0, D3D11_MAP_READ, 0, &mapped);
  if (StopIfLost("the last draw")) return 4;
  Require(read_back, "the counts mapped");
  std::memcpy(counts.data(), mapped.pData, counts.size() * sizeof(Counts));
  context->Unmap(read.Get(), 0);
  std::printf("%zu draws judged in %llu ms\n", rows.size(), GetTickCount64() - start);

  struct Sum {
    size_t draws = 0;
    uint64_t pixels = 0;
    uint64_t different = 0;
    uint64_t wrong = 0;
    uint64_t mark_wrong = 0;
    uint32_t targets = 0;
    uint64_t third = 0;
    uint32_t third_steps = 0;
    size_t bad_pictures = 0;
    size_t bad_numbers = 0;
    size_t empty = 0;
    std::string first;
    std::set<size_t> geometry;
    std::set<size_t> bad_geometry;
  };
  std::map<std::string, Sum> sums;
  for (size_t index = 0; index < rows.size(); ++index) {
    const Counts& count = counts[index];
    const Row& row = rows[index];
    Sum& sum = sums[row.arm];
    ++sum.draws;
    sum.pixels += count.drawn;
    sum.different += count.different;
    sum.targets |= count.targets;
    sum.third += count.third;
    sum.third_steps = std::max(sum.third_steps, count.third_steps);
    sum.wrong += count.wrong;
    sum.mark_wrong += count.mark_wrong;
    const bool numbers_bad = count.wrong + count.mark_wrong != 0;
    sum.bad_pictures += (count.different != 0 ? 1 : 0);
    sum.bad_numbers += (numbers_bad ? 1 : 0);
    // Too few pixels, not all three soldiers, or not the mesh's far ends: the draw proves nothing.
    if (count.drawn < PIXELS_NEEDED || (row.kind != NumberKind::NONE && (count.instances != (1u << INSTANCES) - 1 || count.last_triangle < 200 || count.first_triangle > 60))) {
      ++sum.empty;
      if (sum.first.empty()) {
        sum.first = row.name + " (" + std::to_string(count.drawn) + " pixels, soldiers " + std::to_string(count.instances) + ", triangles " + std::to_string(count.first_triangle) + " to " + std::to_string(count.last_triangle) + ")";
      }
    }
    sum.geometry.insert(row.geometry);
    if (numbers_bad) sum.bad_geometry.insert(row.geometry);
    if (sum.first.empty() && (count.different != 0 || numbers_bad)) sum.first = row.name;
  }
  for (const auto& [arm, sum] : sums) {
    std::string text = arm + ": " + std::to_string(sum.draws) + " draws over " + std::to_string(sum.geometry.size()) + " geometry shaders' forms, " + std::to_string(sum.pixels) + " pixels; picture different in " + std::to_string(sum.different) + " ("
                       + std::to_string(sum.bad_pictures) + " draws); numbers wrong in " + std::to_string(sum.wrong) + ", mark in " + std::to_string(sum.mark_wrong) + " (" + std::to_string(sum.bad_numbers) + " draws)";
    if (sum.targets != 0) {
      constexpr std::array<const char*, 7> NAMES = {" target 0", " target 1", " target 2", " target 3", " target 4", " depth", " stencil"};
      text += "; different in";
      for (size_t part = 0; part < NAMES.size(); ++part) {
        if (((sum.targets >> part) & 1) != 0) text += NAMES[part];
      }
      if (sum.third != 0) text += " (target 3: " + std::to_string(sum.third) + " pixels, at most " + std::to_string(sum.third_steps) + " steps of its float)";
    }
    if (sum.empty != 0) text += "; " + std::to_string(sum.empty) + " draws show too little";
    if (!sum.first.empty()) text += "; first: " + sum.first;
    if (arm == "CONTROL the last of 44") {
      say(sum.geometry.size() == geometry_codes.size() && sum.bad_geometry == std::set<size_t>{geometry_codes.size() - 1}, "must name geometry shader " + std::to_string(geometry_codes.size()) + " alone: " + text);
    } else if (arm.starts_with("CONTROL")) {
      const bool picture = arm.starts_with("CONTROL a part");
      say((picture ? sum.bad_pictures : sum.bad_numbers) == sum.draws && sum.draws == shaders.vertex.size(), "must fail in every draw: " + text);
    } else if (arm == "order: two others, cleared, drawn") {
      std::printf("ONLY %s\n", text.c_str());
    } else {
      say(sum.bad_pictures == 0 && sum.bad_numbers == 0 && sum.empty == 0, text);
    }
  }
  if (most_pairs == SIZE_MAX) {
    for (size_t geometry = 0; geometry < geometry_codes.size(); ++geometry) {
      std::string text = "geometry shader " + std::to_string(geometry + 1) + " (" + std::ranges::find(jobs, geometry, &Job::geometry)->name + ", " + std::to_string(geometry_codes[geometry].size()) + " bytes):";
      for (const char* arm : NVIDIA_NAMES) {
        const auto sum = sums.find(arm);
        if (sum == sums.end()) continue;
        const bool right = sum->second.geometry.contains(geometry) && !sum->second.bad_geometry.contains(geometry);
        text += std::string(" ") + arm + (right ? " right" : " WRONG");
      }
      std::printf("%s\n", text.c_str());
    }
  }
  if (debug) {
    std::map<std::string, size_t> said;
    size_t planted = 0;
    for (UINT64 index = 0; index < messages->GetNumStoredMessages(); ++index) {
      SIZE_T size = 0;
      messages->GetMessage(index, nullptr, &size);
      std::vector<uint8_t> bytes(size);
      auto* message = reinterpret_cast<D3D11_MESSAGE*>(bytes.data());
      if (FAILED(messages->GetMessage(index, message, &size)) || message->Severity > D3D11_MESSAGE_SEVERITY_WARNING) continue;
      if (message->ID == D3D11_MESSAGE_ID_DEVICE_SHADER_LINKAGE_NEVERWRITTEN_ALWAYSREADS && planted_messages.contains(index)) {
        ++planted;
        continue;
      }
      ++said[std::string(message->pDescription, std::min<size_t>(message->DescriptionByteLength, 300))];
    }
    if (wants("controls")) say(planted == shaders.vertex.size(), "must be seen by the debug layer in every draw: CONTROL a part that is read trimmed: a linkage error in " + std::to_string(planted) + " of " + std::to_string(shaders.vertex.size()));
    say(said.empty(), "debug layer, every other draw: " + std::to_string(said.size()) + " different errors and warnings");
    for (const auto& [text, times] : said) std::printf("  %zu x %s\n", times, text.c_str());
  }
  std::printf("%s\n", failures == 0 ? "PASS every row" : "FAIL");
  return (failures == 0 ? 0 : 1);
}
