// Motion Vector Precision (R-2396): the production bridge (dlaa_bridge.hpp) with the real helper (build.ps1's
// renodx-tw-dlaa64.exe beside this exe, with nvngx_dlss.dll and nvngx_dlssd.dll) on the GPU at 3840 x 2160, one arm a
// process (argv[1]):
//   32      PrepareOptions::motion_format R32G32_FLOAT (the row's default)
//   16      R16G16_FLOAT (the row's 16-bit)
//   switch  R16G16_FLOAT with RENODX_TW_DLSS_INPUTS_16BIT=1 (the depth R16_FLOAT too)
//   nohost  PrepareOptions{} (a host without the row: today's R16G16_FLOAT motion, R32_FLOAT depth)
// Checks:
// 1. The set's motion and depth textures in the arm's formats (32: the share R32G32_FLOAT where D3D11 shares that by NT
//    handle, else R32G32B32A32_FLOAT, else the bridge's R16G16_FLOAT fallback, said once); the add-on's line (ReShade.log)
//    read by the game batch's regex as the format the upscaler gets, the share named when it differs, once per change.
//    Frame generation motion is made by the same call in the same format (its set needs frame generation's): not run here.
// 2. What the helper reads is what the add-on wrote: a pattern of floats that binary16 cannot hold (written by a D3D11
//    compute shader through the bridge's own UAVs, as the add-on's shaders write) read back through a D3D12 device from
//    the shared textures, in the resource's own format: bit-exact for 32 bits, within one binary16 step for 16 bits (and
//    not exact: really 16 bits). 32 through R32G32B32A32_FLOAT also: the helper's two copies (dlaa_helper/motion_xy.hpp,
//    D3D12 and D3D11, run here on this test's devices) give R32G32_FLOAT equal to the written xy bit for bit, with their
//    GPU time (timestamps, min and median of 32) and the textures' allocation sizes. Every arm: the GPU time of a pass
//    writing the motion alone into the share (the add-on's own pass writes it so: no other pass). CONTROLS (32 only): a
//    16-bit texture judged as 32-bit motion must fail the exact check; the share handed on without the copy must fail the
//    R32G32_FLOAT check.
// 3. NVIDIA's DLSS evaluates on these textures: 4 requests at Ultra Performance (1280 x 720 into 3840 x 2160), each
//    evaluated, the output written (finite, the sentinel gone); the helper's log names the formats NGX got at the
//    feature's creation (DLSS, and Ray Reconstruction with 32) and has no refused input or failed creation. 32 also: the
//    live switch to 16 bits and back (a new set each, a line each, still evaluated), and Ray Reconstruction on the
//    guides' set.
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
#include <fstream>
#include <functional>
#include <mutex>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/dlaa_bridge.hpp"
#include "src/games/twattila/dlaa_helper/motion_xy.hpp"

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

namespace bridge_api = twattila::dlaa_bridge;
using Microsoft::WRL::ComPtr;

constexpr UINT W = 3840;
constexpr UINT H = 2160;
constexpr UINT TIMED = 32;  // timed passes a measurement
int failures = 0;

void Check(bool condition, const char* what) {
  std::printf("%s: %s\n", condition ? "PASS" : "FAIL", what);
  if (!condition) ++failures;
}

// The pattern (the same bits on the CPU and the GPU): motion x in [10, 20), y in [-1, -0.5) and the depth in [0.25, 0.5),
// each with 19 low mantissa bits set from the pixel (binary16 keeps 10).
std::array<float, 2> MotionAt(uint32_t x, uint32_t y) {
  return {std::bit_cast<float>(0x41200000u + ((x * 2654435761u + y * 40503u) & 0x7FFFFu)),
          -std::bit_cast<float>(0x3F000000u + ((y * 97u + x * 13u) & 0x7FFFFu))};
}
float DepthAt(uint32_t x, uint32_t y) { return std::bit_cast<float>(0x3E800000u + ((x * 7u + y * 3u) & 0x7FFFFu)); }

constexpr char PATTERN_HLSL[] = R"(
RWTexture2D<float2> motion : register(u0);
RWTexture2D<float2> fg_motion : register(u1);
RWTexture2D<float> depth : register(u2);
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  const uint x = id.x;
  const uint y = id.y;
  const float2 value = float2(asfloat(0x41200000u + ((x * 2654435761u + y * 40503u) & 0x7FFFFu)),
                              -asfloat(0x3F000000u + ((y * 97u + x * 13u) & 0x7FFFFu)));
  motion[id.xy] = value;
  fg_motion[id.xy] = -value;
  depth[id.xy] = asfloat(0x3E800000u + ((x * 7u + y * 3u) & 0x7FFFFu));
}
)";

const char* FormatName(DXGI_FORMAT format) {
  switch (format) {
    case DXGI_FORMAT_R32G32B32A32_FLOAT: return "R32G32B32A32_FLOAT";
    case DXGI_FORMAT_R32G32_FLOAT:       return "R32G32_FLOAT";
    case DXGI_FORMAT_R16G16_FLOAT:       return "R16G16_FLOAT";
    case DXGI_FORMAT_R32_FLOAT:          return "R32_FLOAT";
    case DXGI_FORMAT_R16_FLOAT:          return "R16_FLOAT";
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
  ComPtr<ID3D12Device> device12;
  ComPtr<ID3D12CommandQueue> queue;
  ComPtr<ID3D12CommandAllocator> allocator;
  ComPtr<ID3D12GraphicsCommandList> list;
  ComPtr<ID3D12Fence> fence12;
  uint64_t fence12_value = 0;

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

  // `resource`'s format and its texels, row after row, read after `before` (if any) on the same list.
  DXGI_FORMAT Read12(ID3D12Resource* resource, std::vector<uint8_t>* texels,
                     const std::function<void(ID3D12GraphicsCommandList*)>& before = {}) {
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
    allocator->Reset();
    list->Reset(allocator.Get(), nullptr);
    if (before) before(list.Get());
    const D3D12_TEXTURE_COPY_LOCATION destination = {.pResource = readback.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
                                                     .PlacedFootprint = footprint};
    const D3D12_TEXTURE_COPY_LOCATION source = {.pResource = resource, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,
                                                .SubresourceIndex = 0};
    list->CopyTextureRegion(&destination, 0, 0, 0, &source, nullptr);
    list->Close();
    ID3D12CommandList* lists[] = {list.Get()};
    queue->ExecuteCommandLists(1, lists);
    queue->Signal(fence12.Get(), ++fence12_value);
    const ULONGLONG until = GetTickCount64() + 10000;
    while (fence12->GetCompletedValue() < fence12_value && GetTickCount64() < until) Sleep(1);
    void* mapped = nullptr;
    if (fence12->GetCompletedValue() < fence12_value || FAILED(readback->Map(0, nullptr, &mapped))) return DXGI_FORMAT_UNKNOWN;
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
};

// The pattern written through these UAVs (the bridge's own, or a planted texture's) on the game's context.
void WritePattern(Gpu* gpu, ID3D11UnorderedAccessView* motion, ID3D11UnorderedAccessView* fg_motion, ID3D11UnorderedAccessView* depth) {
  bridge_api::BeforeSharedWrites(gpu->context.Get());
  const std::array<ID3D11UnorderedAccessView*, 3> views = {motion, fg_motion, depth};
  gpu->context->CSSetShader(gpu->pattern.Get(), nullptr, 0);
  gpu->context->CSSetUnorderedAccessViews(0, 3, views.data(), nullptr);
  gpu->context->Dispatch(W / 8, H / 8, 1);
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

// A read of a four-, two- or one-channel texture against the pattern in its first two (motion) or one (depth) channels
// (`sign` -1: frame generation motion's).
Compared Compare(DXGI_FORMAT format, const std::vector<uint8_t>& texels, bool motion, float sign) {
  Compared result;
  const bool half = format == DXGI_FORMAT_R16G16_FLOAT || format == DXGI_FORMAT_R16_FLOAT;
  const size_t channels = motion ? 2 : 1;
  const size_t texel_bytes = (format == DXGI_FORMAT_R32G32B32A32_FLOAT ? 4 : channels) * (half ? 2 : 4);
  for (uint32_t y = 0; y < H; ++y) {
    for (uint32_t x = 0; x < W; ++x) {
      const auto pattern = MotionAt(x, y);
      const std::array<float, 2> expected = motion ? std::array<float, 2>{sign * pattern[0], sign * pattern[1]} : std::array<float, 2>{DepthAt(x, y), 0.f};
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
bool Judge(DXGI_FORMAT format, const std::vector<uint8_t>& texels, DXGI_FORMAT wanted, bool motion, const char* name) {
  const Compared compared = (format == wanted) ? Compare(format, texels, motion, 1.f) : Compared{};
  const bool half = wanted == DXGI_FORMAT_R16G16_FLOAT || wanted == DXGI_FORMAT_R16_FLOAT;
  std::printf("  %s: %s (wanted %s), %zu texels: %zu exact, %zu within one binary16 step\n", name, FormatName(format), FormatName(wanted),
              compared.texels, compared.exact, compared.within_half_step);
  return format == wanted && compared.texels == size_t{W} * H
         && (half ? (compared.within_half_step == compared.texels && compared.exact < compared.texels) : compared.exact == compared.texels);
}

// The helper's read of `texture` in `wanted`.
bool ReadsAsWritten(Gpu* gpu, ID3D11Texture2D* texture, DXGI_FORMAT wanted, bool motion, const char* name) {
  std::vector<uint8_t> texels;
  const DXGI_FORMAT format = gpu->Read(texture, &texels);
  return Judge(format, texels, wanted, motion, (std::string(name) + ": the helper opens").c_str());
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

// The set at 3840 x 2160 (the guides with Ray Reconstruction), its textures' formats.
bool PrepareSet(Gpu* gpu, const bridge_api::PrepareOptions& options, bool guides, DXGI_FORMAT motion_format, DXGI_FORMAT depth_format) {
  const bool prepared = bridge_api::Prepare(gpu->device.Get(), W, H, guides, false, DXGI_FORMAT_UNKNOWN, false, bridge_api::UPSCALER_DLSS,
                                            bridge_api::FG_BACKEND_DLSS, 0, false, options);
  auto& bridge = bridge_api::bridge;
  return prepared && FormatOf(bridge.motion.texture.Get()) == motion_format && FormatOf(bridge.depth.texture.Get()) == depth_format;
}

// `count` DLSS requests at Ultra Performance on the set as it is (Ray Reconstruction with `reconstruct`): each evaluated,
// the output written.
bool Evaluates(Gpu* gpu, bool reconstruct, int count) {
  auto& bridge = bridge_api::bridge;
  constexpr std::array<float, 4> COLOR = {0.25f, 0.25f, 0.25f, 1.f};
  constexpr std::array<float, 4> SENTINEL = {-7.f, -7.f, -7.f, -7.f};
  bridge_api::BeforeSharedWrites(gpu->context.Get());
  gpu->context->ClearUnorderedAccessViewFloat(bridge.color.uav.Get(), COLOR.data());
  gpu->context->ClearUnorderedAccessViewFloat(bridge.output.uav.Get(), SENTINEL.data());
  const bridge_api::RayReconstruction reconstruction = {.world_to_view = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1},
                                                        .view_to_clip = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1}};
  int evaluated = 0;
  for (int frame = 0; frame < count; ++frame) {
    evaluated += bridge_api::Evaluate(gpu->context.Get(), W / 3, H / 3, 0.f, 0.f, frame == 0, 0, reconstruct ? &reconstruction : nullptr) ? 1 : 0;
    if (!gpu->Finish()) return false;
  }
  // The output on the game's side.
  D3D11_TEXTURE2D_DESC desc = {};
  bridge.output.texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  desc.MiscFlags = 0;
  ComPtr<ID3D11Texture2D> staging;
  if (FAILED(gpu->device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf()))) return false;
  gpu->context->CopyResource(staging.Get(), bridge.output.texture.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(gpu->context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return false;
  size_t sentinel = 0;
  size_t not_finite = 0;
  double sum = 0.0;
  for (UINT y = 0; y < H; ++y) {
    const auto* row = reinterpret_cast<const uint16_t*>(static_cast<const uint8_t*>(mapped.pData) + (static_cast<size_t>(mapped.RowPitch) * y));
    for (UINT x = 0; x < W; ++x) {
      const float red = DirectX::PackedVector::XMConvertHalfToFloat(row[x * 4]);
      sentinel += (red == -7.f) ? 1 : 0;
      not_finite += std::isfinite(red) ? 0 : 1;
      sum += std::isfinite(red) ? red : 0.0;
    }
  }
  gpu->context->Unmap(staging.Get(), 0);
  const double mean = sum / (double(W) * H);
  std::printf("  %s: %d of %d requests evaluated; output: %zu sentinel, %zu not finite, red mean %.4f (input 0.25)\n",
              reconstruct ? "Ray Reconstruction" : "DLSS", evaluated, count, sentinel, not_finite, mean);
  return evaluated == count && sentinel == 0 && not_finite == 0;
}

// The helper's D3D12 copy (motion_xy.hpp MotionXy) of the shared motion on this test's D3D12 device: its R32G32_FLOAT
// equal to the written xy, its GPU time.
bool CopiesAsWritten12(Gpu* gpu, ID3D11Texture2D* shared) {
  const ComPtr<ID3D12Resource> opened = gpu->Open12(shared);
  twattila::dlaa_helper::MotionXy copy;
  if (!opened || !copy.Open(gpu->device12.Get(), opened.Get()) || copy.Motion() == opened.Get()) {
    std::printf("  D3D12 copy: not made\n");
    return false;
  }
  const D3D12_QUERY_HEAP_DESC heap_desc = {.Type = D3D12_QUERY_HEAP_TYPE_TIMESTAMP, .Count = TIMED + 1};
  const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_READBACK};
  const D3D12_RESOURCE_DESC buffer_desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = sizeof(uint64_t) * (TIMED + 1), .Height = 1,
                                           .DepthOrArraySize = 1, .MipLevels = 1, .SampleDesc = {.Count = 1},
                                           .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
  ComPtr<ID3D12QueryHeap> stamps;
  ComPtr<ID3D12Resource> ticks;
  UINT64 frequency = 0;
  if (FAILED(gpu->device12->CreateQueryHeap(&heap_desc, IID_PPV_ARGS(stamps.GetAddressOf())))
      || FAILED(gpu->device12->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &buffer_desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                                       IID_PPV_ARGS(ticks.GetAddressOf())))
      || FAILED(gpu->queue->GetTimestampFrequency(&frequency))) {
    return false;
  }
  std::vector<uint8_t> texels;
  const DXGI_FORMAT format = gpu->Read12(copy.Motion(), &texels, [&](ID3D12GraphicsCommandList* list) {
    list->EndQuery(stamps.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);
    for (UINT index = 1; index <= TIMED; ++index) {
      copy.Record(list);
      list->EndQuery(stamps.Get(), D3D12_QUERY_TYPE_TIMESTAMP, index);
    }
    list->ResolveQueryData(stamps.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, TIMED + 1, ticks.Get(), 0);
  });
  void* mapped = nullptr;
  Timing timing;
  if (format != DXGI_FORMAT_UNKNOWN && SUCCEEDED(ticks->Map(0, nullptr, &mapped))) {
    timing = FromTicks(static_cast<const uint64_t*>(mapped), frequency);
    ticks->Unmap(0, nullptr);
  }
  std::printf("  D3D12 copy (Ray Reconstruction, FSR, frame generation): GPU %.4f ms min, %.4f ms median of %u at %u x %u\n", timing.min_ms,
              timing.median_ms, TIMED, W, H);
  return Judge(format, texels, DXGI_FORMAT_R32G32_FLOAT, true, "  D3D12 copy") && timing.min_ms > 0.0;
}

// The helper's D3D11 copy (motion_xy.hpp MotionXy11, DLSS Super Resolution's) of the shared motion on the game's device:
// likewise.
bool CopiesAsWritten11(Gpu* gpu, ID3D11Texture2D* shared) {
  twattila::dlaa_helper::MotionXy11 copy;
  if (!copy.Open(gpu->device.Get(), shared) || copy.Motion() == shared) {
    std::printf("  D3D11 copy: not made\n");
    return false;
  }
  const Timing timing = gpu->Timed11([&] { copy.Record(gpu->context.Get()); });
  std::printf("  D3D11 copy (DLSS Super Resolution): GPU %.4f ms min, %.4f ms median of %u at %u x %u\n", timing.min_ms, timing.median_ms, TIMED,
              W, H);
  std::vector<uint8_t> texels;
  const DXGI_FORMAT format = gpu->Read11(copy.Motion(), &texels);
  return Judge(format, texels, DXGI_FORMAT_R32G32_FLOAT, true, "  D3D11 copy") && timing.min_ms > 0.0;
}

std::string HelperLog() {
  std::wstring folder(MAX_PATH, L'\0');
  folder.resize(GetModuleFileNameW(nullptr, folder.data(), MAX_PATH));
  std::ifstream file(folder.substr(0, folder.find_last_of(L"\\/")) + L"\\renodx-tw-dlaa64.log");
  std::stringstream text;
  text << file.rdbuf();
  return text.str();
}

}  // namespace

int main(int argc, char** argv) {
  const std::string arm = (argc > 1) ? argv[1] : "";
  if (arm != "32" && arm != "16" && arm != "switch" && arm != "nohost") {
    std::fputs("usage: motion_precision.exe 32 | 16 | switch | nohost\n", stderr);
    return 2;
  }
  if (arm == "switch") SetEnvironmentVariableW(L"RENODX_TW_DLSS_INPUTS_16BIT", L"1");
  reshade::internal::get_reshade_module_handle(GetModuleHandleW(nullptr));
  Gpu gpu;
  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  if (!adapter
      || FAILED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, gpu.device.GetAddressOf(),
                                  nullptr, gpu.context.GetAddressOf()))
      || FAILED(gpu.context.As(&gpu.context4))
      || FAILED(D3DCompile(PATTERN_HLSL, sizeof(PATTERN_HLSL) - 1, "pattern", nullptr, nullptr, "main", "cs_5_0", 0, 0, code.GetAddressOf(),
                           errors.GetAddressOf()))
      || FAILED(gpu.device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, gpu.pattern.GetAddressOf()))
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
  bridge_api::first_answer_ms = 65000;  // a harness's: the first answer waits for the helper's warm-ahead

  // 32: the share as Prepare picks it (R32G32_FLOAT where this GPU's D3D11 shares it by NT handle, else
  // R32G32B32A32_FLOAT, else R16G16_FLOAT); the upscaler gets R32G32_FLOAT unless the last.
  const auto shareable = [&gpu](DXGI_FORMAT format) {
    D3D11_FEATURE_DATA_FORMAT_SUPPORT2 support = {.InFormat = format};
    return SUCCEEDED(gpu.device->CheckFeatureSupport(D3D11_FEATURE_FORMAT_SUPPORT2, &support, sizeof(support)))
           && (support.OutFormatSupport2 & D3D11_FORMAT_SUPPORT2_SHAREABLE) != 0;
  };
  const bool wide = arm == "32";
  const DXGI_FORMAT asked_format = wide ? DXGI_FORMAT_R32G32_FLOAT : DXGI_FORMAT_R16G16_FLOAT;
  DXGI_FORMAT share_format = DXGI_FORMAT_R16G16_FLOAT;
  if (wide && shareable(DXGI_FORMAT_R32G32_FLOAT)) {
    share_format = DXGI_FORMAT_R32G32_FLOAT;
  } else if (wide && shareable(DXGI_FORMAT_R32G32B32A32_FLOAT)) {
    share_format = DXGI_FORMAT_R32G32B32A32_FLOAT;
  }
  const DXGI_FORMAT motion_format = (share_format == DXGI_FORMAT_R16G16_FLOAT) ? DXGI_FORMAT_R16G16_FLOAT : DXGI_FORMAT_R32G32_FLOAT;
  const bool copied = share_format == DXGI_FORMAT_R32G32B32A32_FLOAT;
  const DXGI_FORMAT depth_format = (arm == "switch") ? DXGI_FORMAT_R16_FLOAT : DXGI_FORMAT_R32_FLOAT;
  const bridge_api::PrepareOptions options = (arm == "nohost") ? bridge_api::PrepareOptions{} : bridge_api::PrepareOptions{.motion_format = asked_format};
  std::printf("arm %s: motion asked %s, the upscaler's %s, shared as %s (shareable by NT handle here: R32G32_FLOAT %s, R32G32B32A32_FLOAT %s), "
              "depth %s\n",
              arm.c_str(), FormatName(asked_format), FormatName(motion_format), FormatName(share_format),
              shareable(DXGI_FORMAT_R32G32_FLOAT) ? "yes" : "no", shareable(DXGI_FORMAT_R32G32B32A32_FLOAT) ? "yes" : "no", FormatName(depth_format));
  if (arm == "nohost") Check(bridge_api::PrepareOptions{}.motion_format == DXGI_FORMAT_R16G16_FLOAT, "a host without the row keeps R16G16_FLOAT");
  const auto said = [](const char* text) {
    const std::unique_lock lock(log_mutex);
    return std::count_if(log_lines.begin(), log_lines.end(), [text](const std::string& line) { return line.find(text) != std::string::npos; });
  };

  // 1. The set and its line.
  if (!PrepareSet(&gpu, options, false, share_format, depth_format)) {
    Check(false, "the set made in the arm's formats (motion's share, depth)");
    const std::unique_lock lock(log_mutex);
    for (const std::string& line : log_lines) std::printf("  log: %s\n", line.c_str());
    return 1;
  }
  Check(true, "the set made in the arm's formats (motion's share, depth)");
  for (const ULONGLONG until = GetTickCount64() + 10000; bridge.shared != nullptr && bridge.shared->ready == 0 && GetTickCount64() < until;) Sleep(1);
  Check(bridge.shared != nullptr && bridge.shared->ready != 0, "the real helper ready within 10 s");
  auto lines = FormatLines();
  const std::string shared_as = std::string("(shared as ") + FormatName(share_format) + ")";
  Check(lines.size() == 1 && lines[0][0] == FormatName(motion_format) && lines[0][1] == FormatName(depth_format)
            && (lines[0][2].find(shared_as) != std::string::npos) == copied && (lines[0][2].find("(shared as") != std::string::npos) == copied,
        "one inputs line, the batch's regex reads the upscaler's formats, the share named where it differs");
  Check(said("shares neither R32G32_FLOAT") == ((wide && share_format == DXGI_FORMAT_R16G16_FLOAT) ? 1 : 0),
        "the fallback said once where it ran, else not");
  if (arm == "switch") Check(said("RENODX_TW_DLSS_INPUTS_16BIT=1") == 1, "the test switch said once");

  // 2. What the helper reads (the frame generation motion's slot unbound: its texture needs frame generation's set).
  WritePattern(&gpu, bridge.motion.uav.Get(), nullptr, bridge.depth.uav.Get());
  Check(gpu.Finish(), "the pattern written");
  Check(ReadsAsWritten(&gpu, bridge.motion.texture.Get(), share_format, true, "motion"), "the helper reads the motion as written");
  Check(ReadsAsWritten(&gpu, bridge.depth.texture.Get(), depth_format, false, "depth"), "the helper reads the depth as written");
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
    Check(CopiesAsWritten12(&gpu, bridge.motion.texture.Get()), "the helper's D3D12 copy: R32G32_FLOAT equal to the written xy, timed");
    Check(CopiesAsWritten11(&gpu, bridge.motion.texture.Get()), "the helper's D3D11 copy: R32G32_FLOAT equal to the written xy, timed");
    // CONTROL: the share handed on without its copy (an upscaler given it as it is) fails the R32G32_FLOAT check.
    Check(!ReadsAsWritten(&gpu, bridge.motion.texture.Get(), DXGI_FORMAT_R32G32_FLOAT, true, "CONTROL share without its copy"),
          "CONTROL: the share without its copy fails the R32G32_FLOAT check");
    // The textures' sizes (D3D12's allocation for each at 3840 x 2160).
    for (const DXGI_FORMAT format : {DXGI_FORMAT_R16G16_FLOAT, DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R32G32B32A32_FLOAT}) {
      const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = W, .Height = H, .DepthOrArraySize = 1,
                                        .MipLevels = 1, .Format = format, .SampleDesc = {.Count = 1},
                                        .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
      std::printf("  allocation %s %u x %u: %.1f MiB\n", FormatName(format), W, H,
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
    WritePattern(&gpu, planted_uav.Get(), nullptr, bridge.depth.uav.Get());
    Check(gpu.Finish(), "CONTROL: the pattern written");
    Check(!ReadsAsWritten(&gpu, planted.Get(), DXGI_FORMAT_R32G32_FLOAT, true, "CONTROL motion left 16-bit"),
          "CONTROL: a texture left 16-bit fails the exact check");
    WritePattern(&gpu, bridge.motion.uav.Get(), nullptr, bridge.depth.uav.Get());
  }

  // 3. NVIDIA's DLSS on them.
  const bool evaluates = Evaluates(&gpu, false, 4);
  if (arm == "switch") std::printf("NGX with R16_FLOAT depth: %s\n", evaluates ? "evaluated" : "NOT evaluated");
  Check(evaluates, "DLSS evaluates every request on the arm's textures");
  if (wide && motion_format == DXGI_FORMAT_R32G32_FLOAT) {
    // The live switch: to 16 bits and back, a new set and a line each, still evaluated.
    Check(PrepareSet(&gpu, {.motion_format = DXGI_FORMAT_R16G16_FLOAT}, false, DXGI_FORMAT_R16G16_FLOAT, depth_format),
          "live switch: a new set in R16G16_FLOAT");
    WritePattern(&gpu, bridge.motion.uav.Get(), nullptr, bridge.depth.uav.Get());
    Check(Evaluates(&gpu, false, 4), "live switch: DLSS evaluates on 16 bits");
    Check(PrepareSet(&gpu, options, false, share_format, depth_format), "live switch: a new set in 32 bits again");
    WritePattern(&gpu, bridge.motion.uav.Get(), nullptr, bridge.depth.uav.Get());
    Check(Evaluates(&gpu, false, 4), "live switch: DLSS evaluates on 32 bits again");
    lines = FormatLines();
    Check(lines.size() == 3 && lines[1][0] == "R16G16_FLOAT" && lines[1][2].find("(shared as") == std::string::npos
              && lines[2][0] == "R32G32_FLOAT",
          "a line at each switch, none between");
  } else if (wide) {
    // No 32-bit set here: asking 16 bits again keeps the same set (no new set, no line).
    Check(PrepareSet(&gpu, {.motion_format = DXGI_FORMAT_R16G16_FLOAT}, false, DXGI_FORMAT_R16G16_FLOAT, depth_format) && FormatLines().size() == 1,
          "live switch to 16 bits under the fallback: the same set, no line");
  }
  if (wide) {
    // Ray Reconstruction on the set with the guides (its D3D12 open takes the resources as they are).
    Check(PrepareSet(&gpu, options, true, share_format, depth_format), "the guides' set in the made format");
    WritePattern(&gpu, bridge.motion.uav.Get(), nullptr, bridge.depth.uav.Get());
    Check(Evaluates(&gpu, true, 4), "Ray Reconstruction evaluates every request");
  }
  bridge_api::Shutdown();
  Sleep(1000);  // the helper's log closed with its end

  // The helper's log: the formats NGX got at the features' creations, nothing refused.
  const std::string log = HelperLog();
  const std::string wanted = std::string("inputs: motion DXGI_FORMAT_") + FormatName(motion_format) + ", depth DXGI_FORMAT_" + FormatName(depth_format);
  bool reconstruction_wanted = false;
  for (const char* const created : {"; created at ", "Ray Reconstruction created: "}) {
    for (size_t found = log.find(created); found != std::string::npos; found = log.find(created, found + 1)) {
      const size_t start = log.rfind('\n', found) + 1;
      const std::string line = log.substr(start, log.find('\n', found) - start);
      std::printf("  helper log: %s\n", line.c_str());
      reconstruction_wanted = reconstruction_wanted || (created[0] == 'R' && line.find(wanted) != std::string::npos);
    }
  }
  Check(log.find(wanted) != std::string::npos, "the helper's log: DLSS created with the upscaler's formats");
  Check(log.find("format or dimensions invalid") == std::string::npos && log.find("DLAA/DLSS creation failed") == std::string::npos,
        "the helper's log: no input refused, no DLSS creation failed");
  if (wide) {
    Check(log.find("Ray Reconstruction opened in") != std::string::npos && reconstruction_wanted,
          "the helper's log: Ray Reconstruction opened and created with the upscaler's formats");
  }
  std::printf("%s: arm %s, %d failure(s)\n", failures == 0 ? "PASS" : "FAIL", arm.c_str(), failures);
  return failures == 0 ? 0 : 1;
}
