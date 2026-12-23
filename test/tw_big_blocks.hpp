/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * new and delete for a test program that makes and frees whole 4K pictures all the time: a big block that was freed is given out
 * again. Back to Windows and new from it, each of its pages faults in again as zeros: a third of tw_nrd_front's processor time, and
 * several tests side by side wait for each other in there.
 * One source file of a program includes it (it defines the program's operator new).
 */

#pragma once

#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <new>
#include <vector>

namespace tw_test::big_blocks {

constexpr size_t BIG = 1u << 20;
constexpr size_t ROOM = 1ull << 29;  // of freed ones, the longest kept go beyond

struct alignas(16) Head {
  size_t size;
};

// Never destroyed: other objects free their memory after it would be.
struct Kept {
  std::mutex mutex;
  Head** heads = static_cast<Head**>(std::malloc(MOST * sizeof(Head*)));
  size_t count = 0;
  size_t bytes = 0;
  static constexpr size_t MOST = 256;

  Head* Take(size_t size) {
    const std::lock_guard lock(mutex);
    for (size_t index = count; index-- > 0;) {
      if (heads[index]->size != size) continue;
      Head* const found = heads[index];
      Drop(index);
      return found;
    }
    return nullptr;
  }
  void Give(Head* head) {
    const std::lock_guard lock(mutex);
    while (count != 0 && (count == MOST || bytes + head->size > ROOM)) {
      Head* const oldest = heads[0];
      Drop(0);
      std::free(oldest);
    }
    heads[count++] = head;
    bytes += head->size;
  }

 private:
  void Drop(size_t index) {
    bytes -= heads[index]->size;
    --count;
    for (; index < count; ++index) heads[index] = heads[index + 1];
  }
};

inline Kept& Blocks() {
  alignas(Kept) static unsigned char place[sizeof(Kept)];
  static Kept* const kept = new (place) Kept;
  return *kept;
}

}  // namespace tw_test::big_blocks

void* operator new(size_t size) {
  using namespace tw_test::big_blocks;
  Head* head = (size >= BIG) ? Blocks().Take(size) : nullptr;
  if (head == nullptr) head = static_cast<Head*>(std::malloc(sizeof(Head) + size));
  if (head == nullptr) throw std::bad_alloc();
  head->size = size;
  return head + 1;
}
void operator delete(void* block) noexcept {
  using namespace tw_test::big_blocks;
  if (block == nullptr) return;
  Head* const head = static_cast<Head*>(block) - 1;
  if (head->size >= BIG) {
    Blocks().Give(head);
  } else {
    std::free(head);
  }
}
void operator delete(void* block, size_t) noexcept { operator delete(block); }
