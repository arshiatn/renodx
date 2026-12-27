// The textures that several of NRD's denoisers hold together (dlaa_helper/nrd_d3d12.hpp NrdSharedTextures): NVIDIA's own denoisers through Nrd12
// under D3D12's debug layer, in three worlds that get the same inputs in the same lists: `private` (no NrdSharedTextures, each denoiser's textures
// its own), `shared`, and `filled`, shared with random bits written into every working texture before each Run and other inputs past the rect.
// Three things that NVIDIA's passes read and no pass of the frame writes are made alike in every world, so that nothing else can differ: SIGMA's
// history in the tiles that are all sky now (Nrd12::whole_history; run.ps1 lays an empty rt_recorder_build.h beside the header), and the tiles past a
// rect smaller than its textures (the same bits: SIGMA_TemporalStabilization.cs.hlsl:76 reads one past the edge) and the normal there
// (REBLUR_TemporalAccumulation.cs.hlsl:440 snaps the clamped place to texels as large as the rect's, not the texture's).
// A wall of plates 10 m away with holes to the sky, others 6 m away, water and ropes in front; the camera goes sideways, so that whole tiles of
// 16 x 16 pixels become sky and come back; one scene has a cut. The light is noise by pixel and frame. Every list is asked of the debug layer before it goes to the card:
// with an error said, the test ends there ("FAIL debug").
// Rows (bars set before the first run):
// - shared <scene>, filled <scene>: every output of every frame, each byte of the texture, is the private world's.
// - finite <scene>: what each REBLUR leaves in the working textures of the shared world in the last frame is finite, and not below 0 in one
//   channel: a weight of 0 takes it out.
// - before still: the private world's outputs are those of the header before the cures (before.exe write=<file>), each byte: a still picture's.
//   before pan: REBLUR's are, SIGMA's are told: its last pass read left-over penumbrae (no bar).
//   before.exe: the same header without the clear (run.ps1).
// - bytes <denoisers>: at 3840 x 2160 the memory that sharing saves is the textures that NRD's own descriptions say, to one tile texture, and a
//   denoiser that stays alone holds its textures alone; none stays when the last one goes.
// tests.exe <empty.cso> [write=<file> | before=<file>] [fault=ambient_shares | fault=occlusion_beside | fault=late_beside | fault=history_left]
// fault=ambient_shares: the caller's wiring (rt_d3d12.hpp NrdTexture::own): an input that differs is asked for as shared. It must fail.
// fault=occlusion_beside, late_beside: the caller's order: the specular occlusion's inputs are written before the reflections run, the water's
// penumbra and translucency before the sun runs. They must fail.
// fault=history_left: SIGMA's history stays as NVIDIA's copy leaves it. `filled` must fail: else the test would not see what stands there.
// On the graphics card only, never WARP.
#include <windows.h>

#include <crtdbg.h>
#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <dxgi1_6.h>
#include <io.h>
#include <wrl/client.h>
#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#define private public  // the working textures, to fill them
#include "nrd_d3d12.hpp"
#undef private
#include "tw_device.hpp"

using Microsoft::WRL::ComPtr;
using namespace twattila::dlaa_helper;
using DirectX::PackedVector::XMConvertFloatToHalf;

namespace {

constexpr uint32_t WIDTH = 640;
constexpr uint32_t HEIGHT = 360;
constexpr float SKY = 1.0e7f;
constexpr uint32_t FRAMES = 18;

enum Kind : uint32_t { SUN, AMBIENT, BOUNCE, BOUNCE_SH, PAIR, REFLECT, OCCLUSION, WATER, ROPES, KINDS };
enum Layer : uint32_t { GROUND, REFLECTED, LEFT_OUT, WATER_LAYER, ROPES_LAYER, LAYERS };  // REFLECTED: the reflections'; LEFT_OUT: the pixels they leave

struct Signal {
  nrd::ResourceType type;
  DXGI_FORMAT format;
};
struct Sort {
  const char* name;
  nrd::Denoiser denoiser;
  uint32_t divide;
  Layer layer;
  std::vector<Signal> in, out;
};
const std::array<Sort, KINDS> SORTS = {{
    {"sun", nrd::Denoiser::SIGMA_SHADOW_TRANSLUCENCY, 1, GROUND, {{nrd::ResourceType::IN_PENUMBRA, DXGI_FORMAT_R16_FLOAT}, {nrd::ResourceType::IN_TRANSLUCENCY, DXGI_FORMAT_R8G8B8A8_UNORM}},
     {{nrd::ResourceType::OUT_SHADOW_TRANSLUCENCY, DXGI_FORMAT_R8G8B8A8_UNORM}}},
    {"ambient", nrd::Denoiser::REBLUR_DIFFUSE_OCCLUSION, 1, GROUND, {{nrd::ResourceType::IN_DIFF_HITDIST, DXGI_FORMAT_R16_FLOAT}}, {{nrd::ResourceType::OUT_DIFF_HITDIST, DXGI_FORMAT_R16_FLOAT}}},
    {"bounce", nrd::Denoiser::REBLUR_DIFFUSE, 1, GROUND, {{nrd::ResourceType::IN_DIFF_RADIANCE_HITDIST, DXGI_FORMAT_R16G16B16A16_FLOAT}},
     {{nrd::ResourceType::OUT_DIFF_RADIANCE_HITDIST, DXGI_FORMAT_R16G16B16A16_FLOAT}}},
    {"bounce SH", nrd::Denoiser::REBLUR_DIFFUSE_SH, 2, GROUND, {{nrd::ResourceType::IN_DIFF_SH0, DXGI_FORMAT_R16G16B16A16_FLOAT}, {nrd::ResourceType::IN_DIFF_SH1, DXGI_FORMAT_R16G16B16A16_FLOAT}},
     {{nrd::ResourceType::OUT_DIFF_SH0, DXGI_FORMAT_R16G16B16A16_FLOAT}, {nrd::ResourceType::OUT_DIFF_SH1, DXGI_FORMAT_R16G16B16A16_FLOAT}}},
    {"pair", nrd::Denoiser::REBLUR_DIFFUSE_SPECULAR, 1, GROUND,
     {{nrd::ResourceType::IN_DIFF_RADIANCE_HITDIST, DXGI_FORMAT_R16G16B16A16_FLOAT}, {nrd::ResourceType::IN_SPEC_RADIANCE_HITDIST, DXGI_FORMAT_R16G16B16A16_FLOAT}},
     {{nrd::ResourceType::OUT_DIFF_RADIANCE_HITDIST, DXGI_FORMAT_R16G16B16A16_FLOAT}, {nrd::ResourceType::OUT_SPEC_RADIANCE_HITDIST, DXGI_FORMAT_R16G16B16A16_FLOAT}}},
    {"reflections", nrd::Denoiser::REBLUR_SPECULAR, 1, REFLECTED, {{nrd::ResourceType::IN_SPEC_RADIANCE_HITDIST, DXGI_FORMAT_R16G16B16A16_FLOAT}},
     {{nrd::ResourceType::OUT_SPEC_RADIANCE_HITDIST, DXGI_FORMAT_R16G16B16A16_FLOAT}}},
    {"occlusion", nrd::Denoiser::REBLUR_SPECULAR_OCCLUSION, 1, LEFT_OUT, {{nrd::ResourceType::IN_SPEC_HITDIST, DXGI_FORMAT_R16_FLOAT}}, {{nrd::ResourceType::OUT_SPEC_HITDIST, DXGI_FORMAT_R16_FLOAT}}},
    {"water", nrd::Denoiser::SIGMA_SHADOW_TRANSLUCENCY, 1, WATER_LAYER, {{nrd::ResourceType::IN_PENUMBRA, DXGI_FORMAT_R16_FLOAT}, {nrd::ResourceType::IN_TRANSLUCENCY, DXGI_FORMAT_R8G8B8A8_UNORM}},
     {{nrd::ResourceType::OUT_SHADOW_TRANSLUCENCY, DXGI_FORMAT_R8G8B8A8_UNORM}}},
    {"ropes", nrd::Denoiser::SIGMA_SHADOW_TRANSLUCENCY, 1, ROPES_LAYER, {{nrd::ResourceType::IN_PENUMBRA, DXGI_FORMAT_R16_FLOAT}, {nrd::ResourceType::IN_TRANSLUCENCY, DXGI_FORMAT_R8G8B8A8_UNORM}},
     {{nrd::ResourceType::OUT_SHADOW_TRANSLUCENCY, DXGI_FORMAT_R8G8B8A8_UNORM}}},
}};
// Whose inputs are written before any of them runs (rt_d3d12.hpp: one front, or two before both), in the order of a frame.
const std::vector<std::vector<Kind>> GROUPS = {{SUN, AMBIENT}, {BOUNCE}, {BOUNCE_SH}, {PAIR}, {REFLECT}, {OCCLUSION}, {WATER}, {ROPES}};

struct Event {
  uint32_t frame;
  Kind kind;
  bool comes;
};
struct Scene {
  const char* name;
  std::vector<Kind> kinds;  // there from the first frame on, made in this order
  std::array<uint32_t, 2> rect = {WIDTH, HEIGHT};
  float pan = 0.15f;                         // metres a frame
  std::vector<Event> events;                 // before the frame's inputs
  std::array<uint32_t, 2> faster_ao = {};    // the frames from .. to in which the ambient's normal is another one
  std::array<uint32_t, 2> no_history = {};   // .. SIGMA keeps no history, and the sun's serves the water and the ropes too
  uint32_t cut = UINT32_MAX;                 // the frame in which every history starts again
};
const std::vector<Scene> SCENES = {
    {.name = "hybrid", .kinds = {SUN, AMBIENT, BOUNCE, REFLECT, OCCLUSION, WATER, ROPES}, .cut = 9},
    {.name = "half", .kinds = {BOUNCE_SH, SUN, AMBIENT, REFLECT, WATER}, .faster_ao = {5, 11}},
    {.name = "unified", .kinds = {SUN, PAIR, WATER, ROPES}},
    {.name = "rect", .kinds = {SUN, AMBIENT, PAIR, WATER}, .rect = {512, 288}},
    {.name = "built_in", .kinds = {SUN, AMBIENT, WATER, ROPES}, .no_history = {3, 9}},
    {.name = "coming",
     .kinds = {BOUNCE_SH, SUN},
     .events = {{2, WATER, true}, {4, AMBIENT, true}, {5, SUN, false}, {7, SUN, true}, {8, BOUNCE_SH, false}, {8, PAIR, true}, {10, WATER, false}, {11, ROPES, true}, {12, WATER, true}, {13, PAIR, false}, {13, BOUNCE, true}},
     .faster_ao = {6, 9}},
};

uint32_t Mixed(uint32_t a, uint32_t b, uint32_t c) {
  uint32_t hash = (a * 0x9E3779B1u) ^ (b * 0x85EBCA77u) ^ (c * 0xC2B2AE3Du);
  hash = (hash ^ (hash >> 15)) * 0x2C1B3C6Du;
  hash = (hash ^ (hash >> 12)) * 0x297A2D39u;
  return hash ^ (hash >> 15);
}
uint32_t TexelBytes(DXGI_FORMAT format) {
  switch (format) {
    case DXGI_FORMAT_R8_UNORM:
    case DXGI_FORMAT_R8_UINT:
      return 1;
    case DXGI_FORMAT_R8G8_UNORM:
    case DXGI_FORMAT_R16_FLOAT:
      return 2;
    case DXGI_FORMAT_R16G16B16A16_FLOAT:
      return 8;
    default:
      return 4;
  }
}
bool HalfFormat(DXGI_FORMAT format) { return format == DXGI_FORMAT_R16_FLOAT || format == DXGI_FORMAT_R16G16B16A16_FLOAT; }

struct World {
  const char* name;
  bool shares;
  bool filled;
  NrdSharedTextures pool;
  std::array<std::unique_ptr<Nrd12>, KINDS> denoisers;
};

}  // namespace

int main(int argc, char** argv) {
  // A failed assert ends the program with 3 and a line among the others, no window.
  _dup2(_fileno(stdout), _fileno(stderr));
  _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
  _set_error_mode(_OUT_TO_STDERR);
#define CHECK(x)                                       \
  do {                                                 \
    if (!(x)) {                                        \
      std::printf("FAIL line %d: %s\n", __LINE__, #x); \
      return 1;                                        \
    }                                                  \
  } while (false)
  CHECK(argc >= 2);
  const auto word = [&](std::string_view key) {
    for (int index = 2; index < argc; ++index) {
      if (std::string_view(argv[index]).starts_with(key)) return std::string(argv[index] + key.size());
    }
    return std::string();
  };
  const std::string write_file = word("write=");
  const std::string before_file = word("before=");
  const std::string fault = word("fault=");

  std::ifstream file(argv[1], std::ios::binary);
  const std::vector<char> finish_code{std::istreambuf_iterator<char>(file), {}};
  CHECK(!finish_code.empty());
  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  CHECK(adapter != nullptr);
  ComPtr<ID3D12Debug> debug;
  CHECK(SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(&debug))));
  debug->EnableDebugLayer();
  ComPtr<ID3D12Device> device;
  CHECK(SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device))));
  ComPtr<ID3D12InfoQueue> said;
  CHECK(SUCCEEDED(device.As(&said)));
  said->SetMessageCountLimit(~0ull);
  ComPtr<ID3D12CommandQueue> queue;
  const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
  CHECK(SUCCEEDED(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue))));
  ComPtr<ID3D12CommandAllocator> allocator;
  CHECK(SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))));
  ComPtr<ID3D12GraphicsCommandList> list;
  CHECK(SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list))));
  ComPtr<ID3D12Fence> fence;
  CHECK(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))));

  int failures = 0;
  uint64_t fence_value = 0;
  std::vector<ComPtr<ID3D12Resource>> staging;
  const auto errors = [&]() {
    uint32_t count = 0;
    for (UINT64 index = 0; index < said->GetNumStoredMessages(); ++index) {
      SIZE_T bytes = 0;
      said->GetMessage(index, nullptr, &bytes);
      std::vector<uint8_t> storage(bytes);
      auto* const message = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
      if (FAILED(said->GetMessage(index, message, &bytes)) || message->Severity > D3D12_MESSAGE_SEVERITY_ERROR) continue;
      if (++count <= 5) std::printf("debug layer: %s\n", message->pDescription);
    }
    said->ClearStoredMessages();
    return count;
  };
  // The list to the card, only when the debug layer has nothing against it.
  const auto execute = [&]() {
    const HRESULT closed = list->Close();
    if (const uint32_t count = errors(); count != 0 || FAILED(closed)) {
      std::printf("FAIL debug: %u errors in a list, not sent to the card\n", count);
      return false;
    }
    ID3D12CommandList* lists[] = {list.Get()};
    queue->ExecuteCommandLists(1, lists);
    queue->Signal(fence.Get(), ++fence_value);
    fence->SetEventOnCompletion(fence_value, nullptr);
    allocator->Reset();
    list->Reset(allocator.Get(), nullptr);
    staging.clear();
    if (const uint32_t count = errors(); count != 0) {
      std::printf("FAIL debug: %u errors as a list ran\n", count);
      return false;
    }
    return device->GetDeviceRemovedReason() == S_OK;
  };
  const auto buffer_of = [&](D3D12_HEAP_TYPE type, uint64_t bytes) {
    const D3D12_HEAP_PROPERTIES heap = {.Type = type};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = bytes, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1,
                                      .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
    ComPtr<ID3D12Resource> made;
    device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, (type == D3D12_HEAP_TYPE_UPLOAD) ? D3D12_RESOURCE_STATE_GENERIC_READ : D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
                                    IID_PPV_ARGS(&made));
    return made;
  };
  const auto barrier = [&](Nrd12Texture* texture, D3D12_RESOURCE_STATES after) {
    if (texture->state == after) return;
    const D3D12_RESOURCE_BARRIER transition = Nrd12::Transitioned(texture, after);
    list->ResourceBarrier(1, &transition);
  };
  // A buffer's bytes at `offset` into the texture, or its texels into the buffer; the texture's state as it was after it.
  const auto copy = [&](Nrd12Texture* texture, ID3D12Resource* buffer, uint64_t offset, bool in) {
    const D3D12_RESOURCE_DESC desc = texture->resource->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = {};
    device->GetCopyableFootprints(&desc, 0, 1, offset, &footprint, nullptr, nullptr, nullptr);
    const D3D12_TEXTURE_COPY_LOCATION texture_place = {.pResource = texture->resource.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = 0};
    const D3D12_TEXTURE_COPY_LOCATION buffer_place = {.pResource = buffer, .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
    const D3D12_RESOURCE_STATES before = texture->state;
    barrier(texture, in ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyTextureRegion(in ? &texture_place : &buffer_place, 0, 0, 0, in ? &buffer_place : &texture_place, nullptr);
    barrier(texture, before);
  };
  struct Read {
    ComPtr<ID3D12Resource> buffer;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = {};
    uint32_t row = 0;
  };
  const auto read = [&](Nrd12Texture* texture) {
    Read made;
    const D3D12_RESOURCE_DESC desc = texture->resource->GetDesc();
    uint64_t total = 0;
    device->GetCopyableFootprints(&desc, 0, 1, 0, &made.footprint, nullptr, nullptr, &total);
    made.row = static_cast<uint32_t>(desc.Width) * TexelBytes(texture->format);
    made.buffer = buffer_of(D3D12_HEAP_TYPE_READBACK, total);
    copy(texture, made.buffer.Get(), 0, false);
    return made;
  };
  const auto bytes_of = [&](const Read& from) {
    std::vector<uint8_t> bytes(size_t{from.row} * from.footprint.Footprint.Height);
    uint8_t* mapped = nullptr;
    if (SUCCEEDED(from.buffer->Map(0, nullptr, reinterpret_cast<void**>(&mapped)))) {
      for (uint32_t y = 0; y < from.footprint.Footprint.Height; ++y) std::memcpy(bytes.data() + (size_t{y} * from.row), mapped + (size_t{y} * from.footprint.Footprint.RowPitch), from.row);
      from.buffer->Unmap(0, nullptr);
    }
    return bytes;
  };

  // What fills a working texture: any bits; finite halves, with a sign where there are four channels (REBLUR's colours).
  constexpr uint32_t STEPS = 64;  // of D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT bytes: another start each time
  constexpr uint64_t NOISE_BYTES = (uint64_t{WIDTH} * 8 * HEIGHT) + (uint64_t{256} * HEIGHT) + (uint64_t{STEPS} * D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT);
  std::array<ComPtr<ID3D12Resource>, 3> noise;
  {
    std::mt19937 draw(119);
    for (size_t sort = 0; sort < noise.size(); ++sort) {
      noise[sort] = buffer_of(D3D12_HEAP_TYPE_UPLOAD, NOISE_BYTES);
      uint16_t* mapped = nullptr;
      CHECK(noise[sort] && SUCCEEDED(noise[sort]->Map(0, nullptr, reinterpret_cast<void**>(&mapped))));
      for (uint64_t index = 0; index < NOISE_BYTES / 2; ++index) {
        const uint32_t bits = draw();
        const uint32_t finite = (bits & 0x03FFu) | (((bits >> 10) % 31u) << 10);
        mapped[index] = static_cast<uint16_t>((sort == 0) ? bits : ((sort == 1) ? finite : (finite | ((bits >> 16) & 0x8000u))));
      }
      noise[sort]->Unmap(0, nullptr);
    }
  }
  uint32_t fills = 0;

  const float y_scale = 1.f / std::tan(30.f * 3.14159265f / 180.f);
  const float x_scale = y_scale * 9.f / 16.f;
  // The view depth of a layer at a pixel of the rect (SKY: none), and which plate it is.
  const auto depth_at = [&](Layer layer, float ndc_x, float ndc_y, float camera_x) {
    const auto plate = [&](float depth, float size, uint32_t salt) {
      const float across = camera_x + (ndc_x / x_scale * depth);
      const float along = ndc_y / y_scale * depth;
      return Mixed(static_cast<uint32_t>(static_cast<int32_t>(std::floor(across / size))), static_cast<uint32_t>(static_cast<int32_t>(std::floor(along / size))), salt);
    };
    if (layer == WATER_LAYER) return (plate(5.f, 1.7f, 5) % 5 < 3) ? std::pair{5.f, 1u} : std::pair{SKY, 0u};
    if (layer == ROPES_LAYER) {
      const float across = (camera_x + (ndc_x / x_scale * 4.f)) * 2.f;
      return (across - std::floor(across) < 0.06f && ndc_y < 0.7f) ? std::pair{4.f, 2u} : std::pair{SKY, 0u};
    }
    std::pair<float, uint32_t> found = {SKY, 0u};
    if (const uint32_t near_plate = plate(6.f, 0.9f, 7); near_plate % 7 == 0) {
      found = {6.f, near_plate};
    } else if (const uint32_t far_plate = plate(10.f, 1.2f, 11); far_plate % 5 < 3) {
      found = {10.f, far_plate};
    }
    if ((layer == REFLECTED && found.second % 2 == 0) || (layer == LEFT_OUT && found.second % 2 == 1)) return std::pair{SKY, 0u};
    return found;
  };

  // Outputs of the private world, for before.exe's file.
  std::vector<std::vector<uint8_t>> kept;
  std::vector<std::vector<uint8_t>> older;
  if (!before_file.empty()) {
    std::ifstream from(before_file, std::ios::binary);
    for (uint64_t bytes = 0; from.read(reinterpret_cast<char*>(&bytes), sizeof(bytes));) {
      older.emplace_back(bytes);
      CHECK(static_cast<bool>(from.read(reinterpret_cast<char*>(older.back().data()), static_cast<std::streamsize>(bytes))));
    }
    CHECK(!older.empty());
  }

  const auto make = [&](World* world, Kind kind, bool faster_ao, uint32_t width, uint32_t height) {
    const Sort& sort = SORTS[kind];
    std::string error;
    auto made = std::make_unique<Nrd12>();
    if (!made->Create(device.Get(), sort.denoiser, 3, width / sort.divide, height / sort.divide, finish_code.data(), finish_code.size(), &error, nullptr, world->shares ? &world->pool : nullptr)) {
      std::printf("FAIL setup: %s: %s\n", sort.name, error.c_str());
      return false;
    }
    made->fixed_frame_ms = Nrd12::STEADY_FRAME_MS;
    made->whole_history = fault != "history_left";
    const bool own_normal = kind == AMBIENT && faster_ao && fault != "ambient_shares";
    bool added = made->Add(nrd::ResourceType::IN_MV, DXGI_FORMAT_R16G16_FLOAT, 1u << 16) != nullptr && made->Add(nrd::ResourceType::IN_VIEWZ, DXGI_FORMAT_R32_FLOAT, 1, true) != nullptr
                 && made->Add(nrd::ResourceType::IN_NORMAL_ROUGHNESS, DXGI_FORMAT_R10G10B10A2_UNORM, 1, !own_normal) != nullptr;
    for (const std::vector<Signal>* signals : {&sort.in, &sort.out}) {
      for (const Signal& signal : *signals) {
        added = added && made->Add(signal.type, signal.format, 1, signal.type == nrd::ResourceType::IN_PENUMBRA || signal.type == nrd::ResourceType::IN_TRANSLUCENCY) != nullptr;
      }
    }
    world->denoisers[kind] = std::move(made);
    return added;
  };

  std::vector<std::vector<Kind>> groups = GROUPS;
  if (fault == "occlusion_beside") {
    std::ranges::find(groups, std::vector{REFLECT})->push_back(OCCLUSION);
    std::erase(groups, std::vector{OCCLUSION});
  }
  size_t compared = 0;  // of `older`
  const auto play = [&](const Scene& scene) {
    std::array<World, 3> worlds = {{{.name = "private", .shares = false, .filled = false}, {.name = "shared", .shares = true, .filled = false}, {.name = "filled", .shares = true, .filled = true}}};
    const size_t world_count = (write_file.empty() ? worlds.size() : 1);
    const auto live = std::span(worlds).first(world_count);
    for (World& world : live) {
      for (const Kind kind : scene.kinds) CHECK(make(&world, kind, scene.faster_ao[0] == 0 && scene.faster_ao[1] != 0, WIDTH, HEIGHT));
    }
    std::array<uint64_t, 3> others = {};  // bytes that differ from the private world's
    std::array<std::string, 3> first_other;
    uint64_t outputs = 0;
    size_t reblur_other = 0;
    size_t sigma_other = 0;
    size_t sigma_texels = 0;
    int sigma_most = 0;
    for (uint32_t frame = 0; frame < FRAMES; ++frame) {
      const bool faster_ao = frame >= scene.faster_ao[0] && frame < scene.faster_ao[1];
      const bool history = frame < scene.no_history[0] || frame >= scene.no_history[1];
      for (World& world : live) {
        for (const Event& event : scene.events) {
          if (event.frame != frame) continue;
          if (event.comes) {
            CHECK(make(&world, event.kind, faster_ao, WIDTH, HEIGHT));
          } else {
            world.denoisers[event.kind].reset();
          }
        }
        // As EnsureNrd: the ambient's normal becomes its own, or the others'.
        if (Nrd12* const ambient = world.denoisers[AMBIENT].get(); ambient != nullptr && ambient->Shares(nrd::ResourceType::IN_NORMAL_ROUGHNESS) == (faster_ao && fault != "ambient_shares")) {
          CHECK(ambient->Add(nrd::ResourceType::IN_NORMAL_ROUGHNESS, DXGI_FORMAT_R10G10B10A2_UNORM, 1, !faster_ao) != nullptr);
        }
      }
      const float camera_x = scene.pan * static_cast<float>(frame);
      const std::array<float, 16> camera = {x_scale, 0.f, 0.f, -x_scale * camera_x, 0.f, y_scale, 0.f, 0.f, 0.f, 0.f, 1.0001f, -0.5f, 0.f, 0.f, 1.f, 0.f};
      std::vector<std::pair<std::array<Read, 3>, Kind>> reads;
      std::vector<std::vector<float>> depths;  // of `reads`
      std::vector<std::pair<Read, DXGI_FORMAT>> working;
      for (const std::vector<Kind>& group : groups) {
        std::array<std::vector<float>, KINDS> group_depths;
        const auto user = [&](Kind kind) { return (!history && (kind == WATER || kind == ROPES)) ? SUN : kind; };
        std::vector<Kind> fronts = group;
        if (fault == "late_beside" && group[0] == SUN) {
          fronts.push_back(WATER);
        }
        for (const Kind kind : fronts) {
          if (!live[0].denoisers[kind]) continue;
          const Sort& sort = SORTS[kind];
          const uint32_t width = WIDTH / sort.divide;
          const uint32_t height = HEIGHT / sort.divide;
          const std::array<uint32_t, 2> rect = {scene.rect[0] / sort.divide, scene.rect[1] / sort.divide};
          std::vector<float> view_z(size_t{width} * height, 3.f);  // past the rect: another surface, which nothing may read
          std::vector<uint32_t> normals(view_z.size(), 100u | (900u << 10));
          std::vector<std::vector<uint8_t>> signals;
          for (const Signal& signal : sort.in) signals.emplace_back(view_z.size() * TexelBytes(signal.format));
          for (uint32_t y = 0; y < rect[1]; ++y) {
            for (uint32_t x = 0; x < rect[0]; ++x) {
              const size_t index = (size_t{y} * width) + x;
              const float ndc_x = ((static_cast<float>(x) + 0.5f) / static_cast<float>(rect[0]) * 2.f) - 1.f;
              const float ndc_y = 1.f - ((static_cast<float>(y) + 0.5f) / static_cast<float>(rect[1]) * 2.f);
              const auto [depth, plate] = depth_at(sort.layer, ndc_x, ndc_y, camera_x);
              const uint32_t random = Mixed(static_cast<uint32_t>(index), frame, kind);
              view_z[index] = depth;
              // The packed normal [NV: NRD.hlsli, R10G10B10A2]: toward the camera, a little off it by plate; roughness 0.5. The depth's (Faster AO) is another.
              const uint32_t off = (kind == AMBIENT && faster_ao) ? 160u : plate % 97;
              normals[index] = (depth == SKY) ? (512u | (1023u << 10) | (1023u << 20)) : ((512u + off) | ((560u - off) << 10) | (256u << 20));
              const float share = static_cast<float>(random >> 8) * (2.f / 16777216.f);
              const bool shadowed = std::sin((camera_x + (ndc_x / x_scale * depth)) * 2.1f) + (share * 0.6f) > 0.8f;
              for (size_t part = 0; part < sort.in.size(); ++part) {
                uint8_t* const texel = signals[part].data() + (index * TexelBytes(sort.in[part].format));
                if (sort.in[part].type == nrd::ResourceType::IN_PENUMBRA) {
                  const uint16_t penumbra = XMConvertFloatToHalf((depth == SKY || !shadowed) ? 65504.f : 0.03f + (0.1f * share));
                  std::memcpy(texel, &penumbra, 2);
                } else if (sort.in[part].type == nrd::ResourceType::IN_TRANSLUCENCY) {
                  const uint32_t through = (depth == SKY || !shadowed) ? 0xFFFFFFFFu : ((random & 1u) != 0 ? 0u : 0x30507000u);
                  std::memcpy(texel, &through, 4);
                } else if (sort.in[part].format == DXGI_FORMAT_R16_FLOAT) {
                  const uint16_t distance = XMConvertFloatToHalf((depth == SKY) ? 0.f : share);
                  std::memcpy(texel, &distance, 2);
                } else {
                  const float light = (depth == SKY) ? 0.f : share;
                  const std::array<uint16_t, 4> packed = {XMConvertFloatToHalf(light), XMConvertFloatToHalf(light * 0.2f), XMConvertFloatToHalf(light * -0.1f),
                                                          XMConvertFloatToHalf((depth == SKY) ? 0.f : 0.5f)};
                  std::memcpy(texel, packed.data(), 8);
                }
              }
            }
          }
          const auto upload = [&](nrd::ResourceType type, const void* texels, uint32_t texel_bytes) {
            const D3D12_RESOURCE_DESC desc = live[0].denoisers[user(kind)]->Own(type)->resource->GetDesc();
            D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = {};
            uint64_t total = 0;
            device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);
            for (World& world : live) {
              const ComPtr<ID3D12Resource> stage = buffer_of(D3D12_HEAP_TYPE_UPLOAD, total);
              uint8_t* mapped = nullptr;
              if (!stage || FAILED(stage->Map(0, nullptr, reinterpret_cast<void**>(&mapped)))) return false;
              for (uint32_t y = 0; y < height; ++y) {
                uint8_t* const row = mapped + (size_t{y} * footprint.Footprint.RowPitch);
                std::memcpy(row, static_cast<const uint8_t*>(texels) + (size_t{y} * width * texel_bytes), size_t{width} * texel_bytes);
                const uint32_t inside = (y < rect[1] ? rect[0] : 0u);
                if (world.filled && type != nrd::ResourceType::IN_NORMAL_ROUGHNESS) {
                  std::memset(row + (size_t{inside} * texel_bytes), 0x41, size_t{width - inside} * texel_bytes);  // 12.1 as a float, 2.6 as a half
                }
              }
              stage->Unmap(0, nullptr);
              copy(world.denoisers[user(kind)]->Own(type), stage.Get(), 0, true);
              staging.push_back(stage);
            }
            return true;
          };
          for (World& world : live) world.denoisers[user(kind)]->ToWritten(list.Get());
          for (size_t part = 0; part < sort.in.size(); ++part) CHECK(upload(sort.in[part].type, signals[part].data(), TexelBytes(sort.in[part].format)));
          if (std::ranges::find(group, kind) == group.end()) continue;  // late_beside's: its signal alone
          CHECK(upload(nrd::ResourceType::IN_VIEWZ, view_z.data(), 4) && upload(nrd::ResourceType::IN_NORMAL_ROUGHNESS, normals.data(), 4));
          group_depths[kind] = std::move(view_z);
        }
        for (const Kind kind : group) {
          if (!live[0].denoisers[kind]) continue;
          const Sort& sort = SORTS[kind];
          std::vector<std::array<Read, 3>> outs(sort.out.size());
          for (size_t place = 0; place < world_count; ++place) {
            World& world = live[place];
            Nrd12* const denoiser = world.denoisers[user(kind)].get();
            for (const std::shared_ptr<Nrd12Texture>& texture : denoiser->transient_) {
              const bool alike = scene.rect[0] < WIDTH && texture->size[0] < WIDTH / sort.divide;  // tiles, some past the rect
              if (texture->use != Nrd12Texture::Use::WORKING || (!world.filled && !alike)) continue;
              const size_t sort_of_noise = (texture->format == DXGI_FORMAT_R16_FLOAT) ? 1 : ((texture->format == DXGI_FORMAT_R16G16B16A16_FLOAT) ? 2 : 0);
              copy(texture.get(), noise[sort_of_noise].Get(), uint64_t{(alike ? frame : fills++) % STEPS} * D3D12_TEXTURE_DATA_PLACEMENT_ALIGNMENT, true);
            }
            const float fps = twattila::NrdFps(Nrd12::STEADY_FRAME_MS);
            const bool sigma = sort.denoiser == nrd::Denoiser::SIGMA_SHADOW_TRANSLUCENCY;
            const nrd::SigmaSettings sigma_settings = twattila::NrdShadowSettings(fps, {0.5f, 0.7f, -0.5f}, history);
            const bool restart = frame == scene.cut;
            const uint32_t since_reset = denoiser->FramesSinceReset(frame, restart);
            const nrd::ReblurSettings reblur_settings =
                (sort.out[0].format == DXGI_FORMAT_R16_FLOAT) ? twattila::NrdOcclusionSettings(fps, since_reset, 1.f, false)
                                                              : ((kind == PAIR) ? twattila::NrdResampledSettings(fps, 1.f) : twattila::NrdRadianceSettings(fps, since_reset, 1.f, false, 0.5f, 1.f));
            denoiser->keeps_history = !sigma || history;
            const UINT slot = (user(kind) == kind) ? 0u : ((kind == WATER) ? 1u : 2u);
            CHECK(denoiser->Run(list.Get(), slot, camera, {}, {}, frame, restart, scene.rect[0] / sort.divide, scene.rect[1] / sort.divide, 1.f,
                                sigma ? static_cast<const void*>(&sigma_settings) : static_cast<const void*>(&reblur_settings), nullptr));
            for (size_t part = 0; part < sort.out.size(); ++part) outs[part][place] = read(denoiser->Own(sort.out[part].type));
            if (place == 1 && !sigma && frame + 1 == FRAMES) {
              for (const std::shared_ptr<Nrd12Texture>& texture : denoiser->transient_) {
                if (texture->use == Nrd12Texture::Use::WORKING && HalfFormat(texture->format)) working.emplace_back(read(texture.get()), texture->format);
              }
            }
          }
          for (std::array<Read, 3>& out : outs) {
            reads.emplace_back(std::move(out), kind);
            depths.push_back(group_depths[kind]);
          }
        }
      }
      if (!execute()) return 1;
      for (size_t at = 0; at < reads.size(); ++at) {
        const auto& [out, kind] = reads[at];
        const std::vector<uint8_t> right = bytes_of(out[0]);
        ++outputs;
        for (size_t place = 1; place < world_count; ++place) {
          const std::vector<uint8_t> found = bytes_of(out[place]);
          uint64_t other = 0;
          for (size_t index = 0; index < right.size(); ++index) other += (found[index] != right[index]) ? 1 : 0;
          if (other != 0 && others[place] == 0) first_other[place] = std::string(SORTS[kind].name) + " in frame " + std::to_string(frame) + ", " + std::to_string(other) + " bytes";
          others[place] += other;
        }
        if (!write_file.empty()) {
          kept.push_back(right);
        } else if (!older.empty()) {
          CHECK(compared < older.size() && older[compared].size() == right.size());
          const std::vector<uint8_t>& was = older[compared++];
          if (SORTS[kind].denoiser != nrd::Denoiser::SIGMA_SHADOW_TRANSLUCENCY) {
            reblur_other += (was != right) ? 1 : 0;
          } else {
            for (size_t index = 0; index < depths[at].size(); ++index) {
              if (depths[at][index] == SKY) continue;
              ++sigma_texels;
              int most = 0;
              for (size_t channel = 0; channel < 4; ++channel) most = std::max(most, std::abs(int{was[(index * 4) + channel]} - int{right[(index * 4) + channel]}));
              sigma_other += (most != 0) ? 1 : 0;
              sigma_most = std::max(sigma_most, most);
            }
          }
        }
      }
      if (!working.empty()) {
        uint64_t wrong = 0;
        for (const auto& [texture, format] : working) {
          const std::vector<uint8_t> bytes = bytes_of(texture);
          for (size_t index = 0; index < bytes.size(); index += 2) {
            uint16_t half = 0;
            std::memcpy(&half, bytes.data() + index, 2);
            wrong += ((half & 0x7C00u) == 0x7C00u || (format == DXGI_FORMAT_R16_FLOAT && (half & 0x8000u) != 0 && (half & 0x7FFFu) != 0)) ? 1 : 0;
          }
        }
        std::printf("%s finite %s: %llu values of %zu working textures not finite or below 0\n", wrong == 0 ? "ok  " : "FAIL", scene.name, static_cast<unsigned long long>(wrong), working.size());
        failures += (wrong == 0) ? 0 : 1;
      }
    }
    for (size_t place = 1; place < world_count; ++place) {
      const bool right = others[place] == 0;
      std::printf("%s %s %s: %llu bytes of %llu outputs are not the private world's%s%s\n", right ? "ok  " : "FAIL", live[place].name, scene.name, static_cast<unsigned long long>(others[place]),
                  static_cast<unsigned long long>(outputs), right ? "" : "; first ", first_other[place].c_str());
      failures += right ? 0 : 1;
    }
    if (!older.empty()) {
      const bool right = reblur_other == 0 && (scene.pan != 0.f || sigma_other == 0);
      std::printf("%s before %s: %zu of REBLUR's outputs other than before the cures; SIGMA's %zu of %zu texels (%.4f %%), by at most %d / 255%s\n", right ? "ok  " : "FAIL", scene.name, reblur_other,
                  sigma_other, sigma_texels, 100.0 * static_cast<double>(sigma_other) / static_cast<double>(std::max<size_t>(sigma_texels, 1)), sigma_most, scene.pan != 0.f ? " (told)" : "");
      failures += right ? 0 : 1;
    }
    for (World& world : live) {
      for (std::unique_ptr<Nrd12>& denoiser : world.denoisers) denoiser.reset();
      CHECK(std::ranges::all_of(world.pool.textures_, [](const std::weak_ptr<Nrd12Texture>& texture) { return texture.expired(); }));  // none stays
    }
    return errors() == 0 ? 0 : 1;
  };

  // The header of before runs these two alone, first here too.
  const std::vector<Scene> BEFORE = {{.name = "still", .kinds = {SUN, AMBIENT, BOUNCE, REFLECT, WATER, ROPES}, .pan = 0.f}, {.name = "pan", .kinds = {SUN, AMBIENT, BOUNCE, REFLECT, WATER, ROPES}}};
  if (!write_file.empty() || !before_file.empty()) {
    for (const Scene& scene : BEFORE) {
      if (play(scene) != 0) return 1;
    }
    if (!write_file.empty()) {
      std::ofstream to(write_file, std::ios::binary);
      for (const std::vector<uint8_t>& output : kept) {
        const uint64_t bytes = output.size();
        to.write(reinterpret_cast<const char*>(&bytes), sizeof(bytes));
        to.write(reinterpret_cast<const char*>(output.data()), static_cast<std::streamsize>(bytes));
      }
      CHECK(static_cast<bool>(to));
      std::printf("written: %zu outputs\n", kept.size());
      return 0;
    }
    CHECK(compared == older.size());
    older.clear();
  }
  for (const Scene& scene : SCENES) {
    if (play(scene) != 0) return 1;
  }

  // The memory at 3840 x 2160: the textures that sharing saves, counted from NRD's own descriptions, each as large as this device makes it (more than
  // its texels: whole blocks, 2160 lines take 2176 or more).
  constexpr std::array<DXGI_FORMAT, 4> TEXELS = {DXGI_FORMAT_R8_UNORM, DXGI_FORMAT_R16_FLOAT, DXGI_FORMAT_R32_UINT, DXGI_FORMAT_R16G16B16A16_FLOAT};
  struct Weight {
    const char* name;
    std::vector<Kind> kinds;
    bool faster_ao;
    std::array<uint32_t, 4> saved;  // textures of 1, 2, 4 and 8 bytes a texel (TEXELS)
    std::array<uint32_t, 3> tiles;  // of 1, 2 and 4, a texel for 16 x 16 pixels
  };
  const std::vector<Weight> WEIGHTS = {
      {"sun, ambient", {SUN, AMBIENT}, false, {0, 1, 2, 0}, {0, 0, 0}},
      {"sun, ambient (Faster AO)", {SUN, AMBIENT}, true, {0, 1, 1, 0}, {0, 0, 0}},
      {"sun, ambient, bounce, reflections", {SUN, AMBIENT, BOUNCE, REFLECT}, false, {2, 4, 7, 1}, {2, 0, 0}},
      {"sun, ambient, bounce, reflections, water, ropes", {SUN, AMBIENT, BOUNCE, REFLECT, WATER, ROPES}, false, {2, 10, 21, 1}, {2, 2, 2}},
      {"the same and the specular occlusion", {SUN, AMBIENT, BOUNCE, REFLECT, OCCLUSION, WATER, ROPES}, false, {4, 11, 23, 1}, {3, 2, 2}},
      {"sun, pair", {SUN, PAIR}, false, {0, 2, 3, 0}, {0, 0, 0}},
      {"sun, pair, water, ropes", {SUN, PAIR, WATER, ROPES}, false, {0, 8, 17, 0}, {0, 2, 2}},
  };
  for (const Weight& weight : WEIGHTS) {
    std::array<uint64_t, 2> total = {};
    uint64_t sun_alone = 0;
    bool alone_again = false;
    for (size_t place = 0; place < 2; ++place) {
      World world = {.name = "", .shares = place == 1, .filled = false};
      for (const Kind kind : weight.kinds) {
        CHECK(make(&world, kind, weight.faster_ao, 3840, 2160));
        total[place] += world.denoisers[kind]->Bytes();  // as EnsureNrd says it
      }
      for (size_t kind = 1; kind < KINDS; ++kind) world.denoisers[kind].reset();
      if (place == 0) {
        sun_alone = world.denoisers[SUN]->Bytes();
      } else {
        alone_again = world.denoisers[SUN]->Bytes() == sun_alone && world.denoisers[SUN]->Bytes(true) == 0;
      }
    }
    const double saved = static_cast<double>(total[0] - total[1]) / 1048576.0;
    uint64_t asked = 0;
    for (size_t place = 0; place < weight.saved.size() + weight.tiles.size(); ++place) {
      const bool tiles = place >= weight.saved.size();
      const size_t texel = (tiles ? place - weight.saved.size() : place);
      const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = (tiles ? 240u : 3840u), .Height = (tiles ? 135u : 2160u), .DepthOrArraySize = 1, .MipLevels = 1,
                                        .Format = TEXELS[texel], .SampleDesc = {.Count = 1}, .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
      asked += (tiles ? weight.tiles[texel] : weight.saved[texel]) * device->GetResourceAllocationInfo(0, 1, &desc).SizeInBytes;
    }
    const double expected = static_cast<double>(asked) / 1048576.0;
    const bool right = std::abs(saved - expected) <= 0.05 && alone_again;
    std::printf("%s bytes %s: %.1f MB, shared %.1f MB, saved %.2f of %.2f MB; the sun's alone again %s\n", right ? "ok  " : "FAIL", weight.name, static_cast<double>(total[0]) / 1048576.0,
                static_cast<double>(total[1]) / 1048576.0, saved, expected, alone_again ? "its own" : "NOT its own");
    failures += right ? 0 : 1;
  }
  if (errors() != 0) ++failures;
  std::printf(failures == 0 ? "PASS\n" : "FAILED (%d)\n", failures);
  return (failures == 0) ? 0 : 1;
}
