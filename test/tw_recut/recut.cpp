// A recording's cluster sets for a play of another form (dlaa_helper/rt_recording.h), without a graphics card.
//   recut.exe <recording folder> <out file> --cut keep
// keep: the sets as they are; written is only their first pose, which a recording does not hold (RENODX_TW_PLAY_POSES): of each
// set in state.bin the first instance's block in the first trace request that draws it, bit for bit. An entry: key (8 bytes),
// vertices (4), 0 (4), then 12 bytes a vertex. Sets no request draws are left out and named. The recording is only read.
// <out file>.txt, for rays.py and judge.py, words a line: "request" name, its view-projection's 16 numbers (its draws follow);
// "draw" set, first texel, instances, flags; "pose" set, vertices, first texel (an entry above, from the request it stands under).
#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "src/games/twattila/dlaa_helper/rt_recording.h"

namespace {

namespace bridge = twattila::dlaa_bridge;
namespace recording = twattila::dlaa_helper::recording;

// The first fields of a set's record (rt_d3d12.hpp SetRecord): the same in every recording, an older record is only shorter behind them.
struct SetHead {
  uint64_t key = 0;
  uint64_t generation = 0;
  uint32_t offset = 0;
  uint32_t units = 0;
  uint32_t vertices = 0;
  uint32_t clusters = 0;
};

constexpr uint64_t TEXEL_BYTES = 16;  // the vertex texture's: a corner, then its texture coordinates

// A recording's file, mapped to read.
class File {
 public:
  explicit File(const std::filesystem::path& path) {
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE) throw std::runtime_error("cannot open " + path.string());
    LARGE_INTEGER size = {};
    GetFileSizeEx(file, &size);
    const HANDLE mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
    CloseHandle(file);
    if (mapping != nullptr) {
      view_ = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0);
      CloseHandle(mapping);
    }
    if (view_ == nullptr) throw std::runtime_error("cannot map " + path.string());
    bytes_ = {static_cast<const uint8_t*>(view_), static_cast<size_t>(size.QuadPart)};
    recording::FileHeader header = {};
    if (bytes_.size() < sizeof(header)) throw std::runtime_error("no header: " + path.string());
    std::memcpy(&header, bytes_.data(), sizeof(header));
    if (header.magic != recording::MAGIC || !recording::FormatPlayable(header.format)) throw std::runtime_error("not a recording this build reads: " + path.string());
  }
  File(const File&) = delete;
  File& operator=(const File&) = delete;
  ~File() { UnmapViewOfFile(view_); }

  // Each chunk, up to the end chunk: visit(kind, name, bytes).
  template <typename Visit>
  void Chunks(const Visit& visit) const {
    for (uint64_t at = sizeof(recording::FileHeader);;) {
      recording::ChunkHeader chunk = {};
      if (at + sizeof(chunk) > bytes_.size()) throw std::runtime_error("a recording's file ends without its end chunk");
      std::memcpy(&chunk, bytes_.data() + at, sizeof(chunk));
      at += sizeof(chunk);
      if (chunk.kind == recording::CHUNK_END) return;
      if (chunk.bytes > bytes_.size() || at + chunk.name_bytes + chunk.bytes > bytes_.size()) throw std::runtime_error("a recording's chunk is cut short");
      visit(chunk.kind, std::string_view(reinterpret_cast<const char*>(bytes_.data() + at), chunk.name_bytes), bytes_.subspan(at + chunk.name_bytes, chunk.bytes));
      at += chunk.name_bytes + chunk.bytes;
    }
  }

 private:
  void* view_ = nullptr;
  std::span<const uint8_t> bytes_;
};

// The trace requests in the order they are played: request_<frame>_<index>_trace.bin.
std::vector<std::filesystem::path> TraceRequests(const std::filesystem::path& folder) {
  std::map<std::pair<uint32_t, uint32_t>, std::filesystem::path> ordered;
  for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(folder)) {
    const std::string name = entry.path().filename().string();
    if (!name.starts_with("request_") || !name.ends_with("_trace.bin")) continue;
    std::pair<uint32_t, uint32_t> place;
    const char* end = name.data() + name.size();
    const auto [frame_end, frame_error] = std::from_chars(name.data() + std::string_view("request_").size(), end, place.first);
    if (frame_error != std::errc() || std::from_chars(frame_end + 1, end, place.second).ec != std::errc()) throw std::runtime_error("a request's name: " + name);
    ordered[place] = entry.path();
  }
  std::vector<std::filesystem::path> requests;
  for (auto& [place, path] : ordered) requests.push_back(std::move(path));
  return requests;
}

int Run(const std::filesystem::path& folder, const std::filesystem::path& out) {
  std::map<uint64_t, SetHead> sets;
  uint64_t set_clusters = 0;
  File(folder / "state.bin").Chunks([&](uint32_t kind, std::string_view, std::span<const uint8_t> bytes) {
    if (kind != recording::CHUNK_SET) return;
    SetHead set = {};
    if (bytes.size() < sizeof(set)) throw std::runtime_error("a set's chunk is cut short");
    std::memcpy(&set, bytes.data(), sizeof(set));
    sets[set.key] = set;
    set_clusters += set.clusters;
  });
  std::printf("%zu sets in the state, %llu clusters\n", sets.size(), static_cast<unsigned long long>(set_clusters));

  std::ofstream poses(out, std::ios::binary | std::ios::trunc);
  std::ofstream places(out.string() + ".txt", std::ios::trunc);
  std::map<uint64_t, bool> posed;
  std::map<uint64_t, uint32_t> arrived;  // the sets that came inside a request: their clusters
  uint32_t wrong = 0;
  for (const std::filesystem::path& path : TraceRequests(folder)) {
    const File request(path);
    const auto block = std::make_unique<bridge::Shared>();  // over 1 MB: no room on the stack
    bridge::Shared& shared = *block;
    recording::TextureHeader texture = {};
    std::span<const uint8_t> texels;
    request.Chunks([&](uint32_t kind, std::string_view name, std::span<const uint8_t> bytes) {
      if (kind == recording::CHUNK_BLOCK) {
        uint32_t version = 0;
        if (!recording::BlockFitsItsVersion(bytes, &version)) throw std::runtime_error("a request's block is shorter than its version's");
        std::memcpy(&shared, bytes.data(), std::min(bytes.size(), sizeof(shared)));
      } else if (kind == recording::CHUNK_TEXTURE && name == "vertices") {
        std::memcpy(&texture, bytes.data(), sizeof(texture));
        texels = bytes.subspan(sizeof(texture));
      }
    });
    if (texture.row_bytes != texture.width * TEXEL_BYTES) throw std::runtime_error("the vertex texture's rows are not whole");
    for (uint32_t index = 0; index < shared.rt_new_set_count; ++index) {
      const bridge::RtClusterSet& set = shared.rt_new_sets[index];
      arrived[set.key] = set.clusters;
    }
    places << "request " << path.filename().string();
    for (const float value : shared.rt_view_projection) places << std::format(" {:.9g}", value);
    places << '\n';
    uint64_t asked = 0;
    uint64_t unposed = 0;
    for (uint32_t index = 0; index < shared.rt_compact_count; ++index) {
      const bridge::RtCompactDraw& draw = shared.rt_compact[index];
      places << std::format("draw {:016X} {} {} {}\n", draw.set, draw.first_vertex, draw.instances, draw.flags);
      const auto set = sets.find(draw.set);
      if (set == sets.end()) {
        const auto late = arrived.find(draw.set);
        const uint64_t clusters = (late != arrived.end()) ? uint64_t{late->second} * draw.instances : 0;
        asked += clusters;
        unposed += clusters;
        if (late == arrived.end()) {
          std::printf("draw %u of %s: set %016llX is nowhere\n", index, path.filename().string().c_str(), static_cast<unsigned long long>(draw.set));
        }
        continue;
      }
      asked += uint64_t{set->second.clusters} * draw.instances;
      if (posed.contains(draw.set) || draw.instances == 0) continue;
      const uint64_t skipped = uint64_t{texture.first_row} * texture.width;
      const uint64_t begin = (draw.first_vertex - skipped) * TEXEL_BYTES;
      if (draw.first_vertex < skipped || begin + (set->second.vertices * TEXEL_BYTES) > texels.size()) {
        std::printf("FAIL: set %016llX is drawn from texels the request does not hold\n", static_cast<unsigned long long>(draw.set));
        ++wrong;
        continue;
      }
      const std::array<uint32_t, 2> size = {set->second.vertices, 0};
      poses.write(reinterpret_cast<const char*>(&draw.set), sizeof(draw.set));
      poses.write(reinterpret_cast<const char*>(size.data()), sizeof(size));
      for (uint32_t vertex = 0; vertex < set->second.vertices; ++vertex) {
        poses.write(reinterpret_cast<const char*>(texels.data() + begin + (vertex * TEXEL_BYTES)), 12);
      }
      places << std::format("pose {:016X} {} {}\n", draw.set, set->second.vertices, draw.first_vertex);
      posed[draw.set] = true;
    }
    std::printf("%s: %u draws, %llu clusters asked, %llu of sets that came inside a request (%.3f %%)\n", path.filename().string().c_str(), shared.rt_compact_count,
                static_cast<unsigned long long>(asked), static_cast<unsigned long long>(unposed), (asked != 0) ? 100. * static_cast<double>(unposed) / static_cast<double>(asked) : 0.);
  }
  for (const auto& [key, set] : sets) {
    if (!posed.contains(key)) {
      std::printf("not drawn: %016llX (%u clusters)\n", static_cast<unsigned long long>(key), set.clusters);
    }
  }
  poses.close();
  places.close();
  if (poses.fail() || places.fail()) throw std::runtime_error("the pose file could not be written");
  std::printf("%s: poses for %zu of %zu sets\n", (wrong == 0 && !posed.empty()) ? "ok" : "FAIL", posed.size(), sets.size());
  return (wrong == 0 && !posed.empty()) ? 0 : 1;
}

}  // namespace

int wmain(int count, wchar_t** arguments) {
  if (count != 5 || std::wstring_view(arguments[3]) != L"--cut" || std::wstring_view(arguments[4]) != L"keep") {
    std::printf("recut <recording folder> <out file> --cut keep\n");
    return 2;
  }
  try {
    return Run(arguments[1], arguments[2]);
  } catch (const std::exception& error) {
    std::printf("FAIL: %s\n", error.what());
    return 1;
  }
}
