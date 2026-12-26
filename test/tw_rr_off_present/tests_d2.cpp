// R-2310 M1's control, Divinity 2's route (T4, G4, T5 and G5 of tests.cpp's bar): dlaa.hpp's present (registered before
// ray_tracing.hpp's, so `rays` is still the present before's) is the first after the method goes to Off; GT-VBGI
// (screen_space.hpp's ConstantsOf) and the rays' resolve read the flag in the next frame. Built with Divinity 2's
// generated headers (dlaa.hpp's and ue_light_bounce.hpp's embedded shaders).
#include <cstdio>
#include <cstdlib>

#include "src/games/divinity2originalsindefinitive/dlaa.hpp"
#include "src/games/talesofarise_dlss/ue_light_bounce.hpp"
#include "test/tw_sampler_lifetime/mock_reshade.hpp"

// utils/settings.hpp (through dlaa.hpp) names the add-on; ReShade's log goes nowhere.
extern "C" __declspec(dllexport) const char* const NAME = "RR off present test (Divinity 2)";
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
  namespace dlaa = divinity2::dlaa;
  auto& bridge = twattila::dlaa_bridge::bridge;
  constexpr float HISTORY = twattila::light_bounce::internal::HISTORY_SHARE;
  const twattila::light_bounce::Sliders gi = {.strength = 1.f, .temporal = 1.f, .checkerboard = 1.f, .denoise = 1.f};
  // ReShade always gives a queue; the present asks its device's API for the Texture LOD Bias (texture_lod_bias.hpp, SetTracking).
  mock::Device device;
  mock::CommandList commands;
  commands.owner = &device;
  mock::Queue queue;
  queue.commands = &commands;
  const auto present = [&queue] { dlaa::internal::OnPresent(&queue, nullptr, nullptr, nullptr, 0, nullptr); };

  // Present A: DLSS (5) with the Ray Reconstruction row on and the rays on; its frame's evaluation ran it.
  dlaa::sliders.method = 5.f;
  dlaa::sliders.ray_reconstruction = 1.f;
  dlaa::rays = true;
  present();
  bridge.reconstructing = true;
  bridge.reconstruction_answered = true;
  // A present that still asks it.
  present();
  CHECK("G4", bridge.reconstructing);
  CHECK("G5", bridge.reconstruction_answered);
  CHECK("G4", talesofarise::ue_light_bounce::ConstantsOf(gi, 1).history == 0.f);
  // B: Off; `rays` still the present before's (ray_tracing.hpp's present runs after dlaa.hpp's).
  dlaa::sliders.method = 0.f;
  present();
  CHECK("T4", !bridge.reconstructing);
  CHECK("T5", !bridge.reconstruction_answered);
  CHECK("T4", talesofarise::ue_light_bounce::ConstantsOf(gi, 2).history == HISTORY);

  if (failures != 0) {
    std::printf("RR OFF DIVINITY 2 FAIL (%d)\n", failures);
    return 1;
  }
  std::printf("RR OFF DIVINITY 2 PASS\n");
  return 0;
}
