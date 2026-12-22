// The numbers of screen.py: the shaders' own expressions for GT-VBAO's radius and thickness (and the one pass's bounce radius)
// at a world's units a metre. A failure a line; the last line is the summary.
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>

namespace {

namespace frame_history {
std::atomic<uint32_t> campaign_frames = 0;
}

struct {
  float campaign_metre;
} host;

float RangeScale() {
  return
#include "scale.inc"
      ;
}

// The rows (metres) and what the present sets.
struct {
  float ssao_radius;
  float ssao_thickness;
  float light_bounce_radius;
  float units_per_metre;
} SI;

struct Radius {
  const char* game;
  float value;
};

float AttilaThickness(float distance) {
  const struct {
    float z;
  } position = {distance};
  return
#include "attila_thickness.inc"
      ;
}

float WarhammerThickness(float distance) {
  return
#include "warhammer_thickness.inc"
      ;
}

bool Near(float value, float want) { return std::fabs(value - want) <= want * 1.0e-6f; }

}  // namespace

int main() {
  int failures = 0;
  int judged = 0;
  const auto check = [&](const char* what, float world, float value, float want, bool exact) {
    ++judged;
    if (exact ? std::bit_cast<uint32_t>(value) == std::bit_cast<uint32_t>(want) : Near(value, want)) return;
    ++failures;
    std::printf("%s: %.9g units at %g units a metre, %.9g expected\n", what, value, world, want);
  };
  for (const float world : {1.f, 0.1f, 0.05f, 0.04f}) {
    // A battle (1): the host's scale is set, the map is not drawn.
    const bool battle = world == 1.f;
    host.campaign_metre = battle ? 0.04f : world;
    frame_history::campaign_frames = battle ? 0u : 2u;
    // The present's line (screen.py finds it in each game).
    SI.units_per_metre = RangeScale();
    for (const float radius : {0.5f, 12.5f, 25.f, 30.f}) {
      SI.ssao_radius = radius;
      SI.light_bounce_radius = 1.6f * radius;
      const std::array radii = {
          Radius{"Attila, Thrones of Britannia, Rome II",
#include "attila_radius.inc"
          },
#include "calls.inc"
      };
      for (const auto& [game, value] : radii) check(game, world, value, battle ? radius : radius * world, battle);
      const float bounce_reach =
#include "bounce_reach.inc"
          ;
      const float bounce_sample =
#include "bounce_sample.inc"
          ;
      check("the one pass's bounce reach", world, bounce_reach, battle ? SI.light_bounce_radius : SI.light_bounce_radius * world, battle);
      check("the one pass's bounce samples", world, bounce_sample, battle ? SI.light_bounce_radius : SI.light_bounce_radius * world, battle);
    }
    for (const float thickness : {0.02f, 0.1f, 0.5f}) {
      SI.ssao_thickness = thickness;
      // A place this many metres away: on the map as thick, in metres, as in a battle.
      for (const float metres : {0.f, 5.f, 50.f, 450.f, 1250.f, 3750.f}) {
        const float before = thickness * (1.f + 0.02f * metres);
        const float want = battle ? before : before * world;
        check("Attila's thickness", world, AttilaThickness(metres * world), want, battle);
        check("Warhammer II's thickness", world, WarhammerThickness(metres * world), want, battle);
      }
    }
  }
  std::printf("numbers: %d of %d right\n", judged - failures, judged);
  return failures == 0 ? 0 : 1;
}
