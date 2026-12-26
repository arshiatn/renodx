# RenoDX — R.U.S.E.

R.U.S.E. renders with D3D9 (64-bit). RenoDX keeps the game's packed 10-bit scene targets, draws the game's frame into an
FP16 clone of its 8-bit back buffer and presents it through a DX11 HDR swap chain (the device proxy). Turn the in-game
HDR setting on: that path renders the 10-bit scene with bloom that the final post (`0x232EB5DF` and its permutations)
tone maps. The game has no tone mapper of its own; its 8-bit back buffer clips at 1.

## Next release: notes draft

- Changed: at the first start RenoDX turns off ReShade's own add-on **Effect Runtime Sync**, once, from the next game start on:
  RenoDX does not use it. Turned on again on ReShade's Add-ons page, it stays on. Generic Depth is left as it is. (Not run in game.)

## Rendering modes

| Mode | Behaviour |
|---|---|
| SDR | The game's own picture (its map response, clipped highlights), scaled by Paper White. |
| PsychoV31 - Native Tone | PsychoV31 after the map's gamma / brightness response. |
| PsychoV31 - Full Replacement | PsychoV31 in place of that response (the earlier builds' last V31 mode). |
| PsychoV35 | Recommended (its preset button). Musa's PsychoV35 (`twattila/psycho_test35.hlsli`) with its own sliders (`v35_*`, `twattila/psycho35_settings.hpp`) and Hue Clip Emulation (default 100), in place of the game's clip at 1, after the map's Brightness / Gamma response (test/tw_psychov35 part 6: slope at grey = the map's Gamma, the 15 pre-inverted markers at their authored colour). |
| Extended | The SDR picture up to Paper White, each channel above it rolled off to Peak (Ryse fix32's Neutwo shoulder). The default for new players; Reset selects it. |

The `rendering_mode` key: 0 SDR, 1 Native Tone, 2 Full Replacement, 3 PsychoV35, 4 Extended. Output: HDR10, scRGB, SDR or
Auto (default: HDR10 with Windows HDR on, else SDR; `twattila/output_encoding.hpp`). SDR output keeps the game's picture
(Peak, Paper White and UI at the back buffer's 203-nit white). A first start without Windows HDR takes the SDR preset;
Output Auto switches to Reset's look (Extended) and back as Windows HDR changes.

Presets: Reset (Extended), SDR (Rendering Mode SDR and Output SDR), Recommended (PsychoV35, Motion Blur off, Video
AutoHDR 0.2). They write the look rows only, never Peak, Paper White or UI.

If the DirectX 11 output stops for good (its device lost), one log line says so and the game goes on in its own SDR look
until a restart.

## Settings pages

Settings Mode: Simple, Advanced, Graphics 1 of 2, Graphics 2 of 2 (About on every page).

- **Graphics 1 of 2** (Attila's sections; the features Experimental, off, for the next start): Ray Tracing (RT/PT and No RT/PT, the
  red full-download line without the helper, Readable Scene Depth and Scene Replay for tests), Anti-Aliasing and
  Upscaling, Shadows, Ambient Occlusion, Global Illumination, Reflections and Water.
- **Graphics 2 of 2**: Shadow Map Size, Sprite Resolution and Detail Distance write the game's own `Option.ini`
  ([advanced_video]: ShadowRTSize, ImposteurTextureSize, LevelBuild_*) above its menu, at each start (the game reads the
  file before its device and writes it only when its options menu applies); Game's gives the game's value back (kept in
  ReShade.ini [RUSE Option.ini]). Before removing the add-on: these rows, Upscaling Mode and Anti-Aliasing at Game's once,
  or the game keeps our values.
- **Output** (Advanced): Output, Wait for Each Frame Copy (the proxy's two GPU idle waits, on as shipped), Frame Trace
  and Trace One Frame (`renodx_trace_now` next to the exe works too).

## The D3D9 bridge (`bridge.hpp`)

Anti-Aliasing (Experimental): DLSS, FSR or XeSS through the TW helper (`renodx-tw-dlaa64.exe`, the
full download) on the DX11 proxy's device. The game's D3D9Ex device makes the shared textures and the proxy opens them.
Each frame, before the bloom's first pass reads the resolved main target: a D3D9 pass writes the scene as light, the
INTZ depth (Readable Scene Depth: the scene's single-sample D24 surfaces made INTZ) and the camera's motion
(the camera pass `0x88292FC6`'s matrices, the rows the scene was drawn with in their place where they are the same
camera); the helper runs; a second pass writes the result back in the game's
encoding. The scene draws get a Halton jitter in their camera registers: c0-c3, c4-c7 (5
vertex shaders) or c192-c195 (the 48 skinned ones, after their bones: tanks, soldiers, planes), `replay_shaders.h`'s
`clip`, each proved in the shader's own bytecode (`ru_vs_transpile.py`).
Object Motion Vectors (On): each unit that moved since the last frame is drawn once more over the camera's motion, its place now
and its place then in one vertex shader (`bridge_replay.hpp` DrawObjectMotion); units shown as sprite cards keep the camera's.
Trace One Frame writes one line about it (`Object motion:`). GPU Sync waits on shared fences instead
of the CPU, at the anti-aliasing and at the trace point's two hand-overs (bridge.hpp HandToProxy / HandToHost). The GPU's vendor comes from the proxy's device: off NVIDIA's GPUs the row lists Game's / FSR / XeSS, and a
saved DLSS runs (and is saved) as XeSS on Intel's, else FSR (one log line).

The game's shader quality at its lowest step draws no shadow maps, no ground pre-pass and no camera pass, into an 8-bit
scene target: no anti-aliasing, rays or ground rows then (a red line says so), and HDR may band. A change of resolution,
window mode, V-Sync, water or shader quality, HDR or 64-bit shadows in its menu ends its D3D9 device and makes a new one
(it never calls Reset); everything here starts again with it.

The game may draw its scene smaller than the screen: its menu's Render size reduction (`Option.ini` MainRTDivider: 1,
1.414, 1.73, 2) or Upscaling Mode (Option.ini too, for the next start: DLAA 100 %, Ultra Quality 77 %, Quality 66.7 %,
Balanced 58 %, Performance 50 %, whole pixels in the screen's shape; Game's gives the menu's value back). The size comes
from the camera pass's viewport, never from a surface: the game's pool gives a scene of 1920 x 1080 a depth of any larger
size. The upscaler gets that part and makes the screen's size; the ground passes, the rays and frame generation's inputs
run at the scene's. The final post then runs once more, on the upscaled picture and straight into the back buffer, and the
game's own stretched copy is left out (it would clip the highlights): without that copy in a frame the game's picture
stays, one log line. The jitter's pattern gets longer (8 positions at 100 %, 32 at 50 %) and the textures sharper, by the
sizes' ratio. A size changed in a session makes the passes' textures again (one line, `Render size WxH -> WxH`).

DLSS Preset (live): K, M, L (default) or NVIDIA's own choice for the mode. The upscaler gets the scene as linear light, since
it runs before the game's tone mapper (`twattila/upscaler_feed.hpp`, SCENE_LINEAR). Its history starts again on a camera cut
(`twattila/camera_cut.hpp`) and after menus and loading, so no smear of the old view. The scene's textures are one level
sharper under DLSS and FSR, over the bias the game sets by material (0 or -0.5; NVIDIA's guide 3.5), and as the game's with
XeSS, each at 100 %.

The row sets the game's own MSAA to 1x (`Option.ini` MainRTAA 1: RUSE.exe pairs 1, 2, 4, 8, 8.5, 16, 16.5 with "1x"
... "16x MSAA"; ATN's 8.5 is "8x MSAA"), when it changes and at each start, for the game's next start; Game's gives the
game's value back. A start whose main depth is still multisampled leaves the scene draws alone (no jitter, no rays: the
pre-pass would be the only readable depth): one log line and a red line in the section say to restart.

Frame Generation (2x-6x, Dynamic), NVIDIA Reflex, Frame Rate Limit, HUD Recomposition and the FG preset use
`twattila/frame_generation.hpp` and `reflex.hpp`: the HUD-less image is the final post's target copied before the
first UI draw; Reflex runs on the proxy's presents and the D3D9Ex queue is one frame deep. Reflex shows on NVIDIA's GPUs;
Frame Rate Limit on NVIDIA's or under XeSS frame generation (Xe Low Latency).

## Ray tracing and the screen-space rows (`ray_tracing.hpp`, `bridge_replay.hpp`)

The rays trace the scene a D3D9 draw replay captures on the proxy's D3D11 device (`rt_core.hpp`'s clip-space host): the
275 census vertex shaders transpiled to vs_5_0 with stream output (`shaders/replay`, each proved against the game's
vs_3_0 on an SM3 vertex interpreter), static draws placed once. The helper works in metres: the camera and the ranges go
to it at 0.01 a world unit (a centimetre: the map's terrain box is 26 km square); in centimetres near 2e6 its scene data
dropped every triangle as garbage (past 200 km) and nothing cast a shadow. Its camera is the depth's as drawn: the scene
draws' jitter and D3D9's pixel centres (half a pixel left of and above D3D11's; without them every ray started under
the ground at 256 x 144, at 4K about a quarter of the rays' surface offset). Ours replaces the game's, one method an effect:

| Row | What it does |
|---|---|
| Ray-Traced Ground Shadows | The traced sun visibility with the game's shadow-map term in the ground mask, the darker of the two (the pre-pass `0x8588D239` writes only that term into the red of the mask the 204 terrain shaders read by screen position). A frame without a trace keeps the game's. Leaves, fences and nets are cut out as in the picture (its alpha test and pixel shader); solid where a mesh repeats tiles of more than one cell of its sheet. Their masks take about 200 MB of video memory (calculated): the alpha of each texture at its full size with mips, once in the game's process and once in the helper's; 2 x 93 MB for the 25 masks of the recorded frame, 16 of them 2048 x 2048 at 5.6 MB each. Both count in the helper's texture budget: the game's as its process's video memory, the helper's as opacity sources, paid before any other texture (at most 512 MB on a card of 6 GB, less when the card is full: the largest masks then lose their finest mip). Trace One Frame logs the masks' MB. |
| Ray-Traced Object Shadows | 642 object pixel shaders, patched in their bytecode (`ru_scene_patches.py`): after their shadow-map factor's off-map select, `mad rD, rT.w, rD, rT.x` with s15 the visibility (alpha 0: the rays in place of the factor, where they found the sun blocked; alpha 1, x 0 when untraced: the game's; alpha the visibility, x 0: the two multiplied). Moving units are a frame late (last frame's main depth reprojected). |
| Screen-Space Ground Shadows | Bend Studio's march with the game's shadow maps (the darker of the two in the ground mask). Off under the ground rays. Its IgnoreEdgePixels on (Bend's advice for large flat surfaces): far ground's row-to-row depth steps pass its edge threshold, and such a row's sample shadowed the pixel beside it (single dark pixels on lit ground). |
| Screen-space rows' depth | Bend, GT-VBAO and GT-VBGI march over O1's start depth: last frame's main depth (kept at the bloom) reprojected over the ground pre-pass's. The pre-pass draws the terrain alone; on its depth they found only its relief, which the shadow maps already shade (run_rn3: no visible change for +1.1 / +2.5 / +2.6 ms GPU). Without the anti-aliasing's bridge (GT-VBAO alone) there is no main depth: the terrain's. |
| Ray-Traced Ground Ambient Occlusion / Screen-Space Ground Ambient Occlusion | The rays' AO, else GT-VBAO, into the 204 terrain shaders' ambient (s14; in the two that divide a pre-lit texture's light out, `0x4B1D1523` / `0xAFFF53E4`, the second ambient read alone). Both skipped once Path-Traced Light Bounce replaces the ambient. |
| Ray-Traced AO Range (live) | How far the ambient occlusion's rays look: 50 m, NVIDIA's (2 m before the row). |
| Exact Depth Samples (live, Experimental, off; GT-VBGI always) | GT-VBAO's and GT-VBGI's ground samples take the depth at their own place between pixels where the four around it lie on one plane (options.y; twattila/bitmask.hlsli BitmaskPlaneDepth): open ground seen at a low angle no longer shades itself. `tw_gtvbao_flat -ExactDepth 1`: flat ground at 13.6 degrees 0.9638 -> 1.0000 (lowest 0.80 -> 0.99), the plateau's side still darker (0.8431); `tw_gtvbao_exact`: off the build before's bits, CONTROL on 9687 values. |
| Ground Light Bounce | Screen-Space: GT-VBGI on the ground. Ray-Traced / Path-Traced: the helper's Light Bounce through guides the patched terrain and object shaders write (oC1 albedo, oC2 normal), into the same s14 texel (one path a pixel, NVIDIA's number). The shaders add the light, times their albedo, to their lit colour as light, before the haze (`ru_scene_patches.py` `patch_ground_light`: NVIDIA's composite, KickstartRT; the game itself lights in gamma 2.2). Path-Traced brings the sky in place of the game's flat ambient on the ground and the objects (Lean and Near ReSTIR Reuse on, Balanced ReSTIR Light at Ray Traced); under the open sky that is darker than the game (sunlit ground 0.63 to 0.70 of it, shade 0.44 to 0.47, the recorded battle's light), whose gamma sum makes its ambient count for more. The ambient is light there in every frame, also before the paths' 150th and where no path answered (`ground_texel.hlsli`). The sprites (far trees and units: cards of an atlas the game draws anew each frame, lit in its vertex shaders) take the light too: the atlas's second layer also writes albedo and world normal, the card adds the light times its albedo before the haze and writes the guides (NVIDIA's forest demo lights its imposters where they are seen). The game's own sun and back lights on them stay as drawn; bright crowns and snow in full sun, which the 8-bit atlas has already cut off at 1, get up to 30 % darker than right. With the game's own anti-aliasing on (its atlas has the main pass's samples; the rays are off then) they stay the game's. Video memory for them: 106 MiB, with Sprite Resolution 4096 about 300 MiB, 8192 about 1.2 GiB. The water keeps the game's. |
| Keep the Game's Flat Light (live, Experimental, off) | With Path-Traced: the game's ambient leaves the finished colour as light instead of the shading (`ground_texel.hlsli`; Debevec 1998, section 6: shown + new - old), so ground whose paths bring the game's own ambient looks as the game's; shade no sky reaches keeps more light. Off: NVIDIA's form. The ground's ambient occlusion dims the ambient as light with it, not as gamma values: half the sky hidden darkens sunlit ground by about 1 % instead of 18 %, shade by 12 % instead of 49 % (the recorded battle's light). Ambient occlusion without the bounce takes it at the start (the 204 ground light shaders, one RGBA16F texture more). Ground Debug View's Ambient Occlusion shows white with it under Path-Traced or GT-VBGI. |
| Water Reflections | Screen-Space: a march over the start depth, its hits in last frame's scene; Ray-Traced: the helper's reflections; the 120 water shaders blend it over their cube by its share (s13). |
| Rays Replace Shadow Maps (live, Experimental, off) | On: the rays in place of the game's shadow maps, on the ground and on objects, and the sun shadow map's draws skipped but the forests' sprites (cards turned to the sun: no shape for the rays, which leave them out), so the rays' visibility x the map's term (`SkipsShadowMapDraw`: its 2048 x 2048 target learned from the first draw of its 8 "shadow map render" pixel shaders; 1,512 / 1,536 draws and 5.6 M indices a frame in the B0 trace) while last frame's rays were shown, this frame's trace will be (the replay's recording whole) and the eye is under Rays Off Above. The readers' census found no other pass reading the map (the pre-pass mask and the 642 patched object and water shaders; `0x1AD365A4`, the mask without motion vectors, never seen drawn). The game's clear and resolves stay. Its fallback frames (a failed trace, Rays Off Above) sample it as at any size: the census's 644 readers map light-space UVs to it with one bilinear tap (`uv = clip x (0.5, -0.5) + (0.5, 0.5029297)`), no texel-size constant for it, one shipped shader set for every ShadowRTSize (tw_ruse_bridge 6d: the pre-pass mask's shader on a 1024 map against a 2048 one). Off: the rays keep the maps until a run proves they hold the maps' casters (ours replaces the game's where proven). |
| Rays Off Above (live) | The map table: over this eye height (metres) no trace, the game's shadows (and their maps); 0 m: any height. ReShade.log gets the eye's height when the row changes and when the rays go off or come back (`[R.U.S.E.] Rays Off Above`, 16 lines a start at most). |
| Ray Tracing Denoiser (live, NRD) | NRD: NVIDIA's denoisers for the rays' shadows, ambient occlusion, light bounce and reflections, its default without Ray Reconstruction (by the camera's motion alone: the game's motion comes after the trace). Built-in: the helper's own filters, soft sun shadows by NVIDIA's. |
| Units Ray Tracing Range (live) | Moving units (the replay's compact draws) farther than this out of the scene; 0 m: all. |
| Time Each Pass (One Frame) | The next frame's D3D9 timestamps at its bounds (start, camera pass, trace point and its end, bloom, after the anti-aliasing, final post, present) into ReShade.log. The add-on's CPU waits for the D3D11 queue and the helper show as D3D9 time between the trace point and its end. With rt_core's Record Ray Tracing Profile (`RENODX_TW_PROFILE`) the CPU's steps (replay, ground passes: D3D9 wait, capture, trace request, D3D11 and helper wait; anti-aliasing) log one line at its end. |
| Ground Debug View (live) | Over the scene at the bloom: the ground mask's red (the game's term with ours), our sun visibility (rays or Bend), the ground's occlusion (rays or GT-VBAO); black shadowed, magenta where that frame made none; the occlusion all black under Path-Traced Light Bounce. |

Not covered: 2 shaders whose shadow select writes an output (the ground mask's pre-passes `0x8588D239` / `0x1AD365A4`:
the mask is covered by its target, whichever draws it), the far ground beyond about 19 km (`0x6487B739`), 2 terrain shaders without
uniAmbientColor (`0xE697765A` / `0xF17D27A4`; they keep the game's shading), the sprites in the rays (R-2584: no
ray meets a card, so a shaded crown stays up to 2 times too bright where half its sky is hidden), the clouds, 48 terrain shaders of a view without haze and shadow maps
(its sprites are `0xC70B1ECC`, its far ground `0xA7C5221E` / `0x7415EAB2`): no rays there, the game's light. The game's shadow-map pass still draws
(its readers: water, sprites, the shaders above).

The log says what runs: `[R.U.S.E.] Anti-aliasing: DLAA ready at WxH`, `... applied`, `[R.U.S.E.] Ray tracing:
tracing (...)` or `... not tracing (why)`, `[R.U.S.E.] Patched game shaders installed: ...`, `[R.U.S.E.] Frame
generation: ...`; each at start or at a change, never a line a frame.

The trace point: after the ground mask's copy, at the main pass's clear of the pre-pass's depth (the game's AA off: both
passes draw into it), else at the main pass's first draw. A frame without rays (the helper didn't trace, or no trace
point: menus, the map table) asks again 60 frames on; the replay records only a try's frame and the one before, and a
try whose last frame wasn't recorded whole shows the game's shadows that frame. Scene draws: a frame-sized target and
viewport (not the sprite atlas or the bloom, which draw into the pre-pass's target); the replay leaves out vertex
shaders without a camera (the camera pass's quad) and see-through draws (blended, no depth test or write, no colour: water, forest
sprites, smoke, the sky dome, map lines and text), whose shadows the game's shadow maps keep (Rays Replace
Shadow Maps on: the forests' only).

Balanced ReSTIR Light is Ray Traced (built only, not run in game; no row here): path tracing's ReSTIR GI uses RTXDI's ray
traced bias correction, as RTX Remix at its High and Ultra quality: bounce light right beside objects is no longer a little
dark. A little heavier than Basic.

## Postprocess, effects, video and UI

All seven final post permutations use `shaders/postprocess.hlsli` with the game's register bindings, blur kernels,
bloom and packed scene-range restoration:

| Native sampling | Bloom | No bloom |
|---|---|---|
| 17 taps, weighted | `0x232EB5DF` | `0x44550114` |
| 13 taps, uniform | `0xC3EBA3CA` | `0x2D5EFDE2` |
| 9 taps, uniform | `0xFB692F37` | `0x7E93D12F` |
| Single tap | — | `0x0106B253` |

Advanced → Extra: Bloom and Vignette (HDR modes), Motion Blur (0 = the centre sample only; the multi-tap posts) and
Depth of Field (the two DOF filters `0x6F08A739` / `0xDC8B14DB` softened or bypassed; `0x971790DF` / `0x7E5A7D9B`, the map table's lines
and their shadow, stay the game's), Video AutoHDR (default 0) and Video Dithering on every video and loading-screen draw.

UI and video: 28 replacements (ScaleForm, interface, text effects, the cutscene videos `0x1D8E1FA8` / `0x66D7BE52`, the
loading screens) keep the game's math and scale only their final back-buffer draw (UI by the UI row, video by Paper
White). The native DX9 ReShade GUI is blocked after a successful proxy present (`R.U.S.E.: native DX9 GUI draw filter
installed.`); the proxy's overlay stays.

Gamma 2.2 is the mod's working decode / encode. The final response is `Brightness * rgb * luma^(Gamma - 1)` (the map's
c5.x / c6.x, per-map TPostProcess values: `tools/nontw/ruse/map_postprocess.tsv`).

The injection: `ShaderInjectData`, 44 floats in DX9 c200-c210 (the game's shaders read c0-c199; c210 holds the rays'
texel size for the patched shaders); the proxy reads it at b13.

## Build and verification

```powershell
cmake --preset clang-x64
cmake --build build --config Release --target renodx-ruse.addon64
```

Offline checks (tools/nontw/ruse/scripts, outside the repo):

- `ru_post_vanilla.ps1`: the seven final posts in SDR at Paper White 203 = the game's bytecode on the SM3 interpreter;
  controls Paper White 250 and PsychoV35 must differ.
- `ru_c1_verify.ps1`: the UI / video / cutscene / DOF replacements' native functions = the game's, and their whole main
  at neutral injection = the game's exactly; a control each (UI scale, video scale, Depth of Field, a wrong copy) must differ.
- `ru_scene_patches.py`: every patched scene shader = the game's at its neutral texel, different at an active one; the
  shadow patches free of the shadow map at alpha 0. `ru_d3d9_validate.py`: the D3D9 runtime accepts each (NULLREF
  device, with a refused control).
- `test/tw_psychov35` part 6 (GPU): grey, slope, markers and Extended's ramp for the three grades.
- `test/tw_ruse_bridge/run.ps1 -V35` (GPU): the V35 fit; PsychoV35 at Musa's own sliders is the game's SDR below white
  (grey and colour 0.0 % off at the median map's grade), so the add-on keeps them.
- `test/tw_ruse_bridge` (GPU): H1 INTZ, shared textures, the 10-bit round trip and jitter; H2 the helper's DLAA / FSR /
  XeSS and frame generation on synthetic frames, the rays end to end at the game's coordinates (case 12); 6b O1's
  reprojection and the screen-space rows over it; H3 the replay against the census VS. `-Scale`: the scene below the
  screen's size (which passes are the scene's, depth, motion, jitter, the upscaler's result, the final picture, the
  texture bias, a size changed in a session); `-RenderWidth 2048` runs H1 / H2 so; `-Options`: Option.ini's lines.

In game: in-game AA becomes 1x after the first start with Anti-Aliasing on (check the log's `Option.ini MainRTAA 8.5 ->
1`), the next start logs `Anti-aliasing: DLAA ready` and `... applied`; with any ground row `Ground passes ready at
WxH: ...`; with the rays, `Ray tracing: tracing (...)`.
With Render size reduction at 50 % in the game's menu (4K), in a battle: `Render size 3840x2160 -> 1920x1080`,
`Anti-aliasing: DLSS ready at 1920x1080`, the HUD sharp and the sun not clipped at the screen's white. The same with Upscaling
Mode at Performance after one restart (`Option.ini MainRTDivider 1 -> 1.99974`).
Compare each row off / on in one battle (F1 takes the HDR runtime's screenshot).
UI copy shaders `0x412D2D43` / `0x9C69F169` (none drawn in the U1 trace): a frame trace where they draw shows them on
UI into the back buffer only, never a scene copy (the UI row scales them).
