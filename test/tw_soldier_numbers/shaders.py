# The game's shaders tw_soldier_numbers draws with (never in the repository): python -I shaders.py <the game's data folder>
# <its shader dump's cso folder> <out folder>. shaders.bin: the 8 soldier vertex shaders, and every pixel shader of the census (12-22) with
# four or more targets (the G-buffer's) whose inputs fit one of them; those the dump lacks are cut from blood.pack (the game hands over the
# first DXBC of an entry). shaders_tdd.bin, where the TDD mod's pack stands: its own 8 vertex shaders before the same pixel shaders and the
# 15 it has of its own (for multisampled targets).
# Not in either: 1,341 pixel shaders with one or two targets (forward-lit, overlays) fit the vertex shaders too, with 91 patterns of parts
# more. They are patched (bytes: 873 of 873 in the dump) but not drawn here; NVIDIA's form checks such a pattern before its first use.
import glob, os, struct, sys, zlib

VERTEX = '''
    5F9CD405 0ECFE74C DAC80ECC C2AA8FDA A691CFF4 372628AB EA1AEB0E 31B66A15
'''.split()
TDD_VERTEX = '''
    DC9FBA4A 76682C60 0D8C2A96 61DED001 25839CC5 FF473BE8 C9F9DBA5 65C0AE28
'''.split()
TDD_PIXEL = '''
    215FFA4C 31F4840E 50EA0BB4 5744428D 62BA6B37 69C07080 8031443A 88ECAF9A 9049D007 99E7C17A A1170369 B8EEA79E D96EA830 E3D1634E FAD05991
'''.split()
PIXEL = '''
    015AD59B 02BEF2ED 030FE2FF 04451F97 048A7794 078FE2F8 092FAE7D 0C6FF9DE 0CB448B3 0E00C067 1124A46A 11CD57DD 11EF5BB2 1259BC90 1581D9A8
    1581EC45 168730FF 17AA8426 1AC349E1 1B0A790C 1B33A204 1B80629C 1CC768B8 1EA6335C 1EC6B741 20C2F9F5 20C7AB1F 220C5180 23805C7C 239963D1
    23B830E4 24C09B83 2532BEB1 25C30DB1 28C3EAD4 29482F73 2B6C69FE 2B7D2720 2BE3B636 2C3EA513 2D4B1E78 2F00CD77 2F59B3DA 31D655F4 354FB5D6
    37191008 3782B858 3BCC202B 3BD3FC99 3D7ED953 3EA5229E 40593CDB 41293490 41311B0A 416891E1 45A698A6 474000C4 4804EBB2 4918D429 4E9EDE79
    4F795768 5120D9A4 51AD7D1B 55E5BD43 56DC88E4 574936AD 5761AEE1 5809731C 58BCF4AE 594D76EA 59D5D7F0 59F3A5EA 5B7A9F80 5C18A800 5EED3C36
    5F0A0FFD 5FEC953E 61730AA7 61CD6092 621FE74F 63309D37 64E867AF 6613B215 662F0547 67055FF1 677ECCFE 6AC2E023 6B07C7D5 6E215FB2 6EC2D95F
    706C6700 7115BA00 74198B0F 742B695C 74AAF9AD 7864CDC8 788B4A4E 7AC17F0A 7B01A295 7B046AB1 7D6AFE41 7E215D19 82FF1DB5 83C1DD32 8524F338
    865338E2 879A8AFD 896275FA 89EA028A 8A031046 8A1DBDD5 8AC23A52 8C501D38 8D6387CF 8D8F67DE 8DA18060 8F50BDF2 8F8048F4 8FCC1EE1 91AA95E1
    920E9860 93ADD354 93C95E3C 940D83F4 95BD2B3D 96167571 97E25705 98574542 99F547DE 9A0630CE 9A7A355E 9C38C3D8 9D2D0AFB 9D5903B6 9E8F8E74
    9EF52CAC 9F1EDB3B 9F97C9E2 A01EEF45 A0C5496C A1534802 A28DD268 A38BB33F A482BA91 A4C87797 A5F682EC A6AC0F81 A70C41EB A9582299 AAE91B95
    AEDDA803 AF579584 B60E543A B65C5EF7 B6A42293 B6B1AC58 B71C1D99 B866973E BA2A6179 BB381C44 BE51C839 BF56A91F C1822803 C2A6F2FD C3057069
    C3144AD4 C3728871 C4255BE2 C4D9C3CC C5E213AC C625583A C64A7A31 C6868D8A C85DD331 CAC1C443 CACD9B8E CB1AB32F CBADF846 CFF8C27E D2C68515
    D5668711 D57AB7C0 D5DC3322 D7F5A6DC DA7B1ABC DB17E286 DCC30AB7 DD85EE06 DE5373D7 DEBD1020 DF0C11B9 E06CE4C6 E076B1CF E0D9788D E143CF41
    E39EBF7B E4ECBF7D E5A5F801 E5A7FEE6 E7AE71FE E8E42C03 E91382B4 EBD63231 EC787961 ED40D015 ED4FC20F EDBF9EC6 EDCD6CC3 F6BED31B F73222D6
    F7561E3A FBD501F7 FBD6E489 FDB701A0 FF1C02CC FF9A9D05
'''.split()


def pack_entries(path):
    # A PFH4 / PFH5 pack: its header, its file index, then the files one behind the other.
    with open(path, 'rb') as f:
        head = f.read(64)
        magic, (flags, _, pack_index, count, file_index) = head[:4], struct.unpack_from('<5I', head, 4)
        start = 0x1C + (20 if magic == b'PFH5' and flags & 0x100 else 0) + pack_index
        f.seek(0)
        index = f.read(start + file_index)
        at, offset = start, start + file_index
        for _ in range(count):
            size = struct.unpack_from('<I', index, at)[0]
            at += 4 + (4 if flags & 0x40 else 0) + (1 if magic == b'PFH5' else 0)
            end = index.index(b'\0', at)
            if index[at:end].lower().endswith(b'.fxc'):
                f.seek(offset)
                yield f.read(size)
            at, offset = end + 1, offset + size


def find(names, code, pack):
    missing = set(names) - set(code)
    for blob in pack_entries(pack) if missing else ():
        at = blob.find(b'DXBC')
        if at < 0:
            continue
        shader = blob[at:at + struct.unpack_from('<I', blob, at + 24)[0]]
        name = '%08X' % zlib.crc32(shader)
        if name in missing:
            code[name] = shader
    missing -= set(code)
    if missing:
        sys.exit('not found: ' + ' '.join(sorted(missing)))


def write(path, vertex, pixel, code):
    with open(path, 'wb') as f:
        f.write(struct.pack('<I', len(vertex) + len(pixel)))
        for stage, names in ((0, vertex), (2, pixel)):
            for name in names:
                f.write(struct.pack('<2I32s', stage, len(code[name]), name.encode()) + code[name])
    print(len(vertex), 'vertex shaders,', len(pixel), 'pixel shaders in', path)


data, dump, out = sys.argv[1:4]
have = {name[2:10].upper(): os.path.join(dump, name) for name in os.listdir(dump) if name.endswith('.cso')}
code = {h: open(have[h], 'rb').read() for h in VERTEX + PIXEL if h in have}
find(VERTEX + PIXEL, code, os.path.join(data, 'blood.pack'))
write(os.path.join(out, 'shaders.bin'), VERTEX, PIXEL, code)
for pack in glob.glob(os.path.join(data, 'tdd_pack1_main*.pack'))[:1]:
    find(TDD_VERTEX + TDD_PIXEL, code, pack)
    write(os.path.join(out, 'shaders_tdd.bin'), TDD_VERTEX, PIXEL + TDD_PIXEL, code)
