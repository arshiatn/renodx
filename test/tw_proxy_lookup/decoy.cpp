// A d3d11.dll that is not the system's, as ReShade is installed in many games: its proxy answers ReShade's unwrap query
// with the object it stands for (external/reshade/source/d3d11/d3d11_device_context.cpp QueryInterface).
#include <windows.h>

#include <unknwn.h>

namespace {

constexpr GUID UNWRAP = {0x7F2C9A11, 0x3B4E, 0x4D6A, {0x81, 0x2F, 0x5E, 0x9C, 0xD3, 0x7A, 0x1B, 0x42}};

struct Proxy final : IUnknown {
  IUnknown* original = nullptr;

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID iid, void** object) override {
    if (iid == UNWRAP) {
      original->AddRef();
      *object = original;
      return S_OK;
    }
    return original->QueryInterface(iid, object);
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return 1u; }
  ULONG STDMETHODCALLTYPE Release() override { return 1u; }
};

}  // namespace

extern "C" __declspec(dllexport) IUnknown* MakeProxy(IUnknown* original) {
  static Proxy proxy;
  proxy.original = original;
  return &proxy;
}
