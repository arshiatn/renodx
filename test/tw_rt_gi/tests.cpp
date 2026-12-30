/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// ReSTIR GI in RTXDI's form (R-2377) on the GPU: the helper's own passes (dlaa_helper/rt_gi_temporal.hlsl, rt_gi_spatial.hlsl,
// rt_gi_final.hlsl, and rt_path.cs_6_5.hlsl with GI_RTXDI for the paths' part) over a flat ground of 1920 x 1080 bounce texels
// (a 4K view at half scale), their initial samples from samples.cs_6_5.hlsl.
// 0. The host's settings (rt_d3d12.hpp's source) are RTXPT 1.9.0's [REF Rtxpt\RTXDI\RtxdiApplicationSettings.cpp:80-112], but for the
//    bright spots: RTX Remix's filter of the shown light, RTXPT's boiling filter behind a test switch alone, with NRD Exact Light
//    RTXDI's own of 0.2 in their place [REF RTXDI-Library Source\ReSTIRGI.cpp:42-48]. The add-on's row starts at
//    Ray Traced (rt_scene.hpp's source; the parts run Basic where they do not say it). The
//    parts below run with the values read there. Its order, by the source alone (run wrong it would lose the device): the
//    neighbour offsets' copy is recorded after every other piece is made, DI's and GI's, and GI's views change after a wait. And
//    the bounce's requests alone say whether its history is kept: not the reflections' request between two of them.
// 1. The paths' stored sample under an open sky: 50 km along its ray, facing back, W one over its cosine density.
// 2. The furnace: light 1 from every direction is a bounce of 1 (64 frames, the last 32 judged), from the sky, and from a
//    ceiling of the scene 2 m up (each merge with its Jacobian, each visibility ray ending on it), 3 km wide: over texels 1400 m
//    from the origin, and over texels at the origin, whose samples lie far nearer to it than the ceiling's corners. One frame
//    without neighbours under a ceiling 0.1 m up is a bounce of 1 too: no light from right beside a surface is taken away. The
//    ceiling at the origin with the ray-traced bias correction too.
// 3. A texel without a sample of its own takes last frame's of the same place, the very texel the frame's permutation names: after a
//    camera's move in x and z, and where the ground moved and the camera did not (the shared motion); after a camera that came
//    nearer, the same place within a permutation's 3 texels; and under a body that came 2 m nearer by itself, by the change of depth in the
//    shared motion. The history's M stops at 10 + this frame's 1.
// 4. Which sample a merge keeps: by its light x the surface's albedo x the cosine toward it.
// 5. The boiling filter at RTXPT's strength: a texel 34 times its group goes, one 22 times it stays; out of the reflections' copy
//    always, out of the bounce's reservoirs by the test switch alone. Part 23: the same from the form for cards with waves under 32
//    lanes (Intel; rt_pt_boiling.hlsli CONTROL_BOIL_NARROW), run here at this card's own.
// 6. The spatial neighbours: evenly over a disk of 32 render pixels, and the edge texels find theirs on the screen, as often as
//    the table's offsets clamped there say.
// 7. No kept sample arrives from behind a card that came in this frame, the sky's not through grass within 0.5 m of the start, nor
//    a surface's from past the reach.
// 8. An infinite light stays its texel's: every reservoir finite, the furnace's 1 elsewhere.
// 9. Uneven light, a ceiling 2 m up in strips of two colours over a ground in squares of a coloured and a black surface, under a
//    camera moving in x, z and height: each colour on each surface against the strips' closed form.
// 10. Two faces 45 degrees apart side by side under the uneven ambient cube: each texel band's sky light against the game's ambient at
//    its own face, 0.98 to 1.005 of it: the mean over 16 starts with other random numbers, 96 frames each, whose standard error has to be
//    a quarter of the upper bar's 0.005 at most (24 frames of one start stray by 0.01, twice the bar).
// 11. One merge's W, texel by texel, of samples 2 cm over the ground: last frame's W x RTXDI's Jacobian from last frame's surface to
//    this one's, held to a third and 3, nothing from 10 and a tenth on.
// 12. Four materials in squares, each pair apart in one of albedo, roughness and specular albedo at least: no sample of another
//    material, from the history or a neighbour.
// 13. A kept sample's age: every one lives to 25 frames, none past 50, between them each texel its own limit.
// 15. A body that comes toward the camera, by 5, 20 and 100 mm a frame at 10 m, the places from the map's origin (every game but Attila), its
//    scene the rays' offset under its rays' starts: with the ray-traced bias correction the even sky's light stays 1 and even (deviation at
//    most 0.01), its way in the shared motion's depth or not. Part 22 asks the same from the eye and can not see a fault of this form alone.
// 16. A black plate 0.3 m over half the ground under a camera that moves: RTXDI's ray-traced bias correction gives the light its closed form
//    has within 2 %, at the edge too. The first band, 0.64 to 1.28 m under the plate, is said and not judged: 0.92 of a light that is itself
//    2 to 4 % of the open sky's. The second band's light is close to the bar, and 24 frames of it have a standard error of 0.008: 6144 are
//    judged (0.0005; eight starting frames gave 0.9801 to 0.9820).
// 17. Where the light comes from, for NRD's SH mode: the light times its direction over the light, summed, is the closed form of the uneven
//    ambient cube at the surface's own face, from the final shading's NRD_SH build on two faces and from the paths' NRD_HIT_CLAMP build.
// 18. RTX Remix's filter of the shown light, on reservoirs written straight into the final shading's input: 63 texels of light 1 and one of
//    light L show L up to 63 k / (64 - k), over it the group's mean (63 + L) / 64, before the own sample comes in at an eighth; k by the
//    view and by Ray Reconstruction. The same for a group half empty, half in the dark, of two colours; no cut with a short history nor
//    in a group over the picture's edge; every reservoir's bytes stay. In all three builds of the pass.
// 19. The tests' arm (CONTROL_GI_FRESH): a texel over 10 / 0.7 - 9 times its group's mean weight shows its own path's sample, at most 15
//    times as heavy as the one it replaces.
// 20. NRD's hit distances (R-2808) from the paths' NRD_HIT_CLAMP build and rt_bounce.cs_6_5.hlsl, one ray and four, under a level ceiling 2 m
//    up: each ray's 2 t / (t + f), f = 3 m + 0.1 x the view depth, at 1 and at 25 m a unit, texel by texel from the path's own direction and
//    by the closed form's mean; the same where the ceiling lies past the Light Bounce Range, and the light then an open sky's; 2 with
//    nothing to meet. AMD FSR Ray Regeneration's builds: the ray's length, the range where it meets nothing before it.
// 21, 22. The places from the eye, as Attila sends them (rt_positions_eye.cs_5_0.hlsl): the rays start NRD-Sample's quarter pixel (2.5 mm
//    here) off a scene that lies where it is drawn. 21: part 16's plate and bar under a still camera. 22: a body that comes toward the camera, by
//    4 (past the new start, less than half of the old one's 13 mm), 5, 20 and 100 mm a frame at 10 m: with the ray-traced bias correction the
//    even sky's light stays 1 and even (deviation at most 0.01), its way in the shared motion's depth or not.
// 24. "No limit" (R-1950): the light of a sunlit wall 3,000 m up under a black sky arrives as the same wall's 12 m up (1 %), with the ranges
//    as the host's text clamps them; none of it at the Range row's 100 m, nor with the host's end at 1,000 m again.
// 25. Light Bounce Rays, NVIDIA's one ray [NV: RTXPT 1.9.0 IntroSample/RTGI.hlsl, IntroHitLighting.hlsli]: an open ground beside an endless
//    wall the camera does not see, once at the picture's left and once at its top, under an even sky of 1: half sky + half wall x albedo x half
//    sky, from 0.04 m off the wall on; the paths' loop and SHaRC's with an empty cache. The host's own text says how many surfaces past the first it hands on.
//    No roulette: a ray that met the wall brings the wall's albedo or nothing, never more. The same request without the one ray's sign
//    (Path Tracing at 0 Bounces) has it. With NVIDIA's Sky Light the one ray, and the one from its hit, bring the sky's map at MIP 5; the
//    same request without the sign, and the Game's Look, bring it at MIP 0.
// 26. The campaign map, 0.04 units a metre, its ground and a ceiling 2 m up two triangles of 678 x 556 units each, the camera 500 units
//    from the map's corner: the furnace's light is 1 there and in the same room at full size (each visibility ray ends 0.02 m, not
//    units, before its sample), and none comes through a wall 0.3 m (0.012 units) under the ceiling, nor through one 0.5 m under a ceiling
//    100 m up. (12-29. No NVIDIA room: the rooms of RTXPT, RTXDI and Khronos hold no wall that came between two frames so near a far sample.)
// 27. The game's haze (R-2855): the furnace under a ceiling 6 m up with the battle fog on each first part, against the test's own sums over
//    each texel's way from the camera and its rays'. A sample's light has its way's haze in it (samples.cs_6_5.hlsl, as the paths keep it), the passes
//    lay none on again: the copy the reflections take holds that light within 1 %.
// 28. Smoke on the paths' first rays (rt_smoke_rays.hlsli SmokeAlong): sixteen cards of opacity 0.6 and light 1 round the picture's middle, over it half a
//     ceiling in black and white strips, half an uneven sky: the light there within 1 % of the processor's integral, with ReSTIR GI and by
//     the paths alone; with ReSTIR GI also where last frame's camera stood 40 m away, and with cards that let nothing through. And black smoke under a
//     ceiling's underside: the light x 0.4 within 1 %. And a card over grass, which lights nothing whose ray the grass stopped: the light x 0.7
//     within 1 %. Planted inside it: the smoke's rays in the solids' scene.
// 29. A black plate 0.3 m over all the ground that fades (rt_scene.hlsli FadeNumber), 64, 110 and 166 of 255 of it left: with Basic and with the
//     ray-traced correction the light past it is 1 less its share, within 0.02.
// 30. Part 16's plate over half the ground, fading: the ray-traced correction's light is the mix of the two closed forms, 3 % in every band but the
//     first, over 768 frames (Basic is said beside it: it loses light at every edge).
// 31. The plate of part 29 comes in 12 frames, and goes in 12: the light of these frames over the right one. It comes within 5 %. It goes with a
//     lag, for no kept sample came through while the plate stood: over 0.33 (0.42 calculated; 0.25 with every ray asking its own pixel).
// 32. The number kept with a sample is the one its path asked with, texel by texel: rt_path.cs_6_5.hlsl's own paths end on such a plate where
//     the reservoir's number is under its share, and nowhere else.
// 33. Every kept sample's number says on which side of a standing plate its path ended, after both passes of the first four frames.
// 34. The haze and the smoke together: a black card 3 m up that covers half, before a white ceiling 6 m up and before the open sky. The paths alone, their
//     one-ray and their general build: ray by ray the haze up to the card, and by half the hit in the whole way's haze (the sky, which has its fog in it).
//     The same sum by RTXDI's ReSTIR GI, whose reservoirs hold the light as its way brought it, haze and smoke in it (RTX Remix's
//     form): 1.580, 1.049 with a card that covers all; with a card of light 2 in place of the black one 2.231
//     and 2.350. Also without the haze, and with a card 100 m up past the paths' reach of 20 m before the open sky. And
//     64 frames after the smoke is gone, or in the frame of a cut that takes it away, the light without it. All within 1 %. Planted inside it: a cut
//     that is not told (the kept light goes on).
// 37. One set of shared samples (R-3741): the paths' own one in set 0 in every frame, none left where the sky shows now; what the reflections read in
//     set 1, written where their request asks for it alone, and the bounce the same with it and without it, bit for bit. No NVIDIA room: which
//     texture holds what, no light.
// CONTROL: each mutant of MUTANTS (one term of the shaders wrong, replaced in the source as it is compiled) must fail its part.
// tests.exe <repository> <folder of dxcompiler.dll and dxil.dll> <RTXDI-Library's Include> [all: each mutant against every part,
// information alone | a part's number: it and its mutants alone | bits: no part, a hash of the bounce's bits where nothing fades, to be
// compared with another tree's]
#include <windows.h>
#include <d3d12.h>
#include <d3d12shader.h>
#include <dxcapi.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <wrl/implements.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <Rtxdi/GI/ReSTIRGI.h>
#include <Rtxdi/RtxdiUtils.h>

#define CONTROL_GI_FRESH  // the tests' arm's bit
#include "../../src/games/twattila/dlaa_helper/rt_reuse_bits.h"
#include "../tw_device.hpp"
#include "../tw_end_if_asked.hpp"
#include "../tw_drawn_normal.hpp"
#include "../tw_resource_pool.hpp"
#include "../tw_haze_curve.hpp"
#include "../tw_shader_cache.hpp"
#include "../tw_translate_ahead.hpp"
#include "../tw_smoke_scene.hpp"

using Microsoft::WRL::ComPtr;
using namespace twattila::dlaa_helper;  // GI_*

namespace {

constexpr double PI = 3.14159265358979323846;
constexpr uint32_t WIDTH = 3840;
constexpr uint32_t HEIGHT = 2160;
constexpr uint32_t SCALE = 2;
constexpr uint32_t BOUNCE_WIDTH = WIDTH / SCALE;
constexpr uint32_t BOUNCE_HEIGHT = HEIGHT / SCALE;
constexpr size_t TEXELS = size_t{BOUNCE_WIDTH} * BOUNCE_HEIGHT;
constexpr float TEXEL = 0.02f;         // metres
constexpr float CAMERA_HEIGHT = 10.f;  // over the ground (y 0), looking straight down
constexpr uint32_t OFFSETS = 8192;
constexpr float LEFT = -0.5f * BOUNCE_WIDTH * TEXEL;  // the picture's left edge, the origin in its middle

// rt_path.hlsli's path_flags.
constexpr uint32_t PATH_TRACING = 1u;
constexpr uint32_t PATH_HISTORY_VALID = 8u;
constexpr uint32_t PATH_GUIDES = 64u;
constexpr uint32_t PATH_REUSE = 1024u;
constexpr uint32_t PATH_REUSE_HISTORY = 2048u;
constexpr uint32_t PATH_REUSE_PARITY = 4096u;
constexpr uint32_t PATH_REFLECT_FOG = 16384u;
constexpr uint32_t PATH_AMBIENT = 262144u;
constexpr uint32_t PATH_NRD = 268435456u;
constexpr uint32_t PATH_KEEP_CUBE = 1073741824u;
constexpr uint32_t NRD_BOUNCE = 4194304u;  // rt_scene.hlsli's
constexpr uint32_t LIGHTS_ONE_RAY = 1u << 28;  // rt_camera.hlsli's
// The word of an instance that `share` of 255 of the rays' numbers meet (rt_fade_word.hlsli FADE_MARK, FADE_BY_NUMBER, FADE_SHARE_SHIFT).
constexpr uint32_t FadeWord(uint32_t share) { return 0x800000u | 0x200000u | (share << 13); }

// samples.cs_6_5.hlsl's kinds.
enum class Sample : uint32_t { None, Sky, Ceiling, Own, Given, Plant, Broken, Strips, Faces, Plate, Near };

// The cbuffer GiPass (rt_gi_bridge.hlsli; rt_d3d12.hpp GiPass).
struct GiPass {
  RTXDI_GITemporalResamplingParameters temporal;
  RTXDI_GISpatialResamplingParameters spatial;
  uint32_t block_row_pitch;
  uint32_t array_pitch;
  float boil_strength;
  uint32_t roles;
};

struct Float4 {
  float x, y, z, w;
};

struct Mutant {
  const char* name;
  const char* file;  // the shader source it changes
  std::string from;
  std::string to;
  int part;  // the part it must fail
};

// dxc's includes from disk, one mutant's text replaced in its file (counted: the tests stop where it no longer occurs once).
class Includes : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IDxcIncludeHandler> {
 public:
  Includes(IDxcUtils* utils, IDxcIncludeHandler* files) : utils_(utils), files_(files) {}
  HRESULT STDMETHODCALLTYPE LoadSource(LPCWSTR name, IDxcBlob** source) override {
    const HRESULT result = files_->LoadSource(name, source);
    const std::wstring path(name);
    if (FAILED(result) || mutant == nullptr || !path.ends_with(std::wstring(mutant->file, mutant->file + std::strlen(mutant->file)))) return result;
    std::string text(static_cast<const char*>((*source)->GetBufferPointer()), (*source)->GetBufferSize());
    std::erase(text, '\r');
    (*source)->Release();
    *source = nullptr;
    const size_t at = text.find(mutant->from);
    if (at == std::string::npos || text.find(mutant->from, at + 1) != std::string::npos) return E_INVALIDARG;
    text.replace(at, mutant->from.size(), mutant->to);
    ++replaced;
    ComPtr<IDxcBlobEncoding> changed;
    if (FAILED(utils_->CreateBlob(text.data(), static_cast<UINT32>(text.size()), DXC_CP_UTF8, &changed))) return E_FAIL;
    *source = changed.Detach();
    return S_OK;
  }
  const Mutant* mutant = nullptr;
  int replaced = 0;

 private:
  ComPtr<IDxcUtils> utils_;
  ComPtr<IDxcIncludeHandler> files_;
};

}  // namespace

int main(int argc, char** argv) {
  if (argc != 4 && argc != 5) {
    std::printf("usage: tests.exe <repository> <dxc folder> <RTXDI include folder> [all]\n");
    return 2;
  }
  std::setvbuf(stdout, nullptr, _IONBF, 0);  // a crash keeps the lines before it
  const std::string repository = argv[1];
  const std::string dxc_folder = argv[2];
  const std::string rtxdi_folder = argv[3];
#define CHECK(x)                                       \
  do {                                                 \
    if (!(x)) {                                        \
      std::printf("FAIL line %d: %s\n", __LINE__, #x); \
      return 1;                                        \
    }                                                  \
  } while (false)

  CHECK(LoadLibraryA((dxc_folder + "\\dxil.dll").c_str()) != nullptr);
  const HMODULE dxc_module = LoadLibraryA((dxc_folder + "\\dxcompiler.dll").c_str());
  CHECK(dxc_module != nullptr);
  const auto dxc_create = reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(dxc_module, "DxcCreateInstance"));
  CHECK(dxc_create != nullptr);
  ComPtr<IDxcUtils> utils;
  CHECK(SUCCEEDED(dxc_create(CLSID_DxcUtils, IID_PPV_ARGS(&utils))));

  ComPtr<ID3D12Device5> device;
  CHECK(SUCCEEDED(tw_test::CreateDevice(&device)));
  D3D12_FEATURE_DATA_D3D12_OPTIONS5 options5 = {};
  CHECK(SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &options5, sizeof(options5))));
  CHECK(options5.RaytracingTier >= D3D12_RAYTRACING_TIER_1_1);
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
  // The list recorded so far run to its end, then a new one open. A lost device ends the test.
  const auto execute = [&]() {
    list->Close();
    ID3D12CommandList* lists[] = {list.Get()};
    tw_test::EndIfAsked();
    queue->ExecuteCommandLists(1, lists);
    queue->Signal(fence.Get(), ++fence_value);
    tw_test::WaitForCard(fence.Get(), fence_value);
    allocator->Reset();
    list->Reset(allocator.Get(), nullptr);
    if (device->GetDeviceRemovedReason() != S_OK) {
      std::printf("FAIL: the device was lost (0x%08lX)\n", device->GetDeviceRemovedReason());
      std::exit(1);
    }
  };

  tw_test::ResourcePool pool;
  const auto buffer = [&](uint64_t size, D3D12_HEAP_TYPE heap, D3D12_RESOURCE_STATES state, D3D12_RESOURCE_FLAGS flags) {
    if (heap != D3D12_HEAP_TYPE_DEFAULT) return pool.Buffer(device.Get(), size, heap);
    const D3D12_HEAP_PROPERTIES properties = {.Type = heap};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER,
                                      .Width = std::max<uint64_t>(size, 256),
                                      .Height = 1,
                                      .DepthOrArraySize = 1,
                                      .MipLevels = 1,
                                      .SampleDesc = {.Count = 1},
                                      .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR,
                                      .Flags = flags};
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
  // Simultaneous access: every state by promotion, one write state of a texture a list.
  const auto texture = [&](uint32_t width, uint32_t height, DXGI_FORMAT format) {
    const D3D12_HEAP_PROPERTIES properties = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
                                      .Width = width,
                                      .Height = height,
                                      .DepthOrArraySize = 1,
                                      .MipLevels = 1,
                                      .Format = format,
                                      .SampleDesc = {.Count = 1},
                                      .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS | D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS};
    ComPtr<ID3D12Resource> resource;
    device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&resource));
    return resource;
  };
  ComPtr<ID3D12Resource> staging;  // fill's, kept: each copy from it has ended when fill returns
  const auto fill = [&](ID3D12Resource* target, const void* data, uint32_t texel_size) {
    const D3D12_RESOURCE_DESC desc = target->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
    uint64_t total = 0;
    device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);
    if (staging == nullptr || staging->GetDesc().Width < total) {
      staging = buffer(total, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
    }
    uint8_t* mapped = nullptr;
    staging->Map(0, nullptr, reinterpret_cast<void**>(&mapped));
    for (uint32_t y = 0; y < desc.Height; ++y) {
      std::memcpy(mapped + size_t{y} * footprint.Footprint.RowPitch, static_cast<const uint8_t*>(data) + y * desc.Width * texel_size, desc.Width * texel_size);
    }
    staging->Unmap(0, nullptr);
    const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = target, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = 0};
    const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = staging.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    execute();
  };
  // A texture's or a buffer's content as Ts, rows packed, after the work recorded so far; a texture's `columns` from `left` and first `rows`
  // alone (0: all).
  const auto read = [&]<typename T>(ID3D12Resource* source, std::vector<T>* values, uint32_t left = 0, uint32_t columns = 0, uint32_t rows = 0) {
    D3D12_RESOURCE_DESC desc = source->GetDesc();
    const bool flat = desc.Dimension == D3D12_RESOURCE_DIMENSION_BUFFER;
    if (columns != 0) desc.Width = columns;
    if (rows != 0) desc.Height = rows;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = {};
    uint64_t total = desc.Width;
    if (!flat) device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);
    const ComPtr<ID3D12Resource> readback = buffer(total, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
    if (flat) {
      list->CopyBufferRegion(readback.Get(), 0, source, 0, total);
    } else {
      const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = readback.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
      const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = source, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = 0};
      const D3D12_BOX box = {.left = left, .top = 0, .front = 0, .right = left + static_cast<UINT>(desc.Width), .bottom = desc.Height, .back = 1};
      list->CopyTextureRegion(&to, 0, 0, 0, &from, &box);
    }
    execute();
    const size_t row_size = (flat ? size_t{desc.Width} : size_t{desc.Width} * sizeof(T));
    values->resize(row_size * (flat ? 1 : desc.Height) / sizeof(T));
    void* mapped = nullptr;
    readback->Map(0, nullptr, &mapped);
    for (uint32_t y = 0; y < (flat ? 1u : desc.Height); ++y) {
      std::memcpy(reinterpret_cast<uint8_t*>(values->data()) + y * row_size, static_cast<const uint8_t*>(mapped) + y * size_t{footprint.Footprint.RowPitch}, row_size);
    }
    readback->Unmap(0, nullptr);
  };

  // A scene of opaque quads (corner, two edges), solids' instance mask 1.
  struct Scene {
    ComPtr<ID3D12Resource> vertices;
    ComPtr<ID3D12Resource> blas;
    ComPtr<ID3D12Resource> instances;
    ComPtr<ID3D12Resource> tlas;
  };
  using Corners = std::vector<std::array<float, 3>>;
  const auto level_corners = [](float x, float y, float z, float half_x, float half_z) {
    return Corners{{x - half_x, y, z - half_z}, {x + half_x, y, z - half_z}, {x + half_x, y, z + half_z},
                   {x - half_x, y, z - half_z}, {x + half_x, y, z + half_z}, {x - half_x, y, z + half_z}};
  };
  // Triangles at places from the world's origin, of the instances' kind `mask`; the scene stands from `eye` (rt_tlas_instances.hlsl).
  // `fade_word`: FadeWord's, 0 without a fade.
  const auto scene_of = [&](const Corners& corners, UINT mask = 0x01, const std::array<float, 4>& eye = {}, UINT fade_word = 0) {
    Scene scene;
    scene.vertices = upload(corners.data(), corners.size() * sizeof(corners[0]));
    const D3D12_RAYTRACING_GEOMETRY_DESC geometry = {
        .Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES,
        .Flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE,
        .Triangles = {.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT,
                      .VertexCount = static_cast<UINT>(corners.size()),
                      .VertexBuffer = {.StartAddress = scene.vertices->GetGPUVirtualAddress(), .StrideInBytes = 12}}};
    const auto build = [&](D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs) {
      D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO sizes = {};
      device->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &sizes);
      ComPtr<ID3D12Resource> built = buffer(sizes.ResultDataMaxSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE,
                                            D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
      const ComPtr<ID3D12Resource> scratch =
          buffer(sizes.ScratchDataSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
      const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC desc = {.DestAccelerationStructureData = built->GetGPUVirtualAddress(),
                                                                       .Inputs = inputs,
                                                                       .ScratchAccelerationStructureData = scratch->GetGPUVirtualAddress()};
      list->BuildRaytracingAccelerationStructure(&desc, 0, nullptr);
      execute();
      return built;
    };
    scene.blas = build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL, .NumDescs = 1, .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY, .pGeometryDescs = &geometry});
    D3D12_RAYTRACING_INSTANCE_DESC instance = {.InstanceMask = mask,
                                               .InstanceContributionToHitGroupIndex = fade_word,
                                               .Flags = static_cast<UINT>((fade_word != 0) ? D3D12_RAYTRACING_INSTANCE_FLAG_FORCE_NON_OPAQUE : D3D12_RAYTRACING_INSTANCE_FLAG_NONE),
                                               .AccelerationStructure = scene.blas->GetGPUVirtualAddress()};
    instance.Transform[0][0] = instance.Transform[1][1] = instance.Transform[2][2] = 1.f;
    for (size_t axis = 0; axis < 3; ++axis) instance.Transform[axis][3] = -eye[axis];
    scene.instances = upload(&instance, sizeof(instance));
    scene.tlas = build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL,
                        .NumDescs = 1,
                        .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
                        .InstanceDescs = scene.instances->GetGPUVirtualAddress()});
    return scene;
  };
  // A level plane at `y`, `half` metres each way around (x, z).
  const auto level_plane = [&](float x, float y, float z, float half, UINT mask = 0x01, UINT fade_word = 0) {
    return scene_of(level_corners(x, y, z, half, half), mask, {}, fade_word);
  };

  // A shader with its bindings from its reflection: the named ones bound to the given resources (one an array element), the
  // others null.
  struct Pass {
    ComPtr<ID3D12ShaderReflection> reflection;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pipeline;
    ComPtr<ID3D12DescriptorHeap> heap;
    std::map<std::string, ComPtr<ID3D12Resource>> constants;
    std::map<std::string, uint8_t*> mapped;
  };
  // The compiled shaders by file, defines and mutant, made several at once before the parts run (one compiler a call).
  struct Shader {
    std::string file;
    std::vector<std::wstring> defines;
    const Mutant* mutant = nullptr;  // null: the shader as it is
    ComPtr<IDxcBlob> object;
    ComPtr<IDxcBlob> reflection;
  };
  std::vector<Shader> shaders;
  const auto compile = [&](Shader* shader) {
    ComPtr<IDxcCompiler3> compiler;
    ComPtr<IDxcUtils> own_utils;
    ComPtr<IDxcIncludeHandler> files;
    if (FAILED(dxc_create(CLSID_DxcUtils, IID_PPV_ARGS(&own_utils))) || FAILED(tw_test::CreateCompiler(dxc_create, dxc_folder, &compiler))
        || FAILED(own_utils->CreateDefaultIncludeHandler(&files))) {
      return;
    }
    const ComPtr<Includes> includes = Microsoft::WRL::Make<Includes>(own_utils.Get(), files.Get());
    includes->mutant = shader->mutant;
    const std::string narrow = repository + "\\" + shader->file;
    const std::wstring path(narrow.begin(), narrow.end());
    const std::wstring rtxdi(rtxdi_folder.begin(), rtxdi_folder.end());
    ComPtr<IDxcBlob> source;
    if (FAILED(includes->LoadSource(path.c_str(), &source))) return;
    // SHaRC's builds as build.ps1 DxcSharc makes them.
    const bool sharc = std::ranges::find(shader->defines, L"SHARC") != shader->defines.end();
    const std::string sharc_folder = repository + "\\build\\downloads\\sharc\\extracted\\NVIDIA-RTX-SHARC-4e21b585\\include";
    const std::wstring sharc_include(sharc_folder.begin(), sharc_folder.end());
    std::vector<LPCWSTR> arguments = {path.c_str(), L"-T", sharc ? L"cs_6_6" : L"cs_6_5", L"-E", L"main", L"-O3", L"-I", rtxdi.c_str()};
    if (sharc) arguments.insert(arguments.end(), {L"-enable-16bit-types", L"-I", sharc_include.c_str()});
    for (const std::wstring& define : shader->defines) arguments.insert(arguments.end(), {L"-D", define.c_str()});
    const DxcBuffer source_buffer = {.Ptr = source->GetBufferPointer(), .Size = source->GetBufferSize(), .Encoding = DXC_CP_ACP};
    ComPtr<IDxcResult> result;
    compiler->Compile(&source_buffer, arguments.data(), static_cast<UINT32>(arguments.size()), includes.Get(), IID_PPV_ARGS(&result));
    HRESULT status = E_FAIL;
    result->GetStatus(&status);
    const bool replaced = shader->mutant == nullptr || includes->replaced > 0;
    if (FAILED(status) || !replaced) {
      ComPtr<IDxcBlobUtf8> errors;
      result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
      std::printf("%s (%s) %s: %s\n", shader->file.c_str(), (shader->mutant != nullptr) ? shader->mutant->name : "as it is", replaced ? "does not compile" : "has not the mutant's text",
                  (errors != nullptr) ? errors->GetStringPointer() : "");
      return;
    }
    result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&shader->object), nullptr);
    result->GetOutput(DXC_OUT_REFLECTION, IID_PPV_ARGS(&shader->reflection), nullptr);
  };
  // `mutant` where it changes `file`: the bridge's in every pass, another's in its own alone.
  const auto make_pass = [&](const std::string& file, const std::vector<std::wstring>& defines, const Mutant* mutant, Pass* pass) {
    *pass = {};
    const auto shader = std::ranges::find_if(shaders, [&](const Shader& each) { return each.file == file && each.defines == defines && each.mutant == mutant; });
    if (shader == shaders.end() || shader->object == nullptr) return false;
    const DxcBuffer reflection_buffer = {.Ptr = shader->reflection->GetBufferPointer(), .Size = shader->reflection->GetBufferSize()};
    if (FAILED(utils->CreateReflection(&reflection_buffer, IID_PPV_ARGS(&pass->reflection)))) return false;
    D3D12_SHADER_DESC shader_desc = {};
    pass->reflection->GetDesc(&shader_desc);
    std::vector<D3D12_DESCRIPTOR_RANGE> ranges;
    std::vector<D3D12_STATIC_SAMPLER_DESC> samplers;
    UINT descriptors = 0;
    for (UINT index = 0; index < shader_desc.BoundResources; ++index) {
      D3D12_SHADER_INPUT_BIND_DESC bind = {};
      pass->reflection->GetResourceBindingDesc(index, &bind);
      if (bind.Type == D3D_SIT_SAMPLER) {
        samplers.push_back({.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR,
                            .AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
                            .AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
                            .AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
                            .MaxLOD = D3D12_FLOAT32_MAX,
                            .ShaderRegister = bind.BindPoint,
                            .RegisterSpace = bind.Space});
        continue;
      }
      D3D12_DESCRIPTOR_RANGE_TYPE type = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
      if (bind.Type == D3D_SIT_CBUFFER) type = D3D12_DESCRIPTOR_RANGE_TYPE_CBV;
      if (bind.Type == D3D_SIT_UAV_RWTYPED || bind.Type == D3D_SIT_UAV_RWSTRUCTURED) type = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
      ranges.push_back({.RangeType = type, .NumDescriptors = std::max(bind.BindCount, 1u), .BaseShaderRegister = bind.BindPoint,
                        .RegisterSpace = bind.Space, .OffsetInDescriptorsFromTableStart = descriptors});
      descriptors += std::max(bind.BindCount, 1u);
    }
    const D3D12_ROOT_PARAMETER table = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
                                        .DescriptorTable = {.NumDescriptorRanges = static_cast<UINT>(ranges.size()), .pDescriptorRanges = ranges.data()}};
    const D3D12_ROOT_SIGNATURE_DESC root_desc = {.NumParameters = 1, .pParameters = &table, .NumStaticSamplers = static_cast<UINT>(samplers.size()),
                                                 .pStaticSamplers = samplers.data()};
    ComPtr<ID3DBlob> serialized;
    ComPtr<ID3DBlob> root_errors;
    if (FAILED(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, &root_errors))) return false;
    if (FAILED(tw_test::MakeRoot(device.Get(), {static_cast<const char*>(serialized->GetBufferPointer()), serialized->GetBufferSize()}, &pass->root))) return false;
    const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline_desc = {.pRootSignature = pass->root.Get(),
                                                             .CS = {.pShaderBytecode = shader->object->GetBufferPointer(), .BytecodeLength = shader->object->GetBufferSize()}};
    if (FAILED(tw_test::MakePipeline(device.Get(), pipeline_desc, &pass->pipeline))) return false;
    const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = std::max(descriptors, 1u),
                                                  .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    return SUCCEEDED(device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&pass->heap)));
  };
  // The resources every pass may name (a pass takes the ones it has).
  std::map<std::string, std::vector<ID3D12Resource*>> bound;
  const auto bind_pass = [&](Pass* pass, ID3D12Resource* tlas) {
    D3D12_SHADER_DESC shader_desc = {};
    pass->reflection->GetDesc(&shader_desc);
    const UINT step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_CPU_DESCRIPTOR_HANDLE handle = pass->heap->GetCPUDescriptorHandleForHeapStart();
    for (UINT index = 0; index < shader_desc.BoundResources; ++index) {
      D3D12_SHADER_INPUT_BIND_DESC bind = {};
      pass->reflection->GetResourceBindingDesc(index, &bind);
      if (bind.Type == D3D_SIT_SAMPLER) continue;
      const auto found = bound.find(bind.Name);
      const UINT components = ((bind.uFlags & D3D_SIF_TEXTURE_COMPONENTS) >> 2) + 1;
      DXGI_FORMAT null_format = DXGI_FORMAT_R32G32B32A32_FLOAT;
      if (bind.ReturnType == D3D_RETURN_TYPE_UINT) {
        null_format = (components == 1) ? DXGI_FORMAT_R32_UINT : ((components == 2) ? DXGI_FORMAT_R32G32_UINT : DXGI_FORMAT_R32G32B32A32_UINT);
      } else if (bind.ReturnType == D3D_RETURN_TYPE_UNORM) {
        null_format = DXGI_FORMAT_R8_UNORM;
      } else if (components == 1) {
        null_format = DXGI_FORMAT_R32_FLOAT;
      } else if (components == 2) {
        null_format = DXGI_FORMAT_R32G32_FLOAT;
      }
      for (UINT element = 0; element < std::max(bind.BindCount, 1u); ++element) {
        ID3D12Resource* const resource = (found != bound.end()) ? found->second.at(element) : nullptr;
        const bool is_texture = resource != nullptr && resource->GetDesc().Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        const DXGI_FORMAT format = is_texture ? resource->GetDesc().Format : null_format;
        const UINT stride = (bind.Type == D3D_SIT_UAV_RWSTRUCTURED || bind.Type == D3D_SIT_STRUCTURED) ? bind.NumSamples : 0;
        if (bind.Type == D3D_SIT_CBUFFER) {
          D3D12_SHADER_BUFFER_DESC cbuffer_desc = {};
          pass->reflection->GetConstantBufferByName(bind.Name)->GetDesc(&cbuffer_desc);
          const UINT size = (cbuffer_desc.Size + 255u) & ~255u;
          ComPtr<ID3D12Resource>& constants = pass->constants[bind.Name];
          constants = buffer(size, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
          constants->Map(0, nullptr, reinterpret_cast<void**>(&pass->mapped[bind.Name]));
          std::memset(pass->mapped[bind.Name], 0, size);
          const D3D12_CONSTANT_BUFFER_VIEW_DESC view = {.BufferLocation = constants->GetGPUVirtualAddress(), .SizeInBytes = size};
          device->CreateConstantBufferView(&view, handle);
        } else if (bind.Type == D3D_SIT_RTACCELERATIONSTRUCTURE) {
          const D3D12_SHADER_RESOURCE_VIEW_DESC view = {.ViewDimension = D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE,
                                                        .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                        .RaytracingAccelerationStructure = {.Location = ((resource != nullptr) ? resource : tlas)->GetGPUVirtualAddress()}};
          device->CreateShaderResourceView(nullptr, &view, handle);
        } else if (bind.Type == D3D_SIT_UAV_RWSTRUCTURED || (bind.Type == D3D_SIT_UAV_RWTYPED && bind.Dimension == D3D_SRV_DIMENSION_BUFFER)) {
          const UINT element_size = (stride != 0) ? stride : components * 4;  // the typed ones bound: gi_offsets, float2; light_kept, float4
          const D3D12_UNORDERED_ACCESS_VIEW_DESC view = {
              .Format = (stride != 0) ? DXGI_FORMAT_UNKNOWN : format,
              .ViewDimension = D3D12_UAV_DIMENSION_BUFFER,
              .Buffer = {.NumElements = (resource != nullptr) ? static_cast<UINT>(resource->GetDesc().Width / element_size) : 1u, .StructureByteStride = stride}};
          device->CreateUnorderedAccessView(resource, nullptr, &view, handle);
        } else if (bind.Type == D3D_SIT_UAV_RWTYPED) {
          const D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.Format = format, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
          device->CreateUnorderedAccessView(resource, nullptr, &view, handle);
        } else {
          D3D12_SHADER_RESOURCE_VIEW_DESC view = {.Format = format, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                  .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = 1}};
          if (bind.Type == D3D_SIT_BYTEADDRESS) {
            view.Format = DXGI_FORMAT_R32_TYPELESS;
            view.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
            view.Buffer = {.NumElements = (resource != nullptr) ? static_cast<UINT>(resource->GetDesc().Width / 4) : 1u, .Flags = D3D12_BUFFER_SRV_FLAG_RAW};
          } else if (bind.Dimension == D3D_SRV_DIMENSION_BUFFER) {
            view.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
            view.Buffer = {.NumElements = (resource != nullptr) ? static_cast<UINT>(resource->GetDesc().Width / (components * 4)) : 1u};
            if (stride != 0 && resource != nullptr) {
              view.Format = DXGI_FORMAT_UNKNOWN;
              view.Buffer = {.NumElements = static_cast<UINT>(resource->GetDesc().Width / stride), .StructureByteStride = stride};
            }
          } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DARRAY) {
            view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
            view.Texture2DArray = {.MipLevels = 1, .ArraySize = 1};
          } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBE) {
            view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
            view.TextureCube = {.MipLevels = (resource != nullptr) ? UINT{resource->GetDesc().MipLevels} : 1u};
          } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBEARRAY) {
            view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBEARRAY;
            view.TextureCubeArray = {.MipLevels = 1, .NumCubes = 1};
          }
          device->CreateShaderResourceView(resource, &view, handle);
        }
        handle.ptr += step;
      }
    }
  };
  // A cbuffer variable by name where the pass has it (the passes share Settings and Paths).
  const auto set = [](Pass* pass, const char* cbuffer, const char* name, const auto& value) {
    D3D12_SHADER_VARIABLE_DESC variable = {};
    if (FAILED(pass->reflection->GetConstantBufferByName(cbuffer)->GetVariableByName(name)->GetDesc(&variable))) {
      std::printf("FAIL: no %s.%s in the pass\n", cbuffer, name);
      std::exit(1);
    }
    std::memcpy(pass->mapped[cbuffer] + variable.StartOffset, &value, std::min<size_t>(sizeof(value), variable.Size));
  };
  const auto dispatch = [&](Pass* pass, uint32_t width = BOUNCE_WIDTH, uint32_t height = BOUNCE_HEIGHT) {
    ID3D12DescriptorHeap* heaps[] = {pass->heap.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(pass->root.Get());
    list->SetPipelineState(pass->pipeline.Get());
    list->SetComputeRootDescriptorTable(0, pass->heap->GetGPUDescriptorHandleForHeapStart());
    list->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    execute();
  };

  // Part 0: the host's settings, from its source.
  std::ifstream host_file(repository + "\\src\\games\\twattila\\dlaa_helper\\rt_d3d12.hpp", std::ios::binary);
  const std::string host((std::istreambuf_iterator<char>(host_file)), std::istreambuf_iterator<char>());
  bool settings_found = !host.empty();
  // The value after `field` in the statement `block` begins, its shipped one where a test switch may take it away
  // ("((gi_off & <bit>) == 0) ? <value> : 0") or bring another ("((gi_off & <bit>) != 0) ? <the switch's> : <value>"; `switched`: that one).
  // Where NRD Exact Light, a row that is off, has its own ("gi_exact ? <its> : (<the others>)"): the others.
  const auto host_value = [&](const char* block, const char* field, bool switched = false) {
    const size_t start = host.find(block);
    const size_t at = (start != std::string::npos) ? host.find(field, start) : std::string::npos;
    if (at == std::string::npos || at > host.find(';', start)) {
      settings_found = false;
      std::printf("   rt_d3d12.hpp has no %s after %s\n", field, block);
      return std::string();
    }
    std::string rest = host.substr(at + std::strlen(field), 120);
    if (rest.starts_with("gi_exact ? ")) rest.erase(0, rest.find(" : (") + 4);
    if (!rest.starts_with("((gi_off")) return rest;
    const bool brings_another = rest.find("!= 0)") < rest.find("? ");
    return rest.substr((brings_another && !switched) ? rest.find(" : ") + 3 : rest.find("? ") + 2);
  };
  const auto host_number = [&](const char* block, const char* field) { return std::strtof(host_value(block, field).c_str(), nullptr); };
  // Both passes' mode: Basic but for Balanced ReSTIR Light Ray Traced.
  const auto host_mode = [&](const char* block) {
    return (host_value(block, ".biasCorrectionMode = ").starts_with("bias_correction")
            && host.find("bias_correction = (gi_raytraced ? RTXDI_GIBiasCorrectionMode::Raytraced : RTXDI_GIBiasCorrectionMode::Basic);") != std::string::npos)
               ? RTXDI_GIBiasCorrectionMode::Basic
               : RTXDI_GIBiasCorrectionMode::Off;
  };
  constexpr const char* TEMPORAL = "gi.SetTemporalResamplingParameters({";
  constexpr const char* SPATIAL = "gi.SetSpatialResamplingParameters({";
  const RTXDI_GITemporalResamplingParameters temporal = {.depthThreshold = host_number(TEMPORAL, ".depthThreshold = "),
                                                         .normalThreshold = host_number(TEMPORAL, ".normalThreshold = "),
                                                         .maxHistoryLength = static_cast<uint32_t>(host_number(TEMPORAL, ".maxHistoryLength = ")),
                                                         .enableFallbackSampling = static_cast<uint32_t>(host_number(TEMPORAL, ".enableFallbackSampling = ")),
                                                         .biasCorrectionMode = host_mode(TEMPORAL),
                                                         .maxReservoirAge = static_cast<uint32_t>(host_number(TEMPORAL, ".maxReservoirAge = ")),
                                                         .enablePermutationSampling = static_cast<uint32_t>(host_number(TEMPORAL, ".enablePermutationSampling = "))};
  const float spatial_pixels = host_number(SPATIAL, ".samplingRadius = ");
  const RTXDI_GISpatialResamplingParameters spatial = {.depthThreshold = host_number(SPATIAL, ".depthThreshold = "),
                                                       .normalThreshold = host_number(SPATIAL, ".normalThreshold = "),
                                                       .numSamples = static_cast<uint32_t>(host_number(SPATIAL, ".numSamples = ")),
                                                       .samplingRadius = spatial_pixels / SCALE,
                                                       .biasCorrectionMode = host_mode(SPATIAL)};
  const float boil_strength = host_number("const GiPass gi_pass = {", ".boil_strength = ");
  const float boil_switched = std::strtof(host_value("const GiPass gi_pass = {", ".boil_strength = ", true).c_str(), nullptr);
  const auto part_settings = [&]() {
    const bool ours = temporal.depthThreshold == 0.1f && temporal.normalThreshold == 0.6f && temporal.maxHistoryLength == 10 && temporal.enableFallbackSampling == 1
                      && temporal.biasCorrectionMode == RTXDI_GIBiasCorrectionMode::Basic && temporal.maxReservoirAge == 50 && temporal.enablePermutationSampling == 1
                      && spatial.depthThreshold == 0.1f && spatial.normalThreshold == 0.5f && spatial.numSamples == 2 && spatial_pixels == 32.f
                      && spatial.biasCorrectionMode == RTXDI_GIBiasCorrectionMode::Basic && boil_strength == 0.f && boil_switched == 0.35f
                      && host_value(SPATIAL, ".samplingRadius = ").starts_with("32.f / static_cast<float>(constants.bounce_scale)");
    std::printf("   temporal: depth %.2f, normal %.2f, history %u, fallback %u, age %u, permutation %u; spatial: depth %.2f, normal %.2f, samples %u, radius %.0f render pixels; "
                "boiling filter %.2f (the test switch's %.2f)\n", temporal.depthThreshold, temporal.normalThreshold, temporal.maxHistoryLength, temporal.enableFallbackSampling, temporal.maxReservoirAge,
                temporal.enablePermutationSampling, spatial.depthThreshold, spatial.normalThreshold, spatial.numSamples, spatial_pixels, boil_strength, boil_switched);
    // Each text after the one before it.
    const auto in_order = [&](std::initializer_list<const char*> texts) {
      size_t at = 0;
      return std::ranges::all_of(texts, [&](const char* text) { return (at = host.find(text, at)) != std::string::npos; });
    };
    // The history's flag is taken away, and the ambient's state kept, inside the bounce's own requests.
    const bool own_requests = in_order({"const bool gi_raytraced = ", "\n        if (path_traced) {", "constants.flags &= ~PATH_REUSE_HISTORY;", "bounce_sheets = gi_ambient && (constants.flags & PATH_GUIDES) != 0;", "gi_ambient_ = gi_ambient;\r\n        }\r\n"});
    std::printf("   the bounce's requests alone decide on its history: %s\n", own_requests ? "yes" : "NO");
    const bool ordered = in_order({"bool EnsureGi(", "if (!WaitFor(own_value_)) return false;", "gi_reservoirs_.Reset();", "surfaces || Texture(", "UploadNeighborOffsets(list, gi_offsets_.Get()",
                                   "CreateUnorderedAccessView(gi_reservoirs_.Get()"})
                         && in_order({"bool EnsureDi(", "if (!WaitFor(own_value_)) return false;", "failed = \"tile members\"", "failed = \"reservoirs\"", "failed = \"ray origins\"",
                                      "failed = \"light surface's copy\"", "UploadNeighborOffsets(list, di_offsets_.Get()", "DropDi();", "WriteNullDiViews();"});
    std::printf("   the offsets' copies last, the views after the wait: %s\n", ordered ? "yes" : "NO");
    const bool filtered = in_order({"(((gi_off & (2u | 64u | 128u)) == 0 && !gi_exact) ? GI_FILTER_SHOWN : 0u)",
                                    "(((requested & dlaa_bridge::RT_PATH_RECONSTRUCTED) != 0) ? GI_FILTER_RECONSTRUCTED : 0u)", ".boil_strength = gi_exact ? 0.2f : ("});
    std::printf("   the shown light filtered, by Ray Reconstruction's limits with it; with NRD Exact Light the kept samples, by RTXDI's 0.2: %s\n", filtered ? "yes" : "NO");
    std::ifstream row_file(repository + "\\src\\games\\twattila\\rt_scene.hpp", std::ios::binary);
    const std::string rows((std::istreambuf_iterator<char>(row_file)), std::istreambuf_iterator<char>());
    const size_t row = rows.find(".key = \"RayTracedReuseBalanced\"");
    const size_t row_default = rows.find(".default_value = ", row);
    const bool ray_traced = rows.find("float reuse_balanced = 2.f;") != std::string::npos && row != std::string::npos && row_default != std::string::npos
                            && row_default - row < 400 && rows.substr(row_default).starts_with(".default_value = 2.f,");
    std::printf("   the add-on's row starts at Ray Traced: %s\n", ray_traced ? "yes" : "NO");
    return settings_found && ours && ordered && own_requests && filtered && ray_traced;
  };
  CHECK(settings_found);

  // The passes' roles as the host asks RTXDI's context for them.
  rtxdi::ReSTIRGIContext context({.RenderWidth = BOUNCE_WIDTH, .RenderHeight = BOUNCE_HEIGHT});
  context.SetResamplingMode(rtxdi::ReSTIRGI_ResamplingMode::TemporalAndSpatial);
  const RTXDI_GIBufferIndices indices = context.GetBufferIndices();
  const RTXDI_ReservoirBufferParameters layout = rtxdi::CalculateReservoirBufferParameters(BOUNCE_WIDTH, BOUNCE_HEIGHT, rtxdi::CheckerboardMode::Off);
  const uint32_t roles = ((OFFSETS - 1) << 16) | GI_FINAL_VISIBILITY | GI_FINAL_MIS | GI_FILTER_SHOWN | GI_FILTER_RECONSTRUCTED
                         | (indices.temporalResamplingInputBufferIndex != 0 ? GI_TEMPORAL_INPUT : 0u)
                         | (indices.temporalResamplingOutputBufferIndex != 0 ? GI_TEMPORAL_OUTPUT : 0u) | (indices.spatialResamplingInputBufferIndex != 0 ? GI_SPATIAL_INPUT : 0u)
                         | (indices.spatialResamplingOutputBufferIndex != 0 ? GI_SPATIAL_OUTPUT : 0u) | (indices.finalShadingInputBufferIndex != 0 ? GI_FINAL_INPUT : 0u);

  // The resources.
  const std::array<ComPtr<ID3D12Resource>, 2> samples = {texture(BOUNCE_WIDTH, BOUNCE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT), texture(BOUNCE_WIDTH, BOUNCE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT)};
  const std::array<ComPtr<ID3D12Resource>, 2> data = {texture(BOUNCE_WIDTH, BOUNCE_HEIGHT, DXGI_FORMAT_R32G32B32A32_UINT), texture(BOUNCE_WIDTH, BOUNCE_HEIGHT, DXGI_FORMAT_R32G32B32A32_UINT)};
  const std::array<ComPtr<ID3D12Resource>, 2> origins = {texture(BOUNCE_WIDTH, BOUNCE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT), texture(BOUNCE_WIDTH, BOUNCE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT)};
  const std::array<ComPtr<ID3D12Resource>, 2> surfaces = {texture(BOUNCE_WIDTH, BOUNCE_HEIGHT, DXGI_FORMAT_R32G32_UINT), texture(BOUNCE_WIDTH, BOUNCE_HEIGHT, DXGI_FORMAT_R32G32_UINT)};
  const ComPtr<ID3D12Resource> normals = texture(BOUNCE_WIDTH, BOUNCE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const ComPtr<ID3D12Resource> bounce = texture(BOUNCE_WIDTH, BOUNCE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const ComPtr<ID3D12Resource> nrd_direction = texture(BOUNCE_WIDTH, BOUNCE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const ComPtr<ID3D12Resource> nrd_hit_distance = texture(BOUNCE_WIDTH, BOUNCE_HEIGHT, DXGI_FORMAT_R32_FLOAT);
  const ComPtr<ID3D12Resource> positions = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const ComPtr<ID3D12Resource> previous_positions = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
  // The drawn triangles' normals, this frame's and, beside previous_positions, last frame's: none (0) but where a part gives them.
  const ComPtr<ID3D12Resource> geo_normals = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32_UINT);
  const ComPtr<ID3D12Resource> previous_geo_normals = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32_UINT);
  const ComPtr<ID3D12Resource> guide_normals = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const ComPtr<ID3D12Resource> guide_albedo = texture(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM);
  const ComPtr<ID3D12Resource> guide_roughness = texture(WIDTH, HEIGHT, DXGI_FORMAT_R8_UNORM);
  const ComPtr<ID3D12Resource> guide_specular = texture(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM);
  const ComPtr<ID3D12Resource> render_motion = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const ComPtr<ID3D12Resource> sun = texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const ComPtr<ID3D12Resource> fog_sky = [&] {  // the fog's cube, black; without one there is no haze
    const D3D12_HEAP_PROPERTIES properties = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = 1, .Height = 1, .DepthOrArraySize = 6, .MipLevels = 1,
                                      .Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .SampleDesc = {.Count = 1}};
    ComPtr<ID3D12Resource> cube;
    device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&cube));
    return cube;
  }();
  const ComPtr<ID3D12Resource> reservoirs = buffer(uint64_t{layout.reservoirArrayPitch} * rtxdi::c_NumReSTIRGIReservoirBuffers * sizeof(RTXDI_PackedGIReservoir),
                                                   D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
  const ComPtr<ID3D12Resource> offsets = buffer(uint64_t{OFFSETS} * 8, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
  std::vector<float> offset_table(size_t{OFFSETS} * 2);
  // The camera's place (rt_scene.hlsli Camera) and an ambient cube, not even, its w's as Attila's.
  std::array<Float4, 16> sun_texels = {};
  sun_texels[1] = {0.f, CAMERA_HEIGHT, 0.f, 1.f};
  for (int face = 0; face < 6; ++face) sun_texels[3 + face] = {6.f, 6.f, 6.f, 1.f};
  sun_texels[5] = {10.f, 10.f, 10.f, 1.f};
  sun_texels[6] = {2.f, 2.f, 2.f, 1.f};
  sun_texels[4].w = 1.44f;
  for (size_t texel = 0; texel < tw_haze::MISTY_HIGH.size(); ++texel) {  // read with PATH_REFLECT_FOG alone
    const auto& [x, y, z, w] = tw_haze::MISTY_HIGH[texel];
    sun_texels[tw_haze::FOG_TEXEL + texel] = {x, y, z, w};
  }
  {
    std::vector<uint8_t> pairs(offset_table.size());
    rtxdi::FillNeighborOffsetBuffer(pairs.data(), OFFSETS, ReSTIRDI_SpatialSamplingMode::LowDiscrepancy);
    std::ranges::transform(pairs, offset_table.begin(), [](uint8_t value) { return static_cast<float>(static_cast<int8_t>(value)) / 127.f; });
    const ComPtr<ID3D12Resource> staging = upload(offset_table.data(), offset_table.size() * 4);
    list->CopyBufferRegion(offsets.Get(), 0, staging.Get(), 0, offset_table.size() * 4);
    execute();
    fill(sun.Get(), sun_texels.data(), sizeof(Float4));
    const std::vector<Float4> up(size_t{WIDTH} * HEIGHT, {0.f, 1.f, 0.f, 0.f});
    fill(guide_normals.Get(), up.data(), sizeof(Float4));
    const std::vector<uint32_t> none(size_t{WIDTH} * HEIGHT);
    fill(geo_normals.Get(), none.data(), sizeof(none[0]));
    fill(previous_geo_normals.Get(), none.data(), sizeof(none[0]));
  }
  bound = {{"reuse_samples", {samples[0].Get(), samples[1].Get()}},
           {"reuse_data", {data[0].Get(), data[1].Get()}},
           {"surface_origins", {origins[0].Get(), origins[1].Get()}},
           {"gi_surfaces", {surfaces[0].Get(), surfaces[1].Get()}},
           {"surface_normal", {normals.Get()}},
           {"bounce", {bounce.Get()}},
           {"nrd_direction", {nrd_direction.Get()}},
           {"nrd_hit_distance", {nrd_hit_distance.Get()}},
           {"positions", {positions.Get()}},
           {"made_positions", {positions.Get()}},
           {"previous_positions", {previous_positions.Get()}},
           {"geo_normals", {geo_normals.Get()}},
           {"previous_geo_normals", {previous_geo_normals.Get()}},
           {"guide_normals", {guide_normals.Get()}},
           {"guide_albedo", {guide_albedo.Get()}},
           {"guide_roughness", {guide_roughness.Get()}},
           {"guide_specular_albedo", {guide_specular.Get()}},
           {"render_motion", {render_motion.Get()}},
           {"sun", {sun.Get()}},
           {"fog_sky", {fog_sky.Get()}},
           {"gi_reservoirs", {reservoirs.Get()}},
           {"gi_offsets", {offsets.Get()}}};
  // The ambient cube's light from `direction`, and the game's ambient on an open surface facing `normal` (rt_sky.hlsli AmbientCube,
  // OpenSky; the faces are grey).
  const auto cube = [&](std::array<double, 3> direction) {
    double light = 0.0;
    for (size_t axis = 0; axis < 3; ++axis) light += direction[axis] * direction[axis] * sun_texels[3 + (2 * axis) + ((direction[axis] < 0.0) ? 1 : 0)].y;
    return light;
  };
  const auto open_sky = [&](std::array<float, 3> normal) {
    const double length = std::sqrt((normal[0] * normal[0]) + (16.0 * normal[1] * normal[1]) + (normal[2] * normal[2]));
    return cube({normal[0] / length, 4.0 * normal[1] / length, normal[2] / length}) * sun_texels[4].w;
  };
  // The materials' guides by render pixel.
  struct Material {
    std::array<uint8_t, 4> albedo = {128, 128, 128, 255};
    uint8_t roughness = 255;
    std::array<uint8_t, 4> specular = {10, 10, 10, 255};
  };
  const auto fill_materials = [&](const std::function<Material(uint32_t, uint32_t)>& material_at) {
    std::vector<std::array<uint8_t, 4>> albedo(size_t{WIDTH} * HEIGHT);
    std::vector<uint8_t> roughness(albedo.size());
    std::vector<std::array<uint8_t, 4>> specular(albedo.size());
    for (uint32_t y = 0; y < HEIGHT; ++y) {
      for (uint32_t x = 0; x < WIDTH; ++x) {
        const Material material = material_at(x, y);
        const size_t index = (size_t{y} * WIDTH) + x;
        albedo[index] = material.albedo;
        roughness[index] = material.roughness;
        specular[index] = material.specular;
      }
    }
    fill(guide_albedo.Get(), albedo.data(), 4);
    fill(guide_roughness.Get(), roughness.data(), 1);
    fill(guide_specular.Get(), specular.data(), 4);
  };
  const auto fill_material = [&](const Material& material) { fill_materials([&](uint32_t, uint32_t) { return material; }); };
  fill_material({});

  Pass made;
  Pass made_positions;
  Pass temporal_pass;
  Pass temporal_narrow;
  Pass spatial_pass;
  Pass temporal_raytraced;
  Pass spatial_raytraced;
  Pass final_pass;
  Pass paths;
  Pass final_nrd;
  Pass final_fresh;
  Pass paths_nrd;
  Pass rays_nrd;
  Pass rays_far;
  Pass one_ray;
  Pass one_ray_sharc;
  Pass paths_general;
  const std::array<Pass*, 10> passes = {&made, &made_positions, &temporal_pass, &temporal_narrow, &spatial_pass, &temporal_raytraced, &spatial_raytraced, &final_pass, &final_nrd, &final_fresh};
  struct PassSource {
    std::string file;
    std::vector<std::wstring> defines;
    Pass* pass;
  };
  const std::string helper = "src\\games\\twattila\\dlaa_helper\\";
  const std::array<PassSource, 17> sources = {{{"test\\tw_rt_gi\\samples.cs_6_5.hlsl", {}, &made},
                                              {"test\\tw_rt_gi\\samples.cs_6_5.hlsl", {L"POSITIONS"}, &made_positions},
                                              {helper + "rt_gi_temporal.hlsl", {}, &temporal_pass},
                                              {helper + "rt_gi_temporal.hlsl", {L"CONTROL_BOIL_NARROW"}, &temporal_narrow},
                                              {helper + "rt_gi_spatial.hlsl", {}, &spatial_pass},
                                              {helper + "rt_gi_temporal.hlsl", {L"GI_BIAS_RAYTRACED"}, &temporal_raytraced},
                                              {helper + "rt_gi_spatial.hlsl", {L"GI_BIAS_RAYTRACED"}, &spatial_raytraced},
                                              {helper + "rt_gi_final.hlsl", {}, &final_pass},
                                              {helper + "rt_path.cs_6_5.hlsl", {L"GI_RTXDI", L"PATH_ONE_SAMPLE"}, &paths},
                                              {helper + "rt_gi_final.hlsl", {L"NRD_SH"}, &final_nrd},
                                              {helper + "rt_gi_final.hlsl", {L"CONTROL_GI_FRESH"}, &final_fresh},
                                              {helper + "rt_path.cs_6_5.hlsl", {L"NRD_HIT_CLAMP", L"PATH_ONE_SAMPLE"}, &paths_nrd},
                                              {helper + "rt_bounce.cs_6_5.hlsl", {}, &rays_nrd},
                                              {helper + "rt_bounce.cs_6_5.hlsl", {L"HIT_DISTANCE_WORLD"}, &rays_far},
                                              {helper + "rt_path.cs_6_5.hlsl", {L"PATH_ONE_SAMPLE"}, &one_ray},
                                              {helper + "rt_path.cs_6_5.hlsl", {L"SHARC", L"SHARC_QUERY=1", L"PATH_ONE_SAMPLE"}, &one_ray_sharc},
                                              {helper + "rt_path.cs_6_5.hlsl", {}, &paths_general}}};
  // Whether `mutant` changes `source`: the bridge's and the scene's text in every pass, the moved surfaces' in the ray-traced ones, the paths', the
  // Rays step's and a pass's own in that one; the general build runs in part 34 alone. The one ray's faults (part 25) in its own two passes
  // alone, and theirs in no other part;
  // the drawn triangle's rule (part 35) in the paths alone.
  const auto changes = [&](const Mutant& mutant, const PassSource& source) {
    const std::string changed = mutant.file;
    if (mutant.part == 25) return (changed == "rt_path.hlsli" && source.pass == &one_ray) || (changed == "rt_sharc_path.hlsli" && source.pass == &one_ray_sharc);
    if (source.pass == &one_ray || source.pass == &one_ray_sharc) return false;
    const bool paths_text = changed == "rt_path.hlsli" || changed == "rt_smoke_rays.hlsli" || changed == "rt_smoke_lit.hlsli";
    if (source.pass == &paths_general) return mutant.part == 34 && paths_text;
    const bool is_pass = source.file.find("rt_gi_") != std::string::npos;
    if (changed == "rt_gi_bridge.hlsli" || (changed == "rt_scene.hlsli" && mutant.part != 35)) return is_pass;
    if (changed == "rt_surface_moved.hlsli" || changed == "rt_camera.hlsli") return is_pass && source.defines == std::vector<std::wstring>{L"GI_BIAS_RAYTRACED"};
    if (paths_text || changed == "rt_scene.hlsli") return source.file.find("rt_path.cs") != std::string::npos;
    if (changed == "rt_bounce.cs_6_5.hlsl" || changed == "rt_path.cs_6_5.hlsl") return source.file.ends_with(changed);
    if (changed == "rt_pt_boiling.hlsli") return source.defines == std::vector<std::wstring>{L"CONTROL_BOIL_NARROW"};
    return is_pass && source.file.ends_with(changed);
  };
  const auto make_passes = [&](const Mutant* mutant) {
    return std::ranges::all_of(sources, [&](const PassSource& source) {
      return make_pass(source.file, source.defines, (mutant != nullptr && changes(*mutant, source)) ? mutant : nullptr, source.pass);
    });
  };

  const Scene far_below = level_plane(0.f, -100.f, 0.f, 1.f);  // nothing over the ground
  const Scene ceiling = level_plane(1400.f, 2.f, 10.f, 1500.f);
  const Scene near_ceiling = level_plane(0.f, 2.f, 10.f, 1500.f);
  const Scene low_ceiling = level_plane(0.f, 0.1f, 10.f, 1500.f);
  const Scene high_ceiling = level_plane(0.f, 6.f, 10.f, 3000.f);
  const Scene card = level_plane(0.f, 1.f, 10.f, 1500.f);
  const Scene high_card = level_plane(0.f, 110.f, 10.f, 1500.f);  // over the texels' own samples, 100 m up
  const Scene grass = level_plane(0.f, 0.1f, 10.f, 1500.f, 0x20);        // rt_scene.hlsli GRASS_STILL's
  const Scene near_wall = level_plane(0.f, 12.f, 10.f, 200000.f);  // over the camera, so no pixel shows it
  const Scene far_wall = level_plane(0.f, 3000.f, 10.f, 200000.f);
  const Scene plate = level_plane(-1500.f, 0.3f, 10.f, 1500.f);
  const Scene plate_eye = level_plane(-1500.f, 0.3f - CAMERA_HEIGHT, 10.f, 1500.f);

  // One run of frames. The camera looks down from `height`, its picture's left and top edges at `left` and `top` (metres, in x and
  // z); a frame's scene, samples and settings by `step`.
  struct Step {
    Sample sample = Sample::Sky;
    float left = LEFT;
    float previous_left = LEFT;
    float top = 0.f;
    float previous_top = 0.f;
    float height = CAMERA_HEIGHT;
    float previous_height = CAMERA_HEIGHT;
    float range = 2000.f;                   // the first rays' reach
    std::array<float, 2> object_motion = {};  // the shared motion everywhere, in render pixels (with moved)
    bool moved = false;
    float drift = 0.f;                      // the camera's way in z a frame (by_band), metres
    float body = 0.f;                       // the ground's height, the same picture of it
    float body_speed = 0.f;                 // its way up since last frame, in the shared motion (with moved)
    bool two_channels = false;              // the shared motion has no change of depth
    bool ray_traced = false;                // the ray-traced bias correction
    bool from_eye = false;                  // places from the camera (at `height`), the scene too
    std::array<float, 4> eye = {};          // the camera's own place and the world's units a metre (PathConstants' eye); w 0: not sent
    bool history = true;
    bool haze = false;                      // the game's fog on the first parts (PATH_REFLECT_FOG)
    uint32_t more_roles = 0;                // GiPass::roles' bits beside the host's
    float plant = 1.f;
    std::array<float, 3> direction = {0.f, 1.f, 0.f};
    std::array<float, 3> light = {1.f, 1.f, 1.f};
    float ceiling = 2.f;                    // metres over the ground (Sample::Ceiling)
    float plate_end = 0.f;                  // Sample::Plate lies over x < this
    uint32_t plate_share = 255;             // of 255, what is left of it
    uint32_t spatial_samples = UINT32_MAX;  // the host's
    float boil = -1.f;                      // the host's
    Pass* traced = nullptr;                 // the paths in place of the made samples; paths_nrd and paths_general: those alone, no reservoir
    bool nrd = false;                       // PATH_NRD: paths_nrd tells its rays' directions
    std::array<Float4, 4> hits_view = {};   // where they look a hit up in last frame's picture
    uint32_t face = 0;                      // every pixel's drawn normal, both frames' (tw_drawn_normal.hpp)
    bool paths = false;                     // the samples are the paths' own (rt_path), not samples.cs_6_5.hlsl's
    bool even_sky = false;                  // the ambient cube the same from every side
  };
  uint32_t frame = 0;
  const Mutant* planted = nullptr;  // the control that runs
  // The host's source, LF, with the running control's text in it where that is the host's.
  const auto host_with_fault = [&]() {
    std::string text = host;
    std::erase(text, '\r');
    if (planted != nullptr && std::strcmp(planted->file, "rt_d3d12.hpp") == 0) {
      const size_t at = text.find(planted->from);
      if (at == std::string::npos || text.find(planted->from, at + 1) != std::string::npos) {
        std::printf("FAIL: rt_d3d12.hpp has not the text of the fault \"%s\" once\n", planted->name);
        std::exit(1);
      }
      text.replace(at, planted->from.size(), planted->to);
    }
    return text;
  };
  std::array<float, 4> positions_view = {1e30f, 1e30f, 1e30f, 1e30f};
  bool positions_moved = false;
  bool places_from_eye = false;
  bool sky_even = false;
  uint32_t drawn_face = 0;
  std::optional<std::array<float, 3>> even_motion;  // what render_motion holds everywhere
  const Scene* bound_scene = nullptr;
  const auto run_frame = [&](const Scene& scene, const Step& step) {
    if (&scene != bound_scene) {
      for (Pass* pass : passes) bind_pass(pass, scene.tlas.Get());
      bound_scene = &scene;
    }
    if (step.paths) bind_pass(&paths, scene.tlas.Get());
    if (step.face != drawn_face) {
      drawn_face = step.face;
      const std::vector<uint32_t> faces(size_t{WIDTH} * HEIGHT, drawn_face);
      fill(geo_normals.Get(), faces.data(), sizeof(faces[0]));
      fill(previous_geo_normals.Get(), faces.data(), sizeof(faces[0]));
    }
    if (step.from_eye != places_from_eye || step.even_sky != sky_even) {
      places_from_eye = step.from_eye;
      sky_even = step.even_sky;
      std::array<Float4, 16> texels = sun_texels;
      if (places_from_eye) texels[1] = {0.f, 0.f, 0.f, 1.f};
      if (sky_even) texels[5] = texels[6] = texels[7];
      fill(sun.Get(), texels.data(), sizeof(Float4));
      positions_view = {1e30f, 1e30f, 1e30f, 1e30f};
    }
    const float ground = step.body - (step.from_eye ? step.height : 0.f);
    // A texel's size on the ground.
    const auto texel_size = [](float height) { return TEXEL * height / CAMERA_HEIGHT; };
    // The ground's part of the picture under a body nearer to the camera, about the picture's middle.
    const float texel = texel_size(step.height - step.body);
    const float ground_left = step.left + (0.5f * BOUNCE_WIDTH * (texel_size(step.height) - texel));
    const float ground_top = step.top + (0.5f * BOUNCE_HEIGHT * (texel_size(step.height) - texel));
    // Last frame's positions as the host keeps them: a copy of what the last frame had.
    if (positions_moved) {
      list->CopyResource(previous_positions.Get(), positions.Get());
      execute();
    }
    const std::array<float, 4> view = {step.left, step.top, step.height, step.body};
    positions_moved = positions_view != view;
    if (positions_moved) {
      positions_view = view;
      set(&made_positions, "Samples", "ground_left", ground_left);
      set(&made_positions, "Samples", "ground_top", ground_top);
      set(&made_positions, "Samples", "ground_height", ground);
      set(&made_positions, "Samples", "texel_size", texel / SCALE);
      set(&made_positions, "Samples", "view_distance", step.height - step.body);
      dispatch(&made_positions, WIDTH, HEIGHT);
    }
    // Its place then and now under the camera's own: last frame's view depth less this one's.
    const std::array<float, 3> shared_motion = {step.object_motion[0], step.object_motion[1], step.previous_height - step.height + step.body_speed};
    if (step.moved && (step.body_speed > 0.f || even_motion != shared_motion)) {
      even_motion = (step.body_speed > 0.f) ? std::nullopt : std::optional(shared_motion);
      std::vector<Float4> motion(size_t{WIDTH} * HEIGHT, {shared_motion[0], shared_motion[1], shared_motion[2], 0.f});
      if (step.body_speed > 0.f) {
        const float distance = step.height - step.body;
        const float farther = (distance / (distance + step.body_speed)) - 1.f;
        for (uint32_t y = 0; y < HEIGHT; ++y) {
          for (uint32_t x = 0; x < WIDTH; ++x) motion[size_t{y} * WIDTH + x] = {(x + 0.5f - (0.5f * WIDTH)) * farther, (y + 0.5f - (0.5f * HEIGHT)) * farther, shared_motion[2], 0.f};
        }
      }
      fill(render_motion.Get(), motion.data(), sizeof(motion[0]));
    }
    ++frame;
    const uint32_t parity = frame & 1u;
    // clip = (dot((p, 1), row 0), ...): x and z of the ground over the bounce's half size, z's up the screen; w the height under
    // the camera.
    const auto camera = [&](float left, float top, float height) {
      const float half_x = 0.5f * BOUNCE_WIDTH * texel_size(height);
      const float half_z = 0.5f * BOUNCE_HEIGHT * texel_size(height);
      return std::array<Float4, 4>{{{height / half_x, 0.f, 0.f, -(left + half_x) * height / half_x},
                                    {0.f, 0.f, -height / half_z, (top + half_z) * height / half_z},
                                    {0.f, 0.f, 0.f, 1.f},
                                    {0.f, -1.f, 0.f, height - (step.from_eye ? step.height : 0.f)}}};
    };
    const GiPass gi_pass = [&] {
      GiPass filled = {.temporal = temporal, .spatial = spatial, .block_row_pitch = layout.reservoirBlockRowPitch, .array_pitch = layout.reservoirArrayPitch,
                       .boil_strength = (step.boil >= 0.f) ? step.boil : boil_strength, .roles = roles | step.more_roles};
      filled.temporal.uniformRandomNumber = rtxdi::JenkinsHash(frame);
      if (step.spatial_samples != UINT32_MAX) filled.spatial.numSamples = step.spatial_samples;
      if (step.moved) filled.roles |= GI_OBJECT_MOTION | (step.two_channels ? 0u : GI_OBJECT_DEPTH);
      if (step.ray_traced) filled.temporal.biasCorrectionMode = filled.spatial.biasCorrectionMode = RTXDI_GIBiasCorrectionMode::Raytraced;
      return filled;
    }();
    std::vector<Pass*> run = {step.paths ? &paths : ((step.traced != nullptr) ? step.traced : &made), step.ray_traced ? &temporal_raytraced : &temporal_pass, step.ray_traced ? &spatial_raytraced : &spatial_pass, &final_pass};
    const bool reused = step.traced != &paths_nrd && step.traced != &paths_general;
    if (!reused) run.resize(1);
    for (Pass* pass : run) {
      set(pass, "Settings", "frame", frame);
      set(pass, "Settings", "width", WIDTH);
      set(pass, "Settings", "height", HEIGHT);
      set(pass, "Paths", "view_projection", camera(step.left, step.top, step.height));
      set(pass, "Paths", "previous_view_projection", camera(step.previous_left, step.previous_top, step.previous_height));
      set(pass, "Paths", "bounce_width", BOUNCE_WIDTH);
      set(pass, "Paths", "bounce_height", BOUNCE_HEIGHT);
      set(pass, "Paths", "bounce_scale", SCALE);
      set(pass, "Paths", "path_flags", PATH_TRACING | PATH_GUIDES | (reused ? PATH_REUSE : 0u) | PATH_AMBIENT | PATH_KEEP_CUBE | ((pass == step.traced) ? PATH_HISTORY_VALID : 0u) | (step.history ? PATH_REUSE_HISTORY : 0u) | ((parity != 0) ? PATH_REUSE_PARITY : 0u)
                                               | (step.haze ? PATH_REFLECT_FOG : 0u) | (step.nrd ? PATH_NRD : 0u));
      set(pass, "Paths", "bounce_range", step.range);
      set(pass, "Paths", "sky_range", step.range);
      set(pass, "Paths", "eye", step.eye);
      if (pass != run.front()) std::memcpy(pass->mapped["GiPass"], &gi_pass, sizeof(gi_pass));
    }
    if (step.paths) {
      set(&paths, "Paths", "path_samples", 1u);
      set(&paths, "Paths", "path_bounces", 1u);
    }
    if (step.traced != nullptr) {
      set(step.traced, "Paths", "previous_view_projection", step.hits_view);
      for (Pass* pass : run) dispatch(pass);
      return parity;
    }
    set(&made, "Samples", "sample_kind", step.sample);
    set(&made, "Samples", "ceiling_height", step.ceiling);
    set(&made, "Samples", "plant_scale", step.plant);
    set(&made, "Samples", "ground_left", ground_left);
    set(&made, "Samples", "given_direction", step.direction);
    set(&made, "Samples", "texel_size", texel);
    set(&made, "Samples", "ground_top", ground_top);
    set(&made, "Samples", "ground_height", ground);
    set(&made, "Samples", "view_distance", step.height - step.body);
    set(&made, "Samples", "given_light", step.light);
    set(&made, "Samples", "plate_end", step.plate_end);
    set(&made, "Samples", "plate_share", step.plate_share);
    for (Pass* pass : run) dispatch(pass);
    return parity;
  };
  const auto mean_bounce = [&]() {
    std::vector<Float4> texels;
    read(bounce.Get(), &texels);
    double sum = 0.0;
    for (const Float4& texel : texels) sum += texel.y;
    return sum / static_cast<double>(texels.size());
  };
  // The reservoirs' array of `role` (GI_TEMPORAL_OUTPUT, GI_SPATIAL_OUTPUT) by texel.
  const auto read_reservoirs = [&](uint32_t role) {
    std::vector<RTXDI_PackedGIReservoir> stored;
    read(reservoirs.Get(), &stored);
    std::vector<RTXDI_PackedGIReservoir> texels(TEXELS);
    const size_t first = ((roles & role) != 0u) ? layout.reservoirArrayPitch : 0u;
    for (uint32_t y = 0; y < BOUNCE_HEIGHT; ++y) {
      for (uint32_t x = 0; x < BOUNCE_WIDTH; ++x) {
        texels[size_t{y} * BOUNCE_WIDTH + x] =
            stored[first + size_t{y / RTXDI_RESERVOIR_BLOCK_SIZE} * layout.reservoirBlockRowPitch
                   + size_t{x / RTXDI_RESERVOIR_BLOCK_SIZE} * RTXDI_RESERVOIR_BLOCK_SIZE * RTXDI_RESERVOIR_BLOCK_SIZE
                   + size_t{y % RTXDI_RESERVOIR_BLOCK_SIZE} * RTXDI_RESERVOIR_BLOCK_SIZE + x % RTXDI_RESERVOIR_BLOCK_SIZE];
      }
    }
    return texels;
  };
  // The texel RTXDI's permutation of this frame names for `texel` (Utils/ReservoirAddressing.hlsli RTXDI_ApplyPermutationSampling).
  const auto permuted = [&](std::array<int, 2> texel) {
    const uint32_t number = rtxdi::JenkinsHash(frame);
    const std::array<int, 2> offset = {static_cast<int>(number & 3u), static_cast<int>((number >> 2) & 3u)};
    return std::array<int, 2>{((texel[0] + offset[0]) ^ 3) - offset[0], ((texel[1] + offset[1]) ^ 3) - offset[1]};
  };
  // The furnace's mean over its last 32 of 64 frames.
  const auto furnace = [&](const Scene& scene, const Step& step) {
    double sum = 0.0;
    for (int index = 0; index < 64; ++index) {
      Step now = step;
      now.history = index > 0;
      run_frame(scene, now);
      if (index >= 32) sum += mean_bounce();
    }
    return sum / 32.0;
  };
  constexpr double FURNACE_TOLERANCE = 0.005;  // G-3's bar

  const auto half_float = [](uint32_t bits) {
    const uint32_t exponent = (bits >> 10) & 31u;
    const double mantissa = bits & 1023u;
    return (exponent == 0) ? std::ldexp(mantissa, -24) : std::ldexp(1.0 + (mantissa / 1024.0), static_cast<int>(exponent) - 15);
  };
  const auto part_paths = [&]() {
    bind_pass(&paths, far_below.tlas.Get());
    run_frame(far_below, {.sample = Sample::None, .history = false});  // the positions
    set(&paths, "Settings", "frame", frame);
    set(&paths, "Settings", "width", WIDTH);
    set(&paths, "Settings", "height", HEIGHT);
    set(&paths, "Paths", "bounce_width", BOUNCE_WIDTH);
    set(&paths, "Paths", "bounce_height", BOUNCE_HEIGHT);
    set(&paths, "Paths", "bounce_scale", SCALE);
    set(&paths, "Paths", "path_flags", PATH_TRACING | PATH_GUIDES | PATH_REUSE | PATH_AMBIENT | PATH_KEEP_CUBE);
    set(&paths, "Paths", "path_samples", 1u);
    set(&paths, "Paths", "path_bounces", 1u);
    set(&paths, "Paths", "bounce_range", 10.f);
    set(&paths, "Paths", "sky_range", 10.f);
    dispatch(&paths);
    std::vector<Float4> hits;
    std::vector<Float4> starts;
    std::vector<std::array<uint32_t, 4>> lights;
    read(samples[0].Get(), &hits);
    read(origins[0].Get(), &starts);
    read(data[0].Get(), &lights);
    double worst_distance = 0.0;
    double worst_weight = 0.0;
    double worst_light = 0.0;
    double cosine_sum = 0.0;
    for (size_t index = 0; index < TEXELS; ++index) {
      const double x = double{hits[index].x} - starts[index].x;
      const double y = double{hits[index].y} - starts[index].y;
      const double z = double{hits[index].z} - starts[index].z;
      const double length = std::sqrt(x * x + y * y + z * z);
      const double cosine = y / length;
      worst_distance = std::max(worst_distance, std::abs(length / 50000.0 - 1.0));
      worst_weight = std::max(worst_weight, std::abs(hits[index].w * cosine / PI - 1.0));
      cosine_sum += cosine;
      // The sky's light by the ray's direction alone (SkyLight under Kept Cube): no surface's calibration in it.
      worst_light = std::max(worst_light, std::abs(half_float(lights[index][0] & 0xFFFFu) / (cube({x / length, y / length, z / length}) * sun_texels[4].w) - 1.0));
    }
    const double cosine_mean = cosine_sum / TEXELS;
    std::printf("   off 50 km by %.2g at most, W x cosine / pi off 1 by %.2g at most, mean cosine %.4f (2 / 3), light off the cube's by %.2g at most\n", worst_distance, worst_weight, cosine_mean,
                worst_light);
    // The ground's rays reach 1e-3 of cosine now and then: float's own error of W there.
    return worst_distance < 1e-4 && worst_weight < 2e-2 && std::abs(cosine_mean - 2.0 / 3.0) < 2e-3 && worst_light < 2e-3;
  };
  const auto part_furnace = [&]() {
    const double sky = furnace(far_below, {.sample = Sample::Sky});
    constexpr float FAR_LEFT = 1400.f - 0.5f * BOUNCE_WIDTH * TEXEL;
    const double under = furnace(ceiling, {.sample = Sample::Ceiling, .left = FAR_LEFT, .previous_left = FAR_LEFT});
    const double under_near = furnace(near_ceiling, {.sample = Sample::Ceiling});
    const double under_traced = furnace(near_ceiling, {.sample = Sample::Ceiling, .ray_traced = true});
    run_frame(low_ceiling, {.sample = Sample::Ceiling, .history = false, .ceiling = 0.1f, .spatial_samples = 0});
    const double under_low = mean_bounce();
    std::printf("   the sky %.5f, the ceiling %.5f, at the origin %.5f (Ray Traced %.5f), 0.1 m up %.5f (1 +- %.3f)\n", sky, under, under_near, under_traced, under_low, FURNACE_TOLERANCE);
    return std::ranges::all_of(std::array{sky, under, under_near, under_traced, under_low}, [](double mean) { return std::abs(mean - 1.0) <= FURNACE_TOLERANCE; });
  };
  const auto part_haze = [&]() {
    double known = 0.0;
    size_t counted = 0;
    for (size_t index = 0; index < TEXELS; index += 1009, ++counted) {
      const std::array<double, 3> place = {LEFT + ((static_cast<double>(index % BOUNCE_WIDTH) + 0.5) * TEXEL), 0.0, (static_cast<double>(index / BOUNCE_WIDTH) + 0.5) * TEXEL};
      known += tw_haze::ArrivingFromPlane(tw_haze::MISTY_HIGH, {0.0, CAMERA_HEIGHT, 0.0}, place, 6.0, 1.0);
    }
    known /= static_cast<double>(counted);
    const double basic = furnace(high_ceiling, {.sample = Sample::Ceiling, .haze = true, .ceiling = 6.f});
    const double traced = furnace(high_ceiling, {.sample = Sample::Ceiling, .ray_traced = true, .haze = true, .ceiling = 6.f});
    // One frame's samples as the reflections take them, without a history: each texel's own.
    frame = 100;
    run_frame(high_ceiling, {.sample = Sample::Ceiling, .history = false, .haze = true, .more_roles = GI_COPY, .ceiling = 6.f});
    std::vector<Float4> places;
    std::vector<std::array<uint32_t, 4>> lights;
    read(samples[1].Get(), &places);
    read(data[1].Get(), &lights);
    double worst = 0.0;
    size_t lit = 0;
    for (size_t index = 0; index < TEXELS; ++index) {
      const tw_haze::Place hit = {places[index].x, places[index].y, places[index].z};
      if (!(places[index].w > 0.f) || hit[1] > 6.1) continue;  // the few that meet the sky, over the ceiling's edge
      const tw_haze::Place start = {LEFT + ((static_cast<double>(index % BOUNCE_WIDTH) + 0.5) * TEXEL), 0.0, (static_cast<double>(index / BOUNCE_WIDTH) + 0.5) * TEXEL};
      const double light = (0.2126 * half_float(lights[index][0] & 0xFFFFu)) + (0.7152 * half_float(lights[index][0] >> 16)) + (0.0722 * half_float(lights[index][1] & 0xFFFFu));
      worst = std::max(worst, std::abs((light / tw_haze::Arriving(tw_haze::MISTY_HIGH, {0.0, CAMERA_HEIGHT, 0.0}, start, hit, 1.0)) - 1.0));
      ++lit;
    }
    std::printf("   the ceiling through the haze %.5f (Ray Traced %.5f), known %.5f (+- 1 %%); the reflections' copy: %zu texels, the worst off its way's light by %.3f %% (1)\n", basic, traced, known, lit,
                100.0 * worst);
    return std::abs((basic / known) - 1.0) <= 0.01 && std::abs((traced / known) - 1.0) <= 0.01 && known > 1.1 && lit > TEXELS / 2 && worst <= 0.01;
  };
  const auto part_motion = [&]() {
    // The share of the inner texels that hold last frame's sample of the texel the permutation names around `motion` (texels) from
    // them. A sample names its texel: 100 m over it.
    const auto exact = [&](const Step& after, std::array<int, 2> motion) {
      run_frame(far_below, {.sample = Sample::Own, .history = false, .spatial_samples = 0, .boil = 0.f});
      run_frame(far_below, after);
      const std::vector<RTXDI_PackedGIReservoir> kept = read_reservoirs(GI_TEMPORAL_OUTPUT);
      size_t right = 0;
      for (int y = 32; y < static_cast<int>(BOUNCE_HEIGHT) - 32; ++y) {
        for (int x = 32; x < static_cast<int>(BOUNCE_WIDTH) - 32; ++x) {
          const RTXDI_PackedGIReservoir& reservoir = kept[size_t{BOUNCE_WIDTH} * y + x];
          const std::array<int, 2> from = permuted({x + motion[0], y + motion[1]});
          right += (reservoir.weight > 0.f && std::abs((reservoir.position[0] - LEFT) / TEXEL - (from[0] + 0.5)) < 0.1
                    && std::abs(reservoir.position[2] / TEXEL - (from[1] + 0.5)) < 0.1) ? 1 : 0;
        }
      }
      return static_cast<double>(right) / (double{BOUNCE_HEIGHT - 64} * (BOUNCE_WIDTH - 64));
    };
    const double camera_moved = exact({.sample = Sample::None, .left = LEFT + (8 * TEXEL), .top = 5 * TEXEL, .spatial_samples = 0, .boil = 0.f}, {8, 5});
    // The ground 6 texels to the right and 7 up under a still camera: it was there, in render pixels.
    const double ground_moved =
        exact({.sample = Sample::None, .object_motion = {-6.f * SCALE, 7.f * SCALE}, .moved = true, .spatial_samples = 0, .boil = 0.f}, {-6, 7});
    // From 10.8 m down to 10 over the same middle: the depth differs by 8 %, against the motion's sign by 15 (RTXDI's test: 10).
    constexpr float FAR_HEIGHT = 10.8f;
    constexpr float FAR_LEFT = LEFT * FAR_HEIGHT / CAMERA_HEIGHT;
    constexpr float FAR_TOP = -0.5f * BOUNCE_HEIGHT * TEXEL * (FAR_HEIGHT - CAMERA_HEIGHT) / CAMERA_HEIGHT;
    run_frame(far_below, {.sample = Sample::Own, .left = FAR_LEFT, .top = FAR_TOP, .height = FAR_HEIGHT, .history = false, .spatial_samples = 0, .boil = 0.f});
    run_frame(far_below, {.sample = Sample::None, .previous_left = FAR_LEFT, .previous_top = FAR_TOP, .previous_height = FAR_HEIGHT, .spatial_samples = 0, .boil = 0.f});
    const std::vector<RTXDI_PackedGIReservoir> nearer = read_reservoirs(GI_TEMPORAL_OUTPUT);
    size_t found = 0;
    double farthest = 0.0;
    for (uint32_t y = 0; y < BOUNCE_HEIGHT; ++y) {
      for (uint32_t x = 0; x < BOUNCE_WIDTH; ++x) {
        const RTXDI_PackedGIReservoir& reservoir = nearer[size_t{y} * BOUNCE_WIDTH + x];
        if (!(reservoir.weight > 0.f)) continue;
        ++found;
        farthest = std::max({farthest, std::abs((reservoir.position[0] - LEFT) / TEXEL - (x + 0.5)), std::abs(reservoir.position[2] / TEXEL - (y + 0.5))});
      }
    }
    const double share = static_cast<double>(found) / TEXELS;
    constexpr double FARTHEST = 3.51 * FAR_HEIGHT / CAMERA_HEIGHT;  // the permutation's 3 and the rounding's half, of last frame's texels
    // A body that came 2 m nearer to a still camera, 12 m to 10: found by its own change of depth alone (RTXDI's test: 10 %). Found: the sample of
    // its own place. RTXDI's last try takes the texel's own last sample without any test (GI/TemporalResampling.hlsli:77-81), which is another place's.
    const auto body_found = [&](bool two_channels) {
      run_frame(far_below, {.sample = Sample::Own, .body = -2.f, .history = false, .spatial_samples = 0, .boil = 0.f});
      run_frame(far_below, {.sample = Sample::None, .moved = true, .body_speed = 2.f, .two_channels = two_channels, .spatial_samples = 0, .boil = 0.f});
      const std::vector<RTXDI_PackedGIReservoir> kept = read_reservoirs(GI_TEMPORAL_OUTPUT);
      size_t right = 0;
      for (size_t index = 0; index < TEXELS; ++index) {
        const double off_x = std::abs((kept[index].position[0] - LEFT) / TEXEL - (static_cast<double>(index % BOUNCE_WIDTH) + 0.5));
        const double off_y = std::abs(kept[index].position[2] / TEXEL - (static_cast<double>(index / BOUNCE_WIDTH) + 0.5));
        right += (kept[index].weight > 0.f && std::max(off_x, off_y) <= 3.51 * 12.0 / CAMERA_HEIGHT) ? 1 : 0;
      }
      return static_cast<double>(right) / TEXELS;
    };
    const double body_share = body_found(false);
    const double body_share_without = body_found(true);
    std::printf("   a body 2 m nearer: %.4f find it (> 0.99), %.4f by the camera's change of depth (< 0.01)\n", body_share, body_share_without);
    // The history's length: this frame's one sample over the most a kept reservoir counts.
    for (int index = 0; index < 24; ++index) run_frame(far_below, {.sample = Sample::Own, .history = index > 0, .more_roles = GI_COPY});
    std::vector<std::array<uint32_t, 4>> counts;
    read(data[1].Get(), &counts);
    std::map<uint32_t, size_t> lengths;
    for (const std::array<uint32_t, 4>& texel : counts) ++lengths[(texel[1] >> 16) & 1023u];
    const auto longest = std::ranges::max_element(lengths, {}, &std::pair<const uint32_t, size_t>::second);
    std::printf("   the very texel: %.4f after the camera's move, %.4f after the ground's (1); nearer by 8 %%: %.4f find it, %.2f texels off at most (%.2f); M %u in %.4f of them\n",
                camera_moved, ground_moved, share, farthest, FARTHEST, longest->first, static_cast<double>(longest->second) / TEXELS);
    return camera_moved == 1.0 && ground_moved == 1.0 && share > 0.99 && farthest <= FARTHEST && body_share > 0.99 && body_share_without < 0.01 && longest->first == temporal.maxHistoryLength + 1;
  };
  const auto part_target = [&]() {
    struct Pair {
      const char* name;
      std::array<uint8_t, 4> albedo;
      Step kept;
      Step made;
      double expected;  // the share of texels that end on `made`
    };
    // A merge's weight is a sample's light x albedo x cosine x W, W a cosine ray's (pi / cosine): the cosine of the target alone
    // cancels it. The green light on the red surface: the albedo's floor of 0.01.
    // The bounce's own reservoirs, without the boiling filter: it takes the few green ones, whose W is large.
    const float slant = std::sqrt(0.75f);
    const std::array<Pair, 2> pairs = {{{"even light, at a cosine of 0.5 and at 1", {128, 128, 128, 255}, {.sample = Sample::Given, .history = false, .direction = {slant, 0.5f, 0.f}, .spatial_samples = 0, .boil = 0.f},
                                         {.sample = Sample::Given, .spatial_samples = 0, .boil = 0.f}, 0.5},
                                        {"red and green light on a red surface", {255, 0, 0, 255}, {.sample = Sample::Given, .history = false, .direction = {slant, 0.5f, 0.f}, .light = {1.f, 0.f, 0.f}, .spatial_samples = 0, .boil = 0.f},
                                         {.sample = Sample::Given, .light = {0.f, 1.f, 0.f}, .spatial_samples = 0, .boil = 0.f}, 0.7152 * 0.01 / (0.7152 * 0.01 + 0.2126)}}};
    bool holds = true;
    for (const Pair& pair : pairs) {
      fill_material({.albedo = pair.albedo});
      run_frame(far_below, pair.kept);
      run_frame(far_below, pair.made);
      size_t new_one = 0;
      for (const RTXDI_PackedGIReservoir& reservoir : read_reservoirs(GI_TEMPORAL_OUTPUT)) new_one += (reservoir.position[1] > 750.f) ? 1 : 0;
      const double share = static_cast<double>(new_one) / TEXELS;
      std::printf("   %s: the new sample in %.4f of the texels (%.4f)\n", pair.name, share, pair.expected);
      holds = holds && std::abs(share - pair.expected) < 0.003;
    }
    fill_material({});
    return holds;
  };
  const auto part_boil = [&]() {
    // The share of the planted groups' plants that are gone after the temporal pass: {the reflections' copy, the bounce's own}.
    const auto gone = [&](float plant, float strength) {
      run_frame(far_below, {.sample = Sample::Plant, .history = false, .more_roles = GI_COPY, .plant = plant, .boil = strength});
      std::vector<Float4> hits;
      read(samples[1].Get(), &hits);
      const std::vector<RTXDI_PackedGIReservoir> own = read_reservoirs(GI_TEMPORAL_OUTPUT);
      size_t plants = 0;
      std::array<size_t, 2> dropped = {};
      for (uint32_t y = 5; y < BOUNCE_HEIGHT; y += 8) {
        for (uint32_t x = 3; x < BOUNCE_WIDTH; x += 16) {
          ++plants;
          dropped[0] += (hits[size_t{y} * BOUNCE_WIDTH + x].w > 0.f) ? 0 : 1;
          dropped[1] += (own[size_t{y} * BOUNCE_WIDTH + x].weight > 0.f) ? 0 : 1;
        }
      }
      return std::array<double, 2>{static_cast<double>(dropped[0]) / static_cast<double>(plants), static_cast<double>(dropped[1]) / static_cast<double>(plants)};
    };
    using Gone = std::array<double, 2>;
    const Gone strong = gone(34.f, boil_switched);
    const Gone mild = gone(22.f, boil_switched);
    const Gone strong_shipped = gone(34.f, boil_strength);
    const Gone mild_shipped = gone(22.f, boil_strength);
    std::printf("   gone from the reflections' copy / the bounce: 34 x the group %.4f / %.4f (1 / 0), 22 x %.4f / %.4f (0 / 0); with the test switch %.4f / %.4f (1 / 1), %.4f / %.4f (0 / 0)\n",
                strong_shipped[0], strong_shipped[1], mild_shipped[0], mild_shipped[1], strong[0], strong[1], mild[0], mild[1]);
    return strong == Gone{1.0, 1.0} && mild == Gone{} && strong_shipped == Gone{1.0, 0.0} && mild_shipped == Gone{};
  };
  const auto part_boil_narrow = [&]() {
    std::swap(temporal_pass, temporal_narrow);
    const bool holds = part_boil();
    std::swap(temporal_pass, temporal_narrow);
    return holds;
  };
  const auto part_neighbours = [&]() {
    struct Found {
      size_t texels = 0;
      size_t others = 0;
      double squares = 0.0;
      double farthest = 0.0;
    };
    // Eight frames, each with its own numbers: the edges' 33 000 texels scatter by 0.0026 around their share.
    Found inner;
    Found edge;
    for (int run = 0; run < 8; ++run) {
      run_frame(far_below, {.sample = Sample::Own, .history = false});
      const std::vector<RTXDI_PackedGIReservoir> stored = read_reservoirs(GI_SPATIAL_OUTPUT);
      for (uint32_t y = 24; y < BOUNCE_HEIGHT - 24; ++y) {
        for (uint32_t x = 0; x < BOUNCE_WIDTH; ++x) {
          const bool at_edge = x < 2 || x >= BOUNCE_WIDTH - 2;
          if (!at_edge && (x < 24 || x >= BOUNCE_WIDTH - 24)) continue;
          const RTXDI_PackedGIReservoir& reservoir = stored[size_t{y} * BOUNCE_WIDTH + x];
          const double off_x = (reservoir.position[0] + 0.5 * BOUNCE_WIDTH * TEXEL) / TEXEL - (x + 0.5);
          const double off_y = reservoir.position[2] / TEXEL - (y + 0.5);
          const double squared = off_x * off_x + off_y * off_y;
          Found& found = at_edge ? edge : inner;
          ++found.texels;
          if (squared > 0.25) {
            ++found.others;
            found.squares += squared;
            found.farthest = std::max(found.farthest, std::sqrt(squared));
          }
        }
      }
    }
    // What the edges' texels find: of the two offsets after each start of the table, as RTXDI cuts and the bridge clamps them, those
    // that name another texel; the merge takes each of its samples as often (even light: they weigh the same).
    double edge_expected = 0.0;
    for (const int column : {0, 1, static_cast<int>(BOUNCE_WIDTH) - 2, static_cast<int>(BOUNCE_WIDTH) - 1}) {
      for (uint32_t start = 0; start < OFFSETS - 1; ++start) {
        int others = 0;
        for (uint32_t index = start; index < start + 2; ++index) {
          const size_t entry = size_t{index & (OFFSETS - 1)} * 2;
          const int across = static_cast<int>(offset_table[entry] * spatial_pixels / SCALE);
          const int down = static_cast<int>(offset_table[entry + 1] * spatial_pixels / SCALE);
          others += (std::clamp(column + across, 0, static_cast<int>(BOUNCE_WIDTH) - 1) != column || down != 0) ? 1 : 0;
        }
        edge_expected += others / 3.0 / (4.0 * (OFFSETS - 1));
      }
    }
    // Every table entry as often as any other, each cut to whole texels.
    double table_squares = 0.0;
    for (const float offset : offset_table) table_squares += std::pow(std::trunc(offset * spatial_pixels / SCALE), 2.0);
    const double table_spread = std::sqrt(table_squares / OFFSETS);
    const double share = static_cast<double>(inner.others) / static_cast<double>(inner.texels);
    const double edge_share = static_cast<double>(edge.others) / static_cast<double>(edge.texels);
    const double spread = std::sqrt(inner.squares / static_cast<double>(inner.others));
    std::printf("   a neighbour's sample in %.4f of the texels (2 / 3), at the left and right edges %.4f (%.4f); %.3f texels off (rms; the table's %.3f), %.2f at most (16)\n", share, edge_share,
                edge_expected, spread, table_spread, inner.farthest);
    return std::abs(share - 2.0 / 3.0) < 0.01 && std::abs(edge_share - edge_expected) < 0.01 && std::abs(spread - table_spread) < 0.05 && inner.farthest < 16.1;
  };
  const auto part_card = [&]() {
    // Last frame's samples behind a card that is new; this frame's paths found nothing (the final shading takes the paths' own
    // sample as visible).
    const auto arriving = [&](const Scene& scene, Sample sample, float range = 2000.f) {
      run_frame(ceiling, {.sample = sample, .history = false});
      run_frame(scene, {.sample = Sample::None, .range = range});
      return mean_bounce();
    };
    // Grass stops the sky within 0.5 m (rt_scene.hlsli GRASS_AMBIENT_RANGE): 0.1 m up, the rays at a cosine over 0.2.
    const double sky = arriving(card, Sample::Sky);
    const double over = arriving(card, Sample::Ceiling);
    const double open = arriving(ceiling, Sample::Ceiling);
    const double through_grass = arriving(grass, Sample::Sky) / arriving(far_below, Sample::Sky);
    const double far_off = arriving(far_below, Sample::Own, 50.f);
    const double within = arriving(far_below, Sample::Own, 200.f);
    std::printf("   arriving under it: the sky's %.7f, a ceiling's above it %.7f (0); without the card %.4f; the sky's under grass 0.1 m up %.4f of the open one's (0.0400); from 100 m up with a reach of 50 m "
                "%.7f (0), of 200 m %.4f\n", sky, over, open, through_grass, far_off, within);
    return sky < 1e-5 && over < 1e-5 && open > 0.4 && std::abs(through_grass - 0.04) <= 0.001 && far_off == 0.0 && within > 0.4;  // the few nearly level rays pass the card's end
  };
  const auto part_broken = [&]() {
    double mean = 0.0;
    for (int index = 0; index < 16; ++index) run_frame(far_below, {.sample = Sample::Broken, .history = index > 0});
    std::vector<Float4> texels;
    read(bounce.Get(), &texels);
    size_t broken = 0;
    size_t counted = 0;
    for (size_t index = 0; index < TEXELS; ++index) {
      broken += std::isfinite(texels[index].y) ? 0 : 1;
      if ((index % BOUNCE_WIDTH) % 16 == 7 && (index / BOUNCE_WIDTH) % 16 == 7) continue;
      mean += texels[index].y;
      ++counted;
    }
    std::vector<RTXDI_PackedGIReservoir> stored;
    read(reservoirs.Get(), &stored);
    const size_t broken_stored = std::ranges::count_if(stored, [](const RTXDI_PackedGIReservoir& reservoir) {
      return !std::isfinite(reservoir.position[0]) || !std::isfinite(reservoir.position[1]) || !std::isfinite(reservoir.position[2]) || !std::isfinite(reservoir.weight);
    });
    mean /= static_cast<double>(counted);
    std::printf("   non-finite: %zu of the bounce, %zu of the reservoirs; the other texels' mean %.5f\n", broken, broken_stored, mean);
    return broken == 0 && broken_stored == 0 && std::abs(mean - 1.0) <= FURNACE_TOLERANCE;
  };

  // 24 frames of `step` and `judged` more (a multiple of 24), the mean of the bounce's green over these and the inner rows against `truth`
  // (by column), in bands of texels from the picture's middle. Over 24: the first judged band's standard error too, from the means of
  // each 24 frames (frames beside each other share their history). `starts` over 1: that many runs, each without a history first and with
  // its own frame numbers (the random numbers'), the errors from their means, the largest band's into `largest_error`.
  constexpr std::array<int, 11> BANDS = {-64, -32, -16, -8, -3, 0, 3, 8, 16, 32, 64};
  const auto by_band = [&](const Scene& scene, const Step& step, const char* name, const std::function<double(uint32_t)>& truth, int judged = 24, int starts = 1,
                           double* largest_error = nullptr) {
    constexpr uint32_t FIRST = BOUNCE_WIDTH / 2 + BANDS.front();
    constexpr uint32_t COLUMNS = BANDS.back() - BANDS.front();
    const int block_frames = (starts > 1) ? judged : 24;
    std::vector<std::array<double, BANDS.size() - 1>> blocks(starts * (judged / block_frames));
    std::vector<Float4> texels;
    for (int run = 0; run < starts * (24 + judged); ++run) {
      const int index = run % (24 + judged);
      Step now = step;
      now.history = index > 0;
      now.top = index * step.drift;
      now.previous_top = (index - 1) * step.drift;
      run_frame(scene, now);
      if (index < 24) continue;
      read(bounce.Get(), &texels, FIRST, COLUMNS);
      for (size_t band = 0; band < blocks[0].size(); ++band) {
        double light = 0.0;
        double right = 0.0;
        for (int x = BANDS[band] - BANDS.front(); x < BANDS[band + 1] - BANDS.front(); ++x) {
          for (uint32_t y = 40; y < BOUNCE_HEIGHT - 40; ++y) light += texels[size_t{y} * COLUMNS + x].y;
          right += truth(FIRST + x) * (BOUNCE_HEIGHT - 80);
        }
        blocks[((run / (24 + judged)) * (judged / block_frames)) + ((index - 24) / block_frames)][band] += light / right / block_frames;
      }
    }
    std::array<double, BANDS.size() - 1> shares = {};
    for (const auto& block : blocks) {
      for (size_t band = 0; band < shares.size(); ++band) shares[band] += block[band] / blocks.size();
    }
    std::printf("   %s:", name);
    for (const double share : shares) std::printf(" %.4f", share);
    if (blocks.size() > 1) {
      std::array<double, BANDS.size() - 1> errors = {};
      for (size_t band = 0; band < errors.size(); ++band) {
        double squares = 0.0;
        for (const auto& block : blocks) squares += (block[band] - shares[band]) * (block[band] - shares[band]);
        errors[band] = std::sqrt(squares / (blocks.size() - 1) / blocks.size());
      }
      if (starts > 1) {
        *largest_error = std::ranges::max(errors);
        std::printf(" (%d starts of %d frames, +- %.4f at most)", starts, judged, *largest_error);
      } else {
        std::printf(" (%d frames, the second +- %.4f)", judged, errors[1]);
      }
    }
    std::printf("\n");
    return shares;
  };
  const auto part_uneven = [&]() {
    constexpr std::array<std::array<double, 3>, 2> LIGHTS = {{{1.00094, 0.09928, 0.0514}, {0.02002, 0.10004, 0.59942}}};  // samples.cs_6_5.hlsl STRIP_LIGHTS
    // The ceiling's light at `x`: each strip's share of the hemisphere, half the difference of its edges' sines.
    const auto truth = [&](double x) {
      std::array<double, 3> light = {};
      const int first = static_cast<int>(std::floor(x / 2.0)) - 300;
      for (int strip = first; strip < first + 601; ++strip) {
        const double from = (strip * 2.0) - x;
        const double to = from + 2.0;
        const double share = 0.5 * ((to / std::hypot(to, 2.0)) - (from / std::hypot(from, 2.0)));
        for (size_t channel = 0; channel < 3; ++channel) light[channel] += LIGHTS[strip & 1][channel] * share;
      }
      return light;
    };
    fill_materials([](uint32_t x, uint32_t y) { return (((x / 64) + (y / 64)) % 2 == 0) ? Material{.albedo = {200, 60, 20, 255}} : Material{.albedo = {0, 0, 0, 255}}; });
    Step step = {.sample = Sample::Strips};
    std::array<std::array<double, 3>, 2> light = {};
    std::array<std::array<double, 3>, 2> right = {};
    for (int index = 0; index < 48; ++index) {
      step.history = index > 0;
      step.previous_left = step.left;
      step.previous_top = step.top;
      step.previous_height = step.height;
      step.height *= 0.99f;
      const float nearer = 0.5f * TEXEL * (step.previous_height - step.height) / CAMERA_HEIGHT;
      step.left += (1.3f * TEXEL) + (BOUNCE_WIDTH * nearer);
      step.top += (-2.7f * TEXEL) + (BOUNCE_HEIGHT * nearer);
      run_frame(near_ceiling, step);
      if (index < 32) continue;
      std::vector<Float4> texels;
      read(bounce.Get(), &texels);
      for (uint32_t x = 0; x < BOUNCE_WIDTH; ++x) {
        const std::array<double, 3> column = truth(step.left + ((x + 0.5) * TEXEL * step.height / CAMERA_HEIGHT));
        for (uint32_t y = 0; y < BOUNCE_HEIGHT; ++y) {
          const Float4& texel = texels[size_t{y} * BOUNCE_WIDTH + x];
          const size_t kind = (((x * 2 + 1) / 64) + ((y * 2 + 1) / 64)) % 2;
          const std::array<float, 3> got = {texel.x, texel.y, texel.z};
          for (size_t channel = 0; channel < 3; ++channel) {
            light[kind][channel] += got[channel];
            right[kind][channel] += column[channel];
          }
        }
      }
    }
    fill_material({});
    bool holds = true;
    for (size_t kind = 0; kind < 2; ++kind) {
      std::printf("   %s surface: red %.4f, green %.4f, blue %.4f (1 +- %.3f)\n", (kind == 0) ? "the coloured" : "the black", light[kind][0] / right[kind][0], light[kind][1] / right[kind][1],
                  light[kind][2] / right[kind][2], FURNACE_TOLERANCE);
      for (size_t channel = 0; channel < 3; ++channel) holds = holds && std::abs(light[kind][channel] / right[kind][channel] - 1.0) <= FURNACE_TOLERANCE;
    }
    return holds;
  };
  const auto part_faces = [&]() {
    const float d = std::sqrt(0.5f);
    struct Pair {
      const char* name;
      std::array<float, 3> left;
      std::array<float, 3> right;
    };
    const std::array<Pair, 3> pairs = {{{"45 degrees up | level", {d, d, 0.f}, {0.f, 1.f, 0.f}},
                                        {"a wall | 45 degrees up", {1.f, 0.f, 0.f}, {d, d, 0.f}},
                                        {"45 degrees down | a wall", {0.f, -d, d}, {0.f, 0.f, 1.f}}}};
    bool holds = true;
    for (const Pair& pair : pairs) {
      double error = 0.0;
      const auto shares = by_band(far_below, {.sample = Sample::Faces, .direction = pair.left, .light = pair.right}, pair.name,
                                  [&](uint32_t column) { return open_sky((column < BOUNCE_WIDTH / 2) ? pair.left : pair.right); }, 96, 16, &error);
      holds = holds && error <= 0.005 / 4.0 && std::ranges::all_of(shares, [](double share) { return share >= 0.98 && share <= 1.005; });
    }
    return holds;
  };
  const auto part_weight = [&]() {
    // Samples 2 texels to the right of their texels and one texel's length up; the camera moves by 8 and 5 texels. RTXDI's
    // Jacobian between two texels at r1 and r2 texels from the sample's foot: ((1 + r1^2) / (1 + r2^2)) ^ 1.5.
    run_frame(far_below, {.sample = Sample::Near, .history = false, .direction = {2 * TEXEL, TEXEL, 0.f}, .spatial_samples = 0, .boil = 0.f});
    run_frame(far_below, {.sample = Sample::None, .left = LEFT + (8 * TEXEL), .top = 5 * TEXEL, .spatial_samples = 0, .boil = 0.f});
    const std::vector<RTXDI_PackedGIReservoir> kept = read_reservoirs(GI_TEMPORAL_OUTPUT);
    size_t wrong = 0;
    size_t dropped = 0;
    double worst = 0.0;
    size_t judged = 0;
    for (int y = 32; y < static_cast<int>(BOUNCE_HEIGHT) - 32; ++y) {
      for (int x = 32; x < static_cast<int>(BOUNCE_WIDTH) - 32; ++x) {
        ++judged;
        const std::array<int, 2> from = permuted({x + 8, y + 5});
        const double across = from[0] + 2 - (x + 8);
        const double down = from[1] - (y + 5);
        const double jacobian = std::pow(5.0 / (1.0 + (across * across) + (down * down)), 1.5);
        const RTXDI_PackedGIReservoir& reservoir = kept[size_t{BOUNCE_WIDTH} * y + x];
        const double got = reservoir.weight / (PI * std::sqrt(5.0));  // over last frame's W, pi over the cosine there
        if (jacobian > 10.0 || jacobian < 0.1) {
          ++dropped;
          wrong += (got == 0.0) ? 0 : 1;
          continue;
        }
        const double off = std::abs(got / std::clamp(jacobian, 1.0 / 3.0, 3.0) - 1.0);
        worst = std::max(worst, off);
        wrong += (off < 5e-3) ? 0 : 1;
      }
    }
    std::printf("   W off by %.2g at most; %zu of %zu texels wrong (0); %.3f of them take nothing\n", worst, wrong, judged, static_cast<double>(dropped) / static_cast<double>(judged));
    return wrong == 0 && dropped > 0 && dropped < judged;
  };
  const auto part_materials = [&]() {
    constexpr int CELL = 32;  // texels
    constexpr std::array<int, 2> MOVED = {8, 5};
    const std::array<Material, 4> materials = {{{}, {.albedo = {20, 20, 20, 255}}, {.roughness = 64}, {.specular = {200, 200, 200, 255}}}};
    // The material at a ground texel (counted from the first frame's corner).
    const auto kind = [](int x, int y) { return ((x + CELL) / CELL % 2) + (2 * ((y + CELL) / CELL % 2)); };
    fill_materials([&](uint32_t x, uint32_t y) { return materials[kind(static_cast<int>(x / SCALE), static_cast<int>(y / SCALE))]; });
    run_frame(far_below, {.sample = Sample::Own, .history = false});
    fill_materials([&](uint32_t x, uint32_t y) { return materials[kind(static_cast<int>(x / SCALE) + MOVED[0], static_cast<int>(y / SCALE) + MOVED[1])]; });
    run_frame(far_below, {.sample = Sample::None, .left = LEFT + (MOVED[0] * TEXEL), .top = MOVED[1] * TEXEL});
    const std::vector<RTXDI_PackedGIReservoir> kept = read_reservoirs(GI_SPATIAL_OUTPUT);
    fill_material({});
    size_t found = 0;
    std::array<size_t, 4> mixed = {};  // by the two materials' difference: 1 albedo, 2 roughness, 3 specular
    for (int y = 0; y < static_cast<int>(BOUNCE_HEIGHT); ++y) {
      for (int x = 0; x < static_cast<int>(BOUNCE_WIDTH); ++x) {
        const RTXDI_PackedGIReservoir& reservoir = kept[size_t{BOUNCE_WIDTH} * y + x];
        if (!(reservoir.weight > 0.f)) continue;
        ++found;
        const int own = kind(x + MOVED[0], y + MOVED[1]);
        const int source = kind(static_cast<int>(std::floor((reservoir.position[0] - LEFT) / TEXEL)), static_cast<int>(std::floor(reservoir.position[2] / TEXEL)));
        if (own != source) ++mixed[(own == 0) ? source : ((source == 0) ? own : 0)];
      }
    }
    std::printf("   samples of another material: %zu by albedo alone, %zu by roughness alone, %zu by specular albedo alone, %zu by two (0); %.4f of the texels have one\n", mixed[1], mixed[2],
                mixed[3], mixed[0], static_cast<double>(found) / TEXELS);
    return mixed == std::array<size_t, 4>{} && found > TEXELS * 9 / 10;
  };
  const auto part_age = [&]() {
    run_frame(far_below, {.sample = Sample::Own, .history = false, .spatial_samples = 0, .boil = 0.f});
    std::map<int, double> alive;
    for (int age = 1; age <= 51; ++age) {
      run_frame(far_below, {.sample = Sample::None, .more_roles = GI_COPY, .spatial_samples = 0, .boil = 0.f});
      if (age != 25 && age != 34 && age != 51) continue;
      std::vector<Float4> hits;
      read(samples[1].Get(), &hits);
      alive[age] = static_cast<double>(std::ranges::count_if(hits, [](const Float4& hit) { return hit.w > 0.f; })) / TEXELS;
    }
    std::printf("   alive after 25 frames %.4f (1), 34 %.4f (some), 51 %.4f (0)\n", alive[25], alive[34], alive[51]);
    return alive[25] > 0.999 && alive[34] > 0.01 && alive[34] < 0.7 && alive[51] == 0.0;
  };
  // The sky past the plate's edge (x 0): half of 1 plus its direction's sine.
  const auto plate_truth = [](uint32_t column) {
    const double x = LEFT + ((column + 0.5) * TEXEL);
    return 0.5 * (1.0 + (x / std::hypot(x, 0.3)));
  };
  constexpr int PLATE_FRAMES = 6144;
  // Beside the plate with RTXDI's ray-traced bias correction, every band but the first within 2 % over `judged` frames; a wrong shader's
  // rows are far off (0.88) and end with 24 frames.
  const auto plate_right = [&](const Step& step, const char* name, int judged) {
    const auto within = [](const auto& shares, double tolerance) {
      return std::all_of(shares.begin() + 1, shares.end(), [&](double share) { return std::abs(share - 1.0) <= tolerance; });
    };
    const Scene& scene = (step.from_eye ? plate_eye : plate);
    return within(by_band(scene, step, name, plate_truth), 0.07) && within(by_band(scene, step, name, plate_truth, judged), 0.02);
  };
  const auto part_plate_drift = [&]() {
    // The ground's shared motion is the camera's: 2.7 texels a frame.
    return plate_right({.sample = Sample::Plate, .object_motion = {0.f, 2.7f * SCALE}, .moved = true, .drift = 2.7f * TEXEL, .ray_traced = true, .ceiling = 0.3f},
                       "the ray-traced correction, the camera moving", PLATE_FRAMES);
  };
  const auto part_plate_eye = [&]() {
    return plate_right({.sample = Sample::Plate, .ray_traced = true, .from_eye = true, .ceiling = 0.3f}, "the same, the places from the eye", PLATE_FRAMES);
  };
  const auto body_right = [&](std::initializer_list<float> speeds, bool from_eye, bool two_channels) {
    constexpr int FRAMES = 16;
    constexpr int JUDGED = 4;
    // rt_scene.hlsli SurfaceOffset at 10 m; from the eye the scene lies where it is drawn, the starts are off it.
    const float scene_height = (from_eye ? -CAMERA_HEIGHT : -0.013f);
    for (const float speed : speeds) {
      double light = 0.0;
      double deviation = 0.0;
      for (int index = 0; index < FRAMES; ++index) {
        const float height = index * speed;
        const Scene scene = level_plane(0.f, height + scene_height, 10.f, 60.f);
        bound_scene = nullptr;
        run_frame(scene, {.moved = true, .body = height, .body_speed = speed, .two_channels = two_channels, .ray_traced = true, .from_eye = from_eye, .history = index > 0});
        bound_scene = nullptr;
        if (index < FRAMES - JUDGED) continue;
        std::vector<Float4> texels;
        read(bounce.Get(), &texels);
        double sum = 0.0;
        double squares = 0.0;
        for (const Float4& texel : texels) {
          sum += texel.y;
          squares += (texel.y - 1.0) * (texel.y - 1.0);
        }
        light += sum / TEXELS / JUDGED;
        deviation += std::sqrt(squares / TEXELS) / JUDGED;
      }
      std::printf("   %3.0f mm a frame nearer%s: light %.4f (1 +- %.3f), deviation %.4f (0.01)\n", speed * 1000.0, two_channels ? ", not in the motion" : "", light, FURNACE_TOLERANCE, deviation);
      if (std::abs(light - 1.0) > FURNACE_TOLERANCE || deviation > 0.01) return false;
    }
    return true;
  };

  const auto part_body = [&]() { return body_right({0.005f, 0.02f, 0.1f}, false, true) && body_right({0.005f, 0.02f, 0.1f}, false, false); };
  const auto part_body_eye = [&]() { return body_right({0.004f, 0.005f, 0.02f, 0.1f}, true, true) && body_right({0.004f, 0.005f, 0.02f, 0.1f}, true, false); };

  const auto part_directions = [&]() {
    // Where the cube's light on a surface facing `normal` comes from: its directions weighed by light x cosine over the half sphere.
    const auto expected = [&](std::array<float, 3> normal) {
      std::array<double, 4> sum = {};
      for (int row = 0; row < 1000; ++row) {
        const double y = ((row + 0.5) / 500.0) - 1.0;
        for (int turn = 0; turn < 2000; ++turn) {
          const double angle = (turn + 0.5) * PI / 1000.0;
          const std::array<double, 3> direction = {std::sqrt(1.0 - (y * y)) * std::cos(angle), y, std::sqrt(1.0 - (y * y)) * std::sin(angle)};
          const double light = cube(direction) * std::max((direction[0] * normal[0]) + (direction[1] * normal[1]) + (direction[2] * normal[2]), 0.0);
          for (size_t axis = 0; axis < 3; ++axis) sum[axis] += light * direction[axis];
          sum[3] += light;
        }
      }
      return std::array<double, 3>{sum[0] / sum[3], sum[1] / sum[3], sum[2] / sum[3]};
    };
    // The left and the right half's light x direction, and light (NRD.hlsli's Y), over the frames.
    std::array<std::array<double, 4>, 2> sums = {};
    const auto add = [&]() {
      std::vector<Float4> light;
      std::vector<Float4> direction;
      read(bounce.Get(), &light);
      read(nrd_direction.Get(), &direction);
      for (size_t index = 0; index < TEXELS; ++index) {
        const double weight = (0.25 * light[index].x) + (0.5 * light[index].y) + (0.25 * light[index].z);
        std::array<double, 4>& sum = sums[((index % BOUNCE_WIDTH) < BOUNCE_WIDTH / 2) ? 0 : 1];
        sum[0] += weight * direction[index].x;
        sum[1] += weight * direction[index].y;
        sum[2] += weight * direction[index].z;
        sum[3] += weight;
      }
    };
    const auto holds = [&](const char* name, const std::array<double, 4>& sum, std::array<float, 3> normal) {
      const std::array<double, 3> wanted = expected(normal);
      const std::array<double, 3> got = {sum[0] / sum[3], sum[1] / sum[3], sum[2] / sum[3]};
      std::printf("   %s: from (%.4f %.4f %.4f), the closed form (%.4f %.4f %.4f) +- 0.005\n", name, got[0], got[1], got[2], wanted[0], wanted[1], wanted[2]);
      return std::ranges::equal(got, wanted, [](double a, double b) { return std::abs(a - b) <= 0.005; });
    };
    const float d = std::sqrt(0.5f);
    const Step faces = {.sample = Sample::Faces, .direction = {d, d, 0.f}, .light = {0.f, -d, d}};
    double apart = 0.0;
    for (int index = 0; index < 32; ++index) {
      Step now = faces;
      now.history = index > 0;
      run_frame(far_below, now);
      if (index < 16) continue;
      const double plain = mean_bounce();
      for (const auto& [name, constants] : final_nrd.mapped) std::memcpy(constants, final_pass.mapped[name], final_nrd.constants[name]->GetDesc().Width);
      dispatch(&final_nrd);
      apart = std::max(apart, std::abs((mean_bounce() / plain) - 1.0));
      add();
    }
    std::printf("   the final shading's light with the directions: off its own by %.2g at most (1e-5)\n", apart);
    const bool chosen = holds("the final shading, 45 degrees up", sums[0], faces.direction);
    const bool chosen_under = holds("the final shading, 45 degrees down", sums[1], faces.light);
    sums = {};
    bind_pass(&paths_nrd, far_below.tlas.Get());
    run_frame(far_below, {.sample = Sample::None, .history = false});  // the positions
    set(&paths_nrd, "Settings", "width", WIDTH);
    set(&paths_nrd, "Settings", "height", HEIGHT);
    set(&paths_nrd, "Paths", "bounce_width", BOUNCE_WIDTH);
    set(&paths_nrd, "Paths", "bounce_height", BOUNCE_HEIGHT);
    set(&paths_nrd, "Paths", "bounce_scale", SCALE);
    set(&paths_nrd, "Paths", "path_flags", PATH_TRACING | PATH_GUIDES | PATH_AMBIENT | PATH_KEEP_CUBE | PATH_NRD);
    set(&paths_nrd, "Paths", "path_samples", 1u);
    set(&paths_nrd, "Paths", "path_bounces", 1u);
    set(&paths_nrd, "Paths", "bounce_range", 10.f);
    set(&paths_nrd, "Paths", "sky_range", 10.f);
    for (int index = 0; index < 4; ++index) {
      set(&paths_nrd, "Settings", "frame", ++frame);
      dispatch(&paths_nrd);
      add();
    }
    const std::array<double, 4> all = {sums[0][0] + sums[1][0], sums[0][1] + sums[1][1], sums[0][2] + sums[1][2], sums[0][3] + sums[1][3]};
    const bool own = holds("the paths, level", all, {0.f, 1.f, 0.f});
    return apart <= 1e-5 && chosen && chosen_under && own;
  };

  // A final build after run_frame's: its constants but for the roles' filter bits and the bounce's width; the light it wrote.
  const auto shade = [&](Pass* pass, uint32_t filter_roles, uint32_t bounce_width, uint32_t bounce_height = BOUNCE_HEIGHT) {
    if (pass != &final_pass) {
      for (const auto& [name, constants] : pass->mapped) std::memcpy(constants, final_pass.mapped[name], pass->constants[name]->GetDesc().Width);
    }
    set(pass, "GiPass", "gi_roles", (roles & ~(GI_FILTER_SHOWN | GI_FILTER_RECONSTRUCTED)) | filter_roles);
    set(pass, "Paths", "bounce_width", bounce_width);
    set(pass, "Paths", "bounce_height", bounce_height);
    dispatch(pass);
    std::vector<Float4> light;
    read(bounce.Get(), &light);
    return light;
  };
  const auto write_reservoirs = [&](const std::vector<RTXDI_PackedGIReservoir>& stored) {
    const ComPtr<ID3D12Resource> written = upload(stored.data(), stored.size() * sizeof(stored[0]));
    list->CopyBufferRegion(reservoirs.Get(), 0, written.Get(), 0, stored.size() * sizeof(stored[0]));
    execute();
  };
  const auto final_place = [&](uint32_t x, uint32_t y) {
    return (((roles & GI_FINAL_INPUT) != 0u) ? size_t{layout.reservoirArrayPitch} : 0u) + size_t{y / RTXDI_RESERVOIR_BLOCK_SIZE} * layout.reservoirBlockRowPitch
           + size_t{x / RTXDI_RESERVOIR_BLOCK_SIZE} * RTXDI_RESERVOIR_BLOCK_SIZE * RTXDI_RESERVOIR_BLOCK_SIZE + size_t{y % RTXDI_RESERVOIR_BLOCK_SIZE} * RTXDI_RESERVOIR_BLOCK_SIZE
           + x % RTXDI_RESERVOIR_BLOCK_SIZE;
  };
  const auto part_shown = [&]() {
    constexpr uint32_t ROW = BOUNCE_HEIGHT / 16;  // the cells' row of groups, the first at the picture's middle
    constexpr uint32_t COLUMN = BOUNCE_WIDTH / 16;
    constexpr uint32_t CUT_WIDTH = BOUNCE_WIDTH - 4;  // the last column's groups lie over this edge
    constexpr uint32_t CUT_HEIGHT = BOUNCE_HEIGHT - 2;  // the last row's over this one
    constexpr uint32_t BRIGHT_X = 3;
    constexpr uint32_t BRIGHT_Y = 5;
    constexpr double TOLERANCE = 0.01;  // of the value: RTXDI's LogLuv light, the colours' 7 bits
    enum class Group { Plain, HalfEmpty, HalfDark, HalfHidden, TwoColours, Edge, LowerEdge };
    struct Cell {
      const char* name;
      double view;  // the camera's direction's cosine to the ground's normal
      bool reconstructed;
      float bright;
      bool cut;
      Group group = Group::Plain;
      uint32_t history = 11;
    };
    constexpr auto CELLS = std::to_array<Cell>({
        {"face on, 28", 1.0, true, 28.f, false},
        {"face on, 30", 1.0, true, 30.f, true},
        {"half empty, 50", 1.0, true, 50.f, false, Group::HalfEmpty},
        {"half empty, 54", 1.0, true, 54.f, true, Group::HalfEmpty},
        {"half in the dark, 12", 1.0, true, 12.f, false, Group::HalfDark},
        {"half in the dark, 16", 1.0, true, 16.f, true, Group::HalfDark},
        {"two colours, 60", 1.0, true, 60.f, false, Group::TwoColours},
        {"two colours, 85", 1.0, true, 85.f, true, Group::TwoColours},
        {"a history of 9, 1000", 1.0, true, 1000.f, false, Group::Plain, 9},
        {"a history of 10, 1000", 1.0, true, 1000.f, true, Group::Plain, 10},
        {"over the edge, 1000", 1.0, true, 1000.f, false, Group::Edge},
        {"over the lower edge, 1000", 1.0, true, 1000.f, false, Group::LowerEdge},
        {"half behind a card, 12", 1.0, true, 12.f, false, Group::HalfHidden},
        {"half behind a card, 16", 1.0, true, 16.f, true, Group::HalfHidden},
        {"face on without Ray Reconstruction, 28", 1.0, false, 28.f, false},
        {"face on without Ray Reconstruction, 30", 1.0, false, 30.f, true},
        {"grazing, 20", 0.2, true, 20.f, false},
        {"grazing, 22", 0.2, true, 22.f, true},
        {"grazing without Ray Reconstruction, 13", 0.2, false, 13.f, false},
        {"grazing without Ray Reconstruction, 16", 0.2, false, 16.f, true},
    });
    const auto group_of = [&](size_t cell) {
      return std::array<uint32_t, 2>{(CELLS[cell].group == Group::Edge) ? (BOUNCE_WIDTH / 8) - 1 : COLUMN + (static_cast<uint32_t>(cell) % 8), (CELLS[cell].group == Group::LowerEdge) ? (BOUNCE_HEIGHT / 8) - 1 : ROW + (static_cast<uint32_t>(cell) / 8)};
    };
    fill_materials([&](uint32_t x, uint32_t y) {
      for (size_t cell = 0; cell < CELLS.size(); ++cell) {
        if (CELLS[cell].group == Group::TwoColours && group_of(cell) == std::array{x / (8 * SCALE), y / (8 * SCALE)}) {
          const uint8_t colour = ((x / SCALE) % 8 < 4) ? 64 : 255;
          return Material{.albedo = {colour, colour, colour, 255}};
        }
      }
      return Material{};
    });
    run_frame(high_card, {.sample = Sample::Own, .history = false, .spatial_samples = 0});
    std::vector<RTXDI_PackedGIReservoir> stored;
    read(reservoirs.Get(), &stored);
    // Each cell's reservoirs, and the light its texels must show.
    std::vector<std::array<double, 64>> wanted(CELLS.size());
    for (size_t cell = 0; cell < CELLS.size(); ++cell) {
      const Cell& now = CELLS[cell];
      const auto [column, row] = group_of(cell);
      std::array<double, 64> light = {};
      std::array<double, 64> albedo = {};
      double sum = 0.0;
      double counted = 0.0;
      for (uint32_t index = 0; index < 64; ++index) {
        const uint32_t x = index % 8;
        const uint32_t y = index / 8;
        RTXDI_PackedGIReservoir& reservoir = stored[final_place((column * 8) + x, (row * 8) + y)];
        const bool bright = x == BRIGHT_X && y == BRIGHT_Y;
        const bool other_half = x >= 4;
        albedo[index] = (now.group == Group::TwoColours) ? (other_half ? 1.0 : 32.0 / 127.0) : 64.0 / 127.0;
        light[index] = bright ? now.bright : 1.0;
        reservoir.weight *= static_cast<float>(light[index]);
        reservoir.packed_miscData_age_M = now.history;
        if (now.group == Group::HalfEmpty && other_half) {
          reservoir.weight = 0.f;
          reservoir.packed_miscData_age_M = 0;
          light[index] = 0.0;
          continue;
        }
        if (now.group == Group::HalfDark && other_half) {
          reservoir.position[1] = -reservoir.position[1];  // under the ground: a sample without light here
          light[index] = 0.0;
        }
        if (now.group == Group::HalfHidden && other_half) {
          reservoir.position[1] += 20.f;  // past the card: the visibility ray stops at it
          light[index] = 0.0;
        }
        sum += light[index] * albedo[index];
        counted += 1.0;
      }
      constexpr uint32_t BRIGHT = (BRIGHT_Y * 8) + BRIGHT_X;
      if (now.cut) light[BRIGHT] = sum / counted / albedo[BRIGHT];
      for (uint32_t index = 0; index < 64; ++index) {
        const bool other_half = index % 8 >= 4;
        const bool empty = now.group == Group::HalfEmpty && other_half;
        const bool dark = (now.group == Group::HalfDark || now.group == Group::HalfHidden) && other_half;  // the own sample's eighth alone
        wanted[cell][index] = empty ? 0.0 : ((dark ? 0.0 : light[index] * 0.875) + 0.125);
      }
    }
    write_reservoirs(stored);
    bool holds = true;
    for (const auto& [build, pass] : {std::pair{"the player's", &final_pass}, std::pair{"NRD's SH", &final_nrd}, std::pair{"the tests' arm's", &final_fresh}}) {
      size_t wrong = 0;
      for (const double view : {1.0, 0.2}) {
        // The camera 10 m over the cells, beside them for a grazing view.
        const std::array<Float4, 16> texels = [&] {
          std::array<Float4, 16> moved = sun_texels;
          moved[1] = {static_cast<float>(CAMERA_HEIGHT * std::sqrt(1.0 / (view * view) - 1.0)) + (64 * TEXEL), CAMERA_HEIGHT, ((ROW * 8) + 8) * TEXEL, 1.f};
          return moved;
        }();
        fill(sun.Get(), texels.data(), sizeof(Float4));
        for (const bool reconstructed : {true, false}) {
          const std::vector<Float4> light = shade(pass, GI_FILTER_SHOWN | (reconstructed ? GI_FILTER_RECONSTRUCTED : 0u), CUT_WIDTH, CUT_HEIGHT);
          for (size_t cell = 0; cell < CELLS.size(); ++cell) {
            const Cell& now = CELLS[cell];
            if (now.view != view || now.reconstructed != reconstructed) continue;
            const auto [column, row] = group_of(cell);
            size_t off = 0;
            for (uint32_t index = 0; index < 64; ++index) {
              const uint32_t x = (column * 8) + (index % 8);
              if (x >= CUT_WIDTH || (row * 8) + (index / 8) >= CUT_HEIGHT) continue;
              const double got = light[size_t{(row * 8) + (index / 8)} * BOUNCE_WIDTH + x].y;
              off += (std::abs(got - wanted[cell][index]) <= TOLERANCE * wanted[cell][index]) ? 0 : 1;
            }
            const double got = light[size_t{(row * 8) + BRIGHT_Y} * BOUNCE_WIDTH + (column * 8) + BRIGHT_X].y;
            if (pass == &final_pass) std::printf("   %s: %s, shows %.4f (%.4f)\n", now.name, now.cut ? "cut" : "stays", got, wanted[cell][(BRIGHT_Y * 8) + BRIGHT_X]);
            wrong += off;
          }
        }
      }
      std::printf("   %s build: %zu texels off (0)\n", build, wrong);
      holds &= wrong == 0;
    }
    std::vector<RTXDI_PackedGIReservoir> after;
    read(reservoirs.Get(), &after);
    const bool kept = std::memcmp(stored.data(), after.data(), stored.size() * sizeof(stored[0])) == 0;
    std::printf("   the reservoirs after the pass: %s\n", kept ? "the same bytes" : "CHANGED");
    fill(sun.Get(), sun_texels.data(), sizeof(Float4));
    fill_material({});
    return holds && kept;
  };
  const auto part_fresh = [&]() {
    // Every second group's plant is 210 times as bright as the others; its kept sample's W a 30th of its own path's: 7 times the group's
    // weight, so its own sample comes in at half its weight. The first cells' own light is the group's 1.
    constexpr uint32_t ROW = BOUNCE_HEIGHT / 16;
    constexpr uint32_t COLUMN = 2 * (BOUNCE_WIDTH / 32);
    run_frame(far_below, {.sample = Sample::Plant, .history = false, .plant = 210.f, .spatial_samples = 0});
    std::vector<RTXDI_PackedGIReservoir> stored;
    read(reservoirs.Get(), &stored);
    struct Cell {
      const char* name;
      uint32_t column;
      float weight;  // the kept sample's W, of its own path's
      double wanted;
    };
    const std::array<Cell, 3> cells = {{{"5 times the group", COLUMN + 1, 5.f, (5.0 * 0.875) + 0.125},
                                        {"7 times the group", COLUMN + 3, 7.f, 1.0},
                                        {"7 times, its own sample 30 times as heavy", COLUMN, 1.f / 30.f, 210.0 * ((0.5 * 0.875) + 0.125)}}};
    for (const Cell& cell : cells) stored[final_place((cell.column * 8) + 3, (ROW * 8) + 5)].weight *= cell.weight;
    write_reservoirs(stored);
    const std::vector<Float4> light = shade(&final_fresh, GI_FILTER_FRESH, BOUNCE_WIDTH);
    bool holds = true;
    for (const Cell& cell : cells) {
      const double got = light[size_t{(ROW * 8) + 5} * BOUNCE_WIDTH + (cell.column * 8) + 3].y;
      std::printf("   %s: shows %.4f (%.4f +- 3 %%)\n", cell.name, got, cell.wanted);
      holds &= std::abs(got - cell.wanted) <= 0.03 * cell.wanted;
    }
    return holds;
  };

  const auto part_nrd_distances = [&]() {
    constexpr double CEILING = 2.0;
    constexpr double START = 0.0029994224 + (0.001 * CAMERA_HEIGHT);  // rt_scene.hlsli SurfaceOffset: the rays start that far over the ground
    constexpr double TOLERANCE = 0.002;
    const std::array<Float4, 4> view = {{{CAMERA_HEIGHT / (0.5f * BOUNCE_WIDTH * TEXEL), 0.f, 0.f, 0.f},
                                         {0.f, 0.f, -CAMERA_HEIGHT / (0.5f * BOUNCE_HEIGHT * TEXEL), CAMERA_HEIGHT},
                                         {0.f, 0.f, 0.f, 1.f},
                                         {0.f, -1.f, 0.f, CAMERA_HEIGHT}}};
    struct Setting {
      const char* name;
      const Scene* scene;
      float range;
      double metres_per_unit;
    };
    const std::array<Setting, 4> settings = {{{"a ceiling 2 m up, range 10 m", &near_ceiling, 10.f, 1.0},
                                              {"the ceiling past the range of 1 m", &near_ceiling, 1.f, 1.0},
                                              {"a ceiling 2 units up, 25 m a unit, range 1 unit", &near_ceiling, 1.f, 25.0},
                                              {"nothing to meet", &far_below, 10.f, 1.0}}};
    run_frame(far_below, {.sample = Sample::None, .history = false});  // the positions
    const auto mean_distance = [&]() {
      std::vector<float> distances;
      read(nrd_hit_distance.Get(), &distances);
      double sum = 0.0;
      for (const float distance : distances) sum += distance;
      return sum / static_cast<double>(distances.size());
    };
    bool holds = true;
    const auto judge = [&](const char* setting, const char* build, double got, double wanted, double tolerance) {
      const bool held = std::abs(got - wanted) <= tolerance;
      std::printf("   %s: %s %.4f (%.4f +- %.4f)%s\n", setting, build, got, wanted, tolerance, held ? "" : "  OFF");
      holds &= held;
    };
    for (const Setting& setting : settings) {
      const bool open = setting.scene == &far_below;
      const double scale = (3.0 / setting.metres_per_unit) + (0.1 * CAMERA_HEIGHT);  // f
      const double height = CEILING - START;
      // The mean over the cosine-weighted directions: 2 h / (h + f c) at the cosine c, by 2 c dc; AMD's min(h / c, range).
      const double compressed = open ? 2.0 : 4.0 * height / scale * (1.0 - (height / scale * std::log((height + scale) / height)));
      const double nearest = std::min(height / setting.range, 1.0);
      const double world = open ? setting.range : (setting.range * nearest * nearest) + (2.0 * height * (1.0 - nearest));
      const auto run_paths = [&](Pass* pass, const Scene& scene) {
        bind_pass(pass, scene.tlas.Get());
        set(pass, "Settings", "frame", frame);
        set(pass, "Settings", "width", WIDTH);
        set(pass, "Settings", "height", HEIGHT);
        set(pass, "Settings", "grass_shadow_range", static_cast<float>(3.0 / setting.metres_per_unit));
        set(pass, "Paths", "view_projection", view);
        set(pass, "Paths", "bounce_width", BOUNCE_WIDTH);
        set(pass, "Paths", "bounce_height", BOUNCE_HEIGHT);
        set(pass, "Paths", "bounce_scale", SCALE);
        set(pass, "Paths", "path_flags", PATH_TRACING | PATH_GUIDES | PATH_AMBIENT | PATH_KEEP_CUBE | PATH_NRD);
        set(pass, "Paths", "path_samples", 1u);
        set(pass, "Paths", "path_bounces", 1u);
        set(pass, "Paths", "bounce_range", setting.range);
        set(pass, "Paths", "sky_range", setting.range);
        dispatch(pass);
      };
      ++frame;
      run_paths(&paths_nrd, *setting.scene);
      std::vector<Float4> directions;
      std::vector<float> distances;
      std::vector<Float4> light;
      read(nrd_direction.Get(), &directions);
      read(nrd_hit_distance.Get(), &distances);
      read(bounce.Get(), &light);
      double worst = 0.0;
      double sum = 0.0;
      for (size_t index = 0; index < TEXELS; ++index) {
        const double cosine = directions[index].y;
        sum += distances[index];
        if (cosine < 0.005) continue;  // the ceiling ends 1.4 km away
        worst = std::max(worst, std::abs(distances[index] - (open ? 2.0 : 2.0 * height / (height + (scale * cosine)))));
      }
      judge(setting.name, "the paths' texels, the worst off by", worst, 0.0, TOLERANCE);
      judge(setting.name, "the paths' mean", sum / TEXELS, compressed, open ? 0.0 : TOLERANCE);
      if (setting.scene == &near_ceiling && CEILING > setting.range) {
        run_paths(&paths_nrd, far_below);
        std::vector<Float4> open_light;
        read(bounce.Get(), &open_light);
        const auto unlike = std::ranges::count_if(light, [&](const Float4& texel) {
          const Float4& other = open_light[static_cast<size_t>(&texel - light.data())];
          return texel.x != other.x || texel.y != other.y || texel.z != other.z;
        });
        judge(setting.name, "texels whose light is not the open sky's", static_cast<double>(unlike), 0.0, 0.0);
      }
      run_paths(&paths, *setting.scene);
      judge(setting.name, "AMD's paths, world units", mean_distance(), world, TOLERANCE * setting.range);
      for (const uint32_t rays : {1u, 4u}) {
        for (Pass* pass : {&rays_nrd, &rays_far}) {
          bind_pass(pass, setting.scene->tlas.Get());
          set(pass, "Settings", "frame", frame);
          set(pass, "Settings", "width", WIDTH);
          set(pass, "Settings", "height", HEIGHT);
          set(pass, "Settings", "flags", NRD_BOUNCE);
          set(pass, "Settings", "ambient_range", setting.range);
          set(pass, "Settings", "ambient_rays", rays);
          set(pass, "Settings", "grass_shadow_range", static_cast<float>(3.0 / setting.metres_per_unit));
          set(pass, "Bounce", "view_projection", view);
          set(pass, "Bounce", "bounce_width", BOUNCE_WIDTH);
          set(pass, "Bounce", "bounce_height", BOUNCE_HEIGHT);
          set(pass, "Bounce", "bounce_scale", SCALE);
          dispatch(pass);
          if (pass == &rays_nrd) {
            judge(setting.name, (rays == 1) ? "one ray's mean" : "four rays' mean", mean_distance(), compressed, open ? 0.0 : TOLERANCE);
          } else {
            judge(setting.name, (rays == 1) ? "AMD's one ray, world units" : "AMD's four rays, world units", mean_distance(), world, TOLERANCE * setting.range);
          }
        }
      }
    }
    return holds;
  };

  // The drawn triangle's rules (R-2725 N2b), the scene turned so that the triangle lies level, its drawn normal up, and the pixel's normal leans as it leans from the
  // triangle's: the level plane at the pixels' places, an even sky on both sides of it, places from the eye.
  const Scene wall_60 = level_plane(0.f, -60.f, 0.f, 3000.f);
  const Scene wall_6000 = level_plane(0.f, -6000.f, 0.f, 3.e5f);
  const uint32_t level_face = tw_test::DrawnNormal({0.0, 1.0, 0.0}, false);
  const uint32_t level_plant = tw_test::DrawnNormal({0.0, 1.0, 0.0}, true);
  const auto show_normal = [&](const std::array<double, 3>& normal) {
    const double length = std::hypot(normal[0], normal[1], normal[2]);
    const std::vector<Float4> shown(size_t{WIDTH} * HEIGHT, {static_cast<float>(normal[0] / length), static_cast<float>(normal[1] / length), static_cast<float>(normal[2] / length), 0.f});
    fill(guide_normals.Get(), shown.data(), sizeof(Float4));
  };
  // The bounce's mean at `distance` from the eye: `reused` over the last 8 of 16 frames with every reuse, else over 8 frames without any.
  const auto drawn_light = [&](const Scene& scene, float distance, uint32_t face, bool reused) {
    double sum = 0.0;
    for (int index = 0; index < (reused ? 16 : 8); ++index) {
      run_frame(scene, {.body = CAMERA_HEIGHT - distance, .from_eye = true, .history = reused && index > 0, .spatial_samples = reused ? UINT32_MAX : 0u, .face = face, .paths = true, .even_sky = true});
      if (!reused || index >= 8) sum += mean_bounce();
    }
    return sum / 8.0;
  };
  // P7: an overhanging wall, f = (0, -.43, .90) under a pixel normal straight up: that normal is bent over the triangle by each texel's eye (tw_drawn_normal.hpp SolidNormal), and
  // (1 + n.f) / 2 of the bent one's light comes from before the triangle; 0.285 not bent. P12: what a ray under the triangle leaves behind it.
  const auto part_overhang = [&]() {
    constexpr double COSINE = -0.43;
    const double sine = std::sqrt(1.0 - (COSINE * COSINE));
    // The host writes the light's normals into the guide behind the paths' rays, before all that reads them there: AMD's pack, NRD's front, REBLUR and its
    // finish in SH mode.
    const std::string host_now = host_with_fault();
    size_t place = 0;
    bool holds = std::ranges::all_of(std::array{"Mark(list, L\"path tracing\");",
                                                "const bool solids_bent = path_traced && solid_normal_pipeline_ && geo_normals_ && (denoised_light",
                                                "(solids_bent ? solid_normal_pipeline_ : reflect_normal_pipeline_)", "list->SetPipelineState(normals.Get());",
                                                "Mark(list, L\"AMD Ray Regeneration\");", "Mark(list, L\"NRD inputs\");", "Mark(list, L\"NRD REBLUR\");", "denoiser->FinishSh("},
                                     [&](const char* text) { return (place = host_now.find(text, place)) != std::string::npos; });
    std::printf("   the solids' normals stand in the guide before what denoises reads it: %s\n", holds ? "yes" : "NO");
    for (const auto& [scene, distance] : {std::pair{&wall_60, 60.f}, std::pair{&wall_6000, 6000.f}}) {
      show_normal({0.0, 1.0, 0.0});
      const double whole = drawn_light(*scene, distance, level_face, false);
      std::vector<Float4> places;  // from the eye
      read(positions.Get(), &places);
      constexpr uint32_t EVERY = 8;  // render pixels
      double seen = 0.0;
      for (uint32_t y = EVERY / 2; y < HEIGHT; y += EVERY) {
        for (uint32_t x = EVERY / 2; x < WIDTH; x += EVERY) {
          const Float4& at = places[(size_t{y} * WIDTH) + x];
          const double away = std::hypot(double{at.x}, double{at.y}, double{at.z});
          seen += tw_test::SolidShare({0.0, COSINE, sine}, {-at.x / away, -at.y / away, -at.z / away}) / (double{WIDTH / EVERY} * (HEIGHT / EVERY));
        }
      }
      show_normal({0.0, COSINE, sine});
      const double alone = drawn_light(*scene, distance, level_face, false) / whole;
      const double reused = drawn_light(*scene, distance, level_face, true) / whole;
      const double no_face = drawn_light(*scene, distance, 0u, false) / whole;
      const double plant = drawn_light(*scene, distance, level_plant, false) / whole;
      const bool right = whole > 0.0 && std::abs((alone / seen) - 1.0) <= 0.02 && std::abs((reused / seen) - 1.0) <= 0.02;
      const bool caught = std::abs((no_face / seen) - 1.0) > 0.1 && plant > 1.1 * seen;
      std::printf("   %.0f m: %.4f of the open light alone, %.4f after 16 frames of reuse (%.4f +- 2 %%); planted: no drawn normal %.4f, the plant's bit %.4f%s\n", distance, alone, reused, seen, no_face, plant,
                  (right && caught) ? "" : "  OFF");
      holds = holds && right && caught;

      const uint32_t set_now = run_frame(*scene, {.body = CAMERA_HEIGHT - distance, .from_eye = true, .history = false, .spatial_samples = 0, .face = level_face, .paths = true, .even_sky = true});
      std::vector<Float4> hits;
      std::vector<Float4> starts;
      std::vector<std::array<uint32_t, 4>> lights;
      read(samples[0].Get(), &hits);
      read(origins[set_now].Get(), &starts);
      read(data[0].Get(), &lights);
      size_t under = 0;
      size_t wrong = 0;
      for (size_t index = 0; index < TEXELS; ++index) {
        const std::array<double, 3> way = {double{hits[index].x} - starts[index].x, double{hits[index].y} - starts[index].y, double{hits[index].z} - starts[index].z};
        const double length = std::hypot(way[0], way[1], way[2]);
        const bool dark = (lights[index][0] & 0xFFFFu) == 0u;
        if (way[1] > 0.0) {
          wrong += (dark || std::abs((length / 50000.0) - 1.0) > 1e-3) ? 1 : 0;
        } else {
          ++under;
          wrong += (dark && std::isfinite(hits[index].w) && std::abs((length / 50000.0) - 1.0) <= 1e-3) ? 0 : 1;  // NaN fails
        }
      }
      ++frame;
      bind_pass(&paths_nrd, scene->tlas.Get());
      set(&paths_nrd, "Settings", "frame", frame);
      set(&paths_nrd, "Settings", "width", WIDTH);
      set(&paths_nrd, "Settings", "height", HEIGHT);
      set(&paths_nrd, "Settings", "grass_shadow_range", 3.f);
      set(&paths_nrd, "Paths", "view_projection", std::array<Float4, 4>{{{1.f, 0.f, 0.f, 0.f}, {0.f, 0.f, -1.f, 0.f}, {0.f, 0.f, 0.f, 1.f}, {0.f, -1.f, 0.f, 0.f}}});
      set(&paths_nrd, "Paths", "bounce_width", BOUNCE_WIDTH);
      set(&paths_nrd, "Paths", "bounce_height", BOUNCE_HEIGHT);
      set(&paths_nrd, "Paths", "bounce_scale", SCALE);
      set(&paths_nrd, "Paths", "path_flags", PATH_TRACING | PATH_GUIDES | PATH_AMBIENT | PATH_KEEP_CUBE | PATH_NRD);
      set(&paths_nrd, "Paths", "path_samples", 1u);
      set(&paths_nrd, "Paths", "path_bounces", 1u);
      set(&paths_nrd, "Paths", "bounce_range", 2000.f);
      set(&paths_nrd, "Paths", "sky_range", 2000.f);
      dispatch(&paths_nrd);
      std::vector<Float4> directions;
      std::vector<float> distances;
      std::vector<Float4> light;
      read(nrd_direction.Get(), &directions);
      read(nrd_hit_distance.Get(), &distances);
      read(bounce.Get(), &light);
      size_t under_nrd = 0;
      size_t wrong_nrd = 0;
      for (size_t index = 0; index < TEXELS; ++index) {
        const bool below = directions[index].y <= 0.f;
        under_nrd += below ? 1 : 0;
        wrong_nrd += (below ? (distances[index] == 0.f && light[index].x == 0.f && light[index].y == 0.f && light[index].z == 0.f) : (distances[index] > 0.f && light[index].y > 0.f)) ? 0 : 1;
      }
      const double share = static_cast<double>(under) / TEXELS;
      const double share_nrd = static_cast<double>(under_nrd) / TEXELS;
      const bool kept = wrong == 0 && wrong_nrd == 0 && std::abs(share - (1.0 - seen)) < 0.01 && std::abs(share_nrd - (1.0 - seen)) < 0.01;
      std::printf("   %.0f m: %.4f of the rays under the triangle (%.4f), %zu samples not as they should be (dark, 50 km off); NRD's %.4f, %zu not (dark, distance 0)%s\n", distance, share, 1.0 - seen, wrong,
                  share_nrd, wrong_nrd, kept ? "" : "  OFF");
      holds = holds && kept;
    }
    show_normal({0.0, 1.0, 0.0});
    return holds;
  };
  // P7b: one sheet seen from behind holds its front's normal.
  const auto part_sheet = [&]() {
    const double whole = drawn_light(wall_60, 60.f, level_face, false);
    show_normal({0.0, -1.0, 0.0});
    const double alone = drawn_light(wall_60, 60.f, level_face, false) / whole;
    const double reused = drawn_light(wall_60, 60.f, level_face, true) / whole;
    show_normal({0.0, 1.0, 0.0});
    std::printf("   %.4f of the open light alone, %.4f after 16 frames of reuse (1 +- 2 %%)\n", alone, reused);
    return whole > 0.0 && std::abs(alone - 1.0) <= 0.02 && std::abs(reused - 1.0) <= 0.02;
  };

  const auto part_far_light = [&]() {
    run_frame(far_below, {.sample = Sample::None, .history = false});  // the positions
    // The sun straight from below on a wall that faces down, no ambient light; its light and the unseen surfaces' colour as kept.
    std::array<Float4, 16> texels = {};
    texels[0] = {0.f, -1.f, 0.f, 1.f};
    texels[1] = sun_texels[1];
    texels[3].w = 1.f;
    texels[4].w = 1.44f;
    fill(sun.Get(), texels.data(), sizeof(Float4));
    const std::array<Float4, 5> kept = {{{}, {4.f, 4.f, 4.f, 1.f}, {}, {0.5f, 0.5f, 0.5f, 1.f}, {}}};
    const ComPtr<ID3D12Resource> light_kept = buffer(sizeof(kept), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    const ComPtr<ID3D12Resource> kept_data = upload(kept.data(), sizeof(kept));
    list->CopyBufferRegion(light_kept.Get(), 0, kept_data.Get(), 0, sizeof(kept));
    execute();
    bound["light_kept"] = {light_kept.Get()};
    const std::array<Float4, 4> view = {{{CAMERA_HEIGHT / (0.5f * BOUNCE_WIDTH * TEXEL), 0.f, 0.f, 0.f},
                                         {0.f, 0.f, -CAMERA_HEIGHT / (0.5f * BOUNCE_HEIGHT * TEXEL), CAMERA_HEIGHT},
                                         {0.f, 0.f, 0.f, 1.f},
                                         {0.f, -1.f, 0.f, CAMERA_HEIGHT}}};
    // A range asked for as the host's `text` clamps it: up to a number, or to NO_RANGE_LIMIT.
    const auto clamped = [](const std::string& text, const char* clamp, float asked) {
      constexpr const char* LOWEST = "1.f), ";
      constexpr const char* LIMIT = "NO_RANGE_LIMIT";
      const size_t at = text.find(clamp);
      const size_t lowest = (at != std::string::npos) ? text.find(LOWEST, at) : std::string::npos;
      if (lowest == std::string::npos) return 0.f;
      std::string longest = text.substr(lowest + std::strlen(LOWEST), 40);
      if (longest.starts_with(LIMIT)) {
        const std::string value = std::string("static constexpr float ") + LIMIT + " = ";
        const size_t made = text.find(value);
        longest = (made != std::string::npos) ? text.substr(made + value.size(), 40) : "";
      }
      return std::min(asked, std::strtof(longest.c_str(), nullptr));
    };
    const auto light_from = [&](const Scene& scene, float asked, const std::string& text) {
      bound["position_pool"] = {scene.vertices.Get()};
      bind_pass(&paths_nrd, scene.tlas.Get());
      set(&paths_nrd, "Settings", "frame", frame);
      set(&paths_nrd, "Settings", "width", WIDTH);
      set(&paths_nrd, "Settings", "height", HEIGHT);
      set(&paths_nrd, "Settings", "grass_shadow_range", 3.f);
      set(&paths_nrd, "Paths", "view_projection", view);
      set(&paths_nrd, "Paths", "bounce_width", BOUNCE_WIDTH);
      set(&paths_nrd, "Paths", "bounce_height", BOUNCE_HEIGHT);
      set(&paths_nrd, "Paths", "bounce_scale", SCALE);
      set(&paths_nrd, "Paths", "path_flags", PATH_TRACING | PATH_GUIDES | PATH_AMBIENT | PATH_KEEP_CUBE);
      set(&paths_nrd, "Paths", "path_samples", 1u);
      set(&paths_nrd, "Paths", "path_bounces", 1u);
      set(&paths_nrd, "Paths", "bounce_range", clamped(text, "std::clamp(shared.rt_bounce_range, ", asked));
      set(&paths_nrd, "Paths", "sky_range", clamped(text, "std::clamp(shared.rt_ambient_range, ", asked));
      dispatch(&paths_nrd);
      return mean_bounce();
    };
    std::string old_host = host;
    for (size_t at = old_host.find(", NO_RANGE_LIMIT"); at != std::string::npos; at = old_host.find(", NO_RANGE_LIMIT", at)) old_host.replace(at, 16, ", 1000.f");
    constexpr float NO_LIMIT = 1.0e6f;  // rt_scene.hpp LIGHT_RANGE_METRES
    const double near_light = light_from(near_wall, NO_LIMIT, host);
    const double far_light = light_from(far_wall, NO_LIMIT, host);
    const double at_100 = light_from(far_wall, 100.f, host);
    const double before = light_from(far_wall, NO_LIMIT, old_host);
    fill(sun.Get(), sun_texels.data(), sizeof(Float4));
    bound.erase("light_kept");
    bound.erase("position_pool");
    const auto arrives = [&](double light) { return near_light > 0.0 && std::abs((light / near_light) - 1.0) <= 0.01; };
    std::printf("   the wall 12 m up %.4f, 3,000 m up %.4f (1 %%), at 100 m %.4f (0); the host's end at 1,000 m: %.4f, %s\n", near_light, far_light, at_100, before,
                arrives(before) ? "NOT caught" : "caught");
    return arrives(far_light) && at_100 == 0.0 && !arrives(before);
  };

  const auto part_one_ray = [&]() {
    // The brief's closed form over the wall's share of the sky, rays ended at 1000 m: half sky + half wall x albedo x half sky.
    constexpr float RANGE = 1000.f;
    constexpr float ALBEDO = 128.f / 255.f;
    constexpr double TOLERANCE = 0.005;
    constexpr uint32_t FRAMES = 48;
    constexpr uint32_t STRIP = 56;  // texels away from the wall that are traced
    struct Columns {
      const char* name;
      double from;
      double to;  // metres from the wall
      double wanted;
    };
    constexpr std::array<Columns, 2> COLUMNS = {{{"0.25 to 1 m", 0.25, 1.0, 0.6265}, {"0.04 to 0.20 m", 0.04, 0.2, 0.6257}}};
    constexpr float HALF = 1500.f;
    const std::array<std::array<float, 3>, 6> ground = {{{-HALF, 0.f, -HALF}, {HALF, 0.f, -HALF}, {HALF, 0.f, HALF}, {-HALF, 0.f, -HALF}, {HALF, 0.f, HALF}, {-HALF, 0.f, HALF}}};
    const std::array<std::array<float, 3>, 6> wall_left = {{{LEFT, 0.f, -HALF}, {LEFT, 0.f, HALF}, {LEFT, HALF, HALF}, {LEFT, 0.f, -HALF}, {LEFT, HALF, HALF}, {LEFT, HALF, -HALF}}};
    const std::array<std::array<float, 3>, 6> wall_top = {{{-HALF, 0.f, 0.f}, {HALF, 0.f, 0.f}, {HALF, HALF, 0.f}, {-HALF, 0.f, 0.f}, {HALF, HALF, 0.f}, {-HALF, HALF, 0.f}}};
    // The surfaces past the first that the host hands on for 0 asked, read in its source.
    const std::string host_now = host_with_fault();
    const std::string handed_on = "pt_frame.bounces : std::clamp(shared.rt_path_bounces, 0u, 8u)";
    const size_t sent = host_now.find(handed_on);
    const uint32_t bounces = (sent != std::string::npos && host_now.find(handed_on, sent + 1) == std::string::npos) ? 0u : 1u;
    std::printf("   the host hands 0 surfaces past the first on as %u\n", bounces);

    run_frame(far_below, {.sample = Sample::None, .history = false});  // the positions
    std::array<Float4, 16> even_sky = sun_texels;  // no sun, the sky 1 from everywhere
    for (int face = 0; face < 6; ++face) even_sky[3 + face] = {1.f, 1.f, 1.f, 1.f};
    fill(sun.Get(), even_sky.data(), sizeof(Float4));
    std::array<Float4, 16> kept = {};
    kept[3] = {ALBEDO, ALBEDO, ALBEDO, 1.f};
    const ComPtr<ID3D12Resource> light_kept = buffer(sizeof(kept), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    const ComPtr<ID3D12Resource> kept_upload = upload(kept.data(), sizeof(kept));
    list->CopyBufferRegion(light_kept.Get(), 0, kept_upload.Get(), 0, sizeof(kept));
    execute();
    bound["light_kept"] = {light_kept.Get()};
    const std::array<Float4, 4> view = {{{CAMERA_HEIGHT / (0.5f * BOUNCE_WIDTH * TEXEL), 0.f, 0.f, 0.f},
                                         {0.f, 0.f, -CAMERA_HEIGHT / (0.5f * BOUNCE_HEIGHT * TEXEL), CAMERA_HEIGHT},
                                         {0.f, 0.f, 0.f, 1.f},
                                         {0.f, -1.f, 0.f, CAMERA_HEIGHT}}};
    const auto ask = [&](Pass* pass, const Scene& scene) {
      bound["position_pool"] = {scene.vertices.Get()};
      bind_pass(pass, scene.tlas.Get());
      set(pass, "Settings", "width", WIDTH);
      set(pass, "Settings", "height", HEIGHT);
      set(pass, "Paths", "view_projection", view);
      set(pass, "Paths", "bounce_width", BOUNCE_WIDTH);
      set(pass, "Paths", "bounce_height", BOUNCE_HEIGHT);
      set(pass, "Paths", "bounce_scale", SCALE);
      set(pass, "Paths", "path_flags", PATH_TRACING | PATH_GUIDES | PATH_AMBIENT | PATH_KEEP_CUBE);
      set(pass, "Paths", "path_samples", 1u);
      set(pass, "Paths", "path_bounces", bounces);
      set(pass, "Paths", "lights_in_bounce", LIGHTS_ONE_RAY);
      set(pass, "Paths", "bounce_range", RANGE);
      set(pass, "Paths", "sky_range", RANGE);
      set(pass, "Paths", "sharc_scene_scale", 50.f);
    };
    const std::array<std::pair<const char*, Pass*>, 2> builds = {{{"the paths", &one_ray}, {"SHaRC's, its cache empty", &one_ray_sharc}}};
    bool holds = true;
    for (const bool left : {true, false}) {
      std::vector<std::array<float, 3>> corners(ground.begin(), ground.end());
      const auto& wall = left ? wall_left : wall_top;
      corners.insert(corners.end(), wall.begin(), wall.end());
      const Scene scene = scene_of(corners);
      const uint32_t width = left ? STRIP : BOUNCE_WIDTH;
      const uint32_t height = left ? BOUNCE_HEIGHT : STRIP;
      for (const auto& [build, pass] : builds) {
        ask(pass, scene);
        std::array<double, 2> sums = {};
        std::array<double, 2> counts = {};
        size_t raised = 0;  // rays with the light of one the roulette kept: 1.02 x the wall's
        for (uint32_t index = 0; index < FRAMES; ++index) {
          ++frame;
          set(pass, "Settings", "frame", frame);
          dispatch(pass, width, height);
          std::vector<Float4> light;
          read(bounce.Get(), &light, 0, width, height);
          for (uint32_t y = 0; y < height; ++y) {
            for (uint32_t x = 0; x < width; ++x) {
              // A bounce texel's render pixel is the second of its two (rt_path.hlsli TexelSurface).
              const double from_wall = ((((left ? x : y) * SCALE) + (SCALE / 2)) + 0.5) * (TEXEL / SCALE);
              for (size_t column = 0; column < COLUMNS.size(); ++column) {
                if (from_wall < COLUMNS[column].from || from_wall > COLUMNS[column].to) continue;
                const float arrived = light[(size_t{y} * width) + x].y;
                raised += (arrived > ALBEDO * 1.01f && arrived < 0.99f) ? 1 : 0;
                sums[column] += arrived;
                counts[column] += 1.0;
              }
            }
          }
        }
        for (size_t column = 0; column < COLUMNS.size(); ++column) {
          const double got = sums[column] / counts[column];
          const bool held = std::abs(got - COLUMNS[column].wanted) <= TOLERANCE * COLUMNS[column].wanted;
          std::printf("   the wall at the picture's %s, %s, %s from it: %.4f (%.4f +- 0.5 %%)%s\n", left ? "left" : "top", build, COLUMNS[column].name, got,
                      COLUMNS[column].wanted, held ? "" : "  OFF");
          holds &= held;
        }
        if (raised != 0) std::printf("   %s: %zu rays brighter than the wall: the roulette runs  OFF\n", build, raised);
        holds &= raised == 0;
        // Path Tracing at 0 Bounces: the last frame's rays again without the sign, and some bring the kept paths' 1.02 x the wall's
        // [NV: RTXPT 1.9.0 PathTracerHandleHit.hlsli:490, after every surface].
        set(pass, "Paths", "lights_in_bounce", 0u);
        dispatch(pass, width, height);
        std::vector<Float4> unsigned_light;
        read(bounce.Get(), &unsigned_light, 0, width, height);
        size_t boosted = 0;
        for (const Float4& texel : unsigned_light) boosted += (texel.y > ALBEDO * 1.01f && texel.y < 0.99f) ? 1 : 0;
        std::printf("   %s: %zu rays of Path Tracing at 0 Bounces kept by its roulette%s\n", build, boosted, (boosted != 0) ? "" : "  OFF");
        holds &= boosted != 0;
      }
    }
    // The sky's map under an open sky: light 1, at MIP 5 a quarter [NV: RTXPT 1.9.0 IntroSample/RTGI.hlsl:76, :156, SampleUI.h:368].
    constexpr UINT MAP_MIPS = 6;
    constexpr float AT_MIP_5 = 0.25f;
    const D3D12_HEAP_PROPERTIES map_heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC map_desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
                                          .Width = 32,
                                          .Height = 32,
                                          .DepthOrArraySize = 6,
                                          .MipLevels = MAP_MIPS,
                                          .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                          .SampleDesc = {.Count = 1},
                                          .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS | D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS};
    ComPtr<ID3D12Resource> map;
    device->CreateCommittedResource(&map_heap, D3D12_HEAP_FLAG_NONE, &map_desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&map));
    std::array<D3D12_PLACED_SUBRESOURCE_FOOTPRINT, 6 * MAP_MIPS> footprints = {};
    uint64_t map_size = 0;
    device->GetCopyableFootprints(&map_desc, 0, static_cast<UINT>(footprints.size()), 0, footprints.data(), nullptr, nullptr, &map_size);
    std::vector<float> map_light(map_size / sizeof(float), 1.f);
    for (size_t index = MAP_MIPS - 1; index < footprints.size(); index += MAP_MIPS) {
      std::fill_n(map_light.begin() + static_cast<ptrdiff_t>(footprints[index].Offset / sizeof(float)), 4, AT_MIP_5);  // a face's one texel
    }
    const ComPtr<ID3D12Resource> map_upload = upload(map_light.data(), map_light.size() * sizeof(float));
    for (UINT index = 0; index < footprints.size(); ++index) {
      const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = map.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = index};
      const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = map_upload.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprints[index]};
      list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    }
    execute();
    bound["env_map"] = {map.Get()};
    std::vector<std::array<float, 3>> wall_corners(ground.begin(), ground.end());
    wall_corners.insert(wall_corners.end(), wall_left.begin(), wall_left.end());
    const Scene walled = scene_of(wall_corners);
    struct SkyAsked {
      const char* name;
      uint32_t form;  // rt_env.hlsli ENV_FORM_*
      uint32_t lights;
      float wanted;
    };
    for (const SkyAsked& asked : {SkyAsked{"NVIDIA's sky by the one ray", 2, LIGHTS_ONE_RAY, AT_MIP_5}, SkyAsked{"by Path Tracing at 0 Bounces", 2, 0, 1.f},
                                  SkyAsked{"the Game's Look by the one ray", 1, LIGHTS_ONE_RAY, 1.f}}) {
      std::array<uint32_t, 72> fit = {};  // rt_env.hlsli EnvFit: form, scale and base alone
      fit[2] = asked.form;
      for (size_t word = 3; word < 7; ++word) fit[word] = std::bit_cast<uint32_t>(1.f);
      const ComPtr<ID3D12Resource> env_fit = upload(fit.data(), sizeof(fit));
      bound["env_fit"] = {env_fit.Get()};
      for (const auto& [build, pass] : builds) {
        ask(pass, far_below);
        set(pass, "Paths", "lights_in_bounce", asked.lights);
        set(pass, "Settings", "frame", ++frame);
        dispatch(pass, STRIP, STRIP);
        std::vector<Float4> light;
        read(bounce.Get(), &light, 0, STRIP, STRIP);
        const auto [least, most] = std::ranges::minmax(light, {}, &Float4::y);
        const bool held = std::abs(least.y - asked.wanted) <= 0.001f && std::abs(most.y - asked.wanted) <= 0.001f;
        std::printf("   %s, %s: %.4f to %.4f (%.2f)%s\n", asked.name, build, least.y, most.y, asked.wanted, held ? "" : "  OFF");
        holds &= held;
        if (asked.lights == 0u) continue;  // the roulette's boost
        // Beside the wall: a ray that met it brings the wall's albedo x the sky at the same MIP [NV: RTXPT 1.9.0 IntroSample/RTGI.hlsl:149].
        ask(pass, walled);
        set(pass, "Settings", "frame", ++frame);
        dispatch(pass, STRIP, STRIP);
        read(bounce.Get(), &light, 0, STRIP, STRIP);
        size_t from_wall = 0;
        size_t brighter = 0;
        for (const Float4& texel : light) {
          from_wall += (std::abs(texel.y - (ALBEDO * asked.wanted)) <= 0.01f * ALBEDO * asked.wanted) ? 1 : 0;
          brighter += ((texel.y > 1.01f * ALBEDO * asked.wanted && texel.y < 0.99f * asked.wanted) || texel.y > 1.01f * asked.wanted) ? 1 : 0;
        }
        std::printf("   %s, %s: %zu rays by the wall, %zu brighter than it or the sky%s\n", asked.name, build, from_wall, brighter,
                    (from_wall != 0 && brighter == 0) ? "" : "  OFF");
        holds &= from_wall != 0 && brighter == 0;
      }
    }
    bound.erase("env_map");
    bound.erase("env_fit");
    bound.erase("position_pool");
    bound.erase("light_kept");
    fill(sun.Get(), sun_texels.data(), sizeof(Float4));
    return holds;  // the text missing: one surface more in the runs above, and they miss the closed form
  };

  const auto part_map = [&]() {
    // The map lies from its corner, the world's origin, 678 x 556 units; `units` a metre, so the room is the same one at every scale.
    struct Room {
      const char* name;
      float units;
    };
    // A ceiling far up: a visibility ray that ends by a share of its length stops before the wall there, 1 % of 100 m. The flattest rays end at the
    // reach under both, their light the sky's: (100 / 2000)^2 of a cosine's.
    constexpr float HIGH = 100.f;
    constexpr double PAST_THE_REACH = 0.0025;
    bool holds = true;
    std::vector<double> means;
    for (const Room& room : {Room{"at full size", 1.f}, Room{"on the map", 0.04f}}) {
      const float size = room.units / 0.04f;
      constexpr float GROUND = 20.f;  // units over the map's sea
      const float height = CAMERA_HEIGHT * room.units;
      const std::array<float, 4> eye = {400.f * size, (GROUND * size) + height, 300.f * size, room.units};
      const auto level = [&](float metres) { return level_corners(339.f * size, (GROUND * size) + (metres * room.units), 278.f * size, 339.f * size, 278.f * size); };
      const auto scene_with = [&](float metres) {
        Corners corners = level(0.f);
        const Corners upper = level(metres);
        corners.insert(corners.end(), upper.begin(), upper.end());
        return scene_of(corners, 0x01, eye);
      };
      const Scene closed = scene_with(2.f);
      const Scene walled = scene_with(1.7f);
      const Scene closed_high = scene_with(HIGH);
      const Scene walled_high = scene_with(HIGH - 0.5f);
      const Step step = {.sample = Sample::Ceiling, .left = LEFT * room.units, .previous_left = LEFT * room.units, .height = height, .previous_height = height,
                         .range = 2000.f * room.units, .from_eye = true, .eye = eye, .ceiling = 2.f * room.units};
      bound_scene = nullptr;
      const double basic = furnace(closed, step);
      Step traced_step = step;
      traced_step.ray_traced = true;
      const double traced = furnace(closed, traced_step);
      // Last frame's samples behind a wall that is new, as part 7's.
      const auto arriving = [&](const Scene& before, const Scene& scene, float ceiling) {
        Step now = step;
        now.ceiling = ceiling * room.units;
        now.history = false;
        run_frame(before, now);
        now.history = true;
        now.sample = Sample::None;
        run_frame(scene, now);
        return mean_bounce();
      };
      const double through = arriving(closed, walled, 2.f);
      const double open = arriving(closed, closed, 2.f);
      const double through_high = arriving(closed_high, walled_high, HIGH);
      const double open_high = arriving(closed_high, closed_high, HIGH);
      bound_scene = nullptr;
      std::printf("   the room %s: %.5f, Ray Traced %.5f (1 +- %.3f); through a wall 0.3 m before the samples %.7f (0), without it %.4f\n", room.name, basic, traced, FURNACE_TOLERANCE, through, open);
      std::printf("      %.0f m up, through a wall 0.5 m before the samples %.5f (the sky past the reach under it: %.4f at most), without it %.4f\n", HIGH, through_high, PAST_THE_REACH, open_high);
      holds = holds && std::abs(basic - 1.0) <= FURNACE_TOLERANCE && std::abs(traced - 1.0) <= FURNACE_TOLERANCE && through < 1e-5 && open > 0.4
              && through_high < 2.0 * PAST_THE_REACH && open_high > 0.4;
      means.insert(means.end(), {basic, traced});
    }
    return holds && std::abs(means[2] - means[0]) <= FURNACE_TOLERANCE && std::abs(means[3] - means[1]) <= FURNACE_TOLERANCE;
  };

  // The parts with smoke (28, 34): the middle's texels, their rays' start over the ground (rt_scene.hlsli SurfaceOffset).
  constexpr uint32_t PATCH = 64;  // texels
  constexpr uint32_t PATCH_LEFT = (BOUNCE_WIDTH - PATCH) / 2;
  constexpr uint32_t PATCH_TOP = (BOUNCE_HEIGHT - PATCH) / 2;
  constexpr float MIDDLE_Z = 0.5f * BOUNCE_HEIGHT * TEXEL;
  constexpr double START = 0.0029994224 + (0.001 * CAMERA_HEIGHT);
  // What their paths look a hit up in: last frame's colour, `light` by the pixel's column, every place taken for the hit's.
  struct HitsSeen {
    ComPtr<ID3D12Resource> colour;
    ComPtr<ID3D12Resource> places;
  };
  const auto hits_seen = [&](const std::function<float(size_t)>& light) {
    const HitsSeen hits = {texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT), texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT)};
    std::vector<Float4> texels(size_t{WIDTH} * HEIGHT);
    for (size_t index = 0; index < texels.size(); ++index) {
      const float there = light(index % WIDTH);
      texels[index] = {there, there, there, 1.f};
    }
    fill(hits.colour.Get(), texels.data(), sizeof(Float4));
    std::ranges::fill(texels, Float4{0.f, 0.f, 0.f, 2.0e6f});
    fill(hits.places.Get(), texels.data(), sizeof(Float4));
    return hits;
  };
  const auto smoke_scene = [&](const std::vector<std::array<float, 3>>& solids, const std::vector<tw_test::SmokeCard>& smoke) {
    return tw_test::MakeSmokeScene(
        device.Get(), list.Get(), solids, smoke, {0.f, 1.f, 0.f}, upload,
        [&](uint64_t size, bool structure) {
          return buffer(size, D3D12_HEAP_TYPE_DEFAULT, structure ? D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE : D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
        },
        execute);
  };
  const auto bind_paths = [&](Pass* pass, const Scene& scene, const tw_test::SmokeScene& smoke, const HitsSeen& hits, bool in_smoke_scene = true) {
    const std::map<std::string, std::vector<ID3D12Resource*>> others = bound;
    bound["previous_color"] = {hits.colour.Get()};
    bound["previous_positions"] = {hits.places.Get()};
    bound["records"] = {smoke.records.Get()};
    bound["uv_pool"] = {smoke.uv_pool.Get()};
    bound["position_pool"] = {smoke.position_pool.Get()};
    if (in_smoke_scene) bound["smoke_scene"] = {smoke.tlas.Get()};
    bind_pass(pass, scene.tlas.Get());
    bound = others;
  };
  const auto fill_sun = [&](float over, float beside, float under) {
    std::array<Float4, 16> texels = sun_texels;  // the haze's stay
    texels[0] = {0.f, 1.f, 0.f, 0.f};
    for (int face = 0; face < 6; ++face) texels[3 + face] = {beside, beside, beside, 1.f};
    texels[5] = {over, over, over, 1.f};
    texels[6] = {under, under, under, 1.f};
    fill(sun.Get(), texels.data(), sizeof(Float4));
  };
  const auto patch_mean = [&]() {
    std::vector<Float4> texels;
    read(bounce.Get(), &texels, PATCH_LEFT, PATCH);
    double sum = 0.0;
    for (uint32_t index = PATCH_TOP * PATCH; index < (PATCH_TOP + PATCH) * PATCH; ++index) sum += texels[index].y;
    return sum / (PATCH * PATCH);
  };
  constexpr uint32_t SMOKE_STORE_BOXES = 32u;  // rt_camera.hlsli

  // Smoke on the paths' first rays. The truth: the cosine's integral over the middle's texels on the processor, each card turned as the
  // game turns it.
  const auto part_smoke = [&]() {
    using Vector = std::array<double, 3>;
    const auto dot = [](const Vector& a, const Vector& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); };
    const auto cross = [](const Vector& a, const Vector& b) { return Vector{(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])}; };
    const auto along_ray = [](const Vector& from, const Vector& direction, double metres) {
      return Vector{from[0] + (direction[0] * metres), from[1] + (direction[1] * metres), from[2] + (direction[2] * metres)};
    };
    const auto unit = [&](const Vector& a) {
      const double length = std::sqrt(dot(a, a));
      return Vector{a[0] / length, a[1] / length, a[2] / length};
    };
    // What the cards let through from `origin` for `range` metres (rt_smoke_rays.hlsli SmokeAlong; each one's opacity whole, its viewer the
    // camera's distance behind the start). Their light is 1: what they block, they send.
    const Vector camera = {0.0, CAMERA_HEIGHT, 0.0};
    const auto left_by = [&](const std::vector<tw_test::SmokeCard>& cards, const Vector& origin, const Vector& direction, double range) {
      const Vector to_origin = {origin[0] - camera[0], origin[1] - camera[1], origin[2] - camera[2]};
      const Vector viewer = along_ray(origin, direction, -std::sqrt(dot(to_origin, to_origin)));
      double left = 1.0;
      for (const tw_test::SmokeCard& card : cards) {
        const Vector middle = {card.middle[0], card.middle[1], card.middle[2]};
        Vector side = {card.side[0], card.side[1], card.side[2]};
        Vector up = {card.up[0], card.up[1], card.up[2]};
        if (card.kind == 0) {
          const Vector back = unit({viewer[0] - middle[0], viewer[1] - middle[1], viewer[2] - middle[2]});
          const Vector right = unit(cross(back, (std::abs(back[1]) < 0.9901112) ? Vector{0.0, 1.0, 0.0} : Vector{1.0, 0.0, 0.0}));
          const Vector over = cross(right, back);
          side = along_ray({}, right, std::sqrt(dot(side, side)));
          up = along_ray({}, over, std::sqrt(dot(up, up)));
        }
        const Vector normal = cross(side, up);
        const double along = dot({middle[0] - origin[0], middle[1] - origin[1], middle[2] - origin[2]}, normal) / dot(normal, direction);
        if (!(along < range && along > -card.radius)) continue;
        const Vector there = along_ray(origin, direction, along);
        const Vector offset = {there[0] - middle[0], there[1] - middle[1], there[2] - middle[2]};
        const double at_side = dot(offset, side) / dot(side, side);
        const double at_up = dot(offset, up) / dot(up, up);
        if (!(std::abs(at_side) < 1.0 && std::abs(at_up) < 1.0)) continue;
        const double half_chord = card.radius * std::sqrt(std::max(1.0 - (at_side * at_side) - (at_up * at_up), 1e-4));
        left *= 1.0 - (card.opacity * std::clamp((along + half_chord) / (2.0 * half_chord), 0.0, 1.0) * std::clamp((range - along) / (range * 0.05), 0.0, 1.0));
      }
      return left;
    };
    // Sixteen round the middle, 3 to 30 m off: ten in the open half, wide, six low under the ceiling. The first ones stand in the world.
    std::vector<tw_test::SmokeCard> cards;
    for (int index = 0; index < 16; ++index) {
      const bool open = index < 10;
      const double turn = (index * 2.399963) + 0.4;
      const double metres = open ? 3.0 + (27.0 * ((index * 7) % 10) / 9.0) : 3.0 + (index - 10.0);
      const double height = open ? metres * (0.35 + (0.6 * ((index * 3) % 10) / 9.0)) : 0.5 + (0.2 * (index - 10));
      const double level = std::sqrt((metres * metres) - (height * height));
      const float half = open ? static_cast<float>(metres * 0.45) : 1.2f;
      const std::array<float, 3> middle = {static_cast<float>((open ? -1.0 : 1.0) * level * std::abs(std::cos(turn))), static_cast<float>(height), static_cast<float>(MIDDLE_Z + (level * std::sin(turn)))};
      // Toward the sun (straight up) its right is -z and its up x.
      cards.push_back((index % 5 == 0) ? tw_test::SmokeCard{.middle = middle, .side = {0.f, 0.f, half}, .up = {0.6f * half, 0.8f * half, 0.f}}
                                       : tw_test::SmokeCard{.middle = middle, .side = {0.f, 0.f, -half}, .up = {0.8f * half, 0.f, 0.f}, .kind = 0});
    }
    // A flame over the open half too, not in the truth: the paths must not meet it (its torch lights the scene).
    std::vector<tw_test::SmokeCard> with_flame = cards;
    with_flame.push_back({.middle = {-6.f, 4.f, MIDDLE_Z}, .side = {0.f, 0.f, -3.f}, .up = {2.4f, 0.f, 0.f}, .kind = 0, .own_light = 40.f});
    std::vector<tw_test::SmokeCard> solid = cards;
    for (tw_test::SmokeCard& card : solid) card.opacity = 1.f;
    // The ceiling over x > 0 in strips of 2 m, white and black; elsewhere the cube, 2 from above and 0.5 from the other five, scaled to the game's
    // ambient there: 2 / 1.25 (rt_sky.hlsli SkyCalibration).
    const auto light_from = [&](const Vector& origin, const Vector& direction, const std::vector<tw_test::SmokeCard>* smoke) {
      double range = 1.0e4;
      double light = ((2.0 * direction[1] * direction[1]) + (0.5 * (1.0 - (direction[1] * direction[1])))) * 1.6;
      const double reach = (2.0 - origin[1]) / direction[1];
      const Vector there = along_ray(origin, direction, reach);
      if (reach < 1000.0 && there[0] > 0.0 && there[0] < 600.0 && std::abs(there[2] - MIDDLE_Z) < 300.0) {
        range = reach;
        light = (there[0] - (4.0 * std::floor(there[0] / 4.0)) < 2.0) ? 1.0 : 0.0;
      }
      if (smoke == nullptr) return light;
      const double left = left_by(*smoke, origin, direction, range * 1.001);
      return (light * left) + 1.0 - left;
    };
    const std::array<const std::vector<tw_test::SmokeCard>*, 3> smokes = {nullptr, &cards, &solid};
    std::array<double, 3> truth = {};
    double covered = 0.0;
    constexpr int PLACES = 5;
    constexpr int RAYS = 384;
    for (int place = 0; place < PLACES * PLACES; ++place) {
      const Vector origin = {(((place % PLACES) + 0.5) / PLACES - 0.5) * PATCH * TEXEL, START, MIDDLE_Z + ((((place / PLACES) + 0.5) / PLACES - 0.5) * PATCH * TEXEL)};
      for (int ray = 0; ray < RAYS * RAYS; ++ray) {
        const double share = ((ray % RAYS) + 0.5) / RAYS;
        const double angle = 2.0 * PI * ((ray / RAYS) + 0.5) / RAYS;
        const Vector direction = {std::sqrt(share) * std::cos(angle), std::sqrt(1.0 - share), std::sqrt(share) * std::sin(angle)};
        for (size_t kind = 0; kind < smokes.size(); ++kind) truth[kind] += light_from(origin, direction, smokes[kind]) / (double{RAYS} * RAYS * PLACES * PLACES);
        covered += (left_by(cards, origin, direction, 1.0e4) < 0.999) ? 1.0 / (double{RAYS} * RAYS * PLACES * PLACES) : 0.0;
      }
    }

    // Last frame's colour by the hit's x and z, half a metre a pixel.
    const std::array<Float4, 4> hits_view = {{{1.f / 960.f, 0.f, 0.f, 0.f}, {0.f, 0.f, -1.f / 540.f, 0.f}, {0.f, 0.f, 0.f, 1.f}, {0.f, 0.f, 0.f, 1.f}}};
    const HitsSeen hits = hits_seen([](size_t column) { return (column % 8 < 4) ? 1.f : 0.f; });
    // The mean over the middle's texels: through ReSTIR GI, or the paths' own. `elsewhere`: a frame 40 m away before each one, no history.
    const auto lit = [&](const Scene& scene, const tw_test::SmokeScene& smoke, bool reused, bool smoked, bool in_smoke_scene = true, bool elsewhere = false) {
      Pass* const pass = reused ? &paths : &paths_nrd;
      bind_paths(pass, scene, smoke, hits, in_smoke_scene);
      set(pass, "Paths", "path_samples", 1u);
      set(pass, "Paths", "path_bounces", 1u);
      set(pass, "Paths", "smoke_store", smoked ? SMOKE_STORE_BOXES : 0u);
      const int settled = reused ? 32 : 0;
      const int frames = settled + (reused ? 96 : 64);
      double sum = 0.0;
      for (int index = 0; index < frames; ++index) {
        if (elsewhere) run_frame(scene, {.left = LEFT + 40.f, .range = 1000.f, .ray_traced = true, .history = false, .traced = pass, .hits_view = hits_view});
        run_frame(scene, {.range = 1000.f, .ray_traced = true, .history = index > 0 && !elsewhere, .traced = pass, .hits_view = hits_view});
        if (index >= settled) sum += patch_mean();
      }
      return sum / (frames - settled);
    };
    bool holds = covered > 0.5 && std::abs((truth[1] / truth[0]) - 1.0) > 0.05;
    std::printf("   the processor: %.4f through the smoke, %.4f through solid smoke, %.4f without; smoke in %.2f of the directions (over 0.5)\n", truth[1], truth[2], truth[0], covered);
    const auto judge = [&](const char* name, double measured, double expected, bool right = true) {
      const bool close = std::abs((measured / expected) - 1.0) <= 0.01;
      std::printf("   %s: %.4f against %.4f%s\n", name, measured, expected, (close == right) ? "" : (right ? ", NOT within 1 %" : ", NOT seen"));
      holds = holds && close == right;
    };
    fill_sun(2.f, 0.5f, 0.5f);
    bound_scene = nullptr;  // half_ceiling is this call's own
    const Scene half_ceiling = level_plane(300.f, 2.f, MIDDLE_Z, 300.f);
    const tw_test::SmokeScene sixteen = smoke_scene(level_corners(300.f, 2.f, MIDDLE_Z, 300.f, 300.f), with_flame);
    for (const bool reused : {true, false}) {
      judge(reused ? "ReSTIR GI without smoke" : "the paths alone without smoke", lit(half_ceiling, sixteen, reused, false), truth[0]);
      judge(reused ? "ReSTIR GI" : "the paths alone", lit(half_ceiling, sixteen, reused, true), truth[1]);
    }
    judge("ReSTIR GI, last frame's camera 40 m away", lit(half_ceiling, sixteen, true, true, true, true), truth[1]);
    const tw_test::SmokeScene sixteen_solid = smoke_scene(level_corners(300.f, 2.f, MIDDLE_Z, 300.f, 300.f), solid);
    for (const bool reused : {true, false}) {
      judge(reused ? "ReSTIR GI, solid smoke" : "the paths alone, solid smoke", lit(half_ceiling, sixteen_solid, reused, true), truth[2]);
    }
    judge("planted: the scene of solids asked for smoke", lit(half_ceiling, sixteen, false, true, false), truth[1], false);
    // A ceiling's underside over black smoke: the light x 0.4, whatever the scale of its sky.
    fill_sun(2.f, 0.5f, 0.05f);
    std::vector<Float4> facing(size_t{WIDTH} * HEIGHT, {0.f, -1.f, 0.f, 0.f});
    fill(guide_normals.Get(), facing.data(), sizeof(Float4));
    const tw_test::SmokeScene below = smoke_scene(level_corners(0.f, -100.f, 0.f, 1.f, 1.f), {{.middle = {0.f, -5.f, MIDDLE_Z}, .side = {3000.f, 0.f, 0.f}, .up = {0.f, 0.f, 3000.f}, .colour = {}}});
    for (const bool reused : {true, false}) {
      judge(reused ? "ReSTIR GI, black smoke under a ceiling" : "the paths alone, black smoke under a ceiling", lit(far_below, below, reused, true) / lit(far_below, below, reused, false), 0.4);
    }
    std::ranges::fill(facing, Float4{0.f, 1.f, 0.f, 0.f});
    fill(guide_normals.Get(), facing.data(), sizeof(Float4));
    // Grass 0.25 m up under one wide card at 5 m, the sky 2 all round: a ray at a cosine over 0.47 ends in the grass and brings nothing, the
    // others bring 2 x 0.4 + 0.6, so 0.7 of the light without the card. Lit by the smoke behind the grass too: 1.7.
    fill_sun(2.f, 2.f, 2.f);
    const Scene high_grass = level_plane(0.f, 0.25f, 10.f, 1500.f, 0x20);  // rt_scene.hlsli GRASS_STILL's
    const tw_test::SmokeScene over_grass = smoke_scene(level_corners(0.f, 0.25f, 10.f, 1500.f, 1500.f), {{.middle = {0.f, 5.f, MIDDLE_Z}, .side = {3000.f, 0.f, 0.f}, .up = {0.f, 0.f, 3000.f}}});
    for (const bool reused : {true, false}) {
      judge(reused ? "ReSTIR GI, smoke over grass" : "the paths alone, smoke over grass", lit(high_grass, over_grass, reused, true) / lit(high_grass, over_grass, reused, false), 0.7);
    }
    fill(sun.Get(), sun_texels.data(), sizeof(Float4));
    bound_scene = nullptr;
    return holds;
  };

  constexpr float EVERYWHERE = 1e9f;  // a plate's end
  constexpr std::array<uint32_t, 3> SHARES = {64, 110, 166};
  const auto part_fading = [&]() {
    bool holds = true;
    for (const bool ray_traced : {true, false}) {
      std::printf("   %s:", ray_traced ? "the ray-traced correction" : "Basic");
      for (const uint32_t share : SHARES) {
        const Scene fading = level_plane(0.f, 0.3f, 10.f, 1500.f, 0x01, FadeWord(share));
        bound_scene = nullptr;
        const double light = furnace(fading, {.sample = Sample::Plate, .ray_traced = ray_traced, .ceiling = 0.3f, .plate_end = EVERYWHERE, .plate_share = share});
        bound_scene = nullptr;
        const double right = 1.0 - (share / 255.0);
        std::printf(" %.4f (%.4f +- 0.02)", light, right);
        holds = holds && std::abs(light - right) <= 0.02;
      }
      std::printf("\n");
    }
    return holds;
  };
  const auto part_fading_edge = [&]() {
    bool holds = true;
    for (const uint32_t share : {SHARES.front(), SHARES.back()}) {
      const Scene fading = level_plane(-1500.f, 0.3f, 10.f, 1500.f, 0x01, FadeWord(share));
      const auto truth = [&](uint32_t column) { return 1.0 - ((share / 255.0) * (1.0 - plate_truth(column))); };
      const Step step = {.sample = Sample::Plate, .ray_traced = true, .ceiling = 0.3f, .plate_share = share};
      Step basic = step;
      basic.ray_traced = false;
      std::printf("   %u of 255 left\n", share);
      bound_scene = nullptr;
      by_band(fading, basic, "Basic", truth);
      const auto shares = by_band(fading, step, "the ray-traced correction", truth, 768);
      bound_scene = nullptr;
      holds = holds && std::all_of(shares.begin() + 1, shares.end(), [](double light) { return std::abs(light - 1.0) <= 0.03; });
    }
    return holds;
  };
  const auto part_fading_moves = [&]() {
    constexpr int BEFORE = 40;
    constexpr int FADE = 12;
    constexpr int AFTER = 24;
    std::vector<Scene> scenes;
    std::array<uint32_t, FADE + 1> left = {};
    for (int step = 0; step <= FADE; ++step) {
      left[step] = static_cast<uint32_t>(std::lround(255.0 * step / FADE));
      scenes.push_back(level_plane(0.f, 0.3f, 10.f, 1500.f, 0x01, FadeWord(left[step])));
    }
    // The light of the frames in which the plate comes, or goes, over the right one's; the first of them with nine tenths of the open light.
    const auto moving = [&](bool comes, bool ray_traced) {
      double light = 0.0;
      double right = 0.0;
      int whole = 0;
      for (int index = 0; index < BEFORE + FADE + AFTER; ++index) {
        const int step = std::clamp(index + 1 - BEFORE, 0, FADE);
        const int part = (comes ? step : (FADE - step));
        run_frame(scenes[part], {.sample = Sample::Plate, .ray_traced = ray_traced, .history = index > 0, .ceiling = 0.3f, .plate_end = EVERYWHERE, .plate_share = left[part]});
        if (index < BEFORE) continue;
        const double mean = mean_bounce();
        if (index < BEFORE + FADE) {
          light += mean;
          right += 1.0 - (left[part] / 255.0);
        }
        if (whole == 0 && mean >= 0.9) whole = index + 1 - BEFORE;
      }
      std::printf("   it %s, %s: %.4f of the light of its 12 frames", comes ? "comes" : "goes", ray_traced ? "the ray-traced correction" : "Basic", light / right);
      if (!comes) std::printf(", nine tenths after %d frames (0: not in %d)", whole, FADE + AFTER);
      std::printf("\n");
      return light / right;
    };
    bool holds = true;
    bound_scene = nullptr;
    for (const bool ray_traced : {true, false}) {
      holds = std::abs(moving(true, ray_traced) - 1.0) <= 0.05 && holds;
      holds = moving(false, ray_traced) > 0.33 && holds;
    }
    bound_scene = nullptr;
    return holds;
  };
  const auto part_fading_paths = [&]() {
    constexpr uint32_t SHARE = 110;
    constexpr float PLATE = 0.3f;
    const Scene fading = level_plane(0.f, PLATE, 10.f, 1500.f, 0x01, FadeWord(SHARE));
    bound["position_pool"] = {fading.vertices.Get()};
    bound_scene = nullptr;
    bind_pass(&paths, fading.tlas.Get());
    set(&paths, "Paths", "path_samples", 1u);
    set(&paths, "Paths", "path_bounces", 1u);
    run_frame(fading, {.history = false, .spatial_samples = 0, .traced = &paths});
    bound.erase("position_pool");
    bound_scene = nullptr;
    size_t kept = 0;
    size_t met = 0;
    size_t wrong = 0;
    for (const RTXDI_PackedGIReservoir& reservoir : read_reservoirs(GI_TEMPORAL_OUTPUT)) {
      if ((reservoir.packed_miscData_age_M & 0xFFu) == 0) continue;
      ++kept;
      const bool on_plate = reservoir.position[1] < 2.f * PLATE;
      met += on_plate ? 1 : 0;
      // The step of 65,536 that the share lies in: these 16 bits do not say on which side of it a white number of 24 was.
      const uint32_t number = reservoir.packed_miscData_age_M >> 16;
      if (number == SHARE * 65536 / 255) continue;
      wrong += (on_plate != (number < SHARE * 65536 / 255)) ? 1 : 0;
    }
    std::printf("   %zu samples, %.4f of them on the plate (%.4f), %zu with another number than their path's\n", kept, static_cast<double>(met) / kept, SHARE / 255.0, wrong);
    return kept > TEXELS / 100 * 99 && std::abs((static_cast<double>(met) / kept) - (SHARE / 255.0)) < 0.005 && wrong == 0;
  };
  const auto part_fading_kept = [&]() {
    constexpr uint32_t SHARE = 110;
    constexpr float PLATE = 0.3f;
    const Scene fading = level_plane(0.f, PLATE, 10.f, 1500.f, 0x01, FadeWord(SHARE));
    bool holds = true;
    bound_scene = nullptr;
    for (const bool ray_traced : {true, false}) {
      size_t kept = 0;
      size_t wrong = 0;
      for (int index = 0; index < 4; ++index) {
        run_frame(fading, {.sample = Sample::Plate, .ray_traced = ray_traced, .history = index > 0, .ceiling = PLATE, .plate_end = EVERYWHERE, .plate_share = SHARE});
        for (const uint32_t role : {GI_TEMPORAL_OUTPUT, GI_SPATIAL_OUTPUT}) {
          for (const RTXDI_PackedGIReservoir& reservoir : read_reservoirs(role)) {
            if ((reservoir.packed_miscData_age_M & 0xFFu) == 0) continue;
            ++kept;
            const uint32_t number = reservoir.packed_miscData_age_M >> 16;
            if (number == SHARE * 65536 / 255) continue;  // the share's own step, as in part 32
            wrong += ((reservoir.position[1] < 2.f * PLATE) != (number < SHARE * 65536 / 255)) ? 1 : 0;
          }
        }
      }
      std::printf("   %s: %zu of %zu kept samples with another number than their path's\n", ray_traced ? "the ray-traced correction" : "Basic", wrong, kept);
      holds = holds && kept > 0 && wrong <= kept / 10000;
    }
    bound_scene = nullptr;
    return holds;
  };
  // The bounce's bits after 1, 8 and 64 frames of part 2's sky and near ceiling: a change that touches only what fades leaves them.
  const auto say_bits = [&]() {
    for (const bool ray_traced : {false, true}) {
      for (const bool sky : {true, false}) {
        frame = 0;
        for (int index = 0; index < 64; ++index) {
          run_frame(sky ? far_below : near_ceiling, {.sample = sky ? Sample::Sky : Sample::Ceiling, .ray_traced = ray_traced, .history = index > 0});
          if (index != 0 && index != 7 && index != 63) continue;
          std::vector<uint32_t> words;
          read(bounce.Get(), &words);
          uint64_t hash = 14695981039346656037ull;  // FNV-1a's, by words
          for (const uint32_t word : words) hash = (hash ^ word) * 1099511628211ull;
          std::printf("BITS %s, %s, frame %d: %016llx\n", ray_traced ? "the ray-traced correction" : "Basic", sky ? "the sky" : "the ceiling", index + 1, hash);
        }
      }
    }
  };

  const auto part_haze_and_smoke = [&]() {
    constexpr double CARD = 3.0;
    constexpr double CEILING = 6.0;
    constexpr double COVERS = 0.5;
    constexpr tw_haze::Place EYE = {0.0, CAMERA_HEIGHT, 0.0};
    const HitsSeen hits = hits_seen([](size_t) { return 1.f; });
    // Last frame's picture: the ground's points at their own pixels (the older reuse's history), whatever lies over it on the picture too.
    const std::array<Float4, 4> hits_view = {{{2.f / (BOUNCE_WIDTH * TEXEL), 0.f, 0.f, 0.f}, {0.f, 0.f, -2.f / (BOUNCE_HEIGHT * TEXEL), 1.f}, {0.f, 0.f, 0.f, 1.f}, {0.f, 1000.f, 0.f, 1.f}}};
    const std::vector<tw_test::SmokeCard> card_over = {{.middle = {0.f, CARD, MIDDLE_Z}, .side = {3000.f, 0.f, 0.f}, .up = {0.f, 0.f, 3000.f}, .opacity = COVERS, .colour = {}}};
    const tw_test::SmokeScene under_ceiling = smoke_scene(level_corners(0.f, CEILING, 10.f, 3000.f, 3000.f), card_over);  // high_ceiling's corners
    const tw_test::SmokeScene under_sky = smoke_scene(level_corners(0.f, -100.f, 0.f, 1.f, 1.f), card_over);
    const auto prepare = [&](Pass* pass, const Scene& scene, const tw_test::SmokeScene& smoke) {
      bind_paths(pass, scene, smoke, hits);
      set(pass, "Paths", "path_samples", 1u);
      set(pass, "Paths", "path_bounces", 1u);
    };
    const auto middle = [&](ID3D12Resource* source) {
      std::vector<Float4> texels;
      read(source, &texels, PATCH_LEFT, PATCH);
      return texels;
    };
    fill_sun(2.f, 0.5f, 0.5f);
    bool holds = true;

    // The paths alone. The same rays without the smoke say what arrives then: the ceiling through the haze, or the sky.
    for (const bool open : {false, true}) {
      const Scene& scene = open ? far_below : high_ceiling;
      std::vector<Float4> directions;  // the one-ray build's; the general build's are the same frame's
      for (Pass* const pass : {&paths_nrd, &paths_general}) {
        prepare(pass, scene, open ? under_sky : under_ceiling);
        const auto light_of = [&](bool haze, bool smoke) {
          frame = 100;
          set(pass, "Paths", "smoke_store", smoke ? SMOKE_STORE_BOXES : 0u);
          run_frame(scene, {.range = 1000.f, .history = false, .haze = haze, .traced = pass, .nrd = true, .hits_view = hits_view});
          return middle(bounce.Get());
        };
        const std::vector<Float4> bare = light_of(false, false);
        if (pass == &paths_nrd) directions = middle(nrd_direction.Get());
        const std::vector<Float4> shown = light_of(true, true);
        double worst = 0.0;
        double bare_sum = 0.0;
        double known_sum = 0.0;
        double shown_sum = 0.0;
        size_t rays = 0;
        for (size_t index = 0; index < shown.size(); ++index) {
          const tw_haze::Place direction = {directions[index].x, directions[index].y, directions[index].z};
          if (!(direction[1] > 0.01)) continue;  // past the card's and the ceiling's edges
          const tw_haze::Place start = {(static_cast<double>(PATCH_LEFT + (index % PATCH)) + 0.5 - (0.5 * BOUNCE_WIDTH)) * TEXEL, START, (static_cast<double>(index / PATCH) + 0.5) * TEXEL};
          const double way = (CEILING - START) / direction[1];
          const double whole = open ? bare[index].y
                                    : tw_haze::Arriving(tw_haze::MISTY_HIGH, EYE, start, {start[0] + (direction[0] * way), CEILING, start[2] + (direction[2] * way)}, bare[index].y);
          const double known = tw_haze::ArrivingPastCard(tw_haze::MISTY_HIGH, EYE, start, direction, (CARD - START) / direction[1], COVERS, whole);
          worst = std::max(worst, std::abs((shown[index].y / known) - 1.0));
          bare_sum += bare[index].y;
          known_sum += known;
          shown_sum += shown[index].y;
          ++rays;
        }
        const bool close = worst <= 0.01 && rays > shown.size() * 99 / 100 && (open ? bare_sum > 0.5 * static_cast<double>(rays) : std::abs((bare_sum / static_cast<double>(rays)) - 1.0) <= 0.01);
        std::printf("   the paths alone, %s build, before %s: %.4f against %.4f (%.4f without haze and smoke), the worst of %zu rays off by %.3f %%%s\n", (pass == &paths_nrd) ? "one-ray" : "general",
                    open ? "the open sky" : "the ceiling", shown_sum / static_cast<double>(rays), known_sum / static_cast<double>(rays), bare_sum / static_cast<double>(rays), rays, 100.0 * worst,
                    close ? "" : ", NOT within 1 %");
        holds = holds && close;
      }
    }

    // The reservoirs hold the light as its way brought it, haze and smoke in it, and nothing is laid on where it is shown.
    const auto reuse_frame = [&](const Scene& scene, bool smoked, Step step) {
      step.traced = &paths;
      step.ray_traced = true;
      step.hits_view = hits_view;
      set(step.traced, "Paths", "smoke_store", smoked ? SMOKE_STORE_BOXES : 0u);
      run_frame(scene, step);
    };
    // The middle's mean over the last 32 of 64 frames.
    const auto reuse_mean = [&](const Scene& scene, bool smoked, Step step) {
      double light = 0.0;
      for (int index = 0; index < 64; ++index) {
        step.history = index > 0;
        reuse_frame(scene, smoked, step);
        if (index >= 32) light += patch_mean() / 32.0;
      }
      return light;
    };
    const auto judge = [&](const char* cell, double light, double known) {
      const bool close = std::abs((light / known) - 1.0) <= 0.01;
      std::printf("   ReSTIR GI, %s: %.4f against %.4f%s\n", cell, light, known, close ? "" : ", NOT within 1 %");
      holds = holds && close;
    };
    // The middle's mean by the closed form, over a cosine's directions and the middle's places: the ceiling's 1 or part 28's sky, the card `covers` of it.
    const auto known_mean = [&](bool haze, bool open, double covers, double card_light = 0.0) {
      constexpr int PLACES = 5;
      constexpr int STEPS = 1000;
      double sum = 0.0;
      for (int index = 0; index < PLACES * PLACES * STEPS; ++index) {
        const int place = index / STEPS;
        const tw_haze::Place start = {(((place % PLACES) + 0.5) / PLACES - 0.5) * PATCH * TEXEL, START, MIDDLE_Z + ((((place / PLACES) + 0.5) / PLACES - 0.5) * PATCH * TEXEL)};
        const double up = std::sqrt(((index % STEPS) + 0.5) / STEPS);
        const tw_haze::Place direction = {std::sqrt(1.0 - (up * up)), up, 0.0};
        const double way = (CEILING - START) / up;
        double whole = open ? 1.6 * ((2.0 * up * up) + (0.5 * (1.0 - (up * up)))) : 1.0;
        if (haze && !open) whole = tw_haze::Arriving(tw_haze::MISTY_HIGH, EYE, start, {start[0] + (direction[0] * way), CEILING, start[2]}, whole);
        sum += haze ? tw_haze::ArrivingPastCard(tw_haze::MISTY_HIGH, EYE, start, direction, (CARD - START) / up, covers, whole, card_light) : ((1.0 - covers) * whole) + (covers * card_light);
      }
      return sum / (PLACES * PLACES * STEPS);
    };
    // The card once more: covering all, of light 2 over half and over all, and past the paths' reach.
    std::vector<tw_test::SmokeCard> solid_over = card_over;
    solid_over[0].opacity = 1.f;
    std::vector<tw_test::SmokeCard> bright_over = card_over;
    bright_over[0].own_light = 2.f;
    bright_over[0].colour = {1.f, 1.f, 1.f};
    std::vector<tw_test::SmokeCard> bright_solid_over = bright_over;
    bright_solid_over[0].opacity = 1.f;
    std::vector<tw_test::SmokeCard> past_reach = card_over;
    past_reach[0].middle[1] = 100.f;
    const std::vector<std::array<float, 3>> ceiling_corners = level_corners(0.f, CEILING, 10.f, 3000.f, 3000.f);
    const tw_test::SmokeScene solid_ceiling = smoke_scene(ceiling_corners, solid_over);
    const tw_test::SmokeScene bright_ceiling = smoke_scene(ceiling_corners, bright_over);
    const tw_test::SmokeScene bright_solid_ceiling = smoke_scene(ceiling_corners, bright_solid_over);
    const tw_test::SmokeScene far_smoke = smoke_scene(level_corners(0.f, -100.f, 0.f, 1.f, 1.f), past_reach);
    prepare(&paths, high_ceiling, under_ceiling);
    judge("before the ceiling", reuse_mean(high_ceiling, true, {.range = 1000.f, .haze = true}), known_mean(true, false, COVERS));
    judge("before the ceiling without haze", reuse_mean(high_ceiling, true, {.range = 1000.f}), known_mean(false, false, COVERS));
    // The smoke gone after 20 frames. The kept light has it, so the picture forgets it as the reservoirs do: the frames up to the 64th are a report.
    for (int index = 0; index < 20; ++index) reuse_frame(high_ceiling, true, {.range = 1000.f, .history = index > 0, .haze = true});
    std::printf("   ReSTIR GI, the smoke gone:");
    double after = 0.0;
    for (int index = 1; index <= 96; ++index) {
      reuse_frame(high_ceiling, false, {.range = 1000.f, .haze = true});
      const double light = patch_mean();
      if (index <= 64 && std::has_single_bit(static_cast<uint32_t>(index))) std::printf(" frame %d %.4f", index, light);
      if (index > 64) after += light / 32.0;
    }
    std::printf("\n");
    const double without_smoke = known_mean(true, false, 0.0);
    judge("64 frames after the smoke", after, without_smoke);
    // A cut takes the smoke away, every fourth frame: the host then asks for no history (rt_d3d12.hpp PATH_REUSE_HISTORY), and none of the old smoke shows.
    const auto light_at_cuts = [&](bool told) {
      double light = 0.0;
      for (int index = 0; index < 32; ++index) {
        const bool cut = index % 4 == 3;
        reuse_frame(high_ceiling, !cut, {.range = 1000.f, .history = index > 0 && !(cut && told), .haze = true});
        if (cut) light += patch_mean() / 8.0;
      }
      return light;
    };
    judge("the frame of a cut that takes the smoke away", light_at_cuts(true), without_smoke);
    const double untold = light_at_cuts(false);
    const bool seen = std::abs((untold / without_smoke) - 1.0) > 0.01;
    std::printf("   ReSTIR GI, planted, the cut not told: %.4f against %.4f%s\n", untold, without_smoke, seen ? "" : ", NOT seen");
    holds = holds && seen;
    prepare(&paths, high_ceiling, solid_ceiling);
    judge("a card that covers all", reuse_mean(high_ceiling, true, {.range = 1000.f, .haze = true}), known_mean(true, false, 1.0));
    prepare(&paths, high_ceiling, bright_ceiling);
    judge("a card of light 2", reuse_mean(high_ceiling, true, {.range = 1000.f, .haze = true}), known_mean(true, false, COVERS, 2.0));
    prepare(&paths, high_ceiling, bright_solid_ceiling);
    judge("a card of light 2 that covers all", reuse_mean(high_ceiling, true, {.range = 1000.f, .haze = true}), known_mean(true, false, 1.0, 2.0));
    prepare(&paths, far_below, far_smoke);
    judge("a card past the paths' reach, before the open sky", reuse_mean(far_below, true, {.range = 20.f}), known_mean(false, true, COVERS));
    fill(sun.Get(), sun_texels.data(), sizeof(Float4));
    bound_scene = nullptr;
    return holds;
  };

  const auto part_one_set = [&]() {
    // What no pass writes.
    const std::vector<Float4> untouched_samples(TEXELS, {123.f, 456.f, 789.f, 7.f});
    const std::vector<std::array<uint32_t, 4>> untouched_data(TEXELS, {1u, 2u, 3u, 4u});
    const auto mark = [&]() {
      for (size_t index = 0; index < 2; ++index) {
        fill(samples[index].Get(), untouched_samples.data(), sizeof(Float4));
        fill(data[index].Get(), untouched_data.data(), sizeof(untouched_data[0]));
      }
    };
    struct Set {
      std::vector<Float4> samples;
      std::vector<std::array<uint32_t, 4>> data;
    };
    const auto read_set = [&](size_t index) {
      Set held;
      read(samples[index].Get(), &held.samples);
      read(data[index].Get(), &held.data);
      return held;
    };
    const auto written = [&](const Set& held) {
      size_t texels = 0;
      for (size_t index = 0; index < TEXELS; ++index) {
        texels += (std::memcmp(&held.samples[index], &untouched_samples[index], sizeof(Float4)) != 0 || held.data[index] != untouched_data[index]) ? 1 : 0;
      }
      return texels;
    };
    bool holds = true;

    // The real paths: their sample in set 0 at both parities of the frame, and none at a texel that shows the sky now and showed a surface then.
    bind_pass(&paths, far_below.tlas.Get());
    run_frame(far_below, {.sample = Sample::None, .history = false});  // the positions
    set(&paths, "Settings", "width", WIDTH);
    set(&paths, "Settings", "height", HEIGHT);
    set(&paths, "Paths", "bounce_width", BOUNCE_WIDTH);
    set(&paths, "Paths", "bounce_height", BOUNCE_HEIGHT);
    set(&paths, "Paths", "bounce_scale", SCALE);
    set(&paths, "Paths", "path_samples", 1u);
    set(&paths, "Paths", "path_bounces", 1u);
    set(&paths, "Paths", "bounce_range", 10.f);
    set(&paths, "Paths", "sky_range", 10.f);
    const auto trace = [&](uint32_t parity) {
      set(&paths, "Settings", "frame", ++frame);
      set(&paths, "Paths", "path_flags", PATH_TRACING | PATH_GUIDES | PATH_REUSE | PATH_AMBIENT | PATH_KEEP_CUBE | (parity != 0 ? PATH_REUSE_PARITY : 0u));
      dispatch(&paths);
    };
    std::vector<Float4> ground;
    read(positions.Get(), &ground);
    std::vector<Float4> half_sky = ground;
    for (size_t index = 0; index < half_sky.size(); ++index) {
      if (index % WIDTH < WIDTH / 2) half_sky[index].w = 0.f;
    }
    for (const uint32_t parity : {0u, 1u}) {
      mark();
      trace(parity);
      const size_t own = written(read_set(0));
      const size_t other = written(read_set(1));
      // A frame of surfaces of either parity, then this one's with the sky in its left half.
      size_t left_behind = 0;
      for (const uint32_t before : {0u, 1u}) {
        mark();
        trace(before);
        fill(positions.Get(), half_sky.data(), sizeof(Float4));
        trace(parity);
        const Set now = read_set(0);
        for (size_t index = 0; index < TEXELS; ++index) left_behind += (index % BOUNCE_WIDTH < BOUNCE_WIDTH / 2 && now.samples[index].w != 0.f) ? 1 : 0;
        fill(positions.Get(), ground.data(), sizeof(Float4));
      }
      const bool right = own == TEXELS && other == 0 && left_behind == 0;
      std::printf("   the paths, parity %u: %zu of %zu samples in set 0, %zu in set 1 (0); a sample left where the sky shows now: %zu (0)%s\n", parity, own, TEXELS, other, left_behind,
                  right ? "" : ", WRONG");
      holds = holds && right;
    }

    // The reflections' copy: in set 1, and only where the request asks for it; the bounce is the same with it and without it, bit for bit. The
    // neighbours' table here is twice as long, its upper half other neighbours: who takes the bit for a part of the table's mask reads them.
    std::vector<float> long_table = offset_table;
    long_table.insert(long_table.end(), offset_table.rbegin(), offset_table.rend());
    std::ranges::transform(long_table.begin() + static_cast<ptrdiff_t>(offset_table.size()), long_table.end(), long_table.begin() + static_cast<ptrdiff_t>(offset_table.size()), [](float value) { return -0.5f * value; });
    const ComPtr<ID3D12Resource> long_offsets = buffer(long_table.size() * 4, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    const ComPtr<ID3D12Resource> table = upload(long_table.data(), long_table.size() * 4);
    list->CopyBufferRegion(long_offsets.Get(), 0, table.Get(), 0, long_table.size() * 4);
    execute();
    bound["gi_offsets"] = {long_offsets.Get()};
    bound_scene = nullptr;
    for (const uint32_t parity : {0u, 1u}) {
      std::array<Set, 2> own;
      std::array<Set, 2> copy;
      std::array<std::vector<uint32_t>, 2> light;
      for (const bool asked : {false, true}) {
        frame = 100 + parity;
        for (int index = 0; index < 4; ++index) {
          if (index == 3) mark();
          run_frame(near_ceiling, {.sample = Sample::Ceiling, .ray_traced = true, .history = index > 0, .more_roles = asked ? GI_COPY : 0u});
        }
        own[asked ? 1 : 0] = read_set(0);
        copy[asked ? 1 : 0] = read_set(1);
        read(bounce.Get(), &light[asked ? 1 : 0]);
      }
      std::vector<Float4> starts;
      read(origins[parity].Get(), &starts);
      // The path's own sample by its form: W one over its cosine density. A merged one's is not.
      size_t foreign = 0;
      for (const Set& held : own) {
        for (size_t index = 0; index < TEXELS; ++index) {
          const double x = double{held.samples[index].x} - starts[index].x;
          const double y = double{held.samples[index].y} - starts[index].y;
          const double z = double{held.samples[index].z} - starts[index].z;
          foreign += (std::abs(held.samples[index].w * y / std::sqrt(x * x + y * y + z * z) / PI - 1.0) < 1e-2) ? 0 : 1;
        }
      }
      size_t other_light = 0;
      for (size_t index = 0; index < light[0].size(); ++index) other_light += (light[0][index] != light[1][index]) ? 1 : 0;
      const size_t unasked = written(copy[0]);
      const size_t asked = written(copy[1]);
      const bool right = foreign <= TEXELS / 1000 && unasked == 0 && asked == TEXELS && other_light == 0;
      std::printf("   the copy, parity %u: written at %zu texels where nobody asks (0), at %zu where the reflections do (%zu); set 0 holds another sample than the path's at %zu of %zu;"
                  " words of the bounce that differ by it: %zu (0)%s\n", parity, unasked, asked, TEXELS, foreign, 2 * TEXELS, other_light, right ? "" : ", WRONG");
      holds = holds && right;
    }
    bound["gi_offsets"] = {offsets.Get()};
    bound_scene = nullptr;
    return holds;
  };

  const auto parts = std::to_array<std::pair<const char*, std::function<bool()>>>({{"0 the host's settings", part_settings},
                                                                               {"1 the paths' sample", part_paths},
                                                                               {"2 the furnace", part_furnace},
                                                                               {"3 the history's place", part_motion},
                                                                               {"4 the target", part_target},
                                                                               {"5 the boiling filter", part_boil},
                                                                               {"6 the neighbours", part_neighbours},
                                                                               {"7 the visibility", part_card},
                                                                               {"8 a broken sample", part_broken},
                                                                               {"9 uneven light", part_uneven},
                                                                               {"10 two faces", part_faces},
                                                                               {"11 a merge's weight", part_weight},
                                                                               {"12 the materials", part_materials},
                                                                               {"13 the age", part_age},
                                                                               {"15 a body that comes nearer", part_body},
                                                                               {"16 beside a plate, the camera moving", part_plate_drift},
                                                                               {"17 where the light comes from", part_directions},
                                                                               {"18 the shown light's filter", part_shown},
                                                                               {"19 the tests' arm", part_fresh},
                                                                               {"20 NRD's hit distances", part_nrd_distances},
                                                                               {"21 beside a plate, places from the eye", part_plate_eye},
                                                                               {"22 a body that comes nearer, places from the eye", part_body_eye},
                                                                               {"23 the boiling filter on narrow waves", part_boil_narrow},
                                                                               {"24 light from far away", part_far_light},
                                                                               {"25 one ray beside a wall", part_one_ray},
                                                                               {"26 the campaign map", part_map},
                                                                               {"27 the furnace through the game's haze", part_haze},
                                                                               {"28 smoke on the first rays", part_smoke},
                                                                               {"29 under a plate that fades", part_fading},
                                                                               {"30 beside a plate that fades", part_fading_edge},
                                                                               {"31 a plate that comes and goes", part_fading_moves},
                                                                               {"32 the paths' own number", part_fading_paths},
                                                                               {"33 the kept samples' numbers", part_fading_kept},
                                                                               {"34 the haze and the smoke together", part_haze_and_smoke},
                                                                               {"35 the drawn triangle of an overhang", part_overhang},
                                                                               {"36 a sheet seen from behind", part_sheet},
                                                                               {"37 one set of samples", part_one_set}});
  // One a part of the design (brief R-2377 2a-2f).
  const auto mutants = std::to_array<Mutant>({
      {"2a W pi for every ray", "rt_path.hlsli", "3.14159265f / cosine : 0.f;", "3.14159265f : 0.f;", 1},
      {"2a the sky at 500 m", "rt_path.hlsli", "GI_SKY_DISTANCE = 50000.f;", "GI_SKY_DISTANCE = 500.f;", 1},
      {"2a the sky stored by its texel's calibration", "rt_path.hlsli", "PathRadiance(start, direction, first_range, begin, 1.f, id, path, true,",
       "PathRadiance(start, direction, first_range, begin, sky_calibration, id, path, true,", 1},
      {"the smoke's own light scaled with the sky", "rt_path.hlsli", "ray_light = open_way ? ray_light * smoke + smoke_light / max(sky_calibration, 1.f / 3.f) : shown_light;",
       "ray_light = open_way ? ray_light * smoke + smoke_light : shown_light;", 28},
      // RTXDI FullSample's own rule (ShadeSecondarySurfaces.hlsl:71, :147): such a ray is not counted, and what is left is too
      // bright. Planted here: its light is 0 and it still counts, so too dark.
      {"no sample where the own way is wholly covered", "rt_path.hlsli", "ray_light = open_way ? ray_light * smoke + smoke_light / max(sky_calibration, 1.f / 3.f) : shown_light;",
       "ray_light = (smoke > 0.f) ? (open_way ? ray_light * smoke + smoke_light / max(sky_calibration, 1.f / 3.f) : shown_light) : 0.f;", 28},
      {"the smoke behind the grass that kept the sky out", "rt_path.hlsli", "way = grass_query.CommittedRayT();", "{}", 28},
      {"flames in the Light Bounce", "rt_smoke_rays.hlsli", "inout float3 smoke_light, float flames = 0.f) {", "inout float3 smoke_light, float flames = 1.f) {", 28},
      {"haze and smoke: a card's light without its haze", "rt_smoke_lit.hlsli", "return ThroughFogOver(light, density, origin, place);", "return light;", 34},
      {"haze and smoke: the haze's own light left out", "rt_path.hlsli", "return light_there * fog.left + fog.light;", "return light_there * fog.left;", 34},
      {"haze and smoke: the haze's dimming left out", "rt_path.hlsli", "return light_there * fog.left + fog.light;", "return light_there + fog.light;", 34},
      {"haze and smoke: the haze as if nobody saw the surface", "rt_path.hlsli", "const FogOnWay fog = FogBetween(start, hit, true);", "const FogOnWay fog = FogBetween(start, hit, false);", 34},
      {"haze and smoke: the whole way's haze over the hit and the smoke together", "rt_path.hlsli",
       "const float3 shown_light = (open_way ? sample_light : ThroughFog(sample_light, smoke_start, smoke_start + direction * first_distance)) * smoke + smoke_light;",
       "const float3 shown_light = open_way ? sample_light * smoke + smoke_light : ThroughFog(sample_light * smoke + smoke_light, smoke_start, smoke_start + direction * first_distance);", 34},
      {"haze and smoke: the smoke's own light left out", "rt_path.hlsli",
       "const float3 shown_light = (open_way ? sample_light : ThroughFog(sample_light, smoke_start, smoke_start + direction * first_distance)) * smoke + smoke_light;",
       "const float3 shown_light = (open_way ? sample_light : ThroughFog(sample_light, smoke_start, smoke_start + direction * first_distance)) * smoke;", 34},
      {"haze and smoke: the light twice", "rt_path.hlsli", "    arriving += shown_light * first_weight;", "    arriving += 2.f * shown_light * first_weight;", 34},
      {"haze and smoke: the smoke's share asked twice in the kept sample", "rt_path.hlsli", "ray_light = open_way ? ray_light * smoke + smoke_light / max(sky_calibration, 1.f / 3.f) : shown_light;",
       "ray_light = open_way ? ray_light * smoke + smoke_light / max(sky_calibration, 1.f / 3.f) : shown_light * smoke;", 34},
      {"haze and smoke: the haze laid on again in the last pass", "rt_gi_final.hlsl", "return GiLightShown(surface, reservoir.radiance, direction, sample_distance) * (",
       "const float3 kept = GiLightShown(surface, reservoir.radiance, direction, sample_distance);\n"
       "  return (GiSampleIsSky(sample_distance) ? kept : ThroughFog(kept, surface.position, surface.position + direction * sample_distance)) * (", 34},
      {"NRD: the paths' rays ended at the Light Bounce Range", "rt_path.hlsli", "nrd_reach = ((path_flags & PATH_NRD) != 0u) ? NRD_RAY_REACH : 0.f;",
       "nrd_reach = ((path_flags & PATH_NRD) != 0u) ? bounce_range : 0.f;", 20},
      {"the light past 1,000 m left out", "rt_path.hlsli", "(vertex != 0u || MET_WATER(met_water) || query.CommittedRayT() <= range);", "(vertex != 0u || MET_WATER(met_water) || query.CommittedRayT() <= min(range, 1000.f));", 24},
      {"NRD: the Rays step's ended at it", "rt_bounce.cs_6_5.hlsl", "? NRD_RAY_REACH : ambient_range;", "? ambient_range : ambient_range;", 20},
      {"NRD: the mean of the lengths compressed once", "rt_bounce.cs_6_5.hlsl", "hit_sum += ReblurCompressed((query.CommittedStatus() != COMMITTED_NOTHING) ? query.CommittedRayT() : 1e30f, hit_scale);",
       "hit_sum += (query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) ? query.CommittedRayT() : 1e5f; if (index + 1u == rays) hit_sum = rays * ReblurCompressed(hit_sum / rays, hit_scale);", 20},
      {"NRD: 3 world units for 3 m", "rt_bounce.cs_6_5.hlsl", "const float hit_scale = ReblurRequestHitNormalization(position.xyz, view_projection[3]);",
       "const float hit_scale = 3.f + abs(dot(float4(position.xyz, 1.f), view_projection[3])) * 0.1f;", 20},
      {"AMD: the lengths compressed", "rt_bounce.cs_6_5.hlsl", "hit_sum += (query.CommittedStatus() != COMMITTED_NOTHING) ? query.CommittedRayT() : ambient_range;",
       "hit_sum += ReblurCompressed((query.CommittedStatus() == COMMITTED_TRIANGLE_HIT) ? query.CommittedRayT() : 1e30f, 4.f);", 20},
      {"2b the motion turned round", "rt_gi_bridge.hlsli", "return float3(moved / (float)bounce_scale,", "return float3(-moved / (float)bounce_scale,", 3},
      {"2b the motion's y turned round", "rt_gi_bridge.hlsli", "return float3(moved / (float)bounce_scale,", "return float3(moved * float2(1.f, -1.f) / (float)bounce_scale,", 3},
      {"2b the motion in render pixels", "rt_gi_bridge.hlsli", "return float3(moved / (float)bounce_scale,", "return float3(moved,", 3},
      {"2b the depth's change turned round", "rt_gi_bridge.hlsli", "depth_before - surface.depth);", "surface.depth - depth_before);", 3},
      {"2b the objects' motion left out", "rt_gi_bridge.hlsli", "const float2 moved = ((gi_roles & GI_OBJECT_MOTION) != 0u)", "const float2 moved = false", 3},
      {"2b the body's own change of depth left out", "rt_gi_bridge.hlsli", "((gi_roles & GI_OBJECT_DEPTH) != 0u) ? (surface.depth + shared_motion.z) : ", "", 3},
      {"2b last frame's surfaces read as this one's", "rt_gi_bridge.hlsli", "previous ? 1u - REUSE_SET : REUSE_SET;", "REUSE_SET;", 11},
      {"2b the age never varies", "rt_gi_temporal.hlsl", "parameters.maxReservoirAge *= (0.5f + RTXDI_GetNextRandom(rng) * 0.5f);", "", 13},
      {"2b an age limit five times as long", "rt_gi_temporal.hlsl", "parameters.maxReservoirAge *= (0.5f + RTXDI_GetNextRandom(rng) * 0.5f);",
       "parameters.maxReservoirAge *= 5.f * (0.5f + RTXDI_GetNextRandom(rng) * 0.5f);", 13},
      {"2b the Jacobian left out", "rt_gi_bridge.hlsli", "jacobian = clamp(jacobian, 1.f / 3.f, 3.f);", "jacobian = 1.f;", 11},
      {"2b the Jacobian not held", "rt_gi_bridge.hlsli", "jacobian = clamp(jacobian, 1.f / 3.f, 3.f);", "", 11},
      {"2b no sample dropped by its Jacobian", "rt_gi_bridge.hlsli", "if (jacobian > 10.f || jacobian < 0.1f) return false;", "", 11},
      {"2b albedo not compared", "rt_gi_bridge.hlsli", "&& abs(Luminance(a.albedo) - Luminance(b.albedo)) <= 0.25f;", ";", 12},
      {"2b roughness not compared", "rt_gi_bridge.hlsli", "return RTXDI_CompareRelativeDifference(a.roughness, b.roughness, 0.5f)", "return true", 12},
      {"2b specular albedo not compared", "rt_gi_bridge.hlsli", "&& abs(a.specular - b.specular) <= 0.25f", "", 12},
      {"2b no bias correction (1 / M)", "rt_gi_bridge.hlsli", "#else\n#define RTXDI_GI_ALLOWED_BIAS_CORRECTION RTXDI_BIAS_CORRECTION_BASIC", "#else\n#define RTXDI_GI_ALLOWED_BIAS_CORRECTION RTXDI_BIAS_CORRECTION_OFF", 10},
      {"2b the ray-traced correction without its rays", "rt_gi_bridge.hlsli", "#define RTXDI_GI_ALLOWED_BIAS_CORRECTION RTXDI_BIAS_CORRECTION_RAY_TRACED", "#define RTXDI_GI_ALLOWED_BIAS_CORRECTION RTXDI_BIAS_CORRECTION_BASIC", 21},
      {"2b the history's visibility asked from this frame's surface, places from the eye", "rt_gi_bridge.hlsli", "GiSampleVisible(previous_surface, sample_position, sample_normal, REUSE_RAY_OFFSET)",
       "GiSampleVisible(surface, sample_position, sample_normal, REUSE_RAY_OFFSET)", 21},
      {"2b a moving body's history asked from its last place", "rt_gi_bridge.hlsli",
       "if (gi_history_moved) return GiSampleVisible(surface, sample_position, sample_normal, REUSE_RAY_OFFSET);", "", 22},
      {"2b a body's way along the view not seen", "rt_gi_bridge.hlsli", "gi_today.moved || SurfaceGone(surface.place, surface.position, surface.face)", "gi_today.moved", 22},
      {"2b a body's way seen with places from the eye alone", "rt_gi_bridge.hlsli", "gi_today.moved || SurfaceGone(surface.place, surface.position, surface.face)",
       "gi_today.moved || (PlacesFromEye() && SurfaceGone(surface.place, surface.position, surface.face))", 15},
      {"2b a body gone only past half of the old start", "rt_camera.hlsli", "min(abs(dot(start - place.xyz, normal)), SurfaceOffset(place.w));", "SurfaceOffset(place.w);", 22},
      {"2b the camera's motion taken for the ground's own", "rt_surface_moved.hlsli", "any(abs(shared_motion.xy - camera_motion) >", "any(abs(shared_motion.xy) >", 16},
      {"2c RTXDI's 0.2, not RTXPT's 0.35", "rt_gi_temporal.hlsl", "(gi_boil_strength > 0.f) ? gi_boil_strength : GI_BOIL_REFLECTIONS",
       "gi_boil_strength * 0.5714f", 5},
      {"2c the reflections' copy not filtered", "rt_gi_temporal.hlsl", "  RTXDI_GIBoilingFilter(local.xy,", "  if (gi_boil_strength > 0.f) RTXDI_GIBoilingFilter(local.xy,", 5},
      {"2c narrow waves skip the filter", "rt_gi_temporal.hlsl", "  RTXDI_GIBoilingFilter(local.xy,", "  if (WaveGetLaneCount() > 128u) RTXDI_GIBoilingFilter(local.xy,", 23},
      {"2c the narrow filter's mean without the texel's own weight", "rt_pt_boiling.hlsli", "sum += pt_boil_weights[slot];",
       "sum += (slot == local_index.x + local_index.y * RTXDI_BOILING_FILTER_GROUP_SIZE) ? 0.f : pt_boil_weights[slot];", 23},
      {"2c the narrow filter's threshold without its 9", "rt_pt_boiling.hlsli", "1.f) - 9.f);", "1.f));", 23},
      {"2c the bounce's own reservoirs filtered too", "rt_gi_temporal.hlsl", "if (gi_boil_strength > 0.f) reservoir = filtered;", "reservoir = filtered;", 5},
      {"2d the radius in render pixels", "rt_gi_spatial.hlsl", "    RTXDI_RandomSamplerState rng",
       "    RTXDI_GISpatialResamplingParameters gi_spatial = ::gi_spatial;\n    gi_spatial.samplingRadius *= (float)bounce_scale;\n    RTXDI_RandomSamplerState rng", 6},
      {"2e the target without the cosine", "rt_gi_bridge.hlsli", "Luminance(GiLobe(surface, to_sample / sample_distance) * GiLightShown(", "Luminance(surface.albedo * GiLightShown(", 4},
      {"2e the target without the albedo", "rt_gi_bridge.hlsli", "Luminance(GiLobe(surface, to_sample / sample_distance) * GiLightShown(",
       "Luminance(saturate(dot(surface.normal, to_sample / sample_distance)) * GiLightShown(", 4},
      {"2e the light faded from near", "rt_gi_bridge.hlsli", "return (sample_distance > FirstRange()) ? 0.f : light;", "return (sample_distance > FirstRange()) ? 0.f : light * saturate(sample_distance / 0.3f);", 2},
      {"2e no reach", "rt_gi_bridge.hlsli", "return (sample_distance > FirstRange()) ? 0.f : light;", "return light;", 7},
      {"2e the sky without the receiver's calibration", "rt_gi_bridge.hlsli", "return light * SkyCalibration(surface.normal);", "return light;", 10},
      {"2g the haze laid on again in the last pass", "rt_gi_final.hlsl", "return GiLightShown(surface, reservoir.radiance, direction, sample_distance) * (",
       "const float3 kept = GiLightShown(surface, reservoir.radiance, direction, sample_distance);\n"
       "  return (GiSampleIsSky(sample_distance) ? kept : ThroughFog(kept, surface.position, surface.position + direction * sample_distance)) * (", 27},
      {"2g the haze laid on again in the reflections' copy", "rt_gi_temporal.hlsl", "GiLightAt(surface, filtered.radiance, sample_distance)",
       "ThroughFog(GiLightAt(surface, filtered.radiance, sample_distance), surface.position, EyePlace(filtered.position))", 27},
      {"2e no albedo floor", "rt_gi_bridge.hlsli", "GI_ALBEDO_MIN = 0.01f;", "GI_ALBEDO_MIN = 0.f;", 4},
      {"2e every surface level", "rt_gi_bridge.hlsli", "surface.normal = OctahedralDecode(packed.x);", "surface.normal = float3(0.f, 1.f, 0.f);", 17},
      {"2f the sky through surfaces", "rt_gi_bridge.hlsli", "!SURFACE_OCCLUDED_FROM(start, direction, begin, FirstRange()) && ", "", 7},
      {"2f the sky through grass", "rt_gi_bridge.hlsli", " && FirstSkyOpen(start, direction, FirstRange(), begin)", "", 7},
      {"2f RTXPT's end of the visibility ray", "rt_gi_bridge.hlsli", "GI_VISIBILITY_END = 0.02f;", "GI_VISIBILITY_END = 1e-4f;", 2},
      {"2f the visibility ray's end in units", "rt_gi_bridge.hlsli", "GI_VISIBILITY_END * UnitsPerMetre()", "GI_VISIBILITY_END", 26},
      {"2f the visibility ray ends 1 % before its sample", "rt_gi_bridge.hlsli", "max(begin, reach - GI_VISIBILITY_END * UnitsPerMetre())", "reach * 0.99f", 26},
      {"2f a hundredth of the end on the map", "rt_gi_bridge.hlsli", "GI_VISIBILITY_END * UnitsPerMetre()", "GI_VISIBILITY_END * 0.01f * UnitsPerMetre()", 26},
      // RTXPT's GIFinalShading.hlsl:100-103: the initial sample's share by the final sample's rough lobe.
      {"2f RTXPT's final MIS", "rt_gi_final.hlsl", "initial_distance) * GiInitialShare(surface, initial_direction);",
       "initial_distance) * pow(Luminance(GiLobe(surface, initial_direction)) / max(Luminance(GiLobe(surface, initial_direction) + GiLobe(surface, direction)), 1e-9f), 3.f);", 2},
      // The own sample mixed in first, the mixing below then without a share.
      {"the shown light filtered after the mixing", "rt_gi_final.hlsl", "  if ((gi_roles & GI_FILTER_SHOWN) != 0u) {",
       "  if (RTXDI_IsValidGIReservoir(reservoir)) {\n    const RTXDI_GIReservoir own = GiInitialReservoir(id.xy);\n    const float3 to_own = own.position - surface.position;\n"
       "    arriving = arriving * (1.f - GiInitialShare(surface, direction)) + GiArriving(surface, own, normalize(to_own), length(to_own)) * GiInitialShare(surface, normalize(to_own));\n  }\n"
       "#define GiInitialShare(surface, direction) 0.f\n  if ((gi_roles & GI_FILTER_SHOWN) != 0u) {", 18},
      {"the filter empties the reservoir", "rt_gi_final.hlsl", "arriving *= mean / shown;",
       "arriving *= mean / shown;\n      RTXDI_StoreGIReservoir(RTXDI_EmptyGIReservoir(), GiReservoirParameters(), id.xy, GI_ARRAY(GI_FINAL_INPUT));", 18},
      {"the filter's mean over 64", "rt_gi_final.hlsl", "sum / (float)count", "sum / 64.f", 18},
      {"the filter's mean over the lit texels", "rt_gi_final.hlsl", "GroupMean(group_index, shown, reservoir.weightSum > 0.f)", "GroupMean(group_index, shown, shown > 0.f)", 18},
      {"the filter without the history's test", "rt_gi_final.hlsl", "reservoir.M >= gi_temporal.maxHistoryLength && ", "", 18},
      {"the filter's limits swapped", "rt_gi_final.hlsl", "saturate(dot(surface.normal, normalize(Camera() - surface.position))));",
       "1.f - saturate(dot(surface.normal, normalize(Camera() - surface.position))));", 18},
      {"the filter cuts to 0", "rt_gi_final.hlsl", "arriving *= mean / shown;", "arriving = 0.f;", 18},
      {"Ray Reconstruction's limit always", "rt_gi_final.hlsl", "GI_FILTER_LOW = 10.f;", "GI_FILTER_LOW = 15.f;", 18},
      {"the filter without the surface's colour", "rt_gi_final.hlsl", "Luminance(arriving * surface.albedo)", "Luminance(arriving)", 18},
      {"blocked samples in the filter's mean with their light", "rt_gi_final.hlsl", "const float shown = Luminance(arriving * surface.albedo);",
       "const float shown = RTXDI_IsValidGIReservoir(reservoir) ? Luminance(GiArriving(surface, reservoir, direction, sample_distance) * surface.albedo) : 0.f;", 18},
      {"the groups over the lower edge filtered", "rt_gi_final.hlsl", "all(GiPixel(id.xy | 7u) < uint2(bounce_width, bounce_height)) && ", "(id.x | 7u) < bounce_width && ", 18},
      {"the groups over the edge filtered", "rt_gi_final.hlsl", "all(GiPixel(id.xy | 7u) < uint2(bounce_width, bounce_height)) && ", "", 18},
      {"N2b the first ray started along the pixel's normal", "rt_path.hlsli", "const float3 start = RayStart(ray_origin, face, direction);", "const float3 start = origin + normal * 0.01f;", 35},
      {"N2b no face rule in the paths", "rt_scene.hlsli", "bool UnderFace(DrawnFace face, float3 direction) { return !face.plant && UnderTriangle(face, direction); }",
       "bool UnderFace(DrawnFace face, float3 direction) { return false; }", 35},
      {"N2b NRD's distance of a ray under the triangle left alone", "rt_path.hlsli", "nrd_first_hit = 0.f;", "", 35},
      {"N2b the kept point of a ray under the triangle left alone", "rt_path.hlsli", "first_position = origin + direction * GI_SKY_DISTANCE;", "", 35},
      {"N2b the kept point of a ray under the triangle a metre off", "rt_path.hlsli", "first_position = origin + direction * GI_SKY_DISTANCE;", "first_position = origin + direction;", 35},
      {"N2b a sheet seen from behind not turned", "rt_path.hlsli", "if (!face.plant) normal = LobeNormal(normal, face.normal, normalize(Camera() - position.xyz));", "", 36},
      {"a matte solid's normal turned but not bent", "rt_path.hlsli", "normal = LobeNormal(normal, face.normal, normalize(Camera() - position.xyz));", "normal = NrdNormal(normal, face.normal, Camera() - position.xyz);", 35},
      {"the solids' normals never written for the denoiser (WIRING)", "rt_d3d12.hpp", "const bool solids_bent = path_traced && solid_normal_pipeline_ && geo_normals_ && (denoised_light", "const bool solids_bent = false && (denoised_light", 35},
      {"the solids' normals written by the reflections' pass (WIRING)", "rt_d3d12.hpp", "(solids_bent ? solid_normal_pipeline_ : reflect_normal_pipeline_)", "reflect_normal_pipeline_", 35},
      {"SH: the texel's own first ray beside the chosen sample's light", "rt_gi_final.hlsl", "coming = (direction * chosen_light + initial_direction * initial_light) / (chosen_light + initial_light);",
       "coming = initial_direction;", 17},
      {"SH: the surface's normal for the chosen sample's direction", "rt_gi_final.hlsl", "coming = (direction * chosen_light + initial_direction * initial_light) / (chosen_light + initial_light);",
       "coming = surface.normal;", 17},
      {"SH: the surface's normal for the path's direction", "rt_path.hlsli", "nrd_direction[id] = float4(direction_sum / samples, 0.f);", "nrd_direction[id] = float4(0.f, 1.f, 0.f, 0.f);", 17},
      {"one ray: NVIDIA's sky at MIP 0", "rt_path.hlsli", "mip = 5.f;", "mip = 0.f;", 25},
      {"one ray: NVIDIA's sky at MIP 0 for the ray from its hit", "rt_path.hlsli", "if ((lights_in_bounce & LIGHTS_ONE_RAY) != 0u && env_fit[0].form == ENV_FORM_NVIDIA) {",
       "if (vertex == 0u && (lights_in_bounce & LIGHTS_ONE_RAY) != 0u && env_fit[0].form == ENV_FORM_NVIDIA) {", 25},
      {"Path Tracing at 0 Bounces: NVIDIA's sky at the one ray's MIP", "rt_path.hlsli", "if ((lights_in_bounce & LIGHTS_ONE_RAY) != 0u && env_fit[0].form == ENV_FORM_NVIDIA) {",
       "if (env_fit[0].form == ENV_FORM_NVIDIA) {", 25},
      // Each in the paths' loop, then in SHaRC's.
      {"one ray: Path Tracing's one surface more", "rt_path.hlsli", "#define PATH_BOUNCES path_bounces", "#define PATH_BOUNCES (path_bounces + 1u)", 25},
      {"one ray: a first ray that meets nothing brings nothing", "rt_path.hlsli",
       "if (EscapedSky(throughput, vertex, origin, direction, range, first_t_min, sky_calibration, leaving_normal, shade.rgb, sky_there)) {",
       "if (EscapedSky(throughput, vertex, origin, direction, range, first_t_min, sky_calibration, leaving_normal, shade.rgb, sky_there) && vertex != 0u) {", 25},
      {"one ray: no ray to the sky from the hit", "rt_path.hlsli", "#define PATH_VERTICES (PATH_BOUNCES + 1u)", "#define PATH_VERTICES PATH_BOUNCES", 25},
      {"one ray: Path Tracing's roulette", "rt_path.hlsli", "roulette_runs = (lights_in_bounce & LIGHTS_ONE_RAY) == 0u;", "roulette_runs = true;", 25},
      {"Path Tracing at 0 Bounces without its roulette", "rt_path.hlsli", "roulette_runs = (lights_in_bounce & LIGHTS_ONE_RAY) == 0u;", "roulette_runs = path_bounces != 0u;", 25},
      {"one ray, SHaRC's loop: Path Tracing's one surface more", "rt_sharc_path.hlsli", "#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SHARC_PATH_HLSLI_",
       "#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_SHARC_PATH_HLSLI_\n#undef PATH_BOUNCES\n#define PATH_BOUNCES (path_bounces + 1u)", 25},
      {"one ray, SHaRC's loop: a first ray that meets nothing brings nothing", "rt_sharc_path.hlsli",
       "if (EscapedSky(throughput, vertex, origin, direction, range, first_t_min, sky_calibration, leaving_normal, KeptShade(), sky)) radiance +=",
       "if (EscapedSky(throughput, vertex, origin, direction, range, first_t_min, sky_calibration, leaving_normal, KeptShade(), sky) && vertex != 0u) radiance +=", 25},
      {"one ray, SHaRC's loop: no ray to the sky from the hit", "rt_sharc_path.hlsli", "vertex <= PATH_BOUNCES + 1u;", "vertex <= PATH_BOUNCES;", 25},
      {"one ray: the host sends one surface at least (WIRING)", "rt_d3d12.hpp", "pt_frame.bounces : std::clamp(shared.rt_path_bounces, 0u, 8u)",
       "pt_frame.bounces : std::clamp(shared.rt_path_bounces, 1u, 8u)", 25},
      {"fading: every ray asks its pixel's number", "rt_scene.hlsli", "  if (fade_number >= 0.f) return fade_number;\n", "", 29},
      {"fading: every ray asks its pixel's number, at the edge", "rt_scene.hlsli", "  if (fade_number >= 0.f) return fade_number;\n", "", 30},
      {"fading: the last ray asks its pixel's number", "rt_gi_final.hlsl", "  fade_number = GiFadeOf(kept_fade);", "", 29},
      {"fading: the number is not stored (WIRING)", "rt_gi_bridge.hlsli", "(reservoir, gi_fade, GiReservoirParameters()", "(reservoir, 0u, GiReservoirParameters()", 29},
      // A plate that stands hides it: the numbers of the first frame's light samples go round for good, and all of them came through.
      {"fading: the input takes the history's number (WIRING)", "rt_gi_temporal.hlsl", "      gi_own_next = RTXDI_IsValidGIReservoir(reservoir);\n", "", 31},
      {"fading: the input takes the history's number, sample by sample (WIRING)", "rt_gi_temporal.hlsl", "      gi_own_next = RTXDI_IsValidGIReservoir(reservoir);\n", "", 33},
      {"fading: the input takes the number loaded before it (WIRING)", "rt_gi_spatial.hlsl", "    gi_own_next = RTXDI_IsValidGIReservoir(reservoir);\n", "", 29},
      {"fading: a taken sample leaves its number behind (WIRING)", "rt_gi_bridge.hlsli", "gi_own_next ? gi_own_fade : gi_loaded_fade;", "gi_own_fade;", 29},
      {"fading: another pixel's number for the own path (WIRING)", "rt_gi_temporal.hlsl", "GiFadeBits(FadeNumber())", "GiFadeBits(Random(uint4(id.yx, frame, DIM_FADE)))", 29},
      {"fading: the paths ask with another pixel's number (WIRING)", "rt_path.cs_6_5.hlsl", "  fade_pixel = id.xy;\n", "  fade_pixel = id.yx;\n", 32},
      {"fading: the history's way back asks its pixel's number (WIRING)", "rt_gi_bridge.hlsli", "  fade_number = GiFadeOf(gi_fade);\n  if (gi_history_moved) return",
       "  if (gi_history_moved) return", 29},
      {"fading: the neighbours' way back asks its pixel's number (WIRING)", "rt_gi_bridge.hlsli", "  fade_number = GiFadeOf(gi_fade);\n  return GiSampleVisible(surface, sample_position, sample_normal, REUSE_RAY_OFFSET);",
       "  return GiSampleVisible(surface, sample_position, sample_normal, REUSE_RAY_OFFSET);", 29},
      {"one set: the copy's bit read as a part of the neighbours' mask", "rt_gi_bridge.hlsli", "(gi_roles >> 16) & 0x1FFFu;", "gi_roles >> 16;", 37},
      {"one set: the copy laid over the paths' samples", "rt_gi_temporal.hlsl", "StoreReservoir(reuse_samples[COPY_SET], reuse_data[COPY_SET],", "StoreReservoir(reuse_samples[SAMPLE_SET], reuse_data[SAMPLE_SET],", 37},
      {"one set: the copy made though nobody asks", "rt_gi_temporal.hlsl", "copied = (gi_roles & GI_COPY) != 0u;", "copied = true;", 37},
      {"one set: a texel that shows the sky empties last frame's set", "rt_path.hlsli", "if (reuse) StoreReservoir(reuse_samples[SAMPLE_SET], reuse_data[SAMPLE_SET],",
       "if (reuse) StoreReservoir(reuse_samples[1u - REUSE_SET], reuse_data[1u - REUSE_SET],", 37},
      {"one set: the paths' samples by turns", "rt_path.hlsli", "    StoreReservoir(reuse_samples[SAMPLE_SET], reuse_data[SAMPLE_SET], id, reservoir, 0.f);\n    return;",
       "    StoreReservoir(reuse_samples[1u - REUSE_SET], reuse_data[1u - REUSE_SET], id, reservoir, 0.f);\n    return;", 37},
  });
  const bool every_part = argc == 5 && std::strcmp(argv[4], "all") == 0;
  const bool bits_alone = argc == 5 && std::strcmp(argv[4], "bits") == 0;
  constexpr int NO_PART = 1000;
  const int only_part = bits_alone ? NO_PART : ((argc == 5 && !every_part) ? std::atoi(argv[4]) : -1);
  // Every shader the parts and the mutants run, made ahead.
  for (const PassSource& source : sources) {
    shaders.push_back({.file = source.file, .defines = source.defines});
    for (const Mutant& mutant : mutants) {
      if ((only_part < 0 || mutant.part == only_part) && changes(mutant, source)) shaders.push_back({.file = source.file, .defines = source.defines, .mutant = &mutant});
    }
  }
  {
    std::atomic<size_t> next = 0;
    std::vector<std::jthread> workers;
    for (unsigned worker = 0; worker < (tw_test::TranslatesAhead() ? 4u : 8u); ++worker) {  // ahead: the build slot has 4 GB
      workers.emplace_back([&] {
        for (size_t index = next++; index < shaders.size(); index = next++) compile(&shaders[index]);
      });
    }
  }
  std::printf("%zu shaders made\n", shaders.size());
  if (tw_test::TranslatesAhead()) {  // the parts ask for no other
    if (std::ranges::any_of(shaders, [](const Shader& shader) { return shader.object == nullptr; })) {
      tw_test::PartStopped("a shader was not made");
    }
    for (const PassSource& source : sources) {
      for (const Shader& shader : shaders) {
        Pass pass;
        if (shader.file == source.file && shader.defines == source.defines && !make_pass(shader.file, shader.defines, shader.mutant, &pass)) tw_test::PartStopped("a program was not made");
      }
    }
    return tw_test::AtTheEnd(0);
  }
  int failures = 0;
  CHECK(make_passes(nullptr));
  if (bits_alone) {
    say_bits();
    return 0;
  }
  for (const auto& [name, part] : parts) {
    if (only_part >= 0 && std::atoi(name) != only_part) continue;
    frame = 0;  // the same random numbers alone and in the whole order
    const bool passed = part();
    std::printf("%s %s\n", passed ? "PASS" : "FAIL", name);
    std::fflush(stdout);
    failures += passed ? 0 : 1;
  }
  for (const Mutant& mutant : mutants) {
    if (only_part >= 0 && mutant.part != only_part) continue;
    CHECK(make_passes(&mutant));
    bound_scene = nullptr;
    planted = &mutant;
    if (every_part) {
      std::string seen;
      for (size_t part = (mutant.part == 1) ? 1 : 2; part < parts.size(); ++part) {
        frame = 0;
        if (!parts[part].second()) seen += std::string(" [") + parts[part].first + "]";
      }
      std::printf("SEEN %s:%s\n", mutant.name, seen.empty() ? " by no part" : seen.c_str());
      std::fflush(stdout);
      continue;
    }
    frame = 0;
    const auto part = std::ranges::find(parts, mutant.part, [](const auto& named) { return std::atoi(named.first); });
    CHECK(part != parts.end());
    const bool passed = part->second();
    std::printf("%s CONTROL %s: part %s %s\n", passed ? "FAIL" : "PASS", mutant.name, part->first, passed ? "still passes" : "fails");
    std::fflush(stdout);
    failures += passed ? 1 : 0;
  }
  std::printf("%s\n", (failures == 0) ? "ALL PASSED" : "SOME FAILED");
  return (failures == 0) ? 0 : 1;
}
