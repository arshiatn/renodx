// DLSS Super Resolution's creation size (talesofarise_dlss/ngx_backend.hpp CreatesAtActive; critic X38): presets L / M
// above NVIDIA's optimal size are created at the active size (DLSS guide 3.2.2.1 (3): an input above the creation size
// reallocates), every other case keeps today's size. CONTROL = the size choice before X38 (the active size only outside
// NVIDIA's range): it must fail the L / M cases above the optimal.
// And the one choice of NVIDIA's mode for DLSS and Ray Reconstruction (dlaa_helper/ngx_mode.hpp; R-2322b M3) on NGX's own
// answers: DLAA at the output's size, else the closest mode whose range holds the size, else the closest.
#include <cstdint>
#include <cstdio>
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
int main() {
  std::setvbuf(stdout, nullptr, _IONBF, 0);  // a crash keeps every line printed before it (R-670)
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
  for (size_t mode = 0; mode < sizes.size(); ++mode) CHECK(sizes[mode].width != 0 && sizes[mode].max_width != 0);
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
  NgxRenderSizes no_balanced = sizes;
  no_balanced[RENDER_SIZES_BALANCED] = {};
  CHECK(ChooseNgxMode(no_balanced, 2227, 1253, 3840, 2160).mode == RENDER_SIZES_PERFORMANCE);
  CHECK(!ChooseNgxMode({}, 2560, 1440, 3840, 2160).known);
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
