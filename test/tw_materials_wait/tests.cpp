// The hits' materials leave ReSTIR PT its video memory on a card without room for both (R-2987): dlaa_helper\rt_materials_wait.hpp, as
// it ships, over 3,000 traces between a stand-in for the add-on (the refusal's bit comes `late` traces after it was said; off and on again
// = the scene captured again) and one for the helper around it (rt_d3d12.hpp Trace, Paths, EnsurePt). No card, a second.
// Every cell with answers 1 to 16 traces late. Numbers in MB, beside what stays free (512 + 384).
// tw_wait_mutant: the planted faults, those of the header (run.ps1 edits a copy) and those of the calls around it (here); each must turn a cell red.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <vector>

#include "rt_materials_wait.hpp"

namespace {

using twattila::dlaa_helper::MaterialsWait;

constexpr int TRACES = 3000;
constexpr int64_t MATERIALS = 261;  // 524,288 placed instances
constexpr int NEVER = TRACES + 1;

using When = std::function<bool(int)>;
const When ALWAYS = [](int) { return true; };
const When NOT_EVER = [](int) { return false; };

struct World {
  int64_t free = 0;
  int64_t paths = 0;  // ReSTIR PT's memory
  int64_t gi = 0;     // what ReSTIR GI holds in its place, beside `free`
  When asked = ALWAYS;        // the trace asks the whole mode (RT_DI_UNIFIED)
  When expected = NOT_EVER;   // it says that ReSTIR PT will be asked (RT_DI_UNIFIED_EXPECTED)
  When bounced = ALWAYS;      // the frame's Light Bounce request comes
  When alone = NOT_EVER;      // that request asks ReSTIR PT by itself (RT_RESTIR_PT_BOUNCE)
  When held_up = NOT_EVER;    // something else than its pipelines keeps ReSTIR PT out of that request
  int made_at = 0;            // its pipelines are there from this trace on
  int failed_at = NEVER;      // they could not be made
  int new_set_at = 0;         // a new set: ReSTIR PT's memory goes
  int brings_after = 0;       // traces after its return in which the add-on has no surface yet
};

struct Played {
  bool materials = false;
  bool paths = false;
  int materials_at = 0;
  int captured = 0;  // the scene captured again
  int waited = 0;    // traces
};

Played Play(const World& world, int late) {
  MaterialsWait wait;
  Played played;
  bool refused = false;  // the materials
  // The add-on.
  std::vector<bool> told(static_cast<size_t>(late), false);
  bool on = true;
  int returned_at = 0;
  // ReSTIR PT, as rt_d3d12.hpp's members.
  bool pt_refused = false;
  bool pt_wants_room = false;
  int pt_again = 0;
  int pt_refusals = 0;
  int pt_asked_at = 0;
  int pt_on_its_way = 0;
  int pt_unasked = 0;
  bool pt_alone = false;
  int64_t gi = world.gi;
  const auto left = [&] { return world.free - (played.paths ? world.paths - world.gi : 0) - (played.materials ? MATERIALS : 0); };
  for (int trace = 1; trace <= TRACES; ++trace) {
    // The add-on: rt_core.hpp Update, rt_material_table.hpp Begin.
    const bool refuses = told[told.size() - static_cast<size_t>(late)];
    const bool fresh = !on && !refuses;
    if (fresh) {
      returned_at = trace;
      ++played.captured;
    }
    on = !refuses;
    const bool surfaces = on && trace >= returned_at + world.brings_after;
    // The trace.
    if (fresh) {
      pt_refused = false;  // kept frames 1
    }
    if (trace == world.new_set_at) {
      played.paths = false;
      pt_refused = false;
      wait.ForgetPaths();
    }
    const bool asked = world.asked(trace);
    pt_unasked = ((pt_asked_at == trace - 1 && trace > 1 && (asked || pt_alone)) ? 0 : pt_unasked + 1);
    if (pt_unasked >= 2) {
      pt_refused = false;
      wait.ForgetPaths();
      pt_alone = false;
    }
    wait.BeginTrace(asked || pt_alone || (world.expected(trace) && tw_wait_mutant != 10), pt_on_its_way == trace - 1);
    const bool never = trace >= world.failed_at;
    bool short_of_room = false;
    if ((on || (wait.Waits() && tw_wait_mutant != 11)) && !refused && !played.materials
        && wait.PathsCome({.made = played.paths, .never = never, .refused = pt_refused, .wants_room = pt_wants_room})) {
      short_of_room = left() < MATERIALS + world.paths - std::min((tw_wait_mutant == 12 ? 0 : gi), world.paths);
    }
    played.waited += (wait.Decide(short_of_room) ? 1 : 0);
    if (surfaces && !wait.Waits() && !played.materials && !refused) {
      played.materials = left() >= MATERIALS;
      refused = !played.materials;
      played.materials_at = trace;
    }
    told.push_back(refused || wait.Waits());
    // The Light Bounce.
    if (!world.bounced(trace) || !(asked || world.alone(trace))) continue;
    pt_asked_at = trace;
    pt_alone = !asked;
    const bool making = trace < world.made_at;
    const bool looks = !making && !never && !world.held_up(trace);
    if (looks || (making && tw_wait_mutant == 13)) {
      wait.PathsLooked();
    }
    if (looks || making || tw_wait_mutant == 14) {
      pt_on_its_way = trace;
    }
    if (!looks || played.paths || (pt_refused && pt_again > trace)) continue;
    if (left() >= world.paths - std::min(gi, world.paths)) {
      played.paths = true;
      pt_refused = false;
      gi = 0;
    } else {
      pt_wants_room = !pt_refused;
      pt_refusals = (pt_refused ? pt_refusals + 1 : 0);
      pt_again = trace + (pt_wants_room ? 4 : (60 << std::min(pt_refusals - 1, 6)));
      pt_refused = true;
    }
  }
  return played;
}

struct Want {
  bool materials = false;
  bool paths = false;
  int captured_most = 0;
  int materials_by = TRACES;  // the last trace in which they may be made, without the answer's way
  int waited_most = TRACES;
};

int failures = 0;

void Cell(const char* what, const World& world, const Want& want) {
  int wrong = 0;
  for (int late = 1; late <= 16; ++late) {
    const Played played = Play(world, late);
    const bool right = played.materials == want.materials && played.paths == want.paths && played.captured <= want.captured_most
                       && (!want.materials || played.materials_at <= want.materials_by + late) && played.waited <= want.waited_most;
    if (right) continue;
    if (wrong++ == 0) {
      std::printf("  %s, answers %d late: WRONG: materials %d (trace %d), ReSTIR PT %d, captured again %d, waited %d traces\n", what, late, played.materials,
                  played.materials_at, played.paths, played.captured, played.waited);
    }
  }
  failures += (wrong != 0 ? 1 : 0);
  if (wrong == 0 && tw_wait_mutant == 0) {
    std::printf("  %s: right\n", what);
  }
}

constexpr int64_t ROOM_FOR_ONE = 300;
constexpr int64_t ROOM_FOR_BOTH = 3000;
constexpr int64_t SMALL = 280;  // ReSTIR PT's memory fits into ROOM_FOR_ONE
constexpr int64_t LARGE = 900;  // it does not
constexpr int AWAY = 60;        // the bar: MaterialsWait::PT_AWAY as the brief names it
constexpr Want PATHS_FIRST = {.materials = false, .paths = true, .captured_most = 1};
constexpr Want MATERIALS_ONCE = {.materials = true, .paths = false, .captured_most = 1};

const When FIRST = [](int trace) { return trace == 1; };
const When FROM_SECOND = [](int trace) { return trace > 1; };

void Cells() {
  Cell("room for one of the two", {.free = ROOM_FOR_ONE, .paths = SMALL}, PATHS_FIRST);
  Cell("room for the materials alone", {.free = ROOM_FOR_ONE, .paths = LARGE}, MATERIALS_ONCE);
  for (const int none : {1, 2, 5}) {
    Cell("the same, no surface in the first traces of the return", {.free = ROOM_FOR_ONE, .paths = LARGE, .brings_after = none}, MATERIALS_ONCE);
  }
  Want soon = MATERIALS_ONCE;
  soon.materials_by = AWAY + 3;
  Cell("the Light Bounce never comes", {.free = ROOM_FOR_ONE, .paths = SMALL, .bounced = NOT_EVER}, soon);
  Cell("it stops while they wait", {.free = ROOM_FOR_ONE, .paths = SMALL, .bounced = [](int trace) { return trace <= 30; }, .made_at = 500},
       {.materials = true, .captured_most = 1, .materials_by = 30 + AWAY + 3});
  Cell("it comes from frame 40 on", {.free = ROOM_FOR_ONE, .paths = SMALL, .bounced = [](int trace) { return trace >= 40; }}, PATHS_FIRST);
  Cell("one Light Bounce missed", {.free = ROOM_FOR_ONE, .paths = SMALL, .bounced = [](int trace) { return trace != 20; }, .made_at = 40}, PATHS_FIRST);
  Cell("two missed", {.free = ROOM_FOR_ONE, .paths = SMALL, .bounced = [](int trace) { return trace != 20 && trace != 21; }, .made_at = 40}, PATHS_FIRST);
  Cell("the pipelines take 500 frames", {.free = ROOM_FOR_ONE, .paths = SMALL, .made_at = 500}, PATHS_FIRST);
  Cell("the pipelines fail", {.free = ROOM_FOR_ONE, .paths = SMALL, .made_at = 20, .failed_at = 20}, {.materials = true, .captured_most = 1, .materials_by = 22});
  Cell("whole mode, expected in the first trace, asked from the second on",
       {.free = ROOM_FOR_ONE, .paths = SMALL, .asked = FROM_SECOND, .expected = FIRST}, PATHS_FIRST);
  Cell("Light Bounce alone, first trace", {.free = ROOM_FOR_ONE, .paths = SMALL, .asked = NOT_EVER, .expected = ALWAYS, .alone = ALWAYS}, PATHS_FIRST);
  Cell("Light Bounce alone, the pipelines take 500 frames",
       {.free = ROOM_FOR_ONE, .paths = SMALL, .asked = NOT_EVER, .expected = ALWAYS, .alone = ALWAYS, .made_at = 500}, PATHS_FIRST);
  Cell("Ray Reconstruction never answers", {.free = ROOM_FOR_ONE, .paths = SMALL, .asked = NOT_EVER, .expected = ALWAYS}, soon);
  Cell("it says no after 2 traces", {.free = ROOM_FOR_ONE, .paths = SMALL, .asked = NOT_EVER, .expected = [](int trace) { return trace <= 2; }},
       {.materials = true, .captured_most = 1, .materials_by = 6});
  Cell("one trace in the wait does not ask", {.free = ROOM_FOR_ONE, .paths = SMALL, .asked = [](int trace) { return trace != 20; }, .made_at = 40}, PATHS_FIRST);
  Cell("the player switches ReSTIR PT off in the wait", {.free = ROOM_FOR_ONE, .paths = SMALL, .asked = [](int trace) { return trace < 20; }, .made_at = 400},
       {.materials = true, .captured_most = 1, .materials_by = 24});
  Cell("ReSTIR PT held up for 10 traces by another reason", {.free = ROOM_FOR_ONE, .paths = SMALL, .held_up = [](int trace) { return trace <= 10; }}, PATHS_FIRST);
  Cell("held up for ever", {.free = ROOM_FOR_ONE, .paths = SMALL, .held_up = ALWAYS}, soon);
  Cell("a new set in the wait", {.free = ROOM_FOR_ONE, .paths = SMALL, .asked = [](int trace) { return trace != 20; },
                                 .expected = [](int trace) { return trace == 20; }, .made_at = 40, .new_set_at = 20}, PATHS_FIRST);
  // With room for both nothing waits and nothing is captured again.
  constexpr Want BOTH = {.materials = true, .paths = true, .captured_most = 0, .waited_most = 0};
  constexpr Want NO_PATHS = {.materials = true, .paths = false, .captured_most = 0, .waited_most = 0};
  Cell("room for both", {.free = ROOM_FOR_BOTH, .paths = LARGE}, BOTH);
  Cell("room for both, ReSTIR GI's memory goes for ReSTIR PT", {.free = MATERIALS + SMALL - 200, .paths = SMALL, .gi = 200}, BOTH);
  Cell("room for both, asked from the second trace on", {.free = ROOM_FOR_BOTH, .paths = LARGE, .asked = FROM_SECOND, .expected = FIRST}, BOTH);
  Cell("room for both, the Light Bounce alone", {.free = ROOM_FOR_BOTH, .paths = LARGE, .asked = NOT_EVER, .expected = ALWAYS, .alone = ALWAYS}, BOTH);
  Cell("room for both, the pipelines take 500 frames", {.free = ROOM_FOR_BOTH, .paths = LARGE, .made_at = 500}, BOTH);
  Cell("room for both, no Light Bounce", {.free = ROOM_FOR_BOTH, .paths = LARGE, .bounced = NOT_EVER}, NO_PATHS);
}

}  // namespace

int main() {
  std::printf("as it ships\n");
  Cells();
  bool passed = failures == 0;
  constexpr struct {
    int number;
    const char* what;
  } FAULTS[] = {
      {1, "the wait begins again and again"},
      {2, "a Light Bounce that stays away is waited for without end"},
      {3, "a final no is not taken"},
      {4, "one trace that does not ask ends the wait"},
      {5, "pipelines that failed are waited for"},
      {10, "WIRING: the bit is not read"},
      {11, "WIRING: the wait ends when the add-on has stopped sending"},
      {12, "WIRING: ReSTIR GI's memory is not counted as free"},
      {13, "WIRING: ReSTIR PT counted as looked while its pipelines are made"},
      {14, "WIRING: a request that something else holds up counts as on its way"},
  };
  for (const auto& [number, what] : FAULTS) {
    tw_wait_mutant = number;
    failures = 0;
    std::printf("fault %d: %s\n", number, what);
    Cells();
    std::printf("fault %d: %s (%d cells red)\n", number, (failures != 0 ? "CAUGHT" : "MISSED"), failures);
    passed = passed && failures != 0;
  }
  std::printf("%s\n", passed ? "ALL PASSED" : "FAILED");
  return passed ? 0 : 1;
}
