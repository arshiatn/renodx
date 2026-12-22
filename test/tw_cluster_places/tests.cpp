// R-2514 P: where the ray tracing clusters (CLASes) lie, proven without a graphics card (a CLAS at a wrong place can hang one).
// The helper's own numbers (dlaa_helper/rt_cluster_places.hpp) drive a model of its request, whose every write, wait and read
// goes through a state machine of byte ranges (Machine). The good model must have no fault; each planted fault (Fault) must be
// caught first by the rule named for it, in the scene of design section 6. M3 to M5 are in the shaders: not here.
//   tests.exe                   all of it
//   tests.exe <log> [--spoil]   the same rules on a helper's step log of one request; --spoil: on the log made wrong at each of
//                               its reads, maps and CLAS writes, all of which must be caught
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

#include "src/games/twattila/dlaa_helper/rt_cluster_places.hpp"

namespace {

using namespace twattila::dlaa_helper;

enum class Rule : uint8_t { WRITER,
                            WAIT,
                            MAPPED,
                            OVERLAP,
                            NUMBER };
constexpr std::array<const char*, 5> RULE_NAMES = {
    "WRITER (a read's bytes were last written by the expected writer)",
    "WAIT (a wait lies between a write and its read)",
    "MAPPED (a card address lies in mapped memory)",
    "OVERLAP (two results do not overlap)",
    "NUMBER (a size was asked for the largest number it is built with)",
};

struct Finding {
  Rule rule = Rule::WRITER;
  std::string text;
};

struct Machine {
  struct Span {
    uint64_t end = 0;
    std::string writer;
    bool waited = false;
  };
  struct Buffer {
    uint64_t mapped_first = 0;
    uint64_t mapped_end = 0;
    std::map<uint64_t, Span> spans;  // by first byte, none meets another
  };

  std::map<std::string, Buffer, std::less<>> buffers;
  std::vector<Finding> findings;
  std::vector<Step>* record = nullptr;

  void Take(const Step& step) {
    if (record != nullptr) record->push_back(step);
    if (step.kind == StepKind::WAIT) {
      for (auto& [name, buffer] : buffers) {
        if (step.buffer != STEP_ALL && step.buffer != name) continue;
        for (auto& [first, span] : buffer.spans) span.waited = true;
      }
      return;
    }
    if (step.first >= step.end) return;
    Buffer& buffer = buffers[step.buffer];
    auto& spans = buffer.spans;
    if (step.kind == StepKind::MAP) {
      const bool joins = step.first <= buffer.mapped_end && step.end >= buffer.mapped_first && buffer.mapped_end != 0;
      buffer.mapped_first = joins ? std::min(buffer.mapped_first, step.first) : step.first;
      buffer.mapped_end = joins ? std::max(buffer.mapped_end, step.end) : step.end;
      return;
    }
    if (step.first < buffer.mapped_first || step.end > buffer.mapped_end) {
      findings.push_back({Rule::MAPPED, std::format("{} beyond {} to {}", StepLine(step), buffer.mapped_first, buffer.mapped_end)});
    }
    // The first span that ends behind the step's start.
    auto span = spans.upper_bound(step.first);
    if (span != spans.begin() && std::prev(span)->second.end > step.first) --span;
    if (step.kind == StepKind::READ) {
      uint64_t read_to = step.first;
      bool waited = true;
      for (; span != spans.end() && span->first <= read_to && read_to < step.end; ++span) {
        if (span->second.writer != step.writer) {
          findings.push_back({Rule::WRITER, std::format("{}: written by {}", StepLine(step), span->second.writer)});
          return;
        }
        waited = waited && span->second.waited;
        read_to = span->second.end;
      }
      if (read_to < step.end) {
        findings.push_back({Rule::WRITER, std::format("{}: never written from {}", StepLine(step), read_to)});
      } else if (!waited) {
        findings.push_back({Rule::WAIT, StepLine(step)});
      }
      return;
    }
    while (span != spans.end() && span->first < step.end) {
      const uint64_t first = span->first;
      const Span old = span->second;
      if (step.buffer == STEP_CLAS) {
        findings.push_back({Rule::OVERLAP, std::format("{} meets {} to {}", StepLine(step), first, old.end)});
      }
      span = spans.erase(span);
      if (first < step.first) spans.emplace(first, Span{.end = step.first, .writer = old.writer, .waited = old.waited});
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
  BUILT_NOT_BEHIND,        // M6
  GROWTH_BY_COUNTS,        // M7
  DRAWS_PAST_BUDGET,       // M8
  PLACES_BEHIND_BUILT,     // M9
  REQUEST_NOT_COMPARED,    // M10
  CAPTURES_WITHOUT_LIMIT,  // M11
  REFUSED_ANSWER_READ,     // M12
  CHECK_IN_REDUCED_ROOM,   // M13
  ANSWER_AS_WHOLE_ROOM,    // M14
  ASKED_WITH_NUMBER_0,     // M15
  NO_WAIT_FOR_PLACES,      // M16
  NO_WAIT_FOR_TEMPLATES,   // M16
};

// What the CLASes' room is: C2's (template instances at their places in a room of counts x the driver's most), C3's budget,
// or the check switch's (an implicit build in a room of counts, the places and the budget only compared).
enum class Mode : uint8_t { PLACES,
                            BUDGET,
                            CHECK };

constexpr uint64_t MOST_BYTES = 8960;     // the driver's answer for one template instance (design 3.1)
constexpr uint64_t BUILT_MOST = 9088;     // for one cluster built from triangles, a set's among them (3.3)
constexpr uint64_t CAPTURES_MOST = 6272;  // the captures alone
constexpr uint64_t TEMPLATE_BYTES = 3968;
constexpr uint32_t MOST_BLOCKS = ClusterBlocks(MOST_BYTES);
constexpr uint32_t TEMPLATE_BUILDS = 16384;
constexpr uint32_t TEMPLATE_PLACES = 12288;  // few, so that the random requests cut the pool
constexpr uint32_t CLUSTER_STEP = 8192;
constexpr uint32_t CLUSTER_LIMIT = 1u << 20;
constexpr size_t SLOTS = 3;

struct Frame {
  std::vector<std::pair<uint64_t, uint32_t>> draws;  // a set's key, its instances
  uint32_t captures = 0;
  bool opening = true;  // the room may grow inside the request
  bool sway = false;    // only some clusters are kept, their places packed
  bool refuse_sizes = false;
  bool refuse_growth = false;
  uint32_t gpu_behind = 0;  // requests the card has not finished before the last one
};

// What the scenes and the random requests met.
struct Coverage {
  uint64_t requests = 0;
  uint64_t placed = 0;
  uint64_t placed_at_real_size = 0;
  uint64_t growths = 0;
  uint64_t refused_growths = 0;
  uint64_t draws_left_out = 0;
  uint64_t captures_left_out = 0;
  uint64_t answers_dropped = 0;
  uint64_t refused_questions = 0;
  uint64_t pool_cuts = 0;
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
  PlaceFaults compared;  // the last request's
  std::map<uint64_t, Set> sets;

  Model(Mode mode, Fault fault, uint64_t limit, ArgumentsLayout first_rooms)
      : budget{.mapped = ClusterBudget::STEP_BYTES, .limit = limit}, rooms(first_rooms), mode_(mode), fault_(fault) {
    Map("templates", TEMPLATE_PLACES * TEMPLATE_BYTES);
    Map("template_offsets", TEMPLATE_PLACES * 4);
    Map("template_sizes", TEMPLATE_BUILDS * 4);
    for (size_t slot = 0; slot < SLOTS; ++slot) Map(std::format("sizes_readback{}", slot), TEMPLATE_BUILDS * 4);
    Map("clas_addresses", CLUSTER_LIMIT * 8);
    Map("check_places", CLUSTER_LIMIT * 8);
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
    machine.buffers[std::string(STEP_CLAS)].spans.clear();
    counts_grew_ = false;
    refuse_growth_ = frame.refuse_growth;
    GrowTo(std::exchange(worker_target_, 0));
    std::erase_if(pending_frees_, [&](const std::array<uint64_t, 3>& pending) {
      const auto [request, first, count] = pending;
      if (request + frame.gpu_behind >= request_) return false;
      std::fill_n(template_taken_.begin() + static_cast<ptrdiff_t>(first), count, uint8_t{0});
      return true;
    });

    Slot& slot = slots_[(request_ - 1) % SLOTS];
    const std::string readback = std::format("sizes_readback{}", (request_ - 1) % SLOTS);
    std::set<uint64_t> offsets_to_copy;
    Wait(readback);
    TakeSizes(&slot.asked, slot.sizes, [&](const SizeRequest& asked, std::span<const uint32_t> answer) {
      const auto found = sets.find(asked.set);
      if (found == sets.end()) return;
      Set& set = found->second;
      if (!asked.Matches(set.template_first, set.clusters, (fault_ == Fault::REQUEST_NOT_COMPARED) ? asked.template_request : set.template_request)) {
        ++coverage.answers_dropped;
        return;
      }
      const uint64_t first = static_cast<uint64_t>(answer.data() - slot.sizes.data()) * 4;
      Read(readback, first, answer.size_bytes(), Named("sizes", set.template_request));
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

    // The draws: first the template instances, then the sets without templates.
    struct Drawn {
      const Set* set = nullptr;
      uint32_t instances = 0;
      uint64_t first_block = 0;
    };
    std::vector<Drawn> templated;
    std::vector<uint64_t> new_sets;
    uint32_t template_builds = 0;
    uint32_t templated_clusters = 0;
    uint32_t built_compact = 0;
    uint64_t templated_blocks = 0;
    uint64_t known_bytes = last_built_need_;
    uint64_t waiting_bytes = 0;
    bool pool_cut = false;
    for (const auto& [key, instances] : frame.draws) {
      Set& set = sets.at(key);
      if (set.template_first == UINT32_MAX && template_builds + set.clusters <= TEMPLATE_BUILDS) {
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
        } else if (!pool_cut) {
          pool_cut = true;
          ++coverage.pool_cuts;
          for (auto& [other_key, other] : sets) {
            if (std::ranges::none_of(frame.draws, [&](const auto& draw) { return draw.first == other_key; })) DropTemplates(&other);
          }
        }
      }
      if (set.template_first == UINT32_MAX) continue;
      const uint32_t clusters = set.clusters * instances;
      const uint64_t blocks = uint64_t{set.places.blocks} * instances;
      (set.places.asked ? known_bytes : waiting_bytes) += blocks * CLUSTER_BLOCK_BYTES;
      if (templated_clusters + clusters > rooms.templated) {
        rooms.templated = Grown(rooms.templated, templated_clusters + clusters);
        MapRooms();
      }
      const auto fits = [&] {
        return mode_ == Mode::PLACES || fault_ == Fault::DRAWS_PAST_BUDGET
               || budget.Fits(templated_blocks * CLUSTER_BLOCK_BYTES, blocks * CLUSTER_BLOCK_BYTES, last_built_need_);
      };
      if (frame.opening && !fits()) GrowTo(budget.Target(known_bytes, waiting_bytes));
      if (!fits()) {
        ++coverage.draws_left_out;
        continue;
      }
      templated.push_back({.set = &set, .instances = instances, .first_block = templated_blocks});
      templated_blocks += blocks;
      templated_clusters += clusters;
    }
    known_bytes -= last_built_need_;
    const uint64_t templated_bytes = templated_blocks * CLUSTER_BLOCK_BYTES;
    uint64_t built_wanted = 0;
    for (const auto& [key, instances] : frame.draws) {
      const Set& set = sets.at(key);
      if (set.template_first != UINT32_MAX) continue;
      const uint32_t clusters = set.clusters * instances;
      built_wanted += clusters;
      if (built_compact + clusters > rooms.built) {
        rooms.built = Grown(rooms.built, built_compact + clusters);
        MapRooms();
      }
      if (frame.opening) GrowTo(budget.Target(known_bytes + (built_wanted * BUILT_MOST), waiting_bytes));
      if (mode_ != Mode::PLACES && !budget.Fits(templated_bytes + (built_compact * BUILT_MOST), clusters * BUILT_MOST, 0)) {
        ++coverage.draws_left_out;
        continue;
      }
      built_compact += clusters;
    }

    // The new templates and the question about their sizes.
    if (template_builds != 0) {
      for (const uint64_t key : new_sets) {
        const Set& set = sets.at(key);
        Write("templates", set.template_first * TEMPLATE_BYTES, set.clusters * TEMPLATE_BYTES, Named("templates", request_));
      }
      if (fault_ != Fault::NO_WAIT_FOR_TEMPLATES) Wait(STEP_ALL);
      uint32_t asked_clusters = 0;
      for (const uint64_t key : new_sets) {
        Set& set = sets.at(key);
        slot.asked.push_back({.set = key, .template_first = set.template_first, .count = set.clusters, .template_request = request_});
        if (frame.refuse_sizes) continue;
        Read("templates", set.template_first * TEMPLATE_BYTES, set.clusters * TEMPLATE_BYTES, Named("templates", request_));
        for (uint32_t cluster = 0; cluster < set.clusters; ++cluster) {
          const std::array<uint32_t, 8> question =
              SizeArguments((set.template_first + cluster) * TEMPLATE_BYTES, (fault_ == Fault::ASKED_WITH_NUMBER_0) ? 1 : CLUSTER_LIMIT);
          set.asked_number = std::min(question[0], question[1]);
          slot.sizes[asked_clusters++] = AskedSize(set, cluster);
        }
      }
      if (frame.refuse_sizes) {
        ++coverage.refused_questions;
        if (fault_ != Fault::REFUSED_ANSWER_READ) slot.asked.clear();
      } else {
        const std::string writer = Named("sizes", request_);
        Write("template_sizes", 0, asked_clusters * 4, writer);
        Wait(STEP_ALL);
        Read("template_sizes", 0, asked_clusters * 4, writer);
        Write(readback, 0, asked_clusters * 4, writer);
      }
    }
    if (!offsets_to_copy.empty()) {
      Wait("template_offsets");
      for (const uint64_t key : offsets_to_copy) {
        const auto found = sets.find(key);
        if (found == sets.end() || found->second.template_first == UINT32_MAX) continue;
        const Set& set = found->second;
        Write("template_offsets", set.template_first * 4, set.clusters * 4, Named(set.places.asked ? "sized" : "worst", set.template_request));
        std::ranges::copy(set.places.first_blocks, template_offsets_.begin() + set.template_first);
      }
      Wait("template_offsets");
    }

    // The compact pass: the template arguments and places, the arguments of the sets built from triangles.
    const uint64_t places_at = (fault_ == Fault::PLACES_BEHIND_BUILT) ? rooms.Places() + (uint64_t{rooms.built} * 64) : rooms.Places();
    const uint64_t built_at = (fault_ == Fault::PLACES_BEHIND_BUILT) ? rooms.Places() : rooms.Built();
    std::vector<uint64_t> places;
    std::vector<uint32_t> real_sizes;
    std::vector<uint32_t> asked_sizes;
    uint32_t cluster_number = 0;
    Wait("cluster_args");
    for (const Drawn& draw : templated) {
      const Set& set = *draw.set;
      Read("template_offsets", set.template_first * 4, set.clusters * 4, Named(set.places.asked ? "sized" : "worst", set.template_request));
      for (uint32_t instance = 0; instance < draw.instances; ++instance) {
        for (uint32_t cluster = 0; cluster < set.clusters; ++cluster, ++cluster_number) {
          if (frame.sway && cluster_number % 3 == 1) continue;  // cut away: no result, its place stays empty
          if (set.places.asked && cluster_number > set.asked_number) {
            machine.findings.push_back({Rule::NUMBER, std::format("cluster {}'s size was asked for {}", cluster_number, set.asked_number)});
          }
          places.push_back(CLUSTER_BLOCK_BYTES
                           * (draw.first_block + (uint64_t{instance} * set.places.blocks) + template_offsets_[set.template_first + cluster]));
          asked_sizes.push_back(set.asked_sizes[cluster]);
          real_sizes.push_back(AskedSize(set, cluster) - (Mix(cluster_number) % 100));
          if (set.places.asked) ++coverage.placed_at_real_size;
        }
      }
    }
    coverage.placed += places.size();
    Write("cluster_args", 0, templated_clusters * 32ull, Named("compact", request_));
    Write("cluster_args", places_at, templated_clusters * 8ull, Named("compact", request_));
    Write("cluster_args", built_at, built_compact * 64ull, Named("compact", request_));
    Wait(STEP_ALL);

    // The captures: the built run's rooms grown for them, their arguments copied behind the compact pass's.
    built_wanted += frame.captures;
    if (built_compact + frame.captures > rooms.built) {
      rooms.built = Grown(rooms.built, built_compact + frame.captures);
      MapRooms();
    }
    const uint64_t built_most = (built_wanted != frame.captures) ? BUILT_MOST : CAPTURES_MOST;
    known_bytes += built_wanted * built_most;
    if (frame.opening) GrowTo(budget.Target(known_bytes, waiting_bytes));
    uint64_t captured = std::min(frame.captures, rooms.built - built_compact);
    if (mode_ != Mode::PLACES && fault_ != Fault::CAPTURES_WITHOUT_LIMIT) {
      captured = std::min(captured, budget.BuiltThatFit(templated_bytes, built_most) - built_compact);
    }
    coverage.captures_left_out += frame.captures - captured;
    Write("cluster_args", built_at + (built_compact * 64ull), captured * 64, Named("captures", request_));
    Wait("cluster_args");

    // The template instances (a check: the driver places them itself, in a room as large as its whole answer).
    if (!places.empty()) {
      const std::string_view given_places = (mode_ == Mode::CHECK) ? "check_places" : "clas_addresses";
      Read("cluster_args", 0, templated_clusters * 32ull, Named("compact", request_));
      Read("cluster_args", places_at, templated_clusters * 8ull, Named("compact", request_));
      Write(given_places, 0, places.size() * 8, Named("places", request_));
      if (fault_ != Fault::NO_WAIT_FOR_PLACES) Wait(given_places);
      Read(given_places, 0, places.size() * 8, Named("places", request_));
      for (const Drawn& draw : templated) {
        Read("templates", draw.set->template_first * TEMPLATE_BYTES, draw.set->clusters * TEMPLATE_BYTES, Named("templates", draw.set->template_request));
      }
      if (mode_ == Mode::CHECK) {
        Write(STEP_CLAS, 0, RoomBytes(MOST_BYTES, rooms.templated), "instances");
      } else {
        for (size_t index = 0; index < places.size(); ++index) Write(STEP_CLAS, places[index], real_sizes[index], "instances");
      }
    }
    // The run built from triangles, behind them.
    if (const uint64_t built = built_compact + captured; built != 0) {
      Read("cluster_args", built_at, built_compact * 64ull, Named("compact", request_));
      Read("cluster_args", built_at + (built_compact * 64ull), captured * 64, Named("captures", request_));
      uint64_t start = templated_bytes;
      if (mode_ != Mode::BUDGET) start = TemplatedRoom();
      if (fault_ == Fault::BUILT_NOT_BEHIND) start = last_templated_bytes_;
      Write(STEP_CLAS, start, built * built_most, "built");
      if (mode_ == Mode::CHECK && templated_bytes + (built * built_most) > budget.mapped) {
        machine.findings.push_back({Rule::MAPPED, "the built run ends past the compared budget"});
      }
    }
    compared = ComparePlaces(places, real_sizes, asked_sizes, (mode_ == Mode::PLACES) ? TemplatedRoom() : budget.mapped);

    last_templated_bytes_ = templated_bytes;
    last_built_need_ = built_wanted * built_most;
    worker_target_ = budget.Target(known_bytes, waiting_bytes);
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
  // The rooms in clusters keep rt_d3d12.hpp's rule.
  static uint32_t Grown(uint32_t room, uint64_t wanted) {
    const uint64_t step = std::max<uint64_t>(uint64_t{room} * 3 / 2, wanted * 4 / 3);
    return static_cast<uint32_t>(std::min<uint64_t>((step + CLUSTER_STEP - 1) / CLUSTER_STEP * CLUSTER_STEP, CLUSTER_LIMIT));
  }

  void Read(std::string_view buffer, uint64_t first, uint64_t bytes, std::string writer) {
    machine.Take({.kind = StepKind::READ, .buffer = std::string(buffer), .first = first, .end = first + bytes, .writer = std::move(writer)});
  }
  void Write(std::string_view buffer, uint64_t first, uint64_t bytes, std::string writer) {
    machine.Take({.kind = StepKind::WRITE, .buffer = std::string(buffer), .first = first, .end = first + bytes, .writer = std::move(writer)});
  }
  void Wait(std::string_view buffer) { machine.Take({.kind = StepKind::WAIT, .buffer = std::string(buffer)}); }
  void Map(std::string_view buffer, uint64_t bytes) {
    machine.Take({.kind = StepKind::MAP, .buffer = std::string(buffer), .first = 0, .end = bytes});
  }

  // The template instances' part of a room of counts.
  [[nodiscard]] uint64_t TemplatedRoom() const {
    return (fault_ == Fault::ANSWER_AS_WHOLE_ROOM) ? MOST_BYTES : RoomBytes(MOST_BYTES, rooms.templated);
  }

  void MapRooms() {
    counts_grew_ = true;
    Map("cluster_args", rooms.Bytes());
    if (mode_ != Mode::BUDGET) {
      Map(STEP_CLAS, (fault_ == Fault::CHECK_IN_REDUCED_ROOM) ? budget.mapped : TemplatedRoom() + RoomBytes(BUILT_MOST, rooms.built));
    }
  }

  void GrowTo(uint64_t target) {
    if (target <= budget.mapped) return;
    if (refuse_growth_) {
      budget.limit = budget.mapped;
      ++coverage.refused_growths;
      return;
    }
    budget.mapped = target;
    ++coverage.growths;
    if (mode_ == Mode::BUDGET && (fault_ != Fault::GROWTH_BY_COUNTS || counts_grew_)) Map(STEP_CLAS, budget.mapped);
  }

  Mode mode_;
  Fault fault_;
  uint64_t request_ = 0;
  uint64_t generations_ = 0;
  std::array<Slot, SLOTS> slots_;
  std::vector<uint8_t> template_taken_ = std::vector<uint8_t>(TEMPLATE_PLACES);
  std::vector<uint32_t> template_offsets_ = std::vector<uint32_t>(TEMPLATE_PLACES);
  std::vector<std::array<uint64_t, 3>> pending_frees_;  // the last request that reads it, first place, places
  uint64_t worker_target_ = 0;
  uint64_t last_built_need_ = 0;
  uint64_t last_templated_bytes_ = 0;
  bool counts_grew_ = false;
  bool refuse_growth_ = false;
};

int failures = 0;

void Check(bool passed, std::string_view name) {
  if (passed) return;
  ++failures;
  std::printf("FAIL %s\n", std::string(name).c_str());
}

// ---- The header's numbers ----

void TestNumbers() {
  constexpr uint64_t MB = 1ull << 20;
  const ArgumentsLayout layout = {.templated = 24576, .built = 8192};
  Check(layout.Places() == 786432 && layout.Built() == 983040 && layout.Bytes() == 1507328, "layout: 32 + 8 bytes a templated, 64 a built cluster");
  Check(ArgumentsLayout{.templated = 24576, .built = 131072}.Built() == layout.Built(), "layout: a grown built room moves nothing");
  Check(ArgumentsLayout{.templated = 3}.Places() % 8 == 0 && ArgumentsLayout{.templated = 3}.Built() % 8 == 0, "layout: 8-byte starts");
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
  TakeSizes(&list, std::array{10u, 11u, 12u, 13u}, keep);
  Check(answers == std::vector<std::pair<uint64_t, std::vector<uint32_t>>>{{1, {10, 11}}, {2, {12}}}, "answers: in order, none past the read-back");
  TakeSizes(&list, std::array{10u, 11u, 12u, 13u, 14u}, keep);
  Check(list.empty() && answers.size() == 2, "answers: none read twice");

  // The design's five battles (section 1): what is held when settled, and log 161711's clusters all waiting at once.
  const ClusterBudget wide = {.mapped = 0, .limit = 16384 * MB};
  const std::map<uint64_t, uint64_t> held_by_need = {{985, 1152}, {1064, 1280}, {920, 1152}, {926, 1152}, {528, 768}, {601, 768}, {583, 768}, {705, 896}, {684, 896}, {701, 896}};
  for (const auto& [need, held] : held_by_need) {
    Check(wide.Target(need * MB, 0) == held * MB, std::format("target: {} MB known", need));
  }
  Check(wide.Target(0, 326000ull * 8960) == 2816 * MB, "target: 326,000 clusters waiting, no step to spare");
  Check(ClusterBudget{.limit = 700 * MB}.Target(985 * MB, 0) == 700 * MB, "target: at most the limit");
  const ClusterBudget budget = {.mapped = 1000, .limit = 1000};
  Check(budget.Fits(400, 500, 100) && !budget.Fits(400, 500, 101) && !budget.Fits(400, 601, 0), "budget: what fits a draw");
  Check(budget.BuiltThatFit(100, 300) == 3 && budget.BuiltThatFit(101, 300) == 2 && budget.BuiltThatFit(1000, 300) == 0
            && budget.BuiltThatFit(5000, 300) == 0,
        "budget: the captures that fit");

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
}

// ---- The planted faults ----

struct Planted {
  const char* name = nullptr;
  Fault fault = Fault::NONE;
  Rule rule = Rule::WRITER;
  Mode mode = Mode::BUDGET;
  uint64_t limit = 64 * ClusterBudget::STEP_BYTES;
  ArgumentsLayout rooms = {.templated = 8192, .built = 8192};
  void (*scene)(Model*) = nullptr;
};

void Repeat(Model* model, uint32_t times, const Frame& frame) {
  for (uint32_t time = 0; time < times; ++time) model->Request(frame);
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
        .name = "M6 built run not behind the templated blocks (captures)",
        .fault = Fault::BUILT_NOT_BEHIND,
        .rule = Rule::OVERLAP,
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
    {
        .name = "M9 places behind the built arguments (T 24,576, B 8,192, 100,000 captures)",
        .fault = Fault::PLACES_BEHIND_BUILT,
        .rule = Rule::WRITER,
        .rooms = {.templated = 24576, .built = 8192},
        .scene = [](Model* model) {
          model->Send(1, 180);
          Repeat(model, 2, {.draws = {{1, 100}}, .captures = 100000});
        },
    },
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
        .rule = Rule::MAPPED,
        .limit = 2 * ClusterBudget::STEP_BYTES,
        .scene = [](Model* model) {
          model->Send(1, 100);
          Repeat(model, 1, {.draws = {{1, 299}}, .captures = 20000});
        },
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
        .rule = Rule::MAPPED,
        .mode = Mode::PLACES,
        .rooms = {.templated = 6144, .built = 2048},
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
};

bool Compared(const PlaceFaults& faults) { return faults.first_cluster == UINT32_MAX; }

void TestPlanted() {
  for (const Planted& planted : PLANTED) {
    Model good(planted.mode, Fault::NONE, planted.limit, planted.rooms);
    planted.scene(&good);
    Check(good.machine.findings.empty() && Compared(good.compared), std::format("{}: the good code has a fault: {}", planted.name,
                                                                                good.machine.findings.empty() ? "compare" : good.machine.findings[0].text));
    Check(good.coverage.placed != 0, std::format("{}: the good code draws nothing", planted.name));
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

// ---- Random requests ----

void TestRandom() {
  std::mt19937 random(25142514);  // the same requests at every run
  const auto below = [&](uint32_t end) { return static_cast<uint32_t>(random() % end); };
  constexpr std::array<Mode, 5> MODES = {Mode::BUDGET, Mode::BUDGET, Mode::BUDGET, Mode::PLACES, Mode::CHECK};
  Coverage all;
  uint32_t rebakes = 0;
  uint32_t drops = 0;
  // A scene is 50 requests; a request that can't be recorded ends one in the helper too (its list dropped with it).
  for (uint32_t scene = 0; scene < 20; ++scene) {
    Model model(MODES[scene % MODES.size()], Fault::NONE, (2 + below(12)) * ClusterBudget::STEP_BYTES, {.templated = CLUSTER_STEP, .built = CLUSTER_STEP});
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
          .sway = below(2) == 0,
          .refuse_sizes = below(8) == 0,
          .refuse_growth = below(20) == 0,
          .gpu_behind = below(3),
      };
      for (const auto& [key, set] : model.sets) {
        if (below(3) != 0) frame.draws.emplace_back(key, 1 + below((set.clusters > 400) ? 3 : 12));
      }
      model.Request(frame);
      Check(model.machine.findings.empty(), std::format("random scene {} request {}: {}", scene, request,
                                                        model.machine.findings.empty() ? "" : model.machine.findings[0].text));
      Check(Compared(model.compared), std::format("random scene {} request {}: the compare fails", scene, request));
      if (failures != 0) return;
    }
    Check(model.coverage.refused_growths <= 1, "random: a refused growth is not tried again");
    const Coverage& met = model.coverage;
    all.requests += met.requests;
    all.placed += met.placed;
    all.placed_at_real_size += met.placed_at_real_size;
    all.growths += met.growths;
    all.refused_growths += met.refused_growths;
    all.draws_left_out += met.draws_left_out;
    all.captures_left_out += met.captures_left_out;
    all.answers_dropped += met.answers_dropped;
    all.refused_questions += met.refused_questions;
    all.pool_cuts += met.pool_cuts;
  }
  std::printf(
      "random %llu requests, 0 faults: %llu clusters placed (%llu at their real size), %llu growths, %llu refused, %llu draws and %llu "
      "captures left out,\n       %llu answers too old, %llu questions refused, %llu pool cuts, %u re-bakes, %u drops\n",
      all.requests, all.placed, all.placed_at_real_size, all.growths, all.refused_growths, all.draws_left_out, all.captures_left_out,
      all.answers_dropped, all.refused_questions, all.pool_cuts, rebakes, drops);
  Check(all.requests == 1000 && all.placed_at_real_size != 0 && all.placed_at_real_size != all.placed && all.growths != 0 && all.refused_growths != 0
            && all.draws_left_out != 0 && all.captures_left_out != 0 && all.answers_dropped != 0 && all.refused_questions != 0 && all.pool_cuts != 0,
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
// read, the waits between them taken out; each buffer's maps taken out; each CLAS write moved onto the one before it. All must be caught.
void SpoilLog(const std::vector<Step>& steps) {
  std::map<std::string, std::array<uint32_t, 2>> tried;  // by kind: spoiled logs, caught ones
  const auto spoil = [&](const std::string& kind, size_t at, std::optional<Rule> rule, const std::vector<Step>& spoiled) {
    const std::vector<Finding> found = RunLog(spoiled);
    const bool caught = !found.empty() && (!rule || found[0].rule == *rule);
    auto& [count, caught_count] = tried[kind];
    ++count;
    caught_count += caught ? 1 : 0;
    Check(caught, std::format("spoiled log, {}: not caught at step {} ({})", kind, at, StepLine(steps[at])));
  };
  std::optional<size_t> last_clas;
  for (size_t at = 0; at < steps.size(); ++at) {
    const Step& step = steps[at];
    if (step.first >= step.end) continue;
    if (step.kind == StepKind::MAP) {
      const bool used = std::any_of(steps.begin() + static_cast<ptrdiff_t>(at), steps.end(), [&](const Step& later) {
        return later.buffer == step.buffer && (later.kind == StepKind::READ || later.kind == StepKind::WRITE) && later.first < later.end;
      });
      if (!used) continue;
      std::vector<Step> spoiled = steps;
      std::erase_if(spoiled, [&](const Step& other) { return other.kind == StepKind::MAP && other.buffer == step.buffer; });
      spoil("map out", at, Rule::MAPPED, spoiled);
    } else if (step.kind == StepKind::WRITE && step.buffer == STEP_CLAS) {
      if (last_clas) {
        std::vector<Step> spoiled = steps;
        spoiled[at].first = steps[*last_clas].first;
        spoiled[at].end = spoiled[at].first + (step.end - step.first);
        spoil("result moved", at, Rule::OVERLAP, spoiled);
      }
      last_clas = at;
    } else if (step.kind == StepKind::READ) {
      size_t written = at;
      while (written != 0) {
        const Step& earlier = steps[--written];
        if (earlier.kind == StepKind::WRITE && earlier.buffer == step.buffer && earlier.first < step.end && earlier.end > step.first) break;
      }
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
      spoiled.clear();
      for (size_t index = 0; index < steps.size(); ++index) {
        const bool between = index > written && index < at && steps[index].kind == StepKind::WAIT
                             && (steps[index].buffer == step.buffer || steps[index].buffer == STEP_ALL);
        if (!between) spoiled.push_back(steps[index]);
      }
      // Another read of the same bytes may stand before this one: the same rule catches it.
      spoil("wait out", at, Rule::WAIT, spoiled);
    }
  }
  for (const auto& [kind, counts] : tried) std::printf("spoiled %-22s %u of %u caught\n", kind.c_str(), counts[1], counts[0]);
  for (const char* kind : {"map out", "write out", "write and read swapped", "write moved", "wait out"}) {
    Check(tried.contains(kind), std::format("spoiled log: no {}", kind));
  }
}

// The model's fourth request as a log: written, read back, run, spoiled.
void TestLog() {
  Model model(Mode::BUDGET, Fault::NONE, 64 * ClusterBudget::STEP_BYTES, {.templated = CLUSTER_STEP, .built = CLUSTER_STEP});
  model.Send(1, 12);
  model.Send(2, 7);
  Repeat(&model, 3, {.draws = {{1, 3}}});
  std::vector<Step> steps = model.Found();
  model.machine.record = &steps;
  model.Request({.draws = {{1, 3}, {2, 2}}, .captures = 50, .sway = true});
  std::stringstream text("another line of the log\n", std::ios::in | std::ios::out | std::ios::ate);
  for (const Step& step : steps) text << "[TW ray tracing] " << StepLine(step) << '\n';
  const auto read = ReadLog(&text);
  Check(read && read->size() == steps.size(), "log: read back whole");
  if (!read) return;
  const std::vector<Finding> found = RunLog(*read);
  Check(found.empty(), std::format("log: {}", found.empty() ? "" : found[0].text));
  std::printf("log    %zu steps of one request, %zu faults\n", read->size(), found.size());
  SpoilLog(*read);
}

}  // namespace

int main(int count, char** arguments) {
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
  TestPlanted();
  TestRandom();
  TestLog();
  std::printf("%s\n", failures == 0 ? "PASS" : std::format("FAIL {}", failures).c_str());
  return failures == 0 ? 0 : 1;
}
