// Total War: WARHAMMER's sun light and screen-space reflection shaders (src/games/twwarhammer) on the graphics card.
// tests <repo root> <the game's shader dump folder (cso: 0x230F2241.ps_4_1.cso)>
// WARHAMMER_SHADERS_PARTS (run.ps1 -Parts): the parts to run by their numbers below, a comma list ("5", "5,29"); unset: all.
// 1. The game's own sun light shader 230F2241 (directionallight slm highdef; its bytes, read only) at one G-buffer pixel:
//    normal +x, sun from +x, lit (no cascade, no cloud), no material flags, no specular colour, AO 1. Its diffuse light per
//    unit albedo and sun colour (two albedos' difference) with g_hdr_on 1 and 0, its ambient per unit albedo and cube +x;
//    WH1's rt_sun (its wrapper) on the same lighting buffer: texel 2 the sun colour x that diffuse factor (g_hdr_on 1),
//    texel 4's w the ambient's, texel 0 the way to the sun, texels 3-8 the cube. CONTROL: the shared file's defaults
//    (Attila's switch on: float 44 is g_hdr_on here) give 0.004 and 1.44, not the game's.
// 2. The SSR resolve replacement (shaders/ssr00_0x6B80E35B.cs_5_0.hlsl) at 100% on 64 x 64 targets and at 50% on 128 x 128
//    targets whose top-left 64 x 64 hold the same texels (cb12's frame share 0.5): the same output there with the march's
//    hit at the pixel (the position from the view's uv), and the march's offset (a hit 2.1 texels away at 100%) the same
//    direction (the projected uv in the targets' share; its length in uv as the game's patched bytes keep it).
//    CONTROLS: the source without the position's share, without the projected uv's share, and cb12 unbound at 50% differ.
// 3. The paths' sky: 230F2241's diffuse ambient per unit albedo at each of the six axis normals (its bytes, sun 0), with
//    the spherical harmonics on (a 9 x 6 texture: 3 x 2 cells; inside the playable area between cells, at its far edge where
//    the next cell wraps, outside it) and off (the cube), against WH1's rt_sun's texels 3-8 with the camera at that pixel's
//    place; their w (texel 3: 0 with the harmonics and Path-Traced AO off; texel 6: 0 with the harmonics). CONTROL: rt_sun
//    with the camera one cell over differs.
// 4. The ambient patch (screen_space_shadows.hpp's Patch, then PatchAmbient with AMBIENT_AFTER_HARMONICS_Z, as the runtime;
//    run.ps1 copies both out of the tree): found in all 31 of LIGHT_BOUNCE_DRAWS and their bytes create; the 11 single-
//    sampled drawn with the harmonics on: t51 unbound the game's bits, t51 = 1 the game's with its ambient black (harmonics
//    and cube 0), t51 = 0.5 halfway. CONTROL: t51 = 1 differs from unbound.
// 5. The shared PatchAmbient against run.ps1's -Before copy: every other game's LIGHT_BOUNCE_DRAWS (their tables, their
//    dumps beside this one) patch to the same bytes (Patch first, as the runtime). CONTROL: Warhammer's 31 differ. Patch
//    with its defaults (forward and not: every game's sun and forward rows) on every PS in the 8 dumps the same bytes as
//    before. CONTROL: with `declare_position` Warhammer's forward readers 0BF2DB7F / BCB9B1D6 patch (before: not).
// 6. The rays' new casters (the build's embed/*.cso): the far trees' cards (CA6BCF19) streamed out (their world, TEXCOORD2)
//    with the camera level-free along the way to the sun, against rt_capture_far_tree with rt_sun's texel 0 that way; the
//    campaign plants (84797031, no wind, the camera below them: no lean) streamed out (TEXCOORD0), against
//    rt_capture_campaign_vegetation (world and UV) and rt_rows_campaign_vegetation's rows x the vertex. CONTROLS: the camera
//    turned 90 degrees, the camera above the plants: they differ.
// 7. Torch and Fire Shadows' point light shaders (the build's embed/0x<hash>.cso, nothing at t42 / b9: the game's light)
//    against the game's D0C67938 / 5D1695BC on a 4 x 4 G-buffer, 8 lights each. CONTROL: the other falloff differs.
// 8. Skip the Shadow Maps' forward readers (screen_space_shadows.hpp Patch with `forward`, `declare_position` and `end_site`, as
//    PatchForwardShadows(..., true, true)): both games' SHADOW_READER_SHADERS (the waters), each drawn with every resource filled
//    and the shadow's constants by name (FORWARD_CONSTANTS): t49 unbound bit-identical to the game's bytes (atlas 0 and
//    1), t49 = 1 over a lit atlas equal to the game's with every comparison failing (atlas 0). CONTROL: the atlas's value
//    changes the game's output.
// 9. Ray Reconstruction's guides (twwarhammer/aa_rr_guides: Warhammer II's file) against 230F2241's own decode of the same
//    G-buffer: 6 oblique normals (t5's two angles, gloss 0.3) lit from +x, +y and +z (sun 1, no ambient, no specular
//    colour): the game's diffuse per unit albedo over its length the guides' normal; the game's ambient per unit albedo
//    (every cube side 1) with specular colour 0.3 and 0 the guides' diffuse albedo over the albedo (1 - specular colour);
//    their roughness 1 - gloss (0.7).
//    CONTROLS: the angles read the other way, the diffuse albedo without the specular colour.
// 10. Light Through All Banners: the banners' vertex shaders (rigidtextureblend DBCC30FD, its 2 bones E7F0D71A) and the sails'
//    (E4B46D0E, 52C2D565: Light Through Banners) output SV_Position first (register 0), which sss_thin reads; Coloured Shadows' albedo_power 1: 230F2241's diffuse is linear in
//    channel 2's colour (its slope from 0.1 to 0.3 the one from 0.3 to 0.9; a squared colour makes it 3 times). CONTROL:
//    the imposter's vertex shader 381E079E (POSITION first) fails the first.
// 11. Light Through Foliage's bit (foliage_material_bit 128): the leaves' G-buffer shader 744FDFF0 (its bytes, drawn as part
//    8 draws, the camera far and its inputs' w 0: no fade) writes channel 3's alpha 128 / 255; 230F2241 lit from behind (sun
//    1 along the normal, no ambient) lets light through only with that bit. CONTROLS: the branches' 4CF47121 writes 0;
//    flags 64 (water) and 16 let none through.
// 12. Water Clarity and Caustics on the battle water 44B4A2F0 (water_effects.hpp, WH1's WATER_SHADERS row): water_clarity.cs
//    leaves every dword of a lighting_VS_PS copy but c10 (g_sea_bed_light_scatter) bit-identical and raises those to 1 /
//    clarity; the game's bytes with that c10 a metre deep equal its own half a metre deep (clarity 2; a flat surface, the
//    depth buffer's ground by name). PatchWaterCaustics (on the game's bytes and on part 8's forward patch, as the runtime
//    chains them): t51 unbound bit-identical. CONTROLS: the game's c10 a metre deep differs; t51 = 1 differs.
// 13. The units' and props' cut-outs in the rays: every SCENE_SHADERS row with a cut_out_shader (both games; the build's
//    embed/*_cut_out.cso: RT_CAPTURE_UV) streams out in TEXCOORD0's w the UV the game's vertex shader gives at TEXCOORD1 (what
//    their pixel shaders' alpha test reads: part 38), as two halves. CONTROL: the captures without the UV.
// 14. Skip the Game's Reflection Passes: under the rays' reflections (t47 bound) the resolve replacement (part 2's) writes
//    bit-identical texels whatever the march's hits (t5) and the scene's light mips (t6) hold, so their passes go with the
//    march (tools/tw/wh1/reader_census_wh1.txt: nothing else reads them); without the rays it writes what the game's own
//    6B80E35B does. CONTROLS: without the rays, ours and the game's bytes change with those inputs.
// 15. Rays' AO Alone: the game's AO target (R8_UNORM, as traced) cleared to open by ClearUnorderedAccessViewFloat gives
//    rt_ambient_combine (twattila, without RT_COMBINE_SUN_MAPPING as here) the traced visibility alone; the sun shaders
//    (CF0C5118 drawn in ATN's battles, 230F2241: their bytes, ambient cube light) read t_ssao's red only. CONTROLS: the
//    game's AO at 0.5 changes the combine; the sun's light follows t_ssao's red.
//    The rays in place of the game's AO (rt_core.hpp Settings::ambient_alone, the combine's size.z: every sun-draw game):
//    over an RGBA AO of 0.5 with other channels of its own (0.25, 0.75, 1), red the traced visibility bit for bit and the
//    other three the multiplying combine's bit for bit. CONTROL: the multiplying combine's red differs.
// 16. The battle fog (shaders/battlefog00, the build's embed/0xE684D54E.cso; the game's E684D54E drawn in 34 of ATN's 36
//    traces) over 8 x 8 pixels of varied depth, its constants by name in the game's ranges (height, distance, clear-distance
//    and forced fog all partial): Fog Strength 1 equals the game's bytes (colour and opacity); 0.5 halves the opacity and
//    keeps the colour. CONTROL: Fog Strength 0.5 differs from the game's opacity. Fog Shadows (rt_fog.hlsli): t43 1 the
//    unbound picture bit for bit; t43 0 the game's bytes with the sun colour x 0.35 (the shade the fog keeps); t44 adds the
//    torches' light to the colour alone. CONTROL: t43 0 differs from unbound. battlefog01 (the game's MSAA, 722FC32C) the same
//    way on every sample of a 4x target and depth, Fog & Sky Smoothing too. CONTROL: the first sample's depth for all differs.
// 17. The battle markers (shaders/markersbattle00-02, the build's embed/*.cso; the game's indicator BE4DA4FD and fire arc
//    BC6922CE drawn in ATN's traces, deployment E986765E in none) over 8 x 8 pixels, their constants by name (g_hdr_on 1),
//    a varied indicator texture (some texels below the alpha test), depth and distance: Unit/Building Indicator Brightness
//    1 equals the game's bytes; 0.5 in HDR halves the colour and keeps the opacity; 0.5 with Rendering Mode SDR equals the
//    game's. CONTROL: 0.5 in HDR differs from the game's colour.
// 18. Grass Height Distance (src/games/twwarhammer/grass_height.hpp's Patch, copied out of the tree by run.ps1 as grass_patch;
//    none of ATN's traces drew grass: the game's bytes from the dump): the 8 grass shaders patched (each read of grass_PS's
//    c0.x, g_inv_lod_distance, through a mul by cb8[0].x), every one created on WARP. The 3 vertex shaders streamed out for
//    64 points (their instances 30 - 40 m from the camera; every output from x), the 5 pixel shaders over 8 x 8 pixels (their
//    inputs from a vertex shader made to their input signature, world positions 30 - 117 m from the camera; every target
//    cleared to 1 first; the two MSAA ones, alpha to coverage, into 4x targets and a 4x depth buffer read sample by sample):
//    cb8 1 bit-identical to the game's with grass_PS c0.x 0.01; cb8 0.5 bit-identical to the game's with c0.x 0.005.
//    CONTROL: cb8 0.5 against the game's at 0.01 differs in each. The rays' grass captures and Object Motion's grass (the
//    build's embed/rt_capture_grass_*, motion_grass_grass_*): Grass Height Distance 2 equals 1 with c0.x 0.005; CONTROL 2
//    against 1 differs.
// 19. Ray-Traced Water Reflections (the water pass at F2CCEF86: the rays leave from the water's depth, the guides again from
//    the sun draws' channels t5-t7, which ATN's traces show are the battle water's targets 0-2): the game's 44B4A2F0 (its
//    bytes, drawn as part 12 draws it) writes at every pixel gloss 0.95, black albedo, specular colour 0.04 and channel 3's
//    flags byte 64; WH1's guides (aa_rr_guides) over those channels give water's roughness 0.03 (under rt_path's 0.75: the
//    rays reflect it), specular albedo RrSpecularAlbedo(0.02, 0.03) at this view, diffuse 0 and a unit normal. The resolve replacement (part 2's) with flags 64 under
//    the rays: the whole reflection the rays' (their light x their share + the cubes' x the rest, over flags 1's rays minus
//    the cubes: the same factor at every pixel), the march's hits and light mips unread. CONTROLS: the bed's G-buffer
//    (part 9's gloss 0.3) gives other guides; without the rays the march's inputs change the water's reflection.
// 20. Bloom (shader_injection.bloom x the tone mappers' bloom add): our t00 (D275C403) and t09 (7759B956) (the build's
//    embed/*.cso) drawn as part 8 draws, the bloom texture uniform (B-spline and bilinear taps the same there), the black
//    and white points 0 / 4: in the game's path (hdr 0) Bloom 1 with bloom 0.3 equals the game's bytes with 0.3, Bloom 0.5
//    the game's bytes with 0.15 (within the S-curve LUT's 8-bit filter step, 1e-3); in HDR Bloom 0.5 with 0.3 bit-identical
//    to Bloom 1 with 0.15. CONTROLS: the game's bytes with 0.15 differ from 0.3 past that step; HDR Bloom 1 with 0.3
//    differs from 0.15.
// 21. The campaign trees (A8BB2DB2) and the props' liquid (766D159E) in the rays: the game's bytes streamed out for 16
//    vertices of random inputs (constants 0.3), their world at TEXCOORD0, against our captures (the build's
//    embed/rt_capture_campaign_trees, rt_capture_prop_liquid: world at TEXCOORD0) and the rows version
//    (rt_rows_campaign_trees / prop_liquid: rows x the vertex, the trees' world; the liquid's without its ripple, under
//    1.4 cm in y).
//    CONTROLS: each capture against the other's game shader differs.
// 22. The campaign trees' shadow VS out of view: the game's 3888C71F with the shared GS's RT_COLOR_WORLD variant (WH1's
//    rt_outside_view_colour_world_gs.h) after it, 5 triangles of random inputs: with no main view (b0 0: every triangle
//    outside) each corner the game's TEXCOORD0 world. CONTROL: a main view holding them collapses some.
// 23. The cloth casters (none in ATN's traces): the game's sails E4B46D0E / 52C2D565, rope 7BD6E8CB and instanced rope
//    1CEFE3BB streamed out for 16 vertices of random inputs under 4 random cameras (a rotation and a move, a perspective) and
//    world matrices, against our captures (the build's embed/rt_capture_sail, _rope, _rope_rigid): their world x the draw's
//    camera (view_projection; the rigid rope's view then projection) the game's SV_Position. The shadow pass's sail
//    F91E642E and rope CF629296 with Pharaoh's RT_WORLD geometry shader after them, the rigid rope's 52D806A0 through
//    rt_capture_rope_rigid: with no main view each corner kept, the game's TEXCOORD0 (the rigid rope's: its SV_Position by the
//    shadow camera). CONTROLS: the captures without the world_matrix's row, without the ribbon, the rigid ribbon not turned
//    back from the view; a main view holding the shadow pass's corners collapses some.
// 24. The SSR raycast 021D7515 below 100% (the game's bytes, patched by view_share.hpp's Reflect / Patch as the runtime does:
//    run.ps1 copies them out as view_share_patch): a room of four planes (64 x 64 view pixels, its hierarchical depth's 6
//    mips min / max) at 100% on 64 x 64 targets and at 50% on 128 x 128 targets whose top-left 64 x 64 hold the same texels
//    (cb12 0.5, the rest 7): at every half-size pixel of the view the same march (its hit, and its length in the half-size
//    texture's uv half as long). CONTROLS: the game's bytes, the patch with cb12 unbound differ. Printed: with the rest of the
//    depth near (0.2), how many differ (the march's bounds are the texture's half size, not the view's).
// 25. Modded Auto Exposure and Exposure Meter Fix: our compute_luma_stats (shaders/autoexposure00, the build's
//    embed/0x96BCFCBB.cso) against the game's 96BCFCBB over a 3840 x 2160 scene (a gradient, fire specks, a sun past the white
//    limit; the bloom's source the game's own 512 x 512), each after the game's clear 166E783A, last frame's sum copied out of
//    the statistics before the clear as the add-on does. The game's own sum races (every thread sets the groupshared
//    statistics, no barrier before the atomics; the race loses minimums too: some texel's quantised luma at or above the true
//    one), ours has a barrier there, so each kind runs 48 times, interleaved: off (t1 unbound or bound), on without a sum at t1,
//    and on with Sensitivity 16 the game's maximum and source bit for bit and in every run the fix's minimum and sum; on with
//    Sensitivity 1 the same but the maximum, last frame's average x 2 (CONTROL: lower than the game's). Exposure Meter Fix (the
//    build's embed/autoexposure00_meter_fix.cso: ours by its own name) in all 48 runs bit for bit what the game's own bytes give
//    with their barrier copied behind the set (WithBarrier: the game's program without its race), the true minimum and the true
//    sum. The game's own bar: its 48 sums' range widened by that range on each side. CONTROLS: the fix's sum outside it; ours
//    without its barrier (recompiled here) gives more than one sum in its runs, and with Sensitivity 1 sums that are not the
//    fix's. The same for Warhammer II's A50883CE after its clear 242CA153 (its dump, the build's
//    twwarhammer2.include/embed/, its own settings buffer: twwarhammer2/shared.h).
//    R-642: the add-on's choice (twwarhammer2/modded_auto_exposure.hpp LumaStatsCode, run.ps1 copies it as luma_select)
//    is none with both rows off, so the game's own bytes run: that arm and the game's, 48 runs each (A/A), race their
//    minimum at the same rate (within 3 sigma + 2); CONTROL: ours without its barrier told apart from the game's rate.
//    R-646: Pharaoh's BAF987B3 and Troy's F9B80B32 (their dumps, the sum alone at u0), 48 runs each: ours off (Pharaoh) the
//    fix's sum in every run, the fix without its barrier within the spread of the game's 96 (its own and the add-on's off, the
//    same bytes; widened as above); the add-on's off is the game's bytes (identity: its
//    choice none with both rows off, checked above), and its 48 sums against the game's 48 pass a two-sample
//    Kolmogorov-Smirnov test at alpha 0.001 (ours + why: no cited source fits. The race's sums are heavy-tailed, so a
//    min / max bar from one arm's range fails between byte-identical programs (ae2f_: 2 of 3 GPU runs); KS compares the
//    whole distributions, needs no shape, and its false-alarm rate is the stated alpha, 1 in 1000 runs; the asymptotic
//    p-value of Numerical Recipes' probks with its small-sample correction). Ours' KS against the game's is
//    printed (Pharaoh); a wrong off arm is caught by the identity check: RENODX_TW_TEST_LUMA_OFF_OURS=1 makes the add-on's off choice ours (a
//    wrong LumaStatsCode, fed into that check and into the KS arm) and part 25 FAILs on the identity check.
//    The fix one sum in every run, the game's with the barrier bit for bit. CONTROLS: the fix outside the game's bar; without
//    its barrier more than one sum, never the fix's. All of it with a last average (c1.x) of 0.3 too (the centring path
//    Pharaoh's real frames take), and there the fix with Modded Auto Exposure kept on in SDR (HDR 0, the row greyed out) the
//    fix's own sum; CONTROL: in HDR the fix's sum capped (another).
//    The add-on's off arm is the game's bytes by construction (LumaStatsCode none), so its A/A against the game's is a noise
//    floor: it fails only if LumaStatsCode changes. That the add-on binds the game's own object with both rows off (the hash
//    has no `.code`, so mods::shader has no replacement for it) comes from reading mods::shader and ReShade.log, not from here.
// 26. GT-VBAO leaves the game's sweep 0C83DB37 and collect 38F6D9B6 out (reader_census_wh1.txt: sweep -> A, collect A -> B,
//    blur_x E3DA9A8D (A, from depth t0 and B at t1), blur_y 4C1918DA (B, from depth t0 and A at t1); the sun reads B): on
//    64 x 48 R8 targets (the traced format), ours in blur_x's place (the build's embed/ao_bitmask_blur.cso, as
//    DispatchInstead binds it) writes every texel of A the same whatever A and B held (it declares no t1), and the game's
//    blur_y writes every texel of B the same whatever B held (its u0 only stored): so nothing reads the sweep's or the
//    collect's output then. CONTROLS: the game's blur_x changes with B (the collect's output has that one reader); blur_y
//    over one group less leaves B's old texels.
// 27. Warhammer II's Skip the Game's Reflection Passes (src/games/twwarhammer2/shaders/ssr00_0x7E1CDD0A, its resolve
//    replacement, on 64 x 64 targets laid out as in ATN's traces: t4-t6 G-buffer, t7 the march's hits, t8 the lit scene's mips):
//    under the rays' reflections (t47 bound) bit-identical texels whatever the hits (t7) and the light mips 1-6 (t8) hold, so
//    the hierarchical depth FD885574 / 73BA2BE9 and both mip chains' downscale and blurs (9733C5E0 / 7C650AD9 / BFD99540)
//    go with the march; t8's mip 0 alpha (the lit scene's sun shadow, written by the preconvolve copy 07966BBA) is still read,
//    so the copy stays. CONTROLS: without the rays the hits and mips change the output; under the rays mip 0's alpha does.
// 28. Warhammer II's one occlusion a reflection (the same resolve, as Attila's 6c6c7559): the final reflection (the scene's
//    share with the game's AO taken off, plus the resolve's output) under Ray-Traced Specular Occlusion (t46 0.5) the same at
//    AO 0.5 and 1 with the march's light (confidence 1), and with the cubes' light alone (confidence 0) the environment x t46,
//    no AO. CONTROLS: without t46 the game's AO changes it; the resolve as it was (the cubes' light x AO x t46) changes with
//    the AO.
// 29. Rays Replace Shadow Maps on the sun draws that read the sun's atlas (each addon.cpp's lists, the game's bytes patched
//    as the runtime: screen_space_shadows' Patch, then PatchAmbient with the row's ambient sites), drawn as part 8 draws
//    (FORWARD_CONSTANTS: cascade 0; the scene the first fill, sun, glint and height where the atlas's value reaches the
//    game's output; the MSAA builds need it there, with their G-buffer unbound only Warhammer II's do, and under the game's
//    MSAA no upscaler and so no rays run). The far-plane route (atlas_far_plane.hpp: t1 a 1 x 1 R32 of 1, the far plane):
//    Warhammer's ATLAS_GATHER_SUN_SHADERS (6 gather 5.0 builds, the game's comparison sampler) and both games'
//    ATLAS_SAMPLED_SUN_SHADERS (12 software / hardware pcf + 6 gather 4.1 builds each, our point CLAMP sampler at s1): t49 0
//    bit-identical to the game's bytes over a lit atlas (4 x 4 of 1); t49 1 to the game's over a shadowing atlas (0: every
//    comparison and read failing): the rays' shadow alone. Warhammer II's ATLAS_SUN_SHADERS (twattila/sun_replace_maps.hpp:
//    an ALWAYS point comparison sampler at s1): t49 0 bit-identical to the game's bytes with every comparison lit (ALWAYS);
//    t49 1 to the game's with every one failing (NEVER); t49 0.5 to its patch over an empty atlas (FLT_MAX, the game's sampler): Replace = the multiply over a
//    map that shades nothing. CONTROL (both): today's multiply with the game's shadowing atlas under t49 0 differs from the
//    lit reference (the map's shadow is what Replace takes away).
// 30. Warhammer's one occlusion a reflection (shaders/ssr00_0x6B80E35B, part 2's resolve; the sun draws' AO at t45 / s5, as
//    the add-on binds it): K = the cubes' light the sun draws add (a water pixel, no march: the whole cube term, nothing
//    bound), their AO factor f(a) = lerp(1, a, 1 - gloss) (the 31 sun shaders' standard rows: tools/tw/tw1_1116). The final
//    reflection K x f(a) + the output: under Ray-Traced Specular Occlusion (t46 0.5) the march's light alone (the game's
//    output + K) at AO 0, 0.5 and 1, and the cubes' light alone K x t46 (confidence 0); under the rays' reflections (t47,
//    with and without t46) the rays' light x 0.8 + K x f(a) x 0.2 (their light no AO, the cubes' the game's). Without t46
//    and the rays, t45 bound changes nothing (bit for bit). CONTROLS: the resolve as it was (AO + t46 - 1) changes with the
//    AO under t46; under the rays it differs from the expected.
// 31. Warhammer II's SSAO readers (the collect's output, tools/tw/tw1_1116/tw1_reader_census_wh2.txt: the sun draws' t_ssao and
//    the SSR resolve's t1) read its red alone: every single-sampled row of its LIGHT_BOUNCE_DRAWS with a t_ssao (its bytes,
//    part 15's ambient cube light) and the resolve replacement (part 27's) give the same bits with t_ssao's other channels 0
//    and 1, so the rays' combine in its place (part 15: red the traced visibility) leaves the game's passes unread.
//    CONTROLS: their output follows the red.
// 32. Path-Traced Reflection Occlusion's strength (cb13's reflection_occlusion; the resolves of parts 30 and 28): at 1 both
//    resolves bit-identical to their build before the row (t46, t45 / the game's AO, the rays, water: the SO row's own); at 0
//    with t46 bound Warhammer's cubes' light the game's AO alone (K x f(a)), Warhammer II's output bit-identical to t46
//    unbound; at 0.5 Warhammer's cubes' light K x (0.5 f(a) + 0.5 t46), its water K x (0.5 + 0.5 t46), its march's light
//    still alone; Warhammer II's output the mean of 0 and 1 (it is linear in the strength). CONTROLS: 0.5 differs from 1.
// 33. Ray Reconstruction's specular albedo with its Fresnel (both games' aa_rr_guides, as Attila's: twattila/rr_specular.hlsli
//    at this view): RunGuides' camera (b0: inverse view-projection identity, the camera at z 3, texel (1, 1) of 4 x 4), 6
//    normals x gloss 0.3 / 0.8 x specular colour 0.04 / 0.3 against RrSpecularAlbedo itself at the worked-out NdotV and the
//    linear roughness (Warhammer: the lobe's; Warhammer II: 1 - gloss, its sun's own, whatever Squared Lobe says; a
//    reference compute shader including the same file), Squared Lobe on and off; water (flags 64)
//    F0 0.02 at roughness 0.03, and at 0.06 with Softer Water Reflections; diffuse albedo, normals and roughness bit-identical to
//    the guides with the bare specular colour. The sky (channels 1 and 3 zero, a colour in channel 2): diffuse 0.5, the rest 0;
//    a gloss of 0.97 roughness 0 / 0.03. CONTROLS: the Fresnel's specular differs from the bare colour; the other game's
//    roughness is over 0.05 off without Squared Lobe.
//    The traced lobe (R-2709, R-2977): at 15 glosses from 0.25 to 0.95 the guide squared (at least 0.0016) is ReflectAlphaOf's alpha
//    with Squared Lobe, within 1 / 255; Softer Water's roughness keeps the helper's filter radius of 1 with it (rt_reflect_filter:
//    round(saturate(sqrt(alpha) x 3) x 2)). Source: Warhammer, Warhammer II, Divinity 2, Expeditions and Tales set Squared Lobe
//    between their last SettingsOf and their Update. CONTROLS: the default lobe over 0.05 off in linear roughness from 0.3 to 0.8;
//    alpha = roughness; a guide of alpha; 0.06 on the water; the line taken out of each game alone.
// 34. The SSR resolves the add-ons ship (the build's embed/0x6B80E35B.cso, twwarhammer2.include's 0x7E1CDD0A.cso)
//    against the game's bytes on the GPU (tw_test::Adapter) at 3840 x 2160, the add-on's features off (t45-t47
//    unbound, cb13 0): parts 2's and 27's inputs, WH1 5 runs (radiance, the march's distance and confidence, water),
//    WH2 6 (the game's AO below 1, the march's hits and mips, confidence, water); every texel's rgb bit for bit the
//    game's (tw_test::MatchVariant: the variant of the game's it matches, R-650). Part 32's WH2 strength 0 under t46
//    (0.25) bit-identical to t46 unbound, here on the GPU. CONTROLS: the game's own with its radiance / AO 0.01 apart
//    differ in more than half the texels; WH2's source with R-637's bare (rt_occluded - rt_environment), compiled here,
//    is off the game's at AO 0.61 and its strength 0 off its t46 unbound on the GPU, each 10 times past every variant
//    gap seen (R-650's rule).
// 35. Warhammer II's legacy fog and DoF circle of confusion (R-638: no precise; twwarhammer2.include's 341FEC53,
//    54C4DC42, C337D8E3, 91B4F89A) against the game's bytes on the GPU at 3840 x 2160, par_w2 ps_compare's rows (gr1_):
//    6 runs each of random inputs by the game's reflection (cbuffers in [0.05, 2], textures in [0, 4], 54C4DC42's
//    per-sample depth a one-sample Texture2DMS), the settings at the game's look (Fog Strength 1, Fog & Sky Smoothing
//    off, Depth of Field 1); every value bit for bit the game's (tw_test::MatchVariant). CONTROLS (ours only, run 0):
//    Fog Strength 0.5 and Fog & Sky Smoothing 2 (the fogs), Depth of Field 0.5 (the CoCs) each change over 1 in 1000
//    of the values, every variant gap seen 10 times below that floor.
// 36. Torch and Fire Shadows below 100% (the build's embed: Warhammer's D0C67938 and 5D1695BC, Warhammer II's D96A8DC3, 9DD90B27,
//    F550D451 and 0764179D, both games' skin builds and Warhammer's spot lights, nothing at t42 / b9), 8 lights each at gamma 1
//    and 2.2, the spot lights with and without their light shaft: at 100% the game's bytes on a 4 x 4 G-buffer (within 1e-4); the
//    same view in the corner of 8 x 8 targets with cb12 0.5 our 100% picture bit for bit, and in 6 x 6 targets with cb12 2 / 3 our 100% picture bit for bit at that uv (the last column's
//    and row's one rounding step of 2^-24 off, named). CONTROL: 8 x 8 with cb12 unbound (as it was) differs.
// 37. The ground in the rays (the build's embed: Warhammer's 4 rt_capture_terrain_custom*, Warhammer II's 2) from 256 random
//    vertices: at any camera the lower of the two heights the game's own bytes draw it at, the camera over it (no push) and 1 km
//    off (9 cm away from height 0), x and z the game's. CONTROL: the game's far ground above height 0 is 9 cm over it.
// 38. Every CUT_OUT_MASKS row of both games: the game's pixel shader, TEXCOORD1 the view's uv, discards exactly the pixels where
//    the row's texture has an alpha below 0.5 (0.1, 0.55, 0.45, 0.9). CONTROL: that pattern in every other texture cuts nothing.
// 39. The sun builds without a shadow (LIGHT_BOUNCE_DRAWS rows with `shadowless`: the game's Shadows Off): Patch gives code with the
//    flag, PatchAmbient after it as the runtime; the single-sampled drawn: t49 unbound and 0 the game's bits, t49 0.25 and 1 the
//    game's with its sun_colour x (1 - t49) (1e-5), the reflected environment off (Warhammer II's level reads the sun's colour);
//    on: under t49 1 the reflected environment as without a shadow. CONTROLS: without the flag (as it was) Patch gives nothing;
//    Warhammer II without its rows' `shadowless_reads` darkens the reflected environment.
// 40. Warhammer II's fog in-scattering at low fog quality (4E9E0C40) and with PCF or software shadows (16B7CF38), the build's embed, 256 x 144
//    pixels of random constants and textures: nothing at t43 the game's bytes; t43 1 the same bits, Fog Strength 2 (b8) twice the light;
//    t43 0.5 half the light where the camera ray's march lies between the clear distance and 400 m, the whole light at pixels nearer than
//    the clear distance and where the march starts past 400 m; t44's torch light added. CONTROL: the game's bytes take no t43.
// 41. Torch and Fire Shadows' tables (read from the add-ons' source: Rome II's 42 point light builds, Warhammer's 32 and Warhammer II's
//    24 point and spot light builds): each build's own bytes, the game's torch shadow map open, against its plain build's (1e-4) and
//    against the shader of ours that draws it (1e-4; Rome II as tools/tw/rome2/lights_r3: 5e-3 or 1e-6); the map closed darkens the
//    builds listed with a map and no other; under the rays' mask (t42, b9) ours is black, or its own bits, or its own bits for a light
//    0.3 m away (a spot light's shaft stays); the falloff the table says, from the light at three reaches; and the instances' semantics
//    rt_scene reads, against the game's vertex shaders. WARHAMMER_SHADERS_LIGHT_ROOT: another tree for the tables and our light shaders
//    (planted faults).
// 42. Rain and snow cast no smoke shadow (both games' rt_particle_quads, the built headers): five quads, each with its own slice of a
//    diffuse array (64 x 64, and 1024 x 1024 as the games') whose 4 x 4 mip has the games' own alphas: Warhammer II's glow_cells_A, dust, *_campaign_misc,
//    Warhammer I's glow_cells_A, bubble_variants (the nearest other picture). The emitters name the slices from the last to the
//    first. The sheets' records have opacity 0, dust's and the bubbles' the picture's own (0.2159); every record keeps its centre
//    and size. CONTROLS (the source with one planted fault each): the bar at 0, the mip one too small, the emitter's number read
//    as its slice, the 64 x 64 array's mip number for every size.
#include <windows.h>
#include <d3d11.h>
#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <bit>
#include <cfloat>
#include <tuple>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <random>
#include <regex>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <vector>

#include "../tw_device.hpp"
#include "ambient_patch.h"
// The add-on's settings buffer (b13) as the shaders read it; Warhammer II's and Pharaoh's (part 25) in wh2 and pharaoh.
#include "../../src/games/twwarhammer/shared.h"
#undef SRC_TEMPLATE_SHARED_H_
namespace wh2 {
#include "../../src/games/twwarhammer2/shared.h"
}  // namespace wh2
#undef SRC_TEMPLATE_SHARED_H_
namespace pharaoh {
#include "../../src/games/twpharaohdynasties/shared.h"
}  // namespace pharaoh
#include "../../src/games/twwarhammer/rt_outside_view_colour_world_gs.h"
#include "../../src/games/twpharaohdynasties/rt_outside_view_world_gs.h"
namespace quads_wh1 {
#include "../../src/games/twwarhammer/rt_particle_quads_gs.h"
}  // namespace quads_wh1
namespace quads_wh2 {
#include "../../src/games/twwarhammer2/rt_particle_quads_gs.h"
}  // namespace quads_wh2

using Microsoft::WRL::ComPtr;

static ComPtr<ID3D11Device> device;
static ComPtr<ID3D11DeviceContext> context;
// Parts 34 / 35's; every other part on `device`.
static ComPtr<ID3D11Device> gpu_device;
static ComPtr<ID3D11DeviceContext> gpu_context;
static int failures = 0;

#define CHECK(x, ...)                                         \
  do {                                                        \
    if (!(x)) {                                               \
      std::printf("FAIL line %d: %s: ", __LINE__, #x);        \
      std::printf(__VA_ARGS__);                               \
      std::printf("\n");                                      \
      ++failures;                                             \
    }                                                         \
  } while (false)

using Float4 = std::array<float, 4>;

static std::string ReadText(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    std::printf("cannot read %s\n", path.c_str());
    std::exit(2);
  }
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

// Includes relative to the file that includes them (D3DCompile's standard handler takes nested ones relative to the source's
// folder: shaders/'s "../shared.h" then could not find shared.h's "../../shaders/renodx.hlsl").
class IncluderRelative final : public ID3DInclude {
 public:
  explicit IncluderRelative(const std::string& name) : root_(std::filesystem::path(name).parent_path()) {}

  HRESULT STDMETHODCALLTYPE Open(D3D_INCLUDE_TYPE, LPCSTR file, LPCVOID parent, LPCVOID* data, UINT* bytes) override {
    const auto folder = folders_.find(parent);
    const auto full = ((folder != folders_.end()) ? folder->second : root_) / file;
    std::ifstream stream(full, std::ios::binary);
    if (!stream) return E_FAIL;
    auto* text = new std::string(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    folders_[text->data()] = full.parent_path();
    texts_[text->data()] = text;
    *data = text->data();
    *bytes = static_cast<UINT>(text->size());
    return S_OK;
  }

  HRESULT STDMETHODCALLTYPE Close(LPCVOID data) override {
    delete texts_[data];
    texts_.erase(data);
    folders_.erase(data);
    return S_OK;
  }

 private:
  std::filesystem::path root_;
  std::map<LPCVOID, std::filesystem::path> folders_;
  std::map<LPCVOID, std::string*> texts_;
};

static ComPtr<ID3DBlob> CompileText(const std::string& source, const std::string& name, const char* entry, const char* target,
                                    const D3D_SHADER_MACRO* macros = nullptr) {
  ComPtr<ID3DBlob> code;
  ComPtr<ID3DBlob> errors;
  IncluderRelative includes(name);
  if (FAILED(D3DCompile(source.data(), source.size(), name.c_str(), macros, &includes, entry, target,
                        D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(), errors.GetAddressOf()))) {
    std::printf("compile failed (%s): %s\n", name.c_str(), errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
    std::exit(2);
  }
  return code;
}

static ComPtr<ID3D11ComputeShader> ComputeShader(const std::string& source, const std::string& name, const D3D_SHADER_MACRO* macros = nullptr) {
  const auto code = CompileText(source, name, "main", "cs_5_0", macros);
  ComPtr<ID3D11ComputeShader> shader;
  device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader.GetAddressOf());
  return shader;
}

// The source with `from` replaced by `to` (once; it must be there).
static std::string Without(std::string source, const std::string& from, const std::string& to) {
  const auto at = source.find(from);
  if (at == std::string::npos) {
    std::printf("control text not found: %s\n", from.c_str());
    std::exit(2);
  }
  return source.replace(at, from.size(), to);
}

static ComPtr<ID3D11Buffer> Constants(const void* data, UINT bytes) {
  const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
  const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
  ComPtr<ID3D11Buffer> buffer;
  device->CreateBuffer(&desc, &initial, buffer.GetAddressOf());
  return buffer;
}

static ComPtr<ID3D11Texture2D> Texture(UINT width, UINT height, const void* data, UINT bind, UINT array_size = 1, UINT misc = 0) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = 1, .ArraySize = array_size, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind, .MiscFlags = misc};
  std::vector<D3D11_SUBRESOURCE_DATA> initial(array_size);
  for (UINT slice = 0; slice < array_size; ++slice) {
    initial[slice] = {.pSysMem = static_cast<const uint8_t*>(data) + (static_cast<size_t>(slice) * width * height * 16), .SysMemPitch = width * 16};
  }
  ComPtr<ID3D11Texture2D> texture;
  device->CreateTexture2D(&desc, (data != nullptr) ? initial.data() : nullptr, texture.GetAddressOf());
  return texture;
}

static ComPtr<ID3D11ShaderResourceView> View(UINT width, UINT height, const std::vector<Float4>& texels) {
  ComPtr<ID3D11ShaderResourceView> view;
  device->CreateShaderResourceView(Texture(width, height, texels.data(), D3D11_BIND_SHADER_RESOURCE).Get(), nullptr, view.GetAddressOf());
  return view;
}

static std::vector<Float4> Read(ID3D11Texture2D* texture) {
  D3D11_TEXTURE2D_DESC desc = {};
  texture->GetDesc(&desc);
  desc.Usage = D3D11_USAGE_STAGING;
  desc.BindFlags = 0;
  desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  ComPtr<ID3D11Texture2D> staging;
  device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf());
  context->CopyResource(staging.Get(), texture);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
  std::vector<Float4> texels(static_cast<size_t>(desc.Width) * desc.Height);
  for (UINT row = 0; row < desc.Height; ++row) {
    std::memcpy(texels.data() + (static_cast<size_t>(row) * desc.Width), static_cast<const uint8_t*>(mapped.pData) + (static_cast<size_t>(row) * mapped.RowPitch),
                static_cast<size_t>(desc.Width) * 16);
  }
  context->Unmap(staging.Get(), 0);
  return texels;
}

static bool Near(float a, float b, float relative) {
  return std::fabs(a - b) <= (relative * std::max(std::fabs(a), std::fabs(b))) + 1e-30f;
}

// The game's sun shader's lighting_VS_PS (18 registers): sun_direction c0.yzw, sun_colour c1, the ambient cube c2-c7 (+x, -x,
// +y, -y, +z, -z), g_hdr_on c11.x, g_use_spherical_harmonics c11.z (0: the cube), the cloud uv's scale c12.w.
struct Lighting {
  std::array<float, 72> c = {};
};

static Lighting SunLighting(const Float4& sun_colour, const Float4& cube_x, float hdr_on) {
  Lighting lighting;
  auto& c = lighting.c;
  c[1] = -1.f;  // the sun shines along -x: the way to it +x
  std::copy_n(sun_colour.begin(), 3, c.begin() + 4);
  std::copy_n(cube_x.begin(), 3, c.begin() + 8);
  for (size_t side = 1; side < 6; ++side) c[8 + (side * 4)] = 0.01f * static_cast<float>(side);  // the other sides, faced away
  c[44] = hdr_on;
  c[51] = 1.f;
  return lighting;
}

// One G-buffer pixel for a game's sun shader: (1, 1) of 4 x 4, its world place (-0.25, 0.25, depth) (the camera's inverse
// view-projection identity); normal from t5's two angles, the albedo, AO 1; the harmonics texture; t51 (-1: unbound).
// Everything else unbound (0: no specular colour, no material flags, no cloud, no cascade, no environment).
struct SunScene {
  Lighting lighting;
  float albedo = 0.5f;
  std::array<float, 2> normal = {0.5f, 0.5f};
  float gloss = 0.f;
  float specular = 0.f;  // channel 3's specular colour
  float flags = 0.f;     // channel 3's alpha byte (the material's flags)
  float depth = 0.5f;
  UINT harmonics_width = 0;
  UINT harmonics_height = 0;
  std::vector<Float4> harmonics = {};
  float ambient_off = -1.f;
  Float4 ao = {1.f, 1.f, 1.f, 1.f};  // t_ssao
};

static ComPtr<ID3D11VertexShader> full_screen;
static ComPtr<ID3D11VertexShader> gpu_full_screen;  // the same on gpu_device (part 35)

// The shader's bytes drawn over the scene, its resources bound by their names in its reflection.
static Float4 DrawGame(std::span<const uint8_t> code, const SunScene& scene) {
  ComPtr<ID3D11PixelShader> shader;
  if (FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, shader.GetAddressOf()))) return {NAN, NAN, NAN, NAN};
  ComPtr<ID3D11ShaderReflection> reflection;
  D3DReflect(code.data(), code.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(reflection.GetAddressOf()));
  std::array<float, 40 * 4> camera = {};
  camera[12 * 4 + 2] = 1.f;  // the view depth: z
  for (size_t row = 0; row < 4; ++row) camera[(21 + row) * 4 + row] = 1.f;  // inverse view-projection: identity
  camera[0 * 4 + 2] = -10.f;                                               // the camera behind
  for (const size_t reg : {27u, 29u}) {
    camera[reg * 4 + 0] = 4.f;
    camera[reg * 4 + 1] = 4.f;
    camera[reg * 4 + 2] = 0.25f;
    camera[reg * 4 + 3] = 0.25f;
  }
  const std::array<float, 4> colorimetry = {0.f, 1.f, 0.f, 0.f};
  std::vector<ComPtr<ID3D11Buffer>> buffers;
  std::vector<ComPtr<ID3D11ShaderResourceView>> views;
  D3D11_SHADER_DESC desc = {};
  reflection->GetDesc(&desc);
  for (UINT index = 0; index < desc.BoundResources; ++index) {
    D3D11_SHADER_INPUT_BIND_DESC bind = {};
    reflection->GetResourceBindingDesc(index, &bind);
    const std::string name = bind.Name;
    if (bind.Type == D3D_SIT_CBUFFER) {
      D3D11_SHADER_BUFFER_DESC buffer_desc = {};
      reflection->GetConstantBufferByName(bind.Name)->GetDesc(&buffer_desc);
      std::vector<uint8_t> data((buffer_desc.Size + 15) & ~15u);
      const auto fill = [&](const void* source, size_t bytes) { std::memcpy(data.data(), source, std::min(bytes, data.size())); };
      if (name == "camera") fill(camera.data(), sizeof(camera));
      if (name == "colorimetry_VS_PS") fill(colorimetry.data(), sizeof(colorimetry));
      if (name == "lighting_VS_PS") fill(scene.lighting.c.data(), sizeof(scene.lighting.c));
      buffers.push_back(Constants(data.data(), static_cast<UINT>(data.size())));
      context->PSSetConstantBuffers(bind.BindPoint, 1, buffers.back().GetAddressOf());
    } else if (bind.Type == D3D_SIT_TEXTURE) {
      if (name == "t_ssao") views.push_back(View(1, 1, {scene.ao}));
      else if (name == "gbuffer_channel_1_texture") views.push_back(View(4, 4, std::vector<Float4>(16, Float4{scene.normal[0], scene.normal[1], scene.gloss, 0.f})));
      else if (name == "gbuffer_channel_2_texture") views.push_back(View(4, 4, std::vector<Float4>(16, Float4{scene.albedo, scene.albedo, scene.albedo, 0.f})));
      else if (name == "gbuffer_channel_3_texture") views.push_back(View(4, 4, std::vector<Float4>(16, Float4{scene.specular, scene.specular, scene.specular, scene.flags / 255.f})));
      else if (name == "gbuffer_channel_4_texture") views.push_back(View(4, 4, std::vector<Float4>(16, Float4{scene.depth, 0.f, 0.f, 0.f})));
      else if (name == "t_world_spherical_harmonics" && !scene.harmonics.empty()) views.push_back(View(scene.harmonics_width, scene.harmonics_height, scene.harmonics));
      else continue;
      context->PSSetShaderResources(bind.BindPoint, 1, views.back().GetAddressOf());
    }
  }
  if (scene.ambient_off >= 0.f) {
    views.push_back(View(1, 1, {Float4{scene.ambient_off, scene.ambient_off, scene.ambient_off, scene.ambient_off}}));
    context->PSSetShaderResources(ambient_patch::AMBIENT_SLOT, 1, views.back().GetAddressOf());
  }
  const auto target = Texture(4, 4, nullptr, D3D11_BIND_RENDER_TARGET);
  ComPtr<ID3D11RenderTargetView> rtv;
  device->CreateRenderTargetView(target.Get(), nullptr, rtv.GetAddressOf());
  context->VSSetShader(full_screen.Get(), nullptr, 0);
  context->PSSetShader(shader.Get(), nullptr, 0);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  const D3D11_VIEWPORT viewport = {.Width = 4.f, .Height = 4.f, .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);
  context->Draw(3, 0);
  context->ClearState();
  return Read(target.Get())[5];
}

static std::vector<uint8_t> GameBytes(const std::string& dump, uint32_t hash) {
  for (const char* profile : {"ps_4_0", "ps_4_1", "ps_5_0", "vs_4_0", "vs_4_1", "vs_5_0", "cs_5_0"}) {
    char name[64];
    std::snprintf(name, sizeof(name), "/0x%08X.%s.cso", hash, profile);
    std::ifstream file(dump + name, std::ios::binary);
    if (file) return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
  }
  return {};
}

// The albedo's share of the output (two albedos' difference over it).
static Float4 PerAlbedo(std::span<const uint8_t> code, SunScene scene) {
  constexpr float ALBEDO_A = 0.2f;
  constexpr float ALBEDO_B = 0.6f;
  scene.albedo = ALBEDO_A;
  const auto a = DrawGame(code, scene);
  scene.albedo = ALBEDO_B;
  const auto b = DrawGame(code, scene);
  Float4 share = {};
  for (size_t channel = 0; channel < 4; ++channel) share[channel] = (b[channel] - a[channel]) / (ALBEDO_B - ALBEDO_A);
  return share;
}

// rt_sun's nine texels from a lighting buffer (rt_scene.hpp's binds: b1 the offsets, b2 the sun draw's camera, t0 its
// harmonics; `camera` the camera's place, `path_ambient` rt_sun.z).
static std::array<Float4, 9> RunSun(ID3D11ComputeShader* shader, const Lighting& lighting, const SunScene* harmonics = nullptr,
                                    const Float4& camera = {}, bool path_ambient = true) {
  // rt_scene.hpp's offsets: sun_direction 1, the ambient cube 8, the sun colour 4 (InstallSunDraws(LIGHT_BOUNCE_DRAWS, 8, 4)).
  const std::array<uint32_t, 8> offsets = {1, 8, path_ambient ? 1u : 0u, 0, 4, 0, 0, 0};
  const std::vector<Float4> initial(9, Float4{7.f, 7.f, 7.f, 7.f});
  const auto texture = Texture(9, 1, initial.data(), D3D11_BIND_UNORDERED_ACCESS);
  ComPtr<ID3D11UnorderedAccessView> uav;
  device->CreateUnorderedAccessView(texture.Get(), nullptr, uav.GetAddressOf());
  const std::array<ID3D11Buffer*, 3> buffers = {Constants(lighting.c.data(), sizeof(lighting.c)).Detach(), Constants(offsets.data(), 32).Detach(),
                                                Constants(camera.data(), 16).Detach()};
  ComPtr<ID3D11ShaderResourceView> view;
  if (harmonics != nullptr && !harmonics->harmonics.empty()) view = View(harmonics->harmonics_width, harmonics->harmonics_height, harmonics->harmonics);
  context->CSSetShader(shader, nullptr, 0);
  context->CSSetConstantBuffers(0, 3, buffers.data());
  context->CSSetShaderResources(0, 1, view.GetAddressOf());
  context->CSSetUnorderedAccessViews(0, 1, uav.GetAddressOf(), nullptr);
  context->Dispatch(1, 1, 1);
  context->ClearState();
  for (auto* buffer : buffers) buffer->Release();
  std::array<Float4, 9> texels = {};
  std::memcpy(texels.data(), Read(texture.Get()).data(), sizeof(texels));
  return texels;
}

static void TestSun(const std::string& games, const std::string& dump) {
  const auto bytes = GameBytes(dump, 0x230F2241);
  CHECK(!bytes.empty(), "the game's 230F2241");
  const std::string wrapper = games + "/twwarhammer/rt_sun.cs_5_0.hlsl";
  const auto sun = ComputeShader(ReadText(wrapper), wrapper);
  const std::string shared = games + "/twattila/rt_sun.cs_5_0.hlsl";
  const auto shared_defaults = ComputeShader(ReadText(shared), shared);
  const Float4 sun_colour = {84112.55f, 71577.57f, 49356.4f, 0.f};
  const Float4 cube_x = {0.4870255f, 0.5041848f, 0.5121719f, 0.f};
  std::array<float, 2> diffuse = {};
  for (const float hdr_on : {1.f, 0.f}) {
    const auto sun_share = PerAlbedo(bytes, {.lighting = SunLighting(sun_colour, {}, hdr_on)});
    const auto sky_share = PerAlbedo(bytes, {.lighting = SunLighting({}, cube_x, hdr_on)});
    std::array<float, 3> sun_factor = {};
    std::array<float, 3> sky_factor = {};
    for (size_t channel = 0; channel < 3; ++channel) {
      sun_factor[channel] = sun_share[channel] / sun_colour[channel];
      sky_factor[channel] = sky_share[channel] / cube_x[channel];
      CHECK(std::isfinite(sun_factor[channel]) && std::isfinite(sky_factor[channel]), "g_hdr_on %g: not finite", hdr_on);
    }
    const float expected = (hdr_on > 0.f) ? 0.0031831f : 0.318310f;
    for (size_t channel = 0; channel < 3; ++channel) {
      CHECK(Near(sun_factor[channel], expected, 1e-4f), "g_hdr_on %g: the game's sun %zu x %.8g (%.8g)", hdr_on, channel, sun_factor[channel], expected);
      CHECK(Near(sky_factor[channel], 1.f, 1e-4f), "g_hdr_on %g: the game's ambient %zu x %.8g", hdr_on, channel, sky_factor[channel]);
    }
    diffuse[(hdr_on > 0.f) ? 0 : 1] = sun_factor[0];
    std::printf("230F2241 g_hdr_on %g: diffuse x %.8g %.8g %.8g of the sun colour, ambient x %.6g %.6g %.6g of the cube\n", hdr_on, sun_factor[0],
                sun_factor[1], sun_factor[2], sky_factor[0], sky_factor[1], sky_factor[2]);
  }
  Lighting lighting = SunLighting(sun_colour, cube_x, 1.f);
  const auto texels = RunSun(sun.Get(), lighting);
  for (size_t channel = 0; channel < 3; ++channel) {
    CHECK(Near(texels[2][channel], sun_colour[channel] * diffuse[0], 1e-4f), "rt_sun sun %zu %.8g vs the game's %.8g", channel, texels[2][channel],
          sun_colour[channel] * diffuse[0]);
    CHECK(texels[3][channel] == cube_x[channel], "rt_sun cube +x %zu %g", channel, texels[3][channel]);
    for (size_t side = 1; side < 6; ++side) {
      CHECK(texels[3 + side][channel] == lighting.c[8 + (side * 4) + channel], "rt_sun cube %zu.%zu %g", side, channel, texels[3 + side][channel]);
    }
  }
  CHECK(texels[0][0] == 1.f && texels[0][1] == 0.f && texels[0][2] == 0.f && texels[0][3] == 1.f, "rt_sun the way to the sun %g %g %g", texels[0][0],
        texels[0][1], texels[0][2]);
  CHECK(texels[2][3] == 1.f && texels[4][3] == 1.f && texels[1][0] == 7.f, "rt_sun w %g, sky w %g, texel 1 %g", texels[2][3], texels[4][3], texels[1][0]);
  const auto defaults = RunSun(shared_defaults.Get(), lighting);
  CHECK(!Near(defaults[2][0], texels[2][0], 0.05f), "CONTROL the shared defaults' sun %.8g matched", defaults[2][0]);
  CHECK(!Near(defaults[4][3], texels[4][3], 0.05f), "CONTROL the shared defaults' sky w %g matched", defaults[4][3]);
  std::printf("rt_sun: sun %.6g %.6g %.6g (x %.8g), sky w %g; the shared defaults: sun x %.6g, sky w %g\n", texels[2][0], texels[2][1], texels[2][2],
              texels[2][0] / sun_colour[0], texels[4][3], defaults[2][0] / sun_colour[0], defaults[4][3]);
}

// t5's angles for the six axis normals (+x, -x, +y, -y, +z, -z): theta = x pi - pi / 2, phi = y 2 pi - pi.
constexpr std::array<std::array<float, 2>, 6> AXIS_NORMALS = {{{0.5f, 0.5f}, {0.5f, 1.f}, {1.f, 0.5f}, {0.f, 0.5f}, {0.5f, 0.75f}, {0.5f, 0.25f}}};

// A harmonics texture of 3 x 2 cells: term 0 0.5 to 1.5, the others -0.15 to 0.15 (every side's sum above 0).
static std::vector<Float4> Harmonics() {
  std::vector<Float4> texels(9 * 6);
  uint32_t state = 12345u;
  const auto next = [&state] {
    state = state * 1664525u + 1013904223u;
    return static_cast<float>(state >> 8) / 16777216.f;
  };
  for (UINT y = 0; y < 6; ++y) {
    for (UINT x = 0; x < 9; ++x) {
      const bool constant_term = (x % 3) == 0 && (y % 3) == 0;
      for (size_t channel = 0; channel < 3; ++channel) texels[(y * 9) + x][channel] = constant_term ? 0.5f + next() : (next() - 0.5f) * 0.3f;
      texels[(y * 9) + x][3] = 0.f;
    }
  }
  return texels;
}

static void TestSky(const std::string& games, const std::string& dump) {
  const auto bytes = GameBytes(dump, 0x230F2241);
  const std::string path = games + "/twwarhammer/rt_sun.cs_5_0.hlsl";
  const auto sun = ComputeShader(ReadText(path), path);
  struct Case {
    const char* name;
    bool harmonics;
    std::array<float, 4> area;  // c17: the playable area (x, z, x, z)
    float depth;                // the pixel's world z
  };
  // The pixel's world x is -0.25. Inside: (0.375, 0.3) of the area, cells (1, 0) to (2, 1); far edge: (0.99, 0.99), the
  // next cells (0, 0); outside: z 1.7 clamped and wrapped to 0.
  const std::array<Case, 4> cases = {{{"inside, between cells", true, {-1.f, 0.f, 1.f, 1.f}, 0.3f},
                                      {"far edge (the next cell wraps)", true, {-1.24f, 0.f, -0.24f, 1.f}, 0.99f},
                                      {"outside the area", true, {-1.f, 0.f, 1.f, 1.f}, 1.7f},
                                      {"harmonics off (the cube)", false, {-1.f, 0.f, 1.f, 1.f}, 0.3f}}};
  int misses = 0;
  float largest = 0.f;
  for (const auto& test : cases) {
    SunScene scene = {.lighting = SunLighting({}, {0.7f, 0.6f, 0.5f, 0.f}, 1.f), .depth = test.depth, .harmonics_width = 9, .harmonics_height = 6,
                      .harmonics = Harmonics()};
    scene.lighting.c[46] = std::bit_cast<float>(test.harmonics ? 1u : 0u);  // c11.z: g_use_spherical_harmonics
    std::copy(test.area.begin(), test.area.end(), scene.lighting.c.begin() + 68);
    const Float4 camera = {-0.25f, 3.f, test.depth, 0.f};
    const auto texels = RunSun(sun.Get(), scene.lighting, &scene, camera);
    for (size_t side = 0; side < 6; ++side) {
      scene.normal = AXIS_NORMALS[side];
      const auto game = PerAlbedo(bytes, scene);
      for (size_t channel = 0; channel < 3; ++channel) {
        const float difference = std::fabs(game[channel] - texels[3 + side][channel]);
        largest = std::max(largest, difference);
        if (difference > 1e-4f * std::fabs(game[channel]) + 2e-5f) {
          ++misses;
          std::printf("  %s side %zu channel %zu: the game's %.7g, rt_sun %.7g\n", test.name, side, channel, game[channel], texels[3 + side][channel]);
        }
      }
    }
    CHECK(texels[3][3] == 1.f && texels[6][3] == (test.harmonics ? 0.f : 1.f) && texels[4][3] == 1.f, "%s: w %g %g %g", test.name, texels[3][3],
          texels[6][3], texels[4][3]);
    if (test.harmonics) {
      const auto no_paths = RunSun(sun.Get(), scene.lighting, &scene, camera, false);
      CHECK(no_paths[3][3] == 0.f, "%s: texel 3's w %g with Path-Traced AO off", test.name, no_paths[3][3]);
    }
    if (&test == &cases[0]) {
      const auto moved = RunSun(sun.Get(), scene.lighting, &scene, {-0.25f + (2.f / 3.f), 3.f, test.depth, 0.f});
      bool differs = false;
      for (size_t side = 0; side < 6; ++side) differs = differs || !Near(moved[3 + side][0], texels[3 + side][0], 1e-3f);
      CHECK(differs, "CONTROL the camera one cell over gave the same sky");
    }
  }
  CHECK(misses == 0, "the paths' sky: %d misses", misses);
  std::printf("the paths' sky: rt_sun against 230F2241's ambient, 4 cases x 6 sides x 3 channels: %d misses (largest %.3g); CONTROL ok\n", misses,
              largest);
}

// A game's LIGHT_BOUNCE_DRAWS (its addon's table): each row's hash, ambient_final_sites (0 where unset) and shadowless.
struct SunRow {
  uint32_t hash;
  uint32_t final_sites;
  bool shadowless;
  std::vector<std::pair<uint8_t, float>> reads;  // its shadowless_reads
};
static std::vector<SunRow> SunDraws(const std::string& games, const std::string& game) {
  const std::string text = ReadText(games + "/" + game + "/addon.cpp");
  const auto start = text.find("LIGHT_BOUNCE_DRAWS = {{");
  const auto end = text.find("}};", start);
  const std::string table = text.substr(start, end - start);
  std::vector<SunRow> draws;
  const std::regex row(R"(\{\.shader_hash = 0x([0-9A-F]{8})([^}]*)\})");
  const std::regex sites(R"(\.ambient_final_sites = (\w+))");
  const std::regex named_reads(R"(\.shadowless_reads = (?:\w+::(\w+)::)?(\w+))");  // in the add-on, or <game>::<header>::
  const std::regex rule(R"(\{(\d+), ([0-9.]+)f\})");
  for (auto found = std::sregex_iterator(table.begin(), table.end(), row); found != std::sregex_iterator(); ++found) {
    const std::string fields = (*found)[2].str();
    std::smatch value;
    uint32_t final_sites = 0;
    if (std::regex_search(fields, value, sites)) {
      const std::string name = value[1].str();
      final_sites = (name == "AMBIENT_AFTER_HARMONICS")     ? twattila::light_bounce::AMBIENT_AFTER_HARMONICS
                    : (name == "AMBIENT_AFTER_HARMONICS_Z") ? twattila::light_bounce::AMBIENT_AFTER_HARMONICS_Z
                    : (name == "AMBIENT_SECOND_CUBE")       ? twattila::light_bounce::AMBIENT_SECOND_CUBE
                                                            : static_cast<uint32_t>(std::stoul(name));
    }
    draws.push_back({.hash = static_cast<uint32_t>(std::stoul((*found)[1].str(), nullptr, 16)), .final_sites = final_sites,
                     .shadowless = fields.find(".shadowless = true") != std::string::npos});
    if (std::regex_search(fields, value, named_reads)) {
      const std::string source = value[1].matched ? ReadText(games + "/" + game + "/" + value[1].str() + ".hpp") : text;
      const auto at = source.find(" " + value[2].str() + " = {{");
      const std::string rules = (at != std::string::npos) ? source.substr(at, source.find(";", at) - at) : "";
      for (auto each = std::sregex_iterator(rules.begin(), rules.end(), rule); each != std::sregex_iterator(); ++each) {
        draws.back().reads.emplace_back(static_cast<uint8_t>(std::stoul((*each)[1].str())), std::stof((*each)[2].str()));
      }
      CHECK(!draws.back().reads.empty(), "%s %08X: no rules under %s", game.c_str(), draws.back().hash, value[2].str().c_str());
    }
  }
  return draws;
}

static bool Multisampled(std::span<const uint8_t> code) {
  ComPtr<ID3D11ShaderReflection> reflection;
  D3DReflect(code.data(), code.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(reflection.GetAddressOf()));
  D3D11_SHADER_DESC desc = {};
  reflection->GetDesc(&desc);
  for (UINT index = 0; index < desc.BoundResources; ++index) {
    D3D11_SHADER_INPUT_BIND_DESC bind = {};
    reflection->GetResourceBindingDesc(index, &bind);
    if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DMS) return true;
  }
  return false;
}

static void TestAmbientPatch(const std::string& games, const std::string& dump) {
  const auto rows = SunDraws(games, "twwarhammer");
  CHECK(rows.size() == 31, "LIGHT_BOUNCE_DRAWS: %zu rows", rows.size());
  int found = 0;
  int created = 0;
  int drawn = 0;
  int unbound_differs = 0;
  int black_differs = 0;
  int halfway_misses = 0;
  int control_moved = 0;
  for (const auto& [hash, final_sites, shadowless, reads] : rows) {
    const auto code = GameBytes(dump, hash);
    const auto shadow = ambient_patch::Patch(code, false, 1, false, !reads.empty(), shadowless, 0, reads);
    bool foliage = false;
    const auto patched = ambient_patch::PatchAmbient(shadow.empty() ? std::span<const uint8_t>(code) : std::span<const uint8_t>(shadow), &foliage,
                                                     twattila::light_bounce::AMBIENT_AFTER_HARMONICS_Z);
    if (patched.empty()) {
      std::printf("  %08X: no ambient site\n", hash);
      continue;
    }
    ++found;
    ComPtr<ID3D11PixelShader> shader;
    if (FAILED(device->CreatePixelShader(patched.data(), patched.size(), nullptr, shader.GetAddressOf()))) continue;
    ++created;
    if (Multisampled(code)) continue;
    ++drawn;
    SunScene scene = {.lighting = SunLighting({1250.f, 1250.f, 1250.f, 0.f}, {0.7f, 0.6f, 0.5f, 0.f}, 1.f), .depth = 0.3f, .harmonics_width = 9,
                      .harmonics_height = 6, .harmonics = Harmonics()};
    scene.lighting.c[46] = std::bit_cast<float>(1u);
    const std::array<float, 4> area = {-1.f, 0.f, 1.f, 1.f};
    std::copy(area.begin(), area.end(), scene.lighting.c.begin() + 68);
    const auto game = DrawGame(code, scene);
    const auto unbound = DrawGame(patched, scene);
    SunScene black = scene;
    std::fill(black.harmonics.begin(), black.harmonics.end(), Float4{});
    std::fill(black.lighting.c.begin() + 8, black.lighting.c.begin() + 32, 0.f);
    const auto game_black = DrawGame(code, black);
    scene.ambient_off = 1.f;
    const auto off = DrawGame(patched, scene);
    scene.ambient_off = 0.5f;
    const auto half = DrawGame(patched, scene);
    bool moved = false;
    for (size_t channel = 0; channel < 3; ++channel) {
      unbound_differs += (std::bit_cast<uint32_t>(unbound[channel]) != std::bit_cast<uint32_t>(game[channel])) ? 1 : 0;
      black_differs += Near(off[channel], game_black[channel], 1e-5f) ? 0 : 1;
      halfway_misses += Near(half[channel], 0.5f * (game[channel] + off[channel]), 1e-4f) ? 0 : 1;
      moved = moved || !Near(off[channel], unbound[channel], 1e-3f);
    }
    control_moved += moved ? 1 : 0;
  }
  CHECK(found == 31 && created == 31, "the ambient patch: found %d, created %d of 31", found, created);
  CHECK(drawn == 11 && unbound_differs == 0 && black_differs == 0 && halfway_misses == 0, "drawn %d: t51 unbound %d differ, t51 = 1 %d differ from black, halfway %d",
        drawn, unbound_differs, black_differs, halfway_misses);
  CHECK(control_moved == drawn, "CONTROL t51 = 1 moved %d of %d", control_moved, drawn);
  std::printf("the ambient patch (AMBIENT_AFTER_HARMONICS_Z): found %d, created %d of 31; %d drawn: t51 unbound %d differ, t51 = 1 %d differ from the "
              "black ambient, halfway %d misses; CONTROL %d of %d moved\n",
              found, created, drawn, unbound_differs, black_differs, halfway_misses, control_moved, drawn);
}

static void TestSharedBytes(const std::string& games, const std::string& dump) {
  const std::string pack = "dump_shader_twwarhammer_pack";
  const auto at = dump.find(pack);
  CHECK(at != std::string::npos, "the dump folder %s is not %s's", dump.c_str(), pack.c_str());
  if (at == std::string::npos) return;
  int other_rows = 0;
  int other_patched = 0;
  int other_differ = 0;
  int ours_differ = 0;
  int all_shaders = 0;
  int defaults_differ = 0;
  // Patch's own change (ho_g21 f7fb7a901 + cc349d79b): the Shader Model 4.1, gather 4.1 and pcf sun builds (no comparison)
  // patched too: Warhammer II's 18 rows (12 pcf + 6 gather 4.1) and these PS with Patch's defaults differ from before.
  // Warhammer III's 4 (0BC5996C, 0E97AC37, 6C2BDBD8, E45E2675): the stride of their light list, 104, was read as dcl_temps and
  // the sun's colour went to temp r67117157; 2010a0e98 finds the real one (r32). No other game's dump has such a token.
  constexpr std::array<std::pair<const char*, int>, 8> GAMES = {{{"twattila", 5}, {"twpharaohdynasties", 0}, {"twrome2", 0}, {"twthronesofbritannia", 5},
                                                                 {"twtroy", 0}, {"twwarhammer2", 546}, {"twwarhammer3", 8}, {"twwarhammer", 276}}};
  int wh2_differ = 0;
  int defaults_off = 0;
  for (const auto& [game, expected_defaults_differ] : GAMES) {
    const std::string game_dump = std::string(dump).replace(at, pack.size(), std::string("dump_shader_") + game + "_pack");
    int rows = 0;
    int patched = 0;
    int differ = 0;
    for (const auto& [hash, final_sites, shadowless, reads] : SunDraws(games, game)) {
      const auto code = GameBytes(game_dump, hash);
      if (code.empty()) continue;
      ++rows;
      const auto now_shadow = ambient_patch::Patch(code, false, 1);
      const auto before_shadow = ambient_patch_before::Patch(code, false, 1);
      bool foliage = false;
      const auto now = ambient_patch::PatchAmbient(now_shadow.empty() ? std::span<const uint8_t>(code) : std::span<const uint8_t>(now_shadow), &foliage,
                                                   final_sites);
      const auto before = ambient_patch_before::PatchAmbient(
          before_shadow.empty() ? std::span<const uint8_t>(code) : std::span<const uint8_t>(before_shadow), &foliage, final_sites);
      patched += now.empty() ? 0 : 1;
      differ += (now != before || now_shadow != before_shadow) ? 1 : 0;
    }
    // Patch with its defaults on every PS in its dump, forward and not.
    int shaders = 0;
    int defaults_patched = 0;
    int game_defaults_differ = 0;
    for (const auto& entry : std::filesystem::directory_iterator(game_dump)) {
      if (entry.path().filename().string().find(".ps_") == std::string::npos) continue;
      std::ifstream file(entry.path(), std::ios::binary);
      const std::vector<uint8_t> code{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
      ++shaders;
      for (const bool forward : {false, true}) {
        const auto now = ambient_patch::Patch(code, forward, 1);
        defaults_patched += now.empty() ? 0 : 1;
        const bool changed = now != ambient_patch_before::Patch(code, forward, 1);
        game_defaults_differ += changed ? 1 : 0;
        // The few outside Warhammer I / II by name.
        if (changed && expected_defaults_differ < 50) std::printf("    %s %s%s differs\n", game, entry.path().filename().string().c_str(), forward ? " (forward)" : "");
      }
    }
    all_shaders += shaders;
    defaults_differ += game_defaults_differ;
    defaults_off += (game_defaults_differ == expected_defaults_differ) ? 0 : 1;
    std::printf("  %s: %d rows in its dump, %d patched, %d differ from before; Patch's defaults on its %d PS: %d patched, %d differ (expected %d)\n", game,
                rows, patched, differ, shaders, defaults_patched, game_defaults_differ, expected_defaults_differ);
    if (std::string(game) == "twwarhammer2") wh2_differ = differ;
    if (std::string(game) == "twwarhammer") {
      ours_differ = differ;
    } else {
      other_rows += rows;
      other_patched += patched;
      other_differ += differ;
    }
  }
  // R-2019's site fix (test/tw_ambient_sites): Attila's 16, Rome II's 10 and Thrones' 14 rows differ from -Before too.
  constexpr int AMBIENT_SITE_ROWS = 40;
  CHECK(other_rows > 100 && wh2_differ == 18 && other_differ == wh2_differ + AMBIENT_SITE_ROWS,
        "the other games: %d rows, %d differ (Warhammer II's 18 sun builds: %d, R-2019's %d site rows)", other_rows, other_differ, wh2_differ,
        AMBIENT_SITE_ROWS);
  CHECK(ours_differ == 31, "CONTROL Warhammer's: %d of 31 differ", ours_differ);
  CHECK(all_shaders > 10000 && defaults_differ == 840 && defaults_off == 0, "Patch's defaults: %d of %d PS (x2) differ (840 expected), %d games off their count",
        defaults_differ, all_shaders, defaults_off);
  int declared = 0;
  for (const uint32_t hash : {0x0BF2DB7Fu, 0xBCB9B1D6u}) {
    const auto code = GameBytes(dump, hash);
    declared += (ambient_patch_before::Patch(code, true, 1).empty() && !ambient_patch::Patch(code, true, 1, true).empty()) ? 1 : 0;
  }
  CHECK(declared == 2, "CONTROL declare_position: %d of 2 patch only with it", declared);
  std::printf("shared Patch: its defaults on all %d PS of the 8 dumps (forward and not) %d differ from before; CONTROL declare_position "
              "patches %d of 0BF2DB7F / BCB9B1D6 (before: not)\n",
              all_shaders, defaults_differ, declared);
  std::printf("shared PatchAmbient: the other games' %d rows (%d patched) the same bytes as before; CONTROL Warhammer's %d of 31 differ\n", other_rows,
              other_patched, ours_differ);
}

// The resolve's inputs at `width` x `height`. The view is the top-left `view_size` x `view_size` texels (0: the
// whole target); outside it every input is 7 and the radiance's ramp runs on. In the view: normal (theta 0,
// phi -3 pi / 8: the reflection away from the camera), roughness 0.5, specular colour 0.5 with the SSR flag, depth 0.1
// (10 m),
// the march's hit (confidence 1, `hit`), the scene's radiance a ramp (x + 0.5, y + 0.5, 1) + `radiance`; the rays' reflections at
// t47 (`rays` 0.3, 0.2, 0.1 and confidence 0.8) or unbound.
struct ResolveRun {
  UINT width = 64;
  UINT height = 64;
  UINT view_size = 64;
  float share = 0.f;  // cb12's frame share (0: unbound)
  float hit = 65504.f;
  float radiance = 0.f;
  bool rays = false;
  float flags = 1.f / 255.f;  // channel 3's alpha: the material's flags (1 SSR, 64 water)
  float confidence = 1.f;     // the march's hit texture's x (1: confidence 1; 0.4 and below: 0)
  float occlusion = -1.f;     // t46, Ray-Traced Specular Occlusion (< 0: unbound)
  float ao = -1.f;            // t45, the sun draws' AO, with a linear sampler at s5 (< 0: unbound)
  float reflection_occlusion = 1.f;  // cb13's (Path-Traced Reflection Occlusion's strength; 1: t46 whole)
};

// The add-on's settings buffer (b13) with only Path-Traced Reflection Occlusion's strength set.
template <typename Injection>
static ComPtr<ID3D11Buffer> ReflectionOcclusionSettings(float strength) {
  Injection injection = {};
  injection.reflection_game_ao = 1.f - strength;
  std::vector<uint8_t> bytes((sizeof(Injection) + 15) & ~size_t{15});
  std::memcpy(bytes.data(), &injection, sizeof(Injection));
  return Constants(bytes.data(), static_cast<UINT>(bytes.size()));
}

static std::vector<Float4> RunResolve(ID3D11ComputeShader* shader, const ResolveRun& run) {
  const UINT width = run.width;
  const UINT height = run.height;
  const UINT view_width = (run.view_size == 0) ? width : run.view_size;
  const UINT view_height = (run.view_size == 0) ? height : run.view_size;
  const size_t texels = static_cast<size_t>(width) * height;
  std::vector<Float4> normal(texels, Float4{7.f, 7.f, 7.f, 7.f});
  std::vector<Float4> specular = normal;
  std::vector<Float4> depth = normal;
  std::vector<Float4> radiance(texels);
  for (UINT y = 0; y < height; ++y) {
    for (UINT x = 0; x < width; ++x) {
      const size_t at = (static_cast<size_t>(y) * width) + x;
      radiance[at] = {static_cast<float>(x) + 0.5f + run.radiance, static_cast<float>(y) + 0.5f + run.radiance, 1.f + run.radiance, 1.f};
      if (x >= view_width || y >= view_height) continue;
      normal[at] = {0.5f, 0.3125f, 0.5f, 0.f};
      specular[at] = {0.5f, 0.5f, 0.5f, run.flags};
      depth[at] = {0.1f, 0.f, 0.f, 0.f};
    }
  }
  const std::vector<Float4> cube(6, Float4{0.25f, 0.25f, 0.25f, 1.f});
  const auto cube_texture = Texture(1, 1, cube.data(), D3D11_BIND_SHADER_RESOURCE, 6, D3D11_RESOURCE_MISC_TEXTURECUBE);
  ComPtr<ID3D11ShaderResourceView> cube_view;
  const D3D11_SHADER_RESOURCE_VIEW_DESC cube_desc = {.Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBEARRAY,
                                                     .TextureCubeArray = {.MostDetailedMip = 0, .MipLevels = 1, .First2DArrayFace = 0, .NumCubes = 1}};
  device->CreateShaderResourceView(cube_texture.Get(), &cube_desc, cube_view.GetAddressOf());
  const std::array<ID3D11ShaderResourceView*, 7> views = {
      cube_view.Get(), View(width, height, normal).Detach(), View(width, height, specular).Detach(),
      View(width, height, depth).Detach(),
      View(64, 64, std::vector<Float4>(64 * 64, Float4{1.f, 0.5f, 0.5f, 0.f})).Detach(),
      View(width / 2, height / 2,
           std::vector<Float4>(static_cast<size_t>(width / 2) * (height / 2),
                               Float4{run.confidence, run.hit, 0.f, 0.f}))
          .Detach(),
      View(width, height, radiance).Detach()};
  const auto output = Texture(width, height, nullptr, D3D11_BIND_UNORDERED_ACCESS);
  ComPtr<ID3D11UnorderedAccessView> uav;
  device->CreateUnorderedAccessView(output.Get(), nullptr, uav.GetAddressOf());
  std::array<float, 16 * 4> environment = {};
  environment[0] = 1.f;       // weight 0
  environment[15 * 4 + 1] = 1.f;  // g_environment_count
  std::array<float, 39 * 4> camera = {};
  for (const size_t row : {0u, 1u, 2u}) camera[(1 + row) * 4 + row] = 1.f;  // view: identity (the camera at the origin)
  camera[4 * 4 + 3] = 1.f;
  camera[5 * 4 + 0] = 1.f;  // projection: x, y over z
  camera[6 * 4 + 1] = 1.f;
  camera[8 * 4 + 2] = 1.f;
  camera[21 * 4 + 0] = 1.f;  // inverse view-projection: (x, y, 1) over depth
  camera[22 * 4 + 1] = 1.f;
  camera[23 * 4 + 3] = 1.f;
  camera[24 * 4 + 2] = 1.f;
  camera[25 * 4 + 0] = 9.5f;  // near, far: around the surface (10 m), the march's end on screen near its pixel
  camera[25 * 4 + 1] = 10.5f;
  camera[27 * 4 + 0] = static_cast<float>(width);  // g_screen_size: the targets'
  camera[27 * 4 + 1] = static_cast<float>(height);
  camera[27 * 4 + 2] = 1.f / static_cast<float>(width);
  camera[27 * 4 + 3] = 1.f / static_cast<float>(height);
  const std::array<float, 4> render_scale = {1.f, 1.f, run.share, run.share};
  const std::array<ID3D11Buffer*, 2> buffers = {Constants(environment.data(), 256).Detach(), Constants(camera.data(), 39 * 16).Detach()};
  const auto scale = Constants(render_scale.data(), 16);
  const auto settings = ReflectionOcclusionSettings<ShaderInjectData>(run.reflection_occlusion);
  const D3D11_SAMPLER_DESC point = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                    .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
  D3D11_SAMPLER_DESC linear = point;
  linear.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
  ComPtr<ID3D11SamplerState> point_sampler;
  ComPtr<ID3D11SamplerState> linear_sampler;
  device->CreateSamplerState(&point, point_sampler.GetAddressOf());
  device->CreateSamplerState(&linear, linear_sampler.GetAddressOf());
  const std::array<ID3D11SamplerState*, 5> samplers = {linear_sampler.Get(), point_sampler.Get(), point_sampler.Get(), point_sampler.Get(), linear_sampler.Get()};
  context->CSSetShader(shader, nullptr, 0);
  context->CSSetConstantBuffers(0, 2, buffers.data());
  if (run.share > 0.f) context->CSSetConstantBuffers(12, 1, scale.GetAddressOf());
  context->CSSetConstantBuffers(13, 1, settings.GetAddressOf());
  context->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  // The context holds a bound view until ClearState.
  if (run.rays) {
    context->CSSetShaderResources(
        47, 1, View(width, height, std::vector<Float4>(texels, Float4{0.3f, 0.2f, 0.1f, 0.8f})).GetAddressOf());
  }
  if (run.occlusion >= 0.f) {
    context->CSSetShaderResources(
        46, 1,
        View(width, height, std::vector<Float4>(texels, Float4{run.occlusion, run.occlusion, run.occlusion, 1.f}))
            .GetAddressOf());
  }
  if (run.ao >= 0.f) {
    context->CSSetShaderResources(
        45, 1, View(width, height, std::vector<Float4>(texels, Float4{run.ao, run.ao, run.ao, 1.f})).GetAddressOf());
  }
  context->CSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
  context->CSSetSamplers(5, 1, linear_sampler.GetAddressOf());
  context->CSSetUnorderedAccessViews(0, 1, uav.GetAddressOf(), nullptr);
  context->Dispatch((width + 31) / 32, (height + 31) / 32, 1);
  context->ClearState();
  context->Flush();
  for (auto* buffer : buffers) buffer->Release();
  for (size_t index = 1; index < views.size(); ++index) views[index]->Release();
  return Read(output.Get());
}

// Where the march's read landed (texels from the pixel's centre): the output is (the read - the cube) x F with the read's z 1.
static std::array<float, 2> Offset(const Float4& texel, UINT x, UINT y) {
  const float f = texel[2] / 0.75f;
  return {(texel[0] / f) + 0.25f - (static_cast<float>(x) + 0.5f), (texel[1] / f) + 0.25f - (static_cast<float>(y) + 0.5f)};
}

static void TestResolve(const std::string& games) {
  const std::string path = games + "/twwarhammer/shaders/ssr00_0x6B80E35B.cs_5_0.hlsl";
  const std::string source = ReadText(path);
  const auto fixed = ComputeShader(source, path);
  const auto no_position = ComputeShader(Without(source, "(r0.zw / FrameRenderShare())", "r0.zw"), path);
  const auto no_projected = ComputeShader(Without(source, "(r2.xz * float2(0.5,-0.5) + float2(0.5,0.5)) * FrameRenderShare()",
                                                  "(r2.xz * float2(0.5,-0.5) + float2(0.5,0.5))"),
                                          path);
  constexpr UINT VIEW = 64;
  constexpr float MARCH = 64000.f;  // -log2(64000 x 1.52662433e-005): 0.0335 of the uv
  const auto full = RunResolve(fixed.Get(), {.width = VIEW, .height = VIEW, .view_size = VIEW});
  const auto half =
      RunResolve(fixed.Get(), {.width = VIEW * 2, .height = VIEW * 2, .view_size = VIEW, .share = 0.5f});
  const auto unbound = RunResolve(fixed.Get(), {.width = VIEW * 2, .height = VIEW * 2, .view_size = VIEW});
  const auto half_no_position =
      RunResolve(no_position.Get(), {.width = VIEW * 2, .height = VIEW * 2, .view_size = VIEW, .share = 0.5f});
  const auto full_march = RunResolve(fixed.Get(), {.width = VIEW, .height = VIEW, .view_size = VIEW, .hit = MARCH});
  const auto half_march =
      RunResolve(fixed.Get(), {.width = VIEW * 2, .height = VIEW * 2, .view_size = VIEW, .share = 0.5f, .hit = MARCH});
  const auto half_march_no_projected = RunResolve(
      no_projected.Get(), {.width = VIEW * 2, .height = VIEW * 2, .view_size = VIEW, .share = 0.5f, .hit = MARCH});
  int same = 0;
  int unbound_differs = 0;
  int position_differs = 0;
  int directions = 0;
  int projected_differs = 0;
  float worst_cos = 1.f;
  float worst_ratio = 0.f;
  float output_sum = 0.f;
  for (UINT y = 0; y < VIEW; ++y) {
    for (UINT x = 0; x < VIEW; ++x) {
      const auto& a = full[(y * VIEW) + x];
      const auto& b = half[(y * VIEW * 2) + x];
      const auto& c = unbound[(y * VIEW * 2) + x];
      const auto& d = half_no_position[(y * VIEW * 2) + x];
      bool equal = true;
      bool c_differs = false;
      bool d_differs = false;
      for (size_t channel = 0; channel < 3; ++channel) {
        equal = equal && Near(a[channel], b[channel], 1e-4f);
        c_differs = c_differs || !Near(a[channel], c[channel], 1e-3f);
        d_differs = d_differs || !Near(a[channel], d[channel], 1e-3f);
        output_sum += std::fabs(a[channel]);
      }
      same += equal ? 1 : 0;
      unbound_differs += c_differs ? 1 : 0;
      position_differs += d_differs ? 1 : 0;
      if (x < 8 || y < 8 || x >= VIEW - 8 || y >= VIEW - 8) continue;
      const auto o_full = Offset(full_march[(y * VIEW) + x], x, y);
      const auto o_half = Offset(half_march[(y * VIEW * 2) + x], x, y);
      const auto o_none = Offset(half_march_no_projected[(y * VIEW * 2) + x], x, y);
      const float l_full = std::hypot(o_full[0], o_full[1]);
      const float l_half = std::hypot(o_half[0], o_half[1]);
      const float l_none = std::hypot(o_none[0], o_none[1]);
      if (l_full < 0.5f) continue;
      ++directions;
      const float cos_half = ((o_full[0] * o_half[0]) + (o_full[1] * o_half[1])) / (l_full * l_half);
      const float cos_none = ((o_full[0] * o_none[0]) + (o_full[1] * o_none[1])) / (l_full * l_none);
      worst_cos = std::min(worst_cos, cos_half);
      worst_ratio = std::max(worst_ratio, std::fabs((l_half / l_full) - 2.f));
      projected_differs += (cos_none < 0.999f) ? 1 : 0;
    }
  }
  constexpr int PIXELS = VIEW * VIEW;
  CHECK(output_sum > 1.f, "the resolve wrote nothing (%g)", output_sum);
  CHECK(same == PIXELS, "50%% vs 100%%: %d of %d the same", same, PIXELS);
  CHECK(directions > 1000, "the march's offsets: %d pixels", directions);
  CHECK(worst_cos > 0.9999f, "the march's direction at 50%%: worst cos %.6f", worst_cos);
  CHECK(worst_ratio < 0.01f, "the march's length at 50%%: 2 x in texels (uv the same) off by %.4f", worst_ratio);
  CHECK(unbound_differs > PIXELS / 2, "CONTROL cb12 unbound at 50%%: %d of %d differ", unbound_differs, PIXELS);
  CHECK(position_differs > PIXELS / 2, "CONTROL without the position's share: %d of %d differ", position_differs, PIXELS);
  CHECK(projected_differs > directions / 2, "CONTROL without the projected uv's share: %d of %d directions differ", projected_differs, directions);
  std::printf("SSR resolve: 50%% vs 100%% %d of %d the same; the march's direction %d pixels, worst cos %.6f, length 2 x off by %.4f; CONTROLS "
              "unbound %d, no position share %d, no projected share %d of %d\n",
              same, PIXELS, directions, worst_cos, worst_ratio, unbound_differs, position_differs, projected_differs, directions);
}

// One output element to stream out: its semantic, index and component count.
struct Streamed {
  const char* semantic;
  UINT index;
  BYTE components;
};

// `code`'s outputs streamed out for `vertices` (floats, one point each) laid out by the game vertex shader's input signature,
// as rt_core draws a capture with the game's layout; `constants` from b0, t0 bound.
static std::vector<float> StreamOut(std::span<const uint8_t> game, std::span<const uint8_t> code, std::span<const Streamed> outputs,
                                    const std::vector<float>& vertices, std::span<ID3D11Buffer* const> constants, ID3D11ShaderResourceView* t0 = nullptr,
                                    std::span<const uint8_t> geometry = {}) {
  ComPtr<ID3D11ShaderReflection> reflection;
  D3DReflect(game.data(), game.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(reflection.GetAddressOf()));
  D3D11_SHADER_DESC desc = {};
  reflection->GetDesc(&desc);
  constexpr std::array<DXGI_FORMAT, 4> FORMATS = {DXGI_FORMAT_R32_FLOAT, DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R32G32B32_FLOAT, DXGI_FORMAT_R32G32B32A32_FLOAT};
  std::vector<D3D11_INPUT_ELEMENT_DESC> layout;
  UINT vertex_bytes = 0;
  for (UINT index = 0; index < desc.InputParameters; ++index) {
    D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
    reflection->GetInputParameterDesc(index, &parameter);
    const auto components = static_cast<UINT>(std::bit_width(static_cast<UINT>(parameter.Mask)));
    layout.push_back({parameter.SemanticName, parameter.SemanticIndex, FORMATS[components - 1], 0, vertex_bytes, D3D11_INPUT_PER_VERTEX_DATA, 0});
    vertex_bytes += components * 4;
  }
  std::vector<D3D11_SO_DECLARATION_ENTRY> entries;
  UINT stride = 0;
  for (const auto& output : outputs) {
    entries.push_back({0, output.semantic, output.index, 0, output.components, 0});
    stride += output.components * 4u;
  }
  const auto count = static_cast<UINT>(vertices.size() * 4 / vertex_bytes);
  ComPtr<ID3D11InputLayout> input_layout;
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11GeometryShader> stream;
  const HRESULT layout_made = device->CreateInputLayout(layout.data(), static_cast<UINT>(layout.size()), game.data(), game.size(), input_layout.GetAddressOf());
  const HRESULT vertex_made = device->CreateVertexShader(code.data(), code.size(), nullptr, vertex_shader.GetAddressOf());
  // `geometry`: a geometry shader after `code` streams out (triangles), else `code` itself (points).
  const auto streamed = geometry.empty() ? code : geometry;
  const HRESULT stream_made = device->CreateGeometryShaderWithStreamOutput(streamed.data(), streamed.size(), entries.data(), static_cast<UINT>(entries.size()),
                                                                           &stride, 1, D3D11_SO_NO_RASTERIZED_STREAM, nullptr, stream.GetAddressOf());
  if (FAILED(layout_made) || FAILED(vertex_made) || FAILED(stream_made)) {
    std::printf("  stream out: input layout %08lX, vertex shader %08lX, stream output %08lX\n", static_cast<unsigned long>(layout_made),
                static_cast<unsigned long>(vertex_made), static_cast<unsigned long>(stream_made));
    return {};
  }
  const D3D11_BUFFER_DESC vertex_desc = {.ByteWidth = static_cast<UINT>(vertices.size() * 4), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_VERTEX_BUFFER};
  const D3D11_SUBRESOURCE_DATA vertex_data = {.pSysMem = vertices.data()};
  ComPtr<ID3D11Buffer> vertex_buffer;
  device->CreateBuffer(&vertex_desc, &vertex_data, vertex_buffer.GetAddressOf());
  D3D11_BUFFER_DESC out_desc = {.ByteWidth = count * stride, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_STREAM_OUTPUT};
  ComPtr<ID3D11Buffer> out;
  device->CreateBuffer(&out_desc, nullptr, out.GetAddressOf());
  const UINT zero = 0;
  context->IASetVertexBuffers(0, 1, vertex_buffer.GetAddressOf(), &vertex_bytes, &zero);
  context->IASetInputLayout(input_layout.Get());
  context->IASetPrimitiveTopology(geometry.empty() ? D3D11_PRIMITIVE_TOPOLOGY_POINTLIST : D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  if (!geometry.empty()) context->GSSetConstantBuffers(0, static_cast<UINT>(constants.size()), constants.data());
  context->VSSetShader(vertex_shader.Get(), nullptr, 0);
  context->VSSetConstantBuffers(0, static_cast<UINT>(constants.size()), constants.data());
  context->VSSetShaderResources(0, 1, &t0);
  context->GSSetShader(stream.Get(), nullptr, 0);
  context->SOSetTargets(1, out.GetAddressOf(), &zero);
  context->Draw(count, 0);
  context->ClearState();
  out_desc = {.ByteWidth = count * stride, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> staging;
  device->CreateBuffer(&out_desc, nullptr, staging.GetAddressOf());
  context->CopyResource(staging.Get(), out.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
  std::vector<float> values(count * stride / 4);
  std::memcpy(values.data(), mapped.pData, values.size() * 4);
  context->Unmap(staging.Get(), 0);
  return values;
}

static std::vector<uint8_t> Bytes(const std::string& path) {
  const std::string text = ReadText(path);
  return {text.begin(), text.end()};
}

// rt_capture.hlsli's RtHalfBits back to a float (its tiny values are 0).
static float HalfValue(uint32_t half) {
  const int exponent = static_cast<int>((half >> 10) & 0x1F);
  const float magnitude = (exponent == 0) ? 0.f : std::ldexp(1.f + (static_cast<float>(half & 0x3FF) / 1024.f), exponent - 15);
  return ((half & 0x8000) != 0) ? -magnitude : magnitude;
}

static void TestCasters(const std::string& root, const std::string& dump) {
  const std::string embed = root + "/build/twwarhammer.include/embed/";
  uint32_t state = 4242u;
  const auto unit = [&state](float low, float high) {
    state = state * 1664525u + 1013904223u;
    return low + ((high - low) * static_cast<float>(state >> 8) / 16777216.f);
  };
  // The far trees' cards (CA6BCF19: POSITION0 4, TEXCOORD0 2, TEXCOORD1 4, TEXCOORD2 4, TEXCOORD3 1).
  const auto card = GameBytes(dump, 0xCA6BCF19);
  const auto card_capture = Bytes(embed + "rt_capture_far_tree.cso");
  int card_values = 0;
  int card_misses = 0;
  int card_control = 0;
  for (int run = 0; run < 16; ++run) {
    const std::array<float, 3> place = {unit(-500.f, 500.f), unit(0.f, 50.f), unit(-500.f, 500.f)};
    const std::array<float, 2> facing = {unit(-1.f, 1.f), unit(-1.f, 1.f)};
    const float scale = unit(5.f, 30.f);
    const float sun_turn = unit(0.f, 6.2831853f);
    const float sun_up = unit(0.1f, 0.9f);
    const float across = std::sqrt(1.f - (sun_up * sun_up));
    const Float4 toward_sun = {across * std::sin(sun_turn), sun_up, across * std::cos(sun_turn), 1.f};
    std::vector<float> vertices;
    for (int corner = 0; corner < 8; ++corner) {
      vertices.insert(vertices.end(), {unit(-0.5f, 0.5f), unit(0.f, 1.f), 0.f, 1.f, unit(0.f, 0.25f), unit(0.f, 1.f), place[0], place[1], place[2], 1.f,
                                       facing[0], 0.f, facing[1], scale, 0.f});
    }
    const auto sun = View(1, 1, {toward_sun});
    for (const bool control : {false, true}) {
      // The camera along the sun's way across (CONTROL: 90 degrees off), any height; view_projection identity.
      std::array<float, 48 * 4> camera = {};
      const std::array<float, 2> way = control ? std::array<float, 2>{-toward_sun[2] / across, toward_sun[0] / across}
                                               : std::array<float, 2>{toward_sun[0] / across, toward_sun[2] / across};
      camera[0] = place[0] + (way[0] * 200.f);
      camera[1] = place[1] + unit(-50.f, 300.f);
      camera[2] = place[2] + (way[1] * 200.f);
      for (size_t row = 0; row < 4; ++row) camera[(9 + row) * 4 + row] = 1.f;
      const auto buffer = Constants(camera.data(), sizeof(camera));
      const std::array<ID3D11Buffer*, 1> constants = {buffer.Get()};
      const std::array<Streamed, 1> game_world = {{{"TEXCOORD", 2, 3}}};
      const std::array<Streamed, 1> capture_world = {{{"TEXCOORD", 0, 3}}};
      const auto game = StreamOut(card, card, game_world, vertices, constants);
      const auto ours = StreamOut(card, card_capture, capture_world, vertices, constants, sun.Get());
      CHECK(!game.empty() && game.size() == ours.size(), "the far cards' stream out");
      for (size_t at = 0; at < std::min(game.size(), ours.size()); ++at) {
        const bool miss = std::fabs(game[at] - ours[at]) > 1e-3f;
        if (control) {
          card_control += miss ? 1 : 0;
        } else {
          ++card_values;
          card_misses += miss ? 1 : 0;
        }
      }
    }
  }
  CHECK(card_values == 16 * 8 * 3 && card_misses == 0 && card_control > 0, "far cards: %d values, %d misses, CONTROL %d differ", card_values, card_misses,
        card_control);
  std::printf("far cards: rt_capture_far_tree against CA6BCF19, %d values, %d misses; CONTROL camera 90 degrees off: %d differ\n", card_values,
              card_misses, card_control);

  // The campaign plants (84797031: POSITION0 4 with the UV's u, NORMAL0 4 with its v, COLOR0 4 (w the wind's weight), POSITION1
  // 4 (the place, w the turn), POSITION2 1 (the size)); no wind (wind_VS 0).
  const auto plant = GameBytes(dump, 0x84797031);
  const auto plant_capture = Bytes(embed + "rt_capture_campaign_vegetation.cso");
  const auto plant_rows = Bytes(embed + "rt_rows_campaign_vegetation.cso");
  int plant_values = 0;
  int plant_misses = 0;
  int uv_misses = 0;
  int row_misses = 0;
  int plant_control = 0;
  const std::array<float, 2 * 4> wind = {};
  const auto wind_buffer = Constants(wind.data(), sizeof(wind));
  for (int run = 0; run < 16; ++run) {
    const std::array<float, 5> instance = {unit(-500.f, 500.f), unit(0.f, 50.f), unit(-500.f, 500.f), unit(-6.f, 6.f), unit(0.2f, 3.f)};
    std::vector<float> vertices;
    for (int vertex = 0; vertex < 8; ++vertex) {
      vertices.insert(vertices.end(), {unit(-2.f, 2.f), unit(0.f, 6.f), unit(-2.f, 2.f), unit(0.f, 1.f), 0.f, 1.f, 0.f, unit(0.f, 1.f), 0.f, 0.f, 0.f,
                                       unit(0.f, 1.f), instance[0], instance[1], instance[2], instance[3], instance[4]});
    }
    for (const bool control : {false, true}) {
      // The camera 80 m across, below the plants (CONTROL: 100 m above: the game leans them); view_projection identity.
      std::array<float, 27 * 4> camera = {};
      camera[0] = instance[0] + 80.f;
      camera[1] = instance[1] + (control ? 100.f : -5.f);
      camera[2] = instance[2];
      for (size_t row = 0; row < 4; ++row) camera[(9 + row) * 4 + row] = 1.f;
      camera[26 * 4] = unit(0.f, 100.f);
      const auto buffer = Constants(camera.data(), sizeof(camera));
      const std::array<ID3D11Buffer*, 2> constants = {buffer.Get(), wind_buffer.Get()};
      const std::array<Streamed, 1> world_uv = {{{"TEXCOORD", 0, 4}}};
      const std::array<Streamed, 3> rows = {{{"TEXCOORD", 0, 4}, {"TEXCOORD", 1, 4}, {"TEXCOORD", 2, 4}}};
      const auto game = StreamOut(plant, plant, world_uv, vertices, constants);
      const auto ours = StreamOut(plant, plant_capture, world_uv, vertices, constants);
      const auto placed = StreamOut(plant, plant_rows, rows, vertices, constants);
      CHECK(game.size() == 8 * 4 && ours.size() == 8 * 4 && placed.size() == 8 * 12, "the campaign plants' stream out");
      if (game.size() != 8 * 4 || ours.size() != 8 * 4 || placed.size() != 8 * 12) return;
      for (size_t vertex = 0; vertex < 8; ++vertex) {
        const float* local = vertices.data() + (vertex * 17);
        for (size_t axis = 0; axis < 3; ++axis) {
          const float expected = game[(vertex * 4) + axis];
          const bool miss = std::fabs(expected - ours[(vertex * 4) + axis]) > 1e-3f;
          if (control) {
            plant_control += miss ? 1 : 0;
            continue;
          }
          ++plant_values;
          plant_misses += miss ? 1 : 0;
          const float* row = placed.data() + (vertex * 12) + (axis * 4);
          const float moved = (row[0] * local[0]) + (row[1] * local[1]) + (row[2] * local[2]) + row[3];
          row_misses += (std::fabs(expected - moved) > 1e-3f) ? 1 : 0;
        }
        if (!control) {
          const uint32_t halves = std::bit_cast<uint32_t>(ours[(vertex * 4) + 3]);
          uv_misses += Near(HalfValue(halves & 0xFFFF), local[3], 2e-3f) ? 0 : 1;
          uv_misses += Near(HalfValue(halves >> 16), local[7], 2e-3f) ? 0 : 1;
        }
      }
    }
  }
  CHECK(plant_values == 16 * 8 * 3 && plant_misses == 0 && uv_misses == 0 && row_misses == 0 && plant_control > 0,
        "campaign plants: %d values, %d misses, %d UV, %d rows, CONTROL %d differ", plant_values, plant_misses, uv_misses, row_misses, plant_control);
  std::printf("campaign plants: rt_capture_campaign_vegetation against 84797031, %d values, %d misses, UV %d misses; rows %d misses; CONTROL "
              "camera above: %d differ\n",
              plant_values, plant_misses, uv_misses, row_misses, plant_control);
}

// The point light shaders' inputs (VS B5B5BFA4's outputs): a full-screen triangle with the light's colour (POSITION1) and
// place and reach (POSITION2) from b0.
static ComPtr<ID3D11VertexShader> light_vertex;

// A point light shader's bytes drawn over a 4 x 4 G-buffer (each pixel its own normal, albedo, specular and depth; the
// camera's inverse view-projection identity), its constants bound by name as the game's bytes (`game`: the build strips
// ours of reflection) name them (g_hdr_on 1, gamma 1, the viewport offset 0 / scale 1); nothing at t42 / b9.
static std::vector<Float4> DrawLight(std::span<const uint8_t> code, std::span<const uint8_t> game, const std::array<float, 8>& light, uint32_t seed) {
  ComPtr<ID3D11PixelShader> shader;
  if (FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, shader.GetAddressOf()))) return {};
  ComPtr<ID3D11ShaderReflection> reflection;
  if (FAILED(D3DReflect(game.data(), game.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(reflection.GetAddressOf())))) return {};
  std::array<float, 40 * 4> camera = {};
  for (size_t row = 0; row < 4; ++row) camera[(21 + row) * 4 + row] = 1.f;
  camera[2] = -3.f;  // the camera behind
  camera[27 * 4 + 0] = 4.f;
  camera[27 * 4 + 1] = 4.f;
  camera[27 * 4 + 2] = 0.25f;
  camera[27 * 4 + 3] = 0.25f;
  const std::array<float, 4> colorimetry = {0.f, 1.f, 1.f, 0.f};
  std::array<float, 18 * 4> lighting = {};
  lighting[44] = 1.f;  // g_hdr_on
  const std::array<float, 4> viewport = {0.f, 0.f, 1.f, 1.f};
  std::vector<Float4> gbuffer[4];
  for (UINT pixel = 0; pixel < 16; ++pixel) {
    seed = seed * 1664525u + 1013904223u;
    const auto next = [&seed] {
      seed = seed * 1664525u + 1013904223u;
      return static_cast<float>(seed >> 8) / 16777216.f;
    };
    gbuffer[0].push_back({next(), next(), 0.f, 0.f});
    gbuffer[1].push_back({next(), next(), next(), 0.f});
    gbuffer[2].push_back({next() * 0.2f, next() * 0.2f, next() * 0.2f, static_cast<float>(pixel % 4) / 255.f});
    gbuffer[3].push_back({0.2f + (next() * 0.6f), 0.f, 0.f, 0.f});
  }
  std::vector<ComPtr<ID3D11Buffer>> buffers;
  std::vector<ComPtr<ID3D11ShaderResourceView>> views;
  D3D11_SHADER_DESC desc = {};
  reflection->GetDesc(&desc);
  for (UINT index = 0; index < desc.BoundResources; ++index) {
    D3D11_SHADER_INPUT_BIND_DESC bind = {};
    reflection->GetResourceBindingDesc(index, &bind);
    const std::string name = bind.Name;
    if (bind.Type == D3D_SIT_CBUFFER) {
      D3D11_SHADER_BUFFER_DESC buffer_desc = {};
      reflection->GetConstantBufferByName(bind.Name)->GetDesc(&buffer_desc);
      std::vector<uint8_t> data((buffer_desc.Size + 15) & ~15u);
      const auto fill = [&](const void* source, size_t bytes) { std::memcpy(data.data(), source, std::min(bytes, data.size())); };
      if (name == "camera") fill(camera.data(), sizeof(camera));
      if (name == "colorimetry_VS_PS") fill(colorimetry.data(), sizeof(colorimetry));
      if (name == "lighting_VS_PS") fill(lighting.data(), sizeof(lighting));
      if (name == "dynamic_light_PS") fill(viewport.data(), sizeof(viewport));
      buffers.push_back(Constants(data.data(), static_cast<UINT>(data.size())));
      context->PSSetConstantBuffers(bind.BindPoint, 1, buffers.back().GetAddressOf());
    } else if (bind.Type == D3D_SIT_TEXTURE && name.starts_with("gbuffer_channel_")) {
      views.push_back(View(4, 4, gbuffer[name[16] - '1']));
      context->PSSetShaderResources(bind.BindPoint, 1, views.back().GetAddressOf());
    }
  }
  const auto light_constants = Constants(light.data(), sizeof(light));
  const auto target = Texture(4, 4, nullptr, D3D11_BIND_RENDER_TARGET);
  ComPtr<ID3D11RenderTargetView> rtv;
  device->CreateRenderTargetView(target.Get(), nullptr, rtv.GetAddressOf());
  context->VSSetShader(light_vertex.Get(), nullptr, 0);
  context->VSSetConstantBuffers(0, 1, light_constants.GetAddressOf());
  context->PSSetShader(shader.Get(), nullptr, 0);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  const D3D11_VIEWPORT viewport_4 = {.Width = 4.f, .Height = 4.f, .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport_4);
  context->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);
  context->Draw(3, 0);
  context->ClearState();
  return Read(target.Get());
}

static void TestPointLights(const std::string& root, const std::string& dump) {
  const auto vertex = CompileText("cbuffer light : register(b0) { float4 colour; float4 place; };"
                                  "void main(uint id : SV_VertexID, out float4 position : SV_Position, out float4 uv : TEXCOORD0,"
                                  " out float4 light_colour : POSITION1, out float4 light_place : POSITION2) {"
                                  " const float2 corner = float2((id << 1) & 2, id & 2); position = float4(corner * float2(2, -2) + float2(-1, 1), 0, 1);"
                                  " uv = 0; light_colour = colour; light_place = place; }",
                                  "light", "main", "vs_5_0");
  device->CreateVertexShader(vertex->GetBufferPointer(), vertex->GetBufferSize(), nullptr, light_vertex.GetAddressOf());
  const std::string embed = root + "/build/twwarhammer.include/embed/";
  int compared = 0;
  int misses = 0;
  int lit = 0;
  int control = 0;
  float largest = 0.f;
  for (const uint32_t hash : {0xD0C67938u, 0x5D1695BCu}) {
    const auto game = GameBytes(dump, hash);
    char name[32];
    std::snprintf(name, sizeof(name), "0x%08X.cso", hash);
    const auto ours = Bytes(embed + name);
    const auto other = GameBytes(dump, hash == 0xD0C67938u ? 0x5D1695BCu : 0xD0C67938u);
    for (uint32_t run = 0; run < 8; ++run) {
      // A light 1-3 m from the pixels (their world (-0.75..0.75, -0.75..0.75, 0.2..0.8)), reach 2-6 m, colour as ATN's torches.
      const float turn = static_cast<float>(run) * 0.8f;
      const std::array<float, 8> light = {15000.f, 5764.7f, 1529.4f, 1.f, std::sin(turn), std::cos(turn), -0.5f - (0.25f * static_cast<float>(run % 3)),
                                          2.f + (0.5f * static_cast<float>(run))};
      const auto expected = DrawLight(game, game, light, run);
      const auto got = DrawLight(ours, game, light, run);
      const auto falloff = DrawLight(other, other, light, run);
      CHECK(expected.size() == 16 && got.size() == 16 && falloff.size() == 16, "%08X: the draws", hash);
      if (expected.size() != 16 || got.size() != 16 || falloff.size() != 16) return;
      for (size_t pixel = 0; pixel < 16; ++pixel) {
        for (size_t channel = 0; channel < 4; ++channel) {
          ++compared;
          const float difference = std::fabs(expected[pixel][channel] - got[pixel][channel]);
          largest = std::max(largest, difference);
          if (!Near(expected[pixel][channel], got[pixel][channel], 1e-4f) && ++misses <= 4) {
            std::printf("  %08X light %u pixel %zu channel %zu: the game's %.7g, ours %.7g\n", hash, run, pixel, channel, expected[pixel][channel],
                        got[pixel][channel]);
          }
          lit += (channel < 3 && expected[pixel][channel] > 0.f) ? 1 : 0;
          control += Near(expected[pixel][channel], falloff[pixel][channel], 1e-3f) ? 0 : 1;
        }
      }
    }
  }
  CHECK(misses == 0 && lit > compared / 8 && control > 0, "point lights: %d values, %d misses, %d lit, CONTROL %d differ", compared, misses, lit,
        control);
  std::printf("point lights: pointlight00 / 01 (nothing at t42) against D0C67938 / 5D1695BC, %d values, %d misses (largest %.3g), %d lit; CONTROL the "
              "other falloff: %d differ\n",
              compared, misses, largest, lit, control);
}

// The forward readers' constants by name (the game's: shadowmap_PS, camera, lighting_VS_PS, shroud_PS), from `at`
// floats into the variable: each cascade the whole 4 x 4 atlas at depth 0.5 / w (w = 1 + (x + y + z) / 2: a symmetric
// matrix, the same in either layout), the first split up to 1e6 (the cascade at any depth 0), no bias or fade; no clip
// rectangle, cloud shadow or shroud.
struct NamedConstant {
  const char* name;
  UINT at;
  std::vector<float> values;
};
static const std::vector<float> SPLIT_MATRIX = {0.f, 0.f, 0.f, 0.5f, 0.f, 0.f, 0.f, 0.5f, 0.f, 0.f, 0.f, 0.5f, 0.5f, 0.5f, 0.5f, 1.f};
static const std::vector<NamedConstant> FORWARD_CONSTANTS = {
    {"g_vHardShadowBufferSize", 0, {4.f, 4.f, 0.25f, 0.25f}},
    {"g_amHardSplit", 0, SPLIT_MATRIX},
    {"g_amHardSplit", 16, SPLIT_MATRIX},
    {"g_amHardSplit", 32, SPLIT_MATRIX},
    {"g_amHardSplit", 48, SPLIT_MATRIX},
    {"g_fFadeRange", 0, {0.1f, 0.1f}},
    {"g_sample_bias", 0, {0.f}},
    {"g_iSplitCount", 0, {4.f}},
    {"g_split_distances", 0, {0.f}},
    {"g_split_distances", 4, {1e6f}},
    {"g_split_distances", 8, {1e6f}},
    {"g_split_distances", 12, {1e6f}},
    {"g_split_distances", 16, {1e6f}},
    {"g_split_uv_texture_bounds", 0, {0.f, 0.f, 1.f, 1.f, 0.f, 0.f, 1.f, 1.f, 0.f, 0.f, 1.f, 1.f, 0.f, 0.f, 1.f, 1.f}},
    {"g_clip_rect", 0, {-1e30f, -1e30f, 1e30f, 1e30f}},
    {"g_cloud_shadow_lerp", 0, {0.f}},
    {"g_shroud_enabled", 0, {0.f}},
};

struct ForwardScene {
  float fill = 0.5f;
  float sun = 1.f;         // sun_direction (sun, sun, sun) / sqrt 3 (the readers differ in which way it points)
  bool glint = false;      // the camera far along (1, 1, 0) and the sun along -(1, 1, 0): a +x normal reflects it (the battle
                           // water's sun glint, its only shadowed light)
  float height = 0.f;      // added to every float input's y (the battle water's world place above its ground)
  float input_w = 1.f;     // every float input's w (the leaves' fade)
  bool flat = false;       // every float input's y the same at every pixel (no ramp)
  float ground = NAN;      // inv_view_projection's rows 1 and 3: the depth buffer's world y (NaN: the fill)
  float scatter = -1.f;    // g_sea_bed_light_scatter's 4 dwords (< 0: the fill)
  float atlas = 1.f;       // the shadow map's depth
  float occlusion = -1.f;  // t49 (< 0: unbound)
  float caustics = -1.f;   // t51 (< 0: unbound)
  std::vector<NamedConstant> constants = {};                // after FORWARD_CONSTANTS, by name
  std::vector<std::pair<std::string, Float4>> textures = {};  // 2D textures by name: uniform
  const ShaderInjectData* injection = nullptr;               // cb13 (nullptr: unbound)
  UINT atlas_size = 4;                                       // the shadow map's width and height (1: Warhammer's far-plane stand-in)
  int comparison_slot = -1;                                  // a point comparison sampler with `comparison` there (< 0: none)
  D3D11_COMPARISON_FUNC comparison = D3D11_COMPARISON_ALWAYS;
  int clamp_slot = -1;  // atlas_far_plane.hpp's point CLAMP sampler (no comparison) there (< 0: none)
  int cut_out_slot = -1;           // part 38: TEXCOORD1 the view's uv (a texel a pixel), this slot's texture's alpha CUT_OUT_ALPHA
  bool cut_out_elsewhere = false;  // ... every other 2D texture's instead, this slot's 1
  float clear = 0.f;               // every target before the draw
};

// Part 38's alpha of texel (x, y): (x + y) % 4.
constexpr std::array<float, 4> CUT_OUT_ALPHA = {0.1f, 0.55f, 0.45f, 0.9f};

// A forward pixel shader's bytes drawn over 4 x 4 pixels: its inputs from a vertex shader made from its input signature
// (floats pixel-varying values, integers 0), every resource it binds by reflection (`layout`: the game's bytes) filled
// with `scene.fill` (2D textures 4 x 4, cubes, arrays; structured buffers 16 elements: the particles' first 4 uints
// m_behaviour_mask receive shadows 0x40000 and lit 0x80000, the other flags 0) but FORWARD_CONSTANTS and sun_direction,
// its comparison samplers LESS_EQUAL, the others
// linear; its shadow map (a name with ShadowBuffer) all `scene.atlas`; t49 `scene.occlusion`. Every target it writes.
static std::vector<Float4> DrawForward(std::span<const uint8_t> code, std::span<const uint8_t> layout, const ForwardScene& scene) {
  const float fill = scene.fill;
  ComPtr<ID3D11ShaderReflection> reflection;
  if (FAILED(D3DReflect(layout.data(), layout.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(reflection.GetAddressOf())))) return {};
  D3D11_SHADER_DESC desc = {};
  reflection->GetDesc(&desc);
  std::string vertex = "void main(uint id : SV_VertexID";
  std::string body = " const float2 corner = float2((id << 1) & 2, id & 2); position = float4(corner * float2(2, -2) + float2(-1, 1), 0, 1);";
  for (UINT index = 0; index < desc.InputParameters; ++index) {
    D3D11_SIGNATURE_PARAMETER_DESC input = {};
    reflection->GetInputParameterDesc(index, &input);
    if (input.SystemValueType == D3D_NAME_POSITION) {
      vertex += ", out float4 position : SV_Position";
      continue;
    }
    if (input.SystemValueType != D3D_NAME_UNDEFINED) continue;
    const std::string name = "v" + std::to_string(index);
    const bool integer = input.ComponentType != D3D_REGISTER_COMPONENT_FLOAT32;
    if (scene.cut_out_slot >= 0 && std::strcmp(input.SemanticName, "TEXCOORD") == 0 && input.SemanticIndex == 1) {
      vertex += ", out float4 " + name + " : TEXCOORD1";
      body += " " + name + " = float4(corner, " + std::to_string(scene.input_w) + ", " + std::to_string(scene.input_w) + ");";
      continue;
    }
    vertex += std::string(", out ") + (input.ComponentType == D3D_REGISTER_COMPONENT_SINT32 ? "int4 " : (integer ? "uint4 " : "float4 ")) + name + " : " + input.SemanticName + std::to_string(input.SemanticIndex);
    body += " " + name + (integer ? " = 0;" : " = float4(corner.x * 0.31 + " + std::to_string(0.13f * static_cast<float>(index)) + ", corner.y * " +
                                                    (scene.flat ? "0" : "0.27") + " + 0.2, " +
                                                    std::to_string(0.5f + (0.05f * static_cast<float>(index))) + ", " + std::to_string(scene.input_w) +
                                                    ") + float4(0, " +
                                                    std::to_string(scene.height) + ", 0, 0);");
  }
  // The same vertex shader for every scene of a shader that moves no input.
  static std::map<std::string, ComPtr<ID3DBlob>> vertex_codes;
  auto& vertex_code = vertex_codes[vertex + ") {" + body + " }"];
  if (vertex_code == nullptr) vertex_code = CompileText(vertex + ") {" + body + " }", "forward vertex", "main", "vs_5_0");
  ComPtr<ID3D11VertexShader> vertex_shader;
  ComPtr<ID3D11PixelShader> pixel_shader;
  device->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, vertex_shader.GetAddressOf());
  if (FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, pixel_shader.GetAddressOf()))) return {};
  std::vector<ComPtr<ID3D11Buffer>> buffers;
  std::vector<ComPtr<ID3D11ShaderResourceView>> views;
  std::vector<ComPtr<ID3D11SamplerState>> samplers;
  for (UINT index = 0; index < desc.BoundResources; ++index) {
    D3D11_SHADER_INPUT_BIND_DESC bind = {};
    reflection->GetResourceBindingDesc(index, &bind);
    const std::string name = bind.Name;
    if (bind.Type == D3D_SIT_CBUFFER) {
      auto* constants = reflection->GetConstantBufferByName(bind.Name);
      D3D11_SHADER_BUFFER_DESC buffer_desc = {};
      constants->GetDesc(&buffer_desc);
      std::vector<float> data(((buffer_desc.Size + 15) & ~15u) / 4, fill);
      for (UINT variable = 0; variable < buffer_desc.Variables; ++variable) {
        D3D11_SHADER_VARIABLE_DESC variable_desc = {};
        constants->GetVariableByIndex(variable)->GetDesc(&variable_desc);
        for (const auto& constants : {std::cref(FORWARD_CONSTANTS), std::cref(scene.constants)}) {
          for (const auto& constant : constants.get()) {
            const size_t at = (variable_desc.StartOffset / 4) + constant.at;
            if (std::strcmp(constant.name, variable_desc.Name) == 0 && at + constant.values.size() <= data.size()) {
              std::ranges::copy(constant.values, data.begin() + static_cast<ptrdiff_t>(at));
            }
          }
        }
        const auto at = data.begin() + static_cast<ptrdiff_t>(variable_desc.StartOffset / 4);
        if (std::strcmp(variable_desc.Name, "sun_direction") == 0) {
          std::fill_n(at, 3, scene.sun * 0.57735027f);
          if (scene.glint) std::ranges::copy(std::array{-0.70710678f, -0.70710678f, 0.f}, at);
        }
        if (std::strcmp(variable_desc.Name, "camera_position") == 0 && scene.glint) std::ranges::copy(std::array{707.f, 707.f, 0.f}, at);
        if (std::strcmp(variable_desc.Name, "inv_view_projection") == 0 && !std::isnan(scene.ground)) {
          std::ranges::copy(std::array{0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, scene.ground, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 0.f, 1.f}, at);
        }
        if (std::strcmp(variable_desc.Name, "g_sea_bed_light_scatter") == 0 && scene.scatter >= 0.f) std::fill_n(at, 4, scene.scatter);
      }
      buffers.push_back(Constants(data.data(), static_cast<UINT>(data.size() * 4)));
      context->PSSetConstantBuffers(bind.BindPoint, 1, buffers.back().GetAddressOf());
    } else if (bind.Type == D3D_SIT_SAMPLER) {
      const bool comparison = (bind.uFlags & D3D_SIF_COMPARISON_SAMPLER) != 0;
      const D3D11_SAMPLER_DESC sampler = {.Filter = comparison ? D3D11_FILTER_COMPARISON_MIN_MAG_MIP_POINT : D3D11_FILTER_MIN_MAG_MIP_LINEAR,
                                          .AddressU = D3D11_TEXTURE_ADDRESS_WRAP, .AddressV = D3D11_TEXTURE_ADDRESS_WRAP, .AddressW = D3D11_TEXTURE_ADDRESS_WRAP,
                                          .ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL, .MaxLOD = D3D11_FLOAT32_MAX};
      samplers.emplace_back();
      device->CreateSamplerState(&sampler, samplers.back().GetAddressOf());
      context->PSSetSamplers(bind.BindPoint, 1, samplers.back().GetAddressOf());
    } else if (bind.Type == D3D_SIT_STRUCTURED) {
      // bind.NumSamples: its stride.
      std::vector<float> elements(16 * bind.NumSamples / 4, fill);
      for (size_t element = 0; element < 16; ++element) {
        const std::array<uint32_t, 4> flags = {0x40000 | 0x80000, 0, 0, 0};
        std::memcpy(&elements[element * bind.NumSamples / 4], flags.data(), sizeof(flags));
      }
      const D3D11_BUFFER_DESC buffer_desc = {.ByteWidth = static_cast<UINT>(elements.size() * 4), .Usage = D3D11_USAGE_DEFAULT,
                                             .BindFlags = D3D11_BIND_SHADER_RESOURCE, .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED,
                                             .StructureByteStride = bind.NumSamples};
      const D3D11_SUBRESOURCE_DATA buffer_data = {.pSysMem = elements.data()};
      ComPtr<ID3D11Buffer> buffer;
      device->CreateBuffer(&buffer_desc, &buffer_data, buffer.GetAddressOf());
      views.emplace_back();
      device->CreateShaderResourceView(buffer.Get(), nullptr, views.back().GetAddressOf());
      context->PSSetShaderResources(bind.BindPoint, 1, views.back().GetAddressOf());
    } else if (bind.Type == D3D_SIT_TEXTURE && name.find("ShadowBuffer") != std::string::npos) {
      // The atlas as the game's: one R32 float (comparisons need it).
      const std::vector<float> depths(static_cast<size_t>(scene.atlas_size) * scene.atlas_size, scene.atlas);
      const D3D11_TEXTURE2D_DESC atlas_desc = {.Width = scene.atlas_size, .Height = scene.atlas_size, .MipLevels = 1, .ArraySize = 1,
                                               .Format = DXGI_FORMAT_R32_FLOAT, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                               .BindFlags = D3D11_BIND_SHADER_RESOURCE};
      const D3D11_SUBRESOURCE_DATA atlas_data = {.pSysMem = depths.data(), .SysMemPitch = 4 * scene.atlas_size};
      ComPtr<ID3D11Texture2D> texture;
      device->CreateTexture2D(&atlas_desc, &atlas_data, texture.GetAddressOf());
      views.emplace_back();
      device->CreateShaderResourceView(texture.Get(), nullptr, views.back().GetAddressOf());
      context->PSSetShaderResources(bind.BindPoint, 1, views.back().GetAddressOf());
    } else if (const auto uniform = std::ranges::find(scene.textures, name, &std::pair<std::string, Float4>::first);
               bind.Type == D3D_SIT_TEXTURE && bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2D && uniform != scene.textures.end()) {
      views.push_back(View(4, 4, std::vector<Float4>(16, uniform->second)));
      context->PSSetShaderResources(bind.BindPoint, 1, views.back().GetAddressOf());
    } else if (bind.Type == D3D_SIT_TEXTURE) {
      std::vector<Float4> texels(16 * 6);
      for (size_t texel = 0; texel < texels.size(); ++texel) {
        const float vary = 0.05f * static_cast<float>(texel % 7);
        texels[texel] = {fill + vary, fill, fill - vary, 1.f};
        if (scene.cut_out_slot >= 0 && (static_cast<int>(bind.BindPoint) == scene.cut_out_slot) != scene.cut_out_elsewhere) {
          texels[texel][3] = CUT_OUT_ALPHA[((texel % 4) + (texel / 4)) % 4];
        }
      }
      const bool cube = bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBE || bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBEARRAY;
      const bool array = bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DARRAY;
      if (!cube && !array && bind.Dimension != D3D_SRV_DIMENSION_TEXTURE2D) continue;
      const auto texture = Texture(4, 4, texels.data(), D3D11_BIND_SHADER_RESOURCE, (cube || array) ? 6 : 1, cube ? D3D11_RESOURCE_MISC_TEXTURECUBE : 0);
      D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .ViewDimension = bind.Dimension};
      if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2D) view_desc.Texture2D = {0, 1};
      if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DARRAY) view_desc.Texture2DArray = {0, 1, 0, 6};
      if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBE) view_desc.TextureCube = {0, 1};
      if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBEARRAY) view_desc.TextureCubeArray = {0, 1, 0, 1};
      views.emplace_back();
      device->CreateShaderResourceView(texture.Get(), &view_desc, views.back().GetAddressOf());
      context->PSSetShaderResources(bind.BindPoint, 1, views.back().GetAddressOf());
    }
  }
  if (scene.occlusion >= 0.f) {
    views.push_back(View(4, 4, std::vector<Float4>(16, Float4{scene.occlusion, scene.occlusion, scene.occlusion, scene.occlusion})));
    context->PSSetShaderResources(49, 1, views.back().GetAddressOf());
  }
  // As twattila/sun_replace_maps.hpp (point: each comparison exactly 0 or 1) and atlas_far_plane.hpp make them.
  for (const auto& [slot, compare] : {std::pair{scene.comparison_slot, true}, std::pair{scene.clamp_slot, false}}) {
    if (slot < 0) continue;
    const D3D11_SAMPLER_DESC sampler = {.Filter = compare ? D3D11_FILTER_COMPARISON_MIN_MAG_MIP_POINT : D3D11_FILTER_MIN_MAG_MIP_POINT,
                                        .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                        .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .ComparisonFunc = compare ? scene.comparison : D3D11_COMPARISON_NEVER,
                                        .MaxLOD = D3D11_FLOAT32_MAX};
    samplers.emplace_back();
    device->CreateSamplerState(&sampler, samplers.back().GetAddressOf());
    context->PSSetSamplers(static_cast<UINT>(slot), 1, samplers.back().GetAddressOf());
  }
  if (scene.caustics >= 0.f) {
    views.push_back(View(4, 4, std::vector<Float4>(16, Float4{scene.caustics, scene.caustics, scene.caustics, scene.caustics})));
    context->PSSetShaderResources(water_patch::WATER_CAUSTICS_SLOT, 1, views.back().GetAddressOf());
  }
  if (scene.injection != nullptr) {
    std::vector<uint8_t> injection_bytes((sizeof(ShaderInjectData) + 15) & ~size_t{15});
    std::memcpy(injection_bytes.data(), scene.injection, sizeof(ShaderInjectData));
    buffers.push_back(Constants(injection_bytes.data(), static_cast<UINT>(injection_bytes.size())));
    context->PSSetConstantBuffers(13, 1, buffers.back().GetAddressOf());
  }
  std::vector<ComPtr<ID3D11Texture2D>> targets;
  std::vector<ID3D11RenderTargetView*> rtvs;
  for (UINT index = 0; index < desc.OutputParameters; ++index) {
    D3D11_SIGNATURE_PARAMETER_DESC output = {};
    reflection->GetOutputParameterDesc(index, &output);
    // The selection ids' whole numbers stay unbound (a float target under them drops the draw).
    if (output.SystemValueType != D3D_NAME_TARGET || output.ComponentType != D3D_REGISTER_COMPONENT_FLOAT32) continue;
    targets.push_back(Texture(4, 4, nullptr, D3D11_BIND_RENDER_TARGET));
    rtvs.resize(std::max<size_t>(rtvs.size(), output.SemanticIndex + 1), nullptr);
    device->CreateRenderTargetView(targets.back().Get(), nullptr, &rtvs[output.SemanticIndex]);
  }
  context->VSSetShader(vertex_shader.Get(), nullptr, 0);
  context->PSSetShader(pixel_shader.Get(), nullptr, 0);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  const D3D11_VIEWPORT viewport = {.Width = 4.f, .Height = 4.f, .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  for (auto* rtv : rtvs) {
    if (rtv != nullptr) context->ClearRenderTargetView(rtv, std::array{scene.clear, scene.clear, scene.clear, scene.clear}.data());
  }
  context->OMSetRenderTargets(static_cast<UINT>(rtvs.size()), rtvs.data(), nullptr);
  context->Draw(3, 0);
  context->ClearState();
  for (auto* rtv : rtvs) {
    if (rtv != nullptr) rtv->Release();
  }
  std::vector<Float4> texels;
  for (const auto& target : targets) {
    const auto read = Read(target.Get());
    texels.insert(texels.end(), read.begin(), read.end());
  }
  return texels;
}

// The hashes of a game's `list_name` (its addon.cpp: a list of numbers).
static std::vector<uint32_t> ListedHashes(const std::string& games, const std::string& game, const std::string& list_name) {
  const std::string text = ReadText(games + "/" + game + "/addon.cpp");
  std::smatch listed;
  std::vector<uint32_t> hashes;
  if (!std::regex_search(text, listed, std::regex(list_name + R"( = \{([^}]*)\})"))) return hashes;
  const std::string list = listed[1].str();
  const std::regex hash(R"(0x([0-9A-F]{8}))");
  for (auto found = std::sregex_iterator(list.begin(), list.end(), hash); found != std::sregex_iterator(); ++found) {
    hashes.push_back(static_cast<uint32_t>(std::stoul((*found)[1].str(), nullptr, 16)));
  }
  return hashes;
}

static void TestForwardShadows(const std::string& games, const std::string& dump, const std::string& game_name, size_t readers) {
  const auto same_bits = [](const std::vector<Float4>& a, const std::vector<Float4>& b) {
    return !a.empty() && a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(Float4)) == 0;
  };
  int patched = 0;
  int identical = 0;
  int failing_same = 0;
  int controls = 0;
  const auto hashes = ListedHashes(games, game_name, "SHADOW_READER_SHADERS");
  for (const uint32_t hash : hashes) {
    const auto game = GameBytes(dump, hash);
    const auto ours = ambient_patch::Patch(game, true, 1, true, true);
    if (game.empty() || ours.empty()) {
      std::printf("  %08X: %s\n", hash, game.empty() ? "no bytes" : "not patched");
      continue;
    }
    ++patched;
    // The scene that reaches its shadow (the atlas's value changes its output): the first of these fills, suns, glints,
    // heights.
    ForwardScene lit = {.fill = -1.f};
    for (const float height : {0.f, 4.f}) {
      for (const bool glint : {false, true}) {
        for (const float fill : {0.5f, 0.25f, 1.f, 0.1f}) {
          for (const float sun : {1.f, -1.f}) {
            const ForwardScene scene = {.fill = fill, .sun = sun, .glint = glint, .height = height, .atlas = 0.f};
            ForwardScene other = scene;
            other.atlas = 1.f;
            if (lit.fill < 0.f && !same_bits(DrawForward(game, game, scene), DrawForward(game, game, other))) lit = other;
          }
        }
      }
    }
    if (lit.fill < 0.f) {
      std::printf("  %08X: no fill reaches its shadow\n", hash);
      continue;
    }
    ++controls;
    ForwardScene shadowed = lit;
    shadowed.atlas = 0.f;
    ForwardScene blocked_by_rays = lit;
    blocked_by_rays.occlusion = 1.f;
    const bool same = same_bits(DrawForward(ours, game, lit), DrawForward(game, game, lit))
                      && same_bits(DrawForward(ours, game, shadowed), DrawForward(game, game, shadowed));
    const bool blocked = same_bits(DrawForward(ours, game, blocked_by_rays), DrawForward(game, game, shadowed));
    identical += same ? 1 : 0;
    failing_same += blocked ? 1 : 0;
    std::printf("  %08X (fill %g, sun %g%s, height %g): t49 unbound %s; t49 = 1 over a lit map %s every comparison failing\n", hash, lit.fill,
                lit.sun, lit.glint ? ", glint" : "", lit.height, same ? "bit-identical" : "DIFFERS", blocked ? "equals" : "DIFFERS from");
  }
  const int count = static_cast<int>(readers);
  CHECK(hashes.size() == readers && patched == count && controls == count && identical == count && failing_same == count,
        "%s forward shadows: %zu listed, %d patched, %d controls, %d identical, %d blocked", game_name.c_str(), hashes.size(), patched, controls, identical,
        failing_same);
  std::printf("%s forward shadows: %d of %zu patched; t49 unbound bit-identical %d, t49 = 1 equal to every comparison failing %d; CONTROL the map's value "
              "changes the game's output in %d\n",
              game_name.c_str(), patched, readers, identical, failing_same, controls);
}

// RunGuides' camera at b0 (anti_aliasing.hpp GuidesCamera): inverse view-projection identity, the camera at z 3, the 4 x 4's
// inverse size. Texel (1, 1)'s ray meets z 0.5 at (-0.25, 0.25).
constexpr std::array<float, 3> GUIDES_CAMERA_POSITION = {0.f, 0.f, 3.f};
constexpr std::array<float, 3> GUIDES_TEXEL_ON_RAY = {-0.25f, 0.25f, 0.5f};

// The guides' four outputs (diffuse albedo, specular albedo, normal, roughness) for one G-buffer texel, as
// anti_aliasing.hpp binds them: t0-t2 channels 1-3, u0-u3 (unorm 16-bit, float, unorm 16-bit) of 4 x 4, b0 the camera.
static std::array<Float4, 4> RunGuides(ID3D11ComputeShader* shader, const SunScene& scene, float water_roughness = 0.f) {
  const std::array<ComPtr<ID3D11ShaderResourceView>, 3> channels = {
      View(4, 4, std::vector<Float4>(16, Float4{scene.normal[0], scene.normal[1], scene.gloss, 0.f})),
      View(4, 4, std::vector<Float4>(16, Float4{scene.albedo, scene.albedo, scene.albedo, 0.f})),
      View(4, 4, std::vector<Float4>(16, Float4{scene.specular, scene.specular, scene.specular, scene.flags / 255.f}))};
  std::array<float, 24> guides_camera = {};
  for (size_t row = 0; row < 4; ++row) guides_camera[(row * 4) + row] = 1.f;
  std::copy(GUIDES_CAMERA_POSITION.begin(), GUIDES_CAMERA_POSITION.end(), guides_camera.begin() + 16);
  guides_camera[20] = 0.25f;  // the inverse render size
  guides_camera[21] = 0.25f;
  guides_camera[22] = water_roughness;
  const auto camera_buffer = Constants(guides_camera.data(), sizeof(guides_camera));
  constexpr std::array<DXGI_FORMAT, 4> FORMATS = {DXGI_FORMAT_R16G16B16A16_UNORM, DXGI_FORMAT_R16G16B16A16_UNORM, DXGI_FORMAT_R32G32B32A32_FLOAT,
                                                  DXGI_FORMAT_R16_UNORM};
  std::array<ComPtr<ID3D11Texture2D>, 4> targets;
  std::array<ComPtr<ID3D11UnorderedAccessView>, 4> uavs;
  for (size_t index = 0; index < 4; ++index) {
    const D3D11_TEXTURE2D_DESC desc = {.Width = 4, .Height = 4, .MipLevels = 1, .ArraySize = 1, .Format = FORMATS[index], .SampleDesc = {.Count = 1},
                                       .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS};
    device->CreateTexture2D(&desc, nullptr, targets[index].GetAddressOf());
    device->CreateUnorderedAccessView(targets[index].Get(), nullptr, uavs[index].GetAddressOf());
  }
  std::array<ID3D11ShaderResourceView*, 3> views = {channels[0].Get(), channels[1].Get(), channels[2].Get()};
  std::array<ID3D11UnorderedAccessView*, 4> unordered = {uavs[0].Get(), uavs[1].Get(), uavs[2].Get(), uavs[3].Get()};
  context->CSSetShader(shader, nullptr, 0);
  context->CSSetConstantBuffers(0, 1, camera_buffer.GetAddressOf());
  context->CSSetShaderResources(0, 3, views.data());
  context->CSSetUnorderedAccessViews(0, 4, unordered.data(), nullptr);
  context->Dispatch(1, 1, 1);
  context->ClearState();
  // Texel (1, 1) of each, as floats.
  std::array<Float4, 4> texel = {};
  for (size_t index = 0; index < 4; ++index) {
    D3D11_TEXTURE2D_DESC desc = {};
    targets[index]->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf());
    context->CopyResource(staging.Get(), targets[index].Get());
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
    const uint8_t* row = static_cast<const uint8_t*>(mapped.pData) + mapped.RowPitch;
    if (FORMATS[index] == DXGI_FORMAT_R32G32B32A32_FLOAT) {
      std::memcpy(texel[index].data(), row + 16, 16);
    } else {
      const size_t components = (FORMATS[index] == DXGI_FORMAT_R16_UNORM) ? 1 : 4;
      for (size_t component = 0; component < components; ++component) {
        uint16_t value = 0;
        std::memcpy(&value, row + (components * 2) + (component * 2), 2);
        texel[index][component] = static_cast<float>(value) / 65535.f;
      }
    }
    context->Unmap(staging.Get(), 0);
  }
  return texel;
}

// CONTROL: the default lobe's linear roughness for a gloss (rr_specular.hlsli ReflectAlphaOf's square root), traced here before.
static float LobeRoughness(float gloss) {
  return std::sqrt(0.0064f / std::max(gloss * gloss, 0.0625f));
}

// RrSpecularAlbedo itself (the file the guides include) at a given F0, roughness and NdotV.
static float ReferenceSpecularAlbedo(const std::string& games, float f0, float linear_roughness, float n_dot_v) {
  static const auto reference = ComputeShader("#include \"rr_specular.hlsli\"\n"
                                              "cbuffer inputs : register(b0) { float4 g_inputs; };\n"
                                              "RWTexture2D<float4> result : register(u0);\n"
                                              "[numthreads(1, 1, 1)] void main() { result[uint2(0, 0)] = float4(RrSpecularAlbedo(g_inputs.xxx, g_inputs.y, g_inputs.z), 0.f); }\n",
                                              games + "/twattila/rr_specular_reference.hlsl");
  const std::array<float, 4> inputs = {f0, linear_roughness, n_dot_v, 0.f};
  const auto buffer = Constants(inputs.data(), sizeof(inputs));
  const auto output = Texture(1, 1, nullptr, D3D11_BIND_UNORDERED_ACCESS);
  ComPtr<ID3D11UnorderedAccessView> uav;
  device->CreateUnorderedAccessView(output.Get(), nullptr, uav.GetAddressOf());
  context->CSSetShader(reference.Get(), nullptr, 0);
  context->CSSetConstantBuffers(0, 1, buffer.GetAddressOf());
  context->CSSetUnorderedAccessViews(0, 1, uav.GetAddressOf(), nullptr);
  context->Dispatch(1, 1, 1);
  context->ClearState();
  return Read(output.Get())[0][0];
}

// A world normal's NdotV at RunGuides' texel (1, 1).
static float GuidesNdotV(const std::array<float, 3>& world) {
  float dot = 0.f;
  float square = 0.f;
  for (size_t axis = 0; axis < 3; ++axis) {
    const float to_camera = GUIDES_CAMERA_POSITION[axis] - GUIDES_TEXEL_ON_RAY[axis];
    dot += world[axis] * to_camera;
    square += to_camera * to_camera;
  }
  return dot / std::sqrt(square);
}

constexpr float WATER_ROUGHNESS = 0.0300061f;  // aa_rr_guides' own without Softer Water Reflections

static void TestGuides(const std::string& games, const std::string& dump) {
  const auto bytes = GameBytes(dump, 0x230F2241);
  const std::string path = games + "/twwarhammer/aa_rr_guides.cs_5_0.hlsl";
  const auto guides = ComputeShader(ReadText(path), path);
  const std::string shared_path = games + "/twwarhammer2/aa_rr_guides.cs_5_0.hlsl";
  const std::string shared = ReadText(shared_path);
  const auto swapped = ComputeShader(Without(shared, "normal.xy * float2(", "normal.yx * float2("), shared_path);
  const auto no_specular = ComputeShader(Without(shared, "gbuffer_colour[id.xy].rgb * (1.f - specular)", "gbuffer_colour[id.xy].rgb"), shared_path);
  // Sun 1 along `axis` (the way to it), no ambient.
  const auto lit_from = [](size_t axis) {
    Lighting lighting;
    lighting.c[1 + axis] = -1.f;
    std::fill_n(lighting.c.begin() + 4, 3, 1.f);
    lighting.c[44] = 1.f;
    lighting.c[51] = 1.f;
    return lighting;
  };
  Lighting sky;
  for (size_t side = 0; side < 6; ++side) std::fill_n(sky.c.begin() + 8 + (side * 4), 3, 1.f);
  sky.c[44] = 1.f;
  sky.c[51] = 1.f;
  int normal_misses = 0;
  int albedo_misses = 0;
  int roughness_misses = 0;
  int swapped_differ = 0;
  int unspecular_differ = 0;
  float largest = 0.f;
  const std::array<std::array<float, 2>, 6> normals = {{{0.62f, 0.55f}, {0.71f, 0.6f}, {0.83f, 0.53f}, {0.58f, 0.7f}, {0.9f, 0.66f}, {0.66f, 0.72f}}};
  for (const auto& normal : normals) {
    std::array<float, 3> lit = {};
    for (size_t axis = 0; axis < 3; ++axis) lit[axis] = PerAlbedo(bytes, {.lighting = lit_from(axis), .normal = normal, .gloss = 0.3f})[0];
    const float length = std::sqrt((lit[0] * lit[0]) + (lit[1] * lit[1]) + (lit[2] * lit[2]));
    const auto ours = RunGuides(guides.Get(), {.albedo = 0.5f, .normal = normal, .gloss = 0.3f, .specular = 0.3f});
    for (size_t axis = 0; axis < 3; ++axis) {
      const float miss = std::fabs((lit[axis] / length) - ours[2][axis]);
      largest = std::max(largest, miss);
      normal_misses += (miss > 1e-4f) ? 1 : 0;
    }
    roughness_misses += (std::fabs(ours[3][0] - 0.7f) > 1e-4f) ? 1 : 0;
    const auto other = RunGuides(swapped.Get(), {.albedo = 0.5f, .normal = normal, .gloss = 0.3f, .specular = 0.3f});
    swapped_differ += (std::fabs(other[2][0] - ours[2][0]) + std::fabs(other[2][1] - ours[2][1]) > 1e-3f) ? 1 : 0;
    // The ambient per unit albedo with specular colour 0.3 over the one with 0: the game's (1 - specular colour).
    const float game_share = PerAlbedo(bytes, {.lighting = sky, .normal = normal, .specular = 0.3f})[0] / PerAlbedo(bytes, {.lighting = sky, .normal = normal})[0];
    albedo_misses += (std::fabs((ours[0][0] / 0.5f) - game_share) > 1e-3f) ? 1 : 0;
    const auto plain = RunGuides(no_specular.Get(), {.albedo = 0.5f, .normal = normal, .gloss = 0.3f, .specular = 0.3f});
    unspecular_differ += (std::fabs((plain[0][0] / 0.5f) - game_share) > 1e-2f) ? 1 : 0;
  }
  CHECK(normal_misses == 0 && albedo_misses == 0 && roughness_misses == 0, "RR guides: normal %d, diffuse albedo %d, roughness %d misses", normal_misses,
        albedo_misses, roughness_misses);
  CHECK(swapped_differ == 6 && unspecular_differ == 6, "RR guides CONTROLS: angles swapped %d, no specular colour %d of 6 differ", swapped_differ,
        unspecular_differ);
  std::printf("RR guides against 230F2241's decode, 6 normals: normal %d misses of 18 (largest %.3g), diffuse albedo %d, roughness %d misses; "
              "CONTROLS angles swapped %d, no specular colour %d of 6 differ\n",
              normal_misses, largest, albedo_misses, roughness_misses, swapped_differ, unspecular_differ);
}

static void TestThin(const std::string& dump) {
  const auto position_first = [&dump](uint32_t hash) {
    const auto code = GameBytes(dump, hash);
    ComPtr<ID3D11ShaderReflection> reflection;
    if (code.empty() || FAILED(D3DReflect(code.data(), code.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(reflection.GetAddressOf())))) {
      return false;
    }
    D3D11_SIGNATURE_PARAMETER_DESC output = {};
    reflection->GetOutputParameterDesc(0, &output);
    return output.SystemValueType == D3D_NAME_POSITION && output.Register == 0;
  };
  const bool banners = position_first(0xDBCC30FD) && position_first(0xE7F0D71A) && position_first(0xE4B46D0E) && position_first(0x52C2D565);
  const bool imposter = position_first(0x381E079E);
  const auto bytes = GameBytes(dump, 0x230F2241);
  const auto diffuse = [&bytes](float albedo) {
    return DrawGame(bytes, {.lighting = SunLighting({1.f, 1.f, 1.f, 0.f}, {}, 1.f), .albedo = albedo})[0];
  };
  const float low = (diffuse(0.3f) - diffuse(0.1f)) / 0.2f;
  const float high = (diffuse(0.9f) - diffuse(0.3f)) / 0.6f;
  CHECK(banners && !imposter, "thin: the banners' and sails' SV_Position first %d, CONTROL the imposter's %d", banners, imposter);
  CHECK(low > 0.f && Near(high / low, 1.f, 1e-4f), "thin: 230F2241's diffuse slopes %.8g, %.8g (linear: equal)", low, high);
  std::printf("Light Through Banners: DBCC30FD / E7F0D71A and the sails E4B46D0E / 52C2D565 output SV_Position first %s (CONTROL the imposter's %s); 230F2241's diffuse "
              "slopes %.8g / %.8g (ratio %.6f: linear, albedo_power 1)\n",
              banners ? "yes" : "NO", imposter ? "YES" : "no", low, high, high / low);
}

static void TestFoliage(const std::string& dump) {
  // Channel 3's alpha (target 2) at pixel 5 of a G-buffer shader drawn as part 8 draws it.
  const auto flags_written = [&dump](uint32_t hash) {
    const auto code = GameBytes(dump, hash);
    const auto texels = DrawForward(code, code, {.glint = true, .input_w = 0.f});
    return (texels.size() >= 48) ? texels[32 + 5][3] * 255.f : -1.f;
  };
  const float leaves = flags_written(0x744FDFF0);
  const float branches = flags_written(0x4CF47121);
  const auto bytes = GameBytes(dump, 0x230F2241);
  Lighting behind;
  behind.c[1] = 1.f;  // the sun shines along +x onto a +x normal: from behind
  std::fill_n(behind.c.begin() + 4, 3, 1.f);
  behind.c[44] = 1.f;
  behind.c[51] = 1.f;
  std::array<float, 4> through = {};
  constexpr std::array<float, 4> FLAGS = {128.f, 0.f, 64.f, 16.f};
  for (size_t index = 0; index < FLAGS.size(); ++index) through[index] = DrawGame(bytes, {.lighting = behind, .flags = FLAGS[index]})[0];
  CHECK(std::fabs(leaves - 128.f) < 1e-3f && std::fabs(branches) < 1e-3f, "foliage: leaves write %g, CONTROL branches %g", leaves, branches);
  CHECK(through[0] > 1e-6f && through[1] == 0.f && through[2] == 0.f && through[3] == 0.f, "foliage: through with flags 128 %g, 0 %g, 64 %g, 16 %g",
        through[0], through[1], through[2], through[3]);
  std::printf("Light Through Foliage: 744FDFF0 writes flags %g (CONTROL 4CF47121 %g); 230F2241 from behind: flags 128 %g, "
              "CONTROLS 0 %g, 64 %g, 16 %g\n",
              leaves, branches, through[0], through[1], through[2], through[3]);
}

static void TestWater(const std::string& games, const std::string& dump) {
  constexpr water_patch::WaterShader WATER = {.hash = 0x44B4A2F0, .lighting_slot = 3, .world_input = 3, .refraction_slot = 4, .normal_slot = 3};
  constexpr float CLARITY = 2.f;
  constexpr float SCATTER = 0.3f;
  // water_clarity.cs over 72 dwords (lighting_VS_PS's 18 registers) of a ramp.
  const std::string path = games + "/twwarhammer/water_clarity.cs_5_0.hlsl";
  const auto clarity = ComputeShader(ReadText(path), path);
  std::vector<float> lighting(72);
  for (size_t index = 0; index < lighting.size(); ++index) lighting[index] = 0.05f + (0.01f * static_cast<float>(index));
  const auto raw = [](const void* data, UINT bytes, UINT bind) {
    const D3D11_BUFFER_DESC desc = {.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = bind, .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
    const D3D11_SUBRESOURCE_DATA initial = {.pSysMem = data};
    ComPtr<ID3D11Buffer> buffer;
    device->CreateBuffer(&desc, (data != nullptr) ? &initial : nullptr, buffer.GetAddressOf());
    return buffer;
  };
  const auto source = raw(lighting.data(), 288, D3D11_BIND_SHADER_RESOURCE);
  const auto output = raw(nullptr, 288, D3D11_BIND_UNORDERED_ACCESS);
  const D3D11_SHADER_RESOURCE_VIEW_DESC source_desc = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX,
                                                       .BufferEx = {.FirstElement = 0, .NumElements = 72, .Flags = D3D11_BUFFEREX_SRV_FLAG_RAW}};
  const D3D11_UNORDERED_ACCESS_VIEW_DESC output_desc = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
                                                        .Buffer = {.FirstElement = 0, .NumElements = 72, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
  ComPtr<ID3D11ShaderResourceView> source_view;
  ComPtr<ID3D11UnorderedAccessView> output_view;
  device->CreateShaderResourceView(source.Get(), &source_desc, source_view.GetAddressOf());
  device->CreateUnorderedAccessView(output.Get(), &output_desc, output_view.GetAddressOf());
  const float inverse = 1.f / CLARITY;
  std::array<uint32_t, 4> constants = {72, 0, 0, 0};
  std::memcpy(&constants[1], &inverse, 4);
  const auto clarity_constants = Constants(constants.data(), 16);
  context->CSSetShader(clarity.Get(), nullptr, 0);
  context->CSSetShaderResources(0, 1, source_view.GetAddressOf());
  context->CSSetUnorderedAccessViews(0, 1, output_view.GetAddressOf(), nullptr);
  context->CSSetConstantBuffers(0, 1, clarity_constants.GetAddressOf());
  context->Dispatch(2, 1, 1);
  context->ClearState();
  const D3D11_BUFFER_DESC staging_desc = {.ByteWidth = 288, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> staging;
  device->CreateBuffer(&staging_desc, nullptr, staging.GetAddressOf());
  context->CopyResource(staging.Get(), output.Get());
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped);
  std::vector<float> clarified(72);
  std::memcpy(clarified.data(), mapped.pData, 288);
  context->Unmap(staging.Get(), 0);
  int copy_misses = 0;
  for (size_t index = 0; index < lighting.size(); ++index) {
    const bool scatter = index >= 40 && index < 44;
    const bool same = scatter ? Near(clarified[index], std::pow(lighting[index], inverse), 1e-5f)
                              : std::memcmp(&clarified[index], &lighting[index], 4) == 0;
    copy_misses += same ? 0 : 1;
  }
  // The game's water with that c10 a metre deep against its own half a metre deep: a flat surface 4.2 m up, the ground below.
  const auto game = GameBytes(dump, WATER.hash);
  const ForwardScene metre = {.height = 4.f, .flat = true, .ground = 3.2f, .scatter = std::pow(SCATTER, inverse)};
  ForwardScene half = metre;
  half.ground = 3.7f;
  half.scatter = SCATTER;
  ForwardScene plain_metre = metre;
  plain_metre.scatter = SCATTER;
  const auto clear = DrawForward(game, game, metre);
  const auto shallow = DrawForward(game, game, half);
  const auto murky = DrawForward(game, game, plain_metre);
  int depth_misses = 0;
  int control_differ = 0;
  for (size_t texel = 0; texel < clear.size() && clear.size() == shallow.size(); ++texel) {
    for (size_t channel = 0; channel < 4; ++channel) {
      depth_misses += Near(clear[texel][channel], shallow[texel][channel], 1e-4f) ? 0 : 1;
      control_differ += Near(murky[texel][channel], shallow[texel][channel], 1e-4f) ? 0 : 1;
    }
  }
  // Caustics: on the game's bytes and on top of part 8's forward patch.
  const auto caustic = water_patch::PatchWaterCaustics(game, WATER);
  const auto forward = ambient_patch::Patch(game, true, 1, true, true);
  const auto chained = water_patch::PatchWaterCaustics(forward, WATER);
  ForwardScene lit = metre;
  lit.scatter = SCATTER;
  ForwardScene with_tile = lit;
  with_tile.caustics = 1.f;
  const auto same_bits = [](const std::vector<Float4>& a, const std::vector<Float4>& b) {
    return !a.empty() && a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(Float4)) == 0;
  };
  const bool unbound = same_bits(DrawForward(caustic, game, lit), DrawForward(game, game, lit))
                       && same_bits(DrawForward(chained, game, lit), DrawForward(forward, game, lit));
  const bool tiled = !same_bits(DrawForward(caustic, game, with_tile), DrawForward(game, game, lit));
  CHECK(copy_misses == 0 && !clear.empty() && depth_misses == 0, "water clarity: copy %d, depth %d misses", copy_misses, depth_misses);
  CHECK(control_differ > 0, "water clarity CONTROL: the game's c10 a metre deep the same as half");
  CHECK(!caustic.empty() && !chained.empty() && unbound && tiled, "water caustics: patched %d / chained %d, t51 unbound same %d, t51 = 1 differs %d",
        !caustic.empty(), !chained.empty(), unbound, tiled);
  std::printf("water: water_clarity.cs copy %d misses of 72; 44B4A2F0 with c10^(1/2) a metre deep vs half a metre: %d misses of %zu (CONTROL the game's "
              "c10 a metre deep: %d differ); caustics patched %s, on the forward patch %s, t51 unbound bit-identical %s, CONTROL t51 = 1 %s\n",
              copy_misses, depth_misses, clear.size() * 4, control_differ, caustic.empty() ? "NO" : "yes", chained.empty() ? "NO" : "yes",
              unbound ? "yes" : "NO", tiled ? "differs" : "SAME");
}

static void TestCutOuts(const std::string& root, const std::string& dump, const std::string& game_name, size_t rows) {
  const std::string embed = root + "/build/" + game_name + ".include/embed/";
  uint32_t state = 777u;
  const auto unit = [&state](float low, float high) {
    state = state * 1664525u + 1013904223u;
    return low + ((high - low) * static_cast<float>(state >> 8) / 16777216.f);
  };
  size_t values = 0;
  int misses = 0;
  int control = 0;
  // The rows of SCENE_SHADERS with a capture of their UV.
  const std::string text = ReadText(root + "/src/games/" + game_name + "/addon.cpp");
  const std::regex row(R"(\{\.hash = 0x([0-9A-F]{8}), \.capture_shader = __(\w+),[^{}]*\.cut_out_shader = __(\w+))");
  size_t found_rows = 0;
  for (auto found = std::sregex_iterator(text.begin(), text.end(), row); found != std::sregex_iterator(); ++found) {
    ++found_rows;
    const auto hash = static_cast<uint32_t>(std::stoul((*found)[1].str(), nullptr, 16));
    const auto game = GameBytes(dump, hash);
    const auto cut_out = Bytes(embed + (*found)[3].str() + ".cso");
    const auto plain = Bytes(embed + (*found)[2].str() + ".cso");
    ComPtr<ID3D11ShaderReflection> reflection;
    if (game.empty() || FAILED(D3DReflect(game.data(), game.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(reflection.GetAddressOf())))) {
      CHECK(false, "cut-outs: %08X's bytes", hash);
      continue;
    }
    D3D11_SHADER_DESC desc = {};
    reflection->GetDesc(&desc);
    UINT floats = 0;
    for (UINT index = 0; index < desc.InputParameters; ++index) {
      D3D11_SIGNATURE_PARAMETER_DESC input = {};
      reflection->GetInputParameterDesc(index, &input);
      floats += static_cast<UINT>(std::bit_width(static_cast<UINT>(input.Mask)));
    }
    std::vector<float> vertices;
    for (int vertex = 0; vertex < 16; ++vertex) {
      for (UINT component = 0; component < floats; ++component) vertices.push_back(unit(0.f, 1.f));
    }
    std::array<float, 64 * 4> zeros = {};
    const auto buffer = Constants(zeros.data(), sizeof(zeros));
    const std::array<ID3D11Buffer*, 3> constants = {buffer.Get(), buffer.Get(), buffer.Get()};
    const std::array<Streamed, 1> game_uv = {{{"TEXCOORD", 1, 2}}};
    const std::array<Streamed, 1> capture_world = {{{"TEXCOORD", 0, 4}}};
    const auto expected = StreamOut(game, game, game_uv, vertices, constants);
    const auto ours = StreamOut(game, cut_out, capture_world, vertices, constants);
    const auto without = StreamOut(game, plain, capture_world, vertices, constants);
    CHECK(!expected.empty() && ours.size() == expected.size() * 2 && without.size() == ours.size(), "cut-outs: %08X's stream out", hash);
    if (expected.empty() || ours.size() != expected.size() * 2 || without.size() != ours.size()) continue;
    const int misses_before = misses;
    for (size_t vertex = 0; vertex < expected.size() / 2; ++vertex) {
      const auto halves = [](float packed) {
        uint32_t bits = 0;
        std::memcpy(&bits, &packed, 4);
        return std::array<float, 2>{HalfValue(bits & 0xFFFFu), HalfValue(bits >> 16)};
      };
      const auto uv = halves(ours[(vertex * 4) + 3]);
      const auto other = halves(without[(vertex * 4) + 3]);
      for (size_t axis = 0; axis < 2; ++axis) {
        ++values;
        misses += (std::fabs(uv[axis] - expected[(vertex * 2) + axis]) > 1e-3f) ? 1 : 0;
        control += (std::fabs(other[axis] - expected[(vertex * 2) + axis]) > 1e-3f) ? 1 : 0;
      }
    }
    if (misses != misses_before) std::printf("  %s %08X: %d of 32 values off its TEXCOORD1\n", game_name.c_str(), hash, misses - misses_before);
  }
  CHECK(found_rows == rows && values == rows * 32 && misses == 0 && control > static_cast<int>(values / 2), "%s cut-outs: %zu rows, %zu values, %d misses, CONTROL %d differ",
        game_name.c_str(), found_rows, values, misses, control);
  std::printf("%s cut-outs: %zu captures with the UV against the game's TEXCOORD1, %zu values, %d misses; CONTROL without the UV: %d differ\n",
              game_name.c_str(), found_rows, values, misses, control);
}

static void TestReflectionInputs(const std::string& games, const std::string& dump) {
  const std::string path = games + "/twwarhammer/shaders/ssr00_0x6B80E35B.cs_5_0.hlsl";
  const auto ours = ComputeShader(ReadText(path), path);
  const auto game_code = GameBytes(dump, 0x6B80E35B);
  ComPtr<ID3D11ComputeShader> game;
  if (game_code.empty() || FAILED(device->CreateComputeShader(game_code.data(), game_code.size(), nullptr, game.GetAddressOf()))) {
    CHECK(false, "reflection inputs: 6B80E35B's bytes");
    return;
  }
  constexpr float MARCH = 64000.f;
  const auto rays_first = RunResolve(ours.Get(), {.rays = true});
  const auto rays_second = RunResolve(ours.Get(), {.hit = MARCH, .radiance = 100.f, .rays = true});
  const auto ours_first = RunResolve(ours.Get(), {});
  const auto ours_second = RunResolve(ours.Get(), {.hit = MARCH, .radiance = 100.f});
  const auto game_first = RunResolve(game.Get(), {});
  const auto game_second = RunResolve(game.Get(), {.hit = MARCH, .radiance = 100.f});
  constexpr int PIXELS = 64 * 64;
  const auto differ = [](const Float4& a, const Float4& b) { return std::memcmp(a.data(), b.data(), 3 * sizeof(float)) != 0; };
  int rays_differ = 0;
  int rays_used = 0;
  int ours_differ = 0;
  int game_differ = 0;
  int faithful = 0;
  for (size_t at = 0; at < PIXELS; ++at) {
    rays_differ += differ(rays_first[at], rays_second[at]) ? 1 : 0;
    rays_used += differ(rays_first[at], ours_first[at]) ? 1 : 0;
    ours_differ += differ(ours_first[at], ours_second[at]) ? 1 : 0;
    game_differ += differ(game_first[at], game_second[at]) ? 1 : 0;
    bool same = true;
    for (size_t channel = 0; channel < 3; ++channel) same = same && Near(ours_first[at][channel], game_first[at][channel], 1e-4f);
    faithful += same ? 1 : 0;
  }
  CHECK(rays_differ == 0, "under the rays: %d of %d differ with other hits and light mips", rays_differ, PIXELS);
  CHECK(rays_used > PIXELS / 2, "the rays' reflections in the output: %d of %d", rays_used, PIXELS);
  CHECK(faithful == PIXELS, "the replacement without the rays: %d of %d as the game's bytes", faithful, PIXELS);
  CHECK(ours_differ > PIXELS / 2 && game_differ > PIXELS / 2, "CONTROLS without the rays: ours %d, the game's %d of %d differ", ours_differ,
        game_differ, PIXELS);
  std::printf("reflection inputs: under the rays %d of %d differ with other hits (t5) and light mips (t6), the rays in %d; without them the replacement "
              "%d of %d as the game's 6B80E35B; CONTROLS without the rays: ours %d, the game's %d differ\n",
              rays_differ, PIXELS, rays_used, faithful, PIXELS, ours_differ, game_differ);
}

static void TestWaterPass(const std::string& games, const std::string& dump) {
  const auto game = GameBytes(dump, 0x44B4A2F0);
  const auto drawn = DrawForward(game, game, {.height = 4.f, .flat = true});
  constexpr size_t PIXELS = 16;
  int gbuffer_misses = 0;
  int guide_misses = 0;
  int bed_differ = 0;
  const std::string path = games + "/twwarhammer/aa_rr_guides.cs_5_0.hlsl";
  const auto guides = ComputeShader(ReadText(path), path);
  for (size_t at = 0; at < PIXELS && drawn.size() == PIXELS * 4; ++at) {
    const Float4& normal = drawn[at];
    const Float4& colour = drawn[PIXELS + at];
    const Float4& constants = drawn[(2 * PIXELS) + at];
    gbuffer_misses += (Near(normal[2], 0.95f, 1e-6f) && colour[0] == 0.f && colour[1] == 0.f && colour[2] == 0.f && Near(constants[0], 0.04f, 1e-6f)
                       && std::lround(constants[3] * 255.f) == 64)
                          ? 0
                          : 1;
    const auto water = RunGuides(guides.Get(), {.albedo = colour[0], .normal = {normal[0], normal[1]}, .gloss = normal[2], .specular = constants[0],
                                                .flags = std::round(constants[3] * 255.f)});
    const float length = std::sqrt((water[2][0] * water[2][0]) + (water[2][1] * water[2][1]) + (water[2][2] * water[2][2]));
    // Roughness and specular albedo in 16-bit unorm targets (a step 1.5e-5).
    const float specular = ReferenceSpecularAlbedo(games, 0.02f, WATER_ROUGHNESS, GuidesNdotV({water[2][0], water[2][1], water[2][2]}));
    guide_misses += (std::fabs(water[3][0] - WATER_ROUGHNESS) < 4e-5f && std::fabs(water[1][0] - specular) < 1e-4f && water[0][0] == 0.f
                     && Near(length, 1.f, 1e-4f))
                        ? 0
                        : 1;
    const auto bed = RunGuides(guides.Get(), {.albedo = 0.5f, .normal = {normal[0], normal[1]}, .gloss = 0.3f, .specular = 0.3f});
    bed_differ += (std::fabs(bed[3][0] - water[3][0]) > 0.1f) ? 1 : 0;
  }
  const std::string resolve_path = games + "/twwarhammer/shaders/ssr00_0x6B80E35B.cs_5_0.hlsl";
  const auto resolve = ComputeShader(ReadText(resolve_path), resolve_path);
  constexpr float WATER = 64.f / 255.f;
  constexpr float MARCH = 64000.f;
  const auto water_rays = RunResolve(resolve.Get(), {.rays = true, .flags = WATER});
  const auto water_rays_marched = RunResolve(resolve.Get(), {.hit = MARCH, .radiance = 100.f, .rays = true, .flags = WATER});
  const auto surface_rays = RunResolve(resolve.Get(), {.rays = true});
  const auto water_game = RunResolve(resolve.Get(), {.flags = WATER});
  const auto water_game_marched = RunResolve(resolve.Get(), {.hit = MARCH, .radiance = 100.f, .flags = WATER});
  // Red: the rays 0.3 at share 0.8, the cubes 0.25: water 0.3 x 0.8 + 0.25 x 0.2 = 0.29, flags 1 (0.3 - 0.25) x 0.8 = 0.04.
  int whole_misses = 0;
  int march_read = 0;
  int march_control = 0;
  for (size_t at = 0; at < water_rays.size() && water_rays.size() == surface_rays.size(); ++at) {
    whole_misses += Near(water_rays[at][0] * 0.04f, surface_rays[at][0] * 0.29f, 1e-5f) && water_rays[at][0] > 0.f ? 0 : 1;
    march_read += std::memcmp(water_rays[at].data(), water_rays_marched[at].data(), 3 * sizeof(float)) != 0 ? 1 : 0;
    march_control += std::memcmp(water_game[at].data(), water_game_marched[at].data(), 3 * sizeof(float)) != 0 ? 1 : 0;
  }
  const size_t texels = water_rays.size();
  CHECK(drawn.size() == PIXELS * 4 && gbuffer_misses == 0, "water pass: 44B4A2F0's G-buffer %d misses of %zu", gbuffer_misses, PIXELS);
  CHECK(guide_misses == 0 && bed_differ == static_cast<int>(PIXELS), "water pass: guides %d misses, CONTROL the bed's %d of %zu differ", guide_misses,
        bed_differ, PIXELS);
  CHECK(texels == 64 * 64 && whole_misses == 0 && march_read == 0, "water pass: resolve on water under the rays %d misses, march read in %d", whole_misses,
        march_read);
  CHECK(march_control > static_cast<int>(texels / 2), "water pass CONTROL: without the rays the march changes %d of %zu", march_control, texels);
  std::printf("water pass: 44B4A2F0 gloss 0.95 / albedo 0 / specular 0.04 / flags 64 at %zu of %zu pixels; WH1's guides water's 0.03 and F0 0.02's albedo, "
              "unit normal: %d misses (CONTROL the bed's %d differ); resolve on water under the rays the whole reflection: %d misses of %zu, the march "
              "read in %d (CONTROL without the rays: %d differ)\n",
              PIXELS - static_cast<size_t>(gbuffer_misses), PIXELS, guide_misses, bed_differ, whole_misses, texels, march_read, march_control);
}

static void TestBloom(const std::string& root, const std::string& dump) {
  for (const uint32_t hash : {0xD275C403u, 0x7759B956u}) {
    char name[16];
    std::snprintf(name, sizeof(name), "%08X", hash);
    const auto game = GameBytes(dump, hash);
    const auto ours = Bytes(root + "/build/twwarhammer.include/embed/0x" + name + ".cso");
    ShaderInjectData sdr = {};
    sdr.bloom = 1.f;
    ShaderInjectData sdr_half = sdr;
    sdr_half.bloom = 0.5f;
    ShaderInjectData hdr = {};
    hdr.hdr = 1.f;
    hdr.peak_white_nits = 1000.f;
    hdr.diffuse_white_nits = 203.f;
    hdr.graphics_white_nits = 203.f;
    hdr.bloom = 1.f;
    ShaderInjectData hdr_half = hdr;
    hdr_half.bloom = 0.5f;
    // The black and white points 0 / 4 (t00's texture, t09's constants), the whiteout past the white point.
    const auto scene = [](float bloom, const ShaderInjectData* injection) {
      return ForwardScene{.constants = {{"g_luma_black_point", 0, {0.f}}, {"g_luma_white_point", 0, {4.f}}, {"g_whiteout_start", 0, {1.f}},
                                        {"g_whiteout_end", 0, {2.f}}},
                          .textures = {{"g_hdr_rgb_bloom_texture", Float4{bloom, bloom, bloom, 1.f}},
                                       {"g_black_and_white_points", Float4{0.f, 4.f, 0.f, 0.f}}},
                          .injection = injection};
    };
    const auto game_full = DrawForward(game, game, scene(0.3f, nullptr));
    const auto game_half = DrawForward(game, game, scene(0.15f, nullptr));
    const auto ours_full = DrawForward(ours, game, scene(0.3f, &sdr));
    const auto ours_half = DrawForward(ours, game, scene(0.3f, &sdr_half));
    const auto hdr_row = DrawForward(ours, game, scene(0.3f, &hdr_half));
    const auto hdr_texture = DrawForward(ours, game, scene(0.15f, &hdr));
    const auto hdr_full = DrawForward(ours, game, scene(0.3f, &hdr));
    const bool drawn = !game_full.empty() && game_full.size() == ours_full.size() && game_full.size() == hdr_full.size();
    int misses = 0;
    int control = 0;
    int hdr_control = 0;
    for (size_t at = 0; drawn && at < game_full.size(); ++at) {
      for (size_t channel = 0; channel < 4; ++channel) {
        // Within the S-curve's filter step: WARP's linear taps weigh with 8-bit fractions (this LUT's texels 0.05 apart: 2e-4),
        // and our B-spline bloom tap differs from the game's bilinear one by rounding.
        misses += (Near(ours_full[at][channel], game_full[at][channel], 1e-3f) && Near(ours_half[at][channel], game_half[at][channel], 1e-3f)) ? 0 : 1;
      }
      control += Near(game_full[at][0], game_half[at][0], 1e-3f) ? 0 : 1;
      hdr_control += std::memcmp(hdr_full[at].data(), hdr_texture[at].data(), sizeof(Float4)) != 0 ? 1 : 0;
    }
    const bool hdr_same = drawn && std::memcmp(hdr_row.data(), hdr_texture.data(), hdr_row.size() * sizeof(Float4)) == 0
                          && std::ranges::all_of(hdr_row, [](const Float4& texel) { return std::isfinite(texel[0]); });
    CHECK(drawn && misses == 0 && hdr_same, "bloom %s: %d misses against the game's bytes, HDR row = texture %d", name, misses, hdr_same);
    CHECK(control >= 8 && hdr_control >= 8, "bloom %s CONTROLS: the game's %d, HDR %d differ", name, control, hdr_control);
    std::printf("bloom: %s Bloom 1 / 0.5 against the game's bytes with the bloom 0.3 / 0.15: %d misses of %zu; HDR Bloom 0.5 = bloom 0.15 bit for bit "
                "%s; CONTROLS the game's 0.15 vs 0.3 %d, HDR %d of %zu differ\n",
                name, misses, game_full.size() * 4, hdr_same ? "yes" : "NO", control, hdr_control, game_full.size());
  }
}

static void TestPlaced(const std::string& root, const std::string& dump) {
  const std::string embed = root + "/build/twwarhammer.include/embed/";
  uint32_t state = 2113u;
  const auto unit = [&state](float low, float high) {
    state = state * 1664525u + 1013904223u;
    return low + ((high - low) * static_cast<float>(state >> 8) / 16777216.f);
  };
  std::array<float, 64 * 4> filled = {};
  filled.fill(0.3f);
  const auto buffer = Constants(filled.data(), sizeof(filled));
  const std::array<ID3D11Buffer*, 3> constants = {buffer.Get(), buffer.Get(), buffer.Get()};
  const std::array<Streamed, 1> world_out = {{{"TEXCOORD", 0, 4}}};
  const std::array<Streamed, 3> rows_out = {{{"TEXCOORD", 0, 4}, {"TEXCOORD", 1, 4}, {"TEXCOORD", 2, 4}}};
  const std::array<Streamed, 1> vertex_out = {{{"POSITION", 0, 4}}};
  const std::array<std::pair<uint32_t, const char*>, 2> shaders = {{{0xA8BB2DB2u, "rt_capture_campaign_trees"}, {0x766D159Eu, "rt_capture_prop_liquid"}}};
  int values = 0;
  int misses = 0;
  int row_misses = 0;
  int control = 0;
  for (size_t at = 0; at < shaders.size(); ++at) {
    const auto& [hash, name] = shaders[at];
    const auto game = GameBytes(dump, hash);
    ComPtr<ID3D11ShaderReflection> reflection;
    if (game.empty() || FAILED(D3DReflect(game.data(), game.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(reflection.GetAddressOf())))) {
      CHECK(false, "placed: %08X's bytes", hash);
      continue;
    }
    D3D11_SHADER_DESC desc = {};
    reflection->GetDesc(&desc);
    UINT floats = 0;
    for (UINT index = 0; index < desc.InputParameters; ++index) {
      D3D11_SIGNATURE_PARAMETER_DESC input = {};
      reflection->GetInputParameterDesc(index, &input);
      floats += static_cast<UINT>(std::bit_width(static_cast<UINT>(input.Mask)));
    }
    std::vector<float> vertices;
    for (int vertex = 0; vertex < 16; ++vertex) {
      for (UINT component = 0; component < floats; ++component) vertices.push_back(unit(-2.f, 2.f));
    }
    const auto expected = StreamOut(game, game, world_out, vertices, constants);
    const auto ours = StreamOut(game, Bytes(embed + name + ".cso"), world_out, vertices, constants);
    const auto other = StreamOut(game, Bytes(embed + shaders[1 - at].second + ".cso"), world_out, vertices, constants);
    const auto placed = StreamOut(game, Bytes(embed + ((at == 0) ? "rt_rows_campaign_trees.cso" : "rt_rows_prop_liquid.cso")), rows_out, vertices, constants);
    const std::string pass_through = "float4 main(float4 v : POSITION0) : POSITION0 { return v; }";
    const auto vertex_code = CompileText(pass_through, "vertex out", "main", "vs_4_0");
    const auto local = StreamOut(game, std::span(static_cast<const uint8_t*>(vertex_code->GetBufferPointer()), vertex_code->GetBufferSize()), vertex_out,
                                 vertices, constants);
    CHECK(!expected.empty() && ours.size() == expected.size() && other.size() == expected.size() && placed.size() == expected.size() * 3 &&
              local.size() == expected.size(),
          "placed: %08X's stream out", hash);
    if (expected.empty() || ours.size() != expected.size() || other.size() != expected.size() || placed.size() != expected.size() * 3 ||
        local.size() != expected.size()) {
      continue;
    }
    for (size_t vertex = 0; vertex < expected.size() / 4; ++vertex) {
      // The trees multiply the vertex as given (its w too), the liquid with w 1.
      std::array<float, 4> position = {local[vertex * 4], local[(vertex * 4) + 1], local[(vertex * 4) + 2], (at == 0) ? local[(vertex * 4) + 3] : 1.f};
      for (size_t axis = 0; axis < 3; ++axis) {
        ++values;
        const float want = expected[(vertex * 4) + axis];
        misses += Near(ours[(vertex * 4) + axis], want, 1e-5f) || std::fabs(ours[(vertex * 4) + axis] - want) < 1e-6f ? 0 : 1;
        control += std::fabs(other[(vertex * 4) + axis] - want) > 1e-4f ? 1 : 0;
        float row = 0.f;
        for (size_t k = 0; k < 4; ++k) row += placed[(vertex * 12) + (axis * 4) + k] * position[k];
        const float allowed = (at == 1 && axis == 1) ? 0.0141f : 1e-4f;
        row_misses += std::fabs(row - want) <= allowed ? 0 : 1;
      }
    }
  }
  CHECK(values == 96 && misses == 0 && row_misses == 0 && control > 48, "placed: %d values, %d misses, rows %d misses, CONTROL %d differ", values, misses,
        row_misses, control);
  std::printf("placed: rt_capture_campaign_trees / rt_capture_prop_liquid against A8BB2DB2 / 766D159E's TEXCOORD0, %d values, %d misses; rows x the "
              "vertex %d misses; CONTROL each capture on the other: %d differ\n",
              values, misses, row_misses, control);
}

static void TestTreeShadows(const std::string& dump) {
  const auto game = GameBytes(dump, 0x3888C71F);
  ComPtr<ID3D11ShaderReflection> reflection;
  if (game.empty() || FAILED(D3DReflect(game.data(), game.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(reflection.GetAddressOf())))) {
    CHECK(false, "tree shadows: 3888C71F's bytes");
    return;
  }
  D3D11_SHADER_DESC desc = {};
  reflection->GetDesc(&desc);
  UINT floats = 0;
  for (UINT index = 0; index < desc.InputParameters; ++index) {
    D3D11_SIGNATURE_PARAMETER_DESC input = {};
    reflection->GetInputParameterDesc(index, &input);
    floats += static_cast<UINT>(std::bit_width(static_cast<UINT>(input.Mask)));
  }
  uint32_t state = 4421u;
  std::vector<float> vertices;
  for (int vertex = 0; vertex < 15; ++vertex) {
    for (UINT component = 0; component < floats; ++component) {
      state = state * 1664525u + 1013904223u;
      vertices.push_back(-2.f + (4.f * static_cast<float>(state >> 8) / 16777216.f));
    }
  }
  std::array<float, 64 * 4> none = {};
  std::array<float, 64 * 4> holding = {};
  for (size_t row = 0; row < 4; ++row) holding[((10 + row) * 4) + row] = 1.f;  // main_view[10-13]: the world as clip space, w 1
  holding[(13 * 4) + 3] = 4.f;
  const auto none_buffer = Constants(none.data(), sizeof(none));
  const auto holding_buffer = Constants(holding.data(), sizeof(holding));
  const std::array<ID3D11Buffer*, 1> none_constants = {none_buffer.Get()};
  const std::array<ID3D11Buffer*, 1> holding_constants = {holding_buffer.Get()};
  const std::array<Streamed, 1> world_out = {{{"TEXCOORD", 0, 4}}};
  const std::array<Streamed, 1> kept_out = {{{"SV_Position", 0, 4}}};
  const std::span<const uint8_t> keep(__rt_outside_view_colour_world, sizeof(__rt_outside_view_colour_world));
  const auto expected = StreamOut(game, game, world_out, vertices, none_constants);
  const auto kept = StreamOut(game, game, kept_out, vertices, none_constants, nullptr, keep);
  const auto held = StreamOut(game, game, kept_out, vertices, holding_constants, nullptr, keep);
  CHECK(expected.size() == 60 && kept.size() == 60 && held.size() == 60, "tree shadows: stream out %zu / %zu / %zu", expected.size(), kept.size(), held.size());
  if (expected.size() != 60 || kept.size() != 60 || held.size() != 60) return;
  int misses = 0;
  int collapsed = 0;
  for (size_t vertex = 0; vertex < 15; ++vertex) {
    for (size_t axis = 0; axis < 3; ++axis) misses += Near(kept[(vertex * 4) + axis], expected[(vertex * 4) + axis], 1e-6f) ? 0 : 1;
    misses += kept[(vertex * 4) + 3] == 1.f ? 0 : 1;
    collapsed += std::memcmp(&held[vertex * 4], &kept[vertex * 4], 16) != 0 ? 1 : 0;
  }
  CHECK(misses == 0 && collapsed > 0, "tree shadows: %d misses, CONTROL %d collapsed", misses, collapsed);
  std::printf("tree shadows: 3888C71F + rt_outside_view_colour_world, 15 corners out of view, %d misses against its TEXCOORD0; CONTROL in view: %d "
              "corners collapsed\n",
              misses, collapsed);
}

// Part 23's camera at b0 (camera's c0-c12; c9-c13 left 0 for a main view holding nothing, `main_view` its c10-c13 instead):
// camera_position c0, view c1-c4 (a rotation and a move: rows orthonormal), projection c5-c8, view_projection c9-c12.
struct ClothCamera {
  std::array<float, 48 * 4> c = {};
  std::array<std::array<float, 4>, 4> view = {};
  std::array<std::array<float, 4>, 4> projection = {};
  std::array<std::array<float, 4>, 4> view_projection = {};
};

static ClothCamera MakeClothCamera(const std::array<float, 6>& pose, bool with_view_projection) {
  ClothCamera camera;
  const auto [yaw, pitch, roll] = std::array<float, 3>{pose[0], pose[1], pose[2]};
  const std::array<std::array<float, 3>, 3> yaw_rows = {{{std::cos(yaw), 0.f, -std::sin(yaw)}, {0.f, 1.f, 0.f}, {std::sin(yaw), 0.f, std::cos(yaw)}}};
  const std::array<std::array<float, 3>, 3> pitch_rows = {{{1.f, 0.f, 0.f}, {0.f, std::cos(pitch), std::sin(pitch)}, {0.f, -std::sin(pitch), std::cos(pitch)}}};
  const std::array<std::array<float, 3>, 3> roll_rows = {{{std::cos(roll), std::sin(roll), 0.f}, {-std::sin(roll), std::cos(roll), 0.f}, {0.f, 0.f, 1.f}}};
  const auto times = [](const std::array<std::array<float, 3>, 3>& a, const std::array<std::array<float, 3>, 3>& b) {
    std::array<std::array<float, 3>, 3> product = {};
    for (size_t i = 0; i < 3; ++i) {
      for (size_t j = 0; j < 3; ++j) {
        for (size_t k = 0; k < 3; ++k) product[i][j] += a[i][k] * b[k][j];
      }
    }
    return product;
  };
  const auto rotation = times(roll_rows, times(pitch_rows, yaw_rows));
  for (size_t row = 0; row < 3; ++row) {
    camera.view[row] = {rotation[row][0], rotation[row][1], rotation[row][2], pose[3 + row]};
  }
  camera.view[3] = {0.f, 0.f, 0.f, 1.f};
  constexpr float NEAR_PLANE = 0.5f;
  constexpr float FAR_PLANE = 4000.f;
  camera.projection = {{{1.2f, 0.f, 0.f, 0.f}, {0.f, 2.1f, 0.f, 0.f},
                        {0.f, 0.f, FAR_PLANE / (FAR_PLANE - NEAR_PLANE), -NEAR_PLANE * FAR_PLANE / (FAR_PLANE - NEAR_PLANE)}, {0.f, 0.f, 1.f, 0.f}}};
  for (size_t i = 0; i < 4; ++i) {
    for (size_t j = 0; j < 4; ++j) {
      for (size_t k = 0; k < 4; ++k) camera.view_projection[i][j] += camera.projection[i][k] * camera.view[k][j];
    }
  }
  // The camera's place: -(rotation transposed x the move).
  for (size_t axis = 0; axis < 3; ++axis) {
    for (size_t row = 0; row < 3; ++row) camera.c[axis] -= rotation[row][axis] * pose[3 + row];
  }
  for (size_t row = 0; row < 4; ++row) {
    std::copy_n(camera.view[row].begin(), 4, camera.c.begin() + ((1 + row) * 4));
    std::copy_n(camera.projection[row].begin(), 4, camera.c.begin() + ((5 + row) * 4));
    if (with_view_projection) std::copy_n(camera.view_projection[row].begin(), 4, camera.c.begin() + ((9 + row) * 4));
  }
  return camera;
}

static std::array<float, 4> Times(const std::array<std::array<float, 4>, 4>& rows, const std::array<float, 4>& point) {
  std::array<float, 4> out = {};
  for (size_t row = 0; row < 4; ++row) {
    for (size_t k = 0; k < 4; ++k) out[row] += rows[row][k] * point[k];
  }
  return out;
}

static void TestCloth(const std::string& root, const std::string& dump) {
  const std::string games = root + "/src/games";
  const std::string embed = root + "/build/twwarhammer.include/embed/";
  uint32_t state = 2311u;
  const auto unit = [&state](float low, float high) {
    state = state * 1664525u + 1013904223u;
    return low + ((high - low) * static_cast<float>(state >> 8) / 16777216.f);
  };
  const auto vertices_for = [&unit](std::span<const uint8_t> game, int count) {
    ComPtr<ID3D11ShaderReflection> reflection;
    std::vector<float> vertices;
    if (game.empty() || FAILED(D3DReflect(game.data(), game.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(reflection.GetAddressOf())))) {
      return vertices;
    }
    D3D11_SHADER_DESC desc = {};
    reflection->GetDesc(&desc);
    UINT floats = 0;
    for (UINT index = 0; index < desc.InputParameters; ++index) {
      D3D11_SIGNATURE_PARAMETER_DESC input = {};
      reflection->GetInputParameterDesc(index, &input);
      floats += static_cast<UINT>(std::bit_width(static_cast<UINT>(input.Mask)));
    }
    for (int vertex = 0; vertex < count; ++vertex) {
      for (UINT component = 0; component < floats; ++component) vertices.push_back(unit(-2.f, 2.f));
    }
    return vertices;
  };
  const auto compiled = [](const std::string& source, const std::string& path) {
    const auto code = CompileText(source, path, "main", "vs_4_0");
    const auto* bytes = static_cast<const uint8_t*>(code->GetBufferPointer());
    return std::vector<uint8_t>(bytes, bytes + code->GetBufferSize());
  };
  const std::string sail_path = games + "/twwarhammer/rt_capture_sail.vs_4_0.hlsl";
  const std::string rope_path = games + "/twwarhammer/rt_capture_rope.vs_4_0.hlsl";
  const std::string rigid_path = games + "/twwarhammer/rt_capture_rope_rigid.vs_4_0.hlsl";
  const auto sail = Bytes(embed + "rt_capture_sail.cso");
  const auto rope = Bytes(embed + "rt_capture_rope.cso");
  const auto rigid = Bytes(embed + "rt_capture_rope_rigid.cso");
  // CONTROLS: the sail without its world_matrix's first row, the rope without its ribbon, the rigid rope's ribbon not turned
  // back from the view (its offset taken as the world's).
  const auto sail_control = compiled(Without(ReadText(sail_path), "r0.x = dot(v0.xyzw, world_matrix._m00_m10_m20_m30);", "r0.x = v0.x;"), sail_path);
  const auto rope_control = compiled(Without(ReadText(rope_path), "r2.xyz = r1.xyz * v3.xxx + v0.xyz;", "r2.xyz = v0.xyz;"), rope_path);
  const auto rigid_control = compiled(Without(ReadText(rigid_path), "(across.x * view_rows[0].xyz) + (across.y * view_rows[1].xyz)", "float3(across, 0.f)"),
                                      rigid_path);
  const std::array<Streamed, 1> clip_out = {{{"SV_Position", 0, 4}}};
  const std::array<Streamed, 1> world_out = {{{"TEXCOORD", 0, 4}}};
  struct Main {
    uint32_t hash;
    std::span<const uint8_t> capture;
    std::span<const uint8_t> control;
    bool view_space;  // the rigid ropes: view (c1-c4) then projection (c5-c8), not view_projection
  };
  const std::array<Main, 4> mains = {{
      {0xE4B46D0E, sail, sail_control, false},
      {0x52C2D565, sail, sail_control, false},
      {0x7BD6E8CB, rope, rope_control, false},
      {0x1CEFE3BB, rigid, rigid_control, true},
  }};
  int values = 0;
  int misses = 0;
  int control = 0;
  float worst = 0.f;
  for (const auto& [hash, capture, control_capture, view_space] : mains) {
    const auto game = GameBytes(dump, hash);
    if (game.empty()) {
      CHECK(false, "cloth: %08X's bytes", hash);
      continue;
    }
    const auto vertices = vertices_for(game, 16);
    for (int run = 0; run < 4; ++run) {
      const auto camera = MakeClothCamera({unit(-3.f, 3.f), unit(-1.f, 1.f), unit(-0.5f, 0.5f), unit(-30.f, 30.f), unit(-30.f, 30.f), unit(5.f, 40.f)}, true);
      std::array<float, 3 * 4> world_matrix = {};
      for (float& value : world_matrix) value = unit(-2.f, 2.f);
      const auto camera_buffer = Constants(camera.c.data(), sizeof(camera.c));
      const auto world_buffer = Constants(world_matrix.data(), sizeof(world_matrix));
      const std::array<ID3D11Buffer*, 2> constants = {camera_buffer.Get(), world_buffer.Get()};
      const auto expected = StreamOut(game, game, clip_out, vertices, constants);
      const auto ours = StreamOut(game, capture, world_out, vertices, constants);
      const auto other = StreamOut(game, control_capture, world_out, vertices, constants);
      CHECK(expected.size() == 64 && ours.size() == 64 && other.size() == 64, "cloth %08X: stream out %zu / %zu / %zu", hash, expected.size(), ours.size(),
            other.size());
      if (expected.size() != 64 || ours.size() != 64 || other.size() != 64) break;
      const auto project = [&](const float* world) {
        const std::array<float, 4> point = {world[0], world[1], world[2], world[3]};
        return view_space ? Times(camera.projection, Times(camera.view, point)) : Times(camera.view_projection, point);
      };
      for (size_t vertex = 0; vertex < 16; ++vertex) {
        const auto clip = project(&ours[vertex * 4]);
        const auto control_clip = project(&other[vertex * 4]);
        const float size = std::max(1.f, std::fabs(expected[(vertex * 4) + 3]));
        bool control_differs = false;
        for (size_t axis = 0; axis < 4; ++axis) {
          ++values;
          const float off = std::fabs(clip[axis] - expected[(vertex * 4) + axis]) / size;
          worst = std::max(worst, off);
          misses += (off < 1e-5f) ? 0 : 1;
          control_differs = control_differs || std::fabs(control_clip[axis] - expected[(vertex * 4) + axis]) / size > 1e-3f;
        }
        control += control_differs ? 1 : 0;
      }
    }
  }
  CHECK(values == 4 * 4 * 16 * 4 && misses == 0 && control > 3 * 4 * 16 / 2, "cloth main: %d values, %d misses (worst %.3g), CONTROL %d differ", values,
        misses, worst, control);
  std::printf("cloth main: rt_capture_sail / _rope / _rope_rigid against E4B46D0E, 52C2D565, 7BD6E8CB, 1CEFE3BB: their world x the draw's camera "
              "= the game's SV_Position, %d values, %d misses (worst %.3g relative); CONTROLS (no world_matrix row, no ribbon, the ribbon not "
              "turned back from the view): %d of 256 corners differ\n",
              values, misses, worst, control);

  // The shadow pass (cascade_keep, Pharaoh's RT_WORLD geometry shader after it): with no main view (b0's c10-c13 0) every
  // triangle kept, each corner the game's TEXCOORD0 world (sail F91E642E, rope CF629296); the rigid rope's 52D806A0 through
  // rt_capture_rope_rigid, its world x the shadow camera's view and projection the game's SV_Position.
  const std::span<const uint8_t> keep(__rt_outside_view_world, sizeof(__rt_outside_view_world));
  const std::array<Streamed, 1> kept_out = {{{"SV_Position", 0, 4}}};
  int depth_values = 0;
  int depth_misses = 0;
  int collapsed = 0;
  float depth_worst = 0.f;
  for (const uint32_t hash : {0xF91E642Eu, 0xCF629296u, 0x52D806A0u}) {
    const auto game = GameBytes(dump, hash);
    if (game.empty()) {
      CHECK(false, "cloth: %08X's bytes", hash);
      continue;
    }
    const auto vertices = vertices_for(game, 15);
    const bool rigid_rope = hash == 0x52D806A0u;
    const auto camera = MakeClothCamera({unit(-3.f, 3.f), unit(-1.f, 1.f), unit(-0.5f, 0.5f), unit(-30.f, 30.f), unit(-30.f, 30.f), unit(5.f, 40.f)}, false);
    auto holding = camera;
    for (size_t row = 0; row < 4; ++row) holding.c[((10 + row) * 4) + row] = 1.f;  // a main view holding the world as clip space, w 4
    holding.c[(13 * 4) + 3] = 4.f;
    std::array<float, 3 * 4> world_matrix = {};
    for (float& value : world_matrix) value = unit(-2.f, 2.f);
    const auto none_buffer = Constants(camera.c.data(), sizeof(camera.c));
    const auto holding_buffer = Constants(holding.c.data(), sizeof(holding.c));
    const auto world_buffer = Constants(world_matrix.data(), sizeof(world_matrix));
    const std::array<ID3D11Buffer*, 2> none_constants = {none_buffer.Get(), world_buffer.Get()};
    const std::array<ID3D11Buffer*, 2> holding_constants = {holding_buffer.Get(), world_buffer.Get()};
    const std::span<const uint8_t> streamed = rigid_rope ? std::span<const uint8_t>(rigid) : std::span<const uint8_t>(game);
    const auto expected = StreamOut(game, game, rigid_rope ? clip_out : world_out, vertices, none_constants);
    const auto kept = StreamOut(game, streamed, kept_out, vertices, none_constants, nullptr, keep);
    const auto held = StreamOut(game, streamed, kept_out, vertices, holding_constants, nullptr, keep);
    CHECK(expected.size() == 60 && kept.size() == 60 && held.size() == 60, "cloth %08X kept: stream out %zu / %zu / %zu", hash, expected.size(), kept.size(),
          held.size());
    if (expected.size() != 60 || kept.size() != 60 || held.size() != 60) continue;
    for (size_t vertex = 0; vertex < 15; ++vertex) {
      const std::array<float, 4> world = {kept[vertex * 4], kept[(vertex * 4) + 1], kept[(vertex * 4) + 2], kept[(vertex * 4) + 3]};
      const auto got = rigid_rope ? Times(camera.projection, Times(camera.view, world)) : world;
      const float size = rigid_rope ? std::max(1.f, std::fabs(expected[(vertex * 4) + 3])) : 1.f;
      for (size_t axis = 0; axis < (rigid_rope ? 4u : 3u); ++axis) {
        ++depth_values;
        const float off = std::fabs(got[axis] - expected[(vertex * 4) + axis]) / size;
        depth_worst = std::max(depth_worst, off);
        depth_misses += (off < 1e-5f) ? 0 : 1;
      }
      depth_misses += (world[3] == 1.f) ? 0 : 1;
      collapsed += std::memcmp(&held[vertex * 4], &kept[vertex * 4], 16) != 0 ? 1 : 0;
    }
  }
  CHECK(depth_values == (15 * 3 * 2) + (15 * 4) && depth_misses == 0 && collapsed > 0, "cloth shadow pass: %d values, %d misses (worst %.3g), CONTROL %d collapsed",
        depth_values, depth_misses, depth_worst, collapsed);
  std::printf("cloth shadow pass: F91E642E / CF629296 + rt_outside_view_world, 52D806A0 through rt_capture_rope_rigid: 15 corners each out of view, %d "
              "values, %d misses (worst %.3g); CONTROL a main view holding them: %d corners collapsed\n",
              depth_values, depth_misses, depth_worst, collapsed);
}

// Part 24's room for the raycast 021D7515, seen from the origin along +z (view identity, 90 degrees, depth near 0.5 / far
// 100 in [0, 1]): floor y = -1, back wall z = 8, side walls x = -3 / +3, their normals into the room; 64 x 64 view pixels.
struct RaycastRoom {
  std::vector<Float4> normal;    // gbuffer_channel_1: t5's two angles, gloss 1
  std::vector<Float4> specular;  // gbuffer_channel_3: specular colour 0.5, flags 1 (SSR)
  std::vector<std::vector<Float4>> depth;  // t_hierarchical_depth's mips, 32 x 32 down to 1 x 1: min, max of the 2 x 2 below
  std::array<float, 28 * 4> camera = {};
};

static RaycastRoom MakeRaycastRoom() {
  constexpr UINT VIEW = 64;
  constexpr float NEAR_PLANE = 0.5f;
  constexpr float FAR_PLANE = 100.f;
  constexpr float A = FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
  constexpr float B = -NEAR_PLANE * FAR_PLANE / (FAR_PLANE - NEAR_PLANE);
  constexpr float PI = 3.14159265f;
  RaycastRoom room;
  std::vector<float> full_depth(VIEW * VIEW);
  for (UINT y = 0; y < VIEW; ++y) {
    for (UINT x = 0; x < VIEW; ++x) {
      const float ndc_x = ((static_cast<float>(x) + 0.5f) / VIEW * 2.f) - 1.f;
      const float ndc_y = 1.f - ((static_cast<float>(y) + 0.5f) / VIEW * 2.f);
      float distance = 8.f;  // along z: the back wall
      std::array<float, 3> normal = {0.f, 0.f, -1.f};
      if (ndc_y < 0.f && -1.f / ndc_y < distance) {
        distance = -1.f / ndc_y;
        normal = {0.f, 1.f, 0.f};
      }
      if (ndc_x != 0.f && 3.f / std::fabs(ndc_x) < distance) {
        distance = 3.f / std::fabs(ndc_x);
        normal = {(ndc_x < 0.f) ? 1.f : -1.f, 0.f, 0.f};
      }
      full_depth[(y * VIEW) + x] = A + (B / distance);
      const float theta = std::asin(normal[1]);
      const float phi = std::atan2(normal[2], normal[0]);
      room.normal.push_back({(theta + (PI / 2.f)) / PI, (phi + PI) / (2.f * PI), 1.f, 0.f});
      room.specular.push_back({0.5f, 0.5f, 0.5f, 1.f / 255.f});
    }
  }
  std::vector<Float4> level;
  for (UINT y = 0; y < VIEW / 2; ++y) {
    for (UINT x = 0; x < VIEW / 2; ++x) {
      const std::array<float, 4> block = {full_depth[(2 * y * VIEW) + (2 * x)], full_depth[(2 * y * VIEW) + (2 * x) + 1],
                                          full_depth[(((2 * y) + 1) * VIEW) + (2 * x)], full_depth[(((2 * y) + 1) * VIEW) + (2 * x) + 1]};
      level.push_back({*std::ranges::min_element(block), *std::ranges::max_element(block), 0.f, 0.f});
    }
  }
  room.depth.push_back(level);
  for (UINT size = VIEW / 4; size >= 1; size /= 2) {
    const auto& below = room.depth.back();
    std::vector<Float4> next;
    for (UINT y = 0; y < size; ++y) {
      for (UINT x = 0; x < size; ++x) {
        Float4 texel = {2.f, -1.f, 0.f, 0.f};
        for (UINT k = 0; k < 4; ++k) {
          const Float4& child = below[(((2 * y) + (k / 2)) * size * 2) + (2 * x) + (k % 2)];
          texel[0] = std::min(texel[0], child[0]);
          texel[1] = std::max(texel[1], child[1]);
        }
        next.push_back(texel);
      }
    }
    room.depth.push_back(next);
  }
  auto& c = room.camera;
  for (size_t row = 0; row < 3; ++row) c[((1 + row) * 4) + row] = 1.f;  // view: identity
  c[(4 * 4) + 3] = 1.f;
  c[(5 * 4) + 0] = 1.f;  // projection
  c[(6 * 4) + 1] = 1.f;
  c[(7 * 4) + 2] = A;
  c[(7 * 4) + 3] = B;
  c[(8 * 4) + 2] = 1.f;
  c[(21 * 4) + 0] = 1.f;  // its inverse
  c[(22 * 4) + 1] = 1.f;
  c[(23 * 4) + 3] = 1.f;
  c[(24 * 4) + 2] = 1.f / B;
  c[(24 * 4) + 3] = -A / B;
  c[(25 * 4) + 0] = NEAR_PLANE;
  c[(25 * 4) + 1] = FAR_PLANE;
  return room;
}

// The raycast's u0 (the march's hit: x 1 hit / 0, y 65504 x 2^-(its length in the half-size texture's uv)) over `size` x
// `size` targets (the view's 64 x 64 top-left, the rest `rest`; the hierarchical depth's mips as many as the view's), cb12
// `share` (0: unbound).
static std::vector<Float4> RunRaycast(std::span<const uint8_t> code, const RaycastRoom& room, UINT size, float share, float rest) {
  constexpr UINT VIEW = 64;
  ComPtr<ID3D11ComputeShader> shader;
  if (FAILED(device->CreateComputeShader(code.data(), code.size(), nullptr, shader.GetAddressOf()))) return {};
  const auto padded = [&](const std::vector<Float4>& texels, UINT view, UINT whole) {
    std::vector<Float4> out(static_cast<size_t>(whole) * whole, Float4{rest, rest, rest, rest});
    for (UINT y = 0; y < view; ++y) std::copy_n(texels.begin() + (static_cast<ptrdiff_t>(y) * view), view, out.begin() + (static_cast<ptrdiff_t>(y) * whole));
    return out;
  };
  const UINT levels = static_cast<UINT>(room.depth.size());
  std::vector<std::vector<Float4>> mips;
  std::vector<D3D11_SUBRESOURCE_DATA> initial;
  for (UINT mip = 0; mip < levels; ++mip) mips.push_back(padded(room.depth[mip], (VIEW / 2) >> mip, (size / 2) >> mip));
  for (UINT mip = 0; mip < levels; ++mip) initial.push_back({.pSysMem = mips[mip].data(), .SysMemPitch = ((size / 2) >> mip) * 16});
  const D3D11_TEXTURE2D_DESC depth_desc = {.Width = size / 2, .Height = size / 2, .MipLevels = levels, .ArraySize = 1,
                                           .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                           .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  ComPtr<ID3D11Texture2D> depth;
  device->CreateTexture2D(&depth_desc, initial.data(), depth.GetAddressOf());
  ComPtr<ID3D11ShaderResourceView> depth_view;
  device->CreateShaderResourceView(depth.Get(), nullptr, depth_view.GetAddressOf());
  std::vector<Float4> jitter(64 * 64);
  for (size_t at = 0; at < jitter.size(); ++at) jitter[at] = {0.1f + (0.8f * static_cast<float>(at % 7) / 7.f), 0.3f, 0.9f, 0.f};
  const std::array<ID3D11ShaderResourceView*, 4> views = {View(size, size, padded(room.normal, VIEW, size)).Detach(),
                                                          View(size, size, padded(room.specular, VIEW, size)).Detach(), depth_view.Get(),
                                                          View(64, 64, jitter).Detach()};
  const auto output = Texture(size / 2, size / 2, nullptr, D3D11_BIND_UNORDERED_ACCESS);
  ComPtr<ID3D11UnorderedAccessView> uav;
  device->CreateUnorderedAccessView(output.Get(), nullptr, uav.GetAddressOf());
  auto camera = room.camera;
  const auto extent = static_cast<float>(size);
  camera[(27 * 4) + 0] = extent;  // g_screen_size: the targets'
  camera[(27 * 4) + 1] = extent;
  camera[(27 * 4) + 2] = 1.f / extent;
  camera[(27 * 4) + 3] = 1.f / extent;
  const auto camera_buffer = Constants(camera.data(), sizeof(camera));
  const std::array<float, 4> render_scale = {share, share, share, share};
  const auto scale = Constants(render_scale.data(), 16);
  const D3D11_SAMPLER_DESC point = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                    .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  device->CreateSamplerState(&point, sampler.GetAddressOf());
  const std::array<ID3D11SamplerState*, 2> samplers = {sampler.Get(), sampler.Get()};
  context->CSSetShader(shader.Get(), nullptr, 0);
  context->CSSetConstantBuffers(0, 1, camera_buffer.GetAddressOf());
  if (share > 0.f) context->CSSetConstantBuffers(12, 1, scale.GetAddressOf());
  context->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  context->CSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
  context->CSSetUnorderedAccessViews(0, 1, uav.GetAddressOf(), nullptr);
  context->Dispatch((size / 2 + 31) / 32, (size / 2 + 31) / 32, 1);
  context->ClearState();
  views[0]->Release();
  views[1]->Release();
  views[3]->Release();
  return Read(output.Get());
}

static void TestRaycast(const std::string& dump) {
  const auto game = GameBytes(dump, 0x021D7515);
  if (game.empty()) {
    CHECK(false, "raycast: 021D7515's bytes");
    return;
  }
  // As the runtime patches it (view_share::OnCreatePipeline with Warhammer's Install: none of its region reads or whole textures,
  // SetViewportChains(true)).
  const twattila::dxbc::Program program = twattila::dxbc::Read(game);
  const auto patched = view_share_patch::Patch(game, view_share_patch::Reflect(game, program), 0, true);
  CHECK(!patched.code.empty(), "raycast: 021D7515 not patched");
  if (patched.code.empty()) return;
  const auto room = MakeRaycastRoom();
  constexpr UINT HALF_VIEW = 32;
  constexpr float NO_MARCH = 0.00001f;
  const auto full = RunRaycast(patched.code, room, 64, 0.f, 7.f);
  const auto half = RunRaycast(patched.code, room, 128, 0.5f, 7.f);
  const auto half_game = RunRaycast(game, room, 128, 0.f, 7.f);
  const auto half_unbound = RunRaycast(patched.code, room, 128, 0.f, 7.f);
  const auto half_near = RunRaycast(patched.code, room, 128, 0.5f, 0.2f);
  CHECK(full.size() == 32 * 32 && half.size() == 64 * 64 && half_game.size() == 64 * 64 && half_unbound.size() == 64 * 64 && half_near.size() == 64 * 64,
        "raycast: outputs");
  if (full.size() != 32 * 32 || half.size() != 64 * 64 || half_game.size() != 64 * 64 || half_unbound.size() != 64 * 64 || half_near.size() != 64 * 64) return;
  const auto length = [](float encoded) { return -std::log2(encoded / 65504.f); };
  // The same march in the view's texels: the same hit (x) and, where it marched, half its length in the twice as wide texture's uv.
  const auto same = [&](const Float4& at_full, const Float4& at_half) {
    if (at_full[0] != at_half[0]) return false;
    if (at_full[1] == NO_MARCH || at_half[1] == NO_MARCH) return at_full[1] == at_half[1];
    return std::fabs(length(at_half[1]) - (length(at_full[1]) / 2.f)) <= 1e-4f * std::max(1.f, length(at_full[1]));
  };
  int equal = 0;
  int hits = 0;
  int marched = 0;
  int game_differs = 0;
  int unbound_differs = 0;
  int near_differs = 0;
  for (UINT y = 0; y < HALF_VIEW; ++y) {
    for (UINT x = 0; x < HALF_VIEW; ++x) {
      const auto& a = full[(y * HALF_VIEW) + x];
      equal += same(a, half[(y * 64) + x]) ? 1 : 0;
      hits += (a[0] == 1.f) ? 1 : 0;
      marched += (a[1] != NO_MARCH) ? 1 : 0;
      game_differs += same(a, half_game[(y * 64) + x]) ? 0 : 1;
      unbound_differs += same(a, half_unbound[(y * 64) + x]) ? 0 : 1;
      near_differs += same(a, half_near[(y * 64) + x]) ? 0 : 1;
    }
  }
  constexpr int PIXELS = HALF_VIEW * HALF_VIEW;
  CHECK(equal == PIXELS && hits > PIXELS / 8 && marched - hits > PIXELS / 8 && game_differs > PIXELS / 4 && unbound_differs > PIXELS / 4,
        "raycast 50%% vs 100%%: %d of %d the same (hits %d, marched %d); CONTROLS the game's bytes %d, cb12 unbound %d differ", equal, PIXELS, hits, marched,
        game_differs, unbound_differs);
  std::printf("raycast 021D7515 patched (%u positions, %u projected reads) at 50%% vs 100%%: %d of %d half-size pixels the same march (hits %d, "
              "misses %d, not marched %d; the rest of the targets 7); CONTROLS the game's bytes %d, cb12 unbound %d differ; with the rest of the "
              "depth 0.2 (near, not the far a cleared depth holds) %d differ\n",
              patched.ndc, patched.projected, equal, PIXELS, hits, marched - hits, PIXELS - marched, game_differs, unbound_differs, near_differs);
}

// The luma statistics (compute_luma_stats' u1: minimum, maximum, sum) and its bloom source (u0, the game's 512 x 512) of
// `code` over `scene` (LUMA_WIDTH x LUMA_HEIGHT: a 4K screen), after the game's clear `clear` on `stats` (16 bytes, raw),
// Modded Auto Exposure's rows in b13 and `last_sum` at t1 (null: unbound), on `device`. `average_luma`: Pharaoh's
// g_avg_luma_scene (c1.x; 0: no last average, its stock path); `hdr`: b13's output mode (Pharaoh's cap acts only in HDR).
constexpr UINT LUMA_WIDTH = 3840;
constexpr UINT LUMA_HEIGHT = 2160;

struct LumaRun {
  std::array<uint32_t, 3> stats = {};
  std::vector<Float4> source;
};

// `bloom_source`: Warhammer's (the source at u0, the statistics at u1); Pharaoh's and Troy's write the statistics alone at u0.
template <typename Injected>
static LumaRun RunLuma(std::span<const uint8_t> code, std::span<const uint8_t> clear, ID3D11ShaderResourceView* scene, ID3D11Buffer* stats,
                       ID3D11ShaderResourceView* last_sum, float protection, float stops, bool bloom_source = true, float average_luma = 0.f,
                       float hdr = 1.f) {
  ComPtr<ID3D11ComputeShader> shader;
  ComPtr<ID3D11ComputeShader> clear_shader;
  if (FAILED(device->CreateComputeShader(code.data(), code.size(), nullptr, shader.GetAddressOf()))
      || FAILED(device->CreateComputeShader(clear.data(), clear.size(), nullptr, clear_shader.GetAddressOf()))) {
    return {};
  }
  const D3D11_UNORDERED_ACCESS_VIEW_DESC raw = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_UAV_DIMENSION_BUFFER,
                                                .Buffer = {.FirstElement = 0, .NumElements = 4, .Flags = D3D11_BUFFER_UAV_FLAG_RAW}};
  ComPtr<ID3D11UnorderedAccessView> stats_view;
  device->CreateUnorderedAccessView(stats, &raw, stats_view.GetAddressOf());
  context->CSSetShader(clear_shader.Get(), nullptr, 0);
  context->CSSetUnorderedAccessViews(0, 1, stats_view.GetAddressOf(), nullptr);
  context->Dispatch(1, 1, 1);
  context->ClearState();
  std::array<float, 32 * 4> camera = {};
  for (const size_t reg : {29u, 31u}) {
    camera[(reg * 4) + 0] = static_cast<float>(LUMA_WIDTH);
    camera[(reg * 4) + 1] = static_cast<float>(LUMA_HEIGHT);
    camera[(reg * 4) + 2] = 1.f / static_cast<float>(LUMA_WIDTH);
    camera[(reg * 4) + 3] = 1.f / static_cast<float>(LUMA_HEIGHT);
  }
  // luma_stats_buffer: black, -, -, white; Pharaoh's g_avg_luma_scene (c1.x).
  const std::array<float, 8> limits = {0.001f, 0.5f, 0.05f, 64.f, average_luma};
  Injected injected = {};
  injected.hdr = hdr;
  injected.auto_exposure_highlight_protection = protection;
  injected.auto_exposure_highlight_headroom_stops = stops;
  std::vector<uint8_t> injected_bytes((sizeof(injected) + 15) & ~size_t{15});
  std::memcpy(injected_bytes.data(), &injected, sizeof(injected));
  const std::array<ID3D11Buffer*, 2> buffers = {Constants(camera.data(), sizeof(camera)).Detach(), Constants(limits.data(), sizeof(limits)).Detach()};
  const auto settings_buffer = Constants(injected_bytes.data(), static_cast<UINT>(injected_bytes.size()));
  const auto source = Texture(512, 512, nullptr, D3D11_BIND_UNORDERED_ACCESS);
  ComPtr<ID3D11UnorderedAccessView> source_view;
  device->CreateUnorderedAccessView(source.Get(), nullptr, source_view.GetAddressOf());
  const D3D11_SAMPLER_DESC bilinear = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                       .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  device->CreateSamplerState(&bilinear, sampler.GetAddressOf());
  const std::array<ID3D11UnorderedAccessView*, 2> outputs = {source_view.Get(), stats_view.Get()};
  context->CSSetShader(shader.Get(), nullptr, 0);
  context->CSSetConstantBuffers(0, 2, buffers.data());
  context->CSSetConstantBuffers(13, 1, settings_buffer.GetAddressOf());
  context->CSSetShaderResources(0, 1, &scene);
  if (last_sum != nullptr) context->CSSetShaderResources(1, 1, &last_sum);
  context->CSSetSamplers(0, 1, sampler.GetAddressOf());
  if (bloom_source) {
    context->CSSetUnorderedAccessViews(0, 2, outputs.data(), nullptr);
  } else {
    context->CSSetUnorderedAccessViews(0, 1, stats_view.GetAddressOf(), nullptr);
  }
  context->Dispatch(64, 64, 1);
  context->ClearState();
  for (auto* buffer : buffers) buffer->Release();
  const D3D11_BUFFER_DESC staging_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
  ComPtr<ID3D11Buffer> staging;
  device->CreateBuffer(&staging_desc, nullptr, staging.GetAddressOf());
  context->CopyResource(staging.Get(), stats);
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  LumaRun run;
  if (SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
    std::memcpy(run.stats.data(), mapped.pData, 12);
    context->Unmap(staging.Get(), 0);
  }
  if (bloom_source) run.source = Read(source.Get());
  return run;
}

// Part 25's 4K scene (a lit gradient 0.05 - 2.5, fire specks 30 and a sun 400, past the white limit 64), its statistics
// buffer and the add-on's copy of last frame's sum, on `device`.
struct LumaScene {
  ComPtr<ID3D11ShaderResourceView> scene;
  ComPtr<ID3D11Buffer> stats;
  ComPtr<ID3D11Buffer> kept;
  ComPtr<ID3D11ShaderResourceView> kept_view;
};

static LumaScene MakeLumaScene() {
  std::vector<Float4> texels(static_cast<size_t>(LUMA_WIDTH) * LUMA_HEIGHT);
  for (UINT y = 0; y < LUMA_HEIGHT; ++y) {
    for (UINT x = 0; x < LUMA_WIDTH; ++x) {
      const float lit = 0.05f + (2.45f * static_cast<float>(x + y) / static_cast<float>(LUMA_WIDTH + LUMA_HEIGHT - 2));
      Float4 texel = {lit, lit * 0.8f, lit * 0.6f, 1.f};
      if ((x * 7 + y * 13) % 97 == 0) texel = {30.f, 12.f, 3.f, 1.f};
      if (x >= 3000 && x < 3180 && y >= 150 && y < 330) texel = {400.f, 380.f, 300.f, 1.f};
      texels[(static_cast<size_t>(y) * LUMA_WIDTH) + x] = texel;
    }
  }
  const D3D11_TEXTURE2D_DESC scene_desc = {.Width = LUMA_WIDTH, .Height = LUMA_HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                           .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA scene_data = {.pSysMem = texels.data(), .SysMemPitch = LUMA_WIDTH * 16};
  ComPtr<ID3D11Texture2D> scene_texture;
  device->CreateTexture2D(&scene_desc, &scene_data, scene_texture.GetAddressOf());
  LumaScene made;
  device->CreateShaderResourceView(scene_texture.Get(), nullptr, made.scene.GetAddressOf());
  const D3D11_BUFFER_DESC stats_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_UNORDERED_ACCESS,
                                        .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
  const D3D11_BUFFER_DESC kept_desc = {.ByteWidth = 16, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                       .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS};
  device->CreateBuffer(&stats_desc, nullptr, made.stats.GetAddressOf());
  device->CreateBuffer(&kept_desc, nullptr, made.kept.GetAddressOf());
  const D3D11_SHADER_RESOURCE_VIEW_DESC kept_view_desc = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX,
                                                          .BufferEx = {.FirstElement = 0, .NumElements = 4, .Flags = D3D11_BUFFEREX_SRV_FLAG_RAW}};
  device->CreateShaderResourceView(made.kept.Get(), &kept_view_desc, made.kept_view.GetAddressOf());
  return made;
}

// The runs of a shader with the race (R-642, R-646): each kind this many times, interleaved (the same GPU state for each).
constexpr int LUMA_GPU_RUNS = 48;

// The game's luma statistics with its own barrier (the sync before its group's sum is read) copied behind its set of the
// groupshared statistics: its program without its race. Empty: not that shape.
static std::vector<uint8_t> WithBarrier(std::span<const uint8_t> game) {
  constexpr uint32_t STORE_RAW = 166;
  constexpr uint32_t STORE_STRUCTURED = 168;
  constexpr uint32_t ATOMIC_AND = 169;
  constexpr uint32_t ATOMIC_UMIN = 177;
  constexpr uint32_t SYNC = 190;
  auto program = twattila::dxbc::Read(game);
  auto& tokens = program.tokens;
  size_t temps_at = 0;
  size_t set_end = 0;
  size_t length = 0;
  bool added = false;
  for (size_t at = (tokens.empty() ? 0 : twattila::dxbc::internal::FirstInstruction(tokens, &temps_at)); at != 0 && at < tokens.size(); at += length) {
    length = twattila::dxbc::Length(tokens, at);
    if (length == 0) return {};
    const uint32_t opcode = tokens[at] & 0x7FF;
    if (!added && (opcode == STORE_RAW || opcode == STORE_STRUCTURED)) set_end = at + length;
    if (opcode >= ATOMIC_AND && opcode <= ATOMIC_UMIN) added = true;  // the set is over
    if (opcode == SYNC) {
      if (!added || set_end == 0) return {};
      const std::vector<uint32_t> barrier(tokens.begin() + at, tokens.begin() + at + length);
      tokens.insert(tokens.begin() + set_end, barrier.begin(), barrier.end());
      tokens[1] += static_cast<uint32_t>(length);
      return twattila::dxbc::Write(game, program);
    }
  }
  return {};
}

// `game_name`'s compute_luma_stats `hash` (ours: the build's embed/0x<hash>.cso in `include`, its settings `Injected`) after
// its clear `clear_hash`.
template <typename Injected>
static void TestLuma(const std::string& root, const std::string& include, const std::string& dump, uint32_t hash, uint32_t clear_hash, const char* game_name) {
  const auto game = GameBytes(dump, hash);
  const auto clear = GameBytes(dump, clear_hash);
  const auto ours = Bytes(std::format("{}/build/{}/embed/0x{:08X}.cso", root, include, hash));
  const auto fix = Bytes(std::format("{}/build/{}/embed/autoexposure00_meter_fix.cso", root, include));
  const auto raceless = WithBarrier(game);
  if (game.empty() || clear.empty() || ours.empty() || fix.empty() || raceless.empty()) {
    CHECK(false, "luma: %s's %08X / %08X's bytes, ours, the fix's, the game's with its barrier copied", game_name, hash, clear_hash);
    return;
  }
  // CONTROL: ours (Modded Auto Exposure's and the fix's source) without its barrier, compiled here.
  const std::string source_path = std::format("{}/src/games/{}/shaders/autoexposure00_0x{:08X}.cs_5_0.hlsl", root, include.substr(0, include.find('.')), hash);
  std::string source_text = ReadText(source_path);
  std::erase(source_text, '\r');
  const D3D_SHADER_MACRO fix_macros[] = {{"AUTO_EXPOSURE_METER_FIX", "1"}, {nullptr, nullptr}};
  const auto mutant_code = CompileText(Without(source_text, "  g_luma_stats[2] = 0u;\n  GroupMemoryBarrierWithGroupSync();\n", "  g_luma_stats[2] = 0u;\n"), source_path,
                                       "main", "cs_5_0", fix_macros);
  const std::span<const uint8_t> mutant(static_cast<const uint8_t*>(mutant_code->GetBufferPointer()), mutant_code->GetBufferSize());
  // The add-on's choice (twwarhammer2/modded_auto_exposure.hpp LumaStatsCode, copied by run.ps1): both rows off none, so
  // the game's own bytes run (R-642); Modded Auto Exposure ours; the Exposure Meter Fix the fix, with the other row or not.
  const auto chosen_off = luma_select::LumaStatsCode(false, false, ours, fix);
  const auto chosen_protection = luma_select::LumaStatsCode(true, false, ours, fix);
  const auto chosen_fix = luma_select::LumaStatsCode(false, true, ours, fix);
  const bool choice_right = chosen_off.empty() && chosen_protection.data() == ours.data() && chosen_fix.data() == fix.data()
                            && luma_select::LumaStatsCode(true, true, ours, fix).data() == fix.data();
  CHECK(choice_right, "luma: %s: the add-on's choice: off none %d, Modded Auto Exposure ours %d, the fix the fix %d", game_name,
        chosen_off.empty(), chosen_protection.data() == ours.data(), chosen_fix.data() == fix.data());
  const std::span<const uint8_t> addon_off = chosen_off.empty() ? std::span<const uint8_t>(game) : chosen_off;
  const auto same_source = [](const LumaRun& run, const LumaRun& other) {
    return run.source.size() == 512 * 512 && run.source.size() == other.source.size()
           && std::memcmp(run.source.data(), other.source.data(), other.source.size() * 16) == 0;
  };
  // Each kind LUMA_GPU_RUNS times, interleaved (the same GPU state for each): the game's bytes, the add-on's off (its choice
  // above: the game's bytes, R-642), ours with Modded Auto Exposure off (the add-on's off before R-642), the fix, the
  // fix without its barrier and the game's bytes with one.
  constexpr int RUNS = LUMA_GPU_RUNS;
  std::vector<LumaRun> game_runs;
  std::vector<LumaRun> addon_off_runs;
  std::vector<LumaRun> off_runs;
  std::vector<LumaRun> fixed_runs;
  std::vector<LumaRun> mutant_runs;
  int raceless_differ = 0;  // the fix's run not the raceless game's, bit for bit
  // Modded Auto Exposure's other settings, with last frame's sum at t1 as the add-on binds it (its source compared at once).
  struct Setting {
    const char* name;
    float protection;
    float stops;
    bool last_sum;
    bool barrier = true;  // false: CONTROL, ours without it
    int source_differ = 0;
    std::vector<std::array<uint32_t, 3>> stats;
    std::vector<uint32_t> last_sums;
  };
  std::array<Setting, 5> settings = {{{.name = "off, last frame's sum bound", .protection = 0.f, .stops = 1.f, .last_sum = true},
                                      {.name = "on without last frame's sum", .protection = 1.f, .stops = 1.f, .last_sum = false},
                                      {.name = "on, Sensitivity 16", .protection = 1.f, .stops = 16.f, .last_sum = true},
                                      {.name = "on, Sensitivity 1", .protection = 1.f, .stops = 1.f, .last_sum = true},
                                      {.name = "on, Sensitivity 1, CONTROL without the barrier", .protection = 1.f, .stops = 1.f, .last_sum = true, .barrier = false}}};
  {
    const auto scene = MakeLumaScene();
    const auto run_luma = [&](std::span<const uint8_t> code, ID3D11ShaderResourceView* last_sum, float protection, float stops) {
      return RunLuma<Injected>(code, clear, scene.scene.Get(), scene.stats.Get(), last_sum, protection, stops);
    };
    for (int run = 0; run < RUNS; ++run) {
      game_runs.push_back(run_luma(game, nullptr, 0.f, 4.f));
      addon_off_runs.push_back(run_luma(addon_off, nullptr, 0.f, 4.f));
      fixed_runs.push_back(run_luma(chosen_fix, nullptr, 0.f, 4.f));
      mutant_runs.push_back(run_luma(mutant, nullptr, 0.f, 4.f));
      const auto game_raceless = run_luma(raceless, nullptr, 0.f, 4.f);
      raceless_differ += (game_raceless.stats == fixed_runs.back().stats && same_source(game_raceless, fixed_runs.back())) ? 0 : 1;
      off_runs.push_back(run_luma(ours, nullptr, 0.f, 4.f));
      // As the add-on at the clear: last frame's sum (bytes 8 - 11 of the game's statistics) into ours.
      const D3D11_BOX sum_bytes = {.left = 8, .top = 0, .front = 0, .right = 12, .bottom = 1, .back = 1};
      context->CopySubresourceRegion(scene.kept.Get(), 0, 0, 0, 0, scene.stats.Get(), 0, &sum_bytes);
      for (Setting& setting : settings) {
        const auto drawn = run_luma(setting.barrier ? chosen_protection : mutant, setting.last_sum ? scene.kept_view.Get() : nullptr, setting.protection, setting.stops);
        setting.source_differ += same_source(drawn, game_runs[0]) ? 0 : 1;
        setting.stats.push_back(drawn.stats);
        setting.last_sums.push_back(off_runs.back().stats[2]);
      }
    }
  }
  const auto& reference = game_runs[0];
  const auto [lowest, highest] = std::ranges::minmax_element(game_runs, {}, [](const LumaRun& run) { return run.stats[2]; });
  const int64_t game_low = lowest->stats[2];
  const int64_t game_high = highest->stats[2];
  const int64_t spread = game_high - game_low;
  // The off bar: the game's own sums' range, widened by that range on each side (more draws of the same race may land
  // past the range; a sum outside the widened range is another program).
  const auto in_off_bar = [&](uint32_t sum) { return sum >= game_low - spread && sum <= game_high + spread; };
  // Each texel's quantised luma (the shader's, from the game's bloom source: its w the luma) and their sum, which no race loses.
  const float black = 0.001f;
  std::vector<uint32_t> quantised;
  uint32_t true_sum = 0;
  for (const auto& texel : reference.source) {
    const float limited = std::min(64.f, std::max(black, texel[3]));
    // ftou saturates: the white limit's 2^32 is 0xFFFFFFFF.
    quantised.push_back(static_cast<uint32_t>(std::min(4294967295.0, static_cast<double>(4.2949673e+009f * ((limited - black) / (64.f - black))))));
    true_sum += quantised.back() >> 18;
  }
  std::ranges::sort(quantised);
  // The minimum races too (a late set wipes a wave's InterlockedMin as well; er1_'s 48 runs: the game's 1 - 2 of 48 above the
  // true one, ours before its barrier 29 of 48, the same two values): a racy minimum is some texel's quantised luma (within 2 of the
  // CPU's: its divide rounds) at or above the true one, the fix's.
  const uint32_t fixed_min = fixed_runs[0].stats[0];
  const auto racy_min = [&](uint32_t min) {
    const auto nearest = std::ranges::lower_bound(quantised, (min > 2u) ? (min - 2u) : 0u);
    return min >= fixed_min && nearest != quantised.end() && *nearest <= min + 2u;
  };
  const auto same_max = [&](const LumaRun& run) { return run.stats[1] == reference.stats[1]; };
  // R-642's A/A: the runs whose minimum is not the true one. Two counts are the same rate when their difference is within
  // 3 sigma (Poisson) + 2.
  const auto same_race_rate = [](int raced, int reference_raced) {
    return std::abs(raced - reference_raced) <= (3.0 * std::sqrt(static_cast<double>(raced + reference_raced))) + 2.0;
  };
  int game_min_max_moved = 0;
  int game_source_moved = 0;
  int addon_off_min_max_differ = 0;
  int addon_off_source_differ = 0;
  int addon_off_outside = 0;
  int off_min_max_differ = 0;
  int off_source_differ = 0;
  int off_outside = 0;
  int fixed_moved = 0;
  int fixed_max_differ = 0;
  int fixed_source_differ = 0;
  int mutant_sums_differ = 0;
  int game_raced = 0;
  int addon_off_raced = 0;
  int off_raced = 0;
  std::string game_sums;
  std::string addon_off_sums;
  std::string off_sums;
  std::string mutant_sums;
  std::string game_mins;
  std::string addon_off_mins;
  std::string off_mins;
  for (int run = 0; run < RUNS; ++run) {
    game_min_max_moved += (racy_min(game_runs[run].stats[0]) && same_max(game_runs[run])) ? 0 : 1;
    game_source_moved += same_source(game_runs[run], reference) ? 0 : 1;
    addon_off_min_max_differ += (racy_min(addon_off_runs[run].stats[0]) && same_max(addon_off_runs[run])) ? 0 : 1;
    addon_off_source_differ += same_source(addon_off_runs[run], reference) ? 0 : 1;
    addon_off_outside += in_off_bar(addon_off_runs[run].stats[2]) ? 0 : 1;
    off_min_max_differ += (off_runs[run].stats[0] == fixed_min && same_max(off_runs[run])) ? 0 : 1;
    off_source_differ += same_source(off_runs[run], reference) ? 0 : 1;
    off_outside += (off_runs[run].stats[2] == fixed_runs[0].stats[2]) ? 0 : 1;
    fixed_moved += (fixed_runs[run].stats == fixed_runs[0].stats && same_source(fixed_runs[run], fixed_runs[0])) ? 0 : 1;
    fixed_max_differ += same_max(fixed_runs[run]) ? 0 : 1;
    fixed_source_differ += same_source(fixed_runs[run], reference) ? 0 : 1;
    mutant_sums_differ += (mutant_runs[run].stats[2] == mutant_runs[0].stats[2]) ? 0 : 1;
    game_raced += (game_runs[run].stats[0] != fixed_min) ? 1 : 0;
    addon_off_raced += (addon_off_runs[run].stats[0] != fixed_min) ? 1 : 0;
    off_raced += (mutant_runs[run].stats[0] != fixed_min) ? 1 : 0;  // ours without the barrier
    game_sums += std::format(" {:08X}", game_runs[run].stats[2]);
    addon_off_sums += std::format(" {:08X}", addon_off_runs[run].stats[2]);
    off_sums += std::format(" {:08X}", off_runs[run].stats[2]);
    game_mins += std::format(" {:08X}", game_runs[run].stats[0]);
    addon_off_mins += std::format(" {:08X}", addon_off_runs[run].stats[0]);
    off_mins += std::format(" {:08X}", off_runs[run].stats[0]);
    mutant_sums += std::format(" {:08X}", mutant_runs[run].stats[2]);
  }
  const uint32_t fixed_sum = fixed_runs[0].stats[2];
  const double fixed_from_true = std::fabs(static_cast<double>(fixed_sum) - static_cast<double>(true_sum)) / static_cast<double>(true_sum);
  const uint32_t true_min = quantised.front();
  const bool fixed_min_true = fixed_min + 2u >= true_min && fixed_min <= true_min + 2u;
  const bool addon_off_rate_same = same_race_rate(addon_off_raced, game_raced);
  // CONTROL: the rate of ours without its barrier is told apart from the game's.
  const bool recompile_rate_differs = !same_race_rate(off_raced, game_raced);
  for (const Setting& setting : settings) {
    const bool caps = setting.protection > 0.f && setting.last_sum && setting.stops < 16.f;
    int max_differ = 0;
    int min_differ = 0;
    int outside = 0;
    int below = 0;  // CONTROL: the capped maximum is lower than the game's
    for (size_t run = 0; run < setting.stats.size(); ++run) {
      const auto& [min, max, sum] = setting.stats[run];
      // The cap as the shader makes it from last frame's sum, within a float's rounding of the quantised value.
      const float span = 64.f - black;
      const double average = black + (static_cast<double>(span) * (static_cast<double>(setting.last_sums[run]) / 4294967296.0));
      const double ceiling = std::min(4294967295.0, 4294967296.0 * std::max((average * std::exp2(setting.stops)) - black, 0.0) / span);
      const double expected_max = caps ? std::min(static_cast<double>(reference.stats[1]), ceiling) : reference.stats[1];
      max_differ += (std::fabs(static_cast<double>(max) - expected_max) <= (caps ? 4294967296.0 * 2e-6 : 0.0)) ? 0 : 1;
      min_differ += (min == fixed_min) ? 0 : 1;
      outside += (sum == fixed_runs[0].stats[2]) ? 0 : 1;
      below += (max < reference.stats[1]) ? 1 : 0;
    }
    CHECK(max_differ == 0 && (setting.barrier ? (min_differ == 0 && outside == 0) : outside > 0) && setting.source_differ == 0 && below == (caps ? RUNS : 0),
          "luma: %s: Modded Auto Exposure %s: of %d runs %d with another max than %s, %d with a min that is not the fix's, %d with another sum, %d with "
          "another source, %d with a max under the game's", game_name, setting.name, RUNS, max_differ, caps ? "last frame's average x 2" : "the game's",
          min_differ, outside, setting.source_differ, below);
    std::printf("Modded Auto Exposure (%s, our %08X %s), %d runs: max %s in all but %d (the last %08X, the game's %08X), min a racy one in all but %d, sum "
                "within the game's bar in all but %d, the bloom's 512 x 512 source the game's in all but %d\n", game_name, hash, setting.name, RUNS,
                caps ? "last frame's average x 2" : "the game's", max_differ, setting.stats.back()[1], reference.stats[1], min_differ, outside,
                setting.source_differ);
  }
  CHECK(game_min_max_moved == 0 && game_source_moved == 0, "luma: %s on the GPU: the game's max moved or min not a racy one in %d of %d runs (%s), its source in %d",
        game_name, game_min_max_moved, RUNS, game_mins.c_str(), game_source_moved);
  CHECK(addon_off_min_max_differ == 0 && addon_off_source_differ == 0 && addon_off_outside == 0 && addon_off_rate_same,
        "luma: %s on the GPU: the add-on's off: max not the game's or min not a racy one in %d of %d runs, source in %d, sum outside the bar in %d, "
        "min raced in %d of %d (the game's %d: the same rate %d)", game_name, addon_off_min_max_differ, RUNS, addon_off_source_differ, addon_off_outside,
        addon_off_raced, RUNS, game_raced, addon_off_rate_same);
  CHECK(off_min_max_differ == 0 && off_source_differ == 0 && off_outside == 0,
        "luma: %s on the GPU: ours: max not the game's or min not the fix's in %d of %d runs (the game's%s; ours%s), source in %d, sum not the "
        "fix's in %d (the game's%s; ours%s)", game_name, off_min_max_differ, RUNS, game_mins.c_str(), off_mins.c_str(), off_source_differ, off_outside,
        game_sums.c_str(), off_sums.c_str());
  CHECK(fixed_moved == 0 && fixed_max_differ == 0 && fixed_source_differ == 0 && fixed_min_true && raceless_differ == 0
            && fixed_from_true <= 1e-6,
        "luma: %s on the GPU: Exposure Meter Fix: %d of %d runs not the first's, max not the game's in %d, source in %d, min %08X (the true %08X), sum %08X, "
        "not the game's with a barrier in %d runs, %.2e from the true %08X", game_name, fixed_moved, RUNS, fixed_max_differ, fixed_source_differ, fixed_min,
        true_min, fixed_sum, raceless_differ, fixed_from_true, true_sum);
  CHECK(!in_off_bar(fixed_sum) && mutant_sums_differ > 0 && recompile_rate_differs,
        "luma: %s on the GPU: CONTROLS: the fix's sum %08X inside the off bar %d; without its barrier %d of %d runs differ from the first (%s), its "
        "min raced in %d of %d, the game's %d (told apart %d)", game_name, fixed_sum, in_off_bar(fixed_sum), mutant_sums_differ, RUNS,
        mutant_sums.c_str(), off_raced, RUNS, game_raced, recompile_rate_differs);
  std::printf("Exposure Meter Fix (%s, GPU, %d runs each): the game's sums%s (spread %lld = %.2f %% of the lowest), mins%s (racy; max %08X and the source "
              "the same in every run: %s); the add-on's off (the game's bytes, R-642) sums%s, mins%s: max / source the game's, mins racy ones %s, sums within "
              "the bar %s; ours (the old off) sums%s, mins%s: max / source the game's, mins the fix's %s, the game's bar [%lld, %lld], sums the fix's %s; "
              "the fix: %08X in every run %s (min %08X = the true %08X, max / source the game's %s), the game's bytes with a barrier bit for bit %s; the true sum "
              "from the source %08X (the game's %.1f - %.1f %% of it); CONTROLS: the fix outside the off bar %s, without its barrier%s (%d of %d differ from "
              "the first)\n",
              game_name, RUNS, game_sums.c_str(), static_cast<long long>(spread), 100.0 * static_cast<double>(spread) / static_cast<double>(game_low),
              game_mins.c_str(), reference.stats[1], (game_min_max_moved == 0 && game_source_moved == 0) ? "yes" : "NO", addon_off_sums.c_str(),
              addon_off_mins.c_str(), (addon_off_min_max_differ == 0 && addon_off_source_differ == 0) ? "yes" : "NO", (addon_off_outside == 0) ? "yes" : "NO",
              off_sums.c_str(), off_mins.c_str(), (off_min_max_differ == 0 && off_source_differ == 0) ? "yes" : "NO", static_cast<long long>(game_low - spread),
              static_cast<long long>(game_high + spread), (off_outside == 0) ? "yes" : "NO", fixed_sum, (fixed_moved == 0) ? "yes" : "NO", fixed_min,
              true_min, (fixed_max_differ == 0 && fixed_source_differ == 0) ? "yes" : "NO", (raceless_differ == 0) ? "yes" : "NO", true_sum,
              100.0 * static_cast<double>(game_low) / true_sum, 100.0 * static_cast<double>(game_high) / true_sum, in_off_bar(fixed_sum) ? "NO" : "yes",
              mutant_sums.c_str(), mutant_sums_differ, RUNS);
  std::printf("R-642 A/A (%s, GPU, %d runs each): min raced (not the true %08X) in the game's %d, the add-on's off %d (the same rate: %s), ours without its barrier "
              "%d (CONTROL told apart: %s)\n",
              game_name, RUNS, fixed_min, game_raced, addon_off_raced, addon_off_rate_same ? "yes" : "NO", off_raced,
              recompile_rate_differs ? "yes" : "NO");
}

// Part 25's sum-only luma statistics (R-642, R-646): `game_name`'s `hash` (Pharaoh BAF987B3, Troy F9B80B32) after the clear
// 242CA153, the sum alone at u0's byte 8, no barrier between the groupshared set and the adds. Ours (`has_ours`: Pharaoh's
// Modded Auto Exposure, the build's embed/0x<hash>.cso in `folder`.include) and the fix (embed/autoexposure00_meter_fix.cso;
// its source `fix_source` under src/games), both with a barrier there.
template <typename Injected>
static void TestLumaSum(const std::string& root, const std::string& folder, const std::string& dump, uint32_t hash, bool has_ours,
                        const std::string& fix_source, const char* game_name) {
  const auto game = GameBytes(dump, hash);
  const auto clear = GameBytes(dump, 0x242CA153);
  const auto ours = has_ours ? Bytes(std::format("{}/build/{}.include/embed/0x{:08X}.cso", root, folder, hash)) : std::vector<uint8_t>{};
  const auto fix = Bytes(std::format("{}/build/{}.include/embed/autoexposure00_meter_fix.cso", root, folder));
  const auto raceless = WithBarrier(game);
  if (game.empty() || clear.empty() || (has_ours && ours.empty()) || fix.empty() || raceless.empty()) {
    CHECK(false, "luma: %s's %08X / 242CA153's bytes, ours, the fix's, the game's with its barrier copied", game_name, hash);
    return;
  }
  // The fix's source without its barrier (the first in the file: the game's own comes after the adds), compiled here.
  const std::string source_path = std::format("{}/src/games/{}", root, fix_source);
  std::string source_text = ReadText(source_path);
  std::erase(source_text, '\r');
  const D3D_SHADER_MACRO fix_macros[] = {{"AUTO_EXPOSURE_METER_FIX", "1"}, {nullptr, nullptr}};
  const auto mutant_code = CompileText(Without(source_text, "  GroupMemoryBarrierWithGroupSync();\n", ""), source_path, "main", "cs_5_0", fix_macros);
  const std::span<const uint8_t> mutant(static_cast<const uint8_t*>(mutant_code->GetBufferPointer()), mutant_code->GetBufferSize());
  // The add-on's choice (LumaStatsCode): off none, the game's own bytes (R-642); Pharaoh's Modded Auto Exposure ours; the fix.
  // RENODX_TW_TEST_LUMA_OFF_OURS=1 (Pharaoh): the off choice made ours, a wrong LumaStatsCode, so this identity check FAILs
  // (the KS arm below runs it too; by its sums alone it tells ours apart only some runs).
  const bool off_is_ours = has_ours && GetEnvironmentVariableA("RENODX_TW_TEST_LUMA_OFF_OURS", nullptr, 0) != 0;
  const std::span<const uint8_t> chosen_off =
      (off_is_ours ? std::span<const uint8_t>(ours) : luma_select::LumaStatsCode(false, false, ours, fix));
  const auto chosen_fix = luma_select::LumaStatsCode(false, true, ours, fix);
  const bool choice_right = chosen_off.empty() && chosen_fix.data() == fix.data()
                            && (!has_ours || luma_select::LumaStatsCode(true, false, ours, fix).data() == ours.data());
  CHECK(choice_right, "luma: %s: the add-on's choice: off none (the game's bytes) %d, the fix the fix %d%s", game_name, chosen_off.empty(),
        chosen_fix.data() == fix.data(), off_is_ours ? " (RENODX_TW_TEST_LUMA_OFF_OURS: off ours)" : "");
  const std::span<const uint8_t> addon_off = chosen_off.empty() ? std::span<const uint8_t>(game) : chosen_off;
  const auto sum_of = [&](std::span<const uint8_t> code, const LumaScene& scene, float average_luma = 0.f, float protection = 0.f, float hdr = 1.f) {
    return RunLuma<Injected>(code, clear, scene.scene.Get(), scene.stats.Get(), nullptr, protection, 2.f, false, average_luma, hdr).stats[2];
  };
  constexpr int RUNS = LUMA_GPU_RUNS;
  std::vector<uint32_t> game_sums;
  std::vector<uint32_t> addon_off_sums;
  std::vector<uint32_t> off_sums;
  std::vector<uint32_t> fixed_sums;
  std::vector<uint32_t> mutant_sums;
  std::vector<uint32_t> raceless_sums;
  // Last frame's average for the centring path (c1.x > 0); Pharaoh's cap at Sensitivity 2: 1.2, under the specks and the sun.
  constexpr float AVERAGE = 0.3f;
  std::vector<uint32_t> averaged_game_sums;  // twice as many, as the game's and the add-on's off together
  std::vector<uint32_t> averaged_off_sums;
  std::vector<uint32_t> averaged_fixed_sums;
  std::vector<uint32_t> averaged_mutant_sums;
  std::vector<uint32_t> averaged_raceless_sums;
  uint32_t averaged_fix_sdr_on = 0;
  uint32_t averaged_fix_hdr_on = 0;
  {
    const auto scene = MakeLumaScene();
    for (int run = 0; run < RUNS; ++run) {
      game_sums.push_back(sum_of(game, scene));
      addon_off_sums.push_back(sum_of(addon_off, scene));
      if (has_ours) off_sums.push_back(sum_of(ours, scene));
      fixed_sums.push_back(sum_of(chosen_fix, scene));
      mutant_sums.push_back(sum_of(mutant, scene));
      raceless_sums.push_back(sum_of(raceless, scene));
      averaged_game_sums.push_back(sum_of(game, scene, AVERAGE));
      averaged_game_sums.push_back(sum_of(game, scene, AVERAGE));
      if (has_ours) averaged_off_sums.push_back(sum_of(ours, scene, AVERAGE));
      averaged_fixed_sums.push_back(sum_of(chosen_fix, scene, AVERAGE));
      averaged_mutant_sums.push_back(sum_of(mutant, scene, AVERAGE));
      averaged_raceless_sums.push_back(sum_of(raceless, scene, AVERAGE));
    }
    averaged_fix_sdr_on = sum_of(chosen_fix, scene, AVERAGE, 1.f, 0.f);
    averaged_fix_hdr_on = sum_of(chosen_fix, scene, AVERAGE, 1.f, 1.f);
  }
  // Each kind's spread (its highest - lowest, % of its lowest), runs not the first's, and its list.
  struct Spread {
    uint32_t low = 0;
    uint32_t high = 0;
    int differ = 0;
    std::string list;
  };
  const auto spread_of = [](const std::vector<uint32_t>& sums) {
    Spread spread;
    if (sums.empty()) return spread;
    const auto [lowest, highest] = std::ranges::minmax_element(sums);
    spread.low = *lowest;
    spread.high = *highest;
    for (const uint32_t sum : sums) {
      spread.differ += (sum == sums[0]) ? 0 : 1;
      spread.list += std::format(" {:08X}", sum);
    }
    return spread;
  };
  const auto percent = [](const Spread& spread) { return 100.0 * static_cast<double>(spread.high - spread.low) / static_cast<double>(spread.low); };
  const auto game_spread = spread_of(game_sums);
  const auto addon_off_spread = spread_of(addon_off_sums);
  const auto off_spread = spread_of(off_sums);
  // The off bar as Warhammer's: the range of the game's bytes' sums widened by that range on each side.
  struct Bar {
    int64_t low = 0;
    int64_t high = 0;
    bool Holds(uint32_t sum) const { return sum >= low && sum <= high; }
  };
  const auto bar_of = [&](const std::vector<uint32_t>& sums) {
    const auto spread = spread_of(sums);
    const int64_t range = static_cast<int64_t>(spread.high) - spread.low;
    return Bar{.low = spread.low - range, .high = spread.high + range};
  };
  std::vector<uint32_t> all_game_sums = game_sums;
  all_game_sums.insert(all_game_sums.end(), addon_off_sums.begin(), addon_off_sums.end());
  // The fix without its barrier, the game's program with its race, against the game's bytes; the fix and ours with its row off,
  // without the race, against the game's bytes with a barrier, bit for bit. CONTROLS: the fix outside the bar, its barrier-less
  // build never at the raceless sum and not one sum.
  const auto judge = [&](const char* average, const std::vector<uint32_t>& game_all, const std::vector<uint32_t>& recompile, const std::vector<uint32_t>& fixed,
                         const std::vector<uint32_t>& barrierless, const std::vector<uint32_t>& game_raceless) {
    const Bar bar = bar_of(game_all);
    const auto outside = [&](const std::vector<uint32_t>& sums) { return std::ranges::count_if(sums, [&](uint32_t sum) { return !bar.Holds(sum); }); };
    const auto recompile_outside = std::ranges::count_if(recompile, [&](uint32_t sum) { return sum != game_raceless[0]; });  // ours has the barrier
    const auto barrierless_outside = outside(barrierless);
    const bool fixed_exact = std::ranges::all_of(fixed, [&](uint32_t sum) { return sum == game_raceless[0]; })
                             && std::ranges::all_of(game_raceless, [&](uint32_t sum) { return sum == game_raceless[0]; });
    CHECK(recompile_outside == 0 && barrierless_outside == 0, "luma: %s (%s): the game's bar [%08llX, %08llX]: ours off%s not the raceless sum %lld, the fix without its barrier%s outside %lld",
          game_name, average, bar.low, bar.high, spread_of(recompile).list.c_str(), recompile_outside, spread_of(barrierless).list.c_str(), barrierless_outside);
    CHECK(fixed_exact, "luma: %s (%s): the fix%s, the game's bytes with a barrier%s", game_name, average, spread_of(fixed).list.c_str(),
          spread_of(game_raceless).list.c_str());
    const auto barrierless_right = std::ranges::count(barrierless, game_raceless[0]);
    CHECK(!bar.Holds(fixed[0]) && spread_of(barrierless).differ > 0 && barrierless_right == 0,
          "luma: %s (%s): CONTROLS: the fix's sum %08X inside the bar %d; without its barrier %d of %zu not the first's, %lld the raceless sum", game_name, average,
          fixed[0], bar.Holds(fixed[0]), spread_of(barrierless).differ, barrierless.size(), barrierless_right);
    std::printf("Luma statistics (%s, %s): the game's bytes [%08X, %08X] in %zu runs, bar [%08llX, %08llX]; ours off %s, the fix without its barrier [%08X, "
                "%08X], as they should be %s; the fix %08X in every run and the game's bytes with a barrier %08X, the same %s\n", game_name, average, spread_of(game_all).low,
                spread_of(game_all).high, game_all.size(), bar.low, bar.high,
                recompile.empty() ? "(none)" : std::format("[{:08X}, {:08X}]", spread_of(recompile).low, spread_of(recompile).high).c_str(), spread_of(barrierless).low,
                spread_of(barrierless).high, (recompile_outside == 0 && barrierless_outside == 0) ? "yes" : "NO", fixed[0], game_raceless[0], fixed_exact ? "yes" : "NO");
  };
  judge("no last average", all_game_sums, off_sums, fixed_sums, mutant_sums, raceless_sums);
  judge("last average 0.3", averaged_game_sums, averaged_off_sums, averaged_fixed_sums, averaged_mutant_sums, averaged_raceless_sums);
  // Only Pharaoh's fix (`has_ours`: built from ours) reads Modded Auto Exposure's row.
  CHECK(averaged_fix_sdr_on == averaged_fixed_sums[0] && (!has_ours || averaged_fix_hdr_on != averaged_fixed_sums[0]),
        "luma: %s (last average 0.3): the fix %08X, with Modded Auto Exposure in SDR %08X; CONTROL in HDR %08X", game_name, averaged_fixed_sums[0],
        averaged_fix_sdr_on, averaged_fix_hdr_on);
  std::printf("Luma statistics (%s, last average 0.3): the fix with Modded Auto Exposure kept on in SDR %s; CONTROL in HDR %08X (%s)\n", game_name,
              (averaged_fix_sdr_on == averaged_fixed_sums[0]) ? "the same" : "NOT the same", averaged_fix_hdr_on,
              has_ours ? ((averaged_fix_hdr_on != averaged_fixed_sums[0]) ? "capped" : "NOT told apart") : "no row");
  // Two-sample Kolmogorov-Smirnov (the header's why): D the largest gap between the two empirical distributions, p its
  // asymptotic probability under one distribution (Numerical Recipes 14.3, probks, with (sqrt(ne) + 0.12 + 0.11 / sqrt(ne))).
  struct KsResult {
    double d = 0.0;
    double p = 1.0;
  };
  const auto ks = [](std::vector<uint32_t> first, std::vector<uint32_t> second) {
    KsResult result;
    if (first.empty() || second.empty()) return result;
    std::ranges::sort(first);
    std::ranges::sort(second);
    size_t i = 0;
    size_t j = 0;
    while (i < first.size() && j < second.size()) {
      const uint32_t value = std::min(first[i], second[j]);
      while (i < first.size() && first[i] == value) ++i;
      while (j < second.size() && second[j] == value) ++j;
      result.d = std::max(result.d, std::fabs((static_cast<double>(i) / first.size()) - (static_cast<double>(j) / second.size())));
    }
    const double effective = static_cast<double>(first.size() * second.size()) / static_cast<double>(first.size() + second.size());
    const double lambda = (std::sqrt(effective) + 0.12 + (0.11 / std::sqrt(effective))) * result.d;
    if (lambda < 1e-3) return result;
    double sum = 0.0;
    double sign = 2.0;
    for (int k = 1; k <= 100; ++k) {
      const double term = sign * std::exp(-2.0 * k * k * lambda * lambda);
      sum += term;
      if (std::fabs(term) < 1e-12) break;
      sign = -sign;
    }
    result.p = std::clamp(sum, 0.0, 1.0);
    return result;
  };
  constexpr double KS_ALPHA = 0.001;
  const auto addon_off_ks = ks(addon_off_sums, game_sums);
  const auto off_ks = ks(off_sums, game_sums);
  const bool addon_off_same = addon_off_ks.p >= KS_ALPHA;
  const bool off_told_apart = has_ours && off_ks.p < KS_ALPHA;
  CHECK(addon_off_same, "luma: %s on the GPU: the add-on's off against the game's: KS D %.3f, p %.2e < %.3f (its sums [%08X, %08X], the game's "
        "[%08X, %08X])", game_name, addon_off_ks.d, addon_off_ks.p, KS_ALPHA, addon_off_spread.low, addon_off_spread.high, game_spread.low,
        game_spread.high);
  std::printf("R-646 A/A (%s, GPU, %d runs each): the game's sums%s (%d of %d not the first's, spread %.2f %% of the lowest); the add-on's off (the game's "
              "bytes, R-642%s)%s (%d not the first's, spread %.2f %%, KS against the game's D %.3f p %.2e: the same at alpha %.3f %s)",
              game_name, RUNS, game_spread.list.c_str(), game_spread.differ, RUNS, percent(game_spread), off_is_ours ? "; MUTANT: ours" : "",
              addon_off_spread.list.c_str(), addon_off_spread.differ, percent(addon_off_spread), addon_off_ks.d, addon_off_ks.p, KS_ALPHA,
              addon_off_same ? "yes" : "NO");
  if (has_ours) {
    std::printf("; our recompile (the old off)%s (%d not the first's, spread %.2f %%, KS against the game's D %.3f p %.2e: told apart %s)",
                off_spread.list.c_str(), off_spread.differ, percent(off_spread), off_ks.d, off_ks.p, off_told_apart ? "yes" : "no");
  }
  std::printf("; the fix %08X (the game's %.1f - %.1f %% of it)\n", fixed_sums[0], 100.0 * static_cast<double>(game_spread.low) / fixed_sums[0],
              100.0 * static_cast<double>(game_spread.high) / fixed_sums[0]);
}

static void TestAoAlone(const std::string& games, const std::string& dump) {
  constexpr UINT SIZE = 16;
  const std::string path = games + "/twattila/rt_ambient_combine.cs_5_0.hlsl";
  const auto combine = ComputeShader(ReadText(path), path);
  std::vector<float> traced(static_cast<size_t>(SIZE) * SIZE);
  for (size_t at = 0; at < traced.size(); ++at) traced[at] = static_cast<float>(at % 64) / 64.f;  // exact in half floats too
  const D3D11_TEXTURE2D_DESC traced_desc = {.Width = SIZE, .Height = SIZE, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT,
                                            .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA traced_data = {.pSysMem = traced.data(), .SysMemPitch = SIZE * sizeof(float)};
  ComPtr<ID3D11Texture2D> traced_texture;
  ComPtr<ID3D11ShaderResourceView> traced_view;
  device->CreateTexture2D(&traced_desc, &traced_data, traced_texture.GetAddressOf());
  device->CreateShaderResourceView(traced_texture.Get(), nullptr, traced_view.GetAddressOf());
  const D3D11_SAMPLER_DESC linear = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                     .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  device->CreateSamplerState(&linear, sampler.GetAddressOf());
  // The game's AO target (`format`) cleared to `game_value` (as the collect's skip clears it), then combined with the traced
  // visibility: on top of it, or in its place (`alone`).
  const auto combined = [&](DXGI_FORMAT format, const std::array<float, 4>& game_value, bool alone) {
    const std::array<uint32_t, 4> size = {SIZE, SIZE, alone ? 1u : 0u, 0u};
    const auto size_buffer = Constants(size.data(), sizeof(size));
    const D3D11_TEXTURE2D_DESC ao_desc = {.Width = SIZE, .Height = SIZE, .MipLevels = 1, .ArraySize = 1, .Format = format,
                                          .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                          .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS};
    ComPtr<ID3D11Texture2D> ao;
    ComPtr<ID3D11UnorderedAccessView> ao_uav;
    ComPtr<ID3D11ShaderResourceView> ao_view;
    device->CreateTexture2D(&ao_desc, nullptr, ao.GetAddressOf());
    device->CreateUnorderedAccessView(ao.Get(), nullptr, ao_uav.GetAddressOf());
    device->CreateShaderResourceView(ao.Get(), nullptr, ao_view.GetAddressOf());
    context->ClearUnorderedAccessViewFloat(ao_uav.Get(), game_value.data());
    const auto output = Texture(SIZE, SIZE, nullptr, D3D11_BIND_UNORDERED_ACCESS);
    ComPtr<ID3D11UnorderedAccessView> uav;
    device->CreateUnorderedAccessView(output.Get(), nullptr, uav.GetAddressOf());
    const std::array<ID3D11ShaderResourceView*, 2> views = {ao_view.Get(), traced_view.Get()};
    context->CSSetShader(combine.Get(), nullptr, 0);
    context->CSSetConstantBuffers(0, 1, size_buffer.GetAddressOf());
    context->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
    context->CSSetSamplers(0, 1, sampler.GetAddressOf());
    context->CSSetUnorderedAccessViews(0, 1, uav.GetAddressOf(), nullptr);
    context->Dispatch((SIZE + 7) / 8, (SIZE + 7) / 8, 1);
    context->ClearState();
    return Read(output.Get());
  };
  const auto open = combined(DXGI_FORMAT_R8_UNORM, {1.f, 1.f, 1.f, 1.f}, false);
  const auto half = combined(DXGI_FORMAT_R8_UNORM, {0.5f, 0.5f, 0.5f, 0.5f}, false);
  constexpr std::array<float, 4> GAME_CHANNELS = {0.5f, 0.25f, 0.75f, 1.f};
  const auto multiplied = combined(DXGI_FORMAT_R8G8B8A8_UNORM, GAME_CHANNELS, false);
  const auto replaced = combined(DXGI_FORMAT_R8G8B8A8_UNORM, GAME_CHANNELS, true);
  int alone = 0;
  int control = 0;
  int in_place = 0;
  int kept = 0;
  int multiplied_control = 0;
  for (size_t at = 0; at < traced.size(); ++at) {
    alone += (open[at][0] == traced[at]) ? 1 : 0;
    control += (traced[at] != 0.f && half[at][0] != traced[at]) ? 1 : 0;
    in_place += (replaced[at][0] == traced[at]) ? 1 : 0;
    kept += (replaced[at][1] == multiplied[at][1] && replaced[at][2] == multiplied[at][2] && replaced[at][3] == multiplied[at][3]) ? 1 : 0;
    multiplied_control += (traced[at] != 0.f && multiplied[at][0] != traced[at]) ? 1 : 0;
  }
  const int texels = static_cast<int>(traced.size());
  CHECK(alone == texels, "the game's AO cleared to open: %d of %d combine to the traced visibility", alone, texels);
  CHECK(control > texels / 2, "CONTROL the game's AO 0.5: %d of %d differ", control, texels);
  CHECK(in_place == texels && kept == texels, "the rays in place of the game's AO 0.5: red %d of %d the traced visibility, the other channels %d of %d kept",
        in_place, texels, kept, texels);
  CHECK(multiplied_control > texels / 2, "CONTROL the multiplying combine over the game's AO 0.5: %d of %d differ", multiplied_control, texels);
  // The battle's sun shaders (ATN's traces draw CF0C5118; 230F2241 part 1's): their light from the ambient cube alone.
  int red_only = 0;
  int follows = 0;
  for (const uint32_t hash : {0xCF0C5118u, 0x230F2241u}) {
    const auto code = GameBytes(dump, hash);
    SunScene scene = {.lighting = SunLighting({0.f, 0.f, 0.f, 0.f}, {1.f, 1.f, 1.f, 1.f}, 1.f)};
    scene.ao = {0.25f, 0.f, 0.f, 0.f};
    const auto red_zero = DrawGame(code, scene);
    scene.ao = {0.25f, 1.f, 1.f, 1.f};
    const auto red_one = DrawGame(code, scene);
    scene.ao = {1.f, 0.f, 0.f, 0.f};
    const auto unoccluded = DrawGame(code, scene);
    red_only += (red_zero == red_one) ? 1 : 0;
    follows += (red_one != unoccluded && unoccluded[0] > 0.f) ? 1 : 0;
  }
  CHECK(red_only == 2, "the sun shaders read t_ssao's red only: %d of 2", red_only);
  CHECK(follows == 2, "CONTROL the sun shaders' light follows that red: %d of 2", follows);
  std::printf("rays' AO alone: the game's AO cleared to open, %d of %d combine to the traced visibility (CONTROL 0.5: %d differ); in its place "
              "(size.z) over the game's 0.5: red %d of %d the traced, other channels %d of %d kept (CONTROL multiplying: %d differ); CF0C5118 / "
              "230F2241 read t_ssao's red only: %d of 2, their light follows it: %d of 2\n",
              alone, texels, control, in_place, texels, kept, texels, multiplied_control, red_only, follows);
}

// An 8 x 8 4x multisampled texture's samples (its view as `format`: R32G32B32A32 float or uint, or R32 float for a depth
// buffer), sample by sample: pixel (x, y)'s sample s at (4x + s, y) of a 32 x 8 copy, the bits kept.
static std::vector<Float4> ReadSamples(ID3D11Texture2D* texture, DXGI_FORMAT format) {
  const D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {.Format = format, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DMS};
  ComPtr<ID3D11ShaderResourceView> view;
  if (FAILED(device->CreateShaderResourceView(texture, &view_desc, view.GetAddressOf()))) return {};
  const char* type = (format == DXGI_FORMAT_R32_FLOAT) ? "float" : (format == DXGI_FORMAT_R32G32B32A32_FLOAT) ? "float4" : "uint4";
  const std::string source = std::format("Texture2DMS<{}> t : register(t0); float4 main(float4 p : SV_Position) : SV_Target {{"
                                         " const uint2 q = uint2(p.xy); return asfloat(asuint(float4(0, 0, 0, 0)) | asuint(t.Load(int2(q.x / 4, q.y), q.x % 4))); }}",
                                         type);
  const auto code = CompileText(source, "samples", "main", "ps_5_0");
  ComPtr<ID3D11PixelShader> shader;
  if (!code || FAILED(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader.GetAddressOf()))) return {};
  const auto copy = Texture(32, 8, nullptr, D3D11_BIND_RENDER_TARGET);
  ComPtr<ID3D11RenderTargetView> rtv;
  device->CreateRenderTargetView(copy.Get(), nullptr, rtv.GetAddressOf());
  context->VSSetShader(full_screen.Get(), nullptr, 0);
  context->PSSetShader(shader.Get(), nullptr, 0);
  context->PSSetShaderResources(0, 1, view.GetAddressOf());
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  const D3D11_VIEWPORT viewport = {.Width = 32.f, .Height = 8.f, .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);
  context->Draw(3, 0);
  context->ClearState();
  return Read(copy.Get());
}

// An 8 x 8 4x multisampled 32-bit float texture drawn at sample frequency by `source` (null: not drawn).
static ComPtr<ID3D11Texture2D> SampledTarget(const char* source, ID3D11RenderTargetView** target_view) {
  const D3D11_TEXTURE2D_DESC desc = {.Width = 8, .Height = 8, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                     .SampleDesc = {.Count = 4}, .Usage = D3D11_USAGE_DEFAULT,
                                     .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET};
  ComPtr<ID3D11Texture2D> texture;
  ComPtr<ID3D11RenderTargetView> view;
  device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf());
  device->CreateRenderTargetView(texture.Get(), nullptr, view.GetAddressOf());
  if (source != nullptr) {
    const auto code = CompileText(source, "sampled target", "main", "ps_5_0");
    ComPtr<ID3D11PixelShader> shader;
    device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, shader.GetAddressOf());
    context->VSSetShader(full_screen.Get(), nullptr, 0);
    context->PSSetShader(shader.Get(), nullptr, 0);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const D3D11_VIEWPORT viewport = {.Width = 8.f, .Height = 8.f, .MaxDepth = 1.f};
    context->RSSetViewports(1, &viewport);
    context->OMSetRenderTargets(1, view.GetAddressOf(), nullptr);
    context->Draw(3, 0);
    context->ClearState();
  }
  if (target_view != nullptr) *target_view = view.Detach();
  return texture;
}

// What the battle fog's draw binds besides the game's constants (part 16).
struct FogScene {
  float strength = 1.f;     // SI.fog_strength
  float sun_scale = 1.f;    // sun_colour x this
  float sun_shadow = -1.f;  // t43, the sun's visibility in the fog (< 0: unbound)
  float lights = -1.f;      // t44, the torches' light in the fog, every channel (< 0: unbound); b9's glow 1 with it
  float smooth = 0.f;       // SI.sky_smooth (its strength 1)
};

// A battle fog pixel shader's bytes (`code`) drawn over 8 x 8 pixels, its constants by name as the game's bytes (`game`)
// name them: world = (4 x ndc x, 2 x ndc y, 16 x depth) (inv_view_projection's registers), depth 0.1 - 0.9 by pixel, the
// camera at (0, 1, -12); the fog 0 - 3 m high, its distance, clear distance (40 m) and forced fog (20 - 200 m) partial there;
// sun (0.3, -0.8, 0.5), colour (300, 280, 250), g_hdr_on 1; the sky cube's faces each their own colour. Where `game` reads a
// multisampled depth: every sample's its own, the target 4x too, its samples as ReadSamples (4 a pixel).
static std::vector<Float4> DrawFog(std::span<const uint8_t> code, std::span<const uint8_t> game, const FogScene& scene) {
  ComPtr<ID3D11PixelShader> shader;
  if (FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, shader.GetAddressOf()))) return {};
  ComPtr<ID3D11ShaderReflection> reflection;
  if (FAILED(D3DReflect(game.data(), game.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(reflection.GetAddressOf())))) return {};
  const std::vector<NamedConstant> constants = {
      {"camera_position", 0, {0.f, 1.f, -12.f}},
      {"inv_view_projection", 0, {4.f, 0.f, 0.f, 0.f, 0.f, 2.f, 0.f, 0.f, 0.f, 0.f, 16.f, 0.f, 0.f, 0.f, 0.f, 1.f}},
      {"g_screen_size", 0, {8.f, 8.f, 0.125f, 0.125f}},
      {"g_vpos_texel_offset", 0, {0.f}},
      {"g_viewport_dimensions", 0, {8.f, 8.f, 0.125f, 0.125f}},
      {"g_viewport_origin", 0, {0.f, 0.f}},
      {"sun_direction", 0, {0.3f, -0.8f, 0.5f}},
      {"sun_colour", 0, {300.f * scene.sun_scale, 280.f * scene.sun_scale, 250.f * scene.sun_scale}},
      {"g_hdr_on", 0, {1.f}},
      {"g_volume_fog_colour", 0, {0.5f, 0.6f, 0.7f}},
      {"g_fog_distance_start", 0, {0.4f}},
      {"g_fog_distance_strength", 0, {0.98f}},
      {"g_fog_distance_scale", 0, {0.5f}},
      {"g_fog_height_bottom", 0, {0.f}},
      {"g_fog_height_top", 0, {3.f}},
      {"g_fog_height_strength", 0, {0.25f}},
      {"g_fog_colour_blend", 0, {0.7f}},
      {"g_fog_clear_distance", 0, {40.f}},
      {"g_force_fog", 0, {20.f, 200.f}},
  };
  std::vector<ComPtr<ID3D11Buffer>> buffers;
  D3D11_SHADER_DESC desc = {};
  reflection->GetDesc(&desc);
  // Drawn before the fog's own bindings (its draw ends with the state cleared).
  ComPtr<ID3D11Texture2D> sampled_depth;
  for (UINT index = 0; index < desc.BoundResources; ++index) {
    D3D11_SHADER_INPUT_BIND_DESC bind = {};
    reflection->GetResourceBindingDesc(index, &bind);
    if (bind.Type == D3D_SIT_TEXTURE && bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DMS) {
      sampled_depth = SampledTarget("float4 main(float4 p : SV_Position, uint s : SV_SampleIndex) : SV_Target {"
                                    " return 0.1 + 0.8 * (((uint(p.x) + 8 * uint(p.y)) * 37 + s * 19) % 64) / 63.0; }",
                                    nullptr);
    }
  }
  for (UINT index = 0; index < desc.ConstantBuffers; ++index) {
    auto* buffer = reflection->GetConstantBufferByIndex(index);
    D3D11_SHADER_BUFFER_DESC buffer_desc = {};
    buffer->GetDesc(&buffer_desc);
    D3D11_SHADER_INPUT_BIND_DESC bind = {};
    reflection->GetResourceBindingDescByName(buffer_desc.Name, &bind);
    std::vector<float> data(((buffer_desc.Size + 15) & ~15u) / 4, 0.f);
    for (UINT variable = 0; variable < buffer_desc.Variables; ++variable) {
      D3D11_SHADER_VARIABLE_DESC variable_desc = {};
      buffer->GetVariableByIndex(variable)->GetDesc(&variable_desc);
      for (const auto& constant : constants) {
        if (std::strcmp(constant.name, variable_desc.Name) == 0) {
          std::ranges::copy(constant.values, data.begin() + static_cast<ptrdiff_t>(variable_desc.StartOffset / 4));
        }
      }
    }
    buffers.push_back(Constants(data.data(), static_cast<UINT>(data.size() * 4)));
    context->PSSetConstantBuffers(bind.BindPoint, 1, buffers.back().GetAddressOf());
  }
  ShaderInjectData injection = {};
  injection.fog_strength = scene.strength;
  injection.sky_smooth = scene.smooth;
  injection.sky_smooth_strength = 1.f;
  std::vector<uint8_t> injection_bytes((sizeof(injection) + 15) & ~size_t{15});
  std::memcpy(injection_bytes.data(), &injection, sizeof(injection));
  buffers.push_back(Constants(injection_bytes.data(), static_cast<UINT>(injection_bytes.size())));
  context->PSSetConstantBuffers(13, 1, buffers.back().GetAddressOf());
  // Fog Shadows (rt_fog.hlsli): t43 and t44 at a quarter of the 8 x 8 pixels each way, b9 (rt_local_lights.hlsli: 128
  // positions, the counts, 128 colours) with the glow (y) 1.
  std::vector<ComPtr<ID3D11ShaderResourceView>> fog_views;
  if (scene.sun_shadow >= 0.f) {
    const std::vector<float> visibility(4, scene.sun_shadow);
    const D3D11_TEXTURE2D_DESC fog_desc = {.Width = 2, .Height = 2, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT,
                                           .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA fog_data = {.pSysMem = visibility.data(), .SysMemPitch = 8};
    ComPtr<ID3D11Texture2D> texture;
    device->CreateTexture2D(&fog_desc, &fog_data, texture.GetAddressOf());
    fog_views.emplace_back();
    device->CreateShaderResourceView(texture.Get(), nullptr, fog_views.back().GetAddressOf());
    context->PSSetShaderResources(43, 1, fog_views.back().GetAddressOf());
  }
  if (scene.lights >= 0.f) {
    fog_views.push_back(View(2, 2, std::vector<Float4>(4, {scene.lights, scene.lights, scene.lights, 0.f})));
    context->PSSetShaderResources(44, 1, fog_views.back().GetAddressOf());
    std::vector<uint32_t> local_lights((128 * 4) + 4 + (128 * 4), 0u);
    local_lights[(128 * 4) + 1] = std::bit_cast<uint32_t>(1.f);
    buffers.push_back(Constants(local_lights.data(), static_cast<UINT>(local_lights.size() * 4)));
    context->PSSetConstantBuffers(9, 1, buffers.back().GetAddressOf());
  }
  std::vector<Float4> faces;
  for (UINT face = 0; face < 6; ++face) {
    faces.push_back({0.1f + (0.15f * static_cast<float>(face)), 0.9f - (0.1f * static_cast<float>(face)), 0.3f + (0.05f * static_cast<float>(face)), 1.f});
  }
  const auto cube = Texture(1, 1, faces.data(), D3D11_BIND_SHADER_RESOURCE, 6, D3D11_RESOURCE_MISC_TEXTURECUBE);
  std::vector<Float4> depths;
  for (UINT pixel = 0; pixel < 64; ++pixel) depths.push_back({0.1f + (0.8f * static_cast<float>((pixel * 37) % 64) / 63.f), 0.f, 0.f, 0.f});
  std::array<ComPtr<ID3D11ShaderResourceView>, 2> views;
  device->CreateShaderResourceView(cube.Get(), nullptr, views[0].GetAddressOf());
  views[1] = View(8, 8, depths);
  if (sampled_depth) {
    device->CreateShaderResourceView(sampled_depth.Get(), nullptr, views[1].ReleaseAndGetAddressOf());
  }
  ComPtr<ID3D11SamplerState> sampler;
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
  device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf());
  for (UINT index = 0; index < desc.BoundResources; ++index) {
    D3D11_SHADER_INPUT_BIND_DESC bind = {};
    reflection->GetResourceBindingDesc(index, &bind);
    if (bind.Type == D3D_SIT_SAMPLER) context->PSSetSamplers(bind.BindPoint, 1, sampler.GetAddressOf());
    if (bind.Type == D3D_SIT_TEXTURE) {
      context->PSSetShaderResources(bind.BindPoint, 1, views[(bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBE) ? 0 : 1].GetAddressOf());
    }
  }
  ComPtr<ID3D11RenderTargetView> rtv;
  ComPtr<ID3D11Texture2D> target;
  if (sampled_depth) {
    target = SampledTarget(nullptr, rtv.GetAddressOf());
  } else {
    target = Texture(8, 8, nullptr, D3D11_BIND_RENDER_TARGET);
    device->CreateRenderTargetView(target.Get(), nullptr, rtv.GetAddressOf());
  }
  context->VSSetShader(full_screen.Get(), nullptr, 0);
  context->PSSetShader(shader.Get(), nullptr, 0);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  const D3D11_VIEWPORT viewport = {.Width = 8.f, .Height = 8.f, .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);
  context->Draw(3, 0);
  context->ClearState();
  if (sampled_depth) return ReadSamples(target.Get(), DXGI_FORMAT_R32G32B32A32_FLOAT);
  return Read(target.Get());
}

static void TestFog(const std::string& root, const std::string& dump) {
  const auto game = GameBytes(dump, 0xE684D54E);
  const auto ours = Bytes(root + "/build/twwarhammer.include/embed/0xE684D54E.cso");
  const auto expected = DrawFog(game, game, {});
  const auto got = DrawFog(ours, game, {});
  const auto half = DrawFog(ours, game, {.strength = 0.5f});
  CHECK(expected.size() == 64 && got.size() == 64 && half.size() == 64, "fog: the draws");
  if (expected.size() != 64 || got.size() != 64 || half.size() != 64) return;
  int misses = 0;
  int partial = 0;
  int halved = 0;
  int control = 0;
  float largest = 0.f;
  for (size_t pixel = 0; pixel < 64; ++pixel) {
    for (size_t channel = 0; channel < 4; ++channel) {
      largest = std::max(largest, std::fabs(expected[pixel][channel] - got[pixel][channel]));
      if (!Near(expected[pixel][channel], got[pixel][channel], 2e-6f) && ++misses <= 4) {
        std::printf("  fog pixel %zu channel %zu: the game's %.9g, ours %.9g\n", pixel, channel, expected[pixel][channel], got[pixel][channel]);
      }
    }
    partial += (expected[pixel][3] > 0.05f && expected[pixel][3] < 0.95f) ? 1 : 0;
    halved += (Near(half[pixel][3], got[pixel][3] * 0.5f, 1e-6f) && half[pixel][0] == got[pixel][0] && half[pixel][1] == got[pixel][1] &&
               half[pixel][2] == got[pixel][2])
                  ? 1
                  : 0;
    control += Near(half[pixel][3], expected[pixel][3], 1e-3f) ? 0 : 1;
  }
  CHECK(misses == 0 && partial >= 32 && halved == 64 && control > 0, "fog: %d misses, %d partial, %d halved, CONTROL %d", misses, partial, halved,
        control);
  std::printf("fog: battlefog00 against E684D54E, 256 values, %d misses (largest %.3g), %d of 64 pixels partly fogged; Fog Strength 0.5: %d of 64 "
              "opacities halved, colour kept; CONTROL %d differ from the game's\n",
              misses, largest, partial, halved, control);
  // Fog Shadows: t43 1 (lit all along the ray) the unbound picture bit for bit; t43 0 (in shadow all along) the game's bytes
  // with its sun colour x 0.35 (rt_fog.hlsli's RT_FOG_SHADE); t44 0.25 (glow 1) adds 0.25 to the colour, the opacity kept.
  const auto lit = DrawFog(ours, game, {.sun_shadow = 1.f});
  const auto shaded = DrawFog(ours, game, {.sun_shadow = 0.f});
  const auto game_shaded = DrawFog(game, game, {.sun_scale = 0.35f});
  const auto lights = DrawFog(ours, game, {.lights = 0.25f});
  CHECK(lit.size() == 64 && shaded.size() == 64 && game_shaded.size() == 64 && lights.size() == 64, "fog shadows: the draws");
  if (lit.size() != 64 || shaded.size() != 64 || game_shaded.size() != 64 || lights.size() != 64) return;
  int lit_same = 0;
  int shade_misses = 0;
  int light_misses = 0;
  int shade_control = 0;
  for (size_t pixel = 0; pixel < 64; ++pixel) {
    lit_same += (std::memcmp(lit[pixel].data(), got[pixel].data(), sizeof(Float4)) == 0) ? 1 : 0;
    for (size_t channel = 0; channel < 4; ++channel) {
      shade_misses += Near(shaded[pixel][channel], game_shaded[pixel][channel], 2e-6f) ? 0 : 1;
      const float added = (channel < 3) ? 0.25f : 0.f;
      light_misses += (std::fabs(lights[pixel][channel] - (got[pixel][channel] + added)) <= 1e-6f) ? 0 : 1;
    }
    shade_control += Near(shaded[pixel][0], got[pixel][0], 1e-4f) ? 0 : 1;
  }
  CHECK(lit_same == 64 && shade_misses == 0 && light_misses == 0 && shade_control > 32, "fog shadows: %d lit same, %d shade misses, %d light misses, CONTROL %d",
        lit_same, shade_misses, light_misses, shade_control);
  std::printf("fog shadows: t43 1 bit-identical to unbound %d of 64; t43 0 against the game's with sun x 0.35: %d misses of 256; t44 0.25: %d misses "
              "of 256 (colour + 0.25, opacity kept); CONTROL t43 0 against unbound: %d of 64 differ\n",
              lit_same, shade_misses, light_misses, shade_control);
}

// Part 16's last: battlefog01 (722FC32C) on every sample of an 8 x 8 4x multisampled target and depth.
static void TestSampledFog(const std::string& root, const std::string& dump) {
  const auto game = GameBytes(dump, 0x722FC32C);
  const auto ours = Bytes(root + "/build/twwarhammer.include/embed/0x722FC32C.cso");
  const std::string name = root + "/src/games/twwarhammer/shaders/battlefog00_0xE684D54E.ps_4_0.hlsl";
  const D3D_SHADER_MACRO per_sample[] = {{"FOG_PER_SAMPLE", "1"}, {nullptr, nullptr}};
  const auto first_code = CompileText(Without(ReadText(name), "sample_index).x", "0).x"), name, "main", "ps_4_1", per_sample);
  const auto* first_bytes = static_cast<const uint8_t*>(first_code->GetBufferPointer());
  const auto expected = DrawFog(game, game, {});
  const auto got = DrawFog(ours, game, {});
  const auto half = DrawFog(ours, game, {.strength = 0.5f});
  const auto smoothed = DrawFog(ours, game, {.smooth = 2.f});
  const auto first_sample = DrawFog({first_bytes, first_code->GetBufferSize()}, game, {});
  const bool drawn = expected.size() == 256 && got.size() == 256 && half.size() == 256 && smoothed.size() == 256 && first_sample.size() == 256;
  CHECK(drawn, "fog with MSAA: the draws");
  if (!drawn) return;
  int misses = 0;
  int partial = 0;
  int apart = 0;
  int halved = 0;
  int smooth = 0;
  int control = 0;
  float largest = 0.f;
  for (size_t sample = 0; sample < 256; ++sample) {
    bool first_differs = false;
    for (size_t channel = 0; channel < 4; ++channel) {
      largest = std::max(largest, std::fabs(expected[sample][channel] - got[sample][channel]));
      misses += Near(expected[sample][channel], got[sample][channel], 2e-6f) ? 0 : 1;
      first_differs |= !Near(first_sample[sample][channel], expected[sample][channel], 1e-3f);
    }
    partial += (expected[sample][3] > 0.05f && expected[sample][3] < 0.95f) ? 1 : 0;
    apart += (sample % 4 != 0 && !Near(expected[sample][3], expected[sample - (sample % 4)][3], 1e-3f)) ? 1 : 0;
    halved += (Near(half[sample][3], got[sample][3] * 0.5f, 1e-6f) && half[sample][0] == got[sample][0] && half[sample][1] == got[sample][1] &&
               half[sample][2] == got[sample][2])
                  ? 1
                  : 0;
    smooth += (smoothed[sample][3] == got[sample][3] && !Near(smoothed[sample][0], got[sample][0], 1e-4f)) ? 1 : 0;
    control += first_differs ? 1 : 0;
  }
  CHECK(misses == 0 && partial >= 64 && apart >= 64 && halved == 256 && smooth > 0 && control >= 64,
        "fog with MSAA: %d misses, %d partial, %d apart, %d halved, %d smoothed, CONTROL %d", misses, partial, apart, halved, smooth, control);
  std::printf("fog with MSAA: battlefog01 against 722FC32C, 256 samples x 4, %d misses (largest %.3g), %d partly fogged, %d unlike their pixel's "
              "first sample; Fog Strength 0.5: %d of 256 halved, colour kept; Fog & Sky Smoothing: %d colours change, opacity kept; CONTROL the "
              "first sample's depth for all: %d differ\n",
              misses, largest, partial, apart, halved, smooth, control);
}

// Every constant of `game`'s buffers (by its reflection) at slots by name: 0.25 + 0.01 x (its float's index mod 50), then the
// camera 30 m below the grass (the pixel shaders' facing term: their surface's normal points down), 4 samples, `grass_lod` for
// g_inv_lod_distance. One buffer per slot (slot 8: `scale`).
static std::vector<ComPtr<ID3D11Buffer>> GrassConstants(std::span<const uint8_t> game, float grass_lod, float scale) {
  ComPtr<ID3D11ShaderReflection> reflection;
  std::vector<ComPtr<ID3D11Buffer>> slots(9);
  if (FAILED(D3DReflect(game.data(), game.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(reflection.GetAddressOf())))) return slots;
  const std::vector<NamedConstant> named = {{"camera_position", 0, {0.f, -30.f, 0.f}},
                                            {"g_inv_lod_distance", 0, {grass_lod}},
                                            {"g_num_of_samples", 0, {std::bit_cast<float>(4)}}};
  D3D11_SHADER_DESC desc = {};
  reflection->GetDesc(&desc);
  for (UINT index = 0; index < desc.ConstantBuffers; ++index) {
    auto* buffer = reflection->GetConstantBufferByIndex(index);
    D3D11_SHADER_BUFFER_DESC buffer_desc = {};
    buffer->GetDesc(&buffer_desc);
    D3D11_SHADER_INPUT_BIND_DESC bind = {};
    reflection->GetResourceBindingDescByName(buffer_desc.Name, &bind);
    std::vector<float> data(((buffer_desc.Size + 15) & ~15u) / 4);
    for (size_t value = 0; value < data.size(); ++value) data[value] = 0.25f + (0.01f * static_cast<float>(value % 50));
    for (UINT variable = 0; variable < buffer_desc.Variables; ++variable) {
      D3D11_SHADER_VARIABLE_DESC variable_desc = {};
      buffer->GetVariableByIndex(variable)->GetDesc(&variable_desc);
      for (const auto& constant : named) {
        if (std::strcmp(constant.name, variable_desc.Name) == 0) {
          std::ranges::copy(constant.values, data.begin() + static_cast<ptrdiff_t>(variable_desc.StartOffset / 4));
        }
      }
    }
    if (bind.BindPoint < 8) slots[bind.BindPoint] = Constants(data.data(), static_cast<UINT>(data.size() * 4));
  }
  const std::array<float, 4> cb8 = {scale, 0.f, 0.f, 0.f};
  slots[8] = Constants(cb8.data(), 16);
  return slots;
}

// A grass pixel shader's bytes (`code`) over 8 x 8 pixels: its inputs from a vertex shader made to `game`'s input signature
// (in its order: SV_Position the pixel, the rest uv x 80 m, 0.5 + 0.1 x its index, uv x 80 m, 0.8: world positions 30 - 117 m
// from the camera); every 2D texture slot an 8 x 8 texture (red 0: the clip variants' fire-map test keeps every pixel;
// alpha 0.9 - 1), its samplers linear; each SV_Target a
// 32-bit target cleared to 1. The targets in register order, each pixel's four values. Empty: the vertex shader's outputs
// don't land on the pixel shader's input registers.
static std::vector<Float4> DrawGrassPixel(std::span<const uint8_t> code, std::span<const uint8_t> game, std::span<const ComPtr<ID3D11Buffer>> constants) {
  ComPtr<ID3D11ShaderReflection> reflection;
  if (FAILED(D3DReflect(game.data(), game.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(reflection.GetAddressOf())))) return {};
  D3D11_SHADER_DESC desc = {};
  reflection->GetDesc(&desc);
  std::string fields;
  std::string body;
  for (UINT index = 0; index < desc.InputParameters; ++index) {
    D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
    reflection->GetInputParameterDesc(index, &parameter);
    if (parameter.SystemValueType != D3D_NAME_UNDEFINED && parameter.SystemValueType != D3D_NAME_POSITION) continue;
    const int width = std::popcount(static_cast<unsigned>(parameter.Mask));
    const char* type = (parameter.ComponentType == D3D_REGISTER_COMPONENT_UINT32) ? "uint" : "float";
    fields += std::format("{}{} f{} : {}{};", type, width == 1 ? std::string() : std::to_string(width), index, parameter.SemanticName, parameter.SemanticIndex);
    const std::string value = (parameter.SystemValueType == D3D_NAME_POSITION)
                                  ? std::string("float4(uv * float2(2, -2) + float2(-1, 1), 0.5, 1)")
                                  : std::format("float4(uv.x * 80, 0.5 + 0.1 * {0}, uv.y * 80, 0.8)", index);
    const char* swizzle = (width == 1) ? ".x" : (width == 2) ? ".xy" : (width == 3) ? ".xyz" : "";
    body += std::format(" o.f{} = ({}){}{};", index, std::string(type) + (width == 1 ? std::string() : std::to_string(width)), value, swizzle);
  }
  const std::string source = "struct Out {" + fields + "}; Out main(uint id : SV_VertexID) { const float2 uv = float2((id << 1) & 2, id & 2); Out o;" + body +
                             " return o; }";
  const auto vertex_code = CompileText(source, "grass inputs", "main", "vs_5_0");
  if (!vertex_code) return {};
  // The made vertex shader's outputs at the pixel shader's registers and masks.
  ComPtr<ID3D11ShaderReflection> vertex_reflection;
  D3DReflect(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(vertex_reflection.GetAddressOf()));
  for (UINT index = 0; index < desc.InputParameters; ++index) {
    D3D11_SIGNATURE_PARAMETER_DESC wanted = {};
    reflection->GetInputParameterDesc(index, &wanted);
    if (wanted.SystemValueType != D3D_NAME_UNDEFINED && wanted.SystemValueType != D3D_NAME_POSITION) continue;
    bool found = false;
    D3D11_SHADER_DESC vertex_desc = {};
    vertex_reflection->GetDesc(&vertex_desc);
    for (UINT output = 0; output < vertex_desc.OutputParameters; ++output) {
      D3D11_SIGNATURE_PARAMETER_DESC made = {};
      vertex_reflection->GetOutputParameterDesc(output, &made);
      found = found || (std::strcmp(made.SemanticName, wanted.SemanticName) == 0 && made.SemanticIndex == wanted.SemanticIndex && made.Register == wanted.Register &&
                        made.Mask == wanted.Mask);
    }
    if (!found) {
      std::printf("  grass inputs: the made vertex shader has no %s%u at v%u (mask %X)\n", wanted.SemanticName, wanted.SemanticIndex, wanted.Register,
                  wanted.Mask);
      return {};
    }
  }
  ComPtr<ID3D11VertexShader> vertex;
  ComPtr<ID3D11PixelShader> pixel;
  if (FAILED(device->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, vertex.GetAddressOf()))
      || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, pixel.GetAddressOf()))) {
    return {};
  }
  std::vector<Float4> texels;
  for (UINT texel = 0; texel < 64; ++texel) {
    const float step = static_cast<float>((texel * 37) % 64) / 63.f;
    texels.push_back({0.f, 0.7f - (0.4f * step), 0.3f + (0.5f * step), 0.9f + (0.1f * step)});
  }
  const auto view = View(8, 8, texels);
  ComPtr<ID3D11SamplerState> sampler;
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP,
                                           .AddressV = D3D11_TEXTURE_ADDRESS_WRAP, .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxLOD = D3D11_FLOAT32_MAX};
  device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf());
  for (UINT index = 0; index < desc.BoundResources; ++index) {
    D3D11_SHADER_INPUT_BIND_DESC bind = {};
    reflection->GetResourceBindingDesc(index, &bind);
    if (bind.Type == D3D_SIT_SAMPLER) context->PSSetSamplers(bind.BindPoint, 1, sampler.GetAddressOf());
    if (bind.Type == D3D_SIT_TEXTURE && bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2D) context->PSSetShaderResources(bind.BindPoint, 1, view.GetAddressOf());
  }
  std::vector<ID3D11Buffer*> buffers;
  for (const auto& buffer : constants) buffers.push_back(buffer.Get());
  context->PSSetConstantBuffers(0, static_cast<UINT>(buffers.size()), buffers.data());
  // A shader that writes SV_Coverage (the MSAA variants: alpha to coverage by g_num_of_samples, 4 here) draws into 4x targets
  // and a 4x depth buffer (its covered samples at 0.5), each read sample by sample.
  bool coverage = false;
  for (UINT index = 0; index < desc.OutputParameters; ++index) {
    D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
    reflection->GetOutputParameterDesc(index, &parameter);
    coverage = coverage || parameter.SystemValueType == D3D_NAME_COVERAGE;
  }
  const UINT samples = coverage ? 4 : 1;
  std::vector<ComPtr<ID3D11Texture2D>> targets;
  std::vector<ComPtr<ID3D11RenderTargetView>> views;
  std::vector<DXGI_FORMAT> formats;
  for (UINT index = 0; index < desc.OutputParameters; ++index) {
    D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
    reflection->GetOutputParameterDesc(index, &parameter);
    if (parameter.SystemValueType != D3D_NAME_TARGET) continue;
    const DXGI_FORMAT format = (parameter.ComponentType == D3D_REGISTER_COMPONENT_UINT32)   ? DXGI_FORMAT_R32G32B32A32_UINT
                               : (parameter.ComponentType == D3D_REGISTER_COMPONENT_SINT32) ? DXGI_FORMAT_R32G32B32A32_SINT
                                                                                            : DXGI_FORMAT_R32G32B32A32_FLOAT;
    const D3D11_TEXTURE2D_DESC target_desc = {.Width = 8, .Height = 8, .MipLevels = 1, .ArraySize = 1, .Format = format, .SampleDesc = {.Count = samples},
                                              .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE};
    if (targets.size() <= parameter.Register) {
      targets.resize(parameter.Register + 1);
      views.resize(parameter.Register + 1);
      formats.resize(parameter.Register + 1);
    }
    formats[parameter.Register] = format;
    device->CreateTexture2D(&target_desc, nullptr, targets[parameter.Register].GetAddressOf());
    device->CreateRenderTargetView(targets[parameter.Register].Get(), nullptr, views[parameter.Register].GetAddressOf());
    const std::array<float, 4> one = {1.f, 1.f, 1.f, 1.f};
    if (views[parameter.Register]) context->ClearRenderTargetView(views[parameter.Register].Get(), one.data());
  }
  ComPtr<ID3D11Texture2D> depth;
  ComPtr<ID3D11DepthStencilView> depth_view;
  if (coverage) {
    const D3D11_TEXTURE2D_DESC depth_desc = {.Width = 8, .Height = 8, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_TYPELESS,
                                             .SampleDesc = {.Count = samples}, .Usage = D3D11_USAGE_DEFAULT,
                                             .BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE};
    device->CreateTexture2D(&depth_desc, nullptr, depth.GetAddressOf());
    const D3D11_DEPTH_STENCIL_VIEW_DESC dsv_desc = {.Format = DXGI_FORMAT_D32_FLOAT, .ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2DMS};
    if (depth) device->CreateDepthStencilView(depth.Get(), &dsv_desc, depth_view.GetAddressOf());
    if (!depth_view) return {};
    context->ClearDepthStencilView(depth_view.Get(), D3D11_CLEAR_DEPTH, 1.f, 0);
  }
  std::vector<ID3D11RenderTargetView*> bound;
  for (const auto& target_view : views) bound.push_back(target_view.Get());
  context->VSSetShader(vertex.Get(), nullptr, 0);
  context->PSSetShader(pixel.Get(), nullptr, 0);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  const D3D11_VIEWPORT viewport = {.Width = 8.f, .Height = 8.f, .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->OMSetRenderTargets(static_cast<UINT>(bound.size()), bound.data(), depth_view.Get());
  context->Draw(3, 0);
  context->ClearState();
  std::vector<Float4> values;
  for (size_t index = 0; index < targets.size(); ++index) {
    if (!targets[index]) continue;
    const auto read = coverage ? ReadSamples(targets[index].Get(), formats[index]) : Read(targets[index].Get());
    values.insert(values.end(), read.begin(), read.end());
  }
  if (coverage) {
    const auto read = ReadSamples(depth.Get(), DXGI_FORMAT_R32_FLOAT);
    values.insert(values.end(), read.begin(), read.end());
  }
  return values;
}

// How many of two runs' values differ bit for bit (all of them when their counts differ).
static size_t Apart(const std::vector<float>& left, const std::vector<float>& right) {
  if (left.size() != right.size()) return std::max(left.size(), right.size());
  size_t apart = 0;
  for (size_t index = 0; index < left.size(); ++index) apart += (std::memcmp(&left[index], &right[index], 4) == 0) ? 0 : 1;
  return apart;
}

static std::vector<float> Flat(const std::vector<Float4>& texels) {
  std::vector<float> values;
  for (const auto& texel : texels) values.insert(values.end(), texel.begin(), texel.end());
  return values;
}

static void TestGrassHeight(const std::string& root, const std::string& dump) {
  int created = 0;
  int vertex_same = 0;
  int pixel_same = 0;
  int controls = 0;
  for (const auto& shader : grass_patch::SHADERS) {
    const auto game = GameBytes(dump, shader.hash);
    const auto patched = grass_patch::Patch(game, shader.slot);
    const bool vertex = std::ranges::find(grass_patch::VERTEX_SHADERS, shader.hash) != grass_patch::VERTEX_SHADERS.end();
    ComPtr<ID3D11VertexShader> made_vertex;
    ComPtr<ID3D11PixelShader> made_pixel;
    const bool creates = !patched.empty() && (vertex ? SUCCEEDED(device->CreateVertexShader(patched.data(), patched.size(), nullptr, made_vertex.GetAddressOf()))
                                                      : SUCCEEDED(device->CreatePixelShader(patched.data(), patched.size(), nullptr, made_pixel.GetAddressOf())));
    created += creates ? 1 : 0;
    CHECK(creates, "grass %08X: patched and created", shader.hash);
    if (!creates) continue;
    std::array<std::vector<float>, 4> runs;  // the game's at 0.01, ours cb8 1, the game's at 0.005, ours cb8 0.5
    const std::array<std::pair<float, float>, 4> settings = {{{0.01f, 1.f}, {0.01f, 1.f}, {0.005f, 1.f}, {0.01f, 0.5f}}};
    for (size_t run = 0; run < 4; ++run) {
      const auto constants = GrassConstants(game, settings[run].first, settings[run].second);
      const std::span<const uint8_t> code = (run == 1 || run == 3) ? std::span<const uint8_t>(patched) : std::span<const uint8_t>(game);
      if (vertex) {
        ComPtr<ID3D11ShaderReflection> reflection;
        D3DReflect(game.data(), game.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(reflection.GetAddressOf()));
        D3D11_SHADER_DESC desc = {};
        reflection->GetDesc(&desc);
        std::vector<Streamed> outputs;
        UINT input_floats = 0;
        for (UINT index = 0; index < desc.OutputParameters; ++index) {
          D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
          reflection->GetOutputParameterDesc(index, &parameter);
          if ((parameter.Mask & 1) != 0) outputs.push_back({parameter.SemanticName, parameter.SemanticIndex, static_cast<BYTE>(std::bit_width(static_cast<UINT>(parameter.Mask)))});
        }
        for (UINT index = 0; index < desc.InputParameters; ++index) {
          D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
          reflection->GetInputParameterDesc(index, &parameter);
          input_floats += static_cast<UINT>(std::bit_width(static_cast<UINT>(parameter.Mask)));
        }
        std::vector<float> vertices;
        for (UINT point = 0; point < 64; ++point) {
          for (UINT value = 0; value < input_floats; ++value) vertices.push_back(0.1f + (0.37f * static_cast<float>((point * 7 + value * 3) % 25)));
        }
        std::vector<ID3D11Buffer*> buffers;
        for (const auto& buffer : constants) buffers.push_back(buffer.Get());
        runs[run] = StreamOut(game, code, outputs, vertices, buffers);
      } else {
        runs[run] = Flat(DrawGrassPixel(code, game, constants));
      }
    }
    const size_t at_one = Apart(runs[0], runs[1]);
    const size_t at_half = Apart(runs[2], runs[3]);
    const size_t control = Apart(runs[0], runs[3]);
    const bool same = !runs[0].empty() && at_one == 0 && at_half == 0;
    (vertex ? vertex_same : pixel_same) += same ? 1 : 0;
    controls += control > 0 ? 1 : 0;
    CHECK(same && control > 0, "grass %08X: %zu values, cb8 1 %zu apart, cb8 0.5 vs c0.x 0.005 %zu apart, CONTROL %zu", shader.hash, runs[0].size(), at_one,
          at_half, control);
    std::printf("  grass %08X (%s): %zu values; cb8 1 vs the game's %zu apart; cb8 0.5 vs the game's at 0.005 %zu apart; CONTROL vs 0.01 %zu differ\n",
                shader.hash, vertex ? "vs" : "ps", runs[0].size(), at_one, at_half, control);
  }
  // The rays' captures and Object Motion's grass: our shaders' own division (SI.grass_height_distance).
  int ours_same = 0;
  int ours_controls = 0;
  const std::array<std::pair<const char*, uint32_t>, 4> ours = {
      {{"rt_capture_grass_1cf6", 0x1CF62070}, {"rt_capture_grass_851c", 0x851C6D2A}, {"motion_grass_grass_1cf6", 0x1CF62070}, {"motion_grass_grass_851c", 0x851C6D2A}}};
  for (const auto& [name, hash] : ours) {
    const auto game = GameBytes(dump, hash);
    const auto code = Bytes(root + "/build/twwarhammer.include/embed/" + name + ".cso");
    ComPtr<ID3D11ShaderReflection> reflection;
    D3DReflect(code.data(), code.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(reflection.GetAddressOf()));
    D3D11_SHADER_DESC desc = {};
    reflection->GetDesc(&desc);
    std::vector<Streamed> outputs;
    for (UINT index = 0; index < desc.OutputParameters; ++index) {
      D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
      reflection->GetOutputParameterDesc(index, &parameter);
      if ((parameter.Mask & 1) != 0) outputs.push_back({parameter.SemanticName, parameter.SemanticIndex, static_cast<BYTE>(std::bit_width(static_cast<UINT>(parameter.Mask)))});
    }
    ComPtr<ID3D11ShaderReflection> game_reflection;
    D3DReflect(game.data(), game.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(game_reflection.GetAddressOf()));
    D3D11_SHADER_DESC game_desc = {};
    game_reflection->GetDesc(&game_desc);
    UINT input_floats = 0;
    for (UINT index = 0; index < game_desc.InputParameters; ++index) {
      D3D11_SIGNATURE_PARAMETER_DESC parameter = {};
      game_reflection->GetInputParameterDesc(index, &parameter);
      input_floats += static_cast<UINT>(std::bit_width(static_cast<UINT>(parameter.Mask)));
    }
    std::vector<float> vertices;
    for (UINT point = 0; point < 64; ++point) {
      for (UINT value = 0; value < input_floats; ++value) vertices.push_back(0.1f + (0.37f * static_cast<float>((point * 7 + value * 3) % 25)));
    }
    std::array<std::vector<float>, 3> runs;  // row 1 at 0.01, row 2 at 0.01, row 1 at 0.005
    const std::array<std::pair<float, float>, 3> settings = {{{1.f, 0.01f}, {2.f, 0.01f}, {1.f, 0.005f}}};
    for (size_t run = 0; run < 3; ++run) {
      auto constants = GrassConstants(game, settings[run].second, 1.f);
      ShaderInjectData injection = {};
      injection.grass_height_distance = settings[run].first;
      std::vector<uint8_t> injection_bytes((sizeof(injection) + 15) & ~size_t{15});
      std::memcpy(injection_bytes.data(), &injection, sizeof(injection));
      constants.resize(14);
      constants[13] = Constants(injection_bytes.data(), static_cast<UINT>(injection_bytes.size()));
      std::vector<ID3D11Buffer*> buffers;
      for (const auto& buffer : constants) buffers.push_back(buffer.Get());
      runs[run] = StreamOut(game, code, outputs, vertices, buffers);
    }
    const size_t apart = Apart(runs[1], runs[2]);
    const size_t control = Apart(runs[0], runs[1]);
    ours_same += (!runs[0].empty() && apart == 0) ? 1 : 0;
    ours_controls += control > 0 ? 1 : 0;
    CHECK(!runs[0].empty() && apart == 0 && control > 0, "%s: row 2 vs c0.x 0.005 %zu apart, CONTROL %zu", name, apart, control);
  }
  std::printf("grass height: %d of 8 patched and created; the game's bits at cb8 1 and at 0.5 = c0.x halved: %d of 3 vertex shaders, %d of 5 pixel "
              "shaders, CONTROL %d of 8 differ; captures and motion: row 2 = c0.x halved %d of 4, CONTROL %d of 4\n",
              created, vertex_same, pixel_same, controls, ours_same, ours_controls);
}

// What a battle marker's draw binds besides the game's constants (part 17).
struct MarkerScene {
  float brightness = 1.f;  // SI.some_indicators
  float hdr = 1.f;         // SI.hdr (Rendering Mode: 0 SDR)
};

// A battle marker pixel shader's bytes (`code`) drawn over 8 x 8 pixels by `vertex` (its outputs the game's vertex
// shader's, by register), its constants by name as the game's bytes (`game`) name them: g_hdr_on 1, inv_projection the
// identity (the view depth the depth texel's), the spline colour (0.9, 0.5, 0.2, 0.8), the camera 300 m / 400 m away;
// every texture 8 x 8 of varied texels (alpha 0 - 1: the indicator's alpha test discards some), the target cleared to 0.
static std::vector<Float4> DrawMarker(ID3D11VertexShader* vertex, std::span<const uint8_t> code, std::span<const uint8_t> game, const MarkerScene& scene) {
  ComPtr<ID3D11PixelShader> shader;
  if (FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, shader.GetAddressOf()))) return {};
  ComPtr<ID3D11ShaderReflection> reflection;
  if (FAILED(D3DReflect(game.data(), game.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(reflection.GetAddressOf())))) return {};
  const std::vector<NamedConstant> constants = {
      {"camera_position", 0, {300.f, 50.f, 400.f}},
      {"inv_projection", 0, {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f}},
      {"g_screen_size", 0, {8.f, 8.f, 0.125f, 0.125f}},
      {"g_vpos_texel_offset", 0, {0.f}},
      {"g_hdr_on", 0, {1.f}},
      {"g_spline_colour", 0, {0.9f, 0.5f, 0.2f, 0.8f}},
  };
  std::vector<ComPtr<ID3D11Buffer>> buffers;
  D3D11_SHADER_DESC desc = {};
  reflection->GetDesc(&desc);
  for (UINT index = 0; index < desc.ConstantBuffers; ++index) {
    auto* buffer = reflection->GetConstantBufferByIndex(index);
    D3D11_SHADER_BUFFER_DESC buffer_desc = {};
    buffer->GetDesc(&buffer_desc);
    D3D11_SHADER_INPUT_BIND_DESC bind = {};
    reflection->GetResourceBindingDescByName(buffer_desc.Name, &bind);
    std::vector<float> data(((buffer_desc.Size + 15) & ~15u) / 4, 0.f);
    for (UINT variable = 0; variable < buffer_desc.Variables; ++variable) {
      D3D11_SHADER_VARIABLE_DESC variable_desc = {};
      buffer->GetVariableByIndex(variable)->GetDesc(&variable_desc);
      for (const auto& constant : constants) {
        if (std::strcmp(constant.name, variable_desc.Name) == 0) {
          std::ranges::copy(constant.values, data.begin() + static_cast<ptrdiff_t>(variable_desc.StartOffset / 4));
        }
      }
    }
    buffers.push_back(Constants(data.data(), static_cast<UINT>(data.size() * 4)));
    context->PSSetConstantBuffers(bind.BindPoint, 1, buffers.back().GetAddressOf());
  }
  ShaderInjectData injection = {};
  injection.hdr = scene.hdr;
  injection.some_indicators = scene.brightness;
  std::vector<uint8_t> injection_bytes((sizeof(injection) + 15) & ~size_t{15});
  std::memcpy(injection_bytes.data(), &injection, sizeof(injection));
  buffers.push_back(Constants(injection_bytes.data(), static_cast<UINT>(injection_bytes.size())));
  context->PSSetConstantBuffers(13, 1, buffers.back().GetAddressOf());
  std::vector<Float4> texels;
  for (UINT texel = 0; texel < 64; ++texel) {
    const float step = static_cast<float>((texel * 37) % 64) / 63.f;
    texels.push_back({0.2f + (0.7f * step), 0.9f - (0.6f * step), 0.3f + (0.4f * step), step});
  }
  const auto view = View(8, 8, texels);
  ComPtr<ID3D11SamplerState> sampler;
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
  device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf());
  for (UINT index = 0; index < desc.BoundResources; ++index) {
    D3D11_SHADER_INPUT_BIND_DESC bind = {};
    reflection->GetResourceBindingDesc(index, &bind);
    if (bind.Type == D3D_SIT_SAMPLER) context->PSSetSamplers(bind.BindPoint, 1, sampler.GetAddressOf());
    if (bind.Type == D3D_SIT_TEXTURE) context->PSSetShaderResources(bind.BindPoint, 1, view.GetAddressOf());
  }
  const auto target = Texture(8, 8, nullptr, D3D11_BIND_RENDER_TARGET);
  ComPtr<ID3D11RenderTargetView> rtv;
  device->CreateRenderTargetView(target.Get(), nullptr, rtv.GetAddressOf());
  context->VSSetShader(vertex, nullptr, 0);
  context->PSSetShader(shader.Get(), nullptr, 0);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  const D3D11_VIEWPORT viewport = {.Width = 8.f, .Height = 8.f, .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);
  context->Draw(3, 0);
  context->ClearState();
  return Read(target.Get());
}

static void TestMarkers(const std::string& root, const std::string& dump) {
  // Full-screen triangles with the game's vertex outputs: the indicator's (TEXCOORD0 uv, TEXCOORD1, COLOR, TEXCOORD2.zw the
  // marker's depth 0.4 - 0.6) and the splines' (TEXCOORD0 uv, TEXCOORD1 the world, up to 1000 m x 1500 m).
  const auto indicator_code = CompileText(
      "struct Out { float4 position : SV_Position; float2 uv : TEXCOORD0; float3 normal : TEXCOORD1; float4 colour : COLOR0; float4 depth : TEXCOORD2; };"
      " Out main(uint id : SV_VertexID) { const float2 uv = float2((id << 1) & 2, id & 2); Out o;"
      " o.position = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); o.uv = uv; o.normal = float3(0, 1, 0);"
      " o.colour = float4(0.8, 0.6, 0.4, 0.9); o.depth = float4(0, 0, 0.4 + (0.2 * uv.x), 1); return o; }",
      "indicator", "main", "vs_5_0");
  const auto spline_code = CompileText(
      "struct Out { float4 position : SV_Position; float2 uv : TEXCOORD0; float4 world : TEXCOORD1; };"
      " Out main(uint id : SV_VertexID) { const float2 uv = float2((id << 1) & 2, id & 2); Out o;"
      " o.position = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); o.uv = uv; o.world = float4(uv.x * 1000, 0, uv.y * 1500, 1); return o; }",
      "spline", "main", "vs_5_0");
  std::array<ComPtr<ID3D11VertexShader>, 2> vertex;
  device->CreateVertexShader(indicator_code->GetBufferPointer(), indicator_code->GetBufferSize(), nullptr, vertex[0].GetAddressOf());
  device->CreateVertexShader(spline_code->GetBufferPointer(), spline_code->GetBufferSize(), nullptr, vertex[1].GetAddressOf());
  const std::array<std::pair<uint32_t, int>, 3> markers = {{{0xBE4DA4FD, 0}, {0xBC6922CE, 1}, {0xE986765E, 1}}};
  for (const auto& [hash, kind] : markers) {
    char name[16];
    std::snprintf(name, sizeof(name), "%08X", hash);
    const auto game = GameBytes(dump, hash);
    const auto ours = Bytes(root + "/build/twwarhammer.include/embed/0x" + name + ".cso");
    auto* shader = vertex[kind].Get();
    const auto expected = DrawMarker(shader, game, game, {});
    const auto got = DrawMarker(shader, ours, game, {});
    const auto half = DrawMarker(shader, ours, game, {.brightness = 0.5f});
    const auto sdr = DrawMarker(shader, ours, game, {.brightness = 0.5f, .hdr = 0.f});
    CHECK(expected.size() == 64 && got.size() == 64 && half.size() == 64 && sdr.size() == 64, "markers %s: the draws", name);
    if (expected.size() != 64 || got.size() != 64 || half.size() != 64 || sdr.size() != 64) continue;
    int misses = 0;
    int drawn = 0;
    int halved = 0;
    int sdr_same = 0;
    int control = 0;
    for (size_t pixel = 0; pixel < 64; ++pixel) {
      for (size_t channel = 0; channel < 4; ++channel) misses += Near(expected[pixel][channel], got[pixel][channel], 2e-6f) ? 0 : 1;
      drawn += (expected[pixel][0] != 0.f || expected[pixel][3] != 0.f) ? 1 : 0;
      halved += (Near(half[pixel][0], got[pixel][0] * 0.5f, 1e-6f) && Near(half[pixel][1], got[pixel][1] * 0.5f, 1e-6f) &&
                 Near(half[pixel][2], got[pixel][2] * 0.5f, 1e-6f) && half[pixel][3] == got[pixel][3])
                    ? 1
                    : 0;
      sdr_same += (std::memcmp(sdr[pixel].data(), got[pixel].data(), sizeof(Float4)) == 0) ? 1 : 0;
      control += Near(half[pixel][0], expected[pixel][0], 1e-3f) ? 0 : 1;
    }
    CHECK(misses == 0 && drawn >= 32 && halved == 64 && sdr_same == 64 && control >= 32, "markers %s: %d misses, %d drawn, %d halved, %d SDR, CONTROL %d",
          name, misses, drawn, halved, sdr_same, control);
    std::printf("markers: %s against the game's, 256 values, %d misses, %d of 64 pixels drawn; Indicator Brightness 0.5: %d of 64 colours halved, "
                "opacity kept; SDR %d of 64 the game's; CONTROL %d differ\n",
                name, misses, drawn, halved, sdr_same, control);
  }
}

static void TestBitmaskSkips(const std::string& root, const std::string& dump) {
  constexpr UINT WIDTH = 64;
  constexpr UINT HEIGHT = 48;
  const auto blur_x = GameBytes(dump, 0xE3DA9A8D);
  const auto blur_y = GameBytes(dump, 0x4C1918DA);
  const auto ours = Bytes(root + "/build/twwarhammer.include/embed/ao_bitmask_blur.cso");
  if (blur_x.empty() || blur_y.empty() || ours.empty()) {
    CHECK(false, "bitmask skips: E3DA9A8D / 4C1918DA / ao_bitmask_blur's bytes");
    return;
  }
  ComPtr<ID3D11ComputeShader> game_x;
  ComPtr<ID3D11ComputeShader> game_y;
  ComPtr<ID3D11ComputeShader> bitmask;
  device->CreateComputeShader(blur_x.data(), blur_x.size(), nullptr, game_x.GetAddressOf());
  device->CreateComputeShader(blur_y.data(), blur_y.size(), nullptr, game_y.GetAddressOf());
  device->CreateComputeShader(ours.data(), ours.size(), nullptr, bitmask.GetAddressOf());
  // Ours declares no texture at t1 (the slot blur_x reads B through).
  ComPtr<ID3D11ShaderReflection> reflection;
  D3DReflect(ours.data(), ours.size(), IID_PPV_ARGS(reflection.GetAddressOf()));
  bool ours_reads_t1 = reflection == nullptr;
  D3D11_SHADER_DESC shader_desc = {};
  if (reflection != nullptr) reflection->GetDesc(&shader_desc);
  for (UINT index = 0; index < shader_desc.BoundResources; ++index) {
    D3D11_SHADER_INPUT_BIND_DESC bind = {};
    reflection->GetResourceBindingDesc(index, &bind);
    ours_reads_t1 = ours_reads_t1 || (bind.Type == D3D_SIT_TEXTURE && bind.BindPoint <= 1 && bind.BindPoint + bind.BindCount > 1);
  }
  std::vector<float> depth(static_cast<size_t>(WIDTH) * HEIGHT);
  for (size_t at = 0; at < depth.size(); ++at) depth[at] = 0.2f + (0.6f * static_cast<float>((at * 37) % 101) / 101.f);
  const D3D11_TEXTURE2D_DESC depth_desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_FLOAT,
                                           .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  const D3D11_SUBRESOURCE_DATA depth_data = {.pSysMem = depth.data(), .SysMemPitch = WIDTH * 4};
  ComPtr<ID3D11Texture2D> depth_texture;
  ComPtr<ID3D11ShaderResourceView> depth_view;
  device->CreateTexture2D(&depth_desc, &depth_data, depth_texture.GetAddressOf());
  device->CreateShaderResourceView(depth_texture.Get(), nullptr, depth_view.GetAddressOf());
  // The blurs' camera (blur_y reads c26.w, ours the inverse projection at c17-c20: identity) and the add-on's settings at b13.
  std::array<Float4, 27> camera = {};
  for (UINT row = 0; row < 4; ++row) camera[17 + row][row] = 1.f;
  camera[26][3] = 1000.f;
  ShaderInjectData injected = {};
  injected.ssao_mode = 1.f;
  injected.ssao_strength = 1.f;
  injected.ssao_radius = 1.f;
  injected.units_per_metre = 1.f;
  injected.ssao_thickness = 0.15f;
  injected.ssao_quality = 1.f;
  injected.ssao_directions = 2.f;
  std::vector<uint8_t> injected_bytes((sizeof(injected) + 15) & ~size_t{15});
  std::memcpy(injected_bytes.data(), &injected, sizeof(injected));
  const auto camera_buffer = Constants(camera.data(), sizeof(camera));
  const auto settings_buffer = Constants(injected_bytes.data(), static_cast<UINT>(injected_bytes.size()));
  // An R8 AO target holding a pattern of its own (`seed`).
  const auto ao_target = [&](uint32_t seed) {
    std::vector<uint8_t> texels(static_cast<size_t>(WIDTH) * HEIGHT);
    for (size_t at = 0; at < texels.size(); ++at) texels[at] = static_cast<uint8_t>(((at * 131) + (seed * 71)) % 251);
    const D3D11_TEXTURE2D_DESC desc = {.Width = WIDTH, .Height = HEIGHT, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R8_UNORM,
                                       .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT,
                                       .BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS};
    const D3D11_SUBRESOURCE_DATA data = {.pSysMem = texels.data(), .SysMemPitch = WIDTH};
    ComPtr<ID3D11Texture2D> texture;
    device->CreateTexture2D(&desc, &data, texture.GetAddressOf());
    return texture;
  };
  // `shader` over `groups` with the depth at t0, `input` at t1 and `output` at u0: the output's texels after it.
  const auto run = [&](ID3D11ComputeShader* shader, std::array<UINT, 2> groups, uint32_t input_seed, uint32_t output_seed) {
    const auto input = ao_target(input_seed);
    const auto output = ao_target(output_seed);
    ComPtr<ID3D11ShaderResourceView> input_view;
    ComPtr<ID3D11UnorderedAccessView> output_view;
    device->CreateShaderResourceView(input.Get(), nullptr, input_view.GetAddressOf());
    device->CreateUnorderedAccessView(output.Get(), nullptr, output_view.GetAddressOf());
    const std::array<ID3D11ShaderResourceView*, 2> views = {depth_view.Get(), input_view.Get()};
    context->CSSetShader(shader, nullptr, 0);
    context->CSSetConstantBuffers(0, 1, camera_buffer.GetAddressOf());
    context->CSSetConstantBuffers(13, 1, settings_buffer.GetAddressOf());
    context->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
    context->CSSetUnorderedAccessViews(0, 1, output_view.GetAddressOf(), nullptr);
    context->Dispatch(groups[0], groups[1], 1);
    context->ClearState();
    D3D11_TEXTURE2D_DESC desc = {};
    output->GetDesc(&desc);
    desc.Usage = D3D11_USAGE_STAGING;
    desc.BindFlags = 0;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> staging;
    device->CreateTexture2D(&desc, nullptr, staging.GetAddressOf());
    context->CopyResource(staging.Get(), output.Get());
    std::vector<uint8_t> texels(static_cast<size_t>(WIDTH) * HEIGHT);
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if (SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) {
      for (UINT row = 0; row < HEIGHT; ++row) {
        std::memcpy(texels.data() + (static_cast<size_t>(row) * WIDTH), static_cast<const uint8_t*>(mapped.pData) + (static_cast<size_t>(row) * mapped.RowPitch), WIDTH);
      }
      context->Unmap(staging.Get(), 0);
    }
    return texels;
  };
  const auto apart = [](const std::vector<uint8_t>& left, const std::vector<uint8_t>& right) {
    size_t count = 0;
    for (size_t at = 0; at < left.size(); ++at) count += (left[at] != right[at]) ? 1 : 0;
    return count;
  };
  // Ours as DispatchInstead dispatches it (8 x 8 groups over the output), the game's blurs as traced (32 x 32 groups).
  constexpr std::array<UINT, 2> OURS = {(WIDTH + 7) / 8, (HEIGHT + 7) / 8};
  constexpr std::array<UINT, 2> GAME = {(WIDTH + 31) / 32, (HEIGHT + 31) / 32};
  const size_t ours_apart = apart(run(bitmask.Get(), OURS, 1, 2), run(bitmask.Get(), OURS, 3, 4));
  const size_t blur_y_apart = apart(run(game_y.Get(), GAME, 5, 6), run(game_y.Get(), GAME, 5, 7));
  const size_t blur_x_control = apart(run(game_x.Get(), GAME, 8, 9), run(game_x.Get(), GAME, 10, 9));
  const size_t blur_y_control = apart(run(game_y.Get(), {GAME[0], GAME[1] - 1}, 5, 6), run(game_y.Get(), {GAME[0], GAME[1] - 1}, 5, 7));
  CHECK(!ours_reads_t1 && ours_apart == 0 && blur_y_apart == 0 && blur_x_control > 0 && blur_y_control > 0,
        "bitmask skips: ours declares t1 %d, ours %zu apart, blur_y %zu apart, CONTROLS blur_x %zu, blur_y short %zu", ours_reads_t1, ours_apart,
        blur_y_apart, blur_x_control, blur_y_control);
  std::printf("GT-VBAO leaves the sweep and the collect out: ours (no t1) over A whatever A and B held %zu of %u apart; the game's blur_y over B "
              "whatever B held %zu apart; CONTROLS: the game's blur_x with another B %zu apart, blur_y a group row short %zu apart\n",
              ours_apart, WIDTH * HEIGHT, blur_y_apart, blur_x_control, blur_y_control);
}

// Part 27: Warhammer II's resolve replacement with `hits` in t7 (its every texel's distance), `mips` added to t8's mips 1-6,
// `shadow` t8 mip 0's alpha, the rays at t47 or not.
struct Wh2ResolveRun {
  UINT width = 64;  // the targets'
  UINT height = 64;
  float hits = 65504.f;
  float mips = 0.f;
  float shadow = 1.f;
  bool rays = false;
  float ao = 1.f;           // t1 (the game's AO)
  float occlusion = -1.f;   // t46 (the rays' specular occlusion; below 0: unbound)
  float confidence = 1.f;   // t7's x (the march's hit; 0.4 or below: no confidence)
  float ao_others = -1.f;   // t1's green, blue and alpha (below 0: `ao`)
  float flags = 1.f / 255.f;  // t5's alpha: the material's flags (1 SSR, 64 water)
  float reflection_occlusion = 1.f;  // cb13's (Path-Traced Reflection Occlusion's strength; 1: t46 whole)
};

static std::vector<Float4> RunWh2Resolve(ID3D11ComputeShader* shader, const Wh2ResolveRun& run) {
  constexpr UINT MIPS = 7;
  const UINT width = run.width;
  const UINT height = run.height;
  const size_t texels = static_cast<size_t>(width) * height;
  std::vector<Float4> normal(texels, Float4{0.5f, 0.3125f, 0.5f, 0.f});
  std::vector<Float4> specular(texels, Float4{0.5f, 0.5f, 0.5f, run.flags});
  std::vector<Float4> depth(texels, Float4{0.1f, 0.f, 0.f, 0.f});
  // The march's hits and the lit scene with their mip chains (as the game's downscale leaves them).
  const auto mipped = [&](const std::function<Float4(UINT, UINT, UINT)>& texel) {
    std::vector<std::vector<Float4>> levels;
    std::vector<D3D11_SUBRESOURCE_DATA> initial;
    for (UINT mip = 0; mip < MIPS; ++mip) {
      const UINT level_width = std::max(width >> mip, 1u);
      const UINT level_height = std::max(height >> mip, 1u);
      auto& level = levels.emplace_back(static_cast<size_t>(level_width) * level_height);
      for (UINT y = 0; y < level_height; ++y) {
        for (UINT x = 0; x < level_width; ++x) level[(static_cast<size_t>(y) * level_width) + x] = texel(mip, x, y);
      }
    }
    for (UINT mip = 0; mip < MIPS; ++mip) {
      initial.push_back({.pSysMem = levels[mip].data(), .SysMemPitch = std::max(width >> mip, 1u) * 16});
    }
    const D3D11_TEXTURE2D_DESC desc = {.Width = width, .Height = height, .MipLevels = MIPS, .ArraySize = 1,
                                       .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                       .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    ComPtr<ID3D11Texture2D> texture;
    ComPtr<ID3D11ShaderResourceView> view;
    device->CreateTexture2D(&desc, initial.data(), texture.GetAddressOf());
    device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf());
    return view;
  };
  const auto hits = mipped([&](UINT mip, UINT, UINT) { return Float4{run.confidence, run.hits + static_cast<float>(mip), 0.f, 0.f}; });
  const auto radiance = mipped([&](UINT mip, UINT x, UINT y) {
    const float add = (mip == 0) ? 0.f : run.mips;
    return Float4{static_cast<float>(x) + 0.5f + add, static_cast<float>(y) + 0.5f + add, 1.f + add, (mip == 0) ? run.shadow : 1.f};
  });
  const std::vector<Float4> cube(6, Float4{0.25f, 0.25f, 0.25f, 1.f});
  const auto cube_texture = Texture(1, 1, cube.data(), D3D11_BIND_SHADER_RESOURCE, 6, D3D11_RESOURCE_MISC_TEXTURECUBE);
  ComPtr<ID3D11ShaderResourceView> cube_view;
  const D3D11_SHADER_RESOURCE_VIEW_DESC cube_desc = {.Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .ViewDimension = D3D11_SRV_DIMENSION_TEXTURECUBEARRAY,
                                                     .TextureCubeArray = {.MostDetailedMip = 0, .MipLevels = 1, .First2DArrayFace = 0, .NumCubes = 1}};
  device->CreateShaderResourceView(cube_texture.Get(), &cube_desc, cube_view.GetAddressOf());
  const float ao_others = (run.ao_others < 0.f) ? run.ao : run.ao_others;
  const auto ssao = View(width, height, std::vector<Float4>(texels, Float4{run.ao, ao_others, ao_others, ao_others}));
  const auto harmonics = View(9, 6, std::vector<Float4>(9 * 6, Float4{}));
  const auto cloud = View(4, 4, std::vector<Float4>(16, Float4{}));
  const auto normal_view = View(width, height, normal);
  const auto specular_view = View(width, height, specular);
  const auto depth_view = View(width, height, depth);
  const std::array<ID3D11ShaderResourceView*, 9> views = {cube_view.Get(),     ssao.Get(),       harmonics.Get(), cloud.Get(), normal_view.Get(),
                                                          specular_view.Get(), depth_view.Get(), hits.Get(),      radiance.Get()};
  const auto output = Texture(width, height, nullptr, D3D11_BIND_UNORDERED_ACCESS);
  ComPtr<ID3D11UnorderedAccessView> uav;
  device->CreateUnorderedAccessView(output.Get(), nullptr, uav.GetAddressOf());
  std::array<float, 16 * 4> environment = {};
  environment[0] = 1.f;           // weight 0
  environment[15 * 4 + 1] = 1.f;  // g_environment_count
  // The camera as part 2's (identity view at the origin, x and y over z, near / far around the surface) in WH2's layout.
  std::array<float, 48 * 4> camera = {};
  for (const size_t row : {0u, 1u, 2u}) camera[(1 + row) * 4 + row] = 1.f;
  camera[4 * 4 + 3] = 1.f;
  camera[5 * 4 + 0] = 1.f;
  camera[6 * 4 + 1] = 1.f;
  camera[8 * 4 + 2] = 1.f;
  camera[21 * 4 + 0] = 1.f;
  camera[22 * 4 + 1] = 1.f;
  camera[23 * 4 + 3] = 1.f;
  camera[24 * 4 + 2] = 1.f;
  camera[25 * 4 + 0] = 9.5f;
  camera[25 * 4 + 1] = 10.5f;
  for (const size_t row : {27u, 29u, 31u}) {
    camera[row * 4 + 0] = static_cast<float>(width);
    camera[row * 4 + 1] = static_cast<float>(height);
    camera[row * 4 + 2] = 1.f / static_cast<float>(width);
    camera[row * 4 + 3] = 1.f / static_cast<float>(height);
  }
  // lighting_VS_PS: environment specular on, SSR on, no harmonics, cloud shadows off (scale 1, lerp 0); the sun overhead
  // (colour 1) and the sky's colour 0.5 (the resolve divides the sky's luminance by the sky's and the sun's: not 0 / 0).
  std::array<uint32_t, 19 * 4> lighting = {};
  lighting[0] = 1u;
  lighting[0 * 4 + 2] = std::bit_cast<uint32_t>(1.f);
  for (const size_t channel : {0u, 1u, 2u}) {
    lighting[1 * 4 + channel] = std::bit_cast<uint32_t>(1.f);
    lighting[4 * 4 + channel] = std::bit_cast<uint32_t>(0.5f);
  }
  lighting[11 * 4 + 0] = 1u;
  lighting[12 * 4 + 1] = std::bit_cast<uint32_t>(1.f);
  const std::array<ID3D11Buffer*, 3> buffers = {Constants(environment.data(), sizeof(environment)).Detach(), Constants(camera.data(), sizeof(camera)).Detach(),
                                                Constants(lighting.data(), sizeof(lighting)).Detach()};
  const D3D11_SAMPLER_DESC point = {.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                    .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
  D3D11_SAMPLER_DESC linear = point;
  linear.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
  ComPtr<ID3D11SamplerState> point_sampler;
  ComPtr<ID3D11SamplerState> linear_sampler;
  device->CreateSamplerState(&point, point_sampler.GetAddressOf());
  device->CreateSamplerState(&linear, linear_sampler.GetAddressOf());
  const std::array<ID3D11SamplerState*, 5> samplers = {linear_sampler.Get(), point_sampler.Get(), point_sampler.Get(), point_sampler.Get(), linear_sampler.Get()};
  const auto settings = ReflectionOcclusionSettings<wh2::ShaderInjectData>(run.reflection_occlusion);
  context->CSSetShader(shader, nullptr, 0);
  context->CSSetConstantBuffers(0, static_cast<UINT>(buffers.size()), buffers.data());
  context->CSSetConstantBuffers(13, 1, settings.GetAddressOf());
  context->CSSetShaderResources(0, static_cast<UINT>(views.size()), views.data());
  // The context holds a bound view until ClearState.
  if (run.rays) {
    context->CSSetShaderResources(
        47, 1, View(width, height, std::vector<Float4>(texels, Float4{0.3f, 0.2f, 0.1f, 0.8f})).GetAddressOf());
  }
  if (run.occlusion >= 0.f) {
    context->CSSetShaderResources(
        46, 1, View(width, height, std::vector<Float4>(texels, Float4{run.occlusion, 0.f, 0.f, 0.f})).GetAddressOf());
  }
  context->CSSetSamplers(0, static_cast<UINT>(samplers.size()), samplers.data());
  context->CSSetUnorderedAccessViews(0, 1, uav.GetAddressOf(), nullptr);
  context->Dispatch((width + 31) / 32, (height + 31) / 32, 1);
  context->ClearState();
  context->Flush();
  for (auto* buffer : buffers) buffer->Release();
  return Read(output.Get());
}

// Part 28: the reflection as the scene ends up with it, the scene's environment share with the game's AO (what the sun draws
// added, the resolve's rt_environment) plus the resolve's output. rt_environment from the output itself: at t46 0 and AO 1 the
// output is minus the unoccluded environment E; at t46 1 and no confidence E minus rt_environment.
static void TestWh2OneOcclusion(const std::string& games) {
  const std::string path = games + "/twwarhammer2/shaders/ssr00_0x7E1CDD0A.cs_5_0.hlsl";
  const std::string source = ReadText(path);
  const auto ours = ComputeShader(source, path);
  // The resolve as it was: the cubes' light under t46 with the game's AO too, the march's light with the AO.
  const auto before = ComputeShader(Without(Without(source, "rt_occlusion ? rt_unoccluded : r0.yzw", "r0.yzw"), "if (rt_reflected || rt_occlusion) r0.x = 1;", ""),
                                    path + " (before)");
  if (ours == nullptr || before == nullptr) {
    CHECK(false, "WH2 one occlusion: ssr00_0x7E1CDD0A compiles (and its control)");
    return;
  }
  const auto unoccluded = RunWh2Resolve(ours.Get(), {.occlusion = 0.f, .confidence = 0.f});
  // The scene's share at `ao`, then the final reflection of `shader` at `ao`, t46 `occlusion` (unbound below 0), `confidence`.
  const auto final_reflection = [&](ID3D11ComputeShader* shader, float ao, float occlusion, float confidence) {
    const auto open = RunWh2Resolve(shader, {.ao = ao, .occlusion = 1.f, .confidence = 0.f});
    const auto output = RunWh2Resolve(shader, {.ao = ao, .occlusion = occlusion, .confidence = confidence});
    std::vector<Float4> result(output.size());
    for (size_t at = 0; at < output.size(); ++at) {
      for (size_t channel = 0; channel < 3; ++channel) {
        const float scene = -unoccluded[at][channel] - open[at][channel];
        result[at][channel] = scene + output[at][channel];
      }
    }
    return result;
  };
  int independent = 0;
  int occluded_once = 0;
  int control = 0;
  int scene_ao = 0;
  int twice = 0;
  const auto dark_march = final_reflection(ours.Get(), 0.5f, 0.5f, 1.f);
  const auto light_march = final_reflection(ours.Get(), 1.f, 0.5f, 1.f);
  const auto dark_environment = final_reflection(ours.Get(), 0.5f, 0.5f, 0.f);
  const auto dark_game = final_reflection(ours.Get(), 0.5f, -1.f, 1.f);
  const auto light_game = final_reflection(ours.Get(), 1.f, -1.f, 1.f);
  const auto dark_before = final_reflection(before.Get(), 0.5f, 0.5f, 0.f);
  const auto light_before = final_reflection(before.Get(), 1.f, 0.5f, 0.f);
  const auto open_scene = RunWh2Resolve(ours.Get(), {.ao = 0.5f, .occlusion = 1.f, .confidence = 0.f});
  for (size_t at = 0; at < dark_march.size(); ++at) {
    bool same = true;
    bool once = true;
    bool differs = false;
    for (size_t channel = 0; channel < 3; ++channel) {
      same = same && Near(dark_march[at][channel], light_march[at][channel], 1e-5f);
      once = once && Near(dark_environment[at][channel], -0.5f * unoccluded[at][channel], 1e-5f);
      differs = differs || !Near(dark_game[at][channel], light_game[at][channel], 1e-3f);
      scene_ao += (open_scene[at][channel] != 0.f) ? 1 : 0;
      twice += Near(dark_before[at][channel], light_before[at][channel], 1e-3f) ? 0 : 1;
    }
    independent += same ? 1 : 0;
    occluded_once += once ? 1 : 0;
    control += differs ? 1 : 0;
  }
  const int pixels = static_cast<int>(dark_march.size());
  CHECK(independent == pixels && occluded_once == pixels && control > pixels / 2 && scene_ao > pixels && twice > pixels,
        "WH2 one occlusion: AO-free under t46 %d of %d, environment x t46 alone %d, CONTROLS the game's AO without t46 %d, the resolve as it was %d values, "
        "AO in the scene's share %d",
        independent, pixels, occluded_once, control, twice, scene_ao);
  std::printf("WH2 one occlusion a reflection: under Ray-Traced Specular Occlusion (t46 0.5) the final reflection the same at AO 0.5 and 1 in %d of %d, "
              "the environment E x t46 alone (no AO) in %d; CONTROLS: without t46 the game's AO changes %d; the resolve as it was (AO and t46) changes "
              "%d values with the AO; the scene's share took the AO in %d values\n",
              independent, pixels, occluded_once, control, twice, scene_ao);
}

static void TestWh2ReflectionSkip(const std::string& games) {
  const std::string path = games + "/twwarhammer2/shaders/ssr00_0x7E1CDD0A.cs_5_0.hlsl";
  const auto ours = ComputeShader(ReadText(path), path);
  if (ours == nullptr) {
    CHECK(false, "WH2 reflection skip: ssr00_0x7E1CDD0A compiles");
    return;
  }
  constexpr float MARCH = 2.f;
  const auto rays_first = RunWh2Resolve(ours.Get(), {.rays = true});
  const auto rays_second = RunWh2Resolve(ours.Get(), {.hits = MARCH, .mips = 100.f, .rays = true});
  const auto rays_shadowed = RunWh2Resolve(ours.Get(), {.shadow = 0.25f, .rays = true});
  const auto game_first = RunWh2Resolve(ours.Get(), {});
  const auto game_second = RunWh2Resolve(ours.Get(), {.hits = MARCH, .mips = 100.f});
  const auto differ = [](const Float4& a, const Float4& b) { return std::memcmp(a.data(), b.data(), 3 * sizeof(float)) != 0; };
  int rays_differ = 0;
  int rays_used = 0;
  int shadow_read = 0;
  int game_differ = 0;
  for (size_t at = 0; at < rays_first.size(); ++at) {
    rays_differ += differ(rays_first[at], rays_second[at]) ? 1 : 0;
    rays_used += differ(rays_first[at], game_first[at]) ? 1 : 0;
    shadow_read += differ(rays_first[at], rays_shadowed[at]) ? 1 : 0;
    game_differ += differ(game_first[at], game_second[at]) ? 1 : 0;
  }
  const int pixels = static_cast<int>(rays_first.size());
  CHECK(pixels == 64 * 64 && rays_differ == 0 && rays_used > pixels / 2 && shadow_read > pixels / 2 && game_differ > pixels / 2,
        "WH2 reflection skip: under the rays %d of %d differ with other hits / mips 1-6 (rays in %d), CONTROLS mip 0 alpha %d, without the rays %d",
        rays_differ, pixels, rays_used, shadow_read, game_differ);
  std::printf("WH2 reflection skip: under the rays %d of %d texels differ with other hits (t7) and light mips 1-6 (t8), the rays in %d; CONTROLS: "
              "t8 mip 0's alpha (the preconvolve copy's) changes %d, without the rays the hits and mips change %d\n",
              rays_differ, pixels, rays_used, shadow_read, game_differ);
}

// Part 29: a list of a game's addon.cpp, patched as the runtime patches its LIGHT_BOUNCE_DRAWS rows. sampler_slot >= 0:
// Warhammer II's ALWAYS comparison sampler there (sun_replace_maps.hpp); else the far plane at t1 (atlas_far_plane.hpp),
// with the game's sampler or (own_sampler) our point CLAMP sampler at s1.
static void TestReplaceMaps(const std::string& games, const std::string& dump, const char* game, const char* list_name, int sampler_slot,
                            bool own_sampler) {
  const auto hashes = ListedHashes(games, game, list_name);
  const auto draws = SunDraws(games, game);
  const auto same_bits = [](const std::vector<Float4>& a, const std::vector<Float4>& b) {
    return !a.empty() && a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(Float4)) == 0;
  };
  const bool warhammer2 = sampler_slot >= 0;
  int patched = 0;
  int reached = 0;
  int lit_same = 0;
  int shadowed_same = 0;
  int empty_same = 0;
  int controls = 0;
  int multisampled = 0;
  int single_missed = 0;
  for (const uint32_t hash : hashes) {
    const auto code = GameBytes(dump, hash);
    const auto row = std::ranges::find(draws, hash, &SunRow::hash);
    const auto shadow = ambient_patch::Patch(code, false, 1);
    bool foliage = false;
    const auto ambient = (row == draws.end()) ? std::vector<uint8_t>()
                                              : ambient_patch::PatchAmbient(shadow.empty() ? std::span<const uint8_t>(code) : std::span<const uint8_t>(shadow),
                                                                            &foliage, row->final_sites);
    const auto& ours = ambient.empty() ? shadow : ambient;
    if (code.empty() || shadow.empty() || row == draws.end()) {
      std::printf("  %s %08X: %s\n", game, hash, code.empty() ? "no bytes" : (shadow.empty() ? "no shadow patched" : "not in LIGHT_BOUNCE_DRAWS"));
      continue;
    }
    ++patched;
    multisampled += Multisampled(code) ? 1 : 0;
    // The scene where the atlas's value reaches the game's output.
    ForwardScene lit = {.fill = -1.f};
    for (const float height : {0.f, 4.f}) {
      for (const bool glint : {false, true}) {
        for (const float fill : {0.5f, 0.25f, 1.f, 0.1f}) {
          for (const float sun : {1.f, -1.f}) {
            const ForwardScene scene = {.fill = fill, .sun = sun, .glint = glint, .height = height, .atlas = 0.f};
            ForwardScene other = scene;
            other.atlas = 1.f;
            if (lit.fill < 0.f && !same_bits(DrawForward(code, code, scene), DrawForward(code, code, other))) lit = other;
          }
        }
      }
    }
    if (lit.fill < 0.f) {
      std::printf("  %s %08X: no fill reaches its shadow%s\n", game, hash, Multisampled(code) ? " (MSAA: its G-buffer unbound here)" : "");
      continue;
    }
    ++reached;
    ForwardScene shadowing = lit;
    shadowing.atlas = 0.f;
    // The references: the game's bytes with the atlas lit and with it shading everything.
    ForwardScene lit_reference = lit;
    ForwardScene shadowed_reference = shadowing;
    if (warhammer2) {
      lit_reference.comparison_slot = sampler_slot;
      shadowed_reference = lit;
      shadowed_reference.comparison_slot = sampler_slot;
      shadowed_reference.comparison = D3D11_COMPARISON_NEVER;
    }
    // Replace: the rays' shadow bound at t49 and the runtime's stand-in (Warhammer: the 1 x 1 far plane at t1; Warhammer II:
    // ALWAYS at s1).
    ForwardScene replace = lit;
    if (warhammer2) {
      replace.atlas = 0.f;
      replace.comparison_slot = sampler_slot;
    } else {
      replace.atlas_size = 1;
      if (own_sampler) replace.clamp_slot = 1;
    }
    ForwardScene rays_lit = replace;
    rays_lit.occlusion = 0.f;
    ForwardScene rays_shadowed = replace;
    rays_shadowed.occlusion = 1.f;
    const auto game_lit = DrawForward(code, code, lit_reference);
    const bool lit_ok = same_bits(DrawForward(ours, code, rays_lit), game_lit);
    const bool shadowed_ok = same_bits(DrawForward(ours, code, rays_shadowed), DrawForward(code, code, shadowed_reference));
    lit_same += lit_ok ? 1 : 0;
    shadowed_same += shadowed_ok ? 1 : 0;
    bool empty_ok = true;
    if (warhammer2) {
      ForwardScene half = replace;
      half.occlusion = 0.5f;
      ForwardScene empty = lit;
      empty.atlas = FLT_MAX;
      empty.occlusion = 0.5f;
      empty_ok = same_bits(DrawForward(ours, code, half), DrawForward(ours, code, empty));
      empty_same += empty_ok ? 1 : 0;
    }
    // CONTROL: the rays multiplying the game's shadowing atlas (Replace off) under t49 0.
    ForwardScene multiply = shadowing;
    multiply.occlusion = 0.f;
    const bool control = !same_bits(DrawForward(ours, code, multiply), game_lit);
    controls += control ? 1 : 0;
    std::printf("  %s %08X%s (fill %g, sun %g%s, height %g): t49 0 %s the lit atlas, t49 1 %s the shadowing one%s; CONTROL multiply %s\n", game, hash,
                Multisampled(code) ? " MSAA" : "", lit.fill, lit.sun, lit.glint ? ", glint" : "", lit.height, lit_ok ? "=" : "DIFFERS from",
                shadowed_ok ? "=" : "DIFFERS from", warhammer2 ? (empty_ok ? ", t49 0.5 = over an empty atlas" : ", t49 0.5 DIFFERS over an empty atlas") : "",
                control ? "differs" : "THE SAME");
  }
  const int listed_count = static_cast<int>(hashes.size());
  CHECK(listed_count > 0 && patched == listed_count && single_missed == 0 && lit_same == reached && shadowed_same == reached
            && (!warhammer2 || empty_same == reached) && controls == reached,
        "%s %s Rays Replace Shadow Maps: %d listed, %d patched, %d reached (%d MSAA), lit %d, shadowed %d, empty %d, controls %d", game, list_name,
        listed_count, patched, reached, multisampled, lit_same, shadowed_same, empty_same, controls);
  std::printf("%s %s Rays Replace Shadow Maps: %d listed, %d patched, %d drawn with the atlas reaching the output (%d MSAA, G-buffer unbound here); t49 0 "
              "bit-identical to the game's lit atlas %d, t49 1 to the game's every comparison failing %d%s; CONTROL the rays multiplying the game's "
              "shadowing atlas differ %d\n",
              game, list_name, listed_count, patched, reached, multisampled, lit_same, shadowed_same,
              warhammer2 ? std::format(", t49 0.5 = over an empty atlas {}", empty_same).c_str() : "", controls);
}

// Part 30.
static void TestResolveOneOcclusion(const std::string& games) {
  const std::string path = games + "/twwarhammer/shaders/ssr00_0x6B80E35B.cs_5_0.hlsl";
  const std::string source = ReadText(path);
  const auto ours = ComputeShader(source, path);
  const auto before = ComputeShader(Without(Without(source, "if (rt_reflected && rt_one_occlusion && r0.w == 0) r5.xyz = rt_sun_environment;", ""),
                                            "r0.xyz = r2.www * (r5.xyz - rt_sun_environment) + r0.xyz;", "r0.xyz = r2.www * (r5.xyz - rt_environment) + r0.xyz;"),
                                    path + " (as it was)");
  constexpr float WATER = 64.f / 255.f;
  constexpr float GLOSS = 0.5f;           // RunResolve's channel 1 z
  constexpr float ENVIRONMENT = 0.25f;    // its cube
  constexpr float RAYS_SHARE = 0.8f;      // its rays' confidence
  constexpr std::array<float, 3> RAYS = {0.3f, 0.2f, 0.1f};
  const auto cubes = RunResolve(ours.Get(), {.flags = WATER, .confidence = 0.f});
  const auto game = RunResolve(ours.Get(), {});
  const auto factor = [](float ao) { return 1.f + ((1.f - GLOSS) * (ao - 1.f)); };
  // The final reflection: the sun draws' cubes' light (K x f(a)) plus the output.
  const auto final_reflection = [&](ID3D11ComputeShader* shader, ResolveRun run) {
    auto output = RunResolve(shader, run);
    for (size_t at = 0; at < output.size(); ++at) {
      for (size_t channel = 0; channel < 3; ++channel) output[at][channel] += cubes[at][channel] * factor(run.ao);
    }
    return output;
  };
  int cube_light = 0;
  int march_alone = 0;
  int cubes_alone = 0;
  int rays_expected = 0;
  int rays_occlusion_expected = 0;
  int game_kept = 0;
  int control_ao = 0;
  int control_rays = 0;
  const auto march_dark = final_reflection(ours.Get(), {.occlusion = 0.5f, .ao = 0.f});
  const auto march_half = final_reflection(ours.Get(), {.occlusion = 0.5f, .ao = 0.5f});
  const auto march_open = final_reflection(ours.Get(), {.occlusion = 0.5f, .ao = 1.f});
  const auto cubes_half = final_reflection(ours.Get(), {.confidence = 0.f, .occlusion = 0.5f, .ao = 0.5f});
  const auto rays_half = final_reflection(ours.Get(), {.rays = true, .ao = 0.5f});
  const auto rays_occluded = final_reflection(ours.Get(), {.rays = true, .occlusion = 0.5f, .ao = 0.25f});
  const auto t45_alone = RunResolve(ours.Get(), {.ao = 0.5f});
  const auto before_game = RunResolve(before.Get(), {});
  const auto before_dark = final_reflection(before.Get(), {.occlusion = 0.5f, .ao = 0.f});
  const auto before_open = final_reflection(before.Get(), {.occlusion = 0.5f, .ao = 1.f});
  const auto before_rays = final_reflection(before.Get(), {.rays = true, .ao = 0.5f});
  for (size_t at = 0; at < game.size(); ++at) {
    bool march = true;
    bool environment = true;
    bool traced = true;
    bool traced_occluded = true;
    bool ao_changes = false;
    bool rays_differ = false;
    bool lit = false;
    for (size_t channel = 0; channel < 3; ++channel) {
      const float k = cubes[at][channel];
      lit = lit || k > 1e-4f;
      const float hit = game[at][channel] + k;
      march = march && Near(march_dark[at][channel], hit, 1e-4f) && Near(march_half[at][channel], hit, 1e-4f) && Near(march_open[at][channel], hit, 1e-4f);
      environment = environment && Near(cubes_half[at][channel], k * 0.5f, 1e-4f);
      const float expected = (k / ENVIRONMENT * RAYS_SHARE * RAYS[channel]) + (k * (1.f - RAYS_SHARE) * factor(0.5f));
      traced = traced && Near(rays_half[at][channel], expected, 1e-4f);
      const float expected_occluded = (k / ENVIRONMENT * RAYS_SHARE * RAYS[channel]) + (k * (1.f - RAYS_SHARE) * factor(0.25f));
      traced_occluded = traced_occluded && Near(rays_occluded[at][channel], expected_occluded, 1e-4f);
      ao_changes = ao_changes || !Near(before_dark[at][channel], before_open[at][channel], 1e-3f);
      rays_differ = rays_differ || !Near(before_rays[at][channel], expected, 1e-3f);
    }
    cube_light += lit ? 1 : 0;
    march_alone += march ? 1 : 0;
    cubes_alone += environment ? 1 : 0;
    rays_expected += traced ? 1 : 0;
    rays_occlusion_expected += traced_occluded ? 1 : 0;
    game_kept += (std::memcmp(t45_alone[at].data(), game[at].data(), 12) == 0 && std::memcmp(before_game[at].data(), game[at].data(), 12) == 0) ? 1 : 0;
    control_ao += ao_changes ? 1 : 0;
    control_rays += rays_differ ? 1 : 0;
  }
  const int pixels = static_cast<int>(game.size());
  CHECK(cube_light == pixels && march_alone == pixels && cubes_alone == pixels && rays_expected == pixels && rays_occlusion_expected == pixels
            && game_kept == pixels && control_ao == pixels && control_rays == pixels,
        "WH1 one occlusion: cubes' light %d of %d, t46 march alone %d, cubes x t46 alone %d, rays %d, rays + t46 %d, t45 alone the game's %d, CONTROLS "
        "AO %d, rays %d",
        cube_light, pixels, march_alone, cubes_alone, rays_expected, rays_occlusion_expected, game_kept, control_ao, control_rays);
  std::printf("WH1 one occlusion a reflection (cubes' light K > 0 in %d of %d): under t46 0.5 the march's light alone at AO 0 / 0.5 / 1 %d, the cubes' "
              "light K x t46 alone %d; under the rays' reflections 0.8 x their light + 0.2 x K x f(AO) %d (with t46 %d); t45 without t46 or the rays "
              "bit for bit the game's %d; CONTROLS the resolve as it was: the AO changes it under t46 %d, the rays' case differs %d\n",
              cube_light, pixels, march_alone, cubes_alone, rays_expected, rays_occlusion_expected, game_kept, control_ao, control_rays);
}

// Part 31.
static void TestWh2AmbientReaders(const std::string& games, const std::string& dump) {
  int rows = 0;
  int red_only = 0;
  int follows = 0;
  for (const auto& [hash, final_sites, shadowless, reads] : SunDraws(games, "twwarhammer2")) {
    const auto code = GameBytes(dump, hash);
    if (code.empty() || Multisampled(code)) continue;
    ComPtr<ID3D11ShaderReflection> reflection;
    D3DReflect(code.data(), code.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(reflection.GetAddressOf()));
    D3D11_SHADER_INPUT_BIND_DESC bind = {};
    if (FAILED(reflection->GetResourceBindingDescByName("t_ssao", &bind))) continue;
    ++rows;
    SunScene scene = {.lighting = SunLighting({0.f, 0.f, 0.f, 0.f}, {1.f, 1.f, 1.f, 1.f}, 1.f)};
    scene.ao = {0.25f, 0.f, 0.f, 0.f};
    const auto others_zero = DrawGame(code, scene);
    scene.ao = {0.25f, 1.f, 1.f, 1.f};
    const auto others_one = DrawGame(code, scene);
    scene.ao = {1.f, 0.f, 0.f, 0.f};
    const auto open = DrawGame(code, scene);
    const bool same = std::memcmp(others_zero.data(), others_one.data(), sizeof(Float4)) == 0;
    red_only += same ? 1 : 0;
    follows += (others_one != open) ? 1 : 0;
    if (!same) std::printf("  WH2 %08X reads t_ssao's other channels\n", hash);
  }
  const std::string path = games + "/twwarhammer2/shaders/ssr00_0x7E1CDD0A.cs_5_0.hlsl";
  const auto resolve = ComputeShader(ReadText(path), path);
  const auto zero = RunWh2Resolve(resolve.Get(), {.ao = 0.5f, .ao_others = 0.f});
  const auto one = RunWh2Resolve(resolve.Get(), {.ao = 0.5f, .ao_others = 1.f});
  const auto open = RunWh2Resolve(resolve.Get(), {.ao = 1.f, .ao_others = 1.f});
  int resolve_differ = 0;
  int resolve_follows = 0;
  for (size_t at = 0; at < zero.size(); ++at) {
    resolve_differ += (std::memcmp(zero[at].data(), one[at].data(), 12) != 0) ? 1 : 0;
    resolve_follows += (std::memcmp(one[at].data(), open[at].data(), 12) != 0) ? 1 : 0;
  }
  const int pixels = static_cast<int>(zero.size());
  CHECK(rows > 0 && red_only == rows && follows == rows && resolve_differ == 0 && resolve_follows > pixels / 2,
        "WH2 SSAO readers: %d sun rows, red only %d, follow %d; the resolve %d of %d differ with the other channels, follows %d", rows, red_only,
        follows, resolve_differ, pixels, resolve_follows);
  std::printf("WH2 SSAO readers: %d single-sampled sun rows with t_ssao read its red alone in %d (CONTROL their light follows it: %d); the SSR "
              "resolve's t1: %d of %d texels differ with the other channels 0 / 1 (CONTROL the red moves %d)\n",
              rows, red_only, follows, resolve_differ, pixels, resolve_follows);
}

// Part 32.
static void TestReflectionOcclusionStrength(const std::string& games) {
  constexpr float WATER = 64.f / 255.f;
  constexpr float GLOSS = 0.5f;  // RunResolve's channel 1 z
  const auto factor = [](float ao) { return 1.f + ((1.f - GLOSS) * (ao - 1.f)); };
  const auto bit_same = [](const std::vector<Float4>& a, const std::vector<Float4>& b) {
    int same = 0;
    for (size_t at = 0; at < a.size(); ++at) same += (std::memcmp(a[at].data(), b[at].data(), 12) == 0) ? 1 : 0;
    return same;
  };
  // Warhammer: the resolve before the row (t46 straight on the cubes' light).
  const std::string path = games + "/twwarhammer/shaders/ssr00_0x6B80E35B.cs_5_0.hlsl";
  const std::string source = ReadText(path);
  const auto ours = ComputeShader(source, path);
  const auto before = ComputeShader(Without(source, "if (!rt_reflected) r5.xyz = rt_traced_occluded;",
                                            "if (!rt_reflected) r5.xyz = RtOccludedEnvironment(rt_texel, r5.xyz);"),
                                    path + " (before the row)");
  const std::array<ResolveRun, 7> runs = {{
      {},
      {.occlusion = 0.5f},
      {.occlusion = 0.5f, .ao = 0.5f},
      {.confidence = 0.f, .occlusion = 0.5f, .ao = 0.5f},
      {.flags = WATER, .confidence = 0.f, .occlusion = 0.5f},
      {.rays = true, .ao = 0.5f},
      {.rays = true, .occlusion = 0.5f, .ao = 0.25f},
  }};
  int whole_same = 0;
  for (const auto& run : runs) whole_same += bit_same(RunResolve(ours.Get(), run), RunResolve(before.Get(), run));
  const auto cubes = RunResolve(ours.Get(), {.flags = WATER, .confidence = 0.f});
  const auto game = RunResolve(ours.Get(), {});
  const auto cubes_off = RunResolve(ours.Get(), {.confidence = 0.f, .occlusion = 0.5f, .ao = 0.5f, .reflection_occlusion = 0.f});
  const auto cubes_half = RunResolve(ours.Get(), {.confidence = 0.f, .occlusion = 0.5f, .ao = 0.5f, .reflection_occlusion = 0.5f});
  const auto cubes_whole = RunResolve(ours.Get(), {.confidence = 0.f, .occlusion = 0.5f, .ao = 0.5f});
  const auto water_half = RunResolve(ours.Get(), {.flags = WATER, .confidence = 0.f, .occlusion = 0.5f, .reflection_occlusion = 0.5f});
  const auto march_half = RunResolve(ours.Get(), {.occlusion = 0.5f, .ao = 0.5f, .reflection_occlusion = 0.5f});
  int off_game_ao = 0;
  int half_mixed = 0;
  int water_mixed = 0;
  int march_alone = 0;
  int control = 0;
  for (size_t at = 0; at < game.size(); ++at) {
    bool off = true;
    bool half = true;
    bool water = true;
    bool march = true;
    bool differs = false;
    for (size_t channel = 0; channel < 3; ++channel) {
      const float k = cubes[at][channel];
      const float sun = k * factor(0.5f);  // what the sun draws added (the final reflection = it + the output)
      off = off && Near(cubes_off[at][channel] + sun, sun, 1e-4f);
      half = half && Near(cubes_half[at][channel] + sun, k * ((0.5f * factor(0.5f)) + (0.5f * 0.5f)), 1e-4f);
      water = water && Near(water_half[at][channel], k * 0.75f, 1e-4f);
      march = march && Near(march_half[at][channel] + sun, game[at][channel] + k, 1e-4f);
      differs = differs || !Near(cubes_half[at][channel], cubes_whole[at][channel], 1e-3f);
    }
    off_game_ao += off ? 1 : 0;
    half_mixed += half ? 1 : 0;
    water_mixed += water ? 1 : 0;
    march_alone += march ? 1 : 0;
    control += differs ? 1 : 0;
  }
  const int pixels = static_cast<int>(game.size());
  const int whole_texels = pixels * static_cast<int>(runs.size());
  CHECK(whole_same == whole_texels && off_game_ao == pixels && half_mixed == pixels && water_mixed == pixels && march_alone == pixels && control == pixels,
        "WH1 reflection occlusion strength: 1 = before %d of %d, 0 the game's AO %d, 0.5 mixed %d, water %d, march %d of %d, CONTROL %d", whole_same,
        whole_texels, off_game_ao, half_mixed, water_mixed, march_alone, pixels, control);
  std::printf("WH1 Path-Traced Reflection Occlusion: strength 1 bit-identical to the resolve before the row in %d of %d texels (%zu runs: t46, t45, the "
              "rays, water); with t46 0.5 and AO 0.5 the cubes' light at 0 the game's AO alone %d of %d, at 0.5 K x (0.5 f(a) + 0.25) %d, water at 0.5 "
              "K x 0.75 %d, the march's light still alone %d; CONTROL 0.5 differs from 1 in %d\n",
              whole_same, whole_texels, runs.size(), off_game_ao, pixels, half_mixed, water_mixed, march_alone, control);

  // Warhammer II: the resolve before the row.
  const std::string wh2_path = games + "/twwarhammer2/shaders/ssr00_0x7E1CDD0A.cs_5_0.hlsl";
  const std::string wh2_source = ReadText(wh2_path);
  const auto wh2_ours = ComputeShader(wh2_source, wh2_path);
  const auto wh2_before = ComputeShader(
      Without(Without(Without(wh2_source, "if (!rt_reflected) r0.yzw = rt_traced_occluded;",
                              "if (!rt_reflected) r0.yzw = RtOccludedEnvironment(rt_texel, rt_occlusion ? rt_unoccluded : r0.yzw);"),
                      "if (rt_occlusion && !rt_reflected) r0.x = rt_march_occlusion;", ""),
              "if (!rt_reflected) r1.xyz = rt_water_occluded;", "if (!rt_reflected) r1.xyz = RtOccludedEnvironment(rt_texel, r1.xyz);"),
      wh2_path + " (before the row)");
  const std::array<Wh2ResolveRun, 8> wh2_runs = {{
      {},
      {.ao = 0.5f},
      {.ao = 0.5f, .occlusion = 0.5f},
      {.ao = 0.5f, .occlusion = 0.5f, .confidence = 0.f},
      {.rays = true, .ao = 0.5f, .occlusion = 0.5f},
      {.flags = WATER},
      {.occlusion = 0.5f, .flags = WATER},
      {.rays = true, .occlusion = 0.5f, .flags = WATER},
  }};
  int wh2_whole_same = 0;
  for (const auto& run : wh2_runs) wh2_whole_same += bit_same(RunWh2Resolve(wh2_ours.Get(), run), RunWh2Resolve(wh2_before.Get(), run));
  // Strength 0 under t46 = t46 unbound; 0.5 = the mean of 0 and 1 (march and cubes, water).
  int wh2_off_same = 0;
  int wh2_linear = 0;
  int wh2_control = 0;
  int wh2_texels = 0;
  for (Wh2ResolveRun run : {Wh2ResolveRun{.ao = 0.5f, .occlusion = 0.25f}, Wh2ResolveRun{.ao = 0.5f, .occlusion = 0.25f, .confidence = 0.f},
                            Wh2ResolveRun{.occlusion = 0.25f, .flags = WATER}}) {
    const auto whole = RunWh2Resolve(wh2_ours.Get(), run);
    run.reflection_occlusion = 0.5f;
    const auto half = RunWh2Resolve(wh2_ours.Get(), run);
    run.reflection_occlusion = 0.f;
    const auto off = RunWh2Resolve(wh2_ours.Get(), run);
    run.occlusion = -1.f;
    run.reflection_occlusion = 1.f;
    wh2_off_same += bit_same(off, RunWh2Resolve(wh2_ours.Get(), run));
    for (size_t at = 0; at < whole.size(); ++at) {
      bool linear = true;
      bool differs = false;
      for (size_t channel = 0; channel < 3; ++channel) {
        const float mean = 0.5f * (off[at][channel] + whole[at][channel]);
        linear = linear && std::fabs(half[at][channel] - mean) <= (1e-5f * (std::fabs(off[at][channel]) + std::fabs(whole[at][channel]))) + 1e-7f;
        differs = differs || !Near(half[at][channel], whole[at][channel], 1e-3f);
      }
      wh2_linear += linear ? 1 : 0;
      wh2_control += differs ? 1 : 0;
    }
    wh2_texels += static_cast<int>(whole.size());
  }
  const int wh2_whole_texels = static_cast<int>(wh2_runs.size()) * 64 * 64;
  CHECK(wh2_whole_same == wh2_whole_texels && wh2_off_same == wh2_texels && wh2_linear == wh2_texels && wh2_control > wh2_texels / 2,
        "WH2 reflection occlusion strength: 1 = before %d of %d, 0 = t46 unbound %d, 0.5 the mean %d of %d, CONTROL %d", wh2_whole_same, wh2_whole_texels,
        wh2_off_same, wh2_linear, wh2_texels, wh2_control);
  std::printf("WH2 Path-Traced Reflection Occlusion: strength 1 bit-identical to the resolve before the row in %d of %d texels (%zu runs: t46, the game's "
              "AO, the rays, water); with t46 0.25 (march, cubes, water) 0 bit-identical to t46 unbound %d of %d, 0.5 the mean of 0 and 1 %d; CONTROL 0.5 "
              "differs from 1 in %d\n",
              wh2_whole_same, wh2_whole_texels, wh2_runs.size(), wh2_off_same, wh2_texels, wh2_linear, wh2_control);
}

// Part 33.
static void TestGuideFresnel(const std::string& games, bool warhammer) {
  const std::string path = games + (warhammer ? "/twwarhammer" : "/twwarhammer2") + "/aa_rr_guides.cs_5_0.hlsl";
  const std::string shared_path = games + "/twwarhammer2/aa_rr_guides.cs_5_0.hlsl";
  const auto guides = ComputeShader(ReadText(path), path);
  const auto bare_guides = ComputeShader(Without(ReadText(shared_path), "RrSpecularAlbedo(specular, linear_roughness, n_dot_v)", "specular"),
                                         shared_path + " (bare specular colour)");
  const std::array<std::array<float, 2>, 6> normals = {{{0.62f, 0.55f}, {0.71f, 0.6f}, {0.83f, 0.53f}, {0.58f, 0.7f}, {0.9f, 0.66f}, {0.66f, 0.72f}}};
  int cases = 0;
  int fresnel_misses = 0;
  int roughness_misses = 0;
  int water_misses = 0;
  int others_same = 0;
  int differs = 0;
  int lobes_differ = 0;
  float largest = 0.f;
  for (const auto& normal : normals) {
    const float theta = (normal[0] * 3.14159265f) - 1.57079633f;
    const float phi = (normal[1] * 6.2831853f) - 3.14159265f;
    const float n_dot_v = GuidesNdotV({std::cos(phi) * std::cos(theta), std::sin(theta), std::sin(phi) * std::cos(theta)});
    for (const float gloss : {0.3f, 0.8f}) {
      for (const float specular : {0.04f, 0.3f}) {
        ++cases;
        const SunScene scene = {.albedo = 0.5f, .normal = normal, .gloss = gloss, .specular = specular};
        const auto ours = RunGuides(guides.Get(), scene);
        const auto bare = RunGuides(bare_guides.Get(), scene);
        const float roughness = 1.f - gloss;
        lobes_differ += (std::fabs(ours[3][0] - LobeRoughness(gloss)) > 0.05f) ? 1 : 0;
        const float miss = std::fabs(ours[1][0] - ReferenceSpecularAlbedo(games, specular, roughness, n_dot_v));
        largest = std::max(largest, miss);
        fresnel_misses += (miss > 1e-4f) ? 1 : 0;
        roughness_misses += (std::fabs(ours[3][0] - roughness) > 1e-4f) ? 1 : 0;
        differs += (std::fabs(ours[1][0] - specular) > 1e-3f) ? 1 : 0;
        others_same += (std::memcmp(ours[0].data(), bare[0].data(), 16) == 0 && std::memcmp(ours[2].data(), bare[2].data(), 16) == 0
                        && std::memcmp(ours[3].data(), bare[3].data(), 16) == 0)
                           ? 1
                           : 0;
        SunScene water_scene = scene;
        water_scene.flags = 64.f;
        for (const float softer : {0.f, 0.06f}) {
          const float water_roughness = std::max(WATER_ROUGHNESS, softer);
          const auto water = RunGuides(guides.Get(), water_scene, softer);
          water_misses += (std::fabs(water[1][0] - ReferenceSpecularAlbedo(games, 0.02f, water_roughness, n_dot_v)) <= 1e-4f && water[0][0] == 0.f
                           && std::fabs(water[3][0] - water_roughness) < 4e-5f)
                              ? 0
                              : 1;
        }
      }
    }
  }
  const auto sky = RunGuides(guides.Get(), {.albedo = 0.8f, .normal = {0.f, 0.f}, .gloss = 0.f, .specular = 0.f});
  const bool sky_right = std::fabs(sky[0][0] - 0.5f) < 2e-5f && sky[1][0] == 0.f && sky[2][0] == 0.f && sky[2][1] == 0.f && sky[2][2] == 0.f && sky[3][0] == 0.f;
  const float mirror = RunGuides(guides.Get(), {.albedo = 0.5f, .normal = normals[0], .gloss = 0.97f, .specular = 0.3f})[3][0];
  CHECK(lobes_differ == cases, "RR guides: CONTROL the default lobe, no longer traced here, off in %d of %d", lobes_differ, cases);
  CHECK(fresnel_misses == 0 && roughness_misses == 0 && water_misses == 0 && others_same == cases && differs > cases / 2,
        "RR specular Fresnel: %d misses of %d (largest %.3g), roughness %d, water %d, others the same %d, CONTROL %d differ", fresnel_misses, cases, largest,
        roughness_misses, water_misses, others_same, differs);
  const bool mirror_right = std::fabs(mirror - 0.03f) < 2e-5f;
  CHECK(sky_right && mirror_right, "RR guides: the sky's %g %g %g %g, a mirror's roughness %g", sky[0][0], sky[1][0], sky[2][0], sky[3][0], mirror);
  std::printf("RR guides (%s): specular albedo %d of %d cases within 1e-4 of RrSpecularAlbedo at the worked-out NdotV and its roughness (largest "
              "%.3g), roughness %d misses; water F0 0.02 at 0.03 and 0.06 %d misses; diffuse albedo, normals, roughness as with the bare colour %d; the sky "
              "0.5 / 0 / 0 / 0 %s, gloss 0.97 %s; CONTROLS differs from the bare colour %d, the default lobe, no longer traced here, off %d of %d\n",
              warhammer ? "Warhammer" : "Warhammer II", cases - fresnel_misses, cases, largest, roughness_misses, water_misses, others_same, sky_right ? "yes" : "NO", mirror_right ? "yes" : "NO", differs, lobes_differ, cases);
}

// Part 33, the traced lobe against the guide.
static void TestSquaredLobe(const std::string& games, bool warhammer) {
  const std::string lobe_path = games + "/twattila/rr_specular.hlsli";
  const std::string lobe_text = ReadText(lobe_path);
  const auto lobe_shader = [&](const std::string& text) {
    return ComputeShader(text + "\ncbuffer inputs : register(b0) { float4 g_inputs; };\n"
                                "RWTexture2D<float4> result : register(u0);\n"
                                "[numthreads(1, 1, 1)] void main() { result[uint2(0, 0)] = float4(ReflectAlphaOf(g_inputs.x, true), "
                                "ReflectAlphaOf(g_inputs.x, false), 0.f, 0.f); }\n",
                         lobe_path);
  };
  // ReflectAlphaOf with Squared Lobe and without.
  const auto alphas = [&](ID3D11ComputeShader* shader, float roughness) {
    const std::array<float, 4> inputs = {roughness, 0.f, 0.f, 0.f};
    const auto buffer = Constants(inputs.data(), sizeof(inputs));
    const auto output = Texture(1, 1, nullptr, D3D11_BIND_UNORDERED_ACCESS);
    ComPtr<ID3D11UnorderedAccessView> uav;
    device->CreateUnorderedAccessView(output.Get(), nullptr, uav.GetAddressOf());
    context->CSSetShader(shader, nullptr, 0);
    context->CSSetConstantBuffers(0, 1, buffer.GetAddressOf());
    context->CSSetUnorderedAccessViews(0, 1, uav.GetAddressOf(), nullptr);
    context->Dispatch(1, 1, 1);
    context->ClearState();
    const Float4 texel = Read(output.Get())[0];
    return std::array<float, 2>{texel[0], texel[1]};
  };
  const auto lobe = lobe_shader(lobe_text);
  const auto linear_alpha = lobe_shader(Without(lobe_text, "return max(roughness * roughness, MIRROR_ALPHA);", "return max(roughness, MIRROR_ALPHA);"));
  const std::string path = games + (warhammer ? "/twwarhammer" : "/twwarhammer2") + "/aa_rr_guides.cs_5_0.hlsl";
  const std::string shared_path = games + "/twwarhammer2/aa_rr_guides.cs_5_0.hlsl";
  const auto guides = ComputeShader(ReadText(path), path);
  const auto alpha_guides = ComputeShader(Without(ReadText(shared_path), "linear_roughness = saturate(1.f - normal.z);",
                                                  "linear_roughness = saturate(1.f - normal.z) * saturate(1.f - normal.z);"),
                                          shared_path + " (alpha in the guide)");
  int misses = 0;
  int formula_misses = 0;
  int guide_misses = 0;
  int default_near = 0;
  float largest = 0.f;
  for (int step = 5; step <= 19; ++step) {
    const float gloss = static_cast<float>(step) * 0.05f;
    const SunScene scene = {.albedo = 0.5f, .normal = {0.62f, 0.55f}, .gloss = gloss, .specular = 0.3f};
    const float guide = RunGuides(guides.Get(), scene)[3][0];
    const float alpha_guide = RunGuides(alpha_guides.Get(), scene)[3][0];
    const std::array<float, 2> traced = alphas(lobe.Get(), 1.f - gloss);
    const auto off = [&](float told, float alpha) { return std::fabs(std::max(told * told, 0.0016f) - alpha); };
    largest = std::max(largest, off(guide, traced[0]));
    misses += (off(guide, traced[0]) > 1.f / 255.f) ? 1 : 0;
    formula_misses += (off(guide, alphas(linear_alpha.Get(), 1.f - gloss)[0]) > 1.f / 255.f) ? 1 : 0;
    guide_misses += (off(alpha_guide, traced[0]) > 1.f / 255.f) ? 1 : 0;
    if (step >= 6 && step <= 16) default_near += (std::fabs(std::sqrt(traced[1]) - guide) > 0.05f) ? 0 : 1;
  }
  CHECK(misses == 0, "%d of 15 glosses: the traced alpha is not the guide's square (largest %.3g)", misses, largest);
  CHECK(default_near == 0, "CONTROL the default lobe is within 0.05 at %d of 11 glosses", default_near);
  CHECK(formula_misses >= 10 && guide_misses >= 10, "CONTROL alpha = roughness missed %d times, a guide of alpha %d", formula_misses, guide_misses);
  // Softer Water Reflections under each lobe.
  const auto radius = [](float alpha) { return static_cast<int>(std::lround(std::clamp(std::sqrt(alpha) * 3.f, 0.f, 1.f) * 2.f)); };
  const std::string core = ReadText(games + "/twattila/rt_core.hpp");
  CHECK(core.find("WATER_SOFT_ROUGHNESS = 0.06f;") != std::string::npos && core.find("WATER_SOFT_ROUGHNESS_SQUARED = 22.f / 255.f;") != std::string::npos,
        "Softer Water's two values changed");
  const std::array<float, 2> soft = alphas(lobe.Get(), 0.06f);
  const float soft_squared = alphas(lobe.Get(), 22.f / 255.f)[0];
  CHECK(radius(soft[1]) == 1 && radius(soft_squared) == 1, "Softer Water's filter radius %d, with Squared Lobe %d", radius(soft[1]), radius(soft_squared));
  CHECK(radius(soft[0]) == 0, "CONTROL 0.06 with Squared Lobe keeps radius %d", radius(soft[0]));
  std::printf("RR guides (%s): the guide's square is the traced alpha at %d of 15 glosses (largest %.3g); Softer Water's alpha %.5f, with Squared Lobe %.5f; "
              "CONTROLS alpha = roughness missed %d times, a guide of alpha %d\n",
              warhammer ? "Warhammer" : "Warhammer II", 15 - misses, largest, soft[1], soft_squared, formula_misses, guide_misses);
}

// Part 33: the games whose guides hold their own linear roughness set Squared Lobe on what they hand to rt_scene.
static void TestSquaredLobeSet(const std::string& games) {
  struct Place {
    const char* file;
    const char* from;
    const char* line;
    const char* to;
  };
  constexpr std::array<Place, 5> PLACES = {{
      {"/twwarhammer/addon.cpp", "rt_scene::SettingsOf(rt_sliders", "rt_settings.reflection_squared_lobe = true;", "rt_scene::Update(rt_settings);"},
      {"/twwarhammer2/addon.cpp", "rt_scene::SettingsOf(rt_sliders", "rt_settings.reflection_squared_lobe = true;", "rt_scene::Update(rt_settings);"},
      {"/divinity2originalsindefinitive/ray_tracing.hpp", "rt_scene::SettingsOf(sliders", "settings.reflection_squared_lobe = true;", "rt_scene::Update(settings);"},
      {"/expeditionsrome/dlss_graphics.hpp", "rt_scene::SettingsOf(rt_sliders", "ray_tracing_settings.reflection_squared_lobe = true;",
       "ray_tracing::Update(ray_tracing_settings"},
      {"/talesofarise/dlss_graphics.hpp", "auto helper_rays = all_rays;", "helper_rays.reflection_squared_lobe = true;", "ray_tracing::Update(helper_rays);"},
  }};
  for (const Place& place : PLACES) {
    const std::string text = ReadText(games + place.file);
    const auto set = [&](const std::string& source) {
      const size_t from = source.rfind(place.from);
      if (from == std::string::npos) return false;
      const size_t to = source.find(place.to, from);
      // The line itself, not one in a comment: only spaces before it.
      for (size_t found = source.find(place.line, from); found != std::string::npos && to != std::string::npos && found < to;
           found = source.find(place.line, found + 1)) {
        const size_t start = source.rfind('\n', found) + 1;
        if (source.find_first_not_of(' ', start) == found) return true;
      }
      return false;
    };
    CHECK(set(text), "%s: no '%s' before its Update", place.file, place.line);
    CHECK(!set(Without(text, place.line, "")), "CONTROL %s: the line taken out is not seen", place.file);
  }
  std::printf("Squared Lobe set in %zu games between SettingsOf and Update; CONTROL each line taken out is seen\n", PLACES.size());
}

// Part 34 (R-640).
static void TestResolvesOnGameBits(const std::string& root, const std::string& dump, const std::string& wh2_dump) {
  constexpr UINT WIDTH = 3840;
  constexpr UINT HEIGHT = 2160;
  constexpr size_t TEXELS = size_t{WIDTH} * HEIGHT;
  constexpr float WATER = 64.f / 255.f;
  const std::string wh2_path = root + "/src/games/twwarhammer2/shaders/ssr00_0x7E1CDD0A.cs_5_0.hlsl";
  const auto bare_code =
      CompileText(Without(ReadText(wh2_path), "(rt_occluded - (rt_occlusion ? rt_environment : 0.f))",
                          "(rt_occluded - rt_environment)"),
                  wh2_path, "main", "cs_5_0");
  const auto shader = [](std::span<const uint8_t> code) {
    ComPtr<ID3D11ComputeShader> made;
    if (!code.empty()) {
      gpu_device->CreateComputeShader(code.data(), code.size(), nullptr, made.GetAddressOf());
    }
    return made;
  };
  const auto wh1_game = shader(GameBytes(dump, 0x6B80E35B));
  const auto wh1_ours = shader(Bytes(root + "/build/twwarhammer.include/embed/0x6B80E35B.cso"));
  const auto wh2_game = shader(GameBytes(wh2_dump, 0x7E1CDD0A));
  const auto wh2_ours = shader(Bytes(root + "/build/twwarhammer2.include/embed/0x7E1CDD0A.cso"));
  const auto wh2_bare =
      shader({static_cast<const uint8_t*>(bare_code->GetBufferPointer()), bare_code->GetBufferSize()});
  if (!(wh1_game && wh1_ours && wh2_game && wh2_ours && wh2_bare)) {
    CHECK(false, "resolves on the game's bits: the game's 6B80E35B / 7E1CDD0A, the build's csos, the bare control");
    return;
  }
  const auto apart = [](const std::vector<Float4>& a, const std::vector<Float4>& b) {
    size_t count = 0;
    for (size_t at = 0; at < a.size(); ++at) count += (std::memcmp(a[at].data(), b[at].data(), 12) == 0) ? 0 : 1;
    return count;
  };
  const auto bit_equal = [&](const std::vector<Float4>& a, const std::vector<Float4>& b) { return apart(a, b) == 0; };
  size_t largest_gap = 0;
  // The texels of `draw_ours` off the variant of `draw_game` (the reference) it matches.
  const auto judge = [&](const std::string& label, const auto& draw_game, const auto& draw_ours) {
    std::vector<std::vector<Float4>> variants = {draw_game()};
    std::vector<Float4> pass = draw_ours();
    const size_t matched =
        tw_test::MatchVariant(apart, apart, bit_equal, draw_game, draw_ours, label, &variants, &pass, &largest_gap);
    const size_t off = apart(pass, variants[matched]);
    std::printf("  %s: %zu of %zu texels off\n", label.c_str(), off, TEXELS);
    return off;
  };
  // The helpers draw on `device`: swapped for `gpu_device` around these runs (as part 25's).
  std::swap(device, gpu_device);
  std::swap(context, gpu_context);
  const std::array<std::pair<const char*, ResolveRun>, 5> wh1_runs = {{
      {"default", {}},
      {"radiance 0.37", {.radiance = 0.37f}},
      {"march 64000, radiance 1.3", {.hit = 64000.f, .radiance = 1.3f}},
      {"confidence 0.7, radiance 0.11", {.radiance = 0.11f, .confidence = 0.7f}},
      {"water, radiance 0.29", {.radiance = 0.29f, .flags = WATER}},
  }};
  size_t wh1_off = 0;
  for (const auto& [name, preset] : wh1_runs) {
    ResolveRun run = preset;
    run.width = WIDTH;
    run.height = HEIGHT;
    run.view_size = 0;
    wh1_off += judge(std::format("WH1 6B80E35B {}", name), [&] { return RunResolve(wh1_game.Get(), run); },
                     [&] { return RunResolve(wh1_ours.Get(), run); });
  }
  const std::array<std::pair<const char*, Wh2ResolveRun>, 6> wh2_runs = {{
      {"default", {}},
      {"ao 0.37", {.ao = 0.37f}},
      {"ao 0.73, hits 2, mips 100", {.hits = 2.f, .mips = 100.f, .ao = 0.73f}},
      {"ao 0.61, confidence 0.7", {.ao = 0.61f, .confidence = 0.7f}},
      {"ao 0.13, confidence 0.55", {.ao = 0.13f, .confidence = 0.55f}},
      {"water, ao 0.37", {.ao = 0.37f, .flags = WATER}},
  }};
  size_t wh2_off = 0;
  for (const auto& [name, preset] : wh2_runs) {
    Wh2ResolveRun run = preset;
    run.width = WIDTH;
    run.height = HEIGHT;
    wh2_off += judge(std::format("WH2 7E1CDD0A {}", name), [&] { return RunWh2Resolve(wh2_game.Get(), run); },
                     [&] { return RunWh2Resolve(wh2_ours.Get(), run); });
  }
  // CONTROLS: the game's own with its radiance / AO 0.01 apart; R-637's bare subtraction at AO 0.61.
  const ResolveRun wh1_low = {.width = WIDTH, .height = HEIGHT, .view_size = 0, .radiance = 0.37f};
  ResolveRun wh1_high = wh1_low;
  wh1_high.radiance = 0.38f;
  const size_t wh1_control = apart(RunResolve(wh1_game.Get(), wh1_low), RunResolve(wh1_game.Get(), wh1_high));
  const Wh2ResolveRun wh2_low = {.width = WIDTH, .height = HEIGHT, .ao = 0.37f};
  Wh2ResolveRun wh2_high = wh2_low;
  wh2_high.ao = 0.38f;
  const size_t wh2_control = apart(RunWh2Resolve(wh2_game.Get(), wh2_low), RunWh2Resolve(wh2_game.Get(), wh2_high));
  const Wh2ResolveRun bare_run = {.width = WIDTH, .height = HEIGHT, .ao = 0.61f, .confidence = 0.7f};
  const size_t bare_off = judge("CONTROL WH2 7E1CDD0A bare subtraction, ao 0.61, confidence 0.7",
                                [&] { return RunWh2Resolve(wh2_game.Get(), bare_run); },
                                [&] { return RunWh2Resolve(wh2_bare.Get(), bare_run); });
  // Part 32's strength 0 under t46 = t46 unbound, here on the GPU: ours, and (CONTROL) the bare subtraction's own.
  const Wh2ResolveRun strength_off = {.width = WIDTH, .height = HEIGHT, .ao = 0.61f, .occlusion = 0.25f,
                                      .confidence = 0.7f, .reflection_occlusion = 0.f};
  const Wh2ResolveRun unbound_run = {.width = WIDTH, .height = HEIGHT, .ao = 0.61f, .confidence = 0.7f};
  const size_t strength_off_apart = judge("WH2 7E1CDD0A strength 0 under t46 against t46 unbound",
                                          [&] { return RunWh2Resolve(wh2_ours.Get(), unbound_run); },
                                          [&] { return RunWh2Resolve(wh2_ours.Get(), strength_off); });
  const size_t bare_strength_off_apart =
      judge("CONTROL the bare subtraction's strength 0 under t46 against its t46 unbound",
            [&] { return RunWh2Resolve(wh2_bare.Get(), unbound_run); },
            [&] { return RunWh2Resolve(wh2_bare.Get(), strength_off); });
  std::swap(device, gpu_device);
  std::swap(context, gpu_context);
  CHECK(wh1_off == 0 && wh2_off == 0, "resolves on the game's bits: WH1 %zu, WH2 %zu texels off", wh1_off, wh2_off);
  CHECK(wh1_control > TEXELS / 2 && wh2_control > TEXELS / 2,
        "resolves on the game's bits: CONTROLS WH1 %zu, WH2 %zu of %zu", wh1_control, wh2_control, TEXELS);
  // R-650's rule (as fx34_'s TestWater): a CONTROL's change must stay 10 times above every variant gap seen, so a gap
  // alone cannot pass it.
  CHECK(bare_off > 0 && bare_strength_off_apart > 0 && largest_gap * 10 < std::min(bare_off, bare_strength_off_apart),
        "resolves on the game's bits: CONTROLS R-637's bare subtraction %zu texels off, its strength 0 %zu "
        "(variant gap %zu)",
        bare_off, bare_strength_off_apart, largest_gap);
  CHECK(strength_off_apart == 0, "resolves on the game's bits: WH2 strength 0 under t46 %zu texels off t46 unbound",
        strength_off_apart);
  std::printf("SSR resolves on the game's bits (%u x %u): WH1 6B80E35B %zu texels off in %zu runs, WH2 7E1CDD0A "
              "%zu in %zu runs (variant gap %zu); WH2 strength 0 under t46 %zu off t46 unbound; CONTROLS the game's "
              "with radiance / AO 0.01 apart WH1 %zu, WH2 %zu of %zu; R-637's bare subtraction %zu off the game's, its "
              "strength 0 %zu off its unbound\n",
              WIDTH, HEIGHT, wh1_off, wh1_runs.size(), wh2_off, wh2_runs.size(),
              largest_gap, strength_off_apart, wh1_control, wh2_control, TEXELS, bare_off, bare_strength_off_apart);
}

// Part 35 (R-638).
static void TestFogDofOnGameBits(const std::string& root, const std::string& wh2_dump) {
  constexpr UINT WIDTH = 3840;
  constexpr UINT HEIGHT = 2160;
  constexpr size_t VALUES = size_t{WIDTH} * HEIGHT * 4;
  constexpr size_t FLOOR = VALUES / 1000;
  constexpr int RUNS = 6;
  struct Control {
    uint32_t hash;
    const char* name;
    float wh2::ShaderInjectData::*setting;
    float value;
  };
  const std::array<Control, 6> controls = {{
      {0x341FEC53u, "fog_strength 0.5", &wh2::ShaderInjectData::fog_strength, 0.5f},
      {0x341FEC53u, "sky_smooth 2", &wh2::ShaderInjectData::sky_smooth, 2.f},
      {0x54C4DC42u, "fog_strength 0.5", &wh2::ShaderInjectData::fog_strength, 0.5f},
      {0x54C4DC42u, "sky_smooth 2", &wh2::ShaderInjectData::sky_smooth, 2.f},
      {0xC337D8E3u, "dof 0.5", &wh2::ShaderInjectData::dof, 0.5f},
      {0x91B4F89Au, "dof 0.5", &wh2::ShaderInjectData::dof, 0.5f},
  }};
  // The game's look: Fog Strength 1, Fog & Sky Smoothing off (its width 1), Depth of Field 1.
  wh2::ShaderInjectData game_look = {};
  game_look.fog_strength = 1.f;
  game_look.sky_smooth_strength = 1.f;
  game_look.dof = 1.f;
  const auto apart = [](const std::vector<Float4>& a, const std::vector<Float4>& b) {
    size_t count = 0;
    for (size_t at = 0; at < a.size(); ++at) {
      for (size_t channel = 0; channel < 4; ++channel) {
        const bool both_nan = std::isnan(a[at][channel]) && std::isnan(b[at][channel]);
        const bool same = std::bit_cast<uint32_t>(a[at][channel]) == std::bit_cast<uint32_t>(b[at][channel]);
        count += (same || both_nan) ? 0 : 1;
      }
    }
    return count;
  };
  const auto bit_equal = [&](const std::vector<Float4>& a, const std::vector<Float4>& b) { return apart(a, b) == 0; };
  // The helpers draw on `device` with `full_screen`: swapped for the GPU's around these runs (as part 34's).
  std::swap(device, gpu_device);
  std::swap(context, gpu_context);
  std::swap(full_screen, gpu_full_screen);
  const auto settings = [](const wh2::ShaderInjectData& injection) {
    std::vector<uint8_t> bytes((sizeof(injection) + 15) & ~size_t{15});
    std::memcpy(bytes.data(), &injection, sizeof(injection));
    return Constants(bytes.data(), static_cast<UINT>(bytes.size()));
  };
  const auto game_look_settings = settings(game_look);
  const auto target = Texture(WIDTH, HEIGHT, nullptr, D3D11_BIND_RENDER_TARGET);
  ComPtr<ID3D11RenderTargetView> rtv;
  device->CreateRenderTargetView(target.Get(), nullptr, rtv.GetAddressOf());
  const D3D11_SAMPLER_DESC sampler_desc = {
      .Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP,
      .AddressV = D3D11_TEXTURE_ADDRESS_WRAP, .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf());
  // A full-screen draw over the target cleared to 0.5 (a discard shows), read back.
  const auto draw = [&](ID3D11PixelShader* shader, ID3D11Buffer* injection) {
    const std::array<float, 4> clear = {0.5f, 0.5f, 0.5f, 0.5f};
    context->ClearRenderTargetView(rtv.Get(), clear.data());
    context->PSSetConstantBuffers(13, 1, &injection);
    context->PSSetShader(shader, nullptr, 0);
    context->Draw(3, 0);
    return Read(target.Get());
  };
  size_t off_total = 0;
  size_t largest_gap = 0;
  size_t smallest_control = SIZE_MAX;
  bool made = true;
  for (const uint32_t hash : {0x341FEC53u, 0x54C4DC42u, 0xC337D8E3u, 0x91B4F89Au}) {
    const auto game_code = GameBytes(wh2_dump, hash);
    const auto ours_code = Bytes(std::format("{}/build/twwarhammer2.include/embed/0x{:08X}.cso", root, hash));
    ComPtr<ID3D11PixelShader> game;
    ComPtr<ID3D11PixelShader> ours;
    ComPtr<ID3D11ShaderReflection> reflection;
    if (game_code.empty() || ours_code.empty()
        || FAILED(device->CreatePixelShader(game_code.data(), game_code.size(), nullptr, game.GetAddressOf()))
        || FAILED(device->CreatePixelShader(ours_code.data(), ours_code.size(), nullptr, ours.GetAddressOf()))
        || FAILED(D3DReflect(game_code.data(), game_code.size(), IID_ID3D11ShaderReflection,
                             reinterpret_cast<void**>(reflection.GetAddressOf())))) {
      CHECK(false, "fog / DoF on the game's bits: %08X, the game's bytes or the build's cso", hash);
      made = false;
      continue;
    }
    D3D11_SHADER_DESC desc = {};
    reflection->GetDesc(&desc);
    size_t off = 0;
    for (int run = 0; run < RUNS; ++run) {
      // Every resource the game's reflection names, random (seeded by the shader and the run): as ps_compare's.
      std::mt19937 random(hash + static_cast<uint32_t>(run));
      std::uniform_real_distribution<float> constant(0.05f, 2.f);
      std::uniform_real_distribution<float> texel(0.f, 4.f);
      for (UINT index = 0; index < desc.BoundResources; ++index) {
        D3D11_SHADER_INPUT_BIND_DESC bind = {};
        reflection->GetResourceBindingDesc(index, &bind);
        if (bind.Type == D3D_SIT_SAMPLER) {
          context->PSSetSamplers(bind.BindPoint, 1, sampler.GetAddressOf());
        } else if (bind.Type == D3D_SIT_CBUFFER) {
          std::array<float, 1024> values = {};
          for (float& value : values) value = constant(random);
          context->PSSetConstantBuffers(bind.BindPoint, 1, Constants(values.data(), sizeof(values)).GetAddressOf());
        } else if (bind.Type == D3D_SIT_TEXTURE) {
          const bool cube = bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBE;
          const UINT width = cube ? 16 : WIDTH;
          const UINT height = cube ? 16 : HEIGHT;
          std::vector<Float4> texels(static_cast<size_t>(width) * height * (cube ? 6 : 1));
          for (Float4& value : texels) {
            for (float& channel : value) channel = texel(random);
          }
          const auto texture = Texture(width, height, texels.data(), D3D11_BIND_SHADER_RESOURCE, cube ? 6 : 1,
                                       cube ? D3D11_RESOURCE_MISC_TEXTURECUBE : 0);
          D3D11_SHADER_RESOURCE_VIEW_DESC view_desc = {
              .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
              .ViewDimension = static_cast<D3D11_SRV_DIMENSION>(bind.Dimension)};
          if (cube) {
            view_desc.TextureCube = {.MostDetailedMip = 0, .MipLevels = 1};
          } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2D) {
            view_desc.Texture2D = {.MostDetailedMip = 0, .MipLevels = 1};
          }
          ComPtr<ID3D11ShaderResourceView> view;
          const HRESULT viewed = device->CreateShaderResourceView(texture.Get(), &view_desc, view.GetAddressOf());
          CHECK(SUCCEEDED(viewed), "fog / DoF on the game's bits: %08X's %s view (dimension %d)", hash, bind.Name,
                static_cast<int>(bind.Dimension));
          // The context holds a bound view until ClearState.
          context->PSSetShaderResources(bind.BindPoint, 1, view.GetAddressOf());
        }
      }
      context->VSSetShader(full_screen.Get(), nullptr, 0);
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(WIDTH), .Height = static_cast<float>(HEIGHT),
                                       .MaxDepth = 1.f};
      context->RSSetViewports(1, &viewport);
      context->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);
      const auto draw_game = [&] { return draw(game.Get(), game_look_settings.Get()); };
      const auto draw_ours = [&] { return draw(ours.Get(), game_look_settings.Get()); };
      std::vector<std::vector<Float4>> variants = {draw_game()};
      std::vector<Float4> pass = draw_ours();
      const std::string label = std::format("WH2 {:08X} run {}", hash, run);
      const size_t matched =
          tw_test::MatchVariant(apart, apart, bit_equal, draw_game, draw_ours, label, &variants, &pass, &largest_gap);
      const size_t run_off = apart(pass, variants[matched]);
      std::printf("  %s: %zu of %zu values off\n", label.c_str(), run_off, VALUES);
      off += run_off;
      if (run == 0) {
        for (const auto& control : controls) {
          if (control.hash != hash) continue;
          wh2::ShaderInjectData changed = game_look;
          changed.*control.setting = control.value;
          const size_t control_off = apart(draw(ours.Get(), settings(changed).Get()), variants[matched]);
          std::printf("  CONTROL WH2 %08X %s: %zu of %zu values off the game's\n", hash, control.name, control_off,
                      VALUES);
          smallest_control = std::min(smallest_control, control_off);
        }
      }
      context->ClearState();
      context->Flush();
    }
    off_total += off;
  }
  std::swap(device, gpu_device);
  std::swap(context, gpu_context);
  std::swap(full_screen, gpu_full_screen);
  if (!made) return;
  CHECK(off_total == 0, "fog / DoF on the game's bits: %zu values off", off_total);
  CHECK(smallest_control > FLOOR && largest_gap * 10 < FLOOR,
        "fog / DoF on the game's bits: CONTROLS at least %zu values off (floor %zu), variant gap %zu", smallest_control,
        FLOOR, largest_gap);
  std::printf("legacy fog / DoF CoC on the game's bits (%u x %u): 341FEC53, 54C4DC42, C337D8E3, 91B4F89A %zu "
              "values off in %d runs each (variant gap %zu); CONTROLS Fog Strength 0.5, Fog & Sky Smoothing 2, "
              "Depth of Field 0.5 at least %zu values off (floor %zu)\n",
              WIDTH, HEIGHT, off_total, RUNS, largest_gap, smallest_control, FLOOR);
}

// Part 40.
static void TestLowFogShadows(const std::string& root, const std::string& wh2_dump) {
  constexpr UINT WIDTH = 256;
  constexpr UINT HEIGHT = 144;
  struct Place {
    const char* name;
    float clear_distance;
    float scale;        // the pixels 0.5 to 2.1 x it from the camera
    float half_light;   // the light's share under t43 0.5
  };
  constexpr std::array<Place, 3> PLACES = {{{"50 - 206 m, clear to 0.05 m", 0.05f, 100.f, 0.5f},
                                            {"50 - 206 m, clear to 1000 m", 1000.f, 100.f, 1.f},
                                            {"500 - 2060 m, clear to 450 m", 450.f, 1000.f, 1.f}}};
  const auto target = Texture(WIDTH, HEIGHT, nullptr, D3D11_BIND_RENDER_TARGET);
  ComPtr<ID3D11RenderTargetView> rtv;
  device->CreateRenderTargetView(target.Get(), nullptr, rtv.GetAddressOf());
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_WRAP,
                                           .AddressV = D3D11_TEXTURE_ADDRESS_WRAP, .AddressW = D3D11_TEXTURE_ADDRESS_WRAP, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf());
  std::vector<uint32_t> lights((128 * 4) + 4 + (128 * 4), 0u);  // rt_local_lights.hlsli: the glow (y of the counts) 1
  lights[(128 * 4) + 1] = std::bit_cast<uint32_t>(1.f);
  const auto light_constants = Constants(lights.data(), static_cast<UINT>(lights.size() * 4));
  for (const uint32_t hash : {0x16B7CF38u, 0x4E9E0C40u}) {
    const auto game_code = GameBytes(wh2_dump, hash);
    const auto ours_code = Bytes(std::format("{}/build/twwarhammer2.include/embed/0x{:08X}.cso", root, hash));
    ComPtr<ID3D11PixelShader> game;
    ComPtr<ID3D11PixelShader> ours;
    ComPtr<ID3D11ShaderReflection> reflection;
    if (game_code.empty() || ours_code.empty()
        || FAILED(device->CreatePixelShader(game_code.data(), game_code.size(), nullptr, game.GetAddressOf()))
        || FAILED(device->CreatePixelShader(ours_code.data(), ours_code.size(), nullptr, ours.GetAddressOf()))
        || FAILED(D3DReflect(game_code.data(), game_code.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(reflection.GetAddressOf())))) {
      CHECK(false, "low fog: %08X, the game's bytes or the build's cso", hash);
      continue;
    }
    D3D11_SHADER_DESC desc = {};
    reflection->GetDesc(&desc);
    for (const auto& place : PLACES) {
      const std::vector<NamedConstant> constants = {
          {"camera_position", 0, {0.f, 0.f, -0.5f * place.scale}},
          {"inv_view_projection", 0, {place.scale, 0.f, 0.f, 0.f, 0.f, place.scale, 0.f, 0.f, 0.f, 0.f, place.scale, 0.f, 0.f, 0.f, 0.f, 1.f}},
          {"g_screen_size", 0, {WIDTH, HEIGHT, 1.f / WIDTH, 1.f / HEIGHT}},
          {"g_viewport_dimensions", 0, {WIDTH, HEIGHT, 1.f / WIDTH, 1.f / HEIGHT}},
          {"g_render_target_dimensions", 0, {WIDTH, HEIGHT, 1.f / WIDTH, 1.f / HEIGHT}},
          {"g_vpos_texel_offset", 0, {0.f}},
          {"g_spherical_harmonic_terms", 0, {4.f}},
          {"g_fog_clear_distance", 0, {place.clear_distance}},
          {"g_height_fog_clear_distance", 0, {place.clear_distance}},
          {"g_legacy_force_fog", 0, {0.f, 50.f}},  // some fog at every distance
      };
      std::mt19937 random(hash);
      std::uniform_real_distribution<float> constant(0.05f, 2.f);
      std::uniform_real_distribution<float> texel(0.f, 1.f);
      std::vector<ComPtr<ID3D11Buffer>> buffers;
      std::vector<ComPtr<ID3D11ShaderResourceView>> views;
      for (UINT index = 0; index < desc.BoundResources; ++index) {
        D3D11_SHADER_INPUT_BIND_DESC bind = {};
        reflection->GetResourceBindingDesc(index, &bind);
        if (bind.Type == D3D_SIT_SAMPLER) {
          context->PSSetSamplers(bind.BindPoint, 1, sampler.GetAddressOf());
        } else if (bind.Type == D3D_SIT_CBUFFER) {
          std::array<float, 1024> values = {};
          for (float& value : values) value = constant(random);
          for (const auto& named : constants) {
            D3D11_SHADER_VARIABLE_DESC variable = {};
            if (FAILED(reflection->GetConstantBufferByName(bind.Name)->GetVariableByName(named.name)->GetDesc(&variable))) continue;
            std::ranges::copy(named.values, values.begin() + static_cast<ptrdiff_t>(variable.StartOffset / 4));
          }
          buffers.push_back(Constants(values.data(), sizeof(values)));
          context->PSSetConstantBuffers(bind.BindPoint, 1, buffers.back().GetAddressOf());
        } else if (bind.Type == D3D_SIT_TEXTURE && bind.Dimension == D3D_SRV_DIMENSION_TEXTURE3D) {
          std::vector<Float4> texels(16 * 16 * 16);
          for (Float4& value : texels) value.fill(texel(random));
          const D3D11_TEXTURE3D_DESC volume_desc = {.Width = 16, .Height = 16, .Depth = 16, .MipLevels = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                                    .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
          const D3D11_SUBRESOURCE_DATA volume_data = {.pSysMem = texels.data(), .SysMemPitch = 16 * 16, .SysMemSlicePitch = 16 * 16 * 16};
          ComPtr<ID3D11Texture3D> volume;
          device->CreateTexture3D(&volume_desc, &volume_data, volume.GetAddressOf());
          views.emplace_back();
          device->CreateShaderResourceView(volume.Get(), nullptr, views.back().GetAddressOf());
          context->PSSetShaderResources(bind.BindPoint, 1, views.back().GetAddressOf());
        } else if (bind.Type == D3D_SIT_TEXTURE) {
          std::vector<Float4> texels(static_cast<size_t>(WIDTH) * HEIGHT);
          for (Float4& value : texels) value.fill(texel(random));
          views.push_back(View(WIDTH, HEIGHT, texels));
          context->PSSetShaderResources(bind.BindPoint, 1, views.back().GetAddressOf());
        }
      }
      context->VSSetShader(full_screen.Get(), nullptr, 0);
      context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
      const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(WIDTH), .Height = static_cast<float>(HEIGHT), .MaxDepth = 1.f};
      context->RSSetViewports(1, &viewport);
      context->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);
      context->PSSetConstantBuffers(9, 1, light_constants.GetAddressOf());
      // `sun` at t43 and `torches` at t44 (< 0: unbound), Fog Strength 1 + `above_one`.
      const auto draw = [&](ID3D11PixelShader* shader, float sun, float torches, float above_one) {
        const auto rays = [](float value) {
          return (value < 0.f) ? ComPtr<ID3D11ShaderResourceView>()
                               : View(WIDTH / 4, HEIGHT / 4, std::vector<Float4>(static_cast<size_t>(WIDTH / 4) * (HEIGHT / 4), Float4{value, value, value, value}));
        };
        const std::array<ComPtr<ID3D11ShaderResourceView>, 2> traced = {rays(sun), rays(torches)};
        context->PSSetShaderResources(43, 1, traced[0].GetAddressOf());
        context->PSSetShaderResources(44, 1, traced[1].GetAddressOf());
        const Float4 strength = {above_one, 0.f, 0.f, 0.f};
        context->PSSetConstantBuffers(8, 1, Constants(strength.data(), sizeof(strength)).GetAddressOf());
        context->PSSetShader(shader, nullptr, 0);
        context->Draw(3, 0);
        return Read(target.Get());
      };
      const auto theirs = draw(game.Get(), -1.f, -1.f, 0.f);
      const auto unbound = draw(ours.Get(), -1.f, -1.f, 0.f);
      const auto lit = draw(ours.Get(), 1.f, -1.f, 0.f);
      const auto half = draw(ours.Get(), 0.5f, -1.f, 0.f);
      const auto twice = draw(ours.Get(), -1.f, -1.f, 1.f);
      const auto torch = draw(ours.Get(), 1.f, 0.25f, 0.f);
      const auto torch_twice = draw(ours.Get(), 1.f, 0.5f, 0.f);
      const auto theirs_half = draw(game.Get(), 0.5f, -1.f, 0.f);
      context->ClearState();
      size_t bright = 0;
      size_t control = 0;
      float off = 0.f;
      float half_off = 0.f;
      float twice_off = 0.f;
      size_t lit_differs = 0;
      size_t torch_misses = 0;
      for (size_t pixel = 0; pixel < theirs.size(); ++pixel) {
        for (size_t channel = 0; channel < 3; ++channel) {
          const float value = theirs[pixel][channel];
          lit_differs += (std::bit_cast<uint32_t>(lit[pixel][channel]) == std::bit_cast<uint32_t>(unbound[pixel][channel])) ? 0 : 1;
          if (!(value > 1e-6f)) continue;
          ++bright;
          off = std::max(off, std::fabs(unbound[pixel][channel] - value) / value);
          half_off = std::max(half_off, std::fabs(half[pixel][channel] - (place.half_light * unbound[pixel][channel])) / value);
          twice_off = std::max(twice_off, std::fabs(twice[pixel][channel] - (2.f * unbound[pixel][channel])) / value);
          control += (theirs_half[pixel][channel] == value) ? 1 : 0;
          const float added = torch[pixel][channel] - lit[pixel][channel];
          torch_misses += (added > 0.f && std::fabs(torch_twice[pixel][channel] - lit[pixel][channel] - (2.f * added)) <= 1e-4f * torch_twice[pixel][channel]) ? 0 : 1;
        }
      }
      CHECK(bright > static_cast<size_t>(WIDTH) * HEIGHT && off <= 1e-4f && lit_differs == 0 && half_off <= 1e-4f && twice_off <= 1e-4f && torch_misses == 0 && control == bright,
            "low fog %08X, %s: %zu values with light, unbound off by %.3g, t43 1 differs in %zu, t43 0.5 off by %.3g, Fog Strength 2 off by %.3g, %zu torch misses, CONTROL %zu", hash,
            place.name, bright, off, lit_differs, half_off, twice_off, torch_misses, control);
      std::printf("low fog %08X, %s: %zu values with light; t43 unbound off the game's by %.3g, t43 1 differs from it in %zu; t43 0.5 off x%.1f by %.3g; Fog Strength 2 "
                  "off x2 by %.3g; t44's light %zu misses; CONTROL the game's under t43 0.5 unchanged in %zu\n",
                  hash, place.name, bright, off, lit_differs, place.half_light, half_off, twice_off, torch_misses, control);
    }
  }
}

// A light shader's bytes over a view of 4 x 4 pixels in the corner of `size` x `size` targets, cb12's shares `share` (0:
// unbound), its view's uv moved by `nudge`, its constants by name from the game's bytes (`game`; also from `inputs`) and its inputs by their
// semantics (`inputs`), the game's torch shadow map and the rays' mask as `shadows` says (by default the map open, nothing at t42 / b9).
using LightInputs = std::vector<std::pair<std::string, Float4>>;
struct LightShadows {
  float map = FLT_MAX;                                             // the game's torch shadow map's depth everywhere
  D3D11_COMPARISON_FUNC comparison = D3D11_COMPARISON_ALWAYS;      // its comparison sampler's
  float soft_edges = 0.f;                                          // g_shadow_soft_edges
  bool traced = false;                                             // t42 `word` everywhere, b9 one light at `light`
  uint32_t word = 0;
  Float4 light = {};
};
static std::vector<Float4> DrawLightView(std::span<const uint8_t> code, std::span<const uint8_t> game, const LightInputs& inputs, uint32_t seed, UINT size,
                                         float share, float gamma, const std::array<float, 2>& nudge = {}, const LightShadows& shadows = {}) {
  constexpr UINT VIEW = 4;
  ComPtr<ID3D11PixelShader> shader;
  ComPtr<ID3D11ShaderReflection> reflection;
  if (code.empty() || game.empty() || FAILED(device->CreatePixelShader(code.data(), code.size(), nullptr, shader.GetAddressOf()))
      || FAILED(D3DReflect(game.data(), game.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(reflection.GetAddressOf())))) {
    return {};
  }
  D3D11_SHADER_DESC desc = {};
  reflection->GetDesc(&desc);
  // The vertex shader's outputs in the pixel shader's own order.
  std::string outputs = "cbuffer inputs : register(b0) { float4 g_inputs[16]; };\nvoid main(uint id : SV_VertexID";
  std::string body = " const float2 corner = float2((id << 1) & 2, id & 2); position = float4(corner * float2(2, -2) + float2(-1, 1), 0, 1);";
  std::array<Float4, 16> values = {};
  for (UINT index = 0; index < desc.InputParameters && index < values.size(); ++index) {
    D3D11_SIGNATURE_PARAMETER_DESC input = {};
    reflection->GetInputParameterDesc(index, &input);
    if (input.SystemValueType == D3D_NAME_POSITION) {
      outputs += ", out float4 position : SV_Position";
      continue;
    }
    const std::string semantic = input.SemanticName + std::to_string(input.SemanticIndex);
    const auto value = std::ranges::find(inputs, semantic, &std::pair<std::string, Float4>::first);
    if (value != inputs.end()) values[index] = value->second;
    outputs += ", out float4 v" + std::to_string(index) + " : " + semantic;
    body += " v" + std::to_string(index) + " = g_inputs[" + std::to_string(index) + "];";
  }
  static std::map<std::string, ComPtr<ID3DBlob>> vertex_codes;
  auto& vertex_code = vertex_codes[outputs + body];
  if (!vertex_code) {
    vertex_code = CompileText(outputs + ") {" + body + " }", "light view vertex", "main", "vs_5_0");
  }
  ComPtr<ID3D11VertexShader> vertex_shader;
  device->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, vertex_shader.GetAddressOf());

  const auto next = [&seed] {
    seed = seed * 1664525u + 1013904223u;
    return static_cast<float>(seed >> 8) / 16777216.f;
  };
  std::array<std::vector<Float4>, 4> gbuffer;
  for (auto& channel : gbuffer) channel.assign(static_cast<size_t>(size) * size, Float4{0.9f, 0.1f, 0.7f, 0.f});  // outside the view
  for (UINT pixel = 0; pixel < VIEW * VIEW; ++pixel) {
    const size_t at = (static_cast<size_t>(pixel / VIEW) * size) + (pixel % VIEW);
    gbuffer[0][at] = {next(), next(), 0.2f + (next() * 0.6f), 0.f};
    gbuffer[1][at] = {next(), next(), next(), 0.f};
    gbuffer[2][at] = {next() * 0.2f, next() * 0.2f, next() * 0.2f, static_cast<float>(pixel % 4) / 255.f};
    gbuffer[3][at] = {0.2f + (next() * 0.6f), 0.f, 0.f, 0.f};
  }
  const auto pixels = static_cast<float>(size);
  const std::vector<NamedConstant> constants = {
      {"camera_position", 0, {0.f, 0.f, -3.f}},
      {"inv_view_projection", 0, {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f}},
      {"g_screen_size", 0, {pixels, pixels, 1.f / pixels, 1.f / pixels}},
      {"camera_near_far", 0, {0.5f, 5000.f}},  // the spot lights' shaft ends at the far plane: at 0 it is black everywhere
      {"g_viewport_offset_scale", 0, {nudge[0], nudge[1], 1.f, 1.f}},
      {"g_gamma_output", 0, {gamma}},
      {"g_inv_gamma_output", 0, {1.f / gamma}},
      {"g_hdr_on", 0, {1.f}},
      {"time_in_sec", 0, {3.f}},
      {"g_shadow_buffer_size", 0, {1024.f, 1024.f, 1.f / 1024.f, 1.f / 1024.f}},
      {"g_shadow_soft_edges", 0, {shadows.soft_edges}},
      {"g_light_proj_zw", 0, {1.f, -0.1f}},
      {"g_light_width", 0, {0.02f}},
      {"g_point_light_shadow_map_sample_bias", 0, {0.99f}},
  };
  std::vector<ComPtr<ID3D11Buffer>> buffers;
  std::vector<ComPtr<ID3D11SamplerState>> samplers;
  std::vector<ComPtr<ID3D11ShaderResourceView>> views;
  for (UINT index = 0; index < desc.BoundResources; ++index) {
    D3D11_SHADER_INPUT_BIND_DESC bind = {};
    reflection->GetResourceBindingDesc(index, &bind);
    const std::string name = bind.Name;
    if (bind.Type == D3D_SIT_CBUFFER) {
      auto* buffer = reflection->GetConstantBufferByName(bind.Name);
      D3D11_SHADER_BUFFER_DESC buffer_desc = {};
      buffer->GetDesc(&buffer_desc);
      std::vector<float> data(((buffer_desc.Size + 15) & ~15u) / 4, 0.f);
      for (UINT variable = 0; variable < buffer_desc.Variables; ++variable) {
        D3D11_SHADER_VARIABLE_DESC variable_desc = {};
        buffer->GetVariableByIndex(variable)->GetDesc(&variable_desc);
        for (const auto& constant : constants) {
          if (std::strcmp(constant.name, variable_desc.Name) != 0) continue;
          std::ranges::copy(constant.values, data.begin() + static_cast<ptrdiff_t>(variable_desc.StartOffset / 4));
        }
        const auto given = std::ranges::find(inputs, std::string(variable_desc.Name), &std::pair<std::string, Float4>::first);
        if (given != inputs.end()) {
          std::copy_n(given->second.begin(), std::min<UINT>(variable_desc.Size / 4, 4), data.begin() + static_cast<ptrdiff_t>(variable_desc.StartOffset / 4));
        }
      }
      buffers.push_back(Constants(data.data(), static_cast<UINT>(data.size() * 4)));
      context->PSSetConstantBuffers(bind.BindPoint, 1, buffers.back().GetAddressOf());
    } else if (bind.Type == D3D_SIT_SAMPLER && name.starts_with("s_point_light_shadow_map")) {
      const bool compares = (bind.uFlags & D3D_SIF_COMPARISON_SAMPLER) != 0;
      const D3D11_SAMPLER_DESC sampler_desc = {.Filter = compares ? D3D11_FILTER_COMPARISON_MIN_MAG_MIP_POINT : D3D11_FILTER_MIN_MAG_MIP_POINT,
                                               .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                               .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP,
                                               .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP,
                                               .ComparisonFunc = compares ? shadows.comparison : D3D11_COMPARISON_NEVER,
                                               .MaxLOD = D3D11_FLOAT32_MAX};
      device->CreateSamplerState(&sampler_desc, samplers.emplace_back().GetAddressOf());
      context->PSSetSamplers(bind.BindPoint, 1, samplers.back().GetAddressOf());
    } else if (bind.Type == D3D_SIT_TEXTURE) {
      if (name == "t_point_light_shadow_map") {
        const D3D11_TEXTURE2D_DESC map_desc = {.Width = 1, .Height = 1, .MipLevels = 1, .ArraySize = 6, .Format = DXGI_FORMAT_R32_FLOAT, .SampleDesc = {.Count = 1},
                                               .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
        std::array<D3D11_SUBRESOURCE_DATA, 6> faces = {};
        faces.fill({.pSysMem = &shadows.map, .SysMemPitch = 4});
        ComPtr<ID3D11Texture2D> map;
        device->CreateTexture2D(&map_desc, faces.data(), map.GetAddressOf());
        device->CreateShaderResourceView(map.Get(), nullptr, views.emplace_back().GetAddressOf());
      } else if (name.starts_with("gbuffer_channel_")) {
        views.push_back(View(size, size, gbuffer[name[16] - '1']));
      } else {
        std::vector<Float4> texels;  // the spot lights' gobo and light shaft noise
        for (int texel = 0; texel < 16; ++texel) texels.push_back({0.4f + (0.03f * static_cast<float>(texel)), 0.9f - (0.02f * static_cast<float>(texel)), 0.5f, 1.f});
        views.push_back(View(4, 4, texels));
      }
      context->PSSetShaderResources(bind.BindPoint, 1, views.back().GetAddressOf());
    }
  }
  if (share > 0.f) {
    const std::array<float, 4> shares = {share, share, share, share};
    buffers.push_back(Constants(shares.data(), sizeof(shares)));
    context->PSSetConstantBuffers(12, 1, buffers.back().GetAddressOf());
  }
  if (shadows.traced) {
    // rt_local_lights.hlsli: b9 128 positions, the count, 128 colours; t42 a word a pixel.
    std::array<Float4, 257> lights = {};
    lights[0] = shadows.light;
    lights[128][0] = std::bit_cast<float>(1u);
    buffers.push_back(Constants(lights.data(), sizeof(lights)));
    context->PSSetConstantBuffers(9, 1, buffers.back().GetAddressOf());
    const std::vector<uint32_t> words(static_cast<size_t>(size) * size, shadows.word);
    const D3D11_TEXTURE2D_DESC mask_desc = {.Width = size, .Height = size, .MipLevels = 1, .ArraySize = 1, .Format = DXGI_FORMAT_R32_UINT, .SampleDesc = {.Count = 1},
                                            .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
    const D3D11_SUBRESOURCE_DATA mask_data = {.pSysMem = words.data(), .SysMemPitch = size * 4};
    ComPtr<ID3D11Texture2D> mask;
    device->CreateTexture2D(&mask_desc, &mask_data, mask.GetAddressOf());
    device->CreateShaderResourceView(mask.Get(), nullptr, views.emplace_back().GetAddressOf());
    context->PSSetShaderResources(42, 1, views.back().GetAddressOf());
  }
  const auto input_constants = Constants(values.data(), sizeof(values));
  const auto target = Texture(size, size, nullptr, D3D11_BIND_RENDER_TARGET);
  ComPtr<ID3D11RenderTargetView> rtv;
  device->CreateRenderTargetView(target.Get(), nullptr, rtv.GetAddressOf());
  context->VSSetShader(vertex_shader.Get(), nullptr, 0);
  context->VSSetConstantBuffers(0, 1, input_constants.GetAddressOf());
  context->PSSetShader(shader.Get(), nullptr, 0);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  const D3D11_VIEWPORT viewport = {.Width = static_cast<float>(VIEW), .Height = static_cast<float>(VIEW), .MaxDepth = 1.f};
  context->RSSetViewports(1, &viewport);
  context->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr);
  context->Draw(3, 0);
  context->ClearState();
  const auto whole = Read(target.Get());
  std::vector<Float4> view;
  for (UINT pixel = 0; pixel < VIEW * VIEW && !whole.empty(); ++pixel) view.push_back(whole[(static_cast<size_t>(pixel / VIEW) * size) + (pixel % VIEW)]);
  return view;
}

// Parts 36's and 41's light of run `run` (its colour x `brightness`), as the vertex shaders hand it over and as Rome II's point_light_PS holds it.
static LightInputs LightRunInputs(uint32_t run, bool spot, float brightness = 1.f) {
  const float turn = static_cast<float>(run) * 0.8f;
  const Float4 place = {std::sin(turn), std::cos(turn), -0.5f - (0.25f * static_cast<float>(run % 3)), 2.f + (0.5f * static_cast<float>(run))};
  const Float4 colour = {15000.f * brightness, 5764.7f * brightness, 1529.4f * brightness, 1.f};
  if (!spot) {
    return {{"POSITION1", colour}, {"POSITION2", place}, {"g_light_position", place}, {"g_light_colour", colour}, {"g_light_radius", {place[3]}}};
  }
  // Its way (TEXCOORD3) from its place to the middle of the pixels' world; the other shafts' runs without one.
  const std::array<float, 3> way = {-place[0], -place[1], 0.5f - place[2]};
  const float length = std::sqrt((way[0] * way[0]) + (way[1] * way[1]) + (way[2] * way[2]));
  return {{"TEXCOORD1", {place[0], place[1], place[2], 1.f}},
          {"TEXCOORD2", {0.1f, 0.2f, 0.3f, 0.9273618f}},
          {"TEXCOORD3", {way[0] / length, way[1] / length, way[2] / length, 0.f}},
          {"TEXCOORD4", {place[3] + 1.f, 1.5f, 0.95f, 0.3f}},
          {"TEXCOORD5", {colour[0], colour[1], colour[2], 1.2f}},
          {"TEXCOORD6", {0.5f, 0.5f, static_cast<float>(run % 2), 0.5f}}};
}

// Part 36.
static void TestLightRenderShare(const std::string& root, const std::string& dump, const std::string& wh2_dump) {
  struct Light {
    uint32_t hash;
    bool warhammer_2;
    bool spot;
  };
  constexpr std::array<Light, 16> LIGHTS = {{{0xD0C67938, false, false}, {0x5D1695BC, false, false}, {0xD96A8DC3, true, false}, {0x9DD90B27, true, false},
                                             {0xF550D451, true, true}, {0x0764179D, true, true}, {0x5B4DA225, false, false}, {0x2BD69947, false, false},
                                             {0x1A9C88C2, false, true}, {0xEA9E3CF4, false, true}, {0x3B0C50E5, false, true}, {0xD852EC35, false, true},
                                             {0x6DA25AC3, true, false}, {0x28199759, true, false}, {0x50DB7F72, true, true}, {0x7C5BE9F7, true, true}}};
  for (size_t index = 0; index < LIGHTS.size() * 2; ++index) {
    const auto& light = LIGHTS[index % LIGHTS.size()];
    const float gamma = (index < LIGHTS.size()) ? 1.f : 2.2f;
    char name[16];
    std::snprintf(name, sizeof(name), "%08X", light.hash);
    const auto game = GameBytes(light.warhammer_2 ? wh2_dump : dump, light.hash);
    const auto ours = Bytes(root + "/build/" + (light.warhammer_2 ? "twwarhammer2" : "twwarhammer") + ".include/embed/0x" + name + ".cso");
    int values = 0;
    int lit = 0;
    int game_misses = 0;
    int half_differ = 0;
    // 67 %: the values not our own 100% to the bit with the last column's and row's uv x, y steps of 2^-24 off (at (x + 1) * 3 + y + 1).
    std::array<int, 9> third_misses = {};
    int control = 0;
    float largest = 0.f;
    for (uint32_t run = 0; run < 8; ++run) {
      const auto inputs = LightRunInputs(run, light.spot);
      const auto expected = DrawLightView(game, game, inputs, run, 4, 0.f, gamma);
      const auto full = DrawLightView(ours, game, inputs, run, 4, 0.f, gamma);
      const auto half = DrawLightView(ours, game, inputs, run, 8, 0.5f, gamma);
      const auto third = DrawLightView(ours, game, inputs, run, 6, 2.f / 3.f, gamma);
      const auto unbound = DrawLightView(ours, game, inputs, run, 8, 0.f, gamma);
      const bool drawn = expected.size() == 16 && full.size() == 16 && half.size() == 16 && third.size() == 16 && unbound.size() == 16;
      CHECK(drawn, "render share %s: the draws", name);
      if (!drawn) return;
      // Only 3.5 / 6 over 2 / 3 rounds (1.5 / 6 and the others are exact): the last column's and row's uv, one step of 2^-24 off at most.
      for (int step = 0; step < 9; ++step) {
        const std::array<float, 2> nudge = {static_cast<float>((step / 3) - 1) * 0x1p-24f, static_cast<float>((step % 3) - 1) * 0x1p-24f};
        const std::array<std::vector<Float4>, 4> pictures = {full, DrawLightView(ours, game, inputs, run, 4, 0.f, gamma, {nudge[0], 0.f}),
                                                             DrawLightView(ours, game, inputs, run, 4, 0.f, gamma, {0.f, nudge[1]}),
                                                             DrawLightView(ours, game, inputs, run, 4, 0.f, gamma, nudge)};
        for (size_t pixel = 0; pixel < 16; ++pixel) {
          const auto& picture = pictures[((pixel % 4) == 3 ? 1u : 0u) + ((pixel / 4) == 3 ? 2u : 0u)];
          for (size_t channel = 0; channel < 4; ++channel) {
            third_misses[static_cast<size_t>(step)] += (std::memcmp(&third[pixel][channel], &picture[pixel][channel], 4) == 0) ? 0 : 1;
          }
        }
      }
      for (size_t pixel = 0; pixel < 16; ++pixel) {
        for (size_t channel = 0; channel < 3; ++channel) {
          ++values;
          const float want = expected[pixel][channel];
          lit += (want > 0.f) ? 1 : 0;
          const bool right = std::isfinite(want) && Near(full[pixel][channel], want, 1e-4f);
          game_misses += right ? 0 : 1;
          if (want != 0.f) largest = std::max(largest, std::fabs((full[pixel][channel] / want) - 1.f));
          half_differ += (std::memcmp(&half[pixel][channel], &full[pixel][channel], 4) == 0) ? 0 : 1;
          control += Near(unbound[pixel][channel], full[pixel][channel], 1e-2f) ? 0 : 1;
        }
      }
    }
    const auto third_least = std::ranges::min_element(third_misses);
    const auto step = static_cast<int>(third_least - third_misses.begin());
    CHECK(lit > values / 4 && game_misses == 0 && half_differ == 0 && *third_least == 0, "render share %s gamma %.1f: of %d values %d lit, %d off the game's, 50%% %d, 67%% %d",
          name, gamma, values, lit, game_misses, half_differ, *third_least);
    CHECK(control > lit / 2, "render share %s CONTROL: without its share %d of %d lit values differ", name, control, lit);
    std::printf("render share: %s gamma %.1f, %d values (%d lit): 100%% off the game's %d (largest %.3g); 50%% not our 100%% to the bit %d; 67%% not to the bit with the "
                "last column's / row's uv %+d / %+d steps of 2^-24: %d (0 / 0 steps: %d); CONTROL 50%% without its share: %d differ\n",
                name, gamma, values, lit, game_misses, largest, half_differ, (step / 3) - 1, (step % 3) - 1, *third_least, third_misses[4], control);
  }
}

// Part 41.
// `text` between `from` and `to`, from `at` on; `at` past it, npos (and "") when there is no more.
static std::string NextBetween(const std::string& text, const std::string& from, const std::string& to, size_t* at) {
  const size_t start = text.find(from, *at);
  const size_t end = (start == std::string::npos) ? start : text.find(to, start + from.size());
  *at = end;
  return (end == std::string::npos) ? std::string() : text.substr(start + from.size(), end - start - from.size());
}

static std::vector<uint32_t> HashesIn(const std::string& text) {
  std::vector<uint32_t> hashes;
  for (size_t at = text.find("0x"); at != std::string::npos; at = text.find("0x", at + 2)) {
    hashes.push_back(static_cast<uint32_t>(std::stoul(text.substr(at + 2, 8), nullptr, 16)));
  }
  return hashes;
}

// The number after the first `name` in `text`.
static uint32_t NumberAfter(const std::string& text, const std::string& name) {
  const size_t at = text.find(name);
  return (at == std::string::npos) ? UINT_MAX : static_cast<uint32_t>(std::stoul(text.substr(at + name.size())));
}

static void TestLightBuilds(const std::string& root, const std::string& game_name, const std::string& dump, size_t build_count, size_t mapped_count,
                            size_t linear_count, size_t spot_count) {
  const char* other_root = std::getenv("WARHAMMER_SHADERS_LIGHT_ROOT");
  const std::string tree = (other_root != nullptr) ? std::string(other_root) : root;
  const std::string source = ReadText(tree + "/src/games/" + game_name + "/addon.cpp");
  const bool rome = game_name == "twrome2";
  struct Build {
    uint32_t game;
    uint32_t ours;  // the build whose shader of ours draws it
    bool mapped;
    bool spot;
  };
  std::vector<Build> builds;
  std::vector<uint32_t> linear;
  if (rome) {
    size_t at = 0;
    const auto games = HashesIn(NextBetween(source, "> POINT_LIGHT_SHADERS = {", "};", &at));
    linear = HashesIn(NextBetween(source, "> LINEAR_FALLOFF_LIGHT_SHADERS = {", "};", &at));
    const auto ours = HashesIn(NextBetween(source, "> RAY_TRACED_LIGHT_SHADERS = {", "};", &at));
    CHECK(games.size() == ours.size(), "%s: %zu light builds, %zu shaders of ours", game_name.c_str(), games.size(), ours.size());
    if (games.size() != ours.size()) return;
    for (size_t index = 0; index < games.size(); ++index) {
      builds.push_back({.game = games[index], .ours = ours[index], .mapped = index >= games.size() - mapped_count, .spot = false});
    }
  } else {
    size_t at = 0;
    linear = HashesIn(NextBetween(source, "InstallLinearFalloff(", ");", &at));
    at = 0;
    for (auto call = NextBetween(source, "InstallLightRays<", ");", &at); at != std::string::npos; call = NextBetween(source, "InstallLightRays<", ");", &at)) {
      size_t using_at = 0;
      const auto ours = HashesIn(NextBetween(source, "using " + call.substr(0, call.find('>')) + " = RaysShader<", ",", &using_at));
      const size_t mapped_from = call.find("}), ");
      CHECK(ours.size() == 1 && mapped_from != std::string::npos, "%s: the light shaders' call %s", game_name.c_str(), call.c_str());
      if (ours.size() != 1 || mapped_from == std::string::npos) return;
      const bool spot = call.find("&SPOT_LIGHTS") != std::string::npos;
      for (const uint32_t hash : HashesIn(call.substr(0, mapped_from))) builds.push_back({.game = hash, .ours = ours[0], .mapped = false, .spot = spot});
      for (const uint32_t hash : HashesIn(call.substr(mapped_from))) builds.push_back({.game = hash, .ours = ours[0], .mapped = true, .spot = spot});
    }
  }
  std::set<uint32_t> different;
  for (const auto& build : builds) different.insert(build.game);
  CHECK(builds.size() == build_count && different.size() == build_count && std::ranges::count(builds, true, &Build::mapped) == static_cast<ptrdiff_t>(mapped_count)
            && linear.size() == linear_count && std::ranges::count(builds, true, &Build::spot) == static_cast<ptrdiff_t>(spot_count),
        "%s: %zu light builds (%zu different), %zu with linear falloff", game_name.c_str(), builds.size(), different.size(), linear.size());

  // The falloff is read from values between 1e-5 and 0.99: a dim light for Rome II (its low-detail builds end at 1) and Warhammer; the whole
  // one for Warhammer II, whose lights give the surface 7.6e-5 of their colour (Warhammer's 3.2e-3): at most 0.85 in these runs.
  const float falloff_light = (game_name == "twwarhammer2") ? 1.f : 4e-5f;
  size_t values = 0;
  size_t values_lit = 0;
  size_t values_judged = 0;  // of the falloff
  float largest_twin = 0.f;
  float largest_ours = 0.f;
  size_t good = 0;
  for (const auto& build : builds) {
    char name[16];
    std::snprintf(name, sizeof(name), "%08X", build.ours);
    const auto game = GameBytes(dump, build.game);
    const auto twin = GameBytes(dump, build.ours);
    const auto ours = Bytes(tree + "/build/" + game_name + ".include/embed/0x" + name + ".cso");
    int lit = 0;
    int twin_misses = 0;
    int our_misses = 0;
    int blocked = 0;
    int unmoved = 0;
    int dark_misses = 0;
    int bright_misses = 0;
    int far_misses = 0;
    int linear_votes = 0;
    int squared_votes = 0;
    int no_votes = 0;
    int build_values = 0;
    for (uint32_t run = 0; run < 8; ++run) {
      // Half the runs dim: Rome II's low-detail builds end at 1.
      const float brightness = (run < 4) ? 1.f : 4e-5f;
      auto inputs = LightRunInputs(run, build.spot, brightness);
      const auto place = std::ranges::find(inputs, std::string(build.spot ? "TEXCOORD1" : "POSITION2"), &std::pair<std::string, Float4>::first)->second;
      const float soft_edges = static_cast<float>(run % 2);
      const auto open = DrawLightView(game, game, inputs, run, 4, 0.f, 1.f, {}, {.soft_edges = soft_edges});
      const auto closed = DrawLightView(game, game, inputs, run, 4, 0.f, 1.f, {}, {.map = 0.f, .comparison = D3D11_COMPARISON_NEVER, .soft_edges = soft_edges});
      const auto plain = DrawLightView(twin, twin, inputs, run, 4, 0.f, 1.f);
      const auto drawn = DrawLightView(ours, game, inputs, run, 4, 0.f, 1.f);
      const auto dark = DrawLightView(ours, game, inputs, run, 4, 0.f, 1.f, {}, {.traced = true, .word = 0u, .light = place});
      const auto bright = DrawLightView(ours, game, inputs, run, 4, 0.f, 1.f, {}, {.traced = true, .word = UINT_MAX, .light = place});
      const auto far_light = DrawLightView(ours, game, inputs, run, 4, 0.f, 1.f, {}, {.traced = true, .word = 0u, .light = {place[0] + 0.3f, place[1], place[2], place[3]}});
      const bool all = open.size() == 16 && closed.size() == 16 && plain.size() == 16 && drawn.size() == 16 && dark.size() == 16 && bright.size() == 16 && far_light.size() == 16;
      CHECK(all, "light builds %s %08X: the draws", game_name.c_str(), build.game);
      if (!all) return;
      // The falloff by the light at three reaches: its value (or its square root) goes with 1 / reach on a straight line.
      std::array<std::vector<Float4>, 3> reaches;
      if (!build.spot) {
        inputs = LightRunInputs(run, false, falloff_light);
        for (size_t reach = 0; reach < reaches.size(); ++reach) {
          for (auto& [semantic, value] : inputs) {
            if (semantic == "POSITION2") value[3] = 4.f * static_cast<float>(1u << reach);
            if (semantic == "g_light_radius") value[0] = 4.f * static_cast<float>(1u << reach);
          }
          reaches[reach] = DrawLightView(game, game, inputs, run, 4, 0.f, 1.f, {}, {.soft_edges = soft_edges});
        }
      }
      for (size_t pixel = 0; pixel < 16; ++pixel) {
        for (size_t channel = 0; channel < 3; ++channel) {
          ++build_values;
          const float want = open[pixel][channel];
          const float plain_off = std::fabs(plain[pixel][channel] - want);
          const float our_off = std::fabs(drawn[pixel][channel] - want);
          // Rome II's decompiled copies: tools/tw/rome2/lights_r3's bar (7CB7BB8A's compiler reorders: 0.124 % off its own game bytes).
          const bool right = rome ? (our_off <= 5e-3f * std::fabs(want) || our_off <= 1e-6f) : Near(drawn[pixel][channel], want, 1e-4f);
          twin_misses += (std::isfinite(want) && Near(plain[pixel][channel], want, 1e-4f)) ? 0 : 1;
          our_misses += (std::isfinite(want) && right) ? 0 : 1;
          if (want > 0.f) {
            ++lit;
            largest_twin = std::max(largest_twin, plain_off / want);
            largest_ours = std::max(largest_ours, our_off / want);
            blocked += (closed[pixel][channel] < 0.5f * want) ? 1 : 0;
          }
          unmoved += (std::memcmp(&closed[pixel][channel], &open[pixel][channel], 4) == 0) ? 1 : 0;
          // A spot light's shaft (the odd runs) is drawn after the rays' visibility.
          const bool shaft = build.spot && run % 2 == 1;
          dark_misses += (shaft ? dark[pixel][channel] <= drawn[pixel][channel] : dark[pixel][channel] == 0.f) ? 0 : 1;
          bright_misses += (std::memcmp(&bright[pixel][channel], &drawn[pixel][channel], 4) == 0) ? 0 : 1;
          far_misses += (std::memcmp(&far_light[pixel][channel], &drawn[pixel][channel], 4) == 0) ? 0 : 1;
          if (build.spot) continue;
          const std::array<float, 3> light = {reaches[0][pixel][channel], reaches[1][pixel][channel], reaches[2][pixel][channel]};
          if (!(light[0] > 1e-5f && light[2] < 0.99f)) continue;
          const float straight = std::fabs(((light[1] - light[0]) / (2.f * (light[2] - light[1]))) - 1.f);
          const float straight_root = std::fabs(((std::sqrt(light[1]) - std::sqrt(light[0])) / (2.f * (std::sqrt(light[2]) - std::sqrt(light[1])))) - 1.f);
          if (straight < 1e-2f && straight_root > 2e-2f) ++linear_votes;
          else if (straight_root < 1e-2f && straight > 2e-2f) ++squared_votes;
          else ++no_votes;
        }
      }
    }
    const bool is_linear = std::ranges::find(linear, build.game) != linear.end();
    const int votes = is_linear ? linear_votes : squared_votes;
    const int other_votes = is_linear ? squared_votes : linear_votes;
    const bool ok = lit > build_values / 4 && twin_misses == 0 && our_misses == 0 && (build.mapped ? blocked > lit / 2 : unmoved == build_values) && dark_misses == 0
                    && bright_misses == 0 && far_misses == 0 && (build.spot || (votes > build_values / 8 && other_votes == 0 && no_votes < votes / 4));
    CHECK(ok,
          "light build %s %08X drawn by %08X (%s falloff%s): of %d values %d lit; %d off its plain build, %d off ours; the map closed: %d dark, %d unmoved; the rays: %d not "
          "dark, %d not lit, %d of another light; falloff votes %d linear, %d squared, %d neither",
          game_name.c_str(), build.game, build.ours, is_linear ? "linear" : "squared", build.mapped ? ", map" : "", build_values, lit, twin_misses, our_misses, blocked, unmoved,
          dark_misses, bright_misses, far_misses, linear_votes, squared_votes, no_votes);
    good += ok ? 1 : 0;
    values += static_cast<size_t>(build_values);
    values_lit += static_cast<size_t>(lit);
    values_judged += static_cast<size_t>(votes);
  }
  std::printf("light builds %s: %zu of %zu right, %zu values (%zu lit): off the plain build by at most %.3g, ours by %.3g; %zu values judge the falloff\n", game_name.c_str(),
              good, builds.size(), values, values_lit, largest_twin, largest_ours, values_judged);
  if (rome) return;  // its light stands in b2 (above: g_light_position, g_light_colour, g_light_radius by name)

  // Where rt_scene reads an instance's light, against what the game's vertex shader hands the pixel shader from it.
  const std::array<float, 256> no_camera = {};
  const auto camera = Constants(no_camera.data(), sizeof(no_camera));
  const std::array<ID3D11Buffer*, 1> constants = {camera.Get()};
  const bool first_game = game_name == "twwarhammer";
  for (const bool spot : {false, true}) {
    size_t at = 0;
    const auto instances = spot ? NextBetween(source, "SPOT_LIGHTS = {", "}", &at)
                                : NextBetween(ReadText(tree + "/src/games/twattila/rt_scene.hpp"), "struct LightInstances {", "bool shadows_only", &at);
    const uint32_t colour = NumberAfter(instances, "colour = ");
    const uint32_t position = NumberAfter(instances, "position = ");
    // POSITION0 the volume's corner; then the instance, packed (Warhammer's and Warhammer II's strides 32 and 76).
    const std::vector<size_t> starts = spot ? std::vector<size_t>{0, 3, 6, 10, 14, 18} : std::vector<size_t>{0, 3, 7};
    std::vector<float> vertex(spot ? 22 : 11);
    for (size_t index = 0; index < vertex.size(); ++index) vertex[index] = 1.f + (0.37f * static_cast<float>(index));
    const auto code = GameBytes(dump, spot ? (first_game ? 0xF0C3E3A1u : 0x5E0BC81Eu) : (first_game ? 0xB5B5BFA4u : 0xD2A0FF23u));
    const auto streamed = spot ? StreamOut(code, code, std::array<Streamed, 3>{{{"TEXCOORD", 1, 3}, {"TEXCOORD", 4, 1}, {"TEXCOORD", 5, 3}}}, vertex, constants)
                               : StreamOut(code, code, std::array<Streamed, 2>{{{"POSITION", 2, 4}, {"POSITION", 1, 3}}}, vertex, constants);
    const bool read = streamed.size() == 7 && colour < starts.size() && position < starts.size();
    CHECK(read, "%s %s lights: %zu streamed values, colour %u, position %u", game_name.c_str(), spot ? "spot" : "point", streamed.size(), colour, position);
    if (!read) continue;
    int misses = 0;
    for (size_t part = 0; part < 4; ++part) misses += (streamed[part] == vertex[starts[position] + part]) ? 0 : 1;
    for (size_t part = 0; part < 3; ++part) misses += (streamed[4 + part] == vertex[starts[colour] + part]) ? 0 : 1;
    CHECK(misses == 0, "%s %s lights: POSITION%u its place and reach, POSITION%u its colour: %d of 7 not the light the game draws", game_name.c_str(),
          spot ? "spot" : "point", position, colour, misses);
    std::printf("light builds %s: the %s lights' instances, place and reach POSITION%u, colour POSITION%u: %d of 7 values not the game's\n", game_name.c_str(),
                spot ? "spot" : "point", position, colour, misses);
  }
}

// Part 37.
static void TestGroundCaptures(const std::string& root, const std::string& dump, const std::string& wh2_dump) {
  struct Ground {
    uint32_t hash;
    bool warhammer_2;
    const char* capture;
  };
  constexpr std::array<Ground, 6> GROUNDS = {{{0x5696080B, false, "rt_capture_terrain_custom"},
                                              {0x2A7775B0, false, "rt_capture_terrain_custom_material"},
                                              {0x7858BE0F, false, "rt_capture_terrain_custom_sm41"},
                                              {0xBDCF1803, false, "rt_capture_terrain_custom_material_sm41"},
                                              {0xE8291DEF, true, "rt_capture_terrain_custom"},
                                              {0xE50F6CDF, true, "rt_capture_terrain_custom_material"}}};
  uint32_t state = 3701u;
  const auto unit = [&state](float low, float high) {
    state = state * 1664525u + 1013904223u;
    return low + ((high - low) * static_cast<float>(state >> 8) / 16777216.f);
  };
  std::array<float, 64 * 4> filled = {};
  filled.fill(0.3f);
  const auto other = Constants(filled.data(), sizeof(filled));
  const auto camera_at = [](float distance) {
    std::array<float, 64 * 4> camera = {};
    camera[0] = distance;
    camera[2] = distance;
    for (size_t row = 0; row < 4; ++row) camera[((9 + row) * 4) + row] = 1.f;  // view_projection: SV_Position is the world
    return Constants(camera.data(), sizeof(camera));
  };
  const auto over = camera_at(0.f);
  const auto away = camera_at(707.f);
  std::vector<Float4> heights;
  for (int texel = 0; texel < 16; ++texel) heights.push_back({unit(-1.f, 1.f), 0.f, 0.f, 0.f});
  const auto height_map = View(4, 4, heights);
  const std::array<Streamed, 1> drawn_out = {{{"SV_POSITION", 0, 4}}};
  const std::array<Streamed, 1> world_out = {{{"TEXCOORD", 0, 4}}};
  for (const auto& ground : GROUNDS) {
    const auto game = GameBytes(ground.warhammer_2 ? wh2_dump : dump, ground.hash);
    const auto ours = Bytes(root + "/build/" + (ground.warhammer_2 ? "twwarhammer2" : "twwarhammer") + ".include/embed/" + ground.capture + ".cso");
    ComPtr<ID3D11ShaderReflection> reflection;
    if (game.empty() || ours.empty() || FAILED(D3DReflect(game.data(), game.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(reflection.GetAddressOf())))) {
      CHECK(false, "ground %08X: its bytes or %s", ground.hash, ground.capture);
      continue;
    }
    // g_custom_tile_size 0: 128 of it would put the vertices ~38 m off, outside the 20 m without a push.
    D3D11_SHADER_VARIABLE_DESC tile_size = {};
    CHECK(SUCCEEDED(reflection->GetVariableByName("g_custom_tile_size")->GetDesc(&tile_size)), "ground %08X: g_custom_tile_size", ground.hash);
    auto heights_filled = filled;
    std::fill_n(heights_filled.begin() + (tile_size.StartOffset / 4), 2, 0.f);
    const auto height_constants = Constants(heights_filled.data(), sizeof(heights_filled));
    const std::array<ID3D11Buffer*, 3> near_constants = {over.Get(), height_constants.Get(), other.Get()};
    const std::array<ID3D11Buffer*, 3> far_constants = {away.Get(), height_constants.Get(), other.Get()};
    D3D11_SHADER_DESC desc = {};
    reflection->GetDesc(&desc);
    UINT floats = 0;
    for (UINT index = 0; index < desc.InputParameters; ++index) {
      D3D11_SIGNATURE_PARAMETER_DESC input = {};
      reflection->GetInputParameterDesc(index, &input);
      floats += static_cast<UINT>(std::bit_width(static_cast<UINT>(input.Mask)));
    }
    constexpr UINT VERTICES = 256;
    std::vector<float> vertices;
    for (UINT value = 0; value < VERTICES * floats; ++value) vertices.push_back(unit(-1.f, 1.f));
    const auto game_near = StreamOut(game, game, drawn_out, vertices, near_constants, height_map.Get());
    const auto game_far = StreamOut(game, game, drawn_out, vertices, far_constants, height_map.Get());
    const auto ours_near = StreamOut(game, ours, world_out, vertices, near_constants, height_map.Get());
    const auto ours_far = StreamOut(game, ours, world_out, vertices, far_constants, height_map.Get());
    const bool drawn = game_near.size() == VERTICES * 4 && game_far.size() == VERTICES * 4 && ours_near.size() == VERTICES * 4 && ours_far.size() == VERTICES * 4;
    CHECK(drawn, "ground %08X: stream out", ground.hash);
    if (!drawn) continue;
    int misses = 0;
    int above = 0;
    int below = 0;
    int control = 0;
    float largest = 0.f;
    float farthest = 0.f;  // from the near camera
    for (size_t vertex = 0; vertex < VERTICES; ++vertex) {
      const float* near_place = &game_near[vertex * 4];
      const float* far_place = &game_far[vertex * 4];
      farthest = std::max(farthest, std::hypot(near_place[0], near_place[2]));
      const std::array<float, 3> want = {near_place[0], std::min(near_place[1], far_place[1]), near_place[2]};
      for (const auto* capture : {&ours_near[vertex * 4], &ours_far[vertex * 4]}) {
        for (size_t axis = 0; axis < 3; ++axis) {
          const float miss = std::fabs(capture[axis] - want[axis]);
          largest = std::max(largest, miss);
          misses += (miss <= 1e-5f) ? 0 : 1;
        }
      }
      (near_place[1] > 0.f ? above : below) += 1;
      control += (near_place[1] > 0.f && std::fabs(far_place[1] - ours_far[(vertex * 4) + 1] - 0.09f) < 1e-4f) ? 1 : 0;
    }
    CHECK(farthest < 20.f, "ground %08X: a vertex %g m from the near camera: the game pushes it there too", ground.hash, farthest);
    CHECK(misses == 0 && above >= 8 && below >= 8 && control == above, "ground %08X: %d misses (largest %.3g), %d above / %d below height 0, CONTROL %d", ground.hash, misses,
          largest, above, below, control);
    std::printf("ground: %s against %08X: %d misses of 1536 (largest %.3g), %d vertices above height 0, %d below; CONTROL the game's far ground 9 cm over it in %d\n",
                ground.capture, ground.hash, misses, largest, above, below, control);
  }
}

// Part 38.
static void TestCutOutMasks(const std::string& games, const std::string& dump, const std::string& game_name, size_t rows) {
  const std::string text = ReadText(games + "/" + game_name + "/addon.cpp");
  const auto start = text.find("CUT_OUT_MASKS = {{");
  const std::string table = text.substr(start, text.find("}};", start) - start);
  const std::regex row(R"(\{\.pixel_shader = 0x([0-9A-F]{8})(?:, \.slot = (\d+))?)");
  constexpr float CLEAR = -12345.f;
  size_t listed = 0;
  int drawn = 0;
  int right = 0;
  int elsewhere_drawn = 0;
  for (auto found = std::sregex_iterator(table.begin(), table.end(), row); found != std::sregex_iterator(); ++found) {
    ++listed;
    const auto hash = static_cast<uint32_t>(std::stoul((*found)[1].str(), nullptr, 16));
    const int slot = (*found)[2].matched ? std::stoi((*found)[2].str()) : 0;
    const auto code = GameBytes(dump, hash);
    if (code.empty()) {
      std::printf("  %s %08X: no bytes\n", game_name.c_str(), hash);
      continue;
    }
    // Which of the 16 pixels each target 0 texel shows discarded.
    const auto cut = [&](const ForwardScene& scene) {
      const auto texels = DrawForward(code, code, scene);
      uint32_t pixels = texels.empty() ? UINT32_MAX : 0u;
      for (size_t pixel = 0; pixel < 16 && !texels.empty(); ++pixel) pixels |= (texels[pixel][0] == CLEAR && texels[pixel][3] == CLEAR) ? (1u << pixel) : 0u;
      return pixels;
    };
    uint32_t expected = 0;
    for (size_t pixel = 0; pixel < 16; ++pixel) expected |= (CUT_OUT_ALPHA[((pixel % 4) + (pixel / 4)) % 4] < 0.5f) ? (1u << pixel) : 0u;
    // The scene whose other tests (fades, dismemberment, burning) keep every pixel, every alpha 1: a solid model (TEXCOORD5's w its
    // opacity x 1000), textured, not dissolving (nor at grazing angles: 12 rows each).
    bool kept = false;
    for (const float fill : {0.5f, 1.f, 0.f, 0.25f, 2.f}) {
      for (const float input_w : {1000.f, 1.f, 0.f}) {
        if (kept) continue;
        ForwardScene scene = {.fill = fill, .input_w = input_w, .constants = {{"g_untextured", 0, {0.f}}, {"g_dissolve_enable", 0, {0.f}}, {"g_unlit", 0, {0.f}}},
                              .textures = {{"t_dissolve_map", {0.f, 0.f, 0.f, 1.f}}}, .clear = CLEAR};
        if (cut(scene) != 0) continue;
        kept = true;
        ++drawn;
        scene.cut_out_slot = slot;
        const uint32_t pattern = cut(scene);
        scene.cut_out_elsewhere = true;
        const uint32_t elsewhere = cut(scene);
        right += (pattern == expected) ? 1 : 0;
        elsewhere_drawn += (elsewhere == 0) ? 1 : 0;
        if (pattern != expected || elsewhere != 0) {
          std::printf("  %s %08X t%d (fill %g, w %g): cut %04X (its alpha below 0.5: %04X); the pattern in the other textures cuts %04X\n", game_name.c_str(), hash, slot, fill,
                      input_w, pattern, expected, elsewhere);
        }
      }
    }
    if (!kept) std::printf("  %s %08X t%d: no fill keeps every pixel\n", game_name.c_str(), hash, slot);
  }
  const int count = static_cast<int>(rows);
  CHECK(listed == rows && drawn == count && right == count && elsewhere_drawn == count, "%s cut-out masks: %zu listed, %d drawn, %d right, CONTROL %d uncut",
        game_name.c_str(), listed, drawn, right, elsewhere_drawn);
  std::printf("%s cut-out masks: %zu pixel shaders, %d drawn; discarded exactly where the row's texture at TEXCOORD1 is below 0.5 in %d; CONTROL the pattern in "
              "every other texture cuts nothing in %d\n",
              game_name.c_str(), listed, drawn, right, elsewhere_drawn);
}

// Part 39.
static void TestShadowlessSuns(const std::string& games, const std::string& dump, const std::string& game_name, size_t rows) {
  const auto same_bits = [](const std::vector<Float4>& a, const std::vector<Float4>& b) {
    return !a.empty() && a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(Float4)) == 0;
  };
  size_t listed = 0;
  int bare = 0;
  int patched = 0;
  int created = 0;
  int drawn = 0;
  int identical = 0;
  int shares = 0;
  int reflected = 0;
  int controls = 0;
  int ruled = 0;
  int darkens = 0;
  for (const auto& [hash, final_sites, shadowless, reads] : SunDraws(games, game_name)) {
    if (!shadowless) continue;
    ++listed;
    const auto code = GameBytes(dump, hash);
    bare += (!code.empty() && ambient_patch::Patch(code, false, 1).empty()) ? 1 : 0;
    // As screen_space_shadows::OnCreatePipeline; CONTROL without the row's reads: the reflected environment's level darkens with the sun.
    const auto shadow = ambient_patch::Patch(code, false, 1, false, !reads.empty(), true, 0, reads);
    if (shadow.empty()) {
      std::printf("  %s %08X: not patched\n", game_name.c_str(), hash);
      continue;
    }
    ++patched;
    bool foliage = false;
    const auto ambient = ambient_patch::PatchAmbient(shadow, &foliage, final_sites);
    const auto& ours = ambient.empty() ? shadow : ambient;
    ComPtr<ID3D11PixelShader> shader;
    created += SUCCEEDED(device->CreatePixelShader(ours.data(), ours.size(), nullptr, shader.GetAddressOf())) ? 1 : 0;
    if (Multisampled(code)) continue;
    // The game's bytes with the sun's colour `sun` and the reflected environment off or on, and ours with it at 1 under t49.
    // Warhammer II's builds multiply the sun by 7.6e-5: 20000 of its units. Their reflected environment follows the sun's level where
    // its own coverage (weight x alpha) passes the cloud's light: weight 2 (`environment` 0: no environment).
    const float light = (game_name == "twwarhammer2") ? 20000.f : 1.f;
    const auto constants = [light](float sun, float environment) {
      return std::vector<NamedConstant>{{"sun_colour", 0, {sun * light, sun * light, sun * light}}, {"g_apply_environment_specular", 0, {1.f}},
                                        {"g_hdr_on", 0, {0.f}}, {"g_use_spherical_harmonics", 0, {0.f}}, {"g_environment_weights", 0, {2.f * environment}},
                                        {"g_gamma_output", 0, {1.f}}, {"g_inv_gamma_output", 0, {1.f}}, {"camera_position", 0, {3.f, 1.f, 0.f}},
                                        {"inv_view_projection", 0, {1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f, 0.f, 0.f, 0.f, 0.f, 1.f}},
                                        {"g_screen_size", 0, {4.f, 4.f, 0.25f, 0.25f}}, {"g_viewport_dimensions", 0, {4.f, 4.f, 0.25f, 0.25f}},
                                        {"g_viewport_origin", 0, {0.f, 0.f}}, {"g_vpos_texel_offset", 0, {0.f}}};
    };
    // One plain surface facing +x, its gloss 0.6.
    const std::vector<std::pair<std::string, Float4>> surface = {{"gbuffer_channel_1_texture", {0.5f, 0.5f, 0.6f, 0.f}},
                                                                 {"gbuffer_channel_2_texture", {0.5f, 0.4f, 0.3f, 0.f}},
                                                                 {"gbuffer_channel_3_texture", {0.2f, 0.25f, 0.3f, 0.f}}};
    const auto apart = [](const std::vector<Float4>& a, const std::vector<Float4>& b) {
      float largest = 0.f;
      for (size_t pixel = 0; pixel < std::min(a.size(), b.size()); ++pixel) {
        for (size_t channel = 0; channel < 3; ++channel) largest = std::max(largest, std::fabs(a[pixel][channel] - b[pixel][channel]));
      }
      return largest;
    };
    for (const float sun : {1.f, -1.f}) {
      ForwardScene scene = {.sun = sun, .constants = constants(1.f, 0.f), .textures = surface};
      const auto lit = DrawForward(code, code, scene);
      scene.constants = constants(0.f, 0.f);
      const auto dark = DrawForward(code, code, scene);
      if (apart(lit, dark) < 1e-2f) continue;
      ++drawn;
      scene.constants = constants(1.f, 0.f);
      const bool unbound = same_bits(DrawForward(ours, code, scene), lit);
      scene.occlusion = 0.f;
      const bool open = same_bits(DrawForward(ours, code, scene), lit);
      identical += (unbound && open) ? 1 : 0;
      int misses = 0;
      float largest = 0.f;
      for (const float occlusion : {0.25f, 1.f}) {
        scene.occlusion = occlusion;
        scene.constants = constants(1.f, 0.f);
        const auto shaded = DrawForward(ours, code, scene);
        scene.occlusion = -1.f;
        scene.constants = constants(1.f - occlusion, 0.f);
        const auto expected = DrawForward(code, code, scene);
        for (size_t pixel = 0; pixel < expected.size(); ++pixel) {
          for (size_t channel = 0; channel < 3; ++channel) {
            const float miss = std::fabs(shaded[pixel][channel] - expected[pixel][channel]) / std::max(std::fabs(expected[pixel][channel]), 1e-3f);
            largest = std::max(largest, miss);
            misses += (miss > 1e-5f) ? 1 : 0;
          }
        }
      }
      shares += (misses == 0) ? 1 : 0;
      // The reflected environment under t49 = 1: as much as without a shadow.
      scene.occlusion = -1.f;
      scene.constants = constants(1.f, 1.f);
      const auto environment = DrawForward(code, code, scene);
      ComPtr<ID3D11ShaderReflection> reflection;
      D3D11_SHADER_INPUT_BIND_DESC cube = {};
      const bool reflects = SUCCEEDED(D3DReflect(code.data(), code.size(), IID_ID3D11ShaderReflection, reinterpret_cast<void**>(reflection.GetAddressOf())))
                            && SUCCEEDED(reflection->GetResourceBindingDescByName("t_environment_array", &cube));  // the low quality's has none
      controls += (apart(environment, lit) > 1e-3f) == reflects ? 1 : 0;
      scene.occlusion = 1.f;
      const auto shaded = DrawForward(ours, code, scene);
      float level = 0.f;
      for (size_t pixel = 0; pixel < environment.size(); ++pixel) {
        for (size_t channel = 0; channel < 3; ++channel) {
          const float expected = dark[pixel][channel] + environment[pixel][channel] - lit[pixel][channel];
          level = std::max(level, std::fabs(shaded[pixel][channel] - expected) / std::max(std::fabs(expected), 1e-3f));
        }
      }
      reflected += (level < 1e-4f) ? 1 : 0;
      ruled += reads.empty() ? 0 : 1;
      if (!reads.empty()) {
        const auto darkened = DrawForward(ambient_patch::Patch(code, false, 1, false, false, true), code, scene);
        darkens += (apart(darkened, shaded) > 1e-3f) == reflects ? 1 : 0;
      }
      std::printf("  %s %08X (sun %g): t49 unbound and 0 %s; t49 0.25 and 1 against the sun's colour x (1 - t49): %d misses (largest %.3g; the sun's light %.3g); the "
                  "reflected environment (%.3g) under t49 1 off by %.3g\n",
                  game_name.c_str(), hash, sun, (unbound && open) ? "bit-identical" : "DIFFER", misses, largest, apart(lit, dark), apart(environment, lit), level);
      break;
    }
  }
  const int count = static_cast<int>(rows);
  CHECK(listed == rows && bare == count && patched == count && created == count, "%s suns without a shadow: %zu listed, %d unpatched without the flag, %d patched, %d created",
        game_name.c_str(), listed, bare, patched, created);
  CHECK(drawn > 0 && identical == drawn && shares == drawn && controls == drawn, "%s suns without a shadow: %d drawn, %d bit-identical, %d x (1 - t49), CONTROL %d with a reflected environment",
        game_name.c_str(), drawn, identical, shares, controls);
  CHECK(reflected == drawn && darkens == ruled, "%s suns without a shadow: the reflected environment kept in %d of %d, CONTROL without its rule darker in %d of %d",
        game_name.c_str(), reflected, drawn, darkens, ruled);
  std::printf("%s suns without a shadow: %zu rows, CONTROL %d not patched without `shadowless`, %d with it, %d created; %d drawn: bit-identical %d, x (1 - t49) %d, the "
              "reflected environment kept %d\n",
              game_name.c_str(), listed, bare, patched, created, drawn, identical, shares, reflected);
}

// 42.
static void TestRainAndSnow(const std::string& games, const std::string& game, std::span<const uint8_t> built, UINT diffuse_slot, UINT emitter_slot,
                            UINT sampler_slot, UINT size) {
  constexpr UINT SLICES = 5;
  const auto levels = static_cast<UINT>(std::bit_width(size));
  const UINT sheet_level = levels - 3;  // 4 x 4
  constexpr std::array<std::array<uint8_t, 16>, SLICES> ALPHAS = {{
      {0, 0, 3, 3, 0, 0, 0, 3, 0, 0, 23, 52, 0, 32, 3, 13},                      // glow_cells_A, Warhammer II
      {39, 40, 40, 41, 44, 45, 45, 46, 46, 45, 45, 44, 41, 40, 40, 39},          // dust_v1_anim
      {94, 21, 3, 21, 21, 21, 3, 3, 0, 0, 0, 0, 0, 0, 0, 0},                     // wh_campaign_misc, Warhammer II
      {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 21, 48, 1, 28, 1, 8},                       // glow_cells_A, Warhammer I
      {8, 8, 28, 28, 48, 42, 55, 48, 48, 42, 35, 35, 55, 48, 21, 21},            // bubble_variants
  }};
  constexpr std::array<bool, SLICES> CASTS = {false, true, false, false, true};
  const D3D11_TEXTURE2D_DESC desc = {.Width = size, .Height = size, .MipLevels = levels, .ArraySize = SLICES, .Format = DXGI_FORMAT_R8G8B8A8_UNORM,
                                     .SampleDesc = {.Count = 1}, .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE};
  std::vector<std::vector<uint32_t>> texels;
  std::vector<D3D11_SUBRESOURCE_DATA> initial;
  for (UINT slice = 0; slice < SLICES; ++slice) {
    for (UINT level = 0; level < levels; ++level) {
      const UINT width = size >> level;
      auto& mip = texels.emplace_back(static_cast<size_t>(width) * width, 0x80FFFFFFu);
      if (level == sheet_level) {
        for (size_t index = 0; index < mip.size(); ++index) mip[index] = 0xFFFFFFu | (static_cast<uint32_t>(ALPHAS[slice][index]) << 24);
      }
      initial.push_back({.pSysMem = mip.data(), .SysMemPitch = width * 4});
    }
  }
  ComPtr<ID3D11Texture2D> texture;
  device->CreateTexture2D(&desc, initial.data(), texture.GetAddressOf());
  ComPtr<ID3D11ShaderResourceView> diffuse;
  device->CreateShaderResourceView(texture.Get(), nullptr, diffuse.GetAddressOf());
  // EMITTER_CONSTANTS_PS: 20 values; textured and lit; the slices from the last to the first.
  std::array<std::array<uint32_t, 20>, SLICES> emitters = {};
  for (UINT emitter = 0; emitter < SLICES; ++emitter) {
    emitters[emitter][0] = 0x10000u | 0x80000u;
    emitters[emitter][1] = SLICES - 1 - emitter;
  }
  const D3D11_BUFFER_DESC emitter_desc = {.ByteWidth = sizeof(emitters), .Usage = D3D11_USAGE_DEFAULT, .BindFlags = D3D11_BIND_SHADER_RESOURCE,
                                          .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = sizeof(emitters[0])};
  const D3D11_SUBRESOURCE_DATA emitter_data = {.pSysMem = emitters.data()};
  ComPtr<ID3D11Buffer> emitter_buffer;
  device->CreateBuffer(&emitter_desc, &emitter_data, emitter_buffer.GetAddressOf());
  ComPtr<ID3D11ShaderResourceView> emitter_view;
  device->CreateShaderResourceView(emitter_buffer.Get(), nullptr, emitter_view.GetAddressOf());
  const D3D11_SAMPLER_DESC sampler_desc = {.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR, .AddressU = D3D11_TEXTURE_ADDRESS_CLAMP,
                                           .AddressV = D3D11_TEXTURE_ADDRESS_CLAMP, .AddressW = D3D11_TEXTURE_ADDRESS_CLAMP, .MaxLOD = D3D11_FLOAT32_MAX};
  ComPtr<ID3D11SamplerState> sampler;
  device->CreateSamplerState(&sampler_desc, sampler.GetAddressOf());
  // The camera far away, looking along +z: w is the world's z.
  std::array<Float4, 32> camera = {};
  camera[0] = {0.f, 0.f, -10000.f, 0.f};
  camera[12] = {0.f, 0.f, 1.f, 0.f};
  camera[15] = {0.f, 0.f, 1.f, 0.f};
  camera[27] = {1920.f, 1080.f, 1.f / 1920.f, 1.f / 1080.f};
  camera[29] = {1920.f, 1080.f, 0.f, 0.f};
  camera[31] = {1920.f, 1080.f, 0.f, 0.f};
  const auto camera_buffer = Constants(camera.data(), sizeof(camera));
  // Quads of 2 x 2 m, 50 m away, 10 m apart, about 38 x 22 pixels: their samples take mips 1 and 2 of 64 texels, 5 and 6 of 1024.
  const auto vertex = CompileText(R"(
struct Corner {
  float4 position : SV_POSITION; float4 colour : COLOR; uint4 emitter : TEXCOORD0; float4 uv : TEXCOORD1; float4 size : TEXCOORD2;
  float3 uv_next : TEXCOORD3; float4 world : TEXCOORD4; float4 frame_x : TEXCOORD5; float4 frame_y : TEXCOORD6; float4 frame_z : TEXCOORD7;
  float3 corner : TEXCOORD8;
};
Corner main(float4 place : PLACE) {
  Corner corner = (Corner)0;
  corner.world = float4((10.f * place.z) + (2.f * place.x), 2.f * place.y, 50.f, 0.5f);
  corner.position = float4(corner.world.xy, 25.f, 50.f + place.w);
  corner.colour = 1.f;
  corner.emitter = uint4((uint)place.z, 0x200000u, 0u, 0u);
  corner.uv = float4(place.xy + 0.5f, 0.f, 0.f);
  corner.uv_next = float3(place.xy + 0.5f, 0.f);
  corner.corner = float3(place.xy, 0.f);
  return corner;
})",
                                  "rain_and_snow", "main", "vs_5_0");
  std::vector<float> vertices;
  for (UINT quad = 0; quad < SLICES; ++quad) {
    for (const auto& [x, y] : std::array<std::array<float, 2>, 6>{{{-0.5f, -0.5f}, {0.5f, -0.5f}, {-0.5f, 0.5f}, {-0.5f, 0.5f}, {0.5f, -0.5f}, {0.5f, 0.5f}}}) {
      vertices.insert(vertices.end(), {x, y, static_cast<float>(quad), 0.f});
    }
  }
  const std::span vertex_code(static_cast<const uint8_t*>(vertex->GetBufferPointer()), vertex->GetBufferSize());
  constexpr std::array<Streamed, 4> OUTPUTS = {{{"SV_POSITION", 0, 4}, {"COLOR", 0, 4}, {"TEXCOORD", 3, 3}, {"TEXCOORD", 0, 1}}};
  constexpr size_t RECORD = 12;
  // The quads whose record is wrong.
  const auto wrong = [&](std::span<const uint8_t> geometry) {
    context->GSSetShaderResources(diffuse_slot, 1, diffuse.GetAddressOf());
    context->GSSetShaderResources(emitter_slot, 1, emitter_view.GetAddressOf());
    context->GSSetSamplers(sampler_slot, 1, sampler.GetAddressOf());
    const std::array<ID3D11Buffer*, 1> constants = {camera_buffer.Get()};
    const auto records = StreamOut(vertex_code, vertex_code, OUTPUTS, vertices, constants, nullptr, geometry);
    int off = 0;
    for (UINT quad = 0; quad < SLICES; ++quad) {
      if (records.size() < (quad + 1) * RECORD) return static_cast<int>(SLICES) + 1;
      const float* record = &records[quad * RECORD];
      const float opacity = CASTS[SLICES - 1 - quad] ? std::pow(((128.f / 255.f) + 0.055f) / 1.055f, 2.4f) : 0.f;
      off += (std::fabs(record[0] - (10.f * static_cast<float>(quad))) < 1e-3f && std::fabs(record[1]) < 1e-3f && std::fabs(record[2] - 50.f) < 1e-3f
              && std::fabs(record[7] - opacity) < 1e-3f && std::fabs(record[8] - 2.f) < 1e-3f && std::fabs(record[9] - 2.f) < 1e-3f
              && record[11] == static_cast<float>(quad))
                 ? 0
                 : 1;
    }
    return off;
  };
  const int off = wrong(built);
  CHECK(off == 0, "%s: rain and snow, %u wide: %d of %u records wrong (was rt_particle_quads_gs.h built again?)", game.c_str(), size, off, SLICES);
  // The source as one text (its own include from the shared folder), with one planted fault.
  const std::string path = std::format("{}/{}/rt_particle_quads.gs_5_0.hlsl", games, game);
  const std::string shared = Without(ReadText(games + "/twattila/rt_particle_quads_instancing.hlsli"), "\"./rt_particle_quads.hlsli\"",
                                     "\"../twattila/rt_particle_quads.hlsli\"");
  const auto planted = [&](const std::string& from, const std::string& to) {
    const auto code = CompileText(Without(ReadText(path), "#include \"../twattila/rt_particle_quads_instancing.hlsli\"", Without(shared, from, to)), path,
                                  "main", "gs_5_0");
    return wrong({static_cast<const uint8_t*>(code->GetBufferPointer()), code->GetBufferSize()});
  };
  const int no_bar = planted("return furthest < 8.f;", "return furthest < 0.f;");
  const int other_mip = planted("firstbithigh(max(width, 4u)) - 2u", "firstbithigh(max(width, 4u)) - 1u");
  const int other_slice = planted("OnSheet(GLOW_CELLS, emitter.diffuse, level)", "OnSheet(GLOW_CELLS, particle.emitter.x, level)");
  const int fixed_mip = planted("firstbithigh(max(width, 4u)) - 2u", "4u");
  CHECK(no_bar == 3 && other_mip == 3 && other_slice == 4 && fixed_mip == (size == 64 ? 0 : 3),
        "%s: rain and snow CONTROLS, %u wide: bar 0 %d, other mip %d, other slice %d, fixed mip %d records wrong", game.c_str(), size, no_bar, other_mip, other_slice,
        fixed_mip);
  std::printf("%s: rain and snow, %u wide: %d of %u records wrong; CONTROLS: bar 0 %d, other mip %d, other slice %d, fixed mip %d\n", game.c_str(), size, off, SLICES,
              no_bar, other_mip, other_slice, fixed_mip);
}

int main(int argc, char** argv) {
  if (argc < 7) {
    std::printf("tests <repo root> <the game's shader dump folder> <Warhammer II's shader dump folder> <Pharaoh's> <Troy's> <Rome II's>\n");
    return 2;
  }
  if (FAILED(D3D11CreateDevice(tw_test::Adapter().Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, device.GetAddressOf(), nullptr,
                               context.GetAddressOf()))) {
    return 2;
  }
  const auto gpu_adapter = tw_test::Adapter();
  if (FAILED(D3D11CreateDevice(gpu_adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, gpu_device.GetAddressOf(), nullptr,
                               gpu_context.GetAddressOf()))) {
    return 2;
  }
  const auto vertex_code = CompileText("float4 main(uint id : SV_VertexID) : SV_Position { const float2 uv = float2((id << 1) & 2, id & 2);"
                                       " return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1); }",
                                       "triangle", "main", "vs_5_0");
  device->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr, full_screen.GetAddressOf());
  gpu_device->CreateVertexShader(vertex_code->GetBufferPointer(), vertex_code->GetBufferSize(), nullptr,
                                 gpu_full_screen.GetAddressOf());
  const std::string games = std::string(argv[1]) + "/src/games";
  std::set<int> only;
  if (const char* numbers = std::getenv("WARHAMMER_SHADERS_PARTS"); numbers != nullptr) {
    std::stringstream list(numbers);
    for (std::string number; std::getline(list, number, ',');) {
      if (!number.empty()) {
        only.insert(std::stoi(number));
      }
    }
  }
  // Each part by its number in the header, in the run's order.
  const std::vector<std::pair<int, std::function<void()>>> parts = {
      {1, [&] { TestSun(games, argv[2]); }},
      {3, [&] { TestSky(games, argv[2]); }},
      {4, [&] { TestAmbientPatch(games, argv[2]); }},
      {5, [&] { TestSharedBytes(games, argv[2]); }},
      {2, [&] { TestResolve(games); }},
      {6, [&] { TestCasters(argv[1], argv[2]); }},
      {7, [&] { TestPointLights(argv[1], argv[2]); }},
      {8, [&] { TestForwardShadows(games, argv[2], "twwarhammer", 12), TestForwardShadows(games, argv[3], "twwarhammer2", 32); }},
      {9, [&] { TestGuides(games, argv[2]); }},
      {10, [&] { TestThin(argv[2]); }},
      {11, [&] { TestFoliage(argv[2]); }},
      {12, [&] { TestWater(games, argv[2]); }},
      {13, [&] { TestCutOuts(argv[1], argv[2], "twwarhammer", 8), TestCutOuts(argv[1], argv[3], "twwarhammer2", 12); }},
      {14, [&] { TestReflectionInputs(games, argv[2]); }},
      {15, [&] { TestAoAlone(games, argv[2]); }},
      {16, [&] { TestFog(argv[1], argv[2]), TestSampledFog(argv[1], argv[2]); }},
      {17, [&] { TestMarkers(argv[1], argv[2]); }},
      {18, [&] { TestGrassHeight(argv[1], argv[2]); }},
      {19, [&] { TestWaterPass(games, argv[2]); }},
      {20, [&] { TestBloom(argv[1], argv[2]); }},
      {21, [&] { TestPlaced(argv[1], argv[2]); }},
      {22, [&] { TestTreeShadows(argv[2]); }},
      {23, [&] { TestCloth(argv[1], argv[2]); }},
      {24, [&] { TestRaycast(argv[2]); }},
      {25, [&] {
         TestLuma<ShaderInjectData>(argv[1], "twwarhammer.include", argv[2], 0x96BCFCBB, 0x166E783A, "Warhammer");
         TestLuma<wh2::ShaderInjectData>(argv[1], "twwarhammer2.include", argv[3], 0xA50883CE, 0x242CA153, "Warhammer II");
         TestLumaSum<pharaoh::ShaderInjectData>(argv[1], "twpharaohdynasties", argv[4], 0xBAF987B3, true,
                                                "twpharaohdynasties/shaders/autoexposure00_0xBAF987B3.cs_5_0.hlsl", "Pharaoh");
         TestLumaSum<ShaderInjectData>(argv[1], "twtroy", argv[5], 0xF9B80B32, false, "twtroy/autoexposure00_meter_fix.cs_5_0.hlsl", "Troy");
       }},
      {26, [&] { TestBitmaskSkips(argv[1], argv[2]); }},
      {27, [&] { TestWh2ReflectionSkip(games); }},
      {28, [&] { TestWh2OneOcclusion(games); }},
      {29, [&] {
         TestReplaceMaps(games, argv[2], "twwarhammer", "ATLAS_GATHER_SUN_SHADERS", -1, false);
         TestReplaceMaps(games, argv[2], "twwarhammer", "ATLAS_SAMPLED_SUN_SHADERS", -1, true);
         TestReplaceMaps(games, argv[3], "twwarhammer2", "ATLAS_SUN_SHADERS", 1, false);
         TestReplaceMaps(games, argv[3], "twwarhammer2", "ATLAS_SAMPLED_SUN_SHADERS", -1, true);
       }},
      {30, [&] { TestResolveOneOcclusion(games); }},
      {31, [&] { TestWh2AmbientReaders(games, argv[3]); }},
      {32, [&] { TestReflectionOcclusionStrength(games); }},
      {33, [&] {
         TestGuideFresnel(games, true), TestGuideFresnel(games, false);
         TestSquaredLobe(games, true), TestSquaredLobe(games, false);
         TestSquaredLobeSet(games);
       }},
      {34, [&] { TestResolvesOnGameBits(argv[1], argv[2], argv[3]); }},
      {35, [&] { TestFogDofOnGameBits(argv[1], argv[3]); }},
      {36, [&] { TestLightRenderShare(argv[1], argv[2], argv[3]); }},
      {37, [&] { TestGroundCaptures(argv[1], argv[2], argv[3]); }},
      {38, [&] { TestCutOutMasks(games, argv[2], "twwarhammer", 101), TestCutOutMasks(games, argv[3], "twwarhammer2", 125); }},
      {39, [&] { TestShadowlessSuns(games, argv[2], "twwarhammer", 7), TestShadowlessSuns(games, argv[3], "twwarhammer2", 7); }},
      {40, [&] { TestLowFogShadows(argv[1], argv[3]); }},
      {41, [&] {
         TestLightBuilds(argv[1], "twrome2", argv[6], 42, 16, 20, 0);
         TestLightBuilds(argv[1], "twwarhammer", argv[2], 32, 8, 10, 12);
         TestLightBuilds(argv[1], "twwarhammer2", argv[3], 24, 8, 8, 8);
       }},
      {42, [&] {
         for (const UINT size : {64u, 1024u}) {
           TestRainAndSnow(games, "twwarhammer", quads_wh1::__rt_particle_quads, 2, 5, 3, size);
           TestRainAndSnow(games, "twwarhammer2", quads_wh2::__rt_particle_quads, 5, 8, 4, size);
         }
       }},
  };
  int ran = 0;
  for (const auto& [number, part] : parts) {
    if (only.empty() || only.contains(number)) {
      part();
      ++ran;
    }
  }
  CHECK(ran == (only.empty() ? 42 : static_cast<int>(only.size())), "WARHAMMER_SHADERS_PARTS: %d parts ran", ran);
  std::printf(failures == 0 ? "PASS\n" : "FAILED: %d\n", failures);
  return failures == 0 ? 0 : 1;
}
