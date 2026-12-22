/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The two reviews' own faults (12-22), for the self test: included by tests.cpp inside its namespace, before SelfTest.
//   Crowds        made crowds whose pairs are known, through Pair itself: none may be sure and wrong. A volley, places that are no
//                 number and ranks that slide past their neighbours' places are nobody's; a step of 0.05 s or a stall is refused.
//   MotionPlants  the recorded motion changed here and there, through Judge itself: a wrong one fails its bar, a right one that
//                 is stored in 16 bits or moves by a little passes.

struct Crowd {
  std::vector<std::vector<Double3>> before;  // an instance's vertices
  std::vector<std::vector<Double3>> now;     // the same instance's
};

static Shot CrowdShot(const std::vector<std::vector<Double3>>& instances, const std::vector<size_t>& order, double time) {
  Shot shot;
  shot.camera.c = CameraAt(10);
  shot.camera.c[26 * 4] = static_cast<float>(time);
  shot.camera.valid = true;
  shot.draws.push_back({.shader = 1, .key = "thing", .vertices = instances[0].size(), .instances = order.size()});
  for (const size_t index : order) {
    for (const auto& place : instances[index]) {
      const auto clip = [&](size_t row) {
        return static_cast<float>((shot.camera.Row(row, 0) * place[0]) + (shot.camera.Row(row, 1) * place[1]) + (shot.camera.Row(row, 2) * place[2]) + shot.camera.Row(row, 3));
      };
      shot.clip.push_back({clip(0), clip(1), clip(2), clip(3)});
    }
  }
  return shot;
}

// A walking man, 48 vertices: body, head, arms and legs that swing by `phase`.
static std::vector<Double3> Man(const Double3& at, double heading, double phase, double stride) {
  std::vector<Double3> vertices;
  for (int index = 0; index < 48; ++index) {
    const double along = double(index % 8) / 7.0;
    const double swing = stride * along * std::sin(phase);
    const std::array<Double3, 6> parts = {{{-0.2 + (0.4 * along), 1.0 + (0.4 * along), 0.0},
                                           {0.1 * along, 1.5 + (0.25 * along), 0.0},
                                           {-0.3, 1.4 - (0.6 * along), 0.6 * swing},
                                           {0.3, 1.4 - (0.6 * along), -0.6 * swing},
                                           {-0.12, 0.9 * (1.0 - along), -swing},
                                           {0.12, 0.9 * (1.0 - along), swing}}};
    const auto& [side, up, ahead] = parts[index / 8];
    vertices.push_back({at[0] + (side * std::cos(heading)) + (ahead * std::sin(heading)), at[1] + up + (0.03 * std::cos(2.0 * phase)),
                        at[2] - (side * std::sin(heading)) + (ahead * std::cos(heading))});
  }
  return vertices;
}

static bool Crowds() {
  constexpr double STEP = 1.0 / 30.0;
  constexpr double TURN = 6.28318;
  std::mt19937 random(7);
  const auto uniform = [&](double low, double high) { return std::uniform_real_distribution<double>(low, high)(random); };
  bool right = true;
  // The crowd's sure pairs: `least` to `most` of them, none wrong. `mixed`: the first frame has them in another order.
  const auto pair = [&](const char* what, const Crowd& crowd, bool mixed, size_t least, size_t most) {
    std::vector<size_t> second(crowd.now.size());
    for (size_t index = 0; index < second.size(); ++index) second[index] = index;
    auto first = second;
    if (mixed) std::shuffle(first.begin(), first.end(), std::mt19937(3));
    std::vector<size_t> row_of(first.size());
    for (size_t row = 0; row < first.size(); ++row) row_of[first[row]] = row;
    const Shot a = CrowdShot(crowd.before, first, 100.0);
    const Shot b = CrowdShot(crowd.now, second, 100.0 + STEP);
    const Pairs pairs = Pair(a, b, Reach(a, b).value());
    const size_t vertices = crowd.now[0].size();
    size_t wrong = 0;
    for (size_t index = 0; index < second.size(); ++index) {
      wrong += (pairs.words[index] == 2 && std::memcmp(&a.clip[row_of[index] * vertices], &pairs.before[index * vertices], vertices * sizeof(Float4)) != 0) ? 1 : 0;
    }
    const bool fits = wrong == 0 && pairs.sure >= least && pairs.sure <= most;
    std::printf("%s %s: %zu things, %zu sure (%zu by order), %zu wrong, %zu alone, %zu several\n", (fits ? "crowd" : "FAIL crowd"), what, second.size(), pairs.sure, pairs.ordered, wrong,
                pairs.alone, pairs.several);
    right = right && fits;
  };
  // 12 files 1.0 m apart, 20 ranks 1.2 m apart, 1.5 m/s, each man its own phase.
  Crowd unit;
  for (int man = 0; man < 240; ++man) {
    const Double3 at = {294.0 + (man % 12) + uniform(-0.1, 0.1), 0.0, 208.0 + (1.2 * (man / 12)) + uniform(-0.1, 0.1)};
    const double phase = uniform(0, TURN);
    unit.before.push_back(Man(at, 0.0, phase, 0.35));
    unit.now.push_back(Man({at[0], 0.0, at[2] + (1.5 * STEP)}, 0.0, phase + (0.9 * TURN * STEP), 0.35));
  }
  pair("a unit that walks", unit, true, 230, 240);
  auto holes = unit;
  for (auto* side : {&holes.before, &holes.now}) {
    for (size_t man = 0; man < 60; ++man) (*side)[man][6][0] = std::numeric_limits<double>::quiet_NaN();  // one of the places looked at
  }
  pair("a unit, 60 of its men with a place that is no number", holes, true, 0, 180);
  // At least 0.45 m apart, each its own way.
  Crowd melee;
  std::vector<Double3> places;
  while (places.size() < 240) {
    const Double3 at = {uniform(294, 306), 0.0, uniform(208, 220)};
    if (std::ranges::any_of(places, [&](const Double3& other) { return std::hypot(at[0] - other[0], at[2] - other[2]) < 0.45; })) continue;
    places.push_back(at);
    const double heading = uniform(0, TURN);
    const double way = uniform(0, 3) * STEP;
    const double phase = uniform(0, TURN);
    melee.before.push_back(Man(at, heading, phase, 0.3));
    melee.now.push_back(Man({at[0] + (way * std::sin(heading)), 0.0, at[2] + (way * std::cos(heading))}, heading + (uniform(-3, 3) * STEP), phase + (0.9 * TURN * STEP), 0.3));
  }
  pair("a melee", melee, true, 100, 240);
  pair("a melee in one order", melee, false, 100, 240);
  // Small equal things that all move by one step.
  const auto rigid = [&](size_t count, const auto& place, const Double3& moved) {
    Crowd crowd;
    for (size_t index = 0; index < count; ++index) {
      const Double3 at = place(index);
      std::vector<Double3> before;
      std::vector<Double3> now;
      for (int vertex = 0; vertex < 12; ++vertex) {
        before.push_back({at[0] + (0.02 * (vertex % 3)), at[1] - (0.02 * (vertex / 3)), at[2] + (0.03 * vertex)});
        now.push_back({before.back()[0] + moved[0], before.back()[1] + moved[1], before.back()[2] + moved[2]});
      }
      crowd.before.push_back(before);
      crowd.now.push_back(now);
    }
    return crowd;
  };
  const auto volley = rigid(600, [&](size_t) { return Double3{uniform(290, 310), uniform(3, 7), uniform(210, 230)}; }, {0.0, -8.0 * STEP, 54.0 * STEP});
  pair("a volley, 55 m/s", volley, true, 0, 0);
  pair("a volley in one order", volley, false, 0, 0);
  // 2,500 on 12 x 12 m: by their order but for the few that stand in one another; without it hardly any.
  const auto grass = rigid(2500, [&](size_t) { return Double3{uniform(294, 306), 0.0, uniform(208, 220)}; }, {0.013, 0.0, 0.0});
  pair("grass in one order", grass, false, 2400, 2500);
  pair("grass in another order", grass, true, 0, 100);
  // A row 0.3 m apart that slides by 0.2 m: the nearest is the neighbour's place, the order says so.
  const auto row = rigid(40, [](size_t index) { return Double3{294.0 + (0.3 * double(index)), 0.0, 212.0}; }, {0.2, 0.0, 0.0});
  pair("a row that slides past its neighbours' places", row, false, 0, 1);
  for (const double step : {0.05, 0.8, 10.0, -0.1}) {
    const auto reach = Reach(CrowdShot(row.before, {0}, 100.0), CrowdShot(row.now, {0}, 100.0 + step));
    right = right && !reach.has_value();
  }
  return right;
}

static float Halved(float value) {  // to a half toward zero, as the runtime stores one
  return (std::abs(value) < 6.1035156e-5f) ? 0.f : std::bit_cast<float>(std::bit_cast<uint32_t>(value) & 0xFFFFE000u);
}

static bool MotionPlants(const Judged& judged, const Given& recorded, const Scene& scene) {
  const auto& a = judged.a;
  const auto& b = judged.b;
  const auto& pairs = judged.pairs;
  const auto& truth = judged.truth;
  const std::set<uint32_t> posts = {scene.kinds[4].hash};
  const float jitter_x = static_cast<float>((a.camera.Jitter(0) - b.camera.Jitter(0)) * 0.5 * b.width);
  const float jitter_y = static_cast<float>((a.camera.Jitter(1) - b.camera.Jitter(1)) * -0.5 * b.height);
  bool right = true;
  // `bar`: what has to fail; empty: nothing.
  const auto show = [&](const char* what, const Truth& of, const Given& given, const std::set<uint32_t>& allowed, const std::string& bar, const Pairs& own) {
    const Verdict verdict = Judge(a, b, own, of, given, allowed, false);
    const bool fits = bar.empty() ? verdict.failed.empty() : verdict.failed.contains(bar);
    PrintVerdict(std::string(fits ? "" : "FAIL ") + (bar.empty() ? "RIGHT " : "CONTROL ") + what, verdict);
    right = right && fits;
  };
  const auto of_kind = [&](size_t at, size_t kind) { return truth.instance[at] != 0 && pairs.shaders[truth.instance[at] - 1] == scene.kinds[kind].hash; };
  const auto change = [](Given given, const auto& where, const auto& how) {
    for (size_t at = 0; at < given.motion.size(); ++at) {
      if (where(at)) how(&given.motion[at]);
    }
    return given;
  };
  const auto known = [&](size_t at) { return recorded.motion[at].z == 2.f; };
  const auto surface = [&](size_t at) { return b.depth[at] < 1.f; };
  const auto nonsense = [](Float4* texel) { *texel = {500.f, -500.f, texel->z, 0.f}; };
  const auto jittered = [&](Float4* texel) { *texel = {texel->x + jitter_x, texel->y + jitter_y, texel->z, 0.f}; };
  show("half a pixel off", truth, change(recorded, known, [](Float4* texel) { texel->x += 0.5f; }), posts, "G1", pairs);
  show("the jitter left in", truth, change(recorded, known, jittered), posts, "G1", pairs);
  show("nonsense where nobody is sure", truth, change(recorded, [&](size_t at) { return of_kind(at, 4); }, nonsense), {}, std::format("G4 {:08X}", scene.kinds[4].hash), pairs);
  Given finished = {.motion = truth.motion, .finished = true};
  for (size_t at = 0; at < finished.motion.size(); ++at) {
    const auto sky = SkyMotion(a, b, static_cast<UINT>(at % b.width), static_cast<UINT>(at / b.width));
    finished.motion[at] = surface(at) ? Float4{truth.motion[at].x, truth.motion[at].y, 0.f, 0.f} : Float4{static_cast<float>(sky[0]), static_cast<float>(sky[1]), 0.f, 0.f};
  }
  show("a finished motion", truth, finished, posts, "", pairs);
  show("finished, nonsense in the sky", truth, change(finished, [&](size_t at) { return !surface(at); }, nonsense), posts, "G2 the sky", pairs);
  show("finished, the jitter left in", truth, change(finished, surface, jittered), posts, "G2", pairs);
  show("finished, y up", truth, change(finished, surface, [](Float4* texel) { texel->y = -texel->y; }), posts, "G2", pairs);
  {
    // Every instance with under 500 pixels is a shader of its own, and all of them are wrong.
    std::map<uint32_t, size_t> pixels;
    for (size_t at = 0; at < truth.instance.size(); ++at) {
      if (truth.instance[at] != 0 && truth.word[at] == 2.f) ++pixels[truth.instance[at]];
    }
    Pairs split = pairs;
    size_t together = 0;
    for (const auto& [instance, count] : pixels) {
      if (count >= 500) continue;
      split.shaders[instance - 1] = 0xF0000000u + instance;
      together += count;
    }
    std::printf("small shaders: %zu pixels together\n", together);
    right = right && together >= 2000;
    show("finished, nonsense on many small shaders", truth, change(finished, [&](size_t at) { return truth.instance[at] != 0 && split.shaders[truth.instance[at] - 1] >= 0xF0000000u; }, nonsense),
         posts, "G3 the small ones", split);
  }
  // The truth itself moved by `more` for one kind.
  const auto moved = [&](size_t kind, float more) {
    Truth other = truth;
    for (size_t at = 0; at < other.motion.size(); ++at) {
      if (!of_kind(at, kind)) continue;
      other.motion[at].x += more;
      other.motion[at].z -= more;
    }
    return other;
  };
  for (const float more : {150.f, 300.f}) {
    show("motion stored in 16 bits, men faster", moved(1, more), change(recorded, [&](size_t at) { return of_kind(at, 1); },
                                                                       [more](Float4* texel) { *texel = {Halved(texel->x + more), Halved(texel->y), texel->z, 0.f}; }),
         posts, "", pairs);
  }
  const uint32_t standing = scene.kinds[0].hash;
  show("things slide by 0.2 px, nothing written", moved(0, 0.2f), recorded, posts, std::format("G3 {:08X}", standing), pairs);
  show("things slide by 0.2 px, nothing written, allowed", moved(0, 0.2f), recorded, {scene.kinds[4].hash, standing}, "", pairs);
  return right;
}
