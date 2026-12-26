# selftest.py: judge.py on made-up runs: sound ones PASS, each broken one is red in the row it should be red in, and a half without a working control says nothing.
import math, pathlib, shutil, subprocess, sys
here = pathlib.Path(__file__).parent; t = here / 'tmp/self'
PART = {'shade': .4, 'sun': .1}
#            E noisy, E clean, Qe, Qf, P
ARM = {'none': (.030, .010, .020, .008, 1.010), 'pass': (.024, .009, .015, .005, 1.004), 'colour': (.025, .009, .016, .006, 1.006), 'swapped': (.040, .020, .022, .009, 1.050), 'shifted': (.060, .030, .02, .008, 1.02), 'stuck': (.080, .05, .02, .008, 1.02)}
def write(change):
    shutil.rmtree(t, ignore_errors=True); t.mkdir(parents=True)
    for f in sorted((here / 'rows').glob('*.txt')):
        lines, seen = [], set()
        for l in f.read_text().splitlines():
            w, c, a, s, *more = l.split(); clean = 'clean' in more; big = c[0] in 'sp'; op = int(c[1:]) / 100
            g = {'unknown': 0, 'other': {'swapped': 100, 'shifted': 50}.get(a, .02), 'light': 50, 'off': 900 if a == 'colour' else 0, 'changed': 0. if a == 'none' else 100., 'op': op, 'to': op + .04, 'n': 64}
            change(w, c, a, s, clean, None, g)
            if c not in seen:
                seen.add(c); lines += [f'RR FOG scene {w} {c}: the wall 10.00 m away, opacity {g["op"]:.4f} in the middle, a square 0.0100 m', f'RR FOG flat {w} {c}: opacity {g["op"]:.4f} to {g["to"]:.4f} where it is measured; the noisy part of the light: shade 0.400000 sun 0.100000']
            if s == '0' and not clean and a not in ('stuck', 'input'):
                lines.insert(0, f'RR FOG guides {w} {c} {a}: before the pass {g["unknown"]} of 8294400 texels neither square, {g["other"]:.4f} % another square, light {g["light"]:.3f} %; after it {g["off"]} more than one step off, the worst 1; changed {g["changed"]:.3f} %; sky 0 texels, 0 changed')
            lines.append(f'RR FOG run {w} {c} {a} {s}: error 0.1 shade 0.1 sun 0.1 signed +0.001 flicker 0.1 rim +0.00000 at 0 px card 0.000000 frames {g["n"]}/64 counted 3801600 hash 0')
            for h in ('shade', 'sun'):
                if a == 'input': e, qe, qf, p = .3, -1 if clean else 2 / math.e * PART[h], -1 if clean else PART[h] * 1.01, 1
                else:
                    e, e0, qe, qf, p = ARM[a]; n = int(s) * .0002
                    e, qe, qf, p = (e0, .0001 if s == '1' else -1, .0001 if s == '1' else -1, 1.001) if clean else (e + n, qe + n, qf + n, p + n)
                    if a == 'stuck': qe = qf = -1
                x = {'e': e, 'qe': qe, 'qf': qf, 'p': p if big else -1, 'in': 'c' if clean else f'n{s}'}
                change(w, c, a, s, clean, h, x)
                lines.append(f'RR FOG half {w} {c} {a} {s} {"clean" if clean else "noisy"} {h}: error {x["e"]:.6f} flicker 0.010000 cost {x["qe"]:.6f} cost_flicker {x["qf"]:.6f} pattern {x["p"]:.6f} truth 1.5000 counted 1900800 input {hash((w, c, x["in"])) % 2 ** 64:016x}')
        (t / f.name).write_text('\n'.join(lines + ['ALL PASSED (rr fog)']) + '\n'); (t / f'{f.stem}.helper.log').write_text('log\n')
def on(where, **to):   # where: fog, cell, arm, seed, clean, half (None: the run itself); '*' = any
    def change(*a):
        if all(x == '*' or x == y for x, y in zip(where, a[:6])): a[6].update(to)
    return change
def add(where, **to):
    def change(*a):
        if all(x == '*' or x == y for x, y in zip(where, a[:6])):
            for k, d in to.items(): a[6][k] += d
    return change
N = False
cases = [('sound', lambda *a: None, 'PASS'),
    ('error worse', add(('haze', 'p60', 'pass', '*', N, 'sun'), e=.008), ['F_haze_p60_sun']), ('noise costs more', add(('black', 's90', 'pass', '*', N, 'shade'), qe=.006), ['F_black_s90_shade']),
    ('flicker the same', on(('haze', 's30', 'pass', '*', N, 'shade'), qf=.0081), ['F_haze_s30_shade']), ('the fog wears the pattern', on(('black', 'p60', 'pass', '*', N, 'sun'), p=1.03), ['F_black_p60_sun']), ('the pattern turned round', on(('black', 'p60', 'pass', '*', N, 'sun'), p=.97), ['F_black_p60_sun']),
    ('a wrong guide not caught in the sun', on(('*', '*', 'swapped', '1', N, 'sun'), e=.0239), 'PASS says nothing'), ('the same, and the pass is worse there', lambda *a: (on(('*', '*', 'swapped', '1', N, 'sun'), e=.0239)(*a), add(('*', '*', 'pass', '*', N, 'sun'), e=.02)(*a)), 'PASS says nothing'),
    ('not caught at 60 % alone', on(('haze', 's60', 'swapped', '0', N, 'shade'), e=.01), 'PASS says nothing'), ('not caught in one fog', on(('black', '*', 'swapped', '*', N, '*'), e=.01), ['NO ANSWER: the planted wrong guide is not caught in black']),
    ('not caught in the pan at 30 %', on(('haze', 'p30', 'swapped', '*', N, 'shade'), e=.01), 'PASS says nothing'),
    ('swapped not a number', on(('haze', 's30', 'swapped', '0', N, 'sun'), e=float('nan')), 'PASS says nothing'), ('the pass not a number', on(('haze', 's60', 'pass', '0', N, 'sun'), qe=float('nan')), ['F_haze_s60_sun']), ('no clean run before it', on(('haze', 's60', 'none', '*', N, 'sun'), qe=-1.), ['F_haze_s60_sun']),
    ('a short run', on(('haze', 's60', 'pass', '1', N, None), n=63), ['C2_haze_still']), ('one arm other colour', on(('haze', 's60', 'pass', '0', N, '*'), **{'in': 'x'}), ['C3']), ('the seeds the same', on(('black', 'p60', '*', '1', N, '*'), **{'in': 'n0'}), ['C3']),
    ('swapped was not swapped', on(('haze', 's30', 'swapped', '*', N, None), other=.02), ['C4_before']), ('shifted by a whole square', on(('haze', 's30', 'shifted', '*', N, None), other=100), ['C4_before']), ('guides off', on(('haze', 'p30', 'pass', '*', N, None), off=3), ['C4_after']), ('colour is the pass', on(('haze', 'p30', 'colour', '*', N, None), off=0), ['C4_after']),
    ('the pass left out', on(('black', 'p90', 'pass', '*', N, None), changed=0.), ['C4_changed']), ('fog', on(('black', 'p90', '*', '*', '*', None), op=.91), ['C5']), ('fog at the side', on(('black', 'p90', '*', '*', '*', None), to=.96), ['C5']),
    ('Qe measured wrong', on(('haze', 'p90', 'input', '0', N, 'sun'), qe=.0755), ['C6']), ('Qf measured wrong', on(('haze', 'p90', 'input', '0', N, 'sun'), qf=.2), ['C6']), ('P measured wrong', on(('haze', 'p90', 'input', '0', N, 'sun'), p=1.02), ['C6']), ('P of the clean colour', on(('haze', 's90', 'input', '0', True, 'sun'), p=1.004), ['C6']), ('no calculated part', lambda *a: None, 'part'),
    ('no motion not seen', on(('black', 'p30', 'stuck', '0', N, 'shade'), e=.02), ['C7'])]
bad = 0
for name, change, want in cases:
    write(change)
    if want == 'part': f = t / 'haze_pan.txt'; f.write_text(f.read_text().replace('RR FOG flat haze p60', 'RR FOG other haze p60')); want = ['C5', 'C6']
    r = subprocess.run([sys.executable, '-I', '-X', 'utf8', str(here / 'judge.py'), str(t)], capture_output=True, text=True, encoding='utf-8', stdin=subprocess.DEVNULL)
    if not r.stdout: sys.exit(f'{name}: judge.py: {r.stderr[-1500:]}')
    first, answer = r.stdout.splitlines()[:2]
    if want == 'PASS': ok = first == 'PASS' and 'PASSED in all 24 cells' in answer and r.returncode == 0
    elif want == 'PASS says nothing': ok = first.startswith('PASS (says nothing: ') and 'PASSED in all' in answer and r.returncode == 0
    else: ok = first == 'FAIL ' + ' '.join(want) and r.returncode == 1 and (not want[0].startswith('C') or 'none, controls of the test are red' in answer) and (not want[0].startswith('F_') or 'MISSED in 1 of 24' in answer)
    print('ok ' if ok else 'BAD', name, '->', first[:200], '' if ok else answer[:200]); bad += not ok
shutil.rmtree(t, ignore_errors=True); print(f'{len(cases)} cases', 'PASS' if not bad else 'FAIL'); sys.exit(bad != 0)
