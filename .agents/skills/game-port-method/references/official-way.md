# The official way first

Every technique, not only ray tracing: NVIDIA's guides, SDKs and samples for RT, DLSS, RR and FG; AMD's and Intel's for FSR and XeSS; Microsoft's specs; the paper or its author's code for AO, GI, SSS and the rest. Root `AGENTS.md` holds the rule; this file says how it is applied.

## Which form is the default

- Where NVIDIA's form and ours are both possible, NVIDIA's ships on. Ours is built beside it as a test arm, measured, and replaces it only on the maintainer's word.
- The full form from the start. "Cheaper to build", "simpler", "safer" or an estimate is no reason for a partial one (camera-only motion where the official form takes each object's).
- Source order: the SDK's default; the paper's own code; without code its equations, each cited by number. RTX Remix's source where no SDK covers the case, or where it handles a game's case the SDK samples don't have (a draw stream without object ids, flat hair cards, a scene kept from the last frame). Where two NVIDIA sources differ, show both with data, say which is which, and let the maintainer pick (Attila's light cache is read by RTX Remix's gate, RTXPT's is the measured arm).
- Read NVIDIA's source whole, from the files on the PC (`tools/nvsdk`), never from a web summary; not there: clone it from NVIDIA's own GitHub or write "not read". Look for every mode NVIDIA has for the case, not only the sample's default. Say of each number whether it is a default, a limit, a starting value or advice.
- NVIDIA's samples have faults too: one that a test proves is reported upstream, and our build carries the corrected line with the report named.
- An official method that costs about 0.01 ms goes in without a second ask, its cost in the report.
- When an official form fails one of our bars, suspect the bar first: its form, units and noise floor.

## Citing and deviating

- Tags in designs, reviews and code: `[NV: file:line or section]`, `[REF: source]`, `[OURS: reason]`.
- An own part answers one sentence: "NVIDIA does X (file:line). Exactly X can't be done here because Y." Y is a code line, a trait of the game or a measurement. No Y: build X. A missing or weak Y is a MUST for the reviewer, who opens the cited source and checks the block against it.
- `[OURS]` needs the maintainer before code. "Inspired by X" is not X: a method that reads another output from X's estimator is our own, with its own proof.
- Before a part is called ours, a second person searches for it, in RTX Remix, RTXPT, Falcor, the NVIDIA samples and the older papers: many of our "own" parts turned out to be published, often under another name (a frame number instead of a clear stands in RTX Remix's light reservoirs). Write down where was searched. The maintainer's register gives each own part one number.
- Take a published pair whole. A half from one form and a half from another (one sample's turn with another's weight) is our own form, needs a ruling and often loses light.
- For every form taken over: a table of all its inputs, starts and units against the original's caller, not only its function. A right function with a wrong input was the most common find of the late December reviews.
- A design that builds on a paper or an SDK carries a fidelity table: each claim used, where it lives in our code, how a build proves it is compiled in (a DXIL count, a define check: NVIDIA's own samples shipped a bias correction that no define had switched on), the test that fails if it breaks, each deviation marked chosen or bug.
- Each estimator block in the code carries its source comment, each departure a comment saying what differs and why.
- Data the GPU consumes but the CPU makes is a red flag: acceleration structures, micromap bakes, light lists, culling, per-pixel loops. The official GPU way unless a measurement beats it. Bit-exactness with an old path is no reason by itself.

## Park the exact form

When a design takes a nearest form because the engine lacks what the official form needs, the exact form goes into the plan as a PARKED box for the other games: the form with its cites, why this game can't, and the per-game question "does this engine have X? then the exact form, no own code". Cases so far:

| Exact form | Why Attila can't | Ask of the next engine |
|---|---|---|
| A light's identity across frames by its object (RTXDI FullSample `PrepareLightsPass.cpp`) | Every light is submitted again by value each frame; its key is its own place in memory | Does it keep light objects? |
| A skinned instance's last frame by its object | Soldiers are rows of a ring the game rewrites each frame; found by the engine's own soldier number, else by place as RTX Remix does | Does a draw carry an object or an instance id? |
| Ray passes on the game's own textures in one frame (ping-pong surfaces, 3D froxels, direct vertex reads) | A D3D11 game: 2D shared textures, copies and pools ([helper-bridge.md](helper-bridge.md)) | Is it native D3D12? |

## Guards

Fix a fault at its source; a guard, clamp, skip or special case is a deviation whose commit names the root cause and why it is guarded. A guard around our own bug, or one whose cause is unknown, is a bug to rework, with a box to find the cause. A guard against a crash, hang, NaN or Inf stays after its cause is fixed, if it is inert in normal frames: byte-identical output with and without it, no measurable time, and a one-frame trace that shows when it fires. A clamp works in the units of what it guards: before adding one, write the largest value an unbiased sample can carry. Before keeping a fix to someone else's code (Bend, FidelityFX SSSR, RTXDI), show that the original is wrong, not that our inputs differ from what it expects.
