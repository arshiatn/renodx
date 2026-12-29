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
//            there in the frame of its first draw (32 a frame, Remix's most); a change is seen at most 2 + ceil(q / 8) frames
//            after it was asked, q the changes on their way then; after 30 quiet frames every texture has its newest bytes and
//            size. flat_a: the game's bytes; flat_b: decoded, both with three lists a request that read the textures, as the
//            path, the bounce and the direct light do; flat_none: two of five requests without a result, so that after the
//            second the game's GPU waits for the helper only in BeforeSharedWrites.
//   lost     as flat_a, every 20th request finds no trace and its list is never read: 0 wrong colours, all right at the end.
//   cross    as flat_a, a change every 1 to 6 frames, so that they cross each other: the bytes in flat's time, all right after
//            150 quiet frames. The sizes' time is printed: a size waits for the bytes on their way for that texture, as Remix
//            leaves a queued one [RX rtx_texture_manager.cpp:1004-1008], and more than its 16 changes at once are asked for.
//   cut_write  one write in the frame after a cut: seen within flat's time, all right at the end.
//   bytes    random bytes, every page format, sRGB and not, mips that are no whole blocks, a mip larger than a page, array
//            layers: 0 wrong bytes on every mip (bytes_b: no 8-bit code off by more than one). bytes_a on the game's bytes (route 1),
//            else every PC would have gone decoded unseen.
//   keep     three textures the game let go of and one whose twin of the same bytes took its place: the ones Keep names every 64 frames
//            have every byte after 400 frames and go once it stops, the one it does not name is let go of.
//   keys     a picture with the content key of one of cloth_table.hpp's, and of the same without its first mip as a lower texture setting loads it:
//            both as worked out on the processor; one byte changed: another key. Fault in the header's text (run.ps1): mip_after.
//   route_off  route (a) refused after its pages passed, one wrong byte in route (b)'s RGBA8 probe: off, not route (a)'s old answer.
//   masks    100 new masks of 1024 x 1024, one channel, in one frame: every byte right. Write's time and the pages' memory, printed.
//   masks_memory  233 masks of a night battle's sizes and nothing else: every byte right, no chunk held that they do not fill, the process
//            grown by what is held within 5 %. Faults: chunk320, ahead. masks_short: the same with nothing free on the card, by the class's
//            own budget: every mask whole. Fault: no_floor.
//   masks_beside  60 masks beside 200 materials with nothing free on the card, by the class's own budget: every mask whole, every byte right.
//            Fault: no_least.
//   kinds    a mask of each kind of page that is not there yet, one after the other, while two others are written anew in every frame: whole
//            within 20 frames, no list lost to a change of pages. Faults: kind_never, not_told, swap_early.
//   cuts     64 textures of 2048 at mip 0 all lose it at once, each trace held until the next request is recorded: never more
//            than 22 MiB above where it stood (16 smaller textures of 1.375 MiB beside the larger ones), all at mip 1 at the end.
//   parts_lost  a mip of four pages, one of its lists never read: every byte right, nothing left on its way.
//   policy   relations said in the first frame, before the route is known: the normal map holds its colour texture's mips; a
//            texture 4 : 1 holds the mip its reads ask for; one drawn solid and then as a cut-out, and one whose twin of the
//            same bytes is a cut-out, hold mip 0; the same again with a fresh manager.
//   channels, channels_a  route (b), and an R8 texture on (a): read as one channel first, as a colour later: every byte right.
//   alpha, alpha_b  A8_UNORM textures, one of the size of the campaign's fog of war, on both routes: a hit reads the alpha in x, every byte
//            of it, again after the game wrote them anew. Faults in the headers' text (run.ps1): alpha_copied, alpha_colour.
//   release  40 textures at mip 2 asked for mip 0 and all let go of in the next frame, 8 frames later the same bytes again and 16 more
//            textures: each at its mip 0 with the right bytes, nothing left on its way.
//   relate_lost  the list that brought a colour texture, its normal map and their relation is never read: the normal map follows
//            its colour texture's mips all the same.
//   related  through the add-on's own table of materials (rt_material_table.hpp MaterialOf): a rigid object's with 13 textures beside its colour
//            map, two blends of textures (one whose first layer is an empty slot); of each only the texture that leads is sampled: every other
//            one holds its mips after 1,200 frames. CONTROL: a texture of no material gets a prefetch's mips only. Faults in the headers' text (run.ps1):
//            eight, colour_leads.
//   present  no Write ever, only Present (the rays off): a texture the game let go of has no reference of the writer's left after 3
//            presents, one that is only not drawn any more after RECENT_FRAMES + 3; without Present both are still held.
//   short    no memory for the first 40 textures the helper makes: every byte right at the end.
//   off      pages the helper can not open: both routes given up, off within 140 frames, nothing of the game's held.
//   many     1,655 new textures in one frame: at most 32 more a list, all there within ceil(1655 / 32) + 6 lists.
//   restart  recorded lists only, none runs, the fence's progress given by hand: three lists a request read the textures, the
//            add-on's writer starts anew: nothing is freed that one of them may still read, and all of it afterwards. NotRun with an
//            older list's value changes nothing, with the newest one's it starts anew.
//   opened   a list that reads the textures' table is held on the card while the manager opens: one wait for it before the views are written,
//            and nothing of it in the manager's feedback. Fault in the header's text (run.ps1): views_at_once.
//   life     three lists a request; the same bytes made again take the same id and copy, one of two alike written gets its own
//            again, what the game lets go of goes, a fresh texture manager gets everything again, a new map: 0 wrong bytes
//            after each; the ids there are those drawn and at most the merged ones beside them. Alone on the card.
//   memory   1 GiB, 144 of 260 textures (1,386 MiB) in view, another 144 for 15 s (900 frames of 16.7 ms): the textures' bytes
//            never above the budget, what D3D12 says is alive = what is counted, its heaps = what is held, the process grown by
//            that within 5 %, at the end each texture in view as the policy asked, without its mip 0 at most as many as in
//            Remix's policy run alone on the same views. Then 512 MiB: under it within 60 frames, never more than 22 MiB above
//            where it stood (16 textures of 1.375 MiB: 16 cuts at once). The budget with the game's own use, the room in our own
//            heaps free as in Remix.
//   holes, holes_small  memory short, room only in holes: a large texture has its mip 0 within 60 frames, one chunk made for it.
//   tops, tops_cut  the same for an opacity source of which only its mip 1 fits the budget, raised to it or cut to it.
//   thrash, thrash_short, emptied  chunks do not come and go with the sizes; one empty one of a kind stays, none while memory is short.
//   random_<seed>  both parts in one process, 2,500 random frames and 400 quiet ones, lists recorded only, all of it from the seed
//            (the printed hash is the same in every run): nothing freed or given again early, all right at the end (Random).
//   full_<seed>  the same, 1,000 frames: one texture fills its page in every other frame and one list in ten is lost, so that new
//            textures' defines go without their bytes and are lost: none is drawn for 60 frames while nobody has or sends its bytes.
//   table.cpp, an exe of its own and without a card: every state of a texture that waits for a chunk, with every event.
//   cuts and memory, without the debug layer, the helper at high priority (the bars are for this module's work, not for the time
//            slices of the jobs beside it): a texture made and one let go of under 0.05 ms each (median); at most 2.4 ms of that in
//            one Record (48 textures: 32 first ones and 16 changes); no Record over 8 ms, half a frame at 60 fps.
// Planted faults (cell:fault), each of which must fail its own bar: freed; value (the order before the fix), rows; record,
// larger, game; cuts (of the cell cuts). nowait, descriptor and index make the card read what is being written: not in the list, only by name.
// The order each fault needs is forced: every trace is held until the helper recorded the request after it.
#include "../no_dialogs.hpp"

#include <d3d11_4.h>
#include <d3d12.h>
#include <dxgi1_6.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <numeric>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "src/games/twattila/dlaa_bridge.hpp"
#include "src/games/twattila/dlaa_helper/rt_hit_textures.hpp"
#include "src/games/twattila/hit_texture_pages.hpp"
#include "src/games/twattila/hit_texture_writes.hpp"
#include "src/games/twattila/rt_material_table.hpp"
#include "trace.h"
#include "test/tw_end_if_asked.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "TW hit textures test";
static bool log_shown = true;  // `random_` starts the writer again and again
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) {
  if (log_shown) {
    std::printf("  log: %s\n", message);
  }
}

namespace {
namespace bridge_api = twattila::dlaa_bridge;
namespace hit = twattila::hit_textures;
using Fault = twattila::dlaa_helper::HitTextureFault;
using Microsoft::WRL::ComPtr;

constexpr uint32_t MAX_FRAMES = 1600;
constexpr uint32_t MAX_TEXTURES = 300;
constexpr uint32_t FAULT_NO_WAIT = 100;
constexpr uint32_t FAULT_UNWAITED_SET = 102;  // a new set's first list goes over one the helper has not read
constexpr uint32_t FAULT_BUDGET_KEPT = 103;   // the last scene's budget stays for the next one
constexpr uint32_t FAULT_OLD_ANSWER = 104;    // it comes back with the answer to that scene's last list
constexpr uint32_t FAULT_ANY_ORDER = 101;  // both sides without the lists' requests: any request takes what is there, a list goes over an unread one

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
constexpr uint8_t NOT_HELD = 255;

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
  uint64_t large_chunk = 0;     // 0: as shipped; from before Start on
  uint32_t targets_given = 0;
  uint32_t lists = 0;           // that read the textures, a request (Game sets 1: the mapping is zeroed memory)
  uint32_t worker = 0;          // 1: a request is answered at once and its lists are recorded only when the next one is there, as the helper's worker behind its queue
  uint32_t making_set = 0;      // 1: a new set of the bridge's is being made: that request waits for the new set's first one, however long the making takes
  uint32_t wait_for_first = 0;  // 1: the second one is recorded once the GPU is done with the first one of the request before
  std::array<std::array<uint8_t, MAX_TEXTURES>, MAX_FRAMES> targets = {};
  std::array<std::array<uint16_t, MAX_TEXTURES>, MAX_FRAMES> versions = {};
  std::array<Plan, MAX_TEXTURES> plans = {};
  uint32_t expected_count = 0;
  std::array<Expected, MAX_TEXTURES> expected = {};
  uint32_t decoded = 0;  // the add-on's route is (b)
  // The helper's.
  uint32_t traces_read = 0;
  uint32_t wrong_colours = 0;
  uint32_t missing = 0;
  uint32_t late = 0;
  uint32_t worst_late = 0;
  uint32_t late_bytes = 0;  // of `late`, those with old bytes
  uint32_t most_changes = 0;
  uint32_t freed_in_flight = 0;
  uint64_t wrong_bytes = 0;
  uint32_t compared_mips = 0;
  uint32_t settled = 0;
  uint32_t resident = 0;
  uint32_t not_as_asked = 0;  // in view, another size than the policy's
  uint32_t not_whole = 0;     // in view, without its mip 0
  uint32_t stale = 0;         // the newest trace read: textures without their newest bytes and size
  std::array<uint8_t, MAX_TEXTURES> held = {};  // the finest mip of each id from FIRST_ID on, NOT_HELD: none
  uint64_t used = 0;
  uint64_t alive = 0;
  uint64_t budget_seen = 0;
  uint64_t held_bytes = 0;     // the heaps whole
  uint64_t held_by_d3d12 = 0;  // D3D12's sizes of them
  uint64_t process_grown = 0;
  double record_ms = 0;
  double record_ms_most = 0;
  uint32_t records = 0;
  uint32_t measured = 0;  // the helper at high priority, and the times below have bars
  float make_ms = 0;      // medians
  float let_go_ms = 0;
  float make_ms_most = 0;
  float let_go_ms_most = 0;
  float change_ms_most = 0;  // both in one Record
  uint32_t made = 0;
  uint32_t let_go = 0;
  uint32_t open = 0;
  float open_ms_most = 0;
  uint32_t no_room = 0;  // textures that waited for a heap
  uint32_t heaps_made = 0;  // on the worker
  uint32_t heaps_let_go = 0;
  uint32_t idle_heaps = 0;  // the most empty chunks of a kind that no texture waited for
  uint32_t unaliased = 0;   // textures whose first copy was recorded without an aliasing barrier
  float heap_ms_most = 0;
  float heap_let_go_ms_most = 0;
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

// trace.hlsl's pipeline: five constants, the UAV of what it saw, HitTextures' table.
void MakeTrace(ID3D12Device* device, ComPtr<ID3D12RootSignature>* root, ComPtr<ID3D12PipelineState>* pipeline) {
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
  Check(device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(root->ReleaseAndGetAddressOf())), "root signature");
  const D3D12_COMPUTE_PIPELINE_STATE_DESC state = {.pRootSignature = root->Get(), .CS = {TRACE_SHADER, sizeof(TRACE_SHADER)}};
  Check(device->CreateComputePipelineState(&state, IID_PPV_ARGS(pipeline->ReleaseAndGetAddressOf())), "trace pipeline");
}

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
    if (test_->measured != 0) {
      SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
    }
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
    MakeTrace(device_.Get(), &root_, &pipeline_);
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
      if (woken == WAIT_TIMEOUT) {
        if (test_->making_set == 0) {
          RunWaiting();
        }
        hold_->Signal(value_);  // no list follows: the last trace may run
        continue;
      }
      // An exchange's empty set (dlaa_bridge.h set_exchange): the real helper is done with the last trace before it answers. Here that trace stays
      // waiting for the new set's first request, as at a set without an empty one (a dead fence, another device).
      if (woken == WAIT_OBJECT_0 && (shared_->color != 0 || test_->making_set == 0)) RunWaiting();
      if (woken != WAIT_OBJECT_0) {
        // The game is gone. The lists still held end before anything they read is let go of; one waits for a value of the
        // game's that may never come any more.
        if (fence_) fence_->Signal(shared_->value);
        Finish();
        return (woken == WAIT_OBJECT_0 + 1 ? 0 : 1);
      }
      if (shared_->generation != generation_ && shared_->fence != 0) {
        Check(device_->OpenSharedHandle(reinterpret_cast<HANDLE>(static_cast<uintptr_t>(shared_->fence)), IID_PPV_ARGS(fence_.ReleaseAndGetAddressOf())), "shared fence");
        fences_.push_back(fence_);
      }
      generation_ = shared_->generation;
      if (shared_->color == 0) {
        shared_->evaluated = 0;
        shared_->done_value = shared_->value;
        SetEvent(done_);
        continue;
      }
      if (test_->worker != 0 && test_->command == TRACE) {
        waiting_ = shared_->value;
        shared_->evaluated = 1;
        shared_->done_value = shared_->value + 1;
        SetEvent(done_);
        continue;
      }
      const bool ran = Request(shared_->value, test_->command);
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
    manager_->fault_ = (test_->fault < FAULT_NO_WAIT) ? static_cast<Fault>(test_->fault) : (test_->fault == FAULT_ANY_ORDER ? Fault::ANY_REQUESTS_LIST : Fault::NONE);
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

  void WaitFor(uint64_t value) {
    const ULONGLONG until = GetTickCount64() + 5000;
    while (own_->GetCompletedValue() < value) {
      if (GetTickCount64() > until) End("helper: its GPU work did not end in 5 s");
      Sleep(0);
    }
  }
  // The test's own wait, between runs only.
  void Finish() {
    hold_->Signal(value_);
    WaitFor(value_);
  }

  // The traces the GPU is done with against what the game had asked for.
  void Read(Slot* slot) {
    if (!std::exchange(slot->traced, false)) return;
    ++test_->traces_read;
    test_->most_changes = std::max(test_->most_changes, slot->changes);
    if (test_->flat == 0) return;
    const uint32_t allowed = 2 + ((slot->changes + 7) / 8);
    const bool newest = slot->value >= newest_read_;
    if (newest) {
      newest_read_ = slot->value;
      test_->stale = 0;
    }
    for (uint32_t index = 0; index < test_->count; ++index) {
      const Seen& seen = slot->seen[index];
      if (test_->versions[slot->frame][index] == 0) continue;  // not drawn yet
      if (seen.found == 0) {
        ++test_->missing;
        test_->stale += (newest ? 1u : 0u);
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
      test_->late_bytes += (behind > allowed) ? 1u : 0u;
      test_->stale += (newest && std::max(behind, size_behind) != 0) ? 1u : 0u;
    }
  }

  void RunWaiting() {
    if (const uint64_t value = std::exchange(waiting_, 0); value != 0) {
      Request(value, TRACE);
    }
  }

  bool Request(uint64_t value, uint32_t command) {
    asked_ = value;
    for (Slot& slot : slots_) {
      if (slot.value <= own_->GetCompletedValue()) Read(&slot);
    }
    if (command == NO_TRACE) {
      queue_->Wait(fence_.Get(), value);
      queue_->Signal(fence_.Get(), value + 1);
      return false;
    }
    if (command == FRESH_MANAGER) Fresh();
    queue_->Wait(fence_.Get(), value);
    for (uint32_t part = 0; part < test_->lists; ++part) {
      if (part == 1 && test_->wait_for_first != 0) WaitFor(released_);
      RecordAndRun();
    }
    queue_->Signal(fence_.Get(), value + 1);

    test_->freed_in_flight = freed_before_ + manager_->test_freed_in_flight_;
    test_->settled = manager_->TestSettled() ? 1u : 0u;
    test_->used = manager_->Used();
    test_->alive = manager_->TestCountAlive();
    test_->held_bytes = manager_->HeldBytes();
    test_->held_by_d3d12 = manager_->TestCountHeld();
    test_->no_room = manager_->test_no_room_;
    test_->heaps_let_go = manager_->test_heaps_let_go_;
    test_->idle_heaps = std::max(test_->idle_heaps, manager_->test_idle_heaps_);
    test_->unaliased += std::exchange(manager_->test_unaliased_, 0u);
    std::tie(test_->heaps_made, test_->heap_ms_most, test_->heap_let_go_ms_most) = manager_->TestHeapsMade();
    if (test_->measured != 0) {
      const auto times = [](std::vector<float>* all, float* median, float* most) {
        if (all->empty()) return;
        std::ranges::nth_element(*all, all->begin() + static_cast<ptrdiff_t>(all->size() / 2));
        *median = (*all)[all->size() / 2];
        *most = std::ranges::max(*all);
      };
      times(&manager_->test_make_ms_, &test_->make_ms, &test_->make_ms_most);
      times(&manager_->test_let_go_ms_, &test_->let_go_ms, &test_->let_go_ms_most);
      test_->made = static_cast<uint32_t>(manager_->test_make_ms_.size());
      test_->let_go = static_cast<uint32_t>(manager_->test_let_go_ms_.size());
    }
    test_->budget_seen = manager_->BudgetBytes();
    test_->process_grown = Usage() - start_usage_;
    test_->resident = test_->not_as_asked = test_->not_whole = 0;
    test_->held.fill(NOT_HELD);
    for (uint32_t id = hit::FIRST_ID; id < manager_->TestCount(); ++id) {
      if (!manager_->TestResident(id)) continue;
      ++test_->resident;
      if (id - hit::FIRST_ID < MAX_TEXTURES) {
        test_->held[id - hit::FIRST_ID] = static_cast<uint8_t>(manager_->TestFirst(id));
      }
    }
    for (uint32_t id = test_->view_first; id < test_->view_first + test_->view_count && id < manager_->TestCount(); ++id) {
      test_->not_as_asked += (manager_->TestFirst(id) != manager_->TestRequested(id)) ? 1u : 0u;
      test_->not_whole += (manager_->TestFirst(id) != 0) ? 1u : 0u;
    }
    if (command == COMPARE) {
      Finish();
      std::vector<Slot*> read;
      for (Slot& slot : slots_) read.push_back(&slot);
      std::ranges::sort(read, {}, &Slot::value);
      std::ranges::for_each(read, [this](Slot* slot) { Read(slot); });
      Compare();
    }
    return true;
  }

  // One list that reads the textures, held until the request after its own is recorded.
  void RecordAndRun() {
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

    {
      const twattila::dlaa_helper::HitTextureTimer timer([this](float ms) { test_->open_ms_most = std::max(test_->open_ms_most, ms); });
      manager_->test_large_chunk_ = test_->large_chunk;
      // No wait: the lists before a manager is open read no views here (Live), and one of them may wait for this one.
      test_->open = (manager_->Open(device_.Get(), adapter_.Get(), game_, heap_.Get(), 8, [] { return true; }) ? 1u : 0u);
    }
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
    manager_->Record(list, value_ + 1, own_->GetCompletedValue(), asked_);
    QueryPerformanceCounter(&after);
    const double ms = static_cast<double>(after.QuadPart - before.QuadPart) * 1000. / static_cast<double>(frequency.QuadPart);
    test_->record_ms += ms;
    test_->record_ms_most = std::max(test_->record_ms_most, ms);
    test_->change_ms_most = std::max(test_->change_ms_most, manager_->test_change_ms_);
    if (test_->measured != 0 && ms > 4.) {
      std::printf("  list %u: Record %.1f ms, %.2f of it making and letting go; held %llu MiB\n", test_->records, ms, manager_->test_change_ms_, manager_->HeldBytes() >> 20u);
    }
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
    // The same list of the request before may run only now: whatever this Record did too early meets its trace.
    if (test_->fault == FAULT_NO_WAIT) Sleep(2);  // and the game's early write of the pages is done
    tw_test::EndIfAsked([&] { Finish(); });
    ++value_;
    released_ = std::max(released_, value_ - std::min<uint64_t>(value_, test_->lists));
    hold_->Signal(released_);
    queue_->Wait(hold_.Get(), value_);
    ID3D12CommandList* lists[] = {list};
    queue_->ExecuteCommandLists(1, lists);
    queue_->Signal(own_.Get(), value_);
    slot->value = value_;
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
      tw_test::EndIfAsked([&] { Finish(); });
      queue_->ExecuteCommandLists(1, lists);
      queue_->Signal(own_.Get(), ++value_);
      Finish();
      void* mapped = nullptr;
      Check(buffer->Map(0, nullptr, &mapped), "map");
      const bool decoded = test_->decoded != 0;
      const auto kind = hit::FamilyOf(expected.plan.format).kind;
      const uint32_t unit = UnitBytes(expected.plan.format);
      const uint32_t got_unit = (desc.Format == DXGI_FORMAT_R8_TYPELESS ? 1 : (decoded ? 4 : unit));
      const bool lacks_channels = desc.Format == DXGI_FORMAT_R8_TYPELESS && kind != hit::PAGE_DECODED_R8;
      uint64_t wrong = (lacks_channels ? bytes : 0);
      for (uint32_t mip = 0; mip < desc.MipLevels && !lacks_channels; ++mip) {
        const auto want = MipBytes(expected.plan, expected.number, expected.version, first + mip, test_->flat != 0);
        const auto units = hit::MipUnits(expected.plan.width, expected.plan.height, first + mip, UnitTexels(expected.plan.format));
        for (uint32_t y = 0; y < units.height; ++y) {
          const uint8_t* got = static_cast<const uint8_t*>(mapped) + places[mip].Offset + (size_t{y} * places[mip].Footprint.RowPitch);
          for (uint32_t x = 0; x < units.width * got_unit; ++x) {
            uint32_t channel = x % got_unit;
            if (kind == hit::PAGE_BGRX8 && channel == 3) continue;
            if (decoded && kind == hit::PAGE_BGRA8 && channel != 3) {
              channel = 2 - channel;
            }
            // A decoded texture of one channel reads as (r, 0, 0, 1).
            const int wanted = (channel < unit ? int{want[(((size_t{y} * units.width) + (x / got_unit)) * unit) + channel]} : (channel == 3 ? 255 : 0));
            wrong += (std::abs(int{got[x]} - wanted) > (decoded ? 1 : 0)) ? 1u : 0u;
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
  std::vector<ComPtr<ID3D12Fence>> fences_;  // each set's, held to the end: the queue may still wait for the last ones
  ComPtr<ID3D12Fence> own_;
  ComPtr<ID3D12Fence> hold_;
  uint64_t value_ = 0;
  uint64_t released_ = 0;     // the last list that may run
  uint64_t newest_read_ = 0;  // the newest list whose trace was read
  uint64_t waiting_ = 0;      // TestBlock::worker's request (0: none)
  uint64_t asked_ = 0;        // the request whose lists are recorded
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
  uint32_t flags = 0;  // Use's
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11ShaderResourceView> view;
};

struct Game {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  TestBlock* test = nullptr;
  hit::PageWriter& writer = hit::pages;  // the add-on's own, which its materials use
  std::deque<uint64_t> frames;  // the fence's value of each
  double write_ms = 0;
  double write_ms_most = 0;
  uint32_t writes = 0;
  bool flat = false;
  uint32_t frames_a_set = 0;  // a new set of the bridge's (another size, another fence) after so many; 0: none
  uint32_t sets = 0;
  uint32_t unread_at_set = 0;  // the last list not looked at when the new set's first request was filled
  uint32_t written_over = 0;   // ... and another one in its place
  int failed = 0;

  Game() {
    test = MapBlock<TestBlock>(TestName(GetCurrentProcessId()), true);
    if (test != nullptr) test->lists = 1;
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
    constexpr DWORD READY_MS = 300000;  // against a hang only: a full PC starts the helper late
    bridge_api::first_answer_ms = READY_MS;
    if (!bridge_api::Prepare(device.Get(), 64, 64)) End("the bridge");
    const ULONGLONG until = GetTickCount64() + READY_MS;
    while (std::atomic_ref(bridge_api::bridge.shared->ready).load() == 0) {
      if (GetTickCount64() > until) End("the helper was not ready in 300 s");
      Sleep(5);
    }
    // Its buffers and first heaps are made beside the frames; a cell's frames count from there.
    while (test->open == 0) {
      if (GetTickCount64() > until) End("the helper's texture manager was not open in 300 s");
      Frame();
      Answered();
      Sleep(1);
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
    const bool new_set = frames_a_set != 0 && command == TRACE && writes % frames_a_set == frames_a_set - 1;
    if (new_set) {
      ++sets;
      test->making_set = 1;
      if (!bridge_api::Prepare(device.Get(), (sets % 2 != 0) ? 128 : 64, 64)) End("a new set");
      frames.clear();  // the last fence's values
    }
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
      const uint32_t last_list = (new_set && writer.block_ != nullptr) ? writer.block_->to_helper.serial : 0;
      writer.Fill();
      if (last_list != 0 && std::atomic_ref(writer.block_->to_addon.looked).load() != last_list) {
        ++unread_at_set;
        written_over += (writer.block_->to_helper.serial != last_list) ? 1u : 0u;
      }
      test->making_set = 0;
      test->command = command;
      test->no_result = no_result ? 1u : 0u;
      test->decoded = (writer.Route() == hit::ROUTE_DECODED) ? 1u : 0u;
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

constexpr std::array<std::pair<const char*, uint32_t>, 16> FAULTS = {{{"nowait", FAULT_NO_WAIT},
                                                                     {"budget_kept", FAULT_BUDGET_KEPT},
                                                                     {"old_answer", FAULT_OLD_ANSWER},
                                                                     {"order", FAULT_ANY_ORDER},
                                                                     {"set", FAULT_UNWAITED_SET},
                                                                     {"freed", static_cast<uint32_t>(Fault::FREED_AT_ONCE)},
                                                                     {"descriptor", static_cast<uint32_t>(Fault::DESCRIPTOR_AT_ONCE)},
                                                                     {"index", static_cast<uint32_t>(Fault::INDEX_BEFORE_COPY)},
                                                                     {"record", static_cast<uint32_t>(Fault::CUT_IN_RECORD_ONLY)},
                                                                     {"larger", static_cast<uint32_t>(Fault::LARGER_OF_OLD_AND_NEW)},
                                                                     {"game", static_cast<uint32_t>(Fault::GAME_LEFT_OUT)},
                                                                     {"rows", static_cast<uint32_t>(Fault::ROWS_KEPT_AT_RESTART)},
                                                                     {"value", static_cast<uint32_t>(Fault::VALUE_OF_THE_LIST_THAT_TOOK)},
                                                                     {"cuts", static_cast<uint32_t>(Fault::CUTS_NOT_COUNTED)},
                                                                     {"kept", static_cast<uint32_t>(Fault::HEAPS_KEPT)},
                                                                     {"alias", static_cast<uint32_t>(Fault::NO_ALIASING_BARRIER)}}};

constexpr uint64_t MIB = 1ull << 20;

uint32_t WholeChain(uint32_t width, uint32_t height) { return static_cast<uint32_t>(std::bit_width(std::max(width, height))); }

void Flat(Game* game, std::string_view cell) {
  constexpr uint32_t COUNT = 64;
  constexpr uint32_t FRAMES = 600;
  const bool cross = cell == "cross";
  const uint32_t busy = FRAMES - (cross ? 150 : 30);
  auto* test = game->test;
  game->flat = true;
  test->flat = 1;
  test->lists = (cell == "flat_a" || cell == "flat_b" ? 3 : 1);
  if (cell == "flat_b") game->writer.test_refused_route_ = hit::ROUTE_BYTES;
  std::mt19937 random(2386);
  const auto frames_to_next = [&] { return (cross ? 1 + (random() % 6) : 8 + (random() % 9)); };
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
    next[index] = frames_to_next();
    textures.push_back(game->Make(plan, index));
  }
  test->targets_given = 1;
  test->unit_level = -30.f;
  uint32_t known_at = UINT32_MAX;
  uint32_t frame = 0;
  // The route's probes come before any texture: drawn (and changed) from the first frame whose list can hold one.
  const auto drawn = [&](uint32_t index) { return known_at <= frame && frame - known_at >= index / hit::MAX_FIRST_TEXTURES; };
  for (; frame < FRAMES; ++frame) {
    if (known_at == UINT32_MAX && game->writer.Route() != hit::ROUTE_NONE) known_at = frame;
    for (uint32_t index = 0; index < COUNT; ++index) {
      if (!drawn(index)) {
        ++next[index];
        continue;
      }
      if (frame == next[index] && frame < busy) {
        next[index] += frames_to_next();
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
      test->count = (known_at <= frame ? COUNT : 0);
      test->expected_count = (cell == "flat_b" ? 0 : COUNT);  // decoded blocks have no bytes of the game's to compare with
      for (uint32_t index = 0; index < COUNT; ++index) {
        test->versions[frame][index] = static_cast<uint16_t>(drawn(index) ? textures[index].version : 0);
        test->targets[frame][index] = targets[index];
        test->expected[index] = {hit::FIRST_ID + index, index, textures[index].version, textures[index].plan};
      }
    };
    game->Frame((cell == "lost" && frame % 20 == 19 && frame + 40 < FRAMES) ? NO_TRACE : TRACE, cell == "flat_none" && frame % 5 >= 3);
  }
  game->Frame(COMPARE);
  game->Answered();
  std::printf("  route %u known at frame %u; %u traces of %u textures: %u wrong colours, %u missing, %u late (%u by their bytes, worst %u frames, at most %u changes on their way), %u freed in flight\n",
              game->writer.Route(), known_at, test->traces_read, COUNT, test->wrong_colours, test->missing, test->late, test->late_bytes, test->worst_late, test->most_changes, test->freed_in_flight);
  std::printf("  after %u quiet frames: %u textures stale, %u mips compared, %llu wrong bytes, %s\n", FRAMES - busy, test->stale, test->compared_mips, test->wrong_bytes,
              (test->settled != 0 ? "nothing on its way" : "a load still on its way"));
  game->Bar("traces read", test->traces_read > FRAMES * 9 / 10);
  game->Bar("the route", game->writer.Route() == (cell == "flat_b" ? hit::ROUTE_DECODED : hit::ROUTE_BYTES));
  game->Bar("colours", test->wrong_colours == 0);
  game->Bar("freed", test->freed_in_flight == 0);
  game->Bar("all right at the end", test->stale == 0 && test->wrong_bytes == 0 && test->settled != 0);
  if (cell != "lost") {
    game->Bar("missing", test->missing == 0);
    game->Bar("late", (cross ? test->late_bytes : test->late) == 0);
  }
}

// The new sets that must meet a list the helper has not read (Game::frames_a_set). The helper's worker reads a list a request later, so
// that one goes out every second request: which sets meet one hangs on the requests before them, hence on the PC's speed.
constexpr uint32_t UNREAD_SETS = 3;

// Frames until the helper has nothing on its way for a while, and until enough new sets met an unread list.
void Settle(Game* game, std::vector<GameTexture*> drawn, uint32_t frames = 60) {
  auto* test = game->test;
  for (uint32_t frame = 0, quiet = 0; quiet < frames; ++frame) {
    if (frame > 3000) {
      std::printf("  route %u, %u ids there, %s, %u in flight freed, %u of %u new sets with an unread list\n", game->writer.Route(), test->resident,
                  (test->settled != 0 ? "nothing on its way" : "a load on its way"), test->freed_in_flight, game->unread_at_set, game->sets);
      End("it did not settle");
    }
    std::vector<Expected> expected;
    for (GameTexture* texture : drawn) {
      const uint32_t id = game->writer.Use(texture->view.Get(), texture->flags);
      for (uint32_t layer = 0; layer < texture->layers; ++layer) expected.push_back({id + layer, texture->number + layer, texture->version, texture->plan});
    }
    const bool last = quiet + 1 == frames;
    game->on_fill = [&] {
      const bool sets_met = game->frames_a_set == 0 || game->unread_at_set >= UNREAD_SETS;
      const bool pages_there = (game->writer.kinds_wanted_ & ~game->writer.pages_.kinds) == 0;  // else a texture waits for its page, and the helper has no load of it
      quiet = (test->settled != 0 && game->writer.Route() != hit::ROUTE_NONE && sets_met && pages_there) ? quiet + 1 : 0;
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
  const bool new_sets = cell == "bytes_new_set";
  test->worker = (new_sets || cell == "bytes_worker") ? 1u : 0u;
  game->frames_a_set = new_sets ? 25 : 0;
  if (decoded) game->writer.test_refused_route_ = hit::ROUTE_BYTES;
  std::vector<GameTexture> textures;
  uint32_t number = 0;
  const auto add = [&](DXGI_FORMAT format, uint32_t width, uint32_t height, uint32_t layers = 1) {
    textures.push_back(game->Make({format, width, height, WholeChain(width, height)}, number, layers));
    number += layers;
  };
  for (const DXGI_FORMAT format : {DXGI_FORMAT_BC1_UNORM, DXGI_FORMAT_BC1_UNORM_SRGB, DXGI_FORMAT_BC3_UNORM, DXGI_FORMAT_BC3_UNORM_SRGB, DXGI_FORMAT_B8G8R8A8_UNORM,
                                   DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, DXGI_FORMAT_B8G8R8X8_UNORM, DXGI_FORMAT_BC2_UNORM, DXGI_FORMAT_BC4_UNORM, DXGI_FORMAT_BC5_UNORM,
                                   DXGI_FORMAT_BC7_UNORM_SRGB, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_R8_UNORM}) {
    if (decoded && UnitTexels(format) != 1) continue;  // the truth here is the bytes; flat_b reads decoded blocks
    if (decoded && format == DXGI_FORMAT_B8G8R8X8_UNORM) continue;
    add(format, 1024, 512);
    add(format, 1012, 1012);
    add(format, 64, 64);
    add(format, 4, 4);
    add(format, 128, 2048);
    add(format, 256, 256, 3);
  }
  for (const DXGI_FORMAT format : {DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, DXGI_FORMAT_R8_UNORM}) {
    add(format, 1024, 4096);
    add(format, 300, 77);
  }
  add(DXGI_FORMAT_R8_UNORM, 1024, 4096);
  textures.back().flags = hit::DEFINE_ONE_CHANNEL;
  add(DXGI_FORMAT_R8_UNORM, 300, 77);
  textures.back().flags = hit::DEFINE_ONE_CHANNEL;
  add(DXGI_FORMAT_R8_UNORM, 8192, 2048);  // two parts
  textures.back().flags = hit::DEFINE_ONE_CHANNEL;
  if (decoded) {
    add(DXGI_FORMAT_B8G8R8A8_UNORM, 4096, 4096);  // four parts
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
  game->Bar("the route", game->writer.Route() == (decoded ? hit::ROUTE_DECODED : hit::ROUTE_BYTES));
  if (new_sets) {
    std::printf("  %u new sets, %u of them with a list the helper had not read: %u written over\n", game->sets, game->unread_at_set, game->written_over);
    game->Bar("new sets with an unread list", game->unread_at_set >= UNREAD_SETS);
    game->Bar("no unread list written over", game->written_over == 0);
  }
}

// The frames' pace (Sleep's steps are up to 15.6 ms).
void WaitUntil(std::chrono::steady_clock::time_point end) {
  static const HANDLE timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
  LARGE_INTEGER left = {.QuadPart = -std::chrono::duration_cast<std::chrono::nanoseconds>(end - std::chrono::steady_clock::now()).count() / 100};
  if (left.QuadPart < 0 && SetWaitableTimerEx(timer, &left, 0, nullptr, nullptr, nullptr, 0)) WaitForSingleObject(timer, 100);
}

// Frames in which `textures` are drawn and the first `read` ids are read at `unit_level`; `each` before every one.
void Draw(Game* game, const std::vector<GameTexture>& textures, uint32_t frames, uint32_t read, float unit_level, const std::function<void(uint32_t)>& each = nullptr) {
  auto* test = game->test;
  for (uint32_t frame = 0; frame < frames; ++frame) {
    const auto start = std::chrono::steady_clock::now();
    if (each) each(frame);
    for (const GameTexture& texture : textures) game->writer.Use(texture.view.Get());
    game->on_fill = [&] {
      test->first_id = test->view_first = hit::FIRST_ID;
      test->count = test->view_count = read;
      test->unit_level = unit_level;
    };
    game->Frame();
    WaitUntil(start + std::chrono::milliseconds(8));
  }
  game->on_fill = nullptr;
  game->Answered();
}

void Policy(Game* game) {
  auto* test = game->test;
  test->budget = 2ull << 30;
  const Plan square = {DXGI_FORMAT_BC3_UNORM, 2048, 2048, 12};
  // By id: the first four are read, where a texture of 2048 x 2048 wants its mip 1 and one of 2048 x 512 its mip 0.
  enum : uint32_t { COLOUR, CUTOUT, TWIN, LONG, NORMAL, READ = NORMAL };
  std::vector<GameTexture> textures;
  for (uint32_t number = 0; number < 5; ++number) {
    textures.push_back(game->Make((number == LONG) ? Plan{DXGI_FORMAT_BC3_UNORM, 2048, 512, 12} : square, number));
  }
  GameTexture twin;
  uint32_t twin_id = 0;
  const auto run = [&](const char* what, bool cutouts) {
    Draw(game, textures, 400, READ, -10.f, [&](uint32_t) {
      for (const GameTexture& texture : textures) game->writer.Use(texture.view.Get());  // the ids in this order
      game->writer.Relate(game->writer.Use(textures[COLOUR].view.Get()), game->writer.Use(textures[NORMAL].view.Get()));
      if (cutouts) {
        game->writer.Use(textures[CUTOUT].view.Get(), hit::DEFINE_KEEP_TOP);
        twin_id = game->writer.Use(twin.view.Get(), hit::DEFINE_KEEP_TOP);
      }
    });
    std::printf("  %s: held from mip: colour %u, its normal map %u; long %u; cut-out %u, the twin's %u\n", what, test->held[COLOUR], test->held[NORMAL], test->held[LONG], test->held[CUTOUT],
                test->held[TWIN]);
    game->Bar("the normal map follows its colour texture", test->held[COLOUR] == 1 && test->held[NORMAL] == 1);
    game->Bar("a long texture has the mip its reads ask for", test->held[LONG] == 0);
    const uint32_t wanted = (cutouts ? 0 : 1);
    game->Bar("a cut-out keeps its mip 0", test->held[CUTOUT] == wanted);
    game->Bar("a cut-out's twin keeps its mip 0", test->held[TWIN] == wanted);
  };
  run("relations said first", false);
  twin = game->Make(square, TWIN);
  run("two cut-outs since", true);
  game->Bar("one id for the twins", twin_id == game->writer.Use(textures[TWIN].view.Get()));
  game->on_fill = nullptr;
  game->Frame(FRESH_MANAGER);
  run("a fresh manager", true);
}

void Channels(Game* game, bool decoded) {
  auto* test = game->test;
  test->budget = 2ull << 30;
  if (decoded) game->writer.test_refused_route_ = hit::ROUTE_BYTES;
  GameTexture texture = game->Make({(decoded ? DXGI_FORMAT_B8G8R8A8_UNORM : DXGI_FORMAT_R8_UNORM), 512, 512, 10}, 0);
  for (uint32_t frame = 0; frame < 60; ++frame) {
    game->writer.Use(texture.view.Get(), hit::DEFINE_ONE_CHANNEL);
    game->Frame();
  }
  Settle(game, {&texture});
  std::printf("  route %u: %u mips compared, %llu wrong bytes\n", game->writer.Route(), test->compared_mips, test->wrong_bytes);
  game->Bar("bytes", test->wrong_bytes == 0 && test->compared_mips == 10);
  game->Bar("the route", game->writer.Route() == (decoded ? hit::ROUTE_DECODED : hit::ROUTE_BYTES));
}

void Alpha(Game* game, bool decoded) {
  auto* test = game->test;
  test->budget = 2ull << 30;
  if (decoded) game->writer.test_refused_route_ = hit::ROUTE_BYTES;
  std::array<GameTexture, 2> textures = {game->Make({DXGI_FORMAT_A8_UNORM, 1485, 1240, 1}, 0), game->Make({DXGI_FORMAT_A8_UNORM, 64, 64, 7}, 1)};
  for (GameTexture& texture : textures) texture.flags = hit::DEFINE_KEEP_TOP | hit::DEFINE_ONE_CHANNEL;
  for (const char* what : {"as made", "written anew"}) {
    if (what[0] == 'w') {
      for (GameTexture& texture : textures) game->WriteAnew(&texture);
    }
    Settle(game, {&textures[0], &textures[1]});
    std::printf("  route %u, %s: %u mips compared, %llu wrong bytes\n", game->writer.Route(), what, test->compared_mips, test->wrong_bytes);
    game->Bar(what, test->wrong_bytes == 0 && test->compared_mips == 8);
  }
  game->Bar("the route", game->writer.Route() == (decoded ? hit::ROUTE_DECODED : hit::ROUTE_BYTES));
}

void Keep(Game* game) {
  constexpr uint32_t WALK = 64;
  constexpr uint32_t FRAMES = 400;
  enum : uint32_t { MASK, NOT_KEPT, COLOUR, TWIN, COUNT };
  auto* test = game->test;
  test->budget = 2ull << 30;
  std::vector<GameTexture> textures;
  textures.push_back(game->Make({DXGI_FORMAT_R8_UNORM, 1024, 1024, 11}, MASK));
  textures.push_back(game->Make({DXGI_FORMAT_R8_UNORM, 1024, 1024, 11}, NOT_KEPT));
  textures.push_back(game->Make({DXGI_FORMAT_BC3_UNORM, 512, 512, 10}, COLOUR));
  textures.push_back(game->Make({DXGI_FORMAT_BC3_UNORM, 512, 512, 10}, COLOUR));
  std::array<uint32_t, COUNT> ids = {};
  std::ranges::transform(textures, ids.begin(), [&](const GameTexture& texture) { return game->writer.Use(texture.view.Get()); });
  Settle(game, {textures.data(), &textures[NOT_KEPT], &textures[COLOUR], &textures[TWIN]});
  const uint32_t twin_now = game->writer.Use(textures[TWIN].view.Get());
  const uint32_t replaced = (twin_now == ids[TWIN]) ? ids[COLOUR] : ids[TWIN];  // Merge's: whichever hash came second
  std::vector<Expected> expected;
  for (const uint32_t kept : {uint32_t{MASK}, uint32_t{COLOUR}, uint32_t{TWIN}}) expected.push_back({ids[kept], textures[kept].number, 1, textures[kept].plan});
  textures.clear();
  game->context->Flush();
  const auto held = [&](uint32_t id) { return !game->writer.textures_[id].views.empty(); };
  bool all_named = true;
  const auto frames = [&](uint32_t count, bool keeps) {
    for (uint32_t frame = 0; frame < count; ++frame) {
      if (keeps && frame % WALK == 0) {
        for (const Expected& texture : expected) all_named = game->writer.Keep(texture.id) && all_named;
      }
      const bool last = keeps && frame + 1 == count;
      game->on_fill = [&] {
        test->first_id = hit::FIRST_ID;
        test->count = COUNT;
        test->unit_level = -30.f;
        test->expected_count = static_cast<uint32_t>(expected.size());
        std::ranges::copy(expected, test->expected.begin());
      };
      game->Frame(last ? COMPARE : TRACE);
    }
    game->Answered();
  };
  frames(FRAMES, true);
  const bool all_held = std::ranges::all_of(expected, [&](const Expected& texture) { return held(texture.id); });
  const bool other_held = held(ids[NOT_KEPT]);
  std::printf("  %u frames, the game's own references gone: kept %s (%u mips, %llu wrong bytes; id %u took %u's place), the one not named %s\n", FRAMES, (all_held ? "all held" : "NOT all held"),
              test->compared_mips, test->wrong_bytes, twin_now, replaced, (other_held ? "STILL held" : "let go of"));
  game->Bar("kept with every byte", all_held && test->compared_mips == 31 && test->wrong_bytes == 0);
  game->Bar("two alike, one of them replaced", twin_now != replaced);
  game->Bar("not named, let go of", !other_held);
  game->Bar("Keep says which", all_named && !game->writer.Keep(ids[NOT_KEPT]));
  frames(2 * WALK + 8, false);
  game->Bar("let go of once Keep stops", std::ranges::none_of(expected, [&](const Expected& texture) { return held(texture.id); }));
  // The next texture with this id: what is known of the one before it must not count for it.
  const uint32_t version = game->writer.textures_[ids[MASK]].version;
  game->writer.Free(ids[MASK]);
  game->Bar("no version twice for an id", game->writer.textures_[ids[MASK]].version > version);
}

// A picture with two of cloth_table.hpp's keys, mip 0's and mip 1's (market awnings, 128 x 256 and 64 x 128): the game's own is not ours to ship, so
// blocks of one value and eight in each mip chosen so that the sum of hit_texture_hash.hlsli over the mip is that key, worked out on the processor.
void Keys(Game* game) {
  constexpr uint32_t WIDTH = 128;
  constexpr uint32_t HEIGHT = 256;
  constexpr uint32_t MIPS = 9;
  constexpr std::array<uint64_t, 2> KEYS = {0x30F3506135A4D6D8, 0x3CABADC29D4A985E};
  constexpr std::array<std::array<uint32_t, 8>, 2> CHOSEN = {{{0x93D6, 0x77B1, 0x1943A, 0x6EF0, 0x28A3, 0xB427, 0x1ED2A, 0x2184}, {0x7BD2, 0x1B17D, 0x15BEB, 0x791F, 0xFCF1, 0x14517, 0x1AF01, 0x14757}}};
  game->test->budget = 2ull << 30;
  const auto picture_of = [&](uint64_t changed) {
    std::array<std::vector<uint64_t>, MIPS> blocks;
    std::array<D3D11_SUBRESOURCE_DATA, MIPS> data = {};
    for (uint32_t mip = 0; mip < MIPS; ++mip) {
      const hit::Box units = hit::MipUnits(WIDTH, HEIGHT, mip, 4);
      blocks[mip].assign(size_t{units.width} * units.height, 0x4A298C51u);
      if (mip < KEYS.size()) std::ranges::transform(CHOSEN[mip], blocks[mip].begin(), [](uint32_t chosen) { return (uint64_t{chosen} << 32u) | 0x4A298C51u; });
      data[mip] = {blocks[mip].data(), units.width * 8};
    }
    blocks[0].back() ^= changed;
    const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = MIPS, .ArraySize = 1, .Format = DXGI_FORMAT_BC1_TYPELESS,
                                       .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    ComPtr<ID3D11Texture2D> texture;
    Check(game->device->CreateTexture2D(&desc, data.data(), &texture), "a picture");
    return texture;
  };
  const auto view_of = [&](ID3D11Texture2D* texture, uint32_t mip) {
    const D3D11_SHADER_RESOURCE_VIEW_DESC desc = {.Format = DXGI_FORMAT_BC1_UNORM_SRGB, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D, .Texture2D = {.MostDetailedMip = mip, .MipLevels = MIPS - mip}};
    ComPtr<ID3D11ShaderResourceView> view;
    Check(game->device->CreateShaderResourceView(texture, &desc, &view), "a picture's view");
    return view;
  };
  const ComPtr<ID3D11Texture2D> picture = picture_of(0);
  const ComPtr<ID3D11Texture2D> one_byte = picture_of(uint64_t{1} << 56u);
  const std::array<ComPtr<ID3D11ShaderResourceView>, 3> views = {view_of(picture.Get(), 0), view_of(picture.Get(), 1), view_of(one_byte.Get(), 0)};
  std::array<std::optional<uint64_t>, 3> keys;
  uint32_t frames = 0;
  for (; frames < 400 && !std::ranges::all_of(keys, [](const auto& key) { return key.has_value(); }); ++frames) {
    for (size_t index = 0; index < views.size(); ++index) {
      keys[index] = game->writer.KeyOf(game->writer.Use(views[index].Get()));
    }
    game->Frame();
  }
  game->Answered();
  std::printf("  after %u frames: mip 0 on %016llX, mip 1 on %016llX, one byte changed %016llX\n", frames, keys[0].value_or(0), keys[1].value_or(0), keys[2].value_or(0));
  game->Bar("the picture's key", keys[0] == KEYS[0]);
  game->Bar("without its first mip", keys[1] == KEYS[1]);
  game->Bar("CONTROL: one byte changed is another picture", keys[2].has_value() && keys[2] != KEYS[0]);
}

void RouteOff(Game* game) {
  game->writer.test_refused_route_ = hit::ROUTE_BYTES;
  game->writer.test_wrong_probe_ = hit::PAGE_DECODED_RGBA8;
  uint32_t frames = 0;
  for (; frames < 200 && !game->writer.TestOff() && game->writer.Route() == hit::ROUTE_NONE; ++frames) Draw(game, {}, 1, 0, 0.f);
  std::printf("  after %u frames: %s\n", frames, (game->writer.TestOff() ? "off" : "NOT off"));
  game->Bar("off", game->writer.TestOff());
}

void Masks(Game* game) {
  constexpr uint32_t COUNT = 100;
  auto* test = game->test;
  test->budget = 2ull << 30;
  while (game->writer.Route() == hit::ROUTE_NONE) Draw(game, {}, 1, 0, 0.f);
  std::vector<GameTexture> textures;
  std::vector<GameTexture*> drawn;
  for (uint32_t number = 0; number < COUNT; ++number) {
    textures.push_back(game->Make({DXGI_FORMAT_R8_UNORM, 1024, 1024, 11}, number));
    textures.back().flags = hit::DEFINE_KEEP_TOP | hit::DEFINE_ONE_CHANNEL;
  }
  for (GameTexture& texture : textures) drawn.push_back(&texture);
  game->write_ms = game->write_ms_most = 0;
  game->writes = 0;
  Settle(game, drawn);
  Draw(game, {}, 30, 0, 0.f);  // the helper's worker opens the smaller set in its own time
  uint64_t pages = 0;
  for (uint32_t kind = 0; kind < hit::PAGE_KINDS; ++kind) {
    const auto& shape = hit::PAGES[kind];
    pages += ((game->writer.pages_.kinds & (1u << kind)) != 0 ? uint64_t{shape.width} * shape.height * shape.unit_bytes : 0);
  }
  std::printf("  REPORT: route %u, pages %llu MiB; %u new masks of 1024 x 1024: Write %.2f ms in all over %u frames, the longest %.2f ms (beside other jobs)\n", game->writer.Route(), pages / MIB, COUNT,
              game->write_ms, game->writes, game->write_ms_most);
  game->Bar("a page of their kind and of the two block kinds, no others", pages == 40 * MIB);
  game->Bar("bytes", test->wrong_bytes == 0 && test->compared_mips == COUNT * 11);
}

// A night battle's masks (a recording of 12-24: 231, 65 MiB of them larger than 256 KiB) and more of the large ones, so that the last
// chunk is less than half free.
void MasksMemory(Game* game, bool card_full) {
  constexpr std::array<std::tuple<uint32_t, uint32_t, uint32_t>, 9> SIZES = {{{2048, 2048, 20}, {1024, 1024, 56}, {512, 512, 39}, {512, 1024, 18}, {512, 256, 13}, {512, 128, 22}, {256, 256, 11}, {256, 64, 19}, {256, 32, 35}}};
  auto* test = game->test;
  test->budget = (card_full ? 0 : 2ull << 30);  // 0: the class's own
  if (card_full) {
    game->writer.test_game_bytes_ = 1ull << 40;  // more than any card holds
  }
  std::vector<GameTexture> textures;
  std::vector<GameTexture*> drawn;
  uint64_t large_bytes = 0;
  uint64_t small_bytes = 0;
  uint32_t mips = 0;
  for (const auto& [width, height, count] : SIZES) {
    for (uint32_t number = 0; number < count; ++number) {
      const Plan plan = {DXGI_FORMAT_BC1_UNORM, width, height, WholeChain(width, height)};
      textures.push_back(game->Make(plan, static_cast<uint32_t>(textures.size())));
      textures.back().flags = hit::DEFINE_KEEP_TOP;
      uint64_t bytes = 0;
      for (uint32_t mip = 0; mip < plan.mips; ++mip) {
        const auto units = hit::MipUnits(width, height, mip, 4);
        bytes += uint64_t{units.width} * units.height * 8;
      }
      (bytes > (256ull << 10) ? large_bytes : small_bytes) += bytes;
      mips += plan.mips;
    }
  }
  for (GameTexture& texture : textures) drawn.push_back(&texture);
  Settle(game, drawn);
  const auto chunks = [](uint64_t bytes, uint64_t chunk) { return (bytes + chunk - 1) / chunk; };
  // A chunk's last piece is lost where the next texture is larger: 5 % is more than the largest one here (2.7 of 64 MiB).
  const uint64_t most = (chunks(large_bytes + (large_bytes / 20), 64 * MIB) * 64) + (chunks(small_bytes + (small_bytes / 20), 16 * MIB) * 16);
  std::printf("  %zu masks, %llu + %llu KiB: heaps for %llu MiB at most; held %llu MiB, used %llu, the process grew by %llu\n", textures.size(), large_bytes >> 10u, small_bytes >> 10u, most, test->held_bytes / MIB,
              test->used / MIB, test->process_grown / MIB);
  game->Bar("every byte", test->wrong_bytes == 0 && test->compared_mips == mips);
  game->Bar("no chunk more than they fill", test->held_bytes <= (most * MIB) + (test->used - large_bytes - small_bytes));
  game->Bar("the process grew by what is held", std::abs(static_cast<double>(test->process_grown) - static_cast<double>(test->held_bytes)) <= 0.05 * static_cast<double>(test->held_bytes));
}

// Masks that come to materials while nothing is free on the card: the materials' smallest mips (24 KiB each) are more than the one raise the
// budget's floor leaves.
void MasksBeside(Game* game) {
  constexpr uint32_t MATERIALS = 200;
  constexpr uint32_t MASKS = 60;
  auto* test = game->test;
  test->budget = 0;  // the class's own
  game->writer.test_game_bytes_ = 1ull << 40;  // more than any card holds
  std::vector<GameTexture> textures;
  std::vector<GameTexture*> drawn;
  for (uint32_t number = 0; number < MATERIALS + MASKS; ++number) {
    textures.push_back(game->Make(number < MATERIALS ? Plan{DXGI_FORMAT_B8G8R8A8_UNORM, 256, 256, 9} : Plan{DXGI_FORMAT_BC1_UNORM, 1024, 1024, 11}, number));
    textures.back().flags = (number < MATERIALS ? 0u : hit::DEFINE_KEEP_TOP);
  }
  for (uint32_t number = 0; number < MATERIALS; ++number) drawn.push_back(&textures[number]);
  Settle(game, drawn);
  for (uint32_t number = MATERIALS; number < textures.size(); ++number) drawn.push_back(&textures[number]);
  Settle(game, drawn);
  const auto masks = test->held.begin() + MATERIALS;  // the ids follow the first draws
  const auto whole = std::count(masks, masks + MASKS, uint8_t{0});
  std::printf("  %d of %u masks whole; used %llu MiB of %llu, held %llu\n", static_cast<int>(whole), MASKS, test->used / MIB, test->budget_seen / MIB, test->held_bytes / MIB);
  game->Bar("every mask whole", whole == MASKS);
  game->Bar("every byte", test->wrong_bytes == 0);
}

// Two masks of blocks written anew in every frame, and in the middle one of each other kind of page, one after the other.
void Kinds(Game* game) {
  constexpr std::array<DXGI_FORMAT, 6> FORMATS = {DXGI_FORMAT_BC1_UNORM, DXGI_FORMAT_BC3_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_R8_UNORM, DXGI_FORMAT_B8G8R8X8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM};
  auto* test = game->test;
  test->budget = 2ull << 30;
  std::vector<GameTexture> textures;
  for (uint32_t number = 0; number < FORMATS.size(); ++number) {
    textures.push_back(game->Make({FORMATS[number], 512, 512, 10}, number));
    textures.back().flags = hit::DEFINE_KEEP_TOP;
  }
  Settle(game, {&textures[0], &textures[1]});
  Draw(game, {}, 30, 0, 0.f);  // the helper's worker opens the smaller set in its own time
  game->Bar("two pages for two kinds", game->writer.pages_.kinds == 3);
  const uint32_t untaken = game->writer.test_untaken_;
  uint32_t slowest = 0;
  for (uint32_t added = 2; added < FORMATS.size(); ++added) {
    uint32_t frames = 0;
    for (uint32_t held = NOT_HELD; held != 0 && frames < 200; ++frames) {
      const auto start = std::chrono::steady_clock::now();
      for (uint32_t index = 0; index <= added; ++index) game->writer.Use(textures[index].view.Get(), textures[index].flags);
      for (uint32_t index = 0; index < 2; ++index) game->WriteAnew(&textures[index]);
      game->on_fill = [&] {
        test->first_id = hit::FIRST_ID;
        test->count = added + 1;
        test->unit_level = -30.f;
      };
      game->Frame();
      game->Answered();
      held = test->held[added];
      WaitUntil(start + std::chrono::milliseconds(14));  // a game's frames, as in Targets: the worker's time does not go by frames
    }
    slowest = std::max(slowest, frames);
  }
  std::printf("  a mask of a kind that had no page is whole after %u frames at most; %u lists not taken meanwhile; kinds %#x\n", slowest, game->writer.test_untaken_ - untaken, game->writer.pages_.kinds);
  game->Bar("whole within 20 frames", slowest <= 20);
  if (slowest > 20) return;  // it would not settle
  game->Bar("no list lost to a change of pages", game->writer.test_untaken_ == untaken);
  std::vector<GameTexture*> drawn;
  for (GameTexture& texture : textures) drawn.push_back(&texture);
  Settle(game, drawn);
  game->Bar("every byte", test->wrong_bytes == 0 && test->compared_mips == 10 * FORMATS.size());
}

// The game lets go of everything in the frame after raises were asked for.
void Release(Game* game) {
  constexpr uint32_t COUNT = 40;
  constexpr uint32_t MORE = 16;
  auto* test = game->test;
  test->budget = 2ull << 30;
  test->targets_given = 1;
  const Plan plan = {DXGI_FORMAT_BC3_UNORM, 1024, 1024, 11};
  std::vector<GameTexture> textures;
  for (uint32_t number = 0; number < COUNT; ++number) textures.push_back(game->Make(plan, number));
  test->targets[0].fill(2);  // a copy that stays after its release (W2): only one down to its smallest mips goes
  Draw(game, textures, 120, COUNT, -30.f);
  test->targets[0].fill(0);
  Draw(game, textures, 1, COUNT, -30.f);
  // The ground's side is chosen by the budget (rt_material_table.hpp GroundSize): none from the scene before.
  game->Bar("a budget before", game->writer.Memory().first == test->budget);
  game->writer.ReleaseAll();
  game->Bar("no budget in the loading screen", game->writer.Memory().first == 0);
  textures.clear();
  Draw(game, textures, 1, COUNT, -30.f);
  game->Bar("nor from the answer to the last scene's list", game->writer.Memory().first == 0);
  Draw(game, textures, 7, COUNT, -30.f);
  game->Bar("the new scene's own", game->writer.Memory().first == test->budget);
  for (uint32_t number = 0; number < COUNT + MORE; ++number) textures.push_back(game->Make(plan, number));
  Draw(game, textures, 240, COUNT + MORE, -30.f);
  uint32_t coarse = 0;
  std::vector<Expected> expected;
  for (const GameTexture& texture : textures) {
    const uint32_t id = game->writer.Use(texture.view.Get());
    expected.push_back({id, texture.number, texture.version, texture.plan});
    coarse += (test->held[id - hit::FIRST_ID] != 0) ? 1u : 0u;
  }
  game->on_fill = [&] {
    test->expected_count = static_cast<uint32_t>(expected.size());
    std::ranges::copy(expected, test->expected.begin());
  };
  game->Frame(COMPARE);
  game->Answered();
  std::printf("  %zu textures drawn, %llu merged: %u without mip 0, %llu wrong bytes, %s, %u freed in flight\n", textures.size(), game->writer.TestMerged(), coarse, test->wrong_bytes,
              (test->settled != 0 ? "nothing on its way" : "loads still on their way"), test->freed_in_flight);
  game->Bar("each at its mip 0", coarse == 0);
  game->Bar("bytes", test->wrong_bytes == 0);
  game->Bar("nothing on its way", test->settled != 0);
  game->Bar("the copies found again", game->writer.TestMerged() == COUNT);
  game->Bar("freed", test->freed_in_flight == 0);
}

void CutWrite(Game* game) {
  constexpr uint32_t CUT_AT = 100;
  constexpr uint32_t FRAMES = 160;
  auto* test = game->test;
  game->flat = true;
  test->flat = 1;
  test->targets_given = 1;
  std::vector<GameTexture> textures;
  textures.push_back(game->Make({DXGI_FORMAT_BC3_UNORM, 1024, 1024, 11}, 0));
  test->plans[0] = textures[0].plan;
  for (uint32_t frame = 0; frame <= FRAMES; ++frame) {
    if (frame == CUT_AT) {
      game->Answered();
      test->late = test->worst_late = 0;  // from here on: the first raise is flat's matter
    }
    if (frame == CUT_AT + 1) game->WriteAnew(&textures[0]);
    game->writer.Use(textures[0].view.Get());
    game->on_fill = [&] {
      test->frame = frame;
      test->first_id = hit::FIRST_ID;
      test->count = (frame > 20 ? 1 : 0);
      test->unit_level = -30.f;
      test->targets[frame][0] = static_cast<uint8_t>(frame < CUT_AT ? 0 : 2);
      test->versions[frame][0] = static_cast<uint16_t>(textures[0].version);
      test->expected_count = 1;
      test->expected[0] = {hit::FIRST_ID, 0, textures[0].version, textures[0].plan};
    };
    game->Frame(frame == FRAMES ? COMPARE : TRACE);
  }
  game->Answered();
  std::printf("  written in the frame after a cut: held from mip %u, %u traces late, worst %u frames, %u wrong colours, %llu wrong bytes\n", test->held[0], test->late, test->worst_late,
              test->wrong_colours, test->wrong_bytes);
  game->Bar("the new bytes are there", test->late == 0 && test->stale == 0 && test->wrong_bytes == 0 && test->wrong_colours == 0);
}

void Cuts(Game* game) {
  constexpr uint32_t COUNT = 64;
  auto* test = game->test;
  test->budget = 1024 * MIB;
  test->targets_given = 1;
  std::vector<GameTexture> textures;
  for (uint32_t number = 0; number < COUNT; ++number) textures.push_back(game->Make({DXGI_FORMAT_BC3_UNORM, 2048, 2048, 12}, number));
  uint64_t most = 0;
  const auto run = [&](uint8_t first_mip, uint32_t frames) {
    for (uint32_t frame = 0; frame < frames; ++frame) {
      for (const GameTexture& texture : textures) game->writer.Use(texture.view.Get());
      game->on_fill = [&] {
        test->first_id = hit::FIRST_ID;
        test->count = COUNT;
        test->unit_level = -30.f;
        test->targets[0].fill(first_mip);
      };
      game->Frame();
      game->Answered();
      most = std::max(most, test->used);
    }
    return std::count(test->held.begin(), test->held.begin() + COUNT, first_mip);
  };
  const auto whole = run(0, 200);
  const uint64_t start = test->used;
  most = 0;
  const auto cut = run(1, 60);
  std::printf("  %lld of %u at mip 0: %llu MiB; all cut at once: most %llu MiB, then %lld at mip 1: %llu MiB\n", static_cast<long long>(whole), COUNT, start / MIB, most / MIB,
              static_cast<long long>(cut), test->used / MIB);
  game->Bar("all at mip 0", whole == COUNT);
  game->Bar("all at mip 1", cut == COUNT);
  game->Bar("at most 22 MiB above where it stood", most <= start + (22 * MIB));
}

void PartsLost(Game* game) {
  auto* test = game->test;
  test->targets_given = 1;
  GameTexture texture = game->Make({DXGI_FORMAT_BC3_UNORM, 8192, 8192, 14}, 7);
  for (uint32_t frame = 0; frame <= 120; ++frame) {
    game->writer.Use(texture.view.Get());
    game->on_fill = [&] {
      test->first_id = hit::FIRST_ID;
      test->count = 1;
      test->unit_level = -30.f;
      test->targets[0][0] = (frame < 60 ? 1 : 0);
      test->expected_count = 1;
      test->expected[0] = {hit::FIRST_ID, 7, 1, texture.plan};
    };
    game->Frame(frame == 120 ? COMPARE : (frame == 63 ? NO_TRACE : TRACE));
  }
  game->Answered();
  std::printf("  held from mip %u, %s, %llu wrong bytes\n", test->held[0], (test->settled != 0 ? "nothing on its way" : "a load still on its way"), test->wrong_bytes);
  game->Bar("every byte, nothing left on its way", test->wrong_bytes == 0 && test->settled != 0 && test->held[0] == 0);
}

void RelateLost(Game* game) {
  auto* test = game->test;
  test->budget = 2ull << 30;
  std::vector<GameTexture> textures;
  while (game->writer.Route() == hit::ROUTE_NONE) Draw(game, textures, 1, 0, 0.f);
  for (uint32_t number = 0; number < 2; ++number) textures.push_back(game->Make({DXGI_FORMAT_BC3_UNORM, 2048, 2048, 12}, number));
  const auto relate = [&](uint32_t) {
    const uint32_t colour = game->writer.Use(textures[0].view.Get());  // the ids in this order
    game->writer.Relate(colour, game->writer.Use(textures[1].view.Get()));
  };
  relate(0);
  game->on_fill = [&] { test->count = 0; };
  game->Frame(NO_TRACE);
  Draw(game, textures, 500, 1, -10.f, relate);
  std::printf("  the list that brought both was lost: colour from mip %u, its normal map from mip %u\n", test->held[0], test->held[1]);
  game->Bar("the normal map follows its colour texture", test->held[0] == 1 && test->held[1] == 1);
}

void Related(Game* game) {
  namespace material = twattila::rt_material;
  constexpr uint32_t OTHERS = 13;  // the most a rigid object's shader of the game has beside its colour map
  struct Material {
    const char* name = nullptr;
    uint32_t form = 0;
    std::vector<size_t> maps;  // MATERIAL_MAP_*, by slot; the first one leads
    size_t empty = MATERIAL_MAPS;
  };
  std::vector<Material> materials = {{"a rigid object's", MATERIAL_KIND_RIGID, {}}, {"a blend of textures'", MATERIAL_KIND_BLEND, {}}, {"a blend's without its first layer", MATERIAL_KIND_BLEND, {}, MATERIAL_MAP_BLEND_0}};
  for (size_t map = MATERIAL_MAP_DIFFUSE; map <= MATERIAL_MAP_DIFFUSE + OTHERS; ++map) materials[0].maps.push_back(map);
  for (size_t map = MATERIAL_MAP_BLEND_0; map < MATERIAL_MAP_BLEND_0 + 8; ++map) {
    materials[1].maps.push_back(map);
    if (map != materials[2].empty) {
      materials[2].maps.push_back(map);
    }
  }
  materials[1].maps.push_back(MATERIAL_MAP_NORMAL);
  materials[2].maps.push_back(MATERIAL_MAP_NORMAL);

  auto* test = game->test;
  test->budget = 2ull << 30;
  std::vector<GameTexture> textures;
  while (game->writer.Route() == hit::ROUTE_NONE) Draw(game, textures, 1, 0, 0.f);
  // The leading textures first, so that theirs are the first ids; then each material's others, and one of no material.
  const auto add = [&] { textures.push_back(game->Make({DXGI_FORMAT_BC3_UNORM, 2048, 2048, 12}, static_cast<uint32_t>(textures.size()))); };
  const auto leads = static_cast<uint32_t>(materials.size());
  for (uint32_t lead = 0; lead < leads; ++lead) add();
  std::vector<uint32_t> firsts;  // of each material's others
  std::vector<material::Surfaces::Writer> writers;
  for (const Material& made : materials) {
    firsts.push_back(static_cast<uint32_t>(textures.size()));
    auto& writer = writers.emplace_back();
    writer.map.textures.fill(material::NO_SLOT);
    writer.map.samplers.fill(material::NO_SLOT);
    for (size_t slot = 0; slot < made.maps.size(); ++slot) {
      writer.map.textures[static_cast<size_t>(material::Surfaces::RoleOf(made.maps[slot]))] = static_cast<uint8_t>(slot);
      if (slot != 0) add();
    }
    writer.views = static_cast<UINT>(made.maps.size());
    if (made.empty != MATERIAL_MAPS) {
      writer.map.textures[static_cast<size_t>(material::Surfaces::RoleOf(made.empty))] = static_cast<uint8_t>(writer.views++);
    }
  }
  const auto alone = static_cast<uint32_t>(textures.size());
  add();
  material::Surfaces surfaces;
  Draw(game, textures, 1200, leads, -10.f, [&](uint32_t) {
    for (uint32_t index = 0; index < textures.size(); ++index) {
      if (game->writer.Use(textures[index].view.Get()) != hit::FIRST_ID + index) End("ids not in order");
    }
    for (uint32_t index = 0; index < leads; ++index) {
      std::vector<ID3D11ShaderResourceView*> views = {textures[index].view.Get()};
      while (views.size() < materials[index].maps.size()) views.push_back(textures[firsts[index] + views.size() - 1].view.Get());
      game->context->ClearState();
      game->context->PSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
      if (surfaces.MaterialOf(game->context.Get(), writers[index], materials[index].form) != index + 1) End("a material's number");
    }
  });
  for (uint32_t index = 0; index < leads; ++index) {
    const auto others = std::span(test->held).subspan(firsts[index], materials[index].maps.size() - 1);
    std::printf("  %s: the leading texture from mip %u, of its %zu others %zd from the same; the last one from mip %u\n", materials[index].name, test->held[index], others.size(),
                std::ranges::count(others, test->held[index]), others.back());
    game->Bar(materials[index].name, test->held[index] == 1 && std::ranges::count(others, 1) == std::ssize(others));
  }
  // Nobody samples it, and there is room: Remix raises such a texture ahead of its first sample to all but its two largest mips
  // [RX rtx_texture_streaming.cpp:216-219 kPrefetchSkipsTopMips], here as the others would stand without their relation.
  constexpr uint32_t PREFETCH_FIRST = 2;
  std::printf("  a texture of no material: from mip %u, a prefetch's is %u\n", test->held[alone], PREFETCH_FIRST);
  game->Bar("CONTROL: a texture of no material has a prefetch's mips, not the read ones'", test->held[alone] == PREFETCH_FIRST);
}

void Present(Game* game) {
  const auto held_after = [&](bool present) {
    const Plan plan = {DXGI_FORMAT_BC1_UNORM, 64, 64, 7};
    GameTexture let_go = game->Make(plan, 1);
    GameTexture kept = game->Make(plan, 2);
    const auto references = [](IUnknown* object) {
      object->AddRef();
      return object->Release();
    };
    game->writer.Use(let_go.view.Get());
    game->writer.Use(kept.view.Get());
    // The first one's view holds a mark, and lets go of it when it goes itself.
    constexpr GUID MARK = {0x5b1c0d31, 0x2386, 0x4c1e, {0x9a, 0x11, 0x20, 0x26, 0x12, 0x22, 0x07, 0x00}};
    const GameTexture mark = game->Make(plan, 3);
    Check(let_go.view->SetPrivateDataInterface(MARK, mark.texture.Get()), "mark");
    const ULONG marked = references(mark.texture.Get());
    let_go = {};
    std::array<ULONG, 2> held = {};
    for (uint32_t frame = 0; frame < hit::RECENT_FRAMES + 3; ++frame) {
      if (present) {
        game->writer.Present();
      }
      if (frame == 2) {
        game->context->Flush();  // D3D11 destroys what is released with it
        held[0] = (references(mark.texture.Get()) == marked ? 1 : 0);
      }
    }
    held[1] = references(kept.view.Get()) - 1;
    game->writer.Reset();
    return held;
  };
  const auto kept = held_after(false);
  const auto gone = held_after(true);
  std::printf("  references of the writer's: without Present %lu and %lu, with it %lu after 3 of them and %lu after %u\n", kept[0], kept[1], gone[0], gone[1], hit::RECENT_FRAMES + 3);
  game->Bar("the control holds both", kept[0] != 0 && kept[1] != 0);
  game->Bar("what the game let go of is gone", gone[0] == 0);
  game->Bar("what is not drawn any more is gone", gone[1] == 0);
}

void Short(Game* game) {
  auto* test = game->test;
  test->budget = 2ull << 30;
  std::vector<GameTexture> textures;
  std::vector<GameTexture*> drawn;
  for (uint32_t number = 0; number < 24; ++number) textures.push_back(game->Make({DXGI_FORMAT_BC3_UNORM, 512, 512, 10}, number));
  for (GameTexture& texture : textures) drawn.push_back(&texture);
  Settle(game, drawn);
  std::printf("  24 textures, the first 40 not made: %u there, %u mips compared, %llu wrong bytes\n", test->resident, test->compared_mips, test->wrong_bytes);
  game->Bar("every byte", test->wrong_bytes == 0 && test->resident == 24 && test->compared_mips == 240);
}

void Off(Game* game) {
  std::vector<GameTexture> textures;
  textures.push_back(game->Make({DXGI_FORMAT_BC3_UNORM, 512, 512, 10}, 0));
  uint32_t frames = 0;
  while (frames < 200 && !game->writer.TestOff()) {
    Draw(game, textures, 1, 0, 0.f);
    ++frames;
  }
  const uint32_t id = game->writer.Use(textures[0].view.Get());
  textures[0].view->AddRef();
  const ULONG held = textures[0].view->Release() - 1;
  std::printf("  off after %u frames, id %u then, %lu references of the writer's left\n", frames, id, held);
  game->Bar("off within 140 frames", frames <= 140);
  game->Bar("nothing of the game's held", id == HIT_TEXTURE_NONE && held == 0);
}

void Many(Game* game) {
  constexpr uint32_t COUNT = 1655;
  auto* test = game->test;
  std::vector<GameTexture> textures;
  for (uint32_t number = 0; number < COUNT; ++number) textures.push_back(game->Make({DXGI_FORMAT_BC1_UNORM, 128, 128, 8}, number));
  uint32_t before = 0;
  uint32_t most = 0;
  uint32_t lists = 0;
  for (uint32_t frame = 0; frame < 200 && test->resident < COUNT; ++frame) {
    lists += (game->writer.Route() != hit::ROUTE_NONE ? 1u : 0u);
    if (lists == 1) {
      game->write_ms_most = test->record_ms_most = 0;  // the textures' own
    }
    Draw(game, textures, 1, 1, 0.f);
    most = std::max(most, test->resident - std::min(before, test->resident));
    before = test->resident;
  }
  std::printf("  %u of %u there after %u lists, at most %u more a list; the longest Write %.2f ms, Record %.2f ms (beside other jobs)\n", test->resident, COUNT, lists, most, game->write_ms_most,
              test->record_ms_most);
  game->Bar("at most 32 a list", most <= hit::MAX_FIRST_TEXTURES);
  game->Bar("all there in time", test->resident == COUNT && lists <= hit::Units(COUNT, hit::MAX_FIRST_TEXTURES) + 6);
}

// A cell that plays the helper in this process: a device on the game's card, the manager's heap, a list and the block.
struct OwnHelper {
  uint32_t process = GetCurrentProcessId();
  ComPtr<IDXGIAdapter3> adapter;
  ComPtr<ID3D12Device> device;
  ComPtr<ID3D12DescriptorHeap> heap;
  ComPtr<ID3D12CommandAllocator> allocator;
  ComPtr<ID3D12GraphicsCommandList2> list;
  hit::Block* block = MapBlock<hit::Block>(hit::BlockName(process), true);

  explicit OwnHelper(Game* game) {
    ComPtr<IDXGIDevice> dxgi_device;
    ComPtr<IDXGIAdapter> dxgi_adapter;
  Check(game->device.As(&dxgi_device), "DXGI device");
  Check(dxgi_device->GetAdapter(&dxgi_adapter), "DXGI adapter");
  Check(dxgi_adapter.As(&adapter), "DXGI adapter");
  Check(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device)), "device");
  const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = twattila::dlaa_helper::HitTextures::DESCRIPTORS,
                                                .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
  Check(device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&heap)), "heap");
  Check(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)), "allocator");
  Check(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list)), "list");
  if (block == nullptr) End("the block");
  block->version = hit::BLOCK_VERSION;
  block->bytes = sizeof(hit::Block);
  }
};

// What Record frees, by the order of the lists alone: all of them go into one that is never run, so this one process plays the
// add-on's part too and no fault here can reach the card's work.
void Restarts(Game* game) {
  constexpr uint32_t LISTS = 3;  // a request's: the path, the bounce, the direct light
  constexpr uint32_t COUNT = 8;
  const OwnHelper own(game);
  const auto& [process, adapter, device, heap, allocator, list, block] = own;
  ComPtr<ID3D12Resource> page;
  HANDLE page_handle = nullptr;
  const D3D12_HEAP_PROPERTIES page_heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
  const auto& shape = hit::PAGES[hit::PAGE_BLOCK_64];
  const D3D12_RESOURCE_DESC page_desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = shape.width, .Height = shape.height, .DepthOrArraySize = 1, .MipLevels = 1,
                                         .Format = shape.format, .SampleDesc = {.Count = 1}};
  Check(device->CreateCommittedResource(&page_heap, D3D12_HEAP_FLAG_SHARED, &page_desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&page)), "page");
  Check(device->CreateSharedHandle(page.Get(), nullptr, GENERIC_ALL, hit::PageName(process, 1, hit::PAGE_BLOCK_64).c_str(), &page_handle), "page handle");

  twattila::dlaa_helper::HitTextures manager;
  manager.fault_ = static_cast<Fault>(game->test->fault);
  manager.test_budget_ = 1ull << 30;
  for (const ULONGLONG until = GetTickCount64() + 5000; !manager.Open(device.Get(), adapter.Get(), process, heap.Get(), 0, [] { return true; }); Sleep(1)) {
    if (GetTickCount64() > until) End("the manager");
  }
  uint64_t value = 0;
  auto& input = block->to_helper;
  // A request's lists, the GPU `behind` lists back.
  const auto request = [&](uint64_t behind) {
    input.value = ++input.serial;
    for (uint32_t part = 0; part < LISTS; ++part) {
      ++value;
      manager.Record(list.Get(), value, value - std::min(value, behind), input.value);
      manager.TestTraced(value);
    }
  };
  const auto new_writer = [&] {
    ++input.epoch;
    input.define_count = input.run_count = 0;
    request(LISTS);  // finds the epoch, whose lists come only with the session it answers
    input.session = block->to_addon.session;
    input.route = hit::ROUTE_BYTES;
    input.pages_serial = 1;
    for (const ULONGLONG until = GetTickCount64() + 5000; block->to_addon.serial != input.serial; Sleep(1)) {  // the page is opened beside the lists
      if (GetTickCount64() > until) End("the page");
      request(LISTS);
    }
    const uint32_t first = hit::FirstOfMinimum(256, 256, 9, 4, true);
    for (uint32_t index = 0; index < COUNT; ++index) {
      input.defines[index] = {.id = hit::FIRST_ID + index, .size = 256u | (256u << 16u), .mips = 9, .view_format = DXGI_FORMAT_BC1_UNORM};
      input.runs[index] = {.id = hit::FIRST_ID + index, .version = 1, .target_first = static_cast<uint8_t>(first), .first_mip = static_cast<uint8_t>(first),
                           .mips = static_cast<uint8_t>(9 - first), .whole_update = 1};
    }
    input.define_count = input.run_count = COUNT;
    request(LISTS);
    input.define_count = input.run_count = 0;
  };
  new_writer();
  uint32_t there = 0;
  for (uint32_t index = 0; index < COUNT; ++index) there += (manager.TestResident(hit::FIRST_ID + index) ? 1u : 0u);
  request(LISTS);
  const uint64_t alive = manager.TestCountAlive();
  constexpr uint32_t RESTARTS = 5;
  for (uint32_t restart = 0; restart < RESTARTS; ++restart) {
    new_writer();
    request(LISTS);
  }
  const uint32_t freed = manager.test_freed_in_flight_;
  request(0);
  request(0);
  std::printf("  %u textures there, %u restarts, %llu lists: %u freed that a list may still read; %llu bytes alive at the end, %llu before\n", there, RESTARTS, value, freed,
              manager.TestCountAlive(), alive);
  game->Bar("the textures were there", there == COUNT);
  game->Bar("nothing freed that a list may still read", freed == 0);
  game->Bar("all of it freed afterwards", manager.TestCountAlive() == alive);
  game->Bar("no texture's first copy without an aliasing barrier", manager.test_unaliased_ == 0);
  const uint32_t session = block->to_addon.session;
  manager.NotRun(value - 1);
  game->Bar("NotRun of an older list changes nothing", block->to_addon.session == session && manager.TestCount() != 0);
  manager.NotRun(value);
  game->Bar("NotRun of the newest one starts anew", block->to_addon.session == session + 1 && manager.TestCount() == 0);
  Check(list->Close(), "list close");
  CloseHandle(page_handle);
}

// A list of before the manager is open, still on its way as Open writes the views: it must count into the empty feedback view it was
// recorded with, never into the manager's.
void Opened(Game* game) {
  const OwnHelper own(game);
  const auto& [process, adapter, device, heap, allocator, list, block] = own;
  ComPtr<ID3D12RootSignature> root;
  ComPtr<ID3D12PipelineState> pipeline;
  MakeTrace(device.Get(), &root, &pipeline);
  const auto buffer = [&](uint64_t bytes, D3D12_HEAP_TYPE type, D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state) {
    const D3D12_HEAP_PROPERTIES properties = {.Type = type};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = bytes, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1,
                                      .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = flags};
    ComPtr<ID3D12Resource> made;
    Check(device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&made)), "buffer");
    return made;
  };
  using twattila::dlaa_helper::HitTextures;
  const auto seen = buffer(64 * sizeof(Seen), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COMMON);
  const auto readback = buffer(HitTextures::FEEDBACK_BYTES, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST);
  const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
  ComPtr<ID3D12CommandQueue> queue;
  ComPtr<ID3D12Fence> hold;
  ComPtr<ID3D12Fence> done;
  Check(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue)), "queue");
  Check(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&hold)), "fence");
  Check(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&done)), "fence");

  HitTextures manager;
  manager.MakeViews(device.Get(), heap.Get(), 0);  // the empty ones, as the helper's start does
  uint64_t value = 0;
  const auto send = [&] {
    Check(list->Close(), "list close");
    queue->Wait(hold.Get(), ++value);
    ID3D12CommandList* lists[] = {list.Get()};
    tw_test::EndIfAsked([&] {
      hold->Signal(value);
      done->SetEventOnCompletion(value - 1, nullptr);
    });
    queue->ExecuteCommandLists(1, lists);
    queue->Signal(done.Get(), value);
  };
  const auto trace = [&] {
    ID3D12DescriptorHeap* heaps[] = {heap.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(root.Get());
    list->SetPipelineState(pipeline.Get());
    constexpr std::array<uint32_t, 5> CONSTANTS = {hit::FIRST_ID, 64, 0, 0, 0};
    list->SetComputeRoot32BitConstants(0, static_cast<UINT>(CONSTANTS.size()), CONSTANTS.data(), 0);
    list->SetComputeRootUnorderedAccessView(1, seen->GetGPUVirtualAddress());
    list->SetComputeRootDescriptorTable(2, heap->GetGPUDescriptorHandleForHeapStart());
    list->Dispatch(1, 1, 1);
    send();
  };
  // The lists sent so far run and end.
  const auto finish = [&] {
    hold->Signal(value);
    for (const ULONGLONG until = GetTickCount64() + 5000; done->GetCompletedValue() < value; Sleep(0)) {
      if (GetTickCount64() > until) End("the card's work did not end in 5 s");
    }
  };
  const auto again = [&] {
    finish();
    Check(allocator->Reset(), "allocator");
    Check(list->Reset(allocator.Get(), nullptr), "list");
  };
  const auto counted = [&] {
    again();
    list->CopyResource(readback.Get(), manager.feedback_.Get());
    send();
    finish();
    void* mapped = nullptr;
    Check(readback->Map(0, nullptr, &mapped), "map");
    const std::span counts(static_cast<const uint32_t*>(mapped), HitTextures::FEEDBACK_BYTES / sizeof(uint32_t));
    const uint64_t sum = std::accumulate(counts.begin(), counts.end(), uint64_t{0});
    readback->Unmap(0, nullptr);
    return sum;
  };
  trace();
  uint32_t waits = 0;
  bool on_its_way = false;
  const auto open = [&] {
    return manager.Open(device.Get(), adapter.Get(), process, heap.Get(), 0, [&] {
      ++waits;
      on_its_way = done->GetCompletedValue() < value;
      finish();
      return true;
    });
  };
  for (const ULONGLONG until = GetTickCount64() + 5000; !open(); Sleep(1)) {
    if (GetTickCount64() > until) End("the manager");
  }
  const bool stays_open = open();
  const uint64_t before = counted();
  again();
  trace();
  const uint64_t after = counted();
  std::printf("  the list of before counted %llu into the manager's feedback, one of after it %llu; %u waits\n", before, after, waits);
  game->Bar("one wait, with the list still on its way", waits == 1 && on_its_way && stays_open);
  game->Bar("the list of before reads the empty views", before == 0);
  game->Bar("CONTROL: a list of after reads the manager's", after != 0);
}

void Life(Game* game) {
  auto* test = game->test;
  test->budget = 2ull << 30;
  test->lists = 3;
  test->wait_for_first = 1;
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
  std::printf("  a fresh manager: %u ids there, %zu drawn, %llu merged so far, %llu wrong bytes\n", test->resident, textures.size(), game->writer.TestMerged(), test->wrong_bytes);
  game->Bar("a fresh manager has all of it again", test->wrong_bytes == 0);  // Compare counts one that is not there
  game->Bar("and no more than what is drawn or was merged", test->resident >= textures.size() && test->resident <= textures.size() + game->writer.TestMerged());

  // A new map: other textures, two of the old ones among them.
  const uint32_t of_the_old_map = test->resident;
  game->writer.ReleaseAll();
  textures.resize(2);
  for (uint32_t number = 30; number < 36; ++number) textures.push_back(game->Make((number % 2 == 0) ? big : small_plan, number));
  Settle(game, drawn());
  std::printf("  a new map: %u ids there, %zu drawn, %u of the old map's, %llu wrong bytes\n", test->resident, textures.size(), of_the_old_map, test->wrong_bytes);
  game->Bar("a new map", test->wrong_bytes == 0);
  // What the old map left stays while the budget pays for it (W2), and is found again by its content.
  game->Bar("and no more than what is drawn or was there", test->resident >= textures.size() && test->resident <= textures.size() + of_the_old_map);
  // The writer from nothing (the game's device made again), the helper's manager still there.
  for (uint32_t time = 0; time < 3; ++time) {
    const uint64_t merged = game->writer.TestMerged();
    // A new writer's first request already lets go of all the helper has: lists that read it are to be on their way then. Settle's last
    // frame has waited for the card.
    game->on_fill = nullptr;
    for (uint32_t frame = 0; frame < 3; ++frame) {
      for (const GameTexture& texture : textures) game->writer.Use(texture.view.Get());
      game->Frame();
    }
    game->writer.Reset();
    Settle(game, drawn());
    std::printf("  a fresh writer: %u ids there, %zu drawn, %llu merged since, %llu wrong bytes\n", test->resident, textures.size(), game->writer.TestMerged() - merged, test->wrong_bytes);
    game->Bar("a fresh writer", test->wrong_bytes == 0);
    game->Bar("and only what is drawn", test->resident >= textures.size() && test->resident <= textures.size() + (game->writer.TestMerged() - merged));
  }
  std::printf("  %u freed in flight\n", test->freed_in_flight);
  game->Bar("nothing freed that the card may read", test->freed_in_flight == 0);
}

constexpr uint32_t COUNT = 260;
constexpr uint32_t IN_VIEW = 144;
constexpr uint32_t FIRST_VIEW_FRAMES = 600;
constexpr uint32_t SECOND_VIEW_FRAMES = 900;
constexpr double FRAME_SECONDS = 0.0167;

// Remix's policy alone on Memory's two views: how many of the second one lack their mip 0 at its end. A raise takes three
// frames and a cut one; the budget is less the buffers and pages, one raise and one cut.
uint32_t WithoutMip0ByThePolicyAlone() {
  constexpr uint32_t MIPS = 12;
  constexpr uint64_t APART = (49 + 7) * MIB;
  dxvk::TextureStreaming policy;
  policy.m_texturesByStamp.resize(COUNT);
  std::array<uint32_t, COUNT> loading = {};
  for (auto& texture : policy.m_texturesByStamp) {
    texture.maxExtent = 2048;
    texture.mipLevels = MIPS;
    texture.loaderMinMips = 7;
    texture.canDemote = texture.inScene = true;
    for (uint32_t mips = 1; mips <= MIPS; ++mips) {
      const uint64_t units = hit::Units(1u << (mips - 1), 4);
      texture.bytesForMips[mips] = texture.bytesForMips[mips - 1] + (units * units * 16);
    }
  }
  uint32_t without = 0;
  for (uint32_t frame = 0; frame < FIRST_VIEW_FRAMES + SECOND_VIEW_FRAMES; ++frame) {
    const uint32_t view = (frame < FIRST_VIEW_FRAMES ? 0 : COUNT - IN_VIEW);
    without = 0;
    for (uint32_t id = 0; id < COUNT; ++id) {
      auto& texture = policy.m_texturesByStamp[id];
      if (loading[id] == 0 && texture.requestedMips != 0 && texture.requestedMips != texture.residentMips) {
        loading[id] = (texture.requestedMips > texture.residentMips ? 3 : 1);
      }
      if (loading[id] != 0 && --loading[id] == 0) {
        texture.residentMips = texture.requestedMips;
      }
      texture.isLoading = loading[id] != 0;
      const bool seen = id >= view && id < view + IN_VIEW;
      texture.sampledNeedMips = (seen ? MIPS : 0);
      std::fill_n(texture.samplesUsingLevel + 1, MIPS, (seen ? 1u : 0u));
      without += (seen && texture.residentMips != MIPS) ? 1u : 0u;
    }
    policy.update((1024 * MIB) - APART, 0, frame * FRAME_SECONDS);
  }
  return without;
}

void Memory(Game* game) {
  auto* test = game->test;
  test->budget = 1024 * MIB;
  std::vector<GameTexture> textures;
  const Plan plan = {DXGI_FORMAT_BC3_UNORM, 2048, 2048, 12};
  for (uint32_t number = 0; number < COUNT; ++number) textures.push_back(game->Make(plan, number));  // no two alike: they would share an id
  uint64_t most = 0;
  uint32_t above = 0;
  uint32_t miscounted = 0;
  uint32_t view = 0;
  const auto run = [&](uint32_t frames, const auto& each) {
    for (uint32_t frame = 0; frame < frames; ++frame) {
      const auto start = std::chrono::steady_clock::now();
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
      WaitUntil(start + std::chrono::duration_cast<std::chrono::steady_clock::duration>(std::chrono::duration<double>(FRAME_SECONDS)));
    }
  };
  const auto within = [&](uint32_t) {
    most = std::max(most, test->used);
    above += (test->budget_seen != 0 && test->used > test->budget_seen) ? 1u : 0u;  // 0: no list was taken yet
    miscounted += (test->used != test->alive || test->held_bytes != test->held_by_d3d12) ? 1u : 0u;
  };
  const auto report = [&](const char* what) {
    std::printf("  %s: %llu MiB used of %llu, most %llu, D3D12 says %llu; held %llu, the process grew by %llu; %u frames above, %u miscounted; in view %u not as asked, %u without mip 0\n", what,
                test->used / MIB, test->budget_seen / MIB, most / MIB, test->alive / MIB, test->held_bytes / MIB, test->process_grown / MIB, above, miscounted, test->not_as_asked, test->not_whole);
  };
  run(FIRST_VIEW_FRAMES, within);
  report("the first view, 600 frames");
  game->Bar("each texture in view as asked", test->not_as_asked == 0 && test->not_whole == 0);
  // Ids follow the first draws: the second view's new ones come after the first view's, in order.
  view = COUNT - IN_VIEW;
  run(SECOND_VIEW_FRAMES, within);
  report("another view, 900 frames");
  const uint32_t by_the_policy = WithoutMip0ByThePolicyAlone();
  std::printf("  the policy alone on these views: %u without mip 0\n", by_the_policy);
  game->Bar("each texture in the other view as asked", test->not_as_asked == 0);
  game->Bar("no more without mip 0 than by the policy alone", test->not_whole <= by_the_policy);
  game->Bar("never above the budget", above == 0);
  game->Bar("counted = alive", miscounted == 0);
  game->Bar("the process grew by what is held", std::abs(static_cast<double>(test->process_grown) - static_cast<double>(test->held_bytes)) <= 0.05 * static_cast<double>(test->held_bytes));

  const uint64_t start = test->used;
  test->budget = 512 * MIB;
  uint32_t under_at = UINT32_MAX;
  most = 0;
  run(120, [&](uint32_t frame) {
    most = std::max(most, test->used);
    miscounted += (test->used != test->alive || test->held_bytes != test->held_by_d3d12) ? 1u : 0u;
    if (under_at == UINT32_MAX && test->used <= 512 * MIB) under_at = frame + 1;
  });
  std::printf("  halved: from %llu MiB under 512 after %u frames, most %llu MiB, now %llu; held %llu\n", start / MIB, under_at, most / MIB, test->used / MIB, test->held_bytes / MIB);
  game->Bar("halved: under it within 60 frames", under_at <= 60);
  game->Bar("halved: at most 22 MiB above where it stood", most <= start + (22 * MIB));
  game->Bar("halved: counted = alive", miscounted == 0);

  // A card of 8 GiB where the game takes 6.5: half of what is left, and not the 1 GiB of the card's limit.
  test->budget = 0;
  test->card = 8192 * MIB;
  game->writer.test_game_bytes_ = 6656 * MIB;
  run(4, [](uint32_t) {});
  const uint64_t left = (8192 * MIB) - (6656 * MIB) - test->process_grown + (test->held_bytes - test->used);
  std::printf("  a card of 8 GiB with 6.5 the game's: budget %llu MiB (half of %llu left and our %llu)\n", test->budget_seen / MIB, left / MIB, test->used / MIB);
  game->Bar("the budget leaves the game's own use out", test->budget_seen <= ((left + test->used) / 2) + (64 * MIB));
}

// More than any card holds, so that memory is short by Remix's own measure (four fifths of the card are taken).
constexpr uint64_t NO_MEMORY_LEFT = 1ull << 40;

// Frames in which all of `textures` are drawn, each at the first mip `first_mip(frame, index)` asks for.
void Targets(Game* game, const std::vector<GameTexture>& textures, uint32_t frames, const std::function<uint8_t(uint32_t, uint32_t)>& first_mip,
             const std::function<void(uint32_t)>& each = nullptr) {
  auto* test = game->test;
  for (uint32_t frame = 0; frame < frames; ++frame) {
    const auto start = std::chrono::steady_clock::now();
    for (const GameTexture& texture : textures) game->writer.Use(texture.view.Get());
    game->on_fill = [&] {
      test->first_id = hit::FIRST_ID;
      test->count = static_cast<uint32_t>(textures.size());
      test->unit_level = -11.f;
      for (uint32_t index = 0; index < textures.size(); ++index) test->targets[0][index] = first_mip(frame, index);
    };
    game->Frame();
    game->Answered();
    if (each) each(frame);
    WaitUntil(start + std::chrono::milliseconds(14));
  }
  game->on_fill = nullptr;
}

// Room enough in the chunks, but in holes of one `filler` texture each, memory short, and a `wanted` one that needs a
// chunk of its own making: it is made beside the frame, so it must still be there when that texture comes for its place.
void Holes(Game* game, uint32_t count, const Plan& filler, const Plan& wanted, uint64_t budget) {
  auto* test = game->test;
  test->budget = 2048 * MIB;
  test->targets_given = 1;
  std::vector<GameTexture> textures;
  for (uint32_t number = 0; number < count; ++number) textures.push_back(game->Make(filler, number));
  textures.push_back(game->Make(wanted, count));
  const auto smallest = [](const Plan& plan) { return static_cast<uint8_t>(plan.mips - 7); };  // 64 x 64
  Targets(game, textures, 200, [&](uint32_t, uint32_t index) { return (index == count) ? smallest(wanted) : uint8_t{0}; });
  test->budget = budget;
  game->writer.test_game_bytes_ = NO_MEMORY_LEFT;
  Targets(game, textures, 150, [&](uint32_t, uint32_t index) { return (index == count) ? smallest(wanted) : (index % 2 == 0) ? uint8_t{0} : smallest(filler); });
  const uint32_t made = test->heaps_made;
  const uint32_t let_go = test->heaps_let_go;
  const uint32_t waited = test->no_room;
  std::printf("  before: used %llu MiB of %llu, held %llu; the large one from mip %u\n", test->used / MIB, test->budget_seen / MIB, test->held_bytes / MIB, test->held[count]);
  game->Bar("the large texture is at its smallest first", test->held[count] == smallest(wanted));
  uint32_t came_at = UINT32_MAX;
  Targets(game, textures, 200, [&](uint32_t, uint32_t index) { return (index == count || index % 2 == 0) ? uint8_t{0} : smallest(filler); }, [&](uint32_t frame) {
    if (came_at == UINT32_MAX && test->held[count] == 0) {
      came_at = frame + 1;
    }
  });
  std::printf("  asked for its mip 0: there after %d frames; used %llu MiB of %llu, held %llu; in 200 frames %u heaps made, %u let go of, %u lists in which a texture waited for one\n", static_cast<int>(came_at),
              test->used / MIB, test->budget_seen / MIB, test->held_bytes / MIB, test->heaps_made - made, test->heaps_let_go - let_go, test->no_room - waited);
  game->Bar("the large texture has its mip 0 within 60 frames", came_at <= 60);
  game->Bar("one heap made for it", test->heaps_made - made <= 1);
  game->Bar("at most one let go of", test->heaps_let_go - let_go <= 1);
  game->Bar("it waited in at most 10 lists", test->no_room - waited <= 10);
}

// An opacity source of 4096 x 4096 (21.4 MiB, from mip 1 on 5.4) while memory is short and every free place in the only large
// chunk is a hole of 1.4 MiB. `cut` false: it is asked for whole, and the budget has room from its mip 1 on. `cut` true: it is
// whole, and the budget falls below what is there.
void Tops(Game* game, bool cut) {
  auto* test = game->test;
  const uint32_t count = (cut ? 216 : 232);
  const Plan filler = {DXGI_FORMAT_BC3_UNORM, 1024, 1024, 11};
  const Plan top = {DXGI_FORMAT_BC3_UNORM, 4096, 4096, 13};
  test->budget = 2048 * MIB;
  test->targets_given = 1;
  std::vector<GameTexture> textures;
  for (uint32_t number = 0; number < count; ++number) textures.push_back(game->Make(filler, number));
  textures.push_back(game->Make(top, count));
  const auto smallest = [](const Plan& plan) { return static_cast<uint8_t>(plan.mips - 7); };  // 64 x 64
  const uint8_t top_first = (cut ? uint8_t{0} : smallest(top));
  Targets(game, textures, 250, [&](uint32_t, uint32_t index) { return (index == count) ? top_first : uint8_t{0}; });
  game->writer.Use(textures[count].view.Get(), hit::DEFINE_KEEP_TOP);
  game->writer.test_game_bytes_ = NO_MEMORY_LEFT;
  Targets(game, textures, 150, [&](uint32_t, uint32_t index) { return (index == count) ? top_first : (index % 2 == 0) ? uint8_t{0} : smallest(filler); });
  const uint32_t made = test->heaps_made;
  const uint32_t let_go = test->heaps_let_go;
  std::printf("  before: used %llu MiB of %llu, held %llu; the opacity source from mip %u\n", test->used / MIB, test->budget_seen / MIB, test->held_bytes / MIB, test->held[count]);
  game->Bar("the opacity source is where it starts", test->held[count] == top_first);
  test->budget = (cut ? test->used - (10 * MIB) : test->used + (16 * MIB));
  uint32_t came_at = UINT32_MAX;
  Targets(game, textures, 200, [&](uint32_t, uint32_t index) { return (index == count || index % 2 == 0) ? uint8_t{0} : smallest(filler); }, [&](uint32_t frame) {
    if (came_at == UINT32_MAX && test->held[count] == 1) {
      came_at = frame + 1;
    }
  });
  std::printf("  from its mip 1 on after %d frames, at the end from mip %u; used %llu MiB of %llu, held %llu; in 200 frames %u heaps made, %u let go of\n", static_cast<int>(came_at), test->held[count],
              test->used / MIB, test->budget_seen / MIB, test->held_bytes / MIB, test->heaps_made - made, test->heaps_let_go - let_go);
  game->Bar("from its mip 1 on within 60 frames", came_at <= 60);
  game->Bar("one heap made for it", test->heaps_made - made <= 1);
  game->Bar("not above the budget at the end", test->used <= test->budget_seen);
}

// Three textures of 31 go between mip 0 and mip 1 every eighth frame; the 31 fill three large chunks but for 25 MiB.
void Thrash(Game* game, bool memory_short) {
  constexpr uint32_t FIXED = 28;
  auto* test = game->test;
  test->budget = 400 * MIB;
  test->targets_given = 1;
  if (memory_short) {
    game->writer.test_game_bytes_ = NO_MEMORY_LEFT;
  }
  std::vector<GameTexture> textures;
  for (uint32_t number = 0; number < FIXED + 3; ++number) textures.push_back(game->Make({DXGI_FORMAT_BC3_UNORM, 2048, 2048, 12}, number));
  const auto first_mip = [](uint32_t frame, uint32_t index) { return static_cast<uint8_t>((index < FIXED || frame / 8 % 2 == 0) ? 0 : 1); };
  Targets(game, textures, 240, first_mip);
  const uint32_t made = test->heaps_made;
  const uint32_t let_go = test->heaps_let_go;
  const uint64_t used = test->used;
  Targets(game, textures, 480, first_mip);
  std::printf("  60 changes of size: used %llu MiB, then %llu of %llu, held %llu, %u ids; %u heaps made in them, %u let go of\n", used / MIB, test->used / MIB, test->budget_seen / MIB, test->held_bytes / MIB,
              test->resident, test->heaps_made - made, test->heaps_let_go - let_go);
  game->Bar("the route of the game's own bytes", game->writer.Route() == hit::ROUTE_BYTES);
  game->Bar("at most one heap made", test->heaps_made - made <= 1);
  game->Bar("at most one let go of", test->heaps_let_go - let_go <= 1);
  game->Bar("no more used than before them, and 22 MiB", test->used <= used + (22 * MIB));
}

// What stays of the chunks when nothing is in them any more [RX dxvk_memory.cpp:884-900]: one, and none while memory is short.
void Emptied(Game* game) {
  constexpr uint32_t COUNT = 180;
  auto* test = game->test;
  test->budget = 2048 * MIB;
  test->targets_given = 1;
  std::vector<GameTexture> textures;
  for (uint32_t number = 0; number < COUNT; ++number) textures.push_back(game->Make({DXGI_FORMAT_BC3_UNORM, 2048, 2048, 12}, number));
  Targets(game, textures, 250, [](uint32_t, uint32_t) { return uint8_t{0}; });
  std::printf("  whole: used %llu MiB, held %llu\n", test->used / MIB, test->held_bytes / MIB);
  game->Bar("all at mip 0", std::count(test->held.begin(), test->held.begin() + COUNT, 0) == COUNT);
  Targets(game, textures, 120, [](uint32_t, uint32_t) { return uint8_t{6}; });
  std::printf("  all at 32 x 32: used %llu MiB, held %llu\n", test->used / MIB, test->held_bytes / MIB);
  game->Bar("all at mip 6", std::count(test->held.begin(), test->held.begin() + COUNT, 6) == COUNT);
  game->Bar("one empty chunk of a kind at most", test->held_bytes - test->used <= (64 + 32) * MIB);
  game->writer.test_game_bytes_ = NO_MEMORY_LEFT;
  Targets(game, textures, 30, [](uint32_t, uint32_t) { return uint8_t{6}; });
  std::printf("  and memory short: used %llu MiB, held %llu\n", test->used / MIB, test->held_bytes / MIB);
  game->Bar("no empty chunk while memory is short", test->held_bytes - test->used <= 16 * MIB);
}

// ---------------------------------------------------------------- random_<seed>

// What the random test knows by itself, beside the class's own guard: a mark on every D3D12 texture, page and small heap notes
// the last list that uses it and is told when D3D12 really destroys it; every place in every chunk has one too.
struct Marks {
  std::atomic<uint64_t> completed = 0;
  std::atomic<uint64_t> early = 0;  // destroyed while a list that uses it was not done
  std::atomic<uint64_t> destroyed = 0;
  uint64_t count = 0;
  uint64_t places_early = 0;  // a place given to another texture, or its chunk let go of, before its last list was done
  uint64_t places_again = 0;  // given to another one at all
  uint64_t unknown = 0;       // used by a list, but no texture of the class's
  uint64_t heaps_seen = 0;
  uint64_t heaps_gone = 0;
  uint64_t bad_rows = 0;  // a trace's row that names something else than what the manager holds for that id
  uint64_t row_checks = 0;
};
struct Mark : IUnknown {
  Marks* marks = nullptr;
  uint64_t number = 0;
  std::atomic<uint64_t> last_use = 0;
  std::atomic<ULONG> references = 1;
  explicit Mark(Marks* owner) : marks(owner), number(++owner->count) {}
  virtual ~Mark() = default;
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void** object) override {
    *object = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return ++references; }
  ULONG STDMETHODCALLTYPE Release() override {
    const ULONG left = --references;
    if (left == 0) {
      ++marks->destroyed;
      if (last_use > marks->completed && ++marks->early <= 5) {
        std::printf("  destroyed early: its last list %llu, the GPU at %llu\n", last_use.load(), marks->completed.load());
      }
      delete this;
    }
    return left;
  }
};
constexpr GUID MARK_ID = {0x5b1c0d31, 0x2386, 0x4c1e, {0x9a, 0x11, 0x20, 0x26, 0x12, 0x22, 0x05, 0x30}};
ComPtr<Mark> MarkOf(ID3D12Object* object) {
  ComPtr<Mark> mark;
  UINT size = sizeof(Mark*);
  object->GetPrivateData(MARK_ID, &size, mark.GetAddressOf());  // null where it has none
  return mark;
}
// The mark's number.
uint64_t Use(Marks* marks, ID3D12Object* object, uint64_t list) {
  ComPtr<Mark> mark = MarkOf(object);
  if (!mark) {
    mark.Attach(new Mark(marks));
    Check(object->SetPrivateDataInterface(MARK_ID, mark.Get()), "mark");
  }
  mark->last_use = list;
  return mark->number;
}

// The add-on's page writer and the helper's manager as they ship, in one process, 2,500 random frames whose D3D12 lists are
// RECORDED ONLY (none runs; the fence's progress is given by hand), then 400 quiet ones. All of it comes from the seed, also
// how many lists a chunk and a hash take: the worker is waited for after every list and the clock is the lists', so the same
// seed is the same run, and its hash says so. seed % 2: the policy's sizes, or given ones; % 3 != 0: a card with small chunks;
// % 4 == 3: the first route is refused; from 100 on memory is always short. test_* fields of the class beside the bars.
// `full`: the first texture fills its page in every other frame, all others need that page too and come and go, one list in ten
// is lost, and nothing else happens.
void Random(Game* game, uint32_t seed, bool full) {
  using Manager = twattila::dlaa_helper::HitTextures;
  const uint32_t FRAMES = (full ? 1000 : 2500);
  constexpr uint32_t QUIET = 400;
  std::mt19937 random(seed);
  const auto chance = [&](double percent) { return (random() % 100000) < percent * 1000.; };
  ComPtr<IDXGIDevice> dxgi_device;
  ComPtr<IDXGIAdapter> dxgi_adapter;
  ComPtr<IDXGIAdapter3> adapter;
  ComPtr<ID3D12Device> device;
  Check(game->device.As(&dxgi_device), "DXGI device");
  Check(dxgi_device->GetAdapter(&dxgi_adapter), "DXGI adapter");
  Check(dxgi_adapter.As(&adapter), "DXGI adapter");
  Check(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device)), "device");
  const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = Manager::DESCRIPTORS, .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
  ComPtr<ID3D12DescriptorHeap> heap;
  Check(device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&heap)), "heap");
  ComPtr<ID3D12CommandAllocator> allocator;
  ComPtr<ID3D12GraphicsCommandList2> list;
  Check(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator)), "allocator");
  Check(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list)), "list");
  Check(list->Close(), "close");
  bridge_api::bridge.process = GetCurrentProcess();

  struct Places {
    std::vector<uint64_t> last;   // by unit: the last list
    std::vector<uint64_t> whose;  // the mark's number
  };
  Marks marks;
  log_shown = false;
  auto& writer = game->writer;
  if (seed % 4 == 3) {
    writer.test_refused_route_ = 0;
  }
  writer.test_late_ = [&] { return chance(50); };
  const bool by_policy = seed % 2 == 1;
  const uint32_t fault = game->test->fault;
  const uint64_t card = (seed % 3 == 0 ? 0 : (64ull << (seed % 5)) * MIB);  // chunks of 4 to 64 MiB, or this card's of 64
  auto manager = std::make_unique<Manager>();
  manager->fault_ = static_cast<Fault>(fault);
  std::vector<std::pair<uint64_t, std::pair<Manager::HeapOrder, ComPtr<ID3D12Heap>>>> later;  // chunks, and the list that finds them
  std::vector<GameTexture> textures;
  std::map<const Manager::Heap*, Places> places;
  std::map<uint32_t, uint32_t> rows;    // the table as the lists that ran leave it: id -> descriptor
  std::map<uint32_t, uint32_t> wanted;  // id -> first mip asked for
  uint64_t value = 0;
  uint64_t budget = 2ull << 30;
  uint64_t hash = 14695981039346656037ull;
  uint32_t number = 0;
  uint32_t lost = 0;
  uint32_t not_run = 0;
  uint32_t fresh_writers = 0;
  uint32_t fresh_managers = 0;
  uint32_t writes = 0;
  uint32_t maps = 0;
  uint32_t most_changes = 0;
  uint32_t most_first = 0;      // first textures whose bytes found no room
  uint32_t answered_waits = 0;  // lists with an answered probe still awaited
  uint32_t left_waiting = 0;    // lists in which one waits though its chunk came, its bytes are there and it was not written
  uint32_t guard = 0;           // the class's own count, of every manager
  uint32_t lone_defines = 0;    // of textures the helper does not know, in a list without any of their bytes
  uint32_t lone_lost = 0;       // of those: in a lost list
  uint32_t stuck = 0;           // drawn for 60 frames while nobody has or sends their bytes
  std::map<uint32_t, uint32_t> without;  // id -> such frames so far
  const auto note = [&](uint64_t what) { hash = (hash ^ what) * 1099511628211ull; };
  const auto lag = [&] { marks.completed = std::max<uint64_t>(marks.completed, value - std::min<uint64_t>(value, random() % 10)); };
  for (uint32_t frame = 0; frame < FRAMES + QUIET; ++frame) {
    const bool busy = frame < FRAMES;
    if (busy) {
      if (textures.size() < 40 && chance(25)) {
        constexpr std::array<DXGI_FORMAT, 3> FORMATS = {DXGI_FORMAT_BC1_UNORM, DXGI_FORMAT_BC3_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM};
        const uint32_t width = 32u << (random() % 6);
        const uint32_t height = 32u << (random() % 6);
        Plan plan = {FORMATS[random() % 3], width, height, WholeChain(width, height)};
        if (full) {
          plan.format = DXGI_FORMAT_B8G8R8A8_UNORM;
          if (textures.empty()) {
            plan = {DXGI_FORMAT_B8G8R8A8_UNORM, 2048, 2048, WholeChain(2048, 2048)};
          }
        }
        uint32_t like = number++ % 1000;
        if (!textures.empty() && !full && chance(30)) {  // the same bytes again
          const GameTexture& twin = textures[random() % textures.size()];
          if (twin.version == 1) {
            plan = twin.plan;
            like = twin.number;
          }
        }
        textures.push_back(game->Make(plan, like));
      }
      if (full ? textures.size() > 1 && chance(25) : !textures.empty() && chance(8)) {
        const size_t kept = (full ? 1 : 0);
        textures.erase(textures.begin() + static_cast<ptrdiff_t>(kept + (random() % (textures.size() - kept))));
      }
      if (full && frame % 2 == 0 && !textures.empty()) {
        game->WriteAnew(&textures.front());
        ++writes;
      }
      for (uint32_t times = (full ? 0 : random() % 4); times-- > 0 && !textures.empty();) {
        game->WriteAnew(&textures[random() % textures.size()]);
        ++writes;
      }
      if (!full && chance(0.6)) {
        writer.ReleaseAll();
        if (chance(70)) {
          textures.clear();
        }
        ++maps;
      }
      if (!full && chance(0.3)) {
        writer.Reset();
        ++fresh_writers;
      }
      if (!full && chance(0.3)) {
        marks.completed = value;  // the owner waits for the GPU first (Close)
        guard += manager->test_freed_in_flight_;
        later.clear();
        manager = std::make_unique<Manager>();
        manager->fault_ = static_cast<Fault>(fault);
        rows.clear();
        places.clear();
        ++fresh_managers;
      }
      if (!full && chance(1.5)) {
        budget = (random() % 3 == 0 ? 2048ull : 67ull + (random() % 12)) * MIB;  // 65: the buffers and the pages of its three kinds
      }
    } else {
      budget = 2ull << 30;
    }
    std::vector<uint32_t> ids;
    for (const GameTexture& texture : textures) ids.push_back(writer.Use(texture.view.Get(), chance(10) && busy ? hit::DEFINE_KEEP_TOP : 0));
    if (ids.size() > 1) {
      writer.Relate(ids[0], ids[1]);
    }
    writer.test_game_bytes_ = (seed >= 100 || frame / 64 % 2 != 0) ? NO_MEMORY_LEFT : 1;  // memory short: always, or every other 64 frames
    writer.Write(game->context.Get());
    game->context->Flush();
    bridge_api::bridge.value += 2;
    writer.Fill();
    uint32_t parts = 1 + (random() % 3);
    const bool lost_now = busy && chance(full ? 10 : 3);
    if (full && lost_now) {
      parts = 1;  // else a later part takes the list the first one left
    }
    const uint32_t not_run_part = (busy && !full && chance(0.7)) ? random() % parts : UINT32_MAX;
    if (writer.session_ != 0 && writer.block_ != nullptr) {
      const auto known = [&](uint32_t id) { return id < manager->textures_.size() && manager->textures_[id].mips != 0; };
      const auto& input = writer.block_->to_helper;
      const auto runs = std::span(input.runs).first(input.run_count);
      for (const auto& define : std::span(input.defines).first(input.define_count)) {
        if (define.id < hit::FIRST_ID || known(define.id) || std::ranges::find(runs, define.id, &hit::Run::id) != runs.end()) continue;
        ++lone_defines;
        lone_lost += (lost_now && parts == 1) ? 1u : 0u;
      }
      for (uint32_t id = hit::FIRST_ID; id < writer.textures_.size(); ++id) {
        const auto& texture = writer.textures_[id];
        const bool there = known(id) && (manager->textures_[id].now.resource || manager->textures_[id].load.resource || manager->textures_[id].awaited);
        if (texture.state != hit::PageWriter::State::LIVE || !texture.held || texture.sending || there) {
          without.erase(id);
        } else if (++without[id] == 60 && ++stuck <= 5) {
          std::printf("  frame %u: id %u is drawn, nobody has or sends its bytes for 60 frames\n", frame, id);
        }
      }
    }
    lost += lost_now ? 1u : 0u;
    Check(allocator->Reset(), "allocator");
    Check(list->Reset(allocator.Get(), nullptr), "list");
    for (uint32_t part = 0; part < parts; ++part) {
      ++value;
      if (lost_now && part == 0) {  // the trace found nothing to do: no Record in it, and it reads no table
        lag();
        continue;
      }
      manager->test_card_ = card;
      while (!manager->Open(device.Get(), adapter.Get(), GetCurrentProcessId(), heap.Get(), 0, [] { return true; }) && writer.block_ != nullptr) manager->TestWorkerIdle();
      manager->test_card_ = 0;
      auto* block = manager->block_;
      if (block == nullptr) continue;
      manager->test_seconds_ = static_cast<double>(value) / 120.;
      manager->test_budget_ = budget;
      manager->test_targets_ = !by_policy;
      if (by_policy) {
        for (auto& readback : manager->readbacks_) {
          if (readback.value == 0 || readback.value > marks.completed) continue;
          auto* data = const_cast<uint32_t*>(readback.data);
          std::fill_n(data, size_t{readback.count} * HIT_TEXTURE_FEEDBACK_LEVELS, 0u);
          for (const uint32_t id : ids) {
            if (id < readback.count && id != 0 && (id + frame / 200) % 3 != 0) {
              data[(size_t{id} * HIT_TEXTURE_FEEDBACK_LEVELS) + 4 + (id % 5)] = 1 + (random() % 100);
            }
          }
        }
      } else {
        // Another size for some of them; those let go of go down to their smallest.
        manager->test_first_mip_.assign(manager->textures_.size() + hit::MAX_DEFINES, 0);
        for (uint32_t id = hit::FIRST_ID; id < manager->textures_.size(); ++id) {
          const auto& texture = manager->textures_[id];
          uint32_t& first = wanted.emplace(id, texture.minimum_first).first->second;
          if (busy && chance(4)) {
            first = random() % 12;
          }
          first = std::min(first, texture.minimum_first);
          manager->test_first_mip_[id] = static_cast<uint8_t>((texture.released || manager->Used() > budget) ? texture.minimum_first : first);
        }
      }
      if (fault != 0) {  // the class's guard off, so that a planted fault really frees: only the marks can tell (no list runs)
        manager->test_rows_.clear();
        manager->test_named_.clear();
      }
      // What has memory of its own and leaves the class's hands in this Record goes on the worker: looked at here.
      for (const auto& stored : manager->retired_) {
        if (stored.heap != nullptr || !stored.resource) continue;
        const ComPtr<Mark> mark = MarkOf(stored.resource.Get());
        marks.places_early += (mark && stored.value <= marks.completed && mark->last_use > marks.completed) ? 1u : 0u;
      }
      const uint32_t taken = manager->taken_;
      const uint32_t session = manager->session_;
      const bool reset_before = manager->rows_reset_;
      manager->Record(list.Get(), value, marks.completed, block->to_helper.value);
      manager->TestWorkerIdle();
      {
        const std::scoped_lock lock(manager->worker_mutex_);
        for (auto& made : manager->made_) later.emplace_back(value + 1 + (random() % 4), std::move(made));
        manager->made_.clear();
        std::erase_if(later, [&](auto& entry) {
          if (entry.first > value + 1) return false;
          manager->made_.push_back(std::move(entry.second));
          return true;
        });
      }
      const bool took = manager->taken_ != taken;
      // The chunks let go of in it.
      std::erase_if(places, [&](const auto& entry) {
        const bool there = std::ranges::any_of(manager->pools_, [&](const auto& pool) { return std::ranges::any_of(pool.heaps, [&](const auto& one) { return one.get() == entry.first; }); });
        if (there) return false;
        ++marks.heaps_gone;
        marks.places_early += (std::ranges::max(entry.second.last) > marks.completed) ? 1u : 0u;
        return true;
      });
      for (const auto& pool : manager->pools_) {
        for (const auto& one : pool.heaps) {
          if (places.contains(one.get())) continue;
          places[one.get()] = {std::vector<uint64_t>(one->units), std::vector<uint64_t>(one->units)};
          ++marks.heaps_seen;
        }
        left_waiting += (took && pool.waiting && !pool.asked && !manager->textures_[pool.waiting->id].awaited && !std::ranges::binary_search(manager->touched_, pool.waiting->id)) ? 1u : 0u;
      }
      std::map<ID3D12Resource*, const Manager::Stored*> placed;
      for (const auto& texture : manager->textures_) {
        for (const auto* stored : {&texture.now, &texture.load}) {
          if (stored->resource) {
            placed[stored->resource.Get()] = stored;
          }
        }
      }
      for (const auto& stored : manager->retired_) {
        if (stored.heap != nullptr) {
          placed[stored.resource.Get()] = &stored;
        }
      }
      const auto use = [&](ID3D12Resource* resource) {
        const uint64_t mark = Use(&marks, resource, value);
        const auto found = placed.find(resource);
        if (found == placed.end()) {
          ++marks.unknown;
          return;
        }
        auto& [last, whose] = places.at(found->second->heap);
        for (uint32_t unit = found->second->unit; unit < found->second->unit + found->second->units; ++unit) {
          if (whose[unit] != mark) {
            marks.places_again += (whose[unit] != 0 && unit == found->second->unit) ? 1u : 0u;
            if (whose[unit] != 0 && last[unit] > marks.completed && ++marks.places_early <= 5) {
              std::printf("  a place given early: its last list %llu, the GPU at %llu\n", last[unit], marks.completed.load());
            }
            whose[unit] = mark;
          }
          last[unit] = value;
        }
      };
      // No list runs, so the probes' bytes can not be compared: what ReadProbes answers counts as passed, when it answers it.
      manager->probe_passed_ = manager->probe_done_;
      block->to_addon.probe_passed = block->to_addon.probe_done;
      bool answered_waits_now = false;
      for (uint32_t id = 1; id < hit::FIRST_ID && id < manager->textures_.size(); ++id) {
        answered_waits_now = answered_waits_now || (manager->textures_[id].awaited && (manager->probe_done_ & (1u << (id - 1))) != 0);
      }
      answered_waits += answered_waits_now ? 1u : 0u;
      for (const uint64_t what : {uint64_t{manager->taken_}, uint64_t{manager->session_}, manager->Used(), manager->HeldBytes(), uint64_t{manager->test_no_room_}, uint64_t{manager->retired_.size()},
                                  uint64_t{manager->resident_count_}, uint64_t{block->to_addon.want_count}, marks.completed.load()}) {
        note(what);
      }
      if (part == not_run_part) {  // Close failed: the value is signalled all the same, the owner says Restart
        manager->Restart();
        ++not_run;
        lag();
        continue;
      }
      if ((reset_before || manager->session_ != session) && !manager->rows_reset_) {  // this list cleared the table
        rows.clear();
      }
      if (took) {
        for (const auto& [id, row] : manager->rows_) {
          note((uint64_t{id} << 32u) | row.descriptor);
          if (row.mips == 0) {
            rows.erase(id);
          } else {
            rows[id] = row.descriptor;
          }
        }
        for (const auto& copy : manager->copies_) {
          use(copy.to);
          Use(&marks, manager->pages_[copy.kind].Get(), value);
        }
        for (const auto& move : manager->moves_) {
          use(move.from);
          use(move.to);
        }
      }
      for (const auto& [id, descriptor] : rows) {
        ++marks.row_checks;
        if (id >= manager->textures_.size() || !manager->textures_[id].now.resource || manager->textures_[id].now.descriptor != descriptor) {
          if (++marks.bad_rows <= 5) {
            std::printf("  frame %u, list %llu: row %u names descriptor %u, not what is held\n", frame, value, id, descriptor);
          }
          continue;
        }
        use(manager->textures_[id].now.resource.Get());
      }
      manager->TestTraced(value);
      most_changes = std::max(most_changes, static_cast<uint32_t>(std::ranges::count_if(manager->textures_, [&](const auto& texture) { return (texture.now.resource || texture.load.resource) && manager->Changing(texture); })));
      most_first = std::max(most_first, static_cast<uint32_t>(std::ranges::count_if(manager->textures_, [&](const auto& texture) { return !texture.now.resource && !texture.load.resource && texture.awaited; })));
      lag();
    }
    Check(list->Close(), "close");
  }

  marks.completed = value;
  uint32_t on_their_way = 0;
  uint32_t awaited = 0;
  uint32_t absent = 0;
  uint32_t old_bytes = 0;
  uint32_t other_size = 0;
  for (const auto& texture : manager->textures_) {
    on_their_way += texture.load.resource ? 1u : 0u;
    awaited += texture.awaited ? 1u : 0u;
  }
  for (const GameTexture& texture : textures) {
    const uint32_t id = writer.Use(texture.view.Get());
    if (!manager->TestResident(id)) {
      ++absent;
      continue;
    }
    const auto& held = manager->textures_[id];
    old_bytes += (held.version != writer.textures_[id].version) ? 1u : 0u;
    other_size += ((!by_policy && held.now.first != wanted[id]) || writer.textures_[id].first != held.now.first) ? 1u : 0u;
  }
  const auto waits = std::ranges::count_if(manager->pools_, [](const auto& pool) { return pool.waiting.has_value(); });
  const auto asked = std::ranges::count_if(manager->pools_, [](const auto& pool) { return pool.asked; });
  guard += manager->test_freed_in_flight_;
  std::printf("  seed %u (%s): %llu lists, %u writes, %u lost, %u not run, %u maps, %u fresh writers, %u fresh managers, %llu merged; at most %u changes at once\n", seed, by_policy ? "the policy" : "sizes given",
              value, writes, lost, not_run, maps, fresh_writers, fresh_managers, writer.TestMerged(), most_changes);
  std::printf("  %llu destroyed, %llu of them early, %llu rows read, %llu wrong; the class's own guard: %u\n", marks.destroyed.load(), marks.early.load(), marks.row_checks, marks.bad_rows, guard);
  std::printf("  chunks of %.1f and %.1f MiB: %llu made, %llu let go of; %llu places given again, %llu of all early; %llu unknown\n", static_cast<double>(manager->pools_[0].chunk_bytes) / static_cast<double>(MIB),
              static_cast<double>(manager->pools_[1].chunk_bytes) / static_cast<double>(MIB), marks.heaps_seen, marks.heaps_gone, marks.places_again, marks.places_early, marks.unknown);
  std::printf("  at the end: %zu drawn, %u absent, %u old bytes, %u another size, %u loads on their way, %u awaited, %lld wait for a chunk, %lld chunks asked for; used %llu, alive %llu\n", textures.size(), absent, old_bytes,
              other_size, on_their_way, awaited, static_cast<long long>(waits), static_cast<long long>(asked), manager->Used(), manager->TestCountAlive());
  std::printf("  at most %u first textures without room at once; %u times one waited for a chunk (the last manager's); the run's hash %016llx\n", most_first, manager->test_no_room_, hash);
  std::printf("  %u defines of new textures without their bytes, %u of them in a lost list; %u textures without bytes for 60 frames\n", lone_defines, lone_lost, stuck);
  game->Bar("none is drawn while nobody has or sends its bytes", stuck == 0);
  game->Bar("new textures' defines lost without their bytes", !full || lone_lost != 0);
  game->Bar("nothing destroyed early", marks.early == 0 && guard == 0);
  game->Bar("no place given early", marks.places_early == 0 && marks.places_again != 0 && marks.unknown == 0);
  game->Bar("held = D3D12's heaps", manager->HeldBytes() == manager->TestCountHeld());
  game->Bar("every row names what is held", marks.bad_rows == 0);
  game->Bar("all there, newest, at its size", absent == 0 && old_bytes == 0 && other_size == 0);
  game->Bar("nothing on its way", on_their_way == 0 && awaited == 0 && asked == 0);
  game->Bar("no answered probe is awaited", answered_waits == 0);
  game->Bar("counted = alive", manager->Used() == manager->TestCountAlive());
  game->Bar("at most 16 changes at once", most_changes <= 16);
  game->Bar("no texture still waits for a chunk", waits == 0);
  game->Bar("none waits though its chunk came", left_waiting == 0);
  game->Bar("one empty chunk of a kind at most, each first copy after its barrier", manager->test_idle_heaps_ <= 1 && manager->test_unaliased_ == 0);
  bridge_api::bridge.process = nullptr;
  const bool good = (game->failed == 0) == (fault == 0);
  std::printf("%s_%u: %s\n", full ? "full" : "random", seed, good ? "PASS" : "FAIL");
  std::fflush(stdout);
  std::_Exit(good ? 0 : 1);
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
    // All but `life` and its faults, which run alone on the card, and those that make it read what is being written.
    for (const char* cell : {"restart", "present", "opened", "flat_a", "flat_b", "flat_none", "lost", "cross", "cut_write", "cuts", "bytes_a", "bytes_b", "bytes_worker", "bytes_new_set", "parts_lost", "policy", "relate_lost", "related", "channels", "channels_a", "alpha", "alpha_b", "keys", "keep", "route_off", "masks", "masks_memory", "masks_short", "masks_beside", "kinds", "release", "short", "off", "many", "holes_small", "holes", "tops", "tops_cut", "thrash", "thrash_short", "emptied",
                             "memory", "random_1", "random_2", "random_100", "random_101", "full_2", "full_12", "restart:value", "flat_a:freed", "memory:record", "memory:larger", "memory:game", "cuts:cuts", "emptied:kept", "restart:alias", "bytes_worker:order", "bytes_new_set:set", "release:budget_kept", "release:old_answer"}) {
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
    // Its lists would write into memory other textures had, with nothing between: on the card only in `restart`, which runs none.
    if (fault == "alias" && cell != "restart") End("this fault only with lists that are never run");
    game->test->fault = known->second;
    game->writer.test_no_wait_ = known->second == FAULT_NO_WAIT;
    game->writer.test_any_order_ = known->second == FAULT_ANY_ORDER;
    game->writer.test_unwaited_set_ = known->second == FAULT_UNWAITED_SET;
    game->writer.test_budget_kept_ = known->second == FAULT_BUDGET_KEPT;
    game->writer.test_old_answer_ = known->second == FAULT_OLD_ANSWER;
  }
  if (cell == "short") {
    game->test->fault = static_cast<uint32_t>(Fault::NO_MEMORY_AT_FIRST);
  } else if (cell == "off") {
    game->test->fault = static_cast<uint32_t>(Fault::PAGES_NOT_OPENED);
  }
  game->test->measured = (cell == "cuts" || cell == "memory") ? 1u : 0u;
  // Their holes and fillers are laid out for one large chunk.
  game->test->large_chunk = (cell.starts_with("holes") || cell.starts_with("tops")) ? 320 * MIB : 0;
  if (cell.starts_with("random_") || cell.starts_with("full_")) {
    Random(game.get(), static_cast<uint32_t>(std::strtoul(std::string(cell.substr(cell.find('_') + 1)).c_str(), nullptr, 10)), cell.starts_with("full_"));
  }
  if (cell != "restart" && cell != "present" && cell != "opened") {
    game->Start();
  }
  if (cell == "restart") {
    Restarts(game.get());
  } else if (cell == "present") {
    Present(game.get());
  } else if (cell == "opened") {
    Opened(game.get());
  } else if (cell == "relate_lost") {
    RelateLost(game.get());
  } else if (cell == "related") {
    Related(game.get());
  } else if (cell.starts_with("flat") || cell == "lost" || cell == "cross") {
    Flat(game.get(), cell);
  } else if (cell.starts_with("bytes")) {
    Bytes(game.get(), cell);
  } else if (cell == "cut_write") {
    CutWrite(game.get());
  } else if (cell == "cuts") {
    Cuts(game.get());
  } else if (cell == "parts_lost") {
    PartsLost(game.get());
  } else if (cell == "policy") {
    Policy(game.get());
  } else if (cell == "channels") {
    Channels(game.get(), true);
  } else if (cell == "channels_a") {
    Channels(game.get(), false);
  } else if (cell == "alpha" || cell == "alpha_b") {
    Alpha(game.get(), cell == "alpha_b");
  } else if (cell == "keys") {
    Keys(game.get());
  } else if (cell == "keep") {
    Keep(game.get());
  } else if (cell == "route_off") {
    RouteOff(game.get());
  } else if (cell == "masks") {
    Masks(game.get());
  } else if (cell == "masks_memory" || cell == "masks_short") {
    MasksMemory(game.get(), cell == "masks_short");
  } else if (cell == "masks_beside") {
    MasksBeside(game.get());
  } else if (cell == "kinds") {
    Kinds(game.get());
  } else if (cell == "release") {
    Release(game.get());
  } else if (cell == "short") {
    Short(game.get());
  } else if (cell == "off") {
    Off(game.get());
  } else if (cell == "many") {
    Many(game.get());
  } else if (cell == "life") {
    Life(game.get());
  } else if (cell == "holes_small") {
    Holes(game.get(), 232, {DXGI_FORMAT_BC3_UNORM, 1024, 1024, 11}, {DXGI_FORMAT_BC3_UNORM, 2048, 2048, 12}, 252 * MIB);  // 49 of them the buffers and the two block pages
  } else if (cell == "holes") {
    Holes(game.get(), 118, {DXGI_FORMAT_BC3_UNORM, 2048, 2048, 12}, {DXGI_FORMAT_BC3_UNORM, 4096, 4096, 13}, 404 * MIB);
  } else if (cell.starts_with("tops")) {
    Tops(game.get(), cell == "tops_cut");
  } else if (cell.starts_with("thrash")) {
    Thrash(game.get(), cell == "thrash_short");
  } else if (cell == "emptied") {
    Emptied(game.get());
  } else if (cell == "memory") {
    Memory(game.get());
  } else {
    End("no such cell");
  }
  const auto* test = game->test;
  std::printf("  processor, ms: Write %.3f a frame (most %.2f), Record %.3f a list (most %.2f); %.1f s\n", game->write_ms / std::max(game->writes, 1u), game->write_ms_most,
              test->record_ms / std::max(test->records, 1u), test->record_ms_most, static_cast<double>(GetTickCount64() - started) / 1000.);
  std::printf("  the worker: %u heaps made, most %.1f ms, %u let go of, most %.1f ms; %u times a texture waited for one; Open at most %.2f ms\n", test->heaps_made, test->heap_ms_most,
              test->heaps_let_go, test->heap_let_go_ms_most, test->no_room, test->open_ms_most);
  if (test->measured != 0) {
    std::printf("  on the frame's path: %u made, median %.4f ms, most %.2f; %u let go of, median %.4f ms, most %.2f; both in one Record at most %.2f ms\n", test->made, test->make_ms, test->make_ms_most,
                test->let_go, test->let_go_ms, test->let_go_ms_most, test->change_ms_most);
    if (GetEnvironmentVariableW(L"RENODX_TW_TEST_VALIDATE", nullptr, 0) == 0) {
      game->Bar("a texture made and let go of: under 0.05 ms each", test->made != 0 && test->let_go != 0 && test->make_ms < .05f && test->let_go_ms < .05f);
      game->Bar("at most 2.4 ms of that in one Record", test->change_ms_most <= 2.4f);
      game->Bar("no Record over 8 ms", test->record_ms_most <= 8.);
    }
  }
  game->Bar("no errors or warnings of D3D12's", test->messages == 0);
  game->Bar("never more than one empty chunk of a kind", test->idle_heaps <= 1);
  game->Bar("no texture's first copy without an aliasing barrier", test->unaliased == 0);
  const bool good = (game->failed == 0) == fault.empty();
  std::printf("%s: %s\n", arguments[1], (good ? (fault.empty() ? "PASS" : "PASS (the planted fault is caught)") : (fault.empty() ? "FAIL" : "FAIL (the planted fault went by)")));
  game->writer.Reset();
  bridge_api::Shutdown();
  std::fflush(stdout);
  std::_Exit(good ? 0 : 1);
}
