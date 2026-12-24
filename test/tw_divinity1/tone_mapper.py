# Divinity: Original Sin EE's tone mapper 0x30A1D40D, the add-on's against the game's on every level's grade (README.md).
# python -I tone_mapper.py <fxc> <the game's listing> <atmospheres_lsf.tsv> <work folder> [only: a,b,...]
import os, sys
sys.dont_write_bytecode = True
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np
from shader import *

fxc, game_listing, table, work = sys.argv[1:5]
only = sys.argv[5].split(',') if len(sys.argv) > 5 else None
os.makedirs(work, exist_ok=True)
check_fields()
GAME_SHADER = listing.load(game_listing)
LEVELS = levels(table)
GRADES = list(LEVELS)
SOME = [PLAY, MENU] + GRADES[::8]
SOURCE = os.path.join('shaders', 'tonemap00_0x30A1D40D.ps_5_0.hlsl')
OURS = compile_shader(fxc, SOURCE, os.path.join(work, 'tonemap'))


def game(scene, grade):
    return linear(np.clip(run(GAME_SHADER, scene, grade)[:, :3], 0, 1))


def grays(first, last, count):
    return np.repeat(np.geomspace(first, last, count)[:, None], 3, 1)


# Each check returns its numbers and whether they hold.
def sdr(shader, change=0.):
    """Rendering Mode SDR: the game's own output on random colours."""
    rng = np.random.default_rng(1)
    scene = np.concatenate([10 ** rng.uniform(-4, 1.7, (1500, 3)), grays(1e-4, 300, 200), [[0, 0, 0]]])
    worst = 0.
    for grade in GRADES:
        for fade in (0., .3, 1.):
            ours = run(shader, scene, grade[:2] + (grade[2] + change,) + grade[3:], fade, rendering_mode=SDR)
            theirs = run(GAME_SHADER, scene, grade, fade)
            # the 8-bit target's cut comes after the fade in the game, before it here: the same where the grade stays in 0 - 1
            theirs[:, :3] = np.where((theirs[:, :3] < 0) | (theirs[:, :3] > 1 - fade), np.clip(run(GAME_SHADER, scene, grade)[:, :3], 0, 1) * (1 - fade), theirs[:, :3])
            worst = max(worst, abs(ours - theirs).max())
    return 'largest difference %.7f' % worst, worst < 1e-5


def extended(shader):
    """Extended on gray: the game's under mid gray, never darker than it, no falling step the game does not have."""
    scene = grays(.004, 30, 300)
    dark, darker, fall = 0., 0., 0.
    for grade in GRADES:
        theirs = game(scene, grade) @ LUMINANCE
        ours = linear(run(shader, scene, grade, rendering_mode=EXTENDED)[:, :3]) @ LUMINANCE
        low = theirs <= .18
        dark = max(dark, abs(ours - theirs)[low].max())
        darker = min(darker, (ours - theirs).min())
        fall = min(fall, (np.minimum(np.diff(ours), 0) - np.minimum(np.diff(theirs), 0)).min())
    return 'gray under .18 off by %.5f, darker by at most %.5f, falling step past the game\'s %.5f' % (dark, -darker, -fall), \
        dark <= 6e-4 and darker >= -.006 and fall >= -1e-3


def psycho35(shader):
    """PsychoV35 on gray under mid gray: 8-bit codes against the game's."""
    scene = grays(.002, 3, 220)
    code = lambda y: 255 * np.maximum(y, 0) ** (1 / 2.2)
    high, low = [], []
    for grade in GRADES:
        theirs = game(scene, grade) @ LUMINANCE
        off = (code(linear(run(shader, scene, grade, rendering_mode=PSYCHO35)[:, :3]) @ LUMINANCE) - code(theirs))[theirs <= .18]
        high.append(off.max())
        low.append(off.min())
    return 'codes under mid gray %+.2f / %+.2f (typical level %+.2f / %+.2f)' % (max(high), min(low), np.median(high), np.median(low)), \
        max(high) <= 2.75 and min(low) >= -2.55


def colour_grid(h, s, v):
    a = np.array(np.meshgrid(h, s, v)).reshape(3, -1)
    return hsv(a[0], a[1]) * a[2][:, None]


def pair(shader, **values):
    """Hue Clip Emulation and Highlight Saturation Shift: OkLab hue against the game's picture where it clips, and under mid gray."""
    bright = np.geomspace(.05, 30, 14)
    families = dict(fire=colour_grid(np.arange(12, 44, 4), [.7, .85, .95], bright), ember=colour_grid([0, 4, 8, 12], [.8, .95, .99], bright),
                    sky=colour_grid(np.arange(196, 226, 6), [.35, .55, .75], bright),
                    spell=colour_grid(np.arange(60, 360, 20), [.5, .75, .9], bright[::2]))
    rng = np.random.default_rng(5)
    dark = hsv(rng.uniform(0, 360, 400), rng.uniform(.2, .9, 400)) * (10 ** rng.uniform(-2.3, -.2, 400))[:, None]
    text, good = [], True
    for mode, name in ((PSYCHO35, 'PsychoV35'), (EXTENDED, 'Extended')):
        errors, dark_hue, dark_saturation = {k: [] for k in families}, [], []
        for grade in SOME:
            for family, colours in families.items():
                theirs, ours = game(colours, grade), linear(run(shader, colours, grade, rendering_mode=mode, **values)[:, :3])
                a, b = oklab(ours), oklab(theirs)
                seen = (theirs.max(1) >= (.8 if family == 'sky' else .95)) & (chroma(b) >= (.025 if family == 'sky' else .04))
                errors[family] += list(abs(hue_difference(hue(a), hue(b)))[seen])
            theirs, ours = game(dark, grade), linear(run(shader, dark, grade, rendering_mode=mode, **values)[:, :3])
            seen = (theirs.max(1) < .18) & (theirs @ LUMINANCE > .0005)
            a, b = oklab(ours)[seen], oklab(theirs)[seen]
            seen = chroma(b) > .02
            dark_hue += list(abs(hue_difference(hue(a), hue(b)))[seen])
            dark_saturation += list((chroma(a) / a[:, 0] / (chroma(b) / b[:, 0]))[seen])
        mean = np.mean(np.concatenate(list(errors.values())))
        text.append('%s: hue %.2f (%s), under mid gray hue %.2f saturation x%.3f' % (
            name, mean, ' '.join('%s %.1f' % (k, np.mean(v)) for k, v in errors.items()), np.mean(dark_hue), np.median(dark_saturation)))
        good &= mean < 2.2 and np.mean(dark_hue) < 1. and np.median(dark_saturation) < 1.08
    return '; '.join(text), good


def steps(shader):
    """No jump: the OkLab step (x 100) of a brightness ramp of x 1.01."""
    ramp = np.geomspace(.02, 3000, 1200)
    worst = (0.,)
    for mode in (EXTENDED, PSYCHO35):
        for grade in SOME[:6]:
            for h in (8, 20, 32, 45, 120, 205, 215, 240, 300):
                for s in (.3, .6, .9):
                    lab = oklab(linear(run(shader, hsv(h, s)[None] * ramp[:, None], grade, rendering_mode=mode)[:, :3]))
                    step = np.sqrt(((lab[1:] - lab[:-1]) ** 2).sum(1)) * 100
                    worst = max(worst, (step.max(), mode, h, s, round(ramp[step.argmax()], 2)))
    return 'largest %.2f (mode %d, hue %d, saturation %.1f, brightness %.2f)' % worst, worst[0] < 1.


def edges(shader):
    """Any input, Peak 1 to 49 times Paper White, both Gamma Corrections, Output SDR: finite, within Peak in BT.2020, black black."""
    big = float('inf')
    special = np.array([[0, 0, 0], [-1, -1, -1], [-.5, .2, .1], [np.nan, 1, 1], [np.nan] * 3, [big] * 3, [big, 1, 0], [65504] * 3, [65504, 0, 0],
                        [0, 0, 65504], [1e-8] * 3, [1e-8, 0, 0], [1e-3, 0, 0], [1, 0, 0], [0, 1, 0], [0, 0, 1]], float)
    rng = np.random.default_rng(1)
    scene = np.concatenate([special, hsv(rng.uniform(0, 360, 300), rng.uniform(0, 1, 300)) * (10 ** rng.uniform(-3, 3, 300))[:, None]])
    bad, over, black, sdr_over = 0, 0., 0., 0.
    for mode in (EXTENDED, PSYCHO35):
        for peak, gamma, encoding in ((PEAK, 1, 0), (1., 1, 0), (2., 1, 0), (10000 / 203, 1, 0), (PEAK, 0, 1), (PEAK, 1, 2)):
            for grade in GRADES if peak == PEAK and gamma == 1 and encoding == 0 else SOME:
                out = run(shader, scene, grade, rendering_mode=mode, peak_white_nits=peak * 203, gamma_correction=gamma, swap_chain_encoding=encoding)
                bad += int((~np.isfinite(out)).sum())
                shown = np.sign(out[:, :3]) * abs(out[:, :3]) ** (2.2 if gamma else 2.)
                if encoding == 2:
                    sdr_over = max(sdr_over, shown.max())
                else:
                    limit = peak
                    # gray lands on Peak; at gamma 2.0 the power per BT.709 channel moves saturated colours a little, the proxy cuts them
                    over = max(over, ((shown @ BT2020.T).max(1) if gamma else shown[(np.ptp(scene, 1) == 0)].max(1)).max() / limit)
                black = max(black, abs(out[0, :3]).max() ** 2.2 - run(GAME_SHADER, scene[:1], grade)[0, :3].clip(0, 1).max() ** 2.2)
    return 'not finite %d, largest over Peak x%.5f, Output SDR largest %.4f, black above the game\'s %.6f' % (bad, over, sdr_over, black), \
        bad == 0 and over < 1.0005 and sdr_over < 1.2 and black < 1e-4


TONE = 'divinityoriginalsinenhanced/tone_mapper.hlsli'
MAIN = 'divinityoriginalsinenhanced/shaders/tonemap00_0x30A1D40D.ps_5_0.hlsl'
HUE_LINE = 'HueTransfer(color, hable, SI.hue_clip)'
# check -> its planted faults: a name and a source change (or, a callable, a wrong input); each must fail that check
CHECKS = {
    'sdr': (sdr, [('Hable D + .01', lambda: sdr(OURS, .01))]),
    'extended': (extended, [('the grade\'s copy starts at white, not mid gray', [(TONE, 'color, 1.f, MID_GRAY, 1.5f', 'color, 1.f, 0.99f, 1.5f')])]),
    'psycho35': (psycho35, [('Shadow Contrast not fitted', [(TONE, '(SI.v35_shadow_contrast * level_shadow_contrast)', 'SI.v35_shadow_contrast')])]),
    'pair': (pair, [('Hue Clip Emulation 0', lambda: pair(OURS, hue_clip=0.)),
                    ('WIRING: the graded SDR picture as the reference', [(TONE, 'const float3 color = HueSaturation(scene, Hable(scene));',
                                                                          'const float3 color = HueSaturation(scene, pow(saturate(GradeEncoded(min(pow(Hable(scene), 1.f / 2.2f), 1.f))), 2.2f));')]),
                    ('WIRING: the paling without its weight', [(TONE, 'SI.highlight_saturation_shift * weight', 'SI.highlight_saturation_shift')])]),
    'steps': (steps, [('WIRING: the reference cut at 1', [(TONE, HUE_LINE, 'HueTransfer(color, min(hable, 1.f), SI.hue_clip)')])]),
    'edges': (edges, [('no LimitToPeak', [(MAIN, 'EncodeSafe(LimitToPeak(color.rgb, peak), 2.2f)', 'EncodeSafe(color.rgb, 2.2f)')])]),
}
failed = []
for name, (check, faults) in CHECKS.items():
    if only and name not in only:
        continue
    text, good = check(OURS)
    print('%s %s: %s' % ('ok  ' if good else 'FAIL', name, text), flush=True)
    if not good:
        failed.append(name)
    for number, (label, change) in enumerate(faults):
        text, good = change() if callable(change) else check(compile_shader(fxc, SOURCE, os.path.join(work, 'fault_%s_%d' % (name, number)), change))
        print('  %s planted fault, %s: %s' % ('NOT CAUGHT' if good else 'caught', label, text), flush=True)
        if good:
            failed.append('%s: %s' % (name, label))
print('%d grades of %d levels. %s' % (len(GRADES), sum(len(v) for v in LEVELS.values()), 'FAIL: ' + '; '.join(failed) if failed else 'PASS'))
sys.exit(1 if failed else 0)
