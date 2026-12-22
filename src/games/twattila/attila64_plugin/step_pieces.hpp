/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <immintrin.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

#include "battle_step.hpp"
#include "hand_over.hpp"
#include "loader_api.h"
#include "patcher.hpp"
#include "sites.h"
#include "sound_guard.hpp"

// Step Pieces First (row ROW_STEP_PIECES_FIRST). At its end the battle step cuts its last loop into pieces, appends
// them to the game's task queue and waits for them. The queue is first in, first out: with the drawing's pieces in
// front (in about a third of the steps of a big battle) the step's own pieces start 5 to 6 ms later than they could,
// and the step's thread draws meanwhile. Here the one call with which that wait loop fetches a task goes to Fetch,
// which puts the step's pieces before everything else in the queue, once, and then hands out only them: every other
// thread finds them at the head with the game's own fetch. No other caller of the queue changes.
//
// Same battle results. The order between two tasks changes, never what a task computes or how often it runs:
// - Every read and write of the queue is under the game's own lock, with the game's own fields; a task leaves it by the
//   game's own unlink.
// - What our pieces can pass is work for the picture and the sound alone, or a helper of ours that finds nothing left
//   to do. The game has 100 kinds of tasks. The battle step makes three of them, and the other two are waited for
//   before the last loop starts; the other kinds are made by the drawing, the sound, the sea, the terrain, the menus
//   and the campaign map. They take the battle's objects as const and draw their random numbers from generators of
//   their own, and none reaches a function that writes a soldier's cached place. Read from the game's file along its
//   direct calls and the drawn soldier's own tables; calls through the scene's other tables were not followed.
// - That cached place (its own soldier's, nothing else) is all our pieces write.
//
// [OURS] No NVIDIA form (the game's processor code). The queue has a front of its own: the game's start of a single
// task puts one with a priority before the head (0x307a691), which no caller asks for.
// A waiting thread that keeps to its own group's tasks is a known rule: the oneTBB Developer Guide, "Work Isolation" (a thread that waits for a group may run any other task that is
// available, an outer loop's too; this_task_arena::isolate keeps it to those of its own region). Moving the group to
// the front as well is ours: alone, the waiting thread needs as long for the pieces as the drawing in front of them
// takes (0.3 to 0.7 ms a step saved against 1.7 to 2.3, replayed on six recordings).
namespace twattila::attila64_plugin::step_pieces {

// The site's call comes here with the return address into the wait loop on the stack: the group it waits for, r13, as
// the third argument (rdx is dead behind the call), then on to the fetch, which returns to the loop.
// One instruction per line, as assembled (clang, x86-64, Intel syntax); offsets from the relay's start.
inline constexpr size_t RELAY_TARGET = 0x09;
inline constexpr std::array<uint8_t, RELAY_TARGET + sizeof(uint64_t)> RELAY = {
    /* +0x00 mov rdx, r13 */ 0x4c, 0x89, 0xea,
    /* +0x03 jmp qword ptr [rip] */ 0xff, 0x25, 0x00, 0x00, 0x00, 0x00,
    /* +0x09 <the fetch's address> */ 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};
static_assert(std::ranges::count(SITES, ROW_STEP_PIECES_FIRST, &Site::row) == 1
              && SITES[LABEL_STEP_PIECES_FETCH].kind == SITE_PATCH
              && SITES[LABEL_STEP_PIECES_FETCH].length == sizeof(uint32_t)
              && STEP_PIECES_RANGES[0].field == SITES[LABEL_STEP_PIECES_FETCH].address,
              "the row's one site is the rel32 of the call, inside the first range");

inline constexpr size_t GROUP_OPEN = 8;  // in a group: its pieces that are not done yet, a uint32_t
// [OURS] A search never goes past this many tasks (the drawing puts a few hundred in): behind it the group's calls are
// the game's.
inline constexpr uint32_t WALK_LIMIT = 4096;
// [OURS] With no piece of ours left in the queue the wait loop keeps asking until the last ones are done, on other
// threads. All of ours came in under one hold of the lock, so none can follow: such a call takes no lock, but every
// LOOK_AGAIN_POLLS-th (about 0.1 ms), which looks at the head, and every WALK_AGAIN_LOOKS-th of those (about 8 ms),
// which searches again. Both are for a group object that a later step uses again at the same address with no more
// pieces than the last one had open: until then that step's thread leaves its pieces to the others, as they come.
inline constexpr uint32_t LOOK_AGAIN_POLLS = 4096;
inline constexpr uint32_t WALK_AGAIN_LOOKS = 64;

// The group a thread waits for, as its last call left it.
struct Join {
  void* group = nullptr;
  uint32_t open = 0;   // the group's count: it only falls until the group is used again
  uint32_t polls = 0;  // calls while none was left
  bool none_left = false;
  bool game_fetch = false;  // a search of this group's went wrong: its other calls are the game's own fetch
};
static thread_local Join join;

// Set for good when the game's code or the queue is not as read: every call is the game's own fetch then.
static std::atomic<bool> game_fetch_only = false;
// The test key's checks (INI_STEP_PIECES_CHECK), set at init.
static bool check_lists = false;
static const LoaderApi* log_api = nullptr;
static std::atomic<bool> first_move_logged = false;

using GameFetchFn = void*(ATTILA64_GAME_CALL*)(void* task_manager, uint32_t skip_child) noexcept;

// The queue read from both ends, under its lock: as many tasks as its count says, the same ones both ways, each marked
// as queued, ending at the tail and at the head.
[[nodiscard]] static bool ListHolds(void* task_manager) noexcept {
  using battle_step::At;
  const uint32_t count = At<uint32_t>(task_manager, battle_step::TASK_MANAGER_COUNT);
  const battle_step::HelperTask* before = nullptr;
  uint32_t walked = 0;
  for (auto* task = At<battle_step::HelperTask*>(task_manager, battle_step::TASK_MANAGER_HEAD); task != nullptr;
       task = static_cast<battle_step::HelperTask*>(task->next)) {
    // Each link back is the link forth of the task before it, so the way back needs no walk of its own.
    if (walked == count || task->previous != before || task->in_queue == 0) return false;
    before = task;
    ++walked;
  }
  return walked == count && At<battle_step::HelperTask*>(task_manager, battle_step::TASK_MANAGER_TAIL) == before;
}

// The wait loop's fetch (the relay's target): the next piece of `group`, or null when none is in the queue; the loop
// then asks again until the group's count is 0. `skip_child` is the game's: set on every thread but its task threads,
// which alone take a task with the child byte.
static ATTILA64_GAME_CALL void* Fetch(void* task_manager, uint32_t skip_child, void* group) noexcept {
  using battle_step::At;
  using Task = battle_step::HelperTask;  // the game's tasks have its fields up to `child`
  const auto game_fetch = reinterpret_cast<GameFetchFn>(hand_over::FETCH_ENTRY);
  if (game_fetch_only.load(std::memory_order_relaxed)) return game_fetch(task_manager, skip_child);

  const uint32_t open = std::atomic_ref(At<uint32_t>(group, GROUP_OPEN)).load(std::memory_order_relaxed);
  if (group != join.group || open > join.open) {
    join = {.group = group};
  }
  join.open = open;
  if (join.game_fetch) return game_fetch(task_manager, skip_child);
  bool search = true;
  if (join.none_left) {
    ++join.polls;
    if (join.polls % LOOK_AGAIN_POLLS != 0) {
      _mm_pause();
      return nullptr;
    }
    search = join.polls % (LOOK_AGAIN_POLLS * WALK_AGAIN_LOOKS) == 0;
  }

  void* const lock = static_cast<uint8_t*>(task_manager) + battle_step::TASK_MANAGER_LOCK;
  // The game's fetch says what its lock's error was, and goes on.
  if (reinterpret_cast<battle_step::QueueLockFn>(battle_step::QUEUE_LOCK)(lock) != 0) {
    return game_fetch(task_manager, skip_child);
  }
  ++At<uint32_t>(task_manager, battle_step::TASK_MANAGER_INSIDE);
  Task*& head = At<Task*>(task_manager, battle_step::TASK_MANAGER_HEAD);
  Task*& tail = At<Task*>(task_manager, battle_step::TASK_MANAGER_TAIL);
  uint32_t moved = 0;
  uint32_t passed = 0;            // the tasks the moved pieces stood behind
  const char* damaged = nullptr;  // the test key's finding
  if (head != nullptr && head->parent != group && search) {
    // Our pieces stand at the end of the queue, or a few tasks before it, as one run in their order.
    uint32_t walked = 0;
    Task* last = tail;
    while (last != nullptr && last->parent != group && walked < WALK_LIMIT) {
      last = static_cast<Task*>(last->previous);
      ++walked;
    }
    if (last != nullptr) {
      Task* first = last;
      uint32_t run = 1;
      while (first->previous != nullptr && static_cast<Task*>(first->previous)->parent == group && run < WALK_LIMIT) {
        first = static_cast<Task*>(first->previous);
        ++run;
      }
      auto* const front = static_cast<Task*>(first->previous);
      // The head is not ours, so a run of ours has a task in front.
      join.game_fetch = walked == WALK_LIMIT || run == WALK_LIMIT || front == nullptr;
      if (!join.game_fetch && check_lists && !ListHolds(task_manager)) {
        damaged = "before";
        join.game_fetch = true;
      }
      if (!join.game_fetch) {
        auto* const behind = static_cast<Task*>(last->next);
        front->next = behind;
        if (behind != nullptr) {
          behind->previous = front;
        } else {
          tail = front;
        }
        last->next = head;
        head->previous = last;
        first->previous = nullptr;
        head = first;
        moved = run;
        passed = At<uint32_t>(task_manager, battle_step::TASK_MANAGER_COUNT) - run - walked;
        if (check_lists && !ListHolds(task_manager)) {
          damaged = "after";
          join.game_fetch = true;
        }
      }
    }
  }
  Task* piece = nullptr;
  if (!join.game_fetch) {
    if (head != nullptr && head->parent == group && (skip_child == 0 || head->child == 0)) {
      piece = head;
      // The game's unlink, line by line; a task without the byte it returns as it is.
      if (piece->in_queue != 0) {
        auto* const previous = static_cast<Task*>(piece->previous);
        auto* const next = static_cast<Task*>(piece->next);
        head = next;
        if (tail == piece) {
          tail = previous;
        }
        if (previous != nullptr) {
          previous->next = next;
        }
        if (next != nullptr) {
          next->previous = previous;
        }
        piece->previous = nullptr;
        piece->next = nullptr;
        piece->in_queue = 0;
        --At<uint32_t>(task_manager, battle_step::TASK_MANAGER_COUNT);
      }
      join.none_left = false;
    } else {
      join.none_left = true;
    }
  }
  --At<uint32_t>(task_manager, battle_step::TASK_MANAGER_INSIDE);
  reinterpret_cast<battle_step::QueueLockFn>(battle_step::QUEUE_UNLOCK)(lock);

  if (damaged != nullptr) {
    game_fetch_only.store(true, std::memory_order_relaxed);
    log_api->log("renodx_attila64: step pieces first: check: the queue's list is damaged %s our move, the game's fetch "
                 "from now on",
                 damaged);
  }
  if (join.game_fetch) return game_fetch(task_manager, skip_child);
  // Once a run: the log then says that the row does something, not only that it is in.
  if (moved != 0 && !first_move_logged.load(std::memory_order_relaxed)
      && !first_move_logged.exchange(true, std::memory_order_relaxed)) {
    log_api->log("renodx_attila64: step pieces first: at work (%u pieces moved past %u tasks, thread %lu)", moved,
                 passed, GetCurrentThreadId());
  }
  return piece;
}

// Whether the code the row stands on is the game's: the queue's fetch from its first byte (another party's hook there
// has its own rule for what a thread gets, and this row would take one caller from it) and the step's own code. False
// with one line; `moment` says when it was looked at.
[[nodiscard]] inline bool CheckGameCode(const LoaderApi& api, std::span<const SoundRange> ranges, const char* moment) {
  if (std::memcmp(reinterpret_cast<const void*>(hand_over::FETCH_ENTRY), hand_over::FETCH_ENTRY_BYTES.data(),
                  hand_over::FETCH_ENTRY_BYTES.size())
      != 0) {
    api.log("renodx_attila64: step pieces first: off (%s: another hook on the task fetch %#zx)", moment,
            size_t{hand_over::FETCH_ENTRY});
    return false;
  }
  const uint32_t differing = sound_guard::DifferingRanges(ranges);
  if (differing == 0) return true;
  api.log("renodx_attila64: step pieces first: off (%s: game code at %#x is not the game's, ranges %#x)", moment,
          ranges[std::countr_zero(differing)].lo, differing);
  return false;
}

// The row's step, once CheckGameCode and the site's CheckSite passed.
[[nodiscard]] inline Refusal Install(const LoaderApi& near_api, const LoaderApi& api, bool check,
                                     std::span<AppliedSite> applied) {
  log_api = &api;
  check_lists = check;
  std::array<uint8_t, RELAY.size()> relay = RELAY;
  const auto target = reinterpret_cast<uint64_t>(&Fetch);
  std::memcpy(relay.data() + RELAY_TARGET, &target, sizeof(target));
  auto* const memory = static_cast<uint8_t*>(near_api.code_near_game(RELAY.size()));
  const Refusal refusal = InstallRelay(near_api, ROW_STEP_PIECES_FIRST, "step pieces first", memory, relay, applied);
  if (refusal == REFUSAL_NONE) {
    api.log("renodx_attila64: step pieces first: on (relay %#zx%s)", reinterpret_cast<uintptr_t>(memory),
            (check ? ", StepPiecesCheck" : ""));
  } else {
    api.log("renodx_attila64: step pieces first: off (%s)", REFUSAL_WORDS[refusal]);
  }
  return refusal;
}

// The game's start, with the site written: the same code once more, after the loader's late writes and before any
// battle. Code that is not the game's any more, or a site that is not ours any more: every call becomes the game's own
// fetch, and the game's bytes go back into the site if ours still stand there. False: the row does nothing from now on.
[[nodiscard]] inline bool RecheckAtGameStart(const LoaderApi& api, std::span<const SoundRange> ranges,
                                             AppliedSite* applied) {
  const Site& site = SITES[LABEL_STEP_PIECES_FETCH];
  const bool site_ours = SiteUnchanged(site, *applied);
  if (CheckGameCode(api, ranges, "game start") && site_ours) {
    api.log("renodx_attila64: step pieces first: in, game code unchanged");
    return true;
  }
  game_fetch_only.store(true, std::memory_order_relaxed);
  const char* outcome = "are no longer ours, left";
  if (site_ours) {
    outcome = (RevertPatch(api, site, applied) ? "put back"
                                               : "could not be put back, the game's fetch is called from there");
  }
  api.log("renodx_attila64: step pieces first: off from the game's start on, the site's bytes %s", outcome);
  return false;
}

}  // namespace twattila::attila64_plugin::step_pieces
