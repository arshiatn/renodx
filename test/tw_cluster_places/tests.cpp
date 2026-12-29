// R-2514 P: where the ray tracing clusters (CLASes) lie, proven without a graphics card (a CLAS at a wrong place can hang one).
// The helper's own numbers (dlaa_helper/rt_cluster_places.hpp) drive a model of its request, whose every write, wait and read
// goes through a state machine of byte ranges (Machine). The good model must have no fault; each planted fault (Fault) must be
// caught first by the rule named for it. M1 to M16: design section 6 (not here: M3 to M5, in the shaders; M9); R1 on: the
// review's; G1 on: the clusters with a garbage triangle.
// A short card: the model lets draws in by the loops' own order, as the helper does while its check of the places runs (rt_d3d12.hpp ChecksPlaces). In play
// GrantRoom shares the card out before those loops (rt_full_card.hpp), which then only place what is granted: who stays is test/tw_full_card's, not here.
//   tests.exe                   all of it
//   tests.exe things            how a capture is cut into clusters alone (TestThings; run.ps1 $Faults)
//   tests.exe <log> [--spoil]   the same rules on a helper's step log of one request; --spoil: on the log made wrong at each of
//                               its reads, writes, maps and CLAS writes, all of which must be caught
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
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "src/games/twattila/dlaa_bridge.h"
#include "src/games/twattila/dlaa_helper/rt_cluster_places.hpp"
#include "test/tw_rope_fleet.hpp"

namespace {

using namespace twattila::dlaa_helper;
namespace dlaa_bridge = twattila::dlaa_bridge;

enum class Rule : uint8_t { WRITER,
                            WAIT,
                            OVERWRITE,
                            TRANSITION,
                            FREED,
                            MAPPED,
                            ALIGNED,
                            OVERLAP,
                            NUMBER,
                            COMPARE,
                            COUNTED,
                            RESERVED,
                            WHOLE_MESH,
                            PLANTS_LAST,
                            KNOWN_FIRST,
                            CAPTURES_BEFORE_GRASS,
                            REST_BEFORE_SOLDIERS,
                            SOLDIERS_BEFORE_GRASS,
                            INSIDE_THE_FRAME };
constexpr std::array<const char*, 19> RULE_NAMES = {
    "WRITER (a read's bytes were last written by the expected writer)",
    "WAIT (a wait lies between a write and its read, for the processor's the fence)",
    "OVERWRITE (a wait lies between a use of bytes and the next write over them)",
    "TRANSITION (a wait on the buffer itself lies between two uses in different states)",
    "FREED (a template's place is written again once the card is past the requests that read it)",
    "MAPPED (a card address lies in mapped memory)",
    "ALIGNED (a CLAS begins at a 128-byte block)",
    "OVERLAP (two results do not overlap, but a repaired cluster its own empty one)",
    "NUMBER (a size was asked for the largest number it is built with)",
    "COMPARE (the check switch's own compare of the places)",
    "COUNTED (a request places no more than it counted, each run)",
    "RESERVED (the room for both runs stays within the card's limit, for which the buffers are reserved)",
    "WHOLE_MESH (a mesh sways in all its draws or in none)",
    "PLANTS_LAST (no plant sways while a draw without a still copy is left out, or a capture by count)",
    "KNOWN_FIRST (no soldier whose sizes are known is left out behind one of a set without sizes)",
    "CAPTURES_BEFORE_GRASS (no grass without a still copy comes in while a capture is left out by count)",
    "REST_BEFORE_SOLDIERS (no soldier comes in while ground, walls or cloth behind it, or a capture, is left out)",
    "SOLDIERS_BEFORE_GRASS (no grass without a still copy comes in from triangles while soldiers from triangles behind it are left out)",
    "INSIDE_THE_FRAME (what nothing stands in for is all in, in the request that asks for it, while the card has memory)",
};

struct Finding {
  Rule rule = Rule::WRITER;
  std::string text;
};

bool IsWrite(const Step& step) { return step.kind == StepKind::WRITE || step.kind == StepKind::COPY; }

// The kind that stands for the state a step finds its buffer in: a copy into it, a read of a shader resource, else a write.
StepKind StateOf(const Step& step) {
  if (step.kind == StepKind::READ && std::ranges::find(STEP_SHADER_RESOURCES, step.buffer) == STEP_SHADER_RESOURCES.end()) return StepKind::WRITE;
  return step.kind;
}

struct Machine {
  struct Span {
    uint64_t end = 0;
    std::string writer;
    bool waited = false;
    bool fenced = false;  // by a wait on the buffer itself: a UAV barrier doesn't hold the processor
  };
  struct ReadRange {
    uint64_t first = 0;
    uint64_t end = 0;
    uint64_t request = 0;
    bool waited = false;
  };
  struct Buffer {
    uint64_t mapped_first = 0;
    uint64_t mapped_end = 0;
    std::map<uint64_t, Span> spans;  // by first byte, none meets another
    std::vector<ReadRange> reads;    // the card's, until a wait; the templates' until the card is past their request
    std::optional<StepKind> state;   // since the last wait on the buffer itself
  };

  std::map<std::string, Buffer, std::less<>> buffers;
  std::vector<Finding> findings;
  std::vector<Step>* record = nullptr;
  uint64_t request = 0;

  // The card is past this request.
  void Finish(uint64_t finished) {
    for (auto& [name, buffer] : buffers) {
      std::erase_if(buffer.reads, [&](const ReadRange& read) { return read.request <= finished; });
    }
  }

  void Take(const Step& step) {
    if (record != nullptr) record->push_back(step);
    if (step.kind == StepKind::WAIT) {
      for (auto& [name, buffer] : buffers) {
        if (step.buffer != STEP_ALL && step.buffer != name) continue;
        for (auto& [first, span] : buffer.spans) {
          span.waited = true;
          span.fenced = span.fenced || step.buffer == name;
        }
        if (name == STEP_TEMPLATES) {
          for (ReadRange& read : buffer.reads) read.waited = true;
        } else {
          buffer.reads.clear();
        }
        if (step.buffer == name) buffer.state.reset();
      }
      return;
    }
    if (step.first >= step.end) return;
    Buffer& buffer = buffers[step.buffer];
    if (step.kind == StepKind::MAP) {
      const bool joins = step.first <= buffer.mapped_end && step.end >= buffer.mapped_first && buffer.mapped_end != 0;
      buffer.mapped_first = joins ? std::min(buffer.mapped_first, step.first) : step.first;
      buffer.mapped_end = joins ? std::max(buffer.mapped_end, step.end) : step.end;
      return;
    }
    if (step.buffer == STEP_CLAS && IsWrite(step) && step.first % CLUSTER_BLOCK_BYTES != 0) {
      findings.push_back({Rule::ALIGNED, StepLine(step)});
    }
    if (step.first < buffer.mapped_first || step.end > buffer.mapped_end) {
      findings.push_back({Rule::MAPPED, std::format("{} beyond {} to {}", StepLine(step), buffer.mapped_first, buffer.mapped_end)});
    }
    if (IsWrite(step)) {
      TakeWrite(step, &buffer);
    } else {
      TakeRead(step, buffer);
      if (step.kind == StepKind::HOST_READ) return;
      buffer.reads.push_back({.first = step.first, .end = step.end, .request = request});
    }
    const StepKind state = StateOf(step);
    if (buffer.state && *buffer.state != state) findings.push_back({Rule::TRANSITION, StepLine(step)});
    buffer.state = state;
  }

 private:
  // The first span that ends behind `first`.
  template <typename Spans>
  static auto SpanAt(Spans& spans, uint64_t first) {
    auto span = spans.upper_bound(first);
    if (span != spans.begin() && std::prev(span)->second.end > first) --span;
    return span;
  }

  void TakeRead(const Step& step, const Buffer& buffer) {
    uint64_t read_to = step.first;
    bool waited = true;
    for (auto span = SpanAt(buffer.spans, step.first); span != buffer.spans.end() && span->first <= read_to && read_to < step.end; ++span) {
      if (span->second.writer != step.writer) {
        findings.push_back({Rule::WRITER, std::format("{}: written by {}", StepLine(step), span->second.writer)});
        return;
      }
      waited = waited && ((step.kind == StepKind::HOST_READ) ? span->second.fenced : span->second.waited);
      read_to = span->second.end;
    }
    if (read_to < step.end) {
      findings.push_back({Rule::WRITER, std::format("{}: never written from {}", StepLine(step), read_to)});
    } else if (!waited) {
      findings.push_back({Rule::WAIT, StepLine(step)});
    }
  }

  void TakeWrite(const Step& step, Buffer* buffer) {
    for (const ReadRange& read : buffer->reads) {
      if (read.first >= step.end || read.end <= step.first) continue;
      if (!read.waited) {
        findings.push_back({Rule::OVERWRITE, std::format("{} over a read of {} to {}", StepLine(step), read.first, read.end)});
        break;
      }
      if (read.request != request) {
        findings.push_back({Rule::FREED, std::format("{}: request {} may still read it", StepLine(step), read.request)});
        break;
      }
    }
    auto& spans = buffer->spans;
    auto span = SpanAt(spans, step.first);
    while (span != spans.end() && span->first < step.end) {
      const uint64_t first = span->first;
      const Span old = span->second;
      if (step.buffer == STEP_CLAS && (step.writer != STEP_REPAIRED || old.writer != STEP_EMPTIED)) {
        findings.push_back({Rule::OVERLAP, std::format("{} meets {} to {}", StepLine(step), first, old.end)});
      } else if (!old.waited) {
        findings.push_back({Rule::OVERWRITE, std::format("{} over {} to {} of {}", StepLine(step), first, old.end, old.writer)});
      }
      span = spans.erase(span);
      if (first < step.first) spans.emplace(first, Span{.end = step.first, .writer = old.writer, .waited = old.waited, .fenced = old.fenced});
      if (old.end > step.end) {
        spans.emplace_hint(span, step.end, old);
        break;
      }
    }
    spans.emplace_hint(span, step.first, Span{.end = step.end, .writer = step.writer});
  }
};

enum class Fault : uint8_t {
  NONE,
  SIZES_HALVED,            // M1
  OLD_SIZES_KEPT,          // M2
  OFFSETS_ONLY_WITH_DRAWS,  // the offsets' copy inside the compact pass's condition: a request without draws loses its answers
  OFFSETS_TAKEN_EARLY,      // their words taken where the set is noted, before its answer in the same request
  INSTANCES_AT_LAST_START,  // M6: behind the last request's run from triangles
  GROWTH_BY_COUNTS,        // M7
  DRAWS_PAST_BUDGET,       // M8
  REQUEST_NOT_COMPARED,    // M10
  CAPTURES_WITHOUT_LIMIT,  // M11
  REFUSED_ANSWER_READ,     // M12
  CHECK_IN_REDUCED_ROOM,   // M13
  ANSWER_AS_WHOLE_ROOM,    // M14
  ASKED_WITH_NUMBER_0,     // M15
  NO_WAIT_FOR_PLACES,      // M16
  NO_WAIT_FOR_TEMPLATES,   // M16
  BATCH_AS_COUNT_TIMES_ONE,
  ASKED_OF_FIRST_TEMPLATE,
  INSTANCES_ONE_BLOCK_EARLY,
  UNITS_START_EARLY,  // RT_UNIT's start taken at their first draw, before the others are done
  BUILT_BETWEEN_BLOCKS,
  BUILT_MOST_OF_CAPTURES,
  NO_WAIT_BEFORE_OFFSETS,
  NO_WAIT_BEFORE_COMPACT,
  NO_WAIT_AFTER_COMPACT,
  NO_WAIT_FOR_SCRATCH,
  FREED_AT_ONCE,
  REFUSED_TEMPLATES_ASKED,
  NO_WAIT_FOR_ANSWER,
  BARRIER_FOR_ANSWER,
  NO_FENCE_AT_RETURN,
  OPENING_BEFORE_POOLS,      // its list runs before the templates' pool is mapped
  OPENING_AT_REQUEST_FENCE,  // its list signals the request's own fence value: what the request frees goes out at once
  COUNTED_BEFORE_ANSWER,     // the count made before the opening's list
  GROWN_PAST_LIMIT,          // GrownRoom without the card's limit
  PROMISED_LEFT_OUT,         // a mesh's later draws, once its first one is in
  GRASS_OWED_NOTHING,        // grass without a still copy that comes behind a swaying draw
  PLANTS_BEFORE_CAPTURES,    // the plants' clusters taken from the room before the captures'
  GRASS_BEFORE_CAPTURES,     // those of the grass without a still copy
  SOLDIERS_BEFORE_REST,      // the soldiers' clusters taken from the room before the captures'
  SOLDIERS_BYTES_FIRST,      // their bytes
  REST_OWED_NOTHING,         // a soldier leaves nothing for the ground that comes behind it
  SOLDIERS_OWED_NOTHING,     // grass from triangles leaves nothing for the soldiers from triangles behind it
  NEW_SET_FIRST,             // nothing kept free for the known soldiers behind a set without sizes
  GAP_TO_PLANTS,             // a plant in the gap a left-out soldier is too large for
  OWED_LEFT_OUT,             // the draws without a still copy that come behind a swaying one
  CAPTURES_OWED_NOTHING,     // a plant from triangles leaves nothing for the captures behind it
  // These lose clusters, not the card (TestFullCard).
  GROWTH_IN_ONE_PIECE,  // refused, it gets nothing and lowers the limit
  LIMIT_LOWERED,        // the steps before the refusal kept
  ALL_KEPT_FOR_BUILT,
  SOLDIERS_PAST_ROOM,  // bytes kept for the known soldiers the room of clusters leaves out
  BYTES_PAST_LIMIT,    // memory also for the clusters the card's limit leaves out
  BYTES_PAST_REFUSAL,  // and for the plants whose room was refused
  OPENING_STEP_BY_STEP,  // ClusterBudget::all_steps never set: the opening too grows one step a request
  ROOM_FROM_WORKER,      // after the opening the room of clusters waits for the worker, whatever is left out
  BYTES_FROM_WORKER,     // the memory
  PLANTS_IN_FRAME,       // it grows inside the request for plants with a still copy too
  ROOM_FOR_PLANTS_TOO,   // the room grows inside the request for all that is wanted
  ROOM_ASKED_ONCE,       // refused with a third to spare, it isn't asked for what is needed alone
  // The clusters with a garbage triangle, built once more from their triangles.
  REPAIRS_NOT_IN_USED,       // their room in clas_ left out of the bytes used before a draw
  BUILT_SHARE_OF_ALL,        // and out of what the run from triangles may take
  NO_WAIT_BEFORE_REPAIR,     // between the templates' call and theirs, but for the scratch
  REPAIRED_FIRST,            // their call before the templates'
  NO_REPAIR_START,           // their count not put back to 0
  REPAIR_BEHIND_CAPTURES,    // their call in a request without a compact pass
  REPAIR_OF_LAST_ROOM,       // their part of the arguments looked for where the last request's room had it
};

// What the CLASes' room is: the budget, or the check switch's (an implicit build in a room of counts, the places and the budget
// only compared).
enum class Mode : uint8_t { BUDGET,
                            CHECK };

constexpr uint64_t MOST_BYTES = 8960;     // the driver's answer for one template instance (design 3.1)
constexpr uint64_t BUILT_MOST = 9088;     // for one cluster built from triangles, a set's among them (3.3)
constexpr uint64_t CAPTURES_MOST = 6272;  // the captures alone
constexpr uint64_t REPAIR_STRIDE = 9088;  // for a repaired one, built alone (EXPLICIT)
constexpr uint64_t TEMPLATE_BYTES = 3968;
constexpr uint64_t TEMPLATES_ADDRESS = 0x2'FFFF'0000;  // crosses 4 GB
constexpr uint64_t SCRATCH_BYTES = 1ull << 20;
constexpr uint32_t MOST_BLOCKS = ClusterBlocks(MOST_BYTES);
constexpr uint32_t TEMPLATE_BUILDS = 16384;
constexpr uint32_t TEMPLATE_PLACES = 12288;  // few, so that the random requests cut the pool
constexpr uint32_t CLUSTER_LIMIT = 1u << 20;
constexpr size_t SLOTS = 3;
constexpr uint32_t STILL_REQUESTS = 32;  // a plant that stood still sways again after so many requests with room to spare

// The driver's answer for an IMPLICIT batch, more than its parts' (DirectX-Specs Raytracing2.md:542 allows it; an RTX 5090's is
// their sum).
constexpr uint64_t BatchBytes(uint64_t count, uint64_t most) { return (count * most) + (count / 64 * CLUSTER_BLOCK_BYTES); }

struct Draw {
  uint64_t set = 0;  // its key
  uint32_t instances = 0;
  bool unit = false;        // RT_UNIT
  bool still_copy = false;  // a swaying plant
  bool grass = false;       // alpha-tested
};

struct Frame {
  std::vector<Draw> draws;
  uint32_t captures = 0;      // their clusters
  bool opening = true;        // the room may grow inside the request
  bool room_held = false;     // where only plants with a still copy need it, its heaps are still on the worker
  bool room_refused = false;  // the card has no memory for a bigger room of clusters
  uint32_t room_most = UINT32_MAX;  // the clusters of the largest room it has memory for
  bool ask_and_wait = false;  // C3b: in the opening the sizes are asked and waited for before the draws are placed
  bool answer_late = false;   // C3b: no answer in time
  bool sway = false;          // only some clusters are kept, their places packed
  bool refuse_templates = false;
  bool refuse_sizes = false;
  bool refuse_built = false;         // the query for the run built from triangles
  uint32_t bad_clusters = 0;         // the first of those from templates have a garbage triangle
  uint64_t card_steps = UINT64_MAX;  // the growth steps the card has memory for
  uint32_t gpu_behind = 0;           // requests the card has not finished before the last one
};

// What the scenes and the random requests met.
struct Coverage {
  uint64_t requests = 0;
  uint64_t placed = 0;  // from templates
  uint64_t placed_at_real_size = 0;
  uint64_t built = 0;  // from triangles, without the captures
  uint64_t growths = 0;
  uint64_t refused_growths = 0;
  uint64_t growths_after_refusal = 0;
  uint64_t draws_left_out = 0;  // whole, or some of their instances
  uint64_t standing_still = 0;  // of the draws with a still copy
  uint64_t swaying = 0;
  uint64_t unit_draws = 0;
  uint64_t captures_left_out = 0;
  uint64_t answers_dropped = 0;
  uint64_t answers_waited_for = 0;
  uint64_t answers_late = 0;
  uint64_t refused_questions = 0;
  uint64_t refused_templates = 0;
  uint64_t refused_built = 0;
  uint64_t pool_cuts = 0;
  uint64_t rooms_asked_again = 0;  // refused with a third to spare, asked for what is needed alone
  uint64_t repaired = 0;
};

// The helper's request, reduced to what decides a CLAS's place: Record's order, the header's numbers.
class Model {
 public:
  struct Set {
    uint32_t clusters = 0;
    uint64_t generation = 0;
    bool micromaps = false;
    uint32_t template_first = UINT32_MAX;
    uint64_t template_request = 0;
    ClusterPlaces places;
    std::vector<uint32_t> asked_sizes;  // the driver's, else its most
    uint32_t asked_number = 0;          // the largest geometry number its question had
  };

  Machine machine;
  ClusterBudget budget;
  Coverage coverage;
  ArgumentsLayout rooms;
  std::map<uint64_t, Set> sets;
  bool all_steps_in_opening = true;  // ClusterBudget::all_steps; off: the test arm, one step a request always
  uint32_t cluster_limit = CLUSTER_LIMIT;  // the card's, for both runs

  Model(Mode mode, Fault fault, uint64_t limit, ArgumentsLayout first_rooms)
      : budget{.mapped = ClusterBudget::STEP_BYTES, .limit = limit}, rooms(first_rooms), mode_(mode), fault_(fault) {
    Map("template_offsets", TEMPLATE_PLACES * 4);
    Map("template_sizes", TEMPLATE_BUILDS * 4);
    for (size_t slot = 0; slot < SLOTS; ++slot) Map(std::format("sizes_readback{}", slot), TEMPLATE_BUILDS * 4);
    Map("check_places", CLUSTER_LIMIT * 8);
    Map("cluster_scratch", SCRATCH_BYTES);
    MapRooms();
    if (mode_ == Mode::BUDGET) Map(STEP_CLAS, budget.mapped);
  }

  void Send(uint64_t key, uint32_t clusters) {
    Drop(key);
    sets[key] = {.clusters = clusters, .generation = ++generations_};
  }

  void Drop(uint64_t key) {
    if (const auto set = sets.find(key); set != sets.end()) {
      DropTemplates(&set->second);
      sets.erase(set);
    }
  }

  // Micromaps baked: the set's templates are made again with them.
  void Rebake(uint64_t key) {
    Set& set = sets.at(key);
    set.micromaps = true;
    DropTemplates(&set);
  }

  void DropTemplates(Set* set) {
    if (set->template_first == UINT32_MAX) return;
    pending_frees_.push_back({request_, set->template_first, set->clusters});
    set->template_first = UINT32_MAX;
  }

  void Request(const Frame& frame) {
    ++request_;
    ++coverage.requests;
    machine.request = request_;
    if (request_ > frame.gpu_behind) machine.Finish(request_ - frame.gpu_behind - 1);
    machine.buffers[std::string(STEP_CLAS)].spans.clear();
    counts_grew_ = false;
    card_steps_ = frame.card_steps;
    std::erase_if(pending_frees_, [&](const std::array<uint64_t, 3>& pending) {
      const auto [request, first, count] = pending;
      if (fault_ != Fault::FREED_AT_ONCE && request + frame.gpu_behind >= request_ && request > signalled_) return false;
      std::fill_n(template_taken_.begin() + static_cast<ptrdiff_t>(first), count, uint8_t{0});
      return true;
    });

    Slot& slot = slots_[(request_ - 1) % SLOTS];
    const std::string readback = std::format("sizes_readback{}", (request_ - 1) % SLOTS);
    std::set<uint64_t> offsets_to_copy;
    const auto take_answers = [&] {
      TakeSizes(&slot.asked, slot.sizes, [&](const SizeRequest& asked, std::span<const uint32_t> answer) {
        const auto found = sets.find(asked.set);
        if (found == sets.end()) return;
        Set& set = found->second;
        if (!asked.Matches(set.template_first, set.clusters, (fault_ == Fault::REQUEST_NOT_COMPARED) ? asked.template_request : set.template_request)) {
          ++coverage.answers_dropped;
          return;
        }
        const uint64_t first = static_cast<uint64_t>(answer.data() - slot.sizes.data()) * 4;
        Take(StepKind::HOST_READ, readback, first, answer.size_bytes(), Named("sizes", set.template_request));
        std::vector<uint32_t> sizes(answer.begin(), answer.end());
        if (fault_ == Fault::SIZES_HALVED) {
          for (uint32_t& size : sizes) size /= 2;
        }
        if (auto places = SumPlaces(sizes, MOST_BLOCKS)) {
          set.places = std::move(*places);
          set.asked_sizes = std::move(sizes);
          offsets_to_copy.insert(asked.set);
        }
      });
    };
    if (fault_ != Fault::NO_FENCE_AT_RETURN) Wait(readback);
    take_answers();

    // The sets that take templates in this request.
    std::vector<uint64_t> new_sets;
    std::map<uint64_t, std::vector<uint32_t>> early_words;  // OFFSETS_TAKEN_EARLY
    uint32_t template_builds = 0;
    bool pool_cut = false;
    for (const Draw& draw : frame.draws) {
      const uint64_t key = draw.set;
      Set& set = sets.at(key);
      if (templates_off_ || set.template_first != UINT32_MAX || template_builds + set.clusters > TEMPLATE_BUILDS) continue;
      const auto place = std::search_n(template_taken_.begin(), template_taken_.end(), set.clusters, uint8_t{0});
      if (place != template_taken_.end()) {
        std::fill_n(place, set.clusters, uint8_t{1});
        set.template_first = static_cast<uint32_t>(place - template_taken_.begin());
        set.template_request = request_;
        if (fault_ != Fault::OLD_SIZES_KEPT || !set.places.asked) {
          set.places = WorstPlaces(set.clusters, MOST_BLOCKS);
          set.asked_sizes.assign(set.clusters, MOST_BYTES);
        }
        template_builds += set.clusters;
        new_sets.push_back(key);
        offsets_to_copy.insert(key);
        early_words.emplace(key, set.places.first_blocks);
      } else if (!pool_cut) {
        pool_cut = true;
        ++coverage.pool_cuts;
        for (auto& [other_key, other] : sets) {
          if (std::ranges::none_of(frame.draws, [&](const Draw& draw) { return draw.set == other_key; })) DropTemplates(&other);
        }
      }
    }
    // The pool's part handed out so far is mapped before the list that writes it runs.
    const auto map_templates = [&] {
      const auto last = std::find(template_taken_.rbegin(), template_taken_.rend(), uint8_t{1});
      Map(STEP_TEMPLATES, static_cast<uint64_t>(template_taken_.rend() - last) * TEMPLATE_BYTES);
    };
    // The new templates and the question about their sizes: behind the draw loop, or in the opening in a list of its own before the count.
    const auto build_and_ask = [&] {
      if (template_builds == 0) return;
      if (frame.refuse_templates) {
        ++coverage.refused_templates;
        templates_off_ = true;
      } else {
        for (const uint64_t key : new_sets) {
          const Set& set = sets.at(key);
          Take(StepKind::WRITE, STEP_TEMPLATES, set.template_first * TEMPLATE_BYTES, set.clusters * TEMPLATE_BYTES, Named(STEP_TEMPLATES, request_));
          for (uint32_t cluster = 0; cluster < set.clusters; ++cluster) template_sizes_[set.template_first + cluster] = AskedSize(set, cluster);
        }
        Take(StepKind::WRITE, "cluster_scratch", 0, SCRATCH_BYTES, "templates");
      }
      if (fault_ != Fault::NO_WAIT_FOR_TEMPLATES) Wait(STEP_ALL);
      const bool ask = !frame.refuse_sizes && (!frame.refuse_templates || fault_ == Fault::REFUSED_TEMPLATES_ASKED);
      uint32_t asked_clusters = 0;
      for (const uint64_t key : new_sets) {
        Set& set = sets.at(key);
        slot.asked.push_back({.set = key, .template_first = set.template_first, .count = set.clusters, .template_request = request_});
        if (!ask) continue;
        Take(StepKind::READ, STEP_TEMPLATES, set.template_first * TEMPLATE_BYTES, set.clusters * TEMPLATE_BYTES, Named(STEP_TEMPLATES, request_));
        for (uint32_t cluster = 0; cluster < set.clusters; ++cluster) {
          const uint32_t place = set.template_first + ((fault_ == Fault::ASKED_OF_FIRST_TEMPLATE) ? 0 : cluster);
          const std::array<uint32_t, 8> question =
              SizeArguments(TEMPLATES_ADDRESS + (place * TEMPLATE_BYTES), (fault_ == Fault::ASKED_WITH_NUMBER_0) ? 1 : CLUSTER_LIMIT);
          set.asked_number = std::min(question[0], question[1]);
          // The driver answers for the template at the address it is given.
          const uint64_t address = question[2] | (uint64_t{question[3]} << 32);
          slot.sizes[asked_clusters++] = template_sizes_.at((address - TEMPLATES_ADDRESS) / TEMPLATE_BYTES);
        }
      }
      if (ask) {
        const std::string writer = Named("sizes", request_);
        Take(StepKind::WRITE, "cluster_scratch", 0, SCRATCH_BYTES, "question");
        Take(StepKind::WRITE, "template_sizes", 0, asked_clusters * 4, writer);
        Wait(STEP_ALL);
        Take(StepKind::READ, "template_sizes", 0, asked_clusters * 4, writer);
        Take(StepKind::COPY, readback, 0, asked_clusters * 4, writer);
      } else {
        coverage.refused_questions += (frame.refuse_templates ? 0 : 1);
        if (fault_ != Fault::REFUSED_ANSWER_READ) slot.asked.clear();
        for (const uint64_t key : new_sets) sets.at(key).places.settled = true;
      }
      if (frame.refuse_templates) {
        for (const uint64_t key : new_sets) DropTemplates(&sets.at(key));
      }
    };
    // What the request asks for, before anything grows or is placed (Record's count_request).
    const auto by_templates = [&](const Set& set) { return !templates_off_ && set.template_first != UINT32_MAX; };
    const auto count_request = [&] {
      RequestCount count;
      for (const Draw& draw : frame.draws) {
        const Set& set = sets.at(draw.set);
        count.AddDraw(set.places, uint64_t{set.clusters} * draw.instances, draw.instances, by_templates(set), draw.still_copy);
      }
      count.AddCapture(frame.captures, 1);
      return count;
    };
    RequestCount count;
    if (fault_ == Fault::COUNTED_BEFORE_ANSWER) count = count_request();
    const bool own_list = frame.opening && frame.ask_and_wait && template_builds != 0;
    if (own_list) {
      if (fault_ != Fault::OPENING_BEFORE_POOLS) map_templates();
      build_and_ask();
      if (fault_ == Fault::OPENING_AT_REQUEST_FENCE) signalled_ = request_;
      if (!slot.asked.empty()) {
        if (frame.answer_late) {
          ++coverage.answers_late;  // the list stays: read when the slot comes round
        } else {
          ++coverage.answers_waited_for;
          if (fault_ != Fault::NO_WAIT_FOR_ANSWER) Wait((fault_ == Fault::BARRIER_FOR_ANSWER) ? STEP_ALL : std::string_view(readback));
          take_answers();
        }
      }
    }
    if (fault_ != Fault::COUNTED_BEFORE_ANSWER) count = count_request();
    const uint64_t built_wanted = count.built + count.captured;

    // The room in clusters, once.
    const uint64_t wanted = count.templated + built_wanted;
    const uint32_t limit = (fault_ == Fault::GROWN_PAST_LIMIT) ? CLUSTER_LIMIT : cluster_limit;
    const uint64_t needed_clusters = count.placed.clusters + built_wanted;  // nothing stands in for these
    const auto frame_number = static_cast<uint32_t>(request_);
    while (!frame.room_refused && rooms.room < wanted) {
      const bool short_of_room = rooms.room < needed_clusters;
      if (frame.room_held && (!short_of_room || fault_ == Fault::ROOM_FROM_WORKER)) break;
      const bool needed_alone = short_of_room && !frame.opening && fault_ != Fault::ROOM_FOR_PLANTS_TOO;
      const RoomQuestion question = AskForRoom(rooms.room, needed_alone ? needed_clusters : wanted, needed_clusters, limit, (ahead_retry_.Waits(frame_number) ? rooms.room : limit));
      if (question.asked <= rooms.room) break;
      if (question.asked > frame.room_most) {
        if (question.least <= rooms.room || question.asked == question.least || fault_ == Fault::ROOM_ASKED_ONCE) break;
        ahead_retry_.Refused(frame_number, rooms.room, question.asked);
        ++coverage.rooms_asked_again;
        continue;
      }
      rooms.room = question.asked;
      ahead_retry_.failures = ((question.asked > question.least) ? 0 : ahead_retry_.failures);
      MapRooms();
    }
    if (rooms.room > cluster_limit) {
      machine.findings.push_back({Rule::RESERVED, std::format("{} clusters, {} at most", rooms.room, cluster_limit)});
    }
    // What it lets in of the draws whose sizes are known, in their order: they come before the run from triangles, the grass behind it.
    enum class Turn : uint8_t { REST,
                                SOLDIERS,
                                GRASS };
    const auto turn_of = [&](const Draw& draw) {
      if (draw.grass && !draw.still_copy && fault_ != Fault::GRASS_BEFORE_CAPTURES) return Turn::GRASS;
      return draw.unit ? Turn::SOLDIERS : Turn::REST;
    };
    const auto let_in = [&](Turn turn, uint64_t taken) {
      ClusterSum in;
      const uint64_t left = rooms.room - std::min<uint64_t>(rooms.room, taken);
      for (const Draw& draw : frame.draws) {
        const Set& set = sets.at(draw.set);
        if (!by_templates(set) || !set.places.settled || (draw.still_copy && fault_ != Fault::PLANTS_BEFORE_CAPTURES)
            || turn_of(draw) != turn) continue;
        const uint64_t instances = std::min<uint64_t>(draw.instances, (left - in.clusters) / set.clusters);
        in.clusters += instances * set.clusters;
        in.blocks += instances * set.places.blocks;
      }
      return in;
    };
    // The clusters from triangles that come behind the soldiers.
    uint64_t built_last = 0;
    uint64_t built_still = 0;  // of them the plants': they may stand still
    for (const Draw& draw : frame.draws) {
      if (by_templates(sets.at(draw.set)) || (!draw.still_copy && !draw.grass)) continue;
      const uint64_t clusters = uint64_t{sets.at(draw.set).clusters} * draw.instances;
      built_last += clusters;
      built_still += draw.still_copy ? clusters : 0;
    }
    const ClusterSum rest = let_in(Turn::REST, 0);
    const auto built_first = static_cast<uint32_t>(std::min<uint64_t>(built_wanted - built_last, rooms.room - rest.clusters));
    const ClusterSum soldiers = let_in(Turn::SOLDIERS, rest.clusters + ((fault_ == Fault::SOLDIERS_BEFORE_REST) ? 0 : built_first));
    uint64_t known_blocks = rest.blocks;

    // The budget, and the run from triangles: as many clusters as get in, their place before any other.
    const uint64_t built_most = (count.built != 0 && fault_ != Fault::BUILT_MOST_OF_CAPTURES) ? BUILT_MOST : CAPTURES_MOST;
    const auto built_batch = [&](uint32_t clusters) {
      if (frame.refuse_built) return UINT64_MAX;
      return (fault_ == Fault::BATCH_AS_COUNT_TIMES_ONE) ? clusters * built_most : BatchBytes(clusters, built_most);
    };
    const auto built_asked = static_cast<uint32_t>(std::min<uint64_t>(built_wanted, rooms.room - rest.clusters - soldiers.clusters));
    const bool built_refused = built_asked != 0 && built_batch(built_asked) == UINT64_MAX;  // it isn't built, so it needs nothing
    const uint64_t built_need = (built_asked != 0 && !built_refused) ? built_batch(built_asked) : 0;
    const uint64_t repair_bytes = (count.templated != 0) ? rooms.repairs * REPAIR_STRIDE : 0;
    coverage.refused_built += built_refused ? 1 : 0;
    const ClusterSum grass = let_in(Turn::GRASS, rest.clusters + soldiers.clusters + built_asked);
    const ClusterMemory memory = MemoryFor(count, {.clusters = rest.clusters + soldiers.clusters + grass.clusters, .blocks = rest.blocks + soldiers.blocks + grass.blocks}, built_asked, repair_bytes + built_need,
                                           (fault_ == Fault::BYTES_PAST_LIMIT) ? UINT32_MAX : limit,
                                           (fault_ == Fault::BYTES_PAST_LIMIT)     ? UINT32_MAX
                                           : (fault_ == Fault::BYTES_PAST_REFUSAL) ? limit
                                           : (ahead_retry_.failures != 0)          ? rooms.room
                                                                                   : limit,
                                           MOST_BLOCKS);
    const bool whole = all_steps_in_opening && fault_ != Fault::BYTES_FROM_WORKER;
    const uint64_t inside_for = ((fault_ == Fault::PLANTS_IN_FRAME) ? UINT64_MAX : memory.needed + memory.needed_waiting);
    GrowBudget(memory, whole ? memory.needed : 0, whole ? inside_for : 0, frame.opening);
    // The order of one memory: the known template draws, the run from triangles, then the sets without sizes.
    if (fault_ == Fault::ALL_KEPT_FOR_BUILT) known_blocks = 0;
    if (fault_ == Fault::SOLDIERS_PAST_ROOM) known_blocks = count.placed.known;
    if (fault_ == Fault::SOLDIERS_BYTES_FIRST) known_blocks += soldiers.blocks;
    const uint64_t placed_need = (known_blocks * CLUSTER_BLOCK_BYTES) + ((fault_ == Fault::BUILT_SHARE_OF_ALL) ? 0 : repair_bytes);
    const uint64_t after_rest = budget.mapped - std::min(placed_need, budget.mapped);
    const uint64_t after_soldiers = after_rest - std::min(soldiers.blocks * CLUSTER_BLOCK_BYTES, after_rest);
    uint64_t first_need = built_need;
    if (built_first < built_asked && !built_refused) {
      first_need = (built_first != 0) ? built_batch(built_first) : 0;
    }
    const uint64_t built_share = std::min(built_need, std::max(after_soldiers, std::min(first_need, after_rest)));
    const uint32_t built_fit = budget.BuiltThatFit(budget.mapped - built_share, 0, built_asked, built_batch);
    const uint64_t built_bytes = (built_fit != 0) ? built_batch(built_fit) : 0;

    // The draws: first the template instances, then the sets without templates.
    struct Mesh {
      uint64_t clusters = 0;
      uint64_t blocks = 0;
      uint32_t roomy_requests = 0;
      uint32_t draws = 0;
      uint32_t draws_in = 0;
      bool asked = false;
      bool in = false;
    };
    std::map<uint64_t, Mesh> meshes;
    std::array<uint64_t, 2> owed_clusters = {(fault_ == Fault::CAPTURES_OWED_NOTHING) ? 0 : count.captured, 0};  // from triangles, the captures' among them; from templates
    uint64_t owed_blocks = 0;
    uint64_t owed_known_clusters = 0;
    uint64_t owed_known_blocks = 0;
    std::array<uint64_t, 2> owed_rest_clusters = {count.captured, 0};
    uint64_t owed_rest_blocks = 0;
    std::array<uint64_t, 2> owed_soldier_clusters = {};
    uint64_t promised_clusters = 0;
    uint64_t promised_blocks = 0;
    const auto owed_rest = [&](const Draw& draw) {
      const Set& set = sets.at(draw.set);
      return !draw.still_copy && turn_of(draw) == Turn::REST && (!by_templates(set) || set.places.settled) && fault_ != Fault::REST_OWED_NOTHING;
    };
    const auto owed_soldier = [&](const Draw& draw) { return !draw.still_copy && turn_of(draw) == Turn::SOLDIERS && fault_ != Fault::SOLDIERS_OWED_NOTHING; };
    const auto known_soldiers = [&](const Draw& draw) { return !draw.still_copy && by_templates(sets.at(draw.set)) && sets.at(draw.set).places.settled; };
    const auto owed = [&](const Draw& draw) { return !draw.still_copy && fault_ != Fault::OWED_LEFT_OUT && (!draw.grass || fault_ != Fault::GRASS_OWED_NOTHING); };
    const auto blocks_of = [&](const Draw& draw) {
      const Set& set = sets.at(draw.set);
      return by_templates(set) ? uint64_t{set.places.blocks} * draw.instances : 0;
    };
    for (const Draw& draw : frame.draws) {
      const uint64_t clusters = uint64_t{sets.at(draw.set).clusters} * draw.instances;
      if (known_soldiers(draw)) {
        owed_known_clusters += clusters;
        owed_known_blocks += blocks_of(draw);
      }
      if (owed_rest(draw)) {
        owed_rest_clusters[by_templates(sets.at(draw.set)) ? 1 : 0] += clusters;
        owed_rest_blocks += blocks_of(draw);
      }
      if (owed_soldier(draw)) {
        owed_soldier_clusters[by_templates(sets.at(draw.set)) ? 1 : 0] += clusters;
      }
      if (draw.still_copy) {
        Mesh& mesh = meshes[draw.set];
        mesh.clusters += clusters;
        mesh.blocks += blocks_of(draw);
        ++mesh.draws;
      } else if (owed(draw)) {
        owed_clusters[by_templates(sets.at(draw.set)) ? 1 : 0] += clusters;
        owed_blocks += blocks_of(draw);
      }
    }
    struct Drawn {
      const Set* set = nullptr;
      uint32_t instances = 0;
      uint64_t first_block = 0;  // in its run
      bool unit = false;
    };
    std::vector<Drawn> templated;
    uint32_t templated_clusters = 0;
    uint32_t built_compact = 0;
    uint64_t asked_templated = 0;
    uint64_t asked_built = 0;
    uint64_t other_blocks = 0;
    uint64_t unit_blocks = 0;
    std::optional<uint64_t> others_at_first_unit;
    bool placed_left_out = false;
    bool built_left_out = false;
    bool new_set_in = false;
    bool soldier_in = false;
    bool built_grass_in = false;
    bool rest_left_out = false;  // some of it larger than what is free: a soldier may take that gap
    bool large_soldier_in = false;  // one that is no smaller than what a capture may leave free
    bool known_left_out = false;  // of the draws without a still copy, from templates whose sizes are known or from triangles
    const std::map<uint64_t, uint32_t> stood_still = std::exchange(still_sets_, {});
    for (const bool templated_run : {true, false}) {
      for (const Draw& draw : frame.draws) {
        const Set& set = sets.at(draw.set);
        if (by_templates(set) != templated_run) continue;
        const uint64_t clusters = uint64_t{set.clusters} * draw.instances;
        const uint64_t blocks = blocks_of(draw);
        (templated_run ? asked_templated : asked_built) += clusters;
        if (owed(draw)) {
          owed_clusters[templated_run ? 1 : 0] -= clusters;
          owed_blocks -= blocks;
        }
        if (known_soldiers(draw)) {
          owed_known_clusters -= clusters;
          owed_known_blocks -= blocks;
        }
        if (owed_rest(draw)) {
          owed_rest_clusters[templated_run ? 1 : 0] -= clusters;
          owed_rest_blocks -= blocks;
        }
        if (owed_soldier(draw)) {
          owed_soldier_clusters[templated_run ? 1 : 0] -= clusters;
        }
        const uint64_t first_clusters = ((turn_of(draw) == Turn::REST) ? 0 : owed_rest_clusters[templated_run ? 1 : 0])
                                        + ((turn_of(draw) == Turn::GRASS) ? owed_soldier_clusters[templated_run ? 1 : 0] : 0);
        const uint64_t first_blocks = (turn_of(draw) == Turn::REST) ? 0 : owed_rest_blocks;
        const uint64_t run_clusters = templated_run ? templated_clusters : built_compact;
        const uint64_t run_room = templated_run ? rooms.room - built_fit : built_fit;
        const uint64_t bytes_used = StartsOf((fault_ == Fault::REPAIRS_NOT_IN_USED) ? 0 : repair_bytes, built_bytes, other_blocks, unit_blocks).end;
        uint32_t instances = 0;
        if (draw.still_copy) {
          Mesh& mesh = meshes.at(draw.set);
          if (mesh.in && fault_ != Fault::PROMISED_LEFT_OUT) {
            promised_clusters -= clusters;
            promised_blocks -= blocks;
          }
          if (!mesh.asked) {
            const uint64_t run_needs = run_clusters + mesh.clusters + promised_clusters + owed_clusters[templated_run ? 1 : 0];
            const uint64_t bytes_kept = ((promised_blocks + owed_blocks) * CLUSTER_BLOCK_BYTES) + (built_need - built_bytes);
            const auto mesh_fits = [&](uint64_t clusters_to_spare, uint64_t bytes_to_spare) {
              return run_needs + clusters_to_spare <= run_room && (!(templated_run ? placed_left_out : built_left_out) || fault_ == Fault::GAP_TO_PLANTS)
                     && (!templated_run || budget.Fits(bytes_used, mesh.blocks * CLUSTER_BLOCK_BYTES, bytes_kept + bytes_to_spare));
            };
            mesh.asked = true;
            mesh.in = mesh_fits(0, 0);
            if (const auto stood = stood_still.find(draw.set); stood != stood_still.end()) {
              mesh.roomy_requests = mesh_fits(run_room / 16, std::min(budget.mapped / 16, ClusterBudget::STEP_BYTES)) ? stood->second + 1 : 0;
              mesh.in = mesh.roomy_requests >= STILL_REQUESTS;
            }
            if (mesh.in && fault_ != Fault::PROMISED_LEFT_OUT) {
              promised_clusters += mesh.clusters - clusters;
              promised_blocks += mesh.blocks - blocks;
            }
          }
          if (mesh.in && run_clusters + clusters <= run_room && budget.Fits(bytes_used, blocks * CLUSTER_BLOCK_BYTES, 0)) {
            instances = draw.instances;
            ++mesh.draws_in;
            ++coverage.swaying;
          } else {
            still_sets_[draw.set] = mesh.roomy_requests;
            ++coverage.standing_still;
          }
        } else if (templated_run) {
          const bool keeps_known = !set.places.settled && fault_ != Fault::NEW_SET_FIRST;
          const uint64_t kept_clusters = (keeps_known ? owed_known_clusters : first_clusters);
          const uint64_t kept_blocks = (keeps_known ? owed_known_blocks : first_blocks);
          instances = (fault_ == Fault::DRAWS_PAST_BUDGET)
                          ? draw.instances
                          : budget.InstancesThatFit(bytes_used, uint64_t{set.places.blocks} * CLUSTER_BLOCK_BYTES, draw.instances, kept_blocks * CLUSTER_BLOCK_BYTES);
          instances = static_cast<uint32_t>(std::min<uint64_t>(instances, (run_room - std::min(run_clusters + kept_clusters, run_room)) / set.clusters));
          if (new_set_in && known_soldiers(draw) && instances != draw.instances) {
            machine.findings.push_back({Rule::KNOWN_FIRST, std::format("request {}: {} of {} of set {} in", request_, instances, draw.instances, draw.set)});
          }
          new_set_in = new_set_in || (!set.places.settled && instances != 0);
          if (soldier_in && known_soldiers(draw) && turn_of(draw) == Turn::REST && instances != draw.instances) {
            machine.findings.push_back({Rule::REST_BEFORE_SOLDIERS, std::format("request {}: {} of {} of set {} in, behind soldiers", request_, instances, draw.instances, draw.set)});
          }
          rest_left_out = rest_left_out || (known_soldiers(draw) && turn_of(draw) == Turn::REST && instances != draw.instances);
          if (draw.unit && instances != 0) {
            soldier_in = true;
            large_soldier_in = large_soldier_in || uint64_t{set.places.blocks} * CLUSTER_BLOCK_BYTES >= BUILT_MOST + CLUSTER_BLOCK_BYTES;
          }
        } else if (run_clusters + clusters + first_clusters <= run_room) {
          instances = draw.instances;
        }
        if (!templated_run && built_grass_in && draw.unit && instances != draw.instances) {
          machine.findings.push_back({Rule::SOLDIERS_BEFORE_GRASS, std::format("request {}: {} soldiers of set {} out, behind grass", request_, draw.instances, draw.set)});
        }
        built_grass_in = built_grass_in || (!templated_run && draw.grass && !draw.still_copy && instances != 0);
        if (!draw.still_copy && instances != draw.instances) {
          ++coverage.draws_left_out;
          placed_left_out = placed_left_out || templated_run;
          built_left_out = built_left_out || !templated_run;
          known_left_out = known_left_out || !templated_run || set.places.settled;
        }
        if (instances == 0) continue;
        if (!templated_run) {
          built_compact += static_cast<uint32_t>(clusters);
          continue;
        }
        if (draw.unit && !others_at_first_unit) others_at_first_unit = other_blocks;
        coverage.unit_draws += draw.unit ? 1 : 0;
        uint64_t& run_blocks = draw.unit ? unit_blocks : other_blocks;
        templated.push_back({.set = &set, .instances = instances, .first_block = run_blocks, .unit = draw.unit});
        run_blocks += uint64_t{set.places.blocks} * instances;
        templated_clusters += set.clusters * instances;
        if (draw.grass && !draw.still_copy && built_asked < built_wanted && !built_refused) {
          machine.findings.push_back({Rule::CAPTURES_BEFORE_GRASS, std::format("request {}: {} of set {} in, {} of {} clusters from triangles have room", request_, instances, draw.set, built_asked, built_wanted)});
        }
      }
    }
    for (const auto& [key, mesh] : meshes) {
      if (mesh.draws_in != 0 && mesh.draws_in != mesh.draws) {
        machine.findings.push_back({Rule::WHOLE_MESH, std::format("request {}: {} of {} draws of set {} sway", request_, mesh.draws_in, mesh.draws, key)});
      }
      if (mesh.draws_in != 0 && by_templates(sets.at(key)) && placed_left_out) {
        machine.findings.push_back({Rule::PLANTS_LAST, std::format("request {}: set {} sways", request_, key)});
      }
      if (mesh.draws_in != 0 && built_asked < built_wanted - built_still && !built_refused) {
        machine.findings.push_back({Rule::PLANTS_LAST, std::format("request {}: set {} sways, {} of {} clusters from triangles have room", request_, key, built_asked, built_wanted - built_still)});
      }
    }
    // The captures behind the draws of their run.
    const uint32_t captures = frame.captures;
    if (asked_templated > count.templated || asked_built + captures > built_wanted) {
      machine.findings.push_back({Rule::COUNTED, std::format("{} and {} clusters asked for, {} and {} counted", asked_templated, asked_built + captures, count.templated, built_wanted)});
    }
    uint32_t captured = std::min(captures, built_fit - built_compact);
    if (fault_ == Fault::CAPTURES_WITHOUT_LIMIT) captured = std::min(captures, rooms.room - built_compact);
    coverage.captures_left_out += captures - captured;
    for (const auto& [key, mesh] : meshes) {
      if (mesh.draws_in == 0 || by_templates(sets.at(key)) || captured == captures) continue;
      machine.findings.push_back({Rule::PLANTS_LAST, std::format("request {}: set {} sways, {} of {} captures in", request_, key, captured, captures)});
    }
    if (large_soldier_in && captured != captures && !built_refused && !rest_left_out) {
      machine.findings.push_back({Rule::REST_BEFORE_SOLDIERS, std::format("request {}: soldiers in, {} of {} captures", request_, captured, captures)});
    }
    const bool card_full = frame.room_refused || needed_clusters > frame.room_most || budget.refused || needed_clusters > limit || memory.needed > budget.limit || built_refused;
    if (all_steps_in_opening && !card_full && (known_left_out || captured != captures)) {
      machine.findings.push_back({Rule::INSIDE_THE_FRAME, std::format("request {}: {} of {} captures in{}", request_, captured, captures, known_left_out ? ", known draws left out" : "")});
    }

    // Every run's length is known: the starts.
    ClusterStarts starts = StartsOf(repair_bytes, (fault_ == Fault::INSTANCES_AT_LAST_START) ? last_built_bytes_ : built_bytes, other_blocks, unit_blocks);
    if (fault_ == Fault::UNITS_START_EARLY && others_at_first_unit) starts.units = starts.others + (*others_at_first_unit * CLUSTER_BLOCK_BYTES);
    if (fault_ == Fault::INSTANCES_ONE_BLOCK_EARLY) {
      starts.others -= std::min(starts.others, CLUSTER_BLOCK_BYTES);
      starts.units -= std::min(starts.units, CLUSTER_BLOCK_BYTES);
    }
    if (fault_ == Fault::BUILT_BETWEEN_BLOCKS) starts.built += CLUSTER_BLOCK_BYTES / 2;

    map_templates();
    if (!own_list) build_and_ask();
    if (fault_ == Fault::OFFSETS_ONLY_WITH_DRAWS && templated_clusters + built_compact == 0) offsets_to_copy.clear();
    if (!offsets_to_copy.empty()) {
      if (fault_ != Fault::NO_WAIT_BEFORE_OFFSETS) Wait("template_offsets");
      for (const uint64_t key : offsets_to_copy) {
        const auto found = sets.find(key);
        if (found == sets.end() || found->second.template_first == UINT32_MAX) continue;
        const Set& set = found->second;
        Take(StepKind::COPY, "template_offsets", set.template_first * 4, set.clusters * 4, Named(set.places.asked ? "sized" : "worst", set.template_request));
        const bool early = fault_ == Fault::OFFSETS_TAKEN_EARLY && early_words.contains(key);
        std::ranges::copy(early ? early_words.at(key) : set.places.first_blocks, template_offsets_.begin() + set.template_first);
      }
      Wait("template_offsets");
    }

    // The templates' build refused behind the draw loop: the compact table holds them already, so nothing is built (else their
    // CLASes would read unwritten templates).
    const bool skip_builds = frame.refuse_templates && !own_list && template_builds != 0;
    if (skip_builds) templated.clear();

    // The compact pass: the template arguments and places, the arguments of the sets built from triangles.
    std::vector<uint64_t> places;
    std::vector<uint32_t> real_sizes;
    std::vector<uint32_t> asked_sizes;
    uint32_t cluster_number = 0;
    // As many as have room are repaired; the others stay empty where they are. All of them the first of the clusters.
    const uint32_t repaired = std::min({frame.bad_clusters, (repair_bytes != 0) ? rooms.repairs : 0, templated.empty() ? 0 : templated_clusters});
    coverage.repaired += repaired;
    size_t emptied = 0;  // of `places`, those the templates' call puts an empty cluster at
    if (fault_ != Fault::NO_WAIT_BEFORE_COMPACT) Wait("cluster_args");
    if (rooms.repairs != 0 && templated_clusters + built_compact != 0 && fault_ != Fault::NO_REPAIR_START) {
      Take(StepKind::COPY, "cluster_args", rooms.Repairs(), RT_REPAIR_COUNT_BYTES, Named("repair_start", request_));
      Wait("cluster_args");
    }
    for (const Drawn& draw : templated) {
      const Set& set = *draw.set;
      Take(StepKind::READ, "template_offsets", set.template_first * 4, set.clusters * 4, Named(set.places.asked ? "sized" : "worst", set.template_request));
      for (uint32_t instance = 0; instance < draw.instances; ++instance) {
        for (uint32_t cluster = 0; cluster < set.clusters; ++cluster, ++cluster_number) {
          if (frame.sway && cluster_number % 3 == 1) continue;  // cut away: no result, its place stays empty
          if (cluster_number < repaired) {
            places.push_back(cluster_number * REPAIR_STRIDE);
            asked_sizes.push_back(REPAIR_STRIDE);
            real_sizes.push_back(REPAIR_STRIDE);
            ++emptied;
            continue;
          }
          if (set.places.asked && cluster_number > set.asked_number) {
            machine.findings.push_back({Rule::NUMBER, std::format("cluster {}'s size was asked for {}", cluster_number, set.asked_number)});
          }
          places.push_back((draw.unit ? starts.units : starts.others)
                           + (CLUSTER_BLOCK_BYTES
                              * (draw.first_block + (uint64_t{instance} * set.places.blocks) + template_offsets_[set.template_first + cluster])));
          asked_sizes.push_back(set.asked_sizes[cluster]);
          real_sizes.push_back(template_sizes_[set.template_first + cluster] - static_cast<uint32_t>(Mix(cluster_number) % 100));
          if (set.places.asked) ++coverage.placed_at_real_size;
        }
      }
    }
    coverage.placed += places.size();
    coverage.built += (skip_builds ? 0 : built_compact);
    Take(StepKind::WRITE, "cluster_args", 0, templated_clusters * 32ull, Named("compact", request_));
    Take(StepKind::WRITE, "cluster_args", rooms.Places(), templated_clusters * 8ull, Named("compact", request_));
    Take(StepKind::WRITE, "cluster_args", rooms.Built(), built_compact * 64ull, Named("compact", request_));
    if (rooms.repairs != 0 && templated_clusters + built_compact != 0) {
      Take(StepKind::WRITE, "cluster_args", rooms.RepairPlaces(), rooms.Bytes() - rooms.RepairPlaces(), Named("compact", request_));
    }
    if (fault_ != Fault::NO_WAIT_AFTER_COMPACT) Wait("cluster_args");

    // The captures' arguments, copied behind the compact pass's.
    Take(StepKind::COPY, "cluster_args", rooms.Built() + (built_compact * 64ull), captured * 64ull, Named("captures", request_));
    Wait("cluster_args");

    // The repaired clusters' places, then behind the templates' call their build over the empty ones it left there.
    const uint64_t repair_places = uint64_t{rooms.room} * 16;
    const auto repair = [&] {
      const ArgumentsLayout& layout = (fault_ == Fault::REPAIR_OF_LAST_ROOM) ? last_rooms_ : rooms;
      Take(StepKind::READ, "cluster_args", layout.Repairs(), RT_REPAIR_COUNT_BYTES, Named("repair_start", request_));
      Take(StepKind::READ, "cluster_args", layout.RepairArguments(), layout.Bytes() - layout.RepairArguments(), Named("compact", request_));
      Take(StepKind::READ, "clas_addresses", repair_places, uint64_t{rooms.repairs} * 8, Named("repair_places", request_));
      Take(StepKind::WRITE, "cluster_scratch", 0, SCRATCH_BYTES, "repairs");
      for (uint32_t cluster = 0; cluster < repaired; ++cluster) Take(StepKind::WRITE, STEP_CLAS, cluster * REPAIR_STRIDE, REPAIR_STRIDE, std::string(STEP_REPAIRED));
      Wait(STEP_ALL);
    };
    const bool repairs = rooms.repairs != 0 && (!templated.empty() || fault_ == Fault::REPAIR_BEHIND_CAPTURES);
    if (repairs) {
      Take(StepKind::READ, "cluster_args", rooms.RepairPlaces(), uint64_t{rooms.repairs} * 8, Named("compact", request_));
      Wait("clas_addresses");
      Take(StepKind::COPY, "clas_addresses", repair_places, uint64_t{rooms.repairs} * 8, Named("repair_places", request_));
      Wait("clas_addresses");
    }
    if (repairs && fault_ == Fault::REPAIRED_FIRST) repair();
    // The template instances (a check: the driver places them itself, in a room as large as its whole answer).
    if (!places.empty()) {
      const std::string_view given_places = (mode_ == Mode::CHECK) ? "check_places" : "clas_addresses";
      Take(StepKind::READ, "cluster_args", 0, templated_clusters * 32ull, Named("compact", request_));
      Take(StepKind::READ, "cluster_args", rooms.Places(), templated_clusters * 8ull, Named("compact", request_));
      Wait(given_places);
      Take(frame.sway ? StepKind::WRITE : StepKind::COPY, given_places, 0, places.size() * 8, Named("places", request_));
      if (fault_ != Fault::NO_WAIT_FOR_PLACES) Wait(given_places);
      Take(StepKind::READ, given_places, 0, places.size() * 8, Named("places", request_));
      for (const Drawn& draw : templated) {
        Take(StepKind::READ, STEP_TEMPLATES, draw.set->template_first * TEMPLATE_BYTES, draw.set->clusters * TEMPLATE_BYTES,
             Named(STEP_TEMPLATES, draw.set->template_request));
      }
      Take(StepKind::WRITE, "cluster_scratch", 0, SCRATCH_BYTES, "instances");
      if (mode_ == Mode::CHECK) {
        Take(StepKind::WRITE, STEP_CLAS, 0, BatchBytes(rooms.room, MOST_BYTES), "instances");
      } else {
        for (size_t index = 0; index < places.size(); ++index) {
          Take(StepKind::WRITE, STEP_CLAS, places[index], real_sizes[index], std::string((index < emptied) ? STEP_EMPTIED : "instances"));
        }
      }
      if (fault_ != Fault::NO_WAIT_FOR_SCRATCH) Wait((fault_ == Fault::NO_WAIT_BEFORE_REPAIR) ? "cluster_scratch" : STEP_ALL);
    }
    if (repairs && fault_ != Fault::REPAIRED_FIRST) repair();
    // The run built from triangles, in front of them.
    const uint64_t built = (skip_builds ? 0 : built_compact + captured);
    if (built != 0) {
      Take(StepKind::READ, "cluster_args", rooms.Built(), built_compact * 64ull, Named("compact", request_));
      Take(StepKind::READ, "cluster_args", rooms.Built() + (built_compact * 64ull), captured * 64ull, Named("captures", request_));
      // What the driver may write: its answer for what it was asked, and for what the run holds.
      const uint64_t written = BatchBytes(built, (built_compact != 0) ? BUILT_MOST : built_most);
      Take(StepKind::WRITE, "cluster_scratch", 0, SCRATCH_BYTES, "built");
      Take(StepKind::WRITE, STEP_CLAS, (mode_ == Mode::CHECK) ? TemplatedRoom() : starts.built, written, "built");
    }
    if (built_bytes != 0 && !skip_builds) {
      places.push_back(starts.built);
      real_sizes.push_back(static_cast<uint32_t>(built_bytes));
      asked_sizes.push_back(static_cast<uint32_t>(built_bytes));
    }
    Wait(STEP_ALL);
    const PlaceFaults compared = ComparePlaces(places, real_sizes, asked_sizes, budget.mapped);
    if (compared.first_cluster != UINT32_MAX) {
      machine.findings.push_back({Rule::COMPARE, std::format("{} too large, {} overlapping, {} past the budget, {} misaligned, the first {} of {}",
                                                             compared.too_large, compared.overlapping, compared.past_budget, compared.misaligned,
                                                             compared.first_cluster, places.size())});
    }

    last_built_bytes_ = built_bytes;
    last_rooms_ = rooms;
  }

  // What a request finds, as the step log says it.
  [[nodiscard]] std::vector<Step> Found() const {
    std::vector<Step> steps;
    for (const auto& [name, buffer] : machine.buffers) {
      steps.push_back({.kind = StepKind::MAP, .buffer = name, .first = buffer.mapped_first, .end = buffer.mapped_end});
      if (name == STEP_CLAS) continue;
      for (const auto& [first, span] : buffer.spans) {
        steps.push_back({.kind = StepKind::WRITE, .buffer = name, .first = first, .end = span.end, .writer = span.writer});
      }
    }
    steps.push_back({.kind = StepKind::WAIT, .buffer = std::string(STEP_ALL)});
    return steps;
  }

 private:
  struct Slot {
    std::vector<SizeRequest> asked;
    std::vector<uint32_t> sizes = std::vector<uint32_t>(TEMPLATE_BUILDS);
  };

  static uint64_t Mix(uint64_t value) {
    value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9ull;
    value = (value ^ (value >> 27)) * 0x94D049BB133111EBull;
    return value ^ (value >> 31);
  }
  // The size the driver names for a set's template: 1,100 to 3,499 bytes, more with micromaps.
  static uint32_t AskedSize(const Set& set, uint32_t cluster) {
    return static_cast<uint32_t>(1100 + (Mix((set.generation << 32) + cluster) % 2400) + (set.micromaps ? 500 : 0));
  }
  static std::string Named(std::string_view name, uint64_t request) { return std::format("{}:{}", name, request); }
  void Take(StepKind kind, std::string_view buffer, uint64_t first, uint64_t bytes, std::string writer) {
    machine.Take({.kind = kind, .buffer = std::string(buffer), .first = first, .end = first + bytes, .writer = std::move(writer)});
  }
  void Wait(std::string_view buffer) { machine.Take({.kind = StepKind::WAIT, .buffer = std::string(buffer)}); }
  void Map(std::string_view buffer, uint64_t bytes) {
    machine.Take({.kind = StepKind::MAP, .buffer = std::string(buffer), .first = 0, .end = bytes});
  }

  // The template instances' part of the check switch's room of counts: its build is IMPLICIT, so it holds that batch too.
  [[nodiscard]] uint64_t TemplatedRoom() const {
    if (fault_ == Fault::ANSWER_AS_WHOLE_ROOM) return MOST_BYTES;
    const uint64_t explicit_room = RoomBytes(MOST_BYTES, rooms.room);
    if (fault_ == Fault::BATCH_AS_COUNT_TIMES_ONE) return explicit_room;
    return std::max(explicit_room, BatchBytes(rooms.room, MOST_BYTES));
  }

  void MapRooms() {
    counts_grew_ = true;
    Map("cluster_args", rooms.Bytes());
    Map("clas_addresses", (uint64_t{rooms.room} * 16) + (uint64_t{rooms.repairs} * 8));
    if (mode_ == Mode::CHECK) {
      Map(STEP_CLAS, (fault_ == Fault::CHECK_IN_REDUCED_ROOM) ? budget.mapped : TemplatedRoom() + BatchBytes(rooms.room, BUILT_MOST));
    }
  }

  // The budget's growth, once a request: inside it in the opening and where what nothing stands in for is short, else (and while the
  // last one was refused) by the heaps the worker made since the request before, one try at a time.
  void GrowBudget(const ClusterMemory& memory, uint64_t needed, uint64_t inside_for, bool opening) {
    const auto lower_limit = [&] {
      ++coverage.refused_growths;
      if (fault_ == Fault::LIMIT_LOWERED || fault_ == Fault::GROWTH_IN_ONE_PIECE) budget.limit = budget.mapped;
    };
    if (const uint64_t asked = std::exchange(worker_steps_, 0); asked != 0) {
      const uint64_t made = std::min(asked, card_steps_);
      card_steps_ -= made;
      free_steps_ += made;
      if (budget.refused && made == asked) ++coverage.growths_after_refusal;
      budget.refused = made != asked;
      if (budget.refused) lower_limit();
    }
    budget.grown = 0;
    budget.all_steps = all_steps_in_opening && opening && fault_ != Fault::OPENING_STEP_BY_STEP;
    const uint64_t target = budget.Target(memory.known, memory.waiting, needed);
    const uint64_t steps = budget.StepsTo(target);
    if (steps == 0) {
      budget.refused = false;
      return;
    }
    const bool inside = budget.GrowsInside(opening, inside_for);
    uint64_t given = std::min(steps, free_steps_);
    if (inside) {
      const uint64_t made = std::min(steps - given, card_steps_);
      card_steps_ -= made;
      free_steps_ += made;
      given += made;
      if (fault_ == Fault::GROWTH_IN_ONE_PIECE && given != steps) given = 0;
    } else if (given != steps) {
      worker_steps_ = steps - given;
      given = 0;
    }
    if (!inside && given == 0) return;
    budget.TakeSteps(target, given);
    if (budget.refused) lower_limit();
    if (given == 0) return;
    free_steps_ -= given;
    ++coverage.growths;
    if (mode_ == Mode::BUDGET && (fault_ != Fault::GROWTH_BY_COUNTS || counts_grew_)) Map(STEP_CLAS, budget.mapped);
  }

  Mode mode_;
  Fault fault_;
  uint64_t request_ = 0;
  uint64_t generations_ = 0;
  AllocationRetry ahead_retry_;  // cluster_ahead_retry_
  std::array<Slot, SLOTS> slots_;
  std::vector<uint8_t> template_taken_ = std::vector<uint8_t>(TEMPLATE_PLACES);
  std::vector<uint32_t> template_offsets_ = std::vector<uint32_t>(TEMPLATE_PLACES);
  std::vector<uint32_t> template_sizes_ = std::vector<uint32_t>(TEMPLATE_PLACES);  // what the driver names for the template there
  std::vector<std::array<uint64_t, 3>> pending_frees_;                             // the last request that reads it, first place, places
  std::map<uint64_t, uint32_t> still_sets_;  // the plants that stood still, their requests with room to spare since
  uint64_t signalled_ = 0;                   // OPENING_AT_REQUEST_FENCE: what the request's fence says is done
  uint64_t worker_steps_ = 0;                // asked of the worker
  uint64_t free_steps_ = 0;                  // made, not mapped yet
  uint64_t last_built_bytes_ = 0;
  ArgumentsLayout last_rooms_ = rooms;
  uint64_t card_steps_ = 0;
  bool counts_grew_ = false;
  bool templates_off_ = false;
};

int failures = 0;

void Check(bool passed, std::string_view name) {
  if (passed) return;
  ++failures;
  std::printf("FAIL %s\n", std::string(name).c_str());
}

// ---- The header's numbers ----

// `requests` with `bad` clusters each, their counts back three requests later, a wanted room there a request later: how many are repaired
// at last, by `grown` (GrownRepairs' arguments).
template <typename Grown>
uint32_t RepairsAfter(uint32_t requests, uint32_t bad, const Grown& grown) {
  uint32_t live = REPAIR_STEP;
  uint32_t wanted = REPAIR_STEP;
  std::vector<uint32_t> had;  // by request
  for (uint32_t request = 0; request < requests; ++request) {
    if (request >= SLOTS) wanted = grown(wanted, live, had[request - SLOTS], bad);
    had.push_back(live);
    live = wanted;
  }
  return live;
}

void TestRepairs() {
  Check(RepairsAfter(100, 192, GrownRepairs) == 256, "repairs: three quarters used is enough");
  Check(RepairsAfter(100, 193, GrownRepairs) == 512, "repairs: a step more past three quarters");
  Check(RepairsAfter(100, 257, GrownRepairs) == 512, "repairs: one step for one too many");
  Check(RepairsAfter(100, 1000, GrownRepairs) == 1536 && RepairsAfter(100, 1u << 20, GrownRepairs) == REPAIRS_MOST, "repairs: until they fit, up to the most");
  // Planted: every late answer counts, and they never grow.
  const auto late_too = [](uint32_t wanted, uint32_t live, uint32_t had, uint32_t asked) {
    return (uint64_t{asked} * 4 <= uint64_t{had} * 3) ? wanted : std::min(live + REPAIR_STEP, REPAIRS_MOST);
  };
  Check(RepairsAfter(100, 257, late_too) > 512, "repairs: a rule that takes late answers is NOT caught");
  Check(RepairsAfter(100, 257, [](uint32_t wanted, uint32_t, uint32_t, uint32_t) { return wanted; }) < 257, "repairs: a room that never grows is NOT caught");
}

void TestNumbers() {
  constexpr uint64_t MB = 1ull << 20;
  const ArgumentsLayout layout = {.room = 32768};
  Check(layout.Places() == 1048576 && layout.Built() == 1310720 && layout.Bytes() == 3407872, "layout: 32 + 8 bytes a template instance, 64 a built one, each for the whole room");
  Check(ArgumentsLayout{.room = 3}.Places() % 8 == 0 && ArgumentsLayout{.room = 3}.Built() % 8 == 0, "layout: 8-byte starts");
  // (Its parts one by one: the pass finds them from the room and the repairs alone.)
  const ArgumentsLayout repaired = {.room = 32768, .repairs = 512};
  Check(repaired.Places() == layout.Places() && repaired.Built() == layout.Built() && repaired.Repairs() == layout.Bytes(), "layout: the repairs behind all else");
  Check(repaired.RepairPlaces() == 3407888 && repaired.RepairArguments() == 3411984 && repaired.RepairLists() == 3444752 && repaired.RepairCorners() == 3641360
            && repaired.Bytes() == 5738512,
        "layout: the repairs' count, places, arguments, lists and corners");
  for (const uint32_t room : {1u, 3u, 32768u}) {
    const ArgumentsLayout part = {.room = room, .repairs = 256};
    Check(part.Repairs() % 4 == 0 && part.RepairPlaces() % 8 == 0 && part.RepairArguments() % 8 == 0 && part.RepairCorners() % 4 == 0, "layout: the repairs' starts");
  }
  Check(RoomIsMore({.room = 2, .repairs = 1}, {.room = 1, .repairs = 1}) && RoomIsMore({.room = 1, .repairs = 2}, {.room = 1, .repairs = 1}), "room: either part more");
  Check(!RoomIsMore({.room = 2, .repairs = 1}, {.room = 1, .repairs = 2}) && !RoomIsMore({.room = 1, .repairs = 2}, {.room = 2, .repairs = 1})
            && !RoomIsMore({.room = 1, .repairs = 1}, {.room = 1, .repairs = 1}),
        "room: neither part less, nor both the same");
  TestRepairs();
  Check(RoomBytes(8960, 8192) == 8960ull * 8192 && RoomBytes(8961, 2) == 9088 * 2, "room: one answer x the count, in blocks");
  Check(RoomBytes(8960, 1u << 20) == 8960ull << 20, "room: past 4 GB");

  const ClusterPlaces worst = WorstPlaces(3, 70);
  Check(worst.first_blocks == std::vector<uint32_t>{0, 70, 140} && worst.blocks == 210 && !worst.asked, "places: a new set's");
  const auto sum = SumPlaces(std::array{1u, 128u, 129u, 8960u}, 70);
  Check(sum && sum->first_blocks == std::vector<uint32_t>{0, 1, 2, 4} && sum->blocks == 74 && sum->asked, "places: the running sum");
  for (const uint32_t bad : {0u, 8961u, UINT32_MAX}) {
    Check(!SumPlaces(std::array{1000u, bad, 1000u}, 70), std::format("places: {} is no size", bad));
  }

  const std::array<uint32_t, 8> question = SizeArguments(0x123456789ABCDEF0ull, 638976);
  Check(question == std::array<uint32_t, 8>{638975, 638975, 0x9ABCDEF0u, 0x12345678u, 0, 0, 0, 0}, "question: the largest numbers, no corners");

  const SizeRequest asked = {.set = 1, .template_first = 40, .count = 9, .template_request = 7};
  Check(asked.Matches(40, 9, 7) && !asked.Matches(41, 9, 7) && !asked.Matches(40, 8, 7) && !asked.Matches(40, 9, 8)
            && !asked.Matches(UINT32_MAX, 9, 7),
        "question: the same templates only");
  std::vector<SizeRequest> list = {{.set = 1, .count = 2}, {.set = 2, .count = 1}, {.set = 3, .count = 2}};
  std::vector<std::pair<uint64_t, std::vector<uint32_t>>> answers;
  const auto keep = [&](const SizeRequest& request, std::span<const uint32_t> sizes) {
    answers.emplace_back(request.set, std::vector<uint32_t>(sizes.begin(), sizes.end()));
  };
  TakeSizes(&list, std::array{10u, 11u, 12u, 13u, 14u}, keep);
  Check(answers == std::vector<std::pair<uint64_t, std::vector<uint32_t>>>{{1, {10, 11}}, {2, {12}}, {3, {13, 14}}}, "answers: in order, up to the read-back's last");
  TakeSizes(&list, std::array{10u, 11u, 12u, 13u, 14u}, keep);
  Check(list.empty() && answers.size() == 3, "answers: none read twice");

  // The design's five battles (section 1): what is held when settled, and log 161711's clusters all waiting at once.
  const ClusterBudget wide = {.mapped = 0, .limit = 16384 * MB, .all_steps = true};
  const std::map<uint64_t, uint64_t> held_by_need = {{985, 1152}, {1064, 1280}, {920, 1152}, {926, 1152}, {528, 768}, {601, 768}, {583, 768}, {705, 896}, {684, 896}, {701, 896}};
  for (const auto& [need, held] : held_by_need) {
    Check(wide.Target(need * MB, 0, 0) == held * MB, std::format("target: {} MB known, all steps at once", need));
    ClusterBudget stepped = {.mapped = 0, .limit = 16384 * MB};
    uint64_t requests = 0;
    for (uint64_t target = 0; (target = stepped.Target(need * MB, 0, 0)) > stepped.mapped; ++requests) {
      stepped.TakeSteps(target, 1);
      Check(stepped.Target(need * MB, 0, 0) == stepped.mapped, "target: a second step in one request");
      stepped.grown = 0;
    }
    Check(stepped.mapped == held * MB && requests == held / 128, std::format("target: {} MB known, one step a request", need));
  }
  Check(wide.Target(0, 326000ull * 8960, 0) == 2816 * MB, "target: 326,000 clusters waiting, no step to spare");
  Check(ClusterBudget{.limit = 700 * MB, .all_steps = true}.Target(985 * MB, 0, 0) == 700 * MB
            && ClusterBudget{.mapped = 640 * MB, .limit = 700 * MB}.Target(985 * MB, 0, 0) == 700 * MB,
        "target: at most the limit");
  const ClusterBudget budget = {.mapped = 1000, .limit = 1000};
  Check(budget.InstancesThatFit(400, 200, 9, 100) == 2 && budget.InstancesThatFit(400, 250, 2, 100) == 2 && budget.InstancesThatFit(400, 251, 9, 100) == 1
            && budget.InstancesThatFit(400, 501, 9, 100) == 0 && budget.InstancesThatFit(400, 200, 9, UINT64_MAX) == 0 && budget.InstancesThatFit(1001, 1, 9, 0) == 0,
        "budget: a draw's instances one by one");
  Check(budget.Fits(400, 500, 100) && !budget.Fits(400, 500, 101) && !budget.Fits(400, 601, 0), "budget: what fits a draw");
  Check(!budget.Fits(400, UINT64_MAX, 0) && !budget.Fits(400, 500, UINT64_MAX) && !budget.Fits(1001, 0, 0), "budget: a refused query's answer never fits");

  // The run built from triangles: one answer for the whole batch, whatever its parts would be.
  uint32_t questions = 0;
  const auto each_300 = [&](uint32_t count) {
    ++questions;
    return count * 300ull;
  };
  Check(budget.BuiltThatFit(100, 0, 3, each_300) == 3 && questions == 1, "built: all fit, one question");
  Check(budget.BuiltThatFit(100, 0, 50, each_300) == 3 && budget.BuiltThatFit(101, 0, 50, each_300) == 2 && budget.BuiltThatFit(1000, 0, 50, each_300) == 0
            && budget.BuiltThatFit(5000, 0, 50, each_300) == 0,
        "built: those that fit behind the start");
  questions = 0;
  Check(budget.BuiltThatFit(100, 0, 0, each_300) == 0 && budget.BuiltThatFit(100, 2, 2, each_300) == 2 && questions == 0, "built: none more wanted, no question");
  Check(budget.BuiltThatFit(100, 0, 50, [](uint32_t) { return UINT64_MAX; }) == 0 && budget.BuiltThatFit(100, 2, 50, [](uint32_t) { return UINT64_MAX; }) == 2,
        "built: a refused query adds none");
  {
    const ClusterBudget held = {.mapped = 256 * MB, .limit = 256 * MB};
    const auto batch = [](uint32_t count) { return BatchBytes(count, BUILT_MOST); };
    const uint64_t room = 56 * MB;
    const uint32_t fits = held.BuiltThatFit(200 * MB, 0, 20000, batch);
    Check(fits == 6459 && batch(fits) <= room && batch(fits + 1) > room && batch(room / BUILT_MOST) > room, "built: a batch larger than its parts");
  }

  // A growth: those of its steps the card gave are kept, the limit stays, the next request asks for one more.
  Check(ClusterBudget{.mapped = 384 * MB, .limit = 16384 * MB}.Target(136 * MB, 855 * MB, 0) == 512 * MB, "target: clusters waiting, one step a request");
  // On paper: what nothing stands in for whole, 695.3 MB in 6 steps; a set without sizes one step beside it; the plants' bytes (1,500 MB known) one step.
  const ClusterBudget running = {.mapped = 512 * MB, .limit = 16384 * MB};
  Check(running.Target(700 * MB, 0, 696 * MB) == 768 * MB && running.Target(300 * MB, 855 * MB, 300 * MB) == 640 * MB && running.Target(1500 * MB, 0, 300 * MB) == 640 * MB
            && ClusterBudget{.mapped = 512 * MB, .limit = 700 * MB}.Target(800 * MB, 0, 800 * MB) == 700 * MB,
        "target: after the opening, whole for what nothing stands in for");
  Check(ClusterBudget{.mapped = 640 * MB, .limit = 16384 * MB, .grown = 128 * MB}.Target(700 * MB, 0, 600 * MB) == 640 * MB, "target: asked again in one request");
  ClusterBudget growing = {.mapped = 128 * MB, .limit = 2100 * MB, .all_steps = true};
  Check(growing.StepsTo(2100 * MB) == 16 && growing.StepsTo(128 * MB) == 0 && growing.StepsTo(0) == 0 && growing.StepsTo(129 * MB) == 1, "growth: its steps");
  growing.TakeSteps(2048 * MB, 5);
  Check(growing.mapped == 768 * MB && growing.refused && growing.limit == 2100 * MB && growing.grown == 640 * MB, "growth: the steps before a refusal");
  growing.grown = 0;
  Check(growing.Target(1500 * MB, 0, 1500 * MB) == 896 * MB && growing.Target(0, 0, 0) == 128 * MB, "growth: one step after a refusal");
  growing.TakeSteps(896 * MB, 0);
  Check(growing.mapped == 768 * MB && growing.refused && growing.Target(1500 * MB, 0, 1500 * MB) == 896 * MB, "growth: refused again, asked again");
  growing.TakeSteps(896 * MB, 1);
  growing.grown = 0;
  Check(growing.mapped == 896 * MB && !growing.refused && growing.Target(5000 * MB, 0, 0) == 2100 * MB, "growth: whole again after a step");
  growing.TakeSteps(2100 * MB, 10);
  Check(growing.mapped == 2100 * MB && !growing.refused, "growth: a last step cut by the limit");
  growing.limit = 1000 * MB;
  growing.TakeSteps(growing.Target(5000 * MB, 0, 0), 0);
  Check(growing.mapped == 2100 * MB && !growing.refused, "growth: a limit that fell takes nothing back");

  // The compare: good places in any order, then each of its four tests.
  const std::vector<uint32_t> real = {1000, 200, 500};
  const std::vector<uint32_t> sizes = {1024, 256, 500};
  const std::vector<uint64_t> places = {512, 0, 1536};
  const auto counts = [](const PlaceFaults& faults) {
    return std::array{faults.too_large, faults.overlapping, faults.past_budget, faults.misaligned, faults.first_cluster};
  };
  Check(counts(ComparePlaces(places, real, sizes, 2036)) == std::array{0u, 0u, 0u, 0u, UINT32_MAX}, "compare: good places");
  Check(counts(ComparePlaces(places, std::vector<uint32_t>{1000, 257, 0}, sizes, 2036)) == std::array{2u, 0u, 0u, 0u, 1u}, "compare: larger than asked, and no size");
  Check(counts(ComparePlaces(std::vector<uint64_t>{128, 0, 1536}, real, sizes, 2036)) == std::array{0u, 1u, 0u, 0u, 0u}, "compare: an overlap");
  Check(counts(ComparePlaces(places, real, sizes, 2035)) == std::array{0u, 0u, 1u, 0u, 2u}, "compare: past the budget");
  Check(counts(ComparePlaces(std::vector<uint64_t>{512, 0, uint64_t{0} - 128}, real, sizes, 2036)) == std::array{0u, 0u, 1u, 0u, 2u}, "compare: before the buffer");
  Check(counts(ComparePlaces(std::vector<uint64_t>{520, 0, 1664}, real, sizes, 4096)) == std::array{0u, 0u, 0u, 1u, 0u}, "compare: between two blocks");
  Check(counts(ComparePlaces(std::vector<uint64_t>{0, 0, 0}, real, sizes, 4096))[1] == 2, "compare: places never copied");
  Check(counts(ComparePlaces(std::vector<uint64_t>{0, 1024}, std::vector<uint32_t>{1000, 200}, std::vector<uint32_t>{1100, 256}, 4096)) == std::array{0u, 1u, 0u, 0u, 1u},
        "compare: the size asked for reaches into the next, the real one doesn't");
  Check(counts(ComparePlaces(std::vector<uint64_t>{0, 1024}, std::vector<uint32_t>{1100, 200}, std::vector<uint32_t>{1000, 256}, 4096)) == std::array{1u, 1u, 0u, 0u, 0u},
        "compare: the real size reaches into the next, the one asked for doesn't");
  Check(counts(ComparePlaces(std::vector<uint64_t>{0, 128, 384}, std::vector<uint32_t>{1000, 100, 100}, std::vector<uint32_t>{1000, 100, 100}, 4096))
            == std::array{0u, 2u, 0u, 0u, 1u},
        "compare: two inside a third");
  Check(counts(ComparePlaces(std::vector<uint64_t>{0, 1024, 1920}, std::vector<uint32_t>{1000, 1000, 9088}, std::vector<uint32_t>{1000, 1000, 9088}, 1 << 20))
            == std::array{0u, 1u, 0u, 0u, 2u},
        "compare: the built run one block early");
  // The room in clusters: a 12 GB card's limit is one for both runs, where sea1 wants 200,478 and 6,000.
  Check(GrownRoom(73728, 206478, 131072) == 131072 && GrownRoom(131072, 206478, 131072) == 131072, "room: within the card's limit");
  Check(GrownRoom(16384, 12288, CLUSTER_LIMIT) == 16384 && GrownRoom(16384, 12289, CLUSTER_LIMIT) == 24576, "room: grown past three quarters only, half again");
  Check(GrownRoom(16384, 100000, CLUSTER_LIMIT) == 139264, "room: a third more than wanted");
  Check(GrownRoom(32768, 30000, 40000) == 40000, "room: a limit between two steps");
  // The second try leaves the sixteenth that plants standing still wait for; the exact room doesn't.
  for (const uint32_t wanted : {55927u, 90022u, 200000u, 400000u}) {
    const uint32_t room = SecondRoom(wanted, CLUSTER_LIMIT);
    Check(wanted + (room / 16) <= room && room < GrownRoom(32768, wanted, CLUSTER_LIMIT), "room: the second try lets still plants sway again");
  }
  Check(SecondRoom(55927, CLUSTER_LIMIT) == 65536 && ExactRoom(55927, CLUSTER_LIMIT) == 57344 && 55927 + (57344 / 16) > 57344, "room: exactly what is wanted keeps them still");
  // What a request asks for, on paper: 171,000 needed are 172,032 in steps; 571,000 wanted 761,856, or no more than the worker still may.
  const auto asks = [](const RoomQuestion& question, uint32_t asked, uint32_t least) { return question.asked == asked && question.least == least; };
  Check(asks(AskForRoom(139264, 571000, 171000, CLUSTER_LIMIT, CLUSTER_LIMIT), 761856, 172032) && asks(AskForRoom(139264, 171000, 171000, CLUSTER_LIMIT, CLUSTER_LIMIT), 229376, 172032)
            && asks(AskForRoom(139264, 171000, 171000, CLUSTER_LIMIT, 172032), 172032, 172032) && asks(AskForRoom(139264, 171000, 171000, CLUSTER_LIMIT, 100000), 172032, 172032)
            && asks(AskForRoom(139264, 171000, 171000, 150000, 150000), 150000, 150000) && AskForRoom(172032, 571000, 171000, CLUSTER_LIMIT, 172032).asked == 172032
            && AskForRoom(172032, 571000, 171000, CLUSTER_LIMIT, 100000).asked <= 172032,
        "room: what is needed, whatever was refused ahead of it");
  // The heaps of 1,024 tiles made in the request for one step of 2,048, one heap free, a room on the worker: 46, 97 and 145 MB that bring
  // 1, 2 and 3 heaps. One each; counted twice it would be 2, 3 and 4.
  for (const auto [room_tiles, heaps] : {std::pair{736u, 1u}, std::pair{1552u, 2u}, std::pair{2320u, 3u}}) {
    const auto made = [&](uint64_t brings) { return (TilesKept(0, room_tiles, brings) + 2048 - 1024 + 1023) / 1024; };
    Check(made(heaps * 1024) == 1 && made(0) == heaps + 1, "heaps: a room's on the worker are not made again");
  }
  Check(TilesKept(100, 736, 512) == 324 && TilesKept(100, 736, 0) == 836, "heaps: the free tiles a room on the worker counts on stay its");
  // A 12 GB card, 326 known soldiers of 1,000: 131 have room, 290 MB, 72 clusters are left for the plants.
  {
    RequestCount many;
    many.placed = {.clusters = 326000, .known = uint64_t{326} * 18137};
    many.swaying = {.clusters = 100000, .known = 1000000, .waiting_clusters = 50000};
    const ClusterMemory memory = MemoryFor(many, {.clusters = 131000, .blocks = 131 * 18137}, 0, 0, 131072, 131072, MOST_BLOCKS);
    Check(memory.needed == 304121216 && memory.known == 304121216 + (72 * MOST_BYTES) && memory.needed_waiting == 0 && memory.waiting == 72 * MOST_BYTES,
          "memory: none for a soldier the limit leaves out");
    many.placed.waiting_clusters = 50;
    const ClusterMemory waits = MemoryFor(many, {.clusters = 131000, .blocks = 131 * 18137}, 0, 5000, 131072, 131072, MOST_BLOCKS);
    Check(waits.needed == 304126216 && waits.needed_waiting == 50 * MOST_BYTES && waits.known == waits.needed + (22 * MOST_BYTES) && waits.waiting == 72 * MOST_BYTES,
          "memory: a set without sizes before the plants");
    // The plants' room refused past 131,060: 10 of the 72 are left for them beside the 50 without sizes; past 100,000 none.
    const ClusterMemory refused = MemoryFor(many, {.clusters = 131000, .blocks = 131 * 18137}, 0, 5000, 131072, 131060, MOST_BLOCKS);
    const ClusterMemory none = MemoryFor(many, {.clusters = 131000, .blocks = 131 * 18137}, 0, 5000, 131072, 100000, MOST_BLOCKS);
    Check(refused.needed == waits.needed && refused.needed_waiting == waits.needed_waiting && refused.known == refused.needed + (10 * MOST_BYTES)
              && none.known == none.needed && none.waiting == 50 * MOST_BYTES,
          "memory: none for plants whose room was refused");
  }
  // No memory for a growth: asked again after 60 frames, then 120, then drawn. The planted forms ask each frame, never forget a refusal,
  // take no step meanwhile, one only, all in one frame, ask again for a refused one each frame, or end the count, or the plants' own, with a step.
  {
    enum class Form : uint8_t { WAITS,
                                EACH_FRAME,
                                COUNT_KEPT,
                                NO_STEPS,
                                ONE_STEP,
                                STEPS_AT_ONCE,
                                STEPS_FOREVER,
                                PART_ENDS_COUNT,
                                STEP_ENDS_AHEAD };
    struct Card {
      uint32_t free_from = 0;  // the first frame with memory for a growth
      uint32_t fits = CLUSTER_LIMIT;
      uint32_t limit = CLUSTER_LIMIT;
      uint32_t needed_from = 0;  // the first frame that needs any
    };
    struct Told {
      std::vector<uint32_t> asked;                       // the frames that asked for room for all
      std::vector<std::pair<uint32_t, uint32_t>> rooms;  // the frame of each growth, its room
      uint32_t drawn = 0;                                // the first frame with room for all
      uint32_t tries = 0;                                // how often the card was asked, for steps too
      AllocationRetry needed;                            // cluster_needed_retry_, cluster_ahead_retry_
      AllocationRetry ahead;
    };
    // The helper's request (grow_now, without the worker): `needed` of the `wanted` clusters have nothing to stand in for them.
    const auto told = [&](Form form, uint64_t wanted, uint64_t needed, const Card& card, uint32_t start, uint32_t frames) {
      Told result = {.needed = {.frame = start}, .ahead = {.frame = start}};
      uint32_t room = 32768;
      for (uint32_t frame = start; frame != start + frames; ++frame) {
        const uint32_t now = frame - start;
        for (bool again = true; again && room < wanted;) {
          const RoomQuestion question = AskForRoom(room, wanted, (now < card.needed_from) ? 0 : needed, result.needed.Limit(frame, room, card.limit),
                                                   (result.ahead.Waits(frame) ? room : card.limit));
          if (question.asked <= room) break;
          ++result.tries;
          const bool spare = question.asked > question.least;
          if (question.asked >= wanted && (result.asked.empty() || result.asked.back() != now)) {
            result.asked.push_back(now);
          }
          if (now < card.free_from || question.asked > card.fits) {
            AllocationRetry& retry = (spare ? result.ahead : result.needed);
            retry.Refused(frame, room, question.asked);
            if (form == Form::NO_STEPS) {
              retry.step_frame = retry.frame;
            }
            if (form == Form::STEPS_FOREVER) {
              retry.step_frame = frame + 1;
            }
            if (form == Form::EACH_FRAME) {
              retry.frame = frame + 1;
            }
            again = spare && question.least > room;
            continue;
          }
          room = question.asked;
          result.rooms.emplace_back(now, room);
          if (form == Form::COUNT_KEPT) continue;
          result.needed.Given(frame);
          if (form == Form::ONE_STEP) {
            result.needed.step_frame = result.needed.frame;
          }
          if (form == Form::STEPS_AT_ONCE) {
            result.needed.step_frame = frame;
          }
          if (form == Form::PART_ENDS_COUNT) {
            result.needed.failures = 0;
          }
          if (spare && (!result.needed.Waits(frame) || form == Form::STEP_ENDS_AHEAD)) {
            result.ahead.failures = 0;
          }
        }
        if (room >= wanted && result.drawn == 0) {
          result.drawn = now;
        }
      }
      return result;
    };
    const std::vector<uint32_t> twice = {0, 60, 180};
    // Memory from the 101st frame on. Plants with a still copy, then soldiers, then both over the frame number's end.
    const Card later = {.free_from = 100};
    for (const auto [needed, start] : {std::pair{uint64_t{0}, 1u}, std::pair{uint64_t{100000}, 1u}, std::pair{uint64_t{0}, UINT32_MAX - 100}, std::pair{uint64_t{100000}, UINT32_MAX - 100}}) {
      const Told waits = told(Form::WAITS, 100000, needed, later, start, 400);
      Check(waits.asked == twice && waits.drawn == 180 && waits.needed.failures == 0 && waits.ahead.failures == 0, "retry: refused twice, asked after 60 frames, then 120, then drawn");
      Check(told(Form::EACH_FRAME, 100000, needed, later, start, 400).asked != twice, "retry: a question each frame isn't seen");
      const Told kept = told(Form::COUNT_KEPT, 100000, needed, later, start, 400);
      Check(kept.needed.failures + kept.ahead.failures != 0, "retry: a count that memory doesn't end isn't seen");
      const Told never = told(Form::WAITS, 100000, needed, {.free_from = UINT32_MAX}, start, 12000);
      Check(never.asked == std::vector<uint32_t>{0, 60, 180, 420, 900, 1860, 3780, 7620, 11460} && never.rooms.empty() && never.drawn == 0, "retry: 3,840 frames at most");
      Check(never.tries == ((needed != 0) ? 27 : 9), "retry: one refused step a wait");
    }
    // 200,000 soldiers' clusters, the card holds 150,000: 262,144 and 204,800 are refused, then 8,192 more come each frame up to 147,456;
    // the 15th step is refused, the one after the wait too.
    const Card short_card = {.fits = 150000, .limit = 262144};
    std::vector<std::pair<uint32_t, uint32_t>> steps;
    for (uint32_t step = 1; step <= 14; ++step) steps.emplace_back(step, 32768 + (step * 8192));
    for (const uint32_t start : {1u, UINT32_MAX - 5}) {
      Check(told(Form::WAITS, 200000, 200000, short_card, start, 100).rooms == steps, "retry: a step a frame for soldiers meanwhile");
    }
    Check(told(Form::NO_STEPS, 200000, 200000, short_card, 1, 100).rooms != steps, "retry: no step meanwhile isn't seen");
    Check(told(Form::ONE_STEP, 200000, 200000, short_card, 1, 100).rooms != steps, "retry: one step a wait isn't seen");
    Check(told(Form::STEPS_AT_ONCE, 200000, 200000, short_card, 1, 100).rooms != steps, "retry: all steps in one frame aren't seen");
    Check(told(Form::WAITS, 200000, 0, short_card, 1, 100).rooms.empty(), "retry: plants with a still copy wait with what they have");
    Check(told(Form::STEPS_FOREVER, 100000, 100000, {.free_from = UINT32_MAX}, 1, 12000).tries > 10000, "retry: a card asked each frame isn't seen");
    // Memory from the second frame on, a card's limit of 100,000 clusters between two steps: the last step ends there.
    const Told limited = told(Form::WAITS, 200000, 200000, {.free_from = 1, .limit = 100000}, 1, 50);
    Check(limited.rooms.size() == 9 && limited.rooms.back() == std::pair{9u, 100000u}, "retry: no step past the card's limit");
    // One step more is wanted and refused: it is not asked for again before the wait ends.
    Check(told(Form::WAITS, 40000, 40000, {.fits = 32768, .limit = 40960}, 1, 60).tries == 1, "retry: a refused step isn't asked for twice");
    // The short card for 1,000 frames: a room that came during the wait doesn't shorten the next one.
    const std::vector<uint32_t> doubled = {0, 60, 180, 420, 900};
    Check(told(Form::WAITS, 200000, 200000, short_card, 1, 1000).asked == doubled, "retry: the wait doubles beside steps");
    Check(told(Form::PART_ENDS_COUNT, 200000, 200000, short_card, 1, 1000).asked != doubled, "retry: a count ended by a step isn't seen");
    // Plants refused at the first frame, 100,000 soldiers' clusters at the 31st, memory from the next one on: at the 61st the soldiers still wait for all
    // of theirs, the plants ask, get five steps and are refused at 147,456: a second time, so 120 frames.
    const Card plants_first = {.free_from = 31, .fits = 150000, .limit = 262144, .needed_from = 30};
    const std::vector<uint32_t> plants = {0, 185};
    for (const uint32_t start : {1u, UINT32_MAX - 40}) {
      Check(told(Form::WAITS, 200000, 100000, plants_first, start, 240).asked == plants, "retry: a step beside waiting soldiers doesn't end the plants' count");
    }
    Check(told(Form::STEP_ENDS_AHEAD, 200000, 100000, plants_first, 1, 240).asked != plants, "retry: the plants' count ended by a step isn't seen");
    // Soldiers refused, a step came to 106,496, then the worker's second try is refused: the step after it ends the steps of this wait; one for more
    // repaired clusters alone (the same room), or one that a request has made itself meanwhile, doesn't. Planted: each refusal told as a step's.
    const auto next_step = [](uint32_t start, uint32_t refused, bool planted) {
      constexpr uint32_t ROOM = 106496;
      AllocationRetry needed = {.frame = start};
      needed.Refused(start, ROOM - CLUSTER_STEP, 200000);
      needed.Given(start + 1);
      if (needed.RefusedStep(start + 2, ROOM, refused) || planted) {
        needed.Refused(start + 2, ROOM, refused);
      }
      return needed.Limit(start + 3, ROOM, CLUSTER_LIMIT) - ROOM;
    };
    for (const uint32_t start : {1u, UINT32_MAX - 1}) {
      Check(next_step(start, 114688, false) == 0, "retry: the worker's refused step ends the steps");
      Check(next_step(start, 106496, false) == CLUSTER_STEP, "retry: more repairs refused on the worker end no steps");
      Check(next_step(start, 98304, false) == CLUSTER_STEP, "retry: a refused room that was made meanwhile ends no steps");
      Check(!AllocationRetry{.frame = start}.RefusedStep(start, 106496, 114688), "retry: the second try for plants alone begins no wait of the soldiers'");
    }
    Check(next_step(1, 106496, true) == 0 && next_step(1, 98304, true) == 0, "retry: a refusal of repairs told as a step's isn't seen");
    // The soldiers of a refused room left before it was asked for again: the count ends behind the wait, not in it, and the next refusal waits 60 frames.
    for (const uint32_t start : {1u, UINT32_MAX - 30}) {
      AllocationRetry gone = {.frame = start};
      gone.Refused(start, 32768, 200000);
      gone.NotWanted(start + 59);
      Check(gone.failures == 1, "retry: a wait goes on though nobody wants the room now");
      gone.NotWanted(start + 60);
      Check(gone.failures == 0, "retry: a refused room that nobody wants is forgotten behind its wait");
      gone.Refused(start + 500, 32768, 200000);
      Check(gone.Waits(start + 559) && !gone.Waits(start + 560), "retry: the refusal behind it is a first one");
    }
    // While what nothing stands in for waits, nothing is asked; while only the growth ahead of need waits, exactly what is needed.
    Check(AskForRoom(172032, 571000, 200000, 172032, CLUSTER_LIMIT).asked == 172032 && asks(AskForRoom(172032, 200000, 200000, CLUSTER_LIMIT, 172032), 204800, 204800),
          "retry: soldiers ask beside waiting plants");
  }
  {
    ClusterBudget inside = {.mapped = 512 * MB, .limit = 2048 * MB};
    Check(!inside.GrowsInside(false, 512 * MB) && inside.GrowsInside(false, (512 * MB) + 1) && inside.GrowsInside(true, 0), "growth: inside for what nothing stands in for");
    inside.refused = true;
    Check(!inside.GrowsInside(true, 600 * MB), "growth: refused, on the worker");
  }
  // The count: each draw in its run, a set without sizes among those still waiting, captured grass from the first one on that may find no UVs.
  RequestCount count;
  const ClusterPlaces asked_places = {.first_blocks = {0, 10}, .blocks = 24, .asked = true, .settled = true};
  count.AddDraw(asked_places, 6, 3, true, false);
  count.AddDraw(asked_places, 4, 2, true, true);
  count.AddDraw(WorstPlaces(2, MOST_BLOCKS), 2, 1, true, false);
  count.AddDraw(asked_places, 8, 4, false, false);
  Check(count.templated == 12 && count.placed.clusters == 8 && count.swaying.clusters == 4 && count.built == 8 && count.placed.known == 72 && count.swaying.known == 48 && count.placed.waiting_clusters == 2
            && count.swaying.waiting_clusters == 0,
        "count: the draws' runs and blocks");
  ClusterPlaces refused_places = WorstPlaces(2, MOST_BLOCKS);
  refused_places.settled = true;
  RequestCount refused_count;
  refused_count.AddDraw(refused_places, 2, 1, true, false);
  Check(refused_count.placed.known == 2 * MOST_BLOCKS && refused_count.placed.waiting_clusters == 0, "count: a set whose question was refused waits for nothing");
  count.AddCapture(129, 128);
  count.AddCapture(85, 85);
  Check(count.built == 8 && count.captured == 4, "count: the captures' clusters, their last ones partial");
  Check(count.BuiltTriangles(12, 128) == (8 * 128) + 129 + 85 && count.BuiltTriangles(2, 128) == 256 && RequestCount{}.BuiltTriangles(1, 85) == 85,
        "count: the triangles of the run from triangles, never more than its clusters hold, never fewer than one's");
}

// A capture's clusters (R-3644): at most 85 triangles, every triangle in one, and never two things in one. As many as were counted for the room.
void TestThings() {
  constexpr uint32_t DYNAMIC = dlaa_bridge::RT_DYNAMIC;
  constexpr uint32_t MOST = dlaa_bridge::RT_CAPTURE_CLUSTER_TRIANGLES;
  // The capture's clusters; `size`: a thing's triangles, as the test knows them.
  const auto cut = [](uint32_t flags, uint32_t told, uint32_t triangles, uint32_t size) {
    const std::string name = std::format("things: {} triangles, {} told, flags {}", triangles, told, flags);
    const uint32_t thing = ThingTriangles(flags, told);
    Check(thing != 0 && thing <= UINT16_MAX, name + ": the word has no room for a thing's triangles");
    uint32_t first = 0;
    uint64_t clusters = 0;
    while (first < triangles) {
      const uint32_t count = CapturedClusterTriangles(first, triangles, thing);
      if (count == 0 || count > MOST || count > triangles - first) {
        Check(false, std::format("{}: a cluster of {} at {}", name, count, first));
        return uint64_t{0};
      }
      if (first / size != (first + count - 1) / size) {
        Check(false, std::format("{}: two things in the cluster at {}", name, first));
        return uint64_t{0};
      }
      first += count;
      ++clusters;
    }
    RequestCount counted;
    counted.AddCapture(triangles, thing);
    Check(counted.captured == clusters, std::format("{}: {} clusters counted, {} cut", name, counted.captured, clusters));
    return clusters;
  };
  // A rope, a cluster's most and one more, a man of Shogun 2's, Warhammer III's lightest and heaviest, the word's most. The last thing cut short too.
  for (const uint32_t size : {1u, 2u, 8u, 64u, 84u, 85u, 86u, 170u, 171u, 193u, 3667u, 65535u}) {
    for (const uint32_t things : {1u, 2u, 7u}) {
      for (const uint32_t missing : {0u, size / 2}) {
        const uint64_t clusters = cut(DYNAMIC, size, (size * things) - missing, size);
        const uint64_t whole = (size + MOST - 1) / MOST;
        Check(clusters == (whole * (things - 1)) + ((size - missing + MOST - 1) / MOST), std::format("things: {} of {} triangles, {} missing: {} clusters", things, size, missing, clusters));
      }
    }
  }
  // Not told, a thing past the word, a placed mesh's count of instances: one row. Far trees: their quads, whatever is told.
  for (const auto& [flags, told] : {std::pair{DYNAMIC, 0u}, std::pair{DYNAMIC, 65536u}, std::pair{DYNAMIC, 70000u}, std::pair{DYNAMIC | dlaa_bridge::RT_INSTANCED, 7u},
                                    std::pair{dlaa_bridge::RT_INSTANCED, 7u}, std::pair{0u, 7u}}) {
    Check(cut(flags, told, 5000, 5000) == 59, std::format("things: {} told with flags {} is not one row", told, flags));
  }
  Check(cut(DYNAMIC | dlaa_bridge::RT_SCATTERED, 0, 500, 2) == 250 && cut(DYNAMIC | dlaa_bridge::RT_SCATTERED, 400, 500, 2) == 250, "things: far trees' quads");
  // The largest recorded sea battle: a cluster a rope; as one row its clusters hold up to eleven.
  uint64_t clusters = 0;
  uint32_t triangles = 0;
  for (const auto& [corners, ropes] : tw_test::FLEET) {
    const uint32_t size = corners - 2;
    triangles += size * ropes;
    clusters += cut(DYNAMIC, size, size * ropes, size);
  }
  Check(triangles == tw_test::FLEET_TRIANGLES && clusters == tw_test::FLEET_ROPES, std::format("things: {} ropes in {} clusters", tw_test::FLEET_ROPES, clusters));
  std::printf("things %llu clusters for %u ropes, as one row %llu\n", static_cast<unsigned long long>(clusters), tw_test::FLEET_ROPES,
              static_cast<unsigned long long>(cut(DYNAMIC, 0, triangles, triangles)));
}

// ---- The planted faults ----

struct Planted {
  const char* name = nullptr;
  Fault fault = Fault::NONE;
  Rule rule = Rule::WRITER;
  Mode mode = Mode::BUDGET;
  uint64_t limit = 64 * ClusterBudget::STEP_BYTES;
  ArgumentsLayout rooms = {.room = 16384};
  void (*scene)(Model*) = nullptr;
  bool (*met)(const Model& good) = nullptr;  // the good code met what the scene is for
  bool from_triangles = false;               // the scene has no templates
};

void Repeat(Model* model, uint32_t times, const Frame& frame) {
  for (uint32_t time = 0; time < times; ++time) model->Request(frame);
}

void JumpAfterOpening(Model* model) {
  model->Send(1, 1000);
  Repeat(model, 3, {.draws = {{1, 100}}, .captures = 20000, .ask_and_wait = true});
  Repeat(model, 3, {.draws = {{1, 260}}, .captures = 20000, .opening = false, .room_held = true});
}

void SeaOn12GB(Model* model) {
  model->cluster_limit = 131072;
  model->Send(1, 1000);
  model->Send(2, 100);
  Repeat(model, 5, {.draws = {{1, 197, true}, {2, 10}}, .captures = 957, .ask_and_wait = true});
}

const std::vector<Planted> PLANTED = {
    {
        .name = "M1 every size halved (sums)",
        .fault = Fault::SIZES_HALVED,
        .rule = Rule::OVERLAP,
        .scene = [](Model* model) {
          model->Send(1, 300);
          Repeat(model, 5, {.draws = {{1, 4}}});
        },
    },
    {
        .name = "M2 old sizes kept when templates come again (a re-bake)",
        .fault = Fault::OLD_SIZES_KEPT,
        .rule = Rule::OVERLAP,
        .scene = [](Model* model) {
          model->Send(1, 300);
          Repeat(model, 4, {.draws = {{1, 4}}});
          model->Rebake(1);
          Repeat(model, 5, {.draws = {{1, 4}}});
        },
    },
    {
        .name = "offsets copied only by a request that draws",
        .fault = Fault::OFFSETS_ONLY_WITH_DRAWS,
        .rule = Rule::WRITER,
        .scene = [](Model* model) {
          model->Send(1, 300);
          Repeat(model, 3, {.draws = {{1, 4}}});
          Repeat(model, 1, {});
          Repeat(model, 2, {.draws = {{1, 4}}});
        },
    },
    {
        .name = "offsets' words taken before the answer of the same request",
        .fault = Fault::OFFSETS_TAKEN_EARLY,
        .rule = Rule::OVERLAP,
        .scene = [](Model* model) {
          model->Send(1, 300);
          Repeat(model, 2, {.draws = {{1, 4}}, .opening = true, .ask_and_wait = true});
        },
    },
    {
        .name = "M6 instances behind the last request's run from triangles (captures)",
        .fault = Fault::INSTANCES_AT_LAST_START,
        .rule = Rule::OVERLAP,
        .scene = [](Model* model) {
          model->Send(1, 100);
          Repeat(model, 4, {.draws = {{1, 2}}});
          Repeat(model, 2, {.draws = {{1, 40}}, .captures = 2000});
        },
    },
    {
        .name = "M6 the same, in the check switch's compare",
        .fault = Fault::INSTANCES_AT_LAST_START,
        .rule = Rule::COMPARE,
        .mode = Mode::CHECK,
        .scene = [](Model* model) {
          model->Send(1, 100);
          Repeat(model, 4, {.draws = {{1, 2}}});
          Repeat(model, 2, {.draws = {{1, 40}}, .captures = 2000});
        },
    },
    // The card's memory for 40,000 clusters at their real size; all of them wait for a new one, in the same count.
    {
        .name = "M7 growth by counts (growth, a jump)",
        .fault = Fault::GROWTH_BY_COUNTS,
        .rule = Rule::MAPPED,
        .scene = [](Model* model) {
          model->Send(1, 100);
          Repeat(model, 4, {.draws = {{1, 10}}});
          Repeat(model, 1, {.draws = {{1, 400}}});
          model->Rebake(1);
          Repeat(model, 5, {.draws = {{1, 400}}});
        },
    },
    {
        .name = "M8 draws let in past the budget (a jump)",
        .fault = Fault::DRAWS_PAST_BUDGET,
        .rule = Rule::MAPPED,
        .scene = [](Model* model) {
          model->Send(1, 100);
          model->Request({.draws = {{1, 10}}, .opening = false});
          Repeat(model, 4, {.draws = {{1, 10}, {1, 400}}, .opening = false});
        },
    },
    // No M9 (places behind the built arguments): the rooms grow before the compact pass now, so nothing moves under it.
    // B is the set sent anew under A's key (another key is refused before the request is looked at).
    {
        .name = "M10 template_request not compared (A dropped, B on its first place, A's answer)",
        .fault = Fault::REQUEST_NOT_COMPARED,
        .rule = Rule::WRITER,
        .scene = [](Model* model) {
          model->Send(1, 300);
          model->Request({.draws = {{1, 4}}});
          const uint32_t place_of_a = model->sets.at(1).template_first;
          model->Send(1, 300);
          model->Request({});
          Repeat(model, 1, {.draws = {{1, 4}}});
          Check(model->sets.at(1).template_first == place_of_a, "M10's scene: B has A's first place");
          Repeat(model, 4, {.draws = {{1, 4}}});
        },
    },
    {
        .name = "M11 captures without the byte limit (the templated run fills the budget)",
        .fault = Fault::CAPTURES_WITHOUT_LIMIT,
        .rule = Rule::OVERLAP,
        .limit = 2 * ClusterBudget::STEP_BYTES,
        .scene = [](Model* model) {
          model->Send(1, 100);
          Repeat(model, 5, {.draws = {{1, 1000}}, .captures = 20000});
        },
        .met = [](const Model& good) { return good.coverage.captures_left_out != 0; },
    },
    {
        .name = "M12 old read-back used after a refused GET_SIZES (slot 0: answered in 1, refused in 4)",
        .fault = Fault::REFUSED_ANSWER_READ,
        .rule = Rule::WRITER,
        .scene = [](Model* model) {
          model->Send(1, 300);
          Repeat(model, 3, {.draws = {{1, 4}}});
          model->Send(2, 300);
          model->Request({.draws = {{1, 4}, {2, 4}}, .refuse_sizes = true});
          Repeat(model, 4, {.draws = {{1, 4}, {2, 4}}});
        },
    },
    {
        .name = "M13 check mode in the reduced room (budget 1/3 of count x most)",
        .fault = Fault::CHECK_IN_REDUCED_ROOM,
        .rule = Rule::MAPPED,
        .mode = Mode::CHECK,
        .scene = [](Model* model) {
          model->Send(1, 100);
          Repeat(model, 4, {.draws = {{1, 10}}});
          Repeat(model, 2, {.draws = {{1, 800}}});
        },
    },
    {
        .name = "M14 the EXPLICIT answer taken for the whole room (room 8,192)",
        .fault = Fault::ANSWER_AS_WHOLE_ROOM,
        .rule = Rule::OVERLAP,
        .mode = Mode::CHECK,
        .rooms = {.room = 8192},
        .scene = [](Model* model) {
          model->Send(1, 100);
          Repeat(model, 5, {.draws = {{1, 60}}, .captures = 100});
        },
    },
    {
        .name = "M15 GET_SIZES asked with geometry number 0",
        .fault = Fault::ASKED_WITH_NUMBER_0,
        .rule = Rule::NUMBER,
        .scene = [](Model* model) {
          model->Send(1, 300);
          Repeat(model, 5, {.draws = {{1, 4}}});
        },
    },
    {
        .name = "M16 no wait between places and instantiate",
        .fault = Fault::NO_WAIT_FOR_PLACES,
        .rule = Rule::WAIT,
        .scene = [](Model* model) {
          model->Send(1, 300);
          Repeat(model, 2, {.draws = {{1, 4}}, .sway = true});
        },
    },
    {
        .name = "M16 no wait between templates and GET_SIZES",
        .fault = Fault::NO_WAIT_FOR_TEMPLATES,
        .rule = Rule::WAIT,
        .scene = [](Model* model) {
          model->Send(1, 300);
          Repeat(model, 2, {.draws = {{1, 4}}});
        },
    },
    {
        .name = "R1 a batch taken for count x one (captures fill the budget)",
        .fault = Fault::BATCH_AS_COUNT_TIMES_ONE,
        .rule = Rule::OVERLAP,
        .limit = 2 * ClusterBudget::STEP_BYTES,
        .scene = [](Model* model) {
          model->Send(1, 100);
          Repeat(model, 4, {.draws = {{1, 100}}});
          Repeat(model, 2, {.draws = {{1, 100}}, .captures = 60000});
        },
    },
    {
        .name = "R2 a batch taken for count x one (the check switch's own room)",
        .fault = Fault::BATCH_AS_COUNT_TIMES_ONE,
        .rule = Rule::OVERLAP,
        .mode = Mode::CHECK,
        .scene = [](Model* model) {
          model->Send(1, 100);
          Repeat(model, 2, {.draws = {{1, 10}}, .captures = 100});
        },
    },
    {
        .name = "R3 every size asked of the set's first template",
        .fault = Fault::ASKED_OF_FIRST_TEMPLATE,
        .rule = Rule::OVERLAP,
        .scene = [](Model* model) {
          model->Send(1, 300);
          Repeat(model, 5, {.draws = {{1, 4}}});
        },
    },
    {
        .name = "R4 instances one block early",
        .fault = Fault::INSTANCES_ONE_BLOCK_EARLY,
        .rule = Rule::OVERLAP,
        .scene = [](Model* model) {
          model->Send(1, 100);
          Repeat(model, 4, {.draws = {{1, 2}}});
          Repeat(model, 2, {.draws = {{1, 40}}, .captures = 2000});
        },
    },
    {
        .name = "R4 the same, in the check switch's compare",
        .fault = Fault::INSTANCES_ONE_BLOCK_EARLY,
        .rule = Rule::COMPARE,
        .mode = Mode::CHECK,
        .scene = [](Model* model) {
          model->Send(1, 100);
          Repeat(model, 5, {.draws = {{1, 2}}, .captures = 100});
        },
    },
    {
        .name = "R5 built run between two blocks",
        .fault = Fault::BUILT_BETWEEN_BLOCKS,
        .rule = Rule::ALIGNED,
        .scene = [](Model* model) {
          model->Send(1, 100);
          Repeat(model, 5, {.draws = {{1, 2}}, .captures = 100});
        },
    },
    // 13,000 clusters for 12,288 template places: the second set stays in the built run, in front of the first one's instance.
    {
        .name = "R6 built most of the captures alone though a set is in the run",
        .fault = Fault::BUILT_MOST_OF_CAPTURES,
        .rule = Rule::OVERLAP,
        .scene = [](Model* model) {
          model->Send(1, 10000);
          model->Send(2, 3000);
          Repeat(model, 5, {.draws = {{1, 1}, {2, 1}}, .captures = 1000});
        },
    },
    {
        .name = "R7 no wait before the offsets' copy",
        .fault = Fault::NO_WAIT_BEFORE_OFFSETS,
        .rule = Rule::TRANSITION,
        .scene = [](Model* model) {
          model->Send(1, 300);
          Repeat(model, 5, {.draws = {{1, 4}}});
        },
    },
    {
        .name = "R8 no wait before the compact pass writes the arguments",
        .fault = Fault::NO_WAIT_BEFORE_COMPACT,
        .rule = Rule::TRANSITION,
        .scene = [](Model* model) {
          model->Send(1, 300);
          Repeat(model, 5, {.draws = {{1, 4}}});
        },
    },
    {
        .name = "R9 no wait between the compact pass and the captures' copy",
        .fault = Fault::NO_WAIT_AFTER_COMPACT,
        .rule = Rule::TRANSITION,
        .scene = [](Model* model) {
          model->Send(1, 300);
          Repeat(model, 2, {.draws = {{1, 4}}, .captures = 100});
        },
    },
    {
        .name = "R10 no wait between two calls with the same scratch",
        .fault = Fault::NO_WAIT_FOR_SCRATCH,
        .rule = Rule::OVERWRITE,
        .scene = [](Model* model) {
          model->Send(1, 300);
          Repeat(model, 2, {.draws = {{1, 4}}, .captures = 100});
        },
    },
    {
        .name = "R11 freed template places given out at once (the card two requests behind)",
        .fault = Fault::FREED_AT_ONCE,
        .rule = Rule::FREED,
        .scene = [](Model* model) {
          model->Send(1, 300);
          Repeat(model, 5, {.draws = {{1, 4}}, .gpu_behind = 2});
          model->Rebake(1);
          Repeat(model, 5, {.draws = {{1, 4}}, .gpu_behind = 2});
        },
    },
    {
        .name = "R12 sizes asked though the templates' build was refused",
        .fault = Fault::REFUSED_TEMPLATES_ASKED,
        .rule = Rule::WRITER,
        .scene = [](Model* model) {
          model->Send(1, 300);
          Repeat(model, 4, {.draws = {{1, 4}}, .captures = 100});
          model->Send(2, 300);
          model->Request({.draws = {{1, 4}, {2, 4}}, .captures = 100, .refuse_templates = true});
          Repeat(model, 4, {.draws = {{1, 4}, {2, 4}}, .captures = 100});
        },
    },
    {
        .name = "R13 the opening's answer read before the card gave it (C3b)",
        .fault = Fault::NO_WAIT_FOR_ANSWER,
        .rule = Rule::WAIT,
        .scene = [](Model* model) {
          model->Send(1, 300);
          Repeat(model, 2, {.draws = {{1, 4}}, .ask_and_wait = true});
        },
    },
    {
        .name = "R14 a UAV barrier where the opening's answer needs the fence (C3b)",
        .fault = Fault::BARRIER_FOR_ANSWER,
        .rule = Rule::WAIT,
        .scene = [](Model* model) {
          model->Send(1, 300);
          Repeat(model, 2, {.draws = {{1, 4}}, .ask_and_wait = true});
        },
    },
    {
        .name = "R15 a slot's answer read without its fence (barriers lie between)",
        .fault = Fault::NO_FENCE_AT_RETURN,
        .rule = Rule::WAIT,
        .scene = [](Model* model) {
          model->Send(1, 300);
          Repeat(model, 5, {.draws = {{1, 4}}});
        },
    },
    {
        .name = "S1 RT_UNIT's start taken before the other draws are done",
        .fault = Fault::UNITS_START_EARLY,
        .rule = Rule::OVERLAP,
        .scene = [](Model* model) {
          model->Send(1, 100);
          model->Send(2, 70);
          Repeat(model, 2, {.draws = {{1, 3}, {2, 5, true}, {1, 4}, {2, 2, true}}, .captures = 100});
        },
    },
    {
        .name = "S2 the opening's list before the templates' pool is mapped",
        .fault = Fault::OPENING_BEFORE_POOLS,
        .rule = Rule::MAPPED,
        .scene = [](Model* model) {
          model->Send(1, 300);
          Repeat(model, 2, {.draws = {{1, 4}}, .ask_and_wait = true});
        },
    },
    // Set 1's old templates are read last by request 4 and given back; the own list of request 5 would say that is over, and set 2 takes
    // their places in request 6.
    {
        .name = "S3 the opening's list at the request's own fence value (the card two requests behind)",
        .fault = Fault::OPENING_AT_REQUEST_FENCE,
        .rule = Rule::FREED,
        .scene = [](Model* model) {
          model->Send(1, 300);
          Repeat(model, 4, {.draws = {{1, 4}}, .ask_and_wait = true, .gpu_behind = 2});
          model->Rebake(1);
          Repeat(model, 1, {.draws = {{1, 4}}, .ask_and_wait = true, .gpu_behind = 2});
          model->Send(2, 300);
          Repeat(model, 4, {.draws = {{1, 4}, {2, 4}}, .ask_and_wait = true, .gpu_behind = 2});
        },
    },
    {
        .name = "S4 the count made before the opening's answer (its templates refused)",
        .fault = Fault::COUNTED_BEFORE_ANSWER,
        .rule = Rule::COUNTED,
        .scene = [](Model* model) {
          model->Send(1, 300);
          Repeat(model, 3, {.draws = {{1, 4}}, .captures = 100, .ask_and_wait = true});
          model->Send(2, 300);
          Repeat(model, 2, {.draws = {{1, 4}, {2, 4}}, .captures = 100, .ask_and_wait = true, .refuse_templates = true});
        },
        .met = [](const Model& good) { return good.coverage.captures_left_out == 0 && good.coverage.draws_left_out == 0; },
    },
    // A 12 GB card's limit; sea1's clusters.
    {
        .name = "S6 the rooms grown without the card's limit (131,072, 200,478 wanted)",
        .fault = Fault::GROWN_PAST_LIMIT,
        .rule = Rule::RESERVED,
        .scene = [](Model* model) {
          model->cluster_limit = 131072;
          model->Send(1, 366);
          model->Send(2, 252);
          Repeat(model, 5, {.draws = {{1, 547}, {2, 1}}, .captures = 24});
        },
        .met = [](const Model& good) { return good.rooms.room == 131072 && good.coverage.draws_left_out != 0; },
    },
    // 128 MB: two draws of a mesh of 60 MB with a crowd of 100 MB between them would leave its second draw no room.
    {
        .name = "S7 a mesh's later draws not promised their bytes",
        .fault = Fault::PROMISED_LEFT_OUT,
        .rule = Rule::WHOLE_MESH,
        .limit = ClusterBudget::STEP_BYTES,
        .scene = [](Model* model) {
          model->Send(1, 100);
          model->Send(2, 100);
          Repeat(model, 5, {.draws = {{1, 5, false, true}, {2, 5, false, true}, {1, 5, false, true}}, .ask_and_wait = true});
          Repeat(model, 5, {.draws = {{1, 200, false, true}, {2, 200, false, true}, {1, 200, false, true}}, .ask_and_wait = true});
        },
        .met = [](const Model& good) { return good.coverage.swaying != 0 && good.coverage.standing_still != 0; },
    },
    {
        .name = "S7b a mesh sways in the bytes of the grass without a still copy behind it",
        .fault = Fault::GRASS_OWED_NOTHING,
        .rule = Rule::WHOLE_MESH,
        .limit = ClusterBudget::STEP_BYTES,
        .scene = [](Model* model) {
          model->Send(1, 100);
          model->Send(2, 100);
          Repeat(model, 5, {.draws = {{1, 200, false, true, true}, {2, 300, false, false, true}, {1, 200, false, true, true}}, .ask_and_wait = true});
          std::printf("grass  %llu clusters in five requests, %llu plants' draws sway, %llu stand still\n", model->coverage.placed, model->coverage.swaying,
                      model->coverage.standing_still);
        },
        .met = [](const Model& good) { return good.coverage.standing_still == 10 && good.coverage.draws_left_out == 0; },
    },
    {
        .name = "S8 a plant sways in the room of the soldiers behind it",
        .fault = Fault::OWED_LEFT_OUT,
        .rule = Rule::PLANTS_LAST,
        .limit = ClusterBudget::STEP_BYTES,
        .scene = [](Model* model) {
          model->Send(1, 100);
          model->Send(2, 100);
          Repeat(model, 5, {.draws = {{1, 200, false, true}, {2, 400}}, .ask_and_wait = true});
        },
        .met = [](const Model& good) { return good.coverage.standing_still != 0 && good.coverage.draws_left_out == 0; },
    },
    // A 57,344 limit: a mesh of 2 x 20,000 and 30,000 of grass between its draws.
    {
        .name = "S9 the same by count",
        .fault = Fault::GRASS_OWED_NOTHING,
        .rule = Rule::WHOLE_MESH,
        .scene = [](Model* model) {
          model->cluster_limit = 57344;
          model->Send(1, 100);
          model->Send(2, 100);
          Repeat(model, 5, {.draws = {{1, 200, false, true, true}, {2, 300, false, false, true}, {1, 200, false, true, true}}, .ask_and_wait = true});
        },
        .met = [](const Model& good) { return good.coverage.standing_still == 10 && good.coverage.draws_left_out == 0; },
    },
    // 128 MB hold 11 of 12 soldiers of 11 MB; the plant behind them would fit in what is left.
    {
        .name = "S8b a plant sways in the gap a left-out soldier is too large for",
        .fault = Fault::GAP_TO_PLANTS,
        .rule = Rule::PLANTS_LAST,
        .limit = ClusterBudget::STEP_BYTES,
        .scene = [](Model* model) {
          model->Send(1, 5000);
          model->Send(2, 100);
          Repeat(model, 5, {.draws = {{1, 12}, {2, 5, false, true}}, .ask_and_wait = true});
        },
        .met = [](const Model& good) { return good.coverage.standing_still == 5 && good.coverage.draws_left_out == 5; },
    },
    // 384 MB hold 60 known soldiers; 100 of a new model stand in front of them, 855 MB while their sizes are away.
    {
        .name = "S10 a new model in front pushes the known soldiers out",
        .fault = Fault::NEW_SET_FIRST,
        .rule = Rule::KNOWN_FIRST,
        .limit = 128 * ClusterBudget::STEP_BYTES,
        .scene = [](Model* model) {
          model->Send(1, 1000);
          Repeat(model, 8, {.draws = {{1, 60}}, .ask_and_wait = true});
          model->Send(2, 1000);
          Repeat(model, 5, {.draws = {{2, 100}, {1, 60}}, .opening = false});
        },
        .met = [](const Model& good) { return good.coverage.draws_left_out != 0; },
    },
    // The same by count: at a limit of 90,112 the known 60,000 and 30 of the new.
    {
        .name = "S10b the same at the card's limit of clusters",
        .fault = Fault::NEW_SET_FIRST,
        .rule = Rule::KNOWN_FIRST,
        .limit = 128 * ClusterBudget::STEP_BYTES,
        .scene = [](Model* model) {
          model->cluster_limit = 90112;
          model->Send(1, 1000);
          model->Send(2, 1000);
          Repeat(model, 8, {.draws = {{1, 60}, {2, 100}}, .ask_and_wait = true});
          model->Rebake(2);
          Repeat(model, 5, {.draws = {{2, 100}, {1, 60}}, .opening = false});
        },
        .met = [](const Model& good) { return good.coverage.draws_left_out != 0; },
    },
    // The templates refused for the session, 30,000 captures. On paper 57,344 - 30,000 hold 20,000 of soldiers and not the next 10,000; the
    // plant of 2,000 behind them would fit in the 7,344 that are left.
    {
        .name = "S8c the same in the run from triangles",
        .fault = Fault::GAP_TO_PLANTS,
        .rule = Rule::PLANTS_LAST,
        .limit = 128 * ClusterBudget::STEP_BYTES,
        .scene = [](Model* model) {
          model->cluster_limit = 57344;
          model->Send(1, 1000);
          model->Send(2, 1000);
          model->Send(3, 100);
          model->Request({.draws = {{1, 1, true}}, .refuse_templates = true});
          Repeat(model, 5, {.draws = {{1, 20, true}, {2, 10, true}, {3, 20, false, true}}, .captures = 30000, .ask_and_wait = true});
        },
        .met = [](const Model& good) { return good.coverage.captures_left_out == 0 && good.coverage.draws_left_out == 5 && good.coverage.standing_still == 5; },
        .from_triangles = true,
    },
    // A 12 GB card's limit: 40,000 of soldiers and 30,000 captures are there, then 20 plants of 10,000 come into view: six have room.
    {
        .name = "S11 the plants' clusters push captures out of the room",
        .fault = Fault::PLANTS_BEFORE_CAPTURES,
        .rule = Rule::PLANTS_LAST,
        .limit = 128 * ClusterBudget::STEP_BYTES,
        .scene = [](Model* model) {
          model->cluster_limit = 131072;
          model->Send(1, 1000);
          Frame frame = {.draws = {{1, 40}}, .captures = 30000, .ask_and_wait = true};
          Repeat(model, 2, frame);
          for (uint64_t key = 2; key < 22; ++key) {
            model->Send(key, 100);
            frame.draws.push_back({.set = key, .instances = 100, .still_copy = true});
          }
          Repeat(model, 5, frame);
        },
        .met = [](const Model& good) {
          return good.coverage.captures_left_out == 0 && good.coverage.draws_left_out == 0 && good.coverage.swaying == 30 && good.coverage.standing_still == 70;
        },
    },
    // The templates refused for the session: 20 plants of 2,000 clusters from triangles in front of 30,000 captures. On paper
    // 57,344 - 30,000 leave room for 13 plants.
    {
        .name = "S11b plants from triangles push captures out of the run",
        .fault = Fault::CAPTURES_OWED_NOTHING,
        .rule = Rule::PLANTS_LAST,
        .limit = 128 * ClusterBudget::STEP_BYTES,
        .scene = [](Model* model) {
          model->cluster_limit = 57344;
          Frame frame = {.captures = 30000, .ask_and_wait = true};
          for (uint64_t key = 1; key < 21; ++key) {
            model->Send(key, 100);
            frame.draws.push_back({.set = key, .instances = 20, .still_copy = true});
          }
          model->Send(21, 100);
          model->Request({.draws = {{21, 1, true}}, .refuse_templates = true});
          Repeat(model, 5, frame);
        },
        .met = [](const Model& good) { return good.coverage.captures_left_out == 0 && good.coverage.standing_still == 5 * 7; },
        .from_triangles = true,
    },
    // The same limit, 40,000 of soldiers, 30,000 captures and 80,000 of grass that is captured every frame: 61,000 of it have room. On
    // paper: 131,072 - 40,000 - 30,000 = 61,072. With the grass first 11,072 are left for the captures.
    {
        .name = "S12 the grass without a still copy pushes captures out of the room",
        .fault = Fault::GRASS_BEFORE_CAPTURES,
        .rule = Rule::CAPTURES_BEFORE_GRASS,
        .limit = 128 * ClusterBudget::STEP_BYTES,
        .scene = [](Model* model) {
          model->cluster_limit = 131072;
          model->Send(1, 1000);
          model->Send(2, 100);
          Repeat(model, 5, {.draws = {{1, 40}, {2, 800, false, false, true}}, .captures = 30000, .ask_and_wait = true});
          std::printf("grass  %llu clusters from templates and %llu captures left out in five requests\n", model->coverage.placed, model->coverage.captures_left_out);
        },
        .met = [](const Model& good) { return good.coverage.captures_left_out == 0 && good.coverage.placed == 5 * (40000 + 61000); },
    },
    // A 12 GB card's limit and a sea battle's clusters: 197 soldiers of 1,000, the ground's last ten pieces of 100 behind them, 957 of sails
    // and ropes. On paper: 131,072 - 1,000 - 957 leave room for 129 soldiers.
    {
        .name = "S14 the soldiers' clusters push the sails out of the room",
        .fault = Fault::SOLDIERS_BEFORE_REST,
        .rule = Rule::REST_BEFORE_SOLDIERS,
        .limit = 128 * ClusterBudget::STEP_BYTES,
        .scene = SeaOn12GB,
        .met = [](const Model& good) { return good.coverage.captures_left_out == 0 && good.coverage.draws_left_out == 5 && good.coverage.placed == 5 * (129000 + 1000); },
    },
    {
        .name = "S14b they leave no room for the ground behind them",
        .fault = Fault::REST_OWED_NOTHING,
        .rule = Rule::REST_BEFORE_SOLDIERS,
        .limit = 128 * ClusterBudget::STEP_BYTES,
        .scene = SeaOn12GB,
        .met = [](const Model& good) { return good.coverage.captures_left_out == 0 && good.coverage.draws_left_out == 5; },
    },
    // The same by memory: 256 MB for 457 MB of soldiers.
    {
        .name = "S14c the soldiers' bytes push the sails out",
        .fault = Fault::SOLDIERS_BYTES_FIRST,
        .rule = Rule::REST_BEFORE_SOLDIERS,
        .limit = 2 * ClusterBudget::STEP_BYTES,
        .scene = [](Model* model) {
          model->Send(1, 1000);
          model->Send(2, 100);
          Repeat(model, 5, {.draws = {{1, 197, true}, {2, 10}}, .captures = 957, .ask_and_wait = true});
        },
        .met = [](const Model& good) { return good.coverage.captures_left_out == 0 && good.coverage.draws_left_out == 5; },
    },
    // The templates refused for the session, so all is built from triangles: 40 draws of grass in front of 40 of soldiers, 1,000 clusters
    // each, room for half. On paper 57,344 - 40,000 leave room for 17 draws of grass.
    {
        .name = "S14d grass from triangles pushes the soldiers behind it out",
        .fault = Fault::SOLDIERS_OWED_NOTHING,
        .rule = Rule::SOLDIERS_BEFORE_GRASS,
        .limit = 128 * ClusterBudget::STEP_BYTES,
        .scene = [](Model* model) {
          model->cluster_limit = 57344;
          model->Send(1, 100);
          model->Send(2, 100);
          model->Request({.draws = {{1, 1, true}}, .refuse_templates = true});
          Frame frame = {.ask_and_wait = true};
          frame.draws.assign(40, Draw{.set = 2, .instances = 10, .grass = true});
          frame.draws.insert(frame.draws.end(), 40, Draw{.set = 1, .instances = 10, .unit = true});
          Repeat(model, 5, frame);
        },
        .met = [](const Model& good) { return good.coverage.draws_left_out == 5 * 23 && good.coverage.built == 5 * 57000; },
        .from_triangles = true,
    },
    // After the opening 260 soldiers of 1,000 clusters come where 100 stood, 20,000 captures behind them.
    {
        .name = "S13 the room for them from the worker, a request late",
        .fault = Fault::ROOM_FROM_WORKER,
        .rule = Rule::INSIDE_THE_FRAME,
        .limit = 128 * ClusterBudget::STEP_BYTES,
        .scene = JumpAfterOpening,
        .met = [](const Model& good) { return good.coverage.draws_left_out == 0 && good.coverage.captures_left_out == 0; },
    },
    {
        .name = "S13b their memory from the worker, a request late",
        .fault = Fault::BYTES_FROM_WORKER,
        .rule = Rule::INSIDE_THE_FRAME,
        .limit = 128 * ClusterBudget::STEP_BYTES,
        .scene = JumpAfterOpening,
        .met = [](const Model& good) { return good.coverage.draws_left_out == 0 && good.coverage.captures_left_out == 0; },
    },
    // The card has memory for a room of 180,224: 171,000 clusters fit, a third more doesn't.
    {
        .name = "S13c a nearly full card asked once, with a third to spare",
        .fault = Fault::ROOM_ASKED_ONCE,
        .rule = Rule::INSIDE_THE_FRAME,
        .limit = 128 * ClusterBudget::STEP_BYTES,
        .scene = [](Model* model) {
          model->Send(1, 1000);
          model->Send(2, 1000);
          Repeat(model, 3, {.draws = {{1, 100}, {2, 1, false, true}}, .captures = 1000, .ask_and_wait = true});
          Repeat(model, 3, {.draws = {{1, 170}, {2, 400, false, true}}, .captures = 1000, .opening = false, .room_held = true, .room_most = 180224});
        },
        .met = [](const Model& good) {
          return good.coverage.draws_left_out == 0 && good.coverage.captures_left_out == 0 && good.coverage.rooms_asked_again == 1 && good.rooms.room == 172032;
        },
    },
    // Clusters with a garbage triangle, 256 of them repaired at most.
    {
        .name = "G1 the repaired clusters' room not among the bytes used: one soldier more than fits",
        .fault = Fault::REPAIRS_NOT_IN_USED,
        .rule = Rule::MAPPED,
        .limit = ClusterBudget::STEP_BYTES,
        .rooms = {.room = 16384, .repairs = REPAIR_STEP},
        .scene = [](Model* model) {
          model->Send(1, 300);
          Repeat(model, 6, {.draws = {{1, 1000}}, .bad_clusters = 3});
        },
        .met = [](const Model& good) { return good.coverage.repaired == 18 && good.coverage.draws_left_out == 6; },
    },
    {
        .name = "G2 the run from triangles given the whole budget",
        .fault = Fault::BUILT_SHARE_OF_ALL,
        .rule = Rule::MAPPED,
        .limit = ClusterBudget::STEP_BYTES,
        .rooms = {.room = 16384, .repairs = REPAIR_STEP},
        .scene = [](Model* model) {
          model->Send(1, 300);
          Repeat(model, 6, {.draws = {{1, 4}}, .captures = 40000, .bad_clusters = 3});
        },
        .met = [](const Model& good) { return good.coverage.repaired != 0 && good.coverage.captures_left_out != 0; },
    },
    {
        .name = "G3 no wait between the templates' call and the repaired clusters'",
        .fault = Fault::NO_WAIT_BEFORE_REPAIR,
        .rule = Rule::OVERWRITE,
        .rooms = {.room = 16384, .repairs = REPAIR_STEP},
        .scene = [](Model* model) {
          model->Send(1, 300);
          Repeat(model, 2, {.draws = {{1, 4}}, .captures = 100, .bad_clusters = 300});
        },
        .met = [](const Model& good) { return good.coverage.repaired == 512; },
    },
    {
        .name = "G4 the repaired clusters' call before the templates'",
        .fault = Fault::REPAIRED_FIRST,
        .rule = Rule::OVERLAP,
        .rooms = {.room = 16384, .repairs = REPAIR_STEP},
        .scene = [](Model* model) {
          model->Send(1, 300);
          Repeat(model, 2, {.draws = {{1, 4}}, .bad_clusters = 3});
        },
    },
    {
        .name = "G5 their count not put back to 0",
        .fault = Fault::NO_REPAIR_START,
        .rule = Rule::WRITER,
        .rooms = {.room = 16384, .repairs = REPAIR_STEP},
        .scene = [](Model* model) {
          model->Send(1, 300);
          Repeat(model, 2, {.draws = {{1, 4}}, .bad_clusters = 3});
        },
    },
    {
        .name = "G6 their call in a request of captures only",
        .fault = Fault::REPAIR_BEHIND_CAPTURES,
        .rule = Rule::WRITER,
        .rooms = {.room = 16384, .repairs = REPAIR_STEP},
        .scene = [](Model* model) {
          model->Send(1, 300);
          model->Request({.draws = {{1, 4}}, .bad_clusters = 3});
          model->Request({.captures = 100});
        },
    },
    {
        .name = "G7 their arguments where the last request's room had them",
        .fault = Fault::REPAIR_OF_LAST_ROOM,
        .rule = Rule::WRITER,
        .rooms = {.room = 16384, .repairs = REPAIR_STEP},
        .scene = [](Model* model) {
          model->Send(1, 300);
          model->Request({.draws = {{1, 4}}, .bad_clusters = 3});
          model->Request({.draws = {{1, 100}}, .bad_clusters = 3});
        },
        .met = [](const Model& good) { return good.rooms.room >= 30000 && good.rooms.repairs == REPAIR_STEP; },
    },
};

void TestPlanted() {
  for (const Planted& planted : PLANTED) {
    Model good(planted.mode, Fault::NONE, planted.limit, planted.rooms);
    planted.scene(&good);
    Check(good.machine.findings.empty(), std::format("{}: the good code has a fault: {}", planted.name,
                                                     good.machine.findings.empty() ? "" : good.machine.findings[0].text));
    Check((planted.from_triangles ? good.coverage.built : good.coverage.placed) != 0, std::format("{}: the good code draws nothing", planted.name));
    Check(planted.met == nullptr || planted.met(good), std::format("{}: the good code doesn't meet its scene", planted.name));
    Model bad(planted.mode, planted.fault, planted.limit, planted.rooms);
    planted.scene(&bad);
    if (bad.machine.findings.empty()) {
      Check(false, std::format("{}: NOT caught", planted.name));
      continue;
    }
    const Finding& first = bad.machine.findings[0];
    const bool own_rule = first.rule == planted.rule;
    Check(own_rule, std::format("{}: caught by another rule, not proven", planted.name));
    std::printf("%s %s\n       by %s\n       %s\n", own_rule ? "caught" : "OTHER ", planted.name, RULE_NAMES[static_cast<size_t>(first.rule)],
                first.text.c_str());
  }
}

// ---- A full card, and a battle's first requests ----

void TestFullCard() {
  constexpr uint64_t MB = 1ull << 20;
  struct Outcome {
    uint64_t placed = 0;  // of the template instances, in the last request
    uint64_t captures = 0;
    uint64_t mapped = 0;
    uint64_t refused = 0;
    uint32_t all_in = 0;
  };
  const auto last = [](Model* model, const Frame& frame) {
    const Coverage before = model->coverage;
    model->Request(frame);
    Check(model->machine.findings.empty(), std::format("full card: {}", model->machine.findings.empty() ? "" : model->machine.findings[0].text));
    return Outcome{.placed = model->coverage.placed - before.placed,
                   .captures = frame.captures - (model->coverage.captures_left_out - before.captures_left_out),
                   .mapped = model->budget.mapped,
                   .refused = model->coverage.refused_growths};
  };

  // 326,000 clusters wait for their size, 2,816 MB in the first request, on a card with 1,536 MB for them; 721 MB when settled.
  // Arm::ALL_STEPS: the growth's steps at once in the opening. `all_in`: the first request that holds every cluster.
  enum class Arm : uint8_t { ONE_STEP,
                             ALL_STEPS };
  const auto battle_start = [&](Arm arm, Fault fault, uint64_t steps_free, bool ask_and_wait, uint32_t freed_after) {
    Model model(Mode::BUDGET, fault, 128 * ClusterBudget::STEP_BYTES, {.room = 2 * CLUSTER_STEP});
    model.all_steps_in_opening = arm == Arm::ALL_STEPS;
    model.Send(1, 1000);
    Frame frame = {.draws = {{1, 326}}, .ask_and_wait = ask_and_wait};
    uint32_t all_in = 0;
    for (uint32_t request = 0; request < 11; ++request) {
      const uint64_t used = (model.budget.mapped / ClusterBudget::STEP_BYTES) - 1;
      frame.card_steps = (request >= freed_after) ? UINT64_MAX : steps_free - std::min(steps_free, used);
      frame.opening = request < 5;
      const uint64_t before = model.budget.mapped;
      const uint64_t left_out = model.coverage.draws_left_out;
      model.Request(frame);
      if (all_in == 0 && model.coverage.draws_left_out == left_out) all_in = request + 1;
      Check(arm == Arm::ALL_STEPS || model.budget.mapped <= before + ClusterBudget::STEP_BYTES,
            "full card: more than one step in a request");
    }
    Outcome outcome = last(&model, frame);
    outcome.all_in = all_in;
    return outcome;
  };
  // The expected numbers come from the rule on paper: a soldier's 1,000 clusters are 2,321,536 bytes, all 326 are 721.8 MB.
  // Request 4 has the sizes. A step after the opening, or after a refusal, takes two requests: asked in one, mapped in the next.
  const Outcome stepped = battle_start(Arm::ONE_STEP, Fault::NONE, 11, false, 100);
  Check(stepped.placed == 326000 && stepped.mapped == 896 * MB && stepped.refused == 0 && stepped.all_in == 5, "full card: one step a request ends at the real need");
  // Refused inside request 1, and to the worker in 3 and 4.
  const Outcome good = battle_start(Arm::ALL_STEPS, Fault::NONE, 11, false, 100);
  Check(good.placed == 326000 && good.mapped == 1536 * MB && good.refused == 3, "full card: a refused growth keeps its steps, all are in once the sizes are back");
  const Outcome one_piece = battle_start(Arm::ALL_STEPS, Fault::GROWTH_IN_ONE_PIECE, 11, false, 100);
  const Outcome waited = battle_start(Arm::ONE_STEP, Fault::NONE, 11, true, 100);
  Check(waited.placed == 326000 && waited.refused == 0 && waited.mapped == 896 * MB && waited.all_in == 5, "opening: sizes waited for, one step a request");
  const Outcome waited_at_once = battle_start(Arm::ALL_STEPS, Fault::NONE, 11, true, 100);
  Check(waited_at_once.placed == 326000 && waited_at_once.refused == 0 && waited_at_once.mapped == 896 * MB && waited_at_once.all_in == 1,
        "opening: sizes waited for, all steps at once");
  // Too little memory for a while: what was left out comes back; with the limit lowered it never does. Refused inside request 3,
  // and to the worker in 5, 6 and 7; requests 8, 10 and 12 map a step each on 384 MB.
  const Outcome back = battle_start(Arm::ONE_STEP, Fault::NONE, 2, false, 7);
  Check(back.placed == 326000 && back.mapped == 768 * MB && back.refused == 4, "full card: asked again after a refusal");
  const Outcome lowered = battle_start(Arm::ONE_STEP, Fault::LIMIT_LOWERED, 2, false, 7);
  Check(lowered.placed == 173000 && lowered.mapped == 384 * MB, "full card: the lowered limit isn't seen");
  Check(one_piece.placed == 57000 && one_piece.mapped == 128 * MB, "full card: a growth in one piece isn't seen");

  // 256 MB, 45,000 captures of 269 MB and 10,000 template clusters in 100 draws of 100.
  const auto crowded = [&](Fault fault) {
    Model model(Mode::BUDGET, fault, 2 * ClusterBudget::STEP_BYTES, {.room = 2 * CLUSTER_STEP});
    Frame frame = {.captures = 45000};
    for (uint64_t key = 1; key <= 100; ++key) {
      model.Send(key, 100);
      frame.draws.push_back({.set = key, .instances = 1});
    }
    Repeat(&model, 8, frame);
    return last(&model, frame);
  };
  const Outcome shared = crowded(Fault::NONE);
  // On paper: the 10,000 are 23,597,696 bytes, the rest of 256 MB holds 39,024 captures.
  Check(shared.placed == 10000 && shared.captures == 39024, "full card: one memory, the known template instances first, the captures get the rest");
  const Outcome starved = crowded(Fault::ALL_KEPT_FOR_BUILT);
  Check(starved.placed == 0, "full card: everything kept for the captures isn't seen");
  // The logged battle start (12-20, log 161711): 92,768 captured clusters in the first request, no template yet, 555 MB. On
  // paper 256, 384 and 512 MB hold 42,785, 64,178 and 85,570 of them.
  const auto logged_start = [](Arm arm) {
    Model model(Mode::BUDGET, Fault::NONE, 128 * ClusterBudget::STEP_BYTES, {.room = 2 * CLUSTER_STEP});
    model.all_steps_in_opening = arm == Arm::ALL_STEPS;
    std::array<uint64_t, 6> left_out = {};
    for (uint64_t& captures : left_out) {
      const uint64_t before = model.coverage.captures_left_out;
      model.Request({.captures = 92768});
      captures = model.coverage.captures_left_out - before;
    }
    Check(model.machine.findings.empty() && model.budget.mapped == 768 * MB, "logged battle start: its faults or its memory at the end");
    return left_out;
  };
  constexpr std::array<uint64_t, 6> STEPPED_START = {49983, 28590, 7198};
  Check(logged_start(Arm::ALL_STEPS) == std::array<uint64_t, 6>{}, "logged battle start: nothing left out with all steps at once");
  Check(logged_start(Arm::ONE_STEP) == STEPPED_START, "logged battle start: one step a request is whole at the 4th");
  // 326,000 clusters without sizes, 2,785.6 MB at their most, on a card that has them: all in at once; step by step only at request 4,
  // with their sizes.
  const Outcome unsized = battle_start(Arm::ALL_STEPS, Fault::NONE, 100, false, 100);
  const Outcome not_set = battle_start(Arm::ALL_STEPS, Fault::OPENING_STEP_BY_STEP, 100, false, 100);
  Check(unsized.all_in == 1 && unsized.mapped == 2816 * MB, "battle start without sizes: whole at once");
  Check(not_set.all_in == 4 && not_set.mapped == 896 * MB, "battle start without sizes: an opening that grows step by step isn't seen");
  std::printf("caught the opening one step a request: all in at request %u (all steps at once: %u)\n", not_set.all_in, unsized.all_in);
  // As many soldiers of one model, in one draw: 23,347,200 bytes.
  const Outcome one_model = [&] {
    Model model(Mode::BUDGET, Fault::NONE, 2 * ClusterBudget::STEP_BYTES, {.room = 2 * CLUSTER_STEP});
    model.Send(1, 100);
    const Frame frame = {.draws = {{1, 100}}, .captures = 45000};
    Repeat(&model, 8, frame);
    return last(&model, frame);
  }();
  Check(one_model.placed == 10000 && one_model.captures == 39064, "full card: a crowd of one model whole, the captures get the rest");
  // Up to 12 GB: one limit of 131,072 clusters for both runs. The logged start's captures take nearly all of it, then 100 soldiers of 1,200
  // clusters come and 6,000 captures stay.
  const auto one_limit = [&](Fault fault, uint32_t captures) {
    Model model(Mode::BUDGET, fault, 128 * ClusterBudget::STEP_BYTES, {.room = 2 * CLUSTER_STEP});
    model.cluster_limit = 131072;
    model.Send(1, 1200);
    model.Request({.captures = 92768});
    Check(model.coverage.captures_left_out == 0, "one limit: the logged start is whole");
    const Frame frame = {.draws = {{1, 100}}, .captures = captures, .ask_and_wait = true};
    Repeat(&model, 4, frame);
    return last(&model, frame);
  };
  const Outcome handed_over = one_limit(Fault::NONE, 6000);
  Check(handed_over.placed == 120000 && handed_over.captures == 6000, "one limit: the captures' room goes to the soldiers that come later");
  const Outcome both_short = one_limit(Fault::NONE, 40000);
  Check(both_short.placed == 120000 && both_short.captures == 11072, "one limit: both short, the soldiers first");
  // 100 known soldiers and 20,000 captures (341 MB, 512 mapped) in a room of 163,840, then 260 soldiers in one request after the opening.
  const auto sudden_crowd = [&](Fault fault, bool card_full, uint32_t requests) {
    Model model(Mode::BUDGET, fault, 128 * ClusterBudget::STEP_BYTES, {.room = 2 * CLUSTER_STEP});
    model.Send(1, 1000);
    Repeat(&model, 3, {.draws = {{1, 100}}, .captures = 20000, .ask_and_wait = true});
    Check(model.rooms.room == 163840 && model.budget.mapped == 512 * MB && model.coverage.captures_left_out == 0, "sudden crowd: what is there first");
    const Frame frame = {.draws = {{1, 260}}, .captures = 20000, .opening = false, .room_held = true, .room_refused = card_full, .card_steps = (card_full ? 0 : UINT64_MAX)};
    const Coverage before = model.coverage;
    Repeat(&model, requests, frame);
    return Outcome{.placed = model.coverage.placed - before.placed, .captures = (uint64_t{20000} * requests) - (model.coverage.captures_left_out - before.captures_left_out), .mapped = model.budget.mapped / MB};
  };
  // On paper: 260 x 2,321,536 + 125,479,936 bytes are 695.3 MB, so 768 at once; the step to spare (823.3, 896) comes from the worker, asked in
  // the second request and mapped in the third.
  const Outcome crowd = sudden_crowd(Fault::NONE, false, 1);
  const Outcome crowd_after = sudden_crowd(Fault::NONE, false, 3);
  Check(crowd.placed == 260000 && crowd.captures == 20000 && crowd.mapped == 768, "sudden crowd: all in, in the request that asks for them");
  Check(crowd_after.placed == 780000 && crowd_after.captures == 60000 && crowd_after.mapped == 896, "sudden crowd: and in the next two");
  // The card full: 163 soldiers have room and leave 840 clusters of it, 5 MB, to the captures.
  const Outcome crowd_refused = sudden_crowd(Fault::NONE, true, 1);
  Check(crowd_refused.placed == 163000 && crowd_refused.captures == 840, "sudden crowd: soldiers without room hold no bytes");
  const Outcome crowd_past_room = sudden_crowd(Fault::SOLDIERS_PAST_ROOM, true, 1);
  Check(crowd_past_room.placed == 163000 && crowd_past_room.captures == 0, "sudden crowd: bytes for soldiers past the room aren't seen");
  std::printf("sudden crowd   %llu of 260,000 soldiers' and %llu of 20,000 captures in at once, %llu MB\n"
              "caught bytes for soldiers past the room: %llu captures in (else %llu)\n",
              crowd.placed, crowd.captures, crowd.mapped, crowd_past_room.captures, crowd_refused.captures);
  // 100 known soldiers (232.5 MB with 1,000 captures, 384 mapped, a room of 139,264), then 200 plants of 1,000 clusters that have a still copy: the room
  // and the memory stay as they are in that request, the plants with room sway, the others stand still.
  const auto sudden_plants = [&](Fault fault, uint32_t soldiers, uint32_t plants) {
    Model model(Mode::BUDGET, fault, 128 * ClusterBudget::STEP_BYTES, {.room = 2 * CLUSTER_STEP});
    model.Send(1, 1000);
    model.Send(2, 1000);
    Repeat(&model, 3, {.draws = {{1, 100}, {2, 1, false, true}}, .captures = 1000, .ask_and_wait = true});
    Check(model.rooms.room == 139264 && model.budget.mapped == 384 * MB && model.coverage.standing_still == 0, "sudden plants: what is there first");
    const Frame frame = {.draws = {{1, soldiers}, {2, plants, false, true}}, .captures = 1000, .opening = false, .room_held = true};
    const Outcome outcome = last(&model, frame);
    return std::array<uint64_t, 4>{outcome.placed, outcome.captures, outcome.mapped / MB, model.rooms.room};
  };
  Check(sudden_plants(Fault::NONE, 100, 200) == std::array<uint64_t, 4>{100000, 1000, 384, 139264}, "sudden plants: a still copy stands in, no heap is made in the request");
  // 70 soldiers more beside 400 plants: a room for 171,000 clusters and a third, 229,376; for the plants too it would be 761,856.
  const std::array<uint64_t, 4> soldiers_and_plants = sudden_plants(Fault::NONE, 170, 400);
  const std::array<uint64_t, 4> room_for_both = sudden_plants(Fault::ROOM_FOR_PLANTS_TOO, 170, 400);
  Check(soldiers_and_plants == std::array<uint64_t, 4>{170000, 1000, 384, 229376}, "sudden plants: the room grows for the soldiers alone");
  Check(room_for_both[3] == 761856, "sudden plants: a room for the plants too isn't seen");
  std::printf("caught a room made in the request for the plants too: %llu clusters (else %llu)\n", room_for_both[3], soldiers_and_plants[3]);
  const std::array<uint64_t, 4> plants_in_frame = sudden_plants(Fault::PLANTS_IN_FRAME, 100, 200);
  Check(plants_in_frame[2] == 512, "sudden plants: memory made in the request isn't seen");
  std::printf("caught memory made in the request for plants that have a still copy: %llu MB\n", plants_in_frame[2]);
  // The same with memory for a room of 180,224 alone, so 172,032: 1,032 clusters are left for the plants, 391.2 MB with them and 519.2 with the
  // step to spare, 640 mapped. By the card's limit all 400 count, 1,268 and 1,396 MB, for plants that never come in.
  const auto refused_plants = [&](Fault fault) {
    Model model(Mode::BUDGET, fault, 128 * ClusterBudget::STEP_BYTES, {.room = 2 * CLUSTER_STEP});
    model.Send(1, 1000);
    model.Send(2, 1000);
    Repeat(&model, 3, {.draws = {{1, 100}, {2, 1, false, true}}, .captures = 1000, .ask_and_wait = true});
    const Frame frame = {.draws = {{1, 170}, {2, 400, false, true}}, .captures = 1000, .opening = false, .room_held = true, .room_most = 180224};
    Repeat(&model, 30, frame);
    const Outcome outcome = last(&model, frame);
    Check(outcome.placed >= 170000 && outcome.captures == 1000 && model.rooms.room == 172032, "refused plants: the soldiers are in");
    return outcome.mapped / MB;
  };
  const uint64_t refused_mapped = refused_plants(Fault::NONE);
  const uint64_t refused_uncut = refused_plants(Fault::BYTES_PAST_REFUSAL);
  Check(refused_mapped == 640, "refused plants: no memory for what gets no room");
  Check(refused_uncut == 1408, "refused plants: memory for what gets no room isn't seen");
  std::printf("caught memory for plants whose room was refused: %llu MB (else %llu)\n", refused_uncut, refused_mapped);
  // sea1's 200,454 clusters, no answer in time: at most 131,048 come in, so 1,120 MB are the most they can need.
  const auto late_start = [&](Fault fault) {
    Model model(Mode::BUDGET, fault, 128 * ClusterBudget::STEP_BYTES, {.room = 2 * CLUSTER_STEP});
    model.cluster_limit = 131072;
    model.Send(1, 366);
    model.Send(2, 252);
    return last(&model, {.draws = {{1, 547}, {2, 1}}, .captures = 24, .ask_and_wait = true, .answer_late = true}).mapped / MB;
  };
  const uint64_t late_mapped = late_start(Fault::NONE);
  const uint64_t late_uncut = late_start(Fault::BYTES_PAST_LIMIT);
  Check(late_mapped == 1152, "one limit: no memory for clusters it leaves out");
  Check(late_uncut == 1792, "one limit: memory for clusters it leaves out isn't seen");
  std::printf("one limit  131,072 clusters: %llu of 120,000 soldiers' and %llu of 6,000 captures in; sea1 without sizes: %llu MB (uncut %llu)\n",
              handed_over.placed, handed_over.captures, late_mapped, late_uncut);
  // A new model of 100 soldiers in a running battle: a step in each of the three requests its sizes are away, 854.5 MB at their most
  // beside 139.3 known. With them 353.5 MB are known, so no more is asked for.
  const Outcome joined = [&] {
    Model model(Mode::BUDGET, Fault::NONE, 128 * ClusterBudget::STEP_BYTES, {.room = 2 * CLUSTER_STEP});
    model.Send(1, 1000);
    Repeat(&model, 8, {.draws = {{1, 60}}, .ask_and_wait = true});
    Check(model.budget.mapped == 384 * MB, "running battle: what its first model holds");
    model.Send(2, 1000);
    const Frame frame = {.draws = {{1, 60}, {2, 100}}, .opening = false};
    Repeat(&model, 11, frame);
    return last(&model, frame);
  }();
  Check(joined.placed == 160000 && joined.mapped == 768 * MB, "running battle: a new model's growth");
  std::printf(
      "battle start  one step a request: all in at request %u (sizes waited for: %u), %llu MB; all steps at once: %u, %llu MB\n"
      "running battle: a new model of 100,000 clusters: 384 to %llu MB\n",
      stepped.all_in, waited.all_in, waited.mapped / MB, waited_at_once.all_in, waited_at_once.mapped / MB, joined.mapped / MB);
  std::printf(
      "full card  1,536 MB: %llu of 326,000 in, %llu MB mapped, %llu refused; sizes waited for: %llu MB, %llu refused\n"
      "           in one piece: %llu in; memory back after 7 requests: %llu in (limit lowered: %llu); 256 MB: %llu of 10,000 template clusters and %llu of "
      "45,000 captures in (all kept for the captures: %llu)\n",
      good.placed, good.mapped / MB, good.refused, waited.mapped / MB, waited.refused, one_piece.placed, back.placed, lowered.placed, shared.placed, shared.captures, starved.placed);

  // The opening's own list refused, or late: the worst case, then the sizes when the slot comes round.
  for (const bool late : {false, true}) {
    Model model(Mode::BUDGET, Fault::NONE, 64 * ClusterBudget::STEP_BYTES, {.room = 2 * CLUSTER_STEP});
    model.Send(1, 300);
    model.Request({.draws = {{1, 4}}, .ask_and_wait = true, .answer_late = late, .refuse_sizes = !late});
    Repeat(&model, 3, {.draws = {{1, 4}}, .ask_and_wait = true});
    Check(last(&model, {.draws = {{1, 4}}, .ask_and_wait = true}).placed == 1200 && model.sets.at(1).places.asked == late, "opening: a late answer is still taken, a refused one never");
  }
  Model model(Mode::BUDGET, Fault::NONE, 64 * ClusterBudget::STEP_BYTES, {.room = 2 * CLUSTER_STEP});
  model.Send(1, 300);
  Repeat(&model, 3, {.draws = {{1, 4}}, .opening = false, .ask_and_wait = true});
  Check(model.coverage.answers_waited_for == 0, "opening: no wait in a running frame");
}

// ---- Random requests ----

void TestRandom() {
  std::mt19937 random(25142514);  // the same requests at every run
  const auto below = [&](uint32_t end) { return static_cast<uint32_t>(random() % end); };
  constexpr std::array<Mode, 4> MODES = {Mode::BUDGET, Mode::BUDGET, Mode::BUDGET, Mode::CHECK};
  Coverage all;
  uint32_t rebakes = 0;
  uint32_t drops = 0;
  const int failures_before = failures;
  // Ten scenes with the arm (one step a request in the opening too), ten without, twice: in the first twenty the card refuses memory only
  // where the next request wants none. A scene is 50 requests; a request that can't be recorded ends one in the helper too (its list dropped
  // with it).
  for (uint32_t scene = 0; scene < 40; ++scene) {
    // (Half of the scenes with a budget repair clusters; the check switch leaves them all empty.)
    const bool repairs = scene % MODES.size() == 1 || scene % MODES.size() == 2;
    Model model(MODES[scene % MODES.size()], Fault::NONE, (2 + below(12)) * ClusterBudget::STEP_BYTES, {.room = 2 * CLUSTER_STEP, .repairs = repairs ? REPAIR_STEP : 0});
    model.all_steps_in_opening = (scene / 10) % 2 != 0;
    if (scene % 5 == 0) model.cluster_limit = 65536;
    uint64_t next_key = 1;
    for (uint32_t request = 0; request < 50; ++request) {
      for (uint32_t sent = below(4); sent != 0; --sent) model.Send(next_key++, 1 + below((below(12) == 0) ? 6000 : 400));
      while (model.sets.size() > 24) model.Drop(model.sets.begin()->first);
      const auto any = [&] { return std::next(model.sets.begin(), below(static_cast<uint32_t>(model.sets.size())))->first; };
      if (!model.sets.empty() && below(4) == 0) {
        ++rebakes;
        model.Rebake(any());
      }
      if (!model.sets.empty() && below(4) == 0) {
        ++drops;
        const uint64_t key = any();
        const uint32_t clusters = model.sets.at(key).clusters;
        model.Drop(key);
        if (below(2) == 0) model.Send(key, clusters);  // another set under its key, as large
      }
      Frame frame = {
          .captures = (below(3) == 0) ? 0 : below((below(6) == 0) ? 40000 : 3000),
          .opening = request < 10 || below(4) == 0,
          .room_held = below(2) == 0,
          .ask_and_wait = below(3) != 0,
          .answer_late = below(6) == 0,
          .sway = below(2) == 0,
          .refuse_templates = request > 30 && below(100) == 0,
          .refuse_sizes = below(8) == 0,
          .refuse_built = below(40) == 0,
          .bad_clusters = (request % 3) * 150,
          .card_steps = (below(8) == 0) ? below(3) : UINT64_MAX,
          .gpu_behind = below(3),
      };
      for (const auto& [key, set] : model.sets) {
        if (below(3) == 0) continue;
        const Draw draw = {.set = key, .instances = 1 + below((set.clusters > 400) ? 3 : 12), .unit = key % 3 == 0, .still_copy = key % 3 == 1};
        frame.draws.push_back(draw);
        if (below(4) == 0) frame.draws.push_back(draw);
      }
      const uint64_t mapped_before = model.budget.mapped;
      model.Request(frame);
      Check(model.all_steps_in_opening || model.budget.mapped <= mapped_before + ClusterBudget::STEP_BYTES,
            "random: more than one step in a request");
      Check(model.machine.findings.empty(), std::format("random scene {} request {}: {}", scene, request,
                                                        model.machine.findings.empty() ? "" : model.machine.findings[0].text));
      if (failures != failures_before) return;
    }
    const Coverage& met = model.coverage;
    all.requests += met.requests;
    all.placed += met.placed;
    all.placed_at_real_size += met.placed_at_real_size;
    all.growths += met.growths;
    all.refused_growths += met.refused_growths;
    all.growths_after_refusal += met.growths_after_refusal;
    all.draws_left_out += met.draws_left_out;
    all.captures_left_out += met.captures_left_out;
    all.standing_still += met.standing_still;
    all.swaying += met.swaying;
    all.unit_draws += met.unit_draws;
    all.answers_dropped += met.answers_dropped;
    all.answers_waited_for += met.answers_waited_for;
    all.answers_late += met.answers_late;
    all.refused_questions += met.refused_questions;
    all.refused_templates += met.refused_templates;
    all.refused_built += met.refused_built;
    all.pool_cuts += met.pool_cuts;
    all.repaired += met.repaired;
  }
  std::printf(
      "random %llu requests, 0 faults: %llu clusters placed (%llu at their real size), %llu growths, %llu refused, %llu after a refusal,\n"
      "       %llu draws and %llu captures left out, %llu plants still, %llu swaying, %llu unit draws, %llu answers waited for, %llu late, %llu too old,\n"
      "       refused: %llu questions, %llu template builds, %llu built runs; %llu pool cuts, %u re-bakes, %u drops; %llu clusters repaired\n",
      all.requests, all.placed, all.placed_at_real_size, all.growths, all.refused_growths, all.growths_after_refusal, all.draws_left_out,
      all.captures_left_out, all.standing_still, all.swaying, all.unit_draws, all.answers_waited_for, all.answers_late, all.answers_dropped, all.refused_questions, all.refused_templates,
      all.refused_built, all.pool_cuts, rebakes, drops, all.repaired);
  Check(all.requests == 2000 && all.placed_at_real_size != 0 && all.placed_at_real_size != all.placed && all.growths != 0 && all.refused_growths != 0
            && all.growths_after_refusal != 0 && all.draws_left_out != 0 && all.captures_left_out != 0 && all.standing_still != 0
            && all.swaying != 0 && all.unit_draws != 0 && all.answers_waited_for != 0
            && all.answers_late != 0 && all.answers_dropped != 0 && all.refused_questions != 0 && all.refused_templates != 0
            && all.refused_built != 0 && all.pool_cuts != 0 && all.repaired != 0,
        "random: not every case was met");
}

// ---- A step log ----

std::optional<std::vector<Step>> ReadLog(std::istream* log) {
  std::vector<Step> steps;
  for (std::string line; std::getline(*log, line);) {
    const size_t mark = line.find(STEP_MARK);
    if (mark == std::string::npos) continue;
    std::istringstream words(line.substr(mark + STEP_MARK.size()));
    std::string kind;
    Step step;
    words >> kind >> step.buffer >> step.first >> step.end >> step.writer;
    const auto name = std::ranges::find(STEP_NAMES, kind);
    if (!words || name == STEP_NAMES.end()) {
      std::printf("FAIL not a step: %s\n", line.c_str());
      return std::nullopt;
    }
    step.kind = static_cast<StepKind>(name - STEP_NAMES.begin());
    steps.push_back(std::move(step));
  }
  return steps;
}

std::vector<Finding> RunLog(const std::vector<Step>& steps) {
  Machine machine;
  for (const Step& step : steps) machine.Take(step);
  return std::move(machine.findings);
}

// The log made wrong, one way at a time: at each read, the write under it taken out, moved by its length or swapped with the
// read, the waits between them taken out (for the processor's reads also the fence alone); at each write, the waits since the
// last use of its bytes, and those on its buffer since a use in another state; each buffer's maps taken out; each CLAS write
// moved onto the one before it and off its block. All must be caught.
void SpoilLog(const std::vector<Step>& steps) {
  std::map<std::string, std::array<uint32_t, 2>> tried;  // by kind: spoiled logs, caught ones
  // `first`: the rule's finding is the first one (a wait taken out may break another rule before).
  const auto spoil = [&](const std::string& kind, size_t at, std::optional<Rule> rule, const std::vector<Step>& spoiled, bool first = true) {
    const std::vector<Finding> found = RunLog(spoiled);
    const bool caught = rule ? std::ranges::any_of(found.begin(), first ? found.begin() + std::min<ptrdiff_t>(std::ssize(found), 1) : found.end(),
                                                   [&](const Finding& finding) { return finding.rule == *rule; })
                             : !found.empty();
    auto& [count, caught_count] = tried[kind];
    ++count;
    caught_count += caught ? 1 : 0;
    Check(caught, std::format("spoiled log, {}: not caught at step {} ({})", kind, at, StepLine(steps[at])));
  };
  // The last step before `at` that `used` takes (none: `at`), and the log without the waits between them.
  const auto last_use = [&](size_t at, const auto& used) {
    for (size_t earlier = at; earlier != 0; --earlier) {
      if (used(steps[earlier - 1])) return earlier - 1;
    }
    return at;
  };
  const auto without_waits = [&](size_t from, size_t at, bool on_all) {
    std::vector<Step> spoiled;
    for (size_t index = 0; index < steps.size(); ++index) {
      const Step& step = steps[index];
      const bool between = index > from && index < at && step.kind == StepKind::WAIT && (step.buffer == steps[at].buffer || (on_all && step.buffer == STEP_ALL));
      if (!between) spoiled.push_back(step);
    }
    return spoiled;
  };
  const auto on_card = [](const Step& step) { return IsWrite(step) || step.kind == StepKind::READ; };
  std::optional<size_t> last_clas;
  for (size_t at = 0; at < steps.size(); ++at) {
    const Step& step = steps[at];
    if (step.first >= step.end) continue;
    if (step.kind == StepKind::MAP) {
      const bool used = std::any_of(steps.begin() + static_cast<ptrdiff_t>(at), steps.end(), [&](const Step& later) {
        return later.buffer == step.buffer && (IsWrite(later) || later.kind == StepKind::READ || later.kind == StepKind::HOST_READ) && later.first < later.end;
      });
      if (!used) continue;
      std::vector<Step> spoiled = steps;
      std::erase_if(spoiled, [&](const Step& other) { return other.kind == StepKind::MAP && other.buffer == step.buffer; });
      spoil("map out", at, Rule::MAPPED, spoiled);
    } else if (step.kind == StepKind::WRITE && step.buffer == STEP_CLAS) {
      if (step.writer == STEP_REPAIRED) {
        const size_t under = last_use(at, [&](const Step& earlier) { return earlier.writer == STEP_EMPTIED && earlier.first < step.end && earlier.end > step.first; });
        if (under != at) spoil("wait before a repair out", at, Rule::OVERWRITE, without_waits(under, at, true), false);
      }
      if (last_clas) {
        std::vector<Step> spoiled = steps;
        spoiled[at].first = steps[*last_clas].first;
        spoiled[at].end = spoiled[at].first + (step.end - step.first);
        spoil("result moved", at, Rule::OVERLAP, spoiled);
      }
      last_clas = at;
      std::vector<Step> spoiled = steps;
      spoiled[at].first += CLUSTER_BLOCK_BYTES / 2;
      spoil("result off its block", at, Rule::ALIGNED, spoiled);
    } else if (IsWrite(step)) {
      const size_t used = last_use(at, [&](const Step& earlier) {
        return on_card(earlier) && earlier.buffer == step.buffer && earlier.first < step.end && earlier.end > step.first;
      });
      if (used != at) spoil("wait before a write out", at, Rule::OVERWRITE, without_waits(used, at, true), false);
      const size_t other = last_use(at, [&](const Step& earlier) {
        return on_card(earlier) && StateOf(earlier) != StateOf(step) && earlier.buffer == step.buffer && earlier.first < earlier.end;
      });
      if (other != at) spoil("transition before a write out", at, Rule::TRANSITION, without_waits(other, at, false), false);
    } else if (step.kind == StepKind::READ || step.kind == StepKind::HOST_READ) {
      const size_t written = last_use(at, [&](const Step& earlier) {
        return IsWrite(earlier) && earlier.buffer == step.buffer && earlier.first < step.end && earlier.end > step.first;
      });
      std::vector<Step> spoiled = steps;
      spoiled.erase(spoiled.begin() + static_cast<ptrdiff_t>(written));
      spoil("write out", at, Rule::WRITER, spoiled);
      spoiled = steps;
      std::swap(spoiled[written], spoiled[at]);
      spoil("write and read swapped", at, Rule::WRITER, spoiled);
      spoiled = steps;
      const uint64_t bytes = steps[written].end - steps[written].first;
      spoiled[written].first += bytes;
      spoiled[written].end += bytes;
      spoil("write moved", at, std::nullopt, spoiled);
      spoil("wait out", at, Rule::WAIT, without_waits(written, at, true), false);
      if (step.kind == StepKind::HOST_READ) spoil("fence out", at, Rule::WAIT, without_waits(written, at, false), false);
    }
  }
  for (const auto& [kind, counts] : tried) std::printf("spoiled %-29s %u of %u caught\n", kind.c_str(), counts[1], counts[0]);
  for (const char* kind : {"map out", "write out", "write and read swapped", "write moved", "wait out", "wait before a write out", "transition before a write out",
                           "wait before a repair out"}) {
    Check(tried.contains(kind), std::format("spoiled log: no {}", kind));
  }
}

// The model's fourth request as a log: written, read back, run, spoiled. As it is after the opening, and in it (C3b's own list).
void TestLog() {
  for (const bool own_list : {false, true}) {
    Model model(Mode::BUDGET, Fault::NONE, 64 * ClusterBudget::STEP_BYTES, {.room = 2 * CLUSTER_STEP, .repairs = REPAIR_STEP});
    model.Send(1, 12);
    model.Send(2, 7);
    Repeat(&model, 3, {.draws = {{1, 3}}, .captures = 50, .ask_and_wait = own_list, .bad_clusters = 2});
    std::vector<Step> steps = model.Found();
    model.machine.record = &steps;
    model.Request({.draws = {{1, 3}, {2, 2}}, .captures = 50, .ask_and_wait = own_list, .sway = !own_list, .bad_clusters = 3});
    std::stringstream text("another line of the log\n", std::ios::in | std::ios::out | std::ios::ate);
    for (const Step& step : steps) text << "[TW ray tracing] " << StepLine(step) << '\n';
    const auto read = ReadLog(&text);
    Check(read && read->size() == steps.size(), "log: read back whole");
    if (!read) return;
    Check(std::ranges::any_of(*read, [](const Step& step) { return step.kind == StepKind::HOST_READ; }), "log: no answer read, so no fence taken out");
    const std::vector<Finding> found = RunLog(*read);
    Check(found.empty(), std::format("log: {}", found.empty() ? "" : found[0].text));
    std::printf("log    %zu steps of one request%s, %zu faults\n", read->size(), own_list ? " in the opening" : "", found.size());
    SpoilLog(*read);
  }
}

// ---- The placed instances' room (PlacedCount, PlacedRoomFor), a refused one, the note of a full card ----

void TestPlacedRoom() {
  constexpr uint32_t START = 131072;
  constexpr uint32_t LIMIT = 524288;
  // The recordings' battles: what stands is drawn again, and two traces' counts are not read yet. MB: a room's five buffers (227 for LIMIT).
  struct Battle {
    const char* name;
    uint32_t placed;
    uint32_t room;
  };
  for (const auto& [name, placed, room] : {Battle{"campaign", 17089, 131072}, Battle{"sea", 36474, 262144}, Battle{"field", 58472, 262144}, Battle{"siege", 61828, 262144},
                                           Battle{"night", 65321, 262144}, Battle{"Ctesiphon", 90742, 524288}, Battle{"stress", 184000, 524288}}) {
    const PlacedCount count = {.own = 5, .drawn = placed, .standing = uint64_t{placed} * 3};
    Check(PlacedRoomFor(count.Most(), START, LIMIT) == room, std::format("placed room: {}", name));
  }
  // Planted: without the limit the stress battle takes twice today's room.
  Check(PlacedRoomFor(184000ull * 4, START, UINT32_MAX) == 1048576, "placed room, fault: no limit");
  Check(PlacedRoomFor(START, START, LIMIT) == START && PlacedRoomFor(START + 1, START, LIMIT) == 2 * START && PlacedRoomFor(1u << 23, 2 * LIMIT, LIMIT) == 2 * LIMIT,
        "placed room: full is enough, one more is not, and past the limit it stays");

  // Four frames of 40,000 new boxes, the last count read two traces late: 40, 80, 120, 160 thousand written.
  uint32_t room = START;
  uint32_t without_count = START;  // planted: `standing` without the newest count read
  for (uint32_t frame = 0; frame < 4; ++frame) {
    const uint64_t written = 40000ull * (frame - std::min(frame, 2u));
    const uint64_t since = 40000ull * std::min(frame, 2u);
    room = PlacedRoomFor(PlacedCount{.own = 5, .drawn = 40000, .standing = written + since}.Most(), room, LIMIT);
    without_count = PlacedRoomFor(PlacedCount{.own = 5, .drawn = 40000, .standing = since}.Most(), without_count, LIMIT);
    Check(room == ((frame == 3) ? 2 * START : START), std::format("placed room: frame {} of the boxes", frame + 1));
  }
  Check(without_count == START, "placed room, fault: the newest count left out cuts frame 4");

  // A battle's first request: nothing placed yet, 200 new meshes with 1,000 instances each, 900 without, 24 drawn moving.
  PlacedCount first = {.own = 5};
  for (uint32_t index = 0; index < 200; ++index) first.AddCapture(false, true, 1000);
  for (uint32_t index = 0; index < 900; ++index) first.AddCapture(false, false, 0);
  for (uint32_t index = 0; index < 24; ++index) first.AddCapture(true, true, 1000);
  Check(first.own == 905 && first.drawn == 200000 && PlacedRoomFor(first.Most(), START, LIMIT) == 262144, "placed room: a battle's first request");
  Check(PlacedRoomFor(first.own, START, LIMIT) == START, "placed room, fault: the new meshes' instances left out");

  // Sprite soldiers alone: each finds his box in his part of the room, up to the 65,536 of the largest one.
  for (const auto& [cards, room_for_them] : {std::pair{16384u, START}, std::pair{16385u, 2 * START}, std::pair{65536u, LIMIT}, std::pair{90000u, LIMIT}}) {
    const uint32_t grown = PlacedRoomFor(PlacedCount{.own = 5, .cards = cards}.Most(), START, LIMIT);
    Check(grown == room_for_them && std::min(cards, 65536u) <= grown / PlacedCount::CARD_SHARE, std::format("placed room: {} sprite soldiers", cards));
  }
  Check(PlacedRoomFor(PlacedCount{.own = 5, .drawn = 60000}.Most(), START, LIMIT) / PlacedCount::CARD_SHARE < 60000, "placed room, fault: a soldier counted as one place");
  Check(PlacedRoomFor(PlacedCount{.own = 5, .drawn = 125000, .cards = 10000}.Most(), START, LIMIT) == 2 * START, "placed room: the soldiers beside many placed ones");

  // A full card, 4,000 requests, the room wanted in each: asked at 0, 60, 180, 420, 900, 1,860 and 3,780.
  AllocationRetry retry;
  uint32_t asks = 0;
  uint32_t first_asks = 0;
  for (uint32_t frame = 0; frame < 4000; ++frame) {
    if (retry.Waits(frame)) continue;
    ++asks;
    first_asks += (frame < 60 ? 1 : 0);
    retry.Refused(frame, START, 2 * START);
  }
  Check(first_asks == 1 && asks == 7, std::format("placed room refused: {} asks in 4,000 requests, {} in the first 60", asks, first_asks));
  retry.Given(retry.frame);
  retry.Refused(8000, START, 2 * START);
  Check(retry.frame == 8060, "placed room refused: a room that came starts the waits again");

  // Half of the room as the line for "too many" would throw unseen things away at 65,536.
  Check(75000 <= std::max(START, LIMIT) / 2 && 75000 > START / 2, "placed room: 75,000 counted, nothing unseen goes");
}

void TestShortMemory() {
  using twattila::dlaa_bridge::ShortMemory;
  using twattila::dlaa_bridge::VideoMemoryFull;
  constexpr uint64_t MB = 1ull << 20;
  Check(VideoMemoryFull(0, 0, 63 * MB) && !VideoMemoryFull(0, 0, 65 * MB) && !VideoMemoryFull(0, 0, std::nullopt), "full card: under one heap free; not known is not full");
  Check(VideoMemoryFull(8001 * MB, 8000 * MB, 4000 * MB) && !VideoMemoryFull(8000 * MB, 8000 * MB, 4000 * MB), "full card: over Windows' budget");
  Check(!VideoMemoryFull(4000 * MB, 8000 * MB, std::nullopt), "full card, fault: used and budget swapped");
  constexpr uint64_t NOW = 5'000'000;
  ShortMemory memory;
  Check(!memory.Now(NOW), "note: not before anything was refused");
  memory.Found(NOW);
  Check(memory.Now(NOW) && memory.Now(NOW + 9999) && !memory.Now(NOW + 10000), "note: ten seconds");
  memory.Found(NOW + 9000);
  Check(memory.Now(NOW + 18999) && !memory.Now(NOW + 19000), "note, fault: the time not renewed");
  memory.Found(NOW + 9500, 1000);
  Check(memory.Now(NOW + 18999), "note, fault: the helper's short word cuts this process's own");
}

}  // namespace

int main(int count, char** arguments) {
  if (count > 1 && std::string_view(arguments[1]) == "things") {
    TestThings();
    return failures == 0 ? 0 : 1;
  }
  if (count > 1) {
    std::ifstream file(arguments[1]);
    const auto steps = file ? ReadLog(&file) : std::nullopt;
    if (!steps || steps->empty()) {
      std::printf("FAIL no steps in %s\n", arguments[1]);
      return 1;
    }
    const std::vector<Finding> found = RunLog(*steps);
    for (const Finding& finding : found) std::printf("FAIL %s\n     %s\n", RULE_NAMES[static_cast<size_t>(finding.rule)], finding.text.c_str());
    std::printf("log    %zu steps, %zu faults\n", steps->size(), found.size());
    if (found.empty() && count > 2 && std::string_view(arguments[2]) == "--spoil") SpoilLog(*steps);
    return (found.empty() && failures == 0) ? 0 : 1;
  }
  TestNumbers();
  TestThings();
  TestPlacedRoom();
  TestShortMemory();
  TestPlanted();
  TestFullCard();
  // A request with nothing, and one with captures alone: their run lies at the start, nothing else.
  {
    Model model(Mode::BUDGET, Fault::NONE, 64 * ClusterBudget::STEP_BYTES, {.room = 2 * CLUSTER_STEP});
    model.Request({});
    Check(model.machine.findings.empty() && model.budget.mapped == ClusterBudget::STEP_BYTES && model.coverage.placed == 0, "empty request: something was asked for");
    model.Request({.captures = 5000});
    Check(model.machine.findings.empty() && model.coverage.captures_left_out == 0 && model.coverage.placed == 0, "captures alone: left out");
  }
  TestRandom();
  TestLog();
  std::printf("%s\n", failures == 0 ? "PASS" : std::format("FAIL {}", failures).c_str());
  return failures == 0 ? 0 : 1;
}
