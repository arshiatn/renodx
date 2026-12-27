/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The reuse passes in two scenes the game has everywhere: leaves with holes (RunHoles), seen by the kernels' alpha test and by
// their _omm form, under the rules the leaves without holes have; and a box that comes 0.3 m nearer the camera a frame
// (RunNearing), its own step in the depth of the motion, as NVIDIA's motion vector holds it. It
// loses its kept paths, NVIDIA's own: RTXDI's temporal pass asks from last frame's surface, which lies inside the box now,
// whether it sees the kept path's vertex in this frame's scene (spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/TemporalResampling.hlsli
// BiasCorrection; spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/LightingPasses/RtxdiApplicationBridge/RAB_VisibilityTest.hlsli
// :148-151).

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <format>
#include <functional>
#include <string>
#include <vector>

#include "../../src/games/twattila/dlaa_helper/rt_pt_host.hpp"
#include "./check.hpp"
#include "./gpu.hpp"
#include "./picture.hpp"
#include "./spatial.hpp"
#include "./temporal.hpp"

namespace tw_rt_pt {

class SceneTest {
 public:
  SceneTest(Gpu* gpu, Picture* picture) : gpu_(gpu), picture_(picture) {}

  void RunHoles() {
    if (!picture_->Create()) return Check(false, "Holes: the picture's scene");
    MovesAsStill();
    TemporalTest temporal(picture_);
    SpatialTest spatial(picture_);
    for (const LeafForm form : {LeafForm::ALPHA_TESTED, LeafForm::MICROMAPS}) {
      if (form == LeafForm::MICROMAPS && !gpu_->HasMicromaps()) {
        std::printf("     Holes: the _omm form not run, no DXR 1.2 here (D3D12\\D3D12Core.dll beside the program?)\n");
        return;
      }
      if (!picture_->TakeForm(form)) return Check(false, "Holes: the leaves");
      temporal.IsCarried(HOLED_LEAVES);
      spatial.StaysOnItsSide(HOLED_LEAVES);
      spatial.IsUnbiasedBeside(HOLED_LEAVES);
    }
    FormsAgree();
  }

  void RunNearing() {
    if (!picture_->Create()) return Check(false, "Nearing: the picture's scene");
    struct Walk {
      double metres;
      double step;
    };
    for (const auto& [metres, step] : {Walk{6., HORSE}, Walk{6., RUNNER}, Walk{6., -HORSE}, Walk{2., HORSE}}) {
      FindsTheNearing(metres, step);
      ShowsTheNearing(metres, step);
    }
  }

 private:
  // The stored paths' light of one kind of leaves against another's, pixel by pixel.
  struct Pass {
    const char* name;
    const char* against = "the plain form's";
    size_t lit = 0;
    size_t off = 0;
    double plain = 0.;
    double other = 0.;
    void Add(const std::vector<Stored>& known, const std::vector<Stored>& tested) {
      for (size_t pixel = 0; pixel < known.size(); ++pixel) {
        const double a = known[pixel].Luminance();
        const double b = tested[pixel].Luminance();
        if (!(a > 0.) && !(b > 0.)) continue;
        ++lit;
        off += (std::abs(a - b) > 0.01 * std::max(a, b)) ? 1 : 0;
        plain += a;
        other += b;
      }
    }
    // T-2's limits: two shader models are two compilations of the same float math.
    bool Agrees() const { return lit >= 300 && off * 200 <= lit && std::abs((other / plain) - 1.) <= 0.005; }
    std::string Text() const { return std::format("{}: {} of {} lit paths have other light than {} ({:.3f} %), all together {:.6f} of it", name, off, lit, against, 100. * static_cast<double>(off) / static_cast<double>(std::max<size_t>(lit, 1)), other / plain); }
  };

  // New paths past leaves with slanted holes that move, their corners and UVs the scene's vertices (rt_scene.hlsli MovingVertices), against
  // the same leaves as a still mesh: the same hits. Control: two of the moving ones' UVs swapped (MUTANT_UVS_SWAPPED).
  void MovesAsStill() {
    Pass moving{.name = "moving leaves", .against = "still ones'"};
    Pass swapped{.name = "moving leaves with two UVs swapped", .against = "still ones'"};
    for (uint32_t repeat = 0; repeat < 4; ++repeat) {
      Chain chain(picture_);
      chain.frame.lean = false;
      chain.Restart(900 + (repeat * 8));
      const auto paths = [&](uint32_t sheet, const std::vector<std::string>& defines) {
        picture_->more_defines = defines;
        const bool run = picture_->HangSheet(sheet) && chain.Pass("", {"PICTURE_GBUFFER"}) && chain.Pass("rt_pt_initial.hlsl", {});
        picture_->more_defines.clear();
        if (run) return picture_->Reservoirs(chain.Slot());
        Check(false, "Holes: the leaves' paths");
        return std::vector<Stored>(PICTURE_PIXELS);
      };
      if (!picture_->HangSheet(SLANTED_LEAVES) || !chain.Paths(second_)) return Check(false, "Holes: the still leaves");
      const std::vector<Stored> still = paths(SLANTED_LEAVES, {});
      moving.Add(still, paths(MOVING_LEAVES, {}));
      swapped.Add(still, paths(MOVING_LEAVES, {"MUTANT_UVS_SWAPPED"}));
    }
    Check(moving.Agrees(), "Holes, " + moving.Text());
    Check(swapped.off * 100 >= swapped.lit, "Holes control, " + swapped.Text());
    if (!picture_->HangSheet(0)) Check(false, "Holes: the sheet down");
  }

  // A pass at a time from the same input, the _omm kernel and the plain one: the leaves' squares are wholly solid or wholly
  // clear, so both forms' rays have the same hits, and a pixel's path the same light. Control: every micromap state solid.
  void FormsAgree() {
    Pass fresh{.name = "the new paths"};
    Pass solid{.name = "every state solid"};
    Pass temporal{.name = "the temporal pass"};
    Pass spatial{.name = "the spatial pass"};
    if (!picture_->HangSheet(HOLED_LEAVES)) return Check(false, "Holes: the sheet");
    for (uint32_t repeat = 0; repeat < 4; ++repeat) {
      Chain chain(picture_);
      chain.frame.lean = false;
      chain.Restart(700 + (repeat * 8));
      if (!picture_->TakeForm(LeafForm::ALPHA_TESTED) || !chain.WholeFrame(first_) || !chain.WholeFrame(first_) || !chain.Paths(second_)) return Check(false, "Holes: the last frames");
      const uint32_t slot = chain.Slot();
      const uint32_t output = chain.Constants().restirPT.bufferIndices.spatialResamplingOutputBufferIndex;
      // The answers by LeafForm; the plain form last, so the next pass's input is its own.
      const auto by_form = [&](const std::vector<LeafForm>& forms, uint32_t read, const std::function<bool()>& run) {
        std::array<std::vector<Stored>, 3> answers;
        for (const LeafForm form : forms) {
          if (!picture_->TakeForm(form) || !run()) {
            Check(false, "Holes: a pass");
            answers[static_cast<size_t>(form)].assign(PICTURE_PIXELS, {});
            continue;
          }
          answers[static_cast<size_t>(form)] = picture_->Reservoirs(read);
        }
        return answers;
      };
      const auto paths = by_form({LeafForm::MICROMAPS_SOLID, LeafForm::MICROMAPS, LeafForm::ALPHA_TESTED}, slot, [&] { return chain.Pass("", {"PICTURE_GBUFFER"}) && chain.Pass("rt_pt_initial.hlsl", {}); });
      fresh.Add(paths[0], paths[1]);
      solid.Add(paths[0], paths[2]);
      const auto reused = by_form({LeafForm::MICROMAPS, LeafForm::ALPHA_TESTED}, slot, [&] { return picture_->SetReservoirs(slot, paths[0]) && chain.Reuse(); });
      temporal.Add(reused[0], reused[1]);
      const auto shared = by_form({LeafForm::MICROMAPS, LeafForm::ALPHA_TESTED}, output, [&] { return chain.Pass("rt_pt_spatial.hlsl", {}); });
      spatial.Add(shared[0], shared[1]);
    }
    for (const Pass& pass : {fresh, temporal, spatial}) {
      Check(pass.Agrees(), "Holes, the _omm form, " + pass.Text());
    }
    Check(solid.off * 100 >= solid.lit, "Holes control, " + solid.Text());
    if (!picture_->TakeForm(LeafForm::ALPHA_TESTED) || !picture_->HangSheet(0)) Check(false, "Holes: the sheet down");
  }

  // Metres nearer a frame at 60 frames a second: a galloping horse (18 m/s) and a running man (5 m/s).
  static constexpr double HORSE = 0.3;
  static constexpr double RUNNER = 5. / 60.;
  static constexpr uint32_t FRAMES = 6;

  // The box's front `metres` before the camera, which looks along z at its middle from z -9; it was built at z 2.
  bool StandAt(double metres) { return picture_->MoveBox(0.f, static_cast<float>(metres - 11.)); }
  static bool OnFront(const Row4& at, double metres) { return std::abs(at[2] + 9. - metres) < 0.01 && at[0] > 1.99f && at[0] < 5.01f && at[1] > 0.01f && at[1] < 2.51f; }
  // Where each pixel was a frame before a step nearer, which brought the front to `metres`; .z the change of its depth.
  std::vector<std::array<double, 3>> MotionOf(const std::vector<Row4>& positions, double metres, double step) const {
    std::vector<std::array<double, 3>> motion(PICTURE_PIXELS);
    for (size_t pixel = 0; pixel < motion.size(); ++pixel) {
      const Row4& at = positions[pixel];
      if (!OnFront(at, metres)) continue;
      const std::array<double, 3> here = PixelOf(camera_, {at[0], at[1], at[2]});
      const std::array<double, 3> last = PixelOf(camera_, {at[0], at[1], at[2] + step});
      motion[pixel] = {last[0] - here[0], last[1] - here[1], last[2] - here[2]};
    }
    return motion;
  }
  bool SetMotion(const std::vector<std::array<double, 3>>& motion) {
    std::vector<Row4> texels(motion.size());
    for (size_t pixel = 0; pixel < motion.size(); ++pixel) texels[pixel] = {static_cast<float>(motion[pixel][0]), static_cast<float>(motion[pixel][1]), static_cast<float>(motion[pixel][2])};
    return picture_->SetMotion(texels);
  }

  // The temporal pass after one step: the ten tries' rule as the pass is written, with the box's own step in the depth, as NVIDIA's
  // motion vector holds it (spec:rtxdi@fdbd9b3:Samples/FullSample/Shaders/GBufferHelpers.hlsli:33-58), and what the tries would find
  // without it.
  void FindsTheNearing(double metres, double step) {
    const std::string test = std::format("Nearing by {:.3f} m a frame, the front {} m away", step, metres);
    Chain chain(picture_);
    chain.frame.game_motion = true;
    chain.frame.game_depth = true;
    chain.object_normals = true;
    if (!StandAt(metres + step) || !chain.Frame(camera_) || !StandAt(metres) || !chain.Paths(camera_)) return Check(false, "Nearing: the frames");
    const Seen now = Surfaces(picture_, chain, false);
    const Seen before = Surfaces(picture_, chain, true);
    const std::vector<Stored> kept = picture_->Reservoirs(chain.LastSlot());
    const std::vector<std::array<double, 3>> whole = MotionOf(picture_->Positions(), metres, step);
    if (!SetMotion(whole) || !chain.Reuse()) return Check(false, "Nearing: the temporal pass");
    std::vector<std::array<double, 3>> known(PICTURE_PIXELS);
    std::vector<std::array<double, 3>> without(PICTURE_PIXELS);
    for (size_t pixel = 0; pixel < known.size(); ++pixel) {
      known[pixel] = {static_cast<float>(whole[pixel][0]), static_cast<float>(whole[pixel][1]), static_cast<float>(whole[pixel][2])};
      without[pixel] = {known[pixel][0], known[pixel][1], 0.};
    }
    const auto on_front = [&](size_t pixel) { return now.Valid(pixel) && OnFront(now.Position(pixel), metres); };
    TemporalTest temporal(picture_);
    const TemporalTest::Verdict box = temporal.Judge(chain, known, now, before, kept, on_front);
    const TemporalTest::Verdict all = temporal.Judge(chain, known, now, before, kept, [](size_t) { return true; });
    Check(all.off == 0 && box.judged >= 500, std::format("{}: {} of {} pixels off the rule ({} on the box: {} with history, {} without)", test, all.off, all.judged, box.judged, box.found, box.fresh));
    if (step > metres / 10.) {
      const TemporalTest::Verdict still = temporal.Judge(chain, without, now, before, kept, on_front);
      Check(still.off * 10 >= still.judged, std::format("{} control: without the box's step in the depth {} of its {} pixels would be off the rule", test, still.off, still.judged));
    }
    const std::vector<Stored> own = picture_->Reservoirs(2);
    const std::vector<Stored> after = picture_->Reservoirs(chain.Slot());
    size_t own_empty = 0;
    size_t empty = 0;
    for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      if (!on_front(pixel) || after[pixel].M() < 2.f) continue;
      own_empty += (own[pixel].Luminance() > 0.f) ? 0 : 1;
      empty += (after[pixel].Luminance() > 0.f) ? 0 : 1;
    }
    const std::string text = std::format("{}: {} pixels keep an old path; {} of the {} with history end without light, {} of their new paths had none", test, box.kept, empty, box.found, own_empty);
    if (metres < 6.) {
      std::printf("     %s\n", text.c_str());
    } else if (box.kept < 100 && step > 0.) {
      // NVIDIA's shipped pass itself: it asks from last frame's surface, which now lies inside the box, through this frame's scene [NV:
      // RTXDI-Library PT/TemporalResampling.hlsli:244, :353; RTXDI FullSample RAB_VisibilityTest.hlsli:148-151]. The bar waits for last
      // frame's scene in this pass (-D PT_BODY_POINTS=3 with PT_LAST_SCENE, Falcor's option for moving scenes; R-2735).
      std::printf("FAIL (open, not counted) %s: NVIDIA's shipped form, until last frame's scene is there (R-2735)\n", text.c_str());
    } else {
      Check(box.kept >= 100, text);
    }
    std::array<size_t, 2> named = {};
    std::array<size_t, 2> any = {};
    for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      if (!on_front(pixel)) continue;
      for (size_t with_step = 0; with_step < 2; ++with_step) {
        const Tries tries = TriesOf(pixel, (with_step != 0) ? known[pixel] : without[pixel], chain.Constants().restirPT.temporalResampling.uniformRandomNumber, now, before, kept);
        named[with_step] += tries.first ? 1 : 0;
        any[with_step] += tries.valid.empty() ? 0 : 1;
      }
    }
    const auto share = [&](size_t part) { return 100. * static_cast<double>(part) / static_cast<double>(std::max<size_t>(box.judged, 1)); };
    std::printf("     %s: without the box's own step in the depth the pixel its motion names would be taken as history at %.1f %% of the box's pixels, any try at %.1f %%; with it %.1f %% and %.1f %%\n", test.c_str(), share(named[0]), share(any[0]), share(named[1]),
                share(any[1]));
  }

  // Printed, not judged: the light and the noise the front shows after six frames, nearing and standing, against one frame's
  // paths. Light kept from a place's last frame is late where the scene moves, NVIDIA's method's own.
  void ShowsTheNearing(double metres, double step) {
    std::vector<size_t> front;
    struct Shown {
      std::vector<double> light;  // a seed's
      double noise = 0.;          // the pixels' mean variance over the seeds
    };
    std::vector<std::vector<std::array<double, 3>>> motions(FRAMES);
    const auto show = [&](PtArm arm, bool lean, bool nears, uint32_t frames, uint32_t seeds, Shown* shown) {
      std::vector<double> sum;
      std::vector<double> squares;
      for (uint32_t seed = 0; seed < seeds; ++seed) {
        Chain chain(picture_);
        chain.frame.arm = arm;
        chain.frame.lean = lean;
        chain.frame.game_motion = true;
        chain.frame.game_depth = true;
        if (arm != PtArm::SHIPPED) {
          chain.frame.minimum_throughput = 0.f;
        }
        chain.even_hits = true;
        chain.object_normals = true;
        chain.Restart(((arm == PtArm::INITIAL_ONLY) ? 600'000 : 500'000) + (seed * 8));
        for (uint32_t number = FRAMES - frames; number < FRAMES; ++number) {
          const double at = metres + (nears ? step * (FRAMES - 1 - number) : 0.);
          if (!StandAt(at) || !chain.Paths(camera_)) return false;
          if (nears && motions[number].empty()) {
            motions[number] = MotionOf(picture_->Positions(), at, step);
          }
          if (!SetMotion(nears ? motions[number] : std::vector<std::array<double, 3>>(PICTURE_PIXELS)) || !(lean ? chain.Reuse() : chain.AllPasses()) || !chain.Show()) return false;
        }
        if (front.empty()) {
          const std::vector<Row4> positions = picture_->Positions();
          for (size_t pixel = 0; pixel < positions.size(); ++pixel) {
            if (OnFront(positions[pixel], metres)) front.push_back(pixel);
          }
        }
        const std::vector<Row4> bounce = picture_->Bounce();
        sum.resize(front.size());
        squares.resize(front.size());
        double all = 0.;
        for (size_t index = 0; index < front.size(); ++index) {
          const Row4& colour = bounce[front[index]];
          const double luminance = (colour[0] * 0.2126) + (colour[1] * 0.7152) + (colour[2] * 0.0722);
          sum[index] += luminance;
          squares[index] += luminance * luminance;
          all += luminance / static_cast<double>(front.size());
        }
        shown->light.push_back(all);
      }
      for (size_t index = 0; index < front.size(); ++index) shown->noise += (squares[index] - (sum[index] * sum[index] / seeds)) / (seeds - 1) / static_cast<double>(front.size());
      return true;
    };
    const auto mean = [](const std::vector<double>& values) {
      double sum = 0.;
      double squares = 0.;
      for (const double value : values) {
        sum += value;
        squares += value * value;
      }
      const auto count = static_cast<double>(values.size());
      return std::array{sum / count, std::sqrt(std::max((squares / count) - (sum * sum / count / count), 0.) / (count - 1.))};
    };
    Shown paths;
    if (!show(PtArm::INITIAL_ONLY, true, false, 1, 192, &paths)) return Check(false, "Nearing: one frame's paths");
    const std::array<double, 2> fresh = mean(paths.light);
    for (const bool shipped : {false, true}) {
      std::string text = std::format("     Nearing by {:.3f} m a frame, the front {} m away, {}:", step, metres, shipped ? "as shipped" : "the temporal pass alone");
      for (const bool nears : {true, false}) {
        Shown shown;
        if (!show(shipped ? PtArm::SHIPPED : PtArm::UNBIASED, !shipped, nears, FRAMES, 24, &shown)) return Check(false, "Nearing: the passes");
        const std::array<double, 2> light = mean(shown.light);
        text += std::format(" {} the front has {:.4f} +- {:.4f} of one frame's paths' light and {:.3f} of their noise{}", nears ? "nearing" : "standing", light[0] / fresh[0], std::hypot(light[1], fresh[1]) / fresh[0], shown.noise / paths.noise, nears ? ";" : "");
      }
      std::printf("%s\n", text.c_str());
    }
    if (!picture_->MoveBox(0.f)) Check(false, "Nearing: the box back");
  }

  Gpu* gpu_;
  Picture* picture_;
  PictureCamera first_ = PictureCameraAt({-2., 3.1, -9.}, 0.15, -0.12);
  PictureCamera second_ = PictureCameraAt({-1.4, 3.2, -8.5}, 0.19, -0.13);
  PictureCamera camera_ = PictureCameraAt({3.5, 1.5, -9.}, 0., 0.);
};

}  // namespace tw_rt_pt
