/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <d3d12.h>
#include <wrl/client.h>

#include <cstdint>
#include <format>
#include <string>
#if defined(CONTROL_ROOT_SIGNATURE_BOTH_WAYS)
#include <cstring>
#endif

namespace twattila::dlaa_helper {

// `desc` packed by the D3D12 core that made `device`, and made there. The export D3D12SerializeRootSignature packs with the process's
// global core, Windows' own here: on Windows 10 that one is older than the Agility SDK's of the rays' device and refuses what came
// later (SAMPLER_HEAP_DIRECTLY_INDEXED) [spec: DirectX-Specs d3d/IndependentDevices.md "ID3D12DeviceConfiguration"]. A device
// without that interface comes from Windows' own core, and the export packs with that same one [NV: nvpro_core2 nvdx12/pipeline.cpp:45, by the
// export always] [OURS OP-653: the order of the two]. `why` (optional): D3D12's words.
// Lab words (test/tw_root_signature, never a player's): CONTROL_ROOT_SIGNATURE_BOTH_WAYS packs by the export too and fails on other bytes;
// CONTROL_ROOT_SIGNATURE_OLD_CORE refuses what the packer of Windows 10 2004 does not know (its last flag is 0x200).
inline HRESULT MakeRootSignature(ID3D12Device* device, const D3D12_ROOT_SIGNATURE_DESC& desc, ID3D12RootSignature** made, std::string* why = nullptr) {
#if defined(CONTROL_ROOT_SIGNATURE_OLD_CORE)
  if ((desc.Flags & ~0x3FF) != 0) {
    if (why != nullptr) {
      *why = std::format("0x{:08X} Unsupported bit-flag set (root signature flags {:x})", static_cast<uint32_t>(E_INVALIDARG), static_cast<uint32_t>(desc.Flags));
    }
    return E_INVALIDARG;
  }
#endif
  Microsoft::WRL::ComPtr<ID3D12DeviceConfiguration> core;
  Microsoft::WRL::ComPtr<ID3DBlob> packed;
  Microsoft::WRL::ComPtr<ID3DBlob> words;
  HRESULT result = S_OK;
  if (SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(core.GetAddressOf())))) {
    const D3D12_VERSIONED_ROOT_SIGNATURE_DESC versioned = {.Version = D3D_ROOT_SIGNATURE_VERSION_1_0, .Desc_1_0 = desc};
    result = core->SerializeVersionedRootSignature(&versioned, packed.GetAddressOf(), words.GetAddressOf());
  } else {
    result = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, packed.GetAddressOf(), words.GetAddressOf());
  }
#if defined(CONTROL_ROOT_SIGNATURE_BOTH_WAYS)
  if (Microsoft::WRL::ComPtr<ID3DBlob> exported; SUCCEEDED(result)
                                                 && (FAILED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, exported.GetAddressOf(), nullptr))
                                                     || exported->GetBufferSize() != packed->GetBufferSize()
                                                     || std::memcmp(exported->GetBufferPointer(), packed->GetBufferPointer(), packed->GetBufferSize()) != 0)) {
    if (why != nullptr) {
      *why = "other bytes";
    }
    return E_FAIL;
  }
#endif
  if (SUCCEEDED(result)) {
    result = device->CreateRootSignature(0, packed->GetBufferPointer(), packed->GetBufferSize(), IID_PPV_ARGS(made));
  }
  if (FAILED(result) && why != nullptr) {
    *why = std::format("0x{:08X}{}{}", static_cast<uint32_t>(result), words ? " " : "", words ? static_cast<const char*>(words->GetBufferPointer()) : "");
    std::erase(*why, '\n');  // D3D12 ends its words with one
  }
  return result;
}

}  // namespace twattila::dlaa_helper
