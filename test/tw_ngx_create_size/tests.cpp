// DLSS Super Resolution's creation size (talesofarise_dlss/ngx_backend.hpp CreatesAtActive; critic X38): presets L / M
// above NVIDIA's optimal size are created at the active size (DLSS guide 3.2.2.1 (3): an input above the creation size
// reallocates), every other case keeps today's size. CONTROL = the size choice before X38 (the active size only outside
// NVIDIA's range): it must fail the L / M cases above the optimal.
// And the one choice of NVIDIA's mode for DLSS and Ray Reconstruction (dlaa_helper/ngx_mode.hpp; R-2322b M3) on NGX's own
// answers: DLAA at the output's size, else the closest mode whose range holds the size, else the closest. Ultra Quality
// (R-2382) both as a runtime without it answers (no size: never chosen) and with one.
// Without NGX's sizes (R-2995: FSR, XeSS, another vendor's card): the mode by NVIDIA's shares of the display, `known` false; and the
// frame's mode from what the add-on and the helper share (FrameNgxMode). run.ps1 -Fault shares / display must fail these.
// `--real <folder>` (run.ps1 -Real; nvngx_dlss.dll and nvngx_dlssd.dll there): NGX's own answers at 3840 x 2160 for every
// mode, printed; each mode it has a size for creates a DLSS and a Ray Reconstruction feature at exactly that size (D3D12).
// No window.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>
#include <d3d12.h>
#include <dxgi1_6.h>
#include "src/games/talesofarise_dlss/ngx_backend.hpp"
using talesofarise::dlss::CreatesAtActive;
using namespace twattila::dlaa_bridge;
using namespace twattila::dlaa_helper;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (false)
struct Case {
  const char* name;
  bool inside_range;
  uint32_t preset;
  uint32_t active_width;
  uint32_t active_height;
  bool expected_at_active;
};

#ifdef _WIN64
int Real(const std::wstring& folder) {
  using Microsoft::WRL::ComPtr;
  constexpr uint32_t WIDTH = 3840;
  constexpr uint32_t HEIGHT = 2160;
  int failures = 0;
  SetDllDirectoryW(folder.c_str());
  ComPtr<IDXGIFactory1> factory;
  ComPtr<IDXGIAdapter1> adapter;
  CHECK(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf()))));
  for (UINT index = 0; SUCCEEDED(factory->EnumAdapters1(index, adapter.ReleaseAndGetAddressOf())); ++index) {
    DXGI_ADAPTER_DESC1 desc = {};
    adapter->GetDesc1(&desc);
    if (desc.VendorId == 0x10DE) break;
  }
  ComPtr<ID3D12Device> device;
  ComPtr<ID3D12CommandQueue> queue;
  ComPtr<ID3D12CommandAllocator> allocator;
  ComPtr<ID3D12GraphicsCommandList> list;
  constexpr D3D12_COMMAND_QUEUE_DESC QUEUE_DESC = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
  if (FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(device.GetAddressOf()))) || FAILED(device->CreateCommandQueue(&QUEUE_DESC, IID_PPV_ARGS(queue.GetAddressOf())))
      || FAILED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(allocator.GetAddressOf())))
      || FAILED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(list.GetAddressOf())))) {
    std::puts("FAIL: no D3D12 device");
    return 1;
  }
  const wchar_t* paths[] = {folder.c_str()};
  const NVSDK_NGX_FeatureCommonInfo common_info = {.PathListInfo = {.Path = paths, .Length = 1}};
  NVSDK_NGX_Parameter* parameters = nullptr;
  if (NVSDK_NGX_FAILED(NVSDK_NGX_D3D12_Init_with_ProjectID(talesofarise::dlss::PROJECT_ID, NVSDK_NGX_ENGINE_TYPE_CUSTOM, "1.0", L".",
                                                           device.Get(), &common_info))
      || NVSDK_NGX_FAILED(NVSDK_NGX_D3D12_GetCapabilityParameters(&parameters))) {
    std::puts("FAIL: NGX did not start");
    return 1;
  }
  for (const bool reconstruction : {false, true}) {
    const auto sizes = reconstruction ? ReadRenderSizes(NGX_DLSSD_GET_OPTIMAL_SETTINGS, parameters, WIDTH, HEIGHT)
                                      : ReadRenderSizes(NGX_DLSS_GET_OPTIMAL_SETTINGS, parameters, WIDTH, HEIGHT);
    for (size_t mode = 0; mode < sizes.size(); ++mode) {
      const RenderSizes& size = sizes[mode];
      std::printf("%-4s %-18s %4u x %4u (%u x %u to %u x %u)", reconstruction ? "RR" : "DLSS", NGX_MODE_NAMES[mode], size.width, size.height,
                  size.min_width, size.min_height, size.max_width, size.max_height);
      if (size.width == 0) {
        std::puts(": no size, not offered");
        CHECK(mode == RENDER_SIZES_ULTRA_QUALITY);  // the only one NVIDIA's guide does not list
        continue;
      }
      const NgxModeChoice choice = ChooseNgxMode(sizes, size.width, size.height, WIDTH, HEIGHT);
      CHECK(choice.known && choice.mode == mode && choice.inside_range);
      NVSDK_NGX_Handle* feature = nullptr;
      NVSDK_NGX_Result created = NVSDK_NGX_Result_Fail;
      if (reconstruction) {
        NVSDK_NGX_DLSSD_Create_Params create = {.InDenoiseMode = NVSDK_NGX_DLSS_Denoise_Mode_DLUnified,
                                                .InRoughnessMode = NVSDK_NGX_DLSS_Roughness_Mode_Unpacked,
                                                .InUseHWDepth = NVSDK_NGX_DLSS_Depth_Type_HW,
                                                .InWidth = size.width,
                                                .InHeight = size.height,
                                                .InTargetWidth = WIDTH,
                                                .InTargetHeight = HEIGHT,
                                                .InPerfQualityValue = NGX_MODES[mode],
                                                .InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_IsHDR | NVSDK_NGX_DLSS_Feature_Flags_MVLowRes};
        created = NGX_D3D12_CREATE_DLSSD_EXT(list.Get(), 1, 1, &feature, parameters, &create);
      } else {
        NVSDK_NGX_DLSS_Create_Params create = {.Feature = {.InWidth = size.width, .InHeight = size.height, .InTargetWidth = WIDTH,
                                                           .InTargetHeight = HEIGHT, .InPerfQualityValue = NGX_MODES[mode]},
                                               .InFeatureCreateFlags = NVSDK_NGX_DLSS_Feature_Flags_IsHDR | NVSDK_NGX_DLSS_Feature_Flags_MVLowRes};
        created = NGX_D3D12_CREATE_DLSS_EXT(list.Get(), 1, 1, &feature, parameters, &create);
      }
      std::printf(": create 0x%08X\n", static_cast<uint32_t>(created));
      CHECK(NVSDK_NGX_SUCCEED(created) && feature != nullptr);
      // The create's work done before the feature is let go.
      ComPtr<ID3D12Fence> fence;
      ID3D12CommandList* lists[] = {list.Get()};
      CHECK(SUCCEEDED(list->Close()) && SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(fence.GetAddressOf()))));
      queue->ExecuteCommandLists(1, lists);
      queue->Signal(fence.Get(), 1);
      fence->SetEventOnCompletion(1, nullptr);
      CHECK(SUCCEEDED(device->GetDeviceRemovedReason()));
      if (feature != nullptr) NVSDK_NGX_D3D12_ReleaseFeature(feature);
      CHECK(SUCCEEDED(allocator->Reset()) && SUCCEEDED(list->Reset(allocator.Get(), nullptr)));
    }
  }
  NVSDK_NGX_D3D12_DestroyParameters(parameters);
  NVSDK_NGX_D3D12_Shutdown1(device.Get());
  std::printf(failures == 0 ? "PASS: NGX's own sizes\n" : "FAILED %d\n", failures);
  return failures == 0 ? 0 : 1;
}
#endif

int wmain(int argc, wchar_t** argv) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);  // a crash keeps every line printed before it (R-670)
#ifdef _WIN64
  if (argc == 3 && std::wstring_view(argv[1]) == L"--real") return Real(argv[2]);
#endif
  int failures = 0;
  constexpr uint32_t L = NVSDK_NGX_DLSS_Hint_Render_Preset_L;
  constexpr uint32_t M = NVSDK_NGX_DLSS_Hint_Render_Preset_M;
  constexpr uint32_t K = NVSDK_NGX_DLSS_Hint_Render_Preset_K;
  constexpr uint32_t DEFAULT = NVSDK_NGX_DLSS_Hint_Render_Preset_Default;
  // Quality's optimal size at 3840x2160 output (66.7 %).
  constexpr unsigned int OPTIMAL_WIDTH = 2560;
  constexpr unsigned int OPTIMAL_HEIGHT = 1440;
  constexpr Case CASES[] = {
      {.name = "L 77 %", .inside_range = true, .preset = L, .active_width = 2957, .active_height = 1663, .expected_at_active = true},
      {.name = "M 77 %", .inside_range = true, .preset = M, .active_width = 2957, .active_height = 1663, .expected_at_active = true},
      {.name = "L ~72 %", .inside_range = true, .preset = L, .active_width = 2765, .active_height = 1555, .expected_at_active = true},
      {.name = "M ~72 %", .inside_range = true, .preset = M, .active_width = 2765, .active_height = 1555, .expected_at_active = true},
      {.name = "L one row above", .inside_range = true, .preset = L, .active_width = 2560, .active_height = 1441, .expected_at_active = true},
      {.name = "L 66.7 %", .inside_range = true, .preset = L, .active_width = 2560, .active_height = 1440, .expected_at_active = false},
      {.name = "M 66.7 %", .inside_range = true, .preset = M, .active_width = 2560, .active_height = 1440, .expected_at_active = false},
      {.name = "L 64 % (below)", .inside_range = true, .preset = L, .active_width = 2458, .active_height = 1382, .expected_at_active = false},
      {.name = "K 77 %", .inside_range = true, .preset = K, .active_width = 2957, .active_height = 1663, .expected_at_active = false},
      {.name = "Default 77 %", .inside_range = true, .preset = DEFAULT, .active_width = 2957, .active_height = 1663, .expected_at_active = false},
      {.name = "L outside (33 %)", .inside_range = false, .preset = L, .active_width = 1268, .active_height = 713, .expected_at_active = true},
      {.name = "K outside (33 %)", .inside_range = false, .preset = K, .active_width = 1268, .active_height = 713, .expected_at_active = true},
  };
  int control_misses = 0;
  for (const auto& test : CASES) {
    const bool at_active = CreatesAtActive(test.inside_range, test.preset, test.active_width, test.active_height,
                                           OPTIMAL_WIDTH, OPTIMAL_HEIGHT);
    const uint32_t created_width = (at_active ? test.active_width : OPTIMAL_WIDTH);
    const uint32_t created_height = (at_active ? test.active_height : OPTIMAL_HEIGHT);
    const bool control_at_active = !test.inside_range;
    const uint32_t control_width = (control_at_active ? test.active_width : OPTIMAL_WIDTH);
    const uint32_t control_height = (control_at_active ? test.active_height : OPTIMAL_HEIGHT);
    const bool lm = test.preset == L || test.preset == M;
    std::printf("%-18s created %ux%u (control %ux%u)\n", test.name, created_width, created_height, control_width,
                control_height);
    CHECK(at_active == test.expected_at_active);
    // The rule itself: no L / M input above its creation size; every other preset keeps today's size.
    if (lm) {
      CHECK(test.active_width <= created_width && test.active_height <= created_height);
    } else {
      CHECK(created_width == control_width && created_height == control_height);
    }
    if (lm && (test.active_width > control_width || test.active_height > control_height)) ++control_misses;
  }
  // The control must fail: today's choice leaves L / M above the optimal reallocating (5 cases).
  std::printf("control: %d L / M cases above the creation size\n", control_misses);
  CHECK(control_misses == 5);

  // NGX's answers at 3840x2160 for DLSS and for Ray Reconstruction (the same in both; SDK 310.9.16, measured 12-19), then
  // what no mode may be offered for: a failed query, a size of 0, an optimal size outside its range.
  const auto answer = [](NVSDK_NGX_Parameter*, unsigned int, unsigned int, NVSDK_NGX_PerfQuality_Value quality, unsigned int* width,
                         unsigned int* height, unsigned int* max_width, unsigned int* max_height, unsigned int* min_width,
                         unsigned int* min_height, float*) {
    const auto set = [&](RenderSizes sizes) {
      *width = sizes.width;
      *height = sizes.height;
      *min_width = sizes.min_width;
      *min_height = sizes.min_height;
      *max_width = sizes.max_width;
      *max_height = sizes.max_height;
      return NVSDK_NGX_Result_Success;
    };
    switch (quality) {
      case NVSDK_NGX_PerfQuality_Value_DLAA:             return set({3840, 2160, 3802, 2138, 3840, 2160});
      case NVSDK_NGX_PerfQuality_Value_MaxQuality:       return set({2560, 1440, 1920, 1080, 3840, 2160});
      case NVSDK_NGX_PerfQuality_Value_Balanced:         return set({2227, 1253, 1920, 1080, 3840, 2160});
      case NVSDK_NGX_PerfQuality_Value_MaxPerf:          return set({1920, 1080, 1920, 1080, 3840, 2160});
      case NVSDK_NGX_PerfQuality_Value_UltraPerformance: return set({1280, 720, 1280, 720, 1280, 720});
      default:                                           return NVSDK_NGX_Result_Fail;
    }
  };
  const NgxRenderSizes sizes = ReadRenderSizes(answer, nullptr, 3840, 2160);
  for (size_t mode = 0; mode < sizes.size(); ++mode) CHECK((sizes[mode].width != 0) == (mode != RENDER_SIZES_ULTRA_QUALITY));
  struct ModeCase {
    const char* name;
    uint32_t width;
    uint32_t height;
    uint32_t expected_mode;
    bool expected_inside;
  };
  constexpr ModeCase MODE_CASES[] = {
      {.name = "100 %", .width = 3840, .height = 2160, .expected_mode = RENDER_SIZES_DLAA, .expected_inside = true},
      {.name = "Custom 99 %", .width = 3808, .height = 2142, .expected_mode = RENDER_SIZES_QUALITY, .expected_inside = true},
      {.name = "Ultra Quality 77 %", .width = 2960, .height = 1665, .expected_mode = RENDER_SIZES_QUALITY, .expected_inside = true},
      {.name = "Quality", .width = 2560, .height = 1440, .expected_mode = RENDER_SIZES_QUALITY, .expected_inside = true},
      {.name = "Balanced", .width = 2227, .height = 1253, .expected_mode = RENDER_SIZES_BALANCED, .expected_inside = true},
      {.name = "58 %", .width = 2224, .height = 1251, .expected_mode = RENDER_SIZES_BALANCED, .expected_inside = true},
      {.name = "Performance", .width = 1920, .height = 1080, .expected_mode = RENDER_SIZES_PERFORMANCE, .expected_inside = true},
      {.name = "Custom 44 %", .width = 1696, .height = 954, .expected_mode = RENDER_SIZES_PERFORMANCE, .expected_inside = false},
      {.name = "Ultra Performance", .width = 1280, .height = 720, .expected_mode = RENDER_SIZES_ULTRA_PERFORMANCE, .expected_inside = true},
      {.name = "33 %", .width = 1268, .height = 713, .expected_mode = RENDER_SIZES_ULTRA_PERFORMANCE, .expected_inside = false},
      {.name = "Custom 1 %", .width = 32, .height = 18, .expected_mode = RENDER_SIZES_ULTRA_PERFORMANCE, .expected_inside = false},
  };
  for (const auto& test : MODE_CASES) {
    const NgxModeChoice choice = ChooseNgxMode(sizes, test.width, test.height, 3840, 2160);
    std::printf("%-18s %s\n", test.name, DescribeNgxMode(sizes, choice, K, test.width, test.height, 3840, 2160).c_str());
    CHECK(choice.known && choice.mode == test.expected_mode && choice.inside_range == test.expected_inside);
  }
  // A runtime with a size for Ultra Quality: its mode at that size, Quality's own kept.
  NgxRenderSizes with_ultra_quality = sizes;
  with_ultra_quality[RENDER_SIZES_ULTRA_QUALITY] = {2954, 1662, 1920, 1080, 3840, 2160};
  CHECK(ChooseNgxMode(with_ultra_quality, 2954, 1662, 3840, 2160).mode == RENDER_SIZES_ULTRA_QUALITY);
  CHECK(ChooseNgxMode(with_ultra_quality, 2560, 1440, 3840, 2160).mode == RENDER_SIZES_QUALITY);
  NgxRenderSizes no_balanced = sizes;
  no_balanced[RENDER_SIZES_BALANCED] = {};
  CHECK(ChooseNgxMode(no_balanced, 2227, 1253, 3840, 2160).mode == RENDER_SIZES_PERFORMANCE);
  CHECK(!ChooseNgxMode({}, 2560, 1440, 3840, 2160).known);
  struct ShareCase {
    std::array<uint32_t, 2> size;
    std::array<uint32_t, 2> display;
    uint32_t expected_mode;
  };
  constexpr ShareCase SHARE_CASES[] = {
      {{3840, 2160}, {3840, 2160}, RENDER_SIZES_DLAA},
      {{3808, 2142}, {3840, 2160}, RENDER_SIZES_QUALITY},
      {{2957, 1663}, {3840, 2160}, RENDER_SIZES_QUALITY},
      {{2560, 1440}, {3840, 2160}, RENDER_SIZES_QUALITY},
      {{2227, 1253}, {3840, 2160}, RENDER_SIZES_BALANCED},
      {{1920, 1080}, {3840, 2160}, RENDER_SIZES_PERFORMANCE},
      {{1696, 954}, {3840, 2160}, RENDER_SIZES_PERFORMANCE},
      {{1280, 720}, {3840, 2160}, RENDER_SIZES_ULTRA_PERFORMANCE},
      {{32, 18}, {3840, 2160}, RENDER_SIZES_ULTRA_PERFORMANCE},
      {{1485, 835}, {2560, 1440}, RENDER_SIZES_BALANCED},
      {{1720, 720}, {3440, 1440}, RENDER_SIZES_PERFORMANCE},
      {{1920, 1080}, {0, 0}, RENDER_SIZES_DLAA},
  };
  for (const auto& test : SHARE_CASES) {
    const NgxModeChoice choice = ChooseNgxMode({}, test.size[0], test.size[1], test.display[0], test.display[1]);
    std::printf("no sizes, %4u x %4u of %4u x %4u: %s\n", test.size[0], test.size[1], test.display[0], test.display[1], NGX_MODE_NAMES[choice.mode]);
    CHECK(!choice.known && choice.mode == test.expected_mode);
  }
  // The frame's mode. `told`: the display's size from the add-on; `answered`: the one NGX's sizes are for, `known` the features' bits.
  struct FrameCase {
    const char* name;
    uint32_t version = VERSION;
    std::array<uint32_t, 2> size = {1920, 1080};
    std::array<uint32_t, 2> told = {3840, 2160};
    uint32_t known = 0;
    std::array<uint32_t, 2> answered = {};
    uint32_t features = WARM_RAY_TRACING;
    uint32_t expected_mode = RENDER_SIZES_PERFORMANCE;
  };
  constexpr uint32_t DLSS_KNOWN = 1u << RENDER_SIZES_DLSS;
  constexpr uint32_t RR_KNOWN = 1u << RENDER_SIZES_RR;
  constexpr FrameCase FRAME_CASES[] = {
      {.name = "FSR 50 %, NGX never asked"},
      {.name = "FSR 58 %, NGX never asked", .size = {2227, 1253}, .expected_mode = RENDER_SIZES_BALANCED},
      {.name = "full size, NGX never asked", .size = {3840, 2160}, .expected_mode = RENDER_SIZES_DLAA},
      {.name = "FSR 50 % after DLSS ran", .known = DLSS_KNOWN, .answered = {3840, 2160}},
      {.name = "FSR at 1440p, sizes of 4K", .size = {1280, 720}, .told = {2560, 1440}, .known = DLSS_KNOWN, .answered = {3840, 2160}},
      {.name = "full 1440p, sizes of 4K", .size = {2560, 1440}, .told = {2560, 1440}, .known = DLSS_KNOWN, .answered = {3840, 2160}, .expected_mode = RENDER_SIZES_DLAA},
      {.name = "DLSS's sizes", .known = DLSS_KNOWN | RR_KNOWN, .answered = {3840, 2160}, .features = WARM_DLSS | WARM_RAY_TRACING},
      {.name = "Ray Reconstruction's sizes", .known = DLSS_KNOWN | RR_KNOWN, .answered = {3840, 2160}, .features = WARM_RECONSTRUCTION, .expected_mode = RENDER_SIZES_BALANCED},
      {.name = "Ray Reconstruction's not known", .known = DLSS_KNOWN, .answered = {3840, 2160}, .features = WARM_RECONSTRUCTION},
      {.name = "an unknown feature's bit", .known = 4u, .answered = {3840, 2160}},
      {.name = "display not told", .told = {}, .known = DLSS_KNOWN, .answered = {3840, 2160}},
      {.name = "nothing told or known", .told = {}, .expected_mode = RENDER_SIZES_DLAA},
      {.name = "an add-on of v40", .version = 40, .known = DLSS_KNOWN, .answered = {3840, 2160}},
      {.name = "an add-on of v35", .version = 35, .known = DLSS_KNOWN, .answered = {3840, 2160}, .expected_mode = RENDER_SIZES_DLAA},
  };
  static Shared shared = {};
  std::copy_n(sizes.begin(), RENDER_SIZES_V36_MODES, shared.render_sizes[RENDER_SIZES_DLSS]);
  // Another answer than DLSS's, to tell the two apart: Performance's size as Balanced's.
  shared.render_sizes[RENDER_SIZES_RR][RENDER_SIZES_BALANCED] = sizes[RENDER_SIZES_PERFORMANCE];
  for (const auto& test : FRAME_CASES) {
    shared.rt_width = test.size[0];
    shared.rt_height = test.size[1];
    shared.warm_output_width = test.told[0];
    shared.warm_output_height = test.told[1];
    shared.warm_features = test.features;
    shared.render_sizes_known = test.known;
    shared.render_sizes_output_width = test.answered[0];
    shared.render_sizes_output_height = test.answered[1];
    const uint32_t mode = FrameNgxMode(shared, test.version);
    std::printf("%-32s %s\n", test.name, NGX_MODE_NAMES[mode]);
    CHECK(mode == test.expected_mode);
  }
  const auto refused = [&](RenderSizes given, NVSDK_NGX_Result result) {
    const auto query = [&](auto*, auto, auto, auto, unsigned int* width, unsigned int* height, unsigned int* max_width,
                           unsigned int* max_height, unsigned int* min_width, unsigned int* min_height, float*) {
      *width = given.width;
      *height = given.height;
      *min_width = given.min_width;
      *min_height = given.min_height;
      *max_width = given.max_width;
      *max_height = given.max_height;
      return result;
    };
    return ReadRenderSizes(query, nullptr, 3840, 2160)[RENDER_SIZES_QUALITY].width == 0;
  };
  CHECK(!refused({2560, 1440, 1920, 1080, 3840, 2160}, NVSDK_NGX_Result_Success));
  CHECK(refused({2560, 1440, 1920, 1080, 3840, 2160}, NVSDK_NGX_Result_Fail));
  CHECK(refused({}, NVSDK_NGX_Result_Success));
  CHECK(refused({2560, 1440, 2600, 1080, 3840, 2160}, NVSDK_NGX_Result_Success));
  CHECK(refused({2560, 1440, 1920, 1080, 3841, 2160}, NVSDK_NGX_Result_Success));
  std::printf(failures == 0 ? "PASS\n" : "FAILED %d\n", failures);
  return failures == 0 ? 0 : 1;
}
