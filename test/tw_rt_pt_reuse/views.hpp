/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The views the path reuse arms are judged on (R-2560 and its neighbours), over the ReSTIR PT module's test picture: where the
// camera, the box and the lamps are in each frame of a play, the plays themselves by form and random start, their truths
// (NVIDIA's arm without reuse, summed on the card by rt_pt_truth.hlsl), and the pictures and the list of plays that
// reuse_judge.py reads.

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <format>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "../tw_rt_pt/temporal.hpp"

namespace tw_rt_pt {

constexpr uint32_t TRUTH_FRAMES = 4096;

inline double Luminance(const Row4& colour) { return (colour[0] * 0.2126) + (colour[1] * 0.7152) + (colour[2] * 0.0722); }

// A picture stack as NumPy reads it: 32-bit floats of `shape`, added in its order.
class Stack {
 public:
  Stack(const std::string& path, const std::string& shape, const char* type = "<f4") : file_(std::fopen(path.c_str(), "wb")) {
    std::string header = std::format("{{'descr': '{}', 'fortran_order': False, 'shape': ({}), }}", type, shape);
    header.resize(((header.size() + 10) / 64 * 64) + 53, ' ');
    header += '\n';
    const std::array<uint8_t, 2> size = {static_cast<uint8_t>(header.size() & 255u), static_cast<uint8_t>(header.size() >> 8)};
    if (file_ == nullptr) return;
    std::fwrite("\x93NUMPY\x01\x00", 1, 8, file_);
    std::fwrite(size.data(), 1, 2, file_);
    std::fwrite(header.data(), 1, header.size(), file_);
  }
  Stack(const Stack&) = delete;
  Stack& operator=(const Stack&) = delete;
  Stack(Stack&&) = delete;
  Stack& operator=(Stack&&) = delete;
  ~Stack() {
    if (file_ != nullptr) {
      std::fclose(file_);
    }
  }

  bool Add(const void* values, size_t bytes) { return file_ != nullptr && std::fwrite(values, 1, bytes, file_) == bytes; }
  bool AddLight(const std::vector<Row4>& picture) {
    std::vector<float> light;
    light.reserve(picture.size() * 3);
    for (const Row4& pixel : picture) light.insert(light.end(), pixel.begin(), pixel.begin() + 3);
    return Add(light.data(), light.size() * 4);
  }

 private:
  FILE* file_;
};
inline std::string PictureShape(uint32_t channels) { return std::format("{}, {}, {}", PICTURE_HEIGHT, PICTURE_WIDTH, channels); }

// Where a view's things are in one of its frames.
struct Moment {
  PictureCamera camera;
  std::array<float, 2> box = {};
  std::array<float, 3> lamps = {1.f, 1.f, 1.f};
  bool sun = true;
};
struct View {
  std::string name;
  std::function<Moment(uint32_t)> at;  // by the frame's number in its play
  uint32_t bounces = 1;                // PtFrame::bounces
  bool shade = true;                   // the light in shade at a path's hits
  bool one_material = false;           // Chain::one_material
};

// NVIDIA's form as it ships with Ray Reconstruction, or without what trades a little light for calm.
enum class Setting : char { SHIPPED = 's',
                            UNBIASED = 'u' };
struct Form {
  std::string name;
  Setting setting = Setting::UNBIASED;
  uint32_t neighbours = 1;
  uint32_t uncovered_neighbours = 0;  // 0: as shipped (setting s), as `neighbours` (setting u)
  std::vector<std::string> defines;   // the spatial pass's
  std::optional<PtArm> arm;           // instead of the setting's
  // Neighbours in pairs (R-2560; pairs.hpp): 0: NVIDIA's own spatial pass. `near_reach`: the pictures as wide as RTXDI's radius.
  uint32_t partners = 0;
  bool near_reach = false;
  bool colour = false;                 // R-2562
  bool temporal_shadow_test = true;    // RTXDI's test before the temporal pass combines, which pairs need
  bool move_in_last_scene = false;     // a control: the pairs' shadow rays meet the box where it was
  std::vector<std::string> move_defines;  // the pair's moving pass's
  bool no_word = false;                   // its name is none of the helper's reuse words

  // The moves of a path a pixel pays for.
  uint32_t Moves() const { return (partners != 0) ? partners : 2 * neighbours; }
};

class Stage {
 public:
  Stage(Gpu* gpu, Picture* picture) : gpu_(gpu), picture_(picture), kept_light_(gpu->Writable(64)) {
    picture_->added["light_kept"] = {.resource = kept_light_.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT, .elements = 4};
  }

  // The passes of a form whose neighbours come in pairs, in the place of Chain::AllPasses.
  std::function<bool(Chain*, const Form&, const std::function<bool(bool)>&)> pairs;
  std::atomic<uint32_t> frames_done = 0;

  // `form` over frames 0 to `frames` - 1 with the random numbers of `start`; `seen` after each frame, `reused` before its final pass.
  bool Play(const View& view, const Form& form, uint32_t start, uint32_t frames, const std::function<bool(uint32_t, Chain*)>& seen, const std::function<bool(uint32_t, Chain*)>& reused = nullptr) {
    Chain chain(picture_);
    const bool shipped = form.setting == Setting::SHIPPED;
    chain.frame.arm = form.arm.value_or(shipped ? PtArm::SHIPPED : PtArm::UNBIASED);
    chain.frame.minimum_throughput = shipped ? 0.05f : 0.f;
    chain.frame.lean = false;
    chain.frame.bounces = view.bounces;
    chain.even_hits = true;
    chain.object_normals = true;
    chain.one_material = view.one_material;
    chain.change = [&form, shipped](PtConstants* constants) {
      RTXDI_PTSpatialResamplingParameters& spatial = constants->restirPT.spatialResampling;
      spatial.numSpatialSamples = form.neighbours;
      if (form.uncovered_neighbours != 0) {
        spatial.numDisocclusionBoostSamples = form.uncovered_neighbours;
      } else if (!shipped) {
        spatial.numDisocclusionBoostSamples = form.neighbours;
      }
      if (form.partners != 0) {
        constants->restirPT.temporalResampling.enableVisibilityBeforeCombine = form.temporal_shadow_test ? 1 : 0;
      }
    };
    chain.Restart(100'000 + (start * 1000));
    Moment last;
    for (uint32_t number = 0; number < frames; ++number) {
      const Moment now = view.at(number);
      if (!Place(now, view) || !chain.Paths(now.camera)) return false;
      chain.frame.game_motion = number > 0 && now.box != last.box;
      if (chain.frame.game_motion && !TellMotion(chain, now.box, last.box)) return false;
      const auto box_as_before = [&](bool before) {
        const std::array<float, 2>& box = (before && number > 0) ? last.box : now.box;
        return picture_->MoveBox(box[0], box[1]);
      };
      if (!((form.partners != 0) ? pairs(&chain, form, box_as_before) : chain.AllPasses(form.defines)) || (reused != nullptr && !reused(number, &chain)) || !chain.Show() || !seen(number, &chain)) return false;
      last = now;
      ++frames_done;
    }
    return true;
  }

  // The light of `frames` frames of new paths without reuse (NVIDIA's arm `i`), the view held at its frame `number`: two
  // halves of a pixel's sum and of its luminance's squares. `seen` after each frame.
  std::vector<Row4> Truth(const View& view, uint32_t number, uint32_t frames, const std::function<bool(uint32_t)>& seen = nullptr, uint32_t first = 0) {
    Chain chain(picture_);
    chain.frame.arm = PtArm::INITIAL_ONLY;
    chain.frame.minimum_throughput = 0.f;
    chain.frame.lean = false;
    chain.frame.bounces = view.bounces;
    chain.even_hits = true;
    chain.object_normals = true;
    chain.one_material = view.one_material;
    chain.Restart(FIRST_TRUTH_FRAME + first);
    ClearSum();
    const Moment moment = view.at(number);
    if (!Place(moment, view)) return {};
    for (uint32_t frame = 0; frame < frames; ++frame) {
      if (!chain.Paths(moment.camera) || !chain.Show() || !AddToSum(chain) || (seen != nullptr && !seen(frame))) return {};
      ++frames_done;
    }
    return Sum();
  }
  // The frames' numbers start on a multiple of 8, so that any whole 8 frames fill both halves alike.
  static constexpr uint32_t FIRST_TRUTH_FRAME = 999'999;

  void ClearSum() {
    sum_ = gpu_->Writable(uint64_t{PICTURE_PIXELS} * 32);
    picture_->added["pt_truth"] = {.resource = sum_.Get(), .elements = PICTURE_PIXELS * 2, .stride = 16};
  }
  bool AddToSum(const Chain& chain) { return picture_->Run("rt_pt_truth.hlsl", {}, chain.Constants(), chain.Now(), chain.Before()); }
  std::vector<Row4> Sum() {
    const std::vector<uint8_t> bytes = gpu_->ReadBuffer(sum_.Get(), uint64_t{PICTURE_PIXELS} * 32);
    std::vector<Row4> sum(bytes.size() / sizeof(Row4));
    std::memcpy(sum.data(), bytes.data(), sum.size() * sizeof(Row4));
    return sum;
  }

  // Which part of a view with the walking box a pixel shows: 1 the box's face that leads (-x), 2 the one that trails (-z), 3 the
  // ground within 1 m of it, 4 the rest.
  std::vector<uint8_t> Regions(const std::array<float, 2>& box) {
    std::vector<uint8_t> regions;
    for (const Row4& at : picture_->Positions()) {
      const float x = at[0] - box[0];
      const float z = at[2] - box[1];
      if (at[3] > 0.f && at[1] < 0.01f && x > 1.f && x < 6.f && z > 1.f && z < 6.f) {
        regions.push_back(3);
      } else if (OnBox(at, box) && at[1] < 2.49f) {
        regions.push_back(std::abs(x - 2.f) < 1e-3f ? 1 : 2);
      } else {
        regions.push_back(4);
      }
    }
    return regions;
  }
  static bool OnBox(const Row4& at, const std::array<float, 2>& box) {
    const float x = at[0] - box[0];
    const float z = at[2] - box[1];
    return at[3] > 0.f && at[1] > 0.01f && at[1] < 2.51f && x > 1.99f && x < 5.01f && z > 1.99f && z < 5.01f;
  }

  Picture* Shown() const { return picture_; }

 private:
  bool Place(const Moment& moment, const View& view) {
    picture_->lamp_power = moment.lamps;
    if ((moment.box != box_ || !placed_) && !picture_->MoveBox(moment.box[0], moment.box[1])) return false;
    // Picture::Fill's light in shade, its sun's and its mean base colour.
    const Row4 shade = view.shade ? Row4{0.10f, 0.12f, 0.16f, 1.f} : Row4{0.f, 0.f, 0.f, 1.f};
    const Row4 sun = moment.sun ? Row4{3.f, 2.8f, 2.4f, 1.f} : Row4{0.f, 0.f, 0.f, 1.f};
    const std::array<Row4, 4> kept = {{shade, sun, {}, {0.40f, 0.36f, 0.30f, 1.f}}};
    if (kept != kept_ || !placed_) {
      const ComPtr<ID3D12Resource> upload = gpu_->Upload(kept.data(), sizeof(kept));
      gpu_->List()->CopyBufferRegion(kept_light_.Get(), 0, upload.Get(), 0, sizeof(kept));
      if (!gpu_->Execute()) return false;
    }
    box_ = moment.box;
    kept_ = kept;
    placed_ = true;
    return true;
  }

  // This frame's motion as the game tells it: a pixel of the box comes from where the box was.
  bool TellMotion(const Chain& chain, const std::array<float, 2>& box, const std::array<float, 2>& last) {
    const std::vector<Row4> positions = picture_->Positions();
    std::vector<std::array<float, 2>> texels(PICTURE_PIXELS);
    for (size_t pixel = 0; pixel < texels.size(); ++pixel) {
      const Row4& at = positions[pixel];
      if (!(at[3] > 0.f)) continue;
      const bool moved = OnBox(at, box);
      const std::array<double, 3> here = PixelOf(chain.Now(), {at[0], at[1], at[2]});
      const std::array<double, 3> before = PixelOf(chain.Before(), {at[0] - (moved ? box[0] - last[0] : 0.f), at[1], at[2] - (moved ? box[1] - last[1] : 0.f)});
      texels[pixel] = {static_cast<float>(before[0] - here[0]), static_cast<float>(before[1] - here[1])};
    }
    return picture_->SetMotion(texels);
  }

  Gpu* gpu_;
  Picture* picture_;
  ComPtr<ID3D12Resource> kept_light_, sum_;
  std::array<Row4, 4> kept_ = {};
  std::array<float, 2> box_ = {};
  bool placed_ = false;
};

// Several stages side by side, each with its own picture. A pass is far shorter than the wait for its turn on a card that other
// programs share, and a play waits after each of its passes: so the random starts of a play run at once.
class Crew {
 public:
  explicit Crew(std::vector<Stage*> stages) : stages_(std::move(stages)) {}

  // The card is shared: a run hands out no new work after a while and what it has stays in planes, so the next one goes on from there.
  bool Paused() const { return paused_; }
  bool Late(double seconds) const {
    if (std::chrono::duration<double>(std::chrono::steady_clock::now() - begun_).count() < seconds) return false;
    paused_ = true;
    return true;
  }
  // `values` as planes\<name>.bin has them from a run before, else as `make` fills them; at most a minute's work.
  template <class Value>
  bool Kept(const std::string& name, std::vector<Value>* values, const std::function<bool()>& make) const {
    const std::string path = std::format("planes\\{}.bin", name);
    const size_t bytes = values->size() * sizeof(Value);
    if (FILE* file = std::fopen(path.c_str(), "rb"); file != nullptr) {
      const bool whole = std::fread(values->data(), 1, bytes, file) == bytes;
      std::fclose(file);
      return whole;
    }
    if (Late(60.) || !make()) return false;
    FILE* file = std::fopen((path + ".part").c_str(), "wb");
    if (file == nullptr) return false;
    const bool whole = std::fwrite(values->data(), 1, bytes, file) == bytes;
    std::fclose(file);
    return whole && MoveFileExA((path + ".part").c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
  }

  // `job` for each number under `count`, in no order, none begun after `latest` seconds. The first stage's first frames compile the kernels, kept in files; the others wait for them.
  bool Each(uint32_t count, const std::function<bool(Stage*, uint32_t)>& job, double latest = 1e9) const {
    std::atomic<uint32_t> next = 1;
    std::atomic<bool> ran = count != 0;
    std::atomic<bool> compiled = false;
    const uint32_t before = stages_[0]->frames_done;
    std::vector<std::jthread> threads;
    for (Stage* stage : stages_) {
      threads.emplace_back([&, stage] {
        if (stage == stages_[0]) {
          if (ran && (Late(latest) || !job(stage, 0))) {
            ran = false;
          }
          compiled = true;
        }
        while (!compiled && stages_[0]->frames_done - before < 4) std::this_thread::sleep_for(std::chrono::milliseconds(1));
        for (uint32_t number = next++; number < count && ran; number = next++) {
          if (Late(latest) || !job(stage, number)) {
            ran = false;
          }
        }
      });
    }
    threads.clear();
    return ran;
  }

  // Stage::Truth in pieces of 128 frames.
  bool Sum(const View& view, uint32_t number, std::vector<Row4>* sums, uint32_t frames) const {
    constexpr uint32_t PIECE = 128;
    std::vector<std::array<double, 4>> sum(sums->size());
    std::mutex adding;
    if (!Each(frames / PIECE, [&](Stage* stage, uint32_t piece) {
          const std::vector<Row4> part = stage->Truth(view, number, PIECE, nullptr, piece * PIECE);
          const std::scoped_lock lock(adding);
          for (size_t entry = 0; entry < part.size(); ++entry) {
            for (size_t channel = 0; channel < 4; ++channel) sum[entry][channel] += part[entry][channel];
          }
          return !part.empty();
        })) {
      return false;
    }
    for (size_t entry = 0; entry < sum.size(); ++entry) {
      for (size_t channel = 0; channel < 4; ++channel) (*sums)[entry][channel] = static_cast<float>(sum[entry][channel]);
    }
    return true;
  }
  // The view's 4,096 frames, kept.
  std::vector<Row4> Truth(const View& view, uint32_t number) const {
    std::vector<Row4> sums(size_t{PICTURE_PIXELS} * 2);
    if (!Kept(std::format("truth_{}_{}", view.name, number), &sums, [&] { return Sum(view, number, &sums, TRUTH_FRAMES); })) return {};
    return sums;
  }

 private:
  std::vector<Stage*> stages_;
  std::chrono::steady_clock::time_point begun_ = std::chrono::steady_clock::now();
  mutable std::atomic<bool> paused_ = false;
};

// The list of plays reuse_judge.py reads, and the pictures beside it (folder planes).
class Plays {
 public:
  Plays(const Crew* crew, const std::string& part) : crew_(crew), file_(std::fopen(std::format("planes\\{}.txt", part).c_str(), "wb")) {}
  Plays(const Plays&) = delete;
  Plays& operator=(const Plays&) = delete;
  Plays(Plays&&) = delete;
  Plays& operator=(Plays&&) = delete;
  ~Plays() {
    if (file_ != nullptr) {
      std::fclose(file_);
    }
  }

  void Line(const std::string& line) {
    std::fprintf(file_, "%s\n", line.c_str());
    std::fflush(file_);
  }
  bool SaveTruth(const std::string& name, const std::vector<Row4>& sum) {
    Stack stack("planes\\" + name + ".npy", PictureShape(8));
    return !sum.empty() && stack.Add(sum.data(), sum.size() * sizeof(Row4));
  }
  // Every start's picture at frames `first`, `first` + `step`, ... : `samples` of them; `apart`: each frame a view of its own to
  // the judge (<view>_<frame>).
  bool Frames(const View& view, const Form& form, uint32_t set, const std::vector<uint32_t>& starts, uint32_t first, uint32_t step, uint32_t samples, bool apart = false) {
    std::vector<std::string> lines(starts.size());
    const bool ran = crew_->Each(static_cast<uint32_t>(starts.size()), [&](Stage* stage, uint32_t job) {
      const uint32_t start = starts[job];
      const std::string name = std::format("{}_{}_{}_{}", view.name, form.name, static_cast<char>(form.setting), start);
      std::string frames;
      for (uint32_t sample = 0; sample < samples; ++sample) frames += std::format("{}{}", sample == 0 ? "" : ",", first + (sample * step));
      if (!Written(name, std::format("{}, {}", samples, PictureShape(3)), [&](Stack* stack) {
            return stage->Play(view, form, start, first + ((samples - 1) * step) + 1, [&](uint32_t number, Chain*) { return number < first || (number - first) % step != 0 || stack->AddLight(stage->Shown()->Bounce()); });
          })) {
        return false;
      }
      for (uint32_t sample = 0; sample < (apart ? samples : 1); ++sample) {
        const uint32_t frame = first + (sample * step);
        lines[job] += std::format("{}play view={}{} form={} word={} setting={} set={} of={} start={} path={}.npy frames={} town={}{}", lines[job].empty() ? "" : "\n", view.name, apart ? std::format("_{}", frame) : "", form.name, (form.no_word || !form.defines.empty()) ? "none" : form.name,
                         static_cast<char>(form.setting), set, starts.size(), start, name, frames, form.Moves(), apart ? std::format(" only={}", frame) : "");
      }
      return true;
    }, LATEST);
    for (const std::string& line : lines) Line(line);
    return ran;
  }
  // Every start's mean of frames `first` to `last`, summed on the card, as one sample.
  bool Mean(const View& view, const Form& form, uint32_t set, const std::vector<uint32_t>& starts, uint32_t first, uint32_t last) {
    std::vector<std::string> lines(starts.size());
    const bool ran = crew_->Each(static_cast<uint32_t>(starts.size()), [&](Stage* stage, uint32_t job) {
      const uint32_t start = starts[job];
      const std::string name = std::format("{}_{}_{}_{}", view.name, form.name, static_cast<char>(form.setting), start);
      if (!Written(name, std::format("1, {}", PictureShape(3)), [&](Stack* stack) {
            stage->ClearSum();
            if (!stage->Play(view, form, start, last + 1, [&](uint32_t number, Chain* chain) { return number < first || stage->AddToSum(*chain); })) return false;
            const std::vector<Row4> sum = stage->Sum();
            std::vector<Row4> mean(PICTURE_PIXELS);
            for (size_t pixel = 0; pixel < mean.size(); ++pixel) {
              for (size_t channel = 0; channel < 3; ++channel) mean[pixel][channel] = (sum[pixel * 2][channel] + sum[(pixel * 2) + 1][channel]) / static_cast<float>(last - first + 1);
            }
            return stack->AddLight(mean);
          })) {
        return false;
      }
      lines[job] = std::format("play view={} form={} word={} setting={} set={} of={} start={} path={}.npy frames={}", view.name, form.name, (form.no_word || !form.defines.empty()) ? "none" : form.name, static_cast<char>(form.setting), set, starts.size(), start, name, last);
      return true;
    }, LATEST);
    for (const std::string& line : lines) Line(line);
    return ran;
  }

 private:
  static constexpr double LATEST = 130.;
  // planes\<name>.npy, from this run or from one before: there once it is whole.
  static bool Written(const std::string& name, const std::string& shape, const std::function<bool(Stack*)>& play) {
    const std::string path = "planes\\" + name + ".npy";
    if (GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES) return true;
    {
      Stack stack(path + ".part", shape);
      if (!play(&stack)) return false;
    }
    return MoveFileExA((path + ".part").c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
  }

  const Crew* crew_;
  FILE* file_;
};

inline std::vector<uint32_t> StartsFrom(uint32_t first, uint32_t count) {
  std::vector<uint32_t> starts(count);
  for (uint32_t number = 0; number < count; ++number) starts[number] = first + number;
  return starts;
}

}  // namespace tw_rt_pt
