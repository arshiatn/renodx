# R-1959's gate run in parts (tests.cpp --blocks <letter> --scene <n>, 64 frames): joins the parts' logs, checks that every
# part is one build and VALID, adds up C8's count, names the official candidate of each reach and reads W1-W3 for the own
# form S (d_r1959_vbgi_1217 sec. 6.5; the readings of the open points: the result file's sec. 1.5, written before the data).
# Usage: python -I gate.py <log folder> <tag>   (logs <tag>_<part>.txt, or <tag>.txt: one run of every part, tests.cpp --trim;
# there S is compared with the published form, F1 + P with the fixed or the growing step count, whichever passes more bars)
import collections
import pathlib
import re
import sys

PARTS = ('A0 A1 A2 A3 B0 B1 C0 C1 C2 C3 D0 D1 D2 D3 D4 E0 E1 E2 E3 F0 F1 F2 F3 G0 G1 G2 G3 H0 H1').split()
OWN = {"today's reach": 'S [OURS]', 'cut + F3': 'S + F3 [OURS]', 'P': "S + P, one pixel's light [OURS]"}
SURFACES = ('side', 'floor', 'back')

folder, tag = pathlib.Path(sys.argv[1]), sys.argv[2]
arms, bars, scores, c8, builds, seen = {}, collections.defaultdict(dict), {}, [0, 0], set(), []
left_out = []  # --trim: parts not drawn because S had failed a gated bar
missing, broken = [], []
whole = folder / f'{tag}.txt'
for part in ['whole'] if whole.exists() else PARTS:
    path = whole if part == 'whole' else folder / f'{tag}_{part}.txt'
    lines = path.read_text(encoding='utf-8', errors='replace').splitlines() if path.exists() else []
    if not lines or not lines[-1].startswith('== bounce_reference exit'):
        missing.append(part)
        continue
    builds.add(lines[0].split()[1])
    if lines[-1] != '== bounce_reference exit 0':
        broken.append(part + ': ' + '; '.join(line.strip() for line in lines if line.endswith('INVALID') or 'NOT FINITE' in line)[:600])
    for line in lines:
        cells = line.split('\t')
        if cells[0] == '@part' and whole.exists():
            part = cells[1]
            seen.append(part)
        elif cells[0] == '@own':
            OWN['P'] = cells[1]
        elif line.startswith('== ') and ' left out: ' in line:
            left_out.append(line.split()[1])
        elif cells[0] == '@arm':
            arms[cells[1]] = {'reach': cells[2], 'official': cells[3] == '1', 'printed': cells[4] == '1'}
        elif cells[0] == '@bar':
            bars[cells[1]][cells[2]] = cells[3] == '1'
        elif cells[0] == '@c8':
            c8 = [c8[0] + int(cells[1]), c8[1] + int(cells[2])]
        elif cells[0] == '@score':
            cell, scene, config, steps, gated, arm = cells[1:7]
            numbers = [float(value) for value in cells[7:]]
            scores[(part[0], cell, arm)] = {
                'scene': scene, 'config': config, 'steps': int(steps), 'gated': gated == '1', 'bias': numbers[0], 'error': numbers[1],
                'surfaces': [(numbers[2 + 2 * i], int(numbers[3 + 2 * i])) for i in range(3)], 'all': numbers[8:13], 'noise': numbers[13]}

if whole.exists() and not missing:
    missing = [part for part in PARTS if part not in seen and part not in left_out]
print(f'parts read {len(PARTS) - len(missing) - len(left_out)} of {len(PARTS)}; missing: {" ".join(missing) or "none"}; builds {sorted(builds)}')
for line in broken:
    print('  NOT VALID', line)
valid = not missing and not broken and len(builds) == 1 and c8[0] > 0
print(f'C8 failed G6 in {c8[0]} of {c8[1]} cells ({"ok" if c8[0] > 0 else "INVALID"})')
if left_out:
    print(f'STOPPED EARLY: the own form failed a gated bar; left out, their controls not run either: {" ".join(left_out)}')
print('GATE', 'NOT VALID' if not valid else 'VALID for the parts read, W1 decided, W2 and W3 incomplete' if left_out else 'VALID')


def mean_error(arm):
    values = [score['error'] for (_, _, name), score in scores.items() if name == arm and score['gated']]
    return sum(values) / max(len(values), 1)


print('\narm                                 reach          passed failed  mean L1 (gated cells)')
for arm, info in arms.items():
    passed = sum(bars[arm].values())
    print(f'{arm:35s} {info["reach"]:14s} {passed:6d} {len(bars[arm]) - passed:6d}  {mean_error(arm):.4f}{"  official" if info["official"] else ""}')


def surfaces_text(score):
    return ' '.join(f'{name} {bias:+.3f}' for name, (bias, count) in zip(SURFACES, score['surfaces']) if count >= 100)


def g8_holds(score):
    bias, error, surface = {16: (0.15, 0.25, 0.20), 8: (0.25, 0.35, 0.30)}[score['steps']]
    return (abs(score['bias']) <= bias and score['error'] <= error
            and all(abs(value) <= surface for value, count in score['surfaces'] if count >= 100))


def report(reach, own):
    officials = [arm for arm, info in arms.items() if info['official'] and info['reach'] == reach and bars[arm]]
    candidate = max(officials or ['F1 + P', 'F1 + P, density'], key=lambda arm: (sum(bars[arm].values()), -mean_error(arm)))
    all_official = max((arm for arm in officials if '[OURS-part]' not in arm and not arm.startswith('O1x')),
                       key=lambda arm: (sum(bars[arm].values()), -mean_error(arm)), default='not run')
    print(f'\n== {reach}: {"official candidate" if officials else "the published form"} {candidate} (best all-official arm {all_official}); own form {own}')
    failures = [what for what, ok in bars[own].items() if not ok]
    print(f'W1 {"PASS" if not failures else "FAIL"}: {len(bars[own]) - len(failures)} of {len(bars[own])} gated bars')
    for what in failures:
        score = next((score for (block, cell, arm), score in scores.items() if arm == own and what.startswith(cell + ' ')), None)
        print('   fails', what, f'bias {score["bias"]:+.4f} L1 {score["error"]:.4f} {surfaces_text(score)}' if score and re.search(r' G[1246]$', what) else '')
    candidate_failures = [what for what, ok in bars[candidate].items() if not ok]
    print(f'   the candidate fails {len(candidate_failures)} of {len(bars[candidate])}')
    worse2, worse3, misses, better = [], [], [], collections.defaultdict(list)
    for (block, cell, arm), score in scores.items():
        if arm != own or block not in 'ABCDE':
            continue
        other = scores.get((block, cell, candidate))
        if other is None:
            continue
        margin = other['error'] + score['noise'] - score['error']
        line = f'{cell}: L1 {score["error"]:.4f} against {other["error"]:.4f} + {score["noise"]:.4f} (margin {margin:+.4f})'
        if score['steps'] == 32 and score['gated']:
            (worse2.append(line) if margin < 0 else None)
        if block == 'E':
            (worse3.append(line) if margin < 0 else None)
            if not g8_holds(score):
                misses.append(f'{cell}: bias {score["bias"]:+.4f} L1 {score["error"]:.4f} {surfaces_text(score)}')
        flat = score['scene'] in ('room r3', 'room+pole r3', 'room x5 r20', 'room+pole x5 r20')
        if flat and block in 'AE' and score['error'] < other['error'] - score['noise']:
            better[(score['scene'], score['config'])].append(score['steps'])
    print(f'W2 {"PASS" if not worse2 else "FAIL"}: worse than the candidate + V1 in {len(worse2)} gated cells at 32 steps')
    for line in worse2:
        print('   ', line)
    configs = sorted({score['config'] for (block, _, _), score in scores.items() if block == 'E'})
    scenes = ('room r3', 'room+pole r3', 'room x5 r20', 'room+pole x5 r20')
    strict = all(better[(scene, config)] for scene in scenes for config in configs) and bool(configs)
    loose = all(any(better[(scene, config)] for config in configs if '(shipped)' in config) for scene in scenes)
    print(f'W3 {"PASS" if not worse3 and not misses and strict else "FAIL"}: worse in {len(worse3)} cells at 16 / 8 steps, G8 numbers missed in {len(misses)};'
          f' better in every scene: strict (both configurations) {strict}, shipped alone {loose}')
    for line in worse3 + misses:
        print('   ', line)
    for scene in scenes:
        print('    better by more than V1:', scene, {config: sorted(set(better[(scene, config)]), reverse=True) for config in configs})


for reach, own in OWN.items():
    if own in arms and bars[own]:
        report(reach, own)

print('\n== shipped default (0.10 m, Auto on, Back-Face off), bias (L1) side / floor / back; 32 steps, then 16 and 8')
for scene in ('room r3', 'room+pole r3', 'room x5 r20', 'room+pole x5 r20'):
    print(scene)
    for arm in arms:
        cells = {score['steps']: score for (block, _, name), score in scores.items()
                 if name == arm and score['scene'] == scene and '(shipped)' in score['config'] and block in 'AE'}
        if 32 in cells:
            text = f'{cells[32]["bias"]:+.3f} ({cells[32]["error"]:.3f}) ' + ' / '.join(f'{bias:+.3f}' for bias, _ in cells[32]['surfaces'])
            low = '  '.join(f'{steps}: {cells[steps]["bias"]:+.3f} ({cells[steps]["error"]:.3f})' for steps in (16, 8) if steps in cells)
            print(f'  {arm:34s} {text}  | {low}  | E_all {cells[32]["all"][0]:+.3f}')
sys.exit(0 if valid else 1)
