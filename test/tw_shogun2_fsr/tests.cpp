// Shogun 2: the game's own FSR takes the way of its DLSS (game_dlss.hpp): AMD's and Intel's players can't choose the game's DLSS.
// The game's module is loaded without being started (no imports resolved, no code of its own run), Install hooks its functions, then
// its FSR dispatch is called as its FSR pass calls it (the call found in the module, not in game_dlss.hpp):
// 1. The add-on's evaluation gets the pass's colour, depth, motion, output, reactive mask, jitter, motion scale and size; the helper's
//    answer ends it (the game's FSR not run, FFX_OK).
// 2. At 50 % (after UpdateFeature, as at a present) the size is the render size, the jitter in its pixels; not in the helper's hands
//    the game's FSR runs with both (its own code: it refuses the empty context it is given, FFX_ERROR_INVALID_POINTER).
// 3. The display size and the count of evaluations follow (the page's red line, the render scale and the jitter go by them).
// tests.exe <empire.retail.x64.dll>
#include <windows.h>

#include <d3d11.h>

#include <array>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "src/games/twshogun2completeedition/game_dlss.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "Shogun 2 FSR test";
extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char*, const char*, char*, size_t*) { return false; }
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
__declspec(dllexport) void ReShadeRegisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeRegisterEventForAddon(void*, reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEvent(reshade::addon_event, void*) {}
__declspec(dllexport) void ReShadeUnregisterEventForAddon(void*, reshade::addon_event, void*) {}
}

namespace {

int failures = 0;

void Check(bool passed, const char* format, ...) {
  std::printf("%s ", passed ? "PASS" : "FAIL");
  va_list arguments;
  va_start(arguments, format);
  std::vprintf(format, arguments);
  va_end(arguments);
  std::printf("\n");
  failures += passed ? 0 : 1;
}

// The dispatch description by the pass's own offsets (its stack frame: rbp - 0x20 the start).
struct Description {
  std::array<uint8_t, 0x530> bytes = {};
  template <typename T>
  void Set(size_t offset, T value) {
    std::memcpy(bytes.data() + offset, &value, sizeof(value));
  }
  template <typename T>
  T Get(size_t offset) const {
    T value;
    std::memcpy(&value, bytes.data() + offset, sizeof(value));
    return value;
  }
};
constexpr size_t COLOR = 0x8, DEPTH = 0xb8, MOTION = 0x168, REACTIVE = 0x2c8, OUTPUT = 0x428, JITTER = 0x4d8, MOTION_SCALE = 0x4e0, RENDER_SIZE = 0x4e8,
                 UPSCALE_SIZE = 0x4f0, FRAME_TIME = 0x500, RESET = 0x508;

Description Frame(int frame) {
  Description description;
  description.Set(0, uintptr_t{0x1000});  // the context: never used here
  description.Set(COLOR, uintptr_t{0x2000});
  description.Set(DEPTH, uintptr_t{0x3000});
  description.Set(MOTION, uintptr_t{0x4000});
  description.Set(REACTIVE, uintptr_t{0x5000});
  description.Set(OUTPUT, uintptr_t{0x6000});
  description.Set(JITTER, std::array<float, 2>{0.25f, -0.375f});
  description.Set(MOTION_SCALE, std::array<float, 2>{-1.f, 1.f});
  description.Set(RENDER_SIZE, std::array<uint32_t, 2>{3840, 2160});
  description.Set(UPSCALE_SIZE, std::array<uint32_t, 2>{3840, 2160});
  description.Set(FRAME_TIME, 16.f);
  description.Set(RESET, frame == 0);
  return description;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::printf("tests <empire.retail.x64.dll>\n");
    return 2;
  }
  HMODULE module = LoadLibraryExA(argv[1], nullptr, DONT_RESOLVE_DLL_REFERENCES);
  if (module == nullptr) {
    std::printf("FAIL setup: the game's module (%lu)\n", GetLastError());
    return 2;
  }
  // The FSR pass's end: lea rdx, [rbp - 0x20]; inc rax; movss [rbp + 0x4f4], xmm0; ... call.
  constexpr std::array<uint8_t, 15> PASS = {0x48, 0x8D, 0x55, 0xE0, 0x48, 0xFF, 0xC0, 0xF3, 0x0F, 0x11, 0x85, 0xF4, 0x04, 0x00, 0x00};
  auto* const base = reinterpret_cast<uint8_t*>(module);
  const auto* const headers = reinterpret_cast<const IMAGE_NT_HEADERS*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
  const auto* const section = IMAGE_FIRST_SECTION(headers);
  uint8_t* call = nullptr;
  for (uint8_t* at = base + section->VirtualAddress; at < base + section->VirtualAddress + section->Misc.VirtualSize - 64; ++at) {
    if (std::memcmp(at, PASS.data(), PASS.size()) != 0) continue;
    for (call = at + PASS.size(); *call != 0xE8;) ++call;
    break;
  }
  if (call == nullptr) {
    std::printf("FAIL setup: the FSR pass\n");
    return 2;
  }
  int32_t distance = 0;
  std::memcpy(&distance, call + 1, sizeof(distance));
  using Dispatch = uint32_t (*)(void* fsr, void* description);
  const auto dispatch = reinterpret_cast<Dispatch>(call + 5 + distance);

  twshogun2::game_dlss::Install();
  std::vector<NVSDK_NGX_D3D11_DLSS_Eval_Params> evaluations;
  bool helper = true;
  twshogun2::game_dlss::SetEvaluateCallback([&](ID3D11DeviceContext* context, NVSDK_NGX_D3D11_DLSS_Eval_Params* eval) {
    Check(reinterpret_cast<uintptr_t>(context) == 0x1000, "the pass's context");
    evaluations.push_back(*eval);
    return helper;
  });
  const uint64_t before = twshogun2::game_dlss::Evaluations();

  auto description = Frame(0);
  uint32_t result = dispatch(nullptr, &description);
  Check(evaluations.size() == 1 && result == 0, "the helper's frame: %zu evaluations, the dispatch's answer 0x%08X", evaluations.size(), result);
  if (!evaluations.empty()) {
    const auto& eval = evaluations.back();
    const auto address = [](const void* pointer) { return reinterpret_cast<uintptr_t>(pointer); };
    Check(address(eval.Feature.pInColor) == 0x2000 && address(eval.pInDepth) == 0x3000 && address(eval.pInMotionVectors) == 0x4000
              && address(eval.pInIsParticleMask) == 0x5000 && address(eval.Feature.pInOutput) == 0x6000, "its textures");
    Check(eval.InJitterOffsetX == 0.25f && eval.InJitterOffsetY == -0.375f && eval.InMVScaleX == -1.f && eval.InMVScaleY == 1.f && eval.InReset == 1
              && eval.InRenderSubrectDimensions.Width == 3840 && eval.InRenderSubrectDimensions.Height == 2160, "its jitter, motion scale, reset and size");
  }
  Check(twshogun2::game_dlss::Evaluations() == before + 1 && twshogun2::game_dlss::DisplaySize() == std::array<uint32_t, 2>{3840, 2160},
        "counted, the display size %u x %u", twshogun2::game_dlss::DisplaySize()[0], twshogun2::game_dlss::DisplaySize()[1]);

  helper = false;
  twshogun2::game_dlss::RequestScale(0.5f);
  const float scale = twshogun2::game_dlss::UpdateFeature();
  twshogun2::game_dlss::SetFrameScaled(true);  // as the present before this frame
  description = Frame(1);
  result = dispatch(nullptr, &description);
  const auto jitter = description.Get<std::array<float, 2>>(JITTER);
  const auto size = description.Get<std::array<uint32_t, 2>>(RENDER_SIZE);
  Check(evaluations.size() == 2 && result == 0x80000000u, "the game's own at 50 %%: %zu evaluations, FSR's own answer 0x%08X", evaluations.size(), result);
  Check(scale == 0.5f && size == std::array<uint32_t, 2>{1920, 1080} && jitter[0] == 0.125f && jitter[1] == -0.1875f,
        "it runs at %u x %u with the jitter (%.4f, %.4f)", size[0], size[1], jitter[0], jitter[1]);

  twshogun2::game_dlss::SetEvaluateCallback(nullptr);
  twshogun2::game_dlss::Uninstall();
  description = Frame(2);
  dispatch(nullptr, &description);
  Check(evaluations.size() == 2 && description.Get<std::array<uint32_t, 2>>(RENDER_SIZE) == std::array<uint32_t, 2>{3840, 2160}, "uninstalled: the game's own again");
  if (failures == 0) {
    std::printf("PASS\n");
  } else {
    std::printf("FAILED: %d\n", failures);
  }
  std::fflush(stdout);
  TerminateProcess(GetCurrentProcess(), (failures == 0) ? 0 : 1);
}
