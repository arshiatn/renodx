# Total War: ROME II - Emperor Edition (RenoDX HDR, ATN)

## Next release: notes draft

- Changed: **Smooth Banner Shadows** is gone: cloth and sails shade themselves in ray-traced sun shadows as everything else does, as in
  NVIDIA's own programs. Folds cast their shadow on the cloth again. (Not run in game.)
- Changed: Settings preset **Off** shows the game's own picture. The graphics rows stay as you set them.
- Fixed: sepia pictures, round highlights and a few more interface effects stop at the interface's white again, as in the game.
  (Not run in game.)
- Fixed: **Vignette** also works in the scenes whose exposure stands still, in Rendering Mode SDR, and stays centred below 100 %
  render scale there. (Not run in game.)
- Changed: **Rarer Objects in the Rays** stands with the shadows' More Options instead of at the bottom of the page.
- Fixed: the MAX preset sets Campaign Tree Detail to 8x, the slider's maximum; **Reset**, Recommended and Off set Video Dithering
  too; Fire Brightness shows its decimal.
- Fixed: finer steps in slow HDR gradients (skies, fog): the finished picture is kept in 16 bits, not in the game's 11. Needs
  66 MB more video memory at 4K. (Not run in game.)
- Fixed: when the camera jumps, Ambient Occlusion and Global Illumination no longer show
  a trace of the old view for a moment, also with Anti-Aliasing off, SMAA or CMAA2. (Not run in game.)
- Fixed: **Two Shadow Cascades Under Rays** goes back to all of the game's shadow cascades when the rays can't run any more
  (the helper missing, or the in-game MSAA on), instead of leaving far shadows out at every start. (Not run in game.)
- Changed: **Reflection Quality** stops at 1024 steps with the Hierarchical method, as in Attila: 16x is now the same as 8x. (Not run
  in game.)
- Changed: **DLSS, FSR and XeSS run before bloom, exposure and tone mapping**, the place NVIDIA's guide asks for. Depth of field,
  heat haze, god rays, fog of war and film grain are drawn over the finished picture at your display's size and no longer go
  through the upscaler. From the first selection ring of a unit on, until the game is closed, they run right before the tone
  mapper. (Not run in game.)
- New row **DLSS Input (Experimental)**: Before Tone Mapping (default); After, Linear or After, Square Root: DLSS runs where it
  did, on the finished picture. (Not run in game.)
- Fixed: below 100 % render scale the god rays start at the sun, and the heat haze under the High depth of field is as wide as at
  100 %. (Not run in game.)
- Fixed: on the campaign map the **Light Bounce** and **Path-Traced Ambient** no longer shine through the painted rivers and borders: the
  land's own light showed in them. (Not run in game.)
- Fixed: in sea battles below 100 % render scale (every DLSS mode but DLAA) the marks of selected ships could show as long stripes on
  the water. (Not run in game.)
- Fixed: **Water Caustics (Experimental)** did nothing on the battle's water at Water Quality Ultra and on rivers. It stays off by
  default. (Not run in game.)
- Fixed: **Ray Reconstruction** gets skin's real colour and shine (it was told a much darker, redder skin). With NRD, sunlight
  fades softly round skin again. With **Multi-Bounce**, skin passes light on in its own colour. (Not run in game.)
- Changed: at the first start RenoDX turns off ReShade's own add-ons **Generic Depth** and **Effect Runtime Sync**, once, from the
  next game start on. RenoDX uses neither, and Generic Depth costs a little speed. ReShade effects that need depth (MXAO, ray-traced
  GI) need Generic Depth: turn it on again on ReShade's Add-ons page and restart; it then stays on. (Not run in game.)
- Fixed: with the game's own **Anti-Aliasing** at **MLAA**, edges of bright things stopped at UI Brightness in HDR, and very
  strong colours could change along edges. (Not run in game.)
- Changed: with ray-traced reflections, **Ray Reconstruction** is told that the roughest surfaces, which get no reflection ray,
  have no reflection, as NVIDIA's own programs do; before, it was told one infinitely far away. (Not run in game.)
- Fixed: **Torch and Fire Shadows** also takes the torches that throw the game's own shadows, the ones near units in night
  battles: they now cast ray-traced shadows of buildings too, at any distance, and light Path-Traced Global Illumination and, with
  Fog Shadows on, the fog. Before, the rays did not know them. A torch past Torch and Fire Shadow Lights' number keeps the game's
  own shadow. (Not run in game.)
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
- Fixed: on the campaign map screen-space reflections stretch less behind trees and coasts. (Not run in game.)
- Changed: **Steadier Water Reflections** takes lone bright or dark dots out of calm water the way NVIDIA's denoiser does. Seen with
  **Softer Water Reflections** off. (Not run in game.)
- Changed: **Light Through Banners** and **Coloured Shadows** under Screen-Space Shadows say that they need **Light Through All
  Banners**: unit banners are the only cloth they reach in this game. Nothing else about them changed.
- Fixed: **Screen-Space Shadows** with Resolution below Full lay up to half a pixel too far left and up. (Not run in game.)
- Fixed: one broken pixel could stay as a growing black or bright spot (TAA, Global Illumination, reflections).
  (Not run in game.)

### Review fixes (2026-12-22; built only, not run in game)

Changed:
- **Ray-traced sun shadows replace the game's shadow maps** (they were multiplied): Softness shows in full, no blocky second
  shadow. The baked far shadows from about 200 m, smoke, clouds and the water's shadows stay the game's.
- **The flat far trees and far soldiers cast ray-traced shadows by default** (Far Tree Shadows, Sprite Soldier Shadows), and so do
  the ground and objects under the game's Tessellation (Rarer Objects in the Rays): the replaced shadow maps held them. A saved Off
  is cleared once.
- A new install starts in **HDR (PsychoV35)**, as Reset and Recommended set it. A saved mode stays.
- One big fire (fire_5s_timed) is drawn at the game's brightness at VFX Fire Brightness 1; it was at a fifth.
- Peak goes down to 100 nits. Preset **Off** shows the game's own look on the HDR & Effects page; ray
  tracing, DLSS, Water Clarity and the Graphics pages stay as set.
- More Tests: no rows that change the game's rules (fog of war, unit sight, animals, fire durations) and none that a slider of
  Graphics already moves. A changed rigid_campaign_tree_lod moves to Campaign Tree Detail Distance (now 0.25x to 8x); a switched
  vegetation_create_default_soft_collision keeps its row.

Fixed:
- Ray tracing: a black circle on the ground under the camera, and ground shadows that changed while the camera moved.
- Skin under Ray-Traced Global Illumination and Light Bounce was too dark.
- VFX Brightness reaches 15 more kinds of fire, smoke, blood and arrows (shader model 3.0 / 4.1 and lower qualities); the
  Lens Flare slider reaches the ghosts of the game's HDR flare.
- **Blood Splash brightness** moves every blood effect: stabs, slashes, punches, wounds and big hits stayed darker than arrow blood.
- **Ray-Traced AO and GT-VBAO work with the in-game SSAO off** (every graphics preset but the top one); they did nothing there.
- Fuller ray-traced shadows of trees, grass, far trees and far soldiers: they are cut where the game cuts them (they were a
  little thin).
- With the game's own shadows off, fences, nets and tents have their holes in ray-traced shadows, AO, bounce light and reflections
  (they were solid boards).
- The army flags on the campaign map and the banner poles in battle cast their shadow again with ray-traced shadows (with the
  in-game shadows on; off, the game draws no shadow of them).
- Below 100 % render scale the bloom sits on its light and the vignette on the middle of the screen.
- Rendering Mode SDR: the Vignette slider works on the tone mapper's vignette; bright light is no longer cut early in
  the main output pass.
- PsychoV31's Gamut Compression moves smoothly between 0 and 1. Graphics 2 of 2's Reset resets its tests too.
- The memory of the rays' scene is given back at a loading screen. Under ray-traced AO the game's own AO is no longer computed.

Checked: the 16 newly replaced effect shaders against the game's own bytes on the card (equal at slider 1, all different at 0.99).

In game: a battle with RT shadows at each in-game Shadows setting (no lit band where the shadow maps ended, far shadows from about
200 m as before, far trees and far soldiers cast shadows); a burning siege with VFX Brightness 1 and 2; two battles in a row with ray tracing (memory falls between them).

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

### Open items G01 (2026-11-22; built only, not run in game)

New (then off, `RAYS_REPLACE_MAPS` 0; on since the review fixes of 2026-12-22 above):
- Ray-traced sun shadows can **replace** the game's per-frame shadow maps (one method, as Warhammer II's, Troy's and
  Pharaoh's; ATN 2026-11-22: Replace by default once the proof and a trace pass are in): Softness shows in full, no
  double shadow where the game's map and the rays disagree. The baked far map (from about 200 m), smoke, clouds and the water's shadows stay the game's. Shadow Map
  Size hides under the rays. Every shadow method and shader model the game has: the 5.0 builds (their map read lit
  through an ALWAYS comparison sampler at s1 / s0), the 4.1 / 3.0 gather, fetch4 and software builds (an empty map at the
  atlas's slot) and the hardware_pcf builds (a map of 1): 40 sun shaders, `twattila/sun_replace_maps.hpp`.
  Census: tools\tw\rome2\sun_test\scan_atlas_reads.py (atlas_reads.tsv); WARP: sun_rome2_test P.

Fixed:
- DLAA / DLSS and CMAA2 blend in the frame's own curve: 2.2 with Gamma Correction on (as Attila's and Thrones' since
  11-16); before, at 2.0 while the frame is shown at 2.2 (slightly lighter or darker edges and dark gradients).

Changed:
- PsychoV35's defaults follow the game's own SDR colour (the V35 fit, level B: black / white points assumed 10^-4 / 1):
  Saturation 0.8, Shadows 0.99, Highlight Contrast 1.03 (Contrast 1; `shared.h` ROME2_V35_*). Its grey already was the
  game's curve (x1.000 above the SDR black floor); its colour at equal lightness was x1.227 the game's at 1 - 30 nits and
  x1.282 at 30 - 150 nits, now x0.998 and x1.081; highlights within 5.1 % of Musa's own at 1000 / 203, 6.8 % at
  2500 / 275. The game's SDR raises black (1.4 nits here; no V35 slider makes it): PsychoV35 keeps true black there.
  Reset and Recommended start from these. `test/tw_rome2_thrones_v35` (WARP).
- RT/PT sets the rows the untested flags leave out as Attila's does (ATN 2026-11-22).

Checked:
- Sharp Ray-Traced Reflections: nothing to port. Rome II has no ssr00 / ssr01 (environment_specular_light) family and no
  reflection blur; its only reflections are the water's (waterreflection00 7C9C8ECF into a 1-mip target the water reads
  at once), where the rays' reflection already arrives unblurred.
- Ray Reconstruction's specular guide already takes Fresnel (aa_rr_guides includes Attila's: rr_specular.hlsli).

In game: a battle with RT shadows at each in-game Shadows setting: no lit band at the cascades' ends, the far baked
shadows from about 200 m as before; Gamma Correction on, DLSS and CMAA2: edges and dark gradients as without the AA.

### Model Detail Distance at any time (2026-11-18; built only, not run in game)

- Faster: at **Model Detail Distance 1x** (the default) the game runs its own LOD code (the hook shared with Attila and Thrones
  cost 0.3-0.9 ms summed over the worker threads from its call count alone).
- Changed: the slider works at any time, with no restart: a game started at 1x applies a move up at once, the presets that move
  it (ATN's 1.5x, the maximum's 8x) too, and back at 1x the game's own code is back. The LODs picked are the same at every value.
  Advanced status / ReShade.log: "object detail at 1x: the game's LOD pick left alone", "object detail hooked" while it is above 1x
  ("object detail: not hooked yet" while a write waits for a game thread).
- Checked in `test/tw_engine_code` part 22 (see Attila's entry). Test (ATN): at 1x the log line; move the slider up in a battle:
  "object detail hooked" at once; back at 1x: the log line again.

### Shared round 2 (2026-11-17; built only, not run in game)

- New: **Exact Depth Samples (Experimental, off)**, under GT-VBAO's More Options: each sample takes the depth at its own
  place between pixels (where the four pixels around it lie on one plane), so open ground seen at a low angle no longer
  shades itself. Off: the nearest pixel's depth, as before. `tw_gtvbao_exact` (WARP, a flat view-space plane): off the
  build before's bits; on 0.9821 -> 0.9999 mean (36676 values).
- Changed: the presets **Reset**, **No RT/PT** and **RT/PT** also turn **Texture LOD Bias on All Textures** on
  (ATN: the LOD bias for everything on in every game; on by default already). The bias's level (Matched / Sharper /
  Sharpest) stays yours; the row set off by hand stays off until a preset is pressed.

### Cut-outs in the rays (2026-11-16 next round; built only, not run in game)

- New: **holes in ray-traced shadows**: soldiers' cloaks, plumes, hair and banners and the rigid objects' alpha-tested
  parts (fences, leaves on props) now cut out of the rays' shadows as Attila's do: the unit and rigid captures pass the
  UV, the 88 unit pixel shaders that clip and the shadow pass's alpha test give the masks. WARP
  (test/tw_rays_captures K): the 12 captures' UV = the game's to half a step; CONTROL the plain captures differ.
- The cut-offs (test/tw_rays_captures L, the dump's bytes on an alpha ramp): all 88 unit shaders (the 16 alpha_overlay
  ones too) cut below 128 / 255, the same 8-bit alphas as the rays' 0.5 (0 apart); the rigid alpha test cuts below 0.35,
  as the rays do there (the rows' own cut-off, which the rays take for a cut-out as for leaves; 0 apart). CONTROLS: the
  overlay without a clip cuts nothing; the rigid test at the units' cut-off is 38 alphas apart.
- The fix round's "Not done" line, corrected: Batched Unit Capture never showed here (its row needs the bone pack hook
  Rome II doesn't have; the page dump has it in no state).
- Still not done: grass past every LOD skipping DrawScrub and the Grass Trace button (a Rome II DrawScrub / ScrubUpdate
  hook in the shared graphics hooks, then a grassy battle); the particle rows' fire / smoke at 50 % (a trace of
  97D98192's b3 in a 50 % battle first); smoke shadows from artillery trails (a battle with artillery).
- In game: a battle with RT shadows: cloaks and banners in the sun, a fence's shadow with gaps.

### Fix round (2026-11-16; built only, not run in game)

New:
- **Recommended** preset (first in the presets): HDR (PsychoV35) and Video AutoHDR 0.20, the rest at its default; Output
  Auto turns HDR on with it. ATN's peak presets as before.
- **Time Each Pass (One Frame)**, as Attila's: every pass's GPU time into rome2_pass_timing.txt next to the game's exe.
- Torch and Fire Shadows now on every point light without the game's point shadow map: low-detail lights, the linear
  falloff and the shader model 4.1 / 3.0 builds (26 shaders, before 2).
- Water Clarity, Caustics and Skip the Shadow Maps' water now on every water build: every Water Quality, shadow method and
  shader model (17 waters, 15 shadow readers; before 3 each). The 18 shader model 3.0 water shadow readers stay lit under
  Skip the Shadow Maps.
- Smoke Shadows on every shader model and quality of the three smoke effects (14 shaders, before 7).

Fixed:
- Screen-Space Shadows (Bend) are off under ray-traced sun shadows: one shadow method, as Attila's.
- Modded Auto Exposure: Sensitivity is now in stops (1-8, default 4, as Attila's); it acted in tenfold steps (1.0 was 3.3
  stops). ATN's presets and saved values convert to the same look.
- Unit/Building Indicator Brightness acts in HDR only (Rendering Mode SDR is the game's picture), Attila's label.
- The campaign map's object motion at the campaign's world scale (city walls smeared with a still camera, Attila's v120 bug).
- The in-game Gamma / Brightness line first on page 1; Video AutoHDR / Dithering greyed out at Output SDR; Reset and the
  peak presets say Peak, Paper White, UI, Settings Mode and Output are kept; tooltip typos; credits (Bjorn Ottosson).
- Torch light hook: one atomic without the rays (CPU); DllMain returns TRUE when ReShade's registration fails.

Proven offline (WARP against the game's bytes, failing controls): tools/tw/rome2/lights_r3 (26 of 26), water_r2 (67 of
67), smoke_r3, page1_r4 (auto exposure, indicators); test/tw_unit_shadows part 8 (the shadow cascades pattern once in the
shipped DLL); test/tw_vanilla_exact (57 replaced shaders, before 21; the rest and why in its table); test/tw_psychov35
part 8 (the toe: PsychoV35 the game's from 5% grey up, darker below 1%, where the SDR curve's log toe lifts the shadows).

Not done: Batched Unit Capture (its row
does not show here: no Rome II bone pack hook).

In game: a battle and the campaign with Torch and Fire Shadows, Water Clarity / Caustics and Smoke Shadows at Shader Model
3.0 and 4.1 and Water Quality Low; Motion Debug View on a campaign city with a still camera; Modded Auto Exposure on at 1.3
against the old 0.4 (same look); Time Each Pass in a battle.

### Ray-Traced AO in place of the game's (2026-11-16; built only, not run in game)

- **Ray-Traced AO and Path-Traced AO replace the game's HBAO and GT-VBAO** (ATN: never on top of them), as Attila's and
  Thrones': the game's AO resolve (ssao01, 1ED22F9C) writes 1 under them (`rt_ambient_alone`) and `rt_scene` multiplies the
  traced visibility in after it, so its target holds the rays' AO alone; GT-VBAO isn't drawn then. The page keeps GT-VBAO's
  setting under the rays (`rays_replace_ao`, as Attila's).
- Proven offline: test/tw_rome2_shaders part 3 (WARP): rt_ambient_alone 0 the game's code bit for bit (0 of 4096 pixels
  differ), 1 every channel 1 (4096 of 4096); CONTROL the game's occludes (4001 pixels below 1).
- In game: Ray-Traced AO in a battle: corners lighter than before (no HBAO under the rays' AO); Path-Traced AO: no game AO
  under the paths' light; GT-VBAO and the game's HBAO unchanged without rays.

### Gamma Correction in every mode (2026-11-16; built only, not run in game)

- **Gamma Correction** (same row, on by default) now also acts in the HDR modes, as Attila's and Thrones': the game's
  gamma 2.0 picture as a gamma 2.2 display shows it (deeper shadows; PsychoV35 at Paper White 203: 1 % grey 2.03 -> 1.28
  nits, 5 % 10.15 -> 7.52, 18 % 36.54 -> 30.78, Peak still Peak). The row shows in every Rendering Mode. Rendering Mode SDR
  on an HDR display: On is now that gamma 2.2 picture too (before: the brighter gamma 2.0 one, now Off); on an SDR display
  nothing changes. The swap chain proxy decodes the frame with its gamma (twattila/frame_gamma.hlsli: 2.2 on, 2.0 off);
  the lens flares and the videos encode with it, so at Lens Flare 1 and Paper White = UI the game's own add stays exact.
- Proven offline: test/tw_vanilla_exact (Vanilla still the game's bytes; the Gamma Correction check on every shader it
  changes, every Rendering Mode) and test/tw_psychov35 part 7 (off and Rendering Mode SDR the same picture as before, on
  within Peak).
- In game: Rendering Mode SDR and every HDR mode with the row on and off: scene, UI, lens flares, videos.

### Parity round 2 (2026-11-14; built only, not run in game)

- Shared step (built only, not run in game): Torch and Fire Light / Shadows from Path Tracing (Experimental, off, as Attila's); Faster Smoke Shadow Build (Experimental, off; where Smoke Shadows are).

New:
- **Reflection Quality** (Reflections and Water's Quality; 1 the game's): the water's reflections take finer steps (Game's method) or more of them (Hierarchical). Attila's row.
- **Light Through All Banners** (Shadows' More Options, Experimental, off; RT/PT leaves it off): the unit banners let sunlight through as thin cloth, in the rays and in Bend.
- **Rarer Objects in the Rays** (Shadows' More Options, Experimental, off): with the game's Tessellation on, the ground and the tessellated objects are in the rays' scene (before: left out; the ground then cast no ray-traced shadow). Attila's row. Proven on WARP against the game's bytes (test/tw_rays_captures T and G: the captures are the game's world positions bit for bit, the ground's the lower of the two the game draws near and far from the camera; far away the game's own tessellation draws the same triangles).
- **Skip the Game's Shadow Map Work** (Shadows' More Options, Experimental, off): with Skip the Shadow Maps, the game stops preparing most of the shadow map draws the rays replace (less CPU time in forests and big battles). Attila's and Thrones' row on Rome II's own model-manager draw (its code read: one match, one argument fewer than Attila's); which passes it leaves out is learned in game, as there.
- **Two Shadow Cascades Under Rays** (Shadows' More Options, Experimental, off; applies after a restart): with Skip the Shadow Maps, the game prepares 2 sun shadow cascades, as at its lower Shadows settings, instead of 3 or 4 (its own sizes kept). Attila's row on Rome II's own shadow set-up (its code read: the cascade count and tier its Shadows settings 1-2 use; tools/tw/rome2/p2r2_cascades.txt).

Fixed:
- Water reflections below 100% (Game's, Hierarchical and Ray-Traced): the depth, its pyramid and the rays are read at the view's share of the screen.

Proven offline: test/tw_rome2_shaders (WARP, the build before against this one): at 100% bit-identical with all three methods; at 50% the same picture as at 100%, bit for bit; the build before and the share unbound differ there. The banners: their 4 army_banner_flag models are the only ones of Rome II's 14337 with their material, and the traces' rigidtextureblendwind draws have exactly their index counts (rigidtextureblend also draws ships' damage parts: solid).

Settled, no change: the 12 sun shaders the scale census left unclear are right below 100% (their one camera-projected uv is read only by the ambient occlusion's whole-texture read, so the two patches cancel); 7F44346E is never drawn (data_rome2.pack's 28C847C0 replaces it).

Won't:
- Reflection Rays and the SSR Denoiser: Attila's rows drive its own SSR's resolve, which needs hit targets and camera constants Rome II's water reflections have not (its waterreflection00 writes one target, binds no camera and reads its depth at t1).
- Grass Height Distance: none of the 6 grass vertex shaders shrinks blades with distance (the position comes before any camera term); the pixel shaders drop blades past 200 m.
- The sail symbol in the rays: as Attila's, a decal on its sail (the same positions as the sail's), which is in the rays already.

Not done (each waits on a game run):
- Grass past every LOD skips DrawScrub (Attila v159) and the Grass Trace button: Rome II's DrawScrub is another function (6 arguments, its own key, a shared LOD picker with a quality override read only at run time). It needs a hook of its own, then a grassy battle with the hook's counts (tools/tw/rome2/par_r2_scrub_read.txt).
- Particle Resolution, Smooth Half-Size Particles and Full-Resolution Particle Edges: the 50% battle trace with fire and smoke of Parity round's Not done.
- RT/PT as Attila's (Smoke Shadows and Water Caustics on in RT/PT): ATN decides.

Test (ATN):
- A river or coastal battle at 50% (DLSS): water reflections in place as at 100%, with each Reflection Method. Reflection Quality 4: fewer gaps; 0.25: coarser.
- Light Through All Banners on with RT shadows: where a unit banner casts a ray shadow, it is lighter. Off: as before.
- The game's Tessellation on, a battle on hills with RT shadows, Rarer Objects in the Rays on: hills and tessellated walls / rocks cast ray-traced shadows (off: the ground casts none), no dark speckles on the ground; ReShade.log without "left out: vs B1C7E29F" / "E51A2D2A".
- A big siege or forest battle, RT shadows with Skip the Shadow Maps on, then Skip the Game's Shadow Map Work on: ReShade.log "Shadow map work: the model manager's pass draw hooked" and "pass kind ... draws only into the sun's map"; FPS (CPU-bound) against off; shadows as before. Decides: default on under Skip the Shadow Maps.
- The same with Two Shadow Cascades Under Rays on and a restart: ReShade.log "Graphics: shadow cascades found"; FPS against off; no change in the near shadows, mid-distance shadows as before (the far baked ones nearer is the risk). Decides: keep or drop.

Build: `cmake --build build32 --config Release --target renodx-twrome2.addon32`; tests: `test/tw_rome2_shaders/run.ps1`, `test/tw_rays_captures/run.ps1` (T, G), `test/tw_unit_shadows/run.ps1` (8).

### Parity round (2026-11-14; built only, not run in game)

New (Experimental rows start off; RT/PT turns on what it turns on in Attila unless marked):
- **SDR (monitors without HDR)** preset button, and on the first start without an HDR display the add-on starts in SDR.
- **With vanilla unit sizes**: the graphics preset for the game's unit sizes (beside the 4x / 8x one).
- Rays' scene: **Far Tree Shadows** and **Sprite Soldier Shadows** (Experimental, off; RT/PT leaves them off), the campaign's trees, cloth, sails and ropes. Cloth and sails let light through (**Coloured Shadows** shows) and **Smooth Banner Shadows** (Experimental) is there.
- **Fog Strength** (Extra): the battle fog's thickness, 1 the game's.
- **Texture LOD Bias on All Textures** (Experimental), as Warhammer III's.
- **Smoke Shadows without rays** (Experimental, off), as Attila's.
- Soldiers' shadow distance 0 while Skip the Shadow Maps leaves the sun's map without casters (as Attila's).
- **Fog Shadows** and **Torch and Fire Light in Fog** (both Experimental, off; RT/PT turns them on).
- **Small Soldiers as Sprites** and **Sprite Size** (Experimental, off).
- Bend: **Light Through Banners**, **Coloured Shadows** and **Light Through Foliage** (Experimental, off), also with in-game MSAA.

Proven offline: the captures (cloth, sails, ropes) against the game's bytes on WARP; fog with no rays bit-identical; Fog Strength 1 bit-identical; foliage draw order in all 56 of ATN's traces with foliage; highlight indicator, depth of field and the game's SSAO right below 100% (only the view depth from their NDC). Hue Clip measured on Rome II's own chain (test/tw_psychov35): 90 by Attila's rule; the default stays 80.

Test (ATN):
- First start with no ReShade.ini on an SDR monitor: SDR preset applied. SDR button on an HDR one: SDR picture.
- A battle with RT shadows, Skip the Shadow Maps on: far trees, sprite soldiers (Far Tree / Sprite Soldier Shadows on), banners, tents, sails and ropes cast ray shadows; soldiers keep theirs.
- A campaign: the campaign's trees cast ray shadows.
- Fog Strength 0 / 2 in a foggy battle; Fog Shadows on: light shafts, no black fog; with Torch and Fire Shadows, torches light the fog at night.
- Bend: Light Through Foliage 0.5: grass and leaf shadows lighter, walls and soldiers' not; also with in-game MSAA. Light Through Banners on a battle with tents.
- Smoke Shadows without rays (Bend or the game's shadows): smoke darkens the ground below it.
- Small Soldiers as Sprites on in a big battle: FPS against off, sprites at Sprite Size.
- Texture LOD Bias on All Textures on, below 100%: sharper ground.
- Everything above off: the picture as before.

Not done:
- Light Through All Banners: done in Parity round 2.
- Particle Resolution, Smooth Half-Size Particles and the 26 soft-particle rows below 100%: the particles read the depth through cb_vfx's g_viewport_offset_scale, which no trace logged. Smallest step: one 50% battle trace with fire and smoke logging 97D98192's b3. The virtual texture's page_touch 28C847C0 waits on the same trace (its cb2).
- Grass Height Distance, the water reflection rows and the scrub skip: settled in Parity round 2.
- The game's MSAA sun shaders (24) are over-patched below 100% in the scale census; below 100% needs an upscaler, which in-game MSAA stops.
- Tessellated rigid objects and terrain (in-game tessellation, in no run): done in Parity round 2 (Rarer Objects in the Rays); the sail symbol (on its sail) stays out of the rays' scene.

Build: `cmake --build build32 --config Release --target renodx-twrome2.addon32`.

### Faster Game CPU Code (2026-11-14; installed as "rome2 r3" with Round 3, installed 07:50 with renodx-tw-dlaa64.exe helper112, not run in game)

New:
- **Faster Game CPU Code (Experimental, off)**, under the ray-traced options' More Options, as Attila's and Thrones': the soldier draw's rounding, the half floats (sprite soldiers) and the animations' fmod run faster with the same results, each checked against this game's own code (every register, the x87 state; test/tw_engine_code with this game's DLL).

Test (ATN): a big battle, Faster Game CPU Code on: ReShade.log "soldier draw rounding, half floats, fmod faster", then "on"; FPS against off; soldiers, sprites and their animations as before.

### Round 3 (2026-11-14, torch and smoke shadows and water reflections from the rays; built only, not run in game)

New:
- **Torch and Fire Shadows (Experimental, off)**, under the ray-traced shadows' More Options: torches, fires and the other point lights cast ray-traced shadows (each light read from its own draw); with Path-Traced Global Illumination they also light what the screen never saw. RT/PT turns it on, as Pharaoh's.
- **Smoke Shadows (Experimental, off)** and Smoke Shadow Quality: the smoke of arrow and shot impacts, of battle and campaign fires and of collapsing buildings dims the rays' sunlight on what lies below it, as Attila's. Fire's glow, the units' dust, trails and torches cast none.
- **Water reflections from rays**: Reflections and Water's Method gains **Ray-Traced (DXR, Experimental)** (off by default): the sea, lakes and rivers reflect what the rays find, also what is off screen or hidden, in this frame's water; with Samples, Reuse, Steadier and Softer Water Reflections. RT/PT turns it on, as Pharaoh's.

Fixed:
- Smoke Shadows' smoke took its texture one level blurrier than the game draws it (the effects' viewport read as half its size).

Not done:
- Torch shadows from the low-detail and older-GPU light shaders (in no run): done in the Fix round (2026-11-16); under
  in-game MSAA none (no rays there).
- Smoke shadows from artillery trails: in no run yet.
- Cutscene Point Light Shadows: High: the game never reads that value.

Test (ATN): a siege at night and a daytime battle with burning buildings, RT shadows on. Torch and Fire Shadows on: walls, units and trees throw torch shadows, no black or flashing patches; ReShade.log has "Local lights: the first read from a light draw's constants (b2)" and "First run: Torch and Fire Shadows". Smoke Shadows on: the ground under thick smoke is darker in sunlight, the shadow moves with the smoke; the log has "Smoke Shadows: one particle a quad of vertex shader". Reflections Method Ray-Traced on a coastal or river battle: walls, ships and trees in the water, also those off screen, no black or shifted reflections near the shore, the log has "First run: Ray-Traced Water Reflections"; also below 100%. All off: the picture of Round 2. FPS in a big siege with each on and off.

Build: `cmake --build build32 --config Release --target renodx-twrome2.addon32`.

### Round 2 (2026-11-13, toward Attila's package; "rome2 r2", installed 22:59 with helper110, not run in game)

New:
- **Water Clarity** and **Water Caustics (Experimental, off)** on the battle water (plane Ultra and High, rivers), as Attila. At 1 / 0: the game's water. RT/PT leaves Caustics off here.
- **Skip the Shadow Maps (Experimental, off)**, under the ray-traced shadows' More Options: nothing is drawn into the game's near sun shadow map, the rays alone shade there (the water, rivers and campaign sea too); the far baked shadows stay.
- **Campaign Tree Detail Distance** (Graphics 2 of 2) and Attila's **With my 4x / 8x unit sizes** button. What I would use: unchanged.

Fixed:
- The Ray Tracing Debug View is drawn.
- Below 100%: the final pass's distortion and depth of field at the right place again.
- DLAA / DLSS read the picture's encoding right (gamma 2.2 there, as Attila's).
- Ray Reconstruction no longer takes the ground for water.
- With in-game MSAA on, ray tracing and frame generation stay off (DLAA / DLSS can't run there; before: the rays ran on).
- Frame generation: lens flares are part of the generated picture, not taken for UI (as Attila).

Not done:
- Ray-traced water reflections: the water is drawn after its reflections, with no surface to trace from yet.
- Point light shadows: the game's lights come one draw per light from a constant buffer, not Attila's instances.
- Smoke shadows: many effect shaders, the shared code takes one.
- Cutscene Point Light Shadows: High: the game never reads that value.

Test (ATN): a battle, RT shadows on, More Options: Skip the Shadow Maps on: shadows still on units, walls and water, faster in sieges; DLSS with Ray Reconstruction on grass and the ground (no smearing); Water Clarity 4 and Caustics 1 on a river; in-game MSAA x2 / x4: HDR right, no rays, no frame generation. Next trace: a menu-started one with this build, below 100%, a siege at night, MSAA off.

Build: `cmake --build build32 --config Release --target renodx-twrome2.addon32`.

### Trace build (2026-11-13, for the data run; built only, not run in game)

- **Scripted runs and traces for the bring-up data run, nothing else changed** (5cbbff5e): `RENODX_TW_SET` (keys and button labels), `RENODX_TW_SHOT`, `RENODX_TW_PROFILE` as Attila and Pharaoh (`twattila/test_hooks.hpp`); the frame trace also on demand (`renodx_trace_now` next to the exe) and at 100%, with the constants of the sun draws, tone mapper, water, SSAO resolve, battle fog and units once, and the units' vertex inputs and instance counts at each draw. Page dump before / after: the same rows.

Build: `cmake --build build32 --config Release --target renodx-twrome2.addon32`. Manual check: with `renodx_trace_now` put next to `Rome2.exe` in a battle, `ReShade.log` says "Frame trace: N lines saved to" within a few seconds.

### Round v45 (2026-11-12, shared code from Attila / Warhammer III; built, not released, not run in game)

- **Bend Screen-Space Shadows: Auto Thickness removed** (ATN: it broke at some angles).

### Round v42 (2026-11-11, shared code from Attila / Warhammer III; built, not released, not run in game)

- **Object Motion Vectors: each soldier keeps its own bones.** When the game packs its soldiers' bones into the animation pages more than once a frame (big battles), a later round's soldier at a reused row shared a key with an earlier one and could take its last-frame bones: false motion on still soldiers' shields, swords and spears under DLSS, FSR or XeSS. Keys are now this frame's and new after every page write (`twattila/object_motion.hpp`; the 64-page clear that gave page 65 page 1's key is gone). WARP `test/tw_unit_pack_rounds` (Attila's path; this add-on claims bones in the draw, so the keys are its fix).
- **Bend Screen-Space Shadows: Auto Thickness (Experimental, off)** (each object as thick as it is wide: fuller shadows behind walls and carts, poles stay thin) and **Softer Away from the Caster (Experimental, 0 = off)** (sharp at contact, softer farther away, by the sun's size). Every row off: today's shaders and picture (WARP `test/tw_screen_space_shadows`, to the bit).

Build: `cmake --build build32 --config Release --target renodx-twrome2.addon32`. Manual check: a paused big battle, the camera around the armies and back, Object Motion Vectors on: weapons on still soldiers stay still. Screen-space shadows with the new rows off: the picture as before.

### AO depth-level recovery (F15, 2026-11-09, GPT-6 Astra; not run in game)

Failed depth-level texture/view creation now releases all partial views and retries at the same resolution after a one-second cooldown. Build: `cmake --build build32 --config Release --target renodx-twrome2.addon32`. Manual check: use an AO mode that reads depth levels, change resolution/render scale, and verify stable AO; after a transient allocation failure, depth levels should recover without another resolution change. Failure injection and real D3D11 WARP readback results are in `docs/Attila-crash-audit-2026-11-08.md` at the repository root. No shader behavior was changed.

### Native hook removal (F14, 2026-11-09, GPT-6 Astra; not run in game)

Failed native hook removal now keeps the addon loaded until process exit, retains its hook records for retry, and makes surviving callbacks pass through. Normal successful removal releases its extra module reference. Test build: the existing 32-bit target below. Manual check: unload/reload after Graphics hooks activate; normal removal should unload, while a logged removal failure deliberately keeps the DLL resident until restarting the game. Offline failure/retry tests and shared builds are recorded in `docs/Attila-crash-audit-2026-11-08.md` at the repository root.

### Startup worker lifetime (2026-11-08, GPT-6 Astra; not run in game)

The startup audio-setting worker is now cancelled and waited for through its actual thread exit before unloading the add-on. Its progress flag alone did not cover capture and CRT cleanup. Manual check: unload/reload during the first minute with an audio-memory test enabled, then after it completes; no worker may execute unloaded code. Shared build and offline checks are recorded in HANDOFF.md.

Build: `cmake --build --preset clang-x86-release --target renodx-twrome2.addon32` (32-bit game).

## v48 (2026-11-12, PsychoV35 round; built only, not run in game)

- **HDR (PsychoV35)** (Rendering Mode 3): Musa's custom PsychoV35 (`twattila/psycho_test35.hlsli`, shared with Attila and WH3) with its own sliders (`v35_*`) and **Hue Clip Emulation** (`twattila/psycho35.hlsli`, `psycho35_settings.hpp`). Hue Clip Emulation (0 - 100, default 80) toward the stock xyY path (the luminance clamped at the white point before bloom, the log S-curve, each channel clipped); default 80 (part 5: a luminance curve, then the clip). Reset and Recommended in PsychoV35 (no Extended mode here).
- Hue Clip default from test/tw_psychov35 part 5 (WARP): its kind of stock curve on the scene, PsychoV35 right after, the OkLab hue error against the per-channel SDR clip where it clips; not measured on this game's own chain.
- Other modes: unchanged code paths (not bit-checked on this game; Attila's and WH3's are).

## v47 (2026-11-05, WH3's batch 5; built only, not run in game; renodx-tw-dlaa64.exe helper89, bridge v29: ship them together)

- **Shared helper:** ray-traced reflections without path tracing read last frame's colour squared back under Ray Reconstruction, and the Light Bounce without paths fills their radiance cache (WH3's batch 5). Its log: a real fault leaves one line and renodx-tw-dlaa64.dmp; whose device a GPU reset removed, with its reason and the time.
- **Path-Traced AO learns 150 frames before it starts, not 30** (WH3's batch 5: a battle's first frames gave 30 % less light). AO under Ray Reconstruction stays REBLUR, as before (Attila and WH3 have a row for it). Not run in game.

## v46 (2026-11-03, built only, not run in game)

- **Path Tracing with the game's or Bend's shadows**: the paths now get the sun's direction there too (as Attila's v135).
- **Frame generation with Output SDR**: the picture no longer turns red (as Attila).
- **Frame generation with Output scRGB**: works when turned on in game, no restart (as Attila). Ship with the helper built from
  this commit or later, not helper71.
- **Gamma Correction** (Rendering Mode SDR, on by default). On: any in-game Gamma shown as gamma 2.2, today's picture. Off:
  the game's own picture at the in-game Gamma. Rendering Mode SDR on Output SDR ignores Paper White (as Attila).
- **Fog & Sky Smoothing** (Off / Low / Medium / High + Strength, off by default, as Attila): the sky cube's vertical lines in thick fog. The fog shader 0x259AEC56 is now replaced.
- **Extra in Rendering Mode SDR**: Bloom, Lens Flare, God Rays, Vignette, DOF and Distortion work there (at 1 the picture is unchanged). Film Grain and Indicators stay HDR-only.
- **Wrong constants from the decompiler** (checked against the game's own shaders):
  - In-game depth of field: the sharp range around the focus was about 30% too narrow (f x f, the game has 2 x f x f).
  - UI and the historical battle map: sprites the game flags to swap red and blue now swap.
  - Constant tone mappers (0x32F67EF7, 0x682B15ED) in Rendering Mode SDR: brightness used the log range, now the game's. HDR unchanged.

## v45 (2026-10-28, untested in game)

- Screen-space shadows fade out from 40% to 60% of the far plane's distance (Attila v93: the campaign's sky backdrop
  shadowed itself).

## v44 (2026-10-28, untested in game)

- Screen-space shadows' Debug View goes through DLSS like the shadows in the picture (Attila v92).

## v43 (2026-10-28, untested in game)

- Screen-space shadows below 100%: no more striped hills and combed fence shadows (Attila v91: Bend's surface
  thickness and bilinear threshold over the render share).

## v42 (2026-10-28, untested in game)

- Frame generation's HUD-less image from the frame's last output pass (hdr_to_screen, the HDR output), not the first
  one AA ran at (Attila v90: there it was darker, and HUD Recomposition took the whole screen for UI).

## v41 (2026-10-28, untested in game)

- **Below 100%, the AO blur and the water refraction keep their 100% detail** (Attila v89): they draw their whole
  half-size target, and the 72 light and 59 water shaders that read them read the whole view.
- Frame Generation Debug View steps aside while the ReShade menu is open.

## v40 (2026-10-28, untested in game; renodx-tw-dlaa64.exe helper24, bridge v13: ship them together)

- **Effects at Output Resolution** (Anti-aliasing, on by default): while DLSS renders below 100%, ambient occlusion,
  Light Bounce, shadow softness and ray-traced ambient occlusion keep their 100% detail (Attila v88).
- **NVIDIA Reflex** (Off / On / On + Boost): without frame generation too, with any anti-aliasing; Frame Rate Limit
  works with Reflex on (Attila v86).
- **HUD Recomposition** gives DLSS-G a one-byte UI alpha (faster); **Frame Generation Debug View** (Attila v87).
- DLSS preset L by default; a red note in Ray Tracing: not working correctly yet (Attila v85).

## v39 (2026-10-28, untested in game)

- **Below 100%** (DLSS modes and custom render scales): **grass** looks as at DLAA all over the screen. Outside the
  top-left part it read the ground's distance from the wrong place, so the blades did not blend into the ground.

## v37 (2026-10-27, batch 5, untested in game; the helper GPU-tested)

- renodx-tw-dlaa64.exe **helper22** (in the zip; bridge v11, needs this addon): **ReSTIR GI v2** (compared with
  Embark Studios' kajiya, MIT / Apache 2.0, not copied): fireflies clamped, history only on a surface facing the same
  way, and every third frame the reused light is checked again: a light switched on or off shows within 3 frames
  (was about 20). **Partitioned TLAS** fixed (its update operations stalled the GPU after BLAS compaction) and on
  again. **Mesh instancing**: instanced draws build one BLAS placed once per instance.
- **Light Through Leaves** (off by default, with Ray-Traced Sun Shadows): leaves let a quarter of the sun through
  each, cloth and sails about a third; only where the rays are the shadow (past the game's own shadow maps).

## v36 (2026-10-27, untested in game; the helper GPU-tested)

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

## v35 (2026-10-27, untested in game; the helper GPU-tested)

- **Path Tracing** (Experimental, Anti-Aliasing section, with DLAA / DLSS): the ray-traced Light Bounce's rays become
  paths (Path Tracing Bounces 1-4): a ray that meets a surface the camera does not see takes its light from a world
  radiance cache (filled from the screen every frame), else from the sun and the game's own lighting learned from the
  screen times the surface's colour, and goes on from there. The Light Bounce's resolve, denoiser and apply follow.
- Ray-traced reflections: not here (the game has no reflection pass for objects; its screen-space ones are
  the water's, and water is not in the traced positions). Their settings are hidden.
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

## v34 (2026-10-27)

- **DLSS below 100%: the game's own passes** (ATN: post-processing, shadows, reflections and our effects at DLSS):
  twattila/view_share.hpp patches the game's shaders as they are created. Positions rebuilt from texture
  coordinates (point lights, decals, battle fog, water, refraction, particles, the game's SSAO, markers, the SSR
  ray casts) use the view's share of the targets, projected reads land in it, and passes that read the 3D image at
  the display's size (the bloom / exposure downsample: bloom lines up with the image, the tone mapper reads it at the
  view's coordinates) read only its rendered part. After DLSS, depth of field, distortion, fog of war and photo
  mode read depth and distortion at the render share (twattila/render_scale.hlsli). WARP test: every patched shader
  of 8 dumps creates. Checked in game at 50% (Troy, Rome II): full frame, frame generation on.
- Lens flares drawn after DLSS (no viewport of their own) get the full screen again.
- **Ray-Traced Light Bounce** (Experimental, Anti-Aliasing section, with DLAA / DLSS and the Light Bounce on): the
  Light Bounce finds the light arriving at each texel with rays through the ray-traced scene (cosine-weighted, Rays
  1-16, Range 1-50 m) in place of its screen-space search: a ray's hit gives the prepared light where the camera sees
  that same surface (else nothing, as before), so no thickness guess behind what the camera sees and light from
  farther away. Its resolve, denoiser and apply are the Light Bounce's (rt_scene.hpp TraceLightBounce, helper
  rt_bounce.cs_6_5.hlsl; bridge v7, renodx-tw-dlaa64.exe helper16: the zip's helper must be the new one).

## v33 (2026-10-27, untested in game)

- **Ray-traced sun shadows and ambient occlusion** (Experimental, Anti-Aliasing section, with DLAA / DLSS and
  renodx-tw-dlaa64.exe): Attila's (rt_scene.hpp) on Rome II's 45 scene shaders (old and custom terrain, rigid, rigid
  blend / wind, branches, leaves, units; two builds of most), capture shaders made from the game's own
  (tools\tw\rt_port.py); GPU test (rt_capture_test.py): 45 of 45 match the game's positions.
- **DLSS Mode** (Anti-Aliasing, with DLAA; as Tales of Arise and Shogun 2): DLAA (100%), Ultra Quality (77%),
  Quality (66.7%), Balanced (58%), Performance (50%), Ultra Performance (33.3%), Custom (Custom Render Scale 1-100%;
  was a 33-100% slider: a saved scale below 100% is now the Custom value, pick Custom to use it).
- **DLSS render scale, checked below 100%**: render sizes are now whole units of the display's aspect ratio (16 x 9 at
  4K, as Tales of Arise, Ryse and Shogun 2; each side was rounded on its own before, so the aspect drifted a little and
  static pixels got motion toward the edges). **Texture LOD Bias** (Anti-Aliasing: Off / Matched / Sharper / Sharpest,
  default Sharper; Shogun 2's sampler clones, now twattila/texture_lod_bias.hpp, for the main view only): textures stay
  as sharp as at the display's resolution. Screen-space shadows keep their length on screen (their samples x the
  render share).
  **GT-VBAO** turned texture coordinates (the display's) straight into screen positions: below 100% its geometry was
  stretched; now the view's own coordinates (g_viewport_dimensions), and samples past the view's edge (stale texels
  there below 100%) are skipped. WARP test (warp_tests\ao\render_scale_test.cpp): the same scene at 50% in the
  top-left of 2x textures matches 100% (mean difference 0.0005). The game's own HBAO has the same flaw (its code):
  use GT-VBAO below 100%.
- Ray tracing (helper15, bridge v6): the helper loads the Agility SDK 1.619.6 from its D3D12 folder (DXR 1.2 on drivers
  with shader model 6.9: opacity micromaps for the leaves), units are refitted between rebuilds, and the sun's disk
  gives soft shadows (Sun Softness). Ray Reconstruction there now passes the colour's exposure and create flags (no
  change for these games). Ship renodx-tw-dlaa64.exe, D3D12\D3D12Core.dll and AGILITY_SDK_LICENSE.txt together.

## v32 (2026-10-26, untested in game)

- **Frame Generation (Experimental)** (Anti-Aliasing: Off / 2x / 3x / 4x, Reflex Boost; needs DLAA or DLSS), as Attila's
  v74: NVIDIA's DLSS Frame Generation in renodx-tw-dlaa64.exe (Streamline's sl.*.dll and nvngx_dlssg.dll next to it,
  STREAMLINE_LICENSE.txt), presenting into a child window over the game's; the HUD-less image from the tone mapper's
  output through the addon's swap chain shader. Needs an RTX 40 or newer GPU, a windowed or borderless game, Output
  HDR10 or SDR; turn the game's VSync off. GPU tests: 2 / 3 / 4 frames presented per rendered frame, the mouse goes to
  the game's window, the HUD-less image drawn without touching the game's bindings.
- Object motion: its target half the size (R32G32: the motion as two halves and the depth; 66 MB less at 4K) and its
  depth match absolute (4e-6, was 0.1% of the depth: surfaces drawn later in front no longer take an object's motion far
  away). twattila/object_motion.hpp now holds it (shared with Shogun 2's DLSS addon).

## v31 (2026-10-26, untested in game)

- Screen-space shadows fixed (ATN: lines, shadows pointing away from the sun): the shared code read the sun's direction
  from Attila's lighting buffer (b2, c0.y) and its camera's layout in every game. Each sun draw now names its own (from
  the game's shader dump: tools\tw\sun_draw_layouts.py): Rome II's sun direction is at c0.x, and 6 of its sun shaders
  (no shadows) have an older camera layout, copied into Attila's for these passes. WARP check
  (tools\tw\warp_tests\sss\sss_scene.cpp, the sun direction at c0.y / c0.x / c1.x): the same shadows.
- Graphics 2 of 2 trimmed (ATN): More Tests keep only campaign map, grass & trees, units, buildings and culling (More
  Tests: Buildings & Culling); Attila's tests stay.
- Fixed: with Global Illumination on, the Light Bounce drew the sun draws itself and the anti-aliasing never saw the
  main camera and depth there (DLAA / TAA without them): its hook now runs first.
- DLSS Render Scale and Ray Reconstruction (Experimental, as Attila's; Anti-Aliasing DLAA): below 100% the 3D image is
  drawn smaller and DLSS upscales it; Ray Reconstruction's guides from Attila's G-buffer (the same). The screen-space
  shadows and the AO filter keep to the 3D image's corner of the screen-size textures (Bend's RenderSize).
- DLSS / DLAA motion vectors for everything that moves on its own (as Attila's v69-v70: twattila/anti_aliasing.hpp
  object motion), 59 of the game's vertex shaders: grass and plants, leaves and branches (both builds of each, and the
  low-quality ones), units (bone history off: Rome II samples its bones by coordinates), rigid objects (ships, siege),
  cloth, sails, ropes, both oceans. Made by tools\tw\attila_motion\port_motion.py (classify_motion.py picks them from
  the dump); GPU check test_motion.py: every motion shader's SV_Position bit-identical to the game's, last frame's
  position as the game's shader at last frame's camera / time / placement; cloth checked with deformed_test, sails and
  ropes not (the test knows the cloth layout only).
- renodx-tw-dlaa64.exe (bridge v4, rebuilt): ray tracing BLASes compacted; switching between Ray Reconstruction and DLSS
  / DLAA frees the other's NVIDIA feature; the addon waits up to 5 s for a new NVIDIA feature (was 100 ms: changing the
  preset or Ray Reconstruction in game turned DLAA off).


## v30 (2026-10-26, untested in game)

- DLAA bridge v4 (Attila's ray tracing and Ray Reconstruction share it): this addon needs the renodx-tw-dlaa64.exe in
  this zip (an older helper refuses it, and DLAA stays off). Nothing else changes here: the shared anti-aliasing,
  screen-space shadow and motion code took Attila's additions without using them.

## v29 (2026-10-26)

- The DLAA helper (renodx-tw-dlaa64.exe) updated with Attila's DLSS render scale (its shared block v2: the output size);
  DLAA here works as before. Use this helper with this addon (an older one is refused).

## v28 (2026-10-26)

- Anti-Aliasing DLAA (NVIDIA's, RTX; ATN): NVIDIA's DLSS runs only in 64-bit processes, so a 64-bit helper
  (renodx-tw-dlaa64.exe next to the addon, with nvngx_dlss.dll; twattila/dlaa_helper, build.ps1) runs it on textures
  and a fence shared with the game (twattila/dlaa_bridge.hpp / dlaa_bridge.h): this frame linear in BT.2020, the
  scene's depth and the camera's motion (aa_dlaa_prepare: the TAA's jitter and cameras), NVIDIA's result back to the
  2.0 encoding (aa_dlaa_finish). The game's GPU waits for the helper's fence value only after it answered (no answer in
  100 ms, 5 s the first time while NVIDIA sets up: DLAA off, the frame as it is). DLAA Preset K / M / L. Motion is the
  camera's only: units, flags and swaying grass / trees can smear (their own motion vectors are the next step).
  Tested on the RTX 5090 without the game (tools\tw\warp_tests\dlaa\bridge_test.cpp, 32-bit: 117 of 120 frames
  through DLAA, output finite); not yet in game.

## v27 (2026-10-26)

- Attila's layout (ATN): Settings Mode HDR & Effects / Graphics 1 of 2 (Ambient Occlusion, Global Illumination,
  Screen-Space Shadows, Anti-Aliasing) / Graphics 2 of 2 (Graphics (Experimental) and the tests), Attila's colours
  (twattila/feature_settings.hpp).
- Screen-Space Shadows (Bend Studio's, twattila/screen_space_shadows.hpp): Rome II's 40 shadowed sun shaders end their
  shadow with `min rN.c, rN.c, rM.c` (the cascades joined) before the same `div`; the patch takes it (and inserts after
  the instruction's real length: a fixed 5 tokens broke the 7-token `min`). All 40 patched and created on WARP.
- Anti-Aliasing (SMAA / CMAA2 / TAA, twattila/anti_aliasing.hpp) on the tone mappers, as Attila.
- Graphics 2 of 2: Attila's tests that Rome II's code reads (42 of 61) and 525 More Tests (every other graphics value it
  reads; more_tests.h from tools	w	w_game_tests.py), at-start tests as Attila; engine_values.txt lists the values.
- Water reflections: Reflection Method Hierarchical (default): helpers.hlsl's water SSR (waterreflection00, 0x7C9C8ECF)
  marches the FidelityFX hierarchical way (twattila/ssr_march.hlsli, shared with Attila's; world space here, the pyramid
  from its depth at t1) instead of 200 x quality fixed steps: no gaps or length limit. Game's: the original.
- Sky Debanding (Attila's, twattila/sky.hlsli) in Extra (Experimental), default Off: skydome main / gbuffer (3 shaders).

## v19 (2026-10-24)

- Light Bounce with the game's MSAA (ATN: "support every AA"): its *_ms directional light draws hooked too (24: slm / skinlm, highdef / lowdef, every shadow method; 4x,
  from the pack dump: each one's G-buffer slot and camera), the light buffer resolved for the trace, the prepare and the
  apply as *_ms builds (twattila/light_bounce_gbuffer.hlsli: Texture2DMS, the prepare at sample 0, the apply per
  sample as the game's MSAA lighting). FXAA / MLAA / off were already fine.

## v18 (2026-10-24)

- Ambient Occlusion Game's at its own cost (ATN): the replaced AO pass (ssao00, ssao01) is the game's code only (#else of
  AO_BITMASK); the Visibility Bitmask is the addon's own pixel shader compiled from the same file (ao_bitmask00 / 01.ps_5_0.hlsl: #define
  AO_BITMASK), which twattila/ao_pass.hpp draws in its place (the game's bindings, the addon's settings at b13) only
  when it is selected. Before, one shader held both paths, so Game's paid for ours.
- Light Bounce with the game's MSAA: not supported (ATN's "no effect"): the game then lights with directionallight
  ps41_*_highdef_ms (G-buffer as Texture2DMS), not in the sun draw list (found with a one-time draw log, removed).

## v17 (2026-10-23)

- AO Depth Levels (ATN: Rome II's frame time spikes gone with them): twattila/depth_levels.hpp builds the AO's depth at
  1/2 to 1/32 (5 mips of R32G32_UINT, one compute dispatch a level, depth_levels.cs_5_0.hlsl: each texel one depth texel
  of its 2 x 2 in a rotated grid, its bits and coordinate) before the Visibility Bitmask pass and binds them at t41
  (twattila/ao_pass.hpp on the ssao00 draw; its pixel-shader levels pass of v16 / v30 / v15 replaced). A sample 8 x 2^n
  to 16 x 2^n depth texels away reads level n at that depth texel's own position (depth_levels.hlsli, BitmaskSampleLevel
  in bitmask.hlsli; as Scalable Ambient Obscurance). Same look; the far samples stay in the texture cache, so more
  Directions / Quality cost much less.
- Light Bounce levels: the prepared light and geometry with 5 more mips (twattila/light_bounce_levels.ps_5_0.hlsl after
  the prepare: light the mean of 2 x 2, geometry one of them in a rotated grid); the trace's far samples read them
  (BitmaskSampleLevel). Same look, cheaper at Full / Half resolution and large radii.
- AO presets (ATN): Thickness 0.11 in both Recommended presets; a yellow line above them: "Prefer darker shading behind
  trees and objects? Pick a preset, then raise Thickness (e.g. 0.20)."
- Bloom less blocky (ATN): the high passes average the game's high pass of every source pixel a bloom texel covers
  (twattila/bloom_filter.hlsli BloomHighPassAveraged, the game's per pixel as BloomHighPassTap in bloom.hlsli; stock: one
  tap, small bright sources popping in and out as blocks), and the tone mappers read the bloom with a cubic B-spline
  over 4 x 4 texels (SampleBloomSmooth; stock: one bilinear tap, blocks and diamonds around bright sources).

## v16 (2026-10-23)

- "Directions Share Samples" removed (ATN: the AO got lighter with more directions: each one had too few samples to
  find what shades it).
- AO Depth Levels (twattila/ao_pass.hpp, ao_depth_levels; twattila/bitmask_ssao.hlsli): before the AO draw, the game's
  depth at 1/2 to 1/32 of its size (5 levels; each texel one depth texel of its 2 x 2 in a rotated grid, with that
  texel's coordinate), bound at t41. A sample 8 x 2^n to 16 x 2^n depth texels from the pixel reads level n, at that
  depth texel's own position (as Scalable Ambient Obscurance, McGuire et al. 2012). Same samples and look; the far ones
  stay in the texture cache, so more Directions / Quality cost much less (ATN: frame time spikes above 1 direction).
  ao_temporal.hpp is now ao_pass.hpp (Temporal Smoothing in it too).

## v15 (2026-10-23)

- AO frame time spikes (ATN: "mountains" above 1 direction): every direction took all of the Quality's samples, so 4
  directions cost 4x one, most where near surfaces fill the screen (steps up to 8 x 2^Quality there). "Directions Share
  Samples" (ssao_shared_samples, default on; twattila/bitmask_ssao.hlsli): the slices split the samples (at least 2
  per side each), so any number of directions costs about what one does. Off: the old cost, for comparing. The field
  is in Attila's and Thrones' shared.h too (0 there: unchanged until ATN confirms).

## v14 (2026-10-23)

- Ambient Occlusion and Light Bounce tooltips as Attila's (ATN); the Ambient Occlusion choice names the game's own
  method on its own line.
- Recommended (heavier but looks better): 4 ambient occlusion directions (ATN).

## v13 (2026-10-23)

- Settings Mode "HDR & Effects" / "Graphics" (ATN).
- Ambient Occlusion and Light Bounce presets at the top of the AO section (ATN): Recommended (AO Thickness 0.14,
  Quality High, 1 direction; Light Bounce Strength 4, Radius 6.5 m, Quarter, Ultra, 2 directions), Recommended
  (heavier but looks better: AO Thickness 0.11, 2 directions), Reset (both sections at their defaults with the game's
  AO). The graphics presets no longer set them. AO / Light Bounce titles light blue, two empty lines after Graphics.
- AO Directions 1 / 2 / 4 / 8 (2^the setting, default 4) and at most one step per AO pixel of the radius.
- Copyright headers on the lighting / AO files; About credits the Light Bounce (same paper).
- AO Temporal Smoothing (default Off): twattila/ao_temporal.hpp on the AO draw; the bitmask AO is
  twattila/bitmask_ssao.hlsli now (Attila, Thrones, Rome II). Both AO shaders (0x37F7EDEF, 0x1ED22F9C).

## v12 (2026-10-23)

- Settings Mode Image / Graphics (was Simple / Advanced; ATN): Image shows every tone mapping, grading, effect and
  output setting (the old Advanced-only ones too), Graphics only the graphics sections (Graphics, Ambient Occlusion,
  Light Bounce); About in both. IsGraphicsSettings and one loop at the end of ConfigureAddon.
- Light Bounce as Attila v25: prepare pass (mean light + packed geometry), Temporal Smoothing (default On), Resolution
  up to Eighth, Directions up to 16.

## v11 (2026-10-23)

- Ambient Occlusion Directions (2 / 4 / 8 slices around the view vector, default 4 as before; SI.ssao_directions):
  fewer is faster.
- Light Bounce Resolution (Full / Half / Quarter, default Half), Quality (8 / 16 / 32 samples per side, its own now,
  default 8) and Directions (1 / 2 / 4, default 2, as before). twattila/light_bounce.hpp: Install takes a SunDraw
  table (shader, standard or not, G-buffer and camera slots); each sun draw's G-buffer and camera are bound again at
  t42-t45 / b11 (light t40, bounce t41, constants b12), so the trace and apply (light_bounce_trace.hlsli /
  light_bounce_apply.hlsli) are game-neutral and each game's light_bounce.hlsli decodes its own G-buffer. The bounce
  texture is RT / scale, the trace viewport the game's / scale. Installed after renodx::mods::shader::Use (its
  injection on replaced sun shaders runs first).

## v10 (2026-10-23)

- Ambient occlusion faster: twattila/bitmask.hlsli (shared by every Total War bitmask AO and the Light Bounce): acos
  within 0.007 rad (GTAO's approximation; a sector is 0.1 rad), and a slice stops once all 32 sectors are covered.
- Ambient Occlusion Quality (Normal / High / Ultra: 8 / 16 / 32 samples per side of a slice; SI.ssao_quality).
- Light Bounce (Experimental, new section; Strength 0 = off, Radius 3 m): Attila's (twattila/light_bounce.hpp and its
  shaders through light_bounce_*.hlsl wrappers), on this game's directionallight ps30 slm / skinlm draws with the
  camera at b0 and the G-buffer at t0-t3 (LIGHT_BOUNCE_*_SHADERS in addon.cpp). 20 variants with the camera elsewhere
  (older shader models) are left out.

## v9 (2026-10-23)

- "What I would use:" Dead Unit Detail 0.5x and Shadow Map Size 8192 (ATN).
- Ambient Occlusion tooltip: the game's HBAO (4 directions, everything solid: dark halos) vs the Visibility Bitmask
  (GTAO with visibility bitmasks, 4 slices x 16 samples, a thickness per sample) (ATN).
- CPU: the DebugUnits probe removed (hidden ReShade.ini counters in the imposter hook and a per-frame status update);
  the Graphics status line (engine_tweaks.hpp StatusLine) shows only when something was not found or failed.

## v8 (2026-10-23)

- Shadow Map Size: the game's shadowmap_extreme_quality (engine_tweaks.hpp flag tweaks, 1 byte), which gives the
  highest Shadows setting an 8192 shadow map (its code: quality 4 / 5, enough video memory), set at the game's device
  creation. Untested. Rome II: Extreme 4096 -> 8192.

## v7 (2026-10-22)

- Ambient occlusion Radius up to 10x (ATN).
- "What I would use:" keeps Unit Animation at 1x (ATN: no flicker zooming on big units).

## v6 (2026-10-22)

- Graphics (Experimental), Ambient Occlusion and their preset buttons: Advanced only (the round-4 check never hid
  them).
- Ambient occlusion Radius default 1 (ATN; Thickness stays 0.15).
- Video AutoHDR and Video Dithering at the end of Extra (next to the post-processing settings).
- No live counters (no CPU work per frame for them).
- Output: SDR (gamma 2.2, 10-bit) and Auto (scRGB with Windows HDR on, else SDR); default Auto.
- Graphics presets: Reset, MAX, "What I would use:" (ATN: units 2, dead 0.3, animation / variety / footstep 3, model
  1.5, terrain 4, building 8).
- No Big Battle Shadow Fix: Rome II has no animation-page packing like Attila's.

## v5 (2026-10-22)

- Ambient occlusion in its own section after Graphics, "Ambient Occlusion (Experimental, needs in-game SSAO)" (ATN),
  labels Strength / Radius / Thickness; defaults Strength 1, Radius 4x, Thickness 0.15 m (ATN). Advanced: "Ambient
  occlusion passes per frame" (twwarhammer2/ao_trace.hpp: counts the AO shaders' draws / dispatches; 0 = the game
  never ran them).
- Graphics (Experimental) and the AO section: Advanced only; both titles pink.
- PsychoV31 Highlight Hue Shift default 0.05 (ATN; Reset and the presets too).
- Reset: PsychoV31 (no Extended mode here; ATN).
- Dead Unit Detail Distance (Attila's ImposterDistance hook with Rome II's patterns: +0x4978a0, its caller +0x464960 in
  the per-soldier update +0x464430: frame 0x1d0, the alive flag at +0xd8).
- Grass Distance and Campaign Detail removed: ATN saw no effect (Rome II has no campaign tree function like Attila's;
  grass is limited in the grass shader and the engine's scrub nodes, as Attila found).
- Graphics presets MAX (every slider at its maximum) and Reset.
- AO: ATN saw no change between Game's and Visibility Bitmask; the replaced resolves (0x37F7EDEF data.pack,
  0x1ED22F9C data_rome2.pack) are the only AO shaders in the packs. The new pass counter shows whether they run.
- Bloom (as Attila): the high pass's hard cap of the bloom source (Y at 2.1 x the white point (xyY)) is a logarithmic shoulder in HDR
  (bloom.hlsli; bloom00-03: 0xA74B1774 / 0xE0291BA9 / 0xBE392B96 / 0xD1672A46): bright sources no longer all get the same flat halo. SDR unchanged.

## v4 (2026-10-22)

- General: yellow note "Use these in-game settings: Gamma 22 and Brightness 10."
- Presets: both "My settings" in PsychoV31 with Video AutoHDR 0.20; Reset: PsychoV30 (the default), Video AutoHDR off.
  The 1000 nits preset's tooltip said 2500.
- Extra: Video AutoHDR / Video Dithering (video00_0x64CB1923).
- Graphics (Experimental): a yellow note on top; Visibility Bitmask AO (ssao00_0x37F7EDEF, ssao01_0x1ED22F9C: the 25 m
  fading permutation); Attila's unit sliders (Unit Detail: Foot Soldiers / Cavalry / Elephants / Artillery, Unit
  Animation, Unit Variety, Footstep Effects) through Attila's UnitDistances hook (twattila/graphics_hooks.hpp: Rome
  II's own pattern, +0x4497e0, the same 18 distances); Building Detail (battle_building_lod0-3) and Campaign Detail
  (rigid_campaign_tree_lod). Shadow Distance removed (as Attila). Credit in About.
- About: NexusMods button next to ATN's Ko-fi; every section title green, Graphics (Experimental) pink
  (settings.hpp default_section_tint / section_tints).
- Check: in-game SSAO on, a battle: Ambient Occlusion Game's vs Visibility Bitmask (no dark halos around soldiers);
  a video with Video AutoHDR 0 / 0.2.

## v3 (2026-10-20)

- PsychoV31: Highlight Hue Shift 0 by default (ATN); a note above Highlight Saturation / Hue Shift / Saturation
  Shift ("Fire too pink, too orange or too pale? Change the settings below.", as Tales of Arise), Highlight
  Saturation moved next to them.
- Graphics (Experimental), before Output (renamed from Graphics). Shared `twrome2/engine_tweaks.hpp`: engine tweaks
  by name, code constants by byte pattern (written with VirtualProtect), sliders with their own maximum; Rome II /
  Attila also hook the LOD pick.
- Model Detail Distance (up to 8x, live): v2 scaled the LOD distances / per-quality factors, which the game copies
  into each model when it loads (ATN: no change). Now the LOD pick is hooked (`Entry* __thiscall PickLod(model,
  distance squared, next)`, the same code in both games: Rome II +0x14f0710, Attila +0x183d570): the camera's
  distance squared / slider squared, every frame, every model. The fade-out at the last LOD (draw distance) stays.
  (2026-11-18: no hook any more, a code jump written only while the slider is above 1x, live; see the first entry of this file.)
- Grass Distance (up to 8x, next battle load): v2 scaled only `scrub_lod_distance_default`, the grass node's cell
  distance; the node's constructor also stores a second distance, a constant 200 m (Rome II node +0x80 at
  +0x1492663, Attila node +0x84 at +0x17cb350), now scaled too (code constant).
- Terrain Detail Distance (up to 4x): `terrain_far_shader_distance` (1500 m: the cheaper far terrain shader).
- Shadow Distance (up to 4x): `shadowmap_split_scale` (1: every shadow cascade's width; Attila +0x1784e52, read
  every frame).

Verify: Advanced "Engine values found: 4 of 4; model detail hooked"; Model Detail Distance changes units' detail
live; Grass Distance after loading a battle.

## v2 (2026-10-20)

- Graphics section (1x = the game's, up to 4x; models and grass set up after the change: next battle or
  campaign load):
  - Model Detail Distance: `lod_multiplier_for_low` ... `_extreme` (0.25 / 0.25 / 0.35 / 0.5 / 2 / 3): the model
    setup (+0x14b9770) multiplies every LOD distance by the one for the unit detail setting.
  - Grass Distance: `scrub_lod_distance_default` (200 m), copied into each grass node when it is built
    (+0x1492653).
- Shared code: `twrome2/engine_tweaks.hpp` (Rome II, Attila, Pharaoh): the engine's named tweaks are found by
  name at the first frame (x86 empire.retail.dll: `push name; mov ecx, object; call constructor`, the value at
  object + 0x48; x64 Pharaoh.exe: `lea object; lea rdx, [name]; call constructor; movss [object + 0x60]`) and
  scaled every frame; a value the game sets again (its graphics settings) becomes the new base. Advanced shows
  "Engine values found: n of n".

Verify: Advanced shows "Engine values found: 7 of 7"; set a slider, load a battle: units / buildings keep their
detailed models farther away, grass reaches farther.

## v1 (2026-10-20)

- Rendering Mode: SDR / HDR (PsychoV30, default) / HDR (PsychoV31). PsychoV31 (Musa's custom test31, as in Shogun 2
  and Tales of Arise): Exposure, Highlights, Shadows, Contrast, Highlight / Shadow Contrast, Flare, Saturation,
  Dechroma, Highlight Saturation, Highlight Roll-off, Gamut Compression + Mode, Highlight Hue / Saturation Shift
  (toward the SDR image's per-channel clip). Anchored at mid gray; the colour matrix runs before it as for V30.
- Shared code: `hdr_to_screen.hlsli` (HdrToScreenOutput / SdrToScreenOutput: every hdr_to_screen permutation),
  `tone_mapper.hlsli` (ToneMapperHdr: the tone mapper's HDR path, t00 / t09 / t10).
- Shader packs (tools: `C:\Users\arshi\.claude\projects\D--Dev-renodx\tools\tw`, dump in
  `bin\cmd_Decompiler-1.3.16\dump_shader_twrome2_pack`, names.tsv = every fxc in data / data_rome2 by name). New
  permutations the game loads (data_rome2.pack): t09 / t10 the constant tone mappers (fixed exposure), t11-t14
  hdr_to_screen ps30_main_low (low post-processing quality), dof03 (circle of confusion without distortion), dof04 /
  dof05 (pixel shader DOF blurs: no SDR clip in HDR), vignette00 (the lens flare's vignette: Vignette slider), and the
  VFX effects' sm_3_0 / sm_4_1 permutations (28 files, `*v1_` / `*v2_`: the VFX sliders at every shadow setting).
- Sliders work in both HDR modes (`HDR >= 1`).
- About: credits, ATN's Ko-fi.

Verify: SDR / V30 / V31 in a battle and on the campaign map; low post-processing quality (t11-t14); DOF with
distortion off (dof03); VFX sliders with low shadows.


### F1 helper lifetime repair (2026-11-09, GPT-6 Astra)

AddonUninit now shuts down the shared helper bridge after unregistering its users. The watcher exits before module unload; child process and IPC ownership are released. Shutdown drains outstanding GPU fence generations, with ordered CPU fence recovery only after confirmed helper exit. Failed launches clean up partial ownership and existing IPC sessions are not overwritten.

Offline checks: x86/x64 production-header tests cover process/thread cleanup, failure injection, 20 reloads with stable handle counts, and three interleaved D3D11/D3D12 WARP fence generations under normal completion and forced shutdown. No game was launched. Manually check helper-enabled unload/reload and device recreation, then repeat the reported battle. The original battle freeze is not proven fixed; unexpected mid-run helper failures remain audit F7.
