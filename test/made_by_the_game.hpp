/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * A shader as the game's device gets it: the game's file through the add-on's own create callbacks, in the add-on's order, then to the
 * init callbacks; and the targets that stand at the game's draws while rays are traced. A test on the file's own bytes and four targets
 * stayed green while the game refused both (Far Water From Waves, 12-25).
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <include/reshade.hpp>

#include "../src/games/twattila/borrowed_draws.hpp"
#include "../src/games/twattila/dxbc.hpp"
#include "../src/games/twattila/fog_layers.hpp"
#include "../src/games/twattila/forward_shadows.hpp"
#include "../src/games/twattila/grass_fade.hpp"
#include "../src/games/twattila/screen_space_shadows.hpp"
#include "../src/games/twattila/surface_targets.hpp"
#include "../src/games/twattila/ui_limit.hpp"
#include "../src/games/twattila/view_share.hpp"
#include "../src/games/twattila/water_effects.hpp"

namespace made_by_the_game {

// A create callback and the words addon.cpp registers it with (OrderFault).
struct Step {
  std::string_view installed_by;
  renodx::utils::pipeline::CreateCallback patch;
};
enum : size_t { FOG_STRENGTH, BORROWED, RENDER_SCALE, SUN_SHADOW, WATER, GRASS, INTERFACE_LIMIT, DRAWN_SURFACE };  // their places in STEPS
constexpr std::array<Step, 8> STEPS = {{
    {.installed_by = "  twattila::fog_layers::Install(", .patch = twattila::fog_layers::internal::OnCreatePipeline},
    {.installed_by = "    twattila::borrowed_draws::Install(", .patch = twattila::borrowed_draws::internal::OnCreatePipeline},  // never patches: makes its own build beside
    {.installed_by = "  twattila::anti_aliasing::Install(", .patch = twattila::view_share::internal::OnCreatePipeline},
    {.installed_by = "  twattila::screen_space_shadows::Install(", .patch = twattila::screen_space_shadows::internal::OnCreatePipeline},
    {.installed_by = "::RegisterOnCreateCallback(twattila::water_effects::OnCreateWater)", .patch = twattila::water_effects::OnCreateWater},
    {.installed_by = "  twattila::grass_fade::Install(", .patch = twattila::grass_fade::internal::OnCreatePipeline},
    {.installed_by = "  twattila::ui_limit::Install(", .patch = twattila::ui_limit::internal::OnCreatePipeline},
    {.installed_by = "  twattila::drawn_surface::Install(", .patch = twattila::drawn_surface::internal::OnCreatePipeline},
}};
// The modules that register one, by their file.
constexpr std::array<std::string_view, 8> PATCHING_FILES = {"addon.cpp",                "borrowed_draws.hpp",  "fog_layers.hpp", "grass_fade.hpp",
                                                            "screen_space_shadows.hpp", "surface_targets.hpp", "ui_limit.hpp",   "view_share.hpp"};

// addon.cpp's tables (a test's run.ps1 cuts them out of it).
struct Rows {
  std::span<const twattila::view_share::RegionRead> render_scale;  // RENDER_SCALE_READS
  std::span<const twattila::light_bounce::SunDraw> sun_draws;      // LIGHT_BOUNCE_DRAWS; may stay empty in a test without sun draws
  std::span<const twattila::water_effects::WaterShader> waters;    // WATER_SHADERS
  std::span<const uint32_t> grass = twattila::grass_fade::HASHES;  // GRASS_FADE_SHADERS
  std::span<const uint32_t> interface_limit;                       // UI_LIMIT_SHADERS; may stay empty in a test that does not ask who is on it
};

// The modules' lists as their Install calls and forward_shadows::Install fill them, nothing registered. Once, before the first Make.
inline void Start(const Rows& rows) {
  using namespace twattila;
  for (const auto& read : rows.render_scale) {
    auto& reads = view_share::internal::runtime.region_reads[read.shader_hash];
    reads.region_slots |= read.slots;
    reads.whole |= read.whole;
    if (read.size_slot != UINT32_MAX) reads.size_slot = read.size_slot;
  }
  view_share::internal::runtime.whole_textures.assign(view_share::WHOLE_TEXTURES.begin(), view_share::WHOLE_TEXTURES.end());
  auto& shadows = screen_space_shadows::internal::runtime;
  for (const auto& draw : rows.sun_draws) {
    shadows.sun_hashes.push_back(draw.shader_hash);
    if (draw.shadowless) {
      shadows.shadowless_lobe_reads[draw.shader_hash] = draw.shadowless_lobe_reads;
      if (draw.shadowless_clouds) shadows.cloud_hashes.push_back(draw.shader_hash);
      if (!draw.shadowless_reads.empty()) shadows.sun_reads.insert_or_assign(draw.shader_hash, draw.shadowless_reads);
    }
    [&](const auto& any) {  // not in every tree's rows
      if constexpr (requires { any.whole_light; }) {
        if (any.whole_light) shadows.whole_light_hashes.push_back(any.shader_hash);
      }
    }(draw);
    if (draw.ambient_final_sites != 0) shadows.ambient_final_sites[draw.shader_hash] = draw.ambient_final_sites;
  }
  for (const auto& rule : forward_shadows::READ_RULES) {
    if (!rule.nvidia.empty()) screen_space_shadows::SetForwardSunReads(rule.hashes, rule.nvidia);
  }
  screen_space_shadows::PatchForwardShadows(forward_shadows::BATTLE_WATER, true, true);
  screen_space_shadows::KeepWholeLight(forward_shadows::BATTLE_WATER);
  screen_space_shadows::KeepWholeLight(forward_shadows::LATE_WATER);
  screen_space_shadows::PatchForwardShadows(forward_shadows::CAMPAIGN_SEA, true, true, true);
  water_effects::water_shaders = rows.waters;
  grass_fade::internal::runtime.hashes = rows.grass;
  ui_limit::internal::runtime.hashes = rows.interface_limit;
}

struct Made {
  std::vector<uint8_t> code;        // the bytes the game's device gets
  std::array<bool, STEPS.size()> patched = {};
};

// `file`: the shader's bytes in the game's pack. `init`: the add-on's init callbacks, given the final bytes at the address the patches
// know them by (view_share OriginalHash, drawn_surface CodeBefore), the game's hash and `shader` as the pipeline.
// `left_out`: planted faults, a bit a step of STEPS.
inline Made Make(reshade::api::device* device, std::span<const uint8_t> file, reshade::api::pipeline_stage stage, uint64_t shader = 0,
                 std::initializer_list<renodx::utils::pipeline::InitCallback> init = {}, uint32_t left_out = 0) {
  reshade::api::shader_desc desc = {};
  desc.code = file.data();
  desc.code_size = file.size();
  const reshade::api::pipeline_subobject subobject = {(stage == reshade::api::pipeline_stage::vertex_shader ? reshade::api::pipeline_subobject_type::vertex_shader
                                                                                                             : reshade::api::pipeline_subobject_type::pixel_shader),
                                                      1, &desc};
  Made made;
  for (size_t step = 0; step < STEPS.size(); ++step) {
    if ((left_out & (1u << step)) == 0) made.patched[step] = STEPS[step].patch(device, {}, 1, &subobject);
  }
  const auto* bytes = static_cast<const uint8_t*>(desc.code);
  made.code.assign(bytes, bytes + desc.code_size);
  renodx::utils::pipeline::PipelineInfo info;
  info.pipeline = {shader};
  info.shader_details.push_back({.subobject_index = 0, .shader_hash = renodx::utils::hash::ComputeCRC32(file.data(), file.size()), .stage = stage});
  for (const auto callback : init) callback(&info, 1, &subobject);
  return made;
}

// The three targets and the rows object_motion.hpp has bound at every listed draw while rays are traced: the face's word, the motion and
// the depths, beside the test's own targets. Bind after them; the draw under test must leave all three where they are (Stand).
struct Standing {
  std::array<Microsoft::WRL::ComPtr<ID3D11RenderTargetView>, 3> targets;
  std::array<Microsoft::WRL::ComPtr<ID3D11Texture2D>, 3> textures;
  Microsoft::WRL::ComPtr<ID3D11Buffer> rows;

  bool Make(ID3D11Device* native, UINT width, UINT height) {
    constexpr std::array<DXGI_FORMAT, 3> FORMATS = {DXGI_FORMAT_R32_UINT, DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R32G32_FLOAT};
    for (size_t index = 0; index < FORMATS.size(); ++index) {
      const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = 1, .Format = FORMATS[index], .SampleDesc = {.Count = 1},
                                         .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE};
      if (FAILED(native->CreateTexture2D(&desc, nullptr, textures[index].ReleaseAndGetAddressOf()))) return false;
      if (FAILED(native->CreateRenderTargetView(textures[index].Get(), nullptr, targets[index].ReleaseAndGetAddressOf()))) return false;
    }
    // A pixel's place from the eye: dot(row.xyz, (x, y, 1)) x its view depth.
    const std::array<std::array<float, 4>, 3> values = {{{1.f / static_cast<float>(width), 0.f, -0.5f, 0.f}, {0.f, 1.f / static_cast<float>(height), -0.5f, 0.f}, {0.f, 0.f, 1.f, 0.f}}};
    const D3D11_BUFFER_DESC desc = {.ByteWidth = sizeof(values), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = values.data()};
    return SUCCEEDED(native->CreateBuffer(&desc, &data, rows.ReleaseAndGetAddressOf()));
  }

  void Bind(ID3D11DeviceContext* context) const {
    static_assert(twattila::dxbc::FACE_TARGET == 5 && twattila::dxbc::MOTION_TARGET == 6 && twattila::dxbc::MOTION_DEPTH_TARGET == 7);
    std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> bound = {};
    Microsoft::WRL::ComPtr<ID3D11DepthStencilView> depth;
    context->OMGetRenderTargets(static_cast<UINT>(bound.size()), bound.data(), depth.GetAddressOf());
    auto all = bound;
    for (size_t index = 0; index < targets.size(); ++index) all[twattila::dxbc::FACE_TARGET + index] = targets[index].Get();
    context->OMSetRenderTargets(static_cast<UINT>(all.size()), all.data(), depth.Get());
    context->PSSetConstantBuffers(twattila::dxbc::FACE_ROWS_SLOT, 1, rows.GetAddressOf());
    for (auto* view : bound) {
      if (view != nullptr) view->Release();
    }
  }

  [[nodiscard]] bool Stand(ID3D11DeviceContext* context) const {
    std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> bound = {};
    context->OMGetRenderTargets(static_cast<UINT>(bound.size()), bound.data(), nullptr);
    bool same = true;
    for (size_t index = 0; index < targets.size(); ++index) same = same && bound[twattila::dxbc::FACE_TARGET + index] == targets[index].Get();
    for (auto* view : bound) {
      if (view != nullptr) view->Release();
    }
    return same;
  }
};

// STEPS against the add-on (`sources`: src/games/twattila): what differs, empty: nothing. A new patch, or one moved, fails every test
// that asks this, until STEPS has it.
inline std::string OrderFault(const std::filesystem::path& sources) {
  const auto text_of = [](const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file), {});
  };
  const std::string addon = text_of(sources / "addon.cpp");
  size_t last = 0;
  for (const auto& step : STEPS) {
    const size_t at = addon.find(step.installed_by);
    if (at == std::string::npos) return std::format("addon.cpp has no \"{}\"", step.installed_by);
    if (at < last) return std::format("addon.cpp registers \"{}\" before the step ahead of it", step.installed_by);
    if (addon.find(step.installed_by, at + 1) != std::string::npos) return std::format("addon.cpp has \"{}\" twice", step.installed_by);
    last = at;
  }
  constexpr std::string_view REGISTRATION = "::RegisterOnCreateCallback(";
  size_t files = 0;
  for (const auto& entry : std::filesystem::directory_iterator(sources)) {
    if (entry.path().extension() != ".hpp" && entry.path().extension() != ".cpp") continue;
    const std::string text = text_of(entry.path());
    const size_t at = text.find(REGISTRATION);
    if (at == std::string::npos) continue;
    const std::string name = entry.path().filename().string();
    if (std::ranges::find(PATCHING_FILES, name) == PATCHING_FILES.end()) return std::format("{} patches shaders too", name);
    if (text.find(REGISTRATION, at + 1) != std::string::npos) return std::format("{} patches shaders twice", name);
    ++files;
  }
  return (files == PATCHING_FILES.size() ? std::string() : std::format("{} files patch shaders, not {}", files, PATCHING_FILES.size()));
}

}  // namespace made_by_the_game
