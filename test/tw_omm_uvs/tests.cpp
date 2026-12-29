// Which leaf triangles get a micromap (rt_omm_uvs.cs_6_5.hlsl, the helper's own shader, on the graphics card) against the same rule
// for the processor's bakes (rt_micromap_texels.hpp), RTX Remix's [NV: rtx_opacity_micromap_manager.cpp:820-863, :957-986, MIT]:
// 1. ten triangles whose answer is known;
// 2. 10,000 triangles (random, tiny, up to 4 texture widths, long and thin, far from 0, not finite) at the levels 8, 6 and 5 of
//    512 x 512 texels, and at level 8 of 2048 x 256 with at most 100,000 texels in a triangle's box: the same corners to the bit, the same
//    count, unknown opaque exactly at the refused ones' indices;
// 3. a mesh keeps its micromaps from 75 % kept triangles on;
// 4. a triangle with a severed corner: no texels, unknown opaque, and the count says so; the one beside it as ever.
// CONTROLS, must fail: the shader told one level less; without the limit; one that does not look at the severed corner's mark.
// omm_uvs.exe <rt_omm_uvs.cso> <the last control's .cso>
#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <limits>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "../../src/games/twattila/dlaa_helper/rt_corner_places.h"
#include "../../src/games/twattila/dlaa_helper/rt_micromap_texels.hpp"
#include "../tw_device.hpp"
#include "../tw_end_if_asked.hpp"

using Microsoft::WRL::ComPtr;
using namespace twattila::dlaa_helper;

namespace {

struct Rule {
  uint32_t level = 8;
  std::array<uint32_t, 2> texels = {512, 512};
  uint32_t texel_limit = UINT32_MAX;
};
constexpr uint32_t OTHER = 0x5Au;  // what the index buffer holds before: a kept triangle's stays

ComPtr<ID3D12Device> device;
ComPtr<ID3D12CommandQueue> queue;
ComPtr<ID3D12RootSignature> signature;
ComPtr<ID3D12PipelineState> pipeline;
int failures = 0;

void Say(const std::string& what, bool ok) {
  std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
  failures += ok ? 0 : 1;
}

void Need(HRESULT result, const char* what) {
  if (SUCCEEDED(result)) return;
  std::printf("%s: 0x%08lX\n", what, static_cast<unsigned long>(result));
  std::exit(2);
}

ComPtr<ID3D12Resource> Buffer(uint64_t bytes, D3D12_HEAP_TYPE heap, D3D12_RESOURCE_STATES state, D3D12_RESOURCE_FLAGS flags = D3D12_RESOURCE_FLAG_NONE) {
  const D3D12_HEAP_PROPERTIES properties = {.Type = heap};
  const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = bytes, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1, .SampleDesc = {1, 0},
                                    .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = flags};
  ComPtr<ID3D12Resource> buffer;
  Need(device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&buffer)), "buffer");
  return buffer;
}

struct Result {
  std::vector<uint32_t> corners;
  std::vector<uint32_t> indices;
  uint32_t kept = 0;
};

// The helper's two dispatches (BakeMicromapsOnGpu) over `corners` (three a triangle).
Result Run(const std::vector<uint32_t>& corners, const Rule& rule) {
  const uint32_t triangles = static_cast<uint32_t>(corners.size() / 3);
  const uint64_t corner_bytes = corners.size() * 4;
  const uint64_t index_bytes = uint64_t{triangles} * 4;
  const auto upload = Buffer(corner_bytes + index_bytes + 4, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
  uint8_t* data = nullptr;
  Need(upload->Map(0, nullptr, reinterpret_cast<void**>(&data)), "map");
  std::memcpy(data, corners.data(), corner_bytes);
  std::memset(data + corner_bytes, OTHER, index_bytes + 4);  // the count too: the first dispatch has to set it to 0
  upload->Unmap(0, nullptr);
  const auto written = Buffer(corner_bytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
  const auto rest = Buffer(index_bytes + 4, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);  // indices, count
  const auto readback = Buffer(corner_bytes + index_bytes + 4, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
  ComPtr<ID3D12CommandAllocator> allocator;
  ComPtr<ID3D12GraphicsCommandList> list;
  Need(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)), "allocator");
  Need(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list)), "list");
  const auto transition = [&](ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    const D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION, .Transition = {resource, 0, before, after}};
    list->ResourceBarrier(1, &barrier);
  };
  list->CopyBufferRegion(rest.Get(), 0, upload.Get(), corner_bytes, index_bytes + 4);
  transition(rest.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
  list->SetComputeRootSignature(signature.Get());
  list->SetPipelineState(pipeline.Get());
  list->SetComputeRootUnorderedAccessView(2, rest->GetGPUVirtualAddress() + index_bytes);
  for (const uint32_t indices : {0u, 1u}) {
    const std::array<uint32_t, 8> constants = {triangles, indices, rule.level, rule.texels[0] | (rule.texels[1] << 16), rule.texel_limit};
    list->SetComputeRootShaderResourceView(0, (indices == 0) ? upload->GetGPUVirtualAddress() : written->GetGPUVirtualAddress());
    list->SetComputeRootUnorderedAccessView(1, (indices == 0) ? written->GetGPUVirtualAddress() : rest->GetGPUVirtualAddress());
    list->SetComputeRoot32BitConstants(3, 8, constants.data(), 0);
    list->Dispatch((triangles + 63) / 64, 1, 1);
    if (indices == 0) {
      transition(written.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
      const D3D12_RESOURCE_BARRIER all = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV};
      list->ResourceBarrier(1, &all);
    }
  }
  transition(written.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE);
  transition(rest.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
  list->CopyBufferRegion(readback.Get(), 0, written.Get(), 0, corner_bytes);
  list->CopyBufferRegion(readback.Get(), corner_bytes, rest.Get(), 0, index_bytes + 4);
  Need(list->Close(), "close");
  ID3D12CommandList* lists[] = {list.Get()};
  tw_test::EndIfAsked();
  queue->ExecuteCommandLists(1, lists);
  ComPtr<ID3D12Fence> fence;
  Need(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "fence");
  queue->Signal(fence.Get(), 1);
  const HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  fence->SetEventOnCompletion(1, event);
  const bool done = WaitForSingleObject(event, 5000) == WAIT_OBJECT_0;
  CloseHandle(event);
  Need(done ? device->GetDeviceRemovedReason() : E_FAIL, "the card did not finish");
  Result result = {.corners = std::vector<uint32_t>(corners.size()), .indices = std::vector<uint32_t>(triangles)};
  Need(readback->Map(0, nullptr, reinterpret_cast<void**>(&data)), "map");
  std::memcpy(result.corners.data(), data, corner_bytes);
  std::memcpy(result.indices.data(), data + corner_bytes, index_bytes);
  std::memcpy(&result.kept, data + corner_bytes + index_bytes, 4);
  readback->Unmap(0, nullptr);
  return result;
}

uint32_t Pack(float u, float v) {
  using DirectX::PackedVector::XMConvertFloatToHalf;
  return XMConvertFloatToHalf(u) | (static_cast<uint32_t>(XMConvertFloatToHalf(v)) << 16);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) return 2;
  Need(D3D12CreateDevice(tw_test::Adapter().Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device)), "device");
  const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
  Need(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue)), "queue");
  const std::array<D3D12_ROOT_PARAMETER, 4> parameters = {{
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV, .Descriptor = {.ShaderRegister = 0}},
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {.ShaderRegister = 6}},
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {.ShaderRegister = 7}},
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, .Constants = {.ShaderRegister = 1, .Num32BitValues = 8}},
  }};
  const D3D12_ROOT_SIGNATURE_DESC root = {.NumParameters = static_cast<UINT>(parameters.size()), .pParameters = parameters.data()};
  ComPtr<ID3DBlob> blob, error;
  Need(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, &blob, &error), "root signature");
  Need(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&signature)), "root signature");
  const auto load = [](const char* path) {
    std::ifstream file(path, std::ios::binary);
    const std::vector<char> code{std::istreambuf_iterator<char>(file), {}};
    const D3D12_COMPUTE_PIPELINE_STATE_DESC pso = {.pRootSignature = signature.Get(), .CS = {code.data(), code.size()}};
    Need(device->CreateComputePipelineState(&pso, IID_PPV_ARGS(pipeline.ReleaseAndGetAddressOf())), path);
  };
  load(argv[1]);

  // 1. Two texels a micro-triangle's side and texture width at level 8; 16 at level 5.
  constexpr float NAN_VALUE = std::numeric_limits<float>::quiet_NaN();
  constexpr float INFINITE_VALUE = std::numeric_limits<float>::infinity();
  struct Known {
    const char* name;
    std::array<float, 6> uv;
    uint32_t level;
    bool kept;
    uint32_t texel_limit = UINT32_MAX;
  };
  constexpr std::array<Known, 12> KNOWN = {{{"one texture width", {0.f, 0.f, 1.f, 0.f, 0.f, 1.f}, 8, true},
                                            {"two widths, tiled leaves", {0.f, 0.f, 2.f, 0.f, 0.f, 2.f}, 8, true},
                                            {"four widths", {0.f, 0.f, 4.f, 0.f, 0.f, 4.f}, 8, false},
                                            {"one width at level 5", {0.f, 0.f, 1.f, 0.f, 0.f, 1.f}, 5, false},
                                            {"two widths, past 2", {5.f, 5.f, 7.f, 5.f, 5.f, 7.f}, 8, true},
                                            {"long and thin, 8 x 0.1 widths", {0.f, 0.f, 8.f, 0.f, 0.f, 0.1f}, 8, true},
                                            {"no area", {0.3f, 0.3f, 0.3f, 0.3f, 0.3f, 0.3f}, 8, true},
                                            {"no number", {0.f, 0.f, NAN_VALUE, 0.f, 0.f, 1.f}, 8, false},
                                            {"infinite", {0.f, 0.f, 1.f, INFINITE_VALUE, 0.f, 1.f}, 8, false},
                                            {"the largest halves", {-65504.f, 0.f, 65504.f, 0.f, 0.f, 1.f}, 8, false},
                                            {"one width, 513 x 513 allowed", {0.f, 0.f, 1.f, 0.f, 0.f, 1.f}, 8, true, 513 * 513},
                                            {"one width, a texel less allowed", {0.f, 0.f, 1.f, 0.f, 0.f, 1.f}, 8, false, (513 * 513) - 1}}};
  for (const Known& known : KNOWN) {
    const std::vector<uint32_t> corners = {Pack(known.uv[0], known.uv[1]), Pack(known.uv[2], known.uv[3]), Pack(known.uv[4], known.uv[5])};
    std::vector<uint32_t> processor = corners;
    const uint32_t kept = CollapseTriangles(processor, known.level, {512, 512}, known.texel_limit);
    const Result card = Run(corners, {.level = known.level, .texel_limit = known.texel_limit});
    Say(std::string(known.name) + ": " + (known.kept ? "kept" : "refused"),
        kept == (known.kept ? 1u : 0u) && card.kept == kept && card.corners == processor && processor[0] == (known.kept ? corners[0] : COLLAPSED_CORNER));
  }

  // 2.
  std::mt19937 random(1613);
  std::uniform_real_distribution<float> uniform(-1.f, 1.f);
  std::vector<uint32_t> corners;
  for (uint32_t triangle = 0; triangle < 10000; ++triangle) {
    const uint32_t kind = triangle % 6;
    const float reach = (kind == 1) ? 0.001f : (kind == 5) ? 0.5f : 4.f * std::fabs(uniform(random));
    const float place = (kind == 4) ? 3000.f : 2.f;
    const std::array<float, 2> first = {place * uniform(random), place * uniform(random)};
    for (uint32_t corner = 0; corner < 3; ++corner) {
      float u = first[0] + (corner == 0 ? 0.f : reach * uniform(random));
      const float v = first[1] + (corner == 0 ? 0.f : reach * uniform(random) * (kind == 3 ? 0.02f : 1.f));
      if (kind == 5 && triangle % 5 == corner) u = (triangle % 2 == 0) ? NAN_VALUE : ((triangle % 4 == 1) ? INFINITE_VALUE : 65504.f);
      corners.push_back(Pack(u, v));
    }
  }
  for (const Rule& rule : {Rule{}, Rule{.level = 6}, Rule{.level = 5}, Rule{.texels = {2048, 256}, .texel_limit = 100000}}) {
    std::vector<uint32_t> processor = corners;
    const uint32_t kept = CollapseTriangles(processor, rule.level, rule.texels, rule.texel_limit);
    const auto unlike = [&](const Result& card) {
      uint32_t count = 0;
      for (size_t triangle = 0; triangle < card.indices.size(); ++triangle) {
        const bool refused = processor[triangle * 3] == COLLAPSED_CORNER && processor[(triangle * 3) + 1] == COLLAPSED_CORNER;
        const bool same = std::equal(processor.begin() + (triangle * 3), processor.begin() + (triangle * 3) + 3, card.corners.begin() + (triangle * 3));
        count += (same && card.indices[triangle] == (refused ? MICROMAP_UNKNOWN_OPAQUE : (OTHER * 0x01010101u))) ? 0 : 1;
      }
      return count;
    };
    const Result card = Run(corners, rule);
    const std::string name = "level " + std::to_string(rule.level) + ", " + std::to_string(rule.texels[0]) + " x " + std::to_string(rule.texels[1]);
    Say(name + ": " + std::to_string(kept) + " of 10000 kept, the card counts " + std::to_string(card.kept) + ", " + std::to_string(unlike(card)) + " unlike",
        card.kept == kept && unlike(card) == 0 && kept > 1000 && kept < 9500);
    Rule other = rule;
    --other.level;
    const uint32_t planted = unlike(Run(corners, other));
    Say("CONTROL one level less told: " + std::to_string(planted) + " unlike", planted > 100);
    if (rule.texel_limit != UINT32_MAX) {
      other = rule;
      other.texel_limit = UINT32_MAX;
      const uint32_t unlimited = unlike(Run(corners, other));
      Say("CONTROL no limit told: " + std::to_string(unlimited) + " unlike", unlimited > 100);
    }
  }

  // 3.
  Say("75 of 100 kept is enough, 74 is not", EnoughTrianglesKept(75, 100) && !EnoughTrianglesKept(74, 100) && EnoughTrianglesKept(3, 4) && !EnoughTrianglesKept(0, 1));
  // 4.
  {
    const std::vector<uint32_t> corners = {Pack(0.f, 0.f), Pack(1.f, 0.f), Pack(0.f, 1.f), Pack(0.f, 0.f), RT_SEVERED_UV, Pack(0.f, 1.f)};
    const Result card = Run(corners, {.level = 8});
    Say("a severed corner: the count says so, one triangle kept", card.kept == (KEPT_SEVERED | 1u));
    Say("the triangle beside it: its own corners, its own index", std::equal(corners.begin(), corners.begin() + 3, card.corners.begin()) && card.indices[0] == OTHER * 0x01010101u);
    Say("the severed one: no texels, unknown opaque",
        card.corners[3] == 0xC201C201u && card.corners[4] == 0xC201C201u && card.corners[5] == 0xC201C201u && card.indices[1] == MICROMAP_UNKNOWN_OPAQUE);
    load(argv[2]);
    const Result unmarked = Run(corners, {.level = 8});
    Say("CONTROL the mark not looked at: the count does not say so", unmarked.kept == 1u && unmarked.corners[3] != 0xC201C201u);
  }
  Say("the device stands", device->GetDeviceRemovedReason() == S_OK);
  std::printf(failures == 0 ? "PASS\n" : "FAILED (%d)\n", failures);
  return failures == 0 ? 0 : 1;
}
