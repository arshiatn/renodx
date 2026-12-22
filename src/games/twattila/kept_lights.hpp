/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * The rule follows RTX Remix's light manager (dxvk-remix a437ee8c, src/dxvk/rtx_render/rtx_light_manager.cpp:109-186,
 * Copyright (c) 2021-2026 NVIDIA CORPORATION, MIT License); no code of it is copied.
 */

#pragma once

// The torches that left the view stay in the list (R-2521): the game hands over only the torches it draws, so a wall, a
// puddle or a path would lose the light of every torch behind the camera (Constantinople: 648 in one second of a turn).
// [NV: RTX Remix's anti-culling for lights, rtx_light_manager.cpp:109-140 and :149-186: a light the game no longer hands over
// is kept while its sphere lies outside the camera's frustum, for at most 1,000 frames (rtx_options.h:677
// numFramesToExtendLightLifetime).]
// [OURS: the option, off by default there: Remix's default keeps by time alone, 100 frames, or for good what stood that long;
// a torch put out in full view would burn on.]
// [OURS: one that is missing inside the view goes at once, one that moved is not kept: that is Remix's rule for its moving
// lights (:118-123). Its option keeps those too outside the view; a carried torch would then burn on where it was last seen.]

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "./dlaa_helper/rt_light_list.hpp"
#include "./rt_light_match.h"

namespace twattila::kept_lights {

inline constexpr uint64_t KEPT_FRAMES = 1000;
// A torch that moved within so many of the frames it was last seen in is not kept. [OURS]
inline constexpr uint32_t MOVED_FRAMES = 10;
// How far inside the view's edge a torch still counts as outside, a share of its depth or, where that is more, of how far
// aside it stands: the game tests its own camera, ours can be off by the frame's jitter (half a pixel of a 1,280 wide picture:
// 0.0008), which turns the edge about the eye. By the depth alone a torch beside the camera got next to none. [OURS; for such
// differences Remix has a scale on the frustum's angle, rtx_options.h:678.] Without it a torch at the very edge would be taken
// for burnt out.
inline constexpr float EDGE_SLACK = 0.002f;

// `Light`: its `light` is xyz the place, w the reach (rt_core.hpp LocalLight).
template <typename Light>
class KeptLights {
 public:
  // A new readback: the game's torches in `drawn` (each once), drawn by `view_projection` (the camera's registers: clip =
  // (dot(position, [0..3]), ...)) in `frame`, the camera and frame OF THAT READBACK, not today's. No camera (a cut since the
  // last readback, another battle, no camera noted): the kept ones are forgotten. The result, the drawn torches and behind
  // them the kept ones, stands until the next call.
  const std::vector<Light>& Update(std::span<const Light> drawn, const std::optional<std::array<float, 16>>& view_projection, uint64_t frame) {
    const std::array<float, 16> camera = view_projection.value_or(std::array<float, 16>{});
    if (!view_projection) {
      drawn_.clear();
      steady_.clear();
      kept_.clear();
    }
    const std::array<std::array<float, 4>, 6> planes = Planes(camera);
    const auto outside = [&](const std::array<float, 4>& light) {
      const auto clip = [&](size_t row) {
        return std::abs(camera[row] * light[0] + camera[row + 1] * light[1] + camera[row + 2] * light[2] + camera[row + 3]);
      };
      const float away = std::max({clip(0), clip(4), clip(12)});
      return std::ranges::any_of(planes, [&](const std::array<float, 4>& plane) {
        return plane[0] * light[0] + plane[1] * light[1] + plane[2] * light[2] + plane[3] < EDGE_SLACK * away - light[3];
      });
    };

    MatchDrawn(drawn);
    now_steady_.assign(drawn.size(), MOVED_FRAMES);
    const size_t kept_before = kept_.size();
    for (size_t before = 0; before < drawn_.size(); ++before) {
      const std::array<float, 4>& light = drawn_[before].light;
      const uint32_t now = to_now_[before];
      const bool stands = steady_[before] >= MOVED_FRAMES;
      if (now != dlaa_helper::NO_MATCHING_LIGHT) {
        if (Distance(light, drawn[now].light) <= dlaa_helper::SHAKEN_LIGHT_DISTANCE
            && std::abs(light[3] - drawn[now].light[3]) <= RT_LIGHT_MATCH_REACH * std::max(light[3], drawn[now].light[3])) {
          now_steady_[now] = std::min(steady_[before] + 1, MOVED_FRAMES);
          continue;
        }
        // MatchLights took the other light of one place, or the nearest new torch within 3 m, for this one. A kept one may
        // have come back there instead (looked up below), and a standing torch outside the view did not change: the view's
        // edge took it and brought the other.
        is_new_[now] = 1;
        if (!stands || !outside(light)) {
          now_steady_[now] = 0;
          continue;
        }
      }
      if (stands && outside(light)) kept_.push_back({.light = drawn_[before], .seen = last_frame_});
    }
    const auto place_x = [](const Kept& kept) { return kept.light.light[0]; };
    if (kept_.size() != kept_before) {
      std::ranges::sort(kept_, {}, place_x);
    }

    // The kept ones: gone when drawn again (by place and reach, the light shaders' rule), inside the view, or too old.
    returned_.assign(kept_.size(), 0);
    for (size_t now = 0; now < drawn.size() && !kept_.empty(); ++now) {
      if (is_new_[now] == 0) continue;
      const std::array<float, 4>& light = drawn[now].light;
      size_t nearest = kept_.size();
      std::pair<float, float> nearest_by = {};  // distance, then the difference of the reaches: a torch is two lights at one place
      auto at = std::ranges::lower_bound(kept_, light[0] - RT_LIGHT_MATCH_DISTANCE, {}, place_x);
      for (; at != kept_.end() && place_x(*at) <= light[0] + RT_LIGHT_MATCH_DISTANCE; ++at) {
        const auto index = static_cast<size_t>(at - kept_.begin());
        const std::array<float, 4>& kept = at->light.light;
        const std::pair<float, float> by = {Distance(kept, light), std::abs(kept[3] - light[3])};
        if (returned_[index] != 0 || by.first >= RT_LIGHT_MATCH_DISTANCE || by.second > RT_LIGHT_MATCH_REACH * std::max(kept[3], light[3])) continue;
        if (nearest == kept_.size() || by < nearest_by) {
          nearest = index;
          nearest_by = by;
        }
      }
      if (nearest != kept_.size()) {
        returned_[nearest] = 1;
        now_steady_[now] = MOVED_FRAMES;
      }
    }
    size_t left = 0;
    for (size_t index = 0; index < kept_.size(); ++index) {
      if (returned_[index] != 0 || kept_[index].seen + KEPT_FRAMES <= frame || !outside(kept_[index].light.light)) continue;
      kept_[left++] = kept_[index];
    }
    kept_.resize(left);
    // Over the list's room the ones longest out of view go first.
    const size_t room = dlaa_helper::MAX_LISTED_TORCHES - std::min<size_t>(drawn.size(), dlaa_helper::MAX_LISTED_TORCHES);
    if (kept_.size() > room) {
      std::ranges::sort(kept_, std::ranges::greater{}, &Kept::seen);
      kept_.resize(room);
      std::ranges::sort(kept_, {}, place_x);
    }

    drawn_.assign(drawn.begin(), drawn.end());
    std::swap(steady_, now_steady_);
    last_frame_ = frame;
    lights_ = drawn_;
    for (const Kept& kept : kept_) lights_.push_back(kept.light);
    return lights_;
  }

 private:
  struct Kept {
    Light light;
    uint64_t seen;  // the last frame the game drew it in
  };

  static float Distance(const std::array<float, 4>& a, const std::array<float, 4>& b) {
    return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
  }

  // The view's planes, a point inside having dot(plane, (point, 1)) >= 0 for each, in metres. Either depth direction; a plane
  // that a projection does not have (an endless far one) lets everything in.
  static std::array<std::array<float, 4>, 6> Planes(const std::array<float, 16>& camera) {
    std::array<std::array<float, 4>, 6> planes = {};
    for (size_t index = 0; index < planes.size(); ++index) {
      const size_t axis = index / 2;
      std::array<float, 4>& plane = planes[index];
      for (size_t part = 0; part < 4; ++part) {
        // -w <= x, y <= w; 0 <= z <= w.
        const float along = camera[(axis * 4) + part];
        const float w = camera[12 + part];
        if (index % 2 == 1) {
          plane[part] = w - along;
        } else {
          plane[part] = (axis == 2) ? along : (w + along);
        }
      }
      const float length = std::hypot(plane[0], plane[1], plane[2]);
      if (length > 1.e-5f) {
        for (float& part : plane) part /= length;
      } else {
        plane = {0.f, 0.f, 0.f, std::numeric_limits<float>::max()};
      }
    }
    return planes;
  }

  // Which torch of the last readback is which of this one: rt_light_list.hpp MatchLights. The readback gives its torches in
  // the order of their place and reach, so nearly all pair in one walk through both lists; what is left goes to MatchLights
  // (its answer does not hang on the order).
  void MatchDrawn(std::span<const Light> drawn) {
    to_now_.assign(drawn_.size(), dlaa_helper::NO_MATCHING_LIGHT);
    is_new_.assign(drawn.size(), 0);
    rest_before_.clear();
    rest_now_.clear();
    rest_before_places_.clear();
    rest_now_places_.clear();
    const auto leave = [](const Light& light, size_t index, std::vector<uint32_t>* rest, std::vector<dlaa_helper::LightPlace>* places) {
      rest->push_back(static_cast<uint32_t>(index));
      places->push_back({.place = {light.light[0], light.light[1], light.light[2]}, .reach = light.light[3]});
    };
    size_t before = 0;
    size_t now = 0;
    while (before < drawn_.size() || now < drawn.size()) {
      if (before < drawn_.size() && now < drawn.size() && drawn_[before].light == drawn[now].light) {
        to_now_[before++] = static_cast<uint32_t>(now++);
      } else if (now == drawn.size() || (before < drawn_.size() && drawn_[before].light < drawn[now].light)) {
        leave(drawn_[before], before, &rest_before_, &rest_before_places_);
        ++before;
      } else {
        leave(drawn[now], now, &rest_now_, &rest_now_places_);
        ++now;
      }
    }
    for (const uint32_t rest : rest_now_) is_new_[rest] = 1;
    if (rest_before_.empty() || rest_now_.empty()) return;
    dlaa_helper::MatchLights(rest_now_places_, rest_before_places_, &maps_);
    for (size_t rest = 0; rest < rest_before_.size(); ++rest) {
      const uint32_t match = maps_.previous_to_current[rest];
      if (match == dlaa_helper::NO_MATCHING_LIGHT) continue;
      to_now_[rest_before_[rest]] = rest_now_[match];
      is_new_[rest_now_[match]] = 0;
    }
  }

  std::vector<Light> drawn_;      // the last readback's
  std::vector<uint32_t> steady_;  // for each of them the frames it was seen in since it last moved, MOVED_FRAMES at most
  uint64_t last_frame_ = 0;
  std::vector<Kept> kept_;  // by x
  std::vector<Light> lights_;
  // Kept between calls for their room.
  std::vector<uint32_t> now_steady_;
  std::vector<uint8_t> returned_;
  std::vector<uint32_t> to_now_;  // of the last readback's torches, in this one
  std::vector<uint8_t> is_new_;   // of this one's: no torch of the last readback stood there
  std::vector<uint32_t> rest_before_;
  std::vector<uint32_t> rest_now_;
  std::vector<dlaa_helper::LightPlace> rest_before_places_;
  std::vector<dlaa_helper::LightPlace> rest_now_places_;
  dlaa_helper::LightMaps maps_;
};

}  // namespace twattila::kept_lights
