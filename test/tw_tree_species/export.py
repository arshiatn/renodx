"""Every far card's draw of an every-draw dump, for tests.cpp: python -I export.py <dump frame> <out folder>. Read only on the dump.
out: draws.txt (one line a different draw: trees, corner buffer, stride, offset, index buffer, DXGI format, offset, first index, base vertex, the
pictures of slots 0 and 1; then the pictures of slot 0 at leaf and trunk draws; then the corners those draws read) and the pictures."""
import collections
import json
import pathlib
import sys

CARD_SHADERS = {0x4D50E1C7, 0x398BD3DF, 0xB2585ABA}
PLANT_SHADERS = {0x46C616F0: 75, 0x5B880546: 75, 0xCABCB9D1: 75, 0x77B993FD: 74, 0xB8C3E83D: 74, 0x6EEF4062: 74}

frame = pathlib.Path(sys.argv[1])
out = pathlib.Path(sys.argv[2])
out.mkdir(parents=True, exist_ok=True)
manifest = json.load(open(frame / 'manifest.json', encoding='utf-8'))
copies = manifest['copies']
buffers = {}
pictures = {}


def buffer(index):
    if index not in buffers:
        buffers[index] = (frame / 'blobs' / copies[index]['subresources'][0]['blob']).as_posix()
    return buffers[index]


def picture(index):
    """Its finest mip without the rows' padding, in a file: width, height, block bytes, path."""
    if index not in pictures:
        sub = copies[index]['subresources'][0]
        across = max(1, (sub['width'] + 3) // 4)
        down = max(1, (sub['height'] + 3) // 4)
        blob = (frame / 'blobs' / sub['blob']).read_bytes()
        block = 16 if sub['row_bytes'] >= across * 16 else 8
        rows = b''.join(blob[row * sub['row_bytes']:row * sub['row_bytes'] + across * block] for row in range(down)) if sub['rows'] == down else b''
        path = out / f'picture_{index}.bin'
        path.write_bytes(rows)
        pictures[index] = f"{sub['width']} {sub['height']} {block} {path.as_posix()}"
    return pictures[index]


draws = collections.Counter()
leaves = set()
near = collections.Counter()
seen = collections.Counter()
for event in manifest['events']:
    shader = int(event['values'].get('vs', '0') or '0', 16)
    seen[shader] += 1
    if shader not in CARD_SHADERS and shader not in PLANT_SHADERS:
        continue
    host = event['host']
    draw = host['draw']
    vb = {slot[0]: slot for slot in host['ia']['vb']}
    ib = host['ia']['ib']
    bound = {slot[0]: slot[1] for slot in host['ps']['srv']}
    if shader in CARD_SHADERS:
        draws[(vb[0][1], vb[0][2], vb[0][3], ib[0], ib[1], ib[2], draw['first_index'], draw['vertex_offset'], bound.get(0, -1), bound.get(1, -1))] += draw['instance_count']
    else:
        if 0 in bound:
            leaves.add(bound[0])
        near[(vb[0][1], vb[0][2], vb[0][3], draw['vertex_offset'], PLANT_SHADERS[shader])] += 1
if not draws:
    print('no far card: the vertex shaders of this dump:', [(hex(a), b) for a, b in seen.most_common(12)], '\nan event:', json.dumps(manifest['events'][len(manifest['events']) // 2])[:1500])
    sys.exit(1)
number = {index: at for at, index in enumerate(sorted({key[0] for key in draws} | {key[3] for key in draws} | {key[0] for key in near}))}
with open(out / 'draws.txt', 'w', encoding='ascii') as file:
    print(len(number), file=file)
    for index in number:
        print(buffer(index), file=file)
    used = sorted({key[8] for key in draws if key[8] >= 0} | {key[9] for key in draws if key[9] >= 0})
    print(len(used), file=file)
    for index in used:
        print(index, picture(index), file=file)
    print(len(draws), file=file)
    for key, count in draws.items():
        print(count, number[key[0]], key[1], key[2], number[key[3]], *key[4:], file=file)
    print(len(leaves), file=file)
    for index in sorted(leaves):
        print(index, picture(index), file=file)
    print(len(near), file=file)
    for key, count in near.items():
        print(number[key[0]], *key[1:], file=file)
print('cards', sum(draws.values()), 'different', len(draws), 'leaf pictures', len(leaves), 'leaf meshes', len(near))
