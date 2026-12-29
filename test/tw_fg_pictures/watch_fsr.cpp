// AMD's loader (amd_fidelityfx_loader_dx12.dll) for the test's folder: every call goes on to the real one; the factory its frame
// generation makes the swap chain with is watched (watch.hpp). So is every factory of the process from its first call on: the test
// has DLSS Frame Generation's chain copied by running FSR's upscaler, which loads this library, before that chain is made.
#define FFX_API_ENTRY __declspec(dllexport)
#define _WINDOWS  // ffx_api_loader.h loads nothing without it
#include "./watch.hpp"
#include <dx12/ffx_api_dx12.h>
#include <dx12/ffx_api_framegeneration_dx12.h>
#include <ffx_api_loader.h>
#include <ffx_framegeneration.h>

static const ffxFunctions& Real() {
  static const ffxFunctions functions = [] {
    ffxFunctions loaded = {};
    ffxLoadFunctions(&loaded, watch::Real(L"real_amd_fidelityfx_loader_dx12.dll"));
    watch::ComPtr<IDXGIFactory2> factory;
    if (SUCCEEDED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)))) watch::Factory(factory.Get());
    return loaded;
  }();
  return functions;
}

extern "C" {
__declspec(dllexport) ffxReturnCode_t ffxCreateContext(ffxContext* context, ffxCreateContextDescHeader* desc, const ffxAllocationCallbacks* memory) {
  if (desc->type == FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATIONSWAPCHAIN_FOR_HWND_DX12) {
    watch::Factory(reinterpret_cast<ffxCreateContextDescFrameGenerationSwapChainForHwndDX12*>(desc)->dxgiFactory);
  }
  return Real().CreateContext(context, desc, memory);
}
__declspec(dllexport) ffxReturnCode_t ffxDestroyContext(ffxContext* context, const ffxAllocationCallbacks* memory) { return Real().DestroyContext(context, memory); }
// RENODX_TW_TEST_FSR_HUD, the planted faults of the HUD's own picture: "none" leaves it out, "straight" has it taken as not multiplied.
__declspec(dllexport) ffxReturnCode_t ffxConfigure(ffxContext* context, const ffxConfigureDescHeader* desc) {
  static const std::wstring fault = watch::Environment(L"RENODX_TW_TEST_FSR_HUD");
  if (!fault.empty() && desc->type == FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATIONSWAPCHAIN_REGISTERUIRESOURCE_DX12) {
    auto changed = *reinterpret_cast<const ffxConfigureDescFrameGenerationSwapChainRegisterUiResourceDX12*>(desc);
    if (fault == L"none") {
      changed.uiResource = {};
      changed.flags = 0;
    } else {
      changed.flags &= ~static_cast<uint32_t>(FFX_FRAMEGENERATION_UI_COMPOSITION_FLAG_USE_PREMUL_ALPHA);
    }
    return Real().Configure(context, &changed.header);
  }
  return Real().Configure(context, desc);
}
__declspec(dllexport) ffxReturnCode_t ffxQuery(ffxContext* context, ffxQueryDescHeader* desc) { return Real().Query(context, desc); }
__declspec(dllexport) ffxReturnCode_t ffxDispatch(ffxContext* context, const ffxDispatchDescHeader* desc) { return Real().Dispatch(context, desc); }
}
