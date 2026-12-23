// In the helper's process, through the two proxies (watch_fsr.cpp, watch_xess.cpp): DXGI's own swap chain that AMD's or Intel's
// proxy chain presents with, so what is copied here is what the display would get. While the event RENODX_TW_TEST_PRESENTS_EVENT
// names is set, each presented buffer goes as raw rows (4 bytes a pixel) into RENODX_TW_TEST_PRESENTS\p_<n>.raw, written by a thread
// of its own: a Present that takes long makes XeSS drop the next picture.
#pragma once

#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <cstdint>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include "../no_dialogs.hpp"

namespace watch {

using Microsoft::WRL::ComPtr;

inline std::mutex mutex;
inline std::map<IUnknown*, ComPtr<ID3D12CommandQueue>> queues;  // of each chain made through the hooked factory
inline HRESULT(STDMETHODCALLTYPE* real_make)(IDXGIFactory2*, IUnknown*, HWND, const DXGI_SWAP_CHAIN_DESC1*, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC*, IDXGIOutput*, IDXGISwapChain1**);
inline HRESULT(STDMETHODCALLTYPE* real_present)(IDXGISwapChain*, UINT, UINT);
inline HRESULT(STDMETHODCALLTYPE* real_present1)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);

inline std::wstring Environment(const wchar_t* name) {
  std::wstring value(MAX_PATH, L'\0');
  value.resize(GetEnvironmentVariableW(name, value.data(), MAX_PATH));
  return value;
}

// A patched table is DXGI's own, the whole process's: this library then stays loaded. The helper unloads AMD's and Intel's once their
// upscaler or frame generation has been off for 10 s, and the next Present ran into the unloaded stand-in (12-23).
template <typename Function>
void Patch(void* object, size_t slot, Function replacement, Function* original) {
  HMODULE own = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, reinterpret_cast<LPCWSTR>(replacement), &own);
  void** entry = *static_cast<void***>(object) + slot;
  if (*entry == reinterpret_cast<void*>(replacement)) return;
  *original = reinterpret_cast<Function>(*entry);
  DWORD protection = 0;
  VirtualProtect(entry, sizeof(void*), PAGE_READWRITE, &protection);
  *entry = reinterpret_cast<void*>(replacement);
  VirtualProtect(entry, sizeof(void*), protection, &protection);
}

inline void Copy(IDXGISwapChain* shown) {
  static const HANDLE wanted = OpenEventW(SYNCHRONIZE, FALSE, Environment(L"RENODX_TW_TEST_PRESENTS_EVENT").c_str());
  if (wanted == nullptr || WaitForSingleObject(wanted, 0) != WAIT_OBJECT_0) return;
  const std::lock_guard lock(mutex);
  ComPtr<IUnknown> identity;
  ComPtr<IDXGISwapChain3> chain;
  shown->QueryInterface(IID_PPV_ARGS(&identity));
  const auto queue = queues.find(identity.Get());
  ComPtr<ID3D12Resource> buffer;
  ComPtr<ID3D12Device> device;
  if (queue == queues.end() || FAILED(shown->QueryInterface(IID_PPV_ARGS(&chain))) || FAILED(chain->GetBuffer(chain->GetCurrentBackBufferIndex(), IID_PPV_ARGS(&buffer)))) return;
  buffer->GetDevice(IID_PPV_ARGS(&device));
  const D3D12_RESOURCE_DESC desc = buffer->GetDesc();
  D3D12_PLACED_SUBRESOURCE_FOOTPRINT place = {};
  UINT64 bytes = 0;
  device->GetCopyableFootprints(&desc, 0, 1, 0, &place, nullptr, nullptr, &bytes);
  const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_READBACK};
  const D3D12_RESOURCE_DESC rows = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = bytes, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1,
                                    .SampleDesc = {.Count = 1}, .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
  ComPtr<ID3D12Resource> read;
  ComPtr<ID3D12CommandAllocator> allocator;
  ComPtr<ID3D12GraphicsCommandList> list;
  ComPtr<ID3D12Fence> fence;
  const D3D12_COMMAND_LIST_TYPE type = queue->second->GetDesc().Type;
  if (FAILED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &rows, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&read)))
      || FAILED(device->CreateCommandAllocator(type, IID_PPV_ARGS(&allocator))) || FAILED(device->CreateCommandList(0, type, allocator.Get(), nullptr, IID_PPV_ARGS(&list)))
      || FAILED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence)))) {
    return;
  }
  // PRESENT is COMMON: read as a copy source without a barrier, and COMMON again after the list.
  const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = read.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = place};
  const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = buffer.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
  list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
  list->Close();
  ID3D12CommandList* lists[] = {list.Get()};
  queue->second->ExecuteCommandLists(1, lists);
  queue->second->Signal(fence.Get(), 1);
  static uint32_t number = 0;
  std::thread([=, name = Environment(L"RENODX_TW_TEST_PRESENTS") + L"\\p_" + std::to_wstring(number++)] {
    fence->SetEventOnCompletion(1, nullptr);
    uint8_t* mapped = nullptr;
    if (FAILED(read->Map(0, nullptr, reinterpret_cast<void**>(&mapped)))) return;
    if (FILE* file = _wfopen((name + L".part").c_str(), L"wb"); file != nullptr) {
      for (UINT row = 0; row < desc.Height; ++row) std::fwrite(mapped + (static_cast<size_t>(row) * place.Footprint.RowPitch), 4, static_cast<size_t>(desc.Width), file);
      std::fclose(file);
      MoveFileW((name + L".part").c_str(), (name + L".raw").c_str());
    }
    read->Unmap(0, nullptr);
    // Keeps the list's memory until the card is done with it.
    (void)allocator;
    (void)list;
  }).detach();
}

// A desktop that no display shows makes DXGI answer "occluded"; XeSS then leaves out the next picture. On a display it is S_OK.
inline HRESULT Seen(HRESULT presented) { return (presented == DXGI_STATUS_OCCLUDED ? S_OK : presented); }

inline HRESULT STDMETHODCALLTYPE Present(IDXGISwapChain* chain, UINT interval, UINT flags) {
  if ((flags & DXGI_PRESENT_TEST) == 0) Copy(chain);
  return Seen(real_present(chain, interval, flags));
}

inline HRESULT STDMETHODCALLTYPE Present1(IDXGISwapChain1* chain, UINT interval, UINT flags, const DXGI_PRESENT_PARAMETERS* parameters) {
  if ((flags & DXGI_PRESENT_TEST) == 0) Copy(chain);
  return Seen(real_present1(chain, interval, flags, parameters));
}

inline HRESULT STDMETHODCALLTYPE Make(IDXGIFactory2* factory, IUnknown* device, HWND window, const DXGI_SWAP_CHAIN_DESC1* desc, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* screen,
                                      IDXGIOutput* output, IDXGISwapChain1** chain) {
  const HRESULT made = real_make(factory, device, window, desc, screen, output, chain);
  ComPtr<ID3D12CommandQueue> queue;
  if (SUCCEEDED(made) && SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&queue)))) {
    const std::lock_guard lock(mutex);
    ComPtr<IUnknown> identity;
    (*chain)->QueryInterface(IID_PPV_ARGS(&identity));
    queues[identity.Get()] = queue;
    Patch(*chain, 8, &Present, &real_present);
    Patch(*chain, 22, &Present1, &real_present1);
  }
  return made;
}

inline void Factory(IUnknown* factory) {
  if (ComPtr<IDXGIFactory2> factory2; SUCCEEDED(factory->QueryInterface(IID_PPV_ARGS(&factory2)))) Patch(factory2.Get(), 15, &Make, &real_make);
}

// The real library beside this one, `real_` before its name.
inline HMODULE Real(const wchar_t* name) {
  HMODULE own = nullptr;
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&Factory), &own);
  std::wstring path(MAX_PATH, L'\0');
  path.resize(GetModuleFileNameW(own, path.data(), MAX_PATH));
  return LoadLibraryExW((path.substr(0, path.find_last_of(L'\\') + 1) + name).c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
}

}  // namespace watch
