/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What Ray Reconstruction is told of a thing that moves by itself behind a mirror (-D PT_BODY_POINTS=3; rt_body_place.hlsli BodyStep,
// rt_rtxdi_pt_bridge.hlsli PtStorePsr): shine.hpp TellsWhatMirrorsShow's metal mirror on the ground (F0 1, roughness 0), a body of its own
// behind it. Where each of its places was last frame is known, so is the picture of it in the mirror, and with both cameras the motion. The
// eye moves by 0.1 m a frame. Each with a wrong build that must miss it.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "../tw_rt_pt/check.hpp"
#include "./views.hpp"

namespace tw_rt_pt {

class MirrorStep {
  using Vector = std::array<double, 3>;
  enum class Kind : uint8_t { SLIDES,   // 0.1 m a frame along x
                              RISES,    // 0.1 m a frame, turned round by the mirror
                              CLUSTER,  // slides as a compact cluster
                              GOES,     // slides, and in the judged frame the body before it in the list has left
                              COMES,    // stands there for the first time, in the number another body had
                              STANDS };
  struct Case {
    Kind kind;
    std::string name;
    std::string fault = "";               // a define, or what `changes` do
    std::vector<TextChange> changes = {};
    bool from_eye = false;                // the places stand from the eye
    bool records_apart = false;           // Picture::other_record_apart
  };

 public:
  explicit MirrorStep(Stage* stage) : stage_(stage) {}

  bool Run(bool faults) {
    gpu_ = stage_->Card();
    Picture* picture = stage_->Shown();
    picture->more_defines = {"PICTURE_FLAT", "PICTURE_SHINE"};
    const ComPtr<ID3D12Resource> environment = gpu_->Texture(4, 4, DXGI_FORMAT_R16G16B16A16_FLOAT, 6);
    const std::vector<std::array<uint16_t, 4>> ones(16, {0x3C00, 0x3C00, 0x3C00, 0x3C00});
    for (uint32_t side = 0; side < 6; ++side) gpu_->Fill(environment.Get(), side, ones.data(), 8);
    if (!gpu_->Execute()) return false;
    picture->added["environment"] = {.resource = environment.Get(), .format = DXGI_FORMAT_R16G16B16A16_FLOAT};
    for (const auto& [name, format] : {std::pair{"pt_psr_motion", DXGI_FORMAT_R32G32B32A32_FLOAT}, std::pair{"pt_psr_normal", DXGI_FORMAT_R32G32B32A32_FLOAT},
                                       std::pair{"pt_psr_albedo", DXGI_FORMAT_R32_UINT}, std::pair{"pt_psr_specular", DXGI_FORMAT_R32_UINT},
                                       std::pair{"pt_psr_depth", DXGI_FORMAT_R32_FLOAT}}) {
      planes_[name] = gpu_->Texture(PICTURE_WIDTH, PICTURE_HEIGHT, format);
      picture->added[name] = {.resource = planes_[name].Get(), .format = format};
    }
    const std::string place = "rt_body_place.hlsli";
    const std::string bridge = "rt_rtxdi_pt_bridge.hlsli";
    const std::vector<Case> built = {{.kind = Kind::SLIDES, .name = "a box slides"},
                                     {.kind = Kind::SLIDES, .name = "a box slides, places from the eye", .from_eye = true},
                                     {.kind = Kind::RISES, .name = "a box rises"},
                                     {.kind = Kind::CLUSTER, .name = "a cluster slides"},
                                     {.kind = Kind::CLUSTER, .name = "a cluster slides, the other record's place apart", .records_apart = true},
                                     {.kind = Kind::GOES, .name = "a box slides, the one before it leaves"},
                                     {.kind = Kind::COMES, .name = "a box comes"}};
    const std::vector<Case> wrong = {{.kind = Kind::RISES, .name = "a box rises", .fault = "MUTANT_PSR_STEP_UNTURNED"},
                                     {.kind = Kind::SLIDES, .name = "a box slides, places from the eye", .fault = "MUTANT_PSR_STEP_EYE", .from_eye = true},
                                     {.kind = Kind::SLIDES, .name = "a box slides", .fault = "MUTANT_LAST_PLACE_TODAY"},
                                     {.kind = Kind::CLUSTER, .name = "a cluster slides", .fault = "last frame's records by today's places", .changes = {{"rt_scene.hlsli", "  if (pt_asks_last) return places_last.Load2(index * 8u);\n", ""}}},
                                     {.kind = Kind::CLUSTER, .name = "a cluster slides, the other record's place apart", .fault = "last frame's first cluster is today's", .changes = {{place, "(pt_asks_last ? BODY_MAP_FIRST_CLUSTER_RECORD_LAST : BODY_MAP_FIRST_CLUSTER_RECORD)", "BODY_MAP_FIRST_CLUSTER_RECORD"}}, .records_apart = true},
                                     {.kind = Kind::GOES, .name = "a box slides, the one before it leaves", .fault = "MUTANT_PSR_BODY_TODAY"},
                                     {.kind = Kind::COMES, .name = "a box comes", .fault = "MUTANT_PSR_NEW_STANDS"}};
    for (const Case& at : faults ? wrong : built) {
      if (!Judge(at)) return false;
    }
    // What stands has the motion it had without the bodies, to the bit; not so by the ray's own place less the kept corners' weights'.
    const Case stands = {.kind = Kind::STANDS, .name = "a box stands"};
    const Case own_place = {.kind = Kind::STANDS, .name = "a box stands", .fault = "the hit's own place less the body's", .changes = {{place, "return stood ? (last_place - place) : 0.f;", "return stood ? last_place : 0.f;"}, {bridge, "mul(user_data.psr.mirror, BodyStep(hit_body.xyz, (hit_body.w >> 8) & 0xFFu))", "mul(user_data.psr.mirror, BodyStep(hit_body.xyz, (hit_body.w >> 8) & 0xFFu) - surface_point.position)"}}};
    const Case& still = faults ? own_place : stands;
    std::vector<Row4> with;
    std::vector<Row4> without;
    if (!Play(still, true, [&](const Chain&) { with = Motions(); }) || !Play(stands, false, [&](const Chain&) { without = Motions(); })) return false;
    size_t records = 0;
    size_t other = 0;
    for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
      if (without[pixel][3] == 0.f) continue;
      ++records;
      other += (std::memcmp(&with[pixel], &without[pixel], sizeof(Row4)) == 0) ? 0 : 1;
    }
    Check(records >= 200 && (faults ? other * 10 >= records : other == 0), std::format("The mirror's motion, {}{}{}: {} of {} records are other numbers than without the bodies", still.name, still.fault.empty() ? "" : ", ", still.fault, other, records));
    return true;
  }

 private:
  static constexpr uint32_t FRAMES = 4;
  static constexpr double STEP = 0.1;

  static BodyPose Placed(uint32_t name, const Vector& corner, const Vector& size) {
    BodyPose pose = {.name = name};
    for (size_t axis = 0; axis < 3; ++axis) {
      const double scale = size[axis] / BOX_SIZE[axis];
      pose.rows[axis] = {};
      pose.rows[axis][axis] = static_cast<float>(scale);
      pose.rows[axis][3] = static_cast<float>(corner[axis] - (BOX_CORNER[axis] * scale));
    }
    return pose;
  }
  // The mirror lies at x -3.25 to -1.95, z 2 to 5.5; the bodies stand behind it, before the wall at z 9.
  static Moment At(Kind kind, uint32_t number) {
    constexpr Vector SIZE = {9., 5., 2.};
    constexpr Vector ASIDE = {30., 0., 6.};
    const double back = static_cast<double>(number) - (FRAMES - 1);
    Moment moment = {.camera = PictureCameraAt({-2.6 + (STEP * back), 3., -2.}, 0., -0.45)};
    const bool judged = number == FRAMES - 1;
    switch (kind) {
      case Kind::SLIDES:
        moment.bodies = {Placed(0, {-7. + (STEP * back), 0., 6.}, SIZE)};
        break;
      case Kind::RISES:
        moment.bodies = {Placed(0, {-7., -0.5 + (STEP * back), 6.}, SIZE)};
        break;
      case Kind::CLUSTER:
        moment.bodies = {Placed(0, ASIDE, {1., 1., 1.})};
        moment.cluster = Placed(99, {-7. + (STEP * back), 0., 6.}, SIZE);
        moment.step = number;
        break;
      case Kind::GOES:
        if (!judged) {
          moment.bodies.push_back(Placed(1, ASIDE, {1., 1., 1.}));
        }
        moment.bodies.push_back(Placed(0, {-7. + (STEP * back), 0., 6.}, SIZE));
        break;
      case Kind::COMES:
        if (judged) {
          moment.bodies.push_back(Placed(2, {-7., 0., 6.}, SIZE));
        }
        moment.bodies.push_back(Placed(0, ASIDE, {1., 1., 1.}));
        break;
      case Kind::STANDS:
        moment.bodies = {Placed(0, {-7., 0., 6.}, SIZE)};
        break;
    }
    return moment;
  }

  template <typename T>
  bool Play(const Case& at, bool last_scene, const T& seen) {
    Form form = {.name = "mirror_step", .no_word = true, .module_defines = {"PT_BODY_POINTS=3"}, .changes = at.changes, .last_scene = last_scene, .mirrors = true};
    if (at.fault.starts_with("MUTANT")) {
      form.module_defines.push_back(at.fault);
    }
    stage_->Shown()->other_record_apart = at.records_apart;
    const View view = {.name = "mirror_step", .at = [kind = at.kind](uint32_t number) { return At(kind, number); }, .from_eye = at.from_eye};
    return stage_->Play(view, form, 0, FRAMES, [&](uint32_t number, Chain* chain) {
      if (number == FRAMES - 1) {
        seen(*chain);
      }
      return true;
    });
  }
  std::vector<Row4> Motions() const { return gpu_->ReadTexture<Row4>(planes_.at("pt_psr_motion").Get(), 16); }

  // The way from `from` along `way` to the box `pose` has, or none; not within a hundredth of an edge.
  static std::optional<double> Meets(const BodyPose& pose, const Vector& from, const Vector& way) {
    const Vector low = PlaceOf(pose, BOX_CORNER);
    const Vector high = PlaceOf(pose, {BOX_CORNER[0] + BOX_SIZE[0], BOX_CORNER[1] + BOX_SIZE[1], BOX_CORNER[2] + BOX_SIZE[2]});
    double enters = 0.;
    double leaves = 1e9;
    for (size_t axis = 0; axis < 3; ++axis) {
      const double a = (low[axis] - from[axis]) / way[axis];
      const double b = (high[axis] - from[axis]) / way[axis];
      enters = std::max(enters, std::min(a, b));
      leaves = std::min(leaves, std::max(a, b));
    }
    if (!(enters > 0.) || leaves <= enters * 1.01) return std::nullopt;
    size_t inside = 0;
    for (size_t axis = 0; axis < 3; ++axis) {
      const double share = (from[axis] + (way[axis] * enters) - low[axis]) / (high[axis] - low[axis]);
      inside += (share >= 0.01 && share <= 0.99) ? 1 : 0;
    }
    return (inside == 2) ? std::optional(enters) : std::nullopt;
  }

  bool Judge(const Case& at) {
    size_t mirrors = 0;  // pixels of the mirror that show the body
    size_t missed = 0;   // of them, without a record
    size_t moved = 0;    // whose motion is another than the camera's alone
    size_t off = 0;
    double worst = 0.;
    const bool ran = Play(at, true, [&](const Chain& chain) {
      const Moment now = At(at.kind, FRAMES - 1);
      const Moment last = At(at.kind, FRAMES - 2);
      const BodyPose body = now.cluster.value_or(*std::ranges::find_if(now.bodies, [](const BodyPose& pose) { return pose.rows[0][0] > 1.f; }));
      const std::vector<BodyPose> before = last.Drawn();
      const auto same = std::ranges::find(before, body.name, &BodyPose::name);
      const BodyPose& stood = (same != before.end()) ? *same : body;
      const std::vector<Row4> positions = stage_->Shown()->Positions();
      const std::vector<Row4> motions = Motions();
      const Row4& eye = chain.Now().eye;
      const auto stamp = static_cast<float>((chain.frame.index & 0x7FFFFFu) + 1u);
      for (size_t pixel = 0; pixel < PICTURE_PIXELS; ++pixel) {
        if (!(positions[pixel][3] > 0.f)) continue;
        Vector from = {positions[pixel][0], positions[pixel][1], positions[pixel][2]};
        if (stage_->Shown()->scene_eye) {
          for (size_t axis = 0; axis < 3; ++axis) from[axis] += (*stage_->Shown()->scene_eye)[axis];
        }
        if (std::abs(from[1]) >= 0.001 || from[0] < -3.2 || from[0] >= -2. || from[2] < 2.05 || from[2] >= 5.45) continue;
        const Vector way = {from[0] - eye[0], eye[1] - from[1], from[2] - eye[2]};
        const std::optional<double> length = Meets(body, from, way);
        if (!length) continue;
        ++mirrors;
        if (motions[pixel][3] != stamp) {
          ++missed;
          continue;
        }
        const Vector place = {from[0] + (way[0] * *length), from[1] + (way[1] * *length), from[2] + (way[2] * *length)};
        const auto mirrored = [](const Vector& p) { return Vector{p[0], -p[1], p[2]}; };
        const Vector was = mirrored(PlaceOf(stood, ObjectPlace(body, place)));
        const Vector here = PixelOf(chain.Now(), mirrored(place));
        const Vector there = PixelOf(chain.Before(), was);
        const Vector alone = PixelOf(chain.Before(), mirrored(place));
        moved += (std::hypot(there[0] - alone[0], there[1] - alone[1]) > 0.05) ? 1 : 0;
        const double apart = std::hypot(motions[pixel][0] - (there[0] - static_cast<double>(pixel % PICTURE_WIDTH)), motions[pixel][1] - (there[1] - static_cast<double>(pixel / PICTURE_WIDTH)));
        worst = std::max(worst, apart);
        off += (apart <= 0.05 && std::abs(motions[pixel][2] - (there[2] - here[2])) <= 0.01) ? 0 : 1;
      }
    });
    if (!ran) return false;
    const size_t records = mirrors - missed;
    const std::string text = std::format("The mirror's motion, {}{}{}: {} of {} records are off (the worst by {:.3f} pixel), {} show a place that moved by itself; {} pixels without a record", at.name, at.fault.empty() ? "" : ", ", at.fault, off, records, worst, moved, missed);
    const bool moves = at.kind == Kind::COMES ? moved == 0 : moved * 10 >= records * 9;
    Check(mirrors >= 200 && missed * 100 <= mirrors && moves && (at.fault.empty() ? off * 1000 <= records : off * 10 >= records), text);
    return true;
  }

  Stage* stage_;
  Gpu* gpu_ = nullptr;
  std::map<std::string, ComPtr<ID3D12Resource>> planes_;
};

}  // namespace tw_rt_pt
