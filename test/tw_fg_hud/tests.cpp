// The HUD's own opacity as DLSS Frame Generation's UI alpha (R-2402), through NGX itself: D3D12, 3840 x 2160, HDR10, 2x, no window and no
// Streamline. A textured wall slides behind a panel of 1200 x 600 that stands still; ten frames, the last generated one against the exact
// middle one inside the panel [NV: DLSS-FG Programming Guide, chapters 5 and 6; nvsdk_ngx_defs_dlssg.h, UserInterfaceRecompositionEnabled].
// Arms: `mask`, the helper's fg_ui.cs_6_0.hlsl as before (how far the picture is from the HUD-less one); `layer`, the same shader with the
// HUD's own opacity. Blended in the PQ signal, and as the game does it (the frame's gamma 2.2, then PQ).
// Bars, written before any run (E0: the same area's error with no panel at all; signal: parts of the PQ range):
// T3a brown 30 %, both blends: layer - E0 at most .5 x (mask - E0).
// T3b black 80 % in the signal: at most .5 x.   T3c black 50 % as the game: at most .75 x.
// T3d solid, both blends: layer at most the mask's + 1 ten-bit step.
// T3e planted: the opacity turned round, and none, each fail T3d.
// T3f nothing moves: every panel, and a white one of 10 %, over a scene around .05 and 1 nit: the largest step between the generated frame
//     and the frame inside the panel is with `layer` at most what it is with `mask`. Ruled 12-27, after the first run: the bar was 2 ten-bit
//     steps, and DLSS-G is 3 off with no panel at all.
// T3g planted: T3f's black 80 % in the signal, the opacity turned round, and none, each miss T3f's bar. Black: a brighter panel gives a
//     standing frame back with any opacity [NV: ProgrammingGuideDLSS_G.md, Final = UI + (1 - alpha) x HUD-less], unless UI is cut at 0.
// Every frame a bar judges must be a generated one: where DLSS-G does not interpolate it copies the frame it got, which T3f could not tell
// [NV: the same guide, NVSDK_NGX_DLSSG_Parameter_OutputDisableInterpolation: the first byte is 0]. The byte is set to 255 before each frame.
// S1 the test's own wiring: the motion turned round gives at least 3 x E0.
// Reported: black 80 % as the game, white 10 %, every arm once more (the answers are not the same bits twice); as the game, the opacity that
// holds in the PQ signal (hud.hlsl OpacityInSignal; no add-on code makes it); T3f's scenes with no panel at all, DLSS-G's own steps.
// T3a or T3b missed: no tuning; colour + alpha (NVIDIA's pUI) is then an open question again.
// fg_hud.exe <repository> <folder of nvngx_dlssg.dll>: exit 0 PASS, 1 FAIL, 16 NGX did not make the feature (its code is said).
#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include <nvsdk_ngx.h>
#include <nvsdk_ngx_helpers.h>
#include <nvsdk_ngx_helpers_dlssg.h>

#include "../tw_device.hpp"

using Microsoft::WRL::ComPtr;

namespace {

constexpr UINT WIDTH = 3840;
constexpr UINT HEIGHT = 2160;
constexpr int FRAMES = 10;
constexpr int NOT_RUN = 16;
constexpr float FOCAL = 2.f;
constexpr UINT READ = 3;     // t0 - t2
constexpr UINT WRITTEN = 6;  // u0 - u5
constexpr std::array<UINT, 4> PANEL = {1200, 700, 2400, 1300};  // left, top, right, bottom

#define REQUIRE(x)                                     \
  do {                                                 \
    if (!(x)) {                                        \
      std::printf("SETUP FAIL %d: %s\n", __LINE__, #x); \
      std::exit(2);                                    \
    }                                                  \
  } while (false)

// tw_fg_pictures/scene.hlsl's.
struct SceneConstants {
  float size[2] = {WIDTH, HEIGHT};
  float render[2] = {WIDTH, HEIGHT};
  float time = 0.f;
  float bent = 0.f;
  float seed = 0.f;
  float flat_grey = 0.f;
  float wall_step[2] = {-12.f, 0.f};
  float box_step[2] = {0.f, 0.f};
  float box_start[2] = {3200.f, 300.f};  // beside the panel
  float box_half[2] = {200.f, 150.f};
  float marker[2] = {-1000.f, -1000.f};
  float motion_scale = 1.f;
  float depth_turned = 0.f;
};
static_assert(sizeof(SceneConstants) == 80);

// hud.hlsl's.
struct PanelConstants {
  std::array<float, 4> colour = {};
  std::array<float, 4> area = {PANEL[0], PANEL[1], PANEL[2], PANEL[3]};
  float level = 0.5f;
  uint32_t as_game = 0;
  uint32_t planted = 0;
  uint32_t fill = 0;
};

struct MaskConstants {
  uint32_t size[2] = {WIDTH, HEIGHT};
  float threshold = 2.5f / 1023.f;  // fg_d3d12.hpp's
  uint32_t debug = 0;
  uint32_t pq = 1;
  uint32_t layer = 0;
  uint32_t fill[2] = {};
};

enum class Arm : uint32_t { MASK, LAYER, TURNED, NONE, SIGNAL };

struct Cell {
  std::array<float, 4> colour = {};
  bool as_game = false;
  Arm arm = Arm::MASK;
  float level = 0.5f;
  bool still = false;
  float motion_scale = 1.f;
};

using Picture = std::vector<uint32_t>;  // R10G10B10A2

struct Answer {
  double middle = 0.;    // the mean difference to the exact middle picture inside the panel, parts of the signal
  uint32_t largest = 0;  // the largest to the frame itself, ten-bit steps
  size_t over_two = 0;   // channels of the panel more than two steps from it
  bool generated = false;  // DLSS-G says so
};

ComPtr<ID3D12Resource> Committed(ID3D12Device* device, D3D12_HEAP_TYPE heap, const D3D12_RESOURCE_DESC& desc, D3D12_RESOURCE_STATES state) {
  const D3D12_HEAP_PROPERTIES properties = {.Type = heap};
  ComPtr<ID3D12Resource> resource;
  REQUIRE(SUCCEEDED(device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&resource))));
  return resource;
}

D3D12_RESOURCE_DESC BufferDesc(UINT64 bytes) {
  return {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER, .Width = bytes, .Height = 1, .DepthOrArraySize = 1, .MipLevels = 1, .SampleDesc = {.Count = 1},
          .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
}

}  // namespace

int main(int argc, char** argv) {
  REQUIRE(argc == 3);
  const std::filesystem::path root = argv[1];
  const std::wstring runtime = std::filesystem::path(argv[2]).wstring();
  ComPtr<ID3D12Device> device;
  ComPtr<ID3D12CommandQueue> queue;
  ComPtr<ID3D12CommandAllocator> allocator;
  ComPtr<ID3D12GraphicsCommandList> list;
  ComPtr<ID3D12Fence> fence;
  const auto adapter = tw_test::Adapter();
  REQUIRE(adapter);
  constexpr D3D12_COMMAND_QUEUE_DESC QUEUE_DESC = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
  REQUIRE(SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(&device))));
  REQUIRE(SUCCEEDED(device->CreateCommandQueue(&QUEUE_DESC, IID_PPV_ARGS(&queue))));
  REQUIRE(SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))));
  REQUIRE(SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list))));
  REQUIRE(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))));
  UINT64 fence_value = 0;
  // The list's work done, the list open again.
  const auto finish = [&] {
    REQUIRE(SUCCEEDED(list->Close()));
    ID3D12CommandList* const lists[] = {list.Get()};
    queue->ExecuteCommandLists(1, lists);
    REQUIRE(SUCCEEDED(queue->Signal(fence.Get(), ++fence_value)));
    REQUIRE(SUCCEEDED(fence->SetEventOnCompletion(fence_value, nullptr)));
    REQUIRE(SUCCEEDED(device->GetDeviceRemovedReason()));
    REQUIRE(SUCCEEDED(allocator->Reset()) && SUCCEEDED(list->Reset(allocator.Get(), nullptr)));
  };

  // The passes: b0, b1, a table of t0 - t2 and u0 - u5.
  const std::array<D3D12_DESCRIPTOR_RANGE, 2> ranges = {{{.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV, .NumDescriptors = READ},
                                                        {.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_UAV, .NumDescriptors = WRITTEN, .OffsetInDescriptorsFromTableStart = READ}}};
  std::array<D3D12_ROOT_PARAMETER, 3> parameters = {};
  parameters[0] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV, .Descriptor = {.ShaderRegister = 0}};
  parameters[1] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV, .Descriptor = {.ShaderRegister = 1}};
  parameters[2] = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE, .DescriptorTable = {.NumDescriptorRanges = static_cast<UINT>(ranges.size()), .pDescriptorRanges = ranges.data()}};
  const D3D12_ROOT_SIGNATURE_DESC signature_desc = {.NumParameters = static_cast<UINT>(parameters.size()), .pParameters = parameters.data()};
  ComPtr<ID3DBlob> signature_code, errors;
  ComPtr<ID3D12RootSignature> signature;
  REQUIRE(SUCCEEDED(D3D12SerializeRootSignature(&signature_desc, D3D_ROOT_SIGNATURE_VERSION_1, &signature_code, &errors)));
  REQUIRE(SUCCEEDED(device->CreateRootSignature(0, signature_code->GetBufferPointer(), signature_code->GetBufferSize(), IID_PPV_ARGS(&signature))));
  const auto pipeline = [&](const std::string& source, const std::filesystem::path& path, const char* entry) {
    ComPtr<ID3DBlob> code;
    if (FAILED(D3DCompile(source.data(), source.size(), path.string().c_str(), nullptr, D3D_COMPILE_STANDARD_FILE_INCLUDE, entry, "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors))) {
      std::printf("not compiled: %s\n", (errors ? static_cast<const char*>(errors->GetBufferPointer()) : ""));
      std::exit(2);
    }
    const D3D12_COMPUTE_PIPELINE_STATE_DESC desc = {.pRootSignature = signature.Get(), .CS = {code->GetBufferPointer(), code->GetBufferSize()}};
    ComPtr<ID3D12PipelineState> made;
    REQUIRE(SUCCEEDED(device->CreateComputePipelineState(&desc, IID_PPV_ARGS(&made))));
    return made;
  };
  const auto text_of = [](const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    REQUIRE(file.good());
    return std::string{std::istreambuf_iterator<char>(file), {}};
  };
  const auto hud_path = root / "test/tw_fg_hud/hud.hlsl";
  const auto mask_path = root / "src/games/twattila/dlaa_helper/fg_ui.cs_6_0.hlsl";
  const auto hud_pass = pipeline(text_of(hud_path), hud_path, "Hud");
  const auto guides_pass = pipeline(text_of(hud_path), hud_path, "Guides");
  // Shader Model 6's select.
  const auto mask_pass = pipeline("#define select(condition, a, b) ((condition) ? (a) : (b))\n" + text_of(mask_path), mask_path, "main");

  // The textures, all written by the passes or by NGX. State: UNORDERED_ACCESS between the frames.
  enum : size_t { FRAME, HUDLESS, OPACITY, UI, DEPTH, MOTION, GENERATED, TEXTURES };
  constexpr std::array<DXGI_FORMAT, TEXTURES> FORMATS = {DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R10G10B10A2_UNORM, DXGI_FORMAT_R8_UNORM, DXGI_FORMAT_R8_UNORM,
                                                         DXGI_FORMAT_R32_FLOAT,         DXGI_FORMAT_R16G16_FLOAT,      DXGI_FORMAT_R10G10B10A2_UNORM};
  std::array<ComPtr<ID3D12Resource>, TEXTURES> textures;
  for (size_t index = 0; index < TEXTURES; ++index) {
    textures[index] = Committed(device.Get(), D3D12_HEAP_TYPE_DEFAULT,
                                {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = WIDTH, .Height = HEIGHT, .DepthOrArraySize = 1, .MipLevels = 1, .Format = FORMATS[index],
                                 .SampleDesc = {.Count = 1}, .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS},
                                D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
  }
  const auto move = [&](const std::vector<size_t>& which, D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    for (const size_t index : which) {
      barriers.push_back({.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION,
                          .Transition = {.pResource = textures[index].Get(), .Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, .StateBefore = before, .StateAfter = after}});
    }
    list->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
  };
  constexpr D3D12_RESOURCE_STATES WRITE = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
  constexpr D3D12_RESOURCE_STATES NGX_READ = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;

  constexpr UINT PASSES = 3;  // a frame
  const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = PASSES * (READ + WRITTEN), .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
  ComPtr<ID3D12DescriptorHeap> heap;
  REQUIRE(SUCCEEDED(device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&heap))));
  const UINT step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
  constexpr UINT CONSTANT_BYTES = 256;
  const auto constants = Committed(device.Get(), D3D12_HEAP_TYPE_UPLOAD, BufferDesc(UINT64{PASSES} * 2 * CONSTANT_BYTES), D3D12_RESOURCE_STATE_GENERIC_READ);
  uint8_t* constant_bytes = nullptr;
  REQUIRE(SUCCEEDED(constants->Map(0, nullptr, reinterpret_cast<void**>(&constant_bytes))));
  // Pass `slot` of the frame: `read` at t0 on, `written` at u0 on (TEXTURES: none there).
  const auto dispatch = [&](UINT slot, ID3D12PipelineState* pass, const void* first, size_t first_bytes, const PanelConstants& second, const std::vector<size_t>& read,
                            const std::vector<size_t>& written) {
    const UINT64 place = UINT64{slot} * 2 * CONSTANT_BYTES;
    std::memcpy(constant_bytes + place, first, first_bytes);
    std::memcpy(constant_bytes + place + CONSTANT_BYTES, &second, sizeof(second));
    const D3D12_CPU_DESCRIPTOR_HANDLE cpu = heap->GetCPUDescriptorHandleForHeapStart();
    const UINT table = slot * (READ + WRITTEN);
    for (UINT index = 0; index < READ + WRITTEN; ++index) {
      const bool reads = index < READ;
      const auto& textures_of = (reads ? read : written);
      const size_t at = (reads ? index : index - READ);
      const size_t which = (at < textures_of.size() ? textures_of[at] : static_cast<size_t>(TEXTURES));
      const DXGI_FORMAT format = (which == TEXTURES ? DXGI_FORMAT_R8G8B8A8_UNORM : FORMATS[which]);
      ID3D12Resource* const resource = (which == TEXTURES ? nullptr : textures[which].Get());
      const D3D12_CPU_DESCRIPTOR_HANDLE handle = {cpu.ptr + (SIZE_T{table + index} * step)};
      if (reads) {
        const D3D12_SHADER_RESOURCE_VIEW_DESC desc = {.Format = format, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                      .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = 1}};
        device->CreateShaderResourceView(resource, &desc, handle);
      } else {
        const D3D12_UNORDERED_ACCESS_VIEW_DESC desc = {.Format = format, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
        device->CreateUnorderedAccessView(resource, nullptr, &desc, handle);
      }
    }
    ID3D12DescriptorHeap* const heaps[] = {heap.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(signature.Get());
    list->SetPipelineState(pass);
    list->SetComputeRootConstantBufferView(0, constants->GetGPUVirtualAddress() + place);
    list->SetComputeRootConstantBufferView(1, constants->GetGPUVirtualAddress() + place + CONSTANT_BYTES);
    list->SetComputeRootDescriptorTable(2, {heap->GetGPUDescriptorHandleForHeapStart().ptr + (UINT64{table} * step)});
    list->Dispatch((WIDTH + 7) / 8, (HEIGHT + 7) / 8, 1);
  };
  D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = {};
  UINT64 read_bytes = 0;
  const D3D12_RESOURCE_DESC picture_desc = textures[FRAME]->GetDesc();
  device->GetCopyableFootprints(&picture_desc, 0, 1, 0, &footprint, nullptr, nullptr, &read_bytes);
  const auto readback = Committed(device.Get(), D3D12_HEAP_TYPE_READBACK, BufferDesc(read_bytes), D3D12_RESOURCE_STATE_COPY_DEST);
  // A picture in UNORDERED_ACCESS; the list's work before it is done here too.
  const auto read_picture = [&](size_t which) {
    move({which}, WRITE, D3D12_RESOURCE_STATE_COPY_SOURCE);
    const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = textures[which].Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = readback.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    move({which}, D3D12_RESOURCE_STATE_COPY_SOURCE, WRITE);
    finish();
    const uint8_t* bytes = nullptr;
    REQUIRE(SUCCEEDED(readback->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&bytes)))));
    Picture picture(size_t{WIDTH} * HEIGHT);
    for (UINT y = 0; y < HEIGHT; ++y) {
      std::memcpy(picture.data() + (size_t{y} * WIDTH), bytes + (size_t{y} * footprint.Footprint.RowPitch), WIDTH * sizeof(uint32_t));
    }
    readback->Unmap(0, nullptr);
    return picture;
  };

  // DLSS-G's word for each frame, whether it did not interpolate; as a D3D12 buffer in COMMON between the lists.
  constexpr UINT64 FLAG_BYTES = 256;
  constexpr uint8_t NOT_WRITTEN = 255;
  D3D12_RESOURCE_DESC flag_desc = BufferDesc(FLAG_BYTES);
  const auto unset_flag = Committed(device.Get(), D3D12_HEAP_TYPE_UPLOAD, flag_desc, D3D12_RESOURCE_STATE_GENERIC_READ);
  const auto read_flag = Committed(device.Get(), D3D12_HEAP_TYPE_READBACK, flag_desc, D3D12_RESOURCE_STATE_COPY_DEST);
  flag_desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS;
  const auto flag = Committed(device.Get(), D3D12_HEAP_TYPE_DEFAULT, flag_desc, D3D12_RESOURCE_STATE_COMMON);
  uint8_t* unset_bytes = nullptr;
  REQUIRE(SUCCEEDED(unset_flag->Map(0, nullptr, reinterpret_cast<void**>(&unset_bytes))));
  std::memset(unset_bytes, NOT_WRITTEN, FLAG_BYTES);
  unset_flag->Unmap(0, nullptr);
  const auto move_flag = [&](D3D12_RESOURCE_STATES before, D3D12_RESOURCE_STATES after) {
    const D3D12_RESOURCE_BARRIER barrier = {.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION, .Transition = {.pResource = flag.Get(), .StateBefore = before, .StateAfter = after}};
    list->ResourceBarrier(1, &barrier);
  };

  // NGX.
  const wchar_t* const paths[] = {runtime.c_str()};
  const NVSDK_NGX_FeatureCommonInfo common_info = {.PathListInfo = {.Path = paths, .Length = 1}};
  const NVSDK_NGX_Result started = NVSDK_NGX_D3D12_Init_with_ProjectID("7d0f2a54-1f0b-4c4e-9a53-1c6a0d6b2402", NVSDK_NGX_ENGINE_TYPE_CUSTOM, "1.0", L".", device.Get(), &common_info);
  NVSDK_NGX_Parameter* ngx = nullptr;
  if (NVSDK_NGX_FAILED(started) || NVSDK_NGX_FAILED(NVSDK_NGX_D3D12_GetCapabilityParameters(&ngx))) {
    std::printf("NOT RUN: NGX did not start: 0x%08X\n", static_cast<uint32_t>(started));
    return NOT_RUN;
  }
  int available = 0;
  int found = 0;
  ngx->Get(NVSDK_NGX_Parameter_FrameGeneration_Available, &available);
  ngx->Get(NVSDK_NGX_Parameter_FrameGeneration_FeatureInitResult, &found);
  NVSDK_NGX_Parameter_SetUI(ngx, NVSDK_NGX_DLSSG_Parameter_UserInterfaceRecompositionEnabled, 1);
  NVSDK_NGX_DLSSG_Create_Params create = {.Width = WIDTH, .Height = HEIGHT, .NativeBackbufferFormat = DXGI_FORMAT_R10G10B10A2_UNORM, .RenderWidth = WIDTH, .RenderHeight = HEIGHT};
  NVSDK_NGX_Handle* feature = nullptr;
  const NVSDK_NGX_Result created = NGX_D3D12_CREATE_DLSSG(list.Get(), 1, 1, &feature, ngx, &create);
  if (NVSDK_NGX_FAILED(created) || feature == nullptr) {
    std::printf("NOT RUN: NGX made no frame generation here: 0x%08X (available %d, 0x%08X)\n", static_cast<uint32_t>(created), available, static_cast<uint32_t>(found));
    return NOT_RUN;
  }
  finish();

  // The camera stands still and looks along z; all motion is in the motion texture.
  NVSDK_NGX_DLSSG_Opt_Eval_Params view = {};
  const auto set = [](float (&matrix)[4][4], const std::array<float, 16>& values) { std::memcpy(matrix, values.data(), sizeof(matrix)); };
  constexpr std::array<float, 16> IDENTITY = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
  constexpr float FAR_PLANE = 2000.f;
  constexpr float DEPTH_SCALE = FAR_PLANE / (FAR_PLANE - 1.f);  // near 1 (scene.hlsl Guides)
  set(view.cameraViewToClip, {FOCAL * 0.5625f, 0, 0, 0, 0, FOCAL, 0, 0, 0, 0, DEPTH_SCALE, 1, 0, 0, -DEPTH_SCALE, 0});
  set(view.clipToCameraView, {1.f / (FOCAL * 0.5625f), 0, 0, 0, 0, 1.f / FOCAL, 0, 0, 0, 0, 0, -1.f / DEPTH_SCALE, 0, 0, 1, 1});
  set(view.clipToLensClip, IDENTITY);
  set(view.clipToPrevClip, IDENTITY);
  set(view.prevClipToClip, IDENTITY);
  view.mvecScale[0] = view.mvecScale[1] = 1.f;  // pixels
  view.cameraUp[1] = view.cameraRight[0] = view.cameraFwd[2] = 1.f;
  view.cameraNear = 1.f;
  view.cameraFar = FAR_PLANE;
  view.cameraFOV = 2.f * std::atan(1.f / FOCAL);
  view.cameraAspectRatio = 16.f / 9.f;
  view.colorBuffersHDR = true;
  view.cameraMotionIncluded = true;
  view.motionVectorsInvalidValue = FLT_MAX;

  bool flags_said = false;
  const auto run = [&](const Cell& cell) {
    SceneConstants scene = {.motion_scale = (cell.still ? 0.f : cell.motion_scale)};
    if (cell.still) scene.wall_step[0] = 0.f;
    const PanelConstants panel = {.colour = cell.colour, .level = cell.level, .as_game = (cell.as_game ? 1u : 0u),
                                  .planted = (cell.arm == Arm::TURNED ? 1u : (cell.arm == Arm::NONE ? 2u : (cell.arm == Arm::SIGNAL ? 3u : 0u)))};
    // The frame and what goes with it at `time`; its picture is left in UNORDERED_ACCESS.
    const auto draw = [&](float time) {
      scene.time = time;
      dispatch(0, hud_pass.Get(), &scene, sizeof(scene), panel, {}, {FRAME, TEXTURES, TEXTURES, TEXTURES, HUDLESS, OPACITY});
    };
    // The exact middle between the last two frames.
    draw(static_cast<float>(FRAMES) - 1.5f);
    const Picture middle = read_picture(FRAME);
    std::array<uint8_t, FRAMES> not_interpolated = {};
    for (int frame = 0; frame < FRAMES; ++frame) {
      draw(static_cast<float>(frame));
      dispatch(1, guides_pass.Get(), &scene, sizeof(scene), panel, {}, {TEXTURES, DEPTH, MOTION});
      const bool planted = panel.planted != 0u;
      move({FRAME, HUDLESS, OPACITY, DEPTH, MOTION}, WRITE, NGX_READ);
      if (!planted) {
        const MaskConstants mask = {.layer = (cell.arm == Arm::LAYER ? 1u : 0u)};
        dispatch(2, mask_pass.Get(), &mask, sizeof(mask), panel, {FRAME, HUDLESS, OPACITY}, {UI});
      }
      move({UI}, WRITE, NGX_READ);
      NVSDK_NGX_D3D12_DLSSG_Eval_Params inputs = {.pBackbuffer = textures[FRAME].Get(), .pDepth = textures[DEPTH].Get(), .pMVecs = textures[MOTION].Get(),
                                                  .pHudless = textures[HUDLESS].Get(), .pUIAlpha = textures[planted ? OPACITY : UI].Get(),
                                                  .pOutputInterpFrame = textures[GENERATED].Get(), .pOutputDisableInterpolation = flag.Get()};
      view.reset = frame == 0;
      list->CopyBufferRegion(flag.Get(), 0, unset_flag.Get(), 0, FLAG_BYTES);
      move_flag(D3D12_RESOURCE_STATE_COPY_DEST, WRITE);
      const NVSDK_NGX_Result evaluated = NGX_D3D12_EVALUATE_DLSSG(list.Get(), feature, ngx, &inputs, &view);
      if (NVSDK_NGX_FAILED(evaluated)) {
        std::printf("SETUP FAIL: DLSS-G did not evaluate: 0x%08X\n", static_cast<uint32_t>(evaluated));
        std::exit(2);
      }
      move({FRAME, HUDLESS, OPACITY, DEPTH, MOTION, UI}, NGX_READ, WRITE);
      move_flag(WRITE, D3D12_RESOURCE_STATE_COPY_SOURCE);
      list->CopyBufferRegion(read_flag.Get(), 0, flag.Get(), 0, FLAG_BYTES);
      finish();
      const uint8_t* flag_bytes = nullptr;
      REQUIRE(SUCCEEDED(read_flag->Map(0, nullptr, reinterpret_cast<void**>(const_cast<uint8_t**>(&flag_bytes)))));
      not_interpolated[frame] = flag_bytes[0];
      read_flag->Unmap(0, nullptr);
    }
    const Picture generated = read_picture(GENERATED);
    const Picture shown = read_picture(FRAME);
    Answer answer = {.generated = not_interpolated.back() == 0};
    if (!answer.generated) {
      std::printf("     the next line's frame is not generated: DLSS-G's byte is %u (%u: never written)\n", not_interpolated.back(), NOT_WRITTEN);
    }
    if (!std::exchange(flags_said, true)) {
      std::printf("DLSS-G's byte, frame by frame (the first is after a reset):");
      for (const uint8_t byte : not_interpolated) {
        std::printf(" %u", byte);
      }
      std::printf("\n");
    }
    for (UINT y = PANEL[1]; y < PANEL[3]; ++y) {
      for (UINT x = PANEL[0]; x < PANEL[2]; ++x) {
        const size_t pixel = (size_t{y} * WIDTH) + x;
        for (int shift = 0; shift < 30; shift += 10) {
          const auto channel = [&](const Picture& picture) { return static_cast<int>((picture[pixel] >> shift) & 1023u); };
          answer.middle += std::abs(channel(generated) - channel(middle));
          const auto steps = static_cast<uint32_t>(std::abs(channel(generated) - channel(shown)));
          answer.largest = std::max(answer.largest, steps);
          answer.over_two += (steps > 2u ? 1u : 0u);
        }
      }
    }
    answer.middle /= 3. * 1023. * (PANEL[2] - PANEL[0]) * (PANEL[3] - PANEL[1]);
    return answer;
  };

  int failures = 0;
  const auto say = [&](const std::string& what, bool ok) {
    std::printf("%s %s\n", (ok ? "ok  " : "FAIL"), what.c_str());
    failures += (ok ? 0 : 1);
  };
  const auto number = [](double value) {
    char text[32] = {};
    std::snprintf(text, sizeof(text), "%.6f", value);
    return std::string(text);
  };
  constexpr std::array<float, 4> BROWN = {0.35f, 0.2f, 0.1f, 0.3f};
  constexpr std::array<float, 4> BLACK_HALF = {0.f, 0.f, 0.f, 0.5f};
  constexpr std::array<float, 4> BLACK_DEEP = {0.f, 0.f, 0.f, 0.8f};
  constexpr std::array<float, 4> SOLID = {0.35f, 0.2f, 0.1f, 1.f};
  constexpr std::array<float, 4> WHITE_THIN = {1.f, 1.f, 1.f, 0.1f};
  const Answer no_panel = run({});
  const double bare = no_panel.middle;
  const Answer turned_motion = run({.motion_scale = -1.f});
  std::printf("E0, no panel: %.6f; the motion turned round: %.6f\n", bare, turned_motion.middle);
  say("S1 the motion turned round: " + number(turned_motion.middle / bare) + " x (3)",
      no_panel.generated && turned_motion.generated && turned_motion.middle >= 3. * bare);
  // The layer's own error against the mask's, each over E0; the second time only reported.
  const auto compare = [&](const char* name, const std::array<float, 4>& colour, bool as_game, double bar) {
    const std::string text = std::string(name) + (as_game ? ", as the game" : ", in the signal");
    for (int time = 0; time < 2; ++time) {
      const Answer mask_answer = run({.colour = colour, .as_game = as_game});
      const Answer layer_answer = run({.colour = colour, .as_game = as_game, .arm = Arm::LAYER});
      const double mask = mask_answer.middle;
      const double layer = layer_answer.middle;
      const std::string numbers = text + ": mask " + number(mask) + ", layer " + number(layer) + ", their part over E0 " + number((layer - bare) / (mask - bare));
      if (bar > 0. && time == 0) {
        say(numbers + " (" + number(bar) + ")", mask_answer.generated && layer_answer.generated && mask > bare && layer - bare <= bar * (mask - bare));
      } else {
        std::printf("     %s%s\n", numbers.c_str(), (time == 0 ? "" : ", once more"));
      }
      if (as_game && time == 0) {
        const Answer signal = run({.colour = colour, .as_game = true, .arm = Arm::SIGNAL});
        std::printf("     %s, the opacity that holds in the signal: %.6f, its part over E0 %.6f%s\n", text.c_str(), signal.middle, (signal.middle - bare) / (mask - bare),
                    (signal.generated ? "" : " (not generated)"));
      }
    }
  };
  compare("T3a brown 30 %", BROWN, false, 0.5);
  compare("T3a brown 30 %", BROWN, true, 0.5);
  compare("T3b black 80 %", BLACK_DEEP, false, 0.5);
  compare("T3c black 50 %", BLACK_HALF, true, 0.75);
  compare("black 50 %", BLACK_HALF, false, 0.);
  compare("black 80 %", BLACK_DEEP, true, 0.);
  compare("white 10 %", WHITE_THIN, false, 0.);
  compare("white 10 %", WHITE_THIN, true, 0.);
  for (const bool as_game : {false, true}) {
    const std::string blend = (as_game ? ", as the game" : ", in the signal");
    const Answer mask = run({.colour = SOLID, .as_game = as_game});
    const auto at_most = [&](const Answer& answer) { return answer.middle <= mask.middle + (1. / 1023.); };
    const Answer layer = run({.colour = SOLID, .as_game = as_game, .arm = Arm::LAYER});
    say("T3d solid" + blend + ": mask " + number(mask.middle) + ", layer " + number(layer.middle), mask.generated && layer.generated && at_most(layer));
    const Answer turned = run({.colour = SOLID, .as_game = as_game, .arm = Arm::TURNED});
    say("T3e CONTROL the opacity turned round" + blend + ": " + number(turned.middle), !at_most(turned));
    const Answer none = run({.colour = SOLID, .as_game = as_game, .arm = Arm::NONE});
    say("T3e CONTROL no opacity" + blend + ": " + number(none.middle), !at_most(none));
  }
  // PQ of .05 and 1 nit.
  for (const auto& [level, nits] : {std::pair{0.0461f, ".05 nit"}, std::pair{0.1499f, "1 nit"}}) {
    const Answer bare_still = run({.level = level, .still = true});
    std::printf("     nothing moves, no panel, over %s: at most %u steps from the frame, %zu channels more than 2%s\n", nits, bare_still.largest, bare_still.over_two,
                (bare_still.generated ? "" : " (not generated)"));
    const Answer masked_deep = run({.colour = BLACK_DEEP, .level = level, .still = true});
    for (const auto& [name, arm] : {std::pair{"turned round", Arm::TURNED}, std::pair{"none", Arm::NONE}}) {
      const Answer planted = run({.colour = BLACK_DEEP, .arm = arm, .level = level, .still = true});
      say(std::string("T3g CONTROL nothing moves, black 80 %, in the signal, over ") + nits + ", the opacity " + name + ": at most " + std::to_string(planted.largest)
              + " steps from the frame, the mask's " + std::to_string(masked_deep.largest) + "; channels more than 2: " + std::to_string(planted.over_two),
          planted.generated && masked_deep.generated && planted.largest > masked_deep.largest);
    }
    for (const auto& [name, colour] : {std::pair{"brown 30 %", BROWN}, std::pair{"black 50 %", BLACK_HALF}, std::pair{"black 80 %", BLACK_DEEP}, std::pair{"solid", SOLID}, std::pair{"white 10 %", WHITE_THIN}}) {
      for (const bool as_game : {false, true}) {
        const Answer layer = run({.colour = colour, .as_game = as_game, .arm = Arm::LAYER, .level = level, .still = true});
        const Answer masked = run({.colour = colour, .as_game = as_game, .level = level, .still = true});
        say(std::string("T3f nothing moves, ") + name + (as_game ? ", as the game" : ", in the signal") + ", over " + nits + ": at most " + std::to_string(layer.largest)
                + " steps from the frame, the mask's " + std::to_string(masked.largest) + "; channels more than 2: " + std::to_string(layer.over_two) + ", the mask's "
                + std::to_string(masked.over_two),
            layer.generated && masked.generated && layer.largest <= masked.largest);
      }
    }
  }
  NVSDK_NGX_D3D12_ReleaseFeature(feature);
  NVSDK_NGX_D3D12_DestroyParameters(ngx);
  NVSDK_NGX_D3D12_Shutdown1(device.Get());
  std::printf(failures == 0 ? "PASS: DLSS-G with the HUD's own opacity\n" : "FAILED: %d bars\n", failures);
  return failures == 0 ? 0 : 1;
}
