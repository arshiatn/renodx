// Intel's libxess_fg.dll for the test's folder: every call the helper makes goes on to the real one; the factory its swap chain is
// made with is watched (watch.hpp).
#include "./watch.hpp"
#define XEFG_SWAPCHAIN_EXPORT_API
#include <xess_fg/xefg_swapchain_d3d12.h>

#define ON(name) __pragma(comment(linker, "/export:" #name "=real_libxess_fg." #name))
ON(xefgSwapChainD3D12CreateContext)
ON(xefgSwapChainD3D12GetSwapChainPtr)
ON(xefgSwapChainD3D12TagFrameResource)
ON(xefgSwapChainTagFrameConstants)
ON(xefgSwapChainSetEnabled)
ON(xefgSwapChainSetPresentId)
ON(xefgSwapChainGetLastPresentStatus)
ON(xefgSwapChainGetProperties)
ON(xefgSwapChainSetNumInterpolatedFrames)
ON(xefgSwapChainSetUiCompositionState)
ON(xefgSwapChainSetLatencyReduction)
ON(xefgSwapChainSetLoggingCallback)
ON(xefgSwapChainGetVersion)
ON(xefgSwapChainEnableDebugFeature)
ON(xefgSwapChainDestroy)

extern "C" xefg_swapchain_result_t xefgSwapChainD3D12InitFromSwapChainDesc(xefg_swapchain_handle_t context, HWND window, const DXGI_SWAP_CHAIN_DESC1* desc,
                                                                           const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* screen, ID3D12CommandQueue* queue, IDXGIFactory2* factory,
                                                                           const xefg_swapchain_d3d12_init_params_t* parameters) {
  static const auto real = reinterpret_cast<decltype(&xefgSwapChainD3D12InitFromSwapChainDesc)>(
      GetProcAddress(watch::Real(L"real_libxess_fg.dll"), "xefgSwapChainD3D12InitFromSwapChainDesc"));
  watch::Factory(factory);
  return real(context, window, desc, screen, queue, factory, parameters);
}
