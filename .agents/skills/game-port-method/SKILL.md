---
name: game-port-method
description: "Engine-neutral RenoDX method for porting or bringing up any game add-on (Total War, Unreal Engine 4, CryEngine, D3D9 and others: Expeditions: Rome, Tales of Arise, Ryse, R.U.S.E., Divinity) as one ordered run: shader map of every shipped shader first, family coverage, port each Attila feature with its proof gate, tests, release. Use for: proof levels and the stop rule; the maintainer's rules (game runs, Experimental rows, bug fixes on by default, fault or taste, ours replaces the game's, never dropping a feature, nothing dropped, parity ledger); NVIDIA's form as the default (RTXDI, RTXPT, SHaRC, NRD, RTX Remix, DLSS / RR guides), own forms only as test arms, parked exact forms; the ray tracing and path tracing parts (hybrid or unified, ReSTIR DI / GI / PT, light cache, hit materials, skinned vertices, fires as lights, opacity micromaps, denoiser inputs, Ray Reconstruction, AMD Ray Regeneration, NRD); measurement (Nsight speed gates, 4K, RR-on cells first, references, planted faults, time limits, nothing for the graphics card on the processor); agents and tools (build queue, GPU queue, Bitdefender, worktrees, reviews); the helper process and bridge, device removal, resource clones, the fast draw dispatch; HDR review rules; the shader census and shader_audit.py; the HDR-only snapshot; one add-on or two."
argument-hint: "game, engine and what is being planned, ported or released"
---

# Game Port Method

How the maintainer's ports are planned and checked, whatever the engine. This file holds the order of work and the rules that decide; the details are in the reference files. A rule that holds in a second engine moves here, not into two engine skills.

## Related skills and files

| Need | Use |
|---|---|
| A Total War game: bring-up order, Warscape facts, RT scene, helper internals, release tools | `tw-port-checklist`, on top of this skill |
| A new game folder, build targets, links | `setup-game-mod-dev` |
| Where the output goes, swapchain and proxy state | `swapchain-resource-analysis` |
| Tone mapper and LUT math in a proven pass | `handle-sdr-tonemap-lut` |

| File | Read when |
|---|---|
| [references/shader-census.md](references/shader-census.md) | Steps 1 and 2: where each game keeps its shaders, the shader map (commands, columns, rules), the second map (cuts, motion, patterns), the coverage verdicts, the other whole-dump checks |
| [references/rt-pt-parts.md](references/rt-pt-parts.md) | Planning or porting any ray tracing or path tracing: each part, NVIDIA's form, what it needs from the game, the denoiser's inputs |
| [references/official-way.md](references/official-way.md) | Any design: which form is the default, how to cite it, when an own form is allowed, parked forms, guards |
| [references/measurement.md](references/measurement.md) | Any test, gate, reference, profile or bench, and the maintainer's test list |
| [references/agents-tools.md](references/agents-tools.md) | Working on the maintainer's PC: builds, GPU queue, scratch files, worktrees, reviews, hand-backs |
| [references/helper-bridge.md](references/helper-bridge.md) | The D3D12 helper process, device removal, resource clones, the fast draw dispatch |
| [references/hdr-review-rules.md](references/hdr-review-rules.md) | Before any tone mapper, LUT, bloom, hue, gamma or PsychoV change, any page 1 row or preset |
| [references/engines.md](references/engines.md) | Unreal Engine 4, CryEngine, D3D9, Divinity; where shader sources come from; where the upscaler sits; decompiler traps |
| [references/addon-split.md](references/addon-split.md) | Deciding between one add-on and two |
| [references/hdr-only-snapshot.md](references/hdr-only-snapshot.md) | Releasing any HDR add-on |
| [scripts/shader_audit.py](scripts/shader_audit.py) | Tales of Arise and Expeditions: Rome only (no other game has rules in it: use the shader map): one ledger row per shader with its motion, render-scale and ray-caster verdicts; its core is frozen, a change goes through the coordinator; usage and exit codes at the top of the file, rules in `scripts/audit_rules/` |

Before editing C++, read `AGENTS.md`, `src/games/AGENTS.md` and `docs/CXX_STYLE.md`.

## Before you start

1. `git status`, `git log` and the checklist in `HANDOFF.md`: continue an earlier attempt, don't redo it.
2. A worktree's base: `git merge-base --is-ancestor <atn-mods tip> HEAD`. Worktrees have been cut from `main`.
3. Read the target game's own shader, buffer and code. "Same as game X" needs file and symbol for both games; values, registers, slots, formulas and offsets are never carried over unread.
4. Ask of every feature: does the game already do this? The same effect computed twice is the most common waste.
5. Notes older than about a month were made on old builds: check them against today's code before they decide anything.

## Proof levels for a game fact

| Level | What was seen | What may ship |
|---|---|---|
| A | The pass in a frame trace or capture, and its bytes read | Normally; off by default if it changes the picture when wrong |
| B | In the shader dump with its bytes read, in no trace | Off, Experimental, a line on the test list. A bug fix proven on the bytes ships on (step 2) |
| C | Needs a value or hash nobody has seen | Left out, row hidden, a line on the test list |

A hash goes in only with its proof in the commit message: the shader's name or family, the bytes read, the trace line if any. Where no offline dump exists (a packed cache, protected code), level B means "seen in a runtime dump". A value from an agent's game run is level A only if the run used the maintainer's ini and preset.

**Stop a piece when** a hash isn't in the dump, the fix needs a guessed offset or register, two attempts failed at the same offline check, it has eaten more than twice its size with no green check, or shared code would change another game's behaviour without a parameter. Revert only that piece, hide its row, leave `NOT DONE: what, why, smallest step` in `HANDOFF.md`, go on. With a feature unproven, the game behaves exactly as without it.

## The port in one run

A new game is "port our features from the reference add-on to this game with the skills, in one long go". The reference is Attila 64 for every engine. A step starts only when the one before it has handed over its outputs.

| Step | Inputs | Outputs | Stop or hold when |
|---|---|---|---|
| 1. Shader map | Every shader the game ships, read offline as plain data; the exe | One map (a row per shader and family), one report and one port list per game ([references/shader-census.md](references/shader-census.md)) | A shipped shader without bytes: cut its pack in first. A pack is encrypted or protected: never break it, take a runtime dump (level B) and list what it can't hold |
| 2. Family coverage | The map; the reference add-on's patch rules and tables | Per patch family every shipped variant: covered, fixed (byte proof on the graphics card plus a control that fails) or WON'T GET with proof; the trace list (facts no shader holds) | The bytes can't decide: level C, row hidden, a trace-list line |
| 3. Port each feature | The reference's page dump and parity ledger; steps 1 and 2; [references/rt-pt-parts.md](references/rt-pt-parts.md) for the rays | Every feature behind its proof gate; the ledger with every row HAVE, DONE, NEEDS A TRACE or WON'T GET | The stop rule. The engine lacks what the official form needs: the nearest form, the exact one parked |
| 4. Tests | Steps 2 and 3 | Offline first (byte proofs, the 4K harness, speed gates, RR-on cells first); then one trimmed game batch; the maintainer's test list | An item without a "why only in game" line stays out of the batch. An open speed gate holds the merge |
| 5. Release | The merged, reviewed tree | The HDR-only snapshot check, the engine's release steps, the report per game | A crash not root-caused and fixed. A failed bar goes to the maintainer with its numbers |

**Order inside step 3**: output and tone mapper; stability wiring; AA, jitter and motion vectors; render scale; the complete ray scene; what the rays replace; the denoiser's inputs; everything else. A cheap feature never pulls in a costly one unseen: write down what each row switches on.

**Step 2, every patch family over every shipped variant**:

- The shipped set decides, never the drawn set. `ReShade.log`, DevKit dumps and traces show what one scene at one setting loads: "not in the log" is never a reason to skip a fix, and no game run is planned to find shaders. A hash list that came from a log is a gap list (Attila's forward sun-map readers: 6 in the log's list, 696 more in the packs).
- Every pack is in the set, DLC and effect packs too; mod packs are counted apart. Count from the full census as named sets (the game's, the mod's, both together), never as one loose number.
- Prove the classifier first: its port of each patch rule reproduces the add-on's own logged patch lines on every logged hash.
- Each build of a family (shadow filter, shader model, quality level, MSAA twin) gets its own site and check. Every tone-mapper permutation and every other reader of the lit scene belongs to the upscaler's run point (NVIDIA's place is before the tone mapper).
- A rule that takes the first match in code order is checked on every row, with controls of both kinds read by hand.
- Code that replaces a shader runs before the structural patches see it: a replacement carries the patch's work itself.
- A patch that finds no site says so per hash, or a sentinel turns its feature off. Never an empty patch in silence.
- A miss is a bug: once its check against the variant's bytes passes and its control fails, the fix ships on, level B, with one test line naming the setting that draws it.

## The maintainer's rules

**What ships**

- **Every setting**: players run every shader model, quality level and preset. A permutation the maintainer never draws is fixed and ported too when it can be proven offline. Every RT and PT row offers lower steps for weaker PCs, NVIDIA's own preset values where an SDK has them; the full form is the default.
- **Ours replaces the game's, one method per effect**: AO, GI, reflections, sun shadows. While ours runs, the game's version is skipped or neutral, only the part it replaces, and it returns exactly when ours is off. No double darkening, bounce or reflection. Shadow maps stay for the readers the rays don't shade. Bend adds contact shadows to the maps and is off under ray-traced sun shadows.
- **Look**: keep the developers' look; scale quality, distance, resolution and update rate, not the artists' tuning. No temporal dither on coverage (DLSS smears it). No flicker fix that dims highlights: fix the source.
- **Fault or taste**: a fault is a picture that differs from what the game's own shader, the exact light or the method's source says it must be (a missing caster, light through leaves, a wrong motion vector). Its cause is proven, its test passes, its control fails: it ships on with no Experimental row, also when it changes the look, with the change in numbers. Taste is a choice between two right pictures: an Experimental row, off, for the maintainer's eye. Offline numbers tune a look feature, they never kill it.
- **Defaults**: a faster row with the same picture (bit-exact, or HDR-FLIP almost invisible) goes on and loses "(Experimental)". A row that may lower quality, or costs time, goes to the maintainer with its numbers. RenoDX saves every row, so a new default reaches only players who never saved it: check whether the key has shipped.
- **Auto Thickness on** for GT-VBAO and GT-VBGI in every game and preset, never for Bend. **PsychoV35** is every HDR add-on's Recommended, with the game's own measured `HUE_CLIP_DEFAULT`.
- **No TAA work outside Attila**: the upscalers replace it; their hooks on a game's TAA pass stay.
- **Rows**: short tooltips for players; keys stay when rows move. A row that is right only with another is hidden without it, or every combination a player can set is proven. No per-frame counters or log lines; one-frame traces behind a button.
- **Never drop a feature** without the maintainer: a failed gate or a "drop" verdict is a recommendation with numbers. Off by default is not dropped.
- **Mods that ship shaders** change the hashes: compare their shaders with the game's. Same logic: a twin row in that game's own table, never a utils-wide alias. Changed logic: a port built on the mod's version, with its authors' OK and credit. Check again at each release of the mod.

**How it is decided**

- **NVIDIA's documented form is the default**, whole and from the start; an own form is a test arm beside it and replaces it only on the maintainer's word ([references/official-way.md](references/official-way.md)).
- **Designs before code** for a new feature: source, where it runs, append-only bridge changes, rows and defaults, tests with controls, failure cases, rollback; an independent review before the first commit. Bars are written before any data and never loosened after it. An assumption dry run proves each fact the design relies on, on real output, first.
- **Two ways**: a fix in shared code or a pattern goes to every add-on that carries it. **SHARED STEP**: a piece several games need gets one owner for all, named in every ledger first.
- **Parity ledger**: the new game's ledger lists the reference's whole package, every row and caster HAVE, DONE, NEEDS A TRACE (scene named) or WON'T GET (proof). Before a WON'T GET is written, name the exact blocker with its number and try the route that replaces the blocking input instead of the pass. Non-TW ledgers: `tools/tw/parity/<game>.tsv` or `tools/nontw/<game>/<game>.tsv`; `tw-port-checklist`'s `parity_check.py` reads both.
- **Nothing dropped**: every "not done", "later" or "found" line of a report becomes a `HANDOFF.md` checkbox with an owner in the commit that records the report. Tick a box only when every part it names is done, with its evidence; "superseded" only when the newer one names every part; a revert re-opens its boxes. Check a report against `git log` before briefing from it: it can predate its own fix.

**Game runs, git, licences**

- **Game runs** only when the maintainer allows them, per batch. An item goes in only with a concrete "why only in game" line; timing steps run with no agent at all. Back up `ReShade.ini`, `ReShadePreset.ini`, the game's preferences, replays and saves right before each run, never restore an older copy, compare hashes after. Agents hand back a ready item, they don't start a game themselves.
- **Git**: one commit per item with cause and numbers, pushed to the fork, never upstream; no tags; no Nexus text until asked. Never mix add-ons built before and after an upstream merge in one game folder.
- **Licences**: licence text for anything shipped; no code from mods without a licence. NVIDIA SDK code keeps NVIDIA's notice and is fetched at build time (`build/downloads`) or used as unmodified headers, never committed under the repo's MIT header. Credit every method and mod used.

## Releasing

The HDR-only snapshot check ([references/hdr-only-snapshot.md](references/hdr-only-snapshot.md)), then the engine's release steps (TW: `tw-port-checklist`'s `release.md`), then the report per game: done, not done, what the maintainer tests, what wasn't run. Each bug the maintainer finds in game becomes a row in the right skill file, with the offline check that would have caught it.

## Keeping the skills right

A rule change goes in with the change that made it, a lane's lessons at its merge, and everything is checked against the code once before a round of ports starts. A line that names a file, switch, table or number is checked with a search first. Replace the old line, don't add beside it.
