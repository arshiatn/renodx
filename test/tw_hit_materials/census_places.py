# The shader census's places for tests.cpp's part R: every G-buffer writer's and terrain accumulator's textures, constant
# buffers and used constants (fxc's own listing of each shader, read by the census: not by twattila/dxbc.hpp).
#   python -I census_places.py <shader_census> <out.tsv>
# Rows: hash, "shader" once; hash, "texture" | "buffer" | "constant", name, slot; a constant: its buffer, name, offset.
import json
import sys
from pathlib import Path

census, out = Path(sys.argv[1]), Path(sys.argv[2])
rows = {}
for name in ('census_twattila.jsonl', 'census_twattila_tdd.jsonl'):
    for line in open(census / name, encoding='utf-8'):
        shader = json.loads(line)
        if shader['stage'] != 'ps' or sum(output['name'] == 'SV_Target' for output in shader['outputs']) < 3:
            continue
        shader_hash = shader['hash']
        lines = [(shader_hash, 'shader', '-', 0)]  # also of a writer without a texture or a constant
        for binding in shader['bindings']:
            if binding['type'] == 'texture':
                lines.append((shader_hash, 'texture', binding['name'], int(binding['slot'].lstrip('t'))))
            elif binding['type'] == 'cbuffer':
                lines.append((shader_hash, 'buffer', binding['name'], int(binding['slot'].lstrip('cb'))))
        for buffer, variables in shader['cbuffers'].items():
            for variable in variables:
                if variable['used']:
                    lines.append((shader_hash, 'constant', buffer, variable['var'], variable['offset']))
        rows.setdefault(shader_hash, lines)
with open(out, 'w', newline='\n') as f:
    for lines in rows.values():
        for line in lines:
            f.write('\t'.join(map(str, line)) + '\n')
print(len(rows), 'writers,', sum(map(len, rows.values())), 'rows')
