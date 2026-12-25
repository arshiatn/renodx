/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// ReSTCV's colour beside the neighbours in pairs (row P-1; rt_pt_restcv.hlsli) on the test picture: V-0 the new path's whole light,
// V-1b the colour over time and over the neighbours against ReSTCV's own lines worked out here from what the passes read, V-2 that the
// paths kept do not change with it, V-6 that no history is an unlike surface's, V-7 the Fast preset, which has no neighbours. Each with
// faults that must be caught. V-1 (the light) is reuse_judge.py's, from tests.cpp.
// With the shine (RunShine) the colour is two, matte and shine: their sum against the same lines, each of them against those lines with every
// path's light split where it is worked out for (V-8), and what the pixel shows (V-9); then the two against the right light (shine.hpp).
// OverTime, OverNeighbours and OwnWeight follow ReSTCV (Zhong Shi, Cunhao Wu, Lifan Wu, Kun Xu, SIGGRAPH Conference Papers 2026;
// https://github.com/Hercier/ReSTCV, commit 2fa972eca; CC BY 4.0, changed: written for this test's read-backs; its base BSD-3, NVIDIA:
// both notices in rt_pt_restcv.hlsli).

#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <format>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../tw_rt_pt/shine.hpp"
#include "./pairs.hpp"

namespace tw_rt_pt {

class RestcvTest {
 public:
  explicit RestcvTest(PairTest* pairs) : pairs_(pairs), gpu_(pairs->gpu_), picture_(pairs->picture_), stage_(pairs->stage_) {}

  void RunShine(const View& view, const View& steady) {
    WholeLight(view);
    for (const View& of : {view, steady}) Colours(of);
  }

  // The shine's own test (shine.hpp) with these passes for its reuse: matte and shine each against the right light, the hit distances too.
  // The limit is 2 %: the starts for its 1 % would take a quarter of an hour.
  static void AgainstRightLight(Gpu* gpu, const std::string& repository, const std::string& include) {
    const Form form = ColourForm(true, Setting::UNBIASED);
    std::unique_ptr<Stage> stage;
    std::unique_ptr<PairTest> pairs;
    float variance = 0.f;
    float own_weight = 0.f;
    ShineTest(gpu, repository, include).RunWith({
        .prepare = [&](Picture* picture, Chain* chain) {
          if (!picture->added.contains("pt_pair_slots")) {  // each case has a picture of its own
            stage = std::make_unique<Stage>(gpu, picture);
            pairs = std::make_unique<PairTest>(gpu, picture, stage.get(), repository, include, "patterns", true);
            picture->added.erase("light_kept");  // the scene's own
          }
          const PtFrame asked = chain->frame;
          Stage::TakeForm(form, chain, &own_weight);
          chain->frame.lobes = asked.lobes;
          chain->frame.shine_whole = asked.shine_whole;
          chain->frame.sky_first = asked.sky_first;
          chain->frame.minimum_throughput = asked.minimum_throughput;
          return pairs->Ready();
        },
        .frame = [&](Picture*, Chain* chain, uint32_t number, const PictureCamera& camera) {
          own_weight = twattila::dlaa_helper::NextPtRestcvWeight(number > 0, chain->Constants().restirPT.temporalResampling.maxHistoryLength, &variance);
          return chain->Paths(camera) && pairs->Passes(chain, form, nullptr) && chain->Show();
        },
        .limit = 0.02,
        .mean_strength = true,
    });
  }

  // The word pair3tc, or pair3tv.
  static Form ColourForm(bool restcv, Setting setting) {
    Form form = PairTest::PairForm(3, false, setting);
    form.name = restcv ? "pair3tv" : "pair3tc";
    form.over_time = true;
    form.tenth_try = false;
    form.colour = true;
    form.restcv = restcv;
    return form;
  }

  // `view`: something moves, so that last frame's place is another pixel; `steady`: many partners count; `fast`: ground is uncovered.
  void Run(const View& view, const View& steady, const View& fast) {
    OwnWeights();
    WholeLight(view);
    for (const View& of : {view, steady}) Colours(of);
    LikeSurfaces(fast);
    WithoutNeighbours(view);
    SamePaths(steady);
  }

 private:
  using Colour = std::array<double, 3>;
  using Colour32 = std::array<float, 3>;
  struct Verdict {
    size_t judged = 0;
    size_t off = 0;
    size_t used = 0;     // pixels with a history, or with a partner
    size_t emptied = 0;  // partners the firefly test left without a path
    size_t bounded = 0;  // pixels that show their own path with less than its weight (JudgeShown)
    double worst = 0.;
  };

  // src: ReSTCV PathReservoir.slang:281-284, with RTXDI's luminance: the target function is this module's.
  template <class T>
  static double Scalar(const T& colour) { return (double{colour[0]} * 0.2126f) + (double{colour[1]} * 0.7152f) + (double{colour[2]} * 0.0722f); }
  template <class T>
  static Colour Times(const T& colour, double factor) { return {colour[0] * factor, colour[1] * factor, colour[2] * factor}; }
  static void Add(Colour* sum, const Colour& part) {
    // src: PathReservoir.slang:365.
    for (size_t channel = 0; channel < 3; ++channel) (*sum)[channel] += std::isfinite(part[channel]) ? part[channel] : 0.;
  }

  // The whole colour, or one of its two parts with the shine.
  enum class Look : uint8_t { WHOLE, MATTE, SHINE };
  // This frame's and last frame's, both parts together where not said otherwise.
  std::vector<Colour32> Slices(Look look = Look::WHOLE) {
    const size_t half = size_t{PICTURE_PIXELS} * 2;
    std::vector<Colour32> all = PairTest::As<Colour32>(gpu_->ReadBuffer(pairs_->restcv_.Get(), half * 12 * (pairs_->shine_ ? 2 : 1)));
    if (pairs_->shine_ && look != Look::MATTE) {
      for (size_t entry = 0; entry < half; ++entry) {
        for (size_t channel = 0; channel < 3; ++channel) all[entry][channel] = all[half + entry][channel] + ((look == Look::WHOLE) ? all[entry][channel] : 0.f);
      }
    }
    all.resize(half);
    return all;
  }
  // pair_units.hlsl PAIR_PARTS' rows.
  struct Parts {
    std::vector<Row4> rows;

    double Of(size_t pixel, size_t row, size_t path) const { return rows[(pixel * 3) + row][path]; }
    double Own(size_t pixel) const { return rows[pixel * 3][3]; }
    bool Shiny(size_t pixel) const { return rows[(pixel * 3) + 1][3] != 0.f; }
    bool Coloured(size_t pixel) const { return rows[(pixel * 3) + 2][3] != 0.f; }
  };
  bool ReadParts(Chain* chain, const std::vector<std::string>& defines, Parts* parts) {
    if (!chain->Pass(PairTest::UNITS, defines)) return false;
    parts->rows = PairTest::As<Row4>(gpu_->ReadBuffer(pairs_->rows_.Get(), uint64_t{PICTURE_PIXELS} * 48));
    return true;
  }
  // What of a path's light a look has, by the shine's share of it.
  static double Kept(Look look, double shine) { return (look == Look::WHOLE) ? 1. : ((look == Look::SHINE) ? shine : 1. - shine); }
  // Both parts of the shiny pixels against the lines above. A pixel without one of the two lobes has that part in the other.
  void CompareParts(std::array<std::vector<Colour>, 2> right, const std::vector<Colour>& whole, const Parts& parts, size_t first, Verdict* verdict) {
    std::vector<bool> shiny(PICTURE_PIXELS);
    for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      shiny[pixel] = parts.Shiny(pixel) && Scalar(whole[pixel]) != 0.;
      if (parts.Shiny(pixel) && parts.Coloured(pixel)) continue;
      const size_t none = parts.Shiny(pixel) ? 0 : 1;
      for (size_t channel = 0; channel < 3; ++channel) right[1 - none][pixel][channel] += right[none][pixel][channel];
      right[none][pixel] = {};
    }
    Compare(right[0], Slices(Look::MATTE).data() + first, shiny, verdict, &whole);
    Compare(right[1], Slices(Look::SHINE).data() + first, shiny, verdict, &whole);
  }

  // `whole`: what the limit is a part of, where `right` is not the whole colour.
  static void Compare(const std::vector<Colour>& right, const Colour32* shader, const std::vector<bool>& judged, Verdict* verdict, const std::vector<Colour>* whole = nullptr) {
    const std::vector<Colour>& size = (whole != nullptr) ? *whole : right;
    double mean = 0.;
    for (const Colour& colour : size) mean += Scalar(colour) / PICTURE_PIXELS;
    for (size_t pixel = 0; pixel < right.size(); ++pixel) {
      if (!judged[pixel]) continue;
      ++verdict->judged;
      bool off = false;
      for (size_t channel = 0; channel < 3; ++channel) {
        const double apart = std::abs(shader[pixel][channel] - right[pixel][channel]);
        const double limit = std::max(1e-4 * std::max(std::abs(right[pixel][channel]), std::abs(size[pixel][channel])), 1e-6 * mean);
        off = off || !(apart <= limit);  // no number counts too
        verdict->worst = std::max(verdict->worst, apart / std::max(limit, 1e-30) * 1e-4);
      }
      verdict->off += off ? 1 : 0;
    }
  }

  // The weight's first eight values by hand from ReSTIRPTPass.cpp:765-801, its loop as it stands there.
  void OwnWeights() {
    // The history's length with Ray Reconstruction and without.
    for (const uint32_t length : {20u, 8u}) {
      double var_f = 0.;
      float variance = 0.f;
      double worst = 0.;
      std::string said;
      for (int frame = 0; frame < 40; ++frame) {
        if (frame > 0) {
          var_f += 1.;
        } else {
          var_f = length * 1.5;
        }
        const double k = (var_f + 1.) / var_f;
        const double nn = 3 * 0.8;
        var_f = var_f * ((k / (k + nn)) * (k / (k + nn))) + nn * (var_f + 1.) / ((k + nn) * (k + nn));
        const double ours = twattila::dlaa_helper::NextPtRestcvWeight(frame > 0, length, &variance);
        worst = std::max(worst, std::abs(ours - k));
        if (frame < 8) {
          said += std::format(" {:.4f}", ours);
        }
      }
      Check(worst < 1e-5, std::format("V-1b: the own colour's weight with a history of {} is the authors' over 40 frames:{}", length, said));
    }
  }

  // V-0, at the pixels with a surface: like NVIDIA's and ReSTCV's (TracePass.cs.slang:53) the pass over new paths leaves the others as
  // they are, so a pixel that has just lost its surface still has its last path there. Nobody may read that one: the passes after it keep
  // no path there.
  void WholeLight(const View& view) {
    for (const bool control : {false, true}) {
      Form form = ColourForm(true, Setting::UNBIASED);
      form.shine = pairs_->shine_;
      if (control) {
        form.initial_defines = {"MUTANT_RESTCV_NO_FIRST_LAMPS"};
      }
      size_t lit = 0;
      size_t off = 0;
      size_t left = 0;  // paths left at a pixel without a surface
      size_t read = 0;  // paths there after all the reuse
      double worst = 0.;
      pairs_->before_time = [&](Chain* chain) {
        const std::vector<Row4> positions = picture_->Positions();
        const std::vector<Stored> paths = picture_->Reservoirs(chain->Constants().restirPT.bufferIndices.initialPathTracerOutputBufferIndex);
        const std::vector<Colour32> slices = Slices();
        for (size_t pixel = 0; pixel < paths.size(); ++pixel) {
          const double light = Scalar(paths[pixel].Target()) * paths[pixel].Weight();
          if (!(positions[pixel][3] > 0.f)) {
            left += (light > 0.) ? 1 : 0;
            continue;
          }
          const double whole = Scalar(slices[pixel]);
          const double apart = std::abs(whole - light) / std::max({whole, light, 1e-9});
          lit += (light > 0.) ? 1 : 0;
          off += (apart <= 1e-4) ? 0 : 1;
          worst = std::max(worst, apart);
        }
        return true;
      };
      const bool ran = stage_->Play(view, form, 0, 4, [](uint32_t, Chain*) { return true; }, [&](uint32_t, Chain* chain) {
        const std::vector<Row4> positions = picture_->Positions();
        const std::vector<Stored> paths = picture_->Reservoirs(chain->Constants().restirPT.bufferIndices.spatialResamplingOutputBufferIndex);
        for (size_t pixel = 0; pixel < paths.size(); ++pixel) read += (!(positions[pixel][3] > 0.f) && paths[pixel].Weight() != 0.f) ? 1 : 0;
        return true;
      });
      pairs_->before_time = nullptr;
      if (!ran) return Check(false, "V-0: the passes");
      const std::string text = std::format("V-0{}: at {} of {} lit pixels the whole light's luminance is not the new path's weight x its own (worst {:.2g}); {} without a surface still have an older path, {} after the reuse", control ? " control, without the lamps at the path's second surface" : "", off, lit, worst, left, read);
      Check(read == 0 && (control ? off * 10 > lit : (off == 0 && lit > 10'000)), text);
    }
  }

  // V-1b on a play's frames 1, 2, 3 and 20 (counted from 0: with a history), and its faults, which must miss 1 % of the pixels.
  void Colours(const View& view) {
    struct Case {
      const char* fault;
      bool neighbours;      // which pass shows it
      bool letter = false;        // the kept path's share from its stored value (the authors' letter), else asked again (RTXDI's way)
      bool walked = false;        // Form::never_joined, where a lamp's light changes: what a kept path is asked to be worth is not what it was kept with
      bool firefly_test = false;  // Form::firefly_test, on the same view
      Look look = Look::WHOLE;    // which comparison shows the fault, with the shine: SHINE both parts', MATTE what the pixel shows
    };
    const std::vector<Case> shines = {{"", true}, {.fault = "", .neighbours = true, .walked = true}, {.fault = "", .neighbours = true, .firefly_test = true}, {.fault = "MUTANT_RESTCV_RATE_MATTE", .neighbours = true, .look = Look::SHINE},
                                      {.fault = "MUTANT_RESTCV_SPLIT_HERE", .neighbours = true, .look = Look::SHINE}, {.fault = "MUTANT_RESTCV_WHOLE_MATTE", .neighbours = true, .look = Look::SHINE},
                                      {.fault = "MUTANT_RESTCV_WHOLE_MATTE", .neighbours = false, .look = Look::SHINE}, {.fault = "MUTANT_RESTCV_SHINE_TWICE", .neighbours = true, .look = Look::MATTE}};
    for (const Case& one : pairs_->shine_ ? shines : std::vector<Case>{{"", true, true}, {"", true}, {"MUTANT_RESTCV_RATIO_DOWN", true}, {"MUTANT_RESTCV_OWN_WEIGHT_1", true}, {"MUTANT_RESTCV_EARLY_LAST", true}, {"MUTANT_RESTCV_NO_WAY_BACK", false}, {"MUTANT_RESTCV_CUT_COUNT", false}, {.fault = "", .neighbours = true, .walked = true},
                                                             {.fault = "MUTANT_RESTCV_TAKES_TODAYS", .neighbours = false, .walked = true}, {.fault = "", .neighbours = true, .firefly_test = true},
                                                             {.fault = "MUTANT_RESTCV_EMPTIED_SPEAKS", .neighbours = true, .firefly_test = true}}) {
      const bool right = one.fault[0] == '\0';
      // Where nothing moves a path brings the same light to both frames' surface, so how the pass over time splits it falls out of the sum.
      const bool needs_motion = one.walked || one.firefly_test || (pairs_->shine_ && !right && !one.neighbours);
      if (needs_motion && view.at(0).lamps == view.at(1).lamps) continue;
      const std::string said = view.name + (one.letter ? ", by the authors' letter" : "") + (one.walked ? ", every path walked again" : "") + (one.firefly_test ? ", with the firefly test" : "");
      Form form = ColourForm(true, Setting::SHIPPED);
      form.shine = pairs_->shine_;
      form.time_defines = {"PT_RESTCV_TEST"};
      form.never_joined = one.walked;
      form.firefly_test = one.firefly_test;
      form.reconstructed = !one.firefly_test;
      if (one.letter) {
        form.time_defines.emplace_back("CONTROL_TIME_STORED_VALUE");
      }
      if (!right) {
        std::vector<std::string>& defines = (one.look == Look::MATTE) ? form.final_defines : (one.neighbours ? form.defines : form.time_defines);
        defines.emplace_back(one.fault);
      }
      Verdict time;
      Verdict neighbours;
      Verdict time_parts;
      Verdict neighbour_parts;
      Verdict shown_light;
      size_t foreign = 0;     // kept paths of last frame that are not the named place's
      size_t from_last = 0;
      size_t elsewhere = 0;   // histories from another pixel
      const auto judged = [](uint32_t number) { return number == 1 || number == 2 || number == 3 || number == 20; };
      uint32_t number = 0;
      std::vector<Stored> initial, last;
      std::vector<Colour32> before;
      std::array<std::vector<Colour32>, 2> before_parts;
      pairs_->before_time = [&](Chain* chain) {
        if (!judged(number)) return true;
        const RTXDI_PTBufferIndices slots = chain->Constants().restirPT.bufferIndices;
        initial = picture_->Reservoirs(slots.initialPathTracerOutputBufferIndex);
        last = picture_->Reservoirs(slots.temporalResamplingInputBufferIndex);
        before = Slices();
        if (pairs_->shine_) {
          before_parts = {Slices(Look::MATTE), Slices(Look::SHINE)};
        }
        return true;
      };
      pairs_->before_neighbours = [&](Chain* chain) {
        if (!judged(number)) return true;
        const auto rows = PairTest::As<Row4>(gpu_->ReadBuffer(pairs_->restcv_rows_.Get(), uint64_t{PICTURE_PIXELS} * 64));
        const std::vector<Stored> kept = picture_->Reservoirs(chain->Constants().restirPT.bufferIndices.temporalResamplingOutputBufferIndex);
        const std::vector<Row4> positions = picture_->Positions();
        const double longest = chain->Constants().restirPT.temporalResampling.maxHistoryLength;
        std::vector<Colour> expected(PICTURE_PIXELS);
        std::array<std::vector<Colour>, 2> expected_parts = {expected, expected};
        std::vector<bool> asked(PICTURE_PIXELS);
        Parts parts;
        if (pairs_->shine_) {
          // The unit reads NVIDIA's copy of the new paths: the pass has written over the others.
          const std::vector<Stored> copy = picture_->Reservoirs(chain->Constants().restirPT.bufferIndices.initialPathTracerPreservedBufferIndex);
          // The first pass leaves a pixel without a surface as it is: each of the two holds an older path there.
          for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
            if (positions[pixel][3] > 0.f && (copy[pixel].Seed() != initial[pixel].Seed() || copy[pixel].Weight() != initial[pixel].Weight())) {
              std::printf("     V-8: at pixel %zu NVIDIA's copy of the new path is another one (weights %g, %g)\n", pixel, double{copy[pixel].Weight()}, double{initial[pixel].Weight()});
              return false;
            }
          }
          if (!ReadParts(chain, {"PAIR_PARTS", "PAIR_PARTS_TIME"}, &parts)) return false;
        }
        for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
          asked[pixel] = positions[pixel][3] > 0.f;
          if (!asked[pixel]) continue;
          const Row4& place = rows[(pixel * 4) + 2];
          if (place[3] != 1.f) {
            expected[pixel] = Times(before[pixel], 1.);
            for (size_t part = 0; part < 2 && pairs_->shine_; ++part) expected_parts[part][pixel] = Times(before_parts[part][pixel], 1.);
            continue;
          }
          const size_t there = (static_cast<size_t>(place[1]) * PICTURE_WIDTH) + static_cast<size_t>(place[0]);
          expected[pixel] = OverTime(initial[pixel], last[there], place[2], std::min(double{last[there].M()}, longest), before[pixel], before[PICTURE_PIXELS + there], rows[pixel * 4], rows[(pixel * 4) + 1], one.letter ? nullptr : &rows[(pixel * 4) + 3], {});
          for (size_t part = 0; part < 2 && pairs_->shine_; ++part) {
            const Look look = (part == 0) ? Look::MATTE : Look::SHINE;
            const PathShares shares = {.own_here = Kept(look, parts.Own(pixel)), .own_there = Kept(look, parts.Of(pixel, 0, 1)), .last_there = Kept(look, parts.Of(pixel, 0, 0)), .last_here = Kept(look, parts.Of(pixel, 0, 2))};
            expected_parts[part][pixel] = OverTime(initial[pixel], last[there], place[2], std::min(double{last[there].M()}, longest), before_parts[part][pixel], before_parts[part][PICTURE_PIXELS + there], rows[pixel * 4], rows[(pixel * 4) + 1], one.letter ? nullptr : &rows[(pixel * 4) + 3], shares);
          }
          ++time.used;
          elsewhere += (there != pixel) ? 1 : 0;
          if (kept[pixel].Weight() > 0.f && kept[pixel].Seed() != initial[pixel].Seed()) {
            ++from_last;
            foreign += (kept[pixel].Seed() != last[there].Seed()) ? 1 : 0;
          }
        }
        Compare(expected, Slices().data(), asked, &time);
        if (pairs_->shine_) {
          CompareParts(std::move(expected_parts), expected, parts, 0, &time_parts);
        }
        return true;
      };
      const bool ran = stage_->Play(view, form, 0, 21, [&](uint32_t, Chain* chain) { return !judged(number++) || !pairs_->shine_ || JudgeShown(chain, &shown_light); },
                                    [&](uint32_t, Chain* chain) { return !judged(number) || JudgeNeighbours(chain, form, &neighbours, &neighbour_parts); });
      pairs_->before_time = nullptr;
      pairs_->before_neighbours = nullptr;
      if (!ran) return Check(false, "V-1b: the passes");
      if (right) {
        Check(time.judged > 10'000 && time.used > 10'000 && time.off == 0, std::format("V-1b {}, over time: {} of {} pixels are not the authors' colour within 1e-4 ({} with a history, {} of them from another pixel; worst {:.2g})", said, time.off, time.judged, time.used, elsewhere, time.worst));
        Check(from_last > 1000 && foreign == 0, std::format("V-1b {}: {} of {} paths kept from last frame are not the named place's", said, foreign, from_last));
        Check(neighbours.judged > 10'000 && neighbours.used > 1000 && neighbours.off == 0, std::format("V-1b {}, over the neighbours: {} of {} pixels are not the authors' colour within 1e-4 ({} with a partner; worst {:.2g})", said, neighbours.off, neighbours.judged, neighbours.used, neighbours.worst));
        if (pairs_->shine_) {
          Check(time_parts.judged > 2000 && time_parts.off == 0, std::format("V-8 {}, over time: {} of {} parts of shiny pixels are not the authors' lines' within 1e-4 of the light (worst {:.2g})", said, time_parts.off, time_parts.judged, time_parts.worst));
          Check(neighbour_parts.judged > 2000 && neighbour_parts.off == 0, std::format("V-8 {}, over the neighbours: {} of {} parts of shiny pixels are not the authors' lines' within 1e-4 of the light (worst {:.2g})", said, neighbour_parts.off, neighbour_parts.judged, neighbour_parts.worst));
          Check(shown_light.judged > 2000 && shown_light.off == 0, std::format("V-9 {}: {} of {} shiny pixels show neither the colour nor their own new path ({} the path, {} of them by NVIDIA's bound; worst {:.2g})", said, shown_light.off, shown_light.judged, shown_light.used, shown_light.bounded, shown_light.worst));
          if (view.name == "above") {
            Check(shown_light.bounded > 0, std::format("V-9 {}: NVIDIA's bound on the own path's weight shows at {} pixels", said, shown_light.bounded));
          }
        }
        if (one.firefly_test) {
          Check(neighbours.emptied > 1000, std::format("V-1b {}: {} partners were left without a path", said, neighbours.emptied));
        }
        continue;
      }
      const Verdict& parts = one.neighbours ? neighbour_parts : time_parts;
      const Verdict& whole = one.neighbours ? neighbours : time;
      const Verdict& shown = (one.look == Look::MATTE) ? shown_light : ((one.look == Look::SHINE) ? parts : whole);
      Check(shown.off * 100 >= shown.judged, std::format("V-1b {} control {}: {} of {} pixels are off (over time {}, over the neighbours {}; of the shine's parts {} and {})", view.name, one.fault, shown.off, shown.judged, time.off, neighbours.off, time_parts.off, neighbour_parts.off));
    }
  }

  // V-9, after the last pass: matte x base colour and shine together are the colour's light, or where NVIDIA's decorrelation took it the
  // pixel's own new path's. `reflection` holds 11 bits, its smallest step is 2^-24. `used`: pixels that show the path and not the colour.
  bool JudgeShown(Chain* chain, Verdict* verdict) {
    Parts parts;
    if (!ReadParts(chain, {"PAIR_PARTS"}, &parts) || !chain->Pass(PairTest::UNITS, {"PAIR_COLOURS"})) return false;
    const auto base = PairTest::As<Row4>(gpu_->ReadBuffer(pairs_->rows_.Get(), uint64_t{PICTURE_PIXELS} * 16));
    const std::vector<Colour32> matte = Slices(Look::MATTE);
    const std::vector<Colour32> shine = Slices(Look::SHINE);
    const RTXDI_PTParameters module = chain->Constants().restirPT;
    const std::vector<Stored> own = picture_->Reservoirs(module.bufferIndices.initialPathTracerPreservedBufferIndex);
    const std::vector<Stored> picked = picture_->Reservoirs(module.bufferIndices.finalShadingInputBufferIndex);
    const std::vector<std::array<uint8_t, 2>> copies = picture_->DuplicationMap();
    const std::vector<Row4> bounce = picture_->Bounce();
    const std::vector<Row4> reflection = picture_->Reflection();
    for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      if (!parts.Shiny(pixel)) continue;
      const auto apart = [&](const auto& light, double weight, const Colour32& a, const Colour32& b) {
        double worst = 0.;
        for (size_t channel = 0; channel < 3; ++channel) {
          const double seen = (double{bounce[pixel][channel]} * base[pixel][channel]) + reflection[pixel][channel];
          const double size = std::abs(double{a[channel]}) + std::abs(double{b[channel]}) + std::abs(double{light[channel]} * weight);
          const double gap = std::max(std::abs(seen - (double{light[channel]} * weight)) - 0x1p-25, 0.) / std::max(size, 1e-6);
          worst = std::max(worst, std::isfinite(seen) && std::isfinite(size) ? gap : HUGE_VAL);
        }
        return worst;
      };
      const size_t last = PICTURE_PIXELS + pixel;
      const Colour both = {double{matte[last][0]} + shine[last][0], double{matte[last][1]} + shine[last][1], double{matte[last][2]} + shine[last][2]};
      const double colour = apart(both, 1., matte[last], shine[last]);
      // Where no copy of the pick is known, NVIDIA's own path weighs at most this many times the pick's weight.
      // src: spec:rtxdi-lib@b67f61c:Include/Rtxdi/PT/Decorrelation.hlsli:122-131.
      const bool bounded = module.decorrelation.fireflyReplacementBiasReduction != 0 && copies[pixel][1] == 0;
      const double full = own[pixel].Weight();
      const double weight = (bounded ? std::min(double{module.decorrelation.fireflyReplacementMultiplyBound} * picked[pixel].Weight(), full) : full);
      const double path = apart(own[pixel].Target(), weight, {}, {});
      ++verdict->judged;
      verdict->used += (colour > 1e-3 && path <= 1e-3) ? 1 : 0;
      verdict->bounded += (colour > 1e-3 && path <= 1e-3 && weight < full * (1. - 1e-3)) ? 1 : 0;
      const bool off = !(std::min(colour, path) <= 1e-3);  // no number counts too
      verdict->off += off ? 1 : 0;
      if (off && verdict->off <= 20) {
        std::printf("     V-9: pixel %zu is off by %.2g of the colour, %.2g of its path; the colour's green %g + %g, the path's %g, shown %g x %g + %g\n", pixel, colour, path, double{matte[last][1]}, double{shine[last][1]},
                    double{own[pixel].Target()[1]} * weight, double{bounce[pixel][1]}, double{base[pixel][1]}, double{reflection[pixel][1]});
      }
      verdict->worst = std::max(verdict->worst, std::min(colour, path));
    }
    return true;
  }

  // V-6: whose colour the history is. ReSTCV turns a surface unlike the pixel's away, path and colour (TemporalReuse.cs.slang:51-57, :146), so
  // no history may be of one: worked out here from both frames' surfaces by RTXDI's thresholds, not read from the pass. `view`: a body that
  // leaves ground behind which no frame has seen; its own pixels are left out, their depth has moved with it. The control: RTXDI's tenth try, which asks neither normal nor depth.
  void LikeSurfaces(const View& view) {
    for (const bool control : {false, true}) {
      Form form = ColourForm(true, Setting::SHIPPED);
      form.time_defines = {"PT_RESTCV_TEST"};
      form.tenth_try = control;
      uint32_t number = 0;
      size_t used = 0;
      size_t unlike = 0;
      size_t without = 0;
      pairs_->before_neighbours = [&](Chain* chain) {
        if (number == 0) return true;
        const auto rows = PairTest::As<Row4>(gpu_->ReadBuffer(pairs_->restcv_rows_.Get(), uint64_t{PICTURE_PIXELS} * 64));
        const Seen now = Surfaces(picture_, *chain, false);
        const Seen last = Surfaces(picture_, *chain, true);
        const std::array<float, 2> box = view.at(number).box;
        for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
          if (!now.Valid(pixel) || Stage::OnBox(now.Position(pixel), box)) continue;
          const Row4& place = rows[(pixel * 4) + 2];
          if (place[3] != 1.f) {
            ++without;
            continue;
          }
          const size_t there = (static_cast<size_t>(place[1]) * PICTURE_WIDTH) + static_cast<size_t>(place[0]);
          const Row4& at = now.Position(pixel);
          bool edge = false;
          const bool alike = AlikePlaces(now.Normal(pixel), PixelOf(chain->Before(), {at[0], at[1], at[2]})[2], last.Normal(there), last.Position(there)[3], &edge);
          ++used;
          unlike += (alike || edge) ? 0 : 1;
        }
        return true;
      };
      const bool ran = stage_->Play(view, form, 0, 4, [&](uint32_t, Chain*) { ++number; return true; });
      pairs_->before_neighbours = nullptr;
      if (!ran) return Check(false, "V-6: the passes");
      Check(control ? (unlike > 0) : (unlike == 0 && used > 10'000 && without > 0),
            std::format("V-6{}: {} of {} histories are an unlike surface's; {} pixels have none", control ? " control, with RTXDI's tenth try" : "", unlike, used, without));
    }
    // What the helper sends for the words: the tenth try is off for the two that show a colour, else RTXDI's.
    size_t off = 0;
    for (const twattila::dlaa_helper::PtReuse& reuse : twattila::dlaa_helper::PT_REUSES) {
      const PtConstants constants = MakePtConstants({.width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .reconstructed = true, .reuse = reuse});
      const uint32_t expected = (reuse.word == "pair3tc" || reuse.word == "pair3tv") ? 0 : 1;
      off += (constants.restirPT.temporalResampling.enableFallbackSampling == expected) ? 0 : 1;
    }
    Check(off == 0, std::format("V-6: {} words of path reuse have the wrong tenth try", off));
  }

  // V-7: without a neighbours' pass the colour over time is what the pixel shows and what the next frame reads as last frame's. In the
  // setting without RTXDI's swap to the new path. The first control leaves last frame's slice as it was. With RTXDI's firefly test (which
  // runs without Ray Reconstruction) a pixel whose path it emptied shows and keeps nothing, as without partners; the second control shows it.
  // src: ReSTCV ReSTIRPTPass.cpp:821-824, TemporalReuse.cs.slang:387-401.
  void WithoutNeighbours(const View& view) {
    struct Case {
      std::string fault;
      bool firefly_test = false;
    };
    for (const Case& one : std::initializer_list<Case>{{""}, {"MUTANT_RESTCV_FAST_NOT_KEPT"}, {"", true}, {"MUTANT_RESTCV_EMPTIED_SPEAKS", true}}) {
      Form form = ColourForm(true, Setting::UNBIASED);
      form.fast = true;
      form.firefly_test = one.firefly_test;
      form.reconstructed = !one.firefly_test;
      if (!one.fault.empty()) {
        form.final_defines = {one.fault};
      }
      size_t lit = 0;
      size_t not_kept = 0;
      size_t emptied = 0;     // pixels whose colour lost its path
      size_t neighbours = 0;  // frames whose neighbours' pass ran
      Verdict shown;
      const bool ran = stage_->Play(view, form, 0, 4, [&](uint32_t, Chain* chain) {
        neighbours += twattila::dlaa_helper::PtPassesOf(chain->Constants().restirPT).spatial ? 1 : 0;
        const std::vector<Colour32> slices = Slices();
        const std::vector<Stored> paths = picture_->Reservoirs(chain->Constants().restirPT.bufferIndices.finalShadingInputBufferIndex);
        const std::vector<Row4> positions = picture_->Positions();
        const std::vector<Row4> bounce = picture_->Bounce();
        if (!chain->Pass(PairTest::UNITS, {"PAIR_COLOURS"})) return false;
        const auto base_colours = PairTest::As<Row4>(gpu_->ReadBuffer(pairs_->rows_.Get(), uint64_t{PICTURE_PIXELS} * 16));
        std::vector<Colour> expected(PICTURE_PIXELS);
        std::vector<Colour32> picture(PICTURE_PIXELS);
        std::vector<bool> asked(PICTURE_PIXELS);
        for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
          picture[pixel] = {bounce[pixel][0], bounce[pixel][1], bounce[pixel][2]};
          const Row4& base = base_colours[pixel];
          asked[pixel] = positions[pixel][3] > 0.f && base[0] > 0.f && base[1] > 0.f && base[2] > 0.f;
          const Colour32 right = (paths[pixel].M() > 0.f) ? slices[pixel] : Colour32{};
          for (size_t channel = 0; channel < 3 && asked[pixel]; ++channel) expected[pixel][channel] = double{right[channel]} / base[channel];
          if (Scalar(slices[pixel]) == 0.) continue;
          ++lit;
          emptied += (paths[pixel].M() > 0.f) ? 0 : 1;
          not_kept += (slices[PICTURE_PIXELS + pixel] != right) ? 1 : 0;
        }
        Compare(expected, picture.data(), asked, &shown);
        return true;
      });
      if (!ran) return Check(false, "V-7: the passes");
      const bool ran_right = neighbours == 0 && lit > (one.firefly_test ? size_t{1000} : size_t{10'000}) && shown.judged > 10'000 && (one.firefly_test ? emptied > 1000 : emptied == 0);
      const bool speaks = one.fault == "MUTANT_RESTCV_EMPTIED_SPEAKS";
      const bool stays = one.fault == "MUTANT_RESTCV_FAST_NOT_KEPT";
      Check(ran_right && (speaks ? shown.off * 100 >= shown.judged : shown.off == 0) && (speaks || (stays ? not_kept * 2 > lit : not_kept == 0)),
            std::format("V-7 without neighbours{}{}: {} of {} lit colours are not kept for the next frame, {} of {} pixels do not show theirs within 1e-4 (worst {:.2g}); {} lost their path",
                        one.firefly_test ? ", with the firefly test" : "", one.fault.empty() ? "" : " control " + one.fault, not_kept, lit, shown.off, shown.judged, shown.worst, emptied));
    }
  }

  // The colour after the pass over time. `here`: last frame's kept path in this pixel x its density change; `there`: the new path in
  // last frame's surface, likewise. The authors' loop over the two paths, its sums a path each.
  // src: ReSTCV TemporalReuse.cs.slang:158-203 (the weights), :243-275 (a path's part), :285-318 (the sum and the counts), with
  // Shift.slang:603-609 and PathReservoir.slang:362-366. p_self / p_sum there is over the density change; here both are times it.
  // `asked`: the kept path in last frame's surface as today's scene lights it x the same density change, for its weight alone (RTXDI
  // PT/TemporalResampling.hlsli:346-359); what is taken from last frame's colour stays the value it was kept with. `last_count`: the kept
  // path's count after RTXDI's cut by copies, for the shares; `colour_count`: last frame's colour's, cut to the history's length alone (:151).
  // `shares`: of the four lights a path brings, for one part of the colour; the weights are the whole light's.
  struct PathShares {
    double own_here = 1.;
    double own_there = 1.;
    double last_there = 1.;
    double last_here = 1.;
  };
  static Colour OverTime(const Stored& own, const Stored& last, double last_count, double colour_count, const Colour32& own_colour, const Colour32& last_colour, const Row4& here, const Row4& there, const Row4* asked, const PathShares& shares) {
    const double own_count = own.M();
    Colour sum = {};
    for (const bool of_own : {true, false}) {
      double p_self = 0.;
      double p_sum = 0.;
      double p_there = 0.;
      bool possible = false;
      if (of_own) {
        possible = own.Weight() > 0.f;
        if (possible) {
          p_self = Scalar(own.Target()) * own_count;
          p_there = Scalar(there);
          p_sum = p_self + (p_there * last_count);
        }
      } else {
        const double w = Scalar(here) * last_count * last.Weight();
        possible = !(std::isnan(w) || w == 0.);
        if (possible) {
          p_self = (asked != nullptr ? Scalar(*asked) : Scalar(last.Target())) * last_count;
          p_sum = (Scalar(here) * own_count) + p_self;
          possible = p_self > 0.;
        }
      }
      const double mis = (p_sum == 0.) ? 0. : p_self / p_sum;
      Colour part = {};
      for (size_t channel = 0; channel < 3; ++channel) {
        if (of_own) {
          const double weight2 = (p_there == 0.) ? 0. : mis;
          const double contribution = possible ? double{there[channel]} * shares.own_there : 0.;
          part[channel] = (own_count * own_colour[channel]) + (colour_count * own.Weight() * ((-weight2 * contribution) + (mis * own.Target()[channel] * shares.own_here)));
        } else {
          const double weight1 = possible ? mis : 1.;
          part[channel] = colour_count * (last_colour[channel] + (last.Weight() * ((-weight1 * last.Target()[channel] * shares.last_there) + (mis * (possible ? double{here[channel]} * shares.last_here : 0.)))));
        }
      }
      Add(&sum, part);
    }
    return Times(sum, 1. / (own_count + colour_count));
  }

  // The colour after the neighbours' pass from the paths and colours before it, the slots and the surfaces' base colours.
  // src: ReSTCV SpatialReuse.cs.slang:356-357, :396-443, :476-479, :499-507, :515, :562-566, with Shift.slang:603-609 and
  // PathReservoir.slang:365. neighbourWeight there is over the density change; here both of its terms are times it.
  bool JudgeNeighbours(Chain* chain, const Form& form, Verdict* verdict, Verdict* verdict_of_parts) {
    if (!chain->Pass(PairTest::UNITS, {"PAIR_NUMBERS"})) return false;
    const auto numbers = PairTest::As<std::array<uint32_t, 4>>(gpu_->ReadBuffer(pairs_->rows_.Get(), uint64_t{PICTURE_PIXELS} * 32));
    Parts parts;
    if (pairs_->shine_ && !ReadParts(chain, {"PAIR_PARTS"}, &parts)) return false;
    if (!chain->Pass(PairTest::UNITS, {"PAIR_RATES"})) return false;
    const auto albedo = PairTest::As<Row4>(gpu_->ReadBuffer(pairs_->rows_.Get(), uint64_t{PICTURE_PIXELS} * 16));
    const auto slots = pairs_->Slots(3);
    const auto words = PairTest::As<std::array<uint32_t, 2>>(gpu_->ReadBuffer(pairs_->words_.Get(), uint64_t{pairs_->slice_} * 8));
    const RTXDI_PTBufferIndices indices = chain->Constants().restirPT.bufferIndices;
    const std::vector<Stored> paths = picture_->Reservoirs(indices.spatialResamplingInputBufferIndex);
    const double central_importance = std::bit_cast<float>(indices.pad2);
    // With the shine the same lines three times: the whole colour, the matte part, the shine.
    const size_t looks = pairs_->shine_ ? 3 : 1;
    std::array<std::vector<Colour32>, 3> slices;
    for (size_t look = 0; look < looks; ++look) slices[look] = Slices(static_cast<Look>(look));
    const std::vector<uint32_t>& pattern = pairs_->patterns_.at(PairTest::SetOf(form));
    std::array<std::vector<Colour>, 3> expected;
    expected.fill(std::vector<Colour>(PICTURE_PIXELS));
    std::vector<bool> asked(PICTURE_PIXELS);
    for (uint32_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      asked[pixel] = numbers[(pixel * 2) + 1][1] != 0;
      if (!asked[pixel]) continue;
      constexpr double NEIGHBOURS = 3.;
      const Stored& central = paths[pixel];
      std::array<Colour, 3> sum = {};
      int valid = 0;
      for (uint32_t index = 0; index < 3; ++index) {
        if ((words[PairTest::PlaceOf(pixel)][0] & (1u << index)) == 0) continue;
        const std::array<int, 2> at = pairs_->PartnerOf(numbers[(pixel * 2) + 1][0], pixel, index, pattern);
        const uint32_t partner = (static_cast<uint32_t>(at[1]) * PICTURE_WIDTH) + static_cast<uint32_t>(at[0]);
        const Stored& neighbour = paths[partner];
        const PairSlot& here = slots[(PairTest::PlaceOf(pixel) * 3) + index];
        const PairSlot& there = slots[(PairTest::PlaceOf(partner) * 3) + index];
        if (!(neighbour.M() > 0.f)) {  // emptied by RTXDI's firefly test, which the authors do not have: no say, as in the pick
          ++verdict->emptied;
          continue;
        }
        ++valid;
        const double prefix = Scalar(there.target) * there.jacobian;
        double local_canonical = 1.;
        if (prefix > 0.) {
          local_canonical = 1. - (prefix * neighbour.M() / ((prefix * neighbour.M()) + (central.M() * Scalar(central.Target()) / NEIGHBOURS)));
        }
        const double w = Scalar(here.target) * here.jacobian * neighbour.M() * neighbour.Weight();
        const bool possible = !(std::isnan(w) || w == 0.);
        double neighbour_weight = 0.;
        if (possible) {
          const double asked_there = Scalar(neighbour.Target()) * neighbour.M();
          neighbour_weight = asked_there / (asked_there + (Scalar(here.target) * here.jacobian * central.M() / NEIGHBOURS));
          if (!std::isfinite(neighbour_weight)) {
            neighbour_weight = 0.;
          }
        }
        const double weight1 = possible ? neighbour_weight : 1.;
        const double weight2 = (prefix > 0.) ? local_canonical : 0.;
        for (size_t look = 0; look < looks; ++look) {
          const auto share = [&](double shine) { return Kept(static_cast<Look>(look), shine); };
          const double neighbour_there = pairs_->shine_ ? share(parts.Of(pixel, index, 0)) : 1.;
          const double central_there = pairs_->shine_ ? share(parts.Of(pixel, index, 1)) : 1.;
          const double neighbour_here = pairs_->shine_ ? share(parts.Of(pixel, index, 2)) : 1.;
          const double central_here = pairs_->shine_ ? share(parts.Own(pixel)) : 1.;
          Colour part = {};
          for (size_t channel = 0; channel < 3; ++channel) {
            double ratio = double{albedo[pixel][channel]} / albedo[partner][channel];
            ratio = std::min(std::isfinite(ratio) ? ratio : 1., 2.);
            const double control = (slices[look][partner][channel] - (weight1 * neighbour.Target()[channel] * neighbour_there * neighbour.Weight())
                                    - (weight2 * there.target[channel] * central_there * there.jacobian * central.Weight()))
                                   * ratio;
            part[channel] = control + (neighbour_weight * here.target[channel] * neighbour_here * here.jacobian * neighbour.Weight()) + (local_canonical * central.Target()[channel] * central_here * central.Weight());
          }
          Add(&sum[look], part);
        }
      }
      const double own_weight = (central.M() > 0.f) ? central_importance : 0.;
      for (size_t look = 0; look < looks; ++look) {
        Add(&sum[look], Times(slices[look][pixel], own_weight));
        expected[look][pixel] = Times(sum[look], (valid + own_weight > 0.) ? 1. / (valid + own_weight) : 0.);
      }
      verdict->used += (valid != 0) ? 1 : 0;
    }
    Compare(expected[0], slices[0].data() + PICTURE_PIXELS, asked, verdict);
    if (pairs_->shine_) {
      CompareParts({expected[1], expected[2]}, expected[0], parts, PICTURE_PIXELS, verdict_of_parts);
    }
    return true;
  }

  // V-2: the paths and their maps after 32 frames are the same bytes with the kept path, c's colour or ReSTCV's shown. Judged with the
  // sums of the passes that have its lines done one by one as written (STRICT_DEFINE), as S-2 (bodies.hpp): a product the colour uses as
  // well is not fused into a path's sum, which changes last bits. Printed: as the builds are, and with the new paths' pass alone so,
  // which tells the passes apart. The control: another start.
  void SamePaths(const View& view) {
    enum class Strict : uint8_t { NONE, NEW_PATHS, ALL };
    struct Kept {
      std::vector<Stored> first;   // the first frame's new paths, before anything is reused
      std::vector<uint8_t> bytes;  // all that is kept after the last frame
    };
    const auto keep = [&](Form form, uint32_t start, Strict strict) {
      Kept kept;
      const char* reuse = (strict == Strict::ALL) ? STRICT_DEFINE : "PT_PAIR_STRICT";
      form.defines = {reuse};
      form.time_defines = {reuse};
      if (strict != Strict::NONE) {
        form.initial_defines = {STRICT_DEFINE};
      }
      pairs_->before_time = [&](Chain* chain) {
        if (kept.first.empty()) {
          kept.first = picture_->Reservoirs(chain->Constants().restirPT.bufferIndices.initialPathTracerOutputBufferIndex);
        }
        return true;
      };
      const bool ran = stage_->Play(view, form, start, 32, [](uint32_t, Chain*) { return true; });
      pairs_->before_time = nullptr;
      if (!ran) return Kept{};
      const auto add = [&kept](const auto& values) {
        const auto* first = reinterpret_cast<const uint8_t*>(values.data());
        kept.bytes.insert(kept.bytes.end(), first, first + (values.size() * sizeof(values[0])));
      };
      for (const uint32_t slot : {0u, 1u, 2u}) add(picture_->Reservoirs(slot));
      add(picture_->SampleIds());
      add(picture_->DuplicationMap());
      for (const uint32_t set : {0u, 1u}) add(picture_->Smoothed(set));
      return kept;
    };
    const auto differ = [](const Kept& one, const Kept& other) {
      if (one.bytes.empty() || other.bytes.size() != one.bytes.size()) return ~size_t{0};
      size_t count = 0;
      for (size_t byte = 0; byte < one.bytes.size(); ++byte) count += (one.bytes[byte] != other.bytes[byte]) ? 1 : 0;
      return count;
    };
    // The first new paths: how many are not the same words, how many are another path, and how far the same ones' light is apart.
    const auto first_paths = [](const Kept& one, const Kept& other) {
      size_t words = 0;
      size_t others = 0;
      double worst = 0.;
      for (size_t pixel = 0; pixel < std::min(one.first.size(), other.first.size()); ++pixel) {
        const Stored& mine = one.first[pixel];
        const Stored& beside = other.first[pixel];
        if (mine.words == beside.words) continue;
        ++words;
        others += (mine.Seed() != beside.Seed() || mine.PathLength() != beside.PathLength() || mine.ReconnectionLength() != beside.ReconnectionLength() || mine.AtLight() != beside.AtLight()) ? 1 : 0;
        worst = std::max(worst, std::abs(double{mine.Luminance()} - beside.Luminance()) / std::max({mine.Luminance(), beside.Luminance(), 1e-9f}));
      }
      return std::format("in the first frame {} new paths differ in a word, {} are another path, their light at most {:.2g} apart", words, others, worst);
    };
    Form plain = ColourForm(false, Setting::SHIPPED);
    plain.colour = false;
    const Form restcv = ColourForm(true, Setting::SHIPPED);
    for (const Strict strict : {Strict::NONE, Strict::NEW_PATHS}) {
      const Kept one = keep(plain, 1, strict);
      const Kept other = keep(restcv, 1, strict);
      std::printf("     V-2 pair3tv, %s: %zu bytes differ; %s\n", (strict == Strict::NONE) ? "as the builds are" : "the new paths alone in strict order", differ(one, other), first_paths(one, other).c_str());
    }
    const Kept base = keep(plain, 1, Strict::ALL);
    for (const bool own : {false, true}) {
      const Kept other = keep(own ? restcv : ColourForm(false, Setting::SHIPPED), 1, Strict::ALL);
      const size_t bytes = differ(base, other);
      Check(bytes == 0, std::format("V-2 {}: in strict order {} of {} bytes of the paths and their maps differ from pair3t's without RTXDI's tenth try after 32 frames; {}", own ? "pair3tv" : "pair3tc", bytes, base.bytes.size(), first_paths(base, other)));
    }
    const size_t other = differ(base, keep(plain, 2, Strict::ALL));
    Check(other > 0 && other != ~size_t{0}, std::format("V-2 control: another start differs in {} bytes", other));
  }

  PairTest* pairs_;
  Gpu* gpu_;
  Picture* picture_;
  Stage* stage_;
};

}  // namespace tw_rt_pt
