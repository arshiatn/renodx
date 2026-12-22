# Shader map and family coverage

Steps 1 and 2 of [SKILL.md](../SKILL.md)'s The port in one run. Every port starts here, before any feature: the map is read offline from the files the game ships, and a feature built before it misses the permutations no scene drew.

## The shader map

One pass over every shader the game ships gives these files per game:

| File | Holds |
|---|---|
| `map.tsv` | One row per shader, one column per need (below): yes, no or unknown, each with the name or the code line that proves it, and the add-on table that treats it |
| `report.md` | The set that was read, what was checked by hand, the counts per need |
| `port_list.md` | The port's work in order: each group of permutations that needs a thing and is in no table and no rule |
| `facts.jsonl.gz`, `asm.zip` | One record and one listing per shader: the proof a verdict cites, and the input of any later question. Nobody disassembles the game again |

### Making it

The tool is the maintainer's (`tools/tw/testbin/scratch/coord_1218/night_1221/shader_map/tool/`, not in the repo). CPU only, read only, two compiler children at most. It replaces the census of 2026-12-18 (`shader_census/`), whose verdicts are no proof any more.

1. **The set.** Total War: `python -I -B packs.py <game>\data <out> --have <dump>` reads every pack (each pack format, folder and file ending, every container of an entry), lists its shaders and cuts those the dump lacks into `<out>\cso`. Other engines: [engines.md](engines.md) says where the shaders lie. Encrypted entries are named and counted, never opened; what only a runtime dump holds is added from it.
2. **The facts.** `python -I -B mapgame.py facts <game> --engine tw|ue4|cry|div|d3d9 --dump <folder> [--dump <cut packs>] --expect <out>\entries.tsv`: half a minute for Attila's 3,352 shaders. `input.json` says what was read; every `GAP` line, listing failure or parse failure is settled before step 3.
3. **The map.** `python -I -B mapgame.py map <game> --engine <same> --addon <repo>\src\games\<game>`: seconds. Without `--addon` everything needed is missing: the whole port. It is rerun after every change of a table.
4. **The hand sample**: about 40 shaders of all stages with a fixed seed, read from the listings before the map's answers are seen, then compared. A difference is a fault of the tool until a listing proves otherwise. Its result goes into the report.
5. **The planted misses**: rows taken out of a copy of the add-on's tables must come back as missing, all of them.
6. One reader per game then goes through `port_list.md` by hand before anything is coded.

Every game is mapped this way since 2026-12-22 (the state of each: the tool folder's `result.md` and the game's `report.md`). Run step 3 again before you read a map: the tables move. An older "went through the census" doesn't count: that tool was wrong or silent on 17 of 41 hand-read shaders in Attila and 28 of 39 in Tales.

### The needs

`port_list.md` lists them in the port's order. "State" means the draw decides at run time (culling, blending), so the bytes can't.

| Part | Columns |
|---|---|
| Output | `out_tonemap`, `out_lut`, `out_final` (last scene pass before the UI), `out_encode`, `out_video`; [hdr-review-rules.md](hdr-review-rules.md) |
| DLSS, frame generation | `dlss_jitter` (the camera's matrix or an own one), `dlss_depth_pos` (a place rebuilt from depth), `dlss_sizes` (screen place times a size constant), `dlss_mip`, `dlss_game_aa`, `fg_ui` |
| Motion | `mv_world`, `mv_bones`, `mv_instance`, `mv_time`, `mv_texture`, `mv_tess`, `mv_sprite`, `mv_game_prev` (the game computes last frame's place itself: reuse it) |
| Ray scene | `rt_caster`, `rt_cutout` (texture, channel, threshold), `rt_two_sided`, `rt_blend` |
| Shadows | `sh_sun_read`, `sh_local_read`, `sh_caster_pass` |
| Lights | `light_sun`, `light_local`, `light_volume`, `light_sky` |
| What the rays replace | `ao`, `ambient`, `env_reflection` |
| Materials at ray hits | `mat_colour`, `mat_normal`, `mat_surface`, `mat_layers`, `mat_emissive` |
| Path tracing | `pt_primary` (paths start there), `pt_game_layer` (stays the game's own: water, glass, particles, decals, UI, sky) |
| Ray Reconstruction | `rr_guide`, `rr_hole` (lit pixels without a G-buffer write), `rr_skin` |
| The rest | `skin`, `hair`, `fog`, `water`, `post` |

What each part does with its columns: [rt-pt-parts.md](rt-pt-parts.md).

### Rules, whatever tool makes the map

- **A verdict needs a code line; a name is a help.** A name counts only when it is the shader's only possible name (Ryse's packs keep a list of candidates for most), and it makes a shader a screen pass only when its inputs and targets fit. Bytes that contradict a name win.
- **"No" and "can't tell" are two answers.** A need that only a name shows is unknown in a game without names, never no. A stage, format or pack the tool can't read is an error or a named gap, never a 0. An unknown that matters for the port is read by hand.
- **"Few interpolants" doesn't make a screen pass**: terrain, vegetation and shadow-pass shaders look the same. Three or more targets, or a clip at a texture, is never a screen pass.
- **A clip is a cut-out only when a texture decides it.** Clip rectangles, instance fades and dithers are no holes for rays: 1,016 of the 2,256 clipping shaders of Attila are none.
- **Motion is judged on what reaches the position**: a time constant that only scrolls a texture moves no surface.
- **The G-buffer's layout is what feeds each channel**, not the write mask.
- **Covered means the table that does that job names it.** A motion row says nothing about the shader's fog, a table that only counts or logs covers nothing, and a row behind a test switch that is off is open. Attila's covered cells fell from 24,725 to 984 with this rule. Even then "table" is a claim: one patched read is enough for it, so the reader checks each read.
- **The count closes**: packs, dump, records, verdicts, tables: each equals the one before or the difference is named.
- **A result carries the versions it came from** (tool, dump, add-on tree). A report older than one of them is rerun, not read.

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
- What stays a run-time check, never a shader hunt: which setting draws a shader, the draw order, whether the CPU moves an object, sampler states.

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
