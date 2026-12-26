// The bars of ranges.py: every camera-distance range a player sets in metres reaches the helper as that many of the world's
// units, and the compact pass still reads a units range as that range (0: all of them in).
#include <windows.h>

#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string_view>

namespace {

namespace frame_history {
std::atomic<uint32_t> campaign_frames = 0;
}

struct {
  float campaign_metre;
  float campaign_figure_metre;
  bool campaign_sea_level;
} host;

namespace dlaa_bridge {
struct {
  std::atomic<float> metres_per_unit;
} bridge;
}  // namespace dlaa_bridge

float RangeScale() {
  return
#include "scale.inc"
      ;
}

float FigureScale() {
  return
#include "figures.inc"
      ;
}

struct {
  struct {
    float sway_range, grass_shadow_range, grass_range, units_range, light_range, ambient_range, light_size;
    bool trees_sway;
  } settings;
} runtime;

struct Sent {
  const char* name;
  float value;
  float metres;
};

struct Shared {
  float rt_units_range, rt_bounce_range, rt_reflection_range, rt_ambient_range, metres_per_unit;
} shared;

float f16tof32(uint32_t value) { return DirectX::PackedVector::XMConvertHalfToFloat(static_cast<uint16_t>(value)); }

// The lights' cut-off, squared.
float Reach(float range) {
  return
#include "reach.inc"
      ;
}

constexpr float ALL_IN = -1.f;

// The helper's packing, then the shader's reading (ALL_IN: no range asked for).
float UnitsRangeRead(float sent) {
  shared.rt_units_range = sent;
  constexpr uint32_t version = 31;
  constexpr float harness_units_range = 0.f;
  const uint32_t units_range =
#include "packed.inc"
      ;
  constexpr uint32_t SWAY_CUT = 1u;
  constexpr uint32_t DRAW_UNIT = 2048u;
  constexpr struct {
    uint32_t z;
  } kind = {DRAW_UNIT};
  const uint32_t packed = [&](uint32_t sway_flags) {
    return
#include "flags.inc"
        ;
  }(3u);
  return [&](uint32_t sway_flags) {
    return (
#include "asked.inc"
               )
               ?
#include "read.inc"
               : ALL_IN;
  }(packed);
}

constexpr float
#include "limit.inc"
    ;

float UnitsPerMetre(const Shared& shared, uint32_t version) {
  return
#include "units.inc"
      ;
}

// The shaders' scale, from the eye's w.
struct {
  float w;
} eye;
float ShaderUnitsPerMetre() {
  return
#include "shader_units.inc"
      ;
}

// What the helper makes of one range sent to all four: the bounce, the reflections, the paths' AO, the AO.
std::array<float, 4> Lowest(float sent) {
  constexpr uint32_t version = 40;
  constexpr float AMBIENT_RANGE_MAX = 200.f;
  shared.rt_bounce_range = shared.rt_reflection_range = shared.rt_ambient_range = sent;
  const float ambient_range = sent;
  [[maybe_unused]] const float units_per_metre = UnitsPerMetre(shared, version);  // the AO clamp's
  return {
#include "bounce.inc"
      ,
#include "reflection.inc"
      ,
#include "path_ambient.inc"
      ,
#include "ambient.inc"
  };
}

bool Near(float value, float want) { return std::fabs(value - want) <= want * 1.0e-6f; }

}  // namespace

int main() {
  int failures = 0;
  // A unit of a centimetre (Tales of Arise, Expeditions: Rome, R.U.S.E.) keeps the lowest ranges it had.
  shared.metres_per_unit = 0.01f;
  if (Lowest(0.01f) != std::array{0.5f, 0.5f, 0.1f, 0.1f}) {
    ++failures;
    std::printf("FAIL the lowest ranges changed where a unit is a centimetre\n");
  }
  for (const float world : {1.f, 0.1f, 0.05f, 0.04f}) {
    // A battle (1): the host's scale is set, the map is not drawn.
    host.campaign_metre = (world == 1.f) ? 0.04f : world;
    host.campaign_figure_metre = 0.66f;  // the soldiers', beside every map's own
    frame_history::campaign_frames = (world == 1.f) ? 0u : 2u;
    dlaa_bridge::bridge.metres_per_unit = shared.metres_per_unit = 1.f / RangeScale();
    // An eye that was sent carries the scale (a battle's 1 exactly, so no length of it moves); without one a unit is a metre.
    {
      constexpr uint32_t version = 43;
      eye.w =
#include "eye.inc"
          ;
      const float scale = ShaderUnitsPerMetre();
      eye.w = 0.f;
      const bool good = (world == 1.f ? scale == 1.f : Near(scale, world)) && ShaderUnitsPerMetre() == 1.f;
      failures += good ? 0 : 1;
      if (!good) std::printf("FAIL the shaders' scale is %g at %g units a metre, %g without an eye\n", scale, world, ShaderUnitsPerMetre());
    }
    for (const bool sea_level : {false, true}) {
      host.campaign_sea_level = sea_level;
      const uint32_t sea =
#include "sea.inc"
          ;
      const bool good = sea == ((world != 1.f && sea_level) ? 1u : 0u);
      failures += good ? 0 : 1;
      if (!good) std::printf("FAIL rt_positions' sea is %u at %g units a metre, campaign_sea_level %d\n", sea, world, sea_level ? 1 : 0);
    }
    for (const float metres : {0.01f, 0.2f, 1.f, 10.f}) {
      const std::array<float, 4> got = Lowest(metres * world);
      const std::array want = {std::max(metres, 0.5f), std::max(metres, 0.5f), std::max(metres, 0.1f), std::max(metres, 0.1f)};
      for (size_t index = 0; index < got.size(); ++index) {
        const bool good = Near(got[index], want[index] * world);
        failures += good ? 0 : 1;
        if (!good) std::printf("FAIL helper range %zu: %g m at %g units a metre taken as %g units\n", index, metres, world, got[index]);
      }
    }
    // "No limit" stays that far, on the map too: the bounce's rays and their first ones for the sky.
    if (const auto limit = Lowest(1.0e6f * world); !Near(limit[0], 1.0e6f * world) || !Near(limit[2], 1.0e6f * world)) {
      ++failures;
      std::printf("FAIL no limit at %g units a metre taken as %g and %g units\n", world, limit[0], limit[2]);
    }
    for (const float set : {0.f, 1.f, 6.f, 30.f, 120.f, 500.f}) {
      // Each its own value: one sent as another's shows.
      runtime.settings = {set, 2.f * set, 3.f * set, 4.f * set, 5.f * set, 6.f * set, 7.f * set};
      const std::array sent = {
#include "sent.inc"
      };
      for (const auto& [name, value, metres] : sent) {
        const float scale = (std::string_view(name) != "units_range") ? world : (world == 1.f) ? 1.f : 0.66f;
        const bool good = value == metres * scale && Reach(value) == value * value;
        failures += good ? 0 : 1;
        if (!good) std::printf("FAIL %s: %g m at %g units a metre sent as %g units\n", name, metres, world, value);
      }
      // Swaying Trees at Any Distance: the sway's range with the sign set, 0 too; the others as they were.
      runtime.settings.trees_sway = true;
      const std::array with_trees = {
#include "sent.inc"
      };
      for (size_t index = 0; index < sent.size(); ++index) {
        const bool sways = std::string_view(sent[index].name) == "sway_range";
        const bool good = std::fabs(with_trees[index].value) == sent[index].value && std::signbit(with_trees[index].value) == sways;
        failures += good ? 0 : 1;
        if (!good) std::printf("FAIL %s with Swaying Trees at Any Distance: %g, not %g with%s the sign\n", sent[index].name, with_trees[index].value, sent[index].value, sways ? "" : "out");
      }
      const float screen =
#include "screen.inc"
          ;
      if (!Near(screen, runtime.settings.light_range * world)) {
        ++failures;
        std::printf("FAIL screen-space lights: %g m at %g units a metre sent as %g units\n", runtime.settings.light_range, world, screen);
      }
      // A half float: 11 bits, so 1 / 2048 at most; whole metres in a battle exact.
      const float want = (set > 0.f) ? set * world : ALL_IN;
      const float read = UnitsRangeRead(set * world);
      const bool good = (world == 1.f || set == 0.f) ? read == want : std::fabs(read - want) <= want / 2048.f;
      failures += good ? 0 : 1;
      if (!good) std::printf("FAIL units range in the compact pass: %g units read as %g%s\n", set * world, read, read == ALL_IN ? " (all units in)" : "");
    }
  }
  std::printf("%s: %d failures\n", failures == 0 ? "PASS" : "FAIL", failures);
  return failures == 0 ? 0 : 1;
}
