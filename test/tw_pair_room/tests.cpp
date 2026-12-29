// NVIDIA's NRD on the torches' and the paths' light (the pair, R-2412) is made without a look at the card's free memory [NV: RTXDI FullSample fdbd9b3
// SceneRenderer.cpp:905-909; dxvk-remix a437ee8 rtx_nrd_context.cpp:353-357], while ReSTIR PT and last frame's scene keep their questions: some thousand
// traces between a stand-in for the add-on (rt_core.hpp Trace: each word comes `late` traces after it was said) and one for the helper (rt_d3d12.hpp
// Trace, EnsurePair, Paths, EnsurePt, DecideLastScene). The whole path-traced mode with NRD is asked, or in the hybrid the torches' light alone.
// And SceneWait (dlaa_helper\rt_pair_room.hpp), as it ships, between the fog's light cells and last frame's scene (EnsureFogCells). No card, a second.
// Every cell with words 1 to 16 traces late. MB at 3840 x 2160.
// tw_pair_mutant: the planted faults, those of the header (run.ps1 edits a copy) and those of the calls around it (here); each must turn a cell red.
// NVIDIA room: none fits, they judge light; here the order and the times of what is made and asked are under test.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <vector>

#include "rt_pair_room.hpp"

namespace {

using twattila::dlaa_helper::PairRoom;
using twattila::dlaa_helper::SceneWait;

constexpr int64_t FLOOR = 512;                        // under it last frame's scene goes by itself (VIDEO_ROOM_FLOOR)
constexpr int64_t KEPT = 896;                         // stays free of who asks (VIDEO_ROOM_KEPT)
constexpr int64_t PAIR = 1004;
constexpr int64_t EXACT_MORE = 562;                   // NRD Exact Light's 32 bits, beyond PAIR
constexpr int64_t REFLECTIONS_MORE = 302;             // and those of the reflections, made before the mode was chosen
constexpr int64_t PATHS = 900;                        // ReSTIR PT
constexpr int64_t TORCHES = 822;                      // the torches' own memory: made in the trace, before the pair, without a question too (EnsureDi)
constexpr int64_t GI[] = {380, 95};                   // ReSTIR GI at Full and at Half
constexpr int64_t BOUNCE_NRD[] = {593, 148};          // the Light Bounce's own denoiser
constexpr int64_t SCENE = 1000;                       // last frame's scene
constexpr int64_t NEITHER = 1500;                     // free, before all that this mode holds
constexpr int64_t PAIR_ALONE = KEPT + PAIR + GI[0];   // room beside the pair, not for ReSTIR PT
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
  When can = [](int) { return true; };    // Windows gives the pair its textures
  bool bounce_apart = false;              // AMD's or the built-in filter cleans the Light Bounce
  int new_scene_at = 0;
  int new_size_at = 0;         // every texture is made again
  bool last_scene = false;     // last frame's is kept
  int last_scene_goes_in = 2;  // traces from its being asked back to the card's having its memory; the card's number has it one later
  bool exact = false;          // NRD Exact Light on
  bool exact_before = false;   // and the reflections in 32 bits before the mode is asked
  int traces = 5000;
};

struct Played {
  int tries = 0;          // times that Windows was asked for the pair's textures
  int pair_made = 0;      // times
  int pair_at = 0;        // last
  int paths_made = 0;
  int paths_at = 0;
  int swings = 0;         // the Light Bounce's resolution changed
  bool too_much = false;  // less than KEPT left free where ReSTIR PT was made
  bool wide = false;      // the pair in 32 bits, as last made
  bool scene_stays = false;
  int torches_made = 0;  // their own memory
  int asks_refused = 0;  // the torches' requests while the pair can not be made
  int beside = 0;        // the pair made while the Light Bounce's own denoiser, whose light it takes, still stands
  int both = 0;          // traces with the pair and that denoiser, both at every pixel
  int bounce_made = 0;   // that denoiser
  int pair_gone_at = 0;  // last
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
  bool pair = false;
  bool pair_failed = false;
  bool pair_off = false;  // rt_nrd_off
  int pair_used = 0;
  int bounce_nrd = -1;  // -1: none, 0: Full, 1: Half
  int gi = -1;
  bool paths = false;
  bool paths_refused = false;
  bool paths_want_room = false;
  bool scene_was_there = false;
  int paths_again = 0;
  int paths_refusals = 0;
  int unasked = 0;
  bool torches_kept = false;
  int torches_used = 0;
  int torches_asked = -HISTORY_FRAMES - 1;  // pair_.asked_frame
  bool scene_kept = world.last_scene;
  int scene_goes = 0;
  int scene_gone = 0;
  int64_t reflections_more = (world.exact_before ? REFLECTIONS_MORE : 0);
  for (int trace = 1; trace <= world.traces; ++trace) {
    const auto gi_bytes = [&] { return (gi < 0) ? 0 : GI[gi]; };
    const auto room = [&] {
      return world.free(trace) - (pair ? PAIR + (played.wide ? EXACT_MORE : 0) : 0) - ((bounce_nrd < 0) ? 0 : BOUNCE_NRD[bounce_nrd]) - gi_bytes() - (paths ? PATHS : 0)
             - ((scene_kept || trace == scene_gone) ? SCENE : 0) - (torches_kept ? TORCHES : 0) - reflections_more;
    };
    const auto scene_asked_back = [&] {
      if (scene_kept && scene_goes <= trace) {
        scene_goes = trace + world.last_scene_goes_in;
      }
    };

    // The add-on.
    const Words heard = told[told.size() - static_cast<size_t>(late)];
    const bool asked = world.asked(trace) && !heard.pair_off;
    const bool mode = asked && world.whole(trace);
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

    // The trace. Last frame's scene goes where it was asked back, and by itself under the lower number.
    if (scene_kept && (trace == scene_goes || (trace > 1 && room() < FLOOR && tw_pair_mutant != 71))) {
      scene_kept = false;
      scene_gone = trace;
    }
    if (trace == world.new_size_at) {
      pair = false;
      pair_failed = pair_failed && tw_pair_mutant == 68;
      pair_off = false;
      bounce_nrd = -1;
      gi = -1;
      paths = false;
      paths_refused = false;
      torches_kept = false;
    }
    if (trace == world.new_scene_at) {
      paths_refused = false;
      if (tw_pair_mutant == 69) {
        pair_failed = false;
        pair_off = false;
      }
    }
    unasked = (mode ? 0 : unasked + 1);
    if (unasked >= 2) {
      paths_refused = false;
    }

    // The torches' request, then the Light Bounce's.
    const auto ensure_pair = [&](bool cleans_bounce) {
      if (!pair && !pair_failed) {
        ++played.tries;
        if (cleans_bounce && tw_pair_mutant != 67) {
          bounce_nrd = -1;
        }
        if (tw_pair_mutant == 70 && room() < KEPT + PAIR) {
          scene_asked_back();
        }
        if (!world.can(trace) || (tw_pair_mutant == 64 && room() < KEPT + PAIR)) {
          pair_failed = tw_pair_mutant != 65;
          pair_off = pair_off || tw_pair_mutant != 38;
          return false;
        }
        // EnsureNrd's look for the 32 bits, beside what ReSTIR PT still takes.
        played.wide = world.exact && room() >= KEPT + PAIR + EXACT_MORE + (paths || tw_pair_mutant == 19 ? 0 : PATHS - gi_bytes());
        pair = true;
        ++played.pair_made;
        played.pair_at = trace;
        played.beside += (cleans_bounce && bounce_nrd >= 0) ? 1 : 0;
      }
      if (pair) {
        pair_used = trace;
      }
      return pair;
    };
    torches_kept = torches_kept && torches_used + HISTORY_FRAMES >= trace;
    const bool torches_ask = asked && world.torches && world.in_view(trace);
    if (torches_ask) {
      torches_asked = trace;
      played.asks_refused += (pair_failed ? 1 : 0);
      if (!pair_failed) {
        played.torches_made += (torches_kept ? 0 : 1);
        torches_kept = true;
        torches_used = trace;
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
      const int64_t needed = PATHS + beside + KEPT - gi_bytes();
      if (room() >= needed) {
        if (look_only) return;  // it stays due
        paths = true;
        paths_refused = false;
        gi = -1;
        ++played.paths_made;
        played.paths_at = trace;
        played.too_much = played.too_much || room() < KEPT;
        return;
      }
      reflections_more = (tw_pair_mutant == 21 ? reflections_more : 0);  // nrd_exact_yields_
      // EnsurePt's own wait for last frame's scene.
      const bool scene_there = scene_kept || trace == scene_gone;
      const bool waited = paths_refused && paths_want_room;
      paths_want_room = !paths_refused || (waited && (scene_there || scene_was_there)) || (!waited && scene_kept && room() + SCENE >= needed);
      scene_was_there = scene_there;
      paths_refusals = (paths_refused ? paths_refusals + (paths_want_room ? 0 : 1) : 0);
      paths_again = trace + (paths_want_room ? static_cast<int>(SceneWait::LEAVING_FRAMES) : (60 << std::min(paths_refusals - 1, 6)));
      paths_refused = true;
      if (paths_want_room) {
        scene_asked_back();
      }
    };
    if (by_pair && mode) {
      ensure_paths(false, 0);
    } else if (mode && !every_pixel && paths_refused) {
      ensure_paths(true, (pair || tw_pair_mutant == 13 ? 0 : PAIR - ((bounce_nrd < 0) ? 0 : BOUNCE_NRD[bounce_nrd])));  // PairBytesToCome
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
  int tries = 1;
  int pair_made = 1;
  int paths_made = 0;
  int swings_most = 0;
  int pair_by = 1;   // the last trace in which it may be made
  int paths_by = 0;  // the same for ReSTIR PT, without the words' way to and fro
  bool wide = false;
  bool scene_stays = false;
  int torches_made = -1;  // -1: not asked
  int both_most = 1 << 30;
  int bounce_made = -1;
  int pair_gone_by = 0;  // 0: not asked
};

int failures = 0;

void Cell(const char* what, const World& world, const Want& want) {
  int wrong = 0;
  for (int late = 1; late <= 16; ++late) {
    const Played played = Play(world, late);
    const bool right = played.tries == want.tries && played.pair_made == want.pair_made && played.paths_made == want.paths_made && played.swings <= want.swings_most
                       && played.pair_at <= want.pair_by + (want.pair_by > 1 ? late : 0) && played.paths_at <= want.paths_by + (want.paths_by > 1 ? 2 * late : 0)
                       && !played.too_much && played.wide == want.wide && played.scene_stays == want.scene_stays && played.beside == 0 && played.asks_refused <= 2 * late
                       && (want.torches_made < 0 || played.torches_made == want.torches_made) && played.both <= want.both_most
                       && (want.bounce_made < 0 || played.bounce_made == want.bounce_made)
                       && (want.pair_gone_by == 0 || (played.pair_gone_at != 0 && played.pair_gone_at <= want.pair_gone_by));
    if (right) continue;
    if (wrong++ == 0) {
      std::printf("  %s, words %d late: WRONG: the pair tried %d times, made %d times (last %d, gone %d), ReSTIR PT %d times (last %d), the torches' memory %d times, asked %d "
                  "times while it can not be made, the resolution changed %d times, the Light Bounce's own denoiser made %d times, %d traces beside the pair, %d times at its "
                  "making%s%s%s\n", what,
                  late, played.tries, played.pair_made, played.pair_at, played.pair_gone_at, played.paths_made, played.paths_at, played.torches_made, played.asks_refused,
                  played.swings, played.bounce_made, played.both, played.beside, (played.too_much ? ", too little left" : ""), (played.wide ? ", in 32 bits" : ""),
                  (played.scene_stays ? ", last frame's scene stands" : ""));
    }
  }
  failures += (wrong != 0 ? 1 : 0);
  if (wrong == 0 && tw_pair_mutant == 0) {
    std::printf("  %s: right\n", what);
  }
}

std::function<int64_t(int)> Always(int64_t free) {
  return [free](int) { return free; };
}
std::function<int64_t(int)> From(int trace, int64_t free) {
  return [trace, free](int now) { return (now < trace) ? NEITHER : free; };
}

void Cells() {
  const When never = [](int) { return false; };
  for (const bool full : {true, false}) {
    const int down = (full ? 0 : 1);  // Half: once to the player's own
    const char* const at = (full ? "Full" : "Half");
    auto named = [at, text = std::vector<char>(160)](const char* what) mutable {
      std::snprintf(text.data(), text.size(), "%s: %s", at, what);
      return text.data();
    };
    Cell(named("room for both"), {.free = Always(BOTH + TORCHES), .full = full}, {.paths_made = 1, .paths_by = 1});
    // The pair comes all the same, in the first trace, and ReSTIR PT alone is refused.
    Cell(named("room for neither"), {.free = Always(NEITHER), .full = full}, {.swings_most = down});
    Cell(named("room for neither, no torch"), {.free = Always(NEITHER), .full = full, .torches = false}, {.swings_most = down});
    Cell(named("room beside the pair, not for ReSTIR PT, no torch"), {.free = Always(PAIR_ALONE), .full = full, .torches = false}, {.swings_most = down});
    // ReSTIR PT's looks after a no at trace 1: 5, 65, 185, 425, 905. At Half, beside torches, they do not count the Light Bounce's own denoiser as free.
    const int64_t both = BOTH + TORCHES + (full ? 0 : BOUNCE_NRD[1]);
    Cell(named("room for both from trace 500 on"), {.free = From(500, both), .full = full}, {.paths_made = 1, .swings_most = 2 * down, .paths_by = 905});
    // Below the render size the pair has no light to clean until ReSTIR PT comes: it goes, and comes back with it.
    Cell(named("the same, no torch"), {.free = From(500, BOTH), .full = full, .torches = false},
         {.tries = 1 + down, .pair_made = 1 + down, .paths_made = 1, .swings_most = 2 * down, .pair_by = (full ? 1 : 905 + 16), .paths_by = 905});
    // Words later than ANSWER_FRAMES send the add-on to the player's own resolution and back once more.
    Cell(named("room for both from trace 490 on, a new scene at 500"), {.free = From(490, BOTH + TORCHES), .full = full, .new_scene_at = 500},
         {.paths_made = 1, .swings_most = 4 * down, .paths_by = 500});
    // Last frame's scene goes for ReSTIR PT, by that one's own wait, never for the pair.
    Cell(named("last frame's scene stands in ReSTIR PT's way"), {.free = Always(BOTH + TORCHES), .full = full, .last_scene = true}, {.paths_made = 1, .paths_by = 5});
    Cell(named("the same, gone in the very trace of the next look"), {.free = Always(BOTH + TORCHES), .full = full, .last_scene = true, .last_scene_goes_in = 4},
         {.paths_made = 1, .paths_by = 9});
    // NRD Exact Light: 32 bits where they fit beside all else, and never no ReSTIR PT for want of them.
    Cell(named("NRD Exact Light, room for both and the 32 bits"), {.free = Always(BOTH + EXACT_MORE + TORCHES), .full = full, .exact = true},
         {.paths_made = 1, .paths_by = 1, .wide = true});
    Cell(named("NRD Exact Light, room for both but not the 32 bits"), {.free = Always(BOTH + EXACT_MORE + TORCHES - 1), .full = full, .exact = true},
         {.paths_made = 1, .paths_by = 1});
    Cell(named("NRD Exact Light, room for neither: the pair in 16 bits"), {.free = Always(NEITHER), .full = full, .exact = true}, {.swings_most = down});
    Cell(named("NRD Exact Light, the reflections had their 32 bits before the mode, room for both in 16"),
         {.free = Always(BOTH + TORCHES), .full = full, .asked = [](int trace) { return trace >= 200; }, .exact = true, .exact_before = true},
         {.paths_made = 1, .swings_most = 2 * down, .pair_by = 200, .paths_by = 204});
    // Its first no is the first again: refused in trace 2,900 it is looked for after 4 and 60 frames, whatever was before it was made.
    Cell(named("the mode off and on again"),
         {.free = [both](int trace) { return ((trace >= 500 && trace < 2750) || trace >= 2910) ? both : NEITHER; },
          .full = full,
          .asked = [](int trace) { return trace < 2000 || trace >= 2900; }},
         {.tries = 2, .pair_made = 2, .paths_made = 2, .swings_most = 6 * down, .pair_by = 2900, .paths_by = 2964});
    // Windows really has no memory for it: one try, the add-on is told, and the next one comes with new textures alone.
    Cell(named("it can not be made"), {.free = Always(BOTH + TORCHES), .full = full, .can = never}, {.pair_made = 0, .swings_most = down, .torches_made = 1, .bounce_made = 1 + down});
    Cell(named("it can not be made, a new scene at 500"), {.free = Always(BOTH + TORCHES), .full = full, .can = never, .new_scene_at = 500}, {.pair_made = 0, .swings_most = down});
    Cell(named("it can not be made before trace 490, a new size at 500"),
         {.free = Always(BOTH + TORCHES), .full = full, .can = [](int trace) { return trace >= 490; }, .new_size_at = 500},
         {.tries = 2, .paths_made = 1, .swings_most = 2 * down, .pair_by = 500, .paths_by = 500});
    Cell(named("it can not be made, a new size at 500"), {.free = Always(BOTH + TORCHES), .full = full, .can = never, .new_size_at = 500},
         {.tries = 2, .pair_made = 0, .swings_most = 3 * down});
  }
  // Global Illumination at ReSTIR GI: the torches' light alone asks for the pair. Neither it nor their own memory asks for room.
  for (const bool full : {true, false}) {
    const int down = (full ? 0 : 1);
    const char* const at = (full ? "Full" : "Half");
    auto named = [at, text = std::vector<char>(160)](const char* what) mutable {
      std::snprintf(text.data(), text.size(), "%s, hybrid: %s", at, what);
      return text.data();
    };
    // All that this mode holds. Where the pair takes the Light Bounce's light, that one's own denoiser goes for it; else both stand.
    const int64_t all = PAIR + TORCHES + (full ? GI[0] : GI[1] + BOUNCE_NRD[1]);
    Cell(named("room"), {.free = Always(all + KEPT), .full = full, .whole = never}, {.swings_most = down, .torches_made = 1, .both_most = 0});
    Cell(named("no room"), {.free = Always(NEITHER), .full = full, .whole = never}, {.swings_most = down, .torches_made = 1});
    Cell(named("last frame's scene, 512 MB left beside it"), {.free = Always(all + SCENE + FLOOR), .full = full, .whole = never, .last_scene = true},
         {.swings_most = down, .scene_stays = true, .torches_made = 1});
    Cell(named("last frame's scene, 511 MB left beside it: it goes by itself"), {.free = Always(all + SCENE + FLOOR - 1), .full = full, .whole = never, .last_scene = true},
         {.swings_most = down, .torches_made = 1});
    Cell(named("ReSTIR PT chosen at trace 300, no room for it"), {.free = Always(all + KEPT), .full = full, .whole = [](int trace) { return trace >= 300; }},
         {.swings_most = 3 * down, .torches_made = 1});
    Cell(named("a torch comes at trace 300, no room"), {.free = Always(NEITHER), .full = full, .in_view = [](int trace) { return trace >= 300; }, .whole = never},
         {.swings_most = down, .pair_by = 300, .torches_made = 1, .both_most = 0, .bounce_made = 1});
    // The Light Bounce's own denoiser went for the try, so it is made once more.
    Cell(named("a torch comes at trace 300, the pair can not be made"),
         {.free = Always(all + KEPT), .full = full, .in_view = [](int trace) { return trace >= 300; }, .whole = never, .can = never},
         {.pair_made = 0, .swings_most = down, .torches_made = 1, .bounce_made = (full ? 2 : 1)});
    Cell(named("another cleans the bounce"), {.free = Always(NEITHER), .full = full, .whole = never, .bounce_apart = true}, {.swings_most = down, .torches_made = 1, .bounce_made = 0});
    // The last torch goes at trace 1,000, for longer than their memory stays: that comes again, and at Full the pair, which cleaned the Light Bounce
    // until then, still lives.
    Cell(named("a torch back 610 traces later, their memory gone"),
         {.free = Always(NEITHER), .full = full, .in_view = [](int trace) { return trace <= 1000 || trace >= 1610; }, .whole = never},
         {.tries = (full ? 1 : 2), .pair_made = (full ? 1 : 2), .swings_most = down, .pair_by = (full ? 1 : 1610), .torches_made = 2});
    Cell(named("the last torch gone at trace 1,000"), {.free = Always(2 * (all + KEPT)), .full = full, .in_view = [](int trace) { return trace <= 1000; }, .whole = never},
         {.swings_most = down, .torches_made = 1, .both_most = 121, .bounce_made = 1, .pair_gone_by = 1722});
    Cell(named("a torch back 599 traces later"),
         {.free = Always(2 * (all + KEPT)), .full = full, .in_view = [](int trace) { return trace <= 1000 || trace >= 1599; }, .whole = never},
         {.swings_most = down, .both_most = 0, .bounce_made = (full ? 0 : 1)});
  }
}

// The fog's light cells (EnsureFogCells): refused, they do not come before another size, so a no is not said while last frame's scene can go for them.
struct Waited {
  int looks = 0;
  int made_at = 0;
  int refused_at = 0;
  bool scene_stays = false;

  bool operator==(const Waited&) const = default;
};

struct Asker {
  int64_t left = 0;   // free beside last frame's scene
  int64_t taken = 0;  // by others from the second trace on
  int scene_goes_in = 2;
  uint32_t first_frame = 1000;
};

constexpr int64_t CELLS = 200;  // what the asker needs: any number

void WaitCell(const char* what, const Asker& asker, const Waited& want) {
  Waited waited;
  SceneWait wait;
  bool scene = true;
  int scene_goes = 0;
  int scene_gone = 0;
  for (int trace = 1; trace <= 100 && waited.made_at == 0 && waited.refused_at == 0; ++trace) {
    const uint32_t frame = asker.first_frame + static_cast<uint32_t>(trace);
    if (scene && trace == scene_goes) {
      scene = false;
      scene_gone = trace;
    }
    if (!wait.Due(frame)) continue;
    ++waited.looks;
    const int64_t room = asker.left - (trace > 1 ? asker.taken : 0) + ((scene || trace == scene_gone) ? 0 : SCENE);
    if (room >= CELLS + KEPT) {
      waited.made_at = trace;
    } else if (!wait.Waits(frame, static_cast<uint64_t>(room), static_cast<uint64_t>(CELLS + KEPT), static_cast<uint64_t>(scene ? SCENE : 0))) {
      waited.refused_at = trace;
    } else if (scene && scene_goes <= trace && tw_pair_mutant != 32) {
      scene_goes = trace + asker.scene_goes_in;
    }
  }
  waited.scene_stays = scene;
  const bool right = waited == want;
  failures += (right ? 0 : 1);
  if (!right || tw_pair_mutant == 0) {
    std::printf("  the fog's cells, %s: %s: %d looks, made in trace %d, refused in trace %d%s\n", what, (right ? "right" : "WRONG"), waited.looks, waited.made_at,
                waited.refused_at, (waited.scene_stays ? ", last frame's scene stands" : ""));
  }
}

void WaitCells() {
  WaitCell("room once last frame's scene is gone", {.left = CELLS + KEPT - 1}, {.looks = 2, .made_at = 5});
  WaitCell("the same, the frame's number starts again at 0", {.left = CELLS + KEPT - 1, .first_frame = UINT32_MAX - 2}, {.looks = 2, .made_at = 5});
  WaitCell("it goes in the very trace of the next look", {.left = CELLS + KEPT - 1, .scene_goes_in = 4}, {.looks = 3, .made_at = 9});
  WaitCell("too little even without it: it stays", {.left = CELLS + KEPT - SCENE - 1}, {.looks = 1, .refused_at = 1, .scene_stays = true});
  WaitCell("another takes 1 MB too much meanwhile", {.left = CELLS + KEPT - SCENE, .taken = 1}, {.looks = 3, .refused_at = 9});
}

// PairRoom, which NRD for the bounced light on solid late things asks (rt_d3d12.hpp Late): the frames of its looks where the card has no room until `from`.
void RoomCell(const char* what, int from, const std::vector<int>& want) {
  PairRoom room;
  std::vector<int> looks;
  bool made = false;
  constexpr uint32_t FIRST = UINT32_MAX - 100;  // the frame's number starts again on the way
  for (int frame = 0; frame < 2000 && !made; ++frame) {
    const uint32_t now = FIRST + static_cast<uint32_t>(frame);
    if (room.Refused() && !room.Due(now)) continue;
    looks.push_back(frame);
    made = room.Decide(now, static_cast<uint64_t>(frame >= from ? CELLS + KEPT : CELLS + KEPT - 1), static_cast<uint64_t>(CELLS + KEPT), 0) == PairRoom::Look::YES;
  }
  const bool right = looks == want && made && !room.Refused();
  failures += (right ? 0 : 1);
  if (!right || tw_pair_mutant == 0) {
    std::printf("  the late denoiser, %s: %s: %zu looks, the last at frame %d\n", what, (right ? "right" : "WRONG"), looks.size(), looks.empty() ? -1 : looks.back());
  }
}

void RoomCells() {
  RoomCell("room at once", 0, {0});
  RoomCell("none for 300 frames: looked for after 60, 120 and 240 more", 300, {0, 60, 180, 420});
}

}  // namespace

int main() {
  std::printf("as it ships\n");
  Cells();
  WaitCells();
  RoomCells();
  bool passed = failures == 0;
  constexpr struct {
    int number;
    const char* what;
  } FAULTS[] = {
      {13, "WIRING: ReSTIR PT's look does not count the pair"},
      {19, "WIRING: the look for the 32 bits does not count ReSTIR PT"},
      {21, "WIRING: the reflections keep their 32 bits"},
      {28, "last frame's scene is no reason to wait"},
      {29, "no look more once it is gone"},
      {30, "a look in every trace meanwhile"},
      {31, "it goes though its memory is not enough"},
      {32, "WIRING: it is not asked back"},
      {38, "WIRING: the add-on is not told that the pair can not be made"},
      {39, "WIRING: the pair kept long behind its last torch"},
      {40, "WIRING: the bounce leaves the pair with the last torch"},
      {64, "WIRING: the pair asks for free memory, as before RULED (240)"},
      {65, "WIRING: a pair that can not be made is tried again in the next trace"},
      {67, "WIRING: the Light Bounce's own denoiser goes behind the pair's making"},
      {68, "WIRING: new textures do not ask for the pair again"},
      {69, "WIRING: a new scene tries a pair again that can not be made"},
      {70, "WIRING: last frame's scene goes for the pair"},
      {71, "WIRING: last frame's scene stays under 512 MB"},
      {72, "the wait for the late denoiser does not grow"},
      {73, "a yes leaves the late denoiser refused"},
  };
  for (const auto& [number, what] : FAULTS) {
    tw_pair_mutant = number;
    failures = 0;
    std::printf("fault %d: %s\n", number, what);
    Cells();
    WaitCells();
    RoomCells();
    std::printf("fault %d: %s (%d cells red)\n", number, (failures != 0 ? "CAUGHT" : "MISSED"), failures);
    passed = passed && failures != 0;
  }
  std::printf("%s\n", passed ? "ALL PASSED" : "FAILED");
  return passed ? 0 : 1;
}
