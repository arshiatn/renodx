# Measurement and tests

The maintainer's in-game hours are the cost to avoid: every check that can run offline runs before a build reaches them. Total War's own tools and traps are in `tw-port-checklist`'s `testing.md`.

## Rules for every test

- **Nothing for the graphics card runs on the processor.** No WARP or other software drawing in any test, gate, control or reference: the maintainer's rule, no exceptions. A bar written for WARP runs unchanged on the card.
- **Every test has a time limit.** Measure one cell, multiply, state the expected minutes. Over 10 minutes: trim (fewer frames, cells, samples; the bars stay). Over 30 minutes of work: the coordinator's yes first. The hard limit is twice the stated time; at the limit find the cause, don't start it again.
- **Bars before data**, never loosened after it. A bar changed after the results is said so, with the reason, and a reviewer checks that it hides no player risk. An absolute bar on a term the test scene barely lights proves nothing: state how much of that light the scene has.
- **Planted faults**: every test has a control that must fail, on the smallest scene that shows it. A fault that can hang the card (a missing wait or barrier, a freed resource in use, an endless loop, an index past a buffer in a ray shader) is never run on it: count the waits in the log, use the debug layer on a scene that never submits the wrong work, or a state machine in plain C++.
- **A planted fault is caught only by a verdict**: the test's program ends with 1 and names the row. A crash, no memory, no device (2 or 3), a stop or a card reset has judged nothing: repeat once, then write NOT JUDGED. A chain asks for exactly 1, never for "not 0". A fault whose line has moved, or that the compiler threw out, was never planted: check that its text was found and that the bytes changed. An empty run is no catch either (`test/tw_fault_run.ps1`, lands with test_crash_1225).
- **Look at what the scene holds before a row relies on it**: a recorded night had no skin in it, a torch test's view no torch near what it showed, and in another view 149 big fires gave 85 % of the torch light, so a 3 % fault in the small torches would pass (calculated).
- **Two plays are compared only with equal settings and an equal light cache**: write both into the log, and refuse the pair when they differ.
- **Stored results are off** for a release, a merge and a speed test: the store of kept test results could answer green for a red run (a card reset, another tree's files). A red play is first read for "has no memory": features left out are not judged, play it again alone.
- **Prove the test sees what it says**: two noise seeds give different bytes; a judge is run on equal forms and must call them equal; a skipped part fails the run.
- **A run counts** only with a "ready" or "applied" line in a new log. A build that failed to create its pipeline once "passed". No status line at all is a finding: the add-on never asked.
- **4K**: every GPU test runs at 3840 x 2160, self-checks too; a smaller old result is marked so. New kernels start smaller for safety, then run at 4K before they count.
- **RR-on cells first**, at RR preset F; an RR-off failure stays an owned line and blocks no RR-on result.

## Speed

- **The strict gate is an Nsight GPU Trace A/B** on a recorded frame: arms interleaved, the A/A noise beside the difference, clocks unaltered and never mixed inside one gate, the picture checked in the same job. A merge with an open gate waits for it. The lab (`tools/tw/lab/gpu_lab.ps1`) gives a `[G-<date>-<n>]` id. Every GPU number carries its id, or says `(old, no gate)`, `(model, no gate)` or `(pass timer, A/A ±N %)`.
- **GPU Trace takes no D3D11 or D3D9**: the game's own passes are timed by the add-on's pass timer per mark, in the game. Nsight's Frame Debugger doesn't intercept ReShade's `dxgi.dll`; the add-on's frame trace gives the frame instead.
- **Timing runs alone**: no agent's build, test or script beside it. Correctness checks may share the card.
- **Read the number the change moves**: in a CPU-bound view a GPU saving leaves the fps alone, and a CPU saving that turns into waiting means another thread limits the frame. An A/B measures a change only where its code is on the critical path: find the waiting thread first.
- **The harness predicts the direction, not the frame**: CPU wins in the harness have lost in game. Only the bench decides a CPU default.
- **One fixed scene per game** with a scripted camera; candidates as variants beside a named baseline.
- **The whole picture's time decides**, with all chosen settings on together: a mix of settings that each won in its own function came out 1.3 ms slower. Before a long series, one real start of each kind: checks that were tried only on old builds rejected good starts.
- **Profiles are read to their end** before anything is ranked: every module's time by caller, system modules too, samples in no module, inclusive subtrees, who readies the waiting thread. A site found by reading the code is profiled before it is ported: some had 0 samples.
- **CPU profiles** come from the maintainer's elevated tasks (`RenoDX_WPR_1kHz` for a CPU-bound question, `RenoDX_WPR_8kHz`), PresentMon beside them; never elevate another way, never work around a game's protection to attach a tool.
- **Before splitting a kernel**, build variants that drop parts and read time, registers and occupancy. If more occupancy isn't faster, a split can't pay.
- **A cost with no visible change** is checked with the method's debug view before it becomes a default: wrong inputs cost time too.

## Truths

- **Truth before denoiser**: the raw estimator against its reference is judged first, then the picture through RR or NRD.
- **Against the textbook form**, not only against itself: a light picker against every light with its own shadow ray, a bounce against a reference path tracer without screen or cache.
- **A brute-force reference judges only after its own gates**: closed forms (open sky, a plane), a furnace, its samplers against pbrt-v4's or Falcor's on the same numbers; 4 or more replicates, 8 or more seed groups, 30 or more independent units a mask; inputs frozen; a NaN, Inf and negative census on float outputs. The candidate x1.03 and a 1-texel shift must read as biased.
- **Our reference can be wrong on the same surface as our rays**: both once treated leaves wrongly. When the two disagree, probe both.
- **A surprise of one reader is not a finding**: a fresh second reader looks at the source before it is told or coded. Say "calculated" for every number no card or processor has shown.
- **CPU trims are exact by construction** and proven by a switch that compares every reused value with a fresh one, with its control. Engine code: bit-exact against the game's routine over every input.
- **Vanilla exact**: every replaced shader is compared with the game's bytes at neutral settings ([hdr-review-rules.md](hdr-review-rules.md)).
- **Look verdicts** come from pictures off and on in one run, against a reference. Same picture means HDR-FLIP says almost invisible.

## In the game

- **A replacement proven offline still needs its coverage check** before it is a default: the dark-pixel share of the ground and of each caster kind with ours against the game's. R.U.S.E.'s rays passed on all 1,185 shaders and lost every tree's shadow in game.
- **A gate keyed to one trace's resources** holds only for that trace's settings: one trace per AA mode, or per setting that changes the passes.
- **A reader binds the resource and declares the slot**: compare a draw's bound slots with the shader's declarations; bound alone is no reader.
- **A crash only with the mod**: the same action in three starts: vanilla, ReShade only, the full mod. Fresh backups, hashes checked after. Read the crash report and Windows' Application log first. Every crash is root-caused and fixed before the final bench.
- **Test switches** in a game whose DRM relaunches it through Steam: write the `RENODX_TW_*` lines into `renodx_test_hooks.txt` next to the exe (`twattila/test_hooks.hpp`), delete it in the run's `finally`. Don't restart Steam with the variables.
- **Screenshots**: ReShade's key doesn't capture videos; use a window capture to see where menus are, ReShade shots for looks. Settings changed while paused show no change in an effect that needs frames.

## The maintainer's test list

- 10 lines or fewer, the most important first, grouped by scene. The first line is a control: rows off looks like the last version.
- Each line: scene, exact row name and value, what to look for, which file to send. Every Experimental row gets one A/B line naming the decision it drives, with its content on screen.
- Prefer what the build reports itself: "applied" lines, profiles, frame traces.
- Dry-run each line against a page dump of the maintainer's current preset: the row shows, the key exists in this game, every log line the plan relies on exists in the build.
- Never ask what an offline check can show; never repeat an unchanged item. Look at old results before asking for a new test.
