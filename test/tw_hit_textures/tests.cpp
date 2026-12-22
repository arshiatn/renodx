/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The hit materials' textures between two processes (R-2386 S3; design d_hit_materials_1220.md T1 / T9 with its check's M1 to
// M3): the add-on's page writer and the helper's texture manager as they ship, over the real bridge (its process, block,
// shared fence, BeforeSharedWrites). This exe is the game; its copy renodx-tw-dlaa64.exe is the helper. Bars, written before
// any run:
//   flat     600 frames, no wait on the processor in either part, 64 textures of one colour = number + version, each written
//            anew or given another size every 8 to 16 frames, all read by a trace each frame: 0 wrong colours; a texture is
//            there in the frame of its first draw; a change is seen at most 2 + ceil(q / 8) frames after it was asked, q the
//            changes on their way then. flat_a: the game's bytes; flat_b: decoded; flat_none: two of five requests without a
//            result, so that after the second the game's GPU waits for the helper only in BeforeSharedWrites.
//   lost     as flat_a, every 20th request finds no trace and its list is never read: 0 wrong colours, all right at the end.
//   bytes    random bytes, every page format, sRGB and not, mips that are no whole blocks, a mip larger than a page, array
//            layers: 0 wrong bytes on every mip (bytes_b: no 8-bit code off by more than one).
//   life     the same bytes made again take the same id and copy, one of two alike written gets its own again, what the game
//            lets go of goes, a fresh texture manager gets everything again, a new map: 0 wrong bytes after each.
//   memory   1 GiB, 144 of 260 textures (1,386 MiB) in view, another 144 from frame 600 on: never above the budget, what
//            D3D12 says is alive = what is counted, the process grown by that within 5 %, at the end each texture in view as
//            the policy asked. Then 512 MiB: under it within 60 frames, never more than 85 MiB above where it stood. The
//            budget with the game's own use.
// Planted faults (cell:fault), each of which must fail its own bar: nowait, freed, descriptor, index; record, larger, game.
// The order each fault needs is forced: every trace is held until the helper recorded the list after it.
#include "../no_dialogs.hpp"

#include <d3d11_4.h>
#include <d3d12.h>
#include <dxgi1_6.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <deque>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "src/games/twattila/dlaa_bridge.hpp"
#include "src/games/twattila/dlaa_helper/rt_hit_textures.hpp"
#include "src/games/twattila/hit_texture_pages.hpp"
#include "trace.h"

extern "C" __declspec(dllexport) const char* const NAME = "TW hit textures test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }

namespace {
namespace bridge_api = twattila::dlaa_bridge;
namespace hit = twattila::hit_textures;
using Fault = twattila::dlaa_helper::HitTextureFault;
using Microsoft::WRL::ComPtr;

constexpr uint32_t MAX_FRAMES = 1600;
constexpr uint32_t MAX_TEXTURES = 300;
constexpr uint32_t FAULT_NO_WAIT = 100;

[[noreturn]] void End(const char* what, HRESULT result = S_OK) {
  std::printf("FAIL: %s (0x%08lX)\n", what, static_cast<unsigned long>(result));
  std::fflush(stdout);
  std::_Exit(3);
}
void Check(HRESULT result, const char* what) {
  if (FAILED(result)) End(what, result);
}

struct Plan {
  DXGI_FORMAT format = DXGI_FORMAT_BC1_UNORM;
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t mips = 0;
};
struct Expected {
  uint32_t id = 0;
  uint32_t number = 0;
  uint32_t version = 0;
  Plan plan;
};
enum Command : uint32_t { TRACE, NO_TRACE, COMPARE, FRESH_MANAGER };

struct TestBlock {
  uint32_t fault = 0;
  uint32_t flat = 0;
  uint32_t frame = 0;
  uint32_t command = TRACE;
  uint32_t no_result = 0;
  uint32_t first_id = 0;
  uint32_t count = 0;
  uint32_t view_first = 0;
  uint32_t view_count = 0;
  float unit_level = 0.f;
  uint64_t budget = 0;
  uint64_t card = 0;
  uint32_t targets_given = 0;
  std::array<std::array<uint8_t, MAX_TEXTURES>, MAX_FRAMES> targets = {};
  std::array<std::array<uint16_t, MAX_TEXTURES>, MAX_FRAMES> versions = {};
  std::array<Plan, MAX_TEXTURES> plans = {};
  uint32_t expected_count = 0;
  std::array<Expected, MAX_TEXTURES> expected = {};
  // The helper's.
  uint32_t traces_read = 0;
  uint32_t wrong_colours = 0;
  uint32_t missing = 0;
  uint32_t late = 0;
  uint32_t worst_late = 0;
  uint32_t most_changes = 0;
  uint32_t freed_in_flight = 0;
  uint64_t wrong_bytes = 0;
  uint32_t compared_mips = 0;
  uint32_t settled = 0;
  uint32_t resident = 0;
  uint32_t not_as_asked = 0;  // in view, another size than the policy's
  uint32_t not_whole = 0;     // in view, without its mip 0
  uint64_t used = 0;
  uint64_t alive = 0;
  uint64_t budget_seen = 0;
  uint64_t process_grown = 0;
  double record_ms = 0;
  double record_ms_most = 0;
  uint32_t records = 0;
  uint32_t messages = 0;  // the debug layer's errors and warnings (-Validate)
};

uint32_t UnitTexels(DXGI_FORMAT format) { return hit::PAGES[hit::FamilyOf(format).kind].unit_texels; }
uint32_t UnitBytes(DXGI_FORMAT format) { return hit::PAGES[hit::FamilyOf(format).kind].unit_bytes; }

// A mip's bytes, the same in both processes. Flat: every texel one colour, 6 bits of the number and 10 of the version.
std::vector<uint8_t> MipBytes(const Plan& plan, uint32_t number, uint32_t version, uint32_t mip, bool flat) {
  const hit::Box units = hit::MipUnits(plan.width, plan.height, mip, UnitTexels(plan.format));
  const uint32_t unit = UnitBytes(plan.format);
  std::vector<uint8_t> bytes(size_t{units.width} * units.height * unit);
  if (flat) {
    const auto code = static_cast<uint16_t>((number << 10u) | version);
    for (size_t at = 0; at < bytes.size(); at += unit) {
      uint8_t* block = bytes.data() + at;
      if (unit == 4) {
        block[0] = static_cast<uint8_t>(code);
        block[1] = static_cast<uint8_t>(code >> 8u);
        block[3] = 255;
      } else {
        if (unit == 16) block[0] = 255;
        std::memcpy(block + unit - 8, &code, 2);
      }
    }
    return bytes;
  }
  std::mt19937_64 random((uint64_t{number} << 40u) ^ (uint64_t{version} << 20u) ^ mip ^ 2386u);
  for (size_t at = 0; at + 8 <= bytes.size(); at += 8) {
    const uint64_t value = random();
    std::memcpy(bytes.data() + at, &value, 8);
  }
  for (size_t at = bytes.size() / 8 * 8; at < bytes.size(); ++at) bytes[at] = static_cast<uint8_t>(random());
  return bytes;
}
uint32_t FlatCode(DXGI_FORMAT format, const float* value) {
  if (UnitBytes(format) == 4) return static_cast<uint32_t>(std::lround(value[2] * 255.f)) | (static_cast<uint32_t>(std::lround(value[1] * 255.f)) << 8u);
  return (static_cast<uint32_t>(std::lround(value[0] * 31.f)) << 11u) | (static_cast<uint32_t>(std::lround(value[1] * 63.f)) << 5u)
         | static_cast<uint32_t>(std::lround(value[2] * 31.f));
}

template <typename T>
T* MapBlock(const std::wstring& name, bool make) {
  const HANDLE mapping = make ? CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(T), name.c_str()) : OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, name.c_str());
  return (mapping != nullptr) ? static_cast<T*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(T))) : nullptr;
}
std::wstring TestName(uint32_t process) { return L"Local\\RenoDX_TW_hit_textures_test_" + std::to_wstring(process); }

// ---------------------------------------------------------------- the helper

struct Seen {
  float value[4];
  uint32_t found;
  uint32_t first_mip;
  uint32_t unused[2];
};

class Helper {
 public:
  explicit Helper(uint32_t game) : game_(game) {
    const std::wstring name = L"Local\\RenoDX_TW_DLAA_" + std::to_wstring(game);
    shared_ = MapBlock<bridge_api::Shared>(name, false);
    test_ = MapBlock<TestBlock>(TestName(game), false);
    done_ = OpenEventW(EVENT_MODIFY_STATE, FALSE, (name + L"_done").c_str());
    request_ = OpenEventW(SYNCHRONIZE, FALSE, (name + L"_request").c_str());
    if (shared_ == nullptr || test_ == nullptr || done_ == nullptr || request_ == nullptr) End("helper: the bridge's objects");
    ComPtr<ID3D12Debug> debug;
    if (GetEnvironmentVariableW(L"RENODX_TW_TEST_VALIDATE", nullptr, 0) != 0) {
      Check(D3D12GetDebugInterface(IID_PPV_ARGS(&debug)), "D3D12's debug layer");
      debug->EnableDebugLayer();
      ComPtr<ID3D12DeviceRemovedExtendedDataSettings> dred;
      Check(D3D12GetDebugInterface(IID_PPV_ARGS(&dred)), "DRED");
      dred->SetAutoBreadcrumbsEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
      dred->SetPageFaultEnablement(D3D12_DRED_ENABLEMENT_FORCED_ON);
    }
    ComPtr<IDXGIFactory4> factory;
    Check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "helper factory");
    const LUID luid = {shared_->adapter_luid_low, shared_->adapter_luid_high};
    Check(factory->EnumAdapterByLuid(luid, IID_PPV_ARGS(&adapter_)), "helper adapter");
    Check(D3D12CreateDevice(adapter_.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device_)), "helper device");
    device_.As(&messages_);  // with the debug layer only
    const D3D12_COMMAND_QUEUE_DESC queue = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
    Check(device_->CreateCommandQueue(&queue, IID_PPV_ARGS(&queue_)), "helper queue");
    Check(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&own_)), "helper fence");
    Check(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&hold_)), "helper hold");
    const D3D12_DESCRIPTOR_HEAP_DESC heap = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = 8 + twattila::dlaa_helper::HitTextures::DESCRIPTORS,
                                             .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    Check(device_->CreateDescriptorHeap(&heap, IID_PPV_ARGS(&heap_)), "helper heap");
    const auto& ranges = twattila::dlaa_helper::HitTextures::RANGES;
    const std::array<D3D12_ROOT_PARAMETER, 3> parameters = {{
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, .Constants = {.Num32BitValues = 5}},
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_UAV, .Descriptor = {}},
        {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, .DescriptorTable = {static_cast<UINT>(ranges.size()), ranges.data()}},
    }};
    const D3D12_STATIC_SAMPLER_DESC sampler = {.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP, .AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
                                               .AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP, .ComparisonFunc = D3D12_COMPARISON_FUNC_NEVER, .MaxLOD = D3D12_FLOAT32_MAX};
    const D3D12_ROOT_SIGNATURE_DESC desc = {static_cast<UINT>(parameters.size()), parameters.data(), 1, &sampler};
    ComPtr<ID3DBlob> blob;
    Check(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, nullptr), "root signature");
    Check(device_->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(&root_)), "root signature");
    const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline = {.pRootSignature = root_.Get(), .CS = {TRACE_SHADER, sizeof(TRACE_SHADER)}};
    Check(device_->CreateComputePipelineState(&pipeline, IID_PPV_ARGS(&pipeline_)), "trace pipeline");
    MakeBuffer(MAX_TEXTURES * sizeof(Seen), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, &seen_);
    start_usage_ = Usage();
    Fresh();
  }

  int Run() {
    shared_->ready = bridge_api::READY_WARMED;
    SetEvent(done_);
    const HANDLE game = OpenProcess(SYNCHRONIZE, FALSE, game_);
    const std::array<HANDLE, 2> handles = {request_, game};
    for (;;) {
      const DWORD woken = WaitForMultipleObjects(2, handles.data(), FALSE, 50);
      if (woken == WAIT_OBJECT_0 + 1) return 0;
      if (woken == WAIT_TIMEOUT) {
        hold_->Signal(value_);  // no list follows: the last trace may run
        continue;
      }
      if (woken != WAIT_OBJECT_0) return 1;
      if (shared_->generation != generation_ && shared_->fence != 0) {
        Check(device_->OpenSharedHandle(reinterpret_cast<HANDLE>(static_cast<uintptr_t>(shared_->fence)), IID_PPV_ARGS(fence_.ReleaseAndGetAddressOf())), "shared fence");
      }
      generation_ = shared_->generation;
      if (shared_->color == 0) {
        shared_->evaluated = 0;
        shared_->done_value = shared_->value;
        SetEvent(done_);
        continue;
      }
      const bool ran = Request();
      ReadMessages();
      if (const HRESULT removed = device_->GetDeviceRemovedReason(); FAILED(removed)) Removed(removed);
      shared_->fence_generation = generation_;
      shared_->fence_completed = fence_->GetCompletedValue();
      shared_->evaluated = (ran && test_->no_result == 0) ? 1u : 0u;
      shared_->done_value = shared_->value + 1;
      SetEvent(done_);
    }
  }

 private:
  struct Slot {
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList2> list;
    ComPtr<ID3D12Resource> readback;
    const Seen* seen = nullptr;
    uint64_t value = 0;
    bool traced = false;
    uint32_t frame = 0;
    uint32_t changes = 0;
  };

  [[noreturn]] void Removed(HRESULT reason) {
    ComPtr<ID3D12DeviceRemovedExtendedData> dred;
    D3D12_DRED_AUTO_BREADCRUMBS_OUTPUT crumbs = {};
    D3D12_DRED_PAGE_FAULT_OUTPUT fault = {};
    if (SUCCEEDED(device_.As(&dred)) && SUCCEEDED(dred->GetAutoBreadcrumbsOutput(&crumbs)) && SUCCEEDED(dred->GetPageFaultAllocationOutput(&fault))) {
      for (const auto* node = crumbs.pHeadAutoBreadcrumbNode; node != nullptr; node = node->pNext) {
        const uint32_t reached = (node->pLastBreadcrumbValue != nullptr ? *node->pLastBreadcrumbValue : 0);
        if (reached == node->BreadcrumbCount) continue;
        std::printf("  DRED: a list stopped at %u of %u, op %d\n", reached, node->BreadcrumbCount, (reached < node->BreadcrumbCount ? static_cast<int>(node->pCommandHistory[reached]) : -1));
      }
      std::printf("  DRED: page fault at 0x%llX\n", fault.PageFaultVA);
      for (const auto* node = fault.pHeadRecentFreedAllocationNode; node != nullptr; node = node->pNext) std::printf("  DRED: freed there: type %d\n", static_cast<int>(node->AllocationType));
    }
    End("helper: its device is gone", reason);
  }

  void ReadMessages() {
    if (!messages_) return;
    for (UINT64 index = 0; index < messages_->GetNumStoredMessages(); ++index) {
      SIZE_T bytes = 0;
      messages_->GetMessage(index, nullptr, &bytes);
      std::vector<uint8_t> data(bytes);
      auto* message = reinterpret_cast<D3D12_MESSAGE*>(data.data());
      if (FAILED(messages_->GetMessage(index, message, &bytes)) || message->Severity > D3D12_MESSAGE_SEVERITY_WARNING) continue;
      constexpr int NOT_SMALL = 1380;  // the answer to asking for D3D12's 4 KiB alignment, which D3D12 itself says to try first
      if (static_cast<int>(message->ID) == NOT_SMALL) continue;
      if (++test_->messages <= 10) std::printf("  D3D12 #%d: %.400s\n", static_cast<int>(message->ID), message->pDescription);
    }
    messages_->ClearStoredMessages();
  }

  void Fresh() {
    if (manager_) {
      Finish();
      freed_before_ += manager_->test_freed_in_flight_;
    }
    manager_ = std::make_unique<twattila::dlaa_helper::HitTextures>();
    manager_->fault_ = (test_->fault < FAULT_NO_WAIT) ? static_cast<Fault>(test_->fault) : Fault::NONE;
  }

  void MakeBuffer(uint64_t bytes, D3D12_HEAP_TYPE type, D3D12_RESOURCE_FLAGS flags, ComPtr<ID3D12Resource>* buffer) {
    const D3D12_HEAP_PROPERTIES heap = {.Type = type};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = bytes, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1,
                                      .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = flags};
    Check(device_->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, (type == D3D12_HEAP_TYPE_READBACK) ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_COMMON,
                                           nullptr, IID_PPV_ARGS(buffer->ReleaseAndGetAddressOf())), "helper buffer");
  }

  uint64_t Usage() const {
    DXGI_QUERY_VIDEO_MEMORY_INFO info = {};
    adapter_->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info);
    return info.CurrentUsage;
  }

  // The test's own wait, between runs only.
  void Finish() {
    hold_->Signal(value_);
    const ULONGLONG until = GetTickCount64() + 5000;
    while (own_->GetCompletedValue() < value_) {
      if (GetTickCount64() > until) End("helper: its GPU work did not end in 5 s");
      Sleep(0);
    }
  }

  // The traces the GPU is done with against what the game had asked for.
  void Read(Slot* slot) {
    if (!std::exchange(slot->traced, false)) return;
    ++test_->traces_read;
    test_->most_changes = std::max(test_->most_changes, slot->changes);
    if (test_->flat == 0) return;
    const uint32_t allowed = 2 + ((slot->changes + 7) / 8);
    for (uint32_t index = 0; index < test_->count; ++index) {
      const Seen& seen = slot->seen[index];
      if (test_->versions[slot->frame][index] == 0) continue;  // not drawn yet
      if (seen.found == 0) {
        ++test_->missing;
        continue;
      }
      const uint32_t code = FlatCode(test_->plans[index].format, seen.value);
      const uint32_t version = code & 1023u;
      if ((code >> 10u) != index || version == 0 || version > test_->versions[slot->frame][index]) {
        ++test_->wrong_colours;
        continue;
      }
      uint32_t behind = 0;
      while (behind < slot->frame && test_->versions[slot->frame - behind][index] > version) ++behind;
      uint32_t size_behind = 0;
      while (size_behind < slot->frame && test_->targets[slot->frame - size_behind][index] != seen.first_mip) ++size_behind;
      test_->worst_late = std::max({test_->worst_late, behind, size_behind});
      test_->late += (std::max(behind, size_behind) > allowed) ? 1u : 0u;
    }
  }

  bool Request() {
    for (Slot& slot : slots_) {
      if (slot.value <= own_->GetCompletedValue()) Read(&slot);
    }
    const uint64_t value = shared_->value;
    if (test_->command == NO_TRACE) {
      queue_->Wait(fence_.Get(), value);
      queue_->Signal(fence_.Get(), value + 1);
      return false;
    }
    if (test_->command == FRESH_MANAGER) Fresh();
    auto slot = std::ranges::find_if(slots_, [&](const Slot& candidate) { return candidate.value <= own_->GetCompletedValue(); });
    if (slot == slots_.end()) {
      slot = slots_.insert(slots_.end(), Slot{});
      Check(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&slot->allocator)), "allocator");
      Check(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, slot->allocator.Get(), nullptr, IID_PPV_ARGS(&slot->list)), "list");
      Check(slot->list->Close(), "list");
      MakeBuffer(MAX_TEXTURES * sizeof(Seen), D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_FLAG_NONE, &slot->readback);
      void* mapped = nullptr;
      Check(slot->readback->Map(0, nullptr, &mapped), "map");
      slot->seen = static_cast<const Seen*>(mapped);
    }
    Check(slot->allocator->Reset(), "allocator");
    Check(slot->list->Reset(slot->allocator.Get(), nullptr), "list");
    auto* list = slot->list.Get();

    manager_->Open(device_.Get(), adapter_.Get(), game_, heap_.Get(), 8);
    manager_->test_budget_ = test_->budget;
    manager_->test_card_ = test_->card;
    manager_->test_targets_ = test_->targets_given != 0;
    if (test_->targets_given != 0) {
      manager_->test_first_mip_.assign(test_->first_id, 0);
      manager_->test_first_mip_.insert(manager_->test_first_mip_.end(), test_->targets[test_->frame].begin(), test_->targets[test_->frame].end());
    }
    LARGE_INTEGER frequency;
    LARGE_INTEGER before;
    LARGE_INTEGER after;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&before);
    manager_->Record(list, value_ + 1, own_->GetCompletedValue());
    QueryPerformanceCounter(&after);
    const double ms = static_cast<double>(after.QuadPart - before.QuadPart) * 1000. / static_cast<double>(frequency.QuadPart);
    test_->record_ms += ms;
    test_->record_ms_most = std::max(test_->record_ms_most, ms);
    ++test_->records;

    slot->traced = manager_->Live() && test_->count != 0;
    slot->frame = test_->frame;
    slot->changes = 0;
    if (slot->traced) {
      manager_->TestTraced(value_ + 1);
      for (uint32_t index = 0; index < test_->count && test_->targets_given != 0; ++index) {
        const uint32_t id = test_->first_id + index;
        slot->changes += (manager_->TestResident(id) && manager_->TestFirst(id) != test_->targets[test_->frame][index]) ? 1u : 0u;
      }
      ID3D12DescriptorHeap* heaps[] = {heap_.Get()};
      list->SetDescriptorHeaps(1, heaps);
      list->SetComputeRootSignature(root_.Get());
      list->SetPipelineState(pipeline_.Get());
      const std::array<uint32_t, 5> constants = {test_->first_id, test_->count, test_->view_first, test_->view_count, std::bit_cast<uint32_t>(test_->unit_level)};
      list->SetComputeRoot32BitConstants(0, static_cast<UINT>(constants.size()), constants.data(), 0);
      list->SetComputeRootUnorderedAccessView(1, seen_->GetGPUVirtualAddress());
      D3D12_GPU_DESCRIPTOR_HANDLE table = heap_->GetGPUDescriptorHandleForHeapStart();
      table.ptr += uint64_t{8} * device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
      list->SetComputeRootDescriptorTable(2, table);
      list->Dispatch((test_->count + 63) / 64, 1, 1);
      const D3D12_RESOURCE_BARRIER barrier = {.Transition = {.pResource = seen_.Get(), .StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS, .StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE}};
      list->ResourceBarrier(1, &barrier);
      list->CopyResource(slot->readback.Get(), seen_.Get());
    }
    Check(list->Close(), "list close");
    // The list before this one may run only now: whatever this Record did too early meets that trace.
    if (test_->fault == FAULT_NO_WAIT) Sleep(2);  // and the game's early write of the pages is done
    hold_->Signal(value_);
    ++value_;
    queue_->Wait(fence_.Get(), value);
    queue_->Wait(hold_.Get(), value_);
    ID3D12CommandList* lists[] = {list};
    queue_->ExecuteCommandLists(1, lists);
    queue_->Signal(fence_.Get(), value + 1);
    queue_->Signal(own_.Get(), value_);
    slot->value = value_;

    test_->freed_in_flight = freed_before_ + manager_->test_freed_in_flight_;
    test_->settled = manager_->TestSettled() ? 1u : 0u;
    test_->used = manager_->Used();
    test_->alive = manager_->TestCountAlive();
    test_->budget_seen = manager_->BudgetBytes();
    test_->process_grown = Usage() - start_usage_;
    test_->resident = test_->not_as_asked = test_->not_whole = 0;
    for (uint32_t id = hit::FIRST_ID; id < manager_->TestCount(); ++id) test_->resident += manager_->TestResident(id) ? 1u : 0u;
    for (uint32_t id = test_->view_first; id < test_->view_first + test_->view_count && id < manager_->TestCount(); ++id) {
      test_->not_as_asked += (manager_->TestFirst(id) != manager_->TestRequested(id)) ? 1u : 0u;
      test_->not_whole += (manager_->TestFirst(id) != 0) ? 1u : 0u;
    }
    if (test_->command == COMPARE) {
      Finish();
      for (Slot& read : slots_) Read(&read);
      Compare();
    }
    return true;
  }

  // Every byte the helper holds against the game's (the test's own wait).
  void Compare() {
    test_->wrong_bytes = 0;
    test_->compared_mips = 0;
    for (const Expected& expected : std::span(test_->expected).first(test_->expected_count)) {
      if (!manager_->TestResident(expected.id)) {
        test_->wrong_bytes += 1;
        std::printf("  id %u: not there\n", expected.id);
        continue;
      }
      ID3D12Resource* resource = manager_->TestResource(expected.id);
      const uint32_t first = manager_->TestFirst(expected.id);
      const auto desc = resource->GetDesc();
      std::vector<D3D12_PLACED_SUBRESOURCE_FOOTPRINT> places(desc.MipLevels);
      UINT64 bytes = 0;
      device_->GetCopyableFootprints(&desc, 0, desc.MipLevels, 0, places.data(), nullptr, nullptr, &bytes);
      ComPtr<ID3D12Resource> buffer;
      MakeBuffer(bytes, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_FLAG_NONE, &buffer);
      ComPtr<ID3D12CommandAllocator> allocator;
      ComPtr<ID3D12GraphicsCommandList> list;
      Check(device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)), "allocator");
      Check(device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list)), "list");
      D3D12_RESOURCE_BARRIER barrier = {.Transition = {.pResource = resource, .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                                       .StateBefore = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, .StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE}};
      list->ResourceBarrier(1, &barrier);
      for (uint32_t mip = 0; mip < desc.MipLevels; ++mip) {
        const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = buffer.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = places[mip]};
        const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = resource, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = mip};
        list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
      }
      std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
      list->ResourceBarrier(1, &barrier);
      Check(list->Close(), "list close");
      ID3D12CommandList* lists[] = {list.Get()};
      queue_->ExecuteCommandLists(1, lists);
      queue_->Signal(own_.Get(), ++value_);
      Finish();
      void* mapped = nullptr;
      Check(buffer->Map(0, nullptr, &mapped), "map");
      const bool decoded = desc.Format == DXGI_FORMAT_R8G8B8A8_TYPELESS;
      const uint32_t unit = UnitBytes(expected.plan.format);
      uint64_t wrong = 0;
      for (uint32_t mip = 0; mip < desc.MipLevels; ++mip) {
        const auto want = MipBytes(expected.plan, expected.number, expected.version, first + mip, false);
        const auto units = hit::MipUnits(expected.plan.width, expected.plan.height, first + mip, UnitTexels(expected.plan.format));
        const uint32_t row_bytes = units.width * unit;
        for (uint32_t y = 0; y < units.height; ++y) {
          const uint8_t* got = static_cast<const uint8_t*>(mapped) + places[mip].Offset + (size_t{y} * places[mip].Footprint.RowPitch);
          for (uint32_t x = 0; x < row_bytes; ++x) {
            const uint32_t swizzled = (decoded && x % 4 != 3 ? x - (x % 4) + 2 - (x % 4) : x);
            if (hit::FamilyOf(expected.plan.format).kind == hit::PAGE_BGRX8 && x % 4 == 3) continue;
            wrong += (std::abs(int{got[x]} - int{want[(size_t{y} * row_bytes) + swizzled]}) > (decoded ? 1 : 0)) ? 1u : 0u;
          }
        }
        ++test_->compared_mips;
      }
      if (wrong != 0) std::printf("  id %u (%u x %u, format %u, from mip %u): %llu wrong bytes\n", expected.id, expected.plan.width, expected.plan.height, static_cast<uint32_t>(expected.plan.format), first, wrong);
      test_->wrong_bytes += wrong;
    }
    std::fflush(stdout);
  }

  uint32_t game_;
  bridge_api::Shared* shared_ = nullptr;
  TestBlock* test_ = nullptr;
  HANDLE done_ = nullptr;
  HANDLE request_ = nullptr;
  uint32_t generation_ = 0;
  ComPtr<IDXGIAdapter3> adapter_;
  ComPtr<ID3D12Device> device_;
  ComPtr<ID3D12InfoQueue> messages_;
  ComPtr<ID3D12CommandQueue> queue_;
  ComPtr<ID3D12Fence> fence_;
  ComPtr<ID3D12Fence> own_;
  ComPtr<ID3D12Fence> hold_;
  uint64_t value_ = 0;
  ComPtr<ID3D12DescriptorHeap> heap_;
  ComPtr<ID3D12RootSignature> root_;
  ComPtr<ID3D12PipelineState> pipeline_;
  ComPtr<ID3D12Resource> seen_;
  std::deque<Slot> slots_;
  uint64_t start_usage_ = 0;
  uint32_t freed_before_ = 0;
  std::unique_ptr<twattila::dlaa_helper::HitTextures> manager_;
};

// ---------------------------------------------------------------- the game

struct GameTexture {
  Plan plan;
  uint32_t number = 0;
  uint32_t version = 1;
  uint32_t layers = 1;
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
};

struct Game {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  TestBlock* test = nullptr;
  hit::PageWriter writer;
  std::deque<uint64_t> frames;  // the fence's value of each
  double write_ms = 0;
  double write_ms_most = 0;
  uint32_t writes = 0;
  bool flat = false;
  int failed = 0;

  Game() {
    test = MapBlock<TestBlock>(TestName(GetCurrentProcessId()), true);
    ComPtr<IDXGIFactory6> factory;
    ComPtr<IDXGIAdapter1> adapter;
    Check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "factory");
    Check(factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter)), "adapter");
    DXGI_ADAPTER_DESC1 desc = {};
    adapter->GetDesc1(&desc);
    if (test == nullptr || (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0) End("no card");
    const D3D_FEATURE_LEVEL level = D3D_FEATURE_LEVEL_11_0;
    Check(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &level, 1, D3D11_SDK_VERSION, &device, nullptr, &context), "D3D11 device");
  }

  void Start() {
    bridge_api::first_answer_ms = 20000;
    if (!bridge_api::Prepare(device.Get(), 64, 64)) End("the bridge");
    const ULONGLONG until = GetTickCount64() + 20000;
    while (std::atomic_ref(bridge_api::bridge.shared->ready).load() == 0) {
      if (GetTickCount64() > until) End("the helper was not ready in 20 s");
      Sleep(5);
    }
  }

  GameTexture Make(const Plan& plan, uint32_t number, uint32_t layers = 1) {
    GameTexture made = {.plan = plan, .number = number, .layers = layers};
    std::vector<std::vector<uint8_t>> bytes;
    std::vector<D3D11_SUBRESOURCE_DATA> data;
    for (uint32_t layer = 0; layer < layers; ++layer) {
      for (uint32_t mip = 0; mip < plan.mips; ++mip) {
        bytes.push_back(MipBytes(plan, number + layer, 1, mip, flat));
        data.push_back({bytes.back().data(), hit::MipUnits(plan.width, plan.height, mip, UnitTexels(plan.format)).width * UnitBytes(plan.format)});
      }
    }
    const D3D11_TEXTURE2D_DESC desc = {.Width = plan.width, .Height = plan.height, .MipLevels = plan.mips, .ArraySize = layers, .Format = plan.format,
                                       .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    Check(device->CreateTexture2D(&desc, data.data(), &made.texture), "game texture");
    Check(device->CreateShaderResourceView(made.texture.Get(), nullptr, &made.view), "game view");
    return made;
  }

  void WriteAnew(GameTexture* texture) {
    ++texture->version;
    for (uint32_t mip = 0; mip < texture->plan.mips; ++mip) {
      const auto bytes = MipBytes(texture->plan, texture->number, texture->version, mip, flat);
      context->UpdateSubresource(texture->texture.Get(), mip, nullptr, bytes.data(), hit::MipUnits(texture->plan.width, texture->plan.height, mip, UnitTexels(texture->plan.format)).width * UnitBytes(texture->plan.format), 0);
    }
    writer.Written(texture->texture.Get());
  }

  // One frame's request: the pages, then the trace. False: the bridge is off.
  bool Frame(Command command = TRACE, bool no_result = false) {
    LARGE_INTEGER frequency;
    LARGE_INTEGER before;
    LARGE_INTEGER after;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&before);
    writer.Write(context.Get());
    QueryPerformanceCounter(&after);
    const double ms = static_cast<double>(after.QuadPart - before.QuadPart) * 1000. / static_cast<double>(frequency.QuadPart);
    write_ms += ms;
    write_ms_most = std::max(write_ms_most, ms);
    ++writes;
    bridge_api::internal::Request(context.Get(), bridge_api::TRACE_SCENE, [&](bridge_api::Shared* shared) {
      shared->fg_request = 0;
      shared->rt_request = 1;
      writer.Fill();
      test->command = command;
      test->no_result = no_result ? 1u : 0u;
      if (on_fill) on_fill();
    });
    if (bridge_api::bridge.failed) End(bridge_api::bridge.status.c_str());
    // As a game's present holds it: three frames ahead of the GPU at most (the test's, not the writer's).
    frames.push_back(bridge_api::bridge.value);
    if (frames.size() > 3) {
      const ULONGLONG until = GetTickCount64() + 10000;
      while (bridge_api::bridge.fence->GetCompletedValue() < frames.front()) {
        if (GetTickCount64() > until) End("a frame did not end in 10 s");
        Sleep(0);
      }
      frames.pop_front();
    }
    return true;
  }
  std::function<void()> on_fill;

  // The helper's answer to the last frame, whole.
  void Answered() {
    if (bridge_api::bridge.pending) bridge_api::internal::Answer(20000, false);
  }

  void Bar(const char* what, bool good) {
    if (!good) {
      ++failed;
      std::printf("  BAR FAILED: %s\n", what);
    }
  }
};

constexpr std::array<std::pair<const char*, uint32_t>, 8> FAULTS = {{{"nowait", FAULT_NO_WAIT},
                                                                     {"freed", static_cast<uint32_t>(Fault::FREED_AT_ONCE)},
                                                                     {"descriptor", static_cast<uint32_t>(Fault::DESCRIPTOR_AT_ONCE)},
                                                                     {"index", static_cast<uint32_t>(Fault::INDEX_BEFORE_COPY)},
                                                                     {"record", static_cast<uint32_t>(Fault::CUT_IN_RECORD_ONLY)},
                                                                     {"larger", static_cast<uint32_t>(Fault::LARGER_OF_OLD_AND_NEW)},
                                                                     {"game", static_cast<uint32_t>(Fault::GAME_LEFT_OUT)},
                                                                     {"rows", static_cast<uint32_t>(Fault::ROWS_KEPT_AT_RESTART)}}};

uint32_t WholeChain(uint32_t width, uint32_t height) { return static_cast<uint32_t>(std::bit_width(std::max(width, height))); }

void Flat(Game* game, std::string_view cell) {
  constexpr uint32_t COUNT = 64;
  constexpr uint32_t FRAMES = 600;
  auto* test = game->test;
  game->flat = true;
  test->flat = 1;
  if (cell == "flat_b") game->writer.test_refused_route_ = hit::ROUTE_BYTES;
  std::mt19937 random(2386);
  std::vector<GameTexture> textures;
  std::array<uint32_t, COUNT> next = {};
  std::array<uint8_t, COUNT> targets = {};
  std::array<uint32_t, COUNT> smallest = {};
  for (uint32_t index = 0; index < COUNT; ++index) {
    constexpr std::array<DXGI_FORMAT, 3> FORMATS = {DXGI_FORMAT_BC1_UNORM, DXGI_FORMAT_BC3_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM};
    const uint32_t width = 256u << (random() % 3);
    const uint32_t height = 256u << (random() % 2);
    const Plan plan = {FORMATS[index % 3], width, height, WholeChain(width, height)};
    test->plans[index] = plan;
    smallest[index] = hit::FirstOfMinimum(width, height, plan.mips, UnitTexels(plan.format), true);
    targets[index] = static_cast<uint8_t>(smallest[index]);
    next[index] = 8 + (random() % 9);
    textures.push_back(game->Make(plan, index));
  }
  test->targets_given = 1;
  test->unit_level = -30.f;
  for (uint32_t frame = 0; frame < FRAMES; ++frame) {
    // The route's probes come before any texture: drawn (and changed) from the first frame whose list can hold one.
    const bool drawn = game->writer.Route() != hit::ROUTE_NONE;
    for (uint32_t index = 0; index < COUNT; ++index) {
      if (!drawn) {
        ++next[index];
      } else if (frame == next[index]) {
        next[index] += 8 + (random() % 9);
        if (random() % 2 == 0) {
          game->WriteAnew(&textures[index]);
        } else {
          targets[index] = static_cast<uint8_t>(random() % (smallest[index] + 1));
        }
      }
      const uint32_t id = game->writer.Use(textures[index].view.Get());
      if (id != hit::FIRST_ID + index) End("ids not in order");
    }
    game->on_fill = [&] {
      test->frame = frame;
      test->first_id = hit::FIRST_ID;
      test->count = (drawn ? COUNT : 0);
      for (uint32_t index = 0; index < COUNT; ++index) {
        test->versions[frame][index] = static_cast<uint16_t>(test->count != 0 ? textures[index].version : 0);
        test->targets[frame][index] = targets[index];
      }
    };
    game->Frame((cell == "lost" && frame % 20 == 19 && frame + 40 < FRAMES) ? NO_TRACE : TRACE, cell == "flat_none" && frame % 5 >= 3);
  }
  game->Frame(COMPARE);
  game->Answered();
  std::printf("  route %u; %u traces of 64 textures: %u wrong colours, %u missing, %u late (worst %u frames, at most %u changes on their way), %u freed in flight\n",
              game->writer.Route(), test->traces_read, test->wrong_colours, test->missing, test->late, test->worst_late, test->most_changes, test->freed_in_flight);
  game->Bar("traces read", test->traces_read > FRAMES * 9 / 10);
  game->Bar("the route", game->writer.Route() == (cell == "flat_b" ? hit::ROUTE_DECODED : hit::ROUTE_BYTES));
  game->Bar("colours", test->wrong_colours == 0);
  game->Bar("freed", test->freed_in_flight == 0);
  if (cell != "lost") {
    game->Bar("missing", test->missing == 0);
    game->Bar("late", test->late == 0);
  }
}

// Frames until the helper has nothing on its way for a while.
void Settle(Game* game, std::vector<GameTexture*> drawn, uint32_t frames = 60) {
  auto* test = game->test;
  for (uint32_t frame = 0, quiet = 0; quiet < frames; ++frame) {
    if (frame > 3000) {
      std::printf("  route %u, %u ids there, %s, %u in flight freed\n", game->writer.Route(), test->resident, (test->settled != 0 ? "nothing on its way" : "a load on its way"), test->freed_in_flight);
      End("it did not settle");
    }
    std::vector<Expected> expected;
    for (GameTexture* texture : drawn) {
      const uint32_t id = game->writer.Use(texture->view.Get());
      for (uint32_t layer = 0; layer < texture->layers; ++layer) expected.push_back({id + layer, texture->number + layer, texture->version, texture->plan});
    }
    const bool last = quiet + 1 == frames;
    game->on_fill = [&] {
      quiet = (test->settled != 0 && game->writer.Route() != hit::ROUTE_NONE) ? quiet + 1 : 0;
      test->first_id = hit::FIRST_ID;
      test->count = MAX_TEXTURES - hit::FIRST_ID;
      test->unit_level = -30.f;  // every texture at its mip 0
      test->expected_count = static_cast<uint32_t>(expected.size());
      std::ranges::copy(expected, test->expected.begin());
    };
    game->Frame(last ? COMPARE : TRACE);
  }
  game->Answered();
}

void Bytes(Game* game, std::string_view cell) {
  auto* test = game->test;
  test->budget = 2ull << 30;
  const bool decoded = cell == "bytes_b";
  if (decoded) game->writer.test_refused_route_ = hit::ROUTE_BYTES;
  std::vector<GameTexture> textures;
  uint32_t number = 0;
  const auto add = [&](DXGI_FORMAT format, uint32_t width, uint32_t height, uint32_t layers = 1) {
    textures.push_back(game->Make({format, width, height, WholeChain(width, height)}, number, layers));
    number += layers;
  };
  for (const DXGI_FORMAT format : {DXGI_FORMAT_BC1_UNORM, DXGI_FORMAT_BC1_UNORM_SRGB, DXGI_FORMAT_BC3_UNORM, DXGI_FORMAT_BC3_UNORM_SRGB, DXGI_FORMAT_B8G8R8A8_UNORM,
                                   DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, DXGI_FORMAT_B8G8R8X8_UNORM}) {
    if (decoded && UnitTexels(format) != 1) continue;  // the truth here is the bytes; flat_b reads decoded blocks
    if (decoded && format == DXGI_FORMAT_B8G8R8X8_UNORM) continue;
    add(format, 1024, 512);
    add(format, 1012, 1012);
    add(format, 64, 64);
    add(format, 4, 4);
    add(format, 128, 2048);
    add(format, 256, 256, 3);
  }
  if (decoded) {
    add(DXGI_FORMAT_B8G8R8A8_UNORM, 4096, 4096);  // two parts
  } else {
    add(DXGI_FORMAT_BC1_UNORM, 8192, 2048);
    add(DXGI_FORMAT_BC3_UNORM_SRGB, 8192, 2048);
  }
  std::vector<GameTexture*> drawn;
  uint32_t mips = 0;
  for (GameTexture& texture : textures) {
    drawn.push_back(&texture);
    mips += texture.plan.mips * texture.layers;
  }
  Settle(game, drawn);
  std::printf("  route %u: %u textures, %u mips of %u compared: %llu wrong bytes\n", game->writer.Route(), test->expected_count, test->compared_mips, mips, test->wrong_bytes);
  game->Bar("bytes", test->wrong_bytes == 0);
  game->Bar("every mip there", test->compared_mips == mips);
}

void Life(Game* game) {
  auto* test = game->test;
  test->budget = 2ull << 30;
  const Plan big = {DXGI_FORMAT_BC3_UNORM, 1024, 1024, 11};
  const Plan small_plan = {DXGI_FORMAT_BC1_UNORM_SRGB, 64, 64, 7};
  std::vector<GameTexture> textures;
  for (uint32_t number = 0; number < 8; ++number) textures.push_back(game->Make((number % 2 == 0) ? big : small_plan, number));
  const auto drawn = [&] {
    std::vector<GameTexture*> list;
    for (GameTexture& texture : textures) list.push_back(&texture);
    return list;
  };
  const auto step = [&](const char* what, uint32_t resident) {
    Settle(game, drawn());
    std::printf("  %s: %u ids there, %llu wrong bytes, %llu merged\n", what, test->resident, test->wrong_bytes, game->writer.TestMerged());
    game->Bar(what, test->wrong_bytes == 0 && test->resident == resident);
  };
  step("eight textures", 8);

  // The game makes one of them twice.
  textures.push_back(game->Make(big, 0));
  step("the same bytes twice", 9);  // its own copy goes RECENT_FRAMES after its last draw
  const uint32_t id = game->writer.Use(textures[0].view.Get());
  game->Bar("one id for both", game->writer.Use(textures[8].view.Get()) == id && game->writer.TestMerged() == 1);
  textures[8].number = 20;
  game->WriteAnew(&textures[8]);
  game->Bar("written: an id of its own", game->writer.Use(textures[8].view.Get()) != id);
  Settle(game, drawn());
  game->Bar("written: the bytes of both", test->wrong_bytes == 0);

  // Let go of and made again: the small one's copy went, the big one's is still there.
  const uint32_t big_id = game->writer.Use(textures[2].view.Get());
  const uint32_t before = game->test->resident;
  textures[1] = {};
  textures[2] = {};
  textures.erase(textures.begin() + 1, textures.begin() + 3);
  Settle(game, drawn());
  std::printf("  two let go of: %u ids there (%u before)\n", test->resident, before);
  game->Bar("what the game lets go of goes", test->resident < before && test->wrong_bytes == 0);
  textures.push_back(game->Make(big, 2));
  Settle(game, drawn());
  game->Bar("made again: the copy that is there", game->writer.Use(textures.back().view.Get()) == big_id && test->wrong_bytes == 0);

  // The helper's manager gone and a new one.
  game->on_fill = nullptr;
  game->Frame(FRESH_MANAGER);
  test->resident = 0;
  Settle(game, drawn());
  std::printf("  a fresh manager: %u ids there, %llu wrong bytes\n", test->resident, test->wrong_bytes);
  game->Bar("a fresh manager has all of it again", test->wrong_bytes == 0);  // Compare counts one that is not there

  // A new map: other textures, two of the old ones among them.
  game->writer.ReleaseAll();
  textures.resize(2);
  for (uint32_t number = 30; number < 36; ++number) textures.push_back(game->Make((number % 2 == 0) ? big : small_plan, number));
  Settle(game, drawn());
  std::printf("  a new map: %u ids there, %llu wrong bytes\n", test->resident, test->wrong_bytes);
  game->Bar("a new map", test->wrong_bytes == 0);
  // The writer from nothing (the game's device made again), the helper's manager still there.
  game->writer.Reset();
  Settle(game, drawn());
  std::printf("  a fresh writer: %u ids there, %llu wrong bytes\n", test->resident, test->wrong_bytes);
  game->Bar("a fresh writer", test->wrong_bytes == 0);
  std::printf("  %u freed in flight\n", test->freed_in_flight);
  game->Bar("nothing freed that the card may read", test->freed_in_flight == 0);
}

void Memory(Game* game) {
  constexpr uint64_t MIB = 1ull << 20;
  constexpr uint32_t COUNT = 260;
  constexpr uint32_t IN_VIEW = 144;
  auto* test = game->test;
  test->budget = 1024 * MIB;
  std::vector<GameTexture> textures;
  const Plan plan = {DXGI_FORMAT_BC3_UNORM, 2048, 2048, 12};
  game->flat = true;
  for (uint32_t number = 0; number < COUNT; ++number) textures.push_back(game->Make(plan, number));
  uint64_t most = 0;
  uint32_t above = 0;
  uint32_t miscounted = 0;
  uint32_t view = 0;
  const auto run = [&](uint32_t frames, const auto& each) {
    for (uint32_t frame = 0; frame < frames; ++frame) {
      const ULONGLONG start = GetTickCount64();
      for (uint32_t index = view; index < view + IN_VIEW; ++index) game->writer.Use(textures[index].view.Get());
      game->on_fill = [&] {
        test->first_id = hit::FIRST_ID;
        test->count = MAX_TEXTURES - hit::FIRST_ID;
        test->view_first = hit::FIRST_ID + view;
        test->view_count = IN_VIEW;
        test->unit_level = -11.f;  // mip 0 of 2048
      };
      game->Frame();
      game->Answered();
      each(frame);
      if (GetTickCount64() - start < 16) Sleep(1);
    }
  };
  const auto within = [&](uint32_t) {
    most = std::max(most, test->used);
    above += (test->budget_seen != 0 && test->used > test->budget_seen) ? 1u : 0u;  // 0: no list was taken yet
    miscounted += (test->used != test->alive) ? 1u : 0u;
  };
  const auto report = [&](const char* what) {
    std::printf("  %s: %llu MiB used of %llu, most %llu, D3D12 says %llu, the process grew by %llu; %u frames above, %u miscounted; in view %u not as asked, %u without mip 0\n", what,
                test->used / MIB, test->budget_seen / MIB, most / MIB, test->alive / MIB, test->process_grown / MIB, above, miscounted, test->not_as_asked, test->not_whole);
  };
  run(600, within);
  report("the first view, 600 frames");
  game->Bar("each texture in view as asked", test->not_as_asked == 0 && test->not_whole == 0);
  // Ids follow the first draws: the second view's new ones come after the first view's, in order.
  view = COUNT - IN_VIEW;
  run(600, within);
  report("another view, 600 frames");
  game->Bar("each texture in the other view as asked", test->not_as_asked == 0);
  game->Bar("never above the budget", above == 0);
  game->Bar("counted = alive", miscounted == 0);
  game->Bar("the process grew by what is counted", std::abs(static_cast<double>(test->process_grown) - static_cast<double>(test->used)) <= 0.05 * static_cast<double>(test->used));

  const uint64_t start = test->used;
  test->budget = 512 * MIB;
  uint32_t under_at = UINT32_MAX;
  most = 0;
  run(120, [&](uint32_t frame) {
    most = std::max(most, test->used);
    miscounted += (test->used != test->alive) ? 1u : 0u;
    if (under_at == UINT32_MAX && test->used <= 512 * MIB) under_at = frame + 1;
  });
  std::printf("  halved: from %llu MiB under 512 after %u frames, most %llu MiB, now %llu\n", start / MIB, under_at, most / MIB, test->used / MIB);
  game->Bar("halved: under it within 60 frames", under_at <= 60);
  game->Bar("halved: at most 85 MiB above where it stood", most <= start + (85 * MIB));
  game->Bar("halved: counted = alive", miscounted == 0);

  // A card of 8 GiB where the game takes 6.5: half of what is left, and not the 1 GiB of the card's limit.
  test->budget = 0;
  test->card = 8192 * MIB;
  game->writer.test_game_bytes_ = 6656 * MIB;
  run(4, [](uint32_t) {});
  const uint64_t left = (8192 * MIB) - (6656 * MIB) - test->process_grown;
  std::printf("  a card of 8 GiB with 6.5 the game's: budget %llu MiB (half of %llu left and our %llu)\n", test->budget_seen / MIB, left / MIB, test->used / MIB);
  game->Bar("the budget leaves the game's own use out", test->budget_seen <= ((left + test->used) / 2) + (64 * MIB));
}

}  // namespace

int main(int count, char** arguments) {
  if (count > 2) {
    FILE* output = nullptr;
    if (freopen_s(&output, "helper.txt", "w", stdout) != 0) return 1;  // it has no console
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    return Helper(static_cast<uint32_t>(std::strtoul(arguments[1], nullptr, 10))).Run();
  }
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  const std::string_view asked = (count > 1) ? arguments[1] : "list";
  if (asked == "list") {
    for (const char* cell : {"flat_a", "flat_b", "flat_none", "lost", "bytes_a", "bytes_b", "life", "memory", "flat_none:nowait", "flat_a:freed", "flat_a:descriptor", "flat_a:index",
                             "memory:record", "memory:larger", "memory:game", "life:rows"}) {
      std::puts(cell);
    }
    return 0;
  }
  const std::string_view cell = asked.substr(0, asked.find(':'));
  const std::string_view fault = (cell.size() < asked.size() ? asked.substr(cell.size() + 1) : "");
  std::printf("%s\n", arguments[1]);
  const ULONGLONG started = GetTickCount64();
  auto game = std::make_unique<Game>();
  if (!fault.empty()) {
    const auto known = std::ranges::find(FAULTS, fault, [](const auto& entry) { return std::string_view(entry.first); });
    if (known == FAULTS.end()) End("no such fault");
    game->test->fault = known->second;
    game->writer.test_no_wait_ = known->second == FAULT_NO_WAIT;
  }
  game->Start();
  if (cell.starts_with("flat") || cell == "lost") {
    Flat(game.get(), cell);
  } else if (cell.starts_with("bytes")) {
    Bytes(game.get(), cell);
  } else if (cell == "life") {
    Life(game.get());
  } else if (cell == "memory") {
    Memory(game.get());
  } else {
    End("no such cell");
  }
  const auto* test = game->test;
  std::printf("  processor, ms a frame: Write %.3f (most %.2f), Record %.3f (most %.2f); %.1f s\n", game->write_ms / game->writes, game->write_ms_most,
              test->record_ms / std::max(test->records, 1u), test->record_ms_most, static_cast<double>(GetTickCount64() - started) / 1000.);
  game->Bar("no errors or warnings of D3D12's", test->messages == 0);
  const bool good = (game->failed == 0) == fault.empty();
  std::printf("%s: %s\n", arguments[1], (good ? (fault.empty() ? "PASS" : "PASS (the planted fault is caught)") : (fault.empty() ? "FAIL" : "FAIL (the planted fault went by)")));
  game->writer.Reset();
  bridge_api::Shutdown();
  std::fflush(stdout);
  std::_Exit(good ? 0 : 1);
}
