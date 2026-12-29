/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 *
 * The battle's waters of scene.hpp as the game's device gets them (made_by_the_game.hpp), for tw_water_light and tw_wading_waves. Behind
 * mock_reshade.hpp and scene.hpp; addon_rows.inc: addon_rows.ps1's.
 */

#pragma once

#include "../made_by_the_game.hpp"
#include "./scene.hpp"

#include "addon_rows.inc"

namespace {

namespace made = made_by_the_game;

// Bits of made::Make's `left_out`.
constexpr uint32_t WATER_STEP = 1u << made::WATER;
constexpr uint32_t SURFACE_STEP = 1u << made::DRAWN_SURFACE;
static_assert(made::STEPS[made::WATER].patch == water::OnCreateWater && made::STEPS[made::DRAWN_SURFACE].patch == twattila::drawn_surface::internal::OnCreatePipeline);

made::Standing standing;

made::Made MadeWater(const fs::path& game_shaders, uint32_t hash, uint32_t left_out = 0) {
  mock::Device game_device;
  return made::Make(&game_device, GameCode(game_shaders, hash), reshade::api::pipeline_stage::pixel_shader, 0, {}, left_out);
}

ComPtr<ID3D11PixelShader> CreateWater(const std::vector<uint8_t>& code) {
  ComPtr<ID3D11PixelShader> shader;
  Must(device->CreatePixelShader(code.data(), code.size(), nullptr, shader.GetAddressOf()), "a water shader as the game's device gets it");
  return shader;
}

// scene's shaders, and what else stands at the game's draws, behind MakeScene and with the caustics chosen (water::light_from_waves).
// M0 the patches are the add-on's, in its order, and each water has the ones it has in the game: the sun's shadow the two that take the
// rays' (forward_shadows::BATTLE_WATER), the render scale's, its own and the drawn surface's every one, the grass's and the interface's none. Planted: the surface's left out.
void MakeWaters(const fs::path& game_shaders, const fs::path& sources) {
  const std::string fault = made::OrderFault(sources);
  Bar(fault.empty(), "M0 the add-on's patches are made_by_the_game.hpp's" + (fault.empty() ? fault : ": " + fault));
  made::Start({.render_scale = RENDER_SCALE_READS, .waters = WATERS, .interface_limit = UI_LIMIT_SHADERS});
  const auto as_in_game = [](uint32_t hash, const made::Made& water) {
    const bool shadowed = std::ranges::find(twattila::forward_shadows::BATTLE_WATER, hash) != twattila::forward_shadows::BATTLE_WATER.end();
    return water.patched[made::FOG_STRENGTH] == std::ranges::binary_search(twattila::fog_layers::LAYERS, hash) && water.patched[made::RENDER_SCALE]
           && water.patched[made::SUN_SHADOW] == shadowed && water.patched[made::WATER] && !water.patched[made::GRASS] && !water.patched[made::INTERFACE_LIMIT]
           && water.patched[made::DRAWN_SURFACE];
  };
  for (const auto& shader : WATERS) {
    if (shader.hash == OWN) continue;
    const auto water = MadeWater(game_shaders, shader.hash);
    Bar(as_in_game(shader.hash, water),
        std::format("M0 {:08X}: fog strength {}, render scale {}, sun shadow {}, water {}, grass {}, interface {}, drawn surface {}", shader.hash, water.patched[made::FOG_STRENGTH],
                    water.patched[made::RENDER_SCALE], water.patched[made::SUN_SHADOW], water.patched[made::WATER], water.patched[made::GRASS],
                    water.patched[made::INTERFACE_LIMIT], water.patched[made::DRAWN_SURFACE]));
    scene.pixels[shader.hash] = CreateWater(water.code);
  }
  Bar(!as_in_game(PLANE, MadeWater(game_shaders, PLANE, SURFACE_STEP)), "M0 planted fault, the drawn surface's patch left out, must be red");
  if (!standing.Make(device.Get(), W, H)) {
    std::printf("FAIL setup: the drawn surface's targets\n");
    std::exit(1);
  }
  scene.bind_more = [](ID3D11DeviceContext* native) {
    standing.Bind(native);
    native->PSSetConstantBuffers(12, 1, scene.shadow_constants.GetAddressOf());  // the render scale's, 0: not scaled
  };
}

}  // namespace
