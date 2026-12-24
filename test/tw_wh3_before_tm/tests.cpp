/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Warhammer III's frame below 100 % with the upscaler before the tone mapper (README.md), on the graphics card at a display of 3840x2160:
// the whole add-on (addon.cpp) with its own table of hooks around the shaders the player runs (its own where it replaces one, else the
// game's), a stand-in for the helper that answers a known picture. Arguments: the folder with the game's shaders, a folder for the
// pictures, then the parts to run (numbers of cells, window, stop, inputs, rows, old; none: all but old). Bars, set before any run:
// H1 The frame at 99, 67 and 50 % is the add-on's frame at 100 % on that picture with the same nearest G-buffer: every value within
//    1 / 1023; within 2 / 1023 where the distortion is not 0 (on a picture of slow waves: the card's filter rounds every place to 1 / 256
//    of a texel, 1 / 256 of the step between two texels in the picture), there in the tone mapper's own picture: the game's edge smoothing
//    behind it turns such a last step into up to five, and is exact in the cells without it. With both of the game's TAA shaders, SDR and HDR, with and without a sky
//    draw in the frame. Shown: at least half of the picture neither black nor white, the bloom and the second LUTs change it.
// H2 The 3D markers (the game's 21FC3639, whose soft edge reads the depth it is tested against) are part of H1's frame; without them
//    the picture is another one; the game's depth texture stays bit for bit.
// H3 The copy of the game's depth for the next frame's particles and the interface's depth are the game's own bit for bit.
// H4 After the tone mapper a marker into the same texture draws as without us; the state after every hooked command is as the game
//    bound it; the textures' LOD bias ends with the upscaler.
// H5 Without an upscaler, in the first frames, and in the 9 frames after the helper stopped answering: the frame without an upscaler
//    bit for bit. With bloom those 9 come to it instead (from the fourth on each within 1 / 256): the bloom's groups of 32 write rows
//    past the render size's part (540: 544), its blurs read them a frame later, and no frame of ours has them. Our upscaler is not taken for a third party's. Part old (-Base, the shaders of the build before): the two changed
//    shaders draw a frame of the game's own scale and of a third party's upscaler bit for bit as before.
// H6 The scene's 0.25 arrives as 0.25 for every upscaler, at 100 % with DLSS Input on After Square Root too; K and XeSS get the tone
//    mapper's brightness squared within 0.1 % with every evaluation, 1 before the first, the last value when one can't be used; the
//    others none. The history starts again once on a camera cut, another size, preset or place, never in 20 steady frames. After
//    another size one frame of the game's TAA. The row's values 0, 1, 2 are Before, After Linear, After Square Root; it starts at Before.
// H7 The motion is the game's velocity x (-0.5, 0.5) x the render size, bit for bit as with the upscaler after the tone mapper; so is
//    the sharpening's share. Ray Reconstruction's particle layer: layer.rgb + (1 - layer.a) x colour is the picture with its particles
//    within 1 / 1024, its depth of field guide the brightness the blur added. The Motion Debug View colours a moving object in its place.
//
// DLSS Before Depth of Field: the depth of field's passes in front of the TAA (`Frame::dof`), our shaders and hooks around the game's
// counts; the passes the add-on only looks at (the motion fill, the battle fog, the particles' composite) are bound, not drawn. Parts:
// s0     (prints only) hashes of frames with the row off, at 100, 67 and 50 %: the same lines come from this file built with
//        RENODX_TW_TEST_BASE around the tree and the three shaders before the row.
// place  P0 One evaluation a frame, in front of the depth of field; none there without the motion fill, without the background's blur, with
//        DLSS Input on After below 100 %, with the game's own blurs in place of ours; none at all without a TAA. P2 The row off and on again: one
//        restart of the history at each change of the place, none between, its memory back within 6 frames. P3 Ray Reconstruction: what is
//        shared with the helper is not made again when the place changes, and no depth of field guide is written there.
// handed P1 What the upscaler is handed there: the picture before the depth of field and its depth bit for bit, the game's velocity, the
//        frame's own jitter. Its history and the kept layers start again at a camera cut, its history also when the place changes, never else.
//        T1 The layers' blur sizes, with a tilt shift, are those the game's own place gives: 1 / 1023.
//        M1 A blur of the same shader later in the frame (its own t2 over the display's size) is the one of a frame with the row off.
// blur   H8 The blurred picture at 100, 67 and 50 % is the one of the same shaders over the display's size with a share of 1, on the same
//        picture, heat haze and kept layers: 1 / 1023, every pixel, with and without the second blur in the first one's place.
// flags  H9 The TAA's flags, depth and its output's alpha are those without us, bit for bit, over 8 frames; its colour is the blurred
//        picture. H12 Below 100 % the scene's target is afterwards what it was before the depth of field, and 0 beside it.
// end    H5's bar, with nothing out of focus.
// edge   E1 A sharp shape before a field blurred by 11 pixels, 96 frames, the camera's 16 places: at its edge the last 32 differ by at most
//        .02 (standard deviation); E1f the same with the fog's blur, alone and with the depth of field; E1b their mean is off the right picture
//        by at most .056 / .068 / .094 at 100 / 67 / 50 %, and a spear of 2.2 pixels keeps .78 / .74 / .68 of its contrast.
//        Left out: edges that move. A model on the processor alone says .072 / .080 / .098 off at 1.3 pixels a frame, no trail.
// donut  E2 The kept layers after 8 moving frames are those of NVIDIA Donut's own taa_cs.hlsl (RENODX_TW_TEST_DONUT: the SDK's folder; read
//        when the test runs) fed with this file's numbers: 1 / 1023, every pixel, all four. The layers are the game's formula's.
// sheet  (built with RENODX_TW_TEST_SHEET; pictures and their numbers, no bar) NVIDIA's DLSS itself, preset L, at 67 and 50 %: the finished
//        frame of either place and the right one, standing still and in a slow pan. RENODX_TW_TEST_SHEET: the picture behind the shapes.

#include <d3d11_4.h>
#include <d3d11sdklayers.h>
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
#include <filesystem>
#include <format>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <tuple>
#include <vector>

#include "src/games/twwarhammer3/addon.cpp"
#include "../tw_twin_frame.hpp"
#ifdef RENODX_TW_TEST_SHEET
#include "src/games/talesofarise_dlss/ngx_backend.hpp"
#endif

namespace dlss = twwarhammer3::taa_dlss;
namespace place = twwarhammer3::taa_dlss::internal;

constexpr uint32_t TAA_SHADER = 0x6A8FC282;
constexpr uint32_t TAA_HIGH_SHADER = 0x1ADBFF18;
constexpr uint32_t STRETCH_SHADER = 0xBD009799;
constexpr uint32_t MARKER_SHADER = 0x21FC3639;
constexpr uint32_t BRIGHT_SHADER = 0xE1A30AFC;
constexpr uint32_t DOWN_SHADER = 0xCBBE3C4C;
constexpr uint32_t BLUR_ACROSS_SHADER = 0x743252CD;
constexpr uint32_t BLUR_DOWN_SHADER = 0x011FA545;
constexpr uint32_t UP_SHADER = 0xF632E451;
constexpr uint32_t TONE_MAPPER = 0xE2EE82F8;
constexpr uint32_t RESOLVE_SHADER = 0x55E539AD;
constexpr uint32_t SHARPEN_SHADER = 0x9D3602F2;
constexpr UINT BLOOM_LEVELS = 5;
constexpr UINT SCENE_BIND = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET | D3D11_BIND_UNORDERED_ACCESS;
constexpr size_t CAMERA_FLOATS = 264;

// ---- ReShade's side of the add-on's calls
struct GameDevice : mock::Device {
  reshade::api::resource_desc get_resource_desc(reshade::api::resource resource) const override {
    ComPtr<ID3D11Resource> object = reinterpret_cast<ID3D11Resource*>(resource.handle);
    if (ComPtr<ID3D11Buffer> buffer; SUCCEEDED(object.As(&buffer))) {
      D3D11_BUFFER_DESC desc = {};
      buffer->GetDesc(&desc);
      return reshade::api::resource_desc(desc.ByteWidth, reshade::api::memory_heap::gpu_only, reshade::api::resource_usage::constant_buffer);
    }
    ComPtr<ID3D11Texture2D> texture;
    REQUIRE(SUCCEEDED(object.As(&texture)));
    D3D11_TEXTURE2D_DESC desc = {};
    texture->GetDesc(&desc);
    return reshade::api::resource_desc(desc.Width, desc.Height, 1, 1, static_cast<reshade::api::format>(desc.Format), 1, reshade::api::memory_heap::gpu_only,
                                       reshade::api::resource_usage::shader_resource);
  }
  bool create_resource(const reshade::api::resource_desc& desc, const reshade::api::subresource_data*, reshade::api::resource_usage, reshade::api::resource* out, void** = nullptr) override {
    Made made = Make(desc.texture.width, desc.texture.height, static_cast<DXGI_FORMAT>(desc.texture.format), D3D11_BIND_SHADER_RESOURCE);
    *out = {reinterpret_cast<uint64_t>(made.texture.Detach())};
    return true;
  }
  void destroy_resource(reshade::api::resource resource) override { reinterpret_cast<ID3D11Resource*>(resource.handle)->Release(); }
  bool create_resource_view(reshade::api::resource resource, reshade::api::resource_usage, const reshade::api::resource_view_desc&, reshade::api::resource_view* out) override {
    ID3D11ShaderResourceView* view = nullptr;
    REQUIRE(SUCCEEDED(native->CreateShaderResourceView(reinterpret_cast<ID3D11Resource*>(resource.handle), nullptr, &view)));
    *out = {reinterpret_cast<uint64_t>(view)};
    return true;
  }
  void destroy_resource_view(reshade::api::resource_view view) override { reinterpret_cast<ID3D11View*>(view.handle)->Release(); }
  void update_buffer_region(const void* data, reshade::api::resource resource, uint64_t, uint64_t) override {
    context->UpdateSubresource(reinterpret_cast<ID3D11Resource*>(resource.handle), 0, nullptr, data, 0, 0);
  }
};
static GameDevice game_device;

struct GameList : UntrackedList {
  void copy_resource(reshade::api::resource source, reshade::api::resource dest) override {
    context->CopyResource(reinterpret_cast<ID3D11Resource*>(dest.handle), reinterpret_cast<ID3D11Resource*>(source.handle));
  }
};
static GameList game_list;

struct Queue : reshade::api::command_queue {
  uint64_t get_native() const override { return 0; }
  void get_private_data(const uint8_t[16], uint64_t* data) const override { *data = 0; }
  void set_private_data(const uint8_t[16], uint64_t) override {}
  reshade::api::device* get_device() override { return &game_device; }
  reshade::api::command_queue_type get_type() const override { return reshade::api::command_queue_type::graphics; }
  void wait_idle() const override {}
  void flush_immediate_command_list() const override {}
  reshade::api::command_list* get_immediate_command_list() override { return &game_list; }
  void begin_debug_event(const char*, const float[4]) override {}
  void end_debug_event() override {}
  void insert_debug_marker(const char*, const float[4]) override {}
  bool wait(reshade::api::fence, uint64_t) override { return true; }
  bool signal(reshade::api::fence, uint64_t) override { return true; }
  uint64_t get_timestamp_frequency() const override { return 1; }
};

// ---- The passes
static std::filesystem::path game_folder;
static std::filesystem::path old_folder;  // part old: the two changed shaders of the build before, in our shaders' place

struct Shader {
  ComPtr<ID3D11PixelShader> pixel;
  ComPtr<ID3D11ComputeShader> compute;
};
static const Shader& Get(uint32_t hash, bool compute) {
  static std::map<std::pair<uint32_t, bool>, Shader> shaders;
  const bool old = !old_folder.empty() && (hash == TONE_MAPPER || hash == BRIGHT_SHADER);
  auto& entry = shaders[{hash, old}];
  if (entry.pixel != nullptr || entry.compute != nullptr) return entry;
  std::vector<uint8_t> code;
  // A planted fault may be another build of a shader.
  if (const char* folder = std::getenv("RENODX_TW_TEST_SHADERS")) code = ReadFile(std::filesystem::path(folder) / std::format("0x{:08X}.cso", hash));
  if (!code.empty()) {
    std::printf("  0x%08X is another one\n", hash);
  } else if (old) {
    code = ReadFile(old_folder / std::format("0x{:08X}.cso", hash));
  } else if (const auto found = custom_shaders.find(hash); found != custom_shaders.end() && !found->second.code.empty()) {
    code.assign(found->second.code.begin(), found->second.code.end());
  } else {
    code = ReadFile(game_folder / std::format("0x{:08X}.{}s_5_0.cso", hash, compute ? 'c' : 'p'));
  }
  REQUIRE(!code.empty());
  if (compute) {
    REQUIRE(SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, entry.compute.GetAddressOf())));
  } else {
    REQUIRE(SUCCEEDED(device->CreatePixelShader(code.data(), code.size(), nullptr, entry.pixel.GetAddressOf())));
  }
  return entry;
}

// The game's screen triangle.
constexpr const char* SCREEN_VERTICES = R"(
void main(uint id : SV_VertexID, out float4 position : SV_Position0, out float2 uv : TEXCOORD0) {
  uv = float2((id << 1) & 2, id & 2);
  position = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
})";
// Two rings (instances) in front of the ground and behind the wall, one across the wall's edge, with what the marker's pixel shader reads.
constexpr const char* MARKER_VERTICES = R"(
struct Output {
  float4 position : SV_Position0;
  float3 t0 : TEXCOORD0;
  float4 world : TEXCOORD1;
  float4 uv : TEXCOORD2;
  float4 normal : TEXCOORD3;
  float4 t4 : TEXCOORD4;
  float3 t5 : TEXCOORD5;
  nointerpolation float4 fade : TEXCOORD6;
  float4 t7 : TEXCOORD7;
  float4 t8 : TEXCOORD8;
  nointerpolation uint2 material : TEXCOORD9;
  nointerpolation float t10 : TEXCOORD10;
  nointerpolation uint n1 : NORMAL1;
  float3 t11 : TEXCOORD11;
  float4 c1 : COLOR1;
  centroid float4 tint : COLOR2;
  nointerpolation float4 colour : NORMAL0;
};
Output main(uint id : SV_VertexID, uint instance : SV_InstanceID) {
  const uint corner = id % 6;
  const uint step = id / 6 + ((corner == 1 || corner == 2 || corner == 4) ? 1 : 0);
  const bool outer = corner == 0 || corner == 1 || corner == 3;
  const float angle = step * (6.2831853f / 96);
  const float radius = (instance == 0 ? .31f : .23f) * (outer ? 1.f : .55f);
  const float2 center = (instance == 0) ? float2(.55f, -.37f) : float2(-.06f, -.11f);
  const float depth = (instance == 0) ? .55f : .5f;
  Output o = (Output)0;
  o.position = float4(center + float2(sin(angle), cos(angle) * 1.7777f) * radius, depth, 1);
  o.world = o.position;
  o.uv = float4(outer, step / 96.f, 0, 0);
  o.normal = float4(.3f, 0, 1, 0);
  o.fade = 1;
  o.tint = 1;
  o.colour = 1;
  return o;
})";
constexpr UINT MARKER_CORNERS = 96 * 6;

// What every frame shares.
struct World {
  std::vector<Texel> known_texels;
  Made known;       // the upscaler's answer
  Made waves;       // the one for the distortion: at most 0.02 between two texels, no edge for the game's smoothing
  Made white;
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> grades;
  ComPtr<ID3D11SamplerState> sampler;
  ComPtr<ID3D11BlendState> blend;
  ComPtr<ID3D11DepthStencilState> no_depth, write_depth, test_depth;
  ComPtr<ID3D11RasterizerState> raster;
  ComPtr<ID3D11VertexShader> screen, marker;
  ComPtr<ID3D11ComputeShader> stretch;  // bilinear, for the frame at 100 %
  ComPtr<ID3D11Buffer> injection;
  ComPtr<ID3D11Buffer> material_buffer;
  ComPtr<ID3D11ShaderResourceView> material;
};
static World world;

struct Depth {
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11DepthStencilView> target;
  ComPtr<ID3D11DepthStencilView> read_only;  // the markers' in the game: with one that writes, their shader's own read of the depth is taken away
  ComPtr<ID3D11ShaderResourceView> srv;
};
static Depth MakeDepth(const std::vector<uint32_t>& data) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R24G8_TYPELESS, .SampleDesc = {.Count = 1},
                                     .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data.data(), .SysMemPitch = WIDTH * 4};
  const D3D11_DEPTH_STENCIL_VIEW_DESC target = {.Format = DXGI_FORMAT_D24_UNORM_S8_UINT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
  const D3D11_SHADER_RESOURCE_VIEW_DESC srv = {.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  D3D11_DEPTH_STENCIL_VIEW_DESC read_only = target;
  read_only.Flags = D3D11_DSV_READ_ONLY_DEPTH | D3D11_DSV_READ_ONLY_STENCIL;
  Depth depth;
  REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, &initial, depth.texture.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateDepthStencilView(depth.texture.Get(), &target, depth.target.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateDepthStencilView(depth.texture.Get(), &read_only, depth.read_only.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(depth.texture.Get(), &srv, depth.srv.GetAddressOf())));
  return depth;
}

// The game's textures: all of the display's size, the picture in their top-left at the render size.
struct Chain {
  UINT width = 0;
  UINT height = 0;
  Depth depth, scene_depth, interface_depth, particle_depth;
  Made flags_known, resolved_known;  // what its TAA leaves in H1's frames
  Made colour, output, history, flags, resolved, moment, last_moment, velocity, emissive, mask, distortion;
  ComPtr<ID3D11UnorderedAccessView> flags_target;
  ComPtr<ID3D11ShaderResourceView> flags_srv;
  Made bright, picture, screen, frame_copy;
  std::array<Made, BLOOM_LEVELS> bloom, blurred;
  ComPtr<ID3D11Buffer> camera, camera_updated;
  ComPtr<ID3D11Buffer> exposure_buffer;
  ComPtr<ID3D11ShaderResourceView> exposure;
};

struct Scene {
  bool smooth = false;      // no steps in what the distorted places read
  bool object_only = false; // the velocity: one moving object
};

// A chain whose picture has `width` x `height`; `source_width` x `source_height`: the size whose G-buffer it shows, taken nearest.
static Chain MakeChain(UINT width, UINT height, UINT source_width, UINT source_height, const Scene& scene = {}) {
  Chain chain = {.width = width, .height = height};
  const size_t size = size_t{WIDTH} * HEIGHT;
  std::vector<uint32_t> depth(size, 0x00FFF000u);
  std::vector<float> resolved(size, .99f);
  std::vector<uint32_t> flags(size, 0xFFFFFFFFu);
  std::vector<uint32_t> emissive(size, 0xFFFFFFFFu);
  std::vector<Texel> colour(size, Texel{0, ToHalf(3.f), 0, ToHalf(1.f)});  // green: what still shows of it is wrong
  std::vector<std::array<uint16_t, 2>> velocity(size);
  std::vector<float> moment(size);
  std::vector<float> last_moment(size);
  std::vector<std::array<float, 4>> mask(size_t{source_width} * source_height);
  std::vector<std::array<float, 4>> distortion(mask.size());
  for (UINT y = 0; y < height; ++y) {
    for (UINT x = 0; x < width; ++x) {
      const size_t index = (size_t{y} * WIDTH) + x;
      const UINT sx = static_cast<UINT>((((2ull * x) + 1) * source_width) / (2ull * width));
      const UINT sy = static_cast<UINT>((((2ull * y) + 1) * source_height) / (2ull * height));
      const double u = (sx + .5) / source_width;
      const double v = (sy + .5) / source_height;
      const uint32_t noise = ((sx * 2654435761u) ^ (sy * 2246822519u)) >> 9u;
      const double far_away = (std::abs(u - .35) < .12 && std::abs(v - .55) < .2) ? .3 : .6 + (.3 * u * v) + ((!scene.smooth && ((sx + sy) & 1u) != 0u) ? .03 : 0.);
      resolved[index] = static_cast<float>(far_away);
      depth[index] = static_cast<uint32_t>((far_away * 16777215.) + .5);
      // Second LUTs (2), water (64), and bits the resolve reads.
      const uint32_t bits = scene.smooth ? 2u : (((((sx / 37) + (sy / 29)) % 3 == 0) != ((noise % 11) == 0)) ? 2u : 0u) | (((sx / 90) + (sy / 70)) % 5 == 0 ? 64u : 0u) | (noise & 0x3Cu);
      flags[index] = (bits << 24u) | (noise & 0xFFFFFFu);
      emissive[index] = (((sx / 200) + (sy / 100)) % 7 == 0 ? 700u : 0u) << 20u;
      const bool object = std::abs(u - .7) < .08 && std::abs(v - .3) < .1;
      velocity[index] = scene.object_only ? std::array<uint16_t, 2>{ToHalf(object ? .012f : 0.f), ToHalf(object ? -.007f : 0.f)}
                                          : std::array<uint16_t, 2>{ToHalf(static_cast<float>(.004 * std::sin(sx * .02))), ToHalf(static_cast<float>(.003 * std::cos(sy * .03)))};
      moment[index] = (std::abs(u - .5) < .2) ? static_cast<float>(.5 + (.5 * std::sin(sx * .3))) : 0.f;
      last_moment[index] = (std::abs(u - .52) < .2) ? .6f : 0.f;
      colour[index] = {ToHalf(static_cast<float>(.2 + (.1 * u))), ToHalf(static_cast<float>(.3 * v)), ToHalf((noise & 7u) == 0u ? .6f : .1f), ToHalf(1.f)};
    }
  }
  for (UINT y = 0; y < source_height; ++y) {
    for (UINT x = 0; x < source_width; ++x) {
      const size_t index = (size_t{y} * source_width) + x;
      mask[index][3] = .5f + (.5f * std::sin(static_cast<float>(x) * .05f) * std::cos(static_cast<float>(y) * .07f));
      // Whole 1 / 4096: exact in a half float, and the same however it is filtered.
      distortion[index] = {static_cast<float>(x < 2048 ? x : 4096 - x) / 4096.f, static_cast<float>(y < 1024 ? y : 2048 - y) / 2048.f, 0.f, 0.f};
    }
  }
  chain.depth = MakeDepth(depth);
  chain.scene_depth = MakeDepth(depth);
  chain.interface_depth = MakeDepth(depth);
  chain.particle_depth = MakeDepth(depth);
  chain.resolved_known = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, resolved.data(), WIDTH * 4);
  chain.resolved = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS, resolved.data(), WIDTH * 4);
  const auto flags_texture = [&](UINT bind) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8G8B8A8_TYPELESS, .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = flags.data(), .SysMemPitch = WIDTH * 4};
    Made made;
    REQUIRE(SUCCEEDED(device->CreateTexture2D(&desc, &initial, made.texture.GetAddressOf())));
    return made;
  };
  chain.flags_known = flags_texture(D3D11_BIND_SHADER_RESOURCE);
  chain.flags = flags_texture(SCENE_BIND);
  const D3D11_UNORDERED_ACCESS_VIEW_DESC flags_target = {.Format = DXGI_FORMAT_R8G8B8A8_UINT, .ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D};
  const D3D11_SHADER_RESOURCE_VIEW_DESC flags_srv = {.Format = DXGI_FORMAT_R8G8B8A8_UNORM, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MipLevels = 1}};
  REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(chain.flags.texture.Get(), &flags_target, chain.flags_target.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(chain.flags.texture.Get(), &flags_srv, chain.flags_srv.GetAddressOf())));
  chain.emissive = Make(WIDTH, HEIGHT, DXGI_FORMAT_R10G10B10A2_UNORM, D3D11_BIND_SHADER_RESOURCE, emissive.data(), WIDTH * 4);
  chain.colour = Make(WIDTH, HEIGHT, HALF_FORMAT, SCENE_BIND, colour.data(), WIDTH * sizeof(Texel));
  chain.velocity = Make(WIDTH, HEIGHT, DXGI_FORMAT_R16G16_FLOAT, TEXTURE, velocity.data(), WIDTH * 4);
  chain.moment = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, moment.data(), WIDTH * 4);
  chain.last_moment = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE, last_moment.data(), WIDTH * 4);
  for (Made* made : {&chain.output, &chain.history, &chain.bright, &chain.screen}) *made = Make(WIDTH, HEIGHT, HALF_FORMAT, SCENE_BIND);
  for (Made* made : {&chain.picture, &chain.frame_copy}) *made = Make(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM, TEXTURE);
  for (UINT level = 0; level < BLOOM_LEVELS; ++level) {
    chain.bloom[level] = Make(WIDTH >> (level + 1), HEIGHT >> (level + 1), HALF_FORMAT, SCENE_BIND);
    chain.blurred[level] = Make(WIDTH >> (level + 1), HEIGHT >> (level + 1), HALF_FORMAT, SCENE_BIND);
  }
  // The particles' mask and the distortion are filtered: at 100 % the card's own stretch of the render size's.
  for (const auto& [texture, texels] : {std::pair{&chain.mask, &mask}, std::pair{&chain.distortion, &distortion}}) {
    const bool scaled = width != WIDTH;
    *texture = Make(WIDTH, HEIGHT, scaled ? HALF_FORMAT : DXGI_FORMAT_R32G32B32A32_FLOAT, SCENE_BIND);
    constexpr std::array<float, 4> WRONG = {.9f, .9f, 0.f, 1.f};
    std::vector<Texel> halves(texels->size());
    for (size_t index = 0; index < halves.size(); ++index) std::ranges::transform((*texels)[index], halves[index].begin(), ToHalf);
    const D3D11_BOX box = {.right = source_width, .bottom = source_height, .back = 1};
    Made corner = Make(WIDTH, HEIGHT, HALF_FORMAT, SCENE_BIND);
    context->ClearUnorderedAccessViewFloat(corner.uav.Get(), WRONG.data());
    context->UpdateSubresource(corner.texture.Get(), 0, &box, halves.data(), source_width * sizeof(Texel), 0);
    if (scaled) {
      *texture = corner;
      continue;
    }
    const auto constants = Constants({static_cast<float>(source_width) / WIDTH, static_cast<float>(source_height) / HEIGHT, 1.f / WIDTH, 1.f / HEIGHT});
    context->ClearState();
    context->CSSetShader(world.stretch.Get(), nullptr, 0);
    context->CSSetShaderResources(0, 1, corner.srv.GetAddressOf());
    context->CSSetSamplers(0, 1, world.sampler.GetAddressOf());
    context->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
    context->CSSetUnorderedAccessViews(0, 1, texture->uav.GetAddressOf(), nullptr);
    context->Dispatch(WIDTH / 8, HEIGHT / 8, 1);
    context->ClearState();
  }
  const D3D11_BUFFER_DESC camera = {.ByteWidth = CAMERA_FLOATS * 4, .Usage = D3D11_USAGE_DYNAMIC, .BindFlags = D3D11_BIND_CONSTANT_BUFFER, .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE};
  REQUIRE(SUCCEEDED(device->CreateBuffer(&camera, nullptr, chain.camera.GetAddressOf())));
  chain.camera_updated = Constants(std::vector<float>(CAMERA_FLOATS, 0.f));
  const D3D11_BUFFER_DESC exposure = {.ByteWidth = 4, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE, .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = 4};
  REQUIRE(SUCCEEDED(device->CreateBuffer(&exposure, nullptr, chain.exposure_buffer.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(chain.exposure_buffer.Get(), nullptr, chain.exposure.GetAddressOf())));
  return chain;
}

// ---- The depth of field in front of the TAA
constexpr uint32_t FILL_SHADER = 0xD409F9B5;       // target 0: the velocity
constexpr uint32_t FOG_SHADER = 0x34719E09;        // target 1: the fog's blur
constexpr uint32_t COMPOSITE_SHADER = 0x43606BB8;  // t0: the particles' zeroth moment
constexpr uint32_t SPLIT_SHADER = 0x2A0D335C;
constexpr uint32_t BACKGROUND_SHADER = 0xC7EBC4DD;
constexpr uint32_t FOREGROUND_SHADER = 0x6307144B;
constexpr float KERNEL = 13.f;  // a size of 1 is a radius of 11.25 pixels at the display's

struct Focus {
  float near_max, near_depth, far_depth, far_max;
};
constexpr Focus BOTH_SIDES = {.2f, .4f, .62f, .9f};
constexpr Focus NOTHING = {-2.f, -1.f, 2.f, 3.f};

struct Dof {
  Made scene;  // what the game draws into the scene's target: the render size's corner
  Made fog_blur, distortion, foreground_size, background_size, sharp, layer;
  std::vector<ComPtr<ID3D11Texture2D>> depths;  // one, or one for each of the camera's places
  ComPtr<ID3D11UnorderedAccessView> focus;
  ComPtr<ID3D11Buffer> constants;
  ComPtr<ID3D11Buffer> kernel;
};

static void Upload(const Made& made, const D3D11_BOX& box, const void* data, UINT texel_bytes) {
  context->UpdateSubresource(made.texture.Get(), 0, &box, data, (box.right - box.left) * texel_bytes, 0);
}

// The heat haze's offset at a render pixel: up to .1, 7.6 pixels across and 4.3 down at the display's size (above 0: ToHalf has no sign).
static Texel HazeAt(UINT x, UINT y) {
  return {ToHalf(.05f + (.049f * std::sin(static_cast<float>(x) * .021f))), ToHalf(.05f + (.049f * std::cos(static_cast<float>(y) * .017f))), 0, 0};
}

// Beside the render size's corner the velocity, the fog's blur and the distortion hold what no pass may read. `fog`: x and y in the corner.
// `tilt`: the tilt shift's two angles.
static Dof MakeDof(const Chain& chain, const Focus& focus, std::array<float, 2> fog, bool haze = false, std::array<float, 2> tilt = {}) {
  Dof dof;
  const std::vector<Texel> rubbish(size_t{WIDTH} * HEIGHT, Texel{ToHalf(.9f), ToHalf(1.f), ToHalf(.5f), 0});
  const std::vector<std::array<uint16_t, 2>> wrong(size_t{WIDTH} * HEIGHT, {ToHalf(.5f), ToHalf(1.f)});
  const D3D11_BOX corner = {.right = chain.width, .bottom = chain.height, .back = 1};
  dof.scene = Make(WIDTH, HEIGHT, HALF_FORMAT, SCENE_BIND);
  context->CopyResource(dof.scene.texture.Get(), chain.colour.texture.Get());
  dof.distortion = Make(WIDTH, HEIGHT, HALF_FORMAT, SCENE_BIND, rubbish.data(), WIDTH * sizeof(Texel));
  std::vector<Texel> offsets(size_t{chain.width} * chain.height);
  for (size_t index = 0; haze && index < offsets.size(); ++index) offsets[index] = HazeAt(static_cast<UINT>(index % chain.width), static_cast<UINT>(index / chain.width));
  Upload(dof.distortion, corner, offsets.data(), sizeof(Texel));
  dof.fog_blur = Make(WIDTH, HEIGHT, DXGI_FORMAT_R16G16_FLOAT, SCENE_BIND, wrong.data(), WIDTH * 4);
  const std::vector<std::array<uint16_t, 2>> sizes(offsets.size(), {ToHalf(fog[0]), ToHalf(fog[1])});
  Upload(dof.fog_blur, corner, sizes.data(), 4);
  for (const D3D11_BOX& beside : {D3D11_BOX{.left = chain.width, .right = WIDTH, .bottom = HEIGHT, .back = 1}, D3D11_BOX{.top = chain.height, .right = chain.width, .bottom = HEIGHT, .back = 1}}) {
    if (beside.left < beside.right && beside.top < beside.bottom) Upload(chain.velocity, beside, wrong.data(), 4);
  }
  for (Made* made : {&dof.foreground_size, &dof.background_size}) *made = Make(WIDTH, HEIGHT, DXGI_FORMAT_R16_FLOAT, SCENE_BIND);
  for (Made* made : {&dof.sharp, &dof.layer}) *made = Make(WIDTH, HEIGHT, HALF_FORMAT, SCENE_BIND);
  dof.depths = {chain.scene_depth.texture};
  const std::array<float, 6> info = {0.f, 0.f, focus.near_depth, focus.near_max, focus.far_depth, focus.far_max};
  const D3D11_BUFFER_DESC desc = {.ByteWidth = sizeof(info), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS, .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = sizeof(info)};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = info.data()};
  ComPtr<ID3D11Buffer> buffer;
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &data, buffer.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateUnorderedAccessView(buffer.Get(), nullptr, dof.focus.GetAddressOf())));
  std::vector<float> constants(size_t{38} * 4, 0.f);
  constants[12] = tilt[0];  // g_dof_tilt_shift_angles, c3
  constants[13] = tilt[1];
  dof.constants = Constants(constants);
  dof.kernel = Constants({KERNEL, 0.f, 0.f, 0.f});
  return dof;
}

// The camera's places within a pixel: 2 x 2 of them, the game's 16 (HaltonPlace), or none.
enum class Places : uint8_t { FOUR, HALTON, NONE };
// Where in its pixel frame `number` looks, from the middle, in render pixels, y down; the picture moves the other way.
static std::array<double, 2> HaltonPlace(uint32_t number) {
  std::array<double, 2> result = {-.5, -.5};
  for (size_t axis = 0; axis < 2; ++axis) {
    const uint32_t base = static_cast<uint32_t>(axis) + 2;
    double step = 1.;
    for (uint32_t index = (number % 16) + 1; index != 0; index /= base) {
      step /= base;
      result[axis] += step * (index % base);
    }
  }
  return result;
}

struct Frame {
  uint32_t taa = TAA_SHADER;
  bool known_guides = true;    // the TAA's flags and depth are the chain's own (H1: the same at every size)
  bool markers = true;
  bool distortion = false;
  bool sky = true;             // a sky draw told the add-on the render scale
  bool auto_exposure = false;
  bool updated_camera = false;  // the camera by UpdateSubresource, else mapped
  bool camera_again = true;     // the game uploads it again behind its TAA
  bool portrait = false;        // a marker into the TAA's texture after the tone mapper
  bool camera_moved = false;
  bool second_luts = true;
  float bloom = .6f;
  float brightness = 1.1f;
  const Dof* dof = nullptr;  // the depth of field in front of the TAA
  bool motion_fill = true;
  bool background = true;  // its background's blur
  bool taa_pass = true;
  Places places = Places::FOUR;
  std::function<void()> at_split = nullptr;     // right behind the depth of field's split
  std::function<void()> at_blurred = nullptr;   // ... its last blur
  std::function<void()> at_resolved = nullptr;  // ... the TAA and all its hooks
};

struct Bound {
  std::array<ID3D11ShaderResourceView*, 16> pixel;
  std::array<ID3D11ShaderResourceView*, 16> compute;
  std::array<ID3D11UnorderedAccessView*, 4> outputs;
  std::array<ID3D11RenderTargetView*, 8> targets;
  std::array<ID3D11Buffer*, 14> pixel_buffers;
  std::array<ID3D11Buffer*, 14> compute_buffers;
  ID3D11DepthStencilView* depth;
  D3D11_VIEWPORT viewport;

  bool operator==(const Bound& other) const { return std::memcmp(this, &other, sizeof(Bound)) == 0; }
};
// Addresses only: every reference is given back at once.
static Bound ReadBound() {
  Bound bound;
  std::memset(&bound, 0, sizeof(bound));
  context->PSGetShaderResources(0, 16, bound.pixel.data());
  context->CSGetShaderResources(0, 16, bound.compute.data());
  context->CSGetUnorderedAccessViews(0, 4, bound.outputs.data());
  context->OMGetRenderTargets(8, bound.targets.data(), &bound.depth);
  context->PSGetConstantBuffers(0, 14, bound.pixel_buffers.data());
  context->CSGetConstantBuffers(0, 14, bound.compute_buffers.data());
  UINT count = 1;
  context->RSGetViewports(&count, &bound.viewport);
  const auto release = [](const auto& objects) {
    for (auto* object : objects) {
      if (object != nullptr) object->Release();
    }
  };
  release(bound.pixel);
  release(bound.compute);
  release(bound.outputs);
  release(bound.targets);
  release(bound.pixel_buffers);
  release(bound.compute_buffers);
  release(std::array{bound.depth});
  return bound;
}

struct Command {
  uint32_t shader = 0;
  std::map<UINT, ID3D11ShaderResourceView*> inputs;
  ID3D11RenderTargetView* target = nullptr;
  ID3D11DepthStencilView* depth = nullptr;
  std::array<UINT, 2> viewport = {};
  std::map<UINT, ID3D11UnorderedAccessView*> outputs;
  std::map<UINT, ComPtr<ID3D11Buffer>> buffers;
  std::array<UINT, 2> groups = {};  // not 0: a dispatch
  std::function<void()> after = nullptr;  // right behind the game's own command
  bool dof = false;       // one of the depth of field's three
  bool stand_in = false;  // bound for the add-on to look at, not drawn
  ID3D11RenderTargetView* second_target = nullptr;
};

static uint32_t state_changes = 0;
static bool blurs_refused = false;  // the depth of field's blurs have no table: the game's own run
static bool picture_bias = false;  // the LOD bias was on at a viewport after the upscaler

// The add-on's order: the TAA's and every draw's callback, the shader's own hook, its constants, the draw, what follows it, the
// callbacks' end.
static void Run(const Command& command) {
  namespace actions = renodx::utils::command_action;
  context->ClearState();
  const bool compute = command.groups[0] != 0;
  const bool marker = command.shader == MARKER_SHADER;
  for (const auto& [slot, buffer] : command.buffers) {
    context->PSSetConstantBuffers(slot, 1, buffer.GetAddressOf());
    context->CSSetConstantBuffers(slot, 1, buffer.GetAddressOf());
  }
  context->PSSetConstantBuffers(SHADER_INJECTION_SLOT, 1, world.injection.GetAddressOf());
  if (command.dof) context->CSSetConstantBuffers(SHADER_INJECTION_SLOT, 1, world.injection.GetAddressOf());
  std::array<ID3D11SamplerState*, 8> samplers;
  samplers.fill(world.sampler.Get());
  context->PSSetSamplers(0, 8, samplers.data());
  context->CSSetSamplers(0, 8, samplers.data());
  if (compute) {
    for (const auto& [slot, view] : command.outputs) context->CSSetUnorderedAccessViews(slot, 1, &view, nullptr);
    for (const auto& [slot, view] : command.inputs) context->CSSetShaderResources(slot, 1, &view);
  } else {
    const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(command.viewport[0]), .Height = static_cast<float>(command.viewport[1]), .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
    const reshade::api::viewport bound = {.width = viewport.Width, .height = viewport.Height, .max_depth = 1.f};
    place::OnBindViewports(&game_list, 0, 1, &bound);
    if (place::whole_picture.load()) picture_bias = picture_bias || place::main_view.load();
    context->RSSetState(world.raster.Get());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(marker ? world.marker.Get() : world.screen.Get(), nullptr, 0);
    const std::array<ID3D11RenderTargetView*, 2> targets = {command.target, command.second_target};
    context->OMSetRenderTargets(command.second_target != nullptr ? 2 : (command.target != nullptr ? 1 : 0), targets.data(), command.depth);
    context->OMSetDepthStencilState(marker ? world.test_depth.Get() : (command.depth != nullptr ? world.write_depth.Get() : world.no_depth.Get()), 0);
    if (marker) context->OMSetBlendState(world.blend.Get(), nullptr, 0xFFFFFFFF);
    for (const auto& [slot, view] : command.inputs) context->PSSetShaderResources(slot, 1, &view);
  }
  if (command.stand_in) {
#ifndef RENODX_TW_TEST_BASE
    const Bound bound = ReadBound();
    actions::CommandContext<actions::DrawArguments> looked_at = {.cmd_list = &game_list, .arguments = {.vertex_count = 3, .instance_count = 1}, .matched_shader_hash = command.shader};
    place::OnDofPass(looked_at);
    if (!(ReadBound() == bound) && state_changes++ < 5) std::printf("  the state changed at 0x%08X\n", command.shader);
#endif
    return;
  }
  const Shader& shader = Get(command.shader, compute);
  context->CSSetShader(shader.compute.Get(), nullptr, 0);
  context->PSSetShader(shader.pixel.Get(), nullptr, 0);
  const Bound before = ReadBound();
  actions::CommandContext<actions::DrawArguments> draw = {.cmd_list = &game_list, .arguments = {.vertex_count = 3, .instance_count = 1}, .matched_shader_hash = command.shader};
  actions::CommandContext<actions::DispatchArguments> dispatch = {.cmd_list = &game_list, .arguments = {.group_count_x = command.groups[0], .group_count_y = command.groups[1], .group_count_z = 1}, .matched_shader_hash = command.shader};
  actions::CallbackResult<decltype(draw)> followed;
  actions::CallbackResult<decltype(dispatch)> resolved;
  if (command.shader == TAA_SHADER || command.shader == TAA_HIGH_SHADER) resolved = place::OnTaa(dispatch);
  if (!compute && place::whole_picture.load()) followed = place::OnWholePictureDraw(draw);
  const auto custom = custom_shaders.find(command.shader);
  const bool hooked = custom != custom_shaders.end();
  const bool drawn = !hooked || custom->second.on_draw == nullptr || custom->second.on_draw(&game_list);
  // As mods/shader.hpp: what the hook set goes to this draw.
  std::array<float, (sizeof(ShaderInjectData) + 15) / 16 * 4> values = {};
  std::memcpy(values.data(), &shader_injection, sizeof(shader_injection));
  context->UpdateSubresource(world.injection.Get(), 0, nullptr, values.data(), 0, 0);
  if (command.dof) {
    if (hooked && custom->second.on_replace != nullptr) CHECK("setup", custom->second.on_replace(&game_list) != blurs_refused);
    if (hooked && !blurs_refused && custom->second.get_replacement_pipeline != nullptr) {
      if (const auto other = custom->second.get_replacement_pipeline(&game_list); other.handle != 0u) context->CSSetShader(reinterpret_cast<ID3D11ComputeShader*>(other.handle), nullptr, 0);
    }
#ifndef RENODX_TW_TEST_BASE
    place::OnDofPass(dispatch);  // behind the shader's own hook, as in the game
#endif
  }
  if (drawn && compute) context->Dispatch(dispatch.arguments.group_count_x, dispatch.arguments.group_count_y, 1);
  if (drawn && !compute) context->DrawInstanced(marker ? MARKER_CORNERS : 3, marker ? 2 : 1, 0, 0);
  if (command.after != nullptr) command.after();
  if (hooked && custom->second.on_drawn != nullptr) custom->second.on_drawn(&game_list);
  if (followed.post_callback != nullptr) followed.post_callback(draw, followed.post_data);
  if (resolved.post_callback != nullptr) resolved.post_callback(dispatch, resolved.post_data);
  if (!(ReadBound() == before) && state_changes++ < 5) std::printf("  the state changed at 0x%08X\n", command.shader);
}

static uint32_t frame_number = 0;

static void UploadCamera(const Chain& chain, const Frame& frame, bool jittered) {
  const float width = static_cast<float>(chain.width);
  const float height = static_cast<float>(chain.height);
  std::array<float, CAMERA_FLOATS> c = {};
  const auto row = [&](size_t index, const std::array<float, 4>& values) { std::ranges::copy(values, c.begin() + static_cast<ptrdiff_t>(index * 4)); };
  // Identities but for the projection: a perspective, its last row 0, 0, 1, 0. The markers and the second LUTs read clip space as the world.
  for (const size_t matrix : {2, 10, 14, 18, 22, 26, 30}) {
    for (size_t index = 0; index < 4; ++index) c[((matrix + index) * 4) + index] = 1.f;
  }
  row(6, {1.0805525f, 0.f, 0.f, 0.f});
  row(7, {0.f, 1.0805525f * 16.f / 9.f, 0.f, 0.f});
  row(8, {0.f, 0.f, 1.00004f, -1.00004f});
  row(9, {0.f, 0.f, 1.f, 0.f});
  if (frame.camera_moved) {
    c[0] = 5000.f;
    c[(18 * 4) + 3] = 5000.f;
    c[(2 * 4) + 3] = -5000.f;
  }
  row(34, {1.f, 13000.f, 0.f, 0.f});
  row(35, {static_cast<float>(frame_number) * .033f, static_cast<float>(frame_number - 1) * .033f, 0.f, 0.f});
  row(37, {WIDTH, HEIGHT, 1.f / WIDTH, 1.f / HEIGHT});
  row(39, {width, height, 1.f / width, 1.f / height});
  row(41, {WIDTH, HEIGHT, 1.f / WIDTH, 1.f / HEIGHT});
  c[47 * 4] = width / WIDTH;
  if (jittered && frame.places == Places::HALTON) {
    const auto at = HaltonPlace(frame_number);
    c[place::CAMERA_JITTER] = static_cast<float>(-2. * at[0]) / width;
    c[place::CAMERA_JITTER + 1] = static_cast<float>(2. * at[1]) / height;
  } else if (jittered && frame.places == Places::FOUR) {
    c[place::CAMERA_JITTER] = ((frame_number % 2 == 0) ? .5f : -.4f) / width;
    c[place::CAMERA_JITTER + 1] = ((frame_number % 3 == 0) ? .6f : -.3f) / height;
  }
  if (frame.updated_camera) {
    const reshade::api::resource buffer = {reinterpret_cast<uint64_t>(chain.camera_updated.Get())};
    if (!place::OnUpdateBufferRegion(&game_device, c.data(), buffer, 0, sizeof(c))) context->UpdateSubresource(chain.camera_updated.Get(), 0, nullptr, c.data(), 0, 0);
    return;
  }
  const reshade::api::resource buffer = {reinterpret_cast<uint64_t>(chain.camera.Get())};
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  REQUIRE(SUCCEEDED(context->Map(chain.camera.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)));
  place::OnMapBufferRegion(&game_device, buffer, 0, sizeof(c), reshade::api::map_access::write_discard, &mapped.pData);
  std::memcpy(mapped.pData, c.data(), sizeof(c));
  place::OnUnmapBufferRegion(&game_device, buffer);
  context->Unmap(chain.camera.Get(), 0);
}

// The frame's passes up to the depth of field's end. `moment`: this frame's particles.
static void PlayDepthOfField(const Chain& chain, const Frame& frame, const ComPtr<ID3D11Buffer>& camera, const Made& moment) {
  const Dof& dof = *frame.dof;
  const std::array<UINT, 2> render = {chain.width, chain.height};
  const D3D11_BOX corner = {.right = chain.width, .bottom = chain.height, .back = 1};
  context->CopySubresourceRegion(chain.colour.texture.Get(), 0, 0, 0, 0, dof.scene.texture.Get(), 0, &corner);
  context->CopyResource(chain.depth.texture.Get(), dof.depths[frame_number % dof.depths.size()].Get());
  if (frame.motion_fill) Run({.shader = FILL_SHADER, .target = chain.velocity.rtv.Get(), .viewport = render, .stand_in = true});
  Run({.shader = COMPOSITE_SHADER, .inputs = {{0, moment.srv.Get()}}, .target = chain.colour.rtv.Get(), .viewport = render, .stand_in = true});
  Run({.shader = FOG_SHADER, .target = chain.colour.rtv.Get(), .viewport = render, .stand_in = true, .second_target = dof.fog_blur.rtv.Get()});
  const std::array<UINT, 2> groups = {(chain.width + 31) / 32, (chain.height + 31) / 32};
  Run({.shader = SPLIT_SHADER,
       .inputs = {{0, chain.depth.srv.Get()}, {1, dof.distortion.srv.Get()}, {2, world.white.srv.Get()}, {3, chain.colour.srv.Get()}},
       .outputs = {{0, dof.focus.Get()}, {1, dof.foreground_size.uav.Get()}, {2, dof.background_size.uav.Get()}, {3, dof.sharp.uav.Get()}, {4, dof.layer.uav.Get()}},
       .buffers = {{0, camera}, {1, dof.constants}},
       .groups = groups,
       .after = frame.at_split,
       .dof = true});
  if (frame.background) {
    Run({.shader = BACKGROUND_SHADER, .inputs = {{0, dof.layer.srv.Get()}, {1, dof.background_size.srv.Get()}, {2, dof.fog_blur.srv.Get()}}, .outputs = {{0, dof.sharp.uav.Get()}}, .buffers = {{0, dof.kernel}}, .groups = groups, .dof = true});
  }
  Run({.shader = FOREGROUND_SHADER, .inputs = {{0, dof.sharp.srv.Get()}, {1, dof.foreground_size.srv.Get()}, {2, dof.fog_blur.srv.Get()}}, .outputs = {{0, chain.colour.uav.Get()}}, .buffers = {{0, dof.kernel}}, .groups = groups, .after = frame.at_blurred, .dof = true});
}

// A frame of the game's passes on `chain`; its finished picture is in chain.screen.
static void Play(Chain& chain, const Frame& frame) {
  const auto whole = [](int value) { return std::bit_cast<float>(value); };
  const float share_x = static_cast<float>(chain.width) / WIDTH;
  const float share_y = static_cast<float>(chain.height) / HEIGHT;
  const std::array<UINT, 2> render = {chain.width, chain.height};
  const std::array<UINT, 2> display = {WIDTH, HEIGHT};
  const ComPtr<ID3D11Buffer>& camera = frame.updated_camera ? chain.camera_updated : chain.camera;
  UploadCamera(chain, frame, true);
  if (frame.sky) render_scale::Set(share_x, share_y);
  // The game writes its particles' moments by turns into two textures.
  const bool swapped = frame.dof != nullptr && frame_number % 2 != 0;
  const Made& moment = (swapped ? chain.last_moment : chain.moment);
  const Made& last_moment = (swapped ? chain.moment : chain.last_moment);
  if (frame.dof != nullptr) PlayDepthOfField(chain, frame, camera, moment);
  if (frame.taa_pass) Run({.shader = frame.taa,
       .inputs = {{0, chain.depth.srv.Get()}, {1, moment.srv.Get()}, {2, chain.velocity.srv.Get()}, {3, chain.history.srv.Get()}, {4, chain.colour.srv.Get()},
                  {5, chain.resolved_known.srv.Get()}, {6, last_moment.srv.Get()}, {7, chain.velocity.srv.Get()}},
       .outputs = {{0, chain.flags_target.Get()}, {1, chain.output.uav.Get()}, {2, chain.resolved.uav.Get()}},
       .buffers = {{0, camera}},
       .groups = {(chain.width + 7) / 8, (chain.height + 7) / 8},
       .after = [&] {
         if (!frame.known_guides) return;
         ComPtr<ID3D11UnorderedAccessView> none;
         context->CSSetUnorderedAccessViews(0, 1, none.GetAddressOf(), nullptr);
         context->CSSetUnorderedAccessViews(2, 1, none.GetAddressOf(), nullptr);
         context->CopyResource(chain.flags.texture.Get(), chain.flags_known.texture.Get());
         context->CopyResource(chain.resolved.texture.Get(), chain.resolved_known.texture.Get());
         context->CSSetUnorderedAccessViews(0, 1, chain.flags_target.GetAddressOf(), nullptr);
         context->CSSetUnorderedAccessViews(2, 1, chain.resolved.uav.GetAddressOf(), nullptr);
       }});
  if (frame.at_resolved != nullptr) frame.at_resolved();
  Run({.shader = STRETCH_SHADER, .inputs = {{0, chain.resolved.srv.Get()}}, .depth = chain.depth.target.Get(), .viewport = render, .buffers = {{0, Constants({1.f, 0.f, 0.f, 0.f})}}});
  if (!place::OnCopyResource(&game_list, {reinterpret_cast<uint64_t>(chain.output.texture.Get())}, {reinterpret_cast<uint64_t>(chain.history.texture.Get())})) {
    context->CopyResource(chain.history.texture.Get(), chain.output.texture.Get());
  }
  if (frame.camera_again) UploadCamera(chain, frame, false);
  const auto draw_marker = [&] {
    std::map<UINT, ID3D11ShaderResourceView*> inputs = {{0, chain.depth.srv.Get()}, {7, world.material.Get()}};
    for (UINT slot = 1; slot < 7; ++slot) inputs[slot] = world.white.srv.Get();
    Run({.shader = MARKER_SHADER, .inputs = inputs, .target = chain.output.rtv.Get(), .depth = chain.depth.read_only.Get(), .viewport = render,
         .buffers = {{0, camera}, {1, Constants(std::vector<float>(24, 0.f))}}});
  };
  if (frame.markers) draw_marker();
  constexpr std::array<float, 4> BLACK = {0.f, 0.f, 0.f, 1.f};
  for (const Made* cleared : {&chain.bright, &chain.blurred[0]}) context->ClearRenderTargetView(cleared->rtv.Get(), BLACK.data());
  Run({.shader = BRIGHT_SHADER, .inputs = {{0, chain.emissive.srv.Get()}, {1, chain.flags_srv.Get()}, {2, chain.output.srv.Get()}, {3, chain.mask.srv.Get()}},
       .target = chain.bright.rtv.Get(), .viewport = render,
       .buffers = {{0, camera}, {1, Constants({0.f, .15f, frame.bloom, frame.bloom * .3f, frame.bloom * 2.f, frame.bloom * .1f, 0.f, 0.f})}, {2, Constants({1.f / WIDTH, 1.f / HEIGHT, 0.f, 0.f})}}});
  const auto part = [](UINT size, UINT level) { return (size + (1u << level) - 1) >> level; };
  for (UINT level = 0; level < BLOOM_LEVELS; ++level) {
    const std::array<UINT, 2> size = {part(chain.width, level + 1), part(chain.height, level + 1)};
    const auto texel = Constants({1.f / static_cast<float>(WIDTH >> (level + 1)), 1.f / static_cast<float>(HEIGHT >> (level + 1)), 0.f, 0.f});
    Run({.shader = DOWN_SHADER, .inputs = {{0, (level == 0 ? chain.bright : chain.bloom[level - 1]).srv.Get()}}, .outputs = {{0, chain.bloom[level].uav.Get()}}, .groups = {(size[0] + 31) / 32, (size[1] + 31) / 32}});
    Run({.shader = BLUR_ACROSS_SHADER, .inputs = {{0, chain.bloom[level].srv.Get()}}, .target = chain.blurred[level].rtv.Get(), .viewport = size, .buffers = {{0, camera}, {1, texel}}});
    Run({.shader = BLUR_DOWN_SHADER, .inputs = {{0, chain.blurred[level].srv.Get()}}, .target = chain.bloom[level].rtv.Get(), .viewport = size, .buffers = {{0, camera}, {1, texel}}});
  }
  for (UINT level = BLOOM_LEVELS - 1; level > 0; --level) {
    Run({.shader = UP_SHADER, .inputs = {{0, (level == BLOOM_LEVELS - 1 ? chain.bloom[level] : chain.blurred[level]).srv.Get()}, {1, chain.bloom[level - 1].srv.Get()}},
         .outputs = {{0, chain.blurred[level - 1].uav.Get()}}, .groups = {(part(chain.width, level) + 31) / 32, (part(chain.height, level) + 31) / 32}});
  }
  context->UpdateSubresource(chain.exposure_buffer.Get(), 0, nullptr, &frame.brightness, 0, 0);
  std::map<UINT, ID3D11ShaderResourceView*> tone_inputs = {{0, chain.flags_srv.Get()}, {1, chain.scene_depth.srv.Get()}, {2, chain.output.srv.Get()}, {3, chain.blurred[0].srv.Get()},
                                                          {4, chain.exposure.Get()}, {5, chain.distortion.srv.Get()}};
  for (UINT slot = 6; slot < 12; ++slot) tone_inputs[slot] = world.grades[slot < 9 ? 0 : 1].Get();
  std::vector<float> to_screen = {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, .6f, 0.f, 0.f, 0.f, .3f, 0.f, 0.f, 0.f};
  const float strength = frame.second_luts ? 1.f : 0.f;
  to_screen.insert(to_screen.end(), {.1f, share_x, whole(frame.distortion ? 1 : 0), .15f * strength, .9f * strength, .2f, 1.6f, 0.f});
  Run({.shader = TONE_MAPPER, .inputs = tone_inputs, .target = chain.picture.rtv.Get(), .viewport = display,
       .buffers = {{0, Constants({1.f, 2.2f, 1.f / 2.2f, 0.f})}, {1, camera}, {2, Constants(std::vector<float>(size_t{30} * 4, 0.f))},
                   {3, Constants({frame.auto_exposure ? .01f : frame.brightness, .3f, whole(frame.auto_exposure ? 1 : 0), 0.f})}, {4, Constants(to_screen)}}});
  if (frame.portrait) {
    constexpr std::array<float, 4> CLEAR = {.1f, .1f, .1f, 1.f};
    context->ClearRenderTargetView(chain.output.rtv.Get(), CLEAR.data());
    UploadCamera(chain, frame, false);
    draw_marker();
  }
  context->CopyResource(chain.particle_depth.texture.Get(), chain.depth.texture.Get());
  Run({.shader = RESOLVE_SHADER, .inputs = {{0, chain.picture.srv.Get()}, {1, chain.flags_srv.Get()}}, .target = chain.screen.rtv.Get(), .viewport = display, .buffers = {{0, camera}}});
  Run({.shader = STRETCH_SHADER, .inputs = {{0, chain.depth.srv.Get()}}, .depth = chain.interface_depth.target.Get(), .viewport = display, .buffers = {{0, Constants({share_x, 0.f, 0.f, 0.f})}}});
  // The game's strength: its own plus what makes up for its own upscale.
  Run({.shader = SHARPEN_SHADER, .inputs = {{0, chain.frame_copy.srv.Get()}}, .target = chain.screen.rtv.Get(), .viewport = display,
       .buffers = {{0, camera}, {1, Constants({std::clamp(std::clamp((1.f - share_x) * 1.5f, 0.f, 1.f) + .2f, 0.f, 1.f), 0.f, 0.f, 0.f})}}});
  context->ClearState();
}

// ---- The settings and the frame's end
enum class Upscaler : uint8_t { NONE, K, L, M, FSR, XESS };
static twattila::anti_aliasing::Settings settings_now;
static mock::Swapchain swapchain;

static void Pick(Upscaler upscaler, float row = 0.f) {
  twattila::feature_settings::AaSliders sliders = {.dlss_input = row, .texture_lod_bias = 0.f};  // no samplers here
  sliders.method = (upscaler == Upscaler::NONE) ? 0.f : ((upscaler == Upscaler::FSR) ? 6.f : ((upscaler == Upscaler::XESS) ? 7.f : 5.f));
  sliders.dlaa_preset = (upscaler == Upscaler::L) ? 2.f : ((upscaler == Upscaler::M) ? 1.f : 0.f);
  settings_now = twattila::feature_settings::AaSettings(sliders);
  settings_now.frame_gamma = 2.2f;
  settings_now.frame_generation = 0;
  settings_now.reflex = 0;
  settings_now.ray_reconstruction = false;
  settings_now.ray_tracing = false;
  settings_now.ray_traced_guides = false;
  settings_now.ray_traced_reflections = false;
  auto& bridge = twattila::dlaa_bridge::bridge;
  bridge.upscaler = twattila::anti_aliasing::UpscalerOf(settings_now.method);
  bridge.fg_backend = settings_now.frame_backend;
  const bool before = row == 0.f || bridge.upscaler != twattila::dlaa_bridge::UPSCALER_DLSS;
  bridge.options.exposure_texture = before && (upscaler == Upscaler::K || upscaler == Upscaler::XESS);
}

static void Present() {
  static Queue queue;
  place::OnPresent(&queue, &swapchain, nullptr, nullptr, 0, nullptr);
  aa_target::OnPresent(&queue, &swapchain, nullptr, nullptr, 0, nullptr);
  bloom_fix::OnPresent(&queue, &swapchain, nullptr, nullptr, 0, nullptr);
  // Without an upscaler Update would give the stand-in's textures back: they stay, the bridge says it has none.
  const bool upscales = twattila::anti_aliasing::Upscales(settings_now.method);
  twattila::dlaa_bridge::bridge.width = upscales ? WIDTH : 0;
  dlss::Update(&swapchain, settings_now, !bloom_fix::upscaled, false);
  render_scale::Set(0.f, 0.f);
  ++frame_number;
}

// As at the game's start with these settings.
static void Forget() {
  const auto wanted = settings_now;
  settings_now.method = twattila::anti_aliasing::Method::OFF;
  Present();
  settings_now = wanted;
  auto& state = place::state;
  state.frame += 100;
  state.objects.whole = {};
  state.good_sizes.clear();
  if (state.objects.exposure_uav) {
    constexpr std::array<float, 4> ONE = {1.f, 1.f, 1.f, 1.f};
    context->ClearUnorderedAccessViewFloat(state.objects.exposure_uav.Get(), ONE.data());
  }
  // The first takes the settings, the second watches for the camera.
  Present();
  Present();
}

// Every texture the frames write, as MakeChain left it (the bloom's hold the last frames' beside the render size's part).
static void ClearHistory(const Chain& chain) {
  constexpr std::array<float, 4> BLACK = {};
  for (const Made* made : {&chain.history, &chain.output, &chain.bright, &chain.screen}) context->ClearUnorderedAccessViewFloat(made->uav.Get(), BLACK.data());
  for (const auto* levels : {&chain.bloom, &chain.blurred}) {
    for (const Made& made : *levels) context->ClearUnorderedAccessViewFloat(made.uav.Get(), BLACK.data());
  }
  context->CopyResource(chain.depth.texture.Get(), chain.scene_depth.texture.Get());
  context->CopyResource(chain.flags.texture.Get(), chain.flags_known.texture.Get());
  context->CopyResource(chain.resolved.texture.Get(), chain.resolved_known.texture.Get());
}

static void SetPicture(float mode) {
  shader_injection.peak_white_nits = 800.f;
  shader_injection.diffuse_white_nits = 203.f;
  shader_injection.graphics_white_nits = 203.f;
  shader_injection.swap_chain_encoding = (mode != 0.f) ? 1.f : 2.f;
  shader_injection.hdr = mode;
}

static uint64_t Hash(ID3D11Texture2D* texture, UINT texel_bytes) {
  UINT width = 0;
  UINT height = 0;
  const auto bytes = ReadBack(texture, texel_bytes, &width, &height);
  uint64_t hash = 14695981039346656037ull;
  for (size_t index = 0; index + 8 <= bytes.size(); index += 8) {
    uint64_t value = 0;
    std::memcpy(&value, &bytes[index], 8);
    hash = (hash ^ value) * 1099511628211ull;
    hash ^= hash >> 29u;
  }
  return hash;
}

static float SentExposure() {
  UINT width = 0;
  UINT height = 0;
  uint16_t value = 0;
  std::memcpy(&value, ReadBack(twattila::dlaa_bridge::bridge.dlss_exposure_texture.texture.Get(), 2, &width, &height).data(), 2);
  return FromHalf(value);
}

static void MakeWorld() {
  world.known_texels.resize(size_t{WIDTH} * HEIGHT);
  for (UINT y = 0; y < HEIGHT; ++y) {
    for (UINT x = 0; x < WIDTH; ++x) {
      const double u = (x + .5) / WIDTH;
      const double v = (y + .5) / HEIGHT;
      const double fine = .5 + (.5 * std::sin(x * .9) * std::sin(y * .7));
      const bool lamp = std::fmod(u * 13., 1.) < .02 && std::fmod(v * 7., 1.) < .04;
      const bool wall = std::fmod((u * 5.) + (v * 2.), 1.) < .5;
      std::array<double, 3> colour = {(wall ? .35 : .06) * (.5 + (fine * .5)) * (1.2 - (v * .5)), (wall ? .24 : .08) * (.6 + (fine * .4)), (wall ? .1 : .12) * (.7 + (fine * .3 * v))};
      if (lamp) colour = {4., 3., 1.5};
      Texel& texel = world.known_texels[(size_t{y} * WIDTH) + x];
      for (size_t channel = 0; channel < 3; ++channel) texel[channel] = ToHalf(static_cast<float>(colour[channel]));
      texel[3] = ToHalf(1.f);
    }
  }
  world.known = Make(WIDTH, HEIGHT, HALF_FORMAT, D3D11_BIND_SHADER_RESOURCE, world.known_texels.data(), WIDTH * sizeof(Texel));
  std::vector<Texel> waves(world.known_texels.size());
  for (UINT y = 0; y < HEIGHT; ++y) {
    for (UINT x = 0; x < WIDTH; ++x) {
      const float across = std::sin(static_cast<float>(x) * .1f);
      const float down = std::sin(static_cast<float>(y) * .085f);
      waves[(size_t{y} * WIDTH) + x] = {ToHalf(.4f + (.2f * across)), ToHalf(.4f + (.2f * down)), ToHalf(.4f + (.1f * across) + (.1f * down)), ToHalf(1.f)};
    }
  }
  world.waves = Make(WIDTH, HEIGHT, HALF_FORMAT, D3D11_BIND_SHADER_RESOURCE, waves.data(), WIDTH * sizeof(Texel));
  constexpr uint32_t WHITE = 0xFFFFFFFFu;
  world.white = Make(1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, D3D11_BIND_SHADER_RESOURCE, &WHITE, 4);
  for (size_t second = 0; second < 2; ++second) {
    std::vector<float> grade(size_t{16} * 16 * 16 * 4, 1.f);
    for (size_t index = 0; index < 4096; ++index) {
      const std::array<size_t, 3> steps = {index % 16, (index / 16) % 16, index / 256};
      for (size_t channel = 0; channel < 3; ++channel) {
        const float value = static_cast<float>(steps[channel]) / 15.f;
        grade[(index * 4) + channel] = (second == 0) ? std::pow(value, 1.f + (.05f * static_cast<float>(channel))) : (channel == 1 ? value * .4f : std::sqrt(value));
      }
    }
    const D3D11_TEXTURE3D_DESC desc = {.Width = 16, .Height = 16, .Depth = 16, .MipLevels = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .Usage = D3D11_USAGE_DEFAULT,
                                       .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = grade.data(), .SysMemPitch = 256, .SysMemSlicePitch = 4096};
    ComPtr<ID3D11Texture3D> texture;
    REQUIRE(SUCCEEDED(device->CreateTexture3D(&desc, &data, texture.GetAddressOf())));
    REQUIRE(SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, world.grades[second].GetAddressOf())));
  }
  const D3D11_SAMPLER_DESC sampler = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                      .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .ComparisonFunc = D3D11_COMPARISON_NEVER, .MaxLOD = D3D11_FLOAT32_MAX};
  REQUIRE(SUCCEEDED(device->CreateSamplerState(&sampler, world.sampler.GetAddressOf())));
  D3D11_BLEND_DESC blend = {};
  blend.RenderTarget[0] = {.BlendEnable = TRUE, .SrcBlend = D3D11_BLEND_SRC_ALPHA, .DestBlend = D3D11_BLEND_INV_SRC_ALPHA, .BlendOp = D3D11_BLEND_OP_ADD, .SrcBlendAlpha = D3D11_BLEND_ONE,
                           .DestBlendAlpha = D3D11_BLEND_ONE, .BlendOpAlpha = D3D11_BLEND_OP_ADD, .RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL};
  REQUIRE(SUCCEEDED(device->CreateBlendState(&blend, world.blend.GetAddressOf())));
  const D3D11_DEPTH_STENCIL_DESC no_depth = {.DepthFunc = D3D11_COMPARISON_ALWAYS};
  const D3D11_DEPTH_STENCIL_DESC write_depth = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL, .DepthFunc = D3D11_COMPARISON_ALWAYS};
  const D3D11_DEPTH_STENCIL_DESC test_depth = {.DepthEnable = TRUE, .DepthFunc = D3D11_COMPARISON_LESS_EQUAL};
  REQUIRE(SUCCEEDED(device->CreateDepthStencilState(&no_depth, world.no_depth.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateDepthStencilState(&write_depth, world.write_depth.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateDepthStencilState(&test_depth, world.test_depth.GetAddressOf())));
  const D3D11_RASTERIZER_DESC raster = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
  REQUIRE(SUCCEEDED(device->CreateRasterizerState(&raster, world.raster.GetAddressOf())));
  const auto screen = Compile(SCREEN_VERTICES, "vs_5_0");
  const auto marker = Compile(MARKER_VERTICES, "vs_5_0");
  const auto stretch = Compile(R"(
Texture2D<float4> t : register(t0);
SamplerState s : register(s0);
RWTexture2D<float4> u : register(u0);
cbuffer b : register(b0) { float2 share; float2 texel; }
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  // The bright pass's own arithmetic: the card's filter rounds the place to 1 / 256 of a texel.
  const float2 uv = (id.xy + .5f) * texel;
  u[id.xy] = t.SampleLevel(s, min(uv * share, share - .5f * texel), 0);
})", "cs_5_0");
  REQUIRE(SUCCEEDED(device->CreateVertexShader(screen->GetBufferPointer(), screen->GetBufferSize(), nullptr, world.screen.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateVertexShader(marker->GetBufferPointer(), marker->GetBufferSize(), nullptr, world.marker.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateComputeShader(stretch->GetBufferPointer(), stretch->GetBufferSize(), nullptr, world.stretch.GetAddressOf())));
  world.injection = Constants(std::vector<float>((sizeof(ShaderInjectData) + 15) / 16 * 4, 0.f));
  // The marker's material (its 49 floats by byte offset / 4): its three textures' red, the soft edge over 0.4 of depth (what lies behind the rings is .05 to .3 behind them), no scrolling.
  std::vector<float> material(49, 0.f);
  for (const size_t one : {0, 4, 8, 15, 16, 17, 18, 21, 22, 27, 28, 30, 31, 32, 39, 40, 41, 42, 43, 44, 45, 46}) material[one] = 1.f;
  material[23] = 1.4f;
  material[24] = .7f;
  material[25] = .2f;
  material[26] = 1.f;
  material[29] = .4f;
  const D3D11_BUFFER_DESC desc = {.ByteWidth = 196, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE, .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = 196};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = material.data()};
  REQUIRE(SUCCEEDED(device->CreateBuffer(&desc, &data, world.material_buffer.GetAddressOf())));
  REQUIRE(SUCCEEDED(device->CreateShaderResourceView(world.material_buffer.Get(), nullptr, world.material.GetAddressOf())));
}

// What a frame leaves for the next one and for other views.
struct Left {
  uint64_t depth;
  uint64_t particle_depth;
  uint64_t interface_depth;
  bool operator==(const Left&) const = default;
};
static Left ReadLeft(const Chain& chain) {
  return {.depth = Hash(chain.depth.texture.Get(), 4), .particle_depth = Hash(chain.particle_depth.texture.Get(), 4), .interface_depth = Hash(chain.interface_depth.texture.Get(), 4)};
}

struct Size {
  UINT width;
  UINT height;
};
constexpr std::array<Size, 3> SIZES = {{{1920, 1080}, {2572, 1446}, {3802, 2138}}};
constexpr std::array<Size, 3> DOF_SIZES = {{{WIDTH, HEIGHT}, {2572, 1446}, {1920, 1080}}};

int main(int argc, char** argv) {
  REQUIRE(argc >= 3);
  game_folder = argv[1];
  picture_folder = argv[2];
  const auto asked = [&](std::string_view part) { return std::ranges::find(argv + 3, argv + argc, part, [](const char* text) { return std::string_view(text); }) != argv + argc; };
  const auto wanted = [&](std::string_view part) { return argc < 4 || asked(part); };
  const bool debug_messages = std::getenv("RENODX_TW_TEST_DEBUG") != nullptr;
  StartDevice(debug_messages ? D3D11_CREATE_DEVICE_DEBUG : 0);
  game_device.native = device;
  game_list.owner = &game_device;
  game_list.native = mock_list.native;
  swapchain.owner = &game_device;
  render_scale::back_buffer_width = WIDTH;
  render_scale::back_buffer_height = HEIGHT;
  renodx::utils::resource::shared.RegisterModule();  // the tone mapper's hook asks it for its target
  BuildRuntimeData();
  for (auto* setting : settings) {
    if (setting->binding != nullptr) *setting->binding = setting->default_value;
  }
  MakeWorld();
  StandInHelper helper;
  auto& bridge = twattila::dlaa_bridge::bridge;
  context->CopyResource(bridge.output.texture.Get(), world.known.texture.Get());
  REQUIRE(place::Create(device.Get()));

  const auto play = [&](Chain& chain, const Frame& frame) {
    Play(chain, frame);
    Present();
  };
  // Until the upscaler runs: at another size one frame is the game's.
  const auto start = [&](Chain& chain, const Frame& frame) {
    Forget();
    ClearHistory(chain);
    answer.store(1);
    for (int index = 0; index < 3; ++index) play(chain, frame);
    CHECK("setup", place::state.evaluated_frame + 1 == place::state.frame);
  };

  struct Cell {
    const char* name;
    size_t size;
    Frame frame;
    float mode;
  };
  const std::vector<Cell> cells = {
      {"50 %, HDR", 0, {}, 4.f},
      {"50 %, SDR, TAA High, no sky", 0, {.taa = TAA_HIGH_SHADER, .sky = false, .auto_exposure = true, .updated_camera = true}, 0.f},
      {"67 %, HDR, TAA High", 1, {.taa = TAA_HIGH_SHADER}, 1.f},
      {"67 %, SDR, no sky, markers before the camera's upload", 1, {.sky = false, .camera_again = false}, 0.f},
      {"99 %, HDR, no sky", 2, {.sky = false}, 4.f},
      {"99 %, SDR, TAA High", 2, {.taa = TAA_HIGH_SHADER, .updated_camera = true}, 0.f},
      {"50 %, HDR, distortion", 0, {.markers = false, .distortion = true}, 1.f},
      {"67 %, SDR, distortion", 1, {.markers = false, .distortion = true}, 0.f},
  };
  for (size_t number = 0; number < cells.size(); ++number) {
    if (!wanted(std::to_string(number))) continue;
    const Cell& cell = cells[number];
    const Size size = SIZES[cell.size];
    const Scene scene = {.smooth = cell.frame.distortion};
    SetPicture(cell.mode);
    state_changes = 0;
    picture_bias = false;
    const Made& answered = (cell.frame.distortion ? world.waves : world.known);
    context->CopyResource(bridge.output.texture.Get(), answered.texture.Get());
    Chain chain = MakeChain(size.width, size.height, size.width, size.height, scene);

    // H2, H3, H5: without an upscaler, and the first frame with one.
    Pick(Upscaler::NONE);
    Forget();
    ClearHistory(chain);
    for (int index = 0; index < 2; ++index) play(chain, cell.frame);
    const Left game_left = ReadLeft(chain);
    const uint64_t game_picture = Hash(chain.screen.texture.Get(), 8);
    Pick(Upscaler::L);
    Forget();
    ClearHistory(chain);
    const uint32_t before = evaluations.load();
    play(chain, cell.frame);
    const uint32_t first = evaluations.load() - before;
    Play(chain, cell.frame);
    const uint32_t second = evaluations.load() - before - first;
    std::printf("H5 %s: %u and %u evaluations in the first two frames (want 0 and 1), sent %ux%u\n", cell.name, first, second, shared.width, shared.height);
    CHECK("H5", first == 0 && second == 1 && shared.width == size.width && shared.height == size.height);
    const bool as_upscaled = bloom_fix::upscale_seen || bloom_fix::upscaled;
    Present();
    CHECK("H5", !as_upscaled && !bloom_fix::upscaled);
    play(chain, cell.frame);
    const Left ours_left = ReadLeft(chain);
    std::printf("H2 %s: the game's depth is its own: %d; H3: the particles' copy %d, the interface's %d (want 1 1 1)\n", cell.name, ours_left.depth == game_left.depth ? 1 : 0,
                ours_left.particle_depth == game_left.particle_depth ? 1 : 0, ours_left.interface_depth == game_left.interface_depth ? 1 : 0);
    CHECK("H2", ours_left.depth == game_left.depth);
    CHECK("H3", ours_left == game_left);
    const auto ours = Halves(chain.screen.texture.Get());
    const auto ours_mapped = Halves(aa_target::data.texture);
    CHECK("H5", Hash(chain.screen.texture.Get(), 8) != game_picture);

    // H1.
    Chain whole = MakeChain(WIDTH, HEIGHT, size.width, size.height, scene);
    const auto reference = [&](const Frame& frame) {
      start(whole, frame);
      return Halves(whole.screen.texture.Get());
    };
    const auto want = reference(cell.frame);
    const Difference mapped = Compare(ours_mapped, Halves(aa_target::data.texture));
    const Difference difference = Compare(ours, want);
    const double bar = (cell.frame.distortion ? 2. : 1.) / 1023.;
    std::printf("H1 %s: worst %.6f (bar %.6f), %zu values past 1 / 1023\n", cell.name, difference.worst, bar, difference.past);
    if (difference.past != 0) {
      const size_t at = difference.worst_index;
      std::printf("  between (%zu, %zu) and (%zu, %zu), the worst at (%zu, %zu): %.4f %.4f %.4f, want %.4f %.4f %.4f\n", difference.box[0], difference.box[1], difference.box[2], difference.box[3],
                  at % WIDTH, at / WIDTH, FromHalf(ours[at][0]), FromHalf(ours[at][1]), FromHalf(ours[at][2]), FromHalf(want[at][0]), FromHalf(want[at][1]), FromHalf(want[at][2]));
    }
    CHECK("H1", (cell.frame.distortion ? mapped.worst : difference.worst) <= bar);
    std::printf("  the tone mapper's picture, before the game's edge smoothing: worst %.6f, %zu values past 1 / 1023\n", mapped.worst, mapped.past);
    // Textures of the same size in both: where a difference starts.
    for (const auto& [name, mine, theirs] : std::to_array<std::tuple<const char*, ID3D11Texture2D*, ID3D11Texture2D*>>(
             {{"scene with markers", chain.output.texture.Get(), whole.output.texture.Get()}, {"bright pass", chain.bright.texture.Get(), whole.bright.texture.Get()}, {"bloom", chain.blurred[0].texture.Get(), whole.blurred[0].texture.Get()}})) {
      const auto a = Halves(mine);
      const auto b = Halves(theirs);
      double worst = 0.;
      size_t differ = 0;
      for (size_t index = 0; index < a.size(); ++index) {
        for (size_t channel = 0; channel < 3; ++channel) worst = std::max(worst, std::abs(double{FromHalf(a[index][channel])} - FromHalf(b[index][channel])));
        differ += (std::memcmp(&a[index], &b[index], 6) != 0) ? 1 : 0;
      }
      std::printf("  %s: %zu texels differ, by %.6f at most\n", name, differ, worst);
    }
    size_t between = 0;
    for (const Texel& texel : want) between += (FromHalf(texel[1]) > .02f && FromHalf(texel[1]) < .98f) ? 1 : 0;
    const std::string file = std::format("cell_{}", number);
    SavePicture(ours, file + "_ours");
    SavePicture(want, file + "_reference");
    std::printf("H1 %s: %.1f %% of the picture between black and white (bar 50)\n", cell.name, 100. * static_cast<double>(between) / static_cast<double>(want.size()));
    CHECK("H1", between * 2 > want.size());
    if (number == 0) {
      // Every part of the frame is in the picture.
      for (const auto& [name, frame] : std::to_array<std::pair<const char*, Frame>>({{"markers", {.markers = false}}, {"bloom", {.bloom = 0.f}}, {"second LUTs", {.second_luts = false}}})) {
        const Difference part = Compare(want, reference(frame));
        std::printf("H1 without %s %zu values change, by %.4f at most (want many)\n", name, part.past, part.worst);
        CHECK("H1", part.past > 20000 && part.worst > .02);
      }
    }
    std::printf("H4 %s: %u commands left another state (want 0), the LOD bias on behind the upscaler %d (want 0)\n", cell.name, state_changes, picture_bias ? 1 : 0);
    CHECK("H4", state_changes == 0 && !picture_bias);
  }

  context->CopyResource(bridge.output.texture.Get(), world.known.texture.Get());

  if (wanted("window")) {
    // H4: what comes after the tone mapper; the LOD bias's own size made known.
    SetPicture(4.f);
    for (const bool updated : {false, true}) {
      const Size size = SIZES[updated ? 1 : 0];
      const Frame frame = {.updated_camera = updated, .portrait = true};
      Chain chain = MakeChain(size.width, size.height, size.width, size.height);
      Pick(Upscaler::NONE);
      Forget();
      for (int index = 0; index < 2; ++index) play(chain, frame);
      const auto game = Halves(chain.output.texture.Get());
      Pick(Upscaler::L);
      start(chain, frame);
      place::biased_size.store((static_cast<uint64_t>(size.width) << 32u) | size.height);
      place::main_view.store(true);
      picture_bias = false;
      Play(chain, frame);
      const auto ours = Halves(chain.output.texture.Get());
      const Difference difference = Compare(ours, game);
      size_t drawn = 0;
      for (const Texel& texel : game) drawn += (texel != Texel{ToHalf(.1f), ToHalf(.1f), ToHalf(.1f), ToHalf(1.f)}) ? 1 : 0;
      std::printf("H4 a marker after the tone mapper: worst %.6f (want 0; it covers %zu pixels), the frame is still whole %d, the LOD bias on behind the upscaler %d (want 0 0)\n", difference.worst, drawn,
                  place::whole_picture.load() ? 1 : 0, picture_bias ? 1 : 0);
      CHECK("H4", difference.worst == 0. && drawn > 10000 && !place::whole_picture.load() && !picture_bias && place::scene_over.load());
      Present();
    }
  }

  if (wanted("stop")) {
    // H5: the helper stops answering, on the game's own TAA with its history.
    SetPicture(1.f);
    for (const auto& [taa, bloom] : std::to_array<std::pair<uint32_t, float>>({{TAA_SHADER, 0.f}, {TAA_HIGH_SHADER, 0.f}, {TAA_SHADER, .6f}, {TAA_HIGH_SHADER, .6f}})) {
      const Size size = SIZES[taa == TAA_SHADER ? 0 : 1];
      const Frame frame = {.taa = taa, .known_guides = false, .bloom = bloom};
      Chain chain = MakeChain(size.width, size.height, size.width, size.height);
      constexpr size_t GOOD = 8;
      constexpr size_t STOPPED = 9;
      std::array<std::vector<std::vector<Texel>>, 2> stopped;
      const auto sequence = [&](Upscaler upscaler) {
        Pick(upscaler);
        Forget();
        frame_number = 1000;
        ClearHistory(chain);
        answer.store(1);
        std::vector<uint64_t> pictures;
        for (size_t index = 0; index < GOOD + STOPPED; ++index) {
          if (index == GOOD) answer.store(0);
          play(chain, frame);
          pictures.push_back(Hash(chain.screen.texture.Get(), 8));
          if (index >= GOOD) stopped[upscaler == Upscaler::NONE ? 0 : 1].push_back(Halves(chain.screen.texture.Get()));
        }
        answer.store(1);
        return pictures;
      };
      const auto game = sequence(Upscaler::NONE);
      const auto ours = sequence(Upscaler::L);
      size_t same = 0;
      size_t moving = 0;
      double late = 0.;  // how far the fourth and later frames are off at most
      for (size_t index = GOOD; index < ours.size(); ++index) {
        same += (ours[index] == game[index]) ? 1 : 0;
        moving += (game[index] != game[index - 1]) ? 1 : 0;
        if (ours[index] == game[index]) continue;
        const Difference off = Compare(stopped[1][index - GOOD], stopped[0][index - GOOD]);
        if (index >= GOOD + 3) late = std::max(late, off.worst);
        std::printf("  frame %zu after its end: off by %.6f at most, %zu values past 1 / 1023 between (%zu, %zu) and (%zu, %zu)\n", index - GOOD, off.worst, off.past, off.box[0], off.box[1], off.box[2], off.box[3]);
      }
      std::printf("H5 from %ux%u, bloom %.1f: the first frame is the game's %d (want 1), a frame with the upscaler not %d (want 1), %zu of %zu frames after its end are (want all, with bloom from the fourth on within 1 / 256: %.6f; %zu differ from the one before)\n", size.width,
                  size.height, bloom, ours[0] == game[0] ? 1 : 0, ours[GOOD - 1] != game[GOOD - 1] ? 1 : 0, same, STOPPED, late, moving);
      CHECK("H5", ours[0] == game[0] && ours[GOOD - 1] != game[GOOD - 1] && (bloom != 0.f ? late < 1. / 256. : same == STOPPED) && moving + 1 >= STOPPED);
    }
  }

  if (wanted("inputs")) {
    // H6.
    CHECK("H6", aa_sliders.dlss_input == 0.f);
    for (const auto& [row, before, root] : std::to_array<std::tuple<float, bool, bool>>({{0.f, true, false}, {1.f, false, false}, {2.f, false, true}})) {
      Pick(Upscaler::L, row);
      std::printf("H6 the row at %.0f: before the tone mapper %d, square root %d (want %d %d)\n", row, settings_now.before_tone_map ? 1 : 0, settings_now.tone_mapped_root ? 1 : 0, before ? 1 : 0, root ? 1 : 0);
      CHECK("H6", settings_now.before_tone_map == before && (before || settings_now.tone_mapped_root == root));
    }
    SetPicture(1.f);
    Chain half = MakeChain(1920, 1080, 1920, 1080);
    Chain whole = MakeChain(WIDTH, HEIGHT, WIDTH, HEIGHT);
    constexpr std::array<float, 4> QUARTER = {.25f, .25f, .25f, 1.f};
    for (Chain* chain : {&half, &whole}) context->ClearUnorderedAccessViewFloat(chain->colour.uav.Get(), QUARTER.data());
    const auto input = [&] {
      UINT width = 0;
      UINT height = 0;
      Texel texel = {};
      std::memcpy(&texel, ReadBack(bridge.color.texture.Get(), sizeof(Texel), &width, &height).data(), sizeof(texel));
      return FromHalf(texel[0]);
    };
    for (const auto& [name, upscaler, reads] : std::to_array<std::tuple<const char*, Upscaler, bool>>(
             {{"K", Upscaler::K, true}, {"L", Upscaler::L, false}, {"M", Upscaler::M, false}, {"FSR", Upscaler::FSR, false}, {"XeSS", Upscaler::XESS, true}})) {
      for (Chain* chain : {&half, &whole}) {
        const bool scaled = chain == &half;
        Pick(upscaler);
        Forget();
        ClearHistory(*chain);
        answer.store(1);
        if (scaled) play(*chain, {});
        play(*chain, {.brightness = 1.3f});
        const float colour = input();
        const bool first_reset = shared.reset != 0;
        const float first = reads ? SentExposure() : 1.f;
        double worst = 0.;
        bool every = (shared.dlss_exposure_written != 0) == reads;
        uint32_t resets = 0;
        double want = 1.3 * 1.3;
        for (int index = 0; index < 20; ++index) {
          // The odd ones from the automatic exposure's buffer; three no upscaler could use.
          const float brightness = (index % 6 == 4) ? std::array<float, 3>{0.f, std::nanf(""), 1000.f}[static_cast<size_t>(index / 6) % 3] : .5f + (.11f * static_cast<float>(index));
          play(*chain, {.auto_exposure = index % 2 == 1, .brightness = brightness});
          resets += shared.reset != 0 ? 1 : 0;
          every = every && (shared.dlss_exposure_written != 0) == reads;
          if (reads) worst = std::max(worst, std::abs((SentExposure() / want) - 1.));
          if (index % 6 != 4) want = double{brightness} * brightness;
        }
        play(*chain, {.camera_moved = true});
        const bool cut = shared.reset != 0;
        std::printf("H6 %s from %s: 0.25 arrives as %.5f, the bridge says root %d; the exposure first %.4f (want 1), then within %.4f %% of the last tone mapper's (bar 0.1 + the texture's step), %s; the history starts "
                    "again at the first %d, in 20 steady frames %u, at the cut %d (want 1 0 1)\n",
                    name, scaled ? "50 %" : "100 %", colour, bridge.color_square_root ? 1 : 0, first, worst * 100., every ? "handed over as it should" : "NOT handed over as it should", first_reset ? 1 : 0, resets, cut ? 1 : 0);
        CHECK("H6", std::abs(colour - .25f) < .0002f && !bridge.color_square_root && first == 1.f && worst < .001 + (1. / 1024.) && every);
        CHECK("H6", first_reset && resets == 0 && cut);
      }
    }
    for (const auto& [name, upscaler] : std::to_array<std::pair<const char*, Upscaler>>({{"L", Upscaler::L}, {"M", Upscaler::M}})) {
      Pick(upscaler, 2.f);
      Forget();
      ClearHistory(whole);
      for (int index = 0; index < 2; ++index) play(whole, {});
      const float colour = input();
      std::printf("H6 %s at 100 %%, the row on After Square Root: 0.25 arrives as %.5f (want 0.25), the bridge says root %d (want 0)\n", name, colour, bridge.color_square_root ? 1 : 0);
      CHECK("H6", std::abs(colour - .25f) < .0002f && !bridge.color_square_root);
    }
    // One thing changes at a time: the frames' evaluations and restarts after it.
    Pick(Upscaler::L);
    Forget();
    ClearHistory(half);
    for (int index = 0; index < 3; ++index) play(half, {});
    const auto after = [&](const char* name, const std::array<uint32_t, 3>& want_evaluations, const std::array<uint32_t, 3>& want_resets) {
      std::array<uint32_t, 3> counted = {};
      std::array<uint32_t, 3> resets = {};
      for (size_t index = 0; index < 3; ++index) {
        const uint32_t before = evaluations.load();
        play(half, {});
        counted[index] = evaluations.load() - before;
        resets[index] = counted[index] != 0 ? shared.reset : 0;
      }
      std::printf("H6 %s: evaluations %u %u %u, the history starts again %u %u %u (want %u %u %u, %u %u %u)\n", name, counted[0], counted[1], counted[2], resets[0], resets[1], resets[2], want_evaluations[0],
                  want_evaluations[1], want_evaluations[2], want_resets[0], want_resets[1], want_resets[2]);
      CHECK("H6", counted == want_evaluations && resets == want_resets);
    };
    after("nothing changed", {1, 1, 1}, {0, 0, 0});
    half.width = 2572;
    half.height = 1446;
    after("another size", {0, 1, 1}, {0, 1, 0});
    half.width = 1920;
    half.height = 1080;
    after("the size before", {0, 1, 1}, {0, 1, 0});
    // After the tone mapper the first frame's own tone mapper proves the size. A proven one runs at once.
    Pick(Upscaler::L, 1.f);
    dlss::Update(&swapchain, settings_now, true, false);
    after("after the tone mapper", {0, 1, 1}, {0, 1, 0});
    Pick(Upscaler::L);
    dlss::Update(&swapchain, settings_now, true, false);
    after("before it again", {1, 1, 1}, {1, 0, 0});
    Pick(Upscaler::L, 1.f);
    dlss::Update(&swapchain, settings_now, true, false);
    after("after it again", {1, 1, 1}, {1, 0, 0});
  }

  if (wanted("rows")) {
    // H7: the motion and the sharpening's share, before against after the tone mapper.
    SetPicture(1.f);
    for (const Size size : {SIZES[0], SIZES[1]}) {
      Chain chain = MakeChain(size.width, size.height, size.width, size.height);
      using Motion = std::array<uint16_t, 2>;
      std::array<std::vector<Motion>, 2> motions;
      std::array<float, 2> terms = {};
      for (const size_t row : {0, 1}) {
        Pick(Upscaler::L, static_cast<float>(row));
        Forget();
        ClearHistory(chain);
        frame_number = 2000;
        for (int frame = 0; frame < 5; ++frame) play(chain, {});
        CHECK("setup", place::state.evaluated_frame + 1 == place::state.frame);
        UINT width = 0;
        UINT height = 0;
        const auto bytes = ReadBack(bridge.motion.texture.Get(), 4, &width, &height);
        motions[row].resize(size_t{size.width} * size.height);
        for (UINT y = 0; y < size.height; ++y) std::memcpy(&motions[row][size_t{y} * size.width], &bytes[size_t{y} * width * 4], size_t{size.width} * 4);
        terms[row] = shader_injection.sharpening_term;
      }
      double worst = 0.;
      size_t differ = 0;
      size_t smear = 0;
      for (UINT y = 0; y < size.height; ++y) {
        for (UINT x = 0; x < size.width; ++x) {
          const size_t index = (size_t{y} * size.width) + x;
          differ += (motions[0][index] != motions[1][index]) ? 1 : 0;
          const std::array<double, 2> want = {FromHalf(ToHalf(static_cast<float>(.004 * std::sin(x * .02)))) * -.5 * size.width, FromHalf(ToHalf(static_cast<float>(.003 * std::cos(y * .03)))) * .5 * size.height};
          const double off = std::max(std::abs(FromHalf(motions[0][index][0]) - want[0]), std::abs(FromHalf(motions[0][index][1]) - want[1]));
          if (std::abs(((x + .5) / size.width) - .5) < .23) {
            smear += off > .01 ? 1 : 0;
          } else {
            worst = std::max(worst, off);
          }
        }
      }
      const float share = static_cast<float>(size.width) / WIDTH;
      std::printf("H7 from %ux%u: the motion is off by %.5f of a pixel at most (bar 0.004), %zu texels differ from the ones after the tone mapper (want 0; the particles change %zu); the sharpening's share %.4f and %.4f (want %.4f)\n",
                  size.width, size.height, worst, differ, smear, terms[0], terms[1], (1.f - share) * 1.5f);
      CHECK("H7", worst < .004 && differ == 0 && std::abs(terms[0] - ((1.f - share) * 1.5f)) < 1e-5f && terms[0] == terms[1]);
    }
    {
      // The Motion Debug View: one moving object.
      const Size size = SIZES[0];
      Chain chain = MakeChain(size.width, size.height, size.width, size.height, {.object_only = true});
      Pick(Upscaler::L);
      settings_now.debug_view = 1;
      start(chain, {.markers = false});
      const ComPtr<ID3D11Texture2D> shown = place::state.objects.display_copy;
      REQUIRE(shown != nullptr);
      const auto picture = Halves(shown.Get());
      size_t wrong = 0;
      size_t inside = 0;
      for (UINT y = 0; y < HEIGHT; ++y) {
        for (UINT x = 0; x < WIDTH; ++x) {
          const double u = ((x / 2) + .5) / size.width;
          const double v = ((y / 2) + .5) / size.height;
          const bool object = std::abs(u - .7) < .08 && std::abs(v - .3) < .1;
          const Texel& texel = picture[(size_t{y} * WIDTH) + x];
          const float most = std::max({FromHalf(texel[0]), FromHalf(texel[1]), FromHalf(texel[2])});
          const float least = std::min({FromHalf(texel[0]), FromHalf(texel[1]), FromHalf(texel[2])});
          inside += object ? 1 : 0;
          wrong += ((most > least + .05f) != object) ? 1 : 0;
        }
      }
      std::printf("H7 the Motion Debug View: %zu pixels coloured wrongly (want 0; the object has %zu)\n", wrong, inside);
      CHECK("H7", wrong == 0 && inside > 100000);
    }
    {
      // Ray Reconstruction's particle layer.
      using namespace twattila::dlaa_bridge;
      const Size size = SIZES[0];
      Chain chain = MakeChain(size.width, size.height, size.width, size.height);
      Pick(Upscaler::L);
      settings_now.ray_reconstruction = true;
      settings_now.reflection_distance_hint = false;
      bridge.guides = true;
      bridge.rr_extra = (1u << RR_EXTRA_PARTICLE_LAYER) | (1u << RR_EXTRA_DOF_GUIDE);
      const Made layer = Make(WIDTH, HEIGHT, HALF_FORMAT, SCENE_BIND);
      bridge.rr_extra_textures[RR_EXTRA_PARTICLE_LAYER] = {.texture = layer.texture, .srv = layer.srv, .uav = layer.uav};
      const Made guide = Make(WIDTH, HEIGHT, DXGI_FORMAT_R16_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
      bridge.rr_extra_textures[RR_EXTRA_DOF_GUIDE] = {.texture = guide.texture, .srv = guide.srv, .uav = guide.uav};
      dlss::rr_particle_layer_row = 1.f;
      dlss::rr_dof_guide_row = 1.f;
      std::vector<Texel> particles(size_t{WIDTH} * HEIGHT, Texel{0, 0, 0, ToHalf(1.f)});
      for (UINT y = 0; y < size.height; ++y) {
        for (UINT x = 0; x < size.width; ++x) {
          if (((x / 50) + (y / 40)) % 2 == 0) particles[(size_t{y} * WIDTH) + x] = {ToHalf(.3f), ToHalf(static_cast<float>(x) / 4000.f), ToHalf(.05f), ToHalf(static_cast<float>(y) / 1200.f)};
        }
      }
      constexpr std::array<float, 4> SHARP = {.05f, .02f, .03f, 1.f};
      const Made before_dof = Make(WIDTH, HEIGHT, HALF_FORMAT, SCENE_BIND);
      context->ClearUnorderedAccessViewFloat(before_dof.uav.Get(), SHARP.data());
      const Made light = Make(WIDTH, HEIGHT, HALF_FORMAT, D3D11_BIND_SHADER_RESOURCE, particles.data(), WIDTH * sizeof(Texel));
      Forget();
      ClearHistory(chain);
      for (int index = 0; index < 3; ++index) {
        auto& state = place::state;
        state.guides_frame = state.frame;
        state.rr_particles_frame = state.frame;
        state.objects.rr_particles = {.texture = light.texture, .srv = light.srv};
        state.rr_before_dof_frame = state.frame;
        state.objects.rr_before_dof = {.texture = before_dof.texture, .srv = before_dof.srv};
        play(chain, {});
      }
      CHECK("setup", place::state.evaluated_frame + 1 == place::state.frame && shared.ray_reconstruction != 0);
      const auto colour = Halves(bridge.color.texture.Get());
      const auto written = Halves(layer.texture.Get());
      const auto game = Halves(chain.colour.texture.Get());
      UINT width = 0;
      UINT height = 0;
      const auto guides = ReadBack(guide.texture.Get(), 2, &width, &height);
      double worst = 0.;
      double worst_guide = 0.;
      for (UINT y = 0; y < size.height; ++y) {
        for (UINT x = 0; x < size.width; ++x) {
          const size_t index = (size_t{y} * WIDTH) + x;
          uint16_t value = 0;
          std::memcpy(&value, &guides[index * 2], 2);
          const auto added = [&](size_t channel) { return double{FromHalf(game[index][channel])} - FromHalf(ToHalf(SHARP[channel])); };
          worst_guide = std::max(worst_guide, std::abs(FromHalf(value) - ((added(0) + (2. * added(1)) + added(2)) / 4.)));
          for (size_t channel = 0; channel < 3; ++channel) {
            const double blended = FromHalf(written[index][channel]) + ((1. - FromHalf(written[index][3])) * FromHalf(colour[index][channel]));
            const double want = FromHalf(particles[index][channel]) + (double{FromHalf(particles[index][3])} * FromHalf(game[index][channel]));
            worst = std::max(worst, std::abs(blended - want));
          }
        }
      }
      std::printf("H7 Ray Reconstruction from 50 %%: the particle layer over the colour is off by %.6f at most, the depth of field guide by %.6f (bar 0.000977)\n", worst, worst_guide);
      CHECK("H7", worst < 1. / 1024. && worst_guide < 1. / 1024. && FromHalf(written[0][0]) > .2f);
      dlss::rr_particle_layer_row = 0.f;
      bridge.guides = false;
      bridge.rr_extra = 0;
    }
  }

  if (asked("old")) {
    // H5: the two changed shaders against those of the build before (the argument after `old`: their folder), at the game's own scale
    // and behind a third party's upscaler.
    const auto folder = std::ranges::find(argv + 3, argv + argc, std::string_view("old"), [](const char* text) { return std::string_view(text); }) + 1;
    REQUIRE(folder != argv + argc);
    for (const bool third_party : {false, true}) {
      for (const float mode : {0.f, 1.f, 4.f}) {
        SetPicture(mode);
        Chain chain = MakeChain(1920, 1080, 1920, 1080);
        std::array<std::vector<Texel>, 2> pictures;
        for (const bool old : {false, true}) {
          old_folder = old ? *folder : "";
          Pick(Upscaler::NONE);
          Forget();
          ClearHistory(chain);
          frame_number = 3000;
          for (int index = 0; index < 3; ++index) {
            bloom_fix::upscaled = third_party;
            play(chain, {.distortion = true});
          }
          pictures[old ? 1 : 0] = Halves(chain.screen.texture.Get());
        }
        old_folder.clear();
        std::printf("H5 %s, mode %.0f: the frame is the one of the shaders before %d (want 1), off by %.6f at most\n", third_party ? "a third party's upscaler" : "the game's own scale", mode,
                    pictures[0] == pictures[1] ? 1 : 0, Compare(pictures[0], pictures[1]).worst);
        CHECK("H5", pictures[0] == pictures[1]);
      }
    }
  }

#ifdef RENODX_TW_TEST_BASE
  constexpr bool BASE = true;
#else
  constexpr bool BASE = false;
#endif
  if (asked("s0") || BASE) {
    // The row off: hashes only, compared with those of the build before.
    shader_injection.dof = 1.f;
    SetPicture(4.f);
    for (const Size size : DOF_SIZES) {
      Chain chain = MakeChain(size.width, size.height, size.width, size.height);
      const Dof dof = MakeDof(chain, BOTH_SIDES, {.2f, 0.f});
      for (const Upscaler upscaler : {Upscaler::NONE, Upscaler::L}) {
        Pick(upscaler);
        Forget();
        ClearHistory(chain);
        frame_number = 4000;
        for (int index = 0; index < 5; ++index) play(chain, {.known_guides = false, .dof = &dof});
        std::printf("S0 %ux%u %s: %016llx %016llx %016llx %016llx %016llx\n", size.width, size.height, upscaler == Upscaler::NONE ? "none" : "L", Hash(chain.colour.texture.Get(), 8), Hash(chain.output.texture.Get(), 8),
                    Hash(chain.history.texture.Get(), 8), Hash(chain.flags.texture.Get(), 4), Hash(chain.screen.texture.Get(), 8));
      }
    }
  }

#ifndef RENODX_TW_TEST_BASE
  const auto before_dof = [&](bool on) {
    dlss::before_dof_row = on ? 1.f : 0.f;
    shader_injection.dof = 1.f;
    SetPicture(4.f);
    context->CopyResource(bridge.output.texture.Get(), world.known.texture.Get());
  };
  const auto ran_before = [&] { return place::state.dof_frame + 1 == place::state.frame; };  // behind Present

  if (asked("place")) {
    before_dof(true);
    for (const Size size : DOF_SIZES) {
      Chain chain = MakeChain(size.width, size.height, size.width, size.height);
      const Dof dof = MakeDof(chain, BOTH_SIDES, {.2f, 0.f});
      struct Case {
        const char* name;
        Frame frame;
        float row;
        uint32_t evaluations;
        bool before;
      };
      const bool scaled = size.width != WIDTH;
      for (const Case& one : std::to_array<Case>({{"a normal frame", {.dof = &dof}, 0.f, 1, true},
                                                  {"without the motion fill", {.dof = &dof, .motion_fill = false}, 0.f, 1, false},
                                                  {"without the background's blur", {.dof = &dof, .background = false}, 0.f, 1, false},
                                                  {"DLSS Input on After", {.dof = &dof}, 1.f, 1, !scaled},
                                                  {"without a TAA", {.dof = &dof, .taa_pass = false}, 0.f, 0, false}})) {
        Pick(Upscaler::L, one.row);
        Forget();
        ClearHistory(chain);
        state_changes = 0;
        // A normal start, so that only the frame's own lack can keep the place away.
        for (int index = 0; index < 4; ++index) play(chain, {.dof = &dof});
        for (int index = 0; index < 2; ++index) play(chain, one.frame);
        const uint32_t before = evaluations.load();
        play(chain, one.frame);
        const uint32_t counted = evaluations.load() - before;
        std::printf("P0 %ux%u, %s: %u evaluations (want %u), in front of the depth of field %d (want %d), %u commands left another state (want 0)\n", size.width, size.height, one.name, counted, one.evaluations,
                    ran_before() ? 1 : 0, one.before ? 1 : 0, state_changes);
        CHECK("P0", counted == one.evaluations && ran_before() == one.before && state_changes == 0);
      }
      Pick(Upscaler::L);
      Forget();
      ClearHistory(chain);
      for (int index = 0; index < 4; ++index) play(chain, {.dof = &dof});
      CHECK("setup", ran_before());
      auto& refused = twwarhammer3::depth_of_field::internal::state.objects.failed;
      refused = true;
      blurs_refused = true;
      for (int index = 0; index < 2; ++index) play(chain, {.dof = &dof});
      const bool stayed = ran_before();
      refused = false;
      blurs_refused = false;
      std::printf("P0 %ux%u, the game's own blurs: in front of the depth of field %d (want 0)\n", size.width, size.height, stayed ? 1 : 0);
      CHECK("P0", !stayed);

      // P2.
      const auto restarts = [&](int frames) {
        std::string text;
        for (int index = 0; index < frames; ++index) {
          const uint32_t before = evaluations.load();
          play(chain, {.dof = &dof});
          text += (evaluations.load() - before != 1) ? 'x' : (shared.reset != 0 ? '1' : '0');
        }
        return text;
      };
      restarts(4);
      const std::string steady = restarts(3);
      CHECK("setup", ran_before());
      dlss::before_dof_row = 0.f;
      const std::string off = restarts(6);
      const bool kept = place::state.objects.before_dof.kept[0].texture != nullptr || place::state.objects.before_dof.layers.texture != nullptr;
      dlss::before_dof_row = 1.f;
      const std::string on = restarts(4);
      std::printf("P2 %ux%u: the history starts again %s in the place, %s with the row off (its memory still there %d), %s with it on again (want 000, 100000, 0, 0100)\n", size.width, size.height, steady.c_str(), off.c_str(),
                  kept ? 1 : 0, on.c_str());
      CHECK("P2", steady == "000" && off == "100000" && !kept && on == "0100" && ran_before());
    }

    // P3. Last of the part: a fault here makes the stand-in's textures again.
    using namespace twattila::dlaa_bridge;
    Chain chain = MakeChain(WIDTH, HEIGHT, WIDTH, HEIGHT);
    const Dof dof = MakeDof(chain, BOTH_SIDES, {.2f, 0.f});
    const Made guide = Make(WIDTH, HEIGHT, DXGI_FORMAT_R16_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
    Pick(Upscaler::L);
    settings_now.ray_reconstruction = true;
    settings_now.reflection_distance_hint = false;
    dlss::rr_dof_guide_row = 1.f;
    bridge.guides = true;
    bridge.rr_extra = 1u << RR_EXTRA_DOF_GUIDE;
    bridge.rr_extra_textures[RR_EXTRA_DOF_GUIDE] = {.texture = guide.texture, .srv = guide.srv, .uav = guide.uav};
    const auto colour = bridge.color.texture;
    Forget();
    ClearHistory(chain);
    bool same = true;
    for (int index = 0; index < 5 && same; ++index) {
      place::state.guides_frame = place::state.frame;
      play(chain, {.dof = &dof});
      same = bridge.color.texture == colour && bridge.rr_extra == 1u << RR_EXTRA_DOF_GUIDE;
    }
    std::printf("P3 Ray Reconstruction: the shared set is the same %d, the last frame in front of the depth of field %d, inputs written %u (want 1 1 0)\n", same ? 1 : 0, ran_before() ? 1 : 0, shared.rr_extra_written);
    CHECK("P3", same && ran_before() && shared.ray_reconstruction != 0 && shared.rr_extra_written == 0);
    REQUIRE(same);
    bridge.guides = false;
    bridge.rr_extra = 0;
    bridge.rr_extra_textures = {};
  }

  if (asked("handed")) {
    for (const Size size : DOF_SIZES) {
      before_dof(true);
      const bool scaled = size.width != WIDTH;
      Chain chain = MakeChain(size.width, size.height, size.width, size.height);
      const Dof dof = MakeDof(chain, BOTH_SIDES, {.2f, 0.f}, false, {2e-4f, 1e-4f});  // up to .19 across and .05 down in depth
      Pick(Upscaler::L);
      Forget();
      ClearHistory(chain);
      frame_number = 8000;
      const Frame frame = {.markers = false, .dof = &dof, .places = Places::HALTON};
      for (int index = 0; index < 6; ++index) play(chain, frame);
      CHECK("setup", ran_before());
      UINT width = 0;
      UINT height = 0;
      const auto colour = Halves(bridge.color.texture.Get());
      const auto scene = Halves(dof.scene.texture.Get());
      const auto depth = ReadBack(bridge.depth.texture.Get(), 4, &width, &height);
      const auto scene_depth = ReadBack(chain.scene_depth.texture.Get(), 4, &width, &height);
      const auto motion = ReadBack(bridge.motion.texture.Get(), 4, &width, &height);
      const auto velocity = ReadBack(chain.velocity.texture.Get(), 4, &width, &height);
      size_t colours_off = 0;
      size_t depths_off = 0;
      double motion_off = 0.;
      for (UINT y = 0; y < size.height; ++y) {
        for (UINT x = 0; x < size.width; ++x) {
          const size_t texel = (size_t{y} * WIDTH) + x;
          colours_off += std::equal(colour[texel].begin(), colour[texel].begin() + 3, scene[texel].begin()) ? 0 : 1;
          float handed = 0.f;
          uint32_t raw = 0;
          std::memcpy(&handed, &depth[texel * 4], 4);
          std::memcpy(&raw, &scene_depth[texel * 4], 4);
          depths_off += std::abs(handed - (static_cast<float>(raw & 0xFFFFFFu) / 16777215.f)) > 1e-6f ? 1 : 0;
          if (std::abs(((x + .5) / size.width) - .5) < .23) continue;  // the particles' smear, H7's
          std::array<uint16_t, 2> pixels = {};
          std::array<uint16_t, 2> clip = {};
          std::memcpy(pixels.data(), &motion[texel * 4], 4);
          std::memcpy(clip.data(), &velocity[texel * 4], 4);
          motion_off = std::max({motion_off, std::abs(double{FromHalf(pixels[0])} - (FromHalf(clip[0]) * -.5 * size.width)), std::abs(double{FromHalf(pixels[1])} - (FromHalf(clip[1]) * .5 * size.height))});
        }
      }
      const auto at = HaltonPlace(frame_number - 1);
      const double jitter_off = std::max(std::abs(shared.jitter_x + at[0]), std::abs(shared.jitter_y + at[1]));
      std::printf("P1 %ux%u: of what the upscaler got %zu colours and %zu depths are not the frame's (want 0 0), the motion is off by %.5f pixels (bar .01), the jitter by %.5f (bar .001)\n", size.width, size.height, colours_off,
                  depths_off, motion_off, jitter_off);
      CHECK("P1", colours_off == 0 && depths_off == 0 && motion_off < .01 && jitter_off < .001);

      const auto resets = [&](const Frame& one) -> uint32_t {
        play(chain, one);
        return shared.reset != 0 ? 1 : 0;
      };
      // At 100 % layers without a history are the frame's own, texel for texel.
      const auto kept_started = [&] {
        const auto& own = place::state.objects.before_dof;
        return Hash(own.kept[own.kept_now].texture.Get(), 8) == Hash(own.layers.texture.Get(), 8);
      };
      Frame moved = frame;
      moved.camera_moved = true;
      const uint32_t steady = resets(frame);
      const bool kept_before = scaled || !kept_started();
      const uint32_t cut = resets(moved);
      const bool kept_cut = scaled || kept_started();
      const auto layers = Halves(place::state.objects.before_dof.layers.texture.Get());
      std::array<uint32_t, 3> off = {};
      std::array<uint32_t, 3> on = {};
      dlss::before_dof_row = 0.f;
      for (uint32_t& one : off) one = resets(moved);
      const bool behind = !ran_before();
      const auto background = ReadBack(dof.background_size.texture.Get(), 2, &width, &height);
      const auto foreground = ReadBack(dof.foreground_size.texture.Get(), 2, &width, &height);
      double sizes_off = 0.;
      size_t blurred = 0;
      for (size_t index = 0; index < layers.size(); ++index) {
        const size_t texel = ((index / size.width) * WIDTH) + (index % size.width);
        std::array<uint16_t, 2> want = {};
        std::memcpy(&want[0], &background[texel * 2], 2);
        std::memcpy(&want[1], &foreground[texel * 2], 2);
        for (const size_t channel : {0, 1}) sizes_off = std::max(sizes_off, std::abs(double{FromHalf(layers[index][channel])} - FromHalf(want[channel])));
        blurred += (want[0] != 0 || want[1] != 0) ? 1 : 0;
      }
      std::printf("T1 %ux%u: with a tilt shift the layers' sizes are off the game's own by %.6f (bar %.6f), %zu of %zu pixels blurred\n", size.width, size.height, sizes_off, 1. / 1023., blurred, layers.size());
      CHECK("T1", layers.size() == size_t{size.width} * size.height && sizes_off <= 1. / 1023. && blurred * 4 > layers.size());
      dlss::before_dof_row = 1.f;
      for (uint32_t& one : on) one = resets(moved);
      std::printf("P1 %ux%u: the history starts again in a steady frame %u, at a cut %u (want 0 1), the kept layers go on %d and start again at the cut %d (want 1 1); the row off %u %u %u (want 1 0 0), on %u %u %u (want 0 1 0)\n",
                  size.width, size.height, steady, cut, kept_before ? 1 : 0, kept_cut ? 1 : 0, off[0], off[1], off[2], on[0], on[1], on[2]);
      CHECK("P1", steady == 0 && cut == 1 && kept_before && kept_cut && behind && ran_before() && off == (std::array<uint32_t, 3>{1, 0, 0}) && on == (std::array<uint32_t, 3>{0, 1, 0}));

      const std::vector<std::array<uint16_t, 2>> whole_blur(size_t{WIDTH} * HEIGHT, {ToHalf(.7f), ToHalf(1.f)});
      const Made later_blur = Make(WIDTH, HEIGHT, DXGI_FORMAT_R16G16_FLOAT, D3D11_BIND_SHADER_RESOURCE, whole_blur.data(), WIDTH * 4);
      const Made later = Make(WIDTH, HEIGHT, HALF_FORMAT, SCENE_BIND);
      std::array<uint64_t, 2> pictures = {};
      moved.at_resolved = [&] {
        render_scale::Set(1.f, 1.f);  // as behind the tone mapper
        Run({.shader = FOREGROUND_SHADER,
             .inputs = {{0, world.known.srv.Get()}, {1, later_blur.srv.Get()}, {2, later_blur.srv.Get()}},
             .outputs = {{0, later.uav.Get()}},
             .buffers = {{0, dof.kernel}},
             .groups = {WIDTH / 32, (HEIGHT + 31) / 32},
             .dof = true});
      };
      for (const size_t ours : {0, 1}) {
        dlss::before_dof_row = static_cast<float>(ours);
        for (int index = 0; index < 3; ++index) play(chain, moved);
        CHECK("setup", ran_before() == (ours != 0));
        pictures[ours] = Hash(later.texture.Get(), 8);
      }
      std::printf("M1 %ux%u: a later blur in the frame is the one with the row off %d (want 1)\n", size.width, size.height, pictures[0] == pictures[1] ? 1 : 0);
      CHECK("M1", pictures[0] == pictures[1]);
    }
  }

  if (asked("blur")) {
    before_dof(true);
    for (const Size size : DOF_SIZES) {
      for (const float second : {0.f, 1.f}) {
        Chain chain = MakeChain(size.width, size.height, size.width, size.height);
        const Dof dof = MakeDof(chain, BOTH_SIDES, {.2f, second}, true);
        const Made kept = Make(WIDTH, HEIGHT, HALF_FORMAT, SCENE_BIND);
        const Made blurred = Make(WIDTH, HEIGHT, HALF_FORMAT, SCENE_BIND);
        const Frame frame = {.dof = &dof, .places = Places::NONE, .at_blurred = [&] {
                               ComPtr<ID3D11UnorderedAccessView> none;
                               context->CSSetUnorderedAccessViews(0, 1, none.GetAddressOf(), nullptr);
                               context->CopyResource(blurred.texture.Get(), chain.colour.texture.Get());
                               const auto& own = place::state.objects.before_dof;
                               if (own.kept[own.kept_now].texture) context->CopyResource(kept.texture.Get(), own.kept[own.kept_now].texture.Get());
                               context->CSSetUnorderedAccessViews(0, 1, chain.colour.uav.GetAddressOf(), nullptr);
                             }};
        Pick(Upscaler::L);
        Forget();
        ClearHistory(chain);
        for (int index = 0; index < 5; ++index) play(chain, frame);
        CHECK("setup", ran_before());
        // The same three over the display's size.
        std::vector<Texel> stretched(size_t{WIDTH} * HEIGHT);  // each display pixel the offset of the render pixel it lies in
        for (size_t index = 0; index < stretched.size(); ++index) {
          stretched[index] = HazeAt(static_cast<UINT>((static_cast<float>(index % WIDTH) + .5f) * (static_cast<float>(size.width) / WIDTH)),
                                    static_cast<UINT>((static_cast<float>(index / WIDTH) + .5f) * (static_cast<float>(size.height) / HEIGHT)));
        }
        const Made distortion = Make(WIDTH, HEIGHT, HALF_FORMAT, SCENE_BIND, stretched.data(), WIDTH * sizeof(Texel));
        const std::vector<std::array<uint16_t, 2>> sizes(size_t{WIDTH} * HEIGHT, {ToHalf(.7f), ToHalf(second)});
        const Made fog_blur = Make(WIDTH, HEIGHT, DXGI_FORMAT_R16G16_FLOAT, D3D11_BIND_SHADER_RESOURCE, sizes.data(), WIDTH * 4);
        const Made result = Make(WIDTH, HEIGHT, HALF_FORMAT, SCENE_BIND);
        shader_injection.dof_input_share_x = 1.f;
        shader_injection.dof_input_share_y = 1.f;
        render_scale::Set(1.f, 1.f);
        std::vector<float> values((sizeof(ShaderInjectData) + 15) / 16 * 4, 0.f);
        std::memcpy(values.data(), &shader_injection, sizeof(shader_injection));
        const auto injection = Constants(values);
        const auto pass = [&](uint32_t hash, const std::vector<ID3D11ShaderResourceView*>& inputs, const std::vector<ID3D11UnorderedAccessView*>& outputs) {
          namespace blurs = twwarhammer3::depth_of_field;
          const bool blur = hash != SPLIT_SHADER;
          context->ClearState();
          context->CSSetShader(Get(hash, true).compute.Get(), nullptr, 0);
          context->CSSetShaderResources(0, static_cast<UINT>(inputs.size()), inputs.data());
          context->CSSetUnorderedAccessViews(0, static_cast<UINT>(outputs.size()), outputs.data(), nullptr);
          context->CSSetSamplers(0, 1, world.sampler.GetAddressOf());
          context->CSSetConstantBuffers(0, 1, blur ? dof.kernel.GetAddressOf() : chain.camera_updated.GetAddressOf());
          context->CSSetConstantBuffers(1, 1, dof.constants.GetAddressOf());
          context->CSSetConstantBuffers(SHADER_INJECTION_SLOT, 1, injection.GetAddressOf());
          if (blur) {
            blurs::OnDispatch(context.Get(), std::as_bytes(std::span(&shader_injection, 1)), SHADER_INJECTION_SLOT, {1.f, 1.f}, kept.srv.Get());
            CHECK("setup", blurs::Replaces(nullptr));
          }
          if (hash == BACKGROUND_SHADER) context->CSSetShader(place::state.objects.before_dof.background_shader.Get(), nullptr, 0);
          context->Dispatch(WIDTH / 32, (HEIGHT + 31) / 32, 1);
          if (blur) blurs::OnDispatched(context.Get());
          context->ClearState();
        };
        pass(SPLIT_SHADER, {chain.scene_depth.srv.Get(), distortion.srv.Get(), world.white.srv.Get(), world.known.srv.Get(), kept.srv.Get()},
             {dof.focus.Get(), dof.foreground_size.uav.Get(), dof.background_size.uav.Get(), dof.sharp.uav.Get(), dof.layer.uav.Get()});
        pass(BACKGROUND_SHADER, {dof.layer.srv.Get(), dof.background_size.srv.Get(), fog_blur.srv.Get()}, {dof.sharp.uav.Get()});
        pass(FOREGROUND_SHADER, {dof.sharp.srv.Get(), dof.foreground_size.srv.Get(), fog_blur.srv.Get()}, {result.uav.Get()});
        shader_injection.dof_input_share_x = 0.f;
        shader_injection.dof_input_share_y = 0.f;
        render_scale::Set(0.f, 0.f);
        const auto want = Halves(result.texture.Get());
        const Difference off = Compare(Halves(blurred.texture.Get()), want);
        const Difference blur = Compare(want, world.known_texels);
        std::printf("H8 %ux%u, the second blur %s: worst %.6f (bar %.6f), %zu values past it between (%zu, %zu) and (%zu, %zu); the blur changes %zu values (want many)\n", size.width, size.height,
                    second != 0.f ? "in its place" : "beside it", off.worst, 1. / 1023., off.past, off.box[0], off.box[1], off.box[2], off.box[3], blur.past);
        CHECK("H8", off.worst <= 1. / 1023. && blur.past > 1000000);
      }
    }
  }

  if (asked("flags")) {
    for (const Size size : DOF_SIZES) {
      const bool scaled = size.width != WIDTH;
      Chain chain = MakeChain(size.width, size.height, size.width, size.height);
      const Dof dof = MakeDof(chain, BOTH_SIDES, {.2f, 0.f});
      struct Taken {
        uint64_t flags, depth;
        std::vector<uint16_t> alpha;
      };
      const auto wanted_scene = Halves(dof.scene.texture.Get());
      std::array<std::vector<Taken>, 2> taken;
      size_t scene_wrong = 0;
      size_t beside_wrong = 0;
      double colour_off = 0.;
      for (const bool ours : {false, true}) {
        before_dof(ours);
        std::vector<Texel> blurred;
        const Frame frame = {.known_guides = false, .markers = false, .dof = &dof, .at_blurred = [&] {
                               if (ours) blurred = Halves(chain.colour.texture.Get());
                             }, .at_resolved = [&] {
                               const auto output = Halves(chain.output.texture.Get());
                               Taken one = {.flags = Hash(chain.flags.texture.Get(), 4), .depth = Hash(chain.resolved.texture.Get(), 4)};
                               for (UINT y = 0; y < size.height; ++y) {
                                 for (UINT x = 0; x < size.width; ++x) one.alpha.push_back(output[(size_t{y} * WIDTH) + x][3]);
                               }
                               taken[ours ? 1 : 0].push_back(std::move(one));
                               if (!ours || place::state.dof_frame != place::state.frame) return;
                               colour_off = std::max(colour_off, Compare(output, blurred).worst);
                               if (!scaled) return;
                               const auto scene = Halves(chain.colour.texture.Get());
                               for (size_t index = 0; index < scene.size(); ++index) {
                                 const bool corner = index % WIDTH < size.width && index / WIDTH < size.height;
                                 if (corner) {
                                   scene_wrong += (scene[index] != wanted_scene[index]) ? 1 : 0;
                                 } else {
                                   beside_wrong += (scene[index] != Texel{}) ? 1 : 0;
                                 }
                               }
                             }};
        Pick(ours ? Upscaler::L : Upscaler::NONE);
        Forget();
        ClearHistory(chain);
        frame_number = 5000;
        for (int index = 0; index < 8; ++index) play(chain, frame);
        CHECK("setup", ran_before() == ours);
      }
      size_t flags = 0;
      size_t depth = 0;
      size_t alpha = 0;
      size_t masked = 0;
      for (size_t index = 0; index < taken[0].size(); ++index) {
        flags += (taken[0][index].flags != taken[1][index].flags) ? 1 : 0;
        depth += (taken[0][index].depth != taken[1][index].depth) ? 1 : 0;
        for (size_t texel = 0; texel < taken[0][index].alpha.size(); ++texel) {
          alpha += (taken[0][index].alpha[texel] != taken[1][index].alpha[texel]) ? 1 : 0;
          masked += (taken[0][index].alpha[texel] > 0x8000u) ? 1 : 0;
        }
      }
      std::printf("H9 %ux%u: of 8 frames %zu have other flags, %zu another depth; %zu alphas differ (want 0 0 0; %zu are below 0); the output's colour is off the blurred picture by %.6f\n", size.width, size.height, flags, depth, alpha,
                  masked, colour_off);
      CHECK("H9", flags == 0 && depth == 0 && alpha == 0 && colour_off <= 1. / 1023.);
      if (!scaled) continue;
      std::printf("H12 %ux%u: %zu texels of the scene's target are not the picture before the depth of field, %zu beside it are not 0 (want 0 0)\n", size.width, size.height, scene_wrong, beside_wrong);
      CHECK("H12", scene_wrong == 0 && beside_wrong == 0);
    }
  }

  if (asked("end")) {
    for (const size_t which : {0, 1}) {
      const Size size = SIZES[which];
      Chain chain = MakeChain(size.width, size.height, size.width, size.height);
      const Dof dof = MakeDof(chain, NOTHING, {0.f, 0.f});
      constexpr size_t GOOD = 8;
      constexpr size_t STOPPED = 9;
      // The game's TAA reads up to 8 pixels past the render size. What lies there is no picture: the last blur's groups leave the edge
      // pixel there, the picture kept for the TAA ends at the size. 0 for both.
      const auto clear_beside = [&] {
        if (place::state.dof_frame == place::state.frame) return;
        constexpr std::array<float, 4> BLACK = {};
        const std::array<LONG, 2> render = {static_cast<LONG>(size.width), static_cast<LONG>(size.height)};
        const std::array<D3D11_RECT, 2> beside = {{{.left = render[0], .top = 0, .right = WIDTH, .bottom = HEIGHT}, {.left = 0, .top = render[1], .right = render[0], .bottom = HEIGHT}}};
        context->ClearView(chain.colour.uav.Get(), BLACK.data(), beside.data(), static_cast<UINT>(beside.size()));
      };
      const auto sequence = [&](bool ours) {
        before_dof(ours);
        Pick(ours ? Upscaler::L : Upscaler::NONE);
        Forget();
        ClearHistory(chain);
        frame_number = 1000;
        std::vector<uint64_t> pictures;
        for (size_t index = 0; index < GOOD + STOPPED; ++index) {
          if (index == GOOD) {
            CHECK("setup", ran_before() == ours);
            answer.store(0);
          }
          play(chain, {.known_guides = false, .bloom = 0.f, .dof = &dof, .at_blurred = clear_beside});
          pictures.push_back(Hash(chain.screen.texture.Get(), 8));
        }
        answer.store(1);
        return pictures;
      };
      const auto game = sequence(false);
      const auto ours = sequence(true);
      size_t same = 0;
      for (size_t index = GOOD; index < ours.size(); ++index) same += (ours[index] == game[index]) ? 1 : 0;
      std::printf("H5 in front of the depth of field, %ux%u: the first frame is the game's %d (want 1), one with the upscaler not %d (want 1), %zu of %zu after its end are\n", size.width, size.height, ours[0] == game[0] ? 1 : 0,
                  ours[GOOD - 1] != game[GOOD - 1] ? 1 : 0, same, STOPPED);
      CHECK("H5", ours[0] == game[0] && ours[GOOD - 1] != game[GOOD - 1] && same == STOPPED);
    }
  }

  if (asked("edge")) {
    // The shape, in display pixels: a helmet, a leaning spear of 2.2 pixels, a post with a bar.
    constexpr int WIDE = 320;
    constexpr int HIGH = 192;
    constexpr int MARGIN = 16;
    constexpr float SHAPE = .08f;
    constexpr double RADIUS = 11.25;
    const auto inside = [](double x, double y) {
      x -= MARGIN;
      y -= MARGIN;
      if (y >= 170.) return false;
      const double across = (x - 90.) / 46.3;
      const double down = (y - 100.) / 71.7;
      return (across * across) + (down * down) < 1. || (std::abs(x - 170.3 - (.31 * (y - 80.))) < 1.1 && y > 18.) || (std::abs(x - 215.6) < 4.2 && y > 40.)
             || (std::abs(y - 52.4) < .9 && x > 200. && x < 250.);
    };
    constexpr size_t COUNT = size_t{WIDE} * HIGH;
    std::vector<double> coverage(COUNT);
    std::vector<double> far_field(COUNT);
    uint32_t noise = 3;
    std::vector<Texel> texels(size_t{WIDTH} * HEIGHT, Texel{ToHalf(1.f), ToHalf(1.f), ToHalf(1.f), ToHalf(1.f)});
    for (int y = 0; y < HIGH; ++y) {
      for (int x = 0; x < WIDE; ++x) {
        const size_t index = (size_t{static_cast<size_t>(y)} * WIDE) + x;
        for (int part = 0; part < 64; ++part) coverage[index] += inside(x + (((part % 8) + .5) / 8.), y + (((part / 8) + .5) / 8.)) ? 1. / 64. : 0.;
        noise = (noise * 1664525u) + 1013904223u;
        far_field[index] = .9 + (std::sin((x - MARGIN) * .7) * std::cos((y - MARGIN) * .9) > .6 ? .8 : 0.) + (.3 * (noise >> 8u) / 16777216.);
        const uint16_t value = ToHalf(static_cast<float>((coverage[index] * SHAPE) + ((1. - coverage[index]) * far_field[index])));
        texels[(static_cast<size_t>(y) * WIDTH) + x] = {value, value, value, ToHalf(1.f)};
      }
    }
    const Made still = Make(WIDTH, HEIGHT, HALF_FORMAT, D3D11_BIND_SHADER_RESOURCE, texels.data(), WIDTH * sizeof(Texel));
    // The right picture: the far field alone blurred over the disc, the shape in front of it by its coverage.
    std::vector<double> blurred_field(COUNT, 1.);
    std::vector<double> right(COUNT);
    const double radius = std::sqrt((RADIUS * RADIUS) + (1. / 3.));
    std::array<std::array<double, 25>, 25> weights = {};
    for (int part = 0; part < 25 * 25 * 64; ++part) {
      const int column = part % 200;
      const int row = part / 200;
      const double dx = ((column + .5) / 8.) - 12.5;
      const double dy = ((row + .5) / 8.) - 12.5;
      weights[row / 8][column / 8] += ((dx * dx) + (dy * dy) < radius * radius) ? 1. : 0.;
    }
    std::vector<uint8_t> band(COUNT);
    for (int y = 0; y < HIGH; ++y) {
      for (int x = 0; x < WIDE; ++x) {
        const size_t index = (static_cast<size_t>(y) * WIDE) + x;
        double sum = 0.;
        double weight = 0.;
        for (int row = -12; row <= 12; ++row) {
          for (int column = -12; column <= 12; ++column) {
            if (y + row < 0 || y + row >= HIGH || x + column < 0 || x + column >= WIDE) continue;
            const size_t other = (static_cast<size_t>(y + row) * WIDE) + (x + column);
            const double part = weights[row + 12][column + 12] * (1. - coverage[other]);
            sum += part * far_field[other];
            weight += part;
          }
        }
        if (weight > 0.) blurred_field[index] = sum / weight;
        right[index] = (coverage[index] * SHAPE) + ((1. - coverage[index]) * blurred_field[index]);
        band[index] = (coverage[index] > 0. && coverage[index] < 1.) ? 1 : 0;
      }
    }
    for (int turn = 0; turn < 2; ++turn) {
      const auto last = band;
      for (int y = 1; y < HIGH - 1; ++y) {
        for (int x = 1; x < WIDE - 1; ++x) {
          const size_t index = (static_cast<size_t>(y) * WIDE) + x;
          band[index] = last[index] | last[index - 1] | last[index + 1] | last[index - WIDE] | last[index + WIDE];
        }
      }
    }
    D3D11_TEXTURE2D_DESC staging_desc = {.Width = WIDE, .Height = HIGH, .MipLevels = 1, .ArraySize = 1, .Format = HALF_FORMAT, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Texture2D> staging;
    REQUIRE(SUCCEEDED(device->CreateTexture2D(&staging_desc, nullptr, staging.GetAddressOf())));
    constexpr std::array<double, 3> OFF_BARS = {.056, .068, .094};
    constexpr std::array<double, 3> SPEAR_BARS = {.78, .74, .68};
    for (size_t which = 0; which < DOF_SIZES.size(); ++which) {
      const Size size = DOF_SIZES[which];
      const std::array<double, 2> share = {static_cast<double>(size.width) / WIDTH, static_cast<double>(size.height) / HEIGHT};
      Chain chain = MakeChain(size.width, size.height, size.width, size.height, {.object_only = true});
      // The camera's 16 places: whether a render pixel sees the shape.
      std::vector<Depth> depths;
      std::array<std::vector<uint8_t>, 16> seen;
      const UINT render_wide = static_cast<UINT>(std::ceil(WIDE * share[0]));
      const UINT render_high = static_cast<UINT>(std::ceil(HIGH * share[1]));
      for (uint32_t number = 0; number < 16; ++number) {
        const auto jitter = HaltonPlace(number);
        std::vector<uint32_t> depth(size_t{WIDTH} * HEIGHT, static_cast<uint32_t>(.9 * 16777215.));
        for (UINT y = 0; y < render_high; ++y) {
          for (UINT x = 0; x < render_wide; ++x) {
            const bool shape = inside((x + .5 + jitter[0]) / share[0], (y + .5 + jitter[1]) / share[1]);
            seen[number].push_back(shape ? 1 : 0);
            if (shape) depth[(size_t{y} * WIDTH) + x] = static_cast<uint32_t>(.3 * 16777215.);
          }
        }
        depths.push_back(MakeDepth(depth));
      }
      struct Case {
        const char* bar;
        const char* name;
        Focus focus;
        float fog;
      };
      for (const Case& one : std::to_array<Case>({{"E1", "the depth of field", {-2.f, -1.f, .5f, .55f}, 0.f}, {"E1f", "the fog's blur alone", NOTHING, .3f}, {"E1f", "both", {-2.f, -1.f, .5f, .55f}, .3f}})) {
        before_dof(true);
        context->CopyResource(bridge.output.texture.Get(), still.texture.Get());
        Dof dof = MakeDof(chain, one.focus, {one.fog, 0.f});
        dof.depths.clear();
        for (const Depth& depth : depths) dof.depths.push_back(depth.texture);
        std::vector<double> sum(COUNT);
        std::vector<double> squares(COUNT);
        int index = 0;
        constexpr int FRAMES = 96;
        constexpr int LAST = 32;
        const Frame frame = {.markers = false, .bloom = 0.f, .dof = &dof, .places = Places::HALTON, .at_blurred = [&] {
                               if (index < FRAMES - LAST) return;
                               const D3D11_BOX box = {.right = WIDE, .bottom = HIGH, .back = 1};
                               context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, chain.colour.texture.Get(), 0, &box);
                               D3D11_MAPPED_SUBRESOURCE mapped = {};
                               REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
                               for (size_t texel = 0; texel < COUNT; ++texel) {
                                 uint16_t half = 0;
                                 std::memcpy(&half, static_cast<const std::byte*>(mapped.pData) + ((texel / WIDE) * mapped.RowPitch) + ((texel % WIDE) * sizeof(Texel)), 2);
                                 const double value = FromHalf(half);
                                 sum[texel] += value / LAST;
                                 squares[texel] += value * value / LAST;
                               }
                               context->Unmap(staging.Get(), 0);
                             }};
        Pick(Upscaler::L);
        Forget();
        ClearHistory(chain);
        frame_number = 6400;
        for (; index < FRAMES; ++index) {
          std::vector<std::array<uint16_t, 2>> fog;
          for (const uint8_t shape : seen[frame_number % 16]) fog.push_back({ToHalf(shape != 0 ? 0.f : one.fog), 0});
          Upload(dof.fog_blur, {.right = render_wide, .bottom = render_high, .back = 1}, fog.data(), 4);
          play(chain, frame);
        }
        CHECK("setup", ran_before());
        double flicker = 0.;
        double off = 0.;
        double contrast = 0.;
        size_t band_count = 0;
        size_t spear_count = 0;
        for (int y = MARGIN; y < MARGIN + 160; ++y) {
          for (int x = MARGIN; x < MARGIN + 288; ++x) {
            const size_t texel = (static_cast<size_t>(y) * WIDE) + x;
            if (band[texel] != 0) {
              flicker += std::sqrt(std::max(0., squares[texel] - (sum[texel] * sum[texel])));
              off += std::abs(sum[texel] - right[texel]);
              ++band_count;
            }
            const double across = x - MARGIN + .5;
            const double down = y - MARGIN + .5;
            if (std::abs(across - 170.3 - (.31 * (down - 80.))) < 1.1 && y - MARGIN > 20 && y - MARGIN < 150) {
              contrast += (blurred_field[texel] - sum[texel]) / (blurred_field[texel] - SHAPE);
              ++spear_count;
            }
          }
        }
        flicker /= static_cast<double>(band_count);
        off /= static_cast<double>(band_count);
        contrast /= static_cast<double>(spear_count);
        std::printf("%s %ux%u, %s: the edge's %zu pixels differ by %.4f from frame to frame (bar .02)\n", one.bar, size.width, size.height, one.name, band_count, flicker);
        CHECK(one.bar, flicker <= .02);
        if (one.fog != 0.f) continue;
        std::printf("E1b %ux%u: off the right picture by %.4f (bar %.3f), the spear keeps %.2f of its contrast (bar %.2f)\n", size.width, size.height, off, OFF_BARS[which], contrast, SPEAR_BARS[which]);
        CHECK("E1b", off <= OFF_BARS[which] && contrast >= SPEAR_BARS[which]);
        SavePicture(Halves(chain.output.texture.Get()), std::format("edge_{}", size.width));
      }
    }
  }

  if (asked("donut")) {
    const char* folder = std::getenv("RENODX_TW_TEST_DONUT");
    REQUIRE(folder != nullptr);
    const auto text = [&](const char* file) {
      const auto bytes = ReadFile(std::filesystem::path(folder) / file);
      REQUIRE(!bytes.empty());
      std::string result(bytes.begin(), bytes.end());
      std::erase(result, '\r');
      return result;
    };
    std::string source = text("shaders/passes/taa_cs.hlsl");
    const auto replace = [&](std::string_view from, std::string_view to) {
      const size_t at = source.find(from);
      REQUIRE(at != std::string::npos && source.find(from, at + 1) == std::string::npos);
      source.replace(at, from.size(), to);
    };
    replace("#include <donut/shaders/taa_cb.h>", text("include/donut/shaders/taa_cb.h"));
    replace("#include <donut/shaders/binding_helpers.hlsli>", "#define VK_IMAGE_FORMAT(format)");
    // Without its curve (the layers are no light), whole pixels by floor, the layer's channels: what ours changes, and nothing else.
    replace("image = pow(N, pq_m2);", "image = max(image, 0.0);");
    replace("int2(OutputToInput(i_groupIdx * int2(GROUP_X, GROUP_Y)) - 1)", "int2(floor(OutputToInput(i_groupIdx * int2(GROUP_X, GROUP_Y)) - 1))");
    replace("t_UnfilteredRT[globalID].rgb", "t_UnfilteredRT[globalID].LAYERS");
    std::array<ComPtr<ID3D11ComputeShader>, 2> filters;
    for (size_t which = 0; which < 2; ++which) {
      const auto code = Compile(std::format("#define USE_CATMULL_ROM_FILTER 1\n#define LAYERS {}\n{}", which == 0 ? "rgb" : "aaa", source).c_str(), "cs_5_0");
      REQUIRE(SUCCEEDED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, filters[which].GetAddressOf())));
    }
    ComPtr<ID3D11SamplerState> border;
    const D3D11_SAMPLER_DESC border_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_BORDER, .AddressV = D3D11_TEXTURE_ADDRESS_BORDER, .AddressW = D3D11_TEXTURE_ADDRESS_BORDER, .MaxLOD = D3D11_FLOAT32_MAX};
    REQUIRE(SUCCEEDED(device->CreateSamplerState(&border_desc, border.GetAddressOf())));
    for (const auto& [size, trails] : std::to_array<std::pair<Size, bool>>({{DOF_SIZES[0], false}, {DOF_SIZES[1], true}, {DOF_SIZES[2], false}})) {
      before_dof(true);
      dlss::particle_smear_row = trails ? 1.f : 0.f;
      Chain chain = MakeChain(size.width, size.height, size.width, size.height);
      const Dof dof = MakeDof(chain, BOTH_SIDES, {0.f, 0.f});
      const size_t render_count = size_t{size.width} * size.height;
      std::vector<std::array<uint16_t, 2>> fog(render_count);
      for (size_t index = 0; index < render_count; ++index) fog[index] = {ToHalf(.25f + (.25f * std::sin(static_cast<float>(index % size.width) * .31f))), 0};
      Upload(dof.fog_blur, {.right = size.width, .bottom = size.height, .back = 1}, fog.data(), 4);
      // The game's velocity in Donut's units, in a texture that ends with the render size.
      std::vector<std::array<float, 2>> motion(render_count);
      UINT width = 0;
      UINT height = 0;
      const auto velocity = ReadBack(chain.velocity.texture.Get(), 4, &width, &height);
      const auto depth = ReadBack(chain.scene_depth.texture.Get(), 4, &width, &height);
      std::vector<std::array<float, 4>> want_layers(render_count);
      for (size_t index = 0; index < render_count; ++index) {
        const size_t texel = ((index / size.width) * WIDTH) + (index % size.width);
        std::array<uint16_t, 2> halves = {};
        std::memcpy(halves.data(), &velocity[texel * 4], 4);
        motion[index] = {FromHalf(halves[0]) * -.5f * static_cast<float>(size.width), FromHalf(halves[1]) * .5f * static_cast<float>(size.height)};
        uint32_t raw = 0;
        std::memcpy(&raw, &depth[texel * 4], 4);
        const float place_depth = static_cast<float>(raw & 0xFFFFFFu) / 16777215.f;
        const auto smooth = [](float t) {
          t = std::clamp(t, 0.f, 1.f);
          return t * t * (3.f - (2.f * t));
        };
        const float blur = std::max(1.f - smooth((place_depth - BOTH_SIDES.near_max) / (BOTH_SIDES.near_depth - BOTH_SIDES.near_max)), smooth((place_depth - BOTH_SIDES.far_depth) / (BOTH_SIDES.far_max - BOTH_SIDES.far_depth)));
        const bool front = place_depth < BOTH_SIDES.near_depth;
        const bool back = !front && !(place_depth < BOTH_SIDES.far_depth);
        want_layers[index] = {back ? blur : 0.f, front ? blur : 0.f, back ? 1.f : 0.f, FromHalf(fog[index][0])};
      }
      const Made motion_texture = Make(size.width, size.height, DXGI_FORMAT_R32G32_FLOAT, D3D11_BIND_SHADER_RESOURCE, motion.data(), size.width * 8);
      std::array<std::array<Made, 2>, 2> feedback;
      const Made unused = Make(WIDTH, HEIGHT, HALF_FORMAT, SCENE_BIND);
      for (auto& pair : feedback) {
        for (Made& made : pair) made = Make(WIDTH, HEIGHT, HALF_FORMAT, SCENE_BIND);
      }
      size_t filtered = 0;
      const auto donut = [&] {
        if (place::state.dof_frame != place::state.frame) return;
        const auto jitter = HaltonPlace(frame_number);
        const float w = static_cast<float>(size.width);
        const float h = static_cast<float>(size.height);
        constexpr float W = WIDTH;
        constexpr float H = HEIGHT;
        std::vector<float> constants(16, 0.f);
        constants.insert(constants.end(), {0.f, 0.f, w, h, 0.f, 0.f, W, H, static_cast<float>(-jitter[0]), static_cast<float>(-jitter[1]), 1.f / W, 1.f / H, w / W, h / H, W / w, H / h,
                                           1.f, filtered == 0 ? 1.f : .1f, 1.f, 1.f, 0.f, 0.f, 0.f, 0.f});
        const auto buffer = Constants(constants);
        for (size_t which = 0; which < 2; ++which) {
          context->ClearState();
          const std::array<ID3D11ShaderResourceView*, 3> inputs = {place::state.objects.before_dof.layers.srv.Get(), motion_texture.srv.Get(), feedback[which][filtered % 2].srv.Get()};
          const std::array<ID3D11UnorderedAccessView*, 2> outputs = {unused.uav.Get(), feedback[which][(filtered + 1) % 2].uav.Get()};
          context->CSSetShader(filters[which].Get(), nullptr, 0);
          context->CSSetShaderResources(0, 3, inputs.data());
          context->CSSetSamplers(0, 1, border.GetAddressOf());
          context->CSSetConstantBuffers(0, 1, buffer.GetAddressOf());
          context->CSSetUnorderedAccessViews(0, 2, outputs.data(), nullptr);
          context->Dispatch((WIDTH + 15) / 16, (HEIGHT + 15) / 16, 1);
        }
        context->ClearState();
        ++filtered;
      };
      Pick(Upscaler::L);
      Forget();
      ClearHistory(chain);
      frame_number = 7000;
      std::vector<Texel> kept;
      std::vector<Texel> layers;
      for (int index = 0; index < 12 && filtered < 8; ++index) {
        // Behind the frame's TAA: this pass leaves no state of its own.
        play(chain, {.markers = false, .dof = &dof, .places = Places::HALTON, .at_resolved = [&] {
                       donut();
                       if (filtered != 8) return;
                       const auto& own = place::state.objects.before_dof;
                       kept = Halves(own.kept[own.kept_now].texture.Get());
                       layers = Halves(own.layers.texture.Get());
                     }});
      }
      REQUIRE(!kept.empty());
      double layers_off = 0.;
      for (size_t index = 0; index < render_count; ++index) {
        for (size_t channel = 0; channel < 4; ++channel) layers_off = std::max(layers_off, std::abs(double{FromHalf(layers[index][channel])} - want_layers[index][channel]));
      }
      const auto sizes = Halves(feedback[0][0].texture.Get());
      const auto fogs = Halves(feedback[1][0].texture.Get());
      std::array<double, 4> worst = {};
      size_t past = 0;
      for (size_t index = 0; index < kept.size(); ++index) {
        for (size_t channel = 0; channel < 4; ++channel) {
          const double off = std::abs(double{FromHalf(kept[index][channel])} - FromHalf(channel == 3 ? fogs[index][0] : sizes[index][channel]));
          worst[channel] = std::max(worst[channel], off);
          past += off > 1. / 1023. ? 1 : 0;
        }
      }
      std::printf("E2 %ux%u, particle trails %d: the layers are off the game's formula by %.6f, after %zu frames the kept ones off Donut's by %.6f %.6f %.6f %.6f, %zu values past %.6f (want 0)\n", size.width, size.height, trails ? 1 : 0, layers_off,
                  filtered, worst[0], worst[1], worst[2], worst[3], past, 1. / 1023.);
      CHECK("E2", layers_off <= 1. / 1023. && past == 0);
      dlss::particle_smear_row = 0.f;
    }
  }

#ifdef RENODX_TW_TEST_SHEET
  if (asked("sheet")) {
    // The far field: a picture of 3840 x 2160 linear RGBA floats, two texels a display pixel, with sparks set into it.
    constexpr UINT PICTURE_WIDTH = 3840;
    constexpr UINT PICTURE_HEIGHT = 2160;
    const char* picture_file = std::getenv("RENODX_TW_TEST_SHEET");
    REQUIRE(picture_file != nullptr);
    std::vector<std::array<float, 4>> picture(size_t{PICTURE_WIDTH} * PICTURE_HEIGHT);
    {
      std::ifstream file(picture_file, std::ios::binary);
      file.read(reinterpret_cast<char*>(picture.data()), static_cast<std::streamsize>(picture.size() * sizeof(picture[0])));
      REQUIRE(file.good());
    }
    using Rgb = std::array<double, 3>;
    // Places are display pixels from the sheet's corner; the window around it is drawn at the render size.
    constexpr int SHEET_WIDE = 600;
    constexpr int SHEET_HIGH = 340;
    constexpr int WINDOW_WIDE = 832;
    constexpr int WINDOW_HIGH = 552;
    constexpr std::array<int, 2> CORNER = {116, 106};   // the sheet's in the window, standing still
    constexpr std::array<int, 2> PANNED = {83, -35};    // the slow pan's way ...
    constexpr int STILL = 64;
    constexpr int MOVING = 64;                          // ... over these frames: 1.3 and .55 pixels each
    constexpr std::array<double, 2> PICTURE_CORNER = {1500., 420.};  // the texel at the sheet's corner
    uint32_t noise = 11;
    const auto random = [&noise] {
      noise = (noise * 1664525u) + 1013904223u;
      return (noise >> 8u) / 16777216.;
    };
    for (int spark = 0; spark < 60; ++spark) {
      const std::array<double, 2> at = {PICTURE_CORNER[0] - 240. + (random() * 1680.), PICTURE_CORNER[1] - 220. + (random() * 1120.)};
      const double radius = 2.5 + (random() * 2.5);
      for (int y = static_cast<int>(at[1] - 6.); y <= static_cast<int>(at[1] + 6.); ++y) {
        for (int x = static_cast<int>(at[0] - 6.); x <= static_cast<int>(at[0] + 6.); ++x) {
          if (std::hypot(x + .5 - at[0], y + .5 - at[1]) < radius) picture[(static_cast<size_t>(y) * PICTURE_WIDTH) + static_cast<size_t>(x)] = {24.f, 11.f, 2.5f, 1.f};
        }
      }
    }
    const auto far_at = [&](double x, double y) {
      const double u = std::clamp(PICTURE_CORNER[0] + (x * 2.) - .5, 0., PICTURE_WIDTH - 2.);
      const double v = std::clamp(PICTURE_CORNER[1] + (y * 2.) - .5, 0., PICTURE_HEIGHT - 2.);
      const size_t texel = (static_cast<size_t>(v) * PICTURE_WIDTH) + static_cast<size_t>(u);
      const double across = u - std::floor(u);
      const double down = v - std::floor(v);
      Rgb colour = {};
      for (size_t channel = 0; channel < 3; ++channel) {
        colour[channel] = (((picture[texel][channel] * (1. - across)) + (picture[texel + 1][channel] * across)) * (1. - down))
                          + (((picture[texel + PICTURE_WIDTH][channel] * (1. - across)) + (picture[texel + PICTURE_WIDTH + 1][channel] * across)) * down);
      }
      return colour;
    };
    // What stands in focus: a helmet over shoulders, spears of 1, 2, 3 and 4 pixels, a post with a thin bar. False: none here.
    const auto near_at = [](double x, double y, Rgb* colour) {
      const double across = (x - 110.) / 62.;
      const double down = (y - 200.) / 82.;
      if ((across * across) + (down * down) < 1.) {
        const double light = .35 + (.65 * std::clamp(.6 - (.7 * across) - (.6 * down), 0., 1.));
        const bool slit = std::abs(y - 205.) < 5. && std::abs(x - 122.) < 34.;
        *colour = slit ? Rgb{.01, .01, .01} : Rgb{.34 * light, .3 * light, .24 * light};
        return true;
      }
      if (std::hypot((x - 110.) / 150., (y - 370.) / 105.) < 1.) {
        *colour = (static_cast<int>(std::floor(y / 9.)) % 2 == 0) ? Rgb{.2, .035, .03} : Rgb{.1, .02, .02};
        return true;
      }
      for (int spear = 0; spear < 4; ++spear) {
        const double off = std::abs(x - (300. + (60. * spear)) - (.16 * (170. - y)));
        if (y > 24. && y < 52. && off < (y < 40. ? (y - 24.) : (52. - y) * 1.33) * .35) {
          *colour = {.5, .5, .52};
          return true;
        }
        if (y >= 48. && off < .5 * (spear + 1)) {
          *colour = {.15, .08, .04};
          return true;
        }
      }
      if ((std::abs(x - 556.) < 4.2 && y > 60.) || (std::abs(y - 92.4) < .8 && x > 528. && x < 590.)) {
        *colour = {.06, .05, .05};
        return true;
      }
      return false;
    };

    // The right picture, blurred over the display's pixels: the far field alone over the disc, what stands in focus before it by its coverage.
    constexpr int REACH = 12;
    constexpr int BORDER = 2 * REACH;
    constexpr int RIGHT_WIDE = SHEET_WIDE + (2 * BORDER);
    constexpr int RIGHT_HIGH = SHEET_HIGH + (2 * BORDER);
    constexpr size_t RIGHT_COUNT = size_t{RIGHT_WIDE} * RIGHT_HIGH;
    std::vector<double> coverage(RIGHT_COUNT);
    std::vector<Rgb> in_focus(RIGHT_COUNT);
    std::vector<Rgb> far_field(RIGHT_COUNT);
    for (size_t index = 0; index < RIGHT_COUNT; ++index) {
      const double x = static_cast<double>(index % RIGHT_WIDE) - BORDER;
      const double y = static_cast<double>(index / RIGHT_WIDE) - BORDER;
      for (int part = 0; part < 64; ++part) {
        const std::array<double, 2> at = {x + (((part % 8) + .5) / 8.), y + (((part / 8) + .5) / 8.)};
        Rgb shade = {};
        const Rgb behind = far_at(at[0], at[1]);
        if (near_at(at[0], at[1], &shade)) coverage[index] += 1. / 64.;
        for (size_t channel = 0; channel < 3; ++channel) {
          in_focus[index][channel] += shade[channel] / 64.;
          far_field[index][channel] += behind[channel] / 64.;
        }
      }
    }
    constexpr double RADIUS_SQUARED = (11.25 * 11.25) + (1. / 3.);
    std::array<std::array<double, (2 * REACH) + 1>, (2 * REACH) + 1> weights = {};
    for (int part = 0; part < 200 * 200; ++part) {
      const double dx = (((part % 200) + .5) / 8.) - 12.5;
      const double dy = (((part / 200) + .5) / 8.) - 12.5;
      weights[(part / 200) / 8][(part % 200) / 8] += ((dx * dx) + (dy * dy) < RADIUS_SQUARED) ? 1. : 0.;
    }
    std::vector<Texel> right(RIGHT_COUNT);
    for (int y = 0; y < RIGHT_HIGH; ++y) {
      for (int x = 0; x < RIGHT_WIDE; ++x) {
        const size_t index = (static_cast<size_t>(y) * RIGHT_WIDE) + x;
        Rgb sum = {};
        double weight = 0.;
        for (int row = std::max(-REACH, -y); row <= std::min(REACH, RIGHT_HIGH - 1 - y); ++row) {
          for (int column = std::max(-REACH, -x); column <= std::min(REACH, RIGHT_WIDE - 1 - x); ++column) {
            const size_t other = (static_cast<size_t>(y + row) * RIGHT_WIDE) + (x + column);
            const double part = weights[row + REACH][column + REACH] * (1. - coverage[other]);
            weight += part;
            for (size_t channel = 0; channel < 3; ++channel) sum[channel] += part * far_field[other][channel];
          }
        }
        for (size_t channel = 0; channel < 3; ++channel) {
          right[index][channel] = ToHalf(static_cast<float>(in_focus[index][channel] + (weight > 0. ? (1. - coverage[index]) * sum[channel] / weight : 0.)));
        }
        right[index][3] = ToHalf(1.f);
      }
    }

    const D3D11_TEXTURE2D_DESC staging_desc = {.Width = SHEET_WIDE, .Height = SHEET_HIGH, .MipLevels = 1, .ArraySize = 1, .Format = HALF_FORMAT, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    ComPtr<ID3D11Texture2D> staging;
    REQUIRE(SUCCEEDED(device->CreateTexture2D(&staging_desc, nullptr, staging.GetAddressOf())));
    // The finished frame's sheet (behind the tone mapper and the sharpening), as the screen's 0 to 1.
    const auto shown = [&](const Chain& chain, const std::array<int, 2>& moved) {
      const std::array<UINT, 2> at = {static_cast<UINT>(CORNER[0] + moved[0]), static_cast<UINT>(CORNER[1] + moved[1])};
      const D3D11_BOX box = {.left = at[0], .top = at[1], .right = at[0] + SHEET_WIDE, .bottom = at[1] + SHEET_HIGH, .back = 1};
      context->CopySubresourceRegion(staging.Get(), 0, 0, 0, 0, chain.screen.texture.Get(), 0, &box);
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
      std::vector<std::array<float, 3>> result(size_t{SHEET_WIDE} * SHEET_HIGH);
      for (size_t index = 0; index < result.size(); ++index) {
        Texel texel = {};
        std::memcpy(&texel, static_cast<const std::byte*>(mapped.pData) + ((index / SHEET_WIDE) * mapped.RowPitch) + ((index % SHEET_WIDE) * sizeof(Texel)), sizeof(texel));
        for (size_t channel = 0; channel < 3; ++channel) result[index][channel] = std::clamp(FromHalf(texel[channel]), 0.f, 1.f);
      }
      context->Unmap(staging.Get(), 0);
      return result;
    };
    using Sheet = std::vector<std::array<float, 3>>;
    const auto save = [&](const Sheet& sheet, const std::string& name) {
      std::vector<uint8_t> bytes;
      for (const auto& pixel : sheet) {
        for (const float value : pixel) bytes.push_back(static_cast<uint8_t>((value * 255.f) + .5f));
      }
      std::ofstream(picture_folder / (name + ".rgb"), std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    };
    // In 1 / 255 of the screen's scale: over the sheet, and over the pixels the edge of a thing in focus crosses.
    const auto off = [&](const Sheet& a, const Sheet& b) {
      std::array<double, 2> sum = {};
      std::array<size_t, 2> count = {};
      for (size_t index = 0; index < a.size(); ++index) {
        const double covered = coverage[(((index / SHEET_WIDE) + BORDER) * RIGHT_WIDE) + (index % SHEET_WIDE) + BORDER];
        double apart = 0.;
        for (size_t channel = 0; channel < 3; ++channel) apart += std::abs(a[index][channel] - b[index][channel]) * 85.;
        for (const size_t which : {0, 1}) {
          if (which == 1 && (covered == 0. || covered == 1.)) continue;
          sum[which] += apart;
          ++count[which];
        }
      }
      return std::array<double, 2>{sum[0] / static_cast<double>(count[0]), sum[1] / static_cast<double>(count[1])};
    };

    // NVIDIA's DLSS as the helper runs it (dlaa_helper/main.cpp), on what the add-on hands over in each place (P1).
    talesofarise::dlss::Backend backend;
    for (const size_t which : {1, 2}) {
      const Size size = DOF_SIZES[which];
      const std::array<double, 2> share = {static_cast<double>(size.width) / WIDTH, static_cast<double>(size.height) / HEIGHT};
      const UINT render_wide = static_cast<UINT>(std::ceil(WINDOW_WIDE * share[0]));
      const UINT render_high = static_cast<UINT>(std::ceil(WINDOW_HIGH * share[1]));
      Chain chain = MakeChain(size.width, size.height, size.width, size.height, {.smooth = true, .object_only = true});
      const std::vector<Texel> grey(size_t{WIDTH} * HEIGHT, Texel{ToHalf(.5f), ToHalf(.5f), ToHalf(.5f), ToHalf(1.f)});
      context->UpdateSubresource(chain.colour.texture.Get(), 0, nullptr, grey.data(), WIDTH * sizeof(Texel), 0);
      const auto start_arm = [&](bool before) {
        before_dof(before);
        SetPicture(0.f);
        Pick(Upscaler::L);
        Forget();
        ClearHistory(chain);
        frame_number = 9600;
      };

      // Two frames of the right picture as the upscaler's answer: the same tone mapper and sharpening behind it.
      std::array<Sheet, 2> wanted;
      for (const size_t moving : {0, 1}) {
        const std::array<int, 2> moved = {moving != 0 ? PANNED[0] : 0, moving != 0 ? PANNED[1] : 0};
        start_arm(false);
        const Made answer_picture = Make(WIDTH, HEIGHT, HALF_FORMAT, D3D11_BIND_SHADER_RESOURCE, grey.data(), WIDTH * sizeof(Texel));
        const UINT left = static_cast<UINT>(CORNER[0] + moved[0] - BORDER);
        const UINT top = static_cast<UINT>(CORNER[1] + moved[1] - BORDER);
        Upload(answer_picture, {.left = left, .top = top, .right = left + RIGHT_WIDE, .bottom = top + RIGHT_HIGH, .back = 1}, right.data(), sizeof(Texel));
        context->CopyResource(bridge.output.texture.Get(), answer_picture.texture.Get());
        for (int index = 0; index < 5; ++index) play(chain, {.markers = false, .second_luts = false, .bloom = 0.f, .places = Places::HALTON});
        CHECK("setup", place::state.evaluated_frame + 1 == place::state.frame);
        wanted[moving] = shown(chain, moved);
        save(wanted[moving], std::format("sheet_{}_right_{}", size.width, moving != 0 ? "pan" : "still"));
      }

      for (const bool before : {false, true}) {
        start_arm(before);
        Dof dof = MakeDof(chain, {-2.f, -1.f, .5f, .55f}, {0.f, 0.f});
        const Made depth_handed = Make(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
        const Made motion_handed = Make(WIDTH, HEIGHT, DXGI_FORMAT_R16G16_FLOAT, D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS);
        constexpr std::array<float, 4> FAR_AWAY = {.9f, .9f, .9f, .9f};
        context->ClearUnorderedAccessViewFloat(depth_handed.uav.Get(), FAR_AWAY.data());
        std::vector<Sheet> last;
        for (int index = 0; index < STILL + MOVING; ++index) {
          const int step = std::max(0, index - STILL + 1);
          const std::array<double, 2> pan = {static_cast<double>(PANNED[0]) / MOVING, static_cast<double>(PANNED[1]) / MOVING};
          const std::array<double, 2> moved = {pan[0] * step, pan[1] * step};
          if (step < 2) {
            // Where a pixel was the frame before, in render pixels, and the same in the game's clip space.
            const std::array<float, 2> motion = {static_cast<float>(step == 0 ? 0. : -pan[0] * share[0]), static_cast<float>(step == 0 ? 0. : -pan[1] * share[1])};
            context->ClearUnorderedAccessViewFloat(motion_handed.uav.Get(), std::array<float, 4>{motion[0], motion[1], 0.f, 0.f}.data());
            const std::vector<std::array<uint16_t, 2>> velocity(size_t{size.width} * size.height, {ToHalf(motion[0] * -2.f / static_cast<float>(size.width)), ToHalf(motion[1] * 2.f / static_cast<float>(size.height))});
            Upload(chain.velocity, {.right = size.width, .bottom = size.height, .back = 1}, velocity.data(), 4);
          }
          // One sample a render pixel.
          const auto jitter = HaltonPlace(frame_number);
          std::vector<Texel> scene(size_t{render_wide} * render_high);
          std::vector<float> scene_depth(scene.size(), .9f);
          std::vector<uint32_t> depth(size_t{WIDTH} * HEIGHT, static_cast<uint32_t>(.9 * 16777215.));
          for (size_t texel = 0; texel < scene.size(); ++texel) {
            const size_t column = texel % render_wide;
            const size_t row = texel / render_wide;
            const double x = ((static_cast<double>(column) + .5 + jitter[0]) / share[0]) - CORNER[0] - moved[0];
            const double y = ((static_cast<double>(row) + .5 + jitter[1]) / share[1]) - CORNER[1] - moved[1];
            Rgb colour = {};
            if (near_at(x, y, &colour)) {
              scene_depth[texel] = .3f;
              depth[(row * WIDTH) + column] = static_cast<uint32_t>(.3 * 16777215.);
            } else {
              colour = far_at(x, y);
            }
            scene[texel] = {ToHalf(static_cast<float>(colour[0])), ToHalf(static_cast<float>(colour[1])), ToHalf(static_cast<float>(colour[2])), ToHalf(1.f)};
          }
          const D3D11_BOX window = {.right = render_wide, .bottom = render_high, .back = 1};
          Upload(dof.scene, window, scene.data(), sizeof(Texel));
          Upload(depth_handed, window, scene_depth.data(), 4);
          const Depth frame_depth = MakeDepth(depth);
          dof.depths = {frame_depth.texture};
          const auto upscale = [&](const Made& colour) {
            context->ClearState();
            const bool ran = backend.Evaluate(context.Get(), {.color = colour.texture.Get(),
                                                              .depth = depth_handed.texture.Get(),
                                                              .motion_vectors = motion_handed.texture.Get(),
                                                              .output = bridge.output.texture.Get(),
                                                              .width = size.width,
                                                              .height = size.height,
                                                              .jitter_x = static_cast<float>(-jitter[0]),
                                                              .jitter_y = static_cast<float>(-jitter[1]),
                                                              .reset = index == 0,
                                                              .output_width = WIDTH,
                                                              .output_height = HEIGHT,
                                                              .mode = talesofarise::dlss::Mode::DLSS_CUSTOM,
                                                              .preset = NVSDK_NGX_DLSS_Hint_Render_Preset_L,
                                                              .create_flags = NVSDK_NGX_DLSS_Feature_Flags_IsHDR | NVSDK_NGX_DLSS_Feature_Flags_MVLowRes | NVSDK_NGX_DLSS_Feature_Flags_AutoExposure});
            if (!ran) std::printf("  DLSS: %s\n", backend.Status());
            REQUIRE(ran);
            context->ClearState();
          };
          if (before) upscale(dof.scene);
          Frame frame = {.markers = false, .second_luts = false, .bloom = 0.f, .dof = &dof, .places = Places::HALTON};
          if (!before) frame.at_blurred = [&] { upscale(chain.colour); };
          play(chain, frame);
          if (index >= STILL - 16 && index < STILL) last.push_back(shown(chain, {0, 0}));
        }
        CHECK("setup", ran_before() == before && place::state.evaluated_frame + 1 == place::state.frame);
        const Sheet panned = shown(chain, PANNED);
        double flicker = 0.;
        for (size_t index = 1; index < last.size(); ++index) flicker += off(last[index], last[index - 1])[1] / static_cast<double>(last.size() - 1);
        const auto still_off = off(last.back(), wanted[0]);
        const auto panned_off = off(panned, wanted[1]);
        std::printf("SHEET %ux%u, the upscaler %s the depth of field: off the right picture by %.2f (at the edges %.2f), in the pan by %.2f (%.2f); an edge pixel changes by %.2f a frame, all in 1 / 255\n", size.width, size.height,
                    before ? "in front of" : "behind", still_off[0], still_off[1], panned_off[0], panned_off[1], flicker);
        save(last.back(), std::format("sheet_{}_{}_still", size.width, before ? "new" : "today"));
        save(panned, std::format("sheet_{}_{}_pan", size.width, before ? "new" : "today"));
      }
    }
  }
#endif
  dlss::before_dof_row = 0.f;
#endif

  if (debug_messages) {
    ComPtr<ID3D11InfoQueue> queue;
    REQUIRE(SUCCEEDED(device.As(&queue)));
    size_t errors = 0;
    for (UINT64 index = 0; index < queue->GetNumStoredMessages(); ++index) {
      SIZE_T bytes = 0;
      queue->GetMessage(index, nullptr, &bytes);
      std::vector<std::byte> storage(bytes);
      auto* message = reinterpret_cast<D3D11_MESSAGE*>(storage.data());
      if (FAILED(queue->GetMessage(index, message, &bytes)) || message->Severity > D3D11_MESSAGE_SEVERITY_ERROR) continue;
      // The test's own vertex shaders give the game's pixel shaders less than the game's do.
      if (message->ID >= D3D11_MESSAGE_ID_DEVICE_SHADER_LINKAGE_SEMANTICNAME_NOT_FOUND && message->ID <= D3D11_MESSAGE_ID_DEVICE_SHADER_LINKAGE_NEVERWRITTEN_ALWAYSREADS) continue;
      if (errors++ < 10) std::printf("  debug layer: %s\n", message->pDescription);
    }
    std::printf("the debug layer has %zu errors (want 0)\n", errors);
    CHECK("debug layer", errors == 0);
  }

  std::printf("private memory %.2f GB at its peak\n%s, %d failure(s)\n", tw_test::PrivateGb(true), failures == 0 ? "PASS" : "FAIL", failures);
  std::fflush(stdout);
  // The device's objects go with the process.
  std::_Exit(failures == 0 ? 0 : 1);
}
