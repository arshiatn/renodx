/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <span>
#include <string>
#include <vector>

#include "./camera_rows.hpp"
#include "./nrd_d3d12.hpp"  // RigidView
#include "./rt_rrg_constants.h"

// AMD's Ray Regeneration without D3D or AMD's code (R-2413): who draws a place this frame, whether AMD's picture may be
// shown, and the camera and jitter it takes. rrg_d3d12.hpp does the rest.
namespace twattila::dlaa_helper {

enum class RrgPlaceKind : uint8_t { TRACE, BOUNCE, REFLECT, TORCHES };
inline constexpr size_t RRG_PLACES = 4;
inline constexpr std::array<const char*, RRG_PLACES> RRG_PLACE_NAMES = {"sun shadows and ambient occlusion", "Light Bounce", "reflections", "torch light"};

// The two signals a place can hold (rt_rrg_constants.h: u5 / u6), as AMD's bits; 0: none.
inline constexpr uint32_t RRG_SECOND_SIGNALS = RRG_SIGNAL_AMBIENT_OCCLUSION | RRG_SIGNAL_SPECULAR_OCCLUSION | RRG_SIGNAL_DIRECT_SPECULAR;
inline std::array<uint32_t, 2> RrgSignals(uint32_t signals) { return {signals & ~RRG_SECOND_SIGNALS, signals & RRG_SECOND_SIGNALS}; }
// A share of 0 to 1 (else a light).
inline bool RrgIsShare(uint32_t signal) {
  return (signal & (RRG_SIGNAL_DOMINANT_LIGHT | RRG_SIGNAL_AMBIENT_OCCLUSION | RRG_SIGNAL_SPECULAR_OCCLUSION)) != 0;
}

// The self-check [OURS OP-085, all of it: nobody can look at AMD's picture before a release, so what is plainly broken must not be
// shown]. Broken is only what no denoiser may do: not finite, black where light came in, lit everywhere, or its rays bit for bit.
struct RrgCheck {
  bool broken = false;
  bool enough = false;    // enough lit tiles of every signal to say so
  std::string why;        // broken: what
  std::string looks_off;  // for the report alone: far brighter or darker than what came in, or not where it came in
};

// [OURS, both numbers from recorded battles: with the game's environment in the rays' light only pixels of roughness 0.75 and
// less hold a reflection's light, 5 to 10 % of a picture on land: 99 to 231 tiles are half full of them, 195 to 298 to an
// eighth. The first form (256 half full tiles) never saw black reflections there.]
inline constexpr uint32_t RRG_ENOUGH_TILES = 16;
inline constexpr uint32_t RRG_TILE_SHARE = 8;  // a tile counts from one pixel in so many that hold the signal

// `tiles`: rt_rrg_check.hlsl's buffer (both signals) summed over `frames` of `size`.
inline RrgCheck RrgJudge(const RrgTile* tiles, uint32_t signals, const std::array<uint32_t, 2>& size, uint32_t frames) {
  RrgCheck check = {.enough = true};
  const uint32_t tile_pixels = ((size[0] + RRG_TILES_X - 1) / RRG_TILES_X) * ((size[1] + RRG_TILES_Y - 1) / RRG_TILES_Y) * frames;
  const std::array<uint32_t, 2> parts = RrgSignals(signals);
  const auto broken = [&](const std::string& why) {
    check.broken = true;
    check.why += (check.why.empty() ? "" : ", ") + why;
  };
  for (size_t part = 0; part < parts.size(); ++part) {
    if (parts[part] == 0) continue;
    const RrgTile* first = tiles + (part * RRG_TILES);
    const bool share = RrgIsShare(parts[part]);
    uint64_t all_pixels = 0;
    uint64_t not_finite = 0;
    for (const RrgTile* tile = first; tile != first + RRG_TILES; ++tile) {
      all_pixels += tile->pixels;
      not_finite += tile->not_finite;
    }
    const auto counts = [&](const RrgTile& tile) { return tile.pixels != 0 && tile.pixels * RRG_TILE_SHARE >= tile_pixels; };
    // A light: from 1/100 of the median tile's. A mean follows single very bright rays, which a denoiser may drop: by night
    // only their tiles were lit then, and black.
    double lit_from = 0.2;
    if (!share) {
      std::vector<double> means;
      for (const RrgTile* tile = first; tile != first + RRG_TILES; ++tile) {
        if (counts(*tile)) means.push_back(tile->input_sum / static_cast<double>(tile->pixels));
      }
      const auto middle = means.begin() + static_cast<std::ptrdiff_t>(means.size() / 2);
      std::nth_element(means.begin(), middle, means.end());
      lit_from = (means.empty() ? 0. : 0.01 * *middle);
    }
    uint32_t lit = 0;
    uint32_t black = 0;
    uint32_t shaded = 0;
    uint32_t open = 0;
    uint32_t noisy = 0;  // lit and not all open: its rays are no picture yet
    uint32_t raw = 0;
    double lit_input = 0.;
    double lit_output = 0.;
    double apart = 0.;  // tile by tile: a picture in the wrong place keeps its sum
    for (const RrgTile* tile = first; tile != first + RRG_TILES; ++tile) {
      if (!counts(*tile) || tile->not_finite == tile->pixels) continue;
      const double input = tile->input_sum / static_cast<double>(tile->pixels);
      const double output = tile->output_sum / static_cast<double>(tile->pixels - tile->not_finite);
      if (input > 0. && input >= lit_from) {
        ++lit;
        lit_input += input;
        lit_output += output;
        apart += std::abs(output - input);
        if (output < 0.01 * input) ++black;
        if (!share || tile->input_sum < static_cast<float>(tile->pixels)) {
          ++noisy;
          if (tile->output_sum == tile->input_sum) ++raw;
        }
      }
      if (share && input < 0.8) {
        ++shaded;
        if (output >= 0.99) ++open;
      }
    }
    const std::string name = (parts[part] == RRG_SIGNAL_DOMINANT_LIGHT) ? "the sun" : share ? "the occlusion" : "the light";
    if (not_finite * 1000 > all_pixels) broken(std::format("{} has {} broken pixels of {}", name, not_finite, all_pixels));
    if (lit >= RRG_ENOUGH_TILES && black * 10 >= lit * 9) broken(name + " is black");
    if (shaded >= RRG_ENOUGH_TILES && open * 10 >= shaded * 9) broken(name + " is open everywhere");
    // Every pixel taken for one outside the depth bounds comes back as it went in. Not the sun's: without half shadows its
    // denoised picture is its rays'.
    if (parts[part] != RRG_SIGNAL_DOMINANT_LIGHT && noisy >= RRG_ENOUGH_TILES && raw * 10 >= noisy * 9) {
      broken(name + " is its rays, not denoised");
    }
    check.enough = check.enough && lit >= RRG_ENOUGH_TILES;
    if (lit != 0) {
      const double ratio = lit_output / std::max(lit_input, 1e-12);
      const bool off = (share ? apart > 0.2 * lit : (ratio < 0.5 || ratio > 2. || apart > 0.5 * lit_input));
      if (off) check.looks_off += std::format("{}{} is {:.2f} x its rays', tile by tile {:.2f} apart", (check.looks_off.empty() ? "" : ", "), name, ratio, apart / std::max(lit_input, 1e-12));
    }
  }
  return check;
}

// Who draws one place. OFF, MAKING, REFUSED: NRD. WARM [OURS]: NRD, while AMD gets the same frames unseen until its first
// check has passed. SHOWN: AMD.
enum class RrgState : uint8_t { OFF, MAKING, WARM, SHOWN, REFUSED };

struct RrgFrame {
  uint32_t frame = 0;
  bool asked = false;    // the player's row, and AMD can run
  bool refused = false;  // this place, or its size and signals
  bool ready = false;    // its context and textures are there
  bool on_nrd = false;   // this frame lacks what AMD needs: NRD draws it, the next one goes on
  bool cut = false;      // its history is worth nothing
};

struct RrgDecision {
  bool dispatch = false;     // AMD runs
  bool reset = false;        // with RESET
  bool show = false;         // its picture is what the game gets (else NRD draws)
  bool changed = false;      // another denoiser than the last request's: the histories after it start again
  bool check = false;        // the check's pass runs
  bool check_first = false;  // it starts new sums
  bool check_last = false;   // its sums are done with this frame
};

class RrgPlace {
 public:
  static constexpr uint32_t CHECK_FRAMES = 8;    // a whole check's
  static constexpr uint32_t PROBE_EVERY = 8;     // SHOWN: a check of one frame so often; a failed one is asked again whole
  static constexpr uint32_t DARK_FRAMES = 60;    // WARM with too little light to judge (night, a menu): shown then
  static constexpr std::array<uint32_t, 3> WHOLE_CHECKS = {1, 60 - CHECK_FRAMES + 1, 600 - CHECK_FRAMES + 1};  // frames after a reset

  // Once a request, before anything of it is traced.
  RrgDecision Begin(const RrgFrame& frame) {
    if (!frame.asked) {
      state_ = RrgState::OFF;
    } else if (frame.refused) {
      state_ = RrgState::REFUSED;
    } else if (!frame.ready) {
      state_ = RrgState::MAKING;
    } else if (state_ != RrgState::WARM && state_ != RrgState::SHOWN) {
      state_ = RrgState::WARM;
      since_reset_ = 0;
      warm_frames_ = 0;
      broken_in_row_ = 0;
      again_ = false;
    }
    RrgDecision decision = {};
    if ((state_ == RrgState::WARM || state_ == RrgState::SHOWN) && !frame.on_nrd) {
      decision.dispatch = true;
      decision.reset = since_reset_ == 0 || frame.cut || frame.frame != last_frame_ + 1;
      if (decision.reset) {
        since_reset_ = 0;
        next_whole_check_ = 0;
        window_left_ = 0;
      }
      ++since_reset_;
      ++warm_frames_;
      last_frame_ = frame.frame;
      if (window_left_ == 0) {
        const bool planned = next_whole_check_ < WHOLE_CHECKS.size() && since_reset_ >= WHOLE_CHECKS[next_whole_check_];
        if (planned || again_) {
          if (planned) ++next_whole_check_;
          again_ = false;
          window_left_ = CHECK_FRAMES;
        } else if (state_ == RrgState::SHOWN && since_reset_ % PROBE_EVERY == 0) {
          window_left_ = 1;
        }
        decision.check_first = window_left_ != 0;
      }
      if (window_left_ != 0) {
        decision.check = true;
        decision.check_last = --window_left_ == 0;
      }
      decision.show = state_ == RrgState::SHOWN;
    } else {
      since_reset_ = 0;
    }
    decision.changed = decision.show != shown_;
    shown_ = decision.show;
    return decision;
  }

  // A check's answer, at the end of a request: what follows from it starts with the next one. True: twice broken in a row,
  // the place is to be refused.
  bool Checked(const RrgCheck& check, bool whole) {
    if (state_ != RrgState::WARM && state_ != RrgState::SHOWN) return false;
    if (check.broken) {
      if (whole && ++broken_in_row_ >= 2) return true;
      if (broken_in_row_ == 0) broken_in_row_ = 1;
      again_ = true;
      return false;
    }
    if (!whole && broken_in_row_ != 0) return false;  // one frame does not clear what a whole check is about to say
    broken_in_row_ = 0;
    if (state_ == RrgState::WARM) {
      if (check.enough || warm_frames_ >= DARK_FRAMES) {
        state_ = RrgState::SHOWN;
      } else {
        again_ = true;
      }
    }
    return false;
  }

  // AMD's dispatch failed in this request: its picture is not there after all.
  void Failed() {
    state_ = RrgState::REFUSED;
    since_reset_ = 0;
    shown_ = false;
  }

  // Begin said AMD runs and it did not: its history starts again with the next frame.
  void Skipped() {
    since_reset_ = 0;
    window_left_ = 0;
    shown_ = false;
  }

  [[nodiscard]] RrgState State() const { return state_; }
  [[nodiscard]] uint32_t WarmFrames() const { return warm_frames_; }

 private:
  RrgState state_ = RrgState::OFF;
  uint32_t last_frame_ = 0;
  uint32_t since_reset_ = 0;  // AMD's frames since its history began (0: none)
  uint32_t warm_frames_ = 0;
  uint32_t window_left_ = 0;  // the running check's frames
  size_t next_whole_check_ = 0;
  uint32_t broken_in_row_ = 0;
  bool again_ = false;
  bool shown_ = false;
};

// AMD's view and projection from the camera registers (clip = dot(position, row), world units), in metres: row
// vectors, rows stored one after the other (ffx_denoiser.h `view`). nrd_d3d12.hpp Nrd12::Run takes NRD's apart the same way
// (block B0 makes it one).
struct RrgCamera {
  std::array<float, 16> view = {};
  std::array<float, 16> projection = {};
  std::array<float, 3> position = {};  // metres
  // The jitter the registers hold themselves, as a shear: clip units, two across the picture, y up. Nine games' do, the
  // others name it in the request's words (nrd_d3d12.hpp Run's cameraJitter): both add up.
  std::array<float, 2> shift = {};
};

// The camera registers without that shear: what the pack takes the depth and the motion from ("PreviousUV - CurrentUV" of the
// unjittered picture). `eye`: this frame's, which the positions are from (w 0: from the map's origin); last frame's registers
// take this frame's too, for a place is moved by nothing but the camera [NV: NRDSample.cpp:3925-3926]. What AMD is told of the
// camera stays in the world: its two frames would not have one origin else.
inline std::array<float, 16> RrgWithoutShift(const float* view_projection, const std::array<float, 4>& eye) {
  std::array<float, 16> rows = {};
  std::copy_n(view_projection, rows.size(), rows.begin());
  if (eye[3] != 0.f) {
    std::ranges::transform(frame_history::RowsFromEye(rows, std::span(eye).first<3>()), rows.begin(), [](double element) { return static_cast<float>(element); });
  }
  for (size_t line = 0; line < 8; line += 4) {
    const float shear = (rows[line] * rows[12]) + (rows[line + 1] * rows[13]) + (rows[line + 2] * rows[14]);
    for (size_t column = 0; column < 4; ++column) rows[line + column] -= shear * rows[12 + column];
  }
  return rows;
}

// False: no rigid view, no camera of it.
inline bool RrgCameraOf(const float* view_projection, float metres_per_unit, RrgCamera* camera) {
  if (!RigidView(view_projection)) return false;
  using Row = std::array<float, 4>;
  const auto row = [&](size_t index) { return Row{view_projection[index * 4], view_projection[(index * 4) + 1], view_projection[(index * 4) + 2], view_projection[(index * 4) + 3]}; };
  const auto dot3 = [](const Row& a, const Row& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); };
  const Row forward = row(3);
  // A row's xyz are a view axis times the projection's scale; the fourth here: the view's translation along it.
  const auto axis = [&](const Row& line, float* scale, float* shear_out) {
    const float shear = dot3(line, forward);
    *shear_out = shear;
    const Row along = {line[0] - (shear * forward[0]), line[1] - (shear * forward[1]), line[2] - (shear * forward[2]), line[3] - (shear * forward[3])};
    *scale = std::sqrt(dot3(along, along));
    return Row{along[0] / *scale, along[1] / *scale, along[2] / *scale, along[3] / *scale};
  };
  float x_scale = 0.f;
  float y_scale = 0.f;
  const Row right = axis(row(0), &x_scale, &camera->shift[0]);
  const Row up = axis(row(1), &y_scale, &camera->shift[1]);
  const Row depth = row(2);
  const float depth_scale = dot3(depth, forward);
  camera->view = {right[0], up[0], forward[0], 0.f,  //
                  right[1], up[1], forward[1], 0.f,  //
                  right[2], up[2], forward[2], 0.f,  //
                  right[3] * metres_per_unit, up[3] * metres_per_unit, forward[3] * metres_per_unit, 1.f};
  camera->projection = {x_scale, 0.f, 0.f, 0.f,  //
                        0.f, y_scale, 0.f, 0.f,  //
                        0.f, 0.f, depth_scale, 1.f,  //
                        0.f, 0.f, (depth[3] - (depth_scale * forward[3])) * metres_per_unit, 0.f};
  for (size_t index = 0; index < camera->position.size(); ++index) {
    camera->position[index] = -((right[index] * right[3]) + (up[index] * up[3]) + (forward[index] * forward[3])) * metres_per_unit;
  }
  const auto finite = [](const auto& values) { return std::ranges::all_of(values, [](float value) { return std::isfinite(value); }); };
  return x_scale > 0.f && y_scale > 0.f && finite(camera->view) && finite(camera->projection) && finite(camera->position);
}

// ReShade.ini RayRegenerationJitter: screen pixels, as AMD's header and guide say (ffx_denoiser.h jitterOffsets, denoising.md
// 2.5.2) and as every public program that calls it sends them. 1: what AMD's sample sends, the shift it adds to the projection,
// in clip units (denoiserrendermodule.cpp:1428; FidelityFX-SDK issue 224 asks which).
enum class RrgJitter : uint32_t { NONE = 0, SAMPLE = 1, PIXELS = 2 };

// `jitter`: the picture's whole move in render pixels, x right, y down. On a grid of `scale` render pixels a texel the traced
// pixel's middle is half a render pixel right of and below the texel's [OURS, worked out: AMD's sample has no smaller grid].
// `grid`: rounded up, so it can cover more than the picture (rrg_d3d12.hpp widens the projection by as much), its middle half the
// rest right of and below the picture's; AMD's texel middle is (texel + 0.5) / grid (its sample's DenoisingPrepare.cs.hlsl:106).
inline std::array<float, 2> RrgJitterOffsets(RrgJitter mode, const std::array<float, 2>& jitter, const std::array<uint32_t, 2>& render_size, const std::array<uint32_t, 2>& grid,
                                             uint32_t scale) {
  const float beside = (scale > 1) ? 0.5f : 0.f;
  const std::array<float, 2> covered = {static_cast<float>(grid[0] * scale), static_cast<float>(grid[1] * scale)};
  const std::array<float, 2> moved = {jitter[0] - beside - ((covered[0] - static_cast<float>(render_size[0])) * 0.5f),
                                      jitter[1] - beside - ((covered[1] - static_cast<float>(render_size[1])) * 0.5f)};
  switch (mode) {
    case RrgJitter::SAMPLE:
      return {2.f * moved[0] / covered[0], -2.f * moved[1] / covered[1]};
    case RrgJitter::PIXELS:
      return {moved[0] / static_cast<float>(scale), moved[1] / static_cast<float>(scale)};
    case RrgJitter::NONE:
      break;
  }
  return {};
}

}  // namespace twattila::dlaa_helper
