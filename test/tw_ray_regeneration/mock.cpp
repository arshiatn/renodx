/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * A stand-in for amd_fidelityfx_loader_dx12.dll in the test's own folder (R-2413): nobody has an AMD card here. Of AMD's code
 * nothing is in it: the denoiser's calls are checked against what AMD's header and guide ask for (ffx_denoiser.h: H,
 * denoising.md: G) and its "denoised" picture is its input, a last bit beside it. Every other effect goes to AMD's real loader (the path in
 * RENODX_RRG_REAL_LOADER). mock.hpp's plan makes it fail in every way the helper must live through.
 * Never in a release: it exports RenodxMockLoader, and release_zip.py refuses a loader that is not the kit's.
 */

#include <windows.h>

#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <format>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include <dx12/ffx_api_dx12.h>
#include <ffx_api_loader.h>
#include <ffx_denoiser.h>

#include "./mock.hpp"

namespace {

using Microsoft::WRL::ComPtr;

constexpr uint64_t KIT_VERSION = 0x5000000000120100ull;     // any ids: only the query names them
constexpr uint64_t DRIVER_VERSION = 0x5000000000130000ull;
constexpr UINT FRAMES = 4;  // in flight, as AMD's backend allows
constexpr UINT VIEWS = 11;  // t0-t6, u0-u3
constexpr UINT COUNTS = 8;

constexpr const char* SHADER = R"(
cbuffer Words : register(b0) { uint2 size; uint picture; uint first_kind; uint second_kind; uint still; float ahead; uint keep; uint checkered; };  // kind: 0 none, 1 sun, 2 share, 3 light; checkered: 1 the first input is a checkerboard, 2 the second
Texture2D<float4> depth : register(t0);
Texture2D<float4> motion : register(t1);
Texture2D<float4> normals : register(t2);
Texture2D<float4> specular_albedo : register(t3);
Texture2D<float4> diffuse_albedo : register(t4);
Texture2D<float4> first_in : register(t5);
Texture2D<float4> second_in : register(t6);
RWTexture2D<float4> first_out : register(u0);
RWTexture2D<float4> second_out : register(u1);
RWByteAddressBuffer counts : register(u2);
RWByteAddressBuffer kept : register(u3);  // both pictures of the first dispatch of LAST_AGAIN; keep: 1 written, 2 shown
bool Broken(float value) { return (asuint(value) & 0x7f800000u) == 0x7f800000u; }
bool Broken3(float3 value) { return Broken(value.x) || Broken(value.y) || Broken(value.z); }
void Fault(uint index, bool wrong) { if (wrong) counts.InterlockedAdd(index * 4u, 1u); }
float4 Out(Texture2D<float4> from, uint2 pixel, uint kind, bool through, uint halved) {
  const uint2 at = (picture == 6u) ? uint2((pixel.x + size.x / 4u) % size.x, pixel.y) : pixel;
  float4 value = from[uint2(at.x >> halved, at.y)];  // a checkerboard: both pixels of a pair show the traced one
  if (kind == 1u) value = (value.x >= 65504.f) ? 1.f : 0.f;
  if (!through) {
    if (picture == 1u) value = 0.f;
    if (picture == 2u) value = asfloat(0x7fc00000u);
    if (picture == 3u) value = 1.f;
    if (picture == 4u) value = 0.5f;
    if (picture == 5u && kind == 3u) value *= 4.f;
    if (picture == 9u && kind == 3u) value = 0.f;
    // The last bit: a light's half float, a share's 8 bits.
    const bool good = picture == 0u || picture == 7u || (picture == 5u && kind != 3u) || (picture == 9u && kind != 3u);
    if (good && kind == 3u) value *= 1.f + 1.f / 1024.f;
    if (good && kind == 2u) value = max(value - 1.f / 255.f, 0.f);
  }
  value.a = asfloat(0x7fc00000u);
  return value;
}
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= size)) return;
  const float z = depth[id.xy].x * ahead;  // above 0: before the camera, by the projection's own sign
  Fault(0u, Broken(z) || z < 0.f || z > 65504.f);
  Fault(1u, Broken3(motion[id.xy].xyz));
  Fault(6u, still != 0u && any(abs(motion[id.xy].xy) > 0.0001f));
  const float material = normals[id.xy].a * 3.f;
  Fault(2u, abs(material - round(material)) > 0.01f || material > 1.5f);
  const uint2 halved = uint2(checkered & 1u, checkered >> 1u);
  const float3 a = first_in[uint2(id.x >> halved.x, id.y)].rgb;
  const float3 b = second_in[uint2(id.x >> halved.y, id.y)].rgb;
  Fault(3u, first_kind == 1u && (Broken(a.x) || a.x < 0.f || a.x > 65504.f));
  Fault(4u, first_kind == 3u && (Broken3(a) || any(a < 0.f)));
  Fault(5u, second_kind == 3u && (Broken3(b) || any(b < 0.f)));
  const bool through = z > 60000.f;
  float4 first = Out(first_in, id.xy, first_kind, through, halved.x);
  float4 second = Out(second_in, id.xy, second_kind, through, halved.y);
  const uint at = (id.y * size.x + id.x) * 32u;
  if (keep == 1u) {
    kept.Store4(at, asuint(first));
    kept.Store4(at + 16u, asuint(second));
  }
  if (keep == 2u) {
    first = asfloat(kept.Load4(at));
    second = asfloat(kept.Load4(at + 16u));
  }
  if (first_kind != 0u) first_out[id.xy] = first;
  if (second_kind != 0u) second_out[id.xy] = second;
  counts.InterlockedAdd(28u, 1u);
}
)";
constexpr std::array<const char*, COUNTS - 1> COUNT_NAMES = {"a depth is broken or behind the camera", "a motion is broken", "a material type is not 0 or 1", "a sun distance is broken",
                                                              "a light is broken", "a second light is broken", "a still picture moves"};

MockState state;
std::recursive_mutex lock;  // the books'; AMD's own calls are not serialized by it
std::map<ID3D12Resource*, D3D12_RESOURCE_STATES> tracked;
std::map<ID3D12Resource*, ComPtr<ID3D12Resource>> broken;  // what a failed dispatch had
std::atomic<int> creating = 0;
ffxApiMessage message = nullptr;
std::array<std::array<char, 24>, 2> names = {};  // overwritten by the next call: a name must be copied at once

void Fault(const std::string& text) {
  const std::scoped_lock guard(lock);
  for (MockFault& fault : state.faults) {
    if (fault.count != 0 && text != fault.text.data()) continue;
    if (fault.count == 0) strncpy_s(fault.text.data(), fault.text.size(), text.c_str(), _TRUNCATE);
    ++fault.count;
    return;
  }
}

void EndAt(MockEnd where, uint32_t number) {
  if (state.plan.end_in == static_cast<int32_t>(where) && static_cast<uint32_t>(state.plan.end_at) == number) TerminateProcess(GetCurrentProcess(), 99);
}

struct Context {
  uint32_t number = 0;
  ffxCreateContextDescDenoiser* desc = nullptr;  // the caller's own: it must stay (ffx_api.h ffxCreateContext)
  std::array<uint32_t, 2> size = {};
  uint32_t signals = 0;
  uint32_t checkerboard = 0;
  uint32_t dispatches = 0;
  uint32_t last_index = 0;
  uint64_t last_value = 0;
  std::atomic<int> inside = 0;
  ComPtr<ID3D12Device> device;
  ComPtr<ID3D12RootSignature> root;
  ComPtr<ID3D12PipelineState> pipeline;
  ComPtr<ID3D12DescriptorHeap> heap;
  std::array<ComPtr<ID3D12Resource>, FRAMES> counts;
  std::array<ComPtr<ID3D12Resource>, FRAMES> readback;
  std::array<bool, FRAMES> pending = {};
  ComPtr<ID3D12Resource> kept;
  bool keeps = false;
};
std::set<Context*> contexts;

struct Real {
  ffxFunctions functions = {};
  Real() {
    std::array<wchar_t, 512> path = {};
    GetEnvironmentVariableW(L"RENODX_RRG_REAL_LOADER", path.data(), static_cast<DWORD>(path.size()));
    if (const HMODULE module = LoadLibraryExW(path.data(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH); module != nullptr) {
      ffxLoadFunctions(&functions, module);
    }
  }
};
const ffxFunctions& RealLoader() {
  static const Real REAL;
  return REAL.functions;
}

bool IsDenoiser(uint64_t type) { return (type & FFX_API_EFFECT_MASK) == FFX_API_EFFECT_ID_DENOISER; }

ComPtr<ID3D12Resource> Buffer(ID3D12Device* device, D3D12_HEAP_TYPE type, D3D12_RESOURCE_STATES start, UINT64 bytes = COUNTS * 4) {
  const D3D12_HEAP_PROPERTIES heap = {.Type = type};
  const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = bytes, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1,
                                    .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR,
                                    .Flags = (type == D3D12_HEAP_TYPE_DEFAULT ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE)};
  ComPtr<ID3D12Resource> buffer;
  device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, start, nullptr, IID_PPV_ARGS(buffer.GetAddressOf()));
  return buffer;
}

bool Build(Context* context) {
  const std::array<D3D12_DESCRIPTOR_RANGE, 2> ranges = {{
      {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 7, .OffsetInDescriptorsFromTableStart = 0},
      {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV, .NumDescriptors = 4, .OffsetInDescriptorsFromTableStart = 7},
  }};
  const std::array<D3D12_ROOT_PARAMETER, 2> parameters = {{
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, .Constants = {.Num32BitValues = 9}},
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, .DescriptorTable = {.NumDescriptorRanges = 2, .pDescriptorRanges = ranges.data()}},
  }};
  const D3D12_ROOT_SIGNATURE_DESC root = {.NumParameters = 2, .pParameters = parameters.data()};
  ComPtr<ID3DBlob> blob;
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> error;
  if (FAILED(D3D12SerializeRootSignature(&root, D3D_ROOT_SIGNATURE_VERSION_1, blob.GetAddressOf(), nullptr))) return false;
  if (FAILED(context->device->CreateRootSignature(0, blob->GetBufferPointer(), blob->GetBufferSize(), IID_PPV_ARGS(context->root.GetAddressOf())))) return false;
  if (FAILED(D3DCompile(SHADER, std::strlen(SHADER), "mock", nullptr, nullptr, "main", "cs_5_1", D3DCOMPILE_IEEE_STRICTNESS, 0, code.GetAddressOf(), error.GetAddressOf()))) {
    Fault(std::string("the mock's shader: ") + static_cast<const char*>(error->GetBufferPointer()));
    return false;
  }
  const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline = {.pRootSignature = context->root.Get(), .CS = {code->GetBufferPointer(), code->GetBufferSize()}};
  if (FAILED(context->device->CreateComputePipelineState(&pipeline, IID_PPV_ARGS(context->pipeline.GetAddressOf())))) return false;
  const D3D12_DESCRIPTOR_HEAP_DESC heap = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = FRAMES * VIEWS, .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
  if (FAILED(context->device->CreateDescriptorHeap(&heap, IID_PPV_ARGS(context->heap.GetAddressOf())))) return false;
  for (UINT frame = 0; frame < FRAMES; ++frame) {
    context->counts[frame] = Buffer(context->device.Get(), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON);
    context->readback[frame] = Buffer(context->device.Get(), D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
    if (!context->counts[frame] || !context->readback[frame]) return false;
  }
  context->kept = Buffer(context->device.Get(), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, UINT64{context->size[0]} * context->size[1] * 32);
  if (!context->kept) return false;
  return true;
}

// The counts of an earlier dispatch, which the card has done by now. The buffer starts at 0 (a committed resource) and only
// grows, so a fault stays in it.
void ReadCounts(Context* context, UINT frame) {
  if (!std::exchange(context->pending[frame], false)) return;
  uint32_t* counts = nullptr;
  if (FAILED(context->readback[frame]->Map(0, nullptr, reinterpret_cast<void**>(&counts)))) return;
  for (UINT index = 0; index + 1 < COUNTS; ++index) {
    if (counts[index] != 0) Fault(COUNT_NAMES[index]);
  }
  if (counts[COUNTS - 1] == 0) Fault("the card ran no pixel of a dispatch");
  context->readback[frame]->Unmap(0, nullptr);
}

// What a dispatch hands over, by name.
struct Plane {
  const char* name;
  FfxApiResource resource;
  DXGI_FORMAT format;
  bool written;
};

// False: it must not reach the card.
bool PlanesHold(const std::vector<Plane>& planes, const std::array<uint32_t, 2>& size) {
  bool holds = true;
  const auto wrong = [&](const Plane& plane, const char* what) {
    Fault(std::string(plane.name) + what);
    holds = false;
  };
  for (const Plane& plane : planes) {
    auto* resource = static_cast<ID3D12Resource*>(plane.resource.resource);
    if (resource == nullptr) {
      wrong(plane, " is null");
      continue;
    }
    const D3D12_RESOURCE_DESC desc = resource->GetDesc();
    if (desc.Width != size[0] || desc.Height != size[1] || plane.resource.description.width != size[0] || plane.resource.description.height != size[1]) wrong(plane, " has another size");
    if (desc.Format != plane.format || plane.resource.description.format != ffxApiGetSurfaceFormatDX12(plane.format)) wrong(plane, " has another format");
    const uint32_t declared = (plane.written ? FFX_API_RESOURCE_STATE_UNORDERED_ACCESS : FFX_API_RESOURCE_STATE_PIXEL_COMPUTE_READ);
    const D3D12_RESOURCE_STATES real = (plane.written ? D3D12_RESOURCE_STATE_UNORDERED_ACCESS
                                                      : D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    if (plane.resource.state != declared) wrong(plane, " is declared in another state");
    const auto found = tracked.find(resource);
    if (state.plan.host == 0 && (found == tracked.end() || found->second != real)) wrong(plane, " is in another state");
    if (broken.contains(resource)) wrong(plane, " is used after an error");
  }
  return holds;
}

ffxReturnCode_t Dispatch(Context* context, const ffxApiHeader* head) {
  EndAt(MockEnd::DISPATCH, ++state.dispatches);
  if (context->inside.fetch_add(1) != 0) Fault("two calls at once on one context");
  const struct Leave {
    Context* context;
    ~Leave() { --context->inside; }
  } leave{context};
  const std::scoped_lock guard(lock);
  ++context->dispatches;
  if (context->desc->header.type != FFX_API_CREATE_CONTEXT_DESC_TYPE_DENOISER || context->desc->maxRenderSize.width != context->size[0]) Fault("the create descs are gone");
  const auto* desc = reinterpret_cast<const ffxDispatchDescDenoiser*>(head);
  if (head->type != FFX_API_DISPATCH_DESC_TYPE_DENOISER) {
    Fault("the chain does not start with the dispatch");
    state.stop = true;
    return FFX_API_RETURN_OK;
  }
  MockDispatch words = {
      .context = context->number,
      .size = {desc->renderSize.width, desc->renderSize.height},
      .motion_scale = {desc->motionVectorScale.x, desc->motionVectorScale.y, desc->motionVectorScale.z},
      .jitter = {desc->jitterOffsets.x, desc->jitterOffsets.y},
      .camera_delta = {desc->cameraPositionDelta.x, desc->cameraPositionDelta.y, desc->cameraPositionDelta.z},
      .bounds = {desc->linearDepthBounds.min, desc->linearDepthBounds.max},
      .frame_index = desc->frameIndex,
      .flags = desc->flags,
  };
  static_assert(sizeof(desc->view) == sizeof(words.view));
  std::memcpy(words.view.data(), &desc->view, sizeof(desc->view));
  std::memcpy(words.projection.data(), &desc->projection, sizeof(desc->projection));
  // The view: a rigid turn and a step, row vectors (H view). Mirrored or not: the determinant's sign, for the test.
  {
    const std::array<float, 16>& m = words.view;
    const auto dot = [&](size_t a, size_t b) { return (m[a] * m[b]) + (m[a + 1] * m[b + 1]) + (m[a + 2] * m[b + 2]); };
    bool rigid = m[3] == 0.f && m[7] == 0.f && m[11] == 0.f && m[15] == 1.f;
    for (size_t a = 0; a < 12; a += 4) {
      for (size_t b = a; b < 12; b += 4) rigid = rigid && std::abs(dot(a, b) - (a == b ? 1.f : 0.f)) < 1e-3f;
    }
    if (!rigid) Fault("the view is no turn and step");
    words.determinant = (m[0] * ((m[5] * m[10]) - (m[6] * m[9]))) - (m[1] * ((m[4] * m[10]) - (m[6] * m[8]))) + (m[2] * ((m[4] * m[9]) - (m[5] * m[8])));
  }

  std::vector<Plane> planes = {
      {"the depth", desc->linearDepth, DXGI_FORMAT_R32_FLOAT, false},
      {"the motion", desc->motionVectors, DXGI_FORMAT_R16G16B16A16_FLOAT, false},
      {"the normals", desc->normals, DXGI_FORMAT_R10G10B10A2_UNORM, false},
      {"the specular albedo", desc->specularAlbedo, DXGI_FORMAT_R10G10B10A2_UNORM, false},
      {"the diffuse albedo", desc->diffuseAlbedo, DXGI_FORMAT_R10G10B10A2_UNORM, false},
  };
  std::array<FfxApiDenoiserSignal, 2> signals = {};
  std::array<uint32_t, 2> kinds = {};
  std::array<DXGI_FORMAT, 2> formats_in = {};
  std::array<DXGI_FORMAT, 2> formats_out = {};
  bool runs = true;
  uint32_t length = 0;
  for (const ffxApiHeader* at = head->pNext; at != nullptr && ++length < 16; at = at->pNext) {
    uint32_t signal = 0;
    const FfxApiDenoiserSignal* planes_of = nullptr;
    switch (at->type) {
      case FFX_API_DISPATCH_DESC_TYPE_DENOISER_AMBIENT_OCCLUSION:
        signal = FFX_DENOISER_SIGNAL_AMBIENT_OCCLUSION;
        planes_of = &reinterpret_cast<const ffxDispatchDescDenoiserAmbientOcclusion*>(at)->signal;
        break;
      case FFX_API_DISPATCH_DESC_TYPE_DENOISER_DIRECT_DIFFUSE:
        signal = FFX_DENOISER_SIGNAL_DIRECT_DIFFUSE;
        planes_of = &reinterpret_cast<const ffxDispatchDescDenoiserDirectDiffuse*>(at)->signal;
        break;
      case FFX_API_DISPATCH_DESC_TYPE_DENOISER_DIRECT_SPECULAR:
        signal = FFX_DENOISER_SIGNAL_DIRECT_SPECULAR;
        planes_of = &reinterpret_cast<const ffxDispatchDescDenoiserDirectSpecular*>(at)->signal;
        break;
      case FFX_API_DISPATCH_DESC_TYPE_DENOISER_DOMINANT_LIGHT: {
        const auto* sun = reinterpret_cast<const ffxDispatchDescDenoiserDominantLight*>(at);
        signal = FFX_DENOISER_SIGNAL_DOMINANT_LIGHT_VISIBILITY;
        planes_of = &sun->signal;
        words.sun = true;
        words.sun_direction = {sun->direction.x, sun->direction.y, sun->direction.z};
        words.sun_emission = {sun->emission.x, sun->emission.y, sun->emission.z};
        words.sun_radius = sun->angularRadius;
        break;
      }
      case FFX_API_DISPATCH_DESC_TYPE_DENOISER_INDIRECT_DIFFUSE:
        signal = FFX_DENOISER_SIGNAL_INDIRECT_DIFFUSE;
        planes_of = &reinterpret_cast<const ffxDispatchDescDenoiserIndirectDiffuse*>(at)->signal;
        break;
      case FFX_API_DISPATCH_DESC_TYPE_DENOISER_INDIRECT_SPECULAR:
        signal = FFX_DENOISER_SIGNAL_INDIRECT_SPECULAR;
        planes_of = &reinterpret_cast<const ffxDispatchDescDenoiserIndirectSpecular*>(at)->signal;
        break;
      case FFX_API_DISPATCH_DESC_TYPE_DENOISER_SPECULAR_OCCLUSION:
        signal = FFX_DENOISER_SIGNAL_SPECULAR_OCCLUSION;
        planes_of = &reinterpret_cast<const ffxDispatchDescDenoiserSpecularOcclusion*>(at)->signal;
        break;
      default:
        Fault("an unknown desc in the chain");
        runs = false;
        continue;
    }
    if ((words.signals & signal) != 0) {
      Fault("a signal twice in the chain");
      runs = false;
    }
    words.signals |= signal;
    const bool checkered = (context->checkerboard & signal) != 0;
    if (!checkered && planes_of->checkerboardOrigin != 0) Fault("a checkerboard origin without a checkerboard");
    if (checkered && planes_of->checkerboardOrigin != (desc->frameIndex & 1u)) Fault("a checkerboard origin is not the frame's");
    const bool share = (signal & (FFX_DENOISER_SIGNAL_AMBIENT_OCCLUSION | FFX_DENOISER_SIGNAL_SPECULAR_OCCLUSION)) != 0;
    const bool sun = signal == FFX_DENOISER_SIGNAL_DOMINANT_LIGHT_VISIBILITY;
    const size_t part = ((share || signal == FFX_DENOISER_SIGNAL_DIRECT_SPECULAR) ? 1 : 0);
    signals[part] = *planes_of;
    kinds[part] = (sun ? 1u : share ? 2u : 3u);
    formats_out[part] = ((sun || share) ? DXGI_FORMAT_R8_UNORM : DXGI_FORMAT_R16G16B16A16_FLOAT);
    formats_in[part] = (sun ? DXGI_FORMAT_R16_FLOAT : formats_out[part]);
    planes.push_back({(sun ? "the sun's input" : "a signal's input"), planes_of->input, formats_in[part], false});
    planes.push_back({(sun ? "the sun's output" : "a signal's output"), planes_of->output, formats_out[part], true});
  }
  const auto finite = [](const auto& values) { return std::ranges::all_of(values, [](float value) { return std::isfinite(value); }); };
  if (!finite(words.motion_scale) || !finite(words.jitter) || !finite(words.camera_delta) || !finite(words.view) || !finite(words.projection) || !finite(words.bounds)
      || !finite(words.sun_direction) || !finite(words.sun_emission) || !std::isfinite(words.sun_radius)) {
    Fault("a word is not finite");
  }
  if (words.sun) {
    const std::array<float, 3>& d = words.sun_direction;
    if (std::abs((d[0] * d[0]) + (d[1] * d[1]) + (d[2] * d[2]) - 1.f) > 1e-3f) Fault("the sun's direction is not of length 1");
    if (words.sun_radius < 0.f || words.sun_radius > 0.1f) Fault("the sun's radius is no small angle");
  }
  if (words.signals != context->signals) {
    Fault("the chain's signals are not the context's");
    runs = false;
  }
  if (words.size != context->size) {
    Fault("the render size is not the context's");
    runs = false;
  }
  if (context->dispatches > 1 && desc->frameIndex != context->last_index + 1 && (desc->flags & FFX_DENOISER_DISPATCH_RESET) == 0) Fault("the frame index does not go up by one");
  context->last_index = desc->frameIndex;
  state.last = words;
  runs = PlanesHold(planes, context->size) && runs;
  if (!runs) {
    state.stop = true;
    return FFX_API_RETURN_OK;
  }
  if (message != nullptr) message(FFX_API_MESSAGE_TYPE_WARNING, (L"long:" + std::wstring(1500, L'x')).c_str());  // longer than the helper keeps
  const bool planned = state.plan.dispatch_context == static_cast<int32_t>(context->number);
  auto* list = static_cast<ID3D12GraphicsCommandList*>(desc->commandList);
  ID3D12DescriptorHeap* heaps[] = {context->heap.Get()};
  if (planned && state.plan.dispatch_at == static_cast<int32_t>(context->dispatches)) {
    for (const Plane& plane : planes) {
      auto* resource = static_cast<ID3D12Resource*>(plane.resource.resource);
      broken[resource] = resource;
    }
    // It gives up half way: its own bindings stay, and one input is left in another state.
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(context->root.Get());
    list->SetPipelineState(context->pipeline.Get());
    const D3D12_RESOURCE_BARRIER turned = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                           .Transition = {.pResource = static_cast<ID3D12Resource*>(planes[0].resource.resource),
                                                          .StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE,
                                                          .StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE}};
    list->ResourceBarrier(1, &turned);
    if (state.plan.dispatch_code == MOCK_THROWS) throw 1;
    return static_cast<ffxReturnCode_t>(state.plan.dispatch_code);
  }

  const UINT frame = context->dispatches % FRAMES;
  ReadCounts(context, frame);
  const UINT step = context->device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
  const auto at = [&](UINT index) { return D3D12_CPU_DESCRIPTOR_HANDLE{context->heap->GetCPUDescriptorHandleForHeapStart().ptr + (SIZE_T{(frame * VIEWS) + index} * step)}; };
  const std::array<std::pair<void*, DXGI_FORMAT>, 7> read = {{{planes[0].resource.resource, planes[0].format},
                                                             {planes[1].resource.resource, planes[1].format},
                                                             {planes[2].resource.resource, planes[2].format},
                                                             {planes[3].resource.resource, planes[3].format},
                                                             {planes[4].resource.resource, planes[4].format},
                                                             {signals[0].input.resource, formats_in[0]},
                                                             {signals[1].input.resource, formats_in[1]}}};
  for (UINT index = 0; index < read.size(); ++index) {
    const D3D12_SHADER_RESOURCE_VIEW_DESC view = {.Format = (read[index].first != nullptr ? read[index].second : DXGI_FORMAT_R32_FLOAT), .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                  .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = 1}};
    context->device->CreateShaderResourceView(static_cast<ID3D12Resource*>(read[index].first), &view, at(index));
  }
  for (UINT part = 0; part < 2; ++part) {
    const D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.Format = (kinds[part] != 0 ? formats_out[part] : DXGI_FORMAT_R32_FLOAT), .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
    context->device->CreateUnorderedAccessView(static_cast<ID3D12Resource*>(signals[part].output.resource), nullptr, &view, at(7 + part));
  }
  const D3D12_UNORDERED_ACCESS_VIEW_DESC counts = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D12_UAV_DIMENSION_BUFFER,
                                                   .Buffer = {.NumElements = COUNTS, .Flags = D3D12_BUFFER_UAV_FLAG_RAW}};
  context->device->CreateUnorderedAccessView(context->counts[frame].Get(), nullptr, &counts, at(9));
  const D3D12_UNORDERED_ACCESS_VIEW_DESC kept = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D12_UAV_DIMENSION_BUFFER,
                                                 .Buffer = {.NumElements = context->size[0] * context->size[1] * 8, .Flags = D3D12_BUFFER_UAV_FLAG_RAW}};
  context->device->CreateUnorderedAccessView(context->kept.Get(), nullptr, &kept, at(10));
  // Its own heap, root signature and pipeline stay bound, as AMD's do.
  list->SetDescriptorHeaps(1, heaps);
  list->SetComputeRootSignature(context->root.Get());
  const bool shown = state.plan.picture_context == 0 || state.plan.picture_context == static_cast<int32_t>(context->number);
  const bool again = shown && state.plan.picture == static_cast<int32_t>(MockPicture::LAST_AGAIN);
  const uint32_t keep = (!again ? 0u : context->keeps ? 2u : 1u);
  context->keeps = again;
  const uint32_t checkered = ((context->checkerboard & FFX_DENOISER_SIGNAL_AMBIENT_OCCLUSION) != 0 ? 2u : 0u);
  const std::array<uint32_t, 9> constants = {context->size[0], context->size[1], (shown ? static_cast<uint32_t>(state.plan.picture) : 0u), kinds[0], kinds[1],
                                             static_cast<uint32_t>(state.plan.still), std::bit_cast<uint32_t>(words.projection[11] < 0.f ? -1.f : 1.f), keep, checkered};
  list->SetComputeRoot32BitConstants(0, static_cast<UINT>(constants.size()), constants.data(), 0);
  list->SetComputeRootDescriptorTable(1, {context->heap->GetGPUDescriptorHandleForHeapStart().ptr + (UINT64{frame} * VIEWS * step)});
  list->SetPipelineState(context->pipeline.Get());
  list->Dispatch((context->size[0] + 7) / 8, (context->size[1] + 7) / 8, 1);
  const D3D12_RESOURCE_BARRIER written = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV, .UAV = {.pResource = context->kept.Get()}};
  list->ResourceBarrier(1, &written);
  D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                    .Transition = {.pResource = context->counts[frame].Get(), .StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS, .StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE}};
  list->ResourceBarrier(1, &barrier);
  list->CopyResource(context->readback[frame].Get(), context->counts[frame].Get());
  context->pending[frame] = !state.held;
  context->last_value = state.value;
  if (planned && state.plan.close_at == static_cast<int32_t>(context->dispatches)) {
    list->Close();
    context->pending[frame] = false;  // it never runs
  }
  return FFX_API_RETURN_OK;
}

}  // namespace

extern "C" {

__declspec(dllexport) int RenodxMockLoader() { return 1; }
__declspec(dllexport) MockState* RenodxMockState() { return &state; }
__declspec(dllexport) void RenodxMockTrack(ID3D12Resource* resource, D3D12_RESOURCE_STATES is) {
  const std::scoped_lock guard(lock);
  tracked[resource] = is;
}
__declspec(dllexport) void RenodxMockForget() {
  const std::scoped_lock guard(lock);
  tracked.clear();
  broken.clear();
  message = nullptr;  // the next library gives its own
}

ffxReturnCode_t ffxCreateContext(ffxContext* context, ffxCreateContextDescHeader* desc, const ffxAllocationCallbacks* callbacks) {
  if (!IsDenoiser(desc->type)) return RealLoader().CreateContext(context, desc, callbacks);
  if (*context != nullptr) Fault("a create gets a context that is not empty");
  *context = nullptr;
  names = {};
  if (creating.fetch_add(1) != 0) Fault("two creates at once");
  const struct Leave {
    ~Leave() { --creating; }
  } leave;
  const uint32_t number = ++state.creates;
  EndAt(MockEnd::CREATE, number);
  if (state.plan.create_ms != 0) Sleep(static_cast<DWORD>(state.plan.create_ms));
  auto* create = reinterpret_cast<ffxCreateContextDescDenoiser*>(desc);
  if (desc->type != FFX_API_CREATE_CONTEXT_DESC_TYPE_DENOISER) Fault("the create chain does not start with the denoiser");
  if (create->version != FFX_DENOISER_VERSION) Fault("another header version");
  if ((create->checkerboardSignalFlags & ~create->signalFlags) != 0) Fault("a checkerboard of a signal the context has not");
  if ((create->checkerboardSignalFlags & ~static_cast<uint32_t>(FFX_DENOISER_SIGNAL_AMBIENT_OCCLUSION)) != 0) Fault("a checkerboard the helper does not trace");
  if (create->signalFlags == 0) Fault("a context without signals");
  state.create_flags = create->flags;
  ID3D12Device* device = nullptr;
  bool pinned = false;
  for (const ffxApiHeader* at = desc->pNext; at != nullptr; at = at->pNext) {
    if (at->type == FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12) {
      if (device != nullptr) Fault("two backends");
      device = reinterpret_cast<const ffxCreateBackendDX12Desc*>(at)->device;
    } else if (at->type == FFX_API_DESC_TYPE_OVERRIDE_VERSION) {
      pinned = true;
      if (reinterpret_cast<const ffxOverrideVersion*>(at)->versionId != KIT_VERSION) Fault("a version the query did not name");
    } else {
      Fault("an unknown desc in the create chain");
    }
  }
  if (device == nullptr) {
    Fault("no backend");
    return FFX_API_RETURN_ERROR_PARAMETER;
  }
  if (message != nullptr) {
    message(FFX_API_MESSAGE_TYPE_WARNING, L"mock: a create");
    message(FFX_API_MESSAGE_TYPE_WARNING, L"mock: a create");
  }
  int32_t refusal = 0;
  const bool planned = state.plan.create_at == -1 || state.plan.create_at == static_cast<int32_t>(number);
  if (planned) refusal = state.plan.create_code;
  if (state.plan.default_code != 0 && !pinned) refusal = state.plan.default_code;
  if (refusal != 0) {
    if (refusal == MOCK_THROWS) throw 1;
    *context = &state;  // what it had begun: nobody may use it or hand it in again
    return static_cast<ffxReturnCode_t>(refusal);
  }
  if (planned) return FFX_API_RETURN_OK;
  auto made = std::make_unique<Context>();
  made->desc = create;
  made->size = {create->maxRenderSize.width, create->maxRenderSize.height};
  made->signals = create->signalFlags;
  made->checkerboard = create->checkerboardSignalFlags;
  made->device = device;
  if (!Build(made.get())) return FFX_API_RETURN_ERROR_RUNTIME_ERROR;
  const std::scoped_lock guard(lock);
  made->number = ++state.made;
  contexts.insert(made.get());
  *context = made.release();
  return FFX_API_RETURN_OK;
}

ffxReturnCode_t ffxDestroyContext(ffxContext* context, const ffxAllocationCallbacks* callbacks) {
  auto* mine = static_cast<Context*>(*context);
  {
    const std::scoped_lock guard(lock);
    if (contexts.erase(mine) == 0) return RealLoader().DestroyContext(context, callbacks);
    EndAt(MockEnd::DESTROY, ++state.destroyed);
    if (mine->inside != 0) Fault("destroyed inside a call");
    if (mine->desc->header.type != FFX_API_CREATE_CONTEXT_DESC_TYPE_DENOISER) Fault("the create descs are gone");
    if (state.fence != nullptr && state.fence->GetCompletedValue() < mine->last_value) Fault("destroyed before the card was done with it");
    for (UINT frame = 0; frame < FRAMES; ++frame) ReadCounts(mine, frame);
  }
  delete mine;
  *context = nullptr;
  return FFX_API_RETURN_OK;
}

ffxReturnCode_t ffxConfigure(ffxContext* context, const ffxConfigureDescHeader* desc) {
  if (desc->type == FFX_API_CONFIGURE_DESC_TYPE_GLOBALDEBUG) {
    const auto* debug = reinterpret_cast<const ffxConfigureDescGlobalDebug*>(desc);
    if (!IsDenoiser(debug->effectId)) return RealLoader().Configure(context, desc);
    if (context != nullptr) Fault("the global configuration has a context");
    message = debug->fpMessage;
    return static_cast<ffxReturnCode_t>(state.plan.configure_code);
  }
  if (!IsDenoiser(desc->type)) return RealLoader().Configure(context, desc);
  Fault("a setting nobody asked for");
  return FFX_API_RETURN_OK;
}

ffxReturnCode_t ffxQuery(ffxContext* context, ffxQueryDescHeader* desc) {
  names = {};
  if (desc->type == FFX_API_QUERY_DESC_TYPE_GET_VERSIONS) {
    const auto* versions = reinterpret_cast<const ffxQueryDescGetVersions*>(desc);
    if (!IsDenoiser(versions->createDescType)) return RealLoader().Query(context, desc);
    EndAt(MockEnd::QUERY, ++state.queries);
    if (state.plan.query_code != 0) return static_cast<ffxReturnCode_t>(state.plan.query_code);
    if (context != nullptr) Fault("the version query has a context");
    if (versions->device == nullptr) Fault("the version query has no device");
    const auto count = static_cast<uint64_t>(state.plan.versions);
    if (count == 0 && message != nullptr) message(FFX_API_MESSAGE_TYPE_ERROR, L"mock: why this card has none");
    if (versions->versionIds == nullptr && versions->versionNames == nullptr) {
      *versions->outputCount = count;
      return FFX_API_RETURN_OK;
    }
    const uint64_t given = std::min(count, *versions->outputCount);
    strcpy_s(names[0].data(), names[0].size(), (count == 2 ? "1.3.0 *" : "1.2.1"));
    strcpy_s(names[1].data(), names[1].size(), "1.2.1");
    for (uint64_t index = 0; index < given; ++index) {
      if (versions->versionIds != nullptr) versions->versionIds[index] = ((count == 2 && index == 0) ? DRIVER_VERSION : KIT_VERSION);
      if (versions->versionNames != nullptr) versions->versionNames[index] = names[index].data();
    }
    *versions->outputCount = given;
    return FFX_API_RETURN_OK;
  }
  if (context != nullptr) {
    const std::scoped_lock guard(lock);
    if (!contexts.contains(static_cast<Context*>(*context))) return RealLoader().Query(context, desc);
  }
  if (desc->type == FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION) {
    auto* provider = reinterpret_cast<ffxQueryGetProviderVersion*>(desc);
    strcpy_s(names[0].data(), names[0].size(), "mock 1.2.1");
    provider->versionId = KIT_VERSION;
    provider->versionName = names[0].data();
    return FFX_API_RETURN_OK;
  }
  if (desc->type == FFX_API_QUERY_DESC_TYPE_DENOISER_GPU_MEMORY_USAGE) {
    if (state.plan.memory_code != 0) return static_cast<ffxReturnCode_t>(state.plan.memory_code);
    reinterpret_cast<ffxQueryDescDenoiserGetGPUMemoryUsage*>(desc)->gpuMemoryUsage->totalUsageInBytes = static_cast<uint64_t>(state.plan.memory_mb) << 20;
    return FFX_API_RETURN_OK;
  }
  if (desc->type == FFX_API_QUERY_DESC_TYPE_DENOISER_GET_DEFAULT_KEYVALUE) {
    if (state.plan.memory_code != 0) return static_cast<ffxReturnCode_t>(state.plan.memory_code);
    const auto* question = reinterpret_cast<const ffxQueryDescDenoiserGetDefaultKeyValue*>(desc);
    if (context == nullptr || question->count != 1 || question->data == nullptr || question->key < FFX_API_CONFIGURE_DENOISER_KEY_CROSS_BILATERAL_NORMAL_STRENGTH
        || question->key > FFX_API_CONFIGURE_DENOISER_KEY_DISOCCLUSION_THRESHOLD) {
      Fault("a default value's query is wrong");
      return FFX_API_RETURN_ERROR_PARAMETER;
    }
    *static_cast<float*>(question->data) = static_cast<float>(question->key) + 0.5f;  // made up: only that it reaches the log
    return FFX_API_RETURN_OK;
  }
  if (!IsDenoiser(desc->type)) return RealLoader().Query(context, desc);
  return FFX_API_RETURN_ERROR_UNKNOWN_DESCTYPE;
}

#if !defined(MOCK_WITHOUT_DISPATCH)
ffxReturnCode_t ffxDispatch(ffxContext* context, const ffxDispatchDescHeader* desc) {
  auto* mine = static_cast<Context*>(*context);
  if (mine == nullptr) {
    Fault("a dispatch without a context");
    return FFX_API_RETURN_ERROR_PARAMETER;
  }
  {
    const std::scoped_lock guard(lock);
    if (!contexts.contains(mine)) return RealLoader().Dispatch(context, desc);
  }
  return Dispatch(mine, desc);
}
#endif

BOOL WINAPI DllMain(HINSTANCE /*module*/, DWORD reason, void* /*reserved*/) {
  if (reason == DLL_PROCESS_DETACH && state.plan.host != 0) {
    if (FILE* file = nullptr; fopen_s(&file, "mock_end.txt", "w") == 0) {
      std::fprintf(file, "creates %u made %u destroyed %u dispatches %u stop %d\n", state.creates, state.made, state.destroyed, state.dispatches, state.stop ? 1 : 0);
      for (const MockFault& fault : state.faults) {
        if (fault.count != 0) std::fprintf(file, "fault x%u: %s\n", fault.count, fault.text.data());
      }
      std::fclose(file);
    }
  }
  if (reason != DLL_PROCESS_ATTACH) return TRUE;
  std::array<char, 1024> text = {};
  GetEnvironmentVariableA("RENODX_RRG_MOCK", text.data(), static_cast<DWORD>(text.size()));
  MockPlan& plan = state.plan;
  const std::pair<const char*, int32_t*> words[] = {{"versions", &plan.versions}, {"create_at", &plan.create_at}, {"create_code", &plan.create_code}, {"create_ms", &plan.create_ms}, {"memory_mb", &plan.memory_mb},
                                                    {"end_in", &plan.end_in}, {"end_at", &plan.end_at}, {"host", &plan.host}, {"picture", &plan.picture}, {"picture_context", &plan.picture_context},
                                                    {"dispatch_context", &plan.dispatch_context}, {"dispatch_at", &plan.dispatch_at}, {"dispatch_code", &plan.dispatch_code}};
  char* rest = nullptr;
  for (char* word = strtok_s(text.data(), " ", &rest); word != nullptr; word = strtok_s(nullptr, " ", &rest)) {
    char* value = std::strchr(word, '=');
    if (value == nullptr) continue;
    *value = '\0';
    for (const auto& [name, target] : words) {
      if (std::strcmp(name, word) == 0) *target = std::atoi(value + 1);
    }
  }
  EndAt(MockEnd::LOAD, static_cast<uint32_t>(plan.end_at));
  return TRUE;
}

}  // extern "C"
