// The bars of record_word.py: the game's cut-off into a record's word (rt_d3d12.hpp cutoff_of), out of it at a hit (rt_scene.hlsli AlphaPasses)
// and into a bake (rt_d3d12.hpp SetAlphaTest), against the game's own rule. Exit 0: all hold, 1: not.
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <initializer_list>
#include <limits>
#include <vector>

namespace {

float harness_cutoff = 0.f;

using uint = uint32_t;
#include "below.inc"
#include "marks.inc"

float asfloat(uint word) { return std::bit_cast<float>(word); }

struct Record {
  uint w = 0;
};

struct Mask {
  uint mips = 0;  // 0: not on the card yet
};

// HLSL's own two (`or` is a word of C++: record_word.py writes hlsl_or).
bool hlsl_or(bool one, bool other) { return one || other; }
bool select(bool first, bool one, bool other) { return first ? one : other; }

bool Hit(const Record& record, const Mask& mask, uint record_flags, float value) {
  constexpr float share = 1.f;  // nothing fades
#include "hit.inc"
}

#include "bake.inc"

// The OMM SDK's rule (omm.h:1026): above the cut-off one state, at or below it the other.
bool Baked(float cutoff, bool kept_below, float value) {
  struct {
    float cutoff;
  } const bake = {cutoff};
  struct {
    float alphaCutoff;
  } desc = {};
  auto* const input = &desc;
#include "bake_at.inc"
  return (value > desc.alphaCutoff) != kept_below;
}

}  // namespace

int main() {
#include "own.inc"
  // A mask's values: 8 bits, and halfway between two of them (the filter).
  std::vector<float> values;
  for (uint32_t half = 0; half <= 510; ++half) values.push_back(static_cast<float>(half) / 510.f);
  uint32_t marked = 0;
  uint32_t hits = 0;
  uint32_t holes = 0;
  uint32_t bakes = 0;
  uint32_t asked = 0;
  for (const float harness : {0.f, 0.4f}) {
    harness_cutoff = harness;
    for (const float own : {-2.f, -0.3f, -std::numeric_limits<float>::min(), -0.f, 0.f, 0.001f, 1.f / 255.f, 0.3f, 0.376f, 0.5f, 128.f / 255.f, 1.f, 1.5f}) {
      const float cutoff = cutoff_of(own);
      const uint word = std::bit_cast<uint>(cutoff);
      if ((word & RECORD_SEVERED) != 0u) {
        ++marked;
        std::printf("  %g is sent with the cut's mark\n", own);
      }
      for (const bool kept_below : {false, true}) {
        if (kept_below && own < 0.f) continue;  // the add-on refuses it: nothing would be kept (pixel_coverage.hpp CutOffOf)
        const float rule = (harness > 0.f) ? harness : own;
        for (const float value : values) {
          const bool kept = kept_below ? (value <= rule) : (value >= rule);
          for (const uint cut : {0u, RECORD_SEVERED}) {
            const uint flags = kept_below ? RECORD_KEPT_BELOW : 0u;
            hits += (Hit({.w = word | cut}, {.mips = 1u}, flags, value) != kept) ? 1u : 0u;
            holes += Hit({.w = word | cut}, {.mips = 0u}, flags, value) ? 0u : 1u;  // without its texture: solid
          }
          bakes += (Baked(cutoff, kept_below, value) != kept) ? 1u : 0u;
          ++asked;
        }
      }
    }
  }
  std::printf("  %u cut-offs with the cut's mark, %u hits and %u bakes of %u values not as the game keeps them, %u holes without a texture\n", marked, hits, bakes, asked, holes);
  return (marked == 0 && hits == 0 && bakes == 0 && holes == 0) ? 0 : 1;
}
