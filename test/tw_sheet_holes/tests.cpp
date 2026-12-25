/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

// Cloth with holes in the sun's rays (R-3345): the helper's own trace (rt_trace.cs_6_5.hlsl) on the graphics card, the sun straight up.
// Cloth stands in three records: whole; with its game's mask as Warhammer III and Pharaoh have it (masked and marked as a cut-out);
// with its mask as Shogun 2 has it (masked alone).
// 1. Strips of 16 x 16 pixels, one a row of the table, each with every cloth: the cloth under two folds of its own; the same with
//    another flag 5 m up; a board 2 m behind the cloth. The mask has holes over a third of each strip, away from the strips' edges.
//    With Smooth Banner Shadows on, a cloth's own folds take nothing: the light is a whole cloth's within 1 %, and the board gets the
//    cloth's shadow with its holes in it. With it off every fold counts. The nearest thing met is right too (0: none).
//    Three ways to the sheet: before the rays for NRD's SIGMA (rt_sun_pixel.hlsli), after a ray that met cloth nearby (rt_sun.hlsli
//    ShownSheet) with Coloured Shadows on and with it off (there SUN_SHEET_NEAR says so).
// 2. What each record lets through where a path meets it: cloth 0.35, with holes too; a leaf 0.25; the paths' and the reference's.
// Planted faults: each of the changed lines as it stood before must fail the rows it was changed for, and no other; so must a ray that
// passes any cloth nearby instead of the pixel's own.
// tests.exe <repository> <folder of dxcompiler.dll> <scratch folder>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "../tw_rt_neeat/gpu.hpp"

namespace {

using gpu::ComPtr;

// rt_scene.hlsli
constexpr uint32_t SUN_SHADOWS = 1u;
constexpr uint32_t CLOTH_LIGHT = 16u;
constexpr uint32_t NRD_SUN = 2097152u;
constexpr uint32_t SHEETS_MET = 1u << 25;
constexpr uint32_t SHEETS_UNSELFED = 67108864u;
constexpr uint32_t PART_SUN = 1u << 30;
constexpr uint32_t MASKED = 1u;
constexpr uint32_t THIN = 2u;
constexpr uint32_t GRASS = 8u;
constexpr uint32_t LEAF = 16u;
constexpr float THIN_TRANSMITTANCE = 0.35f;
constexpr float LEAF_TRANSMITTANCE = 0.25f;

constexpr uint32_t SIDE = 16;  // a strip's pixels
constexpr float STEP = 0.05f;  // metres a pixel
constexpr float CAMERA = 10.f;
constexpr uint32_t FIRST_HOLE = 10;  // the mask's columns from here on are holes

enum Kind : uint8_t { BOARD, FLAG, WHOLE, CUT_OUT, SHOGUN, KINDS };
constexpr std::array<uint32_t, KINDS> FLAGS = {0u, THIN, THIN, THIN | MASKED | GRASS, THIN | MASKED};

struct Hung {
  Kind kind;
  float height;
};
struct Strip {
  std::string name;
  Kind cloth;
  std::vector<Hung> hung;
  int folds = 0;    // the cloth's own over the pixel, the first 1 m up
  float over = 0.f;  // the lowest other cloth's height over it (0: none)
  bool behind = false;  // the pixel is the board's, `over` the cloth itself
};

bool failed = false;
void Report(bool passed, const std::string& text) {
  std::printf("%s %s\n", passed ? "PASS" : "FAIL", text.c_str());
  failed = failed || !passed;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 4) {
    std::printf("usage: tests.exe <repository> <dxc folder> <scratch folder>\n");
    return 2;
  }
  const std::filesystem::path repository = argv[1];
  const std::filesystem::path scratch = argv[3];
  const std::string helper = (repository / "src\\games\\twattila\\dlaa_helper").string();
  gpu::Device gpu(argv[2]);

  // A fault: `from` (once in the helper's `file`) replaced by `to`, and the strips it must fail in each of the three ways.
  struct Fault {
    const char* name;
    const char* file;
    const char* from;
    const char* to;
    std::vector<std::string> sigma;
    std::vector<std::string> coloured;
    std::vector<std::string> plain;
  };
  // A kernel of the helper's or this test's, with a fault's changed file beside a copy of it.
  int copies = 0;
  const auto compile = [&](const std::string& source, std::vector<std::string> flags, const Fault* fault) {
    const std::filesystem::path folder = scratch / std::format("kernel_{}", copies++);
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);
    const std::filesystem::path kernel = folder / std::filesystem::path(source).filename();
    std::filesystem::copy_file(source, kernel);
    if (fault != nullptr) {
      std::ifstream file(std::filesystem::path(helper) / fault->file, std::ios::binary);
      std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
      const std::string from = fault->from;
      const size_t at = text.find(from);
      if (at == std::string::npos || text.find(from, at + 1) != std::string::npos) gpu::Fail(std::format("not once in {}: {}", fault->file, from));
      text.replace(at, from.size(), fault->to);
      std::ofstream(folder / fault->file, std::ios::binary) << text;
    }
    flags.insert(flags.end(), {"-I", helper});
    return gpu.Compile(kernel.string(), "main", flags);
  };

  // The strips and what hangs over them.
  std::vector<Strip> strips;
  for (const auto& [cloth, name] : {std::pair{WHOLE, "whole cloth"}, std::pair{CUT_OUT, "cloth with holes"}, std::pair{SHOGUN, "Shogun 2's cloth with holes"}}) {
    strips.push_back({std::format("{} under its folds", name), cloth, {{cloth, 0.f}, {cloth, 1.f}, {cloth, 1.5f}}, 2});
    strips.push_back({std::format("{} under its folds and a flag", name), cloth, {{cloth, 0.f}, {cloth, 1.f}, {cloth, 1.5f}, {FLAG, 5.f}}, 2, 5.f});
    strips.push_back({std::format("a board behind {}", name), cloth, {{BOARD, 0.f}, {cloth, 2.f}}, 0, 2.f, true});
  }
  const std::vector<std::string> own_cloth = {strips[3].name, strips[4].name, strips[6].name, strips[7].name};
  const std::vector<std::string> boards = {strips[2].name, strips[5].name, strips[8].name};
  const std::vector<std::string> none;
  const uint32_t across = static_cast<uint32_t>(strips.size()) * SIDE;

  // One bottom level, a geometry a kind: its record's number.
  std::array<std::vector<std::array<float, 3>>, KINDS> corners;
  std::array<std::vector<uint32_t>, KINDS> uvs;
  std::vector<std::array<float, 4>> positions(size_t{across} * SIDE);
  const float half_height = SIDE * STEP * 0.5f;
  for (size_t strip = 0; strip < strips.size(); ++strip) {
    const float left = (static_cast<float>(strip * SIDE) - across * 0.5f) * STEP;
    const float right = left + SIDE * STEP;
    for (const auto& [kind, height] : strips[strip].hung) {
      const std::array<std::array<float, 3>, 4> quad = {{{left, height, -half_height}, {right, height, -half_height}, {right, height, half_height}, {left, height, half_height}}};
      constexpr uint32_t ONE = 0x3C00u;  // a half
      constexpr std::array<uint32_t, 4> QUAD_UVS = {0u, ONE, ONE | (ONE << 16), ONE << 16};
      for (const size_t corner : {0, 1, 2, 0, 2, 3}) {
        corners[kind].push_back(quad[corner]);
        uvs[kind].push_back(QUAD_UVS[corner]);
      }
    }
    for (uint32_t y = 0; y < SIDE; ++y) {
      for (uint32_t x = 0; x < SIDE; ++x) {
        positions[y * across + strip * SIDE + x] = {left + (x + 0.5f) * STEP, 0.f, (y + 0.5f) * STEP - half_height, CAMERA};
      }
    }
  }
  std::vector<std::array<float, 3>> all_corners;
  std::vector<uint32_t> all_uvs;
  std::array<std::array<uint32_t, 4>, KINDS> records;
  for (size_t kind = 0; kind < KINDS; ++kind) {
    records[kind] = {static_cast<uint32_t>(all_uvs.size()), 0u, FLAGS[kind] << 16, std::bit_cast<uint32_t>(0.5f)};
    all_corners.insert(all_corners.end(), corners[kind].begin(), corners[kind].end());
    all_uvs.insert(all_uvs.end(), uvs[kind].begin(), uvs[kind].end());
  }
  const ComPtr<ID3D12Resource> vertices = gpu.Upload(all_corners.data(), all_corners.size() * sizeof(all_corners[0]));
  std::array<D3D12_RAYTRACING_GEOMETRY_DESC, KINDS> geometries;
  for (size_t kind = 0; kind < KINDS; ++kind) {
    geometries[kind] = {.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES,
                        .Flags = (kind == BOARD) ? D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE : D3D12_RAYTRACING_GEOMETRY_FLAG_NO_DUPLICATE_ANYHIT_INVOCATION,
                        .Triangles = {.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT,
                                      .VertexCount = static_cast<UINT>(corners[kind].size()),
                                      .VertexBuffer = {.StartAddress = vertices->GetGPUVirtualAddress() + records[kind][0] * sizeof(all_corners[0]), .StrideInBytes = 12}}};
  }
  const auto build = [&](const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS& inputs) {
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO sizes = {};
    gpu.device->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &sizes);
    const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER,
                                      .Width = sizes.ResultDataMaxSizeInBytes,
                                      .Height = 1,
                                      .DepthOrArraySize = 1,
                                      .MipLevels = 1,
                                      .SampleDesc = {.Count = 1},
                                      .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR,
                                      .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS};
    ComPtr<ID3D12Resource> built;
    if (FAILED(gpu.device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE, nullptr, IID_PPV_ARGS(&built)))) {
      gpu::Fail("ray structure");
    }
    const ComPtr<ID3D12Resource> room = gpu.Buffer(sizes.ScratchDataSizeInBytes);
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC work = {
        .DestAccelerationStructureData = built->GetGPUVirtualAddress(), .Inputs = inputs, .ScratchAccelerationStructureData = room->GetGPUVirtualAddress()};
    gpu.list->BuildRaytracingAccelerationStructure(&work, 0, nullptr);
    gpu.Finish();
    return built;
  };
  const ComPtr<ID3D12Resource> bottom = build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL,
                                               .NumDescs = static_cast<UINT>(geometries.size()),
                                               .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
                                               .pGeometryDescs = geometries.data()});
  D3D12_RAYTRACING_INSTANCE_DESC instance = {.InstanceMask = 1, .AccelerationStructure = bottom->GetGPUVirtualAddress()};
  instance.Transform[0][0] = instance.Transform[1][1] = instance.Transform[2][2] = 1.f;
  const ComPtr<ID3D12Resource> instances = gpu.Upload(&instance, sizeof(instance));
  const ComPtr<ID3D12Resource> top = build({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL,
                                            .NumDescs = 1,
                                            .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
                                            .InstanceDescs = instances->GetGPUVirtualAddress()});

  std::array<std::array<float, 4>, 16> sun = {};
  sun[0] = {0.f, 1.f, 0.f, 1.f};
  sun[1] = {0.f, CAMERA, 0.f, 1.f};
  std::vector<uint8_t> mask(SIDE * SIDE);
  for (size_t texel = 0; texel < mask.size(); ++texel) mask[texel] = (texel % SIDE < FIRST_HOLE) ? 255 : 0;
  const ComPtr<ID3D12Resource> mask_texture = gpu.Texture(SIDE, SIDE, DXGI_FORMAT_R8_UNORM);
  const ComPtr<ID3D12Resource> sun_texture = gpu.Texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const ComPtr<ID3D12Resource> positions_texture = gpu.Texture(across, SIDE, DXGI_FORMAT_R32G32B32A32_FLOAT);
  const ComPtr<ID3D12Resource> rays_texture = gpu.Texture(across, SIDE, DXGI_FORMAT_R32G32_FLOAT);
  gpu.WriteTexture(mask_texture.Get(), mask.data(), 1);
  gpu.WriteTexture(sun_texture.Get(), sun.data(), 16);
  gpu.WriteTexture(positions_texture.Get(), positions.data(), 16);
  gpu.Finish();
  const ComPtr<ID3D12Resource> records_buffer = gpu.Upload(records.data(), sizeof(records));
  const ComPtr<ID3D12Resource> uvs_buffer = gpu.Upload(all_uvs.data(), all_uvs.size() * 4);
  // The mask's entry where the helper reads it through its table of textures (rt_hit_textures.hlsli): view 0, one mip. Before that table
  // it is the atlas's first slice; a kernel leaves out what it does not have.
  const std::array<uint32_t, 4> entry = {0u, 0u, 1u, SIDE | (SIDE << 16)};
  const ComPtr<ID3D12Resource> entry_buffer = gpu.Upload(entry.data(), sizeof(entry));
  const gpu::View mask_view = {.resource = mask_texture.Get(), .format = DXGI_FORMAT_R8_UNORM};
  const gpu::Views views = {{"positions", {.resource = positions_texture.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT}},
                            {"sun", {.resource = sun_texture.Get(), .format = DXGI_FORMAT_R32G32B32A32_FLOAT}},
                            {"records", {.resource = records_buffer.Get(), .format = DXGI_FORMAT_R32G32B32A32_UINT, .elements = KINDS}},
                            {"uv_pool", {.resource = uvs_buffer.Get(), .format = DXGI_FORMAT_R32_UINT, .elements = static_cast<UINT>(all_uvs.size())}},
                            {"alpha_atlas", mask_view},
                            {"hit_texture_table", {.resource = entry_buffer.Get(), .elements = 1, .stride = 16}},
                            {"hit_texture_views", mask_view},
                            {"sun_rays", {.resource = rays_texture.Get(), .format = DXGI_FORMAT_R32G32_FLOAT}}};

  // The camera straight down, a pixel STEP wide, the near plane at 1 m (rt_camera.hlsli PixelSunStart takes its pixel from it).
  constexpr float FOCAL = 2.f * CAMERA / (SIDE * STEP);
  const std::array<std::array<float, 4>, 4> down = {{{FOCAL * SIDE / across, 0.f, 0.f, 0.f}, {0.f, 0.f, FOCAL, 0.f}, {0.f, -1.f, 0.f, CAMERA - 1.f}, {0.f, -1.f, 0.f, CAMERA}}};
  // The strips that show another light or distance than the table's.
  const auto wrong_strips = [&](gpu::Pass* pass, bool sigma, bool coloured, bool smooth, bool print) {
    gpu.Bind(pass, views, top->GetGPUVirtualAddress());
    gpu.Set(pass, "Settings", "frame", 1u);
    gpu.Set(pass, "Settings", "flags",
            SUN_SHADOWS | SHEETS_MET | PART_SUN | (sigma ? NRD_SUN : 0u) | (coloured ? CLOTH_LIGHT : 0u) | (smooth ? SHEETS_UNSELFED : 0u));
    gpu.Set(pass, "Settings", "width", across);
    gpu.Set(pass, "Settings", "height", SIDE);
    gpu.Set(pass, "Settings", "sun_cone", 1.0e-3f);
    gpu.Set(pass, "Settings", "shadow_rays", 1u);
    gpu.Set(pass, "Paths", "view_projection", down);
    const std::vector<std::array<float, 2>> before(positions.size(), {-1.f, -1.f});  // no strip passes on an earlier run's numbers
    gpu.WriteTexture(rays_texture.Get(), before.data(), 8);
    gpu.Finish();
    gpu.Dispatch(pass, (across + 7) / 8, (SIDE + 7) / 8, 1);
    gpu.Finish();
    const auto rays = gpu.ReadTexture<std::array<float, 2>>(rays_texture.Get());
    std::vector<std::string> wrong;
    for (size_t strip = 0; strip < strips.size(); ++strip) {
      const Strip& each = strips[strip];
      size_t off = 0;
      for (const bool hole : {false, true}) {
        const bool cut = hole && each.cloth != WHOLE;
        const bool under_cloth = each.over > 0.f && !(each.behind && cut);
        const int folds = (smooth || cut) ? 0 : each.folds;
        const float share = coloured ? THIN_TRANSMITTANCE : 0.f;
        const float light = static_cast<float>(std::pow(share, folds + (under_cloth ? 1 : 0)));
        const float nearest = (folds > 0) ? 1.f : (under_cloth ? each.over : 0.f);
        std::array<float, 2> least = {1.0e9f, 1.0e9f};
        std::array<float, 2> most = {-1.0e9f, -1.0e9f};
        // Inside the strip and off the holes' edge.
        for (uint32_t y = 2; y < SIDE - 2; ++y) {
          for (uint32_t x = (hole ? FIRST_HOLE + 2 : 2); x < (hole ? SIDE - 2 : FIRST_HOLE - 2); ++x) {
            const std::array<float, 2>& ray = rays[y * across + strip * SIDE + x];
            for (size_t part = 0; part < 2; ++part) {
              least[part] = std::min(least[part], ray[part]);
              most[part] = std::max(most[part], ray[part]);
            }
            const bool light_right = std::abs(ray[0] - light) <= 0.01f * light;
            // The ray's start stands up to 0.1 m off the surface.
            const bool nearest_right = (nearest == 0.f) ? ray[1] == 0.f : (ray[1] > nearest - 0.1f && ray[1] < nearest + 0.01f);
            off += (light_right && nearest_right) ? 0 : 1;
          }
        }
        if (print) {
          std::printf("     %-48s %-9s light %.4f to %.4f (%.4f), nearest %.3f to %.3f m (%.1f)\n", each.name.c_str(), hole ? "its holes" : "its cloth", least[0], most[0],
                      light, least[1], most[1], nearest);
        }
      }
      if (off != 0) wrong.push_back(each.name);
    }
    return wrong;
  };
  const auto listed = [](const std::vector<std::string>& names) {
    std::string text;
    for (const std::string& name : names) text += (text.empty() ? "" : ", ") + name;
    return text.empty() ? std::string("none") : text;
  };

  const std::string trace = helper + "\\rt_trace.cs_6_5.hlsl";
  gpu::Pass shipped = compile(trace, {}, nullptr);
  gpu::Pass shipped_sigma = compile(trace, {"-D", "NRD_AO_HIT_DISTANCE"}, nullptr);
  for (const bool smooth : {true, false}) {
    for (const auto& [sigma, coloured, name] : {std::tuple{true, true, "SIGMA, Coloured Shadows on"}, std::tuple{false, true, "Coloured Shadows on"}, std::tuple{false, false, "Coloured Shadows off"}}) {
      const std::vector<std::string> wrong = wrong_strips(sigma ? &shipped_sigma : &shipped, sigma, coloured, smooth, true);
      Report(wrong.empty(), std::format("Smooth Banner Shadows {}, {}: strips that are wrong: {}", smooth ? "on" : "off", name, listed(wrong)));
    }
  }
  const std::vector<Fault> faults = {
      {"SIGMA's sheet has no holes", "rt_sun_pixel.hlsli", "((records[record].z >> 16) & RECORD_THIN) != 0u) {",
       "((records[record].z >> 16) & (RECORD_GRASS | RECORD_MASKED | RECORD_THIN)) == RECORD_THIN) {", own_cloth, none, none},
      {"the shown sheet has no holes", "rt_sun.hlsli", "(((records[record].z >> 16) & RECORD_THIN) != 0u) ? record : NO_SHEET;",
       "(((records[record].z >> 16) & (RECORD_GRASS | RECORD_MASKED | RECORD_THIN)) == RECORD_THIN) ? record : NO_SHEET;", none, own_cloth, own_cloth},
      {"the cloth nearby has no holes", "rt_sun.hlsli", "& RECORD_THIN) != 0u;", "& (RECORD_GRASS | RECORD_MASKED | RECORD_THIN)) == RECORD_THIN;", none, none, own_cloth},
      {"any cloth nearby is passed", "rt_sun.hlsli", "if (record == sheet && met < SHEET_SELF_REACH) continue;",
       "if ((record_flags & RECORD_THIN) != 0u && met < SHEET_SELF_REACH) continue;", boards, boards, none},
  };
  for (const Fault& fault : faults) {
    gpu::Pass changed = compile(trace, {}, &fault);
    gpu::Pass changed_sigma = compile(trace, {"-D", "NRD_AO_HIT_DISTANCE"}, &fault);
    const std::vector<std::string> sigma = wrong_strips(&changed_sigma, true, true, true, false);
    const std::vector<std::string> coloured = wrong_strips(&changed, false, true, true, false);
    const std::vector<std::string> plain = wrong_strips(&changed, false, false, true, false);
    Report(sigma == fault.sigma && coloured == fault.coloured && plain == fault.plain,
           std::format("fault \"{}\" fails its strips alone: SIGMA {}; Coloured Shadows on {}; off {}", fault.name, listed(sigma), listed(coloured), listed(plain)));
  }

  // 2. The paths' share by the record.
  struct Share {
    const char* name;
    uint32_t flags;
    float share;
  };
  constexpr std::array<Share, 6> SHARES = {{{"a solid", 0u, 0.f},
                                            {"whole cloth", THIN, THIN_TRANSMITTANCE},
                                            {"cloth with holes", THIN | MASKED | GRASS, THIN_TRANSMITTANCE},
                                            {"Shogun 2's cloth with holes", THIN | MASKED, THIN_TRANSMITTANCE},
                                            {"a leaf", MASKED | LEAF, LEAF_TRANSMITTANCE},
                                            {"a soldier's cut-out", MASKED | GRASS, 0.f}}};
  std::array<std::array<uint32_t, 4>, SHARES.size()> share_records = {};
  for (size_t index = 0; index < SHARES.size(); ++index) share_records[index][2] = SHARES[index].flags << 16;
  const ComPtr<ID3D12Resource> share_records_buffer = gpu.Upload(share_records.data(), sizeof(share_records));
  const ComPtr<ID3D12Resource> shares_buffer = gpu.Buffer(sizeof(float) * SHARES.size());
  const auto wrong_shares = [&](const std::vector<std::string>& flags, const Fault* fault, bool print) {
    gpu::Pass pass = compile((repository / "test\\tw_sheet_holes\\share.hlsl").string(), flags, fault);
    gpu.Bind(&pass, {{"records", {.resource = share_records_buffer.Get(), .format = DXGI_FORMAT_R32G32B32A32_UINT, .elements = static_cast<UINT>(SHARES.size())}},
                     {"shares", {.resource = shares_buffer.Get(), .elements = static_cast<UINT>(SHARES.size()), .stride = 4}}});
    gpu.Dispatch(&pass, static_cast<uint32_t>(SHARES.size()), 1, 1);
    gpu.Finish();
    const std::vector<float> shares = gpu.Read<float>(shares_buffer.Get(), SHARES.size());
    std::vector<std::string> wrong;
    for (size_t index = 0; index < SHARES.size(); ++index) {
      if (print) std::printf("     %-48s lets %.4f through (%.4f)\n", SHARES[index].name, shares[index], SHARES[index].share);
      if (shares[index] != SHARES[index].share) wrong.emplace_back(SHARES[index].name);
    }
    return wrong;
  };
  const std::vector<std::string> as_a_leaf = {SHARES[3].name};
  const std::vector<std::string> reference_flags = {"-D", "REFERENCE"};
  for (const bool reference : {false, true}) {
    const std::vector<std::string> flags = reference ? reference_flags : none;
    const Fault leaf_first = reference
                                 ? Fault{.file = "rt_reference.hlsli",
                                         .from = "if ((record_flags & RECORD_THIN) != 0u) return THIN_TRANSMITTANCE;",
                                         .to = "if ((record_flags & (RECORD_MASKED | RECORD_GRASS)) == RECORD_MASKED) return LEAF_TRANSMITTANCE;\n"
                                               "  if ((record_flags & RECORD_THIN) != 0u) return THIN_TRANSMITTANCE;"}
                                 : Fault{.file = "rt_path.hlsli",
                                         .from = "const float transmittance = ((record_flags & RECORD_THIN) != 0u) ? THIN_TRANSMITTANCE : (",
                                         .to = "const float transmittance = ((record_flags & (RECORD_MASKED | RECORD_GRASS)) == RECORD_MASKED) ? LEAF_TRANSMITTANCE : "
                                               "((record_flags & RECORD_THIN) != 0u) ? THIN_TRANSMITTANCE : ("};
    const char* whose = reference ? "the reference's" : "the paths'";
    const std::vector<std::string> wrong = wrong_shares(flags, nullptr, true);
    Report(wrong.empty(), std::format("the light {} hits let through: records that are wrong: {}", whose, listed(wrong)));
    const std::vector<std::string> caught = wrong_shares(flags, &leaf_first, false);
    Report(caught == as_a_leaf, std::format("fault \"a leaf is asked for before cloth\", {}: fails its record alone: {}", whose, listed(caught)));
  }
  std::printf("%s\n", failed ? "FAIL tw_sheet_holes" : "PASS tw_sheet_holes");
  return failed ? 1 : 0;
}
