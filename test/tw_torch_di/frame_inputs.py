# One recorded frame's inputs for tests.cpp's real-frame gate, as raw planes with a size line each (inputs.txt), into a
# new folder. Usage: python -I frame_inputs.py <a D3D11 pass dump's frame folder> <a helper play's output_<f>_<i>_di.bin>
# <new folder>. From the pass dump (dlaa_helper-free: manifest.json, blobs): the first point-light draw's channel views
# t0-t2, its SSAO t4, its live depth-stencil and its pixel shader's b0-b2, and the ambient occlusion pass's own depth
# copy (t0). From the play (dlaa_helper\rt_recording.h's chunks): the two DI textures the helper wrote.
import json
import os
import struct
import sys

R24G8, R16F, BGRA8, R11G11B10 = 44, 54, 87, 26


def main(dump, play, folder):
    manifest = json.load(open(os.path.join(dump, 'manifest.json'), encoding='utf-8'))
    copies = manifest['copies']
    events = {}
    for event in manifest['events']:
        events.setdefault(event['name'], event['host'])
    light, occlusion = events['sss.lights'], events['ao.draw']
    os.makedirs(folder)
    lines = []

    def put(name, data, *size):
        with open(os.path.join(folder, name + '.bin'), 'wb') as file:
            file.write(data)
        lines.append(' '.join([name] + [str(value) for value in size]))

    def blob(index):
        entry = copies[index]
        with open(os.path.join(dump, 'blobs', entry['subresources'][0]['blob']), 'rb') as file:
            return file.read(), entry['desc']

    def texture(name, index, view_format, formats, texel_bytes):
        data, desc = blob(index)
        if view_format not in formats or len(data) != desc['Width'] * desc['Height'] * texel_bytes:
            sys.exit(f'{name}: format {view_format}, {len(data)} bytes of {desc["Width"]} x {desc["Height"]}')
        put(name, data, desc['Width'], desc['Height'])

    views = {slot: (index, view) for slot, index, view in light['ps']['srv']}
    for slot in range(3):
        texture(f'channel_{slot}', views[slot][0], views[slot][1][0], [BGRA8], 4)
    texture('ssao', views[4][0], views[4][1][0], [R16F], 2)
    texture('depth_stencil', light['om']['dsv'][0], copies[light['om']['dsv'][0]]['desc']['Format'], [R24G8], 4)
    index = next(index for slot, index, _ in occlusion['ps']['srv'] if slot == 0)
    if copies[index]['id'] == copies[light['om']['dsv'][0]]['id']:
        sys.exit('the ambient occlusion pass read the live depth-stencil, not a copy')
    texture('depth_copy', index, copies[index]['desc']['Format'], [R24G8], 4)
    for slot, name in ((0, 'camera'), (1, 'lighting'), (2, 'point_light')):
        data, _ = blob(next(row[1] for row in light['ps']['cb'] if row[0] == slot))
        put(name, data, len(data), 1)

    with open(play, 'rb') as file:
        file.seek(96)  # rt_recording.h FileHeader
        while True:
            kind, name_bytes, size = struct.unpack('<IIQ', file.read(16))
            if kind == 0:
                break
            name = file.read(name_bytes).decode()
            if kind == 3 and name in ('di_light_0', 'di_light_1'):
                dxgi, width, height = struct.unpack('<3I', file.read(32)[:12])
                if dxgi != R11G11B10:
                    sys.exit(f'{name}: format {dxgi}')
                put(name, file.read(size - 32), width, height)
            else:
                file.seek(size, 1)
    with open(os.path.join(folder, 'inputs.txt'), 'w', encoding='utf-8') as file:
        file.write('\n'.join(lines) + '\n')
    print('\n'.join(lines))


main(*sys.argv[1:4])
