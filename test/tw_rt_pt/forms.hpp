/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The part `forms`: ReSTIR PT's first, temporal and spatial pass as the helper runs them, NVIDIA's ray generation shaders with
// rt_pt_group_tests.hlsl behind (rt_d3d12.hpp; spec:rtxdi@fdbd9b3 Shaders.cfg), against the same files as compute shaders, whose groups run the boiling filter
// and the firefly test in the pass itself. The water's pass has its own rows, in water.hpp (BothForms). Every other part runs the first form.
// The scene is the shine's under the sky (shine.hpp MatteKernels'), with the lamps and the sun, eight frames of every preset, in the _omm form too.
// With every sum as written (STRICT_DEFINE) and without the shine all that a frame leaves is the same bit for bit. As they ship, with the
// shine, the bar is MatteKernels': no lit pixel in a thousand by more than 0.1 %. Both sides of that bar are needed: driver 595.79 gives the shine's sums
// other last bits in the one form than in the other from the first pass on, with every sum as written too (1610 of 36864 kept paths; the
// dxc text does the same sums in the same order), while single functions and rays give the same bits in both.
// No scene of NVIDIA's (test/AGENTS.md): two forms of our own shaders are compared, no light is judged. [OURS]: no published test compares them.
// Without hit materials: the compute form of the passes that read them can lose the card on driver 595.79 (R-2386).
// Planted faults, each in the ray generation entry alone: a pass that leaves out every second column, for each of the three; and the group tests left out.

#pragma once

#include <array>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../../src/games/twattila/dlaa_helper/rt_pt_host.hpp"
#include "./check.hpp"
#include "./gpu.hpp"
#include "./picture.hpp"
#include "./shine.hpp"

namespace tw_rt_pt {

// The ray generation entry of `file` that takes the even columns alone.
inline TextChange EvenColumns(const std::string& file) {
  return {file, "void RayGen() {", "#define DispatchRaysIndex() (DispatchRaysIndex() & uint3(~1u, ~0u, ~0u))\nvoid RayGen() {"};
}

class FormsTest : private ShineTest {
 public:
  FormsTest(Gpu* gpu, const std::string& repository, const std::string& include) : ShineTest(gpu, repository, include, 0) {}

  void Run() {
    using twattila::dlaa_helper::PtQuality;
    if (!Tables()) return Check(false, "Both forms: the tables");
    for (const LeafForm form : {LeafForm::ALPHA_TESTED, LeafForm::MICROMAPS}) {
      if (form == LeafForm::MICROMAPS && !gpu_->HasMicromaps()) {
        std::printf("     Both forms: the _omm form not run, no DXR 1.2 here (D3D12\\D3D12Core.dll beside the program?)\n");
        continue;
      }
      for (const bool strict : {true, false}) {
        for (const auto& [quality, preset] : {std::pair{PtQuality::MEDIUM, "Medium"}, std::pair{PtQuality::FAST, "Fast"}, std::pair{PtQuality::ULTRA, "Ultra"}}) {
          const std::string title = std::format("Both forms of the passes, {}{}{}", preset, (form == LeafForm::MICROMAPS) ? ", _omm" : "", strict ? ", every sum as written, no shine" : "");
          const std::optional<Left> compute = LeftIn(form, strict, quality, {.compute = true});
          const std::optional<Left> rays = LeftIn(form, strict, quality, {});
          if (!compute || !rays) return Check(false, title + ": the passes");
          const Parting parting = PartingOf(*compute, *rays);
          Check(parting.lit >= 10000 && (strict ? parting.other == 0 : parting.LastBits()), std::format("{}: {} of {} pixels of the ray generation shaders differ from the compute shaders' {}", title, parting.other, size_t{PICTURE_PIXELS}, parting.Told()));
          if (form == LeafForm::MICROMAPS || quality != PtQuality::MEDIUM) continue;
          for (const char* const file : {"rt_pt_initial.hlsl", "rt_pt_temporal.hlsl", "rt_pt_spatial.hlsl", GROUP_TESTS}) {
            const bool tests = file == GROUP_TESTS;
            if (tests && !strict) continue;  // too few pixels for the bar of last bits
            const std::optional<Left> faulty = LeftIn(form, strict, quality, {.changes = tests ? std::vector<TextChange>{} : std::vector<TextChange>{EvenColumns(file)}, .group_tests = !tests});
            if (!faulty) return Check(false, title + ": the passes with a planted fault");
            const Parting shown = PartingOf(*compute, *faulty);
            Check(strict ? shown.other > 0 : !shown.LastBits(), std::format("planted fault, {}: {}: {} of {} pixels differ {}", tests ? "the group tests left out" : std::format("{} without the odd columns", file), title, shown.other, size_t{PICTURE_PIXELS}, shown.Told()));
          }
        }
      }
    }
  }

 private:
  static constexpr const char* GROUP_TESTS = "rt_pt_group_tests.hlsl";
  struct Form {
    bool compute = false;
    std::vector<TextChange> changes = {};
    bool group_tests = true;
  };
  std::optional<Left> LeftIn(LeafForm leaves, bool strict, twattila::dlaa_helper::PtQuality quality, const Form& form) const {
    Picture picture(gpu_, repository_, include_);
    const Case at = {.name = "both forms", .changes = form.changes};
    picture.compute_form = form.compute;
    picture.group_tests = form.group_tests;
    if (!Fill(&picture, at) || !picture.TakeForm(leaves)) return std::nullopt;
    picture.lamps_lit = true;
    picture.sun_up = true;
    if (strict) {
      picture.module_defines.emplace_back(STRICT_DEFINE);
    }
    return LeftBy(&picture, at, quality, !strict);
  }
};

}  // namespace tw_rt_pt
