// An older addon's block in this helper (dlaa_helper/shared_block.hpp MapSharedBlock; R-2389): the block's own mapping is
// shorter than this helper's Shared, and clang loads fields ahead of the version check that guards them (the helper's
// two crashes of 12-20 at rt_di_flags, v20's block). CPU only, no window. Bars (12-21 21:1x, before any run), for each
// version OLDEST_VERSION to VERSION on a mapping of that version's true size:
// B1 a whole Shared is readable: every byte of it, with those past the block's last page 0 and not writable.
// B2 the block is the addon's own: what either side writes at the block's first and last word the other reads.
// B3 a block that cannot be mapped so (the mapping's handle has no write access) is refused: null, a reason, and nothing
//    left reserved after 256 of them.
// CONTROL_BLOCK_VIEW_ALONE (run.ps1 -Control; the view alone, the helper before): B1 must fail for the versions whose
// last page ends before Shared does, and only for those. Unreadable bytes are found by ReadProcessMemory: no fault here.
#include <windows.h>
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "../no_dialogs.hpp"
#include "src/games/twattila/dlaa_helper/shared_block.hpp"

using namespace twattila;

namespace {

size_t ReservedBytes() {
  size_t bytes = 0;
  MEMORY_BASIC_INFORMATION region = {};
  for (const uint8_t* at = nullptr; VirtualQuery(at, &region, sizeof(region)) != 0; at = static_cast<const uint8_t*>(region.BaseAddress) + region.RegionSize) {
    if (region.State == MEM_RESERVE) bytes += region.RegionSize;
  }
  return bytes;
}

}  // namespace

int main() {
  std::setvbuf(stdout, nullptr, _IONBF, 0);
  int failures = 0;
  int unreadable_versions = 0;
  int short_versions = 0;
  std::vector<uint8_t> bytes(sizeof(dlaa_bridge::Shared));
  for (uint32_t version = dlaa_bridge::OLDEST_VERSION; version <= dlaa_bridge::VERSION; ++version) {
    const size_t block_bytes = dlaa_bridge::SharedBytes(version);
    const size_t page_end = (block_bytes + 4095) / 4096 * 4096;
    short_versions += (page_end < sizeof(dlaa_bridge::Shared)) ? 1 : 0;
    const HANDLE mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, static_cast<DWORD>(block_bytes), nullptr);
    auto* const addon = static_cast<uint8_t*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, 0));
    std::memcpy(addon, &version, sizeof(version));
    const uint32_t last_word = 0xABCD0000u + version;
    std::memcpy(addon + block_bytes - sizeof(last_word), &last_word, sizeof(last_word));
    std::string why;
    auto* const shared = dlaa_helper::MapSharedBlock(mapping, version, &why);
    std::string problem;
    if (shared == nullptr) {
      problem = "refused: " + why;
    } else {
      SIZE_T read = 0;
      if (ReadProcessMemory(GetCurrentProcess(), shared, bytes.data(), bytes.size(), &read) == FALSE || read != bytes.size()) {
        size_t readable = 0;
        while (readable < bytes.size() && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const uint8_t*>(shared) + readable, bytes.data(), 1, &read) != FALSE) {
          readable += 4096;
        }
        char text[64] = {};
        std::snprintf(text, sizeof(text), "unreadable from +0x%zX", readable);
        problem = text;
        ++unreadable_versions;
      } else {
        MEMORY_BASIC_INFORMATION after = {};
        if (page_end < bytes.size()
            && (std::any_of(bytes.begin() + static_cast<ptrdiff_t>(page_end), bytes.end(), [](uint8_t byte) { return byte != 0; })
                || VirtualQuery(reinterpret_cast<const uint8_t*>(shared) + page_end, &after, sizeof(after)) == 0 || after.Protect != PAGE_READONLY)) {
          problem = "past its view: not read-only zeros";
        }
        auto* const helper = reinterpret_cast<uint8_t*>(shared);
        shared->version = 0x5A5Au;
        if (std::memcmp(helper + block_bytes - sizeof(last_word), &last_word, sizeof(last_word)) != 0 || *reinterpret_cast<const uint32_t*>(addon) != 0x5A5Au) {
          problem = "not the addon's block";
        }
      }
      if (UnmapViewOfFile(shared) == FALSE) problem = "not a view";
    }
    std::printf("%s: v%u, %zu bytes%s%s\n", problem.empty() ? "PASS" : "FAIL", version, block_bytes, problem.empty() ? "" : ": ", problem.c_str());
    failures += problem.empty() ? 0 : 1;
    // B3 on a handle that may only read.
    HANDLE read_only = nullptr;
    DuplicateHandle(GetCurrentProcess(), mapping, GetCurrentProcess(), &read_only, FILE_MAP_READ, FALSE, 0);
    const size_t reserved = ReservedBytes();
    bool refused = true;
    std::string reason;
    for (int round = 0; round < 256; ++round) refused = refused && dlaa_helper::MapSharedBlock(read_only, version, &reason) == nullptr && !reason.empty();
    if (!refused || ReservedBytes() > reserved) {
      std::printf("FAIL: v%u: a block that cannot be mapped: %s, %zu more bytes reserved\n", version, refused ? "refused" : "taken", ReservedBytes() - reserved);
      ++failures;
    }
    if (version == dlaa_bridge::OLDEST_VERSION || version == dlaa_bridge::VERSION) std::printf("  refused: %s\n", reason.c_str());
    CloseHandle(read_only);
    UnmapViewOfFile(addon);
    CloseHandle(mapping);
  }
  std::printf("%d of %u versions end before this helper's Shared (%zu bytes); %d unreadable\n", short_versions,
              dlaa_bridge::VERSION - dlaa_bridge::OLDEST_VERSION + 1, sizeof(dlaa_bridge::Shared), unreadable_versions);
#if defined(CONTROL_BLOCK_VIEW_ALONE)
  const bool as_meant = short_versions != 0 && unreadable_versions == short_versions && failures == unreadable_versions;
  std::printf("CONTROL: %s\n", as_meant ? "B1 fails for exactly the short blocks, as it must" : "NOT PROVEN");
  return as_meant ? 0 : 1;
#else
  std::printf("OLD BLOCKS: %s\n", (failures == 0) ? "ALL PASSED" : "FAILED");
  return (failures == 0) ? 0 : 1;
#endif
}
