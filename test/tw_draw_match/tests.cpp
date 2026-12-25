// twattila/draw_match.hpp's match against pasts worked out by hand (written before the code ran), no device. One unit a metre, reach 3.
// Each row: a cast in two frames, and for each draw of this frame what it was; then once more with the draws that equal a past known
// before (stands_as), the same answers (a twin of one that stands: stands). Planted faults (run.ps1 -Fault), each red: the pairs taken in
// draw order, no poses, a reach of 30, the material left out, the past of a draw known before still free.
#include "draw_match.hpp"

#include <algorithm>
#include <cstdio>
#include <optional>
#include <string>

namespace match = twattila::draw_match;
using match::Motion;

struct Thing {
  uint64_t mesh = 1;
  uint64_t material = 1;
  match::Vector place = {};       // of the matrix, or of the bones with `in_bones`
  bool skinned = false;
  bool in_bones = false;          // the matrix the identity, the place in the bones
  double turned = 0.0;            // about y, radians
  uint64_t number = 0;            // one of $Globals'
  bool clock = false;
  bool copies = false;
  bool boxed = true;
};

static match::Draw DrawOf(const Thing& thing) {
  const double c = std::cos(thing.turned);
  const double s = std::sin(thing.turned);
  const auto rows = [&](const match::Vector& at) { return std::array<double, 12>{c, 0, s, at[0], 0, 1, 0, at[1], -s, 0, c, at[2]}; };
  const std::array<double, 12> identity = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
  const std::array<double, 12> matrix = (thing.in_bones ? identity : rows(thing.place));
  constexpr match::Vector BOX = {0.0, 0.9, 0.0};
  match::Draw draw = {.mesh = thing.mesh, .material = thing.material, .clock = thing.clock, .copies = thing.copies, .boxed = thing.boxed, .skinned = thing.skinned};
  for (size_t value = 0; value < matrix.size(); ++value) draw.matrix[value] = static_cast<float>(matrix[value]);
  if (thing.boxed) {
    draw.middle = match::Moved(matrix, BOX);
    if (thing.skinned) {
      const std::array<double, 12> pose = rows(thing.place);
      draw.pose.middle = match::Moved(pose, BOX);
      for (size_t axis = 0; axis < 3; ++axis) draw.pose.axes[axis] = {pose[axis], pose[4 + axis], pose[8 + axis]};
    }
  }
  draw.identity = draw.mesh;
  match::Mix(&draw.identity, draw.material);
  match::Mix(&draw.identity, std::as_bytes(std::span(draw.matrix)));
  match::Mix(&draw.identity, std::as_bytes(std::span(thing.place)));
  match::Mix(&draw.identity, std::as_bytes(std::span(&thing.turned, 1)));
  match::Mix(&draw.identity, thing.number);
  return draw;
}

struct Answer {
  Motion motion = Motion::NONE;
  size_t past = 0;
};

static bool Row(const char* name, const std::vector<Thing>& before, const std::vector<Thing>& now, const std::vector<Answer>& answers) {
  std::vector<match::Draw> pasts;
  std::vector<match::Draw> draws;
  for (const Thing& thing : before) pasts.push_back(DrawOf(thing));
  for (const Thing& thing : now) draws.push_back(DrawOf(thing));
  match::Report report;
  const std::vector<match::Match> found = match::Find(draws, pasts, 3.0, &report);
  bool right = found.size() == answers.size();
  std::string got;
  for (size_t index = 0; right && index < found.size(); ++index) {
    right = found[index].motion == answers[index].motion && (found[index].motion != Motion::PAST || found[index].past == answers[index].past);
    if (!right) {
      got = " (draw " + std::to_string(index) + ": " + std::to_string(static_cast<int>(found[index].motion)) + ", past " + std::to_string(found[index].past) + ")";
    }
  }
  for (match::Draw& draw : draws) {
    const auto same = std::ranges::find(pasts, draw.identity, &match::Draw::identity);
    if (!draw.clock && same != pasts.end()) {
      draw.stands_as = static_cast<size_t>(same - pasts.begin());
    }
  }
  const std::vector<match::Match> known = match::Find(draws, pasts, 3.0);
  for (size_t index = 0; right && index < known.size(); ++index) {
    const Motion expected = (draws[index].stands_as != match::NOT_KNOWN ? Motion::STANDS : answers[index].motion);
    right = known[index].motion == expected && (expected != Motion::PAST || known[index].past == answers[index].past);
    if (!right) {
      got = " (known before, draw " + std::to_string(index) + ": " + std::to_string(static_cast<int>(known[index].motion)) + ", past " + std::to_string(known[index].past) + ")";
    }
  }
  std::printf("%s %s%s\n", right ? "ok  " : "FAIL", name, got.c_str());
  return right;
}

int main() {
  int failures = 0;
  const auto row = [&](const char* name, const std::vector<Thing>& before, const std::vector<Thing>& now, const std::vector<Answer>& answers) {
    failures += (Row(name, before, now, answers) ? 0 : 1);
  };
  const auto past = [](size_t index) { return Answer{Motion::PAST, index}; };
  constexpr Answer STANDS = {Motion::STANDS};
  constexpr Answer NEW = {Motion::NONE};
  constexpr Answer OWN = {Motion::OWN};
  constexpr Answer TWIN = {Motion::TWIN};
  const auto body = [](double x, double z = 0.0) { return Thing{.place = {x, 0.0, z}, .skinned = true}; };
  const auto in_bones = [](double x, double z = 0.0) { return Thing{.place = {x, 0.0, z}, .skinned = true, .in_bones = true}; };

  row("two 1 m apart both walk .1 m and swap their order", {body(0), body(1)}, {body(1.1), body(0.1)}, {past(1), past(0)});
  row("the same two with their places in the bones alone", {in_bones(0), in_bones(1)}, {in_bones(1.1), in_bones(0.1)}, {past(1), past(0)});
  row("a newcomer drawn first beside two that walk and one that stands", {body(0), body(1), body(2)},
      {body(-0.6), body(0.1), body(1.1), body(2)}, {NEW, past(0), past(1), STANDS});
  row("one gone", {body(0), body(1), body(2)}, {body(0.1), body(2.1)}, {past(0), past(2)});
  row("one jumps 8 m", {body(0)}, {body(8)}, {NEW});
  row("one jumps 8 m, its place in the bones", {in_bones(0)}, {in_bones(8)}, {NEW});
  row("one drawn twice", {body(0), body(0)}, {body(0.1), body(0.1)}, {past(0), TWIN});
  // Each turns by .1 radian about the same middle, and they swap their order.
  row("two turn on one spot", {Thing{.skinned = true, .turned = 0.5}, Thing{.skinned = true, .turned = 0.1}},
      {Thing{.skinned = true, .turned = 0.2}, Thing{.skinned = true, .turned = 0.6}}, {past(1), past(0)});
  row("another material on the same mesh", {Thing{.material = 1}, Thing{.material = 2, .place = {1, 0, 0}}},
      {Thing{.material = 2, .place = {0.1, 0, 0}}, Thing{.material = 1, .place = {0.9, 0, 0}}}, {past(1), past(0)});
  row("another mesh", {Thing{.mesh = 1}}, {Thing{.mesh = 2, .place = {0.1, 0, 0}}}, {NEW});
  row("no box yet: a walking one", {Thing{.skinned = true, .boxed = false}}, {Thing{.place = {0.1, 0, 0}, .skinned = true, .boxed = false}}, {NEW});
  row("no box yet: a standing one", {Thing{.skinned = true, .boxed = false}}, {Thing{.skinned = true, .boxed = false}}, {STANDS});
  row("at its place, one number of its material grows", {Thing{.number = 5}}, {Thing{.number = 6}}, {past(0)});
  row("the same without its box", {Thing{.number = 5, .boxed = false}}, {Thing{.number = 6, .boxed = false}}, {past(0)});
  row("the same matrix goes before a nearer pose", {Thing{.number = 5}, Thing{.place = {0.01, 0, 0}, .number = 6}}, {Thing{.number = 6}}, {past(0)});
  row("a tree in the wind", {Thing{.clock = true}}, {Thing{.clock = true}}, {OWN});
  row("a tree in the wind comes into view", {}, {Thing{.clock = true}}, {OWN});
  row("a flag in the wind is carried", {Thing{.clock = true}}, {Thing{.place = {0.1, 0, 0}, .clock = true}}, {past(0)});
  row("copied grass in the wind, copied stones", {Thing{.clock = true, .copies = true}, Thing{.mesh = 2, .number = 1, .copies = true}},
      {Thing{.clock = true, .copies = true}, Thing{.mesh = 2, .number = 2, .copies = true}}, {OWN, NEW});
  row("no last frame", {}, {body(0)}, {NEW});
  std::printf("%s\n", failures == 0 ? "PASS" : "FAIL");
  return failures;
}
