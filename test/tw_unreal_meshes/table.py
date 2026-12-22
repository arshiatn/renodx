# Bar A1's part without a card: the finder over every shipped shader (finder.cpp's lines) = the expected table (a reader of the
# listings, written apart from it: one entry a shader, row, T, O, l2w, kind), but for the shaders named in the third file, which the
# table calls still although their wind buffer moves them. table.py <finder's lines> <expected json> [<still but wind>]
import json
import sys

# The table's 9 corrected entries, each by its name; every other shader is held to the table as written.
# The table names no transform slot for these; the listings read it in the slot after the origin's.
TRANSFORM_AFTER_ORIGIN = {'26A3040B', '280F6B36', '28F7998E', '8EE1DC2E', 'AECE9C02', 'EEB3B586', '5ACDB3A7'}
# These have neither an origin nor a transform: the finder must refuse them (98FAA715 is in no dump folder: accepted absent).
REFUSED = {'98FAA715', '5782906B'}

found = {}
for line in open(sys.argv[1]):
    name, *values = line.split()
    found[name.upper()] = [int(value) for value in values]
expected = json.load(open(sys.argv[2]))
wind_too = set(open(sys.argv[3]).read().split()) if len(sys.argv) > 3 else set()
wrong = []
counts = {'shaders': len(found), 'expected': len(expected), 'instanced': 0, 'placed': 0, 'number alone': 0, 'placed without a fade': 0, 'moving': 0}
for name, entry in expected.items():
    if name in REFUSED:
        if entry['O'] or entry['T'] or (found[name][5] if name in found else name != '98FAA715'):
            wrong.append((name, 'not refused', found.get(name)))
        continue
    if name not in found:
        wrong.append((name, 'not in the dump'))
        continue
    row, origin, transform, thing, wind, instanced, time, plain, placed, fades = found[name]
    moves = bool(time or wind != 255)
    want = (entry['row'], int(entry['O'][1:]) if entry['O'] else 255, int(entry['T'][1:]) if entry['T'] else 255,
            int(entry['l2w'][0]) if entry['l2w'] else 255)
    if name in TRANSFORM_AFTER_ORIGIN:
        if entry['T']:
            wrong.append((name, 'corrected, but the table names its transform'))
        want = (*want[:2], want[1] + 1, want[3])
    if (row, origin, transform, thing) != want or not instanced:
        wrong.append((name, 'slots', (row, origin, transform, thing), want, instanced))
    if moves != (entry['kind'] in ('GT', 'TREE') or name in wind_too):
        wrong.append((name, 'moves', moves, entry['kind'], name in wind_too))
for name, values in found.items():
    counts['instanced'] += values[5]
    counts['placed'] += values[8]
    counts['placed without a fade'] += values[8] and not values[9]
    counts['number alone'] += values[0] != 0 and not values[5]
    counts['moving'] += values[8] and bool(values[6] or values[4] != 255)
    if values[5] and name not in expected:
        wrong.append((name, 'not in the table', values))
print(counts)
for entry in wrong[:40]:
    print(*entry)
print('A1 table:', 'PASS' if not wrong else f'FAIL ({len(wrong)})')
sys.exit(bool(wrong))
