// Life times by scene (R-2520, bar L-8): was anything given back while a ray could still meet it in a scene, and was
// anything kept too long? Read from the log a test helper writes, on the processor alone (README.md: the lines).
//
// Scene n is the n-th top level built. It is asked from its trace on, by the requests after it too, until trace n + 1
// starts; where that trace keeps it as the last trace's scene, until trace n + 2 starts. A thing let go between the start of
// trace n and the start of trace n + 1 may be in scene n (its instance may be written already), so it lives as long.
//   lifetimes.exe <log ...>                     each log against the rules; 0: every rule kept in all
//   lifetimes.exe --plant <fault> <log> <copy>  a copy of the log with one fault, which its own rule must catch
//   lifetimes.exe --selftest                    made logs, right and with each fault
// A helper makes a scene object anew after an idle time, a lost device or a new set, and an old one may end beside the new
// one: each line names its object, and each object is judged alone.
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <random>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

enum class Word {
  BEGIN,        // a trace that builds `scene` starts; `keep`: the scene before it stays as the last trace's
  UNKEPT,       // that trace gives up the scene before it after all, before it builds over it
  UNSUBMITTED,  // that trace's list never ran: there is no such scene
  REQUEST,      // a request that asks `scene` and `last` (0: none): torches, late light, bounce light, reflections
  HELD,         // a thing is let go and put away until `scene` is asked no more
  BACK,         // a thing's memory is given back
  WRITE,        // this trace builds into a thing that an earlier trace built into too (a set in turns, a refit)
  DROP,         // everything put away goes at once (the scene object ends): the card has to be past `request`
  CLOSE,        // the textures of a size go: no request asks a scene of before any more, what was put away may go now or as ever; as DROP the card
};

struct Event {
  Word word;
  uint64_t scene = 0;
  bool keep = false;
  uint64_t last = 0;     // REQUEST: the last trace's scene it asks too
  uint64_t request = 0;  // the request's own number (its fence value)
  uint64_t done = 0;     // the newest request the card had finished; LOST: the device is gone, nothing runs
  std::string thing = {};  // kind and id; a request's name
};

// What a removed device's fence reads.
constexpr uint64_t LOST = UINT64_MAX;

enum Rule : size_t {
  EARLY_THIS,    // given back while its scene was still the newest one
  EARLY_LAST,    // given back while its scene was still asked as the last trace's
  CARD_BUSY,     // its scenes were over, but the last request that asked one still ran
  NOT_HELD,      // given back without having been put away by scene
  WRONG_SCENE,   // put away with another scene's number than the newest it can be in
  LATE,          // kept longer than the rule and the requests in flight need
  KEPT_NOTHING,  // a trace keeps a scene that never ran or went with a drop
  ASKED_OVER,    // a request asks a scene that never ran, whose things may be gone, or that this object never built
  WRITTEN_OVER,  // a structure built again while a scene that points at it is still asked
  AHEAD,         // the card is said to have finished a request that was not sent yet
  RULES,
};
constexpr std::array<const char*, RULES> RULE_NAMES = {"early, still this trace's scene", "early, still the last trace's scene", "early, the card still ran",
                                                       "never put away", "wrong scene number", "late", "kept a scene that never ran",
                                                       "asked a scene that is over", "written while still asked", "finished before it was sent"};

// A request waits for the one this many before it (rt_d3d12.hpp SLOTS), and things are given back when a trace starts.
constexpr size_t REQUESTS_IN_FLIGHT = 3;

struct Verdict {
  std::array<uint32_t, RULES> broken = {};
  std::array<std::string, RULES> first = {};  // each rule's first break
  uint32_t given_back = 0;
  uint32_t dropped = 0;
  uint32_t open = 0;  // still put away at the log's end, not late

  [[nodiscard]] bool Passes() const {
    return std::ranges::all_of(broken, [](uint32_t count) { return count == 0; });
  }
};

struct Trace {
  uint64_t scene;
  bool keep;
  bool begun_keep;  // as `begin` said: what the helper let things go by, whatever `unkept` said after it
  uint64_t request;
  size_t order;  // among the traces and requests
};

// The first trace whose start ends `scene`'s last use (`keep`: by which word of the trace).
std::optional<Trace> SceneOver(const std::vector<Trace>& traces, uint64_t scene, bool Trace::*keep = &Trace::keep) {
  const auto over = std::ranges::find_if(traces, [&](const Trace& trace) { return trace.scene >= scene + (trace.*keep ? 2 : 1); });
  return (over == traces.end()) ? std::nullopt : std::optional(*over);
}

Verdict Check(const std::vector<Event>& events) {
  struct Hold {
    uint64_t scene;
    bool late = false;
  };
  Verdict verdict = {};
  std::vector<Trace> traces;
  std::map<std::string, Hold> held;
  std::map<std::string, uint64_t> written;  // the scene each reused thing was built for last
  uint64_t lost_scene = UINT64_MAX;
  uint64_t dropped_scene = 0;  // the newest one at the last drop or close: nobody may ask it or one before it
  uint64_t sent = 0;  // the newest request
  size_t order = 0;
  const auto broke = [&](Rule rule, const std::string& what) {
    if (verdict.broken[rule]++ == 0) verdict.first[rule] = what;
  };
  // What a trace had to give back at its start: asked once the trace is over (the next trace, request or drop).
  const auto judge_late = [&] {
    for (auto& [thing, hold] : held) {
      const std::optional<Trace> over = SceneOver(traces, hold.scene, &Trace::begun_keep);
      if (hold.late || !over.has_value() || traces.back().order < over->order + REQUESTS_IN_FLIGHT) continue;
      hold.late = true;
      broke(LATE, std::format("{} of scene {} still kept in trace {}", thing, hold.scene, traces.back().scene));
    }
  };
  bool giving_back = false;
  for (const Event& event : events) {
    if (giving_back && (event.word == Word::BEGIN || event.word == Word::REQUEST || event.word == Word::DROP)) {
      judge_late();
      giving_back = false;
    }
    const uint64_t newest = (traces.empty() ? 0 : traces.back().scene);
    if (event.word == Word::BEGIN || event.word == Word::REQUEST) sent = event.request;
    if (event.done != 0 && event.done != LOST && (event.word == Word::BEGIN ? event.done >= sent : event.done > (event.word == Word::DROP || event.word == Word::CLOSE ? event.request : sent))) {
      broke(AHEAD, std::format("{} done at request {}", event.done, sent));
    }
    switch (event.word) {
      case Word::BEGIN:
        if (event.keep && (traces.empty() || lost_scene == newest)) broke(KEPT_NOTHING, std::format("trace {}", event.scene));
        traces.push_back({.scene = event.scene, .keep = event.keep, .begun_keep = event.keep, .request = event.request, .order = order++});
        giving_back = true;
        break;
      case Word::UNKEPT:
        traces.back().keep = false;
        break;
      case Word::UNSUBMITTED:
        lost_scene = event.scene;
        break;
      case Word::REQUEST:
        ++order;
        for (const uint64_t scene : {event.scene, event.last}) {
          if (scene != 0 && (scene > newest || scene <= dropped_scene || scene == lost_scene || SceneOver(traces, scene).has_value())) {
            broke(ASKED_OVER, std::format("{} {} asks scene {}", event.thing, event.request, scene));
          }
        }
        break;
      case Word::WRITE: {
        const auto [last, first] = written.try_emplace(event.thing, newest);
        if (!first && !SceneOver(traces, std::exchange(last->second, newest)).has_value()) {
          broke(WRITTEN_OVER, std::format("{} in trace {}", event.thing, newest));
        }
        break;
      }
      case Word::HELD: {
        // A step of last frame's scene is taken into use as its trace starts, before that trace can say whether it keeps a scene (DecideLastScene):
        // what it lets go names that trace, whose line comes next.
        const auto next = std::find_if(events.begin() + (&event - events.data()) + 1, events.end(),
                                       [](const Event& after) { return after.word != Word::HELD && after.word != Word::BACK; });
        const bool begins = next != events.end() && next->word == Word::BEGIN && next->scene == newest + 1 && event.scene == next->scene;
        if (event.scene != newest && !begins) broke(WRONG_SCENE, std::format("{} says {}, the newest is {}", event.thing, event.scene, newest));
        held[event.thing] = {.scene = (begins ? event.scene : newest)};
        break;
      }
      case Word::BACK: {
        ++verdict.given_back;
        const auto hold = held.find(event.thing);
        if (hold == held.end()) {
          broke(NOT_HELD, std::format("{} in trace {}", event.thing, newest));
          break;
        }
        const uint64_t scene = hold->second.scene;
        const std::optional<Trace> over = SceneOver(traces, scene);
        const bool closed = scene <= dropped_scene;  // by a close: a drop takes its holds with it
        const std::string what = std::format("{} of scene {} in trace {}, request {} done", event.thing, scene, newest, event.done);
        if (!over.has_value() && !closed) {
          broke((newest == scene) ? EARLY_THIS : EARLY_LAST, what);
        } else if (!closed && event.done < over->request - 1) {
          broke(CARD_BUSY, what);
        }
        held.erase(hold);
        break;
      }
      case Word::DROP:
        if (event.done < event.request) broke(CARD_BUSY, std::format("a drop with request {} still running, {} done", event.request, event.done));
        verdict.dropped += static_cast<uint32_t>(held.size());
        held.clear();
        written.clear();
        lost_scene = dropped_scene = newest;
        break;
      case Word::CLOSE:
        if (event.done < event.request) broke(CARD_BUSY, std::format("a close with request {} still running, {} done", event.request, event.done));
        lost_scene = dropped_scene = newest;
        break;
    }
  }
  if (giving_back) judge_late();
  verdict.open = static_cast<uint32_t>(std::ranges::count_if(held, [](const auto& entry) { return !entry.second.late; }));
  return verdict;
}

constexpr std::string_view MARK = "[life ";
using Objects = std::map<uint32_t, std::vector<Event>>;  // by the scene object's number

// A log's own lines; anything else in it is passed over. False with `why`: a line it can not read, or things out of order.
bool Read(std::istream& log, Objects* objects, std::string* why) {
  std::string line;
  size_t number = 0;
  std::map<uint32_t, uint64_t> scenes;
  std::map<std::string, bool> held;
  while (std::getline(log, line)) {
    ++number;
    const size_t mark = line.find(MARK);
    if (mark == std::string::npos) continue;
    std::istringstream words(line.substr(mark + MARK.size()));
    uint32_t object = 0;
    char close = 0;
    std::string word;
    words >> object >> close >> word;
    uint64_t& scene = scenes[object];
    Event event = {};
    bool right = close == ']';
    if (word == "begin") {
      std::string keep;
      words >> event.scene >> keep >> event.request >> event.done;
      event.word = Word::BEGIN;
      event.keep = keep == "keep";
      right = right && (event.keep || keep == "off") && event.scene == scene + 1;
      scene = event.scene;
    } else if (word == "unkept") {
      words >> event.scene;
      event.word = Word::UNKEPT;
      right = right && scene != 0 && event.scene == scene;
    } else if (word == "unsubmitted") {
      words >> event.scene;
      event.word = Word::UNSUBMITTED;
      right = right && event.scene == scene;
    } else if (word == "request") {
      words >> event.request >> event.thing >> event.scene >> event.last;
      event.word = Word::REQUEST;
    } else if (word == "held" || word == "back" || word == "write") {
      std::string kind;
      std::string id;
      words >> kind >> id;
      event.thing = kind + " " + id;
      if (word == "held") {
        words >> event.scene;
        event.word = Word::HELD;
        right = right && id != "0" && !std::exchange(held[event.thing], true);  // an id is one thing's for good, in every object; 0: never told
      } else if (word == "back") {
        words >> event.done;
        event.word = Word::BACK;
      } else {
        event.word = Word::WRITE;
      }
    } else if (word == "drop" || word == "close") {
      words >> event.request >> event.done;
      event.word = (word == "drop" ? Word::DROP : Word::CLOSE);
    } else {
      right = false;
    }
    if (!right || words.fail()) {
      *why = std::format("line {}: {}", number, line);
      return false;
    }
    (*objects)[object].push_back(std::move(event));
  }
  return true;
}

void Write(uint32_t object, const std::vector<Event>& events, std::ostream* log) {
  for (const Event& event : events) {
    *log << MARK << object << "] ";
    switch (event.word) {
      case Word::BEGIN:
        *log << std::format("begin {} {} {} {}\n", event.scene, (event.keep ? "keep" : "off"), event.request, event.done);
        break;
      case Word::UNKEPT:
        *log << std::format("unkept {}\n", event.scene);
        break;
      case Word::UNSUBMITTED:
        *log << std::format("unsubmitted {}\n", event.scene);
        break;
      case Word::REQUEST:
        *log << std::format("request {} {} {} {}\n", event.request, event.thing, event.scene, event.last);
        break;
      case Word::HELD:
        *log << std::format("held {} {}\n", event.thing, event.scene);
        break;
      case Word::BACK:
        *log << std::format("back {} {}\n", event.thing, event.done);
        break;
      case Word::WRITE:
        *log << std::format("write {}\n", event.thing);
        break;
      case Word::DROP:
        *log << std::format("drop {} {}\n", event.request, event.done);
        break;
      case Word::CLOSE:
        *log << std::format("close {} {}\n", event.request, event.done);
        break;
    }
  }
}

// The faults, each a rewritten log, and the rule that must catch it.
struct Fault {
  const char* name;
  Rule rule;
  const char* what;
  Rule also = RULES;  // a second rule the fault truly breaks; RULES: none
};
constexpr std::array<Fault, 14> FAULTS = {{
    {"old_rule", EARLY_LAST, "given back when the request that let it go is done, as before R-2520",
     CARD_BUSY},  // two traces later its last scene is over, but not the requests that asked it
    {"set_micromaps", NOT_HELD, "a dropped set's micromaps through the old path, never put away"},
    {"off_next_request", EARLY_THIS, "nothing kept, and given back at the next request"},
    {"one_trace_early", EARLY_LAST, "given back when the next trace starts although it keeps the scene"},
    {"card_busy", CARD_BUSY, "given back when the trace starts, the last frame's requests still running"},
    {"scene_before", WRONG_SCENE, "put away with the scene before"},
    {"never_back", LATE, "given back eight traces late"},
    {"kept_unsubmitted", KEPT_NOTHING, "a trace whose list never ran, kept by the next", ASKED_OVER},  // its followers ask it
    {"kept_dropped", KEPT_NOTHING, "a drop, and the next trace keeps the scene that went with it", ASKED_OVER},
    {"drop_busy", CARD_BUSY, "a drop while the last request still runs"},
    {"asked_over", ASKED_OVER, "the requests ask the wrong set: the scene two traces back"},
    {"asked_other", ASKED_OVER, "the requests ask a scene this object never built: the one before it, let go when idle"},
    {"same_set", WRITTEN_OVER, "one set built again each trace, the last trace's scene kept"},
    {"done_ahead", AHEAD, "the request's own number written in place of what the card finished"},
}};

std::vector<Event> Plant(const std::vector<Event>& events, std::string_view fault) {
  // `events` with each thing's BACK taken out and put after line `at(its HELD line)` (none: left out), by `done`.
  const auto move_backs = [&](const auto& at) {
    std::map<size_t, std::vector<Event>> placed;
    std::map<std::string, bool> moved;
    for (size_t line = 0; line < events.size(); ++line) {
      if (events[line].word != Word::HELD) continue;
      moved[events[line].thing] = true;
      const std::optional<std::pair<size_t, uint64_t>> to = at(line);
      if (to.has_value()) placed[to->first].push_back({.word = Word::BACK, .done = to->second, .thing = events[line].thing});
    }
    std::vector<Event> result;
    for (size_t line = 0; line < events.size(); ++line) {
      if (events[line].word != Word::BACK || !moved[events[line].thing]) result.push_back(events[line]);
      if (const auto here = placed.find(line); here != placed.end()) result.insert(result.end(), here->second.begin(), here->second.end());
    }
    return result;
  };
  using Place = std::optional<std::pair<size_t, uint64_t>>;
  // The `count`-th line from `line` on that `fits`; none past a DROP, which takes the thing itself.
  const auto next = [&](size_t line, size_t count, const auto& fits) {
    for (++line; line < events.size() && events[line].word != Word::DROP; ++line) {
      if (fits(events[line]) && --count == 0) return line;
    }
    return events.size();
  };
  const auto request_at = [&](size_t line) {
    while (line != 0 && events[line].word != Word::BEGIN && events[line].word != Word::REQUEST) --line;
    return events[line].request;
  };
  const auto is_trace = [](const Event& event) { return event.word == Word::BEGIN; };

  if (fault == "old_rule") {
    return move_backs([&](size_t line) -> Place {
      const uint64_t let_go = request_at(line);
      const size_t to = next(line, 1, [&](const Event& event) { return event.word == Word::BEGIN && event.done >= let_go; });
      return (to == events.size()) ? Place{} : Place{{to, events[to].done}};
    });
  }
  if (fault == "set_micromaps") {
    // The sets' micromaps alone take the old path; everything else stays as it was.
    std::vector<Event> result = events;
    std::erase_if(result, [](const Event& event) { return event.word == Word::HELD && event.thing.starts_with("micromaps "); });
    return result;
  }
  if (fault == "off_next_request") {
    std::vector<Event> result = move_backs([&](size_t line) -> Place {
      const size_t to = next(line, 1, [](const Event& event) { return event.word == Word::BEGIN || event.word == Word::REQUEST; });
      return (to == events.size()) ? Place{} : Place{{to, request_at(line)}};
    });
    for (Event& event : result) {
      event.keep = false;
      event.last = 0;
    }
    return result;
  }
  if (fault == "one_trace_early") {
    return move_backs([&](size_t line) -> Place {
      const size_t to = next(line, 1, is_trace);
      return (to == events.size()) ? Place{} : Place{{to, events[to].request - 1}};
    });
  }
  if (fault == "card_busy") {
    return move_backs([&](size_t line) -> Place {
      size_t to = next(line, 1, is_trace);
      if (to != events.size() && events[to].keep) to = next(to, 1, is_trace);
      return (to == events.size() || events[to].request < 3) ? Place{} : Place{{to, events[to].request - 2}};
    });
  }
  if (fault == "never_back") {
    return move_backs([&](size_t line) -> Place {
      const size_t to = next(line, 8, is_trace);
      return (to == events.size()) ? Place{} : Place{{to, events[to].request - 1}};
    });
  }
  std::vector<Event> result = events;
  if (fault == "kept_dropped" || fault == "drop_busy") {
    // Before the last trace that keeps a scene.
    const auto keeper = std::find_if(result.rbegin(), result.rend(), [](const Event& event) { return event.word == Word::BEGIN && event.keep; });
    if (keeper != result.rend()) {
      const uint64_t last = keeper->request - 1;
      if (fault == "drop_busy") {
        keeper->keep = false;
        for (auto after = std::prev(keeper.base()); ++after != result.end();) after->last = 0;
      }
      result.insert(std::prev(keeper.base()), {.word = Word::DROP, .request = last, .done = (fault == "drop_busy" ? last - 1 : last)});
      // What was put away before it went with it.
      std::map<std::string, bool> gone;
      std::erase_if(result, [&, past = false](const Event& event) mutable {
        past = past || event.word == Word::DROP;
        if (event.word == Word::HELD && !past) gone[event.thing] = true;
        return past && event.word == Word::BACK && gone[event.thing];
      });
    }
  } else if (fault == "asked_over") {
    for (Event& event : result) {
      if (event.last > 1) --event.last;
    }
  } else if (fault == "asked_other") {
    for (Event& event : result) {
      if (event.last != 0) event.last += 1'000'000;
    }
  } else if (fault == "same_set") {
    for (Event& event : result) {
      if (event.word == Word::WRITE) event.thing = event.thing.substr(0, event.thing.find(' ')) + " 0";
    }
  } else if (fault == "done_ahead") {
    uint64_t request = 0;
    for (Event& event : result) {
      if (event.word == Word::BEGIN) request = event.request;
      if (event.word == Word::BEGIN || event.word == Word::BACK) event.done = request;
    }
  } else if (fault == "scene_before") {
    for (Event& event : result) {
      if (event.word == Word::HELD && event.scene != 0) --event.scene;
    }
  } else if (fault == "kept_unsubmitted") {
    // The trace before the last one that keeps a scene.
    const auto keeper = std::find_if(result.rbegin(), result.rend(), [](const Event& event) { return event.word == Word::BEGIN && event.keep; });
    if (keeper != result.rend()) result.insert(std::prev(keeper.base()), {.word = Word::UNSUBMITTED, .scene = keeper->scene - 1});
  }
  return result;
}

// A helper that keeps the rules, frame after frame: what it lets go, when, and how far the card lags are random.
enum class Keeping { ALWAYS,
                     NEVER,
                     TURNS };  // TURNS: on and off, with lists that never ran, frames without a trace and new maps
std::vector<Event> MakeLog(Keeping keeping, uint32_t frames, uint32_t seed) {
  struct Kept {
    std::string thing;
    uint64_t scene = 0;    // while put away
    uint64_t request = 0;  // on the release list: its fence value
  };
  std::mt19937 random(seed);
  const auto chance = [&](uint32_t in) { return random() % in == 0; };
  std::vector<Event> events;
  std::vector<Kept> put_away;
  std::vector<Kept> releases;
  uint64_t scene = 0;
  uint64_t request = 0;
  uint64_t done = 0;
  uint64_t things = 0;
  bool ran = false;  // the newest scene's list
  bool kept = false;  // the newest trace keeps the scene before it
  uint64_t turn = 0;  // the set written
  const auto advance = [&] {
    ++request;
    const uint64_t least = (request > REQUESTS_IN_FLIGHT ? request - REQUESTS_IN_FLIGHT : 0);
    done = std::max(done, least + (random() % std::min<uint64_t>(REQUESTS_IN_FLIGHT, request)));
  };
  const auto let_go = [&] {
    constexpr std::array<const char*, 4> KINDS = {"blas", "micromaps", "units", "top"};
    for (uint32_t count = random() % 3; count != 0; --count) {
      const std::string thing = std::format("{} {}", KINDS[random() % KINDS.size()], ++things);
      put_away.push_back({.thing = thing, .scene = scene});
      events.push_back({.word = Word::HELD, .scene = scene, .thing = thing});
    }
  };
  for (uint32_t frame = 0; frame < frames; ++frame) {
    const bool turns = keeping == Keeping::TURNS;
    if (!turns || !chance(9)) {
      const bool keep = ran && (turns ? !chance(3) : keeping == Keeping::ALWAYS);
      kept = keep;
      advance();
      ++scene;
      events.push_back({.word = Word::BEGIN, .scene = scene, .keep = keep, .request = request, .done = done});
      std::erase_if(put_away, [&](const Kept& kept) {
        if (kept.scene + (keep ? 2 : 1) > scene) return false;
        releases.push_back({.thing = kept.thing, .request = request});
        return true;
      });
      std::erase_if(releases, [&](const Kept& kept) {
        if (kept.request > done) return false;
        events.push_back({.word = Word::BACK, .done = done, .thing = kept.thing});
        return true;
      });
      turn ^= 1;
      for (const char* set : {"clusters", "units"}) events.push_back({.word = Word::WRITE, .thing = std::format("{} {}", set, 1'000'000'000 + turn)});
      let_go();
      ran = !turns || !chance(12);
      if (!ran) events.push_back({.word = Word::UNSUBMITTED, .scene = scene});
    }
    for (const char* name : {"torches", "bounce", "reflections"}) {
      if (chance(4)) continue;
      advance();
      // After a list that never ran it asks nothing.
      events.push_back({.word = Word::REQUEST, .scene = (ran ? scene : 0), .last = (ran && kept ? scene - 1 : 0), .request = request, .thing = name});
      let_go();
    }
    if (turns && chance(40)) {
      done = request;
      events.push_back({.word = Word::DROP, .request = request, .done = done});
      put_away.clear();
      releases.clear();
      ran = false;
    }
  }
  return events;
}

void Print(const char* name, const Verdict& verdict) {
  std::printf("%s %s: %u given back, %u dropped at once, %u still kept\n", verdict.Passes() ? "PASS" : "FAIL", name, verdict.given_back, verdict.dropped, verdict.open);
  for (size_t rule = 0; rule < RULES; ++rule) {
    if (verdict.broken[rule] != 0) std::printf("  %u %s, first: %s\n", verdict.broken[rule], RULE_NAMES[rule], verdict.first[rule].c_str());
  }
}

int SelfTest() {
  int failures = 0;
  const std::array<std::pair<const char*, Keeping>, 3> kinds = {{{"kept", Keeping::ALWAYS}, {"not kept", Keeping::NEVER}, {"on and off", Keeping::TURNS}}};
  for (const auto& [name, keeping] : kinds) {
    uint32_t given_back = 0;
    uint32_t wrong = 0;
    for (uint32_t seed = 0; seed < 200; ++seed) {
      const std::vector<Event> made = MakeLog(keeping, 300, seed);
      // Through the text and back, as a helper's log comes.
      std::stringstream log;
      log << "another line of the log\n";
      Write(1, made, &log);
      Objects objects;
      std::string why;
      const bool read = Read(log, &objects, &why);
      const std::vector<Event>& events = objects[1];
      const Verdict verdict = Check(events);
      given_back += verdict.given_back;
      if (!read || events.size() != made.size() || !verdict.Passes() || verdict.given_back == 0) {
        if (wrong++ == 0) Print(std::format("{}, seed {} {}", name, seed, why).c_str(), verdict);
      }
    }
    failures += wrong == 0 ? 0 : 1;
    std::printf("%s right logs, last trace's scene %s: %u of 200 judged wrong, %u things given back\n", wrong == 0 ? "PASS" : "FAIL", name, wrong, given_back);
  }
  for (const Fault& fault : FAULTS) {
    uint32_t missed = 0;
    uint32_t others = 0;
    uint32_t caught = 0;
    for (uint32_t seed = 0; seed < 200; ++seed) {
      const Verdict verdict = Check(Plant(MakeLog(Keeping::ALWAYS, 300, seed), fault.name));
      caught += verdict.broken[fault.rule];
      missed += verdict.broken[fault.rule] == 0 ? 1 : 0;
      for (size_t rule = 0; rule < RULES; ++rule) others += (rule == fault.rule || rule == fault.also) ? 0 : verdict.broken[rule];
    }
    const bool passed = missed == 0 && others == 0;
    failures += passed ? 0 : 1;
    std::printf("%s fault %s (%s): caught in %u of 200 logs, %u times, by \"%s\"; by other rules %u (must be 0)\n", passed ? "PASS" : "FAIL", fault.name, fault.what,
                200 - missed, caught, RULE_NAMES[fault.rule], others);
  }
  std::stringstream untold("[life 1] begin 1 off 1 0\n[life 1] held units 0 1\n");
  Objects objects;
  std::string why;
  const bool refused = !Read(untold, &objects, &why);
  failures += refused ? 0 : 1;
  std::printf("%s a thing put away whose making was never told is refused\n", refused ? "PASS" : "FAIL");
  // Trace 3 builds over scene 2 after all and says so first; what trace 2 let go still goes when trace 4 starts, as trace 3 began.
  constexpr const char* UNKEPT_LOG =
      "[life 1] begin 1 off 1 0\n[life 1] write units 9\n[life 1] begin 2 off 2 1\n[life 1] write units 9\n[life 1] held blas 7 2\n"
      "[life 1] begin 3 keep 3 2\n[life 1] unkept 3\n[life 1] write units 9\n[life 1] request 4 torches 3 0\n[life 1] request 5 bounce 3 0\n"
      "[life 1] begin 4 off 6 5\n[life 1] begin 5 off 7 6\n[life 1] back blas 7 6\n";
  constexpr std::string_view UNKEPT_LINE = "[life 1] unkept 3\n";
  for (const bool said : {true, false}) {
    std::string text = UNKEPT_LOG;
    if (!said) {
      text.erase(text.find(UNKEPT_LINE), UNKEPT_LINE.size());
    }
    std::stringstream log(text);
    Objects read;
    const bool readable = Read(log, &read, &why);
    const Verdict verdict = Check(read[1]);
    const bool right = readable && (said ? verdict.Passes() : (verdict.broken[WRITTEN_OVER] == 1));
    failures += right ? 0 : 1;
    std::printf("%s a last scene given up in its trace, %s\n", right ? "PASS" : "FAIL", said ? "said: a right log" : "not said: caught by its rule");
  }
  // A step taken in as trace 3 starts, before its line; the same number inside trace 2 is a wrong one.
  constexpr std::string_view STEP_HELD = "[life 1] held clusters 7 3\n";
  constexpr std::string_view STEP_TRACE = "[life 1] request 3 torches 2 1\n";
  for (const bool in_front : {true, false}) {
    std::string text = std::format("[life 1] begin 1 off 1 0\n[life 1] begin 2 keep 2 1\n{}{}[life 1] begin 3 keep 4 3\n[life 1] begin 4 keep 5 4\n"
                                   "[life 1] begin 5 keep 6 5\n[life 1] back clusters 7 5\n", (in_front ? STEP_TRACE : STEP_HELD), (in_front ? STEP_HELD : STEP_TRACE));
    std::stringstream log(text);
    Objects read;
    const bool readable = Read(log, &read, &why);
    const Verdict verdict = Check(read[1]);
    const bool right = readable && (in_front ? verdict.Passes() : (verdict.broken[WRONG_SCENE] == 1));
    failures += right ? 0 : 1;
    std::printf("%s a step's old clusters, %s\n", right ? "PASS" : "FAIL", in_front ? "put away as its trace starts: a right log" : "put away a trace ahead: caught by its rule");
  }
  // The size changes behind trace 2, which kept scene 1: the last trace's top level goes at once, the static thing with the next trace.
  constexpr const char* CLOSE_LOG =
      "[life 1] begin 1 off 1 0\n[life 1] begin 2 keep 2 1\n[life 1] request 3 torches 2 1\n[life 1] held blas 7 2\n[life 1] close 3 3\n"
      "[life 1] held top 8 2\n[life 1] back top 8 3\n[life 1] begin 3 off 4 3\n[life 1] back blas 7 3\n[life 1] request 5 torches 3 0\n";
  constexpr struct {
    const char* what;
    const char* line;
    const char* fault;
    Rule rule;  // RULES: a right log
  } CLOSES[] = {
      {"said: a right log", "", "", RULES},
      {"not said: caught by its rule", "[life 1] close 3 3\n", "", EARLY_THIS},
      {"with the card still running", "close 3 3", "close 3 2", CARD_BUSY},
      {"its last trace's scene kept by the next", "begin 3 off", "begin 3 keep", KEPT_NOTHING},
      {"a request without a trace behind it", "[life 1] begin 3 off 4 3\n[life 1] back blas 7 3\n[life 1] request 5 torches 3 0\n", "[life 1] request 4 torches 2 0\n", ASKED_OVER},
  };
  for (const auto& [what, line, fault, rule] : CLOSES) {
    std::string text = CLOSE_LOG;
    text.replace(text.find(line), std::string_view(line).size(), fault);
    std::stringstream log(text);
    Objects read;
    const bool readable = Read(log, &read, &why);
    const Verdict verdict = Check(read[1]);
    const bool right = readable && (rule == RULES ? verdict.Passes() : verdict.broken[rule] != 0);
    failures += right ? 0 : 1;
    std::printf("%s a change of size, %s\n", right ? "PASS" : "FAIL", what);
  }
  std::printf(failures == 0 ? "ALL PASSED\n" : "FAILED\n");
  return failures == 0 ? 0 : 1;
}

}  // namespace

int main(int argc, char** argv) {
  const std::vector<std::string> arguments(argv + 1, argv + argc);
  if (arguments.size() == 1 && arguments[0] == "--selftest") return SelfTest();
  const bool plant = arguments.size() == 4 && arguments[0] == "--plant";
  if (arguments.empty() || (arguments[0].starts_with("--") && !plant)) {
    std::printf("usage: lifetimes.exe <log ...> | --plant <fault> <log> <copy> | --selftest\nfaults:");
    for (const Fault& fault : FAULTS) std::printf(" %s", fault.name);
    std::printf("\n");
    return 2;
  }
  const std::vector<std::string> logs = (plant ? std::vector<std::string>{arguments[2]} : arguments);
  int code = 0;
  for (const std::string& path : logs) {
    std::ifstream log(path);
    Objects objects;
    std::string why = "no such file, or no line of a scene object";
    if (!log || !Read(log, &objects, &why) || objects.empty()) {
      std::printf("FAIL %s: %s\n", path.c_str(), why.c_str());
      return 2;
    }
    if (plant) {
      if (std::ranges::none_of(FAULTS, [&](const Fault& fault) { return arguments[1] == fault.name; })) {
        std::printf("no fault %s\n", arguments[1].c_str());
        return 2;
      }
      std::ofstream copy(arguments[3]);
      for (const auto& [object, events] : objects) Write(object, Plant(events, arguments[1]), &copy);
      return copy ? 0 : 2;
    }
    uint32_t given_back = 0;
    for (const auto& [object, events] : objects) {
      const Verdict verdict = Check(events);
      Print(std::format("{}, scene object {}", path, object).c_str(), verdict);
      given_back += verdict.given_back;
      code = verdict.Passes() ? code : 1;
    }
    if (given_back == 0) {
      std::printf("FAIL %s: nothing was given back, the log proves nothing\n", path.c_str());
      code = 1;
    }
  }
  return code;
}
