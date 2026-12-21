/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The paths' environment map (R-2383): the helper's own rt_env_bake.hlsl and rt_env.hlsli on the GPU, at the helper's sizes
// (a 1024 cube with 8 MIPs, a 1024 importance map), over 7 made ambient cubes, the 3 distinct ones of the day1 / night1 /
// sea1 recordings and a Warhammer III one.
// E-1: a plane under the map gets the game's OpenSky(n) within 1 %, 1,000 normals. Most cubes have no such map: a
//   cosine lobe leaves nothing of the odd degrees from 3 on, so no map, not even a signed one, comes below OpenSky's own part
//   there, |Int T Y| / Int T |Y|, printed as the floor. S5 has one that the fit misses: its exact map is below 0 in places,
//   the window takes that away, and a map of higher degrees above 0 would come within 0.31 % (a minimax solver's, offline).
//   S6's exact map is above 0: E-1 must hold on it. Exit 3: only E-1 failed, on cubes of these two kinds alone.
// E-1b: the plane gets the fit's closed form (OpenSky's part up to degree 2, by the test's own quadrature, windowed) within
//   1 % of the channel's mean; the window is off where that map is above 0, else its lowest light is 0 to 2 % of the mean.
//   E-1c, printed only: the plane's light times OpenSky / the closed form, a receiver's term on top of the map.
// E-2: the map's mean from 4,096 stratified draws by importance and by uniform directions, within 0.5 % per channel; the
//   luminance's variance at 1 sample lower by importance (not judged for one colour: both 0).
// E-3: the density's integral 1 within 0.1 %; the draws in 6 x 8 x 8 direction bins against it, the cubes' chi-squares
//   summed per seed, p > 0.01 for seeds 1, 2, 3; a draw's density equals the one asked for its direction (99.9 %).
// E-4: each MIP's energy (exact solid angles) within 0.1 % of MIP 0's.
// E-5: a cube of one colour: every texel of every MIP that colour's bits (its nearest half), the importance one value.
// E-6: an unchanged cube skips the bake (the predicate), a changed one runs it.
// Not among the mutants: the MIPs' plain mean instead of the solid angles', 0.06 % off at most here, inside E-4's bar.
// Mutants, one line of the shaders changed each, must fail their bar.
// tests.exe <repository> <folder of dxcompiler.dll and dxil.dll>
#include <windows.h>
#include <d3d12.h>
#include <dxcapi.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <numbers>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "../tw_device.hpp"

using Microsoft::WRL::ComPtr;

namespace {

constexpr uint32_t CUBE = 1024;    // RTXPT's side for a sky made in the shader [NV: EnvMapBaker.cpp:399]
constexpr uint32_t CUBE_MIPS = 8;  // down to 8 x 8 [NV: EnvMapBaker.cpp:310]
constexpr uint32_t IMPORTANCE = 1024;
constexpr uint32_t IMPORTANCE_MIPS = 11;
constexpr uint32_t PLANE_DIRECTIONS = 1u << 16;
constexpr uint32_t PDF_DIRECTIONS = 1u << 22;
constexpr uint32_t DRAWS = 1u << 18;
constexpr uint32_t MEAN_DRAWS = 4096;
constexpr uint32_t BIN_SIDE = 8;
constexpr uint32_t BINS = 6 * BIN_SIDE * BIN_SIDE;
constexpr float SCALE = 1.44f;
constexpr uint32_t DESCRIPTORS = 11;  // t0, t2, t21, t22, u0-u6

using Vector = std::array<double, 3>;
using Colour = std::array<float, 3>;

struct Cube {
  const char* name;
  std::array<Colour, 6> sides;  // +x, -x, +y, -y, +z, -z
  bool stretched = true;        // texel 6's w: OpenSky's 4x on y
  bool missed = false;  // a map within 1 % exists, the fit gives another
};

const std::array<Cube, 11> CUBES = {{
    {.name = "S0 one colour (halves)", .sides = {{{0.75f, 1.5f, 3.25f}, {0.75f, 1.5f, 3.25f}, {0.75f, 1.5f, 3.25f}, {0.75f, 1.5f, 3.25f}, {0.75f, 1.5f, 3.25f}, {0.75f, 1.5f, 3.25f}}}},
    {.name = "S1 one colour", .sides = {{{0.7f, 1.3f, 2.9f}, {0.7f, 1.3f, 2.9f}, {0.7f, 1.3f, 2.9f}, {0.7f, 1.3f, 2.9f}, {0.7f, 1.3f, 2.9f}, {0.7f, 1.3f, 2.9f}}}},
    {.name = "S2 blue over brown", .sides = {{{0.5f, 0.9f, 1.6f}, {0.5f, 0.9f, 1.6f}, {1.f, 2.f, 4.f}, {0.2f, 0.15f, 0.1f}, {0.5f, 0.9f, 1.6f}, {0.5f, 0.9f, 1.6f}}}},
    {.name = "S3 one bright side", .sides = {{{4.f, 3.f, 2.f}, {0.3f, 0.3f, 0.3f}, {0.3f, 0.3f, 0.3f}, {0.3f, 0.3f, 0.3f}, {0.3f, 0.3f, 0.3f}, {0.3f, 0.3f, 0.3f}}}},
    {.name = "S4 only the top", .sides = {{{}, {}, {2.f, 3.f, 5.f}, {}, {}, {}}}},
    {.name = "S5 equal pairs, no 4x", .sides = {{{1.f, 1.2f, 1.5f}, {1.f, 1.2f, 1.5f}, {1.4f, 1.8f, 2.6f}, {1.4f, 1.8f, 2.6f}, {0.9f, 1.f, 1.2f}, {0.9f, 1.f, 1.2f}}}, .stretched = false, .missed = true},
    {.name = "S6 near pairs, no 4x", .sides = {{{1.f, 1.1f, 1.2f}, {1.f, 1.1f, 1.2f}, {1.2f, 1.3f, 1.5f}, {1.2f, 1.3f, 1.5f}, {0.9f, 1.f, 1.1f}, {0.9f, 1.f, 1.1f}}}, .stretched = false},
    {.name = "day1",
     .sides = {{{2.07259202f, 2.72962141f, 3.90284348f}, {0.715525508f, 1.51283288f, 3.38623786f}, {1.78072095f, 3.19075537f, 6.37649298f},
                {1.64380097f, 1.99736691f, 3.00157118f}, {2.47167373f, 3.19075537f, 4.57592058f}, {0.803382993f, 1.51283288f, 3.38623786f}}}},
    {.name = "night1",
     .sides = {{{0.0183568373f, 0.113147244f, 0.302028179f}, {0.0843458772f, 0.25140965f, 0.329249382f}, {0.113147244f, 0.14661482f, 0.302028179f},
                {0.0716555119f, 0.0981725156f, 0.113147244f}, {0.227990538f, 0.357749164f, 0.556306243f}, {0.357749164f, 0.484819651f, 0.673664808f}}}},
    {.name = "sea1",
     .sides = {{{1.24938297f, 2.65296006f, 4.08957958f}, {1.81052768f, 4.08957958f, 8.47760963f}, {1.87992179f, 4.41778469f, 7.70094156f},
                {2.73829269f, 4.5302825f, 8.47760963f}, {2.82507896f, 5.2377367f, 8.16202545f}, {2.56911969f, 5.61255884f, 8.63781166f}}}},
    {.name = "wh3 forest",
     .sides = {{{0.842020452f, 1.11528826f, 1.70806956f}, {0.142266318f, 0.318722725f, 0.660016835f}, {0.480104566f, 0.941109419f, 2.02065897f},
                {0.113108993f, 0.110311747f, 0.0286051743f}, {0.301111698f, 0.507900715f, 0.885145485f}, {0.165051371f, 0.335167825f, 0.702948034f}}},
     .stretched = false},
}};

// The bake's record, as the shader has it.
struct Fit {
  std::array<uint32_t, 4> changed;
  std::array<float, 4> base;  // w: the window's share
  std::array<std::array<float, 4>, 3> linear;
  std::array<std::array<float, 4>, 3> quadratic;
  std::array<std::array<float, 4>, 6> cube;
};

struct Drawn {
  Colour direction;
  float pdf;
  Colour light;
  float asked_pdf;
};

struct Shaders {
  std::array<ComPtr<ID3D12PipelineState>, 5> bake;  // the fit, the base, the MIP, the importance, its MIP
  ComPtr<ID3D12PipelineState> read;
  ComPtr<ID3D12PipelineState> draw;
};

// What the bars judge of one cube.
struct Result {
  double plane = 0.0;        // E-1, the largest relative error
  double plane_mean = 0.0;   // the same, the mean one
  double plane_floor = 0.0;  // below which no map can come
  double closed = 0.0;       // E-1b
  double receiver = 0.0;     // E-1c
  double share = 1.0;
  double lowest = 0.0;       // the map's lowest light over its mean, unclamped
  double unwindowed = 0.0;   // the same without the window
  double mean_apart = 0.0;   // E-2
  double variance_ratio = 0.0;
  double density = 0.0;      // E-3's integral
  std::array<double, 3> chi_squared = {};
  std::array<int, 3> freedom = {};
  double same_density = 0.0;
  double energy = 0.0;  // E-4
  uint64_t off_colour = 0;  // E-5: the cube's texels
  uint64_t off_importance = 0;
};

double Dot(const Vector& a, const Vector& b) {
  return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

double Luminance(const Colour& light) {
  return 0.2126 * light[0] + 0.7152 * light[1] + 0.0722 * light[2];
}

// probe.hlsl's.
Vector EvenDirection(uint32_t index, uint32_t count) {
  const double height = 1.0 - (2.0 * index + 1.0) / count;
  const double turn = static_cast<double>(index * 2654435769u) * (2.0 * std::numbers::pi / 4294967296.0);
  const double across = std::sqrt(1.0 - height * height);
  return {std::cos(turn) * across, std::sin(turn) * across, height};
}

// rt_path.hlsli's OpenSky, without the scale.
double OpenSky(const Cube& cube, const Vector& normal, int channel) {
  const double stretch = cube.stretched ? 4.0 : 1.0;
  const Vector squared = {normal[0] * normal[0], normal[1] * normal[1] * stretch * stretch, normal[2] * normal[2]};
  double light = 0.0;
  for (int axis = 0; axis < 3; ++axis) light += squared[axis] * cube.sides[axis * 2 + ((normal[axis] < 0.0) ? 1 : 0)][channel];
  return light / (squared[0] + squared[1] + squared[2]);
}

uint32_t Bin(const Vector& direction) {
  int axis = 0;
  for (int other = 1; other < 3; ++other) {
    if (std::abs(direction[other]) > std::abs(direction[axis])) axis = other;
  }
  const double reach = std::abs(direction[axis]);
  const auto place = [&](int other) {
    return std::min(static_cast<uint32_t>((direction[other % 3] / reach * 0.5 + 0.5) * BIN_SIDE), BIN_SIDE - 1);
  };
  return (axis * 2 + ((direction[axis] < 0.0) ? 1 : 0)) * BIN_SIDE * BIN_SIDE + place(axis + 1) * BIN_SIDE + place(axis + 2);
}

// The chance of a chi-square at least this large (Wilson & Hilferty 1931).
double ChiSquaredTail(double value, int freedom) {
  const double spread = 2.0 / (9.0 * freedom);
  return 0.5 * std::erfc((std::cbrt(value / freedom) - (1.0 - spread)) / std::sqrt(2.0 * spread));
}

std::string ReadText(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  return std::string(std::istreambuf_iterator<char>(file), {});
}

// The helper's rt_env.hlsli for an #include of it, as the test has it (a mutant's text).
class Includes : public IDxcIncludeHandler {
 public:
  Includes(IDxcUtils* utils, const std::string* environment) : utils_(utils), environment_(environment) {}
  HRESULT STDMETHODCALLTYPE LoadSource(LPCWSTR name, IDxcBlob** source) override {
    if (std::wstring_view(name).find(L"rt_env.hlsli") == std::wstring_view::npos) return E_FAIL;
    ComPtr<IDxcBlobEncoding> blob;
    const HRESULT made = utils_->CreateBlob(environment_->data(), static_cast<UINT32>(environment_->size()), DXC_CP_UTF8, &blob);
    *source = blob.Detach();
    return made;
  }
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** object) override {
    *object = (id == __uuidof(IDxcIncludeHandler) || id == __uuidof(IUnknown)) ? this : nullptr;
    return (*object != nullptr) ? S_OK : E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
  ULONG STDMETHODCALLTYPE Release() override { return 1; }

 private:
  IDxcUtils* utils_;
  const std::string* environment_;
};

}  // namespace

int main(int argc, char** argv) {
  if (argc < 3) {
    std::printf("usage: tests.exe <repository> <dxc folder>\n");
    return 2;
  }
  const std::string repository = argv[1];
  const std::string dxc_folder = argv[2];
#define CHECK(x)                                       \
  do {                                                 \
    if (!(x)) {                                        \
      std::printf("FAIL line %d: %s\n", __LINE__, #x); \
      return 1;                                        \
    }                                                  \
  } while (false)

  CHECK(LoadLibraryA((dxc_folder + "\\dxil.dll").c_str()) != nullptr);
  const HMODULE dxc_module = LoadLibraryA((dxc_folder + "\\dxcompiler.dll").c_str());
  CHECK(dxc_module != nullptr);
  const auto dxc_create = reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(dxc_module, "DxcCreateInstance"));
  CHECK(dxc_create != nullptr);
  ComPtr<IDxcUtils> utils;
  ComPtr<IDxcCompiler3> compiler;
  CHECK(SUCCEEDED(dxc_create(CLSID_DxcUtils, IID_PPV_ARGS(&utils))));
  CHECK(SUCCEEDED(dxc_create(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler))));

  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  CHECK(adapter != nullptr);
  ComPtr<ID3D12Device> device;
  CHECK(SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device))));
  ComPtr<ID3D12CommandQueue> queue;
  const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
  CHECK(SUCCEEDED(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue))));
  ComPtr<ID3D12CommandAllocator> allocator;
  CHECK(SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))));
  ComPtr<ID3D12GraphicsCommandList> list;
  CHECK(SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list))));
  ComPtr<ID3D12Fence> fence;
  CHECK(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))));

  const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = DESCRIPTORS * 64,
                                                .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
  ComPtr<ID3D12DescriptorHeap> heap;
  CHECK(SUCCEEDED(device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&heap))));
  const UINT increment = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
  uint32_t next_table = 0;

  uint64_t fence_value = 0;
  const auto execute = [&]() {
    list->Close();
    ID3D12CommandList* lists[] = {list.Get()};
    queue->ExecuteCommandLists(1, lists);
    queue->Signal(fence.Get(), ++fence_value);
    fence->SetEventOnCompletion(fence_value, nullptr);
    allocator->Reset();
    list->Reset(allocator.Get(), nullptr);
    next_table = 0;
    return device->GetDeviceRemovedReason() == S_OK;
  };
  const auto buffer = [&](uint64_t size, D3D12_HEAP_TYPE heap_type, D3D12_RESOURCE_STATES state, D3D12_RESOURCE_FLAGS flags) {
    const D3D12_HEAP_PROPERTIES properties = {.Type = heap_type};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = std::max<uint64_t>(size, 256), .Height = 1,
                                      .DepthOrArraySize = 1, .MipLevels = 1, .SampleDesc = {.Count = 1},
                                      .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR, .Flags = flags};
    ComPtr<ID3D12Resource> resource;
    device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&resource));
    return resource;
  };
  const auto texture = [&](uint32_t width, uint32_t height, uint16_t slices, uint16_t mips, DXGI_FORMAT format, D3D12_RESOURCE_STATES state) {
    const D3D12_HEAP_PROPERTIES properties = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = width, .Height = height, .DepthOrArraySize = slices,
                                      .MipLevels = mips, .Format = format, .SampleDesc = {.Count = 1}, .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
    ComPtr<ID3D12Resource> resource;
    device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&resource));
    return resource;
  };
  const auto transition = [&](ID3D12Resource* resource, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    const D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                                            .Transition = {.pResource = resource, .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,
                                                           .StateBefore = before, .StateAfter = after}};
    list->ResourceBarrier(1, &barrier);
  };
  const auto written = [&]() {
    const D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV};
    list->ResourceBarrier(1, &barrier);
  };

  // The helper's shapes: its table's registers, b0, its static sampler (rt_d3d12.hpp).
  const std::array<D3D12_DESCRIPTOR_RANGE, 4> ranges = {{
      {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 1, .BaseShaderRegister = 0, .OffsetInDescriptorsFromTableStart = 0},
      {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 1, .BaseShaderRegister = 2, .OffsetInDescriptorsFromTableStart = 1},
      {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 2, .BaseShaderRegister = 21, .OffsetInDescriptorsFromTableStart = 2},
      {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV, .NumDescriptors = 7, .BaseShaderRegister = 0, .OffsetInDescriptorsFromTableStart = 4},
  }};
  const std::array<D3D12_ROOT_PARAMETER, 2> parameters = {{
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, .DescriptorTable = {.NumDescriptorRanges = 4, .pDescriptorRanges = ranges.data()}},
      {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, .Constants = {.ShaderRegister = 0, .Num32BitValues = 4}},
  }};
  const D3D12_STATIC_SAMPLER_DESC sampler = {.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
                                             .AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP, .AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
                                             .MaxLOD = D3D12_FLOAT32_MAX};
  const D3D12_ROOT_SIGNATURE_DESC root_desc = {.NumParameters = 2, .pParameters = parameters.data(), .NumStaticSamplers = 1, .pStaticSamplers = &sampler};
  ComPtr<ID3DBlob> serialized;
  CHECK(SUCCEEDED(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, nullptr)));
  ComPtr<ID3D12RootSignature> root;
  CHECK(SUCCEEDED(device->CreateRootSignature(0, serialized->GetBufferPointer(), serialized->GetBufferSize(), IID_PPV_ARGS(&root))));

  const std::string helper = repository + "\\src\\games\\twattila\\dlaa_helper\\";
  const std::string bake_text = ReadText(helper + "rt_env_bake.hlsl");
  const std::string environment_text = ReadText(helper + "rt_env.hlsli");
  const std::string probe_text = ReadText(repository + "\\test\\tw_rt_env\\probe.hlsl");
  CHECK(!bake_text.empty() && !environment_text.empty() && !probe_text.empty());

  const auto pipeline = [&](const std::string& text, const std::string& environment, const wchar_t* entry) {
    Includes includes(utils.Get(), &environment);
    const DxcBuffer source = {.Ptr = text.data(), .Size = text.size(), .Encoding = DXC_CP_UTF8};
    std::array<LPCWSTR, 5> arguments = {L"-T", L"cs_6_5", L"-E", entry, L"-O3"};
    ComPtr<IDxcResult> compiled;
    compiler->Compile(&source, arguments.data(), static_cast<UINT32>(arguments.size()), &includes, IID_PPV_ARGS(&compiled));
    ComPtr<ID3D12PipelineState> state;
    HRESULT status = E_FAIL;
    if (compiled) compiled->GetStatus(&status);
    if (FAILED(status)) {
      ComPtr<IDxcBlobUtf8> errors;
      if (compiled) compiled->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
      std::printf("%ls: %s\n", entry, errors ? errors->GetStringPointer() : "no compiler result");
      return state;
    }
    ComPtr<IDxcBlob> code;
    compiled->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&code), nullptr);
    const D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {.pRootSignature = root.Get(), .CS = {code->GetBufferPointer(), code->GetBufferSize()}};
    device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&state));
    return state;
  };
  const auto shaders = [&](const std::string& bake, const std::string& environment, Shaders* made) {
    const std::array<const wchar_t*, 5> passes = {L"FitMain", L"BaseMain", L"MipMain", L"ImportanceMain", L"ImportanceMipMain"};
    for (size_t pass = 0; pass < passes.size(); ++pass) made->bake[pass] = pipeline(bake, environment, passes[pass]);
    made->read = pipeline(probe_text, environment, L"ReadMain");
    made->draw = pipeline(probe_text, environment, L"DrawMain");
    return std::ranges::all_of(made->bake, [](const auto& state) { return state != nullptr; }) && made->read != nullptr && made->draw != nullptr;
  };

  const ComPtr<ID3D12Resource> sun = texture(14, 1, 1, 1, DXGI_FORMAT_R32G32B32A32_FLOAT, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
  const ComPtr<ID3D12Resource> cube_map = texture(CUBE, CUBE, 6, CUBE_MIPS, DXGI_FORMAT_R16G16B16A16_FLOAT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
  const ComPtr<ID3D12Resource> importance = texture(IMPORTANCE, IMPORTANCE, 1, IMPORTANCE_MIPS, DXGI_FORMAT_R32_FLOAT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
  const ComPtr<ID3D12Resource> fit = buffer(sizeof(Fit), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
  const ComPtr<ID3D12Resource> lights = buffer(uint64_t{PDF_DIRECTIONS} * 16, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
  const ComPtr<ID3D12Resource> draws = buffer(uint64_t{DRAWS} * sizeof(Drawn), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
  CHECK(sun && cube_map && importance && fit && lights && draws);
  constexpr D3D12_RESOURCE_STATES FIT_READ = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PREDICATION;

  // One dispatch with its own table: the MIPs `cube_mip` / `importance_mip` and the ones after them as the finer and coarser.
  const auto dispatch = [&](ID3D12PipelineState* state, uint32_t cube_mip, uint32_t importance_mip, std::array<uint32_t, 4> constants, std::array<UINT, 3> groups) {
    const uint32_t table = next_table++;
    const auto place = [&](UINT index) {
      D3D12_CPU_DESCRIPTOR_HANDLE handle = heap->GetCPUDescriptorHandleForHeapStart();
      handle.ptr += SIZE_T{table * DESCRIPTORS + index} * increment;
      return handle;
    };
    const auto structured = [&](ID3D12Resource* resource, UINT elements, UINT stride, UINT index) {
      const D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.ViewDimension = D3D12_UAV_DIMENSION_BUFFER, .Buffer = {.NumElements = elements, .StructureByteStride = stride}};
      device->CreateUnorderedAccessView(resource, nullptr, &view, place(index));
    };
    const D3D12_SHADER_RESOURCE_VIEW_DESC fit_view = {.ViewDimension = D3D12_SRV_DIMENSION_BUFFER, .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                      .Buffer = {.NumElements = 1, .StructureByteStride = sizeof(Fit)}};
    device->CreateShaderResourceView(fit.Get(), &fit_view, place(0));
    device->CreateShaderResourceView(sun.Get(), nullptr, place(1));
    const D3D12_SHADER_RESOURCE_VIEW_DESC cube_view = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE,
                                                       .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .TextureCube = {.MipLevels = CUBE_MIPS}};
    device->CreateShaderResourceView(cube_map.Get(), &cube_view, place(2));
    device->CreateShaderResourceView(importance.Get(), nullptr, place(3));
    structured(fit.Get(), 1, sizeof(Fit), 4);
    for (uint32_t coarser = 0; coarser < 2; ++coarser) {
      const D3D12_UNORDERED_ACCESS_VIEW_DESC face_view = {.Format = DXGI_FORMAT_R16G16B16A16_FLOAT, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2DARRAY,
                                                          .Texture2DArray = {.MipSlice = std::min(cube_mip + coarser, CUBE_MIPS - 1), .ArraySize = 6}};
      device->CreateUnorderedAccessView(cube_map.Get(), nullptr, &face_view, place(5 + coarser));
      const D3D12_UNORDERED_ACCESS_VIEW_DESC level_view = {.Format = DXGI_FORMAT_R32_FLOAT, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D,
                                                           .Texture2D = {.MipSlice = std::min(importance_mip + coarser, IMPORTANCE_MIPS - 1)}};
      device->CreateUnorderedAccessView(importance.Get(), nullptr, &level_view, place(7 + coarser));
    }
    structured(lights.Get(), PDF_DIRECTIONS, 16, 9);
    structured(draws.Get(), DRAWS, sizeof(Drawn), 10);
    ID3D12DescriptorHeap* heaps[] = {heap.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(root.Get());
    D3D12_GPU_DESCRIPTOR_HANDLE start = heap->GetGPUDescriptorHandleForHeapStart();
    start.ptr += UINT64{table * DESCRIPTORS} * increment;
    list->SetComputeRootDescriptorTable(0, start);
    list->SetComputeRoot32BitConstants(1, 4, constants.data(), 0);
    list->SetPipelineState(state);
    list->Dispatch(groups[0], groups[1], groups[2]);
    written();
  };

  // The host's order: the fit, then the rest under its predicate. Leaves the maps readable.
  const auto bake = [&](const Shaders& with, const Cube& cube) {
    std::array<std::array<float, 4>, 14> texels = {};
    for (size_t side = 0; side < 6; ++side) {
      texels[3 + side] = {cube.sides[side][0], cube.sides[side][1], cube.sides[side][2], 1.f};
    }
    texels[4][3] = SCALE;
    texels[6][3] = cube.stretched ? 1.f : 0.f;
    const ComPtr<ID3D12Resource> upload = buffer(sizeof(texels), D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
    void* mapped = nullptr;
    upload->Map(0, nullptr, &mapped);
    std::memcpy(mapped, texels.data(), sizeof(texels));
    upload->Unmap(0, nullptr);
    transition(sun.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_DEST);
    const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = sun.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = upload.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
                                              .PlacedFootprint = {.Footprint = {.Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .Width = 14, .Height = 1, .Depth = 1, .RowPitch = 256}}};
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    transition(sun.Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

    dispatch(with.bake[0].Get(), 0, 0, {}, {1, 1, 1});
    transition(fit.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, FIT_READ);
    list->SetPredication(fit.Get(), 0, D3D12_PREDICATION_OP_EQUAL_ZERO);
    dispatch(with.bake[1].Get(), 0, 0, {}, {CUBE / 16, CUBE / 16, 6});
    for (uint32_t mip = 1; mip + 1 < CUBE_MIPS; ++mip) {
      const UINT groups = ((CUBE >> (mip + 1)) + 7) / 8;
      dispatch(with.bake[2].Get(), mip, 0, {}, {groups, groups, 6});
    }
    transition(cube_map.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    dispatch(with.bake[3].Get(), 0, 0, {}, {IMPORTANCE / 16, IMPORTANCE / 16, 1});
    for (uint32_t mip = 0; mip + 1 < IMPORTANCE_MIPS; ++mip) {
      const UINT groups = ((IMPORTANCE >> (mip + 1)) + 7) / 8;
      dispatch(with.bake[4].Get(), 0, mip, {}, {groups, groups, 1});
    }
    list->SetPredication(nullptr, 0, D3D12_PREDICATION_OP_EQUAL_ZERO);
    transition(importance.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    return execute();
  };
  // Back to the bake's states.
  const auto reopen = [&]() {
    transition(fit.Get(), FIT_READ, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    transition(cube_map.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    transition(importance.Get(), D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
  };
  const auto read_buffer = [&](ID3D12Resource* source, D3D12_RESOURCE_STATES state, uint64_t size) {
    const ComPtr<ID3D12Resource> readback = buffer(size, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
    transition(source, state, D3D12_RESOURCE_STATE_COPY_SOURCE);
    list->CopyBufferRegion(readback.Get(), 0, source, 0, size);
    transition(source, D3D12_RESOURCE_STATE_COPY_SOURCE, state);
    std::vector<uint8_t> bytes(size);
    if (!execute()) return bytes;
    void* mapped = nullptr;
    readback->Map(0, nullptr, &mapped);
    std::memcpy(bytes.data(), mapped, size);
    readback->Unmap(0, nullptr);
    return bytes;
  };
  // A readable map's subresource, its rows packed.
  const auto read_texture = [&](ID3D12Resource* source, uint32_t subresource) {
    const D3D12_RESOURCE_DESC desc = source->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
    UINT rows = 0;
    UINT64 row_bytes = 0;
    UINT64 total = 0;
    device->GetCopyableFootprints(&desc, subresource, 1, 0, &footprint, &rows, &row_bytes, &total);
    const ComPtr<ID3D12Resource> readback = buffer(total, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
    transition(source, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_COPY_SOURCE);
    const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = readback.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
    const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = source, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = subresource};
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    transition(source, D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    std::vector<uint8_t> texels(size_t{rows} * row_bytes);
    if (!execute()) return texels;
    void* mapped = nullptr;
    readback->Map(0, nullptr, &mapped);
    for (UINT row = 0; row < rows; ++row) {
      std::memcpy(texels.data() + size_t{row} * row_bytes, static_cast<const uint8_t*>(mapped) + size_t{row} * footprint.Footprint.RowPitch, row_bytes);
    }
    readback->Unmap(0, nullptr);
    return texels;
  };
  const auto read_draws = [&](const Shaders& with, uint32_t count, uint32_t seed, uint32_t across, bool uniform_draws) {
    dispatch(with.draw.Get(), 0, 0, {count, seed, across, uniform_draws ? 1u : 0u}, {std::min(count / 64, 1024u), std::max(count / 65536, 1u), 1});
    const std::vector<uint8_t> bytes = read_buffer(draws.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, uint64_t{count} * sizeof(Drawn));
    std::vector<Drawn> read(count);
    std::memcpy(read.data(), bytes.data(), bytes.size());
    return read;
  };

  // The exact solid angles of a face's texels, a MIP each.
  std::vector<std::vector<double>> angles(CUBE_MIPS);
  for (uint32_t mip = 0; mip < CUBE_MIPS; ++mip) {
    const uint32_t side = CUBE >> mip;
    std::vector<double> corners(size_t{side + 1} * (side + 1));
    for (uint32_t y = 0; y <= side; ++y) {
      for (uint32_t x = 0; x <= side; ++x) {
        const double u = 2.0 * x / side - 1.0;
        const double v = 2.0 * y / side - 1.0;
        corners[size_t{y} * (side + 1) + x] = std::atan2(u * v, std::sqrt(u * u + v * v + 1.0));
      }
    }
    angles[mip].resize(size_t{side} * side);
    for (uint32_t y = 0; y < side; ++y) {
      for (uint32_t x = 0; x < side; ++x) {
        const size_t corner = size_t{y} * (side + 1) + x;
        angles[mip][size_t{y} * side + x] = corners[corner + side + 2] - corners[corner + side + 1] - corners[corner + 1] + corners[corner];
      }
    }
  }
  std::vector<Vector> plane_directions(PLANE_DIRECTIONS);
  for (uint32_t index = 0; index < PLANE_DIRECTIONS; ++index) plane_directions[index] = EvenDirection(index, PLANE_DIRECTIONS);
  std::vector<Vector> normals;
  for (uint32_t index = 0; index < 1000; ++index) normals.push_back(EvenDirection(index, 1000));
  for (int axis = 0; axis < 3; ++axis) {
    for (const double sign : {1.0, -1.0}) {
      Vector normal = {};
      normal[axis] = sign;
      normals.push_back(normal);
    }
  }

  const auto judge = [&](const Shaders& with, const Cube& cube, Result* result) {
    if (!bake(with, cube)) return false;
    Fit made = {};
    std::memcpy(&made, read_buffer(fit.Get(), FIT_READ, sizeof(Fit)).data(), sizeof(Fit));
    result->share = made.base[3];

    // E-1, E-1b, E-1c.
    dispatch(with.read.Get(), 0, 0, {PLANE_DIRECTIONS, 0, 0, 0}, {PLANE_DIRECTIONS / 64, 1, 1});
    const std::vector<uint8_t> plane_bytes = read_buffer(lights.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, uint64_t{PLANE_DIRECTIONS} * 16);
    std::vector<std::array<float, 4>> sky(PLANE_DIRECTIONS);
    std::memcpy(sky.data(), plane_bytes.data(), plane_bytes.size());
    result->lowest = 1e30;
    result->unwindowed = 1e30;
    for (int channel = 0; channel < 3; ++channel) {
      // OpenSky's part up to degree 2: the mean, the three slopes, 5 / 2 (3 y^2 - 1) and 15 / 4 (x^2 - z^2).
      double base = 0.0;
      Vector slope = {};
      double bend = 0.0;
      double across = 0.0;
      std::vector<double> open(PLANE_DIRECTIONS);
      for (uint32_t index = 0; index < PLANE_DIRECTIONS; ++index) {
        const Vector& direction = plane_directions[index];
        open[index] = OpenSky(cube, direction, channel);
        base += open[index] / PLANE_DIRECTIONS;
        for (int axis = 0; axis < 3; ++axis) slope[axis] += 3.0 * open[index] * direction[axis] / PLANE_DIRECTIONS;
        bend += 5.0 * open[index] * (1.5 * direction[1] * direction[1] - 0.5) / PLANE_DIRECTIONS;
        across += 3.75 * open[index] * (direction[0] * direction[0] - direction[2] * direction[2]) / PLANE_DIRECTIONS;
      }
      const double bend_share = result->share / (9.0 - 8.0 * result->share);
      const auto closed = [&](const Vector& along, double first, double second) {
        return base + first * Dot(slope, along) + second * (bend * (1.5 * along[1] * along[1] - 0.5) + across * (along[0] * along[0] - along[2] * along[2]));
      };
      // The floor: OpenSky against its own degree-3 part, over the seven harmonics.
      const auto thirds = [](const Vector& d) {
        return std::array<double, 7>{d[0] * (5.0 * d[0] * d[0] - 3.0), d[1] * (5.0 * d[1] * d[1] - 3.0), d[2] * (5.0 * d[2] * d[2] - 3.0),
                                     d[0] * (d[1] * d[1] - d[2] * d[2]), d[1] * (d[2] * d[2] - d[0] * d[0]), d[2] * (d[0] * d[0] - d[1] * d[1]), d[0] * d[1] * d[2]};
      };
      std::array<double, 7> part = {};
      std::array<double, 7> length = {};
      for (uint32_t index = 0; index < PLANE_DIRECTIONS; ++index) {
        const std::array<double, 7> third = thirds(plane_directions[index]);
        for (size_t term = 0; term < 7; ++term) {
          part[term] += open[index] * third[term];
          length[term] += third[term] * third[term];
        }
      }
      double along_part = 0.0;
      double along_size = 0.0;
      for (uint32_t index = 0; index < PLANE_DIRECTIONS; ++index) {
        const std::array<double, 7> third = thirds(plane_directions[index]);
        double value = 0.0;
        for (size_t term = 0; term < 7; ++term) value += part[term] / length[term] * third[term];
        along_part += open[index] * value;
        along_size += open[index] * std::abs(value);
        result->lowest = std::min(result->lowest, closed(plane_directions[index], 1.5 * result->share, 4.0 * bend_share) / std::max(base, 1e-30));
        result->unwindowed = std::min(result->unwindowed, closed(plane_directions[index], 1.5, 4.0) / std::max(base, 1e-30));
      }
      if (along_size > 1e-9 * base * PLANE_DIRECTIONS) result->plane_floor = std::max(result->plane_floor, std::abs(along_part) / along_size);
      for (const Vector& normal : normals) {
        double arriving = 0.0;
        for (uint32_t index = 0; index < PLANE_DIRECTIONS; ++index) arriving += std::max(Dot(normal, plane_directions[index]), 0.0) * sky[index][channel];
        arriving *= 4.0 / PLANE_DIRECTIONS / SCALE;
        const double game = OpenSky(cube, normal, channel);
        const double expected = closed(normal, result->share, bend_share);
        const double off = (game > 0.0) ? std::abs(arriving / game - 1.0) : ((arriving > 0.0) ? 1e9 : 0.0);
        result->plane = std::max(result->plane, off);
        result->plane_mean += std::min(off, 1e3) / (3.0 * normals.size());
        result->closed = std::max(result->closed, std::abs(arriving - expected) / base);
        if (expected > 1e-3 * base) result->receiver = std::max(result->receiver, std::abs(arriving / expected - 1.0));
      }
    }

    // E-3: the density over the sphere, by bin.
    dispatch(with.read.Get(), 0, 0, {PDF_DIRECTIONS, 0, 0, 0}, {1024, PDF_DIRECTIONS / 65536, 1});
    const std::vector<uint8_t> density_bytes = read_buffer(lights.Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, uint64_t{PDF_DIRECTIONS} * 16);
    std::vector<double> expected(BINS, 0.0);
    for (uint32_t index = 0; index < PDF_DIRECTIONS; ++index) {
      std::array<float, 4> texel;
      std::memcpy(texel.data(), density_bytes.data() + size_t{index} * 16, 16);
      const double share = texel[3] * 4.0 * std::numbers::pi / PDF_DIRECTIONS;
      result->density += share;
      expected[Bin(EvenDirection(index, PDF_DIRECTIONS))] += share;
    }
    double same = 0.0;
    for (uint32_t seed = 0; seed < 3; ++seed) {
      const std::vector<Drawn> drawn = read_draws(with, DRAWS, seed + 1, 0, false);
      std::vector<double> found(BINS, 0.0);
      for (const Drawn& draw : drawn) {
        found[Bin({draw.direction[0], draw.direction[1], draw.direction[2]})] += 1.0;
        if (std::abs(draw.pdf - draw.asked_pdf) <= 1e-3f * draw.pdf) same += 1.0 / (3.0 * DRAWS);
      }
      // Bins with fewer than 5 expected draws as one.
      double rest_found = 0.0;
      double rest_expected = 0.0;
      result->freedom[seed] = -1;
      const auto add = [&](double hits, double of) {
        result->chi_squared[seed] += (hits - of) * (hits - of) / of;
        ++result->freedom[seed];
      };
      for (uint32_t bin = 0; bin < BINS; ++bin) {
        const double of = expected[bin] * DRAWS;
        if (of >= 5.0) {
          add(found[bin], of);
        } else {
          rest_found += found[bin];
          rest_expected += of;
        }
      }
      if (rest_expected > 0.5 || rest_found > 0.0) add(rest_found, std::max(rest_expected, 0.5));
    }
    result->same_density = same;

    // E-2.
    const std::vector<Drawn> by_importance = read_draws(with, MEAN_DRAWS, 7, 64, false);
    const std::vector<Drawn> even = read_draws(with, MEAN_DRAWS, 7, 64, true);
    const auto spread = [](const std::vector<Drawn>& drawn, std::array<double, 3>* mean) {
      double sum = 0.0;
      double squares = 0.0;
      for (const Drawn& draw : drawn) {
        const double weight = (draw.pdf > 0.f) ? 1.0 / (4.0 * std::numbers::pi * draw.pdf) : 0.0;
        for (int channel = 0; channel < 3; ++channel) (*mean)[channel] += draw.light[channel] * weight / drawn.size();
        const double light = Luminance(draw.light) * weight;
        sum += light / drawn.size();
        squares += light * light / drawn.size();
      }
      return squares - sum * sum;
    };
    std::array<double, 3> importance_mean = {};
    std::array<double, 3> even_mean = {};
    const double importance_variance = spread(by_importance, &importance_mean);
    const double even_variance = spread(even, &even_mean);
    for (int channel = 0; channel < 3; ++channel) result->mean_apart = std::max(result->mean_apart, std::abs(importance_mean[channel] / even_mean[channel] - 1.0));
    result->variance_ratio = (even_variance > 1e-8 * even_mean[1] * even_mean[1]) ? importance_variance / even_variance : -1.0;

    // E-4, E-5.
    std::array<double, 3> full = {};
    const bool one_colour = std::ranges::all_of(cube.sides, [&](const Colour& side) { return side == cube.sides[0]; });
    std::array<uint16_t, 3> nearest = {};
    for (int channel = 0; channel < 3; ++channel) {
      const float value = cube.sides[0][channel];
      uint16_t best = DirectX::PackedVector::XMConvertFloatToHalf(value);
      for (const uint16_t other : {uint16_t(best - 1), uint16_t(best + 1)}) {
        if (std::abs(DirectX::PackedVector::XMConvertHalfToFloat(other) - value) < std::abs(DirectX::PackedVector::XMConvertHalfToFloat(best) - value)) best = other;
      }
      nearest[channel] = best;
    }
    for (uint32_t mip = 0; mip < CUBE_MIPS; ++mip) {
      std::array<double, 3> energy = {};
      for (uint32_t face = 0; face < 6; ++face) {
        const std::vector<uint8_t> bytes = read_texture(cube_map.Get(), mip + face * CUBE_MIPS);
        const std::span<const std::array<uint16_t, 4>> texels(reinterpret_cast<const std::array<uint16_t, 4>*>(bytes.data()), angles[mip].size());
        for (size_t texel = 0; texel < texels.size(); ++texel) {
          for (int channel = 0; channel < 3; ++channel) energy[channel] += angles[mip][texel] * DirectX::PackedVector::XMConvertHalfToFloat(texels[texel][channel]);
          if (one_colour && (texels[texel][0] != nearest[0] || texels[texel][1] != nearest[1] || texels[texel][2] != nearest[2])) ++result->off_colour;
        }
      }
      if (mip == 0) full = energy;
      for (int channel = 0; channel < 3; ++channel) result->energy = std::max(result->energy, std::abs(energy[channel] / full[channel] - 1.0));
    }
    if (one_colour) {
      const std::vector<uint8_t> bytes = read_texture(importance.Get(), 0);
      const std::span<const float> texels(reinterpret_cast<const float*>(bytes.data()), size_t{IMPORTANCE} * IMPORTANCE);
      result->off_importance += static_cast<uint64_t>(std::ranges::count_if(texels, [&](float value) { return value != texels[0]; }));
    }
    reopen();
    return true;
  };

  int failures = 0;
  const auto bar = [&](bool held, const std::string& what) {
    if (!held) {
      ++failures;
      std::printf("  FAIL %s\n", what.c_str());
    }
  };

  Shaders shipped;
  CHECK(shaders(bake_text, environment_text, &shipped));
  int plane_failures = 0;
  int plane_missed = 0;
  int plane_other = 0;
  std::array<double, 3> chi_squared = {};
  std::array<int, 3> freedom = {};
  for (const Cube& cube : CUBES) {
    Result result;
    CHECK(judge(shipped, cube, &result));
    std::printf("%-24s E-1 plane off OpenSky max %.2f %% mean %.2f %% (no map below %.2f %%); E-1b off the closed form %.4f %%; E-1c with the receiver's term %.4f %%\n",
                cube.name, 100.0 * std::min(result.plane, 1e4), 100.0 * result.plane_mean, 100.0 * result.plane_floor, 100.0 * result.closed, 100.0 * result.receiver);
    std::printf("%-24s window share %.4f, lowest light / mean %.4f (without it %.4f); E-2 means apart %.4f %%, variance x%.5f; E-3 integral %.6f, same density %.5f, chi2 %.0f %.0f %.0f of %d; E-4 %.4f %%; E-5 %llu, importance %llu\n",
                "", result.share, result.lowest, result.unwindowed, 100.0 * result.mean_apart, result.variance_ratio, result.density, result.same_density,
                result.chi_squared[0], result.chi_squared[1], result.chi_squared[2], result.freedom[0], 100.0 * result.energy,
                static_cast<unsigned long long>(result.off_colour), static_cast<unsigned long long>(result.off_importance));
    const std::string name = cube.name;
    if (result.plane > 0.01) {
      const bool impossible = result.plane_floor > 0.01;
      std::printf("  E-1 FAIL %s: %s\n", cube.name, impossible ? "no map can pass" : (cube.missed ? "a map can pass, the fit misses it" : "not known before"));
      ++plane_failures;
      if (!impossible) ++(cube.missed ? plane_missed : plane_other);
    }
    bar(result.closed <= 0.01, name + " E-1b");
    bar((result.unwindowed >= 0.0) ? result.share == 1.0 : (result.share < 1.0 && result.lowest >= -1e-4 && result.lowest <= 0.02), name + " the window");
    bar(result.mean_apart <= 0.005, name + " E-2 means");
    bar(result.variance_ratio < 1.0, name + " E-2 variance");
    bar(std::abs(result.density - 1.0) <= 0.001, name + " E-3 integral");
    bar(result.same_density >= 0.999, name + " E-3 a draw's own density");
    bar(result.energy <= 0.001, name + " E-4");
    bar(result.off_colour == 0 && (&cube != &CUBES[0] || result.off_importance == 0), name + " E-5");
    for (size_t seed = 0; seed < 3; ++seed) {
      chi_squared[seed] += result.chi_squared[seed];
      freedom[seed] += result.freedom[seed];
    }
  }
  for (size_t seed = 0; seed < 3; ++seed) {
    const double chance = ChiSquaredTail(chi_squared[seed], freedom[seed]);
    std::printf("E-3 seed %zu: chi-square %.1f of %d, p %.4f\n", seed + 1, chi_squared[seed], freedom[seed], chance);
    bar(chance > 0.01, "E-3 chi-square, seed " + std::to_string(seed + 1));
  }

  // E-6: the last cube again, its importance map's 1 x 1 marked before: kept; another cube: written.
  {
    const uint32_t last = IMPORTANCE_MIPS - 1;
    const D3D12_DESCRIPTOR_HEAP_DESC plain_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = 1};
    ComPtr<ID3D12DescriptorHeap> plain;
    CHECK(SUCCEEDED(device->CreateDescriptorHeap(&plain_desc, IID_PPV_ARGS(&plain))));
    const D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.Format = DXGI_FORMAT_R32_FLOAT, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D, .Texture2D = {.MipSlice = last}};
    const auto marked_after = [&](const Cube& cube) {
      device->CreateUnorderedAccessView(importance.Get(), nullptr, &view, plain->GetCPUDescriptorHandleForHeapStart());
      device->CreateUnorderedAccessView(importance.Get(), nullptr, &view, heap->GetCPUDescriptorHandleForHeapStart());
      next_table = 1;
      ID3D12DescriptorHeap* heaps[] = {heap.Get()};
      list->SetDescriptorHeaps(1, heaps);
      const std::array<float, 4> mark = {-7.f, 0.f, 0.f, 0.f};
      list->ClearUnorderedAccessViewFloat(heap->GetGPUDescriptorHandleForHeapStart(), plain->GetCPUDescriptorHandleForHeapStart(), importance.Get(), mark.data(), 0, nullptr);
      written();
      if (!bake(shipped, cube)) return false;
      float value = 0.f;
      std::memcpy(&value, read_texture(importance.Get(), last).data(), sizeof(value));
      reopen();
      return value == -7.f;
    };
    const bool kept = marked_after(CUBES.back());
    const bool kept_other = marked_after(CUBES.front());
    std::printf("E-6 the same cube again: %s; another: %s\n", kept ? "skipped" : "baked", kept_other ? "skipped" : "baked");
    bar(kept && !kept_other, "E-6");
  }

  // The mutants: a text that must stand once in its file, the cube they run on, what must break.
  struct Mutant {
    const char* name;
    bool in_bake;
    const char* text;
    const char* instead;
    size_t cube;
    bool (*caught)(const Result& result);
  };
  const std::array<Mutant, 8> mutants = {{
      {.name = "M1 degree 2 not divided by 1/4", .in_bake = true, .text = "4.f * up_bend * 0.5f", .instead = "up_bend * 0.5f", .cube = 7,
       .caught = [](const Result& result) { return result.closed > 0.01; }},
      {.name = "M2 the column drawn evenly", .in_bake = false, .text = "(sum > 0.f) ? left_sum / sum : 0.5f", .instead = "0.5f", .cube = 3,
       .caught = [](const Result& result) { return result.mean_apart > 0.005 && ChiSquaredTail(result.chi_squared[0], result.freedom[0]) <= 0.01; }},
      {.name = "M3 the density without its mean", .in_bake = false, .text = "return (mean > 0.f) ? env_importance.Load(uint3(texel, 0u)) / (mean * 12.5663706f) : 0.f;",
       .instead = "return env_importance.Load(uint3(texel, 0u)) / 12.5663706f;", .cube = 7,
       .caught = [](const Result& result) { return std::abs(result.density - 1.0) > 0.001; }},
      {.name = "M5 the plain typed store", .in_bake = true, .text = "asfloat((asuint(max(light, 0.f)) + 0x1000u) & ~0x1FFFu)", .instead = "max(light, 0.f)", .cube = 1,
       .caught = [](const Result& result) { return result.off_colour != 0; }},
      {.name = "M6 the window off", .in_bake = true, .text = "if (any(LowestLight(base, linear_part, quadratic) < 0.f)) {", .instead = "if (false) {", .cube = 8,
       .caught = [](const Result& result) { return result.closed > 0.01; }},
      {.name = "M7 -y's colour for +y", .in_bake = true, .text = "half_difference[axis] = 0.5f * (positive - negative);", .instead = "half_difference[axis] = 0.5f * (negative - positive);", .cube = 9,
       .caught = [](const Result& result) { return result.closed > 0.01; }},
      {.name = "M8 the lower half not folded", .in_bake = false, .text = "if (direction.z < 0.f) q = 1.f - q.yx;", .instead = "", .cube = 7,
       .caught = [](const Result& result) { return std::abs(result.density - 1.0) > 0.001; }},
      {.name = "M4 a MIP from one of its four", .in_bake = true, .text = "sum += cube_finer[uint3(id.xy * 2u + uint2(child & 1u, child >> 1), id.z)].rgb * angles[child];",
       .instead = "sum += cube_finer[uint3(id.xy * 2u, id.z)].rgb * angles[child];", .cube = 3,
       .caught = [](const Result& result) { return result.energy > 0.001; }},
  }};
  for (const Mutant& mutant : mutants) {
    std::string bake_mutant = bake_text;
    std::string environment_mutant = environment_text;
    std::string& text = (mutant.in_bake ? bake_mutant : environment_mutant);
    const size_t at = text.find(mutant.text);
    CHECK(at != std::string::npos && text.find(mutant.text, at + 1) == std::string::npos);
    text.replace(at, std::strlen(mutant.text), mutant.instead);
    Shaders changed;
    CHECK(shaders(bake_mutant, environment_mutant, &changed));
    // Another cube first, so the mutant's own is a change.
    CHECK(bake(changed, CUBES[(mutant.cube + 1) % CUBES.size()]));
    reopen();
    Result result;
    CHECK(judge(changed, CUBES[mutant.cube], &result));
    const bool caught = mutant.caught(result);
    std::printf("%-34s on %-20s %s (E-1b %.3f %%, means %.3f %%, integral %.4f, same density %.4f, energy %.4f %%, off colour %llu)\n", mutant.name, CUBES[mutant.cube].name,
                caught ? "caught" : "NOT CAUGHT", 100.0 * result.closed, 100.0 * result.mean_apart, result.density, result.same_density, 100.0 * result.energy,
                static_cast<unsigned long long>(result.off_colour));
    bar(caught, mutant.name);
  }

  std::printf("E-1 FAILED on %d of %zu cubes: %d that no map can pass, %d that the fit misses, %d not known before; every other bar: %s\n", plane_failures, CUBES.size(),
              plane_failures - plane_missed - plane_other, plane_missed, plane_other, (failures == 0) ? "PASS" : "FAIL");
  if (failures != 0 || plane_other != 0) return 1;
  return (plane_failures != 0) ? 3 : 0;
}
