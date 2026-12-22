import re
import sys

# The tiled lighting cs 0x897232B5 (or its permutation 0x488BF732) for more than 255 lights: python -I raise.py light.asm raised.asm LIGHTS [PER_TILE]
# LIGHTS: the most lights a frame (the culling loop's end); PER_TILE: the most an 8x8-pixel tile keeps (its groupshared
# opaque list, the shading loops' counts; default LIGHTS; 255: the game's per tile, cheap).
src, dst, lights = sys.argv[1], sys.argv[2], int(sys.argv[3])
per_tile = int(sys.argv[4]) if len(sys.argv) > 4 else lights
lines = open(src, encoding='utf-8').read().splitlines()


def find(text, start=0):
    hits = [i for i in range(start, len(lines)) if lines[i].strip() == text]
    assert hits, text
    return hits[0]


def check(index, text):
    assert lines[index].strip() == text, (index + 1, lines[index], text)


# No register r25 / r26 use before the shading (the saves below use them).
assert not any(re.search(r'\br2[56]\.', line) for line in lines[:1100]), 'r25 / r26 in use early'

# 1. The opaque list's empty marker: above every light index (the 64-wide sort is unsigned). The opaque list holds as
# many lights as there are (groupshared: lights x 4 bytes; the transparent list stays 255, 8-bit in its buffer).
init = find('store_structured g2.x, r0.x, l(0), l(255)')
lines[init] = lines[init].replace('l(255)', 'l(-1)')
opaque_list = find('dcl_tgsm_structured g2, 4, 255')
lines[opaque_list] = f'dcl_tgsm_structured g2, 4, {per_tile}'
assert per_tile * 4 + 255 * 4 + 16 <= 32768, 'groupshared memory'

# 2. Round 4 (indices 192-254) reuses r0.z, r0.w, r2.x, r2.z, r4.x: save them first.
round4_gate = find('ult r5.w, r5.z, l(255)')
check(round4_gate - 2, 'not r5.w, r6.x')
save_at = round4_gate - 2
saves = ['mov r25.xy, r0.zwzz', 'mov r25.z, r2.x', 'mov r25.w, r2.z', 'mov r26.xyzw, r4.xyzw']

# 3. After round 4: restore, wait for the game's lights, then lights 255 .. lights - 1 (64 threads), opaque list only.
sort_sync = find('sync_g_t', round4_gate)
check(sort_sync + 1, 'and r4.xyzw, r0.xxxx, l(62, 2, 61, 4)')
# Round 2's culling of one light (index r5.z, type r5.x) up to its inside flag r8.w.
round2_body_begin = find('ld_structured_indexable(structured_buffer, stride=80)(mixed,mixed,mixed,mixed) r6.yz, r5.z, l(8), t38.xxyx')
round2_body_end = find('ine r5.x, r5.x, l(4)', round2_body_begin)
body = [line.strip() for line in lines[round2_body_begin:round2_body_end]]
assert not any(re.search(r'\br5\.\w*y', line.split(',')[0]) for line in body), 'round body writes r5.y'
extra = [
    'mov r0.zw, r25.xxxy', 'mov r2.x, r25.z', 'mov r2.z, r25.w', 'mov r4.xyzw, r26.xyzw',
    'sync_g_t',
    'iadd r13.x, r0.x, l(255)',
    'loop',
    f'  uge r13.y, r13.x, l({lights})',
    '  breakc_nz r13.y',
    '  mov r5.z, r13.x',
    '  ld_structured_indexable(structured_buffer, stride=80)(mixed,mixed,mixed,mixed) r5.x, r5.z, l(0), t38.xxxx',
    '  breakc_z r5.x',
] + ['  ' + line for line in body] + [
    '  max r6.y, r6.z, r6.y',
    '  ge r6.y, r6.y, r0.z',
    '  and r6.y, r6.y, r8.w',
    '  not r6.z, r2.x',
    '  and r6.y, r6.z, r6.y',
    '  if_nz r6.y',
    '    imm_atomic_iadd r7.x, g0, l(0), l(1)',
    f'    ult r7.y, r7.x, l({per_tile})',
    '    if_nz r7.y',
    '      store_structured g2.x, r7.x, l(0), r5.z',
    '    endif',
    '  endif',
    '  iadd r13.x, r13.x, l(64)',
    'endloop',
]

# 4. The shading loops read at most the list's entries (the count also counts appends that did not fit).
clamps = []
for text, register in (('ld_raw r4.w, l(0), g0.xxxx', 'r4.w'), ('ld_raw r0.x, l(0), g0.xxxx', 'r0.x')):
    start = 0
    while True:
        hits = [i for i in range(start, len(lines)) if lines[i].strip() == text]
        if not hits:
            break
        clamps.append((hits[0], f'umin {register}, {register}, l({per_tile})'))
        start = hits[0] + 1
assert len(clamps) == 3, clamps
# 5. Each shading loop reads its next entry at min(i, 254) (the list's last slot): at the list's last slot instead.
index_clamps = [i for i in range(len(lines)) if re.fullmatch(r'imin r\d+\.\w, r\d+\.\w, l\(254\)', lines[i].strip())]
assert len(index_clamps) == 3, index_clamps
for i in index_clamps:
    lines[i] = lines[i].replace('l(254)', f'l({per_tile - 1})')

# 6. The saves need r25 / r26 (0x488BF732 declares 26 registers, 0x897232B5 already 27).
temps = next(i for i, line in enumerate(lines) if line.strip().startswith('dcl_temps '))
lines[temps] = f'dcl_temps {max(int(lines[temps].split()[1]), 27)}'

# Insert from the bottom up so the indices stay valid.
inserts = [(save_at, saves, 'before'), (sort_sync, extra, 'before')] + [(i, [t], 'after') for i, t in clamps]
for index, new_lines, where in sorted(inserts, key=lambda item: item[0], reverse=True):
    at = index if where == 'before' else index + 1
    lines[at:at] = new_lines
open(dst, 'w', encoding='utf-8', newline='\n').write('\n'.join(lines))
print('ok', len(body), 'body lines,', len(clamps), 'clamps')
