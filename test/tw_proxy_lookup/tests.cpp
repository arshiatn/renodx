// utils::directx::TryNativeFromReShadeProxy (src/utils/directx.hpp), called with get_native() per draw by many add-ons, on
// the graphics card. The unwrap queries that reach the runtime's own QueryInterface are counted (Detours).
// 1. The runtime's immediate context, a deferred one and the device: left as they are, the runtime never asked (before:
//    a failing QueryInterface every call).
// 2. A proxy from a d3d11.dll that is not the system's, loaded before it (decoy.cpp, ReShade installed under that name):
//    replaced by the object it stands for, no reference kept.
// 3. A third-party wrapper that forwards its queries: over a proxy the answer is the proxied object, over the runtime's
//    own context it is left as it is and the runtime is asked, as before.
// 4. Null arguments.
// The exe does not import d3d11.dll: the decoy must come first.
#include <windows.h>

#include <d3d11.h>
#include <detours.h>
#include <wrl/client.h>

#include <array>
#include <cstdio>
#include <filesystem>
#include <string>

#include "src/utils/directx.hpp"
#include "test/tw_device.hpp"

using Microsoft::WRL::ComPtr;
namespace directx = renodx::utils::directx;

#define CHECK(x)                                         \
  do {                                                   \
    if (!(x)) {                                          \
      std::printf("FAIL line %d: %s\n", __LINE__, #x);   \
      return 1;                                          \
    }                                                    \
  } while (false)

namespace {

using QueryFunction = HRESULT(STDMETHODCALLTYPE*)(IUnknown*, REFIID, void**);

int unwrap_queries = 0;

// One hook per distinct QueryInterface of the runtime's three objects.
template <int INDEX>
struct Hook {
  inline static QueryFunction original = nullptr;
  static HRESULT STDMETHODCALLTYPE Query(IUnknown* object, REFIID iid, void** result) {
    if (iid == __uuidof(directx::ReShadeRetrieveBaseInterface)) ++unwrap_queries;
    return original(object, iid, result);
  }
};

QueryFunction QueryOf(IUnknown* object) { return **reinterpret_cast<QueryFunction**>(object); }

template <int INDEX>
void Attach(QueryFunction function) {
  Hook<INDEX>::original = function;
  DetourAttach(reinterpret_cast<void**>(&Hook<INDEX>::original), reinterpret_cast<void*>(&Hook<INDEX>::Query));
}

struct Wrapper final : IUnknown {
  IUnknown* inner = nullptr;

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** object) override { return inner->QueryInterface(iid, object); }
  ULONG STDMETHODCALLTYPE AddRef() override { return 1u; }
  ULONG STDMETHODCALLTYPE Release() override { return 1u; }
};

ULONG References(IUnknown* object) {
  object->AddRef();
  return object->Release();
}

}  // namespace

int main() {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  CHECK(GetModuleHandleW(L"d3d11.dll") == nullptr);
  std::wstring exe(MAX_PATH, L'\0');
  exe.resize(GetModuleFileNameW(nullptr, exe.data(), MAX_PATH));
  HMODULE decoy = LoadLibraryW((std::filesystem::path(exe).parent_path() / L"decoy" / L"d3d11.dll").c_str());
  CHECK(decoy != nullptr);
  std::wstring system(MAX_PATH, L'\0');
  system.resize(GetSystemDirectoryW(system.data(), MAX_PATH));
  HMODULE runtime = LoadLibraryW((system + L"\\d3d11.dll").c_str());
  CHECK(runtime != nullptr && runtime != decoy);
  std::printf("GetModuleHandleW(d3d11.dll) is %s\n", GetModuleHandleW(L"d3d11.dll") == decoy ? "the decoy" : "the system's");

  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> immediate;
  const auto create = reinterpret_cast<decltype(&D3D11CreateDevice)>(GetProcAddress(runtime, "D3D11CreateDevice"));
  CHECK(SUCCEEDED(create(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0u, nullptr, 0u, D3D11_SDK_VERSION, &device, nullptr, &immediate)));
  ComPtr<ID3D11DeviceContext> deferred;
  CHECK(SUCCEEDED(device->CreateDeferredContext(0u, &deferred)));

  const auto immediate_query = QueryOf(immediate.Get());
  const auto deferred_query = QueryOf(deferred.Get());
  const auto device_query = QueryOf(device.Get());
  DetourTransactionBegin();
  DetourUpdateThread(GetCurrentThread());
  Attach<0>(immediate_query);
  if (deferred_query != immediate_query) Attach<1>(deferred_query);
  if (device_query != immediate_query && device_query != deferred_query) Attach<2>(device_query);
  CHECK(DetourTransactionCommit() == NO_ERROR);
  // The counter sees the runtime's queries.
  ComPtr<directx::ReShadeRetrieveBaseInterface> none;
  for (IUnknown* object : std::array<IUnknown*, 3>{immediate.Get(), deferred.Get(), device.Get()}) {
    CHECK(FAILED(object->QueryInterface(none.GetAddressOf())));
  }
  CHECK(unwrap_queries == 3);

  // 1.
  unwrap_queries = 0;
  const auto kept = [](auto* object) {
    auto* native = object;
    return !directx::TryNativeFromReShadeProxy(&native) && native == object;
  };
  for (int call = 0; call < 100; ++call) {
    CHECK(kept(immediate.Get()) && kept(deferred.Get()) && kept(device.Get()));
  }
  std::printf("1. 300 calls with the runtime's own objects: %d unwrap queries reached it\n", unwrap_queries);
  const int queries_own = unwrap_queries;

  // 2.
  IUnknown* const proxy = reinterpret_cast<IUnknown* (*)(IUnknown*)>(GetProcAddress(decoy, "MakeProxy"))(immediate.Get());
  const ULONG references = References(immediate.Get());
  IUnknown* unwrapped = proxy;
  CHECK(directx::TryNativeFromReShadeProxy(&unwrapped));
  CHECK(unwrapped == immediate.Get() && References(immediate.Get()) == references);
  std::printf("2. a proxy from the decoy d3d11.dll: unwrapped, references %lu\n", references);

  // 3.
  Wrapper wrapper;
  wrapper.inner = proxy;
  IUnknown* wrapped = &wrapper;
  CHECK(directx::TryNativeFromReShadeProxy(&wrapped) && wrapped == immediate.Get());
  wrapper.inner = immediate.Get();
  unwrap_queries = 0;
  wrapped = &wrapper;
  CHECK(!directx::TryNativeFromReShadeProxy(&wrapped) && wrapped == &wrapper && unwrap_queries == 1);
  CHECK(References(immediate.Get()) == references);
  std::printf("3. a forwarding wrapper: over the proxy unwrapped, over the runtime's context kept\n");

  // 4.
  ID3D11DeviceContext* null_context = nullptr;
  CHECK(!directx::TryNativeFromReShadeProxy(&null_context) && null_context == nullptr);
  CHECK(!directx::TryNativeFromReShadeProxy(static_cast<ID3D11DeviceContext**>(nullptr)));

  CHECK(queries_own == 0);
  std::printf("PASS\n");
  return 0;
}
