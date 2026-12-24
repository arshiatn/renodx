# The add-on's compiled tone mapper 0x30A1D40D (fxc's own instructions, listing.py) and the game's, on every level's grade.
import csv, os, subprocess
import numpy as np
import listing

F = np.float32
HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, '..', '..'))
GAME = os.path.join(REPO, 'src', 'games', 'divinityoriginalsinenhanced')
PEAK = 1000 / 203
ONE = (1., 1., 1.)
PLAY = (.22, .18, .2, 1.1, ONE, ONE)      # traced: a save of act 2 / 3
MENU = (.48, .14, .62, 1.14, ONE, ONE)    # traced: the main menu
SDR, EXTENDED, PSYCHO35 = 0, 1, 2

# shared.h's fields in their order, each with its row's default
FIELDS = dict(peak_white_nits=1000, diffuse_white_nits=203, graphics_white_nits=203, swap_chain_encoding=0, rendering_mode=1,
              gamma_correction=1, hue_clip=.9, highlight_saturation_shift=.5, bloom=1, vignette=1, depth_of_field=1, sun_shadow_softness=1,
              v35_exposure=1, v35_highlights=1, v35_shadows=1, v35_contrast=1, v35_highlight_contrast=1, v35_shadow_contrast=1, v35_flare=0,
              v35_saturation=1, v35_dechroma=0, v35_highlight_saturation=1, v35_roll_off=1, v35_gamut_compression=1)


def check_fields():
    text = open(os.path.join(GAME, 'shared.h'), encoding='utf8').read().split('struct ShaderInjectData {')[1].split('};')[0]
    found = [line.split('float ')[1].split(';')[0] for line in text.split('\n') if line.strip().startswith('float ')]
    assert found == list(FIELDS), 'shared.h and FIELDS differ: %s' % (set(found) ^ set(FIELDS),)


def injection(**values):
    row = np.zeros((8, 4), F)
    for index, (name, default) in enumerate(FIELDS.items()):
        row.reshape(-1)[index] = values.get(name, default)
    assert not set(values) - set(FIELDS), values
    return row


def compile_shader(fxc, source, out, replace=(), flags=()):
    """fxc as the build calls it; `replace`: (file, old, new) planted faults, on copies of the sources beside `out`."""
    root = GAME
    if replace:
        games = os.path.join(out + '_src', 'src', 'games')
        import shutil
        shutil.rmtree(out + '_src', ignore_errors=True)
        for folder in ('src/games/divinityoriginalsinenhanced', 'src/games/twattila', 'src/games/rysesonofrome', 'src/shaders'):
            for base, _, names in os.walk(os.path.join(REPO, folder)):
                for name in names:
                    if name.endswith(('.hlsl', '.hlsli', '.h')):
                        target = os.path.join(out + '_src', os.path.relpath(os.path.join(base, name), REPO))
                        os.makedirs(os.path.dirname(target), exist_ok=True)
                        shutil.copyfile(os.path.join(base, name), target)
        for name, old, new in replace:
            path = os.path.join(games, name)
            text = open(path, encoding='utf8').read()
            assert text.count(old) == 1, 'planted fault: %d times in %s: %s' % (text.count(old), name, old)
            open(path, 'w', encoding='utf8').write(text.replace(old, new))
        root = os.path.join(games, 'divinityoriginalsinenhanced')
    result = subprocess.run([fxc, os.path.join(root, source), '/T', 'ps_5_0', '/D', '__SHADER_TARGET_MAJOR=5', '/D', '__SHADER_TARGET_MINOR=0',
                             *flags, '/Gec', '/nologo', '/O3', '/Qstrip_reflect', '/Lx', '/E', 'main', '/Fo', out + '.cso', '/Fc', out + '.asm'],
                            capture_output=True, text=True, stdin=subprocess.DEVNULL)
    if replace:
        shutil.rmtree(out + '_src', ignore_errors=True)
    if result.returncode != 0:
        raise SystemExit('fxc: %s\n%s' % (source, (result.stdout + result.stderr)[-2000:]))
    return listing.load(out + '.asm')


def saturation_matrix(amount):
    return (1 - amount) * np.tile(np.array([.3086, .6094, .0820]), (3, 1)) + amount * np.eye(3)


def grade_constants(grade, fade=0.):
    a, b, d, saturation, source, target = grade
    buffer = np.zeros((7, 4), F)
    buffer[0] = [a, b, d, fade]
    buffer[1:4, :3] = saturation_matrix(saturation)
    buffer[4, 3] = 1
    buffer[5, :3] = source
    buffer[6, :3] = target
    return buffer


def run(shader, scene, grade, fade=0., **values):
    """The shader's output (gamma 2.2, its alpha) for each row of `scene`."""
    scene = np.atleast_2d(np.asarray(scene, float))
    texels = np.concatenate([scene, np.ones((len(scene), 1))], 1).astype(F)
    return listing.run(shader, len(scene), {0: grade_constants(grade, fade), 10: injection(**values)},
                       {0: np.zeros((len(scene), 4), F)}, lambda slot, uv, op: texels).o[0].astype(float)


def linear(encoded):
    return np.sign(encoded) * np.abs(encoded) ** 2.2


def levels(table):
    """Every different grade of the game's levels -> the levels that have it (atmospheres_lsf.tsv, read from the game's files)."""
    key = 'PostProcessing.'
    colour = lambda text: tuple(float(v) for v in text.split())
    sets = {}
    for row in csv.DictReader(open(table, encoding='utf8'), delimiter='\t'):
        if row[key + 'FTMShoulderStrength']:
            grade = (float(row[key + 'FTMShoulderStrength']), float(row[key + 'FTMLinearStrength']), float(row[key + 'FTMToeStrength']),
                     float(row[key + 'Saturation']), colour(row[key + 'SourceColor']), colour(row[key + 'TargetColor']))
            sets.setdefault(grade, []).append(row['file'].split('Levels/')[1].replace('/Atmosphere/', '/').replace('.lsf', ''))
    return sets


LUMINANCE = np.array([.2126729, .7151522, .0721750])
BT2020 = np.array([[.6274039, .3292830, .0433131], [.0690973, .9195404, .0113623], [.0163914, .0880133, .8955953]])
OKLAB_1 = np.array([[.4122214708, .5363325363, .0514459929], [.2119034982, .6806995451, .1073969566], [.0883024619, .2817188376, .6299787005]])
OKLAB_2 = np.array([[.2104542553, .7936177850, -.0040720468], [1.9779984951, -2.4285922050, .4505937099], [.0259040371, .7827717662, -.8086757660]])


def oklab(colour): return np.cbrt(colour @ OKLAB_1.T) @ OKLAB_2.T
def hue(lab): return np.degrees(np.arctan2(lab[:, 2], lab[:, 1]))
def chroma(lab): return np.hypot(lab[:, 1], lab[:, 2])
def hue_difference(a, b): return (a - b + 180) % 360 - 180


def hsv(h, s, v=1.):
    h = np.asarray(h, float)
    channels = [(1 - np.asarray(s)) + np.asarray(s) * np.clip(abs(((h / 60 + k) % 6) - 3) - 1, 0, 1) for k in (0, 4, 2)]
    return np.stack(np.broadcast_arrays(*channels), -1) * (np.reshape(v, (-1, 1)) if np.ndim(v) else v)
