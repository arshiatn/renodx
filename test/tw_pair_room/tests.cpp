// NVIDIA's NRD on the torches' and the paths' light (the pair), refused for the card's free memory, comes once there is room for it (R-2412,
// R-3474): dlaa_helper\rt_pair_room.hpp, as it ships, over some thousand traces between a stand-in for the add-on (rt_core.hpp Trace: each
// word comes `late` traces after it was said) and one for the helper around it (rt_d3d12.hpp Trace, EnsurePair, Paths, EnsurePt). The whole
// path-traced mode with NRD is asked, or in the hybrid the torches' light alone. No card, a second.
// Every cell with words 1 to 16 traces late. MB at 3840 x 2160.
// Behind it NRD's other denoisers, each with a question of its own (EnsureNrd): Signals.
// tw_pair_mutant: the planted faults, those of the header (run.ps1 edits a copy) and those of the calls around it (here); each must turn a cell red.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <span>
#include <string>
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
constexpr int64_t TORCHES = 822;                      // the torches' own memory: made in the trace, before the pair is asked (EnsureDi); in the whole mode without a question
constexpr int64_t GI[] = {380, 95};                   // ReSTIR GI at Full and at Half
constexpr int64_t BOUNCE_NRD[] = {593, 148};          // the Light Bounce's own denoiser
constexpr int64_t SCENE = 1000;                       // last frame's scene
constexpr int64_t NEITHER = 1500;                     // free, before all that this mode holds
constexpr int64_t PAIR_ALONE = KEPT + PAIR + GI[0];   // just: at every pixel ReSTIR GI is beside it
constexpr int64_t BOTH = KEPT + PAIR + PATHS;         // just
constexpr uint32_t GOES_UNUSED = 120;                 // NRD_RELEASE_FRAMES
constexpr int HISTORY_FRAMES = 600;
constexpr int ANSWER_FRAMES = 8;                      // BOUNCE_PT_ANSWER_FRAMES

using When = std::function<bool(int)>;

struct World {
  std::function<int64_t(int)> free;
  bool full = true;     // the player's own resolution: Full, or Half
  bool torches = true;  // there are some in view: the pair cleans them also below the render size
  When in_view = [](int) { return true; };
  When asked = [](int) { return true; };
  When whole = [](int) { return true; };  // Global Illumination at ReSTIR PT; else at ReSTIR GI, where the pair is asked for torches alone
  bool bounce_apart = false;              // AMD's or the built-in filter cleans the Light Bounce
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
  int torches_made = 0;   // their own memory
  int asks_refused = 0;   // the torches' requests while the pair is refused
  int both = 0;           // traces with the pair and the Light Bounce's own denoiser beside it, both at every pixel
  int bounce_made = 0;    // that denoiser
  int pair_gone_at = 0;   // last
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
  int torches_asked = -HISTORY_FRAMES - 1;  // pair_.asked_frame
  bool refused_whole = false;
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

    // The add-on.
    const Words heard = told[told.size() - static_cast<size_t>(late)];
    const bool asked = world.asked(trace) && !heard.pair_off;
    const bool mode = asked && world.whole(trace);
    const bool waits = (tw_pair_mutant == 35 ? refused_whole : world.asked(trace) && world.whole(trace)) && heard.pair_off;  // RT_DI_UNIFIED_WAITS
    const auto pair_to_come = [&] {
      const bool takes_bounce = mode || waits || bounce_nrd == 0 || tw_pair_mutant == 36;
      return pair ? 0 : PAIR - (takes_bounce && tw_pair_mutant != 12 ? bounce_nrd_bytes() : 0);
    };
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
      if (((waits || tw_pair_mutant == 34) && bounce_nrd != 0 && tw_pair_mutant != 10) || (waits && tw_pair_mutant == 17)) {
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
    const auto refuse = [&](bool heard_by_addon) {
      pair = false;
      pair_failed = true;
      pair_off = pair_off || heard_by_addon;
      refused_whole = mode;
      reflections_more = (tw_pair_mutant == 21 ? reflections_more : 0);  // nrd_exact_yields_
      pair_room.Refuse(frame);
    };
    // SceneGoesFirst.
    const auto scene_goes_first = [&](int64_t needed) {
      if (!pair_scene.Waits(frame, static_cast<uint64_t>(std::max<int64_t>(room(), 0)), static_cast<uint64_t>(needed), static_cast<uint64_t>(scene_kept ? SCENE : 0))) return false;
      if (scene_kept && scene_goes <= trace && tw_pair_mutant != 32) {
        scene_goes = trace + world.last_scene_goes_in;
      }
      return true;
    };
    const auto ensure_pair = [&](bool cleans_bounce) {
      if (!pair && !pair_failed) {
        if (!pair_scene.Due(frame)) return false;
        ++played.looks;
        const int64_t needed = KEPT + PAIR + (world.exact && tw_pair_mutant == 20 ? EXACT_MORE : 0) - (cleans_bounce ? bounce_nrd_bytes() : 0) - (tw_pair_mutant == 41 ? gi_bytes() : 0);
        if (room() < needed && scene_goes_first(needed)) return false;
        if (room() < needed) {
          refuse(true);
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
    torches_kept = torches_kept && torches_used + HISTORY_FRAMES >= trace;
    const bool torches_ask = asked && world.torches && world.in_view(trace);
    if (torches_ask) {
      torches_asked = trace;
      bool waits_for_scene = false;
      if (const int64_t needed = KEPT + pair_to_come() + (torches_kept ? 0 : TORCHES) - (tw_pair_mutant == 43 ? gi_bytes() : 0);
          !mode && !pair_failed && needed != KEPT && (!pair || tw_pair_mutant != 37)) {
        waits_for_scene = !pair_scene.Due(frame);
        if (!waits_for_scene) {
          ++played.looks;
          if (room() < needed) {
            waits_for_scene = tw_pair_mutant != 42 && scene_goes_first(needed);
            if (!waits_for_scene) {
              refuse(tw_pair_mutant != 38);
            }
          }
        }
      }
      played.asks_refused += (pair_failed ? 1 : 0);
      if (!pair_failed && !waits_for_scene) {
        played.torches_made += (torches_kept ? 0 : 1);
        torches_kept = true;
        torches_used = trace;
        played.too_much = played.too_much || (!mode && room() < KEPT);
        ensure_pair(every_pixel && !world.bounce_apart);
      }
    }
    const bool torches_lately = (tw_pair_mutant == 40 ? torches_ask : torches_asked + HISTORY_FRAMES >= trace);
    const bool by_pair = every_pixel && !world.bounce_apart && (mode || (torches_ask && !pair_failed) || (pair && torches_lately)) && ensure_pair(true);
    const int bounce_nrd_before = bounce_nrd;
    bounce_nrd = (by_pair || world.bounce_apart) ? -1 : (every_pixel ? 0 : 1);
    played.bounce_made += (bounce_nrd >= 0 && bounce_nrd != bounce_nrd_before) ? 1 : 0;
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
    if (by_pair && mode) {
      ensure_paths(false, 0);
    } else if (mode && !every_pixel && paths_refused) {
      ensure_paths(true, (tw_pair_mutant == 13 ? 0 : pair_to_come()));
    }
    if (!(paths && by_pair && mode)) {
      paths = paths && unasked < static_cast<int>(GOES_UNUSED);
      gi = (paths ? gi : (every_pixel ? 0 : 1));
    }
    played.both += (pair && bounce_nrd == 0) ? 1 : 0;
    const bool kept_long = torches_asked + HISTORY_FRAMES >= trace || tw_pair_mutant == 39;
    if (pair && pair_used + (kept_long ? HISTORY_FRAMES : static_cast<int>(GOES_UNUSED)) < trace) {
      pair = false;
      played.pair_gone_at = trace;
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
  // The hybrid's.
  int torches_made = -1;  // -1: not asked
  int both_most = 1 << 30;
  int bounce_made = -1;
  int pair_gone_by = 0;   // 0: not asked
};

int failures = 0;

void Cell(const char* what, const World& world, const Want& want) {
  int wrong = 0;
  for (int late = 1; late <= 16; ++late) {
    const Played played = Play(world, late);
    const bool right = played.pair_made == want.pair_made && played.paths_made == want.paths_made && played.looks <= want.looks_most
                       && played.swings <= want.swings_most && played.pair_at <= want.pair_by + late && !played.too_much && played.wide == want.wide && played.scene_stays == want.scene_stays
                       && (want.paths_made == 0 || played.paths_at <= played.pair_at + 4) && (want.torches_made < 0 || played.torches_made == want.torches_made)
                       && played.asks_refused <= 2 * late && played.both <= want.both_most && (want.bounce_made < 0 || played.bounce_made == want.bounce_made)
                       && (want.pair_gone_by == 0 || (played.pair_gone_at != 0 && played.pair_gone_at <= want.pair_gone_by));
    if (right) continue;
    if (wrong++ == 0) {
      std::printf("  %s, words %d late: WRONG: the pair made %d times (last %d, gone %d), ReSTIR PT %d times (last %d), the torches' memory %d times, asked %d times "
                  "while refused, %d looks, the resolution changed %d times, the Light Bounce's own denoiser made %d times, %d traces beside the pair%s%s%s\n", what,
                  late, played.pair_made, played.pair_at, played.pair_gone_at, played.paths_made, played.paths_at, played.torches_made, played.asks_refused, played.looks,
                  played.swings, played.bounce_made, played.both, (played.too_much ? ", too little left" : ""), (played.wide ? ", in 32 bits" : ""),
                  (played.scene_stays ? ", last frame's scene stands" : ""));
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
    // Its first no is the first again: refused in trace 2,900 it is looked for after 60 frames, whatever was before it was made.
    Cell(named("the mode off and on again"),
         {.free = [](int trace) { return ((trace >= 500 && trace < 2750) || trace >= 2910) ? BOTH + TORCHES : NEITHER; },
          .full = full,
          .asked = [](int trace) { return trace < 2000 || trace >= 2900; }},
         {.pair_made = 2, .paths_made = 2, .looks_most = 10, .swings_most = 6 * down, .pair_by = 2960});
  }
  // At every pixel the pair may come alone, as in a first frame; below that not: it would go again.
  Cell("Full: room for the pair alone from trace 500 on", {.free = From(500, PAIR_ALONE + TORCHES)}, {.pair_made = 1, .looks_most = 7, .pair_by = 901});
  for (const bool torches : {true, false}) {
    Cell((torches ? "Half: room for the pair alone from trace 500 on" : "Half: the same, no torch"), {.free = From(500, PAIR_ALONE + (torches ? TORCHES : 0)), .full = false, .torches = torches},
         {.looks_most = LOOKS_IN_5000, .swings_most = 1});
  }
  // Global Illumination at ReSTIR GI: the torches' light alone asks for the pair, and one question holds for it and for their own memory.
  const When never = [](int) { return false; };
  for (const bool full : {true, false}) {
    const int down = (full ? 0 : 1);
    const char* const at = (full ? "Full" : "Half");
    auto named = [at, text = std::vector<char>(160)](const char* what) mutable {
      std::snprintf(text.data(), text.size(), "%s, hybrid: %s", at, what);
      return text.data();
    };
    // Where the pair takes the Light Bounce's light the own denoiser's memory is its; else both stand.
    const int64_t just = KEPT + PAIR + TORCHES + (full ? GI[0] : GI[1] + BOUNCE_NRD[1]);
    Cell(named("room"), {.free = Always(just), .full = full, .whole = never},
         {.pair_made = 1, .looks_most = 2, .swings_most = down, .pair_by = 0, .torches_made = 1});
    // Last frame's scene has to go first for that question too: no refusal is told. One MB too little without it, once ReSTIR GI stands: the no, two
    // looks later than in a cell without that scene.
    Cell(named("last frame's scene stands in the way"), {.free = Always(just), .full = full, .whole = never, .last_scene = true},
         {.pair_made = 1, .looks_most = 3, .swings_most = down, .pair_by = 5, .torches_made = 1});
    Cell(named("last frame's scene stands in the way, one MB too little beside ReSTIR GI"),
         {.free = Always(just - 1), .full = full, .whole = never, .last_scene = true}, {.looks_most = LOOKS_IN_5000 + 2, .swings_most = down, .torches_made = 0});
    Cell(named("refused, room for the pair alone from trace 500 on"), {.free = From(500, just), .full = full, .whole = never},
         {.pair_made = 1, .looks_most = 8, .swings_most = down, .pair_by = 901, .torches_made = 1});
    Cell(named("the same, chosen at trace 300, refused at ReSTIR PT"), {.free = From(500, just), .full = full, .whole = [](int trace) { return trace < 300; }},
         {.pair_made = 1, .looks_most = 8, .swings_most = down, .pair_by = 901});
    Cell(named("a torch comes at trace 300, room but for the Light Bounce's own denoiser"),
         {.free = Always(just - (full ? 1 : BOUNCE_NRD[1])), .full = full, .in_view = [](int trace) { return trace >= 300; }, .whole = never},
         {.looks_most = LOOKS_IN_5000, .swings_most = down, .torches_made = 0});
    Cell(named("another cleans the bounce"), {.free = Always(KEPT + PAIR + TORCHES + GI[full ? 0 : 1]), .full = full, .whole = never, .bounce_apart = true},
         {.pair_made = 1, .looks_most = 2, .swings_most = down, .pair_by = 0, .torches_made = 1});
    // The last torch goes at trace 1,000, for longer than their memory stays; that finds no room again until trace 3,000.
    Cell(named("a torch back while the pair still lives, their memory gone, no room"),
         {.free = [just](int trace) { return (trace < 1500 || trace >= 3000) ? just : NEITHER; },
          .full = full,
          .in_view = [](int trace) { return trace <= 1000 || trace >= 1610; },
          .whole = never},
         {.pair_made = 2, .looks_most = 11, .swings_most = down, .pair_by = 3530, .torches_made = 2});
    Cell(named("the last torch gone at trace 1,000"), {.free = Always(2 * just), .full = full, .in_view = [](int trace) { return trace <= 1000; }, .whole = never},
         {.pair_made = 1, .looks_most = 2, .swings_most = down, .pair_by = 0, .torches_made = 1, .both_most = 121, .bounce_made = 1, .pair_gone_by = 1722});
    Cell(named("a torch back 599 traces later"), {.free = Always(2 * just), .full = full, .in_view = [](int trace) { return trace <= 1000 || trace >= 1599; }, .whole = never},
         {.pair_made = 1, .looks_most = 3, .swings_most = down, .pair_by = 0, .both_most = 0, .bounce_made = (full ? 0 : 1)});
  }
  Cell("Half: refused in the hybrid, ReSTIR PT chosen at trace 300, room for the pair alone",
       {.free = From(500, KEPT + PAIR + TORCHES + GI[1] + BOUNCE_NRD[1]), .full = false, .whole = [](int trace) { return trace >= 300; }},
       {.looks_most = LOOKS_IN_5000, .swings_most = 1});
}

// NRD's other denoisers (rt_d3d12.hpp EnsureNrd), each refused in turn while the card holds all others. At Half the Light Bounce runs in SH mode
// where the last request could have, else in NORMAL, and each takes the other's place.
enum Signal { SUN, OCCLUSION, REFLECTIONS, SPECULAR_OCCLUSION, LATE_SUN, BOUNCE, BOUNCE_SH, SIGNALS };
constexpr const char* SIGNAL_NAMES[SIGNALS] = {"the sun", "AO", "the reflections", "the specular occlusion", "late light's sun", "the Light Bounce", "the Light Bounce in SH mode"};
constexpr int64_t SIGNAL_MB[SIGNALS] = {348, 245, 577, 277, 348, 498, 759};  // the whole picture's, the bounce's too

struct SignalWorld {
  int short_one = SIGNALS;         // it finds one MB too little until `room_from`; SIGNALS: none
  int room_from = 1 << 30;
  int64_t beside = 0;              // free beyond what just suffices, for the short one
  bool half = false;               // the Light Bounce below the render size: SH mode is asked
  int smaller_from = 1 << 30;      // the Light Bounce at half its width and height from here on, and the short one finds no more than before
  int new_scene_at = 0;
  bool last_scene = false;         // its memory is what the short one lacks
  int again_at = 0;                // every denoiser is made again at its size (NRD Exact Light switched), with little left free
  int traces = 5000;
};

struct SignalsPlayed {
  int made[SIGNALS] = {};
  int made_at[SIGNALS] = {};       // last
  int looks[SIGNALS] = {};
  int off_told[SIGNALS] = {};      // traces whose answer had it off, though asked
  int page[SIGNALS + 1] = {};      // traces with the page's line; the last: with nothing refused
  int raw_bounce = 0;              // traces in which neither of its forms ran
  int swaps = 0;                   // a living NORMAL form gone
  bool too_much = false;
};

SignalsPlayed PlaySignals(const SignalWorld& world, int late) {
  SignalsPlayed played;
  struct State {
    bool made = false;
    bool failed = false;
    PairRoom room;
    SceneWait scene;
    int64_t needed = 0;  // MB at its last look
    int64_t asked = 0;   // and at its last ask: they stand for the size
    int64_t holds = 0;   // as last made
    int used = -1000;
  } states[SIGNALS];
  std::vector<bool> sh_said(static_cast<size_t>(late), false);
  bool scene_kept = world.last_scene;
  int scene_goes = 0;
  for (int trace = 1; trace <= world.traces; ++trace) {
    const uint32_t frame = 1000 + static_cast<uint32_t>(trace);
    scene_kept = scene_kept && trace != scene_goes;
    const bool again = trace == world.again_at;
    const auto ask_again = [](State* state) {
      state->failed = state->failed && !state->room.Refused();
      state->room = {};
      state->scene = {};
    };
    if (trace == world.new_scene_at) {
      for (State& state : states) ask_again(&state);
    }
    const auto size = [&](int signal) { return (signal >= BOUNCE && trace >= world.smaller_from) ? SIGNAL_MB[signal] / 4 : SIGNAL_MB[signal]; };
    const auto holds = [&](int signal) { return states[signal].made ? states[signal].holds : 0; };
    // NrdAskedAt.
    const auto asked_at = [&](int signal, bool forgets) {
      State& state = states[signal];
      if (state.asked != size(signal) && forgets) {
        ask_again(&state);
      }
      state.asked = size(signal);
    };
    // The page's word, before the frame's asks.
    bool waits = false;
    for (int signal = 0; signal < SIGNALS; ++signal) {
      waits = waits || (states[signal].room.Refused() && states[signal].used + static_cast<int>(GOES_UNUSED) >= trace && (signal != BOUNCE_SH || tw_pair_mutant == 48));
    }
    bool any = false;
    for (int signal = 0; signal < BOUNCE_SH; ++signal) any = any || states[signal].failed;
    played.page[any ? 0 : SIGNALS] += waits ? 1 : 0;
    // What the card has for `signal` when it asks, `held` of it by what goes.
    const auto room = [&](int signal, int64_t held) {
      if (again) return int64_t{100};
      if (signal != world.short_one) return int64_t{100000};
      const bool enough = trace >= world.room_from || (world.last_scene && !scene_kept);
      return KEPT + SIGNAL_MB[signal] - held + world.beside - (enough ? 0 : 1);
    };
    const auto comes_back = [&](int signal, int64_t held) {
      State& state = states[signal];
      if (!state.failed) return true;
      if (tw_pair_mutant == 45 || !state.room.Due(frame)) return false;
      ++played.looks[signal];
      const bool yes = state.room.Decide(frame, static_cast<uint64_t>(room(signal, held)), static_cast<uint64_t>(std::max<int64_t>(KEPT + state.needed - held, 0)), 0) == PairRoom::Look::YES;
      state.failed = !yes;
      return yes;
    };
    const auto ensure = [&](int signal, int replaces) {
      State& state = states[signal];
      state.used = trace;
      if (state.made && state.holds == size(signal) && !again) return true;
      const int64_t other = (replaces != SIGNALS) ? holds(replaces) : 0;
      asked_at(signal, tw_pair_mutant != 51);
      const int64_t held = holds(signal) + other;
      if (!comes_back(signal, held)) return false;
      state.needed = size(signal);
      if ((holds(signal) < size(signal) || tw_pair_mutant == 50) && (size(signal) > held || tw_pair_mutant == 50) && tw_pair_mutant != 44) {
        if (!state.scene.Due(frame)) return false;
        ++played.looks[signal];
        const int64_t needed = KEPT + size(signal) - (tw_pair_mutant == 46 ? 0 : held);
        if (room(signal, held) < needed) {
          if (state.scene.Waits(frame, static_cast<uint64_t>(room(signal, held)), static_cast<uint64_t>(needed), static_cast<uint64_t>(scene_kept ? SCENE : 0)) && tw_pair_mutant != 49) {
            scene_goes = (scene_goes > trace ? scene_goes : trace + 2);
            return false;
          }
          state.failed = true;
          state.made = false;
          state.room.Refuse(frame);
          return false;
        }
      }
      played.too_much = played.too_much || (!state.made && room(signal, held) - size(signal) + held < KEPT);
      if (other != 0) {
        states[replaces].made = false;
        played.swaps += (replaces == BOUNCE ? 1 : 0);
      }
      state.made = true;
      state.holds = size(signal);
      state.room.Made();
      ++played.made[signal];
      played.made_at[signal] = trace;
      return true;
    };
    for (int signal = SUN; signal <= LATE_SUN; ++signal) {
      played.off_told[signal] += ensure(signal, SIGNALS) ? 0 : 1;
    }
    bool ran = false;
    asked_at(BOUNCE_SH, tw_pair_mutant != 52);
    if (world.half && sh_said[sh_said.size() - static_cast<size_t>(late)]) {
      if (tw_pair_mutant == 47 && !states[BOUNCE_SH].made && states[BOUNCE].made && (!states[BOUNCE_SH].failed || states[BOUNCE_SH].room.Due(frame))) {
        states[BOUNCE].made = false;
        ++played.swaps;
      }
      ran = comes_back(BOUNCE_SH, holds(BOUNCE)) && ensure(BOUNCE_SH, BOUNCE);
      played.off_told[BOUNCE_SH] += ran ? 0 : 1;
    }
    if (!ran) {
      ran = ensure(BOUNCE, BOUNCE_SH);
      played.off_told[BOUNCE] += ran ? 0 : 1;
    }
    played.raw_bounce += ran ? 0 : 1;
    sh_said.push_back(ran && (!states[BOUNCE_SH].failed || states[BOUNCE_SH].room.Due(frame)));
  }
  return played;
}

void SignalCells() {
  const auto cell = [](const std::string& what, const SignalWorld& world, const std::function<bool(const SignalsPlayed&, int)>& right) {
    int wrong = 0;
    for (int late = 1; late <= 16; ++late) {
      const SignalsPlayed played = PlaySignals(world, late);
      if (!played.too_much && played.page[SIGNALS] <= 1 && right(played, late)) continue;
      if (wrong++ == 0) {
        std::printf("  %s, words %d late: WRONG:", what.c_str(), late);
        for (int signal = 0; signal < SIGNALS; ++signal) {
          std::printf(" %s made %d (last %d), %d looks, %d off;", SIGNAL_NAMES[signal], played.made[signal], played.made_at[signal], played.looks[signal], played.off_told[signal]);
        }
        std::printf(" the page's line %d, for nothing %d, no bounce %d, swaps %d%s\n", played.page[0], played.page[SIGNALS], played.raw_bounce, played.swaps, played.too_much ? ", too little left" : "");
      }
    }
    failures += (wrong != 0 ? 1 : 0);
    if (wrong == 0 && tw_pair_mutant == 0) {
      std::printf("  %s: right\n", what.c_str());
    }
  };
  // All others stand from the first trace that asks them, once.
  const auto others_stand = [](const SignalsPlayed& played, int but) {
    for (int signal = SUN; signal <= BOUNCE; ++signal) {
      if (signal != but && (played.made[signal] != 1 || played.made_at[signal] != 1 || played.off_told[signal] != 0)) return false;
    }
    return true;
  };
  cell("NRD's others: room for all", {}, [&](const SignalsPlayed& played, int) { return others_stand(played, SIGNALS) && played.page[0] == 0; });
  for (int signal = SUN; signal <= BOUNCE; ++signal) {
    const std::string name = std::string("NRD's others: ") + SIGNAL_NAMES[signal];
    cell(name + " refused, room from trace 500 on", {.short_one = signal, .room_from = 500}, [&, signal](const SignalsPlayed& played, int) {
      return others_stand(played, signal) && played.made[signal] == 1 && played.made_at[signal] == 901 && played.off_told[signal] == 900 && played.page[0] == 900 && played.looks[signal] == 6;
    });
    cell(name + " refused for good", {.short_one = signal}, [&, signal](const SignalsPlayed& played, int) {
      return others_stand(played, signal) && played.made[signal] == 0 && played.looks[signal] == LOOKS_IN_5000 && played.page[0] == 4999;
    });
    cell(name + " refused, room from trace 490 on, a new scene at 500", {.short_one = signal, .room_from = 490, .new_scene_at = 500},
         [&, signal](const SignalsPlayed& played, int) { return others_stand(played, signal) && played.made_at[signal] == 500; });
    // It goes, and no refusal is told.
    cell(name + ": last frame's scene stands in the way", {.short_one = signal, .last_scene = true},
         [&, signal](const SignalsPlayed& played, int) { return others_stand(played, signal) && played.made_at[signal] == 5 && played.off_told[signal] == 4 && played.page[0] == 0; });
  }
  cell("NRD's others: all made again at their size with 100 MB free", {.again_at = 300}, [](const SignalsPlayed& played, int) {
    return std::ranges::all_of(std::span(played.made).first(BOUNCE_SH), [](int made) { return made == 2; }) && played.page[0] == 0 && played.raw_bounce == 0;
  });
  cell("Half: SH mode takes NORMAL's place, its memory counts", {.short_one = BOUNCE_SH, .room_from = 0, .half = true}, [](const SignalsPlayed& played, int late) {
    return played.made[BOUNCE] == 1 && played.made[BOUNCE_SH] == 1 && played.made_at[BOUNCE_SH] == 1 + late && played.raw_bounce == 0 && played.page[0] == 0;
  });
  // NORMAL cleans the light all the while, and no look costs it its history.
  cell("Half: SH mode refused, room from trace 500 on", {.short_one = BOUNCE_SH, .room_from = 500, .half = true}, [](const SignalsPlayed& played, int late) {
    return played.made[BOUNCE] == 1 && played.made[BOUNCE_SH] == 1 && played.made_at[BOUNCE_SH] >= 500 && played.made_at[BOUNCE_SH] <= 901 + (6 * late) + late
           && played.swaps == 1 && played.raw_bounce == 0 && played.page[0] == 0;
  });
  // The player lowers the bounce's resolution, and what was refused fits: at once, not at the refusal's next look, which would ask for the old size.
  cell("NRD's others: the Light Bounce refused at Full, Half from trace 500 on", {.short_one = BOUNCE, .smaller_from = 500}, [&](const SignalsPlayed& played, int) {
    return others_stand(played, BOUNCE) && played.made[BOUNCE] == 1 && played.made_at[BOUNCE] == 500 && played.raw_bounce == 499 && played.page[0] == 499;
  });
  cell("Half: SH mode refused, Quarter from trace 500 on", {.short_one = BOUNCE_SH, .half = true, .smaller_from = 500}, [](const SignalsPlayed& played, int late) {
    // Twice where the answer to a look at the old size came just then: SH mode, NORMAL until the new answer, SH mode.
    return played.made[BOUNCE_SH] >= 1 && played.made[BOUNCE_SH] <= 2 && played.made_at[BOUNCE_SH] >= 500 && played.made_at[BOUNCE_SH] <= 500 + late && played.raw_bounce == 0
           && played.page[0] == 0;
  });
}

}  // namespace

int main() {
  std::printf("as it ships\n");
  Cells();
  SignalCells();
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
      {34, "WIRING: the look asks for ReSTIR PT's memory in the hybrid too"},
      {35, "WIRING: by the choice at the refusal, not by this trace's"},
      {36, "WIRING: the Light Bounce's own denoiser counts as free where it stays"},
      {37, "WIRING: no question for the torches' memory while the pair lives"},
      {38, "WIRING: the add-on is not told of the refusal"},
      {39, "WIRING: the pair kept long behind its last torch"},
      {40, "WIRING: the bounce leaves the pair with the last torch"},
      {41, "WIRING: the pair's own question does not count ReSTIR GI's memory"},
      {42, "WIRING: the one question for the torches' memory and the pair does not wait for last frame's scene"},
      {43, "WIRING: that question does not count ReSTIR GI's memory"},
      {44, "WIRING: another of NRD's denoisers is made without a question"},
      {45, "WIRING: refused once, it stays off"},
      {46, "WIRING: SH mode's question does not count the NORMAL form it replaces"},
      {47, "WIRING: the NORMAL form goes before SH mode's look"},
      {48, "WIRING: the page speaks of SH mode's refusal while the NORMAL form cleans"},
      {49, "WIRING: last frame's scene does not go first for them"},
      {50, "WIRING: one made again at its size is asked"},
      {51, "WIRING: a refusal is kept over a change of size"},
      {52, "WIRING: SH mode's is, for its look comes before its making"},
  };
  for (const auto& [number, what] : FAULTS) {
    tw_pair_mutant = number;
    failures = 0;
    std::printf("fault %d: %s\n", number, what);
    Cells();
    SignalCells();
    std::printf("fault %d: %s (%d cells red)\n", number, (failures != 0 ? "CAUGHT" : "MISSED"), failures);
    passed = passed && failures != 0;
  }
  std::printf("%s\n", passed ? "ALL PASSED" : "FAILED");
  return passed ? 0 : 1;
}
