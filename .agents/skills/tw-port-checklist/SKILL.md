---
name: tw-port-checklist
description: "RenoDX workflow for Total War (TW) add-ons: bringing up a new or older TW game (Rome II, Thrones, Troy, Pharaoh, Warhammer 1, 2 and 3, Shogun 2, Rome Remastered) and porting features between TW add-ons, Attila 64 (src/games/twattila) first. Covers the port in one run in its Total War form (shader map of the packs, patch families and the tables each keys on, bring-up order, per-game facts, tests, release); ray tracing scene and shadow coverage (casters, cut-outs, grass, trees, far cards, units out of view, forward sun-map readers, the game's shadow maps under rays); AO, GI, GT-VBAO / GT-VBGI, path-traced ambient, torches and fires; render scale, jitter, motion vectors, DLSS, DLAA, FSR, XeSS, Ray Reconstruction guides; the dlaa_helper process and dlaa_bridge; frame generation, Reflex; Bend screen-space shadows, smoke, particles, reflections, water, fog; replaced shaders, HDR output, PsychoV35, graphics pages, presets, tooltips; crashes, GPU resets, device loss, 32-bit address space; CPU cost and engine hooks; offline tests, test switches, the frame recorder, the GPU lab, game runs, check_logs; parity with Attila and the rows waiting for their port; install and release zips. Use when bringing up, porting, reviewing or debugging a TW feature, adding a hash or a row, or editing shared code under twattila or twrome2."
argument-hint: "target game, feature or phase, and the Attila or WH3 code it comes from"
---

# Total War Port Checklist

Bring up a TW game, or bring a feature from one TW addon to another, so that the first build is right and the maintainer's test round confirms instead of discovers. Shared code is any file another game folder includes: mostly `twattila/` and `twrome2/`, also `twwarhammer2/` (AO, light bounce), `talesofarise_dlss/` (NGX, frame generation, pixel trace: in Attila and the helper; `ue_screen_space_shadows.hpp`, which embeds each host's `host_sss_depth` / `host_sss_setup` wrappers: Tales, Expeditions, Divinity 2). Bend's core, PCSS and the upscale output live in `twattila/` since they moved out of Shogun 2's folder [7d31e5fe]. List who includes a file before editing it: `grep -rlE '\.\./(twattila|twrome2|twwarhammer2|talesofarise_dlss)/' src/games`.

Many checks use the maintainer's `tools/tw` folder (harness, byte tests, census scripts), which is outside the repo: ask for its path, and without it say in the report which checks couldn't run. **Byte test** in these files means: the game's own compiled shader and ours drawn on the same inputs on the graphics card and compared value by value, with a control that must differ (the folder is still called `warp_tests`; nothing draws on the processor any more).

Most of what the game showed in earlier ports an offline check could have shown first ([references/bringup.md](references/bringup.md) lists them). This skill is those checks.

The engine-neutral method (the order of a port, proof levels, the stop rule, the maintainer's rules, measurement, agents and tools, the helper and bridge) is in `game-port-method`: read it first. This skill adds what is true only for Total War. Before editing C++, read `AGENTS.md`, `src/games/AGENTS.md` and `docs/CXX_STYLE.md`.

## Related skills

| Need | Use |
|---|---|
| The method and rules every game shares; UE4, CryEngine | `game-port-method` |
| Anything in a TW addon: bring-up, port, capture, helper, rows | This skill and the reference files below |
| A new game folder, build targets, links | `setup-game-mod-dev`, with TW's overrides: Release builds from `build` and `build32`, plain copies (no symlinks), no DevKit (FrameTrace and capture marks instead), a pinned addon renamed aside; start from the closest TW addon, not `src/games/generic` |
| Proving where the output goes, swapchain and proxy state | `swapchain-resource-analysis` |
| Tone mapper and LUT math in a proven pass | `handle-sdr-tonemap-lut` |

## Reference files

Read the file for every area the work touches before planning. Each row is a mistake already made once: the rule, and how to check it without the game.

| File | Read when |
|---|---|
| [bringup.md](references/bringup.md) | Starting a new or older TW game; planning the order of a big round; which Attila rows still wait for their port, and in which games |
| [game-facts.md](references/game-facts.md) | Anything that reads a game's registers, slots, formulas, encodings, scales or engine values |
| [rt-scene.md](references/rt-scene.md) | RT and PT shadows, captures, caster families, cut-outs, budgets, the game's shadow maps under rays |
| [ao-gi.md](references/ao-gi.md) | Replacing or skipping any game pass; AO, GI, path-traced AO, sky light, denoising, double work |
| [render-scale-dlss.md](references/render-scale-dlss.md) | Render scale below 100%, DLSS, FSR, XeSS, RR inputs, presets, jitter, motion vectors, the helper-free AA's colour domain |
| [sss-particles-water-fog.md](references/sss-particles-water-fog.md) | Bend screen-space shadows, smoke, particles, reflections, water, fog |
| [helper-fg-stability.md](references/helper-fg-stability.md) | The helper and bridge, frame generation, device loss, swap chains made again, unload, crashes, GPU resets, CPU cost |
| [shaders-ui.md](references/shaders-ui.md) | Replaced shaders, decompiler traps, HDR output, the graphics page, presets, tooltips |
| [testing.md](references/testing.md) | Offline tests, test switches, the frame recorder, game runs, the maintainer's test list, reading their evidence, profiling |
| [release.md](references/release.md) | Closing a round: builds, review, release zip, install, report |

## Before you start

1. `game-port-method`'s Before you start (git, `HANDOFF.md`, the worktree's base, the target's own bytes, double work: the table in [ao-gi.md](references/ao-gi.md)).
2. The newest helper and bridge: today's `twattila/dlaa_bridge.h` and the `renodx-tw-dlaa64.exe` built from the same commit ([helper-bridge.md](../game-port-method/references/helper-bridge.md)).
3. Read the reference file for each area you touch, and every row of [game-facts.md](references/game-facts.md) for the target game. Warscape's registers, slots, encodings, scales and texture slots differ per game: "same as Attila" needs file and symbol for both games.
4. A new TW game gets the whole package in its first round: HDR (already in every TW add-on) plus everything Attila has. A "won't get" needs its proof in the commit and the second look of `game-port-method`'s Parity ledger rule.
5. Order areas by what they need: the RT scene before anything that replaces the game's shadows; a reader census before any replacement; the render-scale audit before tuning effects at one scale.

## The port in one run (TW)

`game-port-method`'s The port in one run, in its Total War form: port Attila 64's package to the game in one long go. Details, exit criteria and the WH3 history in [bringup.md](references/bringup.md).

1. **Shader map** (bringup.md Phase 0; [shader-census.md](../game-port-method/references/shader-census.md) for its rules and the commands). Inputs: the game's packs and pack dump `bin/cmd_Decompiler-1.3.16/dump_shader_<game>_pack/` (every `.cso`, `names.tsv` from `tw_pack.py` / `tw_names.py`), the exe, Attila 64's page dump. Outputs: `map.tsv`, `report.md` and `port_list.md`; engine values; the game-facts sheet ([game-facts.md](references/game-facts.md)) with proof levels; a page-dump driver; the parity ledger against Attila's page ([scripts/parity_check.py](scripts/parity_check.py)); a first build from the closest TW add-on with only the trace and log rows, every feature off. Stop: a shipped shader without bytes. A `names.tsv` hash without its `.cso` is a pack missing from the dump (Attila's, Thrones' and Rome II's all missed `blood.pack`): cut it in by the game's pack load order, overrides and deletion entries included; mod packs are counted apart; a hash in no pack is not in the game.
2. **Family coverage**: every family's rule over every shipped variant (the table below). Outputs: each shader's verdict per family, every miss fixed or listed with its owner, the trace list. Stop: a site the bytes can't decide is level C, row hidden.
3. **Port each Attila feature with its proof gate**, in the dependency order of bringup.md Phase 3, each with its offline exit check green (a byte test, a control that must fail) before the next; the level in the commit. Never skipped: the game's sun colour into `rt_sun` texel 2 for Path-Traced GI, the AO hook only where the AO pass binds a camera ([game-facts.md](references/game-facts.md)), every full-screen quad's uv read below 100% ([render-scale-dlss.md](references/render-scale-dlss.md)). A gate that needs a run-time fact (a reader's handle, a pass order) waits for the one batch; the others go on. Output: the ledger with every Attila row and caster HAVE, DONE, NEEDS A TRACE or WON'T GET; `parity_check.py` prints no open row. Stop: the stop rule; Ports wait (the TW rules below); a nearest form parks the exact one.
4. **Tests**: offline first: `test/tw_*` on x86 and amd64, the harness by mode name at 4K, the settings matrix offline (GI, paths, RR, 50%, FG, Reset mid-battle; each row's cost alone), Nsight speed gates on recordings, RR-on cells first ([testing.md](references/testing.md)). Then one trimmed game batch on the maintainer's word: the data run's traces (bringup.md Phase 1: only what the census can't show) and the checks only the game shows, its plan checked against a page dump of the maintainer's preset, each run folder through `tools/tw/check_logs.py`. Output: the maintainer's test list ([testing.md](references/testing.md) section 3). Stop: an item without a "why only in game" line stays out of the batch.
5. **Release**: [release.md](references/release.md) in order.

### Step 2: the patch families and what they key on

Each row's tables must hold every shader of its family the dump ships, at every setting players run, drawn in the maintainer's `ReShade.log` or not; a family's fix goes to every TW add-on that carries the table (the Two ways rule). A first-match site rule and a silent empty patch are checked as `game-port-method` step 2 says. Names like `dlss_sizes` are columns of the game's `map.tsv`; rerun the map after every table change. A "table" cell there is a claim: check that the row patches every read.

| Family | Tables and code (Attila's names; each TW add-on has its own) | Whole-dump check | Variants to hold |
|---|---|---|---|
| Render scale | `RENDER_SCALE_READS`, `RENDER_SCALE_VERTEX_SHADERS`, `FULL_DEPTH_SHADERS`, replacements (`view_share`; sizes of a shader's own through `view_share::SetTargetSizes`) | `dlss_sizes`, `dlss_depth_pos` ([render-scale-dlss.md](references/render-scale-dlss.md) section 1); [scale_census.py](scripts/scale_census.py) as a cross-check until the map has replaced it for this game, plus the overlay classes it can't see (section 3) | Every screen-space pass, every full-screen quad; every replacement reads cb12 or does the c29 method, or the patch skips it silently |
| DLSS, jitter, motion vectors (FG and RR read the same) | `MOTION_SHADERS`; the upscaler's run point: before the tone mapper `SCENE_READERS`, `SCENE_POINTS_SHADERS`, `SCENE_LATE_DRAWS` (Attila 64), after it the tone-mapper rows (`UpgradeRTVReplaceShader`, `OnTonemapDrawn`), which every host needs for the frame's end anyway; the camera upload's jitter; the sun draws through `anti_aliasing::Install` | `dlss_jitter`, `mv_*`, `out_tonemap`; the velocity-writer census ([render-scale-dlss.md](references/render-scale-dlss.md) section 2) | Every tone-mapper permutation and every other reader of the lit scene; every `SV_Position` slice, GS and DS paths included; every animation reason and per-instance matrix layout; `_ms` twins |
| RT casters (the ray scene) | `SCENE_SHADERS`, `UNIT_CUT_OUT_PIXEL_SHADERS`, the smoke tables | `rt_caster`, `rt_cutout` (every PS's discard); [caster_census.py](scripts/caster_census.py) `--whole-dump`, with `--more <cso folder>` for packs the dump skipped: it says when a named vertex shader has no bytes, and names table rows no shader has (a wrong digit) | Campaign and battle families, every pack (DLC packs too), other shader models, MSAA twins, ropes and sails ([rt-scene.md](references/rt-scene.md)) |
| Sun draws: ray-traced sun shadows, Bend, light bounce, the ambient patch, the AO pass | `LIGHT_BOUNCE_DRAWS`, one row per sun shader, read by `rt_scene::InstallSunDraws`, `screen_space_shadows::Install`, `light_bounce::Install`, `ao_pass::Install` | `light_sun`, `sh_sun_read`; each rule's site scan over every row and every sun shader in the dump | Every shadow filter (hardware gather, software, pcf, fetch4), shadows off (the shadowless builds: `SunDraw::shadowless`), high and low detail, `_ms` |
| Forward sun-map readers (forward lighting, OIT foliage, water, lit particles) | Attila: `forward_census_rows.h` (every row by family), `FORWARD_SHADOW_READERS` and `PARTICLE_SHADOW_READERS` (`rt_scene.hpp`), `forward_shadows.hpp`; `screen_space_shadows::PatchForwardShadows` | `sh_sun_read`: every PS that reads a sun atlas and is no sun draw | Every shadow build and shader model, each its own site; Attila ships 1,019 and its first list, from one log, held 6 ([rt-scene.md](references/rt-scene.md) section 3) |
| Point lights and fog | `POINT_LIGHT_SHADERS`, `POINT_SHADOW_LIGHT_SHADERS`, `LINEAR_FALLOFF_LIGHT_SHADERS`, `FOG_SHADERS` (`rt_scene.hpp`) | `light_local`, `sh_local_read`, `fog` | Every point-light PS with its falloff kind; `_ms` builds get no rays by design |
| AO readers | `twattila/ao_readers.hpp`, `AO_DRAWS` | `ao`; the reader census ([ao-gi.md](references/ao-gi.md)) | Every pass that reads the game's AO, with its slot |
| SSR and reflections | The replaced SSR shaders in `shaders/`; the reflection pass that reads the game's AO | `env_reflection`; [cb_audit.py](scripts/cb_audit.py); a byte test per shader | Every SSR permutation (Thrones' were wrong below 100% only at shader model 1-2) |
| Water, fog, particles | `WATER_SHADERS`, `PARTICLE_LAYER_READERS` | `water`, `fog`, `mv_sprite`, `rr_hole`; per area in [sss-particles-water-fog.md](references/sss-particles-water-fog.md) | Every water and fog permutation, every particle layer |
| Tone map, LUT, output, UI | The replaced shaders | `out_*`, `fg_ui`; `cb_audit.py`; [shaders-ui.md](references/shaders-ui.md) | Every permutation of each family |

The sun shaders' permutations are the engine's choice by setting (the shadow filter kind, shadows on or off, the detail level, MSAA), so a site rule is proven on every row: Attila's ambient patch once took the sky sheen in four shadowless skins' sun shaders and skipped 12 others with no log line, none of them drawn at the maintainer's settings; Rome II and Thrones had the same.

## Proof levels and the stop rule

As in `game-port-method`. In TW, level A is a pass in a `tw_frame_trace.txt` with its bytes read; level B is in the pack's dump (`names.tsv`) with its bytes read; a hash's proof in the commit names its family from `names.tsv`.

## The maintainer's rules, TW part

Every rule in `game-port-method`'s list holds; these are the Total War additions.

- **RT data on the GPU**: acceleration structures, micromap bakes, light lists, ReSTIR, SHaRC, NRD and RR setup are made on the card, in NVIDIA's form ([official-way.md](../game-port-method/references/official-way.md)). A design or review passes `tools\tw\round_notes\nv_guard.py` before it hands back. A port to an engine that has what Warscape or D3D11 lacks takes the parked exact form, not Attila's.
- **Game runs**: the files a run can write include the replays and saves (WH3: `$WH3_PROTECTED` in `test_scripts/wh3_common.ps1`); the standing rules are `game-port-method`'s Game runs rule; TW's run facts and the data run are in [testing.md](references/testing.md) section 2.
- **Look**: a new TW game's `HUE_CLIP_DEFAULT` is measured with `test/tw_psychov35` (Hue Clip's default, see [shaders-ui.md](references/shaders-ui.md)).
- **Not ported** (a ledger's WON'T GET line names this rule and needs no second look): UI 4K Mod Compatibility stays Attila's alone; Troy's and Pharaoh's helper-free TAA and SMAA T2x stay as they are (no TAA work outside Attila).
- **Ports wait** for the maintainer's word: Attila's newer rows go to other games only when Attila and the unified path tracing are done. Faults inside a game's own folder are fixed at any time. The rows waiting, with the games that lack each, are in [bringup.md](references/bringup.md)'s last section. Attila's CPU and threading rows stay Attila's until the maintainer asks for a game.
- **Two ways**: a new game's row goes back to Attila. The merged tree's verification includes the harness by mode name.
- **Nothing dropped**: "too big" needs a measured number (Shogun 2's units were 1.18 M corners, not "too big"). A round is done only when [scripts/parity_check.py](scripts/parity_check.py) prints no open row for any TW game (held to Attila 64's page, `--reference a64`, the default; the 32-bit page is final and lacks 29 of its rows): per game, each Attila row and each caster the scene doesn't hold is HAVE, DONE, NEEDS A TRACE (scene named) or WON'T GET (proof) in its ledger.
- **Builds**: no DevKit left in a TW game folder.

## Outside Total War

Non-TW games (Tales of Arise, Ryse, Expeditions: Rome, Divinity 1 and 2, R.U.S.E. and later ones) follow `game-port-method` and its engine notes, not this skill. What they take from TW folders, so the grep at the top lists them as consumers:

- `twattila/rt_core.hpp` through a host's `scene_draw` and `main_view`, the helper and `dlaa_bridge` (all of them, and Shogun 2 and Rome Remastered, TW games with hosts of their own); `psycho35_settings.hpp` and `credits.hpp` in every HDR addon.
- The other way: `talesofarise_dlss/` (NGX, frame generation, pixel trace) is included by the helper and most add-ons (grep it), so a change there rebuilds them all; `twwarhammer2/`'s headers are used by Warhammer I and III, Troy, Pharaoh and Shogun 2.
- Ryse, Tales and Expeditions are one addon each ([addon-split.md](../game-port-method/references/addon-split.md)); `talesofarise_dlss/` stays as a header folder (no addon of its own); they keep their own trace header (`talesofarise_dlss/frame_trace.hpp`) and tool folders beside `tools/tw` (`toa`, `ryse`, `exr`, `expeditions`, `shogun2`, `ingame`).

## Checks by kind of change

**Shared code** (any file another game folder includes; the grep at the top lists who): build every addon that includes it, 32-bit too; a change in `talesofarise_dlss/ngx_backend.hpp` also rebuilds the helper. Attila's work is the 64-bit add-on (`renodx-twattila.addon64`) under the 64-bit port of the game, with its engine plugin (`twattila/attila64_plugin/build.ps1`, not a CMake target; rebuild it when its folder or `attila64_plugin_link.hpp` changes). The 32-bit Attila stays frozen at its release. Rome II and Thrones are 32-bit games: their zips carry `.addon32`. While Attila is worked on, a lane builds only Attila 64 and proves the other games by their shader bytes (equal, or each change named); every add-on below is built once after the last merge:

```text
cmake --build build --config Release --target renodx-twattila.addon64 renodx-divinityoriginalsinenhanced.addon64 renodx-divinity2originalsindefinitive.addon64 renodx-ruse.addon64 renodx-twromeremastered.addon64 renodx-talesofarise.addon64 renodx-expeditionsrome.addon64 renodx-twtroy.addon64 renodx-twpharaohdynasties.addon64 renodx-twwarhammer.addon64 renodx-twwarhammer2.addon64 renodx-twwarhammer3.addon64 renodx-twshogun2completeedition.addon64 renodx-rysesonofrome.addon64
cmake --build build32 --config Release --target renodx-twattila.addon32 renodx-twrome2.addon32 renodx-twthronesofbritannia.addon32
```

A new field in a shared constants block reaches the hosts that upload that block themselves only by hand: grep them (the light bounce's `texel_centre` needed Ryse's `light_bounce.hpp` and the UE host's `ue_light_bounce.hpp` after the TW games' [354a8383]). A behaviour one game needs goes behind a parameter that defaults to today's value. A shader two games use lives in the shared folder (`twattila/`) as an `.hlsli`, each game's file a thin include; a game folder never includes another game's shader (Divinity 2's bounce shaders included Expeditions' 0x7A1E0D48 / 49 until they moved to `twattila/rt_bounce_prepare.hlsli` / `rt_bounce_resolve.hlsli`, byte-identical builds [1713459d]). Bend's `bend_sss_gpu.hlsli`, `pcss.hlsli` and `upscale_output.hlsli` moved the same way from Shogun 2's `shaders/` into `twattila/` [7d31e5fe]: Shogun 2's and Ryse's `upscale_output.cs_5_0.hlsl` are one-line wrappers.

**Helper or `dlaa_bridge.h`**: build into a new folder passed as the first argument of `src\games\twattila\dlaa_helper\build.ps1`, as an absolute path (a relative one fails writing `fg_ui.h`) (`build\tw_dlaa_helperN`; without it the script writes over `build\tw_dlaa_helper`), never over an old one. Build every variant the change reaches: the player's helper and the test builds (`RENODX_TW_PATH_PROBE_BUILD`, `RENODX_TW_REFERENCE_BUILD`, `RENODX_TW_RECORDER_BUILD`): a declaration moved below a probe `#if` once broke the probe build alone; test-only shaders and PSOs go behind those switches (`build.ps1`), never into a player's helper. A change to the bridge's layout bumps `VERSION` and keeps `OLDEST_VERSION` readable; `Prepare` publishes only addon-owned fields. Copy the new helper into `build\tw_rt_harness` and `build\tw_fg_test` first (the scripts run whatever helper sits there), rebuild the harness after a bridge change (it includes `dlaa_bridge.hpp`), and check the helper log's version line. Then run the full harness by mode name (`removal`, `switching_removal`, `release_*`, `leaf_storm`), `fg_bridge_test` and the `tw_helper_lifetime`, `tw_gpu_completion` and `tw_bridge_textures` suites (the last one after any change of `PrepareOptions` or `Prepare`: a test that makes a texture of its own does not see that the add-on gets none). Every helper gate also builds the add-on (inside the build queue): the root `CMakeLists.txt` globs every `*.hlsl` under the game folder, `dlaa_helper\` too, and compiles each `*.[pcv]s_N_N.hlsl` without the helper's include paths, so a helper shader with that name that includes RTXDI broke only the add-on build while the helper's own build passed [288413a1, ca946d7d]. Name such helper shaders plain `.hlsl` ([shaders-ui.md](references/shaders-ui.md) section 1). Addon and helper ship together.

**New replacement shader**: TW folders name it `shaders/<name>_0x<CRC>.<target>.hlsl` (not `src/games/AGENTS.md`'s CRC-only form; `cb_audit` reads only this form). Build first, then run [scripts/cb_audit.py](scripts/cb_audit.py) with `python -I`, naming the game (`cb_audit.py twwarhammer3`), and read the new shader's block: `lost:` names the game's constants the replacement no longer reads, `added:` those only the replacement reads, `ours:` our own buffers (no fault). A shader with a lost and an added constant of the game is on the "read first" line: the usual mix-up. The new shader must not be on the "not compared" or the "older than their source" line (exit 1: one was not compared; `--dump <cso folder>` adds originals the pack dump skipped). A wrong constant the replacement reads elsewhere anyway shows only as `lost:`, so a byte test with a control that must fail stays the proof. The script reads the decompiler's pack under `bin/`, which isn't in the repo.

**Any C++ change in a TW addon or the helper**: [scripts/static_checks.py](scripts/static_checks.py) exits 0: every host with a ray scene (`rt_scene::Install`, or its own through `rt_scene::InstallScene`) calls `rt_scene::OnTonemapDrawn` from its tone mapper hook (else the Debug View rows stay hidden, and the page dump can't show it), and no `&x` goes into a `ComPtr<T>*` callee that reads it (`std::addressof`). `--rev <fix>^` is its control, `--tree <repo>` another worktree.

**New `command_action::Register`**: without callback data use `[]<typename Context>`; a `<typename T, typename Context>` lambda is dropped silently. [scripts/scan_register.py](scripts/scan_register.py) must exit 0; its last line counts the calls it read, and a call it can't judge is a finding too. Add a one-shot "applied" log line. A `.bypass` nearby needs its state back in `finalize_callback`. Every `Register` and `Install` has its `Unregister` and `Uninstall` in `DetachAddon`.

**New TW add-on, or a new command-wide callback** (`command_action::Register` without a shader hash): the add-on calls `twattila::draw_dispatch::Use(DLL_PROCESS_ATTACH)` right after `mods::shader::Use` (or `command_action::Use`), and its detach just before theirs. An add-on without resource upgrades (a `_dlss` add-on) calls `command_action::fast::Use` itself. Gates, the reason and the checks: `game-port-method`'s [helper-bridge.md](../game-port-method/references/helper-bridge.md).

**New callback on the sun draws**: say where in the run order it lands and why. Registration order is run order.

**New caster family or capture row**: its line in the census of [rt-scene.md](references/rt-scene.md), with which pass draws it, its budget, its overflow answer, a log line and a harness stress mode. [scripts/caster_census.py](scripts/caster_census.py) `--whole-dump` lists every caster VS the scene doesn't hold, traces or not; on campaign and battle traces it lists what they drew and the scene misses.

**Replacing or skipping a game pass** (AO, GI, shadow maps, fog march, SSR): readers by resource handle in traces at 100% and 50%; every term the output multiplies; per-frame or kept across frames; never switch a render stage's engine value back on live ([game-facts.md](references/game-facts.md) traps); exactly one method, enforced at load and at present. See [ao-gi.md](references/ao-gi.md).

**A ray feature or row**: write down what it switches on (RR, NRD, the terrain wait, grass capture) and measure its fixed cost alone. A cheap feature must not pull in the costly ones.

**Anything below 100%**: the scale checklist of [render-scale-dlss.md](references/render-scale-dlss.md) at 100, 67, 50 and 33%, and a cold start at the low scale. Done means every screen-space pass swept at Ultra Performance in every scene type (land and sea battles, siege, campaign, menu), and [scripts/scale_census.py](scripts/scale_census.py) (replay built by [scripts/scale_census_build.ps1](scripts/scale_census_build.ps1)) run over the whole dump (`--more` with `blood.pack`'s folder for Attila, Thrones and Rome II; `n/a (MSAA)` rows are shaders for the game's MSAA, where no upscaler runs), plus the overlay readers it can't see (VS-projected uvs, non-camera projections: [render-scale-dlss.md](references/render-scale-dlss.md) section 3).

**Motion vectors**: a census of what each G-buffer VS writes to velocity; anything the game rewrites within a frame is read before the rewrite or marked stale.

**New work on the game's device** (side draws, compute, stream output, queries): targets kept, stream output without PS, compute at frame end, no CPU wait on the GPU; an off row and a Flush candidate per batch. Statics on the game's device are released at `destroy_device`; the addon never makes a device and never calls the game's device off its thread. See [helper-fg-stability.md](references/helper-fg-stability.md).

**New rows**: check the key and label set; hidden when without effect in this game, and a shared row made visible by a new table entry counts as a new row. Dry-run every preset button in a page dump.

## Testing without the game

Inventory and traps in [testing.md](references/testing.md). In short:

- In the repo: `test/tw_*/run.ps1`, x86 and amd64, after any change they cover.
- Outside it, in the maintainer's `tools/tw`: `all_modes.sh` (compare by mode name), `rt_harness`, `fg_child/fg_bridge_test`, `warp_tests` (byte tests), `page_dump`, the sun patch test, the scale and census scripts.
- The harness covers the bridge, the helper and part of the D3D11 capture. It doesn't run a game's passes or its CPU cost at game scale: say so in the report.
- `tools/tw/check_logs.py <folder>` flags a run without a new log or without its "ready" / "applied" lines, and the known-bad lines (the data-run scripts print it at their end).
- What only the game can prove goes on the test list.
- Costs and frame times come from measurements ([measurement.md](../game-port-method/references/measurement.md)): the helper's GPU time from an Nsight speed gate or the GPU lab, the game's passes from Time Each Pass and frame traces, the CPU from PresentMon and WPR. Attila's fixed scene: `tools/tw/bench/constantinople_bench.ps1`.

## Asking the maintainer for a test

The format is `game-port-method`'s; the TW parts of the dry-run in [testing.md](references/testing.md) section 3.

## Finishing a round

Work through [release.md](references/release.md) in order. Every bug the maintainer found in game becomes a row in the right reference file, with the offline check that would have caught it.
