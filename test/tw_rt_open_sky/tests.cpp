// The helper's rays on surfaces nothing stands over and on the sky (reference suite step 0, review I5 and I4; DEBUG44 (d)),
// on the GPU: its own shaders (dlaa_helper/rt_path.cs_6_5.hlsl and rt_fog.cs_6_5.hlsl compiled as build.ps1 compiles them)
// over planes in a scene of their own.
// 1. Specular occlusion (ReflectPixel, -D REFLECT, Specular Occlusion without reflections: every roughness) on an open
//    ground plane, per roughness and view (n.v), with both lobes (ReflectAlpha; PATH_SQUARED_LOBE). Today: the share of
//    the lobe's samples above the horizon, P(n.l > 0) under GGX visible normals (expected from Heitz 2018's sampler, as
//    pbrt-v4's TrowbridgeReitzDistribution::Sample_wm, on a 2048 x 2048 grid, and checked by a quadrature over the GGX
//    distribution itself). Exact: 1.
// 2. Under a roof (a plane 1 m above the ground): Specular Occlusion 0 where it is traced (roughness > 0.75; CONTROL: the
//    rays meet what stands over them), and the reflections' share of samples that met a surface (roughness <= 0.75),
//    today P(n.l > 0), exact 1 (the game's sky fills the rest under the roof).
// 3. Path-Traced Ambient's sky (PathTraceTexel, Path-Traced Ambient with the kept cube) on open surfaces of 30 normals: the
//    bounce over OpenSky(n), under the harness's cube (quality_mode.hpp), a uniform cube (CONTROL: 1 either way),
//    HARNESS_SKY's coloured cube and one brighter on +x (a sun side). Today: E_cos[cube] / Q16[cube], the cosine mean over
//    SkyCalibration's 16 fixed directions; E_cos in closed form ((1 + n_a^2) / 8 +- n_a / 4 of each face, checked by a
//    stratified integral). Exact: 1. 3b (fixed values in either mode): with half the paths (a checkerboard's field 1 or 2) one frame
//    writes every pixel's kept sky, 42 and 43 wide: a traced one its own, an untraced one 0. The next frame's ScreenSky
//    (screen_sky.cs_6_5.hlsl) takes at every surface a traced pixel's by RTXDI's search: the traced one beside an untraced pixel on
//    RTXDI's side, else one of its places two pixels out, always of the surface's own depth. CONTROLS: the last column not written, no
//    step to a traced pixel, the step to the other side, no depth test.
//    3c. The same surfaces under the sky's map (rt_env.hlsli; fixed values in either mode): in the Game's Look OpenSky(n), in
//    NVIDIA's form the map's own cosine mean by its scale, within 1%; form 0 with the map bound: today's picture to the bit.
//    CONTROL: a fit without the map's linear part.
// 4. The fog's sky texels (dlaa_helper/rt_fog.cs_6_5.hlsl with FOG_LIGHTS): the same view all sky, then all a wall 1000 m
//    away (past FOG_RANGE), a roof shading part of each march from the sun and two lights. Today: a sky texel sun 1, no
//    glow. Exact: the wall's values (the same march), within the storage's rounding.
// 5. Wave 3's fixes (the same in either mode: fixed values hold, each control fails them): StoredHalf's f16 stores (X11, f16_store.cs_6_5.hlsl);
//    rt_trace.cs_6_5.hlsl's sun ray through cloth at its 1e4 m limit (X12).
// 6. AO at a quarter rate (rt_trace.cs_6_5.hlsl, R-2340b:S4; fixed values in either mode): 2 x 2 blocks with every pattern
//    of sky corners and an odd width and height, the ground closed in by a roof: in every frame each surface gets 0 and
//    each sky pixel 1. CONTROL CONTROL_QUARTER_FRAME_CORNER (the old form): the surfaces of a block whose corner of the
//    frame is the sky or past the edge keep what stood there before.
// 7. Ray Reconstruction's specular hit distance (R-2322b:M8; fixed values in either mode): under part 2's roof with 8 rays
//    a pixel it is the nearest hit, NRD's (the same texel of nrd_reflection; both 0 where no ray left), and 65504 on the open ground. The mean
//    before fails it: the nearest of 8 lies nearer than one ray's. Above roughness 0.75, where no ray is sent, it is 0. CONTROL
//    CONTROL_RR_DISTANCE_BY_ROUGHNESS (0 from 0.25 on) and CONTROL_RR_DISTANCE_NO_RAY_FAR (65504 there). Then with Reflection Reuse from ReSTIR GI (PATH_REFLECT_REUSE)
//    and a reservoir at every pixel nearer than the roof: its light joins, both distances stay the rays' own. CONTROL
//    CONTROL_REFLECT_REUSE_DISTANCE (the reservoir's distance joins, as before): both are wrong wherever its light joined.
//    On the open ground its light joins too, and both stay 65504 (no ray met anything).
// 8. The learned lighting's fixed point (R-2340b:S2): rt_path.hlsli's LIGHT_FIT_* hold an 8K screen at scale 1 (y: a 4K
//    screen all at the limit, 8K up to a mean of 30) and don't cut Attila's day light, 50 to 60 over the base colour (the
//    source's constants read; that one texel in eight adds is written here, no fill runs).
// 9. White noise under Ray Reconstruction (R-2015): 1 AO ray a pixel beside a tall wall (open or not by the ray's turn
//    alone), and which torches a pixel traces, by turns and by importance (all of them behind the wall, their kept bits lit:
//    a dark bit is a traced one). With RECONSTRUCTED no correlation between neighbours and frames; without it the gradient
//    turn's for the AO, none for the torches either (R-2379, ATN 12-20 Q32). CONTROL CONTROL_TURNS_SWAPPED (the AO's forms
//    swapped, the torches' 8 x 8 blocks in both) fails each under Ray Reconstruction. And the threshold a torch's rays are
//    weighed against (R-3340): two rays to a sphere the wall cuts in half; CONTROL CONTROL_LIGHT_GRADIENT_NOISE (the gradient noise).
// 10. The reflections' samples as they come (PATH_REFLECT_WHOLE, Ray Reconstruction the one denoiser; fixed values in either
//    mode): the pass's outputs are this frame's alone (bit for bit the same over two different last frames), the history's
//    textures stay untouched, the sky gets light 0, share 0, open 1 over what the last frame left there; under the roof
//    the pixels whose one draw (Squared Lobe) fell below the horizon, a cell at a time, are the bounded cap's share below
//    (RTXPT's sampleGGX_BVNDF, NVIDIA's default; R-2322 Y2), CONTROL the whole cap's share must fail somewhere. The
//    shares' means are the lobe's (over the draws x the mean weight, R-2322 Y12): under the roof the share that met 1 and
//    the open share 0, on the open ground the open share 1; CONTROL today's before Y12 (a pixel without a kept ray open:
//    1 - P(below), P(below)) must fail somewhere. CONTROL MUTANT_REFLECT_WHOLE_SKY: the last frame's stay in the sky. The
//    base build has none of the whole form's resources, REFLECT_WHOLE_FORM's twin all five (R-2322 Y13).
// 11. The furnace (R-2322 Y5; PATH_REFLECT_ENVIRONMENT, the game's environment in the rays, 1 sample, both lobes): on the
//    open ground under a cube of 1 every cell's light is 1, at every roughness; under a two-tone
//    cube (+y 2, the rest 1) the light is the lobe's weighted mean of the cube (G2 / G1 over the whole cap's draws, a grid);
//    with REBLUR's occlusion (PATH_NRD and the trace flags' NRD_AMBIENT) the open share is the draws' mean of t / (t + the
//    range), a miss 1, a draw below the horizon 0: over the open ground the bounded cap's share above, under the roof (range
//    10 m) the same draws' integral [NV: NRD 8f54396 NRD.hlsli:800-805]; without NRD_AMBIENT the rays are AMD's and end at the
//    range (min(t, range) / range), which must fail there; and its input's hit distance (nrd_reflection .w) -1 exactly at the untraced cells,
//    >= 0 at the traced (R-2322 Y14's mark), there 0 exactly where no ray left, the frame's light 0 (the cube of 1 and the roof
//    light every ray; NRD-Sample TraceOpaque.cs.hlsl:173-174); under a roof of light 1 (every ray meets it, R-2322 Y16) the traced cells'
//    light 1, the rest's open share 0. CONTROLs, built here: MUTANT_REFLECT_NO_MEAN_WEIGHT (not over the lobe's mean
//    weight) fails the cube of 1, MUTANT_REFLECT_NO_LEFT_OUT_MARK (no -1, and 65504 where no ray left) the mark and the 0.
//    11h. The same open ground through the game's haze (rt_path.hlsli SkyThroughFog; tw_haze_curve.hpp FAR_SKY leaves half at the far
//    plane and adds 1.5): the cube holds the sky with its clouds, its a the share of the bare sky that is seen past them, the fog's cube
//    the bare sky: a furnace of 1 gives 2, a sky of 2 gives 2.5, with a cloud before it 5.125, a full dark cloud its own 0.1; a cube
//    without a known cover (a 0) and Warhammer III's mark every byte of a frame without the haze. Planted faults in the shader's text.
// 12. Ground drawn off the traced one (R-2613, Attila's lift; rt_start_place.hlsli; fixed values in either mode): walls 6 cm
//    high beside fifteen places, a low sun behind them. From the traced ground a wall blocks the sun's ray, from 9 cm over it
//    none does. With the camera's texel marked (2) and GROUND_START_TRACED (a lab build's) the start is on the ground: where the camera's ray meets it (NVIDIA's: 20 cm
//    on at 100 m, past the first place's wall, before the ninth's) or, by CONTROL_GROUND_START_BELOW, straight below (the other
//    way round); on both dark near, below height 0, halfway through the lift's rise and 19.5 m away on a triangle whose far
//    corners are lifted; lit on a slab that stands where the ground would be drawn and at the foot of an upright board, 6 cm over
//    the ground. Then: ground under a cut-out sheet in the gap, which neither ray to the ground may stop at (dark); a low wall
//    of its own on the camera's way, whose face is no start (lit: straight below); ground that ends before the camera's ray meets
//    it, other ground a metre lower (dark: straight below, not down there); a blade of grass in the gap under the place (dark);
//    ground sloped both ways, whose start must leave its own triangle (lit); ground drawn 1.8 mm too high, inside what the
//    vertex shader's rounding allows and past the depth's own (dark). Unmarked (1): each start where the pixel is.
//    Asked of the sun with one ray a pixel and with two (each from its own spot), of a torch a place, 3 m toward the sun (not
//    where the ground is drawn where it is traced: the torches' own offset leaves over those walls), and of
//    the ambient's rays where the start is on the traced ground: their open share within 0.03 of the same quads' on the CPU (its
//    standard error 0.006 there). MUTANT_GROUND_START_RAISED (up, not down), MUTANT_GROUND_START_ALL (the slab
//    taken as ground) and MUTANT_GROUND_START_HALF_GAP (the board's foot taken as ground) must fail the sun's. All of it twice: from
//    the map's origin, and with every place from the camera and `eye` the camera's (Attila's form): the faults are planted there,
//    in NVIDIA's start, with MUTANT_GROUND_START_EYE_HEIGHT (the lift by the height from the eye).
// 13. rt_d3d12.hpp's text alone: each of the three lists whose passes start at a pixel (the trace's, the paths', the DI's) binds
//    the traced corners those starts read (ROOT_POSITIONS) beside the scene; a root descriptor left unset is any address, and the
//    trace's reset the card (12-22). CONTROL: the text without the trace's binding must fail.
// 14. The mark and every start on marked ground, in the text (part 12 has a mark of its own and asks rt_trace and rt_lights
//    alone). CONTROL: each file without its text must fail.
// 15. The learned lighting (R-2886, R-2887; the helper's own rt_cache_fill and rt_cache_resolve, one frame from nothing learned) on a
//    ground of two base colours, half of it in the sun of Attila's day (50 / 29.6 / 17.2, 53 over the base colour at most): without the
//    game's sun light it learns that sun and the shade within 1 %; with it and Path-Traced Ambient off it takes the game's; with both
//    (the unified mode's first frame) it takes the game's and learns the mean base colour. Before 12-23 all three failed.
// 15b. The fill of the frames whose passes ask no screen's light (rt_cache_fill CACHE_BASES_ONLY): the same cells, base colours and
//    learned lighting to the bit, no light, a cell's old light gone. CONTROLs without the game's sun light: MUTANT_BASE_BY_LIGHT,
//    MUTANT_BASES_NO_FIT, MUTANT_OLD_LIGHT_STAYS.
// 16. A hit's own pixel (R-2886): every pixel's place, drawn with the picture moved by 0.3 / -0.4 pixels past the camera's matrix, is
//    found at that pixel (rt_path.hlsli SeenNow through seen_pixel.cs_6_5.hlsl). CONTROL: the shader not told of the move misses most.
// 17. The whole reflections' lobe about a normal map's normal (R-2538; the ground's plane known, its normals tilted 30 degrees away
//    from the eye or across the view, a cube of 1, Squared Lobe, every roughness): the light is the share of the lobe about the
//    bent normal that lies over the plane, both worked out here in doubles (the bend by halving, not by its formula). A pixel
//    whose material does not shine: light 0, share 1, REBLUR's distance -1. CONTROL
//    CONTROL_REFLECT_FOLD (no bend, a draw under the plane folded up), CONTROL_REFLECT_MARK_ONE (NRD's ids 2 and 3 taken for no shine),
//    and a planted fault: every mark above NO_SHINE_MARK (16, early_guides_1225's GUIDE_GLINT) taken for it.
// 18. The normals the denoiser gets (rt_reflect_normal.cs_6_5.hlsl) on part 17's ground: each pixel's, from its own eye direction, bent
//    as part 17 bends it, within 2/1024, its alpha kept, also where the material does not shine; those that need no bend as they came. CONTROL
//    CONTROL_REFLECT_NORMAL_SHINING (only where it shines), and the normals as they came (the pass left out). A blade one pixel wide,
//    both pixels beside it half as far again from the eye: no plane is known there, the normal is only pulled toward the eye from
//    n.v 0.05 [NV: RTXPT ShadingData.hlsli:220-227]. CONTROL CONTROL_PLANE_ACROSS_GAPS (a plane built across the gap).
//    Behind ReSTIR PT's shine the same bend on all that shines, what is marked grass, leaves or cloth too, as its lobes there, and what does
//    not shine to the bit as it came: Ray Reconstruction gets the normal the light was drawn about [NV: RTXDI FullSample FinalShading.hlsl:206,
//    one for both]. The helper's own line gives the word (shine_word.hpp, run.ps1). PLANTED FAULTS: the marked ones only pulled toward the
//    eye, as without a plane; what does not shine bent all the same; and in the WIRING, no word where the paths' own water runs.
// 19. The occlusion where no ray draws the reflection, for a host that asks for rays round the normal (LIGHTS_OCCLUSION_NORMAL;
//    RTXPT v1.9.0 RTAOTrace.hlsl:63-93: one cosine-weighted ray round the normal, 50 m): upright armour 1.5 m, a wall 4 m and
//    15 m over open ground, ground 15 m and 60 m before a wall 10 m high and at the foot of an endless one, each seen 35 degrees
//    from above, against closed forms, the same at every roughness, in the player's kernel and in the exact picture's
//    (rt_reference.cs_6_5.hlsl REF_REFLECT). A direction's two parts in the surface are even over a disk: ground h below an
//    upright surface takes the segment beyond h / 50. CONTROL: a reach of 10 m misses every upright cell.
//    Without the bit (the other games, older add-ons) the ray follows the reflection: every upright cell off that closed form, a
//    mirror's 0 (its ray meets the ground).
//    16 frames with the history and the filter (rt_reflect_filter.cs_6_5.hlsl): each pixel's kept share is the running mean of its
//    own frames, over 12 at most, and what goes out is the 5 x 5 tent of the kept shares, at every roughness. CONTROL
//    MUTANT_REFLECT_OCCLUSION_SHORT: the lobe's lengths (a mirror's: none). What goes out may lie 0.6 of an 8-bit step off: so far
//    Direct3D lets a float become a UNORM (D3D11.3 functional spec 3.2.3.6). The bar was the half step until 12-25: the RTX 5090
//    left 1282 of 136800 past it in each of four runs. The log has those and the farthest.
// 24. Far Water From Waves (R-2824, rt_water_facet.hlsli): a river's rays by the mean and the spread of its waves, six eye heights from 0.3 to
//    60 degrees, four azimuths, the waves' mean toward and away from the eye, in a white sky, over a bank and with towers behind it: against
//    the plain sums over every facet, each weighed by the area it shows and none below .001 (NVIDIA WaveWorks' max(.001, V.NN), over Z.NN as
//    the paper has it). Under a roof: no reservoir of the bounce touches such a pixel. Each FAULT must miss.
//    Flatter Waves (F4), words with no spread: every pixel of every frame the light of the one wave's mirrored ray, turned up at the level water, within .002.
// 25. The reflections' own light and history (ReflectPixel; the helper's text, and the text before each cure as CONTROL): a roof 1 m
//    over ground no ray meets, so a ray's light is the roof's base colour x the sky below it. The sky at a surface off the
//    screen is the game's ambient at its normal in a request without PATH_AMBIENT too, the same bytes as with it, and the shade
//    learned from the screen does not move it. A pixel whose every draw fell below the horizon keeps last frame's light
//    whole. An Inf a ray brings back is no light, the share that met stays: the light times the share is last frame's x 4 / 5, the share
//    .5 x 4 / 5 + 1 / 5 (CONTROL: share 0 in that frame); in the whole form (the game's environment in the rays) share 1 and its hit
//    distance under NRD (CONTROL: share 0 and distance -1, as if no ray had been traced).
// 20. A bounce texel's surface (TexelSurface): the bits of the form that loaded every neighbour, on flat and wavy ground, with a
//    normal in the guide and without, places from the eye and from the map's origin. CONTROL: no texel planar.
// 21. Gone: it tested the reuse that was ours.
// 22. Path-Traced Ambient's light in the radiance cache (rt_cache_fill, rt_cache_resolve, without the game's sun light): a cell's
//    ambient is the game's at the surface's own normal, on ground and walls. CONTROL: the kept shade, one for all normals.
// 23. The kept sky of a surface on screen (ScreenSky through screen_sky.cs_6_5.hlsl) at two pixels a bounce texel: of a texel of its own
//    surface where every second column of texels shows another one, of this frame's texel untested where all of them do. A surface last
//    frame's picture did not show at its place is searched for too (its own texel's, this frame's, past the picture's edge the inner one's,
//    behind last frame's camera this frame's); without a history the open sky.
//    CONTROLS: the reprojected texel alone (the open sky), no depth test (the other surface's), the untested one the reprojected texel,
//    SeenLastFrame before the search (the open sky), the history's flag not asked.
// 26. NVIDIA's material on the light (PATH_REFLECT_MATERIAL; the ground's normals and part 17's tilted ones, a cube of 1, Squared
//    Lobe, every roughness and view): on seven surfaces' F0 the light is the lobe's sum with each ray's Fresnel at its half vector x the
//    many bounces of RTXPT's path tracer, in doubles, within 1 % (exactly 0 at F0 0), marked 2; the water's strip and a request without the bit
//    keep every byte. The same sums, the same bar for the exact picture's own pass (rt_reference.cs_6_5.hlsl REF_REFLECT, the light the lobe
//    meets), whose water keeps the bytes of a picture without the bit. Planted in both: the form of RTXPT's teaching sample and the
//    material on the water; in the second no many bounces too. NVIDIA rooms looked at: the balls of vk_gltf_renderer 2026.12 have Turquin's form with the lobe's own energy (up to 7.5 % apart at F0 0.6), RTXPT's regression
//    rooms bring no finished picture and hold this factor among everything else.
//    Then the built-in filter's pair (divided out before the filter, multiplied in after it) within 2 %, and the specular albedo
//    Ray Reconstruction gets by the bent normal within 1/255 and a step of the add-on's R11G11B10_FLOAT, only where the normal was bent and
//    never on water. Each has planted faults; four more (the mean weight, the many bounces, the half vector, F0's power) were seen in
//    NVIDIA's balls (tw\lab\rooms). Last of all, behind every other part: each view the helper makes of that guide leaves the
//    device alive. Planted: the bytes' format of before, which removes it.
// 27. Smoke on the reflections' own rays: a floor of roughness 0.3 whose rays meet a white wall or, half of them, nothing (the
//    game's environment, 0.2), one wide card of smoke before all of it (opacity 0.6, light 1, glow 0.5): the shown reflection, in the
//    share's form and in the whole one, is (0.4 x (1 + 0.2) / 2) + 0.6 + 0.5 = 1.34 within 1 %; through a fog that leaves half of every way's
//    light, its own 0.4, 0.85. Planted: the rays that met nothing without their smoke; the smoke's rays asked in the scene of solids.
//    With NVIDIA's material (PATH_REFLECT_MATERIAL, the whole form) all that light, the smoke's too, times the lobe's Fresnel and many
//    bounces, in doubles as in part 26: stone (F0 0.04), and rough metal (F0 0.9, roughness 1) whose rays meet nothing but the smoke.
//    Planted: the smoke of the rays that met nothing by the lobe's weight alone; the many bounces before the smoke is added.
// 28. The same smoke in a reused reflection's light, on a floor of roughness 0.35, where nothing in it glows: every ray meets the wall, half of it black.
//    The smoke is twice as bright as the lit half: as bright, that half looks the same with it and without. Reflection Reuse from ReSTIR GI:
//    0.4 x 0.5 + 0.6 x 2 = 1.4 within 1 %, in the fog 0.9, with reservoirs that
//    hold the light clear, with the smoke on its way, with haze and smoke, stored as it is and read again. Planted: the smoke not laid on the light;
//    the way laid on again over a light that has it, or left out over one that has not; a black hit's share given to a reservoir
//    that never saw the haze or the smoke before it.
//    And (12-29) the way of ReSTIR GI's sample to the pixel, by the Jacobian of
//    RTXDI's Utils/Math.hlsli: a sample's back brings nothing, bit for bit; one from 1 m beside its closed form within 1 %. Planted: both sides
//    lit, no Jacobian. No NVIDIA room: RTXPT's, RTXDI's and Khronos' show no single reservoir with a start of its own.
// 35. The reflections past the player's roughness limit (rt_path.hlsli PastShineLimit; way C of the levels: the sky along the drawn direction x one
//    occlusion ray round the normal [NV: RTXPT IntroSample RTAOTrace.hlsl:63-93, DeferredLightingCombine.hlsl:75-91]). L1: without a limit, under
//    its fade, on water, waves and what does not shine every bit stays. L2: on a ramp of roughness the share of pixels without a ray is the
//    fade's within 1 point, the light the mix of both ways' within 1 %. L3: the light is the ray's x the open
//    share within .5 %, closed in 0. L4: the colour of the ground (rt_ground.cs_5_0.hlsl, its own text) is the mean of the squares of the map's
//    land, the white of its unpainted places left out, and a wall seen from above shows the game's mix of sky and ground within 1 %; a ray's own light does not know it. L5: the hit distances. Each with its
//    planted faults. No room of NVIDIA's holds this: her sample has no limit, and her rooms bring no picture of a pixel without a ray.
//    E1 to E14: the Light Bounce's ray that serves such a pixel's shine [NV: RTXDI BrdfRayTracing.hlsl:72-137, GI/FinalShading.hlsl:100-124]: the
//    shine is its own ray's and the matte light the bounce's alone within 1 % (roughness, F0 and view by cells; cloth from both sides; a black
//    wall; haze and smoke; the sun at the hits; a decal between the two requests), the hit distance the shine's own, the noise of a pixel near two
//    rays', no broken number, and the helper's own decision when it serves (cut out of rt_d3d12.hpp). L6: the radiance cache reads no limit.
//    S E1 to S E14: the same cells for the form that gives the ray's light to the drawn lobe alone (SHINE_DRAWN_LOBE) [NV: RTXPT BxDF.hlsli:853-916],
//    with its own planted faults, and RTX Remix's chance and RTXPT's end for the hit distance as test steps.
//    NVIDIA rooms looked at for E and S: RTXDI's Cornell box, RTXPT's regression rooms and the balls of vk_gltf_renderer show a finished picture, not
//    one request's light, its hit distance or its noise; the picture in a room of hers comes with the measurement of this way.
// Each check: |measured - expected| within 4 standard errors (texel-frames independent) + the storage's rounding; part 9:
// the white forms' within 5, the shared forms' within 0.02 of their own values.
// tests.exe <repository> <folder of dxcompiler.dll and dxil.dll> [exact | now [part]]
// part: one part's number; it runs with those that share its block, the others are left out.
// RENODX_TW_TEST_ASK_CARD (tw_ask_for_card.ps1): once its sums on the processor are done it asks for the card and waits for a line, so that no
// ticket is held for them.
// exact (default; the helper since its fixes): the exact values must hold, and today's must fail somewhere (CONTROL).
// now: the old helper's values must hold, and the exact ones must fail somewhere in each part (CONTROL: the bias seen).
#include <windows.h>
#include <d3d12.h>
#include <d3d12shader.h>
#include <dxcapi.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <wrl/implements.h>
#include <DirectXPackedVector.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "../../src/games/twattila/dlaa_helper/rt_lobe_weight.h"
#include "../tw_changed_includes.hpp"
#include "../tw_device.hpp"
#include "../tw_drawn_normal.hpp"
#include "../tw_end_if_asked.hpp"
#include "../tw_haze_curve.hpp"
#include "../tw_lobe_shares.hpp"
#include "../tw_planted.hpp"
#include "../tw_resource_pool.hpp"
#include "../tw_shader_cache.hpp"
#include "../tw_translate_ahead.hpp"
#include "../tw_smoke_scene.hpp"
#include "shine_word.hpp"
#include "../../src/games/twattila/dlaa_bridge.h"

// What the helper's decision about the Light Bounce's shine reads (rt_d3d12.hpp; run.ps1 puts its text into Ask's functions, shine_ask.hpp).
namespace shine_ask {
namespace dlaa_bridge = twattila::dlaa_bridge;
struct PathConstants {
  uint32_t flags = 262144u;  // PATH_AMBIENT
  float bounce_range = 1.0e4f;
  float sky_range = 1.0e4f;
  uint32_t bounce_scale = 1;
  uint32_t bounce_width = 3840;
  uint32_t bounce_height = 2160;
  uint32_t bounce_field = 0;
  float reflection_limit = 0.f;
  uint32_t shine_kept = 0;
  float bounce_camera_range = 0.f;
};
struct Words {
  struct List {
    static void ResourceBarrier(UINT, const int*) {}
  };
  struct Slot {
    std::array<uint8_t, sizeof(PathConstants)> bytes = {};
    uint8_t* paths_data = bytes.data();
  };
  struct Kept {
    uint64_t frame = 0;
    bool haze = false;
    bool torches = false;
    bool refused = false;
  };
  static constexpr uint32_t PATH_AMBIENT = 262144u;
  uint32_t shine_limit = 153;  // of 255: .6
  uint32_t requested = dlaa_bridge::RT_REFLECTIONS_FOG | dlaa_bridge::RT_PATH_RECONSTRUCTED;
  bool path_traced = true;
  bool environment = false;
  bool paths_in_lines = false;
  int path_pipeline_ = 0;
  int path_one_pipeline_ = 0;
  int sharc_path_one_pipeline_ = 0;
  struct JoinedPaths {
    int state = 0;
  };
  std::array<JoinedPaths, 2> sharc_joined_paths_;
  const int* path_build = nullptr;
  ID3D12PipelineState* path_state = nullptr;
  ID3D12PipelineState* materials_state = nullptr;
  bool materials = true;
  bool sample_made = true;
  PathConstants constants;
  bool guides = true;
  bool specular_f0_ = true;
  bool reuse = false;
  bool pt_module = false;
  bool probe_frame = false;
  bool denoised_light = false;
  uint32_t width = 3840;
  uint32_t height = 2160;
  uint64_t frame = 7;
  bool torch_light = false;
  bool rr_sole_denoiser = true;
  std::array<bool, 2> light_form = {true, true};
  Kept shine_kept_;
  List own_list;
  List* list = &own_list;
  int uav_barrier = 0;
  Slot slot;
  static ID3D12PipelineState* torches_build(ID3D12PipelineState* state) { return state; }
  [[nodiscard]] ID3D12PipelineState* WithMaterials(ID3D12PipelineState* state) const { return materials ? materials_state : state; }
  [[nodiscard]] bool EnsureShineSample() const { return sample_made; }
  // What went to the card.
  [[nodiscard]] PathConstants Sent() const {
    PathConstants sent;
    std::memcpy(&sent.reflection_limit, slot.bytes.data() + offsetof(PathConstants, reflection_limit), sizeof(float) + sizeof(uint32_t));
    return sent;
  }
};
}  // namespace shine_ask
#include "shine_ask.hpp"

using Microsoft::WRL::ComPtr;

namespace {

// A shader source with some of its texts changed.
struct Change {
  const char* file;
  std::vector<std::array<std::string, 2>> texts;  // from, to; from: once in the file
};

// dxc's includes from disk, one file's texts changed in it (none compiled where one no longer occurs once).
class Includes : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IDxcIncludeHandler> {
 public:
  Includes(IDxcUtils* utils, IDxcIncludeHandler* files) : utils_(utils), files_(files) {}
  HRESULT STDMETHODCALLTYPE LoadSource(LPCWSTR name, IDxcBlob** source) override {
    const HRESULT result = files_->LoadSource(name, source);
    if (FAILED(result) || change == nullptr || !std::wstring(name).ends_with(std::wstring(change->file, change->file + std::strlen(change->file)))) return result;
    std::string text(static_cast<const char*>((*source)->GetBufferPointer()), (*source)->GetBufferSize());
    std::erase(text, '\r');
    (*source)->Release();
    *source = nullptr;
    for (const auto& [from, to] : change->texts) {
      const size_t at = text.find(from);
      if (at == std::string::npos || text.find(from, at + 1) != std::string::npos) {
        std::printf("not once in %s: %s\n", change->file, from.c_str());
        return E_INVALIDARG;
      }
      text.replace(at, from.size(), to);
    }
    ComPtr<IDxcBlobEncoding> changed;
    if (FAILED(utils_->CreateBlob(text.data(), static_cast<UINT32>(text.size()), DXC_CP_UTF8, &changed))) return E_FAIL;
    *source = changed.Detach();
    return S_OK;
  }
  const Change* change = nullptr;

 private:
  ComPtr<IDxcUtils> utils_;
  ComPtr<IDxcIncludeHandler> files_;
};

constexpr double PI = 3.14159265358979323846;
// The game's 4K view (R-631): every part's texels. Parts 1-3 split it into a patch a cell (its outer ring left out of the
// sums, rows or columns past the last cell left empty); a patch spans PATCH metres either way whatever its pixels (32
// pixels 1 mm apart before 4K), so the surfaces and the expectations stay those of the 32 x 32 patches.
constexpr uint32_t WIDTH = 3840;
constexpr uint32_t HEIGHT = 2160;
constexpr double PATCH = 0.032;
constexpr uint32_t SO_SAMPLES = 8;    // path_samples of the specular occlusion's runs
constexpr uint32_t SO_FRAMES = 16;
constexpr uint32_t SKY_SAMPLES = 8;   // path_samples of the sky's runs
constexpr uint32_t SKY_FRAMES = 8;
constexpr uint64_t CACHE_ROOM_BYTES = 512;  // of cache_owners behind its entries, as rt_d3d12.hpp makes it (rt_path.hlsli CACHE_ROOM)
constexpr float CAMERA_HEIGHT = 10.f;  // over the ground (part 1 and 2)

// The helper's GGX width of a roughness (rt_path.hlsli ReflectAlpha), for both lobes.
double ReflectAlpha(double roughness, bool squared) {
  if (squared) return std::max(roughness * roughness, 0.0016);
  const double gloss = 1.0 - roughness;
  return 0.0064 / std::max(gloss * gloss, 0.0625);
}

// A fault planted in a copy of one shader file in memory: `from` must stand in it once.
struct Mutation {
  const wchar_t* file = nullptr;  // the end of its path
  const char* from = nullptr;
  const char* to = nullptr;
};

// The compiler's files as they are on the disk, but for the mutation's (lives on the stack: never counted).
struct MutatedIncludes final : IDxcIncludeHandler {
  MutatedIncludes(IDxcUtils* utils, IDxcIncludeHandler* files, const Mutation* mutation) : utils(utils), files(files), mutation(mutation) {}

  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void** object) override {
    *object = nullptr;
    return E_NOINTERFACE;
  }
  ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
  ULONG STDMETHODCALLTYPE Release() override { return 1; }
  HRESULT STDMETHODCALLTYPE LoadSource(LPCWSTR name, IDxcBlob** source) override {
    if (mutation == nullptr || !std::wstring_view(name).ends_with(mutation->file)) return files->LoadSource(name, source);
    ComPtr<IDxcBlobEncoding> text;
    const HRESULT loaded = utils->LoadFile(name, nullptr, &text);
    if (FAILED(loaded)) return loaded;  // the compiler asks for a name in each folder in turn
    Replace(std::addressof(text));
    *source = text.Detach();
    return S_OK;
  }

  // `source` by std::addressof: ComPtr's own & lets its object go.
  void Replace(ComPtr<IDxcBlobEncoding>* source) {
    std::string text(static_cast<const char*>((*source)->GetBufferPointer()), (*source)->GetBufferSize());
    const size_t at = text.find(mutation->from);
    if (at == std::string::npos || text.find(mutation->from, at + 1) != std::string::npos) {
      std::printf("FAIL: not once in %ls: %s\n", mutation->file, mutation->from);
      std::exit(1);
    }
    text.replace(at, std::strlen(mutation->from), mutation->to);
    source->Reset();
    if (FAILED(utils->CreateBlob(text.data(), static_cast<UINT32>(text.size()), DXC_CP_ACP, &*source))) std::exit(1);
    ++replaced;
  }

  IDxcUtils* utils;
  IDxcIncludeHandler* files;
  const Mutation* mutation;
  size_t replaced = 0;
};

struct Vec3 {
  double x = 0.0;
  double y = 0.0;
  double z = 0.0;
};

Vec3 Normalize(const Vec3& v) {
  const double length = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
  return {v.x / length, v.y / length, v.z / length};
}

Vec3 Cross(const Vec3& a, const Vec3& b) {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

double Dot(const Vec3& a, const Vec3& b) {
  return a.x * b.x + a.y * b.y + a.z * b.z;
}

// A cube's six faces (+x, -x, +y, -y, +z, -z) of one channel by a direction (rt_sky.hlsli AmbientCube).
double CubeAt(const std::array<double, 6>& faces, const Vec3& d) {
  return d.x * d.x * faces[(d.x < 0.0) ? 1 : 0] + d.y * d.y * faces[(d.y < 0.0) ? 3 : 2] + d.z * d.z * faces[(d.z < 0.0) ? 5 : 4];
}

struct Stats {
  double sum = 0.0;
  double squares = 0.0;
  double count = 0.0;
  double Mean() const { return sum / count; }
  // The mean's standard error over independent texel-frames.
  double Error() const { return std::sqrt(std::max(squares / count - Mean() * Mean(), 0.0) / std::max(count - 1.0, 1.0)); }
  void Add(double value) {
    sum += value;
    squares += value * value;
    count += 1.0;
  }
};

}  // namespace

struct Edit {
  std::string from;
  std::string to;
};
// dxc's own include handler with `edits` made in what it loads.
class EditedIncludes : public IDxcIncludeHandler {
 public:
  EditedIncludes(IDxcUtils* utils, IDxcIncludeHandler* files, const std::vector<Edit>& edits) : utils_(utils), files_(files), edits_(edits), found_(edits.size()) {}
  HRESULT STDMETHODCALLTYPE LoadSource(LPCWSTR name, IDxcBlob** source) override {
    ComPtr<IDxcBlob> loaded;
    if (const HRESULT read = files_->LoadSource(name, &loaded); FAILED(read)) return read;
    std::string text(static_cast<const char*>(loaded->GetBufferPointer()), loaded->GetBufferSize());
    std::erase(text, '\r');
    for (size_t index = 0; index < edits_.size(); ++index) {
      const auto& [from, to] = edits_[index];
      const size_t place = text.find(from);
      if (place == std::string::npos) continue;
      found_[index] = (text.find(from, place + 1) == std::string::npos) ? 1 : 2;
      text.replace(place, from.size(), to);
    }
    ComPtr<IDxcBlobEncoding> blob;
    const HRESULT made = utils_->CreateBlob(text.data(), static_cast<UINT32>(text.size()), DXC_CP_UTF8, &blob);
    if (SUCCEEDED(made)) *source = blob.Detach();
    return made;
  }
  [[nodiscard]] bool AllFound() const {
    return std::ranges::all_of(found_, [](int count) { return count == 1; });
  }
  // On the stack of the one compile it serves.
  ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
  ULONG STDMETHODCALLTYPE Release() override { return 1; }
  HRESULT STDMETHODCALLTYPE QueryInterface(REFIID, void** object) override {
    *object = nullptr;
    return E_NOINTERFACE;
  }

 private:
  IDxcUtils* utils_;
  IDxcIncludeHandler* files_;
  const std::vector<Edit>& edits_;
  std::vector<int> found_;
};

// What make_pass plants: nothing, a Mutation, Edits or a named file's texts.
struct Fault {
  Fault() = default;
  Fault(const Mutation* one) : mutation(one) {}
  Fault(std::vector<Edit> some) : edits(std::move(some)) {}
  Fault(std::vector<tw_test::TextChange> some) : texts(std::move(some)) {}
  Fault(const std::vector<tw_test::Planted>& some) : texts(some.size()) {
    std::ranges::transform(some, texts.begin(), [](const tw_test::Planted& one) { return tw_test::TextChange{one.file, one.from, one.to}; });
  }
  const Mutation* mutation = nullptr;
  std::vector<Edit> edits;
  std::vector<tw_test::TextChange> texts;
};

int main(int argc, char** argv) {
  if (argc < 3) {
    std::printf("usage: tests.exe <repository> <dxc folder> [exact | now [part]]\n");
    return 2;
  }
  const std::string repository = argv[1];
  const std::string dxc_folder = argv[2];
  const bool expect_exact = argc <= 3 || std::string(argv[3]) != "now";
  const int only_part = (argc > 4) ? std::atoi(argv[4]) : 0;
  bool any_asked = false;
  const auto asked_for = [&](std::initializer_list<int> parts) {
    const bool here = argc <= 4 || std::ranges::find(parts, only_part) != parts.end();
    any_asked = any_asked || here;
    return here;
  };
  int failures = 0;
#define CHECK(x)                                                \
  do {                                                          \
    if (!(x)) {                                                 \
      std::printf("FAIL line %d: %s\n", __LINE__, #x);          \
      return 1;                                                 \
    }                                                           \
  } while (false)

  // tw_device.hpp's stdout goes out letter by letter, seconds of this test's 1100 lines through a pipe. Here execute() sends them out before the
  // card works, and a crash of the program does.
  std::setvbuf(stdout, nullptr, _IOFBF, 1u << 16);
  SetUnhandledExceptionFilter([](EXCEPTION_POINTERS*) -> LONG {
    std::fflush(stdout);
    return EXCEPTION_CONTINUE_SEARCH;
  });
  // The compiler: dxil.dll first, so dxcompiler.dll signs with the copy beside it.
  CHECK(LoadLibraryA((dxc_folder + "\\dxil.dll").c_str()) != nullptr);
  const HMODULE dxc_module = LoadLibraryA((dxc_folder + "\\dxcompiler.dll").c_str());
  CHECK(dxc_module != nullptr);
  const auto dxc_create = reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(dxc_module, "DxcCreateInstance"));
  CHECK(dxc_create != nullptr);
  ComPtr<IDxcUtils> utils;
  ComPtr<IDxcCompiler3> compiler;
  CHECK(SUCCEEDED(dxc_create(CLSID_DxcUtils, IID_PPV_ARGS(&utils))));
  CHECK(SUCCEEDED(tw_test::CreateCompiler(dxc_create, dxc_folder, &compiler)));
  ComPtr<IDxcIncludeHandler> include_files;
  CHECK(SUCCEEDED(utils->CreateDefaultIncludeHandler(&include_files)));
  const ComPtr<Includes> changes = Microsoft::WRL::Make<Includes>(utils.Get(), include_files.Get());

  // The sums on the processor, before the card is asked for: none of them needs what a pass gave. A cell's, a line's or a view's own sum
  // stays on one thread in one order, so that no bit hangs on how many threads there are.
  const auto side_by_side = [](size_t count, const auto& work) {
    constexpr size_t THREADS = 8;  // below normal: the PC builds beside a test that waits for the card
    tw_test::InParallel(
        count,
        [&](size_t index) {
          SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
          work(index);
        },
        THREADS);
  };
  // P(n.l > 0) of a GGX lobe of width `alpha` seen at n.v `view_cosine` under visible-normal sampling: Heitz 2018's
  // sampler (pbrt-v4 Sample_wm's) over a midpoint grid of (u1, u2), which it maps onto the visible normals' density.
  const auto above_horizon = [](double alpha, double view_cosine) {
    constexpr int GRID = 2048;
    const Vec3 view = {std::sqrt(1.0 - view_cosine * view_cosine), 0.0, view_cosine};
    const Vec3 stretched = Normalize({alpha * view.x, alpha * view.y, view.z});
    const double length_squared = stretched.x * stretched.x + stretched.y * stretched.y;
    const Vec3 t1 = (length_squared > 0.0) ? Vec3{-stretched.y / std::sqrt(length_squared), stretched.x / std::sqrt(length_squared), 0.0} : Vec3{1.0, 0.0, 0.0};
    const Vec3 t2 = Cross(stretched, t1);
    const double s = 0.5 * (1.0 + stretched.z);
    int64_t above = 0;
    for (int i = 0; i < GRID; ++i) {
      const double r = std::sqrt((i + 0.5) / GRID);
      for (int j = 0; j < GRID; ++j) {
        const double phi = 2.0 * PI * (j + 0.5) / GRID;
        const double p1 = r * std::cos(phi);
        const double p2 = (1.0 - s) * std::sqrt(1.0 - p1 * p1) + s * r * std::sin(phi);
        const double pz = std::sqrt(std::max(0.0, 1.0 - p1 * p1 - p2 * p2));
        const Vec3 h = Normalize({alpha * (p1 * t1.x + p2 * t2.x + pz * stretched.x), alpha * (p1 * t1.y + p2 * t2.y + pz * stretched.y),
                                  std::max(0.0, p1 * t1.z + p2 * t2.z + pz * stretched.z)});
        above += 2.0 * Dot(view, h) * h.z - view.z > 0.0;
      }
    }
    return static_cast<double>(above) / (double{GRID} * GRID);
  };
  // The same over the GGX distribution itself: tan^2(theta_h) = alpha^2 xi / (1 - xi) makes D(h) cos(theta_h) uniform in
  // (xi, phi); the visible normals' density over it G1(v) max(v.h, 0) / (v.z h.z); xi = 1 - (1 - t)^2 takes out its
  // 1 / sqrt(1 - xi) end. Returns the probability and the density's integral (1).
  const auto above_horizon_quadrature = [](double alpha, double view_cosine) {
    constexpr int GRID = 2048;
    const Vec3 view = {std::sqrt(1.0 - view_cosine * view_cosine), 0.0, view_cosine};
    const double g1 = 2.0 * view.z / (view.z + std::sqrt(alpha * alpha + (1.0 - alpha * alpha) * view.z * view.z));
    double above = 0.0;
    double total = 0.0;
    for (int i = 0; i < GRID; ++i) {
      const double t = (i + 0.5) / GRID;
      const double xi = 1.0 - (1.0 - t) * (1.0 - t);
      const double tan_theta = alpha * std::sqrt(xi / (1.0 - xi));
      const double cos_theta = 1.0 / std::sqrt(1.0 + tan_theta * tan_theta);
      const double sin_theta = tan_theta * cos_theta;
      for (int j = 0; j < GRID; ++j) {
        const double phi = 2.0 * PI * (j + 0.5) / GRID;
        const Vec3 h = {sin_theta * std::cos(phi), sin_theta * std::sin(phi), cos_theta};
        const double weight = g1 * std::max(Dot(view, h), 0.0) / (view.z * h.z) * 2.0 * (1.0 - t);
        total += weight;
        if (2.0 * Dot(view, h) * h.z - view.z > 0.0) above += weight;
      }
    }
    return std::array<double, 2>{above / (double{GRID} * GRID), total / (double{GRID} * GRID)};
  };
  // A lobe's draws as rt_path.hlsli GgxVisibleNormal makes them (Dupuy and Benyoub's spherical cap; `bounded`: its bottom
  // raised to RTXPT's k x the top's height, Microfacet.hlsli:185-207), on a midpoint grid of its two numbers, reflected:
  // {the share below the horizon, the mean of `light`(direction) over the draws above it weighed by G2 / G1, its plain mean
  // over all draws, one below the horizon 0; the weights' sum over all draws, the weighed light's}.
  const auto cap_draws = [](double alpha, double view_cosine, bool bounded, const auto& light) {
    constexpr int GRID = 1024;
    const Vec3 view = {std::sqrt(1.0 - view_cosine * view_cosine), 0.0, view_cosine};
    const Vec3 stretched = Normalize({alpha * view.x, alpha * view.y, view.z});
    const double a2 = std::min(alpha, 1.0) * std::min(alpha, 1.0);
    const double s = 1.0 + view.x;
    const double k = bounded ? (1.0 - a2) * s * s / (s * s + a2 * view.z * view.z) : 1.0;
    const double bottom = k * stretched.z;
    const auto lambda = [&](double cosine) { return 0.5 * (std::sqrt(1.0 + alpha * alpha * (1.0 - cosine * cosine) / (cosine * cosine)) - 1.0); };
    int64_t below = 0;
    double weights = 0.0;
    double lit = 0.0;
    double plain = 0.0;
    for (int i = 0; i < GRID; ++i) {
      const double angle = 2.0 * PI * (i + 0.5) / GRID;
      for (int j = 0; j < GRID; ++j) {
        const double z = (1.0 - (j + 0.5) / GRID) * (1.0 + bottom) - bottom;
        const double sin_theta = std::sqrt(std::max(0.0, 1.0 - z * z));
        const Vec3 h = Normalize({alpha * (sin_theta * std::cos(angle) + stretched.x), alpha * (sin_theta * std::sin(angle) + stretched.y),
                                  std::max(0.0, z + stretched.z)});
        const double v_dot_h = Dot(view, h);
        const Vec3 l = {2.0 * v_dot_h * h.x - view.x, 2.0 * v_dot_h * h.y - view.y, 2.0 * v_dot_h * h.z - view.z};
        if (l.z <= 0.0) {
          ++below;
          continue;
        }
        const double weight = (1.0 + lambda(view.z)) / (1.0 + lambda(view.z) + lambda(l.z));
        weights += weight;
        lit += weight * light(l);
        plain += light(l);
      }
    }
    return std::array<double, 5>{static_cast<double>(below) / (double{GRID} * GRID), (weights > 0.0) ? lit / weights : 0.0, plain / (double{GRID} * GRID),
                                 weights / (double{GRID} * GRID), lit / (double{GRID} * GRID)};
  };

  // The two-tone cube along a world direction: 2 where +y is its largest axis.
  const auto two_tone = [](const Vec3& world) { return (world.y >= std::abs(world.x) && world.y >= std::abs(world.z)) ? 2.0 : 1.0; };
  const auto mix = [](const Vec3& a, double x, const Vec3& b, double y) { return Vec3{a.x * x + b.x * y, a.y * x + b.y * y, a.z * x + b.z * y}; };
  const Vec3 up = {0.0, 1.0, 0.0};
  // `normal` bent toward the plane's by halving until its mirror stands `clearance` over the plane [NV: dxvk-remix math.slangh:528-599: 0.01, or
  // 0.98 of the eye's own height over it]: its share against the plane's, by which bent_by bends it.
  constexpr double AS_IT_CAME = 2.0;
  const auto kept_share = [&](const Vec3& normal, const Vec3& view) {
    const double clearance = std::min(0.98 * view.y, 0.01);
    const auto mirror_height = [&](const Vec3& n) { return 2.0 * Dot(n, view) * n.y - view.y; };
    if (mirror_height(normal) >= clearance) return AS_IT_CAME;
    double least = 0.0;
    double most = 1.0;
    for (int step = 0; step < 60; ++step) {
      const double half = 0.5 * (least + most);
      ((mirror_height(Normalize(mix(up, 1.0 - half, normal, half))) >= clearance) ? least : most) = half;
    }
    return least;
  };
  const auto bent_by = [&](const Vec3& normal, double share) { return (share == AS_IT_CAME) ? normal : Normalize(mix(up, 1.0 - share, normal, share)); };
  const auto bend = [&](const Vec3& normal, const Vec3& view) { return bent_by(normal, kept_share(normal, view)); };

  // ReflectPixel (parts 1, 2, 7, 10, 11, 17, 18, 26). Columns: roughness; rows: n.v. A patch a cell, on the ground (y 0) around the camera's
  // foot at the distance that gives its n.v, each at its own azimuth.
  const std::array<double, 6> roughnesses = {0.0, 0.25, 0.5, 0.75, 0.85, 1.0};
  const std::array<double, 7> view_cosines = {0.999, 0.7, 0.5, 0.3, 0.2, 0.1, 0.05};
  using Cells = std::array<std::array<double, 7>, 6>;  // [column][row]
  const uint32_t cell_width = WIDTH / static_cast<uint32_t>(roughnesses.size());
  const uint32_t cell_height = HEIGHT / static_cast<uint32_t>(view_cosines.size());
  const Vec3 camera = {0.0, CAMERA_HEIGHT, 0.0};
  const auto eye_from = [&](const std::array<float, 4>& at) { return Normalize({camera.x - at[0], camera.y - at[1], camera.z - at[2]}); };
  std::vector<std::array<float, 4>> positions(size_t{WIDTH} * HEIGHT);
  // Part 1: P(n.l > 0) a lobe [squared], in its two ways, and the second one's density.
  std::array<Cells, 2> above = {};
  std::array<Cells, 2> integrated = {};
  std::array<Cells, 2> density = {};
  std::array<Cells, 2> below = {};      // part 10: a draw's share below the horizon, the squared lobe's [bounded]
  std::array<Cells, 2> lobe_mean = {};  // part 11: the two-tone cube's mean over the lobe [squared]
  // Part 11: REBLUR's occlusion under the roof, 1 m up: t / (t + the range) of a ray that starts SurfaceOffset over the ground.
  constexpr double OCCLUSION_RANGE = 10.0;
  Cells roof_share = {};
  std::array<Cells, 2> over_plane = {};  // part 17: the lobe's share over the plane, by G2 / G1 [tilted across the view, else away from the eye]
  // Part 26's surfaces, and the light in doubles: the sum of G2 / G1 x Schlick's Fresnel at each draw's half vector over the draws, x the
  // many bounces [NV: RTXPT BxDF.hlsli:251-271, :305-307, her path tracer's; its alpha is the roughness squared]; a draw under the plane counts with nothing.
  constexpr size_t SURFACES = 8;
  constexpr size_t WATER = 7;
  const std::array<std::array<uint8_t, 4>, SURFACES> f0_codes = {{{0, 0, 0, 0}, {24, 24, 24, 0}, {59, 59, 59, 0}, {255, 255, 255, 0}, {230, 150, 40, 0}, {200, 0, 100, 0}, {128, 128, 128, 0}, {59, 59, 59, 255}}};
  const auto f0_of = [&](size_t surface, size_t channel) { return std::pow(f0_codes[surface][channel] / 255.0, 2.2); };
  const auto far_end = [&](size_t surface) { return std::min(1.0, 50.0 * f0_of(surface, 1)); };
  std::array<std::array<std::array<std::array<std::array<double, 3>, SURFACES>, 7>, 6>, 2> material_light = {};  // [tilted][column][row][surface][channel]
  // The same as the unified path tracer's surface has it, beside a grey matte colour: each part's many bounces by its own F0 and by what the
  // lobe itself loses (../tw_lobe_shares.hpp, vk_gltf_renderer's). Surface 6 is a half metal of a base colour of 0.61; 3 to 5 are whole ones.
  const std::array<double, SURFACES> matte_of = {0.4, 0.4, 0.4, 0.0, 0.0, 0.0, 0.4, 0.4};
  auto unified_light = material_light;
  // The ground's own normals, tilted 30 degrees away from the eye, and across the view.
  std::array<std::array<std::array<Vec3, 7>, 6>, 3> normal_of = {};
  side_by_side(roughnesses.size() * view_cosines.size(), [&](size_t cell) {
    const size_t column = cell % roughnesses.size();
    const size_t row = cell / roughnesses.size();
    const double azimuth = (column + 0.5) * 2.0 * PI / roughnesses.size() + row * 0.1;
    const Vec3 radial = {std::cos(azimuth), 0.0, std::sin(azimuth)};
    const Vec3 tangent = {-std::sin(azimuth), 0.0, std::cos(azimuth)};
    const double reach = CAMERA_HEIGHT * std::sqrt(1.0 / (view_cosines[row] * view_cosines[row]) - 1.0);
    for (uint32_t y = 0; y < cell_height; ++y) {
      for (uint32_t x = 0; x < cell_width; ++x) {
        const double a = (x - (cell_width - 1) * 0.5) * PATCH / cell_width;
        const double b = (y - (cell_height - 1) * 0.5) * PATCH / cell_height;
        const Vec3 at = {radial.x * reach + tangent.x * a + radial.x * b, 0.0, radial.z * reach + tangent.z * a + radial.z * b};
        const Vec3 to_camera = {camera.x - at.x, camera.y - at.y, camera.z - at.z};
        positions[(row * cell_height + y) * WIDTH + column * cell_width + x] = {static_cast<float>(at.x), 0.f, static_cast<float>(at.z), static_cast<float>(std::sqrt(Dot(to_camera, to_camera)))};
      }
    }
    const bool mirror = roughnesses[column] < 0.05;  // one ray: n.l = n.v
    const double squared_alpha = ReflectAlpha(roughnesses[column], true);
    for (int squared = 0; squared < 2; ++squared) {
      if (mirror) {
        above[squared][column][row] = integrated[squared][column][row] = density[squared][column][row] = 1.0;
        continue;
      }
      const double alpha = ReflectAlpha(roughnesses[column], squared != 0);
      above[squared][column][row] = above_horizon(alpha, view_cosines[row]);
      const std::array<double, 2> quadrature = above_horizon_quadrature(alpha, view_cosines[row]);
      integrated[squared][column][row] = quadrature[0];
      density[squared][column][row] = quadrature[1];
      // The whole cap's draws above the horizon, weighed by G2 / G1: what sum(weight x light) / (draws x E) has for its mean with either cap;
      // about the cell's view, horizontal along -radial.
      lobe_mean[squared][column][row] = cap_draws(alpha, view_cosines[row], false, [&](const Vec3& l) {
        return two_tone({-l.x * radial.x - l.y * radial.z, l.z, -l.x * radial.z + l.y * radial.x});
      })[1];
      below[squared][column][row] = cap_draws(squared_alpha, view_cosines[row], squared != 0, [](const Vec3&) { return 1.0; })[0];  // here [bounded]
    }
    if (roughnesses[column] > 0.75) {  // not traced
      const double height = 1.0 - (0.0029994224 + (0.001 * CAMERA_HEIGHT / view_cosines[row]));
      roof_share[column][row] = cap_draws(squared_alpha, view_cosines[row], true, [&](const Vec3& l) { return height / (height + (OCCLUSION_RANGE * l.z)); })[2];
    }
    const Vec3 view = mix(up, view_cosines[row], radial, -std::sqrt(1.0 - view_cosines[row] * view_cosines[row]));
    normal_of[0][column][row] = up;
    normal_of[1][column][row] = mix(up, std::cos(PI / 6.0), radial, std::sin(PI / 6.0));
    normal_of[2][column][row] = mix(up, std::cos(PI / 6.0), {-radial.z, 0.0, radial.x}, std::sin(PI / 6.0));
    for (size_t tilt = 0; tilt < normal_of.size(); ++tilt) {
      const Vec3 bent = bend(normal_of[tilt][column][row], view);
      const double n_dot_v = Dot(bent, view);
      const Vec3 x_axis = Normalize(mix(view, 1.0, bent, -n_dot_v));
      const Vec3 y_axis = Cross(bent, x_axis);
      const auto over = [&](const Vec3& l) { return (l.x * x_axis.y + l.y * y_axis.y + l.z * bent.y >= 0.0) ? 1.0 : 0.0; };
      const std::array<double, 5> draws = mirror ? std::array<double, 5>{0.0, 1.0, 1.0, 1.0, 1.0} : cap_draws(squared_alpha, n_dot_v, false, over);
      if (tilt != 0) over_plane[tilt - 1][column][row] = draws[1];
      if (tilt == 2) continue;
      const double lost = mirror ? 0.0 : std::lerp(0.2 * squared_alpha, (0.32 * squared_alpha) + (1.94 * squared_alpha * squared_alpha), n_dot_v);  // the many bounces' share before F0
      const double kept = draws[4];                   // the lobe over the plane
      double grazing = std::pow(1.0 - n_dot_v, 5.0);  // the same x (1 - v.h)^5
      if (!mirror) {
        const Vec3 local = {std::sqrt(1.0 - n_dot_v * n_dot_v), 0.0, n_dot_v};
        grazing = cap_draws(squared_alpha, n_dot_v, false, [&](const Vec3& l) { return over(l) * std::pow(1.0 - std::sqrt(0.5 * (1.0 + Dot(local, l))), 5.0); })[4];
      }
      for (size_t surface = 0; surface < SURFACES; ++surface) {
        for (size_t channel = 0; channel < 3; ++channel) {
          const double f0 = f0_of(surface, channel);
          material_light[tilt][column][row][surface][channel] = (f0 * kept + (far_end(surface) - f0) * grazing) * (1.0 + f0 * lost);
        }
        const std::array<double, 3> f0 = {f0_of(surface, 0), f0_of(surface, 1), f0_of(surface, 2)};
        const double metal = tw_lobe::MetalOf(matte_of[surface], std::sqrt((0.299 * f0[0] * f0[0]) + (0.587 * f0[1] * f0[1]) + (0.114 * f0[2] * f0[2])));
        const double single = mirror ? 1.0 : tw_lobe::SharesAt(roughnesses[column], n_dot_v).whole;
        // The light is `kept` x the Fresnel at 0 and `grazing` x what it rises by.
        const std::array<double, 3> facing = tw_lobe::Fresnel(f0, f0[1], metal, single, 1.0);
        const std::array<double, 3> rim = tw_lobe::Fresnel(f0, f0[1], metal, single, 0.0);
        for (size_t channel = 0; channel < 3; ++channel) unified_light[tilt][column][row][surface][channel] = (facing[channel] * kept) + ((rim[channel] - facing[channel]) * grazing);
      }
    }
  });
  // How far each pixel's normal is bent on the ground whose normals are tilted away from the eye (parts 18 and 26).
  std::vector<double> away_share(positions.size());
  side_by_side(cell_height * view_cosines.size(), [&](size_t y) {
    for (size_t x = 0; x < cell_width * roughnesses.size(); ++x) {
      const Vec3& tilted = normal_of[1][x / cell_width][y / cell_height];
      away_share[y * WIDTH + x] = kept_share(Normalize({static_cast<float>(tilted.x), static_cast<float>(tilted.y), static_cast<float>(tilted.z)}), eye_from(positions[y * WIDTH + x]));
    }
  });

  // Part 3's surfaces, as the shader normalizes their guide normals (float); its cubes' cosine mean, a stratified integral (512 x 512) at the five axis normals.
  std::vector<Vec3> surface_normals = {{1.0, 0.0, 0.0}, {-1.0, 0.0, 0.0}, {0.0, 0.0, 1.0}, {0.0, 1.0, 0.0}, {0.0, -1.0, 0.0}};
  for (const double tilt : {15.0, 30.0, 45.0, 60.0, 75.0}) {
    for (const double azimuth : {0.0, 30.0, 45.0, 60.0, 90.0}) {
      const double t = tilt * PI / 180.0;
      const double a = azimuth * PI / 180.0;
      surface_normals.push_back({std::sin(t) * std::cos(a), std::cos(t), std::sin(t) * std::sin(a)});
    }
  }
  std::vector<Vec3> shown_normals;
  for (const Vec3& n : surface_normals) {
    const std::array<float, 3> normal = {static_cast<float>(n.x), static_cast<float>(n.y), static_cast<float>(n.z)};
    const float length = std::sqrt(normal[0] * normal[0] + normal[1] * normal[1] + normal[2] * normal[2]);
    shown_normals.push_back({normal[0] / length, normal[1] / length, normal[2] / length});
  }
  // The cubes (+x, -x, +y, -y, +z, -z) a channel each, and their scale; Attila's y x 4 stretch on (texel 6's w 1).
  struct Cube {
    const char* name;
    std::array<std::array<double, 6>, 3> faces;
    double scale;
    bool control;  // every face the same: no quadrature error
  };
  const std::array<Cube, 4> cubes = {{
      {"harness (quality_mode.hpp)", {{{6, 6, 10, 2, 6, 6}, {6, 6, 10, 2, 6, 6}, {6, 6, 10, 2, 6, 6}}}, 1.44, false},
      {"uniform (CONTROL)", {{{6, 6, 6, 6, 6, 6}, {6, 6, 6, 6, 6, 6}, {6, 6, 6, 6, 6, 6}}}, 1.44, true},
      {"HARNESS_SKY", {{{0.5, 0.5, 0.4, 0.3, 0.5, 0.5}, {0.6, 0.6, 0.6, 0.25, 0.6, 0.6}, {0.8, 0.8, 1.2, 0.2, 0.8, 0.8}}}, 1.0, false},
      {"sun side (+x 8, -x 4)", {{{8, 4, 10, 2, 6, 6}, {8, 4, 10, 2, 6, 6}, {8, 4, 10, 2, 6, 6}}}, 1.44, false},
  }};
  std::array<std::array<double, 5>, 4> cosine_integral = {};  // [cube][normal], of its first channel
  static_assert(std::tuple_size_v<decltype(cosine_integral)> == std::tuple_size_v<decltype(cubes)>);
  side_by_side(cubes.size() * 5, [&](size_t one) {
    const auto& faces = cubes[one / 5].faces[0];
    const Vec3 n = shown_normals[one % 5];
    double integral = 0.0;
    const Vec3 helper_axis = (std::abs(n.y) < 0.9) ? Vec3{0.0, 1.0, 0.0} : Vec3{1.0, 0.0, 0.0};
    const Vec3 t = Normalize(Cross(helper_axis, n));
    const Vec3 b = Cross(n, t);
    for (int i = 0; i < 512; ++i) {
      for (int j = 0; j < 512; ++j) {
        const double radius = std::sqrt((i + 0.5) / 512.0);
        const double angle = 2.0 * PI * (j + 0.5) / 512.0;
        const double up = std::sqrt(1.0 - radius * radius);
        integral += CubeAt(faces, {t.x * radius * std::cos(angle) + b.x * radius * std::sin(angle) + n.x * up,
                                   t.y * radius * std::cos(angle) + b.y * radius * std::sin(angle) + n.y * up,
                                   t.z * radius * std::cos(angle) + b.z * radius * std::sin(angle) + n.z * up});
      }
    }
    cosine_integral[one / 5][one % 5] = integral / (512.0 * 512.0);
  });

  // Part 24's views, each an eye height, an azimuth, a mean and a spread of the waves.
  struct Waves {
    std::array<double, 2> mean;    // slopes
    std::array<double, 3> spread;  // the words' three, as the shader unpacks them
    Vec3 view;
  };
  // water_effects.hpp PatchWaterWidths' packing.
  const auto pack = [](const std::array<double, 2>& mean, double sx, double sz, double turn) {
    const double length = std::sqrt(1.0 + mean[0] * mean[0] + mean[1] * mean[1]);
    const auto part = [](double n) { return static_cast<uint32_t>(std::floor(n * 32767.0 + 32768.5)); };
    return std::array<uint32_t, 2>{part(mean[0] / length) | (part(mean[1] / length) << 16),
                                   std::min(static_cast<uint32_t>(sx * 4094.0 + 0.5), 2047u)
                                       | (std::min(static_cast<uint32_t>(std::max(turn * sz * 2046.0 + 1024.5, 0.0)), 2047u) << 11)
                                       | (std::min(static_cast<uint32_t>(std::sqrt(1.0 - turn * turn) * sz * 2046.0 + 0.5), 1023u) << 22)};
  };
  const auto unpack = [](const std::array<uint32_t, 2>& words, Waves* waves) {
    const double x = (static_cast<double>(words[0] & 0xFFFFu) - 32768.0) / 32767.0;
    const double z = (static_cast<double>(words[0] >> 16) - 32768.0) / 32767.0;
    const double y = std::sqrt(1.0 - x * x - z * z);
    waves->mean = {x / y, z / y};
    waves->spread = {(words[1] & 0x7FFu) / 4094.0, (static_cast<double>((words[1] >> 11) & 0x7FFu) - 1024.0) / 2046.0, (words[1] >> 22) / 2046.0};
  };
  constexpr std::array<double, 6> EYES = {0.3, 0.8, 2.3, 6.0, 20.0, 60.0};
  constexpr std::array<double, 4> AZIMUTHS = {0.0, 45.0, 90.0, 135.0};
  constexpr std::array<std::array<double, 2>, 6> MEANS = {{{0.0, 0.0}, {0.03, 0.0}, {-0.03, 0.0}, {0.08, 0.0}, {-0.08, 0.0}, {0.0, 0.05}}};  // along the view, across
  // Deviations along x and z and their correlation: a river with every wave lost in the pixel; a one-way tile, .06 and .19 turned by 30
  // degrees; a strongly correlated one; the floor; then for means that look away from the eye.
  const double one_way_xx = 0.75 * 0.0036 + 0.25 * 0.0361;
  const double one_way_zz = 0.25 * 0.0036 + 0.75 * 0.0361;
  const std::array<std::array<double, 3>, 6> SPREADS = {{{0.088, 0.081, 0.0},
                                                        {std::sqrt(one_way_xx), std::sqrt(one_way_zz), 0.4330127 * (0.0036 - 0.0361) / std::sqrt(one_way_xx * one_way_zz)},
                                                        {0.1, 0.1, 0.9},
                                                        {0.0032, 0.0032, 0.0},
                                                        {0.0032, 0.0032, 0.0},
                                                        {0.03, 0.03, 0.0}}};
  std::vector<Waves> views;
  std::vector<std::array<uint32_t, 2>> view_words;
  for (size_t spread = 0; spread < SPREADS.size(); ++spread) {
    for (size_t mean = 0; mean < ((spread < 4) ? MEANS.size() : 1u); ++mean) {
      for (const double azimuth : AZIMUTHS) {
        for (const double eye : EYES) {
          const std::array<double, 2> along = {std::cos(azimuth * PI / 180.0), std::sin(azimuth * PI / 180.0)};
          const std::array<double, 2> slopes = (spread < 4) ? MEANS[mean] : std::array{-0.2, 0.0};
          view_words.push_back(pack({slopes[0] * along[0] - slopes[1] * along[1], slopes[0] * along[1] + slopes[1] * along[0]}, SPREADS[spread][0],
                                    SPREADS[spread][1], SPREADS[spread][2]));
          Waves waves = {.view = {std::cos(eye * PI / 180.0) * along[0], std::sin(eye * PI / 180.0), std::cos(eye * PI / 180.0) * along[1]}};
          unpack(view_words.back(), &waves);
          views.push_back(waves);
        }
      }
    }
  }
  // The sky: red 1, green a bank of .2 up to 5 degrees, blue the bank with a black tower 6 degrees wide and 25 high in each mirrored
  // azimuth. The card and the sums read the same texels.
  constexpr uint32_t CUBE = 2048;
  std::vector<std::array<uint8_t, 4>> cube_texels(size_t{CUBE} * CUBE * 6);
  const auto face_direction = [](uint32_t face, double u, double v) {
    const std::array<Vec3, 6> directions = {{{1, -v, -u}, {-1, -v, u}, {u, 1, v}, {u, -1, -v}, {u, -v, 1}, {-u, -v, -1}}};
    return Normalize(directions[face]);
  };
  side_by_side(size_t{CUBE} * 6, [&](size_t line) {
    for (uint32_t x = 0; x < CUBE; ++x) {
      const Vec3 d = face_direction(static_cast<uint32_t>(line / CUBE), (x + 0.5) / CUBE * 2.0 - 1.0, (line % CUBE + 0.5) / CUBE * 2.0 - 1.0);
      const double height = std::asin(d.y) * 180.0 / PI;
      const double azimuth = std::atan2(-d.z, -d.x) * 180.0 / PI;  // of the view it mirrors
      const bool tower = height < 25.0 && std::ranges::any_of(AZIMUTHS, [&](double seen) { return std::abs(azimuth - seen) < 3.0; });
      const uint8_t bank = (height < 5.0) ? 51 : 255;
      cube_texels[line * CUBE + x] = {255, bank, tower ? uint8_t{0} : bank, 255};
    }
  });
  const auto sky_at = [&](const Vec3& d) {
    const std::array<double, 3> size = {std::abs(d.x), std::abs(d.y), std::abs(d.z)};
    const size_t axis = (size[1] >= size[0] && size[1] >= size[2]) ? 1 : ((size[0] >= size[2]) ? 0 : 2);
    const bool negative = (axis == 0 ? d.x : (axis == 1 ? d.y : d.z)) < 0.0;
    const std::array<std::array<double, 2>, 6> places = {{{-d.z, -d.y}, {d.z, -d.y}, {d.x, d.z}, {d.x, -d.z}, {d.x, -d.y}, {-d.x, -d.y}}};
    const size_t face = axis * 2 + (negative ? 1 : 0);
    const double x = std::clamp((places[face][0] / size[axis] + 1.0) * 0.5 * CUBE - 0.5, 0.0, CUBE - 1.001);
    const double y = std::clamp((places[face][1] / size[axis] + 1.0) * 0.5 * CUBE - 0.5, 0.0, CUBE - 1.001);
    const auto column = static_cast<size_t>(x);
    const auto line = static_cast<size_t>(y);
    std::array<double, 2> light = {};
    for (size_t corner = 0; corner < 4; ++corner) {
      const double weight = ((corner & 1) != 0 ? x - column : 1.0 - (x - column)) * ((corner & 2) != 0 ? y - line : 1.0 - (y - line));
      const auto& texel = cube_texels[(face * CUBE + line + (corner >> 1)) * CUBE + column + (corner & 1)];
      light[0] += weight * texel[1] / 255.0;
      light[1] += weight * texel[2] / 255.0;
    }
    return light;
  };
  // The plain sums: every facet of the slopes' own distribution, weighed by the area it shows, none below .001, mirrored, turned up at the
  // level water.
  std::vector<std::array<double, 2>> river_expected(views.size());
  side_by_side(views.size(), [&](size_t index) {
    const Waves& waves = views[index];
    constexpr int STEPS = 400;
    constexpr double REACH = 5.0;
    std::array<double, 2> light = {};
    double shown = 0.0;
    for (int i = 0; i < STEPS; ++i) {
      const double t = ((i + 0.5) / STEPS * 2.0 - 1.0) * REACH;
      for (int j = 0; j < STEPS; ++j) {
        const double u = ((j + 0.5) / STEPS * 2.0 - 1.0) * REACH;
        const Vec3 up = {waves.mean[0] + waves.spread[0] * t, 1.0, waves.mean[1] + waves.spread[1] * t + waves.spread[2] * u};
        const double weight = std::exp(-0.5 * (t * t + u * u)) * std::max(Dot(waves.view, up), 0.001);
        const Vec3 facet = Normalize(up);
        const double cosine = 2.0 * Dot(waves.view, facet);
        const auto sky = sky_at({cosine * facet.x - waves.view.x, std::abs(cosine * facet.y - waves.view.y), cosine * facet.z - waves.view.z});
        light[0] += weight * sky[0];
        light[1] += weight * sky[1];
        shown += weight;
      }
    }
    river_expected[index] = {light[0] / shown, light[1] / shown};
  });

  if (GetEnvironmentVariableW(L"RENODX_TW_TEST_ASK_CARD", nullptr, 0) != 0) {
    std::printf("-- the card: %s%s | 5 | 2\n", (argc > 4) ? "part " : "every part", (argc > 4) ? argv[4] : "");  // the caller takes the ticket and answers with a line
    std::fflush(stdout);
    if (std::getchar() == EOF) return 1;
  }

  // The GPU with inline ray tracing.
  ComPtr<ID3D12Device5> device;
  CHECK(SUCCEEDED(tw_test::CreateDevice(&device)));
  D3D12_FEATURE_DATA_D3D12_OPTIONS5 options5 = {};
  CHECK(SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS5, &options5, sizeof(options5))));
  CHECK(options5.RaytracingTier >= D3D12_RAYTRACING_TIER_1_1);
  ComPtr<ID3D12CommandQueue> queue;
  const D3D12_COMMAND_QUEUE_DESC queue_desc = {.Type = D3D12_COMMAND_LIST_TYPE_DIRECT};
  CHECK(SUCCEEDED(device->CreateCommandQueue(&queue_desc, IID_PPV_ARGS(&queue))));
  ComPtr<ID3D12CommandAllocator> allocator;
  CHECK(SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator))));
  ComPtr<ID3D12GraphicsCommandList4> list;
  CHECK(SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&list))));
  ComPtr<ID3D12Fence> fence;
  CHECK(SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))));
  uint64_t fence_value = 0;
  std::vector<ComPtr<ID3D12Resource>> staging;  // upload buffers kept until their copies ran
  // The list recorded so far run to its end, then a new one open.
  const auto execute = [&]() {
    std::fflush(stdout);
    list->Close();
    ID3D12CommandList* lists[] = {list.Get()};
    tw_test::EndIfAsked();
    queue->ExecuteCommandLists(1, lists);
    queue->Signal(fence.Get(), ++fence_value);
    tw_test::WaitForCard(fence.Get(), fence_value);
    staging.clear();
    allocator->Reset();
    list->Reset(allocator.Get(), nullptr);
    return device->GetDeviceRemovedReason() == S_OK;
  };

  tw_test::ResourcePool pool;
  const auto buffer = [&](uint64_t size, D3D12_HEAP_TYPE heap, D3D12_RESOURCE_STATES state, D3D12_RESOURCE_FLAGS flags) {
    if (heap != D3D12_HEAP_TYPE_DEFAULT) return pool.Buffer(device.Get(), size, heap);
    const D3D12_HEAP_PROPERTIES properties = {.Type = heap};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER,
                                      .Width = std::max<uint64_t>(size, 256),
                                      .Height = 1,
                                      .DepthOrArraySize = 1,
                                      .MipLevels = 1,
                                      .SampleDesc = {.Count = 1},
                                      .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR,
                                      .Flags = flags};
    ComPtr<ID3D12Resource> resource;
    device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr, IID_PPV_ARGS(&resource));
    return resource;
  };
  const auto upload = [&](const void* data, size_t size) {
    ComPtr<ID3D12Resource> resource = buffer(size, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
    void* mapped = nullptr;
    resource->Map(0, nullptr, &mapped);
    std::memcpy(mapped, data, size);
    resource->Unmap(0, nullptr);
    return resource;
  };
  // Textures share every state by promotion (simultaneous access): each list uses one write state of a texture at most.
  const auto texture = [&](uint32_t width, uint32_t height, DXGI_FORMAT format) {
    const D3D12_HEAP_PROPERTIES properties = {.Type = D3D12_HEAP_TYPE_DEFAULT};
    const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
                                      .Width = width,
                                      .Height = height,
                                      .DepthOrArraySize = 1,
                                      .MipLevels = 1,
                                      .Format = format,
                                      .SampleDesc = {.Count = 1},
                                      .Flags = D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS | D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS};
    ComPtr<ID3D12Resource> resource;
    device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&resource));
    return resource;
  };
  const auto fill = [&](ID3D12Resource* target, const void* data, uint32_t texel_size) {
    const D3D12_RESOURCE_DESC desc = target->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
    uint64_t total = 0;
    device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);
    staging.push_back(buffer(total, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE));
    void* mapped = nullptr;
    staging.back()->Map(0, nullptr, &mapped);
    for (uint32_t y = 0; y < desc.Height; ++y) {
      std::memcpy(static_cast<uint8_t*>(mapped) + y * footprint.Footprint.RowPitch, static_cast<const uint8_t*>(data) + y * desc.Width * texel_size, desc.Width * texel_size);
    }
    staging.back()->Unmap(0, nullptr);
    const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = target, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = 0};
    const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = staging.back().Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
  };
  // A texture's texels (texel_size bytes each, rows packed), after the work recorded so far.
  const auto read = [&](ID3D12Resource* source, uint32_t texel_size) {
    const D3D12_RESOURCE_DESC desc = source->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
    uint64_t total = 0;
    device->GetCopyableFootprints(&desc, 0, 1, 0, &footprint, nullptr, nullptr, &total);
    ComPtr<ID3D12Resource> readback = buffer(total, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
    const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = readback.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
    const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = source, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = 0};
    list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
    const size_t row_bytes = static_cast<size_t>(desc.Width) * texel_size;
    if (!execute()) return std::vector<uint8_t>(row_bytes * desc.Height);
    std::vector<uint8_t> texels;
    texels.reserve(row_bytes * desc.Height);  // not zeroed first
    void* mapped = nullptr;
    readback->Map(0, nullptr, &mapped);
    for (uint32_t y = 0; y < desc.Height; ++y) {
      const uint8_t* const row = static_cast<const uint8_t*>(mapped) + y * footprint.Footprint.RowPitch;
      texels.insert(texels.end(), row, row + row_bytes);
    }
    readback->Unmap(0, nullptr);
    return texels;
  };

  // Triangles of one kind: an instance with a BLAS and a record (its place in the scene) of its own.
  struct Shape {
    std::vector<std::array<float, 3>> triangles;
    D3D12_RAYTRACING_GEOMETRY_FLAGS flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
    UINT mask = 0x01;  // the solids', as rt_d3d12.hpp's
  };
  // Its BLASes and TLAS; `vertices`: every shape's, in order.
  struct Scene {
    ComPtr<ID3D12Resource> vertices;
    std::vector<ComPtr<ID3D12Resource>> blases;
    ComPtr<ID3D12Resource> instances;
    ComPtr<ID3D12Resource> tlas;
    ComPtr<ID3D12Resource> scratch;
  };
  const auto build_shapes = [&](const std::vector<Shape>& shapes) {
    Scene scene;
    std::vector<std::array<float, 3>> vertices;
    for (const Shape& shape : shapes) vertices.insert(vertices.end(), shape.triangles.begin(), shape.triangles.end());
    scene.vertices = upload(vertices.data(), vertices.size() * 12);
    std::vector<D3D12_RAYTRACING_GEOMETRY_DESC> geometries;
    std::vector<D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS> bottoms;
    std::vector<D3D12_RAYTRACING_INSTANCE_DESC> instances;
    geometries.reserve(shapes.size());  // the inputs point into it
    uint64_t scratch_size = 0;
    uint64_t first = 0;
    for (const Shape& shape : shapes) {
      geometries.push_back({.Type = D3D12_RAYTRACING_GEOMETRY_TYPE_TRIANGLES,
                            .Flags = shape.flags,
                            .Triangles = {.VertexFormat = DXGI_FORMAT_R32G32B32_FLOAT,
                                          .VertexCount = static_cast<UINT>(shape.triangles.size()),
                                          .VertexBuffer = {.StartAddress = scene.vertices->GetGPUVirtualAddress() + first * 12, .StrideInBytes = 12}}});
      first += shape.triangles.size();
      bottoms.push_back({.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL,
                         .NumDescs = 1,
                         .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
                         .pGeometryDescs = &geometries.back()});
      D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO sizes = {};
      device->GetRaytracingAccelerationStructurePrebuildInfo(&bottoms.back(), &sizes);
      scratch_size = std::max(scratch_size, sizes.ScratchDataSizeInBytes);
      scene.blases.push_back(buffer(sizes.ResultDataMaxSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE,
                                    D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS));
      D3D12_RAYTRACING_INSTANCE_DESC instance = {.InstanceID = static_cast<UINT>(instances.size()),
                                                 .InstanceMask = shape.mask,
                                                 .AccelerationStructure = scene.blases.back()->GetGPUVirtualAddress()};
      instance.Transform[0][0] = instance.Transform[1][1] = instance.Transform[2][2] = 1.f;
      instances.push_back(instance);
    }
    scene.instances = upload(instances.data(), instances.size() * sizeof(instances[0]));
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS top = {.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL,
                                                                .NumDescs = static_cast<UINT>(instances.size()),
                                                                .DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY,
                                                                .InstanceDescs = scene.instances->GetGPUVirtualAddress()};
    D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO top_sizes = {};
    device->GetRaytracingAccelerationStructurePrebuildInfo(&top, &top_sizes);
    scene.tlas = buffer(top_sizes.ResultDataMaxSizeInBytes, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE,
                        D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    scene.scratch = buffer(std::max(scratch_size, top_sizes.ScratchDataSizeInBytes), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                           D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
    const D3D12_RESOURCE_BARRIER built = {.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV};  // the BLASes and the scratch they share
    for (size_t shape = 0; shape < shapes.size(); ++shape) {
      const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC bottom_build = {.DestAccelerationStructureData = scene.blases[shape]->GetGPUVirtualAddress(),
                                                                               .Inputs = bottoms[shape],
                                                                               .ScratchAccelerationStructureData = scene.scratch->GetGPUVirtualAddress()};
      list->BuildRaytracingAccelerationStructure(&bottom_build, 0, nullptr);
      list->ResourceBarrier(1, &built);
    }
    const D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC top_build = {.DestAccelerationStructureData = scene.tlas->GetGPUVirtualAddress(),
                                                                          .Inputs = top,
                                                                          .ScratchAccelerationStructureData = scene.scratch->GetGPUVirtualAddress()};
    list->BuildRaytracingAccelerationStructure(&top_build, 0, nullptr);
    execute();
    return scene;
  };
  const auto build_scene = [&](const std::vector<std::array<float, 3>>& triangles) { return build_shapes({{.triangles = triangles}}); };
  // Two triangles of the quad around `centre` spanned by +-`u` and +-`v`.
  const auto quad = [](std::vector<std::array<float, 3>>* triangle_vertices, const Vec3& centre, const Vec3& u, const Vec3& v) {
    const auto corner = [&](double a, double b) {
      return std::array<float, 3>{static_cast<float>(centre.x + a * u.x + b * v.x), static_cast<float>(centre.y + a * u.y + b * v.y),
                                  static_cast<float>(centre.z + a * u.z + b * v.z)};
    };
    triangle_vertices->insert(triangle_vertices->end(), {corner(-1, -1), corner(1, -1), corner(1, 1), corner(-1, -1), corner(1, 1), corner(-1, 1)});
  };

  // A pass of the helper's: its shader `file` (dlaa_helper's) with `defines`, its bindings from its reflection; the named
  // ones bound to the given resources, the others null.
  struct Pass {
    ComPtr<ID3D12ShaderReflection> reflection;
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pipeline;
    ComPtr<ID3D12DescriptorHeap> heap;
    std::map<std::string, ComPtr<ID3D12Resource>> constants;  // by cbuffer name, persistently mapped upload buffers
    std::map<std::string, uint8_t*> mapped;
  };
  // `fault`: a planted fault, put into the helper's text as the compiler loads it (a Mutation of one file, or Edits); one that is not there once fails.
  const auto make_pass = [&](const wchar_t* file, const std::vector<std::wstring>& defines, Pass* pass, const Fault& fault = {}) {
    const auto& [mutation, edits, texts] = fault;
    const std::wstring path = std::wstring(repository.begin(), repository.end()) + L"\\src\\games\\twattila\\dlaa_helper\\" + file;
    ComPtr<IDxcBlobEncoding> source;
    if (FAILED(utils->LoadFile(path.c_str(), nullptr, &source))) return false;
    MutatedIncludes mutated(utils.Get(), include_files.Get(), mutation);
    if (mutation != nullptr && std::wstring_view(path).ends_with(mutation->file)) mutated.Replace(std::addressof(source));
    const auto has = [&](const wchar_t* define) { return std::ranges::find(defines, define) != defines.end(); };
    std::vector<LPCWSTR> arguments = {path.c_str(), L"-T", has(L"RT_HIT_MATERIALS") ? L"cs_6_6" : L"cs_6_5", L"-E", L"main", L"-O3"};
    // NVIDIA's headers where a build asks for them: build.ps1's copies.
    const std::wstring sdks = std::wstring(repository.begin(), repository.end()) + L"\\build\\downloads\\";
    const std::wstring rtxpt = sdks + L"rtxpt\\extracted\\RTXPT-303b408a\\Rtxpt\\Shaders";
    const std::wstring sharc = sdks + L"sharc\\extracted\\NVIDIA-RTX-SHARC-4e21b585\\include";
    if (has(L"PATH_FIREFLY")) arguments.insert(arguments.end(), {L"-I", rtxpt.c_str()});
    if (has(L"SHARC")) arguments.insert(arguments.end(), {L"-enable-16bit-types", L"-I", sharc.c_str()});
    for (const std::wstring& define : defines) arguments.insert(arguments.end(), {L"-D", define.c_str()});
    const DxcBuffer source_buffer = {.Ptr = source->GetBufferPointer(), .Size = source->GetBufferSize(), .Encoding = DXC_CP_ACP};
    ComPtr<IDxcResult> result;
    IDxcIncludeHandler* files = changes.Get();
    if (mutation != nullptr) files = &mutated;
    const ComPtr<tw_test::ChangedIncludes> changed_includes = Microsoft::WRL::Make<tw_test::ChangedIncludes>(utils.Get(), files, texts);
    if (!texts.empty()) files = changed_includes.Get();
    EditedIncludes edited(utils.Get(), files, edits);
    compiler->Compile(&source_buffer, arguments.data(), static_cast<UINT32>(arguments.size()), edits.empty() ? files : &edited, IID_PPV_ARGS(&result));
    if (mutation != nullptr && mutated.replaced == 0) {
      std::printf("FAIL: %ls is not read by %ls: no fault planted\n", mutation->file, file);
      std::exit(1);
    }
    if (!edited.AllFound()) {
      std::printf("a planted fault's text is not there once\n");
      return false;
    }
    HRESULT status = E_FAIL;
    result->GetStatus(&status);
    if (FAILED(status)) {
      ComPtr<IDxcBlobUtf8> errors;
      result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&errors), nullptr);
      std::printf("compile failed: %s\n", (errors != nullptr) ? errors->GetStringPointer() : "");
      return false;
    }
    ComPtr<IDxcBlob> object;
    ComPtr<IDxcBlob> reflection_blob;
    result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr);
    result->GetOutput(DXC_OUT_REFLECTION, IID_PPV_ARGS(&reflection_blob), nullptr);
    const DxcBuffer reflection_buffer = {.Ptr = reflection_blob->GetBufferPointer(), .Size = reflection_blob->GetBufferSize()};
    if (FAILED(utils->CreateReflection(&reflection_buffer, IID_PPV_ARGS(&pass->reflection)))) return false;
    D3D12_SHADER_DESC shader_desc = {};
    pass->reflection->GetDesc(&shader_desc);
    std::vector<D3D12_DESCRIPTOR_RANGE> ranges;
    std::vector<D3D12_STATIC_SAMPLER_DESC> samplers;
    UINT descriptors = 0;
    for (UINT index = 0; index < shader_desc.BoundResources; ++index) {
      D3D12_SHADER_INPUT_BIND_DESC bind = {};
      pass->reflection->GetResourceBindingDesc(index, &bind);
      if (bind.Type == D3D_SIT_SAMPLER) {
        samplers.push_back({.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR,
                            .AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
                            .AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
                            .AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP,
                            .MaxLOD = D3D12_FLOAT32_MAX,
                            .ShaderRegister = bind.BindPoint,
                            .RegisterSpace = bind.Space});
        continue;
      }
      D3D12_DESCRIPTOR_RANGE_TYPE type = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
      if (bind.Type == D3D_SIT_CBUFFER) type = D3D12_DESCRIPTOR_RANGE_TYPE_CBV;
      if (bind.Type == D3D_SIT_UAV_RWTYPED || bind.Type == D3D_SIT_UAV_RWSTRUCTURED || bind.Type == D3D_SIT_UAV_RWBYTEADDRESS) {
        type = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
      }
      ranges.push_back({.RangeType = type, .NumDescriptors = std::max(bind.BindCount, 1u), .BaseShaderRegister = bind.BindPoint,
                        .RegisterSpace = bind.Space, .OffsetInDescriptorsFromTableStart = descriptors});
      descriptors += std::max(bind.BindCount, 1u);
    }
    const D3D12_ROOT_PARAMETER table = {.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE,
                                        .DescriptorTable = {.NumDescriptorRanges = static_cast<UINT>(ranges.size()), .pDescriptorRanges = ranges.data()}};
    const D3D12_ROOT_SIGNATURE_DESC root_desc = {.NumParameters = 1, .pParameters = &table, .NumStaticSamplers = static_cast<UINT>(samplers.size()),
                                                 .pStaticSamplers = samplers.data()};
    ComPtr<ID3DBlob> serialized;
    ComPtr<ID3DBlob> root_errors;
    if (FAILED(D3D12SerializeRootSignature(&root_desc, D3D_ROOT_SIGNATURE_VERSION_1, &serialized, &root_errors))) return false;
    if (FAILED(tw_test::MakeRoot(device.Get(), {static_cast<const char*>(serialized->GetBufferPointer()), serialized->GetBufferSize()}, &pass->root))) return false;
    const D3D12_COMPUTE_PIPELINE_STATE_DESC pipeline_desc = {.pRootSignature = pass->root.Get(),
                                                             .CS = {.pShaderBytecode = object->GetBufferPointer(), .BytecodeLength = object->GetBufferSize()}};
    if (FAILED(tw_test::MakePipeline(device.Get(), pipeline_desc, &pass->pipeline))) return false;
    const D3D12_DESCRIPTOR_HEAP_DESC heap_desc = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = std::max(descriptors, 1u),
                                                  .Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    return SUCCEEDED(device->CreateDescriptorHeap(&heap_desc, IID_PPV_ARGS(&pass->heap)));
  };
  // The views: `bound` by name (a texture, or for an acceleration structure its TLAS; an array's elements all the same, or one by
  // one as name[0], name[1]), the rest null of their kind; the
  // cbuffers as zeros (set with set_constant). A `bound` name the shader does not have ends the test.
  const auto bind_pass = [&](Pass* pass, const std::map<std::string, ID3D12Resource*>& bound) {
    size_t matched = 0;
    D3D12_SHADER_DESC shader_desc = {};
    pass->reflection->GetDesc(&shader_desc);
    const UINT step = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    D3D12_CPU_DESCRIPTOR_HANDLE handle = pass->heap->GetCPUDescriptorHandleForHeapStart();
    for (UINT index = 0; index < shader_desc.BoundResources; ++index) {
      D3D12_SHADER_INPUT_BIND_DESC bind = {};
      pass->reflection->GetResourceBindingDesc(index, &bind);
      if (bind.Type == D3D_SIT_SAMPLER) continue;
      const bool one_by_one = bound.contains(bind.Name + std::string("[0]"));
      const auto found = bound.find(bind.Name + std::string(one_by_one ? "[0]" : ""));
      ID3D12Resource* resource = (found != bound.end()) ? found->second : nullptr;
      if (found != bound.end()) matched += one_by_one ? bind.BindCount : 1u;
      const UINT components = ((bind.uFlags & D3D_SIF_TEXTURE_COMPONENTS) >> 2) + 1;
      DXGI_FORMAT format = DXGI_FORMAT_R32G32B32A32_FLOAT;
      if (bind.ReturnType == D3D_RETURN_TYPE_UINT) {
        format = (components == 1) ? DXGI_FORMAT_R32_UINT : ((components == 2) ? DXGI_FORMAT_R32G32_UINT : DXGI_FORMAT_R32G32B32A32_UINT);
      } else if (bind.ReturnType == D3D_RETURN_TYPE_UNORM) {
        format = DXGI_FORMAT_R8_UNORM;
      } else if (components == 1) {
        format = DXGI_FORMAT_R32_FLOAT;
      } else if (components == 2) {
        format = DXGI_FORMAT_R32G32_FLOAT;
      }
      if (resource != nullptr && resource->GetDesc().Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D) format = resource->GetDesc().Format;
      for (UINT element = 0; element < std::max(bind.BindCount, 1u); ++element) {
        if (one_by_one) resource = bound.at(bind.Name + ("[" + std::to_string(element) + "]"));
        if (bind.Type == D3D_SIT_CBUFFER) {
          ID3D12ShaderReflectionConstantBuffer* cbuffer = pass->reflection->GetConstantBufferByName(bind.Name);
          D3D12_SHADER_BUFFER_DESC cbuffer_desc = {};
          cbuffer->GetDesc(&cbuffer_desc);
          const UINT size = (cbuffer_desc.Size + 255u) & ~255u;
          ComPtr<ID3D12Resource>& constants = pass->constants[bind.Name];
          constants = buffer(size, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_RESOURCE_FLAG_NONE);
          constants->Map(0, nullptr, reinterpret_cast<void**>(&pass->mapped[bind.Name]));
          std::memset(pass->mapped[bind.Name], 0, size);
          const D3D12_CONSTANT_BUFFER_VIEW_DESC view = {.BufferLocation = constants->GetGPUVirtualAddress(), .SizeInBytes = size};
          device->CreateConstantBufferView(&view, handle);
        } else if (bind.Type == D3D_SIT_RTACCELERATIONSTRUCTURE) {
          const D3D12_SHADER_RESOURCE_VIEW_DESC view = {.ViewDimension = D3D12_SRV_DIMENSION_RAYTRACING_ACCELERATION_STRUCTURE,
                                                        .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                        .RaytracingAccelerationStructure = {.Location = ((resource != nullptr) ? resource : bound.at("scene"))->GetGPUVirtualAddress()}};
          device->CreateShaderResourceView(nullptr, &view, handle);
        } else if (bind.Type == D3D_SIT_UAV_RWBYTEADDRESS) {
          const D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D12_UAV_DIMENSION_BUFFER,
                                                         .Buffer = {.NumElements = (resource != nullptr) ? static_cast<UINT>(resource->GetDesc().Width / 4) : 1u,
                                                                    .Flags = D3D12_BUFFER_UAV_FLAG_RAW}};
          device->CreateUnorderedAccessView(resource, nullptr, &view, handle);
        } else if (bind.Type == D3D_SIT_UAV_RWTYPED) {
          D3D12_UNORDERED_ACCESS_VIEW_DESC view = {.Format = format, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
          if (bind.Dimension == D3D_SRV_DIMENSION_BUFFER) {
            view.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
            view.Buffer.NumElements = (resource != nullptr) ? static_cast<UINT>(resource->GetDesc().Width / (components * 4)) : 1u;
          }
          device->CreateUnorderedAccessView(resource, nullptr, &view, handle);
        } else {
          D3D12_SHADER_RESOURCE_VIEW_DESC view = {.Format = format, .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                  .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING, .Texture2D = {.MipLevels = (resource != nullptr) ? UINT_MAX : 1u}};
          if (bind.Type == D3D_SIT_BYTEADDRESS) {
            // The path passes' position_pool: 36 bytes a triangle (rt_scene_data.hlsli), as a Scene's vertices.
            view.Format = DXGI_FORMAT_R32_TYPELESS;
            view.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
            view.Buffer = {.NumElements = (resource != nullptr) ? static_cast<UINT>(resource->GetDesc().Width / 4) : 1u,
                           .Flags = D3D12_BUFFER_SRV_FLAG_RAW};
          } else if (bind.Dimension == D3D_SRV_DIMENSION_BUFFER) {
            view.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
            view.Buffer = {.NumElements = (resource != nullptr) ? static_cast<UINT>(resource->GetDesc().Width / (components * 4)) : 1u};
            if (bind.Type == D3D_SIT_STRUCTURED && resource != nullptr) {
              view.Format = DXGI_FORMAT_UNKNOWN;
              view.Buffer = {.NumElements = static_cast<UINT>(resource->GetDesc().Width / bind.NumSamples), .StructureByteStride = bind.NumSamples};  // its stride
            }
          } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURE2DARRAY) {
            view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2DARRAY;
            view.Texture2DArray = {.MipLevels = 1, .ArraySize = 1};
          } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBE) {
            view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBE;
            view.TextureCube = {.MipLevels = 1};
          } else if (bind.Dimension == D3D_SRV_DIMENSION_TEXTURECUBEARRAY) {
            view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURECUBEARRAY;
            view.TextureCubeArray = {.MipLevels = 1, .NumCubes = 1};
          }
          device->CreateShaderResourceView(resource, &view, handle);
        }
        handle.ptr += step;
      }
    }
    if (matched != bound.size()) {
      std::printf("FAIL: %zu of %zu bound names in the pass:", matched, bound.size());
      for (const auto& [name, resource] : bound) {
        D3D12_SHADER_INPUT_BIND_DESC bind = {};
        if (FAILED(pass->reflection->GetResourceBindingDescByName(name.c_str(), &bind))) {
          std::printf(" %s", name.c_str());
        }
      }
      std::printf(" missing\n");
      std::exit(1);
    }
  };
  // A cbuffer variable by name (its bytes); a name the shader does not have ends the test.
  const auto set_constant = [](Pass* pass, const char* cbuffer, const char* name, const void* value, size_t size) {
    D3D12_SHADER_VARIABLE_DESC variable = {};
    if (FAILED(pass->reflection->GetConstantBufferByName(cbuffer)->GetVariableByName(name)->GetDesc(&variable)) || pass->mapped[cbuffer] == nullptr) {
      std::printf("FAIL: no %s.%s in the pass\n", cbuffer, name);
      std::exit(1);
    }
    std::memcpy(pass->mapped[cbuffer] + variable.StartOffset, value, std::min<size_t>(size, variable.Size));
  };
  const auto set_uint = [&](Pass* pass, const char* cbuffer, const char* name, uint32_t value) { set_constant(pass, cbuffer, name, &value, 4); };
  const auto set_float = [&](Pass* pass, const char* cbuffer, const char* name, float value) { set_constant(pass, cbuffer, name, &value, 4); };
  const auto dispatch = [&](Pass* pass, uint32_t width, uint32_t height) {
    ID3D12DescriptorHeap* heaps[] = {pass->heap.Get()};
    list->SetDescriptorHeaps(1, heaps);
    list->SetComputeRootSignature(pass->root.Get());
    list->SetPipelineState(pass->pipeline.Get());
    list->SetComputeRootDescriptorTable(0, pass->heap->GetGPUDescriptorHandleForHeapStart());
    list->Dispatch((width + 7) / 8, (height + 7) / 8, 1);
    return execute();
  };
  const auto half_at = [](const std::vector<uint8_t>& texels, size_t index) {
    uint16_t value;
    std::memcpy(&value, texels.data() + index * 2, 2);
    return static_cast<double>(DirectX::PackedVector::XMConvertHalfToFloat(value));
  };
  // A check's line: measured against today's and the exact value; `expected_now` / `exact` judged within `tolerance`.
  struct Verdict {
    bool now_holds = true;
    bool exact_holds = true;
  };
  const auto judge = [&](Verdict* verdict, const char* line, double measured, double now, double exact, double tolerance) {
    const bool now_ok = std::abs(measured - now) <= tolerance;
    const bool exact_ok = std::abs(measured - exact) <= tolerance;
    verdict->now_holds = verdict->now_holds && now_ok;
    verdict->exact_holds = verdict->exact_holds && exact_ok;
    std::printf("%s measured %.4f today %.4f exact %.4f (+-%.4f)%s%s\n", line, measured, now, exact, tolerance, now_ok ? "" : " [not today's]",
                exact_ok ? "" : " [not exact]");
  };
  // Each part: the expected set must hold everywhere, the other must fail somewhere (CONTROL).
  const auto conclude = [&](const char* part, const Verdict& verdict, bool other_must_fail) {
    const bool holds = expect_exact ? verdict.exact_holds : verdict.now_holds;
    const bool other = expect_exact ? verdict.now_holds : verdict.exact_holds;
    std::printf("%s %s: %s values hold %s; CONTROL the %s values %s\n", holds ? "PASS" : "FAIL", part, expect_exact ? "exact" : "today's",
                holds ? "everywhere" : "NOT everywhere", expect_exact ? "today's" : "exact", other ? "hold everywhere" : "fail somewhere");
    if (!holds || (other_must_fail && other)) ++failures;
  };

  if (asked_for({1, 2, 7, 10, 11, 17, 18, 24, 26})) {
    std::vector<std::array<float, 4>> normals(positions.size(), {0.f, 1.f, 0.f, 0.f});
    std::vector<float> roughness(positions.size());
    for (uint32_t y = 0; y < cell_height * view_cosines.size(); ++y) {
      for (uint32_t x = 0; x < cell_width * roughnesses.size(); ++x) roughness[size_t{y} * WIDTH + x] = static_cast<float>(roughnesses[x / cell_width]);
    }
    std::vector<std::array<float, 4>> sun(16, {0.f, 0.f, 0.f, 0.f});
    sun[1] = {static_cast<float>(camera.x), static_cast<float>(camera.y), static_cast<float>(camera.z), 1.f};
    ComPtr<ID3D12Resource> positions_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    ComPtr<ID3D12Resource> normals_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    ComPtr<ID3D12Resource> roughness_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT);
    ComPtr<ID3D12Resource> sun_texture = texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
    ComPtr<ID3D12Resource> meta_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16_FLOAT);  // the helper's format
    ComPtr<ID3D12Resource> accumulated_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT);
    fill(positions_texture.Get(), positions.data(), 16);
    fill(normals_texture.Get(), normals.data(), 16);
    fill(roughness_texture.Get(), roughness.data(), 4);
    fill(sun_texture.Get(), sun.data(), 16);
    CHECK(execute());
    // The open ground, and with a roof 1 m over it.
    std::vector<std::array<float, 3>> ground;
    quad(&ground, {0.0, 0.0, 0.0}, {5000.0, 0.0, 0.0}, {0.0, 0.0, 5000.0});
    std::vector<std::array<float, 3>> roofed = ground;
    quad(&roofed, {0.0, 1.0, 0.0}, {5000.0, 0.0, 0.0}, {0.0, 0.0, 5000.0});
    const Scene open_scene = build_scene(ground);
    const Scene roofed_scene = build_scene(roofed);

    for (int squared = 0; squared < 2; ++squared) {
      for (size_t column = 0; column < roughnesses.size(); ++column) {
        for (size_t row = 0; row < view_cosines.size(); ++row) {
          CHECK(std::abs(density[squared][column][row] - 1.0) < 1e-3 && std::abs(above[squared][column][row] - integrated[squared][column][row]) < 5e-4);
        }
      }
    }
    std::printf("expectations: Heitz 2018's sampler and the GGX quadrature agree within 5e-4 at every cell; densities 1 within 1e-3\n");

    Pass reflect;
    CHECK(make_pass(L"rt_path.cs_6_5.hlsl", {L"REFLECT"}, &reflect));
    constexpr uint32_t PATH_REFLECTIONS = 2u;
    constexpr uint32_t PATH_SPECULAR_OCCLUSION = 4u;
    constexpr uint32_t PATH_GUIDES = 64u;
    constexpr uint32_t PATH_SQUARED_LOBE = 536870912u;
    Verdict open_verdict;
    Verdict roof_verdict;
    for (int run = 0; run < 4; ++run) {
      const bool roof = run >= 2;
      const bool squared = (run & 1) != 0;
      bind_pass(&reflect, {{"scene", (roof ? roofed_scene : open_scene).tlas.Get()},
                           {"position_pool", (roof ? roofed_scene : open_scene).vertices.Get()},
                           {"positions", positions_texture.Get()},
                           {"sun", sun_texture.Get()},
                           {"guide_normals", normals_texture.Get()},
                           {"guide_roughness", roughness_texture.Get()},
                           {"specular_meta", meta_texture.Get()},
                           {"specular_accumulated", accumulated_texture.Get()}});
      set_uint(&reflect, "Settings", "width", WIDTH);
      set_uint(&reflect, "Settings", "height", HEIGHT);
      set_uint(&reflect, "Paths", "path_flags", PATH_GUIDES | PATH_SPECULAR_OCCLUSION | (roof ? PATH_REFLECTIONS : 0u) | (squared ? PATH_SQUARED_LOBE : 0u));
      set_uint(&reflect, "Paths", "path_samples", SO_SAMPLES);
      set_uint(&reflect, "Paths", "path_bounces", 0);
      set_float(&reflect, "Paths", "bounce_range", 10.f);
      // The harness's 10 m open; under the roof every ray up meets it.
      set_float(&reflect, "Paths", "reflection_range", roof ? 1.0e4f : 10.f);
      std::array<std::array<Stats, 7>, 6> cells = {};
      for (uint32_t frame = 1; frame <= SO_FRAMES; ++frame) {
        set_uint(&reflect, "Settings", "frame", frame);
        CHECK(dispatch(&reflect, WIDTH, HEIGHT));
        const std::vector<uint8_t> meta = read(meta_texture.Get(), 4);
        const std::vector<uint8_t> accumulated = read(accumulated_texture.Get(), 8);
        side_by_side(roughnesses.size() * view_cosines.size(), [&](size_t cell) {
          const size_t column = cell % roughnesses.size();
          const size_t row = cell / roughnesses.size();
          // Traced (roughness <= 0.75 with reflections): the share that met a surface; else the open share.
          const bool traced = roof && roughnesses[column] <= 0.75;
          Stats sums = cells[column][row];
          for (size_t y = row * cell_height + 1; y < (row + 1) * cell_height - 1; ++y) {
            for (size_t x = column * cell_width + 1; x < (column + 1) * cell_width - 1; ++x) {
              const size_t index = y * WIDTH + x;
              sums.Add(traced ? half_at(accumulated, index * 4 + 3) : half_at(meta, index * 2));
            }
          }
          cells[column][row] = sums;
        });
      }
      for (size_t column = 0; column < roughnesses.size(); ++column) {
        for (size_t row = 0; row < view_cosines.size(); ++row) {
          const bool traced = roof && roughnesses[column] <= 0.75;
          const double p = above[squared ? 1 : 0][column][row];
          char line[160];
          std::snprintf(line, sizeof(line), "%s %s lobe r %.2f n.v %.3f alpha %.4f %s:", roof ? "roof" : "open", squared ? "squared" : "default",
                        roughnesses[column], view_cosines[row], (roughnesses[column] < 0.05) ? 0.0 : ReflectAlpha(roughnesses[column], squared),
                        traced ? "share met" : "specular occlusion");
          const double tolerance = 4.0 * cells[column][row].Error() + 1e-3;
          if (!roof) {
            judge(&open_verdict, line, cells[column][row].Mean(), p, 1.0, tolerance);
          } else if (traced) {
            judge(&roof_verdict, line, cells[column][row].Mean(), p, 1.0, tolerance);
          } else {
            // CONTROL: under the roof nothing is open, today and exact.
            Verdict control;
            judge(&control, line, cells[column][row].Mean(), 0.0, 0.0, tolerance);
            if (!control.now_holds) ++failures;
          }
        }
      }
    }
    conclude("1 specular occlusion on the open ground", open_verdict, true);
    conclude("2 the reflections' share under a roof", roof_verdict, true);

    // 7: one frame a run: 8 rays and 1 under the roof, 8 on the open ground; then 8 under the roof with each control, which must
    // fail: 0 from a lobe's roughness of 0.25 on though rays were traced, 65504 above the limit though none were.
    {
      constexpr uint32_t PATH_RAW = 512u;
      constexpr uint32_t PATH_NRD = 268435456u;
      constexpr float SKY_HIT_DISTANCE = 65504.f;
      ComPtr<ID3D12Resource> hit_distance_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT);
      ComPtr<ID3D12Resource> nrd_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
      Pass reflect_by_roughness;
      CHECK(make_pass(L"rt_path.cs_6_5.hlsl", {L"REFLECT", L"CONTROL_RR_DISTANCE_BY_ROUGHNESS"}, &reflect_by_roughness));
      Pass reflect_no_ray_far;
      CHECK(make_pass(L"rt_path.cs_6_5.hlsl", {L"REFLECT", L"CONTROL_RR_DISTANCE_NO_RAY_FAR"}, &reflect_no_ray_far));
      size_t texels = 0;
      size_t untraced = 0;
      std::array<size_t, 3> wrong = {};  // the shipped form's, each control's
      std::array<Stats, 2> distances = {};  // under the roof: 8 rays, 1 ray
      for (int run = 0; run < 5; ++run) {
        const Scene& scene = (run == 2) ? open_scene : roofed_scene;
        Pass* pass = (run == 3) ? &reflect_by_roughness : (run == 4) ? &reflect_no_ray_far : &reflect;
        bind_pass(pass, {{"scene", scene.tlas.Get()},
                         {"position_pool", scene.vertices.Get()},
                         {"positions", positions_texture.Get()},
                         {"sun", sun_texture.Get()},
                         {"guide_normals", normals_texture.Get()},
                         {"guide_roughness", roughness_texture.Get()},
                         {"specular_hit_distance", hit_distance_texture.Get()},
                         {"nrd_reflection", nrd_texture.Get()}});
        set_uint(pass, "Settings", "width", WIDTH);
        set_uint(pass, "Settings", "height", HEIGHT);
        set_uint(pass, "Settings", "frame", 1);
        set_uint(pass, "Paths", "path_flags", PATH_GUIDES | PATH_REFLECTIONS | PATH_RAW | PATH_NRD);
        set_uint(pass, "Paths", "path_samples", (run == 1) ? 1 : SO_SAMPLES);
        set_float(pass, "Paths", "bounce_range", 10.f);
        set_float(pass, "Paths", "reflection_range", 1.0e4f);
        CHECK(dispatch(pass, WIDTH, HEIGHT));
        const std::vector<uint8_t> raw = read(hit_distance_texture.Get(), 4);
        const std::vector<uint8_t> nrd = read(nrd_texture.Get(), 16);
        for (uint32_t y = 0; y < HEIGHT; ++y) {
          for (uint32_t x = 0; x < WIDTH; ++x) {
            if (x / cell_width >= roughnesses.size() || y / cell_height >= view_cosines.size()) continue;
            const double column_roughness = roughnesses[x / cell_width];
            if (column_roughness < 0.05) continue;  // a mirror's one ray
            const bool traced = column_roughness <= 0.75;
            float distance = 0.f;
            float nearest = 0.f;
            std::memcpy(&distance, raw.data() + (size_t{y} * WIDTH + x) * 4, 4);
            std::memcpy(&nearest, nrd.data() + (size_t{y} * WIDTH + x) * 16 + 12, 4);
            const bool none_left = traced && nearest == 0.f;  // every draw fell below the horizon: 0 in both
            wrong[std::max(run - 2, 0)] += (distance != ((!traced || none_left) ? 0.f : (run == 2) ? SKY_HIT_DISTANCE : nearest)) ? 1 : 0;
            if (run > 2) continue;
            ++(traced ? texels : untraced);
            if (run < 2 && traced && !none_left && distance < SKY_HIT_DISTANCE) distances[run].Add(distance);
          }
        }
      }
      const bool apart = distances[0].Mean() < 0.9 * distances[1].Mean();
      const bool holds = wrong[0] == 0 && apart && untraced > 1000;
      std::printf("%s 7 Ray Reconstruction's hit distance: %zu of %zu traced and %zu untraced texels not the nearest hit (65504 without one; 0 where none "
                  "were traced); means under the roof %.3f m with 8 rays, %.3f m with 1%s\n", holds ? "PASS" : "FAIL", wrong[0], texels, untraced,
                  distances[0].Mean(), distances[1].Mean(), apart ? "" : " (no case: the nearest of 8 is not nearer)");
      std::printf("%s 7 CONTROL CONTROL_RR_DISTANCE_BY_ROUGHNESS: %zu texels off\n", wrong[1] > 1000 ? "PASS" : "FAIL", wrong[1]);
      std::printf("%s 7 CONTROL CONTROL_RR_DISTANCE_NO_RAY_FAR: %zu texels off\n", wrong[2] > 1000 ? "PASS" : "FAIL", wrong[2]);
      if (!holds) ++failures;
      if (wrong[1] <= 1000 || wrong[2] <= 1000) ++failures;

      // ReSTIR GI's reservoir at each pixel: a lit surface 0.5 m straight up, facing down (the roof is 1 m up). The squared
      // lobe, whose reuse starts below roughness 0.5 (REFLECT_REUSE_ALPHA 0.09).
      constexpr uint32_t PATH_REFLECT_REUSE = 4194304u;
      ComPtr<ID3D12Resource> origins_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
      ComPtr<ID3D12Resource> samples_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
      ComPtr<ID3D12Resource> data_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_UINT);
      {
        std::vector<std::array<float, 4>> origins(positions.size());
        std::vector<std::array<float, 4>> samples(positions.size());
        for (size_t index = 0; index < positions.size(); ++index) {
          origins[index] = {positions[index][0], 0.001f, positions[index][2], positions[index][3]};
          samples[index] = {positions[index][0], 0.5f, positions[index][2], 1.f};  // W 1
        }
        fill(origins_texture.Get(), origins.data(), 16);
        fill(samples_texture.Get(), samples.data(), 16);
      }
      // Light 1 (halves), M 1, the normals down and up (octahedral).
      fill(data_texture.Get(), std::vector<std::array<uint32_t, 4>>(positions.size(), {0x3C003C00u, 0x3C00u | (1u << 16), 0x80010000u, 0x7FFF0000u}).data(), 16);
      CHECK(execute());
      Pass reflect_control;
      CHECK(make_pass(L"rt_path.cs_6_5.hlsl", {L"REFLECT", L"CONTROL_REFLECT_REUSE_DISTANCE"}, &reflect_control));
      std::vector<uint8_t> own_raw;  // the run without Reflection Reuse
      std::vector<uint8_t> own_nrd;
      // Under the roof: without, with, the control; on the open ground: without, with.
      for (int run = 0; run < 5; ++run) {
        const bool open = run > 2;
        const bool own = run == 0 || run == 3;
        const Scene& scene = open ? open_scene : roofed_scene;
        Pass* pass = (run == 2) ? &reflect_control : &reflect;
        bind_pass(pass, {{"scene", scene.tlas.Get()},
                         {"position_pool", scene.vertices.Get()},
                         {"positions", positions_texture.Get()},
                         {"sun", sun_texture.Get()},
                         {"guide_normals", normals_texture.Get()},
                         {"guide_roughness", roughness_texture.Get()},
                         {"surface_origins", origins_texture.Get()},
                         {"reuse_samples", samples_texture.Get()},
                         {"reuse_data", data_texture.Get()},
                         {"specular_hit_distance", hit_distance_texture.Get()},
                         {"nrd_reflection", nrd_texture.Get()}});
        set_uint(pass, "Settings", "width", WIDTH);
        set_uint(pass, "Settings", "height", HEIGHT);
        set_uint(pass, "Settings", "frame", 1);
        set_uint(pass, "Paths", "path_flags", PATH_GUIDES | PATH_REFLECTIONS | PATH_RAW | PATH_NRD | PATH_SQUARED_LOBE | (own ? 0u : PATH_REFLECT_REUSE));
        set_uint(pass, "Paths", "path_samples", SO_SAMPLES);
        set_uint(pass, "Paths", "bounce_width", WIDTH);
        set_uint(pass, "Paths", "bounce_height", HEIGHT);
        set_uint(pass, "Paths", "bounce_scale", 1);
        set_float(pass, "Paths", "bounce_range", 10.f);
        set_float(pass, "Paths", "sky_range", 10.f);
        set_float(pass, "Paths", "reflection_range", 1.0e4f);
        CHECK(dispatch(pass, WIDTH, HEIGHT));
        const std::vector<uint8_t> raw = read(hit_distance_texture.Get(), 4);
        const std::vector<uint8_t> nrd = read(nrd_texture.Get(), 16);
        if (own) {
          own_raw = raw;
          own_nrd = nrd;
          continue;
        }
        size_t lobes = 0;   // texels whose lobe takes the reservoir
        size_t joined = 0;  // and that show its light
        size_t raw_wrong = 0;
        size_t nrd_wrong = 0;
        size_t met = 0;  // a distance that is not the sky's: some texels' under the roof, none on the open ground
        for (uint32_t y = 0; y < HEIGHT; ++y) {
          for (uint32_t x = 0; x < WIDTH; ++x) {
            if (x / cell_width >= roughnesses.size() || y / cell_height >= view_cosines.size()) continue;
            const double column_roughness = roughnesses[x / cell_width];
            const size_t index = size_t{y} * WIDTH + x;
            lobes += (column_roughness >= 0.5 && column_roughness <= 0.75) ? 1 : 0;
            float distance = 0.f;
            std::memcpy(&distance, raw.data() + index * 4, 4);
            met += (distance != ((column_roughness > 0.75) ? 0.f : SKY_HIT_DISTANCE)) ? 1 : 0;  // 0: no ray is sent there
            joined += (std::memcmp(nrd.data() + index * 16, own_nrd.data() + index * 16, 12) != 0) ? 1 : 0;
            raw_wrong += (std::memcmp(raw.data() + index * 4, own_raw.data() + index * 4, 4) != 0) ? 1 : 0;
            nrd_wrong += (std::memcmp(nrd.data() + index * 16 + 12, own_nrd.data() + index * 16 + 12, 4) != 0) ? 1 : 0;
          }
        }
        const bool control = run == 2;
        const size_t expected = control ? joined : 0;
        const bool holds = lobes > 0 && joined == lobes && raw_wrong == expected && nrd_wrong == expected && (met == 0) == open;
        std::printf("%s 7 the reservoir's distance%s%s: its light joined at %zu of %zu texels; not the rays' nearest: %zu of Ray Reconstruction's, %zu of "
                    "NRD's (%s); %zu met a surface\n", holds ? "PASS" : "FAIL", open ? " on the open ground" : " under the roof",
                    control ? " CONTROL CONTROL_REFLECT_REUSE_DISTANCE" : "", joined, lobes, raw_wrong, nrd_wrong,
                    control ? "the old form's: all that joined" : "fixed: 0", met);
        if (!holds) ++failures;
      }

      // 10: each run 1 sample, the squared lobe, the whole form's build (REFLECT_WHOLE_FORM); without PATH_REFLECT_WHOLE (the
      // history's form), the samples as they come, the mutant, the samples over another last frame; the open ground
      // (occlusion alone) and the roof (reflections, occlusion above roughness 0.75, the reservoir). The occlusion as a host
      // with the bit shares it: R16_FLOAT (u96).
      constexpr uint32_t PATH_REFLECT_WHOLE = 2048u;
      ComPtr<ID3D12Resource> reflection_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT);
      ComPtr<ID3D12Resource> open_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16_FLOAT);
      // The lobes' mean weight (t20): the split's shares are over the draws x it too (Y12).
      namespace lobe_weight = twattila::dlaa_helper::lobe_weight;
      ComPtr<ID3D12Resource> table_texture = texture(lobe_weight::SIZE, lobe_weight::SIZE, DXGI_FORMAT_R16G16_UNORM);
      fill(table_texture.Get(), lobe_weight::TEXELS.data(), 4);
      // What the last frame left everywhere: halves of 0.25 (0x3400); the other last frame: halves of 1 (0x3C00), an open
      // share of 0.75 (0x3A00).
      const std::array<std::vector<std::array<uint16_t, 4>>, 2> old_light = {
          std::vector<std::array<uint16_t, 4>>(positions.size(), {0x3400, 0x3400, 0x3400, 0x3400}),
          std::vector<std::array<uint16_t, 4>>(positions.size(), {0x3C00, 0x3C00, 0x3C00, 0x3C00})};
      const std::vector<std::array<uint16_t, 2>> old_meta(positions.size(), {0x3400, 0x3400});
      const std::array<std::vector<uint16_t>, 2> old_open = {std::vector<uint16_t>(positions.size(), 0x3400),
                                                              std::vector<uint16_t>(positions.size(), 0x3A00)};
      Pass reflect_whole;
      Pass reflect_mutant;
      CHECK(make_pass(L"rt_path.cs_6_5.hlsl", {L"REFLECT", L"REFLECT_WHOLE_FORM"}, &reflect_whole));
      // The mutant's second fault: 65504 for Ray Reconstruction where no ray left, as before 12-23.
      CHECK(make_pass(L"rt_path.cs_6_5.hlsl", {L"REFLECT", L"REFLECT_WHOLE_FORM", L"MUTANT_REFLECT_WHOLE_SKY", L"CONTROL_RR_DISTANCE_NO_RAY_FAR"}, &reflect_mutant));
      // R-2322 Y13: the base build carries none of the whole form's outputs and inputs (its code compiled out), its twin all.
      {
        size_t base_has = 0;
        size_t whole_has = 0;
        for (const char* name : {"reflection", "specular_occlusion", "specular_open", "environment", "reflect_lobe_weight"}) {
          D3D12_SHADER_INPUT_BIND_DESC bind = {};
          base_has += SUCCEEDED(reflect.reflection->GetResourceBindingDescByName(name, &bind)) ? 1 : 0;
          whole_has += SUCCEEDED(reflect_whole.reflection->GetResourceBindingDescByName(name, &bind)) ? 1 : 0;
        }
        const bool apart = base_has == 0 && whole_has == 5;
        std::printf("%s 10 the builds: the base's has %zu of the whole form's 5 resources (reflection, specular_occlusion, specular_open, "
                    "environment, reflect_lobe_weight), REFLECT_WHOLE_FORM's %zu\n",
                    apart ? "PASS" : "FAIL", base_has, whole_has);
        if (!apart) ++failures;
      }
      // Under the roof every kept ray meets it: a traced pixel whose hit distance is the sky's had its draw below the
      // horizon. Its share a cell (`below`): the bounded cap's (NVIDIA's one draw); CONTROL the whole cap's must miss somewhere.
      for (const bool roof : {false, true}) {
        std::vector<uint8_t> first_light;
        std::vector<uint8_t> first_open;
        std::vector<uint8_t> first_distance;
        for (int run = 0; run < 4; ++run) {
          const Scene& scene = roof ? roofed_scene : open_scene;
          Pass* pass = (run == 2) ? &reflect_mutant : &reflect_whole;
          const size_t last = (run == 3) ? 1 : 0;
          fill(reflection_texture.Get(), old_light[last].data(), 8);
          fill(accumulated_texture.Get(), old_light[0].data(), 8);
          fill(meta_texture.Get(), old_meta.data(), 4);
          fill(open_texture.Get(), old_open[last].data(), 2);
          CHECK(execute());
          bind_pass(pass, {{"scene", scene.tlas.Get()},
                           {"position_pool", scene.vertices.Get()},
                           {"positions", positions_texture.Get()},
                           {"sun", sun_texture.Get()},
                           {"guide_normals", normals_texture.Get()},
                           {"guide_roughness", roughness_texture.Get()},
                           {"surface_origins", origins_texture.Get()},
                           {"reuse_samples", samples_texture.Get()},
                           {"reuse_data", data_texture.Get()},
                           {"specular_hit_distance", hit_distance_texture.Get()},
                           {"specular_accumulated", accumulated_texture.Get()},
                           {"specular_meta", meta_texture.Get()},
                           {"reflection", reflection_texture.Get()},
                           {"specular_open", open_texture.Get()},
                           {"reflect_lobe_weight", table_texture.Get()}});
          set_uint(pass, "Settings", "width", WIDTH);
          set_uint(pass, "Settings", "height", HEIGHT);
          set_uint(pass, "Settings", "frame", 1);
          set_uint(pass, "Paths", "path_flags",
                   PATH_GUIDES | PATH_SPECULAR_OCCLUSION | PATH_RAW | PATH_SQUARED_LOBE | (roof ? (PATH_REFLECTIONS | PATH_REFLECT_REUSE) : 0u)
                       | ((run != 0) ? PATH_REFLECT_WHOLE : 0u));
          set_uint(pass, "Paths", "path_samples", 1);
          set_uint(pass, "Paths", "bounce_width", WIDTH);
          set_uint(pass, "Paths", "bounce_height", HEIGHT);
          set_uint(pass, "Paths", "bounce_scale", 1);
          set_float(pass, "Paths", "bounce_range", 10.f);
          set_float(pass, "Paths", "sky_range", 10.f);
          set_float(pass, "Paths", "reflection_range", roof ? 1.0e4f : 10.f);
          CHECK(dispatch(pass, WIDTH, HEIGHT));
          const std::vector<uint8_t> light = read(reflection_texture.Get(), 8);
          const std::vector<uint8_t> open = read(open_texture.Get(), 2);
          const std::vector<uint8_t> accumulated = read(accumulated_texture.Get(), 8);
          const std::vector<uint8_t> meta = read(meta_texture.Get(), 4);
          const std::vector<uint8_t> distance = read(hit_distance_texture.Get(), 4);
          const char* place = roof ? "under the roof" : "on the open ground";
          if (run == 0) {
            // The history's form leaves both outputs to the filter after it.
            const bool untouched = std::memcmp(light.data(), old_light[0].data(), light.size()) == 0
                                   && std::memcmp(open.data(), old_open[0].data(), open.size()) == 0;
            std::printf("%s 10 %s, without PATH_REFLECT_WHOLE: the pass leaves both outputs alone%s\n", untouched ? "PASS" : "FAIL", place,
                        untouched ? "" : " (NOT)");
            if (!untouched) ++failures;
            continue;
          }
          if (run == 3) {
            // Nothing of the last frame in them: the same outputs over another one.
            const bool same = light == first_light && open == first_open && distance == first_distance;
            std::printf("%s 10 %s: the outputs bit for bit the same over another last frame%s\n", same ? "PASS" : "FAIL", place, same ? "" : " (NOT)");
            if (!same) ++failures;
            continue;
          }
          if (run == 1) {
            first_light = light;
            first_open = open;
            first_distance = distance;
          }
          size_t lit = 0;  // surfaces whose light is not 0
          size_t sky = 0;  // pixels of no surface
          size_t sky_wrong = 0;
          std::array<std::array<Stats, 7>, 6> none = {};    // under the roof, traced cells: 1 where no ray left (Ray Reconstruction's distance 0)
          std::array<std::array<Stats, 7>, 6> shares = {};  // traced cells: the share that met; the rest: the open share
          for (uint32_t y = 0; y < HEIGHT; ++y) {
            for (uint32_t x = 0; x < WIDTH; ++x) {
              const size_t index = size_t{y} * WIDTH + x;
              if (positions[index][3] <= 0.f) {
                ++sky;
                sky_wrong += (half_at(light, index * 4) != 0.0 || half_at(light, index * 4 + 1) != 0.0 || half_at(light, index * 4 + 2) != 0.0
                              || half_at(light, index * 4 + 3) != 0.0 || half_at(open, index) != 1.0)
                                 ? 1
                                 : 0;
                continue;
              }
              lit += (half_at(light, index * 4) > 0.0) ? 1 : 0;
              if (x % cell_width == 0 || x % cell_width == cell_width - 1 || y % cell_height == 0 || y % cell_height == cell_height - 1) continue;
              if (x / cell_width >= roughnesses.size() || y / cell_height >= view_cosines.size()) continue;
              const bool traced = roof && roughnesses[x / cell_width] <= 0.75;
              shares[x / cell_width][y / cell_height].Add(traced ? half_at(light, index * 4 + 3) : half_at(open, index));
              if (traced) {
                float nearest = 0.f;
                std::memcpy(&nearest, distance.data() + index * 4, 4);
                none[x / cell_width][y / cell_height].Add((nearest == 0.f) ? 1.0 : 0.0);
              }
            }
          }
          const bool history_untouched = std::memcmp(accumulated.data(), old_light[0].data(), accumulated.size()) == 0
                                         && std::memcmp(meta.data(), old_meta.data(), meta.size()) == 0;
          const bool mutant = run == 2;
          bool bounded_holds = true;
          bool whole_holds = true;
          double worst = -1.0;
          size_t worst_column = 0;
          size_t worst_row = 0;
          // R-2322 Y12: the shares' means are the lobe's (over the draws x the mean weight, a draw below the horizon 0): under
          // the roof the share that met 1, the open share 0; on the open ground the open share 1. CONTROL today's (before Y12:
          // over the kept draws, a pixel without one open) under the roof 1 - P(below) and P(below): must miss somewhere.
          bool exact_holds = true;
          bool today_holds = true;
          double value_worst = -1.0;
          size_t value_column = 0;
          size_t value_row = 0;
          double value_exact = 0.0;
          for (size_t column = 0; column < roughnesses.size(); ++column) {
            const bool traced = roof && roughnesses[column] <= 0.75;
            for (size_t row = 0; row < view_cosines.size(); ++row) {
              const double p = below[1][column][row];
              const double exact = (traced || !roof) ? 1.0 : 0.0;
              const double today = !roof ? 1.0 : (traced ? 1.0 - p : p);
              const double value_tolerance = 4.0 * shares[column][row].Error() + 1e-3;
              const double value_off = std::abs(shares[column][row].Mean() - exact);
              exact_holds = exact_holds && value_off <= value_tolerance;
              today_holds = today_holds && std::abs(shares[column][row].Mean() - today) <= value_tolerance;
              if (value_off > value_worst) {
                value_worst = value_off;
                value_column = column;
                value_row = row;
                value_exact = exact;
              }
              if (!traced) continue;
              const Stats& cell = none[column][row];
              const auto tolerance = [&](double q) { return 4.0 * std::sqrt(q * (1.0 - q) / cell.count) + 1e-3; };
              const double off = std::abs(cell.Mean() - p);
              bounded_holds = bounded_holds && off <= tolerance(p);
              whole_holds = whole_holds && std::abs(cell.Mean() - below[0][column][row]) <= tolerance(below[0][column][row]);
              if (off > worst) {
                worst = off;
                worst_column = column;
                worst_row = row;
              }
            }
          }
          const bool holds = history_untouched && sky > 0 && (sky_wrong == (mutant ? sky : 0)) && (lit > 0) == roof && exact_holds
                             && (!roof || (!today_holds && bounded_holds == !mutant && !whole_holds));
          std::printf("%s 10 %s%s: light in %zu; the sky wrong at %zu of %zu; the history's textures %s; the shares' means the lobe's %s "
                      "(worst %.5f off at r %.2f n.v %.3f: %.5f against %.5f)",
                      holds ? "PASS" : "FAIL", place, mutant ? " CONTROL MUTANT_REFLECT_WHOLE_SKY" : "", lit, sky_wrong, sky,
                      history_untouched ? "untouched" : "WRITTEN", exact_holds ? "in every cell" : "NOT in every cell", value_worst,
                      roughnesses[value_column], view_cosines[value_row], shares[value_column][value_row].Mean(), value_exact);
          if (roof) {
            std::printf(", CONTROL today's (a pixel without a kept ray open) %s; no ray kept: the bounded cap's share below %s (worst %.5f off "
                        "at r %.2f n.v %.3f: %.5f against %.5f), CONTROL the whole cap's %s",
                        today_holds ? "holds too (NOT told apart)" : "misses", bounded_holds ? "in every cell" : "NOT in every cell", worst,
                        roughnesses[worst_column], view_cosines[worst_row], none[worst_column][worst_row].Mean(), below[1][worst_column][worst_row],
                        whole_holds ? "holds too (NOT told apart)" : "misses");
          }
          std::printf("\n");
          if (!holds) ++failures;
        }
      }

      // 11: the furnace (PATH_REFLECT_ENVIRONMENT, the game's cube on every ray that meets nothing). Cubes of 256 texels a
      // side: 1 everywhere, and 2 on +y with 1 elsewhere; the lobes' table; 1 sample, FURNACE_FRAMES frames; the open ground.
      constexpr uint32_t PATH_REFLECT_ENVIRONMENT = 65536u;
      constexpr uint32_t PATH_HISTORY_VALID = 8u;
      constexpr uint32_t FURNACE_FRAMES = 4;
      constexpr uint32_t CUBE_SIZE = 256;
      const D3D12_HEAP_PROPERTIES default_heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
      const D3D12_RESOURCE_DESC cube_desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
                                             .Width = CUBE_SIZE,
                                             .Height = CUBE_SIZE,
                                             .DepthOrArraySize = 6,
                                             .MipLevels = 1,
                                             .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
                                             .SampleDesc = {.Count = 1},
                                             .Flags = D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS};
      std::array<ComPtr<ID3D12Resource>, 2> cubes;
      for (size_t tone = 0; tone < cubes.size(); ++tone) {
        CHECK(SUCCEEDED(device->CreateCommittedResource(&default_heap, D3D12_HEAP_FLAG_NONE, &cube_desc, D3D12_RESOURCE_STATE_COMMON, nullptr,
                                                        IID_PPV_ARGS(&cubes[tone]))));
        for (UINT face = 0; face < 6; ++face) {
          D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
          uint64_t total = 0;
          device->GetCopyableFootprints(&cube_desc, face, 1, 0, &footprint, nullptr, nullptr, &total);
          // Face 2 is +y; halves of 2 (0x4000) and 1 (0x3C00).
          const std::vector<uint16_t> texels(total / 2, (tone == 1 && face == 2) ? uint16_t{0x4000} : uint16_t{0x3C00});
          staging.push_back(upload(texels.data(), total));
          const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = cubes[tone].Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = face};
          const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = staging.back().Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
          list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        }
      }
      // A roof of light 1 (the met surfaces' branch): every hit seen last frame (one texel whose reach takes in all of
      // them, HitLight's SeenLastFrame) with a colour of 1.
      const std::vector<std::array<uint16_t, 4>> white(positions.size(), {0x3C00, 0x3C00, 0x3C00, 0x3C00});
      ComPtr<ID3D12Resource> white_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT);
      ComPtr<ID3D12Resource> seen_roof_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
      fill(white_texture.Get(), white.data(), 8);
      fill(seen_roof_texture.Get(), std::vector<std::array<float, 4>>(positions.size(), {0.f, 1.f, 0.f, 2.0e6f}).data(), 16);
      CHECK(execute());
      const std::array<std::array<float, 4>, 4> to_centre = {{{}, {}, {}, {0.f, 0.f, 0.f, 1.f}}};  // every point at the centre texel
      // The camera straight down, for the ground's normal from the places (rt_surface_normal.hlsli).
      const std::array<std::array<float, 4>, 4> from_above = {{{1.f, 0.f, 0.f, 0.f}, {0.f, 0.f, 1.f, 0.f}, {0.f, 0.f, 0.f, 1.f}, {0.f, -1.f, 0.f, CAMERA_HEIGHT}}};
      // REBLUR's input (nrd_reflection): its .w, the hit distance, -1 where no ray was traced (R-2322 Y14's mark).
      ComPtr<ID3D12Resource> nrd_reflection_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
      Pass reflect_no_mean;
      Pass reflect_no_mark;
      Pass reflect_far;  // 65504 where no ray left
      CHECK(make_pass(L"rt_path.cs_6_5.hlsl", {L"REFLECT", L"REFLECT_WHOLE_FORM", L"MUTANT_REFLECT_NO_MEAN_WEIGHT"}, &reflect_no_mean));
      CHECK(make_pass(L"rt_path.cs_6_5.hlsl", {L"REFLECT", L"REFLECT_WHOLE_FORM", L"MUTANT_REFLECT_NO_LEFT_OUT_MARK"}, &reflect_no_mark));
      CHECK(make_pass(L"rt_path.cs_6_5.hlsl", {L"REFLECT", L"REFLECT_WHOLE_FORM", L"CONTROL_REFLECT_HIT_SKY", L"MUTANT_REFLECT_NO_LEFT_OUT_MARK"}, &reflect_far));
      // A mirror's mean of the two-tone cube is taken per pixel, along its own reflected view (a face's edge may cross a cell).
      std::array<Stats, 7> mirror_mean = {};
      for (uint32_t y = 0; y < view_cosines.size() * cell_height; ++y) {
        for (uint32_t x = 1; x < cell_width - 1; ++x) {
          if (y % cell_height == 0 || y % cell_height == cell_height - 1) continue;
          const auto& at = positions[size_t{y} * WIDTH + x];
          const Vec3 view = Normalize({camera.x - at[0], camera.y - at[1], camera.z - at[2]});
          mirror_mean[y / cell_height].Add(two_tone({-view.x, view.y, -view.z}));
        }
      }
      struct FurnaceRun {
        bool squared;
        size_t tone;
        Pass* pass;
        const char* control;  // nullptr: the shipped pass, which must hold; else its mutant, which must fail somewhere
        bool nrd;
        bool roof;  // under the roof of light 1 (R-2322 Y16: the met surfaces' branch): traced cells 1, the rest's open share 0 (`nrd`: roof_share)
        bool amd = false;  // `nrd` without NRD_AMBIENT
        bool rays = false;  // `nrd` with the reflections traced: only its input's hit distance is judged, 0 exactly where no ray left
      };
      const std::array<FurnaceRun, 12> furnace_runs = {{
          {false, 0, &reflect_whole, nullptr, false, false},
          {true, 0, &reflect_whole, nullptr, false, false},
          {false, 1, &reflect_whole, nullptr, false, false},
          {true, 1, &reflect_whole, nullptr, false, false},
          {true, 0, &reflect_whole, nullptr, true, false},
          {true, 0, &reflect_whole, nullptr, true, true},
          {true, 1, &reflect_whole, nullptr, false, true},
          {true, 0, &reflect_whole, "AMD's rays", true, true, true},
          {true, 0, &reflect_no_mean, "MUTANT_REFLECT_NO_MEAN_WEIGHT", false, false},
          {true, 0, &reflect_no_mark, "MUTANT_REFLECT_NO_LEFT_OUT_MARK", true, false},
          {true, 0, &reflect_whole, nullptr, true, false, false, true},
          {true, 0, &reflect_far, "CONTROL_REFLECT_HIT_SKY", true, false, false, true},
      }};
      for (const FurnaceRun& furnace : furnace_runs) {
        const Scene& scene = furnace.roof ? roofed_scene : open_scene;
        std::map<std::string, ID3D12Resource*> bound = {{"scene", scene.tlas.Get()},
                                                        {"position_pool", scene.vertices.Get()},
                                                        {"positions", positions_texture.Get()},
                                                        {"sun", sun_texture.Get()},
                                                        {"guide_normals", normals_texture.Get()},
                                                        {"guide_roughness", roughness_texture.Get()},
                                                        {"environment", cubes[furnace.tone].Get()},
                                                        {"reflect_lobe_weight", table_texture.Get()},
                                                        {"reflection", reflection_texture.Get()},
                                                        {"specular_open", open_texture.Get()},
                                                        {"nrd_reflection", nrd_reflection_texture.Get()}};
        if (furnace.pass == &reflect_no_mean) bound.erase("reflect_lobe_weight");  // its mutant reads no table
        if (furnace.roof) {
          bound["previous_color"] = white_texture.Get();
          bound["previous_positions"] = seen_roof_texture.Get();
        }
        bind_pass(furnace.pass, bound);
        set_uint(furnace.pass, "Settings", "width", WIDTH);
        set_uint(furnace.pass, "Settings", "height", HEIGHT);
        constexpr uint32_t NRD_AMBIENT = 8388608u;  // rt_scene.hlsli
        set_uint(furnace.pass, "Settings", "flags", (furnace.nrd && !furnace.amd) ? NRD_AMBIENT : 0u);
        set_uint(furnace.pass, "Paths", "path_flags",
                 PATH_GUIDES | ((furnace.nrd && !furnace.rays) ? 0u : PATH_REFLECTIONS) | PATH_SPECULAR_OCCLUSION | PATH_RAW | PATH_REFLECT_WHOLE
                     | PATH_REFLECT_ENVIRONMENT | (furnace.squared ? PATH_SQUARED_LOBE : 0u) | (furnace.nrd ? PATH_NRD : 0u) | (furnace.roof ? PATH_HISTORY_VALID : 0u));
        set_uint(furnace.pass, "Paths", "path_samples", 1);
        set_constant(furnace.pass, "Paths", "view_projection", from_above.data(), sizeof(from_above));
        set_float(furnace.pass, "Paths", "bounce_range", 10.f);
        // Under the roof every ray above the horizon meets it (1 m up, within 1e4 m down to n.l 1e-4).
        set_float(furnace.pass, "Paths", "reflection_range", (furnace.roof && !furnace.nrd) ? 1.0e4f : static_cast<float>(OCCLUSION_RANGE));
        if (furnace.roof) set_constant(furnace.pass, "Paths", "previous_view_projection", to_centre.data(), sizeof(to_centre));
        // Traced: the light, at every roughness; REBLUR's occlusion (no reflections asked): the open share.
        const bool traced = !furnace.nrd || furnace.rays;
        std::array<std::array<Stats, 7>, 6> cells = {};
        // REBLUR's occlusion: its input's .w -1 exactly at the untraced cells, >= 0 at the traced (R-2322 Y14, d7hc S5).
        size_t marks_wrong = 0;
        size_t unsent = 0;        // traced, no light: no ray left
        size_t unsent_wrong = 0;  // the hit distance 0 at another pixel, or not 0 at one of these
        float mark_wrong_seen = 0.f;
        for (uint32_t frame = 1; frame <= FURNACE_FRAMES; ++frame) {
          set_uint(furnace.pass, "Settings", "frame", frame);
          CHECK(dispatch(furnace.pass, WIDTH, HEIGHT));
          const std::vector<uint8_t> light = read(reflection_texture.Get(), 8);
          const std::vector<uint8_t> open = read(open_texture.Get(), 2);
          const std::vector<uint8_t> nrd = furnace.nrd ? read(nrd_reflection_texture.Get(), 16) : std::vector<uint8_t>{};
          for (uint32_t y = 0; y < HEIGHT; ++y) {
            for (uint32_t x = 0; x < WIDTH; ++x) {
              if (x % cell_width == 0 || x % cell_width == cell_width - 1 || y % cell_height == 0 || y % cell_height == cell_height - 1) continue;
              if (x / cell_width >= roughnesses.size() || y / cell_height >= view_cosines.size()) continue;
              const size_t index = size_t{y} * WIDTH + x;
              cells[x / cell_width][y / cell_height].Add(traced ? half_at(light, index * 4) : half_at(open, index));
              if (furnace.nrd) {
                float distance = 0.f;
                float red = 0.f;
                std::memcpy(&distance, nrd.data() + (index * 16) + 12, 4);
                std::memcpy(&red, nrd.data() + (index * 16), 4);
                if (traced) {
                  unsent += (red == 0.f) ? 1 : 0;
                  unsent_wrong += ((distance == 0.f) != (red == 0.f)) ? 1 : 0;
                }
                if (traced ? !(distance >= 0.f) : (distance != -1.f)) {
                  ++marks_wrong;
                  mark_wrong_seen = distance;
                }
              }
            }
          }
        }
        bool holds = true;
        double worst = -1.0;
        size_t worst_column = 0;
        size_t worst_row = 0;
        double worst_expected = 0.0;
        for (size_t column = 0; column < roughnesses.size(); ++column) {
          if (furnace.rays || (furnace.nrd && roughnesses[column] <= 0.75)) continue;  // REBLUR's occlusion: its closed forms are the rough lobes'
          for (size_t row = 0; row < view_cosines.size(); ++row) {
            double expected = 1.0;
            if (furnace.nrd) {
              expected = furnace.roof ? roof_share[column][row] : (1.0 - below[1][column][row]);  // NVIDIA's: a draw below the horizon 0
            } else if (furnace.roof) {
              expected = 1.0;
            } else if (furnace.tone == 1) {
              expected = (roughnesses[column] < 0.05) ? mirror_mean[row].Mean() : lobe_mean[furnace.squared ? 1 : 0][column][row];
            }
            const double off = std::abs(cells[column][row].Mean() - expected);
            holds = holds && off <= 4.0 * cells[column][row].Error() + 2e-3;
            if (off > worst) {
              worst = off;
              worst_column = column;
              worst_row = row;
              worst_expected = expected;
            }
          }
        }
        const bool passed = (furnace.control == nullptr) ? (holds && marks_wrong == 0 && unsent_wrong == 0 && (!furnace.rays || unsent != 0))
                                                         : (!holds || marks_wrong != 0 || unsent_wrong != 0);
        std::printf("%s 11 %s lobe, %s%s%s%s%s: %s (worst %.5f off at r %.2f n.v %.3f: %.5f against %.5f)\n", passed ? "PASS" : "FAIL",
                    furnace.squared ? "squared" : "default", (furnace.tone == 0) ? "a cube of 1" : "the two-tone cube",
                    furnace.roof ? ", under a roof of light 1" : "", furnace.rays ? ", REBLUR with the rays traced" : (furnace.nrd ? ", REBLUR's occlusion" : ""), (furnace.control != nullptr) ? " CONTROL " : "",
                    (furnace.control != nullptr) ? furnace.control : "", furnace.rays ? "its hit distance alone" : (holds ? "every cell within 4 standard errors + 0.002" : "NOT every cell within 4 standard errors + 0.002"),
                    worst, roughnesses[worst_column], view_cosines[worst_row], cells[worst_column][worst_row].Mean(), worst_expected);
        if (furnace.rays) {
          std::printf("   no ray left at %zu texel-frames; the hit distance 0 missing there or elsewhere at %zu\n", unsent, unsent_wrong);
        }
        if (furnace.nrd && marks_wrong == 0) {
          std::printf("   its input's hit distance: every texel-frame on the mark (-1 untraced, >= 0 traced)\n");
        } else if (furnace.nrd) {
          std::printf("   its input's hit distance: %zu texel-frames OFF the mark (-1 untraced, >= 0 traced), one read %.1f\n", marks_wrong, mark_wrong_seen);
        }
        if (!passed) ++failures;
      }

      // 11h: the furnace's open ground, its sky through the game's haze.
      {
        using DirectX::PackedVector::XMConvertFloatToHalf;
        constexpr uint32_t PATH_REFLECT_FOG = 16384u;
        const auto level_cube = [&](const std::array<float, 4>& level) {
          const D3D12_RESOURCE_DESC level_desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
                                                  .Width = 1,
                                                  .Height = 1,
                                                  .DepthOrArraySize = 6,
                                                  .MipLevels = 1,
                                                  .Format = DXGI_FORMAT_R16G16B16A16_FLOAT,
                                                  .SampleDesc = {.Count = 1},
                                                  .Flags = D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS};
          ComPtr<ID3D12Resource> cube;
          if (FAILED(device->CreateCommittedResource(&default_heap, D3D12_HEAP_FLAG_NONE, &level_desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&cube)))) return cube;
          std::array<uint16_t, 4> texel;
          for (size_t channel = 0; channel < 4; ++channel) texel[channel] = XMConvertFloatToHalf(level[channel]);
          for (UINT face = 0; face < 6; ++face) {
            D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
            uint64_t total = 0;
            device->GetCopyableFootprints(&level_desc, face, 1, 0, &footprint, nullptr, nullptr, &total);
            staging.push_back(upload(texel.data(), sizeof(texel)));
            const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = cube.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = face};
            const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = staging.back().Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
            list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
          }
          return cube;
        };
        const auto sun_with = [&](const tw_haze::Fog& fog, bool other_game) {
          std::vector<std::array<float, 4>> texels = sun;
          std::ranges::copy(fog, texels.begin() + tw_haze::FOG_TEXEL);
          if (other_game) {
            // Warhammer III's numbers (rt_leg_fog.hlsli): thick enough to hide the sky wholly, its own light 3.
            texels[9] = {3.f, 3.f, 3.f, 1.f};
            texels[10] = {100.f, 0.f, 1.f, 1.f};
            texels[11] = {0.f, 0.f, 0.f, 1.f};
            texels[12] = {};
            texels[13] = {0.f, 0.f, 1.f, 1.f};
          }
          ComPtr<ID3D12Resource> made = texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
          fill(made.Get(), texels.data(), 16);
          return made;
        };
        const ComPtr<ID3D12Resource> far_sun = sun_with(tw_haze::FAR_SKY, false);
        const ComPtr<ID3D12Resource> other_sun = sun_with(tw_haze::FAR_SKY, true);
        const double taken = tw_haze::Opacity(tw_haze::FAR_SKY, tw_haze::SKY_WAY, tw_haze::SKY_WAY, 0.);
        struct Sky {
          const char* name;
          std::array<float, 4> cube;  // a: the bare sky's share
          float bare;                 // the fog's cube
          bool other_game = false;
          bool same = false;  // every byte of the frame without the haze
        };
        constexpr Sky FURNACE = {.name = "a furnace of 1", .cube = {1.f, 1.f, 1.f, 1.f}, .bare = 1.f};
        constexpr Sky CLEAR = {.name = "a sky of 2", .cube = {2.f, 2.f, 2.f, 1.f}, .bare = 2.f};
        constexpr Sky CLOUD = {.name = "a cloud over three quarters of it", .cube = {5.f, 5.f, 5.f, 0.25f}, .bare = 2.f};
        constexpr Sky DARK = {.name = "a full dark cloud", .cube = {0.1f, 0.1f, 0.1f, 0.f}, .bare = 2.f, .same = true};
        constexpr Sky UNKNOWN = {.name = "a cube without a known cover", .cube = {2.f, 2.f, 2.f, 0.f}, .bare = 0.5f, .same = true};
        constexpr Sky OTHER = {.name = "Warhammer III's mark", .cube = {2.f, 2.f, 2.f, 1.f}, .bare = 2.f, .other_game = true, .same = true};
        const auto frame_of = [&](Pass* pass, const Sky& sky, bool haze, std::vector<uint8_t>* light) {
          const ComPtr<ID3D12Resource> cube = level_cube(sky.cube);
          const ComPtr<ID3D12Resource> bare = level_cube({sky.bare, sky.bare, sky.bare, 0.f});
          if (cube == nullptr || bare == nullptr || !execute()) return false;
          bind_pass(pass, {{"scene", open_scene.tlas.Get()},
                           {"position_pool", open_scene.vertices.Get()},
                           {"positions", positions_texture.Get()},
                           {"sun", (sky.other_game ? other_sun : far_sun).Get()},
                           {"guide_normals", normals_texture.Get()},
                           {"guide_roughness", roughness_texture.Get()},
                           {"environment", cube.Get()},
                           {"fog_sky", bare.Get()},
                           {"reflect_lobe_weight", table_texture.Get()},
                           {"reflection", reflection_texture.Get()},
                           {"specular_open", open_texture.Get()},
                           {"nrd_reflection", nrd_reflection_texture.Get()}});
          set_uint(pass, "Settings", "width", WIDTH);
          set_uint(pass, "Settings", "height", HEIGHT);
          set_uint(pass, "Settings", "frame", 1);
          set_uint(pass, "Paths", "path_flags",
                   PATH_GUIDES | PATH_REFLECTIONS | PATH_SPECULAR_OCCLUSION | PATH_RAW | PATH_REFLECT_WHOLE | PATH_REFLECT_ENVIRONMENT | PATH_SQUARED_LOBE | (haze ? PATH_REFLECT_FOG : 0u));
          set_uint(pass, "Paths", "path_samples", 1);
          set_constant(pass, "Paths", "view_projection", from_above.data(), sizeof(from_above));
          set_float(pass, "Paths", "bounce_range", 10.f);
          set_float(pass, "Paths", "reflection_range", static_cast<float>(OCCLUSION_RANGE));
          if (!dispatch(pass, WIDTH, HEIGHT)) return false;
          *light = read(reflection_texture.Get(), 8);
          return true;
        };
        const auto judge = [&](Pass* pass, const Sky& sky, const char* fault) {
          std::vector<uint8_t> light;
          if (!frame_of(pass, sky, true, &light)) return false;
          bool holds = true;
          double worst = 0.0;
          const double expected = sky.cube[0] + (sky.cube[3] * taken * (tw_haze::FAR_SKY[0][0] - sky.bare));
          if (sky.same) {
            std::vector<uint8_t> without;
            if (!frame_of(pass, sky, false, &without)) return false;
            size_t other = 0;
            for (size_t at = 0; at < light.size(); ++at) other += (light[at] != without[at]) ? 1 : 0;
            holds = other == 0;
            worst = static_cast<double>(other);
          } else {
            std::array<std::array<Stats, 7>, 6> cells = {};
            for (uint32_t y = 0; y < HEIGHT; ++y) {
              for (uint32_t x = 0; x < WIDTH; ++x) {
                if (x % cell_width == 0 || x % cell_width == cell_width - 1 || y % cell_height == 0 || y % cell_height == cell_height - 1) continue;
                if (x / cell_width >= roughnesses.size() || y / cell_height >= view_cosines.size()) continue;
                cells[x / cell_width][y / cell_height].Add(half_at(light, (size_t{y} * WIDTH + x) * 4));
              }
            }
            for (size_t column = 0; column < roughnesses.size(); ++column) {
              for (size_t row = 0; row < view_cosines.size(); ++row) {
                const double off = std::abs(cells[column][row].Mean() - expected);
                holds = holds && off <= (4.0 * cells[column][row].Error()) + (2e-3 * expected);  // the furnace's own bar, of a light of 1
                worst = std::max(worst, off);
              }
            }
          }
          const bool passed = (fault == nullptr) ? holds : !holds;
          std::printf(sky.same ? "%s 11h %s through the haze%s%s: %.0f bytes differ from the frame without it (%.4f)\n" : "%s 11h %s through the haze%s%s: at most %.5f off %.4f\n",
                      passed ? "PASS" : "FAIL", sky.name, (fault != nullptr) ? ", planted fault: " : "", (fault != nullptr) ? fault : "", worst, expected);
          if (!passed) ++failures;
          return true;
        };
        for (const Sky& sky : {FURNACE, CLEAR, CLOUD, DARK, UNKNOWN, OTHER}) CHECK(judge(&reflect_whole, sky, nullptr));
        struct Fault {
          const char* name;
          Sky sky;
          std::string file;
          std::string from;
          std::string to;
        };
        const std::string call = "float3 environment_light = SkyThroughFog(origin, direction, true);";
        const std::string path = "rt_path.hlsli";
        const std::string fog = "rt_battle_fog.hlsli";
        const std::string sum = "max(sky.rgb + sky.a * (light - ";
        const std::array<Fault, 7> faults = {{
            {"the bare cube", FURNACE, path, call, "float3 environment_light = environment.SampleLevel(alpha_sampler, direction, 0.f).rgb;"},
            {"the haze's own light left out", CLEAR, fog, sum, "max(sky.rgb + sky.a * (0.f - "},
            {"the way a tenth as long", CLEAR, fog, "SKY_FOG_DISTANCE = 13000.f;", "SKY_FOG_DISTANCE = 1300.f;"},
            {"the clouds' cover left out", CLOUD, fog, sum, "max(sky.rgb + (light - "},
            {"the cover turned round", CLOUD, fog, sum, "max(sky.rgb + (1.f - sky.a) * (light - "},
            {"an unknown cover taken for none", UNKNOWN, path, "const float4 sky = environment.SampleLevel(alpha_sampler, upward, 0.f);", "const float4 sky = float4(environment.SampleLevel(alpha_sampler, upward, 0.f).rgb, 1.f);"},
            {"Warhammer III's mark not asked", OTHER, path, " || sun[uint2(LEG_FOG_TEXEL, 0)].w != 0.f) return sky.rgb;", ") return sky.rgb;"},
        }};
        for (const Fault& fault : faults) {
          Pass faulty;
          CHECK(make_pass(L"rt_path.cs_6_5.hlsl", {L"REFLECT", L"REFLECT_WHOLE_FORM"}, &faulty, std::vector<tw_test::TextChange>{{fault.file, fault.from, fault.to}}));
          CHECK(judge(&faulty, fault.sky, fault.name));
        }
      }

      // 17: the lobe about a normal map's normal (R-2538): the ground's plane known, its normals tilted, a cube of 1.
      Pass reflect_fold;
      Pass reflect_mark;
      Pass reflect_above;
      CHECK(make_pass(L"rt_path.cs_6_5.hlsl", {L"REFLECT", L"REFLECT_WHOLE_FORM", L"CONTROL_REFLECT_FOLD"}, &reflect_fold));
      CHECK(make_pass(L"rt_path.cs_6_5.hlsl", {L"REFLECT", L"REFLECT_WHOLE_FORM", L"CONTROL_REFLECT_MARK_ONE"}, &reflect_mark));
      const Mutation above = {.file = L"material_id.hlsli", .from = "return fmod(guide_material, 2.f * mark) >= mark;", .to = "return guide_material >= mark;"};
      CHECK(make_pass(L"rt_path.cs_6_5.hlsl", {L"REFLECT", L"REFLECT_WHOLE_FORM"}, &reflect_above, &above));
      Pass normals_pass;
      Pass normals_shining;
      CHECK(make_pass(L"rt_reflect_normal.cs_6_5.hlsl", {L"REFLECT_WHOLE_FORM"}, &normals_pass));
      CHECK(make_pass(L"rt_reflect_normal.cs_6_5.hlsl", {L"REFLECT_WHOLE_FORM", L"CONTROL_REFLECT_NORMAL_SHINING"}, &normals_shining));
      for (const bool sideways : {false, true}) {
        // Away from the eye, or across the view; every fourth tile's material does not shine (NO_SHINE_MARK, 8); NRD's ids 0, 2, 3 in turn beneath, plain and + 4, 0 and 3 also + 16.
        std::vector<std::array<float, 4>> tilted(normals.size());
        const Cells& share = over_plane[sideways ? 1 : 0];
        const auto dull = [](uint32_t x, uint32_t y) { return ((x / 32 + y / 32) % 4) == 0; };
        for (uint32_t y = 0; y < cell_height * view_cosines.size(); ++y) {
          for (uint32_t x = 0; x < cell_width * roughnesses.size(); ++x) {
            const Vec3& normal = normal_of[sideways ? 2 : 1][x / cell_width][y / cell_height];
            tilted[size_t{y} * WIDTH + x] = {static_cast<float>(normal.x), static_cast<float>(normal.y), static_cast<float>(normal.z), std::array{0.f, 2.f, 3.f, 4.f, 6.f, 7.f, 16.f, 19.f}[(x / 32) % 8] + (dull(x, y) ? 8.f : 0.f)};
          }
        }
        ComPtr<ID3D12Resource> tilted_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
        fill(tilted_texture.Get(), tilted.data(), 16);
        CHECK(execute());
        struct Arm {
          Pass* pass;
          const char* control;  // nullptr: must hold; else must fail somewhere
        };
        for (const Arm& arm : {Arm{&reflect_whole, nullptr}, Arm{&reflect_fold, "CONTROL_REFLECT_FOLD"},
                               Arm{&reflect_mark, "CONTROL_REFLECT_MARK_ONE"}, Arm{&reflect_above, "PLANTED FAULT every mark above 8 taken for no shine"}}) {
          if (sideways && arm.control != nullptr) continue;  // seen away from the eye
          bind_pass(arm.pass, {{"scene", open_scene.tlas.Get()},
                               {"position_pool", open_scene.vertices.Get()},
                               {"positions", positions_texture.Get()},
                               {"sun", sun_texture.Get()},
                               {"guide_normals", tilted_texture.Get()},
                               {"guide_roughness", roughness_texture.Get()},
                               {"environment", cubes[0].Get()},
                               {"reflect_lobe_weight", table_texture.Get()},
                               {"reflection", reflection_texture.Get()},
                               {"specular_open", open_texture.Get()},
                               {"nrd_reflection", nrd_reflection_texture.Get()}});
          set_uint(arm.pass, "Settings", "width", WIDTH);
          set_uint(arm.pass, "Settings", "height", HEIGHT);
          set_uint(arm.pass, "Settings", "flags", 0u);
          set_uint(arm.pass, "Paths", "path_flags", PATH_GUIDES | PATH_REFLECTIONS | PATH_REFLECT_WHOLE | PATH_REFLECT_ENVIRONMENT | PATH_SQUARED_LOBE | PATH_NRD);
          set_uint(arm.pass, "Paths", "path_samples", 1);
          set_constant(arm.pass, "Paths", "view_projection", from_above.data(), sizeof(from_above));
          set_float(arm.pass, "Paths", "bounce_range", 10.f);
          set_float(arm.pass, "Paths", "reflection_range", 10.f);
          std::array<std::array<Stats, 7>, 6> cells = {};
          size_t dull_wrong = 0;
          for (uint32_t frame = 1; frame <= FURNACE_FRAMES; ++frame) {
            set_uint(arm.pass, "Settings", "frame", frame);
            CHECK(dispatch(arm.pass, WIDTH, HEIGHT));
            const std::vector<uint8_t> light = read(reflection_texture.Get(), 8);
            const std::vector<uint8_t> nrd = read(nrd_reflection_texture.Get(), 16);
            for (uint32_t y = 0; y < HEIGHT; ++y) {
              for (uint32_t x = 0; x < WIDTH; ++x) {
                if (x % cell_width == 0 || x % cell_width == cell_width - 1 || y % cell_height == 0 || y % cell_height == cell_height - 1) continue;
                if (x / cell_width >= roughnesses.size() || y / cell_height >= view_cosines.size()) continue;
                const size_t index = size_t{y} * WIDTH + x;
                float distance = 0.f;
                std::memcpy(&distance, nrd.data() + (index * 16) + 12, 4);
                if (dull(x, y)) {
                  dull_wrong += (half_at(light, index * 4) != 0.0 || half_at(light, (index * 4) + 3) != 1.0 || distance != -1.f) ? 1 : 0;
                } else {
                  cells[x / cell_width][y / cell_height].Add(half_at(light, index * 4));
                }
              }
            }
          }
          bool holds = dull_wrong == 0;
          double worst = -1.0;
          std::array<size_t, 2> at = {};
          for (size_t column = 0; column < roughnesses.size(); ++column) {
            for (size_t row = 0; row < view_cosines.size(); ++row) {
              const double off = std::abs(cells[column][row].Mean() - share[column][row]);
              holds = holds && off <= 4.0 * cells[column][row].Error() + 2e-3;
              if (off > worst) {
                worst = off;
                at = {column, row};
              }
            }
          }
          const bool passed = holds == (arm.control == nullptr);
          std::printf("%s 17 normals tilted 30 degrees %s%s%s: %s (worst %.5f off at r %.2f n.v %.3f: %.5f against %.5f; %zu wrong texel-frames without shine)\n",
                      passed ? "PASS" : "FAIL", sideways ? "across the view" : "away from the eye", (arm.control != nullptr) ? ", CONTROL " : "", (arm.control != nullptr) ? arm.control : "",
                      holds ? "every cell within 4 standard errors + 0.002" : "NOT every cell within 4 standard errors + 0.002", worst, roughnesses[at[0]], view_cosines[at[1]],
                      cells[at[0]][at[1]].Mean(), share[at[0]][at[1]], dull_wrong);
          if (!passed) ++failures;
        }
        // 18: what the pass leaves in the guides' normals; the normals as they came first (nullptr).
        for (Pass* const pass : {static_cast<Pass*>(nullptr), &normals_pass, &normals_shining}) {
          // Across the view no normal needs the bend (2 cos^2 30 - 1 = half the eye's height is left): the pass leaves them, and no
          // fault can show.
          if (sideways && pass != &normals_pass) continue;
          ComPtr<ID3D12Resource> written_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
          fill(written_texture.Get(), tilted.data(), 16);
          CHECK(execute());
          if (pass != nullptr) {
            bind_pass(pass, {{"positions", positions_texture.Get()}, {"sun", sun_texture.Get()}, {"guide_normals_written", written_texture.Get()}});
            set_uint(pass, "Settings", "width", WIDTH);
            set_uint(pass, "Settings", "height", HEIGHT);
            set_constant(pass, "Paths", "view_projection", from_above.data(), sizeof(from_above));
            CHECK(dispatch(pass, WIDTH, HEIGHT));
          }
          const std::vector<uint8_t> written = read(written_texture.Get(), 16);
          std::array<double, 2> worst = {};    // where the material shines, where not
          std::array<size_t, 2> off = {};      // over 2/1024
          std::array<size_t, 2> turned = {};   // of the pixels the bend moves
          size_t alpha_wrong = 0;
          for (uint32_t y = 0; y < HEIGHT; ++y) {
            for (uint32_t x = 0; x < WIDTH; ++x) {
              if (x % cell_width == 0 || x % cell_width == cell_width - 1 || y % cell_height == 0 || y % cell_height == cell_height - 1) continue;
              if (x / cell_width >= roughnesses.size() || y / cell_height >= view_cosines.size()) continue;
              const size_t index = size_t{y} * WIDTH + x;
              std::array<float, 4> got = {};
              std::memcpy(got.data(), written.data() + (index * 16), 16);
              const Vec3 normal = Normalize({tilted[index][0], tilted[index][1], tilted[index][2]});
              const Vec3 expected = sideways ? bend(normal, eye_from(positions[index])) : bent_by(normal, away_share[index]);
              const double distance = std::max({std::abs(got[0] - expected.x), std::abs(got[1] - expected.y), std::abs(got[2] - expected.z)});
              const size_t kind = dull(x, y) ? 1 : 0;
              worst[kind] = std::max(worst[kind], std::isfinite(distance) ? distance : 1.0e9);
              off[kind] += (distance <= 2.0 / 1024.0) ? 0 : 1;
              turned[kind] += (Dot(normal, expected) < 0.9999) ? 1 : 0;
              alpha_wrong += (got[3] != tilted[index][3]) ? 1 : 0;
            }
          }
          const bool holds = off[0] == 0 && off[1] == 0 && alpha_wrong == 0;
          const bool passed = holds == (pass == &normals_pass) && (sideways ? (turned[0] + turned[1] == 0) : (turned[0] > 1000 && turned[1] > 1000));
          std::printf("%s 18 the denoiser's normals, %s%s: %zu / %zu pixels off (with / without shine; the bend moves %zu / %zu), worst %.6f / %.6f, %zu alphas changed\n", passed ? "PASS" : "FAIL",
                      sideways ? "across the view" : "away from the eye",
                      (pass == nullptr) ? ", CONTROL the pass left out" : ((pass == &normals_shining) ? ", CONTROL CONTROL_REFLECT_NORMAL_SHINING" : ""), off[0], off[1], turned[0], turned[1], worst[0], worst[1], alpha_wrong);
          if (!passed) ++failures;
        }
        if (sideways) continue;
        // ReSTIR PT's shine: `told` by the helper's word for this frame, NRD's id 2 where it shines gets the bend like the rest, what does not shine nothing.
        std::vector<std::array<uint8_t, 4>> f0(tilted.size(), {59, 59, 59, 0});  // 0.04, coded 1 / 2.2
        for (uint32_t index = 0; index < f0.size(); ++index) {
          if (dull(index % WIDTH, index / WIDTH)) f0[index] = {};
        }
        ComPtr<ID3D12Resource> marked_f0_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM);
        fill(marked_f0_texture.Get(), f0.data(), 4);
        CHECK(execute());
        const Mutation plants_pulled = {L"rt_reflect_normal.cs_6_5.hlsl", "LobeNormal(normalize(guide.xyz), PlaneKnown(",
                                        "LobeNormal(normalize(guide.xyz), ((lights_in_bounce & LIGHTS_SHINE_IN_PATHS) == 0u || NrdMaterialId(guide.a) != 2.f) && PlaneKnown("};
        const Mutation matte_bent = {L"rt_reflect_normal.cs_6_5.hlsl", "if ((lights_in_bounce & LIGHTS_SHINE_IN_PATHS) != 0u && !solid && !any(specular_f0_guide[id].rgb > 0.f)) return;", ""};
        Pass normals_strand;
        Pass normals_plants_pulled;
        Pass normals_matte_bent;
        CHECK(make_pass(L"rt_reflect_normal.cs_6_5.hlsl", {L"REFLECT_WHOLE_FORM"}, &normals_strand));
        CHECK(make_pass(L"rt_reflect_normal.cs_6_5.hlsl", {L"REFLECT_WHOLE_FORM"}, &normals_plants_pulled, &plants_pulled));
        CHECK(make_pass(L"rt_reflect_normal.cs_6_5.hlsl", {L"REFLECT_WHOLE_FORM"}, &normals_matte_bent, &matte_bent));
        struct StrandArm {
          const char* name;
          Pass* pass;
          uint32_t word;
          bool told;
          bool fault = false;  // must fail
        };
        for (const StrandArm& arm : {StrandArm{"ReSTIR PT's shine, its own water", &normals_strand, shine_word::Shipped(true, true), true},
                                     StrandArm{"ReSTIR PT's shine, the reflections' water", &normals_strand, shine_word::Shipped(true, false), true},
                                     StrandArm{"the reflections' own shine", &normals_strand, shine_word::Shipped(false, false), false},
                                     StrandArm{"PLANTED FAULT plants that shine only pulled toward the eye", &normals_plants_pulled, shine_word::Shipped(true, true), true, true},
                                     StrandArm{"PLANTED FAULT what does not shine bent all the same", &normals_matte_bent, shine_word::Shipped(true, true), true, true},
                                     StrandArm{"PLANTED FAULT in the wiring, no word beside the paths' own water", &normals_strand, shine_word::Planted(true, true), true, true}}) {
          ComPtr<ID3D12Resource> written_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
          fill(written_texture.Get(), tilted.data(), 16);
          CHECK(execute());
          bind_pass(arm.pass, {{"positions", positions_texture.Get()}, {"sun", sun_texture.Get()}, {"specular_f0_guide", marked_f0_texture.Get()}, {"guide_normals_written", written_texture.Get()}});
          set_uint(arm.pass, "Settings", "width", WIDTH);
          set_uint(arm.pass, "Settings", "height", HEIGHT);
          set_uint(arm.pass, "Paths", "lights_in_bounce", arm.word);
          set_constant(arm.pass, "Paths", "view_projection", from_above.data(), sizeof(from_above));
          CHECK(dispatch(arm.pass, WIDTH, HEIGHT));
          const std::vector<uint8_t> written = read(written_texture.Get(), 16);
          std::array<size_t, 3> off = {};     // of the bend, of the bend where it is marked, of the normal as it came
          std::array<size_t, 3> pixels = {};  // where the bend moves it
          size_t alpha_wrong = 0;
          for (uint32_t y = 0; y < HEIGHT; ++y) {
            for (uint32_t x = 0; x < WIDTH; ++x) {
              if (x % cell_width == 0 || x % cell_width == cell_width - 1 || y % cell_height == 0 || y % cell_height == cell_height - 1) continue;
              if (x / cell_width >= roughnesses.size() || y / cell_height >= view_cosines.size()) continue;
              const size_t index = size_t{y} * WIDTH + x;
              std::array<float, 4> got = {};
              std::memcpy(got.data(), written.data() + (index * 16), 16);
              const Vec3 normal = Normalize({tilted[index][0], tilted[index][1], tilted[index][2]});
              const Vec3 view = Normalize({camera.x - positions[index][0], camera.y - positions[index][1], camera.z - positions[index][2]});
              const Vec3 bent = bend(normal, view);
              const size_t marked = (std::fmod(tilted[index][3], 4.f) == 2.f) ? 1 : 0;
              const size_t kind = (arm.told && dull(x, y)) ? 2 : marked;
              const bool right = (kind == 2) ? (std::memcmp(got.data(), tilted[index].data(), 12) == 0)
                                             : (std::max({std::abs(got[0] - bent.x), std::abs(got[1] - bent.y), std::abs(got[2] - bent.z)}) <= 2.0 / 1024.0);
              pixels[kind] += (Dot(normal, bent) < 0.9999) ? 1 : 0;
              off[kind] += right ? 0 : 1;
              alpha_wrong += (got[3] != tilted[index][3]) ? 1 : 0;
            }
          }
          const bool holds = off[0] == 0 && off[1] == 0 && off[2] == 0 && alpha_wrong == 0;
          const bool passed = holds != arm.fault && pixels[0] > 1000 && pixels[1] > 1000 && (pixels[2] > 1000) == arm.told;
          std::printf("%s 18 %s: %zu pixels off the bend, %zu of the marked ones, %zu without shine changed (the bend moves %zu / %zu / %zu), %zu alphas changed\n",
                      passed ? "PASS" : "FAIL", arm.name, off[0], off[1], off[2], pixels[0], pixels[1], pixels[2], alpha_wrong);
          if (!passed) ++failures;
        }
        // The draws' own triangle, level, in turns of four tiles: a solid's; a solid's seen from behind, its normal the front's; a plant's; none. A solid's normal goes to the denoiser as
        // its light takes it, matte or not: turned, lifted, bent. The paths' own request (SOLID_NORMALS) writes nothing else.
        constexpr size_t SOLID = 0;
        constexpr size_t BEHIND = 1;
        constexpr size_t PLANT = 2;
        const auto triangle_of = [](uint32_t x, uint32_t y) { return size_t{(((x / 32) + (y / 32)) / 4) % 4}; };
        std::vector<uint32_t> faces(tilted.size());
        std::vector<std::array<float, 4>> held = tilted;
        for (size_t index = 0; index < held.size(); ++index) {
          const size_t triangle = triangle_of(static_cast<uint32_t>(index % WIDTH), static_cast<uint32_t>(index / WIDTH));
          if (triangle <= PLANT) faces[index] = tw_test::DrawnNormal({0.0, 1.0, 0.0}, triangle == PLANT);
          if (triangle == BEHIND) held[index] = {-held[index][0], -held[index][1], -held[index][2], held[index][3]};
        }
        ComPtr<ID3D12Resource> faces_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32_UINT);
        fill(faces_texture.Get(), faces.data(), 4);
        CHECK(execute());
        const std::vector<std::wstring> whole_form = {L"REFLECT_WHOLE_FORM"};
        const std::vector<std::wstring> paths_own = {L"REFLECT_WHOLE_FORM", L"SOLID_NORMALS"};
        const Mutation matte_left = {L"rt_reflect_normal.cs_6_5.hlsl", " && !solid && !any(", " && !any("};
        const Mutation plants_as_solids = {L"rt_reflect_normal.cs_6_5.hlsl", "any(face.normal != 0.f) && !face.plant;", "any(face.normal != 0.f);"};
        const Mutation every_pixel = {L"rt_reflect_normal.cs_6_5.hlsl", "if (!solid) return;", ""};
        const Mutation only_turned = {L"rt_reflect_normal.cs_6_5.hlsl", "LobeNormal(normalize(guide.xyz), PlaneKnown(", "NrdNormal(normalize(guide.xyz), PlaneKnown("};
        struct FaceArm {
          const char* name;
          const std::vector<std::wstring>* defines;
          uint32_t word;
          bool own;                           // the paths' own request
          bool told;                          // the shine is in the paths
          const Mutation* mutation = nullptr;
          bool bound = true;
        };
        for (const FaceArm& arm : {FaceArm{"the paths' own request, the shine in the paths", &paths_own, shine_word::Shipped(true, true), true, true},
                                   FaceArm{"the paths' own request, no shine", &paths_own, 0u, true, false},
                                   FaceArm{"the reflections' request behind the shine of ReSTIR PT", &whole_form, shine_word::Shipped(true, true), false, true},
                                   FaceArm{"the reflections' own shine", &whole_form, shine_word::Shipped(false, false), false, false},
                                   FaceArm{"PLANTED FAULT matte solids as they came", &whole_form, shine_word::Shipped(true, true), false, true, &matte_left},
                                   FaceArm{"PLANTED FAULT plants taken for solids", &paths_own, shine_word::Shipped(true, true), true, true, &plants_as_solids},
                                   FaceArm{"PLANTED FAULT the paths' request writes every pixel", &paths_own, 0u, true, false, &every_pixel},
                                   FaceArm{"PLANTED FAULT turned but not bent", &paths_own, shine_word::Shipped(true, true), true, true, &only_turned},
                                   FaceArm{"PLANTED FAULT in the wiring, the draws' triangles not bound", &paths_own, shine_word::Shipped(true, true), true, true, nullptr, false}}) {
          Pass pass;
          CHECK(make_pass(L"rt_reflect_normal.cs_6_5.hlsl", *arm.defines, &pass, arm.mutation));
          ComPtr<ID3D12Resource> written_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
          fill(written_texture.Get(), held.data(), 16);
          CHECK(execute());
          if (arm.bound) {
            bind_pass(&pass, {{"positions", positions_texture.Get()}, {"sun", sun_texture.Get()}, {"specular_f0_guide", marked_f0_texture.Get()}, {"geo_normals", faces_texture.Get()}, {"guide_normals_written", written_texture.Get()}});
          } else {
            bind_pass(&pass, {{"positions", positions_texture.Get()}, {"sun", sun_texture.Get()}, {"specular_f0_guide", marked_f0_texture.Get()}, {"guide_normals_written", written_texture.Get()}});
          }
          set_uint(&pass, "Settings", "width", WIDTH);
          set_uint(&pass, "Settings", "height", HEIGHT);
          set_uint(&pass, "Paths", "lights_in_bounce", arm.word);
          set_constant(&pass, "Paths", "view_projection", from_above.data(), sizeof(from_above));
          CHECK(dispatch(&pass, WIDTH, HEIGHT));
          const std::vector<uint8_t> written = read(written_texture.Get(), 16);
          std::array<std::array<size_t, 2>, 4> off = {};     // by triangle; without shine, with
          std::array<std::array<size_t, 2>, 4> judged = {};  // where the right answer is another normal than the one it came with, or must be the same bytes
          for (uint32_t y = 0; y < HEIGHT; ++y) {
            for (uint32_t x = 0; x < WIDTH; ++x) {
              if (x % cell_width == 0 || x % cell_width == cell_width - 1 || y % cell_height == 0 || y % cell_height == cell_height - 1) continue;
              if (x / cell_width >= roughnesses.size() || y / cell_height >= view_cosines.size()) continue;
              const size_t index = size_t{y} * WIDTH + x;
              const Vec3 normal = Normalize({held[index][0], held[index][1], held[index][2]});
              const Vec3 view = Normalize({camera.x - positions[index][0], camera.y - positions[index][1], camera.z - positions[index][2]});
              const size_t triangle = triangle_of(x, y);
              if (triangle == BEHIND && std::abs(Dot(normal, view)) < 0.01) continue;  // edge on: rounding decides whether it is turned
              const bool solid = triangle <= BEHIND;
              const size_t shines = dull(x, y) ? 0 : 1;
              std::array<float, 4> got = {};
              std::memcpy(got.data(), written.data() + (index * 16), 16);
              if (!solid && (arm.own || (arm.told && shines == 0))) {
                ++judged[triangle][shines];
                off[triangle][shines] += (std::memcmp(got.data(), held[index].data(), 16) == 0) ? 0 : 1;
                continue;
              }
              const std::array<double, 3> drawn = tw_test::SolidNormal({normal.x, normal.y, normal.z}, {view.x, view.y, view.z});
              const Vec3 expected = solid ? Vec3{drawn[0], drawn[1], drawn[2]} : bend(normal, view);
              const bool right = std::max({std::abs(got[0] - expected.x), std::abs(got[1] - expected.y), std::abs(got[2] - expected.z)}) <= 2.0 / 1024.0 && got[3] == held[index][3];
              judged[triangle][shines] += (Dot(normal, expected) < 0.9999) ? 1 : 0;
              off[triangle][shines] += right ? 0 : 1;
            }
          }
          bool holds = true;
          bool enough = true;
          for (size_t triangle = SOLID; triangle < off.size(); ++triangle) {
            for (size_t shines = 0; shines < 2; ++shines) {
              holds = holds && off[triangle][shines] == 0;
              enough = enough && judged[triangle][shines] > 1000;
            }
          }
          const bool passed = enough && holds == (arm.mutation == nullptr && arm.bound);
          std::printf("%s 18 the draws' triangles, %s: off, without shine / with it: solids %zu / %zu, seen from behind %zu / %zu, plants %zu / %zu, none %zu / %zu%s\n", passed ? "PASS" : "FAIL", arm.name, off[0][0], off[0][1],
                      off[1][0], off[1][1], off[2][0], off[2][1], off[3][0], off[3][1], enough ? "" : "; TOO FEW PIXELS");
          if (!passed) ++failures;
        }
        Pass normals_gaps;
        CHECK(make_pass(L"rt_reflect_normal.cs_6_5.hlsl", {L"REFLECT_WHOLE_FORM", L"CONTROL_PLANE_ACROSS_GAPS"}, &normals_gaps));
        std::vector<std::array<float, 4>> blades = positions;
        for (size_t index = 0; index < blades.size(); ++index) {
          if ((index % WIDTH) % 3 == 1) continue;
          const std::array<float, 3> eye = {static_cast<float>(camera.x), static_cast<float>(camera.y), static_cast<float>(camera.z)};
          for (size_t axis = 0; axis < 3; ++axis) blades[index][axis] = eye[axis] + ((blades[index][axis] - eye[axis]) * 1.5f);
          blades[index][3] *= 1.5f;
        }
        ComPtr<ID3D12Resource> blades_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
        fill(blades_texture.Get(), blades.data(), 16);
        CHECK(execute());
        for (Pass* const pass : {&normals_pass, &normals_gaps}) {
          ComPtr<ID3D12Resource> written_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
          fill(written_texture.Get(), tilted.data(), 16);
          CHECK(execute());
          bind_pass(pass, {{"positions", blades_texture.Get()}, {"sun", sun_texture.Get()}, {"guide_normals_written", written_texture.Get()}});
          set_uint(pass, "Settings", "width", WIDTH);
          set_uint(pass, "Settings", "height", HEIGHT);
          set_constant(pass, "Paths", "view_projection", from_above.data(), sizeof(from_above));
          CHECK(dispatch(pass, WIDTH, HEIGHT));
          const std::vector<uint8_t> written = read(written_texture.Get(), 16);
          size_t blade_pixels = 0;
          size_t pulled = 0;
          size_t off = 0;
          for (uint32_t y = 0; y < HEIGHT; ++y) {
            for (uint32_t x = 1; x < WIDTH; x += 3) {
              if (x % cell_width == 0 || x % cell_width == cell_width - 1 || y % cell_height == 0 || y % cell_height == cell_height - 1) continue;
              if (x / cell_width >= roughnesses.size() || y / cell_height >= view_cosines.size()) continue;
              const size_t index = size_t{y} * WIDTH + x;
              std::array<float, 4> got = {};
              std::memcpy(got.data(), written.data() + (index * 16), 16);
              const Vec3 normal = Normalize({tilted[index][0], tilted[index][1], tilted[index][2]});
              const Vec3 view = Normalize({camera.x - blades[index][0], camera.y - blades[index][1], camera.z - blades[index][2]});
              const double pull = std::max(0.0, 0.0501 - Dot(normal, view)) / 1.05;
              const Vec3 expected = Normalize(mix(normal, 1.0, view, pull));
              ++blade_pixels;
              pulled += (pull > 0.0) ? 1 : 0;
              off += (std::max({std::abs(got[0] - expected.x), std::abs(got[1] - expected.y), std::abs(got[2] - expected.z)}) <= 2.0 / 1024.0) ? 0 : 1;
            }
          }
          const bool passed = (off == 0) == (pass == &normals_pass) && blade_pixels > 1000 && pulled > 1000 && pulled < blade_pixels;
          std::printf("%s 18 a blade one pixel wide%s: %zu of %zu pixels off the pull alone (the pull moves %zu)\n", passed ? "PASS" : "FAIL",
                      (pass == &normals_gaps) ? ", CONTROL CONTROL_PLANE_ACROSS_GAPS" : "", off, blade_pixels, pulled);
          if (!passed) ++failures;
        }
      }

      // 26: NVIDIA's material on the light (PATH_REFLECT_MATERIAL), a cube of 1: eight surfaces side by side in every cell, the last one water.
      constexpr uint32_t PATH_REFLECT_MATERIAL = 134217728u;
      constexpr uint32_t MATERIAL_FRAMES = 16;  // a planted fault: 4
      constexpr uint32_t BORDER = 4;  // round each surface: the built-in filter reads 2 pixels round
      const uint32_t strip_width = cell_width / SURFACES;
      const auto surface_at = [&](uint32_t x) { return std::min<size_t>((x % cell_width) / strip_width, SURFACES - 1); };
      const auto inside = [&](uint32_t x, uint32_t y) {
        const uint32_t in_strip = (x % cell_width) % strip_width;
        return x / cell_width < roughnesses.size() && y / cell_height < view_cosines.size() && (x % cell_width) / strip_width < SURFACES && in_strip >= BORDER
               && in_strip < strip_width - BORDER && y % cell_height >= BORDER && y % cell_height < cell_height - BORDER;
      };
      std::vector<std::array<uint8_t, 4>> f0s(positions.size());
      for (uint32_t y = 0; y < HEIGHT; ++y) {
        for (uint32_t x = 0; x < WIDTH; ++x) f0s[size_t{y} * WIDTH + x] = f0_codes[surface_at(x)];
      }
      ComPtr<ID3D12Resource> f0_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R8G8B8A8_UNORM);
      ComPtr<ID3D12Resource> history_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT);
      ComPtr<ID3D12Resource> meta_history_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16_FLOAT);
      fill(f0_texture.Get(), f0s.data(), 4);
      std::vector<std::array<float, 4>> tilted_away(normals.size());  // part 17's, away from the eye
      for (uint32_t y = 0; y < cell_height * view_cosines.size(); ++y) {
        for (uint32_t x = 0; x < cell_width * roughnesses.size(); ++x) {
          const Vec3& normal = normal_of[1][x / cell_width][y / cell_height];
          tilted_away[size_t{y} * WIDTH + x] = {static_cast<float>(normal.x), static_cast<float>(normal.y), static_cast<float>(normal.z), (surface_at(x) == WATER) ? -1.f : 2.f};
        }
      }
      ComPtr<ID3D12Resource> tilted_away_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
      fill(tilted_away_texture.Get(), tilted_away.data(), 16);
      CHECK(execute());
      const auto trace_material = [&](Pass* rays, Pass* filter, ID3D12Resource* guide_normals, ID3D12Resource* f0, bool material, uint32_t frame) {
        std::map<std::string, ID3D12Resource*> bound = {{"scene", open_scene.tlas.Get()},
                                                        {"position_pool", open_scene.vertices.Get()},
                                                        {"positions", positions_texture.Get()},
                                                        {"sun", sun_texture.Get()},
                                                        {"guide_normals", guide_normals},
                                                        {"guide_roughness", roughness_texture.Get()},
                                                        {"environment", cubes[0].Get()},
                                                        {"reflect_lobe_weight", table_texture.Get()},
                                                        {"specular_accumulated", accumulated_texture.Get()},
                                                        {"specular_meta", meta_texture.Get()},
                                                        {"reflection", reflection_texture.Get()},
                                                        {"specular_open", open_texture.Get()}};
        if (f0 != nullptr) bound["specular_f0_guide"] = f0;
        const uint32_t path_flags = PATH_GUIDES | PATH_REFLECTIONS | PATH_REFLECT_ENVIRONMENT | PATH_SQUARED_LOBE | (material ? PATH_REFLECT_MATERIAL : 0u)
                                    | ((filter == nullptr) ? (PATH_REFLECT_WHOLE | PATH_RAW) : 0u);
        bind_pass(rays, bound);
        set_constant(rays, "Paths", "view_projection", from_above.data(), sizeof(from_above));
        set_float(rays, "Paths", "bounce_range", 10.f);
        set_float(rays, "Paths", "reflection_range", 10.f);
        set_uint(rays, "Paths", "path_samples", 1);
        if (filter != nullptr) {
          for (const char* name : {"scene", "position_pool", "environment", "reflect_lobe_weight"}) bound.erase(name);
          bound["specular_history"] = history_texture.Get();
          bound["specular_meta_history"] = meta_history_texture.Get();
          bind_pass(filter, bound);
        }
        for (Pass* const pass : {rays, filter}) {
          if (pass == nullptr) continue;
          set_uint(pass, "Settings", "width", WIDTH);
          set_uint(pass, "Settings", "height", HEIGHT);
          set_uint(pass, "Settings", "frame", frame);
          set_uint(pass, "Paths", "path_flags", path_flags);
          if (!dispatch(pass, WIDTH, HEIGHT)) std::exit(1);
        }
        return read(reflection_texture.Get(), 8);
      };
      Pass filter_whole;
      CHECK(make_pass(L"rt_reflect_filter.cs_6_5.hlsl", {L"REFLECT_WHOLE_FORM"}, &filter_whole));
      // The strips' means against `light` (material_light or unified_light), the water's left out: within the bar, or within 4 standard errors where the samples
      // cannot tell the bar.
      using Strips = std::vector<std::array<Stats, 3>>;  // [(column x views + row) x SURFACES + surface][channel]
      struct Judged {
        bool holds = true;
        size_t by_noise = 0;
        double worst = -1.0;
        std::array<size_t, 4> at = {};  // the worst sum's column, row, surface, channel
      };
      const auto judge_light = [&](const Strips& strips, const auto& light, double bar) {
        Judged judged;
        for (size_t column = 0; column < roughnesses.size(); ++column) {
          for (size_t row = 0; row < view_cosines.size(); ++row) {
            for (size_t surface = 1; surface < WATER; ++surface) {
              for (size_t channel = 0; channel < 3; ++channel) {
                const Stats& strip = strips[(column * view_cosines.size() + row) * SURFACES + surface][channel];
                const double expected = light[column][row][surface][channel];
                const double off = std::abs(strip.Mean() - expected);
                judged.by_noise += (4.0 * strip.Error() > bar * expected) ? 1 : 0;
                judged.holds = judged.holds && off <= std::max(bar * expected, 4.0 * strip.Error());
                if (off > judged.worst * std::max(expected, 1e-6)) {
                  judged.worst = off / std::max(expected, 1e-6);
                  judged.at = {column, row, surface, channel};
                }
              }
            }
          }
        }
        return judged;
      };
      // At most 2 % of the sums may be the noise's to judge.
      const size_t most_by_noise = roughnesses.size() * view_cosines.size() * (WATER - 1) * 3 / 50;
      struct MaterialArm {
        const char* fault;  // nullptr: must hold; else must fail somewhere
        bool filtered;      // the built-in filter's pair; else the samples as they come
        bool in_filter;     // the fault is the filter's
        Mutation mutation = {};
        bool tilted = false;  // a fault that only tilted normals show
      };
      const std::array<MaterialArm, 11> material_arms = {{
          {nullptr, false, false},
          {nullptr, true, false},
          {"the teaching sample's many bounces", false, false,
           {L"rt_path.hlsli", "if (material && !mirror) current.rgb *= MaterialShineBounces(alpha, n_dot_v, f0);",
            "const float lost = 1.f - LobeMeanWeight(n_dot_v, alpha);\n"
            "  const float3 average = f0 + (saturate(50.f * f0.g) - f0) / 21.f;\n"
            "  if (material && !mirror) current.rgb *= 1.f + average / (1.f - lost * average) * lost;"}},
          {"the many bounces of the roughness, not of its square", false, false, {L"rt_path.hlsli", "current.rgb *= MaterialShineBounces(alpha,", "current.rgb *= MaterialShineBounces(sqrt(alpha),"}},
          {"a far end of 1 at every F0", false, false, {L"material_shine.hlsli", "return f0 + (saturate(50.f * f0.g) - f0) * pow(", "return f0 + (1.f - f0) * pow("}},
          {"no mark on the light", false, false, {L"rt_path.hlsli", "(material && current.a > 0.f) ? 2.f : current.a", "current.a"}},
          {"the material on water", false, false, {L"rt_path.hlsli", "(path_flags & PATH_REFLECT_MATERIAL) != 0u && f0_texel.a < 0.5f;", "(path_flags & PATH_REFLECT_MATERIAL) != 0u;"}},
          {"divided out, not multiplied in", true, true, {L"rt_reflect_filter.cs_6_5.hlsl", "filtered.rgb *= FilterFactor(", "const float3 left_out = FilterFactor("}},
          {"the floor on one side alone", true, true, {L"rt_lobe_material.hlsli", "dot(normal, view)), 0.01f);", "dot(normal, view)), 0.f);"}},
          {"the lobe's bent normal on one side alone", true, false, {L"rt_path.hlsli", "/= FilterFactor(f0, alpha, pixel_normal, view)", "/= FilterFactor(f0, alpha, normal, view)"}, true},
          {"no mark on the filtered light", true, true, {L"rt_reflect_filter.cs_6_5.hlsl", "if (filtered.a > 0.f) filtered.a = 2.f;", ""}},
      }};
      for (const MaterialArm& arm : material_arms) {
        Pass mutated;
        if (arm.fault != nullptr) {
          CHECK(make_pass(arm.in_filter ? L"rt_reflect_filter.cs_6_5.hlsl" : L"rt_path.cs_6_5.hlsl",
                          arm.in_filter ? std::vector<std::wstring>{L"REFLECT_WHOLE_FORM"} : std::vector<std::wstring>{L"REFLECT", L"REFLECT_WHOLE_FORM"}, &mutated, &arm.mutation));
        }
        Pass* const rays = (arm.fault != nullptr && !arm.in_filter) ? &mutated : &reflect_whole;
        Pass* const filter = !arm.filtered ? nullptr : (arm.in_filter ? &mutated : &filter_whole);
        const double bar = arm.filtered ? 0.02 : 0.01;
        for (size_t tilt = arm.tilted ? 1u : 0u; tilt < ((arm.fault == nullptr || arm.tilted) ? 2u : 1u); ++tilt) {
          ID3D12Resource* const guide_normals = (tilt == 0) ? normals_texture.Get() : tilted_away_texture.Get();
          Strips strips(roughnesses.size() * view_cosines.size() * SURFACES);
          // The first frame's bytes without the bit, the F0 there or not: today's form at every pixel, and the water's with the bit.
          const std::vector<uint8_t> today = trace_material(rays, filter, guide_normals, nullptr, false, 1);
          const bool today_kept = arm.fault != nullptr || trace_material(rays, filter, guide_normals, f0_texture.Get(), false, 1) == today;
          size_t marks_wrong = 0;
          size_t water_wrong = 0;
          size_t black_wrong = 0;
          for (uint32_t frame = 1; frame <= ((arm.fault == nullptr) ? MATERIAL_FRAMES : 4u); ++frame) {
            const std::vector<uint8_t> light = trace_material(rays, filter, guide_normals, f0_texture.Get(), true, frame);
            std::array<std::array<size_t, 3>, 42> wrong = {};  // a cell's marks, water and black
            static_assert(std::tuple_size_v<decltype(wrong)> == std::tuple_size_v<Cells> * std::tuple_size_v<Cells::value_type>);
            side_by_side(wrong.size(), [&](size_t cell) {
              const uint32_t column = static_cast<uint32_t>(cell / view_cosines.size());
              const uint32_t row = static_cast<uint32_t>(cell % view_cosines.size());
              std::array<size_t, 3> off = {};
              for (uint32_t y = row * cell_height; y < (row + 1) * cell_height; ++y) {
                for (uint32_t x = column * cell_width; x < (column + 1) * cell_width; ++x) {
                  if (!inside(x, y)) continue;
                  const size_t index = size_t{y} * WIDTH + x;
                  const size_t surface = surface_at(x);
                  if (surface == WATER) {
                    off[1] += (frame == 1 && std::memcmp(&light[index * 8], &today[index * 8], 8) != 0) ? 1 : 0;
                    continue;
                  }
                  off[0] += (half_at(light, (index * 4) + 3) != 2.0) ? 1 : 0;
                  std::array<Stats, 3>& strip = strips[cell * SURFACES + surface];
                  for (size_t channel = 0; channel < 3; ++channel) {
                    const double value = half_at(light, index * 4 + channel);
                    strip[channel].Add(value);
                    off[2] += (surface == 0 && value != 0.0) ? 1 : 0;
                  }
                }
              }
              wrong[cell] = off;
            });
            for (const std::array<size_t, 3>& off : wrong) {
              marks_wrong += off[0];
              water_wrong += off[1];
              black_wrong += off[2];
            }
          }
          const auto [holds, judged_by_noise, worst, at] = judge_light(strips, material_light[tilt], bar);
          const bool known = arm.fault != nullptr || judged_by_noise <= most_by_noise;
          const bool all_hold = holds && known && marks_wrong == 0 && water_wrong == 0 && black_wrong == 0 && today_kept;
          const bool passed = all_hold == (arm.fault == nullptr);
          std::printf("%s 26 NVIDIA's material, %s%s%s%s: %s %.0f %% (worst %.2f %% off at r %.2f n.v %.3f, surface %zu channel %zu: %.5f against %.5f; %zu sums known "
                      "less well than the bar); off: %zu marks, %zu water pixels, %zu values at F0 0; without the bit %s\n",
                      passed ? "PASS" : "FAIL", arm.filtered ? "the built-in filter's pair" : "the samples as they come", (tilt == 0) ? "" : ", normals tilted 30 degrees",
                      (arm.fault != nullptr) ? ", CONTROL " : "", (arm.fault != nullptr) ? arm.fault : "", holds ? "every sum within" : "NOT every sum within", bar * 100.0, worst * 100.0,
                      roughnesses[at[0]], view_cosines[at[1]], at[2], at[3], strips[(at[0] * view_cosines.size() + at[1]) * SURFACES + at[2]][at[3]].Mean(),
                      material_light[tilt][at[0]][at[1]][at[2]][at[3]], judged_by_noise, marks_wrong, water_wrong, black_wrong,
                      (arm.fault != nullptr) ? "not asked" : (today_kept ? "the F0 changes no byte" : "THE F0 CHANGES BYTES"));
          if (!passed) ++failures;
        }
      }
      // The exact picture's own pass over the same surfaces from the player's start: the light the lobe meets, with the material; the water
      // as without it.
      struct ExactArm {
        const char* fault;  // nullptr: must hold; else the light must fail somewhere, or (`water`) the water alone
        Mutation mutation = {};
        bool water = false;
        bool unified = false;   // judged by the unified path tracer's light
        bool word_off = false;  // its bit of the word left out
      };
      const std::array<ExactArm, 8> exact_arms = {{
          {nullptr},
          {"the teaching sample's many bounces",
           {L"rt_reference.cs_6_5.hlsl", "const float3 many_bounces = ((material && !mirror) ? MaterialShineBounces(alpha, max(view_local.z, 0.f), f0) : 1.f);",
            "const float once = 1.f - LobeMeanWeight(max(view_local.z, 0.f), alpha);\n"
            "    const float3 average = f0 + (saturate(50.f * f0.g) - f0) / 21.f;\n"
            "    const float3 many_bounces = ((material && !mirror) ? (1.f + average / (1.f - once * average) * once) : 1.f);"}},
          {"no many bounces", {L"rt_reference.cs_6_5.hlsl", " * many_bounces * met_light", " * met_light"}},
          {.fault = "the material on water", .mutation = {L"rt_reference.cs_6_5.hlsl", "(path_flags & PATH_REFLECT_MATERIAL) != 0u && f0_texel.a < 0.5f;", "(path_flags & PATH_REFLECT_MATERIAL) != 0u;"}, .water = true},
          {.fault = nullptr, .unified = true},
          {.fault = "the form before, its bit left out", .unified = true, .word_off = true},
          {.fault = "no many bounces", .mutation = {L"rt_reference.cs_6_5.hlsl", "const float lost = MaterialLost(LobeShares(max(view_local.z, 0.f), alpha).x);", "const float lost = 1e-9f * MaterialLost(LobeShares(max(view_local.z, 0.f), alpha).x);"}, .unified = true},
          {.fault = "the square of a half metal's mixed F0", .mutation = {L"rt_reference.cs_6_5.hlsl", "const float3 f0_square = MaterialF0Square(MaterialBrightness(guide_albedo[pixel].rgb), f0);", "const float3 f0_square = f0 * f0;"}, .unified = true},
      }};
      const ComPtr<ID3D12Resource> matte_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
      std::vector<std::array<float, 4>> matte(positions.size());
      for (size_t index = 0; index < matte.size(); ++index) {
        const auto grey = static_cast<float>(matte_of[surface_at(static_cast<uint32_t>(index % WIDTH))]);
        matte[index] = {grey, grey, grey, 1.f};
      }
      fill(matte_texture.Get(), matte.data(), 16);
      for (const ExactArm& arm : exact_arms) {
        constexpr uint32_t REF_SAME_START = 1;
        constexpr uint32_t REF_REFLECT_LIGHT = 1u << 16;
        constexpr uint32_t REF_UNIFIED_HITS = 1u << 21;
        constexpr uint32_t SLICES = 8;
        constexpr uint32_t SLICE_SAMPLES = 8;
        constexpr double BAR = 0.01;
        Pass exact_picture;
        CHECK(make_pass(L"rt_reference.cs_6_5.hlsl", {L"REF_REFLECT"}, &exact_picture, (arm.mutation.file != nullptr) ? &arm.mutation : nullptr));
        for (size_t tilt = 0; tilt < ((arm.fault == nullptr) ? 2u : 1u); ++tilt) {
          const auto& expected_light = (arm.unified ? unified_light : material_light)[tilt];
          const ComPtr<ID3D12Resource> sums_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
          bind_pass(&exact_picture, {{"scene", open_scene.tlas.Get()},
                                     {"position_pool", open_scene.vertices.Get()},
                                     {"positions", positions_texture.Get()},
                                     {"sun", sun_texture.Get()},
                                     {"guide_normals", ((tilt == 0) ? normals_texture : tilted_away_texture).Get()},
                                     {"guide_albedo", matte_texture.Get()},
                                     {"guide_roughness", roughness_texture.Get()},
                                     {"specular_f0_guide", f0_texture.Get()},
                                     {"reflect_lobe_weight", table_texture.Get()},
                                     {"environment", cubes[0].Get()},
                                     {"ref_group_sum", sums_texture.Get()}});
          set_uint(&exact_picture, "Settings", "width", WIDTH);
          set_uint(&exact_picture, "Settings", "height", HEIGHT);
          set_constant(&exact_picture, "Paths", "view_projection", from_above.data(), sizeof(from_above));
          set_uint(&exact_picture, "Reference", "ref_word", REF_SAME_START | REF_REFLECT_LIGHT | ((arm.unified && !arm.word_off) ? REF_UNIFIED_HITS : 0u));
          set_uint(&exact_picture, "Reference", "ref_a", SLICE_SAMPLES);
          set_uint(&exact_picture, "Reference", "ref_d", SLICES * SLICE_SAMPLES);
          set_uint(&exact_picture, "Reference", "ref_f", WIDTH);
          set_uint(&exact_picture, "Reference", "ref_g", HEIGHT);
          std::array<std::vector<uint8_t>, 2> pictures;  // without the material, with it
          for (const bool material : {false, true}) {
            fill(sums_texture.Get(), std::vector<std::array<float, 4>>(positions.size()).data(), 16);
            CHECK(execute());
            set_uint(&exact_picture, "Paths", "path_flags", PATH_GUIDES | PATH_REFLECTIONS | PATH_REFLECT_ENVIRONMENT | PATH_SQUARED_LOBE | (material ? PATH_REFLECT_MATERIAL : 0u));
            for (uint32_t slice = 0; slice < SLICES; ++slice) {
              set_uint(&exact_picture, "Reference", "ref_b", slice * SLICE_SAMPLES);
              CHECK(dispatch(&exact_picture, WIDTH, HEIGHT));
            }
            pictures[material ? 1 : 0] = read(sums_texture.Get(), 16);
          }
          const std::vector<uint8_t>& sums = pictures[1];
          Strips strips(roughnesses.size() * view_cosines.size() * SURFACES);
          size_t samples_wrong = 0;
          size_t black_wrong = 0;
          size_t water_pixels = 0;  // with light
          size_t water_wrong = 0;
          for (uint32_t y = 0; y < HEIGHT; ++y) {
            for (uint32_t x = 0; x < WIDTH; ++x) {
              const size_t surface = surface_at(x);
              if (!inside(x, y)) continue;
              const size_t at_byte = (size_t{y} * WIDTH + x) * 16;
              std::array<float, 4> sum;
              std::memcpy(sum.data(), sums.data() + at_byte, 16);
              if (surface == WATER) {
                water_pixels += (sum[0] > 0.f) ? 1 : 0;
                water_wrong += (std::memcmp(sums.data() + at_byte, pictures[0].data() + at_byte, 16) != 0) ? 1 : 0;
                continue;
              }
              samples_wrong += (sum[3] == static_cast<float>(SLICES * SLICE_SAMPLES)) ? 0 : 1;
              for (size_t channel = 0; channel < 3; ++channel) {
                strips[((x / cell_width) * view_cosines.size() + (y / cell_height)) * SURFACES + surface][channel].Add(sum[channel] / double{SLICES * SLICE_SAMPLES});
                black_wrong += (surface == 0 && sum[channel] != 0.f) ? 1 : 0;
              }
            }
          }
          const auto [holds, judged_by_noise, worst, at] = judge_light(strips, expected_light, BAR);
          const bool known = arm.fault != nullptr || judged_by_noise <= most_by_noise;
          // Every arm, a planted fault's too, must have drawn its samples: a pass that writes nothing is no fault seen.
          const bool drawn = known && samples_wrong == 0 && black_wrong == 0 && water_pixels > 1000;
          const bool passed = drawn && holds == (arm.fault == nullptr || arm.water) && (water_wrong != 0) == arm.water;
          std::printf("%s 26 the exact picture's pass%s%s%s%s: %s %.0f %% (worst %.2f %% off at r %.2f n.v %.3f, surface %zu channel %zu: %.5f against %.5f; %zu sums known less well "
                      "than the bar); off: %zu pixels' samples, %zu values at F0 0, %zu of %zu water pixels\n",
                      passed ? "PASS" : "FAIL", arm.unified ? ", as unified path tracing has it" : "", (tilt == 0) ? "" : ", normals tilted 30 degrees",
                      (arm.fault != nullptr) ? ", CONTROL " : "", (arm.fault != nullptr) ? arm.fault : "", holds ? "every sum within" : "NOT every sum within", BAR * 100.0, worst * 100.0, roughnesses[at[0]], view_cosines[at[1]], at[2], at[3],
                      strips[(at[0] * view_cosines.size() + at[1]) * SURFACES + at[2]][at[3]].Mean(), expected_light[at[0]][at[1]][at[2]][at[3]], judged_by_noise, samples_wrong,
                      black_wrong, water_wrong, water_pixels);
          if (!passed) ++failures;
        }
      }
      // The specular albedo Ray Reconstruction gets, by the bent normal: the guide's formula worked out in doubles.
      const auto albedo = [&](size_t surface, size_t channel, double roughness_guide, double c) {
        const double a = roughness_guide * roughness_guide;
        const double a3 = a * a * a;
        const double bias = ((0.99044 - 1.28514 * c) + (1.29678 - 0.755907 * c) * a)
                            / ((1.0 + 2.92338 * c + 59.4188 * c * c * c) + (20.3225 - 27.0302 * c + 222.592 * c * c * c) * a + (121.563 + 626.13 * c + 316.627 * c * c * c) * a3);
        const double scale = ((0.0365463 + 3.32707 * c) + (9.0632 - 9.04756 * c) * a)
                             / ((1.0 + 3.59685 * c * c - 1.36772 * c * c * c) + (9.04401 - 16.3174 * c * c + 9.22949 * c * c * c) * a + (5.56589 + 19.7886 * c * c - 20.2123 * c * c * c) * a3);
        return std::clamp(f0_of(surface, channel) * std::max(scale, 0.0) + std::max(bias * far_end(surface), 0.0), 0.0, 1.0);
      };
      struct AlbedoArm {
        const char* fault;
        Mutation mutation = {};
      };
      const std::array<AlbedoArm, 5> albedo_arms = {{
          {nullptr},
          {"the guide's own normal", {L"rt_reflect_normal.cs_6_5.hlsl", "guide_roughness[id], dot(normal, view)", "guide_roughness[id], dot(normalize(guide.xyz), view)"}},
          {"F0 without its power", {L"rt_reflect_normal.cs_6_5.hlsl", "RrSpecularAlbedo(LobeF0(specular_f0_guide[id].rgb)", "RrSpecularAlbedo((specular_f0_guide[id].rgb)"}},
          {"the water's too", {L"rt_reflect_normal.cs_6_5.hlsl", "if (guide.a >= 0.f && any(", "if (any("}},
          {"the type of 8 bits a channel", {L"rt_reflect_normal.cs_6_5.hlsl", "RWTexture2D<float4> specular_albedo_written", "RWTexture2D<unorm float4> specular_albedo_written"}},
      }};
      const DirectX::PackedVector::XMFLOAT3PK old_colour(90.f / 255.f, 91.f / 255.f, 92.f / 255.f);
      const std::vector<uint32_t> old_albedo(positions.size(), old_colour.v);
      for (const AlbedoArm& arm : albedo_arms) {
        Pass mutated;
        if (arm.fault != nullptr) CHECK(make_pass(L"rt_reflect_normal.cs_6_5.hlsl", {L"REFLECT_WHOLE_FORM"}, &mutated, &arm.mutation));
        Pass* const pass = (arm.fault == nullptr) ? &normals_pass : &mutated;
        ComPtr<ID3D12Resource> written_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
        ComPtr<ID3D12Resource> albedo_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R11G11B10_FLOAT);  // dlaa_bridge.hpp's
        fill(written_texture.Get(), tilted_away.data(), 16);
        fill(albedo_texture.Get(), old_albedo.data(), 4);
        CHECK(execute());
        bind_pass(pass, {{"positions", positions_texture.Get()},
                         {"sun", sun_texture.Get()},
                         {"guide_roughness", roughness_texture.Get()},
                         {"specular_f0_guide", f0_texture.Get()},
                         {"guide_normals_written", written_texture.Get()},
                         {"specular_albedo_written", albedo_texture.Get()}});
        set_uint(pass, "Settings", "width", WIDTH);
        set_uint(pass, "Settings", "height", HEIGHT);
        set_constant(pass, "Paths", "view_projection", from_above.data(), sizeof(from_above));
        CHECK(dispatch(pass, WIDTH, HEIGHT));
        const std::vector<uint8_t> written = read(albedo_texture.Get(), 4);
        // The shader's type is the format's kind: written through another one the value is not defined.
        D3D12_SHADER_INPUT_BIND_DESC declared = {};
        CHECK(SUCCEEDED(pass->reflection->GetResourceBindingDescByName("specular_albedo_written", &declared)));
        const bool floats = declared.ReturnType == D3D_RETURN_TYPE_FLOAT;
        struct Seen {
          std::array<size_t, 2> pixels = {};  // that keep the guide's, that get their own
          std::array<size_t, 2> off = {};
          double worst = 0.0;
        };
        std::vector<Seen> lines(HEIGHT);
        side_by_side(lines.size(), [&](size_t line) {
          const uint32_t y = static_cast<uint32_t>(line);
          Seen seen;
          for (uint32_t x = 0; x < WIDTH; ++x) {
            if (!inside(x, y)) continue;
            const size_t index = size_t{y} * WIDTH + x;
            const Vec3 view = eye_from(positions[index]);
            const Vec3 normal = Normalize({tilted_away[index][0], tilted_away[index][1], tilted_away[index][2]});
            const double over = 2.0 * Dot(normal, view) * normal.y - view.y - std::min(0.98 * view.y, 0.01);
            if (std::abs(over) < 1e-3) continue;  // the bend begins here: either is right
            const size_t surface = surface_at(x);
            const size_t kind = (over < 0.0 && surface != WATER) ? 1 : 0;
            DirectX::PackedVector::XMFLOAT3PK texel;
            std::memcpy(&texel.v, &written[index * 4], sizeof(texel.v));
            ++seen.pixels[kind];
            if (kind == 0) {
              seen.off[0] += (texel.v != old_albedo[index]) ? 1 : 0;
              continue;
            }
            DirectX::XMFLOAT3 colour;
            DirectX::XMStoreFloat3(&colour, DirectX::PackedVector::XMLoadFloat3PK(&texel));
            const std::array<double, 3> stored = {colour.x, colour.y, colour.z};
            const double n_dot_v = Dot(bent_by(normal, away_share[index]), view);
            double distance = 0.0;
            for (size_t channel = 0; channel < 3; ++channel) {
              const double expected = albedo(surface, channel, roughness[index], n_dot_v);
              int exponent = 0;
              std::frexp(expected, &exponent);
              const double step = std::ldexp(1.0, exponent - ((channel == 2) ? 6 : 7));  // 6 bits behind the leading one, blue 5
              distance = std::max(distance, (std::abs(stored[channel] - expected) - step) * 255.0);
            }
            seen.off[1] += (distance > 1.0) ? 1 : 0;
            seen.worst = std::max(seen.worst, distance);
          }
          lines[line] = seen;
        });
        std::array<size_t, 2> pixels = {};
        std::array<size_t, 2> off = {};
        double worst = 0.0;
        for (const Seen& seen : lines) {
          for (size_t kind = 0; kind < 2; ++kind) {
            pixels[kind] += seen.pixels[kind];
            off[kind] += seen.off[kind];
          }
          worst = std::max(worst, seen.worst);
        }
        const bool passed = (off[0] + off[1] == 0 && floats) == (arm.fault == nullptr) && pixels[0] > 1000 && pixels[1] > 1000;
        std::printf("%s 26 Ray Reconstruction's specular albedo about the bent normal%s%s: %zu of %zu bent pixels more than 1/255 and a step off (worst %.2f), %zu of %zu others "
                    "written, the shader's type %s\n",
                    passed ? "PASS" : "FAIL", (arm.fault != nullptr) ? ", CONTROL " : "", (arm.fault != nullptr) ? arm.fault : "", off[1], pixels[1], worst, off[0], pixels[0],
                    floats ? "float" : "NOT float");
        if (!passed) ++failures;
      }
      // 24. Far Water From Waves: a cell each eye height, azimuth, mean and spread of the waves; the river's two words in water_lobe.
      {
        constexpr uint32_t RIVER_COLUMNS = 32;
        constexpr uint32_t RIVER_ROWS = 20;
        CHECK(views.size() <= size_t{RIVER_COLUMNS} * RIVER_ROWS);
        const auto view_of = [](uint32_t x, uint32_t y) { return size_t{y / (HEIGHT / RIVER_ROWS)} * RIVER_COLUMNS + x / (WIDTH / RIVER_COLUMNS); };

        ComPtr<ID3D12Resource> river_positions_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
        ComPtr<ID3D12Resource> river_words_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32_UINT);
        const auto lay_out = [&](const std::vector<Waves>& cells, const std::vector<std::array<uint32_t, 2>>& cell_words) {
          std::vector<std::array<float, 4>> river_positions(positions.size(), {0.f, 0.f, 0.f, 0.f});
          std::vector<std::array<uint32_t, 2>> river_words(positions.size(), {0u, 0u});
          for (uint32_t y = 0; y < HEIGHT; ++y) {
            for (uint32_t x = 0; x < WIDTH; ++x) {
              const size_t index = size_t{y} * WIDTH + x;
              const size_t view = view_of(x, y);
              if (view >= cells.size()) continue;
              const Vec3& v = cells[view].view;
              river_positions[index] = {static_cast<float>(camera.x - 10.0 * v.x), static_cast<float>(camera.y - 10.0 * v.y), static_cast<float>(camera.z - 10.0 * v.z), 10.f};
              river_words[index] = cell_words[view];
            }
          }
          fill(river_positions_texture.Get(), river_positions.data(), 16);
          fill(river_words_texture.Get(), river_words.data(), 8);
        };
        lay_out(views, view_words);
        ComPtr<ID3D12Resource> river_roughness_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT);
        const std::vector<float> river_roughness(positions.size(), 0.352f);  // squared .124
        fill(river_roughness_texture.Get(), river_roughness.data(), 4);
        const D3D12_HEAP_PROPERTIES river_heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
        const D3D12_RESOURCE_DESC river_cube_desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = CUBE, .Height = CUBE, .DepthOrArraySize = 6, .MipLevels = 1,
                                                     .Format = DXGI_FORMAT_R8G8B8A8_UNORM, .SampleDesc = {.Count = 1}, .Flags = D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS};
        ComPtr<ID3D12Resource> river_cube;
        CHECK(SUCCEEDED(device->CreateCommittedResource(&river_heap, D3D12_HEAP_FLAG_NONE, &river_cube_desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&river_cube))));
        for (UINT face = 0; face < 6; ++face) {
          D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
          uint64_t total = 0;
          device->GetCopyableFootprints(&river_cube_desc, face, 1, 0, &footprint, nullptr, nullptr, &total);
          CHECK(footprint.Footprint.RowPitch == CUBE * 4);
          staging.push_back(upload(cube_texels.data() + size_t{face} * CUBE * CUBE, total));
          const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = river_cube.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = face};
          const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = staging.back().Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
          list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        }
        CHECK(execute());

        constexpr uint32_t LIGHTS_WATER_LOBE = 1u << 26;
        struct RiverRun {
          const char* fault;  // nullptr: the shipped pass
          std::vector<Edit> edits;
        };
        const std::string RAY_CALL = "direction = WaterFacetRay(UnpackWaterLobe(WaterLobeWords(id)), view, draw, facet_density);";
        const std::string STRETCH = "const float2 stretched = ROOT_2 * float2(spread.x * view.x + spread.y * view.z, spread.z * view.z);";
        const std::vector<RiverRun> river_runs = {
            {nullptr, {}},
            {"P1 GGX's slopes",
             {{"  const float2 turned = -float2(turn.x * slope.x - turn.y * slope.y, turn.y * slope.x + turn.x * slope.y);",
               "  const float3 ggx_view = normalize(float3(stretched, max(seen_mean, 1e-3f)));\n"
               "  const float ggx_z = (1.f - random.y) * (1.f + ggx_view.z) - ggx_view.z;\n"
               "  const float ggx_side = sqrt(saturate(1.f - ggx_z * ggx_z));\n"
               "  const float3 ggx = float3(ggx_side * cos(6.2831853f * random.x), ggx_side * sin(6.2831853f * random.x), ggx_z) + ggx_view;\n"
               "  const float2 turned = ggx.xy / max(ggx.z, 1e-6f);"}}},
            {"P2 the root of 2 left out", {{"static const float ROOT_2 = 1.41421356f;", "static const float ROOT_2 = 1.f;"}}},
            {"P3 round the mean normal turned to the eye",
             {{RAY_CALL,
               "{\n      WaterLobe near_lobe = UnpackWaterLobe(WaterLobeWords(id));\n"
               "      const float3x3 near_basis = Basis(ViewFacingNormal(near_lobe.normal, view));\n"
               "      const float3 near_view = mul(near_basis, view);\n      near_lobe.normal = float3(0.f, 1.f, 0.f);\n"
               "      const float3 near_ray = WaterFacetRay(near_lobe, near_view.xzy, draw, facet_density);\n"
               "      direction = mul(near_ray.xzy, near_basis);\n      direction.y = abs(direction.y);\n    }"}}},
            {"P5 the spread's triangle turned over",
             {{STRETCH, "const float2 stretched = ROOT_2 * float2(spread.x * view.x, spread.y * view.x + spread.z * view.z);"},
              {"float2(spread.x * turned.x, spread.y * turned.x + spread.z * turned.y)", "float2(spread.x * turned.x + spread.y * turned.y, spread.z * turned.y)"}}},
            {"P6 no correlation", {{"const float3 spread = lobe.spread;\n  // The view", "const float3 spread = float3(lobe.spread.x, 0.f, lobe.spread.z);\n  // The view"}}},
            {"P7 rays not turned up", {{"return float3(ray.x, abs(ray.y), ray.z);", "return ray;"}}},
            {"P10 the view's x and z changed over",
             {{STRETCH, "const float2 stretched = ROOT_2 * float2(spread.x * view.z + spread.y * view.x, spread.z * view.x);"}}},
            {"P11 the least weight left out", {{"static const float LEAST_SEEN = 0.001f;", "static const float LEAST_SEEN = 1e-12f;"}}},
            {"P12 the tangent without its sign", {{"const float tan_theta = across / seen_mean;", "const float tan_theta = across / max(seen_mean, 1e-6f);"}}},
            {"P15 GGX's mean weight left on", {{"round_normal || waves || material) ? 1.f", "round_normal || material) ? 1.f"}}},
            {"P15 GGX's weight left on", {{"(mirror || off_facet) ? 1.f", "mirror ? 1.f"}}},
            {"P16 the mean's size alone",
             {{"seen_mean = (seen_mean < 0.f) ? min(seen_mean, -1e-6f) : max(seen_mean, 1e-6f);", "seen_mean = max(abs(seen_mean), 1e-6f);"}}},
        };
        const auto make_river = [&](const std::vector<Edit>& edits, Pass* river) {
          if (!make_pass(L"rt_path.cs_6_5.hlsl", {L"REFLECT", L"REFLECT_WHOLE_FORM"}, river, edits)) return false;
          bind_pass(river, {{"scene", open_scene.tlas.Get()},
                            {"position_pool", open_scene.vertices.Get()},
                            {"positions", river_positions_texture.Get()},
                            {"sun", sun_texture.Get()},
                            {"guide_normals", normals_texture.Get()},
                            {"guide_roughness", river_roughness_texture.Get()},
                            {"water_lobe", river_words_texture.Get()},
                            {"environment", river_cube.Get()},
                            {"reflect_lobe_weight", table_texture.Get()},
                            {"reflection", reflection_texture.Get()}});
          set_uint(river, "Settings", "width", WIDTH);
          set_uint(river, "Settings", "height", HEIGHT);
          set_uint(river, "Paths", "path_flags", PATH_GUIDES | PATH_REFLECTIONS | PATH_RAW | PATH_REFLECT_WHOLE | PATH_REFLECT_ENVIRONMENT | PATH_SQUARED_LOBE);
          set_uint(river, "Paths", "lights_in_bounce", LIGHTS_WATER_LOBE);
          set_uint(river, "Paths", "path_samples", 8);
          set_float(river, "Paths", "bounce_range", 10.f);
          set_float(river, "Paths", "reflection_range", 10.f);
          return true;
        };
        for (const RiverRun& run : river_runs) {
          Pass river;
          CHECK(make_river(run.edits, &river));
          std::vector<std::array<double, 4>> sums(views.size());
          size_t broken = 0;
          const uint32_t frames = (run.fault == nullptr) ? 10 : 2;
          for (uint32_t frame = 1; frame <= frames; ++frame) {
            set_uint(&river, "Settings", "frame", frame);
            CHECK(dispatch(&river, WIDTH, HEIGHT));
            const std::vector<uint8_t> light = read(reflection_texture.Get(), 8);
            for (uint32_t y = 0; y < HEIGHT; ++y) {
              for (uint32_t x = 0; x < WIDTH; ++x) {
                const size_t view = view_of(x, y);
                if (view >= views.size()) continue;
                const size_t index = size_t{y} * WIDTH + x;
                std::array<double, 3> seen;
                for (size_t channel = 0; channel < 3; ++channel) seen[channel] = half_at(light, index * 4 + channel);
                if (!std::isfinite(seen[0] + seen[1] + seen[2])) {
                  ++broken;
                  continue;
                }
                for (size_t channel = 0; channel < 3; ++channel) sums[view][channel] += seen[channel];
                sums[view][3] += 1.0;
              }
            }
          }
          std::array<double, 3> worst = {};
          std::array<size_t, 3> worst_view = {};
          for (size_t view = 0; view < views.size(); ++view) {
            for (size_t channel = 0; channel < 3; ++channel) {
              const double off = std::abs(sums[view][channel] / sums[view][3] - ((channel == 0) ? 1.0 : river_expected[view][channel - 1]));
              if (off > worst[channel]) {
                worst[channel] = off;
                worst_view[channel] = view;
              }
            }
          }
          const bool holds = broken == 0 && worst[0] <= 0.002 && worst[1] <= 0.01 && worst[2] <= 0.01;
          const bool passed = holds == (run.fault == nullptr);
          std::printf("%s 24 a river's waves, %zu views%s%s: worst off in a white sky %.4f (bar .002), over a bank %.4f, with towers %.4f (bar .01; views %zu, %zu, %zu), "
                      "%zu broken values\n", passed ? "PASS" : "FAIL", views.size(), (run.fault != nullptr) ? ", FAULT " : "", (run.fault != nullptr) ? run.fault : "", worst[0],
                      worst[1], worst[2], worst_view[0], worst_view[1], worst_view[2], broken);
          if (!passed) ++failures;
        }

        // F4: Flatter Waves' words, one wave with no spread (water_effects.hpp PatchFlatWaves), up to 14 degrees toward the eye and away from it. Its ray
        // turned up is NVIDIA's [Godot fork 49a825d shaders/raytracing/brdf_inc.glsl:1036 mirrorDirectionAcrossPlane].
        {
          std::vector<Waves> one_wave;
          std::vector<std::array<uint32_t, 2>> one_wave_words;
          std::vector<std::array<double, 2>> one_wave_expected;
          for (const double lean : {0.0, 0.08, -0.08, 0.25, -0.25}) {
            for (const double azimuth : AZIMUTHS) {
              for (const double eye : EYES) {
                const std::array<double, 2> along = {std::cos(azimuth * PI / 180.0), std::sin(azimuth * PI / 180.0)};
                one_wave_words.push_back(pack({lean * along[0], lean * along[1]}, 0.0, 0.0, 0.0));
                Waves waves = {.view = {std::cos(eye * PI / 180.0) * along[0], std::sin(eye * PI / 180.0), std::cos(eye * PI / 180.0) * along[1]}};
                unpack(one_wave_words.back(), &waves);
                const Vec3 facet = Normalize({waves.mean[0], 1.0, waves.mean[1]});
                const double cosine = 2.0 * Dot(waves.view, facet);
                one_wave_expected.push_back(sky_at({cosine * facet.x - waves.view.x, std::abs(cosine * facet.y - waves.view.y), cosine * facet.z - waves.view.z}));
                one_wave.push_back(waves);
              }
            }
          }
          lay_out(one_wave, one_wave_words);
          CHECK(execute());
          const std::vector<RiverRun> one_wave_runs = {{nullptr, {}}, {"P7 rays not turned up", {{"return float3(ray.x, abs(ray.y), ray.z);", "return ray;"}}}};
          for (const RiverRun& run : one_wave_runs) {
            Pass river;
            CHECK(make_river(run.edits, &river));
            std::array<std::vector<uint8_t>, 2> lights;
            for (uint32_t frame = 0; frame < 2; ++frame) {
              set_uint(&river, "Settings", "frame", frame + 1);
              CHECK(dispatch(&river, WIDTH, HEIGHT));
              lights[frame] = read(reflection_texture.Get(), 8);
            }
            double worst = 0.0;
            size_t broken = 0;
            for (uint32_t y = 0; y < HEIGHT; ++y) {
              for (uint32_t x = 0; x < WIDTH; ++x) {
                const size_t view = view_of(x, y);
                if (view >= one_wave.size()) continue;
                const std::array<double, 3> expected = {1.0, one_wave_expected[view][0], one_wave_expected[view][1]};
                for (size_t channel = 0; channel < 3; ++channel) {
                  const double off = std::abs(half_at(lights[0], (size_t{y} * WIDTH + x) * 4 + channel) - expected[channel]);
                  if (std::isfinite(off)) {
                    worst = std::max(worst, off);
                  } else {
                    ++broken;
                  }
                }
              }
            }
            const bool still = lights[0] == lights[1];
            const bool passed = (broken == 0 && worst <= 0.002 && still) == (run.fault == nullptr);
            std::printf("%s 17 F4 one wave and no spread, %zu views%s%s: worst off its mirrored ray's light %.4f (bar .002), two frames %s, %zu broken values\n", passed ? "PASS" : "FAIL",
                        one_wave.size(), (run.fault != nullptr) ? ", FAULT " : "", (run.fault != nullptr) ? run.fault : "", worst, still ? "equal" : "DIFFER", broken);
            if (!passed) ++failures;
          }
        }

        // Rays that meet something: under the roof of light 1 the left half is the river, the right half ground of the same guide. The reuse of
        // the bounce's reservoirs must leave the river's light as it is, bit for bit, and must change the ground's.
        std::vector<std::array<uint32_t, 2>> half_words(positions.size(), {0u, 0u});
        for (size_t index = 0; index < half_words.size(); ++index) {
          if (index % WIDTH < WIDTH / 2) half_words[index] = pack({0.0, 0.0}, 0.088, 0.081, 0.0);
        }
        ComPtr<ID3D12Resource> half_words_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32_UINT);
        fill(half_words_texture.Get(), half_words.data(), 8);
        CHECK(execute());
        const auto river_request = [&](Pass* pass, uint32_t extra) {
          const std::map<std::string, ID3D12Resource*> bound = {{"scene", roofed_scene.tlas.Get()},
                                                                {"position_pool", roofed_scene.vertices.Get()},
                                                                {"positions", positions_texture.Get()},
                                                                {"sun", sun_texture.Get()},
                                                                {"guide_normals", normals_texture.Get()},
                                                                {"guide_roughness", river_roughness_texture.Get()},
                                                                {"previous_color", white_texture.Get()},
                                                                {"previous_positions", seen_roof_texture.Get()},
                                                                {"water_lobe", half_words_texture.Get()},
                                                                {"surface_origins", origins_texture.Get()},
                                                                {"reuse_samples", samples_texture.Get()},
                                                                {"reuse_data", data_texture.Get()},
                                                                {"specular_hit_distance", hit_distance_texture.Get()},
                                                                {"nrd_reflection", nrd_texture.Get()}};
          bind_pass(pass, bound);
          set_uint(pass, "Settings", "width", WIDTH);
          set_uint(pass, "Settings", "height", HEIGHT);
          set_uint(pass, "Settings", "frame", 1);
          set_uint(pass, "Paths", "path_flags", PATH_GUIDES | PATH_REFLECTIONS | PATH_SQUARED_LOBE | PATH_HISTORY_VALID | PATH_RAW | PATH_NRD | extra);
          set_uint(pass, "Paths", "lights_in_bounce", LIGHTS_WATER_LOBE);
          set_uint(pass, "Paths", "path_samples", 1);
          set_uint(pass, "Paths", "bounce_width", WIDTH);
          set_uint(pass, "Paths", "bounce_height", HEIGHT);
          set_uint(pass, "Paths", "bounce_scale", 1);
          set_float(pass, "Paths", "bounce_range", 10.f);
          set_float(pass, "Paths", "sky_range", 1.0e4f);
          set_float(pass, "Paths", "reflection_range", 1.0e4f);
          set_constant(pass, "Paths", "previous_view_projection", to_centre.data(), sizeof(to_centre));
          return dispatch(pass, WIDTH, HEIGHT);
        };
        // The pixels of the river (0) and the ground (1) where two reads differ in their first `bytes`.
        const auto differ = [&](const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, size_t texel, std::array<size_t, 2>* count) {
          for (size_t index = 0; index < positions.size(); ++index) {
            if (std::memcmp(a.data() + index * texel, b.data() + index * texel, texel) != 0) ++(*count)[(index % WIDTH < WIDTH / 2) ? 0 : 1];
          }
        };
        // The pass that bends the guides' normals (rt_reflect_normal.cs_6_5.hlsl) leaves a river's bits as they came, its rays leave about the waves'
        // mean, which the guide holds; the ground's beside it, turned 30 degrees away from the eye, are bent.
        std::vector<std::array<float, 4>> away(positions.size());
        for (size_t index = 0; index < positions.size(); ++index) {
          const double x = positions[index][0] - camera.x;
          const double z = positions[index][2] - camera.z;
          const double far_off = std::max(std::sqrt(x * x + z * z), 1e-6);
          away[index] = {static_cast<float>(0.5 * x / far_off), 0.8660254f, static_cast<float>(0.5 * z / far_off), 0.f};
        }
        for (const bool fault : {false, true}) {
          Pass bends;
          CHECK(make_pass(L"rt_reflect_normal.cs_6_5.hlsl",
                          fault ? std::vector<std::wstring>{L"REFLECT_WHOLE_FORM", L"MUTANT_REFLECT_NORMAL_RIVERS"} : std::vector<std::wstring>{L"REFLECT_WHOLE_FORM"}, &bends));
          ComPtr<ID3D12Resource> bent_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
          fill(bent_texture.Get(), away.data(), 16);
          CHECK(execute());
          std::map<std::string, ID3D12Resource*> bound = {{"positions", positions_texture.Get()}, {"sun", sun_texture.Get()}, {"guide_normals_written", bent_texture.Get()}};
          if (!fault) bound.insert({"water_lobe", half_words_texture.Get()});
          bind_pass(&bends, bound);
          set_uint(&bends, "Settings", "width", WIDTH);
          set_uint(&bends, "Settings", "height", HEIGHT);
          set_uint(&bends, "Paths", "lights_in_bounce", LIGHTS_WATER_LOBE);
          set_constant(&bends, "Paths", "view_projection", from_above.data(), sizeof(from_above));
          CHECK(dispatch(&bends, WIDTH, HEIGHT));
          std::vector<uint8_t> came(away.size() * 16);
          std::memcpy(came.data(), away.data(), came.size());
          std::array<size_t, 2> bent = {};
          differ(came, read(bent_texture.Get(), 16), 16, &bent);
          const bool passed = bent[1] > 1000 && (bent[0] == 0) == !fault;
          std::printf("%s 24 the guides' normals after the pass that bends them%s: %zu of the river's changed, %zu of the ground's\n", passed ? "PASS" : "FAIL",
                      fault ? ", FAULT P20 the river's too" : "", bent[0], bent[1]);
          if (!passed) ++failures;
        }
        const std::string REUSE_JOIN = "  if ((path_flags & PATH_REFLECT_REUSE) != 0u && traced && !past && !served && !mirror && alpha >= REFLECT_REUSE_ALPHA";
        const std::vector<RiverRun> reuse_runs = {
            {nullptr, {}},
            {"P14 the rays' share an eighth", {{" && !FollowsWaves(id, view)) {", ") {"}}},
            {"P14b the bounce's sample joins", {{REUSE_JOIN + " && !waves) {", REUSE_JOIN + ") {"}}},
        };
        for (const RiverRun& run : reuse_runs) {
          Pass river;
          CHECK(make_pass(L"rt_path.cs_6_5.hlsl", {L"REFLECT"}, &river, run.edits));
          CHECK(river_request(&river, 0u));
          const std::vector<uint8_t> alone_light = read(nrd_texture.Get(), 16);
          const std::vector<uint8_t> alone_distance = read(hit_distance_texture.Get(), 4);
          double river_light = 0.0;
          size_t river_pixels = 0;  // the views' cells leave the picture's last rows without a surface
          for (size_t index = 0; index < positions.size(); ++index) {
            if (index % WIDTH >= WIDTH / 2 || positions[index][3] <= 0.f) continue;
            float red = 0.f;
            std::memcpy(&red, alone_light.data() + index * 16, 4);
            river_light += red;
            ++river_pixels;
          }
          river_light /= static_cast<double>(river_pixels);
          std::array<size_t, 2> changed = {};
          CHECK(river_request(&river, PATH_REFLECT_REUSE));
          differ(alone_light, read(nrd_texture.Get(), 16), 16, &changed);
          differ(alone_distance, read(hit_distance_texture.Get(), 4), 4, &changed);
          const bool ground = changed[1] != 0;
          const bool holds = changed[0] == 0 && std::abs(river_light - 1.0) < 1e-3;
          const bool right = ground && holds == (run.fault == nullptr);
          std::printf("%s 24 under a roof of light 1%s%s: the river's light %.4f; from ReSTIR GI %zu river and %zu ground values change%s\n", right ? "PASS" : "FAIL",
                      (run.fault != nullptr) ? ", FAULT " : "", (run.fault != nullptr) ? run.fault : "", river_light, changed[0], changed[1],
                      ground ? "" : " (VOID: the ground's did not change)");
          if (!right) ++failures;
        }
      }
    }
  }

  positions = {};
  away_share = {};
  cube_texels = {};

  // Part 3: PathTraceTexel's sky on open surfaces. A patch a normal, 100 m from the camera against its normal, on its own
  // quad (2 m), the patches apart beyond the 10 m the paths look.
  if (asked_for({3})) {
    constexpr uint32_t COLUMNS = 8;
    const uint32_t rows = (static_cast<uint32_t>(surface_normals.size()) + COLUMNS - 1) / COLUMNS;
    const uint32_t cell_width = WIDTH / COLUMNS;
    const uint32_t cell_height = HEIGHT / rows;
    std::vector<std::array<float, 4>> positions(size_t{WIDTH} * HEIGHT, {0.f, 0.f, 0.f, 0.f});
    std::vector<std::array<float, 4>> normals(positions.size(), {0.f, 0.f, 0.f, 0.f});
    std::vector<std::array<float, 3>> quads;
    for (size_t patch = 0; patch < surface_normals.size(); ++patch) {
      const Vec3 n = surface_normals[patch];
      const Vec3 u = Normalize(Cross((std::abs(n.y) < 0.9) ? Vec3{0.0, 1.0, 0.0} : Vec3{1.0, 0.0, 0.0}, n));
      const Vec3 v = Cross(n, u);
      const Vec3 centre = {-100.0 * n.x, -100.0 * n.y, -100.0 * n.z};
      quad(&quads, centre, {u.x, u.y, u.z}, {v.x, v.y, v.z});
      const std::array<float, 4> normal = {static_cast<float>(n.x), static_cast<float>(n.y), static_cast<float>(n.z), 0.f};
      for (uint32_t y = 0; y < cell_height; ++y) {
        for (uint32_t x = 0; x < cell_width; ++x) {
          const double s = (x - (cell_width - 1) * 0.5) * PATCH / cell_width;
          const double r = (y - (cell_height - 1) * 0.5) * PATCH / cell_height;
          const Vec3 at = {centre.x + u.x * s + v.x * r, centre.y + u.y * s + v.y * r, centre.z + u.z * s + v.z * r};
          const size_t index = size_t{(patch / COLUMNS) * cell_height + y} * WIDTH + (patch % COLUMNS) * cell_width + x;
          positions[index] = {static_cast<float>(at.x), static_cast<float>(at.y), static_cast<float>(at.z), static_cast<float>(std::sqrt(Dot(at, at)))};
          normals[index] = normal;
        }
      }
    }
    ComPtr<ID3D12Resource> positions_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    ComPtr<ID3D12Resource> normals_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    ComPtr<ID3D12Resource> sun_texture = texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
    // the helper's format
    ComPtr<ID3D12Resource> bounce_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT);
    fill(positions_texture.Get(), positions.data(), 16);
    fill(normals_texture.Get(), normals.data(), 16);
    CHECK(execute());
    const Scene scene = build_scene(quads);
    Pass paths;
    CHECK(make_pass(L"rt_path.cs_6_5.hlsl", {}, &paths));
    constexpr uint32_t PATH_GUIDES = 64u;
    constexpr uint32_t PATH_AMBIENT = 262144u;
    constexpr uint32_t PATH_KEEP_CUBE = 1073741824u;
    const auto bind_paths = [&](std::map<std::string, ID3D12Resource*> bound) {
      bound.insert({{"scene", scene.tlas.Get()},
                    {"position_pool", scene.vertices.Get()},
                    {"positions", positions_texture.Get()},
                    {"sun", sun_texture.Get()},
                    {"guide_normals", normals_texture.Get()},
                    {"bounce", bounce_texture.Get()}});
      bind_pass(&paths, bound);
      set_uint(&paths, "Settings", "width", WIDTH);
      set_uint(&paths, "Settings", "height", HEIGHT);
      set_uint(&paths, "Paths", "bounce_width", WIDTH);
      set_uint(&paths, "Paths", "bounce_height", HEIGHT);
      set_uint(&paths, "Paths", "bounce_scale", 1);
      set_uint(&paths, "Paths", "path_flags", PATH_GUIDES | PATH_AMBIENT | PATH_KEEP_CUBE);
      set_uint(&paths, "Paths", "path_samples", SKY_SAMPLES);
      set_uint(&paths, "Paths", "path_bounces", 1);
      set_float(&paths, "Paths", "bounce_range", 10.f);
      set_float(&paths, "Paths", "sky_range", 10.f);
    };
    bind_paths({});
    // The bounce over every patch's pixels but its edge's.
    bool passes_ran = true;
    const auto measure = [&] {
      std::vector<std::array<Stats, 3>> measured(surface_normals.size());
      for (uint32_t frame = 1; frame <= SKY_FRAMES; ++frame) {
        set_uint(&paths, "Settings", "frame", frame);
        if (!dispatch(&paths, WIDTH, HEIGHT)) {
          passes_ran = false;
          break;
        }
        const std::vector<uint8_t> bounce = read(bounce_texture.Get(), 8);
        side_by_side(surface_normals.size(), [&](size_t patch) {
          std::array<Stats, 3> sums = measured[patch];
          for (uint32_t y = 1; y + 1 < cell_height; ++y) {
            for (uint32_t x = 1; x + 1 < cell_width; ++x) {
              const size_t index = size_t{(patch / COLUMNS) * cell_height + y} * WIDTH + (patch % COLUMNS) * cell_width + x;
              for (int channel = 0; channel < 3; ++channel) sums[channel].Add(half_at(bounce, index * 4 + channel));
            }
          }
          measured[patch] = sums;
        });
      }
      return measured;
    };

    Verdict sky_verdict;
    for (size_t cube_index = 0; cube_index < cubes.size(); ++cube_index) {
      const Cube& cube = cubes[cube_index];
      std::vector<std::array<float, 4>> sun(16, {0.f, 0.f, 0.f, 0.f});
      sun[1] = {0.f, 0.f, 0.f, 1.f};  // the camera
      for (int face = 0; face < 6; ++face) {
        sun[3 + face] = {static_cast<float>(cube.faces[0][face]), static_cast<float>(cube.faces[1][face]), static_cast<float>(cube.faces[2][face]), 1.f};
      }
      sun[4][3] = static_cast<float>(cube.scale);
      fill(sun_texture.Get(), sun.data(), 16);
      CHECK(execute());
      const std::vector<std::array<Stats, 3>> measured = measure();
      CHECK(passes_ran);
      for (size_t patch = 0; patch < surface_normals.size(); ++patch) {
        const Vec3 n = shown_normals[patch];
        // SkyCalibration's 16 directions (rt_scene.hlsli CosineDirection, in float as the shader).
        const std::array<float, 3> nf = {static_cast<float>(n.x), static_cast<float>(n.y), static_cast<float>(n.z)};
        const std::array<float, 3> helper = (std::abs(nf[1]) < 0.999f) ? std::array<float, 3>{0.f, 1.f, 0.f} : std::array<float, 3>{1.f, 0.f, 0.f};
        std::array<float, 3> tangent = {helper[1] * nf[2] - helper[2] * nf[1], helper[2] * nf[0] - helper[0] * nf[2], helper[0] * nf[1] - helper[1] * nf[0]};
        const float tangent_length = std::sqrt(tangent[0] * tangent[0] + tangent[1] * tangent[1] + tangent[2] * tangent[2]);
        for (float& component : tangent) component /= tangent_length;
        const std::array<float, 3> bitangent = {nf[1] * tangent[2] - nf[2] * tangent[1], nf[2] * tangent[0] - nf[0] * tangent[2], nf[0] * tangent[1] - nf[1] * tangent[0]};
        std::array<double, 3> quadrature = {};
        for (uint32_t ray = 0; ray < 16; ++ray) {
          const float u = (ray + 0.5f) / 16.f;
          const float v = ray * 0.618034f - std::floor(ray * 0.618034f);
          const float radius = std::sqrt(u);
          const float angle = 6.2831853f * v;
          const float up = std::sqrt(std::clamp(1.f - u, 0.f, 1.f));
          const Vec3 direction = Normalize({tangent[0] * radius * std::cos(angle) + bitangent[0] * radius * std::sin(angle) + nf[0] * up,
                                            tangent[1] * radius * std::cos(angle) + bitangent[1] * radius * std::sin(angle) + nf[1] * up,
                                            tangent[2] * radius * std::cos(angle) + bitangent[2] * radius * std::sin(angle) + nf[2] * up});
          for (int channel = 0; channel < 3; ++channel) quadrature[channel] += CubeAt(cube.faces[channel], direction) / 16.0;
        }
        const Vec3 stretched = Normalize({n.x, 4.0 * n.y, n.z});
        for (int channel = 0; channel < 3; ++channel) {
          const auto& faces = cube.faces[channel];
          // The cosine mean over the hemisphere: face a+ by (1 + n_a^2) / 8 + n_a / 4, a- by (1 + n_a^2) / 8 - n_a / 4.
          const auto share = [](double component, double sign) { return (1.0 + component * component) / 8.0 + sign * component / 4.0; };
          const double cosine_mean = faces[0] * share(n.x, 1.0) + faces[1] * share(n.x, -1.0) + faces[2] * share(n.y, 1.0) + faces[3] * share(n.y, -1.0)
                                     + faces[4] * share(n.z, 1.0) + faces[5] * share(n.z, -1.0);
          CHECK(patch >= 5 || channel != 0 || std::abs(cosine_integral[cube_index][patch] - cosine_mean) < 1e-4 * cosine_mean);
          const double open_sky = CubeAt(faces, stretched) * cube.scale;
          const double now = cosine_mean / quadrature[channel];
          const Stats& stats = measured[patch][channel];
          char line[200];
          std::snprintf(line, sizeof(line), "sky %s n (%.3f %.3f %.3f) channel %d: bounce / OpenSky", cube.name, n.x, n.y, n.z, channel);
          const double tolerance = 4.0 * stats.Error() / open_sky + 1e-3;
          if (cube.control) {
            Verdict control;
            judge(&control, line, stats.Mean() / open_sky, now, 1.0, tolerance);
            if (!control.now_holds || !control.exact_holds) ++failures;
          } else {
            judge(&sky_verdict, line, stats.Mean() / open_sky, now, 1.0, tolerance);
          }
        }
      }
    }
    std::printf("sky: E_cos closed form within 1e-4 of the stratified integral at the five axis normals\n");
    conclude("3 Path-Traced Ambient's sky on open surfaces", sky_verdict, true);

    // 3b: a wall facing the camera along x, in strips of two depths, two pixels wide or more, and a column of sky.
    {
      constexpr uint32_t KEPT_WIDTH = 64;
      constexpr uint32_t DOWN = 21;
      constexpr uint32_t PATH_SUN_LIGHT = 2097152u;
      constexpr uint32_t PATH_HISTORY_VALID = 8u;
      constexpr uint32_t PATH_SKY_HISTORY = 131072u;
      constexpr uint32_t PATH_SKY_PARITY = 1048576u;
      const std::array<std::array<float, 4>, 4> to_wall = {{{0.f, 0.f, 10.f, 0.f}, {0.f, 20.f, 0.f, 0.f}, {0.f, 0.f, 0.f, 1.f}, {-1.f, 0.f, 0.f, 0.f}}};
      const auto depth_of = [](uint32_t x) {
        if (x == 32) return 0.0;  // the sky
        return ((x >= 10 && x < 20) || (x >= 22 && x < 26) || (x >= 33 && x < 37)) ? 80.0 : 100.0;
      };
      ComPtr<ID3D12Resource> kept_texture = texture(KEPT_WIDTH, DOWN, DXGI_FORMAT_R16G16B16A16_FLOAT);
      ComPtr<ID3D12Resource> found_texture = texture(KEPT_WIDTH, DOWN, DXGI_FORMAT_R32G32B32A32_FLOAT);
      ComPtr<ID3D12Resource> wall_texture = texture(KEPT_WIDTH, DOWN, DXGI_FORMAT_R32G32B32A32_FLOAT);
      ComPtr<ID3D12Resource> wall_normals_texture = texture(KEPT_WIDTH, DOWN, DXGI_FORMAT_R32G32B32A32_FLOAT);
      using HalfTexel = std::array<uint16_t, 4>;
      const uint16_t old_light = DirectX::PackedVector::XMConvertFloatToHalf(7.f);
      const std::vector<HalfTexel> old_sky(size_t{KEPT_WIDTH} * DOWN, {old_light, old_light, old_light, DirectX::PackedVector::XMConvertFloatToHalf(0.5f)});
      struct Arm {
        const char* name;
        bool writer;  // the change is the paths', else the reader's
        Change change;
      };
      const std::array<Arm, 5> arms = {
          {{"", false, {"rt_path.hlsli", {}}},
           {" CONTROL without the last column", true, {"rt_path.hlsli", {{"    if ((id.x & 1u) != 0u && id.x + 2u == bounce_width) own_sky[sky_set][uint2(id.x + 1u, id.y)] = 0.f;\n", ""}}}},
           {" CONTROL no step to a traced pixel", false, {"rt_path.hlsli", {{"if (bounce_field != 0u && CheckerboardTraced(uint2(texel), bounce_field)) texel.x", "if (false) texel.x"}}}},
           {" CONTROL the step to the other side", false, {"rt_path.hlsli", {{"texel.x += (bounce_field == 1u) ? -1 : 1;", "texel.x += (bounce_field == 1u) ? 1 : -1;"}}}},
           {" CONTROL without the depth test", false, {"rt_path.hlsli", {{"if (fallback || HistoryDepthMatches(", "if (true || HistoryDepthMatches("}}}}}};
      for (size_t arm = 0; arm < arms.size(); ++arm) {
        Pass half_paths;
        changes->change = arms[arm].writer ? &arms[arm].change : nullptr;
        CHECK(make_pass(L"rt_path.cs_6_5.hlsl", {}, &half_paths));
        Pass reader;
        changes->change = arms[arm].writer ? nullptr : &arms[arm].change;
        CHECK(make_pass(L"..\\..\\..\\..\\test\\tw_rt_open_sky\\screen_sky.cs_6_5.hlsl", {}, &reader));
        changes->change = nullptr;
        bind_pass(&half_paths, {{"scene", scene.tlas.Get()},
                                {"position_pool", scene.vertices.Get()},
                                {"positions", wall_texture.Get()},
                                {"sun", sun_texture.Get()},
                                {"guide_normals", wall_normals_texture.Get()},
                                {"bounce", bounce_texture.Get()},
                                {"own_sky", kept_texture.Get()}});
        set_uint(&half_paths, "Settings", "height", DOWN);
        set_uint(&half_paths, "Settings", "frame", 1);
        set_uint(&half_paths, "Paths", "bounce_height", DOWN);
        set_uint(&half_paths, "Paths", "bounce_scale", 1);
        set_uint(&half_paths, "Paths", "path_flags", PATH_GUIDES | PATH_AMBIENT | PATH_KEEP_CUBE | PATH_SUN_LIGHT);
        set_uint(&half_paths, "Paths", "path_samples", 1);
        set_uint(&half_paths, "Paths", "path_bounces", 1);
        set_float(&half_paths, "Paths", "bounce_range", 10.f);
        set_float(&half_paths, "Paths", "sky_range", 10.f);
        set_constant(&half_paths, "Paths", "view_projection", to_wall.data(), sizeof(to_wall));
        std::map<std::string, ID3D12Resource*> bound = {
            {"positions", wall_texture.Get()}, {"sun", sun_texture.Get()}, {"own_sky", kept_texture.Get()}, {"screen_sky", found_texture.Get()}};
        // ScreenSky reads last frame's places for its depth test alone: the last arm's shader has no such texture.
        if (arm + 1 != arms.size()) bound["previous_positions"] = wall_texture.Get();
        bind_pass(&reader, bound);
        set_uint(&reader, "Settings", "height", DOWN);
        set_uint(&reader, "Settings", "frame", 2);
        set_uint(&reader, "Paths", "bounce_height", DOWN);
        set_uint(&reader, "Paths", "bounce_scale", 1);
        set_uint(&reader, "Paths", "path_flags", PATH_KEEP_CUBE | PATH_HISTORY_VALID | PATH_SKY_HISTORY | PATH_SKY_PARITY);
        set_constant(&reader, "Paths", "previous_view_projection", to_wall.data(), sizeof(to_wall));
        uint32_t marks_wrong = 0;
        uint32_t marks_wrong_outside_last = 0;
        uint32_t last_untraced = 0;
        uint32_t beside = 0;    // untraced surfaces whose traced pixel on RTXDI's side stands at their depth
        uint32_t searched = 0;  // the others, away from the top and the bottom, where some of the places lie outside
        uint32_t wrong = 0;     // of the traced ones and those two
        for (const uint32_t across : {42u, 43u}) {
          std::vector<std::array<float, 4>> wall(size_t{KEPT_WIDTH} * DOWN, {0.f, 0.f, 0.f, 0.f});
          std::vector<std::array<float, 4>> wall_normals(wall.size(), {1.f, 0.f, 0.f, 0.f});
          for (uint32_t y = 0; y < DOWN; ++y) {
            for (uint32_t x = 0; x < across; ++x) {
              const double depth = depth_of(x);
              if (depth == 0.0) continue;
              const Vec3 at = {-depth, (1.0 - 2.0 * (y + 0.5) / DOWN) * depth / 20.0, (2.0 * (x + 0.5) / across - 1.0) * depth / 10.0};
              wall[size_t{y} * KEPT_WIDTH + x] = {static_cast<float>(at.x), static_cast<float>(at.y), static_cast<float>(at.z), static_cast<float>(std::sqrt(Dot(at, at)))};
            }
          }
          fill(wall_texture.Get(), wall.data(), 16);
          fill(wall_normals_texture.Get(), wall_normals.data(), 16);
          CHECK(execute());
          for (const uint32_t field : {1u, 2u}) {
            fill(kept_texture.Get(), old_sky.data(), 8);
            CHECK(execute());
            set_uint(&half_paths, "Settings", "width", across);
            set_uint(&half_paths, "Paths", "bounce_width", across);
            set_uint(&half_paths, "Paths", "bounce_field", field);
            CHECK(dispatch(&half_paths, (across + 1) / 2, DOWN));
            const std::vector<uint8_t> kept = read(kept_texture.Get(), 8);
            // The marks as the paths wrote them; in place of the light each pixel's own place, so that the reader's answer names it.
            std::vector<HalfTexel> named(old_sky.size());
            for (uint32_t y = 0; y < DOWN; ++y) {
              for (uint32_t x = 0; x < across; ++x) {
                const size_t index = size_t{y} * KEPT_WIDTH + x;
                const bool traced = ((x + y) & 1u) == (field & 1u);
                const bool last = !traced && across % 2 == 1 && x + 1 == across;
                last_untraced += last ? 1 : 0;
                const double mark = half_at(kept, index * 4 + 3);
                if (mark != ((traced && depth_of(x) != 0.0) ? 1.0 : 0.0)) {
                  ++marks_wrong;
                  marks_wrong_outside_last += last ? 0 : 1;
                }
                named[index] = {DirectX::PackedVector::XMConvertFloatToHalf(x + 1.f), DirectX::PackedVector::XMConvertFloatToHalf(y + 1.f), 0,
                                DirectX::PackedVector::XMConvertFloatToHalf(static_cast<float>(mark))};
              }
            }
            fill(kept_texture.Get(), named.data(), 8);
            CHECK(execute());
            set_uint(&reader, "Settings", "width", across);
            set_uint(&reader, "Paths", "bounce_width", across);
            set_uint(&reader, "Paths", "bounce_field", 3 - field);
            CHECK(dispatch(&reader, across, DOWN));
            const std::vector<uint8_t> found = read(found_texture.Get(), 16);
            // The traced pixel a place leads to: itself, or the one to its left where this frame's field is 1, to its right where it is 2.
            const auto traced_at = [&](int x, int y) {
              return std::array<int, 2>{(((x + y) & 1) == static_cast<int>(field & 1u)) ? x : ((field == 2) ? x - 1 : x + 1), y};
            };
            for (int y = 0; y < static_cast<int>(DOWN); ++y) {
              for (int x = 0; x < static_cast<int>(across); ++x) {
                const double depth = depth_of(x);
                if (depth == 0.0) continue;
                const auto of_depth = [&](const std::array<int, 2>& at) {
                  return at[0] >= 0 && at[0] < static_cast<int>(across) && at[1] >= 0 && at[1] < static_cast<int>(DOWN) && depth_of(at[0]) == depth;
                };
                std::array<float, 3> value;
                std::memcpy(value.data(), found.data() + (size_t(y) * KEPT_WIDTH + x) * 16, sizeof(value));
                const auto is = [&](const std::array<int, 2>& at) { return value == std::array<float, 3>{at[0] + 1.f, at[1] + 1.f, 0.f}; };
                const std::array<int, 2> first = traced_at(x, y);
                if (of_depth(first)) {
                  beside += (first[0] != x) ? 1 : 0;
                  wrong += is(first) ? 0 : 1;
                } else if (y >= 2 && y + 2 < static_cast<int>(DOWN)) {
                  ++searched;
                  bool answered = false;
                  for (const int down : {-2, 0, 2}) {
                    for (const int side : {-2, 0, 2}) {
                      const std::array<int, 2> place = traced_at(x + side, y + down);
                      answered = answered || (of_depth(place) && is(place));
                    }
                  }
                  wrong += answered ? 0 : 1;
                }
              }
            }
          }
        }
        const bool scene_holds = beside > 0 && searched > 0 && last_untraced == DOWN;
        bool holds = scene_holds && marks_wrong == 0 && ((wrong == 0) == (arm == 0));
        if (arms[arm].writer) holds = scene_holds && marks_wrong == last_untraced && marks_wrong_outside_last == 0 && wrong == 0;
        std::printf("%s 3b half the paths' kept sky%s: %u marks wrong (%u outside the last column, %u untraced in it), %u pixels with another place's light; "
                    "untraced surfaces: %u by the pixel beside them, %u by the search\n",
                    holds ? "PASS" : "FAIL", arms[arm].name, marks_wrong, marks_wrong_outside_last, last_untraced, wrong, beside, searched);
        if (!holds) ++failures;
      }
    }

    // Part 3c: the same surfaces under the sky's map (rt_env.hlsli), a cube drawn here from a fit's own terms: base + linear . w
    // + quadratic . (w x w), the quadratic's sum 0, whose cosine mean is base + 2/3 linear . n + 1/4 quadratic . (n x n).
    {
      struct Fit {  // rt_env.hlsli's EnvFit
        uint32_t changed[2] = {};
        uint32_t form = 0;
        float scale = 1.7f;  // no other scale here has this value
        std::array<float, 4> base = {5.f, 6.f, 7.f, 0.f};
        std::array<std::array<float, 4>, 3> linear_part = {{{1.f, 0.5f, -1.f, 0.f}, {2.f, 2.5f, 3.f, 0.f}, {-0.5f, 1.f, 0.25f, 0.f}}};
        std::array<std::array<float, 4>, 3> quadratic = {{{0.5f, 0.25f, -0.25f, 0.f}, {-1.f, -0.75f, 0.5f, 0.f}, {0.5f, 0.5f, -0.25f, 0.f}}};
        // + crossed . (xy, yz, zx): 1/4 of it at n. The Game's Look has none; here they are in its row too, so that EnvPlane's are judged.
        std::array<std::array<float, 4>, 3> crossed = {{{1.5f, -1.f, 0.75f, 0.f}, {-1.f, 1.25f, 1.75f, 0.f}, {1.75f, -0.75f, -1.25f, 0.f}}};
        std::array<uint32_t, 4> picture = {};
        std::array<std::array<float, 4>, 6> cube = {};
      };
      static_assert(sizeof(Fit) == 288);
      constexpr uint32_t CUBE = 64;
      const Fit drawn;
      const D3D12_HEAP_PROPERTIES properties = {.Type = D3D12_HEAP_TYPE_DEFAULT};
      const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
                                        .Width = CUBE,
                                        .Height = CUBE,
                                        .DepthOrArraySize = 6,
                                        .MipLevels = 1,
                                        .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                        .SampleDesc = {.Count = 1},
                                        .Flags = D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS};
      ComPtr<ID3D12Resource> map;
      CHECK(SUCCEEDED(device->CreateCommittedResource(&properties, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&map))));
      std::vector<std::array<float, 4>> texels(size_t{CUBE} * CUBE);
      for (uint32_t face = 0; face < 6; ++face) {
        for (uint32_t y = 0; y < CUBE; ++y) {
          for (uint32_t x = 0; x < CUBE; ++x) {
            const double u = (x + 0.5) * 2.0 / CUBE - 1.0;
            const double v = (y + 0.5) * 2.0 / CUBE - 1.0;
            // D3D's faces: +x, -x, +y, -y, +z, -z.
            const std::array<Vec3, 6> directions = {{{1.0, -v, -u}, {-1.0, -v, u}, {u, 1.0, v}, {u, -1.0, -v}, {u, -v, 1.0}, {-u, -v, -1.0}}};
            const Vec3 w = Normalize(directions[face]);
            const std::array<double, 3> axes = {w.x, w.y, w.z};
            for (int channel = 0; channel < 3; ++channel) {
              double light = drawn.base[channel];
              for (int axis = 0; axis < 3; ++axis) {
                light += axes[axis] * (drawn.linear_part[axis][channel] + axes[axis] * drawn.quadratic[axis][channel] + axes[(axis + 1) % 3] * drawn.crossed[axis][channel]);
              }
              texels[size_t{y} * CUBE + x][channel] = static_cast<float>(light);
            }
          }
        }
        staging.push_back(upload(texels.data(), texels.size() * 16));  // 1024 bytes a row: a copy's alignment
        const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = map.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = face};
        const D3D12_TEXTURE_COPY_LOCATION from = {
            .pResource = staging.back().Get(),
            .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
            .PlacedFootprint = {.Footprint = {.Format = desc.Format, .Width = CUBE, .Height = CUBE, .Depth = 1, .RowPitch = CUBE * 16}}};
        list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
      }
      CHECK(execute());
      const auto one_frame = [&] {
        set_uint(&paths, "Settings", "frame", 1);
        passes_ran = passes_ran && dispatch(&paths, WIDTH, HEIGHT);
        return read(bounce_texture.Get(), 8);
      };
      const std::vector<uint8_t> without = one_frame();
      CHECK(passes_ran);
      const Cube& cube = cubes.back();  // the sun texture still holds it
      struct Case {
        const char* name;
        uint32_t form;
        bool flat;   // the record without its linear part: not the map's
        bool holds;  // each surface's bounce within 1% of its form's
      };
      for (const Case& run : {Case{"no map (form 0)", 0, false, true}, Case{"Game's Look", 1, false, true}, Case{"NVIDIA's", 2, false, true},
                              Case{"CONTROL Game's Look, a record that is not the map's", 1, true, false}}) {
        Fit fit = drawn;
        fit.form = run.form;
        if (run.flat) fit.linear_part = {};
        const ComPtr<ID3D12Resource> record = upload(&fit, sizeof(fit));
        bind_paths({{"env_map", map.Get()}, {"env_fit", record.Get()}});
        if (run.form == 0) {
          const bool same = one_frame() == without;
          CHECK(passes_ran);
          std::printf("%s 3c the sky's map, %s: the picture %s\n", same ? "PASS" : "FAIL", run.name, same ? "is the one without its views" : "CHANGED");
          if (!same) ++failures;
          continue;
        }
        const std::vector<std::array<Stats, 3>> measured = measure();
        CHECK(passes_ran);
        double worst = 0.0;
        for (size_t patch = 0; patch < surface_normals.size(); ++patch) {
          const Vec3 n = shown_normals[patch];
          const std::array<double, 3> axes = {n.x, n.y, n.z};
          for (int channel = 0; channel < 3; ++channel) {
            double expected = CubeAt(cube.faces[channel], Normalize({n.x, 4.0 * n.y, n.z})) * cube.scale;
            if (run.form == 2) {
              expected = drawn.base[channel];
              for (int axis = 0; axis < 3; ++axis) {
                expected += axes[axis] * (drawn.linear_part[axis][channel] / 1.5
                                          + (axes[axis] * drawn.quadratic[axis][channel] + axes[(axis + 1) % 3] * drawn.crossed[axis][channel]) / 4.0);
              }
              expected *= drawn.scale;
            }
            const double off = std::abs(measured[patch][channel].Mean() / expected - 1.0);
            worst = std::isfinite(off) ? std::max(worst, off) : 1.0e9;
          }
        }
        const bool passed = (worst <= 0.01) == run.holds;
        std::printf("%s 3c the sky's map, %s: worst surface %.4f off its open sky (0.01)\n", passed ? "PASS" : "FAIL", run.name, worst);
        if (!passed) ++failures;
      }
    }
  }

  // Part 4: the fog's sky texels (rt_fog.cs_6_5.hlsl: the sun's shafts and, with FOG_LIGHTS, the torches' light along each
  // camera ray, FOG_RANGE 400 m). The same view twice: every pixel the sky, then every pixel a wall 1000 m away (past
  // FOG_RANGE: the same march). A roof 30 m up over the first 300 m shades part of each march from the sun and the two
  // lights. Today: a sky texel sun 1, no glow. Exact: the wall's values (the same rays), within the storage's rounding.
  if (asked_for({4})) {
    // The fog a quarter of the view each way (960 x 540).
    constexpr uint32_t FOG_FRAMES = 4;
    const uint32_t fog_width = (WIDTH + 3) / 4;
    const uint32_t fog_height = (HEIGHT + 3) / 4;
    // The camera 2 m up, turned 20 degrees left and 10 up, 60 degrees high, jittered 0.3 px; its registers as rows on
    // column vectors (rt_camera.hlsli ClipOf), w the view depth.
    const Vec3 camera = {0.0, 2.0, 0.0};
    const double yaw = -20.0 * PI / 180.0;
    const double pitch = 10.0 * PI / 180.0;
    const Vec3 forward = {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    const Vec3 right = Normalize(Cross({0.0, 1.0, 0.0}, forward));
    const Vec3 up = Cross(forward, right);
    const double focal = 1.0 / std::tan(30.0 * PI / 180.0);
    const double aspect = double{WIDTH} / HEIGHT;
    const double jitter_x = 0.3 * 2.0 / WIDTH;
    const auto row = [&](const Vec3& axis, double scale) {
      return std::array<float, 4>{static_cast<float>(axis.x * scale), static_cast<float>(axis.y * scale), static_cast<float>(axis.z * scale),
                                  static_cast<float>(-Dot(axis, camera) * scale)};
    };
    std::array<std::array<float, 4>, 4> view_projection = {row(right, focal / aspect), row(up, focal), row(forward, 0.5), row(forward, 1.0)};
    for (int component = 0; component < 4; ++component) view_projection[0][component] += static_cast<float>(jitter_x) * view_projection[3][component];
    // The wall's positions: each pixel's ray (through its centre, as rt_positions unprojects) 1000 m out.
    std::vector<std::array<float, 4>> wall(size_t{WIDTH} * HEIGHT);
    for (uint32_t y = 0; y < HEIGHT; ++y) {
      for (uint32_t x = 0; x < WIDTH; ++x) {
        const double ndc_x = (x + 0.5) / WIDTH * 2.0 - 1.0;
        const double ndc_y = 1.0 - (y + 0.5) / HEIGHT * 2.0;
        const double view_x = (ndc_x - jitter_x) * aspect / focal;
        const double view_y = ndc_y / focal;
        const Vec3 direction = Normalize({right.x * view_x + up.x * view_y + forward.x, right.y * view_x + up.y * view_y + forward.y,
                                          right.z * view_x + up.z * view_y + forward.z});
        const std::array<float, 3> at = {static_cast<float>(camera.x + direction.x * 1000.0), static_cast<float>(camera.y + direction.y * 1000.0),
                                         static_cast<float>(camera.z + direction.z * 1000.0)};
        const float dx = at[0] - static_cast<float>(camera.x);
        const float dy = at[1] - static_cast<float>(camera.y);
        const float dz = at[2] - static_cast<float>(camera.z);
        wall[size_t{y} * WIDTH + x] = {at[0], at[1], at[2], std::sqrt(dx * dx + dy * dy + dz * dz)};
      }
    }
    const std::vector<std::array<float, 4>> sky(wall.size(), {0.f, 0.f, 0.f, 0.f});
    ComPtr<ID3D12Resource> wall_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    ComPtr<ID3D12Resource> sky_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    ComPtr<ID3D12Resource> sun_texture = texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
    ComPtr<ID3D12Resource> fog_texture = texture(fog_width, fog_height, DXGI_FORMAT_R8_UNORM);              // the helper's formats
    ComPtr<ID3D12Resource> fog_lights_texture = texture(fog_width, fog_height, DXGI_FORMAT_R16G16B16A16_FLOAT);
    std::vector<std::array<float, 4>> sun(16, {0.f, 0.f, 0.f, 0.f});
    const Vec3 toward_sun = Normalize({0.3, 1.0, 0.2});
    sun[0] = {static_cast<float>(toward_sun.x), static_cast<float>(toward_sun.y), static_cast<float>(toward_sun.z), 1.f};
    sun[1] = {static_cast<float>(camera.x), static_cast<float>(camera.y), static_cast<float>(camera.z), 1.f};
    fill(wall_texture.Get(), wall.data(), 16);
    fill(sky_texture.Get(), sky.data(), 16);
    fill(sun_texture.Get(), sun.data(), 16);
    CHECK(execute());
    std::vector<std::array<float, 3>> roof;
    quad(&roof, {0.0, 30.0, 150.0}, {40.0, 0.0, 0.0}, {0.0, 0.0, 150.0});
    const Scene roof_scene = build_scene(roof);
    Pass fog;
    CHECK(make_pass(L"rt_fog.cs_6_5.hlsl", {}, &fog));
    constexpr uint32_t FOG_LIGHTS = 512u;
    const std::array<std::array<float, 4>, 2> lights = {{{0.f, 25.f, 80.f, 120.f}, {-20.f, 5.f, 200.f, 60.f}}};
    const std::array<std::array<float, 4>, 2> light_colours = {{{8.f, 5.f, 2.f, 0.f}, {3.f, 3.f, 6.f, 0.f}}};
    // One frame of the fog over `positions`: its sun share (0-1) and the glow's red, green, blue a texel.
    const auto fog_frame = [&](ID3D12Resource* positions, uint32_t frame) {
      bind_pass(&fog, {{"scene", roof_scene.tlas.Get()}, {"positions", positions}, {"sun", sun_texture.Get()}, {"fog", fog_texture.Get()},
                       {"fog_lights", fog_lights_texture.Get()}});
      set_uint(&fog, "Settings", "width", WIDTH);
      set_uint(&fog, "Settings", "height", HEIGHT);
      set_uint(&fog, "Settings", "frame", frame);
      set_uint(&fog, "Settings", "flags", FOG_LIGHTS);
      set_constant(&fog, "Lights", "lights", lights.data(), sizeof(lights));
      set_uint(&fog, "Lights", "light_count", static_cast<uint32_t>(lights.size()));
      set_constant(&fog, "Lights", "light_colours", light_colours.data(), sizeof(light_colours));
      // (Today's fog has no camera registers: its sky needs none.)
      if (fog.mapped.contains("Paths")) set_constant(&fog, "Paths", "view_projection", view_projection.data(), sizeof(view_projection));
      std::vector<std::array<double, 4>> values(size_t{fog_width} * fog_height);
      if (!dispatch(&fog, fog_width, fog_height)) return values;
      const std::vector<uint8_t> shares = read(fog_texture.Get(), 1);
      const std::vector<uint8_t> glow = read(fog_lights_texture.Get(), 8);
      for (size_t texel = 0; texel < values.size(); ++texel) {
        values[texel] = {shares[texel] / 255.0, half_at(glow, texel * 4), half_at(glow, texel * 4 + 1), half_at(glow, texel * 4 + 2)};
      }
      return values;
    };
    Verdict fog_verdict;
    double darkest_wall = 1.0;
    double brightest_wall = 0.0;
    double sun_apart = 0.0;    // the sky texels' sun share from the wall's, at most
    double glow_apart = 0.0;   // the glow's, relative to the wall's
    size_t not_today = 0;
    size_t not_exact = 0;
    for (uint32_t frame = 1; frame <= FOG_FRAMES; ++frame) {
      const auto at_wall = fog_frame(wall_texture.Get(), frame);
      const auto at_sky = fog_frame(sky_texture.Get(), frame);
      for (size_t texel = 0; texel < at_wall.size(); ++texel) {
        darkest_wall = std::min(darkest_wall, at_wall[texel][0]);
        brightest_wall = std::max(brightest_wall, at_wall[texel][1]);
        // The share: a step of R8_UNORM; the glow: two of FP16's steps.
        bool today = std::abs(at_sky[texel][0] - 1.0) <= 0.5 / 255.0;
        bool exact = std::abs(at_sky[texel][0] - at_wall[texel][0]) <= 1.5 / 255.0;
        sun_apart = std::max(sun_apart, std::abs(at_sky[texel][0] - at_wall[texel][0]));
        for (int channel = 1; channel < 4; ++channel) {
          today = today && at_sky[texel][channel] == 0.0;
          exact = exact && std::abs(at_sky[texel][channel] - at_wall[texel][channel]) <= 2e-3 * at_wall[texel][channel] + 1e-5;
          glow_apart = std::max(glow_apart, std::abs(at_sky[texel][channel] - at_wall[texel][channel]) / std::max(at_wall[texel][channel], 1e-5));
        }
        not_today += today ? 0 : 1;
        not_exact += exact ? 0 : 1;
      }
    }
    // The scene shades and lights the marches (else the parts' values would agree by nothing there).
    CHECK(tw_test::TranslatesAhead() || (darkest_wall < 0.9 && brightest_wall > 0.01));
    fog_verdict.now_holds = not_today == 0;
    fog_verdict.exact_holds = not_exact == 0;
    std::printf("fog: %u x %u texels x %u frames; the wall's sun share down to %.4f, its glow (red) up to %.4f; sky texels against the wall's: "
                "sun share %.4f apart at most, glow %.5f (relative); %zu texel-frames not today's (sun 1, no glow), %zu not the wall's\n",
                fog_width, fog_height, FOG_FRAMES, darkest_wall, brightest_wall, sun_apart, glow_apart, not_today, not_exact);
    conclude("4 the fog's sky texels", fog_verdict, true);
  }

  // Part 5: wave 3's fixes (fx3_ 11-26), the same in either mode: the fixed helper's values must hold and its control
  // (the old rule, by its CONTROL_* build) must fail them.
  // X11: rt_scene.hlsli StoredHalf of k + 0.75 ULP through a typed R16_FLOAT store reads back as the nearest half (k + 1);
  // CONTROL f32tof16 (toward zero, as the 5090's typed store: pdi5_'s f16store) reads back k. The device's own typed store
  // of the float: reported only.
  // X12: rt_sun.hlsli SunRay at its 1e4 m limit, from a cloth sheet (one record, RECORD_THIN) under 64 bands of the same
  // record, flat at 9,999.87 m up to 10,000.122 m (4 mm apart), the sun straight up. With Coloured Shadows a
  // band met (sun_rays' blocker distance > 0, at most 1e4) lets THIN_TRANSMITTANCE through, also within 1 cm of TMax = 1e4
  // (must occur); a band past 1e4 lit (1, no blocker).
  // SC3: cloth shades itself as every surface does (R-3599: Smooth Banner Shadows is gone). No room of NVIDIA's holds a sheet in
  // clusters whose drawn place is known: a sheet of three records seen from 20 m (the drawn place a tenth of a pixel under it, no drawn
  // normal) and from 100 m (the drawn place and normal), the sun 10 and 60 degrees over it and behind it. Alone: lit on at least
  // 99 % of it. Under a fold of the middle record 1 m off, on the sun's side: THIN_TRANSMITTANCE all over, no step over 1 % at a
  // cluster's edge. CONTROL a sheet's own record passed within 3 m, as the row did: the step must show; CONTROL the start on the
  // camera's side: the sheet must shade itself with the sun 10 degrees behind it. Under SIGMA (its build, with the guides) whole cloth and
  // cloth with holes turned from the sun take its ray, a solid takes none; CONTROL without the question for cloth: none does.
  // SC1: the table of what stands between the ground and the sun: cloth lets its share through (every hit, in any order), a
  // leaf and a solid block. CONTROL: cloth built opaque. Under SIGMA (NRD_SUN, R-2916) the distance is the lowest thing's too;
  // CONTROL CONTROL_CLOTH_LIT, NRD-Sample's: none where the light came through, the solid's behind a sheet.
  // SC2: cloth together with grass, a far tree's card or smoke on one ray (each met by a ray of its own): the shares multiply, the
  // distance is the first solid thing's or cloth's; and several rays a pixel over a solid's edge: the blockers' mean distance.
  // CONTROLS CONTROL_BLADE_OVER_CLOTH and CONTROL_BLOCKERS_OF_ALL_RAYS, the rules before, and CONTROL_SMOKE_IS_A_BLOCKER (a ray dimmed
  // by smoke alone counted with the blockers): each fails its own rows alone.
  if (asked_for({5})) {
    constexpr float STEP = 0.05f;
    // X11.
    {
      constexpr uint32_t SIDE = 64;
      std::vector<float> values(size_t{SIDE} * SIDE);
      std::vector<uint16_t> lower(values.size());
      for (size_t index = 0; index < values.size(); ++index) {
        // Halves from 2^-14 up to below 32768 (exponents 1-29), every eighth mantissa step; the second half negative.
        const uint16_t magnitude = static_cast<uint16_t>(0x0400u + (index % (values.size() / 2)) * 7u);
        const uint16_t k = static_cast<uint16_t>(magnitude | ((index >= values.size() / 2) ? 0x8000u : 0u));
        const float at = DirectX::PackedVector::XMConvertHalfToFloat(k);
        const float next = DirectX::PackedVector::XMConvertHalfToFloat(static_cast<uint16_t>(k + 1u));
        values[index] = at + 0.75f * (next - at);
        lower[index] = k;
      }
      ComPtr<ID3D12Resource> values_texture = texture(SIDE, SIDE, DXGI_FORMAT_R32_FLOAT);
      ComPtr<ID3D12Resource> nearest_texture = texture(SIDE, SIDE, DXGI_FORMAT_R16_FLOAT);
      ComPtr<ID3D12Resource> truncated_texture = texture(SIDE, SIDE, DXGI_FORMAT_R16_FLOAT);
      ComPtr<ID3D12Resource> raw_texture = texture(SIDE, SIDE, DXGI_FORMAT_R16_FLOAT);
      fill(values_texture.Get(), values.data(), 4);
      CHECK(execute());
      Pass store;
      CHECK(make_pass(L"..\\..\\..\\..\\test\\tw_rt_open_sky\\f16_store.cs_6_5.hlsl", {}, &store));
      // No `scene`: f16_store only stores (no rays), so its reflection has no acceleration structure.
      bind_pass(&store, {{"f16_values", values_texture.Get()},
                         {"f16_nearest", nearest_texture.Get()},
                         {"f16_truncated", truncated_texture.Get()},
                         {"f16_raw", raw_texture.Get()}});
      CHECK(dispatch(&store, SIDE, SIDE));
      const std::vector<uint8_t> nearest = read(nearest_texture.Get(), 2);
      const std::vector<uint8_t> truncated = read(truncated_texture.Get(), 2);
      const std::vector<uint8_t> raw = read(raw_texture.Get(), 2);
      size_t nearest_ok = 0;
      size_t truncated_low = 0;
      size_t raw_nearest = 0;
      size_t raw_low = 0;
      for (size_t index = 0; index < values.size(); ++index) {
        uint16_t stored;
        std::memcpy(&stored, nearest.data() + index * 2, 2);
        nearest_ok += (stored == static_cast<uint16_t>(lower[index] + 1u)) ? 1 : 0;
        std::memcpy(&stored, truncated.data() + index * 2, 2);
        truncated_low += (stored == lower[index]) ? 1 : 0;
        std::memcpy(&stored, raw.data() + index * 2, 2);
        raw_nearest += (stored == static_cast<uint16_t>(lower[index] + 1u)) ? 1 : 0;
        raw_low += (stored == lower[index]) ? 1 : 0;
      }
      std::printf("X11 f16 stores of k + 0.75 ULP (%zu values): StoredHalf -> k + 1 at %zu; CONTROL f32tof16 -> k at %zu; the device's typed store of "
                  "the float (info): k + 1 at %zu, k at %zu\n", values.size(), nearest_ok, truncated_low, raw_nearest, raw_low);
      const bool holds = nearest_ok == values.size();
      const bool control_fails = truncated_low == values.size();
      std::printf("%s 5 X11 StoredHalf: fixed %s; CONTROL %s\n", (holds && control_fails) ? "PASS" : "FAIL", holds ? "holds" : "FAILS",
                  control_fails ? "fails the fixed values" : "does not truncate (no case)");
      if (!holds || !control_fails) ++failures;
    }
    // X12.
    {
      constexpr uint32_t SHEET_WIDTH = 256;
      constexpr uint32_t SHEET_HEIGHT = 32;
      constexpr uint32_t BANDS = 64;  // 4 columns each
      constexpr double LOWEST = 9999.87;
      constexpr double RISE = 0.004;
      constexpr float TRACE_MAX = 1.0e4f;  // SunRay's TMax
      // rt_scene.hlsli / rt_trace.cs_6_5.hlsl
      constexpr uint32_t SUN_SHADOWS = 1u;
      constexpr uint32_t CLOTH_LIGHT = 16u;
      constexpr uint32_t SHEETS_MET = 1u << 25;
      constexpr uint32_t PART_SUN = 1u << 30;
      constexpr uint32_t RECORD_THIN = 2u;
      constexpr float THIN_TRANSMITTANCE = 0.35f;
      std::vector<std::array<float, 4>> sheet_positions(size_t{SHEET_WIDTH} * SHEET_HEIGHT);
      for (uint32_t y = 0; y < SHEET_HEIGHT; ++y) {
        for (uint32_t x = 0; x < SHEET_WIDTH; ++x) {
          sheet_positions[size_t{y} * SHEET_WIDTH + x] = {(x - (SHEET_WIDTH - 1) * 0.5f) * STEP, 0.f, (y - (SHEET_HEIGHT - 1) * 0.5f) * STEP, 10.f};
        }
      }
      std::vector<std::array<float, 4>> overhead_sun(16, {0.f, 0.f, 0.f, 0.f});
      overhead_sun[0] = {0.f, 1.f, 0.f, 1.f};
      overhead_sun[1] = {0.f, 10.f, 0.f, 1.f};
      std::vector<std::array<float, 3>> sheet_triangles;
      quad(&sheet_triangles, {0.0, 0.0, 0.0}, {SHEET_WIDTH * STEP, 0.0, 0.0}, {0.0, 0.0, SHEET_HEIGHT * STEP});
      for (uint32_t band = 0; band < BANDS; ++band) {
        quad(&sheet_triangles, {(band * 4.0 + 1.5 - (SHEET_WIDTH - 1) * 0.5) * STEP, LOWEST + band * RISE, 0.0}, {2.0 * STEP, 0.0, 0.0},
             {0.0, 0.0, SHEET_HEIGHT * STEP});
      }
      const Scene sheet_scene = build_shapes({{.triangles = sheet_triangles, .flags = D3D12_RAYTRACING_GEOMETRY_FLAG_NO_DUPLICATE_ANYHIT_INVOCATION}});
      const std::array<uint32_t, 4> sheet_record = {0u, 0u, RECORD_THIN << 16, 0u};
      ComPtr<ID3D12Resource> records_buffer = upload(sheet_record.data(), sizeof(sheet_record));
      ComPtr<ID3D12Resource> sheet_positions_texture = texture(SHEET_WIDTH, SHEET_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
      ComPtr<ID3D12Resource> overhead_sun_texture = texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
      ComPtr<ID3D12Resource> sun_rays_texture = texture(SHEET_WIDTH, SHEET_HEIGHT, DXGI_FORMAT_R32G32_FLOAT);
      fill(sheet_positions_texture.Get(), sheet_positions.data(), 16);
      fill(overhead_sun_texture.Get(), overhead_sun.data(), 16);
      CHECK(execute());
      Pass trace;
      CHECK(make_pass(L"rt_trace.cs_6_5.hlsl", {}, &trace));
      bind_pass(&trace, {{"scene", sheet_scene.tlas.Get()},
                         {"positions", sheet_positions_texture.Get()},
                         {"sun", overhead_sun_texture.Get()},
                         {"records", records_buffer.Get()},
                         {"sun_rays", sun_rays_texture.Get()}});
      set_uint(&trace, "Settings", "frame", 1);
      set_uint(&trace, "Settings", "flags", SUN_SHADOWS | CLOTH_LIGHT | SHEETS_MET | PART_SUN);
      set_uint(&trace, "Settings", "width", SHEET_WIDTH);
      set_uint(&trace, "Settings", "height", SHEET_HEIGHT);
      set_float(&trace, "Settings", "sun_cone", 1.0e-3f);  // > 0 and no RR: sun_rays (lit, blocker distance), straight up
      set_uint(&trace, "Settings", "shadow_rays", 1);
      // The camera at the sun texture's place (10 m up, straight down), a pixel STEP wide, the near plane at 1 m: the sun ray's
      // start takes its pixel's size and the depth's step from it (rt_camera.hlsli PixelSunStart).
      constexpr float FOCAL = 2.f * 10.f / (SHEET_HEIGHT * STEP);
      constexpr std::array<std::array<float, 4>, 4> DOWN = {{{FOCAL * SHEET_HEIGHT / SHEET_WIDTH, 0.f, 0.f, 0.f}, {0.f, 0.f, FOCAL, 0.f}, {0.f, -1.f, 0.f, 9.f}, {0.f, -1.f, 0.f, 10.f}}};
      set_constant(&trace, "Paths", "view_projection", DOWN.data(), sizeof(DOWN));
      CHECK(dispatch(&trace, SHEET_WIDTH, SHEET_HEIGHT));
      const std::vector<uint8_t> sheet_rays = read(sun_rays_texture.Get(), 8);
      CHECK(execute());
      size_t met = 0;
      size_t at_limit = 0;
      size_t open = 0;
      size_t wrong = 0;
      float farthest = 0.f;
      for (size_t texel = 0; texel < sheet_positions.size(); ++texel) {
        std::array<float, 2> values = {};
        std::memcpy(values.data(), sheet_rays.data() + texel * 8, 8);
        const auto [lit, first] = values;
        if (first > 0.f) {
          ++met;
          at_limit += (first + 0.01f >= TRACE_MAX) ? 1 : 0;
          farthest = std::max(farthest, first);
          wrong += (lit != THIN_TRANSMITTANCE || first > TRACE_MAX) ? 1 : 0;
        } else {
          ++open;
          wrong += (lit != 1.f) ? 1 : 0;
        }
      }
      std::printf("X12 sheet bands at 9,999.87-10,000.12 m: %zu texels met a band (farthest %.4f m; %zu within 1 cm of TMax, the guard's case), "
                  "%zu open; %zu not THIN_TRANSMITTANCE (met) or 1 (open)\n",
                  met, farthest, at_limit, open, wrong);
      const bool holds = wrong == 0 && met > 0 && open > 0;
      std::printf("%s 5 X12 sun ray through cloth at the trace's limit: values %s; the stop within 1 cm of TMax %s\n",
                  (holds && at_limit > 0) ? "PASS" : "FAIL", holds ? "hold" : "FAIL", (at_limit > 0) ? "met" : "NOT met (no case)");
      if (!holds || at_limit == 0) ++failures;
    }
    // SC1.
    {
      constexpr uint32_t COLUMNS = 16;  // a strip of ground for each row of the table
      constexpr uint32_t ROWS = 16;
      constexpr uint32_t SUN_SHADOWS = 1u;
      constexpr uint32_t CLOTH_LIGHT = 16u;
      constexpr uint32_t SHEETS_MET = 1u << 25;
      constexpr uint32_t PART_SUN = 1u << 30;
      constexpr uint32_t NRD_SUN = 2097152u;
      constexpr uint32_t RECORD_MASKED = 1u;
      constexpr uint32_t RECORD_THIN = 2u;
      constexpr uint32_t RECORD_LEAF = 16u;
      constexpr uint32_t RECORD_THIN_TWICE = 16384u;
      enum Kind : uint8_t { SOLID, SHEET, SHEET_TWICE, LEAF, LEAF_HOLE, KINDS };
      struct Hung {
        Kind kind;
        double height;  // metres over the ground
      };
      struct Strip {
        const char* name;
        std::vector<Hung> hung;
        double light;          // what arrives
        double blocker = 0.0;  // the height of the lowest thing met; 0: none
        double stop = 0.0;     // CONTROL_CLOTH_LIT under SIGMA: the height of what stopped the ray; 0: none
        double stop_below = 0.1;  // how far below it may read (sheets alone: any of those that together let nothing through)
      };
      const std::vector<Strip> strips = {
          {"nothing", {}, 1.0},
          {"one sheet", {{SHEET, 1.0}}, 0.35, 1.0},
          {"one sheet, each side its own triangles", {{SHEET_TWICE, 1.0}, {SHEET_TWICE, 1.01}}, 0.35, 1.0},
          {"two sheets 5 cm apart", {{SHEET, 1.0}, {SHEET, 1.05}}, 0.1225, 1.0},
          {"four sheets", {{SHEET, 1.0}, {SHEET, 1.05}, {SHEET, 1.10}, {SHEET, 1.15}}, 0.01500625, 1.0},
          {"five sheets", {{SHEET, 1.0}, {SHEET, 1.05}, {SHEET, 1.10}, {SHEET, 1.15}, {SHEET, 1.20}}, 0.0, 1.0, 1.20, 0.21},
          {"a sheet over a solid", {{SOLID, 1.0}, {SHEET, 2.0}}, 0.0, 1.0, 1.0},
          {"a solid over a sheet", {{SHEET, 1.0}, {SOLID, 2.0}}, 0.0, 1.0, 2.0},
          {"a leaf", {{LEAF, 1.0}}, 0.0, 1.0, 1.0},
          {"a leaf's hole over a sheet", {{SHEET, 1.0}, {LEAF_HOLE, 2.0}}, 0.35, 1.0},
      };
      const auto across = static_cast<uint32_t>(strips.size()) * COLUMNS;
      std::vector<std::array<float, 4>> strip_positions(size_t{across} * ROWS);
      for (uint32_t y = 0; y < ROWS; ++y) {
        for (uint32_t x = 0; x < across; ++x) {
          strip_positions[size_t{y} * across + x] = {(x - (across - 1) * 0.5f) * STEP, 0.f, (y - (ROWS - 1) * 0.5f) * STEP, 10.f};
        }
      }
      std::vector<Shape> shapes(KINDS);
      for (Shape& shape : shapes) {
        quad(&shape.triangles, {0.0, -100.0, 0.0}, {0.5, 0.0, 0.0}, {0.0, 0.0, 0.5});  // no shape without a triangle
        shape.flags = D3D12_RAYTRACING_GEOMETRY_FLAG_NONE;
      }
      shapes[SOLID].flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
      shapes[SHEET].flags = shapes[SHEET_TWICE].flags = D3D12_RAYTRACING_GEOMETRY_FLAG_NO_DUPLICATE_ANYHIT_INVOCATION;  // the product's: cloth and smoke alone
      for (size_t strip = 0; strip < strips.size(); ++strip) {
        const double middle = ((strip + 0.5) * COLUMNS - across * 0.5) * STEP;
        for (const auto& [kind, height] : strips[strip].hung) {
          quad(&shapes[kind].triangles, {middle, height, 0.0}, {COLUMNS * 0.5 * STEP, 0.0, 0.0}, {0.0, 0.0, ROWS * STEP});
        }
      }
      const Scene strip_scene = build_shapes(shapes);
      shapes[SHEET].flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
      shapes[SHEET_TWICE].flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
      const Scene opaque_scene = build_shapes(shapes);
      // The masked kinds' texture is on the card (`strip_masks`, HitTextureEntry) and reads 0 everywhere (its view is a null one): at the
      // cut-off 0 all of it is kept, at 1 it is all hole.
      constexpr uint32_t CUT_OFF_ONE = 0x3F800000u;
      constexpr std::array<uint32_t, 4> strip_masks = {0u, 0u, 1u, 1u | (1u << 16)};
      const std::array<std::array<uint32_t, 4>, KINDS> strip_records = {{{0u, 0u, 0u, 0u},
                                                                         {0u, 0u, RECORD_THIN << 16, 0u},
                                                                         {0u, 0u, (RECORD_THIN | RECORD_THIN_TWICE) << 16, 0u},
                                                                         {0u, 0u, (RECORD_MASKED | RECORD_LEAF) << 16, 0u},
                                                                         {0u, 0u, (RECORD_MASKED | RECORD_LEAF) << 16, CUT_OFF_ONE}}};
      std::vector<std::array<float, 4>> overhead_sun(16, {0.f, 0.f, 0.f, 0.f});
      overhead_sun[0] = {0.f, 1.f, 0.f, 1.f};
      overhead_sun[1] = {0.f, 10.f, 0.f, 1.f};
      ComPtr<ID3D12Resource> records_buffer = upload(strip_records.data(), sizeof(strip_records));
      ComPtr<ID3D12Resource> masks_buffer = upload(strip_masks.data(), sizeof(strip_masks));
      ComPtr<ID3D12Resource> strip_positions_texture = texture(across, ROWS, DXGI_FORMAT_R32G32B32A32_FLOAT);
      ComPtr<ID3D12Resource> overhead_sun_texture = texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
      ComPtr<ID3D12Resource> strip_rays_texture = texture(across, ROWS, DXGI_FORMAT_R32G32_FLOAT);
      ComPtr<ID3D12Resource> strip_light_texture = texture(across, ROWS, DXGI_FORMAT_R16_UNORM);
      fill(strip_positions_texture.Get(), strip_positions.data(), 16);
      fill(overhead_sun_texture.Get(), overhead_sun.data(), 16);
      CHECK(execute());
      Pass trace;
      CHECK(make_pass(L"rt_trace.cs_6_5.hlsl", {}, &trace));
      Pass cloth_lit;
      CHECK(make_pass(L"rt_trace.cs_6_5.hlsl", {L"CONTROL_CLOTH_LIT"}, &cloth_lit));
      constexpr float FOCAL = 2.f * 10.f / (ROWS * STEP);
      const std::array<std::array<float, 4>, 4> down = {{{FOCAL * ROWS / across, 0.f, 0.f, 0.f}, {0.f, 0.f, FOCAL, 0.f}, {0.f, -1.f, 0.f, 9.f}, {0.f, -1.f, 0.f, 10.f}}};
      // The strips whose ground does not show the table's row, and the largest error where it does. `through`: Coloured Shadows on
      // (off, cloth blocks too); `soft`: sun_rays, the blocker's distance with it, else the light alone; `sigma`: for SIGMA; `stops`:
      // the distance asked for is `stop`, else the lowest thing's.
      struct Table {
        size_t wrong = 0;
        double error = 0.0;
      };
      const auto table = [&](Pass* pass, const Scene& scene, bool through, bool soft, bool sigma, bool stops, bool print) {
        bind_pass(pass, {{"scene", scene.tlas.Get()},
                           {"positions", strip_positions_texture.Get()},
                           {"sun", overhead_sun_texture.Get()},
                           {"records", records_buffer.Get()},
                           {"hit_texture_table", masks_buffer.Get()},
                           {"visibility", strip_light_texture.Get()},
                           {"sun_rays", strip_rays_texture.Get()}});
        set_uint(pass, "Settings", "frame", 1);
        set_uint(pass, "Settings", "flags", SUN_SHADOWS | SHEETS_MET | PART_SUN | (through ? CLOTH_LIGHT : 0u) | (sigma ? NRD_SUN : 0u));
        set_uint(pass, "Settings", "width", across);
        set_uint(pass, "Settings", "height", ROWS);
        set_float(pass, "Settings", "sun_cone", soft ? 1.0e-3f : 0.f);
        set_uint(pass, "Settings", "shadow_rays", 1);
        set_constant(pass, "Paths", "view_projection", down.data(), sizeof(down));
        Table result = {.wrong = strips.size()};
        if (!dispatch(pass, across, ROWS)) return result;
        const std::vector<uint8_t> texels = read(soft ? strip_rays_texture.Get() : strip_light_texture.Get(), soft ? 8 : 2);
        result.wrong = 0;
        for (size_t strip = 0; strip < strips.size(); ++strip) {
          const auto& [name, hung, light, lowest_met, stop, stop_below] = strips[strip];
          const double blocker = stops ? stop : lowest_met;
          const double expected = (through || hung.empty()) ? light : 0.0;
          std::array<double, 2> lowest = {1.0e9, 1.0e9};
          std::array<double, 2> highest = {-1.0, -1.0};
          for (uint32_t y = 4; y + 4 < ROWS; ++y) {
            for (uint32_t x = 4; x + 4 < COLUMNS; ++x) {
              const size_t texel = size_t{y} * across + strip * COLUMNS + x;
              std::array<float, 2> met = {};
              if (soft) {
                std::memcpy(met.data(), texels.data() + texel * 8, 8);
              } else {
                uint16_t stored = 0;
                std::memcpy(&stored, texels.data() + texel * 2, 2);
                met[0] = stored / 65535.f;
              }
              for (size_t part = 0; part < 2; ++part) {
                lowest[part] = std::min<double>(lowest[part], met[part]);
                highest[part] = std::max<double>(highest[part], met[part]);
              }
            }
          }
          const double error = std::max(std::abs(lowest[0] - expected), std::abs(highest[0] - expected));
          const bool distance_right = !soft || ((blocker == 0.0) ? highest[1] == 0.0 : (lowest[1] > blocker - (stops ? stop_below : 0.1) && highest[1] <= blocker));
          const bool right = error <= (soft ? 1.0e-6 : 1.0 / 65535.0) && distance_right;
          if (right) {
            result.error = std::max(result.error, error);
          } else {
            ++result.wrong;
          }
          if (print) {
            std::printf("SC1 %-40s light %.6f to %.6f (%.6f), %s at %.4f to %.4f m (%.2f) %s\n", name, lowest[0], highest[0], expected,
                        stops ? "SIGMA: stopped" : "lowest thing met", lowest[1],
                        highest[1], blocker, right ? "ok" : "WRONG");
          }
        }
        return result;
      };
      const Table soft = table(&trace, strip_scene, true, true, false, false, true);
      const Table hard = table(&trace, strip_scene, true, false, false, false, false);
      const Table blocked = table(&trace, strip_scene, false, true, false, false, false);
      const Table control = table(&trace, opaque_scene, true, true, false, false, false);
      const Table sigma = table(&trace, strip_scene, true, true, true, false, false);
      const Table lit = table(&cloth_lit, strip_scene, true, true, true, true, true);
      const Table lit_as_lowest = table(&cloth_lit, strip_scene, true, true, true, false, false);
      const bool distances = sigma.wrong == 0 && lit.wrong == 0 && lit_as_lowest.wrong == 7;
      std::printf("%s 5 SC1 SIGMA's distance: %zu of %zu rows wrong; NRD-Sample's form by its own rule %zu; CONTROL it by ours: %zu rows wrong (must be 7: the five with light, the five sheets, the solid behind)\n",
                  distances ? "PASS" : "FAIL", sigma.wrong, strips.size(), lit.wrong, lit_as_lowest.wrong);
      if (!distances) ++failures;
      const bool holds = soft.wrong == 0 && hard.wrong == 0 && blocked.wrong == 0;
      std::printf("%s 5 SC1 cloth and leaves on the way to the sun: %zu soft, %zu hard, %zu with Coloured Shadows off of %zu rows wrong (largest error %.1e, %.1e); "
                  "CONTROL cloth built opaque: %zu rows wrong (must be some)\n",
                  (holds && control.wrong > 0) ? "PASS" : "FAIL", soft.wrong, hard.wrong, blocked.wrong, strips.size(), soft.error, hard.error, control.wrong);
      if (!holds || control.wrong == 0) ++failures;
    }
    // SC3.
    {
      constexpr uint32_t CLUSTER = 64;  // texels across one record
      constexpr uint32_t CLUSTERS = 3;
      constexpr uint32_t ACROSS = CLUSTER * CLUSTERS;
      constexpr uint32_t ROWS = 32;
      constexpr double PIXEL_AT_1_M = 0.000613;  // 4K, 67 degrees high
      // rt_scene.hlsli / rt_sun.hlsli
      constexpr uint32_t SUN_SHADOWS = 1u;
      constexpr uint32_t CLOTH_LIGHT = 16u;
      constexpr uint32_t SHEETS_MET = 1u << 25;
      constexpr uint32_t PART_SUN = 1u << 30;
      constexpr uint32_t NRD_SUN = 2097152u;
      constexpr uint32_t RECORD_MASKED = 1u;
      constexpr uint32_t RECORD_THIN = 2u;
      constexpr uint32_t RECORD_GRASS = 8u;
      constexpr uint32_t PATH_GUIDES = 64u;  // rt_scene.hlsli
      constexpr uint32_t NORMAL_UP = 32767u | (65534u << 16);  // surface_targets.hpp's octahedron
      constexpr double THIN_TRANSMITTANCE = 0.35;
      constexpr double FOLD = 1.0;  // metres off the sheet
      Pass shipped, own_passed, camera_side, sigma, sigma_unasked;
      CHECK(make_pass(L"rt_trace.cs_6_5.hlsl", {}, &shipped));
      // The fault knows the texel's own sheet by a ray without alpha tests: every cut-out here is whole, and the driver (595.79) has no memory for this program with TRACE_SURFACE twice in it.
      CHECK(make_pass(L"rt_trace.cs_6_5.hlsl", {}, &own_passed,
                      std::vector<Edit>{{"float first = ray.TMax;",
                                         "float first = ray.TMax; RayDesc shown; shown.Origin = origin + float3(0.f, 0.2f, 0.f); shown.Direction = float3(0.f, -1.f, 0.f); "
                                         "shown.TMin = 0.f; shown.TMax = 0.4f; SCENE_QUERY(RAY_FLAG_FORCE_OPAQUE | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES) own; "
                                         "own.TraceRayInline(scene, RAY_FLAG_NONE, PATH_RAYS_UNTIL_ROUND_2, shown); own.Proceed(); "
                                         "const uint sheet = (own.CommittedStatus() == COMMITTED_TRIANGLE_HIT) ? own.CommittedInstanceID() : 0xFFFFFFFFu;"},
                                        {"const float met = query.CandidateTriangleRayT();",
                                         "const float met = query.CandidateTriangleRayT(); if (record == sheet && met < 3.f) continue;"}}));
      CHECK(make_pass(L"rt_trace.cs_6_5.hlsl", {}, &camera_side,
                      std::vector<Edit>{{"((dot(normal, toward) >= 0.f) ? normal : -normal) * QuarterPixel", "normal * QuarterPixel"}}));
      CHECK(make_pass(L"rt_trace.cs_6_5.hlsl", {L"NRD_AO_HIT_DISTANCE"}, &sigma));
      CHECK(make_pass(L"rt_trace.cs_6_5.hlsl", {L"NRD_AO_HIT_DISTANCE"}, &sigma_unasked,
                      std::vector<Edit>{{"((shown_flags & RECORD_THIN) == 0u && ((shown_flags & RECORD_MASKED)", "(((shown_flags & RECORD_MASKED)"}}));
      ComPtr<ID3D12Resource> places_texture = texture(ACROSS, ROWS, DXGI_FORMAT_R32G32B32A32_FLOAT);
      ComPtr<ID3D12Resource> normals_texture = texture(ACROSS, ROWS, DXGI_FORMAT_R32_UINT);
      ComPtr<ID3D12Resource> guides_texture = texture(ACROSS, ROWS, DXGI_FORMAT_R32G32B32A32_FLOAT);
      ComPtr<ID3D12Resource> low_sun_texture = texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
      ComPtr<ID3D12Resource> rays_texture = texture(ACROSS, ROWS, DXGI_FORMAT_R32G32_FLOAT);
      fill(guides_texture.Get(), std::vector<std::array<float, 4>>(size_t{ACROSS} * ROWS, {0.f, 1.f, 0.f, 0.f}).data(), 16);
      struct Look {
        double distance;  // metres, straight over the sheet
        bool drawn;       // the draw gave the place and the normal
        double sun;       // degrees over the sheet's plane; below 0: behind it
        bool fold;
        std::array<uint32_t, CLUSTERS> flags = {RECORD_THIN, RECORD_THIN, RECORD_THIN};
      };
      struct Shown {
        std::array<double, CLUSTERS> lit = {};  // the share of texels with light 1
        double least = 1.0e9;
        double most = -1.0;
        double step = 0.0;  // the largest at a cluster's edge
      };
      const auto look = [&](Pass* pass, const Look& view, bool guides) {
        const double pixel = view.distance * PIXEL_AT_1_M;
        const double side = (view.sun > 0.0) ? 1.0 : -1.0;
        const double angle = view.sun * 3.14159265358979 / 180.0;
        std::vector<Shape> shapes(CLUSTERS);
        for (uint32_t cluster = 0; cluster < CLUSTERS; ++cluster) {
          quad(&shapes[cluster].triangles, {(cluster + 0.5 - CLUSTERS * 0.5) * CLUSTER * pixel, 0.0, 0.0}, {CLUSTER * 0.5 * pixel, 0.0, 0.0}, {0.0, 0.0, 20.0});
          shapes[cluster].flags = (view.flags[cluster] == 0u) ? D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE : D3D12_RAYTRACING_GEOMETRY_FLAG_NO_DUPLICATE_ANYHIT_INVOCATION;
        }
        if (view.fold) quad(&shapes[1].triangles, {0.0, side * FOLD, 0.0}, {ACROSS * pixel, 0.0, 0.0}, {0.0, 0.0, 20.0});
        const Scene hung = build_shapes(shapes);
        std::array<std::array<uint32_t, 4>, CLUSTERS> hung_records = {};
        for (uint32_t cluster = 0; cluster < CLUSTERS; ++cluster) hung_records[cluster][2] = view.flags[cluster] << 16;
        constexpr std::array<uint32_t, 4> kept_masks = {0u, 0u, 1u, 1u | (1u << 16)};  // SC1's: all of a cut-out is kept
        ComPtr<ID3D12Resource> records_buffer = upload(hung_records.data(), sizeof(hung_records));
        ComPtr<ID3D12Resource> masks_buffer = upload(kept_masks.data(), sizeof(kept_masks));
        std::vector<std::array<float, 4>> places(size_t{ACROSS} * ROWS);
        for (uint32_t y = 0; y < ROWS; ++y) {
          for (uint32_t x = 0; x < ACROSS; ++x) {
            places[size_t{y} * ACROSS + x] = {static_cast<float>((x - (ACROSS - 1) * 0.5) * pixel), static_cast<float>(view.drawn ? 0.0 : -0.1 * pixel),
                                              static_cast<float>((y - (ROWS - 1) * 0.5) * pixel), static_cast<float>(view.distance)};
          }
        }
        const auto far_off = static_cast<float>(view.distance);
        std::vector<std::array<float, 4>> low_sun(16, {0.f, 0.f, 0.f, 0.f});
        low_sun[0] = {0.f, static_cast<float>(std::sin(angle)), static_cast<float>(std::cos(angle)), 1.f};
        low_sun[1] = {0.f, far_off, 0.f, 1.f};
        fill(places_texture.Get(), places.data(), 16);
        fill(normals_texture.Get(), std::vector<uint32_t>(places.size(), view.drawn ? NORMAL_UP : 0u).data(), 4);
        fill(low_sun_texture.Get(), low_sun.data(), 16);
        Shown shown;
        std::map<std::string, ID3D12Resource*> bound = {{"scene", hung.tlas.Get()},
                                                        {"positions", places_texture.Get()},
                                                        {"geo_normals", normals_texture.Get()},
                                                        {"sun", low_sun_texture.Get()},
                                                        {"records", records_buffer.Get()},
                                                        {"hit_texture_table", masks_buffer.Get()},
                                                        {"sun_rays", rays_texture.Get()}};
        if (guides) bound["guide_normals"] = guides_texture.Get();
        if (!execute()) return shown;
        bind_pass(pass, bound);
        set_uint(pass, "Settings", "frame", 1);
        set_uint(pass, "Settings", "flags", SUN_SHADOWS | CLOTH_LIGHT | SHEETS_MET | PART_SUN | (guides ? NRD_SUN : 0u));
        set_uint(pass, "Settings", "width", ACROSS);
        set_uint(pass, "Settings", "height", ROWS);
        set_float(pass, "Settings", "sun_cone", 1.0e-3f);
        set_uint(pass, "Settings", "shadow_rays", 1);
        if (guides) set_uint(pass, "Paths", "path_flags", PATH_GUIDES);
        const auto focal = static_cast<float>(2.0 * view.distance / (ROWS * pixel));
        const std::array<std::array<float, 4>, 4> down = {{{focal * ROWS / ACROSS, 0.f, 0.f, 0.f}, {0.f, 0.f, focal, 0.f}, {0.f, -1.f, 0.f, far_off - 1.f}, {0.f, -1.f, 0.f, far_off}}};
        set_constant(pass, "Paths", "view_projection", down.data(), sizeof(down));
        if (!dispatch(pass, ACROSS, ROWS)) return shown;
        const std::vector<uint8_t> texels = read(rays_texture.Get(), 8);
        const auto light = [&](uint32_t x, uint32_t y) {
          float lit = 0.f;
          std::memcpy(&lit, texels.data() + (size_t{y} * ACROSS + x) * 8, 4);
          return static_cast<double>(lit);
        };
        for (uint32_t y = 0; y < ROWS; ++y) {
          for (uint32_t x = 0; x < ACROSS; ++x) {
            shown.lit[x / CLUSTER] += (light(x, y) == 1.0) ? 1.0 / (CLUSTER * ROWS) : 0.0;
            shown.least = std::min(shown.least, light(x, y));
            shown.most = std::max(shown.most, light(x, y));
            if (x != 0 && x % CLUSTER == 0) shown.step = std::max(shown.step, std::abs(light(x, y) - light(x - 1, y)));
          }
        }
        return shown;
      };
      size_t wrong = 0;
      size_t passed_caught = 0;
      size_t side_caught = 0;
      for (const auto& [distance, drawn] : {std::pair{20.0, false}, std::pair{100.0, true}}) {
        for (const double sun : {10.0, -10.0, 60.0, -60.0}) {
          for (const bool fold : {false, true}) {
            const Look view = {.distance = distance, .drawn = drawn, .sun = sun, .fold = fold};
            const auto right = [fold](const Shown& shown) {
              if (!fold) return std::ranges::min(shown.lit) >= 0.99;
              return std::abs(shown.least - THIN_TRANSMITTANCE) <= 0.01 && std::abs(shown.most - THIN_TRANSMITTANCE) <= 0.01 && shown.step <= 0.01;
            };
            const Shown shown = look(&shipped, view, false);
            wrong += right(shown) ? 0 : 1;
            std::printf("SC3 %5.0f m, sun %4.0f degrees, %s: lit %.4f %.4f %.4f of the clusters, light %.4f to %.4f, step at an edge %.4f %s\n", distance, sun,
                        fold ? "a fold" : "alone ", shown.lit[0], shown.lit[1], shown.lit[2], shown.least, shown.most, shown.step, right(shown) ? "ok" : "WRONG");
            if (fold && std::abs(sun) == 60.0) passed_caught += (look(&own_passed, view, false).step > 0.01) ? 1 : 0;  // at 10 degrees the fold is 5.8 m along the ray
            // At 60 degrees the quarter pixel along the sun (0.22 down) takes that start under the sheet again (0.1 under + 0.25 up): no fault to see.
            if (!fold && !drawn && sun == -10.0) side_caught += right(look(&camera_side, view, false)) ? 0 : 1;
          }
        }
      }
      std::printf("%s 5 SC3 cloth shades itself as every surface: %zu of 16 looks wrong; CONTROL its own record passed: a step in %zu of 4; CONTROL the start on the camera's side: %zu of 1 wrong\n",
                  (wrong == 0 && passed_caught == 4 && side_caught == 1) ? "PASS" : "FAIL", wrong, passed_caught, side_caught);
      if (wrong != 0 || passed_caught != 4 || side_caught != 1) ++failures;
      const Look turned_away = {.distance = 20.0, .drawn = false, .sun = -60.0, .fold = false, .flags = {RECORD_THIN, RECORD_THIN | RECORD_MASKED | RECORD_GRASS, 0u}};
      const Shown asked = look(&sigma, turned_away, true);
      const Shown unasked = look(&sigma_unasked, turned_away, true);
      const bool cloth_asked = asked.lit[0] >= 0.99 && asked.lit[1] >= 0.99 && asked.lit[2] == 0.0;
      const bool cloth_unasked = unasked.lit[0] == 0.0 && unasked.lit[1] == 0.0;
      std::printf("%s 5 SC3 SIGMA's facing question, turned from the sun: lit %.4f whole cloth, %.4f cloth with holes, %.4f a solid (must be 0); CONTROL cloth not asked: %.4f, %.4f (must be 0)\n",
                  (cloth_asked && cloth_unasked) ? "PASS" : "FAIL", asked.lit[0], asked.lit[1], asked.lit[2], unasked.lit[0], unasked.lit[1]);
      if (!cloth_asked || !cloth_unasked) ++failures;
    }
    // SC2.
    {
      constexpr uint32_t COLUMNS = 16;
      constexpr uint32_t ROWS = 16;
      constexpr uint32_t INNER = 4;  // texels left out along a strip's sides
      constexpr uint32_t MANY_RAYS = 8;
      // rt_scene.hlsli / rt_trace.cs_6_5.hlsl
      constexpr uint32_t SUN_SHADOWS = 1u;
      constexpr uint32_t CLOTH_LIGHT = 16u;
      constexpr uint32_t SMOKE_MET = 262144u;
      constexpr uint32_t NRD_SUN = 2097152u;
      constexpr uint32_t SHEETS_MET = 1u << 25;
      constexpr uint32_t PART_SUN = 1u << 30;
      constexpr uint32_t RECORD_MASKED = 1u;
      constexpr uint32_t RECORD_THIN = 2u;
      constexpr uint32_t RECORD_SMOKE = 4u;
      constexpr uint32_t RECORD_GRASS = 8u;
      constexpr double THROUGH = 0.35;  // THIN_TRANSMITTANCE
      enum Kind : uint8_t { SOLID, SHEET, BLADE, CARD, PUFF, KINDS };
      struct Hung {
        Kind kind;
        double height;  // metres over the ground
        bool whole = false;  // across the whole strip where the strip is `half`
      };
      struct Strip {
        const char* name;
        std::vector<Hung> hung;
        double light;            // what arrives, but for the smoke
        double blocker = 0.0;    // the height of the lowest thing met but smoke; 0: none
        bool half = false;       // over the left half alone, up to the middle of texel COLUMNS / 2
        double past = 0.0;       // half: the blocker's height right of the edge; 0: none, the light there is 1 or the smoke's
      };
      const std::vector<Strip> strips = {
          {"smoke alone", {{PUFF, 1.0}}, 1.0},
          {"a blade of grass", {{BLADE, 1.0}}, 0.0, 1.0},
          {"a sheet over grass", {{BLADE, 1.0}, {SHEET, 2.0}}, 0.0, 1.0},
          {"a sheet under grass", {{SHEET, 1.0}, {BLADE, 2.0}}, 0.0, 1.0},
          {"a sheet over a far tree's card", {{CARD, 1.0}, {SHEET, 2.0}}, 0.0, 1.0},
          {"a sheet under a far tree's card", {{SHEET, 1.0}, {CARD, 2.0}}, 0.0, 1.0},
          {"a sheet over smoke", {{PUFF, 1.0}, {SHEET, 2.0}}, THROUGH, 2.0},
          {"a sheet under smoke", {{SHEET, 1.0}, {PUFF, 2.0}}, THROUGH, 1.0},
          {"a solid's edge", {{SOLID, 1.0}}, 0.0, 1.0, true},
          {"a solid's edge over smoke", {{PUFF, 0.5, true}, {SOLID, 1.0}}, 0.0, 1.0, true},
          {"a solid's edge under a solid", {{SOLID, 1.0}, {SOLID, 2.0, true}}, 0.0, 1.0, true, 2.0},
      };
      const auto across = static_cast<uint32_t>(strips.size()) * COLUMNS;
      std::vector<std::array<float, 4>> strip_positions(size_t{across} * ROWS);
      for (uint32_t y = 0; y < ROWS; ++y) {
        for (uint32_t x = 0; x < across; ++x) {
          strip_positions[size_t{y} * across + x] = {(x - (across - 1) * 0.5f) * STEP, 0.f, (y - (ROWS - 1) * 0.5f) * STEP, 10.f};
        }
      }
      std::vector<Shape> shapes(KINDS);
      for (Shape& shape : shapes) {
        quad(&shape.triangles, {0.0, -100.0, 0.0}, {0.5, 0.0, 0.0}, {0.0, 0.0, 0.5});  // no shape without a triangle
        shape.flags = D3D12_RAYTRACING_GEOMETRY_FLAG_NONE;
      }
      shapes[SOLID].flags = D3D12_RAYTRACING_GEOMETRY_FLAG_OPAQUE;
      shapes[SHEET].flags = shapes[PUFF].flags = D3D12_RAYTRACING_GEOMETRY_FLAG_NO_DUPLICATE_ANYHIT_INVOCATION;  // the product's: cloth and smoke alone
      for (size_t strip = 0; strip < strips.size(); ++strip) {
        const double middle = ((strip + 0.5) * COLUMNS - across * 0.5) * STEP;
        const double left = middle - COLUMNS * 0.5 * STEP;
        for (const auto& [kind, height, whole] : strips[strip].hung) {
          const double right = (strips[strip].half && !whole) ? middle + 0.5 * STEP : middle + COLUMNS * 0.5 * STEP;
          quad(&shapes[kind].triangles, {(left + right) * 0.5, height, 0.0}, {(right - left) * 0.5, 0.0, 0.0}, {0.0, 0.0, ROWS * STEP});
        }
      }
      // The scene and the smoke's own (smoke, the cards only the sun meets) share the records, so both hold every shape; a mask of 0 is never met.
      const std::array<UINT, KINDS> scene_masks = {0x01, 0x01, 0x08, 0x00, 0x00};
      const std::array<UINT, KINDS> smoke_masks = {0x00, 0x00, 0x00, 0x01, 0x02};
      for (size_t kind = 0; kind < KINDS; ++kind) shapes[kind].mask = scene_masks[kind];
      const Scene solid_scene = build_shapes(shapes);
      for (size_t kind = 0; kind < KINDS; ++kind) shapes[kind].mask = smoke_masks[kind];
      const Scene smoke_scene = build_shapes(shapes);
      // No atlas is bound: every alpha is 0 and passes a cut-off of 0.
      const std::array<std::array<uint32_t, 4>, KINDS> strip_records = {{{},
                                                                         {0u, 0u, RECORD_THIN << 16, 0u},
                                                                         {0u, 0u, (RECORD_MASKED | RECORD_GRASS) << 16, 0u},
                                                                         {0u, 0u, RECORD_MASKED << 16, 0u},
                                                                         {0u, 0u, RECORD_SMOKE << 16, 0u}}};
      // A puff's corners: 1 + its opacity (a half), its radius (0.125 m).
      const std::vector<uint32_t> puff_corners(shapes[PUFF].triangles.size(), 0x3E00u | (0x3000u << 16));
      std::vector<std::array<float, 4>> overhead_sun(16, {0.f, 0.f, 0.f, 0.f});
      overhead_sun[0] = {0.f, 1.f, 0.f, 1.f};
      overhead_sun[1] = {0.f, 10.f, 0.f, 1.f};
      ComPtr<ID3D12Resource> records_buffer = upload(strip_records.data(), sizeof(strip_records));
      ComPtr<ID3D12Resource> corners_buffer = upload(puff_corners.data(), puff_corners.size() * 4);
      ComPtr<ID3D12Resource> strip_positions_texture = texture(across, ROWS, DXGI_FORMAT_R32G32B32A32_FLOAT);
      ComPtr<ID3D12Resource> overhead_sun_texture = texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
      ComPtr<ID3D12Resource> strip_rays_texture = texture(across, ROWS, DXGI_FORMAT_R32G32_FLOAT);
      fill(strip_positions_texture.Get(), strip_positions.data(), 16);
      fill(overhead_sun_texture.Get(), overhead_sun.data(), 16);
      CHECK(execute());
      constexpr float FOCAL = 2.f * 10.f / (ROWS * STEP);
      const std::array<std::array<float, 4>, 4> down = {{{FOCAL * ROWS / across, 0.f, 0.f, 0.f}, {0.f, 0.f, FOCAL, 0.f}, {0.f, -1.f, 0.f, 9.f}, {0.f, -1.f, 0.f, 10.f}}};
      // The rows whose ground does not show the table's. One ray a pixel: all but the edge, whose middle it only grazes. Several, each from its
      // own spot: the smoke's share by its range alone (a strip's spots are not the next one's).
      const auto wrong_rows = [&](const std::vector<std::wstring>& defines, uint32_t rays, bool sigma, bool print) {
        std::vector<std::string> wrong;
        Pass trace;
        if (!make_pass(L"rt_trace.cs_6_5.hlsl", defines, &trace)) return std::vector<std::string>{"no pass"};
        bind_pass(&trace, {{"scene", solid_scene.tlas.Get()},
                           {"smoke_scene", smoke_scene.tlas.Get()},
                           {"positions", strip_positions_texture.Get()},
                           {"sun", overhead_sun_texture.Get()},
                           {"records", records_buffer.Get()},
                           {"uv_pool", corners_buffer.Get()},
                           {"sun_rays", strip_rays_texture.Get()}});
        set_uint(&trace, "Settings", "frame", 1);
        set_uint(&trace, "Settings", "flags", SUN_SHADOWS | CLOTH_LIGHT | SHEETS_MET | SMOKE_MET | PART_SUN | (sigma ? NRD_SUN : 0u));
        set_uint(&trace, "Settings", "width", across);
        set_uint(&trace, "Settings", "height", ROWS);
        set_float(&trace, "Settings", "sun_cone", 1.0e-6f);  // sun_rays (the light, the blocker's distance), straight up
        set_uint(&trace, "Settings", "shadow_rays", rays);
        set_constant(&trace, "Paths", "view_projection", down.data(), sizeof(down));
        if (!dispatch(&trace, across, ROWS)) return std::vector<std::string>{"no dispatch"};
        const std::vector<uint8_t> texels = read(strip_rays_texture.Get(), 8);
        const auto ray_at = [&](size_t strip, uint32_t x, uint32_t y) {
          std::array<float, 2> ray = {};
          std::memcpy(ray.data(), texels.data() + (size_t{y} * across + strip * COLUMNS + x) * 8, 8);
          return ray;
        };
        for (size_t strip = 0; strip < strips.size(); ++strip) {
          const auto& [name, hung, light, blocker, half, past] = strips[strip];
          if (half && rays == 1) continue;
          const bool smoky = std::any_of(hung.begin(), hung.end(), [](const Hung& thing) { return thing.kind == PUFF; });
          std::array<float, 2> lowest = {1.0e9f, 1.0e9f};
          std::array<float, 2> highest = {-1.f, -1.f};
          size_t off = 0;
          for (uint32_t y = INNER; y + INNER < ROWS; ++y) {
            for (uint32_t x = INNER; x + INNER < COLUMNS; ++x) {
              const std::array<float, 2> ray = ray_at(strip, x, y);
              for (size_t part = 0; part < 2; ++part) {
                lowest[part] = std::min(lowest[part], ray[part]);
                highest[part] = std::max(highest[part], ray[part]);
              }
              bool light_right = false;
              if (half && (x < COLUMNS / 2 || past > 0.0)) {
                light_right = ray[0] == 0.f;
              } else if (half && x == COLUMNS / 2) {
                light_right = ray[0] > 0.f && ray[0] < 1.f;
              } else if (half) {
                light_right = smoky ? (ray[0] > 0.64 && ray[0] < 0.95) : ray[0] == 1.f;
              } else if (!smoky) {
                light_right = std::abs(ray[0] - light) <= 1.0e-6;
              } else if (strip == 0 || rays > 1) {  // the disc's share within the strip's inner texels: 1 - 0.7 x a half at its centre
                light_right = ray[0] > 0.64 * light && ray[0] < 0.95 * light;
              } else {
                light_right = std::abs(ray[0] - light * ray_at(0, x, y)[0]) <= 1.0e-4;
              }
              const double expected = (half && x > COLUMNS / 2) ? past : blocker;
              // On the edge between two solids: the mean of both, neither the nearer's nor the farther's (one ray of eight at least met each).
              const bool distance_right = (past > 0.0 && x == COLUMNS / 2) ? (ray[1] > blocker + 0.05 && ray[1] < past - 0.12)
                                          : (expected == 0.0)              ? ray[1] == 0.f
                                                                           : (ray[1] > expected - 0.1 && ray[1] <= expected);
              if (!light_right || !distance_right) ++off;
            }
          }
          if (off != 0) wrong.emplace_back(name);
          if (print || off != 0) {
            std::printf("SC2 %u rays%s %-32s light %.6f to %.6f, met at %.4f to %.4f m (%.2f), %zu texels off%s\n", rays, sigma ? ", SIGMA" : "", name, lowest[0],
                        highest[0], lowest[1], highest[1], blocker, off, defines.empty() ? "" : ", a build with defines");
          }
        }
        return wrong;
      };
      const std::vector<std::string> none;
      const std::vector<std::string> grass_alone = {"a sheet under grass"};
      const std::vector<std::string> edges_alone = {"a solid's edge", "a solid's edge over smoke"};
      const std::vector<std::string> smoke_edge_alone = {"a solid's edge over smoke"};
      const bool built_in = wrong_rows({}, 1, false, true) == none;
      const bool nearest = wrong_rows({L"NRD_AO_HIT_DISTANCE"}, 1, true, true) == none;
      const bool many = wrong_rows({}, MANY_RAYS, false, true) == none;
      const std::vector<std::string> blade_rows = wrong_rows({L"CONTROL_BLADE_OVER_CLOTH"}, 1, false, false);
      const std::vector<std::string> nearest_blade_rows = wrong_rows({L"NRD_AO_HIT_DISTANCE", L"CONTROL_BLADE_OVER_CLOTH"}, 1, true, false);
      const bool blade_seen = blade_rows == grass_alone && nearest_blade_rows == grass_alone;
      const bool share_seen = wrong_rows({L"CONTROL_BLOCKERS_OF_ALL_RAYS"}, MANY_RAYS, false, false) == edges_alone;
      const bool smoke_seen = wrong_rows({L"CONTROL_SMOKE_IS_A_BLOCKER"}, MANY_RAYS, false, false) == smoke_edge_alone;
      const bool holds = built_in && nearest && many;
      std::printf("%s 5 SC2 cloth with grass, a card or smoke on one ray: one ray %s, SIGMA's %s, %u rays %s; CONTROL the blade's distance over the cloth's %s, "
                  "CONTROL the blockers' distance over all rays %s, CONTROL smoke counted as a blocker %s\n",
                  (holds && blade_seen && share_seen && smoke_seen) ? "PASS" : "FAIL", built_in ? "holds" : "FAILS", nearest ? "holds" : "FAILS", MANY_RAYS, many ? "hold" : "FAIL",
                  blade_seen ? "fails its row alone" : "is NOT seen as it must", share_seen ? "fails its rows alone" : "is NOT seen as it must",
                  smoke_seen ? "fails its row alone" : "is NOT seen as it must");
      if (!holds || !blade_seen || !share_seen || !smoke_seen) ++failures;
    }
  }

  // 6. AO at a quarter rate: every surface of a block is served in every frame.
  if (asked_for({6})) {
    // Odd, in textures of even sides whose texels past the edge hold a surface: only the size tells them from the screen's.
    constexpr uint32_t QUARTER_WIDTH = 259;
    constexpr uint32_t QUARTER_HEIGHT = 67;
    constexpr uint32_t TEXTURE_WIDTH = 264;
    constexpr uint32_t TEXTURE_HEIGHT = 72;
    constexpr float PIXEL = 0.001f;  // metres
    constexpr uint8_t BEFORE = 128;  // what stood in the AO texture before the frame
    // rt_scene.hlsli
    constexpr uint32_t AMBIENT_OCCLUSION = 2u;
    constexpr uint32_t AMBIENT_QUARTER = 4u;
    // The camera 10 m up, straight down, for the surfaces' normals (rt_surface_normal.hlsli): the picture's axes and the view's in rows 0, 1, 3.
    constexpr std::array<std::array<float, 4>, 4> DOWN = {{{1.f, 0.f, 0.f, 0.f}, {0.f, 0.f, -1.f, 0.f}, {}, {0.f, -1.f, 0.f, 10.f}}};
    // A block's sky corners: each of the 16 patterns.
    const auto sky = [](uint32_t x, uint32_t y) {
      return x < QUARTER_WIDTH && y < QUARTER_HEIGHT && ((((x / 2) + (y / 2) * 5) >> ((x & 1u) + (y & 1u) * 2u)) & 1u) != 0u;
    };
    std::vector<std::array<float, 4>> block_positions(size_t{TEXTURE_WIDTH} * TEXTURE_HEIGHT);
    for (uint32_t y = 0; y < TEXTURE_HEIGHT; ++y) {
      for (uint32_t x = 0; x < TEXTURE_WIDTH; ++x) {
        block_positions[size_t{y} * TEXTURE_WIDTH + x] = {x * PIXEL, 0.f, y * PIXEL, sky(x, y) ? 0.f : 10.f};
      }
    }
    std::vector<std::array<float, 3>> roof_triangles;
    quad(&roof_triangles, {0.0, 0.0, 0.0}, {1000.0, 0.0, 0.0}, {0.0, 0.0, 1000.0});
    quad(&roof_triangles, {0.0, 0.1, 0.0}, {1000.0, 0.0, 0.0}, {0.0, 0.0, 1000.0});
    const Scene closed_scene = build_scene(roof_triangles);
    std::vector<std::array<float, 4>> camera_above(16, {0.f, 0.f, 0.f, 0.f});
    camera_above[1] = {0.f, 10.f, 0.f, 1.f};
    const std::vector<uint8_t> before(block_positions.size(), BEFORE);
    ComPtr<ID3D12Resource> block_positions_texture = texture(TEXTURE_WIDTH, TEXTURE_HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    ComPtr<ID3D12Resource> camera_texture = texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
    ComPtr<ID3D12Resource> ambient_texture = texture(TEXTURE_WIDTH, TEXTURE_HEIGHT, DXGI_FORMAT_R8_UNORM);
    fill(block_positions_texture.Get(), block_positions.data(), 16);
    fill(camera_texture.Get(), camera_above.data(), 16);
    CHECK(execute());
    for (const bool control : {false, true}) {
      Pass trace;
      CHECK(make_pass(L"rt_trace.cs_6_5.hlsl", control ? std::vector<std::wstring>{L"CONTROL_QUARTER_FRAME_CORNER"} : std::vector<std::wstring>{}, &trace));
      bind_pass(&trace, {{"scene", closed_scene.tlas.Get()},
                         {"positions", block_positions_texture.Get()},
                         {"sun", camera_texture.Get()},
                         {"ambient", ambient_texture.Get()}});
      set_constant(&trace, "Paths", "view_projection", DOWN.data(), sizeof(DOWN));
      set_uint(&trace, "Settings", "flags", AMBIENT_OCCLUSION | AMBIENT_QUARTER);
      set_uint(&trace, "Settings", "width", QUARTER_WIDTH);
      set_uint(&trace, "Settings", "height", QUARTER_HEIGHT);
      set_uint(&trace, "Settings", "ambient_rays", 1);
      set_float(&trace, "Settings", "ambient_range", 1000.f);
      size_t surfaces = 0;  // of the four frames
      size_t kept = 0;      // surfaces no ray served
      size_t kept_expected = 0;
      size_t wrong = 0;     // a surface neither 0 nor kept, a sky pixel not 1, a texel past the edge written
      for (uint32_t frame = 0; frame < 4; ++frame) {
        fill(ambient_texture.Get(), before.data(), 1);
        CHECK(execute());
        set_uint(&trace, "Settings", "frame", frame);
        CHECK(dispatch(&trace, TEXTURE_WIDTH, TEXTURE_HEIGHT));
        const std::vector<uint8_t> ambient = read(ambient_texture.Get(), 1);
        for (uint32_t y = 0; y < TEXTURE_HEIGHT; ++y) {
          for (uint32_t x = 0; x < TEXTURE_WIDTH; ++x) {
            const uint8_t value = ambient[size_t{y} * TEXTURE_WIDTH + x];
            if (x >= QUARTER_WIDTH || y >= QUARTER_HEIGHT) {
              wrong += (value != BEFORE) ? 1 : 0;
            } else if (sky(x, y)) {
              wrong += (value != 255) ? 1 : 0;
            } else {
              const uint32_t frame_x = (x & ~1u) + (frame & 1u);
              const uint32_t frame_y = (y & ~1u) + (frame >> 1);
              kept_expected += (frame_x >= QUARTER_WIDTH || frame_y >= QUARTER_HEIGHT || sky(frame_x, frame_y)) ? 1 : 0;
              ++surfaces;
              kept += (value == BEFORE) ? 1 : 0;
              wrong += (value != BEFORE && value != 0) ? 1 : 0;
            }
          }
        }
      }
      const bool holds = wrong == 0 && kept_expected > 0 && kept == (control ? kept_expected : 0);
      std::printf("%s 6 AO Rate Quarter%s: of %zu surface pixels in 4 frames %zu got no ray (%s %zu); %zu values wrong\n", holds ? "PASS" : "FAIL",
                  control ? " CONTROL CONTROL_QUARTER_FRAME_CORNER" : "", surfaces, kept, control ? "the old form's:" : "fixed: 0; the old form's:",
                  kept_expected, wrong);
      if (!holds) ++failures;
    }
  }

  // 8. The source's constants alone: one bounce texel in eight adds to each 32-bit sum (rt_cache_fill.cs_6_5.hlsl; the 8.0
  // below, not read from it: a fill with another share still passes here). The brightest recording's mean y is 21.
  if (asked_for({8})) {
    std::ifstream file(repository + "\\src\\games\\twattila\\dlaa_helper\\rt_path.hlsli");
    const std::string source((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const auto constant = [&](const std::string& name) {
      const size_t at = source.find("static const float " + name + " = ");
      return (at != std::string::npos) ? std::strtod(source.c_str() + at + 22 + name.size(), nullptr) : 0.0;
    };
    const double x = constant("LIGHT_FIT_X");
    const double most_y = constant("LIGHT_FIT_MAX_Y");
    const double y = constant("LIGHT_FIT_Y") * most_y;
    const double room_x = 4294967296.0 / std::max(x, 1.0) * 8.0;
    const double room_y = 4294967296.0 / std::max(y, 1.0) * 8.0;
    const double mean_y = room_y * most_y / (7680.0 * 4320.0);  // the mean y an 8K screen's sums hold
    const bool holds = x > 0.0 && room_x >= 7680.0 * 4320.0 && room_y >= 3840.0 * 2160.0 && mean_y >= 30.0 && most_y >= 60.0;
    std::printf("%s 8 the learned lighting's sums: room for %.1f million bounce texels of x (8K: 33.2), %.1f of y all at its limit %.0f (4K: 8.3); 8K "
                "up to a mean y of %.1f\n", holds ? "PASS" : "FAIL", room_x / 1.0e6, room_y / 1.0e6, most_y, mean_y);
    if (!holds) ++failures;
  }

  // 9. White noise under Ray Reconstruction, without it the AO's gradient turn and the torches' white noise too.
  if (asked_for({9})) {
    constexpr uint32_t SIDE = 512;
    constexpr uint32_t FRAMES = 8;
    constexpr float PIXEL = 0.001f;    // metres
    constexpr uint32_t LIGHTS = 32;    // rt_lights_pixel.hlsli: the first 4 every frame, the others in 7 turns
    constexpr uint32_t SLOT = 4;       // the light whose picks are looked at: the first that takes turns
    // rt_scene.hlsli, rt_camera.hlsli
    constexpr uint32_t AMBIENT_OCCLUSION = 2u;
    constexpr uint32_t RECONSTRUCTED = 256u;
    constexpr uint32_t LIGHT_IMPORTANCE = 16384u;
    constexpr uint32_t PATH_LIGHT_HISTORY = 131072u;
    constexpr std::array<std::array<float, 4>, 4> DOWN = {{{1.f, 0.f, 0.f, 0.f}, {0.f, 0.f, -1.f, 0.f}, {}, {0.f, -1.f, 0.f, 10.f}}};  // part 6's
    std::vector<std::array<float, 4>> floor_positions(size_t{SIDE} * SIDE);
    for (uint32_t y = 0; y < SIDE; ++y) {
      for (uint32_t x = 0; x < SIDE; ++x) {
        floor_positions[size_t{y} * SIDE + x] = {(x - (SIDE - 1) * 0.5f) * PIXEL, 0.f, (y - (SIDE - 1) * 0.5f) * PIXEL, 10.f};
      }
    }
    std::vector<std::array<float, 3>> wall_triangles;
    quad(&wall_triangles, {0.0, 0.0, 0.0}, {5000.0, 0.0, 0.0}, {0.0, 0.0, 5000.0});
    quad(&wall_triangles, {1.0, 0.0, 0.0}, {0.0, 5000.0, 0.0}, {0.0, 0.0, 5000.0});
    const Scene wall_scene = build_scene(wall_triangles);
    std::vector<std::array<float, 4>> camera_above(16, {0.f, 0.f, 0.f, 0.f});
    camera_above[1] = {0.f, 10.f, 0.f, 1.f};
    ComPtr<ID3D12Resource> floor_texture = texture(SIDE, SIDE, DXGI_FORMAT_R32G32B32A32_FLOAT);
    ComPtr<ID3D12Resource> camera_texture = texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
    ComPtr<ID3D12Resource> ambient_texture = texture(SIDE, SIDE, DXGI_FORMAT_R8_UNORM);
    ComPtr<ID3D12Resource> mask_texture = texture(SIDE, SIDE, DXGI_FORMAT_R32_UINT);
    ComPtr<ID3D12Resource> history_texture = texture(SIDE, SIDE, DXGI_FORMAT_R32_UINT);
    fill(floor_texture.Get(), floor_positions.data(), 16);
    fill(camera_texture.Get(), camera_above.data(), 16);
    CHECK(execute());
    const std::vector<uint32_t> all_lit(floor_positions.size(), 0xFFFFFFFFu);
    std::array<std::array<float, 4>, LIGHTS> lights = {};
    std::array<std::array<float, 4>, LIGHTS> light_colours = {};
    std::array<uint8_t, 128> light_previous = {};
    for (uint32_t light = 0; light < LIGHTS; ++light) {
      lights[light] = {50.f, 50.f, (light - (LIGHTS - 1) * 0.5f), 1000.f};
      light_colours[light] = {1.f, 1.f, 1.f, 0.f};
    }
    for (uint32_t light = 0; light < light_previous.size(); ++light) light_previous[light] = static_cast<uint8_t>(light);
    // The last trace's camera: the floor seen straight from above, each pixel's surface at its own pixel.
    const std::array<std::array<float, 4>, 4> above = {{{2.f / (SIDE * PIXEL), 0.f, 0.f, 0.f}, {0.f, 0.f, -2.f / (SIDE * PIXEL), 0.f}, {}, {0.f, 0.f, 0.f, 1.f}}};

    // The torches whose spheres the wall cuts, for the threshold: the first ones, traced in every frame.
    constexpr uint32_t CUT_LIGHTS = 4;
    std::array<std::array<float, 4>, LIGHTS> cut_lights = {};
    for (uint32_t light = 0; light < CUT_LIGHTS; ++light) {
      cut_lights[light] = {1.f, 10.f, (light - (CUT_LIGHTS - 1) * 0.5f), 1000.f};
    }
    const std::array<const char*, 4> names = {"AO's turn", "torch turns", "torch picks by importance", "torch threshold"};
    // The shared forms (the AO's without Ray Reconstruction, the torches' the control's).
    // Their correlations to the right, below and in the next frame. The AO: the gradient
    // noise of the pixel and frame under 1/2 (computed). The turns: 7 of them, (slot + frame + x / 8 + y / 8 * 7) % 7 == 0: the
    // pixel to the right is in the same block for 448 of 511 pairs and in another turn else, the blocks of a column share
    // theirs, and the next frame is another turn (-(1/7) / (6/7)). The picks: one number a block (448 of 511), new each frame.
    // The threshold: the AO's noise again. Of two rays, each open with the chance p, the torch is lit by 1 - (1 - p)^2 where it lies
    // under 1/2 and by p^2 else: the share is p, the correlations the noise's x p (1 - p).
    const std::array<std::array<double, 3>, 4> shared_forms = {{{-0.7725, -0.2377, -0.5785}, {0.8562, 1.0, -1.0 / 6.0}, {448.0 / 511.0, 448.0 / 511.0, 0.0},
                                                                {-0.7725, -0.2377, -0.5785}}};
    for (const bool control : {false, true}) {
      const std::vector<std::wstring> defines = control ? std::vector<std::wstring>{L"CONTROL_TURNS_SWAPPED", L"CONTROL_LIGHT_GRADIENT_NOISE"} : std::vector<std::wstring>{};
      Pass ao;
      Pass torches;
      CHECK(make_pass(L"rt_trace.cs_6_5.hlsl", defines, &ao));
      CHECK(make_pass(L"rt_lights.cs_6_5.hlsl", defines, &torches));
      bind_pass(&ao, {{"scene", wall_scene.tlas.Get()}, {"positions", floor_texture.Get()}, {"sun", camera_texture.Get()}, {"ambient", ambient_texture.Get()}});
      set_constant(&ao, "Paths", "view_projection", DOWN.data(), sizeof(DOWN));
      set_uint(&ao, "Settings", "ambient_rays", 1);
      set_float(&ao, "Settings", "ambient_range", 1000.f);
      bind_pass(&torches, {{"scene", wall_scene.tlas.Get()},
                           {"positions", floor_texture.Get()},
                           {"ambient_positions", floor_texture.Get()},
                           {"sun", camera_texture.Get()},
                           {"light_mask", mask_texture.Get()},
                           {"light_history", history_texture.Get()}});
      set_constant(&torches, "Lights", "light_colours", light_colours.data(), sizeof(light_colours));
      set_constant(&torches, "Lights", "light_previous", light_previous.data(), sizeof(light_previous));
      set_uint(&torches, "Paths", "path_flags", PATH_LIGHT_HISTORY);
      set_constant(&torches, "Paths", "view_projection", DOWN.data(), sizeof(DOWN));
      set_constant(&torches, "Paths", "previous_view_projection", above.data(), sizeof(above));
      for (size_t site = 0; site < names.size(); ++site) {
        const bool threshold = site == 3;
        const uint32_t looked_at = threshold ? 0u : SLOT;
        set_uint(&torches, "Settings", "shadow_rays", threshold ? 2 : 1);
        set_float(&torches, "Settings", "light_size", threshold ? 0.5f : 0.f);
        set_constant(&torches, "Lights", "lights", (threshold ? cut_lights : lights).data(), sizeof(lights));
        set_uint(&torches, "Lights", "light_count", threshold ? CUT_LIGHTS : LIGHTS);
        for (const bool reconstructed : {true, false}) {
          if (control && !reconstructed) continue;  // each draw's fault once
          if (threshold && !reconstructed) continue;  // hard shadows: both rays go to the torch's centre
          Pass* pass = (site == 0) ? &ao : &torches;
          set_uint(pass, "Settings", "width", SIDE);
          set_uint(pass, "Settings", "height", SIDE);
          set_uint(pass, "Settings", "flags", ((site == 0) ? AMBIENT_OCCLUSION : ((site == 2) ? LIGHT_IMPORTANCE : 0u)) | (reconstructed ? RECONSTRUCTED : 0u));
          std::vector<uint8_t> chosen(size_t{SIDE} * SIDE * FRAMES);  // 1: the ray was open; the torch was traced
          size_t other = 0;  // an AO of one ray neither 0 nor 1
          for (uint32_t frame = 0; frame < FRAMES; ++frame) {
            if (site != 0) {
              fill(history_texture.Get(), all_lit.data(), 4);
              CHECK(execute());
            }
            set_uint(pass, "Settings", "frame", frame);
            CHECK(dispatch(pass, SIDE, SIDE));
            const std::vector<uint8_t> texels = read((site == 0) ? ambient_texture.Get() : mask_texture.Get(), (site == 0) ? 1 : 4);
            for (size_t pixel = 0; pixel < floor_positions.size(); ++pixel) {
              uint8_t& value = chosen[frame * floor_positions.size() + pixel];
              if (site == 0) {
                value = (texels[pixel] == 255) ? 1 : 0;
                other += (texels[pixel] != 0 && texels[pixel] != 255) ? 1 : 0;
              } else {
                uint32_t word;
                std::memcpy(&word, texels.data() + pixel * 4, 4);
                value = ((word >> looked_at) & 1u) ^ 1u;
              }
            }
          }
          double mean = 0.0;
          for (const uint8_t value : chosen) mean += value;
          mean /= static_cast<double>(chosen.size());
          // The correlation with the pixel to the right, the one below and the same pixel in the next frame.
          const auto correlation = [&](uint32_t right, uint32_t down, uint32_t later) {
            double both = 0.0;
            double pairs = 0.0;
            for (uint32_t frame = 0; frame + later < FRAMES; ++frame) {
              for (uint32_t y = 0; y + down < SIDE; ++y) {
                for (uint32_t x = 0; x + right < SIDE; ++x) {
                  both += chosen[(size_t{frame} * SIDE + y) * SIDE + x] * chosen[(size_t{frame + later} * SIDE + y + down) * SIDE + x + right];
                  pairs += 1.0;
                }
              }
            }
            return (both / pairs - mean * mean) / std::max(mean * (1.0 - mean), 1e-9);
          };
          const std::array<double, 3> correlations = {correlation(1, 0, 0), correlation(0, 1, 0), correlation(0, 0, 1)};
          // White: each within 5 standard errors of 0. Shared over the screen: each at its form's value.
          const double bound = 5.0 / std::sqrt(static_cast<double>(chosen.size()) * (FRAMES - 1) / FRAMES);
          const bool white = std::all_of(correlations.begin(), correlations.end(), [&](double value) { return std::abs(value) <= bound; });
          const double kept = threshold ? mean * (1.0 - mean) : 1.0;
          const bool shared = std::equal(correlations.begin(), correlations.end(), shared_forms[site].begin(),
                                         [&](double value, double form) { return std::abs(value - form * kept) <= 0.02; });
          const bool own_white = reconstructed || site != 0;  // the torches' draws are the pixel's own in both modes
          const bool want_white = own_white != control;       // the control's shader takes the other form
          const bool holds = mean > 0.02 && mean < 0.98 && other == 0 && (want_white ? (white && !shared) : (shared && !white));
          std::printf("%s 9 %s %s%s: share %.4f, correlation right %.4f, below %.4f, next frame %.4f: %s (%s)\n", holds ? "PASS" : "FAIL", names[site],
                      reconstructed ? "under Ray Reconstruction" : "without it",
                      control ? (threshold ? " CONTROL CONTROL_LIGHT_GRADIENT_NOISE" : " CONTROL CONTROL_TURNS_SWAPPED") : "", mean, correlations[0],
                      correlations[1], correlations[2], white ? "white" : (shared ? "shared between pixels" : "neither"),
                      control ? "must be the other form" : (own_white ? "must be white" : "must be shared"));
          if (!holds) ++failures;
        }
      }
    }
  }

  // 12. Rays of ground drawn off the traced one start on the traced one.
  if (asked_for({12})) {
    constexpr uint32_t PLACES = 15;
    constexpr uint32_t BLOCK = 8;  // columns a place, the first and the last sky
    constexpr uint32_t ACROSS_ALL = PLACES * BLOCK;
    constexpr uint32_t SIDE = 16;
    constexpr double CAMERA = 50.0;  // its height
    constexpr uint32_t SUN_SHADOWS = 1u;
    constexpr uint32_t AMBIENT_OCCLUSION = 2u;
    constexpr uint32_t LIGHT_STEADY = 268435456u;
    constexpr uint32_t RAYS = 64;
    const Vec3 toward_sun = {0.8944272, 0.4472136, 0.0};
    struct Quad {
      size_t shape;  // 0 the ground and what stands on it, 1 solids of their own, 2 cut-outs, 3 grass
      Vec3 centre;   // from the place's x
      Vec3 u;
      Vec3 v;
    };
    struct Place {
      double x;       // from the camera
      double traced;  // the captured ground's height
      double drawn;   // the corners' lifts between them, on the ground
      double half;    // the ground's half width
      std::array<double, 2> walls;  // from the pixel (0: none)
      std::array<uint8_t, 3> lit;   // unmarked; marked: straight below, NVIDIA's
      bool ground = true;           // the pixel shows ground that is drawn off the traced one
      double slope = 0.0;           // of the ground along x, half as much again along z
      std::vector<Quad> more = {};
    };
    const std::vector<Place> places = {
        {100.0, 5.0, 5.09, 1.0, {0.05}, {1, 0, 1}},
        {110.0, -5.09, -5.09, 1.0, {0.05}, {0, 0, 0}, false},
        {10.0, 5.0, 5.0, 1.0, {0.05}, {0, 0, 0}, false},
        {14.0, -5.09, -5.0, 1.0, {0.05}, {1, 0, 0}},
        {25.0, 5.0, 5.04518, 1.0, {0.05}, {1, 0, 0}},
        {-19.5, 5.0, 5.03833, 9.0, {0.05}, {1, 0, 0}},
        {120.0, 5.0, 5.09, 1.0, {0.05}, {1, 1, 1}, false, 0.0, {{0, {0.0, 5.09, 0.0}, {0.02, 0.0, 0.0}, {0.0, 0.0, 1.0}}}},
        {130.0, 5.0, 5.06, 1.0, {0.05}, {1, 1, 1}, false, 0.0, {{0, {0.0, 5.05, 0.0}, {0.0, 0.05, 0.0}, {0.0, 0.0, 1.0}}}},
        {105.0, 5.0, 5.09, 1.0, {0.26}, {1, 1, 0}},
        {140.0, 5.0, 5.09, 1.0, {}, {1, 0, 0}, true, 0.0, {{2, {0.0, 5.07, 0.0}, {0.5, 0.0, 0.0}, {0.0, 0.0, 1.0}}}},
        {150.0, 5.0, 5.09, 1.0, {}, {1, 1, 1}, true, 0.0, {{1, {0.15, 5.025, 0.0}, {0.0, 0.025, 0.0}, {0.0, 0.0, 1.0}}}},
        {160.0, 5.0, 5.09, 0.1, {0.05}, {1, 0, 0}, true, 0.0, {{0, {3.9, 4.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 0.0, 1.0}}}},
        {170.0, 5.0, 5.09, 1.0, {0.05, 0.40}, {1, 0, 0}, true, 0.0, {{3, {0.0, 5.05, 0.0}, {0.02, 0.0, 0.0}, {0.0, 0.0, 1.0}}}},
        {180.0, 5.0, 5.09, 1.0, {}, {1, 1, 1}, true, 0.2},
        {115.0, 5.0, 5.0918, 1.0, {0.05, 0.30}, {1, 0, 0}},
    };
    CHECK(places.size() == PLACES);
    std::vector<Shape> shapes(4);
    shapes[2].flags = D3D12_RAYTRACING_GEOMETRY_FLAG_NONE;
    shapes[3].mask = 0x10;
    std::vector<std::vector<Quad>> quads(PLACES);
    std::vector<std::array<float, 4>> ground_positions(size_t{SIDE} * ACROSS_ALL, {0.f, 0.f, 0.f, 0.f});
    std::array<std::array<float, 4>, 128> torches = {};
    std::array<std::array<float, 4>, 128> torch_colours = {};
    for (uint32_t place = 0; place < PLACES; ++place) {
      const auto& [x, traced, drawn, half, walls, lit, ground, slope, more] = places[place];
      quads[place].push_back({0, {0.0, traced, 0.0}, {half, slope * half, 0.0}, {0.0, 1.5 * slope, 1.0}});
      for (const double wall : walls) {
        if (wall != 0.0) quads[place].push_back({0, {wall, traced + 0.03, 0.0}, {0.0, 0.03, 0.0}, {0.0, 0.0, 1.0}});
      }
      quads[place].insert(quads[place].end(), more.begin(), more.end());
      for (const Quad& one : quads[place]) quad(&shapes[one.shape].triangles, {x + one.centre.x, one.centre.y, one.centre.z}, one.u, one.v);
      for (uint32_t y = 0; y < SIDE; ++y) {
        for (uint32_t column = 1; column + 1 < BLOCK; ++column) {
          const double off = 0.0005 * (column - (BLOCK - 1) * 0.5);
          const double height = drawn + slope * (off + 1.5 * 0.01 * y);
          ground_positions[size_t{y} * ACROSS_ALL + place * BLOCK + column] = {static_cast<float>(x + off), static_cast<float>(height), 0.01f * y,
                                                                               static_cast<float>(std::hypot(x + off, height - CAMERA, 0.01 * y))};
        }
      }
      torches[place] = {static_cast<float>(x + 3.0 * toward_sun.x), static_cast<float>(drawn + 3.0 * toward_sun.y), 0.075f, 3.4f};
      torch_colours[place] = {1.f, 1.f, 1.f, 0.f};
    }
    // The share of the ambient's rays (cosine-weighted, 1 m, over the ground's normal) no quad of the place blocks, from `start`
    // (the place's x its 0); grass's swaying blades are not the ambient's.
    const auto open_share = [&](const Place& place, const std::vector<Quad>& blockers, const Vec3& start) {
      constexpr uint32_t STEPS = 200;
      const Vec3 up = Normalize({-place.slope, 1.0, -1.5 * place.slope});
      const Vec3 right = Normalize(Cross(up, {0.0, 0.0, 1.0}));
      const Vec3 along = Cross(right, up);
      size_t open = 0;
      for (uint32_t step = 0; step < STEPS * STEPS; ++step) {
        const double radius = std::sqrt((step / STEPS + 0.5) / STEPS);
        const double turn = 2.0 * PI * (step % STEPS + 0.5) / STEPS;
        const double a = radius * std::cos(turn);
        const double b = radius * std::sin(turn);
        const double c = std::sqrt(1.0 - radius * radius);
        const Vec3 way = {a * right.x + b * along.x + c * up.x, a * right.y + b * along.y + c * up.y, a * right.z + b * along.z + c * up.z};
        const bool blocked = std::any_of(blockers.begin() + 1, blockers.end(), [&](const Quad& one) {
          if (one.shape == 3) return false;
          const Vec3 normal = Cross(one.u, one.v);
          const Vec3 to = {one.centre.x - start.x, one.centre.y - start.y, one.centre.z - start.z};
          const double distance = Dot(to, normal) / Dot(way, normal);
          if (!(distance > 0.0 && distance < 1.0)) return false;
          const Vec3 met = {way.x * distance - to.x, way.y * distance - to.y, way.z * distance - to.z};
          return std::abs(Dot(met, one.u)) <= Dot(one.u, one.u) && std::abs(Dot(met, one.v)) <= Dot(one.v, one.v);
        });
        open += blocked ? 0 : 1;
      }
      return static_cast<double>(open) / (STEPS * STEPS);
    };
    // From the map's origin, and from the camera's place as Attila's pixels, lights and TLAS stand (b3's eye).
    std::array<Scene, 2> ground_scenes = {build_shapes(shapes)};
    for (Shape& shape : shapes) {
      for (auto& corner : shape.triangles) corner[1] -= static_cast<float>(CAMERA);
    }
    ground_scenes[1] = build_shapes(shapes);
    std::vector<std::array<uint32_t, 4>> ground_records;
    uint32_t first_triangle = 0;
    for (const Shape& shape : shapes) {
      ground_records.push_back({0u, first_triangle, (shape.flags == D3D12_RAYTRACING_GEOMETRY_FLAG_NONE) ? 1u << 16 : 0u, 0u});  // RECORD_MASKED: solid, no mask is bound
      first_triangle += static_cast<uint32_t>(shape.triangles.size() / 3);
    }
    ComPtr<ID3D12Resource> ground_records_buffer = upload(ground_records.data(), ground_records.size() * sizeof(ground_records[0]));
    ComPtr<ID3D12Resource> ground_texture = texture(ACROSS_ALL, SIDE, DXGI_FORMAT_R32G32B32A32_FLOAT);
    ComPtr<ID3D12Resource> low_sun_texture = texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
    ComPtr<ID3D12Resource> lit_texture = texture(ACROSS_ALL, SIDE, DXGI_FORMAT_R8_UNORM);
    ComPtr<ID3D12Resource> open_texture = texture(ACROSS_ALL, SIDE, DXGI_FORMAT_R8_UNORM);
    ComPtr<ID3D12Resource> torch_texture = texture(ACROSS_ALL, SIDE, DXGI_FORMAT_R32_UINT);
    const std::array<const wchar_t*, 5> controls = {nullptr, L"MUTANT_GROUND_START_RAISED", L"MUTANT_GROUND_START_ALL", L"MUTANT_GROUND_START_HALF_GAP",
                                                    L"MUTANT_GROUND_START_EYE_HEIGHT"};
    for (uint32_t run = 0; run < 4 * controls.size(); ++run) {
      const wchar_t* control = controls[run / 2 % controls.size()];
      const uint32_t camera_way = run % 2;
      const bool from_eye = run >= 2 * controls.size();
      if (control != nullptr && !(from_eye && camera_way == 1)) continue;  // a fault is planted in one of the four
      const float eye_height = from_eye ? static_cast<float>(CAMERA) : 0.f;
      if (from_eye && run % (2 * controls.size()) == 0) {
        for (auto& position : ground_positions) position[1] -= (position[3] > 0.f) ? eye_height : 0.f;
        for (uint32_t place = 0; place < PLACES; ++place) torches[place][1] -= eye_height;
      }
      fill(ground_texture.Get(), ground_positions.data(), 16);
      CHECK(execute());
      const Scene& ground_scene = ground_scenes[from_eye ? 1 : 0];
      std::vector<std::wstring> defines = {L"GROUND_START_TRACED"};
      if (control != nullptr) defines.push_back(control);
      if (camera_way == 0) defines.push_back(L"CONTROL_GROUND_START_BELOW");
      Pass trace;
      Pass lights;
      CHECK(make_pass(L"rt_trace.cs_6_5.hlsl", defines, &trace));
      if (control == nullptr) CHECK(make_pass(L"rt_lights.cs_6_5.hlsl", defines, &lights));
      std::map<std::string, ID3D12Resource*> bound = {{"scene", ground_scene.tlas.Get()},
                                                      {"positions", ground_texture.Get()},
                                                      {"sun", low_sun_texture.Get()},
                                                      {"records", ground_records_buffer.Get()}};
      if (control != controls[2]) bound["position_pool"] = ground_scene.vertices.Get();  // that one asks no ray, so reads no corner
      std::map<std::string, ID3D12Resource*> torch_bound = bound;
      bound["visibility"] = lit_texture.Get();
      bound["ambient"] = open_texture.Get();
      torch_bound["light_mask"] = torch_texture.Get();
      bind_pass(&trace, bound);
      if (control == nullptr) bind_pass(&lights, torch_bound);
      // A quarter pixel of 1 mm, the near plane at 1 m (rt_camera.hlsli PixelRayStart).
      constexpr float ACROSS = 0.25f * 2.f / (SIDE * 0.001f);
      constexpr std::array<std::array<float, 4>, 4> VIEW = {{{ACROSS, 0.f, 0.f, 0.f}, {0.f, 0.f, ACROSS, 0.f}, {0.f, 0.f, 0.f, 1.f}, {0.f, 1.e-6f, 0.f, 1.f}}};
      for (Pass* pass : {&trace, &lights}) {
        if (!pass->pipeline) continue;
        set_uint(pass, "Settings", "frame", 1);
        set_uint(pass, "Settings", "flags", (pass == &trace) ? SUN_SHADOWS | AMBIENT_OCCLUSION : LIGHT_STEADY);
        set_uint(pass, "Settings", "width", ACROSS_ALL);
        set_uint(pass, "Settings", "height", SIDE);
        set_uint(pass, "Settings", "shadow_rays", 1);
        set_constant(pass, "Paths", "view_projection", VIEW.data(), sizeof(VIEW));
        const std::array<float, 4> eye = {0.f, eye_height, 0.f, from_eye ? 1.f : 0.f};
        set_constant(pass, "Paths", "eye", eye.data(), sizeof(eye));
      }
      set_uint(&trace, "Settings", "ambient_rays", RAYS);
      set_float(&trace, "Settings", "ambient_range", 1.f);
      if (control == nullptr) {
        set_constant(&lights, "Lights", "lights", torches.data(), sizeof(torches));
        set_constant(&lights, "Lights", "light_colours", torch_colours.data(), sizeof(torch_colours));
        set_uint(&lights, "Lights", "light_count", PLACES);
      }
      const auto texel_of = [&](uint32_t place, uint32_t column, uint32_t y) { return size_t{y} * ACROSS_ALL + place * BLOCK + column; };
      std::array<size_t, 4> wrong = {};  // the sun's with one ray, with two, the torches', the ambient's places
      for (uint32_t marked = 0; marked < 2; ++marked) {
        std::vector<std::array<float, 4>> low_sun(16, {0.f, 0.f, 0.f, 0.f});
        low_sun[0] = {static_cast<float>(toward_sun.x), static_cast<float>(toward_sun.y), 0.f, 1.f};
        low_sun[1] = {0.f, static_cast<float>(CAMERA) - eye_height, 0.f, 1.f + marked};
        fill(low_sun_texture.Get(), low_sun.data(), 16);
        CHECK(execute());
        for (uint32_t asked = 0; asked < ((control == nullptr) ? 3u : 1u); ++asked) {
          if (asked < 2) set_uint(&trace, "Settings", "shadow_rays", asked + 1);
          CHECK(dispatch((asked < 2) ? &trace : &lights, ACROSS_ALL, SIDE));
          const std::vector<uint8_t> texels = read((asked < 2) ? lit_texture.Get() : torch_texture.Get(), (asked < 2) ? 1 : 4);
          const std::vector<uint8_t> open = read(open_texture.Get(), 1);
          for (uint32_t place = 0; place < PLACES; ++place) {
            // Drawn where it is traced, a torch's ray starts SurfaceOffset over it (5 cm at 46 m), so over those walls.
            if (asked == 2 && places[place].traced == places[place].drawn) continue;
            const bool want = places[place].lit[marked * (1 + camera_way)] != 0;
            size_t off = 0;
            double share = 0.0;
            for (uint32_t y = 0; y < SIDE; ++y) {
              for (uint32_t column = 1; column + 1 < BLOCK; ++column) {
                const size_t at = texel_of(place, column, y);
                uint32_t word = 0;
                if (asked == 2) std::memcpy(&word, texels.data() + at * 4, 4);
                off += ((asked < 2) ? texels[at] == (want ? 255 : 0) : ((word >> place) & 1u) == (want ? 1u : 0u)) ? 0 : 1;
                share += open[at] / 255.0 / (SIDE * (BLOCK - 2));
              }
            }
            wrong[asked] += off;
            if (control == nullptr && off != 0) {
              std::printf("  12 %s, place %u, marked %u: %zu of %u texels not %s\n", (asked == 0) ? "the sun" : ((asked == 1) ? "the sun, two rays" : "a torch"), place,
                          marked, off, SIDE * (BLOCK - 2), want ? "lit" : "dark");
            }
            if (control != nullptr || asked != 0 || marked == 0 || !places[place].ground) continue;
            // NVIDIA's start: on along the camera's ray to the ground's plane, but where that ground ends or a wall stands before it.
            const Place& shown = places[place];
            const double fall = (CAMERA - shown.drawn) / shown.x;
            const double shift = (camera_way != 0 && place != 10 && place != 11) ? (shown.drawn - shown.traced) / (fall + shown.slope) : 0.0;
            const double exact = open_share(shown, quads[place], {shift, shown.traced + shown.slope * shift + 1e-6, 0.0});
            const bool near_enough = std::abs(share - exact) <= 0.03;
            wrong[3] += near_enough ? 0 : 1;
            std::printf("  12 the ambient, place %u: open %.4f (the quads' %.4f)%s\n", place, share, exact, near_enough ? "" : " WRONG");
          }
        }
      }
      const bool holds = (control == nullptr) ? wrong == std::array<size_t, 4>{} : wrong[0] != 0;
      std::printf("%s 12 rays of ground drawn off the traced one, %s%s%ls%ls: %zu of %u texels wrong with the sun's one ray, %zu with two, %zu with a torch; %zu places' ambient\n",
                  holds ? "PASS" : "FAIL", camera_way != 0 ? "NVIDIA's" : "straight below", from_eye ? ", places from the eye" : "", control != nullptr ? L", CONTROL " : L"",
                  control != nullptr ? control : L"", wrong[0], PLACES * SIDE * (BLOCK - 2) * 2, wrong[1], wrong[2], wrong[3]);
      if (!holds) ++failures;
    }
  }

  // 13. The corners' root descriptor beside the scene's, in the text.
  if (asked_for({13})) {
    std::ifstream file(repository + "\\src\\games\\twattila\\dlaa_helper\\rt_d3d12.hpp");
    const std::string source((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const std::string corners = "SetComputeRootShaderResourceView(ROOT_POSITIONS, position_pool_->GetGPUVirtualAddress());";
    const auto bound = [&](const std::string& text) {
      size_t lists = 0;
      for (const char* scene : {"(ROOT_SCENE, scene_address);", "(ROOT_SCENE, SceneTop()->GetGPUVirtualAddress());",
                                "(ROOT_SCENE, scene);"}) {
        size_t at = text.find(scene);
        bool everywhere = at != std::string::npos;
        for (; at != std::string::npos; at = text.find(scene, at + 1)) everywhere = everywhere && text.find(corners, at) < at + 500;
        if (everywhere) ++lists;
      }
      return lists;
    };
    std::string without = source;
    const size_t trace = without.find("(ROOT_SCENE, scene_address);");
    const size_t binding = without.find(corners, trace);
    if (trace != std::string::npos && binding != std::string::npos) without.erase(binding, corners.size());
    const bool holds = bound(source) == 3 && bound(without) == 2;
    std::printf("%s 13 the traced corners bound beside the scene: %zu of 3 lists; CONTROL without the trace's: %zu\n", holds ? "PASS" : "FAIL", bound(source), bound(without));
    if (!holds) ++failures;
    // One lookup of a triangle's corners (rt_scene.hlsli TriangleCorners): the pool holds still meshes' alone. The drop's meshes are those.
    // Behind the corners the pool says where a moving record's vertices are (rt_corner_places.h): ScenePlace and its two short forms read that, and the
    // reader of a hit's words, whose values of what moves lie by the vertex. CONTROL: that read made one of a corner.
    const auto readers = [&](const std::string& from, const std::string& to) {
      std::array<std::string, 2> names;  // of a corner; of a record's place
      for (const auto& entry : std::filesystem::directory_iterator(repository + "\\src\\games\\twattila\\dlaa_helper")) {
        if (!entry.path().extension().string().starts_with(".hlsl")) continue;
        std::ifstream shader(entry.path());
        std::string text((std::istreambuf_iterator<char>(shader)), std::istreambuf_iterator<char>());
        if (const size_t planted = text.find(from); planted != std::string::npos) text.replace(planted, from.size(), to);
        std::array<size_t, 2> loads = {};
        for (size_t at = text.find("position_pool.Load"); at != std::string::npos; at = text.find("position_pool.Load", at + 1)) {
          ++loads[std::string_view(text).substr(text.find('(', at)).starts_with("(CORNER_PLACES_OFFSET + ") ? 1 : 0];
        }
        for (size_t kind = 0; kind < loads.size(); ++kind) {
          if (loads[kind] != 0) names[kind] += entry.path().filename().string() + " " + std::to_string(loads[kind]) + ", ";
        }
      }
      return names;
    };
    const std::string material_read = "position_pool.Load(CORNER_PLACES_OFFSET + record * 8u)";
    const std::array<std::string, 2> shipped = readers(material_read, material_read);
    const std::array<std::string, 2> faulty = readers(material_read, "position_pool.Load(records[record].y * 36u)");
    const std::string corner_readers = "rt_drop.cs_6_5.hlsl 1, rt_fire_inputs.hlsli 1, rt_scene.hlsli 3, ";  // the fires' meshes stand still as the drop's
    const bool one_lookup = shipped[0] == corner_readers && shipped[1] == "rt_hit_read.hlsl 1, rt_scene.hlsli 3, " && faulty[0] != corner_readers;
    std::printf("%s 13 the corners' readers: %sthe places' readers: %sCONTROL a corner read for a hit's material: %s\n", one_lookup ? "PASS" : "FAIL", shipped[0].c_str(),
                shipped[1].c_str(), faulty[0].c_str());
    if (!one_lookup) ++failures;
  }

  // 14. The mark and the starts, in the text; and the host's side of the occlusion round the normal (part 19 sets the bit itself).
  if (asked_for({14})) {
    struct Pin {
      const char* file;
      const char* text;
      size_t times;
    };
    constexpr auto pins = std::to_array<Pin>({{"addon.cpp", "host.ground_lifted = true;", 0},
                                           {"rt_core.hpp", "(host.ground_lifted ? POSITIONS_GROUND_LIFTED : 0u)}", 1},
                                           {"addon.cpp", "host.occlusion_round_normal = true;", 1},
                                           {"rt_core.hpp", "(internal::host.occlusion_round_normal ? dlaa_bridge::RT_REFLECTION_OCCLUSION_NORMAL : 0u)", 1},
                                           {"rt_core.hpp", "(internal::host.occlusion_round_normal ? 50.f : 10.f) * internal::RangeScale()", 1},
                                           {"rt_positions.cs_5_0.hlsl", "sun[uint2(1, 0)] = float4(camera.xyz, 1.f + (float)(size.w & POSITIONS_GROUND_LIFTED));", 1},
                                           {"rt_positions.cs_5_0.hlsl", "sun[uint2(1, 0)] = float4(0.f, 0.f, 0.f, 1.f + (float)(size.w & POSITIONS_GROUND_LIFTED));", 1},
                                           {"dlaa_helper\\rt_start_place.hlsli", "const float height = place.y + eye.y;", 1},
                                           {"dlaa_helper\\rt_start_place.hlsli", "onward.TraceRayInline(scene, RAY_FLAG_NONE, SOLID_THINGS & ~LEAVES & ~CARDS, ray);", 1},
                                           {"dlaa_helper\\rt_start_place.hlsli", "const uint below = query.CommittedInstanceID() + query.CommittedGeometryIndex();", 1},
                                           // Grass in Ray Tracing's word in both fills of b0: the trace request's, the Light Bounce's and reflections'.
                                           {"dlaa_helper\\rt_d3d12.hpp", "SettingsLast(shared", 2},
                                           {"dlaa_helper\\rt_start_place.hlsli", "query.CommittedInstanceID()", 1},  // and no more behind the second ray query
                                           {"dlaa_helper\\rt_start_place.hlsli", "SCENE_QUERY(RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES | RAY_FLAG_CULL_NON_OPAQUE) onward;", 1},
                                           {"dlaa_helper\\rt_start_place.hlsli", "ray.TMax = 2.f * dot(position.xyz - corners[0], normal) / max(dot(to_camera, normal), 1.e-4f);", 1},
                                           {"dlaa_helper\\rt_trace.cs_6_5.hlsl", "StartPast(RayOrigin(start_place, START_NORMAL,", 1},
                                           {"dlaa_helper\\rt_ao_half.hlsl", "StartPast(RayOrigin(start_place, normal,", 1},
                                           {"dlaa_helper\\rt_bounce.cs_6_5.hlsl", "BounceOrigin(start_place, normal,", 1},
                                           {"dlaa_helper\\rt_bounce.cs_6_5.hlsl", "+ (picture_words.xy + picture_jitter.zw / clip.w) / float2(width, height);", 1},
                                           {"dlaa_helper\\rt_d3d12.hpp", "offsetof(PathConstants, jitter_words), &kept_eyes_.jitter.words, sizeof(kept_eyes_.jitter.words));", 1},
                                           {"dlaa_helper\\rt_lights_pixel.hlsli", "StartPast(RayOrigin(start_place, normal, planar), start_place);", 1},
                                           {"dlaa_helper\\rt_di_surface.hlsli", "if (OnTracedGround(start_place)) start += normal * (length(start - position.xyz) * (1.f / 1024.f));", 1},
                                           {"dlaa_helper\\rt_di_surface.hlsli", "StartPast(RayOrigin(start_place, normal,", 1},
                                           {"dlaa_helper\\rt_neeat_first.hlsl", "StartPast(RayOrigin(start_place, normal,", 1},
                                           {"dlaa_helper\\rt_sun_pixel.hlsli", "PixelSunStart(StartPlace(float4(position.xyz + spot, position.w)), depth_normal, toward)", 1},
                                           {"dlaa_helper\\rt_path.hlsli", "if (all(face.normal == 0.f)) origin = BounceOrigin(start_place, leaving, PlanarOf(position, leaving, neighbours),", 1},
                                           {"dlaa_helper\\rt_path.hlsli", "BounceOrigin(start_place, normal, planar, view_projection[1], view_projection[3]), start_place);", 1},
                                           {"dlaa_helper\\rt_path.hlsli", ": BounceOrigin(start_place, leaving, PlanarOf(position, leaving, neighbours),", 1},
                                           {"dlaa_helper\\rt_cache_fill.cs_6_5.hlsl", "StartPlace(position);", 1},
                                           {"dlaa_helper\\rt_rtxdi_pt_bridge.hlsli", "surface.position = start_place.xyz;", 1},
                                           {"dlaa_helper\\rt_d3d12.hpp", "if (own_sky_[0] && unused(HISTORY_SKY) && WaitFor(own_value_)) release(", 1},
                                           {"dlaa_helper\\rt_d3d12.hpp", "if (!WaitFor(own_value_)) {\n          own_sky_ = {};", 1}});
    size_t held = 0;
    size_t caught = 0;
    for (const auto& [file, text, times] : pins) {
      std::ifstream stream(repository + "\\src\\games\\twattila\\" + file);
      std::string source((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
      const auto count = [&]() {
        size_t found = 0;
        for (size_t at = source.find(text); at != std::string::npos; at = source.find(text, at + 1)) ++found;
        return found;
      };
      const bool holds = count() == times;
      held += holds ? 1 : 0;
      if (!holds) std::printf("  14 %s: %zu of %zu \"%s\"\n", file, count(), times, text);
      if (const size_t at = source.find(text); at != std::string::npos) {
        source.erase(at, 1);
      } else {
        source += text;
      }
      caught += (count() != times) ? 1 : 0;
    }
    const bool holds = held == pins.size() && caught == pins.size();
    std::printf("%s 14 the mark and the starts in the text: %zu of %zu; CONTROL each without its own: %zu caught\n", holds ? "PASS" : "FAIL", held, pins.size(), caught);
    if (!holds) ++failures;
  }

  // 15 and 16. The learned lighting, and a hit's own pixel.
  if (asked_for({15, 16})) {
    using Texels = std::vector<std::array<float, 4>>;
    // The camera 10 m over the ground, looking straight down, a pixel 5 mm: clip = (x, z, -, height) (rt_camera.hlsli ClipOf).
    constexpr float PIXEL = 0.005f;
    constexpr std::array<float, 2> MOVED = {0.3f, -0.4f};  // the picture past the matrix, pixels right and down
    const float across = 2.f * CAMERA_HEIGHT / (WIDTH * PIXEL);
    const float along = 2.f * CAMERA_HEIGHT / (HEIGHT * PIXEL);
    const std::array<std::array<float, 4>, 4> down = {{{across, 0.f, 0.f, 0.f}, {0.f, 0.f, along, 0.f}, {0.f, 0.f, 0.f, 1.f}, {0.f, -1.f, 0.f, CAMERA_HEIGHT}}};
    Texels places(size_t{WIDTH} * HEIGHT);
    for (uint32_t y = 0; y < HEIGHT; ++y) {
      for (uint32_t x = 0; x < WIDTH; ++x) {
        const float at_x = (x + 0.5f - MOVED[0] - 0.5f * WIDTH) * PIXEL;
        const float at_z = (0.5f * HEIGHT - (y + 0.5f - MOVED[1])) * PIXEL;
        places[size_t{y} * WIDTH + x] = {at_x, 0.f, at_z, std::sqrt(at_x * at_x + at_z * at_z + CAMERA_HEIGHT * CAMERA_HEIGHT)};
      }
    }
    const ComPtr<ID3D12Resource> positions = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    fill(positions.Get(), places.data(), 16);
    CHECK(execute());

    constexpr std::array<std::array<float, 4>, 2> BASES = {{{0.2f, 0.4f, 0.1f, 1.f}, {0.6f, 0.2f, 0.3f, 1.f}}};
    constexpr std::array<float, 3> SUN = {50.f, 29.6f, 17.2f};
    constexpr std::array<float, 3> SHADE = {3.f, 4.f, 6.f};
    const Vec3 toward_sun = Normalize({0.3, 1.0, 0.2});
    Texels bases(places.size());
    Texels lights(places.size());
    std::vector<float> visibilities(places.size());
    for (size_t index = 0; index < places.size(); ++index) {
      const size_t x = index % WIDTH;
      bases[index] = BASES[((x / 64) + (index / WIDTH / 64)) & 1];
      visibilities[index] = (x < WIDTH / 2) ? 1.f : 0.f;
      for (size_t channel = 0; channel < 3; ++channel) {
        lights[index][channel] = bases[index][channel] * (SHADE[channel] + SUN[channel] * visibilities[index] * static_cast<float>(toward_sun.y));
      }
    }
    const Texels up(places.size(), {0.f, 1.f, 0.f, 0.f});
    const ComPtr<ID3D12Resource> base_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    const ComPtr<ID3D12Resource> light_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    const ComPtr<ID3D12Resource> normal_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    const ComPtr<ID3D12Resource> visibility_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT);
    const ComPtr<ID3D12Resource> sun_texture = texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
    fill(base_texture.Get(), bases.data(), 16);
    fill(light_texture.Get(), lights.data(), 16);
    fill(normal_texture.Get(), up.data(), 16);
    fill(visibility_texture.Get(), visibilities.data(), 4);
    CHECK(execute());
    std::vector<std::array<float, 3>> ground;
    quad(&ground, {0.0, 0.0, 0.0}, {40.0, 0.0, 0.0}, {0.0, 0.0, 40.0});
    const Scene ground_scene = build_scene(ground);
    Pass cache_fill;
    Pass cache_resolve;
    CHECK(make_pass(L"rt_cache_fill.cs_6_5.hlsl", {}, &cache_fill));
    CHECK(make_pass(L"rt_cache_resolve.cs_6_5.hlsl", {}, &cache_resolve));
    Pass bases_fill;
    Pass bases_no_fit;
    Pass resolve_by_light;
    Pass resolve_old_light;
    CHECK(make_pass(L"rt_cache_fill.cs_6_5.hlsl", {L"CACHE_BASES_ONLY"}, &bases_fill));
    CHECK(make_pass(L"rt_cache_fill.cs_6_5.hlsl", {L"CACHE_BASES_ONLY", L"MUTANT_BASES_NO_FIT"}, &bases_no_fit));
    CHECK(make_pass(L"rt_cache_resolve.cs_6_5.hlsl", {L"MUTANT_BASE_BY_LIGHT"}, &resolve_by_light));
    CHECK(make_pass(L"rt_cache_resolve.cs_6_5.hlsl", {L"MUTANT_OLD_LIGHT_STAYS"}, &resolve_old_light));
    constexpr uint32_t PATH_GUIDES = 64u;
    constexpr uint32_t PATH_SUN_TRACED = 128u;
    constexpr uint32_t PATH_LIGHT = 256u;
    constexpr uint32_t PATH_KEEP_LIGHT = 524288u;
    constexpr uint32_t PATH_SUN_LIGHT = 2097152u;
    constexpr uint32_t ENTRIES = 1u << 20;  // rt_path.hlsli CACHE_ENTRIES
    constexpr std::array<float, 3> GIVEN = {48.f, 31.f, 16.5f};  // the game's sun light: not the one the picture holds, to tell them apart
    struct Case {
      const char* name;
      bool given;
      bool ambient_paths;
    };
    for (const Case& mode : {Case{"without the game's sun light", false, false}, Case{"with it, Path-Traced Ambient off", true, false},
                             Case{"with it, the unified mode's first frame", true, true}}) {
      Texels sun(16, {0.f, 0.f, 0.f, 0.f});
      sun[0] = {static_cast<float>(toward_sun.x), static_cast<float>(toward_sun.y), static_cast<float>(toward_sun.z), 1.f};
      sun[1] = {0.f, CAMERA_HEIGHT, 0.f, 1.f};
      if (mode.given) sun[2] = {GIVEN[0], GIVEN[1], GIVEN[2], 1.f};
      fill(sun_texture.Get(), sun.data(), 16);
      CHECK(execute());
      // The cache's and the learned lighting's buffers, empty, and one frame's fill and resolve into them.
      struct Cells {
        ComPtr<ID3D12Resource> keys, radiance, sums, albedo, owners, fit, kept;
      };
      const auto empty_cells = [&] {
        const auto zeros = [&](uint64_t size) { return buffer(size, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS); };
        return Cells{.keys = zeros(ENTRIES * 4ull), .radiance = zeros(ENTRIES * 16ull), .sums = zeros(ENTRIES * 16ull), .albedo = zeros(ENTRIES * 8ull),
                     .owners = zeros((ENTRIES * 4ull) + CACHE_ROOM_BYTES), .fit = zeros(12 * 4), .kept = zeros(5 * 16)};
      };
      const auto run_frame = [&](Pass* fill_pass, Pass* resolve_pass, const Cells& cells, uint32_t frame) {
        std::map<std::string, ID3D12Resource*> fill_bound = {{"scene", ground_scene.tlas.Get()}, {"positions", positions.Get()}, {"sun", sun_texture.Get()}, {"light", light_texture.Get()},
                                                             {"guide_normals", normal_texture.Get()}, {"guide_albedo", base_texture.Get()}, {"traced_visibility", visibility_texture.Get()},
                                                             {"cache_keys", cells.keys.Get()}, {"cache_sums", cells.sums.Get()}, {"cache_owners", cells.owners.Get()}, {"light_fit", cells.fit.Get()}};
        if (fill_pass != &cache_fill) {
          // The bases' build has no scene and no sums; its fault without the fit reads less still.
          std::erase_if(fill_bound, [&](const auto& entry) {
            D3D12_SHADER_INPUT_BIND_DESC bind = {};
            return FAILED(fill_pass->reflection->GetResourceBindingDescByName(entry.first.c_str(), &bind));
          });
        }
        bind_pass(fill_pass, fill_bound);
        bind_pass(resolve_pass, {{"sun", sun_texture.Get()}, {"guide_albedo", base_texture.Get()}, {"cache_keys", cells.keys.Get()}, {"cache_radiance", cells.radiance.Get()},
                                 {"cache_sums", cells.sums.Get()}, {"cache_albedo", cells.albedo.Get()}, {"cache_owners", cells.owners.Get()}, {"light_fit", cells.fit.Get()},
                                 {"light_kept", cells.kept.Get()}});
        for (Pass* pass : {fill_pass, resolve_pass}) {
          set_uint(pass, "Settings", "width", WIDTH);
          set_uint(pass, "Settings", "height", HEIGHT);
          set_uint(pass, "Settings", "frame", frame);
          set_uint(pass, "Paths", "bounce_width", WIDTH);
          set_uint(pass, "Paths", "bounce_height", HEIGHT);
          set_uint(pass, "Paths", "bounce_scale", 1);
          set_uint(pass, "Paths", "path_flags", PATH_LIGHT | PATH_GUIDES | PATH_SUN_TRACED | (mode.ambient_paths ? (PATH_KEEP_LIGHT | PATH_SUN_LIGHT) : 0u));
          set_constant(pass, "Paths", "view_projection", down.data(), sizeof(down));
        }
        return dispatch(fill_pass, WIDTH / 2, HEIGHT / 2) && dispatch(resolve_pass, ENTRIES / 8, 1);  // 64 entries a group
      };
      const auto read_buffer = [&](ID3D12Resource* source, auto* values) {
        const uint64_t bytes = values->size() * sizeof((*values)[0]);
        const ComPtr<ID3D12Resource> readback = buffer(bytes, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
        list->CopyBufferRegion(readback.Get(), 0, source, 0, bytes);
        void* mapped = nullptr;
        if (!execute() || FAILED(readback->Map(0, nullptr, &mapped))) return false;
        std::memcpy(values->data(), mapped, bytes);
        readback->Unmap(0, nullptr);
        return true;
      };
      const Cells whole = empty_cells();
      CHECK(run_frame(&cache_fill, &cache_resolve, whole, 1));
      std::array<std::array<float, 4>, 5> learned = {};
      CHECK(read_buffer(whole.kept.Get(), &learned));
      double sun_off = 0.0;
      double shade_off = 0.0;
      double mean_off = 0.0;
      for (size_t channel = 0; channel < 3; ++channel) {
        const double wanted = mode.given ? GIVEN[channel] : SUN[channel];
        sun_off = std::max(sun_off, std::abs(learned[1][channel] / wanted - 1.0));
        shade_off = std::max(shade_off, std::abs(learned[0][channel] / SHADE[channel] - 1.0));
        mean_off = std::max(mean_off, std::abs(learned[3][channel] / (0.5 * (BASES[0][channel] + BASES[1][channel])) - 1.0));
      }
      // The unified mode learns no shade; under the game's sun light the sun is its texel to the bit.
      const bool holds = (mode.given ? sun_off == 0.0 : sun_off <= 0.01) && (mode.ambient_paths || shade_off <= 0.01) && learned[3][3] == 1.f && mean_off <= 0.01;
      std::printf("%s 15 the learned lighting %s: sun %.2f %.2f %.2f (%.2f%% off), shade %.2f %.2f %.2f, mean base colour %.3f %.3f %.3f (%.2f%% off)\n",
                  holds ? "PASS" : "FAIL", mode.name, learned[1][0], learned[1][1], learned[1][2], sun_off * 100.0, learned[0][0], learned[0][1], learned[0][2],
                  learned[3][0], learned[3][1], learned[3][2], mean_off * 100.0);
      if (!holds) ++failures;

      // 15b. The fill without the cells' light (CACHE_BASES_ONLY) beside the whole one. Cells by their key: a slot is whoever came first's.
      struct Cell {
        std::array<float, 4> radiance = {};
        std::array<uint32_t, 2> albedo = {};
        bool operator==(const Cell&) const = default;
      };
      const auto cells_of = [&](const Cells& cells, std::map<uint32_t, Cell>* found) {
        std::vector<uint32_t> keys(ENTRIES);
        std::vector<std::array<float, 4>> radiance(ENTRIES);
        std::vector<std::array<uint32_t, 2>> albedo(ENTRIES);
        if (!read_buffer(cells.keys.Get(), &keys) || !read_buffer(cells.radiance.Get(), &radiance) || !read_buffer(cells.albedo.Get(), &albedo)) return false;
        for (size_t entry = 0; entry < ENTRIES; ++entry) {
          if (keys[entry] != 0) (*found)[keys[entry]] = {.radiance = radiance[entry], .albedo = albedo[entry]};
        }
        return true;
      };
      // How many of `wanted`'s cells `got` holds otherwise, or not at all.
      const auto light_off = [](const std::map<uint32_t, Cell>& wanted, const std::map<uint32_t, Cell>& got) {
        return std::ranges::count_if(wanted, [&](const auto& entry) {
          const auto found = got.find(entry.first);
          return found == got.end() || found->second.radiance != entry.second.radiance;
        });
      };
      std::map<uint32_t, Cell> whole_cells;
      std::map<uint32_t, Cell> fresh_five;
      std::map<uint32_t, Cell> fresh_six;
      CHECK(cells_of(whole, &whole_cells));
      // Frames 5 and 6 add the same quarter of the texels as 1 and 2.
      for (const auto& [number, fresh] : {std::pair{5u, &fresh_five}, std::pair{6u, &fresh_six}}) {
        const Cells cells = empty_cells();
        CHECK(run_frame(&cache_fill, &cache_resolve, cells, number));
        CHECK(cells_of(cells, fresh));
      }
      struct Arm {
        const char* name;
        Pass* fill;
        Pass* resolve;
        bool must_fail;
      };
      for (const Arm& arm : {Arm{"", &bases_fill, &cache_resolve, false}, Arm{" CONTROL MUTANT_BASE_BY_LIGHT", &bases_fill, &resolve_by_light, true},
                             Arm{" CONTROL MUTANT_BASES_NO_FIT", &bases_no_fit, &cache_resolve, true},
                             Arm{" CONTROL MUTANT_OLD_LIGHT_STAYS", &bases_fill, &resolve_old_light, true}}) {
        if (arm.must_fail && mode.given) continue;  // each fault once, without the game's sun light
        // From nothing: the same cells, base colours and learned lighting, no light; the whole fill on top starts as from nothing.
        const Cells cells = empty_cells();
        std::map<uint32_t, Cell> bases_cells;
        std::map<uint32_t, Cell> after;
        std::array<std::array<float, 4>, 5> bases_learned = {};
        CHECK(run_frame(arm.fill, arm.resolve, cells, 1));
        CHECK(cells_of(cells, &bases_cells));
        CHECK(read_buffer(cells.kept.Get(), &bases_learned));
        CHECK(run_frame(&cache_fill, arm.resolve, cells, 5));
        CHECK(cells_of(cells, &after));
        const auto colour_off = std::ranges::count_if(whole_cells, [&](const auto& entry) {
          const auto found = bases_cells.find(entry.first);
          return found == bases_cells.end() || found->second.albedo != entry.second.albedo;
        });
        const auto lit = std::ranges::count_if(bases_cells, [](const auto& entry) { return entry.second.radiance != std::array<float, 4>{}; });
        const bool same_learned = std::memcmp(learned.data(), bases_learned.data(), sizeof(learned)) == 0;
        const auto after_off = light_off(fresh_five, after);
        // After a whole fill: the light of the cells seen without one goes, and the next whole fill's is that frame's alone.
        const Cells turned = empty_cells();
        std::map<uint32_t, Cell> turned_cells;
        std::map<uint32_t, Cell> turned_after;
        CHECK(run_frame(&cache_fill, arm.resolve, turned, 1));
        CHECK(run_frame(arm.fill, arm.resolve, turned, 2));
        CHECK(cells_of(turned, &turned_cells));
        CHECK(run_frame(&cache_fill, arm.resolve, turned, 6));
        CHECK(cells_of(turned, &turned_after));
        const auto old_light = std::ranges::count_if(fresh_six, [&](const auto& entry) {
          const auto found = turned_cells.find(entry.first);
          return found == turned_cells.end() || found->second.radiance != std::array<float, 4>{};
        });
        const auto turned_off = light_off(fresh_six, turned_after);
        const bool same = !whole_cells.empty() && bases_cells.size() == whole_cells.size() && colour_off == 0 && lit == 0 && same_learned && after_off == 0 && old_light == 0 && turned_off == 0;
        const bool right = same != arm.must_fail;
        std::printf("%s 15b the bases alone %s%s: %zu cells (%zu), %lld other base colours, %lld with light, the learned lighting %s, %lld off after; %lld of %zu keep old light, %lld off after\n",
                    right ? "PASS" : "FAIL", mode.name, arm.name, bases_cells.size(), whole_cells.size(), static_cast<long long>(colour_off), static_cast<long long>(lit),
                    same_learned ? "the same bits" : "DIFFERS", static_cast<long long>(after_off), static_cast<long long>(old_light), fresh_six.size(), static_cast<long long>(turned_off));
        if (!right) ++failures;
      }
    }

    Pass seen;
    CHECK(make_pass(L"..\\..\\..\\..\\test\\tw_rt_open_sky\\seen_pixel.cs_6_5.hlsl", {}, &seen));
    const ComPtr<ID3D12Resource> found_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT);
    for (const bool told : {true, false}) {
      bind_pass(&seen, {{"positions", positions.Get()}, {"found", found_texture.Get()}});
      set_uint(&seen, "Settings", "width", WIDTH);
      set_uint(&seen, "Settings", "height", HEIGHT);
      set_constant(&seen, "Paths", "view_projection", down.data(), sizeof(down));
      const std::array<float, 4> words = {told ? MOVED[0] : 0.f, told ? MOVED[1] : 0.f, 0.f, 0.f};
      set_constant(&seen, "Paths", "jitter_words", words.data(), sizeof(words));
      CHECK(dispatch(&seen, WIDTH, HEIGHT));
      const std::vector<uint8_t> texels = read(found_texture.Get(), 4);
      size_t own = 0;
      for (size_t index = 0; index < places.size(); ++index) {
        float value;
        std::memcpy(&value, texels.data() + index * 4, 4);
        own += (value == 1.f) ? 1 : 0;
      }
      const bool holds = told ? own == places.size() : own < places.size() / 2;
      std::printf("%s 16 a hit's own pixel%s: %zu of %zu places are found where the picture has them\n", holds ? "PASS" : "FAIL",
                  told ? "" : " CONTROL not told of the picture's move", own, places.size());
      if (!holds) ++failures;
    }
  }

  // 19. The occlusion where no ray draws the reflection.
  if (asked_for({19})) {
    constexpr uint32_t CELL = 64;
    constexpr uint32_t SPAN = CELL * 6;  // a column a roughness
    constexpr uint32_t FRAMES = 16;
    constexpr double REACH = 50.0;
    constexpr double SEEN_FROM = 10.0;  // the camera's distance
    constexpr double WALL_HEIGHT = 10.0;
    const std::array<float, 6> materials = {0.f, 0.25f, 0.5f, 0.75f, 0.85f, 1.f};
    struct Place {
      const char* name;
      bool upright;
      double height;  // over the ground (upright)
      double wall;    // metres to a wall (ground); 0: none
      bool endless;   // that wall
    };
    const std::array<Place, 6> occluded_places = {{{"armour, 1.5 m up", true, 1.5, 0.0, false},
                                                   {"a wall, 4 m up", true, 4.0, 0.0, false},
                                                   {"a wall, 15 m up", true, 15.0, 0.0, false},
                                                   {"ground, a 10 m wall 15 m away", false, 0.0, 15.0, false},
                                                   {"ground, a 10 m wall 60 m away", false, 0.0, 60.0, false},
                                                   {"the foot of an endless wall", false, 0.0, 0.05, true}}};
    // The open share: 1 - the disk's part whose directions meet the ground or the wall within `reach`.
    const auto open_within = [&](const Place& place, double reach) {
      if (place.upright) {
        const double edge = std::min(place.height / reach, 1.0);
        return 1.0 - ((std::acos(edge) - (edge * std::sqrt(1.0 - edge * edge))) / PI);
      }
      constexpr int STEPS = 200000;
      const double near_edge = std::min(place.wall / reach, 1.0);
      const double steep = place.endless ? 1.0e12 : (WALL_HEIGHT * WALL_HEIGHT / (place.wall * place.wall));
      double blocked = 0.0;
      for (int step = 0; step < STEPS; ++step) {
        const double x = near_edge + (1.0 - near_edge) * (step + 0.5) / STEPS;
        blocked += 2.0 * (std::sqrt(1.0 - x * x) - std::sqrt(std::max(0.0, 1.0 - x * x * (1.0 + steep))));
      }
      return 1.0 - (blocked * (1.0 - near_edge) / STEPS / PI);
    };
    constexpr uint32_t OCCLUSION_AND_GUIDES = 4u | 64u;  // PATH_SPECULAR_OCCLUSION, PATH_GUIDES
    constexpr uint32_t WITH_HISTORY = 8u | 32u;          // PATH_HISTORY_VALID, PATH_SPECULAR_HISTORY
    constexpr uint32_t ROUND_NORMAL = 1u << 25;          // LIGHTS_OCCLUSION_NORMAL
    constexpr double KEPT_FRAMES = 12.0;                 // MAX_SPECULAR_FRAMES
    Pass occlusion;
    CHECK(make_pass(L"rt_path.cs_6_5.hlsl", {L"REFLECT"}, &occlusion));
    std::array<Pass, 2> kept_occlusion;  // shipped, MUTANT_REFLECT_OCCLUSION_SHORT
    std::array<Pass, 2> kept_filter;
    for (size_t arm = 0; arm < 2; ++arm) {
      std::vector<std::wstring> trace_defines = {L"REFLECT"};
      std::vector<std::wstring> filter_defines;
      if (arm == 1) {
        trace_defines.emplace_back(L"MUTANT_REFLECT_OCCLUSION_SHORT");
        filter_defines.emplace_back(L"MUTANT_REFLECT_OCCLUSION_SHORT");
      }
      CHECK(make_pass(L"rt_path.cs_6_5.hlsl", trace_defines, &kept_occlusion[arm]));
      CHECK(make_pass(L"rt_reflect_filter.cs_6_5.hlsl", filter_defines, &kept_filter[arm]));
    }
    Pass exact_picture;
    CHECK(make_pass(L"rt_reference.cs_6_5.hlsl", {L"REF_REFLECT"}, &exact_picture));
    const ComPtr<ID3D12Resource> places_texture = texture(SPAN, CELL, DXGI_FORMAT_R32G32B32A32_FLOAT);
    const ComPtr<ID3D12Resource> facing_texture = texture(SPAN, CELL, DXGI_FORMAT_R32G32B32A32_FLOAT);
    const ComPtr<ID3D12Resource> material_texture = texture(SPAN, CELL, DXGI_FORMAT_R32_FLOAT);
    const ComPtr<ID3D12Resource> eye_texture = texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
    const ComPtr<ID3D12Resource> share_texture = texture(SPAN, CELL, DXGI_FORMAT_R16G16_FLOAT);
    const ComPtr<ID3D12Resource> light_texture = texture(SPAN, CELL, DXGI_FORMAT_R16G16B16A16_FLOAT);
    const ComPtr<ID3D12Resource> last_places_texture = texture(SPAN, CELL, DXGI_FORMAT_R32G32B32A32_FLOAT);
    const ComPtr<ID3D12Resource> last_share_texture = texture(SPAN, CELL, DXGI_FORMAT_R16G16_FLOAT);
    const ComPtr<ID3D12Resource> last_light_texture = texture(SPAN, CELL, DXGI_FORMAT_R16G16B16A16_FLOAT);
    const ComPtr<ID3D12Resource> shown_light_texture = texture(SPAN, CELL, DXGI_FORMAT_R16G16B16A16_FLOAT);
    const ComPtr<ID3D12Resource> shown_share_texture = texture(SPAN, CELL, DXGI_FORMAT_R8_UNORM);
    bool shipped_holds = true;
    bool older_ray_holds = true;                           // without the bit a mirror's ray meets the ground
    std::array<std::array<size_t, 2>, 2> kept_wrong = {};  // an arm's pixels: the kept share or its frames, the shown share
    std::array<std::array<size_t, 2>, 2> mirror_wrong = {};
    size_t kept_pixels = 0;
    size_t past_half = 0;       // the player's arm: the shown shares over half an 8-bit step off, and the farthest in steps
    double farthest_shown = 0.0;
    bool exact_picture_holds = true;
    std::array<size_t, 2> upright_missed = {};  // without the bit, the 10 m reach's
    size_t upright_cells = 0;
    for (const Place& place : occluded_places) {
      std::vector<std::array<float, 3>> triangles;
      quad(&triangles, {0.0, 0.0, 0.0}, {5000.0, 0.0, 0.0}, {0.0, 0.0, 5000.0});
      if (place.wall > 0.0) {
        const double half_height = place.endless ? 5000.0 : (WALL_HEIGHT * 0.5);
        quad(&triangles, {place.wall, half_height, 0.0}, {0.0, half_height, 0.0}, {0.0, 0.0, 5000.0});
      }
      const Scene place_scene = build_scene(triangles);
      // Seen 35 degrees from above: an upright face from its front, the ground looking toward the wall.
      const double pitch = 35.0 * PI / 180.0;
      const Vec3 centre = {0.0, place.height, 0.0};
      const Vec3 eye = {centre.x + ((place.upright ? 1.0 : -1.0) * std::cos(pitch) * SEEN_FROM), centre.y + (std::sin(pitch) * SEEN_FROM), 0.0};
      std::vector<std::array<float, 4>> texels(size_t{SPAN} * CELL);
      const std::vector<std::array<float, 4>> facing(texels.size(), place.upright ? std::array<float, 4>{1.f, 0.f, 0.f, 0.f} : std::array<float, 4>{0.f, 1.f, 0.f, 0.f});
      std::vector<float> material(texels.size());
      for (uint32_t y = 0; y < CELL; ++y) {
        for (uint32_t x = 0; x < SPAN; ++x) {
          const double across = (x - ((SPAN - 1) * 0.5)) * PATCH / CELL;
          const double along = (y - ((CELL - 1) * 0.5)) * PATCH / CELL;
          const Vec3 at = place.upright ? Vec3{0.0, centre.y - along, -across} : Vec3{-along, 0.0, across};
          const Vec3 to_eye = {eye.x - at.x, eye.y - at.y, eye.z - at.z};
          const size_t index = (size_t{y} * SPAN) + x;
          texels[index] = {static_cast<float>(at.x), static_cast<float>(at.y), static_cast<float>(at.z), static_cast<float>(std::sqrt(Dot(to_eye, to_eye)))};
          material[index] = materials[x / CELL];
        }
      }
      std::vector<std::array<float, 4>> eye_texels(16, {0.f, 0.f, 0.f, 0.f});
      eye_texels[1] = {static_cast<float>(eye.x), static_cast<float>(eye.y), static_cast<float>(eye.z), 1.f};
      fill(places_texture.Get(), texels.data(), 16);
      fill(last_places_texture.Get(), texels.data(), 16);
      fill(facing_texture.Get(), facing.data(), 16);
      fill(material_texture.Get(), material.data(), 4);
      fill(eye_texture.Get(), eye_texels.data(), 16);
      CHECK(execute());
      const double expected = open_within(place, REACH);
      std::printf("   19 %s: open %.4f by the closed form (at 10 m %.4f)\n", place.name, expected, open_within(place, 10.0));
      std::vector<std::vector<uint8_t>> own_shares;  // the shipped arm's, a frame each
      for (int arm = 0; arm < 3; ++arm) {  // shipped, without the host's bit, a reach of 10 m
        Pass* pass = &occlusion;
        bind_pass(pass, {{"scene", place_scene.tlas.Get()},
                         {"position_pool", place_scene.vertices.Get()},
                         {"positions", places_texture.Get()},
                         {"sun", eye_texture.Get()},
                         {"guide_normals", facing_texture.Get()},
                         {"guide_roughness", material_texture.Get()},
                         {"specular_meta", share_texture.Get()},
                         {"specular_accumulated", light_texture.Get()}});
        set_uint(pass, "Settings", "width", SPAN);
        set_uint(pass, "Settings", "height", CELL);
        set_uint(pass, "Paths", "path_flags", OCCLUSION_AND_GUIDES);
        set_uint(pass, "Paths", "path_samples", SO_SAMPLES);
        set_uint(pass, "Paths", "lights_in_bounce", (arm == 1) ? 0u : ROUND_NORMAL);
        set_float(pass, "Paths", "reflection_range", static_cast<float>((arm == 2) ? 10.0 : REACH));
        std::array<Stats, 6> cells = {};
        for (uint32_t frame = 1; frame <= FRAMES; ++frame) {
          set_uint(pass, "Settings", "frame", frame);
          CHECK(dispatch(pass, SPAN, CELL));
          const std::vector<uint8_t> shares = read(share_texture.Get(), 4);
          for (uint32_t y = 1; y < CELL - 1; ++y) {
            for (uint32_t x = 0; x < SPAN; ++x) {
              if (x % CELL == 0 || x % CELL == CELL - 1) continue;
              cells[x / CELL].Add(half_at(shares, ((size_t{y} * SPAN) + x) * 2));
            }
          }
          if (arm == 0) own_shares.push_back(shares);
        }
        if (arm == 1 && place.upright) older_ray_holds = older_ray_holds && cells[0].Mean() == 0.0;
        std::printf("   19 %s, %s:", place.name, (arm == 0) ? "shipped" : (arm == 1) ? "without the host's bit" : "CONTROL 10 m");
        for (size_t column = 0; column < materials.size(); ++column) {
          const bool holds = std::abs(cells[column].Mean() - expected) <= 4.0 * cells[column].Error() + 1e-3;
          std::printf(" r %.2f %.4f%s", materials[column], cells[column].Mean(), holds ? "" : "*");
          if (arm == 0) {
            shipped_holds = shipped_holds && holds;
            upright_cells += place.upright ? 1 : 0;
          } else if (place.upright && !holds) {
            ++upright_missed[arm - 1];
          }
        }
        std::printf("\n");
      }
      // The history and the filter, last frame's camera this frame's: the picture spans the surface, a pixel a place.
      const double across_scale = 2.0 * CELL / (PATCH * SPAN);
      const double along_scale = -2.0 / PATCH;
      std::array<std::array<float, 4>, 4> to_picture = {};
      if (place.upright) {
        to_picture[0][2] = static_cast<float>(-across_scale);
        to_picture[1][1] = static_cast<float>(-along_scale);
        to_picture[1][3] = static_cast<float>(along_scale * centre.y);
      } else {
        to_picture[0][2] = static_cast<float>(across_scale);
        to_picture[1][0] = static_cast<float>(-along_scale);
      }
      to_picture[3][3] = 1.f;
      for (size_t arm = 0; arm < 2; ++arm) {
        const std::vector<std::array<uint16_t, 2>> no_shares(texels.size(), {0, 0});
        const std::vector<std::array<uint16_t, 4>> no_light(texels.size(), {0, 0, 0, 0});
        fill(last_share_texture.Get(), no_shares.data(), 4);
        fill(last_light_texture.Get(), no_light.data(), 8);
        CHECK(execute());
        bind_pass(&kept_occlusion[arm], {{"scene", place_scene.tlas.Get()},
                                         {"position_pool", place_scene.vertices.Get()},
                                         {"positions", places_texture.Get()},
                                         {"previous_positions", last_places_texture.Get()},
                                         {"sun", eye_texture.Get()},
                                         {"guide_normals", facing_texture.Get()},
                                         {"guide_roughness", material_texture.Get()},
                                         {"specular_meta", share_texture.Get()},
                                         {"specular_meta_history", last_share_texture.Get()},
                                         {"specular_accumulated", light_texture.Get()},
                                         {"specular_history", last_light_texture.Get()}});
        bind_pass(&kept_filter[arm], {{"positions", places_texture.Get()},
                                      {"guide_normals", facing_texture.Get()},
                                      {"guide_roughness", material_texture.Get()},
                                      {"specular_meta", share_texture.Get()},
                                      {"specular_meta_history", last_share_texture.Get()},
                                      {"specular_accumulated", light_texture.Get()},
                                      {"specular_history", last_light_texture.Get()},
                                      {"reflection", shown_light_texture.Get()},
                                      {"specular_occlusion", shown_share_texture.Get()}});
        for (Pass* pass : {&kept_occlusion[arm], &kept_filter[arm]}) {
          set_uint(pass, "Settings", "width", SPAN);
          set_uint(pass, "Settings", "height", CELL);
          set_uint(pass, "Paths", "path_flags", OCCLUSION_AND_GUIDES | WITH_HISTORY);
          set_uint(pass, "Paths", "lights_in_bounce", ROUND_NORMAL);
        }
        set_uint(&kept_occlusion[arm], "Paths", "path_samples", SO_SAMPLES);
        set_float(&kept_occlusion[arm], "Paths", "reflection_range", static_cast<float>(REACH));
        set_constant(&kept_occlusion[arm], "Paths", "previous_view_projection", to_picture.data(), sizeof(to_picture));
        std::vector<double> mean(texels.size(), 0.0);
        for (uint32_t frame = 1; frame <= FRAMES; ++frame) {
          set_uint(&kept_occlusion[arm], "Settings", "frame", frame);
          CHECK(dispatch(&kept_occlusion[arm], SPAN, CELL));
          CHECK(dispatch(&kept_filter[arm], SPAN, CELL));
          for (size_t index = 0; index < mean.size(); ++index) {
            mean[index] += (half_at(own_shares[frame - 1], index * 2) - mean[index]) / std::min<double>(frame, KEPT_FRAMES);
          }
        }
        const std::vector<uint8_t> kept = read(share_texture.Get(), 4);
        const std::vector<uint8_t> shown = read(shown_share_texture.Get(), 1);
        for (int y = 2; y < static_cast<int>(CELL) - 2; ++y) {
          for (int x = 2; x < static_cast<int>(SPAN) - 2; ++x) {
            const size_t index = (static_cast<size_t>(y) * SPAN) + x;
            // Each frame's store rounds by half a half's step at most (2^-12 below 1): 12 of them over the running mean.
            const bool kept_off = std::abs(half_at(kept, index * 2) - mean[index]) > (KEPT_FRAMES / 4096.0) + 1e-5 || half_at(kept, (index * 2) + 1) != KEPT_FRAMES;
            double tent = 0.0;
            for (int down = -2; down <= 2; ++down) {
              for (int right = -2; right <= 2; ++right) {
                tent += (3 - std::abs(down)) * (3 - std::abs(right)) * half_at(kept, (index + (static_cast<ptrdiff_t>(down) * SPAN) + right) * 2) / 81.0;
              }
            }
            const double shown_steps = std::abs(shown[index] - (tent * 255.0));
            const bool shown_off = shown_steps > 0.6 + 3e-4;  // 3e-4: the filter's own sum in floats
            if (arm == 0) {
              past_half += (shown_steps > 0.5 + (1e-4 * 255.0)) ? 1 : 0;
              farthest_shown = std::max(farthest_shown, shown_steps);
            }
            kept_wrong[arm][0] += kept_off ? 1 : 0;
            kept_wrong[arm][1] += shown_off ? 1 : 0;
            if (x < static_cast<int>(CELL)) {
              mirror_wrong[arm][0] += kept_off ? 1 : 0;
              mirror_wrong[arm][1] += shown_off ? 1 : 0;
            }
            kept_pixels += (arm == 0) ? 1 : 0;
          }
        }
      }
      // One slice of the exact picture's, from the player's start: the open rays over the rays.
      constexpr uint32_t REF_SAME_START = 1;
      constexpr uint32_t EXACT_SAMPLES = 64;
      const ComPtr<ID3D12Resource> sums_texture = texture(SPAN, CELL, DXGI_FORMAT_R32G32B32A32_FLOAT);
      const std::vector<std::array<float, 4>> no_sums(texels.size(), {0.f, 0.f, 0.f, 0.f});
      fill(sums_texture.Get(), no_sums.data(), 16);
      CHECK(execute());
      bind_pass(&exact_picture, {{"scene", place_scene.tlas.Get()},
                                 {"position_pool", place_scene.vertices.Get()},
                                 {"positions", places_texture.Get()},
                                 {"sun", eye_texture.Get()},
                                 {"guide_normals", facing_texture.Get()},
                                 {"guide_roughness", material_texture.Get()},
                                 {"ref_group_sum", sums_texture.Get()}});
      set_uint(&exact_picture, "Settings", "width", SPAN);
      set_uint(&exact_picture, "Settings", "height", CELL);
      set_uint(&exact_picture, "Paths", "path_flags", OCCLUSION_AND_GUIDES);
      set_uint(&exact_picture, "Paths", "lights_in_bounce", ROUND_NORMAL);
      set_float(&exact_picture, "Paths", "reflection_range", static_cast<float>(REACH));
      set_uint(&exact_picture, "Reference", "ref_word", REF_SAME_START);
      set_uint(&exact_picture, "Reference", "ref_a", EXACT_SAMPLES);
      set_uint(&exact_picture, "Reference", "ref_d", EXACT_SAMPLES);
      set_uint(&exact_picture, "Reference", "ref_f", SPAN);
      set_uint(&exact_picture, "Reference", "ref_g", CELL);
      CHECK(dispatch(&exact_picture, SPAN, CELL));
      const std::vector<uint8_t> sums = read(sums_texture.Get(), 16);
      std::array<Stats, 6> exact_cells = {};
      for (uint32_t y = 1; y < CELL - 1; ++y) {
        for (uint32_t x = 0; x < SPAN; ++x) {
          if (x % CELL == 0 || x % CELL == CELL - 1) continue;
          std::array<float, 4> sum;
          std::memcpy(sum.data(), sums.data() + (((size_t{y} * SPAN) + x) * 16), 16);
          exact_cells[x / CELL].Add((sum[1] > 0.f) ? (sum[0] / sum[1]) : -1.0);
        }
      }
      std::printf("   19 %s, the exact picture's kernel:", place.name);
      for (size_t column = 0; column < materials.size(); ++column) {
        const bool holds = std::abs(exact_cells[column].Mean() - expected) <= 4.0 * exact_cells[column].Error() + 1e-3;
        exact_picture_holds = exact_picture_holds && holds;
        std::printf(" r %.2f %.4f%s", materials[column], exact_cells[column].Mean(), holds ? "" : "*");
      }
      std::printf("\n");
    }
    std::printf("%s 19 the exact picture's kernel: every cell the closed form's%s\n", exact_picture_holds ? "PASS" : "FAIL", exact_picture_holds ? "" : " (NOT: *)");
    failures += exact_picture_holds ? 0 : 1;
    const bool lobe_missed = upright_missed[0] == upright_cells && older_ray_holds;
    const bool reach_missed = upright_missed[1] == upright_cells;
    std::printf("%s 19 the occlusion round the normal: every cell the closed form's%s\n", shipped_holds ? "PASS" : "FAIL", shipped_holds ? "" : " (NOT: *)");
    std::printf("%s 19 without the host's bit the ray follows the reflection: %zu of %zu upright cells off that form, a mirror's %s\n", lobe_missed ? "PASS" : "FAIL", upright_missed[0],
                upright_cells, older_ray_holds ? "0" : "NOT 0");
    std::printf("%s 19 CONTROL a reach of 10 m: %zu of %zu upright cells off\n", reach_missed ? "PASS" : "FAIL", upright_missed[1], upright_cells);
    failures += (shipped_holds ? 0 : 1) + (lobe_missed ? 0 : 1) + (reach_missed ? 0 : 1);
    const bool kept_holds = kept_pixels != 0 && kept_wrong[0][0] == 0 && kept_wrong[0][1] == 0;
    std::printf("%s 19 history of 12 frames and one filter at every roughness: %zu kept shares and %zu shown ones off, of %zu; %zu shown ones past the half step, the farthest %.4f steps\n",
                kept_holds ? "PASS" : "FAIL", kept_wrong[0][0], kept_wrong[0][1], kept_pixels, past_half, farthest_shown);
    // A mirror's column: no history (every pixel's frame count), no filter (most: a pixel whose neighbours are all alike shows the same).
    const size_t mirror_pixels = occluded_places.size() * (CELL - 2) * (CELL - 4);
    const bool short_missed = mirror_wrong[1][0] == mirror_pixels && mirror_wrong[1][1] > mirror_pixels / 2;
    std::printf("%s 19 CONTROL MUTANT_REFLECT_OCCLUSION_SHORT: %zu kept shares and %zu shown ones of %zu mirror pixels off\n", short_missed ? "PASS" : "FAIL", mirror_wrong[1][0], mirror_wrong[1][1],
                mirror_pixels);
    failures += (kept_holds ? 0 : 1) + (short_missed ? 0 : 1);
  }

  // 20 to 23 and 25. The reflections' light and history, a texel's surface, the torches' kept share, the cache's ambient, the kept sky.
  if (asked_for({20, 21, 22, 23, 25})) {
    using Texels = std::vector<std::array<float, 4>>;
    // Part 15's camera, straight over the ground.
    constexpr float PIXEL = 0.005f;
    const float across = 2.f * CAMERA_HEIGHT / (WIDTH * PIXEL);
    const float along = 2.f * CAMERA_HEIGHT / (HEIGHT * PIXEL);
    using Matrix = std::array<std::array<float, 4>, 4>;
    const Matrix down = {{{across, 0.f, 0.f, 0.f}, {0.f, 0.f, along, 0.f}, {0.f, 0.f, 0.f, 1.f}, {0.f, -1.f, 0.f, CAMERA_HEIGHT}}};
    constexpr uint32_t PATH_REFLECTIONS = 2u;
    constexpr uint32_t PATH_HISTORY_VALID = 8u;
    constexpr uint32_t PATH_SPECULAR_HISTORY = 32u;
    constexpr uint32_t PATH_GUIDES = 64u;
    constexpr uint32_t PATH_LIGHT = 256u;
    constexpr uint32_t PATH_REFLECT_ENVIRONMENT = 65536u;
    constexpr uint32_t PATH_SKY_HISTORY = 131072u;
    constexpr uint32_t PATH_AMBIENT = 262144u;
    constexpr uint32_t PATH_KEEP_LIGHT = 524288u;
    constexpr uint32_t PATH_NRD = 268435456u;
    constexpr uint32_t PATH_SQUARED_LOBE = 536870912u;
    constexpr uint32_t PATH_KEEP_CUBE = 1073741824u;
    Texels places(size_t{WIDTH} * HEIGHT);
    for (uint32_t y = 0; y < HEIGHT; ++y) {
      for (uint32_t x = 0; x < WIDTH; ++x) {
        const float at_x = (x + 0.5f - 0.5f * WIDTH) * PIXEL;
        const float at_z = (0.5f * HEIGHT - (y + 0.5f)) * PIXEL;
        places[size_t{y} * WIDTH + x] = {at_x, 0.f, at_z, std::sqrt(at_x * at_x + at_z * at_z + CAMERA_HEIGHT * CAMERA_HEIGHT)};
      }
    }
    const ComPtr<ID3D12Resource> positions = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    const ComPtr<ID3D12Resource> normal_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    const ComPtr<ID3D12Resource> sun_texture = texture(16, 1, DXGI_FORMAT_R32G32B32A32_FLOAT);
    fill(positions.Get(), places.data(), 16);
    // A cube of six colours (texels 3-8), its scale in texel 4's w, texel 6's w: taken at the normal with its y four times over.
    Texels sun(16, {0.f, 0.f, 0.f, 0.f});
    sun[1] = {0.f, CAMERA_HEIGHT, 0.f, 1.f};
    sun[3] = {1.f, 1.5f, 2.f, 1.f};
    sun[4] = {1.2f, 1.7f, 2.2f, 1.44f};
    sun[5] = {4.f, 5.f, 8.f, 1.f};
    sun[6] = {0.8f, 0.6f, 0.4f, 1.f};
    sun[7] = {0.9f, 1.4f, 1.9f, 1.f};
    sun[8] = {1.1f, 1.6f, 2.1f, 1.f};
    // The game's ambient at a normal along a face of the cube.
    const auto ambient_at = [&](size_t face, size_t channel) { return double{sun[face][channel]} * sun[4][3]; };
    const auto filled = [&](const Texels& values) {
      const ComPtr<ID3D12Resource> made = buffer(values.size() * 16, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
      staging.push_back(upload(values.data(), values.size() * 16));
      list->CopyBufferRegion(made.Get(), 0, staging.back().Get(), 0, values.size() * 16);
      return made;
    };

    std::vector<std::array<float, 3>> far_away;
    quad(&far_away, {0.0, -100.0, 0.0}, {0.5, 0.0, 0.0}, {0.0, 0.0, 0.5});
    const Scene far_scene = build_scene(far_away);

    // 25.
    {
      const Texels up(places.size(), {0.f, 1.f, 0.f, 0.f});
      const std::vector<float> roughnesses(places.size(), 0.75f);
      constexpr std::array<float, 4> BEFORE = {0.25f, 0.5f, 0.75f, 0.5f};
      const std::vector<std::array<uint16_t, 4>> before(places.size(), {DirectX::PackedVector::XMConvertFloatToHalf(BEFORE[0]), DirectX::PackedVector::XMConvertFloatToHalf(BEFORE[1]),
                                                                        DirectX::PackedVector::XMConvertFloatToHalf(BEFORE[2]), DirectX::PackedVector::XMConvertFloatToHalf(BEFORE[3])});
      const std::vector<std::array<uint16_t, 2>> before_meta(places.size(), {DirectX::PackedVector::XMConvertFloatToHalf(1.f), DirectX::PackedVector::XMConvertFloatToHalf(4.f)});
      const ComPtr<ID3D12Resource> roughness_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT);
      const ComPtr<ID3D12Resource> before_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT);
      const ComPtr<ID3D12Resource> before_meta_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16_FLOAT);
      const ComPtr<ID3D12Resource> meta_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16_FLOAT);
      const ComPtr<ID3D12Resource> accumulated_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT);
      const ComPtr<ID3D12Resource> nrd_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT);
      namespace lobe_weight = twattila::dlaa_helper::lobe_weight;
      const ComPtr<ID3D12Resource> lobe_weights = texture(lobe_weight::SIZE, lobe_weight::SIZE, DXGI_FORMAT_R16G16_UNORM);
      fill(lobe_weights.Get(), lobe_weight::TEXELS.data(), 4);
      fill(normal_texture.Get(), up.data(), 16);
      fill(sun_texture.Get(), sun.data(), 16);
      fill(roughness_texture.Get(), roughnesses.data(), 4);
      fill(before_texture.Get(), before.data(), 8);
      fill(before_meta_texture.Get(), before_meta.data(), 4);
      std::vector<std::array<float, 3>> roof;
      quad(&roof, {0.0, 1.0, 0.0}, {5000.0, 0.0, 0.0}, {0.0, 0.0, 5000.0});
      const Scene roof_scene = build_scene(roof);
      constexpr float BASE = 0.5f;
      const auto kept_lights = [&](float shade, float base) {
        return filled({{3.f * shade, 4.f * shade, 6.f * shade, 1.f}, {0.f, 0.f, 0.f, 0.f}, {0.5f, 0.6f, 0.7f, 1.f}, {base, BASE, BASE, 1.f}, {0.f, 0.f, 0.f, 0.f}});
      };
      const ComPtr<ID3D12Resource> kept = kept_lights(1.f, BASE);
      const ComPtr<ID3D12Resource> kept_twice = kept_lights(2.f, BASE);
      const ComPtr<ID3D12Resource> kept_inf = kept_lights(1.f, std::numeric_limits<float>::infinity());
      CHECK(execute());
      // The accumulated reflections and, after them, NRD's input.
      const auto reflections = [&](Pass* pass, ID3D12Resource* lights, uint32_t more_flags, uint32_t samples) {
        std::map<std::string, ID3D12Resource*> bound = {{"scene", roof_scene.tlas.Get()},
                                                        {"position_pool", roof_scene.vertices.Get()},
                                                        {"positions", positions.Get()},
                                                        {"previous_positions", positions.Get()},
                                                        {"sun", sun_texture.Get()},
                                                        {"guide_normals", normal_texture.Get()},
                                                        {"guide_roughness", roughness_texture.Get()},
                                                        {"light_kept", lights},
                                                        {"specular_history", before_texture.Get()},
                                                        {"specular_meta_history", before_meta_texture.Get()},
                                                        {"specular_meta", meta_texture.Get()},
                                                        {"specular_accumulated", accumulated_texture.Get()},
                                                        {"nrd_reflection", nrd_texture.Get()}};
        if ((more_flags & PATH_REFLECT_ENVIRONMENT) != 0u) bound["reflect_lobe_weight"] = lobe_weights.Get();
        bind_pass(pass, bound);
        set_uint(pass, "Settings", "width", WIDTH);
        set_uint(pass, "Settings", "height", HEIGHT);
        set_uint(pass, "Settings", "frame", 1);
        set_uint(pass, "Paths", "path_flags", PATH_GUIDES | PATH_REFLECTIONS | PATH_NRD | more_flags);
        set_uint(pass, "Paths", "path_samples", samples);
        set_uint(pass, "Paths", "path_bounces", 1);
        set_float(pass, "Paths", "bounce_range", 1.0e4f);
        set_float(pass, "Paths", "reflection_range", 1.0e4f);
        set_constant(pass, "Paths", "previous_view_projection", down.data(), sizeof(down));
        if (!dispatch(pass, WIDTH, HEIGHT)) return std::vector<uint8_t>{};
        std::vector<uint8_t> texels = read(accumulated_texture.Get(), 8);
        const std::vector<uint8_t> nrd = read(nrd_texture.Get(), 8);
        texels.insert(texels.end(), nrd.begin(), nrd.end());
        return texels;
      };
      Pass reflect;
      CHECK(make_pass(L"rt_path.cs_6_5.hlsl", {L"REFLECT"}, &reflect));
      const std::string INF_LINE = "  if (!all(isfinite(current.rgb))) current.rgb = 0.f;\n";
      const std::array<Change, 3> changed = {{{"rt_sky.hlsli",
                                               {{"if ((path_flags & (PATH_AMBIENT | PATH_KEEP_LIGHT)) != 0u && scale.w > 0.f)", "if ((path_flags & PATH_AMBIENT) != 0u && scale.w > 0.f)"},
                                                {"if ((path_flags & (PATH_AMBIENT | PATH_KEEP_LIGHT)) == 0u || sun", "if ((path_flags & PATH_AMBIENT) == 0u || sun"}}},
                                              {"rt_path.hlsli", {{"    if (weights <= 0.f) current.rgb = previous.rgb;\n", ""}}},
                                              {"rt_path.hlsli", {{INF_LINE, "  if (!all(isfinite(current.rgb))) current = 0.f;\n"}}}}};
      std::array<Pass, 3> controls;
      for (size_t index = 0; index < controls.size(); ++index) {
        changes->change = &changed[index];
        CHECK(make_pass(L"rt_path.cs_6_5.hlsl", {L"REFLECT"}, &controls[index]));
      }
      std::array<Pass, 2> whole_form;  // the helper's, CONTROL
      for (size_t index = 0; index < whole_form.size(); ++index) {
        changes->change = (index == 0) ? nullptr : &changed[2];
        CHECK(make_pass(L"rt_path.cs_6_5.hlsl", {L"REFLECT", L"REFLECT_WHOLE_FORM"}, &whole_form[index]));
      }
      changes->change = nullptr;

      // The sky at a surface off the screen.
      for (const bool cube : {true, false}) {
        const uint32_t kept_light = PATH_KEEP_LIGHT | (cube ? PATH_KEEP_CUBE : 0u);
        const std::vector<uint8_t> alone = reflections(&reflect, kept.Get(), kept_light, SO_SAMPLES);
        CHECK(!alone.empty());
        const bool same = alone == reflections(&reflect, kept.Get(), kept_light | PATH_AMBIENT, SO_SAMPLES);
        const bool steady = cube || alone == reflections(&reflect, kept_twice.Get(), kept_light, SO_SAMPLES);
        const std::vector<uint8_t> control = reflections(&controls[0], kept.Get(), kept_light, SO_SAMPLES);
        const bool caught = control != reflections(&controls[0], kept.Get(), kept_light | PATH_AMBIENT, SO_SAMPLES)
                            && (cube || control != reflections(&controls[0], kept_twice.Get(), kept_light, SO_SAMPLES));
        std::array<Stats, 3> sky;
        std::array<Stats, 3> control_sky;
        for (size_t pixel = 0; pixel < places.size(); ++pixel) {
          if (half_at(alone, pixel * 4 + 3) <= 0.0) continue;
          for (size_t channel = 0; channel < 3; ++channel) {
            sky[channel].Add(half_at(alone, pixel * 4 + channel));
            control_sky[channel].Add(half_at(control, pixel * 4 + channel));
          }
        }
        bool known = true;
        double control_off = 0.0;
        for (size_t channel = 0; channel < 3; ++channel) {
          const double wanted = BASE * ambient_at(6, channel);
          known = known && std::abs(sky[channel].Mean() - wanted) <= 4.0 * sky[channel].Error() + 5e-4 * wanted;
          control_off = std::max(control_off, std::abs(control_sky[channel].Mean() / wanted - 1.0));
        }
        const bool holds = same && steady && known && caught && control_off > 0.02;
        std::printf("%s 25 the sky at a surface off the screen, Steady Bounce Light %s: with PATH_AMBIENT %s, twice the learned shade %s, %.4f %.4f %.4f (%.4f %.4f %.4f); "
                    "CONTROL %s, %.1f%% off\n", holds ? "PASS" : "FAIL", cube ? "on" : "off", same ? "the same bytes" : "OTHER bytes", steady ? "does not move it" : "MOVES it",
                    sky[0].Mean(), sky[1].Mean(), sky[2].Mean(), BASE * ambient_at(6, 0), BASE * ambient_at(6, 1), BASE * ambient_at(6, 2),
                    caught ? "moves" : "holds too (no case)", control_off * 100.0);
        if (!holds) ++failures;
      }

      // The history: pixels no ray left, then pixels whose ray brought an Inf.
      constexpr uint32_t WITH_HISTORY = PATH_KEEP_LIGHT | PATH_HISTORY_VALID | PATH_SPECULAR_HISTORY | PATH_SQUARED_LOBE;
      {
        std::array<size_t, 2> asked = {};
        std::array<size_t, 2> whole = {};
        for (size_t index = 0; index < asked.size(); ++index) {
          const std::vector<uint8_t> texels = reflections((index == 0) ? &reflect : &controls[1], kept.Get(), WITH_HISTORY, 1);
          CHECK(!texels.empty());
          for (size_t pixel = 0; pixel < places.size(); ++pixel) {
            if (half_at(texels, (places.size() + pixel) * 4 + 3) != 0.0) continue;
            ++asked[index];
            whole[index] += (half_at(texels, pixel * 4) == BEFORE[0] && half_at(texels, pixel * 4 + 1) == BEFORE[1] && half_at(texels, pixel * 4 + 2) == BEFORE[2]) ? 1 : 0;
          }
        }
        const bool holds = asked[0] > places.size() / 1000 && whole[0] == asked[0] && asked[1] == asked[0] && whole[1] < asked[0] / 2;
        std::printf("%s 25 every draw below the horizon: last frame's light whole at %zu of %zu pixels; CONTROL %zu\n", holds ? "PASS" : "FAIL", whole[0], asked[0], whole[1]);
        if (!holds) ++failures;
      }
      {
        // Of the pixels with a ray (the fifth frame): the light times the share last frame's x 4 / 5, the share that met .5 x 4 / 5 + 1 / 5;
        // without the frame's share .5 x 4 / 5, as where the ray passed the roof's edge 5 km away (fewer than one in 1,000).
        struct Count {
          size_t asked = 0;
          size_t light = 0;
          size_t share = 0;
          size_t no_share = 0;
        };
        std::array<Count, 2> counts;
        for (size_t index = 0; index < counts.size(); ++index) {
          const std::vector<uint8_t> texels = reflections((index == 0) ? &reflect : &controls[2], kept_inf.Get(), WITH_HISTORY, 1);
          CHECK(!texels.empty());
          Count& count = counts[index];
          for (size_t pixel = 0; pixel < places.size(); ++pixel) {
            if (half_at(texels, (places.size() + pixel) * 4 + 3) == 0.0) continue;
            ++count.asked;
            const double share = half_at(texels, pixel * 4 + 3);
            bool light = true;
            for (size_t channel = 0; channel < 3; ++channel) {
              const double wanted = BEFORE[channel] * BEFORE[3] * 0.8;
              light = light && std::abs(half_at(texels, pixel * 4 + channel) * share - wanted) <= wanted / 1024.0;  // two halves' rounding
            }
            count.light += light ? 1 : 0;
            count.share += (std::abs(share - 0.6) <= 0.6 / 2048.0) ? 1 : 0;
            count.no_share += (std::abs(share - 0.4) <= 0.4 / 2048.0) ? 1 : 0;
          }
        }
        const auto& [ours, control] = counts;
        const bool holds = ours.asked > places.size() / 2 && ours.light == ours.asked && ours.share + ours.no_share == ours.asked && ours.no_share * 1000 < ours.asked
                           && control.asked == ours.asked && control.no_share == control.asked;
        std::printf("%s 25 an Inf in what a ray brings back: of %zu pixels light x share last frame's x 4 / 5 at %zu, share .6 at %zu, .4 at %zu; CONTROL share .4 at %zu\n",
                    holds ? "PASS" : "FAIL", ours.asked, ours.light, ours.share, ours.no_share, control.no_share);
        if (!holds) ++failures;
      }

      // The whole form's pixels whose ray brought an Inf: {no light, share 1}, {a hit distance above 0, -1}.
      std::array<std::array<size_t, 4>, 2> pixels = {};
      for (size_t index = 0; index < whole_form.size(); ++index) {
        const std::vector<uint8_t> texels = reflections(&whole_form[index], kept_inf.Get(), PATH_KEEP_LIGHT | PATH_SQUARED_LOBE | PATH_REFLECT_ENVIRONMENT, 1);
        CHECK(!texels.empty());
        for (size_t pixel = 0; pixel < places.size(); ++pixel) {
          const size_t nrd = (places.size() + pixel) * 4;
          const bool dark = half_at(texels, nrd) == 0.0 && half_at(texels, nrd + 1) == 0.0 && half_at(texels, nrd + 2) == 0.0;
          pixels[index][0] += (dark && half_at(texels, pixel * 4) == 0.0) ? 1 : 0;
          pixels[index][1] += (half_at(texels, pixel * 4 + 3) == 1.0) ? 1 : 0;
          pixels[index][2] += (half_at(texels, nrd + 3) > 0.0) ? 1 : 0;
          pixels[index][3] += (half_at(texels, nrd + 3) == -1.0) ? 1 : 0;
        }
      }
      const bool holds = pixels[0][0] == places.size() && pixels[0][1] == places.size() && pixels[0][2] > places.size() / 2 && pixels[0][3] == 0
                         && pixels[1][3] > pixels[0][2] / 2 && pixels[1][2] + pixels[1][3] == pixels[0][2];
      std::printf("%s 25 an Inf in the whole form: of %zu pixels no light at %zu, share 1 at %zu, a hit distance at %zu, left out %zu; CONTROL %zu, %zu, %zu, %zu\n",
                  holds ? "PASS" : "FAIL", places.size(), pixels[0][0], pixels[0][1], pixels[0][2], pixels[0][3], pixels[1][0], pixels[1][1], pixels[1][2], pixels[1][3]);
      if (!holds) ++failures;
    }

    // 20.
    {
      const std::wstring file = L"..\\..\\..\\..\\test\\tw_rt_open_sky\\texel_surface.cs_6_5.hlsl";
      const std::string from = "  normal = (dot(guide, guide) > 0.5f) ? normalize(guide) : SurfaceNormal(int2(pixel), position);\n"
                               "  const float4 start_place = StartPlace(position);\n";
      const std::string planar = "const bool planar = !PlacesFromEye() && PlanarOf(position, normal, LoadNeighbours(int2(pixel)));";
      const std::array<Change, 2> changed = {{{"rt_path.hlsli",
                                               {{from, "  const Neighbours neighbours = LoadNeighbours(int2(pixel));\n"
                                                       "  normal = PixelNormalOf(pixel, position, guide, neighbours);\n"
                                                       "  const float4 start_place = StartPlace(position);\n"},
                                                {planar, "const bool planar = PlanarOf(position, normal, neighbours);"}}},
                                              {"rt_path.hlsli", {{planar, "const bool planar = false;"}}}}};
      std::array<Pass, 3> passes;  // the helper's, before the change, CONTROL
      for (size_t index = 0; index < passes.size(); ++index) {
        changes->change = (index == 0) ? nullptr : &changed[index - 1];
        CHECK(make_pass(file.c_str(), {}, &passes[index]));
      }
      changes->change = nullptr;
      const ComPtr<ID3D12Resource> texel_normal = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
      const ComPtr<ID3D12Resource> texel_origin = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
      size_t same = 0;
      bool caught = false;
      for (const bool from_eye : {false, true}) {
        Texels ground = places;
        for (size_t index = 0; index < ground.size(); ++index) {
          // Flat on the left, waves of 2 cm on the right, sky in the last rows.
          if (index % WIDTH >= WIDTH / 2) ground[index][1] = 0.02f * std::sin(ground[index][0] * 40.f) * std::cos(ground[index][2] * 25.f);
          if (from_eye) ground[index][1] -= CAMERA_HEIGHT;
          if (index / WIDTH >= HEIGHT - 16) ground[index] = {0.f, 0.f, 0.f, 0.f};
        }
        Texels eye = sun;
        if (from_eye) eye[1] = {0.f, 0.f, 0.f, 1.f};
        // A normal in the guide in every other tile.
        Texels guides(places.size(), {0.f, 0.f, 0.f, 0.f});
        for (size_t index = 0; index < guides.size(); ++index) {
          if (((index % WIDTH / 64) + (index / WIDTH / 64)) % 2 == 0) guides[index] = {0.f, 0.96f, 0.28f, 0.f};
        }
        fill(positions.Get(), ground.data(), 16);
        fill(sun_texture.Get(), eye.data(), 16);
        fill(normal_texture.Get(), guides.data(), 16);
        CHECK(execute());
        Matrix view = down;
        if (from_eye) view[3][3] = 0.f;
        std::array<std::vector<uint8_t>, 3> surfaces;
        for (size_t index = 0; index < passes.size(); ++index) {
          Pass* const pass = &passes[index];
          bind_pass(pass, {{"scene", far_scene.tlas.Get()}, {"positions", positions.Get()}, {"sun", sun_texture.Get()}, {"guide_normals", normal_texture.Get()},
                           {"texel_normal", texel_normal.Get()}, {"texel_origin", texel_origin.Get()}});
          set_uint(pass, "Settings", "width", WIDTH);
          set_uint(pass, "Settings", "height", HEIGHT);
          set_uint(pass, "Paths", "bounce_width", WIDTH);
          set_uint(pass, "Paths", "bounce_height", HEIGHT);
          set_uint(pass, "Paths", "bounce_scale", 1);
          set_uint(pass, "Paths", "path_flags", PATH_GUIDES);
          set_constant(pass, "Paths", "view_projection", view.data(), sizeof(view));
          CHECK(dispatch(pass, WIDTH, HEIGHT));
          surfaces[index] = read(texel_normal.Get(), 16);
          const std::vector<uint8_t> origin = read(texel_origin.Get(), 16);
          surfaces[index].insert(surfaces[index].end(), origin.begin(), origin.end());
        }
        same += (surfaces[0] == surfaces[1]) ? 1 : 0;
        caught = caught || surfaces[0] != surfaces[2];
      }
      const bool holds = same == 2 && caught;
      std::printf("%s 20 a texel's surface: %zu of 2 frames the bits of the form with every load; CONTROL no texel planar: %s\n", holds ? "PASS" : "FAIL", same,
                  caught ? "other bits" : "the same (no case)");
      if (!holds) ++failures;
    }

    // 22.
    {
      constexpr uint32_t ENTRIES = 1u << 20;  // rt_path.hlsli CACHE_ENTRIES
      constexpr std::array<float, 3> BASES = {0.2f, 0.4f, 0.6f};
      Texels normals(places.size(), {0.f, 1.f, 0.f, 0.f});
      for (size_t index = 0; index < normals.size(); ++index) {
        if (index % WIDTH >= WIDTH / 2) normals[index] = {1.f, 0.f, 0.f, 0.f};
      }
      const Texels bases(places.size(), {BASES[0], BASES[1], BASES[2], 1.f});
      const Texels dark(places.size(), {0.f, 0.f, 0.f, 0.f});
      const ComPtr<ID3D12Resource> base_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
      const ComPtr<ID3D12Resource> light_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
      fill(positions.Get(), places.data(), 16);
      fill(sun_texture.Get(), sun.data(), 16);
      fill(normal_texture.Get(), normals.data(), 16);
      fill(base_texture.Get(), bases.data(), 16);
      fill(light_texture.Get(), dark.data(), 16);
      CHECK(execute());
      const Change one_shade = {"rt_path.hlsli", {{"return (sun[uint2(3, 0)].w != 0.f) ? OpenSky(normal) : KeptShade();", "return KeptShade();"}}};
      std::array<Pass, 2> fills;
      for (size_t index = 0; index < fills.size(); ++index) {
        changes->change = (index == 0) ? nullptr : &one_shade;
        CHECK(make_pass(L"rt_cache_fill.cs_6_5.hlsl", {}, &fills[index]));
      }
      changes->change = nullptr;
      Pass cache_resolve;
      CHECK(make_pass(L"rt_cache_resolve.cs_6_5.hlsl", {}, &cache_resolve));
      for (const bool cube : {false, true}) {
        std::array<std::array<size_t, 3>, 2> cells = {};  // the ground's, the walls', others
        for (size_t index = 0; index < fills.size(); ++index) {
          const auto zeros = [&](uint64_t size) { return buffer(size, D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS); };
          const ComPtr<ID3D12Resource> keys = zeros(ENTRIES * 4ull);
          const ComPtr<ID3D12Resource> radiance = zeros(ENTRIES * 16ull);
          const ComPtr<ID3D12Resource> sums = zeros(ENTRIES * 16ull);
          const ComPtr<ID3D12Resource> albedo = zeros(ENTRIES * 8ull);
          const ComPtr<ID3D12Resource> owners = zeros((ENTRIES * 4ull) + CACHE_ROOM_BYTES);
          const ComPtr<ID3D12Resource> fit = zeros(12 * 4);
          const ComPtr<ID3D12Resource> kept = filled({{3.f, 4.f, 6.f, 1.f}, {0.f, 0.f, 0.f, 0.f}, {0.5f, 0.6f, 0.7f, 1.f}, {0.f, 0.f, 0.f, 0.f}, {0.f, 0.f, 0.f, 0.f}});
          CHECK(execute());
          bind_pass(&fills[index], {{"scene", far_scene.tlas.Get()}, {"positions", positions.Get()}, {"sun", sun_texture.Get()}, {"light", light_texture.Get()}, {"guide_normals", normal_texture.Get()},
                                    {"guide_albedo", base_texture.Get()}, {"cache_keys", keys.Get()}, {"cache_sums", sums.Get()}, {"cache_owners", owners.Get()},
                                    {"light_fit", fit.Get()}, {"light_kept", kept.Get()}});
          bind_pass(&cache_resolve, {{"sun", sun_texture.Get()}, {"guide_albedo", base_texture.Get()}, {"cache_keys", keys.Get()}, {"cache_radiance", radiance.Get()},
                                     {"cache_sums", sums.Get()}, {"cache_albedo", albedo.Get()}, {"cache_owners", owners.Get()}, {"light_fit", fit.Get()},
                                     {"light_kept", kept.Get()}});
          for (Pass* pass : {&fills[index], &cache_resolve}) {
            set_uint(pass, "Settings", "width", WIDTH);
            set_uint(pass, "Settings", "height", HEIGHT);
            set_uint(pass, "Settings", "frame", 1);
            set_uint(pass, "Paths", "bounce_width", WIDTH);
            set_uint(pass, "Paths", "bounce_height", HEIGHT);
            set_uint(pass, "Paths", "bounce_scale", 1);
            set_uint(pass, "Paths", "path_flags", PATH_LIGHT | PATH_GUIDES | PATH_KEEP_LIGHT | (cube ? PATH_KEEP_CUBE : 0u));
          }
          CHECK(dispatch(&fills[index], WIDTH / 2, HEIGHT / 2));
          CHECK(dispatch(&cache_resolve, ENTRIES / 8, 1));  // 64 entries a group
          const ComPtr<ID3D12Resource> readback = buffer(ENTRIES * 16ull, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_FLAG_NONE);
          list->CopyBufferRegion(readback.Get(), 0, radiance.Get(), 0, ENTRIES * 16ull);
          CHECK(execute());
          void* mapped = nullptr;
          CHECK(SUCCEEDED(readback->Map(0, nullptr, &mapped)));
          Texels learned(ENTRIES);
          std::memcpy(learned.data(), mapped, ENTRIES * 16ull);
          readback->Unmap(0, nullptr);
          for (const std::array<float, 4>& cell : learned) {
            if (cell[3] == 0.f) continue;
            const auto lit_by = [&](size_t face) {
              for (size_t channel = 0; channel < 3; ++channel) {
                if (std::abs(cell[channel] / (BASES[channel] * ambient_at(face, channel)) - 1.0) > 0.01) return false;
              }
              return true;
            };
            ++cells[index][lit_by(5) ? 0 : (lit_by(3) ? 1 : 2)];
          }
        }
        const bool holds = cells[0][0] > 0 && cells[0][1] > 0 && cells[0][2] == 0 && cells[1][2] > 0;
        std::printf("%s 22 the cache's ambient, Steady Bounce Light %s: %zu cells of the ground's, %zu of the walls', %zu of neither; CONTROL one shade: %zu, %zu, %zu\n",
                    holds ? "PASS" : "FAIL", cube ? "on" : "off", cells[0][0], cells[0][1], cells[0][2], cells[1][0], cells[1][1], cells[1][2]);
        if (!holds) ++failures;
      }
    }

    // 23. 21's picture, a pixel to the right since last frame: every pixel of the even rows showed the same ground then. The bounce texels'
    // middle pixels (odd both ways) showed it too, or, in every second column of texels or in all, a surface 10 m under it; or that surface
    // stood at every other pixel, or at every one.
    {
      const std::string ASKED = "  if ((path_flags & (PATH_SKY_HISTORY | PATH_HISTORY_VALID)) == (PATH_SKY_HISTORY | PATH_HISTORY_VALID)) {\n";
      const std::array<Change, 5> changed = {{{"rt_path.hlsli", {{"tap < 6u && kept.w <= 0.f", "tap < 1u && kept.w <= 0.f"}}},
                                              {"rt_path.hlsli", {{"if (fallback || HistoryDepthMatches(", "if (true || HistoryDepthMatches("}}},
                                              {"rt_path.hlsli", {{"fallback ? int2(pixel / bounce_scale) :", "fallback ? reprojected :"}}},
                                              {"rt_path.hlsli", {{ASKED, "  uint2 seen_at;\n  if ((path_flags & PATH_SKY_HISTORY) != 0u && SeenLastFrame(world, seen_at)) {\n"}}},
                                              {"rt_path.hlsli", {{ASKED, "  if ((path_flags & PATH_SKY_HISTORY) != 0u) {\n"}}}}};
      // The helper's, the reprojected texel alone, no depth test, the untested place the reprojected texel, SeenLastFrame first, any history.
      std::array<Pass, 6> passes;
      for (size_t index = 0; index < passes.size(); ++index) {
        changes->change = (index == 0) ? nullptr : &changed[index - 1];
        CHECK(make_pass(L"..\\..\\..\\..\\test\\tw_rt_open_sky\\screen_sky.cs_6_5.hlsl", {}, &passes[index]));
      }
      changes->change = nullptr;
      Matrix moved = down;
      for (size_t component = 0; component < 4; ++component) moved[0][component] += 2.f / WIDTH * moved[3][component];
      Matrix turned = down;  // straight up from the same place
      for (const size_t row : {1u, 3u}) {
        for (float& component : turned[row]) component = -component;
      }
      constexpr uint32_t TEXELS_ACROSS = WIDTH / 2;
      constexpr uint32_t TEXELS_DOWN = HEIGHT / 2;
      // The even columns' sky, the odd ones'.
      constexpr std::array<std::array<float, 4>, 2> KEPT = {{{0.25f, 0.5f, 0.75f, 1.f}, {0.75f, 0.25f, 0.5f, 1.f}}};
      Texels kept_sky(places.size());
      for (size_t index = 0; index < kept_sky.size(); ++index) kept_sky[index] = KEPT[index % WIDTH % 2];
      const ComPtr<ID3D12Resource> previous = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
      const ComPtr<ID3D12Resource> own_sky = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
      const ComPtr<ID3D12Resource> sky = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
      fill(positions.Get(), places.data(), 16);
      fill(sun_texture.Get(), sun.data(), 16);
      fill(own_sky.Get(), kept_sky.data(), 16);
      CHECK(execute());
      enum class Lower { NONE, ODD_COLUMNS, ALL, BUT_MIDDLES, EVERY_PIXEL };
      enum class History { MOVED, TURNED, NONE };
      struct Count {
        size_t all = 0;
        size_t own_texel = 0;   // the reprojected texel's sky
        size_t this_texel = 0;  // this frame's texel's
        size_t apart = 0;       // the two hold different ones
        std::array<size_t, 2> kept = {};
        size_t open = 0;
        size_t rows = 0;
        size_t past_edge = 0;  // rows whose last pixel, outside last frame's picture, has the last column's sky
      };
      const auto skies = [&](Pass* pass, Lower lower, History history = History::MOVED) -> std::optional<Count> {
        Texels last = places;
        for (size_t index = 0; index < last.size(); ++index) {
          const size_t x = index % WIDTH;
          if (x > 0) last[index] = places[index - 1];
          const bool middle = x % 2 == 1 && index / WIDTH % 2 == 1;
          if (lower == Lower::EVERY_PIXEL || (lower == Lower::BUT_MIDDLES && !middle)
              || (middle && (lower == Lower::ALL || (lower == Lower::ODD_COLUMNS && x / 2 % 2 == 1)))) {
            last[index] = {2.f * places[index][0], -CAMERA_HEIGHT, 2.f * places[index][2], 2.f * places[index][3]};
          }
        }
        fill(previous.Get(), last.data(), 16);
        execute();
        std::map<std::string, ID3D12Resource*> bound = {{"positions", positions.Get()}, {"sun", sun_texture.Get()}, {"own_sky", own_sky.Get()}, {"screen_sky", sky.Get()}};
        if (pass != &passes[2]) bound["previous_positions"] = previous.Get();  // without the depth test nothing reads it
        bind_pass(pass, bound);
        set_uint(pass, "Settings", "width", WIDTH);
        set_uint(pass, "Settings", "height", HEIGHT);
        set_uint(pass, "Settings", "frame", 1);
        set_uint(pass, "Paths", "bounce_width", TEXELS_ACROSS);
        set_uint(pass, "Paths", "bounce_height", TEXELS_DOWN);
        set_uint(pass, "Paths", "bounce_scale", 2);
        set_uint(pass, "Paths", "path_flags", PATH_GUIDES | PATH_AMBIENT | PATH_SKY_HISTORY | ((history == History::NONE) ? 0u : PATH_HISTORY_VALID));
        const Matrix& last_camera = (history == History::TURNED ? turned : moved);
        set_constant(pass, "Paths", "previous_view_projection", last_camera.data(), sizeof(last_camera));
        if (!dispatch(pass, WIDTH, HEIGHT)) return std::nullopt;
        const std::vector<uint8_t> bytes = read(sky.Get(), 16);
        Texels texels(places.size());
        std::memcpy(texels.data(), bytes.data(), bytes.size());
        Count count;
        for (uint32_t y = 0; y < HEIGHT; y += 2) {
          for (uint32_t x = 0; x + 1 < WIDTH; ++x) {
            const uint32_t column = (x + 1) / 2;
            if (column < 2 || column + 2 >= TEXELS_ACROSS || y / 2 < 2 || y / 2 + 2 >= TEXELS_DOWN) continue;  // some places outside
            const std::array<float, 4>& texel = texels[size_t{y} * WIDTH + x];
            bool open = true;
            for (size_t channel = 0; channel < 3; ++channel) open = open && std::abs(texel[channel] / ambient_at(5, channel) - 1.0) < 1e-4;
            ++count.all;
            count.own_texel += (texel == KEPT[column % 2]) ? 1 : 0;
            count.this_texel += (texel == KEPT[x / 2 % 2]) ? 1 : 0;
            count.apart += (column % 2 != x / 2 % 2) ? 1 : 0;
            count.kept[0] += (texel == KEPT[0]) ? 1 : 0;
            count.kept[1] += (texel == KEPT[1]) ? 1 : 0;
            count.open += open ? 1 : 0;
          }
          if (y / 2 < 2 || y / 2 + 2 >= TEXELS_DOWN) continue;
          ++count.rows;
          count.past_edge += (texels[size_t{y} * WIDTH + WIDTH - 1] == KEPT[(TEXELS_ACROSS - 1) % 2]) ? 1 : 0;
        }
        return count;
      };
      const std::optional<Count> ground = skies(&passes[0], Lower::NONE);
      const std::optional<Count> edges = skies(&passes[0], Lower::ODD_COLUMNS);
      const std::optional<Count> other = skies(&passes[0], Lower::ALL);
      const std::optional<Count> one_place = skies(&passes[1], Lower::ODD_COLUMNS);
      const std::optional<Count> no_test = skies(&passes[2], Lower::ODD_COLUMNS);
      const std::optional<Count> not_here = skies(&passes[3], Lower::ALL);
      const std::optional<Count> edge = skies(&passes[3], Lower::NONE);  // past the edge the four around the reprojected place alone
      CHECK(ground && edges && other && one_place && no_test && not_here && edge);
      // Last frame's picture showed the other surface at each of these pixels' own places.
      const std::optional<Count> hidden = skies(&passes[0], Lower::BUT_MIDDLES);
      const std::optional<Count> nowhere = skies(&passes[0], Lower::EVERY_PIXEL);
      const std::optional<Count> behind = skies(&passes[0], Lower::NONE, History::TURNED);
      const std::optional<Count> no_history = skies(&passes[0], Lower::NONE, History::NONE);
      const std::optional<Count> hidden_gate = skies(&passes[4], Lower::BUT_MIDDLES);
      const std::optional<Count> nowhere_gate = skies(&passes[4], Lower::EVERY_PIXEL);
      const std::optional<Count> behind_gate = skies(&passes[4], Lower::NONE, History::TURNED);
      const std::optional<Count> any_history = skies(&passes[5], Lower::NONE, History::NONE);
      CHECK(hidden && nowhere && behind && no_history && hidden_gate && nowhere_gate && behind_gate && any_history);
      // Bars: every pixel. The controls: at the pixels whose own texel is an odd one, half of them; the last one's where the two texels differ.
      const size_t half = ground->kept[1];
      const bool holds = ground->own_texel == ground->all && half * 2 > ground->all * 9 / 10 && edges->kept[0] == edges->all && other->this_texel == other->all
                         && one_place->open == half && one_place->kept[0] + half == one_place->all && no_test->kept[1] == half && no_test->open == 0
                         && other->apart * 2 > other->all * 9 / 10 && not_here->own_texel == not_here->all && not_here->this_texel + other->apart == other->all;
      std::printf("%s 23 the kept sky, %zu pixels: their own texel's at %zu; every second column another surface: the ground's at %zu, the other's at %zu, the open one at %zu; "
                  "every texel another surface: this frame's texel's at %zu, the open one at %zu; CONTROL one place: open at %zu; CONTROL no depth test: the other's at %zu; "
                  "CONTROL the untested one the reprojected texel: this frame's at %zu\n",
                  holds ? "PASS" : "FAIL", ground->all, ground->own_texel, edges->kept[0], edges->kept[1], edges->open, other->this_texel, other->open, one_place->open, no_test->kept[1],
                  not_here->this_texel);
      if (!holds) ++failures;
      const bool searched = hidden->own_texel == hidden->all && hidden->past_edge == hidden->rows && hidden->rows > 0 && nowhere->this_texel == nowhere->all
                            && behind->this_texel == behind->all && no_history->open == no_history->all && hidden_gate->open == hidden_gate->all
                            && hidden_gate->past_edge == 0 && nowhere_gate->open == nowhere_gate->all && behind_gate->open == behind_gate->all
                            && any_history->open == 0 && edge->past_edge == edge->rows;
      std::printf("%s 23 not seen at its place last frame, %zu pixels: their own texel's at %zu, past the picture's edge the last column's in %zu of %zu rows; no texel of its "
                  "own: this frame's at %zu; behind last frame's camera: this frame's at %zu; without a history: the open one at %zu; CONTROL SeenLastFrame first: open at "
                  "%zu, %zu, %zu, past the edge %zu rows; CONTROL any history: open at %zu; past the edge by the four around alone: %zu rows\n",
                  searched ? "PASS" : "FAIL", hidden->all, hidden->own_texel, hidden->past_edge, hidden->rows, nowhere->this_texel, behind->this_texel, no_history->open,
                  hidden_gate->open, nowhere_gate->open, behind_gate->open, hidden_gate->past_edge, any_history->open, edge->past_edge);
      if (!searched) ++failures;
    }
  }

  // 27, 28. Smoke on the reflections' rays. The camera far off, so that every pixel sees the floor alike; the floor half a metre a
  // pixel in the picture's lower half, the wall 40 m over it in the upper half, ten times as wide: what the paths look a hit up in.
  if (asked_for({27, 28})) {
    constexpr uint32_t PATH_REFLECTIONS = 2u;
    constexpr uint32_t PATH_HISTORY_VALID = 8u;
    constexpr uint32_t PATH_GUIDES = 64u;
    constexpr uint32_t PATH_LIGHT = 256u;
    constexpr uint32_t PATH_REFLECT_WHOLE = 2048u;
    constexpr uint32_t PATH_REFLECT_FOG = 16384u;
    constexpr uint32_t PATH_REFLECT_ENVIRONMENT = 65536u;
    constexpr uint32_t PATH_REFLECT_REUSE = 4194304u;
    constexpr uint32_t PATH_REUSE_SMOKE = 1u;  // what the reservoirs' light has of its way (rt_d3d12.hpp reuse_way_)
    constexpr uint32_t PATH_REUSE_HAZE = 1024u;
    constexpr uint32_t PATH_LIGHT_FINAL = 67108864u;
    constexpr uint32_t PATH_REFLECT_MATERIAL = 134217728u;
    constexpr uint32_t PATH_SQUARED_LOBE = 536870912u;
    constexpr uint32_t SMOKE_STORE_BOXES = 32u;
    constexpr double ENVIRONMENT = 0.2;
    constexpr float WALL_HEIGHT = 40.f;
    constexpr float EVERYWHERE = 2.0e6f;  // a place whose depth takes any hit for it
    const Vec3 camera = {0.0, 2000.0, -2000.0};
    // Rows of clip = dot((place, 1), row): the floor over clip y -1 to 0, the wall over 0 to 1 with w 10.
    const std::array<std::array<float, 4>, 4> view = {{{1.f / 960.f, 0.f, 0.f, 0.f}, {0.f, 5.5f / WALL_HEIGHT, -0.5f / 270.f, -0.5f}, {0.f, 0.f, 0.f, 1.f}, {0.f, 9.f / WALL_HEIGHT, 0.f, 1.f}}};
    const auto floor_place = [](uint32_t x, uint32_t y) {
      return std::array<float, 2>{((static_cast<float>(x) + 0.5f) / WIDTH * 1920.f) - 960.f, ((2.f * (static_cast<float>(y) + 0.5f) / HEIGHT) - 1.5f) * 540.f};
    };
    std::vector<std::array<float, 4>> positions(size_t{WIDTH} * HEIGHT, {0.f, WALL_HEIGHT, 0.f, EVERYWHERE});
    std::vector<std::array<float, 4>> normals(positions.size(), {0.f, -1.f, 0.f, 0.f});
    std::vector<std::array<uint16_t, 4>> half_white(positions.size());
    for (uint32_t y = 0; y < HEIGHT; ++y) {
      for (uint32_t x = 0; x < WIDTH; ++x) {
        const size_t index = (size_t{y} * WIDTH) + x;
        if (x >= WIDTH / 2) half_white[index] = {0x3C00, 0x3C00, 0x3C00, 0x3C00};
        if (y < HEIGHT / 2) continue;
        const auto [across, along] = floor_place(x, y);
        const Vec3 to_camera = {camera.x - across, camera.y, camera.z - along};
        positions[index] = {across, 0.f, along, static_cast<float>(std::sqrt(Dot(to_camera, to_camera)))};
        normals[index] = {0.f, 1.f, 0.f, 0.f};
      }
    }
    const auto filled = [&](DXGI_FORMAT format, const auto& texels, uint32_t width = WIDTH, uint32_t height = HEIGHT) {
      ComPtr<ID3D12Resource> made = texture(width, height, format);
      fill(made.Get(), texels.data(), sizeof(texels[0]));
      return made;
    };
    const auto positions_texture = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, positions);
    const auto normals_texture = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, normals);
    const auto rough_floor = filled(DXGI_FORMAT_R32_FLOAT, std::vector<float>(positions.size(), 0.3f));
    // A flame's picture whole, half of it and none [Quake II RTX: 1 - smoothstep(0.16, 0.2, roughness)].
    const auto smooth_floor = filled(DXGI_FORMAT_R32_FLOAT, std::vector<float>(positions.size(), 0.1f));
    const auto half_floor = filled(DXGI_FORMAT_R32_FLOAT, std::vector<float>(positions.size(), 0.18f));
    const auto rougher_floor = filled(DXGI_FORMAT_R32_FLOAT, std::vector<float>(positions.size(), 0.35f));  // a lobe the reuse takes
    const auto white_texture = filled(DXGI_FORMAT_R16G16B16A16_FLOAT, std::vector<std::array<uint16_t, 4>>(positions.size(), {0x3C00, 0x3C00, 0x3C00, 0x3C00}));
    const auto half_white_texture = filled(DXGI_FORMAT_R16G16B16A16_FLOAT, half_white);
    CHECK(execute());
    // The sun texture: straight up, dark; the camera; the fog (rt_leg_fog.hlsli): at once as thick as can be, blended by half.
    std::vector<std::array<float, 4>> sun(16);
    sun[0] = {0.f, 1.f, 0.f, 0.f};
    sun[1] = {static_cast<float>(camera.x), static_cast<float>(camera.y), static_cast<float>(camera.z), 1.f};
    const auto clear_sun = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, sun, 16, 1);
    sun[9] = {0.4f, 0.4f, 0.4f, 1.f};
    sun[10] = {1.f, 0.f, 0.f, 1.0e6f};
    sun[11] = {0.f, 0.f, 0.f, 0.5f};
    sun[13] = {0.f, 0.f, 1.f, 1.f};
    const auto fog_sun = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, sun, 16, 1);
    namespace lobe_weight = twattila::dlaa_helper::lobe_weight;
    const auto table_texture = texture(lobe_weight::SIZE, lobe_weight::SIZE, DXGI_FORMAT_R16G16_UNORM);
    fill(table_texture.Get(), lobe_weight::TEXELS.data(), 4);
    CHECK(execute());
    // The environment: a cube of 0.2.
    ComPtr<ID3D12Resource> cube;
    {
      const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
      const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = 4, .Height = 4, .DepthOrArraySize = 6, .MipLevels = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                        .SampleDesc = {.Count = 1}, .Flags = D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS};
      CHECK(SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&cube))));
      for (UINT face = 0; face < 6; ++face) {
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
        uint64_t total = 0;
        device->GetCopyableFootprints(&desc, face, 1, 0, &footprint, nullptr, nullptr, &total);
        staging.push_back(upload(std::vector<float>(total / 4, static_cast<float>(ENVIRONMENT)).data(), total));
        const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = cube.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = face};
        const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = staging.back().Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
        list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
      }
      CHECK(execute());
    }
    // The wall over x > 0 alone, and all over; each with one card 20 m up, whose picture is white and blocks 6 / 11: what it blocks 0.6,
    // what glows in it 0.5. A ray under the wall and its mirror picture across x = 0 are as likely: half of them all meet it.
    struct Smoked {
      Scene solids;
      tw_test::SmokeScene smoke;
    };
    const auto smoked = [&](bool half, float own_light = 1.f, bool under_floor = false) {
      std::vector<std::array<float, 3>> wall;
      quad(&wall, {half ? 5000.0 : 0.0, under_floor ? -WALL_HEIGHT : WALL_HEIGHT, 0.0}, {half ? 5000.0 : 10000.0, 0.0, 0.0}, {0.0, 0.0, 10000.0});
      const tw_test::SmokeCard card = {.middle = {0.f, 0.5f * WALL_HEIGHT, 0.f}, .side = {9000.f, 0.f, 0.f}, .up = {0.f, 0.f, 9000.f}, .opacity = 1.1f, .own_light = own_light, .glow = 1.f, .picture = 1u};
      Smoked made = {.solids = build_scene(wall)};
      made.smoke = tw_test::MakeSmokeScene(
          device.Get(), list.Get(), wall, {&card, 1}, {0.f, 1.f, 0.f}, upload,
          [&](uint64_t size, bool structure) {
            return buffer(size, D3D12_HEAP_TYPE_DEFAULT, structure ? D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE : D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                          D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
          },
          execute);
      return made;
    };
    const Smoked half_wall = smoked(true);
    const Smoked whole_wall = smoked(false, 2.f);  // as bright as the lit wall it would hide a light reused without it: 0.4 x 1 + 0.6 = 1
    const Smoked flame_wall = smoked(false, 40.f);
    const Smoked no_wall = smoked(false, 1.f, true);  // under the floor, which every ray leaves upward
    const double FLAME = std::exp2(21.0 / 4.0);  // 40 in the words' steps
    const std::vector<tw_test::Planted> always = {{"rt_path.hlsli", "waves ? 1.f : 1.f - smoothstep(0.16f, 0.2f, sqrt(alpha))", "1.f"}};
    // A flame that still covers what it no longer lights.
    const std::vector<tw_test::Planted> dark_flame = {{"rt_smoke_rays.hlsli", "if (flame && flames <= 0.f) continue;", ""},
                                                      {"rt_smoke_rays.hlsli", "      shown *= flames;\n", ""},
                                                      {"rt_smoke_rays.hlsli", "SmokeLit(origin, direction, along, smoke, min(texel.rgb, texel.a) * weighed, glowing, density)",
                                                       "((flame ? flames : 1.f) * SmokeLit(origin, direction, along, smoke, min(texel.rgb, texel.a) * weighed, glowing, density))"}};
    const std::array<std::array<uint32_t, 4>, 2> pictures = {{{}, {0u, 0u, 1u, 1u | (1u << 16)}}};  // hit_textures.h HitTextureEntry
    const auto picture_table = upload(pictures.data(), sizeof(pictures));
    const auto picture = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, std::vector<std::array<float, 4>>{{1.f, 1.f, 1.f, 6.f / 11.f}}, 1, 1);
    const auto accumulated_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    const auto meta_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16_FLOAT);
    const auto reflection_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    const auto open_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16_FLOAT);
    const auto origins_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    const auto samples_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    const auto data_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_UINT);
    // The floor's pixels judged: 400 m either way across x = 0, 100 m along; the smoke, the wall and the picture of it go far past them.
    constexpr uint32_t LEFT = (WIDTH / 2) - 800;
    constexpr uint32_t RIGHT = (WIDTH / 2) + 800;
    constexpr uint32_t TOP = (HEIGHT * 3 / 4) - 200;
    constexpr uint32_t BOTTOM = (HEIGHT * 3 / 4) + 200;
    // ReSTIR GI's reservoirs for them, as the Light Bounce stores them: one ray with a cosine's density, the wall's light (white over x > 0, else black)
    // with what `flags` say its way did to it (PATH_REUSE_HAZE, PATH_REUSE_SMOKE), W pi over the cosine, 0 without light.
    std::mt19937 rng(2207);
    using Texel = std::array<float, 4>;
    using Words = std::array<uint32_t, 4>;
    // A line's own form of them: it changes a pixel's, given its distance from the camera, or writes it anew.
    using ReservoirForm = std::function<void(float distance, Texel* start, Texel* sample, Words* data)>;
    const auto fill_reservoirs = [&](uint32_t flags, bool fog, bool smoke, const ReservoirForm& form) {
      const auto kept = [&](double light) {
        const bool hazed = fog && (flags & PATH_REUSE_HAZE) != 0u;
        if (hazed) light = (0.5 * light) + 0.2;
        if (smoke && (flags & PATH_REUSE_SMOKE) != 0u) light = (0.4 * light) + (hazed ? 0.72 : 1.2);
        return static_cast<float>(light);
      };
      const std::array<float, 2> lights = {kept(0.0), kept(1.0)};
      std::uniform_real_distribution<double> range(0.0, 1.0);
      constexpr double START = 2.8;
      std::vector<std::array<float, 4>> origins(positions.size());
      std::vector<std::array<float, 4>> samples(positions.size());
      std::vector<std::array<uint32_t, 4>> data(positions.size());
      for (uint32_t y = TOP; y < BOTTOM; ++y) {
        for (uint32_t x = LEFT; x < RIGHT; ++x) {
          const size_t index = (size_t{y} * WIDTH) + x;
          const auto [across, along] = floor_place(x, y);
          const double across_ray = range(rng);
          const double angle = 2.0 * PI * range(rng);
          const double cosine = std::sqrt(1.0 - across_ray);
          const double reach = (WALL_HEIGHT - START) / cosine;
          const double hit_across = across + (reach * std::sqrt(across_ray) * std::cos(angle));
          const float lit = lights[(hit_across > 0.0) ? 1 : 0];
          origins[index] = {across, static_cast<float>(START), along, 1.f};
          samples[index] = {static_cast<float>(hit_across), WALL_HEIGHT, static_cast<float>(along + (reach * std::sqrt(across_ray) * std::sin(angle))), (lit > 0.f) ? static_cast<float>(PI / cosine) : 0.f};
          const uint32_t light = DirectX::PackedVector::XMConvertFloatToHalf(lit);
          data[index] = {light | (light << 16), light | (1u << 16), 0x80010000u, 0x7FFF0000u};  // M 1, the normals down and up
          if (form) form(positions[index][3], &origins[index], &samples[index], &data[index]);
        }
      }
      fill(origins_texture.Get(), origins.data(), 16);
      fill(samples_texture.Get(), samples.data(), 16);
      fill(data_texture.Get(), data.data(), 16);
      return execute();
    };
    struct SmokeRun {
      const Smoked* scene;
      uint32_t flags = 0;
      bool fog = false;
      bool smoke = true;           // smoke_store's boxes
      bool smoke_scene = true;     // false: the smoke's rays in the scene of solids
      ID3D12Resource* floor = nullptr;  // its roughness; none: 0.3, 0.35 for the reuse
      uint32_t brightness = 0;          // smoke_store's step of VFX Brightness
      ID3D12Resource* f0 = nullptr;     // PATH_REFLECT_MATERIAL's
      ReservoirForm reservoirs = nullptr;
      std::vector<uint8_t>* picture = nullptr;  // takes the last frame's reflections, the whole form's
    };
    // The mean light the composite shows on those pixels, over eight frames.
    const auto shown = [&](Pass* pass, const SmokeRun& run) {
      const bool whole = (run.flags & PATH_REFLECT_WHOLE) != 0u;
      const bool reused = (run.flags & PATH_REFLECT_REUSE) != 0u;
      std::map<std::string, ID3D12Resource*> bound = {{"scene", run.scene->solids.tlas.Get()},
                                                      {"position_pool", run.scene->smoke.position_pool.Get()},
                                                      {"records", run.scene->smoke.records.Get()},
                                                      {"uv_pool", run.scene->smoke.uv_pool.Get()},
                                                      {"hit_texture_table", picture_table.Get()},
                                                      {"hit_texture_views", picture.Get()},
                                                      {"positions", positions_texture.Get()},
                                                      {"previous_positions", positions_texture.Get()},
                                                      {"previous_color", (reused ? half_white_texture : white_texture).Get()},
                                                      {"light", half_white_texture.Get()},
                                                      {"sun", (run.fog ? fog_sun : clear_sun).Get()},
                                                      {"guide_normals", normals_texture.Get()},
                                                      {"guide_roughness", (run.floor != nullptr) ? run.floor : (reused ? rougher_floor : rough_floor).Get()},
                                                      {"environment", cube.Get()},
                                                      {"reflect_lobe_weight", table_texture.Get()},
                                                      {"surface_origins", origins_texture.Get()},
                                                      {"reuse_samples", samples_texture.Get()},
                                                      {"reuse_data", data_texture.Get()},
                                                      {"specular_accumulated", accumulated_texture.Get()},
                                                      {"specular_meta", meta_texture.Get()},
                                                      {"reflection", reflection_texture.Get()},
                                                      {"specular_open", open_texture.Get()}};
      if (run.smoke_scene) bound["smoke_scene"] = run.scene->smoke.tlas.Get();
      if (run.f0 != nullptr) bound["specular_f0_guide"] = run.f0;
      // The two builds name different ones of them.
      std::erase_if(bound, [&](const auto& each) {
        D3D12_SHADER_INPUT_BIND_DESC desc = {};
        return FAILED(pass->reflection->GetResourceBindingDescByName(each.first.c_str(), &desc));
      });
      bind_pass(pass, bound);
      constexpr uint32_t FRAMES = 8;
      Stats light;
      for (uint32_t frame = 1; frame <= FRAMES; ++frame) {
        if ((run.flags & PATH_REFLECT_REUSE) != 0u && !fill_reservoirs(run.flags, run.fog, run.smoke && run.scene != &flame_wall, run.reservoirs)) return light;
        set_uint(pass, "Settings", "width", WIDTH);
        set_uint(pass, "Settings", "height", HEIGHT);
        set_uint(pass, "Settings", "frame", frame);
        set_constant(pass, "Paths", "view_projection", view.data(), sizeof(view));
        set_constant(pass, "Paths", "previous_view_projection", view.data(), sizeof(view));
        set_uint(pass, "Paths", "path_flags", PATH_REFLECTIONS | PATH_GUIDES | PATH_HISTORY_VALID | PATH_SQUARED_LOBE | run.flags | (run.fog ? PATH_REFLECT_FOG : 0u));
        set_uint(pass, "Paths", "path_samples", 1);
        set_uint(pass, "Paths", "path_bounces", 1);
        set_uint(pass, "Paths", "bounce_width", WIDTH);
        set_uint(pass, "Paths", "bounce_height", HEIGHT);
        set_uint(pass, "Paths", "bounce_scale", 1);
        set_float(pass, "Paths", "bounce_range", 1.0e4f);
        set_float(pass, "Paths", "sky_range", 1.0e4f);
        set_float(pass, "Paths", "reflection_range", 1.0e4f);
        set_uint(pass, "Paths", "smoke_store", run.smoke ? (SMOKE_STORE_BOXES | (run.brightness << 6)) : 0u);
        if (!dispatch(pass, WIDTH, HEIGHT)) return light;
        const std::vector<uint8_t> texels = read((whole ? reflection_texture : accumulated_texture).Get(), 16);
        if (run.picture != nullptr) *run.picture = texels;
        for (uint32_t y = TOP; y < BOTTOM; ++y) {
          for (uint32_t x = LEFT; x < RIGHT; ++x) {
            std::array<float, 4> texel;
            std::memcpy(texel.data(), texels.data() + (((size_t{y} * WIDTH) + x) * 16), 16);
            light.Add(whole ? texel[1] : (double{texel[1]} * texel[3]) + (ENVIRONMENT * (1.0 - texel[3])));  // rt_reflection.hlsli RtReflection
          }
        }
      }
      return light;
    };
    const auto expect = [&](const char* name, Pass* pass, const SmokeRun& run, double expected, const char* fault = nullptr) {
      const Stats light = shown(pass, run);
      const bool close = light.count > 0.0 && std::abs((light.Mean() / expected) - 1.0) <= 0.01;
      const bool passed = light.count > 0.0 && close == (fault == nullptr);
      std::printf("%s %s%s%s%s: %.4f +- %.4f against %.4f\n", passed ? "PASS" : "FAIL", name, run.fog ? ", in fog" : "", (fault != nullptr) ? ", CONTROL " : "", (fault != nullptr) ? fault : "",
                  light.Mean(), light.Error(), expected);
      if (!passed) ++failures;
    };
    const auto build = [&](Pass* pass, const wchar_t* form, const std::vector<tw_test::Planted>& faults = {}) {
      std::vector<std::wstring> defines = {L"REFLECT"};
      if (std::wstring(form) == L"REFLECT_WHOLE_FORM") defines.emplace_back(form);
      return make_pass(L"rt_path.cs_6_5.hlsl", defines, pass, faults);
    };
    Pass share_form;
    Pass whole_form;
    CHECK(build(&share_form, L"REFLECT"));
    CHECK(build(&whole_form, L"REFLECT_WHOLE_FORM"));
    constexpr uint32_t WHOLE = PATH_REFLECT_WHOLE | PATH_REFLECT_ENVIRONMENT;
    for (Pass* pass : {&share_form, &whole_form}) {
      const uint32_t flags = (pass == &whole_form) ? WHOLE : 0u;
      const char* const name = (pass == &whole_form) ? "27 smoke in the reflections, the whole form" : "27 smoke in the reflections, the share's form";
      expect((std::string(name) + ", no smoke").c_str(), pass, {.scene = &half_wall, .flags = flags, .smoke = false}, 0.6);
      // Half the rays meet the wall (1), half the environment (0.2): x 0.4, the card's 0.6, and what glows in it as far as this roughness shows it.
      expect(name, pass, {.scene = &half_wall, .flags = flags}, 0.84);
      expect(name, pass, {.scene = &half_wall, .flags = flags, .fog = true}, 0.6);
      expect(name, pass, {.scene = &half_wall, .flags = flags, .smoke_scene = false}, 0.84, "the scene of solids asked for smoke");
      const std::string smooth = std::string(name) + ", a smooth floor";
      expect(smooth.c_str(), pass, {.scene = &half_wall, .flags = flags, .floor = smooth_floor.Get()}, 1.34);
      expect(smooth.c_str(), pass, {.scene = &half_wall, .flags = flags, .fog = true, .floor = smooth_floor.Get()}, 0.85);
      expect((std::string(name) + ", roughness 0.18").c_str(), pass, {.scene = &half_wall, .flags = flags, .floor = half_floor.Get()}, 1.09);
      // VFX Brightness 4 (its half 2,048 past 1's): both colours of the card x 4.
      expect((smooth + ", smoke four times as bright").c_str(), pass, {.scene = &half_wall, .flags = flags, .floor = smooth_floor.Get(), .brightness = 256u}, 0.24 + (1.1 * 4.0));
      // A flame: whole, half, not there.
      expect((smooth + ", a flame").c_str(), pass, {.scene = &flame_wall, .flags = flags, .floor = smooth_floor.Get()}, 0.4 + (0.6 * FLAME) + 0.5);
      expect((std::string(name) + ", roughness 0.18, a flame").c_str(), pass, {.scene = &flame_wall, .flags = flags, .floor = half_floor.Get()}, 0.7 + (0.3 * FLAME) + 0.25);
      expect((std::string(name) + ", a flame").c_str(), pass, {.scene = &flame_wall, .flags = flags}, 1.0);
      if (pass == &whole_form) {  // the same text in both forms: planted in one
        Pass faded_never;
        Pass shading_flame;
        CHECK(build(&faded_never, L"REFLECT_WHOLE_FORM", always));
        CHECK(build(&shading_flame, L"REFLECT_WHOLE_FORM", dark_flame));
        expect(name, &faded_never, {.scene = &half_wall, .flags = flags}, 0.84, "what glows whole at every roughness");
        expect((std::string(name) + ", a flame").c_str(), &shading_flame, {.scene = &flame_wall, .flags = flags}, 1.0, "a flame that shades and does not light");
      }
      Pass missed;
      CHECK(build(&missed, (pass == &whole_form) ? L"REFLECT_WHOLE_FORM" : L"REFLECT",
                  {{"rt_path.hlsli", "gathered += (material_weight * smoke) * environment_light;", "gathered += material_weight * environment_light;"},
                   {"rt_path.hlsli", "        smoke_sum += material_weight * smoke_light;\n      } else {\n        smoke_sum += weight * smoke_light;\n        smoke_covers += weight * (1.f - smoke);\n", "      } else {\n"}}));
      expect(name, &missed, {.scene = &half_wall, .flags = flags}, 0.84, "the rays that met nothing without their smoke");
    }

    // The same with NVIDIA's material.
    struct Shining {
      const char* name;
      const Smoked* scene;
      double roughness;
      uint8_t f0_code;  // F0 to the power 1 / 2.2
      double light;     // what the rays bring: their mean, for the lobe is alike on both sides of x = 0
      const char* fault;
      std::vector<tw_test::Planted> planted;
    };
    const std::string many_bounces = "  if (material && !mirror) current.rgb *= MaterialShineBounces(alpha, n_dot_v, f0);";
    const std::string adds_smoke = "  if (lobe > 0.f && (smoke_covers > 0.f || any(smoke_sum > 0.f))) {";
    const std::array<Shining, 2> shining = {{
        {.name = "27 smoke and NVIDIA's material, stone", .scene = &half_wall, .roughness = 0.3, .f0_code = 59, .light = 0.84,
         .fault = "the smoke of the rays that met nothing by the lobe's weight alone",
         .planted = {{"rt_path.hlsli", "smoke_sum += material_weight * smoke_light;", "smoke_sum += weight * smoke_light;"}}},
        {.name = "27 smoke and NVIDIA's material, rough metal under smoke alone", .scene = &no_wall, .roughness = 1.0, .f0_code = 243, .light = (0.4 * ENVIRONMENT) + 0.6,
         .fault = "the many bounces before the smoke",
         .planted = {{"rt_path.hlsli", many_bounces, ""}, {"rt_path.hlsli", adds_smoke, many_bounces + "\n" + adds_smoke}}},
    }};
    for (const Shining& at : shining) {
      // Part 26's sum. The pixels' views differ by 0.04 in n.v: the mean over them by Gauss's two points each way, the two beside x = 0 alike.
      const double f0 = std::pow(at.f0_code / 255.0, 2.2);
      const double far_end = std::min(1.0, 50.0 * f0);
      double share = 0.0;
      for (const double along : {-100.0 / std::sqrt(3.0), 100.0 / std::sqrt(3.0)}) {
        const double n_dot_v = camera.y / std::hypot(400.0 / std::sqrt(3.0), camera.y, camera.z - along);
        const Vec3 local = {std::sqrt(1.0 - (n_dot_v * n_dot_v)), 0.0, n_dot_v};
        const double alpha = ReflectAlpha(at.roughness, true);
        const auto draws = cap_draws(alpha, n_dot_v, false, [&](const Vec3& l) { return std::pow(1.0 - std::sqrt(0.5 * (1.0 + Dot(local, l))), 5.0); });
        const double lost = std::lerp(0.2 * alpha, (0.32 * alpha) + (1.94 * alpha * alpha), n_dot_v);
        share += 0.5 * ((f0 * draws[3]) + ((far_end - f0) * draws[4])) * (1.0 + (f0 * lost));
      }
      const auto f0_texture = filled(DXGI_FORMAT_R8G8B8A8_UNORM, std::vector<std::array<uint8_t, 4>>(positions.size(), {at.f0_code, at.f0_code, at.f0_code, 0}));
      const auto floor_texture = filled(DXGI_FORMAT_R32_FLOAT, std::vector<float>(positions.size(), static_cast<float>(at.roughness)));
      CHECK(execute());
      const SmokeRun run = {.scene = at.scene, .flags = WHOLE | PATH_REFLECT_MATERIAL, .floor = floor_texture.Get(), .f0 = f0_texture.Get()};
      Pass planted;
      CHECK(build(&planted, L"REFLECT_WHOLE_FORM", at.planted));
      expect(at.name, &whole_form, run, at.light * share);
      expect(at.name, &planted, run, at.light * share, at.fault);
    }

    const std::vector<tw_test::Planted> not_kept = {
        {"rt_path.hlsli", "if ((held & PATH_REUSE_SMOKE) == 0u) reused_light = ThroughSmoke(reused_light, origin, to_hit / hit_distance, hit_distance);", ""}};
    constexpr uint32_t REUSE = WHOLE | PATH_REFLECT_REUSE | PATH_LIGHT | PATH_LIGHT_FINAL;
    const char* const reuse_name = "28 smoke in Reflection Reuse";
    Pass whole_not_kept;
    CHECK(build(&whole_not_kept, L"REFLECT_WHOLE_FORM", not_kept));
    // The reservoirs' light by what it has of its way: nothing (the unified mode's), the smoke (a Light Bounce without haze), both; each read again and
    // as it is stored.
    constexpr uint32_t STORED = WHOLE | PATH_REFLECT_REUSE;
    for (const uint32_t way : {0u, PATH_REUSE_SMOKE, PATH_REUSE_SMOKE | PATH_REUSE_HAZE}) {
      for (const uint32_t flags : {REUSE, STORED}) {
        const std::string name = std::string(reuse_name) + ", light " + ((way == 0u) ? "clear" : (way == PATH_REUSE_SMOKE) ? "with its smoke" : "with its whole way") + ((flags == STORED) ? ", as stored" : ", read again");
        for (const bool fog : {false, true}) expect(name.c_str(), &whole_form, {.scene = &whole_wall, .flags = flags | way, .fog = fog}, fog ? 0.9 : 1.4);
      }
    }
    expect(reuse_name, &whole_not_kept, {.scene = &whole_wall, .flags = REUSE}, 1.4, "the light read again without its smoke");
    // Reservoirs of a Light Bounce without haze before a wall without smoke: black there, in this request's haze not.
    const SmokeRun haze_alone = {.scene = &whole_wall, .flags = STORED | PATH_REUSE_SMOKE, .fog = true, .smoke = false};
    expect("28 haze alone in Reflection Reuse, light without it", &whole_form, haze_alone, 0.45);
    // The same with reservoirs that hold the haze: a black hit is in them too, so its ray gives its share away.
    const SmokeRun haze_held = {.scene = &whole_wall, .flags = STORED | PATH_REUSE_SMOKE | PATH_REUSE_HAZE, .fog = true, .smoke = false};
    expect("28 haze alone in Reflection Reuse, light with it", &whole_form, haze_held, 0.45);
    Pass support_by_smoke;
    CHECK(build(&support_by_smoke, L"REFLECT_WHOLE_FORM", {{"rt_path.hlsli", "Luminance(((path_flags & PATH_REUSE_HAZE) != 0u) ? shown_light : (((path_flags & PATH_REUSE_SMOKE) != 0u) ? sample_light * smoke + smoke_light : sample_light)) > 0.f", "Luminance(((path_flags & PATH_REUSE_SMOKE) != 0u) ? sample_light * smoke + smoke_light : sample_light) > 0.f"}}));
    expect("28 haze alone in Reflection Reuse, light with it", &support_by_smoke, haze_held, 0.45, "a black hit's haze counted twice");
    Pass way_again;
    Pass haze_left_out;
    Pass support_by_shown;
    CHECK(build(&way_again, L"REFLECT_WHOLE_FORM", {{"rt_path.hlsli", "uint held = path_flags & (PATH_REUSE_SMOKE | PATH_REUSE_HAZE);", "uint held = 0u;"}}));
    CHECK(build(&haze_left_out, L"REFLECT_WHOLE_FORM", {{"rt_path.hlsli", "if ((held & PATH_REUSE_HAZE) == 0u) reused_light = ThroughFog(reused_light, origin, hit);", ""}}));
    CHECK(build(&support_by_shown, L"REFLECT_WHOLE_FORM", {{"rt_path.hlsli", "Luminance(((path_flags & PATH_REUSE_HAZE) != 0u) ? shown_light : (((path_flags & PATH_REUSE_SMOKE) != 0u) ? sample_light * smoke + smoke_light : sample_light)) > 0.f", "Luminance(shown_light) > 0.f"}}));
    expect(reuse_name, &way_again, {.scene = &whole_wall, .flags = STORED | PATH_REUSE_SMOKE | PATH_REUSE_HAZE}, 1.4, "the way laid on again");
    Pass read_again_kept;
    CHECK(build(&read_again_kept, L"REFLECT_WHOLE_FORM", {{"rt_path.hlsli", "          held = 0u;\n", ""}}));
    expect(reuse_name, &read_again_kept, {.scene = &whole_wall, .flags = REUSE | PATH_REUSE_SMOKE | PATH_REUSE_HAZE}, 1.4, "a light read again taken for one that has its way");
    expect(reuse_name, &haze_left_out, {.scene = &whole_wall, .flags = STORED | PATH_REUSE_SMOKE, .fog = true}, 0.9, "the haze a light has not left out");
    expect(reuse_name, &support_by_shown, {.scene = &whole_wall, .flags = STORED}, 1.4, "a black hit's share given away behind smoke");
    expect("28 haze alone in Reflection Reuse, light without it", &support_by_shown, haze_alone, 0.45, "a black hit's share given away behind haze");
    // The reservoir's way to the pixel (ReuseJacobian), the only holder of it for the reflections.
    {
      const std::vector<tw_test::Planted> both_sides = {{"rt_path.hlsli",
                                                         "  return saturate(dot(other.hit_normal, normalize(to_here))) * dot(to_other, to_other)\n"
                                                         "         / max(saturate(dot(other.hit_normal, normalize(to_other))) * dot(to_here, to_here), 9.998409e-9f);",
                                                         "  return abs(dot(other.hit_normal, normalize(to_here))) * dot(to_other, to_other)\n"
                                                         "         / max(abs(dot(other.hit_normal, normalize(to_other))) * dot(to_here, to_here), 9.998409e-9f);"}};
      Pass both_sides_lit;
      Pass no_jacobian;
      CHECK(build(&both_sides_lit, L"REFLECT_WHOLE_FORM", both_sides));
      CHECK(make_pass(L"rt_path.cs_6_5.hlsl", {L"REFLECT", L"REFLECT_WHOLE_FORM", L"MUTANT_REFLECT_REUSE_NO_JACOBIAN"}, &no_jacobian));
      // A sample whose surface turns its back brings nothing: the picture of reservoirs of weight 0, all else in them the same, bit for bit.
      const ReservoirForm as_filled = [](float, Texel*, Texel*, Words*) {};
      const ReservoirForm no_weight = [](float, Texel*, Texel* sample, Words*) { (*sample)[3] = 0.f; };
      const ReservoirForm back = [](float, Texel*, Texel*, Words* data) { (*data)[2] = 0x7FFF0000u; };
      const auto picture_of = [&](Pass* pass, const ReservoirForm& form) {
        std::vector<uint8_t> picture;
        rng.seed(2207);
        shown(pass, {.scene = &whole_wall, .flags = REUSE, .smoke = false, .reservoirs = form, .picture = &picture});
        return picture;
      };
      for (Pass* pass : {&whole_form, &both_sides_lit}) {
        const bool planted = pass == &both_sides_lit;
        const std::vector<uint8_t> none = picture_of(pass, no_weight);
        const std::vector<uint8_t> faced = picture_of(pass, as_filled);
        const std::vector<uint8_t> turned = picture_of(pass, back);
        const auto other_pixels = [&](const std::vector<uint8_t>& picture) {
          size_t pixels = 0;
          for (size_t at = 0; at + 16 <= std::min(none.size(), picture.size()); at += 16) pixels += (std::memcmp(none.data() + at, picture.data() + at, 16) != 0) ? 1 : 0;
          return pixels;
        };
        const size_t lit = other_pixels(faced);
        const size_t lit_from_behind = other_pixels(turned);
        const bool passed = !none.empty() && lit > size_t{RIGHT - LEFT} * (BOTTOM - TOP) / 4 && (lit_from_behind == 0) == !planted;
        std::printf("%s 28 a sample's back in Reflection Reuse%s: %zu pixels other than without a sample (0), %zu by its face\n", passed ? "PASS" : "FAIL",
                    planted ? ", CONTROL both sides of it lit" : "", lit_from_behind, lit);
        if (!passed) ++failures;
      }
      // Reservoirs of a ray that started 1 m beside the pixel's own start, their sample 2 m off toward the floor's mirror direction, facing down:
      // their light over the same reservoirs' with the pixel's start is the Jacobian, (cosine here / 2^2) / (cosine there / (2^2 + 1^2)).
      const auto from_start = [](float beside, float weight) {
        return ReservoirForm([=](float distance, Texel* start, Texel* sample, Words* data) {
          const float height = 0.0029994224f + (0.001f * distance);  // rt_scene.hlsli SurfaceOffset
          const float half_way = 2.f * std::sqrt(0.5f);
          (*start)[1] = height;
          *sample = {(*start)[0], height + half_way, (*start)[2] + half_way, weight};
          (*start)[0] += beside;
          *data = {0x3C003C00u, 0x3C00u | (1u << 16), 0x80010000u, 0x7FFF0000u};
        });
      };
      const double known = std::sqrt(0.5) / 4.0 / ((2.0 * std::sqrt(0.5) / std::sqrt(5.0)) / 5.0);
      for (Pass* pass : {&whole_form, &no_jacobian}) {
        const bool planted = pass == &no_jacobian;
        // Their stored light, no environment: the rays, under no wall, bring nothing.
        const auto light_of = [&](float beside, float weight) {
          return shown(pass, {.scene = &no_wall, .flags = PATH_REFLECT_WHOLE | PATH_REFLECT_REUSE | PATH_LIGHT, .smoke = false, .reservoirs = from_start(beside, weight)}).Mean();
        };
        const double none = light_of(0.f, 0.f);
        const double here = light_of(0.f, 1.f) - none;
        const double beside = light_of(1.f, 1.f) - none;
        const bool close = here > 0.0 && std::abs((beside / here / known) - 1.0) <= 0.01;
        const bool passed = here > 0.0 && close == !planted;
        std::printf("%s 28 a sample from 1 m beside in Reflection Reuse%s: its light x %.4f, by its solid angles x %.4f (%.4g with the pixel's own start, %.4g without a sample)\n",
                    passed ? "PASS" : "FAIL", planted ? ", CONTROL no Jacobian" : "", beside / here, known, here, none);
        if (!passed) ++failures;
      }
    }
    // No flame where a reservoir's light goes, neither its light nor its shade: the wall, half of it black, as without smoke.
    expect("28 a flame in Reflection Reuse", &whole_form, {.scene = &flame_wall, .flags = REUSE | PATH_REUSE_SMOKE | PATH_REUSE_HAZE}, 0.5);
  }

  // 35. The reflections past the player's limit (rt_path.hlsli PastShineLimit, `past`; rt_ground.cs_5_0.hlsl): half a metre of ground, or of a wall,
  // seen at 45 degrees from 14 m.
  if (asked_for({35})) {
    constexpr uint32_t PATH_REFLECTIONS = 2u;
    constexpr uint32_t PATH_GUIDES = 64u;
    constexpr uint32_t PATH_RAW = 512u;
    constexpr uint32_t PATH_REFLECT_WHOLE = 2048u;
    constexpr uint32_t PATH_REFLECT_ENVIRONMENT = 65536u;
    constexpr uint32_t PATH_REFLECT_MATERIAL = 134217728u;
    constexpr uint32_t PATH_NRD = 268435456u;
    constexpr uint32_t PATH_SQUARED_LOBE = 536870912u;
    constexpr uint32_t LIGHTS_WATER_LOBE = 1u << 26;
    constexpr float SKY_HIT_DISTANCE = 65504.f;
    constexpr double SPACING = 0.5 / WIDTH;
    const Vec3 camera = {0.0, 10.0, -10.0};
    const float axis = static_cast<float>(std::sqrt(0.5));
    // Rows: right, up, 1, forward.
    const std::array<std::array<float, 4>, 4> view = {{{1.f, 0.f, 0.f, 0.f}, {0.f, axis, axis, 0.f}, {0.f, 0.f, 0.f, 1.f}, {0.f, -axis, axis, 20.f * axis}}};
    const auto filled = [&](DXGI_FORMAT format, const auto& texels, uint32_t width = WIDTH, uint32_t height = HEIGHT) {
      ComPtr<ID3D12Resource> made = texture(width, height, format);
      fill(made.Get(), texels.data(), sizeof(texels[0]));
      return made;
    };
    // By columns alike: what `value`(x) gives.
    const auto columns = [&](DXGI_FORMAT format, const auto& value) {
      std::vector<decltype(value(0u))> texels(size_t{WIDTH} * HEIGHT);
      for (size_t index = 0; index < texels.size(); ++index) texels[index] = value(static_cast<uint32_t>(index % WIDTH));
      return filled(format, texels);
    };
    // [the ground, the wall, the ground as a depth gives a drawn place: 10 um under its triangle, about one step of a 24-bit depth]
    std::array<ComPtr<ID3D12Resource>, 3> places;
    for (size_t kind = 0; kind < places.size(); ++kind) {
      const bool wall = kind == 1;
      std::vector<std::array<float, 4>> texels(size_t{WIDTH} * HEIGHT);
      for (uint32_t y = 0; y < HEIGHT; ++y) {
        for (uint32_t x = 0; x < WIDTH; ++x) {
          const double across = (x - (WIDTH - 1) * 0.5) * SPACING;
          const double up_picture = ((HEIGHT - 1) * 0.5 - y) * SPACING;
          const Vec3 at = wall ? Vec3{across, up_picture, 0.0} : Vec3{across, (kind == 2) ? -1e-5 : 0.0, up_picture};
          const Vec3 to_camera = {camera.x - at.x, camera.y - at.y, camera.z - at.z};
          texels[size_t{y} * WIDTH + x] = {static_cast<float>(at.x), static_cast<float>(at.y), static_cast<float>(at.z), static_cast<float>(std::sqrt(Dot(to_camera, to_camera)))};
        }
      }
      places[kind] = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, texels);
      CHECK(execute());
    }
    const auto ground_normals = columns(DXGI_FORMAT_R32G32B32A32_FLOAT, [](uint32_t) { return std::array{0.f, 1.f, 0.f, 0.f}; });
    const auto wall_normals = columns(DXGI_FORMAT_R32G32B32A32_FLOAT, [](uint32_t) { return std::array{0.f, 0.f, -1.f, 0.f}; });
    const auto drawn_ground = columns(DXGI_FORMAT_R32_UINT, [](uint32_t) { return tw_test::DrawnNormal({0.0, 1.0, 0.0}, false); });
    CHECK(execute());
    std::vector<std::array<float, 4>> sun(16);
    sun[0] = {0.f, 1.f, 0.f, 0.f};
    sun[1] = {static_cast<float>(camera.x), static_cast<float>(camera.y), static_cast<float>(camera.z), 1.f};
    const auto no_ground = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, sun, 16, 1);
    namespace lobe_weight = twattila::dlaa_helper::lobe_weight;
    const auto table_texture = texture(lobe_weight::SIZE, lobe_weight::SIZE, DXGI_FORMAT_R16G16_UNORM);
    fill(table_texture.Get(), lobe_weight::TEXELS.data(), 4);
    CHECK(execute());
    // An even sky of one colour.
    const auto sky_of = [&](const std::array<float, 4>& colour) {
      const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
      const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = 4, .Height = 4, .DepthOrArraySize = 6, .MipLevels = 1, .Format = DXGI_FORMAT_R32G32B32A32_FLOAT,
                                        .SampleDesc = {.Count = 1}, .Flags = D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS};
      ComPtr<ID3D12Resource> cube;
      device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&cube));
      for (UINT face = 0; face < 6; ++face) {
        D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
        uint64_t total = 0;
        device->GetCopyableFootprints(&desc, face, 1, 0, &footprint, nullptr, nullptr, &total);
        std::vector<float> texels(total / 4);
        for (size_t index = 0; index < texels.size(); ++index) texels[index] = colour[index % 4];
        staging.push_back(upload(texels.data(), total));
        const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = cube.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = face};
        const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = staging.back().Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
        list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
      }
      execute();
      return cube;
    };
    const auto white_sky = sky_of({1.f, 1.f, 1.f, 0.f});
    const auto blue_sky = sky_of({0.f, 0.f, 1.f, 0.f});
    // The ground alone; closed in; an endless wall 4 m and 40 m beside it; the wall itself alone.
    std::vector<std::array<float, 3>> ground;
    quad(&ground, {0.0, 0.0, 0.0}, {5000.0, 0.0, 0.0}, {0.0, 0.0, 5000.0});
    const auto with_quads = [&](std::vector<std::array<float, 3>> triangles, const std::vector<std::array<Vec3, 3>>& quads) {
      for (const auto& [centre, u, v] : quads) quad(&triangles, centre, u, v);
      return build_scene(triangles);
    };
    const Scene open_scene = build_scene(ground);
    const Scene closed_scene = with_quads(ground, {{{{0.0, 1.0, 0.0}, {3.0, 0.0, 0.0}, {0.0, 0.0, 3.0}}},
                                                   {{{2.0, 0.5, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 3.0}}},
                                                   {{{-2.0, 0.5, 0.0}, {0.0, 1.0, 0.0}, {0.0, 0.0, 3.0}}},
                                                   {{{0.0, 0.5, 2.0}, {0.0, 1.0, 0.0}, {3.0, 0.0, 0.0}}},
                                                   {{{0.0, 0.5, -2.0}, {0.0, 1.0, 0.0}, {3.0, 0.0, 0.0}}}});
    const Scene near_wall = with_quads(ground, {{{{4.0, 2500.0, 0.0}, {0.0, 2500.0, 0.0}, {0.0, 0.0, 5000.0}}}});
    const Scene far_wall = with_quads(ground, {{{{40.0, 2500.0, 0.0}, {0.0, 2500.0, 0.0}, {0.0, 0.0, 5000.0}}}});
    const Scene wall_alone = with_quads({}, {{{{0.0, 0.0, 0.0}, {5000.0, 0.0, 0.0}, {0.0, 5000.0, 0.0}}}});
    const auto light_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    const auto distance_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32_FLOAT);
    const auto nrd_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
    const auto open_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16_FLOAT);
    struct LimitRun {
      const Scene* scene;
      ID3D12Resource* roughness;
      float limit = 0.f;
      uint32_t frame = 1;
      ID3D12Resource* f0 = nullptr;  // none: without NVIDIA's material
      ID3D12Resource* normals = nullptr;  // none: the ground's, or the wall's
      ID3D12Resource* words = nullptr;    // a river's waves
      ID3D12Resource* sun = nullptr;      // none: without the ground's colour
      ID3D12Resource* sky = nullptr;      // none: white
      bool wall = false;
      bool drawn = false;                 // the ground's triangle is known: its rays leave from the drawn place
      bool nrd = false;                   // for REBLUR, else for Ray Reconstruction
    };
    struct Shown {
      std::vector<std::array<float, 4>> light;
      std::vector<float> distance;                // Ray Reconstruction's
      std::vector<std::array<float, 4>> nrd;
      std::vector<uint8_t> open;
    };
    const auto shown = [&](Pass* pass, const LimitRun& run) {
      std::map<std::string, ID3D12Resource*> bound = {{"scene", run.scene->tlas.Get()},
                                                      {"position_pool", run.scene->vertices.Get()},
                                                      {"positions", places[run.wall ? 1 : (run.drawn ? 2 : 0)].Get()},
                                                      {"sun", (run.sun != nullptr) ? run.sun : no_ground.Get()},
                                                      {"guide_normals", (run.normals != nullptr) ? run.normals : (run.wall ? wall_normals : ground_normals).Get()},
                                                      {"guide_roughness", run.roughness},
                                                      {"environment", (run.sky != nullptr) ? run.sky : white_sky.Get()},
                                                      {"reflect_lobe_weight", table_texture.Get()},
                                                      {"specular_hit_distance", distance_texture.Get()},
                                                      {"nrd_reflection", nrd_texture.Get()},
                                                      {"reflection", light_texture.Get()},
                                                      {"specular_open", open_texture.Get()}};
      if (run.f0 != nullptr) bound["specular_f0_guide"] = run.f0;
      if (run.drawn) bound["geo_normals"] = drawn_ground.Get();
      if (run.words != nullptr) bound["water_lobe"] = run.words;
      bind_pass(pass, bound);
      set_uint(pass, "Settings", "width", WIDTH);
      set_uint(pass, "Settings", "height", HEIGHT);
      set_uint(pass, "Settings", "frame", run.frame);
      set_constant(pass, "Paths", "view_projection", view.data(), sizeof(view));
      set_uint(pass, "Paths", "path_flags", PATH_GUIDES | PATH_REFLECTIONS | PATH_REFLECT_WHOLE | PATH_REFLECT_ENVIRONMENT | PATH_SQUARED_LOBE | (run.nrd ? PATH_NRD : PATH_RAW)
                                                | ((run.f0 != nullptr) ? PATH_REFLECT_MATERIAL : 0u));
      set_uint(pass, "Paths", "lights_in_bounce", (run.words != nullptr) ? LIGHTS_WATER_LOBE : 0u);
      set_uint(pass, "Paths", "path_samples", 1);
      set_float(pass, "Paths", "bounce_range", 1.0e4f);
      set_float(pass, "Paths", "reflection_range", 50.f);
      set_float(pass, "Paths", "reflection_limit", run.limit);
      Shown out;
      if (!dispatch(pass, WIDTH, HEIGHT)) return out;
      const auto take = [&](ID3D12Resource* source, auto* texels) {
        const std::vector<uint8_t> bytes = read(source, sizeof((*texels)[0]));
        texels->resize(bytes.size() / sizeof((*texels)[0]));
        std::memcpy(texels->data(), bytes.data(), bytes.size());
      };
      take(light_texture.Get(), &out.light);
      take(distance_texture.Get(), &out.distance);
      take(nrd_texture.Get(), &out.nrd);
      out.open = read(open_texture.Get(), 2);
      return out;
    };
    const auto told = [&](bool passed, const std::string& line) {
      std::printf("%s 35 %s\n", passed ? "PASS" : "FAIL", line.c_str());
      if (!passed) ++failures;
    };
    const auto number = [](double value) {
      std::array<char, 32> text = {};
      std::snprintf(text.data(), text.size(), "%.5f", value);
      return std::string(text.data());
    };
    const auto build = [&](Pass* pass, const std::vector<Edit>& edits = {}) {
      return make_pass(L"rt_path.cs_6_5.hlsl", {L"REFLECT", L"REFLECT_ONE_SAMPLE", L"REFLECT_WHOLE_FORM"}, pass, edits.empty() ? Fault() : Fault(edits));
    };
    const std::string past_line = "const bool past = !served && whole && traced && !waves && !mirror && f0_texel.a < 0.5f && PastShineLimit(id, saturate(raw_roughness));";
    const std::string ray_line = "!OCCLUDED_KIND_A_FROM(origin, around, ray_begin, reflection_range, SceneRays())) {\n        float3 open_light";
    Pass limited;
    Pass without;  // no such code
    CHECK(build(&limited));
    CHECK(build(&without, {{past_line, "const bool past = false;"}}));

    // L1: which pixels it touches. Eight strips: a mirror, .1, .4, .49, and past the limit of .6: water, waves, a surface marked as not shining, stone.
    {
      constexpr std::array<float, 8> ROUGHNESS = {0.f, 0.1f, 0.4f, 0.49f, 0.9f, 0.9f, 0.9f, 0.9f};
      const auto strip = [](uint32_t x) { return std::min(x / (WIDTH / 8), 7u); };
      const auto roughness = columns(DXGI_FORMAT_R32_FLOAT, [&](uint32_t x) { return ROUGHNESS[strip(x)]; });
      const auto f0 = columns(DXGI_FORMAT_R8G8B8A8_UNORM, [&](uint32_t x) { return std::array<uint8_t, 4>{59, 59, 59, static_cast<uint8_t>((strip(x) == 4) ? 255 : 0)}; });
      const auto normals = columns(DXGI_FORMAT_R32G32B32A32_FLOAT, [&](uint32_t x) { return std::array{0.f, 1.f, 0.f, (strip(x) == 6) ? 8.f : 0.f}; });
      const auto words = columns(DXGI_FORMAT_R32G32_UINT, [&](uint32_t x) { return (strip(x) == 5) ? pack({0.0, 0.0}, 0.1, 0.1, 0.0) : std::array{0u, 0u}; });
      CHECK(execute());
      struct Arm {
        const char* fault;
        std::vector<Edit> edits;
      };
      const std::vector<Arm> arms = {{nullptr, {}},
                                     {"the fade asked under its band", {{"smoothstep(reflection_limit - 0.1f, reflection_limit, linear_roughness)", "smoothstep(reflection_limit - 0.3f, reflection_limit, linear_roughness)"}}},
                                     {"water asked", {{"&& !mirror && f0_texel.a < 0.5f && PastShineLimit(", "&& !mirror && PastShineLimit("}}},
                                     {"a river's waves asked", {{"whole && traced && !waves && !mirror && f0_texel.a", "whole && traced && !mirror && f0_texel.a"}}}};
      for (const Arm& arm : arms) {
        Pass planted;
        if (arm.fault != nullptr) CHECK(build(&planted, arm.edits));
        std::array<size_t, 8> moved = {};
        size_t moved_at_none = 0;
        for (uint32_t frame = 1; frame <= 2; ++frame) {
          const LimitRun run = {.scene = &near_wall, .roughness = roughness.Get(), .frame = frame, .f0 = f0.Get(), .normals = normals.Get(), .words = words.Get()};
          LimitRun limit = run;
          limit.limit = 0.6f;
          const Shown before = shown(&without, run);
          const auto differs = [&](const Shown& now, size_t index) {
            return std::memcmp(&before.light[index], &now.light[index], 16) != 0 || std::memcmp(&before.distance[index], &now.distance[index], 4) != 0
                   || std::memcmp(before.open.data() + index * 2, now.open.data() + index * 2, 2) != 0;
          };
          const Shown now = shown((arm.fault != nullptr) ? &planted : &limited, limit);
          const Shown none = shown((arm.fault != nullptr) ? &planted : &limited, run);
          for (size_t index = 0; index < before.light.size(); ++index) {
            moved[strip(index % WIDTH)] += differs(now, index) ? 1 : 0;
            moved_at_none += differs(none, index) ? 1 : 0;
          }
        }
        size_t wrong = moved_at_none;
        for (size_t index = 0; index < 7; ++index) wrong += moved[index];
        const bool holds = wrong == 0 && moved[7] > size_t{WIDTH} / 8 * HEIGHT;  // half of the stone's two frames
        std::string line = "L1 pixels moved by a limit of .6";
        for (const size_t count : moved) line += " " + std::to_string(count);
        told(holds == (arm.fault == nullptr), line + ", without a limit " + std::to_string(moved_at_none) + ((arm.fault != nullptr) ? std::string(", CONTROL ") + arm.fault : ""));
      }
    }

    // L2: the roughness from 0 to 1 across the picture, in 240 groups of columns: the share of pixels past the limit, and the light between
    // the two ways'. Of the pixels whose own ray meets the wall: one sent it where the hit distance is the one without a limit. A ray into the sky and
    // one that was not sent have the same distance under a roughness of .25, and a draw that fell under the ground has none.
    {
      const auto ramp = columns(DXGI_FORMAT_R32_FLOAT, [](uint32_t x) { return (x + 0.5f) / WIDTH; });
      CHECK(execute());
      constexpr size_t GROUPS = 240;
      constexpr uint32_t FRAMES = 8;
      Pass hard;
      CHECK(build(&hard, {{"Random(uint4(pixel, frame, DIM_SHINE_LIMIT)) < smoothstep(reflection_limit - 0.1f, reflection_limit, linear_roughness)", "linear_roughness >= reflection_limit - 0.05f"}}));
      const auto ramp_run = [&](Pass* pass, float limit, std::vector<Stats>* light, std::vector<Stats>* past_share, const std::vector<Shown>* own) {
        std::vector<Shown> kept;
        for (uint32_t frame = 1; frame <= FRAMES; ++frame) {
          Shown out = shown(pass, {.scene = &near_wall, .roughness = ramp.Get(), .limit = limit, .frame = frame});
          for (size_t index = 0; index < out.light.size(); ++index) {
            const size_t group = (index % WIDTH) * GROUPS / WIDTH;
            (*light)[group].Add(out.light[index][1]);
            if (own == nullptr) continue;
            const float own_distance = (*own)[frame - 1].distance[index];
            if (own_distance > 0.f && own_distance < SKY_HIT_DISTANCE) (*past_share)[group].Add((own_distance != out.distance[index]) ? 1.0 : 0.0);
          }
          if (own == nullptr) kept.push_back(std::move(out));
        }
        return kept;
      };
      std::vector<Stats> own_light(GROUPS);
      std::vector<Stats> sky_light(GROUPS);
      const std::vector<Shown> own = ramp_run(&limited, 0.f, &own_light, nullptr, nullptr);
      ramp_run(&limited, 1e-6f, &sky_light, nullptr, nullptr);
      double most = 0.0;
      for (size_t group = 0; group < GROUPS; ++group) most = std::max(most, std::abs(own_light[group].Mean() - sky_light[group].Mean()));
      for (const auto& [pass, limit] : {std::pair{&limited, 0.3f}, std::pair{&limited, 0.6f}, std::pair{&hard, 0.3f}}) {
        std::vector<Stats> light(GROUPS);
        std::vector<Stats> past_share(GROUPS);
        ramp_run(pass, limit, &light, &past_share, &own);
        double off_share = 0.0;
        double off_light = 0.0;
        for (size_t group = 0; group < GROUPS; ++group) {
          double wanted = 0.0;  // over the group's own columns
          for (size_t column = 0; column < WIDTH / GROUPS; ++column) {
            const double roughness = (group * (WIDTH / GROUPS) + column + 0.5) / WIDTH;
            const double t = std::clamp((roughness - (limit - 0.1)) / 0.1, 0.0, 1.0);
            wanted += t * t * (3.0 - 2.0 * t) / (WIDTH / GROUPS);
          }
          off_share = std::max(off_share, std::abs(past_share[group].Mean() - wanted));
          off_light = std::max(off_light, std::abs(light[group].Mean() - std::lerp(own_light[group].Mean(), sky_light[group].Mean(), wanted)));
        }
        // The largest step of the fade between two columns: 1.5 / .1 of the roughness' own.
        const double step = 1.5 / 0.1 / WIDTH * most;
        const bool holds = off_share <= 0.01 && off_light <= 0.01 && step <= 0.01 && most > 0.1;
        told(holds == (pass != &hard), "L2 limit " + number(limit) + ": the share without a ray at most " + number(off_share) + " off the fade, the light " + number(off_light)
                                           + " off its mix, a step of " + number(step) + " between columns (the two ways differ by " + number(most) + ")" + ((pass == &hard) ? ", CONTROL a hard edge" : ""));
      }
    }

    // L3: against the ray's own light in an even sky: the open ground, closed in, and beside an endless wall. Of directions by the cosine round
    // the normal the wall at `d` shades those whose part toward it is over d / 50: a segment of the unit disk. `d` is the strip's own: they stand side by side toward the wall. Once more from the drawn place.
    {
      constexpr std::array<float, 4> ROUGHNESS = {0.3f, 0.5f, 0.8f, 1.f};
      const auto strip = [](uint32_t x) { return std::min(x / (WIDTH / 8), 7u); };
      const auto roughness = columns(DXGI_FORMAT_R32_FLOAT, [&](uint32_t x) { return ROUGHNESS[strip(x) / 2]; });
      const auto f0 = columns(DXGI_FORMAT_R8G8B8A8_UNORM, [&](uint32_t x) { return (strip(x) % 2 == 0) ? std::array<uint8_t, 4>{59, 59, 59, 0} : std::array<uint8_t, 4>{243, 243, 243, 0}; });
      CHECK(execute());
      const auto open_share = [](double d) {
        const double s = d / 50.0;
        return 1.0 - (std::acos(s) - s * std::sqrt(1.0 - s * s)) / PI;
      };
      const auto strips_of = [&](Pass* pass, const Scene& scene, float limit, bool drawn = false) {
        std::array<Stats, 8> strips;
        for (uint32_t frame = 1; frame <= 4; ++frame) {
          const Shown out = shown(pass, {.scene = &scene, .roughness = roughness.Get(), .limit = limit, .frame = frame, .f0 = f0.Get(), .drawn = drawn});
          for (size_t index = 0; index < out.light.size(); ++index) strips[strip(index % WIDTH)].Add(out.light[index][1]);
        }
        return strips;
      };
      const std::array<Stats, 8> ray = strips_of(&limited, open_scene, 0.f);
      struct Arm {
        const char* fault;
        std::vector<Edit> edits;
        bool drawn = false;
      };
      const std::vector<Arm> arms = {{nullptr, {}},
                                     {nullptr, {}, true},
                                     {"the occlusion asked along the reflection", {{ray_line, "!OCCLUDED_KIND_A_FROM(origin, direction, ray_begin, reflection_range, SceneRays())) {\n        float3 open_light"}}},
                                     {"a reach of 10 m", {{ray_line, "!OCCLUDED_KIND_A_FROM(origin, around, ray_begin, 10.f, SceneRays())) {\n        float3 open_light"}}},
                                     {"the ray from a drawn place meets its own triangle", {{ray_line, "!OCCLUDED_KIND_A(origin, around, reflection_range, SceneRays())) {\n        float3 open_light"}}, true},
                                     {"the lobe's weight left out", {{"gathered += (weight * (material ?", "gathered += (1.f * (material ?"}}}};
      for (const Arm& arm : arms) {
        Pass planted;
        if (arm.fault != nullptr) CHECK(build(&planted, arm.edits));
        double worst = 0.0;
        double closed = 0.0;
        for (const auto& [scene, wall] : {std::pair{&open_scene, 0.0}, std::pair{&closed_scene, 0.0}, std::pair{&near_wall, 4.0}, std::pair{&far_wall, 40.0}}) {
          const std::array<Stats, 8> sky = strips_of((arm.fault != nullptr) ? &planted : &limited, *scene, 0.2f, arm.drawn);
          for (size_t index = 0; index < sky.size(); ++index) {
            if (scene == &closed_scene) {
              closed = std::max(closed, sky[index].Mean());
            } else {
              const double strip_place = ((index + 0.5) / 8.0 - 0.5) * SPACING * WIDTH;
              const double wanted = (wall == 0.0) ? 1.0 : open_share(wall - strip_place);
              worst = std::max(worst, std::abs(sky[index].Mean() / (ray[index].Mean() * wanted) - 1.0));
            }
          }
        }
        told((worst <= 0.005 && closed == 0.0 && ray[0].Mean() > 0.0) == (arm.fault == nullptr),
             (arm.drawn ? "L3 from the drawn place, the sky x the open share: at most " : "L3 the sky x the open share: at most ") + number(100.0 * worst) + " % off the ray's light, closed in " + number(closed) + ((arm.fault != nullptr) ? std::string(", CONTROL ") + arm.fault : ""));
      }
    }

    // L4: the ground's colour of a square map and one of 2 : 1 with all their levels, and of one as the game's: one level, three quarters of it
    // the white of no land; then a wall seen from above under a blue sky against the game's own mix; the rays' light with and without that texel
    // bit for bit.
    {
      std::mt19937 random(35);
      std::uniform_real_distribution<float> range(0.05f, 0.95f);  // land: never the white
      const std::array<float, 3> sun_colour = {250.f, 120.f, 40.f};
      const std::array<float, 3> sun_direction = {0.6f, -0.8f, 0.f};
      const float hdr_on = 1.f;
      constexpr UINT LEVELS = 7;
      struct GroundMap {
        UINT width;
        UINT height;
        UINT levels;
        ComPtr<ID3D12Resource> texture = {};
        std::array<double, 3> wanted = {};
      };
      std::array<GroundMap, 3> maps = {{{64, 64, LEVELS}, {64, 32, LEVELS}, {256, 256, 1}}};
      for (GroundMap& map : maps) {
        const D3D12_HEAP_PROPERTIES heap = {.Type = D3D12_HEAP_TYPE_DEFAULT};
        const D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D, .Width = map.width, .Height = map.height, .DepthOrArraySize = 1, .MipLevels = static_cast<UINT16>(map.levels),
                                          .Format = DXGI_FORMAT_R32G32B32A32_FLOAT, .SampleDesc = {.Count = 1}, .Flags = D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS};
        CHECK(SUCCEEDED(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COMMON, nullptr, IID_PPV_ARGS(&map.texture))));
        for (UINT level = 0; level < map.levels; ++level) {
          D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint;
          UINT rows = 0;
          uint64_t row_bytes = 0;
          uint64_t total = 0;
          device->GetCopyableFootprints(&desc, level, 1, 0, &footprint, &rows, &row_bytes, &total);
          std::vector<float> texels(total / 4);
          for (float& texel : texels) texel = range(random);
          const size_t columns_there = row_bytes / 16;
          const size_t patch = std::max<size_t>(columns_there / 32, 1);  // one colour each: 32 places a side meet every one as often
          double land = 0.0;
          std::array<double, 3> sum = {};
          for (size_t y = 0; y < rows; ++y) {
            for (size_t x = 0; x < columns_there; ++x) {
              float* const texel = &texels[(y * footprint.Footprint.RowPitch / 4) + (x * 4)];
              std::copy_n(&texels[(y / patch * patch * footprint.Footprint.RowPitch / 4) + (x / patch * patch * 4)], 4, texel);
              if (map.levels == 1 && (x < columns_there / 4 || x >= columns_there * 3 / 4 || y < rows / 4 || y >= rows * 3 / 4)) {
                std::fill_n(texel, 4, 1.f);  // no land: the rim round the battle
                continue;
              }
              land += 1.0;
              for (size_t channel = 0; channel < 3; ++channel) sum[channel] += double{texel[channel]} * texel[channel] * sun_colour[channel] * 0.8 * 0.004;
            }
          }
          if (columns_there == 32 || map.levels == 1) {  // the level that is read
            for (size_t channel = 0; channel < 3; ++channel) map.wanted[channel] = sum[channel] / land;
          }
          staging.push_back(upload(texels.data(), total));
          const D3D12_TEXTURE_COPY_LOCATION to = {.pResource = map.texture.Get(), .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX, .SubresourceIndex = level};
          const D3D12_TEXTURE_COPY_LOCATION from = {.pResource = staging.back().Get(), .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = footprint};
          list->CopyTextureRegion(&to, 0, 0, 0, &from, nullptr);
        }
        CHECK(execute());
      }
      const Mutation square_places = {L"rt_ground.cs_5_0.hlsl", "/ PLACES * float2(size));", "/ PLACES * 32.f);"};
      const Mutation late_square = {L"rt_ground.cs_5_0.hlsl", "sum += SunlitMap(map);", "sum += map; if (place == PLACES * PLACES - 1u) sum = SunlitMap(sum / (land + 1u)) * (land + 1u);"};
      const Mutation white_taken = {L"rt_ground.cs_5_0.hlsl", "if (all(map > 0.97f)) continue;", ""};
      const Mutation white_counted = {L"rt_ground.cs_5_0.hlsl", "sum / max(land, 1u)", "sum / (PLACES * PLACES)"};
      const Mutation not_squared = {L"ssr_environment.hlsli", "? (map * map) :", "? map :"};
      const Mutation no_scale = {L"ssr_environment.hlsli", "? 0.004f : 1.f", "? 1.f : 1.f"};
      std::array<ComPtr<ID3D12Resource>, 3> lit;
      for (const auto& [fault, mutation] : std::initializer_list<std::pair<const char*, const Mutation*>>{
               {nullptr, nullptr}, {"the square map's places", &square_places}, {"squared after the mean", &late_square}, {"not squared", &not_squared},
               {"without the game's .004", &no_scale}, {"the white of no land taken along", &white_taken}, {"the white left out and counted", &white_counted}}) {
        Pass pass;
        CHECK(make_pass(L"..\\rt_ground.cs_5_0.hlsl", {}, &pass, Fault(mutation)));
        double worst = 0.0;
        bool marked = true;
        for (size_t map = 0; map < maps.size(); ++map) {
          const auto target = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, sun, 16, 1);
          bind_pass(&pass, {{"t_terrain", maps[map].texture.Get()}, {"sun", target.Get()}});
          set_constant(&pass, "environment_lighting", "sun_direction", sun_direction.data(), 12);
          set_constant(&pass, "environment_lighting", "sun_colour", sun_colour.data(), 12);
          set_constant(&pass, "environment_lighting", "g_hdr_on", &hdr_on, 4);
          CHECK(dispatch(&pass, 1, 1));
          const std::vector<uint8_t> bytes = read(target.Get(), 16);
          std::array<std::array<float, 4>, 16> texels;
          std::memcpy(texels.data(), bytes.data(), sizeof(texels));
          for (size_t channel = 0; channel < 3; ++channel) worst = std::max(worst, std::abs(texels[14][channel] / maps[map].wanted[channel] - 1.0));
          marked = marked && texels[14][3] == 1.f && std::memcmp(texels.data(), sun.data(), 14 * 16) == 0 && std::memcmp(&texels[15], &sun[15], 16) == 0;
          if (fault == nullptr) lit[map] = target;
        }
        told((worst <= 1e-3 && marked) == (fault == nullptr), "L4 the ground's colour at most " + number(100.0 * worst) + " % off the land's mean, a square map, one of 2 : 1 and one three quarters white"
                                                                 + ((fault != nullptr) ? std::string(", CONTROL ") + fault : ""));
      }
      {
        // A pass without a map, or with one without land: the texel says so.
        Pass pass;
        CHECK(make_pass(L"..\\rt_ground.cs_5_0.hlsl", {}, &pass));
        const auto no_land = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, std::vector<std::array<float, 4>>(32 * 32, {1.f, 1.f, 1.f, 1.f}), 32, 32);
        for (const auto& [name, map] : {std::pair<const char*, ID3D12Resource*>{"no map bound", nullptr}, {"a map without land", no_land.Get()}}) {
          const auto target = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, sun, 16, 1);
          bind_pass(&pass, {{"t_terrain", map}, {"sun", target.Get()}});
          CHECK(dispatch(&pass, 1, 1));
          const std::vector<uint8_t> bytes = read(target.Get(), 16);
          std::array<float, 4> texel;
          std::memcpy(texel.data(), bytes.data() + 14 * 16, 16);
          told(texel == std::array{0.f, 0.f, 0.f, 0.f}, std::string("L4 ") + name + ": the texel 0, its mark too");
        }
      }
      constexpr std::array<double, 4> ROUGHNESS = {0.3, 0.5, 0.8, 1.0};
      const auto strip = [](uint32_t x) { return std::min(x / (WIDTH / 4), 3u); };
      const auto roughness = columns(DXGI_FORMAT_R32_FLOAT, [&](uint32_t x) { return static_cast<float>(ROUGHNESS[strip(x)]); });
      CHECK(execute());
      // The lobe about the wall's normal, seen from 45 degrees over it: its frame's x is up in the world.
      std::array<double, 4> down = {};
      side_by_side(ROUGHNESS.size(), [&](size_t index) { down[index] = cap_draws(ReflectAlpha(ROUGHNESS[index], true), std::sqrt(0.5), false, [](const Vec3& l) { return std::max(-l.x, 0.0); })[1]; });
      const auto wall_run = [&](float limit, uint32_t frame, ID3D12Resource* ground_sun) {
        return LimitRun{.scene = &wall_alone, .roughness = roughness.Get(), .limit = limit, .frame = frame, .sun = ground_sun, .sky = blue_sky.Get(), .wall = true};
      };
      for (const bool written : {true, false}) {
        std::array<std::array<Stats, 3>, 4> strips;
        for (uint32_t frame = 1; frame <= 4; ++frame) {
          const Shown out = shown(&limited, wall_run(0.2f, frame, written ? lit[1].Get() : nullptr));
          for (size_t index = 0; index < out.light.size(); ++index) {
            for (size_t channel = 0; channel < 3; ++channel) strips[strip(index % WIDTH)][channel].Add(out.light[index][channel]);
          }
        }
        double worst = 0.0;
        for (size_t index = 0; index < strips.size(); ++index) {
          for (size_t channel = 0; channel < 3; ++channel) {
            const double mix_there = down[index] * maps[1].wanted[channel] + ((channel == 2) ? 1.0 - down[index] : 0.0);
            worst = std::max(worst, std::abs(strips[index][channel].Mean() / mix_there - 1.0));
          }
        }
        told((worst <= 0.01) == written, "L4 a wall seen from above: at most " + number(100.0 * worst) + " % off the game's mix of sky and ground" + (written ? "" : ", CONTROL the texel not written"));
      }
      Pass ground_for_all;
      CHECK(build(&ground_for_all, {{"float3 environment_light = SkyThroughFog(origin, direction, true);", "float3 environment_light = SkyOverGround(origin, direction);"}}));
      for (Pass* const pass : {&limited, &ground_for_all}) {
        const Shown with_ground = shown(pass, wall_run(0.f, 1, lit[1].Get()));
        const Shown no_colour = shown(pass, wall_run(0.f, 1, nullptr));
        const size_t moved = std::transform_reduce(with_ground.light.begin(), with_ground.light.end(), no_colour.light.begin(), size_t{0}, std::plus<>(),
                                                   [](const auto& a, const auto& b) { return size_t{std::memcmp(&a, &b, 16) != 0}; });
        told((moved == 0) == (pass == &limited), "L4 the rays' own light with the ground's texel: " + std::to_string(moved) + " pixels moved" + ((pass == &limited) ? "" : ", CONTROL the ground given to missed rays"));
      }
    }

    // L5: the hit distance past the limit: Ray Reconstruction's by the rule for a pixel without a ray (65504 below a roughness of .25, 0 from
    // there on), REBLUR's the sky's at both. 0 in the few pixels whose draw fell under the ground.
    {
      const auto roughness = columns(DXGI_FORMAT_R32_FLOAT, [](uint32_t x) { return (x < WIDTH / 2) ? 0.22f : 0.27f; });
      CHECK(execute());
      const std::string rule = "(past ? RrHitDistanceWithoutRay(sqrt(alpha)) : nearest)";
      const std::string nrd_line = "      nearest = SKY_HIT_DISTANCE;  // the light is the sky's: for NRD and FSR\n";
      struct Arm {
        const char* fault;
        std::vector<Edit> edits;
        bool nrd;
      };
      const std::vector<Arm> arms = {{nullptr, {}, false}, {nullptr, {}, true},
                                     {"65504 at every roughness", {{rule, "nearest"}}, false},
                                     {"0 at every roughness", {{rule, "(past ? 0.f : nearest)"}}, false},
                                     {"0 for REBLUR", {{nrd_line, ""}}, true},
                                     {"-1 for REBLUR", {{nrd_line, "      nearest = -1.f;\n"}}, true}};
      for (const Arm& arm : arms) {
        Pass planted;
        if (arm.fault != nullptr) CHECK(build(&planted, arm.edits));
        const Shown out = shown((arm.fault != nullptr) ? &planted : &limited, {.scene = &open_scene, .roughness = roughness.Get(), .limit = 0.2f, .nrd = arm.nrd});
        std::array<size_t, 2> sky_hits = {};
        std::array<size_t, 2> none = {};
        for (size_t index = 0; index < out.light.size(); ++index) {
          const float distance = arm.nrd ? out.nrd[index][3] : out.distance[index];
          const size_t side = ((index % WIDTH) < WIDTH / 2) ? 0 : 1;
          sky_hits[side] += (distance == SKY_HIT_DISTANCE) ? 1 : 0;
          none[side] += (distance == 0.f) ? 1 : 0;
        }
        const size_t half = out.light.size() / 2;
        const bool holds = sky_hits[0] + none[0] == half && sky_hits[1] + none[1] == half && sky_hits[0] * 100 >= half * 98 && (arm.nrd ? (sky_hits[1] * 100 >= half * 98) : (sky_hits[1] == 0));
        told(holds == (arm.fault == nullptr), std::string("L5 the hit distance of ") + (arm.nrd ? "REBLUR" : "Ray Reconstruction") + ": 65504 in " + std::to_string(sky_hits[0]) + " and " + std::to_string(sky_hits[1])
                                                  + " of " + std::to_string(half) + " pixels of roughness .22 and .27, 0 in " + std::to_string(none[0]) + " and " + std::to_string(none[1])
                                                  + ((arm.fault != nullptr) ? std::string(", CONTROL ") + arm.fault : ""));
      }
    }

    // E: the Light Bounce's one ray brings the shine of a pixel past the limit too (rt_path.hlsli BounceShineOf, shine_sample, ReflectPixel
    // `served`), against the reflections' own rays: the same light a pixel, and the same matte light and sky as without it. A first hit's light
    // is the test's (shine_room.hlsli), but for E11.
    {
      constexpr uint32_t PATH_TRACING = 1u;
      constexpr uint32_t PATH_LIGHT = 256u;
      constexpr uint32_t PATH_REFLECT_FOG = 16384u;
      constexpr uint32_t PATH_AMBIENT = 262144u;
      constexpr uint32_t PATH_KEEP_LIGHT = 524288u;
      constexpr uint32_t PATH_SUN_LIGHT = 2097152u;
      constexpr uint32_t PATH_KEEP_CUBE = 1073741824u;
      constexpr uint32_t SMOKE_STORE_BOXES = 32u;
      constexpr float SHEET = 64.f;  // material_id.hlsli GUIDE_SHEET
      constexpr float WALL = 4.f;    // near_wall's
      using Texel = std::array<float, 4>;
      const std::wstring room = L"HIT_MATERIAL_ROOM=\"" + std::wstring(repository.begin(), repository.end()) + L"\\test\\tw_rt_open_sky\\shine_room.hlsli\"";
      const Edit room_light = {"    if (vertex == 0u && !MET_WATER(met_water)) first_distance = query.CommittedRayT();\n",
                               "    if (vertex == 0u && !MET_WATER(met_water)) first_distance = query.CommittedRayT();\n    if (room_light != 0u) {\n      radiance = RoomLight(origin + direction * query.CommittedRayT());\n"
                               "#if defined(PATH_ROULETTE)\n      radiance *= roulette_ended ? 0.f : roulette_boost;\n#endif\n      break;\n    }\n"};
      const auto shine_pass = [&](Pass* pass, bool reflections, std::vector<Edit> edits = {}, std::vector<std::wstring> more = {}) {
        std::vector<std::wstring> defines = {L"RT_HIT_MATERIALS", L"PATH_FIREFLY", L"TARGET_D3D12", room};
        if (reflections) {
          defines.insert(defines.end(), {L"REFLECT", L"REFLECT_ONE_SAMPLE", L"REFLECT_WHOLE_FORM"});
        } else {
          defines.emplace_back(L"PATH_ONE_SAMPLE");
        }
        defines.insert(defines.end(), more.begin(), more.end());
        edits.push_back(room_light);
        return make_pass(L"rt_path.cs_6_5.hlsl", defines, pass, Fault(std::move(edits)));
      };
      Pass bounce_pass;
      Pass reflect_pass;
      CHECK(shine_pass(&bounce_pass, false));
      CHECK(shine_pass(&reflect_pass, true));

      // Where the eye stands: the half metre of ground, a pixel each `SPACING`; `wide`: what its picture shows of the ground and of near_wall.
      struct Look {
        std::array<Texel, 4> view;  // rows: right, up, 1, forward
        std::vector<Texel> at;
        ComPtr<ID3D12Resource> places;
        ComPtr<ID3D12Resource> normals;
        ComPtr<ID3D12Resource> sun;
      };
      const std::array<float, 3> to_sun = {-0.6f, 0.8f, 0.f};
      // `zero`: the point the places are told from, and the scene with them (a player's: the eye).
      const auto look_from = [&](const Vec3& eye, const Vec3& toward, bool wide, bool haze, const Vec3& zero = {}) {
        Look look;
        const Vec3 told_eye = {eye.x - zero.x, eye.y - zero.y, eye.z - zero.z};
        const Vec3 ahead = Normalize({toward.x - eye.x, toward.y - eye.y, toward.z - eye.z});
        const Vec3 right = Normalize(Cross((std::abs(ahead.y) > 0.999) ? Vec3{0.0, 0.0, 1.0} : Vec3{0.0, 1.0, 0.0}, ahead));
        const Vec3 above = Cross(ahead, right);
        const auto row = [&](const Vec3& axis) { return Texel{static_cast<float>(axis.x), static_cast<float>(axis.y), static_cast<float>(axis.z), static_cast<float>(-Dot(axis, told_eye))}; };
        look.view = {row(right), row(above), Texel{0.f, 0.f, 0.f, 1.f}, row(ahead)};
        look.at.resize(size_t{WIDTH} * HEIGHT);
        std::vector<Texel> normals(look.at.size(), Texel{0.f, 1.f, 0.f, 0.f});
        for (uint32_t y = 0; y < HEIGHT; ++y) {
          for (uint32_t x = 0; x < WIDTH; ++x) {
            const size_t index = size_t{y} * WIDTH + x;
            Vec3 at = {(x - (WIDTH - 1) * 0.5) * SPACING, 0.0, ((HEIGHT - 1) * 0.5 - y) * SPACING};
            if (wide) {
              const Vec3 ray = mix(mix(ahead, 1.0, right, (x + 0.5) / WIDTH * 2.0 - 1.0), 1.0, above, 1.0 - (y + 0.5) / HEIGHT * 2.0);
              const double down = -eye.y / ray.y;  // every ray of the test's wide look goes down
              const double across = (ray.x > 0.0) ? (WALL - eye.x) / ray.x : 1e30;
              if (across < down) normals[index] = {-1.f, 0.f, 0.f, 0.f};
              at = mix(eye, 1.0, ray, std::min(down, across));
            }
            const Vec3 way = {at.x - eye.x, at.y - eye.y, at.z - eye.z};
            look.at[index] = {static_cast<float>(at.x - zero.x), static_cast<float>(at.y - zero.y), static_cast<float>(at.z - zero.z), static_cast<float>(std::sqrt(Dot(way, way)))};
          }
        }
        look.places = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, look.at);
        look.normals = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, normals);
        std::vector<Texel> numbers(16);
        numbers[0] = {to_sun[0], to_sun[1], to_sun[2], 1.f};
        numbers[1] = {static_cast<float>(told_eye.x), static_cast<float>(told_eye.y), static_cast<float>(told_eye.z), 1.f};
        numbers[2][3] = 1.f;                                                   // the sun's light is known (light_kept[1])
        for (size_t side = 3; side < 9; ++side) numbers[side] = {0.f, 1.f, 2.f, 1.f};  // the matte light's sky, texel 4's w its scale
        numbers[6][3] = 0.f;
        if (haze) std::ranges::copy(tw_haze::MISTY_LEVEL, numbers.begin() + tw_haze::FOG_TEXEL);
        look.sun = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, numbers, 16, 1);
        execute();
        return look;
      };
      const auto eye_at = [](double degrees) { return Vec3{0.0, 14.0 * std::sin(degrees * PI / 180.0), -14.0 * std::cos(degrees * PI / 180.0)}; };
      const double low = std::asin(0.4) * 180.0 / PI;
      const Look above_look = look_from(eye_at(90.0), {}, false, false);  // n.v 1
      const Look low_look = look_from(eye_at(low), {}, false, false);     // n.v .4
      const Look half_look = look_from(eye_at(45.0), {}, false, false);
      const Look steep_look = look_from(eye_at(80.0), {}, false, false);
      const std::array<Texel, 5> kept_light = {{{}, {3.f, 3.f, 3.f, 1.f}, {}, {0.5f, 0.5f, 0.5f, 1.f}, {}}};
      const ComPtr<ID3D12Resource> kept_buffer = buffer(sizeof(kept_light), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
      staging.push_back(upload(kept_light.data(), sizeof(kept_light)));
      list->CopyBufferRegion(kept_buffer.Get(), 0, staging.back().Get(), 0, sizeof(kept_light));
      const auto red_sky = sky_of({2.f, 1.f, 0.f, 0.f});  // the shine's
      const auto fog_cube = sky_of({});                   // the haze's: without one there is no haze
      const auto bounce_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R16G16B16A16_FLOAT);
      const auto own_sky_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32B32A32_FLOAT);
      const auto kept_texture = texture(WIDTH, HEIGHT, DXGI_FORMAT_R32G32_UINT);
      const auto screen_texture = columns(DXGI_FORMAT_R32G32B32A32_FLOAT, [](uint32_t) { return Texel{0.f, 40.f, 0.f, 1.f}; });
      CHECK(execute());

      // The surfaces, in columns of equal width: roughness, F0's code, the matte colour.
      struct Surface {
        float roughness;
        uint8_t f0;
        float albedo;
      };
      struct Surfaces {
        size_t count;
        std::vector<Surface> each;
        ComPtr<ID3D12Resource> roughness;
        ComPtr<ID3D12Resource> f0;
        ComPtr<ID3D12Resource> albedo;
        [[nodiscard]] size_t At(size_t index) const { return (index % WIDTH) * count / WIDTH; }
      };
      const auto surfaces_of = [&](const std::vector<Surface>& each) {
        Surfaces made = {.count = each.size(), .each = each};
        made.roughness = columns(DXGI_FORMAT_R32_FLOAT, [&](uint32_t x) { return each[made.At(x)].roughness; });
        made.f0 = columns(DXGI_FORMAT_R8G8B8A8_UNORM, [&](uint32_t x) { return std::array<uint8_t, 4>{each[made.At(x)].f0, each[made.At(x)].f0, each[made.At(x)].f0, 0}; });
        made.albedo = columns(DXGI_FORMAT_R32G32B32A32_FLOAT, [&](uint32_t x) {
          const float albedo = each[made.At(x)].albedo;
          return Texel{albedo, albedo, albedo, 1.f};
        });
        execute();
        return made;
      };
      constexpr uint8_t STONE = 59;   // F0 .04 (LobeF0)
      constexpr uint8_t METAL = 243;  // .9
      constexpr uint8_t DARK_METAL = 148;  // .3
      constexpr uint8_t HALF_METAL = 168;  // .4
      const Surfaces grid = surfaces_of({{0.3f, STONE, 0.4f}, {0.3f, METAL, 0.02f}, {0.6f, STONE, 0.4f}, {0.6f, METAL, 0.02f}, {0.8f, STONE, 0.4f}, {0.8f, METAL, 0.02f}});
      const auto tilted = [&](double degrees, double toward_x, float mark) {
        const double angle = degrees * PI / 180.0;
        const auto made = columns(DXGI_FORMAT_R32G32B32A32_FLOAT, [&](uint32_t) {
          return Texel{static_cast<float>(std::sin(angle) * toward_x), static_cast<float>(std::cos(angle)), static_cast<float>(std::sin(angle) * (1.0 - toward_x)), mark};
        });
        execute();
        return made;
      };

      struct ShineRun {
        const Scene* scene;
        const Look* look;
        const Surfaces* surfaces;
        ID3D12Resource* normals = nullptr;     // none: the look's
        ID3D12Resource* faces = nullptr;       // the drawn triangles' normals; none: a host without them
        const Surfaces* later = nullptr;       // what a decal made of them between the two requests
        ID3D12Resource* later_normals = nullptr;
        ID3D12Resource* later_f0 = nullptr;
        ID3D12Resource* kept = nullptr;        // none: kept_light
        float limit = 0.2f;
        bool served = true;                    // else each request as if the other were not there
        uint32_t frame = 1;
        uint32_t light = 1;                    // shine_room.hlsli room_light
        float level = 1.f;
        bool ambient = true;                   // Path-Traced Ambient
        ID3D12Resource* sky = nullptr;         // none: red
        float threshold = 0.f;                 // the firefly filter's
        bool smoke = false;
        bool haze = false;
        bool screen = false;                   // the picture's own light is bound (a kernel that reads it)
        bool open = false;                     // the kept sky wanted
        float camera_range = 0.f;              // Bounced Light Distance
        std::array<uint32_t, 3> traced = {1, 1, 1};  // Fewer Rays by DLSS Mode (rt_neeat_host.hpp NEEAT_PICKS): of x * y pixels so many
        bool even_first_ray = false;
        uint32_t mirrors = 0;                  // shine_room.hlsli room_mirrors
        uint32_t bounces = 1;
      };
      struct Brought {
        std::vector<Texel> matte;
        std::vector<Texel> open;
        std::vector<Texel> shine;
        std::vector<float> distance;
      };
      const auto bring = [&](Pass* bounce, Pass* reflect, const ShineRun& run) {
        Brought out;
        const auto common = [&](Pass* pass, uint32_t flags, bool limited) {
          set_uint(pass, "Settings", "width", WIDTH);
          set_uint(pass, "Settings", "height", HEIGHT);
          set_uint(pass, "Settings", "frame", run.frame);
          set_constant(pass, "Paths", "view_projection", run.look->view.data(), sizeof(run.look->view));
          set_uint(pass, "Paths", "path_flags", flags | PATH_GUIDES | PATH_KEEP_LIGHT | PATH_KEEP_CUBE | PATH_SUN_LIGHT | (run.haze ? PATH_REFLECT_FOG : 0u));
          set_uint(pass, "Paths", "bounce_width", WIDTH);
          set_uint(pass, "Paths", "bounce_height", HEIGHT);
          set_uint(pass, "Paths", "bounce_scale", 1);
          set_uint(pass, "Paths", "path_bounces", run.bounces);
          set_uint(pass, "Paths", "path_samples", 1);
          set_float(pass, "Paths", "bounce_range", 1.0e4f);
          set_float(pass, "Paths", "sky_range", 1.0e4f);
          set_float(pass, "Paths", "reflection_range", 50.f);
          set_float(pass, "Paths", "neeat_firefly_threshold", run.threshold);
          set_uint(pass, "Paths", "smoke_store", run.smoke ? SMOKE_STORE_BOXES : 0u);
          set_float(pass, "Paths", "reflection_limit", limited ? run.limit : 0.f);
          set_uint(pass, "Paths", "shine_kept", run.served ? 1u : 0u);
          set_uint(pass, "ShineRoom", "room_light", run.light);
          set_float(pass, "ShineRoom", "room_level", run.level);
          if (run.camera_range > 0.f) set_float(pass, "Paths", "bounce_camera_range", run.camera_range);
          set_uint(pass, "ShineRoom", "room_mirrors", run.mirrors);
        };
        const auto take = [&](ID3D12Resource* source, auto* texels) {
          const std::vector<uint8_t> bytes = read(source, sizeof((*texels)[0]));
          texels->resize(bytes.size() / sizeof((*texels)[0]));
          std::memcpy(texels->data(), bytes.data(), bytes.size());
        };
        // A planted pass may read less than the shipped one and gets what it has; the shipped ones must have every name (bind_pass).
        const auto bind = [&](Pass* pass, std::map<std::string, ID3D12Resource*> names) {
          if (pass != &bounce_pass && pass != &reflect_pass) {
            std::erase_if(names, [&](const auto& name) {
              D3D12_SHADER_INPUT_BIND_DESC there = {};
              return FAILED(pass->reflection->GetResourceBindingDescByName(name.first.c_str(), &there));
            });
          }
          bind_pass(pass, names);
        };
        std::map<std::string, ID3D12Resource*> bound = {{"scene", run.scene->tlas.Get()},
                                                        {"position_pool", run.scene->vertices.Get()},
                                                        {"positions", run.look->places.Get()},
                                                        {"sun", run.look->sun.Get()},
                                                        {"light_kept", (run.kept != nullptr) ? run.kept : kept_buffer.Get()},
                                                        {"guide_normals", (run.normals != nullptr) ? run.normals : run.look->normals.Get()},
                                                        {"guide_roughness", run.surfaces->roughness.Get()},
                                                        {"guide_albedo", run.surfaces->albedo.Get()},
                                                        {"specular_f0_guide", run.surfaces->f0.Get()},
                                                        {"shine_sample", kept_texture.Get()},
                                                        {"bounce", bounce_texture.Get()}};
        if (run.haze) bound["fog_sky"] = fog_cube.Get();
        if (run.faces != nullptr) bound["geo_normals"] = run.faces;
        if (bounce != nullptr) {
          std::map<std::string, ID3D12Resource*> its = bound;
          its["own_sky"] = own_sky_texture.Get();
          if (run.screen) its["light"] = screen_texture.Get();
          bind(bounce, its);
          common(bounce, PATH_TRACING | (run.ambient ? PATH_AMBIENT : 0u) | (run.screen ? PATH_LIGHT : 0u), run.served);
          const uint32_t block = run.traced[0] * run.traced[1];
          const bool lines = run.traced[2] != block;
          if (lines || run.even_first_ray) set_uint(bounce, "Paths", "sub_sampling", (lines ? run.traced[0] | (run.traced[1] << 8) | (run.traced[2] << 16) : 0u) | (run.even_first_ray ? 1u << 24 : 0u));
          // One line of threads a block of 8 x 8 pixels, as rt_d3d12.hpp's launch; `dispatch` counts in 8 x 8.
          if (!(lines ? dispatch(bounce, ((((WIDTH + 7) / 8 * (64 * run.traced[2] / block)) + 63) / 64) * 8, (HEIGHT + 7) / 8 * 8) : dispatch(bounce, WIDTH, HEIGHT))) return out;
          const std::vector<uint8_t> halves = read(bounce_texture.Get(), 8);
          out.matte.resize(halves.size() / 8);
          DirectX::PackedVector::XMConvertHalfToFloatStream(out.matte.data()->data(), 4, reinterpret_cast<const DirectX::PackedVector::HALF*>(halves.data()), 2, out.matte.size() * 4);
          if (run.open) take(own_sky_texture.Get(), &out.open);
        }
        if (reflect != nullptr) {
          if (run.later_normals != nullptr) bound["guide_normals"] = run.later_normals;
          if (run.later != nullptr) {
            bound["guide_roughness"] = run.later->roughness.Get();
            bound["specular_f0_guide"] = run.later->f0.Get();
          }
          if (run.later_f0 != nullptr) bound["specular_f0_guide"] = run.later_f0;
          bound["environment"] = (run.sky != nullptr) ? run.sky : red_sky.Get();
          bound["reflect_lobe_weight"] = table_texture.Get();
          bound["specular_hit_distance"] = distance_texture.Get();
          bound["reflection"] = light_texture.Get();
          bound["specular_open"] = open_texture.Get();
          bind(reflect, bound);
          common(reflect, PATH_REFLECTIONS | PATH_REFLECT_WHOLE | PATH_REFLECT_ENVIRONMENT | PATH_SQUARED_LOBE | PATH_REFLECT_MATERIAL | PATH_RAW, true);
          if (!dispatch(reflect, WIDTH, HEIGHT)) return out;
          take(light_texture.Get(), &out.shine);
          take(distance_texture.Get(), &out.distance);
        }
        return out;
      };
      // Each request's own rays: the bounce without a limit, the reflections' ray in every pixel.
      const auto alone = [](ShineRun run) {
        run.limit = 0.f;
        run.served = false;
        return run;
      };
      // Means by surface and colour over `frames`; `counts`: which pixels.
      using Means = std::array<std::array<Stats, 3>, 8>;
      struct Sums {
        Means matte;
        Means open;
        Means shine;
      };
      const auto sums_of = [&](Pass* bounce, Pass* reflect, ShineRun run, uint32_t frames, const auto& counts) {
        Sums sums = {};
        for (uint32_t frame = 1; frame <= frames; ++frame) {
          run.frame = frame;
          const Brought brought = bring(bounce, reflect, run);
          for (const auto& [texels, means] : {std::pair{&brought.matte, &sums.matte}, std::pair{&brought.open, &sums.open}, std::pair{&brought.shine, &sums.shine}}) {
            for (size_t index = 0; index < texels->size(); ++index) {
              if (!counts(index)) continue;
              for (size_t channel = 0; channel < 3; ++channel) (*means)[run.surfaces->At(index)][channel].Add((*texels)[index][channel]);
            }
          }
        }
        return sums;
      };
      const auto everywhere = [](size_t) { return true; };
      // The farthest mean from the other's, of 1; no number, or no light at all: far off.
      const auto apart = [](const Means& now, const Means& wanted) {
        double worst = 0.0;
        double light = 0.0;
        for (size_t surface = 0; surface < now.size(); ++surface) {
          for (size_t channel = 0; channel < 3; ++channel) {
            if (wanted[surface][channel].count == 0.0) continue;
            const double there = wanted[surface][channel].Mean();
            light += there;
            const double off = std::abs(now[surface][channel].Mean() - there) / ((there > 0.0) ? there : 1.0);
            worst = (off <= worst) ? worst : off;  // a NaN stays
          }
        }
        return (light > 0.0) ? worst : 1.0;
      };
      const auto percent = [&](double share) { return number(100.0 * share) + " %"; };
      const auto control = [](const char* fault) { return (fault != nullptr) ? std::string(", CONTROL ") + fault : std::string(); };

      // The texts the faults change.
      const std::string matte_line = "const float matte = SideCosine(normal, direction, sheet_share);";
      const std::string density_line = "float density = (1.f - shine.chance) * matte / 3.14159265f;";
      const std::string shows_line = "      if (shows) {\n        density += ";
      const std::string weight_line = "first_weight = (matte > 0.f && (!shine.drew || shows)) ? (matte / 3.14159265f / density) : 0.f;";
      const std::string kept_line = "shine_sample[id] = shine_asked ? ";
      const std::string factor_line = "(first_distance >= 1e29f) ? max(-first_weight * shine_factor, -65504.f) : shine_factor,";
      const std::string surface_line = "gathered = shine * factor * bounce[id].rgb;";
      const std::string sky_line = "gathered = shine * -factor * (open_light + smoke_light);";
      const std::string served_word = "shine_sample[id].y != 0u;";

      struct Arm {
        const char* fault;           // none: as shipped
        std::vector<Edit> bounce;
        std::vector<Edit> reflect;
      };
      // The two passes of an arm: a fault's own, else the shipped ones.
      struct Pair {
        Pass bounce;
        Pass reflect;
      };
      const auto planted = [&](const Arm& arm, Pair* own, Pass** bounce, Pass** reflect) {
        *bounce = arm.bounce.empty() ? &bounce_pass : &own->bounce;
        *reflect = arm.reflect.empty() ? &reflect_pass : &own->reflect;
        return (arm.bounce.empty() || shine_pass(&own->bounce, false, arm.bounce)) && (arm.reflect.empty() || shine_pass(&own->reflect, true, arm.reflect));
      };

      // E1, E2, E3: beside a wall under the open sky, the wall white, the shine's sky red and green, the matte light's green and blue.
      {
        const std::vector<std::pair<bool, Arm>> arms = {
            // true: the shine shows it; false: the matte light or its sky.
            {true, {nullptr, {}, {}}},
            {true, {"the density of the lobe alone that drew", {{density_line, "float density = shine.drew ? 0.f : ((1.f - shine.chance) * matte / 3.14159265f);"}, {shows_line, "      if (shows && shine.drew) {\n        density += "}}, {}}},
            {true, {"the cap's share left out of the density", {{"shine.alpha) / shine.lobe.cap_share;", "shine.alpha);"}}, {}}},
            {true, {"pi left out of the kept factor", {{"min(3.14159265f / matte, 65504.f)", "min(1.f / matte, 65504.f)"}}, {}}},
            {true, {"no Fresnel", {}, {{" * MaterialShineFresnel(f0, dot(view, facet));\n        if (factor", ";\n        if (factor"}}}},
            {true, {"a draw under the horizon counted as no draw", {{kept_line, "shine_sample[id] = (shine_asked && first_weight > 0.f) ? "}}, {}}},
            {true, {"the bounce's sky in the shine", {}, {{sky_line, "gathered = shine * (3.14159265f / max(dot(pixel_normal, direction), 1e-4f)) * bounce[id].rgb;"}}}},
            {true, {"the sky by the surfaces' factor", {{factor_line, "(first_distance >= 1e29f) ? -shine_factor : shine_factor,"}}, {}}},
            {false, {"the bounce not weighed", {{weight_line, "first_weight = (matte > 0.f && (!shine.drew || shows)) ? 1.f : 0.f;"}}, {}}}};
        std::array<Sums, 2> own;
        const std::array<const Look*, 2> looks = {&above_look, &low_look};
        for (size_t look = 0; look < looks.size(); ++look) {
          own[look] = sums_of(&bounce_pass, &reflect_pass, alone({.scene = &near_wall, .look = looks[look], .surfaces = &grid, .open = true}), 8, everywhere);
        }
        for (const auto& [of_shine, arm] : arms) {
          Pair own_pair;
          Pass* bounce = nullptr;
          Pass* reflect = nullptr;
          CHECK(planted(arm, &own_pair, &bounce, &reflect));
          double shine = 0.0;
          double matte = 0.0;
          for (size_t look = (arm.fault == nullptr) ? 0 : 1; look < looks.size(); ++look) {
            const Sums now = sums_of(bounce, reflect, {.scene = &near_wall, .look = looks[look], .surfaces = &grid, .open = true}, (arm.fault == nullptr) ? 16 : 4, everywhere);
            shine = std::max(shine, apart(now.shine, own[look].shine));
            matte = std::max({matte, apart(now.matte, own[look].matte), apart(now.open, own[look].open)});
          }
          const bool holds = (arm.fault == nullptr) ? (shine <= 0.01 && matte <= 0.01) : ((of_shine ? shine : matte) <= 0.01);
          told(holds == (arm.fault == nullptr), "E1 E2 E3 one ray for both lobes: the shine at most " + percent(shine) + " off its own ray's, the matte light and its sky " + percent(matte)
                                                    + control(arm.fault));
        }
      }

      // E2, its last cell: a normal map's normal 75 degrees off the ground, away from an eye 80 degrees up: the shine's is bent back by about 35. Half of the
      // matte light's directions lie under the ground's plane, where no shine is drawn.
      const Surfaces rough_metal = surfaces_of({{0.6f, METAL, 0.02f}});
      {
        const auto normals = tilted(75.0, 0.0, 0.f);
        const ShineRun run = {.scene = &near_wall, .look = &steep_look, .surfaces = &rough_metal, .normals = normals.Get()};
        const Sums own = sums_of(&bounce_pass, nullptr, alone(run), 8, everywhere);
        for (const Arm& arm : {Arm{nullptr, {}, {}}, Arm{"the shine's density counted where its draw is worth nothing", {{shows_line, "      if (matte > 0.f) {\n        density += "}}, {}}}) {
          Pair own_pair;
          Pass* bounce = nullptr;
          Pass* reflect = nullptr;
          CHECK(planted(arm, &own_pair, &bounce, &reflect));
          const double matte = apart(sums_of(bounce, nullptr, run, 16, everywhere).matte, own.matte);
          told((matte <= 0.01) == (arm.fault == nullptr), "E2 two normals 35 degrees apart: the matte light at most " + percent(matte) + " off" + control(arm.fault));
        }
      }

      // E3: the firefly filter cuts the shine's sky as the bounce cuts its own under the same even light: by the same ray's part, pixel for pixel.
      {
        const auto grey_sky = sky_of({1.f, 1.f, 1.f, 0.f});
        CHECK(execute());
        for (const Arm& arm : {Arm{nullptr, {}, {}}, Arm{"the filter left out", {}, {{"open_light *= FireflyShare(open_light, ScreenCone(position.w, -1.f / factor,", "open_light *= max(1.f, FireflyShare(open_light, ScreenCone(position.w, -1.f / factor,"},
                                                                                {"(1.f - chance)).firefly_k);", "(1.f - chance)).firefly_k));"}}},
                               Arm{"the lobe's chance left at 1", {}, {{"(nearest > 0.f) ? chance : (1.f - chance)).firefly_k", "1.f).firefly_k"}}}}) {
          Pair own_pair;
          Pass* bounce = nullptr;
          Pass* reflect = nullptr;
          CHECK(planted(arm, &own_pair, &bounce, &reflect));
          ShineRun run = {.scene = &open_scene, .look = &low_look, .surfaces = &grid, .sky = grey_sky.Get()};
          const Brought whole = bring(&bounce_pass, reflect, run);
          run.threshold = 0.05f;
          const Brought cut = bring(&bounce_pass, reflect, run);
          size_t asked = 0;
          size_t off = 0;
          size_t shares = 0;
          for (size_t index = 0; index < whole.matte.size(); ++index) {
            if (!(whole.matte[index][1] > 1e-3f) || !(whole.shine[index][1] > 0.f)) continue;
            const double of_matte = cut.matte[index][1] / whole.matte[index][1];
            ++asked;
            shares += (of_matte < 0.9) ? 1 : 0;
            off += (std::abs(cut.shine[index][1] / whole.shine[index][1] - of_matte) <= 0.01 * of_matte + 1e-4) ? 0 : 1;
          }
          told((off * 1000 <= asked && asked * 2 > whole.matte.size() && shares * 4 > asked) == (arm.fault == nullptr),
               "E3 the firefly filter: " + std::to_string(off) + " of " + std::to_string(asked) + " pixels cut by another share than their bounce's, " + std::to_string(shares) + " cut by over a tenth"
                   + control(arm.fault));
        }
      }

      // E4: a black wall, and the matte light without its sky: what a ray met is told by its length, not by its light.
      for (const Arm& arm : {Arm{nullptr, {}, {}}, Arm{"no light taken for the open", {{factor_line, "all(sample_light == 0.f) ? max(-first_weight * shine_factor, -65504.f) : shine_factor,"}}, {}}}) {
        Pair own_pair;
        Pass* bounce = nullptr;
        Pass* reflect = nullptr;
        CHECK(planted(arm, &own_pair, &bounce, &reflect));
        const ShineRun run = {.scene = &near_wall, .look = &low_look, .surfaces = &grid, .light = 2, .level = 0.f, .ambient = false};
        const double shine = apart(sums_of(bounce, reflect, run, 8, everywhere).shine, sums_of(nullptr, &reflect_pass, alone(run), 4, everywhere).shine);
        told((shine <= 0.01) == (arm.fault == nullptr), "E4 a black wall, no matte sky: the shine at most " + percent(shine) + " off" + control(arm.fault));
      }

      // L7, Bounced Light Distance: past it a pixel has what it would have if nothing its rays meet gave light, its sky too; nearer, and with the
      // row at 0, every pixel is as before. The ray is the same one: compared pixel by pixel.
      for (const Arm& arm : {Arm{nullptr, {}, {}}, Arm{"the ray's length taken for the camera's distance", {{"    if (past_bounce_range) {", "    if (bounce_camera_range > 0.f && query.CommittedRayT() > bounce_camera_range) {"}}, {}},
                             Arm{"the sky lost too", {{"if (EscapedSky(throughput,", "if (!past_bounce_range && EscapedSky(throughput,"}}, {}},
                             Arm{"every pixel past it", {{" && position.w > bounce_camera_range;", ";"}}, {}}}) {
        Pair own_pair;
        Pass* bounce = nullptr;
        Pass* reflect = nullptr;
        CHECK(planted(arm, &own_pair, &bounce, &reflect));
        const float edge = 14.f;  // the eye's distance from the middle of the ground it sees
        ShineRun run = alone({.scene = &near_wall, .look = &low_look, .surfaces = &grid, .open = true});
        const Brought whole = bring(&bounce_pass, nullptr, run);
        run.level = 0.f;
        const Brought unlit = bring(&bounce_pass, nullptr, run);
        run.level = 1.f;
        run.camera_range = edge;
        const Brought now = bring(bounce, nullptr, run);
        std::array<size_t, 2> pixels = {};
        std::array<size_t, 2> off = {};
        size_t changed = 0;
        size_t sky = 0;
        for (size_t index = 0; index < whole.matte.size(); ++index) {
          const size_t far_one = (low_look.at[index][3] > edge) ? 1 : 0;
          ++pixels[far_one];
          const Texel& wanted = (far_one != 0) ? unlit.matte[index] : whole.matte[index];
          off[far_one] += (now.matte[index] == wanted && now.open[index] == whole.open[index]) ? 0 : 1;
          changed += (far_one != 0 && unlit.matte[index] != whole.matte[index]) ? 1 : 0;
          sky += (far_one != 0 && whole.open[index][1] + whole.open[index][2] + unlit.matte[index][1] + unlit.matte[index][2] > 0.f) ? 1 : 0;
        }
        const bool asked = pixels[0] * 10 > whole.matte.size() && pixels[1] * 10 > whole.matte.size() && changed * 20 > pixels[1] && sky * 20 > pixels[1];
        told((asked && off[0] + off[1] == 0) == (arm.fault == nullptr),
             "L7 Bounced Light Distance: " + std::to_string(off[0]) + " of " + std::to_string(pixels[0]) + " nearer pixels changed, " + std::to_string(off[1]) + " of " + std::to_string(pixels[1])
                 + " farther ones not without the surfaces' light alone (" + std::to_string(changed) + " had such light, " + std::to_string(sky) + " the sky)" + control(arm.fault));
      }

      // L8, Fewer Rays by DLSS Mode [NV: RTXPT SubSampling.h, SampleUI.cpp:54-88]: the bars F1 and F2 of its brief. At most half or three of four
      // pixels have light, and as many of those that would have some, within half a point (the roulette lets more of the brighter paths go on); the
      // mean of the light and of the kept sky is every pixel's within 1 %.
      {
        constexpr uint32_t FRAMES = 8;  // two rounds of the pattern
        // The light's mean, the sky's, and the share of the pixels that had any.
        const auto means_of = [&](Pass* pass, std::array<uint32_t, 3> traced, bool even) {
          std::array<double, 3> sums = {};
          for (uint32_t frame = 1; frame <= FRAMES; ++frame) {
            ShineRun run = alone({.scene = &near_wall, .look = &low_look, .surfaces = &grid, .open = true});
            run.frame = frame;
            run.traced = traced;
            run.even_first_ray = even;
            const Brought now = bring(pass, nullptr, run);
            for (size_t index = 0; index < now.matte.size(); ++index) {
              const double light = double{now.matte[index][0]} + now.matte[index][1] + now.matte[index][2];
              const double sky = double{now.open[index][0]} + now.open[index][1] + now.open[index][2];
              sums[0] += light;
              sums[1] += sky;
              sums[2] += (light + sky > 0.0) ? 1.0 : 0.0;
            }
          }
          for (double& sum : sums) sum /= static_cast<double>(FRAMES) * WIDTH * HEIGHT;
          return sums;
        };
        const std::array<double, 3> all = means_of(&bounce_pass, {1, 1, 1}, false);
        for (const Arm& arm : {Arm{nullptr, {}, {}}, Arm{"no scale for the others", {{"(float)SubSamplingCycle() / (float)SubSamplingTraced() : 1.f;", "1.f : 1.f;"}}, {}},
                               Arm{"the others left as they were", {{"      if (!UntracedPixel(id, place, hole)) continue;\n", "      if (!UntracedPixel(id, place, hole) || frame > 1u) continue;\n"}}, {}},
                               Arm{"the threads as pixels", {{"    id = traced_pixel;\n", ""}}, {}}}) {
          Pair own_pair;
          Pass* bounce = nullptr;
          Pass* reflect = nullptr;
          CHECK(planted(arm, &own_pair, &bounce, &reflect));
          bool right = all[0] > 0.0 && all[1] > 0.0 && all[2] > 0.5;
          std::string text;
          for (const auto& [traced, even] : {std::pair{std::array<uint32_t, 3>{2, 1, 1}, false}, std::pair{std::array<uint32_t, 3>{2, 2, 3}, true}, std::pair{std::array<uint32_t, 3>{1, 1, 1}, true}}) {
            if (arm.fault != nullptr && traced[2] == traced[0] * traced[1]) continue;
            const std::array<double, 3> now = means_of(bounce, traced, even);
            const double share = static_cast<double>(traced[2]) / (traced[0] * traced[1]);
            const std::array<double, 2> off = {(now[0] / all[0]) - 1.0, (now[1] / all[1]) - 1.0};
            right = right && std::abs(off[0]) <= 0.01 && std::abs(off[1]) <= 0.01 && now[2] <= share + 0.005 && now[2] >= share * all[2] - 0.005;
            text += (text.empty() ? "" : "; ") + percent(share) + (even ? ", even numbers" : "") + ": light " + percent(off[0]) + " and sky " + percent(off[1]) + " off, " + percent(now[2]) + " of the pixels lit (of all "
                    + percent(all[2]) + ")";
          }
          told(right == (arm.fault == nullptr), "L8 Fewer Rays by DLSS Mode, " + text + control(arm.fault));
        }
      }

      // E5: cloth, from its front and from its other side.
      {
        const auto front = tilted(0.0, 0.0, SHEET);
        const auto behind = tilted(180.0, 0.0, SHEET);
        const std::vector<std::pair<bool, Arm>> arms = {{false, {nullptr, {}, {}}},
                                                        {false, {"a plain cosine for the matte light", {{matte_line, "const float matte = max(dot(normal, direction), 0.f);"}}, {}}},
                                                        {true, {"no shine on the other side", {{"dot(shine.plane, direction) >= 0.f && matte > 0.f;", "dot(shine.plane, direction) >= 0.f && matte > 0.f && dot(normal, direction) > 0.f;"}}, {}}},
                                                        {true, {"the shine's ray started away from the eye", {{"through = dot(normal, shine_direction) < 0.f;", "through = false;"}}, {}}}};
        for (const auto& [of_shine, arm] : arms) {
          Pair own_pair;
          Pass* bounce = nullptr;
          Pass* reflect = nullptr;
          CHECK(planted(arm, &own_pair, &bounce, &reflect));
          double shine = 0.0;
          double matte = 0.0;
          for (ID3D12Resource* const side : {front.Get(), behind.Get()}) {
            const ShineRun run = {.scene = &near_wall, .look = &low_look, .surfaces = &grid, .normals = side};
            const Sums own = sums_of(&bounce_pass, &reflect_pass, alone(run), 4, everywhere);
            const Sums now = sums_of(bounce, reflect, run, (arm.fault == nullptr) ? 16 : 4, everywhere);
            shine = std::max(shine, apart(now.shine, own.shine));
            matte = std::max(matte, apart(now.matte, own.matte));
          }
          const bool holds = (arm.fault == nullptr) ? (shine <= 0.01 && matte <= 0.01) : ((of_shine ? shine : matte) <= 0.01);
          told(holds == (arm.fault == nullptr), "E5 cloth from both its sides: the shine at most " + percent(shine) + " off, the matte light " + percent(matte) + control(arm.fault));
        }
      }

      // E8: haze that grows along a way the eye sees (4 m to the wall leave .88 and add .36), and smoke that takes half (its numbers the test's):
      // each once.
      {
        const Look hazy_look = look_from(eye_at(low), {}, false, true);
        const std::vector<Edit> smoke_bounce = {{"smoke = SmokeOnWay(smoke_start, direction, way, smoke_light);", "smoke = 0.5f;\n      smoke_light = 0.25f;"}};
        const std::vector<Edit> smoke_reflect = {{"smoke = SmokeAlong(origin, direction, min(first_distance, 1.0e4f) * 1.001f, origin - direction * position.w, smoke_light, flames);", "smoke = 0.5f;\n        smoke_light = 0.25f;"},
                                                 {"open_light *= SmokeAlong(origin, direction, 1.0e4f * 1.001f, origin - direction * position.w, smoke_light, 1.f - smoothstep(0.16f, 0.2f, sqrt(alpha)));",
                                                  "open_light *= 0.5f;\n            smoke_light = 0.25f;"}};
        Pass smoky_bounce;
        Pass smoky_reflect;
        CHECK(shine_pass(&smoky_bounce, false, smoke_bounce));
        CHECK(shine_pass(&smoky_reflect, true, smoke_reflect));
        const ShineRun run = {.scene = &near_wall, .look = &hazy_look, .surfaces = &grid, .smoke = true, .haze = true};
        const Sums own = sums_of(&smoky_bounce, &smoky_reflect, alone(run), 4, everywhere);
        const std::vector<std::pair<const char*, const char*>> repeats = {{nullptr, nullptr},
                                                                          {"the haze laid on again", "gathered = shine * factor * ThroughFog(bounce[id].rgb, origin, origin + direction * 4.f);"},
                                                                          {"the smoke laid on again", "gathered = shine * factor * (bounce[id].rgb * 0.5f + 0.25f);"}};
        for (const auto& [fault, text] : repeats) {
          std::vector<Edit> edits = smoke_reflect;
          Pass twice;
          if (fault != nullptr) {
            edits.push_back({surface_line, text});
            CHECK(shine_pass(&twice, true, edits));
          }
          const double shine = apart(sums_of(&smoky_bounce, (fault != nullptr) ? &twice : &smoky_reflect, run, (fault == nullptr) ? 16 : 4, everywhere).shine, own.shine);
          told((shine <= 0.01) == (fault == nullptr), "E8 through haze and smoke: the shine at most " + percent(shine) + " off" + control(fault));
        }
      }

      // E9: the hit distance is the shine's own ray's: 0 in the pixels whose ray the matte lobe drew or that sent none, as many as the chance says.
      {
        const ShineRun run = {.scene = &near_wall, .look = &above_look, .surfaces = &grid};
        // The share of 65504 among the shine's rays, and the mean of the others' lengths.
        const auto lengths_of = [&](const std::vector<float>& distance) {
          std::array<std::array<Stats, 3>, 6> lengths = {};
          for (size_t index = 0; index < distance.size(); ++index) {
            auto& [sent, far_away_ones, near_ones] = lengths[grid.At(index)];
            sent.Add((distance[index] > 0.f) ? 1.0 : 0.0);
            if (distance[index] <= 0.f) continue;
            far_away_ones.Add((distance[index] == SKY_HIT_DISTANCE) ? 1.0 : 0.0);
            if (distance[index] < 20.f) near_ones.Add(distance[index]);
          }
          return lengths;
        };
        const auto own = lengths_of(bring(nullptr, &reflect_pass, alone(run)).distance);
        const std::string length_line = "shine.drew ? min(first_distance, 65504.f) : 0.f, 0.f, 0.f)";
        for (const Arm& arm : {Arm{nullptr, {}, {}}, Arm{"the matte ray's length told", {{length_line, "min(first_distance, 65504.f), 0.f, 0.f)"}}, {}}, Arm{"0 at every roughness", {{length_line, "0.f, 0.f, 0.f)"}}, {}}}) {
          Pair own_pair;
          Pass* bounce = nullptr;
          Pass* reflect = nullptr;
          CHECK(planted(arm, &own_pair, &bounce, &reflect));
          const auto now = lengths_of(bring(bounce, reflect, run).distance);
          double sent = 0.0;
          double length = 0.0;
          for (size_t surface = 0; surface < now.size(); ++surface) {
            const double f0 = std::pow(grid.each[surface].f0 / 255.0, 2.2);  // straight from above: Schlick's rise is 0
            sent = std::max(sent, std::abs(now[surface][0].Mean() - f0 / (f0 + grid.each[surface].albedo) * own[surface][0].Mean()));
            if (now[surface][1].count == 0.0) {
              length = 1.0;
              continue;
            }
            length = std::max(length, std::abs(now[surface][1].Mean() - own[surface][1].Mean()));
            if (own[surface][2].count > 1e4) length = std::max(length, std::abs(now[surface][2].Mean() / own[surface][2].Mean() - 1.0));
          }
          told((sent <= 0.005 && length <= 0.02) == (arm.fault == nullptr),
               "E9 the hit distance: the share of pixels with one at most " + number(sent) + " off the shine's chance, the lengths " + number(length) + " off its own rays'" + control(arm.fault));
        }
      }

      // E10: a decal between the two requests: another normal, a roughness that crosses the limit either way, water. One shine each.
      {
        const auto same_bits = [](const std::vector<Texel>& a, const std::vector<Texel>& b) {
          size_t moved = 0;
          for (size_t index = 0; index < a.size(); ++index) moved += (std::memcmp(&a[index], &b[index], 16) != 0) ? 1 : 0;
          return moved;
        };
        const Surfaces under = surfaces_of({{0.4f, STONE, 0.4f}, {0.4f, METAL, 0.02f}});
        const Surfaces over = surfaces_of({{0.6f, STONE, 0.4f}, {0.6f, METAL, 0.02f}});
        const auto turned = tilted(10.0, 1.0, 0.f);
        const auto water = columns(DXGI_FORMAT_R8G8B8A8_UNORM, [](uint32_t) { return std::array<uint8_t, 4>{59, 59, 59, 255}; });
        CHECK(execute());
        const std::string direction_line = "const float3 direction = OctahedralDecode(kept.x);";
        for (const Arm& arm : {Arm{nullptr, {}, {}},
                               Arm{"the direction drawn again", {}, {{direction_line, "const float3 direction = GgxDirection(drawn.basis, view, drawn.view, alpha, float2(Random(uint4(id, frame, DIM_GGX)), Random(uint4(id, frame, DIM_GGX + 1u))), drawn.cap_k);"}}},
                               Arm{"the limit asked again", {}, {{served_word, "PastShineLimit(id, saturate(raw_roughness));"}}}}) {
          Pair own_pair;
          Pass* bounce = nullptr;
          Pass* reflect = nullptr;
          CHECK(planted(arm, &own_pair, &bounce, &reflect));
          const uint32_t frames = (arm.fault == nullptr) ? 16 : 4;
          const ShineRun turn = {.scene = &near_wall, .look = &low_look, .surfaces = &over, .later_normals = turned.Get(), .limit = 0.5f};
          const double normal = apart(sums_of(bounce, reflect, turn, frames, everywhere).shine, sums_of(nullptr, &reflect_pass, alone(turn), 4, everywhere).shine);
          const ShineRun smooth = {.scene = &near_wall, .look = &low_look, .surfaces = &over, .later = &under, .limit = 0.5f};
          const double smoother = apart(sums_of(bounce, reflect, smooth, frames, everywhere).shine, sums_of(nullptr, &reflect_pass, alone(smooth), 4, everywhere).shine);
          const ShineRun rough = {.scene = &near_wall, .look = &low_look, .surfaces = &under, .later = &over, .limit = 0.5f};
          ShineRun sky = rough;
          sky.served = false;
          const size_t rougher = same_bits(bring(bounce, reflect, rough).shine, bring(nullptr, &reflect_pass, sky).shine);
          const ShineRun wet = {.scene = &near_wall, .look = &low_look, .surfaces = &over, .later_f0 = water.Get(), .limit = 0.5f};
          const size_t waters = same_bits(bring(bounce, reflect, wet).shine, bring(nullptr, &reflect_pass, alone(wet)).shine);
          told((normal <= 0.01 && smoother <= 0.01 && rougher == 0 && waters == 0) == (arm.fault == nullptr),
               "E10 a decal between the two: another normal " + percent(normal) + " off, smoother than the limit " + percent(smoother) + ", rougher " + std::to_string(rougher) + " pixels not the sky's way, water "
                   + std::to_string(waters) + " not its own ray's" + control(arm.fault));
        }

        // E13: a normal map's normal 35 degrees off, away from the eye: the bent shine; and grass 90 degrees off its card that looks to the eye, bent by 23:
        // the shine loses 2.5 % by integration. Then a leaf from its other side and grass that looks away from the eye, bent by 68: the sky's way, whole.
        // And a solid seen from behind with its drawn triangle: one ray serves both lights.
        // (Grass across the view is bent by 45, the rule's own edge: its pixels go either way.)
        const auto away = tilted(35.0, 0.0, 0.f);
        const auto leaf = tilted(180.0, 0.0, 2.f);
        const auto grass = tilted(90.0, 0.0, 2.f);
        const auto grass_to_eye = tilted(-90.0, 0.0, 2.f);
        const auto behind = tilted(180.0, 0.0, 0.f);
        const auto drawn_plants = columns(DXGI_FORMAT_R32_UINT, [](uint32_t) { return tw_test::DrawnNormal({0.0, 1.0, 0.0}, true); });
        // The solid's places told from the eye, as a player's, and a ground of the game's size: a ray off a drawn triangle leaves it by 1 / 65536 of its place's distance from
        // the zero, 0.2 mm here, but 4 um at most in this part's other rooms, whose picture lies round the zero, and it begins 0.1 mm on (the reflections' own 1.4 mm).
        const Vec3 eye = eye_at(45.0);
        const Look told_look = look_from(eye, {}, false, false, eye);
        const Scene told_from_eye = with_quads({}, {{{{-eye.x, -eye.y, -eye.z}, {20.0, 0.0, 0.0}, {0.0, 0.0, 20.0}}}, {{{4.0 - eye.x, 2500.0 - eye.y, -eye.z}, {0.0, 2500.0, 0.0}, {0.0, 0.0, 5000.0}}}});
        CHECK(execute());
        const Surfaces metals = surfaces_of({{0.3f, STONE, 0.4f}, {0.3f, METAL, 0.02f}, {0.6f, STONE, 0.4f}, {0.6f, METAL, 0.02f}});
        for (const Arm& arm : {Arm{nullptr, {}, {}}, Arm{"the shine about the plain normal", {{"const float3 normal = LobeNormal(pixel_normal, shine.plane, shine.view);", "const float3 normal = pixel_normal;"}}, {}},
                               Arm{"the angle between the normals not asked", {{"if (sheet_share <= 0.f && dot(normal, matte_normal) <= 0.70710678f) return shine;", ""}}, {}},
                               Arm{"the game's normal asked in the matte light's place", {{"dot(normal, matte_normal) <= 0.70710678f", "dot(normal, pixel_normal) <= 0.70710678f"}}, {}},
                               Arm{"a plant turned as a solid", {{"if (!face.plant) normal = LobeNormal(", "normal = LobeNormal("}}, {}}}) {
          Pair own_pair;
          Pass* bounce = nullptr;
          Pass* reflect = nullptr;
          CHECK(planted(arm, &own_pair, &bounce, &reflect));
          ShineRun run = {.scene = &near_wall, .look = &half_look, .surfaces = &metals, .normals = away.Get()};
          const auto shine_of = [&] { return apart(sums_of(bounce, reflect, run, 8, everywhere).shine, sums_of(nullptr, &reflect_pass, alone(run), 4, everywhere).shine); };
          const double shine = shine_of();
          run.normals = grass_to_eye.Get();
          const double of_grass = shine_of();
          // A solid seen from behind, its triangle drawn: the matte light's normal is turned as the shine's, one ray serves both.
          const ShineRun plain = run;
          run.normals = behind.Get();
          run.faces = drawn_ground.Get();
          run.scene = &told_from_eye;
          run.look = &told_look;
          const double of_solid = shine_of();
          run = plain;
          size_t moved = 0;
          for (ID3D12Resource* const triangles : {static_cast<ID3D12Resource*>(nullptr), drawn_plants.Get()}) {  // the game's near leaves and grass have theirs
            for (ID3D12Resource* const plant : {leaf.Get(), grass.Get()}) {
              ShineRun of_plant = run;
              of_plant.normals = plant;
              of_plant.faces = triangles;
              ShineRun sky = of_plant;
              sky.served = false;
              moved += same_bits(bring(bounce, reflect, of_plant).shine, bring(nullptr, &reflect_pass, sky).shine);
            }
          }
          told((shine <= 0.05 && of_grass <= 0.05 && of_solid <= 0.05 && moved == 0) == (arm.fault == nullptr),
               "E13 a normal 35 degrees off: the shine at most " + percent(shine) + " off, grass that looks to the eye " + percent(of_grass) + ", a solid seen from behind " + percent(of_solid) + "; a leaf's other side and grass that looks away: " + std::to_string(moved) + " pixels not the sky's way" + control(arm.fault));
        }
      }

      // E11: the hits' own light: a red wall under the sun, in the picture and out of it. The picture's light is another (green).
      {
        const Look wide_look = look_from({0.0, 4.0, -3.0}, {1.2, 0.0, 0.0}, true, false);
        const Surfaces metal = surfaces_of({{0.5f, METAL, 0.02f}});
        const auto near_ground = [&](size_t index) {
          const Texel& at = wide_look.at[index];
          return at[1] < 1e-3f && std::abs(at[2]) < 6.f && at[0] > 0.f && at[0] < 3.9f;
        };
        Pass by_picture;
        CHECK(shine_pass(&by_picture, false, {{"&& defined(RT_HIT_MATERIALS) && !defined(SCREEN_ROUTE) && !defined(GI_RTXDI)", "&& defined(RT_HIT_MATERIALS) && !defined(GI_RTXDI)"}}, {L"SCREEN_ROUTE"}));
        for (const bool wide : {true, false}) {
          ShineRun run = {.scene = &near_wall, .look = wide ? &wide_look : &above_look, .surfaces = &metal, .light = 0};
          const auto counts = [&](size_t index) { return !wide || near_ground(index); };
          const Means own = sums_of(nullptr, &reflect_pass, alone(run), 8, counts).shine;
          for (const bool screen : {false, true}) {
            if (screen && !wide) continue;
            run.screen = screen;
            const double shine = apart(sums_of(screen ? &by_picture : &bounce_pass, &reflect_pass, run, 16, counts).shine, own);
            told((shine <= 0.01) == !screen, std::string("E11 a red wall in the sun, ") + (wide ? "in the picture" : "out of it") + ": the shine at most " + percent(shine) + " off"
                                                  + (screen ? ", CONTROL a kernel whose hits take the picture's light" : ""));
          }
        }
      }

      // E12: the noise of a pixel (its matte light x its colour + its shine), one frame, in a striped room, over that of two rays of their own. The bars
      // are of the draw alone, reckoned without the roulette. With it, which ends a ray by both lobes' light [NV: RTXPT PathTracer.hlsli:184-209] where of
      // the two rays only the matte one has any, each ratio is what drawing by the written formulas gives in this room, to .02.
      {
        struct Bar {
          const char* name;
          double most;      // without the roulette; 0: told alone
          double reckoned;  // with it
        };
        constexpr std::array<Bar, 8> BARS = {{{"stone .3", 1.4, 1.088}, {"stone .6", 1.4, 1.087}, {"dark metal", 1.2, 1.240}, {"metal .3", 1.1, 1.022}, {"metal .6", 1.1, 1.019},
                                              {"metal without a colour", 1.1, 1.001}, {"dark stone", 0.0, 1.422}, {"half metal", 0.0, 1.323}}};
        const Surfaces eight = surfaces_of({{0.3f, STONE, 0.3f}, {0.6f, STONE, 0.3f}, {0.6f, DARK_METAL, 0.05f}, {0.3f, METAL, 0.02f}, {0.6f, METAL, 0.02f}, {0.6f, METAL, 0.f}, {0.6f, STONE, 0.05f}, {0.5f, HALF_METAL, 0.3f}});
        const Look seen = look_from(eye_at(std::asin(0.8) * 180.0 / PI), {}, false, false);
        const auto noise_of = [&](Pass* bounce, Pass* reflect, ShineRun run) {
          std::array<Stats, 8> pixels = {};
          for (run.frame = 1; run.frame <= 4; ++run.frame) {
            const Brought brought = bring(bounce, reflect, run);
            for (size_t index = 0; index < brought.matte.size(); ++index) {
              const size_t surface = eight.At(index);
              pixels[surface].Add(brought.matte[index][1] * eight.each[surface].albedo + brought.shine[index][1]);
            }
          }
          std::array<double, 8> noise;
          std::ranges::transform(pixels, noise.begin(), [](const Stats& stats) { return stats.Error() * std::sqrt(stats.count); });
          return noise;
        };
        const ShineRun run = {.scene = &closed_scene, .look = &seen, .surfaces = &eight};
        const std::string colour_line = "roulette_colour = (guide_albedo[id].rgb * (matte / 3.14159265f) + MaterialShine(shine.lobe.view, light_local, shine.alpha, shine.f0)) / max(density, 1e-30f);";
        const Edit no_roulette = {"roulette_runs = (lights_in_bounce & LIGHTS_ONE_RAY) == 0u;", "roulette_runs = false;"};
        Pass plain_bounce;
        CHECK(shine_pass(&plain_bounce, false, {no_roulette}));
        const std::array<double, 8> two_plain = noise_of(&plain_bounce, &reflect_pass, alone(run));
        const std::array<double, 8> two_shipped = noise_of(&bounce_pass, &reflect_pass, alone(run));
        const std::vector<std::pair<bool, Arm>> arms = {{false, {nullptr, {no_roulette}, {}}},
                                                        {false, {"the lobes drawn half and half", {no_roulette, {"return (both < 1e-7f) ? 0.f : (shine / both);", "return 0.5f;"}}, {}}},
                                                        {true, {nullptr, {}, {}}},
                                                        {true, {"the roulette by the matte colour", {{colour_line, ""}}, {}}}};
        for (const auto& [shipped, arm] : arms) {
          Pair own_pair;
          Pass* bounce = nullptr;
          Pass* reflect = nullptr;
          CHECK(planted(arm, &own_pair, &bounce, &reflect));
          const std::array<double, 8> one = noise_of(bounce, reflect, run);
          const std::array<double, 8>& two = shipped ? two_shipped : two_plain;
          bool holds = true;
          std::string line = std::string("E12 the noise of a pixel over two rays'") + (shipped ? "" : ", no roulette") + ":";
          for (size_t surface = 0; surface < BARS.size(); ++surface) {
            const double ratio = one[surface] / two[surface];
            holds = holds && (shipped ? (std::abs(ratio - BARS[surface].reckoned) <= 0.02) : (BARS[surface].most == 0.0 || ratio <= BARS[surface].most));
            line += std::string(" ") + BARS[surface].name + " " + number(ratio);
          }
          told(holds == (arm.fault == nullptr), line + control(arm.fault));
        }
      }

      // E14: a surface without a matte colour, closed in: under a light of 10,000 every number stays one; under one of a ten-thousandth none of the
      // shine is lost.
      {
        const Surfaces black_metal = surfaces_of({{0.25f, METAL, 0.f}});
        for (const Arm& arm : {Arm{nullptr, {}, {}}, Arm{"no upper end", {{"StoredHalf(float4(min(arriving, 65504.f), 0.f)).rgb", "arriving"}}, {}}, Arm{"the plain store", {{"StoredHalf(float4(min(arriving, 65504.f), 0.f)).rgb", "min(arriving, 65504.f)"}}, {}}}) {
          Pair own_pair;
          Pass* bounce = nullptr;
          Pass* reflect = nullptr;
          CHECK(planted(arm, &own_pair, &bounce, &reflect));
          ShineRun run = {.scene = &closed_scene, .look = &above_look, .surfaces = &black_metal, .light = 2, .level = 1.0e4f};
          size_t broken = 0;
          for (run.frame = 1; run.frame <= 4; ++run.frame) {
            const Brought bright = bring(bounce, reflect, run);
            for (size_t index = 0; index < bright.matte.size(); ++index) {
              for (size_t channel = 0; channel < 3; ++channel) broken += (std::isfinite(bright.matte[index][channel]) && std::isfinite(bright.matte[index][channel] * 0.f + bright.shine[index][channel])) ? 0 : 1;
            }
          }
          run.level = 1.0e-4f;
          const double dim = apart(sums_of(bounce, reflect, run, 4, everywhere).shine, sums_of(nullptr, &reflect_pass, alone(run), 4, everywhere).shine);
          told((broken == 0 && dim <= 0.005) == (arm.fault == nullptr), "E14 no matte colour: " + std::to_string(broken) + " numbers broken under a light of 10,000, the shine of a dim light " + percent(dim) + " off" + control(arm.fault));
        }
      }

      // E15: Ray Reconstruction's hit distance through mirrors (rt_path.hlsli HITS_SHINE, which no shipped build has yet): between a wall 4 m to the
      // right and one 6 m to the left, against the way by the walls' places. The bar, written before the first run: no pixel further off than a
      // thousandth (the served ones, whose direction is kept in 32 bits, two). NVIDIA room: none. Khronos' and RTXPT's rooms come with pictures of
      // light, no program of hers saves these lengths; hers by the source: PathTracerHandleHit.hlsli:118-147.
      {
        const Scene two_walls = with_quads(ground, {{{{4.0, 2500.0, 0.0}, {0.0, 2500.0, 0.0}, {0.0, 0.0, 5000.0}}}, {{{-6.0, 2500.0, 0.0}, {0.0, 2500.0, 0.0}, {0.0, 0.0, 5000.0}}}});
        const Vec3 eye = {-10.0, 3.0, 0.0};
        const Look across = look_from(eye, {}, false, false);
        const Surfaces mirror = surfaces_of({{0.f, METAL, 0.02f}});
        const Surfaces smooth_metal = surfaces_of({{0.3f, METAL, 0.02f}});
        constexpr double APART = 10.0;
        struct Way {
          const char* name;
          const Scene* scene;
          uint32_t mirrors;
          uint32_t bounces;
          double more;  // behind the first wall; under 0: the sky
        };
        const std::array<Way, 5> ways = {{{"a matte wall", &two_walls, 0, 1, 0.0}, {"a mirror", &two_walls, 1, 1, APART}, {"a mirror under the open sky", &near_wall, 1, 1, -1.0},
                                          {"mirrors on both sides, eight bounces", &two_walls, 2, 8, 4.0 * APART}, {"a mirror with a matte coat", &two_walls, 3, 1, 0.0}}};
        const Edit no_roulette = {"roulette_runs = (lights_in_bounce & LIGHTS_ONE_RAY) == 0u;", "roulette_runs = false;"};
        const std::vector<Arm> arms = {{nullptr, {}, {}},
                                       {"the first ray alone", {}, {{"shine_goes_on = shine_goes_on && slot.mirror", "shine_goes_on = false && slot.mirror"}}},
                                       {"mirrors without an end", {}, {{" && vertex < SHINE_MIRRORS;", ";"}}},
                                       {"a coated mirror too", {}, {{"slot.mirror && slot.matte <= 1e-5f &&", "slot.mirror &&"}}},
                                       {"the first ray's length handed over", {}, {{"specular_hit_distance[id] = shine_nearest;", "specular_hit_distance[id] = nearest;"}}},
                                       {"the first ray's length kept by the bounce", {{"(shine.drew && first_distance > 0.f) ? shine_way : 0.f", "shine.drew ? min(first_distance, 65504.f) : 0.f"}}, {}}};
        for (const Arm& arm : arms) {
          Pass bounce;
          Pass reflect;
          std::vector<Edit> bounce_edits = arm.bounce;
          bounce_edits.push_back(no_roulette);
          CHECK(shine_pass(&bounce, false, bounce_edits, {L"HITS_SHINE"}) && shine_pass(&reflect, true, arm.reflect, {L"HITS_SHINE"}));
          std::string line;
          size_t wrong_in_all = 0;
          for (const Way& way : ways) {
            const Brought brought = bring(nullptr, &reflect, {.scene = way.scene, .look = &across, .surfaces = &mirror, .served = false, .light = 0, .mirrors = way.mirrors, .bounces = way.bounces});
            size_t wrong = 0;
            for (size_t index = 0; index < brought.distance.size(); ++index) {
              const Texel& at = across.at[index];
              const double along = (at[0] - eye.x) / at[3];
              const double wanted = (way.more < 0.0) ? SKY_HIT_DISTANCE : ((WALL - at[0] + way.more) / along);
              wrong += (std::abs(brought.distance[index] / wanted - 1.0) <= 1e-3) ? 0 : 1;
            }
            CHECK(!brought.distance.empty());
            line += std::string("; ") + way.name + " " + std::to_string(wrong);
            wrong_in_all += wrong;
          }
          // The Light Bounce's ray serves: its direction is read back.
          const Brought served = bring(&bounce, &reflect, {.scene = &two_walls, .look = &across, .surfaces = &smooth_metal, .light = 0, .mirrors = 1});
          const std::vector<uint8_t> kept = read(kept_texture.Get(), 8);
          size_t wrong = 0;
          std::array<size_t, 2> sides = {};
          for (size_t index = 0; index < served.distance.size(); ++index) {
            std::array<int16_t, 2> packed;
            std::memcpy(packed.data(), kept.data() + index * 8, sizeof(packed));
            // rt_scene.hlsli OctahedralDecode
            Vec3 direction = {packed[0] / 32767.0, packed[1] / 32767.0, 0.0};
            direction.z = 1.0 - std::abs(direction.x) - std::abs(direction.y);
            if (direction.z < 0.0) {
              const Vec3 folded = direction;
              direction.x = (1.0 - std::abs(folded.y)) * ((folded.x >= 0.0) ? 1.0 : -1.0);
              direction.y = (1.0 - std::abs(folded.x)) * ((folded.y >= 0.0) ? 1.0 : -1.0);
            }
            direction = Normalize(direction);
            if (served.distance[index] <= 0.f || std::abs(direction.x) < 0.05) continue;
            const bool right = direction.x > 0.0;
            ++sides[right ? 0 : 1];
            const double wanted = (right ? (WALL - across.at[index][0] + APART) : (across.at[index][0] + APART - WALL)) / std::abs(direction.x);
            wrong += (std::abs(served.distance[index] / wanted - 1.0) <= 2e-3) ? 0 : 1;
          }
          wrong_in_all += wrong;
          const bool there = sides[0] * 2 > served.distance.size();
          told((wrong_in_all == 0 && there) == (arm.fault == nullptr), "E15 the hit distance through mirrors, wrong pixels" + line + "; the bounce's own ray " + std::to_string(wrong) + " of "
                                                                          + std::to_string(sides[0]) + " toward the mirror and " + std::to_string(sides[1]) + " away" + control(arm.fault));
        }
      }

      // L6: the radiance cache's own paths have no word of the limit: no entry can hang on it.
      for (const bool given : {false, true}) {
        std::vector<Edit> edits;
        if (given) edits = {{"#if defined(REFLECT_WHOLE_FORM) || defined(BOUNCE_CAMERA_RANGE) || defined(LATE_SURFACE)\n  float free_88;", "#if 1\n  float free_88;"}, {"(float2(cell) + sharc_jitter)", "(float2(cell) + sharc_jitter + reflection_limit)"}};
        Pass cache;
        CHECK(make_pass(L"rt_sharc_update.hlsl", {L"SHARC", L"SHARC_UPDATE=1", L"SHARC_PROPAGATION_DEPTH=2", L"RT_HIT_MATERIALS", L"PATH_FIREFLY", L"TARGET_D3D12", room}, &cache, Fault(edits)));
        D3D12_SHADER_BUFFER_DESC words = {};
        cache.reflection->GetConstantBufferByName("Paths")->GetDesc(&words);
        told((words.Size > 0 && words.Size <= 352) != given, "L6 the radiance cache's paths read " + std::to_string(words.Size) + " bytes of the request's numbers, the limit stands at 356" + (given ? ", CONTROL the limit in its blocks' step" : ""));
      }

      // E7: when the bounce serves at all: the helper's own decision (rt_d3d12.hpp, cut out by run.ps1), first for the Light Bounce's request, then for
      // the reflections'.
      {
        ID3D12PipelineState* const plain = reinterpret_cast<ID3D12PipelineState*>(uintptr_t{1});
        ID3D12PipelineState* const with_materials = reinterpret_cast<ID3D12PipelineState*>(uintptr_t{2});
        struct Case {
          const char* name;
          bool bounce_serves;
          bool reflections_take;
          std::function<void(shine_ask::Ask*)> bounce;
          std::function<void(shine_ask::Ask*)> reflections;
        };
        const auto nothing = [](shine_ask::Ask*) {};
        const std::vector<Case> cases = {
            {"both whole", true, true, nothing, nothing},
            {"with SHaRC", true, true, [](shine_ask::Ask* ask) { ask->path_build = &ask->sharc_path_one_pipeline_; }, nothing},
            {"with SHaRC's update in the same pass", true, true, [](shine_ask::Ask* ask) { ask->path_build = &ask->sharc_joined_paths_[0].state; }, nothing},
            {"no guides", false, false, [](shine_ask::Ask* ask) { ask->guides = false; }, nothing},
            {"no F0", false, false, [](shine_ask::Ask* ask) { ask->specular_f0_ = false; }, nothing},
            {"samples shared, Ray Reconstruction too", false, false, [](shine_ask::Ask* ask) { ask->reuse = true; }, nothing},
            {"ReSTIR PT", false, false, [](shine_ask::Ask* ask) { ask->pt_module = true; }, nothing},
            {"no Ray Reconstruction", false, false, [](shine_ask::Ask* ask) { ask->requested &= ~twattila::dlaa_bridge::RT_PATH_RECONSTRUCTED; }, nothing},
            {"half size", false, false, [](shine_ask::Ask* ask) {
               ask->constants.bounce_scale = 2;
               ask->constants.bounce_width = 1920;
               ask->constants.bounce_height = 1080;
             }, nothing},
            {"half the texels", false, false, [](shine_ask::Ask* ask) { ask->constants.bounce_field = 1; }, nothing},
            {"two rays a texel", false, false, [](shine_ask::Ask* ask) { ask->path_build = &ask->path_pipeline_; }, nothing},
            {"a reach of 50 m", false, false, [](shine_ask::Ask* ask) { ask->constants.bounce_range = 50.f; }, nothing},
            {"the sky's reach alone 50 m", false, false, [](shine_ask::Ask* ask) { ask->constants.sky_range = 50.f; }, nothing},
            {"no bounced light past 50 m from the camera", false, false, [](shine_ask::Ask* ask) { ask->constants.bounce_camera_range = 50.f; }, nothing},
            {"fewer paths than pixels", false, false, [](shine_ask::Ask* ask) { ask->paths_in_lines = true; }, nothing},
            {"no matte sky, its reach 50 m", true, true, [](shine_ask::Ask* ask) {
               ask->constants.flags = 0;
               ask->constants.sky_range = 50.f;
             }, nothing},
            {"hits without materials", false, false, [](shine_ask::Ask* ask) { ask->materials = false; }, nothing},
            {"no texture for it", false, false, [](shine_ask::Ask* ask) { ask->sample_made = false; }, nothing},
            {"last frame's bounce", true, false, nothing, [](shine_ask::Ask* ask) { ++ask->frame; }},
            {"haze in the bounce alone", true, false, nothing, [](shine_ask::Ask* ask) { ask->requested &= ~twattila::dlaa_bridge::RT_REFLECTIONS_FOG; }},
            {"torches in the reflections alone", true, false, nothing, [](shine_ask::Ask* ask) { ask->torch_light = true; }},
            {"another denoiser for the reflections", true, false, nothing, [](shine_ask::Ask* ask) { ask->rr_sole_denoiser = false; }},
            {"the game's strength on the reflections", true, false, nothing, [](shine_ask::Ask* ask) { ask->light_form[1] = false; }}};
        for (const auto& [fault, decide] : shine_ask::FORMS) {
          std::string wrong;
          for (const Case& one : cases) {
            shine_ask::Ask ask;
            ask.path_build = &ask.path_one_pipeline_;
            ask.path_state = plain;
            ask.materials_state = with_materials;
            one.bounce(&ask);
            (ask.*decide)();
            const shine_ask::PathConstants bounce = ask.Sent();
            ask.path_traced = false;
            ask.environment = true;
            ask.constants = {};
            one.reflections(&ask);
            (ask.*decide)();
            const shine_ask::PathConstants reflections = ask.Sent();
            const bool right = (bounce.shine_kept != 0) == one.bounce_serves && (bounce.reflection_limit > 0.f) == one.bounce_serves && (reflections.shine_kept != 0) == one.reflections_take
                               && std::abs(reflections.reflection_limit - 0.6f) < 1e-6f;
            if (!right) wrong += (wrong.empty() ? "" : "; ") + std::string(one.name);
          }
          told(wrong.empty() == (fault == nullptr), "E7 when the bounce serves, " + std::to_string(cases.size()) + " cases, wrong: " + (wrong.empty() ? "none" : wrong) + control(fault));
        }
      }

      // S: the same ray, its light given to the one lobe that drew it (SHINE_DRAWN_LOBE; asleep in a player's helper), by the cells and bars of E1 to E14:
      // N\y279's table of 12-29, before any data. E7, when the bounce serves, is the same decision. E's own passes give what each cell is held against.
      {
        const auto drawn_pass = [&](Pass* pass, bool reflections, std::vector<Edit> edits = {}, std::vector<std::wstring> more = {}) {
          more.emplace_back(L"SHINE_DRAWN_LOBE");
          return shine_pass(pass, reflections, std::move(edits), std::move(more));
        };
        Pass drawn_bounce;
        Pass drawn_reflect;
        CHECK(drawn_pass(&drawn_bounce, false));
        CHECK(drawn_pass(&drawn_reflect, true));
        struct DrawnArm {
          const char* fault = nullptr;  // none: as shipped
          std::vector<Edit> bounce;
          std::vector<Edit> reflect;
          size_t shows = 0;             // which of the cell's numbers must turn red
        };
        // What a cell measured: each number inside its bar or not, and the line.
        struct Measured {
          std::vector<bool> hold;
          std::string line;
        };
        const auto each_arm = [&](const std::vector<DrawnArm>& arms, const auto& cell) {
          for (const DrawnArm& arm : arms) {
            Pair own;
            if (!arm.bounce.empty() && !drawn_pass(&own.bounce, false, arm.bounce)) return false;
            if (!arm.reflect.empty() && !drawn_pass(&own.reflect, true, arm.reflect)) return false;
            const Measured now = cell(arm.fault != nullptr, arm.bounce.empty() ? &drawn_bounce : &own.bounce, arm.reflect.empty() ? &drawn_reflect : &own.reflect);
            told((arm.fault == nullptr) ? std::ranges::all_of(now.hold, std::identity()) : !now.hold[arm.shows], "S " + now.line + control(arm.fault));
          }
          return true;
        };
        const auto same_bits = [](const std::vector<Texel>& a, const std::vector<Texel>& b) {
          size_t moved = 0;
          for (size_t index = 0; index < a.size(); ++index) moved += (std::memcmp(&a[index], &b[index], 16) != 0) ? 1 : 0;
          return moved;
        };
        const auto grey_sky = sky_of({1.f, 1.f, 1.f, 0.f});
        CHECK(execute());

        const std::string shine_draw = "if (shine.drew && light_local.z > 0.f";
        const std::string matte_weight = "(!shine.drew && matte > 0.f) ? (1.f / drawn_chance)";
        const std::string words_line = "uint2 words = uint2(0u, shine_asked ? 0x80000000u : 0u);";
        const std::string open_words = "if (open_way) {\n          words = ";
        const std::string kept_light_line = "gathered = float3(f16tof32(kept.x), f16tof32(kept.x >> 16), f16tof32(kept.y));";
        const std::string kept_length = "min(first_distance, 65472.f)";
        const std::string start_of_shine = "shine.drew ? shine.origin : (";
        const std::string start_of_matte = "shine.drew ? origin : (";
        const std::string drawn_roulette = "roulette_colour = shine.drew ? shine_weight : ";

        // E1, E2, E3.
        {
          const std::array<const Look*, 2> looks = {&above_look, &low_look};
          std::array<Sums, 2> own;
          for (size_t look = 0; look < looks.size(); ++look) {
            own[look] = sums_of(&bounce_pass, &reflect_pass, alone({.scene = &near_wall, .look = looks[look], .surfaces = &grid, .open = true}), 8, everywhere);
          }
          CHECK(each_arm({{},
                          {"the chance left out of the shine", {{" * shine.lobe.cap_share / drawn_chance)", " * shine.lobe.cap_share)"}}},
                          {"the cap's share left out", {{" * shine.lobe.cap_share / drawn_chance)", " / drawn_chance)"}}},
                          {"no Fresnel", {{"MaterialShineFresnel(shine.f0, dot(shine.lobe.view, facet)) * ", ""}}},
                          {"the matte lobe's ray lights the shine too", {{shine_draw, "if (light_local.z > 0.f"}}},
                          {"a draw under the horizon counted as no draw", {{"shine_asked ? 0x80000000u : 0u", "(shine_asked && FIRST_RAY_SENT) ? 0x80000000u : 0u"}}},
                          {"the many bounces twice", {}, {{"  if (!served)  //", "  if (true)  //"}}},
                          {"the bounce's sky in the shine", {{open_words, "if (false) {\n          words = "}}},
                          {"the chance left out of the matte light", {{matte_weight, "(!shine.drew && matte > 0.f) ? 1.f"}}, {}, 1},
                          {"the shine's ray lights the matte lobe too", {{matte_weight, "(matte > 0.f) ? (1.f / drawn_chance)"}}, {}, 2}},
                         [&](bool planted_one, Pass* bounce, Pass* reflect) {
                           double shine = 0.0;
                           double matte = 0.0;
                           for (size_t look = planted_one ? 1 : 0; look < looks.size(); ++look) {
                             const Sums now = sums_of(bounce, reflect, {.scene = &near_wall, .look = looks[look], .surfaces = &grid, .open = true}, planted_one ? 4 : 16, everywhere);
                             shine = std::max(shine, apart(now.shine, own[look].shine));
                             matte = std::max({matte, apart(now.matte, own[look].matte), apart(now.open, own[look].open)});
                           }
                           const Brought one = bring(bounce, reflect, {.scene = &near_wall, .look = &low_look, .surfaces = &grid});
                           size_t both = 0;
                           for (size_t index = 0; index < one.matte.size(); ++index) both += (one.matte[index][1] > 0.f && one.shine[index][1] > 0.f) ? 1 : 0;
                           return Measured{{shine <= 0.01, matte <= 0.01, both == 0}, "E1 E2 E3 the drawn lobe alone: the shine at most " + percent(shine) + " off its own ray's, the matte light and its sky "
                                                                                          + percent(matte) + ", both lobes lit in " + std::to_string(both) + " pixels"};
                         }));
        }

        // E2, its last cell: two normals 35 degrees apart. Each lobe starts and weighs by its own.
        {
          const auto normals = tilted(75.0, 0.0, 0.f);
          const ShineRun run = {.scene = &near_wall, .look = &steep_look, .surfaces = &rough_metal, .normals = normals.Get()};
          const Sums own = sums_of(&bounce_pass, &reflect_pass, alone(run), 8, everywhere);
          CHECK(each_arm({{}, {"the matte light's cosine asked of the shine", {{shine_draw, "if (shine.drew && matte > 0.f && light_local.z > 0.f"}}},
                          {"the chance left out of the matte light", {{matte_weight, "(!shine.drew && matte > 0.f) ? 1.f"}}, {}, 1}},
                         [&](bool planted_one, Pass* bounce, Pass* reflect) {
                           const Sums now = sums_of(bounce, reflect, run, planted_one ? 4 : 16, everywhere);
                           const double shine = apart(now.shine, own.shine);
                           const double matte = apart(now.matte, own.matte);
                           return Measured{{shine <= 0.01, matte <= 0.01}, "E2 two normals 35 degrees apart: the shine at most " + percent(shine) + " off, the matte light " + percent(matte)};
                         }));
        }

        // E3: the firefly filter cuts the drawn lobe's light by the same ray's part as E's filter does, pixel for pixel (the same random numbers).
        {
          ShineRun run = {.scene = &open_scene, .look = &low_look, .surfaces = &grid, .sky = grey_sky.Get()};
          ShineRun filtered = run;
          filtered.threshold = 0.05f;
          std::vector<double> share_of_both(size_t{WIDTH} * HEIGHT);
          {
            const Brought whole = bring(&bounce_pass, &reflect_pass, run);
            const Brought cut = bring(&bounce_pass, &reflect_pass, filtered);
            for (size_t index = 0; index < share_of_both.size(); ++index) {
              if (whole.matte[index][1] > 1e-3f && whole.shine[index][1] > 0.f) share_of_both[index] = cut.matte[index][1] / whole.matte[index][1];
            }
          }
          CHECK(each_arm({{}, {"the filter left out", {}, {{"open_light *= FireflyShare(open_light, ScreenCone(position.w, density, sqrt(alpha), f16tof32(kept.y)).firefly_k);", ""}}},
                          {"the lobe's chance left at 1", {}, {{"sqrt(alpha), f16tof32(kept.y)).firefly_k", "sqrt(alpha), 1.f).firefly_k"}}}},
                         [&](bool, Pass* bounce, Pass* reflect) {
                           const Brought whole = bring(bounce, reflect, run);
                           const Brought cut = bring(bounce, reflect, filtered);
                           size_t asked = 0;
                           size_t off = 0;
                           size_t shares = 0;
                           for (size_t index = 0; index < whole.matte.size(); ++index) {
                             const bool by_shine = whole.shine[index][1] > 0.f;
                             const double of_whole = by_shine ? whole.shine[index][1] : whole.matte[index][1];
                             if (!(share_of_both[index] > 0.0) || !(of_whole > (by_shine ? 0.0 : 1e-3))) continue;
                             const double share = (by_shine ? cut.shine[index][1] : cut.matte[index][1]) / of_whole;
                             ++asked;
                             shares += (share_of_both[index] < 0.9) ? 1 : 0;
                             off += (std::abs(share - share_of_both[index]) <= 0.01 * share_of_both[index] + 1e-4) ? 0 : 1;
                           }
                           return Measured{{off * 1000 <= asked && asked * 2 > whole.matte.size() && shares * 4 > asked},
                                           "E3 the firefly filter: " + std::to_string(off) + " of " + std::to_string(asked) + " pixels cut by another share than with both lobes lit, " + std::to_string(shares) + " cut by over a tenth"};
                         }));
        }

        // E4: a black wall, and the matte light without its sky.
        {
          const ShineRun run = {.scene = &near_wall, .look = &low_look, .surfaces = &grid, .light = 2, .level = 0.f, .ambient = false};
          const Means own = sums_of(nullptr, &reflect_pass, alone(run), 4, everywhere).shine;
          CHECK(each_arm({{}, {"no light taken for the open", {{open_words, "if (all(sample_light == 0.f)) {\n          words = "}}}},
                         [&](bool, Pass* bounce, Pass* reflect) {
                           const double shine = apart(sums_of(bounce, reflect, run, 8, everywhere).shine, own);
                           return Measured{{shine <= 0.01}, "E4 a black wall, no matte sky: the shine at most " + percent(shine) + " off"};
                         }));
        }

        // E5: cloth, from its front and from its other side.
        {
          const std::array<ComPtr<ID3D12Resource>, 2> sides = {tilted(0.0, 0.0, SHEET), tilted(180.0, 0.0, SHEET)};
          std::array<ShineRun, 2> runs;
          std::array<Sums, 2> own;
          for (size_t side = 0; side < sides.size(); ++side) {
            runs[side] = {.scene = &near_wall, .look = &low_look, .surfaces = &grid, .normals = sides[side].Get()};
            own[side] = sums_of(&bounce_pass, &reflect_pass, alone(runs[side]), 4, everywhere);
          }
          CHECK(each_arm({{}, {"the shine's ray from the matte light's side", {{start_of_shine, start_of_matte}}},
                          {"a plain cosine for the matte light", {{matte_line, "const float matte = max(dot(normal, direction), 0.f);"}}, {}, 1}},
                         [&](bool planted_one, Pass* bounce, Pass* reflect) {
                           double shine = 0.0;
                           double matte = 0.0;
                           for (size_t side = 0; side < sides.size(); ++side) {
                             const Sums now = sums_of(bounce, reflect, runs[side], planted_one ? 4 : 32, everywhere);
                             shine = std::max(shine, apart(now.shine, own[side].shine));
                             matte = std::max(matte, apart(now.matte, own[side].matte));
                           }
                           return Measured{{shine <= 0.01, matte <= 0.01}, "E5 cloth from both its sides: the shine at most " + percent(shine) + " off, the matte light " + percent(matte)};
                         }));
        }

        // Hand 26's drawn triangle: cloth seen flat (n.v .15), its normal map's normal 60 degrees off, away from the eye. The shine's normal is bent back, so
        // some of its draws lie on the matte light's other side, over the plane all the same: the triangle turned for that side must not end them.
        const Look flat_look = look_from(eye_at(std::asin(0.15) * 180.0 / PI), {}, false, false);
        {
          // Told from the eye, as a player's places: OffsetRay lifts a start by 1 / 65536 of its distance from the zero, so 0.2 mm here and 4 um at most in this
          // part's other rooms, whose half metre of picture lies round the zero: there the bent shine's flat rays, which begin 0.1 mm on, met their own ground.
          const Vec3 eye = eye_at(std::asin(0.15) * 180.0 / PI);
          const Look drawn_look = look_from(eye, {}, false, false, eye);
          const Scene told_from_eye = with_quads({}, {{{{-eye.x, -eye.y, -eye.z}, {20.0, 0.0, 0.0}, {0.0, 0.0, 20.0}}}, {{{4.0 - eye.x, 2500.0 - eye.y, -eye.z}, {0.0, 2500.0, 0.0}, {0.0, 0.0, 5000.0}}}});
          const auto normals = tilted(60.0, 0.0, SHEET);
          CHECK(execute());
          const ShineRun run = {.scene = &told_from_eye, .look = &drawn_look, .surfaces = &grid, .normals = normals.Get(), .faces = drawn_ground.Get()};
          const Means own = sums_of(nullptr, &reflect_pass, alone(run), 8, everywhere).shine;
          // The matte light's normal of a drawn solid is the shine's own, bent (TexelSurface): no draw of the shine lies on its other side then, and the fault
          // alone shows nothing. It is planted with the game's normal, whose other side they do lie on.
          CHECK(each_arm({{}, {"the drawn triangle asked of the shine too, the matte normal unbent", {{"if (!shine.drew && UnderFace(", "if (UnderFace("},
                                                                                                       {"if (!face.plant) normal = LobeNormal(normal, face.normal, normalize(Camera() - position.xyz));", ""}}}},
                         [&](bool planted_one, Pass* bounce, Pass* reflect) {
                           const double shine = apart(sums_of(bounce, reflect, run, planted_one ? 4 : 16, everywhere).shine, own);
                           return Measured{{shine <= 0.01}, "a drawn triangle, cloth seen flat: the shine at most " + percent(shine) + " off"};
                         }));
        }

        // E8: haze and smoke, each once.
        {
          const Look hazy_look = look_from(eye_at(low), {}, false, true);
          const std::vector<Edit> smoke_bounce = {{"smoke = SmokeOnWay(smoke_start, direction, way, smoke_light);", "smoke = 0.5f;\n      smoke_light = 0.25f;"}};
          const std::vector<Edit> smoke_reflect = {{"smoke = SmokeAlong(origin, direction, min(first_distance, 1.0e4f) * 1.001f, origin - direction * position.w, smoke_light, flames);", "smoke = 0.5f;\n        smoke_light = 0.25f;"},
                                                   {"open_light *= SmokeAlong(origin, direction, 1.0e4f * 1.001f, origin - direction * position.w, smoke_light, 1.f - smoothstep(0.16f, 0.2f, sqrt(alpha)));",
                                                    "open_light *= 0.5f;\n            smoke_light = 0.25f;"}};
          Pass smoky_bounce;
          Pass smoky_reflect;
          CHECK(shine_pass(&smoky_bounce, false, smoke_bounce));
          CHECK(shine_pass(&smoky_reflect, true, smoke_reflect));
          const ShineRun run = {.scene = &near_wall, .look = &hazy_look, .surfaces = &grid, .smoke = true, .haze = true};
          const Means own = sums_of(&smoky_bounce, &smoky_reflect, alone(run), 4, everywhere).shine;
          std::vector<Edit> hazed = smoke_reflect;
          hazed.push_back({kept_light_line, "gathered = ThroughFog(float3(f16tof32(kept.x), f16tof32(kept.x >> 16), f16tof32(kept.y)), origin, origin + float3(4.f, 0.f, 0.f));"});
          std::vector<Edit> smoked = smoke_reflect;
          smoked.push_back({kept_light_line, "gathered = float3(f16tof32(kept.x), f16tof32(kept.x >> 16), f16tof32(kept.y)) * 0.5f;"});
          for (const DrawnArm& arm : {DrawnArm{nullptr, smoke_bounce, smoke_reflect}, DrawnArm{"the haze laid on again", smoke_bounce, hazed}, DrawnArm{"the smoke laid on again", smoke_bounce, smoked}}) {
            CHECK(each_arm({arm}, [&](bool planted_one, Pass* bounce, Pass* reflect) {
              const double shine = apart(sums_of(bounce, reflect, run, planted_one ? 4 : 16, everywhere).shine, own);
              return Measured{{shine <= 0.01}, "E8 through haze and smoke: the shine at most " + percent(shine) + " off"};
            }));
          }
        }

        // E9: the hit distance is the shine's own ray's, 0 where the matte lobe drew. And the test's end for it (CONTROL_RR_DISTANCE_RTXPT), with either form:
        // none over a roughness of .35 [NV: RTXPT PathTracerHandleHit.hlsli:119-129].
        {
          const ShineRun run = {.scene = &near_wall, .look = &above_look, .surfaces = &grid};
          const auto lengths_of = [&](const std::vector<float>& distance) {
            std::array<std::array<Stats, 3>, 6> lengths = {};
            for (size_t index = 0; index < distance.size(); ++index) {
              auto& [sent, far_away_ones, near_ones] = lengths[grid.At(index)];
              sent.Add((distance[index] > 0.f) ? 1.0 : 0.0);
              if (distance[index] <= 0.f) continue;
              far_away_ones.Add((distance[index] == SKY_HIT_DISTANCE) ? 1.0 : 0.0);
              if (distance[index] < 20.f) near_ones.Add(distance[index]);
            }
            return lengths;
          };
          const auto own = lengths_of(bring(nullptr, &reflect_pass, alone(run)).distance);
          // [the share of pixels with one off the chance's, the lengths off its own rays'] over the surfaces up to `most` rough; the pixels with one over it.
          const auto off_own = [&](const std::vector<float>& distance, float most) {
            const auto now = lengths_of(distance);
            std::array<double, 3> off = {};
            for (size_t surface = 0; surface < now.size(); ++surface) {
              if (grid.each[surface].roughness > most) {
                off[2] += now[surface][1].count;
                continue;
              }
              const double f0 = std::pow(grid.each[surface].f0 / 255.0, 2.2);
              off[0] = std::max(off[0], std::abs(now[surface][0].Mean() - f0 / (f0 + grid.each[surface].albedo) * own[surface][0].Mean()));
              if (now[surface][1].count == 0.0) {
                off[1] = 1.0;
                continue;
              }
              off[1] = std::max(off[1], std::abs(now[surface][1].Mean() - own[surface][1].Mean()));
              if (own[surface][2].count > 1e4) off[1] = std::max(off[1], std::abs(now[surface][2].Mean() / own[surface][2].Mean() - 1.0));
            }
            return off;
          };
          CHECK(each_arm({{}, {"the matte ray's length told", {{words_line, "uint2 words = uint2(0u, shine_asked ? (0x80000000u | (f32tof16(" + kept_length + ") << 16)) : 0u);"}}},
                          {"0 at a surface", {{kept_length + ")));", "0.f)));"}}}, {"the mark read as a sign", {}, {{">> 16) & 0x7FFFu)", ">> 16))"}}}},
                         [&](bool, Pass* bounce, Pass* reflect) {
                           const std::array<double, 3> off = off_own(bring(bounce, reflect, run).distance, 1.f);
                           return Measured{{off[0] <= 0.005 && off[1] <= 0.02}, "E9 the hit distance: the share of pixels with one at most " + number(off[0]) + " off the shine's chance, the lengths " + number(off[1]) + " off its own rays'"};
                         }));
          for (const bool both_lobes : {true, false}) {
            for (const char* const fault : {static_cast<const char*>(nullptr), "the end at .65"}) {
              std::vector<Edit> edits;
              if (fault != nullptr) edits = {{"sqrt(alpha) <= 0.35f", "sqrt(alpha) <= 0.65f"}};
              Pass ended;
              CHECK(shine_pass(&ended, true, edits, both_lobes ? std::vector<std::wstring>{L"CONTROL_RR_DISTANCE_RTXPT"} : std::vector<std::wstring>{L"CONTROL_RR_DISTANCE_RTXPT", L"SHINE_DRAWN_LOBE"}));
              const std::array<double, 3> off = off_own(bring(both_lobes ? &bounce_pass : &drawn_bounce, &ended, run).distance, 0.35f);
              told((off[0] <= 0.005 && off[1] <= 0.02 && off[2] == 0.0) == (fault == nullptr),
                   std::string("S E9 RTXPT's end for the hit distance, ") + (both_lobes ? "both lobes lit" : "the drawn lobe alone") + ": up to .35 at most " + number(off[0]) + " and " + number(off[1]) + " off, over it "
                       + std::to_string(static_cast<size_t>(off[2])) + " pixels with one" + control(fault));
            }
          }
        }

        // E10: a decal between the two requests, closed in. The light is the bounce's own surface's; water and a surface past the limit take their own way.
        {
          const Surfaces under = surfaces_of({{0.4f, STONE, 0.4f}, {0.4f, METAL, 0.02f}});
          const Surfaces over = surfaces_of({{0.6f, STONE, 0.4f}, {0.6f, METAL, 0.02f}});
          const auto turned = tilted(10.0, 1.0, 0.f);
          const auto water = columns(DXGI_FORMAT_R8G8B8A8_UNORM, [](uint32_t) { return std::array<uint8_t, 4>{59, 59, 59, 255}; });
          CHECK(execute());
          const ShineRun still = {.scene = &closed_scene, .look = &low_look, .surfaces = &over, .limit = 0.5f};
          const Means own = sums_of(nullptr, &reflect_pass, alone(still), 4, everywhere).shine;
          CHECK(each_arm({{}, {"the limit asked again", {}, {{served_word, "PastShineLimit(id, saturate(raw_roughness));"}}, 2},
                          {"the material not asked for water", {}, {{"const bool served = shine_kept != 0u && traced && material && !waves", "const bool served = shine_kept != 0u && traced && !waves"}}, 3}},
                         [&](bool planted_one, Pass* bounce, Pass* reflect) {
                           const uint32_t frames = planted_one ? 4 : 16;
                           ShineRun turn = still;
                           turn.later_normals = turned.Get();
                           const double normal = apart(sums_of(bounce, reflect, turn, frames, everywhere).shine, own);
                           ShineRun smooth = still;
                           smooth.later = &under;
                           const double smoother = apart(sums_of(bounce, reflect, smooth, frames, everywhere).shine, own);
                           ShineRun rough = still;
                           rough.scene = &near_wall;  // under a roof the sky's way is as black as no light at all: nothing could differ
                           rough.surfaces = &under;
                           rough.later = &over;
                           ShineRun sky = rough;
                           sky.served = false;
                           const size_t rougher = same_bits(bring(bounce, reflect, rough).shine, bring(nullptr, &reflect_pass, sky).shine);
                           ShineRun wet = still;
                           wet.later_f0 = water.Get();
                           const size_t waters = same_bits(bring(bounce, reflect, wet).shine, bring(nullptr, &reflect_pass, alone(wet)).shine);
                           return Measured{{normal <= 0.01, smoother <= 0.01, rougher == 0, waters == 0},
                                           "E10 a decal between the two: another normal " + percent(normal) + " off the bounce's own surface, smoother than the limit " + percent(smoother) + ", rougher " + std::to_string(rougher)
                                               + " pixels not the sky's way, water " + std::to_string(waters) + " not its own ray's"};
                         }));
        }

        // E13: a normal 35 degrees off, grass that looks to the eye; and what E leaves to the sky: a leaf from its other side, grass that looks away.
        {
          const std::array<ComPtr<ID3D12Resource>, 4> normals = {tilted(35.0, 0.0, 0.f), tilted(-90.0, 0.0, 2.f), tilted(180.0, 0.0, 2.f), tilted(90.0, 0.0, 2.f)};
          const Surfaces metals = surfaces_of({{0.3f, STONE, 0.4f}, {0.3f, METAL, 0.02f}, {0.6f, STONE, 0.4f}, {0.6f, METAL, 0.02f}});
          std::array<ShineRun, 4> runs;
          std::array<Means, 4> own;
          for (size_t kind = 0; kind < normals.size(); ++kind) {
            runs[kind] = {.scene = &near_wall, .look = &half_look, .surfaces = &metals, .normals = normals[kind].Get()};
            own[kind] = sums_of(nullptr, &reflect_pass, alone(runs[kind]), 4, everywhere).shine;
          }
          CHECK(each_arm({{}, {"the angle between the normals asked", {{"#if !defined(SHINE_DRAWN_LOBE)  //", "#if 1  //"}}, {}, 3}, {"the shine's ray from the matte light's side", {{start_of_shine, start_of_matte}}, {}, 2}},
                         [&](bool planted_one, Pass* bounce, Pass* reflect) {
                           std::array<double, 4> off = {};
                           for (size_t kind = 0; kind < runs.size(); ++kind) off[kind] = apart(sums_of(bounce, reflect, runs[kind], planted_one ? 4 : 8, everywhere).shine, own[kind]);
                           return Measured{{off[0] <= 0.01, off[1] <= 0.01, off[2] <= 0.01, off[3] <= 0.01}, "E13 the shine at most off: a normal 35 degrees off " + percent(off[0]) + ", grass that looks to the eye " + percent(off[1])
                                                                                                              + ", a leaf's other side " + percent(off[2]) + ", grass that looks away " + percent(off[3])};
                         }));
        }

        // E11: the hits' own light: a red wall under the sun, in the picture and out of it.
        {
          const Look wide_look = look_from({0.0, 4.0, -3.0}, {1.2, 0.0, 0.0}, true, false);
          const Surfaces metal = surfaces_of({{0.5f, METAL, 0.02f}});
          Pass by_picture;
          CHECK(drawn_pass(&by_picture, false, {{"&& defined(RT_HIT_MATERIALS) && !defined(SCREEN_ROUTE) && !defined(GI_RTXDI)", "&& defined(RT_HIT_MATERIALS) && !defined(GI_RTXDI)"}}, {L"SCREEN_ROUTE"}));
          for (const bool wide : {true, false}) {
            ShineRun run = {.scene = &near_wall, .look = wide ? &wide_look : &above_look, .surfaces = &metal, .light = 0};
            const auto counts = [&](size_t index) {
              const Texel& at = wide_look.at[index];
              return !wide || (at[1] < 1e-3f && std::abs(at[2]) < 6.f && at[0] > 0.f && at[0] < 3.9f);
            };
            const Means own = sums_of(nullptr, &reflect_pass, alone(run), 8, counts).shine;
            for (const bool screen : {false, true}) {
              if (screen && !wide) continue;
              run.screen = screen;
              const double shine = apart(sums_of(screen ? &by_picture : &drawn_bounce, &drawn_reflect, run, 16, counts).shine, own);
              told((shine <= 0.01) == !screen, std::string("S E11 a red wall in the sun, ") + (wide ? "in the picture" : "out of it") + ": the shine at most " + percent(shine) + " off"
                                                    + (screen ? ", CONTROL a kernel whose hits take the picture's light" : ""));
            }
          }
        }

        // E12: the noise of a pixel, one frame, as E12's: over two rays of their own from n.v .8, and over E's from n.v .15, where the shine's chance (its Fresnel at
        // n.v) is far over its part of a rough stone's light.
        const auto noise_of = [&](Pass* bounce, Pass* reflect, ShineRun run) {
          std::vector<Stats> pixels(run.surfaces->count);
          for (run.frame = 1; run.frame <= 4; ++run.frame) {
            const Brought brought = bring(bounce, reflect, run);
            for (size_t index = 0; index < brought.matte.size(); ++index) {
              const size_t surface = run.surfaces->At(index);
              pixels[surface].Add(brought.matte[index][1] * run.surfaces->each[surface].albedo + brought.shine[index][1]);
            }
          }
          std::vector<double> noise(pixels.size());
          std::ranges::transform(pixels, noise.begin(), [](const Stats& stats) { return stats.Error() * std::sqrt(stats.count) / stats.Mean(); });
          return noise;
        };
        {
          struct Bar {
            const char* name;
            double most;      // without the roulette; 0: told alone
            double reckoned;  // with it
          };
          constexpr std::array<Bar, 8> BARS = {{{"stone .3", 1.4, 1.09}, {"stone .6", 1.4, 1.09}, {"dark metal", 1.2, 1.23}, {"metal .3", 1.2, 1.02}, {"metal .6", 1.2, 1.02},
                                                {"metal without a colour", 1.1, 1.00}, {"dark stone", 0.0, 1.43}, {"half metal", 0.0, 1.33}}};
          const Surfaces eight = surfaces_of({{0.3f, STONE, 0.3f}, {0.6f, STONE, 0.3f}, {0.6f, DARK_METAL, 0.05f}, {0.3f, METAL, 0.02f}, {0.6f, METAL, 0.02f}, {0.6f, METAL, 0.f}, {0.6f, STONE, 0.05f}, {0.5f, HALF_METAL, 0.3f}});
          const Look seen = look_from(eye_at(std::asin(0.8) * 180.0 / PI), {}, false, false);
          const ShineRun run = {.scene = &closed_scene, .look = &seen, .surfaces = &eight};
          const Edit no_roulette = {"roulette_runs = (lights_in_bounce & LIGHTS_ONE_RAY) == 0u;", "roulette_runs = false;"};
          Pass plain_bounce;
          CHECK(shine_pass(&plain_bounce, false, {no_roulette}));
          for (const bool shipped : {false, true}) {
            const std::vector<double> two = noise_of(shipped ? &bounce_pass : &plain_bounce, &reflect_pass, alone(run));
            const std::vector<DrawnArm> arms = shipped ? std::vector<DrawnArm>{{}, {"the roulette by the matte colour", {{drawn_roulette, "roulette_colour = shine.drew ? (guide_albedo[id].rgb / drawn_chance) : "}}}}
                                                       : std::vector<DrawnArm>{{nullptr, {no_roulette}}, {"the lobes drawn half and half", {no_roulette, {"return (both < 1e-7f) ? 0.f : (shine / both);", "return 0.5f;"}}}};
            CHECK(each_arm(arms, [&](bool, Pass* bounce, Pass* reflect) {
              const std::vector<double> one = noise_of(bounce, reflect, run);
              bool holds = true;
              std::string line = std::string("E12 the noise of a pixel over two rays'") + (shipped ? "" : ", no roulette") + ":";
              for (size_t surface = 0; surface < BARS.size(); ++surface) {
                const double ratio = one[surface] / two[surface];
                holds = holds && (shipped ? (std::abs(ratio - BARS[surface].reckoned) <= 0.02) : (BARS[surface].most == 0.0 || ratio <= BARS[surface].most));
                line += std::string(" ") + BARS[surface].name + " " + number(ratio);
              }
              return Measured{{holds}, line};
            }));
          }
        }

        // The shine's chance as RTX Remix has it (SHINE_CHANCE_WHOLE), in either form.
        std::array<std::array<Pass, 2>, 2> by_whole;  // [both lobes lit, the drawn one alone][bounce, reflections]
        for (size_t form = 0; form < by_whole.size(); ++form) {
          for (const bool reflections : {false, true}) {
            CHECK((form == 1) ? drawn_pass(&by_whole[form][reflections], reflections, {}, {L"SHINE_CHANCE_WHOLE"}) : shine_pass(&by_whole[form][reflections], reflections, {}, {L"SHINE_CHANCE_WHOLE"}));
          }
        }
        // E12b: in the striped room within .05 of what two readers reckoned (else the reckoning is wrong); under an even open sky, whose light an ended path
        // keeps, told beside the second one's numbers. No bar for the look. Each form's noise is over its own mean: with that chance a metal's matte light gets no
        // ray, which the drawn lobe alone loses.
        {
          constexpr std::array<const char*, 6> NAMES = {"stone .4", "stone .7", "stone 1", "dark stone .7", "half metal .7", "metal .7"};
          struct Reckoned {
            bool striped;
            bool whole_chance;
            std::array<double, 6> ratio;
          };
          constexpr std::array<Reckoned, 4> RECKONED = {{{true, false, {1.17, 1.59, 1.64, 1.57, 1.10, 1.00}},
                                                         {true, true, {1.07, 1.07, 1.07, 1.05, 1.02, 1.00}},
                                                         {false, false, {1.65, 3.51, 3.17, 3.32, 1.76, 1.00}},
                                                         {false, true, {1.39, 1.28, 1.81, 1.13, 1.21, 0.99}}}};
          const Surfaces six = surfaces_of({{0.4f, STONE, 0.3f}, {0.7f, STONE, 0.3f}, {1.f, STONE, 0.3f}, {0.7f, STONE, 0.1f}, {0.7f, HALF_METAL, 0.3f}, {0.7f, METAL, 0.02f}});
          for (const auto& [striped, whole_chance, reckoned] : RECKONED) {
            const ShineRun run = {.scene = striped ? &closed_scene : &open_scene, .look = &flat_look, .surfaces = &six, .sky = grey_sky.Get()};
            const std::vector<double> both = whole_chance ? noise_of(&by_whole[0][0], &by_whole[0][1], run) : noise_of(&bounce_pass, &reflect_pass, run);
            // The other chance's drawn lobe over the same E: the planted fault.
            for (const bool other : {false, true}) {
              const bool by_whole_chance = whole_chance != other;
              const std::vector<double> alone_lit = by_whole_chance ? noise_of(&by_whole[1][0], &by_whole[1][1], run) : noise_of(&drawn_bounce, &drawn_reflect, run);
              bool holds = true;
              std::string line = std::string("S E12b seen flat, ") + (striped ? "a striped room" : "an even open sky") + (whole_chance ? ", RTX Remix's chance" : "") + ": the noise over both lobes':";
              for (size_t surface = 0; surface < NAMES.size(); ++surface) {
                const double ratio = alone_lit[surface] / both[surface];
                holds = holds && std::abs(ratio - reckoned[surface]) <= 0.05 && (!whole_chance || ratio <= 1.1);
                line += std::string(" ") + NAMES[surface] + " " + number(ratio) + " (" + number(alone_lit[surface]) + ", reckoned " + number(reckoned[surface]) + ")";
              }
              if (striped) {
                told(holds == !other, line + (other ? ", CONTROL the other chance" : ""));
              } else if (!other) {
                std::printf("TOLD 35 %s\n", line.c_str());
              }
            }
          }
        }

        // E1 and E2 with that chance, in either form. A lobe whose part is at most .01 gets no ray: metals lose their matte light with the drawn lobe alone, told
        // and not judged. The last surface's shine is under .01 by its light and over it by its Fresnel: it keeps its ray.
        {
          const Surfaces asked = surfaces_of({{0.3f, STONE, 0.4f}, {0.6f, STONE, 0.4f}, {0.3f, METAL, 0.02f}, {0.6f, METAL, 0.02f}, {1.f, STONE, 0.4f}, {1.f, 50, 0.4f}});
          const std::array<const Look*, 2> looks = {&above_look, &low_look};
          std::array<Sums, 2> own;
          for (size_t look = 0; look < looks.size(); ++look) own[look] = sums_of(&bounce_pass, &reflect_pass, alone({.scene = &near_wall, .look = looks[look], .surfaces = &asked}), 8, everywhere);
          Pass by_light_alone;
          CHECK(drawn_pass(&by_light_alone, false, {{"const float2 asked = float2(parts.x, max(parts.y, Luminance(MaterialShineFresnel(f0, n_dot_v))));", "const float2 asked = parts;"}}, {L"SHINE_CHANCE_WHOLE"}));
          struct Form {
            const char* name;
            const char* fault;
            Pass* bounce;
            Pass* reflect;
          };
          for (const auto& [name, fault, bounce, reflect] : {Form{"both lobes lit", nullptr, &by_whole[0][0], &by_whole[0][1]}, Form{"the drawn lobe alone", nullptr, &by_whole[1][0], &by_whole[1][1]},
                                                             Form{"the drawn lobe alone", "the shine dropped by its light alone", &by_light_alone, &by_whole[1][1]}}) {
            double shine = 0.0;
            double matte = 0.0;
            double lost = 0.0;
            for (size_t look = 0; look < looks.size(); ++look) {
              const Sums now = sums_of(bounce, reflect, {.scene = &near_wall, .look = looks[look], .surfaces = &asked}, (fault == nullptr) ? 16 : 4, everywhere);
              Means judged = own[look].matte;
              for (const size_t metal : {size_t{2}, size_t{3}}) {
                judged[metal] = {};
                const auto whole = [&](const Sums& sums) { return sums.matte[metal][1].Mean() * asked.each[metal].albedo + sums.shine[metal][1].Mean(); };
                lost = std::max(lost, 1.0 - whole(now) / whole(own[look]));
              }
              shine = std::max(shine, apart(now.shine, own[look].shine));
              matte = std::max(matte, apart(now.matte, judged));
            }
            told((shine <= 0.01 && matte <= 0.01) == (fault == nullptr), std::string("S E1 E2 RTX Remix's chance, ") + name + ": the shine at most " + percent(shine) + " off, the matte light but the metals' " + percent(matte)
                                                                                + "; of a metal's whole light lost " + percent(lost) + control(fault));
          }
        }

        // E14: no number breaks under a light of 10,000 or one without end: the matte light and its sky are exactly 0 where the shine drew, no half of the store is
        // infinite; and none of a dim light's shine is lost (a level at which a plain cut would take 1.8 %).
        {
          const Surfaces black_metal = surfaces_of({{0.25f, METAL, 0.f}});
          const Surfaces rough_black_metal = surfaces_of({{0.6f, METAL, 0.f}});
          const ShineRun dim_run = {.scene = &closed_scene, .look = &above_look, .surfaces = &rough_black_metal, .light = 2, .level = 2.0e-6f};
          const Means own = sums_of(nullptr, &reflect_pass, alone(dim_run), 4, everywhere).shine;
          CHECK(each_arm({{}, {"the matte light's sum without its guard", {{"    if (first_weight > 0.f)\n#endif\n#if defined(SMOKE_LIT)\n    arriving", "    if (true)\n#endif\n#if defined(SMOKE_LIT)\n    arriving"}}, {}, 1},
                          {"no upper end", {{"all(isfinite(light)) ? min(light, 65504.f) : 0.f", "light"}}, {}, 2}, {"the plain store", {{"NearestHalf(float4(all(isfinite(", "(float4(all(isfinite("}}, {}, 3}},
                         [&](bool, Pass* bounce, Pass* reflect) {
                           size_t broken = 0;
                           size_t not_black = 0;
                           size_t endless = 0;
                           for (const float level : {1.0e4f, std::numeric_limits<float>::infinity()}) {
                             ShineRun run = {.scene = &closed_scene, .look = &above_look, .surfaces = &black_metal, .light = 2, .level = level};
                             for (run.frame = 1; run.frame <= 2; ++run.frame) {
                               const Brought bright = bring(bounce, reflect, run);
                               const std::vector<uint8_t> bytes = read(kept_texture.Get(), 8);
                               for (size_t index = 0; index < bright.matte.size(); ++index) {
                                 for (size_t channel = 0; channel < 3; ++channel) {
                                   broken += (std::isfinite(bright.matte[index][channel]) && std::isfinite(bright.shine[index][channel])) ? 0 : 1;
                                   not_black += (bright.matte[index][channel] == 0.f) ? 0 : 1;
                                   uint16_t half = 0;
                                   std::memcpy(&half, bytes.data() + index * 8 + channel * 2, 2);
                                   endless += ((half & 0x7C00u) == 0x7C00u) ? 1 : 0;
                                 }
                               }
                             }
                           }
                           const double dim = apart(sums_of(bounce, reflect, dim_run, 4, everywhere).shine, own);
                           return Measured{{broken == 0, not_black == 0, endless == 0, dim <= 0.005}, "E14 no matte colour: " + std::to_string(broken) + " numbers broken under a light of 10,000 and one without end, the matte light not 0 in "
                                                                                                         + std::to_string(not_black) + ", " + std::to_string(endless) + " infinite in the store, the shine of a dim light " + percent(dim) + " off"};
                         }));
        }
        // And its sky: the matte light's without end, the shine's red.
        {
          Look endless_look = low_look;
          std::vector<Texel> numbers(16);
          numbers[0] = {to_sun[0], to_sun[1], to_sun[2], 1.f};
          numbers[1] = {0.f, static_cast<float>(eye_at(low).y), static_cast<float>(eye_at(low).z), 1.f};
          numbers[2][3] = 1.f;  // texel 3's w 0: the matte sky is light_kept[0], as it is
          endless_look.sun = filled(DXGI_FORMAT_R32G32B32A32_FLOAT, numbers, 16, 1);
          std::array<Texel, 5> endless_light = kept_light;
          endless_light[0].fill(std::numeric_limits<float>::infinity());
          const ComPtr<ID3D12Resource> endless_kept = buffer(sizeof(endless_light), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COMMON, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS);
          staging.push_back(upload(endless_light.data(), sizeof(endless_light)));
          list->CopyBufferRegion(endless_kept.Get(), 0, staging.back().Get(), 0, sizeof(endless_light));
          CHECK(execute());
          CHECK(each_arm({{}, {"the matte sky's sum without its guard", {{"    if (first_weight > 0.f)\n#endif\n    if (first_distance >= 1e29f) sky", "    if (true)\n#endif\n    if (first_distance >= 1e29f) sky"}}}},
                         [&](bool, Pass* bounce, Pass* reflect) {
                           const Brought bright = bring(bounce, reflect, {.scene = &open_scene, .look = &endless_look, .surfaces = &grid, .kept = endless_kept.Get(), .open = true});
                           size_t wrong = 0;
                           size_t lit = 0;
                           for (size_t index = 0; index < bright.open.size(); ++index) {
                             const float sky = bright.open[index][1];
                             wrong += (std::isfinite(sky) && (bright.distance[index] <= 0.f || sky == 0.f)) ? 0 : 1;
                             lit += (sky == 65504.f) ? 1 : 0;
                           }
                           return Measured{{wrong == 0 && lit * 10 > bright.open.size()}, "E14 a matte sky without end: " + std::to_string(wrong) + " pixels wrong (no number, or not 0 where the shine drew), " + std::to_string(lit) + " at its end of 65504"};
                         }));
        }
      }
    }
  }

  // 26, last of all: the helper's views of Ray Reconstruction's specular albedo, each in the format its own line names, on the add-on's
  // texture. A view the texture can not have is an invalid call: the device is gone, and nothing can run behind the planted one.
  if (asked_for({26})) {
    std::ifstream file(repository + "\\src\\games\\twattila\\dlaa_helper\\rt_d3d12.hpp");
    const std::string helper((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    std::vector<std::string> views;
    constexpr std::string_view PLACE = ", SPECULAR_ALBEDO_WRITTEN);";
    for (size_t at = helper.find(PLACE); at != std::string::npos; at = helper.find(PLACE, at + 1)) {
      const size_t call = helper.rfind("Written(", at);
      CHECK(call != std::string::npos);
      views.push_back(helper.substr(call, at - call));
    }
    CHECK(views.size() >= 3);
    const ComPtr<ID3D12Resource> guide = texture(64, 64, DXGI_FORMAT_R11G11B10_FLOAT);
    CHECK(guide != nullptr);
    const D3D12_DESCRIPTOR_HEAP_DESC one_view = {.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, .NumDescriptors = 1};
    ComPtr<ID3D12DescriptorHeap> heap;
    CHECK(SUCCEEDED(device->CreateDescriptorHeap(&one_view, IID_PPV_ARGS(&heap))));
    for (const bool planted : {false, true}) {
      size_t of_another_format = 0;
      for (const std::string& view : views) {
        const bool own = !planted && view.find("AlbedoFormat(") != std::string::npos;
        of_another_format += own ? 0 : 1;
        const D3D12_UNORDERED_ACCESS_VIEW_DESC desc = {.Format = own ? guide->GetDesc().Format : DXGI_FORMAT_R8G8B8A8_UNORM, .ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D};
        device->CreateUnorderedAccessView(guide.Get(), nullptr, &desc, heap->GetCPUDescriptorHandleForHeapStart());
      }
      const HRESULT removed = device->GetDeviceRemovedReason();
      const bool passed = (removed == S_OK) != planted;
      std::printf("%s 26 the helper's views of Ray Reconstruction's specular albedo%s: %zu of %zu not in the texture's own format, the device %s (0x%08X)\n", passed ? "PASS" : "FAIL",
                  planted ? ", CONTROL 8 bits a channel" : "", of_another_format, views.size(), (removed == S_OK) ? "lives" : "is gone", static_cast<unsigned int>(removed));
      if (!passed) ++failures;
    }
  }

  CHECK(any_asked);  // a number that no part has
  std::printf("%s\n", (failures == 0) ? "ALL PASSED" : "SOME FAILED");
  return tw_test::AtTheEnd((failures == 0) ? 0 : 1);
}
