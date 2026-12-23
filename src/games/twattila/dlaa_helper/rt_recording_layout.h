/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <format>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "./rt_recording.h"

// What a recording's state.bin says about its own fields (CHUNK_LAYOUT), so a later helper still plays it (tests only:
// the recorder build). A field this helper has and the recording has not starts at the scene's own first value, named in
// the load's line; one whose bytes changed their size or their meaning is refused by its name.
//
// To change a saved field:
// - a new one: add it to RecordedFields. If a scene without it would be wrong, not only without its past: NEEDED_FIELDS.
// - the same name and size but another meaning (also a resource's or a record's bytes): raise its number in MEANINGS.
// - an array that got longer, its first elements as before: GROWING_FIELDS.
// - MeshRecord or SetRecord: append only, a new member's initializer is what an older recording gets.
namespace twattila::dlaa_helper::recording {

// The one layout (FileHeader::layout) of every state.bin without a CHUNK_LAYOUT (before 12-22): the sizes its records
// had, every meaning number 1.
constexpr uint64_t UNNAMED_LAYOUT = 0x719CF18D0E66FF38ull;

// The names whose bytes mean something else than when they were first recorded, with their number since (absent: 1).
struct Meaning {
  std::string_view name;
  uint32_t number = 1;
};
constexpr std::array<Meaning, 0> MEANINGS = {};
constexpr uint32_t MeaningOf(std::string_view name) {
  for (const Meaning& meaning : MEANINGS) {
    if (meaning.name == name) return meaning.number;
  }
  return 1;
}

// The fields that say what the recorded scene is (its records, rooms and the device's choices). No first value stands in
// for one of these.
constexpr std::array<std::string_view, 14> NEEDED_FIELDS = {
    "builds", "set_generation", "units_record", "units_masked", "clusters", "dxr12", "cluster_room", "built_limit", "cluster_limit", "template_bytes",
    "dynamic_uvs", "placed_last", "placed_capacity", "placed_written"};
constexpr std::array<std::string_view, 1> GROWING_FIELDS = {"previous_lights"};

enum class LayoutKind : uint8_t {
  FIELD,     // a RecordedFields row: a CHUNK_FIELD of `bytes`
  LIST,      // a CHUNK_FIELD of any number of `bytes`-long elements
  RESOURCE,  // a ResourceRows row, there only when the scene had it; `bytes` its recorded part (0: whole)
  RECORD,    // a struct inside other chunks (UNNAMED_RECORDS)
};
constexpr std::array<std::string_view, 4> LAYOUT_KINDS = {"field", "list", "resource", "record"};
struct LayoutRow {
  LayoutKind kind = LayoutKind::FIELD;
  std::string_view name;
  uint64_t bytes = 0;
  std::array<const char*, 3> index = {};  // a resource's: the fields that say which of its bytes are this frame's
};
constexpr std::string_view MESH_RECORD = "mesh_record";
constexpr std::string_view SET_RECORD = "set_record";
constexpr std::string_view MICROMAP_BYTES = "micromap_bytes";
constexpr std::string_view MICROMAP_DESC = "micromap_desc";
constexpr std::array<LayoutRow, 4> UNNAMED_RECORDS = {{
    {.kind = LayoutKind::RECORD, .name = MESH_RECORD, .bytes = 48},
    {.kind = LayoutKind::RECORD, .name = SET_RECORD, .bytes = 48},
    {.kind = LayoutKind::RECORD, .name = MICROMAP_BYTES, .bytes = 24},
    {.kind = LayoutKind::RECORD, .name = MICROMAP_DESC, .bytes = 8},
}};

// A CHUNK_LAYOUT's text: a line "<kind> <name> <bytes> <meaning>" for each row.
inline std::string LayoutText(std::span<const LayoutRow> rows) {
  std::string text;
  for (const LayoutRow& row : rows) {
    text += std::format("{} {} {} {}\n", LAYOUT_KINDS[static_cast<size_t>(row.kind)], row.name, row.bytes, MeaningOf(row.name));
  }
  return text;
}

struct RecordedRow {
  uint64_t bytes = 0;
  uint32_t meaning = 1;
};
using RecordedLayout = std::map<std::string, RecordedRow, std::less<>>;  // by "<kind> <name>"
inline std::optional<RecordedLayout> ParseLayout(std::string_view text) {
  RecordedLayout layout;
  while (!text.empty()) {
    const size_t end = text.find('\n');
    if (end == std::string_view::npos) return std::nullopt;
    const std::string_view line = text.substr(0, end);
    text.remove_prefix(end + 1);
    const size_t last = line.rfind(' ');
    const size_t middle = ((last == std::string_view::npos || last == 0) ? std::string_view::npos : line.rfind(' ', last - 1));
    if (middle == std::string_view::npos) return std::nullopt;
    RecordedRow row;
    const auto [bytes_end, bytes_error] = std::from_chars(line.data() + middle + 1, line.data() + last, row.bytes);
    const auto [meaning_end, meaning_error] = std::from_chars(line.data() + last + 1, line.data() + line.size(), row.meaning);
    if (bytes_error != std::errc() || bytes_end != line.data() + last || meaning_error != std::errc() || meaning_end != line.data() + line.size()) {
      return std::nullopt;
    }
    layout.insert_or_assign(std::string(line.substr(0, middle)), row);
  }
  return layout;
}

using Chunks = std::unordered_map<std::string, std::span<const uint8_t>>;  // a kind's chunks by their names

// A state.bin's rows as this helper needs them (`rows`) against what the file says (`layout_chunk`: its CHUNK_LAYOUT, empty
// without one; `header_layout`: FileHeader::layout) and holds (`fields`, `resources`). `*recorded`: the file's rows, for
// WidenRecord. Empty: it plays (`*unread`: the names it has and this helper has not); else why not, by the name.
inline std::string RefuseLayout(std::span<const LayoutRow> rows, std::string_view layout_chunk, uint64_t header_layout, const Chunks& fields,
                                const Chunks& resources, RecordedLayout* recorded, std::string* unread) {
  // A renamed field left with its old name in one of the lists would play without what the list asks for.
  const auto unknown = [&](std::string_view name) { return std::ranges::none_of(rows, [&](const LayoutRow& row) { return row.name == name; }); };
  for (const std::string_view name : NEEDED_FIELDS) {
    if (unknown(name)) return std::format("NEEDED_FIELDS names {}, which this helper has not", name);
  }
  for (const std::string_view name : GROWING_FIELDS) {
    if (unknown(name)) return std::format("GROWING_FIELDS names {}, which this helper has not", name);
  }
  for (const Meaning& meaning : MEANINGS) {
    if (unknown(meaning.name)) return std::format("MEANINGS names {}, which this helper has not", meaning.name);
  }
  const bool named = !layout_chunk.empty();
  if (named) {
    std::optional<RecordedLayout> parsed = ParseLayout(layout_chunk);
    if (!parsed) return "its layout chunk is damaged";
    *recorded = std::move(*parsed);
  } else if (header_layout == UNNAMED_LAYOUT) {
    for (const LayoutRow& row : UNNAMED_RECORDS) {
      recorded->insert_or_assign(std::format("record {}", row.name), RecordedRow{.bytes = row.bytes});
    }
  } else {
    return std::format("its layout {:016X} has no names (a helper from before 12-22 with other fields)", header_layout);
  }
  std::map<std::string, bool, std::less<>> known;
  for (const LayoutRow& row : rows) {
    const std::string key = std::format("{} {}", LAYOUT_KINDS[static_cast<size_t>(row.kind)], row.name);
    const auto written = recorded->find(key);
    known.emplace(key, true);
    const uint32_t meaning = ((written != recorded->end()) ? written->second.meaning : 1);
    const std::string name(row.name);
    const auto& chunks = ((row.kind == LayoutKind::RESOURCE) ? resources : fields);
    const auto chunk = chunks.find(name);
    const bool has_chunk = row.kind != LayoutKind::RECORD && chunk != chunks.end();
    if (meaning != MeaningOf(row.name) && (written != recorded->end() || has_chunk)) {
      return std::format("the {} means something else since (number {} recorded, {} here)", key, meaning, MeaningOf(row.name));
    }
    switch (row.kind) {
      case LayoutKind::FIELD: {
        if (!has_chunk) {
          if (written != recorded->end()) return std::format("the {} is named but not there (a damaged file)", key);
          if (std::ranges::find(NEEDED_FIELDS, row.name) != NEEDED_FIELDS.end()) return std::format("the {} is not recorded and nothing stands in for it", key);
          for (const LayoutRow& resource : rows) {
            const bool indexed = std::ranges::any_of(resource.index, [&](const char* index) { return index != nullptr && row.name == index; });
            if (indexed && resources.contains(std::string(resource.name))) {
              return std::format("the {} is not recorded, and the recorded {} can not be read without it", key, resource.name);
            }
          }
          break;
        }
        const uint64_t bytes = chunk->second.size();
        if (named && (written == recorded->end() || written->second.bytes != bytes)) {
          return std::format("the {} holds {} bytes, not what the file names (a damaged file)", key, bytes);
        }
        const bool grown = bytes < row.bytes && std::ranges::find(GROWING_FIELDS, row.name) != GROWING_FIELDS.end();
        if (bytes != row.bytes && !grown) return std::format("the {} has {} bytes recorded, {} here", key, bytes, row.bytes);
        break;
      }
      case LayoutKind::LIST:
        if (!has_chunk) return std::format("the {} is not recorded and nothing stands in for it", key);
        if ((written != recorded->end() && written->second.bytes != row.bytes) || chunk->second.size() % row.bytes != 0) {
          return std::format("the {} has other elements ({} bytes recorded, {} here)", key,
                             (written != recorded->end()) ? written->second.bytes : chunk->second.size(), row.bytes);
        }
        break;
      case LayoutKind::RESOURCE:
        // Its size and format as a whole: StageRecorded.
        if (written != recorded->end() && written->second.bytes != row.bytes) {
          return std::format("the {} has {} bytes recorded, {} here", key, written->second.bytes, row.bytes);
        }
        break;
      case LayoutKind::RECORD: {
        if (written == recorded->end()) return std::format("the {} is not named", key);
        const bool appended = (row.name == MESH_RECORD || row.name == SET_RECORD) && written->second.bytes < row.bytes;
        if (written->second.bytes != row.bytes && !appended) {
          return std::format("the {} has {} bytes recorded, {} here", key, written->second.bytes, row.bytes);
        }
        break;
      }
    }
  }
  for (const auto& [key, row] : *recorded) {
    if (!known.contains(key)) {
      *unread += (unread->empty() ? "" : ", ") + key;
    }
  }
  return {};
}

// A mesh's or a set's chunk whose record (its first `recorded_bytes`) is an older, shorter one: a copy kept in `wide` with
// the record as long as `defaults` (this helper's, default-made), the missing end from there.
inline std::span<const uint8_t> WidenRecord(std::span<const uint8_t> chunk, uint64_t recorded_bytes, std::span<const std::byte> defaults,
                                            std::deque<std::vector<uint8_t>>* wide) {
  if (recorded_bytes >= defaults.size() || chunk.size() < recorded_bytes) return chunk;
  std::vector<uint8_t>& widened = wide->emplace_back();
  widened.reserve(chunk.size() + defaults.size() - recorded_bytes);
  widened.assign(chunk.begin(), chunk.begin() + recorded_bytes);
  const auto* missing = reinterpret_cast<const uint8_t*>(defaults.data());
  widened.insert(widened.end(), missing + recorded_bytes, missing + defaults.size());
  widened.insert(widened.end(), chunk.begin() + recorded_bytes, chunk.end());
  return widened;
}

// A field's words when the recording holds only `recorded_bytes` of it: where the rest starts.
inline std::string FirstValueText(std::string_view name, std::span<const std::byte> value, uint64_t recorded_bytes) {
  std::string text;
  if (recorded_bytes == 0 && value.size() <= sizeof(uint64_t)) {
    uint64_t number = 0;
    std::memcpy(&number, value.data(), value.size());
    text = ((value.size() == sizeof(uint32_t) && number == UINT32_MAX) ? std::string("none") : std::to_string(number));
  } else {
    const bool zero = std::ranges::all_of(value.subspan(recorded_bytes), [](std::byte byte) { return byte == std::byte{0}; });
    text = std::format("{} of {} bytes at {}", value.size() - recorded_bytes, value.size(), zero ? "0" : "the scene's first value");
  }
  return std::format("{} ({})", name, text);
}

}  // namespace twattila::dlaa_helper::recording
