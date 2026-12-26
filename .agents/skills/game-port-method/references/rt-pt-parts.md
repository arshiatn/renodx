# Ray tracing and path tracing, part by part

What the reference add-on's rays are made of, which NVIDIA form each part follows, and what each part needs from a game. A port reads this with the game's shader map open: every "needs" cell is a family of the map. Code is in `src/games/twattila/`, the helper's in its `dlaa_helper/`. The Total War details and the mistakes behind these rows are in `tw-port-checklist`'s `rt-scene.md` and `ao-gi.md`.

## Hybrid or unified

Both are NVIDIA's; always say which one a design, a row or a measurement is about.

| | Hybrid | Unified |
|---|---|---|
| What it is | Each effect has its own rays and estimator: sun, torches, AO, bounce light, reflections. The game's shading adds them up | One path a pixel from the first surface carries direct, bounced and reflected light |
| Reuse | ReSTIR DI for the lights, ReSTIR GI for the bounce | ReSTIR PT for the whole path, ReSTIR DI for the lights at the first surface |
| How to tell in our code | `rt_di_*`, `rt_gi_*`, `rt_reuse*`, one row per effect | `rt_pt_*`, the row Path-Traced (ReSTIR PT) (`PathTracedUnified`), Attila 64 only today, with Path Tracing Quality (NVIDIA's three presets), its own Bounces (1 to 3) and Range. It needs Ray Reconstruction; without it ReSTIR GI runs and a status line says so |
| What the game needs | The input each effect replaces (the sun's shadow, the AO slot, the ambient) | The same, plus every surface's full material at the first hit, and an answer for forward and blended layers |

A game gets the hybrid first: each part is useful alone and is proven alone. Lower-quality rows stay for weaker cards in both.

## The parts

| Part | NVIDIA's form | Needs from the game | Ours |
|---|---|---|---|
| Ray scene | RTX Remix's order for a game's draw stream; Mega Geometry clusters for skinned meshes; opacity micromaps for cut-outs (OMM SDK, default subdivision) | Every caster family, main and shadow pass; each cut-out shader's mask slot and cut; skinning, instance rows, wind; what is culled off screen | `rt_scene.hpp`, `rt_core.hpp`, `rt_d3d12.hpp` |
| Sun and sky shadow | One visibility on the whole of the sun's light, forward surfaces too (RTXPT `PathTracerNEE.hlsli`, Remix `integrator_direct.slangh`) | Every sun draw and every forward reader of the sun map, in every shadow build; the sun's colour at the scale the shader uses it | `screen_space_shadows.hpp`, `forward_shadows.hpp` |
| Torches and other local lights | ReSTIR DI (RTXDI), light picking by NEE-AT (RTXPT) | Each light shader's falloff, its diffuse scale, a key that says which light it was last frame; without one, its place, as RTX Remix does | `rt_di_*`, `rt_neeat*`, `rt_light_list.hpp` |
| Fires as lights | Emissive triangles in the light list (RTXPT `LightsBaker`); a torch that stood there keeps its own light | The burning meshes and their fire texture; the game's own point light for the same fire, so that one of the two counts | `rt_fire_*` |
| Bounce light | ReSTIR GI in RTXDI's form. Basic bias correction is its default and is dark right beside objects; the ray-traced one keeps that light | The place where the game's diffuse ambient enters; last frame's light without view-dependent terms | `rt_gi_*`, `rt_path*` |
| Path reuse (unified) | ReSTIR PT (RTXDI 3.2), Medium preset | A full material at the first hit | `rt_pt_*` |
| Light cache | SHaRC. It is written by its own sparse paths and read by longer rays only, never by a ray shorter than its cell | World positions at a known scale (metres per unit) | `rt_sharc*` |
| Materials at ray hits | A full material a hit, as in RTXPT and Remix: colour, normal, roughness, F0, emission | Per G-buffer writer: each output, where it comes from, its encoding | `rt_material_writers.hpp`, `rt_material_inputs.hpp` |
| Ground at ray hits | The game's own terrain shader drawn into levels around the camera | The terrain's height, blend and virtual-texture inputs | `rt_terrain_bake.hpp` |
| Last frame's place of every vertex | Dense motion for every moving thing (DLSS Programming Guide, motion vector section); camera motion from depth stays for still ones | For each vertex shader: bones, wind, time, per-instance rows, and a key for the same instance last frame | `soldier_past.hlsli`, `motion_past.hlsli` |
| Reflections | Rays replace the game's reflection and its own blur; where a traced reflection is in the pixel, the game's blur and fade leave it alone | The reflection pass, its blur chain, water's own wave normals | `rt_reflect_filter`, `water_reflections.hpp` |
| Denoiser | Ray Reconstruction; else see below | The guides (next section) | `rr_d3d12.hpp`, `nrd_d3d12.hpp` |

**Order**: ray scene, sun, AO, denoiser inputs, bounce, lights, reflections, then hit materials, light cache and unified. A part that is wired later keeps its row hidden until then.

## Rules that hold in every game

- **A hit is lit by what doesn't depend on the view**: base colour, the game's sun at its own scale, N.L, a traced shadow, the paths' own occluded sky. Never the tone-mapped picture or a screen pixel's highlights. A light term goes into the seen and the unseen route together or into neither.
- **AO darkens ambient light only**, never the sun's or a torch's direct light (NVIDIA's form; the maintainer, 2026-12-21).
- **A leaf, a sheet or a sail is one material**: the same front and back share for light samples and for the rays, or it is lit twice (1.33 to 1.54 times too bright, calculated). A torch behind it lights it, as in RTXPT and RTX Remix (path_leaf_1225).
- **Reuse counts from where the ray starts**, not from the surface point: a start 7 mm off the surface made the shine 0.55 % dark at roughness 0.05 (measured in a test room; the cause calculated, one reader; path_leaf_1225, bfe30c074).
- **A feature that is off isn't in the kernel**: NEE-AT behind a run-time bit cost the hybrid about 0.5 ms in scenes that never used it. Two builds, as RTXPT's `PT_NEE_ENABLED`. What stays alive over every ray loop costs too: the cut-out masks' five places that sample, one for each address mode, took 1.5 ms (unified, night), gone with one place and a sampler heap; one more read at each candidate that waits for another one, with a branch before it, took 0.2 ms (hybrid, torches). RTXPT's record holds the texture's own number.
- **The light cache can fill**: cells live 1,800 frames unseen, and in a night battle 98.9 % of the places were taken and 94 % of new cells refused, 84 % of the picture's pixels without one. The cells asked longest ago go first; "asked" counts the rays that read it too, not only the picture [7f5c69b05].
- **The first picture with rays** comes when the new scene's meshes and masks are ready together; before that the game's own shadows stay (first_ray_pictures_1225).
- **Rays meet cut-outs**: bounce and reflection rays test leaves too, not only the sun's. Ours once passed through them for weeks: trees and the ground below came out too bright, and crowns were missing in reflections. Grass blocks torch light too, by default (the maintainer, 2026-12-21).
- **A skinned mesh the game rewrites within a frame** is read before the rewrite. Find last frame's instance by the engine's own number where there is one. By place, a match counts only when it is clearly nearer than the next one; otherwise the instance has no past that frame. A wrong neighbour is worse than none.
- **Placing by rows**: a rigid mesh is placed once only when its position is rows x vertex. Upright trees, blends of two row sets and wind need their own form, and swaying blends divide by w too.
- **Left out for lack of room**: a soldier becomes a small simple mesh, a triangle dropped in an update becomes a point (a DXR update may not switch a triangle off), and one log line says how many. Never silently missing.
- **Reuse keeps history or says why**: freshly uncovered places need spatial neighbours (ReSTIR PT: four; the maintainer, 2026-12-22). A short history without last frame's scene is noisy, a long one leaves dark trails behind moving shadows; Remix's form (last frame's scene kept, a short history) has neither.
- **A firefly filter costs light**: use NVIDIA's strength per DLSS mode and measure what it removes. In path reuse the default is RTX Remix's gentle filter with a test ray for a neighbour's sample; taking the pixel's own fresh path instead is the test arm (the maintainer, 2026-12-22).
- **Memory**: size by need and remember it. When a small scene follows a big one (the campaign map after a battle), the unused memory goes back; test big, small, big, small, since the second visit has its own path. Release a DLSS feature that is no longer used. No memory is freed while the card may still read it: count the fences in a test, don't plant the fault on the card. Textures that stream in during play come out of ready heaps.
- **First start**: a cold driver cache makes ray tracing pipelines take tens of seconds. Build them on a low-priority thread pool as RTXPT and Remix do, and give a test's first request more time than that.
- **Safety on the card**: new kernels run first at 720p on the smallest scene, then in strips. Never ask the cluster size query for clusters without real buffers.

## The denoiser's inputs

| Input | Rule | How it goes wrong |
|---|---|---|
| Motion | Non-jittered, this pixel to last frame's, for every moving surface; motion with depth where the denoiser takes it | Camera-only motion on soldiers, wakes, particles |
| Jitter | DLSS and RR take the camera's jitter of this frame. NRD takes non-jittered matrices and the jitter of this and the last frame in pixels, -0.5 to 0.5 (`NRDSettings.h`), because its G-buffer was drawn with it | A jitter of 0 handed to NRD while the depth is jittered: penumbras and thin edges fail |
| Roughness | One meaning everywhere: linear roughness or alpha, mapped once. With the lobe unit in the guide the host sets `lobe_roughness_guide` (`RT_REFLECTION_LOBE_GUIDE`, `rt_core.hpp`) | Mapped twice: specular occlusion skipped on rough surfaces |
| Normals | The normal the light was computed with; water's own waves for water | A flat normal under rippled water |
| Material type | Kinds that must not share light get their own id (NRD's material id: skin, hair and leaves, metal, the rest). The kind is asked from the game's own stencil or G-buffer bit at that moment, skin before water | Bare skin taken for water |
| Albedo and specular albedo | RR's guides from the surface as lit, layers in front included ([NV: DLSS-RR Integration Guide]) | A guide hole under forward or blended draws |
| Hit distance | From the ray that made the light, not from a reprojected one | - |
| Time | This frame's guides for this frame's rays: write normals, roughness and motion before the trace | Under NRD eight games traced against the guides of the frame before (early_guides_1225) |
| Bits | Enough steps for the darkest light: NVIDIA's own packing where it asks for one | 16-bit steps lost about 0.5 % of the bounce and 1 to 2 % of the reflections |
| Samples | Independent each frame: every dimension hashed on its own | Repeated paths look like a pattern the denoiser keeps |

## Which denoiser runs

1. **Ray Reconstruction** on an RTX card with DLSS. It is the denoiser: no NRD beside it. A denoiser change resets the history for that one frame, as NVIDIA's sample does.
2. **AMD's FSR Ray Regeneration** by default on the AMD cards that support it. Proven without the card by checking our calls against AMD's own sample and a mock that checks each call; any failure falls back to NRD at once; a menu row chooses.
3. **NRD** everywhere else, with its spherical harmonics mode at half and quarter resolution, then our own filters.

RR-on cells are run and fixed first; the two others stay owned lines, not forgotten ones.

## Proving a part

1. The estimator against its textbook form or a brute-force reference, before any denoiser ([measurement.md](measurement.md)).
2. Off is byte-identical to the build before it.
3. Planted faults that the test must catch, none that can hang the card.
4. The picture through RR, still and moving: brightness, flicker, the trail behind a moving shadow frame by frame.
5. The cost by an Nsight speed gate on recorded frames, a quiet scene and the worst one.
