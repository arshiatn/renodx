/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11_1.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <optional>
#include <span>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include <include/reshade.hpp>

#include <embed/shaders.h>

#include "../../utils/command_action.hpp"
#include "../../utils/directx.hpp"
#include "../../utils/hash.hpp"
#include "../../utils/log.hpp"
#include "../talesofarise_dlss/constant_mirror.hpp"
#include "../talesofarise_dlss/matrix.hpp"
#include "../talesofarise_dlss/native_state.hpp"
#include "../twattila/light_bounce.hpp"
#include "../twattila/rt_core.hpp"
#include "../twpharaohdynasties/rt_outside_view_leaf_gs.h"
#include "../twpharaohdynasties/rt_outside_view_world_gs.h"
#include "./rt_particle_quads_gs.h"
#include "../twwarhammer3/rt_outside_view_gs.h"
#include "./upscaling.hpp"

// Ray tracing (Experimental): Shogun 2's scene through the Total War helper (twattila/rt_core.hpp; renodx-tw-dlaa64.exe
// next to the addon, its own D3D12 device with DXR). The scene: every G-buffer draw (rt0-2 RGBA16F, depth written,
// unblended; leaves alpha-tested against their diffuse alpha: rt_core's SceneCoverage), streamed out through the game's
// own vertex shaders (soldiers and horses every frame: HOST.skinned_code). The camera: camera_VS_PS (view_projection c10-c13 as
// uploaded, jittered as the scene was drawn; the position c0; the render size g_viewport_dimensions c38) from the
// game's uploads (talesofarise_dlss/constant_mirror.hpp). At the frame's first sun light draw (sunlight00-03, the
// addon's; one draw a frame in all 37 frame traces, at every quality and on the campaign map): rt_sun from its lighting_VS_PS (the sun from c0, its colour c1, the ambient cube c3-c8: the trace's sun, the
// paths' sun and sky), the G-buffer guides when the reflections or paths want them (rt_guides) and the trace (its
// readable depth); the traced sun and ambient visibility at t40 / t41 for those draws (shaders/rt_sun.hlsli: the darker
// of them and the game's shadow mask and AO), then written into the game's shadow mask and SSAO target for the lit decals and
// others drawn after them (WriteIntoGame). The traced reflections replace the screen-space march's hit in its resolve
// (ssrresolve00, twattila/rt_reflection.hlsli; the march and its blurs left out), whose lit scene is the helper's last
// frame's colour for the next frame (KeepColor). The local lights' shadows: the point lights the frame draws
// (pointlight00 / 01: point_light_PS b2) for the next frame's trace (rt_core picks the nearest and brightest), its lit
// bits and positions bound for the point light draws (t42 / b9, twattila/rt_local_lights.hlsli). The Light Bounce's
// trace goes through rays (path traced when on). Installed when an effect is on at launch.
// Not twattila/rt_scene.hpp's InstallSunDraws / InstallPointLights / SettingsOf: that file needs the TW games'
// anti-aliasing (its shaders); this one hosts rt_core alone (as Ryse and Expeditions: Rome).
namespace twshogun2::ray_tracing {

using Microsoft::WRL::ComPtr;

// The sun light draws (the addon's sunlight00-03): camera_VS_PS at b0, environment_PS at b1, the G-buffer (normal,
// colour, constants, depth) from gbuffer_slot, lighting_VS_PS (the sun from c0) at b2 or b3, the world's harmonics (and
// the previous ones after them) at t2 or t4 (rt_sun's sky). Also the Light Bounce's. The campaign map's: lighting at b3.
constexpr std::array<twattila::light_bounce::SunDraw, 4> SUN_DRAWS = {{
    {.shader_hash = 0xED1BED93, .standard = true, .gbuffer_slot = 7, .lighting_slot = 2, .sun_direction = 0, .sky_harmonics_slot = 2,
     .environment_slot = 1},
    {.shader_hash = 0x5496DE73, .standard = true, .gbuffer_slot = 7, .lighting_slot = 2, .sun_direction = 0, .sky_harmonics_slot = 2,
     .environment_slot = 1},
    {.shader_hash = 0xC3E0E939, .standard = true, .gbuffer_slot = 9, .lighting_slot = 3, .sun_direction = 0, .sky_harmonics_slot = 4,
     .environment_slot = 1},
    {.shader_hash = 0xD5FDDE8F, .standard = true, .gbuffer_slot = 9, .lighting_slot = 3, .sun_direction = 0, .sky_harmonics_slot = 4,
     .environment_slot = 1},
}};
constexpr UINT CAMPAIGN_LIGHTING_SLOT = 3;
// The scene's families by their G-buffer vertex shaders (shader_names.txt; the 2026-11-14 data run's battle drew 11
// cloth and 90 grass G-buffer draws): cloth (sails, banners) thin sheets (RT_THIN), rigidgrass / rigidgrasswet the
// grass (RT_GRASS, the grass's share of the alpha-tested corners). The sprite soldiers (imposter, 03FB2979: 68 draws)
// face the camera as drawn; with Sprite Soldier Shadows on they face the sun (rt_capture_imposter). The far trees
// (rigidtreebillboard, FAAE535B: 98; its pixel shader reads its mask by a UV it works out, so the scene left them out)
// only with Far Tree Shadows on, facing the sun (rt_capture_tree_billboard: its mask the diffuse map's alpha at t1, the
// UV at TEXCOORD1), as the other card set (rigidtreebillboard_3k, 4B0E8CE6: rt_capture_tree_billboard_3k), which drew in none of
// the traces. Ropes (rope, AAEF741B: vertices the CPU moves).
constexpr uint32_t CLOTH_VERTEX_SHADER = 0xBDFF60D4;
constexpr uint32_t GRASS_VERTEX_SHADER = 0xB7A0270E;
constexpr uint32_t IMPOSTER_VERTEX_SHADER = 0x03FB2979;
constexpr uint32_t TREE_BILLBOARD_VERTEX_SHADER = 0xFAAE535B;
constexpr uint32_t TREE_BILLBOARD_3K_VERTEX_SHADER = 0x4B0E8CE6;
constexpr uint32_t ROPE_VERTEX_SHADER = 0xAAEF741B;
// Ships' sails and the symbols on them (sail, its mesh by the draw's world_matrix at b1), models the wind bends (rigidvertexwind).
constexpr uint32_t SAIL_VERTEX_SHADER = 0xD5EA871E;
constexpr uint32_t SAIL_SYMBOL_VERTEX_SHADER = 0xB6498207;
constexpr uint32_t WIND_MODEL_VERTEX_SHADER = 0x0798A33F;
constexpr uint32_t LEAF_VERTEX_SHADER = 0xF04F45BE;
constexpr uint32_t CAMPAIGN_TREE_VERTEX_SHADER = 0xBBB96766;
// The campaign map's waving flags (rigidtextureblendwind): one vertex shader for the G-buffer and the shadow maps (SceneDraw tells the
// two apart), 36 shadow draws and 52K corners in the campaign trace.
constexpr uint32_t BANNER_VERTEX_SHADER = 0x40E181C2;
// The leaves' own alpha cut-off (rigidleaf_v3 ps30_gbuffer / ps30_shadow 09117812, A97EF2E0: 50 / 255). In view each material has its
// own (SceneShader::mask_limit, read from its pixel shader) [NV: RTXPT's material alphaCutoff]; this one is for the leaves and the
// campaign's trees (C50046F7: 64 / 255) in the shadow passes [OURS: one value for the two, the bridge carries one a game]. The others
// (cloth, soldiers, sprites, cards: 96 to 128 / 255) keep the helper's 0.5, and so does grass: it is dithered (8A716BD4, 4DAAA691:
// alpha x dither >= 0.25), half of it shown at alpha 0.5.
constexpr float LEAF_CUTOFF = 50.f / 255.f;
// G-buffer pixel shaders whose own discard is no opacity mask: ropes (rope B1EA6CC7: worked-out coordinates; the game's own shadow
// pass draws them whole, 02314798), models in the campaign's shroud (rigidstandard DA00B8BA: discarded where the shroud covers them)
// and variantrigid's without a clip (71813898: its symbol map). Whole in the scene.
constexpr std::array<uint32_t, 3> SOLID_PIXEL_SHADERS = {0xB1EA6CC7, 0xDA00B8BA, 0x71813898};
// Rarer Objects in the Rays (Experimental, Attila's RayTracedUntracedCasters; the HDR addon's, live): what the game tessellates
// with its Tessellation on (3-control-point patches, drawn in none of the data run's traces, else left out: rt_core's topology
// 35), its patches as the triangles they are (SceneShader::patch_triangles), without the domain shaders' displacement (rigid
// objects, rigidcommon vs30_displacement: within 20 m of the camera) and rounding (the near terrain's rough patches, terraintile
// vs30_infield_silouette_sm5). test/tw_shogun2_shaders part 18.
constexpr uint32_t DISPLACEMENT_VERTEX_SHADER = 0x5074655A;
constexpr uint32_t TERRAIN_PATCHES_VERTEX_SHADER = 0xC24D8705;
inline std::atomic_bool untraced_casters = false;
// Rays Replace Shadow Maps (on by default: ATN 12-18; Attila's key RayTracedReplaceShadowMaps; live): the sun light draws take this
// frame's traced sun visibility alone (t51, shaders/rt_sun.hlsli RtSunVisibility) in place of the darker of it and the
// game's mask (t11 / t13: its cascades and screen-space shadows, sss00-02): one sun-shadow method; on
// the campaign map the darker of the two all the same (SunAlone).
inline std::atomic_bool sun_replaces_maps = true;
// Shadow Casters Out of View (Experimental): the shadow pass's rigid casters (rigidterrainblend vs30_shadow, AC25DAB8; 488 draws in
// the 2026-11-14 battle trace, all instanced: 38M, 53M and 326M indices x instances in cascades 1-3, far too many to stream out) as
// listed scene shaders besides SceneDraw's (twattila/rt_core.hpp, as Warhammer III's): placed by their instances' rows, those whose
// origin is in the main view left out (the main pass has them). Shogun 2 draws its shadow maps before its main view: the last
// frame's (Host::cascade_last_view). The same for variantrigid's (B0E006EE: 10 draws, 4-256 instances; their rows every frame, as
// moving: they sway in the wind like banners, what carries them isn't known). Cloth (8A00A1D4: 44 draws), sprite soldiers (E3DA20D4: 272 draws, cards turned to the sun;
// with Sprite Soldier Shadows on) and trees' leaves and branches (5851CA62, 6F20485E: 22 and 17 draws, 327K and 32K corners in
// the four cascades; one capture version, the leaves' own reading their fade) streamed out every frame through their capture versions (world positions, the mask's
// UV) and Pharaoh's outside-view geometry shader (SceneShader::cascade_world: the game's constants kept, the main view at its b0).
// The far tree cards' (30C453EE: 8 of the data run's 12 traces; turned to the shadow camera per corner, their atlas view picked from
// its way to the tree; with Far Tree Shadows on) the same. Soldiers and horses (variantweightedvtf, A22FA941: 164 draws, 1.18M
// corners in the four cascades of the battle trace; two bones each from the animation map the shadow pass binds at t0) through a
// capture version writing their world alone and Pharaoh's world-only geometry shader. The whole-dump caster census (2026-11-14)
// had these two families in view only, and rigidambientmapmesh_mtb's (7B067623: 4 of the naval traces; AC25DAB8 with a TEXCOORD1
// it never reads) placed as AC25DAB8's. Ships' sails and sail symbols (A42F9EDE / F7EDF855: their mesh by the draw's world_matrix
// at b1, not in the capture's key: each draw is taken, one in four cascades four times, which blocks as one; F7EDF855 20 draws, 34K
// corners in the naval trace) masked as their pixel shader's first test, ropes (4E3EE717: ribbons
// turned to the shadow camera, solid) world alone. Drawn in none of the data run's traces (other settings and scenes; their
// capture versions tested against the game's csos): burning buildings (rigidburning / rigidburningpanel 124C85A5: AC25DAB8's
// inputs and rows, placed as it), wind-swayed rigid meshes (rigidvertexwind EDCD8445) and soldiers drawn without the animation
// map (variantweighted 1E0425DE: bones from its matrix stack at b1) world alone, and grass with the in-game grass shadows on
// (rigidgrass F6CBD06E: its shrink and sway from the pass's camera) masked as its pixel shader's test, and the other far tree
// cards (rigidtreebillboard_3k 63E273F4: g_num_billboard_faces views in its atlas) as 30C453EE's. The campaign map's trees (BBB96766:
// 573 shadow draws in the one trace that has them) placed as AC25DAB8's, masked as their shadow pixel shader C50046F7's first test; its
// shroud and its fade with the distance left out, as in view. Their G-buffer draws have the same vertex shader and stay SceneDraw's: only
// the shadow pass's pixel shader is listed here.
constexpr std::array<twattila::rt_scene::PixelMask, 1> CAMPAIGN_TREE_SHADOW_MASKS = {{{.pixel_shader = 0xC50046F7, .slot = 0}}};
inline const std::array<twattila::rt_scene::SceneShader, 18> SCENE_SHADERS = {{
    {.hash = 0xAC25DAB8, .capture_shader = __rt_capture_cascade_rigid, .rows_shader = __rt_rows_cascade_rigid, .cascade_keep = __rt_outside_view},
    {.hash = 0x7B067623, .capture_shader = __rt_capture_cascade_rigid, .rows_shader = __rt_rows_cascade_rigid, .cascade_keep = __rt_outside_view},
    {.hash = 0xB0E006EE, .capture_shader = __rt_capture_cascade_variant, .rows_shader = __rt_rows_cascade_variant, .moving = true,
     .cascade_keep = __rt_outside_view},
    {.hash = 0x8A00A1D4, .capture_shader = __rt_capture_cascade_cloth, .dynamic = true, .foliage = true, .thin = true,
     .cascade_keep = __rt_outside_view_leaf, .cascade_world = true},
    {.hash = 0xE3DA20D4, .capture_shader = __rt_capture_cascade_imposter, .dynamic = true, .foliage = true, .sun_facing = true,
     .cascade_keep = __rt_outside_view_leaf, .cascade_world = true},
    {.hash = 0x5851CA62, .capture_shader = __rt_capture_cascade_tree_leaves, .dynamic = true, .foliage = true, .alpha_cutoff = LEAF_CUTOFF, .mask_slot = 1,
     .cascade_keep = __rt_outside_view_leaf, .cascade_world = true, .rigid = true},
    {.hash = 0x6F20485E, .capture_shader = __rt_capture_cascade_tree, .dynamic = true, .cascade_keep = __rt_outside_view_leaf,
     .cascade_world = true, .rigid = true},
    {.hash = 0x30C453EE, .capture_shader = __rt_capture_cascade_far_tree, .dynamic = true, .foliage = true, .sun_facing = true,
     .far_tree = true, .mask_slot = 1, .cascade_keep = __rt_outside_view_leaf, .cascade_world = true},
    {.hash = 0xA22FA941, .capture_shader = __rt_capture_cascade_unit, .dynamic = true, .cascade_keep = __rt_outside_view_world,
     .cascade_world = true},
    {.hash = 0xA42F9EDE, .capture_shader = __rt_capture_cascade_sail, .dynamic = true, .foliage = true,
     .cascade_keep = __rt_outside_view_leaf, .cascade_world = true, .rigid = true, .every_draw = true},
    {.hash = 0xF7EDF855, .capture_shader = __rt_capture_cascade_sail, .dynamic = true, .foliage = true,
     .cascade_keep = __rt_outside_view_leaf, .cascade_world = true, .rigid = true, .every_draw = true},
    {.hash = 0x4E3EE717, .capture_shader = __rt_capture_cascade_rope, .dynamic = true, .cascade_keep = __rt_outside_view_world,
     .cascade_world = true, .rigid = true},
    {.hash = 0x124C85A5, .capture_shader = __rt_capture_cascade_rigid, .rows_shader = __rt_rows_cascade_rigid, .cascade_keep = __rt_outside_view},
    {.hash = 0xEDCD8445, .capture_shader = __rt_capture_cascade_wind, .dynamic = true, .cascade_keep = __rt_outside_view_world,
     .cascade_world = true, .rigid = true},
    {.hash = 0x1E0425DE, .capture_shader = __rt_capture_cascade_weighted, .dynamic = true, .cascade_keep = __rt_outside_view_world,
     .cascade_world = true},
    {.hash = 0xF6CBD06E, .capture_shader = __rt_capture_cascade_grass, .dynamic = true, .foliage = true, .grass = true,
     .cascade_keep = __rt_outside_view_leaf, .cascade_world = true},
    {.hash = 0x63E273F4, .capture_shader = __rt_capture_cascade_far_tree_3k, .dynamic = true, .foliage = true, .sun_facing = true,
     .far_tree = true, .mask_slot = 1, .cascade_keep = __rt_outside_view_leaf, .cascade_world = true},
    {.hash = CAMPAIGN_TREE_VERTEX_SHADER, .capture_shader = __rt_capture_cascade_campaign_tree, .rows_shader = __rt_rows_cascade_campaign_tree,
     .foliage = true, .still = true, .alpha_cutoff = LEAF_CUTOFF, .pixel_masks = CAMPAIGN_TREE_SHADOW_MASKS, .cascade_keep = __rt_outside_view},
}};
// Smoke Shadows (Experimental): the particles' vertex shader (particle.hlsl particle_vertex_30, BEA3F2D4: a quad an instance)
// through rt_particle_quads (one record an instance), the lit draws those with volumetric_particle_alpha 3D0BC5F1 (texture
// t0, sampler s3 as the quad shader reads them); the fire glow (40744308) and distortion (E9F802DE) draws with the same vertex
// shader cast nothing. The alpha splats (F3018626) draw with particle_screen_splat_vertex_30 (BE1EFFF5: clip xy straight from
// its vertices, no world position; trace root_d24): smoke on the screen, nothing to cast.
constexpr std::array<twattila::rt_scene::SmokeVertexShader, 1> SMOKE_VERTEX_SHADERS = {{{.hash = 0xBEA3F2D4, .quad_shader = __rt_particle_quads}}};
constexpr std::array<twattila::rt_scene::SmokePixelShader, 1> SMOKE_PIXEL_SHADERS = {{{.hash = 0x3D0BC5F1}}};
// The point light draws (pointlight00 / 01: point_light_PS at b2, its light's position c0, colour c1.xyz, reach c1.w).
constexpr std::array<uint32_t, 2> POINT_LIGHT_SHADERS = {0x5CBF4FB6, 0x57139F8D};
// The battle fog's light (fog01, battlefog ps40_main_inscattering: the sun's part through rt_fog.hlsli's RtFogSun).
constexpr uint32_t FOG_LIGHT_SHADER = 0x4355E897;
// The game's copy of its lit scene for the waters (waterrefraction00): the first pass after the last lit decal, before the water (37 of 37
// frame traces).
constexpr uint32_t SCENE_COPY_SHADER = 0xA205FC84;
// The battles' rivers and lakes (waterplane ps30_battle_high / medium / ultra_water_quality, ps30_battle_low_water_quality):
// Ray-Traced Water Reflections, where their draws leave the game's depth as it was (OnWaterDraw).
constexpr std::array<uint32_t, 2> WATER_PLANE_SHADERS = {0x9B9EC116, 0x892D56F9};

namespace internal {

// A new pixel shader of SOLID_PIXEL_SHADERS: whole in the scene, whatever its discard looks like (rt_core's OnInitPipeline, registered
// before this, classified it).
inline void OnInitPipeline(reshade::api::device* device, reshade::api::pipeline_layout, uint32_t subobject_count,
                           const reshade::api::pipeline_subobject* subobjects, reshade::api::pipeline pipeline) {
  if (device->get_api() != reshade::api::device_api::d3d11) return;
  for (const auto& subobject : std::span(subobjects, subobject_count)) {
    if (subobject.type != reshade::api::pipeline_subobject_type::pixel_shader) continue;
    const auto* desc = static_cast<const reshade::api::shader_desc*>(subobject.data);
    if (desc == nullptr || desc->code == nullptr || desc->code_size == 0) continue;
    if (std::ranges::find(SOLID_PIXEL_SHADERS, renodx::utils::hash::ComputeCRC32(static_cast<const uint8_t*>(desc->code), desc->code_size))
        == SOLID_PIXEL_SHADERS.end()) {
      continue;
    }
    const std::unique_lock lock(twattila::rt_scene::internal::pixel_coverage_mutex);
    twattila::rt_scene::internal::pixel_coverage[pipeline.handle] = {};
  }
}

// camera_VS_PS through g_render_target_dimensions (c40): view_projection c10-c13, g_viewport_dimensions c38.
constexpr uint32_t CAMERA_ROWS = 41;
constexpr uint32_t CAMERA_VIEW_PROJECTION = 10;
constexpr uint32_t CAMERA_VIEWPORT = 38;
// The traced visibilities' slots (shaders/rt_sun.hlsli), Coloured Shadows' filter's (RtSunColour).
constexpr UINT VISIBILITY_SLOT = 40;
constexpr UINT TINT_SLOT = 50;
// rt_sun's b1 (rt_sun.cs_5_0.hlsl): lighting_VS_PS's first floats of the sun's direction (c0), the ambient cube (c3-c8:
// +x, -x, +y, -y, +z, -z, index 0 where the normal's axis is 0 or more; with the harmonics the paths' sky) and the sun
// colour (c1; the paths' sun light with Path-Traced AO). Its third: 0 (Shogun 2's rt_sun makes the same sky either way).
constexpr std::array<uint32_t, 8> SUN_OFFSETS = {0, 12, 0, 0, 4, 0, 0, 0};
// Softer Water Reflections' least roughness on the water's guide (rt_water_plane): as wide with alpha = roughness squared as Attila's
// 0.06 is with its own lobe (alpha 0.0072), past the helper's mirrors (under 0.05: one ray, no history), so Samples, the history and
// its filter take the water (0.06 squared is under the narrowest lobe, 0.0064, and has no filter).
constexpr float WATER_SOFT_ROUGHNESS = 22.f / 255.f;

// Ray-Traced Water Reflections' objects (WaterSurface): rt_water_plane, its constants, the water's depth (R32) and mask
// (R8) at the depth's size, the water meshes' depth where the game's has it not (D32) and its states.
struct Water {
  ComPtr<ID3D11ComputeShader> shader;
  ComPtr<ID3D11Buffer> constants;
  ComPtr<ID3D11Texture2D> meshes;
  ComPtr<ID3D11DepthStencilView> meshes_target;
  ComPtr<ID3D11ShaderResourceView> meshes_view;
  ComPtr<ID3D11DepthStencilState> nearest;
  ComPtr<ID3D11RasterizerState> both_sides;
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11UnorderedAccessView> depth_uav;
  ComPtr<ID3D11ShaderResourceView> depth_view;
  ComPtr<ID3D11Texture2D> mask;
  ComPtr<ID3D11UnorderedAccessView> mask_uav;
  ComPtr<ID3D11ShaderResourceView> mask_view;
};

// A battle water plane's draw (waterplane, rivers and lakes) kept for this frame's WaterSurface: its mesh and vertex
// shader, a copy of its g_world (waterplane_VS, b2), its draw's numbers (`indices` null: not indexed).
struct WaterDraw {
  ComPtr<ID3D11InputLayout> layout;
  ComPtr<ID3D11Buffer> vertices;
  UINT stride = 0;
  UINT offset = 0;
  ComPtr<ID3D11Buffer> indices;
  DXGI_FORMAT index_format = DXGI_FORMAT_UNKNOWN;
  UINT index_offset = 0;
  D3D11_PRIMITIVE_TOPOLOGY topology = D3D11_PRIMITIVE_TOPOLOGY_UNDEFINED;
  ComPtr<ID3D11VertexShader> shader;
  ComPtr<ID3D11Buffer> world;
  UINT count = 0;
  UINT instances = 0;
  UINT first = 0;
  INT base = 0;
  UINT first_instance = 0;
};
constexpr size_t MAX_WATER_DRAWS = 32;

struct State {
  std::mutex mutex;
  twattila::rt_scene::Settings settings;
  std::array<UINT, 2> render_size = {};
  std::array<UINT, 2> depth_size = {};  // the sun draws' depth's: the main view's (other views' G-buffers stay out)
  uint64_t frame = 0;
  uint64_t guides_frame = UINT64_MAX;  // the frame the guides were written in
  uint64_t sun_frame = UINT64_MAX;     // the frame rt_sun ran in
  ComPtr<ID3D11Device> device;
  ComPtr<ID3DDeviceContextState> private_state;
  ComPtr<ID3D11ComputeShader> guides;
  ComPtr<ID3D11ComputeShader> sun;
  ComPtr<ID3D11Buffer> sun_offsets;
  // Ray-Traced AO for every reader of the game's SSAO (33 pixel shaders declare t_ssao: 4 sun light draws, which take
  // t41, and 29 drawn after them, decals, terrain tiles, rivers, which read the game's target): its collect's target
  // (ssao01's u0), cleared open where the game's line sweep and collect were left out (OnGameAmbientCollect), then the
  // rays' AO copied in after the frame's first sun light draw (rt_ambient_into_game).
  ComPtr<ID3D11ComputeShader> into_game;
  ComPtr<ID3D11UnorderedAccessView> game_ambient;
  uint64_t game_ambient_frame = UINT64_MAX;  // the frame its collect was left out in, until the copy
  // The traced sun for the game's other readers of its shadow mask, all drawn after the sun light draw (19 lit decals: roads, tracks,
  // blood; BC3CB71D, the reflections' copy): written into the mask too, once a frame. Its texture (gbuffer_slot + 4 of the sun light
  // draw) with a view to write it, and a copy the darker of the two is taken from (R8_UNORM: no typed UAV load in D3D11).
  ComPtr<ID3D11Texture2D> sun_mask;
  ComPtr<ID3D11UnorderedAccessView> sun_mask_uav;
  ComPtr<ID3D11Texture2D> sun_mask_copy;
  ComPtr<ID3D11ShaderResourceView> sun_mask_copy_view;
  uint64_t sun_mask_frame = UINT64_MAX;  // the frame it was written in
  bool failed = false;
  bool campaign = false;  // the last sun draw the campaign map's (no Path-Traced AO there: its overlay takes the ambient)
  // Path-Traced AO: the sun draws' lighting_VS_PS copied without the game's ambient (the cube and the harmonics' flag
  // zero: the shaders' own math gives none), once a frame for each buffer; the game's put back after the draw.
  ComPtr<ID3D11Buffer> no_ambient;
  ComPtr<ID3D11Buffer> ambient_lighting;
  UINT ambient_lighting_bytes = 0;
  uint64_t ambient_frame = UINT64_MAX;
  ID3D11Buffer* ambient_source = nullptr;  // compared only
  ComPtr<ID3D11Buffer> game_lighting;
  UINT game_lighting_slot = 0;
  // The sun light draw's G-buffer (normal, colour, constants, depth) and camera: the lit decals and the water write on in it.
  std::array<ComPtr<ID3D11ShaderResourceView>, 4> gbuffer;
  ComPtr<ID3D11Buffer> gbuffer_camera;
  uint64_t gbuffer_frame = UINT64_MAX;
  // Ray-Traced Water Reflections: the sea's plane (its normal up) from its last draw, the frame of it, the frame the rays
  // left from the water (its mask valid).
  std::array<float, 4> sea_plane = {};
  uint64_t sea_frame = UINT64_MAX;
  // Where the game filled the sea's buffer before its uploads were watched: a copy on the way from the GPU, the plane of the
  // last one that came.
  ComPtr<ID3D11Buffer> sea_copy;
  std::optional<std::array<float, 4>> sea_copied;
  uint64_t water_frame = UINT64_MAX;
  Water water;
  // The battle water planes' draws of `water_draws_frame` (the first `water_draw_count`; their buffers kept for reuse).
  std::vector<WaterDraw> water_draws;
  size_t water_draw_count = 0;
  uint64_t water_draws_frame = UINT64_MAX;
  // Whether the last sea draw and the last water plane draw wrote their depth: the reflections' first pass then reads it.
  bool sea_in_depth = false;
  bool planes_in_depth = false;
  bool sea_depth_logged = false;
  bool planes_depth_logged = false;
};
static State state;

// The main view's camera last uploaded in `buffer` (camera_VS_PS); false: none yet.
inline bool Camera(ID3D11Buffer* buffer, twattila::rt_scene::Camera* camera) {
  talesofarise::dlss::constants::Watch(buffer, CAMERA_ROWS * 16);
  std::array<std::array<float, 4>, CAMERA_ROWS> rows = {};
  if (!talesofarise::dlss::constants::Read(buffer, 0, std::as_writable_bytes(std::span(rows)))) return false;
  std::array<float, 16> view_projection = {};
  for (size_t row = 0; row < 4; ++row) std::copy_n(rows[CAMERA_VIEW_PROJECTION + row].begin(), 4, view_projection.begin() + (row * 4));
  *camera = {
      .view_projection = view_projection,
      .inverse_view_projection = talesofarise::frame_generation::Inverse(view_projection),
      .position = {rows[0][0], rows[0][1], rows[0][2]},
  };
  const std::unique_lock lock(state.mutex);
  state.render_size = {static_cast<UINT>(rows[CAMERA_VIEWPORT][0]), static_cast<UINT>(rows[CAMERA_VIEWPORT][1])};
  return true;
}

// Whether the draw about to run writes its depth.
inline bool WritesDepth(ID3D11DeviceContext* native) {
  ComPtr<ID3D11DepthStencilState> depth_state;
  UINT stencil_reference = 0;
  native->OMGetDepthStencilState(depth_state.GetAddressOf(), &stencil_reference);
  D3D11_DEPTH_STENCIL_DESC depth_desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL};
  if (depth_state) depth_state->GetDesc(&depth_desc);
  return depth_desc.DepthEnable != FALSE && depth_desc.DepthWriteMask == D3D11_DEPTH_WRITE_MASK_ALL;
}

// A G-buffer draw (rt0-2 RGBA16F and the depth, depth written, unblended) of the main view (its depth the sun draws'
// size): the bridge prepared at that size, the pixel shader's alpha test, its vertex shader skinned or not. The campaign's flags
// in its shadow maps (their depth alone, not the main view's): out of view through their capture version, as SCENE_SHADERS' (which tell
// a shadow draw by its pixel shader at most, and the flags' is the same in both).
inline bool SceneDraw(ID3D11DeviceContext* native, twattila::rt_scene::SceneShader* shader) {
  std::array<ID3D11RenderTargetView*, 3> targets = {};
  ComPtr<ID3D11DepthStencilView> depth_view;
  native->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), depth_view.GetAddressOf());
  bool gbuffer = static_cast<bool>(depth_view);
  for (auto* target : targets) {
    D3D11_RENDER_TARGET_VIEW_DESC desc = {};
    if (target != nullptr) target->GetDesc(&desc);
    gbuffer = gbuffer && target != nullptr && desc.Format == DXGI_FORMAT_R16G16B16A16_FLOAT;
    if (target != nullptr) target->Release();
  }
  if (!gbuffer) {
    if (shader->hash != BANNER_VERTEX_SHADER || !depth_view || targets[0] != nullptr || !twattila::dlaa_bridge::bridge.ray_tracing
        || !twattila::rt_scene::internal::world_captures) {
      return false;
    }
    ComPtr<ID3D11Resource> shadow_resource;
    depth_view->GetResource(shadow_resource.GetAddressOf());
    ComPtr<ID3D11Texture2D> shadow_texture;
    if (FAILED(shadow_resource.As(&shadow_texture))) return false;
    D3D11_TEXTURE2D_DESC shadow_desc = {};
    shadow_texture->GetDesc(&shadow_desc);
    {
      const std::unique_lock lock(state.mutex);
      if (state.depth_size == std::array<UINT, 2>{shadow_desc.Width, shadow_desc.Height}) return false;
    }
    shader->capture_shader = __rt_capture_cascade_banner;
    shader->dynamic = true;
    shader->foliage = true;
    shader->cascade_keep = __rt_outside_view_leaf;
    shader->cascade_world = true;
    shader->rigid = true;
    return true;
  }
  ComPtr<ID3D11BlendState> blend_state;
  std::array<float, 4> blend_factor = {};
  UINT sample_mask = 0;
  native->OMGetBlendState(blend_state.GetAddressOf(), blend_factor.data(), &sample_mask);
  D3D11_BLEND_DESC blend_desc = {};
  if (blend_state) blend_state->GetDesc(&blend_desc);
  if (!WritesDepth(native) || blend_desc.RenderTarget[0].BlendEnable) return false;
  ComPtr<ID3D11Resource> depth_resource;
  depth_view->GetResource(depth_resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> depth_texture;
  D3D11_TEXTURE2D_DESC depth_texture_desc = {};
  if (FAILED(depth_resource.As(&depth_texture))) return false;
  depth_texture->GetDesc(&depth_texture_desc);
  bool sprite_shadows = false;
  {
    const std::unique_lock lock(state.mutex);
    if (state.depth_size != std::array<UINT, 2>{depth_texture_desc.Width, depth_texture_desc.Height}) return false;
    sprite_shadows = state.settings.sprite_shadows;
  }
  const bool far_tree_3k = shader->hash == TREE_BILLBOARD_3K_VERTEX_SHADER;
  const bool far_tree = far_tree_3k || shader->hash == TREE_BILLBOARD_VERTEX_SHADER;
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  if (!upscaling::PrepareBridge(device.Get(), depth_texture_desc.Width, depth_texture_desc.Height)
      || !(far_tree || twattila::rt_scene::SceneCoverage(native, shader))) {
    return false;
  }
  shader->thin = shader->hash == CLOTH_VERTEX_SHADER;
  shader->grass = shader->hash == GRASS_VERTEX_SHADER;
  // HOST.leaf_cutoff only where the game's own is near it.
  if (shader->hash != LEAF_VERTEX_SHADER && shader->hash != CAMPAIGN_TREE_VERTEX_SHADER) {
    shader->alpha_cutoff = 0.f;
  }
  // Sun-facing cards (rt_core skips the far trees with Far Tree Shadows off): drawn from rebuilt buffers, captured every frame.
  if (far_tree) {
    shader->capture_shader = far_tree_3k ? __rt_capture_tree_billboard_3k : __rt_capture_tree_billboard;
    shader->far_tree = true;
    shader->foliage = true;
    shader->uv_semantic = "TEXCOORD";
    shader->uv_semantic_index = 1;
    shader->mask_slot = 1;
  } else if (shader->hash == IMPOSTER_VERTEX_SHADER && sprite_shadows) {
    shader->capture_shader = __rt_capture_imposter;
  }
  shader->sun_facing = !shader->capture_shader.empty();
  // What waves is captured every frame [NV: RTX Remix useVertexCapture, d3d9_rtx.h:43; dx12_forest_ray_tracing
  // terrain_tessellation_table_dx12.cpp:526-549]: cloth, sails and ropes (the processor writes their vertices), models the wind bends
  // and the campaign's flags (time and wind in the vertex shader); at most 0.2 M corners a frame in the traces. Not leaves and branches
  // (7 M corners). None is a soldier
  // (`rigid`): neither left out past Units Ray Tracing Range nor within the soldiers' share.
  const bool sail = shader->hash == SAIL_VERTEX_SHADER || shader->hash == SAIL_SYMBOL_VERTEX_SHADER;
  shader->rigid = sail || shader->hash == ROPE_VERTEX_SHADER || shader->hash == BANNER_VERTEX_SHADER || shader->hash == WIND_MODEL_VERTEX_SHADER;
  shader->dynamic = shader->sun_facing || shader->rigid || shader->thin || twattila::rt_scene::SkinnedVertexShader(shader->hash);
  // Two sails of one mesh: their world matrix is not in the key; two cloths: nor is what the processor wrote into one vertex buffer
  // between them. Each is drawn once a frame in the G-buffer.
  shader->every_draw = sail || shader->thin;
  if (untraced_casters.load(std::memory_order_relaxed)) {
    if (shader->hash == DISPLACEMENT_VERTEX_SHADER) {
      shader->capture_shader = __rt_capture_displacement;
      shader->patch_triangles = true;
    } else if (shader->hash == TERRAIN_PATCHES_VERTEX_SHADER) {
      // Its vertex shader reads no constants: its capture version only where the vertex stage's b0 is the domain shader's camera.
      ComPtr<ID3D11Buffer> vertex_camera;
      ComPtr<ID3D11Buffer> domain_camera;
      native->VSGetConstantBuffers(0, 1, vertex_camera.GetAddressOf());
      native->DSGetConstantBuffers(0, 1, domain_camera.GetAddressOf());
      if (!vertex_camera || vertex_camera != domain_camera) return false;
      shader->capture_shader = __rt_capture_terrain_patches;
      shader->patch_triangles = true;
    }
  }
  return true;
}

// The addon's objects on the context's device (made again when it changes); false: not available. Hold state.mutex.
inline bool PrepareObjects(ID3D11DeviceContext* native) {
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  if (state.device == device) return !state.failed;
  ComPtr<ID3D11Device1> device1;
  const auto feature_level = device->GetFeatureLevel();
  const UINT state_flags = ((device->GetCreationFlags() & D3D11_CREATE_DEVICE_SINGLETHREADED) != 0)
                               ? D3D11_1_CREATE_DEVICE_CONTEXT_STATE_SINGLETHREADED
                               : 0;
  state.device = device;
  state.private_state.Reset();
  state.guides.Reset();
  state.sun.Reset();
  state.sun_offsets.Reset();
  state.into_game.Reset();
  state.game_ambient.Reset();
  state.game_ambient_frame = UINT64_MAX;
  state.sun_mask.Reset();
  state.sun_mask_uav.Reset();
  state.sun_mask_copy.Reset();
  state.sun_mask_copy_view.Reset();
  state.no_ambient.Reset();
  state.ambient_lighting.Reset();
  state.ambient_lighting_bytes = 0;
  state.sea_copy.Reset();
  state.sea_copied.reset();
  state.water = {};
  state.water_draws.clear();
  state.water_draw_count = 0;
  const D3D11_BUFFER_DESC offsets_desc = {.ByteWidth = sizeof(SUN_OFFSETS), .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA offsets_data = {.pSysMem = SUN_OFFSETS.data()};
  state.failed = FAILED(device->QueryInterface(IID_PPV_ARGS(device1.GetAddressOf())))
                 || FAILED(device1->CreateDeviceContextState(state_flags, &feature_level, 1, D3D11_SDK_VERSION, __uuidof(ID3D11Device1),
                                                             nullptr, state.private_state.GetAddressOf()))
                 || FAILED(device->CreateComputeShader(__rt_guides.data(), __rt_guides.size(), nullptr, state.guides.GetAddressOf()))
                 || FAILED(device->CreateComputeShader(__rt_sun.data(), __rt_sun.size(), nullptr, state.sun.GetAddressOf()))
                 || FAILED(device->CreateComputeShader(__rt_ambient_into_game.data(), __rt_ambient_into_game.size(), nullptr,
                                                       state.into_game.GetAddressOf()))
                 || FAILED(device->CreateBuffer(&offsets_desc, &offsets_data, state.sun_offsets.GetAddressOf()));
  if (state.failed) renodx::utils::log::e("[Shogun 2] Ray tracing is off: its shaders could not be created.");
  return !state.failed;
}

// The sun for this frame's trace (toward it) and the paths' sun and sky from a sun draw's lighting_VS_PS, once a frame
// (rt_sun), in the addon's own context state.
inline void WriteSun(ID3D11DeviceContext* native, const twattila::light_bounce::SunDraw& draw) {
  auto& bridge = twattila::dlaa_bridge::bridge;
  ComPtr<ID3D11Buffer> lighting;
  native->PSGetConstantBuffers(draw.lighting_slot, 1, lighting.GetAddressOf());
  std::array<ComPtr<ID3D11Buffer>, 2> camera_environment;
  native->PSGetConstantBuffers(draw.camera_slot, 1, camera_environment[0].GetAddressOf());
  native->PSGetConstantBuffers(draw.environment_slot, 1, camera_environment[1].GetAddressOf());
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> harmonics;
  native->PSGetShaderResources(draw.sky_harmonics_slot, 1, harmonics[0].GetAddressOf());
  native->PSGetShaderResources(draw.sky_harmonics_slot + 1, 1, harmonics[1].GetAddressOf());
  ComPtr<ID3D11DeviceContext1> native1;
  if (!bridge.rt_sun.uav || !lighting || FAILED(native->QueryInterface(IID_PPV_ARGS(native1.GetAddressOf())))) return;
  {
    const std::unique_lock lock(state.mutex);
    if (state.sun_frame == state.frame || !PrepareObjects(native)) return;
    state.sun_frame = state.frame;
  }
  const talesofarise::dlss::ContextStateScope scope(native1.Get(), state.private_state.Get());
  ID3D11Buffer* constants[] = {lighting.Get(), state.sun_offsets.Get(), camera_environment[0].Get(), camera_environment[1].Get()};
  ID3D11UnorderedAccessView* sun = bridge.rt_sun.uav.Get();
  native->CSSetShader(state.sun.Get(), nullptr, 0);
  native->CSSetConstantBuffers(0, 4, constants);
  ID3D11ShaderResourceView* harmonic_views[] = {harmonics[0].Get(), harmonics[1].Get()};
  native->CSSetShaderResources(0, 2, harmonic_views);
  native->CSSetUnorderedAccessViews(0, 1, &sun, nullptr);
  native->Dispatch(1, 1, 1);
}

// The G-buffer guides from the sun light draw's G-buffer (State::gbuffer), in the addon's own context state: once at that draw; `after_decals`:
// once more where the lit decals (roads, tracks, blood) have added their colour to it.
inline void WriteGuides(ID3D11DeviceContext* native, bool after_decals) {
  auto& bridge = twattila::dlaa_bridge::bridge;
  ComPtr<ID3D11DeviceContext1> native1;
  if (!bridge.guides || FAILED(native->QueryInterface(IID_PPV_ARGS(native1.GetAddressOf())))) return;
  std::array<ComPtr<ID3D11ShaderResourceView>, 4> gbuffer;
  ComPtr<ID3D11Buffer> camera;
  {
    const std::unique_lock lock(state.mutex);
    if (state.gbuffer_frame != state.frame || (state.guides_frame == state.frame) != after_decals) return;
    gbuffer = state.gbuffer;
    camera = state.gbuffer_camera;
    if (!gbuffer[0] || !gbuffer[1] || !gbuffer[2] || !PrepareObjects(native)) return;
    state.guides_frame = state.frame;
  }
  const talesofarise::dlss::ContextStateScope scope(native1.Get(), state.private_state.Get());
  const std::array<ID3D11ShaderResourceView*, 4> views = {gbuffer[0].Get(), gbuffer[1].Get(), gbuffer[2].Get(), gbuffer[3].Get()};
  ID3D11UnorderedAccessView* written[] = {bridge.diffuse_albedo.uav.Get(), bridge.specular_albedo.uav.Get(), bridge.normals.uav.Get(),
                                          bridge.roughness.uav.Get()};
  native->CSSetShader(state.guides.Get(), nullptr, 0);
  native->CSSetConstantBuffers(0, 1, camera.GetAddressOf());
  native->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  native->CSSetUnorderedAccessViews(0, 4, written, nullptr);
  native->Dispatch((bridge.width + 7) / 8, (bridge.height + 7) / 8, 1);
}

// Path-Traced AO this frame (rt_core: on once the paths ran long enough, and they ran or were kept last frame).
inline bool PathAmbientNow() {
  auto& runtime = twattila::rt_scene::internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  return twattila::rt_scene::internal::PathsReplaceAmbientNow();
}

// The rays' AO for this frame's draws (rt_core TracedAmbient: this frame's trace's, or the last's where this frame's failed);
// null: neither, or the row off.
inline ID3D11ShaderResourceView* AmbientNow() {
  const std::shared_lock lock(twattila::rt_scene::internal::runtime.mutex);
  return twattila::rt_scene::internal::TracedAmbient();
}

// A traced visibility into one of the game's textures (rt_ambient_into_game over the render pixels), in the addon's own context state;
// `game`: a copy of that texture, the darker of the two then (null: the traced value alone).
inline void WriteIntoGame(ID3D11DeviceContext* native, ID3D11DeviceContext1* native1, ID3D11ShaderResourceView* traced,
                          ID3D11ShaderResourceView* game, ID3D11UnorderedAccessView* target, const std::array<UINT, 2>& render) {
  const talesofarise::dlss::ContextStateScope scope(native1, state.private_state.Get());
  const std::array<ID3D11ShaderResourceView*, 2> views = {traced, game};
  native->CSSetShader(state.into_game.Get(), nullptr, 0);
  native->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  native->CSSetUnorderedAccessViews(0, 1, &target, nullptr);
  native->Dispatch((render[0] + 7) / 8, (render[1] + 7) / 8, 1);
  // The game's textures are not kept bound in the addon's state (its next pass, or the copy's next CopyResource, may use them).
  constexpr std::array<ID3D11ShaderResourceView*, 2> NO_VIEWS = {};
  ID3D11UnorderedAccessView* no_target = nullptr;
  native->CSSetShaderResources(0, static_cast<UINT>(NO_VIEWS.size()), NO_VIEWS.data());
  native->CSSetUnorderedAccessViews(0, 1, &no_target, nullptr);
}

// After the frame's first sun light draw: its traced AO (`ambient`, t41) into the game's SSAO target the collect left, for the
// readers after it.
inline void CopyAmbient(ID3D11DeviceContext* native, ID3D11ShaderResourceView* ambient) {
  ComPtr<ID3D11DeviceContext1> native1;
  if (ambient == nullptr || FAILED(native->QueryInterface(IID_PPV_ARGS(native1.GetAddressOf())))) return;
  ComPtr<ID3D11UnorderedAccessView> target;
  std::array<UINT, 2> render = {};
  {
    const std::unique_lock lock(state.mutex);
    if (state.game_ambient_frame != state.frame || !PrepareObjects(native)) return;
    state.game_ambient_frame = UINT64_MAX;
    target = std::move(state.game_ambient);
    render = state.render_size;
  }
  if (render[0] == 0 || render[1] == 0) return;
  WriteIntoGame(native, native1.Get(), ambient, nullptr, target.Get(), render);
}

// After the frame's first sun light draw: its traced sun (`sun`) into the game's shadow mask, which that draw read at `slot` (still
// bound), for its other readers: one sun shadow for the ground and what lies on it. `alone`: in place of the mask (SunAlone),
// else the darker of the two, as that draw took them.
inline void CopySun(ID3D11DeviceContext* native, UINT slot, ID3D11ShaderResourceView* sun, bool alone) {
  ComPtr<ID3D11ShaderResourceView> mask_view;
  native->PSGetShaderResources(slot, 1, mask_view.GetAddressOf());
  ComPtr<ID3D11DeviceContext1> native1;
  if (!mask_view || FAILED(native->QueryInterface(IID_PPV_ARGS(native1.GetAddressOf())))) return;
  ComPtr<ID3D11Resource> resource;
  mask_view->GetResource(resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> mask;
  if (FAILED(resource.As(&mask))) return;
  D3D11_TEXTURE2D_DESC desc = {};
  mask->GetDesc(&desc);
  D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {};
  mask_view->GetDesc(&view_desc);
  ComPtr<ID3D11UnorderedAccessView> target;
  ComPtr<ID3D11Texture2D> copy;
  ComPtr<ID3D11ShaderResourceView> copy_view;
  std::array<UINT, 2> render = {};
  {
    const std::unique_lock lock(state.mutex);
    if (state.sun_mask_frame == state.frame || (desc.BindFlags & D3D11_BIND_UNORDERED_ACCESS) == 0 || !PrepareObjects(native)) return;
    if (state.sun_mask != mask) {
      state.sun_mask = mask;
      state.sun_mask_uav.Reset();
      state.sun_mask_copy.Reset();
      state.sun_mask_copy_view.Reset();
      const D3D11_UNORDERED_ACCESS_VIEW_DESC target_desc = {.Format = view_desc.Format, .ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D};
      state.device->CreateUnorderedAccessView(mask.Get(), &target_desc, state.sun_mask_uav.GetAddressOf());
    }
    if (!state.sun_mask_uav) return;
    if (!alone && !state.sun_mask_copy_view) {
      desc.Usage = D3D11_USAGE_DEFAULT;
      desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
      desc.CPUAccessFlags = 0;
      desc.MiscFlags = 0;
      if (FAILED(state.device->CreateTexture2D(&desc, nullptr, state.sun_mask_copy.ReleaseAndGetAddressOf()))
          || FAILED(state.device->CreateShaderResourceView(state.sun_mask_copy.Get(), &view_desc, state.sun_mask_copy_view.GetAddressOf()))) {
        return;
      }
    }
    state.sun_mask_frame = state.frame;
    target = state.sun_mask_uav;
    if (!alone) {
      copy = state.sun_mask_copy;
      copy_view = state.sun_mask_copy_view;
    }
    render = state.render_size;
  }
  if (render[0] == 0 || render[1] == 0) return;
  if (copy) {
    native->CopyResource(copy.Get(), mask.Get());
  }
  WriteIntoGame(native, native1.Get(), sun, copy_view.Get(), target.Get(), render);
}

// The draw's lighting_VS_PS replaced by its copy without the game's ambient (the cube c3-c8 and the harmonics' flag c10.w
// zero, as rt_scene.hpp's OnPathAmbientDraw does with Attila's cube); the game's kept to put back. False: the game's stays.
inline bool LightingWithoutAmbient(ID3D11DeviceContext* native, UINT slot) {
  ComPtr<ID3D11Buffer> game_lighting;
  native->PSGetConstantBuffers(slot, 1, game_lighting.GetAddressOf());
  if (!game_lighting) return false;
  D3D11_BUFFER_DESC desc = {};
  game_lighting->GetDesc(&desc);
  constexpr UINT CUBE_OFFSET = 3 * 16;
  constexpr UINT CUBE_BYTES = 6 * 16;
  constexpr UINT HARMONICS_FLAG_OFFSET = (10 * 16) + 12;
  if (desc.ByteWidth < HARMONICS_FLAG_OFFSET + 4) return false;
  const std::unique_lock lock(state.mutex);
  if (!state.device) return false;
  if (state.ambient_lighting_bytes != desc.ByteWidth) {
    state.ambient_lighting.Reset();
    state.ambient_lighting_bytes = 0;
    const D3D11_BUFFER_DESC copy = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    if (FAILED(state.device->CreateBuffer(&copy, nullptr, state.ambient_lighting.GetAddressOf()))) return false;
    state.ambient_lighting_bytes = desc.ByteWidth;
  }
  if (!state.no_ambient) {
    constexpr std::array<float, CUBE_BYTES / 4> ZEROS = {};
    const D3D11_BUFFER_DESC zeros = {.ByteWidth = CUBE_BYTES, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = ZEROS.data()};
    if (FAILED(state.device->CreateBuffer(&zeros, &data, state.no_ambient.GetAddressOf()))) return false;
  }
  if (state.ambient_frame != state.frame || state.ambient_source != game_lighting.Get()) {
    native->CopyResource(state.ambient_lighting.Get(), game_lighting.Get());
    const D3D11_BOX cube = {.left = 0, .top = 0, .front = 0, .right = CUBE_BYTES, .bottom = 1, .back = 1};
    native->CopySubresourceRegion(state.ambient_lighting.Get(), 0, CUBE_OFFSET, 0, 0, state.no_ambient.Get(), 0, &cube);
    const D3D11_BOX flag = {.left = 0, .top = 0, .front = 0, .right = 4, .bottom = 1, .back = 1};
    native->CopySubresourceRegion(state.ambient_lighting.Get(), 0, HARMONICS_FLAG_OFFSET, 0, 0, state.no_ambient.Get(), 0, &flag);
    state.ambient_frame = state.frame;
    state.ambient_source = game_lighting.Get();
  }
  native->PSSetConstantBuffers(slot, 1, state.ambient_lighting.GetAddressOf());
  state.game_lighting = std::move(game_lighting);
  state.game_lighting_slot = slot;
  return true;
}

// Rays Replace Shadow Maps for this sun light draw. Not on the campaign map: its ground isn't in the rays (C151CB0A), and the game's mask
// holds that ground's screen-space shadows.
inline bool SunAlone(const twattila::light_bounce::SunDraw& draw) {
  return draw.lighting_slot != CAMPAIGN_LIGHTING_SLOT && sun_replaces_maps.load(std::memory_order_relaxed);
}

// The frame's first sun light draw: the sun, the guides and the trace; every one: the traced visibilities bound and, with
// Path-Traced AO, the lighting without the game's ambient (the paths bring the sky's light instead; put back after).
constexpr auto OnSunDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  const auto& draw = command.template GetCallbackData<twattila::light_bounce::SunDraw>();
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr) return {};
  twattila::rt_scene::Settings settings;
  {
    const std::unique_lock lock(state.mutex);
    settings = state.settings;
  }
  ComPtr<ID3D11ShaderResourceView> depth;
  ComPtr<ID3D11Buffer> camera_buffer;
  native->PSGetShaderResources(draw.gbuffer_slot + 3, 1, depth.GetAddressOf());
  native->PSGetConstantBuffers(draw.camera_slot, 1, camera_buffer.GetAddressOf());
  if (!depth || !camera_buffer) return {};
  {
    ComPtr<ID3D11Resource> depth_resource;
    depth->GetResource(depth_resource.GetAddressOf());
    ComPtr<ID3D11Texture2D> depth_texture;
    D3D11_TEXTURE2D_DESC depth_desc = {};
    if (SUCCEEDED(depth_resource.As(&depth_texture))) depth_texture->GetDesc(&depth_desc);
    const std::unique_lock lock(state.mutex);
    state.depth_size = {depth_desc.Width, depth_desc.Height};
    state.campaign = draw.lighting_slot == CAMPAIGN_LIGHTING_SLOT;
    for (UINT index = 0; index < state.gbuffer.size(); ++index) {
      native->PSGetShaderResources(draw.gbuffer_slot + index, 1, state.gbuffer[index].ReleaseAndGetAddressOf());
    }
    state.gbuffer_camera = camera_buffer;
    state.gbuffer_frame = state.frame;
  }
  WriteSun(native, draw);
  // Coloured Shadows: the helper colours the sun's filter by the albedo guide where the screen shows the cloth.
  if (settings.reflections || settings.path_tracing || settings.coloured_shadows || upscaling::Reconstructing()) {
    WriteGuides(native, false);
  }
  if (twattila::rt_scene::Camera camera; Camera(camera_buffer.Get(), &camera)) twattila::rt_scene::Trace(native, depth.Get(), camera);
  auto* const sun = twattila::rt_scene::Visibilities()[0];
  // t51 in place of the game's mask, t40 the darker with it (SunAlone false); t41 the AO in place of the game's.
  const bool sun_alone = SunAlone(draw);
  ID3D11ShaderResourceView* traced_sun = settings.sun_shadows ? sun : nullptr;
  const std::array<ID3D11ShaderResourceView*, 2> visibilities = {sun_alone ? nullptr : traced_sun, AmbientNow()};
  const bool no_ambient = draw.lighting_slot != CAMPAIGN_LIGHTING_SLOT && PathAmbientNow() && LightingWithoutAmbient(native, draw.lighting_slot);
  if (traced_sun == nullptr && visibilities[1] == nullptr && !no_ambient) return {};
  native->PSSetShaderResources(VISIBILITY_SLOT, static_cast<UINT>(visibilities.size()), visibilities.data());
  const std::array<ID3D11ShaderResourceView*, 2> tint_and_alone = {
      (settings.coloured_shadows && traced_sun != nullptr) ? twattila::dlaa_bridge::bridge.rt_tint.srv.Get() : nullptr,
      sun_alone ? traced_sun : nullptr};
  native->PSSetShaderResources(TINT_SLOT, static_cast<UINT>(tint_and_alone.size()), tint_and_alone.data());
  // Put back in finalize callbacks: the Light Bounce draws the sun draw itself (bypass), which skips post callbacks.
  return {.finalize_callback = [](Context& command, const void*) {
    auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&native);
    if (native == nullptr) return;
    constexpr std::array<ID3D11ShaderResourceView*, 2> NONE = {};
    native->PSSetShaderResources(VISIBILITY_SLOT, static_cast<UINT>(NONE.size()), NONE.data());
    native->PSSetShaderResources(TINT_SLOT, static_cast<UINT>(NONE.size()), NONE.data());
    // The draws after this one take the rays' AO and sun too: the readers of the game's SSAO (its collect left out this frame) and
    // of its shadow mask (its passes all before this draw). Once a frame.
    CopyAmbient(native, AmbientNow());
    bool sun_shadows = false;
    {
      const std::unique_lock lock(state.mutex);
      sun_shadows = state.settings.sun_shadows;
    }
    if (auto* const sun = twattila::rt_scene::Visibilities()[0]; sun_shadows && sun != nullptr) {
      const auto& draw = command.template GetCallbackData<twattila::light_bounce::SunDraw>();
      CopySun(native, draw.gbuffer_slot + 4, sun, SunAlone(draw));
    }
    const std::unique_lock lock(state.mutex);
    if (state.game_lighting) native->PSSetConstantBuffers(state.game_lighting_slot, 1, state.game_lighting.GetAddressOf());
    state.game_lighting.Reset();
  }};
};

// A point light draw: its light (point_light_PS) kept for the next frame's trace; this frame's traced lights' bits and
// positions bound (put back after).
constexpr auto OnPointLightDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr) return {};
  ComPtr<ID3D11Buffer> point_light;
  native->PSGetConstantBuffers(2, 1, point_light.GetAddressOf());
  if (point_light) talesofarise::dlss::constants::Watch(point_light.Get(), 32);
  if (std::array<std::array<float, 4>, 2> rows = {};
      point_light && talesofarise::dlss::constants::Read(point_light.Get(), 0, std::as_writable_bytes(std::span(rows)))) {
    // point_light_PS's falloff 1 - saturate(d / g_light_radius), unsquared (pointlight00 / 01).
    twattila::rt_scene::AddLocalLight({.light = {rows[0][0], rows[0][1], rows[0][2], rows[1][3]}, .colour = {rows[1][0], rows[1][1], rows[1][2], 0.f},
                                       .falloff = twattila::dlaa_bridge::RT_LIGHT_LINEAR});
  }
  if (!twattila::rt_scene::BindLocalLights(native)) return {};
  return {.post_callback = [](Context& command, const void*) {
    auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&native);
    if (native != nullptr) twattila::rt_scene::UnbindLocalLights(native);
  }};
};

// A fog light draw: this frame's fog shadows bound (put back after), as rt_scene.hpp's OnFogDraw.
constexpr auto OnFogDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr || !twattila::rt_scene::BindFogShadows(native)) return {};
  return {.post_callback = [](Context& command, const void*) {
    auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&native);
    if (native != nullptr) twattila::rt_scene::UnbindFogShadows(native);
  }};
};

// The game's copy of its lit scene (SCENE_COPY_SHADER): Ray Reconstruction's guides again, the lit decals' colour in them [NV: DLSS-RR
// Integration Guide 310.9.16, 3.4.1: the diffuse albedo of the surface seen].
constexpr auto OnSceneCopy = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (!upscaling::Reconstructing()) return {};
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native != nullptr) {
    WriteGuides(native, true);
  }
  return {};
};

}  // namespace internal

// Whether this frame's G-buffer guides were written (the reflections, paths and Ray Reconstruction read them).
inline bool GuidesWritten() {
  const std::unique_lock lock(internal::state.mutex);
  return internal::state.guides_frame == internal::state.frame;
}

inline const twattila::rt_scene::Host HOST = {
    .camera = internal::Camera,
    .render_size = [] {
      const std::unique_lock lock(internal::state.mutex);
      return internal::state.render_size;
    },
    .guides_written = GuidesWritten,
    // The main view's camera for the cascades' main-view test (its draws' b0; none read: the cascades keep every instance).
    .capture_camera =
        [](ID3D11DeviceContext* native, twattila::rt_scene::Camera* camera) {
          ComPtr<ID3D11Buffer> buffer;
          native->VSGetConstantBuffers(0, 1, buffer.GetAddressOf());
          if (buffer) internal::Camera(buffer.Get(), camera);
          return true;
        },
    .scene_draw = internal::SceneDraw,
    .leaf_cutoff = LEAF_CUTOFF,
    .mask_uv_scales = true,
    // Soldiers and horses: their vertices named bones by no input semantic (every frame's instances and bones come as POSITION /
    // TEXCOORD rows with the animation map, or a matrix stack), so by the names of those two in the shader's own description.
    .skinned_code = [](std::span<const uint8_t> code) {
      const std::string_view bytes(reinterpret_cast<const char*>(code.data()), code.size());
      return bytes.find("t_animation_map") != std::string_view::npos || bytes.find("animation_matrix_stack") != std::string_view::npos;
    },
    // The water's guides are rt_water_plane's (WaterSurface), written with its depth.
    .rewrite_guides = [](ID3D11DeviceContext*) {},
    .cascade_last_view = true,
};

// Every present: the settings and a new frame.
inline void Update(twattila::rt_scene::Settings settings) {
  {
    const std::unique_lock lock(internal::state.mutex);
    // The campaign map keeps the game's ambient (its overlay is lit by it in the sun shader): ray-traced AO there.
    if (internal::state.campaign && settings.path_ambient) {
      settings.path_ambient = false;
      settings.ambient_occlusion = true;
    }
    internal::state.settings = settings;
    ++internal::state.frame;
    // No sun light draw in the last frame: the game's textures are let go.
    if (internal::state.gbuffer_frame + 1 < internal::state.frame) {
      internal::state.gbuffer = {};
      internal::state.gbuffer_camera.Reset();
    }
  }
  twattila::rt_scene::Update(settings);
}

// Whether the next frame's rays take the light of what they meet from the resolve's t9 (KeepColor): its writer, the game's copy of the lit
// scene (0xBC3CB71D), then runs under the rays too. Not while the helper upscales: its input colour is that light.
inline bool KeepsColor() {
  {
    const std::unique_lock lock(internal::state.mutex);
    if (!(internal::state.settings.reflections || internal::state.settings.path_tracing)) return false;
  }
  return !upscaling::Upscaled();
}

// After the screen-space reflections' resolve (its t9: this frame's lit scene, with mips): the render pixels of its first
// level are the helper's colour, last frame's light for the next frame's reflections and paths.
inline void KeepColor(reshade::api::command_list* cmd_list) {
  if (!KeepsColor()) return;
  std::array<UINT, 2> render_size;
  {
    const std::unique_lock lock(internal::state.mutex);
    render_size = internal::state.render_size;
  }
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  auto& bridge = twattila::dlaa_bridge::bridge;
  if (native == nullptr || !bridge.color.texture || render_size[0] == 0 || render_size[0] > bridge.width || render_size[1] > bridge.height) {
    return;
  }
  ComPtr<ID3D11ShaderResourceView> scene;
  native->CSGetShaderResources(9, 1, scene.GetAddressOf());
  if (!scene) return;
  ComPtr<ID3D11Resource> resource;
  scene->GetResource(resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> texture;
  D3D11_TEXTURE2D_DESC desc = {};
  if (FAILED(resource.As(&texture))) return;
  texture->GetDesc(&desc);
  if (desc.Format != DXGI_FORMAT_R16G16B16A16_FLOAT || desc.Width < render_size[0] || desc.Height < render_size[1]) return;
  const D3D11_BOX region = {.left = 0, .top = 0, .front = 0, .right = render_size[0], .bottom = render_size[1], .back = 1};
  native->CopySubresourceRegion(bridge.color.texture.Get(), 0, 0, 0, 0, resource.Get(), 0, &region);
  bridge.color_square_root = false;
}

// Ray-Traced Water Reflections (Experimental). Every water (the sea: ocean low 5487502A, medium E73D4A5E, high 16ADFD60, ultra 6B8954A6;
// rivers and lakes: waterplane 9B9EC116, low 892D56F9; the campaign map's F7103E54, 630BA7A4) is drawn after the sun light draw and before the
// reflections (32 of 32 frame traces that have them) and writes its normal, roughness and mark (64) into the G-buffer, which the game's own
// reflections read. The rays leave from that surface, as from every other one in the G-buffer [NV: RTXPT RTReflections.hlsl:40-74, place,
// normal and roughness of the G-buffer at its reflection pass], and Ray Reconstruction is told it too [NV: DLSS-RR Integration Guide
// 310.9.16, 3.4.1: the guides toward a strongly reflecting water surface]: before the reflections' first pass (ssrhiz00: its t0 the depth,
// b0 the camera) rt_water_plane writes the marked pixels' guides, their depth and a mask, and the reflections are traced from it (rt_core
// Reflections: the positions again). Where a water's draw leaves the game's depth as it was, its depth comes from the sea's plane
// (OnSeaDraw) and the water planes' meshes, drawn here depth-only (OnWaterDraw's records). The resolve takes the rays there as everywhere
// (shaders/ssrresolve00).
inline void WaterSurface(reshade::api::command_list* cmd_list) {
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  ComPtr<ID3D11DeviceContext1> native1;
  if (native == nullptr || !GuidesWritten() || FAILED(native->QueryInterface(IID_PPV_ARGS(native1.GetAddressOf())))) return;
  ComPtr<ID3D11ShaderResourceView> depth;
  ComPtr<ID3D11Buffer> camera;
  native->CSGetShaderResources(0, 1, depth.GetAddressOf());
  native->CSGetConstantBuffers(0, 1, camera.GetAddressOf());
  ComPtr<ID3D11Resource> resource;
  if (depth) depth->GetResource(resource.GetAddressOf());
  ComPtr<ID3D11Texture2D> texture;
  if (!camera || !resource || FAILED(resource.As(&texture))) return;
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  auto& state = internal::state;
  internal::Water water;
  std::array<ComPtr<ID3D11ShaderResourceView>, 4> gbuffer;
  std::vector<internal::WaterDraw> draws;
  std::array<uint32_t, 12> constants = {};
  {
    const std::unique_lock lock(state.mutex);
    const auto& size = state.render_size;
    const bool sea = state.sea_frame == state.frame && !state.sea_in_depth;
    const size_t draw_count = (state.water_draws_frame == state.frame && !state.planes_in_depth) ? state.water_draw_count : 0u;
    if (!(state.settings.reflections && state.settings.water_reflections) || state.gbuffer_frame != state.frame || size[0] == 0
        || desc.SampleDesc.Count != 1 || desc.Width < size[0] || desc.Height < size[1] || !internal::PrepareObjects(native)) {
      return;
    }
    draws.assign(state.water_draws.begin(), state.water_draws.begin() + static_cast<std::ptrdiff_t>(draw_count));
    auto& kept = state.water;
    D3D11_TEXTURE2D_DESC kept_desc = {};
    if (kept.depth) kept.depth->GetDesc(&kept_desc);
    if (kept_desc.Width != desc.Width || kept_desc.Height != desc.Height) {
      const D3D11_TEXTURE2D_DESC depth_desc = {.Width = desc.Width, .Height = desc.Height, .MipLevels = 1, .ArraySize = 1,
                                               .Format = DXGI_FORMAT_R32_TYPELESS, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                               .BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE};
      D3D11_TEXTURE2D_DESC mask_desc = depth_desc;
      mask_desc.Format = DXGI_FORMAT_R8_UNORM;
      const D3D11_UNORDERED_ACCESS_VIEW_DESC uav_desc = {.Format = DXGI_FORMAT_R32_FLOAT, .ViewDimension = D3D11_UAV_DIMENSION_TEXTURE2D};
      D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = DXGI_FORMAT_R32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D};
      view_desc.Texture2D.MipLevels = 1;
      const D3D11_BUFFER_DESC constants_desc = {.ByteWidth = sizeof(constants), .Usage = D3D11_USAGE_DEFAULT,
                                                .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      D3D11_TEXTURE2D_DESC meshes_desc = depth_desc;
      meshes_desc.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
      const D3D11_DEPTH_STENCIL_VIEW_DESC target_desc = {.Format = DXGI_FORMAT_D32_FLOAT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D};
      const D3D11_DEPTH_STENCIL_DESC nearest_desc = {.DepthEnable = TRUE, .DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL,
                                                     .DepthFunc = D3D11_COMPARISON_LESS};
      const D3D11_RASTERIZER_DESC both_sides_desc = {.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE, .DepthClipEnable = TRUE};
      kept = {};
      if (FAILED(device->CreateTexture2D(&meshes_desc, nullptr, kept.meshes.GetAddressOf()))
          || FAILED(device->CreateDepthStencilView(kept.meshes.Get(), &target_desc, kept.meshes_target.GetAddressOf()))
          || FAILED(device->CreateShaderResourceView(kept.meshes.Get(), &view_desc, kept.meshes_view.GetAddressOf()))
          || FAILED(device->CreateDepthStencilState(&nearest_desc, kept.nearest.GetAddressOf()))
          || FAILED(device->CreateRasterizerState(&both_sides_desc, kept.both_sides.GetAddressOf()))
          || FAILED(device->CreateComputeShader(__rt_water_plane.data(), __rt_water_plane.size(), nullptr, kept.shader.GetAddressOf()))
          || FAILED(device->CreateBuffer(&constants_desc, nullptr, kept.constants.GetAddressOf()))
          || FAILED(device->CreateTexture2D(&depth_desc, nullptr, kept.depth.GetAddressOf()))
          || FAILED(device->CreateUnorderedAccessView(kept.depth.Get(), &uav_desc, kept.depth_uav.GetAddressOf()))
          || FAILED(device->CreateShaderResourceView(kept.depth.Get(), &view_desc, kept.depth_view.GetAddressOf()))
          || FAILED(device->CreateTexture2D(&mask_desc, nullptr, kept.mask.GetAddressOf()))
          || FAILED(device->CreateUnorderedAccessView(kept.mask.Get(), nullptr, kept.mask_uav.GetAddressOf()))
          || FAILED(device->CreateShaderResourceView(kept.mask.Get(), nullptr, kept.mask_view.GetAddressOf()))) {
        kept = {};
        return;
      }
    }
    water = kept;
    gbuffer = state.gbuffer;
    const auto& plane = state.sea_plane;
    constants = {std::bit_cast<uint32_t>(plane[0]), std::bit_cast<uint32_t>(plane[1]), std::bit_cast<uint32_t>(plane[2]),
                 std::bit_cast<uint32_t>(plane[3]), size[0], size[1], sea ? 1u : 0u, draws.empty() ? 0u : 1u,
                 std::bit_cast<uint32_t>(state.settings.water_soft ? internal::WATER_SOFT_ROUGHNESS : 0.f)};
  }
  {
    const talesofarise::dlss::ContextStateScope scope(native1.Get(), state.private_state.Get());
    const auto& bridge = twattila::dlaa_bridge::bridge;
    // The water planes' meshes, nearest first, with this frame's camera (b0) and their own g_world (b2).
    if (!draws.empty()) {
      const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(constants[4]), .Height = static_cast<float>(constants[5]), .MaxDepth = 1.f};
      native->ClearDepthStencilView(water.meshes_target.Get(), D3D11_CLEAR_DEPTH, 1.f, 0);
      native->OMSetRenderTargets(0, nullptr, water.meshes_target.Get());
      native->OMSetDepthStencilState(water.nearest.Get(), 0);
      native->RSSetState(water.both_sides.Get());
      native->RSSetViewports(1, &viewport);
      native->PSSetShader(nullptr, nullptr, 0);
      for (const auto& draw : draws) {
        const std::array<ID3D11Buffer*, 3> buffers = {camera.Get(), nullptr, draw.world.Get()};
        native->IASetInputLayout(draw.layout.Get());
        native->IASetVertexBuffers(0, 1, draw.vertices.GetAddressOf(), &draw.stride, &draw.offset);
        native->IASetIndexBuffer(draw.indices.Get(), draw.index_format, draw.index_offset);
        native->IASetPrimitiveTopology(draw.topology);
        native->VSSetShader(draw.shader.Get(), nullptr, 0);
        native->VSSetConstantBuffers(0, static_cast<UINT>(buffers.size()), buffers.data());
        if (draw.indices) {
          native->DrawIndexedInstanced(draw.count, draw.instances, draw.first, draw.base, draw.first_instance);
        } else {
          native->DrawInstanced(draw.count, draw.instances, draw.first, draw.first_instance);
        }
      }
      // Unbound: the CS reads it, the game's buffers are not held by the private state.
      const std::array<ID3D11Buffer*, 3> no_buffers = {};
      ID3D11Buffer* no_vertices = nullptr;
      const UINT zero = 0;
      native->OMSetRenderTargets(0, nullptr, nullptr);
      native->IASetVertexBuffers(0, 1, &no_vertices, &zero, &zero);
      native->IASetIndexBuffer(nullptr, DXGI_FORMAT_UNKNOWN, 0);
      native->IASetInputLayout(nullptr);
      native->VSSetShader(nullptr, nullptr, 0);
      native->VSSetConstantBuffers(0, static_cast<UINT>(no_buffers.size()), no_buffers.data());
    }
    ID3D11Buffer* buffers[] = {camera.Get(), water.constants.Get()};
    std::array<ID3D11UnorderedAccessView*, 6> targets = {water.depth_uav.Get(),    bridge.diffuse_albedo.uav.Get(), bridge.specular_albedo.uav.Get(),
                                                         bridge.normals.uav.Get(), bridge.roughness.uav.Get(),      water.mask_uav.Get()};
    native->UpdateSubresource(water.constants.Get(), 0, nullptr, constants.data(), 0, 0);
    native->CSSetShader(water.shader.Get(), nullptr, 0);
    native->CSSetConstantBuffers(0, 2, buffers);
    const std::array<ID3D11ShaderResourceView*, 4> inputs = {depth.Get(), water.meshes_view.Get(), gbuffer[0].Get(), gbuffer[2].Get()};
    native->CSSetShaderResources(0, static_cast<UINT>(inputs.size()), inputs.data());
    native->CSSetUnorderedAccessViews(0, static_cast<UINT>(targets.size()), targets.data(), nullptr);
    native->Dispatch((constants[4] + 7) / 8, (constants[5] + 7) / 8, 1);
    // Unbound here: the private state keeps its bindings, the depth and guides are read elsewhere.
    targets = {};
    const std::array<ID3D11ShaderResourceView*, 4> no_inputs = {};
    native->CSSetUnorderedAccessViews(0, static_cast<UINT>(targets.size()), targets.data(), nullptr);
    native->CSSetShaderResources(0, static_cast<UINT>(no_inputs.size()), no_inputs.data());
  }
  twattila::rt_scene::Reflections(native, water.depth_view.Get());
  bool traced = false;
  {
    auto& rays = twattila::rt_scene::internal::runtime;
    const std::unique_lock lock(rays.mutex);
    traced = rays.water_traced;
  }
  const std::unique_lock lock(state.mutex);
  state.water_frame = traced ? state.frame : UINT64_MAX;
}

// The game's own march is still needed: this frame's rays did not leave from the water (its row off, or not traced).
inline bool WaterKeepsMarch() {
  const std::unique_lock lock(internal::state.mutex);
  return internal::state.water_frame != internal::state.frame;
}

// The rays stand in for the game's SSAO this frame, the answer every game shares (rt_core AmbientReplacedNow, as it was last
// published): the rays' AO, or Path-Traced AO taking the game's ambient out. The game's line sweep (ssao00) and collect
// (ssao01, OnGameAmbientCollect) are left out then: every reader takes the rays' AO (the sun light draws at t41, the
// others from the game's target, CopyAmbient), under Path-Traced AO none.
inline bool GameAmbientReplaced() {
  return twattila::rt_scene::internal::ambient_replaced.load(std::memory_order_acquire);
}

// The game's SSAO collect (ssao01, 98BB1159) while GameAmbientReplaced: its target cleared open (1: no occlusion where
// the rays' AO doesn't come this frame) and kept for CopyAmbient. True: the game's collect runs.
inline bool OnGameAmbientCollect(reshade::api::command_list* cmd_list) {
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr || !GameAmbientReplaced()) return true;
  ComPtr<ID3D11UnorderedAccessView> target;
  native->CSGetUnorderedAccessViews(0, 1, target.GetAddressOf());
  if (!target) return true;
  constexpr std::array<float, 4> OPEN = {1.f, 1.f, 1.f, 1.f};
  native->ClearUnorderedAccessViewFloat(target.Get(), OPEN.data());
  const std::unique_lock lock(internal::state.mutex);
  internal::state.game_ambient = std::move(target);
  internal::state.game_ambient_frame = internal::state.frame;
  return false;
}

// The traced AO at t41 for the reflections' resolve (shaders/ssrresolve00; `bind` false: unbound) where the sun light draws
// had it this frame (OnSunDraw's rule): the environment the resolve takes off the scene is then the one they added.
inline void BindResolveAmbient(reshade::api::command_list* cmd_list, bool bind) {
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr) return;
  ID3D11ShaderResourceView* ambient = (bind ? internal::AmbientNow() : nullptr);
  native->CSSetShaderResources(internal::VISIBILITY_SLOT + 1, 1, &ambient);
}

// rt_water_plane's mask at t45 for the resolve, while this frame's rays left from the water; `bind` false: unbound.
inline void BindWaterMask(reshade::api::command_list* cmd_list, bool bind) {
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr) return;
  ComPtr<ID3D11ShaderResourceView> mask;
  if (bind) {
    const std::unique_lock lock(internal::state.mutex);
    if (internal::state.water_frame == internal::state.frame) mask = internal::state.water.mask_view;
  }
  native->CSSetShaderResources(45, 1, mask.GetAddressOf());
}

// The sea's draw (ocean low 5487502A, medium E73D4A5E, high 16ADFD60, ultra 6B8954A6): whether it writes its depth; if not, its plane for
// this frame's WaterSurface (ocean_VS at VS b1: c1, g_decal_ocean_projection_plane, taken with its normal up).
inline void OnSeaDraw(reshade::api::command_list* cmd_list) {
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr) return;
  {
    const std::unique_lock lock(internal::state.mutex);
    internal::state.sea_in_depth = internal::WritesDepth(native);
    if (!std::exchange(internal::state.sea_depth_logged, true)) {
      renodx::utils::log::i("[Shogun 2] Ray-traced water reflections: the sea's depth is ", (internal::state.sea_in_depth ? "" : "not "), "in the game's.");
    }
    if (internal::state.sea_in_depth) return;
  }
  ComPtr<ID3D11Buffer> ocean;
  native->VSGetConstantBuffers(1, 1, ocean.GetAddressOf());
  std::array<float, 4> plane = {};
  bool read = false;
  if (ocean) {
    talesofarise::dlss::constants::Watch(ocean.Get(), 32);
    read = talesofarise::dlss::constants::Read(ocean.Get(), 16, std::as_writable_bytes(std::span(plane)));
  }
  // The buffer holds only values that never change: filled once before Watch, no upload ever comes. Then the GPU's copy of it,
  // read when it is there (no wait) and asked for again; the last plane until then.
  if (ocean && !read && native->GetType() == D3D11_DEVICE_CONTEXT_IMMEDIATE) {
    D3D11_BUFFER_DESC desc = {};
    ocean->GetDesc(&desc);
    ComPtr<ID3D11Device> device;
    native->GetDevice(device.GetAddressOf());
    auto& state = internal::state;
    const std::unique_lock lock(state.mutex);
    if (state.device == device && state.settings.reflections && state.settings.water_reflections) {
      D3D11_BUFFER_DESC kept_desc = {};
      if (state.sea_copy) state.sea_copy->GetDesc(&kept_desc);
      if (kept_desc.ByteWidth != desc.ByteWidth) {
        const D3D11_BUFFER_DESC copy_desc = {.ByteWidth = desc.ByteWidth, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
        state.sea_copied.reset();
        if (SUCCEEDED(device->CreateBuffer(&copy_desc, nullptr, state.sea_copy.ReleaseAndGetAddressOf()))) {
          native->CopyResource(state.sea_copy.Get(), ocean.Get());
        }
      } else if (D3D11_MAPPED_SUBRESOURCE mapped = {};
                 SUCCEEDED(native->Map(state.sea_copy.Get(), 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped))) {
        std::memcpy(state.sea_copied.emplace().data(), static_cast<const std::byte*>(mapped.pData) + 16, sizeof(plane));
        native->Unmap(state.sea_copy.Get(), 0);
        native->CopyResource(state.sea_copy.Get(), ocean.Get());
      }
      read = state.sea_copied.has_value();
      if (read) plane = *state.sea_copied;
    }
  }
  if (read) {
    const float length = std::sqrt((plane[0] * plane[0]) + (plane[1] * plane[1]) + (plane[2] * plane[2]));
    const float up = (plane[1] < 0.f) ? -length : length;
    if (length > 0.f && std::abs(plane[1]) > 0.90003914f * length) {
      const std::unique_lock lock(internal::state.mutex);
      if (internal::state.sea_frame == UINT64_MAX) {
        renodx::utils::log::i("[Shogun 2] Ray-traced water reflections: the sea's plane found (",
                              (internal::state.sea_copied ? "the GPU's copy" : "the game's upload"), ").");
      }
      internal::state.sea_plane = {plane[0] / up, plane[1] / up, plane[2] / up, plane[3] / up};
      internal::state.sea_frame = internal::state.frame;
    }
  }
}

// A battle water plane's draw (waterplane high / medium / ultra 9B9EC116, low 892D56F9; the main view's, with the reflections and the
// water's on): kept for this frame's WaterSurface (internal::WaterDraw), unless it writes its depth.
constexpr auto OnWaterDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  using Arguments = typename Context::ArgumentType;
  constexpr bool INDEXED = std::is_same_v<Arguments, renodx::utils::command_action::DrawIndexedArguments>;
  if constexpr (!INDEXED && !std::is_same_v<Arguments, renodx::utils::command_action::DrawArguments>) {
    return {};
  } else {
    auto* native = reinterpret_cast<ID3D11DeviceContext*>(command.cmd_list->get_native());
    renodx::utils::directx::TryNativeFromReShadeProxy(&native);
    if (native == nullptr) return {};
    ComPtr<ID3D11DepthStencilView> depth_view;
    native->OMGetRenderTargets(0, nullptr, depth_view.GetAddressOf());
    ComPtr<ID3D11Resource> depth_resource;
    if (depth_view) depth_view->GetResource(depth_resource.GetAddressOf());
    ComPtr<ID3D11Texture2D> depth_texture;
    D3D11_TEXTURE2D_DESC depth_desc = {};
    if (depth_resource && SUCCEEDED(depth_resource.As(&depth_texture))) depth_texture->GetDesc(&depth_desc);
    ComPtr<ID3D11Buffer> world;
    native->VSGetConstantBuffers(2, 1, world.GetAddressOf());
    D3D11_BUFFER_DESC world_desc = {};
    if (world) world->GetDesc(&world_desc);
    ComPtr<ID3D11Device> device;
    native->GetDevice(device.GetAddressOf());
    {
      auto& state = internal::state;
      const std::unique_lock lock(state.mutex);
      if (!(state.settings.reflections && state.settings.water_reflections) || !world
          || state.depth_size != std::array<UINT, 2>{depth_desc.Width, depth_desc.Height}) {
        return {};
      }
      state.planes_in_depth = internal::WritesDepth(native);
      if (!std::exchange(state.planes_depth_logged, true)) {
        renodx::utils::log::i("[Shogun 2] Ray-traced water reflections: the rivers' and lakes' depth is ", (state.planes_in_depth ? "" : "not "),
                              "in the game's.");
      }
      if (state.planes_in_depth) return {};
      if (state.water_draws_frame != state.frame) {
        state.water_draws_frame = state.frame;
        state.water_draw_count = 0;
      }
      if (state.water_draw_count == internal::MAX_WATER_DRAWS) return {};
      if (state.water_draws.size() == state.water_draw_count) state.water_draws.emplace_back();
      auto& draw = state.water_draws[state.water_draw_count];
      D3D11_BUFFER_DESC kept_desc = {};
      if (draw.world) draw.world->GetDesc(&kept_desc);
      const D3D11_BUFFER_DESC copy_desc = {.ByteWidth = world_desc.ByteWidth, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
      if (kept_desc.ByteWidth != world_desc.ByteWidth && FAILED(device->CreateBuffer(&copy_desc, nullptr, draw.world.ReleaseAndGetAddressOf()))) {
        draw.world.Reset();
        return {};
      }
      native->CopyResource(draw.world.Get(), world.Get());
      native->IAGetInputLayout(draw.layout.ReleaseAndGetAddressOf());
      native->IAGetVertexBuffers(0, 1, draw.vertices.ReleaseAndGetAddressOf(), &draw.stride, &draw.offset);
      native->IAGetIndexBuffer(draw.indices.ReleaseAndGetAddressOf(), &draw.index_format, &draw.index_offset);
      native->IAGetPrimitiveTopology(&draw.topology);
      native->VSGetShader(draw.shader.ReleaseAndGetAddressOf(), nullptr, nullptr);
      const auto& arguments = command.arguments;
      draw.instances = std::max(arguments.instance_count, 1u);
      draw.first_instance = arguments.first_instance;
      if constexpr (INDEXED) {
        draw.count = arguments.index_count;
        draw.first = arguments.first_index;
        draw.base = arguments.vertex_offset;
      } else {
        draw.indices.Reset();
        draw.count = arguments.vertex_count;
        draw.first = arguments.first_vertex;
        draw.base = 0;
      }
      ++state.water_draw_count;
    }
    return {};
  }
};

// Before the Light Bounce's sun draw hooks (registration order: this frame's trace first). `casters_out_of_view`: SCENE_SHADERS
// listed (off: none, the scene as before: no listed draws, the captured buffer's clip-space room whole).
// rt_scene.hpp's OnParticleDraw (this host can't include rt_scene.hpp): named, so Uninstall can remove it (the shared
// command_action registry outlives this module).
constexpr auto OnParticleDraw = []<typename Context>(Context& command) -> renodx::utils::command_action::CallbackResult<Context> {
  if (twattila::rt_scene::internal::active.load(std::memory_order_relaxed) || twattila::rt_scene::internal::runtime.settings.stream_particles) {
    twattila::rt_scene::internal::CaptureParticles(command);
  }
  return {};
};
inline bool smoke_shadows_installed = false;

// `smoke_shadows`: rt_scene.hpp's InstallSmokeShadows' steps on rt_core's statics (off: no particle hook, as before).
inline void Install(bool casters_out_of_view, bool smoke_shadows) {
  talesofarise::dlss::constants::log_tag = "[Shogun 2 constants]";
  talesofarise::dlss::constants::Use(DLL_PROCESS_ATTACH);
  twattila::rt_scene::InstallScene(casters_out_of_view ? std::span<const twattila::rt_scene::SceneShader>(SCENE_SHADERS)
                                                       : std::span<const twattila::rt_scene::SceneShader>(),
                                   HOST);
  reshade::register_event<reshade::addon_event::init_pipeline>(internal::OnInitPipeline);
  // The paths' sun light with Path-Traced AO (rt_core's RT_PATH_SUN_LIGHT, as rt_scene.hpp's InstallSunDraws sets it).
  twattila::rt_scene::internal::sun_colour = internal::SUN_OFFSETS[4];
  twattila::light_bounce::SetRayTracedTrace(&twattila::rt_scene::internal::TraceLightBounce);
  for (const auto& draw : SUN_DRAWS) {
    renodx::utils::command_action::Register(
        internal::OnSunDraw, {.shader_hash = draw.shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW}, &draw);
  }
  for (const uint32_t shader_hash : POINT_LIGHT_SHADERS) {
    renodx::utils::command_action::Register(
        internal::OnPointLightDraw, {.shader_hash = shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  renodx::utils::command_action::Register(
      internal::OnFogDraw, {.shader_hash = FOG_LIGHT_SHADER, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  renodx::utils::command_action::Register(
      internal::OnSceneCopy, {.shader_hash = SCENE_COPY_SHADER, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  for (const uint32_t shader_hash : WATER_PLANE_SHADERS) {
    renodx::utils::command_action::Register(
        OnWaterDraw, {.shader_hash = shader_hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
  if (smoke_shadows) {
    smoke_shadows_installed = true;
    twattila::rt_scene::internal::smoke_vertex_shaders = SMOKE_VERTEX_SHADERS;
    twattila::rt_scene::internal::smoke_pixel_shaders = SMOKE_PIXEL_SHADERS;
    if (!twattila::rt_scene::internal::clip_captures) {
      reshade::register_event<reshade::addon_event::init_pipeline>(twattila::rt_scene::internal::OnInitPipeline);
    }
    renodx::utils::command_action::Register(
        OnParticleDraw, {.shader_hash = SMOKE_VERTEX_SHADERS[0].hash, .command_types = renodx::utils::command_action::COMMAND_TYPE_DIRECT_DRAW});
  }
}

inline void Uninstall() {
  renodx::utils::command_action::Unregister(internal::OnSunDraw);
  renodx::utils::command_action::Unregister(internal::OnPointLightDraw);
  renodx::utils::command_action::Unregister(internal::OnFogDraw);
  renodx::utils::command_action::Unregister(internal::OnSceneCopy);
  renodx::utils::command_action::Unregister(OnWaterDraw);
  if (std::exchange(smoke_shadows_installed, false)) {
    renodx::utils::command_action::Unregister(OnParticleDraw);
    if (!twattila::rt_scene::internal::clip_captures) {
      reshade::unregister_event<reshade::addon_event::init_pipeline>(twattila::rt_scene::internal::OnInitPipeline);
    }
  }
  twattila::light_bounce::SetRayTracedTrace(nullptr);
  twattila::rt_scene::internal::sun_colour = 0;
  reshade::unregister_event<reshade::addon_event::init_pipeline>(internal::OnInitPipeline);
  twattila::rt_scene::UninstallScene();
  talesofarise::dlss::constants::Use(DLL_PROCESS_DETACH);
}

// After the tone mapper (tonemap00 / 01): ray tracing's Debug View over its output (bridge-size RGBA16F only).
inline void OnTonemapDrawn(reshade::api::command_list* cmd_list) {
  auto* native = reinterpret_cast<ID3D11DeviceContext*>(cmd_list->get_native());
  renodx::utils::directx::TryNativeFromReShadeProxy(&native);
  if (native == nullptr) return;
  ComPtr<ID3D11RenderTargetView> target_view;
  native->OMGetRenderTargets(1, target_view.GetAddressOf(), nullptr);
  if (!target_view) return;
  ComPtr<ID3D11Resource> resource;
  target_view->GetResource(resource.GetAddressOf());
  if (ComPtr<ID3D11Texture2D> target; SUCCEEDED(resource.As(&target))) twattila::rt_scene::DrawDebugView(native, target.Get());
}

// The game's device is going away: the addon's objects on it with it (the bridge after it: upscaling.hpp).
inline void OnDestroyDevice(reshade::api::device* device) {
  {
    const std::unique_lock lock(internal::state.mutex);
    internal::state.device.Reset();
    internal::state.private_state.Reset();
    internal::state.guides.Reset();
    internal::state.sun.Reset();
    internal::state.sun_offsets.Reset();
    internal::state.into_game.Reset();
    internal::state.game_ambient.Reset();
    internal::state.game_ambient_frame = UINT64_MAX;
    internal::state.sun_mask.Reset();
    internal::state.sun_mask_uav.Reset();
    internal::state.sun_mask_copy.Reset();
    internal::state.sun_mask_copy_view.Reset();
    internal::state.no_ambient.Reset();
    internal::state.ambient_lighting.Reset();
    internal::state.ambient_lighting_bytes = 0;
    internal::state.game_lighting.Reset();
    internal::state.gbuffer = {};
    internal::state.gbuffer_camera.Reset();
    internal::state.sea_copy.Reset();
    internal::state.sea_copied.reset();
    internal::state.water = {};
    internal::state.water_draws.clear();
    internal::state.water_draw_count = 0;
    internal::state.failed = false;
  }
  twattila::rt_scene::OnDestroyDevice(device);
}

}  // namespace twshogun2::ray_tracing
