// The ray-traced Light Bounce's texel size under Ray Reconstruction (d_rrb_1212 T4 (a), plan line rrb-7, R-969 P1): through
// rt_scene::Configure, as the add-on calls it every present after light_bounce::Update, every (Ray-Traced Light Bounce
// Resolution 0-2, the render scale's effect steps 0-2, Ray Reconstruction requested yes / no and evaluated yes / no on its
// own, NRD's bounce yes / no, the rays: the bounce's / none / the sun shadows' alone):
// - not requested: the size of 45f999336's formula, 2^clamp(resolution - steps, 0, 3);
// - requested: a texel a render pixel (size 1), whatever the bridge evaluated (the gate's input is the request);
// - the denoise flag Update's: the Denoiser row on, Ray Reconstruction not evaluating; and DenoiserSmooths: that flag, but
//   not for a bounce of the rays (traced_rays) NRD cleaned;
// - the ray-traced bounce off: the screen-space trace's size (Update's) in every case. With no other ray effect Configure
//   drops the request; with the sun shadows' rays it keeps it, and SetRayTraced's early return must leave the size alone;
// - `look` (ReShade.ini [Total War] LightBounceResolutionUnderRR=1, ATN's look key): every case the not-requested size.
// Built as Attila 64 is (RENODX_TW_TRACED_GI_FORM, run.ps1's second program): the steps stay out of the ray-traced bounce's size,
// 2^resolution of the rendered one, also with Ray Reconstruction requested and refused (`rr_refused`); every other game keeps the two rows above.
// The Checkerboard stays off while the rays trace, and where Ray Reconstruction evaluates (R-2142, ATN 12-18 Q11: none of our
// history under it, whatever traces). The noise under Ray Reconstruction: white, new in each frame (R-3104).
// run.ps1 also builds five mutants that must FAIL: rt_scene.hpp's gate
// without its Ray Reconstruction term (forced on) and on the evaluated state (dlaa_bridge's `reconstructing`),
// light_bounce.hpp's DenoiserSmooths without NRD and with NRD whatever traced, and its noise under Ray Reconstruction the shared pattern.
// tests.exe [look]
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

#include "src/games/twattila/rt_scene.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "tw_bounce_rr";

static bool look_key = false;

extern "C" {
__declspec(dllexport) bool ReShadeRegisterAddon(void*, uint32_t) { return true; }
__declspec(dllexport) void ReShadeUnregisterAddon(void*) {}
__declspec(dllexport) void ReShadeLogMessage(void*, int, const char*) {}
// As ReShade's (source/addon.cpp): one element and its null, the size the count copied; only the look key is set.
__declspec(dllexport) bool ReShadeGetConfigValue(void*, void*, const char* section, const char* key, char* value,
                                                 size_t* size) {
  if (!look_key || std::strcmp(section, "Total War") != 0 || std::strcmp(key, "LightBounceResolutionUnderRR") != 0) {
    *size = 0;
    return false;
  }
  if (value == nullptr) {
    *size = 3;
  } else if (*size != 0) {
    value[0] = '1';
    value[1] = '\0';
    *size = 1;
  }
  return true;
}
__declspec(dllexport) void ReShadeSetConfigValue(void*, void*, const char*, const char*, const char*) {}
}

namespace bounce = twattila::light_bounce;

int main(int argc, char** argv) {
  look_key = (argc > 1 && std::strcmp(argv[1], "look") == 0);
  // Effect steps 0 / 1 / 2: DLAA (100 %), Quality (66.7 %), Ultra Performance (33.3 %) with Effects at Output Resolution on.
  constexpr float SHARES[3] = {1.f, 2.f / 3.f, 1.f / 3.f};
  // The screen-space trace's Resolution (Update's), apart from every ray-traced one: its size 8 / 4 / 2 by steps here.
  constexpr float SCREEN_RESOLUTION = 3.f;
  // The rays: the bounce's, none, the sun shadows' alone (the bounce off).
  enum Rays : int { BOUNCE, NONE, SUN_ALONE, RAYS_COUNT };
  int cases = 0;
  int failures = 0;
  for (int steps = 0; steps < 3; ++steps) {
    twattila::frame_history::effect_share.store(SHARES[steps]);
    const float measured_steps = twattila::frame_history::EffectSteps();
    if (measured_steps != static_cast<float>(steps)) {
      std::printf("FAIL: share %.4f gives %g effect steps, not %d\n", SHARES[steps], measured_steps, steps);
      return 2;
    }
    for (int rays = 0; rays < RAYS_COUNT; ++rays) {
      for (int resolution = 0; resolution < 3; ++resolution) {
        for (int requested = 0; requested < 2; ++requested) {
          for (int evaluated = 0; evaluated < 2; ++evaluated) {
            for (int cell = 0; cell < 4; ++cell) {
              const int nrd = cell % 2;
              const bool refused = cell >= 2;
              if (refused && evaluated != 0) continue;
              twattila::dlaa_bridge::bridge.rr_refused = refused;
              twattila::dlaa_bridge::bridge.reconstructing = (evaluated != 0);
              twattila::dlaa_bridge::bridge.nrd_bounce = (nrd != 0);
              bounce::Update(nullptr, {.resolution = SCREEN_RESOLUTION, .checkerboard = 1.f, .denoise = 1.f});
              twattila::rt_scene::Settings settings = {
                  .sun_shadows = (rays == SUN_ALONE),
                  .light_bounce = (rays == BOUNCE),
                  .light_bounce_resolution = static_cast<float>(resolution),
              };
              twattila::anti_aliasing::Settings aa = {.ray_reconstruction = (requested != 0)};
              twattila::rt_scene::Configure(settings, &aa);
              const auto& runtime = bounce::internal::runtime;
#if defined(RENODX_TW_TRACED_GI_FORM)
              const float own_size = std::exp2(static_cast<float>(resolution));
              const bool per_pixel = requested != 0 && !refused;
#else
              const float own_size = std::exp2(std::clamp(static_cast<float>(resolution - steps), 0.f, 3.f));
              const bool per_pixel = requested != 0;
#endif
              const float screen_size = std::exp2(std::clamp(SCREEN_RESOLUTION - static_cast<float>(steps), 0.f, 3.f));
              float want_size = screen_size;
              if (rays == BOUNCE) {
                want_size = ((per_pixel && !look_key) ? 1.f : own_size);
              }
              const bool want_denoise = (evaluated == 0);
              auto& objects = bounce::internal::runtime.objects;
              objects.traced_rays = true;
              const bool smooths_rays = bounce::internal::DenoiserSmooths();
              objects.traced_rays = false;
              const bool smooths_screen = bounce::internal::DenoiserSmooths();
              const float want_checkerboard = ((rays == BOUNCE || evaluated != 0) ? 0.f : 1.f);
              // Configure's clamp: Ray Reconstruction only with a ray-traced effect to denoise.
              const bool want_request = (requested != 0 && rays != NONE);
              const bool pass = runtime.settings.scale == want_size && runtime.denoise == want_denoise
                                && smooths_rays == (want_denoise && nrd == 0) && smooths_screen == want_denoise
                                && runtime.settings.checkerboard == want_checkerboard
                                && aa.ray_reconstruction == want_request;
              ++cases;
              if (!pass) {
                ++failures;
                std::printf("FAIL steps %d rays %d resolution %d requested %d refused %d evaluated %d nrd %d: size %g (want %g), "
                            "denoise %d (want %d), smooths rays %d screen %d, checkerboard %g (want %g), request %d (want %d)\n",
                            steps, rays, resolution, requested, refused ? 1 : 0, evaluated, nrd, runtime.settings.scale, want_size,
                            runtime.denoise ? 1 : 0, want_denoise ? 1 : 0, smooths_rays ? 1 : 0, smooths_screen ? 1 : 0, runtime.settings.checkerboard,
                            want_checkerboard, aa.ray_reconstruction ? 1 : 0, want_request ? 1 : 0);
              }
            }
          }
        }
      }
    }
  }
  twattila::dlaa_bridge::bridge.rr_refused = false;
  // The noise: under Ray Reconstruction white noise (below 0), another number each frame, Temporal Smoothing on or off; else 0 to 63, which stands
  // still with it off.
  for (const bool evaluated : {false, true}) {
    for (const float temporal : {0.f, 1.f}) {
      twattila::dlaa_bridge::bridge.reconstructing = evaluated;
      const float& noise = bounce::internal::runtime.settings.frame;
      bounce::Update(nullptr, {.temporal = temporal});
      const float first = noise;
      bounce::Update(nullptr, {.temporal = temporal});
      const bool pass = (evaluated ? (first < 0.f && noise < 0.f) : (first >= 0.f && first < 64.f && noise >= 0.f && noise < 64.f))
                        && (first != noise) == (evaluated || temporal != 0.f);
      ++cases;
      if (!pass) {
        ++failures;
        std::printf("FAIL noise: evaluated %d temporal %g: %g then %g\n", evaluated ? 1 : 0, temporal, first, noise);
      }
    }
  }
  std::printf("tw_bounce_rr%s: %d cases, %d failed: %s\n", look_key ? " (look key)" : "", cases, failures,
              failures ? "FAIL" : "PASS");
  return failures ? 1 : 0;
}
