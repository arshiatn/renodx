/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// A bounce point kept as a triangle of its body (R-2735; rt_body_place.hlsli, rt_pt_reservoir.hlsli) without a ray: S-1 its place and
// normal against the hit's, S-6 the factor of its move against solid angles worked out here from the corners alone, S-7 its light
// against the turned face's cosine, and the table's answers by its two flags. body_map and the instances are written here in the
// helper's layout (rt_body_map.h).

#pragma once

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <format>
#include <map>
#include <numeric>
#include <random>
#include <string>
#include <vector>

#include "../../src/games/twattila/dlaa_helper/rt_body_map.h"
#include "../tw_rt_pt/check.hpp"
#include "../tw_rt_pt/gpu.hpp"
#include "../tw_rt_pt/picture.hpp"
#include "../tw_rt_pt/temporal.hpp"

namespace tw_rt_pt {

// body_map's bytes: a table that knows no body, for `clusters` and `placed` numbers.
class BodyMap {
 public:
  BodyMap(uint32_t clusters, uint32_t placed) : words_((twattila::dlaa_helper::BODY_MAP_PLACED + (placed * twattila::dlaa_helper::BODY_PAIR_BYTES)) / 4) {
    using namespace twattila::dlaa_helper;
    for (uint32_t number = 0; number < clusters; ++number) Clear(BODY_CLUSTER | number);
    for (uint32_t number = 0; number < placed; ++number) Clear(number);
    words_[BODY_MAP_FIRST_CLUSTER_RECORD / 4] = words_[BODY_MAP_FIRST_PLACED / 4] = BODY_NONE;
  }
  uint32_t& Header(uint32_t bytes) { return words_[bytes / 4]; }
  uint32_t& NowOf(uint32_t last) { return words_[Pair(last)]; }
  uint32_t& LastOf(uint32_t now) { return words_[Pair(now) + 1]; }
  void Link(uint32_t last, uint32_t now) {
    NowOf(last) = now;
    LastOf(now) = last;
  }
  const std::vector<uint32_t>& Words() const { return words_; }

 private:
  static uint32_t Pair(uint32_t number) {
    using namespace twattila::dlaa_helper;
    return ((number & BODY_CLUSTER) != 0 ? BODY_MAP_CLUSTERS + ((number & ~BODY_CLUSTER) * BODY_PAIR_BYTES) : BODY_MAP_PLACED + (number * BODY_PAIR_BYTES)) / 4;
  }
  void Clear(uint32_t number) {
    NowOf(number) = twattila::dlaa_helper::BODY_NONE;
    LastOf(number) = twattila::dlaa_helper::BODY_STILL;
  }

  std::vector<uint32_t> words_;
};

class BodyTest {
 public:
  BodyTest(Gpu* gpu, const std::string& repository, std::string include) : gpu_(gpu), repository_(repository), units_(repository + "\\test\\tw_rt_pt_reuse\\body_units.hlsl"), include_(std::move(include)) {}

  void Run() {
    LibrarysText();
    Places();
    Table();
    Moves();
    Still();
  }

 private:
  using Point = std::array<double, 3>;
  using Pose = std::array<std::array<double, 4>, 3>;
  static constexpr uint32_t BODIES = 64;
  static constexpr uint32_t FACES = 12;
  static constexpr uint32_t FIRST_CLUSTER_RECORD = 100;
  static constexpr uint32_t CASES = 10'000;
  static constexpr const char* LAST_SCENE_WORDS = "PT_BODY_POINTS=3";

  struct Case {
    std::array<float, 3> receiver;
    uint32_t body;
    uint32_t face;
    uint32_t barycentrics;
    uint32_t back;
    uint32_t arriving;
  };
  // What a unit's kernel reads: the box's corners (record 1) and each body's as a compact cluster at its place, two sets of descs.
  struct Scene {
    std::array<ComPtr<ID3D12Resource>, 2> instances;
    ComPtr<ID3D12Resource> corners, records;
  };

  static double Dot(const Point& a, const Point& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); }
  static Point Less(const Point& a, const Point& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
  static Point Cross(const Point& a, const Point& b) { return {(a[1] * b[2]) - (a[2] * b[1]), (a[2] * b[0]) - (a[0] * b[2]), (a[0] * b[1]) - (a[1] * b[0])}; }
  static Point Unit(const Point& a) {
    const double length = std::sqrt(Dot(a, a));
    return {a[0] / length, a[1] / length, a[2] / length};
  }
  static Point At(const Pose& pose, const Point& p) {
    Point placed;
    for (size_t axis = 0; axis < 3; ++axis) placed[axis] = (pose[axis][0] * p[0]) + (pose[axis][1] * p[1]) + (pose[axis][2] * p[2]) + pose[axis][3];
    return placed;
  }
  // A box of 3 x 2.5 x 3 m, leaning 1 m along x: a stretched one's leaning faces turn unlike its edges.
  static std::array<Point, FACES * 3> Box() {
    std::array<Point, FACES * 3> corners;
    size_t count = 0;
    for (size_t axis = 0; axis < 3; ++axis) {
      for (const double side : {0., 1.}) {
        const auto corner = [&](double u, double v) {
          Point p;
          p[axis] = side;
          p[(axis + 1) % 3] = u;
          p[(axis + 2) % 3] = v;
          return Point{(3. * p[0]) + p[1], 2.5 * p[1], 3. * p[2]};
        };
        for (const auto& [u, v] : {std::array{0., 0.}, {1., 0.}, {1., 1.}, {0., 0.}, {1., 1.}, {0., 1.}}) corners[count++] = corner(u, v);
      }
    }
    return corners;
  }
  double Random(double low, double high) { return std::uniform_real_distribution<double>(low, high)(random_); }
  // Turned by `angle` about a random axis, stretched up to a fifth each way, as the kernels hold it (32-bit).
  Pose RandomPose(double reach, double angle, const Pose* from = nullptr) {
    const Point axis = Unit({Random(-1., 1.), Random(-1., 1.), Random(0.1, 1.)});
    const double s = std::sin(angle);
    const double c = std::cos(angle);
    Pose pose;
    for (size_t row = 0; row < 3; ++row) {
      for (size_t column = 0; column < 3; ++column) {
        const size_t third = 3 - row - column;
        double turned = ((1. - c) * axis[row] * axis[column]) + (row == column ? c : 0.);
        if (row != column) {
          turned += ((column == (row + 1) % 3) ? -1. : 1.) * axis[third] * s;
        }
        pose[row][column] = turned;
      }
    }
    Pose result = pose;
    for (size_t column = 0; column < 3; ++column) {
      const double stretch = Random(0.8, 1.2);
      for (size_t row = 0; row < 3; ++row) {
        result[row][column] = pose[row][column] * stretch;
        if (from != nullptr) {
          result[row][column] = 0.;
          for (size_t inner = 0; inner < 3; ++inner) result[row][column] += pose[row][inner] * (*from)[inner][column] * stretch;
        }
      }
    }
    for (size_t row = 0; row < 3; ++row) {
      result[row][3] = (from != nullptr ? (*from)[row][3] : 0.) + Random(-reach, reach);
      for (double& value : result[row]) value = static_cast<float>(value);
    }
    return result;
  }

  static void Mirror(Pose* last, Pose* now) {
    for (Pose* pose : {last, now}) {
      for (std::array<double, 4>& row : *pose) row[0] = -row[0];
    }
  }

  // The descs of `last` under `placed_last` 0 and of `now` under 1; the clusters stand as `now`, each one's first corner `torn` metres off.
  Scene Upload(const std::vector<Pose>& last, const std::vector<Pose>& now, float torn = 0.f) {
    std::vector<float> corners;
    const auto add = [&](const Point& p) {
      for (const double value : p) corners.push_back(static_cast<float>(value));
    };
    for (const Point& p : box_) add(p);
    std::vector<std::array<uint32_t, 4>> records(FIRST_CLUSTER_RECORD + BODIES);
    for (uint32_t body = 0; body < BODIES; ++body) {
      records[FIRST_CLUSTER_RECORD + body] = {0, (body + 1) * FACES, 0, 0};
      const size_t first = corners.size();
      for (const Point& p : box_) add(At(now[body], p));
      corners[first] += torn;
    }
    Scene scene;
    for (size_t set = 0; set < 2; ++set) {
      std::vector<D3D12_RAYTRACING_INSTANCE_DESC> descs(BODIES);
      for (uint32_t body = 0; body < BODIES; ++body) {
        const Pose& pose = (set == 0 ? last : now)[body];
        for (size_t row = 0; row < 3; ++row) {
          for (size_t column = 0; column < 4; ++column) descs[body].Transform[row][column] = static_cast<float>(pose[row][column]);
        }
        descs[body].InstanceID = 1;
        descs[body].InstanceMask = 255;
      }
      scene.instances[set] = gpu_->Upload(descs.data(), descs.size() * sizeof(descs[0]));
    }
    scene.corners = gpu_->Upload(corners.data(), corners.size() * 4);
    scene.records = gpu_->Upload(records.data(), records.size() * 16);
    corner_words_ = static_cast<UINT>(corners.size());
    record_count_ = static_cast<UINT>(records.size());
    return scene;
  }

  bool Dispatch(const std::vector<std::string>& unit, const Scene& scene, const BodyMap& map, uint32_t fault, uint32_t count, uint32_t groups, const std::array<float, 3>& eye = {}, uint32_t flags = twattila::dlaa_helper::PT_BODIES) {
    std::vector<std::string> defines = {"UNIFIED_PT", "PATH_REGIR"};
    if (std::ranges::find(unit, LAST_SCENE_WORDS) == unit.end()) {
      defines.emplace_back("PT_BODY_POINTS=1");
    }
    defines.insert(defines.end(), unit.begin(), unit.end());
    std::string name;
    for (const std::string& define : unit) name += define + " ";
    if (!kernels_.contains(name) && !gpu_->Compile(units_, include_, defines, &kernels_[name])) return false;
    const ComPtr<ID3D12Resource> table = gpu_->Upload(map.Words().data(), map.Words().size() * 4);
    std::map<std::string, Bound> bound = {
        {"body_map", {.resource = table.Get(), .elements = static_cast<UINT>(map.Words().size())}},
        {"scene_instances[0]", {.resource = scene.instances[0].Get(), .elements = BODIES * 16}},
        {"scene_instances[1]", {.resource = scene.instances[1].Get(), .elements = BODIES * 16}},
        {"position_pool", {.resource = scene.corners.Get(), .elements = corner_words_}},
        {"records", {.resource = scene.records.Get(), .format = DXGI_FORMAT_R32G32B32A32_UINT, .elements = record_count_}},
        {"body_counts", {.resource = counts_.Get(), .elements = COUNTS, .stride = 4}},
        {"body_rows", {.resource = rows_.Get(), .elements = CASES * 2, .stride = 16}},
        {"body_cases", {.resource = cases_.Get(), .elements = CASES, .stride = sizeof(Case)}},
        {"pt_reservoirs", {.resource = reservoirs_.Get(), .elements = PICTURE_PIXELS * 4, .stride = 64}}};
    twattila::dlaa_helper::PtFrame frame = {.width = PICTURE_WIDTH, .height = PICTURE_HEIGHT, .reconstructed = true, .lean = true};
    twattila::dlaa_helper::PtConstants constants = twattila::dlaa_helper::MakePtConstants(frame);
    constants.flags = flags;
    PathConstants paths;
    std::vector<uint8_t> path_bytes(1024);
    std::memcpy(path_bytes.data(), &paths, sizeof(paths));
    const std::array<float, 4> eye_row = {eye[0], eye[1], eye[2], (eye != std::array<float, 3>{}) ? 1.f : 0.f};
    std::memcpy(path_bytes.data() + 256, eye_row.data(), 16);
    const std::array<uint32_t, 4> unit_words = {BODIES, FACES, fault, count};
    const auto bytes = [](const auto& value) {
      const auto* first = reinterpret_cast<const uint8_t*>(&value);
      return std::vector<uint8_t>(first, first + sizeof(value));
    };
    return gpu_->Run(kernels_[name], bound, {{"g_Const", bytes(constants)}, {"Paths", path_bytes}, {"BodyUnits", bytes(unit_words)}}, {groups, 1, 1});
  }
  void Zero() {
    const std::vector<uint32_t> zeros(COUNTS);
    counts_ = gpu_->Writable(COUNTS * 4);
    const ComPtr<ID3D12Resource> upload = gpu_->Upload(zeros.data(), zeros.size() * 4);
    gpu_->List()->CopyBufferRegion(counts_.Get(), 0, upload.Get(), 0, COUNTS * 4);
    gpu_->Execute();
  }
  std::vector<uint32_t> Counts() {
    const std::vector<uint8_t> bytes = gpu_->ReadBuffer(counts_.Get(), COUNTS * 4);
    std::vector<uint32_t> counts(bytes.size() / 4);
    std::memcpy(counts.data(), bytes.data(), bytes.size());
    return counts;
  }
  std::vector<Row4> Rows() {
    const std::vector<uint8_t> bytes = gpu_->ReadBuffer(rows_.Get(), uint64_t{CASES} * 32);
    std::vector<Row4> rows(bytes.size() / 16);
    std::memcpy(rows.data(), bytes.data(), bytes.size());
    return rows;
  }
  static BodyMap Header(uint32_t placed_last) {
    BodyMap map(BODIES, BODIES);
    map.Header(twattila::dlaa_helper::BODY_MAP_FIRST_CLUSTER_RECORD) = FIRST_CLUSTER_RECORD;
    map.Header(twattila::dlaa_helper::BODY_MAP_FIRST_PLACED) = 0;
    map.Header(twattila::dlaa_helper::BODY_MAP_PLACED_LAST) = placed_last;
    return map;
  }

  // S-4: rt_pt_reservoir.hlsli holds none of the library's text, so the file it includes has to be the known one.
  void LibrarysText() {
    std::vector<uint8_t> text;
    if (FILE* file = std::fopen((include_ + "\\Rtxdi\\PT\\Reservoir.hlsli").c_str(), "rb"); file != nullptr) {
      text.resize(1u << 20);
      text.resize(std::fread(text.data(), 1, text.size(), file));
      std::fclose(file);
    }
    const auto known = [&] {
      uint64_t hash = 14695981039346656037ull;  // FNV-1a
      for (const uint8_t byte : text) hash = (hash ^ byte) * 1099511628211ull;
      return text.size() == 14936 && hash == 0xd2df7d5e3a531bbbull;
    };
    Check(known(), "S-4: RTXDI's PT\\Reservoir.hlsli is commit b67f61cd's");
    if (text.empty()) return;
    text[text.size() / 2] ^= 1u;
    Check(!known(), "S-4 control: one bit of it turned");
  }

  // S-1.
  void Places() {
    std::vector<Pose> last(BODIES);
    std::vector<Pose> now(BODIES);
    for (uint32_t body = 0; body < BODIES; ++body) {
      last[body] = RandomPose(900., Random(0., 3.));
      now[body] = RandomPose(0.3, 0.05, &last[body]);
      if (body % 4 == 3) Mirror(&last[body], &now[body]);
    }
    const Scene scene = Upload(last, now);
    reservoirs_ = gpu_->Writable(uint64_t{PICTURE_PIXELS} * 4 * 64);
    rows_ = gpu_->Writable(uint64_t{CASES} * 32);
    cases_ = gpu_->Writable(CASES * sizeof(Case));
    constexpr uint32_t GROUPS = 16'384;  // of 64 hits
    struct Row {
      const char* what;
      uint32_t placed_last;
      uint32_t fault;
      bool good;
    };
    for (const Row& row : {Row{"from the map's origin", 1, 0, true}, Row{"control: the next triangle", 1, 1, false}, Row{"control: last frame's matrix", 0, 0, false}, Row{"control: the normal's side turned", 1, 2, false}}) {
      Zero();
      if (!Dispatch({"BODY_HITS"}, scene, Header(row.placed_last), row.fault, 0, GROUPS)) return Check(false, "S-1: the pass");
      const std::vector<uint32_t> counts = Counts();
      const bool same = counts[0] == 0 && counts[1] == 0 && counts[2] == GROUPS * 64;
      Check(same == row.good, std::format("S-1 {}: of {} hits {} places and {} normals are apart, the farthest by {:.3f} of what is allowed", row.what, counts[2], counts[0], counts[1], counts[3] / 1000.));
    }
    // A cluster's garbage triangle is out of the structure and its corners stand as they came: no kept point has a place on it.
    {
      const Scene torn = Upload(last, now, 250.f);
      Zero();
      if (!Dispatch({"BODY_HITS"}, torn, Header(1), 0, 0, GROUPS)) return Check(false, "S-1: the pass");
      const std::vector<uint32_t> counts = Counts();
      const double share = counts[0] / (GROUPS * 64. / (2 * FACES));  // half of the hits are clusters'
      Check(share > 0.95 && share < 1.05 && counts[2] == GROUPS * 64, std::format("S-1 a torn triangle a cluster: {} of {} hits without a place, {:.3f} of those on them", counts[0], counts[2], share));
    }
    // The hit from the eye, as the paths take it: other bodies and other hits, the limit counted (body_units.hlsl).
    const std::mt19937 kept = random_;
    random_.seed(2735);
    for (uint32_t body = 0; body < BODIES; ++body) {
      last[body] = RandomPose(900., Random(0., 3.));
      now[body] = RandomPose(0.3, 0.05, &last[body]);
      if (body % 4 == 3) Mirror(&last[body], &now[body]);
    }
    random_ = kept;
    const Scene other = Upload(last, now);
    for (const Row& row : {Row{"from the eye", 1, 0, true}, Row{"from the eye, control: the next triangle", 1, 1, false}, Row{"from the eye, control: last frame's matrix", 0, 0, false}}) {
      Zero();
      if (!Dispatch({"BODY_HITS"}, other, Header(row.placed_last), row.fault, 4'242, GROUPS, {812.3f, 41.7f, -655.1f})) return Check(false, "S-1: the pass");
      const std::vector<uint32_t> counts = Counts();
      const bool same = counts[4] == 0 && counts[1] == 0 && counts[2] == GROUPS * 64;
      Check(same == row.good, std::format("S-1 {}: of {} hits {} places and {} normals are apart, the farthest by {:.3f} of the counted roundings", row.what, counts[2], counts[4], counts[1], counts[5] / 1000.));
    }
  }

  // The table by its two flags, 1,000 numbers of both kinds.
  void Table() {
    using namespace twattila::dlaa_helper;
    constexpr uint32_t NUMBERS = 1'000;
    BodyMap map(NUMBERS / 2, NUMBERS / 2);
    const auto number = [](uint32_t index) { return ((index & 1u) != 0 ? BODY_CLUSTER : 0u) | (index >> 1); };
    const auto any = [&] { return std::array{BODY_NONE, BODY_STILL, static_cast<uint32_t>(Random(0., 500.))}[static_cast<size_t>(Random(0., 2.999))]; };
    for (uint32_t index = 0; index < NUMBERS; ++index) {
      const uint32_t now = any();
      map.NowOf(number(index)) = (now == BODY_STILL) ? BODY_NONE : now;
      map.LastOf(number(index)) = any();
    }
    const std::vector<Pose> poses(BODIES);
    const Scene scene = Upload(poses, poses);
    for (const uint32_t flags : {PT_BODIES_SAME_SCENE, PT_BODIES, 0u, PT_BODIES | PT_BODIES_SAME_SCENE}) {
      Zero();
      if (!Dispatch({"BODY_TABLE"}, scene, map, 0, NUMBERS, (NUMBERS + 63) / 64, {}, flags)) return Check(false, "The table: the pass");
      const std::vector<uint32_t> counts = Counts();
      uint32_t off = 0;
      for (uint32_t index = 0; index < NUMBERS; ++index) {
        const uint32_t own = number(index);
        uint32_t now = BODY_NONE;
        uint32_t last = BODY_NONE;
        if ((flags & PT_BODIES_SAME_SCENE) != 0) {
          now = last = own;
        } else if ((flags & PT_BODIES) != 0) {
          now = map.NowOf(own);
          last = map.LastOf(own);
        }
        if (map.LastOf(own) == BODY_STILL) {
          last = BODY_STILL;
        }
        off += (counts[index * 2] != now || counts[(index * 2) + 1] != last) ? 1 : 0;
      }
      Check(off == 0, std::format("The table, flags {}: {} of {} numbers have another answer", flags, off, NUMBERS));
    }
  }

  // S-6 and S-7: 10,000 points over three frames, the bodies turned, moved and stretched and renumbered in each, the receivers moving.
  void Moves() {
    std::array<std::vector<Pose>, 3> poses;                 // by the body, whatever its number
    std::array<std::array<uint32_t, BODIES>, 3> numbers;  // a body's in each frame
    for (std::vector<Pose>& frame : poses) frame.resize(BODIES);
    for (uint32_t body = 0; body < BODIES; ++body) {
      poses[0][body] = RandomPose(12., Random(0., 3.));
      poses[1][body] = RandomPose(0.3, 0.25, &poses[0][body]);
      poses[2][body] = RandomPose(0.3, 0.25, &poses[1][body]);
    }
    for (auto& frame : numbers) {
      std::iota(frame.begin(), frame.end(), 0u);
      std::ranges::shuffle(frame, random_);
    }
    const auto by_number = [&](size_t frame) {
      std::vector<Pose> ordered(BODIES);
      for (uint32_t body = 0; body < BODIES; ++body) ordered[numbers[frame][body]] = poses[frame][body];
      return ordered;
    };
    struct Kept {
      uint32_t body;
      std::array<double, 2> barycentrics;
      std::array<Point, 3> receivers;
      double side;
    };
    std::vector<Kept> points;
    std::array<std::vector<Case>, 3> cases;
    const auto corner = [&](size_t frame, const Kept& point, uint32_t face, double u, double v) {
      Point p;
      for (size_t axis = 0; axis < 3; ++axis) p[axis] = (box_[face * 3][axis] * (1. - u - v)) + (box_[(face * 3) + 1][axis] * u) + (box_[(face * 3) + 2][axis] * v);
      return At(poses[frame][point.body], p);
    };
    const auto normal = [&](size_t frame, const Kept& point, uint32_t face) {
      const Point origin = corner(frame, point, face, 0., 0.);
      const Point n = Unit(Cross(Less(corner(frame, point, face, 1., 0.), origin), Less(corner(frame, point, face, 0., 1.), origin)));
      return Point{n[0] * point.side, n[1] * point.side, n[2] * point.side};
    };
    std::vector<uint32_t> faces;
    while (points.size() < CASES) {
      const auto body = static_cast<uint32_t>(Random(0., BODIES - 0.001));
      const auto face = static_cast<uint32_t>(Random(0., FACES - 0.001));
      const uint32_t u = static_cast<uint32_t>(Random(1'000., 30'000.));
      const uint32_t v = static_cast<uint32_t>(Random(1'000., 30'000.));
      Kept point = {.body = body, .barycentrics = {u / 65535., v / 65535.}, .side = Random(0., 1.) < 0.5 ? -1. : 1.};
      const Point place = corner(0, point, face, point.barycentrics[0], point.barycentrics[1]);
      for (size_t axis = 0; axis < 3; ++axis) point.receivers[0][axis] = static_cast<float>(place[axis] + Random(-6., 6.));
      for (size_t frame = 1; frame < 3; ++frame) {
        for (size_t axis = 0; axis < 3; ++axis) point.receivers[frame][axis] = static_cast<float>(point.receivers[frame - 1][axis] + Random(-0.2, 0.2));
      }
      // Seen from its receiver in all three frames, half a metre away or more.
      bool seen = true;
      for (size_t frame = 0; frame < 3 && seen; ++frame) {
        const Point way = Less(point.receivers[frame], corner(frame, point, face, point.barycentrics[0], point.barycentrics[1]));
        seen = Dot(way, way) > 0.25 && Dot(Unit(way), normal(frame, point, face)) > 0.05;
      }
      if (!seen) continue;
      const auto arriving = static_cast<uint32_t>(random_());
      for (size_t frame = 0; frame < 3; ++frame) {
        cases[frame].push_back({.receiver = {static_cast<float>(point.receivers[frame][0]), static_cast<float>(point.receivers[frame][1]), static_cast<float>(point.receivers[frame][2])}, .body = numbers[frame][body], .face = face,
                                .barycentrics = u | (v << 16), .back = point.side < 0. ? 1u : 0u, .arriving = arriving});
      }
      faces.push_back(face);
      points.push_back(point);
    }
    // The solid angle of a small triangle round the point (Van Oosterom and Strackee 1983).
    const auto angle = [&](size_t index, size_t frame) {
      const auto& [u, v] = points[index].barycentrics;
      std::array<Point, 3> r;
      const std::array<std::array<double, 2>, 3> around = {{{-0.001, -0.001}, {0.002, -0.001}, {-0.001, 0.002}}};
      for (size_t at = 0; at < 3; ++at) r[at] = Unit(Less(corner(frame, points[index], faces[index], u + around[at][0], v + around[at][1]), points[index].receivers[frame]));
      return 2. * std::atan2(std::abs(Dot(r[0], Cross(r[1], r[2]))), 1. + Dot(r[0], r[1]) + Dot(r[1], r[2]) + Dot(r[2], r[0]));
    };
    std::array<std::vector<double>, 3> angles;
    for (size_t frame = 0; frame < 3; ++frame) {
      for (size_t index = 0; index < CASES; ++index) angles[frame].push_back(angle(index, frame));
    }
    std::array<Scene, 3> scenes;
    std::array<BodyMap, 3> maps = {Header(1), Header(1), Header(1)};
    for (size_t frame = 0; frame < 3; ++frame) {
      scenes[frame] = Upload(by_number(frame == 0 ? 0 : frame - 1), by_number(frame));
      for (uint32_t body = 0; body < BODIES; ++body) maps[frame].Link(frame == 0 ? numbers[0][body] : numbers[frame - 1][body], numbers[frame][body]);
    }
    struct Arm {
      const char* what;
      std::vector<std::string> defines;
      uint32_t fault = 0;
      bool factor_good = true;
      bool light_good = true;
      bool judge_factor = true;
      bool judge_light = true;
    };
    for (const Arm& arm : {Arm{.what = "as built"}, Arm{.what = "control: upside down", .fault = 1, .factor_good = false, .judge_light = false}, Arm{.what = "control: 1", .fault = 2, .factor_good = false, .judge_light = false},
                           Arm{.what = "control: the stored term not renewed", .defines = {"BODY_TERM_KEPT"}, .factor_good = false, .judge_light = false},
                           Arm{.what = "control: without the area", .defines = {"MUTANT_BODY_NO_AREA"}, .factor_good = false, .judge_light = false},
                           Arm{.what = "control: last frame's normal", .defines = {"MUTANT_BODY_LAST_NORMAL"}, .factor_good = false, .light_good = false},
                           Arm{.what = "control: rcWiPdf not renewed", .defines = {"MUTANT_BODY_SHARE_KEPT"}, .light_good = false, .judge_factor = false},
                           Arm{.what = "in the words with its light", .defines = {LAST_SCENE_WORDS}}, Arm{.what = "in those words, control: last frame's normal", .defines = {LAST_SCENE_WORDS, "MUTANT_BODY_LAST_NORMAL"}, .factor_good = false, .light_good = false}}) {
      size_t factors = 0;
      size_t lights = 0;
      size_t judged = 0;
      size_t behind = 0;
      size_t bits = 0;
      double worst_factor = 0.;
      double worst_light = 0.;
      std::vector<Row4> before;
      std::vector<Point> directions(CASES);
      for (size_t frame = 0; frame < 3; ++frame) {
        cases_ = gpu_->Upload(cases[frame].data(), cases[frame].size() * sizeof(Case));
        std::vector<std::string> defines = arm.defines;
        if (frame == 0) {
          std::erase_if(defines, [](const std::string& define) { return define != LAST_SCENE_WORDS; });
          defines.emplace_back("BODY_FIRST");
        }
        if (!Dispatch(defines, scenes[frame], maps[frame], arm.fault, CASES, (CASES + 63) / 64)) return Check(false, "S-6: the pass");
        const std::vector<Row4> rows = Rows();
        for (size_t index = 0; index < CASES; ++index) {
          if (frame == 0) {
            const Row4& direction = rows[(index * 2) + 1];
            directions[index] = {direction[0], direction[1], direction[2]};
            continue;
          }
          const double exact = angles[frame][index] / angles[frame - 1][index];
          const double off = std::abs((rows[index * 2][0] / exact) - 1.);
          worst_factor = std::max(worst_factor, off);
          factors += (off <= 0.01) ? 0 : 1;
          const double here = Dot(directions[index], normal(frame, points[index], faces[index]));
          const double there = Dot(directions[index], normal(frame - 1, points[index], faces[index]));
          const double light = rows[(index * 2) + 1][0];
          const double kept = (frame == 1) ? 1. : before[(index * 2) + 1][0];
          if (here > 0.05 && there > 0.05 && kept > 0.) {
            const double turned = std::abs((light / kept / (here / there)) - 1.);
            worst_light = std::max(worst_light, turned);
            lights += (turned <= 0.001) ? 0 : 1;
            ++judged;
          } else if (here < -1e-5 && there > 0.05) {
            lights += (light == 0.) ? 0 : 1;
            ++behind;
          }
          bits += (rows[index * 2][2] != 0.f) ? 1 : 0;
        }
        before = rows;
      }
      if (arm.judge_factor) {
        Check((factors == 0) == arm.factor_good, std::format("S-6 {}: {} of {} factors over 1 % off the solid angles', the worst {:.4f} %", arm.what, factors, CASES * 2, 100. * worst_factor));
      }
      if (arm.judge_light) {
        Check((lights == 0 && bits == 0 && judged >= 1'000 && behind >= 50) == arm.light_good,
              std::format("S-7 {}: {} of {} lights off the cosines' (the worst {:.4f} %; {} more behind the face), {} with other bits for a second reader", arm.what, lights, judged, 100. * worst_light, behind, bits));
      }
    }
  }

  // S-2: no placed thing and no numbered cluster: eight whole frames as they ship, the three arrays of paths and the picture byte
  // for byte those of the kernels without bodies. Control: the box is a placed thing.
  void Still() {
    Picture picture(gpu_, repository_, include_);
    if (!picture.Create()) return Check(false, "S-2: the picture's scene");
    std::vector<D3D12_RAYTRACING_INSTANCE_DESC> descs(2);  // the ground and the box as Picture::BuildTopLevel places them
    for (size_t mesh = 0; mesh < descs.size(); ++mesh) {
      descs[mesh].InstanceID = static_cast<UINT>(mesh);
      for (size_t axis = 0; axis < 3; ++axis) descs[mesh].Transform[axis][axis] = 1.f;
    }
    const ComPtr<ID3D12Resource> instances = gpu_->Upload(descs.data(), descs.size() * sizeof(descs[0]));
    const auto play = [&](const std::vector<std::string>& defines, bool box_placed) {
      BodyMap map(1, 2);
      if (box_placed) {
        map.Header(twattila::dlaa_helper::BODY_MAP_FIRST_PLACED) = 1;
        map.Link(1, 1);
      }
      const ComPtr<ID3D12Resource> table = gpu_->Upload(map.Words().data(), map.Words().size() * 4);
      picture.module_defines = defines;
      picture.added["body_map"] = {.resource = table.Get(), .elements = static_cast<UINT>(map.Words().size())};
      for (const char* set : {"scene_instances[0]", "scene_instances[1]"}) picture.added[set] = {.resource = instances.Get(), .elements = 32};
      Chain chain(&picture);
      chain.frame.arm = PtArm::SHIPPED;
      chain.frame.lean = false;
      chain.change = [](PtConstants* constants) { constants->flags |= twattila::dlaa_helper::PT_BODIES; };
      chain.Restart(500);
      std::vector<uint8_t> kept;
      const auto keep = [&](const auto& values) {
        const auto* first = reinterpret_cast<const uint8_t*>(values.data());
        kept.insert(kept.end(), first, first + (values.size() * sizeof(values[0])));
      };
      const PictureCamera camera = PictureCameraAt({-2., 3.1, -9.}, 0.15, -0.12);
      for (uint32_t frame = 0; frame < 8; ++frame) {
        if (!chain.WholeFrame(camera)) return std::vector<uint8_t>{};
        keep(picture.Bounce());
      }
      for (const uint32_t slot : {0u, 1u, 2u}) keep(picture.Reservoirs(slot));
      return kept;
    };
    // As the builds are the driver fuses other products into other sums in two sources, the last bit of a number: printed. Judged: both
    // in strict order, where the same sums are the same bits.
    std::vector<uint8_t> base;
    const auto apart = [&](const std::vector<uint8_t>& other) {
      std::string text;
      for (size_t part = 0; part < 11; ++part) {  // eight pictures, three arrays
        const size_t first = (part < 8) ? part * PICTURE_PIXELS * 16 : PICTURE_PIXELS * ((8 * 16) + ((part - 8) * 64));
        const size_t size = PICTURE_PIXELS * ((part < 8) ? 16 : 64);
        size_t pixels = 0;
        for (size_t at = first; at < std::min(first + size, base.size()); at += size / PICTURE_PIXELS) pixels += (std::memcmp(&base[at], &other[at], size / PICTURE_PIXELS) != 0) ? 1 : 0;
        text += std::format(" {}", pixels);
      }
      return text;
    };
    struct Row {
      const char* what;
      bool strict;
      bool box_placed;
      bool judged;
    };
    for (const Row& row : {Row{"as the builds are", false, false, false}, Row{"in strict order, nothing that can move", true, false, true}, Row{"control, in strict order, the box a placed thing", true, true, true}}) {
      std::vector<std::string> defines;
      if (row.strict) {
        defines.emplace_back(STRICT_DEFINE);
      }
      base = play(defines, false);
      defines.emplace_back("PT_BODY_POINTS=1");
      const std::vector<uint8_t> other = play(defines, row.box_placed);
      if (base.empty() || other.size() != base.size()) return Check(false, "S-2: the passes");
      size_t differ = 0;
      for (size_t byte = 0; byte < base.size(); ++byte) differ += (base[byte] != other[byte]) ? 1 : 0;
      // The first picture's light (one frame: the same paths but for the rounding).
      double worst = 0.;
      double sum = 0.;
      double other_sum = 0.;
      for (size_t at = 0; at < PICTURE_PIXELS * 16; at += 16) {
        std::array<float, 3> light;
        std::array<float, 3> beside;
        std::memcpy(light.data(), &base[at], 12);
        std::memcpy(beside.data(), &other[at], 12);
        sum += light[0];
        other_sum += beside[0];
        if (light[0] > 0.f) {
          worst = std::max(worst, std::abs((double{beside[0]} / light[0]) - 1.));
        }
      }
      const std::string text = std::format("S-2 {}: {} of {} bytes of eight pictures and three arrays of paths differ from the kernels without bodies; pixels in each:{}; the first picture's light x {:.7f}, a pixel's at most {:.2e} apart", row.what, differ, base.size(), apart(other), other_sum / sum, worst);
      if (row.judged) {
        Check(std::isfinite(sum) && std::isfinite(other_sum) && (differ == 0) != row.box_placed, text);
      } else {
        std::printf("     %s\n", text.c_str());
      }
    }
  }

  static constexpr uint32_t COUNTS = 2'048;
  Gpu* gpu_;
  std::string repository_;
  std::string units_;
  std::string include_;
  std::mt19937 random_{1223};
  std::array<Point, FACES * 3> box_ = Box();
  std::map<std::string, Kernel> kernels_;
  UINT corner_words_ = 0;
  UINT record_count_ = 0;
  ComPtr<ID3D12Resource> counts_, rows_, cases_, reservoirs_;
};

}  // namespace tw_rt_pt
