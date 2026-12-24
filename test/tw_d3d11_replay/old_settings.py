# old_settings.ps1's frames and verdict: replay.exe reads ao.settings of dumps shorter than today's ShaderInjectData or as long: its nine gtvb_
# floats are read no more, their places are kept.
#   old_settings.py make <an AO dump's frame> <folder> <embed\0xBD389EF1.cso of the build before>
#       <folder>\longer and <folder>\longer2: the frame (its blobs linked, never written) with ao.settings in the 119 float layout, a
#       value of its own in each of the nine, units_per_metre 1 and 2, its frame's noise code (the dump's is an older noise's:
#       frame % 64) and today's ssao00 replacement as its host shader (the build before knows no older one).
#   old_settings.py judge <folder of the runs' logs>
import json, os, re, shutil, struct, sys
from pathlib import Path

SSAO_FRAME = 76  # its float in ShaderInjectData
TILE_TURNS = 6  # noise.h


def make(frame, folder, host):
    manifest = json.loads((frame / 'manifest.json').read_text('utf-8'))
    draws = [event for event in manifest['events'] if event['name'] == 'ao.draw']
    assert len(draws) == 1, f'{len(draws)} ao.draw events'
    settings_copy, shader_copy = draws[0]['bytes']['ao.settings'], draws[0]['host']['ps']['shader']
    old = (frame / 'blobs' / manifest['copies'][settings_copy]['subresources'][0]['blob']).read_bytes()
    assert len(old) == 106 * 4, f'ao.settings is {len(old)} bytes, 424 wanted'
    values = draws[0]['values']
    assert values['ao.temporal'] and 'ao.noise' not in values, 'a dump from before 12-20 with Temporal Smoothing wanted'
    assert struct.unpack_from('<f', old, SSAO_FRAME * 4)[0] == values['ao.frame'] % 64, 'ssao_frame is not at its place'
    old = old[:SSAO_FRAME * 4] + struct.pack('<f', 1 + values['ao.frame'] % TILE_TURNS) + old[SSAO_FRAME * 4 + 4:]
    for name, units in (('longer', 1.0), ('longer2', 2.0)):
        out = folder / name
        if out.exists():
            shutil.rmtree(out)
        (out / 'blobs').mkdir(parents=True)
        for blob in (frame / 'blobs').iterdir():
            try:
                os.link(blob, out / 'blobs' / blob.name)
            except OSError:  # another disk
                shutil.copyfile(blob, out / 'blobs' / blob.name)
        # The nine read no more, then ssao_sky, sdr_linear_output, game_mid_tones (3: read as units_per_metre one field off) and it.
        longer = old + struct.pack('<13f', *range(11, 20), 0.0, 0.0, 3.0, units)
        for index, data, tag in ((settings_copy, longer, 'settings'), (shader_copy, host, 'host')):
            blob = f'old{tag}_{len(data)}.bin'
            (out / 'blobs' / blob).write_bytes(data)
            entry = manifest['copies'][index]
            entry['desc'] = {'bytes': len(data)}
            entry['subresources'][0].update(blob=blob, width=len(data), row_bytes=len(data))
        (out / 'manifest.json').write_text(json.dumps(manifest), 'utf-8')
        shutil.copyfile(frame / 'done.txt', out / 'done.txt')
    print('made', folder)


def judge(folder):
    # Per run: its log, and whether its picture must equal the build before's (None: that build's own run).
    runs = (('before', None), ('before2', None), ('longer', True), ('longer2', True), ('dump', True), ('units', False), ('fault', False), ('noise', False))
    good = True
    for name, equal in runs:
        path = folder / f'{name}.txt'
        text = path.read_text('utf-8-sig', 'replace') if path.exists() else ''
        ran = re.search(r'ao\.draw#\d+ verdict: (?!UNJUDGED)', text) and re.search(r'ao\.draw#\d+ callback: PASS', text)
        lines = re.findall(r'ao\.draw#\d+ against (ao\.\w+): (equal|DIFFERS)', text)
        picture = dict(lines).get('ao.target')
        if equal is None:
            ok = bool(ran)
        elif equal:
            ok = bool(ran) and picture == 'equal' and dict(lines).get('ao.raw') == 'equal' and all(state == 'equal' for _, state in lines)
        else:
            ok = bool(ran) and picture == 'DIFFERS'
        good = good and ok
        print(f"{'ok  ' if ok else 'FAIL'} {name}: ran {bool(ran)}, wanted {'a run' if equal is None else 'equal' if equal else 'DIFFERS'}; "
              + ', '.join(f'{output} {state}' for output, state in lines))
    print('OLD SETTINGS', 'PASS' if good else 'FAIL')
    return good


if sys.argv[1] == 'make':
    make(Path(sys.argv[2]), Path(sys.argv[3]), Path(sys.argv[4]).read_bytes())
elif not judge(Path(sys.argv[2])):
    sys.exit(1)
