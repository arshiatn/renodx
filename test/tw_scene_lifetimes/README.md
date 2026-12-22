# tw_scene_lifetimes: life times by scene (R-2520, bar L-8)

`lifetimes.exe` reads a test helper's log and says whether anything was given back while a ray could still meet it in a
scene (0 early), or was kept too long (0 late). It needs no card. `run.ps1` builds it and runs its self test.

## The lines a test helper writes

One line each, in the order things happen. Everything before `[life] ` and every line without it is passed over.

| Line | Written |
|---|---|
| `[life] begin <scene> <keep or off> <request> <done>` | at the start of a trace that builds a scene, before anything is given back. `scene` counts up by one. `keep`: the scene before it stays valid as the last trace's scene. `request`: this request's fence value. `done`: the newest value the card has finished |
| `[life] unsubmitted <scene>` | that trace's list never ran |
| `[life] request <request> <name>` | at the start of every other request (torches, bounce light, reflections) |
| `[life] held <kind> <id> <scene>` | a thing is let go and put away; `scene`: the newest scene that can point at it (inside a trace, that trace's own). `id`: a number used once only, not an address (an address comes back) |
| `[life] back <kind> <id> <done>` | its memory is really let go: where the release list lets the entry go, not where it is moved there |
| `[life] drop` | everything put away goes at once (a dead helper, a new map; the card is idle) |

A kind is one word: `blas`, `micromaps`, `units`, `top`. A thing that never was put away but that a structure points at must
write its `back` line too, else the checker can not see it: every place marked "hold" in the host brief's table.

## The rules

Scene n is asked until the start of the next trace that does not keep it, at the latest the start of trace n + 2.

| Rule | Broken when |
|---|---|
| early, still this trace's scene | given back before the trace after its scene |
| early, still the last trace's scene | given back while the next trace keeps its scene |
| early, the card still ran | its scenes were over, but the last request that asked one was not done |
| never put away | given back without a `held` line |
| wrong scene number | `held` names another scene than the newest |
| late | still there after the start of a trace that comes three or more traces and requests after its last scene's end (a request waits for the one three before it) |
| kept a scene that never ran | `keep` in the first trace, or after `unsubmitted` |

A log in which nothing was given back fails: it proves nothing.

## Faults

`lifetimes.exe --plant <fault> <log> <copy>` writes a copy with one fault; the checker must then fail by that fault's rule.
Without arguments it lists them. The host brief asks for `old_rule`, `set_micromaps` and `off_next_request`.
`old_rule` breaks two rules, the last trace's scene and the running card; every other fault breaks its own alone.
