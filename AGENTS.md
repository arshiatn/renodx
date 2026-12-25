# AGENTS: RenoDX repository guidance

This file is the root, always-on guidance for AI coding agents. Keep it short. Put folder-specific rules in nested `AGENTS.md` files only when the subtree needs durable local rules.

## How AGENTS.md is layered

- Root `AGENTS.md` is the shared baseline for the repository.
- Nested `AGENTS.md` files apply to files under their directory; the closest/narrowest file should own conflicts.
- User chat instructions override repository instructions.
- Keep common policy here instead of repeating it in every nested file.
- Use nested files for folder-specific deltas such as shader naming, shared utility API constraints, skill-authoring rules, or per-game exceptions.
- Use workflow skills in `.agents/skills/` for task procedures; do not expand always-on `AGENTS.md` files with long workflow playbooks.

## Scoped guidance

- `.agents/skills/AGENTS.md` - authoring and maintenance rules for project workflow skills.
- `src/games/AGENTS.md` - game mod folders, shader naming, addon targets, and manual verification.
- `src/games/twattila/AGENTS.md` - map of Attila and the shared Total War code, 32-bit-only files, lists every feature is written into.
- `src/mods/AGENTS.md` - shared mod feature modules used by game-specific addons.
- `src/shaders/AGENTS.md` - shared HLSL shader library files.
- `src/utils/AGENTS.md` - shared C++ utility infrastructure and ReShade wrappers.

Nested `AGENTS.md` files require `chat.useNestedAgentsMdFiles` to be enabled in `.vscode/settings.json` for VS Code to load them automatically.

## Workflow skills

Project workflow skills live under `.agents/skills/<name>/SKILL.md`. When a request matches one of these domains, read the matching skill before planning or editing:

- `setup-game-mod-dev` - starting or resuming game mod development, DevKit setup, build targets, links, and baseline verification.
- `swapchain-resource-analysis` - swapchain/output tracing, resource formats, `SwapChainPass`, proxy resources, SDR/HDR output state, and rejecting final-SDR inverse-tonemap approaches.
- `handle-sdr-tonemap-lut` - shader-side tonemap, hard clip, LUT/color-grade, RenoDRT, PsychoV, and HDR bridge work after target signals are proven.
- `analysis-graphing` - dark-theme plots, curve comparisons, hue sweeps, LUT statistics, and other analysis figures.
- `hdr-test-pattern-generation` - deterministic SDR/HDR ramps, charts, sweeps, color bars, and synthetic validation images.
- `bt2020-png-generation` - BT.2020/BT.2100 PQ PNG output, cICP/ICC signaling, and HDR PNG validation.
- `game-port-method` - the engine-neutral port method for any game (Total War, UE4, CryEngine, D3D9): the shader map first, proof levels, the maintainer's rules, NVIDIA's form as the default, the RT and PT parts, measurement, agents and tools, helper and bridge, engine notes, HDR review rules, the HDR-only snapshot release check, one add-on or two.
- `tw-port-checklist` - bringing up a Total War game or porting, reviewing or debugging TW features: bring-up order, per-game facts, RT shadow coverage, AO/GI replacement, render scale and DLSS, helper, frame generation, stability, tests, release, shared `twattila` code.

For human discoverability, `.agents/skills/README.md` summarizes the skills and their handoff boundaries.

## Global rules

- Apply Don't Repeat Yourself logic (DRY) as much as possible.
- Don't create useless single-use functions.
- Keep changes small and scoped to the folder or subsystem requested.
- Before planning, reviewing, creating, or editing RenoDX-authored C++ under
    `src/`, read `docs/CXX_STYLE.md` in full and follow it. A reference to this
    guide in the prompt is not a substitute for loading its contents.
- Rendering and denoising methods (ray tracing, path tracing, ReSTIR, caches, denoisers, DLSS / RR inputs): use the
    official method by default, meaning the NVIDIA SDK's default (RTXDI, RTXPT, SHaRC, NRD, OMM, DLSS / RR guides) or the
    paper's method, and cite it. Use an own method only when no official one exists, or when a measured, reviewed result
    beats it. In that case, ask the maintainer before writing code. A cost or noise estimate alone never justifies an own
    method. Designs and reviews tag own choices `[OURS]` with the reason; a reviewer reports an untagged or unjustified
    own choice as a MUST.

- Do not change global CMake presets, CI workflows, vendored dependencies, or external submodules without explicit approval.
- Prefer existing project abstractions over new framework-style layers.
- For C++ and HLSL, do not extract single-use helpers for local control flow, one-off switches, simple casts, basic field access, or short condition checks.
- Only add helper functions when they are reused, enforce an invariant, name a stable domain concept, hide real complexity, or form a deliberate API boundary.
- Do not introduce named single-use locals that are only passed to the next call or immediately returned; construct the value at the call/return site unless the local is mutated, reused, or materially clarifies the code.
- For C++ parameters, use pointers for modifiable/out values and `const&` for non-modified inputs that should not be copied; avoid non-const references except established callback/API signatures.
- Validate changes with the smallest relevant build target or manual verification path.


