"""The game's tiled lighting shaders for up to 4096 lights, as the add-on's headers (src/games/rysesonofrome).

python -I make_headers.py CMD_DECOMPILER WORK_FOLDER 0x897232B5=GAME.cso 0x488BF732=GAME.cso [--write]
Each: 3Dmigoto's cmd_Decompiler -d, tiled_lights_raise.py (4096 lights, 255 a tile), then -a --copy-reflection with the
game's shader. Without --write: exit 1 when a header in the repository holds other bytes. The game's shaders are not in the
repository: ShaderCache.pak's bytes from an own dump.
"""
import pathlib
import re
import shutil
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
GAME = HERE.parents[1] / 'src' / 'games' / 'rysesonofrome'
HEADERS = {'0x897232B5': 'tiled_lights_cs.h', '0x488BF732': 'tiled_lights_488bf732_cs.h'}

write = '--write' in sys.argv
decompiler, work, *shaders = [argument for argument in sys.argv[1:] if argument != '--write']
work = pathlib.Path(work)
work.mkdir(parents=True, exist_ok=True)
different = 0
for shader in shaders:
    shader_hash, source = shader.split('=', 1)
    header = GAME / HEADERS[shader_hash]
    game = work / f'{shader_hash}.cs_5_0.cso'
    shutil.copyfile(source, game)
    raised = work / f'{shader_hash}.raised.asm'
    for command in ([decompiler, '-d', str(game)],
                    [sys.executable, '-I', str(HERE / 'tiled_lights_raise.py'), str(game.with_suffix('.asm')), str(raised), '4096', '255'],
                    [decompiler, '-a', '--copy-reflection', str(game), str(raised)]):
        subprocess.run(command, check=True, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=60)
    code = raised.with_suffix('.shdr').read_bytes()
    text = header.read_text(encoding='utf-8')
    before, rest = re.split(r'(?<=CODE = \{\n)', text, maxsplit=1)
    after = rest[rest.index('};\n'):]
    committed = bytes(int(value, 16) for value in re.findall(r'0x([0-9A-F]{2})', rest[:rest.index('};\n')]))
    same = committed == code
    print(f'{shader_hash}: {len(code)} bytes, {header.name} {"the same" if same else "DIFFERENT"}')
    different += not same
    if write and not same:
        rows = ['    ' + ', '.join(f'0x{value:02X}' for value in code[start:start + 24]) + ',\n' for start in range(0, len(code), 24)]
        before = re.sub(r'std::array<uint8_t, \d+> CODE', f'std::array<uint8_t, {len(code)}> CODE', before)
        header.write_text(before + ''.join(rows) + after, encoding='utf-8', newline='\n')
sys.exit(1 if different and not write else 0)
