/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Step Pieces First (step_pieces.hpp, as shipped) on the game's task queue. Without the game's file: its fetch against
// a model of the queue on random lists, the state it keeps of a wait, a queue that is not as read, the test key, and
// the row's check, step and game-start check on a made-up image. With it: the same on the game's own fetch, then the
// game's own code from the append of the pieces to the end of the wait, on its own task threads' loop, with a second
// thread that keeps the queue filled; only the lock, the semaphore, the heap and the two bodies are the test's.
// step_pieces_test.exe [<the game's Linux executable> [groups | -bench | dll <the plugin DLL> <variant>]]; exit code =
// failures, 77 = the game-file part did not run, 124 = a run hung.

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <functional>
#include <memory>
#include <numeric>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "../step_pieces.hpp"
#include "fake_loader.hpp"

namespace twattila::attila64_plugin::test {
namespace {

using battle_step::At;
using Task = battle_step::HelperTask;

constexpr uintptr_t GAME_APPEND = 0x5df9a5;      // the battle step's last loop from the queue's lock on, to its return
constexpr uintptr_t GAME_WAIT_FETCH = 0x5dfbd6;  // its call of the fetch
constexpr uintptr_t GAME_TASK_THREAD = 0x3062d00;  // the loop of one of the game's task threads
constexpr uintptr_t PIECE_TABLE = 0x3798e00;       // the pieces' table
constexpr size_t PIECE_FIRST = 0x30;               // a piece's first item, the one behind its last, its two pointers
constexpr size_t PIECE_END = 0x34;
constexpr size_t PIECE_CONTEXT = 0x38;
constexpr size_t PIECE_FRAME = 0x40;
constexpr size_t MANAGER_THREADS = 0x4;  // in the task manager: how many task threads, and the array of them
constexpr size_t MANAGER_THREAD_LIST = 0x8;
constexpr size_t MANAGER_THREAD_API = 0x30;
constexpr size_t THREAD_MANAGER = 0x8;  // in a task thread's object
constexpr size_t THREAD_ID = 0x28;
constexpr size_t THREAD_STATE = 0x30;
constexpr size_t THREAD_EVENT = 0x38;
constexpr size_t THREAD_POSTS = 0x40;
constexpr uint32_t THREAD_STOPS = 3;
constexpr uint64_t HANG_MS = 60000;

struct Group {
  void* next = nullptr;
  std::atomic<uint32_t> open = 0;
};
static_assert(offsetof(Group, open) == step_pieces::GROUP_OPEN && sizeof(std::atomic<uint32_t>) == sizeof(uint32_t));
using TaskFn = void(ATTILA64_GAME_CALL*)(Task* task) noexcept;
using FetchFn = Task*(ATTILA64_GAME_CALL*)(void* task_manager, uint32_t skip_child) noexcept;
const auto game_fetch = reinterpret_cast<FetchFn>(hand_over::FETCH_ENTRY);

alignas(64) std::array<uint8_t, 0x80> manager = {};
Task*& Head() { return At<Task*>(manager.data(), battle_step::TASK_MANAGER_HEAD); }
Task*& Tail() { return At<Task*>(manager.data(), battle_step::TASK_MANAGER_TAIL); }
uint32_t& Count() { return At<uint32_t>(manager.data(), battle_step::TASK_MANAGER_COUNT); }
uint32_t& Inside() { return At<uint32_t>(manager.data(), battle_step::TASK_MANAGER_INSIDE); }
Task* Fetch(Group* group, uint32_t skip_child = 0) {
  return static_cast<Task*>(step_pieces::Fetch(manager.data(), skip_child, group));
}

int64_t Now() {
  LARGE_INTEGER now = {};
  QueryPerformanceCounter(&now);
  return now.QuadPart;
}
const double ticks_a_ms = [] {
  LARGE_INTEGER frequency = {};
  QueryPerformanceFrequency(&frequency);
  return static_cast<double>(frequency.QuadPart) / 1000.0;
}();

// The queue's lock: who holds it, and the counter the game keeps beside it, which every thread leaves as it found it.
SRWLOCK queue_lock = SRWLOCK_INIT;
std::atomic<DWORD> queue_holder = 0;
std::atomic<uint32_t> lock_faults = 0;
uint32_t inside_base = 0;
thread_local int next_lock_result = 0;
thread_local uint32_t locks = 0;
thread_local uint32_t unlocks = 0;
bool time_locks = false;
thread_local int64_t lock_taken = 0;
thread_local int64_t longest_hold = 0;
thread_local int64_t held = 0;
ATTILA64_GAME_CALL int QueueLock(void* lock) noexcept {
  if (next_lock_result != 0) return std::exchange(next_lock_result, 0);
  if (lock != manager.data() + battle_step::TASK_MANAGER_LOCK) return 0;  // a group's own, made with it
  AcquireSRWLockExclusive(&queue_lock);
  lock_faults += ((queue_holder.exchange(GetCurrentThreadId()) != 0 || Inside() != inside_base) ? 1 : 0);
  ++locks;
  if (time_locks) {
    lock_taken = Now();
  }
  return 0;
}
ATTILA64_GAME_CALL int QueueUnlock(void* /*lock*/) noexcept {
  ++unlocks;
  if (queue_holder.load() != GetCurrentThreadId()) {
    ++lock_faults;
    return 1;
  }
  if (time_locks) {
    const int64_t hold = Now() - lock_taken;
    longest_hold = std::max(longest_hold, hold);
    held += hold;
  }
  lock_faults += ((Inside() != inside_base) ? 1 : 0);
  queue_holder.store(0);
  ReleaseSRWLockExclusive(&queue_lock);
  return 0;
}
std::atomic<uint32_t> printed = 0;
ATTILA64_GAME_CALL int Print(const char* /*format*/) noexcept {
  ++printed;
  return 0;
}
ATTILA64_GAME_CALL int Ignore() noexcept { return 0; }
ATTILA64_GAME_CALL void* Allocate(size_t bytes, size_t /*alignment*/) noexcept { return std::malloc(bytes); }
ATTILA64_GAME_CALL int Post(HANDLE semaphore) noexcept {
  ReleaseSemaphore(semaphore, 1, nullptr);
  return 0;
}
ATTILA64_GAME_CALL int Wait(HANDLE semaphore) noexcept {
  WaitForSingleObject(semaphore, INFINITE);
  return 0;
}

// The game's fetch, where its file is not there.
ATTILA64_GAME_CALL Task* StandInFetch(void* /*task_manager*/, uint32_t skip_child) noexcept {
  QueueLock(manager.data() + battle_step::TASK_MANAGER_LOCK);
  ++Inside();
  Task* task = Head();
  while (skip_child != 0 && task != nullptr && task->child != 0) {
    task = static_cast<Task*>(task->next);
  }
  if (task != nullptr && task->in_queue != 0) {
    ((task->previous != nullptr) ? At<void*>(task->previous, offsetof(Task, next)) : At<void*>(&Head(), 0)) =
        task->next;
    ((task->next != nullptr) ? At<void*>(task->next, offsetof(Task, previous)) : At<void*>(&Tail(), 0)) =
        task->previous;
    task->previous = nullptr;
    task->next = nullptr;
    task->in_queue = 0;
    --Count();
  }
  --Inside();
  QueueUnlock(nullptr);
  return task;
}

// --- The fetch against a model of the queue, on one thread ---

using Model = std::vector<Task*>;
void SetQueue(const Model& model) {
  for (size_t index = 0; index < model.size(); ++index) {
    model[index]->previous = ((index != 0) ? model[index - 1] : nullptr);
    model[index]->next = ((index + 1 != model.size()) ? model[index + 1] : nullptr);
  }
  Head() = (model.empty() ? nullptr : model.front());
  Tail() = (model.empty() ? nullptr : model.back());
  Count() = static_cast<uint32_t>(model.size());
}
bool Holds(const Model& model) {
  if (Head() != (model.empty() ? nullptr : model.front()) || Tail() != (model.empty() ? nullptr : model.back())
      || Count() != model.size() || Inside() != inside_base) {
    return false;
  }
  for (size_t index = 0; index < model.size(); ++index) {
    if (model[index]->previous != ((index != 0) ? model[index - 1] : nullptr)
        || model[index]->next != ((index + 1 != model.size()) ? model[index + 1] : nullptr)) {
      return false;
    }
  }
  return true;
}
// The model's fetch: with another task at the head, the last run of `group` goes to the front in its order; then the
// head, when it is the group's.
Task* ModelFetch(Model* model, const Group* group, uint32_t skip_child) {
  const auto is_ours = [group](const Task* task) { return task->parent == group; };
  if (!model->empty() && !is_ours(model->front())) {
    const auto run_end = std::find_if(model->rbegin(), model->rend(), is_ours).base();
    const auto run_begin = std::find_if_not(std::make_reverse_iterator(run_end), model->rend(), is_ours).base();
    std::rotate(model->begin(), run_begin, run_end);
  }
  if (model->empty() || !is_ours(model->front()) || (skip_child != 0 && model->front()->child != 0)) return nullptr;
  Task* const piece = model->front();
  if (piece->in_queue != 0) {
    model->erase(model->begin());
  }
  return piece;
}

void Reset() {
  step_pieces::join = {};
  step_pieces::game_fetch_only.store(false);
  step_pieces::check_lists = false;
}

constexpr uint32_t QUEUE_LONGEST = 600;
void TestLists(uint32_t rounds) {
  std::mt19937 random(1658);
  const auto below = [&random](uint32_t limit) { return random() % limit; };
  static std::array<Task, QUEUE_LONGEST + 128> tasks;
  std::array<Group, 3> groups;
  uint32_t wrong = 0;
  std::array<uint32_t, 8> places = {};
  uint32_t fetches = 0;
  for (uint32_t round = 0; round < rounds && wrong == 0; ++round) {
    Reset();
    step_pieces::check_lists = below(2) != 0;
    inside_base = below(3);
    Inside() = inside_base;
    const uint32_t skip_child = below(2);
    const uint32_t place = below(static_cast<uint32_t>(places.size()));
    ++places[place];
    const uint32_t others = ((place == 4) ? 0 : below((below(8) == 0) ? QUEUE_LONGEST : 40));
    const uint32_t ours = ((place == 5) ? 0 : 1 + below(48));
    size_t used = 0;
    const auto make = [&](Group* group) {
      Task* const task = &tasks[used++];
      std::memset(static_cast<void*>(task), 0, sizeof(Task));
      task->parent = group;
      task->in_queue = 1;
      task->child = ((group != &groups[0] && below(4) == 0) ? 1 : 0);
      return task;
    };
    Model model;
    for (uint32_t other = 0; other < others; ++other) {
      model.push_back(make((below(8) == 0) ? nullptr : &groups[1 + below(2)]));
    }
    // Our run at the tail, a few tasks before it, anywhere, at the head, alone, absent, in two parts, or one by one.
    size_t at = model.size();
    switch (place) {
      case 1:  at -= std::min<size_t>(at, 1 + below(3)); break;
      case 2:  at = below(static_cast<uint32_t>(at) + 1); break;
      case 3:  at = 0; break;
      default: break;
    }
    for (uint32_t piece = 0; piece < ours; ++piece) {
      if (place == 7 || (place == 6 && piece == ours / 2)) {
        at = below(static_cast<uint32_t>(model.size()) + 1);
      }
      model.insert(model.begin() + static_cast<ptrdiff_t>(at), make(&groups[0]));
      ++at;
    }
    if (ours != 0 && below(16) == 0) {
      (*std::ranges::find_if(model, [&groups](const Task* task) { return task->parent == &groups[0]; }))->child = 1;
    }
    if (ours != 0 && below(16) == 0) {
      tasks[others + below(ours)].in_queue = 0;
    }
    groups[0].open.store(ours);
    SetQueue(model);
    if (std::ranges::find(model, uint8_t{0}, &Task::in_queue) != model.end()) {
      step_pieces::check_lists = false;
    }
    for (bool done = false; !done && wrong == 0;) {
      const uint32_t locks_before = locks;
      Task* const expected = ModelFetch(&model, &groups[0], skip_child);
      Task* const piece = Fetch(&groups[0], skip_child);
      ++fetches;
      const bool unlinked = piece == nullptr
                            || (piece->in_queue == 0 && piece->previous == nullptr && piece->next == nullptr)
                            || std::ranges::find(model, piece) != model.end();
      if (piece != expected || !Holds(model) || locks - locks_before != 1 || locks != unlocks || !unlinked) {
        ++wrong;
        std::printf("  list round %u (place %u, %u others, %u ours, marked %u): piece %p, expected %p\n", round, place,
                    others, ours, skip_child, static_cast<void*>(piece), static_cast<void*>(expected));
      }
      // A task that is not marked as queued comes back again and again, as from the game's fetch.
      done = piece == nullptr || std::ranges::find(model, piece) != model.end();
      if (!done && below(4) == 0) {
        Task* const taken = (model.empty() ? nullptr : model.front());
        if (taken != nullptr && taken->in_queue != 0) {
          model.erase(model.begin());
        }
        wrong += ((game_fetch(manager.data(), 0) != taken || !Holds(model)) ? 1 : 0);
      }
      if (!done && below(4) == 0 && used < tasks.size()) {
        model.push_back(make(&groups[1]));
        SetQueue(model);
      }
    }
  }
  Expect(wrong == 0 && lock_faults == 0, "lists: every fetch gives the model's piece and leaves the model's list");
  Expect(!Logged("damaged"), "lists: the test key finds every list whole");
  std::printf("  lists: %u queues, %u fetches\n", rounds, fetches);
  inside_base = 0;
  Inside() = 0;
}

// --- What the fetch keeps of a wait ---

// Tasks of another group in memory that is closed between two calls: a call that reads one of them opens it and counts.
struct Backlog {
  Task* tasks = nullptr;
  uint32_t count = 0;
  bool open = false;
  uint32_t walks = 0;
  void Close() {
    DWORD old = 0;
    VirtualProtect(tasks, sizeof(Task) * count, PAGE_NOACCESS, &old);
    open = false;
  }
  void Open() {
    DWORD old = 0;
    VirtualProtect(tasks, sizeof(Task) * count, PAGE_READWRITE, &old);
    open = true;
  }
};
Backlog backlog;
LONG CALLBACK OnFault(EXCEPTION_POINTERS* error) {
  if (error->ExceptionRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION) return EXCEPTION_CONTINUE_SEARCH;
  const auto at = static_cast<uintptr_t>(error->ExceptionRecord->ExceptionInformation[1]);
  const auto first = reinterpret_cast<uintptr_t>(backlog.tasks);
  if (backlog.tasks != nullptr && !backlog.open && at >= first && at < first + (sizeof(Task) * backlog.count)) {
    backlog.Open();
    ++backlog.walks;
    return EXCEPTION_CONTINUE_EXECUTION;
  }
  std::printf(
      "FAIL: access violation at %#zx by code at %#zx (exe %+lld)\n", at,
      static_cast<size_t>(error->ContextRecord->Rip),
      static_cast<long long>(error->ContextRecord->Rip - reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr))));
  TerminateProcess(GetCurrentProcess(), EXCEPTION_ACCESS_VIOLATION);
  return EXCEPTION_CONTINUE_SEARCH;
}

void TestState() {
  Reset();
  Group ours;
  Group other;
  Group drawing;
  static std::array<Task, 32> tasks;
  const auto make = [](Task* task, Group* group) {
    task->parent = group;
    task->in_queue = 1;
    task->child = 0;
    return task;
  };
  // The head is readable, the 200 behind it are not.
  backlog.count = 200;
  backlog.tasks =
      static_cast<Task*>(VirtualAlloc(nullptr, sizeof(Task) * backlog.count, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE));
  backlog.open = true;
  Model model = {make(tasks.data(), &drawing)};
  for (uint32_t index = 0; index < backlog.count; ++index) {
    model.push_back(make(new (&backlog.tasks[index]) Task(), &drawing));
  }
  const Model drawing_only = model;
  // One call with the backlog closed: its piece, whether it read the backlog and whether it took the lock.
  struct Call {
    Task* piece = nullptr;
    uint32_t walks = 0;
    uint32_t locks = 0;
  };
  const auto call = [](Group* group) {
    if (backlog.open) {
      backlog.Close();
    }
    const uint32_t walks_before = backlog.walks;
    const uint32_t locks_before = locks;
    Task* const piece = Fetch(group);
    return Call{.piece = piece, .walks = backlog.walks - walks_before, .locks = locks - locks_before};
  };
  // Appends `count` pieces of `group`, from tasks[first] on.
  const auto append = [&](Group* group, size_t first, uint32_t count) {
    if (!backlog.open) {
      backlog.Open();
    }
    for (size_t piece = first; piece < first + count; ++piece) {
      model.push_back(make(&tasks[piece], group));
    }
    SetQueue(model);
    group->open += count;
  };
  const auto forget = [&] {
    if (!backlog.open) {
      backlog.Open();
    }
    model = drawing_only;
    SetQueue(model);
  };

  append(&ours, 1, 3);
  Call taken = call(&ours);
  Expect(taken.piece == &tasks[1] && taken.walks == 1 && taken.locks == 1, "state: the first call moves the pieces");
  taken = call(&ours);
  Expect(taken.piece == &tasks[2] && taken.walks == 0, "state: the second takes the head without a look behind it");
  taken = call(&ours);
  Expect(taken.piece == &tasks[3] && taken.walks == 0, "state: the third too");
  --ours.open;
  taken = call(&ours);
  Expect(taken.piece == nullptr && taken.locks == 1 && taken.walks <= 1, "state: the fourth finds that none is left");
  // Two pieces still run on other threads: a call takes the lock once in LOOK_AGAIN_POLLS, reads the head alone, and
  // the queue only once in WALK_AGAIN_LOOKS of those.
  constexpr uint32_t WALK_POLLS = step_pieces::LOOK_AGAIN_POLLS * step_pieces::WALK_AGAIN_LOOKS;
  uint32_t polls_wrong = 0;
  uint32_t walks = 0;
  for (uint32_t poll = 1; poll <= 2 * WALK_POLLS; ++poll) {
    if (poll == 1000) {
      --ours.open;  // a count that falls is no new wait
    }
    const uint32_t locks_before = locks;
    const uint32_t walks_before = backlog.walks;
    if (backlog.open) {
      backlog.Close();
    }
    const Task* const piece = Fetch(&ours);
    const bool look = poll % step_pieces::LOOK_AGAIN_POLLS == 0;
    walks += backlog.walks - walks_before;
    polls_wrong += ((piece != nullptr || (locks - locks_before) != (look ? 1u : 0u)
                     || (backlog.walks != walks_before) != (poll % WALK_POLLS == 0))
                        ? 1
                        : 0);
  }
  Expect(polls_wrong == 0 && walks == 2, "state: no lock but for every 4,096th call, no walk but for every 262,144th");
  // The group's object used again by the next step: more pieces than were open last are found at once.
  forget();
  append(&ours, 4, 2);
  taken = call(&ours);
  Expect(taken.piece == &tasks[4] && taken.walks == 1, "state: a count above the last one is a new wait");
  Expect(call(&ours).piece == &tasks[5], "state: its second piece");
  // With no more pieces than were open last: found by the later looks, at the head after at most 4,096 calls, behind
  // the backlog after at most 262,144.
  const auto calls_until_piece = [&ours](Task* wanted, uint32_t limit) {
    if (backlog.open) {
      backlog.Close();
    }
    for (uint32_t calls = 1; calls <= limit; ++calls) {
      if (Task* const piece = Fetch(&ours); piece != nullptr) return ((piece == wanted) ? calls : 0);
    }
    return limit + 1;
  };
  ours.open.store(1);
  Expect(call(&ours).piece == nullptr && call(&ours).locks == 0, "state: none left again");
  forget();
  model.clear();
  ours.open.store(0);
  append(&ours, 6, 1);
  const uint32_t head_calls = calls_until_piece(&tasks[6], 2 * WALK_POLLS);
  Expect(head_calls != 0 && head_calls <= step_pieces::LOOK_AGAIN_POLLS,
         "state: one piece alone in the queue of a group used again");
  Expect(call(&ours).piece == nullptr && call(&ours).locks == 0, "state: none left once more");
  forget();
  ours.open.store(0);
  append(&ours, 7, 1);
  const uint32_t backlog_calls = calls_until_piece(&tasks[7], 2 * WALK_POLLS);
  Expect(backlog_calls != 0 && backlog_calls <= WALK_POLLS,
         "state: one piece behind the backlog of a group used again");
  // Another group is another wait, and so is the first one after it.
  Expect(call(&ours).piece == nullptr && call(&ours).locks == 0, "state: none left before the other group");
  forget();
  append(&other, 8, 1);
  Expect(call(&other).piece == &tasks[8], "state: another group's piece at once");
  forget();
  ours.open.store(0);
  append(&ours, 9, 1);
  Expect(call(&ours).piece == &tasks[9], "state: back to the first group, at once");
  // Each thread has its own.
  Expect(call(&ours).piece == nullptr && call(&ours).locks == 0, "state: none left on this thread");
  forget();
  ours.open.store(0);
  append(&ours, 10, 2);
  ours.open.store(1);
  const uint32_t polls_before = step_pieces::join.polls;
  Task* seen = nullptr;
  std::thread([&seen, &ours] { seen = Fetch(&ours); }).join();
  Expect(seen == &tasks[10] && step_pieces::join.polls == polls_before && step_pieces::join.none_left,
         "state: another thread's first call is its own");
  forget();
  SetQueue({});
  VirtualFree(backlog.tasks, 0, MEM_RELEASE);
  backlog.tasks = nullptr;
}

// --- A queue that is not as read ---

void TestStaysOut() {
  Group ours;
  Group drawing;
  static std::array<Task, step_pieces::WALK_LIMIT + 16> tasks;
  // `front` tasks of the drawing's, `run` of ours, `behind` of the drawing's.
  Model model;
  const auto build = [&](uint32_t front, uint32_t run, uint32_t behind) {
    Reset();
    model.clear();
    for (uint32_t index = 0; index < front + run + behind; ++index) {
      Task& task = tasks[index];
      task.parent = ((index >= front && index < front + run) ? &ours : &drawing);
      task.in_queue = 1;
      task.child = 0;
      model.push_back(&task);
    }
    ours.open.store(run);
    SetQueue(model);
  };
  // The call is the game's: the head comes back, and nothing else has moved.
  const auto is_games = [&](Task* piece) {
    if (piece != model.front()) return false;
    model.erase(model.begin());
    return Holds(model);
  };
  constexpr uint32_t LIMIT = step_pieces::WALK_LIMIT;

  build(2, 3, 1);
  next_lock_result = 0x16;
  const uint32_t locks_before = locks;
  Expect(is_games(Fetch(&ours)) && locks - locks_before == 1, "stays out: a lock that fails is the game's fetch");
  Expect(Fetch(&ours) == &tasks[2], "stays out: the next call is ours again");

  build(1, 2, LIMIT - 1);
  Expect(Fetch(&ours) == &tasks[1], "stays out: 4,095 tasks behind ours are passed");
  build(2, 2, LIMIT);  // the drawing's second one is the head of the next call
  uint32_t before = locks;
  Expect(is_games(Fetch(&ours)) && locks - before == 2, "stays out: 4,096 are not");
  before = locks;
  Expect(is_games(Fetch(&ours)) && locks - before == 1, "stays out: the wait's next call does not search");
  build(1, 2, LIMIT + 5);
  Expect(is_games(Fetch(&ours)), "stays out: nor are more");
  build(1, LIMIT - 1, 0);
  Expect(Fetch(&ours) == &tasks[1], "stays out: 4,095 pieces of ours are moved");
  build(1, LIMIT, 0);
  Expect(is_games(Fetch(&ours)), "stays out: 4,096 are not");
  build(1, LIMIT + 5, 0);
  Expect(is_games(Fetch(&ours)), "stays out: nor are more of ours");

  build(3, 2, 0);
  tasks[3].previous = nullptr;
  Expect(Fetch(&ours) == tasks.data() && Head() == &tasks[1] && Tail() == &tasks[4] && tasks[2].next == &tasks[3]
             && tasks[1].previous == nullptr && Count() == 4 && Inside() == 0,
         "stays out: a first piece without a task before it, with another at the head, is not moved");

  // The test key: each damage once, one line, and the game's fetch from then on.
  const auto damaged = [&](const char* what, auto&& damage) {
    build(3, 2, 2);
    step_pieces::check_lists = true;
    {
      const std::scoped_lock lock(log_mutex);
      log_lines.clear();
    }
    damage();
    const Task* const first = Fetch(&ours);
    const Task* const second = Fetch(&ours);
    const std::shared_lock lock(log_mutex);
    Expect(first == tasks.data() && second == &tasks[1] && step_pieces::game_fetch_only.load() && log_lines.size() == 1
               && log_lines.front().find("list is damaged before our move, the game's fetch from now on")
                      != std::string::npos,
           what);
  };
  damaged("test key: a count too high", [] { ++Count(); });
  damaged("test key: a count too low", [] { --Count(); });
  damaged("test key: a link back that is another's", [] { tasks[2].previous = tasks.data(); });
  damaged("test key: a task in the list that is not marked", [] { tasks[2].in_queue = 0; });
  damaged("test key: a tail that is not the last", [] { Tail() = &tasks[5]; });
  build(3, 2, 2);
  step_pieces::check_lists = true;
  Expect(Fetch(&ours) == &tasks[3] && Fetch(&ours) == &tasks[4] && !step_pieces::game_fetch_only.load(),
         "test key: a whole list is moved");
  Expect(lock_faults == 0 && locks == unlocks, "stays out: every lock has its unlock, and the counter is as it was");
  Reset();
  SetQueue({});
}

// --- The row's check, its step and the game's start ---

// The site's call with a group in r13: push r13; mov r13, rdx; jmp [rip]; <the call's address>. Behind the call,
// without the game's file, stands its end: pop r13; ret.
using SiteFn = Task*(ATTILA64_GAME_CALL*)(void* task_manager, uint32_t skip_child, void* group) noexcept;

void TestInstall(bool with_game) {
  const Site& site = SITES[LABEL_STEP_PIECES_FETCH];
  auto* const site_bytes = reinterpret_cast<uint8_t*>(uintptr_t{site.address});
  const uint8_t* const games = site.window.data() + SITE_MARGIN;
  auto ranges = STEP_PIECES_RANGES;
  if (!with_game) {
    std::memcpy(site_bytes - SITE_MARGIN, site.window.data(), (2 * SITE_MARGIN) + site.length);
    // The image's own hashes, made as the generator makes the game's.
    for (SoundRange& range : ranges) {
      range.hash =
          battle_step::Fnv1a<uint64_t>(reinterpret_cast<const uint8_t*>(uintptr_t{range.lo}), range.field - range.lo);
      if (range.field == range.hi) continue;
      range.hash =
          battle_step::Fnv1a<uint64_t>(reinterpret_cast<const uint8_t*>(uintptr_t{range.field} + sizeof(uint32_t)),
                                       range.hi - range.field - sizeof(uint32_t), range.hash);
    }
  }
  const LoaderApi api = MakeApi("", GAME_HI_MIN);
  const auto clear_log = [] {
    const std::scoped_lock lock(log_mutex);
    log_lines.clear();
  };
  const auto lines = [] {
    const std::shared_lock lock(log_mutex);
    return log_lines.size();
  };

  // The check, and each byte it stands on.
  clear_log();
  Expect(CheckSite(site, FOREIGN).refusal == REFUSAL_NONE && step_pieces::CheckGameCode(api, ranges, "init")
             && lines() == 0,
         "check: the game's code passes without a line");
  for (const SoundRange& range : ranges) {
    for (const uint32_t address : {range.lo, range.lo + ((range.hi - range.lo) / 2), range.hi - 1}) {
      auto* const byte = reinterpret_cast<uint8_t*>(uintptr_t{address});
      clear_log();
      *byte ^= 0x01;
      Expect(!step_pieces::CheckGameCode(api, ranges, "init") && lines() == 1
                 && Logged("step pieces first: off (init: game code at 0x"),
             "check: a changed byte of a range keeps the row out");
      *byte ^= 0x01;
    }
  }
  for (size_t index = 0; index < hand_over::FETCH_ENTRY_BYTES.size(); ++index) {
    auto* const byte = reinterpret_cast<uint8_t*>(hand_over::FETCH_ENTRY + index);
    clear_log();
    *byte ^= 0x01;
    Expect(!step_pieces::CheckGameCode(api, ranges, "init") && lines() == 1
               && Logged("step pieces first: off (init: another hook on the task fetch 0x6e88f0)"),
           "check: a changed byte of the fetch's entry keeps the row out");
    *byte ^= 0x01;
  }
  site_bytes[1] ^= 0x01;
  Expect(step_pieces::CheckGameCode(api, ranges, "init"), "check: the site's own bytes are the site check's");
  site_bytes[1] ^= 0x01;

  // The step.
  std::array<AppliedSite, SITES.size()> applied = {};
  AppliedSite& site_applied = applied[LABEL_STEP_PIECES_FETCH];
  const auto is_games = [&] { return std::memcmp(site_bytes, games, site.length) == 0; };
  const auto install = [&] {
    applied = {};
    clear_log();
    return step_pieces::Install(api, api, false, applied);
  };
  failing_code_calls = 1;
  Expect(install() == REFUSAL_NO_MEMORY && is_games() && !site_applied.applied && lines() == 2
             && Logged("site STEP_PIECES_FETCH 0x5dfbd7: skipped (NO_MEMORY)")
             && Logged("step pieces first: off (NO_MEMORY)"),
         "step: no code memory leaves the game's bytes");
  failing_patch_calls = 1;
  Expect(install() == REFUSAL_WRITE_FAILED && is_games() && !site_applied.applied
             && Logged("step pieces first: off (WRITE_FAILED)"),
         "step: a write the loader refuses leaves the game's bytes");
  Expect(install() == REFUSAL_NONE && site_applied.applied && !is_games() && SiteUnchanged(site, site_applied)
             && lines() == 2 && Logged("site STEP_PIECES_FETCH 0x5dfbd7: applied")
             && Logged("step pieces first: on (relay 0x"),
         "step: the site is written");
  int32_t rel32 = 0;
  std::memcpy(&rel32, site_bytes, sizeof(rel32));
  const auto* const relay = reinterpret_cast<const uint8_t*>(uintptr_t{site.address} + site.length + rel32);
  const auto fetch = reinterpret_cast<uintptr_t>(&step_pieces::Fetch);
  Expect(std::memcmp(relay, step_pieces::RELAY.data(), step_pieces::RELAY_TARGET) == 0
             && std::memcmp(relay + step_pieces::RELAY_TARGET, &fetch, sizeof(fetch)) == 0,
         "step: the site leads to the relay, the relay to the fetch");

  if (!with_game) {
    // The site's call, run: the group in r13 arrives, and the piece comes back.
    constexpr std::array<uint8_t, 12> TO_SITE = {0x41, 0x55, 0x49, 0x89, 0xd5, 0xff,
                                                 0x25, 0x00, 0x00, 0x00, 0x00, 0x90};
    constexpr std::array<uint8_t, 3> BEHIND_CALL = {0x41, 0x5d, 0xc3};
    std::array<uint8_t, BEHIND_CALL.size()> kept = {};
    std::memcpy(kept.data(), site_bytes + site.length, kept.size());
    std::memcpy(site_bytes + site.length, BEHIND_CALL.data(), BEHIND_CALL.size());
    auto* const bed = static_cast<uint8_t*>(api.code_near_game(32));
    std::memcpy(bed, TO_SITE.data(), TO_SITE.size());
    std::memcpy(bed + 11, &GAME_WAIT_FETCH, sizeof(GAME_WAIT_FETCH));
    Group ours;
    Group drawing;
    std::array<Task, 3> tasks;
    for (Task& task : tasks) {
      task.parent = ((&task == &tasks.back()) ? &ours : &drawing);
      task.in_queue = 1;
    }
    SetQueue({tasks.data(), &tasks[1], &tasks[2]});
    ours.open.store(1);
    Reset();
    step_pieces::first_move_logged.store(false);
    clear_log();
    const auto call_site = reinterpret_cast<SiteFn>(bed);
    Expect(call_site(manager.data(), 1, &ours) == &tasks[2] && Holds({tasks.data(), &tasks[1]})
               && Logged("step pieces first: at work (1 pieces moved past 2 tasks, thread ") && lines() == 1,
           "step: the site's call takes the group's piece, with the row's one line");
    Expect(call_site(manager.data(), 1, &ours) == nullptr && lines() == 1, "step: and then none");
    std::memcpy(site_bytes + site.length, kept.data(), kept.size());
    SetQueue({});
  }

  // The game's start.
  clear_log();
  Expect(step_pieces::RecheckAtGameStart(api, ranges, &site_applied) && lines() == 1
             && Logged("step pieces first: in, game code unchanged") && !step_pieces::game_fetch_only.load(),
         "game start: unchanged code leaves the row in");
  const auto put_back = [&](uintptr_t changed, const char* words, const char* what) {
    Expect(install() == REFUSAL_NONE, what);
    Reset();
    clear_log();
    auto* const byte = reinterpret_cast<uint8_t*>(changed);
    *byte ^= 0x01;
    Expect(!step_pieces::RecheckAtGameStart(api, ranges, &site_applied) && is_games() && !site_applied.applied
               && step_pieces::game_fetch_only.load() && lines() == 2 && Logged(words)
               && Logged("step pieces first: off from the game's start on, the site's bytes put back"),
           what);
    *byte ^= 0x01;
  };
  std::memcpy(site_bytes, games, site.length);
  put_back(hand_over::FETCH_ENTRY, "off (game start: another hook on the task fetch",
           "game start: a hooked fetch puts the game's bytes back");
  for (const SoundRange& range : ranges) {
    put_back(range.lo, "off (game start: game code at 0x", "game start: a changed range puts the game's bytes back");
  }
  Expect(install() == REFUSAL_NONE, "game start: installed for the write that fails");
  Reset();
  failing_patch_calls = 1;
  *reinterpret_cast<uint8_t*>(uintptr_t{ranges[0].lo}) ^= 0x01;
  Expect(!step_pieces::RecheckAtGameStart(api, ranges, &site_applied) && !is_games()
             && step_pieces::game_fetch_only.load()
             && Logged("could not be put back, the game's fetch is called from there"),
         "game start: bytes that cannot be put back lead to the game's fetch");
  *reinterpret_cast<uint8_t*>(uintptr_t{ranges[0].lo}) ^= 0x01;
  std::memcpy(site_bytes, games, site.length);
  Expect(install() == REFUSAL_NONE, "game start: installed for the other writer");
  Reset();
  clear_log();
  site_bytes[0] ^= 0x01;
  const std::array<uint8_t, 4> theirs = {site_bytes[0], site_bytes[1], site_bytes[2], site_bytes[3]};
  Expect(!step_pieces::RecheckAtGameStart(api, ranges, &site_applied)
             && std::memcmp(site_bytes, theirs.data(), theirs.size()) == 0 && step_pieces::game_fetch_only.load()
             && Logged("the site's bytes are no longer ours, left"),
         "game start: a site another party wrote is left alone");
  std::memcpy(site_bytes, games, site.length);
  // From then on the fetch is the game's.
  Group ours;
  Group drawing;
  std::array<Task, 2> tasks;
  tasks[0].parent = &drawing;
  tasks[1].parent = &ours;
  tasks[0].in_queue = 1;
  tasks[1].in_queue = 1;
  ours.open.store(1);
  SetQueue({tasks.data(), &tasks[1]});
  Expect(Fetch(&ours) == tasks.data(), "game start: with the row off a call is the game's fetch");
  Reset();
  SetQueue({});
}

// --- The game's own append, wake, wait and task threads ---

void Spin(int64_t ticks) {
  for (const int64_t end = Now() + ticks; Now() < end;) {
    _mm_pause();
  }
}

// One loop of the battle step: each piece counts its items.
struct Step {
  static constexpr uint32_t ITEMS_MOST = 640;
  std::array<std::atomic<uint32_t>, ITEMS_MOST> hits = {};
  int64_t work = 0;  // ticks a piece
  bool nests = false;
  uintptr_t frame_mark = 0;
  std::atomic<uint32_t> on_task_threads = 0;
};
thread_local uint32_t joins = 0;  // the waits this thread is in
std::atomic<uint32_t> foreign_in_wait = 0;
std::atomic<uint32_t> frames_wrong = 0;
std::atomic<uint64_t> progress = 0;
std::atomic<bool> watched = false;

// The battle step's code from the append on: (task manager, items, items a piece, pieces, context, frame word).
using StepFn = void(ATTILA64_GAME_CALL*)(void* task_manager, uint32_t items, uint32_t piece_items, uint32_t pieces,
                                         void* context, uintptr_t frame_word) noexcept;
StepFn step_bed = nullptr;
void WriteStepBed(const LoaderApi& api) {
  // push rbp; push r15; push r14; push r13; push r12; push rbx; sub rsp, 0x48; mov r14, rdi; mov ebp, esi;
  // mov r12d, edx; mov ebx, ecx; mov [rsp + 0x28], r8; mov [rsp + 0x38], r9; jmp [rip]
  constexpr std::array<uint8_t, 0x2a> CODE = {0x55, 0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x53, 0x48,
                                              0x83, 0xec, 0x48, 0x49, 0x89, 0xfe, 0x89, 0xf5, 0x41, 0x89, 0xd4,
                                              0x89, 0xcb, 0x4c, 0x89, 0x44, 0x24, 0x28, 0x4c, 0x89, 0x4c, 0x24,
                                              0x38, 0xff, 0x25, 0x00, 0x00, 0x00, 0x00, 0x90, 0x90};
  auto* const bed = static_cast<uint8_t*>(api.code_near_game(64));
  std::memcpy(bed, CODE.data(), CODE.size());
  std::memcpy(bed + 40, &GAME_APPEND, sizeof(GAME_APPEND));
  step_bed = reinterpret_cast<StepFn>(bed);
}
void RunStep(Step* step, uint32_t items, uint32_t piece_items) {
  ++joins;
  step_bed(manager.data(), items, piece_items, (items + piece_items - 1) / piece_items, step, step->frame_mark);
  --joins;
}
ATTILA64_GAME_CALL void RunPiece(Task* task) noexcept {
  auto* const step = At<Step*>(task, PIECE_CONTEXT);
  frames_wrong += ((*At<uintptr_t*>(task, PIECE_FRAME) != step->frame_mark) ? 1 : 0);
  if (step->work != 0) {
    Spin(step->work);
  }
  if (step->nests && At<uint32_t>(task, PIECE_FIRST) == 0) {
    static thread_local Step inner;
    inner.frame_mark = 0x5afe;
    RunStep(&inner, 2, 1);
    frames_wrong += ((inner.hits[0].exchange(0) != 1 || inner.hits[1].exchange(0) != 1) ? 1 : 0);
  }
  for (uint32_t item = At<uint32_t>(task, PIECE_FIRST); item < At<uint32_t>(task, PIECE_END); ++item) {
    ++step->hits[item];
  }
  step->on_task_threads += ((joins == 0) ? 1 : 0);
}
ATTILA64_GAME_CALL void DonePiece(Task* /*task*/, uint32_t /*flag*/) noexcept {}
ATTILA64_GAME_CALL void FreePiece(Task* task) noexcept { std::free(task); }

// The drawing's tasks, and what the test's threads do with a task they fetched: as the game's loops.
struct Drawing : Task {
  std::atomic<uint32_t> runs = 0;
  int64_t work = 0;
};
std::atomic<int64_t> last_drawing_end = 0;
ATTILA64_GAME_CALL void RunDrawing(Task* task) noexcept {
  foreign_in_wait += ((joins != 0) ? 1 : 0);
  auto* const drawing = static_cast<Drawing*>(task);
  if (drawing->work != 0) {
    Spin(drawing->work);
    last_drawing_end.store(Now());
  }
  ++drawing->runs;
}
ATTILA64_GAME_CALL void LeaveDrawing(Task* /*task*/) noexcept {}
const std::array<void*, 5> drawing_table = {reinterpret_cast<void*>(&RunDrawing), reinterpret_cast<void*>(&DonePiece),
                                            nullptr, nullptr, reinterpret_cast<void*>(&LeaveDrawing)};
// Appends tasks as the game does: under the lock, with a wake only from an empty queue. `group` null: none.
template <typename AnyTask>
void Append(Group* group, const void* table, std::span<AnyTask> tasks) {
  QueueLock(manager.data() + battle_step::TASK_MANAGER_LOCK);
  ++Inside();
  const uint32_t before = Count();
  for (AnyTask& task : tasks) {
    At<const void*>(&task, 0) = table;
    task.parent = group;
    task.previous = Tail();
    task.next = nullptr;
    ((Head() == nullptr) ? Head() : At<Task*>(Tail(), offsetof(Task, next))) = &task;
    Tail() = &task;
    task.in_queue = 1;
    ++Count();
    if (group != nullptr) {
      ++group->open;
    }
  }
  --Inside();
  QueueUnlock(nullptr);
  if (before == 0) {
    reinterpret_cast<battle_step::QueueWakeFn>(battle_step::QUEUE_WAKE)(manager.data());
  }
}
void WaitDrawing(Group* group, uint32_t skip_child) {
  while (group->open.load() != 0) {
    Task* const task = game_fetch(manager.data(), skip_child);
    if (task == nullptr) {
      _mm_pause();
      continue;
    }
    auto* const parent = static_cast<Group*>(task->parent);
    const auto entry = [task](size_t index) { return reinterpret_cast<TaskFn>(At<void**>(task, 0)[index]); };
    entry(0)(task);
    entry(1)(task);
    if (parent == nullptr) continue;
    --parent->open;
    entry(4)(task);
  }
}

// The battle step's own task: no group, and only a task thread takes it.
struct StepTask : Task {
  std::function<void()> run;
  std::atomic<bool> done = false;
};
StepTask step_task;
ATTILA64_GAME_CALL void RunStepTask(Task* /*task*/) noexcept { step_task.run(); }
ATTILA64_GAME_CALL void DoneStepTask(Task* /*task*/, uint32_t /*flag*/) noexcept { step_task.done.store(true); }
const std::array<void*, 5> step_task_table = {reinterpret_cast<void*>(&RunStepTask),
                                              reinterpret_cast<void*>(&DoneStepTask)};

// The game's thread interface: which thread this is.
ATTILA64_GAME_CALL uint32_t ThisThread(void* /*self*/) noexcept { return GetCurrentThreadId(); }
const std::array<void*, 8> thread_api_table = {nullptr, nullptr, reinterpret_cast<void*>(&ThisThread)};
const void* const thread_api = thread_api_table.data();

struct TaskThreads {
  struct alignas(64) GameThread {
    std::array<uint8_t, 0x48> bytes = {};
  };
  std::vector<GameThread> objects;
  std::vector<void*> list;
  std::vector<std::thread> threads;

  explicit TaskThreads(uint32_t count) : objects(count), list(count) {
    for (uint32_t index = 0; index < count; ++index) {
      list[index] = objects[index].bytes.data();
      At<void*>(list[index], THREAD_MANAGER) = manager.data();
      At<HANDLE>(list[index], THREAD_EVENT) = CreateSemaphoreW(nullptr, 0, 0x7fffffff, nullptr);
    }
    std::atomic<uint32_t> ready = 0;
    for (void* thread : list) {
      threads.emplace_back([thread, &ready] {
        At<uint32_t>(thread, THREAD_ID) = GetCurrentThreadId();
        ++ready;
        reinterpret_cast<void(ATTILA64_GAME_CALL*)(void*) noexcept>(GAME_TASK_THREAD)(thread);
      });
    }
    while (ready.load() != count) {
      Sleep(1);
    }
    At<uint32_t>(manager.data(), MANAGER_THREADS) = count;
    At<void*>(manager.data(), MANAGER_THREAD_LIST) = list.data();
    At<const void*>(manager.data(), MANAGER_THREAD_API) = &thread_api;
  }
  ~TaskThreads() {
    for (void* thread : list) {
      std::atomic_ref(At<uint32_t>(thread, THREAD_STATE)).store(THREAD_STOPS);
      ReleaseSemaphore(At<HANDLE>(thread, THREAD_EVENT), 1, nullptr);
    }
    // A thread that was on its way to its wait has put its own state over ours.
    for (size_t index = 0; index < threads.size(); ++index) {
      while (WaitForSingleObject(threads[index].native_handle(), 1) == WAIT_TIMEOUT) {
        std::atomic_ref(At<uint32_t>(list[index], THREAD_STATE)).store(THREAD_STOPS);
        ReleaseSemaphore(At<HANDLE>(list[index], THREAD_EVENT), 1, nullptr);
      }
      threads[index].join();
      CloseHandle(At<HANDLE>(list[index], THREAD_EVENT));
    }
    At<uint32_t>(manager.data(), MANAGER_THREADS) = 0;
  }
};

// A run without a step for HANG_MS is a hang: a line with the queue as it stands, and the process ends.
void WatchForHangs() {
  std::thread([] {
    uint64_t last = 0;
    uint64_t since = GetTickCount64();
    for (;;) {
      Sleep(200);
      const uint64_t now = progress.load();
      if (now != last || !watched.load()) {
        last = now;
        since = GetTickCount64();
        continue;
      }
      if (GetTickCount64() - since < HANG_MS) continue;
      std::printf("FAIL: no step for %llu ms (step %llu, %u tasks queued, lock held by %lu)\n",
                  static_cast<unsigned long long>(HANG_MS), static_cast<unsigned long long>(now), Count(),
                  queue_holder.load());
      TerminateProcess(GetCurrentProcess(), 124);
    }
  }).detach();
}

struct ThreadCase {
  const char* name = "";
  uint32_t task_threads = 0;
  uint32_t groups = 0;
  bool draws = false;           // a second thread keeps the drawing's tasks coming
  bool on_task_thread = false;  // the step runs as a task, on one of the task threads
  uint32_t processors = 0;      // 0: all
  uint32_t busy_threads = 0;
};
void TestThreads(const ThreadCase& test, uint32_t seed) {
  Reset();
  DWORD_PTR process_mask = 0;
  DWORD_PTR system_mask = 0;
  GetProcessAffinityMask(GetCurrentProcess(), &process_mask, &system_mask);
  if (test.processors != 0) {
    DWORD_PTR mask = 0;
    for (DWORD_PTR rest = process_mask; rest != 0 && std::popcount(mask) < static_cast<int>(test.processors);
         rest &= rest - 1) {
      mask |= rest & (~rest + 1);
    }
    SetProcessAffinityMask(GetCurrentProcess(), mask);
  }
  const int64_t started = Now();
  uint32_t steps_wrong = 0;
  uint32_t drawings_wrong = 0;
  uint64_t task_thread_pieces = 0;
  foreign_in_wait.store(0);
  watched.store(true);
  // Before the task threads, so that it outlives them: they read a task's table once more behind its group's count.
  std::vector<Drawing> drawings(64);
  {
    TaskThreads pool(test.task_threads);
    std::atomic<bool> stop = false;
    std::vector<std::thread> beside;
    for (uint32_t busy = 0; busy < test.busy_threads; ++busy) {
      beside.emplace_back([&stop] {
        while (!stop.load(std::memory_order_relaxed)) {
          _mm_pause();
        }
      });
    }
    if (test.draws) {
      beside.emplace_back([&] {
        std::mt19937 random(seed + 1);
        while (!stop.load()) {
          Group group;
          const std::span batch(drawings.data(), random() % drawings.size());
          for (Drawing& task : batch) {
            // Only a task thread takes a task with the child byte: without one there is none.
            task.child = ((test.task_threads != 0 && random() % 8 == 0) ? 1 : 0);
            task.runs.store(0);
            task.work = ((random() % 16 == 0) ? static_cast<int64_t>(ticks_a_ms / 500) : 0);
          }
          Append(&group, drawing_table.data(), batch);
          WaitDrawing(&group, 1);
          for (const Drawing& task : batch) {
            drawings_wrong += ((task.runs.load() != 1) ? 1 : 0);
          }
        }
      });
    }
    std::mt19937 random(seed);
    const auto step = std::make_unique<Step>();
    const auto run_groups = [&](uint32_t groups) {
      for (uint32_t group = 0; group < groups; ++group) {
        const uint32_t items = 2 + (random() % 63);
        const uint32_t piece_items = 1 + (random() % ((items + 1) / 2));
        step->work = ((random() % 32 == 0) ? static_cast<int64_t>(ticks_a_ms / 300) : 0);
        step->nests = random() % 64 == 0;
        step->frame_mark = random();
        RunStep(step.get(), items, piece_items);
        for (uint32_t item = 0; item < Step::ITEMS_MOST; ++item) {
          if (item == items) break;
          steps_wrong += ((step->hits[item].exchange(0) != 1) ? 1 : 0);
        }
        progress.fetch_add(1);
      }
    };
    if (test.on_task_thread) {
      // As the game runs it, the next one appended when the one before has ended.
      step_task.child = 1;
      step_task.run = [&run_groups] { run_groups(16); };
      for (uint32_t batch = 0; batch < test.groups / 16; ++batch) {
        step_task.done.store(false);
        Append<StepTask>(nullptr, step_task_table.data(), {&step_task, 1});
        while (!step_task.done.load()) {
          _mm_pause();
        }
      }
    } else {
      run_groups(test.groups);
    }
    task_thread_pieces = step->on_task_threads.load();
    stop.store(true);
    for (std::thread& thread : beside) {
      thread.join();
    }
  }
  watched.store(false);
  SetProcessAffinityMask(GetCurrentProcess(), process_mask);
  std::printf("  threads: %s: %u groups in %.1f s, %llu pieces outside the step's wait, %u drawing tasks in it\n",
              test.name, test.groups, static_cast<double>(Now() - started) / ticks_a_ms / 1000.0,
              static_cast<unsigned long long>(task_thread_pieces), foreign_in_wait.load());
  Expect(steps_wrong == 0 && drawings_wrong == 0, "threads: every piece and every drawing task ran exactly once");
  Expect(foreign_in_wait.load() == 0, "threads: the step's wait runs the step's pieces alone");
  Expect(Head() == nullptr && Tail() == nullptr && Count() == 0 && Inside() == 0 && lock_faults.load() == 0
             && frames_wrong.load() == 0 && printed.load() == 0,
         "threads: the queue is empty and whole at the end");
  Expect(test.task_threads == 0 || test.groups < 1000 || task_thread_pieces != 0,
         "threads: the task threads run pieces too");
}

void WriteStandIns(bool with_game) {
  WriteJump(battle_step::QUEUE_LOCK, reinterpret_cast<void*>(&QueueLock));
  WriteJump(battle_step::QUEUE_UNLOCK, reinterpret_cast<void*>(&QueueUnlock));
  if (!with_game) {
    // The game's first five bytes (push rbp; push r15; push r14), which the row's check reads, undone, then the
    // stand-in.
    constexpr std::array<uint8_t, 5> UNDONE = {0x41, 0x5e, 0x41, 0x5f, 0x5d};
    auto* const entry = reinterpret_cast<uint8_t*>(hand_over::FETCH_ENTRY);
    std::ranges::copy(hand_over::FETCH_ENTRY_BYTES, entry);
    std::ranges::copy(UNDONE, entry + hand_over::FETCH_ENTRY_BYTES.size());
    WriteJump(hand_over::FETCH_ENTRY + hand_over::FETCH_ENTRY_BYTES.size() + UNDONE.size(),
              reinterpret_cast<void*>(&StandInFetch));
    return;
  }
  WriteJump(0x408f30, reinterpret_cast<void*>(&Print));     // printf
  WriteJump(0x408dc0, reinterpret_cast<void*>(&Post));      // sem_post
  WriteJump(0x40a140, reinterpret_cast<void*>(&Wait));      // sem_wait
  WriteJump(0x525f10, reinterpret_cast<void*>(&Allocate));  // the game's heap
  // A group's own lock: pthread_mutexattr_init, pthread_mutexattr_settype, pthread_mutex_init.
  for (const uintptr_t address : {uintptr_t{0x409bd0}, uintptr_t{0x40a1a0}, uintptr_t{0x4096c0}}) {
    WriteJump(address, reinterpret_cast<void*>(&Ignore));
  }
  auto* const table = reinterpret_cast<void**>(PIECE_TABLE);
  table[0] = reinterpret_cast<void*>(&RunPiece);
  table[1] = reinterpret_cast<void*>(&DonePiece);
  table[4] = reinterpret_cast<void*>(&FreePiece);
}

// The row's site, written as the plugin writes it, or the game's bytes put back.
void UseRow(const LoaderApi& api, bool on) {
  const Site& site = SITES[LABEL_STEP_PIECES_FETCH];
  std::memcpy(reinterpret_cast<void*>(uintptr_t{site.address}), site.window.data() + SITE_MARGIN, site.length);
  std::array<AppliedSite, SITES.size()> applied = {};
  if (on) {
    Expect(step_pieces::Install(api, api, false, applied) == REFUSAL_NONE, "the row's site is written");
  }
  Reset();
}

// --- The bench ---

void Bench(const LoaderApi& api) {
  constexpr uint32_t TASK_THREADS = 14;
  constexpr uint32_t ROUNDS = 200;
  struct Scene {
    const char* name;
    uint32_t drawings;
    double drawing_ms;
    uint32_t pieces;
    double piece_ms;
  };
  constexpr std::array<Scene, 4> SCENES = {{
      {"200 drawing tasks of 0.45 ms ahead, 40 pieces of 0.2 ms", 200, 0.45, 40, 0.2},
      {"200 drawing tasks of 0.45 ms ahead, 320 pieces of 0.03 ms", 200, 0.45, 320, 0.03},
      {"empty queue, 40 pieces of 0.2 ms", 0, 0.0, 40, 0.2},
      {"empty queue, 320 pieces of 0.03 ms", 0, 0.0, 320, 0.03},
  }};
  // The site's two states, written while no step runs.
  const Site& site = SITES[LABEL_STEP_PIECES_FETCH];
  std::array<std::array<uint8_t, 4>, 2> site_states = {};
  for (const bool on : {false, true}) {
    UseRow(api, on);
    std::memcpy(site_states[on ? 1 : 0].data(), reinterpret_cast<const void*>(uintptr_t{site.address}), site.length);
  }
  const auto ms = [](int64_t ticks) { return static_cast<double>(ticks) / ticks_a_ms; };
  const auto quantile = [](std::vector<double> values, double part) {
    std::ranges::sort(values);
    return values[static_cast<size_t>(part * static_cast<double>(values.size() - 1))];
  };
  {
    std::vector<Drawing> drawings(300);  // outlives the task threads, as in TestThreads
    TaskThreads pool(TASK_THREADS);
    const auto step = std::make_unique<Step>();
    for (const Scene& scene : SCENES) {
      std::array<std::vector<double>, 2> own;
      std::array<std::vector<double>, 2> whole;
      std::array<std::vector<double>, 2> drawn;  // the drawing's own end: what the game's main thread waits for
      for (uint32_t round = 0; round < 2 * ROUNDS; ++round) {
        const size_t arm = ((round / 2) + round) % 2;  // in the order 0 1 1 0
        std::memcpy(reinterpret_cast<void*>(uintptr_t{site.address}), site_states[arm].data(), site.length);
        Sleep(2);
        Group group;
        const std::span batch(drawings.data(), scene.drawings);
        for (Drawing& task : batch) {
          task.child = 0;
          task.work = static_cast<int64_t>(scene.drawing_ms * ticks_a_ms);
        }
        step->work = static_cast<int64_t>(scene.piece_ms * ticks_a_ms);
        const int64_t start = Now();
        if (!batch.empty()) {
          Append(&group, drawing_table.data(), batch);
        }
        const int64_t step_start = Now();
        RunStep(step.get(), scene.pieces, 1);
        const int64_t step_end = Now();
        WaitDrawing(&group, 0);
        own[arm].push_back(ms(step_end - step_start));
        whole[arm].push_back(ms(Now() - start));
        drawn[arm].push_back(batch.empty() ? 0.0 : ms(last_drawing_end.load() - start));
      }
      // The best tenth beside the middle: what the code needs, where the PC does other work too.
      std::printf("  bench: %s\n", scene.name);
      for (const size_t arm : {size_t{0}, size_t{1}}) {
        std::printf(
            "  bench:   %s: the step's loop %.3f ms (best tenth %.3f, mean %.3f, 95 %% %.3f), "
            "all tasks done after %.3f ms (best tenth %.3f), the drawing after %.3f ms\n",
            ((arm == 0) ? "the game" : "ours"), quantile(own[arm], 0.5), quantile(own[arm], 0.1),
            std::reduce(own[arm].begin(), own[arm].end()) / ROUNDS, quantile(own[arm], 0.95), quantile(whole[arm], 0.5),
            quantile(whole[arm], 0.1), quantile(drawn[arm], 0.5));
      }
    }
  }

  // The lock's time, on tasks another thread has just written: the call that moves, and the one that finds none left.
  time_locks = true;
  std::vector<double> moves;
  std::vector<double> searches;
  std::vector<std::unique_ptr<Drawing>> tasks;
  for (uint32_t index = 0; index < 340; ++index) {
    tasks.push_back(std::make_unique<Drawing>());
  }
  Group drawing;
  Group ours;
  const double empty_hold = [] {
    int64_t shortest = INT64_MAX;
    for (uint32_t round = 0; round < 1000; ++round) {
      const int64_t start = Now();
      shortest = std::min(shortest, Now() - start);
    }
    return static_cast<double>(shortest) / ticks_a_ms * 1000.0;
  }();
  for (uint32_t round = 0; round < 400; ++round) {
    std::thread([&] {
      Model model;
      for (uint32_t index = 0; index < tasks.size(); ++index) {
        Task& task = *tasks[index];
        task.parent = ((index < 300) ? &drawing : &ours);
        task.in_queue = 1;
        task.child = 0;
        model.push_back(&task);
      }
      ours.open.store(40);
      SetQueue(model);
    }).join();
    Reset();
    longest_hold = 0;
    Fetch(&ours);
    moves.push_back(ms(longest_hold) * 1000.0);
    for (uint32_t piece = 1; piece < 40; ++piece) {
      Fetch(&ours);
    }
    longest_hold = 0;
    ours.open.store(1);
    Fetch(&ours);
    searches.push_back(ms(longest_hold) * 1000.0);
  }
  std::printf(
      "  bench: lock held with 300 cold tasks: the move %.2f us (99 %% %.2f), "
      "the search that finds none %.2f us (99 %% %.2f); the clock's own %.2f us\n",
      quantile(moves, 0.5), quantile(moves, 0.99), quantile(searches, 0.5), quantile(searches, 0.99), empty_hold);
  // One piece runs for 50 ms on another thread: what the wait takes of the lock.
  held = 0;
  longest_hold = 0;
  const uint32_t locks_before = locks;
  const int64_t start = Now();
  uint64_t polls = 0;
  for (; Now() - start < static_cast<int64_t>(50.0 * ticks_a_ms); ++polls) {
    Fetch(&ours);
  }
  std::printf("  bench: a wait of 50 ms: %llu calls, %u locks, the lock held %.4f %% of the time, at most %.2f us\n",
              static_cast<unsigned long long>(polls), locks - locks_before, 100.0 * ms(held) / 50.0,
              ms(longest_hold) * 1000.0);
  time_locks = false;
  SetQueue({});
  Reset();
}

// --- The plugin DLL's own init and game start with the row's keys ---

// Variants: on; none (no key); key-0 (the value key 0); out (the install key 0); check (on, with the test key); changed
// (a byte of the wait's code changed before init); hooked (the fetch's entry); start (a byte changed between init and
// the game's start).
int TestDll(const LoaderApi& api, const wchar_t* dll_path, std::wstring_view variant) {
  std::array<wchar_t, MAX_PATH> exe = {};
  GetModuleFileNameW(nullptr, exe.data(), MAX_PATH);
  std::wstring ini_path(exe.data());
  ini_path = ini_path.substr(0, ini_path.rfind(L'\\')) + L"\\ReShade.ini";
  DeleteFileW(ini_path.c_str());
  const auto key = [&ini_path](const wchar_t* section, const wchar_t* name, const wchar_t* value) {
    WritePrivateProfileStringW(section, name, value, ini_path.c_str());
  };
  if (variant != L"none") key(INI_VALUES_SECTION, INI_STEP_PIECES_FIRST, ((variant == L"key-0") ? L"0" : L"1"));
  if (variant == L"out") key(INI_SECTION, ROW_INI_KEYS[ROW_STEP_PIECES_FIRST], L"0");
  if (variant == L"check") key(INI_SECTION, INI_STEP_PIECES_CHECK, L"1");
  const Site& site = SITES[LABEL_STEP_PIECES_FETCH];
  auto* const wait_code = reinterpret_cast<uint8_t*>(uintptr_t{STEP_PIECES_RANGES[0].lo});
  auto* const fetch_entry = reinterpret_cast<uint8_t*>(hand_over::FETCH_ENTRY);
  // 41 -> 49 in front of the fetch's second push: another valid instruction, and not the game's.
  if (variant == L"changed") wait_code[0] ^= 0x01;
  if (variant == L"hooked") fetch_entry[1] ^= 0x08;
  WriteTweakObjects();
  WriteLoaderGuards();
  const Plugin plugin = LoadPlugin(dll_path);
  if (plugin.init == nullptr) return failures + 1;
  log_lines.clear();
  constexpr uint32_t ROW = RowBit(ROW_STEP_PIECES_FIRST);
  const bool on = variant == L"on" || variant == L"check" || variant == L"start";
  const auto is_games = [&site] {
    return std::memcmp(reinterpret_cast<const void*>(uintptr_t{site.address}), site.window.data() + SITE_MARGIN,
                       site.length)
           == 0;
  };
  Expect(plugin.init(&api) == 0 && is_games() == !on,
         "DLL: init writes the site only with the key on and the code the game's");
  Expect(((plugin.block->rows_applied & ROW) != 0) == (variant != L"out")
             && ((plugin.block->rows_refused & ROW) != 0) == (variant == L"out")
             && Logged((variant == L"out") ? ", step pieces off" : ", step pieces on"),
         "DLL: the row is in, but with its install key 0");
  Expect(
      Logged("step pieces first: on (relay 0x") == on && Logged(", StepPiecesCheck)") == (variant == L"check")
          && Logged("site STEP_PIECES_FETCH 0x5dfbd7: applied (game's bytes kept)") == (!on && variant != L"out")
          && Logged("site STEP_PIECES_FETCH 0x5dfbd7: skipped (OFF)") == (variant == L"out")
          && Logged("step pieces first: off (StepPiecesFirst in [Attila64Plugin.Values])")
                 == (variant == L"key-0" || variant == L"none")
          && Logged("step pieces first: off (init: game code at 0x5df9a5 is not the game's, ranges 0x1)")
                 == (variant == L"changed")
          && Logged("step pieces first: off (init: another hook on the task fetch 0x6e88f0)") == (variant == L"hooked"),
      "DLL: init's lines");
  DeleteFileW(ini_path.c_str());
  if (variant == L"start") wait_code[0] ^= 0x01;
  plugin.game_started(&api);
  if (variant == L"start" || variant == L"changed") wait_code[0] ^= 0x01;
  if (variant == L"hooked") fetch_entry[1] ^= 0x08;
  const bool runs = on && variant != L"start";
  Expect(is_games() == !runs && ((plugin.block->rows_changed.load() & ROW) != 0) == (variant == L"start")
             && Logged("step pieces first: in, game code unchanged") == runs
             && Logged("off from the game's start on, the site's bytes put back") == (variant == L"start"),
         "DLL: the game's start leaves the row in, or puts the game's bytes back");
  // The steps behind it, with the drawing's tasks in front and no task thread: with the row in, the step's wait runs
  // its own pieces alone.
  uint32_t wrong = 0;
  const auto step = std::make_unique<Step>();
  std::vector<Drawing> drawings(40);
  for (uint32_t turn = 0; turn < 200; ++turn) {
    Group group;
    for (Drawing& task : drawings) {
      task.child = 0;
      task.runs.store(0);
    }
    Append(&group, drawing_table.data(), std::span(drawings));
    RunStep(step.get(), 40, 2);
    WaitDrawing(&group, 1);
    for (uint32_t item = 0; item < 40; ++item) {
      wrong += ((step->hits[item].exchange(0) != 1 || drawings[item].runs.load() != 1) ? 1 : 0);
    }
  }
  Expect(wrong == 0 && lock_faults.load() == 0 && Count() == 0 && Inside() == 0,
         "DLL: every piece and every drawing task ran once");
  Expect((foreign_in_wait.load() == 0) == runs
             && Logged("step pieces first: at work (20 pieces moved past 40 tasks, thread ") == runs
             && !Logged("damaged"),
         "DLL: with the row in, the wait runs the step's own pieces, and the row says so once");
  std::printf("%s: %d checks, %d failure(s)\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures);
  return failures;
}

}  // namespace
}  // namespace twattila::attila64_plugin::test

int wmain(int argc, wchar_t** argv) {
  using namespace twattila::attila64_plugin;
  using namespace twattila::attila64_plugin::test;

  std::setvbuf(stdout, nullptr, _IONBF, 0);
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
  AddVectoredExceptionHandler(1, &OnFault);
  if (!ReserveGame(PAGE_EXECUTE_READWRITE)) {
    std::printf("SKIPPED: the game's address range is taken (error %lu)\n", GetLastError());
    return EXIT_SKIPPED;
  }
  const bool with_game = argc > 1;
  if (with_game) {
    GameImage image;
    if (const int mapped = MapGameElf(argv[1], &image); mapped != 0) return mapped;
  }
  WriteStandIns(with_game);
  const LoaderApi api = MakeApi("", GAME_HI_MIN);
  step_pieces::log_api = &api;
  WatchForHangs();
  if (with_game) {
    WriteStepBed(api);
    if (argc > 4 && std::wstring_view(argv[2]) == L"dll") return TestDll(api, argv[3], argv[4]);
    if (argc > 2 && std::wstring_view(argv[2]) == L"-bench") {
      Bench(api);
      return failures;
    }
  }

  TestLists(50000);
  TestState();
  TestStaysOut();
  TestInstall(with_game);
  if (with_game) {
    const uint32_t groups = ((argc > 2) ? static_cast<uint32_t>(_wtoi(argv[2])) : 1000000);
    const uint32_t processors = std::thread::hardware_concurrency();
    UseRow(api, true);
    const std::array<ThreadCase, 7> cases = {{
        {.name = "14 task threads, the queue kept filled", .task_threads = 14, .groups = groups, .draws = true},
        {.name = "14 task threads, no other task", .task_threads = 14, .groups = groups / 5},
        {.name = "14 task threads, the step on one of them",
         .task_threads = 14,
         .groups = groups / 5,
         .draws = true,
         .on_task_thread = true},
        {.name = "1 task thread", .task_threads = 1, .groups = groups / 5, .draws = true},
        {.name = "no task thread", .task_threads = 0, .groups = groups / 5, .draws = true},
        {.name = "14 task threads on 2 processors",
         .task_threads = 14,
         .groups = groups / 100,
         .draws = true,
         .processors = 2},
        {.name = "14 task threads beside a busy thread a processor",
         .task_threads = 14,
         .groups = groups / 100,
         .draws = true,
         .busy_threads = processors},
    }};
    for (size_t index = 0; index < cases.size(); ++index) {
      TestThreads(cases[index], 1222 + static_cast<uint32_t>(2 * index));
    }
  }
  std::printf("%s: %d checks, %d failure(s)%s\n", ((failures == 0) ? "PASS" : "FAIL"), checks, failures,
              (with_game ? "" : ", without the game's file"));
  return ((with_game || failures != 0) ? failures : EXIT_SKIPPED);
}
