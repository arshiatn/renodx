// NVIDIA's NRD on the torches' and the paths' light (the pair), refused for the card's free memory, comes once there is room for it (R-2412,
// R-3474): dlaa_helper\rt_pair_room.hpp, as it ships, over some thousand traces between a stand-in for the add-on (rt_core.hpp Trace: each
// word comes `late` traces after it was said) and one for the helper around it (rt_d3d12.hpp Trace, EnsurePair, Paths, EnsurePt). The whole
// path-traced mode with NRD is asked. No card, a second.
// Every cell with words 1 to 16 traces late. MB at 3840 x 2160.
// tw_pair_mutant: the planted faults, those of the header (run.ps1 edits a copy) and those of the calls around it (here); each must turn a cell red.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <vector>

#include "rt_pair_room.hpp"

namespace {

using twattila::dlaa_helper::PairRoom;
using twattila::dlaa_helper::SceneWait;

constexpr int64_t KEPT = 896;  // stays free (VIDEO_ROOM_KEPT)
constexpr int64_t PAIR = 1004;
constexpr int64_t EXACT_MORE = 562;                   // NRD Exact Light's 32 bits, beyond PAIR
constexpr int64_t REFLECTIONS_MORE = 302;             // and those of the reflections, made before the mode was chosen
constexpr int64_t PATHS = 900;                        // ReSTIR PT
constexpr int64_t TORCHES = 822;                      // the torches' own memory: made in the trace, before the pair is asked, without a question (EnsureDi)
constexpr int64_t GI[] = {380, 95};                   // ReSTIR GI at Full and at Half
constexpr int64_t BOUNCE_NRD[] = {593, 148};          // the Light Bounce's own denoiser
constexpr int64_t SCENE = 1000;                       // last frame's scene
constexpr int64_t NEITHER = 1500;                     // free, before all that this mode holds
constexpr int64_t PAIR_ALONE = KEPT + PAIR + GI[0];   // just: at every pixel ReSTIR GI is beside it
constexpr int64_t BOTH = KEPT + PAIR + PATHS;         // just
constexpr uint32_t GOES_UNUSED = 120;                 // NRD_RELEASE_FRAMES
constexpr int TORCHES_KEPT = 600;                     // HISTORY_FRAMES
constexpr int ANSWER_FRAMES = 8;                      // BOUNCE_PT_ANSWER_FRAMES

using When = std::function<bool(int)>;

struct World {
  std::function<int64_t(int)> free;
  bool full = true;     // the player's own resolution: Full, or Half
  bool torches = true;  // there are some in view: the pair cleans them also below the render size
  When asked = [](int) { return true; };
  int new_scene_at = 0;
  bool last_scene = false;       // last frame's is kept
  bool last_scene_read = false;  // and read in every trace
  int last_scene_goes_in = 2;    // traces from its being asked back to the card's having its memory; the card's number has it one later
  bool exact = false;            // NRD Exact Light on
  bool exact_before = false;     // and the reflections in 32 bits before the mode is asked
  uint32_t first_frame = 1000;
  int traces = 5000;
};

struct Played {
  int pair_made = 0;     // times
  int pair_at = 0;       // last
  int paths_made = 0;
  int paths_at = 0;
  int looks = 0;         // the card's number read for the pair
  int swings = 0;        // the Light Bounce's resolution changed
  bool too_much = false;  // less than KEPT left free by a making
  bool wide = false;      // the pair in 32 bits, as last made
  bool scene_stays = false;
};

struct Words {
  bool pair_off = false;
  bool no_room = false;  // ReSTIR PT's
};

Played Play(const World& world, int late) {
  Played played;
  std::vector<Words> told(static_cast<size_t>(late));
  // The add-on.
  bool addon_waits = false;  // bounce_pt_until
  bool addon_full = true;    // bounce_pt_full
  bool addon_short = false;
  int addon_asks = 0;
  bool every_pixel_before = true;
  // The helper.
  PairRoom pair_room;
  SceneWait pair_scene;
  bool pair = false;
  bool pair_failed = false;
  bool pair_off = false;  // rt_nrd_off
  int pair_used = 0;
  int bounce_nrd = -1;  // -1: none, 0: Full, 1: Half
  int gi = -1;
  bool paths = false;
  bool paths_refused = false;
  bool paths_want_room = false;
  int paths_again = 0;
  int paths_refusals = 0;
  int unasked = 0;
  bool torches_kept = false;
  int torches_used = 0;
  bool scene_kept = world.last_scene;
  int scene_goes = 0;
  int scene_gone = 0;
  int64_t reflections_more = (world.exact_before ? REFLECTIONS_MORE : 0);
  for (int trace = 1; trace <= world.traces; ++trace) {
    const uint32_t frame = world.first_frame + static_cast<uint32_t>(trace);
    const auto bounce_nrd_bytes = [&] { return (bounce_nrd < 0) ? 0 : BOUNCE_NRD[bounce_nrd]; };
    const auto gi_bytes = [&] { return (gi < 0) ? 0 : GI[gi]; };
    const auto room = [&] {
      return world.free(trace) - (pair ? PAIR + (played.wide ? EXACT_MORE : 0) : 0) - bounce_nrd_bytes() - gi_bytes() - (paths ? PATHS : 0) - ((scene_kept || trace == scene_gone) ? SCENE : 0)
             - (torches_kept ? TORCHES : 0) - reflections_more;
    };
    const auto pair_to_come = [&] { return pair ? 0 : PAIR - (tw_pair_mutant == 12 ? 0 : bounce_nrd_bytes()); };

    // The add-on.
    const Words heard = told[told.size() - static_cast<size_t>(late)];
    const bool mode = world.asked(trace) && !heard.pair_off;
    if (!mode) {
      addon_waits = false;
      addon_full = true;
    } else if (!addon_waits || trace == world.new_scene_at) {
      addon_waits = true;
      addon_asks = 0;
      addon_full = true;
    } else if (addon_short && !heard.no_room) {
      addon_short = false;
      addon_asks = 0;
      addon_full = true;
    } else if (addon_asks >= ANSWER_FRAMES && heard.no_room && addon_full) {
      addon_full = false;
      addon_short = true;
    }
    const bool every_pixel = world.full || (mode && addon_full);
    addon_asks += (mode && every_pixel) ? 1 : 0;
    played.swings += (every_pixel != every_pixel_before) ? 1 : 0;
    every_pixel_before = every_pixel;

    // The trace.
    if (scene_kept && trace == scene_goes) {
      scene_kept = false;
      scene_gone = trace;
    }
    const auto ask_pair_again = [&] {
      pair_failed = false;
      pair_off = tw_pair_mutant == 14 && pair_off;
    };
    if (trace == world.new_scene_at && tw_pair_mutant != 15) {
      if (pair_room.Refused()) {
        ask_pair_again();
      }
      pair_room = {};
      paths_refused = false;
    }
    unasked = (mode ? 0 : unasked + 1);
    if (unasked >= 2) {
      paths_refused = false;
    }
    if (pair_room.Due(frame)) {
      ++played.looks;
      int64_t needed = pair_to_come() + (tw_pair_mutant == 11 ? 0 : KEPT);
      if ((bounce_nrd != 0 && tw_pair_mutant != 10) || tw_pair_mutant == 17) {
        needed += PATHS - gi_bytes();
      }
      needed += (world.torches && !torches_kept && tw_pair_mutant != 18) ? TORCHES : 0;
      const bool unread = scene_kept && (!world.last_scene_read || tw_pair_mutant == 16) && trace > 4;
      const int64_t now = std::max<int64_t>(room(), 0);
      switch (pair_room.Decide(frame, static_cast<uint64_t>(now), static_cast<uint64_t>(needed), static_cast<uint64_t>(unread ? SCENE : 0))) {
        case PairRoom::Look::YES:
          ask_pair_again();
          break;
        case PairRoom::Look::UNREAD_GOES:
          if (!world.last_scene_read) {
            scene_goes = trace + world.last_scene_goes_in;
          }
          break;
        case PairRoom::Look::NO:
          break;
      }
    }

    // The torches' request, then the Light Bounce's.
    const auto ensure_pair = [&](bool cleans_bounce) {
      if (!pair && !pair_failed) {
        if (!pair_scene.Due(frame)) return false;
        ++played.looks;
        const int64_t needed = KEPT + PAIR + (world.exact && tw_pair_mutant == 20 ? EXACT_MORE : 0) - (cleans_bounce ? bounce_nrd_bytes() : 0) - (tw_pair_mutant == 41 ? gi_bytes() : 0);
        // SceneGoesFirst.
        if (room() < needed
            && pair_scene.Waits(frame, static_cast<uint64_t>(std::max<int64_t>(room(), 0)), static_cast<uint64_t>(needed), static_cast<uint64_t>(scene_kept ? SCENE : 0))) {
          if (scene_kept && scene_goes <= trace && tw_pair_mutant != 32) {
            scene_goes = trace + world.last_scene_goes_in;
          }
          return false;
        }
        if (room() < needed) {
          pair_failed = true;
          pair_off = true;
          reflections_more = (tw_pair_mutant == 21 ? reflections_more : 0);  // nrd_exact_yields_
          pair_room.Refuse(frame);
          return false;
        }
        if (cleans_bounce) {
          bounce_nrd = -1;
        }
        // EnsureNrd's look for the 32 bits, beside what ReSTIR PT still takes.
        played.wide = world.exact && room() >= KEPT + PAIR + EXACT_MORE + (paths || tw_pair_mutant == 19 ? 0 : PATHS - gi_bytes());
        pair = true;
        ++played.pair_made;
        played.pair_at = trace;
        played.too_much = played.too_much || room() < KEPT;
      }
      if (pair) {
        pair_room.Made();
        pair_used = trace;
      }
      return pair;
    };
    torches_kept = torches_kept && torches_used + TORCHES_KEPT >= trace;
    if (mode && world.torches) {
      torches_kept = true;
      torches_used = trace;
      ensure_pair(every_pixel);
    }
    const bool by_pair = mode && every_pixel && ensure_pair(true);
    bounce_nrd = by_pair ? -1 : (every_pixel ? 0 : 1);
    const auto ensure_paths = [&](bool look_only, int64_t beside) {
      if (paths || (paths_refused ? paths_again > trace : look_only)) return;
      if (room() >= PATHS + beside + KEPT - gi_bytes()) {
        if (look_only) return;  // it stays due
        paths = true;
        paths_refused = false;
        gi = -1;
        ++played.paths_made;
        played.paths_at = trace;
        played.too_much = played.too_much || room() < KEPT;
        return;
      }
      reflections_more = (tw_pair_mutant == 21 ? reflections_more : 0);
      paths_want_room = !paths_refused;
      paths_refusals = (paths_refused ? paths_refusals + 1 : 0);
      paths_again = trace + (paths_want_room ? static_cast<int>(PairRoom::LEAVING_FRAMES) : (60 << std::min(paths_refusals - 1, 6)));
      paths_refused = true;
      if (scene_kept && !world.last_scene_read && scene_goes <= trace) {
        scene_goes = trace + world.last_scene_goes_in;
      }
    };
    if (by_pair) {
      ensure_paths(false, 0);
    } else if (mode && !every_pixel && paths_refused) {
      ensure_paths(true, (tw_pair_mutant == 13 ? 0 : pair_to_come()));
    }
    if (!(paths && by_pair)) {
      paths = paths && unasked < static_cast<int>(GOES_UNUSED);
      gi = (paths ? gi : (every_pixel ? 0 : 1));
    }
    if (pair && pair_used + static_cast<int>(GOES_UNUSED) < trace) {
      pair = false;
    }
    told.push_back({.pair_off = pair_off, .no_room = !paths && paths_refused && paths_refusals != 0 && paths_again > trace});
  }
  played.scene_stays = scene_kept;
  return played;
}

struct Want {
  int pair_made = 0;
  int paths_made = 0;
  int looks_most = 1;
  int swings_most = 0;
  int pair_by = 1 << 30;  // the last trace in which it may be made, without the words' way
  bool wide = false;
  bool scene_stays = false;  // last frame's: it is not sent away for nothing
};

int failures = 0;

void Cell(const char* what, const World& world, const Want& want) {
  int wrong = 0;
  for (int late = 1; late <= 16; ++late) {
    const Played played = Play(world, late);
    const bool right = played.pair_made == want.pair_made && played.paths_made == want.paths_made && played.looks <= want.looks_most
                       && played.swings <= want.swings_most && played.pair_at <= want.pair_by + late && !played.too_much && played.wide == want.wide && played.scene_stays == want.scene_stays
                       && (want.paths_made == 0 || played.paths_at <= played.pair_at + 4);
    if (right) continue;
    if (wrong++ == 0) {
      std::printf("  %s, words %d late: WRONG: the pair made %d times (last %d), ReSTIR PT %d times (last %d), %d looks, the resolution changed %d times%s%s%s\n", what,
                  late, played.pair_made, played.pair_at, played.paths_made, played.paths_at, played.looks, played.swings, (played.too_much ? ", too little left" : ""),
                  (played.wide ? ", in 32 bits" : ""), (played.scene_stays ? ", last frame's scene stands" : ""));
    }
  }
  failures += (wrong != 0 ? 1 : 0);
  if (wrong == 0 && tw_pair_mutant == 0) {
    std::printf("  %s: right\n", what);
  }
}

// Looks after a no at trace 1: 61, 181, 421, 901, 1861, 3781, 7621, then every 3,840.
constexpr int LOOKS_IN_5000 = 7;

std::function<int64_t(int)> Always(int64_t free) {
  return [free](int) { return free; };
}
std::function<int64_t(int)> From(int trace, int64_t free) {
  return [trace, free](int now) { return (now < trace) ? NEITHER : free; };
}

void Cells() {
  for (const bool full : {true, false}) {
    const int down = (full ? 0 : 1);  // Half: once to the player's own
    const char* const at = (full ? "Full" : "Half");
    auto named = [at, text = std::vector<char>(160)](const char* what) mutable {
      std::snprintf(text.data(), text.size(), "%s: %s", at, what);
      return text.data();
    };
    Cell(named("room for both"), {.free = Always(BOTH + TORCHES), .full = full}, {.pair_made = 1, .paths_made = 1, .pair_by = 0});
    Cell(named("room for neither"), {.free = Always(NEITHER), .full = full}, {.looks_most = LOOKS_IN_5000, .swings_most = down});
    Cell(named("room for the pair alone"), {.free = Always(PAIR_ALONE + TORCHES), .full = full}, {.pair_made = 1, .swings_most = down, .pair_by = 0});
    Cell(named("room but for the torches' own memory"), {.free = Always(TORCHES + KEPT + PAIR - 1), .full = full, .traces = 20000},
         {.looks_most = 11, .swings_most = down});
    Cell(named("room for the pair alone, no torch"), {.free = Always(PAIR_ALONE), .full = full, .torches = false},
         {.pair_made = 1, .swings_most = down, .pair_by = 0});
    Cell(named("room for both from trace 500 on"), {.free = From(500, BOTH + TORCHES), .full = full},
         {.pair_made = 1, .paths_made = 1, .looks_most = 7, .swings_most = 2 * down, .pair_by = 901});
    Cell(named("the same, no torch"), {.free = From(500, BOTH), .full = full, .torches = false},
         {.pair_made = 1, .paths_made = 1, .looks_most = 7, .swings_most = 2 * down, .pair_by = 901});
    Cell(named("the same, the frame's number starts again at 0"), {.free = From(500, BOTH + TORCHES), .full = full, .first_frame = UINT32_MAX - 30},
         {.pair_made = 1, .paths_made = 1, .looks_most = 7, .swings_most = 2 * down, .pair_by = 901});
    Cell(named("room for both from trace 8,000 on"), {.free = From(8000, BOTH + TORCHES), .full = full, .traces = 20000},
         {.pair_made = 1, .paths_made = 1, .looks_most = 11, .swings_most = 2 * down, .pair_by = 11461});
    Cell(named("room for both from trace 490 on, a new scene at 500"), {.free = From(490, BOTH + TORCHES), .full = full, .new_scene_at = 500},
         {.pair_made = 1, .paths_made = 1, .looks_most = 6, .swings_most = 2 * down, .pair_by = 500});
    // Its memory is enough at the first look already: it goes, and no refusal is told, so the words' way does not count.
    Cell(named("last frame's scene stands in the way"), {.free = Always(BOTH + TORCHES), .full = full, .last_scene = true},
         {.pair_made = 1, .paths_made = 1, .looks_most = 2, .pair_by = 5});
    Cell(named("the same, read in every trace"), {.free = Always(BOTH + TORCHES), .full = full, .last_scene = true, .last_scene_read = true},
         {.pair_made = 1, .paths_made = 1, .looks_most = 2, .pair_by = 5});
    Cell(named("the same, gone in the very trace of the next look"), {.free = Always(BOTH + TORCHES), .full = full, .last_scene = true, .last_scene_goes_in = 4},
         {.pair_made = 1, .paths_made = 1, .looks_most = 3, .pair_by = 9});
    Cell(named("last frame's scene, too little even with its memory"), {.free = Always(NEITHER), .full = full, .last_scene = true},
         {.looks_most = LOOKS_IN_5000, .swings_most = down, .scene_stays = true});
    // While the pair waits for it to go the Light Bounce makes ReSTIR GI's memory: one MB too little beside that, and the pair is refused all the same.
    // Trace 1: 1,279 MB free, 1,900 needed, the scene has 1,000: it waits. Trace 5, the scene gone: 1,306 free, 1,307 needed: the one look more
    // (SceneWait). Trace 9, the same: the no. So a no comes two looks later than in a cell without that scene.
    Cell(named("last frame's scene stands in the way, room for the pair but not for ReSTIR GI beside it"),
         {.free = Always(PAIR_ALONE + TORCHES - 1), .full = full, .last_scene = true}, {.looks_most = LOOKS_IN_5000 + 2, .swings_most = down});
    // Its memory is enough from trace 500 on, long after the refusal.
    Cell(named("last frame's scene stands in the way of a later look, unread"), {.free = From(500, BOTH + TORCHES), .full = full, .last_scene = true},
         {.pair_made = 1, .paths_made = 1, .looks_most = 8, .swings_most = 2 * down, .pair_by = 905});
    Cell(named("it is read in every trace"), {.free = From(500, BOTH + TORCHES), .full = full, .last_scene = true, .last_scene_read = true},
         {.looks_most = LOOKS_IN_5000, .swings_most = down, .scene_stays = true});
    // NRD Exact Light: 32 bits where they fit beside all else, and never no pair, nor no ReSTIR PT, for want of them.
    Cell(named("NRD Exact Light, room for both and the 32 bits"), {.free = Always(BOTH + EXACT_MORE + TORCHES), .full = full, .exact = true},
         {.pair_made = 1, .paths_made = 1, .pair_by = 0, .wide = true});
    Cell(named("NRD Exact Light, room for both but not the 32 bits"), {.free = Always(BOTH + EXACT_MORE + TORCHES - 1), .full = full, .exact = true},
         {.pair_made = 1, .paths_made = 1, .pair_by = 0});
    Cell(named("NRD Exact Light, room for both in 16 bits, just"), {.free = Always(BOTH + TORCHES), .full = full, .exact = true},
         {.pair_made = 1, .paths_made = 1, .pair_by = 0});
    Cell(named("NRD Exact Light, room for the pair alone, in 16 bits"), {.free = Always(PAIR_ALONE + TORCHES), .full = full, .exact = true},
         {.pair_made = 1, .swings_most = down, .pair_by = 0});
    Cell(named("NRD Exact Light, the reflections had their 32 bits before the mode, room for both in 16"),
         {.free = Always(BOTH + TORCHES), .full = full, .asked = [](int trace) { return trace >= 200; }, .exact = true, .exact_before = true},
         {.pair_made = 1, .paths_made = 1, .looks_most = 4, .swings_most = 4 * down, .pair_by = 265});
    // Its first no is the first again: refused in trace 2,300 it is looked for after 60 frames, whatever was before it was made.
    Cell(named("the mode off and on again"),
         {.free = [](int trace) { return ((trace >= 500 && trace < 2150) || trace >= 2310) ? BOTH + TORCHES : NEITHER; },
          .full = full,
          .asked = [](int trace) { return trace < 2000 || trace >= 2300; }},
         {.pair_made = 2, .paths_made = 2, .looks_most = 10, .swings_most = 6 * down, .pair_by = 2360});
  }
  // At every pixel the pair may come alone, as in a first frame; below that not: it would go again.
  Cell("Full: room for the pair alone from trace 500 on", {.free = From(500, PAIR_ALONE + TORCHES)}, {.pair_made = 1, .looks_most = 7, .pair_by = 901});
  for (const bool torches : {true, false}) {
    Cell((torches ? "Half: room for the pair alone from trace 500 on" : "Half: the same, no torch"), {.free = From(500, PAIR_ALONE + (torches ? TORCHES : 0)), .full = false, .torches = torches},
         {.looks_most = LOOKS_IN_5000, .swings_most = 1});
  }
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
      {1, "the wait does not double"},
      {2, "it doubles without end"},
      {3, "a yes is not taken"},
      {4, "made, the next no is not the first again"},
      {5, "the memory that nothing reads is not counted"},
      {6, "the frame's number compared plainly"},
      {10, "WIRING: below the render size the look asks for the pair alone"},
      {11, "WIRING: the look forgets what stays free"},
      {12, "WIRING: the look does not count the Light Bounce's own denoiser"},
      {13, "WIRING: ReSTIR PT's look does not count the pair"},
      {14, "WIRING: the add-on is not told of the yes"},
      {15, "WIRING: a new scene does not ask again"},
      {16, "WIRING: a scene that is read counts as free"},
      {17, "WIRING: at every pixel the look asks for both too"},
      {18, "WIRING: the look does not count the torches' own memory"},
      {19, "WIRING: the look for the 32 bits does not count ReSTIR PT"},
      {20, "WIRING: without room for the 32 bits no pair at all"},
      {21, "WIRING: the reflections keep their 32 bits"},
      {28, "last frame's scene is no reason to wait"},
      {29, "no look more once it is gone"},
      {30, "a look in every trace meanwhile"},
      {31, "it goes though its memory is not enough"},
      {32, "WIRING: it is not asked back"},
      {41, "WIRING: the pair's own question does not count ReSTIR GI's memory"},
  };
  for (const auto& [number, what] : FAULTS) {
    tw_pair_mutant = number;
    failures = 0;
    std::printf("fault %d: %s\n", number, what);
    Cells();
    std::printf("fault %d: %s (%d cells red)\n", number, (failures != 0 ? "CAUGHT" : "MISSED"), failures);
    passed = passed && failures != 0;
  }
  std::printf("%s\n", passed ? "ALL PASSED" : "FAILED");
  return passed ? 0 : 1;
}
