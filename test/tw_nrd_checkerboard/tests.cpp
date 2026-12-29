// Half the paths with NRD's checkerboard: the pixels the helper traces (rt_checkerboard.hlsli over nrd_settings.hpp NrdCheckerboardField) are the
// ones NRD's BLACK holds light for (MathLib's CheckerBoard) and the ones RTXDI's passes take as active, frame for frame; every place of the half
// wide picture lies in RTXDI's half wide reservoirs, odd widths too. On the card. Planted faults, each must be seen: WHITE, a field from a counter
// one behind. tests.exe <fields.dxil>
#define NOMINMAX
#include <d3d12.h>
#include <windows.h>
#include <wrl/client.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <utility>
#include <vector>

#include <Rtxdi/RtxdiUtils.h>

#include "../../src/games/twattila/nrd_settings.hpp"
#include "../tw_end_if_asked.hpp"

using Microsoft::WRL::ComPtr;

static constexpr uint32_t ROWS = 8;
static constexpr std::array<const char*, ROWS> NAMES = {"traced", "unlike NRD's", "unlike RTXDI's", "place unlike RTXDI's", "place and back", "pixel unlike RTXDI's",
                                                        "outside the reservoirs", "no traced neighbour"};

struct Case {
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t frame_index = 0;
  uint32_t field = 0;
  uint32_t held = 0;
  uint32_t block_row_pitch = 0;
  uint32_t array_pitch = 0;
};

static void Need(HRESULT result, const char* what) {
  if (FAILED(result)) {
    std::printf("FAIL setup: %s 0x%08lX\n", what, static_cast<unsigned long>(result));
    std::exit(2);
  }
}

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  std::ifstream file(argv[1], std::ios::binary);
  const std::vector<char> code((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
  ComPtr<ID3D12Device> device;
  Need(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device)), "device");
  const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_COMPUTE};
  ComPtr<ID3D12CommandQueue> queue;
  ComPtr<ID3D12CommandAllocator> allocator;
  ComPtr<ID3D12GraphicsCommandList> list;
  ComPtr<ID3D12Fence> fence;
  Need(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue)), "queue");
  Need(device->CreateCommandAllocator(queue_desc.Type, IID_PPV_ARGS(&allocator)), "allocator");
  Need(device->CreateCommandList(0, queue_desc.Type, allocator.Get(), nullptr, IID_PPV_ARGS(&list)), "list");
  Need(list->Close(), "close");
  Need(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)), "fence");
  const std::array<D3D12_ROOT_PARAMETER, 2> parameters = {{
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, .Constants = {.Num32BitValues = sizeof(Case) / 4}},
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV},
  }};
  const D3D12_ROOT_SIGNATURE_DESC root_desc = {.NumParameters = static_cast<UINT>(parameters.size()), .pParameters = parameters.data()};
  ComPtr<ID3DBlob> blob;
  ComPtr<ID3D12RootSignature> root;
  Need(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr), "root blob");
  Need(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root)), "root");
  const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline_desc = {.pRootSignature = root.Get(), .CS = {code.data(), code.size()}};
  ComPtr<ID3D12PipelineState> pipeline;
  Need(device->CreateComputePipelineState(&pipeline_desc, IID_PPV_ARGS(&pipeline)), "pipeline");
  const auto buffer = [&](D3D12_HEAP_TYPE type, D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state) {
    const D3D12_HEAP_PROPERTIES heap = {.Type = type};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = 256, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1,
                                      .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = flags};
    ComPtr<ID3D12Resource> made;
    Need(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&made)), "buffer");
    return made;
  };
  const ComPtr<ID3D12Resource> counts = buffer(D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON);
  const ComPtr<ID3D12Resource> zeros = buffer(D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ);
  const ComPtr<ID3D12Resource> read = buffer(D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
  uint64_t value = 0;
  const auto run = [&](const Case& data) {
    Need(allocator->Reset(), "reset");
    Need(list->Reset(allocator.Get(), pipeline.Get()), "reset list");
    const auto barrier = [&](D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
      const D3D12_RESOURCE_BARRIER transition = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION, .Transition = {.pResource = counts.Get(), .StateBefore = before, .StateAfter = after}};
      list->ResourceBarrier(1, &transition);
    };
    list->CopyBufferRegion(counts.Get(), 0, zeros.Get(), 0, 256);
    barrier(D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    list->SetComputeRootSignature(root.Get());
    list->SetComputeRoot32BitConstants(0, sizeof(Case) / 4, &data, 0);
    list->SetComputeRootUnorderedAccessView(1, counts->GetGPUVirtualAddress());
    list->Dispatch((data.width + 7) / 8, (data.height + 7) / 8, 1);
    barrier(D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyBufferRegion(read.Get(), 0, counts.Get(), 0, 256);
    Need(list->Close(), "close");
    ID3D12CommandList* lists[] = {list.Get()};
    tw_test::EndIfAsked();
    queue->ExecuteCommandLists(1, lists);
    Need(queue->Signal(fence.Get(), ++value), "signal");
    Need(fence->SetEventOnCompletion(value, nullptr), "wait");
    std::array<uint32_t, ROWS> found = {};
    void* mapped = nullptr;
    Need(read->Map(0, nullptr, &mapped), "map");
    std::memcpy(found.data(), mapped, sizeof(found));
    read->Unmap(0, nullptr);
    return found;
  };
  const auto case_of = [](uint32_t width, uint32_t height, uint32_t frame_index) {
    const RTXDI_ReservoirBufferParameters layout = rtxdi::CalculateReservoirBufferParameters(width, height, rtxdi::CheckerboardMode::Black);
    return Case{.width = width, .height = height, .frame_index = frame_index, .field = twattila::NrdCheckerboardField(frame_index),
                .block_row_pitch = layout.reservoirBlockRowPitch, .array_pitch = layout.reservoirArrayPitch};
  };
  int failed = 0;
  for (const auto& [width, height] : {std::array<uint32_t, 2>{64, 64}, std::array<uint32_t, 2>{641, 361}}) {
    for (uint32_t frame_index = 0; frame_index < 4; ++frame_index) {
      const std::array<uint32_t, ROWS> found = run(case_of(width, height, frame_index));
      // Half of an odd count: one more in the frames whose field holds the first corner.
      const uint32_t half = ((width * height) + (((frame_index & 1u) == 0) ? 1u : 0u)) / 2;
      bool good = found[0] == half;
      for (uint32_t row = 1; row < ROWS; ++row) good = good && found[row] == 0;
      failed += (good ? 0 : 1);
      std::printf("%s %u x %u frame %u:", (good ? "PASS" : "FAIL"), width, height, frame_index);
      for (uint32_t row = 0; row < ROWS; ++row) std::printf(" %s %u;", NAMES[row], found[row]);
      std::printf("\n");
    }
  }
  Case white = case_of(641, 361, 1);
  white.held = 1;
  Case behind = case_of(641, 361, 1);
  behind.field = twattila::NrdCheckerboardField(0);
  for (const auto& [name, planted] : {std::pair<const char*, Case>{"NRD's WHITE", white}, std::pair<const char*, Case>{"a counter one behind", behind}}) {
    const uint32_t seen = run(planted)[1];
    const bool caught = seen == planted.width * planted.height;
    failed += (caught ? 0 : 1);
    std::printf("%s planted %s: %u pixels unlike NRD's\n", (caught ? "PASS" : "FAIL"), name, seen);
  }
  std::printf("%s\n", (failed == 0) ? "ALL PASS" : "FAILED");
  return (failed == 0) ? 0 : 1;
}
