/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <span>

#include "battle_step.hpp"
#include "loader_api.h"
#include "plugin_block.h"
#include "sites.h"
#include "trampoline.hpp"

// The plugin's checks on the game in memory and its writes there: each site's bytes and neighbours, the foreign
// table, the patch or the mid-function stub through the loader, a patch's way back, and the re-check of what was
// written (the game build's check and the loader's hook are in main.cpp's init). Everything is read at the game's
// fixed addresses; game code is written only through the loader, and a mid-function stub or a hand-made one goes into
// code memory the loader hands out. A data site's value (the game's own writable data, not code) is stored
// directly.
namespace twattila::attila64_plugin {

enum Refusal : uint8_t {
  REFUSAL_NONE,
  REFUSAL_DIFFERS,       // the site's own bytes are not the game's
  REFUSAL_NEIGHBOUR,     // someone patched within SITE_MARGIN of it
  REFUSAL_FOREIGN,       // the foreign table names code there
  REFUSAL_NO_MEMORY,     // the loader had no code memory near the game left
  REFUSAL_WRITE_FAILED,  // the loader refused: a hook whose bytes changed under us, or a patch
  REFUSAL_OFF,           // its row's install key is 0
  REFUSAL_ROW,           // its row is out (a row of one group: another of its sites was refused; or a rule of the
                         // row's own)
  REFUSAL_HELD,          // game code its group stands on (sites.h HELD_RANGES) is not the game's
  REFUSAL_GROUP,         // another site of its group was refused: a group goes in whole or not at all
  REFUSAL_COUNT
};
inline constexpr std::array<const char*, REFUSAL_COUNT> REFUSAL_WORDS = {
    "", "DIFFERS", "NEIGHBOUR", "FOREIGN", "NO_MEMORY", "WRITE_FAILED", "OFF", "ROW", "HELD", "GROUP"};

struct SiteCheck {
  Refusal refusal = REFUSAL_NONE;
  uint8_t owner = OWNER_COUNT;  // the ForeignOwner of a FOREIGN refusal
};

// The loader's entry hook copies the first bytes into 32 bytes near the game, the jump back right after them and its
// way in at +16: lengths 12..15 would overlap that (a sites.h row of that length needs the plugin's own trampoline).
// A patch is one instruction's immediate, or whole instructions rewritten in place (sites.h CODE_PATCHES). A
// mid-function site holds the plugin's own jump, a hand-made stub's site too.
// A call site holds a call through a pointer slot, a jmp short and one to three int16 words, or (a call-only form)
// the call alone (game_code.hpp). A slot call site holds a call through the pointer in its own last 8 bytes and a
// jmp short over it (list_sort.hpp).
// A check site is only compared, so its window bounds it. A data site is one 32-bit value.
// SITES is indexed by label (main.cpp's applied sites too).
// A page of code memory. WriteNearCode puts the first page's access back over the whole block it wrote, which is right
// only while a block spans at most two pages: no block is bigger than a page (asserted where each block is sized).
inline constexpr size_t PAGE_BYTES = 0x1000;
static_assert([] {
  for (size_t index = 0; index < SITES.size(); ++index) {
    if (SITES[index].label != index) return false;
  }
  return true;
}());
inline constexpr uint8_t PATCH_SITE_LONGEST = 14;
inline constexpr uint8_t MID_SITE_LONGEST = 15;
inline constexpr uint8_t CHECK_SITE_LONGEST = 15;
inline constexpr auto SLOT_CALL_SITE_LENGTH = static_cast<uint8_t>(SITE_MAX_LENGTH);
inline constexpr uint8_t RAW_STUB_SITE_LONGEST = 13;
inline constexpr uint8_t CALL_SITE_SHORTEST = 6;
inline constexpr uint8_t CALL_SITE_LONGEST = 16;
inline constexpr uint8_t DATA_SITE_BYTES = sizeof(uint32_t);
static_assert([] {
  for (const Site& site : SITES) {
    uint8_t shortest = ((site.kind == SITE_PATCH || site.kind == SITE_CHECK) ? 1 : trampoline::JUMP_BYTES);
    uint8_t longest = 11;
    switch (site.kind) {
      case SITE_PATCH:    longest = PATCH_SITE_LONGEST; break;
      case SITE_MID:      longest = MID_SITE_LONGEST; break;
      case SITE_CHECK:    longest = CHECK_SITE_LONGEST; break;
      case SITE_RAW_STUB: longest = RAW_STUB_SITE_LONGEST; break;
      case SITE_CALL:
        shortest = CALL_SITE_SHORTEST;
        longest = CALL_SITE_LONGEST;
        break;
      case SITE_DATA:
        shortest = DATA_SITE_BYTES;
        longest = DATA_SITE_BYTES;
        break;
      case SITE_SLOT_CALL:
        shortest = SLOT_CALL_SITE_LENGTH;
        longest = SLOT_CALL_SITE_LENGTH;
        break;
      default:            break;
    }
    if (site.length < shortest || site.length > longest) return false;
  }
  return true;
}(),
              "a hook site is 5..11 bytes, what the loader's entry hook can take; a patch site 1..14; a mid-function site 5..15; "
              "a hand-made stub's site 5..13; a check site 1..15; a data site exactly 4; a call site 6..16; a slot call site "
              "exactly 16");
// A stored data value is never put back (main.cpp's withdraw loop skips the kind): nothing else of its row can fail
// after it.
static_assert(std::ranges::all_of(SITES, [](const Site& data) {
  return data.kind != SITE_DATA || std::ranges::count(SITES, data.row, &Site::row) == 1;
}), "a data site's row has no other site");
// main.cpp's init keeps a group's first refusal under its lead's label. Every row but the game code row is one group,
// so their sites still go in whole or not at all; but for the soldier identity row's rigid parts, a group of their own
// whose refusal leaves the row in (main.cpp refuse_site).
static_assert(std::ranges::all_of(SITES, [](const Site& site) {
  const Site& lead = SITES[site.group];
  const Site& row_first = *std::ranges::find(SITES, site.row, &Site::row);
  return lead.group == lead.label && lead.row == site.row && lead.label <= site.label
         && (site.row == ROW_GAME_CODE || site.group == row_first.label || site.group == LABEL_RIGID_PART_ADD_1);
}), "each site's group is led by its first site, of the same row; only the game code row has more than one group, and "
    "the soldier identity row its rigid parts' group");
// The kinds whose sites stand on held game code (sites.h HELD_RANGES); the generator's HELD_KINDS is its twin. The
// held-range assert, init's check loop and game start's held loop all ask it, so the three cannot differ.
[[nodiscard]] constexpr bool StandsOnHeldCode(const Site& site) {
  return site.kind == SITE_RAW_STUB || site.kind == SITE_CALL || site.kind == SITE_SLOT_CALL;
}
// A held range is its site's: the site inside it, or the range apart from the site (game code the site's code stands
// on elsewhere, hashed whole either way), on the same row.
static_assert(std::ranges::all_of(HELD_RANGES, [](const HeldRange& range) {
  const Site& site = SITES[range.label];
  const bool inside = range.lo <= site.address && site.address + site.length <= range.hi;
  const bool apart = site.address + site.length <= range.lo || range.hi <= site.address;
  return site.row == range.row && StandsOnHeldCode(site) && (inside || (apart && range.span_hash == range.whole_hash));
}), "each held range names a site of its row that stands on held code, inside the range or apart from it");
// A masked range lies apart from its site; its regions and their alternatives are in the generated tables.
static_assert(std::ranges::all_of(HELD_RANGES, [](const HeldRange& range) {
                const Site& site = SITES[range.label];
                const bool apart = site.address + site.length <= range.lo || range.hi <= site.address;
                return ((range.masked && apart) || (!range.masked && range.mask_count == 0))
                       && size_t{range.mask_first} + range.mask_count <= HELD_MASK_REGIONS.size()
                       && std::ranges::all_of(std::span(HELD_MASK_REGIONS).subspan(range.mask_first, range.mask_count),
                                              [&range](const HeldMaskRegion& region) {
                                                return range.lo + region.offset + region.length <= range.hi;
                                              });
              }) && std::ranges::all_of(HELD_MASK_REGIONS, [](const HeldMaskRegion& region) {
                return region.length != 0 && region.length <= HELD_MASK_REGION_LONGEST && region.alternative_count != 0
                       && size_t{region.alternative_first} + region.alternative_count <= HELD_MASK_ALTERNATIVES.size();
              }),
              "only a held range apart from its site has mask regions, each inside it with its alternatives in the table");
// A search by label finds a site's own range before one that lies apart from it.
static_assert(std::ranges::is_partitioned(HELD_RANGES, [](const HeldRange& range) {
  return range.lo <= SITES[range.label].address && SITES[range.label].address < range.hi;
}), "the held ranges apart from their sites come behind every site's own range");
// A rewrite in place is a patch site of the game code row, whose maths step writes it (main.cpp); the row has no
// other patch.
static_assert(std::ranges::all_of(CODE_PATCHES, [](const CodePatch& patch) {
  return SITES[patch.label].kind == SITE_PATCH && SITES[patch.label].row == ROW_GAME_CODE;
}) && static_cast<size_t>(std::ranges::count_if(SITES, [](const Site& site) {
  return site.kind == SITE_PATCH && site.row == ROW_GAME_CODE;
})) == CODE_PATCHES.size(), "CODE_PATCHES names the game code row's patch sites, and all of them");
// The sky cube row is its format's mid-function site and SKY_PATCHES, whole instructions of the sites' own length: main.cpp's
// site loop writes them all, or its withdraw loop takes them out and the format site's gate stays closed.
static_assert(std::ranges::all_of(SKY_PATCHES, [](const CodePatch& patch) {
  const Site& site = SITES[patch.label];
  return site.kind == SITE_PATCH && site.row == ROW_SKY_CUBE && site.length <= patch.bytes.size();
}) && static_cast<size_t>(std::ranges::count(SITES, uint8_t{ROW_SKY_CUBE}, &Site::row)) == SKY_PATCHES.size() + 1
              && SITES[LABEL_SKY_CUBE_FORMAT].kind == SITE_MID && SITES[LABEL_SKY_CUBE_FORMAT].row == ROW_SKY_CUBE,
              "the sky cube row holds SKY_PATCHES' patch sites and one mid-function site");
// The cell copy's second site drops the game's null check, which its first site repeats: main.cpp writes
// CODE_PATCHES in order, each only when the ones before it are in.
static_assert(std::ranges::find(CODE_PATCHES, LABEL_CELL_COPY_3064CFB, &CodePatch::label)
                  < std::ranges::find(CODE_PATCHES, LABEL_CELL_COPY_3064D08, &CodePatch::label),
              "the cell copy's first site is written before its second");
// main.cpp's withdraw loop keeps a patch site whose neighbour behind could not be put back: it looks at the next
// label only.
static_assert(LABEL_CELL_COPY_3064D08 == LABEL_CELL_COPY_3064CFB + 1,
              "the cell copy's second site is the label right behind its first");
// What the install and the game-start re-check take for granted about a generated table.
static_assert(std::ranges::all_of(SITES, [](const Site& site) {
  return site.kind == SITE_CHECK || site.address / PAGE_BYTES == (site.address + site.length - 1) / PAGE_BYTES;
}), "a written site lies within one page: the loader's write of a site never crosses a page");
static_assert(std::ranges::all_of(SITES, [](const Site& site) {
  return std::ranges::all_of(SITES, [&site](const Site& other) {
    return other.label == site.label || site.address + site.length <= other.address
           || other.address + other.length <= site.address;
  });
}), "no two sites overlap: one row's write would be another's DIFFERS");
static_assert(std::ranges::all_of(SITES, [](const Site& site) {
  return std::ranges::none_of(HELD_RANGES, [&site](const HeldRange& range) {
    return range.label != site.label && site.address < range.hi && site.address + site.length > range.lo;
  });
}), "no site shares a byte with another site's held range: the game-start re-check skips only the range's own site");

// What is at a site once it is in: for a hook what to call for the original (a mid-function site: its trampoline; a
// hand-made stub's site: the stub), and the site's bytes right after (the loader's jump plus any stale tail byte; a
// patch's new bytes, or the game's when nothing was to write; a mid-function or hand-made stub's site: its jump and
// int3), for the re-check at game start.
struct AppliedSite {
  void* original = nullptr;
  std::array<uint8_t, SITE_MAX_LENGTH> bytes = {};
  bool applied = false;
};

// The shadow row's size sites hold the map's width and height as two floats; its cascade sites hold one number each.
[[nodiscard]] constexpr bool IsShadowSizeSite(const Site& site) {
  return site.row == ROW_SHADOW_MAP && site.kind == SITE_PATCH && site.length == 2 * sizeof(float);
}
// Medium's own two cascade writes, right after its size (mov dword [r13 + 0xcc], 2; mov dword [r13 + 0xb8], 0): the
// numbers Two Shadow Cascades Under Rays writes at High and Max, and the shadow row's check that the game still writes
// them itself. src: the 32-bit add-on's MEDIUM_CASCADES (graphics_hooks.hpp shadow_map); the tests pin the bytes on
// the game file.
inline constexpr uintptr_t MEDIUM_CASCADES_ADDRESS = 0x30e4751;
inline constexpr std::array<uint8_t, 22> MEDIUM_CASCADES = {
    0x41, 0xc7, 0x85, 0xcc, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00,
    0x41, 0xc7, 0x85, 0xb8, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};
inline constexpr size_t MEDIUM_COUNT_OFFSET = 7;   // the first write's number, what a COUNT site holds
inline constexpr size_t MEDIUM_EXTRA_OFFSET = 18;  // the second write's, what an EXTRA site holds
static_assert(MEDIUM_EXTRA_OFFSET + sizeof(uint32_t) <= MEDIUM_CASCADES.size()
                  && std::ranges::all_of(SITES, [](const Site& site) {
                       return site.row != ROW_SHADOW_MAP || site.kind != SITE_PATCH || IsShadowSizeSite(site)
                              || site.length == sizeof(uint32_t);
                     }),
              "a cascade site holds one 32-bit number, as each of Medium's two writes");
// The four cascade sites by name: main.cpp copies the site's length from MEDIUM_CASCADES at the count or extra offset
// (IsShadowSizeSite would take an 8-byte one for a size, and the copy would read past Medium's writes).
static_assert(std::ranges::all_of(std::array{LABEL_SHADOW_COUNT_HIGH, LABEL_SHADOW_COUNT_MAX, LABEL_SHADOW_EXTRA_HIGH,
                                             LABEL_SHADOW_EXTRA_MAX},
                                  [](SiteLabel label) {
                                    const Site& site = SITES[label];
                                    return site.kind == SITE_PATCH && site.row == ROW_SHADOW_MAP
                                           && site.length == sizeof(uint32_t);
                                  }),
              "each of the four cascade labels is a patch site of the shadow row that holds one 32-bit number");

[[nodiscard]] inline SiteCheck CheckSite(const Site& site, std::span<const Foreign> foreign) {
  const uintptr_t window_start = site.address - SITE_MARGIN;
  const uintptr_t window_end = site.address + site.length + SITE_MARGIN;
  if (std::memcmp(reinterpret_cast<const void*>(site.address), site.window.data() + SITE_MARGIN, site.length) != 0) {
    return {.refusal = REFUSAL_DIFFERS};
  }
  if (std::memcmp(reinterpret_cast<const void*>(window_start), site.window.data(), window_end - window_start) != 0) {
    return {.refusal = REFUSAL_NEIGHBOUR};
  }
  for (const Foreign& entry : foreign) {
    const bool hit = ((entry.kind == FOREIGN_RANGE)
                          ? (entry.length != 0 && entry.address < window_end && entry.address + entry.length > window_start)
                          : (entry.address > site.address && entry.address < site.address + site.length));
    if (hit) return {.refusal = REFUSAL_FOREIGN, .owner = entry.owner};
  }
  return {};
}

// `bytes` as two hex digits each into `text`, a space between two bytes when `spaced`: `text` holds 3 (or 2)
// characters a byte and one more.
inline void WriteHex(std::span<char> text, std::span<const uint8_t> bytes, bool spaced) {
  const size_t step = (spaced ? 3 : 2);
  for (size_t index = 0; index < bytes.size(); ++index) {
    std::snprintf(text.data() + (index * step), text.size() - (index * step), (spaced ? "%02x " : "%02x"), bytes[index]);
  }
  if (spaced && !bytes.empty()) {
    text[(bytes.size() * step) - 1] = '\0';
  }
}

// Whether the code at `target` is another party's: where a branch goes that stands in or in front of `site`, whose
// window CheckSite found not to be the game's (`shape`: the caller's words for the branch it read; target 0: none
// read). Read only. Another party's it is when PerfFix is loaded (`perffix_loaded`: init's one answer for every
// caller, his module or his mutex) and the destination is committed executable memory outside the game that belongs
// to no module (a relay of someone's, as ours is) or to the loaded module named perffix64.dll (the module handle is
// asked only for this, "his image": a PerfFix known by his mutex alone has no image to name). Nothing ties a relay to
// PerfFix beyond that: another mod's hook of the same shape beside a loaded PerfFix reads the same, and ours then
// only stands aside. Code in any other module's image, and anything else, stays unknown code and the caller's
// refusal stands. One line either way says what was found (the window's hash with its margins, the shape, the
// destination and whose memory it is), in the caller's words for the site (`site_words`) and for the other party
// (`other_words`): a start under another version is its own record. Behind an unknown code line a second one holds
// the site's own bytes as they stand (at most 16).
[[nodiscard]] inline bool OtherCodeAt(const LoaderApi& api, const Site& site, const char* site_words,
                                      const char* shape, uintptr_t target, bool perffix_loaded,
                                      const char* other_words) {
  constexpr DWORD EXECUTABLE = PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
  constexpr size_t DUMP_BYTES = 16;
  const auto* live = reinterpret_cast<const uint8_t*>(uintptr_t{site.address});
  MEMORY_BASIC_INFORMATION region = {};
  char owner[64] = "no memory";
  bool code_outside_game = false;
  if (target == 0) {
    std::snprintf(owner, sizeof(owner), "nothing");
  } else if (target >= api.game_lo && target < api.game_hi) {
    std::snprintf(owner, sizeof(owner), "the game");
  } else if (VirtualQuery(reinterpret_cast<const void*>(target), &region, sizeof(region)) != 0
             && region.State == MEM_COMMIT) {
    code_outside_game = (region.Protect & EXECUTABLE) != 0 && (region.Protect & PAGE_GUARD) == 0
                        && (region.Type != MEM_IMAGE || region.AllocationBase == GetModuleHandleW(L"perffix64.dll"));
    char path[MAX_PATH] = {};
    if (region.Type == MEM_IMAGE
        && GetModuleFileNameA(static_cast<HMODULE>(region.AllocationBase), path, sizeof(path)) != 0) {
      const char* name = std::strrchr(path, '\\');
      std::snprintf(owner, sizeof(owner), "%s", ((name != nullptr) ? (name + 1) : path));
    } else if (region.Type == MEM_IMAGE) {
      std::snprintf(owner, sizeof(owner), "an image that is no loaded module");
    } else {
      std::snprintf(owner, sizeof(owner), "%s",
                    (code_outside_game ? "code outside every module" : "memory that is no code"));
    }
  }
  const bool other_party = code_outside_game && perffix_loaded;
  api.log("renodx_attila64: %s %#x is not the game's (window %016llx): %s to %#zx in %s, perffix64 %s: %s", site_words,
          site.address, battle_step::Fnv1a<uint64_t>(live - SITE_MARGIN, (2 * SITE_MARGIN) + site.length), shape,
          target, owner, (perffix_loaded ? "loaded" : "not loaded"), (other_party ? other_words : "unknown code"));
  if (!other_party) {
    std::array<char, (3 * DUMP_BYTES) + 1> found = {};
    WriteHex(found, {live, std::min<size_t>(site.length, DUMP_BYTES)}, true);
    api.log("renodx_attila64: %s %#x holds %s", site_words, site.address, found.data());
  }
  return other_party;
}

// A mask region of `range` in memory against its alternatives: it must be one of them as a whole (the game's own
// bytes, or one party's recorded entry shape with the game's bytes around it), never bytes of two.
[[nodiscard]] inline bool MaskRegionMatches(const HeldRange& range, const HeldMaskRegion& region,
                                            std::span<const HeldMaskAlternative> alternatives) {
  const auto* memory = reinterpret_cast<const uint8_t*>(uintptr_t{range.lo} + region.offset);
  return std::ranges::any_of(alternatives.subspan(region.alternative_first, region.alternative_count),
                             [memory, &region](const HeldMaskAlternative& alternative) {
                               for (size_t byte = 0; byte < region.length; ++byte) {
                                 const bool wild = ((alternative.wild_bits >> byte) & 1) != 0;
                                 if (!wild && memory[byte] != alternative.bytes[byte]) return false;
                               }
                               return true;
                             });
}

// For the record beside a site's `skipped (HELD)` line: one line for each mask region of `range` that holds none of
// its alternatives (another version of a hook we know), with the bytes found there.
inline void LogChangedMaskRegions(const LoaderApi& api, const HeldRange& range,
                                  std::span<const HeldMaskRegion> regions = HELD_MASK_REGIONS,
                                  std::span<const HeldMaskAlternative> alternatives = HELD_MASK_ALTERNATIVES) {
  for (const HeldMaskRegion& region : regions.subspan(range.mask_first, range.mask_count)) {
    if (MaskRegionMatches(range, region, alternatives)) continue;
    const uintptr_t address = uintptr_t{range.lo} + region.offset;
    std::array<char, (3 * HELD_MASK_REGION_LONGEST) + 1> found = {};
    WriteHex(found, {reinterpret_cast<const uint8_t*>(address), region.length}, true);
    api.log("renodx_attila64: scenery sort: %s held region at %#llx: %s", LABEL_WORDS[range.label],
            static_cast<unsigned long long>(address), found.data());
  }
}

// A held range's memory against its hash (FNV-1a 64, Fowler / Noll / Vo's public-domain hash): the whole range while
// its site holds the game's bytes, the range without the site's bytes once our jump is written there (the site's own
// bytes are CheckSite's before the write and SiteUnchanged's after it). A masked range's regions are left out of the
// hash and compared one by one (MaskRegionMatches). `regions` and `alternatives`: the generated tables; a test passes
// its own for a range of its own.
[[nodiscard]] inline bool HeldRangeUnchanged(const HeldRange& range, bool site_written,
                                             std::span<const HeldMaskRegion> regions = HELD_MASK_REGIONS,
                                             std::span<const HeldMaskAlternative> alternatives = HELD_MASK_ALTERNATIVES) {
  const Site& site = SITES[range.label];
  const std::span<const HeldMaskRegion> range_regions = regions.subspan(range.mask_first, range.mask_count);
  uint64_t hash = 0xcbf29ce484222325;
  for (uint32_t address = range.lo; address < range.hi; ++address) {
    if (site_written && address >= site.address && address < site.address + site.length) continue;
    const uint32_t offset = address - range.lo;
    if (std::ranges::any_of(range_regions, [offset](const HeldMaskRegion& region) {
          return offset >= region.offset && offset < uint32_t{region.offset} + region.length;
        })) {
      continue;
    }
    hash = (hash ^ *reinterpret_cast<const uint8_t*>(uintptr_t{address})) * 0x100000001b3;
  }
  return hash == (site_written ? range.span_hash : range.whole_hash)
         && std::ranges::all_of(range_regions, [&range, alternatives](const HeldMaskRegion& region) {
              return MaskRegionMatches(range, region, alternatives);
            });
}

// The site holds the bytes of `applied`: what a write asked the loader for, right after it (a "written" from the
// loader is not taken on trust), and what was written, at the game's start.
[[nodiscard]] inline bool SiteUnchanged(const Site& site, const AppliedSite& applied) {
  return std::memcmp(reinterpret_cast<const void*>(site.address), applied.bytes.data(), site.length) == 0;
}

// `bytes` into code memory near the game at `code` (the plugin's own region, or the loader's page). Memory without
// write access is opened for the copy and closed again (the loader's own writes look after themselves); execute
// access stays on, since other blocks share the page. False when it could not be opened, or when its first and last
// byte have different access (one access could not be put back for both): nothing is written. *close_error: the Win32
// error when it could not be closed again (the bytes are in and the memory stays writable), else 0. One access is put
// back over the whole block: a block is no bigger than a page (PAGE_BYTES).
[[nodiscard]] inline bool WriteNearCode(uint8_t* code, std::span<const uint8_t> bytes, DWORD* close_error) {
  *close_error = 0;
  MEMORY_BASIC_INFORMATION page = {};
  MEMORY_BASIC_INFORMATION last_page = {};
  if (VirtualQuery(code, &page, sizeof(page)) == 0
      || VirtualQuery(code + bytes.size() - 1, &last_page, sizeof(last_page)) == 0 || page.Protect != last_page.Protect) {
    return false;
  }
  // Writable as it is when the last byte is in the same writable region as the first (it may cross a page).
  const bool writable = (page.Protect & (PAGE_EXECUTE_READWRITE | PAGE_READWRITE)) != 0
                        && reinterpret_cast<uintptr_t>(page.BaseAddress) + page.RegionSize
                               >= reinterpret_cast<uintptr_t>(code) + bytes.size();
  DWORD protection = 0;
  if (!writable && VirtualProtect(code, bytes.size(), PAGE_EXECUTE_READWRITE, &protection) == FALSE) return false;
  std::memcpy(code, bytes.data(), bytes.size());
  if (!writable && VirtualProtect(code, bytes.size(), protection, &protection) == FALSE) {
    *close_error = GetLastError();
  }
  FlushInstructionCache(GetCurrentProcess(), code, bytes.size());
  return true;
}

// A site CheckSite accepted becomes, through the loader, a jump to `target` with int3 after it. `target` is code near
// the game that is whole before the site points at it: a mid-function site's stub or a hand-made one (game_code.hpp).
// On success *applied holds `target` and the bytes written; the site must hold them after the loader's "written".
[[nodiscard]] inline Refusal ApplyJump(const LoaderApi& api, const Site& site, uintptr_t target, AppliedSite* applied) {
  std::array<uint8_t, SITE_MAX_LENGTH> jump = {};
  jump.fill(0xcc);  // int3
  jump[0] = 0xe9;   // jmp rel32
  const auto displacement = static_cast<uint32_t>(target - (site.address + trampoline::JUMP_BYTES));
  std::memcpy(jump.data() + 1, &displacement, sizeof(displacement));
  std::memcpy(applied->bytes.data(), jump.data(), site.length);
  if (api.patch(site.address, site.window.data() + SITE_MARGIN, jump.data(), site.length) == 0
      || !SiteUnchanged(site, *applied)) {
    return REFUSAL_WRITE_FAILED;
  }
  applied->original = reinterpret_cast<void*>(target);
  applied->applied = true;
  return REFUSAL_NONE;
}

// A mid-function site CheckSite accepted: its stub (trampoline.hpp) into code memory near the game, then, through the
// loader, the site's jump to it (ApplyJump). On success *applied holds the trampoline (the site's instructions and the
// jump back) and the bytes written. `handler` runs only while `gate` is open. A refused site keeps the game's bytes;
// the code memory taken for it is not given back.
static_assert(trampoline::MID_STUB_CAPACITY <= PAGE_BYTES, "a mid-function site's stub is no bigger than a page");
[[nodiscard]] inline Refusal ApplyMidSite(const LoaderApi& api, const Site& site, trampoline::MidHandler handler,
                                          const trampoline::MidGate& gate, AppliedSite* applied) {
  auto* code = static_cast<uint8_t*>(api.code_near_game(trampoline::MID_STUB_FIXED_BYTES + site.length));
  const auto code_address = reinterpret_cast<uintptr_t>(code);
  // The site's jump to the stub and the trampoline's jump back.
  if (code == nullptr || !trampoline::InJumpReach(site.address, code_address)
      || !trampoline::InJumpReach(code_address + trampoline::MID_GATE_BYTES + site.length,
                                  uintptr_t{site.address} + site.length)) {
    return REFUSAL_NO_MEMORY;
  }
  const uint8_t* expect = site.window.data() + SITE_MARGIN;
  std::array<uint8_t, trampoline::MID_STUB_CAPACITY> stub = {};
  const size_t stub_bytes =
      trampoline::BuildMidStub(code_address, site.address, {expect, site.length}, handler, gate, &stub);
  DWORD close_error = 0;
  if (!WriteNearCode(code, {stub.data(), stub_bytes}, &close_error)) return REFUSAL_WRITE_FAILED;
  if (close_error != 0) {
    api.log("renodx_attila64: site %s %#x: its code near the game stays writable (error %lu)", LABEL_WORDS[site.label],
            site.address, close_error);
  }
  const Refusal refusal = ApplyJump(api, site, code_address, applied);
  if (refusal == REFUSAL_NONE) {
    applied->original = code + trampoline::MID_GATE_BYTES;
  }
  return refusal;
}

// A patch site CheckSite accepted, a call site or a slot call site: `bytes` (the site's length) written over the
// game's through the loader; with nullptr nothing is written and the site is in with the game's bytes (a check site
// always so). After
// the loader's "written" the site must hold `bytes`.
[[nodiscard]] inline Refusal ApplyPatch(const LoaderApi& api, const Site& site, const uint8_t* bytes, AppliedSite* applied) {
  if (bytes != nullptr) {
    std::memcpy(applied->bytes.data(), bytes, site.length);
    if (api.patch(site.address, site.window.data() + SITE_MARGIN, bytes, site.length) == 0
        || !SiteUnchanged(site, *applied)) {
      return REFUSAL_WRITE_FAILED;
    }
  } else {
    std::memcpy(applied->bytes.data(), reinterpret_cast<const void*>(site.address), site.length);
  }
  applied->applied = true;
  return REFUSAL_NONE;
}

// The step of a row whose sites are each the rel32 of a direct 5-byte call or jmp of the game (a patch site), once every
// site's CheckSite passed: `relay` into the code memory near the game taken for it (`memory`; null: none was left, or it
// cannot reach what it jumps to), whole before a site points at it, then the row's sites one by one through the loader,
// each with its line. NO_MEMORY without `memory` or with the relay out of a site's reach, before any write; a site the
// loader refuses ends the row, and the caller's withdraw loop takes the earlier ones out again. `row_words`: the row in
// the caller's words for the log.
[[nodiscard]] inline Refusal InstallRelay(const LoaderApi& api, Row row, const char* row_words, uint8_t* memory,
                                          std::span<const uint8_t> relay, std::span<AppliedSite> applied) {
  const auto relay_address = reinterpret_cast<uintptr_t>(memory);
  Refusal row_refusal = REFUSAL_NONE;
  DWORD close_error = 0;
  if (memory == nullptr || !std::ranges::all_of(SITES, [row, relay_address](const Site& site) {
        return site.row != row || trampoline::InJumpReach(site.address - 1, relay_address);
      })) {
    row_refusal = REFUSAL_NO_MEMORY;
  } else if (!WriteNearCode(memory, relay, &close_error)) {
    row_refusal = REFUSAL_WRITE_FAILED;
  } else if (close_error != 0) {
    api.log("renodx_attila64: %s: its code near the game stays writable (error %lu)", row_words, close_error);
  }
  Refusal first_refusal = row_refusal;
  for (const Site& site : SITES) {
    if (site.row != row) continue;
    Refusal refusal = row_refusal;
    if (refusal == REFUSAL_NONE) {
      const auto displacement = static_cast<uint32_t>(relay_address - (uintptr_t{site.address} + site.length));
      refusal = ApplyPatch(api, site, reinterpret_cast<const uint8_t*>(&displacement), &applied[site.label]);
    }
    if (refusal == REFUSAL_NONE) {
      api.log("renodx_attila64: site %s %#x: applied", LABEL_WORDS[site.label], site.address);
      continue;
    }
    api.log("renodx_attila64: site %s %#x: skipped (%s)", LABEL_WORDS[site.label], site.address, REFUSAL_WORDS[refusal]);
    if (row_refusal == REFUSAL_NONE) {
      // The row's later sites are not tried.
      first_refusal = refusal;
      row_refusal = REFUSAL_ROW;
    }
  }
  return first_refusal;
}

// A data site CheckSite accepted (its value zero, as the game's zero-filled data starts): the 4 `bytes` stored
// directly, as tweaks.hpp stores a restart-only engine value; the loader's patch and hook are for code. With nullptr
// nothing is stored and the site is in with the game's zero.
inline void ApplyData(const Site& site, const uint8_t* bytes, AppliedSite* applied) {
  if (bytes != nullptr) {
    std::memcpy(reinterpret_cast<void*>(uintptr_t{site.address}), bytes, site.length);
  }
  std::memcpy(applied->bytes.data(), reinterpret_cast<const void*>(uintptr_t{site.address}), site.length);
  applied->applied = true;
}

// An applied patch site, check site (nothing to put back), hand-made stub's site, call site or slot call site out
// again (a later site of its group failed): the game's bytes back where ours were written.
// False when the loader could not write them back, or said it had and the site does not hold them; the site counts
// as out either way.
[[nodiscard]] inline bool RevertPatch(const LoaderApi& api, const Site& site, AppliedSite* applied) {
  const uint8_t* expect = site.window.data() + SITE_MARGIN;
  applied->applied = false;
  if (std::memcmp(applied->bytes.data(), expect, site.length) == 0) return true;
  return api.patch(site.address, applied->bytes.data(), expect, site.length) != 0
         && std::memcmp(reinterpret_cast<const void*>(site.address), expect, site.length) == 0;
}

// True when every entry holds the loader's own entry hook: a jmp rel32 to its way in, `mov rax, imm64; jmp rax`, whose
// target lies in [image_lo, image_hi), the loader's image. The jump is followed to the way in, so both of the loader's
// layouts hold (the way in 16 bytes into its block, or at its start). A plugin's hook through the loader has the same
// shape and targets its own DLL. No entries: false. The jump's target is read without a range check: a jump written by
// a working tool lands in mapped code, and a broken one would crash the game at that function's first call anyway.
// The game's parallel effect update corrupts its heap without these guards (the loader's own notes).
[[nodiscard]] inline bool LoaderHooked(std::span<const uintptr_t> entries, uintptr_t image_lo, uintptr_t image_hi) {
  return !entries.empty() && std::ranges::all_of(entries, [&](uintptr_t entry) {
    const auto* jump = reinterpret_cast<const uint8_t*>(entry);
    if (jump[0] != 0xE9) return false;
    int32_t displacement = 0;
    std::memcpy(&displacement, jump + 1, sizeof(displacement));
    const auto* way_in = reinterpret_cast<const uint8_t*>(entry + 5 + static_cast<intptr_t>(displacement));
    uint64_t target = 0;
    std::memcpy(&target, way_in + 2, sizeof(target));
    return way_in[0] == 0x48 && way_in[1] == 0xB8 && way_in[10] == 0xFF && way_in[11] == 0xE0 && target >= image_lo
           && target < image_hi;
  });
}

}  // namespace twattila::attila64_plugin
