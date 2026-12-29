/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * NVIDIA room: none. Looked at: RTXPT-Assets, RTXDI-Assets, NRD-Sample's scenes, Khronos' glTF-Sample-Assets; this is device wiring, no light.
 *
 * Which D3D12 core packs the helper's root signatures (root_signature.hpp)? The rays' device is made by the Agility SDK's core, the export
 * D3D12SerializeRootSignature belongs to Windows' own. On Windows 10 that one is older than flag 0x800 (SAMPLER_HEAP_DIRECTLY_INDEXED) and
 * must refuse it. No such core can be loaded on Windows 11, so OldCore stands in for the export: it refuses each flag above those of
 * Windows 10 2004 and counts its calls. A device on the graphics card, no work sent to it. argv[1]: the helper's sources (R7).
 * P1: a ray generation shader's state object (rt_ray_generation.hpp) asks neither for micromaps nor for a depth, by the description
 * CreateStateObject is handed: D3D12 gives a made object's back to nobody, and a card with micromaps takes the flag without a word.
 * argv[2]: the shader (ray_generation.hlsl). CONTROL_PIPELINE_MICROMAPS puts the flag back: P1 must be red.
 * Built with CONTROL_ROOT_SIGNATURE_BOTH_WAYS: the lab word's own rows instead (B1, B2).
 */
#include <windows.h>

#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "../tw_device.hpp"
#include "../tw_end_if_asked.hpp"

using Microsoft::WRL::ComPtr;

namespace {

uint32_t export_calls = 0;
bool export_is_old = true;
bool export_changes = false;  // B2: another description than the one it was given

HRESULT WINAPI OldCore(const D3D12_ROOT_SIGNATURE_DESC* desc, D3D_ROOT_SIGNATURE_VERSION version, ID3DBlob** packed, ID3DBlob** words) {
  ++export_calls;
  if (export_is_old && (desc->Flags & ~0x3FF) != 0) {
    const std::string text = std::format("Unsupported bit-flag set (root signature flags {:x})\n", static_cast<uint32_t>(desc->Flags));
    if (words != nullptr && SUCCEEDED(D3DCreateBlob(text.size() + 1, words))) std::memcpy((*words)->GetBufferPointer(), text.c_str(), text.size() + 1);
    return E_INVALIDARG;
  }
  D3D12_ROOT_SIGNATURE_DESC given = *desc;
  if (export_changes) given.Flags = given.Flags ^ D3D12_ROOT_SIGNATURE_FLAG_DENY_VERTEX_SHADER_ROOT_ACCESS;
  return D3D12SerializeRootSignature(&given, version, packed, words);
}

}  // namespace

namespace twattila::dlaa_helper {
inline ID3D12Device* other_device = nullptr;  // run.ps1's planted fault "other_device" makes the signature on it
}  // namespace twattila::dlaa_helper

#define D3D12SerializeRootSignature OldCore
#include "root_signature.hpp"  // the product's, or run.ps1's copy with a planted fault
#undef D3D12SerializeRootSignature

#include "../../src/games/twattila/dlaa_helper/gpu_completion.hpp"
#include "rt_ray_generation.hpp"

namespace {

int failed = 0;

void Row(const char* name, bool right, const std::string& what) {
  tw_test::EndIfAsked();
  failed += right ? 0 : 1;
  std::printf("%s %s: %s\n", right ? "ok  " : "FAIL", name, what.c_str());
}

using QueryInterfaceCall = HRESULT(STDMETHODCALLTYPE*)(IUnknown*, REFIID, void**);
[[maybe_unused]] QueryInterfaceCall real_query = nullptr;

[[maybe_unused]] HRESULT STDMETHODCALLTYPE QueryWithoutConfiguration(IUnknown* self, REFIID wanted, void** found) {
  if (wanted == __uuidof(ID3D12DeviceConfiguration)) {
    *found = nullptr;
    return E_NOINTERFACE;
  }
  return real_query(self, wanted, found);
}

using CreateStateObjectCall = HRESULT(STDMETHODCALLTYPE*)(ID3D12Device5*, const D3D12_STATE_OBJECT_DESC*, REFIID, void**);
[[maybe_unused]] constexpr size_t CREATE_STATE_OBJECT = 62;  // its place in ID3D12Device5's method table (d3d12.h); at another one P1 notes no call
[[maybe_unused]] CreateStateObjectCall real_create = nullptr;
[[maybe_unused]] std::vector<D3D12_RAYTRACING_PIPELINE_CONFIG1> pipelines_asked;

[[maybe_unused]] HRESULT STDMETHODCALLTYPE NoteStateObject(ID3D12Device5* self, const D3D12_STATE_OBJECT_DESC* desc, REFIID wanted, void** made) {
  for (UINT index = 0; index < desc->NumSubobjects; ++index) {
    if (desc->pSubobjects[index].Type == D3D12_STATE_SUBOBJECT_TYPE_RAYTRACING_PIPELINE_CONFIG1) {
      pipelines_asked.push_back(*static_cast<const D3D12_RAYTRACING_PIPELINE_CONFIG1*>(desc->pSubobjects[index].pDesc));
    }
  }
  return real_create(self, desc, wanted, made);
}

// An object whose method table is a copy (to the end of its memory at most) with one entry replaced, while this stands.
class [[maybe_unused]] ReplacedMethod {
 public:
  ReplacedMethod(IUnknown* object, size_t place, void* method) : object_(reinterpret_cast<void***>(object)), table_(*object_) {
    MEMORY_BASIC_INFORMATION memory = {};
    VirtualQuery(table_, &memory, sizeof(memory));
    std::memcpy(copy_.data(), table_, std::min<size_t>(sizeof(copy_), static_cast<uint8_t*>(memory.BaseAddress) + memory.RegionSize - reinterpret_cast<uint8_t*>(table_)));
    copy_[place] = method;
    *object_ = copy_.data();
  }
  ReplacedMethod(const ReplacedMethod&) = delete;
  ReplacedMethod& operator=(const ReplacedMethod&) = delete;
  ~ReplacedMethod() { *object_ = table_; }
  [[nodiscard]] void* Real(size_t place) const { return table_[place]; }

 private:
  void*** object_;
  void** table_;
  std::array<void*, 512> copy_ = {};
};

}  // namespace

int main(int argc, [[maybe_unused]] char** argv) {
  using twattila::dlaa_helper::MakeRootSignature;
  if (argc < 2) return 2;
  // Two devices as the helper makes the rays' (rt_d3d12.hpp Initialize).
  ComPtr<ID3D12SDKConfiguration1> configuration;
  ComPtr<ID3D12DeviceFactory> factory;
  ComPtr<ID3D12Device> device;
  ComPtr<ID3D12Device> second;
  const ComPtr<IDXGIAdapter1> adapter = tw_test::Adapter();
  if (adapter == nullptr || FAILED(D3D12GetInterface(twattila::dlaa_helper::SDK_CONFIGURATION, IID_PPV_ARGS(&configuration)))
      || FAILED(configuration->CreateDeviceFactory(twattila::dlaa_helper::AGILITY_SDK_VERSION, twattila::dlaa_helper::AGILITY_SDK_PATH, IID_PPV_ARGS(&factory)))
      || FAILED(factory->SetFlags(D3D12_DEVICE_FACTORY_FLAG_DISALLOW_STORING_NEW_DEVICE_AS_SINGLETON))
      || FAILED(factory->CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device)))
      || FAILED(factory->CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&second))) || device == second) {
    std::puts("FAIL setup: no two devices of the Agility SDK");
    return 2;
  }
  twattila::dlaa_helper::other_device = second.Get();

  // The rays' root signature in its shape (rt_d3d12.hpp: 16 parameters of 64 words, ten samplers), with one range in each of its two tables.
  constexpr D3D12_DESCRIPTOR_RANGE READ = {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = 24, .BaseShaderRegister = 0, .RegisterSpace = 5};
  constexpr D3D12_DESCRIPTOR_RANGE TEXTURES = {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = UINT_MAX, .BaseShaderRegister = 0, .RegisterSpace = 6};
  const auto constants = [](UINT place, UINT count) {
    return D3D12_ROOT_PARAMETER{.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS, .Constants = {.ShaderRegister = place, .Num32BitValues = count}};
  };
  const auto view = [](D3D12_ROOT_PARAMETER_TYPE type, UINT place, UINT space = 0) {
    return D3D12_ROOT_PARAMETER{.ParameterType = type, .Descriptor = {.ShaderRegister = place, .RegisterSpace = space}};
  };
  const auto table = [](const D3D12_DESCRIPTOR_RANGE& range) {
    return D3D12_ROOT_PARAMETER{.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, .DescriptorTable = {.NumDescriptorRanges = 1, .pDescriptorRanges = &range}};
  };
  const std::array parameters = {
      view(D3D12_ROOT_PARAMETER_TYPE_SRV, 0), table(READ), constants(0, 12), constants(1, 8), view(D3D12_ROOT_PARAMETER_TYPE_SRV, 8),
      view(D3D12_ROOT_PARAMETER_TYPE_UAV, 6), view(D3D12_ROOT_PARAMETER_TYPE_UAV, 7), view(D3D12_ROOT_PARAMETER_TYPE_UAV, 8), constants(2, 20),
      view(D3D12_ROOT_PARAMETER_TYPE_CBV, 3), view(D3D12_ROOT_PARAMETER_TYPE_CBV, 4), view(D3D12_ROOT_PARAMETER_TYPE_SRV, 15),
      view(D3D12_ROOT_PARAMETER_TYPE_UAV, 0, 1), view(D3D12_ROOT_PARAMETER_TYPE_SRV, 18), view(D3D12_ROOT_PARAMETER_TYPE_CBV, 6), table(TEXTURES)};
  std::array<D3D12_STATIC_SAMPLER_DESC, 10> samplers = {};
  for (UINT index = 0; index < samplers.size(); ++index) {
    samplers[index] = {.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D12_TEXTURE_ADDRESS_MODE_BORDER, .AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
                       .AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP, .MaxLOD = D3D12_FLOAT32_MAX, .ShaderRegister = index};
  }
  const auto desc = [&](D3D12_ROOT_SIGNATURE_FLAGS flags) {
    return D3D12_ROOT_SIGNATURE_DESC{.NumParameters = static_cast<UINT>(parameters.size()), .pParameters = parameters.data(),
                                     .NumStaticSamplers = static_cast<UINT>(samplers.size()), .pStaticSamplers = samplers.data(), .Flags = flags};
  };
  constexpr D3D12_ROOT_SIGNATURE_FLAGS RAYS = D3D12_ROOT_SIGNATURE_FLAG_SAMPLER_HEAP_DIRECTLY_INDEXED;

#if defined(CONTROL_ROOT_SIGNATURE_BOTH_WAYS)
  export_is_old = false;
  for (const auto& [name, changes] : {std::pair{"B1 both cores pack the same", false}, std::pair{"B2 another description in the second packing", true}}) {
    export_changes = changes;
    export_calls = 0;
    std::string why;
    ComPtr<ID3D12RootSignature> made;
    const HRESULT result = MakeRootSignature(device.Get(), desc(RAYS), &made, &why);
    Row(name, export_calls == 1 && (changes ? (result == E_FAIL && why == "other bytes") : (SUCCEEDED(result) && made != nullptr && why.empty())),
        std::format("0x{:08X}, export called {} times, why '{}'", static_cast<uint32_t>(result), export_calls, why));
  }
#else
  {
    ComPtr<ID3D12DeviceConfiguration> core;
    const UINT own = SUCCEEDED(device.As(&core)) ? core->GetDesc().SDKVersion : 0;
    // By its whole path: the name alone gives the SDK's, which is loaded already.
    std::array<wchar_t, MAX_PATH> system = {};
    GetSystemDirectoryW(system.data(), static_cast<UINT>(system.size()));
    const HMODULE windows_core = LoadLibraryW((std::filesystem::path(system.data()) / L"D3D12Core.dll").c_str());
    const auto* version = (windows_core != nullptr) ? reinterpret_cast<const UINT*>(GetProcAddress(windows_core, "D3D12SDKVersion")) : nullptr;
    Row("R1 two cores", own >= twattila::dlaa_helper::AGILITY_SDK_VERSION, std::format("the device's {}, Windows' own {} (a report)", own, version != nullptr ? *version : 0));
  }
  {
    export_calls = 0;
    ComPtr<ID3DBlob> packed;
    ComPtr<ID3DBlob> words;
    const D3D12_ROOT_SIGNATURE_DESC rays = desc(RAYS);
    const HRESULT result = OldCore(&rays, D3D_ROOT_SIGNATURE_VERSION_1, &packed, &words);
    Row("R2 the fault", result == E_INVALIDARG && packed == nullptr && words != nullptr && export_calls == 1,
        std::format("today's form with an old core: 0x{:08X}", static_cast<uint32_t>(result)));
  }
  const auto make = [&](const char* name, D3D12_ROOT_SIGNATURE_FLAGS flags, bool must_be_made, uint32_t must_call, std::string_view must_say) {
    export_calls = 0;
    std::string why;
    ComPtr<ID3D12RootSignature> made;
    ComPtr<ID3D12Device> owner;
    const HRESULT result = MakeRootSignature(device.Get(), desc(flags), &made, &why);
    const bool ours = made != nullptr && SUCCEEDED(made->GetDevice(IID_PPV_ARGS(&owner))) && owner == device;
    Row(name, SUCCEEDED(result) == must_be_made && ours == must_be_made && export_calls == must_call
                  && (must_be_made ? why.empty() : (why.find(must_say) != std::string::npos && why.find('\n') == std::string::npos)),
        std::format("0x{:08X}, on our device: {}, export called {} times, why '{}'", static_cast<uint32_t>(result), ours, export_calls, why));
  };
  make("R3 the cure", RAYS, true, 0, "");
  make("R4 old flags", D3D12_ROOT_SIGNATURE_FLAG_NONE, true, 0, "");
  {
    const ReplacedMethod without(device.Get(), 0, reinterpret_cast<void*>(&QueryWithoutConfiguration));
    real_query = reinterpret_cast<QueryInterfaceCall>(without.Real(0));
    make("R5 no interface, old flags", D3D12_ROOT_SIGNATURE_FLAG_NONE, true, 1, "");
    make("R5 no interface, 0x800", RAYS, false, 1, "0x80070057 Unsupported bit-flag set");
  }
  make("R6 unknown bit", static_cast<D3D12_ROOT_SIGNATURE_FLAGS>(1u << 30), false, 0, "root signature flags");
  {
    ComPtr<ID3D12Device5> rays;
    ComPtr<ID3D12RootSignature> signature;
    std::ifstream file((argc > 2) ? argv[2] : "", std::ios::binary);
    const std::vector<char> code((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    std::array<uint8_t, D3D12_SHADER_IDENTIFIER_SIZE_IN_BYTES> record = {};
    ComPtr<ID3D12StateObject> made;
    HRESULT result = E_FAIL;
    if (!code.empty() && SUCCEEDED(device.As(&rays)) && SUCCEEDED(MakeRootSignature(device.Get(), desc(RAYS), &signature, nullptr))) {
      const ReplacedMethod noting(rays.Get(), CREATE_STATE_OBJECT, reinterpret_cast<void*>(&NoteStateObject));
      real_create = reinterpret_cast<CreateStateObjectCall>(noting.Real(CREATE_STATE_OBJECT));
      made = twattila::dlaa_helper::MakeRayGeneration(rays.Get(), signature.Get(), {reinterpret_cast<const unsigned char*>(code.data()), code.size()}, L"RayGen", record.data(), &result);
    }
    const bool noted = pipelines_asked.size() == 1;
    Row("P1 a ray generation shader's pipeline",
        noted && made != nullptr && pipelines_asked[0].Flags == D3D12_RAYTRACING_PIPELINE_FLAG_NONE && pipelines_asked[0].MaxTraceRecursionDepth == 0,
        std::format("0x{:08X}, asked for {} times, flags 0x{:X}, depth {}", static_cast<uint32_t>(result), pipelines_asked.size(),
                    noted ? static_cast<uint32_t>(pipelines_asked[0].Flags) : 0u, noted ? pipelines_asked[0].MaxTraceRecursionDepth : 0u));
  }
  {
    const auto count = [](const std::string& text, std::string_view wanted) {
      uint32_t found = 0;
      for (size_t at = text.find(wanted); at != std::string::npos; at = text.find(wanted, at + 1)) ++found;
      return found;
    };
    uint32_t exports = 0;
    uint32_t places = 0;
    for (const auto& file : std::filesystem::directory_iterator(argv[1])) {
      const std::filesystem::path& path = file.path();
      if ((path.extension() != ".hpp" && path.extension() != ".cpp" && path.extension() != ".h") || path.filename() == "root_signature.hpp") continue;
      std::ifstream stream(path, std::ios::binary);
      const std::string text((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
      exports += count(text, "SerializeRootSignature(") + count(text, "SerializeVersionedRootSignature(");  // Microsoft's D3DX12 one packs by the export too
      places += count(text, "MakeRootSignature(");
    }
    Row("R7 places", exports == 0 && places == 9, std::format("the export called {} times outside root_signature.hpp, MakeRootSignature {} times (0, 9)", exports, places));
  }
#endif
  std::printf("%s: %d rows failed\n", failed == 0 ? "PASS" : "FAIL", failed);
  return failed == 0 ? 0 : 1;
}
