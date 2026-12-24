/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The passes with neighbours in pairs (rt_pt_pair_shift.hlsl, rt_pt_pair_spatial.hlsl) in the spatial pass's place on the test
// picture, and their gates against rules worked out here: P-1 the partners, P-2 the moves and what they do to a path's density,
// P-3 the pick, C-1 and C-3 the light of all weighed paths (R-2560, R-2562). Each with a control that must miss it.

#pragma once

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <format>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "../tw_rt_pt/check.hpp"
#include "./views.hpp"

namespace tw_rt_pt {

// rt_pt_pair.hlsli PtPairSlot.
struct PairSlot {
  std::array<float, 3> target = {};
  float jacobian = 0.f;
  float partial_jacobian = 0.f;
};

class PairTest {
 public:
  static constexpr const char* UNITS = "..\\..\\..\\..\\test\\tw_rt_pt_reuse\\pair_units.hlsl";  // from the passes' folder

  // `patterns`: make_patterns.py's folder. `shine`: the frames have it (PT_LOBES), and slots and colours room for it.
  PairTest(Gpu* gpu, Picture* picture, Stage* stage, std::string repository, std::string include, const std::string& patterns, bool shine = false)
      : gpu_(gpu), picture_(picture), stage_(stage), repository_(std::move(repository)), include_(std::move(include)), shine_(shine),
        slice_(twattila::dlaa_helper::PtSizesOf(PICTURE_WIDTH, PICTURE_HEIGHT).slice_reservoirs) {
    for (const std::string set : {"pair1", "pair3", "pair1r", "pair3r"}) {
      FILE* file = std::fopen((patterns + "\\" + set + ".bin").c_str(), "rb");
      if (file == nullptr) continue;
      std::vector<uint32_t>& words = patterns_[set];
      words.resize(1u << 20);
      words.resize(std::fread(words.data(), 4, words.size(), file));
      std::fclose(file);
      const ComPtr<ID3D12Resource> upload = gpu_->Upload(words.data(), words.size() * 4);
      steps_[set] = gpu_->Writable(words.size() * 4);
      gpu_->List()->CopyBufferRegion(steps_[set].Get(), 0, upload.Get(), 0, words.size() * 4);
      gpu_->Execute();
    }
    const uint32_t slot_bytes = twattila::dlaa_helper::PT_PAIR_SLOT_BYTES[shine ? 1 : 0];
    const uint32_t colour_bytes = twattila::dlaa_helper::PT_RESTCV_BYTES[shine ? 1 : 0];
    slots_ = gpu_->Writable(uint64_t{slice_} * 3 * slot_bytes);
    words_ = gpu_->Writable(uint64_t{slice_} * 8);
    rows_ = gpu_->Writable(uint64_t{PICTURE_PIXELS} * 3 * 16);
    colour_ = gpu_->Writable(uint64_t{PICTURE_PIXELS} * 16);
    counts_ = gpu_->Writable(256);
    restcv_ = gpu_->Writable(uint64_t{PICTURE_PIXELS} * colour_bytes);
    restcv_rows_ = gpu_->Writable(uint64_t{PICTURE_PIXELS} * 64);
    picture_->added["pt_pair_slots"] = {.resource = slots_.Get(), .elements = slice_ * 3, .stride = slot_bytes};
    picture_->added["pt_pair_words"] = {.resource = words_.Get(), .elements = slice_, .stride = 8};
    picture_->added["pt_pair_colour"] = {.resource = colour_.Get(), .elements = PICTURE_PIXELS, .stride = 16};
    picture_->added["pt_restcv"] = {.resource = restcv_.Get(), .elements = PICTURE_PIXELS * colour_bytes / 12, .stride = 12};
    picture_->added["pt_restcv_rows"] = {.resource = restcv_rows_.Get(), .elements = PICTURE_PIXELS * 4, .stride = 16};
    picture_->added["pair_rows"] = {.resource = rows_.Get(), .elements = PICTURE_PIXELS * 3, .stride = 16};
    stage_->pairs = [this](Chain* chain, const Form& form, const std::function<bool(bool)>& box_as_before) { return Passes(chain, form, box_as_before); };
  }

  bool Ready() const { return steps_.size() == 4; }

  static std::string SetOf(const Form& form) { return std::format("pair{}{}", form.partners, form.near_reach ? "r" : ""); }
  static Form PairForm(uint32_t partners, bool near_reach, Setting setting) {
    Form form = {.name = std::format("pair{}{}", partners, near_reach ? "r" : ""), .setting = setting, .partners = partners, .near_reach = near_reach};
    return form;
  }

  // Chain::AllPasses with the pair's two passes in the spatial one's place.
  bool Passes(Chain* chain, const Form& form, const std::function<bool(bool)>& box_as_before) {
    const PtPasses passes = twattila::dlaa_helper::PtPassesOf(chain->Constants().restirPT);
    std::vector<std::string> time_defines = form.time_defines;
    if (form.restcv) {
      time_defines.emplace_back("PT_RESTCV");
    }
    if (before_time != nullptr && !before_time(chain)) return false;
    if (passes.temporal && !(form.over_time ? chain->Pass("rt_pt_pair_temporal.hlsl", time_defines) : chain->Reuse())) return false;
    if (before_neighbours != nullptr && !before_neighbours(chain)) return false;
    if (passes.spatial && !(Move(chain, form, box_as_before) && Pick(chain, form))) return false;
    return (!passes.duplication_map || chain->Pass("rt_pt_dupmap.hlsl", {})) && (!passes.smoothed_map || chain->Pass("rt_pt_dupmap_smooth.hlsl", {}));
  }

  // P-1: the partner's partner is the pixel, at three sizes over 64 frames; the transform's three switches are even.
  void Partners() {
    struct Size {
      uint32_t width;
      uint32_t height;
    };
    constexpr std::array<Size, 3> SIZES = {{{3840, 2160}, {1344, 756}, {251, 141}}};
    const auto off = [&](const std::string& set, const std::vector<std::string>& defines, const Size& size, uint32_t frames, uint32_t* pairs, uint32_t* past) {
      uint32_t wrong = 0;
      std::vector<std::string> all = {"PAIR_THERE_AND_BACK", std::format("PT_PARTNERS={}", set[4])};
      all.insert(all.end(), defines.begin(), defines.end());
      if (!Counts(all, set, {size.width, size.height, 500, 0}, frames, {(size.width + 7) / 8, (size.height + 7) / 8, 1})) return ~0u;
      const std::vector<uint32_t> counts = ReadCounts();
      wrong = counts[0];
      *pairs = counts[1];
      *past = counts[2];
      return wrong;
    };
    for (const std::string set : {"pair1", "pair3", "pair1r", "pair3r"}) {
      for (const Size& size : SIZES) {
        uint32_t pairs = 0;
        uint32_t past = 0;
        const uint32_t wrong = off(set, {}, size, 64, &pairs, &past);
        Check(wrong == 0 && pairs > 0, std::format("P-1 {} at {} x {}: {} of {} pairs do not point back ({:.1f} % of the partners lie past the edge)", set, size.width, size.height, wrong, pairs, 100. * past / (double{1.} * pairs + past)));
      }
    }
    for (const char* control : {"MUTANT_PAIR_FLIP_LAST", "PAIR_MIRRORED"}) {
      uint32_t pairs = 0;
      uint32_t past = 0;
      const uint32_t wrong = off("pair3", {control}, SIZES[1], 8, &pairs, &past);
      Check(wrong != ~0u && wrong > 100, std::format("P-1 control {}: {} of {} pairs do not point back", control, wrong, pairs));
    }
    for (const Size& size : SIZES) {
      if (!Counts({"PAIR_BITS"}, "pair1", {size.width, size.height, 1, 0}, 1, {64, 1, 1})) return Check(false, "P-1: the switches");
      const std::vector<uint32_t> counts = ReadCounts();
      bool even = true;
      for (size_t bit = 0; bit < 3; ++bit) even = even && counts[bit] >= 4096 * 0.47 && counts[bit] <= 4096 * 0.53;
      Check(even, std::format("P-1 at {} x {}: flips {:.1f} and {:.1f} %, transpose {:.1f} % of 4,096 frames", size.width, size.height, counts[0] / 40.96, counts[1] / 40.96, counts[2] / 40.96));
    }
  }

  // P-2 and P-3 on a play's frames 4, 8, ... 24: after the temporal pass, before the final one.
  void MovesAndPick(const View& view) {
    for (const Form& form : {PairForm(1, false, Setting::SHIPPED), PairForm(3, false, Setting::SHIPPED), PairForm(3, true, Setting::UNBIASED)}) {
      Moved moved;
      Moved next;
      Picked right, without_own, not_after;
      Densities densities;
      if (!stage_->Play(view, form, 0, 25, [](uint32_t, Chain*) { return true; }, [&](uint32_t number, Chain* chain) {
            if (number == 0 || number % 4 != 0) return true;
            const std::vector<std::string> partners = {std::format("PT_PARTNERS={}", form.partners)};
            return MoveBack(chain, form, {}, &moved) && MoveBack(chain, form, {"PAIR_NEXT_SLOT"}, &next) && JudgePick(chain, form, &right, &without_own, &not_after, &densities);
          })) {
        return Check(false, "P-2: the passes");
      }
      Check(moved.pairs > 10'000 && moved.lit > 1000 && moved.off * 10'000 <= moved.pairs,
            std::format("P-2 {}: {} of {} moves are not the partner's slot within 1e-5 ({} with light, {} bit for bit, worst {:.2g})", form.name, moved.off, moved.pairs, moved.lit, moved.same, moved.worst));
      Check(next.off * 5 > next.pairs, std::format("P-2 {} control: the slot after it differs at {} of {}", form.name, next.off, next.pairs));
      Check(densities.judged > 1000 && densities.off * 1000 <= densities.judged,
            std::format("P-2 {}: the density of {} of {} moves is not what the two solid angles give within 1 % (worst {:.2g})", form.name, densities.off, densities.judged, densities.worst));
      Check(densities.inverse * 5 > densities.judged && densities.one * 5 > densities.judged,
            std::format("P-2 {} control: its inverse is off at {}, none at all at {} of {}", form.name, densities.inverse, densities.one, densities.judged));
      Check(right.judged > 10'000 && right.off == 0 && right.edges * 1000 <= right.judged && right.neighbours > 1000,
            std::format("P-3 {}: {} of {} picks off the rule ({} took a partner's path, {} at a rule's edge)", form.name, right.off, right.judged, right.neighbours, right.edges));
      Check(without_own.off > 100, std::format("P-3 {} control: the sum without the own count: {} off", form.name, without_own.off));
      if (form.setting == Setting::SHIPPED) {
        Check(not_after.off > 100, std::format("P-3 {} control: took a neighbour although the own path came after it: {} off", form.name, not_after.off));
      }
    }
  }

  // C-1: the light of all weighed paths has the kept path's luminance x weight. C-3: nothing the reuse keeps changes with it.
  void Colour(const View& view, const View& steady) {
    for (const uint32_t partners : {1u, 3u}) {
      for (const bool control : {false, true}) {
        Form form = PairForm(partners, false, Setting::SHIPPED);
        form.colour = true;
        form.defines = {"PT_COLOUR_TEST"};
        if (control) {
          form.defines.emplace_back("MUTANT_COLOUR_WITHOUT_OWN");
        }
        size_t off = 0;
        size_t lit = 0;
        double worst = 0.;
        if (!stage_->Play(view, form, 1, 9, [](uint32_t, Chain*) { return true; }, [&](uint32_t, Chain*) {
              for (const Row4& row : As<Row4>(gpu_->ReadBuffer(colour_.Get(), uint64_t{PICTURE_PIXELS} * 16))) {
                const double apart = std::abs(Luminance(row) - row[3]) / std::max({Luminance(row), double{row[3]}, 1e-9});
                lit += (row[3] > 0.f) ? 1 : 0;
                off += (apart <= 1e-4) ? 0 : 1;  // a NaN counts
                worst = std::max(worst, apart);
              }
              return true;
            })) {
          return Check(false, "C-1: the passes");
        }
        const std::string text = std::format("C-1 pair{}{}: at {} of {} lit pixels the luminance is not the kept path's (worst {:.2g})", partners, control ? " control, without the own path" : "", off, lit, worst);
        Check(control ? off * 10 > lit : (off == 0 && lit > 10'000), text);
      }
      // The same arm twice (the control: the reading itself repeats), then with its colour as the builds are, printed: a product the
      // colour uses as well is not fused into the sum, so its last bit may differ. Judged: both with the pick's sums in strict order.
      // No second try: a play repeats byte for byte (R-2753), so a difference that comes and goes is a fault too, a missing barrier say.
      struct Build {
        bool colour;
        bool strict;
      };
      const auto keep = [&](const Build& build, std::vector<uint8_t>* bytes) {
        Form form = PairForm(partners, false, Setting::SHIPPED);
        form.colour = build.colour;
        if (build.strict) {
          form.defines = {"PT_PAIR_STRICT"};
        }
        if (!stage_->Play(steady, form, 1, 9, [](uint32_t, Chain*) { return true; })) return false;
        const auto add = [bytes](const auto& values) {
          const auto* first = reinterpret_cast<const uint8_t*>(values.data());
          bytes->insert(bytes->end(), first, first + (values.size() * sizeof(values[0])));
        };
        for (const uint32_t slot : {0u, 1u, 2u}) add(picture_->Reservoirs(slot));
        add(picture_->SampleIds());
        add(picture_->DuplicationMap());
        for (const uint32_t set : {0u, 1u}) add(picture_->Smoothed(set));
        return true;
      };
      const auto differ = [&](const Build& one, const Build& other) {
        std::array<std::vector<uint8_t>, 2> kept;
        if (!keep(one, &kept[0]) || !keep(other, &kept[1])) return ~size_t{0};
        size_t count = 0;
        for (size_t byte = 0; byte < kept[0].size(); ++byte) count += (kept[0][byte] != kept[1][byte]) ? 1 : 0;
        return count;
      };
      const size_t twice = differ({false, false}, {false, false});
      Check(twice == 0, std::format("C-3 pair{}: the same arm twice: {} bytes differ", partners, twice));
      const size_t built = differ({false, false}, {true, false});
      std::printf("     C-3 pair%u: with its colour, as the builds are: %zu bytes differ\n", partners, built);
      const size_t strict = differ({false, true}, {true, true});
      Check(strict == 0, std::format("C-3 pair{}: with its colour, the pick's sums in strict order: {} bytes of the paths and their maps differ", partners, strict));
      const size_t order = differ({false, false}, {false, true});
      Check(order > 0 && order != ~size_t{0}, std::format("C-3 pair{} control: the strict order itself is seen: {} bytes differ from the build as it is", partners, order));
    }
  }

  // On the way of a play's frame: before the pass over time, and between it and the neighbours' (restcv.hpp).
  std::function<bool(Chain*)> before_time;
  std::function<bool(Chain*)> before_neighbours;

 private:
  friend class RestcvTest;

  struct Moved {
    size_t pairs = 0, off = 0, same = 0, lit = 0;
    double worst = 0.;
  };
  struct Picked {
    size_t judged = 0, off = 0, edges = 0, neighbours = 0;
  };
  struct Densities {
    size_t judged = 0, off = 0, inverse = 0, one = 0;
    double worst = 0.;
  };

  template <typename T>
  static std::vector<T> As(const std::vector<uint8_t>& bytes) {
    std::vector<T> values(bytes.size() / sizeof(T));
    std::memcpy(values.data(), bytes.data(), values.size() * sizeof(T));
    return values;
  }

  // The slots of `partners` a pixel; with the shine each has its path's first segment behind it.
  std::vector<PairSlot> Slots(uint32_t partners) {
    const uint32_t bytes = twattila::dlaa_helper::PT_PAIR_SLOT_BYTES[shine_ ? 1 : 0];
    const std::vector<uint8_t> all = gpu_->ReadBuffer(slots_.Get(), uint64_t{slice_} * partners * bytes);
    std::vector<PairSlot> slots(all.size() / bytes);
    for (size_t slot = 0; slot < slots.size(); ++slot) std::memcpy(&slots[slot], all.data() + (slot * bytes), sizeof(PairSlot));
    return slots;
  }

  bool Move(Chain* chain, const Form& form, const std::function<bool(bool)>& box_as_before) {
    std::vector<std::string> defines = {std::format("PT_PARTNERS={}", form.partners)};
    defines.insert(defines.end(), form.move_defines.begin(), form.move_defines.end());
    TakeSet(SetOf(form));
    if (!form.move_in_last_scene) return chain->Pass("rt_pt_pair_shift.hlsl", defines);
    return box_as_before(true) && chain->Pass("rt_pt_pair_shift.hlsl", defines) && box_as_before(false);
  }
  static std::vector<std::string> PickDefines(const Form& form) {
    std::vector<std::string> defines = {std::format("PT_PARTNERS={}", form.partners)};
    if (form.colour) {
      defines.emplace_back("PT_COLOUR");
    }
    if (form.restcv) {
      defines.emplace_back("PT_RESTCV");
    }
    defines.insert(defines.end(), form.defines.begin(), form.defines.end());
    return defines;
  }
  bool Pick(Chain* chain, const Form& form) { return chain->Pass("rt_pt_pair_spatial.hlsl", PickDefines(form)); }

  void TakeSet(const std::string& set) { picture_->added["pt_pair_steps"] = {.resource = steps_[set].Get(), .elements = static_cast<UINT>(patterns_[set].size())}; }

  // pair_units.hlsl's counting units, which take their picture's size from their own constants, summed over `frames`.
  bool Counts(const std::vector<std::string>& defines, const std::string& set, std::array<uint32_t, 4> units, uint32_t frames, const std::vector<UINT>& groups) {
    std::vector<std::string> all = {"UNIFIED_PT", "PATH_REGIR"};
    all.insert(all.end(), defines.begin(), defines.end());
    std::string name;
    for (const std::string& define : all) name += define + " ";
    auto kernel = kernels_.find(name);
    if (kernel == kernels_.end()) {
      Kernel compiled;
      if (!gpu_->Compile(repository_ + "\\test\\tw_rt_pt_reuse\\pair_units.hlsl", include_, all, &compiled)) return false;
      kernel = kernels_.emplace(name, std::move(compiled)).first;
    }
    counts_ = gpu_->Writable(256);
    const std::map<std::string, Bound> bound = {{"pair_counts", {.resource = counts_.Get(), .elements = 3, .stride = 4}},
                                                {"pt_pair_steps", {.resource = steps_[set].Get(), .elements = static_cast<UINT>(patterns_[set].size())}}};
    for (uint32_t frame = 0; frame < frames; ++frame, ++units[2]) {
      if (!gpu_->Run(kernel->second, bound, {{"PairUnits", BytesOf(units)}}, groups)) return false;
    }
    return true;
  }
  std::vector<uint32_t> ReadCounts() { return As<uint32_t>(gpu_->ReadBuffer(counts_.Get(), 12)); }

  bool MoveBack(Chain* chain, const Form& form, std::vector<std::string> defines, Moved* moved) {
    defines.insert(defines.begin(), {"PAIR_MOVE_BACK", std::format("PT_PARTNERS={}", form.partners)});
    if (!chain->Pass(UNITS, defines)) return false;
    for (const std::array<uint32_t, 4>& row : As<std::array<uint32_t, 4>>(gpu_->ReadBuffer(rows_.Get(), uint64_t{PICTURE_PIXELS} * form.partners * 16))) {
      if (row[0] == 0) continue;
      const double apart = std::bit_cast<float>(row[1]);
      ++moved->pairs;
      moved->off += (apart <= 1e-5) ? 0 : 1;
      moved->same += row[2];
      moved->lit += row[3];
      moved->worst = std::max(moved->worst, apart);
    }
    return true;
  }

  // The partner of a pixel by Falcor's rule, from the same picture and the frame's 32 random bits.
  // src: PairedNeighborTransform.slang:42-112.
  std::array<int, 2> PartnerOf(uint32_t random, uint32_t pixel, uint32_t index, const std::vector<uint32_t>& pattern) const {
    const uint32_t size = pattern[4 + index];
    uint32_t x = ((pixel % PICTURE_WIDTH) + ((random & 0x7FFFu) % PICTURE_WIDTH)) % size;
    uint32_t y = ((pixel / PICTURE_WIDTH) + (((random >> 15) & 0x3FFFu) % PICTURE_HEIGHT)) % size;
    const bool flip_x = ((random >> 29) & 1u) != 0;
    const bool flip_y = ((random >> 30) & 1u) != 0;
    const bool transpose = (random >> 31) != 0;
    if (flip_x) {
      x = size - 1 - x;
    }
    if (flip_y) {
      y = size - 1 - y;
    }
    if (transpose) {
      std::swap(x, y);
    }
    const uint32_t number = pattern[index] + (y * size) + x;
    const uint32_t packed = (pattern[8 + (number / 2)] >> ((number % 2) * 16)) & 0xFFFFu;
    int step_x = static_cast<int>(packed & 255u) - 128;
    int step_y = static_cast<int>(packed >> 8) - 128;
    if (transpose) {
      std::swap(step_x, step_y);
    }
    if (flip_x) {
      step_x = -step_x;
    }
    if (flip_y) {
      step_y = -step_y;
    }
    return {static_cast<int>(pixel % PICTURE_WIDTH) + step_x, static_cast<int>(pixel / PICTURE_WIDTH) + step_y};
  }
  // src: spec:rtxdi-lib@b67f61c:Include/Rtxdi/Utils/ReservoirAddressing.hlsli:34-47.
  static uint32_t PlaceOf(uint32_t pixel) {
    constexpr uint32_t BLOCK = RTXDI_RESERVOIR_BLOCK_SIZE;
    const uint32_t x = pixel % PICTURE_WIDTH;
    const uint32_t y = pixel / PICTURE_WIDTH;
    return (y / BLOCK * ((PICTURE_WIDTH + BLOCK - 1) / BLOCK * BLOCK * BLOCK)) + (x / BLOCK * BLOCK * BLOCK) + (y % BLOCK * BLOCK) + (x % BLOCK);
  }

  // A path that joins at its first hit, moved from the surface point `there` to `here`: its density changes by the solid angle the
  // hit's surface fills from here over the one it filled from there, and the moved path keeps the inverse of the first.
  // src: Falcor's Shift.slang:222-223, :382-392; RTXDI-Library Include/Rtxdi/PT/HybridShift.hlsli:80-111.
  static void JudgeDensity(const Stored& path, const PairSlot& slot, const Row4& here, const Row4& there, Densities* densities) {
    if (!(slot.jacobian > 0.f) || path.ReconnectionLength() != 2 || path.AtLight()) return;
    const std::array<uint32_t, 3> packed = {path.words[4] & 0xFFFFu, path.words[4] >> 16, path.words[5] & 0xFFFFu};
    std::array<double, 3> normal;
    for (size_t axis = 0; axis < 3; ++axis) normal[axis] = (static_cast<double>(packed[axis]) - 32767.) / 32767.;
    const auto filled = [&](const Row4& from) {
      double square = 0.;
      double along = 0.;
      double length = 0.;
      for (size_t axis = 0; axis < 3; ++axis) {
        const double step = double{from[axis]} - std::bit_cast<float>(path.words[axis]);
        square += step * step;
        along += step * normal[axis];
        length += normal[axis] * normal[axis];
      }
      const double cosine = along / std::sqrt(square * length);
      return cosine > 0.02 ? cosine / square : 0.;  // flatter: the stored normal's 16 bits are too few
    };
    const double now = filled(here);
    const double before = filled(there);
    if (!(now > 0.) || !(before > 0.)) return;
    const double jacobian = now / before;
    const double apart = std::max(std::abs((slot.jacobian / jacobian) - 1.), std::abs((slot.partial_jacobian * now) - 1.));
    ++densities->judged;
    densities->off += (apart <= 0.01) ? 0 : 1;
    densities->inverse += (std::abs((slot.jacobian * jacobian) - 1.) <= 0.01) ? 0 : 1;
    densities->one += (std::abs(jacobian - 1.) <= 0.01) ? 0 : 1;
    densities->worst = std::max(densities->worst, apart);
  }

  // The pick once more, in double precision, from what the pass read: the paths before it, the slots, the words and the pass's
  // own random numbers. Which path is kept, its weight, count and age.
  bool JudgePick(Chain* chain, const Form& form, Picked* right, Picked* without_own, Picked* not_after, Densities* densities) {
    if (!chain->Pass(UNITS, {"PAIR_NUMBERS"})) return false;
    const auto numbers = As<std::array<uint32_t, 4>>(gpu_->ReadBuffer(rows_.Get(), uint64_t{PICTURE_PIXELS} * 32));
    const auto slots = Slots(form.partners);
    const auto words = As<std::array<uint32_t, 2>>(gpu_->ReadBuffer(words_.Get(), uint64_t{slice_} * 8));
    const RTXDI_PTParameters parameters = chain->Constants().restirPT;
    const std::vector<Stored> before = picture_->Reservoirs(parameters.bufferIndices.spatialResamplingInputBufferIndex);
    const std::vector<Stored> after = picture_->Reservoirs(parameters.bufferIndices.spatialResamplingOutputBufferIndex);
    const std::vector<Row4> positions = picture_->Positions();
    // The duplication map's input as it ships. src: RTXDI-Library Include/Rtxdi/PT/DuplicationMap.hlsli:34-37.
    const std::vector<uint32_t> sample_ids = (form.setting == Setting::SHIPPED) ? picture_->SampleIds() : std::vector<uint32_t>{};
    const std::vector<uint32_t>& pattern = patterns_.at(SetOf(form));
    const auto luminance = [](const auto& colour) { return (double{colour[0]} * 0.2126f) + (double{colour[1]} * 0.7152f) + (double{colour[2]} * 0.0722f); };
    const auto finite = [](double value) { return std::isfinite(value) ? value : 0.; };
    for (uint32_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      if (numbers[(pixel * 2) + 1][1] == 0) continue;
      const Stored& own = before[pixel];
      const Stored& kept = after[pixel];
      for (Picked* rule : {right, without_own, not_after}) {
        double sum = own.M();
        std::vector<uint32_t> partners;
        for (uint32_t index = 0; index < form.partners; ++index) {
          if ((words[PlaceOf(pixel)][0] & (1u << index)) == 0) continue;
          const std::array<int, 2> at = PartnerOf(numbers[(pixel * 2) + 1][0], pixel, index, pattern);
          partners.push_back((static_cast<uint32_t>(at[1]) * PICTURE_WIDTH) + static_cast<uint32_t>(at[0]));
          sum += before[partners.back()].M();
          if (rule == right) {
            JudgeDensity(before[partners.back()], slots[(PlaceOf(pixel) * form.partners) + index], positions[pixel], positions[partners.back()], densities);
          }
        }
        if (rule == without_own) {
          sum -= own.M();
        }
        const double others = sum - own.M();
        double own_share = own.M() / sum;
        double total = 0.;
        int chosen = -2;  // none; -1 the own path, else the partner's number
        bool took = false;
        bool edge = false;
        std::array<float, 3> chosen_target = {};
        float chosen_partial = 0.f;
        size_t number = 0;
        const auto offer = [&](double weight, int who, const std::array<float, 3>& target, float partial) {
          const double random = std::bit_cast<float>(numbers[pixel * 2][number++]);
          weight = finite(weight);
          total += weight;
          edge = edge || (weight > 0. && std::abs((random * total) - weight) <= 1e-5 * total);
          if (!(random * total < weight)) return;
          chosen = who;
          chosen_target = target;
          chosen_partial = partial;
          took = who >= 0 || (rule == not_after && took);
        };
        size_t counted = 0;
        for (uint32_t index = 0; index < form.partners; ++index) {
          if ((words[PlaceOf(pixel)][0] & (1u << index)) == 0) continue;
          const uint32_t partner = partners[counted++];
          const Stored& other = before[partner];
          const PairSlot& here = slots[(PlaceOf(pixel) * form.partners) + index];
          const PairSlot& there = slots[(PlaceOf(partner) * form.partners) + index];
          const double own_there = luminance(there.target) * there.jacobian;
          const double other_here = luminance(here.target) * here.jacobian;
          own_share += other.M() / sum * ((own_there > 0.) ? 1. - (own_there * others / ((own_there * others) + (luminance(own.Target()) * own.M()))) : 1.);
          const double other_target = luminance(other.Target()) * others;
          const double share = other.M() / sum * other_target / (other_target + (other_here * own.M()));
          offer(luminance(here.target) * other.Weight() * here.jacobian * share, static_cast<int>(partner), here.target, here.partial_jacobian);
        }
        const Row4 own_target = own.Target();
        offer(luminance(own_target) * own.Weight() * own_share, -1, {own_target[0], own_target[1], own_target[2]}, 0.f);
        ++rule->judged;
        if (edge) {
          ++rule->edges;
          continue;
        }
        const double weight = (chosen == -2 || !(luminance(chosen_target) > 0.)) ? 0. : total / luminance(chosen_target);
        const Row4 target = kept.Target();
        const uint32_t age = (took && parameters.temporalResampling.enableAgeBasedRejection == 0) ? 0u : (chosen == -1 ? own.Age() : (chosen >= 0 ? before[static_cast<size_t>(chosen)].Age() : 0u));
        const bool same = target[0] == chosen_target[0] && target[1] == chosen_target[1] && target[2] == chosen_target[2] && (chosen == -2 || kept.Seed() == (chosen == -1 ? own.Seed() : before[static_cast<size_t>(chosen)].Seed()))
                          && std::abs(kept.Weight() - weight) <= 1e-4 * std::max(weight, 1e-30) && kept.Age() == age && kept.M() == static_cast<float>((rule == without_own) ? sum + own.M() : sum);
        // The path itself: every word of its source's, but the weight, the partial Jacobian (the move's own) and what the pass counts.
        bool whole = true;
        if (chosen != -2) {
          std::array<uint32_t, 16> source;
          std::array<uint32_t, 16> stored;
          std::memcpy(source.data(), (chosen == -1) ? &own : &before[static_cast<size_t>(chosen)], sizeof(source));
          std::memcpy(stored.data(), &kept, sizeof(stored));
          for (const size_t word : {0u, 1u, 2u, 4u, 7u, 8u, 9u, 10u}) {
            whole = whole && source[word] == stored[word];
          }
          whole = whole && (source[5] & 0xFFFFu) == (stored[5] & 0xFFFFu) && (source[11] >> 8) == (stored[11] >> 8)
                  && stored[6] == ((chosen == -1) ? source[6] : std::bit_cast<uint32_t>(chosen_partial));
        }
        whole = whole && (sample_ids.empty() || sample_ids[pixel] == (kept.Weight() == 0.f ? 0u : kept.Seed()));
        rule->off += (same && whole) ? 0 : 1;
        rule->neighbours += (chosen >= 0) ? 1 : 0;
      }
    }
    return true;
  }

  Gpu* gpu_;
  Picture* picture_;
  Stage* stage_;
  std::string repository_;
  std::string include_;
  bool shine_;
  uint32_t slice_;
  std::map<std::string, std::vector<uint32_t>> patterns_;
  std::map<std::string, ComPtr<ID3D12Resource>> steps_;
  std::map<std::string, Kernel> kernels_;
  ComPtr<ID3D12Resource> slots_, words_, rows_, colour_, counts_, restcv_, restcv_rows_;
};

}  // namespace tw_rt_pt
