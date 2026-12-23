// A recording's state.bin read by a later helper (rt_recording_layout.h), on the CPU: a field that is not recorded starts
// at the scene's first value, one with another size or meaning is refused by its name, an older file without its layout
// chunk plays, a damaged one does not.
// tests.exe <repository>: exit 0 when every case passes.
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "src/games/twattila/dlaa_helper/rt_recording_layout.h"

namespace {

namespace recording = twattila::dlaa_helper::recording;
using recording::LayoutKind;
using recording::LayoutRow;

// A small helper's rows: the needed fields (written out: a name changed in NEEDED_FIELDS alone must fail), one a resource is
// read by, one alone, a growing one, a list, a resource, the records.
std::vector<LayoutRow> Rows() {
  std::vector<LayoutRow> rows = {
      {.name = "builds", .bytes = 8},
      {.name = "set_generation", .bytes = 4},
      {.name = "units_record", .bytes = 4},
      {.name = "units_masked", .bytes = 4},
      {.name = "clusters", .bytes = 4},
      {.name = "dxr12", .bytes = 4},
      {.name = "cluster_room", .bytes = 4},
      {.name = "built_limit", .bytes = 4},
      {.name = "cluster_limit", .bytes = 4},
      {.name = "template_bytes", .bytes = 8},
      {.name = "dynamic_uvs", .bytes = 8},
      {.name = "placed_last", .bytes = 4},
      {.name = "placed_capacity", .bytes = 4},
      {.name = "placed_written", .bytes = 4},
      {.name = "reuse_parity", .bytes = 4},
      {.name = "paths_age", .bytes = 8},
      {.name = "previous_lights", .bytes = 64},
      {.kind = LayoutKind::LIST, .name = "free_uvs", .bytes = 8},
      {.kind = LayoutKind::RESOURCE, .name = "reuse_data_0", .index = {"reuse_parity"}},
      {.kind = LayoutKind::RESOURCE, .name = "records", .bytes = 1024},
  };
  rows.insert(rows.end(), recording::UNNAMED_RECORDS.begin(), recording::UNNAMED_RECORDS.end());
  return rows;
}

// A state.bin's part RefuseLayout reads, as a helper with `rows` writes it.
struct File {
  explicit File(const std::vector<LayoutRow>& rows) : layout(recording::LayoutText(rows)) {
    for (const LayoutRow& row : rows) {
      if (row.kind == LayoutKind::RECORD) continue;
      (row.kind == LayoutKind::RESOURCE ? resources : fields)[std::string(row.name)] = std::vector<uint8_t>(row.kind == LayoutKind::LIST ? 3 * row.bytes : row.bytes);
    }
  }
  std::string Refused(const std::vector<LayoutRow>& rows, std::string* unread = nullptr) const {
    const auto spans = [](const std::map<std::string, std::vector<uint8_t>>& chunks) {
      recording::Chunks view;
      for (const auto& [name, bytes] : chunks) view.emplace(name, bytes);
      return view;
    };
    recording::RecordedLayout recorded;
    std::string ignored;
    return recording::RefuseLayout(rows, layout, header_layout, spans(fields), spans(resources), &recorded, (unread != nullptr) ? unread : &ignored);
  }
  std::string layout;
  uint64_t header_layout = 0x1234;
  std::map<std::string, std::vector<uint8_t>> fields;
  std::map<std::string, std::vector<uint8_t>> resources;
};

LayoutRow* Row(std::vector<LayoutRow>* rows, std::string_view name) {
  for (LayoutRow& row : *rows) {
    if (row.name == name) return &row;
  }
  return nullptr;
}

}  // namespace

int main(int argc, char** argv) {
  int failures = 0;
  const auto check = [&](bool passed, const std::string& what) {
    std::printf("%s %s\n", passed ? "PASS" : "FAIL", what.c_str());
    failures += passed ? 0 : 1;
  };
  const auto refused_by = [&](const std::string& why, std::string_view name, const char* what) {
    check(why.find(name) != std::string::npos, std::string(what) + ": " + (why.empty() ? "PLAYED" : why));
  };
  const std::vector<LayoutRow> rows = Rows();
  const File file(rows);
  check(file.Refused(rows).empty(), "the same helper's file plays");

  // Every name in the header's lists is a row this helper has, here and in the real scene's rows (rt_d3d12.hpp).
  const std::filesystem::path helper = std::filesystem::path((argc > 1) ? argv[1] : ".") / "src" / "games" / "twattila" / "dlaa_helper" / "rt_d3d12.hpp";
  std::ifstream source_file(helper, std::ios::binary);
  const std::string source((std::istreambuf_iterator<char>(source_file)), std::istreambuf_iterator<char>());
  const auto real_field = [&](std::string_view name) {
    check(source.find("std::pair{\"" + std::string(name) + "\", &RtScene12::") != std::string::npos, "the scene saves the field " + std::string(name));
  };
  for (const std::string_view name : recording::NEEDED_FIELDS) real_field(name);
  for (const std::string_view name : recording::GROWING_FIELDS) real_field(name);
  std::vector<LayoutRow> renamed = rows;
  Row(&renamed, "dynamic_uvs")->name = "dynamic_uv_words";
  refused_by(File(renamed).Refused(renamed), "NEEDED_FIELDS names dynamic_uvs", "a needed field renamed in the scene alone");
  renamed = rows;
  Row(&renamed, "previous_lights")->name = "lights_before";
  refused_by(File(renamed).Refused(renamed), "GROWING_FIELDS names previous_lights", "a growing field renamed in the scene alone");

  // A later helper with one field more.
  std::vector<LayoutRow> later = rows;
  later.push_back({.name = "step_v_frame", .bytes = 4});
  check(file.Refused(later).empty(), "a field that is not recorded: plays");
  // The field taken out of the file, its name with it (an older helper's); then its chunk alone (a damaged file).
  const auto without = [&](std::string_view name) {
    std::vector<LayoutRow> fewer = rows;
    std::erase_if(fewer, [&](const LayoutRow& row) { return row.name == name; });
    return File(fewer);
  };
  check(without("paths_age").Refused(rows).empty(), "paths_age not recorded: plays");
  refused_by(without("builds").Refused(rows), "field builds", "a needed field not recorded");
  refused_by(without("free_uvs").Refused(rows), "list free_uvs", "a list not recorded");
  refused_by(without("reuse_parity").Refused(rows), "reuse_data_0", "a recorded resource without its index field");
  File cold = without("reuse_parity");
  cold.resources.erase("reuse_data_0");
  check(cold.Refused(rows).empty(), "that index field with no such resource recorded: plays");
  File damaged = file;
  damaged.fields.erase("paths_age");
  refused_by(damaged.Refused(rows), "damaged", "a named field without its bytes");
  damaged = file;
  damaged.fields["paths_age"].resize(4);
  refused_by(damaged.Refused(rows), "damaged", "a field shorter than the file names");
  damaged = file;
  damaged.layout.pop_back();
  refused_by(damaged.Refused(rows), "damaged", "a layout chunk cut off");
  damaged.layout = "field builds eight 1\n";
  refused_by(damaged.Refused(rows), "damaged", "a layout chunk with a size that is no number");

  // Another size, another meaning.
  later = rows;
  Row(&later, "paths_age")->bytes = 12;
  refused_by(file.Refused(later), "field paths_age has 8 bytes recorded, 12 here", "a field with another size");
  later = rows;
  Row(&later, "previous_lights")->bytes = 128;
  check(file.Refused(later).empty(), "previous_lights longer here: plays");
  Row(&later, "previous_lights")->bytes = 32;
  refused_by(file.Refused(later), "field previous_lights", "previous_lights shorter here");
  later = rows;
  Row(&later, "records")->bytes = 2048;
  refused_by(file.Refused(later), "resource records", "a resource's recorded part with another size");
  // A list's elements: 24 bytes are three of 8 and two of 12.
  later = rows;
  Row(&later, "free_uvs")->bytes = 12;
  refused_by(file.Refused(later), "list free_uvs has other elements (8 bytes recorded, 12 here)", "a list with other elements");
  File uneven = file;
  uneven.fields["free_uvs"].resize(12);
  refused_by(uneven.Refused(rows), "list free_uvs", "a list cut inside an element");
  const auto renumbered = [&](const std::string& line) {
    File changed = file;
    const size_t at = changed.layout.find(line + " 1\n");
    changed.layout.replace(at, line.size() + 2, line + " 2");
    return changed;
  };
  refused_by(renumbered("field paths_age 8").Refused(rows), "field paths_age means something else", "a field with another meaning");
  refused_by(renumbered("resource reuse_data_0 0").Refused(rows), "resource reuse_data_0 means something else", "a resource with another meaning");
  refused_by(renumbered("list free_uvs 8").Refused(rows), "list free_uvs means something else", "a list with another meaning");
  refused_by(renumbered("record mesh_record 48").Refused(rows), "record mesh_record means something else", "a mesh record with another meaning");
  refused_by(renumbered("record set_record 48").Refused(rows), "record set_record means something else", "a set record with another meaning");
  std::string unread;
  later = rows;
  std::erase_if(later, [](const LayoutRow& row) { return row.name == "paths_age"; });
  check(file.Refused(later, &unread).empty() && unread == "field paths_age", "a field this helper has no more: plays, named (field paths_age)");

  // The records.
  later = rows;
  Row(&later, recording::MESH_RECORD)->bytes = 56;
  check(file.Refused(later).empty(), "a mesh record with a new last member: plays");
  Row(&later, recording::MESH_RECORD)->bytes = 40;
  refused_by(file.Refused(later), "record mesh_record", "a mesh record shorter here");
  later = rows;
  Row(&later, recording::MICROMAP_BYTES)->bytes = 32;
  refused_by(file.Refused(later), "record micromap_bytes", "a micromap's sizes with another size");
  struct Wide {
    uint32_t first = 0;
    uint32_t second = 0;
    uint32_t added = 7;
  } const defaults;
  std::deque<std::vector<uint8_t>> kept;
  const std::vector<uint8_t> chunk = {1, 0, 0, 0, 2, 0, 0, 0, 9, 9};
  const auto widened = recording::WidenRecord(chunk, 8, std::as_bytes(std::span(&defaults, 1)), &kept);
  check(std::vector<uint8_t>(widened.begin(), widened.end()) == std::vector<uint8_t>({1, 0, 0, 0, 2, 0, 0, 0, 7, 0, 0, 0, 9, 9}),
        "a shorter record gets the new member's initializer, what follows it stays");
  check(recording::WidenRecord(chunk, 12, std::as_bytes(std::span(&defaults, 1)), &kept).data() == chunk.data() && kept.size() == 1, "a record as long as here: no copy");

  // The files from before the layout chunk.
  File unnamed = file;
  unnamed.layout.clear();
  unnamed.header_layout = recording::UNNAMED_LAYOUT;
  check(unnamed.Refused(rows).empty(), "a file from before 12-22 plays");
  later = rows;
  later.push_back({.name = "step_v_frame", .bytes = 4});
  check(unnamed.Refused(later).empty(), "it plays with a new field here too");
  later = rows;
  Row(&later, "paths_age")->bytes = 12;
  refused_by(unnamed.Refused(later), "field paths_age has 8 bytes recorded", "its field with another size");
  unnamed.header_layout = 0x1234;
  refused_by(unnamed.Refused(rows), "has no names", "a file without names of another layout");

  const uint32_t none = UINT32_MAX;
  const std::array<uint32_t, 4> zeros = {};
  check(recording::FirstValueText("a_frame", std::as_bytes(std::span(&none, 1)), 0) == "a_frame (none)", "a frame's first value reads none");
  check(recording::FirstValueText("lights", std::as_bytes(std::span(zeros)), 4) == "lights (12 of 16 bytes at 0)", "a longer array's rest reads 0");
  std::printf("%s (%d failed)\n", failures == 0 ? "ALL PASSED" : "FAILED", failures);
  return failures == 0 ? 0 : 1;
}
