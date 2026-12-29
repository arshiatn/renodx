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

#include "../../src/games/twattila/dlaa_helper/rt_body_map.h"
#include "../tw_rt_pt/sky_map.hpp"
#include "../tw_rt_pt/slots.hpp"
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

  bool Add(const void* values, size_t bytes) { return tw_test::TranslatesAhead() || (file_ != nullptr && std::fwrite(values, 1, bytes, file_) == bytes); }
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
  std::array<float, 3> lamps_moved = {};  // from their places
  bool sun = true;
  std::vector<BodyPose> bodies = {};       // in this frame's order; empty: the one box at `box`
  std::optional<bool> marked = std::nullopt;  // whether the motion tells of moved bodies; else where one did move
  std::optional<BodyPose> cluster = std::nullopt;  // one more body, a compact cluster (Picture::WriteCluster)
  ClusterLook look = ClusterLook::SOLID;           // the cluster's
  uint32_t step = 0;                               // WriteCluster's
  bool lamps_turned = false;                       // the lamps' list in the other order

  std::vector<BodyPose> Bodies() const {
    if (!bodies.empty()) return bodies;
    BodyPose one;
    one.rows[0][3] = box[0];
    one.rows[2][3] = box[1];
    return {one};
  }
  // The cluster behind them, as the scene has it.
  std::vector<BodyPose> Drawn() const {
    std::vector<BodyPose> all = Bodies();
    if (cluster) {
      all.push_back(*cluster);
    }
    return all;
  }
};
struct View {
  std::string name;
  std::function<Moment(uint32_t)> at;  // by the frame's number in its play
  uint32_t bounces = 1;                // PtFrame::bounces
  bool shade = true;                   // the light in shade at a path's hits
  bool sky_first = false;              // PtFrame::sky_first, and the sky is Picture::sky_cube as it is, not in the shade's colour
  bool one_material = false;           // Chain::one_material
  uint32_t sheet = 0;                  // Picture::HangSheet
  bool from_eye = false;               // Picture::scene_eye: the places stand from the camera
  bool spheres = false;                // Picture::LightWithRealTorches
  bool cells = false;                  // Picture::torch_cells
  float sun_degrees = 0.f;             // Picture::LightWithSoftSun
  std::optional<tw_haze::Fog> haze = std::nullopt;  // Picture::haze
  const SkyMap* sky_map = nullptr;                  // the paths' sky; else the picture's
  std::optional<SlotsRoom> material = std::nullopt;  // every hit's, in the truth too (GiveMaterial); without: the builds without materials
  bool water_bent = false;                           // PtFrame::water_bent
  std::vector<std::string> room_defines = {};        // or of a picture that has its materials already (last_water.hpp)
  // With last frame's scene: the frame that builds none, where nothing may move, and the one that is not given last frame's.
  std::optional<uint32_t> builds_none = std::nullopt;
  std::optional<uint32_t> misses_last = std::nullopt;
};

// NVIDIA's form as it ships with Ray Reconstruction, or without what trades a little light for calm.
enum class Setting : char { SHIPPED = 's',
                            UNBIASED = 'u' };
// What a body map says wrongly, a test's faults (Stage::TellBodies).
enum class TableFault : uint8_t { NONE,
                                  NEXT_TRIANGLE,  // every kept triangle is the next one of its body
                                  ORDER_KEPT,     // last frame's numbers, though the order is another
                                  GONE_KEPT,      // a vanished body's paths go on, on one that came
                                  ONLY_MARKED };  // bodies are known in marked frames alone, else places in the world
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
  // A bounce point as a triangle of its body (R-2735): every pass's defines (none: the kernels without), and its faults.
  std::vector<std::string> module_defines;
  std::vector<TextChange> changes;  // planted faults (Picture::changes)
  TableFault table = TableFault::NONE;
  std::string temporal_pass = "rt_pt_temporal.hlsl";  // Chain::temporal_pass
  bool last_scene = false;  // Falcor's option for moving scenes (-D PT_BODY_POINTS=3 with PT_LAST_SCENE)
  bool mirrors = false;     // both lobes, and what the mirrors show is recorded (PtFrame::psr)
  bool temporal_in_last_scene = false;  // the temporal pass meets the bodies where they were
  bool no_history = false;
  bool always_joined = false;  // every point may be joined to any surface, however near (the library's thresholds at 0)

  // The moves of a path a pixel pays for.
  uint32_t Moves() const { return (partners != 0) ? partners : 2 * neighbours; }
};

// A place of the body's mesh in the world, and a place in the world on its mesh (Cramer's rule).
inline std::array<double, 3> PlaceOf(const BodyPose& pose, const std::array<double, 3>& p) {
  std::array<double, 3> place;
  for (size_t axis = 0; axis < 3; ++axis) place[axis] = (pose.rows[axis][0] * p[0]) + (pose.rows[axis][1] * p[1]) + (pose.rows[axis][2] * p[2]) + pose.rows[axis][3];
  return place;
}
inline std::array<double, 3> ObjectPlace(const BodyPose& pose, const std::array<double, 3>& place) {
  const auto determinant = [](const std::array<std::array<double, 3>, 3>& m) {
    return (m[0][0] * ((m[1][1] * m[2][2]) - (m[1][2] * m[2][1]))) - (m[0][1] * ((m[1][0] * m[2][2]) - (m[1][2] * m[2][0]))) + (m[0][2] * ((m[1][0] * m[2][1]) - (m[1][1] * m[2][0])));
  };
  std::array<std::array<double, 3>, 3> matrix;
  for (size_t row = 0; row < 3; ++row) matrix[row] = {pose.rows[row][0], pose.rows[row][1], pose.rows[row][2]};
  const double whole = determinant(matrix);
  std::array<double, 3> p;
  for (size_t column = 0; column < 3; ++column) {
    auto with = matrix;
    for (size_t row = 0; row < 3; ++row) with[row][column] = place[row] - pose.rows[row][3];
    p[column] = determinant(with) / whole;
  }
  return p;
}

class Stage {
 public:
  Stage(Gpu* gpu, Picture* picture, std::string repository) : gpu_(gpu), picture_(picture), repository_(std::move(repository)), kept_light_(gpu->Writable(64)) {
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
    chain.frame.sky_first = view.sky_first;
    chain.frame.water_bent = view.water_bent;
    chain.frame.lobes = chain.frame.shine_whole = chain.frame.psr = form.mirrors;
    chain.even_hits = true;
    chain.object_normals = true;
    chain.one_material = view.one_material;
    BuildPasses(view, form.module_defines);
    picture_->changes = form.changes;
    picture_->haze = view.haze;
    if (view.sky_map != nullptr) {
      view.sky_map->HangOver(picture_);
    }
    const bool as_triangles = std::ranges::find(form.module_defines, "PT_BODY_POINTS=3") != form.module_defines.end();
    chain.frame.bodies = as_triangles ? 3 : 0;
    chain.temporal_pass = form.temporal_pass;
    bool built_none = false;
    bool misses_last = false;
    chain.change = [&form, &built_none, &misses_last, shipped](PtConstants* constants) {
      constants->flags |= built_none ? twattila::dlaa_helper::PT_BODIES_SAME_SCENE : 0u;
      constants->flags |= form.module_defines.empty() ? 0u : twattila::dlaa_helper::PT_BODIES;
      constants->flags |= (form.last_scene && !misses_last && (constants->flags & twattila::dlaa_helper::PT_HISTORY) != 0) ? twattila::dlaa_helper::PT_LAST_SCENE : 0u;
      if (form.always_joined) {
        constants->restirPT.reconnection.reconnectionMode = RTXDI_PTReconnectionMode::FixedThreshold;
        constants->restirPT.reconnection.roughnessThreshold = 0.f;
        constants->restirPT.reconnection.distanceThreshold = 0.f;
      }
      if (form.no_history) {
        constants->flags &= ~twattila::dlaa_helper::PT_HISTORY;
      }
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
    uint32_t scenes = 0;
    for (uint32_t number = 0; number < frames; ++number) {
      const Moment now = view.at(number);
      const Picture::Scene last_scene = picture_->Kept();
      built_none = number > 0 && view.builds_none == number;
      misses_last = view.misses_last == number;
      if (as_triangles) {
        const Moment& before = (number > 0 ? last : now);
        picture_->lamps_before = {.power = before.lamps, .shift = before.lamps_moved, .turned = before.lamps_turned};
      }
      if (built_none) {
        picture_->lamps_turned = now.lamps_turned;
        picture_->lamp_shift = now.lamps_moved;
      } else if (!Place(now, view)) {
        return false;
      }
      if (as_triangles) {
        picture_->TellLastScene((number > 0 && !built_none) ? last_scene : picture_->Kept());
      }
      if (!form.module_defines.empty() && !built_none) {
        TellBodies(form.table, scenes++, now, last);
      }
      if (!chain.Paths(now.camera)) return false;
      chain.frame.game_motion = number > 0 && now.marked.value_or(now.Drawn() != last.Drawn());
      if (chain.frame.game_motion && !TellMotion(chain, now.Drawn(), last.Drawn())) return false;
      const auto box_as_before = [&](bool before) { return picture_->PlaceBodies(((before && number > 0) ? last : now).Bodies()); };
      if (form.temporal_in_last_scene) {
        chain.temporal_scene = box_as_before;
      }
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
    BuildPasses(view, {});
    chain.frame.arm = PtArm::INITIAL_ONLY;
    chain.frame.minimum_throughput = 0.f;
    chain.frame.lean = false;
    chain.frame.bounces = view.bounces;
    chain.frame.sky_first = view.sky_first;
    chain.even_hits = true;
    chain.object_normals = true;
    chain.one_material = view.one_material;
    chain.Restart(FIRST_TRUTH_FRAME + first);
    ClearSum();
    const Moment moment = view.at(number);
    picture_->lamps_before.reset();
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
  Gpu* Card() const { return gpu_; }

 private:
  void BuildPasses(const View& view, const std::vector<std::string>& defines) {
    picture_->module_defines.clear();
    if (view.material) hit_frame_ = GiveMaterial(gpu_, repository_, *view.material, picture_);
    picture_->module_defines.insert(picture_->module_defines.end(), view.room_defines.begin(), view.room_defines.end());
    picture_->module_defines.insert(picture_->module_defines.end(), defines.begin(), defines.end());
  }
  bool Place(const Moment& moment, const View& view) {
    picture_->lamp_power = moment.lamps;
    picture_->lamp_shift = moment.lamps_moved;
    picture_->lamps_turned = moment.lamps_turned;
    picture_->LightWithRealTorches(view.spheres);
    picture_->LightWithSoftSun(view.sun_degrees);
    picture_->torch_cells = view.cells;
    const std::vector<BodyPose> bodies = moment.Bodies();
    const std::optional<Row4> eye = (view.from_eye ? std::optional<Row4>(moment.camera.eye) : std::nullopt);
    const bool other_scene = eye != picture_->scene_eye || moment.cluster.has_value() || clustered_ || view.sheet != sheet_;
    picture_->scene_eye = eye;
    if (view.sheet != sheet_ && !picture_->HangSheet(view.sheet)) return false;
    if (moment.cluster) {
      if (!picture_->WriteCluster(*moment.cluster, moment.look, moment.step)) return false;
    } else if (clustered_) {
      picture_->DropCluster();
    }
    if ((bodies != bodies_ || !placed_ || other_scene) && !picture_->PlaceBodies(bodies)) return false;
    clustered_ = moment.cluster.has_value();
    sheet_ = view.sheet;
    // Picture::Fill's light in shade, its sun's, the cube's scale (rt_path.hlsli SkyLight: without one a view without shade has no sky) and
    // its mean base colour.
    const Row4 shade = view.shade ? Row4{0.10f, 0.12f, 0.16f, 1.f} : Row4{0.f, 0.f, 0.f, 1.f};
    const Row4 sun = moment.sun ? Row4{3.f, 2.8f, 2.4f, 1.f} : Row4{0.f, 0.f, 0.f, 1.f};
    const std::array<Row4, 4> kept = {{shade, sun, view.sky_first ? Row4{1.f, 1.f, 1.f, 1.f} : Row4{}, picture_->hit_colour}};
    if (kept != kept_ || !placed_) {
      const ComPtr<ID3D12Resource> upload = gpu_->Upload(kept.data(), sizeof(kept));
      gpu_->List()->CopyBufferRegion(kept_light_.Get(), 0, upload.Get(), 0, sizeof(kept));
      if (!gpu_->Execute()) return false;
    }
    bodies_ = bodies;
    kept_ = kept;
    placed_ = true;
    return true;
  }

  // This frame's table and both frames' instances as the helper writes them (rt_body_map.h).
  void TellBodies(TableFault fault, uint32_t number, const Moment& now, const Moment& last) {
    using namespace twattila::dlaa_helper;
    constexpr uint32_t ROOM = 512;
    const std::vector<BodyPose> bodies = now.Bodies();
    const std::vector<BodyPose> before = (number > 0) ? last.Bodies() : std::vector<BodyPose>{};
    std::array<uint32_t, BODY_MAP_HEADER_BYTES / 4> header = {};
    std::vector<std::array<uint32_t, 2>> pairs(ROOM, {BODY_NONE, BODY_STILL});  // {last -> this, this -> last}
    const bool known = fault != TableFault::ONLY_MARKED || (now.marked.value_or(true) && last.marked.value_or(true));
    pairs[0] = {0, 0};
    for (uint32_t index = 0; index < bodies.size(); ++index) pairs[BODY_INSTANCE + index][1] = BODY_NONE;
    std::vector<uint32_t> came;
    std::vector<bool> stays(before.size());
    for (uint32_t index = 0; index < bodies.size(); ++index) {
      auto same = std::ranges::find(before, bodies[index].name, &BodyPose::name);
      if (fault == TableFault::ORDER_KEPT) {
        same = before.begin() + std::min<size_t>(index, before.size());
      }
      if (same == before.end()) {
        came.push_back(index);
      } else if (known) {
        const auto old = static_cast<uint32_t>(same - before.begin());
        stays[old] = true;
        pairs[BODY_INSTANCE + old][0] = BODY_INSTANCE + index;
        pairs[BODY_INSTANCE + index][1] = BODY_INSTANCE + old;
      }
    }
    if (fault == TableFault::GONE_KEPT) {
      size_t next = 0;
      for (uint32_t old = 0; old < before.size() && next < came.size(); ++old) {
        if (!stays[old]) pairs[BODY_INSTANCE + old][0] = BODY_INSTANCE + came[next++];
      }
    }
    const uint32_t set = number & 1u;
    header[BODY_MAP_FIRST_CLUSTER_RECORD / 4] = now.cluster ? picture_->ClusterRecord() : BODY_NONE;
    header[BODY_MAP_FIRST_CLUSTER_RECORD_LAST / 4] = first_cluster_last_;
    first_cluster_last_ = header[BODY_MAP_FIRST_CLUSTER_RECORD / 4];
    if (sheet_ != 0 && number > 0) {
      pairs[BODY_INSTANCE + bodies.size()][1] = BODY_INSTANCE + static_cast<uint32_t>(before.size());
      pairs[BODY_INSTANCE + before.size()][0] = BODY_INSTANCE + static_cast<uint32_t>(bodies.size());
    }
    header[BODY_MAP_FIRST_PLACED / 4] = (fault == TableFault::ONLY_MARKED && !now.marked.value_or(true)) ? BODY_NONE : BODY_INSTANCE;
    header[BODY_MAP_PLACED_LAST / 4] = set;
    header[BODY_MAP_SCENE / 4] = number;
    std::vector<D3D12_RAYTRACING_INSTANCE_DESC> instances = picture_->Instances();
    if (fault == TableFault::NEXT_TRIANGLE) {
      for (size_t index = BODY_INSTANCE; index < instances.size(); ++index) instances[index].InstanceID = Picture::NEXT_TRIANGLE_RECORD;
    }
    if (number == 0) {
      last_instances_ = instances;
    }
    body_instances_[set] = gpu_->Upload(instances.data(), instances.size() * sizeof(instances[0]));
    body_instances_[1 - set] = gpu_->Upload(last_instances_.data(), last_instances_.size() * sizeof(instances[0]));
    for (size_t of = 0; of < 2; ++of) picture_->added[std::format("scene_instances[{}]", of)] = {.resource = body_instances_[of].Get(), .elements = static_cast<UINT>((of == set ? instances : last_instances_).size() * 16)};
    last_instances_ = std::move(instances);
    if (body_map_ == nullptr) {
      body_map_ = gpu_->Writable(BODY_MAP_PLACED + (ROOM * BODY_PAIR_BYTES));
    }
    std::vector<uint32_t> words(header.begin(), header.end());
    for (const std::array<uint32_t, 2>& pair : pairs) words.insert(words.end(), pair.begin(), pair.end());
    body_words_ = gpu_->Upload(words.data(), words.size() * 4);
    gpu_->List()->CopyBufferRegion(body_map_.Get(), 0, body_words_.Get(), 0, BODY_MAP_HEADER_BYTES);
    const std::array<uint32_t, 2> cluster = {(last.cluster && number > 0) ? BODY_CLUSTER : BODY_NONE, (last.cluster && number > 0) ? BODY_CLUSTER : BODY_NONE};
    const ComPtr<ID3D12Resource> cluster_words = gpu_->Upload(cluster.data(), sizeof(cluster));
    gpu_->List()->CopyBufferRegion(body_map_.Get(), BODY_MAP_CLUSTERS, cluster_words.Get(), 0, sizeof(cluster));
    gpu_->List()->CopyBufferRegion(body_map_.Get(), BODY_MAP_PLACED, body_words_.Get(), BODY_MAP_HEADER_BYTES, ROOM * BODY_PAIR_BYTES);
    gpu_->Execute();
    picture_->added["body_map"] = {.resource = body_map_.Get(), .elements = (BODY_MAP_PLACED + (ROOM * BODY_PAIR_BYTES)) / 4};
  }

  // This frame's motion as an add-on with two channels tells it: a pixel of a body comes from where that place of the body was.
  bool TellMotion(const Chain& chain, const std::vector<BodyPose>& bodies, const std::vector<BodyPose>& last) {
    const std::vector<Row4> positions = picture_->Positions();
    const std::vector<Row4> instances = picture_->Rows(PICTURE_PIXELS);
    std::vector<const BodyPose*> before;
    for (const BodyPose& body : bodies) {
      const auto same = std::ranges::find(last, body.name, &BodyPose::name);
      before.push_back((same != last.end()) ? &*same : &body);
    }
    std::vector<Row4> texels(PICTURE_PIXELS);
    for (size_t pixel = 0; pixel < texels.size(); ++pixel) {
      const Row4& at = positions[pixel];
      if (!(at[3] > 0.f)) continue;
      std::array<double, 3> was = {at[0], at[1], at[2]};
      if (picture_->scene_eye) {
        for (size_t axis = 0; axis < 3; ++axis) was[axis] += (*picture_->scene_eye)[axis];
      }
      const std::array<double, 3> place = was;
      const auto body = static_cast<size_t>(instances[pixel][0] - BODY_INSTANCE);
      if (instances[pixel][0] >= BODY_INSTANCE && !(*before[body] == bodies[body])) {
        was = PlaceOf(*before[body], ObjectPlace(bodies[body], was));
      }
      const std::array<double, 3> here = PixelOf(chain.Now(), place);
      const std::array<double, 3> there = PixelOf(chain.Before(), was);
      texels[pixel] = {static_cast<float>(there[0] - here[0]), static_cast<float>(there[1] - here[1])};
    }
    return picture_->SetMotion(texels);
  }

  Gpu* gpu_;
  Picture* picture_;
  std::string repository_;
  ComPtr<ID3D12Resource> kept_light_, sum_, hit_frame_;
  std::array<Row4, 4> kept_ = {};
  std::vector<BodyPose> bodies_;
  ComPtr<ID3D12Resource> body_map_, body_words_;
  std::array<ComPtr<ID3D12Resource>, 2> body_instances_;
  std::vector<D3D12_RAYTRACING_INSTANCE_DESC> last_instances_;
  bool placed_ = false;
  bool clustered_ = false;
  uint32_t sheet_ = 0;
  uint32_t first_cluster_last_ = twattila::dlaa_helper::BODY_NONE;
};

// Several stages side by side, each with its own picture. A pass is far shorter than the wait for its turn on a card that other
// programs share, and a play waits after each of its passes: so the random starts of a play run at once.
class Crew {
 public:
  explicit Crew(std::vector<Stage*> stages) : stages_(std::move(stages)) {}

  // The card is shared: a run hands out no new work after a while and what it has stays in planes, so the next one goes on from there.
  bool Paused() const { return paused_; }
  bool Late(double seconds) const {
    if (tw_test::TranslatesAhead() || std::chrono::duration<double>(std::chrono::steady_clock::now() - begun_).count() < seconds) return false;
    paused_ = true;
    return true;
  }
  // `values` as planes\<name>.bin has them from a run before, else as `make` fills them; at most a minute's work.
  template <class Value>
  bool Kept(const std::string& name, std::vector<Value>* values, const std::function<bool()>& make) const {
    if (tw_test::TranslatesAhead()) return make();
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
  // Ahead of the card the first job alone: the others have its kernels.
  bool Each(uint32_t count, const std::function<bool(Stage*, uint32_t)>& job, double latest = 1e9) const {
    if (tw_test::TranslatesAhead()) {
      return count != 0 && job(stages_[0], 0);
    }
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
  // The view's frames, kept.
  std::vector<Row4> Truth(const View& view, uint32_t number, uint32_t frames = TRUTH_FRAMES) const {
    std::vector<Row4> sums(size_t{PICTURE_PIXELS} * 2);
    if (!Kept(std::format("truth_{}_{}_{}", view.name, number, frames), &sums, [&] { return Sum(view, number, &sums, frames); })) return {};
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
    std::vector<uint32_t> frames(samples);
    for (uint32_t sample = 0; sample < samples; ++sample) frames[sample] = first + (sample * step);
    return At(view, form, set, starts, frames, apart);
  }
  bool At(const View& view, const Form& form, uint32_t set, const std::vector<uint32_t>& starts, const std::vector<uint32_t>& numbers, bool apart = false) {
    const size_t samples = numbers.size();
    std::vector<std::string> lines(starts.size());
    const bool ran = crew_->Each(static_cast<uint32_t>(starts.size()), [&](Stage* stage, uint32_t job) {
      const uint32_t start = starts[job];
      const std::string name = std::format("{}_{}_{}_{}", view.name, form.name, static_cast<char>(form.setting), start);
      std::string frames;
      for (const uint32_t number : numbers) frames += std::format("{}{}", frames.empty() ? "" : ",", number);
      if (!Written(name, std::format("{}, {}", samples, PictureShape(3)), [&](Stack* stack) {
            return stage->Play(view, form, start, numbers.back() + 1, [&](uint32_t number, Chain*) { return std::ranges::find(numbers, number) == numbers.end() || stack->AddLight(stage->Shown()->Bounce()); });
          })) {
        return false;
      }
      for (size_t sample = 0; sample < (apart ? samples : 1); ++sample) {
        const uint32_t frame = numbers[sample];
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
