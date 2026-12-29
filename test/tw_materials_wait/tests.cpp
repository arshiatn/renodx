// The hits' materials come behind ReSTIR PT's video memory (R-2987): dlaa_helper\rt_materials_wait.hpp, as it ships, over 3,600 traces
// between a stand-in for the add-on (the refusal's bit comes `late` traces after it was said; off and on again: the scene stays, its corners' values
// come with its next draws)
// and one for the helper around it (rt_d3d12.hpp Record, Paths, EnsurePt, MapPools; rt_hit_textures.hpp Budget): behind a battle's first
// look come the frame's own buffers, behind the first materials the ground's levels, the corners' heaps and the textures. No card, some seconds.
// Every cell with answers 1 to 16 traces late. Numbers in MB, beside what stays free (512 + 384).
// tw_wait_mutant: the planted faults, those of the header (run.ps1 edits a copy) and those of the calls around it (here); each must turn a cell red.
#include <algorithm>
#include <array>
#include <climits>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <utility>
#include <vector>

#include "rt_materials_wait.hpp"

namespace {

using twattila::dlaa_helper::MaterialsWait;

constexpr int TRACES = 3600;
constexpr int64_t MATERIALS = 261;  // 524,288 placed instances
constexpr int64_t HEAP = 64;
constexpr int64_t KEPT = 896;
constexpr int64_t FLOOR = 512 - KEPT;
constexpr std::array<int64_t, 3> GROUND = {3584, 896, 224};  // dlaa_bridge.h GroundLevelBytes: 4096, 2048, 1024 texels a side
constexpr int64_t ASKED = MATERIALS + HEAP + GROUND.back();  // FirstMaterialBytes with nothing captured yet
constexpr int64_t VALUES = 162;                              // dlaa_bridge.h RT_VALUE_BUFFER_BYTES: the add-on's, there while it sends materials
constexpr int64_t OPENED = 5 * HEAP;                         // rt_d3d12.hpp FIRST_POOL_HEAPS: there before anything is asked
constexpr int64_t TORCHES = 822;                             // RTXDI's memory at 4K, which nobody asks for room (rt_d3d12.hpp EnsureDi)
constexpr int64_t FRAME = 2048;                              // what the frame makes unasked behind the first look: 1.4 to 3.3 GB in stored plays
constexpr int64_t TEXTURES_A_TRACE = 16;                     // rt_hit_textures.hpp TRANSIT_BYTES
constexpr int SCENE_LEAVES = 3;  // traces until what last frame's scene held is free (HoldByScene, Release)
constexpr int GI_LEAVES = 3;     // the trace behind ReSTIR PT's memory in which ReSTIR GI's goes (rt_d3d12.hpp ExpireHistory)
constexpr int NEVER = TRACES + 1;

using When = std::function<bool(int)>;
const When ALWAYS = [](int) { return true; };
const When NOT_EVER = [](int) { return false; };

struct World {
  int64_t free = 0;  // without `frame`: once the frame's own buffers stand, which take FRAME more in the trace of the first Light Bounce
  std::vector<std::pair<int, int64_t>> frame = {};  // a trace, and what the frame makes in it behind the look, unasked
  int more_at = NEVER;  // from this trace on `more` beside it: another program goes
  int64_t more = 0;
  int64_t paths = 0;  // ReSTIR PT's memory
  int64_t gi = 0;     // what ReSTIR GI holds in its place, beside `free`
  int64_t gi_own = 0;  // what it takes of `free` from the first Light Bounce until ReSTIR PT has run twice; the look counts it as free
  When asked = ALWAYS;        // the trace asks the whole mode (RT_DI_UNIFIED)
  When expected = NOT_EVER;   // it says that ReSTIR PT will be asked (RT_DI_UNIFIED_EXPECTED)
  When bounced = ALWAYS;      // the frame's Light Bounce request comes
  When alone = NOT_EVER;      // that request asks ReSTIR PT by itself (RT_RESTIR_PT_BOUNCE)
  When held_up = NOT_EVER;    // something else than its pipelines keeps ReSTIR PT out of that request
  int made_at = 0;            // its pipelines are there from this trace on
  int failed_at = NEVER;      // they could not be made
  int new_set_at = 0;         // a new set: ReSTIR PT's memory goes
  int new_battle_at = 0;      // a new battle that the helper sees with the same scene object (kept frames 1)
  int brings_after = 0;       // traces after its return in which the add-on has no surface yet
  bool torches = false;       // by night: some are sent, and the whole mode takes their memory in its first trace
  int64_t torches_first = 0;  // by night in the hybrid: NVIDIA's NRD for them and their memory, made unasked in the first trace, behind the look
  bool ground = false;        // a battle: the levels come behind the first materials
  int64_t ground_before = 0;  // what they would take at the side of the last battle's budget, if it still chose (GroundSize in the loading screen)
  int64_t last_scene = 0;     // last frame's scene, from the second trace on: it goes in the trace after it was asked back, or under the lower floor, and comes back (DecideLastScene)
  int64_t corners = 0;        // the corners' values that come over `growing` traces; the rays' own pools grow by 3 for 8 of theirs (36 and 96 bytes)
  int growing = 1;
  int64_t textures = 0;       // what the hits' textures take whole
  int64_t textures_most = 4096;  // the budget's cap by the card's size
  bool row = true;            // Hit Materials are on
};

struct Played {
  bool materials = false;
  bool paths = false;
  int materials_at = 0;
  int returned = 0;  // times that the add-on sent the materials again
  int unsaid = 0;    // traces of a wait that is over, without them and without a refusal, in which a mesh is not built for them (OmmsOff)
  int waited = 0;    // traces
  int64_t lowest = INT64_MAX;  // what was left at the least while the materials stood
  int64_t held = 0;            // the ground's levels and the textures in the trace that made ReSTIR PT's memory
  int64_t ground = 0;          // the levels at the end
  int scenes = 0;              // last frame's scene given back or thrown away as it came
  int scene_at = NEVER;        // the first trace with it
};

Played Play(const World& world, int late) {
  MaterialsWait wait;
  Played played;
  bool refused = false;  // the materials
  bool asked_again = false;  // rt_d3d12.hpp hit_materials_asked_again_ (OmmsOff)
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
  int pt_made_at = NEVER;
  int64_t gi = world.gi;
  bool torches = false;
  bool lit = false;    // the first Light Bounce has come, and what the frame makes with it
  bool stands = false;  // faults 34 and 37: what they take for the end of the frame's own buffers
  int64_t frame_bytes = (world.frame.empty() ? -FRAME : 0);
  // What came behind the first materials.
  int64_t ground = (tw_wait_mutant == 30 ? world.ground_before : 0);
  int64_t textures = 0;
  std::vector<int64_t> sides;  // the ground's levels by each trace's budget
  bool last_scene = false;
  bool scene_asked_back = false;
  int scene_gone_at = -SCENE_LEAVES;  // the card's number has its bytes only SCENE_LEAVES traces later
  int scene_comes_at = NEVER;  // it is being made, and takes its memory at once
  int shown_at = 0;            // the last trace whose picture the add-on showed
  int64_t last_asked_first = ASKED;
  int64_t heaps = 0;           // made for the pools beside the first ones, or on their way
  int64_t pool_free = OPENED;  // of the made ones
  bool heap_coming = false;
  int64_t grown = 0;  // the corners' steps of 2 MB so far, and the rays' own
  int64_t rays_grown = 0;
  int trace = 0;
  const auto left = [&] {
    return world.free + ((trace >= world.more_at) ? world.more : 0) + (on ? 0 : VALUES) - (torches ? TORCHES : 0) - (played.paths ? world.paths - world.gi : 0)
           - frame_bytes - ((lit && trace < pt_made_at + GI_LEAVES) ? world.gi_own : 0) - ground - (played.materials ? MATERIALS + textures : 0)
           - (heaps * HEAP) - ((last_scene || scene_comes_at != NEVER || trace < scene_gone_at + SCENE_LEAVES) ? world.last_scene : 0);
  };
  // AskLastSceneBack: what it holds, or held.
  const auto scene_goes = [&] {
    scene_asked_back = true;
    return ((last_scene || scene_comes_at != NEVER || trace < scene_gone_at + SCENE_LEAVES) ? world.last_scene : 0);
  };
  // MapPools: the heaps that `bytes` lack at once, then one ahead while less than one is free.
  const auto heaps_for = [&](int64_t bytes) { return (std::max<int64_t>(bytes - pool_free - (heap_coming ? HEAP : 0), 0) + HEAP - 1) / HEAP; };
  const auto map = [&](int64_t bytes) {
    if (bytes == 0) return;
    if (pool_free < bytes && heap_coming) {
      heap_coming = false;
      pool_free += HEAP;
    }
    const int64_t lacking = heaps_for(bytes);
    heaps += lacking;
    pool_free += (lacking * HEAP) - bytes;
    if (!heap_coming && pool_free < HEAP) {
      heap_coming = true;
      ++heaps;
    }
  };
  for (trace = 1; trace <= TRACES; ++trace) {
    // The add-on: rt_core.hpp Update, rt_material_table.hpp Begin.
    const bool refuses = told[told.size() - static_cast<size_t>(late)];
    if (!on && !refuses) {
      returned_at = trace;
      ++played.returned;
    }
    on = !refuses;
    ground = (on ? ground : 0);
    const bool surfaces = on && trace >= returned_at + world.brings_after;
    // The trace.
    if (trace == world.new_battle_at) {
      pt_refused = false;
      if (refused && tw_wait_mutant != 53) {
        refused = false;
        wait = MaterialsWait{};
        asked_again = tw_wait_mutant != 54;
      }
    }
    if (trace == world.new_set_at) {
      played.paths = false;
      pt_refused = false;
      wait.ForgetPaths();
      frame_bytes -= ((world.frame.empty() && lit) ? FRAME : 0);  // the new size's come with its first Light Bounce
      lit = false;
      stands = false;
      pt_on_its_way = 0;
    }
    const bool asked = world.asked(trace);
    pt_unasked = ((pt_asked_at == trace - 1 && trace > 1 && (asked || pt_alone)) ? 0 : pt_unasked + 1);
    if (pt_unasked >= 2) {
      pt_refused = false;
      wait.ForgetPaths();
      pt_alone = false;
    }
    stands = stands || (trace > 1 && pt_on_its_way == trace - 1);
    wait.BeginTrace(asked || pt_alone || (world.expected(trace) && tw_wait_mutant != 10), pt_on_its_way == trace - 1);
    const bool never = trace >= world.failed_at;
    int64_t frame_room = 0;  // FrameBytesToCome
    if (wait.PathsCome({.made = played.paths, .never = never, .refused = pt_refused, .wants_room = pt_wants_room})) {
      frame_room = world.paths - std::min((tw_wait_mutant == 12 ? 0 : gi), world.paths);
      if (world.torches && !torches && (asked || (world.expected(trace) && !pt_alone))) {
        frame_room += TORCHES;
      }
    }
    const int64_t paths_room = ((world.row && (on || (wait.Waits() && tw_wait_mutant != 11)) && !refused) ? frame_room : 0);
    const int64_t scene_leaves = (tw_wait_mutant == 49 ? paths_room : frame_room);
    scene_asked_back = scene_asked_back || (pt_refused && pt_wants_room);
    const int64_t to_come = (tw_wait_mutant != 40 ? scene_leaves : 0) + ((wait.Waits() && tw_wait_mutant != 48) ? last_asked_first : 0);
    if ((last_scene || scene_comes_at != NEVER) && (scene_asked_back || left() < FLOOR)) {
      last_scene = false;
      scene_comes_at = NEVER;  // on its way it goes as it comes, not later than what stood
      scene_gone_at = trace;
      ++played.scenes;
    } else if (trace == scene_comes_at) {
      last_scene = true;
      scene_comes_at = NEVER;
      played.scene_at = std::min(played.scene_at, trace);
    } else if (world.last_scene != 0 && trace > 1 && !last_scene && scene_comes_at == NEVER && !scene_asked_back && trace >= scene_gone_at + SCENE_LEAVES
               && (tw_wait_mutant != 47 || !wait.Waits()) && ((tw_wait_mutant == 52 ? pt_asked_at : shown_at) == trace - 1 || tw_wait_mutant == 50 || (tw_wait_mutant == 51 && scene_leaves == 0)) && left() >= world.last_scene + (to_come != 0 ? to_come - FLOOR : 0)) {
      scene_comes_at = trace + 2;
    }
    scene_asked_back = false;
    // The textures' budget (Budget), and the ground's size from the one that lasts (GroundSize): it falls with that as late as the add-on hears
    // of it, and never grows again.
    int64_t half = (std::max<int64_t>(left() + KEPT - (paths_room != 0 ? paths_room + KEPT : 0), 0) + ground + textures) / 2;
    if (tw_wait_mutant == 20 || tw_wait_mutant == 21) {
      half = (std::max<int64_t>(left() + KEPT, 0) + ground + textures) / 2;
      half -= ((tw_wait_mutant == 21 && paths_room != 0) ? std::min(half, paths_room + KEPT) : 0);
    }
    const int64_t budget = std::max<int64_t>(std::min(half, world.textures_most), 32);
    if (played.materials) {
      if (world.ground) {
        const int64_t lasting = std::min((std::max<int64_t>(left() + KEPT - paths_room, 0) + ground + textures) / 2, world.textures_most);
        sides.push_back(*std::ranges::find_if(GROUND, [&](int64_t size) { return size + 506 <= (tw_wait_mutant == 41 ? budget : lasting) || size == GROUND.back(); }));
        if (ground == 0) {
          ground = sides.back();
        } else if (std::ssize(sides) > late) {
          ground = std::min(ground, sides[sides.size() - 1 - static_cast<size_t>(late)]);
        }
      }
      textures += std::clamp<int64_t>(std::min(world.textures, std::max<int64_t>(budget - ground, 0)) - textures, -100, TEXTURES_A_TRACE);
    }
    const int64_t steps = (world.corners / 2) * std::min(trace, world.growing) / world.growing;
    const int64_t asked_first = ASKED - (tw_wait_mutant == 22 ? GROUND.back() : std::min(ground, GROUND.back())) + (((steps * 2) + HEAP - 1) / HEAP * HEAP)
                                + ((on || tw_wait_mutant == 46) ? 0 : VALUES);
    last_asked_first = asked_first;
    const int64_t torches_room = ((trace == 1 && paths_room == 0 && tw_wait_mutant != 64) ? world.torches_first : 0);
    const auto lacks_first = [&] {
      const int64_t needed = asked_first + paths_room + torches_room;
      return left() < needed && (tw_wait_mutant == 43 || left() + scene_goes() < needed);
    };
    const bool waited = wait.Waits();
    bool paths_first = paths_room != 0 && (!played.materials || tw_wait_mutant == 38);
    if (tw_wait_mutant == 33 || tw_wait_mutant == 37) {
      paths_first = paths_first && left() < asked_first + paths_room + ((tw_wait_mutant == 37 && !stands) ? 2048 : 0);
    } else if (tw_wait_mutant == 34) {
      paths_first = paths_first && !stands;
    }
    played.waited += (wait.Decide(paths_first) ? 1 : 0);
    if (waited && !wait.Waits() && tw_wait_mutant != 25 && lacks_first()) {
      refused = true;
    }
    if (world.row && surfaces && !wait.Waits() && !played.materials && !refused) {
      refused = lacks_first();
      played.materials = !refused;
      played.materials_at = trace;
    }
    // The pools: the rays' own first, then the materials' two by themselves.
    if (heap_coming) {
      heap_coming = false;
      pool_free += HEAP;
    }
    if (const int64_t rays = steps * 3 / 8; rays > rays_grown) {
      map((rays - rays_grown) * 2);
      rays_grown = rays;
    }
    if (played.materials && steps > grown) {
      const int64_t bytes = (steps - grown) * 2;
      const int64_t more = heaps_for(bytes + (tw_wait_mutant == 23 ? 0 : HEAP)) * HEAP;
      const int64_t stays = ((paths_room != 0 && tw_wait_mutant != 26) ? paths_room : (tw_wait_mutant == 24 ? 0 : FLOOR));
      const bool lacks = (more != 0 || (paths_room != 0 && tw_wait_mutant != 27)) && left() < more + stays;
      scene_asked_back = scene_asked_back || lacks;
      const bool leaving = last_scene || scene_comes_at != NEVER || (trace < scene_gone_at + SCENE_LEAVES && tw_wait_mutant != 32);
      if (lacks && (!leaving || tw_wait_mutant == 31 || left() + world.last_scene < more + stays)) {
        played.materials = false;  // all of them, in the next trace
        refused = true;
      } else {
        map(bytes);
        grown = steps;
      }
    }
    torches = torches || (world.torches && asked);
    const bool bounces = world.bounced(trace) && (asked || world.alone(trace));
    if (bounces && !lit) {
      lit = true;
      frame_bytes += (world.frame.empty() ? FRAME : 0);
    }
    for (const auto& [at, bytes] : world.frame) {
      frame_bytes += (at == trace ? bytes : 0);
    }
    if (played.materials) {
      played.lowest = std::min(played.lowest, left());
    }
    told.push_back(refused || wait.Waits());
    shown_at = (world.bounced(trace) ? trace : shown_at);
    const bool looks_at = played.waited != 0 || (world.new_battle_at != 0 && trace >= world.new_battle_at);
    played.unsaid += (looks_at && !refused && !played.materials && !wait.Began() && !asked_again ? 1 : 0);
    // The Light Bounce.
    if (!bounces) continue;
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
    if (left() + (trace < pt_made_at + GI_LEAVES ? world.gi_own : 0) >= world.paths - std::min(gi, world.paths)) {
      played.paths = true;
      pt_made_at = trace;
      played.held = ground + textures;
      pt_refused = false;
      gi = 0;
    } else {
      pt_wants_room = !pt_refused;
      pt_refusals = (pt_refused ? pt_refusals + 1 : 0);
      pt_again = trace + (pt_wants_room ? 4 : (60 << std::min(pt_refusals - 1, 6)));
      pt_refused = true;
    }
  }
  played.ground = ground;
  return played;
}

struct Want {
  bool materials = false;
  bool paths = false;
  int returned_most = 0;
  int materials_by = TRACES;  // the last trace in which they may be made, without the answer's way
  int waited_most = TRACES;
  int64_t lowest_least = INT64_MIN;  // between these is what was left at the least while they stood
  int64_t lowest_most = INT64_MAX;
  int64_t held_least = 0;  // and the levels and textures that ReSTIR PT found
  int64_t held_most = INT64_MAX;
  int scenes_most = INT_MAX;  // last frame's scene thrown out
  int scene_by = NEVER;       // the first trace with it, at the latest
  int64_t ground_least = 0;   // the levels at the end
};

int failures = 0;

void Cell(const char* what, const World& world, const Want& want) {
  int wrong = 0;
  for (int late = 1; late <= 16; ++late) {
    const Played played = Play(world, late);
    const bool right = played.materials == want.materials && played.paths == want.paths && played.returned <= want.returned_most && played.unsaid == 0
                       && (!want.materials || played.materials_at <= want.materials_by + late) && played.waited <= want.waited_most
                       && played.lowest >= want.lowest_least && played.lowest <= want.lowest_most
                       && played.held >= want.held_least && played.held <= want.held_most && played.scenes <= want.scenes_most && played.scene_at <= want.scene_by
                       && played.ground >= want.ground_least;
    if (right) continue;
    if (wrong++ == 0) {
      std::printf("  %s, answers %d late: WRONG: materials %d (trace %d), ReSTIR PT %d, sent again %d times, %d traces unsaid, waited %d traces, least left %lld, held %lld, last frame's scene there from trace %d, gone %d times, the ground's levels %lld\n", what, late, played.materials,
                  played.materials_at, played.paths, played.returned, played.unsaid, played.waited, static_cast<long long>(played.lowest),
                  static_cast<long long>(played.held), played.scene_at, played.scenes, static_cast<long long>(played.ground));
    }
  }
  failures += (wrong != 0 ? 1 : 0);
  if (wrong == 0 && tw_wait_mutant == 0) {
    std::printf("  %s: right\n", what);
  }
}

// "ReSTIR PT gets its memory wherever it gets it without the materials": cards with 100 to 7,000 MB beside it in a battle's first trace, its sizes
// at 1440p Quality, 4K Performance and 4K Quality (N MB), its pipelines 30 and 3,000 traces away, few and many corners and textures behind them.
// The steps of 50 MB are finer than a heap: the losses of fault 27 stand in bands of 50 to 75.
void Takers(bool torches) {
  int rows = 0;
  int alone = 0;
  int both = 0;
  int lost = 0;
  int again = 0;
  int left_out = 0;  // the materials, on a card that has the room for all of it
  for (const int64_t paths : {359, 455, 809}) {
    for (const int made_at : {30, 3000}) {
      for (const int64_t corners : {100, 250, 768}) {
        for (const int64_t textures : {300, 4000}) {
          for (int64_t extra = 100; extra <= 7000; extra += (extra < 2500 ? 50 : 500)) {
            const int64_t free = paths + extra + (torches ? TORCHES : 0);
            World world = {.free = free, .paths = paths, .made_at = made_at, .torches = torches, .ground = true, .corners = corners, .growing = 2000, .textures = textures,
                           .textures_most = (free < 3000 ? 1024 : 3072)};
            world.row = false;
            const bool wanted = Play(world, 1).paths;
            world.row = true;
            for (const int late : {1, 16}) {
              const Played played = Play(world, late);
              ++rows;
              alone += (wanted ? 1 : 0);
              both += ((played.paths && played.materials) ? 1 : 0);
              again += (played.returned > 1 ? 1 : 0);
              left_out += ((!played.materials && extra >= ASKED + (corners * 11 / 8) + (4 * HEAP)) ? 1 : 0);
              if (wanted && !played.paths && lost++ == 0) {
                std::printf("  the first row that loses ReSTIR PT: %lld MB free, it takes %lld from trace %d on, corners %lld, textures %lld, answers %d late\n",
                            static_cast<long long>(free), static_cast<long long>(paths), made_at, static_cast<long long>(corners), static_cast<long long>(textures), late);
              }
            }
          }
        }
      }
    }
  }
  const bool right = lost == 0 && again == 0 && left_out == 0;
  failures += (right ? 0 : 1);
  if (!right || tw_wait_mutant == 0) {
    std::printf("  other takers behind the first trace%s, %d rows: ReSTIR PT runs in %d without the materials and is lost in %d of them (want 0); both run in %d; "
                "the materials refused in %d with room for all of it (want 0); sent again more than once in %d (want 0): %s\n",
                (torches ? ", by night" : ""), rows, alone, lost, both, left_out, again, (right ? "right" : "WRONG"));
  }
}

constexpr int64_t ROOM_FOR_ONE = 600;
constexpr int64_t ROOM_FOR_BOTH = 3000;
constexpr int64_t GROUND_ROOM = 3400;  // for levels of 2048 beside ReSTIR PT's memory of 809, not beside 896 MB more
constexpr int64_t SMALL = 580;  // ReSTIR PT's memory fits into ROOM_FOR_ONE
constexpr int64_t LARGE = 900;  // it does not
constexpr int AWAY = 60;        // the bars: MaterialsWait::PT_AWAY and LEAVING as the briefs name them
constexpr int LEAVING = 4;
constexpr Want PATHS_FIRST = {.materials = false, .paths = true, .returned_most = 0};
constexpr Want MATERIALS_ONCE = {.materials = true, .paths = false, .returned_most = 1};

const When FIRST = [](int trace) { return trace == 1; };
const When FROM_SECOND = [](int trace) { return trace > 1; };
const When FROM_TWELFTH = [](int trace) { return trace >= 12; };  // the game's own light is shown until masks and small meshes are there

// Both stand, the materials behind ReSTIR PT's memory, which `trace` makes: the add-on sends the materials again once.
constexpr Want BothFrom(int trace) {
  return {.materials = true, .paths = true, .returned_most = 1, .materials_by = trace + LEAVING};
}

void Cells() {
  Cell("room for one of the two", {.free = ROOM_FOR_ONE, .paths = SMALL}, PATHS_FIRST);
  Cell("room for the materials alone", {.free = ROOM_FOR_ONE, .paths = LARGE}, MATERIALS_ONCE);
  for (const int none : {1, 2, 5}) {
    Cell("the same, no surface in the first traces of the return", {.free = ROOM_FOR_ONE, .paths = LARGE, .brings_after = none}, MATERIALS_ONCE);
  }
  // The wait is over in trace 9. The new set's ReSTIR PT looks and is refused, and waits four traces for what may be on its way out; the first
  // surfaces of the return come in them.
  Cell("the same, a new set between the wait's end and the first surface", {.free = ROOM_FOR_ONE, .paths = LARGE, .new_set_at = 10, .brings_after = 1}, MATERIALS_ONCE);
  Want soon = MATERIALS_ONCE;
  soon.materials_by = AWAY + 3 + LEAVING;
  Cell("the Light Bounce never comes", {.free = ROOM_FOR_ONE, .paths = SMALL, .bounced = NOT_EVER}, soon);
  Cell("it stops while they wait", {.free = ROOM_FOR_ONE, .paths = SMALL, .bounced = [](int trace) { return trace <= 30; }, .made_at = 500},
       {.materials = true, .returned_most = 1, .materials_by = 30 + AWAY + 3 + LEAVING});
  Cell("it comes from frame 40 on", {.free = ROOM_FOR_ONE, .paths = SMALL, .bounced = [](int trace) { return trace >= 40; }}, PATHS_FIRST);
  Cell("one Light Bounce missed", {.free = ROOM_FOR_ONE, .paths = SMALL, .bounced = [](int trace) { return trace != 20; }, .made_at = 40}, PATHS_FIRST);
  Cell("two missed", {.free = ROOM_FOR_ONE, .paths = SMALL, .bounced = [](int trace) { return trace != 20 && trace != 21; }, .made_at = 40}, PATHS_FIRST);
  Cell("the pipelines take 500 frames", {.free = ROOM_FOR_ONE, .paths = SMALL, .made_at = 500}, PATHS_FIRST);
  Cell("the pipelines fail", {.free = ROOM_FOR_ONE, .paths = SMALL, .made_at = 20, .failed_at = 20}, {.materials = true, .returned_most = 1, .materials_by = 22 + LEAVING});
  // 549 MB are asked for, 500 are there once the frame's own buffers stand, here from the start; from trace 1,000 on 2,000 more.
  Cell("refused in one battle, room in the next", {.free = 500, .frame = {{1, 0}}, .more_at = 1000, .more = 2000, .asked = NOT_EVER, .bounced = NOT_EVER, .new_battle_at = 1000},
       {.materials = true, .returned_most = 1, .materials_by = 1000});
  Cell("CONTROL: room in the same battle: refused stays refused", {.free = 500, .frame = {{1, 0}}, .more_at = 1000, .more = 2000, .asked = NOT_EVER, .bounced = NOT_EVER}, {});
  Cell("whole mode, expected in the first trace, asked from the second on",
       {.free = ROOM_FOR_ONE, .paths = SMALL, .asked = FROM_SECOND, .expected = FIRST}, PATHS_FIRST);
  Cell("Light Bounce alone, first trace", {.free = ROOM_FOR_ONE, .paths = SMALL, .asked = NOT_EVER, .expected = ALWAYS, .alone = ALWAYS}, PATHS_FIRST);
  Cell("Light Bounce alone, the pipelines take 500 frames",
       {.free = ROOM_FOR_ONE, .paths = SMALL, .asked = NOT_EVER, .expected = ALWAYS, .alone = ALWAYS, .made_at = 500}, PATHS_FIRST);
  Cell("Ray Reconstruction never answers", {.free = ROOM_FOR_ONE, .paths = SMALL, .asked = NOT_EVER, .expected = ALWAYS}, soon);
  Cell("it says no after 2 traces", {.free = ROOM_FOR_ONE, .paths = SMALL, .asked = NOT_EVER, .expected = [](int trace) { return trace <= 2; }},
       {.materials = true, .returned_most = 1, .materials_by = 6 + LEAVING});
  Cell("one trace in the wait does not ask", {.free = ROOM_FOR_ONE, .paths = SMALL, .asked = [](int trace) { return trace != 20; }, .made_at = 40}, PATHS_FIRST);
  Cell("the player switches ReSTIR PT off in the wait", {.free = ROOM_FOR_ONE, .paths = SMALL, .asked = [](int trace) { return trace < 20; }, .made_at = 400},
       {.materials = true, .returned_most = 1, .materials_by = 24 + LEAVING});
  Cell("ReSTIR PT held up for 10 traces by another reason", {.free = ROOM_FOR_ONE, .paths = SMALL, .held_up = [](int trace) { return trace <= 10; }}, PATHS_FIRST);
  Cell("held up for ever", {.free = ROOM_FOR_ONE, .paths = SMALL, .held_up = ALWAYS}, soon);
  Cell("a new set in the wait", {.free = ROOM_FOR_ONE, .paths = SMALL, .asked = [](int trace) { return trace != 20; },
                                 .expected = [](int trace) { return trace == 20; }, .made_at = 40, .new_set_at = 20}, PATHS_FIRST);
  Cell("four traces in the wait do not ask", {.free = ROOM_FOR_ONE, .paths = SMALL, .asked = [](int trace) { return trace < 20 || trace > 23; }, .made_at = 40}, PATHS_FIRST);
  // With room for both they wait too, for the first look misses the frame's own buffers.
  Cell("room for both", {.free = ROOM_FOR_BOTH, .paths = LARGE}, BothFrom(2));
  Cell("room for both but for the add-on's own buffers, which are gone while they wait", {.free = ASKED + SMALL - 80, .paths = SMALL}, PATHS_FIRST);
  Cell("room for both, ReSTIR GI's memory goes for ReSTIR PT", {.free = ASKED + SMALL - 200, .paths = SMALL, .gi = 200}, BothFrom(2));
  Cell("room for both, asked from the second trace on", {.free = ROOM_FOR_BOTH, .paths = LARGE, .asked = FROM_SECOND, .expected = FIRST}, BothFrom(3));
  Cell("room for both, the Light Bounce alone", {.free = ROOM_FOR_BOTH, .paths = LARGE, .asked = NOT_EVER, .expected = ALWAYS, .alone = ALWAYS}, BothFrom(2));
  Cell("room for both, the pipelines take 500 frames", {.free = ROOM_FOR_BOTH, .paths = LARGE, .made_at = 500}, BothFrom(501));
  Cell("room for both, no Light Bounce", {.free = ROOM_FOR_BOTH, .paths = LARGE, .bounced = NOT_EVER}, {.materials = true, .returned_most = 1, .materials_by = AWAY + 2 + LEAVING});
  Cell("the frame takes the room behind the first look", {.free = ASKED + SMALL - 100, .paths = SMALL, .bounced = FROM_TWELFTH, .made_at = 22}, PATHS_FIRST);
  const std::vector<std::pair<int, int64_t>> clusters = {{41, 200}, {65, 200}};
  Cell("the clusters' room grows on while the pipelines are made",
       {.free = ASKED + SMALL + 80, .frame = clusters, .paths = SMALL, .bounced = FROM_TWELFTH, .made_at = 300}, PATHS_FIRST);
  Cell("the same with 200 MB more than all of it",
       {.free = ASKED + SMALL + 600, .frame = clusters, .paths = SMALL, .bounced = FROM_TWELFTH, .made_at = 300}, BothFrom(301));
  Cell("ReSTIR GI's own memory goes behind ReSTIR PT's",
       {.free = ASKED + SMALL + 100, .paths = SMALL, .gi_own = 400, .bounced = FROM_TWELFTH, .made_at = 22}, BothFrom(23));
  // Last frame's scene comes as soon as the wait is over, before the add-on's answer: it goes for the first materials, once.
  Want scene_first = BothFrom(2);
  scene_first.scenes_most = 1;
  Cell("last frame's scene comes between the wait's end and the first materials", {.free = ASKED + SMALL + 100, .paths = SMALL, .last_scene = 200}, scene_first);
  scene_first = BothFrom(20);
  scene_first.materials_by = 60;
  scene_first.scenes_most = 2;  // where the wait ends, and where the add-on brings them 30 traces behind its answer
  Cell("the same scene stands where the wait ends", {.free = ASKED + SMALL + 100, .paths = SMALL, .asked = [](int trace) { return trace >= 20; }, .brings_after = 30, .last_scene = 200},
       scene_first);
  // It does not wait with them: with cold pipelines the wait lasts 29 to 95 s.
  scene_first = BothFrom(501);
  scene_first.scenes_most = 0;
  scene_first.scene_by = 4;
  Cell("room for all of it, the pipelines take 500 frames: that scene is there from the start",
       {.free = ASKED + SMALL + 800, .paths = SMALL, .made_at = 500, .last_scene = 200}, scene_first);
  scene_first = BothFrom(501);
  scene_first.scenes_most = 1;
  Cell("room for it beside ReSTIR PT, not beside the first ones too: thrown out once at most", {.free = SMALL + 594, .paths = SMALL, .made_at = 500, .last_scene = 200}, scene_first);
  // With Hit Materials off nothing waits, and that scene still leaves the frame its room.
  Cell("without the materials, room for ReSTIR PT, not for that scene beside it: it comes behind", {.free = SMALL + 100, .paths = SMALL, .made_at = 500, .last_scene = 200, .row = false},
       {.materials = false, .paths = true, .scenes_most = 0});
  Cell("without the materials, room for both: it is there from the start", {.free = SMALL + 594, .paths = SMALL, .made_at = 500, .last_scene = 200, .row = false},
       {.materials = false, .paths = true, .scenes_most = 0, .scene_by = 4});
  Cell("the same room, and the frame takes most of it with its first Light Bounce: that scene does not come before", {.free = SMALL + 1600, .frame = {{12, 1500}}, .paths = SMALL, .bounced = FROM_TWELFTH, .made_at = 300, .last_scene = 200, .row = false},
       {.materials = false, .paths = true, .scenes_most = 0});
  Cell("the same without ReSTIR PT", {.free = 1250, .frame = {{12, 1500}}, .asked = NOT_EVER, .bounced = FROM_TWELFTH, .last_scene = 200, .row = false}, {.scenes_most = 0});
  Cell("the same without ReSTIR PT, room for all of it: that scene is there three traces behind the first picture",
       {.free = 2850, .frame = {{12, 1500}}, .asked = NOT_EVER, .bounced = FROM_TWELFTH, .last_scene = 200, .row = false}, {.scenes_most = 0, .scene_by = 15});
  Cell("no picture is shown for 61 traces, longer than ReSTIR PT is waited for: that scene does not come before the first one",
       {.free = SMALL + 1600, .frame = {{62, 1500}}, .paths = SMALL, .bounced = [](int trace) { return trace >= 62; }, .made_at = 300, .last_scene = 200, .row = false},
       {.materials = false, .paths = true, .scenes_most = 0});
  Cell("too little for them without that scene too", {.free = ASKED + SMALL - 60, .paths = SMALL, .last_scene = 50}, PATHS_FIRST);
  // The second battle of a session: the first one had room for levels of 2048 or 4096.
  for (const int64_t before : {GROUND[1], GROUND[0]}) {
    Cell("the last battle's side of the ground does not stand in this one's first trace",
         {.free = 1400, .paths = SMALL, .made_at = 3000, .ground = true, .ground_before = before, .textures = 1500}, BothFrom(3001));
    Cell("the same without ReSTIR PT", {.free = 1400, .asked = NOT_EVER, .ground = true, .ground_before = before, .textures = 1500},
         {.materials = true, .returned_most = 0, .waited_most = 0});
  }
  Cell("the corners' last heaps beside last frame's scene: that one goes, not the materials",
       {.free = 1000, .asked = NOT_EVER, .corners = 930, .growing = 3000, .last_scene = 200},
       {.materials = true, .returned_most = 0, .waited_most = 0, .lowest_least = FLOOR - HEAP});
  // ReSTIR PT turned on in the battle: the materials stand, stay, and leave it room.
  constexpr Want STAY = {.materials = true, .paths = true, .returned_most = 0, .waited_most = 0};
  const When from_twentieth = [](int trace) { return trace >= 20; };
  const When from_400th = [](int trace) { return trace >= 400; };
  Cell("turned on in the battle, room for both", {.free = ROOM_FOR_BOTH, .paths = LARGE, .asked = from_400th}, STAY);
  Cell("the same, ReSTIR GI's memory goes for it", {.free = 800, .paths = SMALL, .gi = 200, .asked = from_400th, .made_at = 1200, .corners = 100, .growing = 1000}, STAY);
  Cell("turned on, they grow beside last frame's scene: asked again in the traces in which it leaves, and it does not come back",
       {.free = ASKED + SMALL + 330 - GROUND.back(), .paths = SMALL, .asked = from_twentieth, .made_at = 1000, .last_scene = 200, .corners = 400, .growing = 400},
       {.materials = true, .paths = true, .returned_most = 0, .waited_most = 0, .scenes_most = 1});
  Cell("turned on, they grow into its room", {.free = ASKED + SMALL + 60, .paths = SMALL, .asked = from_twentieth, .made_at = 3000, .corners = 768, .growing = 2000},
       {.materials = false, .paths = true, .returned_most = 0, .waited_most = 0});
  Cell("turned on without room for both, they grow inside their heaps",
       {.free = 800, .paths = SMALL, .asked = from_twentieth, .made_at = 1000, .corners = 100, .growing = 900},
       {.materials = false, .paths = true, .returned_most = 0, .waited_most = 0});
  Cell("a new set after the wait, and they grow",
       {.free = 1500, .paths = SMALL, .held_up = [](int trace) { return trace >= 100 && trace <= 155; }, .new_set_at = 100, .corners = 768, .growing = 160},
       {.materials = false, .paths = true, .returned_most = 1});
  // What stands grows in small steps to the lower floor, not past it but by the heaps that the rays' own pools begin (3 of 11 steps), and goes there.
  const World grows = {.free = 1000, .asked = NOT_EVER, .corners = 6000, .growing = 3000};
  Cell("the corners grow until 512 MB are left", grows, {.lowest_least = FLOOR - (2 * HEAP), .lowest_most = FLOOR + HEAP});
  Cell("ReSTIR PT made, then they grow", {.free = ROOM_FOR_BOTH, .paths = LARGE, .corners = 1700, .growing = 3000},
       {.materials = true, .paths = true, .returned_most = 1, .lowest_least = FLOOR, .lowest_most = -HEAP});
  // Half of what is free beside ReSTIR PT's room and the 896 MB, not half of all.
  Cell("turned on in the battle: the ground's levels and the textures while its pipelines are made",
       {.free = 5000, .paths = 809, .asked = from_400th, .made_at = 3000, .ground = true, .textures = 4000},
       {.materials = true, .paths = true, .returned_most = 0, .waited_most = 0, .held_least = 1800, .held_most = 2065});
  // The levels stay for the whole battle: their side is that of the budget which lasts, without the 896 MB that stay free until ReSTIR PT has come.
  Cell("the ground's side when a new set asks for ReSTIR PT's memory again",
       {.free = GROUND_ROOM, .paths = 809, .held_up = [](int trace) { return trace >= 1000 && trace <= 1055; }, .made_at = 22, .new_set_at = 1000, .ground = true, .textures = 300},
       {.materials = true, .paths = true, .returned_most = 1, .ground_least = GROUND[1]});
  // By night the torches' memory comes behind the decision, unasked: room for all but that is room for ReSTIR PT alone.
  constexpr int64_t ALL_BUT_TORCHES = ASKED + SMALL + TORCHES - 10;
  Cell("by night, room for all but the torches' memory", {.free = ALL_BUT_TORCHES, .paths = SMALL, .made_at = 40, .torches = true}, {.materials = false, .paths = true});
  Cell("the same, Ray Reconstruction answers from the second trace on",
       {.free = ALL_BUT_TORCHES, .paths = SMALL, .asked = FROM_SECOND, .expected = FIRST, .made_at = 40, .torches = true}, {.materials = false, .paths = true});
  Cell("by night, room for all three", {.free = ALL_BUT_TORCHES + 10, .paths = SMALL, .torches = true}, BothFrom(2));
  // In the hybrid nothing waits for them, but the first look counts them: they come behind it, unasked.
  constexpr int64_t NIGHT = 1004 + TORCHES;
  Cell("the hybrid by night, room for all but NRD's for the torches and their memory",
       {.free = ASKED + NIGHT - 10, .frame = {{1, NIGHT}}, .asked = NOT_EVER, .torches_first = NIGHT}, {});
  Cell("the hybrid by night, room for all of it", {.free = ASKED + NIGHT, .frame = {{1, NIGHT}}, .asked = NOT_EVER, .torches_first = NIGHT},
       {.materials = true, .returned_most = 0, .materials_by = 1, .waited_most = 0, .lowest_least = 0});
  // The first trace of the Light Bounce alone counts the torches' memory, which never comes there; or another program goes.
  Cell("by night, the Light Bounce alone",
       {.free = ASKED + SMALL + 700, .paths = SMALL, .asked = NOT_EVER, .expected = ALWAYS, .alone = ALWAYS, .made_at = 500, .torches = true, .textures = 4000},
       BothFrom(501));
  Cell("room for both comes in the wait", {.free = ROOM_FOR_ONE, .more_at = 100, .more = 900, .paths = SMALL, .made_at = 500, .textures = 4000},
       BothFrom(501));
  Takers(false);
  Takers(true);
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
      {1, "the wait has no end"},
      {2, "a Light Bounce that stays away is waited for without end"},
      {3, "a final no is not taken"},
      {4, "one trace that does not ask ends the wait"},
      {5, "pipelines that failed are waited for"},
      {10, "WIRING: the bit is not read"},
      {11, "WIRING: the wait ends when the add-on has stopped sending"},
      {12, "WIRING: ReSTIR GI's memory is not counted as free"},
      {13, "WIRING: ReSTIR PT counted as looked while its pipelines are made"},
      {14, "WIRING: a request that something else holds up counts as on its way"},
      {6, "room is left for ReSTIR PT again after the wait"},
      {20, "WIRING: the textures leave ReSTIR PT no room"},
      {21, "its room taken off after the textures' half"},
      {22, "the first materials asked for without the ground's levels"},
      {23, "WIRING: the heap that comes ahead is not counted"},
      {24, "more of them asked for with 896 MB, as the first ones"},
      {25, "WIRING: no refusal where the wait ends"},
      {26, "more of them asked for without ReSTIR PT's room"},
      {27, "tiles of a heap that the rays' own pools began are not asked for while ReSTIR PT's room is to come"},
      {29, "no room is left for ReSTIR PT any more after a wait"},
      {30, "WIRING: the ground's side is chosen from the last battle's budget"},
      {31, "WIRING: the materials go before last frame's scene does"},
      {32, "WIRING: what that scene held is not counted while it leaves"},
      {33, "WIRING: the wait only on a card that says it has no room for both"},
      {34, "the wait ends with the first Light Bounce"},
      {37, "2 GiB left free in place of the wait"},
      {38, "WIRING: they wait although they stand"},
      {39, "they come at once behind ReSTIR PT's answer"},
      {40, "WIRING: that scene comes back into the room that ReSTIR PT waits for"},
      {41, "WIRING: the ground's side from the budget that leaves 896 MB more for a while"},
      {43, "WIRING: the first ones are refused for last frame's scene"},
      {46, "the add-on's buffers are not counted where the wait ends"},
      {47, "WIRING: that scene waits with them"},
      {48, "WIRING: it takes the room of the first ones that wait"},
      {49, "WIRING: it leaves ReSTIR PT its room only with Hit Materials on"},
      {50, "WIRING: it begins before the first picture that is shown"},
      {51, "WIRING: it waits for that picture only while ReSTIR PT is to come"},
      {52, "WIRING: it waits for a Light Bounce that asks ReSTIR PT"},
      {53, "WIRING: a new battle does not ask for the refused materials again"},
      {54, "WIRING: a cut-out built in a new battle's first traces, before the add-on knows that they are asked again, never fades"},
      {55, "a cut-out built between the wait's end and the first materials never fades"},
      {64, "WIRING: in the hybrid the first ones do not count NRD's for the torches and their memory"},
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
