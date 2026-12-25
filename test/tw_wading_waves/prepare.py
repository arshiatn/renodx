# The recorded river's two more inputs, behind tw_water_light's prepare.py: prepare.py <river's frame folder> <day frame folder> <that prepare.py's folder> <out folder>
import json, sys
from pathlib import Path
import numpy as np
folder, day, tools, out = sys.argv[1:5]
sys.path.insert(0, tools)
import frame
m, R, S, image, camera, night = frame.load(folder)
image(R[0]).astype(np.uint32).tofile(out + '/water_normal.bin')
# The day's sky cube, the copy the water draws have at t1.
sky = json.load(open(day + '/manifest.json'))['copies'][49507]
assert (sky['desc']['Width'], sky['desc']['ArraySize'], sky['desc']['MipLevels'], sky['desc']['Format']) == (256, 6, 9, 26)
data = b''
for index, part in enumerate(sky['subresources']):
    assert part['index'] == index and part['row_bytes'] == (256 >> (index % 9)) * 4
    data += Path(day, 'blobs', part['blob']).read_bytes()
Path(out, 'sky.bin').write_bytes(data)
print('sky', len(data))
