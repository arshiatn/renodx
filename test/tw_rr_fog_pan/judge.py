# judge.py [out folder]: bars.md, read from the runs' lines. First line PASS / FAIL <red rows>; then the answers, the rows, the numbers.
import math, pathlib, re, sys
here = pathlib.Path(__file__).parent; out = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else here / 'out'
nan = float('nan')
num = lambda t: nan if 'nan' in t or 'ind' in t or 'inf' in t else float(t)
text = lambda name: (out / name).read_text(encoding='utf-8', errors='replace') if (out / name).exists() else ''
RUN = re.compile(r'^RR FOG run (\S+) (\S+) (\S+) (\d+): .* frames (\d+)/(\d+) ', re.M)
HALF = re.compile(r'^RR FOG half (\S+) (\S+) (\S+) (\d+) (clean|noisy) (shade|sun): error (\S+) flicker (\S+) cost (\S+) cost_flicker (\S+) pattern (\S+) truth (\S+) counted (\d+) input (\S+)', re.M)
GUIDE = re.compile(r'^RR FOG guides (\S+) (\S+) (\S+): before the pass (\d+) of (\d+) texels neither square, (\S+) % another square, light (\S+) %; after it (\d+) more than one step off, the worst (\d+); changed (\S+) %', re.M)
SCENE = re.compile(r'^RR FOG scene (\S+) (\S+): the wall (\S+) m away, opacity (\S+) in', re.M)
FLAT = re.compile(r'^RR FOG flat (\S+) (\S+): opacity (\S+) to (\S+) where it is measured; the noisy part of the light: shade (\S+) sun (\S+)', re.M)
W, HALVES, CELLS = ('haze', 'black'), ('shade', 'sun'), ('s30', 's60', 's90', 'p30', 'p60', 'p90')
runs, inputs, guides, scenes, flats, rows, red = {}, {}, {}, {}, {}, [], []
def row(name, ok, said, bar=True):
    rows.append(f'{"ok " if ok else "RED"} {name}: {said}')
    if not ok and bar: red.append(name)
for name in ('haze_still', 'haze_pan', 'black_still', 'black_pan'):
    got, log = text(f'{name}.txt'), text(f'{name}.helper.log')
    asked = [(*l.split()[:4],) for l in (here / 'rows' / f'{name}.txt').read_text().splitlines() if l]
    kinds = ['clean' if 'clean' in l.split() else 'noisy' for l in (here / 'rows' / f'{name}.txt').read_text().splitlines() if l]
    found, halves = RUN.findall(got), HALF.findall(got)
    whole = [f[:4] for f in found] == asked and [(*h[:5],) for h in halves[::2]] == [(*a, k) for a, k in zip(asked, kinds)] and len(halves) == 2 * len(asked)
    short = [' '.join(f[:4]) for f in found if f[4:6] != ('64', '64')]
    row(f'C2_{name}', whole and not short and bool(re.search(r'^ALL PASSED', got, re.M)) and log != '' and 'TEST INPUT' not in log, f'{len(found)} of {len(asked)} runs{"" if whole else ", not the runs asked for"}, short ones {short}')
    for h in halves:
        runs[h[:6]] = dict(zip(('e', 'flicker', 'qe', 'qf', 'p', 'truth'), map(num, h[6:12]))); inputs.setdefault((h[0], h[1], h[4], h[3]), {})[h[2]] = h[13]
    for g in GUIDE.findall(got): guides[g[:3]] = [float(v) for v in g[3:]]
    for s in SCENE.findall(got): scenes[s[:2]] = num(s[3])
    for s in FLAT.findall(got): flats[s[:2]] = [num(v) for v in s[2:]]
none = dict(e=nan, flicker=nan, qe=nan, qf=nan, p=nan, truth=nan)
def v(w, c, a, h, f, kind='noisy'):   # the two seeds' numbers; p as its distance from 1
    got = [runs.get((w, c, a, s, kind, h), none)[f] for s in '01']
    return [nan if x == -1 else abs(x - 1) if f == 'p' else x for x in got]
one = lambda w, c, a, h, f, kind='noisy': v(w, c, a, h, f, kind)[0]
mean = lambda x: sum(x) / len(x)
# C3: what went in
apart = [' '.join(k) for k, arms in inputs.items() if len(set(arms.values())) != 1]
ways = {(w, c): [inputs.get((w, c, k, s), {}).get('none') for k, s in (('noisy', '0'), ('noisy', '1'), ('clean', '0'))] for w in W for c in CELLS + ('t60', 'u60')}
alike = [' '.join(k) for k, h in ways.items() if None in h or len(set(h)) != 3]
row('C3', not apart and not alike, f'the noisy colour handed in: not the same for all arms {apart or "nowhere"}; seeds and clean run not different {alike or "nowhere"}')
# C4: the guides
want = {(w, c, a) for w in W for c in CELLS + ('t60', 'u60') for a in ('none', 'pass', 'colour', 'swapped') + (('shifted',) if c in CELLS else ())}
other = {'swapped': (99.5, 100), 'shifted': (49, 51)}
wrong = [' '.join(k) for k in sorted(want) if k not in guides or guides[k][0] or not 49 <= guides[k][3] <= 51 or not other.get(k[2], (0, .5))[0] <= guides[k][2] <= other.get(k[2], (0, .5))[1]]
row('C4_before', not wrong, f'{len(want & set(guides))} of {len(want)} read-backs; not the squares they should be {wrong or "nowhere"}')
after = [' '.join(k) for k in sorted(want) if k in guides and (guides[k][4] != 0) != (k[2] == 'colour')]
row('C4_after', not after and want <= set(guides), f'more than one step from the formula (colour: not off, as it must be) {after or "nowhere"}')
still = [' '.join(k) for k in sorted(want) if k in guides and (guides[k][6] != 0 if k[2] == 'none' else guides[k][6] < 99)]
row('C4_changed', not still, f'bare guides changed, or the pass did not run {still or "nowhere"}')
# C5: the fog
off = [' '.join(k) for k in ((w, c) for w in W for c in CELLS + ('t60', 'u60')) if not (abs(scenes.get(k, nan) - float(k[1][1:]) / 100) <= .002 and all(abs(x - float(k[1][1:]) / 100) <= .05 for x in flats.get(k, [nan])[:2]))]
row('C5', not off, f'the fog is not the cell\'s {off or "nowhere"}; ranges {[f"{w} {c} {flats[w, c][0]:.3f} to {flats[w, c][1]:.3f}" for w in W for c in CELLS[:3] if (w, c) in flats]}')
# C6: the measures, on a picture whose numbers are known by calculation
far, worst = [], [0, 0, 0, 0]
for w in W:
    for c in CELLS:
        for at, h in enumerate(HALVES):
            part = flats.get((w, c), [nan] * 4)[2 + at]
            d = [abs(one(w, c, 'input', h, 'qe') / (2 / math.e * part) - 1), abs(one(w, c, 'input', h, 'qf') / part - 1), one(w, c, 'input', h, 'p'), one(w, c, 'input', h, 'p', 'clean')]
            worst = [max(a, b) if b == b else nan for a, b in zip(worst, d)]
            if not (d[0] <= .02 and d[1] <= .05 and d[2] <= .005 and d[3] <= .001): far.append(f'{w} {c} {h} {["%.4f" % x for x in d]}')
row('C6', not far, f'the noisy colour itself, furthest from the calculated Qe {worst[0] * 100:.2f} %, Qf {worst[1] * 100:.2f} %, P {worst[2]:.4f}, P without noise {worst[3]:.4f}; over the bar {far or "nowhere"}')
# C7: the pan
stuck = [(w, c, h, one(w, c, 'stuck', h, 'e'), one(w, c, 'none', h, 'e')) for w in W for c in ('p30', 'p60') for h in HALVES]
row('C7', all(s[3] > s[4] for s in stuck), f'no motion handed in the pan, error against none: {[f"{w} {c} {h} {a:.4f} / {b:.4f}" for w, c, h, a, b in stuck]}')
controls = list(red)
# Which cells may judge
caught = {(w, c, h): min(v(w, c, 'swapped', h, 'e')) > max(v(w, c, 'pass', h, 'e')) and not any(x != x for a in ('swapped', 'pass') for x in v(w, c, a, h, 'e')) for w in W for c in CELLS for h in HALVES}
says = {(w, h): caught[w, 's30', h] and caught[w, 'p30', h] for w in W for h in HALVES}
judges = [k for k in caught if caught[k] and says[k[0], k[2]]]
silent = [' '.join(k) for k in caught if k not in judges]
NAMES = {'e': 'error', 'qe': 'cost of the noise', 'qf': 'its flicker', 'p': 'pattern'}
def seeds(w, c, h, f, arms): return max(abs(x[0] - x[1]) for x in (v(w, c, a, h, f) for a in arms))
for w, c, h in judges:
    said, bad = [], False
    for f, what in NAMES.items():
        p, b, s = v(w, c, 'pass', h, f), v(w, c, 'none', h, f), seeds(w, c, h, f, ('pass', 'none'))
        ok = mean(p) - mean(b) <= s and (f != 'qf' or max(p) < min(b))
        bad |= not ok; said.append(f'{"" if ok else "MISSED "}{what} {mean(p):.5f} / {mean(b):.5f} ({(mean(p) / mean(b) - 1) * 100:+.1f} %, seeds {s:.5f})' if mean(b) else f'{"" if ok else "MISSED "}{what} {mean(p):.5f} / 0')
    row(f'F_{w}_{c}_{h}', not bad, 'pass / bare: ' + '; '.join(said))
dumb = [w for w in W if not (says[w, 'shade'] or says[w, 'sun'])]
if dumb: red.append('NO ANSWER: the planted wrong guide is not caught in ' + ' and '.join(dumb))
missed = [n for n in red if n.startswith('F_')]
say = [f'ANSWER: {"none, controls of the test are red: " + " ".join(controls) if controls else "none in " + " and ".join(dumb) if dumb else "MISSED in " + str(len(missed)) + " of " + str(len(judges)) + " cells that judge: both numbers to ATN" if missed else "PASSED in all " + str(len(judges)) + " cells that judge: a picture pair for ATN"}',
       f'HALVES THAT SAY SOMETHING: {[" ".join(k) for k, ok in says.items() if ok] or "none"}; cells that say nothing (the planted guide is not caught there or not at 30 %): {silent or "none"}',
       f'PLANTED swapped, smaller error of two seeds over the larger one of the pass: {", ".join(f"{w} {c} {h} {min(v(w, c, "swapped", h, "e")) / max(v(w, c, "pass", h, "e")):.3f}" for w, c, h in caught)}',
       f'PLANTED shifted (report), error over the pass\'s: {", ".join(f"{w} {c} {h} {one(w, c, "shifted", h, "e") / max(v(w, c, "pass", h, "e")):.3f}" for w, c, h in caught)}']
better = {'pass': [], 'colour': []}
for w, c, h in judges:
    for f, what in NAMES.items():
        p, k, s = v(w, c, 'pass', h, f), v(w, c, 'colour', h, f), seeds(w, c, h, f, ('pass', 'colour'))
        if abs(mean(p) - mean(k)) > s: better['pass' if mean(p) < mean(k) else 'colour'].append(f'{w} {c} {h} {what}')
say.append(f'OP-331 (report): the pass better than the fog\'s colour alone by more than the seeds in {len(better["pass"])}: {better["pass"]}; worse in {len(better["colour"])}: {better["colour"]}')
print('PASS' + (f' (says nothing: {", ".join(silent)})' if silent else '') if not red else 'FAIL ' + ' '.join(red)); print(*say, sep='\n'); print(*rows, sep='\n')
print('Means of two seeds; "without noise" = the error of the arm\'s clean run; "twice" = what Q says of the clean run played again.')
print('| fog | cell | half | arm | error | without noise | Qe | Qf | P - 1 | P - 1 without noise | flicker |\n|---|---|---|---|---|---|---|---|---|---|---|')
for w in W:
    for c in CELLS + ('t60', 'u60'):
        for h in HALVES:
            for a in ('none', 'pass', 'colour', 'swapped'):
                p = [runs.get((w, c, a, s, 'noisy', h), none)['p'] - 1 for s in '01']; q = runs.get((w, c, a, '0', 'clean', h), none)['p'] - 1
                sign = lambda x: '-' if x == -2 or x != x else f'{x:+.4f}'
                print(f'| {w} | {c} | {h} | {a} | {mean(v(w, c, a, h, "e")):.5f} | {one(w, c, a, h, "e", "clean"):.5f} | {mean(v(w, c, a, h, "qe")):.5f} | {mean(v(w, c, a, h, "qf")):.5f} | {sign(mean(p))} | {sign(q)} | {mean(v(w, c, a, h, "flicker")):.5f} |')
            print(f'| {w} | {c} | {h} | twice | | | {v(w, c, "none", h, "qe", "clean")[1]:.5f} | {v(w, c, "none", h, "qf", "clean")[1]:.5f} | | | |')
sys.exit(1 if red else 0)
