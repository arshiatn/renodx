# tw_scene_lifetimes: life times by scene (R-2520, bar L-8)

`lifetimes.exe` reads a test helper's log and says whether anything was given back while a ray could still meet it in a
scene (0 early), was kept too long (0 late), or was asked or written at the wrong time. It needs no card. `run.ps1` builds it
and runs its self test.

## The lines a test helper writes

One line each, in the order things happen. Everything before `[life ` and every line without it is passed over. `<object>`:
the scene object's own number, from a counter of the process. A helper makes a new object after 10 s without a request, after
a lost device and for a new set; the old one may end on another thread while the new one runs, so its lines may stand between
the new one's. Each object is judged alone. A line is written whole, under one lock.
The helper's recorder and reference builds append them to the file `RENODX_TW_TEST_LIFETIMES` names (rt_d3d12.hpp `LifeLog`);
delete an old file first, its objects count from 1 again. A cluster set's micromap indices have no lines: a bake on the card shares
one buffer among its sets, and they go in the same statement as their array.

| Line after `[life <object>] ` | Written |
|---|---|
| `begin <scene> <keep or off> <request> <done>` | where the trace starts to record, once nothing can end it any more without the object ending too, and before it lets anything go. `scene`: from 1, up by one. `keep`: the scene before it stays whole as the last trace's scene. `request`: this request's fence value. `done`: the newest value the card has finished, as read from the fence (a removed device: all ones) |
| `unkept <scene>` | trace `<scene>` said `keep` and gives the last trace's scene up after all: once, before it builds into anything of that scene. What it let go by `keep` still goes a trace later ("late" reads the `begin` line) |
| `unsubmitted <scene>` | that trace's list never ran |
| `request <request> <name> <scene> <last>` | every other request (torches, late light, bounce light, reflections), with the scenes its list really binds: this trace's and the last trace's, 0 for none. From the addresses bound, not from what was meant |
| `held <kind> <id> <scene>` | a thing is let go and put away; `scene`: the newest scene that can point at it (inside a trace, that trace's own; a step of last frame's scene, taken into use before its trace's `begin` line, names that trace). `id`: a number used once only, not an address (an address comes back) |
| `back <kind> <id> <done>` | its memory is really gone: written by the thing's own end (below), whatever path let it go. It may stand before the trace's `begin` line |
| `write <kind> <id>` | this trace builds into a structure or a set that an earlier trace built into too: the cluster set and the top level in turns, the units' structure, a refit |
| `drop <request> <done>` | the object ends: everything put away goes at once. `request`: its newest one. After the wait for the card; the object writes nothing after it (its last things end now) |
| `close <request> <done>` | the size changes: the textures of the old one go, so no request asks a scene of before any more and the next trace keeps none. Last frame's scene goes at once behind it, everything else as ever. `request`: its newest one, `done` read after the wait for the card |

A kind is one word: `blas`, `micromaps`, `units`, `top`, `clusters`.

**`back` has to come from the thing's own end.** A place that forgets to put a thing away also forgets a line written beside
it, so a line written by the release list proves nothing about the place that goes round it. A buffer of its own: a callback on
the resource, `ID3DDestructionNotifier::RegisterDestructionCallback` (Microsoft, d3dcommon.h), registered when it is made. A
place in a pool chunk: where the chunk takes the room back (`free.Give`).

## The rules

Scene n is asked until the start of the next trace that does not keep it, at the latest the start of trace n + 2.

| Rule | Broken when |
|---|---|
| early, still this trace's scene | given back before the trace after its scene |
| early, still the last trace's scene | given back while the next trace keeps its scene |
| early, the card still ran | its scenes were over, but the last request that asked one was not done; or a drop before the card was idle |
| never put away | given back without a `held` line |
| wrong scene number | `held` names another scene than the newest |
| late | still there after the start of a trace that comes three or more traces and requests after its last scene's end (a request waits for the one three before it) |
| kept a scene that never ran | `keep` in an object's first trace, after `unsubmitted` or after a drop |
| asked a scene that is over | a request asks a scene whose things may be gone, that never ran, or that this object never built |
| written while still asked | built into again while a scene that points at it is still asked |
| finished before it was sent | `done` is not a finished request: the wrong number is written |

A log in which nothing was given back fails: it proves nothing.

## Places no run reached

A log says nothing about a place that no run came through, nor about a thing that got no number when it was made. `python -I let_go.py
<rt_d3d12.hpp>` reads the source instead and names every line that lets go of a bottom or top level, a cluster buffer or a micromap array
without `HoldByScene`. Run it after every change of those places; its file says what to add for a new member or function.

## Faults

`lifetimes.exe --plant <fault> <log> <copy>` writes a copy with one fault; the checker must then fail by that fault's rule.
Without arguments it lists them.

**Not every fault can be planted in every log.**

| Log | Faults that show in it |
|---|---|
| nothing kept (every `begin` says `off`) | `card_busy`, `set_micromaps`, `off_next_request`, `scene_before`, `never_back`, `done_ahead` |
| last trace's scene kept | all |

`old_rule` and `one_trace_early` are no faults while nothing is kept: the next trace may let the thing go then.

Where the helper waits for each request (lock step, every play of a recording) the card is never behind: a right log from there
says nothing about "the card still ran". Take logs of live scenes without lock step.

**A log proves only the kinds it lets go of.** A short scene lets go of `blas` alone. What the others need (live, no lock step):

| Kind | Let go when | Reached with |
|---|---|---|
| `blas` | compacted, built again, its mesh gone | any scene with new static meshes |
| `top` | the placed instances fill 3/4 of their room (524,288 at first) | more than 393,216 placed instances, rising over the run |
| `clusters` | the clusters' room grows, its buffers committed | `RENODX_TW_TEST_COMMITTED_POOLS=1`, `RENODX_TW_TEST_CLUSTER_LIMIT=131072` (starts at 32,768), clusters rising past 18,432 |
| `units` | the drawn units outgrow their structure | `RENODX_TW_NO_CLUSTERS=1`, drawn triangles rising |
| `units` | drawn grass unused for long | GPU harness: `HARNESS_VANISH=10:12:u`, `RENODX_TW_TEST_DRAWN_GRASS_RELEASE=3` |
| `micromaps` | a cluster set is baked again, or sent again under its key | `RENODX_TW_OMM_CHURN=<frames>` with Opacity Micromaps on, or the sets sent twice |
| `micromaps` | a static mesh with micromaps goes | GPU harness: `HARNESS_KEPT=1`, `HARNESS_LEAF_STRESS=4`, `HARNESS_LEAF_STRESS_TRIANGLES=64`, `RT_EXTRA_TRACE_FLAGS=131200` |

For each kind take its `held` lines out of a copy: the checker must fail by "never put away" and name that kind.

**What no log shows.** The checker judges what is let go, not what is made:

- a structure or micromap array made without `LifeMade` and let go of without `HoldByScene` has no line at all. `held <kind> 0` (the
  first forgotten, the second not) is refused. So a change that makes one of these buffers names both calls in its hand-back;
- a place in a chunk that nobody lets go of (a leak): its memory stays, the log says nothing;
- the partitioned top level (`RENODX_TW_PTLAS`): its requests have no `request` line, so "asked a scene that is over" can't show;
- the smoke's bottom and top level: no scene's, they go by request number.

`python -I tables.py <rt_d3d12.hpp>`: every list reads its own copy of the views, and both heaps stand again behind the passes of others
(the far trees' bake); three planted faults.
