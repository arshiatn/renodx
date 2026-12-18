# Shader census and family coverage

Steps 1 and 2 of `SKILL.md`'s The port in one run. Every port starts here, before any feature: the census is read offline from the files the game ships, so it needs no game run, and a feature built before it misses the permutations no scene drew.

## Step 1: one pass, one record per shader

- **Input**: every shader the game ships, all permutations, read as plain data: its packs or shader caches, or the maintainer's startup dumps (Total War: `bin/cmd_Decompiler-1.3.16/dump_shader_<game>_pack/`, `names.tsv` beside it; the other engines: [engines.md](engines.md)). The compiled bytes are the truth, decompiled text only a help (the decompiler traps in [engines.md](engines.md)). Nothing encrypted or protected is opened.
- **One pass**: each file is read once into one record; every family's classifier then runs on the records. A walk of the dump per family reads the same files once per family, and a family nobody wrote a walk for is never checked.
- **Proof in the record**: each fact names the instruction lines or declarations it came from (`dcl_*`, the constant reads, the sample and store lines), so a classifier's verdict can be re-read without the dump.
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

## Whole-dump checks that exist today

| Family | Check |
|---|---|
| Motion vectors, render scale, RT casters (any engine) | [../scripts/shader_audit.py](../scripts/shader_audit.py): one ledger row per shader with its mv, scale and rt verdicts |
| Render scale (TW) | `tw-port-checklist`'s `scale_census.py` over the whole dump, plus the overlay classes it can't see |
| RT casters (TW) | `tw-port-checklist`'s `caster_census.py --whole-dump` |
| Replaced shaders' constants (TW) | `tw-port-checklist`'s `cb_audit.py` |

The other families (the sun draws' shadow and ambient sites, AO readers, SSR, SSS, water, fog, particles, the core) have no whole-dump check yet: each is scanned by its own script over every row of its table and every shader of its family in the dump, until the census holds its classifier.
