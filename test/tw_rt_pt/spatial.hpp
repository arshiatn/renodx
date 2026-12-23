/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The ReSTIR PT module's spatial pass (rt_pt_spatial.hlsl), its neighbour choice (rt_pt_select.hlsl), the two passes over the
// duplication map (rt_pt_dupmap.hlsl, rt_pt_dupmap_smooth.hlsl) and what the final pass makes of them, over the test's
// picture: S-1 to S-10, each against its rule worked out here from what the pass read, with a wrong build, a wrong setting or
// a wrong rule that must miss it; the light they carry (S-2) and what a still view keeps of it (S-11).

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <format>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "../../src/games/twattila/dlaa_helper/rt_pt_host.hpp"
#include "./check.hpp"
#include "./picture.hpp"
#include "./temporal.hpp"

namespace tw_rt_pt {

class SpatialTest {
 public:
  explicit SpatialTest(Picture* picture)
      : picture_(picture), first_(PictureCameraAt({-2., 3.1, -9.}, 0.15, -0.12)), second_(PictureCameraAt({-1.4, 3.2, -8.5}, 0.19, -0.13)) {}

  void Run() {
    if (!picture_->Create()) return Check(false, "S: the picture's scene");
    for (const bool reconstructed : {true, false}) {
      for (const bool by_history : {false, true}) FindsNeighbours(reconstructed, by_history);
    }
    for (const uint32_t sheet : {CLOTH, LEAVES}) StaysOnItsSide(sheet);
    AgesAndNumbers();
    CountsDuplicates();
    SmoothsAges();
    FlagsFireflies();
    TakesNewPaths();
    ChoosesNeighbours();
  }
  void RunLight() {
    if (!picture_->Create()) return Check(false, "S: the picture's scene");
    IsUnbiased();
  }
  // S-2d: the lamps as real torches of 1.5 m, each path's light from its own point of the sphere: reuse keeps the paths' light
  // only where the shift lands on that very point (the reservoir's uv).
  void RunReal() {
    if (!picture_->Create()) return Check(false, "S: the picture's scene");
    picture_->lamp_kind = twattila::dlaa_bridge::RT_LIGHT_REAL;
    picture_->lamp_radius = 1.5f;
    CompareLight(picture_, {{.name = "S-2d real torches: both reuse passes, one neighbour", .lean = false, .change = OneWithin(32.f), .good = true},
                            {.name = "S-2d control: the shift takes another point of the torch", .arm = PtArm::SPATIAL_ONLY, .lean = false, .defines = {"MUTANT_POINT_LOST"}, .change = OneWithin(60.f)}});
  }
  void RunUncovered() {
    if (!picture_->Create()) return Check(false, "S: the picture's scene");
    AfterACut();
  }
  void RunStill() {
    if (!picture_->Create()) return Check(false, "S: the picture's scene");
    StaysRight();
  }

  // S-2c: a path whose first vertex lies on the sheet left it on the side its pixel stands on: a neighbour on the other side,
  // which sees the vertex from behind, never takes it (NVIDIA's Jacobian, 0 there: Utils/Math.hlsli:144-168).
  void StaysOnItsSide(uint32_t sheet) {
    if (!picture_->HangSheet(sheet)) return Check(false, "S-2c: the sheet");
    const std::string name = picture_->SheetName();
    size_t across = 0;
    size_t across_taken = 0;
    size_t beside = 0;
    size_t beside_taken = 0;
    for (uint32_t seed = 0; seed < 16; ++seed) {
      Chain chain(picture_);
      chain.frame.arm = PtArm::SPATIAL_ONLY;
      chain.frame.lean = false;
      chain.Restart(500 + (seed * 8));
      if (!chain.Paths(second_)) return Check(false, "S-2c: the paths");
      const PtConstants constants = chain.Constants();
      const Seen now = Surfaces(picture_, chain, false);
      const std::vector<Row4> random = RandomNumbers(&chain);
      const std::vector<Stored> before = picture_->Reservoirs(InputSlot(chain));
      if (!chain.Pass("rt_pt_spatial.hlsl", {BY_HISTORY})) return Check(false, "S-2c: the spatial pass");
      const std::vector<Stored> after = picture_->Reservoirs(OutputSlot(chain));
      for (uint32_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        if (!now.Valid(pixel) || std::abs(now.Position(pixel)[0]) < 0.01f) continue;
        for (uint32_t number = 0; number < NeighboursAsked(constants.restirPT.spatialResampling, before[pixel], true); ++number) {
          const uint32_t other = OnRing(constants, pixel, FirstOffset(constants, random[pixel]) + number);
          bool edge = false;
          const Stored& path = before[other];
          if (other == pixel || !now.Valid(other) || !(path.Weight() > 0.f) || path.ReconnectionLength() != 2
              || !AlikePlaces(now.Normal(pixel), now.Position(pixel)[3], now.Normal(other), now.Position(other)[3], &edge) || !AlikeMaterials(now, pixel, now, other, &edge) || edge) {
            continue;
          }
          // On the sheet: words 0 to 2 are the first vertex's place, word 4's low half its normal's x (EncodeSnorm3x16). A vertex of the
          // ground or of a wall in the sheet's plane is seen from both sides.
          const float height = std::bit_cast<float>(path.words[1]);
          if (std::abs(std::bit_cast<float>(path.words[0])) > 1e-3f || height < 0.f || height > Picture::SHEET_HEIGHT) continue;
          if (std::abs(static_cast<int>(path.words[4] & 0xFFFFu) - 32767) < 32000) continue;
          const bool taken = after[pixel].Weight() > 0.f && after[pixel].Seed() == path.Seed();
          if ((now.Position(pixel)[0] > 0.f) == (now.Position(other)[0] > 0.f)) {
            ++beside;
            beside_taken += taken ? 1 : 0;
          } else {
            ++across;
            across_taken += taken ? 1 : 0;
          }
        }
      }
    }
    const double due = static_cast<double>(across) * static_cast<double>(beside_taken) / static_cast<double>(std::max<size_t>(beside, 1));
    Check(across_taken == 0 && due >= 20., std::format("S-2c {}: {} of {} paths on the sheet taken across it ({} of {} on their own side, so {:.0f} without the rule)", name, across_taken, across, beside_taken, beside, due));
    if (!picture_->HangSheet(0)) Check(false, "S-2c: the sheet down");
  }

  // S-2b beside a sheet a share of the paths passes.
  void IsUnbiasedBeside(uint32_t sheet) {
    if (!picture_->HangSheet(sheet)) return Check(false, "S-2b: the sheet");
    const std::string name = "S-2b " + picture_->SheetName();
    CompareLight(picture_, {{.name = name + ": both reuse passes, one neighbour", .lean = false, .change = OneWithin(32.f), .good = true},
                            {.name = name + ": the spatial pass alone, one 60 pixels beside", .arm = PtArm::SPATIAL_ONLY, .lean = false, .beside = true, .change = OneWithin(60.f), .good = true, .seeds = 96},
                            {.name = name + " control: weighed on a white surface", .arm = PtArm::SPATIAL_ONLY, .lean = false, .defines = {"MUTANT_TARGET_WHITE"}, .change = OneWithin(60.f), .seeds = 24}},
                 {.sheet = sheet});
  }

 private:
  // rt_pt_spatial.hlsl's two rules for a pixel without history: the shipped one, and NVIDIA's, its test arm.
  inline static const std::string BY_HISTORY = "PT_NEIGHBOURS_BY_HISTORY=1";
  inline static const std::string NVIDIA_RULE = "PT_NEIGHBOURS_BY_HISTORY=0";
  // One neighbour for every pixel, within `radius` pixels.
  static std::function<void(PtConstants*)> OneWithin(float radius) {
    return [radius](PtConstants* constants) {
      constants->restirPT.spatialResampling.numSpatialSamples = 1;
      constants->restirPT.spatialResampling.numDisocclusionBoostSamples = 1;
      constants->restirPT.spatialResampling.samplingRadius = radius;
    };
  }
  static double Share(size_t part, size_t whole) { return 100. * static_cast<double>(part) / static_cast<double>(std::max<size_t>(whole, 1)); }
  static uint32_t InputSlot(const Chain& chain) { return chain.Constants().restirPT.bufferIndices.spatialResamplingInputBufferIndex; }
  static uint32_t OutputSlot(const Chain& chain) { return chain.Constants().restirPT.bufferIndices.spatialResamplingOutputBufferIndex; }

  // The passes' own random numbers of this frame (picture.hlsl PICTURE_RANDOM).
  std::vector<Row4> RandomNumbers(Chain* chain) {
    if (!chain->Pass("", {"PICTURE_RANDOM"})) return std::vector<Row4>(PICTURE_PIXELS);
    return picture_->Rows(PICTURE_PIXELS);
  }

  // How many neighbours a pixel takes: more where the history was lost and its own path joins at the first hit, or, by the
  // shipped rule (`by_history`), wherever it was lost.
  static uint32_t NeighboursAsked(const RTXDI_PTSpatialResamplingParameters& spatial, const Stored& own, bool by_history = true) {
    const bool lost = (spatial.duplicationBasedHistoryReduction != 0 ? own.Flag() : static_cast<float>(spatial.maxTemporalHistory) > own.M());
    const bool more = (by_history || (own.Luminance() > 0.f && own.ReconnectionLength() == 2)) && lost;
    return more ? std::max(spatial.numSpatialSamples, spatial.numDisocclusionBoostSamples) : spatial.numSpatialSamples;
  }
  // Where on NVIDIA's ring of offsets a pixel's neighbours start, and the pixel at a place on it, mirrored at the picture's edge.
  static uint32_t FirstOffset(const PtConstants& constants, const Row4& random) { return static_cast<uint32_t>(random[0] * static_cast<float>(constants.runtime.neighborOffsetMask)); }
  uint32_t OnRing(const PtConstants& constants, uint32_t pixel, uint32_t number) const {
    const std::array<int8_t, 2> offset = picture_->Offsets()[number & constants.runtime.neighborOffsetMask];
    const auto place = [&](uint32_t at, int8_t step, uint32_t size) {
      const int moved = std::abs(static_cast<int>(at) + static_cast<int>(std::max(static_cast<float>(step) / 127.f, -1.f) * constants.restirPT.spatialResampling.samplingRadius));
      return static_cast<uint32_t>(moved >= static_cast<int>(size) ? (2 * static_cast<int>(size)) - moved - 1 : moved);
    };
    return (place(pixel / PICTURE_WIDTH, offset[1], PICTURE_HEIGHT) * PICTURE_WIDTH) + place(pixel % PICTURE_WIDTH, offset[0], PICTURE_WIDTH);
  }

  // How the answer for a pixel's neighbours is worked out; the defaults are NVIDIA's.
  struct Rule {
    uint32_t first_offset = 0;                     // this many places along the ring
    bool more_neighbours = true;                   // where the history was lost and the path joins at the first hit
    bool by_history = true;                        // wherever the history was lost (as shipped)
    const std::vector<uint32_t>* picks = nullptr;  // rt_pt_select.hlsl's
  };
  struct Verdict {
    size_t judged = 0;
    size_t off = 0;
    size_t edges = 0;
    size_t taken = 0;  // a neighbour's path kept
    size_t more = 0;   // more than the setting's neighbours looked at
  };
  // The pass's answer against the rule: M is the pixel's own and its valid neighbours', and a kept path is one of theirs.
  // src: spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/SpatialResampling.hlsli:46-126, :162-344.
  Verdict Judge(const Chain& chain, const Seen& now, const std::vector<Row4>& random, const std::vector<Stored>& before, const std::vector<Stored>& after, const Rule& rule) {
    const PtConstants constants = chain.Constants();
    const RTXDI_PTSpatialResamplingParameters& spatial = constants.restirPT.spatialResampling;
    Verdict verdict;
    for (uint32_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      if (!now.Valid(pixel)) continue;
      ++verdict.judged;
      const Stored& own = before[pixel];
      const uint32_t count = rule.more_neighbours ? NeighboursAsked(spatial, own, rule.by_history) : spatial.numSpatialSamples;
      verdict.more += (count > spatial.numSpatialSamples) ? 1 : 0;
      const uint32_t start = FirstOffset(constants, random[pixel]) + rule.first_offset;
      float all = own.M();
      bool edge = false;
      const Stored& path = after[pixel];
      const bool old = path.Weight() > 0.f && path.Seed() != own.Seed();
      bool allowed = !old;
      for (uint32_t number = 0; number < count; ++number) {
        uint32_t other = 0;
        if (rule.picks != nullptr && number < spatial.numSpatialSamples) {
          const uint32_t pick = (*rule.picks)[(pixel * 4) + number];
          if (pick == NO_PICK) continue;
          other = ((pick >> 16) * PICTURE_WIDTH) + (pick & 0xFFFFu);
        } else {
          other = OnRing(constants, pixel, start + number);
        }
        if (!now.Valid(other) || !AlikePlaces(now.Normal(pixel), now.Position(pixel)[3], now.Normal(other), now.Position(other)[3], &edge) || !AlikeMaterials(now, pixel, now, other, &edge)) continue;
        all += before[other].M();
        allowed = allowed || before[other].Seed() == path.Seed();
      }
      if (edge) {
        ++verdict.edges;
        continue;
      }
      verdict.off += (path.M() != all || !allowed) ? 1 : 0;
      verdict.taken += old ? 1 : 0;
    }
    return verdict;
  }

  // S-1, and S-10 with the words for more neighbours planted at every second pixel: the reservoir's with Ray Reconstruction, an M
  // under and over the history's length (8) without. Each with NVIDIA's rule and with the shipped one.
  void FindsNeighbours(bool reconstructed, bool by_history) {
    const std::string with = std::format("{}, {}", reconstructed ? "with Ray Reconstruction" : "without Ray Reconstruction", by_history ? "the arm by history" : "NVIDIA's rule");
    const std::vector<std::string> defines = {by_history ? BY_HISTORY : NVIDIA_RULE};
    Chain chain(picture_);
    chain.frame.lean = false;
    chain.frame.reconstructed = reconstructed;
    if (!chain.WholeFrame(first_, defines) || !chain.WholeFrame(first_, defines) || !chain.Paths(second_) || !chain.Reuse()) return Check(false, "S-1: the passes");
    const Seen now = Surfaces(picture_, chain, false);
    const std::vector<Row4> random = RandomNumbers(&chain);
    std::vector<Stored> before = picture_->Reservoirs(InputSlot(chain));
    if (!chain.Pass("rt_pt_spatial.hlsl", defines)) return Check(false, "S-1: the spatial pass");
    std::vector<Stored> after = picture_->Reservoirs(OutputSlot(chain));
    const Verdict verdict = Judge(chain, now, random, before, after, {.by_history = by_history});
    Check(verdict.off == 0 && verdict.judged >= 10000 && verdict.edges * 100 <= verdict.judged && verdict.taken >= 1000,
          std::format("S-1 {}: {} of {} pixels off the neighbours' rule ({} keep a neighbour's path, {} look at more neighbours, {} at a rule's edge)", with, verdict.off, verdict.judged, verdict.taken, verdict.more, verdict.edges));
    const Verdict shifted = Judge(chain, now, random, before, after, {.first_offset = 1, .by_history = by_history});
    Check(shifted.off * 100 >= shifted.judged, std::format("S-1 {} control: by the ring's next offsets {:.1f} % are off it", with, Share(shifted.off, shifted.judged)));

    constexpr uint32_t HALF_3 = 0x4200;
    constexpr uint32_t HALF_8 = 0x4800;
    for (uint32_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      if (reconstructed) {
        before[pixel].words[11] = (before[pixel].words[11] & ~0x80u) | ((pixel & 1u) << 7);
      } else {
        before[pixel].words[5] = (before[pixel].words[5] & 0xFFFFu) | (((pixel & 1u) != 0 ? HALF_3 : HALF_8) << 16);
      }
    }
    if (!picture_->SetReservoirs(InputSlot(chain), before) || !chain.Pass("rt_pt_spatial.hlsl", defines)) return Check(false, "S-10: the spatial pass");
    after = picture_->Reservoirs(OutputSlot(chain));
    const Verdict asked = Judge(chain, now, random, before, after, {.by_history = by_history});
    Check(asked.off == 0 && asked.more >= 1000 && asked.edges * 100 <= asked.judged, std::format("S-10 {}: {} of {} pixels off the rule, {} of them asked for more neighbours ({} at a rule's edge)", with, asked.off, asked.judged, asked.more, asked.edges));
    const Verdict unasked = Judge(chain, now, random, before, after, {.more_neighbours = false});
    Check(unasked.off * 100 >= unasked.judged, std::format("S-10 {} control: without that word {:.1f} % are off it", with, Share(unasked.off, unasked.judged)));
    const Verdict other = Judge(chain, now, random, before, after, {.by_history = !by_history});
    Check(other.off * 100 >= other.judged, std::format("S-10 {} control: by the other of the two rules {:.1f} % are off it", with, Share(other.off, other.judged)));
  }

  // S-2, one frame without history: T-4's rule. NVIDIA's number of neighbours hangs on a pixel's own path (4 where that joins at
  // the first hit, else 1), so the paths' shares do not add up to 1: it must miss the rule its test arm must pass. S-2b: one
  // neighbour for every pixel, whose shares add up too, over one frame and over six, and the pass's other controls; beside
  // a sheet a share of the paths passes.
  void IsUnbiased() {
    CompareLight(picture_, {{.name = "S-2 the arm by history, the spatial pass alone", .arm = PtArm::SPATIAL_ONLY, .lean = false, .defines = {BY_HISTORY}, .good = true},
                            {.name = "S-2 the arm by history, both reuse passes", .lean = false, .defines = {BY_HISTORY}, .good = true},
                            {.name = "S-2 control: NVIDIA's rule, the spatial pass alone", .arm = PtArm::SPATIAL_ONLY, .lean = false, .defines = {NVIDIA_RULE}},
                            {.name = "S-2b the spatial pass alone, one neighbour", .arm = PtArm::SPATIAL_ONLY, .lean = false, .change = OneWithin(32.f), .good = true},
                            {.name = "S-2b both reuse passes, one neighbour", .lean = false, .change = OneWithin(32.f), .good = true},
                            {.name = "S-2b the spatial pass alone, one within 60 pixels", .arm = PtArm::SPATIAL_ONLY, .lean = false, .change = OneWithin(60.f), .good = true},
                            {.name = "S-2b both reuse passes, one within 60 pixels", .lean = false, .change = OneWithin(60.f), .good = true},
                            {.name = "S-2b the spatial pass alone, one 60 pixels beside", .arm = PtArm::SPATIAL_ONLY, .lean = false, .beside = true, .change = OneWithin(60.f), .good = true, .seeds = 96},
                            {.name = "S-2b control: beside, no shadow rays", .arm = PtArm::SPATIAL_ONLY, .lean = false, .beside = true, .defines = {"MUTANT_BRIDGE_VIS_1"}, .change = OneWithin(60.f), .brighter = true, .seeds = 96},
                            {.name = "S-2b control: weighed on a white surface", .arm = PtArm::SPATIAL_ONLY, .lean = false, .defines = {"MUTANT_TARGET_WHITE"}, .change = OneWithin(60.f), .seeds = 24}});
    for (const uint32_t sheet : {CLOTH, LEAVES}) IsUnbiasedBeside(sheet);
  }

  // Frames of one still camera from a cut on, the whole picture's light of each: a run a seed.
  static constexpr uint32_t STILL_FRAMES = 24;
  using Still = std::array<double, STILL_FRAMES>;
  struct StillArm {
    const char* name;
    PtArm arm = PtArm::SHIPPED;
    std::vector<std::string> defines = {};  // the spatial pass's
    bool one_neighbour = false;
    bool other_map = false;  // each pixel's history cut by the duplicates counted at the pixel mirrored to the picture's other side
  };
  bool PlayStill(const StillArm& at, bool reconstructed, uint32_t first_index, uint32_t frames, Still* shown) {
    Chain chain(picture_);
    chain.frame.arm = at.arm;
    chain.frame.lean = false;
    chain.frame.reconstructed = reconstructed;
    if (at.arm != PtArm::SHIPPED) {
      chain.frame.minimum_throughput = 0.f;
    }
    chain.even_hits = true;
    if (at.one_neighbour) {
      chain.change = [](PtConstants* constants) { constants->restirPT.spatialResampling.numDisocclusionBoostSamples = 1; };
    }
    chain.Restart(first_index);
    shown->fill(0.);
    for (uint32_t number = 0; number < frames; ++number) {
      if (!chain.Paths(second_)) return false;
      if (at.other_map) {
        std::vector<std::array<uint8_t, 2>> map = picture_->DuplicationMap();
        for (auto row = map.begin(); row != map.end(); row += PICTURE_WIDTH) std::reverse(row, row + PICTURE_WIDTH);
        if (!picture_->SetDuplicationMap(map)) return false;
      }
      if (!chain.AllPasses(at.defines) || !chain.Show()) return false;
      for (const Row4& colour : picture_->Bounce()) (*shown)[number] += (colour[0] * 0.2126) + (colour[1] * 0.7152) + (colour[2] * 0.0722);
    }
    return true;
  }

  // S-2 as it ships: the light of a place's first frames without a history, against the same row with one neighbour for every
  // pixel, whose shares add up to 1. NVIDIA's rule loses light (KNOWN: what the maintainer was asked about, measured by a
  // review); the test arm must not.
  void AfterACut() {
    constexpr uint32_t SEEDS = 32;
    constexpr uint32_t FRAMES = 13;
    constexpr std::array<uint32_t, 5> SHOWN = {1, 2, 3, 5, 13};
    constexpr std::array<std::array<double, 5>, 2> KNOWN = {{{0.874, 0.966, 0.987, 0.997, 1.001}, {0.875, 0.911, 0.941, 0.969, 0.988}}};
    if (!picture_->MoveBox(-6.f)) return Check(false, "S-2: the box");
    for (const bool reconstructed : {true, false}) {
      const std::array<StillArm, 3> arms = {{{.name = "one neighbour", .one_neighbour = true}, {.name = "NVIDIA's rule", .defines = {NVIDIA_RULE}}, {.name = "the arm by history", .defines = {BY_HISTORY}}}};
      std::array<std::vector<Still>, 3> runs;
      for (size_t arm = 0; arm < arms.size(); ++arm) {
        for (uint32_t seed = 0; seed < SEEDS; ++seed) {
          Still shown;
          if (!PlayStill(arms[arm], reconstructed, 40'000 + (seed * 32), FRAMES, &shown)) return Check(false, "S-2: the passes");
          runs[arm].push_back(shown);
        }
      }
      for (size_t arm = 1; arm < arms.size(); ++arm) {
        std::string text;
        double farthest = 0.;
        double from_known = 0.;
        double first = 0.;
        double first_error = 0.;
        for (size_t number = 0; number < SHOWN.size(); ++number) {
          const uint32_t frame = SHOWN[number] - 1;
          double whole = 0.;
          double off = 0.;
          double squares = 0.;
          for (uint32_t seed = 0; seed < SEEDS; ++seed) whole += runs[0][seed][frame] / SEEDS;
          for (uint32_t seed = 0; seed < SEEDS; ++seed) {
            const double difference = (runs[arm][seed][frame] - runs[0][seed][frame]) / whole;
            off += difference / SEEDS;
            squares += difference * difference / SEEDS;
          }
          const double error = std::sqrt((squares - (off * off)) / (SEEDS - 1));
          text += std::format(" {}: {:.4f} +- {:.4f},", SHOWN[number], 1. + off, error);
          farthest = std::max(farthest, std::abs(off));
          from_known = std::max(from_known, std::abs(1. + off - KNOWN[reconstructed ? 0 : 1][number]));
          if (number == 0) {
            first = off;
            first_error = error;
          }
        }
        text = std::format("S-2 as shipped {}, {}: the light of frame{} of one-neighbour's", reconstructed ? "with Ray Reconstruction" : "without Ray Reconstruction", arms[arm].name, text);
        if (arm == 1) {
          Check(first <= -0.01 && first <= -5. * first_error, text + " (control: its first frame must miss the arm's 1 %)");
          Check(from_known <= 0.02, std::format("S-2 {}: NVIDIA's loss lies within {:.4f} of the known one (at most 0.02)", reconstructed ? "with Ray Reconstruction" : "without Ray Reconstruction", from_known));
        } else {
          Check(farthest <= 0.01, text + " (at most 1 % off)");
        }
      }
    }
    if (!picture_->MoveBox(0.f)) Check(false, "S-2: the box back");
  }

  // S-11: a view that stands still for 24 frames keeps the paths' light, with every material alike in the spatial pass, so that
  // paths spread as fast as they can. NVIDIA's history cut by duplicates loses some of it, as its paper says of it (Lin,
  // Kettunen, Wyman 2026, ReSTIR PT Enhanced, section 5: the shares no longer add up to 1, because the number that cuts a pixel's
  // history counts copies of the very path it weighs): without the cut the light must stay, and with a cut just as hard whose
  // number belongs to other paths (the mirrored pixel's) too.
  void StaysRight() {
    constexpr uint32_t PATHS = 1536;
    constexpr uint32_t LAST = 5;  // frames
    if (!picture_->MoveBox(-6.f)) return Check(false, "S-11: the box");
    double paths = 0.;
    double paths_squares = 0.;
    for (uint32_t seed = 0; seed < PATHS; ++seed) {
      Still shown;
      if (!PlayStill({.name = "", .arm = PtArm::INITIAL_ONLY}, true, 900'000 + (seed * 2), 1, &shown)) return Check(false, "S-11: one frame's paths");
      paths += shown[0] / PATHS;
      paths_squares += shown[0] * shown[0] / PATHS;
    }
    const double paths_error = std::sqrt((paths_squares - (paths * paths)) / (PATHS - 1)) / paths;
    const std::vector<std::string> alike = {"MUTANT_MATERIALS_SIMILAR"};
    for (const StillArm& at : {StillArm{.name = "without the cut", .arm = PtArm::UNBIASED, .defines = alike, .one_neighbour = true},
                               StillArm{.name = "cut by the mirrored pixel's duplicates", .arm = PtArm::HISTORY_CUT, .defines = alike, .one_neighbour = true, .other_map = true},
                               StillArm{.name = "cut by its own duplicates", .arm = PtArm::HISTORY_CUT, .defines = alike, .one_neighbour = true},
                               StillArm{.name = "as shipped, the materials' own rule"}}) {
      const uint32_t seeds = (at.arm == PtArm::UNBIASED) ? 64 : 16;
      Still mean = {};
      double last = 0.;
      double last_squares = 0.;
      for (uint32_t seed = 0; seed < seeds; ++seed) {
        Still shown;
        if (!PlayStill(at, true, 1'000'000 + (seed * 32), STILL_FRAMES, &shown)) return Check(false, "S-11: the passes");
        double end = 0.;
        for (uint32_t frame = 0; frame < STILL_FRAMES; ++frame) {
          mean[frame] += shown[frame] / seeds / paths;
          end += (frame + LAST >= STILL_FRAMES) ? shown[frame] / LAST / paths : 0.;
        }
        last += end / seeds;
        last_squares += end * end / seeds;
      }
      std::string text = std::format("S-11 {}: the light of frame 1 to 24 of the paths'", at.name);
      double farthest = 0.;
      for (const double value : mean) {
        text += std::format(" {:.3f}", value);
        farthest = std::max(farthest, std::abs(value - 1.));
      }
      text += std::format("; the last five {:.4f} +- {:.4f}", last, std::hypot(paths_error, std::sqrt((last_squares - (last * last)) / (seeds - 1))));
      if (at.arm == PtArm::SHIPPED) {
        std::printf("     %s\n", text.c_str());
      } else if (at.arm == PtArm::HISTORY_CUT && !at.other_map) {
        Check(last < 0.985, text + " (control: under 0.985)");
      } else {
        Check(farthest <= 0.01, text + " (at most 1 % off)");
      }
    }
    if (!picture_->MoveBox(0.f)) Check(false, "S-11: the box back");
  }

  // S-3 and S-4: ages planted on one frame's paths, each with a number of its own.
  void AgesAndNumbers() {
    for (const bool reconstructed : {true, false}) {
      Chain chain(picture_);
      chain.frame.reconstructed = reconstructed;
      chain.frame.lean = false;
      if (!chain.Paths(first_) || !chain.Reuse()) return Check(false, "S-3: the passes");
      std::vector<Stored> before = picture_->Reservoirs(InputSlot(chain));
      const PtConstants constants = chain.Constants();
      const std::vector<Row4> random = RandomNumbers(&chain);
      std::unordered_map<uint32_t, uint32_t> ages;
      std::vector<uint32_t> ids(PICTURE_PIXELS);
      std::vector<std::array<uint8_t, 2>> map(PICTURE_PIXELS);
      size_t lit = 0;
      for (uint32_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        const uint32_t age = 1 + (pixel % 31);
        before[pixel].words[11] = (before[pixel].words[11] & ~31u) | age;
        if (before[pixel].Weight() > 0.f) {
          ages[before[pixel].Seed()] = age;
          ++lit;
        }
        ids[pixel] = 0xABCD0000u + pixel;
        map[pixel] = {static_cast<uint8_t>((pixel * 7) & 255u), 251};
      }
      if (ages.size() != lit) return Check(false, "S-3: two new paths have one number");
      for (const std::string mutant : {"", "MUTANT_KEEP_AGE"}) {
        if (!picture_->SetReservoirs(InputSlot(chain), before) || !picture_->SetSampleIds(ids) || !picture_->SetDuplicationMap(map) || !chain.Pass("rt_pt_spatial.hlsl", mutant.empty() ? std::vector<std::string>{} : std::vector{mutant})) {
          return Check(false, "S-3: the spatial pass");
        }
        const std::vector<Stored> after = picture_->Reservoirs(OutputSlot(chain));
        size_t taken = 0;
        size_t off = 0;
        size_t itself = 0;
        for (uint32_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
          if (!(after[pixel].Weight() > 0.f)) continue;
          const bool own = after[pixel].Seed() == before[pixel].Seed();
          // An offset shorter than a pixel names the pixel itself: its own path, taken as a neighbour's.
          if (own && after[pixel].Age() == 0) {
            bool named = false;
            for (uint32_t number = 0; number < NeighboursAsked(constants.restirPT.spatialResampling, before[pixel]); ++number) {
              named = named || OnRing(constants, pixel, FirstOffset(constants, random[pixel]) + number) == pixel;
            }
            if (named) {
              ++itself;
              continue;
            }
          }
          const auto age = ages.find(after[pixel].Seed());
          taken += own ? 0 : 1;
          off += (age != ages.end() && after[pixel].Age() == ((own || !reconstructed) ? age->second : 0u)) ? 0 : 1;
        }
        const char* const with = reconstructed ? "with Ray Reconstruction" : "without Ray Reconstruction";
        if (mutant.empty()) {
          Check(EnoughOf(taken, 1000) && off == 0 && itself <= 40, std::format("S-3: {} kept paths' ages off the rule {} ({} are a neighbour's, {} the pixel's own as its own neighbour)", off, with, taken, itself));
        } else if (reconstructed) {
          Check(EnoughOf(off, 1000), std::format("S-3 control: a neighbour's path that keeps its age, {} off", off));
        }
        if (!mutant.empty() || !reconstructed) continue;
        const std::vector<uint32_t> ids_after = picture_->SampleIds();
        const std::vector<std::array<uint8_t, 2>> map_after = picture_->DuplicationMap();
        const auto pixels_off = [&](const std::vector<Stored>& paths) {
          size_t wrong = 0;
          for (size_t pixel = 0; pixel < paths.size(); ++pixel) {
            const uint32_t id = (paths[pixel].Weight() == 0.f) ? 0 : paths[pixel].Seed();
            const float share = std::min(1.f, static_cast<float>(paths[pixel].Age()) / 40.f) * 255.f;
            wrong += (ids_after[pixel] == id && map_after[pixel][0] == map[pixel][0] && std::abs(static_cast<float>(map_after[pixel][1]) - share) <= 0.501f) ? 0 : 1;
          }
          return wrong;
        };
        Check(pixels_off(after) == 0, std::format("S-4: {} pixels' number, age or kept count off", pixels_off(after)));
        Check(pixels_off(before) >= 1000, std::format("S-4 control: by the temporal pass's paths {} are off", pixels_off(before)));
      }
    }
  }

  // S-5.
  void CountsDuplicates() {
    std::vector<uint32_t> ids(PICTURE_PIXELS);
    std::vector<std::array<uint8_t, 2>> map(PICTURE_PIXELS);
    for (uint32_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      const uint32_t x = pixel % PICTURE_WIDTH;
      const uint32_t y = pixel / PICTURE_WIDTH;
      switch (x / 64) {
        case 0:  ids[pixel] = 1 + (x / 5) + (y / 7 * 100); break;              // blocks
        case 1:  ids[pixel] = 100'000 + (x % 3); break;                        // stripes
        case 2:  ids[pixel] = (pixel % 11 == 0) ? 7 : 200'000 + pixel; break;  // single pixels, some of them one path's
        default: ids[pixel] = (x * y % 13 == 0) ? 0 : 42; break;               // one path's, with pixels without light
      }
      map[pixel] = {static_cast<uint8_t>(pixel & 255u), static_cast<uint8_t>((pixel * 3) & 255u)};
    }
    Chain chain(picture_);
    chain.frame.lean = false;
    if (!chain.Paths(first_) || !picture_->SetSampleIds(ids) || !picture_->SetDuplicationMap(map) || !chain.Pass("rt_pt_dupmap.hlsl", {})) return Check(false, "S-5: the pass");
    const std::vector<std::array<uint8_t, 2>> after = picture_->DuplicationMap();
    for (const int radius : {8, 7}) {
      size_t off = 0;
      size_t full = 0;
      for (int pixel = 0; pixel < static_cast<int>(PICTURE_PIXELS); ++pixel) {
        const int x = pixel % static_cast<int>(PICTURE_WIDTH);
        const int y = pixel / static_cast<int>(PICTURE_WIDTH);
        int count = 0;
        for (int other_y = std::max(y - radius, 0); other_y <= std::min(y + radius, static_cast<int>(PICTURE_HEIGHT) - 1); ++other_y) {
          for (int other_x = std::max(x - radius, 0); other_x <= std::min(x + radius, static_cast<int>(PICTURE_WIDTH) - 1); ++other_x) {
            const int other = (other_y * static_cast<int>(PICTURE_WIDTH)) + other_x;
            count += (other != pixel && ids[pixel] != 0 && ids[other] == ids[pixel]) ? 1 : 0;
          }
        }
        full += (count >= 255) ? 1 : 0;
        off += (after[pixel][0] == std::min(count, 255) && after[pixel][1] == map[pixel][1]) ? 0 : 1;
      }
      if (radius == 8) {
        Check(off == 0 && full >= 100, std::format("S-5: {} pixels' count of their path around them, or the age beside it, off ({} at its most)", off, full));
      } else {
        Check(off * 10 >= PICTURE_PIXELS, std::format("S-5 control: counted a pixel less far, {:.1f} % are off", Share(off, PICTURE_PIXELS)));
      }
    }
  }

  // S-6.
  void SmoothsAges() {
    std::vector<std::array<uint8_t, 2>> map(PICTURE_PIXELS);
    std::vector<float> last(PICTURE_PIXELS);
    const std::vector<float> none(PICTURE_PIXELS, 2.f);
    for (uint32_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      map[pixel] = {9, static_cast<uint8_t>((pixel * 37) & 255u)};
      last[pixel] = static_cast<float>((pixel * 7919) % 1009) / 1008.f;
    }
    Chain chain(picture_);
    chain.frame.lean = false;
    if (!chain.Paths(first_) || !chain.Reuse() || !chain.Show() || !chain.Paths(second_)) return Check(false, "S-6: the passes");
    const Seen now = Surfaces(picture_, chain, false);
    const uint32_t set = chain.frame.smoothed_set;
    struct Case {
      const char* name;
      bool history;
      bool exchanged;
    };
    for (const Case& at : {Case{"with a last frame", true, false}, Case{"without one", false, false}, Case{"control: the two maps exchanged", true, true}}) {
      chain.frame.history = at.history;
      chain.frame.smoothed_set = at.exchanged ? 1 - set : set;
      if (!picture_->SetDuplicationMap(map) || !picture_->SetSmoothed(set, none) || !picture_->SetSmoothed(1 - set, last) || !chain.Pass("rt_pt_dupmap_smooth.hlsl", {})) return Check(false, "S-6: the pass");
      const std::vector<float> after = picture_->Smoothed(set);
      size_t judged = 0;
      size_t edges = 0;
      size_t fresh = 0;
      size_t off = 0;
      for (size_t pixel = 0; pixel < after.size(); ++pixel) {
        ++judged;
        std::array<double, 2> named = {static_cast<double>(pixel % PICTURE_WIDTH), static_cast<double>(pixel / PICTURE_WIDTH)};
        if (now.Valid(pixel)) {
          const Row4& position = now.Position(pixel);
          const std::array<double, 3> seen = PixelOf(first_, {position[0], position[1], position[2]});
          named = {seen[0], seen[1]};
        }
        if (std::ranges::any_of(named, [](double value) { return std::abs(value - std::floor(value) - 0.5) < 1e-3; })) {
          ++edges;
          continue;
        }
        const auto x = static_cast<int>(std::lround(named[0]));
        const auto y = static_cast<int>(std::lround(named[1]));
        const auto on_picture = [](int at_x, int at_y) { return at_x >= 0 && at_y >= 0 && at_x < static_cast<int>(PICTURE_WIDTH) && at_y < static_cast<int>(PICTURE_HEIGHT); };
        const double age = map[pixel][1] / 255.;
        double expected = age;
        if (at.history && on_picture(x, y)) {
          // src: spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/DuplicationMap.hlsli:48-105 at NVIDIA's 0.2.
          double sum = 0.;
          double taps = 0.;
          for (int step_y = -4; step_y <= 4; step_y += 2) {
            for (int step_x = -4; step_x <= 4; step_x += 2) {
              if (!on_picture(x + step_x, y + step_y)) continue;
              sum += last[(static_cast<size_t>(y + step_y) * PICTURE_WIDTH) + static_cast<size_t>(x + step_x)];
              taps += 1.;
            }
          }
          expected = (0.2 * age) + (0.8 * sum / taps);
        } else {
          ++fresh;
        }
        off += (std::abs(after[pixel] - expected) <= 1e-5) ? 0 : 1;
      }
      const std::string text = std::format("S-6 {}: {} of {} pixels off the smoothed age's formula ({} start anew, {} between two pixels)", at.name, off, judged, fresh, edges);
      if (at.exchanged) {
        Check(off * 10 >= judged * 9, text);
      } else {
        Check(off == 0 && edges * 100 <= judged && (at.history ? fresh >= 100 && fresh * 10 <= judged : fresh + edges == judged), text);
      }
    }
  }

  // S-7, by the reservoirs the pass itself stored. NVIDIA's strength 0.7: 10 / 0.7 - 9.
  void FlagsFireflies() {
    Chain chain(picture_);
    chain.frame.lean = false;
    if (!chain.WholeFrame(first_) || !chain.Paths(first_) || !chain.Reuse()) return Check(false, "S-7: the passes");
    std::vector<Stored> before = picture_->Reservoirs(InputSlot(chain));
    if (!PlantBoiling(picture_->Positions(), &before) || !picture_->SetReservoirs(InputSlot(chain), before) || !chain.Pass("rt_pt_spatial.hlsl", {})) return Check(false, "S-7: the spatial pass");
    const std::vector<Stored> after = picture_->Reservoirs(OutputSlot(chain));
    const std::vector<Brightness> bright = TooBright(after, 0.7);
    size_t flagged = 0;
    size_t off = 0;
    for (size_t pixel = 0; pixel < after.size(); ++pixel) {
      if (bright[pixel] == Brightness::AT_THRESHOLD) continue;
      flagged += after[pixel].Flag() ? 1 : 0;
      off += (after[pixel].Flag() == (bright[pixel] == Brightness::OVER)) ? 0 : 1;
    }
    Check(off == 0 && flagged >= 100, std::format("S-7: {} pixels' firefly word off its rule ({} flagged)", off, flagged));
    if (!chain.Pass("rt_pt_spatial.hlsl", {"CONTROL_BOIL_NARROW"})) return Check(false, "S-7: the narrow form");
    const std::vector<Stored> narrow = picture_->Reservoirs(OutputSlot(chain));
    size_t apart = 0;
    for (size_t pixel = 0; pixel < after.size(); ++pixel) apart += (narrow[pixel].words != after[pixel].words) ? 1 : 0;
    Check(apart == 0, std::format("S-7: the form for cards below 32 lanes writes other paths than NVIDIA's at {} pixels", apart));
    chain.frame.arm = PtArm::NO_FIREFLY;
    if (!chain.Pass("rt_pt_spatial.hlsl", {})) return Check(false, "S-7: the pass without the test");
    const std::vector<Stored> open = picture_->Reservoirs(OutputSlot(chain));
    size_t left = 0;
    for (const Stored& path : open) left += path.Flag() ? 1 : 0;
    Check(left == 0, std::format("S-7 control: with the test off {} are flagged", left));
  }

  // S-8: the final pass over planted paths, firefly words and maps.
  void TakesNewPaths() {
    Chain chain(picture_);
    chain.frame.lean = false;
    if (!chain.WholeFrame(first_) || !chain.Paths(first_)) return Check(false, "S-8: the passes");
    std::vector<Stored> shown(PICTURE_PIXELS);
    std::vector<Stored> fresh(PICTURE_PIXELS);
    std::vector<std::array<uint8_t, 2>> map(PICTURE_PIXELS);
    std::vector<float> smoothed(PICTURE_PIXELS);
    const auto plant = [](float weight, const std::array<float, 3>& target) {
      Stored path;
      path.words[3] = std::bit_cast<uint32_t>(weight);
      path.words[5] = 0x3C00u << 16;
      for (size_t channel = 0; channel < 3; ++channel) path.words[12 + channel] = std::bit_cast<uint32_t>(target[channel]);
      return path;
    };
    for (uint32_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      const float weight = 0.5f + (static_cast<float>(pixel % 7) * 0.25f);
      shown[pixel] = plant(weight, {1.f, 2.f, 3.f});
      shown[pixel].words[11] = (pixel % 5 == 0) ? 0x80u : 0u;
      fresh[pixel] = plant(weight * ((pixel % 4 == 0) ? 40.f : 1.3f), {3.f, 1.f, 2.f});
      map[pixel] = {77, static_cast<uint8_t>((pixel % 3 == 0) ? 0 : 100)};
      smoothed[pixel] = static_cast<float>((pixel * 37) % 101) / 200.f;
    }
    const RTXDI_PTBufferIndices slots = chain.Constants().restirPT.bufferIndices;
    if (!picture_->SetReservoirs(slots.finalShadingInputBufferIndex, shown) || !picture_->SetReservoirs(slots.initialPathTracerPreservedBufferIndex, fresh) || !picture_->SetDuplicationMap(map)
        || !picture_->SetSmoothed(chain.frame.smoothed_set, smoothed) || !picture_->SetSmoothed(1 - chain.frame.smoothed_set, std::vector<float>(PICTURE_PIXELS, 1.f))) {
      return Check(false, "S-8: the plants");
    }
    const Seen now = Surfaces(picture_, chain, false);
    const std::vector<Row4> random = RandomNumbers(&chain);
    struct Case {
      const char* name;
      PtArm arm;
      float bound;
    };
    for (const Case& at : {Case{"", PtArm::SHIPPED, 15.f}, Case{"control: every pixel its new path", PtArm::INITIAL_ONLY, 15.f}, Case{"control: the bound at 1", PtArm::SHIPPED, 1.f}}) {
      chain.frame.arm = at.arm;
      chain.change = [&](PtConstants* constants) { constants->restirPT.decorrelation.fireflyReplacementMultiplyBound = at.bound; };
      if (!chain.Pass("rt_pt_final.hlsl", {})) return Check(false, "S-8: the final pass");
      const std::vector<Row4> light = picture_->Bounce();
      size_t judged = 0;
      size_t off = 0;
      size_t taken = 0;
      size_t held = 0;
      size_t flagged = 0;
      for (size_t pixel = 0; pixel < light.size(); ++pixel) {
        if (!now.Valid(pixel)) continue;
        // src: spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/Decorrelation.hlsli:88-160 at NVIDIA's 0.4, 0.5 and 15.
        const double odds = std::min(1., 4. * 0.4 * std::sqrt(double{smoothed[pixel]}));
        if (!shown[pixel].Flag() && std::abs(odds - random[pixel][1]) < 1e-6) continue;
        ++judged;
        const bool takes = shown[pixel].Flag() || random[pixel][1] < odds;
        const Stored& path = takes ? fresh[pixel] : shown[pixel];
        double weight = path.Weight();
        if (takes && map[pixel][1] == 0 && weight > 15. * shown[pixel].Weight()) {
          weight = 15. * shown[pixel].Weight();
          ++held;
        }
        taken += takes ? 1 : 0;
        flagged += shown[pixel].Flag() ? 1 : 0;
        const Row4& colour = now.Albedo(pixel);
        const bool coloured = colour[0] > 0.f || colour[1] > 0.f || colour[2] > 0.f;
        bool same = true;
        for (size_t channel = 0; channel < 3; ++channel) {
          const double expected = coloured ? weight * path.Target()[channel] / std::max(colour[channel], 0.04f) : 0.;
          same = same && std::abs(light[pixel][channel] - expected) <= 1e-5 * expected;
        }
        off += same ? 0 : 1;
      }
      const std::string text = std::format("S-8{}{}: {} of {} pixels show other light than the rule's ({} take their new path, {} of them flagged, {} held at 15 times the old weight)", (*at.name != '\0') ? " " : "", at.name, off, judged, taken, flagged, held);
      if (*at.name == '\0') {
        Check(off == 0 && judged >= 10000 && taken >= 1000 && taken * 10 <= judged * 9 && flagged >= 1000 && held >= 1000, text);
      } else {
        Check(off * 20 >= judged, text);
      }
    }
  }

  // S-9, at the row's one neighbour and at the choice's most.
  void ChoosesNeighbours() {
    for (const uint32_t neighbours : {1u, 4u}) {
      Chain chain(picture_);
      chain.frame.lean = false;
      chain.frame.matched = true;
      chain.change = [&](PtConstants* constants) { constants->restirPT.spatialResampling.numSpatialSamples = neighbours; };
      if (!chain.WholeFrame(first_) || !chain.Paths(second_) || !chain.Pass("rt_pt_select.hlsl", {"PT_MATCHED"}) || !chain.Reuse()) return Check(false, "S-9: the passes");
      const std::vector<uint32_t> picks = picture_->Picks();
      const Seen now = Surfaces(picture_, chain, false);
      const std::vector<Row4> random = RandomNumbers(&chain);
      const std::vector<Stored> before = picture_->Reservoirs(InputSlot(chain));
      // src: spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/SpatialNeighborSelection.hlsli:42-50 (the likeness), :92-101 (a candidate).
      const auto likeness = [&](size_t pixel, size_t other) {
        const Row4& a = now.Normal(pixel);
        const Row4& b = now.Normal(other);
        const Row4& here = now.Position(pixel);
        const Row4& there = now.Position(other);
        const double cosine = std::max(0., (double{a[0]} * b[0]) + (double{a[1]} * b[1]) + (double{a[2]} * b[2]));
        const double scale = std::sqrt(0.05 * here[3] * here[3] / 3.141592654);
        return std::pow(cosine, 8.) * std::exp(-std::hypot(double{here[0]} - there[0], double{here[1]} - there[1], double{here[2]} - there[2]) / std::max(scale, 1e-6));
      };
      size_t off = 0;
      size_t chosen = 0;
      size_t empty = 0;
      size_t candidates = 0;
      double picks_likeness = 0.;
      double candidates_likeness = 0.;
      for (uint32_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        const auto x = static_cast<int>(pixel % PICTURE_WIDTH);
        const auto y = static_cast<int>(pixel / PICTURE_WIDTH);
        for (uint32_t number = 0; number < neighbours; ++number) {
          const uint32_t pick = picks[(pixel * 4) + number];
          if (pick == NO_PICK) {
            empty += now.Valid(pixel) ? 1 : 0;
            continue;
          }
          const auto other_x = static_cast<int>(pick & 0xFFFFu);
          const auto other_y = static_cast<int>(pick >> 16);
          ++chosen;
          if (!now.Valid(pixel) || other_x >= static_cast<int>(PICTURE_WIDTH) || other_y >= static_cast<int>(PICTURE_HEIGHT) || (other_x == x && other_y == y)
              || ((other_x - x) * (other_x - x)) + ((other_y - y) * (other_y - y)) > 2500 || !now.Valid((static_cast<size_t>(other_y) * PICTURE_WIDTH) + static_cast<size_t>(other_x))) {
            ++off;
            continue;
          }
          picks_likeness += likeness(pixel, (static_cast<size_t>(other_y) * PICTURE_WIDTH) + static_cast<size_t>(other_x));
        }
        if (!now.Valid(pixel)) continue;
        const float angle = random[pixel][2] * 2.f * 3.141592654f;
        const float radius = std::sqrt(random[pixel][3]) * 50.f;
        const int first_x = x + static_cast<int>(std::cos(angle) * radius);
        const int first_y = y + static_cast<int>(std::sin(angle) * radius);
        if (first_x < 0 || first_y < 0 || first_x >= static_cast<int>(PICTURE_WIDTH) || first_y >= static_cast<int>(PICTURE_HEIGHT) || (first_x == x && first_y == y)) continue;
        const size_t first = (static_cast<size_t>(first_y) * PICTURE_WIDTH) + static_cast<size_t>(first_x);
        if (!now.Valid(first)) continue;
        ++candidates;
        candidates_likeness += likeness(pixel, first);
      }
      picks_likeness /= static_cast<double>(std::max<size_t>(chosen - off, 1));
      candidates_likeness /= static_cast<double>(std::max<size_t>(candidates, 1));
      Check(off == 0 && chosen >= 10000 && picks_likeness >= 1.5 * candidates_likeness,
            std::format("S-9, {} neighbours: {} of {} picks are no other surface within 50 pixels ({} places empty), likeness {:.3f} against {:.3f} of the first candidates ({:.2f} times)", neighbours, off, chosen, empty, picks_likeness,
                        candidates_likeness, picks_likeness / candidates_likeness));
      for (const bool matched : {true, false}) {
        if (!chain.Pass("rt_pt_spatial.hlsl", matched ? std::vector<std::string>{"PT_MATCHED"} : std::vector<std::string>{})) return Check(false, "S-9: the spatial pass");
        const Verdict verdict = Judge(chain, now, random, before, picture_->Reservoirs(OutputSlot(chain)), {.picks = &picks});
        if (matched) {
          Check(verdict.off == 0 && verdict.taken >= 1000 && verdict.edges * 100 <= verdict.judged, std::format("S-9, {} neighbours: {} of {} pixels off the picks ({} keep a neighbour's path, {} at a rule's edge)", neighbours, verdict.off, verdict.judged, verdict.taken, verdict.edges));
        } else {
          Check(verdict.off * 100 >= verdict.judged, std::format("S-9 control, {} neighbours: the pass that does not read them, {:.1f} % off", neighbours, Share(verdict.off, verdict.judged)));
        }
      }
    }
  }

  // src: spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/SpatialResampling.hlsli:25-27.
  static constexpr uint32_t NO_PICK = 0xFFFFFFFFu;

  Picture* picture_;
  PictureCamera first_;
  PictureCamera second_;
};

}  // namespace tw_rt_pt
