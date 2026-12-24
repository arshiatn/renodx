# The compiled tone mapper 0x30A1D40D on the graphics card (tests.cpp "card") against the same instructions in plain arithmetic.
# python -I card.py write <fxc> <atmospheres_lsf.tsv> <work folder>, then tests.exe card, then python -I card.py compare ...
import os, sys
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np
from shader import *

part, fxc, table, work = sys.argv[1:5]
os.makedirs(work, exist_ok=True)
GRADES = [PLAY, MENU] + list(levels(table))[::20]
rng = np.random.default_rng(5)
SCENE = np.concatenate([10 ** rng.uniform(-4, 3, (3000, 3)), np.repeat(np.geomspace(1e-4, 1e4, 1080)[:, None], 3, 1),
                        [[0, 0, 0], [-1, -1, -1], [np.nan] * 3, [np.inf] * 3, [np.inf, 1, 0], [65504] * 3, [65504, 0, 0], [0, 0, 65504]] * 2]).astype(F)
CASES = [(grade, mode) for grade in GRADES for mode in (SDR, EXTENDED, PSYCHO35)]
assert len(SCENE) == 4096
if part == 'write':
    compile_shader(fxc, os.path.join('shaders', 'tonemap00_0x30A1D40D.ps_5_0.hlsl'), os.path.join(work, 'tonemap'))
    with open(os.path.join(work, 'cases.bin'), 'wb') as out:
        for grade, mode in CASES:
            out.write(grade_constants(grade).tobytes() + injection(rendering_mode=mode).tobytes() + np.concatenate([SCENE, np.ones((4096, 1), F)], 1).tobytes())
    print(len(CASES), 'cases')
    sys.exit(0)
shader = listing.load(os.path.join(work, 'tonemap.asm'))
drawn = np.fromfile(os.path.join(work, 'results.bin'), F).reshape(-1, 4096, 4)
assert len(drawn) == len(CASES)
worst, fault = 0., 0.
for (grade, mode), picture in zip(CASES, drawn):
    ours = run(shader, SCENE, grade, rendering_mode=mode)
    difference = abs(picture - ours).max(1) / np.maximum(1, abs(ours).max(1))
    worst = max(worst, float(np.where(np.isfinite(difference), difference, 9.).max()))
    fault = max(fault, abs(picture - run(shader, SCENE, grade[:2] + (grade[2] + .01,) + grade[3:], rendering_mode=mode)).max())
print('the card against plain arithmetic on %d x 4096 colours: largest difference %.6f; planted fault Hable D + .01: %.6f' % (len(CASES), worst, fault))
good = worst < .002 < fault
print('PASS' if good else 'FAIL')
sys.exit(0 if good else 1)
