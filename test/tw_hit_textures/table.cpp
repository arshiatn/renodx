/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The helper's part of the hit materials' textures (dlaa_helper/rt_hit_textures.hpp) as it ships, over a D3D12 of plain C++
// (no_card.hpp): what a texture that needs a new chunk goes through, every state crossed with every pair of events, the lists a
// chunk takes and the lists the fence is behind. No card, no driver, no clock: the same rows give the same lists. The add-on's
// side is a stand-in that answers as hit_texture_pages.hpp does (Again, ReadAnswer, WriteTextures). Bars, written before a run:
//   rows    after 40 lists without events the last 20 make, ask for and let go of nothing and change no size; every texture ends
//           at the size it is asked for, or the budget has no room for that; where the budget never binds, as in the same row
//           with room for everything; in every list a texture that waits though its chunk came has its bytes awaited or was
//           written in that list, no raise takes the budget's room of one that waits, at most 16 changes that Change begins, one empty chunk of a
//           kind; nothing destroyed early, no place given twice, no wrong barrier or copy; memory short: at most one chunk of
//           each kind an event goes unused.
//   probes  no memory for a probe of kind 0 or 1 in any of 6 lists: none that is answered is awaited, the probing ends.
//   ahead   every use of the card in steps of 256 KiB: at most 4 chunks made in 160 lists, none made or let go of in the last 40.
// table.exe [threads] [every so many of the rows] [from this row on; after 0 without the probes and the chunks ahead] [only rows with
// this event] | table.exe row <number>: one row, list by list.
#include "../no_dialogs.hpp"

#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <map>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "src/games/twattila/dlaa_helper/rt_hit_textures.hpp"

#include "./no_card.hpp"

namespace {
namespace hit = twattila::hit_textures;
using Manager = twattila::dlaa_helper::HitTextures;
using Microsoft::WRL::ComPtr;

constexpr uint64_t KIB = 1ull << 10;
constexpr uint64_t MIB = 1ull << 20;
constexpr uint64_t NO_MEMORY_LEFT = 1ull << 40;

struct GameTexture {
  DXGI_FORMAT view = DXGI_FORMAT_BC3_UNORM;
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t mips = 0;
  uint32_t target = 0;  // the first mip the test wants
  bool keep_top = false;
  bool fixed = false;  // it keeps its size when the use is above the budget
  uint32_t slow = 0;   // lists its next bytes take beside the first one
  uint32_t later = 0;  // lists before they come at all
  // The add-on's.
  enum class State : uint32_t { FREE, NEW, LIVE, RELEASED } state = State::NEW;
  uint32_t id = 0;
  uint32_t version = 1;
  bool held = false;
  bool content = true;  // drawn again, the helper's copy is still of its bytes
  uint32_t first = 0;
  bool sending = false;
  bool sent_before = false;
  uint32_t send_target = 0;
  uint32_t next = 0;
  uint32_t end = 0;
};
using State = GameTexture::State;

struct World {
  no_card::Card card;
  ComPtr<no_card::Device> device;
  ComPtr<no_card::Adapter> adapter;
  ComPtr<no_card::DescriptorHeap> heap;
  ComPtr<no_card::List> list;
  std::unique_ptr<Manager> manager;
  hit::Block* block = nullptr;
  std::vector<GameTexture> textures;  // A is the first one
  uint64_t value = 0;
  uint32_t heap_lists = 1;  // a chunk is there so many lists after the one that asked for it
  uint32_t behind = 1;      // the fence
  uint32_t send_later = 0;  // the add-on's pages are full: what the helper asks for comes so many lists later
  uint64_t game_bytes = 0;
  uint64_t budget = 1ull << 34;
  uint32_t next_id = hit::FIRST_ID;
  uint32_t serial = 0;
  uint32_t session = 0;
  uint32_t pages = 1;
  bool probing = false;
  bool probes_sent = false;
  bool trace = false;
  std::vector<std::pair<uint64_t, std::pair<Manager::HeapOrder, ComPtr<ID3D12Heap>>>> later;
  std::map<uint32_t, uint32_t> rows;  // the table as the lists that ran leave it
  std::vector<uint32_t> sent_defines;
  std::vector<uint32_t> sent_runs;
  std::vector<uint32_t> sent_releases;
  std::vector<uint32_t> releases;
  std::string broken;  // the first bar a list broke
  uint32_t sizes_changed = 0;

  World(uint32_t process, uint64_t card_bytes) {
    card.bytes = card_bytes;
    device.Attach(new no_card::Device(&card));
    adapter.Attach(new no_card::Adapter(&card));
    heap.Attach(new no_card::DescriptorHeap());
    list.Attach(new no_card::List(&card));
    static thread_local hit::Block* mapped = nullptr;
    if (mapped == nullptr) {
      const HANDLE mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(hit::Block), hit::BlockName(process).c_str());
      mapped = static_cast<hit::Block*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(hit::Block)));
      if (mapped == nullptr) std::_Exit(3);
    }
    block = mapped;
    block->version = hit::BLOCK_VERSION;
    block->bytes = sizeof(hit::Block);
    manager = std::make_unique<Manager>();
    while (!manager->Open(device.Get(), adapter.Get(), process, heap.Get(), 0)) manager->TestWorkerIdle();
    manager->test_targets_ = true;
    session = block->to_addon.session;
  }
  ~World() { card.completed = UINT64_MAX; }

  void Broke(const std::string& what) {
    if (broken.empty()) {
      broken = what + ", list " + std::to_string(value);
    }
  }

  size_t Add(const GameTexture& made) {
    textures.push_back(made);
    textures.back().id = next_id++;
    return textures.size() - 1;
  }
  static void Send(GameTexture* texture, uint32_t target, uint32_t next, uint32_t end) {
    texture->sending = true;
    texture->sent_before = false;
    texture->send_target = target;
    texture->next = next;
    texture->end = end;
  }
  void Release(GameTexture* texture) {
    if (texture->state != State::LIVE && texture->state != State::NEW) return;
    texture->content = texture->content && !texture->sending && texture->state == State::LIVE;
    texture->sending = false;
    texture->state = State::RELEASED;
    releases.push_back(texture->id);
  }
  void DrawAgain(size_t index) {
    GameTexture& texture = textures[index];
    if (texture.state != State::RELEASED && texture.state != State::FREE) return;
    if (texture.state == State::RELEASED && texture.content) {
      texture.state = State::NEW;
      std::erase(releases, texture.id);
      return;
    }
    GameTexture fresh = {.view = texture.view, .width = texture.width, .height = texture.height, .mips = texture.mips, .target = texture.target, .keep_top = texture.keep_top};
    fresh.id = next_id++;
    GameTexture old = std::exchange(texture, fresh);  // let go of beside it
    textures.push_back(old);
  }

  void Fill() {
    auto& input = block->to_helper;
    input.session = session;
    input.serial = ++serial;
    input.epoch = 0;
    input.route = hit::ROUTE_BYTES;
    input.pages_serial = pages;
    input.game_bytes = game_bytes;
    input.define_count = input.run_count = input.relation_count = 0;
    sent_defines.clear();
    sent_runs.clear();
    sent_releases = std::exchange(releases, {});
    input.release_count = static_cast<uint32_t>(sent_releases.size());
    std::ranges::copy(sent_releases, input.releases.begin());
    if (probing) {
      if (!std::exchange(probes_sent, true)) {
        constexpr std::array<DXGI_FORMAT, 4> FORMATS = {DXGI_FORMAT_BC1_UNORM, DXGI_FORMAT_BC3_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM, DXGI_FORMAT_B8G8R8X8_UNORM};
        for (uint32_t kind = 0; kind < FORMATS.size(); ++kind) {
          input.defines[input.define_count++] = {.id = kind + 1, .size = hit::PROBE_SIZE | (hit::PROBE_SIZE << 16u), .mips = hit::PROBE_MIPS, .view_format = static_cast<uint32_t>(FORMATS[kind])};
          input.runs[input.run_count++] = {.id = kind + 1, .version = 1, .mips = hit::PROBE_MIPS, .whole_update = 1};
        }
      }
      return;
    }
    uint32_t first_textures = 0;
    for (GameTexture& texture : textures) {
      if (texture.state == State::NEW && (texture.held || first_textures < hit::MAX_FIRST_TEXTURES)) {
        input.defines[input.define_count++] = {.id = texture.id, .size = texture.width | (texture.height << 16u), .mips = texture.mips, .view_format = static_cast<uint32_t>(texture.view),
                                               .flags = texture.keep_top ? hit::DEFINE_KEEP_TOP : 0u};
        sent_defines.push_back(texture.id);
        texture.state = State::LIVE;
        if (!std::exchange(texture.held, true)) {
          ++first_textures;
          texture.first = hit::FirstOfMinimum(texture.width, texture.height, texture.mips, hit::PAGES[hit::FamilyOf(texture.view).kind].unit_texels, true);
          Send(&texture, texture.first, texture.first, texture.mips);
        }
      }
      if (texture.state != State::LIVE || !texture.sending) continue;
      if (texture.later != 0) {
        --texture.later;
        continue;
      }
      const bool whole = !texture.sent_before && texture.end == texture.mips && texture.slow == 0;
      const uint32_t mips = (texture.slow != 0 && texture.next + 1 < texture.end) ? 1 : texture.end - texture.next;
      texture.slow -= (texture.slow != 0) ? 1 : 0;
      input.runs[input.run_count++] = {.id = texture.id, .version = texture.version, .target_first = static_cast<uint8_t>(texture.send_target), .first_mip = static_cast<uint8_t>(texture.next),
                                       .mips = static_cast<uint8_t>(mips), .whole_update = static_cast<uint8_t>(whole ? 1 : 0)};
      sent_runs.push_back(texture.id);
      texture.next += mips;
      texture.sent_before = true;
      texture.sending = texture.next < texture.end;
    }
  }

  GameTexture* Find(uint32_t id) {
    const auto found = std::ranges::find_if(textures, [id](const GameTexture& texture) { return texture.id == id && texture.state != State::FREE; });
    return (found != textures.end()) ? &*found : nullptr;
  }

  void ReadAnswer() {
    const auto& output = block->to_addon;
    if (output.session != session) {
      session = output.session;
      ++pages;
      releases.clear();
      for (GameTexture& texture : textures) {
        if (texture.state == State::RELEASED) {
          texture.state = State::FREE;
        } else if (texture.state != State::FREE) {
          texture.state = State::NEW;
          texture.held = texture.sending = false;
          texture.content = true;
        }
      }
      probes_sent = false;
      return;
    }
    if (output.serial != serial) {  // never read: all of it again
      probes_sent = false;
      for (const uint32_t id : sent_defines) {
        if (GameTexture* texture = Find(id); texture != nullptr && texture->state == State::LIVE) {
          texture->state = State::NEW;
        }
      }
      for (const uint32_t id : sent_runs) {
        if (GameTexture* texture = Find(id); texture != nullptr && texture->state != State::RELEASED) {
          Send(texture, texture->first, texture->first, texture->mips);
        }
      }
      releases.insert(releases.end(), sent_releases.begin(), sent_releases.end());
      return;
    }
    const auto wants = std::span(output.wants).first(output.want_count);
    if (probing) {
      if ((output.probe_done & 15u) == 15u) {
        probing = false;
      } else if (std::ranges::any_of(wants, [](const hit::Want& want) { return want.id < hit::FIRST_ID; })) {
        probes_sent = false;
      }
      return;
    }
    for (const hit::Want& want : wants) {
      GameTexture* texture = Find(want.id);
      if (texture == nullptr || !texture->held) continue;
      texture->first = want.first_mip;
      if (texture->state == State::RELEASED) {
        texture->content = texture->content && want.held_first != texture->mips;
        continue;
      }
      const bool whole = texture->sending && texture->end == texture->mips;
      if (whole && texture->send_target == want.first_mip && want.held_first != texture->mips) continue;
      const uint32_t end = (whole ? texture->mips : want.held_first);
      if (want.first_mip < end) {
        Send(texture, want.first_mip, want.first_mip, end);
        texture->later = send_later;
      } else {
        texture->sending = false;
      }
    }
    for (const uint32_t id : std::span(output.forgotten).first(output.forgotten_count)) {
      GameTexture* texture = Find(id);
      if (texture == nullptr) continue;
      if (texture->state == State::RELEASED) {
        texture->state = State::FREE;
      } else {
        texture->state = State::NEW;
        texture->held = texture->sending = false;
      }
    }
  }

  enum class Kind : uint32_t { RUNS, LOST, NOT_RUN };
  void Step(Kind kind = Kind::RUNS) {
    ++value;
    card.list = value;
    manager->TestWorkerIdle();
    {
      const std::scoped_lock lock(manager->worker_mutex_);
      for (auto& made : manager->made_) later.emplace_back(value + heap_lists - 1, std::move(made));
      manager->made_.clear();
      std::erase_if(later, [&](auto& entry) {
        if (entry.first > value) return false;
        manager->made_.push_back(std::move(entry.second));
        return true;
      });
    }
    Fill();
    if (kind != Kind::LOST) {
      manager->test_budget_ = budget;
      manager->test_seconds_ = static_cast<double>(value) / 60.;
      manager->test_first_mip_.assign(next_id, 0);
      for (const GameTexture& texture : textures) {
        if (texture.state == State::FREE) continue;
        const uint32_t smallest = (texture.id < manager->textures_.size() ? manager->textures_[texture.id].minimum_first : texture.first);
        const bool lowest = texture.state == State::RELEASED || (!texture.keep_top && !texture.fixed && manager->Used() > budget);
        manager->test_first_mip_[texture.id] = static_cast<uint8_t>(lowest ? smallest : std::min(texture.target, smallest));
      }
      Record(kind);
      manager->TestWorkerIdle();  // what it destroys is judged by this list's fence
    }
    card.completed = std::max<uint64_t>(card.completed, value - std::min<uint64_t>(value, behind));
    ReadAnswer();
  }

  void Record(Kind kind) {
    const uint32_t taken = manager->taken_;
    const uint32_t session_before = manager->session_;
    const bool reset = manager->rows_reset_;
    std::vector<bool> loaded;
    for (const auto& texture : manager->textures_) loaded.push_back(texture.load.resource != nullptr);
    manager->Record(list.Get(), value, card.completed);
    const bool took = manager->taken_ != taken;
    if ((reset || manager->session_ != session_before) && !manager->rows_reset_) {
      rows.clear();
    }
    if (took) {
      for (const auto& [id, row] : manager->rows_) {
        if (row.mips == 0) {
          rows.erase(id);
        } else {
          rows[id] = row.descriptor;
        }
        ++sizes_changed;
      }
      for (const auto& pool : manager->pools_) {
        if (pool.waiting && !pool.asked && !manager->textures_[pool.waiting->id].awaited && !std::ranges::binary_search(manager->touched_, pool.waiting->id)) {
          Broke("one waits though its chunk came");
        }
        if (!pool.waiting || !manager->textures_[pool.waiting->id].now.resource || pool.waiting->first >= manager->textures_[pool.waiting->id].now.first) continue;
        for (uint32_t id = 0; id < manager->textures_.size() && id < loaded.size(); ++id) {
          const auto& texture = manager->textures_[id];
          const bool raised = texture.load.resource && !loaded[id] && texture.now.resource && texture.load.first < texture.now.first;
          if (raised && manager->Used() + pool.waiting->bytes + manager->largest_cut_ > manager->budget_) Broke("a raise took the room of one that waits");
        }
      }
      for (uint32_t id = 1; id < hit::FIRST_ID && id < manager->textures_.size(); ++id) {
        if (manager->textures_[id].awaited && (manager->probe_done_ & (1u << (id - 1))) != 0) {
          Broke("an answered probe is awaited");
        }
      }
      // Those that Change begins. An update of more than one list has its second texture, or waits for the room for it, beside the
      // 16: the game's write can not be refused.
      if (std::ranges::count_if(manager->textures_, [&](const auto& texture) { return (texture.now.resource || texture.load.resource) && manager->Changing(texture) && !(texture.now.resource && texture.cut_value <= manager->completed_ && (!texture.load.resource || texture.load.first == texture.now.first)); })
          > 16) {
        Broke("more than 16 changes");
      }
    }
    if (trace) {
      Print(took);
    }
    if (kind == Kind::NOT_RUN) {
      manager->NotRun(value);
      return;
    }
    for (const auto& [id, descriptor] : rows) {
      if (id >= manager->textures_.size() || !manager->textures_[id].now.resource || manager->textures_[id].now.descriptor != descriptor) {
        Broke("a row names what is not held");
        continue;
      }
      static_cast<no_card::Resource*>(manager->textures_[id].now.resource.Get())->last_list = value;
    }
    manager->TestTraced(value);
  }

  void Print(bool took) const {
    std::printf("  list %llu%s: used %llu KiB of %llu, heaps made %u, let go of %u;", value, took ? "" : " (nothing taken)", manager->Used() / KIB, manager->BudgetBytes() / KIB, card.heaps_made.load(),
                manager->test_heaps_let_go_);
    for (const auto& pool : manager->pools_) {
      std::printf(" %zu chunks%s", pool.heaps.size(), pool.asked ? " + 1 asked" : "");
      if (pool.waiting) {
        std::printf(", %u waits for mip %u", pool.waiting->id, pool.waiting->first);
      }
      std::printf(";");
    }
    for (const GameTexture* texture : {&textures.front(), &textures.back()}) {
      if (texture->id >= manager->textures_.size()) continue;
      const auto& held = manager->textures_[texture->id];
      std::printf(" %u: state %u wants %u holds %d%s%s;", texture->id, static_cast<uint32_t>(texture->state), texture->target, held.now.resource ? static_cast<int>(held.now.first) : -1,
                  held.load.resource ? " loads" : "", held.awaited ? " awaited" : "");
    }
    std::puts("");
  }

  // What a texture of the game's ends with: its first mip, 1000 more with old bytes, or nothing.
  [[nodiscard]] int End(size_t index) const {
    const GameTexture& texture = textures[index];
    if (texture.state != State::LIVE) return -1;
    if (!manager->TestResident(texture.id)) return -2;
    return static_cast<int>(manager->TestFirst(texture.id)) + (manager->textures_[texture.id].version == texture.version ? 0 : 1000);
  }
  // The bars of a whole row's end.
  void Close() {
    manager->TestWorkerIdle();
    const uint64_t used = manager->Used();
    for (const GameTexture& texture : textures) {
      if (texture.state != State::LIVE || !manager->TestResident(texture.id)) continue;
      const auto& held = manager->textures_[texture.id];
      const auto bytes = [&](uint32_t first) { return manager->BytesFrom(held, first); };
      const bool lowest = !texture.keep_top && !texture.fixed && used > budget;
      const uint32_t target = (lowest ? held.minimum_first : std::min(texture.target, held.minimum_first));
      if (target > held.now.first && (used > budget || used + bytes(target) <= budget)) Broke("a cut that did not come");
      if (used > budget && texture.keep_top && held.now.first < held.minimum_first) Broke("above the budget with an opacity source to cut");
      for (uint32_t first = target; first < held.now.first; ++first) {
        if (used + bytes(first) + manager->largest_cut_ <= budget) Broke("a raise that did not come");
        if (!texture.keep_top) break;
      }
    }
    for (const auto& pool : manager->pools_) {
      if (pool.waiting) Broke("one waits at the end");
      if (pool.asked) Broke("a chunk on its way at the end");
    }
    if (std::ranges::any_of(manager->textures_, [](const auto& texture) { return texture.load.resource || texture.awaited; })) Broke("a change on its way at the end");
    if (card.destroyed_early != 0 || manager->test_freed_in_flight_ != 0) Broke("something destroyed early");
    if (card.overlaps != 0) Broke("a place given twice");
    if (card.wrong_barriers != 0 || card.wrong_copies != 0) Broke("a wrong barrier or copy");
    if (manager->test_unaliased_ != 0) Broke("no aliasing barrier before a first copy");
    if (manager->test_idle_heaps_ > 1) Broke("more than one empty chunk of a kind");
    if (manager->Used() != manager->TestCountAlive() || manager->HeldBytes() != manager->TestCountHeld() || manager->heaps_bytes_ != card.heap_bytes) Broke("counted is not alive");
  }
};

enum Role : uint32_t { FIRST, RAISE, CUT, TOP_RAISE, TOP_RAISE_COARSER, TOP_CUT, UPDATE, ROLES };
constexpr std::array<const char*, ROLES> ROLE_NAMES = {"first bytes", "raise", "cut", "opacity raise", "opacity raise, coarser fits", "opacity cut", "update of two lists"};
enum Event : uint32_t {
  NOTHING,
  RELEASE,
  RELEASE_AND_AGAIN,
  TARGET_BACK,
  TARGET_OTHER,
  KEEP_TOP,
  WRITE,
  WRITE_SLOW,
  WRITE_SIX,
  BUDGET_DOWN,
  BUDGET_UP,
  BUDGET_TIGHT,
  MEMORY_FREE,
  MEMORY_SHORT,
  NOT_RUN,
  LOST,
  OTHERS_CHANGE,
  OTHERS_GO,
  SECOND_LARGE,
  SECOND_SMALL,
  SECOND_TAKES_BUDGET,
  NO_HEAP,
  NO_HEAP_THREE,
  HALF_HEAP,
  NEW_PAGES,
  CROWD,
  EVENTS
};
constexpr std::array<const char*, EVENTS> EVENT_NAMES = {
    "nothing", "let go of", "let go of and drawn again", "its old size again", "another size", "an opacity source now", "written", "written in two lists", "written in six lists", "budget down", "budget up", "budget tight",
    "memory free", "memory short", "a list did not run", "a list lost", "others change", "others go", "a second large one", "a second small one", "a second one takes the budget", "no heap", "no heap three times",
    "half a heap", "new pages", "twenty others change all the time"};
// How many changes each is that may leave a chunk without its texture (the crowd has room in the chunks there are; where the budget
// binds it is one more, see Judge: its cuts hold both sizes for a while, and an opacity source takes the finest that fits then).
constexpr std::array<uint32_t, EVENTS> WEIGHTS = {0, 1, 2, 1, 1, 1, 1, 1, 6, 1, 1, 1, 2, 1, 2, 1, 12, 1, 1, 1, 1, 1, 1, 1, 1, 0};
constexpr uint32_t FIRST_LISTS = 4;
constexpr uint32_t GAPS = 4;
constexpr uint32_t TIMES = 10;  // a chunk takes 1 to 3 lists; the fence 1 or 3 behind, or 2 and the bytes two lists later; and memory not short
constexpr uint32_t ROWS = uint32_t{ROLES} * EVENTS * EVENTS * FIRST_LISTS * GAPS * TIMES;
constexpr uint32_t QUIET = 60;
constexpr uint32_t CALM = 20;

struct Row {
  uint32_t role = 0;
  uint32_t first = 0;
  uint32_t second = 0;
  uint32_t first_list = 0;
  uint32_t second_list = 0;
  uint32_t heap_lists = 1;
  uint32_t behind = 1;
  uint32_t send_later = 0;
  bool memory_short = true;
  explicit Row(uint32_t number) {
    const auto take = [&number](uint32_t count) { return std::exchange(number, number / count) % count; };
    if (const uint32_t time = take(TIMES); time == TIMES - 1) {
      memory_short = false;
    } else {
      heap_lists = 1 + (time % 3);
      behind = std::array{1u, 3u, 2u}[time / 3];
      send_later = (time / 3 == 2 ? 2 : 0);
    }
    first_list = take(FIRST_LISTS);
    second_list = first_list + take(GAPS);
    second = take(EVENTS);
    first = take(EVENTS);
    role = number;
  }
  [[nodiscard]] bool Has(Event event) const { return first == event || second == event; }
  // Then who comes first keeps its size, and an opacity source goes up only with a cut's room to spare: more than one end is right.
  [[nodiscard]] bool BudgetBinds() const { return role == TOP_RAISE_COARSER || role == TOP_CUT || Has(BUDGET_DOWN) || Has(BUDGET_TIGHT) || Has(SECOND_TAKES_BUDGET); }
  [[nodiscard]] std::string Name() const {
    return std::string(ROLE_NAMES[role]) + "; " + EVENT_NAMES[first] + " in list " + std::to_string(first_list) + ", " + EVENT_NAMES[second] + " in list " + std::to_string(second_list) + "; a chunk takes "
           + std::to_string(heap_lists) + ", the fence " + std::to_string(behind) + " behind" + (send_later != 0 ? ", bytes two lists later" : "") + (memory_short ? "" : ", memory not short");
  }
};

constexpr uint32_t FILLERS = 9;

struct Played {
  std::vector<int> ends;
  std::string broken;
  uint32_t unused = 0;
  uint32_t chunks = 0;
};
// `room`: the same row with large chunks and memory never short.
Played Play(const Row& row, uint32_t process, bool room, bool trace) {
  World world(process, room ? 8192 * MIB : 40 * MIB);  // chunks of 320 and 16 MiB, or of 2.5 and 2
  const bool from_top = row.role == CUT || row.role == TOP_CUT || row.role == UPDATE;
  // A: 1,408 KiB, from mip 1 on 384.
  GameTexture a = {.width = 1024, .height = 1024, .mips = 11, .target = from_top ? 0u : 4u, .keep_top = row.role == TOP_CUT};
  if (row.role == FIRST) {
    a = {.view = DXGI_FORMAT_B8G8R8A8_UNORM, .width = 128, .height = 128, .mips = 8, .target = 1, .state = State::FREE};
  }
  world.Add(a);
  // 384 KiB each: six fill a chunk but for 256 KiB, three fill it beside A.
  for (uint32_t index = 0; index < FILLERS; ++index) world.Add({.width = 512, .height = 512, .mips = 10, .target = (from_top || index < 6) ? 0u : 3u, .fixed = true});
  const size_t crowd = world.textures.size();
  for (uint32_t index = 0; index < 20 && row.Has(CROWD); ++index) world.Add({.width = 128, .height = 128, .mips = 8, .target = 1, .fixed = true});
  const size_t crowd_end = world.textures.size();
  for (uint32_t step = 0; step < 16; ++step) world.Step();
  if (!room) {
    // Memory short: the empty chunks go; and no place left in the small ones, but where others are to find one.
    world.game_bytes = NO_MEMORY_LEFT;
    for (uint32_t round = 0; round < 4; ++round) {
      for (uint32_t step = 0; step < 4; ++step) world.Step();
      if (row.Has(SECOND_TAKES_BUDGET) || row.Has(CROWD)) continue;
      for (const auto& one : world.manager->pools_[Manager::POOL_SMALL].heaps) {
        for (const auto& [unit, count] : one->free) {
          for (uint32_t left = count; left != 0;) {
            const uint32_t units = std::min(left, 64u);
            world.Add({.view = DXGI_FORMAT_B8G8R8A8_UNORM, .width = 64, .height = 16 * units, .mips = 1, .fixed = true});
            left -= units;
          }
        }
      }
    }
    for (uint32_t step = 0; step < 6; ++step) world.Step();
    if (!row.memory_short) {
      world.game_bytes = 0;
    }
  }
  if (!world.broken.empty()) return {.broken = "before the row: " + world.broken};
  world.heap_lists = (room ? 1 : row.heap_lists);
  world.behind = row.behind;
  world.send_later = row.send_later;
  world.trace = trace;
  const uint64_t used = world.manager->Used();
  constexpr uint64_t LARGEST_CUT = 384 * KIB;
  constexpr uint64_t FOR_MIP_1 = 584 * KIB;
  const uint32_t start = world.textures[0].target;
  const uint32_t unused = world.card.heaps_unused;
  const uint32_t made = world.card.heaps_made;
  std::vector<size_t> seconds;
  uint32_t write_until = 0;
  uint32_t draw_at = UINT32_MAX;
  uint32_t others_until = 0;
  uint32_t crowd_until = 0;
  const auto write = [&](uint32_t slow) {
    GameTexture& texture = world.textures[0];
    if (texture.state != State::LIVE) return;
    ++texture.version;
    texture.slow = slow;
    World::Send(&texture, texture.first, texture.first, texture.mips);
  };
  const uint32_t lists = row.second_list + 1 + QUIET + (row.Has(OTHERS_CHANGE) || row.Has(WRITE_SIX) || row.Has(CROWD) ? 16 : 0);
  uint32_t calm_heaps = 0;
  uint32_t calm_let_go = 0;
  uint32_t calm_sizes = 0;
  for (uint32_t number = 0; number < lists; ++number) {
    if (number == lists - CALM) {
      calm_heaps = world.card.heaps_made;
      calm_let_go = world.manager->test_heaps_let_go_;
      calm_sizes = world.sizes_changed;
    }
    if (number == 0) {
      GameTexture& texture = world.textures[0];
      texture.target = (row.role == FIRST || row.role == CUT) ? 1 : 0;
      if (row.role == FIRST) {
        texture.state = State::NEW;
      } else if (row.role == TOP_RAISE || row.role == TOP_RAISE_COARSER) {
        texture.keep_top = true;
        texture.state = State::NEW;
        world.budget = (row.role == TOP_RAISE ? world.budget : used + FOR_MIP_1 + LARGEST_CUT);
      } else if (row.role == TOP_CUT) {
        world.budget = used - (512 * KIB);
      } else if (row.role == UPDATE) {
        write(1);
      }
    }
    auto kind = World::Kind::RUNS;
    for (const auto& [event, at] : {std::pair(row.first, row.first_list), std::pair(row.second, row.second_list)}) {
      if (number != at) continue;
      GameTexture& texture = world.textures[0];
      switch (event) {
        case RELEASE:
          world.Release(&texture);
          break;
        case RELEASE_AND_AGAIN:
          world.Release(&texture);
          draw_at = number + 3;
          break;
        case TARGET_BACK:
          texture.target = start;
          break;
        case TARGET_OTHER:
          texture.target = 2;
          break;
        case KEEP_TOP:
          texture.keep_top = true;
          texture.target = 0;
          texture.state = (texture.state == State::LIVE ? State::NEW : texture.state);
          break;
        case WRITE:
          write(0);
          break;
        case WRITE_SLOW:
          write(1);
          break;
        case WRITE_SIX:
          write_until = number + 6;
          break;
        case BUDGET_DOWN:
          world.budget = used - (1200 * KIB);
          break;
        case BUDGET_UP:
          world.budget = used + (64 * MIB);
          break;
        case BUDGET_TIGHT:
          world.budget = used + FOR_MIP_1 + LARGEST_CUT;
          break;
        case MEMORY_FREE:
          world.game_bytes = 0;
          break;
        case MEMORY_SHORT:
          world.game_bytes = (room ? 0 : NO_MEMORY_LEFT);
          break;
        case NOT_RUN:
          kind = World::Kind::NOT_RUN;
          break;
        case LOST:
          kind = World::Kind::LOST;
          break;
        case OTHERS_CHANGE:
          others_until = number + 16;
          break;
        case OTHERS_GO:
          for (size_t index = 1; index <= FILLERS; ++index) world.Release(&world.textures[index]);
          break;
        case SECOND_LARGE:
          seconds.push_back(world.Add({.width = 1024, .height = 1024, .mips = 11}));
          break;
        case SECOND_SMALL:
          seconds.push_back(world.Add({.view = DXGI_FORMAT_B8G8R8A8_UNORM, .width = 128, .height = 128, .mips = 8, .target = 1}));
          break;
        case SECOND_TAKES_BUDGET:
          // The last filler wants its mip 1 (128 KiB), and the budget has room for A's change or for that.
          world.textures[FILLERS].target = 1;
          world.budget = used + (1472 * KIB) + LARGEST_CUT;
          break;
        case NO_HEAP:
          world.card.no_memory = (room ? 0 : 2);
          break;
        case NO_HEAP_THREE:
          world.card.no_memory = (room ? 0 : 6);
          break;
        case HALF_HEAP:
          world.card.no_memory = (room ? 0 : 1);
          break;
        case NEW_PAGES:
          ++world.pages;
          break;
        case CROWD:
          crowd_until = number + 12;
          break;
        default:
          break;
      }
    }
    if (number == draw_at) {
      world.DrawAgain(0);
    }
    if (number < write_until) {
      write(0);
    }
    for (size_t index = 1; index < 4 && number <= others_until && others_until != 0; ++index) {
      GameTexture& texture = world.textures[index];
      if (number == others_until) {
        texture.target = 0;
      } else if (number % 4 == 0) {
        texture.target ^= 1u;
      }
    }
    for (size_t index = crowd; index < crowd_end; ++index) world.textures[index].target = (number < crowd_until && number / 2 % 2 == 0) ? 0 : 1;
    world.Step(kind);
  }
  world.Close();
  if (world.card.heaps_made != calm_heaps || world.manager->test_heaps_let_go_ != calm_let_go) world.Broke("chunks come or go in the last lists");
  if (world.sizes_changed != calm_sizes) world.Broke("sizes change in the last lists");
  Played played = {.broken = world.broken, .unused = world.card.heaps_unused - unused, .chunks = world.card.heaps_made - made};
  for (size_t index = 0; index <= FILLERS; ++index) played.ends.push_back(world.End(index));
  for (const size_t second : seconds) played.ends.push_back(world.End(second));
  return played;
}

// "": as it should be.
std::string Judge(uint32_t number, uint32_t process, bool trace, uint32_t* chunks) {
  const Row row(number);
  if (trace) {
    std::printf("row %u: %s\n with room:\n", number, row.Name().c_str());
  }
  const Played with_room = Play(row, process, true, trace);
  if (trace) {
    std::puts(" the row:");
  }
  const Played played = Play(row, process, false, trace);
  *chunks = played.chunks;
  if (!with_room.broken.empty()) return "with room: " + with_room.broken;
  if (!played.broken.empty()) return played.broken;
  if (!row.BudgetBinds() && played.ends != with_room.ends) {
    std::string ends = "another end than with room:";
    for (size_t index = 0; index < played.ends.size(); ++index) {
      if (played.ends[index] != with_room.ends[index]) {
        ends += " texture " + std::to_string(index) + " " + std::to_string(played.ends[index]) + " for " + std::to_string(with_room.ends[index]);
      }
    }
    return ends;
  }
  // The update is an event of its own: whole in one list by the time its chunk comes, it goes over the texture and needs none.
  const auto events = WEIGHTS[row.first] + WEIGHTS[row.second] + (row.role == UPDATE ? 1 : 0) + (row.BudgetBinds() ? std::ranges::count(std::array{row.first, row.second}, uint32_t{CROWD}) : 0);
  if (row.memory_short && played.unused > 2 * events) return "chunks let go of without a texture: " + std::to_string(played.unused);
  return "";
}

// No memory for the probes' textures of kind 0 and 1, in every order over so many lists.
constexpr uint32_t PROBE_LISTS = 6;
constexpr uint32_t PROBE_ROWS = 3u << (2 * PROBE_LISTS);
std::string Probes(uint32_t number, uint32_t process) {
  World world(process, 40 * MIB);
  world.game_bytes = NO_MEMORY_LEFT;
  world.behind = 1 + (number % 3);
  world.probing = true;
  for (uint32_t list = 0; list < PROBE_LISTS + 16; ++list) {
    world.card.no_place = (list < PROBE_LISTS ? ((number / 3) >> (2 * list)) & 3u : 0u);
    world.Step();
  }
  if (world.probing) world.Broke("the probing did not end");
  world.Close();
  return world.broken;
}

// Nothing happens but that the card is so full.
constexpr uint32_t AHEAD_ROWS = 40 * 4 * 3;
std::string Ahead(uint32_t number, uint32_t process) {
  World world(process, 40 * MIB);
  world.heap_lists = 1 + (number % 3);
  world.Add({.width = 1024, .height = 1024, .mips = 11});
  world.Add({.width = 64, .height = 64, .mips = 1});
  // First full, so that no chunk is empty: then both kinds are asked for ahead in the same list.
  world.card.others = 40 * MIB;
  for (uint32_t list = 0; list < 20; ++list) world.Step();
  world.card.others = (number / 3) * (256 * KIB);
  const uint32_t made = world.card.heaps_made;
  uint32_t calm_made = 0;
  uint32_t calm_let_go = 0;
  for (uint32_t list = 0; list < 160; ++list) {
    if (list == 120) {
      calm_made = world.card.heaps_made;
      calm_let_go = world.manager->test_heaps_let_go_;
    }
    world.Step();
  }
  if (world.card.heaps_made - made > 4) world.Broke("chunks made: " + std::to_string(world.card.heaps_made - made));
  if (world.card.heaps_made != calm_made || world.manager->test_heaps_let_go_ != calm_let_go) world.Broke("chunks come or go in the last lists");
  world.Close();
  return world.broken;
}

}  // namespace

int main(int count, char** arguments) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  const uint32_t process = 0x80000000u + (GetCurrentProcessId() * 16);  // no process has it, nor its next ones: the threads' blocks
  if (count > 2 && std::string_view(arguments[1]) == "row") {
    uint32_t chunks = 0;
    const std::string broken = Judge(static_cast<uint32_t>(std::strtoul(arguments[2], nullptr, 10)), process, true, &chunks);
    std::printf("%u chunks made; %s\n", chunks, broken.empty() ? "PASS" : broken.c_str());
    return broken.empty() ? 0 : 1;
  }
  const uint32_t threads = (count > 1) ? static_cast<uint32_t>(std::strtoul(arguments[1], nullptr, 10)) : 4;
  const uint32_t every = (count > 2) ? static_cast<uint32_t>(std::strtoul(arguments[2], nullptr, 10)) : 1;
  const uint32_t from = (count > 3) ? static_cast<uint32_t>(std::strtoul(arguments[3], nullptr, 10)) : 0;
  const uint32_t event = (count > 4) ? static_cast<uint32_t>(std::strtoul(arguments[4], nullptr, 10)) : EVENTS;
  const uint32_t others = (from == 0 && event == EVENTS) ? PROBE_ROWS + AHEAD_ROWS : 0;
  const ULONGLONG started = GetTickCount64();
  std::mutex mutex;
  std::map<std::string, std::pair<uint32_t, std::string>> failures;  // the bar -> how often, the first
  std::atomic<uint32_t> next = 0;
  uint32_t played = 0;
  uint32_t most_chunks = 0;
  std::vector<std::jthread> workers;
  for (uint32_t thread = 0; thread < threads; ++thread) {
    workers.emplace_back([&, thread] {
      for (uint32_t number = next++; number < others + ((ROWS - from + every - 1) / every); number = next++) {
        std::string broken;
        std::string name;
        uint32_t chunks = 0;
        for (uint32_t tries = 0; tries < 20; ++tries) {
          try {
            if (number < std::min(others, PROBE_ROWS)) {
              name = "probes " + std::to_string(number);
              broken = Probes(number, process + thread);
            } else if (number < others) {
              name = "ahead " + std::to_string(number - PROBE_ROWS);
              broken = Ahead(number - PROBE_ROWS, process + thread);
            } else {
              const uint32_t row = from + ((number - others) * every);
              if (event != EVENTS && !Row(row).Has(static_cast<Event>(event))) break;
              name = "row " + std::to_string(row) + ": " + Row(row).Name();
              broken = Judge(row, process + thread, false, &chunks);
            }
            break;
          } catch (const std::exception& error) {  // the PC's, such as no memory for a thread: again in a while
            broken = std::string("not judged, ") + error.what();
            std::this_thread::sleep_for(std::chrono::seconds(1));
          }
        }
        if (name.empty()) continue;
        const std::scoped_lock lock(mutex);
        ++played;
        most_chunks = std::max(most_chunks, chunks);
        if (broken.empty()) continue;
        auto& [times, first] = failures[name.substr(0, name.find(' ')) + "s: " + broken.substr(0, broken.find_first_of("0123456789"))];
        if (times++ < 6) {
          first += "\n    " + name + " -> " + broken;
        }
      }
    });
  }
  workers.clear();
  for (const auto& [bar, found] : failures) std::printf("  BAR FAILED in %u %s; the first: %s\n", found.first, bar.c_str(), found.second.c_str());
  std::printf("table: %u rows (%u of them the probes' and the chunks' ahead), at most %u chunks made in one, %.1f s\ntable: %s\n", played, others, most_chunks,
              static_cast<double>(GetTickCount64() - started) / 1000., failures.empty() ? "PASS" : "FAIL");
  return failures.empty() ? 0 : 1;
}
