// The bars of ranges.py: every camera-distance range a player sets in metres reaches the helper as that many of the world's
// units, and the compact pass still reads a units range as that range (0: all of them in).
#include <windows.h>

#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <utility>

namespace {

float metre = 1.f;

float RangeScale() { return metre; }

struct {
  struct {
    float sway_range, grass_shadow_range, grass_range, units_range, light_range;
  } settings;
} runtime;

struct {
  float rt_units_range;
} shared;

float f16tof32(uint32_t value) { return DirectX::PackedVector::XMConvertHalfToFloat(static_cast<uint16_t>(value)); }

// The helper's packing, then the shader's reading.
float UnitsRangeRead(float sent) {
  shared.rt_units_range = sent;
  constexpr uint32_t version = 31;
  constexpr float harness_units_range = 0.f;
  const uint32_t units_range =
#include "packed.inc"
      ;
  const uint32_t sway_flags = 3u | (units_range << 16);
  return (sway_flags >> 16) == 0u ? 0.f :
#include "read.inc"
      ;
}

}  // namespace

int main() {
  int failures = 0;
  for (const float world : {1.f, 0.1f, 0.04f}) {
    metre = world;
    for (const float set : {0.f, 1.f, 6.f, 30.f, 120.f, 500.f}) {
      runtime.settings = {set, set, set, set, set};
      const std::array<std::pair<const char*, float>, 5> sent = {{
#include "sent.inc"
      }};
      for (const auto& [name, value] : sent) {
        const bool good = value == set * world;
        failures += good ? 0 : 1;
        if (!good) std::printf("FAIL %s: %g m at %g units a metre sent as %g units\n", name, set, world, value);
      }
      // A half float: 11 bits, so 1 / 2048 at most; whole metres in a battle exact.
      const float want = set * world;
      const float read = UnitsRangeRead(want);
      const bool good = world == 1.f ? read == want : std::fabs(read - want) <= want / 2048.f;
      failures += good ? 0 : 1;
      if (!good) std::printf("FAIL units range in the compact pass: %g units read as %g%s\n", want, read, read == 0.f ? " (all units in)" : "");
    }
  }
  std::printf("%s: %d failures\n", failures == 0 ? "PASS" : "FAIL", failures);
  return failures == 0 ? 0 : 1;
}
