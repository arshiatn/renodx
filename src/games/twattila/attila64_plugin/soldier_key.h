/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// The soldiers' key table (plugin_block.h ROW_SOLDIER_ID) for both of its sides, one source in C++ and HLSL (4.0 and
// up): the hash of a drawn instance's world rows, a slot's layout and the look-up. The plugin writes the table on the
// game's threads; the add-on uploads it as it is, and its shaders look a drawn instance's rows up in it.
//
// The hash is MurmurHash3_x86_128 (Austin Appleby, public domain: github.com/aappleby/smhasher, MurmurHash3.cpp) of
// exactly 48 bytes with seed 0: 12 floats are its three whole blocks, so it has no tail, and it needs 32-bit
// multiplies only [OURS: no SDK hashes world rows; a published 128-bit hash a 4.0 shader can run]. 48 of its 128 bits
// are the key [OURS: two words of a 16-byte slot; about 5e-7 wrong matches a frame at 16,700 keys].

#ifndef TWATTILA_ATTILA64_PLUGIN_SOLDIER_KEY_H_
#define TWATTILA_ATTILA64_PLUGIN_SOLDIER_KEY_H_

#ifdef __cplusplus
#include <cstdint>
#define SOLDIER_KEY_FUNCTION constexpr
#define SOLDIER_KEY_CONSTANT inline constexpr uint32_t
#define SOLDIER_KEY_UNROLL
#define SOLDIER_KEY_TABLE const SoldierKeySlot*
namespace twattila::attila64_plugin {
#else
#define uint32_t uint
#define SOLDIER_KEY_FUNCTION
#define SOLDIER_KEY_CONSTANT static const uint
#define SOLDIER_KEY_UNROLL [unroll]
#define SOLDIER_KEY_TABLE StructuredBuffer<SoldierKeySlot>
#endif

// Slots looked at for one key, on both sides: the k-th is k * (k + 1) / 2 behind the first [OURS: triangular numbers
// reach every slot of a table whose size is a power of two and cluster less than the next slot each time].
SOLDIER_KEY_CONSTANT SOLDIER_KEY_PROBES = 16u;
// `who`: the soldier's index + 1 in the low bits, the part above them [OURS: one word for both, so a slot is 16 bytes].
SOLDIER_KEY_CONSTANT SOLDIER_INDEX_BITS = 20u;
// The third word of a sprite's key, whose first two are its place's x and z: no world row holds it (a quiet NaN).
SOLDIER_KEY_CONSTANT SOLDIER_SPRITE_WORD = 0x7fd0501du;

struct SoldierKey {
  uint32_t low;
  uint32_t high;  // 16 bits
};

// One slot of the table, 16 bytes. It belongs to the frame named twice: by the low 16 bits of its number (never 0, so a
// slot nothing was written to is empty) beside the key, where the slot is taken, and by the whole number beside `who`.
// A slot of another frame is empty; one taken but not filled yet, or of a frame 65,536 before, fails the second test
// [OURS: the tables are never cleared, and a writer owns a slot by one compare and swap of its first 8 bytes].
struct SoldierKeySlot {
  uint32_t key_low;
  uint32_t key_high_frame;  // the key's high 16 bits, the frame's low 16 above them
  uint32_t who;
  uint32_t frame;
};

// A row float's bits as both sides hash them: -0 and denormals as +0 (a shader may read a denormal as either).
SOLDIER_KEY_FUNCTION uint32_t SoldierKeyWord(uint32_t bits) {
  return (((bits & 0x7f800000u) != 0u) ? bits : 0u);
}

SOLDIER_KEY_FUNCTION uint32_t SoldierKeyRotate(uint32_t value, uint32_t bits) {
  return (value << bits) | (value >> (32u - bits));
}

// The hash's finalizer (its fmix32).
SOLDIER_KEY_FUNCTION uint32_t SoldierKeyMix(uint32_t value) {
  value = (value ^ (value >> 16u)) * 0x85ebca6bu;
  value = (value ^ (value >> 13u)) * 0xc2b2ae35u;
  return value ^ (value >> 16u);
}

// The key of 12 words, each a SoldierKeyWord: an instance's three world rows as drawn (x, y, z, translation each); or a
// sprite's place.x, place.z, SOLDIER_SPRITE_WORD and zeros.
SOLDIER_KEY_FUNCTION SoldierKey SoldierKeyOf(uint32_t words[12]) {
  uint32_t h1 = 0u;
  uint32_t h2 = 0u;
  uint32_t h3 = 0u;
  uint32_t h4 = 0u;
  SOLDIER_KEY_UNROLL for (uint32_t first = 0u; first < 12u; first += 4u) {
    h1 ^= SoldierKeyRotate(words[first] * 0x239b961bu, 15u) * 0xab0e9789u;
    h1 = ((SoldierKeyRotate(h1, 19u) + h2) * 5u) + 0x561ccd1bu;
    h2 ^= SoldierKeyRotate(words[first + 1u] * 0xab0e9789u, 16u) * 0x38b34ae5u;
    h2 = ((SoldierKeyRotate(h2, 17u) + h3) * 5u) + 0x0bcaa747u;
    h3 ^= SoldierKeyRotate(words[first + 2u] * 0x38b34ae5u, 17u) * 0xa1e38b93u;
    h3 = ((SoldierKeyRotate(h3, 15u) + h4) * 5u) + 0x96cd1c35u;
    h4 ^= SoldierKeyRotate(words[first + 3u] * 0xa1e38b93u, 18u) * 0x239b961bu;
    h4 = ((SoldierKeyRotate(h4, 13u) + h1) * 5u) + 0x32ac3b17u;
  }
  h1 ^= 48u;  // the length
  h2 ^= 48u;
  h3 ^= 48u;
  h4 ^= 48u;
  h1 += h2 + h3 + h4;
  h2 += h1;
  h3 += h1;
  h4 += h1;
  h1 = SoldierKeyMix(h1);
  h2 = SoldierKeyMix(h2);
  h3 = SoldierKeyMix(h3);
  h4 = SoldierKeyMix(h4);
  h1 += h2 + h3 + h4;
  h2 += h1;
  SoldierKey key;
  key.low = h1;
  key.high = h2 & 0xffffu;
  return key;
}

// A slot's second word for `key` in `frame`.
SOLDIER_KEY_FUNCTION uint32_t SoldierKeyHighFrame(SoldierKey key, uint32_t frame) {
  return key.high | (frame << 16u);
}

// The `who` of `key` in `frame`'s table of `key_slots` slots (a power of two), 0: none.
SOLDIER_KEY_FUNCTION uint32_t SoldierFind(SOLDIER_KEY_TABLE keys, uint32_t key_slots, uint32_t frame, SoldierKey key) {
  uint32_t who = 0u;
  uint32_t place = key.low;
  for (uint32_t probe = 0u; probe < SOLDIER_KEY_PROBES; ++probe) {
    place = (place + probe) & (key_slots - 1u);
    const SoldierKeySlot slot = keys[place];
    if (((slot.key_high_frame ^ (frame << 16u)) >> 16u) != 0u) break;
    if (slot.key_low == key.low && slot.key_high_frame == SoldierKeyHighFrame(key, frame)) {
      who = ((slot.frame == frame) ? slot.who : 0u);
      break;
    }
  }
  return who;
}

#ifdef __cplusplus
static_assert(sizeof(SoldierKeySlot) == 16);
}  // namespace twattila::attila64_plugin
#else
#undef uint32_t
#endif
#undef SOLDIER_KEY_FUNCTION
#undef SOLDIER_KEY_CONSTANT
#undef SOLDIER_KEY_UNROLL
#undef SOLDIER_KEY_TABLE

#endif  // TWATTILA_ATTILA64_PLUGIN_SOLDIER_KEY_H_
