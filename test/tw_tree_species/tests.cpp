/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Which tree is this far card (R-2584 7a, tree_species.hpp): the player's packs, a card's key, the tree's mesh, the way from a draw to the
// helper's block. Bars, written before any run:
//   small    a game folder made here (two trees with one card picture and other corners; a season twin; leaves that stand twice; a trunk
//            that mixes both places; a broken file; a mod's pack outside the folder over the game's): every key, mesh and refusal exact.
//   hash     the page writer's own shader on the card gives the key the processor gives: a BC1 and a BC3 picture, bit for bit.
//   packs    the player's packs: 505 files with a card, each found under its own picture and corners; every tree is read, one of them without the
//            one triangle whose corner holds a sway weight of minus infinity.
//   facts    each of those trees against the game's own vertex shaders' text run on the file's bytes on the card (rt_plant_facts_*): every
//            corner's place within half a step of a half-float of its size, the crown value within half of a 4095th, the normal within 1e-4.
//   dump     every far card's draw of an every-draw dump (export.py) through Species with the dump's own buffers: every tree of the frame is
//            named, by the name its corners and its picture have in the packs; each tree drawn reaches the block once with its data whole,
//            and once more when the helper lets it go. Told: the meshes of the finest level that the frame drew, byte for byte in the pack.
// Planted faults, one build each (run.ps1): the key without the corners (small), the index without the season twins, the buffers' key
// without the bind offset and the first index, slot 0's picture in place of slot 1's (dump), the upright places alone (facts).
#include "../no_dialogs.hpp"

#include <windows.h>

#include <d3d11.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "../tw_device.hpp"

#include "embed/hash.h"
#include "embed/rt_plant_facts_branch.h"
#include "embed/rt_plant_facts_leaf.h"
#include "src/games/twattila/tree_species.hpp"

extern "C" __declspec(dllexport) const char* const NAME = "TW tree species test";
extern "C" __declspec(dllexport) void ReShadeLogMessage(void*, int, const char* message) { std::printf("  log: %s\n", message); }

namespace {
namespace trees = twattila::tree_species;
using DirectX::PackedVector::XMConvertFloatToHalf;
using DirectX::PackedVector::XMConvertHalfToFloat;
using Microsoft::WRL::ComPtr;
using trees::Bytes;

int failures = 0;
void Check(bool right, const std::string& what) {
  std::printf("  %s %s\n", (right ? "ok  " : "FAIL"), what.c_str());
  failures += (right ? 0 : 1);
}

ComPtr<ID3D11Device> device;
ComPtr<ID3D11DeviceContext> context;
bool MakeDevice() {
  const auto adapter = tw_test::Adapter();
  return adapter && SUCCEEDED(D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr, context.GetAddressOf()));
}
ComPtr<ID3D11Buffer> MakeBuffer(std::span<const uint8_t> bytes, UINT bind) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = static_cast<UINT>(bytes.size()), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind};
  const D3D11_SUBRESOURCE_DATA data = {.pSysMem = bytes.data()};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, &data, buffer.GetAddressOf());
  return buffer;
}
Bytes ReadAll(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary | std::ios::ate);
  Bytes bytes(static_cast<size_t>(stream.tellg()));
  stream.seekg(0);
  stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  return bytes;
}

// ---- small: files made here --------------------------------------------------------------------------------------------------------------

template <typename T>
void Put(Bytes* bytes, size_t at, T value) {
  if (bytes->size() < at + sizeof(T)) bytes->resize(at + sizeof(T));
  std::memcpy(bytes->data() + at, &value, sizeof(T));
}
Bytes MakePicture(uint32_t width, uint32_t height, uint32_t seed) {
  Bytes bytes(128);
  Put(&bytes, 0, 0x20534444u);
  Put(&bytes, 12, height);
  Put(&bytes, 16, width);
  const uint32_t mips = std::bit_width(std::max(width, height));
  Put(&bytes, 28, mips);
  Put(&bytes, 84, 0x31545844u);
  uint32_t value = seed;
  for (uint32_t mip = 0; mip < mips; ++mip) {
    for (uint32_t word = 0; word < std::max(1u, ((width >> mip) + 3) / 4) * std::max(1u, ((height >> mip) + 3) / 4) * 2; ++word) {
      value = (value * 1664525u) + 1013904223u;
      Put(&bytes, bytes.size(), value);
    }
  }
  return bytes;
}
struct Corner {
  std::array<float, 3> a = {};
  std::array<float, 3> b = {};
  float weight_a = 0.f;
  float weight_b = 1.f;
  float crown = 0.f;
  std::array<float, 2> uv = {};
};
struct Mesh {
  uint32_t material = 0;
  std::string picture;
  std::vector<Corner> corners;
  std::vector<uint16_t> indices;
};
void AddMesh(Bytes* file, uint32_t material, const std::string& picture, const Bytes& corners, uint32_t count, const std::vector<uint16_t>& indices) {
  const size_t at = file->size();
  constexpr uint32_t HEAD = 512;
  Put(file, at, material);
  Put(file, at + 4, static_cast<uint32_t>(HEAD + corners.size() + (indices.size() * 2)));
  Put(file, at + 8, HEAD);
  Put(file, at + 12, count);
  Put(file, at + 16, static_cast<uint32_t>(HEAD + corners.size()));
  Put(file, at + 20, static_cast<uint32_t>(indices.size()));
  file->resize(at + HEAD);
  // Another role's picture first, as the game's files have them in any order.
  Put(file, at + 100, 1u);
  std::memcpy(file->data() + at + 104, "a\\normal.dds", 12);
  std::memcpy(file->data() + at + 304, picture.data(), picture.size());
  file->insert(file->end(), corners.begin(), corners.end());
  for (const uint16_t index : indices) Put(file, file->size(), index);
}
std::array<uint16_t, 24> CardOf(float half_width, float height) {
  std::array<uint16_t, 24> card = {};
  for (size_t corner = 0; corner < 4; ++corner) {
    const std::array<float, 6> values = {((corner & 1) != 0 ? half_width : -half_width), ((corner & 2) != 0 ? height : 0.f), 0.f, 1.f, ((corner & 1) != 0 ? .25f : 0.f), ((corner & 2) != 0 ? 0.f : 1.f)};
    for (size_t value = 0; value < values.size(); ++value) card[(corner * 6) + value] = XMConvertFloatToHalf(values[value]);
  }
  return card;
}
Bytes MakeModel(const std::vector<Mesh>& finest, const std::string& card_picture, const std::array<uint16_t, 24>& card) {
  Bytes file(140 + (2 * 20));
  Put(&file, 0, 0x32564D52u);
  Put(&file, 4, 6u);
  Put(&file, 8, 2u);
  Put(&file, 140, static_cast<uint32_t>(finest.size()));
  Put(&file, 140 + 12, static_cast<uint32_t>(file.size()));
  for (const Mesh& mesh : finest) {
    Bytes corners(mesh.corners.size() * 60);
    for (size_t corner = 0; corner < mesh.corners.size(); ++corner) {
      const Corner& from = mesh.corners[corner];
      const auto put = [&](size_t half, float value) { Put(&corners, (corner * 60) + (half * 2), XMConvertFloatToHalf(value)); };
      for (size_t axis = 0; axis < 3; ++axis) {
        put(axis, from.a[axis]);
        put(4 + axis, from.b[axis]);
      }
      put(9, 1.f);  // the normal: up
      put(20, from.uv[0]);
      put(21, from.uv[1]);
      put(22, from.weight_a);
      put(23, from.weight_b);
      put(29, from.crown);
    }
    AddMesh(&file, mesh.material, mesh.picture, corners, static_cast<uint32_t>(mesh.corners.size()), mesh.indices);
  }
  Put(&file, 160, 1u);
  Put(&file, 160 + 12, static_cast<uint32_t>(file.size()));
  AddMesh(&file, 89, card_picture, Bytes(reinterpret_cast<const uint8_t*>(card.data()), reinterpret_cast<const uint8_t*>(card.data()) + 48), 4, {0, 1, 2, 2, 1, 3});
  return file;
}
void WritePack(const std::filesystem::path& path, uint32_t kind, const std::vector<std::pair<std::string, Bytes>>& files) {
  Bytes names;
  for (const auto& [name, bytes] : files) {
    Put(&names, names.size(), static_cast<uint32_t>(bytes.size()));
    Put(&names, names.size(), 0x5F5E1000u);  // its time
    names.insert(names.end(), name.begin(), name.end());
    names.push_back(0);
  }
  Bytes pack(0x1C);
  Put(&pack, 0, 0x34484650u);
  Put(&pack, 4, kind | 0x40u);
  Put(&pack, 8, 1u);
  Put(&pack, 12, 5u);  // one pack it depends on: "a.b" and its zero, one byte more
  Put(&pack, 16, static_cast<uint32_t>(files.size()));
  Put(&pack, 20, static_cast<uint32_t>(names.size()));
  for (const char letter : {'a', '.', 'b', 'c', '\0'}) pack.push_back(static_cast<uint8_t>(letter));
  pack.insert(pack.end(), names.begin(), names.end());
  for (const auto& entry : files) pack.insert(pack.end(), entry.second.begin(), entry.second.end());
  std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(pack.data()), static_cast<std::streamsize>(pack.size()));
}

void Small(const std::filesystem::path& folder) {
  std::printf("small\n");
  std::filesystem::remove_all(folder);
  std::filesystem::create_directories(folder / "game/data");
  std::filesystem::create_directories(folder / "shop");
  // A leaf pair that stands twice (another order), a third leaf; a trunk with a corner between its two places.
  const auto leaf = [](float x, float crown) { return Corner{.a = {9.f, 9.f, 9.f}, .b = {x, 4.f, 0.f}, .crown = crown, .uv = {x, 0.5f}}; };
  Mesh leaves = {.material = 75, .picture = "vegetation/tex/Leaf_Diffuse.dds"};
  leaves.corners = {leaf(0.f, 0.25f), leaf(1.f, 0.25f), leaf(2.f, 0.25f), leaf(3.f, 1.f), leaf(4.f, 1.f), leaf(5.f, 1.f), {.a = {-3.f, 1.f, 1.f}, .b = {5.f, 5.f, 5.f}, .weight_a = 1.f, .weight_b = 0.f, .crown = 1.f}};
  leaves.corners[1].b[1] = 5.f;
  leaves.corners[1].uv[1] = 1.f;
  leaves.corners[4].b[1] = 5.f;
  leaves.corners[4].uv[1] = 1.f;
  leaves.indices = {0, 1, 2, 2, 0, 1, 3, 4, 5, 3, 4, 6};
  Mesh trunk = {.material = 74, .picture = "vegetation\\tex\\bark_diffuse.dds"};
  trunk.corners = {{.b = {0.f, 0.f, 0.f}}, {.b = {1.f, 0.f, 0.f}, .uv = {2.f, 0.f}}, {.a = {0.f, 2.f, 0.f}, .b = {0.f, 6.f, 0.f}, .weight_a = 0.25f, .weight_b = 0.75f, .uv = {0.f, 2.f}}};
  trunk.indices = {0, 1, 2};
  const auto one = CardOf(3.f, 8.f);
  const auto two = CardOf(4.f, 9.f);
  const auto card = MakePicture(256, 128, 1);
  const auto spring = MakePicture(256, 128, 2);
  auto broken = MakeModel({trunk, leaves}, "vegetation\\tex\\card_diffuse.dds", CardOf(5.f, 9.f));
  Put(&broken, 200, 0x7FFFFFFFu);  // the first mesh's corners: far outside
  Mesh other_kind = trunk;
  other_kind.material = 61;
  WritePack(folder / "game/data/terrain.pack", 1,
            {{"BattleTerrain\\Vegetation\\one.rigid_model_v2", MakeModel({trunk, leaves}, "vegetation/tex/card_diffuse.dds", one)},
             {"battleterrain/vegetation/two.rigid_model_v2", MakeModel({leaves}, "vegetation\\tex\\card_diffuse.dds", two)},
             {"battleterrain/vegetation/broken.rigid_model_v2", broken},
             {"battleterrain/vegetation/other.rigid_model_v2", MakeModel({other_kind}, "vegetation\\tex\\card_diffuse.dds", CardOf(6.f, 9.f))},
             {"vegetation\\tex\\card_diffuse.dds", card},
             {"vegetation\\tex\\card_sp_diffuse.dds", spring},
             {"vegetation\\tex\\leaf_diffuse.dds", MakePicture(64, 64, 3)},
             {"vegetation\\tex\\bark_diffuse.dds", MakePicture(64, 64, 4)}});
  // Mods: one beside the game's packs that is not on, one in the shop's folder that is: tree one with a trunk alone.
  // The one that is off also has tree two's card under a name before it, a tree of its own, and a spring twin of the leaves the game has not.
  const auto own = CardOf(8.f, 8.f);
  WritePack(folder / "game/data/zz_off.pack", 3,
            {{"battleterrain\\vegetation\\one.rigid_model_v2", MakeModel({leaves}, "vegetation\\tex\\card_diffuse.dds", one)},
             {"battleterrain\\vegetation\\a_two.rigid_model_v2", MakeModel({leaves}, "vegetation\\tex\\card_diffuse.dds", two)},
             {"battleterrain\\vegetation\\own.rigid_model_v2", MakeModel({leaves}, "vegetation\\tex\\card_diffuse.dds", own)},
             {"vegetation\\tex\\leaf_sp_diffuse.dds", MakePicture(64, 64, 5)}});
  WritePack(folder / "shop/on.pack", 3, {{"battleterrain\\vegetation\\one.rigid_model_v2", MakeModel({trunk}, "vegetation\\tex\\card_diffuse.dds", one)}});
  const auto index_of = [&] {
    size_t off = 0;
    const auto paths = trees::Packs::Find(folder / "game/used_mods.txt", &off);
    return trees::Index(paths, [] { return false; }, off);
  };
  const auto picture = trees::Picture::Parse(card);
  const auto twin = trees::Picture::Parse(spring);
  Check(picture && twin && picture->mips == 9 && picture->Size(1) == (128u | (64u << 16u)), "a picture's sizes");
  const auto find = [&](const trees::Index& index, const trees::Picture& from, uint32_t mip, const std::array<uint16_t, 24>& corners) {
    trees::CardKey key = {.hash = from.Hash(mip), .size = from.Size(mip), .corners = corners};
#ifdef RENODX_TW_TEST_TREE_PICTURE_ONLY
    key.corners = {};
#endif
    const auto found = index.cards.find(key);
    return found == index.cards.end() ? std::vector<trees::Index::Candidate>() : found->second;
  };
  {
    const trees::Index index = index_of();
    Check(index.packs.packs.size() == 2 && index.refused == 1, std::format("two packs with trees ({}), one broken file refused ({})", index.packs.packs.size(), index.refused));
    for (const auto& [corners, name] : {std::pair{one, "one"}, std::pair{two, "two"}}) {
      for (const uint32_t mip : {0u, 1u}) {
        const auto found = find(index, *picture, mip, corners);
        Check(found.size() == 1 && index.files[found[0].file].name == std::format("battleterrain\\vegetation\\{}.rigid_model_v2", name) && found[0].seasons == 1u,
              std::format("the card of tree {} from its mip {} on: {} trees", name, mip, found.size()));
      }
    }
    Check(find(index, *picture, 2, one).empty(), "a mip of 32 texels is no card's finest");
    const auto in_spring = find(index, *twin, 0, two);
    Check(in_spring.size() == 1 && in_spring[0].seasons == 4u, "the spring twin's bytes name tree two in spring");
    Check(find(index, *twin, 0, CardOf(7.f, 7.f)).empty(), "corners nobody has: no tree");
    const auto of_off = find(index, *picture, 0, own);
    Check(of_off.size() == 1 && index.files[of_off[0].file].name == "battleterrain\\vegetation\\own.rigid_model_v2", "a card only the mod that is off has: its tree");
    const size_t game_pack = index.files[find(index, *picture, 0, two)[0].file].entry.pack;
    Check(index.packs.Search("vegetation\\tex\\leaf_sp_diffuse.dds", game_pack) == nullptr
              && index.packs.Search("vegetation\\tex\\leaf_sp_diffuse.dds", index.files[of_off[0].file].entry.pack) != nullptr,
          "the game's tree does not take a leaf of the mod that is off, the mod's own does");
  }
  Check(trees::Packs::List(folder / "game", folder) == folder / "game/used_mods.txt"
            && trees::Packs::List(folder / "game/attila64", folder / "game") == folder / "game/used_mods_64.txt",
        "the game's folder and mod list, with the exe in it and with the exe in a folder below it");
  // A second mod behind the first in the list has another tree one: the first in the list wins. Both paint one picture, and a movie pack in
  // data paints it over both: the game takes the movie's.
  WritePack(folder / "shop/second.pack", 3,
            {{"battleterrain\\vegetation\\one.rigid_model_v2", MakeModel({leaves}, "vegetation\\tex\\card_diffuse.dds", one)},
             {"vegetation\\tex\\repaint_diffuse.dds", MakePicture(64, 64, 6)},
             {"vegetation\\tex\\painted_twice_diffuse.dds", MakePicture(64, 64, 7)}});
  WritePack(folder / "shop/third.pack", 3, {{"vegetation\\tex\\painted_twice_diffuse.dds", MakePicture(64, 64, 8)}});
  WritePack(folder / "game/data/film.pack", 4, {{"vegetation\\tex\\repaint_diffuse.dds", MakePicture(64, 64, 9)}});
  std::ofstream(folder / "game/used_mods.txt") << "add_working_directory \"" << (folder / "shop").generic_string()
                                               << "\";\nmod \"on.pack\";\nmod \"second.pack\";\nmod \"third.pack\";\n";
  const trees::Index index = index_of();
  const auto winner = [&](const std::string& path, std::string_view asked_by) {
    const size_t pack = std::ranges::find_if(index.packs.packs, [&](const auto& one_pack) { return one_pack.path.filename() == asked_by; }) - index.packs.packs.begin();
    const auto* entry = index.packs.Search(path, pack);
    return entry == nullptr ? std::string() : index.packs.packs[entry->pack].path.filename().string();
  };
  Check(winner("vegetation\\tex\\painted_twice_diffuse.dds", "third.pack") == "second.pack", "of two mods with one picture the first in the list wins, also for the other's own tree");
  Check(winner("vegetation\\tex\\repaint_diffuse.dds", "second.pack") == "film.pack", "a movie pack's picture stands over a mod's");
  const auto read = [&](uint32_t file) {
    const auto bytes = index.packs.ReadFile(index.files[file].entry);
    return trees::ReadTree(bytes, trees::ReadModel(bytes));
  };
  const auto of_mod = find(index, *picture, 0, one);
  Check(of_mod.size() == 1 && read(of_mod[0].file).head.bands == 0 && read(of_mod[0].file).head.trunk_triangles == 1, "the mod that is on stands over the game's file, the one that is off does not");
  const auto file_of = [&](const std::string& name, size_t pack) {
    return static_cast<uint32_t>(std::ranges::find_if(index.files, [&](const auto& file) { return file.name.ends_with(name) && file.entry.pack == pack; }) - index.files.begin());
  };
  const size_t terrain = std::ranges::find_if(index.packs.packs, [](const auto& pack) { return pack.path.filename() == "terrain.pack"; }) - index.packs.packs.begin();
  const trees::Tree tree = read(file_of("\\one.rigid_model_v2", terrain));
  Check(tree.doubled == 1 && tree.head.indices == 12 && tree.head.trunk_triangles == 1 && tree.head.barks == 1 && tree.head.bands == 14, "the doubled leaf goes, trunk first");
  Check(tree.materials == std::vector<uint8_t>({0, 1, 14, 14}), "the trunk's material and the leaves' first and last band");
  Check(tree.places[2] == std::array<float, 3>({0.f, 5.f, 0.f}) && tree.places[9] == std::array<float, 3>({-3.f, 1.f, 1.f}) && tree.places[3] == std::array<float, 3>({0.f, 4.f, 0.f}),
        "a corner between its two places, one on the first, one on the second");
  Check(tree.head.box_low == std::array<float, 3>({-3.f, 0.f, 0.f}) && tree.head.box_high == std::array<float, 3>({5.f, 5.f, 1.f}), "the box");
  // A leaf of 0.25 at each corner, two of 1: 14 bands between them, each told by its middle.
  Check(std::abs(tree.head.band_crowns[0] - 0.276786f) < 1e-5f && std::abs(tree.head.band_crowns[13] - 0.973214f) < 1e-5f,
        std::format("the bands' crown values: {:.6f} to {:.6f}", tree.head.band_crowns[0], tree.head.band_crowns[13]));
  Check(tree.corner_crowns == std::vector<uint8_t>({0, 0, 0, 0, 0, 0, 255, 255, 255, 255, 255, 255}), "the corners' crown values, none on the trunk");
  Check(std::abs(tree.head.uv_a_metre[0] - std::sqrt(4.f / 5.f)) < 1e-5f, std::format("the trunk's UV a metre {:.4f}", tree.head.uv_a_metre[0]));
  Check(tree.leaf_picture == "vegetation\\tex\\leaf_diffuse.dds" && tree.bark_pictures.size() == 1, "its pictures by role");
  std::string error;
  try {
    read(file_of("\\other.rigid_model_v2", terrain));
  } catch (const std::exception& exception) {
    error = exception.what();
  }
  Check(error == "a mesh of material 61", "a mesh of another material: refused (" + error + ")");
}

// ---- hash: the page writer's shader ------------------------------------------------------------------------------------------------------

void Hash() {
  std::printf("hash\n");
  for (const uint32_t block : {8u, 16u}) {
    auto bytes = MakePicture(512, 256, 7);
    if (block == 16) {
      Put(&bytes, 84, 0x35545844u);
      bytes.insert(bytes.end(), bytes.begin() + 128, bytes.end());
    }
    const auto picture = trees::Picture::Parse(bytes);
    const D3D11_TEXTURE2D_DESC page_desc = {.Width = 128, .Height = 64, .MipLevels = 1, .ArraySize = 1, .Format = (block == 8 ? DXGI_FORMAT_R16G16B16A16_UINT : DXGI_FORMAT_R32G32B32A32_UINT),
                                            .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA page_data = {.pSysMem = picture->Mip(0).data(), .SysMemPitch = 128 * block};
    ComPtr<ID3D11Texture2D> page;
    ComPtr<ID3D11ShaderResourceView> view;
    device->CreateTexture2D(&page_desc, &page_data, page.GetAddressOf());
    device->CreateShaderResourceView(page.Get(), nullptr, view.GetAddressOf());
    const D3D11_BUFFER_DESC sums_desc = {.ByteWidth = 8, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS, .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = 4};
    const D3D11_BUFFER_DESC read_desc = {.ByteWidth = 8, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    const std::array<uint32_t, 2> zero = {};
    const D3D11_SUBRESOURCE_DATA zeroes = {.pSysMem = zero.data()};
    const std::array<uint32_t, 8> values = {0, 0, 128, 64, 0, 0, 0, 0};
    ComPtr<ID3D11Buffer> sums;
    ComPtr<ID3D11Buffer> read;
    ComPtr<ID3D11UnorderedAccessView> uav;
    ComPtr<ID3D11ComputeShader> shader;
    device->CreateBuffer(&sums_desc, &zeroes, sums.GetAddressOf());
    device->CreateBuffer(&read_desc, nullptr, read.GetAddressOf());
    device->CreateUnorderedAccessView(sums.Get(), nullptr, uav.GetAddressOf());
    device->CreateComputeShader(__hash, sizeof(__hash), nullptr, shader.GetAddressOf());
    const auto constants = MakeBuffer({reinterpret_cast<const uint8_t*>(values.data()), sizeof(values)}, D3D11_BIND_CONSTANT_BUFFER);
    context->CSSetShader(shader.Get(), nullptr, 0);
    context->CSSetShaderResources(0, 1, view.GetAddressOf());
    context->CSSetUnorderedAccessViews(0, 1, uav.GetAddressOf(), nullptr);
    context->CSSetConstantBuffers(0, 1, constants.GetAddressOf());
    context->Dispatch(16, 8, 1);
    context->CopyResource(read.Get(), sums.Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (FAILED(context->Map(read.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
      Check(false, "no read-back");
      return;
    }
    std::array<uint32_t, 2> sum;
    std::memcpy(sum.data(), mapped.pData, sizeof(sum));
    context->Unmap(read.Get(), 0);
    const uint64_t card = (uint64_t{sum[1]} << 32u) | sum[0];
    Check(card == picture->Hash(0) && card != 0, std::format("{} bytes a block: the card's {:016X}, the processor's {:016X}", block, card, picture->Hash(0)));
  }
}

// ---- packs and facts ---------------------------------------------------------------------------------------------------------------------

void Packs(const trees::Index& index) {
  std::printf("packs\n");
  uint32_t named = 0;
  uint32_t shared = 0;
  uint32_t unread = 0;
  uint32_t broken = 0;
  std::string broken_in;
  for (uint32_t number = 0; number < index.files.size(); ++number) {
    const auto& file = index.files[number];
    const auto bytes = index.packs.ReadFile(file.entry);
    const auto model = trees::ReadModel(bytes);
    const auto* entry = index.packs.Search(model.card->picture, file.entry.pack);
    const auto picture = (entry == nullptr ? std::nullopt : trees::Picture::Parse(index.packs.ReadFile(*entry)));
    if (!picture) {
      std::printf("    no picture: %s\n", file.name.c_str());
      continue;
    }
    trees::CardKey key = {.hash = picture->Hash(0), .size = picture->Size(0)};
    std::memcpy(key.corners.data(), bytes.data() + model.card->corners_at, sizeof(key.corners));
    const auto found = index.cards.find(key);
    if (found == index.cards.end()) continue;
    named += static_cast<uint32_t>(std::ranges::any_of(found->second, [&](const auto& candidate) { return index.files[candidate.file].name == file.name; }));
    shared += static_cast<uint32_t>(found->second.size() > 1);
    try {
      const auto tree = trees::ReadTree(bytes, model);
      broken += tree.broken;
      if (tree.broken != 0) {
        broken_in = file.name.substr(file.name.rfind('\\') + 1);
      }
      if (file.name.ends_with("\\beech_a.rigid_model_v2")) {
        const uint32_t leaves = (tree.head.indices / 3) - tree.head.trunk_triangles;
        Check(leaves == 833 && tree.doubled == 119, std::format("{}: {} leaf triangles kept of {}", file.name, leaves, leaves + tree.doubled));
      }
    } catch (const std::exception& exception) {
      ++unread;
      std::printf("    not read: %s: %s\n", file.name.c_str(), exception.what());
    }
  }
  Check(index.files.size() == 505 && named == 505 && index.refused == 0,
        std::format("{} files with a card, {} named by it, {} refused; {} share their key with another; {} trees could not be read", index.files.size(), named, index.refused, shared, unread));
  Check(unread == 0 && broken == 1 && broken_in == "shrubb_c.rigid_model_v2", std::format("every tree is read, {} triangle of them left out for a broken number ({})", broken, broken_in));
  std::printf("  the index: %u ms, %u pictures, %zu keys\n", index.milliseconds, index.pictures, index.cards.size());
}

void Facts(const trees::Index& index) {
  std::printf("facts\n");
  std::array<D3D11_INPUT_ELEMENT_DESC, 15> elements;
  constexpr std::array<UINT, 8> AT = {0, 8, 16, 24, 32, 40, 44, 52};
  for (UINT element = 0; element < 8; ++element) {
    elements[element] = {"POSITION", element, (element == 5 ? DXGI_FORMAT_R16G16_FLOAT : DXGI_FORMAT_R16G16B16A16_FLOAT), 0, AT[element], D3D11_INPUT_PER_VERTEX_DATA, 0};
  }
  for (UINT element = 0; element < 7; ++element) {
    elements[8 + element] = {"TEXCOORD", element, (element == 6 ? DXGI_FORMAT_R32G32B32_FLOAT : DXGI_FORMAT_R32G32B32A32_FLOAT), 1, element * 16, D3D11_INPUT_PER_INSTANCE_DATA, 1};
  }
  const std::array<std::span<const uint8_t>, 2> codes = {__rt_plant_facts_branch, __rt_plant_facts_leaf};
  std::array<ComPtr<ID3D11VertexShader>, 2> shaders;
  std::array<ComPtr<ID3D11GeometryShader>, 2> outputs;
  ComPtr<ID3D11InputLayout> layout;
  const D3D11_SO_DECLARATION_ENTRY world = {.SemanticName = "TEXCOORD", .SemanticIndex = 0, .ComponentCount = 4};
  constexpr UINT CORNER = 16;
  bool made = SUCCEEDED(device->CreateInputLayout(elements.data(), static_cast<UINT>(elements.size()), codes[0].data(), codes[0].size(), layout.GetAddressOf()));
  for (size_t kind = 0; kind < 2; ++kind) {
    made = made && SUCCEEDED(device->CreateVertexShader(codes[kind].data(), codes[kind].size(), nullptr, shaders[kind].GetAddressOf()))
           && SUCCEEDED(device->CreateGeometryShaderWithStreamOutput(codes[kind].data(), codes[kind].size(), &world, 1, &CORNER, 1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr, outputs[kind].GetAddressOf()));
  }
  if (!made) {
    Check(false, "the facts' shaders");
    return;
  }
  const auto instance = MakeBuffer(Bytes(108), D3D11_BIND_VERTEX_BUFFER);
  const auto constants = MakeBuffer(Bytes(4096), D3D11_BIND_CONSTANT_BUFFER);
  for (UINT slot = 0; slot < 14; ++slot) context->VSSetConstantBuffers(slot, 1, constants.GetAddressOf());
  constexpr UINT ROOM = 65536 * 16;
  const D3D11_BUFFER_DESC out_desc = {.ByteWidth = ROOM, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_STREAM_OUTPUT};
  const D3D11_BUFFER_DESC read_desc = {.ByteWidth = ROOM, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> out;
  ComPtr<ID3D11Buffer> read;
  device->CreateBuffer(&out_desc, nullptr, out.GetAddressOf());
  device->CreateBuffer(&read_desc, nullptr, read.GetAddressOf());
  uint64_t corners = 0;
  uint32_t wrong_trees = 0;
  double worst_place = 0.0;  // in half-float steps
  double worst_crown = 0.0;
  double worst_normal = 0.0;
  std::map<std::string, std::string> told = {{"\\acacia_a.rigid_model_v2", ""}, {"\\mountainpine_a.rigid_model_v2", ""}, {"\\beech_a.rigid_model_v2", ""}};
  for (const auto& file : index.files) {
    const auto bytes = index.packs.ReadFile(file.entry);
    const auto model = trees::ReadModel(bytes);
    trees::Tree tree;
    try {
      tree = trees::ReadTree(bytes, model);
    } catch (const std::exception&) {
      continue;  // `packs` says which
    }
    double tree_worst = 0.0;
    size_t first = 0;
    uint32_t on_a = 0;
    uint32_t between = 0;
    for (const uint32_t material : {74u, 75u}) {
      for (const auto& part : model.finest) {
        if (part.material != material) continue;
        const auto buffer = MakeBuffer({bytes.data() + part.corners_at, size_t{part.corners} * 60}, D3D11_BIND_VERTEX_BUFFER);
        const std::array<ID3D11Buffer*, 2> buffers = {buffer.Get(), instance.Get()};
        constexpr std::array<UINT, 2> STRIDES = {60, 108};
        constexpr std::array<UINT, 2> OFFSETS = {0, 0};
        constexpr UINT OUT_OFFSET = 0;
        const size_t kind = material - 74;
        context->IASetInputLayout(layout.Get());
        context->IASetVertexBuffers(0, 2, buffers.data(), STRIDES.data(), OFFSETS.data());
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_POINTLIST);
        context->VSSetShader(shaders[kind].Get(), nullptr, 0);
        context->GSSetShader(outputs[kind].Get(), nullptr, 0);
        context->SOSetTargets(1, out.GetAddressOf(), &OUT_OFFSET);
        context->Draw(part.corners, 0);
        context->SOSetTargets(0, nullptr, nullptr);
        context->CopyResource(read.Get(), out.Get());
        D3D11_MAPPED_SUBRESOURCE mapped = {};
        if (FAILED(context->Map(read.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
          Check(false, "no read-back");
          return;
        }
        const auto* facts = static_cast<const std::array<float, 4>*>(mapped.pData);
        std::vector<float> crowns;
        for (uint32_t corner = 0; corner < part.corners; ++corner) {
          const auto half = [&](size_t at) { return double{XMConvertHalfToFloat(trees::Read<uint16_t>(bytes, part.corners_at + (size_t{corner} * 60) + (at * 2)))}; };
          const auto& place = tree.places[first + corner];
          for (size_t axis = 0; axis < 3; ++axis) {
            // Beside a size of 1 m a step of a half is 1 / 1024 m; below it no finer (a sum of two numbers of that size).
            const double step = std::ldexp(1.0, std::max(static_cast<int>(std::floor(std::log2(std::max(std::abs(half(axis)), std::abs(half(4 + axis))) + 1e-9))), -4) - 10);
            tree_worst = std::max(tree_worst, std::abs(double{facts[corner][axis]} - place[axis]) / step);
          }
          const auto packed = static_cast<uint32_t>(facts[corner][3]);
          worst_crown = std::max(worst_crown, std::abs((static_cast<double>(packed % 4096) / 4095.0) - std::clamp(half(29), 0.0, 1.0)) * 4095.0);
          on_a += static_cast<uint32_t>(packed / 4096 == 0);
          between += static_cast<uint32_t>(packed / 4096 != 0 && packed / 4096 != 4095);
          // The packed normal read as NVIDIA's shader reads it.
          const uint32_t normal = tree.attributes[first + corner].normal;
          double x = static_cast<double>(static_cast<int32_t>(normal & 0xFFFFu) - 32767) / 32767.0;
          double y = static_cast<double>(static_cast<int32_t>(normal >> 16u) - 32767) / 32767.0;
          const double z = 1.0 - std::abs(x) - std::abs(y);
          if (z < 0.0) {
            const double folded = (1.0 - std::abs(y)) * (x < 0.0 ? -1.0 : 1.0);
            y = (1.0 - std::abs(x)) * (y < 0.0 ? -1.0 : 1.0);
            x = folded;
          }
          const double length = std::sqrt((x * x) + (y * y) + (z * z));
          const double file_length = std::sqrt((half(8) * half(8)) + (half(9) * half(9)) + (half(10) * half(10)));
          if (file_length > 0.0) {
            worst_normal = std::max({worst_normal, std::abs((x / length) - (half(8) / file_length)), std::abs((y / length) - (half(9) / file_length)), std::abs((z / length) - (half(10) / file_length))});
          }
          // Read as NVIDIA's bake reads it: f16tof32 of the low half, then of the high one.
          const uint32_t uv = tree.attributes[first + corner].uv;
          if (double{XMConvertHalfToFloat(static_cast<uint16_t>(uv & 0xFFFFu))} != half(20) || double{XMConvertHalfToFloat(static_cast<uint16_t>(uv >> 16u))} != half(21)) {
            tree_worst = 1e9;
          }
        }
        context->Unmap(read.Get(), 0);
        first += part.corners;
        corners += part.corners;
      }
    }
    wrong_trees += static_cast<uint32_t>(tree_worst > 0.5);
    worst_place = std::max(worst_place, tree_worst);
    for (auto& [name, text] : told) {
      if (file.name.ends_with(name)) {
        text = std::format("{} corners, {} on the first place, {} between, worst {:.3f} steps", first, on_a, between, tree_worst);
      }
    }
  }
  for (const auto& [name, text] : told) std::printf("    %s: %s\n", name.c_str(), text.c_str());
  Check(wrong_trees == 0, std::format("{} corners of {} trees where the game's own shader text puts them: {} trees wrong, the worst corner {:.3f} steps of a half", corners, index.files.size(), wrong_trees, worst_place));
  Check(worst_crown <= 0.51, std::format("the crown value: {:.3f} of a 4095th at most", worst_crown));
  Check(worst_normal <= 1e-4, std::format("the normal: {:.2e} at most", worst_normal));
}

// ---- dump --------------------------------------------------------------------------------------------------------------------------------

void Dump(const std::filesystem::path& folder, const std::vector<std::filesystem::path>& packs, bool slot_0) {
  std::printf("dump %s%s\n", folder.filename().string().c_str(), (slot_0 ? " (planted fault: slot 0's picture)" : ""));
  std::ifstream file(folder / "draws.txt");
  size_t count = 0;
  file >> count;
  std::vector<Bytes> bytes(count);
  std::vector<ComPtr<ID3D11Buffer>> buffers(count);
  for (size_t buffer = 0; buffer < count; ++buffer) {
    std::string path;
    file >> path;
    bytes[buffer] = ReadAll(path);
    buffers[buffer] = MakeBuffer(bytes[buffer], D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_INDEX_BUFFER);
  }
  const auto content_of = [&]() -> std::pair<int, trees::BoundContent> {
    int id = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t block = 0;
    std::string path;
    file >> id >> width >> height >> block >> path;
    const auto data = ReadAll(path);
    trees::Picture picture = {.file = Bytes(128), .width = width, .height = height, .block_bytes = block};
    picture.file.insert(picture.file.end(), data.begin(), data.end());
    if (picture.file.size() < 128 + picture.MipBytes(0)) return {id, {}};
    return {id, {.hash = picture.Hash(0), .size = picture.Size(0)}};
  };
  std::map<int, trees::BoundContent> contents;
  for (file >> count; contents.size() < count;) contents.insert(content_of());
  struct Line {
    uint64_t trees = 0;
    size_t vertices = 0;
    UINT stride = 0;
    UINT offset = 0;
    size_t indices = 0;
    uint32_t format = 0;
    UINT index_offset = 0;
    UINT first_index = 0;
    INT base_vertex = 0;
    int slot_0 = 0;
    int slot_1 = 0;
  };
  file >> count;
  std::vector<Line> lines(count);
  uint64_t all = 0;
  for (Line& line : lines) {
    file >> line.trees >> line.vertices >> line.stride >> line.offset >> line.indices >> line.format >> line.index_offset >> line.first_index >> line.base_vertex >> line.slot_0 >> line.slot_1;
    all += line.trees;
  }
  std::set<std::pair<uint64_t, uint32_t>> bound;
  file >> count;
  for (size_t leaf = 0; leaf < count; ++leaf) {
    const auto content = content_of().second;
    bound.emplace(content.hash, content.size);
  }

  trees::Species species;
  species.packs = packs;
  std::map<uint32_t, uint32_t> kept;
  std::set<uint32_t> lost;  // ids the page writer has given up
  uint32_t next_id = 1000;
  uint32_t plain_views = 0;  // of colours, not read as sRGB: too bright at a hit, and never one with the game's own
  species.textures = {
      .find = [&](const trees::BoundContent& content) { return bound.contains({content.hash, content.size}) ? 77u : 0u; },
      .use = [&](ID3D11ShaderResourceView* view) {
        D3D11_SHADER_RESOURCE_VIEW_DESC desc = {};
        view->GetDesc(&desc);
        plain_views += (twattila::hit_textures::IsSrgb(desc.Format) ? 0u : 1u);
        return ++next_id;
      },
      .keep = [&](uint32_t id, const trees::BoundContent&) { return ++kept[id] != 0 && !lost.contains(id); },
  };
  std::map<uint32_t, uint32_t> arrived;
  uint32_t bad_blocks = 0;
  double calls_ms = 0.0;
  LARGE_INTEGER ticks = {};
  QueryPerformanceFrequency(&ticks);
  const double tick_ms = 1000.0 / static_cast<double>(ticks.QuadPart);
  // `new_ids`: every card's picture under an id nobody has seen, its content not back yet.
  const auto frame = [&](bool new_ids = false) {
    std::vector<uint32_t> answers;
    LARGE_INTEGER from = {};
    LARGE_INTEGER to = {};
    QueryPerformanceCounter(&from);
    for (const Line& line : lines) {
      const int picture = (slot_0 ? line.slot_0 : line.slot_1);
      answers.push_back(species.OnDraw(context.Get(), {.vertices = buffers[line.vertices].Get(), .stride = line.stride, .vertex_offset = line.offset, .indices = buffers[line.indices].Get(),
                                                       .index_format = static_cast<DXGI_FORMAT>(line.format), .index_offset = line.index_offset, .first_index = line.first_index,
                                                       .base_vertex = line.base_vertex, .picture = static_cast<uint32_t>(picture) + (new_ids ? 1000000u : 0u),
                                                       .content = (new_ids ? std::nullopt : std::optional(contents.at(picture)))}));
    }
    species.Send(device.Get());
    QueryPerformanceCounter(&to);
    calls_ms = static_cast<double>(to.QuadPart - from.QuadPart) * tick_ms;
    // The helper's side.
    if (auto* block = species.Shared(); block != nullptr && block->sent != block->taken) {
      const trees::Head& head = block->head;
      ++arrived[head.species];
      const uint8_t* materials = block->data.data() + trees::DataBytes(head.vertices, head.indices) - ((head.indices / 3) * 4);
      const auto* indices = reinterpret_cast<const uint32_t*>(block->data.data() + (size_t{head.vertices} * (12 + sizeof(trees::Attributes))));
      bool right = head.vertices != 0 && head.indices != 0 && head.barks + head.bands <= 16 && (head.bands == 0) == (head.leaf_texture == 0) && block->trees[head.species - 1] == head.tree;
      for (uint32_t index = 0; index < head.indices; ++index) right = right && indices[index] < head.vertices;
      for (uint32_t triangle = 0; triangle < head.indices / 3; ++triangle) {
        right = right && (triangle < head.trunk_triangles ? materials[triangle] < head.barks : (materials[triangle] >= head.barks && materials[triangle] < head.barks + head.bands));
      }
      // Behind them the corners' crown values: none on the trunk, the leaves' least at 0 and their most at 255.
      const std::span<const uint8_t> crowns(materials + (head.indices / 3), size_t{head.indices / 3} * 3);
      const auto trunk = crowns.first(size_t{head.trunk_triangles} * 3);
      const auto leaves = crowns.subspan(trunk.size());
      right = right && std::ranges::all_of(trunk, [](uint8_t crown) { return crown == 0; }) && (head.bands < 2 || (std::ranges::min(leaves) == 0 && std::ranges::max(leaves) == 255));
      bad_blocks += static_cast<uint32_t>(!right);
      std::atomic_ref(block->states[head.species - 1]).store(trees::STATE_BAKED);
      std::atomic_ref(block->taken).store(block->sent);
    }
    Sleep(1);
    return answers;
  };
  std::vector<uint32_t> answers;
  std::vector<double> times;
  const auto began = GetTickCount64();
  uint32_t last_new = 0;
  uint32_t frames = 0;
  for (; frames - last_new < 200 && GetTickCount64() - began < 90000; ++frames) {
    const size_t before = arrived.size();
    answers = frame();
    times.push_back(calls_ms);
    if (arrived.size() != before || species.Known() == nullptr) {
      last_new = frames;
    }
  }
  // The truth: the corners a draw reads, on the processor, and its picture, looked up in the packs by hand.
  const trees::Index& index = *species.Known();
  uint64_t named = 0;
  uint64_t wrong = 0;
  std::set<uint32_t> drawn;
  std::map<std::string, uint64_t> seasons;
  std::set<std::string> without;
  for (size_t line = 0; line < lines.size(); ++line) {
    const Line& draw = lines[line];
    uint32_t least = UINT32_MAX;
    for (UINT corner = 0; corner < 6; ++corner) {
      least = std::min<uint32_t>(least, trees::Read<uint16_t>(bytes[draw.indices], draw.index_offset + ((size_t{draw.first_index} + corner) * 2)));
    }
    const auto& content = contents.at(draw.slot_1);
    trees::CardKey key = {.hash = content.hash, .size = content.size};
    std::memcpy(key.corners.data(), bytes[draw.vertices].data() + draw.offset + (static_cast<size_t>(draw.base_vertex + static_cast<int64_t>(least)) * 12), sizeof(key.corners));
    if (answers[line] == 0) {
      without.insert(std::format("{:016X} {}x{}", content.hash, content.size & 0xFFFFu, content.size >> 16u));
      continue;
    }
    named += draw.trees;
    drawn.insert(answers[line]);
    seasons[std::string(trees::SEASONS[species.SeasonOf(answers[line])])] += draw.trees;
    const auto found = index.cards.find(key);
    if (found == index.cards.end() || std::ranges::none_of(found->second, [&](const auto& candidate) { return index.files[candidate.file].name == species.NameOf(answers[line]); })) {
      wrong += draw.trees;
    }
  }
  Check(named == all && wrong == 0, std::format("{} of {} trees named ({} by another card's name), {} kinds, {} pictures without a tree", named, all, wrong, species.Count(), without.size()));
  std::string text;
  for (const auto& [season, number] : seasons) text += std::format(" '{}' {}", season, number);
  std::printf("  trees by the season of their picture:%s\n", text.c_str());
  Check(bad_blocks == 0 && !drawn.empty() && std::ranges::all_of(drawn, [&](uint32_t number) { return arrived[number] == 1; }) && arrived.size() == drawn.size(),
        std::format("{} trees reached the block, once each, whole ({} not)", arrived.size(), bad_blocks));
  Check(plain_views == 0, std::format("{} pictures made here, {} of them not read as the game reads them", next_id - 1000, plain_views));
  if (!drawn.empty() && !slot_0) {
    const uint32_t gone = *drawn.begin();
    std::atomic_ref(species.Shared()->states[gone - 1]).store(trees::STATE_NONE);
    for (uint32_t more = 0; more < 200; ++more) frame();
    Check(arrived[gone] == 2, std::format("a tree the helper let go of comes once more ({})", arrived[gone]));
    Check(frame(true) == answers, "cards that come back under new ids are the trees they were, from the first frame on");
    if (next_id > 1000) {
      lost.insert(next_id);
      arrived.clear();
      for (uint32_t more = 0; more < 200; ++more) frame();
      Check(arrived.size() == 1 && arrived.begin()->second == 1, std::format("the tree whose picture was let go of comes once more ({} trees)", arrived.size()));
    }
    // The helper's words of before still stand in both cases: it holds the block, and this one never takes a word back.
    const HANDLE helpers = OpenFileMappingW(FILE_MAP_ALL_ACCESS, FALSE, trees::BlockName(GetCurrentProcessId()).c_str());
    for (const bool device_again : {false, true}) {
      if (device_again) {
        species.Reset();
      } else {
        species.Forget();
      }
      arrived.clear();
      const auto from = GetTickCount64();
      while (arrived.size() < drawn.size() && GetTickCount64() - from < 20000) frame();
      Check(arrived.size() == drawn.size() && species.Known() == &index,
            std::format("{}: {} of {} trees come again, the packs read once", (device_again ? "the device made again" : "a new scene"), arrived.size(), drawn.size()));
    }
    CloseHandle(helpers);
  }
  std::ranges::sort(times);
  std::printf("  the calls of a frame (%zu draws, each a read-back and a list first): %.3f ms in the middle, %.3f at 95 %%, %.3f at most, %u frames (no quiet PC)\n", lines.size(), times[times.size() / 2],
              times[times.size() * 95 / 100], times.back(), frames);
  // Told: the finest meshes this frame drew, in the buffers byte for byte as in the packs.
  std::map<std::string, uint32_t> same;
  std::set<std::pair<size_t, size_t>> places;
  size_t near_count = 0;
  file >> near_count;
  for (size_t mesh = 0; mesh < near_count; ++mesh) {
    size_t buffer = 0;
    size_t stride = 0;
    size_t offset = 0;
    size_t base = 0;
    uint32_t material = 0;
    file >> buffer >> stride >> offset >> base >> material;
    if (stride == 60) places.emplace(buffer, offset + (base * stride));
  }
  for (const auto& tree : index.files) {
    const auto pack_bytes = index.packs.ReadFile(tree.entry);
    for (const auto& part : trees::ReadModel(pack_bytes).finest) {
      const size_t size = size_t{part.corners} * 60;
      for (const auto& [buffer, at] : places) {
        if (at + size <= bytes[buffer].size() && std::memcmp(bytes[buffer].data() + at, pack_bytes.data() + part.corners_at, size) == 0) {
          ++same[tree.name.substr(tree.name.rfind('\\') + 1) + (part.material == 74 ? " trunk" : " leaves")];
        }
      }
    }
  }
  text.clear();
  for (const auto& [name, number] : same) text += " " + name + ",";
  std::printf("  finest meshes drawn in this frame, byte for byte the pack's: %zu:%.900s\n", same.size(), text.c_str());
}
}  // namespace

int main(int argc, char** argv) {
  const std::string cell = (argc > 1 ? argv[1] : "");
  if (cell == "small" && argc > 2) {
    Small(argv[2]);
  } else {
    if (!MakeDevice()) {
      std::printf("FAIL no graphics card\n");
      return 2;
    }
    if (cell == "hash") {
      Hash();
    } else if ((cell == "packs" || cell == "facts") && argc > 2) {
      const trees::Index index(std::vector<std::filesystem::path>(argv + 2, argv + argc));
      if (cell == "packs") {
        Packs(index);
      } else {
        Facts(index);
      }
    } else if ((cell == "dump" || cell == "dump_slot_0") && argc > 3) {
      Dump(argv[2], std::vector<std::filesystem::path>(argv + 3, argv + argc), cell == "dump_slot_0");
    } else {
      std::printf("no such cell\n");
      return 2;
    }
  }
  std::printf("%s: %s\n", cell.c_str(), (failures == 0 ? "PASS" : "FAIL"));
  return failures == 0 ? 0 : 1;
}
