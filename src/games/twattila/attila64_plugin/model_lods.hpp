/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cfloat>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <shared_mutex>
#include <type_traits>

#include "plugin_block.h"

// A model's LOD distances x a scale, for the grass and campaign tree rows: the game picks such an instance's LOD by
// comparing its distance squared with each LOD entry of its model, so the hooks write the entries themselves. Per model
// the game's values are kept beside the written ones; a value that is not the last one written is the game's (its setup
// again, or another model at the same address). The 32-bit add-on's ScaleModelLods (graphics_hooks.hpp) with its
// locking order: the thread's own cache, the shared lock, the exclusive lock. No allocation; nothing here throws.
namespace twattila::attila64_plugin::model_lods {

// Who draws a model, each with a scale of its own. A model drawn by several classes takes the larger of their scales
// (ours, pkgb M03: two scales written into one model would fight; the larger errs to more detail). The game registers
// a model by its file name alone, so one file in a grass list and in a building list is one model (census pkgbc D3).
enum ModelClass : uint32_t {
  CLASS_GRASS,          // the grass cell loop's draws
  CLASS_OBJECT,         // every other caller of the grass draw: buildings, props, terrain decals, campaign callers
  CLASS_CAMPAIGN_TREE,  // the campaign map's tree draw
  CLASS_COUNT
};
using ClassScales = std::array<float, CLASS_COUNT>;
// Second-class joins since start, for the LOD caller trace's line: a model counts once a second class reaches it while
// its values hold, and again after the game sets it up again.
static std::atomic<uint32_t> second_class_joins = 0;

// A scene node's models, a model's LOD entries (pointers), and an entry's fields, as the game's code reads them.
inline constexpr size_t NODE_MODEL_COUNT = 0x34;
inline constexpr size_t NODE_MODELS = 0x38;
inline constexpr size_t MODEL_LOD_COUNT = 0x44;
inline constexpr size_t MODEL_LODS = 0x48;
inline constexpr size_t LOD_DISTANCE_SQUARED = 0x50;  // a float
inline constexpr size_t LOD_ENABLED = 0x5c;           // a byte
// A model's entries past these keep the game's distances, as on 32-bit.
inline constexpr uint32_t MAX_MODEL_LODS = 8;

struct Model {
  uintptr_t model = 0;                                // its address; 0: a free slot
  uint32_t count = 0;
  uint32_t classes = 0;                               // a bit (1 << ModelClass) per class since its values were set
  std::array<uint32_t, MAX_MODEL_LODS> game = {};     // the game's distances squared, as bits
  std::array<uint32_t, MAX_MODEL_LODS> written = {};  // the scaled ones written over them
};

// The table: 65536 models in 64 stripes by the model address's hash, open addressing inside a stripe. Slots are
// claimed and never freed. 5 MiB of zero pages (5243392 bytes), touched only where models are scaled.
inline constexpr size_t STRIPE_BITS = 6;
inline constexpr size_t STRIPE_MODEL_BITS = 10;
inline constexpr size_t STRIPES = size_t{1} << STRIPE_BITS;
inline constexpr size_t STRIPE_MODELS = size_t{1} << STRIPE_MODEL_BITS;
struct Stripe {
  std::shared_mutex mutex;
  std::array<Model, STRIPE_MODELS> models = {};
};
static std::array<Stripe, STRIPES> table;
static_assert(sizeof(Model) == 80 && sizeof(Stripe) == sizeof(std::shared_mutex) + (STRIPE_MODELS * sizeof(Model)));
static_assert(sizeof(table) == 5243392, "the table's bytes, as its comment says");
// The plugin is never unloaded and nothing may run at process exit.
static_assert(std::is_trivially_destructible_v<Stripe>);

// The models this thread scaled last, by address (direct-mapped): the grass cells draw their instances model after
// model in turn, on several threads. An entry holds what was written; a model whose distances all still hold it at
// the same scale needs nothing and no lock. 512 entries as on 32-bit (twice the grass models, the trees beside them).
struct CachedModel {
  const uint8_t* model = nullptr;
  float scale = 0.f;  // the larger scale of `classes`, as written
  uint32_t count = 0;
  uint32_t classes = 0;
  std::array<uint32_t, MAX_MODEL_LODS> written = {};
  bool stripe_full = false;  // the model found its stripe full: it keeps the game's distances for good
};
inline constexpr uint32_t CACHED_MODEL_BITS = 9;
static thread_local std::array<CachedModel, size_t{1} << CACHED_MODEL_BITS> cached_models;

// The node's model `index`, as the game's draws take it; nullptr: none at `index`.
static const uint8_t* NodeModel(const uint8_t* node, uint32_t index) noexcept {
  uint32_t model_count = 0;
  std::memcpy(&model_count, node + NODE_MODEL_COUNT, sizeof(model_count));
  if (index >= model_count) return nullptr;
  const uint8_t* const* models = nullptr;
  std::memcpy(&models, node + NODE_MODELS, sizeof(models));
  return models[index];
}

// The node's model `index`, drawn by `model_class`: its LOD distances (squared) x the larger scale (squared) of the
// classes that drew it since its values were set. Returns the model; nullptr: none at `index`. A model that finds its
// stripe full keeps the game's distances and leaves NOTICE_MODEL_TABLE_FULL.
static const uint8_t* Scale(const uint8_t* node, uint32_t index, ModelClass model_class, const ClassScales& class_scales,
                            std::atomic<uint32_t>* notices) noexcept {
  const uint8_t* model = NodeModel(node, index);
  if (model == nullptr) return nullptr;
  const uint32_t class_bit = 1u << model_class;
  const auto key = reinterpret_cast<uintptr_t>(model);
  const uint32_t hash = static_cast<uint32_t>(key >> 4) * 0x9E3779B1u;
  CachedModel& cached = cached_models[hash >> (32 - CACHED_MODEL_BITS)];
  if (cached.model == model && cached.stripe_full) return model;
  uint32_t count = 0;
  std::memcpy(&count, model + MODEL_LOD_COUNT, sizeof(count));
  count = std::min(count, MAX_MODEL_LODS);
  uint8_t* const* lods = nullptr;
  std::memcpy(&lods, model + MODEL_LODS, sizeof(lods));

  const auto holds = [&](const std::array<uint32_t, MAX_MODEL_LODS>& written) {
    for (uint32_t lod = 0; lod < count; ++lod) {
      if (std::memcmp(lods[lod] + LOD_DISTANCE_SQUARED, &written[lod], sizeof(uint32_t)) != 0) return false;
    }
    return true;
  };
  const auto larger_scale = [&](uint32_t classes) {
    float scale = 0.f;
    for (uint32_t each = 0; each < CLASS_COUNT; ++each) {
      if ((classes & (1u << each)) != 0) {
        scale = std::max(scale, class_scales[each]);
      }
    }
    return scale;
  };
  // Another class's write shows as a failed holds(), as any other change does.
  if (cached.model == model && (cached.classes & class_bit) != 0 && cached.count == count
      && cached.scale == larger_scale(cached.classes) && holds(cached.written)) {
    return model;
  }

  // An infinite distance stays infinite and a NaN is kept; x 1 is the game's bits.
  const auto scaled = [](uint32_t game_bits, float scale) {
    const auto game = std::bit_cast<float>(game_bits);
    return ((game < FLT_MAX) ? std::bit_cast<uint32_t>(std::min(game * scale, FLT_MAX)) : game_bits);
  };
  Stripe& stripe = table[hash >> (32 - STRIPE_BITS)];
  // The model's slot, else the first free one on its probe path; nullptr: the stripe is full of other models.
  const auto find_slot = [&]() -> Model* {
    for (size_t probe = 0; probe < STRIPE_MODELS; ++probe) {
      Model& slot = stripe.models[((hash >> 16) + probe) & (STRIPE_MODELS - 1)];
      if (slot.model == key || slot.model == 0) return &slot;
    }
    return nullptr;
  };
  // A full stripe stays full (slots are never freed): the thread's cache remembers it, so the model's later calls on
  // this thread end at the cache, without the lock and the probe run.
  const auto leave_notice = [&] {
    if ((notices->load(std::memory_order_relaxed) & NOTICE_MODEL_TABLE_FULL) == 0) {
      notices->fetch_or(NOTICE_MODEL_TABLE_FULL, std::memory_order_relaxed);
    }
    cached = {.model = model, .stripe_full = true};
  };
  // Most misses find the model as another thread (or this one before its cache entry was replaced) left it: nothing
  // to write, under the shared lock. A model that finds its stripe full ends here too, without the exclusive lock.
  {
    const std::shared_lock lock(stripe.mutex);
    const Model* found = find_slot();
    if (found == nullptr) {
      leave_notice();
      return model;
    }
    bool settled = (found->model == key && found->count == count && (found->classes & class_bit) != 0
                    && holds(found->written));
    const float scale = larger_scale(found->classes);
    for (uint32_t lod = 0; settled && lod < count; ++lod) {
      settled = (found->written[lod] == scaled(found->game[lod], scale));
    }
    if (settled) {
      cached = {.model = model, .scale = scale, .count = count, .classes = found->classes, .written = found->written};
      return model;
    }
  }
  // The slot read, the distances written and the slot updated under one exclusive lock: as separate steps, two threads
  // scaling one model at once could take each other's written value for the game's and scale the model twice.
  const std::scoped_lock lock(stripe.mutex);
  Model* slot = find_slot();
  if (slot == nullptr) {
    leave_notice();
    return model;
  }
  const bool every_value_is_the_games = (slot->model != key || slot->count != count);
  std::array<uint32_t, MAX_MODEL_LODS> found_bits = {};
  bool values_set_again = every_value_is_the_games;
  for (uint32_t lod = 0; lod < count; ++lod) {
    std::memcpy(&found_bits[lod], lods[lod] + LOD_DISTANCE_SQUARED, sizeof(uint32_t));
    if (every_value_is_the_games || found_bits[lod] != slot->written[lod]) {
      slot->game[lod] = found_bits[lod];
      values_set_again = true;
    }
  }
  // Values the game set again start with the caller's class alone: the classes before drew the old setup.
  const uint32_t classes = (values_set_again ? class_bit : (slot->classes | class_bit));
  if (std::popcount(slot->classes) == 1 && std::popcount(classes) > 1) {
    second_class_joins.fetch_add(1, std::memory_order_relaxed);
  }
  slot->model = key;
  slot->count = count;
  slot->classes = classes;
  const float scale = larger_scale(classes);
  for (uint32_t lod = 0; lod < count; ++lod) {
    slot->written[lod] = scaled(slot->game[lod], scale);
    if (slot->written[lod] != found_bits[lod]) {
      std::memcpy(lods[lod] + LOD_DISTANCE_SQUARED, &slot->written[lod], sizeof(uint32_t));
    }
  }
  cached = {.model = model, .scale = scale, .count = count, .classes = classes, .written = slot->written};
  return model;
}

}  // namespace twattila::attila64_plugin::model_lods
