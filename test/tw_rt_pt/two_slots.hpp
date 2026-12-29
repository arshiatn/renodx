/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The reservoirs' third slot (the initial samples the final shading may show instead of a kept one) without Ray Reconstruction
// (R-3614): the host's constants write and read it no more, and the picture is byte for byte the one NVIDIA's factor 0.4 with the mode
// None gives, where the slot is written every frame and never read. With Ray Reconstruction it is written. The helper's own memory
// (EnsurePt) by its text: made again with the other count of slots, and that frame without a history.

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "./check.hpp"
#include "./gpu.hpp"
#include "./picture.hpp"
#include "./temporal.hpp"

namespace tw_rt_pt {

// Whether EnsurePt's text holds every line of the rule; `helper` with one space wherever it has some.
inline bool SlotsFollowTheNeed(const std::string& helper) {
  const size_t first = helper.find("bool EnsurePt(");
  const size_t last = helper.find("WritePtViews(); return made; }", first);
  if (first == std::string::npos || last == std::string::npos) return false;
  size_t at = first;
  for (const std::string line : {"if (passes.preserved) { pt_preserved_frame_ = frame; }",
                                 "const bool preserved = passes.preserved || (sized && pt_preserved_ && pt_preserved_frame_ + HISTORY_FRAMES >= frame);",
                                 "const PtSizes sizes = PtSizesOf(width, height, preserved);",
                                 "const bool stands = sized && pt_preserved_ == preserved && ",
                                 "if (!WaitFor(own_value_)) return false;",
                                 "} else if (pt_preserved_ != preserved) { pt_reservoirs_.Reset(); pt_frame_ = UINT32_MAX; }",
                                 "return buffer(std::addressof(pt_reservoirs_), sizes.reservoir_bytes)",
                                 "pt_preserved_ = preserved;"}) {
    at = helper.find(line, at);
    if (at == std::string::npos || at > last) return false;
  }
  return true;
}

inline void CheckSlotsHost(const std::string& repository) {
  std::ifstream file(repository + "\\src\\games\\twattila\\dlaa_helper\\rt_d3d12.hpp", std::ios::binary);
  std::string helper;
  for (const char letter : std::string{std::istreambuf_iterator<char>(file), {}}) {
    const bool space = letter == ' ' || letter == '\n' || letter == '\r';
    if (space && !helper.empty() && helper.back() == ' ') continue;
    helper += space ? ' ' : letter;
  }
  Check(SlotsFollowTheNeed(helper), "R-3614: the helper makes ReSTIR PT's reservoirs again with the other count of slots, and that frame without a history");
  const std::array<std::pair<std::string, std::string>, 5> faults = {{{"const bool stands = sized && pt_preserved_ == preserved && ", "const bool stands = sized && "},
                                                                      {"{ pt_reservoirs_.Reset(); pt_frame_ = UINT32_MAX; }", "{ pt_reservoirs_.Reset(); }"},
                                                                      {"} else if (pt_preserved_ != preserved) { pt_reservoirs_.Reset();", "} else if (pt_preserved_ != preserved) {"},
                                                                      {"PtSizesOf(width, height, preserved)", "PtSizesOf(width, height)"},
                                                                      {"passes.preserved || (sized && pt_preserved_ && pt_preserved_frame_ + HISTORY_FRAMES >= frame)", "passes.preserved"}}};
  for (const auto& [from, to] : faults) {
    std::string planted = helper;
    const size_t at = planted.find(from);
    if (at != std::string::npos) {
      planted.replace(at, from.size(), to);
    }
    Check(at != std::string::npos && !SlotsFollowTheNeed(planted), std::format("R-3614 control: seen where the helper has \"{}\"", to));
  }
}

class TwoSlotsTest {
 public:
  explicit TwoSlotsTest(Picture* picture) : picture_(picture) {}

  void Run() {
    if (!picture_->Create()) return Check(false, "R-3614: the picture's scene");
    for (const bool lean : {true, false}) {
      const char* const kind = lean ? "Temporal" : "TemporalAndSpatial";
      Shown host;
      Shown before;
      Shown swapped;
      Shown reconstructed;
      if (!Play(lean, false, nullptr, &host)
          || !Play(lean, false, [](PtConstants* constants) { constants->restirPT.decorrelation.decorrelationFactor = 0.4f; }, &before)
          || !Play(lean, false, [](PtConstants* constants) { constants->restirPT.bufferIndices.finalShadingInputBufferIndex ^= 1u; }, &swapped)
          || !Play(lean, true, nullptr, &reconstructed)) {
        return Check(false, std::format("R-3614 {}: the passes", kind));
      }
      Check(host.bytes == before.bytes && host.lit >= 10000 && host.reused >= 1000,
            std::format("R-3614 {}: without Ray Reconstruction {} frames' light and paths are byte for byte those with NVIDIA's factor 0.4 ({} lit pixels, {} with a history in the last)", kind, FRAMES,
                        host.lit, host.reused));
      Check(host.third_kept, std::format("R-3614 {}: without Ray Reconstruction no pass writes the third slot", kind));
      Check(!before.third_kept, std::format("R-3614 {} control: with the factor 0.4 the third slot is written", kind));
      Check(swapped.bytes != host.bytes, std::format("R-3614 {} control: with the reuse passes' slots swapped for the final shading the picture is another", kind));
      Check(!reconstructed.third_kept, std::format("R-3614 {}: with Ray Reconstruction the third slot is written", kind));
    }
  }

 private:
  static constexpr uint32_t FRAMES = 6;
  static constexpr uint32_t MARKER = 0xA5C3F00Du;

  struct Shown {
    std::vector<uint8_t> bytes;  // of every frame: the shown slot's paths, the light, the shine
    size_t lit = 0;              // pixels of the last frame
    size_t reused = 0;
    bool third_kept = false;
  };

  // A camera that stands, then walks and turns.
  bool Play(bool lean, bool reconstructed, const std::function<void(PtConstants*)>& change, Shown* shown) {
    Chain chain(picture_);
    chain.frame.lean = lean;
    chain.frame.reconstructed = reconstructed;
    chain.change = change;
    chain.Restart(900);
    Stored marked;
    marked.words.fill(MARKER);
    const std::vector<Stored> marks(PICTURE_PIXELS, marked);
    const std::vector<Stored> none(PICTURE_PIXELS);
    if (!picture_->SetReservoirs(0, none) || !picture_->SetReservoirs(1, none) || !picture_->SetReservoirs(2, marks)
        || !picture_->SetSmoothed(0, std::vector<float>(PICTURE_PIXELS)) || !picture_->SetSmoothed(1, std::vector<float>(PICTURE_PIXELS))) {
      return false;
    }
    for (uint32_t frame = 0; frame < FRAMES; ++frame) {
      const double walked = (frame < 2) ? 0. : 0.2 * (frame - 1);
      if (!chain.WholeFrame(PictureCameraAt({-2. + walked, 3.1, -9. + walked}, 0.15 + (0.02 * walked), -0.12))) return false;
      const std::vector<Stored> paths = picture_->Reservoirs(chain.Constants().restirPT.bufferIndices.finalShadingInputBufferIndex);
      const std::vector<Row4> light = picture_->Bounce();
      Keep(paths, shown);
      Keep(light, shown);
      Keep(picture_->Reflection(), shown);
      if (frame + 1 < FRAMES) continue;
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        shown->lit += (light[pixel][0] > 0.f) ? 1 : 0;
        shown->reused += (paths[pixel].M() > 1.f) ? 1 : 0;
      }
    }
    const std::vector<Stored> third = picture_->Reservoirs(2);
    shown->third_kept = std::memcmp(third.data(), marks.data(), marks.size() * sizeof(Stored)) == 0;
    return true;
  }
  template <typename T>
  static void Keep(const std::vector<T>& values, Shown* shown) {
    const auto* const first = reinterpret_cast<const uint8_t*>(values.data());
    shown->bytes.insert(shown->bytes.end(), first, first + (values.size() * sizeof(T)));
  }

  Picture* picture_;
};

}  // namespace tw_rt_pt
