# Agents and tools on the maintainer's PC

Tools live in the maintainer's `tools/tw`, outside the repo: ask for its path. A round's own brief (agent count, models, effort, build cap, windows) wins over this file: those change by the day.

## Files and antivirus

- Test exes, scratch scripts, logs and big outputs go under `tools/tw/testbin/scratch/<lane>/`, one folder a lane, nowhere else (Bitdefender watches the rest). Nothing downloaded goes there.
- Never print a script's text through a shell; read it with the Read tool. Diffs of scripts: `git diff --stat`, then Read.
- No `-EncodedCommand`, no hidden `cmd /c powershell`, no process started through WMI from Python, no renaming or packing a file to get past a scan. Something blocked or quarantined: stop that path, report it, never retry around it. A refused command is not done with another tool either.
- Python: `python -I <file.py>`, never a lone dash (it waits forever). Patch scripts are files written with the Write tool: shell heredocs collapse backslashes, and a raw line break in a tooltip literal once broke every add-on that includes `rt_scene.hpp`.
- No recursive delete without the maintainer's yes. Never delete reference runs, Nsight traces or recordings; old run folders are links to read-only masters, so write into a new folder.

## Builds

- Every build runs inside the build queue: `python -I -B tools/tw/lab/build_lock.py run -- <command>`. It lets 8 run at once: measured, more finish fewer an hour. It has its own memory guard, and a running build is never stopped for memory.
- Never hold a build slot while waiting for the card. One add-on build per finished state, not per commit; a compile check of one file is `clang-cl -fsyntax-only`, inside the queue too.
- Read a build's last lines before writing "exit 0" anywhere. End a hung build at once: it blocks the queue.
- The queue's last line "exit 0" is the queue's own. Read the program's line, by its name; a compile check can end with 0 and hold a FAIL in its text, and an exit code that is a multiple of 256 reads as 0 in Bash.
- Paths over 260 letters fail in the compiler and in git: name a test tree with 7 letters or fewer. `clang-cl` wants `--target` before `--`.
- A detached Bash needs its PATH set in the script. A stopped chain leaves lock folders and half-made outputs: the next start clears its own, by name. Time limits start when the ticket is held, not when it is asked for.
- A release, a merge and a speed test build without any build cache.
- Start scripts with `powershell -NoProfile -ExecutionPolicy Bypass -File <script>`; the script writes its own log.

## The graphics card

- One queue: `tools/tw/lab/gpu_lock.py` or `GpuLock.psm1`. Everything untimed is a shared ticket that declares its measured video memory and RAM; exclusive is for timing and for the first run of code that could hang or that frees card resources. An undeclared job blocks the card.
- One ticket a question, about 3 minutes of card work a ticket; cancel the one a newer job replaces. Never clear a lock by hand.
- Nsight traces go through `tools/tw/nsight/TracePipeline.psm1` (`Start-PipelinedTrace`, `Receive-PipelinedTrace`): the card is free while the tables are made. Its guard is 210 s a capture; a longer one is trimmed. Clocks unaltered. Never `--platform` to ngfx.
- After a card reset every job that was on it is run again, and timed results from those seconds don't count. A wait script stops at the first GPU fault.
- A job chain stops as soon as its verdict is decided.

## Worktrees and branches

- Each lane has its own worktree and branch; one writer per file at a time. Two lanes that must share a file carry the same owner map (functions, slots); the branch that merges second reruns its gates.
- A worktree may link `build\downloads` and `external\*` into the main checkout, never `bin`. Delete the links alone before any recursive delete.
- Absolute paths and `git -C <worktree>`; never `cd` into another agent's worktree.
- One branch is merged at a time, then the merged tree is verified once: every target, the suites, the harness, page dumps.
- **Numbers clash without a conflict**: git joins two branches that both took bridge version 79, the same flag bit, settings revision or own-part number, and it compiles. Before a merge list the new numbers of both sides; the branch that lands second takes the next free one. After it, look for each side's lines in every joined block: a conflict solved by taking one side can drop the other's flag, and no test may see it (found by reading, before the merge). Pin such a line with a text row.
- **Look at the open branches first** (`git log -S <name> --all`): one cure was written twice, on two branches. A patch says on which commit it stands and which older patch it replaces.
- A base is a commit, never a branch's name: the name moves while the chain runs. The branch with the most risk goes last in a train.
- A tool or a page that others are using is replaced by a new file and a rename, never written in place.

## Reviews

- A design and a code change each get an independent read-only reviewer who opens the cited sources; a risky or math-heavy one gets two, blind to each other. The implementer fixes, a reviewer re-checks, until MERGE.
- Every finding is checked against the code before it is fixed; some are false, some are bigger than they look.
- A closed or dropped idea is read again when its reason may have changed; so is an old note.
- A crash is closed with four parts: the chain that broke, the exact mistake with its commit, a pitfall row (`tools/tw/pitfalls/<kind>.tsv`), and the check that stops it coming back.
- API names on changed D3D or HLSL lines are looked up in the local specs (`tools/specs/spec.py`), and the cites go into the commit message.

## Saving and handing back

- State is saved from the first minute: `result.md` in the lane's folder (done, open, the exact next command), code committed on the lane's own branch after every step. A stopped lane must be resumable by a stranger.
- No long waits: hand back with the job's name, where its answer will be and what each outcome means.
- A report is saved to a file and logged in `HANDOFF.md` before anyone acts on it. It says what is proven, what is not, and what was skipped.
- A safety stop is Anthropic's check on the output, not a permission: report the exact action, retry once, unchanged, only on the maintainer's go. Never claim an agreement the maintainer didn't make.
- **Fix tooling now**: a tool that is broken, crashes or is far too slow is fixed right away, not guessed around. A mistake that cost a run becomes a pitfall row.
- The gate hook, `tools/tw/gates` and `tools/specs` are the maintainer's: propose a row, don't edit them.

## Runs that collect data

- A data run (start, traces, logs, quit) collects; the reading stays offline. Where the maintainer loads a save, the run hands over by files: `NEED_SAVE.txt` (what to load), then `SAVE_LOADED.txt` and `FOCUS_OK.txt` (every always-on-top window off: one of them, or an unfocused game, makes PresentMon's numbers invalid), and quits the game at the end as its done signal.
- While a game window or a measured run is open nothing else starts, no script it reads is edited, and nothing takes the card.
