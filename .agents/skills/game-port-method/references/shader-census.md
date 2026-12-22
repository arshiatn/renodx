# Shader map and family coverage

Steps 1 and 2 of [SKILL.md](../SKILL.md)'s The port in one run. Every port starts here, before any feature: it is read offline from the files the game ships, and a feature built before it misses the permutations no scene drew.

## The shader map

One pass over every shader the game ships gives three files per game:

| File | Holds |
|---|---|
| `map.tsv` | One row per shader and need (motion vectors, jitter, the ray scene, cut-outs, materials at hits, lights, unified path tracing's layers, the denoiser's inputs, skin and hair, tone mapper, output), each yes, no or unknown with the code line that proves it |
| `report.md` | Counts per family and permutation, the add-on's coverage, what stayed unknown |
| `port_list.md` | The port's work in order: what is covered, what is missing, which shaders each missing piece touches |

Rules for the map, whatever tool makes it:

- **A verdict needs a code line, not a name.** Names (`particles`, `fog`, a cbuffer called `camera_VS_PS`) sort the work, the bytes decide. A game without reflection names must get the same families by shape.
- **"No" and "not looked at" are two answers.** Every shader appears for every need; a family that prints nothing for a game is a blind spot until a hand sample says otherwise.
- **A hand sample first**: about 40 shaders a game, all stages, read from the disassembly before the tool's answers are seen, then compared. On 2026-12-22 the older census was wrong or silent on 17 of 41 in Attila and 28 of 39 in Tales, so a game that "went through the census" before that day is mapped again. What it missed: whole families in games without reflection names, and world shaders whose inputs look like a screen pass (Attila's terrain G-buffer among them).
- **Judged and not judged are counted apart**: the report starts with a table family x shaders judged / not judged. A stage or game the tool can't read (no names, DXIL, DX9, an unknown pack format, an entry without bytes) is an error or a "not judged" line, never a 0.
- **"Covered" means the row that does that job**: a hash in a motion table doesn't cover the shader's fog. Coverage is per read: which slot or instruction the row patches.
- **The older census tool is not run on another game** until its check's findings are fixed; on Attila its sun-map, point-light, skin and motion verdicts were confirmed by an independent reader.
- **The count closes**: packs, dump, records, verdicts, the add-on's tables: each equals the one before or the difference is named, with a must-fail control (a dropped pack, a dropped record).
- A change of a table or a classifier reruns the map. One reader per game then checks the misses by hand before anything is coded.

## Step 1: one pass, one record per shader (the census tool)

- **Input**: every shader the game ships, all permutations, read as plain data: its packs or shader caches, or the maintainer's startup dumps (Total War: `bin/cmd_Decompiler-1.3.16/dump_shader_<game>_pack/`, `names.tsv` beside it; the other engines: [engines.md](engines.md)). The compiled bytes are the truth, decompiled text only a help (the decompiler traps in [engines.md](engines.md)). Nothing encrypted or protected is opened.
- **One pass**: each file is read once into one record; every family's classifier then runs on the records. A walk of the dump per family reads the same files once per family, and a family nobody wrote a walk for is never checked.
- **Every pack**: DLC and effect packs too. A shader the game's name list has without bytes is an input gap, cut into the dump before the census counts (Attila's blood pack was missing: 812 pixel shaders).
- **Proof in the record**: each fact names the instruction lines or declarations it came from (`dcl_*`, the constant reads, the sample and store lines), so a classifier's verdict can be re-read without the dump.
- **The classifier proves itself first**: its port of each patch rule reproduces the add-on's own logged patch lines on every logged hash, both kinds (patched and "nothing to patch"); logs are used for that check only.
- **Tool** (the maintainer's `tools/tw/testbin/scratch/coord_1218/shader_census/`; its `method.md` is the long form). CPU only, read only, minutes; at most two `fxc` / `dxc` children. Its records are the map's input; its verdicts are candidates until the rules above hold for the game:
  1. The expected list, every shader the game ships. TW: `python -I -B pack_cut.py <game>\data packs\<game> --have <dump>` reads every `.pack` index, writes `entries.tsv` and `packs.tsv`, and cuts the shaders of shipped packs the dump lacks into `packs\<game>\cso\` (`--mods`: mod packs too). Other engines: the dumper's own listing, at least the dump's `names.tsv`.
  2. `python -I -B census.py <dump> [<more dumps>] --game <key> --expect packs\<game>\entries.tsv` disassembles each file once (`fxc /dumpbin`, `dxc` for DXIL; cached by the bytes' digest) and streams one JSON record per shader; the per-file analyzers that need the bytes (the DLSS lane's) run in the same pass. Its stats name every expected hash without bytes as a GAP, by pack. Bar: the shipped packs' GAP 0; a mod pack's GAP is listed, never silent.
  3. `python -I -B report.py --game <key> --engine tw|ue4|cry|d3d9|generic --addon src\games\<game> [--audit <lane output>]` runs every family on every record and writes `report_<game>.md`, `families_<game>.tsv` (every hit) and `census_<game>.json`; `coverage.py` builds the index of the add-on's tables (twins included). A hand-written `notes_<game>.md` is folded into the report.
  4. Read the report in this order: the shipped-shader check; misses no audit names; each family's misses, grouped by permutation; the add-on recall (which family each add-on table lands in: a table in no family is a classifier's blind spot); same-group shaders without the row (the variants a row-by-row fix leaves out).
  5. Rerun 2 and 3 after every table change (Attila: 31 s census from the cache, 8 s report; Tales' 13,525 shaders: 252 s cold, 45 s warm). The bar per family: miss 0, or each miss written down as not applicable with its reason.
  - A variant input checked against the add-on's tables takes `--rules <add-on key>` on both scripts. Attila's default census has two reports: the shipped packs, and the TDD mod pack (`--game twattila_tdd --rules twattila`).
- **Plug-ins**: a family is a module in `families\` (`KEY`, `TITLE`, `SUBS`, `classify(record, ctx)` returning `(sub, verdict, reason)` with verdicts candidate, unknown, covered, miss or n/a; optional `COVER` per engine naming the add-on tables or rules that cover a sub; optional `prepare`). A per-file analyzer that needs the bytes registers in `census.py` and writes `record.x.<name>`. A lane's own classifier plugs in unchanged (the RT and DLSS audits' do). A table built with twins needs its twins in the coverage index, in `coverage.py` and in any lane's own table parser.

## What a record holds

One JSON record per shader (`census.py`'s `census-2` form); the families read only these records.

| Field | Holds |
|---|---|
| `hash`, `target`, `stage`, `model`, `sha`, `size`, `crc_ok` | Identity: the CRC32 hash, the shader target, the bytes' digest, whether the file's CRC matches its name |
| `names` | Per name the game gives it (TW `names.tsv`): pack, fxc name, source, entry, shader model, the sun method, shadows and point-shadow keys, defines, dead (overridden by a later pack): the permutation keys a setting selects |
| `origin`, `index_res` | The file the dumper took it from (a pack, or a DLL), the resource names the dumper read from the bytes |
| `bindings`, `cbuffers`, `cb_slots` | Every bound resource (name, type, format, dimension, slot, count); every constant buffer's variables with offset, size and use; slots, sizes, declared registers, indexing |
| `inputs`, `outputs` | Signatures with masks, registers, system values and use |
| `decls`, `code` | The declarations and every instruction with its line number: the proof a verdict cites |
| `f` | Features read from the code (samples, discards, comparisons, `SV_Position` use, and the rest the families need) |
| `x` | The per-file analyzers' outputs (the DLSS lane's record: camera registers, textures by slot and coordinate class, the `SV_Position` slice, animation reasons) |

## The families (`families\*.py`)

Each family's subs name what a port needs from a shader; together they cover unified path tracing, the other RT and PT rows, Ray Reconstruction, DLSS and frame generation, AO, GI, SSR, SSS and the RenoDX core.

| Family | Subs |
|---|---|
| a. Core | Tone mapper (every permutation, MSAA too), LUT build and apply, exposure, final composite, output encode, UI, video ([hdr-review-rules.md](hdr-review-rules.md)) |
| b. DLSS, DLAA, frame generation | Render-scale reads (the structural sites, region and whole rows, sizes of a shader's own), replaced shaders' reads, the tone-mapper hook per permutation, jitter (camera against own matrices), motion (animation reasons, per-instance matrix layouts against the motion table, GS and DS paths), full-depth sprites, virtual-texture feedback LOD, the game's AA, depth, velocity, position from depth (inverse matrices carry the jitter) |
| c. RR guides | G-buffer writers and their layout (per-target masks), odd layouts, layout readers, guide holes (forward, blended, particles, water), the reflection pass (specular hit distance, specular motion) |
| d. RT shadows | Sun-map readers in every build (gather 5.0, gather 4.1, fetch4, pcf, software) and every pass (deferred, forward, water, OIT), point lights and their shadow maps, other comparison reads, caster VS (the ray scene's rows), shadow-pass VS, point-shadow GS, cut-out PS (the rays' alpha test); Bend uses the same sites |
| e. AO, GI, ambient | The game's AO producer and every AO reader, the ambient cube (the ambient patch, path-traced ambient), environment-cube specular, SSR and its blur chain, the skin model, contact shadows |
| f. Unified PT and RT inputs | G-buffer layout, materials, emitters, sun, point and sky lights, alpha-tested geometry (opacity micromaps), skinned, animated and instanced VS, tessellation, particles, water, transparency, decals, fog (fog of war is no medium) |
| g. Other post | Bloom chain, depth of field, motion blur, sharpening, lens flare and vignette, distortion, blurs (unclipped in HDR) |

**A new game**: the census and a report with `--engine` and no add-on: every family's candidates are the port's work list, by permutation group. Port in family order a to g (the core first: every other family hangs off the tone mapper's point); each new add-on table becomes its family's `COVER` entry for the engine; rerun until misses are 0 or written down. A game whose shaders carry no reflection names (Tales of Arise: tone mapper 20 of 20 and LUT 5 of 5 found by shape, AO 0 of 12, sun shadow 0 of 1) seeds each family with known rows (the port's, or the engine's), then lists the same-shape shaders; each is read before it gets a row. What bytes can't say stays a run-time check, never a shader hunt: which setting draws a shader, draw order, whether the CPU moves an object, sampler states.

## Step 2: coverage verdicts

Each patch family's rule runs over every record of its family, and each shader gets one verdict:

| Verdict | Means | Next |
|---|---|---|
| Covered | The add-on's table holds it and its rule fits its bytes | None |
| Missed | Its family's rule misses it, or fits it wrong | A bug: fix it, test it on the card against its bytes with a control that fails, ship it on |
| Not this family | The classifier proves it out of the family | None |
| Needs a run-time fact | The bytes can't decide (a pass order, a resource handle, a value only set at run time) | Level C, row hidden, a trace-list line for the one batch |
| WON'T GET | Proven out of reach | Its proof in the parity ledger, after the second look |

- A rule's verdicts get controls of both kinds read by hand: rows it gets right and rows it misses.
- A patch that finds no site logs it per hash, or a sentinel turns its feature off: never an empty patch in silence.
- A first-match site rule (the first read of a constant in code order) is checked against every row: the order differs between permutations.
- Each build of a family (shadow filter, shader model) needs its own site; a structural match at pipeline create also reaches packs the dump lacks (mods, DLC), and the census still proves each site.

## What unified PT, RR and the other RT work take from these records

- The sun term and the ambient cube a path tracer replaces are constants of the sun draws (direction, colour, the six cube colours), read from their records; the shadow map's constants and its atlas by build sit beside them.
- Who keeps the game's light: Attila's forward and alpha passes (1,019 read the sun map) are never the deferred sun draw. A path tracer that replaces the sun and ambient in the deferred pass handles these too, or they keep the game's light beside ours.
- The G-buffer targets every sun draw binds, and each channel's decode in its code, are the guides' and the hit materials' source.
- Each unit G-buffer PS's discard source (the diffuse alpha at a fixed cut against a dissolve fade on an interpolant) is the alpha-test input for any-hit and opacity micromaps.
- MSAA builds get no rays by design (Attila traces none with the game's MSAA on): their rows are "not this family" in the ray families, not gaps, and stay rows to check in family a.
- Motion vectors, depth and roughness for RR and DLSS come from the DLSS family's records.

## Older whole-dump checks

The census's families supersede these per-family walks; they stay as cross-checks, and a family's census verdicts agree with them before the walk is retired.

| Family | Check |
|---|---|
| Motion vectors, render scale, RT casters (any engine) | [../scripts/shader_audit.py](../scripts/shader_audit.py): one ledger row per shader with its mv, scale and rt verdicts |
| Render scale (TW) | `tw-port-checklist`'s `scale_census.py` over the whole dump, plus the overlay classes it can't see |
| RT casters (TW) | `tw-port-checklist`'s `caster_census.py --whole-dump` |
| Replaced shaders' constants (TW) | `tw-port-checklist`'s `cb_audit.py` |
