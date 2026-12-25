# VFX Brightness's patched effect shaders (tests.cpp "patch") against the game's own, both as fxc lists them, run in plain
# arithmetic (listing.py) on random textures, constants and vertices.
# python -I vfx.py <fxc> <the game's compiled shaders> <the patched ones' folder> <work folder>
import concurrent.futures, glob, os, re, subprocess, sys
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np
import listing

F = np.float32
N = 300
fxc, census, patched, work = sys.argv[1:5]
os.makedirs(work, exist_ok=True)
source = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'src', 'games', 'divinityoriginalsinenhanced', 'vfx_patch.hpp')).read()
OPENED = {h: int(i) for h, i in re.findall(r'\.hash = 0x(\w{8}), \.instruction = (\d+)', source)}


def dump(path, out):
    subprocess.run([fxc, '/nologo', '/dumpbin', '/Lx', path, '/Fc', out], stdin=subprocess.DEVNULL, capture_output=True, check=True)
    return listing.load(out)


def run(shader, gain, limit, reach, textures=11, **options):
    """`reach`: the constants lie between .2 and it; below 0, between it and its size, another set for each value."""
    rng = np.random.default_rng(3 if reach > 0 else int(-100 * reach))
    cb = {slot: rng.uniform(min(.2, reach), abs(reach), (64, 4)).astype(F) for slot in range(14)}
    cb[9] = np.array([[gain, limit, 0, 0]], F)
    inputs = {k: (rng.uniform(0, 1, (N, 4)) * max(1, abs(reach) / 4)).astype(F) for k in range(16)}
    out = listing.run(shader, N, cb, inputs, lambda slot, uv, op: np.random.default_rng(slot + textures).uniform(0, 1, (N, 4)).astype(F), **options).o
    if 'whole' in shader: out[0, :, :3] *= F(gain)  # planted: the gain on the finished target, the fog in it too
    return out


def same(a, b):
    return np.array_equal(np.nan_to_num(a, nan=-7.), np.nan_to_num(b, nan=-7.))


def check(name, game, ours, uncut=True):
    """What is wrong with a patched shader, '' when nothing. `uncut`: also the opened clamp's own check."""
    for reach in (1.2, 20.):
        if not same(run(game, 1, 1, reach), run(ours, 1, 1, reach)): return 'gain 1 is not the game'
    # inputs that light it: most with small constants, the sun beams with large ones, the light shafts (a cone around the eye) with signed ones
    for reach in (1.2, 20., *np.linspace(-1, -9, 401)):
        base = run(game, 1, 1, reach)
        if (base[0, :, :3] > 0).any(): break
    none, two = run(ours, 0, 1, reach), run(ours, 2, 1, reach)
    if not (same(base[0, :, 3], two[0, :, 3]) and same(base[0, :, 3], none[0, :, 3])): return 'opacity changed'
    if not same(base[1:], two[1:]): return 'another target changed'
    ok = np.isfinite(base[0, :, :3]).all(1) & (abs(base[0, :, :3]) < 1e4).all(1)
    if not ok.any(): return 'no finite pixel'
    b, n, t = (v[0, ok, :3].astype(float) for v in (base, none, two))
    if same(b, t): return 'the gain does nothing'
    # not where a clamp of the game's after it (max with 0) holds the colour
    free = (b > 0) & (n > 0) & (t > 0) | (n == 0)
    if (abs((t - b) - (b - n))[free] > 1e-4 * (1 + abs(b[free]))).any(): return 'not linear'
    # without its light only the fog is left (the god rays' pass: the scene): no texture shows
    if name != '940951FA' and not same(none[0, ok, :3], run(ours, 0, 1, reach, 77)[0, ok, :3]): return 'light without the gain'
    # the fog's own colour stays without the light
    if has_fog(name, game) and not (n > 0).any(): return 'the fog took the gain'
    if uncut and name in OPENED:
        # the game's program with that one saturate taken off (its max with 0 kept)
        line = game['ins'][OPENED[name]][0]
        wanted, opened = run(game, 1, 1, 20., nosat=(line,)), run(ours, 1, 65504, 20.)
        if not same(wanted, opened): return 'the opened clamp is not the game without its cut'
        if same(opened, run(game, 1, 1, 20.)): return 'the opened clamp opens nothing'
    return ''


def has_fog(name, game):
    return name != '940951FA' and any('cb13[4].y' in arg.lower() for _, _, args in game['ins'] for arg in args)


def shader(path):
    name = os.path.basename(path)[:8]
    game = dump(os.path.join(census, '0x%s.ps_5_0.cso' % name), os.path.join(work, name + '_game.asm'))
    ours = dump(path, os.path.join(work, name + '.asm'))
    return name, game, ours, check(name, game, ours)


def edited(ours, change):
    return dict(ours, ins=[(line, *change(op, list(args))) for line, op, args in ours['ins']])


def gain_on_opacity(op, args):
    if len(args) == 3 and args[2].lower().startswith('cb9[0].x') and op == 'mul':
        args[0] = args[0].split('.')[0] + '.xyzw' if not args[0].startswith('o0') else args[0]
    if op == 'mov' and args[0] == 'o0.w': op, args = 'mul', args + ['cb9[0].x']
    return op, args


def no_limit(op, args):
    return ('mov', args[:2]) if op == 'min' and args[2].lower().startswith('cb9[0].y') else (op, args)


results = list(concurrent.futures.ThreadPoolExecutor(8).map(shader, sorted(glob.glob(os.path.join(patched, '*.cso')))))
bad = [(name, text) for name, _, _, text in results if text]
for name, text in bad: print('FAIL', name, text)
gain = sum(bool(check(name, game, edited(ours, gain_on_opacity), False)) for name, game, ours, _ in results)
limit = sum(bool(check(name, game, edited(ours, no_limit), False)) for name, game, ours, _ in results if name in OPENED)
foggy = [(name, game) for name, game, _, _ in results if has_fog(name, game)]
fog = sum(check(name, game, dict(game, whole=True), False) == 'the fog took the gain' for name, game in foggy)
# a clamp that must stay (the flame D4B28348's emissive): without it the flame changes
flame = listing.load(os.path.join(work, 'D4B28348_game.asm'))
line, op, args = flame['ins'][29]
assert op == 'add_sat', op
opened_flame = dict(flame, ins=flame['ins'][:29] + [(line, 'add', args)] + flame['ins'][30:])
flame_changes = not same(run(flame, 1, 1, 1.2), run(opened_flame, 1, 1, 1.2))
print('%d shaders: gain 1 = the game bit for bit, linear, opacity and other targets kept; %d of them with an opened clamp; %d wrong'
      % (len(results), sum(name in OPENED for name, *_ in results), len(bad)))
print('planted fault, WIRING: the gain on the fog too: %d of the %d shaders with fog fail' % (fog, len(foggy)))
print('planted faults: the gain on the opacity too: %d shaders fail; the opened clamps without their limit: %d of %d fail; a clamp that must stay '
      'taken off: the flame %s' % (gain, limit, len(OPENED), 'changes' if flame_changes else 'DOES NOT CHANGE'))
good = not bad and len(results) == 327 and fog == len(foggy) > 18 and gain > 50 and limit == len(OPENED) and flame_changes
print('PASS' if good else 'FAIL')
sys.exit(0 if good else 1)
