# Total War: WARHAMMER (RenoDX HDR, ATN)

## Next release: notes draft

- Changed: **Smooth Banner Shadows** is gone: banners and other cloth shade themselves in ray-traced sun shadows as everything else does, as in
  NVIDIA's own programs. Folds cast their shadow on the cloth again. (Not run in game.)
- Changed: Settings preset **Off** shows the game's own picture. The graphics rows stay as you set them.
- Fixed: the Winds of Magic globe could show broken pixels. (Not run in game.)
- Fixed: with the in-game MSAA on, ray-traced shadows no longer switch off **Screen-Space Shadows** for rays that never
  come. (Not run in game.)
- Fixed: **Two Shadow Cascades Under Rays** goes back to all of the game's shadow cascades when the rays can't run any more
  (the helper missing, or the in-game MSAA on), instead of leaving far shadows out at every start. (Not run in game.)
- Fixed: on the campaign map the **Light Bounce** and **Path-Traced Ambient** no longer shine through the painted rivers and borders: the
  land's own light showed in them. (Not run in game.)
- Fixed: **Water Caustics (Experimental)** did nothing on the battle's water. It stays off by default. (Not run in game.)
- Fixed: **Smoke Shadows**: rain, snow, sparks and flying debris cast none any more. (Not run in game.)
- Fixed: with **Ray Reconstruction** on and Water Reflections off, it took the ground under water for the water. (Not run in game.)
- Fixed: **Rarer Objects in the Rays** went off, and stayed off, with Reset, No RT/PT and RT/PT: objects the game tessellates then
  had no shadow under ray-traced shadows. The three buttons keep it on now; a saved Off is cleared once more. (Not run in game.)
- Fixed: below 100 % render scale (every DLSS mode but DLAA) what lies under rivers, lakes and the sea wobbled too far with the
  waves, twice as far at Performance. It moves as at 100 % now, up to the right and bottom edge of the screen. (Not run in game.)
- Fixed: with DLSS, FSR or XeSS below 100 %, **GT-VBAO**'s shade in corners reached too far (twice at Performance) and leaned to
  one side. (Not run in game.)
- Fixed: **SMAA** and **CMAA2** no longer run twice a frame: edges are smoothed once, as meant, at half the cost. (Not run in
  game.)
- Fixed: **DLSS**, **FSR**, **XeSS** and CMAA2 got the picture in a wrong curve, in HDR and in SDR: the darkest tones were lost
  (DLSS at preset K, FSR, XeSS) or off; SMAA missed edges in the dark. (Not run in game.)
- Changed: the mod needs the game's DirectX 11 mode. In its DirectX 12 mode the picture now stays the game's own; before, its
  colours came out wrong. (Not run in game.)
- Fixed: **Peak** goes down to 100 nits: a display under 400 nits was set back to 400 at each start.
- Fixed: **Fog Strength** and **Fog & Sky Smoothing** also work in battles with the game's MSAA on. (Not run in game.)
- Fixed: **skin**, where the game draws it with its own skin material, takes the Light Bounce in its own colour, and Ray
  Reconstruction gets its real surface. (Not run in game; no recorded frame has such skin.)
- Changed: at the first start RenoDX turns off ReShade's own add-ons **Generic Depth** and **Effect Runtime Sync**, once, from the
  next game start on. RenoDX uses neither, and Generic Depth costs a little speed. ReShade effects that need depth (MXAO, ray-traced
  GI) need Generic Depth: turn it on again on ReShade's Add-ons page and restart; it then stays on. (Not run in game.)
- Changed: with ray-traced reflections, **Ray Reconstruction** is told that the roughest surfaces, which get no reflection ray,
  have no reflection, as NVIDIA's own programs do; before, it was told one infinitely far away. (Not run in game.)
- New: **Torch and Fire Shadows** also takes the spot lights: walls and units block them. Every other torch the game can draw (on
  soldiers, at lower shader levels, with the game's own torch shadows) is known to the rays too. (Not run in game.)
- Changed: on the campaign map the rays' ranges given in metres (ambient occlusion, bounce, reflections, lights, grass,
  units) follow the map's scale: one map unit counts as 25 m.
- Changed: settings saved at an old standard value move to the new one once: Auto Thickness, Texture LOD Bias on All
  Textures and NVIDIA Reflex on, Balanced ReSTIR Light Ray Traced, Ray-Traced AO Range 50 m (was 6 m), Ray-Traced Shadow Softness.
  Set them again if you liked yours better (NVIDIA Reflex On + Boost too).
- Changed: **Balanced ReSTIR Light** is Ray Traced by default, with Reset and with **RT/PT**, as RTX Remix at its High and
  Ultra quality: bounce light right beside objects is no longer a little dark. A little heavier than Basic. A preset saved at
  Basic, the old default, takes it once; pick Basic again under Global Illumination's More Options if you want it. Off stays.
- Changed: Ray Reconstruction's presets D and E are gone; a setting saved at one of them moves to NVIDIA's default.
- Changed: **DLSS Ray Reconstruction** is on by default (NVIDIA's Default) and runs only while something is ray-traced. A saved Off, the
  old default, goes on once; turn it off again if you liked that better. (Not run in game.)
- Removed: **Torch and Fire Light / Shadows from Path Tracing** and **Torch Shadows Follow the Camera** (all experimental, off unless you
  turned them on). **Torch and Fire Shadows** and **Torch Light in Path-Traced GI** stay. (Not run in game.)
- Fixed: **Gamma Correction** on an SDR monitor shows the gamma 2.2 look in every Rendering Mode. Its dark tones came out too
  light there.
- Changed: on the campaign map **Ambient Occlusion** (GT-VBAO) takes its Radius and Thickness at the map's scale: shade at the
  foot of trees, towns and cliffs instead of a wide haze over whole valleys. Battles look as before. (Not run in game.)
- Changed: on the campaign map screen-space **Global Illumination** takes its Radius and Thickness at the map's scale: light near
  what throws it instead of over whole valleys. Battles look as before. (Not run in game.)
- Changed: **Steadier Water Reflections** takes lone bright or dark dots out of calm water the way NVIDIA's denoiser does. Seen with
  **Softer Water Reflections** off. (Not run in game.)
- Fixed: **Screen-Space Shadows** with Resolution below Full lay up to half a pixel too far left and up. (Not run in game.)
- Changed: **Torch and Fire Shadows** choose their lights the way NVIDIA does: bright and near ones first, those behind you last.
  (Not run in game.)
- Fixed: one broken pixel could stay as a growing black or bright spot (TAA, Global Illumination, reflections).
  (Not run in game.)

### Ray-Traced AO at Half Resolution (NVIDIA) (2026-12-18; built only, not run in game)

- New: **Ray-Traced AO Rate** has a third value, **Half Resolution (NVIDIA)** (`RayTracedAOQuarter` 2): NVIDIA's
  ray-traced AO (RTXPT), one ray for every 2 x 2 pixels from the scene's own surface directions, cleaned over
  neighbours and frames. Needs the new helper; older helpers run it as Quarter.
- New: **Check AO Guides (One Frame)** (a test button): with Half Resolution (NVIDIA), checks one frame that its
  surface directions match the ones Ray Reconstruction gets; the result goes to ReShade's log.
- Removed: **AO under Ray Reconstruction** (`RayTracedAoReblur`): under Ray Reconstruction the AO always keeps Light
  History, as in NVIDIA's samples (no NRD under Ray Reconstruction). A saved REBLUR is ignored.
- Changed: **Ray-Traced AO Range** defaults to NVIDIA's 50 m (was 6 m; a row saved at 6 m is cleared once; 6 m and
  less stay on the row) and goes up to NVIDIA's 200 m (was 10 m; older helpers stop at 100 m). Path-Traced AO looks
  as far for what blocks its sky (at most the Light Bounce's range).

### Balanced ReSTIR Light Basic by default (2026-12-11; built only, not run in game)

- Changed: Balanced ReSTIR Light (Experimental) is now Basic by default and in the RT/PT preset: Path Tracing's
  ReSTIR GI uses RTXDI's Basic bias correction. About 0.2 ms heavier. A row saved at Off is cleared once; a saved Raytraced stays.

### Torch shadows under Ray Reconstruction (2026-11-28; built only, not run in game)

- Fixed: **torch and fire shadows under DLSS Ray Reconstruction with more than 1 ray a pixel** (Rays a Pixel) use
  white noise, as NVIDIA's Ray Reconstruction guide asks, instead of a screen-space pattern. At 1 ray a pixel and
  without Ray Reconstruction nothing changes.
- New: **Torch Shadow Sampling**, with the torch rows: NVIDIA (default) or Gradient (the older pattern).

### Open-items round (2026-11-22; built only, not run in game)

- New: **Path-Traced Reflection Occlusion** (0 - 1, default 1, under Path-Traced Ambient without Specular Occlusion or
  the rays' reflections), Attila's row: reflections darken where something blocks the sky, from the traced specular
  occlusion in place of the game's screen-space AO (ours replaces the game's). 0: the game's AO as before. With the
  rays' reflections on nothing changes. WARP (test/tw_warhammer_shaders part 32): strength 1 bit-identical
  to the resolve before the row in 28672 of 28672 texels (7 runs), 0 / 0.5 as expected.
- Fixed: **DLAA / DLSS and CMAA2** work in the frame's own curve (2.2 with Gamma Correction on), as Attila and Pharaoh.
- Changed: **Ray Reconstruction's specular guide** is the view-dependent albedo (Attila's Fresnel, RrSpecularAlbedo);
  water keeps its bare colour. WARP (part 33): 24 of 24 within 1e-4 (largest 7e-06), other guides bit-identical.
- PsychoV35's sliders start from the game's response (V35_GAME_RESPONSE, shared.h WH1_V35_*). The WARP fit (the V35
  recipe, minimax of Contrast / Shadows / Saturation / Highlight Contrast against Rendering Mode SDR through t00 D275C403
  -> t01 10759AE3; level B: identity S-curve, black 0 / white 1, whiteout 0 / 10) finds Musa's own the best: grey within
  0.3 % (0.21 - 1 nits x0.997..x1.003, 1 - 15 x0.999..x1.002, 15 - 100 x1.000), colour 1 - 30 nits x1.000; an S-shaped
  S-curve the same (within 3 % up to 100 nits). They stay 1 (no change). Upper mid colour (30 - 150 nits) x1.27, not fitted.
  The comparison's control: a known-wrong set (1.01 / 0.57 / 0.91 / 0.93) misses by 33.1 % (must miss 5 %).
- Fixed: **Bend Screen-Space Shadows and the rays' sun shadows now reach the software / hardware pcf shadow builds**
  (with the screen-space shadows' patch of them, f7fb7a901): under the rays' sun shadows those builds take the rays'
  shadow alone (the 12 Shader Model 4.1 sun shaders join the far-plane route at the atlas's t1), not the rays' times the
  game's shadow maps.
- Fixed: **the gather 4.1 shadow builds** (6 sun shaders, 27AF3D62 among them) join the same route (they take the rays'
  shadow alone once the screen-space shadows' patch reaches them; until then they keep the game's maps).
- Fixed: on that route every build that reads the atlas through a plain sampler (software / pcf, gather 4.1) gets our
  point CLAMP sampler at s1 during the sun draw (the game's address mode was never checked: a zero border would have
  shadowed everything). The gather 5.0 builds keep the game's comparison sampler.
- Corrected: **Smooth Banner Shadows** has been on by default since 2026-11-17 (the lines below that say Experimental /
  off are history).
- In game: under Path-Traced Ambient a dark doorway or forest edge (no bright sky in it; at 0 as before); Gamma Correction
  on with DLAA and CMAA2 (no darker or brighter edges than off).

### Specular Occlusion with other rays (2026-11-18; built only, not run in game)

- Changed: **Ray-Traced Specular Occlusion** works only with another ray-traced effect on, as Attila's; alone it is off
  and greyed out, the game's look as with the row off (alone it started the whole ray tracing for itself: in Attila
  ~3 ms of render CPU and the helper's scene build for a 0.35 ms pass). With another effect on, and in the RT/PT preset:
  unchanged.

### Shared round 2 (2026-11-17; built only, not run in game)

- New: **Exact Depth Samples (Experimental, off)**, under GT-VBAO's More Options: each sample takes the depth at its own
  place between pixels (where the four pixels around it lie on one plane), so open ground seen at a low angle no longer
  shades itself. Off: the nearest pixel's depth, as before. `tw_gtvbao_exact` (WARP): off the build before's bits;
  CONTROL on changes 9749 values.
- Changed: the presets **Reset**, **No RT/PT** and **RT/PT** also turn **Texture LOD Bias on All Textures** on
  (ATN: the LOD bias for everything on in every game; on by default already). The bias's level (Matched / Sharper /
  Sharpest) stays yours; the row set off by hand stays off until a preset is pressed.

### Replace round (2026-11-16, tw1_; built only, not run in game)

- **The rays always replace the shadow maps** (ATN: ours replaces the game's; "If it is on by default, then get rid of
  that slider"): under ray-traced sun shadows the hardware gather 5.0 sun shaders take the rays' shadow alone, not the
  rays' times the game's shadow maps; the Rays Replace Shadow Maps row is gone (a saved value is cleared once and never
  read). The Shader Model 4.1 builds (software / hardware pcf and gather 4.1 shadows) kept the game's maps then; since
  2026-11-22 they take the rays' shadow alone too (Open-items round). WARP part 29: t49 0 / 1 bit for bit the game's lit / shadowing atlas; CONTROL the multiply differs.
- **One occlusion a reflection** under Ray-Traced Specular Occlusion and the rays' reflections (as Attila's 6c6c7559): the
  SSR resolve now gets the AO the sun draws read (t45), so the scene's share of the cubes' light comes off as the sun
  draws put it in. WARP part 30: 4096 of 4096 as expected in every case; CONTROLS the resolve as it was 4096.
- Code only: one psycho_test31.hlsli (Attila's; 33 of 34 shaders the same bytes, ssr00 the change above).
- In game: a battle with Shadows DXR, the row on and off at each in-game shadow quality (no shadow-map steps under the
  rays' shadows; which sun shader draws); wet stone and metal with Specular Occlusion and RT reflections (darker only once).

### Fix round (2026-11-16, the skill audit's rows; built only, not run in game)

- **GT-VBAO leaves the game's AO sweep and collect out** (0C83DB37 / 38F6D9B6: their outputs' only reader is the blur GT-VBAO
  replaces; census 34 of 36 traces). WARP part 26: ours 0 of 3072 texels apart whatever they held; CONTROLS 3072 / 1024.
- **New: Smoke Shadows without rays (Experimental, off)**, as Warhammer II's (twattila/smoke_map from the rays' particle stream).
- **New: Smooth Half-Size Particles (Experimental, off)** at the game's half-size particle upsample E88CBE3C, as Warhammer II's.
- **Time Each Pass (One Frame)** button (wh1_pass_timing.txt) and the **Pixel trace** (warhammer_pixel_trace.txt), as
  Attila's / Warhammer II's.
- Reset, Recommended and SDR write Sky Debanding Off; their tooltips say Peak / Paper White / UI / Settings Mode / output are
  kept. The in-game Gamma / Brightness line is page 1's first. Video AutoHDR / Dithering only with HDR output. About is the
  shared credits line (the auto thickness after Bjorn Ottosson, Microsoft Detours added).
- Code only: Modded Auto Exposure's hooks shared with Warhammer II (twwarhammer2/modded_auto_exposure.hpp); one
  psycho_test30.hlsli (Attila's; all 87 WH1 / WH2 shaders the same bytes).
- Proven offline: test/tw_warhammer_shaders PASS (parts 1 - 28); test/tw_vanilla_exact now also the sky (46AF3935 / 1DEF50A9) and
  the vignette 792693E9 against the game's bytes: EXACT, 0 apart, the failing controls caught (sky 0.38, vignette 0.0039). The cinematic 8E4C7248 is not bit-exact by design (the
  video decoded at 2.2, encoded with the frame's gamma).
- In game: Smoke Shadows without rays in a burning siege; Smooth Half-Size Particles over smoke at DLSS Performance; Time Each
  Pass with GT-VBAO on (the two skipped passes' time).
- Not done: one occlusion a reflection under Ray-Traced Specular Occlusion (Attila's 6c6c7559): WH1's resolve 6B80E35B binds no
  AO (the sun draws carried it into the scene) and adds the occlusion as AO + t46 - 1, so the fix needs the sun's AO at the
  resolve. Rays Replace Shadow Maps stays Experimental (no offline proof of the replace path yet).

### Ray-Traced AO in place of the game's (2026-11-16; built only, not run in game)

- **Ray-Traced AO replaces the game's SSAO and GT-VBAO** (ATN: never on top of them): the former Rays' AO Alone row
  (Experimental, off) is now always on and gone, a saved value ignored, as Warhammer III's. While the rays feed the sun's
  `t_ssao`, the game's four SSAO passes are left out and its collect's output cleared to open, so the sun reads the rays'
  AO alone (the AO reader census: the sun draws only). The page's AO method keeps GT-VBAO's setting under the rays (as
  Attila's): GT-VBAO isn't drawn under Ray-Traced or Path-Traced AO; under Path-Traced AO the game's SSAO still occludes
  the sun's cube reflection, as before.
- Proven offline: test/tw_warhammer_shaders part 15 (the cleared target gives the combine the traced visibility exactly;
  the combine's in-place path keeps the AO's other channels bit for bit; CF0C5118 / 230F2241 read t_ssao's red only), and
  the dump: all 30 sun draws with an AO slot read only its red.
- In game: a battle with Ray-Traced AO: corners lighter than before (no SSAO under the rays' AO), no frame without AO when
  turning the camera; GT-VBAO and the game's SSAO unchanged without rays.

### Gamma Correction in every mode (2026-11-16; built only, not run in game)

- **Gamma Correction** (same row, on by default) now also acts in the HDR modes, as Attila's and Thrones': the game's
  gamma 2.0 picture as a gamma 2.2 display shows it (deeper shadows; PsychoV35 at Paper White 203: 1 % grey 2.03 -> 1.28
  nits, 5 % 10.15 -> 7.52, 18 % 36.54 -> 30.78, Peak still Peak). The row shows in every Rendering Mode. Rendering Mode SDR
  on an HDR display: On is now that gamma 2.2 picture too (before: the brighter gamma 2.0 one, now Off); on an SDR display
  nothing changes. The swap chain proxy decodes the frame with its gamma (twattila/frame_gamma.hlsli: 2.2 on, 2.0 off);
  the lens flares and the cinematics encode with it, so at Lens Flare 1 and Paper White = UI the game's own add stays exact.
- Proven offline: test/tw_vanilla_exact (Vanilla still the game's bytes; the Gamma Correction check on every shader it
  changes, every Rendering Mode) and test/tw_psychov35 part 7 (off and Rendering Mode SDR the same picture as before, on
  within Peak).
- In game: Rendering Mode SDR and every HDR mode with the row on and off: scene, UI, lens flares, cinematics.

### Parity round 5 (2026-11-14; built only, not run in game)

- Shared step (built only, not run in game): Torch and Fire Light / Shadows from Path Tracing (Experimental, off, as Attila's); Sprite Soldier Shadows (Experimental, off: the sprite soldiers in the rays through a geometry-shader capture, WARP test/tw_rays_captures); Rarer Objects in the Rays (Experimental, off: objects the game tessellates); Faster Smoke Shadow Build (Experimental, off; where Smoke Shadows are).
- Round 2 (built only, not run in game): **Two Shadow Cascades Under Rays (Experimental, off; the rays' More Options, applies after a restart)**, as Attila's: with ray-traced shadows and Skip the Shadow Maps, the highest Shadows setting prepares 2 shadow cascades, as the lowest does, instead of 4 (its count, split distances and tile written as the lowest setting's own; twwarhammer2/shadow_cascades.hpp). Offline: `test/tw_shadow_cascades` over the shipped `warhammer.exe`.

The table: tools/tw/wh1/parity_1114.md (HAVE 28, done now 17, left 2 (other agents' shared steps), needs a trace 3, won't
get 13).

- **Sails and ropes in the rays** (with Ray-Traced shadows): sails (thin: light comes through, as banners) and ropes cast
  ray shadows, captured every frame as Attila's and Rome II's (test part 23). With Shadow Casters Out of View, sails and
  ropes out of view cast too. The sail symbols stay out (they lie on their sail). None of ATN's traces drew them.
- **Light Through Banners** (screen-space shadows) takes the sails too, as Attila's.
- **Render scale**: the screen-space reflections' march (021D7515) at 50% marches as at 100% (part 24): nothing to change.
- **Modded Auto Exposure (Experimental, off)**: Attila's two rows. The exposure's metered brightest point is capped at last
  frame's average x 2^Sensitivity, so the sun or a fire darkens the frame less; the picture's highlights stay (part 25).

Test list (in game, ATN):
1. RT/PT, a scene with sails or ropes (ships, siege equipment): their ray shadows follow them, sails' shadows lighter than
   solid ones; no stray triangles. Shadow Casters Out of View on: sails and ropes behind the camera still shade the view.
2. Modded Auto Exposure on, a battle facing the sun or big fires: the frame darkens less than off; Sensitivity 1 the
   strongest, 8 near the game's; off: as before.
3. Light Through Banners above 0 (Shadows), sails in the sun: light through them as through banners.

Not done: the reflections' march at render scale stops at the texture's edge, not the view's (rays leaving the view's right
or bottom edge march on through what lies there: the game's cleared depth there ends them as at 100%; a 50% trace shows
it). Modded Auto Exposure's effect on the picture is the game's CPU code's (unread): test 2. Sprite soldiers' shadows and
the tessellated mesh wait for the shared steps.

### Parity round 3 (2026-11-14; built only, not run in game)

- **Campaign trees and props' liquid in the rays** (with Ray-Traced shadows): the campaign's trees (rigidcampaigntrees) and
  the liquid in props cast ray shadows, placed as the campaign plants (test part 21). Trees out of view cast none.

Test list (in game, ATN): campaign map with RT/PT: the trees' shadows on the ground follow the sun; no stray triangles.

Not done: Sprite Soldier Shadows (needs a shared geometry shader capture in rt_core), the cloth casters, the tessellated
mesh, the raycast at 50%; Modded Auto Exposure: WH1's exposure points come from the CPU (a luma readback), not a GPU pass.

### Parity round, continuation (2026-11-14; built only, not run in game)

The table now: tools/tw/wh1/parity_1114.md (HAVE 28, done now 12, left 6, needs a trace 3, won't get 12).

- **Grass Height Distance (Experimental, default 1)**: Attila's row. The grass shaders' own distance (grass_PS
  g_inv_lod_distance, 100 m) / the row in the 8 grass shaders as the game creates them, the rays' grass and its motion
  (test part 18).
- **Cut-outs on More Models** now covers props: 6 more pixel shaders that clip at their diffuse map's alpha (alpha test,
  shroud, the buildings' emissive alpha, alpha overlay), through the rigid props' captures with the UV (part 13). Two-layer,
  burning and dissolving masks stay solid.
- **Ray-Traced Water Reflections (Experimental, off; on with RT/PT as Attila's)**: Warhammer III's water pass. The battle
  water is drawn after the sun, so the rays left from the bed under it; now they leave from the water's own surface (test
  part 19). Saved values of the row (hidden at 1 before) are cleared once.
- **Bloom** (Extra, default 1): Attila's row; the bloom added by the tone mapper x the row (part 20). ATN's settings draw
  no bloom (its texture is black in all 36 traces), so 1 and 2 look the same there.

Test list (in game, ATN):
1. Battle with grass, Grass Height Distance 0.5 / 1 / 2: grass shrinks into the ground nearer, as now, farther.
2. RT/PT, Cut-outs on More Models on: alpha-tested props cast ray shadows with their holes; off: solid.
3. RT/PT by a river or lake, Water Reflections on: the far bank and the sky in the water, also off screen; no dark patches
   from the bed; off: as before.
4. Bloom 0 / 1 / 2 in a scene with glow (fire, sun on water, if any bloom shows): less, the game's, more.

Not done (offline possible, the table's smallest steps): sprite soldiers' shadows, cloth and campaign-tree casters, the
tessellated mesh, the raycast at 50%, Modded Auto Exposure (re-opened). Need a trace: the campaign's far terrain, the VFX
brightness rows, the gamma tone mapper 50DEBCD2's bloom at render scale.

### Parity round (2026-11-14; built only, not run in game)

Attila's features against this add-on, feature by feature: tools/tw/wh1/parity_1114.md (HAVE 27, done now 8, left 3,
needs a trace 7, won't get 14, each with its proof).

- **Fog Strength** (Extra): the battle fog's opacity x the row. Corrected: the battle fog E684D54E is drawn in 34 of ATN's
  36 traces (at the render viewport), not "never".
- **Fog Shadows (Experimental, off)**: the battle fog's sun-lit colour x the rays' sun visibility along the view, plus the
  torches' and fires' light in it (Attila's rt_fog, test part 16). Off by default, on with RT/PT as Attila's.
- **Depth of Field** (Extra): the blur size x the row in the four hdr_to_screen shaders with depth of field.
- **Smooth Banner Shadows (Experimental, off then; on by default since 2026-11-17)**: Attila's row (rays_sheets_unselfed).
- **Smoke Shadows (Experimental, off, left out of RT/PT)**: the lit particles (ps_main_high_quality 122F218C with
  vs50_main_instancing 9FD3EC63, drawn in 34 of 36 traces) streamed out for the rays: Warhammer II's quad shader at
  122F218C's slots (its disassembly line for line Warhammer II's with the three slots renamed).
- **Far cards and campaign plants with MSAA**: their shader-model twins (B9C6AA36, C2A5FA81, 1A7891F6: the same code)
  are in the rays too.
- **Unit/Building Indicator Brightness (Experimental, default 1)**: the ground markers (x 30 in HDR), fire arcs (x 12) and
  deployment zones (x 20) x the row in HDR (part 17). Reset writes 1 (it wrote 0.4 to no row before).
- **SDR (monitors without HDR)** preset, the SDR preset on a first start without Windows HDR, GitHub (Downloads) in
  About, as Attila's. Recommended's tooltip says PsychoV35.

Test list (in game, ATN):
1. Battle in fog, Fog Strength 0 / 1 / 2: no fog, the game's, thicker; 1 equals the add-on without the row.
2. Battle in fog with RT/PT, Fog Shadows on: shafts where trees and walls shade the fog, torches glow in it at night;
   off: as before.
3. Battle with smoke (burning buildings, artillery), Smoke Shadows on: soft moving shadows under the smoke on units
   and ground; no black or flickering squares; off: as before.
4. Depth of Field 0 / 1 / 2 in a cinematic or a close camera with the game's DOF on: sharp, the game's, blurrier.
5. Battle at night, Unit/Building Indicator Brightness 0.3 / 1: dimmer markers, fire arcs and deployment zones; SDR: no
   change.
6. MSAA on with RT/PT: far tree cards and campaign plants cast ray shadows as without MSAA.
7. Smooth Banner Shadows on with RT/PT: banners' shadows without self-shadow speckles.
8. A display without Windows HDR, a fresh ReShade.ini: the SDR preset at first start; the SDR button on an HDR display:
   Output SDR, Rendering Mode SDR.

Not done: Grass Height Distance (the grass draws, their motion and their capture each read g_inv_lod_distance: divide
it by the row in all three, a WARP part); the 14 other cut-out masks (per-draw alpha sources: read each discard);
Ray-Traced Water Reflections (WH3's water pass at 44B4A2F0); sprite soldiers' shadows, the campaign's far terrain
CDCF1ADD, the VFX brightness rows, the cloth and campaign-tree casters and the render-scale leftovers (021D7515 below
100%, four tone mappers with bloom) need a trace of the scene that draws them (the table says which).

### AO / SSR reader census (2026-11-14 late morning; built only, not run in game)

- **Reader census from ATN's traces (no new trace)**: tools/tw/wh1/wh1_reader_census.py follows the targets of the game's
  SSAO and SSR passes to every later read in ATN's 36 traces of 2026-11-14 (34 with both; 100%, 50%, 33%; battle and
  campaign): reader_census_wh1.txt. The SSAO is four compute passes (sweep 0C83DB37, collect 38F6D9B6, blurs E3DA9A8D /
  4C1918DA) on two R8 targets; no other pass binds them; its one reader is the sun draws' t_ssao (in the dump only the 30
  directionallight shaders declare it; the traced sun reads the add-on's copy, the AO filter's or the rays' combine). The SSR
  is the hierarchical depth (copy F2CCEF86, 10 gathers 7AA39EE9), two mip chains (preconvolve copy 4D96DAB5 of the scene's
  light, then downscale F9870DE2 and blurs E7A82FC2 / 53E74A97 over it and over the march's hits: 30 passes), the march
  021D7515 and its blurs 4EBDA7FA / 537CAD4B, the resolve 6B80E35B (ours) and the copy into the scene 69A57B14; nothing
  else binds their targets. The half-size depth (gbufferdepth 865B80D7) is the particles' and the alpha composition's too.
  Under the rays' AO the game's SSAO is no double work (the rays' AO multiplies it, "on top of the game's SSAO"); under the
  rays' reflections the march and its blurs were already left out, the depth and the mip chains (42 passes) were not.
- **Skip the Game's Reflection Passes (on by default; Reflections, with Ray-Traced)**: those 42 passes left out while
  the rays' reflections are bound. The resolve reads neither the march's hits nor the light mips then (test part 14: its
  texels bit-identical whatever they hold; without the rays it writes what the game's 6B80E35B does).
- **Rays' AO Alone (Experimental, off; Ambient Occlusion, with Ray-Traced)**: Warhammer III's way: the game's SSAO left out
  while the rays feed the sun's AO, the collect's output cleared to open, so the rays' AO stands alone (lighter than on top
  of the SSAO). Part 15: the cleared target gives the rays' combine their AO exactly; CF0C5118 / 230F2241 read t_ssao's red
  only.

Test list (in game, ATN):
1. Battle, RT/PT with Ray-Traced reflections, Skip the Game's Reflection Passes on: water and armour the same as off;
   the frame a little faster; Game's SSR or Specular Occlusion alone: the row hidden or no change.
2. Battle, Ray-Traced AO, Rays' AO Alone on: corners lighter than off (no SSAO under the rays' AO), no frame without AO
   when turning the camera; off: as before.

Not done: a GPU time for the two rows (no game run); Path-Traced AO: the game's SSAO stays under it (the rays' AO setting
is off there, so Rays' AO Alone is hidden and does nothing).

### r5 (2026-11-14: RT/PT as Attila's; "wh1 r5", installed 10:45 with renodx-tw-dlaa64.exe helper112, not run in game; the reader census above came after it)

- **RT/PT now matches Attila's preset** (ATN 2026-11-14; page dump against Attila's): Far Tree Shadows on, Smoke Shadows on
  (hidden: not hooked here), Light Through Foliage 0.5 (rests under the rays); of this game's own rows Shadow Casters Out of
  View on (as Warhammer III's), Rays Replace and Skip the Shadow Maps and Cut-outs on More Models off. Defaults, labels and
  No RT/PT as before.
- **Fixed**: No RT/PT (Recommended) and Reset turned Water Caustics on (the page read its default before it was zeroed);
  RT/PT turns it on, as Attila's.

### r4 (2026-11-14: Hue Clip default 40, ATN's choice; installed 10:10 with renodx-tw-dlaa64.exe helper112, not run in game)

- **Hue Clip default 40** (Attila's), was 90 (WH1's own tone mappers measured closest to SDR at 80-90). Test: Recommended
  (PsychoV35), fires and sky against SDR.

### Phase I, round 3 (2026-11-14 morning; "wh1 r3", installed 07:50 with renodx-tw-dlaa64.exe helper112, not run in game)

- **Ray Reconstruction's guides**: WH1's are Warhammer II's file and read the G-buffer as the sun shaders do (230F2241 asm
  212-370: normals from channel 1's two angles, roughness 1 - its z, diffuse albedo the albedo x (1 - channel 3's specular
  colour), specular albedo that colour; water writes flag 64, specular 0.04, gloss 0.95 itself). No change;
  test/tw_warhammer_shaders part 9 proves it against the game's bytes (CONTROLS: the angles the other way, the albedo
  without the specular colour).
- **Light Through All Banners (Experimental, off; Warhammer III's row)**: the units' banners are rigidtextureblend meshes
  (DBCC30FD, E7F0D71A with 2 bones), the shaders of other unit parts too, so only with this row: thin in the rays and in
  the screen-space shadows (InstallThin; their vertex shaders give SV_Position first, as sss_thin reads; Coloured Shadows
  with the G-buffer's colour linear: the sun shaders' diffuse is, part 10). E7F0D71A stays out of the rays (not a caster
  there yet).
- **Light Through Foliage (Experimental, off)**: the leaves' G-buffer shader 744FDFF0 writes channel 3's flag 128 and the
  sun shaders let the sun through from behind only there (part 11), Warhammer III's bit (`foliage_material_bit`): the
  screen-space shadows that leaves cast let that share of the sun through.
- **Water Clarity and Water Caustics (Experimental; Clarity 1 and Caustics 0: the game's)**: Rome II's water_effects on the
  battle water 44B4A2F0, whose g_sea_bed_light_scatter (its lighting_VS_PS's c10) is the base of the water depth's power.
  Part 12: water_clarity.cs leaves the rest of the constants bit-identical, and the game's bytes with its c10 raised to 1/2
  a metre deep equal its own half a metre deep; the caustics patch (on top of Skip the Shadow Maps' forward patch, as the
  runtime chains them) is bit-identical with t51 unbound. The campaign's sea and lake read c10 otherwise: left out.
- **Cut-out census, Cut-outs on More Models (Experimental, off)**: tools/tw/wh1/cut_out_census_wh1.txt sorts the 49 vertex and pixel
  shader pairs ATN's traces drew in the scene by the pixel shader's discards (wh1_cut_out_census.py): 29 solid, 6 alpha 0.5 at
  TEXCOORD1 (the units' fx__weighted 1ACA3E8C, F4333A3C, alpha overlay F0BB1D3C, forward 0BF2DB7F), 14 other tests (fades
  by distance and dither, leaves, cards). The units' four go in the rays' masks with their UV through new capture versions
  of 20A9E5FD / 3FC5424C (part 13: their UV the game's TEXCOORD1). The 14 others need their own masks (not done).

Test list (in game, ATN):
1. Battle with banners, Light Through All Banners on: their shadows lighter and coloured (screen-space and RT); off: as
   before; nothing else (shields, cloaks) lighter.
2. Battle in a forest, Light Through Foliage at 0.5: the leaves' screen-space shadows lighter, walls' and soldiers' as
   dark as before.
3. Battle by a river or lake: Water Clarity 4 shows the bed deeper; Water Caustics 1 ripples light on the bed; both at their
   defaults: the game's water. ReShade.log: "Water Caustics: water shader 44B4A2F0 patched."
4. Battle with fur- or feather-clad units, RT/PT, Cut-outs on More Models on: their ray-traced shadows show the gaps;
   with Log Details "cut out: vs 20A9E5FD with ps ..." lines; off: as before.

Not done: Sprite Shadows (WH1's far soldiers are points the game's geometry shader 12D3A4BC / D6954DFC turns into quads;
the rays capture a vertex shader's vertices with the draw's own indices, so they need new shared capture work, and none of
ATN's traces drew one); the particle rows (Particle Resolution, Smooth Half-Size Particles, Full-Res Edges: Attila's
particle_layer is Attila's draws only; WH1's particles are GPU-simulated and sorted, quads from a geometry shader
E8B4354D, composed by E88CBE3C: a port of their own, with ATN's Black Fire Pass traces); Fog Strength (Warhammer III's
fog shaders; done since for WH1's battle fog E684D54E); the other 14 discarding pixel shaders' masks
(fades by distance and dither, leaves 744FDFF0, far cards C5875F67, campaign plants 73C9A8D6: not a plain alpha 0.5).

### Phase I, round 2 (2026-11-14 night; built only, not run in game)

- **The paths' sky from the spherical harmonics, Path-Traced AO (Experimental)**: ATN's traces have
  g_use_spherical_harmonics on in every battle and campaign frame. rt_sun reads t_world_spherical_harmonics at the camera's
  place (the playable area c17 in cells of 3 x 3 texels, all 9 terms; the cube when off); the ambient patch sits after the
  harmonics' if on c11.z (shared PatchAmbient AMBIENT_AFTER_HARMONICS_Z: 15 of the 31 keep their ambient in rA.xzw; the
  other games' bytes unchanged). Path-Traced (ReSTIR GI, Experimental) is in the AO methods; RT/PT picks it as WH2's does.
- **More in the rays**: far tree cards (Warhammer II's capture: the same shader), the campaign's plants (placed, standing
  and still as Attila's), Far Tree Shadows and Shadow Casters Out of View (Warhammer II's shadow shaders: the same code),
  both Experimental, off. Out: floating banners and the campaign's far terrain (neither drawn into the shadow map).
- **Torch and Fire Shadows (Experimental, off)**: the point lights' two shaders (smooth and linear falloff) with each
  light's traced visibility; their instances as Warhammer II's (ATN's 03:30 traces: colour, place and reach 50 / 150 m).
- **Rays Replace Shadow Maps (Experimental, off)**: the 18 sun shaders that read the shadow map see a cleared one while the
  rays' shadow is bound: the rays' shadow alone, cloud shadows the game's. The maps are still drawn.
- **Skip the Shadow Maps (Experimental, off, under Rays Replace)**: nothing drawn into the shadow map; its 7 other readers
  in ATN's traces (battle and campaign water, forward-lit units and props, particles) take the rays' shadow instead (Rome
  II's forward patch). 0BF2DB7F / BCB9B1D6 have no SV_Position declared and 7865CDC9 only its w: the shared Patch's opt-in
  `declare_position` declares its xy (the other games' bytes unchanged: Patch's defaults on all 21300 PS of the 8 dumps,
  forward and not). test/tw_warhammer_shaders part 8: each bit-identical without the rays and fully shadowed with t49 1,
  their shadow constants filled by name (CONTROL: the shadow map's value changes each one's output).
- **Below 100%**: the SSR result added to the scene (69A57B14) reads its share (ATN's Performance / Ultra Performance
  traces); the tone mapper's bloom read is right there (drawn after the bloom of the whole view).

Test list (in game, ATN):
1. Battle, RT/PT: AO method Path-Traced; corners and under units darker, open ground as before; no black or white frames.
2. Campaign, RT/PT with Path-Traced AO: the sky's light on hills as before (compare Game's SSAO), no colour shift.
3. Battle at DLSS Performance: SSR reflections on water and armour where they are at DLAA (no doubled or stretched copy).
4. Battle with forest edges: Far Tree Shadows on, far trees cast shadows that stay put when the camera turns.
5. Campaign close to forests: the plants and trees cast ray-traced shadows (RT/PT), none floating or swaying.
6. Shadow Casters Out of View on: units behind the camera still shade the ground in front; off: as before.
7. Night siege, Torch and Fire Shadows on: walls and units block the torches' light; off: the game's light.
8. Rays Replace Shadow Maps on: one sun shadow (the rays'), Softness changes it; clouds' shadows still move.
9. Skip the Shadow Maps on (with Rays Replace): water, forward-lit units and particles keep the sun's shadow; big battles
   faster; off: as before.
10. ReShade.log: "drawn with the rays" lines for D0C67938 / 5D1695BC, no device loss, the frame time as before.

Not done: Fog Shadows (WH1's battle fog is analytic, no shadowed march to give the
rays); the campaign's far terrain CDCF1ADD (where it lies against the near terrain); the SSR march's patch below 100%
(021D7515, needs a picture). The reader census: done from ATN's traces (AO / SSR reader census above).

### Phase I (2026-11-14; built only, not run in game)

- **Render scale below 100%**: the weather effects (3619B413, 4BEEAAE2, 5B006315, 9A369793; 5B006315 drawn in the 10-27
  battle trace at 50%) map their uv to the viewport themselves: view_share leaves them (`SetViewportChains(true)`); the scale
  census's BUG (A) 4 -> 0. The SSR resolve replacement (6B80E35B) takes the frame's share where view_share patches the game's
  bytes: the position from the view's uv, the projected uv in the targets' share. test/tw_warhammer_shaders: 50% the same as
  100% on WARP, the march's direction the same; controls without each share differ.
- **The paths' sky and sun** (`InstallSunDraws(LIGHT_BOUNCE_DRAWS, 8, 4)`): rt_sun takes the ambient cube (c2-c7) x 1 and the
  sun colour (c1) x 0.318310 x 0.01, what the game's sun shaders light the diffuse colour by with g_hdr_on 1 (all 31 the same;
  230F2241's own bytes measured on WARP: 0.0031831, 0.318310 with g_hdr_on 0; ATN's battle and campaign traces: g_hdr_on 1).
  Float 44 is g_hdr_on here, not Attila's ambient switch: WH1's rt_sun wrapper turns that off. Path-Traced Ambient's rows
  now show (Experimental, off). The unlit (ulm) and default reflection sun PS stay unhooked: they write the G-buffer's
  colour or black.
- **Graphics 2 of 2 as Attila's** (as Warhammer II's round): 31 more of Attila's tests whose values engine_tweaks::Find
  finds in WH1 (emulated on the decrypted image; its misses hold all 10 of the 2026-11-14 log's "not found"): grass slopes,
  projected tree LODs, vegetation blocks, billboards, object / building detail and culling, shadow biases, warped / new
  shadows, sprite shadows, cutscene point shadows high, particle sorting, night lights, shared poses, fast soldier culling,
  campaign clouds / trees / plants / sea, voice memory limit, sound file memory. Out: Far Buildings, Building Collapse
  Effects / Animations and 7 More Tests rows (never found). Rope Distance without ROPE_DISTANCE(_FADEOUT); WH1's own values
  in the tooltips that differ (blood 0.05, audio 62 / 10 / 164 / 4 / 2 MB). Reset puts the tests back too.
- **Graphics 1 of 2 as Warhammer II's / Pharaoh's** (`graphics_page::Apply`): Reset / No RT/PT (Recommended) / RT/PT,
  the shadow, AO, GI and reflection methods, FSR and XeSS (a saved DLSS becomes XeSS on Intel, FSR on AMD), TAA Motion,
  Texture LOD Bias on All Textures (Experimental, off), the full-download note; Bend's shadows off while the rays' sun
  shadows run. The rays' sun shadows multiply the game's maps, RTAO multiplies its SSAO; Path-Traced AO not in the
  methods yet. Every key kept (page dump: +5 keys, none lost).
- **Hue Clip default 90** (was Attila's 40): measured on WH1's own tone mappers (test/tw_psychov35 part 5 curve 7, the
  battle's whiteout 0 / 10 from ATN's traces): fire's hue against the game's SDR crosses 0 between 0.80 and 0.90, sky's
  between 1.00 and 1.25; Attila's 40 came from its stock path's highlight limit, which WH1's has not.

Test list (in game, ATN):
1. Battle, Upscaling DLAA then Performance: weather (rain, snow) and the SSR reflections sit where they do at DLAA.
2. Graphics 1 of 2: Reset, No RT/PT, RT/PT each; the methods' rows follow; FSR / XeSS listed; nothing left on after Reset.
3. RT/PT in a battle: sun shadows on top of the game's, RTAO darker in corners, RT reflections on water and armour.
4. Graphics 2 of 2: ReShade.log "Engine values found: N of N" (none missing); Reset puts every test at Game's.
5. A test or two from the new rows (Object Detail Distances, Shadow Slope Bias) change what they say; MAX unchanged.
6. Night siege: torches and fires as before (no row changed them).
7. Campaign: the map, shroud and water as before; the minimap's picture as before.
8. Recommended (PsychoV35): fires and sky against SDR at Hue Clip 90 (new default) and 40 (the old one).

Not done (this round): the paths' sky from the game's spherical harmonics (ATN's traces: on in battle and campaign) and the
ambient patch after them, so Path-Traced AO stays out of the methods; far tree cards, texture-blend props, campaign
vegetation and campaign terrain in the rays (caster census MISSING); Rays Replace / Skip the Shadow Maps, Torch and Fire
Shadows, Fog Shadows (WH2 v48's rows); every scale below 100% from a trace (the census's 7 unclear); the reader census;
the lights' instance rows; Faster Game CPU Code (no byte twin of Attila's x87 routines in WH1's x64 code).

### Trace build (2026-11-14, for the data run; built only, not run in game)

- **Frame traces on demand and at 100%** (`twattila/frame_trace.hpp` Options, as Warhammer II's): `renodx_trace_now` next to
  warhammer.exe traces the next frame (looked for every 60 presents); `[renodx] FrameTrace=1` counts the 3D view at any scale.
  One draw each of the 11 single-sampled sun PS, the four tone mappers, the point and spot lights, the battle fog, water, river
  and lit particles writes its constants (b0-b6, 256 floats); the particles' blend and their VS's buffers; instanced draws'
  counts apart. With `[renodx] FrameTraceReads=1` the point and spot lights' instance rows, also the frame after
  (`trace_reads.hpp`).
- **Run hooks** (`twattila/test_hooks.hpp`): `RENODX_TW_SET`, `RENODX_TW_SHOT`, `RENODX_TW_PROFILE`, timed from the first
  present; nothing without them. Every feature as before (page dump: the same but the Build Date).

Build: `cmake --build build --config Release --target renodx-twwarhammer.addon64`. Manual check: in a battle, an empty file
`renodx_trace_now` next to warhammer.exe: within a second `tw_frame_trace.txt` appears and ReShade.log says
"Frame trace: N lines saved".

### Round v47 (2026-11-14, shared code from Attila / Pharaoh; built only, not run in game)

- **Fixed: the Ray Tracing Debug View's Screen-Space AO was magenta.** No AO pass hook keeps it here (the game's AO is compute line sweeps), so it is now what each sun draw reads at its `t_ssao` (the game's SSAO or GT-VBAO, blurred), copied before the rays' AO and the AO filter take its place: `rt_scene::InstallSunDebugAmbient` (`twattila/rt_scene.hpp`, Pharaoh's hook moved there). Its mapping from the shaders' bytes: all 30 sun draws with an AO slot read it at `(SV_Position + g_vpos_texel_offset) x g_screen_size.zw`, as their G-buffer, which is the Debug View's own mapping (`tools/tw/debug_ao_v47/ao_mapping.py`; the same bytes in Pharaoh's 24, where a trace proved it; Warhammer III's read it through their overscans and fail the check). Page dump: the same but the Build Date.

Build: `cmake --build build --config Release --target renodx-twwarhammer.addon64`. Manual check: with DLAA or an upscaler and the helper, Ray Tracing Debug View on Screen-Space AO is no longer magenta: it shows the AO of the Ambient Occlusion row's method (Game's or GT-VBAO; white open, darker in corners and under units) lined up with the picture, also below 100% render scale.

### Round v46 (2026-11-13, shared code from Attila / Warhammer III; built, not released, not run in game)

- **Fixed: the Ray Tracing Debug View rows never showed.** They wait for `rt_scene::OnTonemapDrawn`, which this add-on's tone mapper hook never called (Pharaoh had the same gap, 041821eb); now right after the anti-aliasing's, as in Attila. Its Screen-Space AO view stays magenta: no AO pass hook here, and Pharaoh's copy at the sun draws is not ported. Found by the skill's `scripts/static_checks.py`; the page dump (which sets the flag itself) is the same but the Build Date.

Build: `cmake --build build --config Release --target renodx-twwarhammer.addon64`. Manual check: with DLAA or an upscaler and the helper, the Ray Tracing Debug View row shows; its Sun Shadows view shows the rays' raw shadow as the picture.

### Round v45 (2026-11-12, shared code from Attila / Warhammer III; built, not released, not run in game)

- **Bend Screen-Space Shadows: Auto Thickness removed** (ATN: it broke at some angles).

### Round v42 (2026-11-11, shared code from Attila / Warhammer III; built, not released, not run in game)

- **Object Motion Vectors: each soldier keeps its own bones.** When the game packs its soldiers' bones into the animation pages more than once a frame (big battles), a later round's soldier at a reused row shared a key with an earlier one and could take its last-frame bones: false motion on still soldiers' shields, swords and spears under DLSS, FSR or XeSS. Keys are now this frame's and new after every page write (`twattila/object_motion.hpp`; the 64-page clear that gave page 65 page 1's key is gone). WARP `test/tw_unit_pack_rounds` (Attila's path; this add-on claims bones in the draw, so the keys are its fix).
- **Bend Screen-Space Shadows: Auto Thickness (Experimental, off)** (each object as thick as it is wide: fuller shadows behind walls and carts, poles stay thin) and **Softer Away from the Caster (Experimental, 0 = off)** (sharp at contact, softer farther away, by the sun's size). Every row off: today's shaders and picture (WARP `test/tw_screen_space_shadows`, to the bit).

Build: `cmake --build build --config Release --target renodx-twwarhammer.addon64`. Manual check: a paused big battle, the camera around the armies and back, Object Motion Vectors on: weapons on still soldiers stay still. Screen-space shadows with the new rows off: the picture as before.

### AO depth-level recovery (F15, 2026-11-09, GPT-6 Astra; not run in game)

Failed depth-level texture/view creation now releases all partial views and retries at the same resolution after a one-second cooldown. Build: `cmake --build build --config Release --target renodx-twwarhammer.addon64`. Manual check: use an AO mode that reads depth levels, change resolution/render scale, and verify stable AO; after a transient allocation failure, depth levels should recover without another resolution change. Failure injection and real D3D11 WARP readback results are in `docs/Attila-crash-audit-2026-11-08.md` at the repository root. No shader behavior was changed.

### Startup worker lifetime (2026-11-08, GPT-6 Astra; not run in game)

The startup audio-setting worker is now cancelled and waited for through its actual thread exit before unloading the add-on. Its progress flag alone did not cover capture and CRT cleanup. Manual check: unload/reload during the first minute with an audio-memory test enabled, then after it completes; no worker may execute unloaded code. Shared build and offline checks are recorded in HANDOFF.md.

Build: `cmake --build --preset clang-x64-release --target renodx-twwarhammer.addon64`.

## Parked fixes (2026-12-22; built only, not run in game)

- The ground in the ray-traced scene lies where the drawn one does (it was up to 9 cm too high: a black circle under the
  camera, ground shadows that changed while moving).
- Below 100% render scale: unit markers and routing flags are hidden by hills and walls at the right places; Torch and Fire
  Shadows light the right places.
- New: **Dead Unit Detail Distance** (where dead soldiers turn into flat sprites; twwarhammer2/dead_units.hpp) and two presets,
  **With my 4x / 8x unit sizes** and **With vanilla unit sizes** (Attila's values).
- Ray Reconstruction's guides as NVIDIA's guide asks: the sky's and water's.
- Cut-outs in the rays are always on, for soldiers and props (the "Cut-outs on More Models" / "off" lines below are history): fur,
  feathers, capes, hair and nets cast with their holes (101 pixel shaders, each checked against the game's: test part 38).
- **Rarer Objects in the Rays** is on by default: in ATN's 36 recorded frames it adds no mesh, their shaders were in none.
- **Far trees and far soldiers** keep their sun shadows when the rays replace the shadow maps (both rows on by default).
- **Exposure Meter Fix** is on by default (a fault of the game's: its brightness meter changed at random between frames).
- With the game's **Shadows Off**, ray-traced sun shadows and Bend's contact shadows work (part 39).
- **Skip the Shadow Maps** keeps the sun's shadow on every water (battle, campaign, lakes).
- Smoke Shadows cover the lit particles of every Shadows setting.
- One metre on the campaign map was one metre for the rays' lengths here; since then one map unit is 25 m (top of this file).
- Motion vectors for weapons, shields, props, placed ropes and the units' floating banners.
- The game's colour table is read where SDR reads it in HDR too (it was read darker below white; Warhammer II's way).
- Ray Reconstruction's roughness is 1 - gloss, as Warhammer II's (it was the traced lobe's).
- Three More Tests rows that changed the same engine values as Graphics sliders are gone (the values drifted every frame).
- PsychoV31's Gamut Compression works between 0 and 1; Video Dithering does nothing at Output SDR.
- A new player starts in HDR (PsychoV35), as Reset; Highlight Hue Shift starts at 1.
- One tone mapper read the bloom blocky in HDR (t09).
- Proven offline: test/tw_dead_units (the hook run on the game's own code), test/tw_warhammer_shaders on the graphics card (parts
  4, 7, 8, 9, 13, 19, 20, 33, 36 - 39).
- Check in game: below 100% unit markers behind a hill; Dead Unit Detail at 0.10x after a fight (ReShade.log: "dead units
  patched").

## v37 (2026-11-12, PsychoV35 round; built only, not run in game)

- **HDR (PsychoV35)** (Rendering Mode 3): Musa's custom PsychoV35 (`twattila/psycho_test35.hlsli`, shared with Attila and WH3) with its own sliders (`v35_*`) and **Hue Clip Emulation** (`twattila/psycho35.hlsli`, `psycho35_settings.hpp`). Hue Clip Emulation (0 - 100, default 40) Attila's engine (`AttilaEngineHueClip`, the bloom already in the scene, no highlight limit); default 40 = Attila's (part 4). Reset and Recommended in PsychoV35 (no Extended mode here).
- Hue Clip default from test/tw_psychov35 part 5 (WARP): its kind of stock curve on the scene, PsychoV35 right after, the OkLab hue error against the per-channel SDR clip where it clips; not measured on this game's own chain (Thrones and WH1 take Attila's).
- Other modes: unchanged code paths (not bit-checked on this game; Attila's and WH3's are).

## v36 (2026-11-05, built only, not run in game; renodx-tw-dlaa64.exe helper89, bridge v29: ship them together)

- **Shared helper:** cloth and sails can trace without shading themselves (WH3's Smooth Banner Shadows, batch 5); no row here, nothing changes.
- **Shared helper:** ray-traced reflections without path tracing read last frame's colour squared back under L, M and Ray Reconstruction, and the Light Bounce without paths fills their radiance cache (WH3's batch 5).
- **A Windows crash report at each helper start, gone:** ReShade next to renodx-tw-dlaa64.exe loads this addon into it too; the addon said no in DllMain and the runtime's cleanup then faulted inside the loader (ntdll c0000005 at 0x272c5). The helper lived on. Now it says no in AddonInit and ReShade unloads it (WH3's batch 5; same lines here).
- **The helper's log:** a real fault leaves one line and renodx-tw-dlaa64.dmp; whose device a GPU reset removed, with its reason and the time.
- **Path-Traced AO learns 150 frames before it starts, not 30** (WH3's batch 5: a battle's first frames gave 30 % less light). AO under Ray Reconstruction stays REBLUR, as before (Attila and WH3 have a row for it). Not run in game.

## v35 (2026-11-03, built only, not run in game)

- **Path Tracing with the game's or Bend's shadows**: the paths now get the sun's direction there too (as Attila's v135).
- **Ray-Traced Reflections with the game's or Bend's shadows**: what they meet off screen now has the sun on it (as Attila's v135).
- **Frame generation with Output SDR**: the picture no longer turns red (as Attila).
- **Frame generation with Output scRGB**: works when turned on in game, no restart (as Attila). Ship with the helper built from
  this commit or later, not helper71.
- **Gamma Correction** (Rendering Mode SDR, on by default). On: any in-game Gamma shown as gamma 2.2, today's picture. Off:
  the game's own picture at the in-game Gamma. Rendering Mode SDR on Output SDR ignores Paper White (as Attila).
- **Fog & Sky Smoothing** (Off / Low / Medium / High + Strength, off by default, as Attila): the sky cube's vertical lines in thick fog. The fog shader 0xE684D54E is now replaced (drawn in 34 of 36 traces, see above), later its MSAA variant 0x722FC32C too.
- **Extra in Rendering Mode SDR**: Lens Flare, Vignette and Distortion work there (at 1 the picture is unchanged). Film Grain and Indicators stay HDR-only.
- **Wrong constants from the decompiler** (checked against the game's own shaders):
  - In-game depth of field: the sharp range around the focus was about 30% too narrow (f x f, the game has 2 x f x f).
  - Rendering Mode SDR: bright colours fade to white softly as in the game (start read twice: a hard contour). HDR unchanged.
  - Motion vectors and ray tracing: emissive wind mask Y of units with it.

## v34 (2026-10-27, batch 5, untested in game; the helper GPU-tested)

- renodx-tw-dlaa64.exe **helper22** (in the zip; bridge v11, needs this addon): **ReSTIR GI v2** (compared with
  Embark Studios' kajiya, MIT / Apache 2.0, not copied): fireflies clamped, history only on a surface facing the same
  way, and every third frame the reused light is checked again: a light switched on or off shows within 3 frames
  (was about 20). **Partitioned TLAS** fixed (its update operations stalled the GPU after BLAS compaction) and on
  again. **Mesh instancing**: instanced draws build one BLAS placed once per instance.
- **Light Through Leaves** (off by default, with Ray-Traced Sun Shadows): leaves let a quarter of the sun through
  each, cloth and sails about a third; only where the rays are the shadow (past the game's own shadow maps).

## v33 (2026-10-27, untested in game; the helper GPU-tested)

- renodx-tw-dlaa64.exe **helper21** (in the zip). Fix: the last zip's helper19 built a partitioned TLAS (NVAPI) that
  stalled every ray tracing request by 0.3-0.8 s in the GPU test; it stays off now (RENODX_TW_PTLAS=1 turns it on for
  tests). **ReSTIR GI** for Path Tracing: each texel's paths are resampled with last frame's at the same surface and with
  five neighbours' (their solid angle's Jacobian; a last ray checks the chosen surface is in view): in the GPU test about
  a quarter of the noise at one path a texel, the same brightness.
- Frame Generation **Dynamic** (NVIDIA's dynamic multi frame generation, up to 6x for the display's refresh rate) and
  **5x / 6x** (RTX 50 series).
- **Ray Tracing preset** buttons Low / Medium / High / Ultra: shadow softness, AO rays and rate, Light Bounce rays, path
  bounces, reflection samples (High: the defaults).
- **Ray-Traced AO Rate**: Quarter traces one pixel of each 2 x 2 a frame, in turn (DLSS smooths it): a quarter of the
  rays.
- With **Ray Reconstruction** it is the only denoiser: the Light Bounce's denoiser, the AO filter and the reflections'
  accumulation and filter step aside (the reflections go out as traced).
- Less CPU work a frame: static meshes the ray tracing scene already holds are recognised by a short key (shader, draw
  arguments, first vertex and index buffer) and only marked drawn.
- **Ray-Traced Grass** (off by default): the grass casts ray-traced shadows and shade too (its blades captured every
  frame through capture versions of the game's grass vertex shaders, alpha-tested; within the units' share of
  triangles). Heavy with dense grass.

## v32 (2026-10-27, untested in game; the helper GPU-tested)

- **Path Tracing** (Experimental, Anti-Aliasing section, with DLAA / DLSS): the ray-traced Light Bounce's rays become
  paths (Path Tracing Bounces 1-4): a ray that meets a surface the camera does not see takes its light from a world
  radiance cache (filled from the screen every frame), else from the sun and the game's own lighting learned from the
  screen times the surface's colour, and goes on from there. The Light Bounce's resolve, denoiser and apply follow.
- **Ray-Traced Reflections** and **Ray-Traced Specular Occlusion** (Experimental, with DLAA / DLSS and in-game Screen
  Space Reflections on): GGX samples of each pixel's reflection (Ray-Traced Reflection Samples 1-8; mirrors one ray)
  traced through the scene in the helper and kept over frames by world position. Where they meet a surface its light
  replaces the screen-space march, which is then skipped (the environment_specular_light resolve cs 0x6B80E35B; its raycast and blurs are left out); the game's environment stays for the rest (the
  sky). Specular occlusion dims the environment where something blocks it.
- Fix: the Ray-Traced Light Bounce alone (without ray-traced sun shadows or AO) never got its textures.
- **Frame Rate Limit** (Anti-Aliasing section, with frame generation): NVIDIA Reflex's cap for the rendered frames
  (frame generation multiplies them). A cap the game always reaches keeps the frame rate steady: less VRR flicker on
  OLED displays.
- renodx-tw-dlaa64.exe **helper19** (in the zip, needed for the above): the paths and reflections as DXR 1.2 ray
  generation shaders with shader execution reordering (DispatchRays), **RTX Mega Geometry** (NVAPI cluster operations:
  the units built every frame as clusters into one cluster BLAS, in place of the refitted BLAS) and a **partitioned
  TLAS** (each frame only the instances that changed are written); DXR 1.1 runs the same effects without them. GPU test
  (tools\tw\rt_harness, the addon's bridge and the helper without the game): sun shadow, AO, a unit's shadow, mirror
  reflections, the sky, specular occlusion and the path-traced bounce come out as expected in DXR 1.2 and 1.1, with and
  without the NVAPI paths. NVIDIA NVAPI (MIT): NVAPI_LICENSE.txt.

## v31 (2026-10-27)

- **DLSS below 100%: the game's own passes** (ATN: post-processing, shadows, reflections and our effects at DLSS):
  twattila/view_share.hpp patches the game's shaders as they are created. Positions rebuilt from texture
  coordinates (point lights, decals, battle fog, water, refraction, particles, the game's SSAO, markers, the SSR
  ray casts) use the view's share of the targets, projected reads land in it, and passes that read the 3D image at
  the display's size (the shadow cascades' depth analysis) read only its rendered part. After DLSS, depth of field, distortion, fog of war and photo
  mode read depth and distortion at the render share (twattila/render_scale.hlsli). WARP test: every patched shader
  of 8 dumps creates. Checked in game at 50% (Troy, Rome II): full frame, frame generation on.
- **Ray-traced shadows: the floating unit banners cast none** (ATN: waving army flags with wrong shadows): they were
  in the ray-traced scene (rigidtextureblend, 2 bones) with the pose of the frame they were first seen in. Out now, as
  the game gives them no shadow (WH2 checked in game: banner shadows gone, units and monsters keep theirs).
- **Ray-Traced Light Bounce** (Experimental, Anti-Aliasing section, with DLAA / DLSS and the Light Bounce on): the
  Light Bounce finds the light arriving at each texel with rays through the ray-traced scene (cosine-weighted, Rays
  1-16, Range 1-50 m) in place of its screen-space search: a ray's hit gives the prepared light where the camera sees
  that same surface (else nothing, as before), so no thickness guess behind what the camera sees and light from
  farther away. Its resolve, denoiser and apply are the Light Bounce's (rt_scene.hpp TraceLightBounce, helper
  rt_bounce.cs_6_5.hlsl; bridge v7, renodx-tw-dlaa64.exe helper16: the zip's helper must be the new one).

## v30 (2026-10-27, untested in game)

- **Ray-traced sun shadows and ambient occlusion** (Experimental, Anti-Aliasing section, with DLAA / DLSS and
  renodx-tw-dlaa64.exe): Attila's (rt_scene.hpp) on WH1's 29 scene shaders (shader model 4.0 / 4.1 / 5 builds of
  terrain, rigid, branches, leaves, units; the trees from fxc's disassembly: 3Dmigoto's decompile of them is wrong).
  WH1 has no ambient occlusion pass of the addon's: the trace runs at the first sun draw and its ambient visibility
  multiplies the AO the sun draws read (rt_ambient_combine, before the AO filter). GPU test: 29 of 29 captures match.
- **DLSS Mode** (Anti-Aliasing, with DLAA; as Tales of Arise and Shogun 2): DLAA (100%), Ultra Quality (77%),
  Quality (66.7%), Balanced (58%), Performance (50%), Ultra Performance (33.3%), Custom (Custom Render Scale 1-100%;
  was a 33-100% slider: a saved scale below 100% is now the Custom value, pick Custom to use it).
- **DLSS render scale, checked below 100%**: render sizes are now whole units of the display's aspect ratio (16 x 9 at
  4K, as Tales of Arise, Ryse and Shogun 2; each side was rounded on its own before, so the aspect drifted a little and
  static pixels got motion toward the edges). **Texture LOD Bias** (Anti-Aliasing: Off / Matched / Sharper / Sharpest,
  default Sharper; Shogun 2's sampler clones, now twattila/texture_lod_bias.hpp, for the main view only): textures stay
  as sharp as at the display's resolution. Screen-space shadows keep their length on screen (their samples x the
  render share).
- Ray tracing (helper15, bridge v6): the helper loads the Agility SDK 1.619.6 from its D3D12 folder (DXR 1.2 on drivers
  with shader model 6.9: opacity micromaps for the leaves), units are refitted between rebuilds, and the sun's disk
  gives soft shadows (Sun Softness). Ray Reconstruction there now passes the colour's exposure and create flags (no
  change for these games). Ship renodx-tw-dlaa64.exe, D3D12\D3D12Core.dll and AGILITY_SDK_LICENSE.txt together.

## v29 (2026-10-26, untested in game)

- **Frame Generation (Experimental)** (Anti-Aliasing: Off / 2x / 3x / 4x, Reflex Boost; needs DLAA or DLSS), as Attila's
  v74: NVIDIA's DLSS Frame Generation in renodx-tw-dlaa64.exe (Streamline's sl.*.dll and nvngx_dlssg.dll next to it,
  STREAMLINE_LICENSE.txt), presenting into a child window over the game's; the HUD-less image from the tone mapper's
  output through the addon's swap chain shader. Needs an RTX 40 or newer GPU, a windowed or borderless game, Output
  HDR10 or SDR; turn the game's VSync off. GPU tests: 2 / 3 / 4 frames presented per rendered frame, the mouse goes to
  the game's window, the HUD-less image drawn without touching the game's bindings.
- Object motion: its target half the size (R32G32: the motion as two halves and the depth; 66 MB less at 4K) and its
  depth match absolute (4e-6, was 0.1% of the depth: surfaces drawn later in front no longer take an object's motion far
  away). twattila/object_motion.hpp now holds it (shared with Shogun 2's DLSS addon).

## v28 (2026-10-26, untested in game)

- Screen-space shadows fixed (ATN: lines, shadows pointing away from the sun): the shared code read the sun's direction
  from Attila's lighting buffer (b2, c0.y) and its camera's layout in every game. Each sun draw now names its own (from
  the game's shader dump: tools\tw\sun_draw_layouts.py): its lighting at b3 / b4 / b5. WARP check
  (tools\tw\warp_tests\sss\sss_scene.cpp, the sun direction at c0.y / c0.x / c1.x): the same shadows.
- Graphics 2 of 2 trimmed (ATN): More Tests keep only campaign map, grass & trees, units, buildings and culling (More
  Tests: Buildings & Culling); Attila's tests stay.
- Graphics 2 of 2: the debug buttons Attila no longer has removed (Trace graphics settings, the two Watch buttons, Trace
  ambient occlusion).
- Fixed: with Global Illumination on, the Light Bounce drew the sun draws itself and the anti-aliasing never saw the
  main camera and depth there (DLAA / TAA without them): its hook now runs first.
- Ambient Occlusion (GT-VBAO): Temporal Smoothing, Temporal Edge Fix and Denoiser as Attila's (twattila/ao_filter.hpp:
  before the frame's first sun draw, the AO texture the sun draws read goes through Attila's resolve (last frame's AO
  moved with the camera, held within this frame's 3 x 3) and its 5 x 5 depth-aware denoiser, then the sun draws read the
  result); the bitmask's noise moves each frame with Temporal Smoothing. GPU test (tools\tw\warp_tests\ao_filter): noisy
  AO 0.144 -> 0.001, mean kept, sky untouched, also with the camera moving.
- DLSS Render Scale and Ray Reconstruction (Experimental, as Attila's; Anti-Aliasing DLAA): below 100% the 3D image is
  drawn smaller and DLSS upscales it; Ray Reconstruction's guides from its G-buffer (shared with Warhammer II: normal
  angles, gloss in channel 1's z, specular colour in channel 3). The screen-space shadows and the AO filter keep to the
  3D image's corner of the screen-size textures (Bend's RenderSize).
- DLSS / DLAA motion vectors for everything that moves on its own (as Attila's v69-v70: twattila/anti_aliasing.hpp
  object motion), 33 of the game's vertex shaders: grass, leaves and branches (3Dmigoto's decompiles were wrong:
  translated), campaign vegetation, units (2- and 4-bone, dismembered), rigid objects, sails, ropes, both oceans. Made
  by tools\tw\attila_motion\port_motion.py (classify_motion.py picks them from the dump; asm_to_hlsl.py where 3Dmigoto
  crashed or was wrong, bit-exact); GPU check test_motion.py: every motion shader's SV_Position bit-identical to the
  game's, last frame's position as the game's shader at last frame's camera / time / placement.
- renodx-tw-dlaa64.exe (bridge v4, rebuilt): ray tracing BLASes compacted; switching between Ray Reconstruction and DLSS
  / DLAA frees the other's NVIDIA feature; the addon waits up to 5 s for a new NVIDIA feature (was 100 ms: changing the
  preset or Ray Reconstruction in game turned DLAA off).


## v27 (2026-10-26, untested in game)

- DLAA bridge v4 (Attila's ray tracing and Ray Reconstruction share it): this addon needs the renodx-tw-dlaa64.exe in
  this zip (an older helper refuses it, and DLAA stays off). Nothing else changes here: the shared anti-aliasing,
  screen-space shadow and motion code took Attila's additions without using them.

## v26 (2026-10-26)

- The DLAA helper (renodx-tw-dlaa64.exe) updated with Attila's DLSS render scale (its shared block v2: the output size);
  DLAA here works as before. Use this helper with this addon (an older one is refused).

## v25 (2026-10-26)

- Anti-Aliasing DLAA (NVIDIA's, RTX; ATN): NVIDIA's DLSS runs only in 64-bit processes, so a 64-bit helper
  (renodx-tw-dlaa64.exe next to the addon, with nvngx_dlss.dll; twattila/dlaa_helper, build.ps1) runs it on textures
  and a fence shared with the game (twattila/dlaa_bridge.hpp / dlaa_bridge.h): this frame linear in BT.2020, the
  scene's depth and the camera's motion (aa_dlaa_prepare: the TAA's jitter and cameras), NVIDIA's result back to the
  2.0 encoding (aa_dlaa_finish). The game's GPU waits for the helper's fence value only after it answered (no answer in
  100 ms, 5 s the first time while NVIDIA sets up: DLAA off, the frame as it is). DLAA Preset K / M / L. Motion is the
  camera's only: units, flags and swaying grass / trees can smear (their own motion vectors are the next step).
  Tested on the RTX 5090 without the game (tools\tw\warp_tests\dlaa\bridge_test.cpp, 32-bit: 117 of 120 frames
  through DLAA, output finite); not yet in game.

## v24 (2026-10-26)

- Attila's layout (ATN): Settings Mode HDR & Effects / Graphics 1 of 2 (Ambient Occlusion, Global Illumination,
  Screen-Space Shadows, Anti-Aliasing) / Graphics 2 of 2 (Graphics (Experimental) and the tests), Attila's colours
  (twattila/feature_settings.hpp).
- Screen-Space Shadows (Bend Studio's, twattila/screen_space_shadows.hpp): the gather 5.0 sun shaders (what current GPUs run) get every shadow map comparison scaled (the shadow is
  their filtered average). The older pcf / gather 4.1 / software variants read a resolved shadow buffer: not
  patched.
- Graphics 2 of 2: the executable is protected (its code cannot be read), so names and types come from Pharaoh's code, the ones its exe holds:
  Attila's 16 and 107 More Tests (unsure; a name the game lacks shows as not found). At-start tests as
  Attila. Engine value lookup is one pass for all names (a search per name took minutes with 1000+). engine_values.txt lists them.
- Bloom less blocky (Rome II's fix): the high passes average every source pixel a bloom texel covers (twattila/bloom_high_pass.hlsli; stock:
  one tap) and the bloom is read with a cubic B-spline over 4 x 4 texels (the tone mappers; stock: one bilinear tap).
- Sky Debanding (Attila's, twattila/sky.hlsli) on skydome main / gbuffer, in Extra, default Off.
- No screen-space reflections added: the game has none to improve (cube maps only); a new pass is a
  follow-up.

## v17 (2026-10-24)

- Light Bounce with the game's MSAA (ATN: "support every AA"): its *_ms directional light draws hooked too (20: slm / skinlm, edges / interior, every shadow method,
  from the pack dump: each one's G-buffer slot and camera), the light buffer resolved for the trace, the prepare and the
  apply as *_ms builds (twattila/light_bounce_gbuffer.hlsli: Texture2DMS, the prepare at sample 0, the apply per
  sample as the game's MSAA lighting). FXAA / MLAA / off were already fine.

## v16 (2026-10-23)

- AO Depth Levels (ATN: Rome II's frame time spikes gone with them): twattila/depth_levels.hpp builds the AO's depth at
  1/2 to 1/32 (5 mips of R32G32_UINT, one compute dispatch a level, depth_levels.cs_5_0.hlsl: each texel one depth texel
  of its 2 x 2 in a rotated grid, its bits and coordinate) before the Visibility Bitmask pass and binds them at t41
  (twwarhammer2/line_sweep_ao.hpp DispatchInstead: the blur's depth, t0). A sample 8 x 2^n to 16 x 2^n depth texels away
  reads level n at that depth texel's own position (depth_levels.hlsli, BitmaskSampleLevel in bitmask.hlsli; as Scalable
  Ambient Obscurance). Same look; the far samples stay in the texture cache, so more Directions / Quality cost much
  less.
- Light Bounce levels: the prepared light and geometry with 5 more mips (twattila/light_bounce_levels.ps_5_0.hlsl after
  the prepare: light the mean of 2 x 2, geometry one of them in a rotated grid); the trace's far samples read them
  (BitmaskSampleLevel). Same look, cheaper at Full / Half resolution and large radii.
- AO presets (ATN): Thickness 0.11 in both Recommended presets; a yellow line above them: "Prefer darker shading behind
  trees and objects? Pick a preset, then raise Thickness (e.g. 0.20)."

## v15 (2026-10-23)

- Removed (never read): Model Detail (battle_entity_lod*), Building Detail (battle_building_lod*); Campaign Detail
  keeps rigid_campaign_tree_lod only ("Campaign Tree Detail Distance"; campaign_tree / grass_lod* never read).
- New: Tree Detail Distance (tree_lod_scaler 1.35, divided: on the camera distance), Bush Detail Distance
  (scrub_lod_distance_default 175, per scrub at load), Terrain Draw Distance (terrain_visible_tiles 500), Campaign Draw
  Distance (campaign_culling_ratio 0.003, divided), Shadow Distance (shadowmap_split_scale 1, 0.5 - 4x), Small Object
  Shadows (cull_small_shadow_size 0.02, divided), Unit Shadow Distance (*_IMPOSTER_SHADOW_DISTANCE and
  entity_display_shadow_max_shadow_distance, 10000). All values at object + 0x68, read through the getter +0x162f10.
- Graphics values checked with tools\tw\tw_tweak_survey.py (every engine tweak of the exe and the code that reads it;
  it matches the watch traces): sliders whose values the game never reads removed, new ones on values it reads.
- Watch v2 (tw::engine_tweaks::watch): no crash at its end (Dr7 cleared in the handler while stopping), a getter's
  caller logged, new threads armed, readers logged as found; buttons "Watch graphics values (60 s)" and "... at the
  next start (5 min)" (ReShade.ini [Total War] WatchAtStart, once).

## v13 (2026-10-23)

- Game's ambient occlusion costs what it did again: the replaced AO pass is the game's code only and the Visibility
  Bitmask is the addon's own 8 x 8 compute shader dispatched in its place (twwarhammer2/line_sweep_ao.hpp
  DispatchInstead, the addon's settings bound at b13). Before, one 1024-thread shader held both (fxc X4714: fewer
  threads in flight even for the game's path). Here in place of the blur (ao_bitmask_blur), the collect never skipped
  (its replacement removed): at settings without a blur the game's AO shows, never an unwritten texture (Warhammer
  II's black-after-loading).

## v12 (2026-10-23)

- Watch graphics values (10 s) button: hardware data breakpoints on 4 engine values in every game thread
  (tw::engine_tweaks::watch), the reading instructions and counts to ReShade.log: the graphics traces showed every
  value found, written and kept, with no visible effect (ATN debug3 / debug4), so the game reads them elsewhere or
  only at some point.

## v11 (2026-10-23)

- As Attila (ATN): Settings Mode "HDR & Effects" / "Graphics"; Light Bounce (Experimental, new section:
  twattila/light_bounce.hpp on the sun draws below); Ambient Occlusion and Light Bounce presets (Recommended,
  Recommended (heavier but looks better) with 4 AO directions, Reset) and Attila's tooltips; graphics presets without
  the AO; AO / Light Bounce titles light blue, two empty lines after Graphics. No AO Temporal Smoothing (its AO passes
  have no camera to reproject with).
- Sun draws: slm (6) / skinlm (5), camera b2 (the reflection's b1); decode twwarhammer2/light_bounce.hlsli (spherical
  normals, albedo x (1 - specular)).
- Trace graphics settings (button): every slider's engine values to ReShade.log (tw::engine_tweaks::Trace).

## v10 (2026-10-23)

- Settings Mode Image / Graphics (was Simple / Advanced; ATN): Image shows every tone mapping, grading, effect and
  output setting (the old Advanced-only ones too), Graphics only the graphics sections (Graphics, Ambient Occlusion);
  About in both. IsGraphicsSettings and one loop at the end of ConfigureAddon.

## v9 (2026-10-23)

- Ambient Occlusion Directions (2 / 4 / 8 slices around the view vector, default 4 as before; SI.ssao_directions):
  fewer is faster.

## v8 (2026-10-23)

- Ambient occlusion faster and Quality: twwarhammer2/bitmask_ao.hlsli takes Attila's bitmask.hlsli (fast acos,
  sectors), 8 / 16 / 32 samples per side (Ambient Occlusion Quality, SI.ssao_quality) and stops a slice once all
  sectors are covered.

## v7 (2026-10-23)

- PsychoV31 Highlight Hue Shift default 0.05 (ATN).
- Model Detail Distance: battle_entity_lod0-3_distance and the very large ones (5 / 10 / 30 / 100 m and 30 / 60 / 90 /
  120 m), up to 8x.
- Ambient occlusion: the Visibility Bitmask moves into the AO's horizontal blur (line_sweep_blur.hlsli), from that
  pass's own depth and camera (this frame's) over its own size, then a 5 x 5 depth-aware average; the collect is
  skipped with it (ATN: Warhammer II's marks stayed). line_sweep_ao.hlsli removed.
- Shadow Map Size: the game's shadowmap_extreme_quality (engine_tweaks.hpp flag tweaks, 1 byte), which gives the
  highest Shadows setting an 8192 shadow map (its code: quality 4 / 5, enough video memory), set at the game's device
  creation. Untested. Warhammer: 4096 -> 8192.

## v6 (2026-10-22)

- Ambient occlusion Radius up to 10x (ATN).
- Engine values: 45 of 45 (4 before): engine_tweaks.hpp ObjectValue gave up when no object lea preceded the name;
  Warhammer's follows it.
- Ambient occlusion: the depth read over the part of its texture the game's blur uses (line_sweep_ao.hlsli
  depth_size), not the whole texture: Warhammer II's is larger, and its rest showed old frames (ATN's marks).

## v5 (2026-10-22)

- Graphics (Experimental), Ambient Occlusion and their preset buttons: Advanced only (the round-4 check never hid
  them).
- Ambient occlusion Radius default 1 (ATN; Thickness stays 0.15).
- Video AutoHDR and Video Dithering at the end of Extra (next to the post-processing settings).
- No live counters (no CPU work per frame for them).
- Output: SDR (gamma 2.2, 10-bit) and Auto (scRGB with Windows HDR on, else SDR); default Auto.
- Ambient occlusion: the depth and camera come from the AO blur (now replaced code, ssao01 with
  line_sweep_blur.hlsli), so the collect always has them. Hooks on passes without replacement code never run, which
  skipped the collect and left stale AO (ATN's horizontal lines).
- Graphics (Experimental): unit detail per size, animation, variety, footstep, terrain, building and campaign detail
  (the game's tweaks, value at +0x68).

## v4 (2026-10-22)

- Ambient occlusion in its own section after Graphics, "Ambient Occlusion (Experimental, needs in-game SSAO)" (ATN),
  labels Strength / Radius / Thickness; defaults Strength 1, Radius 4x, Thickness 0.15 m (ATN). Advanced: "Ambient
  occlusion passes per frame" (twwarhammer2/ao_trace.hpp: counts the AO shaders' draws / dispatches; 0 = the game
  never ran them).
- Graphics (Experimental) and the AO section: Advanced only; both titles pink.
- Reset: PsychoV31 (no Extended mode here; ATN).
- Graphics (Experimental, Advanced): "Save game code": the exe's image from memory (its protection decrypts the code at
  start) to Downloads\<exe>.memory.bin, to find engine values for new sliders offline (ao_trace.hpp SaveGameCode).
- Bloom (as Attila): the high pass's hard cap of the bloom source (luminance 25) is a logarithmic shoulder in HDR
  (bloom.hlsli; bloom00_0x93ED7AC4 / bloom01_0xCFFF920A): bright sources no longer all get the same flat halo. SDR unchanged.
- Visibility Bitmask AO: every depth sample's position at the centre of the depth texel it read (bitmask_ao.hlsli
  AoSamplePosition). Off-centre positions with a texel's depth made sloped ground occlude itself in a regular dot
  pattern (ATN's Warhammer II "matrix" pattern, debug1).

## v3 (2026-10-22)

- General: yellow note "Use these in-game settings: Gamma 22 and Brightness 10."
- Presets: Recommended (new): Reset, then PsychoV31 at its defaults and Video AutoHDR 0.20; Reset turns Video AutoHDR off.
- Extra: Video AutoHDR / Video Dithering (cinematic00, autohdr.hlsli).
- Graphics (Experimental): Ambient Occlusion Game's / Visibility Bitmask (default; Strength = an exponent, Radius
  1 = 2 m, Thickness). The line sweep (0x0C83DB37) is skipped, its depth and camera bound for the collect
  (ssao00_0x38F6D9B6: its AO is half size in the top-left quarter), which computes the AO
  (twwarhammer2/line_sweep_ao.hpp, line_sweep_ao.hlsli, bitmask_ao.hlsli: Therrien, Levesque, Gilet 2023 on GTAO, as
  Attila's); the game's blur follows. Credit in About.
- About: NexusMods button next to ATN's Ko-fi; every section title green, Graphics (Experimental) pink
  (settings.hpp default_section_tint / section_tints).
- Check: in-game SSAO on, a battle: Ambient Occlusion Game's vs Visibility Bitmask (no dark halos around soldiers);
  a video with Video AutoHDR 0 / 0.2.

## v2 (2026-10-20)

- PsychoV31: Highlight Hue Shift 0 by default (ATN); a note above Highlight Saturation / Hue Shift / Saturation
  Shift ("Fire too pink, too orange or too pale? Change the settings below.", as Tales of Arise), Highlight
  Saturation moved next to them.

## v1 (2026-10-20)

- Rendering Mode: SDR / HDR (PsychoV30, default) / HDR (PsychoV31): the same PsychoV31 sliders as the other Total War
  mods (Musa's custom test31; Highlight Hue / Saturation Shift toward the SDR image's per-channel clip).
- Shared code: `hdr_to_screen.hlsli` (HdrToScreenOutput: matrix + three LUTs on a bounded proxy, then V30 / V31; t01-t08),
  `tone_mapper.hlsli` (ApplyWarhammerSCurve + ToneMapperHdr: t00 / t09 / t10), `lensflare.hlsli`.
- Shader packs (dump `bin\cmd_Decompiler-1.3.16\dump_shader_twwarhammer_pack`): t09 / t10 the constant tone mappers
  (fixed exposure); lensflare00-03 (flare_0-3, none were covered: drawn on the 2.2 frame, now at Paper White) with a new
  Lens Flare slider.
- Not ported: the constant tone mapper "with_bloom_and_gamma" (display-ready output, likely the 3D UI portholes).
- About: credits, ATN's Ko-fi.

Verify: SDR / V30 / V31 in a battle and on the campaign map; Lens Flare slider with the sun in view.


### F1 helper lifetime repair (2026-11-09, GPT-6 Astra)

AddonUninit now shuts down the shared helper bridge after unregistering its users. The watcher exits before module unload; child process and IPC ownership are released. Shutdown drains outstanding GPU fence generations, with ordered CPU fence recovery only after confirmed helper exit. Failed launches clean up partial ownership and existing IPC sessions are not overwritten.

Offline checks: x86/x64 production-header tests cover process/thread cleanup, failure injection, 20 reloads with stable handle counts, and three interleaved D3D11/D3D12 WARP fence generations under normal completion and forced shutdown. No game was launched. Manually check helper-enabled unload/reload and device recreation, then repeat the reported battle. The original battle freeze is not proven fixed; unexpected mid-run helper failures remain audit F7.
