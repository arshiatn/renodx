// A stand-in for amd_fidelityfx_loader_dx12.dll and libxess.dll (run.ps1 copies it to both names, in the test's folder only): it makes no
// picture, notes what the helper's classes give it (maker.h) and throws, as AMD's Direct3D part does, where the test asks for it. Its swap
// chain is DXGI's own, its pictures kept over their present (FLIP_SEQUENTIAL) for the test to read.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#define FFX_API_ENTRY __declspec(dllexport)
#define XESS_SHARED_LIB
#define XESS_EXPORT_API
#include <dx12/ffx_api_dx12.h>
#include <dx12/ffx_api_framegeneration_dx12.h>
#include <ffx_framegeneration.h>
#include <ffx_upscale.h>
#include <xess/xess_d3d12.h>

#include "./maker.h"

namespace {

Maker maker;
int context_object = 0;
ffxDispatchDescFrameGeneration generation = {.header = {.type = FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATION}};
FfxApiFrameGenerationDispatchFunc generation_callback = nullptr;
void* generation_user = nullptr;

ID3D12Resource* Resource(const FfxApiResource& resource) { return static_cast<ID3D12Resource*>(resource.resource); }

void ThrowWhereAsked() {
  if (maker.throws) throw 1;
}

ULONG WatchedReferences() {
  if (maker.watched == nullptr) return 0;
  maker.watched->AddRef();
  return maker.watched->Release();
}

}  // namespace

extern "C" {

__declspec(dllexport) Maker* TwMaker() { return &maker; }

__declspec(dllexport) ffxReturnCode_t ffxCreateContext(ffxContext* context, ffxCreateContextDescHeader* desc, const ffxAllocationCallbacks*) {
  *context = &context_object;
  if (desc->type == FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE) {
    const auto* create = reinterpret_cast<const ffxCreateContextDescUpscale*>(desc);
    maker.upscale_flags = create->flags;
    maker.upscale_message = create->fpMessage != nullptr;
  } else if (desc->type == FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATION) {
    maker.generation_flags = reinterpret_cast<const ffxCreateContextDescFrameGeneration*>(desc)->flags;
  } else if (desc->type == FFX_API_CREATE_CONTEXT_DESC_TYPE_FRAMEGENERATIONSWAPCHAIN_FOR_HWND_DX12) {
    const auto* create = reinterpret_cast<const ffxCreateContextDescFrameGenerationSwapChainForHwndDX12*>(desc);
    maker.pictures = create->desc->BufferCount;
    DXGI_SWAP_CHAIN_DESC1 desc = *create->desc;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    Microsoft::WRL::ComPtr<IDXGIFactory2> factory;
    Microsoft::WRL::ComPtr<IDXGISwapChain1> chain;
    if (FAILED(create->dxgiFactory->QueryInterface(IID_PPV_ARGS(&factory)))
        || FAILED(factory->CreateSwapChainForHwnd(create->gameQueue, create->hwnd, &desc, nullptr, nullptr, &chain))
        || FAILED(chain->QueryInterface(IID_PPV_ARGS(create->swapchain)))) {
      return FFX_API_RETURN_ERROR;
    }
    ++maker.chains;
    maker.chain = *create->swapchain;
    maker.queue = create->gameQueue;
  }
  return FFX_API_RETURN_OK;
}

__declspec(dllexport) ffxReturnCode_t ffxDestroyContext(ffxContext* context, const ffxAllocationCallbacks*) {
  *context = nullptr;
  maker.references_at_end = WatchedReferences();
  ThrowWhereAsked();
  return FFX_API_RETURN_OK;
}

__declspec(dllexport) ffxReturnCode_t ffxConfigure(ffxContext*, const ffxConfigureDescHeader* desc) {
  if (desc->type == FFX_API_CONFIGURE_DESC_TYPE_GLOBALDEBUG) {
    const auto* debug = reinterpret_cast<const ffxConfigureDescGlobalDebug*>(desc);
    maker.generation_message = debug->effectId == FFX_API_EFFECT_ID_FRAMEGENERATION && debug->fpMessage != nullptr;
    return FFX_API_RETURN_OK;
  }
  if (desc->type == FFX_API_CONFIGURE_DESC_TYPE_FRAMEGENERATIONSWAPCHAIN_REGISTERUIRESOURCE_DX12) {
    const auto* hud = reinterpret_cast<const ffxConfigureDescFrameGenerationSwapChainRegisterUiResourceDX12*>(desc);
    maker.hud = Resource(hud->uiResource);
    maker.hud_flags = hud->flags;
    maker.hud_state = hud->uiResource.state;
    ++maker.huds;
    return FFX_API_RETURN_OK;
  }
  ThrowWhereAsked();
  const auto* configure = reinterpret_cast<const ffxConfigureDescFrameGeneration*>(desc);
  maker.hudless = configure->HUDLessColor.resource != nullptr;
  generation_callback = configure->frameGenerationCallback;
  generation_user = configure->frameGenerationCallbackUserContext;
  maker.generate = [] { return generation_callback(&generation, generation_user); };
  return FFX_API_RETURN_OK;
}

__declspec(dllexport) ffxReturnCode_t ffxQuery(ffxContext*, ffxQueryDescHeader* desc) {
  if (desc->type == FFX_API_QUERY_DESC_TYPE_GET_PROVIDER_VERSION) {
    reinterpret_cast<ffxQueryGetProviderVersion*>(desc)->versionName = maker.version;
  } else if (desc->type == FFX_API_QUERY_DESC_TYPE_UPSCALE_GET_RESOURCE_REQUIREMENTS) {
    reinterpret_cast<ffxQueryDescUpscaleGetResourceRequirements*>(desc)->optional_resources =
        FFX_API_QUERY_RESOURCE_INPUT_REACTIVEMASK | FFX_API_QUERY_RESOURCE_INPUT_TRANSPARENCYCOMPOSITION;
  }
  return FFX_API_RETURN_OK;
}

__declspec(dllexport) ffxReturnCode_t ffxDispatch(ffxContext*, const ffxDispatchDescHeader* desc) {
  if (desc->type == FFX_API_DISPATCH_DESC_TYPE_UPSCALE) {
    const auto* upscale = reinterpret_cast<const ffxDispatchDescUpscale*>(desc);
    maker.read = {Resource(upscale->color), Resource(upscale->depth), Resource(upscale->motionVectors), Resource(upscale->reactive),
                  Resource(upscale->transparencyAndComposition)};
    maker.upscale_sizes = {static_cast<float>(upscale->renderSize.width), static_cast<float>(upscale->renderSize.height), upscale->motionVectorScale.x,
                           upscale->motionVectorScale.y};
    ++maker.upscales;
    return FFX_API_RETURN_OK;
  }
  ThrowWhereAsked();
  if (desc->type == FFX_API_DISPATCH_DESC_TYPE_FRAMEGENERATIONSWAPCHAIN_WAIT_FOR_PRESENTS_DX12 && maker.hud == nullptr) {
    ++maker.waits;
    maker.references_at_wait = WatchedReferences();
  }
  return FFX_API_RETURN_OK;
}

xess_result_t xessD3D12CreateContext(ID3D12Device*, xess_context_handle_t* context) {
  *context = reinterpret_cast<xess_context_handle_t>(&context_object);
  ++maker.xess_contexts;
  return XESS_RESULT_SUCCESS;
}
xess_result_t xessD3D12BuildPipelines(xess_context_handle_t, ID3D12PipelineLibrary*, bool, uint32_t flags) {
  maker.xess_built = flags;
  return XESS_RESULT_SUCCESS;
}
xess_result_t xessD3D12Init(xess_context_handle_t, const xess_d3d12_init_params_t* parameters) {
  maker.xess_started = parameters->initFlags;
  ++maker.xess_starts;
  return XESS_RESULT_SUCCESS;
}
xess_result_t xessD3D12Execute(xess_context_handle_t, ID3D12GraphicsCommandList*, const xess_d3d12_execute_params_t*) { return XESS_RESULT_SUCCESS; }
xess_result_t xessDestroyContext(xess_context_handle_t) { return XESS_RESULT_SUCCESS; }
xess_result_t xessGetOptimalInputResolution(xess_context_handle_t, const xess_2d_t* output, xess_quality_settings_t, xess_2d_t* optimal, xess_2d_t* least, xess_2d_t* most) {
  *optimal = *output;
  *least = {1, 1};
  *most = *output;
  return XESS_RESULT_SUCCESS;
}
xess_result_t xessGetVersion(xess_version_t* version) {
  *version = {.major = 3};
  return XESS_RESULT_SUCCESS;
}
xess_result_t xessGetIntelXeFXVersion(xess_context_handle_t, xess_version_t* version) {
  *version = {.major = 9};
  return XESS_RESULT_SUCCESS;
}
xess_result_t xessIsOptimalDriver(xess_context_handle_t) { return XESS_RESULT_SUCCESS; }
xess_result_t xessSetLoggingCallback(xess_context_handle_t, xess_logging_level_t, xess_app_log_callback_t) { return XESS_RESULT_SUCCESS; }

}  // extern "C"
