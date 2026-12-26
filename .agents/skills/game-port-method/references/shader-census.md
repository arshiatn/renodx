# Shader map and family coverage

Steps 1 and 2 of [SKILL.md](../SKILL.md)'s The port in one run. Every port starts here, before any feature: the map is read offline from the files the game ships, and a feature built before it misses the permutations no scene drew.

## Where the games keep their shaders

Every game here ships its whole set in its own files. Cut it from there; a DevKit or startup dump holds only what one run compiled.

| Game | Shaders | Files in the game folder |
|---|---|---|
| Attila | 3,352 | `data\data.pack`, `data\blood.pack` (820, a DLC pack forgotten once), `data\boot.pack` |
| Rome II | 2,626 (+ 849 old copies never loaded) | `data_rome2.pack`, `data.pack`, `blood_rome2.pack`, `boot.pack` |
| Thrones of Britannia | 3,366 | `data.pack`, `blood.pack`, `boot.pack` |
| Shogun 2 | 673 | `shaders.pack`, `boot.pack` |
| Warhammer I, II, III | 2,879, 3,818, 2,979 | `shaders.pack`, `boot.pack` |
| Troy, Pharaoh | 3,098, 3,156 | `shaders.pack`, `shaders_bl.pack` (DLC), `boot.pack` |
| ROME Remastered | 1,137 | `Contents\Resources\FeralShaders\*.dxbc` |
| Ryse | 6,421 | `Engine\ShaderCache.pak`, `GameRyse\_FastLoad\ShaderCacheStartup.pak` |
| Tales of Arise | 48,836 | the plain entries of the `pakchunk` files, all of them; most tone mapping, AO and post shaders stand in the global shader cache in `pakchunk0`. The old `ue_pak_walk.py` lost its place there and skipped 85,394 plain entries: count the bytes no entry covers, they must be 0 |
| Expeditions: Rome | 54,722 | `pakchunk0*.pak` |
| Divinity: Original Sin EE, 2 DE | 3,184, 7,187 | `Data\Materials.pak`, `EngineShaders.pak`, `Patch*.pak` (`.bshd`) |
| R.U.S.E. | 1,803 | `Data\PC\190852\ZZ_Win.dat` (`.shc`) |

A shader that is "missing" in a report is one the add-on's tables do not name; the bytes are there.

## The shader map

One pass over every shader the game ships gives these files per game:

| File | Holds |
|---|---|
| `map.tsv` | One row per shader, one column per need (below): yes, no or unknown, each with the name or the code line that proves it, and the add-on table that treats it; the last three columns say in how many traces it was drawn, how often a frame at most, and in what kind of scene |
| `report.md` | The set that was read, what was checked by hand, the counts per need |
| `port_list.md` | The port's work in order: each group of permutations that needs a thing and is in no table and no rule. First what a trace drew, then what no trace of a covered kind drew, last the kinds of scene no trace shows |
| `traces.tsv`, `seen.tsv` | The traces that were read, by kind of scene; every shader they draw |
| `facts.jsonl.gz`, `asm.zip` | One record and one listing per shader: the proof a verdict cites, and the input of any later question. Nobody disassembles the game again |

### Making it

The tool is the maintainer's (`tools/tw/shader_map_tool/`, not in the repo; its `readme.md` has the steps). CPU only, read only. It replaces the census of 2026-12-18, whose verdicts are no proof any more. `run_all.py <game>` runs steps 2 and 3 for a game in its list, `run_all.py map:<game>` step 3 alone; a new game first gets its line there (dump, add-on) and in `seen.py` (its traces).

1. **The set.** A step of its own: a shader missing here is missing everywhere, in silence. Total War: `python -I -B packs.py <game>\data <out> --have <dump>` lists every pack's shaders and cuts those the dump lacks into `<out>\cso`; `outside.py <game>` and `loose.py <folder> <out> --have <dump>` do the same for files outside the packs. Other engines: [engines.md](engines.md) says where the shaders lie. Encrypted entries are named and counted, never opened. Three checks:
   - Every pack format, folder and file ending, and every container of an entry, not only the first (1,612 entries of Warhammer III hold several). An unknown kind is an error, never "0 entries".
   - Every file outside the packs, the exe too (Rome Remastered: 322 shaders in effect files, 9 in the exe).
   - Every shader of a runtime dump is in the set, or is added from it. The stage is read from the bytes, never from the file name.
2. **The facts.** `python -I -B mapgame.py facts <game> --engine tw|ue4|cry|div|d3d9 --dump <folder> [--dump <cut packs>] --expect <out>\entries.tsv`: half a minute for Attila's 3,352 shaders. `input.json` says what was read; every `GAP` line, listing failure or parse failure is settled before step 3.
3. **The map.** `python -I -B mapgame.py map <game> --engine <same> --addon <repo>\src\games\<game>`: seconds. Without `--addon` everything needed is missing: the whole port. It is rerun after every change of a table. Where the add-on takes its ray scene by a shader's shape instead of a list, the step also runs the add-on's own test over every shader (`scene_test.py`): it found the largest faults of Divinity 1 and 2, Ryse and Expeditions.
4. **Drawn in a trace.** `seen.py scan <game>`, then `seen.py apply <game>`: what the existing traces draw sorts the port list. "Never drawn" is a fact only for the kinds of scene the traces show; `port_list.md` names the kinds they don't (naval, night, rain, MSAA, a lower setting). It never removes a row.
5. **The tool's standing proofs, for a new game and after every change of the tool**: known rows (every row of the add-on's tables is seen by its need), all names taken away, planted misses (rows taken out of a copy of the tables come back, all of them), planted wrong slots, and about 40 shaders of all stages with a fixed seed, read from the listings before the map's answers are seen. A difference is a fault of the tool until a listing proves otherwise.
6. **The reader.** An agent that did not write the tool goes through the port list and the covered rows by hand before anything is coded. Every reader found 3 to 10 errors in the map: a map without one is a draft.

**Every new game, and every new shader pack of a mapped one (a DLC, an update, a mod), gets both: the map and a reader who did not write the tool.** The coordinator starts them before the first feature.

Run step 3 again before you read a map: the tables move. An older "went through the census" doesn't count.

### The needs

`port_list.md` lists them in the port's order. "State" means the draw decides at run time (culling, blending), so the bytes can't.

| Part | Columns |
|---|---|
| Output | `out_tonemap`, `out_lut`, `out_final` (last scene pass before the UI), `out_encode`, `out_video`; [hdr-review-rules.md](hdr-review-rules.md) |
| DLSS, frame generation | `dlss_jitter` (the camera's matrix or an own one), `dlss_depth_pos` (a place rebuilt from depth), `dlss_sizes` (screen place times a size constant), `dlss_mip`, `dlss_game_aa`, `fg_ui` |
| Motion | `mv_world`, `mv_bones`, `mv_instance`, `mv_time`, `mv_texture`, `mv_tess`, `mv_sprite`, `mv_game_prev` (the game computes last frame's place itself and hands it to a motion target: reuse it) |
| Ray scene | `rt_caster`, `rt_cutout` (texture, channel, threshold), `rt_two_sided`, `rt_blend` |
| Shadows | `sh_sun_read`, `sh_local_read`, `sh_caster_pass`, `sh_cloud` (the clouds' shadow: rays must keep it) |
| Lights | `light_sun`, `light_local`, `light_volume`, `light_sky` |
| What the rays replace | `ao`, `ambient`, `env_reflection` |
| Materials at ray hits | `mat_colour`, `mat_normal`, `mat_surface`, `mat_layers`, `mat_emissive` |
| Path tracing | `pt_primary` (paths start there), `pt_game_layer` (stays the game's own: water, glass, particles, decals, UI, sky) |
| Ray Reconstruction | `rr_guide`, `rr_hole` (lit pixels without a G-buffer write), `rr_skin` |
| The rest | `skin`, `hair`, `fog`, `water`, `post` |

What each part does with its columns: [rt-pt-parts.md](rt-pt-parts.md).

### Rules, whatever tool makes the map

- **A verdict needs a code line; a name is a help.** A name counts only when it is the shader's only possible name (Ryse's packs keep a list of candidates for most), and it makes a shader a screen pass only when its inputs and targets fit. Ask each name alone (one vertex shader serves up to 73 materials), cut the build switches off first ("enable_shadows" is in every name of four games), and match whole words ("lut" is in "absolute"). Bytes that contradict a name win.
- **"No" and "can't tell" are two answers.** A need that only a name shows is unknown in a game without names, never no. A stage, format or pack the tool can't read is an error or a named gap, never a 0. An unknown that matters for the port is read by hand.
- **"Few interpolants" doesn't make a screen pass**: terrain, vegetation and shadow-pass shaders look the same. Three or more targets, or a clip at a texture, is never a screen pass.
- **A replaced copy counts for nothing.** A shader whose names are all held by a later pack too is never loaded (Rome II: 849 of 2,626); it is marked, or old copies look like gaps.
- **A clip is a cut-out only when a texture decides it.** Clip rectangles and instance fades are no holes for rays, and a dither against the screen place is a fade: Attila has 1,274 cut-outs, not the 2,256 that clip. In Unreal the depth prepass build decides.
- **Motion is judged on what reaches the position**: follow the constant to the vertex, also through a texture's place and a sine. A time that only scrolls a texture moves no surface, a matrix per object doesn't prove that the object moves, and tile tables and branch pivots look like bones.
- **The G-buffer's layout is what feeds each channel**, not the write mask.
- **Covered means the table that does that job names it.** A motion row says nothing about the shader's fog, a table that only counts or logs, or whose header no source file includes, covers nothing, a row behind a test switch that is off is open (Attila: 1,012 of 1,067 readers of the sun map), and "another build of the same source is in the table" is not covered. Attila's covered cells fell from 24,725 to 984 with this rule. Even then "table" is a claim: one patched read is enough for it, so the reader checks each read. General rules (screen sizes, depth, UI) count as cover too and can hide a missing table row.
- **The count closes**: packs, dump, records, verdicts, tables: each equals the one before or the difference is named.
- **A result carries the versions it came from** (tool, dump, add-on tree). A report older than one of them is rerun, not read.

## The second map (cuts, motion, patterns)

The census says what a shader is; the second map asks per shader whether it cuts light, moves without motion vectors, or draws a pattern that swims. Scripts, tables and the reader's brief (`slice_brief.md`): the maintainer's `tools/tw/testbin/scratch/coord_1218/night_1221/mapg/`.

1. The census first, with listings and facts.
2. One trace each of a battle or play, the menu and the campaign, at 100% and at 50%, with today's trace writer (formats, blend, depth write, cull).
3. `scan3.py` and `flow3.py` (the listings), `vlight.py`, `trace2.py`, `addon2.py` (every add-on's setting rows, those made by `slider(..)`, `percent(..)` and `vfx(..)` too, comments left out), `mvtab.py <newest commit>`; Total War also `tone2.py`. The game's scene-end pass (its last full-size draw, read by hand) goes into `kinds2.py`.
4. Before the map runs, at least three known shaders per question that must be found and two that must not, read by hand, go into `truth.tsv`. A wrong case = no table.
5. In this order: `scan3.py`, `truthfile.py`, `map3.py -dev`, `truth3.py -pilots`, `mkexc.py`, `map3.py`, `chk_slices.py`, `truefinds.py`. Readers take the drawn slice first, one reader per 200 groups.
6. The bench for cuts, broken numbers and our files against the game's bytes.

**Answers**
- A cell ends as ok or no with a proof, open with a plan row, or ask with the reading that decides. A general rule of the add-on is a claim, never ok.
- An effect's kind comes from the shader's own name, whole words (split camel case first). A word in a constant's or texture's name is a guess.
- Every trace is read, not a sample; a drawn shader without a format is a question, never left out.
- After readers have answered, read only what a trace shows drawn; undrawn lines wait for a trace. Ask "which setting draws it" before anybody fixes a build nobody draws.
- A second reader's verdict goes into `second_read.tsv` and stands above the first answer; a first "open" is a claim until then. Two readers can share one mistake: the listing decides.
- Every find a reader called real goes into `truth.tsv`; `truefinds.py` stops the map when an open one falls silent.
- A lane names its shaders, and is not done while one has an empty cell, an untreated sibling build, an old hash, or an edited decompile without its bench line. No script checks this yet: go through the list by hand.

**Measuring a rule set**
- Three steps: tune on some games; read the other games' wrong list once; judge 80 unopened lines at the listing BEFORE looking at the script's word. A share on lines the rules were made from is no result.
- Give the count beside the share, and how many come from one game (57 of our 80 did). Count by question too: a good total can hide one bad question (wrong finds: cut 74%, motion 24%).

**Cuts**
- A cut counts only on a target that holds light, only when more than the limit can arrive, and only when three colour parts are cut (together, one by one, or through a table's coordinate).
- Ask what happens to the value AFTER the cut: multiplied with light = surface colour or a share, no fault; added as light, or the last step = a fault.
- A pass that runs the game's own bytes BEHIND a display curve we replace gets a picture above 1: ask every cut there; "drawn after the scene" is no excuse (ROME Remastered's upscaler).
- A limit of 10 or more on unpacked light is a guard; a packed number counts by its steps.
- Unreal's surface colour: [engines.md](engines.md).

**Motion**
- First look the shader up in our own motion tables, then at its outputs: only place and texture places, drawn into shadow maps only = no question.
- "Moves without writing depth" needs a trace or a look at its pixel shaders: with one solid G-buffer pixel shader of the same name it can write depth (Warhammer II 469520B3).
- Rows that hold an effect's place may also hold its clock: keep both of last frame.
- Rows only, no time, wind or bones, and the name of a tree, ground or mountain tile = stands still.

**Patterns**
- A clock turns a pattern only when it is added to the place or the hash, not when it scales something.

## Step 2: coverage verdicts

The map names what is needed; step 2 proves each patch rule on the bytes. Each family's rule runs over every shader that needs it, and each gets one verdict:

| Verdict | Means | Next |
|---|---|---|
| Covered | The add-on's table holds it and its rule fits its bytes, at every read | None |
| Missed | Its family's rule misses it, or fits it wrong | A bug: fix it, test it on the card against its bytes with a control that fails, ship it on |
| Not this family | A code line shows it doesn't need it | None. "The tool printed nothing" is not this verdict |
| Needs a run-time fact | The bytes can't decide (a pass order, a resource handle, a value only set at run time) | Level C, row hidden, a trace-list line for the one batch |
| WON'T GET | Proven out of reach | Its proof in the parity ledger, after the second look |

- The rule proves itself first: its port reproduces the add-on's own logged patch lines on every logged hash, both kinds (patched and "nothing to patch"). Logs are used for that check only.
- A rule's verdicts get controls of both kinds read by hand: rows it gets right and rows it misses.
- A patch that finds no site logs it per hash, or a sentinel turns its feature off: never an empty patch in silence.
- A first-match site rule (the first read of a constant in code order) is checked against every row: the order differs between permutations.
- Each build of a family (shadow filter, shader model) needs its own site. A structural match at pipeline create also reaches packs the dump lacks (mods, DLC); the map still proves each site.
- What stays a run-time check, never a shader hunt: which setting draws a shader, the draw order and the draw's states, whether the CPU moves an object, sampler states.

## What unified PT, RR and the other RT work take from the map

- The sun term and the ambient cube a path tracer replaces are constants of the sun draws (direction, colour, the six cube colours); the shadow map's constants and its atlas by build sit beside them.
- Who keeps the game's light: Attila's forward and alpha passes (1,019 read the sun map) are never the deferred sun draw. A path tracer that replaces the sun and ambient in the deferred pass handles these too, or they keep the game's light beside ours. Many forward shaders with open light, material and fog cells are one work item, not thousands.
- The G-buffer targets every sun draw binds, and each channel's decode in its code, are the guides' and the hit materials' source.
- The texture, channel and threshold in `rt_cutout` are the alpha-test input for any-hit and opacity micromaps.
- MSAA builds get no rays by design (Attila traces none with the game's MSAA on): the report counts them apart; they are no gaps in the ray columns, and still count for the output columns.

## Other whole-dump checks

They stay as cross-checks until the map's columns have replaced them for the game.

| Check | What it is good for | What it doesn't see |
|---|---|---|
| [../scripts/shader_audit.py](../scripts/shader_audit.py) | Motion, render scale and casters for Tales of Arise and Expeditions: Rome, the only games with rules in it | Every other game: it counts the shaders and gives no verdict |
| `tw-port-checklist`'s `scale_census.py` | Total War render scale: view_share's patch replayed on every shader | Overlays placed by their vertex shader. False alarms are common: a BUG row is a question for the byte test |
| `tw-port-checklist`'s `caster_census.py --whole-dump` | Total War casters against `SCENE_SHADERS` | Which draws a scene makes |
| `tw-port-checklist`'s `cb_audit.py` | A replaced shader's constants against the original's | A wrong constant the replacement reads elsewhere anyway |
| The maintainer's `coverage_gate.py` (`tools/tw/testbin/scratch/coord_1218/coverage_audit/`; `--src <repo>\src\games --allow allow_1218.tsv`, `--other-games` for Rome II, Thrones, Warhammer I and II) | The chain packs, dump, records, reader lists, tables for sun-map readers and point lights, with a control that must fail | A row taken out of `SCENE_SHADERS` or `RENDER_SCALE_READS`; G-buffer writers, cut-outs, motion |
