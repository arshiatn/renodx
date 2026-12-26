# Bars of the test that decides about fogged colour guides for Ray Reconstruction (Z133), written 12-26 20:4x, before anything was built or run
From N\skgt\review.md section 5, none loosened. MINE = no number of NVIDIA's exists; fixed here before any data. The reds of test F (N\skgf) stay red.

## Truth
The scene without noise, 64 samples an output pixel, in the pan made anew for every frame. Never a picture of an arm.
## Scene
4K DLAA, preset F, 64 frames, frames 32 to 63 measured. A flat wall across the look with dark and light squares of 40 pixels (their edges on no pixel's and no tile's edge), left half in shade, right half in the sun, behind the game's battle fog (haze, black) of 30, 60, 90 % in the middle; still (s30 s60 s90), and a camera that pans half an output pixel a frame (p30 p60 p90). Once more at 60 % with squares of 4.37 pixels (t60 still, u60 pan): a report, no bar.
Counted: the middle half of the width, without four columns of tiles about the edge of the shade (MINE). There the fog is within .05 of the cell's name.
Everything else as in test F: the sky's light with one ray a pixel a frame, NVIDIA's inputs, the hit distance "infinitely far".
## Arms
none (bare guides, today), pass (the add-on's own shader file as it stands), colour (the fog's colour alone, NVIDIA's rule word for word), swapped (planted: each square has the OTHER square's colour, then the pass). Each: one run without noise, two seeds with noise.
shifted (planted, one seed): the guide's squares half a square to the side; a report: does a half that misses "swapped" see a guide with its edges in the wrong place?
stuck (planted, pan, one seed): bare guides, no motion handed. input: Ray Reconstruction left out, its noisy colour itself is measured.
## Numbers, each half apart
E = mean |out - truth| / mean truth. Q = noisy run less the SAME arm's clean run, picture by picture: Qe = mean |that| / mean truth, Qf = its flicker (still: one frame apart; pan: two frames, one whole pixel). P = light over dark square, output over truth, 8 pixels and more from an edge.
S = the larger |seed 0 - seed 1| of none and pass, of that number in that cell and half.

## Controls of the test (any red = no answer at all)
C2 every run there, 64 of 64 frames reconstructed, no other test input in the helper's log.
C3 the noisy colour handed in: the same bytes for every arm of one cell and seed, other bytes for the other seed and for the clean run. No bytes of Ray Reconstruction's output are compared: it keeps something over a reset, so nothing needs a process of its own.
C4 guides read back (in the pan at frame 33): only the two colours; at most .5 % another square, swapped at least 99.5 %, shifted 49 to 51 %; light squares 49 to 51 %; behind the pass no channel over one step from NVIDIA's formula in double; colour is off there; bare guides unchanged.
C5 the fog in the middle within .002 of the cell's name, where it is measured within .05.
C6 the measures themselves, arm input: Qe within 2 % of (2 / e) x the noisy part of the light, Qf within 5 % of 1 x it (both by calculation), |P - 1| at most .005; clean |P - 1| at most .001 (MINE).
C7 stuck has a larger E than none in p30 and p60, both halves, both fogs: the pan is really one, and its motion is right.
## The control that says which half may judge
A cell of a half judges only when swapped is caught there: its smaller E of two seeds above the larger E of the pass. A half says something at all only when that is so at 30 %, still and in the pan. A cell without it says nothing: neither green nor red, and it is named.
## The bars, in every cell that judges
E, Qe, Qf and |P - 1|: the pass's mean of two seeds not above bare by more than S. Qf besides below bare: both seeds of the pass under both of none.
## Answer
PASS = every cell that judges holds, and in each fog at least one half says something: ATN gets a picture pair. FAIL with F_ rows = missed: both numbers to ATN. FAIL "NO ANSWER" = no half says anything in a fog.
The pass against colour (OP-331): only by these four numbers and by more than the seeds; a report.
