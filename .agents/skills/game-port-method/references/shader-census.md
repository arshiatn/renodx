# Shader census and family coverage

Steps 1 and 2 of `SKILL.md`'s The port in one run. Every port starts here, before any feature: the census is read offline from the files the game ships, so it needs no game run, and a feature built before it misses the permutations no scene drew.

## Step 1: one pass, one record per shader

- **Input**: every shader the game ships, all permutations, read as plain data: its packs or shader caches, or the maintainer's startup dumps (Total War: `bin/cmd_Decompiler-1.3.16/dump_shader_<game>_pack/`, `names.tsv` beside it; the other engines: [engines.md](engines.md)). The compiled bytes are the truth, decompiled text only a help (the decompiler traps in [engines.md](engines.md)). Nothing encrypted or protected is opened.
- **One pass**: each file is read once into one record; every family's classifier then runs on the records. A walk of the dump per family reads the same files once per family, and a family nobody wrote a walk for is never checked.
- **Every pack**: DLC and effect packs too. A shader the game's name list has without bytes is an input gap, cut into the dump before the census counts (Attila's blood pack was missing: 812 pixel shaders).
- **Proof in the record**: each fact names the instruction lines or declarations it came from (`dcl_*`, the constant reads, the sample and store lines), so a classifier's verdict can be re-read without the dump.
- **The classifier proves itself first**: its port of each patch rule reproduces the add-on's own logged patch lines on every logged hash, both kinds (patched and "nothing to patch"); logs are used for that check only.
- **Tool** (the maintainer's `tools/tw/testbin/scratch/coord_1218/shader_census/`, R-2034; its `method.md` is the long form). CPU only, read only, minutes; at most two `fxc` / `dxc` children:
  1. The expected list, every shader the game ships. TW: `python -I -B pack_cut.py <game>\data packs\<game> --have <dump>` reads every `.pack` index, writes `entries.tsv` and `packs.tsv`, and cuts the shaders of shipped packs the dump lacks into `packs\<game>\cso\` (`--mods`: mod packs too). Other engines: the dumper's own listing, at least the dump's `names.tsv`.
  2. `python -I -B census.py <dump> [<more dumps>] --game <key> --expect packs\<game>\entries.tsv` disassembles each file once (`fxc /dumpbin`, `dxc` for DXIL; cached by the bytes' digest) and streams one JSON record per shader; the per-file analyzers that need the bytes (the DLSS lane's) run in the same pass. Its stats name every expected hash without bytes as a GAP, by pack. Bar: the shipped packs' GAP 0; a mod pack's GAP is listed, never silent.
  3. `python -I -B report.py --game <key> --engine tw|ue4|cry|d3d9|generic --addon src\games\<game> [--audit <lane output>]` runs every family on every record and writes `report_<game>.md`, `families_<game>.tsv` (every hit) and `census_<game>.json`; `coverage.py` builds the index of the add-on's tables (twins included). A hand-written `notes_<game>.md` is folded into the report.
  4. Read the report in this order: the shipped-shader check; misses no audit names; each family's misses, grouped by permutation; the add-on recall (which family each add-on table lands in: a table in no family is a classifier's blind spot); same-group shaders without the row (the variants a row-by-row fix leaves out).
  5. Rerun 2 and 3 after every table change (Attila: 31 s census from the cache, 8 s report; Tales' 13,525 shaders: 252 s cold, 45 s warm). The bar per family: miss 0, or each miss written down as not applicable with its reason.
  - A variant input checked against the add-on's tables takes `--rules <add-on key>` on both scripts. Attila's default census has two reports: the shipped packs, and the TDD mod pack (`--game twattila_tdd --rules twattila`).
- **Plug-ins**: a family is a module in `families\` (`KEY`, `TITLE`, `SUBS`, `classify(record, ctx)` returning `(sub, verdict, reason)` with verdicts candidate, unknown, covered, miss or n/a; optional `COVER` per engine naming the add-on tables or rules that cover a sub; optional `prepare`). A per-file analyzer that needs the bytes registers in `census.py` and writes `record.x.<name>`. A lane's own classifier plugs in unchanged (the RT and DLSS audits' do). A table built with twins needs its twins in the coverage index, in `coverage.py` and in any lane's own table parser.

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
| Tales of Arise | 48,621 | the plain entries of the `pakchunk` files (46,688); the encrypted entries stay closed, their 1,933 come from a runtime dump, so this set can not be proven whole |
| Expeditions: Rome | 54,717 | `pakchunk0*.pak` |
| Divinity: Original Sin EE, 2 DE | 3,184, 7,187 | `Data\Materials.pak`, `EngineShaders.pak`, `Patch*.pak` (`.bshd`) |
| R.U.S.E. | 1,803 | `Data\PC\190852\ZZ_Win.dat` (`.shc`) |

A shader that is "missing" in a report is one the add-on's tables do not name; the bytes are there.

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

Each patch family's rule runs over every record of its family, and each shader gets one verdict:

| Verdict | Means | Next |
|---|---|---|
| Covered | The add-on's table holds it and its rule fits its bytes | None |
| Missed | Its family's rule misses it, or fits it wrong | A bug: fix it, WARP against its bytes with a control that fails, ship with the family's row |
| Not this family | The classifier proves it out of the family | None |
| Needs a run-time fact | The bytes can't decide (a pass order, a resource handle, a value only set at run time) | Level C, row hidden, a trace-list line for the one batch |
| WON'T GET | Proven out of reach | Its proof in the parity ledger, after the second look |

- A rule's verdicts get controls of both kinds read by hand: rows it gets right and rows it misses.
- A patch that finds no site logs it per hash, or a sentinel turns its feature off: never an empty patch in silence.
- A first-match site rule (the first read of a constant in code order) is checked against every row: the order differs between permutations.
- Each build of a family (shadow filter, shader model) needs its own site; a structural match at pipeline create also reaches packs the dump lacks (mods, DLC), and the census still proves each site.

## What the first every-shader audits found (Attila 64, 2026-12-18)

2,540 shaders, one record each, two families' classifiers. None of the gaps was in a log; each is a plan row with a WARP bar written before data.

| Family | Gaps |
|---|---|
| DLSS and render scale | Two tone-mapper permutations without the upscaler's run point; a virtual-texture page touch with a size of its own (wrong pages and a coarser mip below 100%); the sun disc's own matrices (no jitter); GPU-simulated particles and two per-instance-matrix meshes without motion. Clean: 218 structural sites, 60 replacements, every region row |
| RT shadows and lighting | 696 forward sun-map readers outside a log-made list (lit everywhere under ray-traced shadows); 4 shadowless sun builds with no shadow site (no ray shadow with the game's shadows off); 3 cloth cut-outs; the missing blood pack. Clean: 40 shadowed sun draws, point lights, fog, AO readers, SSR |
| Ambient | 4 sun draws whose first ambient read is the sky sheen, and 12 whose site the patch skipped silently (also in Rome II and Thrones) |

## What unified PT, RR and the other RT work take from these records

- The sun term and the ambient cube a path tracer replaces are constants of the sun draws (direction, colour, the six cube colours), read from their records; the shadow map's constants and its atlas by build sit beside them.
- Who keeps the game's light: Attila's forward and alpha passes (1,393 read the ambient cube, 696 the sun map) are never the deferred sun draw. A path tracer that replaces the sun and ambient in the deferred pass handles these too, or they keep the game's light beside ours.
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
