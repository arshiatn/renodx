/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */
// Far trees 7b (R-2584), the helper's own half (rt_d3d12.hpp): a real helper (its recorder build) over the real bridge at 640 x 360, a ground
// and a plate under the sun, and the add-on's block played here with two small trees: a bare trunk, and one with leaves whose picture comes
// through the add-on's page writer. No game, no pack. Bars, written before any run:
//   picture a | b | block   400 requests with the sun's shadow and the rays' AO, a hash of both pictures each. `a` and `b` never have a block,
//           `block` has it from request 8 on: both trees are baked before the end, and every request that `a` and `b` answer alike
//           (99 % of them at least) has the same pictures with the bakes beside it: nothing of a bake's lists stays behind for the frame's own.
//   scene   Both trees baked within 12 requests of the first one's STATE_READ, each waited for. One request with rt_kept_frames 1 (a new
//           scene): both states NONE right after it, the log says that no cards stand; baked again within 12.
//   undrawn Baked, then 4,000 requests with rt_kept_frames 3,600 in which nothing places a card: the states say BAKED and the cards stand. Then
//           one request that places the leafy tree's cards sunward of the camera: its shadow is in that same request's picture (the mean sun
//           falls by 0.2 at least), and gone in the next one without RT_SCENE_CARDS (within 0.02 of before).
//   record  Two frames with the leafy tree's cards placed are recorded (RENODX_TW_RECORD, renodx_record_now) and played by the same program with
//           no game: the play ends with exit 0, its log says that both trees' cards stand, and the last frame's sun and AO are the live
//           helper's, byte for byte. VOID unless the placed cards darken the ground (as in `undrawn`). Planted in the take, each must end the play
//           with "far trees could not be baked again" and its own reason: the leafy tree's data 16 bytes shorter; its leaves under a number that
//           was not recorded.
//   all     (all_parts.hpp) The cards beside the hits' materials, water, a torch and the paths with NVIDIA's denoiser pair, another size, a new scene.
//   All with no message of D3D12's debug layer where RENODX_TW_D3D12_DEBUG asks for it (picture, scene and all in run.ps1).
// Planted faults, by RENODX_TW_TEST_TREE_CARDS in the helper: `fault=states` (scene: the add-on is not told that the cards went) and
// `fault=sweep` (undrawn: the cards go with the unseen meshes), and `fault=heaps`
// (all: a step of a bake leaves the frame's list without the masks' samplers and with the first table; the layer has to say it).
// As addon.cpp: without it the bridge makes no mapping for the materials.
#define TWATTILA_HIT_MATERIALS

#include "../no_dialogs.hpp"

#include <d3d11_4.h>
#include <dxgi1_6.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "src/games/twattila/dlaa_bridge.hpp"
#include "src/games/twattila/dlaa_helper/rt_recording.h"
#include "src/games/twattila/hit_texture_pages.hpp"
#include "src/games/twattila/rt_material_forms.h"
#include "src/games/twattila/tree_species.h"
#include "test/tw_helper_log.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "TW tree cards helper test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }

namespace {
namespace bridge_api = twattila::dlaa_bridge;
namespace hit = twattila::hit_textures;
namespace trees = twattila::tree_species;
namespace recording = twattila::dlaa_helper::recording;
using Microsoft::WRL::ComPtr;

constexpr UINT WIDTH = 640;
constexpr UINT HEIGHT = 360;
constexpr float PIXEL = 0.01f;  // metres
constexpr uint32_t PICTURE_REQUESTS = 400;
constexpr uint32_t BLOCK_FROM = 8;
constexpr uint32_t UNDRAWN_REQUESTS = 4000;
constexpr uint32_t KEPT_FRAMES = 3600;
constexpr uint32_t BAKE_REQUESTS = 12;
constexpr uint32_t START_MS = 240000;  // the debug layer on a full PC took over a minute (12-24); no bar
constexpr uint32_t CARD_ROWS = 12;  // texel of the bridge's corners: behind the scene's own
constexpr uint32_t WARM_UP = 60;  // before the block in `scene`: the leaves' picture is on the card by then

int failures = 0;
[[noreturn]] void End(const std::string& what) {
  std::printf("END: %s\n", what.c_str());
  std::fflush(stdout);
  std::_Exit(3);
}
void Need(HRESULT result, const char* what) {
  if (FAILED(result)) End(what);
}
void Check(bool right, const std::string& what) {
  std::printf("%s %s\n", right ? "ok  " : "FAIL", what.c_str());
  failures += right ? 0 : 1;
}

struct Tree {
  trees::Head head;
  std::vector<std::array<float, 3>> places;
  std::vector<trees::Attributes> attributes;
  std::vector<uint32_t> indices;
  std::vector<uint8_t> materials;
  std::vector<uint8_t> corner_crowns;

  void Quad(const std::array<std::array<float, 3>, 4>& corners, uint8_t material) {
    constexpr uint32_t ONE = 0x3C00;                          // a half float's 1
    constexpr std::array<uint32_t, 4> UVS = {0u, ONE, ONE | (ONE << 16u), ONE << 16u};
    constexpr uint32_t UP = 32767u | (65534u << 16u);         // the normal (0, 1, 0)
    const auto first = static_cast<uint32_t>(places.size());
    for (size_t corner = 0; corner < corners.size(); ++corner) {
      places.push_back(corners[corner]);
      attributes.push_back({.normal = UP, .uv = UVS[corner]});
    }
    for (const uint32_t corner : {0u, 1u, 2u, 0u, 2u, 3u}) indices.push_back(first + corner);
    materials.insert(materials.end(), 2, material);
    corner_crowns.insert(corner_crowns.end(), 6, 0);  // the leaves have one band
  }
};

// A trunk of 0.6 x 4 x 0.6 m; with leaves six crossed squares of 5 m above it.
Tree MakeTree(uint32_t species, bool leaves) {
  Tree tree;
  constexpr float SIDE = 0.3f;
  constexpr float TOP = 4.f;
  constexpr std::array<std::array<float, 2>, 5> ROUND = {{{-SIDE, -SIDE}, {SIDE, -SIDE}, {SIDE, SIDE}, {-SIDE, SIDE}, {-SIDE, -SIDE}}};
  for (size_t side = 0; side < 4; ++side) {
    const auto& [x0, z0] = ROUND[side];
    const auto& [x1, z1] = ROUND[side + 1];
    tree.Quad({{{x0, 0.f, z0}, {x1, 0.f, z1}, {x1, TOP, z1}, {x0, TOP, z0}}}, 0);
  }
  tree.Quad({{{-SIDE, TOP, -SIDE}, {SIDE, TOP, -SIDE}, {SIDE, TOP, SIDE}, {-SIDE, TOP, SIDE}}}, 0);
  tree.head.trunk_triangles = static_cast<uint32_t>(tree.indices.size() / 3);
  if (leaves) {
    for (const float at : {-1.f, 1.f}) {
      tree.Quad({{{-2.5f, 3.f, at}, {2.5f, 3.f, at}, {2.5f, 8.f, at}, {-2.5f, 8.f, at}}}, 1);
      tree.Quad({{{at, 3.f, -2.5f}, {at, 3.f, 2.5f}, {at, 8.f, 2.5f}, {at, 8.f, -2.5f}}}, 1);
      tree.Quad({{{-2.5f, 5.5f + at, -2.5f}, {2.5f, 5.5f + at, -2.5f}, {2.5f, 5.5f + at, 2.5f}, {-2.5f, 5.5f + at, 2.5f}}}, 1);
    }
  }
  tree.head.tree = species;
  tree.head.species = species;
  tree.head.vertices = static_cast<uint32_t>(tree.places.size());
  tree.head.indices = static_cast<uint32_t>(tree.indices.size());
  tree.head.box_low.fill(std::numeric_limits<float>::max());
  tree.head.box_high.fill(std::numeric_limits<float>::lowest());
  for (const auto& place : tree.places) {
    for (size_t axis = 0; axis < 3; ++axis) {
      tree.head.box_low[axis] = std::min(tree.head.box_low[axis], place[axis]);
      tree.head.box_high[axis] = std::max(tree.head.box_high[axis], place[axis]);
    }
  }
  tree.head.barks = 1;
  tree.head.bands = leaves ? 1 : 0;
  tree.head.uv_a_metre = {1.f, 0.f, 0.f, 0.2f};
  tree.head.band_crowns[0] = 0.5f;
  return tree;
}

std::string HelperFolder() {
  std::string path(MAX_PATH, '\0');
  path.resize(GetModuleFileNameA(nullptr, path.data(), MAX_PATH));
  return path.substr(0, path.find_last_of("\\/") + 1);
}

struct Host {
  ComPtr<ID3D11Device> device;
  ComPtr<ID3D11DeviceContext> context;
  std::array<ComPtr<ID3D11Texture2D>, 2> staging;  // the sun's shadow, the AO
  ComPtr<ID3D11ShaderResourceView> leaves;
  hit::PageWriter writer;
  std::array<bridge_api::RtCapture, 1> captures = {{{.key = 11, .first_vertex = 0, .vertex_count = 12, .flags = bridge_api::RT_DYNAMIC}}};
  std::array<Tree, 2> own = {MakeTree(1, false), MakeTree(2, true)};
  HANDLE mapping = nullptr;
  trees::Block* block = nullptr;
  uint32_t frame = 0;

  void Create() {
    ComPtr<IDXGIFactory6> factory;
    ComPtr<IDXGIAdapter1> adapter;
    Need(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "factory");
    Need(factory->EnumAdapterByGpuPreference(0, DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE, IID_PPV_ARGS(&adapter)), "adapter");
    constexpr D3D_FEATURE_LEVEL LEVEL = D3D_FEATURE_LEVEL_11_0;
    Need(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, &LEVEL, 1, D3D11_SDK_VERSION, &device, nullptr, &context), "D3D11 device");
    static hit::PageWriter* filled = &writer;
    bridge_api::fill_trace.store([] { filled->Fill(); });
    bridge_api::first_answer_ms = 60000;
    if (!bridge_api::Prepare(device.Get(), WIDTH, HEIGHT, false, true)) End("the bridge");
    auto& bridge = bridge_api::bridge;
    for (const ULONGLONG until = GetTickCount64() + START_MS; std::atomic_ref(bridge.shared->ready).load() != bridge_api::READY_WARMED; Sleep(20)) {
      if (GetTickCount64() > until || WaitForSingleObject(bridge.process, 0) != WAIT_TIMEOUT) End(std::format("the helper was not ready in {} s", START_MS / 1000));
    }

    // The leaves: 64 x 64 of BC3, every second block of 4 x 4 a hole.
    std::vector<std::array<uint32_t, 4>> blocks(16 * 16);
    for (uint32_t index = 0; index < blocks.size(); ++index) blocks[index] = {(((index % 16) + (index / 16)) % 2 == 0 ? 0xFFFFu : 0u), 0u, 0xFFFFFFFFu, 0u};
    const D3D11_TEXTURE2D_DESC picture = {.Width = 64, .Height = 64, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_BC3_UNORM,
                                          .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = blocks.data(), .SysMemPitch = 16 * 16};
    ComPtr<ID3D11Texture2D> texture;
    Need(device->CreateTexture2D(&picture, &data, &texture), "the leaves");
    Need(device->CreateShaderResourceView(texture.Get(), nullptr, &leaves), "the leaves' view");

    // The camera 5 m above the ground's middle, looking down; the sun aslant; a plate 1.5 m high.
    constexpr float EYE = 5.f;
    constexpr float NEAR_PLANE = 0.1f;
    constexpr std::array<float, 2> MIDDLE = {WIDTH * PIXEL / 2.f, HEIGHT * PIXEL / 2.f};
    view_projection = {EYE / MIDDLE[0], 0.f, 0.f, -EYE, 0.f, 0.f, -EYE / MIDDLE[1], EYE, 0.f, -1.f, 0.f, EYE - NEAR_PLANE, 0.f, -1.f, 0.f, EYE};
    std::vector<std::array<float, 4>> positions(size_t{WIDTH} * HEIGHT);
    for (uint32_t y = 0; y < HEIGHT; ++y) {
      for (uint32_t x = 0; x < WIDTH; ++x) positions[(size_t{y} * WIDTH) + x] = {(static_cast<float>(x) + 0.5f) * PIXEL, 0.f, (static_cast<float>(y) + 0.5f) * PIXEL, EYE};
    }
    context->UpdateSubresource(bridge.rt_positions.texture.Get(), 0, nullptr, positions.data(), WIDTH * 16, 0);
    const std::array<std::array<float, 4>, 2> sun = {{{0.48f, 0.8f, 0.36f, 1.f}, {MIDDLE[0], EYE, MIDDLE[1], 1.f}}};
    constexpr D3D11_BOX SUN_BOX = {0, 0, 0, 2, 1, 1};
    context->UpdateSubresource(bridge.rt_sun.texture.Get(), 0, &SUN_BOX, sun.data(), 32, 0);
    std::vector<std::array<float, 4>> corners;
    const auto quad = [&](float x0, float z0, float x1, float z1, float y) {
      for (const auto& [x, z] : {std::pair{x0, z0}, {x1, z0}, {x1, z1}, {x0, z0}, {x1, z1}, {x0, z1}}) corners.push_back({x, y, z, 1.f});
    };
    quad(-50.f, -50.f, 50.f, 50.f, 0.f);
    quad(MIDDLE[0] - 1.f, MIDDLE[1] - 0.6f, MIDDLE[0] + 1.f, MIDDLE[1] + 0.6f, 1.5f);
    // The leafy tree's rows, whole: its leaves, 5.5 m up, stand between the picture's middle and the sun.
    if (corners.size() != CARD_ROWS) End("the scene's corners");
    corners.insert(corners.end(), {{1.f, 0.f, 0.f, MIDDLE[0] + 3.3f}, {0.f, 1.f, 0.f, 0.f}, {0.f, 0.f, 1.f, MIDDLE[1] + 2.475f}, {0.f, 0.f, 0.f, 0.f}});
    const D3D11_BOX corner_box = {0, 0, 0, static_cast<UINT>(corners.size()), 1, 1};
    context->UpdateSubresource(bridge.rt_vertices.texture.Get(), 0, &corner_box, corners.data(), bridge_api::RT_TRANSFER_WIDTH * 16, 0);

    MakeStaging();
  }
  // For the pictures of the set that stands now.
  void MakeStaging() {
    const auto& bridge = bridge_api::bridge;
    const std::array<ID3D11Texture2D*, 2> pictures = {bridge.rt_visibility.texture.Get(), bridge.rt_ambient.texture.Get()};
    for (size_t index = 0; index < pictures.size(); ++index) {
      D3D11_TEXTURE2D_DESC desc = {};
      pictures[index]->GetDesc(&desc);
      desc.Usage = D3D11_USAGE_STAGING;
      desc.BindFlags = 0;
      desc.MiscFlags = 0;
      desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
      Need(device->CreateTexture2D(&desc, nullptr, staging[index].ReleaseAndGetAddressOf()), "a picture to read");
    }
  }
  std::array<float, 16> view_projection = {};

  void OpenBlock() {
    mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, sizeof(trees::Block), trees::BlockName(GetCurrentProcessId()).c_str());
    block = (mapping != nullptr) ? static_cast<trees::Block*>(MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(trees::Block))) : nullptr;
    if (block == nullptr) End("the trees' block");
    // The version last: the helper takes no block before it.
    std::atomic_ref(block->version).store(trees::BLOCK_VERSION, std::memory_order_release);
  }
  [[nodiscard]] uint32_t State(size_t tree) const { return std::atomic_ref(block->states[tree]).load(std::memory_order_acquire); }
  [[nodiscard]] bool BothAre(trees::State state) const { return State(0) == state && State(1) == state; }

  // What goes before a request: the leaves' picture and a tree, only at STATE_NONE (tree_species.hpp Send).
  void SendTree() {
    const uint32_t picture = writer.Use(leaves.Get(), hit::DEFINE_KEEP_TOP);
    if (picture == HIT_TEXTURE_NONE) End("the leaves have no number");
    if (!writer.Keep(picture)) End("the leaves are not kept");
    writer.Write(context.Get());
    if (block != nullptr && std::atomic_ref(block->taken).load(std::memory_order_acquire) == block->sent) {
      for (size_t index = 0; index < own.size(); ++index) {
        if (State(index) != trees::STATE_NONE) continue;
        const Tree& tree = own[index];
        block->head = tree.head;
        block->head.leaf_texture = (tree.head.bands != 0 ? picture : 0u);
        uint8_t* data = block->data.data();
        const auto put = [&data](const auto& values) {
          std::memcpy(data, values.data(), std::span(values).size_bytes());
          data += std::span(values).size_bytes();
        };
        put(tree.places);
        put(tree.attributes);
        put(tree.indices);
        put(tree.materials);
        put(tree.corner_crowns);
        std::atomic_ref(block->sent).fetch_add(1, std::memory_order_release);
        break;
      }
    }
  }
  // One request that the helper answered.
  void Request(uint32_t kept_frames, bool with_card = false) {
    SendTree();
    const std::array<bridge_api::RtPlacement, 1> placed = {{{.key = trees::CardMeshKey(own[1].head.species), .first_vertex = CARD_ROWS, .instances = 1, .flags = bridge_api::RT_PLACE_CARD}}};
    const ULONGLONG until = GetTickCount64() + 60000;
    while (!bridge_api::TraceScene(context.Get(), {.flags = bridge_api::RT_SUN_SHADOWS | bridge_api::RT_AMBIENT_OCCLUSION | bridge_api::RT_DETAILS | bridge_api::RT_MICROMAPS,
                                                   .kept_frames = kept_frames, .frame = frame + 1, .width = WIDTH, .height = HEIGHT, .captures = captures,
                                                   .view_projection = view_projection, .placements = std::span(placed).first(with_card ? 1 : 0),
                                                   .scene_flags = with_card ? bridge_api::RT_SCENE_CARDS : 0u})) {
      if (bridge_api::bridge.failed) End(bridge_api::bridge.status);
      if (GetTickCount64() > until) End("no answer in 60 s");
      Sleep(20);
    }
    ++frame;
    writer.Present();
  }
  // The pictures of the last request (it waits for them): a hash of both.
  uint64_t Look() {
    context->CopyResource(staging[0].Get(), bridge_api::bridge.rt_visibility.texture.Get());
    context->CopyResource(staging[1].Get(), bridge_api::bridge.rt_ambient.texture.Get());
    uint64_t hash = 14695981039346656037ull;
    for (const auto& texture : staging) {
      D3D11_MAPPED_SUBRESOURCE mapped = {};
      Need(context->Map(texture.Get(), 0, D3D11_MAP_READ, 0, &mapped), "a picture");
      for (UINT row = 0; row < HEIGHT; ++row) {
        for (const uint8_t byte : std::span(static_cast<const uint8_t*>(mapped.pData) + (size_t{row} * mapped.RowPitch), WIDTH)) hash = (hash ^ byte) * 1099511628211ull;
      }
      context->Unmap(texture.Get(), 0);
    }
    return hash;
  }
  // The last request's mean sun over the picture (it waits for it).
  double Sun() {
    context->CopyResource(staging[0].Get(), bridge_api::bridge.rt_visibility.texture.Get());
    D3D11_TEXTURE2D_DESC desc = {};
    staging[0]->GetDesc(&desc);
    if (desc.Format != DXGI_FORMAT_R8_UNORM && desc.Format != DXGI_FORMAT_R8_TYPELESS) End("the sun's picture is not one byte a pixel");
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    Need(context->Map(staging[0].Get(), 0, D3D11_MAP_READ, 0, &mapped), "the sun's picture");
    uint64_t sum = 0;
    for (UINT row = 0; row < HEIGHT; ++row) {
      for (const uint8_t byte : std::span(static_cast<const uint8_t*>(mapped.pData) + (size_t{row} * mapped.RowPitch), WIDTH)) sum += byte;
    }
    context->Unmap(staging[0].Get(), 0);
    return static_cast<double>(sum) / (255. * WIDTH * HEIGHT);
  }
  // Requests, each waited for, until both trees are baked; how many came after the first tree was read. 0: not in a minute.
  uint32_t Bake() {
    uint32_t after = 0;
    for (const ULONGLONG until = GetTickCount64() + 60000; GetTickCount64() < until; Sleep(after == 0 ? 10 : 0)) {
      Request(KEPT_FRAMES);
      Look();
      if (after != 0 || State(0) != trees::STATE_NONE) ++after;
      if (BothAre(trees::STATE_BAKED)) return after;
      if (State(0) == trees::STATE_REFUSED || State(1) == trees::STATE_REFUSED) break;
    }
    return 0;
  }
};

#include "./all_parts.hpp"

std::vector<std::string> Lines(const std::string& path) {
  std::ifstream file(path);
  std::vector<std::string> lines;
  for (std::string line; std::getline(file, line);) lines.push_back(line);
  return lines;
}

// ---- a recording with trees --------------------------------------------------------------------------------------------------------------
constexpr uint32_t RECORDED_FRAMES = 2;  // RENODX_TW_RECORD_FRAMES' default
struct Chunk {
  std::string name;
  uint32_t kind = 0;
  uint64_t header_at = 0;
  uint64_t at = 0;  // of its bytes
  uint64_t bytes = 0;
};
std::vector<Chunk> Chunks(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  file.seekg(sizeof(recording::FileHeader));
  std::vector<Chunk> chunks;
  for (recording::ChunkHeader header; file.read(reinterpret_cast<char*>(&header), sizeof(header)) && header.kind != recording::CHUNK_END;) {
    std::string name(header.name_bytes, '\0');
    file.read(name.data(), header.name_bytes);
    const auto at = static_cast<uint64_t>(file.tellg());
    chunks.push_back({.name = std::move(name), .kind = header.kind, .header_at = at - header.name_bytes - sizeof(header), .at = at, .bytes = header.bytes});
    file.seekg(static_cast<std::streamoff>(header.bytes), std::ios::cur);
  }
  return chunks;
}
// The sun's and the AO's chunks of `frame` as a recorder or a player left them.
std::map<std::string, std::vector<char>> Pictures(const std::filesystem::path& folder, uint32_t frame) {
  std::map<std::string, std::vector<char>> pictures;
  std::error_code none;
  for (const auto& entry : std::filesystem::directory_iterator(folder, none)) {
    if (!entry.path().filename().string().starts_with(std::format("output_{}_", frame))) continue;
    for (const Chunk& chunk : Chunks(entry.path())) {
      if ((chunk.name != "visibility" && chunk.name != "ambient") || chunk.kind != recording::CHUNK_TEXTURE) continue;
      std::vector<char>& bytes = pictures[chunk.name];
      bytes.resize(chunk.bytes);
      std::ifstream file(entry.path(), std::ios::binary);
      file.seekg(static_cast<std::streamoff>(chunk.at));
      file.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    }
  }
  return pictures;
}
// Puts `bytes` into a file; what stood there.
std::vector<char> Swap(const std::filesystem::path& path, uint64_t at, const std::vector<char>& bytes) {
  std::vector<char> before(bytes.size());
  std::fstream file(path, std::ios::binary | std::ios::in | std::ios::out);
  file.seekg(static_cast<std::streamoff>(at));
  file.read(before.data(), static_cast<std::streamsize>(before.size()));
  file.seekp(static_cast<std::streamoff>(at));
  file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  if (!file.flush()) End("the take could not be changed");
  return before;
}
template <typename T>
std::vector<char> CharsOf(const T& value) {
  const auto bytes = std::bit_cast<std::array<char, sizeof(T)>>(value);
  return {bytes.begin(), bytes.end()};
}

struct Played {
  DWORD code = 0;
  std::vector<std::string> log;
  [[nodiscard]] bool Says(std::string_view words) const {
    return std::ranges::any_of(log, [&](const std::string& line) { return line.find(words) != std::string::npos; });
  }
};
Played Play(const std::filesystem::path& take, const std::filesystem::path& dump) {
  const std::filesystem::path folder = HelperFolder();
  const std::filesystem::path program = folder / "renodx-tw-dlaa64.exe";
  std::error_code none;
  std::filesystem::remove_all(dump, none);
  std::wstring line = std::format(L"\"{}\" 0 play \"{}\" \"{}\"", program.wstring(), take.wstring(), dump.wstring());
  STARTUPINFOW startup = {.cb = sizeof(startup)};
  PROCESS_INFORMATION process = {};
  if (CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, folder.c_str(), &startup, &process) == 0) End("the player did not start");
  if (WaitForSingleObject(process.hProcess, 150000) != WAIT_OBJECT_0) {
    TerminateProcess(process.hProcess, 99);
    WaitForSingleObject(process.hProcess, 10000);
  }
  Played played;
  GetExitCodeProcess(process.hProcess, &played.code);
  CloseHandle(process.hThread);
  CloseHandle(process.hProcess);
  played.log = Lines((dump / "renodx-tw-play.log").string());
  for (const std::string& said : played.log) {
    if (said.find("Far trees: ") != std::string::npos || said.find("[TW player] Played") != std::string::npos || said.find("[TW player] FAILED") != std::string::npos) std::printf("  play: %s\n", said.c_str());
  }
  return played;
}

void JudgeTake(const std::filesystem::path& take) {
  SetEnvironmentVariableA("RENODX_TW_RECORD", nullptr);  // the player keeps no journal
  SetEnvironmentVariableA("RENODX_TW_PLAY_OUTPUTS", "1");
  SetEnvironmentVariableA("RENODX_TW_PLAY_PLACES", "1");  // this host has one texture of places; with turns a frame whose places did not change has none of last frame's
  const auto last = static_cast<uint32_t>(std::strtoul(take.filename().string().substr(std::string_view("frame_").size()).c_str(), nullptr, 10)) + RECORDED_FRAMES - 1;
  const std::filesystem::path dump = take.parent_path() / "play";
  const Played right = Play(take, dump);
  Check(right.code == 0 && right.Says("Far trees: 2 cards stand"), std::format("the take plays to its end with both trees' cards (exit {})", right.code));
  const auto live = Pictures(take, last);
  const auto played = Pictures(dump, last);
  std::string apart;
  for (const auto& [name, bytes] : live) {
    const auto other = played.find(name);
    if (other == played.end() || other->second.size() != bytes.size()) {
      apart += std::format("; {}: another size", name);
      continue;
    }
    size_t count = 0;
    int most = 0;
    for (size_t at = 0; at < bytes.size(); ++at) {
      const int distance = std::abs(static_cast<uint8_t>(bytes[at]) - static_cast<uint8_t>(other->second[at]));
      count += (distance != 0) ? 1 : 0;
      most = std::max(most, distance);
    }
    apart += std::format("; {}: {} of {} bytes apart, by {} at most", name, count, bytes.size(), most);
  }
  Check(live.size() == 2 && live == played, std::format("frame {}: the play's sun and AO are the live ones ({} and {} pictures{})", last, live.size(), played.size(), apart));

  const std::filesystem::path state = take / "state.bin";
  const std::vector<Chunk> chunks = Chunks(state);
  const auto tree = std::ranges::find(chunks, "tree_2", &Chunk::name);
  constexpr uint64_t TREE_RECORD = 12;  // rt_d3d12.hpp TreeRecord, before the tree's head
  constexpr uint32_t NOT_RECORDED = 4000;
  static_assert(sizeof(recording::ChunkHeader) == 16);
  if (tree == chunks.end() || tree->bytes < TREE_RECORD + sizeof(trees::Head) + sizeof(recording::ChunkHeader)) {
    Check(false, "the leafy tree stands in the take");
    return;
  }
  const auto refused = [&](const char* fault, std::string_view reason) {
    const Played faulty = Play(take, dump);
    Check(faulty.code != 0 && faulty.Says("far trees could not be baked again (species 2: ") && faulty.Says(reason), std::format("planted fault, {}: refused by name (exit {})", fault, faulty.code));
  };
  // Its last 16 bytes become a chunk that nobody reads, so the file stays whole.
  const recording::ChunkHeader shorter = {.kind = tree->kind, .name_bytes = static_cast<uint32_t>(tree->name.size()), .bytes = tree->bytes - sizeof(recording::ChunkHeader)};
  const std::vector<char> header = Swap(state, tree->header_at, CharsOf(shorter));
  const std::vector<char> tail = Swap(state, tree->at + shorter.bytes, CharsOf(recording::ChunkHeader{.kind = recording::CHUNK_NOTE}));
  refused("the leafy tree's data 16 bytes shorter", "its data is not whole");
  Swap(state, tree->header_at, header);
  Swap(state, tree->at + shorter.bytes, tail);
  Swap(state, tree->at + TREE_RECORD + offsetof(trees::Head, leaf_texture), CharsOf(NOT_RECORDED));
  refused("the leaves under a number that was not recorded", "its leaves' picture is not in the recording");
}
}  // namespace

int main(int argc, char** argv) {
  const std::string cell = (argc > 1 ? argv[1] : "");
  const std::string word = (argc > 2 ? argv[2] : "");
  if ((cell != "picture" && cell != "scene" && cell != "undrawn" && cell != "record" && cell != "all") || (cell == "picture" && word != "a" && word != "b" && word != "block")) {
    std::printf("helper picture <a|b|block> | scene [fault=states] | undrawn [fault=sweep] | record | all [fault=heaps]\n");
    return 2;
  }
  // The helper takes this process's environment.
  SetEnvironmentVariableA("RENODX_TW_TEST_TREE_CARDS", word.starts_with("fault=") ? word.substr(6).c_str() : "count");
  const std::string folder = HelperFolder();
  if (!tw_test::PutHelperLogAway()) {
    std::printf("FAIL: the last run's helper still holds its log\n");
    return 2;
  }
  const std::filesystem::path takes = std::filesystem::path(folder) / "takes";
  std::filesystem::path take;
  if (cell == "record") {
    std::error_code none;
    std::filesystem::remove_all(takes, none);
    SetEnvironmentVariableW(L"RENODX_TW_RECORD", takes.c_str());
    SetEnvironmentVariableA("RENODX_TW_RECORD_CROP", "0");
  }
  static Host host;  // never taken down: the helper's end is asked for below
  host.Create();
  bool baked = false;  // what a planted fault needs first
  if (cell == "picture") {
    std::ofstream hashes(folder + "picture_" + word + ".txt");
    for (uint32_t request = 0; request < PICTURE_REQUESTS; ++request) {
      if (word == "block" && request == BLOCK_FROM) {
        host.OpenBlock();
      }
      host.Request(KEPT_FRAMES);
      hashes << std::format("{:016X}\n", host.Look());
      Sleep(20);
    }
    hashes.close();
    if (word == "block") {
      baked = host.BothAre(trees::STATE_BAKED);
      Check(baked, std::format("both trees are baked beside the pictures (states {}, {})", host.State(0), host.State(1)));
      const std::array<std::vector<std::string>, 3> plays = {Lines(folder + "picture_a.txt"), Lines(folder + "picture_b.txt"), Lines(folder + "picture_block.txt")};
      if (std::ranges::any_of(plays, [](const auto& play) { return play.size() != PICTURE_REQUESTS; })) End("a play without a block is missing");
      uint32_t alike = 0;
      uint32_t apart = 0;
      for (size_t request = 0; request < PICTURE_REQUESTS; ++request) {
        if (plays[0][request] != plays[1][request]) continue;
        ++alike;
        apart += (plays[2][request] != plays[0][request]) ? 1 : 0;
      }
      Check(alike * 100 >= PICTURE_REQUESTS * 99, std::format("two plays without a block are alike in {} of {} requests", alike, PICTURE_REQUESTS));
      Check(apart == 0, std::format("the bakes beside them change no picture ({} of {} apart)", apart, alike));
    }
  } else if (cell == "all") {
    baked = PlayAllParts(&host);
  } else {
    if (cell == "scene") {
      for (uint32_t request = 0; request < WARM_UP; ++request) {
        host.Request(KEPT_FRAMES);
        host.Look();
        Sleep(20);
      }
    }
    host.OpenBlock();
    const uint32_t took = host.Bake();
    baked = took != 0;
    Check(baked && (cell != "scene" || took <= BAKE_REQUESTS), std::format("both trees are baked in {} requests", took));
    if (baked && cell == "scene") {
      host.Request(1);
      host.Look();  // a steady request comes back before the helper has run it
      Check(host.BothAre(trees::STATE_NONE), std::format("a new scene: both states are NONE after its first request ({}, {})", host.State(0), host.State(1)));
      const uint32_t again = host.Bake();
      Check(again != 0 && again <= BAKE_REQUESTS, std::format("and both are baked again, in {} requests", again));
    }
    if (baked && cell == "undrawn") {
      for (uint32_t request = 0; request < UNDRAWN_REQUESTS; ++request) {
        host.Request(KEPT_FRAMES);
        if (request % 16 == 0) host.Look();
      }
      host.Look();
      Check(host.BothAre(trees::STATE_BAKED), std::format("after {} requests without a placement the states say BAKED", UNDRAWN_REQUESTS));
      const double before = host.Sun();
      host.Request(KEPT_FRAMES, true);
      const double shaded = host.Sun();
      host.Request(KEPT_FRAMES);
      const double after = host.Sun();
      Check(before > 0.5 && shaded <= before - 0.2, std::format("the cards shade the ground in the request that places them: mean sun {:.3f}, {:.3f} before", shaded, before));
      Check(std::abs(after - before) <= 0.02, std::format("and are gone in the next without them: {:.3f}", after));
    }
    if (baked && cell == "record") {
      const double before = host.Sun();
      host.Request(KEPT_FRAMES, true);
      const double shaded = host.Sun();
      Check(before > 0.5 && shaded <= before - 0.2, std::format("{}the placed cards shade the ground: mean sun {:.3f}, {:.3f} before", (shaded <= before - 0.2 ? "" : "VOID, "), shaded, before));
      std::ofstream(folder + "renodx_record_now").close();
      for (const ULONGLONG until = GetTickCount64() + 60000; take.empty() && GetTickCount64() < until;) {
        host.Request(KEPT_FRAMES, true);
        host.Look();
        std::error_code none;
        for (const auto& entry : std::filesystem::directory_iterator(takes, none)) {
          if (std::filesystem::exists(entry.path() / "complete.txt")) {
            take = entry.path();
          }
        }
      }
      for (const std::string& line : Lines((takes / "recorder.log").string())) std::printf("  %s\n", line.c_str());
      Check(!take.empty(), "two frames with placed cards are recorded");
    }
  }
  // The helper writes a request's lines after its work is sent, and is ended below: with one more run, the judged one's are in the log.
  if (cell != "all") {  // it has a set and a request of its own, and ends with such a run
    host.Request(KEPT_FRAMES);
    host.Look();
  }
  std::printf("  %s\n", bridge_api::TraceStatus().c_str());
  host.writer.Reset();
  bridge_api::Shutdown();  // else its helper still has the log
  const std::vector<std::string> log = Lines(folder + "renodx-tw-dlaa64.log");
  std::vector<std::string> stood;
  size_t messages = 0;
  for (const std::string& line : log) {
    if (const size_t at = line.find("Far trees: "); at != std::string::npos) {
      std::printf("  %s\n", line.c_str() + at);
      if (line.find("cards stand (frame") != std::string::npos) stood.push_back(line.substr(at + 11, 1));
    }
    if (line.find("Far tree ") != std::string::npos) std::printf("  %s\n", line.c_str());
    // #234 and #989: known ones of every helper, as the harness plays leave them out.
    if (line.find("D3D12: ") == std::string::npos || line.find("#234:") != std::string::npos || line.find("#989:") != std::string::npos) continue;
    if (line.find("CORRUPTION #") != std::string::npos || line.find("ERROR #") != std::string::npos || line.find("WARNING #") != std::string::npos) {
      if (++messages <= 8) std::printf("  %s\n", line.c_str());
    }
  }
  const bool layer = GetEnvironmentVariableA("RENODX_TW_D3D12_DEBUG", nullptr, 0) == 0
                     || std::ranges::any_of(log, [](const std::string& line) { return line.find("D3D12 debug layer on") != std::string::npos; });
  Check(layer, "the debug layer is on where it is asked for");
  Check(!log.empty() && messages == 0, std::format("the debug layer has nothing to say ({} of {} lines)", messages, log.size()));
  if (cell == "scene" || cell == "undrawn" || cell == "record" || cell == "all") {
    Check(!stood.empty() && stood.back() == "2", std::format("both trees' cards stand at the end ({})", stood.empty() ? "none ever" : stood.back()));
  }
  if (cell == "all") JudgeAllParts(log);
  if (cell == "scene" || cell == "all") Check(std::ranges::find(stood, "0") != stood.end(), "none stood in between");
  if (!take.empty()) {
    JudgeTake(take);
    std::error_code none;
    std::filesystem::remove_all(takes, none);  // the pictures and the scene of two frames: judged
  }
  std::printf("%s %s: %s\n", cell.c_str(), word.c_str(), (failures == 0 ? "PASS" : "FAIL"));
  std::fflush(stdout);
  // A planted fault is asked only after a good bake.
  std::_Exit(failures == 0 ? 0 : (baked ? 1 : 2));
}
