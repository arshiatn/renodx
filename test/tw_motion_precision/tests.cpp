// Motion Vector Precision (R-2396): the add-on's formats (anti_aliasing.hpp MotionFormatsFor and Update), the production
// bridge (dlaa_bridge.hpp) and the real helper (build.ps1's renodx-tw-dlaa64.exe beside this exe, with nvngx_dlss.dll,
// nvngx_dlssd.dll and FSR's DLLs) on the GPU at 3840 x 2160, one arm a process (argv[1]):
//   32        the row's 32-bit under DLSS
//   16        the row's 16-bit under DLSS
//   switch    the row's 32-bit with RENODX_TW_DLSS_INPUTS_16BIT=1 (the upscalers' motion R16G16_FLOAT, depth R16_FLOAT)
//   nohost    a host without the row (Settings{}; Thrones' DLSS: method DLAA, no row)
//   fsr       FSR under the row's 32-bit
//   identity  DLSS's and Ray Reconstruction's output with the whole-texture copy and with the render-rect copy
//   direct    both with the four-channel share itself (RENODX_TW_TEST_MOTION_DIRECT, R-2381 D) and with the copy
//   masks     FSR's masks for what is see-through (R-2671) reach FSR 3.1: its debug view shows them (check 7)
//   puff      a report, no bar: what is left of a moving puff of smoke, with its masks and without
//   directtime  the same forms' GPU time, the copy and NVIDIA's evaluation together (a timing helper, in a quiet window)
// Checks:
// 1. The formats: MotionFormatsFor and Update's in-draw format for each kind of host and method (nohost, fsr); the set's
//    textures in them; the add-on's line (ReShade.log) read by the game batch's regex, once per change.
// 2. What the helper reads is what the add-on wrote: a seeded pattern of floats binary16 cannot hold, written through the
//    bridge's own UAVs, read back through a D3D12 device: bit-exact for 32 bits, within one binary16 step (and not exact)
//    for 16. 32 with the share R32G32B32A32_FLOAT: its z and w finite (NRD reads z, times 0); NRD's IN_MV view (float3)
//    and the ray tracing passes' t16 (float2) read its xy bit for bit; the helper's two copies (motion_xy.hpp, run on this
//    test's devices) bit-exact over every texel of the render rect at DLAA, Quality, Performance, Ultra Performance and an
//    odd custom size, with their GPU time; a rect that shrinks then grows holds no stale texel. CONTROLS: a 16-bit texture
//    judged as 32-bit motion fails; the share without its copy fails the R32G32_FLOAT check; after the shrink the whole
//    texture is not the new pattern (the copy really is the rect alone).
// 3. The real helper (32): DLSS through every mode in one run (Ultra Performance, Quality, Ultra Performance again, the
//    odd size, Performance, DLAA) and Ray Reconstruction (Ultra Performance, Quality, Ultra Performance, DLAA), each
//    request's pattern written behind 99 passes of another seed on the same textures: the helper's own copy, read back at
//    its rect's corners (RENODX_TW_TEST_MOTION_PROBE), holds each request's pattern at that request's size, so it ran after
//    the add-on's fence, before NVIDIA read it, over this frame's rect. The copies' lines: made at their consumer's first
//    run, let go with its feature or its set (Ray Reconstruction's none while DLSS runs). The live switch to 16 bits and
//    back. Every arm: each request evaluated, the output written, the creation's formats in the helper's log, nothing
//    refused; no copy where the share is not R32G32B32A32_FLOAT.
// 4. identity: five fresh helpers run the same requests (DLSS at Ultra Performance, then Ray Reconstruction), the share's
//    pattern over the whole texture and, outside the 1280 x 720 rect, a depth nearer than any inside it (DLSS takes no
//    inverted depth: a dilation that crossed the rect's edge would pick the motion there): the whole-texture copy
//    (RENODX_TW_TEST_MOTION_FULL_COPY=1), the render rect, the render rect again (CONTROL: the output is deterministic),
//    the render rect with two requests' motion changed (CONTROL: the output follows the motion) and the render rect with
//    that depth reaching 10 columns into the rect (CONTROL: the depth is read). Each request's output the same bit for bit
//    with either copy.
// 5. direct (bars D1, D2, written before any run): a fresh helper a run, three requests a cell (the history's start and two
//    after it; the share's z 0 in the first, real in the others). The cells: Super Resolution's preset L at DLAA, Quality and
//    Ultra Performance, K at DLAA, M at Quality; Ray Reconstruction's Default and F at DLAA, Quality and Ultra Performance.
//    D1: every output bit for bit the copy's with the R32G32B32A32_FLOAT share handed over. D2: the same with 1e9 in its z and
//    w. The 16-bit pair at Quality: an R16G16B16A16_FLOAT share (z and w also infinite) against the R16G16_FLOAT one.
//    CONTROLS at Ultra Performance (K at DLAA, M at Quality): the same run twice gives the same bits; a motion 1 / 64 pixel
//    further changes every reader's output; and L and K differ at DLAA, L and M at Quality (the presets run).
// 6. directtime: Default and F, L, K and M at DLAA and Quality, copy and direct in turn (A B B A ...). A cell's time is the
//    median of its requests after the first 8; Ray Reconstruction's holds the copy, DLSS's gets the copy's own time added
//    (this test's, at that size). The direct form loses a cell when it is slower by more than the largest difference
//    between two runs of one form (the noise), or when that noise is above the copy's own time (nothing decided).
// 7. masks (bars set 12-23 before the run): a still picture, the composition mask 0.8 and the reactive mask 0.4 in one square. FSR's
//    debug view (ffx_fsr3upscaler_debug_view.h, a 3 x 3 grid) shows bottom right (the composition mask, or where motion parts) 0.8 and
//    bottom middle (the reactive mask, or a change of shading) at least 0.4 in the square, both 0 beside it, within 0.02; the
//    helper says that FSR takes both. CONTROLS: the two masks swapped miss it; not said to be written, both views are 0.
#include <windows.h>
#include <d3d11_4.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <DirectXPackedVector.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
#include <functional>
#include <mutex>
#include <optional>
#include <regex>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_end_if_asked.hpp"
#include "src/games/twattila/anti_aliasing.hpp"
#include "src/games/twattila/dlaa_helper/motion_xy.hpp"
#include "test/tw_particle_history/mock_reshade.hpp"

#pragma comment(lib, "d3dcompiler.lib")

extern "C" __declspec(dllexport) const char* const NAME = "TW motion precision test";

namespace {
std::mutex log_mutex;
std::vector<std::string> log_lines;
}  // namespace

extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  const std::unique_lock lock(log_mutex);
  log_lines.emplace_back(message);
}

namespace {

namespace aa = twattila::anti_aliasing;
namespace bridge_api = twattila::dlaa_bridge;
namespace helper = twattila::dlaa_helper;
using Microsoft::WRL::ComPtr;

constexpr UINT W = 3840;
constexpr UINT H = 2160;
constexpr UINT TIMED = 32;  // timed passes a measurement
int failures = 0;

void Check(bool condition, const char* what) {
  std::printf("%s: %s\n", condition ? "PASS" : "FAIL", what);
  if (!condition) ++failures;
}

struct Size {
  UINT width = 0;
  UINT height = 0;
  const char* name = "";
};
// NVIDIA's render sizes at 3840 x 2160 (Ray Reconstruction takes these alone: rr_d3d12.hpp ChooseNgxMode) and a custom
// render scale's odd size (DLSS_CUSTOM: main.cpp).
constexpr Size SIZE_DLAA = {.width = 3840, .height = 2160, .name = "DLAA"};
constexpr Size SIZE_QUALITY = {.width = 2560, .height = 1440, .name = "Quality"};
constexpr Size SIZE_PERFORMANCE = {.width = 1920, .height = 1080, .name = "Performance"};
constexpr Size SIZE_ULTRA = {.width = 1280, .height = 720, .name = "Ultra Performance"};
constexpr Size SIZE_ODD = {.width = 1283, .height = 721, .name = "custom (odd)"};

// The pattern (the same bits on the CPU and the GPU): motion x in [10, 20), y in [-1, -0.5), each with 19 low mantissa
// bits set from the pixel and the seed (binary16 keeps 10); the depth in [0.25, 0.5).
std::array<float, 2> MotionAt(uint32_t x, uint32_t y, uint32_t seed) {
  return {std::bit_cast<float>(0x41200000u + ((x * 2654435761u + y * 40503u + seed * 2246822519u) & 0x7FFFFu)),
          -std::bit_cast<float>(0x3F000000u + ((y * 97u + x * 13u + seed * 3266489917u) & 0x7FFFFu))};
}
float DepthAt(uint32_t x, uint32_t y) { return std::bit_cast<float>(0x3E800000u + ((x * 7u + y * 3u) & 0x7FFFFu)); }

// Also a colour that varies over the frame and with the seed (the identity arm's DLSS has something to resolve).
constexpr char PATTERN_HLSL[] = R"(
cbuffer frame : register(b0) { uint seed; float edge_depth; uint edge_x; uint edge_y; float2 motion_zw; float motion_shift; };
#ifdef FOUR_CHANNELS
RWTexture2D<float4> motion : register(u0);
#else
RWTexture2D<float2> motion : register(u0);
#endif
RWTexture2D<float> depth : register(u1);
RWTexture2D<float4> color : register(u2);
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const uint x = id.x;
  const uint y = id.y;
  const float2 xy = float2(asfloat(0x41200000u + ((x * 2654435761u + y * 40503u + seed * 2246822519u) & 0x7FFFFu)),
                           -asfloat(0x3F000000u + ((y * 97u + x * 13u + seed * 3266489917u) & 0x7FFFFu)));
#ifdef FOUR_CHANNELS
  motion[id.xy] = float4(xy.x + motion_shift, xy.y, motion_zw);
#else
  motion[id.xy] = xy;
#endif
  depth[id.xy] = (x >= edge_x || y >= edge_y) ? edge_depth : asfloat(0x3E800000u + ((x * 7u + y * 3u) & 0x7FFFFu));
  color[id.xy] = float4(frac(x * 0.0137f + seed * 0.071f), frac(y * 0.0173f + seed * 0.029f), frac((x ^ y) * 0.0019f), 1.f);
}
)";

// NRD's IN_MV and the ray tracing passes' t16 read the share in its own format (nrd_d3d12.hpp screen_motion_texture,
// rt_d3d12.hpp RENDER_MOTION): as they declare it, float3 times NRD's motionVectorScale (z's 0: nrd_d3d12.hpp) and float2.
constexpr char NRD_READ_HLSL[] = R"(
cbuffer scale : register(b0) { float3 mv_scale; };
Texture2D<float3> nrd_mv : register(t0);
Texture2D<float2> render_motion : register(t1);
RWTexture2D<float4> read_xy : register(u0);
RWTexture2D<float> read_z : register(u1);
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const float3 mv = nrd_mv[id.xy] * mv_scale;
  read_xy[id.xy] = float4(render_motion[id.xy], mv.xy);
  read_z[id.xy] = mv.z;
}
)";

const char* FormatName(DXGI_FORMAT format) {
  switch (format) {
    case DXGI_FORMAT_R32G32B32A32_FLOAT: return "R32G32B32A32_FLOAT";
    case DXGI_FORMAT_R16G16B16A16_FLOAT: return "R16G16B16A16_FLOAT";
    case DXGI_FORMAT_R32G32_FLOAT:       return "R32G32_FLOAT";
    case DXGI_FORMAT_R16G16_FLOAT:       return "R16G16_FLOAT";
    case DXGI_FORMAT_R32_FLOAT:          return "R32_FLOAT";
    case DXGI_FORMAT_R16_FLOAT:          return "R16_FLOAT";
    case DXGI_FORMAT_UNKNOWN:            return "UNKNOWN";
    default:                             return "other";
  }
}

DXGI_FORMAT FormatOf(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  return desc.Format;
}

struct Timing {
  double min_ms = 0.0;
  double median_ms = 0.0;
};

// TIMED + 1 GPU timestamps (ticks at `frequency`), each pass between two: the passes' min and median.
Timing FromTicks(const uint64_t* ticks, uint64_t frequency) {
  std::vector<double> passes;
  for (UINT pass = 0; pass < TIMED; ++pass) passes.push_back(1000.0 * double(ticks[pass + 1] - ticks[pass]) / double(frequency));
  std::ranges::sort(passes);
  return {.min_ms = passes.front(), .median_ms = passes[passes.size() / 2]};
}

struct Gpu {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  ComPtr<ID3D11DeviceContext4> context4;
  ComPtr<ID3D11Fence> tail;
  uint64_t tail_value = 0;
  ComPtr<ID3D11ComputeShader> pattern;
  ComPtr<ID3D11Buffer> frame;  // the pattern's seed
  ComPtr<ID3D12Device> device12;
  ComPtr<ID3D12CommandQueue> queue;
  ComPtr<ID3D12CommandAllocator> allocator;
  ComPtr<ID3D12GraphicsCommandList> list;
  ComPtr<ID3D12Fence> fence12;
  uint64_t fence12_value = 0;
  // The direct arms' pattern (FOUR_CHANNELS): the motion's z and w, and what its x is further by.
  std::array<float, 4> motion_extra = {};

  // Everything queued on the game's context so far done on the GPU (the helper's work it waits for too), within 10 s.
  bool Finish() {
    context4->Signal(tail.Get(), ++tail_value);
    context->Flush();
    const ULONGLONG until = GetTickCount64() + 10000;
    while (tail->GetCompletedValue() < tail_value && GetTickCount64() < until) Sleep(1);
    return tail->GetCompletedValue() >= tail_value;
  }

  // `texture` as the helper opens it (its own NT handle, D3D12); null: not opened.
  ComPtr<ID3D12Resource> Open12(ID3D11Texture2D* texture) {
    ComPtr<IDXGIResource1> resource;
    HANDLE handle = nullptr;
    ComPtr<ID3D12Resource> opened;
    if (FAILED(texture->QueryInterface(IID_PPV_ARGS(resource.GetAddressOf())))
        || FAILED(resource->CreateSharedHandle(nullptr, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, nullptr, &handle))) {
      return nullptr;
    }
    device12->OpenSharedHandle(handle, IID_PPV_ARGS(opened.GetAddressOf()));
    CloseHandle(handle);
    return opened;
  }

  // `record`'s commands run on this test's D3D12 queue, done within 10 s.
  bool Submit12(const std::function<void(ID3D12GraphicsCommandList*)>& record) {
    allocator->Reset();
    list->Reset(allocator.Get(), nullptr);
    record(list.Get());
    list->Close();
    ID3D12CommandList* lists[] = {list.Get()};
    tw_test::EndIfAsked();
    queue->ExecuteCommandLists(1, lists);
    queue->Signal(fence12.Get(), ++fence12_value);
    const ULONGLONG until = GetTickCount64() + 10000;
    while (fence12->GetCompletedValue() < fence12_value && GetTickCount64() < until) Sleep(1);
    return fence12->GetCompletedValue() >= fence12_value;
  }

  // `resource`'s format and its texels, row after row.
  DXGI_FORMAT Read12(ID3D12Resource* resource, std::vector<uint8_t>* texels) {
    if (resource == nullptr) return DXGI_FORMAT_UNKNOWN;
    const D3D12_RESOURCE_DESC desc = resource->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = {};
    UINT rows = 0;
    UINT64 row_bytes = 0;
    UINT64 total = 0;
    device12->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, &rows, &row_bytes, &total);
    const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_READBACK};
    const D3D12_RESOURCE_DESC buffer_desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = total, .Height = 1, .DepthOrArraySize = 1,
                                             .MipLevels = 1, .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
    ComPtr<ID3D12Resource> readback;
    if (FAILED(device12->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer_desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                 IID_PPV_ARGS(readback.GetAddressOf())))) {
      return DXGI_FORMAT_UNKNOWN;
    }
    const D3D12_TEXTURE_COPY_LOCATION destination = {.pResource = readback.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
                                                     .PlacedFootprint = footprint};
    const D3D12_TEXTURE_COPY_LOCATION source = {.pResource = resource, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,
                                                .SubresourceIndex = 0};
    void* mapped = nullptr;
    if (!Submit12([&](ID3D12GraphicsCommandList* recording) { recording->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr); })
        || FAILED(readback->Map(0, nullptr, &mapped))) {
      return DXGI_FORMAT_UNKNOWN;
    }
    texels->resize(static_cast<size_t>(row_bytes) * rows);
    for (UINT row = 0; row < rows; ++row) {
      std::memcpy(texels->data() + (static_cast<size_t>(row_bytes) * row),
                  static_cast<const uint8_t*>(mapped) + footprint.Offset + (static_cast<size_t>(footprint.Footprint.RowPitch) * row),
                  static_cast<size_t>(row_bytes));
    }
    readback->Unmap(0, nullptr);
    return desc.Format;
  }

  // The texture as the helper opens it: its format and texels.
  DXGI_FORMAT Read(ID3D11Texture2D* texture, std::vector<uint8_t>* texels) {
    const ComPtr<ID3D12Resource> opened = Open12(texture);
    return opened ? Read12(opened.Get(), texels) : DXGI_FORMAT_UNKNOWN;
  }

  // A texture of the game's device read on it (staging): its format and texels, row after row.
  DXGI_FORMAT Read11(ID3D11Texture2D* texture, std::vector<uint8_t>* texels) {
    if (texture == nullptr) return DXGI_FORMAT_UNKNOWN;
    D3D11_TEXTURE2D_DESC desc = {};
    texture->GetDesc(&desc);
    const UINT texel_bytes = (desc.Format == DXGI_FORMAT_R32G32_FLOAT) ? 8 : 4;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    desc.MiscFlags = 0;
    ComPtr<ID3D11Texture2D> staging;
    if (FAILED(device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()))) return DXGI_FORMAT_UNKNOWN;
    context->CopyResource(staging.Get(), texture);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return DXGI_FORMAT_UNKNOWN;
    const size_t row_bytes = size_t{desc.Width} * texel_bytes;
    texels->resize(row_bytes * desc.Height);
    for (UINT row = 0; row < desc.Height; ++row) {
      std::memcpy(texels->data() + (row_bytes * row), static_cast<const uint8_t*>(mapped.pData) + (size_t{mapped.RowPitch} * row), row_bytes);
    }
    context->Unmap(staging.Get(), 0);
    return desc.Format;
  }

  // `pass` TIMED times on the game's context between D3D11 timestamps; {} when the clock was disjoint or not answered.
  Timing Timed11(const std::function<void()>& pass) {
    const D3D11_QUERY_DESC disjoint_desc = {.Query = D3D11_QUERY_TIMESTAMP_DISJOINT};
    const D3D11_QUERY_DESC stamp_desc = {.Query = D3D11_QUERY_TIMESTAMP};
    ComPtr<ID3D11Query> disjoint;
    std::array<ComPtr<ID3D11Query>, TIMED + 1> stamps;
    if (FAILED(device->CreateQuery(&disjoint_desc, disjoint.GetAddressOf()))) return {};
    for (auto& stamp : stamps) {
      if (FAILED(device->CreateQuery(&stamp_desc, stamp.GetAddressOf()))) return {};
    }
    context->Begin(disjoint.Get());
    context->End(stamps[0].Get());
    for (UINT index = 1; index <= TIMED; ++index) {
      pass();
      context->End(stamps[index].Get());
    }
    context->End(disjoint.Get());
    context->Flush();
    D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock = {};
    const ULONGLONG until = GetTickCount64() + 10000;
    while (context->GetData(disjoint.Get(), &clock, sizeof(clock), 0) != S_OK && GetTickCount64() < until) Sleep(1);
    std::array<uint64_t, TIMED + 1> ticks = {};
    for (UINT index = 0; index <= TIMED; ++index) {
      while (context->GetData(stamps[index].Get(), &ticks[index], sizeof(uint64_t), 0) != S_OK) {
        if (GetTickCount64() >= until) return {};
        Sleep(1);
      }
    }
    return (clock.Disjoint || clock.Frequency == 0) ? Timing{} : FromTicks(ticks.data(), clock.Frequency);
  }

  // `record` TIMED times on this test's D3D12 queue between timestamps; {} when not answered.
  Timing Timed12(const std::function<void(ID3D12GraphicsCommandList*)>& record) {
    const D3D12_QUERY_HEAP_DESC heap_desc = {.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP, .Count = TIMED + 1};
    const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_READBACK};
    const D3D12_RESOURCE_DESC buffer_desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = sizeof(uint64_t) * (TIMED + 1), .Height = 1,
                                             .DepthOrArraySize = 1, .MipLevels = 1, .SampleDesc = {.Count = 1},
                                             .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
    ComPtr<ID3D12QueryHeap> stamps;
    ComPtr<ID3D12Resource> ticks;
    UINT64 frequency = 0;
    void* mapped = nullptr;
    if (FAILED(device12->CreateQueryHeap(&heap_desc, IID_PPV_ARGS(stamps.GetAddressOf())))
        || FAILED(device12->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer_desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                    IID_PPV_ARGS(ticks.GetAddressOf())))
        || FAILED(queue->GetTimestampFrequency(&frequency))) {
      return {};
    }
    const bool done = Submit12([&](ID3D12GraphicsCommandList* recording) {
      recording->EndQuery(stamps.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);
      for (UINT index = 1; index <= TIMED; ++index) {
        record(recording);
        recording->EndQuery(stamps.Get(), D3D12_QUERY_TYPE_TIMESTAMP, index);
      }
      recording->ResolveQueryData(stamps.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, TIMED + 1, ticks.Get(), 0);
    });
    if (!done || FAILED(ticks->Map(0, nullptr, &mapped))) return {};
    const Timing timing = FromTicks(static_cast<const uint64_t*>(mapped), frequency);
    ticks->Unmap(0, nullptr);
    return timing;
  }
};

// The depth written from column `x` or row `y` on (the identity arm's edge): `depth` there.
struct Edge {
  float depth = 0.f;
  UINT x = W;
  UINT y = H;
};

// `seed`'s pattern written through these UAVs (any may be null) on the game's context; with `passes` above 1, that many
// less one passes of another seed first on the same textures (what a copy that ran before the add-on's fence would find).
void WritePattern(Gpu* gpu, ID3D11UnorderedAccessView* motion, ID3D11UnorderedAccessView* depth, ID3D11UnorderedAccessView* color,
                  uint32_t seed, UINT passes = 1, const Edge& edge = {}) {
  bridge_api::BeforeSharedWrites(gpu->context.Get());
  const std::array<ID3D11UnorderedAccessView*, 3> views = {motion, depth, color};
  gpu->context->CSSetShader(gpu->pattern.Get(), nullptr, 0);
  gpu->context->CSSetConstantBuffers(0, 1, gpu->frame.GetAddressOf());
  gpu->context->CSSetUnorderedAccessViews(0, 3, views.data(), nullptr);
  for (UINT pass = passes; pass > 0; --pass) {
    std::array<uint32_t, 8> constants = {(pass == 1) ? seed : seed + 0x5A5A5A5Au, std::bit_cast<uint32_t>(edge.depth), edge.x, edge.y};
    std::ranges::transform(gpu->motion_extra, constants.begin() + 4, [](float value) { return std::bit_cast<uint32_t>(value); });
    gpu->context->UpdateSubresource(gpu->frame.Get(), 0, nullptr, constants.data(), 0, 0);
    gpu->context->Dispatch(W / 8, H / 8, 1);
  }
  constexpr std::array<ID3D11UnorderedAccessView*, 3> NONE = {};
  gpu->context->CSSetUnorderedAccessViews(0, 3, NONE.data(), nullptr);
}

// One binary16 step at `value` (normal range).
float HalfStep(float value) { return std::ldexp(1.f, static_cast<int>(std::floor(std::log2(std::fabs(value)))) - 10); }

struct Compared {
  size_t texels = 0;
  size_t exact = 0;
  size_t within_half_step = 0;
};

// A read of a four-, two- or one-channel texture against `seed`'s pattern in its first two (motion) or one (depth)
// channels.
Compared Compare(DXGI_FORMAT format, const std::vector<uint8_t>& texels, bool motion, uint32_t seed) {
  Compared result;
  const bool half = format == DXGI_FORMAT_R16G16_FLOAT || format == DXGI_FORMAT_R16_FLOAT;
  const size_t channels = motion ? 2 : 1;
  const size_t texel_bytes = (format == DXGI_FORMAT_R32G32B32A32_FLOAT ? 4 : channels) * (half ? 2 : 4);
  if (texels.size() < texel_bytes * W * H) return result;
  for (uint32_t y = 0; y < H; ++y) {
    for (uint32_t x = 0; x < W; ++x) {
      const std::array<float, 2> expected = motion ? MotionAt(x, y, seed) : std::array<float, 2>{DepthAt(x, y), 0.f};
      const uint8_t* texel = texels.data() + (((static_cast<size_t>(y) * W) + x) * texel_bytes);
      bool exact = true;
      bool within = true;
      for (size_t channel = 0; channel < channels; ++channel) {
        float value = 0.f;
        if (half) {
          uint16_t bits = 0;
          std::memcpy(&bits, texel + (channel * 2), 2);
          value = DirectX::PackedVector::XMConvertHalfToFloat(bits);
        } else {
          std::memcpy(&value, texel + (channel * 4), 4);
        }
        exact = exact && std::bit_cast<uint32_t>(value) == std::bit_cast<uint32_t>(expected[channel]);
        within = within && std::fabs(value - expected[channel]) <= HalfStep(expected[channel]);
      }
      ++result.texels;
      result.exact += exact ? 1 : 0;
      result.within_half_step += within ? 1 : 0;
    }
  }
  return result;
}

// A read in `format` judged as `wanted`: exact for 32 bits, within one binary16 step (and not exact) for 16.
bool Judge(DXGI_FORMAT format, const std::vector<uint8_t>& texels, DXGI_FORMAT wanted, bool motion, uint32_t seed, const char* name) {
  const Compared compared = (format == wanted) ? Compare(format, texels, motion, seed) : Compared{};
  const bool half = wanted == DXGI_FORMAT_R16G16_FLOAT || wanted == DXGI_FORMAT_R16_FLOAT;
  std::printf("  %s: %s (wanted %s), %zu texels: %zu exact, %zu within one binary16 step\n", name, FormatName(format), FormatName(wanted),
              compared.texels, compared.exact, compared.within_half_step);
  return format == wanted && compared.texels == size_t{W} * H
         && (half ? (compared.within_half_step == compared.texels && compared.exact < compared.texels) : compared.exact == compared.texels);
}

// The helper's read of `texture` in `wanted`.
bool ReadsAsWritten(Gpu* gpu, ID3D11Texture2D* texture, DXGI_FORMAT wanted, bool motion, uint32_t seed, const char* name) {
  std::vector<uint8_t> texels;
  const DXGI_FORMAT format = gpu->Read(texture, &texels);
  return Judge(format, texels, wanted, motion, seed, std::format("{}: the helper opens", name).c_str());
}

// The texels of an R32G32_FLOAT read (rows of W texels) inside its top-left `width` x `height` bit-exact with `seed`'s
// pattern: their count.
size_t ExactInside(const std::vector<uint8_t>& texels, UINT width, UINT height, uint32_t seed) {
  if (texels.size() < size_t{W} * H * 8) return 0;
  size_t exact = 0;
  for (uint32_t y = 0; y < height; ++y) {
    for (uint32_t x = 0; x < width; ++x) {
      const auto expected = MotionAt(x, y, seed);
      std::array<uint32_t, 2> found = {};
      std::memcpy(found.data(), texels.data() + (((size_t{y} * W) + x) * 8), 8);
      exact += (found[0] == std::bit_cast<uint32_t>(expected[0]) && found[1] == std::bit_cast<uint32_t>(expected[1])) ? 1 : 0;
    }
  }
  return exact;
}

// The add-on's lines the batch's regex reads (names.json format_line, without its (?i): icase), in order: the motion and
// depth formats read, and the line.
std::vector<std::array<std::string, 3>> FormatLines() {
  static const std::regex FORMAT_LINE(R"(motion\W*(?:format\W*)?(R(?:16|32)G(?:16|32)_[A-Z]+).*?depth\W*(?:format\W*)?(R(?:16|32)_[A-Z]+))",
                                      std::regex::icase);
  std::vector<std::array<std::string, 3>> found;
  const std::unique_lock lock(log_mutex);
  for (const std::string& line : log_lines) {
    std::smatch match;
    if (line.find("[Total War]") != std::string::npos && std::regex_search(line, match, FORMAT_LINE)) {
      found.push_back({match[1].str(), match[2].str(), line});
      std::printf("  ReShade.log: %s\n", line.c_str());
    }
  }
  return found;
}

size_t Said(const char* text) {
  const std::unique_lock lock(log_mutex);
  return static_cast<size_t>(std::ranges::count_if(log_lines, [text](const std::string& line) { return line.find(text) != std::string::npos; }));
}

// The set at 3840 x 2160 for `upscaler` (the guides with Ray Reconstruction), its textures' formats.
bool PrepareSet(Gpu* gpu, const bridge_api::PrepareOptions& options, bool guides, DXGI_FORMAT motion_share, DXGI_FORMAT depth_format,
                uint32_t upscaler = bridge_api::UPSCALER_DLSS) {
  const bool prepared = bridge_api::Prepare(gpu->device.Get(), W, H, guides, false, DXGI_FORMAT_UNKNOWN, false, upscaler,
                                            bridge_api::FG_BACKEND_DLSS, 0, false, options);
  auto& bridge = bridge_api::bridge;
  const bool as_asked = prepared && FormatOf(bridge.motion.texture.Get()) == motion_share && FormatOf(bridge.depth.texture.Get()) == depth_format;
  if (!as_asked) std::printf("  no set: made %d, status \"%s\"\n", prepared, bridge.status.c_str());
  return as_asked;
}

// The helper answering, within 300 s (against a hang only: a full PC starts it late).
bool HelperReady() {
  auto& bridge = bridge_api::bridge;
  for (const ULONGLONG until = GetTickCount64() + 300000; bridge.shared != nullptr && bridge.shared->ready == 0 && GetTickCount64() < until;) Sleep(1);
  const bool ready = bridge.shared != nullptr && bridge.shared->ready != 0;
  if (!ready) std::printf("  the helper is not ready: it %s, status \"%s\"\n", WaitForSingleObject(bridge.process, 0) == WAIT_TIMEOUT ? "runs" : "is gone", bridge.status.c_str());
  return ready;
}

// Halton (2, 3) less a half: the requests' jitter, the same in every run.
std::array<float, 2> Jitter(uint32_t frame) {
  std::array<float, 2> jitter = {};
  for (size_t axis = 0; axis < 2; ++axis) {
    const uint32_t base = (axis == 0) ? 2 : 3;
    float fraction = 1.f;
    for (uint32_t index = frame + 1; index > 0; index /= base) {
      fraction /= static_cast<float>(base);
      jitter[axis] += fraction * static_cast<float>(index % base);
    }
    jitter[axis] -= 0.5f;
  }
  return jitter;
}

const bridge_api::RayReconstruction RECONSTRUCTION = {.world_to_view = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1},
                                                      .view_to_clip = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};

// One request of `size` after `seed`'s pattern (motion, depth, colour) behind 99 passes of another seed on the same
// textures: evaluated, the game's GPU done with it.
bool Request(Gpu* gpu, const Size& size, uint32_t seed, bool reset, bool reconstruct, uint32_t frame,
             const std::array<float, 16>* view_to_clip = nullptr, const Edge& edge = {}, uint32_t preset = 0) {
  auto& bridge = bridge_api::bridge;
  WritePattern(gpu, bridge.motion.uav.Get(), bridge.depth.uav.Get(), bridge.color.uav.Get(), seed, 100, edge);
  const std::array<float, 2> jitter = Jitter(frame);
  bridge_api::RayReconstruction reconstruction = RECONSTRUCTION;
  reconstruction.preset = preset;
  const bool evaluated = bridge_api::Evaluate(gpu->context.Get(), size.width, size.height, jitter[0], jitter[1], reset, preset,
                                              reconstruct ? &reconstruction : nullptr, view_to_clip);
  return gpu->Finish() && evaluated;
}

struct Output {
  size_t sentinel = 0;
  size_t not_finite = 0;
  uint64_t hash = 0;  // FNV-1a of its texels
};

// The output on the game's side.
Output ReadOutput(Gpu* gpu) {
  auto& bridge = bridge_api::bridge;
  Output result;
  D3D11_TEXTURE2D_DESC desc = {};
  bridge.output.texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  desc.MiscFlags = 0;
  ComPtr<ID3D11Texture2D> staging;
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(gpu->device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()))) return {.sentinel = 1};
  gpu->context->CopyResource(staging.Get(), bridge.output.texture.Get());
  if (FAILED(gpu->context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return {.sentinel = 1};
  result.hash = 14695981039346656037ull;
  for (UINT y = 0; y < desc.Height; ++y) {
    const auto* row = reinterpret_cast<const uint16_t*>(static_cast<const uint8_t*>(mapped.pData) + (static_cast<size_t>(mapped.RowPitch) * y));
    for (UINT channel = 0; channel < desc.Width * 4; ++channel) {
      const float value = DirectX::PackedVector::XMConvertHalfToFloat(row[channel]);
      result.sentinel += (channel % 4 == 0 && value == -7.f) ? 1 : 0;
      result.not_finite += std::isfinite(value) ? 0 : 1;
      result.hash = (result.hash ^ row[channel]) * 1099511628211ull;
    }
  }
  gpu->context->Unmap(staging.Get(), 0);
  return result;
}

// What the helper's probe must log for one copy (motion_xy.hpp MotionProbe): a request's corners come with the copy's
// next Record; a copy let go (its feature, its set) drops its last.
struct ProbeLines {
  const char* api = "";
  std::vector<std::string> lines;
  std::optional<std::string> pending;

  void Ran(const Size& size, uint32_t seed) {
    if (pending) lines.push_back(*pending);
    std::string line = std::format("Test: the {} motion copy's corners of {} x {}:", api, size.width, size.height);
    for (const auto& [x, y] : helper::internal::Corners(size.width, size.height)) {
      const auto motion = MotionAt(x, y, seed);
      line += std::format(" 0x{:08X} 0x{:08X}", std::bit_cast<uint32_t>(motion[0]), std::bit_cast<uint32_t>(motion[1]));
    }
    pending = line;
  }
  void LetGo() { pending.reset(); }
};

// `sizes`' requests (Ray Reconstruction with `reconstruct`), the seeds from `*seed` on, the output's sentinel first: each
// evaluated, the output written; `probes` (if any) told each.
bool Block(Gpu* gpu, const std::vector<Size>& sizes, uint32_t* seed, bool reconstruct, ProbeLines* probes, const char* name) {
  auto& bridge = bridge_api::bridge;
  constexpr std::array<float, 4> SENTINEL = {-7.f, -7.f, -7.f, -7.f};
  bridge_api::BeforeSharedWrites(gpu->context.Get());
  gpu->context->ClearUnorderedAccessViewFloat(bridge.output.uav.Get(), SENTINEL.data());
  size_t evaluated = 0;
  std::string walked;
  for (size_t index = 0; index < sizes.size(); ++index) {
    const Size& size = sizes[index];
    const bool reset = index == 0;
    evaluated += Request(gpu, size, *seed, reset, reconstruct, static_cast<uint32_t>(index)) ? 1 : 0;
    if (probes != nullptr) probes->Ran(size, *seed);
    ++*seed;
    if (index == 0 || size.width != sizes[index - 1].width) walked += std::format("{}{} {} x {}", walked.empty() ? "" : ", ", size.name, size.width, size.height);
  }
  const Output output = ReadOutput(gpu);
  std::printf("  %s (%s): %zu of %zu requests evaluated; output: %zu sentinel, %zu not finite\n", name, walked.c_str(), evaluated,
              sizes.size(), output.sentinel, output.not_finite);
  return evaluated == sizes.size() && output.sentinel == 0 && output.not_finite == 0;
}

// The helper ended, its log closed. Shutdown waits 5 s for it; a busy PC can take longer over a process with graphics memory, and the next start
// is refused while the old one holds the session's names (dlaa_bridge.hpp StopSession, Start): waited for here, 60 s at most.
void EndHelper() {
  bridge_api::Shutdown();
  const std::wstring session = L"Local\\RenoDX_TW_DLAA_" + std::to_wstring(GetCurrentProcessId());
  const uint64_t asked = GetTickCount64();
  bool ended = false;
  while (!ended && GetTickCount64() - asked < 60000) {
    const HANDLE mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, session.c_str());
    ended = mapping == nullptr;
    if (!ended) {
      CloseHandle(mapping);
      Sleep(50);
    }
  }
  if (const uint64_t more_ms = GetTickCount64() - asked; more_ms >= 50) {
    std::printf("  the helper took %llu ms more than Shutdown's wait to end\n", static_cast<unsigned long long>(more_ms));
  }
  Check(ended, "the helper ended, the next one may start");
}

// This run's helper's log, after its end. Read until it opens and holds the helper's first line with this process's id (10 s at
// most): an unreadable log, or the helper's of the run before, is said here and never taken for a missing line. The helper
// flushes every line, so a line written before its last answer is in the text.
std::string HelperLog() {
  // The run before's has the same process id: only its text tells it apart.
  static std::string before;
  std::wstring folder(MAX_PATH, L'\0');
  folder.resize(GetModuleFileNameW(nullptr, folder.data(), MAX_PATH));
  const std::wstring path = folder.substr(0, folder.find_last_of(L"\\/")) + L"\\renodx-tw-dlaa64.log";
  const std::string own = std::format("Started (game {};", GetCurrentProcessId());
  const uint64_t asked = GetTickCount64();
  std::string log;
  bool opened = false;
  do {
    std::ifstream file(path);
    opened = file.is_open();
    std::stringstream text;
    text << file.rdbuf();
    log = text.str();
    if (log.find(own) != std::string::npos && log != before) break;
    Sleep(100);
  } while (GetTickCount64() - asked < 10000);
  std::printf("  helper log: %s, %zu bytes, read after %llu ms\n", opened ? "opened" : "not opened", log.size(),
              static_cast<unsigned long long>(GetTickCount64() - asked));
  const bool this_runs = log.find(own) != std::string::npos && log != before;
  Check(this_runs, "the helper's log: this run's own, readable");
  if (!this_runs) return {};
  before = log;
  return log;
}

// The helper's log from each `text` to its line's end, in order.
std::vector<std::string> HelperLines(const std::string& log, std::string_view text) {
  std::vector<std::string> found;
  for (size_t at = log.find(text); at != std::string::npos; at = log.find(text, at + 1)) {
    found.push_back(log.substr(at, log.find_first_of("\r\n", at) - at));
  }
  return found;
}

// The helper's copy lines ("D3D11 made", "D3D12 let go", ...), in order.
std::vector<std::string> CopyLines(const std::string& log) {
  static const std::regex COPY_LINE(R"(The (D3D1[12]) motion copy (made|let go|could not be made))");
  std::vector<std::string> found;
  for (auto match = std::sregex_iterator(log.begin(), log.end(), COPY_LINE); match != std::sregex_iterator(); ++match) {
    found.push_back(std::format("{} {}", (*match)[1].str(), (*match)[2].str()));
  }
  return found;
}

// The probe lines in the log against the ones expected, the first difference shown.
bool ProbesAsExpected(const std::string& log, const ProbeLines& expected) {
  const std::vector<std::string> found = HelperLines(log, std::format("Test: the {} motion copy's corners", expected.api));
  size_t same = 0;
  while (same < found.size() && same < expected.lines.size() && found[same] == expected.lines[same]) ++same;
  std::printf("  helper's %s probe: %zu lines, %zu expected, the first %zu the same\n", expected.api, found.size(), expected.lines.size(), same);
  if (same < found.size()) std::printf("    found:    %s\n", found[same].c_str());
  if (same < expected.lines.size()) std::printf("    expected: %s\n", expected.lines[same].c_str());
  return !expected.lines.empty() && same == found.size() && same == expected.lines.size();
}

// The helper's log after its run: the creations' formats (`dlss`: NVIDIA's ran), nothing refused, no copy where none is
// wanted.
void CheckHelperLog(const std::string& log, DXGI_FORMAT motion_format, DXGI_FORMAT depth_format, bool copied, bool reconstructed, bool dlss) {
  const std::string wanted = std::format("inputs: motion DXGI_FORMAT_{}, depth DXGI_FORMAT_{}", FormatName(motion_format), FormatName(depth_format));
  for (const char* const created : {"; created at ", "Ray Reconstruction created: "}) {
    for (size_t found = log.find(created); found != std::string::npos; found = log.find(created, found + 1)) {
      const size_t start = log.rfind('\n', found) + 1;
      std::printf("  helper log: %s\n", log.substr(start, log.find_first_of("\r\n", found) - start).c_str());
    }
  }
  bool reconstruction_wanted = false;
  for (const std::string& line : HelperLines(log, "Ray Reconstruction created: ")) {
    reconstruction_wanted = reconstruction_wanted || line.find(wanted) != std::string::npos;
  }
  if (dlss) Check(log.find(wanted) != std::string::npos, "the helper's log: DLSS created with the upscaler's formats");
  Check(log.find("format or dimensions invalid") == std::string::npos && log.find("Create DLAA/DLSS") == std::string::npos
            && log.find("motion copy could not be made") == std::string::npos,
        "the helper's log: no input refused, no DLSS creation failed, no copy refused");
  if (reconstructed) {
    Check(log.find("Ray Reconstruction opened in") != std::string::npos && reconstruction_wanted,
          "the helper's log: Ray Reconstruction opened and created with the upscaler's formats");
  }
  if (!copied) Check(CopyLines(log).empty(), "the helper's log: no motion copy (the share is the upscaler's format)");
}

// The add-on's formats for each kind of host and method: MotionFormatsFor, and the in-draw one Update stores.
void CheckFormats(Gpu* gpu) {
  struct Case {
    const char* name;
    aa::Settings settings;
    DXGI_FORMAT drawn;
    DXGI_FORMAT upscaler;
    bool updated;  // Update run with it (FSR and XeSS: their formats alone)
  };
  const std::array<Case, 8> cases = {{
      {"Settings{} (a host without the row)", {}, DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R16G16_FLOAT, true},
      {"DLSS without the row (Thrones)", {.method = aa::Method::DLAA}, DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R16G16_FLOAT, true},
      {"DLSS, the row 32-bit", {.method = aa::Method::DLAA, .motion_format = DXGI_FORMAT_R32G32_FLOAT}, DXGI_FORMAT_R32G32_FLOAT,
       DXGI_FORMAT_R32G32_FLOAT, true},
      {"DLSS, the row 16-bit", {.method = aa::Method::DLAA, .motion_format = DXGI_FORMAT_R16G16_FLOAT}, DXGI_FORMAT_R16G16_FLOAT,
       DXGI_FORMAT_R16G16_FLOAT, true},
      {"TAA, the row 16-bit (hidden)", {.method = aa::Method::TAA, .motion_format = DXGI_FORMAT_R16G16_FLOAT}, DXGI_FORMAT_R32G32_FLOAT,
       DXGI_FORMAT_R16G16_FLOAT, true},
      {"FSR, the row 32-bit (hidden)", {.method = aa::Method::FSR, .motion_format = DXGI_FORMAT_R32G32_FLOAT}, DXGI_FORMAT_R32G32_FLOAT,
       DXGI_FORMAT_R16G16_FLOAT, false},
      {"FSR, the row 16-bit (hidden)", {.method = aa::Method::FSR, .motion_format = DXGI_FORMAT_R16G16_FLOAT}, DXGI_FORMAT_R32G32_FLOAT,
       DXGI_FORMAT_R16G16_FLOAT, false},
      {"XeSS, the row 32-bit (hidden)", {.method = aa::Method::XESS, .motion_format = DXGI_FORMAT_R32G32_FLOAT}, DXGI_FORMAT_R32G32_FLOAT,
       DXGI_FORMAT_R16G16_FLOAT, false},
  }};
  Check(aa::Settings{}.motion_format == DXGI_FORMAT_UNKNOWN, "Settings{} carries no row (motion_format UNKNOWN)");
  const bridge_api::PrepareOptions bridge_defaults = {};
  Check(bridge_defaults.motion_format == DXGI_FORMAT_R16G16_FLOAT && bridge_defaults.depth_format == DXGI_FORMAT_R32_FLOAT,
        "PrepareOptions{} (a host calling the bridge alone): R16G16_FLOAT motion, R32_FLOAT depth");
  mock::Device device;
  device.native = gpu->device;
  device.back_buffer.type = reshade::api::resource_type::texture_2d;
  device.back_buffer.texture.width = W;
  device.back_buffer.texture.height = H;
  mock::Swapchain swapchain;
  swapchain.owner = &device;
  auto& drawn = twattila::object_motion::internal::drawn_motion_format;
  for (const Case& entry : cases) {
    const aa::internal::MotionFormats formats = aa::internal::MotionFormatsFor(entry.settings);
    DXGI_FORMAT stored = entry.drawn;
    if (entry.updated) {
      drawn.store(DXGI_FORMAT_UNKNOWN);
      aa::Update(&swapchain, entry.settings);
      stored = drawn.load();
    }
    std::printf("  %s: in-draw %s (Update stored %s), upscaler %s, depth %s\n", entry.name, FormatName(formats.drawn), FormatName(stored),
                FormatName(formats.upscaler), FormatName(formats.depth));
    Check(formats.drawn == entry.drawn && stored == entry.drawn && formats.upscaler == entry.upscaler && formats.depth == DXGI_FORMAT_R32_FLOAT,
          std::format("{}: in-draw {}, upscaler {}, depth R32_FLOAT", entry.name, FormatName(entry.drawn), FormatName(entry.upscaler)).c_str());
  }
}

// The helper's copies (motion_xy.hpp) on this test's devices: D3D12's (Ray Reconstruction's) of the share as a D3D12 device
// opens it, D3D11's (DLSS's) on the game's device.
struct TestCopies {
  ComPtr<ID3D12Resource> opened;
  helper::MotionXy copy12;
  helper::MotionXy11 copy11;
};

// `seed`'s pattern written into the share, then each copy of `size`'s rect: every texel inside it bit-exact (`whole`: the
// whole texture judged instead, the shrink's control).
bool CopiesInside(Gpu* gpu, TestCopies* copies, const Size& size, uint32_t seed, bool whole = false) {
  WritePattern(gpu, bridge_api::bridge.motion.uav.Get(), nullptr, nullptr, seed);
  if (!gpu->Finish()) return false;
  ID3D12Resource* copied12 = nullptr;
  std::vector<uint8_t> texels12;
  std::vector<uint8_t> texels11;
  const bool recorded = gpu->Submit12([&](ID3D12GraphicsCommandList* list) { copied12 = copies->copy12.Record(list, size.width, size.height); });
  const DXGI_FORMAT format12 = recorded ? gpu->Read12(copied12, &texels12) : DXGI_FORMAT_UNKNOWN;
  const DXGI_FORMAT format11 = gpu->Read11(copies->copy11.Record(gpu->context.Get(), size.width, size.height), &texels11);
  const UINT width = whole ? W : size.width;
  const UINT height = whole ? H : size.height;
  const size_t inside = size_t{width} * height;
  const size_t exact12 = (format12 == DXGI_FORMAT_R32G32_FLOAT) ? ExactInside(texels12, width, height, seed) : 0;
  const size_t exact11 = (format11 == DXGI_FORMAT_R32G32_FLOAT) ? ExactInside(texels11, width, height, seed) : 0;
  std::printf("    %s rect %u x %u, seed %u, judged over %u x %u: D3D12 copy %s %zu of %zu exact, D3D11 copy %s %zu of %zu exact\n",
              size.name, size.width, size.height, seed, width, height, FormatName(format12), exact12, inside, FormatName(format11),
              exact11, inside);
  return format12 == DXGI_FORMAT_R32G32_FLOAT && format11 == DXGI_FORMAT_R32G32_FLOAT && exact12 == inside && exact11 == inside;
}

// NRD's and t16's reads of the share (NRD_READ_HLSL) on this test's D3D12 device: their xy bit for bit, NRD's z term 0.
bool NrdReads(Gpu* gpu, ID3D12Resource* share, uint32_t seed) {
  const std::array<D3D12_DESCRIPTOR_RANGE, 2> ranges = {{
      {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 2, .BaseShaderRegister = 0, .RegisterSpace = 0,
       .OffsetInDescriptorsFromTableStart = 0},
      {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV, .NumDescriptors = 2, .BaseShaderRegister = 0, .RegisterSpace = 0,
       .OffsetInDescriptorsFromTableStart = 2},
  }};
  std::array<D3D12_ROOT_PARAMETER, 2> parameters = {};
  parameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
  parameters[0].Constants = {.ShaderRegister = 0, .RegisterSpace = 0, .Num32BitValues = 3};
  parameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
  parameters[1].DescriptorTable = {.NumDescriptorRanges = 2, .pDescriptorRanges = ranges.data()};
  const D3D12_ROOT_SIGNATURE_DESC root_desc = {.NumParameters = 2, .pParameters = parameters.data()};
  const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
  D3D12_RESOURCE_DESC texture_desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = W, .Height = H, .DepthOrArraySize = 1,
                                      .MipLevels = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1},
                                      .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
  const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = 4,
                                                .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> signature;
  ComPtr<ID3DBlob> errors;
  ComPtr<ID3D12RootSignature> root;
  ComPtr<ID3D12PipelineState> pipeline;
  ComPtr<ID3D12DescriptorHeap> descriptors;
  ComPtr<ID3D12Resource> read_xy;
  ComPtr<ID3D12Resource> read_z;
  bool made = SUCCEEDED(D3DCompile(NRD_READ_HLSL, sizeof(NRD_READ_HLSL) - 1, "nrd_read", nullptr, nullptr, "main", "cs_5_1", 0, 0,
                                   code.GetAddressOf(), errors.GetAddressOf()))
              && SUCCEEDED(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, signature.GetAddressOf(), errors.ReleaseAndGetAddressOf()))
              && SUCCEEDED(gpu->device12->CreateRootSignature(0, signature->GetBufferPointer(), signature->GetBufferSize(),
                                                              IID_PPV_ARGS(root.GetAddressOf())));
  if (made) {
    const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline_desc = {.pRootSignature = root.Get(),
                                                             .CS = {.pShaderBytecode = code->GetBufferPointer(), .BytecodeLength = code->GetBufferSize()}};
    made = SUCCEEDED(gpu->device12->CreateComputePipelineState(&pipeline_desc, IID_PPV_ARGS(pipeline.GetAddressOf())))
           && SUCCEEDED(gpu->device12->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(descriptors.GetAddressOf())))
           && SUCCEEDED(gpu->device12->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &texture_desc, D3D12_RESOURCE_STATE_COMMON, nullptr,
                                                               IID_PPV_ARGS(read_xy.GetAddressOf())));
    texture_desc.Format = DXGI_FORMAT_R32_FLOAT;
    made = made
           && SUCCEEDED(gpu->device12->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &texture_desc, D3D12_RESOURCE_STATE_COMMON, nullptr,
                                                               IID_PPV_ARGS(read_z.GetAddressOf())));
  }
  if (!made) {
    std::printf("  NRD / t16 read: not made (%s)\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
    return false;
  }
  const UINT step = gpu->device12->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
  D3D12_CPU_DESCRIPTOR_HANDLE place = descriptors->GetCPUDescriptorHandleForHeapStart();
  for (ID3D12Resource* view : {share, share}) {
    gpu->device12->CreateShaderResourceView(view, nullptr, place);
    place.ptr += step;
  }
  for (ID3D12Resource* view : {read_xy.Get(), read_z.Get()}) {
    gpu->device12->CreateUnorderedAccessView(view, nullptr, nullptr, place);
    place.ptr += step;
  }
  const auto transition = [](ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    return D3D12_RESOURCE_BARRIER{.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                  .Transition = {.pResource = resource, .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                                 .StateBefore = before, .StateAfter = after}};
  };
  const bool ran = gpu->Submit12([&](ID3D12GraphicsCommandList* list) {
    std::array<D3D12_RESOURCE_BARRIER, 3> barriers = {transition(share, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE),
                                                      transition(read_xy.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS),
                                                      transition(read_z.Get(), D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_STATE_UNORDERED_ACCESS)};
    list->ResourceBarrier(3, barriers.data());
    ID3D12DescriptorHeap* heaps[] = {descriptors.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(root.Get());
    list->SetPipelineState(pipeline.Get());
    constexpr std::array<float, 3> SCALE = {1.f, 1.f, 0.f};  // NRD's motionVectorScale z: 0 (nrd_d3d12.hpp)
    list->SetComputeRoot32BitConstants(0, 3, SCALE.data(), 0);
    list->SetComputeRootDescriptorTable(1, descriptors->GetGPUDescriptorHandleForHeapStart());
    list->Dispatch(W / 8, H / 8, 1);
    for (auto& barrier : barriers) std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
    list->ResourceBarrier(3, barriers.data());
  });
  std::vector<uint8_t> xy;
  std::vector<uint8_t> z;
  const bool read = ran && gpu->Read12(read_xy.Get(), &xy) == DXGI_FORMAT_R32G32B32A32_FLOAT && gpu->Read12(read_z.Get(), &z) == DXGI_FORMAT_R32_FLOAT
                    && xy.size() >= size_t{W} * H * 16 && z.size() >= size_t{W} * H * 4;
  size_t t16_exact = 0;
  size_t nrd_exact = 0;
  size_t z_zero = 0;
  for (uint32_t y = 0; read && y < H; ++y) {
    for (uint32_t x = 0; x < W; ++x) {
      const auto expected = MotionAt(x, y, seed);
      std::array<uint32_t, 4> found = {};
      float z_term = 0.f;
      std::memcpy(found.data(), xy.data() + (((size_t{y} * W) + x) * 16), 16);
      std::memcpy(&z_term, z.data() + (((size_t{y} * W) + x) * 4), 4);
      const std::array<uint32_t, 2> bits = {std::bit_cast<uint32_t>(expected[0]), std::bit_cast<uint32_t>(expected[1])};
      t16_exact += (found[0] == bits[0] && found[1] == bits[1]) ? 1 : 0;
      nrd_exact += (found[2] == bits[0] && found[3] == bits[1]) ? 1 : 0;
      z_zero += (std::isfinite(z_term) && z_term == 0.f) ? 1 : 0;
    }
  }
  std::printf("  NRD's IN_MV (float3 view) and t16 (float2 view) of the share: t16 xy %zu exact, NRD xy %zu exact, NRD z term 0 at %zu, of %u\n",
              t16_exact, nrd_exact, z_zero, W * H);
  return t16_exact == size_t{W} * H && nrd_exact == size_t{W} * H && z_zero == size_t{W} * H;
}

struct IdentityRun {
  std::vector<uint64_t> hashes;  // each request's output
  size_t evaluated = 0;
  std::vector<std::string> sizes;  // the probe lines' "<api> motion copy's corners of W x H", in order
};

constexpr uint32_t IDENTITY_REQUESTS = 10;  // DLSS's 6, then Ray Reconstruction's 4
constexpr std::array<uint32_t, 2> IDENTITY_CHANGED = {3, 8};
// Outside the Ultra Performance rect, a depth nearer than any inside it ([0.25, 0.5): DepthAt; no DepthInverted, 0 near).
constexpr Edge IDENTITY_EDGE = {.depth = 0.0625f, .x = 1280, .y = 720};

// identity: a fresh helper's run of the same requests at Ultra Performance, each one's output hashed. `whole`:
// RENODX_TW_TEST_MOTION_FULL_COPY=1 (the copies over the whole texture); `changed`: IDENTITY_CHANGED's motion another seed;
// `edge`: the depth at the rect's edge.
IdentityRun Identity(Gpu* gpu, DXGI_FORMAT motion_share, bool whole, bool changed, const Edge& edge) {
  SetEnvironmentVariableW(L"RENODX_TW_TEST_MOTION_FULL_COPY", whole ? L"1" : nullptr);
  const aa::internal::MotionFormats formats = aa::internal::MotionFormatsFor({.method = aa::Method::DLAA, .motion_format = DXGI_FORMAT_R32G32_FLOAT});
  const bridge_api::PrepareOptions options = {.motion_format = formats.upscaler, .depth_format = formats.depth};
  IdentityRun run;
  for (uint32_t frame = 0; frame < IDENTITY_REQUESTS; ++frame) {
    const bool reconstruct = frame >= 6;
    if ((frame == 0 || frame == 6) && (!PrepareSet(gpu, options, reconstruct, motion_share, formats.depth) || !HelperReady())) break;
    const bool changes = changed && std::ranges::find(IDENTITY_CHANGED, frame) != IDENTITY_CHANGED.end();
    run.evaluated += Request(gpu, SIZE_ULTRA, 500 + frame + (changes ? 1000 : 0), frame == 0 || frame == 6, reconstruct, frame, nullptr, edge) ? 1 : 0;
    run.hashes.push_back(ReadOutput(gpu).hash);
  }
  EndHelper();
  static const std::regex PROBE_SIZE(R"((D3D1[12]) motion copy's corners of (\d+ x \d+))");
  const std::string log = HelperLog();
  for (auto match = std::sregex_iterator(log.begin(), log.end(), PROBE_SIZE); match != std::sregex_iterator(); ++match) {
    run.sizes.push_back(std::format("{} {}", (*match)[1].str(), (*match)[2].str()));
  }
  std::printf("  run (%s%s, depth %.4f from column %u / row %u): %zu of %u evaluated; output hashes:",
              whole ? "whole-texture copy" : "render-rect copy", changed ? ", motion changed at requests 3 and 8" : "", edge.depth, edge.x,
              edge.y, run.evaluated, IDENTITY_REQUESTS);
  for (const uint64_t hash : run.hashes) std::printf(" %016llX", static_cast<unsigned long long>(hash));
  std::printf("\n");
  return run;
}

// direct, directtime: one reader at one size with one preset.
struct DirectCell {
  Size size;
  bool reconstruct = false;
  uint32_t preset = 0;
  const char* name = "";
};
constexpr uint32_t RR_DEFAULT = 0;
constexpr uint32_t RR_F = 6;  // NVSDK_NGX_RayReconstruction_Hint_Render_Preset_F
constexpr uint32_t PRESET_K = twattila::upscaler_feed::PRESET_K;
constexpr uint32_t PRESET_L = twattila::upscaler_feed::PRESET_L;
constexpr uint32_t PRESET_M = twattila::upscaler_feed::PRESET_M;

// How a run hands the motion over.
struct DirectForm {
  const char* name = "";
  DXGI_FORMAT motion_format = DXGI_FORMAT_R32G32_FLOAT;  // PrepareOptions'
  DXGI_FORMAT share = DXGI_FORMAT_R32G32B32A32_FLOAT;
  DXGI_FORMAT read = DXGI_FORMAT_R32G32_FLOAT;  // what the helper's creation lines must name
  bool direct = false;
  float z = 0.f;  // from each cell's second request on
  float w = 0.f;
  float shift = 0.f;
};
constexpr DirectForm COPY_FORM = {.name = "copy"};
constexpr DirectForm DIRECT_FORM = {.name = "direct", .read = DXGI_FORMAT_R32G32B32A32_FLOAT, .direct = true, .z = 3.25f};

struct DirectRun {
  std::vector<std::vector<uint64_t>> hashes;  // each cell's outputs
  std::string log;                            // the helper's
};

// A fresh helper's run of `requests` requests a cell; `outputs`: each one's output hashed (the timing run reads none).
DirectRun Direct(Gpu* gpu, const std::vector<DirectCell>& cells, const DirectForm& form, uint32_t requests, bool outputs) {
  SetEnvironmentVariableW(L"RENODX_TW_TEST_MOTION_DIRECT", form.direct ? L"1" : nullptr);
  const bridge_api::PrepareOptions options = {.motion_format = form.motion_format, .depth_format = DXGI_FORMAT_R32_FLOAT};
  DirectRun run;
  size_t evaluated = 0;
  size_t refused = 0;
  std::optional<bool> prepared;
  for (const DirectCell& cell : cells) {
    if (prepared != cell.reconstruct) {
      if (!PrepareSet(gpu, options, cell.reconstruct, form.share, options.depth_format) || !HelperReady()) {
        std::printf("  %s: no set: %s\n", cell.name, bridge_api::bridge.status.c_str());
        break;
      }
      prepared = cell.reconstruct;
    }
    auto& hashes = run.hashes.emplace_back();
    for (uint32_t index = 0; index < requests; ++index) {
      gpu->motion_extra = {(index == 0 && form.w == 0.f ? 0.f : form.z), form.w, form.shift, 0.f};
      if (Request(gpu, cell.size, 500 + index, index == 0, cell.reconstruct, index, nullptr, {}, cell.preset)) {
        ++evaluated;
      } else if (index == 0) {
        std::printf("  %s: not evaluated: %s\n", cell.name, bridge_api::bridge.status.c_str());
      }
      refused += (cell.reconstruct && bridge_api::bridge.shared->rr_refused != 0) ? 1 : 0;
      if (outputs) hashes.push_back(ReadOutput(gpu).hash);
    }
  }
  EndHelper();
  run.log = HelperLog();
  const std::string wanted = std::format("inputs: motion DXGI_FORMAT_{}, depth", FormatName(form.read));
  const size_t created = HelperLines(run.log, wanted).size();
  std::printf("  run %s: %zu of %zu evaluated, %zu refused, %zu features created with %s motion, %zu copy lines\n", form.name, evaluated,
              cells.size() * requests, refused, created, FormatName(form.read), CopyLines(run.log).size());
  Check(evaluated == cells.size() * requests && refused == 0, std::format("run {}: every request evaluated, none refused", form.name).c_str());
  Check(created == cells.size() && HelperLines(run.log, "inputs: motion ").size() == cells.size()
            && CopyLines(run.log).empty() == (form.direct || form.share == form.read),
        std::format("run {}: every feature created for {} motion, a copy only where one is wanted", form.name, FormatName(form.read)).c_str());
  // Each cell's preset as the creation lines name it, in order (DescribeNgxMode).
  const std::vector<std::string> presets = HelperLines(run.log, "; preset ");
  bool named = presets.size() == cells.size();
  for (size_t index = 0; named && index < cells.size(); ++index) {
    const std::string preset = (cells[index].preset == 0 ? std::string("NVIDIA default") : std::string(1, static_cast<char>('A' + cells[index].preset - 1)));
    named = presets[index].starts_with("; preset " + preset + ";");
  }
  Check(named, std::format("run {}: every feature created with its cell's preset", form.name).c_str());
  return run;
}

// `run`'s outputs bit for bit `reference`'s, cell by cell.
void CheckSame(const std::vector<DirectCell>& cells, const DirectRun& reference, const DirectRun& run, const char* what) {
  for (size_t index = 0; index < cells.size(); ++index) {
    const bool there = index < reference.hashes.size() && index < run.hashes.size() && !run.hashes[index].empty();
    Check(there && run.hashes[index] == reference.hashes[index], std::format("{}: {}", what, cells[index].name).c_str());
  }
}

void CheckDirect(Gpu* gpu) {
  const std::vector<DirectCell> cells = {
      {.size = SIZE_DLAA, .preset = PRESET_L, .name = "DLSS preset L at DLAA"},
      {.size = SIZE_QUALITY, .preset = PRESET_L, .name = "DLSS preset L at Quality"},
      {.size = SIZE_ULTRA, .preset = PRESET_L, .name = "DLSS preset L at Ultra Performance"},
      {.size = SIZE_DLAA, .preset = PRESET_K, .name = "DLSS preset K at DLAA"},
      {.size = SIZE_QUALITY, .preset = PRESET_M, .name = "DLSS preset M at Quality"},
      {.size = SIZE_DLAA, .reconstruct = true, .preset = RR_DEFAULT, .name = "Ray Reconstruction Default at DLAA"},
      {.size = SIZE_QUALITY, .reconstruct = true, .preset = RR_DEFAULT, .name = "Ray Reconstruction Default at Quality"},
      {.size = SIZE_ULTRA, .reconstruct = true, .preset = RR_DEFAULT, .name = "Ray Reconstruction Default at Ultra Performance"},
      {.size = SIZE_DLAA, .reconstruct = true, .preset = RR_F, .name = "Ray Reconstruction F at DLAA"},
      {.size = SIZE_QUALITY, .reconstruct = true, .preset = RR_F, .name = "Ray Reconstruction F at Quality"},
      {.size = SIZE_ULTRA, .reconstruct = true, .preset = RR_F, .name = "Ray Reconstruction F at Ultra Performance"},
  };
  const auto at = [&](const Size& size) {
    std::vector<DirectCell> found;
    std::ranges::copy_if(cells, std::back_inserter(found), [&](const DirectCell& cell) { return cell.size.width == size.width; });
    return found;
  };
  constexpr uint32_t REQUESTS = 3;
  const auto run = [&](const std::vector<DirectCell>& of, const DirectForm& form) { return Direct(gpu, of, form, REQUESTS, true); };
  const DirectRun copy = run(cells, COPY_FORM);
  // No bar: NVIDIA's Default can be F [NV: nvsdk_ngx_defs_dlssd.h:44 "Default model RR2"].
  for (size_t index = 5; index < 8 && copy.hashes.size() == cells.size(); ++index) {
    std::printf("REPORT: %s and F: %s output\n", cells[index].name, (copy.hashes[index] == copy.hashes[index + 3] ? "the same" : "different"));
  }
  // The controls first: without them nothing below says anything.
  std::vector<DirectCell> ultra = at(SIZE_ULTRA);
  ultra.insert(ultra.begin() + 1, {cells[3], cells[4]});  // K and M run at one size each
  const DirectRun ultra_copy = run(ultra, COPY_FORM);
  const DirectRun ultra_again = run(ultra, {.name = "copy again"});
  CheckSame(ultra, ultra_copy, ultra_again, "CONTROL: the same run twice, the same bits");
  const DirectRun ultra_shifted = run(ultra, {.name = "copy, motion 1 / 64 pixel further", .shift = 1.f / 64.f});
  for (size_t index = 0; index < ultra.size(); ++index) {
    Check(index < ultra_shifted.hashes.size() && index < ultra_copy.hashes.size() && ultra_shifted.hashes[index].back() != ultra_copy.hashes[index].back(),
          std::format("CONTROL: a motion 1 / 64 pixel further changes the output: {}", ultra[index].name).c_str());
  }
  Check(copy.hashes.size() == cells.size() && copy.hashes[0] != copy.hashes[3] && copy.hashes[1] != copy.hashes[4],
        "CONTROL: presets L and K at DLAA, L and M at Quality give different outputs");
  CheckSame(cells, copy, run(cells, DIRECT_FORM), "D1 the share itself, the copy's bits");
  DirectForm large = DIRECT_FORM;
  large.name = "direct, 1e9 in z and w";
  large.z = 1e9f;
  large.w = 1e9f;
  CheckSame(cells, copy, run(cells, large), "D2 1e9 in z and w, the copy's bits");
  // The 16-bit pair: 1e9 is infinity there.
  const std::vector<DirectCell> quality = at(SIZE_QUALITY);
  const DirectRun narrow = run(quality, {.name = "R16G16_FLOAT share", .motion_format = DXGI_FORMAT_R16G16_FLOAT, .share = DXGI_FORMAT_R16G16_FLOAT, .read = DXGI_FORMAT_R16G16_FLOAT});
  DirectForm wide = {.name = "R16G16B16A16_FLOAT share", .motion_format = DXGI_FORMAT_R16G16B16A16_FLOAT, .share = DXGI_FORMAT_R16G16B16A16_FLOAT,
                     .read = DXGI_FORMAT_R16G16B16A16_FLOAT, .direct = true, .z = 3.25f};
  CheckSame(quality, narrow, run(quality, wide), "D1 16-bit: four channels, two channels' bits");
  wide.name = "R16G16B16A16_FLOAT share, infinity in z and w";
  wide.z = 1e9f;
  wide.w = 1e9f;
  CheckSame(quality, narrow, run(quality, wide), "D2 16-bit: infinity in z and w, two channels' bits");
}

void TimeDirect(Gpu* gpu) {
  const std::vector<DirectCell> cells = {
      {.size = SIZE_DLAA, .preset = PRESET_L, .name = "DLSS preset L at DLAA"},
      {.size = SIZE_QUALITY, .preset = PRESET_L, .name = "DLSS preset L at Quality"},
      {.size = SIZE_DLAA, .preset = PRESET_K, .name = "DLSS preset K at DLAA"},
      {.size = SIZE_QUALITY, .preset = PRESET_M, .name = "DLSS preset M at Quality"},
      {.size = SIZE_DLAA, .reconstruct = true, .preset = RR_DEFAULT, .name = "Ray Reconstruction Default at DLAA"},
      {.size = SIZE_QUALITY, .reconstruct = true, .preset = RR_DEFAULT, .name = "Ray Reconstruction Default at Quality"},
      {.size = SIZE_DLAA, .reconstruct = true, .preset = RR_F, .name = "Ray Reconstruction F at DLAA"},
      {.size = SIZE_QUALITY, .reconstruct = true, .preset = RR_F, .name = "Ray Reconstruction F at Quality"},
  };
  constexpr uint32_t REQUESTS = 72;
  constexpr size_t SETTLE = 8;
  constexpr std::array<bool, 8> TURNS = {false, true, true, false, false, true, true, false};
  std::array<std::vector<std::vector<double>>, 2> times;  // [direct][cell]: each run's median
  for (auto& form : times) form.resize(cells.size());
  std::array<double, 2> copy_ms = {};  // DLSS's copy at DLAA and at Quality, the median of its runs' medians below
  std::array<std::vector<double>, 2> copies;
  const auto median = [](std::vector<double> values) {
    if (values.empty()) return 0.;
    std::ranges::sort(values);
    return values[values.size() / 2];
  };
  static const std::regex TIME(R"(inputs: motion |timing: (?:evaluation|Ray Reconstruction).*GPU ([0-9.]+) ms)");
  for (const bool direct : TURNS) {
    // Before the copy's own time below: its PrepareSet starts this turn's helper, which reads the switch from here.
    SetEnvironmentVariableW(L"RENODX_TW_TEST_MOTION_DIRECT", direct ? L"1" : nullptr);
    if (!direct) {
      const bridge_api::PrepareOptions options = {.motion_format = DXGI_FORMAT_R32G32_FLOAT, .depth_format = DXGI_FORMAT_R32_FLOAT};
      if (PrepareSet(gpu, options, false, DXGI_FORMAT_R32G32B32A32_FLOAT, DXGI_FORMAT_R32_FLOAT) && HelperReady()) {
        helper::MotionXy11 copy;
        copy.Open(gpu->device.Get(), bridge_api::bridge.motion.texture.Get());
        for (size_t index = 0; index < 2; ++index) {
          const Size& size = (index == 0 ? SIZE_DLAA : SIZE_QUALITY);
          gpu->Timed11([&] { copy.Record(gpu->context.Get(), size.width, size.height); });
          copies[index].push_back(gpu->Timed11([&] { copy.Record(gpu->context.Get(), size.width, size.height); }).median_ms);
        }
      }
    }
    const DirectRun run = Direct(gpu, cells, (direct ? DIRECT_FORM : COPY_FORM), REQUESTS, false);
    // The log in order: a feature's creation line starts the next cell.
    std::vector<std::vector<double>> found;
    for (auto match = std::sregex_iterator(run.log.begin(), run.log.end(), TIME); match != std::sregex_iterator(); ++match) {
      if (!(*match)[1].matched) {
        found.emplace_back();
      } else if (!found.empty()) {
        found.back().push_back(std::stod((*match)[1].str()));
      }
    }
    bool whole = found.size() == cells.size();
    for (size_t index = 0; whole && index < cells.size(); ++index) {
      whole = found[index].size() + 1 >= REQUESTS;
      if (whole) times[direct ? 1 : 0][index].push_back(median({found[index].begin() + SETTLE, found[index].end()}));
    }
    Check(whole, "every cell timed (a helper built with RENODX_TW_TEST_DLSS_TIMING)");
  }
  for (size_t index = 0; index < 2; ++index) copy_ms[index] = median(copies[index]);
  std::printf("DLSS's copy on D3D11: %.4f ms at DLAA, %.4f ms at Quality\n", copy_ms[0], copy_ms[1]);
  for (size_t index = 0; index < cells.size(); ++index) {
    const DirectCell& cell = cells[index];
    if (times[0][index].size() != 4 || times[1][index].size() != 4) continue;
    const double added = (cell.reconstruct ? 0. : copy_ms[cell.size.width == SIZE_DLAA.width ? 0 : 1]);
    double noise = 0.;
    std::array<double, 2> middle = {};
    for (size_t form = 0; form < 2; ++form) {
      auto values = times[form][index];
      std::ranges::sort(values);
      noise = std::max(noise, values.back() - values.front());
      middle[form] = ((values[1] + values[2]) * 0.5) + (form == 0 ? added : 0.);
    }
    const double difference = middle[1] - middle[0];
    const char* verdict = "no slower beyond the noise";
    if (difference > noise) {
      verdict = "SLOWER: this reader keeps its copy";
    } else if (difference < -noise) {
      verdict = "faster";
    } else if (noise > copy_ms[cell.size.width == SIZE_DLAA.width ? 0 : 1]) {
      verdict = "UNDECIDED (noise above the copy's own time): this reader keeps its copy";
    }
    std::printf("%s: copy and evaluation %.4f ms, direct %.4f ms, difference %+.4f ms, noise %.4f ms: %s\n", cell.name, middle[0], middle[1], difference,
                noise, verdict);
  }
}

// A camera of 1 m to 10 km, 90 degrees high, for FSR.
constexpr std::array<float, 16> FSR_VIEW_TO_CLIP = {1.f / 1.7777778f, 0, 0, 0, 0, 1.f, 0, 0, 0, 0, 10000.f / 9999.f, 1.f, 0, 0, -10000.f / 9999.f, 0};

// A texture's texels out of the mapped copy, `bytes` each, row after row.
std::vector<uint8_t> Texels(Gpu* gpu, ID3D11Texture2D* texture, UINT bytes) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  desc.MiscFlags = 0;
  ComPtr<ID3D11Texture2D> staging;
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(gpu->device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()))) return {};
  gpu->context->CopyResource(staging.Get(), texture);
  if (FAILED(gpu->context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return {};
  std::vector<uint8_t> texels(size_t{desc.Width} * desc.Height * bytes);
  for (UINT y = 0; y < desc.Height; ++y) {
    std::memcpy(texels.data() + (size_t{y} * desc.Width * bytes), static_cast<const uint8_t*>(mapped.pData) + (size_t{y} * mapped.RowPitch), size_t{desc.Width} * bytes);
  }
  gpu->context->Unmap(staging.Get(), 0);
  return texels;
}

// Both masks: `composition` and `reactive` in the square 0.25-0.5 of the picture, 0 beside it.
constexpr D3D11_BOX MASK_SQUARE = {.left = W / 4, .top = H / 4, .front = 0, .right = W / 2, .bottom = H / 2, .back = 1};
void WriteSquare(Gpu* gpu, float composition, float reactive) {
  auto& masks = bridge_api::bridge.fsr_masks;
  constexpr std::array<float, 4> NONE = {};
  for (const auto& [mask, value] : {std::pair{bridge_api::FSR_MASK_COMPOSITION, composition}, std::pair{bridge_api::FSR_MASK_REACTIVE, reactive}}) {
    gpu->context->ClearUnorderedAccessViewFloat(masks[mask].uav.Get(), NONE.data());
    const std::vector<uint8_t> square(size_t{MASK_SQUARE.right - MASK_SQUARE.left} * (MASK_SQUARE.bottom - MASK_SQUARE.top),
                                      static_cast<uint8_t>(std::lround(value * 255.f)));
    gpu->context->UpdateSubresource(masks[mask].texture.Get(), 0, &MASK_SQUARE, square.data(), MASK_SQUARE.right - MASK_SQUARE.left, 0);
  }
}

// One FSR evaluation of what the shared textures hold, the game's GPU done with it.
bool EvaluateFsr(Gpu* gpu, bool reset, bool masks_written) {
  const bool evaluated = bridge_api::Evaluate(gpu->context.Get(), W, H, 0.f, 0.f, reset, 0, nullptr, &FSR_VIEW_TO_CLIP, {.fsr_masks_written = masks_written});
  return gpu->Finish() && evaluated;
}

// FSR running and what it says it takes known, within 300 s.
bool FsrStarted(Gpu* gpu) {
  uint32_t in_a_row = 0;
  for (const ULONGLONG until = GetTickCount64() + 300000; in_a_row < 4 && GetTickCount64() < until;) {
    in_a_row = EvaluateFsr(gpu, true, false) ? in_a_row + 1 : 0;
  }
  return in_a_row == 4;
}

void CheckMasks(Gpu* gpu) {
  auto& bridge = bridge_api::bridge;
  constexpr std::array<float, 4> GREY = {0.5f, 0.5f, 0.5f, 1.f};
  constexpr std::array<float, 4> STILL = {};
  bridge_api::BeforeSharedWrites(gpu->context.Get());
  gpu->context->ClearUnorderedAccessViewFloat(bridge.color.uav.Get(), GREY.data());
  gpu->context->ClearUnorderedAccessViewFloat(bridge.depth.uav.Get(), GREY.data());
  gpu->context->ClearUnorderedAccessViewFloat(bridge.motion.uav.Get(), STILL.data());
  Check(FsrStarted(gpu), "FSR runs");
  const uint32_t inputs = bridge.shared->fsr_inputs;
  std::printf("  the helper says FSR takes 0x%X; status: %s\n", inputs, bridge.status.c_str());
  Check((inputs & bridge_api::FSR_INPUT_REACTIVE) != 0 && (inputs & bridge_api::FSR_INPUT_COMPOSITION) != 0, "FSR takes both masks");
  struct Shown {
    std::array<float, 2> reactive = {};  // in the square, beside it
    std::array<float, 2> composition = {};
  };
  const auto shown = [&](float composition, float reactive, bool written) {
    bridge_api::BeforeSharedWrites(gpu->context.Get());
    WriteSquare(gpu, composition, reactive);
    for (uint32_t frame = 0; frame < 12; ++frame) EvaluateFsr(gpu, frame == 0, written);
    const std::vector<uint8_t> output = Texels(gpu, bridge.output.texture.Get(), 8);
    const auto green = [&](UINT column, float u, float v) {  // a place in the grid's bottom row
      const size_t x = (column * (W / 3)) + static_cast<size_t>(u * (W / 3));
      const size_t y = (2 * (H / 3)) + static_cast<size_t>(v * (H / 3));
      DirectX::PackedVector::HALF value = 0;
      std::memcpy(&value, output.data() + (((y * W) + x) * 8) + 2, 2);
      return DirectX::PackedVector::XMConvertHalfToFloat(value);
    };
    Shown result;
    if (output.empty()) return result;
    result.reactive = {green(1, 0.375f, 0.375f), green(1, 0.75f, 0.75f)};
    result.composition = {green(2, 0.375f, 0.375f), green(2, 0.75f, 0.75f)};
    std::printf("  composition %.2f, reactive %.2f, written %d: bottom middle %.4f in the square, %.4f beside; bottom right %.4f, %.4f\n", composition,
                reactive, written, result.reactive[0], result.reactive[1], result.composition[0], result.composition[1]);
    return result;
  };
  const auto right = [](const Shown& view) {
    return std::abs(view.composition[0] - 0.8f) <= 0.02f && view.composition[1] <= 0.02f && view.reactive[0] >= 0.38f && view.reactive[1] <= 0.02f;
  };
  Check(right(shown(0.8f, 0.4f, true)), "both masks arrive where FSR reads them");
  Check(!right(shown(0.4f, 0.8f, true)), "CONTROL: the two masks swapped are told");
  const Shown unwritten = shown(0.8f, 0.4f, false);
  Check(unwritten.composition[0] <= 0.02f && unwritten.reactive[0] <= 0.02f, "CONTROL: not written this frame, FSR gets none");
}

// A puff (cover 0.6, 400 pixels wide) crossing a still ground 16 pixels a frame, its motion the ground's, as the game's particles have
// none: the mean error to the exact picture where it was within the last 8 frames and is not any more, and under it.
void ReportPuff(Gpu* gpu) {
  auto& bridge = bridge_api::bridge;
  constexpr std::array<float, 4> FAR_AWAY = {0.95f, 0.f, 0.f, 0.f};
  constexpr std::array<float, 4> STILL = {};
  bridge_api::BeforeSharedWrites(gpu->context.Get());
  gpu->context->ClearUnorderedAccessViewFloat(bridge.depth.uav.Get(), FAR_AWAY.data());
  gpu->context->ClearUnorderedAccessViewFloat(bridge.motion.uav.Get(), STILL.data());
  Check(FsrStarted(gpu), "FSR runs");
  constexpr UINT RADIUS = 200;
  constexpr UINT STEP = 16;
  constexpr uint32_t FRAMES = 40;
  constexpr float COVER = 0.6f;
  const auto centre = [](uint32_t frame) { return 1200 + (frame * STEP); };
  const auto inside = [&](UINT x, UINT y, uint32_t frame) {
    const float dx = static_cast<float>(x) - static_cast<float>(centre(frame));
    const float dy = static_cast<float>(y) - 1080.f;
    return (dx * dx) + (dy * dy) < float(RADIUS * RADIUS);
  };
  // A ground of soft 24-pixel patches, its light 0.3 to 1.1 of `light`.
  const auto ground = [](UINT x, UINT y, float light) { return light * (0.7f + (0.4f * std::sin(float(x) * 0.26f) * std::sin(float(y) * 0.26f))); };
  for (const auto& [name, light, smoke] : {std::tuple{"day, dark smoke", 1.f, 0.1f}, std::tuple{"day, bright smoke", 1.f, 2.f},
                                           std::tuple{"night, dark smoke", 0.02f, 0.001f}, std::tuple{"night, lit smoke", 0.02f, 0.2f}}) {
    std::array<std::array<double, 2>, 2> errors = {};
    std::vector<DirectX::PackedVector::HALF> bare(size_t{W} * H * 4);
    for (size_t at = 0; at < size_t{W} * H; ++at) {
      std::fill_n(bare.data() + (at * 4), 3, DirectX::PackedVector::XMConvertFloatToHalf(ground(static_cast<UINT>(at % W), static_cast<UINT>(at / W), light)));
      bare[(at * 4) + 3] = 0x3C00;
    }
    for (const bool masks : {false, true}) {
      for (uint32_t frame = 0; frame < FRAMES; ++frame) {
        std::vector<DirectX::PackedVector::HALF> colour = bare;
        std::vector<uint8_t> composition(size_t{W} * H);
        std::vector<uint8_t> reactive(size_t{W} * H);
        for (UINT y = 1080 - RADIUS; y < 1080 + RADIUS; ++y) {
          for (UINT x = centre(frame) - RADIUS; x < centre(frame) + RADIUS; ++x) {
            if (!inside(x, y, frame)) continue;
            const size_t at = (size_t{y} * W) + x;
            std::fill_n(colour.data() + (at * 4), 3,
                        DirectX::PackedVector::XMConvertFloatToHalf((ground(x, y, light) * (1.f - COVER)) + (smoke * COVER)));
            composition[at] = 153;  // the cover, and half of it
            reactive[at] = 77;
          }
        }
        bridge_api::BeforeSharedWrites(gpu->context.Get());
        gpu->context->UpdateSubresource(bridge.color.texture.Get(), 0, nullptr, colour.data(), W * 8, 0);
        gpu->context->UpdateSubresource(bridge.fsr_masks[bridge_api::FSR_MASK_COMPOSITION].texture.Get(), 0, nullptr, composition.data(), W, 0);
        gpu->context->UpdateSubresource(bridge.fsr_masks[bridge_api::FSR_MASK_REACTIVE].texture.Get(), 0, nullptr, reactive.data(), W, 0);
        EvaluateFsr(gpu, frame == 0, masks);
        if (frame + 1 != FRAMES) continue;
        const std::vector<uint8_t> output = Texels(gpu, bridge.output.texture.Get(), 8);
        std::array<double, 2> sums = {};
        std::array<size_t, 2> counts = {};
        for (UINT y = 1080 - RADIUS; !output.empty() && y < 1080 + RADIUS; ++y) {
          for (UINT x = centre(0); x < centre(frame) + RADIUS; ++x) {
            const bool now = inside(x, y, frame);
            if (!now && !inside(x, y, frame - 8)) continue;
            const size_t at = (size_t{y} * W) + x;
            DirectX::PackedVector::HALF value = 0;
            std::memcpy(&value, output.data() + (at * 8), 2);
            sums[now ? 1 : 0] += std::abs(double{DirectX::PackedVector::XMConvertHalfToFloat(value)} - double{DirectX::PackedVector::XMConvertHalfToFloat(colour[at * 4])});
            ++counts[now ? 1 : 0];
          }
        }
        for (size_t place = 0; place < 2; ++place) errors[masks ? 1 : 0][place] = sums[place] / static_cast<double>(std::max<size_t>(counts[place], 1)) / light;
      }
    }
    std::printf("  REPORT %s: behind the puff (left within 8 frames) the error is %.4f of the ground's light without masks, %.4f with; under it %.4f, %.4f\n", name,
                errors[0][0], errors[1][0], errors[0][1], errors[1][1]);
  }
}

}  // namespace

int main(int argc, char** argv) {
  const std::string arm = (argc > 1) ? argv[1] : "";
  const bool direct_arm = arm == "direct" || arm == "directtime";
  const bool masks_arm = arm == "masks" || arm == "puff";
  if (arm == "masks") SetEnvironmentVariableW(L"RENODX_TW_FSR_DEBUG_VIEW", L"1");
  if (arm != "32" && arm != "16" && arm != "switch" && arm != "nohost" && arm != "fsr" && arm != "identity" && !masks_arm && !direct_arm) {
    std::fputs("usage: motion_precision.exe 32 | 16 | switch | nohost | fsr | identity | masks | puff | direct | directtime\n", stderr);
    return 2;
  }
  // This process's copies (TestCopies) neither probe nor copy the whole texture: their switches read here, before the
  // helper's are set (the helper reads its own at its start, from this process's environment).
  helper::internal::MotionProbe();
  helper::internal::MotionFullCopy();
  if (arm == "switch") SetEnvironmentVariableW(L"RENODX_TW_DLSS_INPUTS_16BIT", L"1");
  if (arm == "32" || arm == "identity") SetEnvironmentVariableW(L"RENODX_TW_TEST_MOTION_PROBE", L"1");
  SetEnvironmentVariableW(L"RENODX_TW_TEST_RR_FRAME_MS", L"16.6667");  // equal runs: equal frame times (rr_d3d12.hpp)
  reshade::internal::get_reshade_module_handle(GetModuleHandleW(nullptr));
  Gpu gpu;
  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  const D3D11_BUFFER_DESC frame_desc = {.ByteWidth = 32, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const std::array<D3D_SHADER_MACRO, 2> four_channels = {{{"FOUR_CHANNELS", "1"}, {nullptr, nullptr}}};
  if (!adapter
      || FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, gpu.device.GetAddressOf(),
                                  nullptr, gpu.context.GetAddressOf()))
      || FAILED(gpu.context.As(&gpu.context4))
      || FAILED(D3DCompile(PATTERN_HLSL, sizeof(PATTERN_HLSL) - 1, "pattern", (direct_arm ? four_channels.data() : nullptr), nullptr, "main", "cs_5_0", 0, 0, code.GetAddressOf(),
                           errors.GetAddressOf()))
      || FAILED(gpu.device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, gpu.pattern.GetAddressOf()))
      || FAILED(gpu.device->CreateBuffer(&frame_desc, nullptr, gpu.frame.GetAddressOf()))
      || FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(gpu.device12.GetAddressOf())))) {
    std::printf("FAIL setup: devices or the pattern shader (%s)\n", errors ? static_cast<const char*>(errors->GetBufferPointer()) : "");
    return 1;
  }
  ComPtr<ID3D11Device5> device5;
  const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
  if (FAILED(gpu.device.As(&device5)) || FAILED(device5->CreateFence(0, D3D11_FENCE_FLAG_NONE, IID_PPV_ARGS(gpu.tail.GetAddressOf())))
      || FAILED(gpu.device12->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(gpu.queue.GetAddressOf())))
      || FAILED(gpu.device12->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(gpu.allocator.GetAddressOf())))
      || FAILED(gpu.device12->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, gpu.allocator.Get(), nullptr,
                                                IID_PPV_ARGS(gpu.list.GetAddressOf())))
      || FAILED(gpu.list->Close()) || FAILED(gpu.device12->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(gpu.fence12.GetAddressOf())))) {
    std::printf("FAIL setup: fences or the D3D12 queue\n");
    return 1;
  }
  auto& bridge = bridge_api::bridge;
  bridge_api::first_answer_ms = 300000;  // a harness's: the first answer waits for the helper's warm-ahead

  // The row's 32-bit share as Prepare picks it: R32G32_FLOAT where this GPU's D3D11 shares it by NT handle, else
  // R32G32B32A32_FLOAT (the helper copies its xy), else R16G16_FLOAT (the upscaler gets that).
  const auto shareable = [&gpu](DXGI_FORMAT format) {
    D3D11_FEATURE_DATA_FORMAT_SUPPORT2 support = {.InFormat = format};
    return SUCCEEDED(gpu.device->CheckFeatureSupport(D3D11_FEATURE_FORMAT_SUPPORT2, &support, sizeof(support)))
           && (support.OutFormatSupport2 & D3D11_FORMAT_SUPPORT2_SHAREABLE) != 0;
  };
  DXGI_FORMAT wide_share = DXGI_FORMAT_R16G16_FLOAT;
  if (shareable(DXGI_FORMAT_R32G32_FLOAT)) {
    wide_share = DXGI_FORMAT_R32G32_FLOAT;
  } else if (shareable(DXGI_FORMAT_R32G32B32A32_FLOAT)) {
    wide_share = DXGI_FORMAT_R32G32B32A32_FLOAT;
  }

  if (arm == "identity") {
    // 4. The same requests on four fresh helpers.
    if (wide_share != DXGI_FORMAT_R32G32B32A32_FLOAT) {
      std::printf("arm identity: no R32G32B32A32_FLOAT share on this GPU (%s): no copy to compare\n", FormatName(wide_share));
      return 0;
    }
    const IdentityRun whole = Identity(&gpu, wide_share, true, false, IDENTITY_EDGE);
    const IdentityRun rect = Identity(&gpu, wide_share, false, false, IDENTITY_EDGE);
    const IdentityRun again = Identity(&gpu, wide_share, false, false, IDENTITY_EDGE);
    const IdentityRun changed = Identity(&gpu, wide_share, false, true, IDENTITY_EDGE);
    const IdentityRun inside = Identity(&gpu, wide_share, false, false, {.depth = IDENTITY_EDGE.depth, .x = IDENTITY_EDGE.x - 10, .y = IDENTITY_EDGE.y});
    Check(whole.evaluated == IDENTITY_REQUESTS && rect.evaluated == IDENTITY_REQUESTS && again.evaluated == IDENTITY_REQUESTS
              && changed.evaluated == IDENTITY_REQUESTS && inside.evaluated == IDENTITY_REQUESTS,
          "every run: each request evaluated");
    const auto all_sized = [](const IdentityRun& run, std::string_view size) {
      return !run.sizes.empty() && std::ranges::all_of(run.sizes, [size](const std::string& line) { return line.ends_with(size); });
    };
    std::printf("  probe lines: whole-texture run %zu, render-rect run %zu\n", whole.sizes.size(), rect.sizes.size());
    Check(all_sized(whole, "3840 x 2160") && std::ranges::any_of(whole.sizes, [](const std::string& line) { return line.starts_with("D3D12"); }),
          "the whole-texture run's copies (DLSS's, Ray Reconstruction's) were 3840 x 2160");
    Check(all_sized(rect, "1280 x 720") && std::ranges::any_of(rect.sizes, [](const std::string& line) { return line.starts_with("D3D12"); }),
          "the render-rect run's copies were 1280 x 720");
    Check(again.hashes == rect.hashes, "CONTROL: the same requests on a fresh helper give the same output bit for bit (deterministic)");
    bool follows = changed.hashes.size() == IDENTITY_REQUESTS && rect.hashes.size() == IDENTITY_REQUESTS;
    for (uint32_t frame = 0; follows && frame < IDENTITY_REQUESTS; ++frame) {
      const bool expect_same = frame < IDENTITY_CHANGED[0] || (frame >= 6 && frame < IDENTITY_CHANGED[1]);
      const bool expect_different = std::ranges::find(IDENTITY_CHANGED, frame) != IDENTITY_CHANGED.end();
      follows = (!expect_same || changed.hashes[frame] == rect.hashes[frame]) && (!expect_different || changed.hashes[frame] != rect.hashes[frame]);
    }
    Check(follows, "CONTROL: another motion at requests 3 (DLSS) and 8 (Ray Reconstruction) changes their output, not the ones before");
    bool depth_read = inside.hashes.size() == IDENTITY_REQUESTS && rect.hashes.size() == IDENTITY_REQUESTS;
    for (uint32_t frame = 0; depth_read && frame < IDENTITY_REQUESTS; ++frame) {
      depth_read = (frame == 0 || frame == 6) || inside.hashes[frame] != rect.hashes[frame];
    }
    Check(depth_read, "CONTROL: the near depth reaching 10 columns into the rect changes every request's output after each reset");
    Check(whole.hashes == rect.hashes && whole.hashes.size() == IDENTITY_REQUESTS,
          "DLSS's and Ray Reconstruction's output the same bit for bit with the whole-texture and the render-rect copy");
    std::printf("%s: arm %s, %d failure(s)\n", failures == 0 ? "PASS" : "FAIL", arm.c_str(), failures);
    return failures == 0 ? 0 : 1;
  }

  if (direct_arm) {
    if (wide_share != DXGI_FORMAT_R32G32B32A32_FLOAT) {
      std::printf("arm %s: no R32G32B32A32_FLOAT share on this GPU (%s): nothing to hand over\n", arm.c_str(), FormatName(wide_share));
      return 0;
    }
    if (arm == "direct") {
      CheckDirect(&gpu);
    } else {
      TimeDirect(&gpu);
    }
    std::printf("%s: arm %s, %d failure(s)\n", failures == 0 ? "PASS" : "FAIL", arm.c_str(), failures);
    return failures == 0 ? 0 : 1;
  }

  if (masks_arm) {
    Check(PrepareSet(&gpu, {.fsr_masks = true}, false, DXGI_FORMAT_R16G16_FLOAT, DXGI_FORMAT_R32_FLOAT, bridge_api::UPSCALER_FSR)
              && bridge_api::bridge.fsr_masks[0].uav && bridge_api::bridge.fsr_masks[1].uav && HelperReady(),
          "the set with FSR's masks made, the real helper ready");
    if (failures == 0 && arm == "masks") {
      CheckMasks(&gpu);
    } else if (failures == 0) {
      ReportPuff(&gpu);
    }
    std::printf("%s: arm %s, %d failure(s)\n", failures == 0 ? "PASS" : "FAIL", arm.c_str(), failures);
    return failures == 0 ? 0 : 1;
  }

  // 1. The add-on's formats for the arm's settings.
  if (arm == "nohost" || arm == "fsr") CheckFormats(&gpu);
  aa::Settings settings = {.method = aa::Method::DLAA, .motion_format = DXGI_FORMAT_R32G32_FLOAT};
  if (arm == "16") settings.motion_format = DXGI_FORMAT_R16G16_FLOAT;
  if (arm == "nohost") settings.motion_format = DXGI_FORMAT_UNKNOWN;
  if (arm == "fsr") settings.method = aa::Method::FSR;
  const aa::internal::MotionFormats formats = aa::internal::MotionFormatsFor(settings);
  const bool wide = formats.upscaler == DXGI_FORMAT_R32G32_FLOAT;
  const DXGI_FORMAT share_format = wide ? wide_share : formats.upscaler;
  const DXGI_FORMAT motion_format = (share_format == DXGI_FORMAT_R16G16_FLOAT) ? DXGI_FORMAT_R16G16_FLOAT : DXGI_FORMAT_R32G32_FLOAT;
  const bool copied = share_format == DXGI_FORMAT_R32G32B32A32_FLOAT;
  const uint32_t upscaler = (arm == "fsr") ? bridge_api::UPSCALER_FSR : bridge_api::UPSCALER_DLSS;
  const bridge_api::PrepareOptions options = {.motion_format = formats.upscaler, .depth_format = formats.depth};
  std::printf("arm %s: in-draw %s, the upscaler's motion %s shared as %s (shareable by NT handle here: R32G32_FLOAT %s, R32G32B32A32_FLOAT %s), "
              "depth %s\n",
              arm.c_str(), FormatName(formats.drawn), FormatName(motion_format), FormatName(share_format),
              shareable(DXGI_FORMAT_R32G32_FLOAT) ? "yes" : "no", shareable(DXGI_FORMAT_R32G32B32A32_FLOAT) ? "yes" : "no",
              FormatName(formats.depth));
  if (arm == "switch") {
    Check(formats.drawn == DXGI_FORMAT_R32G32_FLOAT && formats.upscaler == DXGI_FORMAT_R16G16_FLOAT && formats.depth == DXGI_FORMAT_R16_FLOAT,
          "the test switch: the upscalers' motion R16G16_FLOAT and depth R16_FLOAT, the in-draw targets as the row says");
  }
  if (!PrepareSet(&gpu, options, false, share_format, formats.depth, upscaler)) {
    Check(false, "the set made in the arm's formats (motion's share, depth)");
    const std::unique_lock lock(log_mutex);
    for (const std::string& line : log_lines) std::printf("  log: %s\n", line.c_str());
    return 1;
  }
  Check(true, "the set made in the arm's formats (motion's share, depth)");
  Check(HelperReady(), "the real helper ready within 300 s");
  auto lines = FormatLines();
  const std::string shared_as = std::format("(shared as {})", FormatName(share_format));
  Check(lines.size() == 1 && lines[0][0] == FormatName(motion_format) && lines[0][1] == FormatName(formats.depth)
            && (lines[0][2].find(shared_as) != std::string::npos) == copied && (lines[0][2].find("(shared as") != std::string::npos) == copied
            && lines[0][2].find(arm == "fsr" ? "FSR inputs" : "DLSS inputs") != std::string::npos,
        "one inputs line, the batch's regex reads the upscaler's formats, the share named where it differs");
  Check(Said("shares neither R32G32_FLOAT") == ((wide && share_format == DXGI_FORMAT_R16G16_FLOAT) ? 1 : 0),
        "the fallback said once where it ran, else not");
  if (arm == "switch") Check(Said("RENODX_TW_DLSS_INPUTS_16BIT=1") == 1, "the test switch said once");

  // 2. What the helper reads.
  uint32_t seed = 1;
  WritePattern(&gpu, bridge.motion.uav.Get(), bridge.depth.uav.Get(), nullptr, seed);
  Check(gpu.Finish(), "the pattern written");
  Check(ReadsAsWritten(&gpu, bridge.motion.texture.Get(), share_format, true, seed, "motion"), "the helper reads the motion as written");
  Check(ReadsAsWritten(&gpu, bridge.depth.texture.Get(), formats.depth, false, seed, "depth"), "the helper reads the depth as written");
  // The add-on's side: its pass writes the motion straight into the share (no pass of its own); here a pass writing the
  // motion alone, for the share's write cost.
  bridge_api::BeforeSharedWrites(gpu.context.Get());
  gpu.context->CSSetShader(gpu.pattern.Get(), nullptr, 0);
  gpu.context->CSSetUnorderedAccessViews(0, 1, bridge.motion.uav.GetAddressOf(), nullptr);
  const Timing write = gpu.Timed11([&] { gpu.context->Dispatch(W / 8, H / 8, 1); });
  ID3D11UnorderedAccessView* const no_motion = nullptr;
  gpu.context->CSSetUnorderedAccessViews(0, 1, &no_motion, nullptr);
  std::printf("  add-on side: a pass writing the motion alone into the %s share: GPU %.4f ms min, %.4f ms median of %u at %u x %u\n",
              FormatName(share_format), write.min_ms, write.median_ms, TIMED, W, H);
  if (copied) {
    // The share's z and w (the typed float2 store pads them with y): finite, NRD reads z (times 0).
    WritePattern(&gpu, bridge.motion.uav.Get(), nullptr, nullptr, seed);
    std::vector<uint8_t> texels;
    size_t finite = 0;
    size_t padded = 0;
    if (gpu.Finish() && gpu.Read(bridge.motion.texture.Get(), &texels) == DXGI_FORMAT_R32G32B32A32_FLOAT && texels.size() >= size_t{W} * H * 16) {
      for (size_t texel = 0; texel < size_t{W} * H; ++texel) {
        std::array<float, 4> value = {};
        std::memcpy(value.data(), texels.data() + (texel * 16), 16);
        finite += (std::isfinite(value[2]) && std::isfinite(value[3])) ? 1 : 0;
        padded += (std::bit_cast<uint32_t>(value[2]) == std::bit_cast<uint32_t>(value[1])
                   && std::bit_cast<uint32_t>(value[3]) == std::bit_cast<uint32_t>(value[1]))
                      ? 1
                      : 0;
      }
    }
    std::printf("  the share's z and w: finite at %zu, equal to y at %zu, of %u\n", finite, padded, W * H);
    Check(finite == size_t{W} * H, "the share's z and w finite at every texel");
    TestCopies copies;
    copies.opened = gpu.Open12(bridge.motion.texture.Get());
    Check(copies.opened && NrdReads(&gpu, copies.opened.Get(), seed), "NRD's IN_MV and t16 read the share's xy bit for bit, NRD's z term 0");
    // The helper's copies over each mode's render rect, then a rect that shrinks and grows again.
    copies.copy12.Open(gpu.device12.Get(), copies.opened.Get());
    copies.copy11.Open(gpu.device.Get(), bridge.motion.texture.Get());
    for (const Size& size : {SIZE_DLAA, SIZE_QUALITY, SIZE_PERFORMANCE, SIZE_ULTRA, SIZE_ODD}) {
      Check(CopiesInside(&gpu, &copies, size, ++seed),
            std::format("the helper's copies at {}: every texel of the {} x {} render rect bit-exact", size.name, size.width, size.height).c_str());
      const Timing timing12 = gpu.Timed12([&](ID3D12GraphicsCommandList* list) { copies.copy12.Record(list, size.width, size.height); });
      const Timing timing11 = gpu.Timed11([&] { copies.copy11.Record(gpu.context.Get(), size.width, size.height); });
      std::printf("    copy cost at %s %u x %u: D3D12 (Ray Reconstruction) GPU %.4f ms min, %.4f ms median; D3D11 (DLSS) GPU %.4f ms min, "
                  "%.4f ms median, of %u\n",
                  size.name, size.width, size.height, timing12.min_ms, timing12.median_ms, timing11.min_ms, timing11.median_ms, TIMED);
      Check(timing12.min_ms > 0.0 && timing11.min_ms > 0.0, std::format("the copies timed at {}", size.name).c_str());
    }
    Check(CopiesInside(&gpu, &copies, SIZE_DLAA, ++seed), "shrink and grow: DLAA's whole texture");
    Check(CopiesInside(&gpu, &copies, SIZE_ULTRA, ++seed), "shrink and grow: Ultra Performance's rect after DLAA's");
    Check(!CopiesInside(&gpu, &copies, SIZE_ULTRA, seed, true),
          "CONTROL: after the shrink the whole texture is not the new pattern (the copy is the rect alone)");
    Check(CopiesInside(&gpu, &copies, SIZE_QUALITY, ++seed), "shrink and grow: Quality's rect after Ultra Performance's, no stale texel inside");
    Check(CopiesInside(&gpu, &copies, SIZE_DLAA, ++seed), "shrink and grow: DLAA's whole texture again, no stale texel");
    // CONTROL: the share handed on without its copy (an upscaler given it as it is) fails the R32G32_FLOAT check.
    WritePattern(&gpu, bridge.motion.uav.Get(), nullptr, nullptr, seed);
    Check(gpu.Finish() && !ReadsAsWritten(&gpu, bridge.motion.texture.Get(), DXGI_FORMAT_R32G32_FLOAT, true, seed, "CONTROL share without its copy"),
          "CONTROL: the share without its copy fails the R32G32_FLOAT check");
    // The textures' sizes (D3D12's allocation for each).
    for (const auto& [format, size] : {std::pair{DXGI_FORMAT_R16G16_FLOAT, SIZE_DLAA}, std::pair{DXGI_FORMAT_R32G32_FLOAT, SIZE_DLAA},
                                       std::pair{DXGI_FORMAT_R32G32B32A32_FLOAT, SIZE_DLAA}, std::pair{DXGI_FORMAT_R32G32_FLOAT, SIZE_QUALITY},
                                       std::pair{DXGI_FORMAT_R32G32_FLOAT, SIZE_PERFORMANCE}, std::pair{DXGI_FORMAT_R32G32_FLOAT, SIZE_ULTRA}}) {
      const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = size.width, .Height = size.height,
                                        .DepthOrArraySize = 1, .MipLevels = 1, .Format = format, .SampleDesc = {.Count = 1},
                                        .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
      std::printf("  allocation %s %u x %u: %.1f MiB\n", FormatName(format), size.width, size.height,
                  double(gpu.device12->GetResourceAllocationInfo(0, 1, &desc).SizeInBytes) / (1024.0 * 1024.0));
    }
  }
  if (wide) {
    // CONTROL: a 16-bit texture judged as 32-bit motion (one texture left 16-bit on the path) must fail the exact check.
    const D3D11_TEXTURE2D_DESC planted_desc = {.Width = W, .Height = H, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R16G16_FLOAT,
                                               .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                               .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS,
                                               .MiscFlags = D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_SHARED};
    ComPtr<ID3D11Texture2D> planted;
    ComPtr<ID3D11UnorderedAccessView> planted_uav;
    Check(SUCCEEDED(gpu.device->CreateTexture2D(&planted_desc, nullptr, planted.GetAddressOf()))
              && SUCCEEDED(gpu.device->CreateUnorderedAccessView(planted.Get(), nullptr, planted_uav.GetAddressOf())),
          "CONTROL: the planted 16-bit motion made");
    WritePattern(&gpu, planted_uav.Get(), nullptr, nullptr, seed);
    Check(gpu.Finish(), "CONTROL: the pattern written");
    Check(!ReadsAsWritten(&gpu, planted.Get(), DXGI_FORMAT_R32G32_FLOAT, true, seed, "CONTROL motion left 16-bit"),
          "CONTROL: a texture left 16-bit fails the exact check");
  }

  // 3. The upscaler on them.
  ProbeLines probes11 = {.api = "D3D11"};
  ProbeLines probes12 = {.api = "D3D12"};
  if (arm == "fsr") {
    // FSR makes its context beside the first requests (upscale_d3d12.hpp): requests until four in a row are evaluated.
    constexpr float NEAR_PLANE = 1.f;
    constexpr float FAR_PLANE = 10000.f;
    const std::array<float, 16> view_to_clip = {1.f / 1.7777778f, 0, 0, 0, 0, 1.f, 0, 0, 0, 0, FAR_PLANE / (FAR_PLANE - NEAR_PLANE), 1.f,
                                                0, 0, -NEAR_PLANE * FAR_PLANE / (FAR_PLANE - NEAR_PLANE), 0};
    constexpr std::array<float, 4> SENTINEL = {-7.f, -7.f, -7.f, -7.f};
    bridge_api::BeforeSharedWrites(gpu.context.Get());
    gpu.context->ClearUnorderedAccessViewFloat(bridge.output.uav.Get(), SENTINEL.data());
    uint32_t in_a_row = 0;
    uint32_t requests = 0;
    for (const ULONGLONG until = GetTickCount64() + 300000; in_a_row < 4 && GetTickCount64() < until; ++requests) {
      in_a_row = Request(&gpu, SIZE_ULTRA, ++seed, requests == 0, false, requests, &view_to_clip) ? in_a_row + 1 : 0;
    }
    const Output output = ReadOutput(&gpu);
    std::printf("  FSR: %u requests, the last %u evaluated in a row; output: %zu sentinel, %zu not finite; status: %s\n", requests, in_a_row,
                output.sentinel, output.not_finite, bridge.status.c_str());
    Check(in_a_row == 4 && output.sentinel == 0 && output.not_finite == 0, "FSR evaluates on R16G16_FLOAT motion, the output written");
  } else {
    if (copied) {
      // DLSS through every mode in one run: its copy follows each request's rect (shrinks, grows, an odd size).
      Check(Block(&gpu, {SIZE_ULTRA, SIZE_ULTRA, SIZE_ULTRA, SIZE_QUALITY, SIZE_QUALITY, SIZE_QUALITY, SIZE_ULTRA, SIZE_ULTRA, SIZE_ULTRA,
                         SIZE_ODD, SIZE_ODD, SIZE_ODD, SIZE_PERFORMANCE, SIZE_PERFORMANCE, SIZE_PERFORMANCE, SIZE_DLAA, SIZE_DLAA, SIZE_DLAA},
                  &seed, false, &probes11, "DLSS"),
            "DLSS evaluates every request through the modes");
    } else {
      Check(Block(&gpu, {SIZE_ULTRA, SIZE_ULTRA, SIZE_ULTRA, SIZE_ULTRA}, &seed, false, nullptr, "DLSS"),
            "DLSS evaluates every request on the arm's textures");
    }
  }
  if (wide && motion_format == DXGI_FORMAT_R32G32_FLOAT) {
    // The live switch: to 16 bits and back, a new set and a line each, still evaluated (each new set lets the copy go).
    const aa::internal::MotionFormats narrow = aa::internal::MotionFormatsFor({.method = aa::Method::DLAA, .motion_format = DXGI_FORMAT_R16G16_FLOAT});
    probes11.LetGo();
    Check(PrepareSet(&gpu, {.motion_format = narrow.upscaler, .depth_format = narrow.depth}, false, DXGI_FORMAT_R16G16_FLOAT, formats.depth),
          "live switch: a new set in R16G16_FLOAT");
    Check(Block(&gpu, {SIZE_ULTRA, SIZE_ULTRA, SIZE_ULTRA, SIZE_ULTRA}, &seed, false, nullptr, "DLSS"), "live switch: DLSS evaluates on 16 bits");
    Check(PrepareSet(&gpu, options, false, share_format, formats.depth), "live switch: a new set in 32 bits again");
    Check(Block(&gpu, {SIZE_ULTRA, SIZE_ULTRA, SIZE_ULTRA, SIZE_ULTRA}, &seed, false, copied ? &probes11 : nullptr, "DLSS"),
          "live switch: DLSS evaluates on 32 bits again");
    lines = FormatLines();
    Check(lines.size() == 3 && lines[1][0] == "R16G16_FLOAT" && lines[1][2].find("(shared as") == std::string::npos && lines[2][0] == "R32G32_FLOAT",
          "a line at each switch, none between");
  } else if (wide) {
    // No 32-bit set here: asking 16 bits again keeps the same set (no new set, no line).
    Check(PrepareSet(&gpu, {.motion_format = DXGI_FORMAT_R16G16_FLOAT}, false, DXGI_FORMAT_R16G16_FLOAT, formats.depth) && FormatLines().size() == 1,
          "live switch to 16 bits under the fallback: the same set, no line");
  }
  if (wide) {
    // The guides' set: DLSS with Ray Reconstruction off (its copy not made), then Ray Reconstruction through its modes
    // (DLSS's copy let go with DLSS's feature), then DLSS again (Ray Reconstruction's copy let go with its feature).
    probes11.LetGo();
    Check(PrepareSet(&gpu, options, true, share_format, formats.depth), "the guides' set in the made format");
    ProbeLines* const probes11_wanted = copied ? &probes11 : nullptr;
    Check(Block(&gpu, {SIZE_ULTRA, SIZE_ULTRA}, &seed, false, probes11_wanted, "DLSS, Ray Reconstruction off"),
          "DLSS on the guides' set, Ray Reconstruction off");
    probes11.LetGo();
    Check(Block(&gpu, {SIZE_ULTRA, SIZE_ULTRA, SIZE_ULTRA, SIZE_QUALITY, SIZE_QUALITY, SIZE_QUALITY, SIZE_ULTRA, SIZE_ULTRA, SIZE_ULTRA,
                       SIZE_DLAA, SIZE_DLAA, SIZE_DLAA},
                &seed, true, copied ? &probes12 : nullptr, "Ray Reconstruction"),
          "Ray Reconstruction evaluates every request through the modes");
    probes12.LetGo();
    Check(Block(&gpu, {SIZE_ULTRA, SIZE_ULTRA}, &seed, false, probes11_wanted, "DLSS after Ray Reconstruction"),
          "DLSS after Ray Reconstruction evaluates");
  }
  EndHelper();

  // The helper's log: the formats NGX got at the features' creations, nothing refused, the copies' life and probe.
  const std::string log = HelperLog();
  CheckHelperLog(log, motion_format, formats.depth, copied, wide, arm != "fsr");
  if (copied) {
    Check(ProbesAsExpected(log, probes11),
          "DLSS's copy held each request's pattern over its rect (after the add-on's fence, before NVIDIA read it), every mode and size");
    Check(ProbesAsExpected(log, probes12),
          "Ray Reconstruction's copy held each request's pattern over its rect (after the add-on's fence, before NVIDIA read it), every mode");
    // Made at the consumer's first run, let go with its set or feature: DLSS's (the first set), let go with the set (the
    // 16-bit set has no copy), made again, let go with the set, made on the guides' set while Ray Reconstruction is off
    // (Ray Reconstruction's not made), let go as Ray Reconstruction took over, Ray Reconstruction's made, let go as DLSS
    // came back, DLSS's made.
    const std::vector<std::string> life = CopyLines(log);
    const std::vector<std::string> wanted = {"D3D11 made", "D3D11 let go", "D3D11 made", "D3D11 let go", "D3D11 made",
                                             "D3D11 let go", "D3D12 made", "D3D12 let go", "D3D11 made"};
    std::string said;
    for (const std::string& line : life) said += (said.empty() ? "" : ", ") + line;
    std::printf("  helper's copy lines: %s\n", said.c_str());
    const bool prefix = life.size() >= wanted.size() && std::equal(wanted.begin(), wanted.end(), life.begin());
    const bool rest_let_go = prefix && std::all_of(life.begin() + static_cast<std::ptrdiff_t>(wanted.size()), life.end(),
                                                   [](const std::string& line) { return line.ends_with("let go"); });
    Check(prefix && rest_let_go, "the copies made at their consumer's first run, let go with its feature or set, none else");
  }
  std::printf("%s: arm %s, %d failure(s)\n", failures == 0 ? "PASS" : "FAIL", arm.c_str(), failures);
  return failures == 0 ? 0 : 1;
}
