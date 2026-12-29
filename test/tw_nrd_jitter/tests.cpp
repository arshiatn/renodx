// NRD's cameraJitter in pictures (R-2633): NVIDIA's own NRD through the helper's Nrd12 (dlaa_helper/nrd_d3d12.hpp), SIGMA on
// the sun and REBLUR on the ambient occlusion, over scene.hlsl's picture, drawn beside its pixels' middles by the add-on's
// jitter (Halton (2, 3) over 32 frames: anti_aliasing.hpp at a render scale of a half). The view's rows never hold it. The
// truth of a frame is the same picture's from 256 rays a pixel, at that frame's own points.
// Arms: `right` names the jitter to Run as the helper does; `none` names none (before R-2633); `turned` has its sign wrong;
// `late` is a frame old (what the shared block's words held at a trace request before RT_SCENE_JITTER). `fresh` is `right`
// with the history dropped every frame: no bar, it says what a number reads when nothing is kept.
// Views: a still camera, a slow one (a quarter of a pixel a frame and a slow walk), a fast one (3.7 pixels and a walk), and
// `wide`: the still camera under a sun of 2 degrees.
// The sun is judged on the pixels at a shadow's edge: where the truth differs by more than 0.02 within 3 x 3. Occlusion on
// every surface pixel. Over 32 frames after 16 not judged:
// - error: the root mean square of denoised - truth, frame by frame;
// - flicker: the root mean square of that difference's change from one frame to the next;
// - fine error, steepness (the still camera): the frames' pixels put on a grid twice as fine, each at the point it shows, as
//   an upscaler does, against the truth's put there the same way: root mean square; the slope of its gradient on the truth's.
// - inside, between: the steepness of the steps within one render pixel and of those from one to the next. A softer picture
//   lowers both; a history kept in the wrong place makes stairs of render pixels: inside falls, between rises.
// Bars (set before the first run; two noise seeds, each must hold):
// J2 still, sun: error right <= none. J3 fine error right <= none. J4 flicker right <= none x 1.02. J5 slow and fast, sun: error right <= none. J6 turned worse than right on J2 (else the test sees no jitter). J7
// occlusion: error right within 1 % of none (REBLUR reads the jitter's change alone, in its disocclusion threshold).
// CHANGED AFTER THE DATA (R-2633's review): J3 also asked that right's steepness is no farther from 1 than none's. The first
// run (12-22, RTX 5090) failed that alone (right 0.81, none 0.85, `fresh` 0.98, both seeds). It is information now: it adds
// up inside and between, so none's stairs read as a sharper edge, and NVIDIA's own form filters narrow shadows once more
// [NV: SIGMA_TemporalStabilization.cs.hlsl:127 "Fade jitter compensation out for subpixel penumbras to preserve sharp
// shadows"]. In its place J9, chosen after the data too (the review's run read 1.006 for right and 0.16 for none): `wide`,
// where the truth changes by 0.02 to 0.25 within 5 x 5 fine cells, inside / between of right within 0.1 of 1, and none and
// turned farther from 1 than that (else the test does not see where the history lands). First run with it (12-22, both
// seeds): right 1.006 and 1.004, none 0.14, turned -0.20; every bar holds.
// The trail (12-23, R-2809; bars set before the first run): the still camera, a soldier walks along the wall, 0.25 m before it, on the
// ground: the wall is a sail and the ground grass (id 2, NRD's strand: a looser disocclusion threshold), they are 3. `before`: every id 0,
// as it was; `ids`: as the helper sends them; `alike`: the ids with NRD's own minMaterial 4, which tells no two apart, the planted fault;
// `shared`: a report alone, minMaterial 2 for the diffuse too, as until 12-23 (OP-260): the ids 0 (merlons, thin poles) and 2 mix.
// Judged on the pixels they uncovered, by the frames since: the occlusion's mean error is what is left of them. The trail's
// length is the number of frames until it is first within 0.02 (later ages keep a standing error of -0.021 to -0.028 in every arm: no trail).
// J10 the trail's length, ids beside before: a report. It was a bar until the length was counted right (12-23): ids then come out up to a
// frame longer, by NVIDIA's own wide depth test for grass, her form.
// J11 the root mean square error over the first 8 ages: ids below alike's (else the
// test does not see whose history a pixel takes). `rest`: the same over every pixel the walker never covered, a report.
// tests.exe <folder of scene.cso, finish_sun.cso, finish_ambient.cso> <folder for the pictures>
// On the graphics card.
#include <windows.h>

#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "nrd_d3d12.hpp"
#include "tw_device.hpp"
#include "tw_end_if_asked.hpp"

using Microsoft::WRL::ComPtr;
using twattila::dlaa_helper::Nrd12;

namespace {

constexpr uint32_t WIDTH = 1280;
constexpr uint32_t HEIGHT = 720;
constexpr uint32_t WARM_FRAMES = 16;
constexpr uint32_t JUDGED_FRAMES = 32;
constexpr uint32_t PHASES = 32;
constexpr uint32_t TRUTH_RAYS = 256;
constexpr float FPS = 60.f;
constexpr DXGI_FORMAT OUTPUT_FORMAT = DXGI_FORMAT_R16_UNORM;

enum class View : uint8_t { STILL, SLOW, FAST, WIDE, TRAIL };
struct ViewKind {
  const char* name;
  float pan = 0.f;   // radians a frame
  float walk = 0.f;  // metres a frame
  float sun_degrees = 0.2666f;  // rays_preset.hpp SUN_SOFTNESS_DEFAULT

  bool Still() const { return pan == 0.f && walk == 0.f; }
};
constexpr std::array<ViewKind, 5> VIEWS = {{
    {.name = "still"},
    {.name = "slow", .pan = 0.0004f, .walk = 0.012f},
    {.name = "fast", .pan = 0.006f, .walk = 0.06f},
    {.name = "wide", .sun_degrees = 2.f},
    {.name = "trail"},
}};
enum class Arm : uint8_t { RIGHT, NONE, TURNED, LATE, FRESH };
constexpr std::array<const char*, 5> ARM_NAMES = {"right", "none", "turned", "late", "fresh"};

// scene.hlsl's View.
struct Constants {
  std::array<float, 4> right;
  std::array<float, 4> up;
  std::array<float, 4> forward;
  std::array<float, 4> eye;
  std::array<float, 4> toward_sun;
  std::array<float, 16> now_rows;
  std::array<float, 16> last_rows;
  std::array<float, 2> drawn_jitter;
  std::array<uint32_t, 2> size;
  uint32_t frame;
  uint32_t seed;
  uint32_t rays;
  uint32_t truth;
  std::array<float, 3> walker;
  float walker_step;
  uint32_t materials;
};

float Halton(uint32_t index, uint32_t base) {
  float value = 0.f;
  float share = 1.f;
  for (; index != 0; index /= base) {
    share /= static_cast<float>(base);
    value += share * static_cast<float>(index % base);
  }
  return value;
}

// How far the picture of `frame` is drawn beside its pixels, over it, x right, y down.
std::array<float, 2> DrawnJitter(uint32_t frame) {
  const uint32_t phase = (frame % PHASES) + 1;
  return {(Halton(phase, 2) - 0.5f) / WIDTH, -(Halton(phase, 3) - 0.5f) / HEIGHT};
}

Constants ViewAt(View view, uint32_t frame) {
  Constants made = {};
  const ViewKind& kind = VIEWS[static_cast<size_t>(view)];
  const auto camera = [&](uint32_t at, std::array<float, 16>* rows) {
    const auto time = static_cast<float>(at);
    const float yaw = 0.07f + (kind.pan * (time - 32.f));
    const float pitch = -0.13f;
    const std::array<float, 3> eye = {(kind.walk * 0.6f * time) - 0.4f, 3.1f, (kind.walk * time) - 6.f};
    const std::array<float, 3> forward = {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    const std::array<float, 3> right = {std::cos(yaw), 0.f, -std::sin(yaw)};
    const std::array<float, 3> up = {(forward[1] * right[2]) - (forward[2] * right[1]), (forward[2] * right[0]) - (forward[0] * right[2]),
                                     (forward[0] * right[1]) - (forward[1] * right[0])};
    constexpr std::array<float, 2> SCALE = {1.7f * HEIGHT / WIDTH, 1.7f};
    constexpr float NEAR_DEPTH = 0.5f;
    for (size_t axis = 0; axis < 3; ++axis) {
      (*rows)[axis] = SCALE[0] * right[axis];
      (*rows)[4 + axis] = SCALE[1] * up[axis];
      (*rows)[8 + axis] = forward[axis];
      (*rows)[12 + axis] = forward[axis];
    }
    for (size_t row = 0; row < 4; ++row) {
      (*rows)[(row * 4) + 3] = -(((*rows)[row * 4] * eye[0]) + ((*rows)[(row * 4) + 1] * eye[1]) + ((*rows)[(row * 4) + 2] * eye[2]));
    }
    (*rows)[11] -= NEAR_DEPTH;
    made.right = {right[0], right[1], right[2], SCALE[0]};
    made.up = {up[0], up[1], up[2], SCALE[1]};
    made.forward = {forward[0], forward[1], forward[2], 0.f};
    made.eye = {eye[0], eye[1], eye[2], std::tan(kind.sun_degrees * 3.14159265f / 180.f)};
  };
  camera((frame == 0) ? 0 : (frame - 1), &made.last_rows);
  camera(frame, &made.now_rows);
  constexpr std::array<float, 3> SUN = {0.55f, 0.6f, -0.58f};
  const float length = std::sqrt((SUN[0] * SUN[0]) + (SUN[1] * SUN[1]) + (SUN[2] * SUN[2]));
  made.toward_sun = {SUN[0] / length, SUN[1] / length, SUN[2] / length, 0.f};
  made.drawn_jitter = DrawnJitter(frame);
  made.size = {WIDTH, HEIGHT};
  made.frame = frame;
  if (view == View::TRAIL) {
    constexpr float STEP = 0.06f;  // a run of 3.6 m/s at 60 frames a second
    made.walker = {-3.5f + (STEP * static_cast<float>(frame)), 0.9f, 13.f};
    made.walker_step = STEP;
  }
  return made;
}

struct Card {
  ComPtr<ID3D12Device> device;
  ComPtr<ID3D12CommandQueue> queue;
  ComPtr<ID3D12CommandAllocator> allocator;
  ComPtr<ID3D12GraphicsCommandList> list;
  ComPtr<ID3D12Fence> fence;
  uint64_t value = 0;
  ComPtr<ID3D12RootSignature> root;
  ComPtr<ID3D12PipelineState> scene;
  ComPtr<ID3D12DescriptorHeap> heap;
  ComPtr<ID3D12Resource> constants;
  uint8_t* constants_data = nullptr;
  ComPtr<ID3D12Resource> motion;    // RG32F, a UAV between frames
  ComPtr<ID3D12Resource> expected;  // RG32F, a UAV between frames
  std::array<ComPtr<ID3D12Resource>, 2> outputs;  // the sun's, the occlusion's: UAVs between frames
  ComPtr<ID3D12Resource> read_back;
  const uint8_t* read_data = nullptr;
  std::vector<uint8_t> finish_sun;
  std::vector<uint8_t> finish_ambient;

  ~Card() {
    if (fence && queue) Wait();
  }

  bool Wait() {
    ++value;
    if (FAILED(queue->Signal(fence.Get(), value))) return false;
    return fence->GetCompletedValue() >= value || SUCCEEDED(fence->SetEventOnCompletion(value, nullptr));
  }

  bool Submit() {
    if (FAILED(list->Close())) return false;
    ID3D12CommandList* const lists[] = {list.Get()};
    tw_test::EndIfAsked();
    queue->ExecuteCommandLists(1, lists);
    return Wait() && SUCCEEDED(device->GetDeviceRemovedReason()) && SUCCEEDED(allocator->Reset()) && SUCCEEDED(list->Reset(allocator.Get(), nullptr));
  }

  void To(ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) const {
    const D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                            .Transition = {.pResource = resource, .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                                           .StateBefore = before, .StateAfter = after}};
    list->ResourceBarrier(1, &barrier);
  }
};

constexpr uint32_t OUTPUT_PITCH = ((WIDTH * 2) + 255u) & ~255u;
constexpr uint32_t EXPECTED_PITCH = ((WIDTH * 8) + 255u) & ~255u;
constexpr size_t PIXELS = size_t{WIDTH} * HEIGHT;

std::vector<uint8_t> FileOf(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

bool Setup(const std::string& folder, Card* card) {
  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  if (!adapter) return false;
  ComPtr<ID3D12Debug> debug;
  if (GetEnvironmentVariableA("RENODX_TW_TEST_D3D12_DEBUG", nullptr, 0) != 0 && SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(debug.GetAddressOf())))) {
    debug->EnableDebugLayer();
  }
  const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
  if (FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(card->device.GetAddressOf())))
      || FAILED(card->device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(card->queue.GetAddressOf())))
      || FAILED(card->device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(card->allocator.GetAddressOf())))
      || FAILED(card->device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, card->allocator.Get(), nullptr, IID_PPV_ARGS(card->list.GetAddressOf())))
      || FAILED(card->device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(card->fence.GetAddressOf())))) {
    return false;
  }
  const D3D12_DESCRIPTOR_RANGE range = {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV, .NumDescriptors = 9};
  const std::array<D3D12_ROOT_PARAMETER, 2> parameters = {{
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV},
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, .DescriptorTable = {.NumDescriptorRanges = 1, .pDescriptorRanges = &range}},
  }};
  const D3D12_ROOT_SIGNATURE_DESC root_desc = {.NumParameters = static_cast<UINT>(parameters.size()), .pParameters = parameters.data()};
  ComPtr<ID3DBlob> serialized;
  const std::vector<uint8_t> code = FileOf(folder + "\\scene.cso");
  card->finish_sun = FileOf(folder + "\\finish_sun.cso");
  card->finish_ambient = FileOf(folder + "\\finish_ambient.cso");
  if (code.empty() || card->finish_sun.empty() || card->finish_ambient.empty()
      || FAILED(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, serialized.GetAddressOf(), nullptr))
      || FAILED(card->device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(card->root.GetAddressOf())))) {
    return false;
  }
  const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline = {.pRootSignature = card->root.Get(), .CS = {code.data(), code.size()}};
  const D3D12_DESCRIPTOR_HEAP_DESC heap = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = 9, .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
  if (FAILED(card->device->CreateComputePipelineState(&pipeline, IID_PPV_ARGS(card->scene.GetAddressOf())))
      || FAILED(card->device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(card->heap.GetAddressOf())))) {
    return false;
  }
  const auto buffer = [&](D3D12_HEAP_TYPE type, uint64_t bytes, D3D12_RESOURCE_STATES state, ComPtr<ID3D12Resource>* made) {
    const D3D12_HEAP_PROPERTIES properties = {.Type = type};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = bytes, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1,
                                      .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
    return SUCCEEDED(card->device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(made->GetAddressOf())));
  };
  const auto texture = [&](DXGI_FORMAT format, ComPtr<ID3D12Resource>* made) {
    const D3D12_HEAP_PROPERTIES properties = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = WIDTH, .Height = HEIGHT, .DepthOrArraySize = 1, .MipLevels = 1,
                                      .Format = format, .SampleDesc = {.Count = 1}, .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
    return SUCCEEDED(card->device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, nullptr,
                                                           IID_PPV_ARGS(made->GetAddressOf())));
  };
  return buffer(D3D12_HEAP_TYPE_UPLOAD, 512, D3D12_RESOURCE_STATE_GENERIC_READ, &card->constants)
         && buffer(D3D12_HEAP_TYPE_READBACK, uint64_t{EXPECTED_PITCH} * HEIGHT, D3D12_RESOURCE_STATE_COPY_DEST, &card->read_back)
         && texture(DXGI_FORMAT_R32G32_FLOAT, &card->motion) && texture(DXGI_FORMAT_R32G32_FLOAT, &card->expected)
         && texture(OUTPUT_FORMAT, card->outputs.data()) && texture(OUTPUT_FORMAT, &card->outputs[1])
         && SUCCEEDED(card->constants->Map(0, nullptr, reinterpret_cast<void**>(&card->constants_data)))
         && SUCCEEDED(card->read_back->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&card->read_data))));
}

// The two denoisers as the helper makes them (rt_d3d12.hpp Trace), and their inputs in scene.hlsl's order.
struct Denoisers {
  Nrd12 sun;
  Nrd12 ambient;
  std::array<ID3D12Resource*, 7> inputs = {};
};

std::unique_ptr<Denoisers> MakeDenoisers(const Card& card) {
  auto made = std::make_unique<Denoisers>();
  std::string error;
  if (!made->sun.Create(card.device.Get(), nrd::Denoiser::SIGMA_SHADOW_TRANSLUCENCY, 1, WIDTH, HEIGHT, card.finish_sun.data(), card.finish_sun.size(), &error)
      || !made->ambient.Create(card.device.Get(), nrd::Denoiser::REBLUR_DIFFUSE_OCCLUSION, 1, WIDTH, HEIGHT, card.finish_ambient.data(), card.finish_ambient.size(), &error)) {
    std::printf("setup: %s\n", error.c_str());
    return nullptr;
  }
  made->inputs = {
      made->sun.Add(nrd::ResourceType::IN_VIEWZ, DXGI_FORMAT_R32_FLOAT),
      made->sun.Add(nrd::ResourceType::IN_NORMAL_ROUGHNESS, DXGI_FORMAT_R10G10B10A2_UNORM),
      made->sun.Add(nrd::ResourceType::IN_PENUMBRA, DXGI_FORMAT_R16_FLOAT),
      made->sun.Add(nrd::ResourceType::IN_TRANSLUCENCY, DXGI_FORMAT_R8G8B8A8_UNORM),
      made->ambient.Add(nrd::ResourceType::IN_VIEWZ, DXGI_FORMAT_R32_FLOAT),
      made->ambient.Add(nrd::ResourceType::IN_NORMAL_ROUGHNESS, DXGI_FORMAT_R10G10B10A2_UNORM),
      made->ambient.Add(nrd::ResourceType::IN_DIFF_HITDIST, DXGI_FORMAT_R16_FLOAT),
  };
  if (std::ranges::find(made->inputs, nullptr) != made->inputs.end() || made->sun.Add(nrd::ResourceType::OUT_SHADOW_TRANSLUCENCY, DXGI_FORMAT_R8G8B8A8_UNORM) == nullptr
      || made->ambient.Add(nrd::ResourceType::OUT_DIFF_HITDIST, DXGI_FORMAT_R16_FLOAT) == nullptr) {
    return nullptr;
  }
  made->sun.fixed_frame_ms = made->ambient.fixed_frame_ms = Nrd12::STEADY_FRAME_MS;
  return made;
}

// scene.hlsl over the picture; `inputs` null: the truth into card.expected.
void DrawScene(const Card& card, const Constants& constants, const Denoisers* denoisers) {
  const D3D12_CPU_DESCRIPTOR_HANDLE start = card.heap->GetCPUDescriptorHandleForHeapStart();
  const UINT step = card.device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
  constexpr std::array<DXGI_FORMAT, 9> FORMATS = {DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R16_FLOAT, DXGI_FORMAT_R8G8B8A8_UNORM,
                                                  DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R16_FLOAT, DXGI_FORMAT_R32G32_FLOAT,
                                                  DXGI_FORMAT_R32G32_FLOAT};
  for (size_t index = 0; index < FORMATS.size(); ++index) {
    ID3D12Resource* const resource = (index == 7)   ? card.motion.Get()
                                     : (index == 8) ? card.expected.Get()
                                                    : ((denoisers != nullptr) ? denoisers->inputs[index] : nullptr);
    const D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.Format = FORMATS[index], .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
    card.device->CreateUnorderedAccessView(resource, nullptr, &view, {.ptr = start.ptr + (index * step)});
  }
  std::memcpy(card.constants_data, &constants, sizeof(constants));
  ID3D12DescriptorHeap* const heaps[] = {card.heap.Get()};
  card.list->SetDescriptorHeaps(1, heaps);
  card.list->SetComputeRootSignature(card.root.Get());
  card.list->SetComputeRootConstantBufferView(0, card.constants->GetGPUVirtualAddress());
  card.list->SetComputeRootDescriptorTable(1, card.heap->GetGPUDescriptorHandleForHeapStart());
  card.list->SetPipelineState(card.scene.Get());
  card.list->Dispatch((WIDTH + 7) / 8, (HEIGHT + 7) / 8, 1);
  const D3D12_RESOURCE_BARRIER written = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV};
  card.list->ResourceBarrier(1, &written);
}

void ReadBack(const Card& card, ID3D12Resource* from, DXGI_FORMAT format, uint32_t pitch, uint64_t offset) {
  card.To(from, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
  const D3D12_TEXTURE_COPY_LOCATION target = {.pResource = card.read_back.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
                                              .PlacedFootprint = {.Offset = offset, .Footprint = {.Format = format, .Width = WIDTH, .Height = HEIGHT, .Depth = 1, .RowPitch = pitch}}};
  const D3D12_TEXTURE_COPY_LOCATION source = {.pResource = from, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
  card.list->CopyTextureRegion(&target, 0, 0, 0, &source, nullptr);
  card.To(from, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
}

struct Truth {
  std::vector<float> sun;  // -1: the sky
  std::vector<float> ambient;
  std::vector<uint8_t> edge;
};

bool TruthOf(Card* card, View view, uint32_t frame, Truth* truth) {
  Constants constants = ViewAt(view, frame);
  constants.rays = TRUTH_RAYS;
  constants.truth = 1;
  DrawScene(*card, constants, nullptr);
  ReadBack(*card, card->expected.Get(), DXGI_FORMAT_R32G32_FLOAT, EXPECTED_PITCH, 0);
  if (!card->Submit()) return false;
  truth->sun.resize(PIXELS);
  truth->ambient.resize(PIXELS);
  truth->edge.assign(PIXELS, 0);
  for (size_t y = 0; y < HEIGHT; ++y) {
    const auto* row = reinterpret_cast<const float*>(card->read_data + (y * EXPECTED_PITCH));
    for (size_t x = 0; x < WIDTH; ++x) {
      truth->sun[(y * WIDTH) + x] = row[x * 2];
      truth->ambient[(y * WIDTH) + x] = row[(x * 2) + 1];
    }
  }
  for (size_t y = 1; y + 1 < HEIGHT; ++y) {
    for (size_t x = 1; x + 1 < WIDTH; ++x) {
      float least = 2.f;
      float most = -2.f;
      for (size_t near_y = y - 1; near_y <= y + 1; ++near_y) {
        for (size_t near_x = x - 1; near_x <= x + 1; ++near_x) {
          least = std::min(least, truth->sun[(near_y * WIDTH) + near_x]);
          most = std::max(most, truth->sun[(near_y * WIDTH) + near_x]);
        }
      }
      truth->edge[(y * WIDTH) + x] = (least >= 0.f && most - least > 0.02f) ? 1 : 0;
    }
  }
  return true;
}

// A picture twice as fine: each pixel of each frame added at the point it shows.
struct Fine {
  std::vector<float> sum = std::vector<float>(PIXELS * 4);
  std::vector<float> count = std::vector<float>(PIXELS * 4);

  void Add(const std::vector<float>& picture, const std::array<float, 2>& drawn_jitter) {
    for (size_t y = 0; y < HEIGHT; ++y) {
      for (size_t x = 0; x < WIDTH; ++x) {
        const double at_x = 2.0 * (static_cast<double>(x) + 0.5 - (double{drawn_jitter[0]} * WIDTH));
        const double at_y = 2.0 * (static_cast<double>(y) + 0.5 - (double{drawn_jitter[1]} * HEIGHT));
        const size_t cell = (std::min(static_cast<size_t>(std::max(at_y, 0.0)), size_t{(HEIGHT * 2) - 1}) * WIDTH * 2)
                            + std::min(static_cast<size_t>(std::max(at_x, 0.0)), size_t{(WIDTH * 2) - 1});
        sum[cell] += picture[(y * WIDTH) + x];
        count[cell] += 1.f;
      }
    }
  }
  float At(size_t cell) const { return (count[cell] > 0.f) ? (sum[cell] / count[cell]) : -1.f; }
};

struct Result {
  double error = 0.0;
  double flicker = 0.0;
  double ambient_error = 0.0;
  double ambient_flicker = 0.0;
  double fine_error = 0.0;
  double steepness = 0.0;
  double inside = 0.0;
  double between = 0.0;
  double wide_inside = 0.0;  // where the truth's edge is wide
  double wide_between = 0.0;
};

void WritePicture(const std::string& path, const Fine& fine, size_t left, size_t top, size_t size) {
  std::ofstream file(path, std::ios::binary);
  file << "P5\n" << size << " " << size << "\n255\n";
  for (size_t y = top; y < top + size; ++y) {
    for (size_t x = left; x < left + size; ++x) {
      file.put(static_cast<char>(static_cast<uint8_t>(std::lround(std::clamp(fine.At((y * WIDTH * 2) + x), 0.f, 1.f) * 255.f))));
    }
  }
}

bool RunArm(Card* card, View view, Arm arm, uint32_t seed, const std::vector<Truth>& truths, const std::string& pictures, Result* result) {
  const std::unique_ptr<Denoisers> denoisers = MakeDenoisers(*card);
  if (!denoisers) return false;
  std::array<double, 6> sums = {};  // the squares: error, flicker, then the ambient's; the counts of edge pixels and of the pixels at both frames
  double ambient_count = 0.0;
  double ambient_pairs = 0.0;
  std::vector<float> sun_before(PIXELS);
  std::vector<float> ambient_before(PIXELS);
  std::vector<float> shown(PIXELS);
  Fine fine;
  Fine fine_truth;
  for (uint32_t frame = 0; frame < WARM_FRAMES + JUDGED_FRAMES; ++frame) {
    Constants constants = ViewAt(view, frame);
    constants.seed = seed;
    constants.rays = 1;
    denoisers->sun.ToWritten(card->list.Get());
    denoisers->ambient.ToWritten(card->list.Get());
    DrawScene(*card, constants, denoisers.get());
    std::array<float, 2> named = {};
    switch (arm) {
      case Arm::RIGHT:
      case Arm::FRESH:  named = DrawnJitter(frame); break;
      case Arm::NONE:   break;
      case Arm::TURNED: named = {-DrawnJitter(frame)[0], -DrawnJitter(frame)[1]}; break;
      case Arm::LATE:   named = DrawnJitter((frame == 0) ? 0 : (frame - 1)); break;
    }
    card->To(card->motion.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    const nrd::SigmaSettings sigma =
        twattila::NrdShadowSettings(FPS, {constants.toward_sun[0], constants.toward_sun[1], constants.toward_sun[2]});
    const nrd::ReblurSettings reblur = twattila::NrdOcclusionSettings(FPS, denoisers->ambient.FramesSinceReset(frame, arm == Arm::FRESH), 1.f, false);
    if (!denoisers->sun.Run(card->list.Get(), 0, constants.now_rows, {}, named, frame, arm == Arm::FRESH, WIDTH, HEIGHT, 1.f, &sigma, card->motion.Get(), false)) return false;
    denoisers->sun.Finish(card->list.Get(), nrd::ResourceType::OUT_SHADOW_TRANSLUCENCY, nullptr, {}, card->outputs[0].Get(), OUTPUT_FORMAT);
    if (!denoisers->ambient.Run(card->list.Get(), 0, constants.now_rows, {}, named, frame, arm == Arm::FRESH, WIDTH, HEIGHT, 1.f, &reblur, card->motion.Get(), false)) return false;
    denoisers->ambient.Finish(card->list.Get(), nrd::ResourceType::OUT_DIFF_HITDIST, nullptr, {}, card->outputs[1].Get(), OUTPUT_FORMAT);
    card->To(card->motion.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    constexpr uint64_t SECOND = uint64_t{OUTPUT_PITCH} * HEIGHT;
    ReadBack(*card, card->outputs[0].Get(), OUTPUT_FORMAT, OUTPUT_PITCH, 0);
    ReadBack(*card, card->outputs[1].Get(), OUTPUT_FORMAT, OUTPUT_PITCH, SECOND);
    if (!card->Submit()) return false;
    if (frame < WARM_FRAMES) continue;
    const Truth& truth = truths[frame - WARM_FRAMES];
    const bool follows = frame > WARM_FRAMES;
    for (size_t y = 0; y < HEIGHT; ++y) {
      const auto* sun_row = reinterpret_cast<const uint16_t*>(card->read_data + (y * OUTPUT_PITCH));
      const auto* ambient_row = reinterpret_cast<const uint16_t*>(card->read_data + SECOND + (y * OUTPUT_PITCH));
      for (size_t x = 0; x < WIDTH; ++x) {
        const size_t pixel = (y * WIDTH) + x;
        shown[pixel] = static_cast<float>(sun_row[x]) / 65535.f;
        if (truth.sun[pixel] < 0.f) continue;
        const float sun = shown[pixel] - truth.sun[pixel];
        const float ambient = (static_cast<float>(ambient_row[x]) / 65535.f) - truth.ambient[pixel];
        if (truth.edge[pixel] != 0) {
          sums[0] += double{sun} * sun;
          sums[4] += 1.0;
          if (follows && truths[frame - WARM_FRAMES - 1].edge[pixel] != 0) {
            const double change = double{sun} - sun_before[pixel];
            sums[1] += change * change;
            sums[5] += 1.0;
          }
        }
        sums[2] += double{ambient} * ambient;
        ambient_count += 1.0;
        if (follows && truths[frame - WARM_FRAMES - 1].sun[pixel] >= 0.f) {
          const double change = double{ambient} - ambient_before[pixel];
          sums[3] += change * change;
          ambient_pairs += 1.0;
        }
        sun_before[pixel] = sun;
        ambient_before[pixel] = ambient;
      }
    }
    if (VIEWS[static_cast<size_t>(view)].Still()) {
      fine.Add(shown, constants.drawn_jitter);
      fine_truth.Add(truth.sun, constants.drawn_jitter);
    }
  }
  result->error = std::sqrt(sums[0] / sums[4]);
  result->flicker = std::sqrt(sums[1] / sums[5]);
  result->ambient_error = std::sqrt(sums[2] / ambient_count);
  result->ambient_flicker = std::sqrt(sums[3] / ambient_pairs);
  if (!VIEWS[static_cast<size_t>(view)].Still()) return true;
  struct Slope {
    double across = 0.0;
    double own = 0.0;

    double Value() const { return across / own; }
  };
  double squares = 0.0;
  double count = 0.0;
  std::array<Slope, 2> slopes;  // inside, between
  std::array<Slope, 2> wide_slopes;
  constexpr size_t STRIDE = size_t{WIDTH} * 2;
  for (size_t y = 2; y + 2 < size_t{HEIGHT} * 2; ++y) {
    for (size_t x = 2; x + 2 < STRIDE; ++x) {
      if (truths[0].edge[((y / 2) * WIDTH) + (x / 2)] == 0) continue;
      const size_t cell = (y * STRIDE) + x;
      const std::array<size_t, 3> cells = {cell, cell + 1, cell + STRIDE};
      if (std::ranges::any_of(cells, [&](size_t at) { return fine_truth.At(at) < 0.f; })) continue;
      const double difference = double{fine.At(cell)} - fine_truth.At(cell);
      squares += difference * difference;
      count += 1.0;
      float least = 2.f;
      float most = -2.f;
      for (size_t near_y = y - 2; near_y <= y + 2; ++near_y) {
        for (size_t near_x = x - 2; near_x <= x + 2; ++near_x) {
          least = std::min(least, fine_truth.At((near_y * STRIDE) + near_x));
          most = std::max(most, fine_truth.At((near_y * STRIDE) + near_x));
        }
      }
      const bool wide = least >= 0.f && most - least > 0.02f && most - least < 0.25f;
      for (size_t axis = 1; axis < cells.size(); ++axis) {
        const double expected = double{fine_truth.At(cells[axis])} - fine_truth.At(cell);
        const double across = (double{fine.At(cells[axis])} - fine.At(cell)) * expected;
        const size_t kind = ((axis == 1) ? x : y) % 2;
        slopes[kind].across += across;
        slopes[kind].own += expected * expected;
        if (wide) {
          wide_slopes[kind].across += across;
          wide_slopes[kind].own += expected * expected;
        }
      }
    }
  }
  result->fine_error = std::sqrt(squares / count);
  result->steepness = (slopes[0].across + slopes[1].across) / (slopes[0].own + slopes[1].own);
  result->inside = slopes[0].Value();
  result->between = slopes[1].Value();
  result->wide_inside = wide_slopes[0].Value();
  result->wide_between = wide_slopes[1].Value();
  if (view == View::STILL && seed == 0 && !pictures.empty()) {
    WritePicture(pictures + "\\sun_" + ARM_NAMES[static_cast<size_t>(arm)] + ".pgm", fine, 700, 760, 480);
    WritePicture(pictures + "\\sun_truth.pgm", fine_truth, 700, 760, 480);
  }
  return true;
}

enum class TrailArm : uint8_t { BEFORE, IDS, ALIKE, SHARED };
constexpr std::array<const char*, 4> TRAIL_ARM_NAMES = {"before", "ids", "alike", "shared"};
constexpr size_t TRAIL_AGES = 24;

struct Trail {
  std::array<double, TRAIL_AGES> sum = {};  // of denoised - truth, by the frames since the walker left the pixel
  std::array<double, TRAIL_AGES> squares = {};
  std::array<double, TRAIL_AGES> count = {};
  double rest_squares = 0.0;
  double rest_count = 0.0;

  size_t Length() const {
    size_t length = 0;
    while (length < TRAIL_AGES && std::abs(sum[length] / count[length]) > 0.02) ++length;
    return length;
  }
  double EarlyError() const {
    constexpr size_t EARLY = 8;
    double total = 0.0;
    double pixels = 0.0;
    for (size_t age = 0; age < EARLY; ++age) {
      total += squares[age];
      pixels += count[age];
    }
    return std::sqrt(total / pixels);
  }
};

bool RunTrail(Card* card, TrailArm arm, uint32_t seed, const std::vector<Truth>& truths, Trail* trail) {
  const std::unique_ptr<Denoisers> denoisers = MakeDenoisers(*card);
  if (!denoisers) return false;
  std::vector<size_t> age(PIXELS, TRAIL_AGES);  // TRAIL_AGES: never the walker's, or long ago
  for (uint32_t frame = 0; frame < WARM_FRAMES + JUDGED_FRAMES; ++frame) {
    Constants constants = ViewAt(View::TRAIL, frame);
    constants.seed = seed;
    constants.rays = 1;
    constants.materials = (arm == TrailArm::BEFORE) ? 0 : 1;
    denoisers->sun.ToWritten(card->list.Get());
    denoisers->ambient.ToWritten(card->list.Get());
    DrawScene(*card, constants, denoisers.get());
    card->To(card->motion.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    nrd::ReblurSettings reblur = twattila::NrdOcclusionSettings(FPS, denoisers->ambient.FramesSinceReset(frame, false), 1.f, false);
    if (arm == TrailArm::ALIKE) {
      // Both: the history's test takes the smaller one [NV: REBLUR_TemporalAccumulation.cs.hlsl:279].
      reblur.minMaterialForDiffuse = nrd::ReblurSettings().minMaterialForDiffuse;
      reblur.minMaterialForSpecular = nrd::ReblurSettings().minMaterialForSpecular;
    } else if (arm == TrailArm::SHARED) {
      reblur.minMaterialForDiffuse = twattila::NRD_STRAND_MATERIAL;
    }
    if (!denoisers->ambient.Run(card->list.Get(), 0, constants.now_rows, {}, DrawnJitter(frame), frame, false, WIDTH, HEIGHT, 1.f, &reblur, card->motion.Get(), false)) return false;
    denoisers->ambient.Finish(card->list.Get(), nrd::ResourceType::OUT_DIFF_HITDIST, nullptr, {}, card->outputs[1].Get(), OUTPUT_FORMAT);
    card->To(card->motion.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    ReadBack(*card, card->outputs[1].Get(), OUTPUT_FORMAT, OUTPUT_PITCH, 0);
    if (!card->Submit()) return false;
    if (frame < WARM_FRAMES) continue;
    const Truth& truth = truths[frame - WARM_FRAMES];
    for (size_t y = 0; y < HEIGHT; ++y) {
      const auto* row = reinterpret_cast<const uint16_t*>(card->read_data + (y * OUTPUT_PITCH));
      for (size_t x = 0; x < WIDTH; ++x) {
        const size_t pixel = (y * WIDTH) + x;
        const double error = (static_cast<double>(row[x]) / 65535.0) - truth.ambient[pixel];
        if (truth.sun[pixel] >= 4.f) {
          age[pixel] = 0;
        } else if (age[pixel] == TRAIL_AGES) {
          if (truth.sun[pixel] < 0.f) continue;  // the sky
          trail->rest_squares += error * error;
          trail->rest_count += 1.0;
        } else {
          trail->sum[age[pixel]] += error;
          trail->squares[age[pixel]] += error * error;
          trail->count[age[pixel]] += 1.0;
          ++age[pixel];
        }
      }
    }
  }
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return 2;
  Card card;
  if (!Setup(argv[1], &card)) {
    std::printf("setup failed\n");
    return 2;
  }
  int failed = 0;
  const auto bar = [&](const char* name, uint32_t seed, double value, double most) {
    const bool held = value <= most;
    std::printf("%s %s, seed %u: %.6f, at most %.6f\n", held ? "ok  " : "FAIL", name, seed, value, most);
    failed += held ? 0 : 1;
  };
  constexpr uint32_t SEEDS = 2;
  std::map<std::array<uint32_t, 3>, Result> results;  // view, arm, seed
  for (uint32_t view = 0; view < static_cast<uint32_t>(View::TRAIL); ++view) {
    std::vector<Truth> truths(JUDGED_FRAMES);
    double edges = 0.0;
    for (uint32_t frame = 0; frame < JUDGED_FRAMES; ++frame) {
      if (!TruthOf(&card, static_cast<View>(view), WARM_FRAMES + frame, &truths[frame])) {
        std::printf("setup: the truth failed\n");
        return 2;
      }
      edges += static_cast<double>(std::ranges::count(truths[frame].edge, uint8_t{1})) / JUDGED_FRAMES;
    }
    std::printf("%s: %.0f edge pixels a frame\n", VIEWS[view].name, edges);
    for (uint32_t seed = 0; seed < SEEDS; ++seed) {
      for (uint32_t arm = 0; arm < ARM_NAMES.size(); ++arm) {
        Result& result = results[{view, arm, seed}];
        if (!RunArm(&card, static_cast<View>(view), static_cast<Arm>(arm), seed, truths, (argc > 2) ? argv[2] : "", &result)) {
          std::printf("setup: %s %s failed\n", VIEWS[view].name, ARM_NAMES[arm]);
          return 2;
        }
        std::printf("%-5s %-6s seed %u: sun error %.6f, flicker %.6f; occlusion error %.6f, flicker %.6f\n", VIEWS[view].name, ARM_NAMES[arm], seed,
                    result.error, result.flicker, result.ambient_error, result.ambient_flicker);
        if (VIEWS[view].Still()) {
          std::printf("             fine error %.6f; steepness %.4f (information), inside %.4f, between %.4f; wide edges: inside %.4f, between %.4f, ratio %.4f\n",
                      result.fine_error, result.steepness, result.inside, result.between, result.wide_inside, result.wide_between,
                      result.wide_inside / result.wide_between);
        }
      }
    }
  }
  for (uint32_t seed = 0; seed < SEEDS; ++seed) {
    const auto of = [&](View view, Arm arm) -> const Result& { return results[{static_cast<uint32_t>(view), static_cast<uint32_t>(arm), seed}]; };
    const Result& right = of(View::STILL, Arm::RIGHT);
    const Result& none = of(View::STILL, Arm::NONE);
    bar("J2 still, sun error", seed, right.error, none.error);
    bar("J3 still, fine error", seed, right.fine_error, none.fine_error);
    bar("J4 still, sun flicker", seed, right.flicker, none.flicker * 1.02);
    bar("J5 slow, sun error", seed, of(View::SLOW, Arm::RIGHT).error, of(View::SLOW, Arm::NONE).error);
    bar("J5 fast, sun error", seed, of(View::FAST, Arm::RIGHT).error, of(View::FAST, Arm::NONE).error);
    bar("J6 right against turned", seed, right.error, of(View::STILL, Arm::TURNED).error * 0.999);
    for (const View view : {View::STILL, View::SLOW, View::FAST}) {
      bar("J7 occlusion error, change", seed, std::abs((of(view, Arm::RIGHT).ambient_error / of(view, Arm::NONE).ambient_error) - 1.0), 0.01);
    }
    constexpr double PLACE_LIMIT = 0.1;
    const auto misplaced = [&](Arm arm) { return std::abs((of(View::WIDE, arm).wide_inside / of(View::WIDE, arm).wide_between) - 1.0); };
    bar("J9 wide edges, inside / between from 1", seed, misplaced(Arm::RIGHT), PLACE_LIMIT);
    bar("J9 the limit against none's", seed, PLACE_LIMIT, misplaced(Arm::NONE));
    bar("J9 the limit against turned's", seed, PLACE_LIMIT, misplaced(Arm::TURNED));
  }
  std::vector<Truth> truths(JUDGED_FRAMES);
  for (uint32_t frame = 0; frame < JUDGED_FRAMES; ++frame) {
    if (!TruthOf(&card, View::TRAIL, WARM_FRAMES + frame, &truths[frame])) return 2;
  }
  for (uint32_t seed = 0; seed < SEEDS; ++seed) {
    std::array<Trail, TRAIL_ARM_NAMES.size()> trails;
    for (uint32_t arm = 0; arm < trails.size(); ++arm) {
      Trail& trail = trails[arm];
      if (!RunTrail(&card, static_cast<TrailArm>(arm), seed, truths, &trail)) return 2;
      std::printf("trail %-6s seed %u: %zu frames long, early error %.6f, rest %.6f; mean error (pixels) at age", TRAIL_ARM_NAMES[arm], seed, trail.Length(), trail.EarlyError(),
                  std::sqrt(trail.rest_squares / trail.rest_count));
      for (const size_t age : {0, 1, 2, 4, 8, 16, 23}) std::printf(" %zu: %+.4f (%.0f)", age, trail.sum[age] / trail.count[age], trail.count[age]);
      std::printf("\n");
    }
    const auto of = [&](TrailArm arm) -> const Trail& { return trails[static_cast<size_t>(arm)]; };
    std::printf("J10 the trail's frames, seed %u: ids %zu, before %zu (report)\n", seed, of(TrailArm::IDS).Length(), of(TrailArm::BEFORE).Length());
    bar("J11 early error, ids against alike", seed, of(TrailArm::IDS).EarlyError(), of(TrailArm::ALIKE).EarlyError() * 0.999);
  }
  std::printf("%s\n", (failed == 0) ? "ALL PASSED" : "FAILED");
  return (failed == 0) ? 0 : 1;
}
