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
// [NV: RTX Remix's anti-culling for lights, rtx_light_manager.cpp:121-131 and :149-186: a light the game no longer hands over
// is kept while its sphere lies outside the camera's frustum: for 1,000 frames (rtx_options.h:677
// numFramesToExtendLightLifetime), one that stood unchanged for 50 without an end (:129).]
// [NV: that option, off by default there: Remix's default keeps by time alone, 100 frames, or for good what stood that long;
// a torch put out in full view would burn on.]
// [NV: one that is missing inside the view goes at once: Remix's rtx.suppressLightKeeping beside the anti-culling
// (rtx_light_manager.cpp:121-128), its option for a game that switches lights off (rtx_light_manager.h:168-171), off by default there.]
// [OURS: outside the view the rule without that option: what slept stays past the 1,000 frames (:129).]
// [OURS, the two rules put together: standing torches by the option, moving ones by the default (:124-128: gone at once). With
// the option a moving one stays where it was last seen: men who walk out of a still view one behind the other would leave a heap
// of torches at its edge. None was carried in the logs of 12-18 and 12-23: a few swing where they hang (3.9 cm a frame at most), and
// what travels on the campaign map leaves rows of lights that each stand, about 34 frames long.]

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
// One drawn at the same place in so many frames in a row is kept past them too, until its place is looked at
// [NV: a light that slept is never let go for its age, rtx_light_manager.cpp:129 with :692 and :602; the number:
// rtx_options.h:1530, :633]. A fire whose reach pulses where it stands sleeps too (OP-022, Update).
inline constexpr uint32_t SLEEP_FRAMES = 50;
// A torch that moved within so many of the frames it was last seen in is not kept. [OURS]
inline constexpr uint32_t MOVED_FRAMES = 10;
// How far inside the view's edge a torch still counts as outside, a share of the largest of |x|, |y| and |w| in clip space:
// the game tests its own camera, ours can be off by the frame's jitter (half a pixel of a 1,280 wide picture: 0.0008). That
// moves a side by such a share of the torch's depth and of its reach, and at the edge |x| or |w| is at least half the reach.
// [OURS; for such differences Remix has a scale on the frustum's angle, rtx_options.h:678.] Without it a torch at the very edge
// would be taken for burnt out.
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
      known_.clear();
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
    now_known_.clear();
    for (const Light& light : drawn) now_known_.push_back({.stood = light.light});
    const size_t kept_before = kept_.size();
    for (size_t before = 0; before < drawn_.size(); ++before) {
      const std::array<float, 4>& light = drawn_[before].light;
      const uint32_t now = to_now_[before];
      const Known& known = known_[before];
      const bool stands = known.steady >= MOVED_FRAMES;
      if (now != dlaa_helper::NO_MATCHING_LIGHT) {
        if (light == drawn[now].light) {
          now_known_[now] = {.stood = known.stood, .steady = std::min(known.steady + 1, MOVED_FRAMES), .unchanged = std::min(known.unchanged + 1, SLEEP_FRAMES)};
          continue;
        }
        if (Distance(light, drawn[now].light) <= dlaa_helper::SHAKEN_LIGHT_DISTANCE
            && std::abs(light[3] - drawn[now].light[3]) <= RT_LIGHT_MATCH_REACH * std::max(light[3], drawn[now].light[3])) {
          // Shaken or carried: by how far it is from where its count began. From one frame to the next a walking man's torch
          // moves less than 2 cm above 75 frames a second.
          if (Distance(known.stood, drawn[now].light) <= dlaa_helper::SHAKEN_LIGHT_DISTANCE) {
            // [OURS OP-022: Attila's flames pulse in reach where they stand; what "unchanged" means here is a place that stands]
            now_known_[now] = {.stood = known.stood, .steady = std::min(known.steady + 1, MOVED_FRAMES), .unchanged = std::min(known.unchanged + 1, SLEEP_FRAMES)};
          } else {
            now_known_[now].steady = 0;
          }
          continue;
        }
        // MatchLights took the other light of one place, or the nearest new torch within 3 m, for this one. A kept one may
        // have come back there instead (looked up below), and a standing torch outside the view did not change: the view's
        // edge took it and brought the other.
        is_new_[now] = 1;
        if (!stands || !outside(light)) {
          now_known_[now].steady = 0;
          continue;
        }
      }
      if (stands && outside(light)) kept_.push_back({.light = drawn_[before], .seen = last_frame_, .unchanged = known.unchanged});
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
        // One that comes back as it was goes on sleeping.
        now_known_[now] = {.stood = light, .unchanged = (kept_[nearest].light.light == light) ? kept_[nearest].unchanged : 0};
      }
    }
    size_t left = 0;
    for (size_t index = 0; index < kept_.size(); ++index) {
      const Kept& kept = kept_[index];
      const bool too_old = kept.unchanged < SLEEP_FRAMES && kept.seen + KEPT_FRAMES <= frame;
      if (returned_[index] != 0 || too_old || !outside(kept.light.light)) continue;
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
    std::swap(known_, now_known_);
    last_frame_ = frame;
    lights_ = drawn_;
    for (const Kept& kept : kept_) lights_.push_back(kept.light);
    return lights_;
  }

  // The last call's result.
  const std::vector<Light>& Lights() const { return lights_; }

 private:
  struct Kept {
    Light light;
    uint64_t seen;       // the last frame the game drew it in
    uint32_t unchanged;  // Known's
  };
  // What is known of a drawn torch: where its count began, the frames it was seen in since it last moved (MOVED_FRAMES at most;
  // a new one stands), those in a row in which nothing of it changed (SLEEP_FRAMES at most).
  struct Known {
    std::array<float, 4> stood = {};
    uint32_t steady = MOVED_FRAMES;
    uint32_t unchanged = 0;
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

  std::vector<Light> drawn_;  // the last readback's
  std::vector<Known> known_;  // for each of them
  uint64_t last_frame_ = 0;
  std::vector<Kept> kept_;  // by x
  std::vector<Light> lights_;
  // Kept between calls for their room.
  std::vector<Known> now_known_;
  std::vector<uint8_t> returned_;
  std::vector<uint32_t> to_now_;  // of the last readback's torches, in this one
  std::vector<uint8_t> is_new_;   // of this one's: no torch of the last readback stood there
  std::vector<uint32_t> rest_before_;
  std::vector<uint32_t> rest_now_;
  std::vector<dlaa_helper::LightPlace> rest_before_places_;
  std::vector<dlaa_helper::LightPlace> rest_now_places_;
  dlaa_helper::LightMaps maps_;
};

// What a readback buffer's lights belong to: the frame they were drawn in and its picture, another number after each cut or
// gap; 0: never filled.
struct LightsFill {
  uint64_t frame = 0;
  uint64_t picture = 0;
};

// KeptLights behind a readback that comes frames after its draws. The readback turns once in every frame that draws the
// scene, also one without a light draw (its list is then empty), or a torch put out alone in the view would burn on for good.
// A cut is a number that goes with each fill, not a mark on one: a fill that can't be read would take the mark with it.
// Not thread-safe (its caller's lock).
template <typename Light>
class LightHistory {
 public:
  // The frame's turn: what to keep beside the buffer it fills. `cut`: the picture jumped from the last frame's; a gap in the
  // frames (a loading screen, another battle) counts as one.
  LightsFill BeginFrame(uint64_t frame, bool cut) {
    if (cut || picture_ == 0 || last_frame_ + 1 != frame) ++picture_;
    last_frame_ = frame;
    return {.frame = frame, .picture = picture_};
  }

  // The main view of a frame that is traced, before or after its turn.
  void NoteView(const std::array<float, 16>& view_projection, uint64_t frame) {
    views_[frame % views_.size()] = {.view_projection = view_projection, .frame = frame};
  }

  // The main view of a frame of late; none: it was not traced.
  std::optional<std::array<float, 16>> ViewOf(uint64_t frame) const {
    const View& view = views_[frame % views_.size()];
    return (view.frame == frame) ? std::optional(view.view_projection) : std::nullopt;
  }

  // A buffer read: the torches the game drew in the main view in `fill`'s frame (each once), also when they are none. A frame
  // that was not traced has no view: the list stays, nothing is judged.
  void TakeIn(std::span<const Light> drawn, const LightsFill& fill) {
    if (!Holds(fill)) return;
    const std::optional<std::array<float, 16>> view = ViewOf(fill.frame);
    const bool cut = std::exchange(picture_taken_, fill.picture) != fill.picture;
    if (!cut && !view) return;
    // The first frame after a cut starts the list again [NV: rtx_scene_manager.cpp:2901-2905, :794-797].
    kept_.Update(drawn, cut ? std::nullopt : view, fill.frame);
  }

  // While nobody wants the list; the turns go on, so a cut in that time is seen.
  void Clear() {
    kept_ = {};
    picture_taken_ = 0;
  }

  // Another scene comes (a loading screen): the list goes at once, and what the buffers still hold is the old scene's (Holds).
  void Forget() {
    Clear();
    first_picture_ = ++picture_;
  }

  // Whether a buffer's lights are this scene's.
  bool Holds(const LightsFill& fill) const { return fill.picture >= first_picture_; }

  // The drawn torches of the last readback, then the kept ones.
  const std::vector<Light>& Lights() const { return kept_.Lights(); }

 private:
  struct View {
    std::array<float, 16> view_projection = {};
    uint64_t frame = std::numeric_limits<uint64_t>::max();
  };
  std::array<View, 8> views_;  // more than the readback is late
  uint64_t last_frame_ = 0;
  uint64_t picture_ = 0;
  uint64_t first_picture_ = 1;  // this scene's first
  uint64_t picture_taken_ = 0;
  KeptLights<Light> kept_;
};

}  // namespace twattila::kept_lights
