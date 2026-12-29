/*
 * Copyright (C) 2026 ArshiaTN
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <shared_mutex>
#include <utility>

#include <embed/shaders.h>

#include "../../utils/log.hpp"
#include "./dlaa_bridge.hpp"
#include "./frame_history.hpp"
#include "./output_bindings.hpp"
#include "./pass_timing.hpp"
#include "./screen_space_shadows.hpp"

// Torch and Fire Shadows (Experimental): the screen-space shadows' march (sss_bend_extended's light mode) from the game's
// point lights, into the lit bits the ray-traced point light shadows give (rt_local_lights.hlsli: t42, b9), which the
// replaced light shaders read unchanged. rt_scene.hpp's light draw hook hands each light draw's instances over when no
// rays trace them: copied on the GPU (POSITION2: position and reach, POSITION1: colour); at the frame's first light draw
// last frame's copies give the lights (sss_lights: the rays' pick, the brightest and nearest, each once) and each one's
// Bend dispatches over the rectangle its reach covers, all marched in one indirect dispatch over this frame's depth (the
// sun draw's copy, screen_space_shadows.hpp: the light draws come after it). In Attila from the forms' Length (internal's
// LIGHT_FORMS_LENGTH, light_forms_timed_length and light_forms_culled_length) the pick is sss_lights_reach (each light's
// cull radius R_j too) and the march R-817's sss_bend_lights* forms; below it, and in games without those forms,
// sss_lights (Attila's sss_lights_whole: of every light, not of the first 4096) and sss_bend_extended's light mode.
// Positions one frame late, matched within the hook's 0.25 m. "All" (Settings::lights_every, Attila): every light without bits
// marches a short shadow in its own draw (torch_march.hlsli), by the last row of b9. D3D11.
namespace twattila::screen_space_lights {

using Microsoft::WRL::ComPtr;

// The Torch and Fire Shadows row is shown where rt_scene.hpp's InstallPointLights hooks the game's light draws.
static bool installed = false;

// "All": the step past 32, where the host's light shaders know the short march (Attila's, with the light forms).
#if __has_include(<embed/sss_bend_lights.h>)
constexpr bool EVERY_LIGHT = true;
#else
constexpr bool EVERY_LIGHT = false;
#endif

// A frame's light instances: the copy for the GPU here and the one rt_scene.hpp reads back for the rays. Room for 32,768 of
// 32 bytes: night1's 9,593 drawn twice.
constexpr UINT POINT_LIGHT_BYTES = 1024 * 1024;

namespace internal {

constexpr UINT MAX_DRAWS = 256;              // sss_lights' records
constexpr UINT MAX_LIGHTS = 32;              // the mask's bits (sss_lights)
constexpr UINT MAX_ENTRIES = 1 + (2 * MAX_LIGHTS * 8);  // the dispatch list: its header, two entries each of 8 a light
constexpr UINT LIST_LIGHTS = 128;            // rt_local_lights.hlsli's b9 arrays (dlaa_bridge.h RT_ALL_LIGHTS)
constexpr UINT LIGHT_LIST = (LIST_LIGHTS * 2) + 2;      // b9's float4s: positions, count, colours, rt_light_real
constexpr UINT LIGHT_MASK_SLOT = 42;
constexpr UINT LIGHT_CONSTANTS_SLOT = 9;
static bool logged_order = false;
// R-817 L1 (designs\d_sssl_1205.md 2.5, MUST-5): S0c's proof of the light shaders' six inputs. S0c-2 (s0c2_1207)
// passed all six at the first light draw of 14 night1 frames (9 at 100 %, 5 at 67 %): t3's depth bits equal sss.depth's
// (0 ulps), so LIGHT_CULL_DEPTH_ULPS keeps 4. Test only (the add-on reads it once): the cases set false for their
// L1-off arms; RENODX_TW_TEST_NO_LIGHT_CULL turns L1 off (the timing checks' L1-off arm). Frames below
// the forms' Length run sss_lights, which zeroes the list header's z: Q3 (a)'s session-largest reach restarts after a
// Length change.
constexpr bool LIGHT_CULL_PROVEN = true;
static bool light_cull_test = LIGHT_CULL_PROVEN && GetEnvironmentVariableW(L"RENODX_TW_TEST_NO_LIGHT_CULL", nullptr, 0) == 0;
// The light forms' block skip from this Length (BendShader's 960 for the extended march without Find, night 12-04's T2),
// kept at 960 pending ATN: the 12-06 skip pairing (skip form minus its noskip twin) gave +0.035..+0.136 ms in the light
// scenes and -0.30 / -0.67 ms in "all in reach" at L960 / L1920. No Resolution term: the torches march at Full.
constexpr float LIGHT_SKIP_LENGTH = 960.f;
// The light forms from this Length (R-861 rule R1, gq 41 12-08: r861_table_1208.md section 5). From 480 Step A's forms
// (A / A-off) were faster than the march before in every timed row (stage 6, 12-06); at 67% (DLSS Quality) Length 240's
// A rows were slower (+0.009 / +0.011 ms), and the other shares below 100% are untimed at 240.
constexpr float LIGHT_FORMS_LENGTH = 480.f;
// From this Length at 100% (L1 on or off) and at DLSS Balanced: faster in every timed cell (100% -0.04 .. -1.63 ms, L1-off
// frames -0.006 .. -0.27; Balanced 9 faster, 1 within noise). Test only (the add-on keeps 240): the cases' control sets
// LIGHT_FORMS_LENGTH, the cut before R1.
static float light_forms_timed_length = 240.f;
// From this Length (every Length) at 100% with L1 on: Q56 (a), ATN 12-08: 6 cells -0.06 .. -0.23 ms, 2 "all in reach"
// cells +0.005 / +0.009 ms (r861_table_1208.md). 120 is untimed (between 60's and 240's faster rows). Not with L1 off
// (L60 A-off: 8 of 8 cells slower) nor at Balanced (L60 A: 8 of 8 slower): those keep light_forms_timed_length. Test only
// (the add-on keeps 60): the cases' controls set the cuts before it.
static float light_forms_culled_length = 60.f;
// DLSS Balanced's share (feature_settings.hpp's DLSS_MODE_SCALES, which asserts it).
constexpr float BALANCED_SHARE = 0.58f;
// Test only (the add-on keeps true; the cases set false: Step A's forms at every Length): the forms' Length cut.
static bool light_forms_cut = true;
// Test only (the add-on keeps true): R-817 Q3 (a), every R_j at least the session's largest reach.
static bool light_reach_floor = true;

}  // namespace internal

// Whether the light draws take these shadows now (the screen-space shadows on with lights asked for).
inline bool Wanted() {
  const std::shared_lock lock(screen_space_shadows::internal::runtime.mutex);
  const auto& settings = screen_space_shadows::internal::runtime.settings;
  return settings.enabled && settings.lights != 0;
}

// A light draw's instances: `buffer` from byte `first` on, `count` of them `stride` apart, each one's position and reach
// at `position` bytes in, its colour at `colour`.
struct Instances {
  ID3D11Buffer* buffer = nullptr;
  UINT first = 0;
  UINT count = 0;
  UINT stride = 0;
  UINT position = 0;
  UINT colour = 0;
};

// A light draw (rt_scene.hpp's hook, no rays tracing them): its instances copied for the next frame; at the frame's
// first, this frame's lights from last frame's copies and their lit bits; they and the lights bound for it (t42, b9:
// rt_scene's UnbindLocalLights after). False: none this frame (nothing bound). With every light marching, b9 is bound in every
// frame, its list empty where nothing was marched.
inline bool OnLightDraw(ID3D11DeviceContext* native, const Instances& instances) {
  using screen_space_shadows::internal::ComputeState;
  auto& runtime = screen_space_shadows::internal::runtime;
  const std::unique_lock lock(runtime.mutex);
  auto& objects = runtime.objects;
  auto& lights = objects.lights;
  ComPtr<ID3D11Device> device;
  native->GetDevice(device.GetAddressOf());
  if (!runtime.settings.enabled || runtime.settings.lights == 0 || objects.device.Get() != device.Get() || !objects.bend_extended[0]) {
    return false;
  }
  // The game's predicate can be on at a light draw, and it skips updates, copies, clears and dispatches too: the lights' copy would
  // keep an older frame's bytes, the frame's march would be left out.
  const PredicateOff predicate_off(native);
  // Their objects on the screen-space shadows' device, made when first needed.
  if (!lights.shader) {
    if (lights.again.Waits(runtime.frame)) return false;
    const auto buffer = [&](UINT bytes, UINT bind, UINT misc, UINT stride, ComPtr<ID3D11Buffer>* made) {
      const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind, .MiscFlags = misc, .StructureByteStride = stride};
      return SUCCEEDED(device->CreateBuffer(&desc, nullptr, made->GetAddressOf()));
    };
    constexpr UINT STRUCTURED = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED;
    constexpr UINT READ_WRITE = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
    const D3D11_UNORDERED_ACCESS_VIEW_DESC arguments_view = {
        .Format = DXGI_FORMAT_R32_TYPELESS,
        .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
        .Buffer = {.FirstElement = 0, .NumElements = 3, .Flags = D3D11_BUFFER_UAV_FLAG_RAW},
    };
    const D3D11_SHADER_RESOURCE_VIEW_DESC instances_view = {
        .Format = DXGI_FORMAT_R32_TYPELESS,
        .ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX,
        .BufferEx = {.FirstElement = 0, .NumElements = POINT_LIGHT_BYTES / 4, .Flags = D3D11_BUFFEREX_SRV_FLAG_RAW},
    };
    constexpr std::array<UINT, 4> LIGHT_MODE = {0, 1, 0, 0};  // sss_bend's b3: no sun dispatch, light mode
    const D3D11_BUFFER_DESC mode_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_IMMUTABLE, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    const D3D11_SUBRESOURCE_DATA mode_data = {.pSysMem = LIGHT_MODE.data()};
#if __has_include(<embed/sss_bend_lights.h>)
    // R-817 (Attila): with each light's cull radius R_j.
    bool made = SUCCEEDED(device->CreateComputeShader(__sss_lights_reach.data(), __sss_lights_reach.size(), nullptr, lights.shader.GetAddressOf()))
#else
    bool made = SUCCEEDED(device->CreateComputeShader(__sss_lights.data(), __sss_lights.size(), nullptr, lights.shader.GetAddressOf()))
#endif
                && buffer(internal::MAX_DRAWS * 16, D3D11_BIND_SHADER_RESOURCE, STRUCTURED, 16, &lights.draws)
                && SUCCEEDED(device->CreateShaderResourceView(lights.draws.Get(), nullptr, lights.draws_srv.GetAddressOf()))
                && buffer(internal::MAX_ENTRIES * 16, READ_WRITE, STRUCTURED, 16, &lights.dispatches)
                && SUCCEEDED(device->CreateUnorderedAccessView(lights.dispatches.Get(), nullptr, lights.dispatches_uav.GetAddressOf()))
                && SUCCEEDED(device->CreateShaderResourceView(lights.dispatches.Get(), nullptr, lights.dispatches_srv.GetAddressOf()))
                && buffer(internal::MAX_LIGHTS * 16, READ_WRITE, STRUCTURED, 16, &lights.coordinates)
                && SUCCEEDED(device->CreateUnorderedAccessView(lights.coordinates.Get(), nullptr, lights.coordinates_uav.GetAddressOf()))
                && SUCCEEDED(device->CreateShaderResourceView(lights.coordinates.Get(), nullptr, lights.coordinates_srv.GetAddressOf()))
                && buffer(12, D3D11_BIND_UNORDERED_ACCESS, D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS | D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS, 0,
                          &lights.arguments)
                && SUCCEEDED(device->CreateUnorderedAccessView(lights.arguments.Get(), &arguments_view, lights.arguments_uav.GetAddressOf()))
                && buffer(internal::LIGHT_LIST * 16, D3D11_BIND_UNORDERED_ACCESS, STRUCTURED, 16, &lights.list)
                && SUCCEEDED(device->CreateUnorderedAccessView(lights.list.Get(), nullptr, lights.list_uav.GetAddressOf()))
                && buffer(internal::LIGHT_LIST * 16, D3D11_BIND_CONSTANT_BUFFER, 0, 0, &lights.constants)
                && buffer(sizeof(screen_space_shadows::internal::ExtendedSettings), D3D11_BIND_CONSTANT_BUFFER, 0, 0, &lights.settings)
                && SUCCEEDED(device->CreateBuffer(&mode_desc, &mode_data, lights.mode.GetAddressOf()));
    for (size_t index = 0; made && index < lights.instances.size(); ++index) {
      made = buffer(POINT_LIGHT_BYTES, D3D11_BIND_SHADER_RESOURCE, D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS, 0, &lights.instances[index])
             && SUCCEEDED(device->CreateShaderResourceView(lights.instances[index].Get(), &instances_view, lights.instances_srv[index].GetAddressOf()));
    }
#if __has_include(<embed/sss_bend_lights.h>)
    // R-817's light forms (LightObjects::forms' order), sss_lights_whole for below the forms' Length and the list cleared
    // once: its header's z holds the session's largest reach (sss_lights_reach), from 0.
    const auto compute = [&](const auto& code, ComPtr<ID3D11ComputeShader>* shader) {
      return SUCCEEDED(device->CreateComputeShader(code.data(), code.size(), nullptr, shader->ReleaseAndGetAddressOf()));
    };
    made = made && compute(__sss_lights_whole, &lights.noreach_shader)
           && compute(__sss_bend_lights, &lights.forms[0])
           && compute(__sss_bend_lights_auto, &lights.forms[1])
           && compute(__sss_bend_lights_steps, &lights.forms[2])
           && compute(__sss_bend_lights_auto_steps, &lights.forms[3])
           && compute(__sss_bend_lights_short, &lights.forms[4])
           && compute(__sss_bend_lights_auto_short, &lights.forms[5])
           && compute(__sss_bend_lights_steps_short, &lights.forms[6])
           && compute(__sss_bend_lights_auto_steps_short, &lights.forms[7])
           && compute(__sss_bend_lights_precise, &lights.forms[8])
           && compute(__sss_bend_lights_auto_precise, &lights.forms[9])
           && compute(__sss_bend_lights_steps_precise, &lights.forms[10])
           && compute(__sss_bend_lights_auto_steps_precise, &lights.forms[11])
           && compute(__sss_bend_lights_short_precise, &lights.forms[12])
           && compute(__sss_bend_lights_auto_short_precise, &lights.forms[13])
           && compute(__sss_bend_lights_steps_short_precise, &lights.forms[14])
           && compute(__sss_bend_lights_auto_steps_short_precise, &lights.forms[15])
           && compute(__sss_bend_lights_noskip, &lights.noskip_forms[0])
           && compute(__sss_bend_lights_short_noskip, &lights.noskip_forms[1])
           && compute(__sss_bend_lights_precise_noskip, &lights.noskip_forms[2])
           && compute(__sss_bend_lights_short_precise_noskip, &lights.noskip_forms[3]);
    if (made) {
      constexpr std::array<UINT, 4> ZERO = {};
      native->ClearUnorderedAccessViewUint(lights.dispatches_uav.Get(), ZERO.data());
    }
#endif
    if (!made) {
      if (lights.again.Failed(runtime.frame)) {
        renodx::utils::log::w("[Total War] Torch and Fire Shadows: could not create their shaders or buffers: off until it can.");
      }
      // Nothing half made stays; what the sun's draw gave does.
      lights = {.camera = std::move(lights.camera), .msaa = lights.msaa, .again = lights.again};
      return false;
    }
    lights.again = {};
  }

  // The frame's first: last frame's copies give this frame's lights, marched over this frame's depth (the sun draw's).
  if (lights.frame != runtime.frame) {
    lights.frame = runtime.frame;
    lights.current = 1 - lights.current;
    lights.records[lights.current].clear();
    lights.bytes[lights.current] = 0;
    lights.complete[lights.current] = true;
    const size_t last = 1 - lights.current;
    const auto& last_records = lights.records[last];
    const bool depth_ready = runtime.computed_frame == runtime.frame && lights.camera;
    if (!depth_ready && !std::exchange(internal::logged_order, true)) {
      renodx::utils::log::i("[Total War] Torch and Fire Shadows: a light draw came before the sun's: none that frame.");
    }
    lights.marched = depth_ready && !last_records.empty()
                     && (lights.mask_uav
                         || screen_space_shadows::internal::MakeTexture(device.Get(), objects.width, objects.height, DXGI_FORMAT_R32_UINT,
                                                                        &lights.mask_uav, &lights.mask_srv));
    const float units_per_metre = 1.f / dlaa_bridge::bridge.metres_per_unit;
    const float light_range = runtime.settings.light_range * units_per_metre;
    // rt_local_lights.hlsli's rt_light_real: w 0 without "All", no short shadow.
    const std::array<float, 4> every_row = {0.f, 0.f, light_range, (runtime.settings.lights_every ? units_per_metre : 0.f)};
    if (lights.marched) {
      // Pass dump (test only): the march's inputs, its outputs before (and after) and the CPU state the replay sets.
      const pass_dump::Pass dump(native, "sss.lights");
      if (pass_dump::Recording()) {
        pass_dump::Keep("sss.settings_cpu", &runtime.settings, sizeof(runtime.settings));
        pass_dump::Keep("sss.uploaded_extended", &objects.uploaded_extended, sizeof(objects.uploaded_extended));
        pass_dump::Value("sss.frame", runtime.frame);
        pass_dump::Value("sss.lights_current", lights.current);
        pass_dump::Value("sss.lights_last_bytes", lights.bytes[last]);
        pass_dump::Value("sss.lights_last_complete", lights.complete[last]);
        pass_dump::Resource(native, "sss.lights_instances", lights.instances[last].Get());
        pass_dump::Resource(native, "sss.lights_camera", lights.camera.Get());
        pass_dump::Resource(native, "sss.settings", objects.settings.Get());
        pass_dump::Resource(native, "sss.depth", objects.depth_srv.Get());
        pass_dump::Resource(native, "sss.parameters", objects.parameters.Get());
        pass_dump::Resource(native, "sss.thin", objects.thin_texture.Get());
        pass_dump::Resource(native, "sss.lights_dispatches", lights.dispatches.Get());
        pass_dump::Resource(native, "sss.lights_coordinates", lights.coordinates.Get());
        pass_dump::Resource(native, "sss.lights_arguments", lights.arguments.Get());
        pass_dump::Resource(native, "sss.lights_list", lights.list.Get());
        pass_dump::Resource(native, "sss.lights_constants", lights.constants.Get());
        pass_dump::Resource(native, "sss.lights_mask", lights.mask_srv.Get());
      }
      std::array<std::array<uint32_t, 4>, internal::MAX_DRAWS> draws = {};
      std::ranges::copy(last_records, draws.begin());
      if (!pass_dump::Bytes("sss.lights_draws", draws.data(), sizeof(draws))) return false;
      native->UpdateSubresource(lights.draws.Get(), 0, nullptr, draws.data(), 0, 0);
      // No shader writes this row; the list's copy into b9 takes it along.
      constexpr D3D11_BOX EVERY_ROW = {.left = (internal::LIGHT_LIST - 1) * 16, .top = 0, .front = 0, .right = internal::LIGHT_LIST * 16, .bottom = 1, .back = 1};
      native->UpdateSubresource(lights.list.Get(), 0, &EVERY_ROW, every_row.data(), 0, 0);
      // The sun's march as it ran this frame (Auto Thickness, the banners' share), with the lights' pick.
      screen_space_shadows::internal::ExtendedSettings settings = objects.uploaded_extended;
      settings.sun_tangent = 0.f;
      settings.coloured = 0.f;
      settings.lights_wanted = std::min(runtime.settings.lights, internal::MAX_LIGHTS);
      settings.light_draws = static_cast<uint32_t>(last_records.size());
      settings.units_per_metre = units_per_metre;
      settings.light_range = light_range;
#if __has_include(<embed/sss_bend_lights.h>)
      const auto [steps, short_tier] = screen_space_shadows::internal::PickBendForm(objects.uploaded);
      // R-817 L1 (MUST-2, MUST-5): the cull spheres cut the march only where S0c proved the light shaders' inputs,
      // the depth is single-sample and last frame's copy holds every light draw's instances; else every R_j +inf (L2
      // stays). F1: below 100 % render scale only 67 % was captured (its viewport at 0, 0 and its b12 share exactly
      // 2560 / 3840); the other DLSS shares' viewport and rounding are not proven, so every steps form keeps L1 off.
      const bool light_cull_scale = !steps;
      settings.light_cull = ((internal::light_cull_test && light_cull_scale && !lights.msaa && lights.complete[last]) ? 1u : 0u);
      settings.light_reach_floor = (internal::light_reach_floor ? 1u : 0u);
      // Below the forms' Length sss_lights_whole (it zeroes the list header's z: the session's largest reach restarts there).
      // Balanced: anti_aliasing sizes the render by frame_history::AspectSize (whole aspect units), so its width is
      // 0.58 of the display's within that rounding (4K: 2224 of 2227.2) or a plain round's half pixel (the timed rows'
      // 2227); Quality (67%) and a Custom 57% (4K: 2192) lie outside.
      const auto& uploaded = objects.uploaded;
      const float balanced_width = internal::BALANCED_SHARE * uploaded.width;
      const auto balanced_size = frame_history::AspectSize(static_cast<uint32_t>(uploaded.width), static_cast<uint32_t>(uploaded.height),
                                                           internal::BALANCED_SHARE);
      const bool balanced = std::abs(uploaded.render_width - balanced_width)
                            <= std::abs(static_cast<float>(balanced_size[0]) - balanced_width) + 0.5f;
      // L1 on means 100% (light_cull_scale). A frame with L1 off at Length 60 / 120 restarts the session's largest reach.
      float forms_length = internal::LIGHT_FORMS_LENGTH;
      if (settings.light_cull != 0u) {
        forms_length = internal::light_forms_culled_length;
      } else if (!steps || balanced) {
        forms_length = internal::light_forms_timed_length;
      }
      const bool light_forms = !internal::light_forms_cut || runtime.settings.samples >= forms_length;
      const auto& pick = (light_forms ? lights.shader : lights.noreach_shader);
#else
      const auto& pick = lights.shader;
#endif
      if (!pass_dump::Bytes("sss.lights_settings", &settings, sizeof(settings))) return false;
      if (std::memcmp(&settings, &lights.uploaded_settings, sizeof(settings)) != 0) {
        native->UpdateSubresource(lights.settings.Get(), 0, nullptr, &settings, 0, 0);
        lights.uploaded_settings = settings;
      }
      const ComputeState game_state(native);
      {
        const pass_timing::OwnPass mark(native, "sss_lights", pass_timing::Stage::COMPUTE);
        ComputeState::Bind(native, pick.Get(), {lights.instances_srv[last].Get(), lights.draws_srv.Get()},
                           {lights.dispatches_uav.Get(), lights.coordinates_uav.Get(), lights.arguments_uav.Get(), lights.list_uav.Get()},
                           {lights.camera.Get(), nullptr, objects.settings.Get(), nullptr, lights.settings.Get()});
        native->Dispatch(1, 1, 1);
      }
      {
        const pass_timing::OwnPass mark(native, "sss_lights_clear", pass_timing::Stage::NONE);
        const D3D11_BOX list = {.left = 0, .top = 0, .front = 0, .right = internal::LIGHT_LIST * 16, .bottom = 1, .back = 1};
        native->CopySubresourceRegion(lights.constants.Get(), 0, 0, 0, 0, lights.list.Get(), 0, &list);
        constexpr std::array<UINT, 4> ALL_LIT = {UINT_MAX, UINT_MAX, UINT_MAX, UINT_MAX};
        native->ClearUnorderedAccessViewUint(lights.mask_uav.Get(), ALL_LIT.data());
      }
      const size_t variant = screen_space_shadows::internal::ExtendedVariant(runtime.settings.auto_thickness, false);
      const pass_timing::OwnPass mark(native, screen_space_shadows::internal::EXTENDED_NAMES[variant], pass_timing::Stage::COMPUTE);
      ID3D11ShaderResourceView* thin = (settings.thin_light > 0.f) ? objects.thin_srv.Get() : nullptr;
      // The sun's render share and sample count (screen_space_shadows' Compute): the march's steps and its tier.
#if __has_include(<embed/sss_bend_lights.h>)
      // R-817's light forms (b1: the lights' positions, L1's sphere centres): the block skip from LIGHT_SKIP_LENGTH,
      // else its twin (the *_steps and Auto Thickness forms have no skip). Below the forms' Length the march before them
      // (they read no b1).
      const bool auto_thickness = runtime.settings.auto_thickness;
      const size_t tier = (runtime.settings.precise ? 2 : 0) + (short_tier ? 1 : 0);
      const bool noskip = !steps && !auto_thickness && screen_space_shadows::internal::use_skip_twins
                          && runtime.settings.samples < internal::LIGHT_SKIP_LENGTH;
      const size_t form = (((tier * 2) + (steps ? 1 : 0)) * 2) + (auto_thickness ? 1 : 0);
      const auto& form_shader = (noskip ? lights.noskip_forms[tier] : lights.forms[form]);
      ID3D11ComputeShader* march = (light_forms ? form_shader.Get() : screen_space_shadows::internal::BendShader(objects, true, variant));
      ComputeState::Bind(native, march,
                         {objects.depth_srv.Get(), objects.parameters_srv.Get(), thin, nullptr, lights.dispatches_srv.Get(), lights.coordinates_srv.Get()},
                         {nullptr, nullptr, nullptr, lights.mask_uav.Get()},
                         {lights.camera.Get(), lights.constants.Get(), objects.settings.Get(), lights.mode.Get(), lights.settings.Get()});
#else
      ComputeState::Bind(native, screen_space_shadows::internal::BendShader(objects, true, variant),
                         {objects.depth_srv.Get(), objects.parameters_srv.Get(), thin, nullptr, lights.dispatches_srv.Get(), lights.coordinates_srv.Get()},
                         {nullptr, nullptr, nullptr, lights.mask_uav.Get()},
                         {lights.camera.Get(), nullptr, objects.settings.Get(), lights.mode.Get(), lights.settings.Get()});
#endif
      native->CSSetSamplers(0, 1, objects.border.GetAddressOf());
      native->DispatchIndirect(lights.arguments.Get(), 0);
    } else if (runtime.settings.lights_every) {
      std::array<std::array<float, 4>, internal::LIGHT_LIST> constants = {};
      constants.back() = every_row;
      native->UpdateSubresource(lights.constants.Get(), 0, nullptr, constants.data(), 0, 0);
    }
  }

  auto& records = lights.records[lights.current];
  UINT& bytes = lights.bytes[lights.current];
  const UINT count = (instances.stride == 0) ? 0 : std::min(instances.count, (POINT_LIGHT_BYTES - bytes) / instances.stride);
  const bool copied = instances.buffer != nullptr && count != 0 && records.size() < internal::MAX_DRAWS;
  // R-817 L1: a light draw not wholly in the copy (unreadable, past MAX_DRAWS or POINT_LIGHT_BYTES) turns the cull off in
  // the frame that reads it.
  if (instances.count != 0 && (!copied || count < instances.count)) {
    lights.complete[lights.current] = false;
  }
  if (copied) {
    const D3D11_BOX box = {.left = instances.first, .top = 0, .front = 0, .right = instances.first + (count * instances.stride), .bottom = 1, .back = 1};
    const pass_timing::OwnPass mark(native, "sss_lights_copy", pass_timing::Stage::NONE);
    native->CopySubresourceRegion(lights.instances[lights.current].Get(), 0, bytes, 0, 0, instances.buffer, 0, &box);
    records.push_back({bytes, count, instances.stride, instances.position | (instances.colour << 16)});
    bytes += count * instances.stride;
  }
  if (!lights.marched && !runtime.settings.lights_every) return false;
  ID3D11ShaderResourceView* const mask = (lights.marched ? lights.mask_srv.Get() : nullptr);
  native->PSSetShaderResources(internal::LIGHT_MASK_SLOT, 1, &mask);
  native->PSSetConstantBuffers(internal::LIGHT_CONSTANTS_SLOT, 1, lights.constants.GetAddressOf());
  return true;
}

}  // namespace twattila::screen_space_lights
