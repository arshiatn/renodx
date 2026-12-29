# The Light Bounce's apply at the render resolution and its composite (tests.cpp: G4 and G6 of R-2385), light_bounce.hpp itself on
# a D3D11 device. Needs a twattila build's include folder (the embedded shaders): -Include, by default build\twattila.include.
# The run holds a shared ticket of tools\tw's GPU lock (-NoLock: the caller already holds it).
# -Moving: bars 24 and 25 alone, then its row W9 with D3D11's debug layer. -Step build / run: one half (the build queue's part, the GPU lock's part).
# -Mutants: the planted faults instead, each a build of its own with one place of the module changed (clang's file overlay; no
# file of this tree is written); each must fail its bar. -Only M3,M5: those alone; without -Mutants -Only 27: that program alone (0, 12, 27). -OutDir: where the programs are built and run.
# -Callers: the faults of light_bounce_history.hlsli once in each of its four callers beside the resolve, the shaders alone (rows W15, W15o, by
# the program of a run without -Callers in the same -OutDir): -Step build compiles them, run judges them.
# -Dump: the game's shader files (0x<hash>.<target>.cso). -ReShade: a ReShade64.dll for the bars 12 (proxy.cpp) and 27 (samples.cpp), copied
# beside them as d3d11.dll and as dxgi.dll; without one the two are left out, with a line. The cost of bar 27's pictures, on a quiet PC alone:
# reshade_run27\twin_samples.exe time.
# -Nrd: NVIDIA's NRD, built (build\downloads\nrd\NRD_94d2fa2_d3d11), its passes' headers beside -Include (twattila.nrd): the module as Attila 64's
# release build has it, for every bar; without them bar 18 is left out, with a line.
param([string]$Include = '', [switch]$NoLock, [ValidateSet('both', 'build', 'run')][string]$Step = 'both', [switch]$Mutants,
      [string[]]$Only = @(), [string]$OutDir = '', [string]$Dump = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso',
      [string]$ReShade = '', [string]$Nrd = '', [switch]$Moving, [switch]$Callers)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\part_names.ps1')
. (Join-Path $PSScriptRoot '..\tw_precompiled.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
$external = Join-Path $repairRoot 'external'
# Test programs only in the maintainer's excluded folder, one a worktree.
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_bounce_composite') (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

# Name, the bar that must fail, file, the text (once in it), its replacement; of a shader file: the composite's build it changes; of
# moving.hpp's: what is run alone, and its row where that has another name.
$bounce = 'light_bounce.hpp'
$upgrade = '..\..\utils\resource_upgrade.hpp'
$faults = @(
  @('M1', 5, $bounce, "  for (const BoundView& bound : light_views) {`n    (native->*bound.set)(bound.slot, 1, bound.view.GetAddressOf());`n  }`n", ''),
  @('M2', 5, $bounce, "  const PredicateOff predicate_off(native);`n  const std::vector<BoundView> light_views", '  const std::vector<BoundView> light_views'),
  @('M3', 5, 'output_bindings.hpp', 'count_ = slot + 1;', 'count_ = D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT;'),
  @('M4', 5, $bounce, 'const UINT write_slots = UavSlots(native);', 'const UINT write_slots = 1;'),
  @('M5', 6, $bounce, '{objects.run_camera.Get(), objects.constants.Get(), objects.run_constants.Get()}',
    '{run.camera.Get(), objects.constants.Get(), objects.run_constants.Get()}'),
  @('M6', 7, $bounce, "        internal::EndRun(native);`n        return false;`n      }`n      internal::EndRun(native);`n      if (reason == nullptr && !objects.run_constants)",
    "        return false;`n      }`n      internal::EndRun(native);`n      if (reason == nullptr && !objects.run_constants)"),
  @('M7', 3, $bounce, "`n      run.constants.entries[0] = entry;", "`n      entry.function = D3D11_COMPARISON_ALWAYS;`n      run.constants.entries[0] = entry;"),
  @('M8', 1, 'light_bounce_composite.cs_5_0.hlsl', 'added.rgb, 1.f);', 'added.rgb * ((material & 3u) == 3u ? 0.6f : 1.f), 1.f);',
    'light_bounce_composite_direct'),
  @('M9', 7, $bounce, "  light_bounce::EndRun(native);`n  if (sun_end_due", '  if (sun_end_due'),
  @('M10', 1, $bounce, '.direct = objects.bounce_scale == 1', '.direct = false && objects.bounce_scale == 1'),
  @('M11', 8, $bounce, 'alpha_reader.store(device, std::memory_order_relaxed);', 'alpha_reader.store(nullptr, std::memory_order_relaxed);'),
  @('M12', 5, $bounce, "        const PredicateOff predicate_off(native);`n        frame_history::KeepCamera", '        frame_history::KeepCamera'),
  @('M13', 7, $bounce, '} else if (share) {', '} else if (false) {'),
  @('M14', 9, 'rays_preset.hpp', '{"PathTracedUnifiedRange", 0.f}', '{"PathTracedUnifiedRange", 2.f}'),
  # Directional's gain taken at the trace's normal, not the pixel's.
  @('M15', 1, 'light_bounce_apply.hlsli', 'pinned.zonal, normal);', 'pinned.zonal, normalize(sh.trace_normal));', 'light_bounce_composite_sh_direct'),
  @('M16', 8, $bounce, 'if (internal::runtime.twin.texture && internal::alpha_reader', 'if (false && internal::alpha_reader'),
  @('M17', 8, $bounce, 'resource::upgrade::DeactivateCloneHotSwap(owner, {reinterpret_cast<uint64_t>(own.Get())});', ''),
  @('M18', 8, $bounce, "  internal::TakeTwinBack(false);`n  internal::DropRun();`n", ''),
  @('M19', 1, $bounce, ' && objects.traced_frame == runtime.frame && !held', ''),
  @('M20', 6, $bounce, '  internal::RunEnds::Register();', ''),
  @('M21', 6, $bounce, 'if (renodx::utils::resource::upgrade::shared.data != nullptr)', 'if (false)'),
  # The composite only where RENODX_TW_COMPOSITE asks for it (the default before 12-23).
  @('M38', 6, $bounce, "form[0] - '0' : internal::FORM_COMPOSITE;", "form[0] - '0' : internal::FORM_PER_DRAW;"),
  @('M39', 8, $bounce, '&& sliders.strength > 0.f && internal::runtime.twin.write,', '&& internal::runtime.twin.write,'),
  # The torches' light not told, and the twin's device from the Light Bounce's objects, which are not made with it off.
  @('M44', 8, $bounce, "  internal::SeeLight(device.Get(), light.Get(), desc);`n", ''),
  @('M45', 8, $bounce, 'light_device = std::exchange(internal::seen_light.device, nullptr);', 'light_device = internal::runtime.objects.device;'),
  @('M22', 8, $bounce, '  internal::alpha_reader.compare_exchange_strong(reader, nullptr);', ''),
  @('M23', 8, $bounce, '!(internal::runtime.twin.refused && internal::runtime.twin.original == light)', '!internal::runtime.twin.refused'),
  @('M24', 8, $bounce, '    if (SUCCEEDED(device->CreateTexture2D(&desc, nullptr, through', '    if (false && SUCCEEDED(device->CreateTexture2D(&desc, nullptr, through'),
  # The skin model's colour squared as the standard one's (the form before 12-22, R-2610); its rule left out of the composite; the
  # prepare without each pixel's model, or reading the stencil while the game has it as its target; the guides with skin whose mask
  # has the water flag's bit as water, or with the skin's mask as its specular colour.
  @('M25', 1, 'light_bounce.hlsli', 'return colour.rgb;', 'return colour.rgb * colour.rgb * (1.f - colour.a);', 'light_bounce_composite_direct'),
  @('M26', 4, 'light_bounce_composite.cs_5_0.hlsl', "    run_diffuse_rule = run_entries[index].diffuse_rule;`n", '', 'light_bounce_composite'),
  @('M27', 11, $bounce, 'inputs[internal::FRAMES_VIEW] = material_id::Stencil(device.Get(), gbuffer.back());', ''),
  @('M30', 11, $bounce, "native->OMSetRenderTargets(0, nullptr, nullptr);  // the game's depth-stencil texture among them", ''),
  @('M31', 13, 'aa_rr_guides.cs_5_0.hlsl', 'const float3 diffuse = skin ? colour.rgb : (water ?',
    'const float3 diffuse = (skin && (uint(material.a * 255.f + 0.5f) & TW_RR_WATER_FLAG) == 0u) ? colour.rgb : ((water || skin) ?', 'aa_rr_guides_models'),
  @('M32', 13, 'aa_rr_guides.cs_5_0.hlsl', '(skin ? (float3)1.f : material.rgb)', 'material.rgb', 'aa_rr_guides_models'),
  # Both albedos 0 on black without a reflectance.
  @('M88', 13, 'aa_rr_guides.cs_5_0.hlsl', 'RrDiffuseAlbedo(diffuse, specular)', 'diffuse', 'aa_rr_guides_models'),
  # The samples' planes: the trace's own normal from the planes, the planes without levels of their own, no planes without Back-Face
  # Rejection.
  @('M33', 14, $bounce, "inputs[internal::RECEIVER_VIEW] = objects.prepared_geometry.srv.Get();`n          }", "inputs[internal::RECEIVER_VIEW] = sampled_geometry.srv.Get();`n          }"),
  @('M34', 14, $bounce, 'sampled_geometry.level_rtvs[level].Get()};', 'objects.prepared_geometry.level_rtvs[level].Get()};'),
  @('M35', 14, $bounce, 'internal::PLANES_BUILT && !rays;', 'internal::PLANES_BUILT && !rays && runtime.settings.backface != 0.f;'),
  # NVIDIA's question whether a sample's surface faces the texel, turned round in the trace.
  @('M37', 14, 'light_bounce_trace.hlsli', 'dot(-front, source.normal) > 0.01f', 'dot(front, source.normal) > 0.01f', 'light_bounce_trace_screen_reach'),
  # NRD's finished bounce averaged over frames again; the sky in a block's light; Full without its seventh level.
  @('M40', 15, $bounce, 'if (rays && scale == 1 && dlaa_bridge::bridge.nrd_bounce) {', 'if (false) {'),
  @('M87', 15, $bounce, '.forgets_rays = dlaa_bridge::bridge.nrd_bounce}', '.forgets_rays = false}'),
  @('M89', 15, $bounce, 'if ((last_rays != rays || shows_held) && dlaa_bridge::bridge.nrd_bounce) {', 'if (false) {'),
  # The same at Full alone, not where the rays come back, not where the paths' sky begins; Checkerboard left on.
  @('M150', 15, $bounce, '.forgets_rays = dlaa_bridge::bridge.nrd_bounce}', '.forgets_rays = scale == 1 && dlaa_bridge::bridge.nrd_bounce}'),
  @('M151', 15, $bounce, 'if ((last_rays != rays || shows_held) && dlaa_bridge::bridge.nrd_bounce) {', 'if ((last_rays != rays || shows_held) && scale == 1 && dlaa_bridge::bridge.nrd_bounce) {'),
  @('M152', 15, $bounce, 'if ((last_rays != rays || shows_held) && dlaa_bridge::bridge.nrd_bounce) {', 'if (((last_rays && !rays) || shows_held) && dlaa_bridge::bridge.nrd_bounce) {'),
  @('M153', 15, $bounce, 'if ((last_rays != rays || shows_held) && dlaa_bridge::bridge.nrd_bounce) {', 'if (last_rays != rays && dlaa_bridge::bridge.nrd_bounce) {'),
  @('M154', 15, $bounce, "        runtime.settings.history = 0.f;`n        runtime.settings.checkerboard = 0.f;`n", "        runtime.settings.history = 0.f;`n"),
  # WIRING, NVIDIA's Sky Light: the draw's cube not handed on; the one a slot further.
  @('M185', 15, $bounce, '.sky = sky.Get(), .strength', '.strength'),
  @('M186', 15, $bounce, 'PSGetShaderResources(sun_draw.sky_slot, 1, sky', 'PSGetShaderResources(sun_draw.sky_slot + 1, 1, sky'),
  @('M41', 16, 'light_bounce_prepare_models.ps_5_0.hlsl', '#define BOUNCE_SKY_DEPTH 1.f', '', 'light_bounce_prepare_motion'),
  @('M43', 16, 'light_bounce_prepare.hlsli', 'const bool sky = BounceDepth(pixel) == BOUNCE_SKY_DEPTH;', 'const bool sky = BounceDepth(texel) != BOUNCE_SKY_DEPTH && BounceDepth(pixel) == BOUNCE_SKY_DEPTH;', 'light_bounce_prepare_motion'),
  @('M42', 17, $bounce, '((PLANES_BUILT && scale == 1u) ? 1u : 0u)', '0u'),
  # NRD: the apply told of texels, not of its resolved light (the bounce gone or at the wrong pixels); its trace's targets left on the output
  # stage while it reads them; the object lost at each other sun draw; no light for Multi-Bounce after a cut.
  @('M46', 18, $bounce, 'objects.texel_centre = -1.f;', 'objects.texel_centre = 0.f;'),
  @('M47', 18, $bounce, "        native->OMSetRenderTargets(0, nullptr, nullptr);`n        inputs[internal::RECEIVER_VIEW] = nullptr;", '        inputs[internal::RECEIVER_VIEW] = nullptr;'),
  @('M48', 18, $bounce, 'nrd_view = runtime.objects.nrd_view;', 'nrd_view = {};'),
  @('M49', 18, $bounce, ' || camera_cut::frame_cut.load(std::memory_order_relaxed),', ','),
  # What the module hands to NRD: no cameras (NRD never runs, the trace's own light shows), its metres left out, the two motion views exchanged,
  # the screen's size for the view's, the cut kept from it, its texels kept from the prepare.
  @('M50', 18, $bounce, '.cameras = (history.cameras ? &*history.cameras : nullptr),', '.cameras = nullptr,'),
  @('M51', 18, $bounce, '.units_per_metre = runtime.settings.units_per_metre,', ''),
  @('M52', 18, $bounce, 'motion.drawn_motion.Get(), motion.drawn_depth.Get()}', 'motion.drawn_depth.Get(), motion.drawn_motion.Get()}'),
  @('M53', 18, $bounce, 'nrd_view = {static_cast<uint32_t>(view.Width), static_cast<uint32_t>(view.Height)};', 'nrd_view = {runtime.display_width, runtime.display_height};'),
  @('M54', 18, $bounce, '.restart = camera_cut::frame_cut.load(std::memory_order_relaxed),', '.restart = false,'),
  @('M55', 18, $bounce, 'inputs[internal::HISTORY_VIEW] = objects.nrd->Texels();', 'inputs[internal::HISTORY_VIEW] = nullptr;'),
  # Plants light from both sides: a branch read as a plant; the marks not bound, or not with the game's MSAA; grass's own bit not
  # masked; a level without the mark; a plant's far side not turned to the texel.
  @('M56', 19, 'light_bounce_planes.ps_5_0.hlsl', '(game_stencil.Load(int3(texel, 0)).g & 0x30u) == 0x10u', '(game_stencil.Load(int3(texel, 0)).g & 0x10u) != 0u', 'light_bounce_planes'),
  @('M57', 19, $bounce, 'ID3D11ShaderResourceView* const stencil = material_id::Stencil(device.Get(), gbuffer.back(), msaa);', 'ID3D11ShaderResourceView* const stencil = nullptr;'),
  @('M58', 19, $bounce, 'ID3D11ShaderResourceView* const stencil = material_id::Stencil(device.Get(), gbuffer.back(), msaa);', 'ID3D11ShaderResourceView* const stencil = material_id::Stencil(device.Get(), gbuffer.back());'),
  @('M59', 19, 'light_bounce_planes.ps_5_0.hlsl', '(game_stencil.Load(int3(texel, 0)).g & 0x30u) == 0x10u', 'game_stencil.Load(int3(texel, 0)).g == 0x11u', 'light_bounce_planes'),
  @('M60', 19, 'light_bounce_levels.ps_5_0.hlsl', '  o1 = t_geometry_above.Load(int3(min(corner + uint2(texel.y & 1u, texel.x & 1u), last), 0));',
    "  o1 = t_geometry_above.Load(int3(min(corner + uint2(texel.y & 1u, texel.x & 1u), last), 0));`n  o1.x &= 0x7FFFFFFFu;", 'light_bounce_levels_texel'),
  @('M61', 19, 'light_bounce_trace.hlsli', 'if (dot(front, source.normal) > 0.f) source.normal = -source.normal;', '', 'light_bounce_trace_screen_reach'),
  # The planes and the Denoiser's target in every frame, or asked for in every one without memory; the sky in a block's light with the game's
  # MSAA; the levels over the whole texture, or without the view's last, partly covered texel.
  @('M70', 20, $bounce, 'wants_planes = internal::PLANES_BUILT && !rays;', 'wants_planes = internal::PLANES_BUILT;'),
  @('M71', 20, $bounce, 'if (internal::DenoiserSmooths() && !objects.denoised.srv && !objects.denoised_again', 'if (!objects.denoised.srv && !objects.denoised_again'),
  @('M72', 20, $bounce, ' && !objects.denoised_again.Waits(runtime.frame)', ''),
  @('M73', 20, $bounce, ' && !objects.planes_again.Waits(runtime.frame)', ''),
  @('M74', 21, 'light_bounce_prepare_ms_sky.ps_5_0.hlsl', '#define BOUNCE_SKY_DEPTH 1.f', '', 'light_bounce_prepare_ms_sky'),
  @('M75', 22, $bounce, '.Width = part(trace_viewport.Width, prepared_desc.Width),', '.Width = static_cast<FLOAT>(std::max(1u, prepared_desc.Width >> level)),'),
  @('M76', 22, $bounce, '(static_cast<UINT>(view) + (1u << level) - 1u) >> level)', 'static_cast<UINT>(view) >> level)'),
  # The painted overlay. WIRING, a value from the wrong place: the composite without its texture, with the frame's last draw's read mode, with the
  # game's constants as they are at the run's end, with it on the wrong entry; an empty slot taken for an overlay; the view's part not told.
  @('M78', 23, $bounce, 'inputs[OVERLAY_VIEW_SLOT - VIEWS_SLOT] = run.overlay.view.Get();', 'inputs[OVERLAY_VIEW_SLOT - VIEWS_SLOT] = nullptr;'),
  @('M79', 23, $bounce, '  settings.last_steps = run.overlay.read;', ''),
  # The composite's read mode left in the settings of the sun draw that ended its run.
  @('M66', 23, $bounce, 'LightBounceConstants settings = runtime.settings;', 'LightBounceConstants& settings = runtime.settings;'),
  @('M80', 23, $bounce, 'OVERLAY_CONSTANTS_SLOT, 1, objects.run_overlay.GetAddressOf());', 'OVERLAY_CONSTANTS_SLOT, 1, run.overlay.constants.GetAddressOf());'),
  @('M81', 23, $bounce, 'run.constants.overlay_entries = 1u << index;', 'run.constants.overlay_entries = 1u;'),
  @('M82', 23, $bounce, ' && !(run.overlay.view && overlay.view)', ''),
  @('M83', 23, $bounce, 'if (overlay_desc.Width == 1 && overlay_desc.Height == 1) {', 'if (false) {'),
  @('M62', 23, $bounce, '      native->PSSetSamplers(internal::OVERLAY_SAMPLER_SLOT, 1, game_overlay_sampler.GetAddressOf());', ''),
  @('M63', 23, $bounce, 'DisplaySized(overlay.view.Get()) ? 2.f : 1.f)', 'DisplaySized(overlay.view.Get()) ? 1.f : 1.f)'),
  @('M64', 23, 'light_bounce_composite.cs_5_0.hlsl', '? LB.last_steps : 0.f;', '? 0.f : LB.last_steps;', 'light_bounce_composite'),
  @('M65', 23, 'light_bounce_overlay.hlsli', 'weight * (1.f - alpha)', 'weight * alpha', 'light_bounce_composite'),
  # The twin that comes (the upscaler's colour waits for it): never told, told for a refused light buffer, still told after the present.
  @('M84', 8, $bounce, 'twin_coming.store(light != refused_light.load(std::memory_order_relaxed), std::memory_order_relaxed);', ''),
  @('M85', 8, $bounce, 'twin_coming.store(light != refused_light.load(std::memory_order_relaxed), std::memory_order_relaxed);', 'twin_coming.store(true, std::memory_order_relaxed);'),
  @('M86', 8, $bounce, 'internal::twin_coming.store(false, std::memory_order_relaxed);', ''),
  # The sky with a plant's mark: no sky any more for the trace.
  @('M77', 19, 'light_bounce_planes.hlsli', '(depth != BOUNCE_SKY_DEPTH && BOUNCE_LIT_ALIKE(texel))', '(BOUNCE_LIT_ALIKE(texel))', 'light_bounce_planes'),
  # The history that follows what moves on its own (moving.hpp; the last field: the row of bar 24 that must fail, run alone): his motion turned
  # in x, in y; a flat angle's wider limit; the old 11 % of the distance; the thing's own way left out of the parallax; the material not asked;
  # the weights not made whole; his motion read at the texel, without the jitter's change, of the frame before; the surfaces of the wrong frame,
  # not written without a history, with the texel's material; the count from the camera's place; no stencil; no marks asked for; the last
  # view's edge, its size; Multi-Bounce after a resolved bounce; a unit's mark as the ground's; marks under paths; a history through a cut.
  @('M91', 24, 'light_bounce_history.hlsli', '+ 0.5f + motion + float2(', '+ 0.5f + motion * float2(-1.f, 1.f) + float2(', 'light_bounce_resolve_motion', 'W2'),
  @('M92', 24, 'light_bounce_history.hlsli', '+ 0.5f + motion + float2(', '+ 0.5f + motion * float2(1.f, -1.f) + float2(', 'light_bounce_resolve_motion', 'W2'),
  @('M93', 24, 'light_bounce_history.hlsli', 'saturate(share / max(0.05f, facing))', 'saturate(share)', 'light_bounce_fast_motion', 'W5'),
  @('M94', 24, 'light_bounce_history.hlsli', 'abs(last_distance - previous.z) <= tolerance', 'abs(last_distance - previous.z) <= 0.11f * previous.z', 'light_bounce_fast_motion', 'W7'),
  @('M95', 24, 'light_bounce_history.hlsli', 'max(length(turned - previous.xy), length(turned - place))', 'length(turned - previous.xy)', 'light_bounce_fast_motion', 'W7b'),
  @('M96', 24, 'light_bounce_history.hlsli', '&& uint(last_surface.w * 3.f + 0.5f) == material', '', 'light_bounce_fast_motion', 'W7'),
  @('M97', 24, 'light_bounce_history.hlsli', 'float4(sum / taps.sum, taps.sum)', 'float4(sum, taps.sum)', 'light_bounce_trace_screen_reach', 'W15'),
  @('M98', 24, 'light_bounce_short_history.hlsli', 'BounceTapsAt(texel * (int)LB.scale,', 'BounceTapsAt(texel,', 'light_bounce_resolve_motion', 'W2'),
  @('M99', 24, 'light_bounce_history.hlsli', ' + float2(LB.jitter_change_x, LB.jitter_change_y)', '', 'light_bounce_resolve_motion', 'W2'),
  @('M100', 24, $bounce, 'last_surfaces = objects.history_surfaces[objects.history_index].srv.Get();', 'last_surfaces = objects.history_surfaces[objects.history_index ^ 1].srv.Get();', '', 'W4'),
  @('M101', 24, 'light_bounce_resolve.hlsli', 'o4 = BouncePackedSurface(', 'o4 = (LB.history > 0.f) * BouncePackedSurface(', 'light_bounce_resolve_motion', 'W6'),
  @('M102', 24, 'light_bounce_fast.hlsli', 'last_frames += t_fast.Load(tap).a * weight;', 'last_frames += t_fast.Load(int3(int2(floor(BouncePrevious(geometry.position).xy / LB.scale)), 0)).a * weight;', 'light_bounce_fast_motion', 'W4'),
  @('M103', 24, $bounce, '      own_motion = own_motion_now(native, camera.Get());', "      static frame_history::OwnMotion kept;`n      own_motion = own_motion_now(native, camera.Get());`n      std::swap(kept.views, own_motion.views);", '', 'W2'),
  @('M104', 24, $bounce, 'own_motion.views[2].Get(), inputs[internal::FRAMES_VIEW]};', 'own_motion.views[2].Get(), nullptr};', '', 'W3'),
  @('M105', 24, 'light_bounce_resolve.hlsli', 'BounceMaterial(texel * (int)LB.scale)', 'BounceMaterial(texel)', 'light_bounce_resolve_motion', 'W6'),
  @('M106', 24, $bounce, 'internal::OWN_MOTION_BUILT && sliders.strength > 0.f && (keeps_history || sliders.multi_bounce > 0.f)', 'false', '', 'W11'),
  @('M107', 24, 'light_bounce_history.hlsli', ' && all(float2(texel.xy) < last_texels)', '', 'light_bounce_fast_motion', 'W12'),
  @('M108', 24, 'light_bounce_history.hlsli', 'if (any(last_viewport != viewport)) place *=', 'if (false) place *=', 'light_bounce_resolve_motion', 'W12'),
  @('M109', 24, $bounce, 'if (objects.resolved_bounce && !nrd) {', 'if (false) {', '', 'W13'),
  @('M110', 24, 'light_bounce.hlsli', 'return (uint)MaterialId(bounce_stencil.Load(int3(pixel, 0)).g);', 'return (uint)MaterialId(bounce_stencil.Load(int3(pixel, 0)).g) % 3u;', 'light_bounce_resolve_motion', 'W6'),
  @('M111', 24, $bounce, '      material_id::SetMarks(material_id::MARKS_HISTORY, false);', '', '', 'W11'),
  @('M112', 24, $bounce, "      runtime.settings.history = 0.f;`n      runtime.settings.checkerboard = 0.f;`n      runtime.settings.bounces = 0.f;`n    }`n    // The ray tracing", "      runtime.settings.checkerboard = 0.f;`n      runtime.settings.bounces = 0.f;`n    }`n    // The ray tracing", '', 'W14'),
  # The texel's own normal in the place of NVIDIA's mean of four.
  @('M171', 24, 'light_bounce_short_history.hlsli', 'BOUNCE_MEAN_NORMAL(SHORT_HISTORY_NORMAL, texel));', 'geometry.normal);', 'light_bounce_resolve_motion', 'W3n'),
  # The one march's host (bar 25, moving.hpp): the kept light not moved, without the jitter's change, without his motion where no history is
  # asked for; no march behind the sun draw after a cut, Checkerboard left on there; shared with NRD, not shared for the rays' hook alone;
  # a missing march never refused; under Ray Reconstruction the open share raw at Half, smoothed at Full.
  @('M113', 25, 'light_bounce_prepare.hlsli', 'light += t_light.Load(int3(moved.base + int2(tap & 1u, tap >> 1), 0)).rgb * moved.weights[tap];', 'light += t_light.Load(int3(moved_texel, 0)).rgb * moved.weights[tap];', 'light_bounce_prepare_moved', 'T4'),
  @('M114', 25, $bounce, 'settings->jitter_change_x = own_motion.jitter_change[0] * 0.5f * view.Width;', 'settings->jitter_change_x = 0.f;', '', 'T4'),
  @('M115', 25, $bounce, 'own_motion_now != nullptr && objects.traced_frame + 1 == runtime.frame) {', 'own_motion_now != nullptr && settings.history > 0.f && objects.traced_frame + 1 == runtime.frame) {', '', 'T4'),
  @('M116', 25, $bounce, 'if (!traced || objects.march_again) {', 'if (!traced) {', '', 'T6'),
  @('M117', 25, $bounce, "    settings.checkerboard = 0.f;`n    settings.bounces = 0.f;`n  }`n  if (objects.resolved_bounce) {", "    settings.bounces = 0.f;`n  }`n  if (objects.resolved_bounce) {", '', 'T6'),
  @('M118', 25, $bounce, '&& !runtime.rays && !runtime.nrd && !shared_refused', '&& !runtime.rays && !shared_refused', '', 'T8'),
  @('M119', 25, $bounce, '&& ao && !runtime.rays && !runtime.nrd', '&& ao && internal::ray_traced_trace.load() == nullptr && !runtime.rays && !runtime.nrd', '', 'T9'),
  @('M120', 25, $bounce, 'refusal->refused = refusal->refused || refusal->missed >= 2u;', '', '', 'T10'),
  @('M121', 25, $bounce, 'const bool raw = (objects->bounce_scale == 1u && dlaa_bridge::bridge.reconstructing);', 'const bool raw = dlaa_bridge::bridge.reconstructing;', '', 'T11'),
  @('M122', 25, $bounce, '((objects->bounce_scale == 1u && (raw || options.denoise)) ? objects->open_share_direct : objects->open_share).Get()', 'objects->open_share.Get()', '', 'T11'),
  # The march's own bindings: no stencil for the history's material; the jitter's change the wrong way round; the surfaces and the counts of the
  # last frame; the open share not from the denoised texels; its Strength not told; no resolve where no history is asked for; a plant's
  # body solid while Back-Face Rejection is off.
  @('M123', 25, $bounce, 'inputs[OWN_MOTION_SLOT + 4 - VIEWS_SLOT] = stencil;', 'inputs[OWN_MOTION_SLOT + 4 - VIEWS_SLOT] = nullptr;', '', 'W3o'),
  @('M124', 25, $bounce, 'settings->jitter_change_x = own_motion.jitter_change[0] * 0.5f * view.Width;', 'settings->jitter_change_x = own_motion.jitter_change[0] * -0.5f * view.Width;', '', 'T4'),
  @('M125', 25, $bounce, 'inputs[OWN_MOTION_SLOT - VIEWS_SLOT] = objects->history_surfaces[last_index].srv.Get();', 'inputs[OWN_MOTION_SLOT - VIEWS_SLOT] = objects->history_surfaces[last_index ^ 1].srv.Get();', '', 'W4o'),
  @('M126', 25, $bounce, 'inputs[FRAMES_VIEW] = objects->fast_now.srv.Get();', 'inputs[FRAMES_VIEW] = objects->fast_kept.srv.Get();', '', 'W4o'),
  # The short history: the resolve given the last frame's; its first of two marches leaves it for the second; the history's length by a number of
  # frames and not by the time; the rays told another length.
  @('M155', 24, $bounce, 'inputs[internal::FRAMES_VIEW] = objects.fast_now.srv.Get();', 'inputs[internal::FRAMES_VIEW] = objects.fast_kept.srv.Get();', '', 'W4'),
  @('M156', 25, $bounce, 'const bool leaves_fast = options.last || !(settings->history > 0.f);', 'const bool leaves_fast = true;', '', 'T5c'),
  @('M157', 24, $bounce, '.history = (keeps_history ? internal::runtime.history_share : 0.f),', '.history = (keeps_history ? internal::HISTORY_SHARE : 0.f),', '', 'W17'),
  @('M158', 15, $bounce, '.history_frames = runtime.history_share / (1.f - runtime.history_share),', '.history_frames = 19.f,'),
  @('M159', 24, 'light_bounce_fast.hlsli', 'const bool found = last_frames > 0.f;', 'const bool found = placed;', 'light_bounce_fast_motion', 'W14', 'W14 c'),
  # The two histories' light where not all twelve texels were his: its weights not made whole. Where they were: read by four, up to the edge of this
  # frame's view. The count of the ground that was seen flatter: not shorter; by this frame's turn, by this frame's lens.
  @('M161', 24, 'light_bounce_short_history.hlsli', 'whole = taps.sum;', 'whole = 1.f;', 'light_bounce_resolve_motion', 'W3m'),
  @('M162', 24, 'light_bounce_short_history.hlsli', 'if (taps.whole) {', 'if (taps.whole && taps.sum < 0.f) {', 'light_bounce_resolve_motion', 'W2'),
  @('M163', 24, 'light_bounce_short_history.hlsli', 'clamp(taps.base + int2(at) - 1, 0, taps.last_texel)', 'clamp(taps.base + int2(at) - 1, 0, int2(ceil(BounceViewportSize() / LB.scale)) - 1)', 'light_bounce_resolve_motion', 'W12'),
  @('M164', 24, 'light_bounce_fast.hlsli', "  quality *= lerp(0.1f, 1.f, saturate(stretched * stretched * stretched * stretched));`n", '', 'light_bounce_fast_motion', 'W5', 'W5s'),
  @('M165', 24, 'light_bounce.hlsli', 'mul(float4(position.xyz / position.w, 0.f), previous_inv_view)', 'mul(float4(position.xyz / position.w, 0.f), inv_view)', 'light_bounce_fast_motion', 'W5', 'W5s'),
  @('M166', 24, 'light_bounce.hlsli', '0.5f, 1.f), previous_inv_projection)', '0.5f, 1.f), inv_projection)', 'light_bounce_fast_motion', 'W5', 'W5s'),
  # The short history's memory: never given back; given back while frames keep one.
  @('M188', 24, $bounce, '> internal::SHORT_HISTORY_FRAMES)', '> UINT64_MAX - 1u)', '', 'W19'),
  @('M189', 24, $bounce, "  objects->fast_frame = runtime.frame;`n", '', '', 'W19'),
  # Seen from the last camera at this frame's size; frames without a trace between, whose history goes on.
  @('M167', 24, 'light_bounce.hlsli', '(place + g_vpos_texel_offset) / BounceLastViewportSize()', '(place + g_vpos_texel_offset) / g_viewport_dimensions.xy', 'light_bounce_fast_motion', 'W12'),
  @('M168', 24, $bounce, 'const bool gap = objects.traced_frame', 'const bool gap = false && objects.traced_frame', '', 'W14', 'W14 d'),
  # NRD's Multi-Bounce through the same frames: the light before them; none left for the next frame.
  @('M169', 18, $bounce, 'const bool gap = objects.traced_frame', 'const bool gap = !nrd && objects.traced_frame'),
  @('M170', 18, $bounce, ' || gap || camera_cut::frame_cut.load(', ' || camera_cut::frame_cut.load('),
  # The game's t67 and t68 not given back behind the Denoiser's pass.
  @('M160', 24, $bounce, 'native->PSSetShaderResources(internal::FAST_SH_VIEWS_SLOT, internal::FAST_SH_VIEW_COUNT, game_fast_sh_views.data());', 'if (!internal::DenoiserSmooths()) native->PSSetShaderResources(internal::FAST_SH_VIEWS_SLOT, internal::FAST_SH_VIEW_COUNT, game_fast_sh_views.data());', '', 'W9'),
  @('M127', 25, $bounce, '(options.denoise ? objects->denoised_open : objects->history_open[index])', 'objects->history_open[index]', '', 'T11'),
  @('M128', 25, $bounce, '  settings.open_strength = rows.strength;', '  settings.open_strength = 0.f;', '', 'T11'),
  @('M129', 25, $bounce, 'passes.Draw("light_bounce_resolve_open",', 'if (objects->bounce_scale != 1u || !dlaa_bridge::bridge.reconstructing) passes.Draw("light_bounce_resolve_open",', '', 'T11'),
  @('M130', 25, 'light_bounce_trace.hlsli', 'const bool leaf = source.lit_alike;', 'const bool leaf = LB.backface > 0.f && source.lit_alike;', 'light_bounce_trace_open', 'T14'),
  # Thin plants: Multi-Bounce and the moved light without the reading by the distance alone, and its share by the strict one.
  @('M131', 24, 'light_bounce_prepare.hlsli', 'BounceLightTaps(BounceTapsAt(texel, depth, position, BounceViewNormal(texel), BOUNCE_MEAN_NORMAL(PREPARED_NORMAL, trace_texel)));', 'BounceTapsAt(texel, depth, position, BounceViewNormal(texel), BOUNCE_MEAN_NORMAL(PREPARED_NORMAL, trace_texel));', 'light_bounce_prepare_motion', 'T13'),
  @('M132', 24, 'light_bounce_prepare.hlsli', '    history.a = dot(taps.placed, 1.f);', '', 'light_bounce_prepare_motion', 'T13'),
  @('M133', 25, 'light_bounce_prepare.hlsli', 'BounceLightTaps(BounceTapsAt(texel, depth, position, BounceViewNormal(texel), BOUNCE_MEAN_NORMAL(PREPARED_NORMAL, moved_texel)));', 'BounceTapsAt(texel, depth, position, BounceViewNormal(texel), BOUNCE_MEAN_NORMAL(PREPARED_NORMAL, moved_texel));', 'light_bounce_prepare_moved', 'T13o'),
  # The history with NVIDIA's NRD: its surfaces not bound; each texel's material left 0; no Multi-Bounce beside its resolved light. (That its
  # surfaces are unbound before they are written: W9n, M137, on a device with the debug layer.)
  @('M134', 18, $bounce, 'last_surfaces = objects.nrd->Surfaces();', 'last_surfaces = nullptr;', '', 'W16'),
  @('M135', 18, 'nrd\light_bounce_nrd_texels.hlsl', 'const uint stencil = t_stencil.Load(int3(id.xy * (uint)LB.scale, 0)).g;', 'const uint stencil = 0u;', 'light_bounce_nrd_texels', 'W16'),
  @('M136', 18, $bounce, 'if (objects.resolved_bounce && !nrd) {', 'if (objects.resolved_bounce) {', '', 'W16'),
  @('M137', 18, $bounce, "        native->PSSetShaderResources(internal::OWN_MOTION_SLOT, 1, &no_view);`n", '', '', 'debug', 'W9n'),
  # What an Open of moving.hpp lets go of not given back.
  @('M187', 24, '..\..\..\test\tw_bounce_composite\moving.hpp', "  FreeReleased();`n", '', '', 'W1', 'W18'),
  # The light kept for the next frame's march after this frame's bounce was added to it; a blade's own body covers and sends nothing; the mask
  # alone left out for a saved NRD; beside NRD's bounce by the ambient occlusion's reach; that march in the bounce's own objects.
  @('M138', 25, $bounce, "      const pass_timing::OwnPass mark(native, name, pass_timing::Stage::PIXEL);`n      frame_history::DrawAgain(native, command.arguments);`n", "      const pass_timing::OwnPass mark(native, name, pass_timing::Stage::PIXEL);`n      frame_history::DrawAgain(native, command.arguments);`n      if (shares) {`n        internal::SunDrawPasses late(native, sun_draw, objects);`n        const D3D11_VIEWPORT late_view = internal::TraceViewport(late.viewports[0], scale);`n        copy_light(late_view);`n        native->RSSetViewports(1, &late_view);`n        late.inputs[internal::LIGHT_VIEW] = objects.light_copy_srv.Get();`n        late.inputs[internal::FRAMES_VIEW] = material_id::Stencil(device.Get(), late.gbuffer.back());`n        late.Draw(`"light_bounce_keep`", std::array{objects.kept_light.rtv.Get()}, objects.keep.Get());`n      }`n", '', 'T5'),
  @('M139', 25, 'light_bounce_trace.hlsli', 'if (center.lit_alike && abs(dot(front, center_face)) < 0.1f) continue;', 'if (center.lit_alike && abs(dot(front, center_face)) < 0.1f) { occluded |= BitmaskSectors(front, normalize(delta + normalize(source.position) * sample_thickness), view_direction, side, slice_info, slice_jitter); continue; }', 'light_bounce_trace_open', 'T1o'),
  @('M140', 25, $bounce, '&& ao && !runtime.shares && !mask_refused;', '&& ao && !runtime.shares && !mask_refused && !runtime.nrd;', '', 'T8m'),
  @('M141', 25, $bounce, '.radius = (beside_bounce ? settings.radius : (rows.radius * runtime.sliders.units_per_metre)),', '.radius = rows.radius * runtime.sliders.units_per_metre,', '', 'T8m'),
  @('M142', 18, $bounce, 'auto& objects = (mask ? runtime.mask : runtime.objects);', 'auto& objects = runtime.objects;', '', 'T8n'),
  @('M143', 25, $bounce, ': frame_history::RenderSize(light_desc.Width, light_desc.Height));', ': std::array<UINT, 2>{light_desc.Width, light_desc.Height});', '', 'T17'),
  @('M144', 25, 'light_bounce_resolve.hlsli', '(open_sums.z >= 5.f) ? max(1.1f * sqrt(', '(open_sums.z >= 99.f) ? max(1.1f * sqrt(', 'light_bounce_resolve_open', 'T18'),
  # The twin's device from its texture again: ReShade's proxy.
  @('M28', 12, $bounce, 'ID3D11Device* const device = twin.device.Get();', "ComPtr<ID3D11Device> of;`n  twin.texture->GetDevice(of.GetAddressOf());`n  ID3D11Device* const device = of.Get();"),
  @('M29', 12, $bounce, 'if (const ComPtr<ID3D11Device>& twin_device = internal::runtime.twin.device; !twin_device || twin_device.Get() == native) {',
    'if (ComPtr<ID3D11Device> twin_device; !internal::runtime.twin.texture || (internal::runtime.twin.texture->GetDevice(twin_device.GetAddressOf()), twin_device.Get() == native)) {'),
  # The twin with the game's MSAA: its clones in the game's own format; the slots, then the targets left on the game's own at the switch and the
  # resolve; WIRING, the game's resolve not heard; the twin of textures the game let go of, or with the Light Bounce off, kept; a refusal kept
  # for a light that is gone; a light with samples asked for unordered access too; the game's copy of it not heard; its quality level not
  # asked; a light with samples given its twin with the Light Bounce off.
  @('M183', 27, $upgrade, 'new_desc.texture.format = resource_info->clone_target->new_format;', 'new_desc.texture.format = resource_info->desc.texture.format;'),
  @('M184', 27, $bounce, '(native->*bound.set)(bound.slot, 1, &view);', ''),
  @('M172', 27, $bounce, 'if (!std::ranges::equal(moved, targets)) {', 'if (false) {'),
  @('M173', 27, $bounce, '  reshade::register_event<reshade::addon_event::resolve_texture_region>(internal::OnResolveLight);', ''),
  @('M174', 27, $bounce, 'if (auto& twin = internal::runtime.twin; twin.texture', 'if (auto& twin = internal::runtime.twin; false && twin.texture'),
  @('M175', 27, $bounce, 'known->compare_exchange_strong(texture, nullptr);', ''),
  @('M176', 27, $upgrade, 'if (desc.texture.samples > 1u && device->get_api()', 'if (false && device->get_api()'),
  @('M177', 27, $bounce, '    light_copied.store(true, std::memory_order_relaxed);', ''),
  @('M178', 27, $bounce, '} else if (sampled && desc.SampleDesc.Quality != 0) {', '} else if (false) {'),
  # A light the game let go, its entry gone from the map: taken for one that is there, by itself and under ReShade; the rule for render
  # targets alone, as the add-on's was.
  @('M180', 8, $bounce, 'bool gone = true;', 'bool gone = false;'),
  @('M182', 27, $bounce, 'bool gone = true;', 'bool gone = false;'),
  @('M181', 27, '..\..\..\test\tw_bounce_composite\samples.cpp', '.usage_include = reshade::api::resource_usage::render_target | reshade::api::resource_usage::resolve_dest,', '.usage_include = reshade::api::resource_usage::render_target,'),
  @('M179', 27, $bounce, '(sliders.strength > 0.f || light != internal::light_with_samples.load(std::memory_order_relaxed))', 'true'))
if ($Nrd -eq '') { $Nrd = Join-Path $repairRoot 'build\downloads\nrd\NRD_94d2fa2_d3d11' }
$nrdHeaders = Join-Path (Split-Path -Parent $Include) 'twattila.nrd'
$nrdFlags = @()
$nrdLibraries = @()
if ((Test-Path -LiteralPath (Join-Path $Nrd '_Bin\NRD.lib')) -and (Test-Path -LiteralPath (Join-Path $nrdHeaders 'light_bounce_nrd_trace.h'))) {
  $nrdFlags = @('/DRENODX_NRD_D3D11=1', "-imsvc$Nrd\Include", "-imsvc$nrdHeaders")
  $nrdLibraries = @("$Nrd\_Bin\NRD.lib", "$Nrd\_Build\_deps\shadermake-build\ShaderMakeBlob.lib")
} else {
  "OPEN bar 18: no NRD in $Nrd or no headers in $nrdHeaders"
  $faults = @($faults | Where-Object { $_[1] -ne 18 })
}
if ($Only) { $Only = Get-PartNames $Only $(if ($Mutants) { $faults | ForEach-Object { $_[0] } } else { '0', '12', '27' }) }
$games = Join-Path $repairRoot 'src\games\twattila'
$callersFolder = Join-Path $OutDir 'callers'
# Bar 27's rule for the light is the add-on's: its two usage lines word for word.
foreach ($usage in '.usage_set = static_cast<uint32_t>(reshade::api::resource_usage::unordered_access),', '.usage_include = reshade::api::resource_usage::render_target | reshade::api::resource_usage::resolve_dest,') {
  foreach ($rule in (Join-Path $games 'addon.cpp'), (Join-Path $PSScriptRoot 'samples.cpp')) {
    if (-not [IO.File]::ReadAllText($rule).Contains($usage)) { throw "The add-on's rule for the light and bar 27's differ: $rule lacks $usage" }
  }
}
# The bars with a program of their own, under ReShade.
$proxied = @{ 12 = @('twin_proxy', 'proxy.cpp', 'd3d11.dll'); 27 = @('twin_samples', 'samples.cpp', 'dxgi.dll') }
$programOf = { param($name, $bar) if ($proxied.ContainsKey($bar)) { "$($proxied[$bar][0])$name" } else { "bounce_composite$name" } }
$programs = @(if ($Mutants) { $faults | Where-Object { $Only.Count -eq 0 -or $Only -contains $_[0] } } else { @('', 0, '', '', '', ''), @('', 12, '', '', '', ''), @('', 27, '', '', '', '') | Where-Object { $Only.Count -eq 0 -or $Only -contains $_[1] } })
if ($ReShade -eq '') {
  'OPEN bars 12 and 27: no -ReShade, the twin under the real ReShade is not run'
  $programs = @($programs | Where-Object { -not $proxied.ContainsKey($_[1]) })
  if ($programs.Count -eq 0) { throw 'NOTHING RAN: every fault asked for needs -ReShade' }
}
if ($Callers) { $programs = @() }

if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $OutDir
  # For the planted shader faults and -Callers alone: a worktree without a build folder builds the test itself.
  if ($Mutants -or $Callers) {
    $fxc = (Select-String -LiteralPath (Join-Path $repairRoot 'build\CMakeCache.txt') -Pattern '^FXC_BIN:FILEPATH=(.*)$').Matches[0].Groups[1].Value
  }
  if ($Callers) {
    $history = 'light_bounce_history.hlsli'
    $text = [IO.File]::ReadAllText((Join-Path $games $history)) -replace "`r`n", "`n"
    New-Item -ItemType Directory -Force -Path $callersFolder | Out-Null
    foreach ($fault in @(, @('none', 0, $history, '', '')) + @($faults | Where-Object { $_[2] -eq $history })) {
      $name, $null, $null, $from, $to = $fault[0..4]
      if ($from -ne '' -and ($text.Length - $text.Replace($from, '').Length) -ne $from.Length) { throw "$name`: its place in $history changed" }
      $folder = Join-Path $OutDir "callers_$name"
      New-Item -ItemType Directory -Force -Path $folder | Out-Null
      Copy-Item -Force -Path (Join-Path $games 'light_bounce*.hlsl*') -Destination $folder
      if ($from -ne '') { [IO.File]::WriteAllText((Join-Path $folder $history), $text.Replace($from, $to)) }
      foreach ($shader in 'light_bounce_prepare_motion', 'light_bounce_trace_screen_reach', 'light_bounce_prepare_moved', 'light_bounce_trace_open') {
        & $fxc /nologo /O3 /T ps_5_0 /E main /I $games /Fo (Join-Path $callersFolder "$name.$shader.cso") (Join-Path $folder "$shader.ps_5_0.hlsl") | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "$name in $shader`: fxc failed" }
      }
    }
  }
  $flags = @('--target=x86_64-pc-windows-msvc', '/nologo', '/std:c++20', '/EHsc', '/MT', '/bigobj', '/DNOMINMAX', '/DWIN32=1', '-Wno-deprecated-declarations') + $nrdFlags +
    @($repairRoot, $Include, "$external\reshade", "$external\frozen\include", "$external\Detours\include", "$external\gtl\include" | ForEach-Object { '/I', $_ })
  # What the faults' programs read alike, compiled once: tests.cpp's lines before its first own header, and the one of light_bounce.hpp's headers that brings
  # most others. Not in it: the embedded shaders, light_bounce_nrd.hpp (behind tests.cpp's KeepCommonSettings). A fault in another header goes without it.
  $overPart = @($programs | Where-Object { ($_[2] -eq $bounce -or $_[5]) -and (& $programOf $_[0] $_[1]) -like 'bounce*' } | ForEach-Object { $_[0] })
  $faultLevel = '/O1'  # compiles in less time than /O2 and runs as fast; /Od runs two to four times as long
  if ($overPart.Count -gt 1) {
    $first = @(foreach ($line in [IO.File]::ReadAllLines("$PSScriptRoot\tests.cpp")) { if ($line -like '#include "*') { break }; if ($line -like '#*') { $line } })
    $part = @(New-PrecompiledPart ($first + '#include "src/games/twattila/object_motion.hpp"') "$OutDir\part" ($flags + $faultLevel))
  } else { $overPart = @() }
  foreach ($program in $programs) {
    $name, $bar, $file, $from, $to, $shader = $program[0..5]
    $overlay = @()
    if ($name -ne '') {
      $source = [IO.Path]::GetFullPath((Join-Path $repairRoot "src\games\twattila\$file"))
      $text = [IO.File]::ReadAllText($source) -replace "`r`n", "`n"
      if (($text.Length - $text.Replace($from, '').Length) -ne $from.Length) { throw "$name`: its place in $file changed" }
      $changed = Join-Path $OutDir "$name.hpp"
      if ($file.StartsWith('nrd\')) {
        # A pass beside NVIDIA's denoiser: its header as the build writes it (CMakeLists.txt).
        $folder = Join-Path $OutDir $name
        New-Item -ItemType Directory -Force -Path (Join-Path $folder 'nrd') | Out-Null
        Copy-Item -Force -Path (Join-Path $games 'light_bounce*.hlsl*') -Destination $folder
        Copy-Item -Force -Path (Join-Path $games 'nrd\*.hlsl*') -Destination (Join-Path $folder 'nrd')
        [IO.File]::WriteAllText((Join-Path $folder $file), $text.Replace($from, $to))
        & $fxc /nologo /O3 /WX /Qstrip_reflect /Qstrip_debug /T cs_5_0 /E main /I $games /I (Join-Path $Nrd 'Shaders') /I (Join-Path (Split-Path -Parent $Nrd) 'NRD\_Build\_deps\mathlib-src') /Vn "__$shader" /Fh $changed (Join-Path $folder $file) | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "$name`: fxc failed" }
        $source = Join-Path $nrdHeaders "$shader.h"
      } elseif ($shader) {
        # A shader file changed: the build its bar is about, from a copy of the Light Bounce's and the guides' shader files, into a
        # copy of that build's embedded header.
        $folder = Join-Path $OutDir $name
        New-Item -ItemType Directory -Force -Path $folder | Out-Null
        Copy-Item -Force -Path (Join-Path $repairRoot 'src\games\twattila\light_bounce*.hlsl*'), (Join-Path $repairRoot 'src\games\twattila\aa_rr_guides*.hlsl') -Destination $folder
        [IO.File]::WriteAllText((Join-Path $folder $file), $text.Replace($from, $to))
        $target = if (Test-Path -LiteralPath (Join-Path $folder "$shader.ps_5_0.hlsl")) { 'ps_5_0' } else { 'cs_5_0' }
        & $fxc /nologo /O3 /T $target /E main /I (Split-Path -Parent $source) /Fo (Join-Path $OutDir "$name.cso") (Join-Path $folder "$shader.$target.hlsl") | Out-Null
        if ($LASTEXITCODE -ne 0) { throw "$name`: fxc failed" }
        $source = Join-Path $Include "embed\$shader.h"
        $code = [IO.File]::ReadAllBytes((Join-Path $OutDir "$name.cso")) -join ', '
        [IO.File]::WriteAllText($changed, [regex]::Replace([IO.File]::ReadAllText($source), '(?s)(_base\[\] = \{).*?\};', "`${1}`n$code};"))
      } else {
        [IO.File]::WriteAllText($changed, $text.Replace($from, $to))
      }
      $map = Join-Path $OutDir "$name.yaml"
      $entry = @{ version = 0; 'case-sensitive' = 'false'; 'use-external-names' = $false
                  roots = @(@{ name = $source; type = 'file'; 'external-contents' = $changed }) }
      [IO.File]::WriteAllText($map, (ConvertTo-Json $entry -Depth 5))
      $overlay = @('-Xclang', '-ivfsoverlay', '-Xclang', $map)
    }
    $own = @(if ($name -eq '') { '/O2' } else { $faultLevel }; if ($overPart -contains $name) { $part })
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' @flags @own @overlay "$PSScriptRoot\$(if ($proxied.ContainsKey($bar)) { $proxied[$bar][1] } else { 'tests.cpp' })" "/Fo$(& $programOf $name $bar).obj" "/Fe:$(& $programOf $name $bar).exe" /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib @nrdLibraries
    if ($LASTEXITCODE -ne 0) { throw "Bounce composite test compile failed $name" }
  }
  if ($Step -eq 'build') { exit 0 }
}

$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_bounce_composite, one scene at a time (GPU)' -Kind 'shared' -SettleS 0 -NeedVramGb 2 -NeedRamGb 3
}
try {
  $missed = 0
  if ($Callers) {
    & (Join-Path $OutDir 'bounce_composite.exe') $repairRoot $Dump moving "callers=$callersFolder"
    if ($LASTEXITCODE -ne 0) { $missed++ }
  }
  foreach ($program in $programs) {
    $path = Join-Path $OutDir "$(& $programOf $program[0] $program[1]).exe"
    if ($proxied.ContainsKey($program[1])) {
      # In a folder of its own: every other program takes Windows' d3d11.dll.
      $folder = Join-Path $OutDir "reshade_run$(if ($program[1] -ne 12) { $program[1] })$($program[0])"
      New-Item -ItemType Directory -Force -Path $folder | Out-Null
      Copy-Item -Force -LiteralPath $ReShade -Destination (Join-Path $folder $proxied[$program[1]][2])
      Copy-Item -Force -LiteralPath $path -Destination $folder
      $path = Join-Path $folder (Split-Path -Leaf $path)
      Push-Location $folder
      $lines = @(& $path)
      $code = $LASTEXITCODE
      Pop-Location
    } else {
      if ($Moving) {
        foreach ($part in @(@('moving'), @('moving', 'debug'))) {
          & $path $repairRoot $Dump @part
          if ($LASTEXITCODE -ne 0) { $missed++ }
        }
        continue
      }
      $alone = @(if ($program.Count -gt 6) { 'moving'; $program[6] })
      $lines = @(& $path $repairRoot $Dump @alone)
      $code = $LASTEXITCODE
    }
    if ($program[0] -eq '') {
      $lines
      if ($code -ne 0) { throw 'Bounce composite test failed' }
      continue
    }
    $failed = @($lines | Where-Object { $_ -match '^FAIL bar (\d+)' } | ForEach-Object { [int]([regex]::Match($_, '^FAIL bar (\d+)').Groups[1].Value) } | Sort-Object -Unique)
    $caught = $code -eq 1 -and $failed -contains $program[1]
    if ($program.Count -gt 6) { $caught = $code -eq 1 -and @($lines | Where-Object { $_ -match "^FAIL bar $($program[1]): $($program[-1])[: ]" }).Count -gt 0 }
    if (-not $caught) {
      $missed++
      $lines | Select-Object -Last 3  # where it ended
    }
    '{0} {1}: bar {2} must fail; failing bars: {3} (exit {4})' -f $(if ($caught) { 'CAUGHT' } else { 'MISSED' }), $program[0], $program[1], ($failed -join ', '), $code
  }
  if ($missed -ne 0) { throw "$missed planted fault(s) not caught, or bar 24 or 25 failed" }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
exit 0  # the last planted fault ended its program with an error, as it must
