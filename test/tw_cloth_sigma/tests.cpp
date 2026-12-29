// The sun through cloth under NVIDIA's shadow denoiser (R-2916, OP-285): the helper's own trace (rt_trace.cs_6_5.hlsl), front
// and finish (rt_nrd_front.hlsl, rt_nrd_finish.hlsl) with NRD's SIGMA_SHADOW_TRANSLUCENCY through dlaa_helper/nrd_d3d12.hpp, over
// a 3840 x 2160 view straight down on flat ground: a red flag 3 m over it and a board 9 m over it, outside the view, whose shadow
// lies partly inside the flag's.
// Arms: `now` (SIGMA gets the distance of the first thing met, cloth too); `lit`, the planted fault in the wiring (CONTROL_CLOTH_LIT:
// NRD-Sample's own form, a ray that got through cloth counts as lit); `white`: `now` with rays drawn by chance (CONTROL_SIGMA_WHITE)
// over 256 frames, for C2 alone; `twice`, the planted fault of C2 (CONTROL_CLOTH_TWICE: a sheet's triangle handed to the ray twice).
// Edges, each a profile across it, the mean over its rows and 64 frames: FLAG the flag's coloured shadow against the open ground,
// BEHIND the board's shadow inside the flag's, OPEN the board's shadow on open ground.
// Bars (C2's and C3's first bars from before the first run, 12-23; C1's form, C2b and C4 after it):
// C1 what SIGMA is given, every pixel of the picture, distances within 1.5 % (the sun's disk alone changes them by 0.7 %): all the
//    light = "lit"; the flag's share = the flag's distance; none = the first thing met, the flag's where the flag stands between the
//    pixel and the whole sun, the board's where it stands beside it. `lit` must fail it, and pass NRD-Sample's own rule: light came
//    through = no distance and "lit", none = the board's [NV: NRD-Sample TraceOpaque.cs.hlsl:478-518].
// C2 the rays alone at FLAG: each column's mean within 0.01 of the truth (4,096 rays a pixel, truth.hlsl), each channel, by `white`'s
//    rays: the blue noise of `now` repeats after 4 frames and 128 pixels, 512 different rays a column, a standard error of 0.014.
// C2b FLAG and C3 BEHIND: the largest error no more than SIGMA's own at OPEN, by the light that changes there, x 1.25 + 0.01.
// C4 the noise at FLAG (root mean square of a pixel's error in a frame, and of its change from frame to frame) no more than SIGMA's
//    own at OPEN x 1.25 + 0.01 and + 0.002. `lit` must fail both.
// `skin`, a part of its own (its bars from before its first run, 12-24): ground whose guides' normal is turned 96 degrees from
// the sun, in five places: a soldier's skin, skin, a soldier's armour, a solid, and a soldier's skin across the edge of the board's shadow.
// Skin is lit past the horizon, so it gets its sun ray [NV: NRD-Sample a4f1be9 TraceOpaque.cs.hlsl:458, :491].
// S1 skin on open ground: the ray's (1, 0) and the finished visibility 1 at every pixel; the guides without the skin bit
//    (aa_rr_guides.cs before 12-24, a fault in the wiring) must fail it.
// S2 the armour and the solid: no ray, (0, 0), and the finished visibility 0 at every pixel; the trace with 3 for GUIDE_LIT_BEHIND must fail it. The
//    armour also has NO_SHINE_MARK: the trace that takes that for GUIDE_GLINT (both were 8 until 12-25) must fail it too, and the one that takes it for skin's.
// S3 skin at the shadow's edge: the rays to the bit those of ground turned to the sun, blocked ones and free ones among them.
// S4 SIGMA's normals and materials to the bit those without the skin bit; the front that leaves the bit in must fail it on plain skin.
// S5 all other pixels: the rays to the bit as without the skin bit.
// S6 skin that faces the sun around skin the sun does not light, which stands in the hard shadow of a body 10 cm over it (this part's own): no ray
//    for the dark skin (aa_rr_guides.cs gives it no skin bit), and every pixel around it keeps the ray's (1, 0) and the finished visibility 1:
//    SIGMA leaves pixels without a ray out of its blur [NV: NRD README.md:531]. The guides with the bit on all skin (12-24's first form) must
//    fail it: at least as many as half of the shadow's edge is long lose over 1 %. The lit pixels nearest to it are two from a blocked one,
//    5 of their 25 are blocked, and SIGMA's 12 more taps fall on the pixel itself at so small a penumbra, with their Gaussians 8.77 in all: 2 %
//    lost, 249 of 255 [NV: SIGMA_Blur.cs.hlsl:163-206, :252-326]. Where the edge lies on the border of a 16-pixel tile SIGMA skips it: nothing lost.
//    It holds on both sides of the picture's middle since NRD 94d2fa2 (our report 119); before, MirrorUv's rounding made most taps weigh 1 on
//    the other side: 251.
// S7 a solid and a soldier whose highlight has no end at the horizon (GUIDE_GLINT, R-3049; bars before the first run, 12-25), normals turned from
//    the sun on ground that faces it: the ray's (1, 0) and the finished visibility 1 at every pixel [NV: RTX Remix a437ee8
//    sphere_light.slangh:41-47, the light ends by the triangle]; the trace that does not ask for the face must fail it.
// S8 the same with the sun under the ground's plane: no ray, (0, 0), at every pixel of those two; the soldier's skin and the skin keep theirs; the
//    trace that takes the glint for GUIDE_LIT_BEHIND must fail it.
// S9 such a solid whose drawn places lie in steps of 0.37 mm a pixel, 2.0 to 4.6 mm over the ground, with the sun 2.9 degrees over the ground's
//    plane (so far over it that the ray's start, a quarter pixel along the depth's normal, stays above; bars before the first run, 12-25): the triangle's normal is turned to the sun (N.L +0.05), the one from the depth away from it (-0.05).
//    The ray's (1, 0) and the finished visibility 1 at every pixel; the trace that asks the depth's normal must send no ray at any.
// S10 the solid and the soldier of S7 with the sun's middle 0.23 degrees under the ground's plane, its disk half a degree to each side (bars before the
//    first run, 12-25): part of the disk still lights the triangle, so a ray goes at every pixel [NV: RTX Remix a437ee8 sphere_light.slangh:41-47]; the
//    trace whose limit is the disk's middle must send none at any. What the ray meets is not asked: the ground here is one open sheet.
// S11 cloth that light goes through, by the guides' mark, with PATH_SUN_SHEETS (R-2749, the bars before the first run): the filter's alpha is
//    THIN_TRANSMITTANCE, 89 of 255, at every pixel of it and 0 at every other, after the finish too, and the rays are those without the flag; without
//    the flag alpha 0 everywhere. The trace that takes another mark for cloth's, and the finish that writes its own 1, must fail it.
//    With paths (no Coloured Shadows' bits; the words are the helper's own lines, cut out): the same alpha, no colour in the filter, and no sun on
//    the ground behind the flag. The helper that makes the filter for the colour alone must fail it.
//    (NVIDIA room: Khronos DiffuseTransmissionTest, Teacup and Plant looked at, they hold the same split; none hands a share to another program's sun draw.)
// S12 an awning, whose draws leave no mark: with rt_seen_cloth.hlsl's picture saying so over the solid's place, the filter's alpha is cloth's share
//    there too, 0 on all else but the marked cloth. The trace that asks the mark alone must fail it.
// S13 a flag with holes (thin, alpha-tested, uncullable) whose normal is turned from the sun: the ray's (1, 0) and the finished visibility 1 at
//    every pixel, for the sun behind it goes through; the trace that takes every record with that third bit for a solid must fail it.
// `seen`, a part of its own: rt_seen_cloth.hlsl alone, straight down on six things. Every pixel but those within 1 cm of a thing's
//    edge and .75 mm of its picture's, to the bit.
// W1 1 on the cloth of an awning (its picture: the lower three quarters of its left half) and nowhere else: not on its posts, a house over it, an
//    awning whose picture is not on the card yet, a sail (its draw has the mark), or the ground. Also where an opaque plate with the awnings' mask
//    bit lies 1 cm over it: water does (rt_d3d12.hpp WATER_INSTANCE). Faults: opaque things met too; the water not opaque; the picture not asked; the solids' bit asked; the picture read turned.
// W2 into the light surface: the sheet's bit where W1 says 1 and the game's own light model lights the pixel (1 of 0 to 3), all else as it was.
//    Fault: every light model.
// W3 nobody asks: 0 everywhere.
// `built_in`, a part of its own: the sun at Ray Tracing Denoiser's Built-in, SIGMA without history (OP-066), by the edge of the board's shadow
// in the picture's middle and of a second board's in its corner. The bars are the brief's, from before the first run (12-24).
// Arms: `history` (as at NRD), `turn` and `still` without one, the blue noise's 4 frames in turn or its first in every frame (SUN_NOISE_STILL).
// T2 the passes NRD hands out behind the first frame: 4 without history (Classify, Smooth, Blur, Post-blur), 6 with it.
// T3 a sun half a degree wide: the largest error of a column's mean no more than `history`'s x 1.25 + 0.01.
// T4 shadow edges with half widths of 16 and 32 pixels: the way from 10 to 90 % light 90 to 115 % of the exact one's; the trace's own
//    cone x 0.59 (CONTROL_PIXEL_FLOOR: what the filter before SIGMA took off for a pixel) must fail it.
// T6 ground whose guides' normal is turned from the sun: SIGMA's penumbra 0 at every pixel; the guides dropped must fail it.
// Told, no bar: error and frame-to-frame change where the light is partly shaded, half widths 1 to 16 pixels, and on strips 1 to 3 pixels
// wide with sky beside them (ropes) at a half width of 8.
// tests.exe <folder of the .cso files and mask.bin> <dxcompiler.dll's folder> [folder for the pictures: raw, now, lit, truth, or skin | built_in | seen]
#include <windows.h>

#include <d3d12.h>
#include <d3d12shader.h>
#include <dxcapi.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "../dlaa_bridge.h"
#include "nrd_d3d12.hpp"
#include "tw_device.hpp"
#include "tw_end_if_asked.hpp"

using Microsoft::WRL::ComPtr;
using twattila::dlaa_helper::Nrd12;

namespace {

constexpr uint32_t WIDTH = 3840;
constexpr uint32_t HEIGHT = 2160;
constexpr uint32_t WARM_FRAMES = 16;
constexpr uint32_t JUDGED_FRAMES = 64;
constexpr float CAMERA_HEIGHT = 12.f;
constexpr std::array<float, 2> HALF_VIEW = {4.f * WIDTH / HEIGHT, 4.f};  // metres of ground
constexpr std::array<float, 3> TOWARD_SUN = {0.6f, 0.8f, 0.f};
constexpr std::array<float, 3> UNDER_GROUND = {0.6f, -0.8f, 0.f};  // the part skin's second sun
constexpr std::array<float, 3> OVER_GROUND = {0.99874922f, 0.05f, 0.f};  // its third, S9
constexpr std::array<float, 3> TOUCHING_GROUND = {0.999992f, -0.004f, 0.f};  // its fourth, S10: less than SUN_CONE under the plane
constexpr float SUN_CONE = 0.0087f;  // half a degree
constexpr float FLAG_HEIGHT = 3.f;
constexpr float BOARD_HEIGHT = 9.f;
struct Rect {
  float left, right, low, high;  // x, z
};
constexpr Rect FLAG = {1.f, 5.f, -3.f, 1.f};
constexpr Rect BOARD = {5.25f, 7.25f, -1.f, 2.f};
constexpr Rect BODY = {-5.425f, -3.425f, -3.2f, -2.4f};  // the part skin's
constexpr Rect BODY_RIGHT = {0.400926f, 0.934259f, -3.733333f, -3.437037f};  // a second one: in its shadow columns 2008 to 2152, rows 2008 to 2088
constexpr float BODY_HEIGHT = 0.1f;
constexpr Rect CORNER_BOARD = {12.15f, 14.1f, 3.2f, 5.5f};  // as high; its shadow lies in the picture's upper right corner
constexpr Rect STEPPED = {-2.2f, 1.2f, 2.8f, 3.8f};  // its drawn places in steps
constexpr std::array<uint8_t, 4> FLAG_COLOUR = {204, 51, 26, 255};
constexpr float THIN_TRANSMITTANCE = 0.35f;  // rt_scene.hlsli's
constexpr std::array<float, 3> FLAG_LIGHT = {THIN_TRANSMITTANCE, THIN_TRANSMITTANCE * 51.f / 204.f, THIN_TRANSMITTANCE * 26.f / 204.f};
// The trace's words (rt_scene.hlsli, rt_sun.hlsli, rt_camera.hlsli).
constexpr uint32_t CLOTH_LIGHT = 16u;
constexpr uint32_t FLAGS = 1u | CLOTH_LIGHT | (1u << 25) | (1u << 30) | 2097152u;  // SUN_SHADOWS, CLOTH_LIGHT, SHEETS_MET, PART_SUN, NRD_SUN
constexpr uint32_t PATH_TINT = 1048576u;
constexpr uint32_t PATH_TINT_GUIDES = 2097152u;
constexpr uint32_t PATH_FLAGS = PATH_TINT | PATH_TINT_GUIDES;
constexpr uint32_t PATH_GUIDES = 64u;
constexpr uint32_t PATH_SUN_SHEETS = 8388608u;
constexpr float GUIDE_LIT_BEHIND = 4.f;  // material_id.hlsli
constexpr float NO_SHINE_MARK = 8.f;     // reflections_round_1225's: beside the others here, none of them may be read out of it
constexpr float GUIDE_GLINT = 16.f;      // material_id.hlsli
constexpr float GUIDE_SHEET = 64.f;      // material_id.hlsli
constexpr uint32_t SUN_NOISE_STILL = 2048u;
constexpr uint32_t RECORD_THIN = 2u;
namespace dlaa_bridge = twattila::dlaa_bridge;
// The product's own (rt_d3d12.hpp), cut out by run.ps1.
struct Product {
#include "geometry_flags.inc"
};
constexpr float FP16_MAX = 65504.f;  // NRD_FP16_MAX
constexpr uint32_t MASK = 128;       // the blue noise: 4 frames of 128 x 128

#define CHECK(x)                                           \
  do {                                                     \
    if (!(x)) {                                            \
      std::printf("FAIL setup, line %d: %s\n", __LINE__, #x); \
      return 2;                                            \
    }                                                      \
  } while (false)

// A part of the picture: `across_x`: its profile runs along x, else along y.
struct Region {
  const char* name;
  uint32_t x, y, width, height;
  bool across_x;
  std::vector<std::array<float, 4>> truth;
};

Region RegionOf(const char* name, const Rect& ground, bool across_x) {
  const auto column = [](float x) { return static_cast<uint32_t>(std::lround((x / HALF_VIEW[0] + 1.f) * 0.5f * WIDTH)); };
  const auto row = [](float z) { return static_cast<uint32_t>(std::lround((1.f - z / HALF_VIEW[1]) * 0.5f * HEIGHT)); };
  return {name, column(ground.left), row(ground.high), column(ground.right) - column(ground.left), row(ground.low) - row(ground.high), across_x, {}};
}

struct Pass {
  ComPtr<ID3D12ShaderReflection> reflection;
  ComPtr<ID3D12RootSignature> root;
  ComPtr<ID3D12PipelineState> pipeline;
  ComPtr<ID3D12DescriptorHeap> heap;
  std::map<std::string, ComPtr<ID3D12Resource>> constants;
  std::map<std::string, uint8_t*> mapped;
};

std::vector<uint8_t> FileOf(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  const std::string folder = argv[1];
  const std::string dxc_folder = argv[2];
  const bool skin_part = argc > 3 && std::strcmp(argv[3], "skin") == 0;
  const bool built_in_part = argc > 3 && std::strcmp(argv[3], "built_in") == 0;
  const bool seen_part = argc > 3 && std::strcmp(argv[3], "seen") == 0;
  const std::string pictures = (argc > 3 && !skin_part && !built_in_part && !seen_part) ? argv[3] : "";
  CHECK(LoadLibraryA((dxc_folder + "\\dxil.dll").c_str()) != nullptr);
  const HMODULE dxc_module = LoadLibraryA((dxc_folder + "\\dxcompiler.dll").c_str());
  CHECK(dxc_module != nullptr);
  ComPtr<IDxcUtils> utils;
  CHECK(SUCCEEDED(reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(dxc_module, "DxcCreateInstance"))(CLSID_DxcUtils, IID_PPV_ARGS(&utils))));
  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  CHECK(adapter != nullptr);
  ComPtr<ID3D12Device5> device;
  CHECK(SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_1, IID_PPV_ARGS(&device))));
  ComPtr<ID3D12CommandQueue> queue;
  const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
  CHECK(SUCCEEDED(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue))));
  ComPtr<ID3D12CommandAllocator> allocator;
  CHECK(SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))));
  ComPtr<ID3D12GraphicsCommandList4> list;
  CHECK(SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list))));
  ComPtr<ID3D12Fence> fence;
  CHECK(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))));
  uint64_t fence_value = 0;
  const auto execute = [&]() {
    if (FAILED(list->Close())) return false;
    ID3D12CommandList* lists[] = {list.Get()};
    tw_test::EndIfAsked();
    queue->ExecuteCommandLists(1, lists);
    queue->Signal(fence.Get(), ++fence_value);
    fence->SetEventOnCompletion(fence_value, nullptr);
    allocator->Reset();
    list->Reset(allocator.Get(), nullptr);
    return device->GetDeviceRemovedReason() == S_OK;
  };
  const auto buffer = [&](uint64_t size, D3D12_HEAP_TYPE heap, D3D12_RESOURCE_STATES state, D3D12_RESOURCE_FLAGS flags) {
    const D3D12_HEAP_PROPERTIES properties = {.Type = heap};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = std::max<uint64_t>(size, 256), .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1,
                                      .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = flags};
    ComPtr<ID3D12Resource> resource;
    device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&resource));
    return resource;
  };
  const auto upload = [&](const void* data, size_t size) {
    ComPtr<ID3D12Resource> resource = buffer(size, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
    void* mapped = nullptr;
    resource->Map(0, nullptr, &mapped);
    std::memcpy(mapped, data, size);
    resource->Unmap(0, nullptr);
    return resource;
  };
  const auto texture = [&](uint32_t width, uint32_t height, DXGI_FORMAT format, uint16_t slices = 1) {
    const D3D12_HEAP_PROPERTIES properties = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = width, .Height = height, .DepthOrArraySize = slices, .MipLevels = 1, .Format = format,
                                      .SampleDesc = {.Count = 1},
                                      .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS | D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS};
    ComPtr<ID3D12Resource> resource;
    device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&resource));
    return resource;
  };
  // Every slice's rows, packed.
  const auto fill = [&](ID3D12Resource* target, const void* data, uint32_t texel_size) {
    const D3D12_RESOURCE_DESC desc = target->GetDesc();
    const auto* from = static_cast<const uint8_t*>(data);
    for (uint32_t slice = 0; slice < desc.DepthOrArraySize; ++slice) {
      D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
      uint64_t total = 0;
      device->GetCopyableFootprints(&desc, slice, 1, 0, &footprint, nullptr, nullptr, &total);
      footprint.Offset = 0;
      std::vector<uint8_t> rows(total);
      for (uint32_t y = 0; y < desc.Height; ++y, from += desc.Width * texel_size) std::memcpy(rows.data() + (size_t{y} * footprint.Footprint.RowPitch), from, desc.Width * texel_size);
      const ComPtr<ID3D12Resource> staging = upload(rows.data(), rows.size());
      const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = target, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = slice};
      const D3D12_TEXTURE_COPY_LOCATION source = {.pResource = staging.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
      list->CopyTextureRegion(&to, 0, 0, 0, &source, nullptr);
      if (!execute()) return false;
    }
    return true;
  };
  // A texture's texels, rows packed; `state`: the one it is in, and stays in.
  ComPtr<ID3D12Resource> read_back = buffer(uint64_t{WIDTH} * HEIGHT * 8, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
  const auto read = [&](ID3D12Resource* source, uint32_t texel_size, D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON) {
    const D3D12_RESOURCE_DESC desc = source->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
    device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, nullptr);
    D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                      .Transition = {.pResource = source, .Subresource = 0, .StateBefore = state, .StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE}};
    if (state != D3D12_RESOURCE_STATE_COMMON) list->ResourceBarrier(1, &barrier);
    const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = read_back.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
    const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = source, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = 0};
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
    if (state != D3D12_RESOURCE_STATE_COMMON) list->ResourceBarrier(1, &barrier);
    std::vector<uint8_t> texels(static_cast<size_t>(desc.Width) * desc.Height * texel_size);
    if (!execute()) return std::vector<uint8_t>{};
    void* mapped = nullptr;
    read_back->Map(0, nullptr, &mapped);
    for (uint32_t y = 0; y < desc.Height; ++y) {
      std::memcpy(texels.data() + (y * desc.Width * texel_size), static_cast<const uint8_t*>(mapped) + (size_t{y} * footprint.Footprint.RowPitch), desc.Width * texel_size);
    }
    read_back->Unmap(0, nullptr);
    return texels;
  };

  // The scene: the solids (the ground, the boards, the bodies), then the flag.
  std::vector<std::array<float, 3>> vertices;
  const auto quad = [&](const Rect& rect, float height) {
    const std::array<std::array<float, 3>, 4> corners = {{{rect.left, height, rect.low}, {rect.right, height, rect.low}, {rect.right, height, rect.high}, {rect.left, height, rect.high}}};
    for (const size_t corner : {0, 1, 2, 0, 2, 3}) vertices.push_back(corners[corner]);
  };
  quad({-30.f, 30.f, -30.f, 30.f}, 0.f);
  quad(BOARD, BOARD_HEIGHT);
  if (skin_part) {
    quad(BODY, BODY_HEIGHT);
    quad(BODY_RIGHT, BODY_HEIGHT);
  } else {
    quad(CORNER_BOARD, BOARD_HEIGHT);  // its shadow would lie over a place of the skin part
  }
  const UINT solids = static_cast<UINT>(vertices.size());
  quad(FLAG, FLAG_HEIGHT);
  const ComPtr<ID3D12Resource> vertex_buffer = upload(vertices.data(), vertices.size() * 12);
  std::vector<ComPtr<ID3D12Resource>> kept;
  const auto build = [&](const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& inputs) {
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO sizes = {};
    device->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &sizes);
    const ComPtr<ID3D12Resource> scratch = buffer(sizes.ScratchDataSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    kept.push_back(buffer(sizes.ResultDataMaxSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS));
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC desc = {.DestAccelerationStructureData = kept.back()->GetGPUVirtualAddress(), .Inputs = inputs,
                                                                     .ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress()};
    list->BuildRaytracingAccelerationStructure(&desc, 0, nullptr);
    execute();
    return kept.back()->GetGPUVirtualAddress();
  };
  std::array<D3D12_RAYTRACING_INSTANCE_DESC, 2> instances = {};
  for (uint32_t index = 0; index < 2; ++index) {
    const bool flag = index == 1;
    const D3D12_RAYTRACING_GEOMETRY_DESC geometry = {
        .Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES,
        .Flags = Product::GeometryFlags(flag ? Product::RECORD_THIN : 0u, false),
        .Triangles = {.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT, .VertexCount = flag ? 6u : solids,
                      .VertexBuffer = {.StartAddress = vertex_buffer->GetGPUVirtualAddress() + (flag ? solids * 12 : 0), .StrideInBytes = 12}}};
    // The masks: the helper's rays ask for solids and cloth in one (0x01); the truth's for one of them (1, 2).
    instances[index] = {.InstanceID = index, .InstanceMask = 1u,
                        .AccelerationStructure = build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
                                                        .pGeometryDescs = &geometry})};
    instances[index].Transform[0][0] = instances[index].Transform[1][1] = instances[index].Transform[2][2] = 1.f;
  }
  const auto top = [&]() {
    kept.push_back(upload(instances.data(), sizeof(instances)));
    build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL, .NumDescs = 2, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
           .InstanceDescs = kept.back()->GetGPUVirtualAddress()});
    return kept.back();
  };
  const ComPtr<ID3D12Resource> tlas = top();
  instances[1].InstanceMask = 2u;
  const ComPtr<ID3D12Resource> truth_tlas = top();
  CHECK(tlas != nullptr && truth_tlas != nullptr);

  const auto make_pass = [&](const std::string& name, Pass* pass) {
    const std::vector<uint8_t> code = FileOf(folder + "\\" + name + ".cso");
    const DxcBuffer container = {.Ptr = code.data(), .Size = code.size()};
    if (code.empty() || FAILED(utils->CreateReflection(&container, IID_PPV_ARGS(&pass->reflection)))) return false;
    D3D12_SHADER_DESC shader = {};
    pass->reflection->GetDesc(&shader);
    std::vector<D3D12_DESCRIPTOR_RANGE> ranges;
    std::vector<D3D12_STATIC_SAMPLER_DESC> samplers;
    UINT descriptors = 0;
    for (UINT index = 0; index < shader.BoundResources; ++index) {
      D3D12_SHADER_INPUT_BIND_DESC bind = {};
      pass->reflection->GetResourceBindingDesc(index, &bind);
      if (bind.Type == D3D_SIT_SAMPLER) {
        samplers.push_back({.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP, .AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
                            .AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP, .MaxLOD = D3D12_FLOAT32_MAX, .ShaderRegister = bind.BindPoint, .RegisterSpace = bind.Space});
        continue;
      }
      const bool written = bind.Type == D3D_SIT_UAV_RWTYPED || bind.Type == D3D_SIT_UAV_RWSTRUCTURED || bind.Type == D3D_SIT_UAV_RWBYTEADDRESS;
      ranges.push_back({.RangeType = (bind.Type == D3D_SIT_CBUFFER) ? D3D12_DESCRIPTOR_RANGE_TYPE_CBV : (written ? D3D12_DESCRIPTOR_RANGE_TYPE_UAV : D3D12_DESCRIPTOR_RANGE_TYPE_SRV),
                        .NumDescriptors = std::max(bind.BindCount, 1u), .BaseShaderRegister = bind.BindPoint, .RegisterSpace = bind.Space, .OffsetInDescriptorsFromTableStart = descriptors});
      descriptors += std::max(bind.BindCount, 1u);
    }
    const D3D12_ROOT_PARAMETER table = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
                                        .DescriptorTable = {.NumDescriptorRanges = static_cast<UINT>(ranges.size()), .pDescriptorRanges = ranges.data()}};
    const D3D12_ROOT_SIGNATURE_DESC root_desc = {.NumParameters = 1, .pParameters = &table, .NumStaticSamplers = static_cast<UINT>(samplers.size()), .pStaticSamplers = samplers.data()};
    ComPtr<ID3DBlob> serialized;
    ComPtr<ID3DBlob> errors;
    if (FAILED(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, &errors))
        || FAILED(device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&pass->root)))) {
      return false;
    }
    const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline = {.pRootSignature = pass->root.Get(), .CS = {.pShaderBytecode = code.data(), .BytecodeLength = code.size()}};
    const D3D12_DESCRIPTOR_HEAP_DESC heap = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = descriptors, .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    return SUCCEEDED(device->CreateComputePipelineState(&pipeline, IID_PPV_ARGS(&pass->pipeline))) && SUCCEEDED(device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&pass->heap)));
  };
  // The views: `bound` by name, the rest null of their kind; the constants 0. False: a name the shader does not have.
  const auto bind_pass = [&](Pass* pass, const std::map<std::string, ID3D12Resource*>& bound) {
    size_t matched = 0;
    D3D12_SHADER_DESC shader = {};
    pass->reflection->GetDesc(&shader);
    const UINT step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_CPU_DESCRIPTOR_HANDLE handle = pass->heap->GetCPUDescriptorHandleForHeapStart();
    for (UINT index = 0; index < shader.BoundResources; ++index) {
      D3D12_SHADER_INPUT_BIND_DESC bind = {};
      pass->reflection->GetResourceBindingDesc(index, &bind);
      if (bind.Type == D3D_SIT_SAMPLER) continue;
      const auto found = bound.find(bind.Name);
      ID3D12Resource* const resource = (found != bound.end()) ? found->second : nullptr;
      if (found != bound.end()) ++matched;
      const DXGI_FORMAT format = (resource != nullptr) ? resource->GetDesc().Format
                                                       : ((bind.ReturnType == D3D_RETURN_TYPE_UINT) ? DXGI_FORMAT_R32_UINT
                                                                                                    : ((bind.ReturnType == D3D_RETURN_TYPE_UNORM) ? DXGI_FORMAT_R8_UNORM : DXGI_FORMAT_R32_FLOAT));
      for (UINT element = 0; element < std::max(bind.BindCount, 1u); ++element, handle.ptr += step) {
        if (bind.Type == D3D_SIT_CBUFFER) {
          D3D12_SHADER_BUFFER_DESC constants_desc = {};
          pass->reflection->GetConstantBufferByName(bind.Name)->GetDesc(&constants_desc);
          const UINT size = (constants_desc.Size + 255u) & ~255u;
          ComPtr<ID3D12Resource>& constants = pass->constants[bind.Name];
          constants = buffer(size, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
          constants->Map(0, nullptr, reinterpret_cast<void**>(&pass->mapped[bind.Name]));
          std::memset(pass->mapped[bind.Name], 0, size);
          const D3D12_CONSTANT_BUFFER_VIEW_DESC view = {.BufferLocation = constants->GetGPUVirtualAddress(), .SizeInBytes = size};
          device->CreateConstantBufferView(&view, handle);
        } else if (bind.Type == D3D_SIT_RTACCELERATIONSTRUCTURE) {
          const D3D12_SHADER_RESOURCE_VIEW_DESC view = {.ViewDimension = D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE, .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                        .RaytracingAccelerationStructure = {.Location = bound.at("scene")->GetGPUVirtualAddress()}};
          device->CreateShaderResourceView(nullptr, &view, handle);
        } else if (bind.Type == D3D_SIT_UAV_RWTYPED) {
          D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.Format = format, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
          if (bind.Dimension == D3D_SRV_DIMENSION_BUFFER) view = {.Format = format, .ViewDimension = D3D12_UAV_DIMENSION_BUFFER, .Buffer = {.NumElements = 1}};
          device->CreateUnorderedAccessView(resource, nullptr, &view, handle);
        } else if (bind.Type == D3D_SIT_UAV_RWBYTEADDRESS) {
          const D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D12_UAV_DIMENSION_BUFFER,
                                                         .Buffer = {.NumElements = 1, .Flags = D3D12_BUFFER_UAV_FLAG_RAW}};
          device->CreateUnorderedAccessView(nullptr, nullptr, &view, handle);
        } else {
          D3D12_SHADER_RESOURCE_VIEW_DESC view = {.Format = format, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D, .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                  .Texture2D = {.MipLevels = 1}};
          if (bind.Type == D3D_SIT_BYTEADDRESS) {
            view.Format = DXGI_FORMAT_R32_TYPELESS;
            view.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
            view.Buffer = {.NumElements = (resource != nullptr) ? static_cast<UINT>(resource->GetDesc().Width / 4) : 1u, .Flags = D3D12_BUFFER_SRV_FLAG_RAW};
          } else if (bind.Dimension == D3D_SRV_DIMENSION_BUFFER && (bind.Type != D3D_SIT_STRUCTURED || resource == nullptr)) {  // the records, four words each
            const bool records_view = resource != nullptr && std::strcmp(bind.Name, "records") == 0;
            view.Format = records_view ? DXGI_FORMAT_R32G32B32A32_UINT : ((resource != nullptr) ? DXGI_FORMAT_R32_UINT : format);
            view.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
            view.Buffer = {.NumElements = (resource != nullptr) ? static_cast<UINT>(resource->GetDesc().Width / (records_view ? 16 : 4)) : 1u};
          } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DARRAY) {
            view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
            view.Texture2DArray = {.MipLevels = 1, .ArraySize = (resource != nullptr) ? resource->GetDesc().DepthOrArraySize : 1u};
          } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBE) {
            view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
            view.TextureCube = {.MipLevels = 1};
          } else if (bind.Type == D3D_SIT_STRUCTURED && resource != nullptr) {  // its stride stands where a texture's samples do
            view = {.Format = DXGI_FORMAT_UNKNOWN, .ViewDimension = D3D12_SRV_DIMENSION_BUFFER, .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                    .Buffer = {.NumElements = static_cast<UINT>(resource->GetDesc().Width / bind.NumSamples), .StructureByteStride = bind.NumSamples}};
          }
          device->CreateShaderResourceView(resource, &view, handle);
        }
      }
    }
    for (const auto& [name, resource] : bound) {
      D3D12_SHADER_INPUT_BIND_DESC bind = {};
      if (FAILED(pass->reflection->GetResourceBindingDescByName(name.c_str(), &bind))) std::printf("FAIL setup: no %s in the pass\n", name.c_str());
    }
    return matched == bound.size();
  };
  const auto set = [](Pass* pass, const char* constants, const char* name, const void* value, size_t size) {
    D3D12_SHADER_VARIABLE_DESC variable = {};
    if (FAILED(pass->reflection->GetConstantBufferByName(constants)->GetVariableByName(name)->GetDesc(&variable)) || pass->mapped[constants] == nullptr || variable.Size != size) {
      std::printf("FAIL setup: no %s.%s of %zu bytes\n", constants, name, size);
      std::exit(2);
    }
    std::memcpy(pass->mapped[constants] + variable.StartOffset, value, size);
  };
  const auto dispatch = [&](Pass* pass, uint32_t width, uint32_t height) {
    ID3D12DescriptorHeap* heaps[] = {pass->heap.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(pass->root.Get());
    list->SetPipelineState(pass->pipeline.Get());
    list->SetComputeRootDescriptorTable(0, pass->heap->GetGPUDescriptorHandleForHeapStart());
    list->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    return execute();
  };

  // The camera, straight down: x right, z up the picture.
  constexpr float FOCAL = CAMERA_HEIGHT / HALF_VIEW[1];
  constexpr std::array<float, 16> VIEW = {FOCAL * HEIGHT / WIDTH, 0.f, 0.f, 0.f, 0.f, 0.f, FOCAL, 0.f, 0.f, -1.f, 0.f, CAMERA_HEIGHT - 1.f, 0.f, -1.f, 0.f, CAMERA_HEIGHT};
  std::vector<std::array<float, 4>> position_texels(size_t{WIDTH} * HEIGHT);
  std::vector<std::array<uint8_t, 4>> albedo_texels(position_texels.size(), {128, 128, 128, 255});
  for (size_t texel = 0; texel < position_texels.size(); ++texel) {
    const float across = ((static_cast<float>(texel % WIDTH) + 0.5f) / WIDTH * 2.f - 1.f) * HALF_VIEW[0];
    const float up = (1.f - (static_cast<float>(texel / WIDTH) + 0.5f) / HEIGHT * 2.f) * HALF_VIEW[1];
    constexpr float NEARER = (CAMERA_HEIGHT - FLAG_HEIGHT) / CAMERA_HEIGHT;
    const bool flag = across * NEARER > FLAG.left && across * NEARER < FLAG.right && up * NEARER > FLAG.low && up * NEARER < FLAG.high;
    const float scale = flag ? NEARER : 1.f;
    const float far_away = std::sqrt((across * across) + (up * up) + (CAMERA_HEIGHT * CAMERA_HEIGHT)) * scale;
    position_texels[texel] = {across * scale, flag ? FLAG_HEIGHT : 0.f, up * scale, far_away};
    if (flag) albedo_texels[texel] = FLAG_COLOUR;
  }
  if (skin_part) {
    // Along each pixel's way to the camera. Eight steps, then down again: NVIDIA's normal from the depth takes the side that runs straight on.
    constexpr float PIXEL = 2.f * HALF_VIEW[1] / HEIGHT;
    const Region region = RegionOf("steps", STEPPED, true);
    for (uint32_t y = region.y; y < region.y + region.height; ++y) {
      for (uint32_t x = region.x; x < region.x + region.width; ++x) {
        std::array<float, 4>& place = position_texels[(size_t{y} * WIDTH) + x];
        const float height = 0.002f + (0.1f * PIXEL * static_cast<float>((x - region.x) % 8));
        const float scale = (CAMERA_HEIGHT - height) / CAMERA_HEIGHT;
        place = {place[0] * scale, height, place[2] * scale, place[3] * scale};
      }
    }
  }
  const ComPtr<ID3D12Resource> positions = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const ComPtr<ID3D12Resource> albedo = texture(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM);
  const ComPtr<ID3D12Resource> sun = texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const ComPtr<ID3D12Resource> mask = texture(MASK, MASK, DXGI_FORMAT_R8G8_UNORM, 4);
  std::array<std::array<float, 4>, 16> sun_texels = {};
  sun_texels[0] = {TOWARD_SUN[0], TOWARD_SUN[1], TOWARD_SUN[2], 1.f};
  sun_texels[1] = {0.f, CAMERA_HEIGHT, 0.f, 1.f};
  const std::vector<uint8_t> mask_texels = FileOf(folder + "\\mask.bin");
  CHECK(mask_texels.size() == size_t{MASK} * MASK * 4 * 2);
  CHECK(fill(positions.Get(), position_texels.data(), 16) && fill(albedo.Get(), albedo_texels.data(), 4) && fill(sun.Get(), sun_texels.data(), 16) && fill(mask.Get(), mask_texels.data(), 2));
  const std::array<std::array<uint32_t, 4>, 2> record_words = {{{0u, 0u, 0u, 0u}, {0u, solids / 3u, RECORD_THIN << 16, 0u}}};
  const ComPtr<ID3D12Resource> records = upload(record_words.data(), sizeof(record_words));
  // S13's: the ground as a flag with holes.
  const std::array<std::array<uint32_t, 4>, 2> holes_words = {{{0u, 0u, (Product::RECORD_MASKED | RECORD_THIN | Product::RECORD_GRASS) << 16, 0u}, record_words[1]}};
  const ComPtr<ID3D12Resource> holes_records = upload(holes_words.data(), sizeof(holes_words));

  const std::vector<uint8_t> finish = FileOf(folder + "\\finish.cso");
  const std::vector<uint8_t> finish_fault = FileOf(folder + "\\finish_sheet_fault.cso");  // S11's
  const ComPtr<ID3D12Resource> sun_rays = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16_FLOAT);
  const ComPtr<ID3D12Resource> tint = texture(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM);
  const ComPtr<ID3D12Resource> visibility = texture(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM);
  int failures = 0;
  const auto say = [&](bool holds, const char* text) {
    std::printf("%s %s\n", holds ? "PASS" : "FAIL", text);
    failures += holds ? 0 : 1;
  };
  // The trace, the front and SIGMA with one another's textures.
  struct Chain {
    Pass trace;
    Pass front;
    Nrd12 sigma;
    ID3D12Resource* view_z = nullptr;
    ID3D12Resource* normals = nullptr;
    ID3D12Resource* penumbra = nullptr;
    ID3D12Resource* translucency = nullptr;
    bool finish_colour = true;
  };
  struct ClothWords {
    uint32_t path_flags = 0;
    bool finish_colour = false;
  };
  const auto words_with_paths = [&](bool fault) {
    const struct {
      uint32_t rt_flags = 0;
      uint32_t rt_scene_flags = dlaa_bridge::RT_SCENE_AO_GUIDES | dlaa_bridge::RT_SCENE_SUN_SHEETS;
      uint32_t rt_guides = 1;
    } shared;
    constexpr uint32_t version = dlaa_bridge::VERSION;
    constexpr bool tint_ = true;
    constexpr bool guide_albedo_ = true;
    constexpr bool guide_normals_ = true;
    const auto words = [](bool coloured, bool tint, bool tint_guides, bool sun_sheets) {
      return ClothWords{.path_flags = PATH_GUIDES | (tint ? PATH_TINT : 0u) | (tint_guides ? PATH_TINT_GUIDES : 0u) | (sun_sheets ? PATH_SUN_SHEETS : 0u), .finish_colour = coloured};
    };
    if (fault) {
#include "cloth_words_fault.inc"
      return words(coloured, tint, tint_guides, sun_sheets);
    }
#include "cloth_words.inc"
    return words(coloured, tint, tint_guides, sun_sheets);
  };
  // `guide_normals` null: a frame without guides.
  // `alone`: the words of a request with paths, whose cloth lets no sun straight through.
  const auto make_chain = [&](Chain* chain, const char* trace_name, const char* front_name, ID3D12Resource* guide_normals, bool sheets = false, bool planted_finish = false, const ClothWords* alone = nullptr,
                              ID3D12Resource* seen_cloth = nullptr, bool holes = false) {
    const std::vector<uint8_t>& last_pass = planted_finish ? finish_fault : finish;
    CHECK(make_pass(trace_name, &chain->trace) && make_pass(front_name, &chain->front));
    std::string error;
    if (!chain->sigma.Create(device.Get(), nrd::Denoiser::SIGMA_SHADOW_TRANSLUCENCY, 1, WIDTH, HEIGHT, last_pass.data(), last_pass.size(), &error)) {
      std::printf("FAIL setup: %s\n", error.c_str());
      return 2;
    }
    chain->view_z = chain->sigma.Add(nrd::ResourceType::IN_VIEWZ, DXGI_FORMAT_R32_FLOAT);
    chain->normals = chain->sigma.Add(nrd::ResourceType::IN_NORMAL_ROUGHNESS, DXGI_FORMAT_R10G10B10A2_UNORM);
    chain->penumbra = chain->sigma.Add(nrd::ResourceType::IN_PENUMBRA, DXGI_FORMAT_R16_FLOAT);
    chain->translucency = chain->sigma.Add(nrd::ResourceType::IN_TRANSLUCENCY, DXGI_FORMAT_R8G8B8A8_UNORM);
    CHECK(chain->view_z != nullptr && chain->normals != nullptr && chain->penumbra != nullptr && chain->translucency != nullptr
          && chain->sigma.Add(nrd::ResourceType::OUT_SHADOW_TRANSLUCENCY, DXGI_FORMAT_R8G8B8A8_UNORM) != nullptr
          && chain->sigma.Add(nrd::ResourceType::IN_MV, DXGI_FORMAT_R16G16_FLOAT, 1u << 16) != nullptr);  // no motion, as rt_d3d12.hpp's without the add-on's
    chain->sigma.fixed_frame_ms = Nrd12::STEADY_FRAME_MS;
    std::map<std::string, ID3D12Resource*> traced = {{"scene", tlas.Get()}, {"positions", positions.Get()}, {"sun", sun.Get()}, {"records", (holes ? holes_records : records).Get()}, {"guide_albedo", albedo.Get()},
                                                     {"guide_normals", guide_normals}, {"sun_blue_noise", mask.Get()}, {"sun_rays", sun_rays.Get()}, {"tint", tint.Get()}, {"visibility", visibility.Get()}};
    // The corners of a hit's triangle (rt_scene.hlsli TriangleCorners), where the pass reads them: the vertices, 36 bytes a triangle in the records' slots.
    if (D3D12_SHADER_INPUT_BIND_DESC bind = {}; SUCCEEDED(chain->trace.reflection->GetResourceBindingDescByName("position_pool", &bind))) {
      traced["position_pool"] = vertex_buffer.Get();
    }
    if (D3D12_SHADER_INPUT_BIND_DESC bind = {}; SUCCEEDED(chain->trace.reflection->GetResourceBindingDescByName("seen_cloth", &bind))) {
      traced["seen_cloth"] = seen_cloth;
    }
    CHECK(bind_pass(&chain->trace, traced));
    CHECK(bind_pass(&chain->front, {{"positions", positions.Get()}, {"sun", sun.Get()}, {"sun_rays", sun_rays.Get()}, {"tint", tint.Get()}, {"guide_normals", guide_normals},
                                    {"view_z", chain->view_z}, {"normal_roughness", chain->normals}, {"penumbra", chain->penumbra}, {"translucency", chain->translucency}}));
    const uint32_t path_flags = (alone != nullptr) ? alone->path_flags : (PATH_FLAGS | ((guide_normals != nullptr) ? PATH_GUIDES : 0u) | (sheets ? PATH_SUN_SHEETS : 0u));
    const uint32_t flags = (alone != nullptr) ? (FLAGS & ~CLOTH_LIGHT) : FLAGS;
    chain->finish_colour = alone == nullptr || alone->finish_colour;
    for (Pass* pass : {&chain->trace, &chain->front}) {
      set(pass, "Settings", "flags", &flags, 4);
      set(pass, "Settings", "width", &WIDTH, 4);
      set(pass, "Settings", "height", &HEIGHT, 4);
      set(pass, "Settings", "sun_cone", &SUN_CONE, 4);
      set(pass, "Paths", "view_projection", VIEW.data(), 64);
      set(pass, "Paths", "path_flags", &path_flags, 4);
    }
    constexpr uint32_t ONE = 1;
    set(&chain->trace, "Settings", "shadow_rays", &ONE, 4);
    return 0;
  };
  // A frame's rays and SIGMA's inputs, then its denoised picture.
  const auto trace_frame = [&](Chain* chain, uint32_t frame) {
    set(&chain->trace, "Settings", "frame", &frame, 4);
    chain->sigma.ToWritten(list.Get());
    return dispatch(&chain->trace, WIDTH, HEIGHT) && dispatch(&chain->front, WIDTH, HEIGHT);
  };
  const auto denoise_frame = [&](Chain* chain, uint32_t frame) {
    const nrd::SigmaSettings settings = twattila::NrdShadowSettings(60.f, TOWARD_SUN, chain->sigma.keeps_history);
    if (!chain->sigma.Run(list.Get(), 0, VIEW, {}, {}, frame, false, WIDTH, HEIGHT, 1.f, &settings, nullptr, false)) return false;
    chain->sigma.Finish(list.Get(), nrd::ResourceType::OUT_SHADOW_TRANSLUCENCY, nullptr, {}, visibility.Get(), DXGI_FORMAT_R8_UNORM, chain->finish_colour ? tint.Get() : nullptr, DXGI_FORMAT_R8G8B8A8_UNORM);
    return execute();
  };

  if (seen_part) {
    struct Thing {
      const char* name;
      Rect rect;
      float height;
      uint32_t flags;
      uint32_t picture;  // its row in the table of the hits' textures
      uint32_t mask;
      bool drawn = true;
    };
    constexpr Rect AWNING = {-6.f, -3.f, -3.f, 3.f};
    constexpr std::array<Thing, 6> THINGS = {{{"the ground", {-30.f, 30.f, -30.f, 30.f}, 0.f, 0u, 0u, 1u},
                                              {"an awning", AWNING, 3.f, RECORD_THIN, 1u, 3u},
                                              {"an awning whose picture is not there yet", {-2.5f, -1.5f, -3.f, 3.f}, 3.f, RECORD_THIN, 2u, 3u},
                                              {"a sail", {-1.f, 0.f, -3.f, 3.f}, 3.f, RECORD_THIN, 0u, 1u},
                                              {"a house over the awning", {-5.f, -3.f, 2.f, 3.f}, 3.5f, 0u, 0u, 1u},
                                              {"water over the awning", {-6.f, -3.f, -3.f, -1.5f}, 3.01f, 0u, 0u, 2u, false}}};
    constexpr uint32_t PICTURE = 64;
    std::vector<std::array<float, 3>> corners;
    std::vector<uint32_t> uvs;
    std::vector<std::array<uint32_t, 4>> words;
    for (const Thing& thing : THINGS) {
      words.push_back({static_cast<uint32_t>(uvs.size()), static_cast<uint32_t>(uvs.size() / 3), (thing.flags << 16) | thing.picture, 0u});
      for (const std::array<int, 2>& corner : {std::array{0, 0}, std::array{1, 0}, std::array{1, 1}, std::array{0, 0}, std::array{1, 1}, std::array{0, 1}}) {
        corners.push_back({corner[0] == 0 ? thing.rect.left : thing.rect.right, thing.height, corner[1] == 0 ? thing.rect.low : thing.rect.high});
        uvs.push_back((corner[0] == 0 ? 0u : 0x3C00u) | (corner[1] == 0 ? 0u : 0x3C000000u));
      }
    }
    const ComPtr<ID3D12Resource> corner_buffer = upload(corners.data(), corners.size() * 12);
    const ComPtr<ID3D12Resource> uv_pool = upload(uvs.data(), uvs.size() * 4);
    const ComPtr<ID3D12Resource> thing_records = upload(words.data(), words.size() * 16);
    const auto place = [&](uint32_t water_flags) {
      std::array<D3D12_RAYTRACING_INSTANCE_DESC, THINGS.size()> placed = {};
      for (uint32_t index = 0; index < THINGS.size(); ++index) {
        const D3D12_RAYTRACING_GEOMETRY_DESC geometry = {
            .Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES,
            .Flags = Product::GeometryFlags((index == 5) ? water_flags : THINGS[index].flags, false),
            .Triangles = {.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT, .VertexCount = 6, .VertexBuffer = {.StartAddress = corner_buffer->GetGPUVirtualAddress() + (index * 72), .StrideInBytes = 12}}};
        placed[index] = {.InstanceID = index, .InstanceMask = THINGS[index].mask,
                         .AccelerationStructure = build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
                                                         .pGeometryDescs = &geometry})};
        placed[index].Transform[0][0] = placed[index].Transform[1][1] = placed[index].Transform[2][2] = 1.f;
      }
      const ComPtr<ID3D12Resource> placed_buffer = upload(placed.data(), sizeof(placed));
      build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL, .NumDescs = static_cast<UINT>(placed.size()), .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
             .InstanceDescs = placed_buffer->GetGPUVirtualAddress()});
      return kept.back();
    };
    const ComPtr<ID3D12Resource> things_tlas = place(THINGS[5].flags);
    const ComPtr<ID3D12Resource> open_water_tlas = place(RECORD_THIN);
    std::vector<uint8_t> picture(size_t{PICTURE} * PICTURE);
    for (size_t texel = 0; texel < picture.size(); ++texel) picture[texel] = (texel % PICTURE < PICTURE / 2 && texel / PICTURE < PICTURE * 3 / 4) ? 255 : 0;
    const ComPtr<ID3D12Resource> cloth_picture = texture(PICTURE, PICTURE, DXGI_FORMAT_R8_UNORM);
    constexpr std::array<std::array<uint32_t, 4>, 3> TEXTURE_ROWS = {{{}, {0u, 0u, 1u, PICTURE | (PICTURE << 16)}, {}}};  // hit_textures.h HitTextureEntry
    const ComPtr<ID3D12Resource> texture_rows = upload(TEXTURE_ROWS.data(), sizeof(TEXTURE_ROWS));
    // The picture at a place of the awning as Direct3D 11.3 section 7.18.8 filters it (linear, wrapping, alpha_sampler), worked out here. So its
    // cloth has round corners, a fraction of a texel, as the game's own colour picture has.
    const auto cloth_share = [&](float x, float z) {
      const double across = (static_cast<double>(x - AWNING.left) / (AWNING.right - AWNING.left) * PICTURE) - 0.5;
      const double along = (static_cast<double>(z - AWNING.low) / (AWNING.high - AWNING.low) * PICTURE) - 0.5;
      const auto texel = [&](int step_x, int step_y) {
        const uint32_t column = static_cast<uint32_t>(static_cast<int>(std::floor(across)) + step_x) % PICTURE;
        const uint32_t row = static_cast<uint32_t>(static_cast<int>(std::floor(along)) + step_y) % PICTURE;
        return picture[(size_t{row} * PICTURE) + column] / 255.;
      };
      return std::lerp(std::lerp(texel(0, 0), texel(1, 0), across - std::floor(across)), std::lerp(texel(0, 1), texel(1, 1), across - std::floor(across)), along - std::floor(along));
    };
    // What the camera sees at each pixel, and what W1 says of it: 0, 1, or an edge.
    constexpr uint8_t EDGE = 2;
    constexpr double SHARE_MARGIN = 1. / 64.;  // the card filters with 8 bits; .75 mm of the awning
    constexpr float MARGIN = 0.01f;
    std::vector<uint8_t> right(position_texels.size());
    std::array<size_t, 2> under_plate = {};
    for (size_t texel = 0; texel < position_texels.size(); ++texel) {
      const float across = ((static_cast<float>(texel % WIDTH) + 0.5f) / WIDTH * 2.f - 1.f) * HALF_VIEW[0];
      const float up = (1.f - (static_cast<float>(texel / WIDTH) + 0.5f) / HEIGHT * 2.f) * HALF_VIEW[1];
      float shown = -1.f;
      for (size_t index = 0; index < THINGS.size(); ++index) {
        const Thing& thing = THINGS[index];
        const float scale = (CAMERA_HEIGHT - thing.height) / CAMERA_HEIGHT;
        const float x = across * scale;
        const float z = up * scale;
        const float inside = std::min({x - thing.rect.left, thing.rect.right - x, z - thing.rect.low, thing.rect.high - z});
        if (std::abs(inside) < MARGIN) right[texel] = EDGE;
        if (inside < 0.f || !thing.drawn || thing.height < shown) continue;
        shown = thing.height;
        position_texels[texel] = {x, thing.height, z, std::sqrt((across * across) + (up * up) + (CAMERA_HEIGHT * CAMERA_HEIGHT)) * scale};
        if (right[texel] == EDGE) continue;
        const double share = (index == 1) ? cloth_share(x, z) : 0.;
        right[texel] = (std::abs(share - 0.5) < SHARE_MARGIN) ? EDGE : ((share >= 0.5) ? 1 : 0);
        // The way to the camera leaves a strip under the plate's edges free.
        if (index == 1 && x > THINGS[5].rect.left + 0.05f && x < THINGS[5].rect.right - 0.05f && z > THINGS[5].rect.low + 0.05f && z < THINGS[5].rect.high - 0.05f) {
          ++under_plate[right[texel] == 1 ? 1 : 0];
        }
      }
    }
    CHECK(under_plate[1] > 50000);
    std::vector<std::array<uint32_t, 4>> light_texels(position_texels.size());
    for (size_t texel = 0; texel < light_texels.size(); ++texel) light_texels[texel] = {static_cast<uint32_t>(texel), 7u, 9u, static_cast<uint32_t>(texel % 4)};
    CHECK(fill(positions.Get(), position_texels.data(), 16) && fill(cloth_picture.Get(), picture.data(), 1));
    const ComPtr<ID3D12Resource> light_surface = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_UINT);
    read_back = buffer(uint64_t{WIDTH} * HEIGHT * 16, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
    struct Answers {
      std::array<size_t, 2> wrong = {};  // W1: 1 for 0, 0 for 1
      size_t light_wrong = 0;
      size_t left = 0;  // W3
    };
    const auto ask = [&](const char* name, Answers* answers, ID3D12Resource* scene) {
      Pass pass;
      const ComPtr<ID3D12Resource> seen_cloth = texture(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM);
      if (!make_pass(name, &pass)
          || !bind_pass(&pass, {{"scene", scene}, {"positions", positions.Get()}, {"sun", sun.Get()}, {"records", thing_records.Get()}, {"uv_pool", uv_pool.Get()},
                                {"hit_texture_table", texture_rows.Get()}, {"hit_texture_views", cloth_picture.Get()}, {"seen_cloth", seen_cloth.Get()}, {"light_surface", light_surface.Get()}})
          || !fill(light_surface.Get(), light_texels.data(), 16)) {
        return false;
      }
      set(&pass, "Settings", "width", &WIDTH, 4);
      set(&pass, "Settings", "height", &HEIGHT, 4);
      const auto run = [&](uint32_t work) {
        set(&pass, "Dispatch", "work", &work, 4);
        return dispatch(&pass, WIDTH, HEIGHT);
      };
      if (!run(1u) || !run(2u)) return false;
      const std::vector<uint8_t> said = read(seen_cloth.Get(), 1);
      const std::vector<uint8_t> light = read(light_surface.Get(), 16);
      if (said.empty() || light.empty() || !run(0u)) return false;
      const std::vector<uint8_t> after = read(seen_cloth.Get(), 1);
      for (size_t texel = 0; texel < right.size(); ++texel) {
        answers->left += (after[texel] != 0) ? 1 : 0;
        if (right[texel] == EDGE) continue;
        if (said[texel] != (right[texel] == 1 ? 255 : 0) && answers->wrong[right[texel]]++ < 2) {
          std::printf("%-12s wrong at %zu, %zu: x %.6f, z %.6f\n", name, texel % WIDTH, texel / WIDTH, position_texels[texel][0], position_texels[texel][2]);
        }
        std::array<uint32_t, 4> expected = light_texels[texel];
        if (right[texel] == 1 && expected[3] == 1) expected[3] |= 0x100u;  // LIGHT_SURFACE_SHEET
        answers->light_wrong += (std::memcmp(light.data() + (texel * 16), expected.data(), 16) != 0) ? 1 : 0;
      }
      std::printf("%-12s 1 where 0 is right: %zu pixels, 0 where 1 is right: %zu; the light surface wrong at %zu; left when nobody asks: %zu\n", name, answers->wrong[0], answers->wrong[1],
                  answers->light_wrong, answers->left);
      return true;
    };
    Answers now;
    Answers cull;
    Answers whole;
    Answers any;
    Answers skin;
    Answers turned;
    Answers open_water;
    ID3D12Resource* const things = things_tlas.Get();
    CHECK(ask("seen", &now, things) && ask("seen_cull", &cull, things) && ask("seen_whole", &whole, things) && ask("seen_any", &any, things)
          && ask("seen_skin", &skin, things) && ask("seen_turned", &turned, things) && ask("seen", &open_water, open_water_tlas.Get()));
    const size_t cloth = static_cast<size_t>(std::ranges::count(right, uint8_t{1}));
    std::printf("cloth at %zu pixels, %zu of them under the plate\n", cloth, under_plate[1]);
    say(cloth > 200000 && now.wrong == std::array<size_t, 2>{}, "W1 the cloth of an awning is found, and nothing else");
    say(cull.wrong[1] >= under_plate[1] && cull.wrong[1] > 50000, "W1 PLANTED FAULT opaque things are met too: seen, under the plate");
    say(open_water.wrong[1] >= under_plate[1] && open_water.wrong[1] > 50000, "W1 PLANTED FAULT water that is not opaque: seen, under it");
    say(whole.wrong[0] > 50000, "W1 PLANTED FAULT the picture is not asked: seen");
    say(any.wrong[0] > 50000, "W1 PLANTED FAULT the solids' bit is asked: seen");
    say(turned.wrong[0] > 50000 && turned.wrong[1] > 50000, "W1 PLANTED FAULT the picture read turned: seen");
    say(now.light_wrong == 0, "W2 the light surface has the sheet's bit there, under the game's own light model alone");
    say(skin.light_wrong > 50000, "W2 PLANTED FAULT every light model: seen");
    say(now.left == 0, "W3 nothing is left when nobody asks");
    std::printf("%s\n", (failures == 0) ? "ALL PASSED" : "SOME FAILED");
    return (failures == 0) ? 0 : 1;
  }

  if (skin_part) {
    struct Place {
      const char* name;
      Rect ground;
      float guide;  // the guides' fourth channel (material_id.hlsli): NRD's material and the light's bit
      bool faces_sun = false;
    };
    // The bodies' shadows on the ground, a pixel wider: their edges are 0.4 pixels soft.
    constexpr float SHIFT = BODY_HEIGHT * TOWARD_SUN[0] / TOWARD_SUN[1];
    constexpr float PIXEL = 2.f * HALF_VIEW[1] / HEIGHT;
    constexpr Rect IN_SHADOW = {BODY.left - SHIFT - PIXEL, BODY.right - SHIFT + PIXEL, BODY.low - PIXEL, BODY.high + PIXEL};
    constexpr Rect IN_SHADOW_RIGHT = {BODY_RIGHT.left - SHIFT - PIXEL, BODY_RIGHT.right - SHIFT + PIXEL, BODY_RIGHT.low - PIXEL, BODY_RIGHT.high + PIXEL};
    constexpr std::array<Place, 13> PLACES = {{{"a soldier's skin", {-6.5f, -2.5f, 2.6f, 3.6f}, GUIDE_LIT_BEHIND + 3.f},
                                              {"skin", {-6.5f, -2.5f, 1.2f, 2.2f}, GUIDE_LIT_BEHIND},
                                              {"a soldier's armour", {-6.5f, -2.5f, -0.2f, 0.8f}, NO_SHINE_MARK + 3.f},
                                              {"a solid", {-6.5f, -2.5f, -1.6f, -0.6f}, 0.f},
                                              {"a soldier's skin at the shadow's edge", {-2.2f, 1.2f, 1.35f, 2.5f}, GUIDE_LIT_BEHIND + 3.f},
                                              {"a soldier's skin that faces the sun", {-6.5f, -2.5f, -3.6f, -2.f}, GUIDE_LIT_BEHIND + 3.f, true},
                                              {"a soldier's skin without light in it", IN_SHADOW, 3.f},
                                              {"facing the sun, right and below", {-1.1f, 1.3f, -3.95f, -3.1f}, GUIDE_LIT_BEHIND + 3.f, true},
                                              {"without light in that", IN_SHADOW_RIGHT, 3.f},
                                              {"a solid with a highlight", {2.f, 6.f, 1.6f, 2.6f}, GUIDE_GLINT},
                                              {"a soldier's armour with a highlight", {2.f, 6.f, 2.8f, 3.8f}, GUIDE_GLINT + NO_SHINE_MARK + 3.f},
                                              {"a solid with a highlight, in steps", STEPPED, GUIDE_GLINT},
                                              {"cloth", {3.5f, 6.5f, -3.8f, -2.8f}, GUIDE_SHEET, true}}};
    constexpr size_t EDGE = 4;
    constexpr size_t AROUND = 5;
    constexpr size_t UNLIT = 6;
    constexpr size_t AROUND_RIGHT = 7;
    constexpr size_t UNLIT_RIGHT = 8;
    constexpr size_t GLINT = 9;
    constexpr size_t GLINT_ARMOUR = 10;
    constexpr size_t GLINT_STEPPED = 11;
    constexpr size_t CLOTH = 12;
    std::vector<uint8_t> place_of(position_texels.size(), static_cast<uint8_t>(PLACES.size()));
    for (size_t index = 0; index < PLACES.size(); ++index) {
      const Region region = RegionOf(PLACES[index].name, PLACES[index].ground, true);
      for (uint32_t y = region.y; y < region.y + region.height; ++y) std::fill_n(place_of.begin() + (size_t{y} * WIDTH) + region.x, region.width, static_cast<uint8_t>(index));
    }
    // The guides: each place's normal at N.L = -0.1 (`turned`), all else to the sun.
    const auto guides = [&](bool turned, bool skin_bit, bool all_skin, const std::array<float, 3>& toward_sun) {
      constexpr float N_L = -0.1f;
      const float beside = std::sqrt(1.f - (N_L * N_L));
      const std::array<float, 3> away = {(N_L * toward_sun[0]) - (beside * toward_sun[1]), (N_L * toward_sun[1]) + (beside * toward_sun[0]), 0.f};
      std::vector<std::array<uint16_t, 4>> texels(place_of.size());
      for (size_t texel = 0; texel < texels.size(); ++texel) {
        const bool placed = place_of[texel] < PLACES.size();
        const std::array<float, 3>& normal = (placed && turned && !PLACES[place_of[texel]].faces_sun) ? away : toward_sun;
        const float guide = (placed ? PLACES[place_of[texel]].guide : 0.f) + ((all_skin && (place_of[texel] == UNLIT || place_of[texel] == UNLIT_RIGHT)) ? GUIDE_LIT_BEHIND : 0.f);
        for (size_t channel = 0; channel < 3; ++channel) texels[texel][channel] = DirectX::PackedVector::XMConvertFloatToHalf(normal[channel]);
        texels[texel][3] = DirectX::PackedVector::XMConvertFloatToHalf(skin_bit ? guide : std::fmod(guide, GUIDE_LIT_BEHIND));
      }
      const ComPtr<ID3D12Resource> made = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT);
      return std::pair{made, fill(made.Get(), texels.data(), 8)};
    };
    struct Arm {
      const char* name;
      const char* trace;
      const char* front;
      bool turned;
      bool skin_bit;
      bool all_skin = false;
      std::array<float, 3> toward_sun = TOWARD_SUN;
      bool sheets = false;  // PATH_SUN_SHEETS
      bool planted_finish = false;
      bool alone = false;  // the words of a request with paths
      bool alone_fault = false;
      bool awning = false;  // rt_seen_cloth.hlsl's picture says cloth over the place SOLID
      bool holes = false;   // every surface a flag with holes
      std::vector<uint8_t> rays = {};
      std::vector<uint8_t> normals = {};
      std::vector<uint8_t> shown = {};
      std::vector<uint8_t> filter = {};  // after the finish
    };
    std::array<Arm, 24> arms = {{{"now", "trace", "front", true, true},
                                 {"no_bit", "trace", "front", true, false},
                                 {"to_the_sun", "trace", "front", false, true},
                                 {"trace_fault", "trace_skin_fault", "front", true, true},
                                 {"front_fault", "trace", "front_skin_fault", true, true},
                                 {"all_skin", "trace", "front", true, true, true},
                                 {"no_face", "trace_no_face", "front", true, true},
                                 {"under", "trace", "front", true, true, false, UNDER_GROUND},
                                 {"always_lit", "trace_always_lit", "front", true, true, false, UNDER_GROUND},
                                 {"low", "trace", "front", true, true, false, OVER_GROUND},
                                 {"depth_face", "trace_depth_normal", "front", true, true, false, OVER_GROUND},
                                 {"glint_8", "trace_glint_8", "front", true, true},
                                 {"touching", "trace", "front", true, true, false, TOUCHING_GROUND},
                                 {"no_disk", "trace_no_disk", "front", true, true, false, TOUCHING_GROUND},
                                 {"mark_fault", "trace_mark_fault", "front", true, true},
                                 {"cloth", "trace", "front", true, true, false, TOWARD_SUN, true},
                                 {"cloth_mark", "trace_sheet_fault", "front", true, true, false, TOWARD_SUN, true},
                                 {"cloth_finish", "trace", "front", true, true, false, TOWARD_SUN, true, true},
                                 {"paths", "trace", "front", true, true, false, TOWARD_SUN, true, false, true},
                                 {"paths_fault", "trace", "front", true, true, false, TOWARD_SUN, true, false, true, true},
                                 {"awning", "trace", "front", true, true, false, TOWARD_SUN, true, false, false, false, true},
                                 {"awning_fault", "trace_awning_fault", "front", true, true, false, TOWARD_SUN, true, false, false, false, true},
                                 {"holes", "trace", "front", true, true, false, TOWARD_SUN, false, false, false, false, false, true},
                                 {"holes_fault", "trace_holes_fault", "front", true, true, false, TOWARD_SUN, false, false, false, false, false, true}}};
    constexpr size_t SOLID = 3;
    std::vector<uint8_t> awning_texels(place_of.size());
    for (size_t texel = 0; texel < place_of.size(); ++texel) awning_texels[texel] = (place_of[texel] == SOLID) ? 255 : 0;
    const ComPtr<ID3D12Resource> seen_cloth = texture(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM);
    CHECK(fill(seen_cloth.Get(), awning_texels.data(), 1));
    for (Arm& arm : arms) {
      const auto [guide_normals, filled] = guides(arm.turned, arm.skin_bit, arm.all_skin, arm.toward_sun);
      sun_texels[0] = {arm.toward_sun[0], arm.toward_sun[1], arm.toward_sun[2], 1.f};
      CHECK(filled && fill(sun.Get(), sun_texels.data(), 16));
      CHECK(fill(tint.Get(), std::vector<uint8_t>(size_t{WIDTH} * HEIGHT * 4).data(), 4));  // no arm reads the filter of the one before
      Chain chain;
      const ClothWords words = words_with_paths(arm.alone_fault);
      if (make_chain(&chain, arm.trace, arm.front, guide_normals.Get(), arm.sheets, arm.planted_finish, arm.alone ? &words : nullptr, arm.awning ? seen_cloth.Get() : nullptr, arm.holes) != 0) return 2;
      for (uint32_t frame = 0; frame <= WARM_FRAMES; ++frame) CHECK(trace_frame(&chain, frame) && denoise_frame(&chain, frame));
      arm.rays = read(sun_rays.Get(), 4);
      arm.shown = read(visibility.Get(), 1);
      arm.filter = read(tint.Get(), 4);
      // SIGMA's input after its frame: the state Run left it in.
      CHECK(trace_frame(&chain, WARM_FRAMES + 1));
      arm.normals = read(chain.normals, 4, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
      CHECK(!arm.rays.empty() && !arm.shown.empty() && !arm.normals.empty() && !arm.filter.empty());
    }
    // The pixels of a place, and those of them that `is` holds for.
    const auto count = [&](size_t place, const auto& is) {
      std::array<size_t, 2> counts = {};
      for (size_t texel = 0; texel < place_of.size(); ++texel) {
        if (place_of[texel] != place) continue;
        ++counts[0];
        counts[1] += is(texel) ? 1 : 0;
      }
      return counts;
    };
    const auto ray_of = [](const Arm& arm, size_t texel) {
      std::array<uint16_t, 2> ray;
      std::memcpy(ray.data(), arm.rays.data() + (texel * 4), 4);
      return ray;
    };
    constexpr std::array<uint16_t, 2> FREE = {0x3C00, 0};  // (1, 0), halves
    constexpr std::array<uint16_t, 2> NO_RAY = {};
    const auto is_lit = [&](const Arm& arm) { return [&](size_t texel) { return ray_of(arm, texel) == FREE && arm.shown[texel] == 255; }; };
    const auto is_dark = [&](const Arm& arm) { return [&](size_t texel) { return ray_of(arm, texel) == NO_RAY && arm.shown[texel] == 0; }; };
    const auto same = [&](const std::vector<uint8_t>& left, const std::vector<uint8_t>& right) {
      return [&](size_t texel) { return std::memcmp(left.data() + (texel * 4), right.data() + (texel * 4), 4) == 0; };
    };
    const auto& [now, no_bit, to_the_sun, trace_fault, front_fault, every_skin, no_face, under, always_lit, low, depth_face, glint_8, touching, no_disk, mark_fault, cloth, cloth_mark, cloth_finish, paths, paths_fault, awning, awning_fault, holes, holes_fault] = arms;
    for (const Arm& arm : arms) {
      for (size_t place = 0; place < PLACES.size(); ++place) {
        std::printf("%-11s %-38s %zu pixels, lit %zu, without light %zu, SIGMA's normal as without the bit %zu\n", arm.name, PLACES[place].name, count(place, is_lit(arm))[0],
                    count(place, is_lit(arm))[1], count(place, is_dark(arm))[1], count(place, same(arm.normals, no_bit.normals))[1]);
      }
    }
    const auto all = [&](size_t place, const auto& is) {
      const std::array<size_t, 2> counts = count(place, is);
      return counts[0] > 100000 && counts[1] == counts[0];
    };
    const auto none = [&](size_t place, const auto& is) { return count(place, is)[1] == 0; };
    say(all(0, is_lit(now)) && all(1, is_lit(now)), "S1 skin turned from the sun gets its ray and is lit");
    say(none(0, is_lit(no_bit)) && none(1, is_lit(no_bit)), "S1 PLANTED FAULT the guides without the skin bit: seen");
    say(all(2, is_dark(now)) && all(3, is_dark(now)), "S2 armour and a solid turned from the sun get none");
    say(none(2, is_dark(trace_fault)), "S2 PLANTED FAULT the trace takes a soldier's armour for skin: seen");
    say(none(2, is_dark(glint_8)), "S2 PLANTED FAULT the trace takes what does not shine for a highlight without an end: seen");
    say(none(2, is_dark(mark_fault)), "S2 PLANTED FAULT the trace takes the mark of no shine for skin's: seen");
    const std::array<size_t, 2> edge_free = count(EDGE, [&](size_t texel) { return ray_of(arms[0], texel) == FREE; });
    std::printf("at the shadow's edge %zu of %zu rays free\n", edge_free[1], edge_free[0]);
    say(all(EDGE, same(now.rays, to_the_sun.rays)) && edge_free[1] > 10000 && edge_free[0] - edge_free[1] > 10000, "S3 skin at the shadow's edge has the rays of ground that faces the sun");
    say(now.normals == no_bit.normals, "S4 SIGMA's normals and materials do not know the skin bit");
    say(none(1, same(front_fault.normals, no_bit.normals)), "S4 PLANTED FAULT the front leaves the bit in: seen");
    say(all(2, same(now.rays, no_bit.rays)) && all(3, same(now.rays, no_bit.rays)) && all(PLACES.size(), same(now.rays, no_bit.rays)), "S5 all other pixels' rays are as before");
    const Region shadow = RegionOf("shadow", IN_SHADOW, true);
    const size_t edge_length = 2 * (size_t{shadow.width} + shadow.height);
    const std::array<size_t, 2> darker = count(AROUND, [&](size_t texel) { return every_skin.shown[texel] < 252; });  // over 1 % lost
    std::printf("around %zu pixels of the shadow's edge: with the bit on all skin %zu lit ones lose over 1 %%\n", edge_length, darker[1]);
    // What is left of 255 around a shadow in the fault's picture, printed; the value below 255 that most have.
    const auto most_left = [&](size_t place, const char* name) {
      std::array<size_t, 256> pixels = {};
      for (size_t texel = 0; texel < place_of.size(); ++texel) {
        if (place_of[texel] == place) ++pixels[every_skin.shown[texel]];
      }
      std::printf("%s, by what is left of 255:", name);
      for (size_t value = 0; value < pixels.size(); ++value) {
        if (pixels[value] != 0) std::printf(" %zu: %zu", value, pixels[value]);
      }
      std::printf("\n");
      return static_cast<int>(std::max_element(pixels.begin(), pixels.end() - 1) - pixels.begin());
    };
    const int left = most_left(AROUND, "left of the middle");
    const int right = most_left(AROUND_RIGHT, "right of and below the middle");
    const std::array<size_t, 2> dark_right = count(UNLIT_RIGHT, is_dark(now));
    say(all(AROUND, is_lit(now)) && all(UNLIT, is_dark(now)) && all(AROUND_RIGHT, is_lit(now)) && dark_right[0] > 10000 && dark_right[1] == dark_right[0],
        "S6 skin without light gets no ray and takes none from the skin around it");
    say(darker[1] >= edge_length / 2, "S6 PLANTED FAULT the bit on all skin: seen");
    say(std::abs(right - 249) <= 1, "S6 the fault takes what SIGMA's lines say where MirrorUv gives a place back as it was: 249 +- 1 of 255");
    say(std::abs(left - 249) <= 1, "S6 the same left of and above the middle: NRD's report 119 is cured, 249 +- 1 of 255");
    say(all(GLINT, is_lit(now)) && all(GLINT_ARMOUR, is_lit(now)), "S7 a highlight past the horizon keeps its ray where the face is turned to the sun");
    say(none(GLINT, is_lit(no_face)) && none(GLINT_ARMOUR, is_lit(no_face)), "S7 PLANTED FAULT the trace that does not ask for the face: seen");
    const auto no_ray = [&](const Arm& arm) { return [&](size_t texel) { return ray_of(arm, texel) == NO_RAY; }; };
    say(all(GLINT, no_ray(under)) && all(GLINT_ARMOUR, no_ray(under)) && all(2, no_ray(under)) && all(3, no_ray(under)), "S8 it gets none where the face is turned away too");
    say(none(0, no_ray(under)) && none(1, no_ray(under)), "S8 skin keeps its ray there");
    say(none(GLINT, no_ray(always_lit)) && none(GLINT_ARMOUR, no_ray(always_lit)), "S8 PLANTED FAULT the glint taken for GUIDE_LIT_BEHIND: seen");
    say(all(GLINT_STEPPED, is_lit(low)), "S9 a highlight on a triangle turned to the sun keeps its ray where the depth's normal is turned away");
    say(all(GLINT_STEPPED, no_ray(depth_face)), "S9 PLANTED FAULT the trace that asks the depth's normal: seen");
    say(none(GLINT, no_ray(touching)) && none(GLINT_ARMOUR, no_ray(touching)), "S10 it keeps its ray while a part of the sun's disk is over its triangle");
    say(all(GLINT, no_ray(no_disk)) && all(GLINT_ARMOUR, no_ray(no_disk)), "S10 PLANTED FAULT the limit at the disk's middle: seen");
    // The pixels whose alpha is not THIN_TRANSMITTANCE's on cloth, 0 beside it.
    const auto alphas_wrong = [&](const Arm& arm, uint8_t on_cloth) {
      size_t wrong = 0;
      for (size_t texel = 0; texel < place_of.size(); ++texel) {
        wrong += (arm.filter[(texel * 4) + 3] == ((place_of[texel] == CLOTH || (arm.awning && place_of[texel] == SOLID)) ? on_cloth : 0)) ? 0 : 1;
      }
      return wrong;
    };
    std::printf("the filter's alpha wrong: %zu pixels, without the flag %zu; the planted mark %zu, the planted finish %zu\n", alphas_wrong(cloth, 89), alphas_wrong(now, 0), alphas_wrong(cloth_mark, 89),
                alphas_wrong(cloth_finish, 89));
    say(count(CLOTH, is_lit(cloth))[0] > 100000 && alphas_wrong(cloth, 89) == 0 && alphas_wrong(now, 0) == 0 && cloth.rays == now.rays && cloth.shown == now.shown,
        "S11 the filter's alpha has cloth's share after the finish too, 0 beside cloth, and nothing else changes");
    say(alphas_wrong(cloth_mark, 89) > 100000, "S11 PLANTED FAULT the trace that takes another mark for cloth's: seen");
    say(alphas_wrong(cloth_finish, 89) > 100000, "S11 PLANTED FAULT the finish that writes its own 1: seen");
    // The ground in the flag's shadow, well inside it; with Coloured Shadows part of it lies in the board's too.
    const Region behind = RegionOf("behind the flag", {-1.f, 0.6f, -2.6f, -0.6f}, true);
    size_t ground = 0;
    size_t lit_with_paths = 0;
    size_t lit_without = 0;
    size_t coloured = 0;
    for (uint32_t y = behind.y; y < behind.y + behind.height; ++y) {
      for (uint32_t x = behind.x; x < behind.x + behind.width; ++x) {
        const size_t texel = (size_t{y} * WIDTH) + x;
        if (place_of[texel] < PLACES.size()) continue;
        ++ground;
        lit_with_paths += (paths.shown[texel] != 0) ? 1 : 0;
        lit_without += (cloth.shown[texel] != 0) ? 1 : 0;
      }
    }
    for (size_t texel = 0; texel < place_of.size(); ++texel) coloured += (paths.filter[texel * 4] != 0 || paths.filter[(texel * 4) + 1] != 0 || paths.filter[(texel * 4) + 2] != 0) ? 1 : 0;
    std::printf("with paths: alpha wrong %zu pixels, the filter coloured at %zu; behind the flag %zu of %zu ground pixels lit (with Coloured Shadows %zu); the planted words: alpha wrong %zu\n", alphas_wrong(paths, 89), coloured, lit_with_paths, ground,
                lit_without, alphas_wrong(paths_fault, 89));
    say(alphas_wrong(paths, 89) == 0 && coloured == 0 && ground > 100000 && lit_with_paths == 0 && lit_without > 100000, "S11 with paths: cloth's share, no colour, and no straight sun behind the flag");
    say(alphas_wrong(paths_fault, 89) > 100000, "S11 PLANTED FAULT the filter made for Coloured Shadows alone: seen");
    say(alphas_wrong(awning, 89) == 0 && awning.rays == cloth.rays, "S12 an awning found by the ray has cloth's share too");
    say(alphas_wrong(awning_fault, 89) > 100000, "S12 PLANTED FAULT the trace that asks the draw's mark alone: seen");
    say(all(2, is_lit(holes)) && all(SOLID, is_lit(holes)), "S13 a flag with holes keeps its ray where its normal is turned from the sun");
    say(all(2, is_dark(holes_fault)) && all(SOLID, is_dark(holes_fault)), "S13 PLANTED FAULT the bit of what the game does not cull taken for a solid's: seen");
    std::printf("%s\n", (failures == 0) ? "ALL PASSED" : "SOME FAILED");
    return (failures == 0) ? 0 : 1;
  }

  // The exact light in a region, the sun's disk `cone` wide (the tangent of its angular radius).
  Pass truth;
  CHECK(make_pass("truth", &truth));
  const ComPtr<ID3D12Resource> exact = texture(512, 512, DXGI_FORMAT_R32G32B32A32_FLOAT);
  CHECK(bind_pass(&truth, {{"scene", truth_tlas.Get()}, {"expected", exact.Get()}}));
  constexpr std::array<float, 2> PICTURE_SIZE = {WIDTH, HEIGHT};
  set(&truth, "Truth", "toward_sun", TOWARD_SUN.data(), 12);
  set(&truth, "Truth", "flag_light", FLAG_LIGHT.data(), 12);
  set(&truth, "Truth", "picture", PICTURE_SIZE.data(), 8);
  set(&truth, "Truth", "half_view", HALF_VIEW.data(), 8);
  const auto find_truth = [&](Region* region, float cone) {
    if (region->width > 512 || region->height > 512) return false;
    const std::array<uint32_t, 2> corner = {region->x, region->y};
    const std::array<uint32_t, 2> size = {region->width, region->height};
    set(&truth, "Truth", "cone", &cone, 4);
    set(&truth, "Truth", "corner", corner.data(), 8);
    set(&truth, "Truth", "size", size.data(), 8);
    if (!dispatch(&truth, region->width, region->height)) return false;
    const std::vector<uint8_t> texels = read(exact.Get(), 16);
    region->truth.clear();
    for (uint32_t y = 0; y < region->height && !texels.empty(); ++y) {
      const auto* row = reinterpret_cast<const std::array<float, 4>*>(texels.data()) + (size_t{y} * 512);
      region->truth.insert(region->truth.end(), row, row + region->width);
    }
    return !texels.empty();
  };

  if (built_in_part) {
    // T2, by NRD itself: no picture.
    const auto passes_of = [&](bool history) {
      const nrd::DenoiserDesc denoiser = {.identifier = 0, .denoiser = nrd::Denoiser::SIGMA_SHADOW_TRANSLUCENCY};
      const nrd::InstanceCreationDesc creation = {.denoisers = &denoiser, .denoisersNum = 1};
      nrd::Instance* instance = nullptr;
      if (nrd::CreateInstance(creation, instance) != nrd::Result::SUCCESS) return 0u;
      const nrd::SigmaSettings settings = twattila::NrdShadowSettings(60.f, TOWARD_SUN, history);
      const nrd::DispatchDesc* dispatches = nullptr;
      uint32_t count = 0;
      twattila::NrdView last = {};
      for (uint32_t frame = 0; frame < 3; ++frame) {
        nrd::CommonSettings common = {};
        twattila::NrdView view = {};
        twattila::NrdCamera(VIEW, {}, {}, WIDTH, HEIGHT, (frame == 0) ? nullptr : &last, &view, &common);
        twattila::NrdCommon({.textures = {WIDTH, HEIGHT}, .rect = {WIDTH, HEIGHT}, .last_rect = {WIDTH, HEIGHT}, .index = frame, .since_reset = frame, .fixed_ms = Nrd12::STEADY_FRAME_MS}, &common);
        last = view;
        if (nrd::SetCommonSettings(*instance, common) != nrd::Result::SUCCESS || nrd::SetDenoiserSettings(*instance, denoiser.identifier, &settings) != nrd::Result::SUCCESS
            || nrd::GetComputeDispatches(*instance, &denoiser.identifier, 1, dispatches, count) != nrd::Result::SUCCESS) {
          count = 0;
        }
      }
      nrd::DestroyInstance(*instance);
      return count;
    };
    const std::array<uint32_t, 2> passes = {passes_of(false), passes_of(true)};
    std::printf("SIGMA's passes: %u without history, %u with it\n", passes[0], passes[1]);
    say(passes[0] == 4, "T2 without history no Copy and no Temporal Stabilization");
    say(passes[1] == 6, "T2 PLANTED FAULT the history left on: seen");

    std::array<Region, 2> edges = {RegionOf("middle", {-1.2f, 0.2f, BOARD.high - 0.25f, BOARD.high + 0.25f}, false),
                                   RegionOf("corner", {5.7f, 6.9f, CORNER_BOARD.low - 0.25f, CORNER_BOARD.low + 0.25f}, false)};
    constexpr float PIXEL = 2.f * HALF_VIEW[1] / HEIGHT;
    const auto cone_of = [](float half_width) { return half_width * PIXEL * TOWARD_SUN[1] / BOARD_HEIGHT; };  // the shadow's edge, half its soft part in pixels
    // Guides of one normal over the whole picture.
    const auto guides_of = [&](const std::array<float, 3>& normal) {
      const std::array<uint16_t, 4> texel = {DirectX::PackedVector::XMConvertFloatToHalf(normal[0]), DirectX::PackedVector::XMConvertFloatToHalf(normal[1]),
                                             DirectX::PackedVector::XMConvertFloatToHalf(normal[2]), 0};
      ComPtr<ID3D12Resource> made = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT);
      if (!fill(made.Get(), std::vector<std::array<uint16_t, 4>>(position_texels.size(), texel).data(), 8)) made.Reset();
      return made;
    };
    const ComPtr<ID3D12Resource> guides_up = guides_of({0.f, 1.f, 0.f});
    const ComPtr<ID3D12Resource> guides_away = guides_of({-0.8f, 0.f, 0.6f});
    CHECK(guides_up != nullptr && guides_away != nullptr);

    struct Soft {
      const char* name;
      bool history;
      bool still;
    };
    constexpr std::array<Soft, 3> SOFT = {{{"history", true, false}, {"turn", false, false}, {"still", false, true}}};
    struct Measured {
      double largest = 0.0;  // of |a column's mean - the exact one's|
      double error = 0.0;    // root mean square, a pixel in a frame, where the exact light lies between 0.02 and 0.98
      double change = 0.0;   // the same of what a pixel changes from frame to frame
      double width = 0.0;    // from 10 to 90 % light, by the exact edge's
    };
    // `strip`: 0 the ground, else strips so many pixels wide down the picture, 16 apart, sky between them.
    const auto measure = [&](const Soft& soft, float cone, float traced_cone, uint32_t strip, std::array<Measured, 2>* measured) {
      for (Region& edge : edges) CHECK(find_truth(&edge, cone));
      Chain chain;
      if (make_chain(&chain, "trace", "front", (strip != 0) ? guides_up.Get() : nullptr) != 0) return 2;
      if (strip != 0) {
        std::vector<std::array<float, 4>> strips = position_texels;
        for (size_t texel = 0; texel < strips.size(); ++texel) {
          if ((texel % WIDTH) % 16 >= strip) strips[texel] = {};
        }
        CHECK(fill(positions.Get(), strips.data(), 16));
      }
      chain.sigma.keeps_history = soft.history;
      const uint32_t flags = FLAGS | (soft.still ? SUN_NOISE_STILL : 0u);
      for (Pass* pass : {&chain.trace, &chain.front}) {
        set(pass, "Settings", "flags", &flags, 4);
        set(pass, "Settings", "sun_cone", &traced_cone, 4);
      }
      constexpr uint32_t SHOWN_FRAMES = 32;  // 8 rounds of the 4 patterns
      std::array<std::vector<double>, 2> profiles;
      std::array<std::vector<uint8_t>, 2> last;
      std::array<std::array<double, 4>, 2> squares = {};  // error, its count, change, its count
      const auto shows = [&](uint32_t x) { return strip == 0 || x % 16 < strip; };
      for (size_t index = 0; index < edges.size(); ++index) profiles[index].resize(edges[index].height);
      for (uint32_t frame = 0; frame < WARM_FRAMES + SHOWN_FRAMES; ++frame) {
        CHECK(trace_frame(&chain, frame) && denoise_frame(&chain, frame));
        if (frame < WARM_FRAMES) continue;
        const std::vector<uint8_t> shown = read(visibility.Get(), 1);
        CHECK(!shown.empty());
        for (size_t index = 0; index < edges.size(); ++index) {
          const Region& edge = edges[index];
          std::vector<uint8_t> now(edge.truth.size());
          for (uint32_t y = 0; y < edge.height; ++y) {
            for (uint32_t x = 0; x < edge.width; ++x) {
              if (!shows(edge.x + x)) continue;
              const size_t own = (size_t{y} * edge.width) + x;
              now[own] = shown[((size_t{edge.y} + y) * WIDTH) + edge.x + x];
              const double apart = (now[own] / 255.0) - edge.truth[own][0];
              profiles[index][y] += apart;
              if (edge.truth[own][0] < 0.02f || edge.truth[own][0] > 0.98f) continue;
              squares[index][0] += apart * apart;
              squares[index][1] += 1.0;
              if (last[index].empty()) continue;
              const double change = (now[own] - last[index][own]) / 255.0;
              squares[index][2] += change * change;
              squares[index][3] += 1.0;
            }
          }
          last[index] = std::move(now);
        }
      }
      if (strip != 0) CHECK(fill(positions.Get(), position_texels.data(), 16));
      for (size_t index = 0; index < edges.size(); ++index) {
        const Region& edge = edges[index];
        uint32_t columns = 0;
        for (uint32_t x = 0; x < edge.width; ++x) columns += shows(edge.x + x) ? 1 : 0;
        std::array<std::vector<double>, 2> lines;  // the exact light along the edge's profile, the shown one
        for (uint32_t y = 0; y < edge.height; ++y) {
          double line = 0.0;
          for (uint32_t x = 0; x < edge.width; ++x) line += shows(edge.x + x) ? edge.truth[(size_t{y} * edge.width) + x][0] : 0.0;
          lines[0].push_back(line / columns);
          lines[1].push_back(lines[0].back() + (profiles[index][y] / (static_cast<double>(columns) * SHOWN_FRAMES)));
          (*measured)[index].largest = std::max((*measured)[index].largest, std::abs(lines[1].back() - lines[0].back()));
        }
        const auto width_of = [](std::vector<double> line) {
          if (line.front() < line.back()) std::ranges::reverse(line);  // from the light into the shadow
          for (size_t at = 1; at < line.size(); ++at) line[at] = std::min(line[at], line[at - 1]);
          const auto place_of = [&](double light) {
            const size_t behind = std::ranges::find_if(line, [&](double value) { return value <= light; }) - line.begin();
            if (behind == 0 || behind == line.size()) return -1000.0;  // no such edge
            return static_cast<double>(behind) - ((light - line[behind]) / (line[behind - 1] - line[behind]));
          };
          return place_of(0.1) - place_of(0.9);
        };
        CHECK(squares[index][1] > 0.0 && squares[index][3] > 0.0);
        (*measured)[index].error = std::sqrt(squares[index][0] / squares[index][1]);
        (*measured)[index].change = std::sqrt(squares[index][2] / squares[index][3]);
        (*measured)[index].width = width_of(lines[1]) / width_of(lines[0]);
      }
      return 0;
    };
    const auto tell = [&](const char* what, float half_width, const char* arm, const std::array<Measured, 2>& measured) {
      for (size_t index = 0; index < edges.size(); ++index) {
        std::printf("%-6s half width %4.1f pixels, %-7s %s: largest error of a column's mean %.4f; a pixel in a frame: error %4.1f %%, change %4.1f %%; 10 to 90 %% %5.1f %% of the exact way\n", what,
                    half_width, arm, edges[index].name, measured[index].largest, 100.0 * measured[index].error, 100.0 * measured[index].change, 100.0 * measured[index].width);
      }
    };

    const float own_half_width = SUN_CONE / cone_of(1.f);
    std::array<std::array<Measured, 2>, 3> sun = {};
    for (size_t arm = 0; arm < SOFT.size(); ++arm) {
      if (measure(SOFT[arm], SUN_CONE, SUN_CONE, 0, &sun[arm]) != 0) return 2;
      tell("T3", own_half_width, SOFT[arm].name, sun[arm]);
    }
    for (size_t arm = 1; arm < SOFT.size(); ++arm) {
      say(sun[arm][0].largest <= (sun[0][0].largest * 1.25) + 0.01 && sun[arm][1].largest <= (sun[0][1].largest * 1.25) + 0.01, (arm == 1) ? "T3 the edge by the noise in turn" : "T3 the edge by the still noise");
    }
    constexpr float PIXEL_FLOOR = 0.0005902f / 0.0010001425f;
    const auto right_width = [](const std::array<Measured, 2>& measured) {
      return std::ranges::all_of(measured, [](const Measured& edge) { return edge.width >= 0.9 && edge.width <= 1.15; });
    };
    bool widths_hold = true;
    bool floors_seen = true;
    for (const float half_width : {1.f, 2.f, 4.f, 16.f, 32.f}) {
      for (const Soft& soft : SOFT) {
        std::array<Measured, 2> measured = {};
        if (measure(soft, cone_of(half_width), cone_of(half_width), 0, &measured) != 0) return 2;
        tell("edge", half_width, soft.name, measured);
        if (half_width < 16.f || soft.history) continue;
        widths_hold = widths_hold && right_width(measured);
        measured = {};
        if (measure(soft, cone_of(half_width), cone_of(half_width) * PIXEL_FLOOR, 0, &measured) != 0) return 2;
        tell("floor", half_width, soft.name, measured);
        floors_seen = floors_seen && std::ranges::all_of(measured, [](const Measured& edge) { return edge.width < 0.9; });
      }
    }
    say(widths_hold, "T4 the soft edge is as wide as the sun makes it");
    say(floors_seen, "T4 PLANTED FAULT a pixel taken off the sun's cone: seen");
    for (const uint32_t strip : {1u, 2u, 3u}) {
      for (const Soft& soft : SOFT) {
        std::array<Measured, 2> measured = {};
        if (measure(soft, cone_of(8.f), cone_of(8.f), strip, &measured) != 0) return 2;
        tell(std::format("rope {}", strip).c_str(), 8.f, soft.name, measured);
      }
    }

    // T6: the ground (the flag is cloth, which the sun shines through).
    std::array<size_t, 2> not_dark = {};
    size_t ground = 0;
    for (size_t arm = 0; arm < 2; ++arm) {
      Chain chain;
      if (make_chain(&chain, "trace", "front", guides_away.Get()) != 0) return 2;
      if (arm == 1) {
        for (Pass* pass : {&chain.trace, &chain.front}) set(pass, "Paths", "path_flags", &PATH_FLAGS, 4);
      }
      CHECK(trace_frame(&chain, 0));
      const std::vector<uint8_t> distances = read(chain.penumbra, 2, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
      CHECK(!distances.empty());
      for (size_t texel = 0; texel < position_texels.size(); ++texel) {
        if (position_texels[texel][1] > 0.f) continue;
        uint16_t distance = 0;
        std::memcpy(&distance, distances.data() + (texel * 2), 2);
        ground += (arm == 0) ? 1 : 0;
        not_dark[arm] += (distance != 0) ? 1 : 0;
      }
    }
    std::printf("turned from the sun: %zu of %zu pixels with a penumbra, %zu without the guides\n", not_dark[0], ground, not_dark[1]);
    say(ground > 1000000 && not_dark[0] == 0, "T6 ground turned from the sun has penumbra 0");
    say(not_dark[1] == ground, "T6 PLANTED FAULT the guides dropped: seen");
    std::printf("%s\n", (failures == 0) ? "ALL PASSED" : "SOME FAILED");
    return (failures == 0) ? 0 : 1;
  }

  // The shadows' edges on the ground, by how far the sun's slope moves each.
  constexpr float SLOPE = TOWARD_SUN[0] / TOWARD_SUN[1];
  constexpr float FLAG_EDGE = FLAG.left - (FLAG_HEIGHT * SLOPE);
  std::array<Region, 4> regions = {
      RegionOf("FLAG", {FLAG_EDGE - 0.12f, FLAG_EDGE + 0.12f, -2.7f, -1.4f}, true),
      RegionOf("BEHIND", {-1.f, 0.2f, BOARD.low - 0.25f, BOARD.low + 0.25f}, false),
      RegionOf("OPEN", {-1.2f, 0.2f, BOARD.high - 0.25f, BOARD.high + 0.25f}, false),
      RegionOf("PICTURE", {FLAG_EDGE - 0.75f, FLAG_EDGE + 0.75f, BOARD.low - 0.42f, BOARD.low + 0.42f}, false),
  };
  for (Region& region : regions) CHECK(find_truth(&region, SUN_CONE));

  // An arm's profiles and noise in each region.
  struct Measured {
    double largest = 0.0;       // of |a column's mean - the truth's|, any channel
    double raw_largest = 0.0;   // the rays' own
    double error = 0.0;         // root mean square, a pixel in a frame, where the truth lies between its ends
    double raw_error = 0.0;
    double flicker = 0.0;
  };
  struct Arm {
    const char* name;
    const char* trace;
    const char* front;
    uint32_t judged_frames = JUDGED_FRAMES;
    size_t wrong = 0;         // pixels, by C1's rule
    size_t wrong_sample = 0;  // by NRD-Sample's
    std::array<Measured, 3> measured = {};
  };
  std::array<Arm, 4> arms = {{{"now", "trace", "front"}, {"lit", "trace_lit", "front"}, {"white", "trace_white", "front", 256}, {"twice", "trace_cloth_twice", "front"}}};
  using Light = std::function<std::array<float, 3>(size_t)>;
  const auto picture = [&](const std::string& name, const Light& light) {
    if (pictures.empty()) return;
    const Region& region = regions[3];
    std::ofstream file(pictures + "\\" + name + ".ppm", std::ios::binary);
    file << "P6\n" << region.width << " " << region.height << "\n255\n";
    for (uint32_t y = 0; y < region.height; ++y) {
      for (uint32_t x = 0; x < region.width; ++x) {
        for (const float value : light((size_t{y} * region.width) + x)) file.put(static_cast<char>(static_cast<uint8_t>(std::lround(std::pow(std::clamp(value, 0.f, 1.f), 1.f / 2.2f) * 255.f))));
      }
    }
  };
  picture("truth", [&](size_t texel) { return std::array<float, 3>{regions[3].truth[texel][0], regions[3].truth[texel][1], regions[3].truth[texel][2]}; });
  for (Arm& arm : arms) {
    Chain chain;
    if (make_chain(&chain, arm.trace, arm.front, nullptr) != 0) return 2;
    // Sums by region: a column's three channels, denoised and raw; the squares.
    std::array<std::vector<std::array<double, 6>>, 3> profiles;
    for (size_t index = 0; index < 3; ++index) profiles[index].resize(regions[index].across_x ? regions[index].width : regions[index].height);
    std::array<std::array<double, 5>, 3> squares = {};  // error, raw error, their count, flicker, its count
    std::array<std::vector<std::array<float, 3>>, 3> last;
    for (uint32_t frame = 0; frame < WARM_FRAMES + arm.judged_frames; ++frame) {
      CHECK(trace_frame(&chain, frame));
      const bool judged = frame >= WARM_FRAMES;
      std::vector<uint8_t> given;
      if (judged) given = read(chain.translucency, 4, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
      if (frame == WARM_FRAMES) {
        const std::vector<uint8_t> distances = read(chain.penumbra, 2, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        const std::vector<uint8_t> rays = read(sun_rays.Get(), 4);
        CHECK(!distances.empty() && !rays.empty() && !given.empty());
        for (size_t texel = 0; texel < position_texels.size(); ++texel) {
          std::array<uint16_t, 2> ray;
          uint16_t half = 0;
          std::memcpy(ray.data(), rays.data() + (texel * 4), 4);
          std::memcpy(&half, distances.data() + (texel * 2), 2);
          const float packed = DirectX::PackedVector::XMConvertHalfToFloat(half);
          const float light = DirectX::PackedVector::XMConvertHalfToFloat(ray[0]);
          const std::array<float, 4>& place = position_texels[texel];
          const bool as_lit = packed >= FP16_MAX && given[texel * 4] == 255;
          const auto is_of = [&](float height) {
            return std::abs(packed / ((height - place[1]) / TOWARD_SUN[1] * SUN_CONE * 0.5f) - 1.f) <= 0.015f && given[texel * 4] == 0;
          };
          // How far inside the flag's shadow the pixel lies (metres, below 0 outside); the penumbra reaches 0.041 to each side.
          constexpr float PENUMBRA = 0.05f;
          const float inside = (place[1] > 0.f) ? -1.f : std::min({place[0] - FLAG_EDGE, FLAG_EDGE + (FLAG.right - FLAG.left) - place[0], place[2] - FLAG.low, FLAG.high - place[2]});
          const bool first_met = (inside > PENUMBRA) ? is_of(FLAG_HEIGHT) : ((inside < -PENUMBRA) ? is_of(BOARD_HEIGHT) : (is_of(FLAG_HEIGHT) || is_of(BOARD_HEIGHT)));
          arm.wrong += ((light > 0.999f) ? as_lit : ((light > 0.f) ? is_of(FLAG_HEIGHT) : first_met)) ? 0 : 1;
          arm.wrong_sample += ((light > 0.f) ? as_lit : is_of(BOARD_HEIGHT)) ? 0 : 1;
        }
      }
      CHECK(denoise_frame(&chain, frame));
      if (!judged) continue;
      const std::vector<uint8_t> shown = read(visibility.Get(), 1);
      const std::vector<uint8_t> filter = read(tint.Get(), 4);
      CHECK(!shown.empty() && !filter.empty());
      const auto denoised_at = [&](size_t texel, size_t channel) { return (shown[texel] / 255.f) * (1.f - (filter[(texel * 4) + channel] / 255.f)); };
      const auto raw_at = [&](size_t texel, size_t channel) { return given[(texel * 4) + 1 + channel] / 255.f; };
      for (size_t index = 0; index < 3; ++index) {
        const Region& region = regions[index];
        std::vector<std::array<float, 3>> now(region.truth.size());
        for (uint32_t y = 0; y < region.height; ++y) {
          for (uint32_t x = 0; x < region.width; ++x) {
            const size_t texel = ((size_t{region.y} + y) * WIDTH) + region.x + x;
            const size_t own = (size_t{y} * region.width) + x;
            const std::array<float, 4>& truth = region.truth[own];
            const float dark = (index == 0) ? FLAG_LIGHT[2] : 0.f;
            const float bright = (index == 1) ? FLAG_LIGHT[2] : 1.f;
            const bool between = truth[2] > dark + 0.02f * (bright - dark) && truth[2] < bright - 0.02f * (bright - dark);
            for (size_t channel = 0; channel < 3; ++channel) {
              const float value = denoised_at(texel, channel);
              const float raw = raw_at(texel, channel);
              now[own][channel] = value;
              std::array<double, 6>& column = profiles[index][region.across_x ? x : y];
              column[channel] += value - truth[channel];
              column[3 + channel] += raw - truth[channel];
              if (!between) continue;
              squares[index][0] += (value - truth[channel]) * (value - truth[channel]);
              squares[index][1] += (raw - truth[channel]) * (raw - truth[channel]);
              squares[index][2] += 1.0;
              if (last[index].empty()) continue;
              squares[index][3] += (value - last[index][own][channel]) * (value - last[index][own][channel]);
              squares[index][4] += 1.0;
            }
          }
        }
        last[index] = std::move(now);
      }
      if (frame + 1 == WARM_FRAMES + arm.judged_frames) {
        const Region& region = regions[3];
        const auto in_picture = [&](size_t own) { return ((region.y + (own / region.width)) * WIDTH) + region.x + (own % region.width); };
        picture(arm.name, [&](size_t own) { return std::array<float, 3>{denoised_at(in_picture(own), 0), denoised_at(in_picture(own), 1), denoised_at(in_picture(own), 2)}; });
        if (&arm == &arms[0]) picture("raw", [&](size_t own) { return std::array<float, 3>{raw_at(in_picture(own), 0), raw_at(in_picture(own), 1), raw_at(in_picture(own), 2)}; });
      }
    }
    for (size_t index = 0; index < 3; ++index) {
      Measured& measured = arm.measured[index];
      const double rows = static_cast<double>(arm.judged_frames) * (regions[index].across_x ? regions[index].height : regions[index].width);
      for (const std::array<double, 6>& column : profiles[index]) {
        for (size_t channel = 0; channel < 3; ++channel) {
          measured.largest = std::max(measured.largest, std::abs(column[channel] / rows));
          measured.raw_largest = std::max(measured.raw_largest, std::abs(column[3 + channel] / rows));
        }
      }
      CHECK(squares[index][2] > 0.0 && squares[index][4] > 0.0);
      measured.error = std::sqrt(squares[index][0] / squares[index][2]);
      measured.raw_error = std::sqrt(squares[index][1] / squares[index][2]);
      measured.flicker = std::sqrt(squares[index][3] / squares[index][4]);
      std::printf("%-6s %-6s largest error of a column's mean %.4f (the rays' own %.4f); a pixel in a frame: error %.4f (rays %.4f), change %.4f\n", arm.name, regions[index].name,
                  measured.largest, measured.raw_largest, measured.error, measured.raw_error, measured.flicker);
    }
    std::printf("%-6s SIGMA's input: %zu pixels not the first thing met, %zu not NRD-Sample's\n", arm.name, arm.wrong, arm.wrong_sample);
  }

  const std::array<Measured, 3>& now = arms[0].measured;
  const std::array<Measured, 3>& lit = arms[1].measured;
  say(arms[0].wrong == 0, "C1 SIGMA is given the distance of the first thing met");
  say(arms[1].wrong > 1000, "C1 PLANTED FAULT cloth without a distance: seen");
  say(arms[1].wrong_sample == 0, "C1 the arm lit is NRD-Sample's form");
  say(arms[2].measured[0].raw_largest <= 0.01, "C2 the rays at the flag's coloured edge are the truth's");
  say(arms[3].measured[0].raw_largest > 0.1, "C2 PLANTED FAULT the cloth's filter taken twice: seen");
  say(now[0].largest <= (now[2].largest * (1.f - FLAG_LIGHT[2]) * 1.25) + 0.01, "C2b the flag's coloured edge");
  say(now[1].largest <= (now[2].largest * FLAG_LIGHT[0] * 1.25) + 0.01, "C3 the board's edge behind the flag");
  say(now[0].error <= (now[2].error * 1.25) + 0.01 && now[0].flicker <= (now[2].flicker * 1.25) + 0.002, "C4 the flag's coloured edge is filtered");
  say(lit[0].error > (now[2].error * 1.25) + 0.01 && lit[0].flicker > (now[2].flicker * 1.25) + 0.002, "C4 PLANTED FAULT cloth without a distance: seen");
  std::printf("%s\n", (failures == 0) ? "ALL PASSED" : "SOME FAILED");
  return (failures == 0) ? 0 : 1;
}
