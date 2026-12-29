/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <windows.h>

#include <bcrypt.h>

#include <array>
#include <cassert>
#include <climits>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string_view>

#include "../dlaa_bridge.h"

#pragma comment(lib, "bcrypt.lib")

// The bridge recorder's files (tests only: the recorder build's rt_d3d12.hpp writes them, the GPU harness's player reads
// the requests back into its shared textures). A recording's folder holds state.bin (the helper's scene, histories and
// learned values between two frames), request_<frame>_<index>.bin (a request as the helper ran it: its block, its new
// cluster sets' data, the inputs that changed since the request before), output_<frame>_<index>.bin (its outputs as the
// helper left them) and digest_<frame>.txt (the scene its trace built). Each file: a FileHeader, then chunks (a
// ChunkHeader, its name, its bytes) up to CHUNK_END.
namespace twattila::dlaa_helper::recording {

constexpr uint32_t MAGIC = 0x43525754;  // "TWRC"
// The files' own layout; the snapshot's fields are checked one by one by their names and sizes (FileHeader::layout).
// (Since 12-22 a state.bin names them itself: CHUNK_LAYOUT.)
// Format 2 (recdi_1213): Path-Traced Torch Light's DI request (request 4, request_<frame>_<index>_di.bin) and, while the
// addon asks it (RT_DI_LIGHTS), the light surface and the two DI textures (rt_d3d12.hpp RecordRequest), so a player opens
// them as the addon's and the unified mode's primary runs as live. A format-1 player refuses format 2 (it would play a DI
// request as a Light Bounce request); a format-2 player plays format 1, and refuses a trace that asks DI on a recording
// without them, in a play and in a resident (PlayRequest).
// "Plays as live" means the same pattern, not the same frames: a play's first frame runs the hybrid (the unified mode's
// pipeline worker starts at the first trace that asks for the mode), its DI history starts cold (state.bin holds no DI
// rows) and the unified GI enters with its entry reset. The frame_3 recording's play waits at frame 3 and enters at 4,
// where the live frame 3 was in the mode since frame 1. A comparison of a play with the recording's own outputs skips
// the first played frame, or compares held frames (RENODX_TW_PLAY_HOLD).
// Format 3 (rec_crop_1218): a per-pixel plane recorded below DLAA holds only its rendered top-left (CHUNK_TEXTURE_CROP),
// so a take at a lower render scale holds that many more frames. A file is format 3 only when it holds such a chunk;
// every other file is written as WHOLE_FORMAT, its layout as before, so older players and readers still read a take
// recorded at DLAA. A format-2 player refuses format 3 (it would leave the cropped inputs out).
// Format 4: the materials at the rays' hits, of what is placed and of what moves (dlaa_bridge.h v77, v78, v94) while the rays read them: in state.bin what the
// helper keeps of them, in a trace's file what the add-on sent with it (rt_d3d12.hpp). A file is format 4 only when it holds some of
// them. A format-3 player refuses it (its rays would hit the mean colours).
constexpr uint32_t CROP_FORMAT = 3;       // the first with a CHUNK_TEXTURE_CROP
constexpr uint32_t MATERIALS_FORMAT = 4;  // the first with the hits' materials
constexpr uint32_t FORMAT = MATERIALS_FORMAT;  // the newest that this helper reads
constexpr uint32_t WHOLE_FORMAT = 2;
constexpr uint32_t OLDEST_FORMAT = 1;
[[nodiscard]] constexpr bool FormatPlayable(uint32_t format) { return format >= OLDEST_FORMAT && format <= FORMAT; }
// The oldest recorded block an edit may lift to a newer field's version (rt_serve.h ApplyField; the player refuses
// older): every Shared field past v31's block reads its absent value as its default initializer. A conservative floor
// (the lab recordings' version): no v31 field is known to break a lift from v30 either (rt_light_tile_row and
// rt_grass_range read 0 below v31, their initializers; rt_lights_more / rt_light_colours_more hold lights past
// RT_MAX_LIGHTS, which a v30 block cannot count).
constexpr uint32_t OLDEST_LIFTED_VERSION = 31;

// A request's recorded block is playable when it holds its own version's bytes (`version`: its first word; under 4
// bytes v0, refused). Its own, not the first request's: a dump's kind-scoped newer-field edit (rt_serve.h ParseField,
// e.g. "rt_restir_flags@bounce") records that kind's blocks at the lifted version and the others at the recording's.
// A block without its version field would keep Shared's default (this helper's) and lift itself (PlayRequest); one
// shorter than its own version's would read the rest as default initializers.
inline bool BlockFitsItsVersion(std::span<const uint8_t> block, uint32_t* version) {
  *version = 0;
  if (block.size() >= sizeof(*version)) {
    std::memcpy(version, block.data(), sizeof(*version));
  }
  return block.size() >= dlaa_bridge::SharedBytes(*version);
}

struct FileHeader {
  uint32_t magic = MAGIC;
  uint32_t format = WHOLE_FORMAT;  // the highest of what the file holds: CROP_FORMAT, MATERIALS_FORMAT
  // dlaa_bridge::VERSION of the helper that wrote it; a player of a later bridge plays it as it answers an older addon
  // (OLDEST_VERSION on: all requests at the first one's block version, the fields past that version's block absent;
  // a request whose block a newer field's edit changed plays at that field's version, rt_serve.h ApplyField, the newer
  // fields it did not edit at their default initializers (their absent values; only from OLDEST_LIFTED_VERSION on).
  // Every request's block is at least its own version's size (the player refuses a shorter one).
  uint32_t bridge_version = 0;
  uint32_t shared_bytes = 0;    // the writing helper's sizeof(dlaa_bridge::Shared), not a request's CHUNK_BLOCK bytes
  uint64_t layout = 0;          // a hash of the snapshot's field names and sizes (state.bin)
  uint32_t frame = 0;           // the request's frame (state.bin: the first recorded frame)
  uint32_t request = 0;         // 1 trace, 2 Light Bounce, 3 reflections, 4 DI (format 2; state.bin: 0)
  char helper[64] = {};         // the writing helper's build (its exe's time stamp and size)
};

enum ChunkKind : uint32_t {
  CHUNK_END,
  CHUNK_BLOCK,    // the request's dlaa_bridge::Shared as the helper read it
  CHUNK_SETS,     // its new cluster sets' data (the second mapping from its start)
  CHUNK_TEXTURE,  // a TextureHeader, then each subresource's rows packed
  CHUNK_BUFFER,   // a BufferHeader, then its bytes
  CHUNK_FIELD,    // a snapshot field's bytes
  CHUNK_MESH,     // a static mesh (rt_d3d12.hpp's recorder)
  CHUNK_SET,      // a cluster set
  CHUNK_NOTE,     // text: why a snapshot was refused, what a request left out
  // Format 3: a uint32_t `columns`, then a CHUNK_TEXTURE's bytes of the texture's top-left `columns` x `rows`: its
  // TextureHeader the whole texture's (width x height its real size, one subresource, first_row 0) but `rows` the
  // recorded rows and `row_bytes` one recorded row's (`columns` texels), then the rows packed.
  CHUNK_TEXTURE_CROP,
  // An output file's chunk in hash form (a play's RENODX_TW_PLAY_OUTPUTS=hash; d_r1966_1217.md 6.4): the SHA-256 of the
  // payload the chunk has raw (its TextureHeader or BufferHeader and a crop's `columns` included), HASH_BYTES, under the
  // chunk's name; under CACHE_MAP the own cache's four chunks as one map (rt_d3d12.hpp WriteRecordingFile).
  CHUNK_HASH,
  // A compare-mode play's chunk (RENODX_TW_PLAY_COMPARE=<base play>; 6.4): a WordCount against the base play's raw chunk
  // of this name in its file of this name (rec_compare.py's words over the whole payload), under the chunk's name.
  CHUNK_COUNT,
  // state.bin's own fields, resources and records by name: text (rt_recording_layout.h). A helper before 12-22 skips it.
  CHUNK_LAYOUT,
  // Torch and Fire Lights "All" (bridge v46): the frame's whole list of torches as sent, dlaa_bridge.h RtLight after RtLight, in the
  // file of the frame's first request. Without it a play has the block's 128 alone.
  CHUNK_LIGHTS,
  // The masks of alpha-tested draws that are new or changed with this request (bridge v74): RecordedMask after RecordedMask, each
  // one's texture a CHUNK_TEXTURE "mask_<id>" with its mips from `first_mip` on. Before v74: the atlas.
  CHUNK_MASKS,
};
static_assert(CHUNK_LAYOUT == 12 && CHUNK_LIGHTS == 13 && CHUNK_MASKS == 14);  // the recordings' numbers

struct RecordedMask {
  uint32_t id = 0;    // hit_textures.h
  uint32_t view = 0;  // DXGI_FORMAT
  uint32_t width = 0;  // the game's texture's
  uint32_t height = 0;
  uint32_t mips = 0;
  uint32_t first_mip = 0;
};

constexpr uint64_t HASH_BYTES = 32;
using Digest = std::array<uint8_t, HASH_BYTES>;  // a SHA-256: a CHUNK_HASH's bytes
constexpr std::string_view CACHE_MAP = "cache_map";

// A CHUNK_COUNT's bytes: the 4-byte words that differ (a length apart counts as differing words) and the longer payload's.
struct WordCount {
  uint64_t differing = 0;
  uint64_t words = 0;
};
static_assert(sizeof(WordCount) == 16);

// The SHA-256 (BCrypt's) of `bytes`, or with `order` of its `part_bytes`-long parts in that order, fed one by one (the
// digest of a copy of them in that order, without the copy: CACHE_MAP's sorted rows, rt_d3d12.hpp WriteRecordingFile): a
// CHUNK_HASH's bytes, rt_serve.h's Sha256. Empty: BCrypt failed. Here, not in rt_d3d12.hpp: a line added there before the
// helper's code would move the line numbers its release build holds (std::source_location, assert), and the release exe
// would no longer be byte-equal.
inline std::optional<Digest> Sha256Digest(std::span<const uint8_t> bytes, std::span<const size_t> order = {}, size_t part_bytes = 0) {
  BCRYPT_ALG_HANDLE algorithm = nullptr;
  if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0))) return std::nullopt;
  BCRYPT_HASH_HANDLE hash = nullptr;
  bool hashed = BCRYPT_SUCCESS(BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0));
  const auto feed = [&](std::span<const uint8_t> part) {
    assert(part.size() <= ULONG_MAX);  // BCryptHashData's length
    hashed = hashed && BCRYPT_SUCCESS(BCryptHashData(hash, const_cast<PUCHAR>(part.data()), static_cast<ULONG>(part.size()), 0));
  };
  if (order.empty()) {
    feed(bytes);
  }
  for (const size_t part : order) {
    feed(bytes.subspan(part * part_bytes, part_bytes));
  }
  Digest digest = {};
  hashed = hashed && BCRYPT_SUCCESS(BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0));
  if (hash != nullptr) {
    BCryptDestroyHash(hash);
  }
  BCryptCloseAlgorithmProvider(algorithm, 0);
  if (!hashed) return std::nullopt;
  return digest;
}

struct ChunkHeader {
  uint32_t kind = CHUNK_END;
  uint32_t name_bytes = 0;
  uint64_t bytes = 0;  // past the name
};

// A texture's or its top rows' (the vertex texture's rows a trace read), as D3D12 describes it; its subresources' rows
// packed one after the other.
struct TextureHeader {
  uint32_t format = 0;  // DXGI_FORMAT
  uint32_t width = 0;
  uint32_t height = 0;  // the whole texture's
  uint32_t slices = 0;  // subresources (the atlas: RT_ATLAS_SLICES x its mips)
  uint32_t row_bytes = 0;  // the first subresource's
  uint32_t first_row = 0;
  uint32_t rows = 0;  // the first subresource's recorded rows from first_row
  uint32_t mips = 0;
};

struct BufferHeader {
  uint64_t bytes = 0;   // the buffer's
  uint64_t offset = 0;  // the recorded part's start
};

// What a recording's SHaRC voxels hold (rt_sharc.hlsli), a CHUNK_FIELD named SHARC_CONTENT beside its buffers. A
// recording without it is older than 12-22: the default values. A player whose voxels hold something else leaves the
// recorded ones out and starts with an empty cache.
constexpr std::string_view SHARC_CONTENT = "sharc_content";
enum SharcNormal : uint32_t {  // the key's normal
  SHARC_NORMAL_TRIANGLE,
  SHARC_NORMAL_LEAVES_ONE,  // the triangle's, all leaves under one (Leaves Share Cells)
};
enum SharcLight : uint32_t {
  SHARC_LIGHT_WHOLE,  // all light leaving the surface
  SHARC_LIGHT_LATER,  // only what came by later bounces (RTX Remix's)
};
struct SharcContent {
  uint32_t normal = SHARC_NORMAL_TRIANGLE;
  uint32_t light = SHARC_LIGHT_WHOLE;
  uint32_t demodulated = 0;  // 1: the surface's colour taken out
  float scene_scale = 35.f;  // the voxels' size (rt_camera.hlsli sharc_scene_scale)
  uint32_t hit_materials = 0;  // 1: the light of the hits' own materials. Last: a recording from before 12-26 ends in front of it
  bool operator==(const SharcContent&) const = default;
};

}  // namespace twattila::dlaa_helper::recording
