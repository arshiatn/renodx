/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The particles' random numbers (effect_random.hpp) on the game's own two draws, run as mapped from its file: the draw
// of three numbers and the place on a piece of an effect's shape. Made up are the emitter and its shape (piece k starts
// at x = 4k and its two sides are 1 long in y and in z, so that a place says which numbers it was made of).
// - The game's two draws alone, against the generator written out in single steps: what every later check compares with.
// - The patches: one changed byte in any window or range keeps all five out, and so do a refused write and no memory;
//   what was written before it goes out again.
// - The draws through the patches: from the same word the same numbers bit by bit, on the game's word and on a thread's
//   own; the game's word stays as it is with the latter.
// - Many threads at once, some of them new ones: each block has one thread, or is a walk's, no number is handed out twice
//   and none is skipped but for the ends of the blocks; the numbers of all of them are spread as one thread's are, and two
//   threads' have nothing to do with each other. The game's shared word has to fail this.
// - One thread and many in turns, and the switch itself turned while threads draw.
// effect_random_test.exe [<the game's Linux executable> [rounds]]; exit code = failures.

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <barrier>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <span>
#include <thread>
#include <utility>
#include <vector>

#include "../effect_random.hpp"
#include "fake_loader.hpp"

namespace twattila::attila64_plugin::test {
namespace {

using battle_step::At;
using effect_random::BLOCK_NUMBERS;
using effect_random::FIRST_BLOCK;
using effect_random::PATCHES;
using effect_random::PIECE_NUMBERS;
using effect_random::StrideOf;
using effect_random::thread_numbers;

constexpr uint32_t THREADS = 14;
constexpr uint32_t GAME_WORD_MARK = 0x12345678;
constexpr std::array<uint32_t, 10> PIECE_COUNTS = {1, 2, 3, 7, 100, 1000, 4096, 30000, 32768, 65535};
using DrawFn = float*(ATTILA64_GAME_CALL*)(float* out) noexcept;
using PlaceFn = bool(ATTILA64_GAME_CALL*)(uint8_t* emitter, float* place, float* direction, const float* offset) noexcept;
const auto game_draw = reinterpret_cast<DrawFn>(uintptr_t{0x32fe730});
const auto game_place = reinterpret_cast<PlaceFn>(uintptr_t{0x349b890});

// Every number the generator can give comes once before one comes again (T. E. Hull, A. R. Dobell, "Random number
// generators", SIAM Review 4, 1962: an odd increment, a multiplier of 1 more than a multiple of 4).
static_assert(effect_random::INCREMENT % 2 == 1 && effect_random::MULTIPLIER % 4 == 1);
static_assert(StrideOf(5).From(7) == StrideOf(2).From(StrideOf(3).From(7)) && StrideOf(0).From(7) == 7);

uint32_t& GameWord() { return At<uint32_t>(reinterpret_cast<uint8_t*>(effect_random::GAME_WORD), 0); }

// The generator as the game's code has it, one number from 0 to 65535 a call.
uint32_t Next(uint32_t* word) {
  *word = (*word * 0x343fd) + 0x269ec3;
  return *word >> 16;
}
using Numbers = std::array<float, 3>;
Numbers ThreeFrom(uint32_t word) {
  Numbers numbers = {};
  for (float& number : numbers) {
    number = static_cast<float>(Next(&word)) / 65535.f;
  }
  return numbers;
}
Numbers PlaceFrom(uint32_t word, uint32_t pieces) {
  uint32_t number = Next(&word);
  while (number <= 0xffff % pieces) {
    number = Next(&word);
  }
  float first = static_cast<float>(Next(&word)) / 65535.f;
  float second = static_cast<float>(Next(&word)) / 65535.f;
  if (first + second >= 1.f) {
    first = 1.f - first;
    second = 1.f - second;
  }
  return {static_cast<float>(number % pieces) * 4.f, first, second};
}
bool Same(const Numbers& one, const Numbers& other) { return std::memcmp(one.data(), other.data(), sizeof(one)) == 0; }

// How many steps lead from the first block's word to `word`.
uint32_t StepsTo(uint32_t word) { return effect_random::StepsBetween(FIRST_BLOCK, word); }
void TestSteps() {
  std::mt19937 random(3);
  bool right = true;
  for (uint32_t start = 0; start < 20; ++start) {
    const uint32_t from = random();
    uint32_t to = from;
    for (uint32_t steps = 0; steps < 20000; ++steps) {
      right = right && effect_random::StepsBetween(from, to) == steps && effect_random::StepsBetween(to, from) == 0u - steps
              && StrideOf(steps).From(from) == to;
      Next(&to);
    }
  }
  Expect(right, "steps: counted, and gone in one, as one after the other");
}

// An emitter with a shape of `pieces` pieces, in the first or the second of the two forms the game keeps them in; with
// `every_second` the shape's list of used pieces has only the even ones.
class Emitter {
 public:
  Emitter(uint32_t pieces, bool indexed, bool every_second) : pieces_(pieces), every_second_(every_second) {
    const auto corner = [](uint32_t piece, uint32_t at) {
      return Numbers{static_cast<float>(piece) * 4.f, ((at == 1) ? 1.f : 0.f), ((at == 2) ? 1.f : 0.f)};
    };
    entries_.resize(size_t{pieces} * (indexed ? 0x58 : 0x38));
    corners_.resize(indexed ? size_t{pieces} * 3 : 0);
    for (uint32_t piece = 0; piece < pieces; ++piece) {
      for (uint32_t at = 0; at < 3; ++at) {
        if (indexed) {
          corners_[(size_t{piece} * 3) + at] = corner(piece, at);
          At<uint32_t>(entries_.data(), (size_t{piece} * 0x58) + 4 + (at * 4)) = (piece * 3) + at;
        } else {
          At<Numbers>(entries_.data(), (size_t{piece} * 0x38) + 0x14 + (at * 12)) = corner(piece, at);
        }
      }
    }
    used_.assign((pieces / 32) + 1, 0x55555555);
    At<uint32_t>(list_.data(), 4) = pieces;
    At<void*>(list_.data(), 8) = entries_.data();
    At<void*>(corner_list_.data(), 8) = corners_.data();
    At<void*>(shape_.data(), (indexed ? 0xb8 : 0xc0)) = list_.data();
    At<void*>(shape_.data(), 0xb0) = corner_list_.data();
    At<void*>(shape_.data(), 0xe0) = used_.data();
    At<uint64_t>(shape_.data(), 0xf0) = (every_second ? pieces : 0);
    At<float>(shape_.data(), 0x8c) = 1.f;
    description_[0xa8] = 1;
    At<void*>(control_.data(), 0xa8) = description_.data();
    At<void*>(emitter_.data(), 0x10) = shape_.data();
    At<void*>(emitter_.data(), 0x18) = control_.data();
    At<float>(emitter_.data(), 0x4c) = 1.f;  // no turn
    At<float>(emitter_.data(), 0x80) = 1.f;
  }
  Emitter(const Emitter&) = delete;
  Emitter& operator=(const Emitter&) = delete;

  // The game's place on a piece; whether it is the one from `word`.
  [[nodiscard]] bool Placed(const std::function<uint32_t()>& word) {
    constexpr Numbers NO_OFFSET = {};
    Numbers place = {-1.f, -1.f, -1.f};
    Numbers direction = {};
    const bool made = game_place(emitter_.data(), place.data(), direction.data(), NO_OFFSET.data());
    const Numbers expected = PlaceFrom(word(), pieces_);
    if (every_second_ && (static_cast<uint32_t>(expected[0] / 4.f) % 2) == 1) return !made && place[0] == -1.f;
    return made && Same(place, expected) && Same(direction, expected);
  }

 private:
  uint32_t pieces_;
  bool every_second_;
  std::vector<uint8_t> entries_;
  std::vector<Numbers> corners_;
  std::vector<uint32_t> used_;
  alignas(16) std::array<uint8_t, 0x20> list_ = {};
  alignas(16) std::array<uint8_t, 0x20> corner_list_ = {};
  alignas(16) std::array<uint8_t, 0x100> shape_ = {};
  alignas(16) std::array<uint8_t, 0x110> description_ = {};
  alignas(16) std::array<uint8_t, 0x100> control_ = {};
  alignas(16) std::array<uint8_t, 0x100> emitter_ = {};
};
// The direction at a place, a function of the emitter's shape: here the place itself.
ATTILA64_GAME_CALL void Direction(float* out, const uint8_t* /*emitter*/, const float* place) noexcept {
  std::memcpy(out, place, sizeof(Numbers));
}
std::vector<std::unique_ptr<Emitter>> AllEmitters() {
  std::vector<std::unique_ptr<Emitter>> emitters;
  for (const uint32_t pieces : PIECE_COUNTS) {
    for (const auto& [indexed, every_second] : {std::pair{false, false}, std::pair{true, false}, std::pair{false, true}}) {
      emitters.push_back(std::make_unique<Emitter>(pieces, indexed, every_second));
    }
  }
  return emitters;
}

// Both draws from random words: on the game's word, or on this thread's own. `piece_steps`: how far a place moves the
// word it comes from; 0: as far as its numbers go.
void TestDraws(std::span<const std::unique_ptr<Emitter>> emitters, bool own, uint32_t piece_steps, const char* what) {
  std::mt19937 random(5);
  bool same = true;
  bool moved = true;
  bool untouched = true;
  uint32_t past_aside = 0;
  for (uint32_t draw = 0; draw < 200000; ++draw) {
    const uint32_t word = random();
    GameWord() = (own ? GAME_WORD_MARK : word);
    thread_numbers = {.word = (own ? word : ~word), .left = BLOCK_NUMBERS};
    uint32_t steps = 3;
    if (draw % 2 == 0) {
      Numbers numbers = {};
      same = same && game_draw(numbers.data()) == numbers.data() && Same(numbers, ThreeFrom(word));
    } else {
      const uint32_t emitter = random() % emitters.size();
      same = same && emitters[emitter]->Placed([word] { return word; });
      uint32_t at = word;
      const uint32_t refused = 0xffff % PIECE_COUNTS[emitter / 3];
      for (steps = 3; Next(&at) <= refused; ++steps) {
      }
      // A piece that the list leaves out ends the draw before the place's two numbers.
      if (emitter % 3 == 2 && ((at >> 16) % PIECE_COUNTS[emitter / 3]) % 2 == 1) {
        steps -= 2;
      }
      past_aside += ((steps > PIECE_NUMBERS) ? 1 : 0);
      steps = ((piece_steps != 0) ? piece_steps : steps);
    }
    moved = moved && (own ? thread_numbers.word : GameWord()) == StrideOf(steps).From(word);
    untouched = untouched && (own ? GameWord() == GAME_WORD_MARK && thread_numbers.left == BLOCK_NUMBERS - steps
                                  : thread_numbers.word == ~word && thread_numbers.left == BLOCK_NUMBERS);
  }
  thread_numbers = {};
  std::printf("  %s\n", what);
  Expect(same, "draws: the numbers of the generator from the same word, bit by bit");
  Expect(moved, "draws: the word is as many numbers further as the draw took");
  Expect(untouched, "draws: the other word stays as it is");
  // The worst number of pieces, one draw in ten here, needs more in below one of 10,000.
  Expect(past_aside <= 10, "draws: the numbers set aside for a place are enough");
}

void NoLog(const char* /*format*/, ...) noexcept {}

void TestInstall() {
  LoaderApi quiet = MakeApi("", GAME_HI_MIN);
  quiet.log = &NoLog;
  const auto* game = reinterpret_cast<const uint8_t*>(uintptr_t{GAME_LO});
  constexpr size_t BYTES = 0x34a0000 - GAME_LO;
  const std::vector<uint8_t> before(game, game + BYTES);
  const auto as_before = [&] { return std::memcmp(game, before.data(), BYTES) == 0; };
  using Applied = std::array<AppliedSite, PATCHES.size()>;
  const auto none_applied = [](const Applied& applied) { return std::ranges::none_of(applied, &AppliedSite::applied); };

  std::vector<uint32_t> checked;
  for (const effect_random::Patch& patch : PATCHES) {
    for (uint32_t offset = 0; offset < patch.site.length + (2 * SITE_MARGIN); ++offset) {
      checked.push_back(patch.site.address - SITE_MARGIN + offset);
    }
  }
  for (const battle_step::CodeRange& range : effect_random::CODE_RANGES) {
    for (uint32_t offset = 0; offset < range.length; ++offset) {
      checked.push_back(range.address + offset);
    }
  }
  uint32_t refused = 0;
  for (const uint32_t address : checked) {
    auto& byte = At<uint8_t>(reinterpret_cast<uint8_t*>(uintptr_t{address}), 0);
    byte ^= 0x10;
    Applied applied = {};
    refused += ((effect_random::Install(quiet, quiet, &applied) != REFUSAL_NONE && none_applied(applied)) ? 1 : 0);
    byte ^= 0x10;
  }
  Expect(refused == checked.size() && as_before(), "install: one changed byte of the game's keeps all five out");
  // From the function's entry to the last draw every byte is one of these: nothing between them goes unread.
  std::ranges::sort(checked);
  bool whole = true;
  for (const auto& [lo, hi] : {std::pair{0x32fe730u, 0x32fe797u}, std::pair{0x349b890u, 0x349b914u}, std::pair{0x349b962u, 0x349baf2u}}) {
    for (uint32_t address = lo; address < hi; ++address) {
      whole = whole && std::ranges::binary_search(checked, address);
    }
  }
  Expect(whole, "install: every byte on the way to the draws is compared");

  bool out_again = true;
  for (uint32_t call = 0; call < PATCHES.size(); ++call) {
    Applied applied = {};
    failing_patch_calls = 1u << call;
    out_again = out_again && effect_random::Install(quiet, quiet, &applied) != REFUSAL_NONE && none_applied(applied) && as_before();
  }
  Expect(failing_patch_calls == 0 && out_again, "install: a refused write takes the ones before it out again");
  for (const uint64_t calls : {1, 2}) {
    Applied applied = {};
    failing_code_calls = calls;
    out_again = out_again && effect_random::Install(quiet, quiet, &applied) == REFUSAL_NO_MEMORY && none_applied(applied) && as_before();
  }
  Expect(failing_code_calls == 0 && out_again, "install: no memory near the game, none in");

  Applied applied = {};
  Expect(effect_random::Install(quiet, quiet, &applied) == REFUSAL_NONE && std::ranges::all_of(applied, &AppliedSite::applied),
         "install: all five in");
  std::vector<uint8_t> after = before;
  for (const effect_random::Patch& patch : PATCHES) {
    std::memcpy(&after[patch.site.address - GAME_LO], game + (patch.site.address - GAME_LO), patch.site.length);
    Expect(std::memcmp(game + (patch.site.address - GAME_LO), &before[patch.site.address - GAME_LO], patch.site.length) != 0,
           "install: a site holds ours");
  }
  Expect(std::memcmp(game, after.data(), BYTES) == 0, "install: nothing but the five sites is written");
}

// One draw of a thread: where in the sequence it starts, how many numbers it took, and what came out of it.
struct Draw {
  uint32_t start = 0;
  uint32_t count = 0;
  bool right = false;
  Numbers numbers = {};
};
// `draws` draws on the calling thread, a place on a piece after every `places` draws of three (0: none).
void DrawMany(std::span<const std::unique_ptr<Emitter>> emitters, uint32_t draws, uint32_t places, std::vector<Draw>* out) {
  std::mt19937 random(draws + GetCurrentThreadId());
  for (uint32_t index = 0; index < draws; ++index) {
    Draw draw;
    if (places != 0 && index % (places + 1) == places) {
      draw.count = PIECE_NUMBERS;
      draw.right = emitters[random() % emitters.size()]->Placed([] { return StrideOf(0u - PIECE_NUMBERS).From(thread_numbers.word); });
    } else {
      draw.count = 3;
      game_draw(draw.numbers.data());
      draw.right = Same(draw.numbers, ThreeFrom(StrideOf(0u - 3).From(thread_numbers.word)));
    }
    draw.start = StepsTo(thread_numbers.word) - draw.count;
    out->push_back(draw);
  }
}
using ThreadDraws = std::vector<std::vector<Draw>>;
// `threads` new threads that start together.
ThreadDraws DrawOnThreads(uint32_t threads, const std::function<void(uint32_t thread, std::vector<Draw>* out)>& run) {
  ThreadDraws draws(threads);
  std::barrier together(threads);
  std::vector<std::jthread> team;
  for (uint32_t thread = 0; thread < threads; ++thread) {
    team.emplace_back([&, thread] {
      together.arrive_and_wait();
      run(thread, &draws[thread]);
    });
  }
  team.clear();
  return draws;
}
// Every draw right, every number once, each block one thread's from its first number on, and every block handed out used.
// `walks`: the words the walks got, each in front of blocks of its own. `first_block`: the blocks handed out before.
void ExpectEachOnce(const ThreadDraws& draws, std::span<const uint32_t> walks, uint32_t first_block, const char* what) {
  std::map<uint32_t, size_t> owners;
  std::map<uint32_t, uint32_t> ends;  // of a block's numbers so far
  uint64_t wrong = 0;
  uint64_t out_of_line = 0;
  uint64_t shared = 0;
  uint64_t numbers = 0;
  for (const uint32_t walk : walks) {
    out_of_line += ((StepsTo(walk) % BLOCK_NUMBERS == 0) ? 0 : 1);
    for (uint32_t block = 0; block < effect_random::WALK_BLOCKS; ++block) {
      shared += (owners.try_emplace((StepsTo(walk) / BLOCK_NUMBERS) + block, draws.size()).second ? 0 : 1);
    }
  }
  for (size_t thread = 0; thread < draws.size(); ++thread) {
    for (const Draw& draw : draws[thread]) {
      const uint32_t block = draw.start / BLOCK_NUMBERS;
      wrong += (draw.right ? 0 : 1);
      shared += ((owners.try_emplace(block, thread).first->second == thread) ? 0 : 1);
      uint32_t& end = ends.try_emplace(block, block * BLOCK_NUMBERS).first->second;
      out_of_line += ((draw.start == end && draw.start + draw.count <= (block + 1) * BLOCK_NUMBERS) ? 0 : 1);
      end = draw.start + draw.count;
      numbers += draw.count;
    }
  }
  const uint32_t blocks = (StepsTo(effect_random::next_block.load()) / BLOCK_NUMBERS) - first_block;
  const bool all_used = owners.size() == blocks && !owners.empty() && owners.begin()->first == first_block
                        && owners.rbegin()->first == first_block + blocks - 1;
  uint64_t cut = 0;  // blocks a thread left for the next one with room for its draw
  for (size_t thread = 0; thread < draws.size(); ++thread) {
    for (size_t index = 1; index < draws[thread].size(); ++index) {
      const Draw& last = draws[thread][index - 1];
      const Draw& draw = draws[thread][index];
      cut += ((draw.start / BLOCK_NUMBERS != last.start / BLOCK_NUMBERS
               && BLOCK_NUMBERS - ((last.start + last.count) % BLOCK_NUMBERS) >= draw.count
               && (last.start + last.count) % BLOCK_NUMBERS != 0)
                  ? 1
                  : 0);
    }
  }
  std::printf("  %s: %llu numbers of %u blocks, %zu walks\n", what, numbers, blocks, walks.size());
  Expect(wrong == 0, "threads: every draw is the generator's from its thread's word");
  Expect(shared == 0, "threads: a block has one thread, or one walk");
  Expect(out_of_line == 0, "threads: a block's numbers go one after the other, none twice");
  Expect(all_used && cut == 0, "threads: every block is used, to its end");
}

// The draws of three of all threads: how many are there more than once.
uint64_t Repeats(const ThreadDraws& draws) {
  std::vector<uint64_t> keys;
  for (const std::vector<Draw>& thread : draws) {
    for (const Draw& draw : thread) {
      uint64_t key = 0;
      for (const float number : draw.numbers) {
        key = (key << 16) | static_cast<uint64_t>(std::lround(number * 65535.f));
      }
      keys.push_back(key);
    }
  }
  std::ranges::sort(keys);
  uint64_t repeats = 0;
  for (size_t index = 1; index < keys.size(); ++index) {
    repeats += ((keys[index] == keys[index - 1]) ? 1 : 0);
  }
  return repeats;
}
// How far the draws of three are from an even spread over 16 x 16 x 16 cells, in standard deviations of chi square.
double SpreadError(const ThreadDraws& draws) {
  constexpr size_t CELLS = 16 * 16 * 16;
  std::vector<uint64_t> cells(CELLS);
  uint64_t count = 0;
  for (const std::vector<Draw>& thread : draws) {
    for (const Draw& draw : thread) {
      size_t cell = 0;
      for (const float number : draw.numbers) {
        cell = (cell * 16) + (static_cast<size_t>(std::lround(number * 65535.f)) / 4096);
      }
      ++cells[cell];
      ++count;
    }
  }
  const double expected = static_cast<double>(count) / CELLS;
  double chi_square = 0.;
  for (const uint64_t cell : cells) {
    chi_square += (static_cast<double>(cell) - expected) * (static_cast<double>(cell) - expected) / expected;
  }
  return (chi_square - (CELLS - 1)) / std::sqrt(2. * (CELLS - 1));
}
// The largest correlation of two threads' first numbers draw by draw, in standard deviations of none.
double PairError(const ThreadDraws& draws) {
  double largest = 0.;
  for (size_t one = 0; one < draws.size(); ++one) {
    for (size_t other = one + 1; other < draws.size(); ++other) {
      const size_t count = std::min(draws[one].size(), draws[other].size());
      double sum = 0.;
      for (size_t index = 0; index < count; ++index) {
        sum += (draws[one][index].numbers[0] - .5) * (draws[other][index].numbers[0] - .5);
      }
      largest = std::max(largest, std::abs(sum) * 12. / std::sqrt(static_cast<double>(count)));
    }
  }
  return largest;
}

void TestThreads(std::span<const std::unique_ptr<Emitter>> emitters, uint32_t rounds) {
  const uint32_t each = 20000;
  for (uint32_t round = 0; round < rounds; ++round) {
    // The game's one word: with one thread nothing repeats, with many it does (or this test could not see it).
    effect_random::own_numbers = false;
    GameWord() = 0x11333 + round;
    const auto three = [&](uint32_t /*thread*/, std::vector<Draw>* out) {
      out->resize(each);
      for (Draw& draw : *out) {
        game_draw(draw.numbers.data());
      }
    };
    ThreadDraws one(1);
    one[0].resize(size_t{each} * THREADS);
    for (Draw& draw : one[0]) {
      game_draw(draw.numbers.data());
    }
    const ThreadDraws shared = DrawOnThreads(THREADS, three);
    effect_random::own_numbers = true;
    GameWord() = GAME_WORD_MARK;
    const uint32_t blocks = StepsTo(effect_random::next_block.load()) / BLOCK_NUMBERS;
    const ThreadDraws own =
        DrawOnThreads(THREADS, [&](uint32_t /*thread*/, std::vector<Draw>* out) { DrawMany(emitters, each, 0, out); });
    std::printf("  %u draws of three, the same more than once: one thread %llu, %u threads on the game's word %llu, on their "
                "own %llu\n",
                each * THREADS, Repeats(one), THREADS, Repeats(shared), Repeats(own));
    std::printf("  spread, in standard deviations: one thread %.2f, own %.2f; two threads' correlation at most %.2f\n",
                SpreadError(one), SpreadError(own), PairError(own));
    Expect(Repeats(one) == 0 && Repeats(own) == 0, "threads: no two draws are the same, as on one thread");
    Expect(Repeats(shared) != 0, "threads: the test sees the repeats of the game's shared word");
    Expect(std::abs(SpreadError(one)) < 5. && std::abs(SpreadError(own)) < 5., "threads: spread as one thread's");
    Expect(PairError(own) < 5., "threads: two threads' numbers have nothing to do with each other");
    ExpectEachOnce(own, {}, blocks, "draws of three");
    const uint32_t mixed_blocks = StepsTo(effect_random::next_block.load()) / BLOCK_NUMBERS;
    std::vector<uint32_t> walks;
    const ThreadDraws mixed = DrawOnThreads(THREADS + 1, [&](uint32_t thread, std::vector<Draw>* out) {
      if (thread < THREADS) {
        DrawMany(emitters, each, thread % 5, out);
        return;
      }
      for (uint32_t walk = 0; walk < 2000; ++walk) {
        walks.push_back(effect_random::NextBlocks<effect_random::WALK_BLOCKS>());
        SwitchToThread();
      }
    });
    ExpectEachOnce(mixed, walks, mixed_blocks, "both draws, and walks beside them");
    Expect(GameWord() == GAME_WORD_MARK, "threads: the game's word stays as it is");
  }
}

// The row turned off and on in a battle: frames on one thread, the one that stays, and frames on many, new ones each time.
void TestTurns(std::span<const std::unique_ptr<Emitter>> emitters) {
  thread_numbers = {};
  const uint32_t blocks = StepsTo(effect_random::next_block.load()) / BLOCK_NUMBERS;
  ThreadDraws all(1);
  std::vector<uint32_t> walks;
  uint64_t asked = 0;
  for (uint32_t frame = 0; frame < 200; ++frame) {
    walks.push_back(effect_random::NextBlocks<effect_random::WALK_BLOCKS>());
    const uint32_t draws = 20 + (frame * 7 % 400);
    if (frame % 3 == 0) {
      DrawMany(emitters, draws, 2, all.data());
      asked += draws;
      continue;
    }
    const uint32_t threads = ((frame % 3 == 1) ? THREADS : 3);
    for (std::vector<Draw>& thread : DrawOnThreads(threads, [&](uint32_t /*thread*/, std::vector<Draw>* out) { DrawMany(emitters, draws, 2, out); })) {
      all.push_back(std::move(thread));
    }
    asked += uint64_t{draws} * threads;
  }
  uint64_t made = 0;
  for (const std::vector<Draw>& thread : all) {
    made += thread.size();
  }
  Expect(made == asked, "turns: as many draws as asked for");
  ExpectEachOnce(all, walks, blocks, "one thread and many in turns");
}

// The switch itself is set once, before the game's threads run; turned under them it may still only give the generator's
// numbers: any three in a row that some word leads to.
void TestSwitch() {
  std::atomic<bool> ends = false;
  std::jthread turner([&] {
    for (uint32_t turn = 0; !ends; ++turn) {
      effect_random::own_numbers = turn % 2 == 0;
      YieldProcessor();
    }
  });
  const ThreadDraws draws = DrawOnThreads(THREADS, [](uint32_t /*thread*/, std::vector<Draw>* out) {
    out->resize(50000);
    for (Draw& draw : *out) {
      game_draw(draw.numbers.data());
    }
  });
  ends = true;
  turner.join();
  effect_random::own_numbers = true;
  uint32_t seen = 0;
  uint32_t wrong = 0;
  for (const std::vector<Draw>& thread : draws) {
    for (size_t index = 0; index < thread.size(); index += 499) {
      const Numbers& numbers = thread[index].numbers;
      bool found = false;
      for (uint32_t low = 0; low < 65536 && !found; ++low) {
        uint32_t word = (static_cast<uint32_t>(std::lround(numbers[0] * 65535.f)) << 16) | low;
        const float second = static_cast<float>(Next(&word)) / 65535.f;
        found = second == numbers[1] && static_cast<float>(Next(&word)) / 65535.f == numbers[2];
      }
      wrong += (found ? 0 : 1);
      ++seen;
    }
  }
  std::printf("  switch turned while %u threads draw: %u of the draws looked up\n", THREADS, seen);
  Expect(wrong == 0, "switch: every draw is three numbers of the generator in a row");
}

}  // namespace
}  // namespace twattila::attila64_plugin::test

int wmain(int argc, wchar_t** argv) {
  using namespace twattila::attila64_plugin;
  using namespace twattila::attila64_plugin::test;

  std::setvbuf(stdout, nullptr, _IONBF, 0);
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
  if (argc < 2) {
    std::printf("SKIPPED: effect_random_test needs the game's Linux executable\n");
    return EXIT_SKIPPED;
  }
  if (!ReserveGame(PAGE_EXECUTE_READWRITE)) {
    std::printf("SKIPPED: the game's address range is taken (error %lu)\n", GetLastError());
    return EXIT_SKIPPED;
  }
  GameImage image;
  if (const int mapped = MapGameElf(argv[1], &image); mapped != 0) return mapped;
  // A draw that never ends is a failure.
  std::thread([] {
    Sleep(600000);
    std::printf("FAIL: the test did not end in 600 s\n");
    ExitProcess(124);
  }).detach();
  WriteJump(0x3499000, reinterpret_cast<void*>(&Direction));

  TestSteps();
  const std::vector<std::unique_ptr<Emitter>> emitters = AllEmitters();
  TestDraws(emitters, false, 0, "the game's two draws");
  TestInstall();
  TestDraws(emitters, false, PIECE_NUMBERS, "through the patches, on the game's word");
  effect_random::own_numbers = true;
  TestDraws(emitters, true, PIECE_NUMBERS, "through the patches, on the thread's own word");
  TestThreads(emitters, ((argc > 2) ? static_cast<uint32_t>(_wtoi(argv[2])) : 3));
  TestTurns(emitters);
  TestSwitch();
  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}
