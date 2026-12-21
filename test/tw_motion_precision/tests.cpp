// Motion Vector Precision (R-2396): the production bridge (dlaa_bridge.hpp) with the real helper (build.ps1's
// renodx-tw-dlaa64.exe beside this exe, with nvngx_dlss.dll and nvngx_dlssd.dll) on the GPU at 3840 x 2160, one arm a
// process (argv[1]):
//   32      PrepareOptions::motion_format R32G32_FLOAT (the row's default)
//   16      R16G16_FLOAT (the row's 16-bit)
//   switch  R16G16_FLOAT with RENODX_TW_DLSS_INPUTS_16BIT=1 (the depth R16_FLOAT too)
//   nohost  PrepareOptions{} (a host without the row: today's R16G16_FLOAT motion, R32_FLOAT depth)
// Checks:
// 1. The set's motion and depth textures in the arm's formats (R32G32_FLOAT only where D3D11 shares that format by NT
//    handle, else the bridge's R16G16_FLOAT fallback, said once); the add-on's line (ReShade.log) read by the game batch's
//    regex, once per change. Frame generation motion is made by the same call in the same format (its set needs frame
//    generation's): not run here.
// 2. What the helper reads is what the add-on wrote: a pattern of floats that binary16 cannot hold (written by a D3D11
//    compute shader through the bridge's own UAVs, as the add-on's shaders write) read back through a D3D12 device from
//    the shared textures, in the resource's own format: bit-exact for 32 bits, within one binary16 step for 16 bits (and
//    not exact: really 16 bits). CONTROL (32 only): a 16-bit texture judged as 32-bit motion must fail the exact check.
// 3. NVIDIA's DLSS evaluates on these textures: 4 requests at Ultra Performance (1280 x 720 into 3840 x 2160), each
//    evaluated, the output written (finite, the sentinel gone); the helper's log names the formats NGX got at the
//    feature's creation and has no refused input or failed creation. 32 also: the live switch to 16 bits and back where
//    32 bits are shared (a new set each, a line each, still evaluated), and Ray Reconstruction on the guides' set.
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
#include <mutex>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

#include "../tw_device.hpp"
#include "src/games/twattila/dlaa_bridge.hpp"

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
    case DXGI_FORMAT_R32G32_FLOAT: return "R32G32_FLOAT";
    case DXGI_FORMAT_R16G16_FLOAT: return "R16G16_FLOAT";
    case DXGI_FORMAT_R32_FLOAT:    return "R32_FLOAT";
    case DXGI_FORMAT_R16_FLOAT:    return "R16_FLOAT";
    default:                       return "other";
  }
}

DXGI_FORMAT FormatOf(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  return desc.Format;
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

  // The texture as the helper opens it (its own NT handle, D3D12): the resource's format and its texels, row after row.
  DXGI_FORMAT Read(ID3D11Texture2D* texture, std::vector<uint8_t>* texels) {
    ComPtr<IDXGIResource1> resource;
    HANDLE handle = nullptr;
    ComPtr<ID3D12Resource> opened;
    if (FAILED(texture->QueryInterface(IID_PPV_ARGS(resource.GetAddressOf())))
        || FAILED(resource->CreateSharedHandle(nullptr, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, nullptr, &handle))) {
      return DXGI_FORMAT_UNKNOWN;
    }
    const HRESULT opened_result = device12->OpenSharedHandle(handle, IID_PPV_ARGS(opened.GetAddressOf()));
    CloseHandle(handle);
    if (FAILED(opened_result)) return DXGI_FORMAT_UNKNOWN;
    const D3D12_RESOURCE_DESC desc = opened->GetDesc();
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
    const D3D12_TEXTURE_COPY_LOCATION destination = {.pResource = readback.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
                                                     .PlacedFootprint = footprint};
    const D3D12_TEXTURE_COPY_LOCATION source = {.pResource = opened.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX,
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

// The helper's read of a two- or one-channel texture against the pattern (`sign` -1: frame generation motion's).
Compared Compare(DXGI_FORMAT format, const std::vector<uint8_t>& texels, bool motion, float sign) {
  Compared result;
  const bool half = format == DXGI_FORMAT_R16G16_FLOAT || format == DXGI_FORMAT_R16_FLOAT;
  const size_t channels = motion ? 2 : 1;
  const size_t texel_bytes = channels * (half ? 2 : 4);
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

// The helper's read of `texture` in `wanted`: exact for 32 bits, within one binary16 step (and not exact) for 16.
bool ReadsAsWritten(Gpu* gpu, ID3D11Texture2D* texture, DXGI_FORMAT wanted, bool motion, float sign, const char* name) {
  std::vector<uint8_t> texels;
  const DXGI_FORMAT format = gpu->Read(texture, &texels);
  const Compared compared = (format == wanted) ? Compare(format, texels, motion, sign) : Compared{};
  const bool half = wanted == DXGI_FORMAT_R16G16_FLOAT || wanted == DXGI_FORMAT_R16_FLOAT;
  std::printf("  %s: the helper opens %s (wanted %s), %zu texels: %zu exact, %zu within one binary16 step\n", name, FormatName(format),
              FormatName(wanted), compared.texels, compared.exact, compared.within_half_step);
  return format == wanted && compared.texels == size_t{W} * H
         && (half ? (compared.within_half_step == compared.texels && compared.exact < compared.texels) : compared.exact == compared.texels);
}

// The add-on's lines the batch's regex reads (names.json format_line, without its (?i): icase), in order.
std::vector<std::array<std::string, 2>> FormatLines() {
  static const std::regex FORMAT_LINE(R"(motion\W*(?:format\W*)?(R(?:16|32)G(?:16|32)_[A-Z]+).*?depth\W*(?:format\W*)?(R(?:16|32)_[A-Z]+))",
                                      std::regex::icase);
  std::vector<std::array<std::string, 2>> found;
  const std::unique_lock lock(log_mutex);
  for (const std::string& line : log_lines) {
    std::smatch match;
    if (line.find("[Total War]") != std::string::npos && std::regex_search(line, match, FORMAT_LINE)) {
      found.push_back({match[1].str(), match[2].str()});
      std::printf("  ReShade.log: %s\n", line.c_str());
    }
  }
  return found;
}

// The set at 3840 x 2160 in `motion_format` (the guides with Ray Reconstruction), its textures' formats.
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


  // R32G32_FLOAT where this GPU's D3D11 shares it (Prepare's own check), else the bridge's R16G16_FLOAT fallback.
  D3D11_FEATURE_DATA_FORMAT_SUPPORT2 support = {.InFormat = DXGI_FORMAT_R32G32_FLOAT};
  const bool shareable = SUCCEEDED(gpu.device->CheckFeatureSupport(D3D11_FEATURE_FORMAT_SUPPORT2, &support, sizeof(support)))
                         && (support.OutFormatSupport2 & D3D11_FORMAT_SUPPORT2_SHAREABLE) != 0;
  const bool wide = arm == "32";
  const DXGI_FORMAT asked_format = wide ? DXGI_FORMAT_R32G32_FLOAT : DXGI_FORMAT_R16G16_FLOAT;
  const DXGI_FORMAT motion_format = (wide && shareable) ? DXGI_FORMAT_R32G32_FLOAT : DXGI_FORMAT_R16G16_FLOAT;
  const DXGI_FORMAT depth_format = (arm == "switch") ? DXGI_FORMAT_R16_FLOAT : DXGI_FORMAT_R32_FLOAT;
  const bridge_api::PrepareOptions options = (arm == "nohost") ? bridge_api::PrepareOptions{} : bridge_api::PrepareOptions{.motion_format = asked_format};
  std::printf("arm %s: motion asked %s, made %s (R32G32_FLOAT shareable by NT handle here: %s), depth %s\n", arm.c_str(), FormatName(asked_format),
              FormatName(motion_format), shareable ? "yes" : "no", FormatName(depth_format));
  if (arm == "nohost") Check(bridge_api::PrepareOptions{}.motion_format == DXGI_FORMAT_R16G16_FLOAT, "a host without the row keeps R16G16_FLOAT");
  const auto said = [](const char* text) {
    const std::unique_lock lock(log_mutex);
    return std::count_if(log_lines.begin(), log_lines.end(), [text](const std::string& line) { return line.find(text) != std::string::npos; });
  };

  // 1. The set and its line.
  if (!PrepareSet(&gpu, options, false, motion_format, depth_format)) {
    Check(false, "the set made in the arm's formats (motion, depth)");
    const std::unique_lock lock(log_mutex);
    for (const std::string& line : log_lines) std::printf("  log: %s\n", line.c_str());
    return 1;
  }
  Check(true, "the set made in the arm's formats (motion, depth)");
  for (const ULONGLONG until = GetTickCount64() + 10000; bridge.shared != nullptr && bridge.shared->ready == 0 && GetTickCount64() < until;) Sleep(1);
  Check(bridge.shared != nullptr && bridge.shared->ready != 0, "the real helper ready within 10 s");
  auto lines = FormatLines();
  Check(lines.size() == 1 && lines[0][0] == FormatName(motion_format) && lines[0][1] == FormatName(depth_format),
        "one inputs line, the batch's regex reads the made formats");
  Check(said("does not share R32G32_FLOAT") == ((wide && !shareable) ? 1 : 0), "the fallback said once where it ran, else not");
  if (arm == "switch") Check(said("RENODX_TW_DLSS_INPUTS_16BIT=1") == 1, "the test switch said once");

  // 2. What the helper reads (the frame generation motion's slot unbound: its texture needs frame generation's set).
  WritePattern(&gpu, bridge.motion.uav.Get(), nullptr, bridge.depth.uav.Get());
  Check(gpu.Finish(), "the pattern written");
  Check(ReadsAsWritten(&gpu, bridge.motion.texture.Get(), motion_format, true, 1.f, "motion"), "the helper reads the motion as written");
  Check(ReadsAsWritten(&gpu, bridge.depth.texture.Get(), depth_format, false, 1.f, "depth"), "the helper reads the depth as written");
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
    Check(!ReadsAsWritten(&gpu, planted.Get(), DXGI_FORMAT_R32G32_FLOAT, true, 1.f, "CONTROL motion left 16-bit"),
          "CONTROL: a texture left 16-bit fails the exact check");
  }

  // 3. NVIDIA's DLSS on them.
  const bool evaluates = Evaluates(&gpu, false, 4);
  if (arm == "switch") std::printf("NGX with R16_FLOAT depth: %s\n", evaluates ? "evaluated" : "NOT evaluated");
  Check(evaluates, "DLSS evaluates every request on the arm's textures");
  if (wide && shareable) {
    // The live switch: to 16 bits and back, a new set and a line each, still evaluated.
    Check(PrepareSet(&gpu, {.motion_format = DXGI_FORMAT_R16G16_FLOAT}, false, DXGI_FORMAT_R16G16_FLOAT, depth_format),
          "live switch: a new set in R16G16_FLOAT");
    WritePattern(&gpu, bridge.motion.uav.Get(), nullptr, bridge.depth.uav.Get());
    Check(Evaluates(&gpu, false, 4), "live switch: DLSS evaluates on 16 bits");
    Check(PrepareSet(&gpu, options, false, motion_format, depth_format), "live switch: a new set in R32G32_FLOAT again");
    WritePattern(&gpu, bridge.motion.uav.Get(), nullptr, bridge.depth.uav.Get());
    Check(Evaluates(&gpu, false, 4), "live switch: DLSS evaluates on 32 bits again");
    lines = FormatLines();
    Check(lines.size() == 3 && lines[1][0] == "R16G16_FLOAT" && lines[2][0] == "R32G32_FLOAT", "a line at each switch, none between");
  } else if (wide) {
    // No 32-bit set here: asking 16 bits again keeps the same set (no new set, no line).
    Check(PrepareSet(&gpu, {.motion_format = DXGI_FORMAT_R16G16_FLOAT}, false, DXGI_FORMAT_R16G16_FLOAT, depth_format) && FormatLines().size() == 1,
          "live switch to 16 bits under the fallback: the same set, no line");
  }
  if (wide) {
    // Ray Reconstruction on the set with the guides (its D3D12 open takes the resources as they are).
    Check(PrepareSet(&gpu, options, true, motion_format, depth_format), "the guides' set in the made format");
    WritePattern(&gpu, bridge.motion.uav.Get(), nullptr, bridge.depth.uav.Get());
    Check(Evaluates(&gpu, true, 4), "Ray Reconstruction evaluates every request");
  }
  bridge_api::Shutdown();
  Sleep(1000);  // the helper's log closed with its end

  // The helper's log: the formats NGX got at the feature's creation, nothing refused.
  const std::string log = HelperLog();
  const std::string wanted = std::string("inputs: motion DXGI_FORMAT_") + FormatName(motion_format) + ", depth DXGI_FORMAT_" + FormatName(depth_format);
  for (size_t found = log.find("; created at "); found != std::string::npos; found = log.find("; created at ", found + 1)) {
    const size_t start = log.rfind('\n', found) + 1;
    std::printf("  helper log: %s\n", log.substr(start, log.find('\n', found) - start).c_str());
  }
  Check(log.find(wanted) != std::string::npos, "the helper's log: DLSS created with the made formats");
  Check(log.find("format or dimensions invalid") == std::string::npos && log.find("DLAA/DLSS creation failed") == std::string::npos,
        "the helper's log: no input refused, no DLSS creation failed");
  if (wide) Check(log.find("Ray Reconstruction opened in") != std::string::npos, "the helper's log: Ray Reconstruction opened");
  std::printf("%s: arm %s, %d failure(s)\n", failures == 0 ? "PASS" : "FAIL", arm.c_str(), failures);
  return failures == 0 ? 0 : 1;
}
