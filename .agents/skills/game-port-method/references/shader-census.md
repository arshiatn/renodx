# Shader census and family coverage

Steps 1 and 2 of `SKILL.md`'s The port in one run. Every port starts here, before any feature: the census is read offline from the files the game ships, so it needs no game run, and a feature built before it misses the permutations no scene drew.

## Step 1: one pass, one record per shader

- **Input**: every shader the game ships, all permutations, read as plain data: its packs or shader caches, or the maintainer's startup dumps (Total War: `bin/cmd_Decompiler-1.3.16/dump_shader_<game>_pack/`, `names.tsv` beside it; the other engines: [engines.md](engines.md)). The compiled bytes are the truth, decompiled text only a help (the decompiler traps in [engines.md](engines.md)). Nothing encrypted or protected is opened.
- **One pass**: each file is read once into one record; every family's classifier then runs on the records. A walk of the dump per family reads the same files once per family, and a family nobody wrote a walk for is never checked.
- **Every pack**: DLC and effect packs too. A shader the game's name list has without bytes is an input gap, cut into the dump before the census counts (Attila's blood pack was missing: 812 pixel shaders).
- **Proof in the record**: each fact names the instruction lines or declarations it came from (`dcl_*`, the constant reads, the sample and store lines), so a classifier's verdict can be re-read without the dump.
- **The classifier proves itself first**: its port of each patch rule reproduces the add-on's own logged patch lines on every logged hash, both kinds (patched and "nothing to patch"); logs are used for that check only.
- **Tool**: the shared census (one record per shader, a classifier per family) is being built for every port (R-2034); until it lands, the whole-dump checks below stand in for their families.

## What a record holds

A record carries what every feature of the reference add-on needs from a shader: unified path tracing, the other RT and PT rows, Ray Reconstruction, DLSS and frame generation, AO, GI, SSR, SSS and the RenoDX core.

| Group | Facts | Features that read them |
|---|---|---|
| Identity | Hash, stage, shader model, pack and source name; its permutation keys (shadow filter, shadows on or off, quality, MSAA twin, lower-detail build, shader model level) and the game setting that selects each | Every family; Every setting |
| Bindings | Constant buffer slots and the constants read (camera, viewport and texel sizes, jitter, light constants); texture, buffer, UAV and sampler slots by declaration; outputs; `SV_Position` use; discard and clip | Render scale, DLSS, reader censuses (bound is not read: a reader declares the slot) |
| G-buffer | The targets it writes or reads and their encodings: normal, albedo, roughness, metalness, material bits, depth | Path tracing, RT GI, AO and reflections, RR guides, light bounce |
| Materials | Material parameters, emissive terms, specular and sheen terms | Emissive lights, hit materials, RR guides |
| Lights | The lights it consumes: point and spot lights with their falloff kind, the sun with its shadow-map reads, the sky or ambient cube with each read's direction (at the normal or at the reflection) | Ray-traced and path-traced direct light, sun shadows, ambient patches, light identity |
| Geometry | VS family (skinned with its bones, instanced streams, rigid, trees, leaves, grass, far cards, terrain and its GS, cloth, ropes), alpha-tested PS with the alpha's source, dissolve and dither | The ray scene's capture (BLAS), cut-outs, opacity micromaps |
| Effects | Particles, smoke, fire, water, transparency, decals, fog | Smoke and particles under the rays, water, fog light |
| Motion | Velocity writes, previous-frame transforms | DLSS, frame generation and RR motion vectors |
| Screen space | AO, SSR, contact shadows, every read whose uv or position depends on the render scale | AO readers, SSR, Bend, render scale |
| RenoDX core | Tone mapper, LUT, bloom, output encode, UI | HDR ([hdr-review-rules.md](hdr-review-rules.md)) |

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
- MSAA builds get no rays by design: their rows are "not this family", not gaps.
- Motion vectors, depth and roughness for RR and DLSS come from the DLSS family's records.

## Whole-dump checks that exist today

| Family | Check |
|---|---|
| Motion vectors, render scale, RT casters (any engine) | [../scripts/shader_audit.py](../scripts/shader_audit.py): one ledger row per shader with its mv, scale and rt verdicts |
| Render scale (TW) | `tw-port-checklist`'s `scale_census.py` over the whole dump, plus the overlay classes it can't see |
| RT casters (TW) | `tw-port-checklist`'s `caster_census.py --whole-dump` |
| Replaced shaders' constants (TW) | `tw-port-checklist`'s `cb_audit.py` |

The other families (the sun draws' shadow and ambient sites, AO readers, SSR, SSS, water, fog, particles, the core) have no whole-dump check yet: each is scanned by its own script over every row of its table and every shader of its family in the dump, until the census holds its classifier.
