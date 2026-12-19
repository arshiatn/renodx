// R-2310 M1's control (run.ps1; the bar below written before the fix, 12-18): Ray Reconstruction -> Off in the add-ons
// that keep dlaa_bridge's set when their anti-aliasing leaves the helper (they call no dlaa_bridge Release there). Only
// an evaluation sets bridge.reconstructing (dlaa_bridge.hpp Evaluate), and Off (the game's TAA, the game's DLSS) never
// reaches one: the flag the readers turn their history, Checkerboard and denoisers off by must go false from the use
// that asks no Ray Reconstruction. B = the first present whose use asks none (no evaluation after it); the bar, per
// route, at the first reader after B's use is recorded:
//   T1 Tales of Arise / Expeditions: Rome / Divinity 1 (talesofarise::upscaling::SetUse; GT-VBGI's constants built after
//      it in the same present: Tales dlss_graphics.hpp OnPresent, Expeditions ue_effects Update; Divinity 1's rays'
//      resolve in the next frame): after SetUse(B) the flag is false and ue_light_bounce::ConstantsOf (Temporal and
//      Checkerboard rows on) gives history HISTORY_SHARE and Checkerboard 1.
//   T2 Ryse (rysesonofrome::upscaling::SetUse from graphics.hpp UpdateHelper; its Light Bounce reads the flag at the next
//      frame's lighting draw): after SetUse(B) the flag is false.
//   T3 Shogun 2 (tests_shogun2.cpp: twshogun2::upscaling::SetUse after twattila light_bounce::Update in addon.cpp
//      OnPresent): at present B + 1 light_bounce::Update gives history HISTORY_SHARE, Checkerboard 1 and its denoiser.
//   T4 Divinity 2 (tests_d2.cpp: dlaa.hpp's present, before ray_tracing.hpp's, so `rays` is the present before's): after
//      it with the method at Off the flag is false and GT-VBGI's ConstantsOf (screen_space.hpp, the next frame) gives
//      history HISTORY_SHARE.
//   G (guards, each route): the set-up's Ray Reconstruction is seen by the readers (history 0, Checkerboard 0, denoiser
//      off), and a present whose use still asks it keeps the flag (the fix must not drop it while RR runs).
// Expected: T1-T4 FAIL at c18c47ff5 (the flag stays set until a restart), G PASS; after the fix all PASS. CPU only: no
// device, no helper (the evaluation's result is set as Evaluate's last lines set it).
// T5 (12-19, written before its fix), every route: B also takes bridge.reconstruction_answered down (as Release and a new
//    set), so the first present that asks Ray Reconstruction again asks no NRD before its evaluation: rt_core.hpp NrdAsked
//    false. G5: a present that still asks it keeps the answer, and Off itself asks NRD. Expected: T5 FAILs at 2c37c4044
//    (the old answer still stands for the flag the use took down), G5 and T1-T4 PASS; after the fix all PASS.
#include <cstdio>
#include <cstdlib>

#include "src/games/rysesonofrome/upscaling.hpp"
#include "src/games/talesofarise_dlss/ue_light_bounce.hpp"
#include "src/games/talesofarise_dlss/upscaling.hpp"
#include "src/games/twattila/rt_core.hpp"

// utils/settings.hpp (through ue_light_bounce.hpp) names the add-on; ReShade's log goes nowhere.
extern "C" __declspec(dllexport) const char* const NAME = "RR off present test";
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
  constexpr uint32_t DLSS = twattila::dlaa_bridge::UPSCALER_DLSS + 1;
  constexpr uint32_t RR_PRESET = 1;  // a Ray Reconstruction preset + 1
  constexpr float HISTORY = twattila::light_bounce::internal::HISTORY_SHARE;
  const twattila::light_bounce::Sliders gi = {.strength = 1.f, .temporal = 1.f, .checkerboard = 1.f, .denoise = 1.f};
  // The Denoiser row at NRD (its default), as the rays' settings follow the present's use.
  const auto nrd_asked = [](bool ray_reconstruction) {
    return twattila::rt_scene::internal::NrdAsked({.nrd = true, .ray_reconstruction = ray_reconstruction});
  };

  // T1: present A asks DLSS with Ray Reconstruction; its frame's evaluation ran it.
  talesofarise::upscaling::SetUse({.upscaler = DLSS, .ray_reconstruction = RR_PRESET, .width = 3840, .height = 2160});
  bridge.reconstructing = true;
  bridge.reconstruction_answered = true;
  const LightBounceConstants under_rr = talesofarise::ue_light_bounce::ConstantsOf(gi, 1);
  CHECK("G1", under_rr.history == 0.f && under_rr.checkerboard == 0.f);
  // A present that still asks it.
  talesofarise::upscaling::SetUse({.upscaler = DLSS, .ray_reconstruction = RR_PRESET, .width = 3840, .height = 2160});
  CHECK("G1", bridge.reconstructing);
  CHECK("G5", bridge.reconstruction_answered && !nrd_asked(true));
  CHECK("G1", talesofarise::ue_light_bounce::ConstantsOf(gi, 2).history == 0.f);
  // B: Off (the game's TAA): no upscaler, and AaSettings' Ray Reconstruction is DLSS's alone.
  talesofarise::upscaling::SetUse({.upscaler = 0, .ray_reconstruction = 0, .width = 3840, .height = 2160});
  CHECK("T1", !bridge.reconstructing);
  const LightBounceConstants after_off = talesofarise::ue_light_bounce::ConstantsOf(gi, 3);
  CHECK("T1", after_off.history == HISTORY);
  CHECK("T1", after_off.checkerboard == 1.f);
  CHECK("G5", nrd_asked(false));
  // Ray Reconstruction again, before its first evaluation.
  talesofarise::upscaling::SetUse({.upscaler = DLSS, .ray_reconstruction = RR_PRESET, .width = 3840, .height = 2160});
  CHECK("T5", !nrd_asked(true));

  // T2: Ryse's present A with Ray Reconstruction, its frame's evaluation ran it; a present that still asks it; B: Off
  // (UpdateHelper: no upscaler, no Ray Reconstruction).
  rysesonofrome::upscaling::SetUse({.upscaler = DLSS, .ray_reconstruction = RR_PRESET});
  bridge.reconstructing = true;
  bridge.reconstruction_answered = true;
  rysesonofrome::upscaling::SetUse({.upscaler = DLSS, .ray_reconstruction = RR_PRESET});
  CHECK("G2", bridge.reconstructing);
  CHECK("G5", bridge.reconstruction_answered && !nrd_asked(true));
  rysesonofrome::upscaling::SetUse({.upscaler = 0, .ray_reconstruction = 0});
  CHECK("T2", !bridge.reconstructing);
  CHECK("G5", nrd_asked(false));
  // The rays' settings follow this use from the next present (Ryse's addon.cpp updates them before UpdateHelper).
  rysesonofrome::upscaling::SetUse({.upscaler = DLSS, .ray_reconstruction = RR_PRESET});
  CHECK("T5", !nrd_asked(true));

  if (failures != 0) {
    std::printf("RR OFF TALES RYSE FAIL (%d)\n", failures);
    return 1;
  }
  std::printf("RR OFF TALES RYSE PASS\n");
  return 0;
}
