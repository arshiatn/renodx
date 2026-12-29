/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The helper's part of the hit materials' textures (dlaa_helper/rt_hit_textures.hpp) as it ships, over a D3D12 of plain C++
// (no_card.hpp): what a texture that needs a new chunk goes through, every state crossed with every pair of events, the lists a
// chunk takes and the lists the fence is behind. No card, no driver, no clock: the same rows give the same lists. The add-on's
// side is a stand-in in hit_texture_pages.hpp's order (Write: this frame's list; Fill: the answer to the last one, then this one
// goes; Again, ReadAnswer, WriteTextures). Bars, written before a run:
//   rows    after 40 lists without events the last 20 make, ask for and let go of nothing and change no size; every texture ends
//           at the size it is asked for, or the budget has no room for that; where the budget never binds, as in the same row
//           with room for everything; in every list a texture that waits though its chunk came has its bytes awaited or was
//           written in that list, no raise takes the budget's room of one that waits, at most 16 changes that Change begins, one
//           empty chunk of a kind; every mip a row names has the bytes of the texture's version, no descriptor is written while a
//           list may read it, no word of the table is written twice in a list; nothing destroyed early, no place given twice or
//           not at its alignment, no wrong barrier or copy; at the end every texture that is drawn has its newest bytes; memory
//           short: at most one chunk of each kind an event goes unused.
//   probes  no memory for a probe of kind 0 or 1 in any of the 6 lists that send them: none that is answered is awaited, the
//           probing ends.
//   ahead   every use of the card in steps of 256 KiB: at most 4 chunks made in 160 lists, none of them let go of without a
//           texture ever in it, none made or let go of in the last 40.
//   jitter  the same, and the game's use goes up and down by 512 KiB every five lists: no chunk made in the last 200.
//   refused the PC gives no chunk or only small ones, the card is far from full: no chunk made, let go of or asked for in 200 lists.
//   first   an opacity source and textures of lower ids want their finest mip in the same list, room for one: the source has it.
//   budget  cards of 8 to 32 GB with the game, the helper, the textures both have open and 1.4 GB of other programs: the budget is Remix's
//           half of what is really free and our own, what is to stay free taken off before the half; memory is short above four fifths of
//           the card really taken; where nobody says what is free the other programs, and only they, are missing. Asked in every list, and as
//           it ships (at most once a second). The last rows plant a fault each and must miss the bar: the shared textures counted twice, the
//           others left out, the room in our own chunks left out, Windows' budget left out, the card asked in every list, what is to stay
//           free left out, the same taken off after the half.
//   other   a block of every older version, of the next one and of another size: not opened, nothing begun for it.
//   next    pages that are to follow are opened beside those in use, and let go of where they do not come any more or others do.
//   roles   the decoded route: a texture of one channel is read in all of them from now on, and its new bytes come in the list that
//           takes its old ones: its row is written once in that list, and it is the new texture's, not the empty one.
//   side    a texture of 4096 x 4096 whose finest mip every ray asks for, room for all of it, sized by Remix's policy: 2048 x 2048 on a
//           card of 8 GB or less (SetLargestSide), all of it on every other one, and on both for an opacity source.
//   random  up to 8 events over 45 lists and what a row may have beside them (Arm), all from the seed: the bars of the rows.
//   found   the random rows that showed a fault once.
// table.exe [threads] [every so many of the rows] [from this row on; after 0 the rows alone] [only rows with this event]
// table.exe random <threads> <rows> <first seed> [arms, else each seed its own]
// table.exe row <number> | one <seed> [arms] | <group> <number>: one row, list by list.
#include "../no_dialogs.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <optional>
#include <random>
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
constexpr uint32_t PAGE_STEP = 600;        // units between two runs of a list on their page: more than a run is wide
constexpr uint32_t WIDE_PAGE_STEP = 2048;  // the same for a texture of 4096, 1024 units and its smaller mips beside them

// What a random row may have beside its events.
enum Arm : uint32_t {
  OWN_HEAPS = 1,        // the texture A is larger than a chunk
  TWO_LISTS = 2,        // a frame has a second list of traces, with the same serial
  FENCE_JUMPS = 4,      // it goes on in every fifth list only
  KINDS_APART = 8,      // the small textures' chunks are late where the large ones' are not, and the other way round
  THREE_TOPS = 16,      // three of the others are opacity sources
  KEYS_LATE = 32,       // a texture's content key is there four lists later
  NEVER_OUT = 64,       // a lost list's request never goes out, six in a row
  PAGES_FULL = 128,     // the first bytes of a texture come in the list after its define, which is written before a loss of the define is known
  ALL_ARMS = 255,
  AGAIN_BEFORE = 256,   // planted fault: a lost list goes again as it did before review 5 (its M1)
};

struct GameTexture {
  DXGI_FORMAT view = DXGI_FORMAT_BC3_UNORM;
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t mips = 0;
  uint32_t target = 0;  // the first mip the test wants
  bool keep_top = false;
  bool fixed = false;  // it keeps its size when the use is above the budget
  bool one_channel = false;  // read so in all of its roles, on the decoded route
  uint32_t slow = 0;   // lists its next bytes take beside the first one
  uint32_t later = 0;  // lists before they come at all
  // The add-on's.
  enum class State : uint32_t { FREE, NEW, LIVE, RELEASED } state = State::NEW;
  uint32_t id = 0;
  uint32_t version = 1;
  bool held = false;
  bool content = true;  // drawn again, the helper's copy is still of its bytes
  uint64_t content_at = 0;  // the list its key is there from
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
  uint32_t arms = 0;
  uint32_t route = hit::ROUTE_BYTES;
  uint32_t page_step = PAGE_STEP;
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
  struct Frame {
    bool probes = false;
    std::vector<hit::Define> defines;
    std::vector<hit::Run> runs;
    std::vector<uint32_t> releases;
  };
  Frame written;  // this frame's, not in the block yet
  Frame sent;     // the block's, not answered yet
  std::vector<uint32_t> releases;
  std::string broken;  // the first bar a list broke
  uint32_t sizes_changed = 0;

  World(uint32_t process, uint64_t card_bytes, uint32_t given_arms = 0) : arms(given_arms) {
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
    manager->test_large_chunk_ = 320 * MIB;  // the rows' textures are laid out for its eighths on a small card
    while (!manager->Open(device.Get(), adapter.Get(), process, heap.Get(), 0, [] { return true; })) manager->TestWorkerIdle();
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
    texture->content = texture->content && !(texture->sending && texture->end == texture->mips) && texture->state == State::LIVE && value >= texture->content_at;
    texture->sending = false;
    texture->state = State::RELEASED;
    releases.push_back(texture->id);
  }
  void DrawAgain(size_t index) {
    GameTexture& texture = textures[index];
    if (texture.state != State::RELEASED && texture.state != State::FREE) return;
    if (texture.state == State::RELEASED && texture.content) {
      texture.state = State::NEW;
      return;
    }
    GameTexture fresh = {.view = texture.view, .width = texture.width, .height = texture.height, .mips = texture.mips, .target = texture.target, .keep_top = texture.keep_top};
    fresh.id = next_id++;
    GameTexture old = std::exchange(texture, fresh);  // let go of beside it
    textures.push_back(old);
  }

  // PageWriter::Write: this frame's list, before the answer to the last one is read.
  void Write() {
    Again(std::exchange(written, {}));  // of a frame whose request never went out
    const auto add_run = [&](hit::Run run) {
      run.page_x = static_cast<uint16_t>(page_step * written.runs.size());  // which run a copy is of, see JudgeBytes
      if (written.runs.size() >= 65536 / page_step) Broke("more runs than the test can tell apart");
      written.runs.push_back(run);
    };
    if (probing) {
      written.probes = !std::exchange(probes_sent, true);
      if (!written.probes) return;
      constexpr std::array<DXGI_FORMAT, hit::PAGE_KINDS> FORMATS = {DXGI_FORMAT_BC1_UNORM, DXGI_FORMAT_BC3_UNORM, DXGI_FORMAT_B8G8R8A8_UNORM,
                                                                    DXGI_FORMAT_B8G8R8X8_UNORM, DXGI_FORMAT_R8G8B8A8_UNORM, DXGI_FORMAT_R8_UNORM};
      for (uint32_t kind = 0; kind < FORMATS.size(); ++kind) {
        written.defines.push_back({.id = kind + 1, .size = hit::PROBE_SIZE | (hit::PROBE_SIZE << 16u), .mips = hit::PROBE_MIPS, .view_format = static_cast<uint32_t>(FORMATS[kind]),
                                   .flags = (kind == hit::PAGE_DECODED_R8 ? hit::DEFINE_ONE_CHANNEL : 0u)});
        add_run({.id = kind + 1, .version = 1, .mips = hit::PROBE_MIPS, .whole_update = 1});
      }
      return;
    }
    std::erase_if(releases, [&](uint32_t id) {  // drawn again since
      const GameTexture* texture = Find(id);
      return texture == nullptr || texture->state != State::RELEASED;
    });
    written.releases = std::exchange(releases, {});
    uint32_t first_textures = 0;
    for (GameTexture& texture : textures) {
      if (texture.state == State::NEW && (texture.held || texture.keep_top || first_textures < hit::MAX_FIRST_TEXTURES)) {
        written.defines.push_back({.id = texture.id, .size = texture.width | (texture.height << 16u), .mips = texture.mips, .view_format = static_cast<uint32_t>(texture.view),
                                   .flags = (texture.keep_top ? hit::DEFINE_KEEP_TOP : 0u) | (texture.one_channel ? hit::DEFINE_ONE_CHANNEL : 0u)});
        texture.state = State::LIVE;
        if (!std::exchange(texture.held, true)) {
          first_textures += texture.keep_top ? 0u : 1u;
          texture.first = hit::FirstOfMinimum(texture.width, texture.height, texture.mips, hit::PAGES[hit::FamilyOf(texture.view).kind].unit_texels, true);
          Send(&texture, texture.first, texture.first, texture.mips);
          texture.later = ((arms & PAGES_FULL) != 0 ? 1 : 0);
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
      add_run({.id = texture.id, .version = texture.version, .target_first = static_cast<uint8_t>(texture.send_target), .first_mip = static_cast<uint8_t>(texture.next),
               .mips = static_cast<uint8_t>(mips), .whole_update = static_cast<uint8_t>(whole ? 1 : 0)});
      texture.next += mips;
      texture.sent_before = true;
      texture.sending = texture.next < texture.end;
    }
  }

  // PageWriter::Fill: the answer to the last list, then this one into the block.
  void Fill() {
    if (serial != 0) ReadAnswer();
    auto& input = block->to_helper;
    input.session = session;
    input.serial = ++serial;
    input.epoch = 0;
    input.route = route;
    input.pages_serial = pages;
    input.game_bytes = game_bytes;
    input.relation_count = 0;
    input.define_count = static_cast<uint32_t>(written.defines.size());
    input.run_count = static_cast<uint32_t>(written.runs.size());
    input.release_count = static_cast<uint32_t>(written.releases.size());
    std::ranges::copy(written.defines, input.defines.begin());
    std::ranges::copy(written.runs, input.runs.begin());
    std::ranges::copy(written.releases, input.releases.begin());
    input.value = serial;
    sent = std::exchange(written, {});
  }

  // PageWriter::Again: `frame` never reached the helper.
  void Again(const Frame& frame) {
    if (frame.probes) {
      probes_sent = false;
    }
    for (const hit::Define& define : frame.defines) {
      GameTexture* texture = Find(define.id);
      if (texture == nullptr || texture->state != State::LIVE) continue;
      texture->state = State::NEW;
      if ((arms & AGAIN_BEFORE) != 0) continue;
      Send(texture, texture->first, texture->first, texture->mips);
      texture->later = ((arms & PAGES_FULL) != 0 ? 1 : 0);
    }
    for (const hit::Run& run : frame.runs) {
      GameTexture* texture = Find(run.id);
      if (texture == nullptr) continue;
      if (texture->state == State::RELEASED) {
        texture->content = texture->content && (arms & AGAIN_BEFORE) != 0;
        continue;
      }
      Send(texture, texture->first, texture->first, texture->mips);
    }
    releases.insert(releases.end(), frame.releases.begin(), frame.releases.end());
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
      written = {};
      sent = {};
      releases.clear();
      for (GameTexture& texture : textures) {
        if (texture.state == State::RELEASED) {
          texture.state = State::FREE;
        } else if (texture.state != State::FREE) {
          texture.state = State::NEW;
          texture.held = texture.sending = false;
          texture.content = true;
          texture.content_at = ((arms & KEYS_LATE) != 0 ? value + 4 : 0);
        }
      }
      probes_sent = false;
      return;
    }
    const Frame last = std::exchange(sent, {});
    if (output.serial != serial) {  // never read: all of it again
      Again(last);
      return;
    }
    const auto wants = std::span(output.wants).first(output.want_count);
    if (probing) {
      constexpr uint32_t ASKED = (1u << hit::PAGE_KINDS) - 1u;
      if ((output.probe_done & ASKED) == ASKED) {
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
      for (auto& made : manager->made_) later.emplace_back(value + ((arms & KINDS_APART) != 0 && made.first.kind == Manager::POOL_SMALL ? 3 - heap_lists : heap_lists - 1), std::move(made));
      manager->made_.clear();
      std::erase_if(later, [&](auto& entry) {
        if (entry.first > value) return false;
        manager->made_.push_back(std::move(entry.second));
        return true;
      });
    }
    Write();
    if (kind != Kind::LOST || (arms & NEVER_OUT) == 0) {
      Fill();
    }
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
      if ((arms & TWO_LISTS) != 0) {
        card.list = ++value;
        card.completed = std::max<uint64_t>(card.completed, value - std::min<uint64_t>(value, behind + 1));
        const bool traced = std::exchange(trace, false);
        Record(Kind::RUNS);
        trace = traced;
      }
    }
    if ((arms & FENCE_JUMPS) == 0 || value % 5 == 0) {
      card.completed = std::max<uint64_t>(card.completed, value - std::min<uint64_t>(value, behind));
    }
  }

  // Whose bytes each mip on the card has, from the list's copies: every row's texture is whole, of its version.
  void JudgeBytes() {
    if (card.wrong_places != 0) Broke("a place not at its alignment");
    const auto content = [](ID3D12Resource* resource) -> auto& { return static_cast<no_card::Resource*>(resource)->content; };
    for (const auto& copy : manager->copies_) {
      const hit::Run& run = block->to_helper.runs[copy.from[0] / page_step];
      content(copy.to)[copy.mip] = {run.id, run.version, copy.mip + run.target_first};
    }
    for (const auto& move : manager->moves_) std::ranges::copy(std::span(content(move.from)).subspan(move.from_mip, move.mips), content(move.to).begin() + move.to_mip);
    for (const auto& [id, descriptor] : rows) {
      if (id >= manager->textures_.size() || !manager->textures_[id].now.resource) continue;
      const auto& texture = manager->textures_[id];
      uint32_t mip = texture.now.first;
      if (std::ranges::any_of(content(texture.now.resource.Get()), [&](const auto& bytes) { return bytes != std::tuple(id, texture.version, mip++); })) Broke("a texture's bytes are not its version's");
    }
    // What a bake is handed (Whole): every mip from 0 on, all of the version it says.
    for (uint32_t id = hit::FIRST_ID; id < manager->textures_.size(); ++id) {
      const auto whole = manager->Whole(id);
      if (whole.resource == nullptr) continue;
      const auto& bytes = content(whole.resource);
      uint32_t mip = 0;
      if (bytes.size() != manager->textures_[id].mips || std::ranges::any_of(bytes, [&](const auto& one) { return one != std::tuple(id, whole.version, mip++); })) {
        Broke("a bake is handed a texture without all of its mips, or of two versions");
      }
    }
    for (const uint64_t view : card.views) {
      const auto named = manager->test_named_.find(static_cast<uint32_t>(view - 2));  // the first two: the table, the feedback
      if (view >= 2 && named != manager->test_named_.end() && named->second > card.completed) Broke("a descriptor written while a list may read it");
    }
  }

  void Record(Kind kind) {
    const uint32_t taken = manager->taken_;
    const uint32_t session_before = manager->session_;
    const bool reset = manager->rows_reset_;
    std::vector<bool> loaded;
    for (const auto& texture : manager->textures_) loaded.push_back(texture.load.resource != nullptr);
    card.views.clear();
    card.words.clear();
    manager->Record(list.Get(), value, card.completed, block->to_helper.value);
    std::vector<uint64_t> places;
    for (const auto& word : card.words) places.push_back(word.Dest);
    std::ranges::sort(places);
    if (std::ranges::adjacent_find(places) != places.end()) Broke("a word of the table written twice in one list");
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
      JudgeBytes();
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
      // Those that Change begins. A texture's first bytes and an update that take more than one list have their new texture, or
      // wait for the room for it, beside the 16: the game's write can not be refused.
      if (std::ranges::count_if(manager->textures_, [&](const auto& texture) { return texture.now.resource && (texture.cut_value > manager->completed_ || (texture.load.resource && texture.load.first != texture.now.first)); })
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
    for (uint32_t id = 1; id < hit::FIRST_ID && id < manager->textures_.size() && probing; ++id) {
      std::printf(" probe %u%s%s;", id, manager->textures_[id].awaited ? " awaited" : "", (manager->probe_done_ & (1u << (id - 1))) != 0 ? " done" : "");
    }
    for (size_t index = 0; index < textures.size(); index += std::max<size_t>(textures.size() - 1, 1)) {
      const GameTexture* texture = &textures[index];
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
      if (texture.state != State::LIVE) continue;
      if (!manager->TestResident(texture.id)) {
        Broke("drawn without bytes at the end");
        continue;
      }
      const auto& held = manager->textures_[texture.id];
      if (held.version != texture.version) Broke("old bytes at the end");
      if (held.now.first == 0 && manager->Whole(texture.id).resource == nullptr) Broke("all of a texture is there and no bake gets it");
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
      uint64_t free = 0;
      for (const auto& one : pool.heaps) {
        for (const auto& [unit, units] : one->free) free += (one->own ? 0 : units * Manager::UNIT);
      }
      if (free != pool.free_bytes) Broke("a kind's free bytes are not what its chunks have free");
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
  uint32_t arms = 0;
  std::vector<std::pair<uint32_t, uint32_t>> more;  // events and their lists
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
  [[nodiscard]] bool Has(Event event) const { return first == event || second == event || std::ranges::any_of(more, [&](const auto& one) { return one.first == event; }); }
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
};
// `room`: the same row with large chunks and memory never short.
Played Play(const Row& row, uint32_t process, bool room, bool trace) {
  World world(process, room ? 8192 * MIB : 40 * MIB, row.arms);  // chunks of 320 and 16 MiB, or of 2.5 and 2
  const bool from_top = row.role == CUT || row.role == TOP_CUT || row.role == UPDATE;
  // A: 1,408 KiB, from mip 1 on 384; four times that where it is larger than a chunk.
  const bool own = (row.arms & OWN_HEAPS) != 0;
  GameTexture a = {.width = own ? 2048u : 1024u, .height = own ? 2048u : 1024u, .mips = own ? 12u : 11u, .target = from_top ? 0u : 4u, .keep_top = row.role == TOP_CUT};
  if (row.role == FIRST) {
    a = {.view = DXGI_FORMAT_B8G8R8A8_UNORM, .width = 128, .height = 128, .mips = 8, .target = 1, .state = State::FREE};
  }
  world.Add(a);
  // 384 KiB each: six fill a chunk but for 256 KiB, three fill it beside A.
  for (uint32_t index = 0; index < FILLERS; ++index) world.Add({.width = 512, .height = 512, .mips = 10, .target = (from_top || index < 6) ? 0u : 3u, .fixed = true});
  for (uint32_t index = 4; index < 7 && (row.arms & THREE_TOPS) != 0; ++index) {
    world.textures[index].keep_top = true;
    world.textures[index].fixed = false;
  }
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
  const uint64_t largest_cut = (own ? 1408 : 384) * KIB;
  const uint64_t for_mip_1 = (own ? 1608 : 584) * KIB;
  const uint32_t start = world.textures[0].target;
  const uint32_t unused = world.card.heaps_unused;
  std::vector<size_t> seconds;
  uint32_t write_until = 0;
  uint32_t draw_at = UINT32_MAX;
  uint32_t others_until = 0;
  uint32_t crowd_until = 0;
  const auto write = [&](uint32_t slow) {
    GameTexture& texture = world.textures[0];
    if (texture.state != State::LIVE) return;
    ++texture.version;
    texture.content = true;
    texture.content_at = ((row.arms & KEYS_LATE) != 0 ? world.value + 4 : 0);
    texture.slow = slow;
    World::Send(&texture, texture.first, texture.first, texture.mips);
  };
  uint32_t lost_until = 0;
  std::vector<std::pair<uint32_t, uint32_t>> events = {{row.first, row.first_list}, {row.second, row.second_list}};
  events.insert(events.end(), row.more.begin(), row.more.end());
  const uint32_t lists = std::ranges::max(events, {}, &std::pair<uint32_t, uint32_t>::second).second + 1 + QUIET + (row.more.empty() && row.arms == 0 ? 0 : 40) + (row.Has(OTHERS_CHANGE) || row.Has(WRITE_SIX) || row.Has(CROWD) ? 16 : 0);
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
        world.budget = (row.role == TOP_RAISE ? world.budget : used + for_mip_1 + largest_cut);
      } else if (row.role == TOP_CUT) {
        world.budget = used - (512 * KIB);
      } else if (row.role == UPDATE) {
        write(1);
      }
    }
    auto kind = World::Kind::RUNS;
    for (const auto& [event, at] : events) {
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
          world.budget = used + for_mip_1 + largest_cut;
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
          lost_until = number + ((row.arms & NEVER_OUT) != 0 ? 6 : 1);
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
          world.budget = used + ((own ? 5568 : 1472) * KIB) + largest_cut;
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
    if (number < lost_until) {
      kind = World::Kind::LOST;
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
  Played played = {.broken = world.broken, .unused = world.card.heaps_unused - unused};
  for (size_t index = 0; index <= FILLERS; ++index) played.ends.push_back(world.End(index));
  for (const size_t second : seconds) played.ends.push_back(world.End(second));
  return played;
}

// "": as it should be.
std::string Judge(uint32_t number, uint32_t process, bool trace) {
  const Row row(number);
  if (trace) {
    std::printf("row %u: %s\n with room:\n", number, row.Name().c_str());
  }
  const Played with_room = Play(row, process, true, trace);
  if (trace) {
    std::puts(" the row:");
  }
  const Played played = Play(row, process, false, trace);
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

// No memory for the probes' textures of kind 0 and 1, in every order over so many of the lists that have them: every second one,
// since a list is written before the answer to the last one is read, from the one that finds their first chunk.
constexpr uint32_t PROBE_LISTS = 6;
constexpr uint32_t PROBE_ROWS = 3u << (2 * PROBE_LISTS);
std::string Probes(uint32_t number, uint32_t process, bool trace) {
  World world(process, 40 * MIB);
  world.game_bytes = NO_MEMORY_LEFT;
  world.behind = 1 + (number % 3);
  world.probing = true;
  world.trace = trace;
  constexpr uint32_t FIRST_WITH_ROOM = 4;
  for (uint32_t list = 0; list < FIRST_WITH_ROOM + (2 * PROBE_LISTS) + 16; ++list) {
    world.card.no_place = (list >= FIRST_WITH_ROOM && list < FIRST_WITH_ROOM + (2 * PROBE_LISTS)) ? ((number / 3) >> ((list - FIRST_WITH_ROOM) / 2 * 2)) & 3u : 0u;
    world.Step();
  }
  if (world.probing) world.Broke("the probing did not end");
  world.Close();
  return world.broken;
}

// A block another build's add-on made (hit_textures.h: BLOCK_VERSION goes up with every change of the layout or of a page).
constexpr uint32_t OTHER_ROWS = hit::BLOCK_VERSION + 2;
std::string Other(uint32_t number, uint32_t process, bool /*trace*/) {
  World world(process, 40 * MIB);
  world.block->version = (number < hit::BLOCK_VERSION) ? number : hit::BLOCK_VERSION + 1;
  if (number == OTHER_ROWS - 1) {
    world.block->version = hit::BLOCK_VERSION;
    world.block->bytes = sizeof(hit::Block) - 8;
  }
  Manager manager;
  if (manager.Open(world.device.Get(), world.adapter.Get(), process, world.heap.Get(), 0, [] { return true; }) || manager.worker_.joinable()) world.Broke("another build's block is taken");
  return world.broken;
}

// The add-on makes pages that are to follow, and takes them back before it changes over: for others (row 1), or for none (row 0).
constexpr uint32_t NEXT_ROWS = 2;
std::string Next(uint32_t number, uint32_t process, bool trace) {
  World world(process, 8192 * MIB);
  world.trace = trace;
  world.Add({.width = 1024, .height = 1024, .mips = 11});
  for (uint32_t list = 0; list < 20; ++list) world.Step();
  auto& input = world.block->to_helper;  // Fill leaves these two alone
  uint32_t serial = 100;
  for (uint32_t set = 0; set <= number; ++set) {
    input.next_serial = ++serial;
    input.next_kinds = 3u << set;
    for (uint32_t list = 0; list < 4; ++list) world.Step();
    if (world.block->to_addon.next_open != serial) world.Broke("the pages that are to follow are not open");
  }
  input.next_serial = 0;
  input.next_kinds = 0;
  for (uint32_t list = 0; list < 4; ++list) world.Step();
  if (world.block->to_addon.next_open != 0) world.Broke("pages that do not come any more are said to be open");
  if (world.manager->opened_pages_) world.Broke("pages that do not come any more are kept");
  world.Close();
  return world.broken;
}

// One texture's two rows of one list: the empty one as its old bytes go, then the new ones'.
constexpr uint32_t ROLE_ROWS = 3 * 3 * 2;
std::string Roles(uint32_t number, uint32_t process, bool trace) {
  World world(process, 8192 * MIB);
  world.trace = trace;
  world.route = hit::ROUTE_DECODED;
  world.heap_lists = 1 + (number % 3);
  world.behind = 1 + (number / 3 % 3);
  world.Add({.view = DXGI_FORMAT_R8G8B8A8_UNORM, .width = 256, .height = 256, .mips = 9, .keep_top = number / 9 != 0, .one_channel = true});
  world.Add({.view = DXGI_FORMAT_R8G8B8A8_UNORM, .width = 256, .height = 256, .mips = 9});  // its chunks have room for the other one
  for (uint32_t list = 0; list < 20; ++list) world.Step();
  GameTexture& texture = world.textures[0];
  if (world.End(0) != 0 || world.manager->textures_[texture.id].kind != hit::PAGE_DECODED_R8) world.Broke("the texture of one channel is not there");
  texture.one_channel = false;
  texture.state = State::NEW;  // PageWriter::AddRole: told again, with its smallest size's bytes
  texture.held = false;
  world.Step();
  const auto& held = world.manager->textures_[texture.id];
  if (!held.now.resource || held.kind != hit::PAGE_DECODED_RGBA8) world.Broke("the new bytes did not come in the list that took the old ones");
  const auto expected = std::bit_cast<std::array<UINT, sizeof(HitTextureEntry) / sizeof(UINT)>>(
      HitTextureEntry{.descriptor = held.now.descriptor, .first_mip = held.now.first, .mips = texture.mips, .size = texture.width | (texture.height << 16u)});
  const uint64_t place = world.manager->table_->GetGPUVirtualAddress() + (uint64_t{texture.id} * sizeof(HitTextureEntry));
  std::vector<UINT> written;
  for (const auto& word : world.card.words) {
    if (word.Dest >= place && word.Dest < place + sizeof(HitTextureEntry)) {
      written.push_back(word.Value);
    }
  }
  if (trace) std::printf("  words written for its row: %zu, of them for mips: %u\n", written.size(), written.size() > 2 ? written[2] : 0);
  if (!std::ranges::equal(written, expected)) world.Broke("the row is not written once, as the new texture's");
  for (uint32_t list = 0; list < QUIET; ++list) world.Step();
  if (world.End(0) != 0) world.Broke("the texture of all channels is not whole");
  world.Close();
  return world.broken;
}

// Nothing happens but that the card is so full.
constexpr uint32_t AHEAD_ROWS = 40 * 4 * 3;
std::string Ahead(uint32_t number, uint32_t process, bool trace) {
  World world(process, 40 * MIB);
  world.trace = trace;
  world.heap_lists = 1 + (number % 3);
  world.Add({.width = 1024, .height = 1024, .mips = 11});
  world.Add({.width = 64, .height = 64, .mips = 1});
  // First full, so that no chunk is empty: then both kinds are asked for ahead in the same list.
  world.card.others = 40 * MIB;
  for (uint32_t list = 0; list < 20; ++list) world.Step();
  world.card.others = (number / 3) * (256 * KIB);
  const uint32_t made = world.card.heaps_made;
  const uint32_t unused = world.card.heaps_unused;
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
  if (world.card.heaps_unused != unused) world.Broke("chunks made ahead and let go of at once: " + std::to_string(world.card.heaps_unused - unused));
  if (world.card.heaps_made != calm_made || world.manager->test_heaps_let_go_ != calm_let_go) world.Broke("chunks come or go in the last lists");
  world.Close();
  return world.broken;
}

// As Ahead, and the game's use goes up and down by a little around every place.
std::string Jitter(uint32_t number, uint32_t process, bool trace) {
  World world(process, 40 * MIB);
  world.trace = trace;
  world.heap_lists = 1 + (number % 3);
  world.Add({.width = 1024, .height = 1024, .mips = 11});
  world.Add({.width = 64, .height = 64, .mips = 1});
  world.card.others = 40 * MIB;
  for (uint32_t list = 0; list < 20; ++list) world.Step();
  uint32_t made = 0;
  for (uint32_t list = 0; list < 320; ++list) {
    if (list == 120) {
      made = world.card.heaps_made;
    }
    world.card.others = ((number / 3) * (256 * KIB)) + ((list / 5 % 2 == 0) ? 0 : 512 * KIB);
    world.Step();
  }
  if (world.card.heaps_made != made) world.Broke("chunks made: " + std::to_string(world.card.heaps_made - made));
  world.Close();
  return world.broken;
}

// The PC gives no whole chunk any more (its commit limit), though the card is far from full and less than half a chunk is free.
constexpr std::array<uint64_t, 5> REFUSED_ABOVE = {200, 100, 40, 12, 5};  // MiB, of a chunk's 320
constexpr uint32_t REFUSED_ROWS = 2 * REFUSED_ABOVE.size();
std::string Refused(uint32_t number, uint32_t process, bool trace) {
  World world(process, 8192 * MIB);
  world.trace = trace;
  world.Add({.width = 1024, .height = 1024, .mips = 11});
  world.Add({.width = 64, .height = 64, .mips = 1});
  for (uint32_t list = 0; list < 20; ++list) world.Step();
  for (uint32_t index = 0; index < 34; ++index) world.Add({.width = 2048, .height = 2048, .mips = 12});
  world.card.limit_all = number % 2 != 0;
  world.card.heap_limit = (REFUSED_ABOVE[number / 2] * MIB) + (world.card.limit_all ? world.card.heap_bytes.load() : 0);
  for (uint32_t list = 0; list < 60; ++list) world.Step();
  const auto count = [&] { return std::array{world.card.heaps_made.load(), world.manager->test_heaps_let_go_, world.card.refused.load()}; };
  const auto before = count();
  for (uint32_t list = 0; list < 200; ++list) world.Step();
  if (count() != before) world.Broke("chunks asked for in quiet lists, made: " + std::to_string(world.card.heaps_made - before[0]) + ", refused: " + std::to_string(world.card.refused - before[2]));
  world.Close();
  return world.broken;
}

// The policy's order of two raises is the ids'; an opacity source is paid first.
constexpr uint32_t FIRST_ROWS = 3 * 3 * 2 * 3;
std::string First(uint32_t number, uint32_t process, bool trace) {
  World world(process, 40 * MIB);
  world.trace = trace;
  world.heap_lists = 1 + (number % 3);
  world.behind = 1 + (number / 3 % 3);
  const uint32_t others = 1 + (number / 18);
  for (uint32_t index = 0; index <= others; ++index) world.Add({.width = 1024, .height = 1024, .mips = 11, .target = 4, .keep_top = index == others, .fixed = true});
  for (uint32_t list = 0; list < 16; ++list) world.Step();
  world.game_bytes = (number / 9 % 2 != 0) ? NO_MEMORY_LEFT : 0;
  for (uint32_t list = 0; list < 8; ++list) world.Step();
  world.budget = world.manager->Used() + ((1408 + 384 + 64) * KIB);  // one whole texture and a cut's room
  for (GameTexture& texture : world.textures) texture.target = 0;
  for (uint32_t list = 0; list < QUIET; ++list) world.Step();
  if (world.End(others) != 0) world.Broke("an opacity source that did not go first");
  world.Close();
  return world.broken;
}

constexpr uint32_t SIDE_ROWS = 4;
std::string Side(uint32_t number, uint32_t process, bool trace) {
  const bool small_card = number % 2 != 0;
  const bool opacity = number >= 2;
  World world(process, 32768 * MIB);
  const uint32_t finest = (small_card && !opacity) ? 1 : 0;
  world.trace = trace;
  world.page_step = WIDE_PAGE_STEP;
  world.manager->test_targets_ = false;
  world.manager->SetLargestSide(small_card ? 2048 : 0);
  world.Add({.width = 4096, .height = 4096, .mips = 13, .target = finest, .keep_top = opacity});
  for (uint32_t list = 0; list < 200; ++list) {
    for (auto& readback : world.manager->readbacks_) {
      if (readback.data != nullptr) {
        const_cast<uint32_t*>(readback.data)[size_t{world.textures[0].id} * HIT_TEXTURE_FEEDBACK_LEVELS] = 1000;
      }
    }
    world.Step();
  }
  if (world.End(0) != static_cast<int>(finest)) world.Broke("the wrong finest mip: " + std::to_string(world.End(0)));
  world.Close();
  return world.broken;
}

// What is taken on a card, in MiB: the numbers of stored plays, or made up beside them (N\vrm2\result.md has their sources).
struct Taken {
  uint64_t card = 0;
  uint64_t game = 0;    // without the shared ones
  uint64_t shared = 0;  // the game's textures the helper has open
  uint64_t helper = 0;  // without them
  uint64_t programs = 1400;
  uint64_t windows = 0;  // what Windows lets the helper use, 0: the whole card
  uint64_t kept = 0;     // what has to stay free of the textures (SetRoomKept): ReSTIR PT's memory to come,
  uint64_t beside = 0;   // and what stays free until it has come
};
constexpr std::array<Taken, 9> TAKEN = {{{.card = 12288, .game = 4200, .shared = 2105, .helper = 2200},
                                         {.card = 12288, .game = 4500, .shared = 1220, .helper = 1800},
                                         {.card = 12288, .game = 9000, .shared = 2105, .helper = 2200},  // more than there is
                                         {.card = 8192, .game = 3000, .shared = 910, .helper = 1500},
                                         {.card = 16384, .game = 6799, .shared = 2105, .helper = 5461},
                                         {.card = 32768, .game = 13000, .shared = 2105, .helper = 5600},
                                         {.card = 12288, .game = 4200, .shared = 2105, .helper = 2200, .windows = 5000},
                                         {.card = 12288, .game = 4200, .shared = 2105, .helper = 2200, .kept = 455, .beside = 896},
                                         {.card = 8192, .game = 3000, .shared = 910, .helper = 1500, .kept = 809, .beside = 896}}};  // more than is free
using Fault = twattila::dlaa_helper::HitTextureFault;
enum class CardSays : uint32_t { NEVER, EVERY_LIST, ONCE_A_SECOND };
struct BudgetFault {
  Fault fault = Fault::NONE;
  CardSays says = CardSays::NEVER;
  size_t taken = 0;
};
constexpr std::array<BudgetFault, 7> BUDGET_FAULTS = {{{.fault = Fault::SHARED_TWICE},
                                                       {.fault = Fault::OTHERS_LEFT_OUT, .says = CardSays::ONCE_A_SECOND},
                                                       {.fault = Fault::SPARE_LEFT_OUT, .says = CardSays::ONCE_A_SECOND},
                                                       {.fault = Fault::WINDOWS_LEFT_OUT, .says = CardSays::ONCE_A_SECOND, .taken = 6},
                                                       {.fault = Fault::CARD_ALWAYS_ASKED, .says = CardSays::ONCE_A_SECOND},
                                                       {.fault = Fault::ROOM_LEFT_OUT, .says = CardSays::ONCE_A_SECOND, .taken = 7},
                                                       {.fault = Fault::ROOM_AFTER_HALF, .says = CardSays::ONCE_A_SECOND, .taken = 7}}};
constexpr uint32_t BUDGET_ROWS = 3 * TAKEN.size();
std::string BudgetRow(uint32_t number, uint32_t process, bool trace) {
  const bool planted = number >= BUDGET_ROWS;
  const BudgetFault row = (planted ? BUDGET_FAULTS[number - BUDGET_ROWS] : BudgetFault{.says = static_cast<CardSays>(number % 3), .taken = number / 3});
  const bool card_says = row.says != CardSays::NEVER;
  const Taken& taken = TAKEN[row.taken];
  World world(process, taken.card * MIB);
  world.trace = trace;
  world.budget = 0;  // the card's
  world.card.budget = taken.windows * MIB;
  uint64_t pages = 0;  // the add-on's, open in both processes
  const auto really_free = [&] {
    const uint64_t all = ((taken.game + taken.shared + taken.helper + taken.programs) * MIB) + pages + world.card.heap_bytes;
    return (taken.card * MIB) - std::min(taken.card * MIB, all);
  };
  world.manager->SetSharedBytes(taken.shared * MIB);
  world.manager->SetRoomKept(taken.kept * MIB, taken.beside * MIB);
  uint32_t asked = 0;
  const auto card_free = [&] {
    ++asked;
    return std::optional(really_free());
  };
  world.manager->fault_ = (row.says == CardSays::EVERY_LIST ? Fault::CARD_ALWAYS_ASKED : row.fault);
  world.Add({.width = 1024, .height = 1024, .mips = 11, .keep_top = true, .fixed = true});
  const Manager& manager = *world.manager;
  const auto started = std::chrono::steady_clock::now();
  for (uint32_t list = 0; list < 43; ++list) {
    if (list == 3 && card_says) {
      world.manager->SetCardFree(card_free);  // the pages are open by then
    }
    // Windows counts a texture in each process that has it.
    pages = std::accumulate(manager.page_bytes_.begin(), manager.page_bytes_.end(), uint64_t{0});
    world.card.others = ((taken.shared + taken.helper) * MIB) + pages;
    world.game_bytes = ((taken.game + taken.shared) * MIB) + pages;
    world.Step();
  }
  const uint64_t seconds = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - started).count();

  const uint64_t card = taken.card * MIB;
  const uint64_t seen = ((taken.game + taken.shared + taken.helper + (card_says ? taken.programs : 0)) * MIB) + pages + world.card.heap_bytes;
  const uint64_t in_chunks = manager.heaps_bytes_ - manager.stored_bytes_;
  const uint64_t limit = (taken.card <= 8704 ? 1024 : taken.card <= 12800 ? 3072 : taken.card <= 16896 ? 4096 : taken.card / 4) * MIB;
  // An overfull card's own number is 0 and can not say by how much; the sum can.
  const uint64_t on_card = (card_says ? card - std::min(card, std::min(card, seen) - in_chunks) : card - std::min(card, seen - in_chunks));
  const uint64_t windows = (taken.windows != 0 ? taken.windows : taken.card) * MIB;
  const uint64_t free = std::min(on_card, windows - std::min(windows, world.card.others + world.card.heap_bytes - in_chunks));
  // Never below what is there without the policy: the buffers, the pages and the opacity source whole, one raise and one cut of it.
  const uint64_t floor = manager.fixed_bytes_ + ((1408 + 1408 + 384) * KIB);
  const auto expected_beside = [&](uint64_t kept) { return std::max(std::clamp((free - std::min(free, kept * MIB) + manager.Used()) / 2, 32 * MIB, limit), floor); };
  const uint64_t expected = expected_beside(taken.kept + taken.beside);
  const bool as_expected = manager.BudgetBytes() == expected && manager.lasting_budget_ == expected_beside(taken.kept) && manager.ShortWith(0) == (seen > card / 5 * 4)
                           && (row.says != CardSays::ONCE_A_SECOND || (asked != 0 && asked <= 1 + seconds));
  if (trace) {
    std::printf("  card %llu MiB, really free %llu, in our chunks %llu: budget %llu KiB, expected %llu; short: %d; asked %u times in %llu s\n", taken.card, really_free() / MIB, in_chunks / MIB,
                manager.BudgetBytes() / KIB, expected / KIB, manager.ShortWith(0) ? 1 : 0, asked, seconds);
  }
  if (as_expected == planted) world.Broke(planted ? "a planted fault that does not show" : "the budget is not half of what is free and our own, or the card is asked too often");
  return world.broken;
}

// Review 5's rows: the same seed gives the same row, whatever the arms.
std::string Random(uint32_t seed, uint32_t process, std::optional<uint32_t> arms, bool trace) {
  std::mt19937 random((seed * 2654435761u) + 77u);
  const auto take = [&](uint32_t bound) { return static_cast<uint32_t>(random() % bound); };
  Row row(0);
  row.role = take(ROLES);
  row.first = take(EVENTS);
  row.second = take(EVENTS);
  row.first_list = take(6);
  row.second_list = row.first_list + take(6);
  row.heap_lists = 1 + take(3);
  row.behind = 1 + take(3);
  row.send_later = (take(3) == 0 ? 2 : 0);
  row.memory_short = take(6) != 0;
  for (uint32_t more = take(7); more > 0; --more) {
    const uint32_t event = take(EVENTS);
    row.more.emplace_back(event, take(40));
  }
  row.arms = arms.value_or(take(ALL_ARMS + 1));
  if (trace) {
    std::printf("random %u, arms %u: %s\n", seed, row.arms, row.Name().c_str());
    for (const auto& [event, at] : row.more) std::printf("  and %s in list %u\n", EVENT_NAMES[event], at);
  }
  const Played with_room = Play(row, process, true, false);
  return with_room.broken.empty() ? Play(row, process, false, trace).broken : "with room: " + with_room.broken;
}

// Seed and arms: a raise given up beside its texture's own cut (review 5, N1).
constexpr std::array<std::pair<uint32_t, uint32_t>, 2> FOUND = {{{4462, FENCE_JUMPS}, {6773, FENCE_JUMPS}}};

// `play` for every number below `count`; it names the row ("" : not one) and says what broke. The exit code.
int RunAll(const char* name, uint32_t threads, uint32_t count, const std::function<std::string(uint32_t number, uint32_t process, std::string* row)>& play) {
  const ULONGLONG started = GetTickCount64();
  std::mutex mutex;
  std::map<std::string, std::pair<uint32_t, std::string>> failures;  // the bar -> how often, the first
  std::atomic<uint32_t> next = 0;
  uint32_t played = 0;
  std::vector<std::jthread> workers;
  for (uint32_t thread = 0; thread < threads; ++thread) {
    workers.emplace_back([&, process = 0x80000000u + (GetCurrentProcessId() * 16) + thread] {  // no process has it: the thread's block
      for (uint32_t number = next++; number < count; number = next++) {
        std::string broken;
        std::string row;
        for (uint32_t tries = 0; tries < 20; ++tries) {
          try {
            broken = play(number, process, &row);
            break;
          } catch (const std::exception& error) {  // the PC's, such as no memory for a thread: again in a while
            broken = std::string("not judged, ") + error.what();
            std::this_thread::sleep_for(std::chrono::seconds(1));
          }
        }
        if (row.empty()) continue;
        const std::scoped_lock lock(mutex);
        ++played;
        if (broken.empty()) continue;
        auto& [times, first] = failures[row.substr(0, row.find(' ')) + ": " + broken.substr(0, broken.find_first_of("0123456789"))];
        if (times++ < 6) {
          first += "\n    " + row + " -> " + broken;
        }
      }
    });
  }
  workers.clear();
  for (const auto& [bar, found] : failures) std::printf("  BAR FAILED in %u, %s; the first: %s\n", found.first, bar.c_str(), found.second.c_str());
  std::printf("%s: %u rows, %.1f s\n%s: %s\n", name, played, static_cast<double>(GetTickCount64() - started) / 1000., name, failures.empty() ? "PASS" : "FAIL");
  return failures.empty() ? 0 : 1;
}

}  // namespace

int main(int count, char** arguments) {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  const std::string_view mode = (count > 1) ? arguments[1] : "";
  const auto given = [&](int index, uint32_t otherwise) { return (count > index) ? static_cast<uint32_t>(std::strtoul(arguments[index], nullptr, 10)) : otherwise; };
  const auto given_arms = [&](int index) { return (count > index) ? std::optional(given(index, 0)) : std::nullopt; };
  if (mode == "row" || mode == "one") {
    const uint32_t process = 0x80000000u + (GetCurrentProcessId() * 16);
    const std::string broken = (mode == "row") ? Judge(given(2, 0), process, true) : Random(given(2, 0), process, given_arms(3), true);
    std::puts(broken.empty() ? "PASS" : broken.c_str());
    return broken.empty() ? 0 : 1;
  }
  if (mode == "random" && count > 3) {
    const uint32_t seed = given(4, 0);
    const auto arms = given_arms(5);
    return RunAll("random", given(2, 4), given(3, 0), [&](uint32_t number, uint32_t process, std::string* row) {
      *row = "random " + std::to_string(seed + number);
      return Random(seed + number, process, arms, false);
    });
  }
  struct Group {
    const char* name;
    uint32_t rows;
    std::function<std::string(uint32_t number, uint32_t process, bool trace)> play;
  };
  const std::array groups = {Group{"probes", PROBE_ROWS, Probes}, Group{"ahead", AHEAD_ROWS, Ahead}, Group{"jitter", AHEAD_ROWS, Jitter}, Group{"refused", REFUSED_ROWS, Refused}, Group{"first", FIRST_ROWS, First},
                             Group{"other", OTHER_ROWS, Other}, Group{"next", NEXT_ROWS, Next}, Group{"roles", ROLE_ROWS, Roles}, Group{"budget", BUDGET_ROWS + BUDGET_FAULTS.size(), BudgetRow},
                             Group{"side", SIDE_ROWS, Side},
                             Group{"random", 6000, [](uint32_t number, uint32_t process, bool trace) { return Random(number, process, std::nullopt, trace); }},
                             Group{"found", FOUND.size(), [](uint32_t number, uint32_t process, bool trace) { return Random(FOUND[number].first, process, FOUND[number].second, trace); }}};
  if (const auto group = std::ranges::find(groups, mode, &Group::name); group != groups.end()) {
    const std::string broken = group->play(given(2, 0), 0x80000000u + (GetCurrentProcessId() * 16), true);
    std::puts(broken.empty() ? "PASS" : broken.c_str());
    return broken.empty() ? 0 : 1;
  }
  const uint32_t every = given(2, 1);
  const uint32_t from = given(3, 0);
  const uint32_t event = given(4, EVENTS);
  uint32_t others = 0;
  for (const Group& group : groups) others += (from == 0 && event == EVENTS) ? group.rows : 0;
  return RunAll("table", given(1, 4), others + ((ROWS - from + every - 1) / every), [&](uint32_t number, uint32_t process, std::string* row) -> std::string {
    if (number >= others) {
      const uint32_t at = from + ((number - others) * every);
      if (event != EVENTS && !Row(at).Has(static_cast<Event>(event))) return "";
      *row = "row " + std::to_string(at) + ": " + Row(at).Name();
      return Judge(at, process, false);
    }
    const Group* group = groups.data();
    for (; number >= group->rows; ++group) number -= group->rows;
    *row = std::string(group->name) + " " + std::to_string(number);
    return group->play(number, process, false);
  });
}
