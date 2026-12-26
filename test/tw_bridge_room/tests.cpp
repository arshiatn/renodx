/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// What the helper has no room for, told to the add-on through the bridge's block: main.cpp's own lines (lines.py) on one thread, ReadRoom
// on another. Bars: every entry once, in order, none torn; never more than RT_REFUSED unread; no entry of a trace up to the frame read
// (rt_room_frame) comes later; a new block between. Each planted fault must fail one of them.
// tests.exe [entries, default 2000000]
#include <windows.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <iterator>
#include <memory>
#include <random>
#include <ranges>
#include <thread>
#include <vector>

#include "src/games/twattila/dlaa_bridge.hpp"

#include "publish_room.h"

namespace bridge = twattila::dlaa_bridge;

extern "C" __declspec(dllexport) const char* const NAME = "Bridge room test";  // src/utils/settings.hpp's

namespace {

struct Told {
  uint32_t frame = 0;
  bool traced = false;
  bool no_structures = false;
  uint32_t back = 0;
  std::array<uint32_t, 3> left = {};
  std::array<uint32_t, 2> run = {};
  std::array<uint32_t, 3> coming = {};
  std::vector<bridge::RtRefused> refused;
};

struct Result {
  uint64_t read = 0;
  uint64_t wrong = 0;    // torn, twice, left out or out of order
  uint64_t late = 0;     // of a trace whose answer was all told
  uint64_t over = 0;     // more than RT_REFUSED at once
  uint64_t numbers = 0;  // the room's numbers of an older trace than the frame says
  uint64_t materials = 0;  // traces whose word for the hits' materials the add-on does not read
};

// The key says which entry it is, the frame and `stands` follow from it.
bridge::RtRefused Entry(uint64_t number, uint32_t frame) { return {.key = number * 0x9E3779B97F4A7C15ull, .frame = frame, .stands = static_cast<uint32_t>(number & 1)}; }

// `count` from `first_count` on: the count's wrap is passed. `stops`: the reader reads in every stop between two stores, on one thread.
Result Run(const auto& publish, uint64_t entries, uint32_t first_count, bool stops) {
  auto shared = std::make_unique<bridge::Shared>();
  shared->rt_refused_read = first_count;
  shared->rt_room = first_count << bridge::RT_ROOM_REFUSED_SHIFT;
  bridge::bridge.shared = shared.get();
  std::deque<bridge::RtRefused> waiting;
  uint32_t written = first_count;
  Result result;
  uint32_t told_frame = 0;
  std::vector<uint32_t> frames;  // each entry's own; written before it is published
  frames.reserve(entries + 1024);
  std::atomic<uint64_t> made = 0;
  std::atomic_bool ended = false;
  const auto read = [&] {
    bridge::RoomAnswer answer;
    if (!bridge::ReadRoom(&answer)) std::exit(2);
    result.over += answer.refused.size() > bridge::RT_REFUSED ? 1 : 0;
    for (const bridge::RtRefused& entry : answer.refused) {
      const uint64_t known = made.load(std::memory_order_acquire);
      const bridge::RtRefused wanted = (result.read < known ? Entry(result.read, frames[result.read]) : bridge::RtRefused{});
      result.wrong += (result.read < known && entry.key == wanted.key && entry.frame == wanted.frame && entry.stands == wanted.stands) ? 0 : 1;
      result.late += static_cast<int32_t>(entry.frame - told_frame) <= 0 ? 1 : 0;
      ++result.read;
    }
    // Told with the frame, never before it: at least as new.
    result.numbers += static_cast<int32_t>(answer.left[0] - answer.frame) < 0 ? 1 : 0;
    told_frame = answer.frame;
  };
  std::thread reader;
  if (!stops) {
    reader = std::thread([&] {
      std::mt19937 random(2);
      while (!ended.load(std::memory_order_acquire)) {
        read();
        if (random() % 64 == 0) std::this_thread::sleep_for(std::chrono::microseconds(random() % 300));
      }
    });
  }
  std::mt19937 random(1);
  const auto between = [&] {
    if (stops) {
      read();
    } else if (random() % 256 == 0) {
      std::this_thread::yield();
    }
  };
  const auto from = std::make_unique<bridge::Shared>();
  from->rt_request = 1;
  uint32_t frame = 0;
  constexpr auto NO_MATERIALS = [](uint32_t trace) { return (trace / 3) % 2 != 0; };
  const auto one = [&](uint32_t count) {
    ++frame;
    from->rt_frame = frame;
    Told told = {.frame = frame, .traced = true, .back = frame, .left = {frame, frame, frame}};
    for (uint32_t index = 0; index < count; ++index) {
      frames.push_back(frame);
      told.refused.push_back(Entry(frames.size() - 1, frame));
    }
    made.store(frames.size(), std::memory_order_release);
    publish([&] { return std::move(told); }, between, shared.get(), *from, bridge::VERSION, waiting, written, NO_MATERIALS(frame));
    result.materials += (bridge::RefusesHitMaterials() == NO_MATERIALS(frame)) ? 0 : 1;
    if (std::atomic_ref(shared->rt_trace_frame).load() != frame) ++result.numbers;
  };
  while (frames.size() < entries) one(random() % 4 == 0 ? static_cast<uint32_t>(random() % 1025) : static_cast<uint32_t>(random() % 8));
  // What still waits goes out with the next traces.
  const uint64_t end = GetTickCount64() + 60'000;
  while (!waiting.empty() && GetTickCount64() < end) {
    one(0);
    if (!stops) std::this_thread::yield();
  }
  ended.store(true, std::memory_order_release);
  if (reader.joinable()) reader.join();
  read();
  result.wrong += result.read == frames.size() ? 0 : 1;
  bridge::bridge.shared = nullptr;
  return result;
}

bool Good(const Result& result) { return result.wrong == 0 && result.late == 0 && result.over == 0 && result.numbers == 0 && result.materials == 0; }

}  // namespace

int main(int argc, char** argv) {
  const uint64_t entries = (argc > 1 ? std::strtoull(argv[1], nullptr, 10) : 2'000'000ull);
  int failures = 0;
  const auto tell = [&](const char* what, const Result& result, bool pass) {
    std::printf("ROOM %s %s: %llu entries read, %llu wrong, %llu late, %llu times over %u, %llu old numbers, %llu wrong words for the materials\n", pass ? "PASS" : "FAIL", what, result.read, result.wrong, result.late, result.over,
                bridge::RT_REFUSED, result.numbers, result.materials);
    failures += pass ? 0 : 1;
  };
  const auto whole = [](auto&&... all) { Publish(all...); };
  constexpr uint32_t NEAR_WRAP = bridge::RT_ROOM_COUNT - 1000;
  // Every run has a block of its own: the second one's is the new block.
  for (const bool stops : {true, false}) {
    for (const uint32_t first : {0u, NEAR_WRAP}) {
      const Result result = Run(whole, entries / 4, first, stops);
      tell(stops ? (first == 0 ? "read in every stop" : "read in every stop, over the count's end") : (first == 0 ? "two threads" : "two threads, over the count's end"), result, Good(result));
    }
  }
  const auto fault = [&](const char* what, const auto& publish) {
    const Result result = Run(publish, entries / 40, 0, true);
    tell(what, result, !Good(result));
  };
  fault("fault 3, counted before it is written: caught", [](auto&&... all) { PublishCounted(all...); });
  fault("fault 9, the trace's own frame while entries wait: caught", [](auto&&... all) { PublishOwnFrame(all...); });
  fault("fault 16, more than there is room for: caught", [](auto&&... all) { PublishOver(all...); });
  fault("fault, no word for the hits' materials: caught", [](auto&&... all) { PublishSilent(all...); });
  std::printf("%s (%d failures)\n", failures == 0 ? "PASS" : "FAIL", failures);
  return failures == 0 ? 0 : 1;
}
