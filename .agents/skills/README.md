# RenoDX Workflow Skills

This folder contains project-local workflow skills for AI agents and contributors. Skills are on-demand procedures: use them when a task matches their domain instead of putting every workflow detail in always-on instructions.

RenoDX keeps shared workflow skills under `.agents/skills/` for the tool-neutral Agent Skills convention.

Default RenoDX mod behavior should be neutral: preserve the vanilla/original SDR art direction and extend its proven pipeline limits into HDR. Default settings should match the original look as closely as practical; visual augmentation belongs in explicit sliders or presets such as `HDR Look`, not in the baseline. Do not assume HDR means more contrast, more saturation, or a new look.

## How to use

- Agents: match the request to the table below, read the relevant `SKILL.md`, then follow its boundaries and handoffs.
- Users: mention the skill name or trigger terms in chat when you want a specific RenoDX workflow.
- Keep `AGENTS.md` for always-on repository rules; keep skills for specialized multi-step work.

## Skill index

| Skill | Use when | Handoff boundary |
|---|---|---|
| `setup-game-mod-dev` | Starting or resuming a game mod, setting up DevKit, configuring build targets, linking into a game folder, or creating baseline verification. | Hand off to `swapchain-resource-analysis` for resource/output proof and to `handle-sdr-tonemap-lut` for proven shader math. |
| `swapchain-resource-analysis` | Tracing final output, swapchain formats, render resources, `SwapChainPass`, proxy resources, SDR/HDR toggles, or proving whether scene HDR data still exists. | Hand off to `setup-game-mod-dev` for addon wiring/builds and to `handle-sdr-tonemap-lut` after the shader-side target signal is proven. |
| `handle-sdr-tonemap-lut` | Editing shader-side tonemap, hard clip, LUT/color grade, RenoDRT, vanilla/0 `ToneMapPass`, Preset Off vanilla reset, PsychoV, gamut compression, hue/saturation clip emulation, or HDR bridge logic after upstream signals are known. | Hand off to `swapchain-resource-analysis` if the target pass/resource or source signal is not proven. |
| `analysis-graphing` | Creating dark-theme plots, curve comparisons, hue sweeps, gamut comparisons, LUT statistics, or image diagnostic panels. | Hand off to `hdr-test-pattern-generation` for source pattern generation and to `bt2020-png-generation` for final HDR PNG output. |
| `hdr-test-pattern-generation` | Generating deterministic SDR/HDR ramps, charts, sweeps, color bars, checkerboards, gamut stress images, or validation sources. | Hand off to `analysis-graphing` for plotting results and to `bt2020-png-generation` for PQ PNG encoding/signaling. |
| `bt2020-png-generation` | Producing or validating BT.2020/BT.2100 PQ PNGs, cICP chunks, ICC/cicpTag behavior, or HDR PNG artifacts from analysis data. | Hand off to `hdr-test-pattern-generation` for synthetic sources and to `analysis-graphing` for plots. |
| `game-port-method` | Planning, porting or releasing any game add-on in any engine (Total War, Unreal Engine 4, CryEngine, D3D9, Divinity) as one ordered run: the shader map of every shipped shader (`references/shader-census.md`: one row a shader, one column a need, a port list; it replaces the older census), family coverage, each Attila feature behind its proof gate, tests, release, with inputs, outputs and stop rules per step. Proof levels and the maintainer's rules (every setting, ours replaces the game's, fault or taste, defaults, game runs, nothing dropped, parity ledger, licences) in `SKILL.md`; NVIDIA's form as the default, how to cite it, own forms as test arms, parked exact forms in `references/official-way.md`; every ray tracing and path tracing part, what it needs from the game and the denoiser's inputs in `references/rt-pt-parts.md`; tests, speed gates, references, time limits and the maintainer's test list in `references/measurement.md`; builds, the GPU queue, scratch files, worktrees and reviews in `references/agents-tools.md`; the helper process, device removal, resource clones and the fast draw dispatch in `references/helper-bridge.md`; engine notes and decompiler traps in `references/engines.md`; HDR review rules, page 1 and presets in `references/hdr-review-rules.md`; the HDR-only release check in `references/hdr-only-snapshot.md`; one add-on or two in `references/addon-split.md`. `scripts/shader_audit.py` has rules for Tales of Arise and Expeditions: Rome only. | Hand off to `tw-port-checklist` for Total War facts and tools, to `setup-game-mod-dev` for a new folder, to `swapchain-resource-analysis` and `handle-sdr-tonemap-lut` for output and tone mapper work. |
| `tw-port-checklist` | Bringing up a new or older Total War game, or porting, reviewing or debugging a TW feature between add-ons in either direction: the port in one run in its TW form (the shader map of the packs, every patch family with the tables it keys on, Attila 64's features behind their gates, tests, release), the bring-up order and the Attila rows that still wait for their port, per-game facts, RT shadow coverage, replacing the game's AO, GI and shadow maps without double work, render scale, the upscaler before the tone mapper, DLSS, Ray Reconstruction's guides, motion vectors, SSS, particles, water, fog, HDR output, the helper, frame generation and Reflex, stability, offline tests (the reference build, the frame recorder, the GPU lab), test switches, game runs and release. One reference file per area, plus the cross-checks `scale_census.py`, `caster_census.py`, `cb_audit.py`, `scan_register.py`, `static_checks.py` and `parity_check.py`. | Builds on `game-port-method` (read it first). Hand off to `setup-game-mod-dev` for a new game folder, to `swapchain-resource-analysis` for output proof and to `handle-sdr-tonemap-lut` for tone mapper math. |

## Maintenance notes

- The `description` field in each `SKILL.md` is the discovery surface. Put important trigger phrases there.
- Skill folders may include referenced templates, snippets, scripts, and resources; link them from `SKILL.md` so agents can load them when needed.
- Keep overlapping skills connected by explicit handoff text instead of copying the same procedure into multiple files.
- Keep examples tied to stable RenoDX concepts or committed project patterns.
- Validate changed Markdown files before committing.
