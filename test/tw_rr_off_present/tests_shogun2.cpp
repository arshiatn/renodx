// R-2310 M1's control, Shogun 2's route (T3, G3, T5 and G5 of tests.cpp's bar): addon.cpp's present runs twattila
// light_bounce::Update (and ao_filter's, the same flag) before twshogun2::upscaling::SetUse records the present's use,
// so the first Update after the Off use (present B + 1) must give the Light Bounce its history, Checkerboard and
// denoiser back. Built with Shogun 2's generated headers (upscaling.hpp's and light_bounce.hpp's embedded shaders).
#include <cstdio>
#include <cstdlib>

#include "src/games/twattila/light_bounce.hpp"
#include "src/games/twshogun2completeedition/upscaling.hpp"

// utils/settings.hpp (through light_bounce.hpp) names the add-on; ReShade's log goes nowhere.
extern "C" __declspec(dllexport) const char* const NAME = "RR off present test (Shogun 2)";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}

static int failures = 0;
#define CHECK(bar, x)                                                    \
  do {                                                                   \
    if (!(x)) {                                                          \
      std::printf("FAIL %s line %d: %s\n", bar, __LINE__, #x);           \
      ++failures;                                                        \
    }                                                                    \
  } while (false)

int main() {
  auto& bridge = twattila::dlaa_bridge::bridge;
  auto& runtime = twattila::light_bounce::internal::runtime;
  constexpr uint32_t DLSS = twattila::dlaa_bridge::UPSCALER_DLSS + 1;
  constexpr uint32_t RR_PRESET = 1;  // a Ray Reconstruction preset + 1
  constexpr float HISTORY = twattila::light_bounce::internal::HISTORY_SHARE;
  // Strength 0: Update reads no swap chain (the history, Checkerboard and denoiser are set whatever the strength).
  const twattila::light_bounce::Sliders gi = {.strength = 0.f, .temporal = 1.f, .checkerboard = 1.f, .denoise = 1.f};
  // One present as addon.cpp OnPresent orders it: the Light Bounce's Update, then the bridge's use.
  const auto present = [&](uint32_t upscaler, uint32_t ray_reconstruction) {
    twattila::light_bounce::Update(nullptr, gi);
    twshogun2::upscaling::SetUse({.ray_tracing = true, .upscaler = upscaler, .ray_reconstruction = ray_reconstruction});
  };

  // Present A asks the helper's DLSS with Ray Reconstruction; its frame's evaluation ran it.
  present(DLSS, RR_PRESET);
  bridge.reconstructing = true;
  bridge.reconstruction_answered = true;
  // A present that still asks it: the readers see Ray Reconstruction, the flag stays.
  present(DLSS, RR_PRESET);
  CHECK("G3", runtime.settings.history == 0.f && runtime.settings.checkerboard == 0.f && !runtime.denoise);
  CHECK("G3", bridge.reconstructing);
  CHECK("G5", bridge.reconstruction_answered);
  // B: the game's DLSS (upscaler 0; the Ray Reconstruction row may stay on: upscaling.hpp Reconstructing is DLSS's alone).
  present(0, RR_PRESET);
  // B + 1: the first Update after B's use.
  twattila::light_bounce::Update(nullptr, gi);
  CHECK("T3", runtime.settings.history == HISTORY);
  CHECK("T3", runtime.settings.checkerboard == 1.f);
  CHECK("T3", runtime.denoise);
  CHECK("T3", !bridge.reconstructing);
  CHECK("T5", !bridge.reconstruction_answered);

  if (failures != 0) {
    std::printf("RR OFF SHOGUN 2 FAIL (%d)\n", failures);
    return 1;
  }
  std::printf("RR OFF SHOGUN 2 PASS\n");
  return 0;
}
