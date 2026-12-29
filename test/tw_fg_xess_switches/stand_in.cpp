// A stand-in for Intel's libxess_fg.dll and libxell.dll (run.ps1 copies it to both names, in the test's folder only): it
// generates nothing, its swap chain is DXGI's own. It writes each call the helper makes into RENODX_TW_TEST_XEFG_CALLS and
// refuses the call that RENODX_TW_TEST_XEFG_REFUSE names: "<call> <code> <times>".
#define XEFG_SWAPCHAIN_EXPORT_API
#define XELL_EXPORT_API
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include "../no_dialogs.hpp"
#include <xell/xell_d3d12.h>
#include <xess_fg/xefg_swapchain_d3d12.h>
#include <xess_fg/xefg_swapchain_debug.h>

namespace {

Microsoft::WRL::ComPtr<IDXGISwapChain4> chain;
int context_object = 0;

template <typename... Values>
void Write(const char* format, Values... values) {
  static FILE* const calls = std::fopen(std::getenv("RENODX_TW_TEST_XEFG_CALLS"), "a");
  std::fprintf(calls, format, values...);
  std::fflush(calls);
}

// The code of the call's refusal, or success.
xefg_swapchain_result_t Asked(const char* call) {
  static char refused[32] = {};
  static int code = 0;
  static int times = 0;
  static const bool read = [] {
    const char* text = std::getenv("RENODX_TW_TEST_XEFG_REFUSE");
    return text != nullptr && sscanf_s(text, "%31s %d %d", refused, static_cast<unsigned>(sizeof(refused)), &code, &times) == 3;
  }();
  if (!read || times <= 0 || std::strcmp(call, refused) != 0) return XEFG_SWAPCHAIN_RESULT_SUCCESS;
  --times;
  return static_cast<xefg_swapchain_result_t>(code);
}

xefg_swapchain_result_t Answer(const char* call, uint32_t value) {
  const xefg_swapchain_result_t result = Asked(call);
  Write("%s %u %s\n", call, value, (result != XEFG_SWAPCHAIN_RESULT_SUCCESS ? "refused" : "taken"));
  return result;
}

}  // namespace

extern "C" {

xefg_swapchain_result_t xefgSwapChainD3D12CreateContext(ID3D12Device*, xefg_swapchain_handle_t* handle) {
  *handle = reinterpret_cast<xefg_swapchain_handle_t>(&context_object);
  return Answer("create", 0);
}
xefg_swapchain_result_t xefgSwapChainD3D12InitFromSwapChainDesc(xefg_swapchain_handle_t, HWND window, const DXGI_SWAP_CHAIN_DESC1* desc,
                                                                const DXGI_SWAP_CHAIN_FULLSCREEN_DESC*, ID3D12CommandQueue* queue,
                                                                IDXGIFactory2* factory, const xefg_swapchain_d3d12_init_params_t*) {
  Microsoft::WRL::ComPtr<IDXGISwapChain1> made;
  if (FAILED(factory->CreateSwapChainForHwnd(queue, window, desc, nullptr, nullptr, &made)) || FAILED(made.As(&chain))) return XEFG_SWAPCHAIN_RESULT_ERROR_UNKNOWN;
  return XEFG_SWAPCHAIN_RESULT_SUCCESS;
}
xefg_swapchain_result_t xefgSwapChainD3D12GetSwapChainPtr(xefg_swapchain_handle_t, REFIID id, void** object) {
  return SUCCEEDED(chain->QueryInterface(id, object)) ? XEFG_SWAPCHAIN_RESULT_SUCCESS : XEFG_SWAPCHAIN_RESULT_ERROR_UNKNOWN;
}
xefg_swapchain_result_t xefgSwapChainD3D12TagFrameResource(xefg_swapchain_handle_t, ID3D12CommandList*, uint32_t frame, const xefg_swapchain_d3d12_resource_data_t* data) {
  const xefg_swapchain_result_t result = Asked("tag");
  const char* kind = (data->type == XEFG_SWAPCHAIN_RES_HUDLESS_COLOR ? "hudless" : "other");
  Write("tag %u %s\n", frame, (result != XEFG_SWAPCHAIN_RESULT_SUCCESS ? "refused" : kind));
  return result;
}
xefg_swapchain_result_t xefgSwapChainTagFrameConstants(xefg_swapchain_handle_t, uint32_t frame, const xefg_swapchain_frame_constant_data_t* constants) {
  if (const xefg_swapchain_result_t result = Asked("constants"); result != XEFG_SWAPCHAIN_RESULT_SUCCESS) {
    Write("constants %u refused\n", frame);
    return result;
  }
  const float* place = constants->viewMatrix + 12;
  Write("constants %u %u %.3f,%.3f,%.3f\n", frame, constants->resetHistory, place[0], place[1], place[2]);
  return XEFG_SWAPCHAIN_RESULT_SUCCESS;
}
xefg_swapchain_result_t xefgSwapChainSetEnabled(xefg_swapchain_handle_t, uint32_t enable) { return Answer("enable", enable); }
xefg_swapchain_result_t xefgSwapChainSetUiCompositionState(xefg_swapchain_handle_t, xefg_swapchain_ui_composition_state_t state) {
  return Answer("ui", (state == XEFG_SWAPCHAIN_UI_COMPOSITION_STATE_ENABLED ? 1u : 0u));
}
xefg_swapchain_result_t xefgSwapChainSetNumInterpolatedFrames(xefg_swapchain_handle_t, uint32_t frames) { return Answer("frames", frames); }
xefg_swapchain_result_t xefgSwapChainSetPresentId(xefg_swapchain_handle_t, uint32_t frame) { return Answer("present", frame); }
xefg_swapchain_result_t xefgSwapChainGetLastPresentStatus(xefg_swapchain_handle_t, xefg_swapchain_present_status_t* status) {
  *status = {.framesPresented = 2, .frameGenResult = XEFG_SWAPCHAIN_RESULT_SUCCESS, .isFrameGenEnabled = 1};
  return XEFG_SWAPCHAIN_RESULT_SUCCESS;
}
xefg_swapchain_result_t xefgSwapChainGetProperties(xefg_swapchain_handle_t, xefg_swapchain_properties_t* properties) {
  *properties = {.maxSupportedInterpolations = 3};
  return XEFG_SWAPCHAIN_RESULT_SUCCESS;
}
xefg_swapchain_result_t xefgSwapChainSetLatencyReduction(xefg_swapchain_handle_t, void*) { return XEFG_SWAPCHAIN_RESULT_SUCCESS; }
xefg_swapchain_result_t xefgSwapChainSetLoggingCallback(xefg_swapchain_handle_t, xefg_swapchain_logging_level_t, xefg_swapchain_app_log_callback_t, void*) {
  return XEFG_SWAPCHAIN_RESULT_SUCCESS;
}
xefg_swapchain_result_t xefgSwapChainGetVersion(xefg_swapchain_version_t* version) {
  *version = {};
  return XEFG_SWAPCHAIN_RESULT_SUCCESS;
}
xefg_swapchain_result_t xefgSwapChainEnableDebugFeature(xefg_swapchain_handle_t, xefg_swapchain_debug_feature_t, uint32_t, void*) { return XEFG_SWAPCHAIN_RESULT_SUCCESS; }
xefg_swapchain_result_t xefgSwapChainDestroy(xefg_swapchain_handle_t) {
  chain.Reset();
  return Answer("destroy", 0);
}

xell_result_t xellD3D12CreateContext(ID3D12Device*, xell_context_handle_t* handle) {
  *handle = reinterpret_cast<xell_context_handle_t>(&context_object);
  return XELL_RESULT_SUCCESS;
}
xell_result_t xellDestroyContext(xell_context_handle_t) { return XELL_RESULT_SUCCESS; }
xell_result_t xellSetLoggingCallback(xell_context_handle_t, xell_logging_level_t, xell_app_log_callback_t) { return XELL_RESULT_SUCCESS; }
xell_result_t xellSetSleepMode(xell_context_handle_t, const xell_sleep_params_t*) { return XELL_RESULT_SUCCESS; }
xell_result_t xellSleep(xell_context_handle_t, uint32_t) { return XELL_RESULT_SUCCESS; }
xell_result_t xellAddMarkerData(xell_context_handle_t, uint32_t, xell_latency_marker_type_t) { return XELL_RESULT_SUCCESS; }

}  // extern "C"
