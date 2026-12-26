"""Light Bounce (Experimental): the light added after the game's sun draw keeps what the end of that draw does to all of its light
(light_bounce_overlay.hlsli: the campaign's painted overlay; twwarhammer3/light_bounce_last_steps.hlsli: colour matrix, fog of war,
overlay). Truth: the game's own shader files, every sun draw of the add-ons' LIGHT_BOUNCE_DRAWS that has such an end.
  python -I -B test.py <repository> <dumps' folder> <fxc.exe> <out folder> run|faults

Bars, written before the first run:
  1  The tables: a shader's row names an overlay (or Warhammer III's last_steps) exactly where the shader's own listing has it, at the
     listing's texture, sampler and constant slots.
  2  Each such row, two sets of random constants, G-buffers and overlays (with the game's MSAA: each of 4 samples). F(A) - F(B), the
     game's draw with two lights, once with nothing painted and no fog, once with both: our function takes the first to the second. A
     pixel is right within 1e-5 of the light's size; at least 99.5 % of the pixels are (a height just at a gate may round to the other
     side), at least 90 % can be judged, the two lights differ by 1e-2 of their size at half of them, and the end changes that by 1 % at
     5 % of them, else the case proves nothing. (After the first run: 1e-4 became 1e-5, the change is taken against the lights'
     difference, not their size, which hid it under Warhammer III's own glow; its inputs mended where the game's draw itself is no
     longer linear or per sample: see `per_pixel`, `clamped`, `g_campaign_flat_map`.)
  3  The same with the overlay and the depth in textures of twice the view's size, the view's part in their top-left: read mode 2.
  4  faults: each planted fault fails bar 1 or 2 or 3 on its game."""
import concurrent.futures
import os
import pathlib
import re
import struct
import subprocess
import sys

import numpy as np

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import d3d11  # noqa: E402

SIZE = 128
LIGHT = re.compile(r'sun_colour|ambient_cube')
OVERLAY = 'twattila/light_bounce_overlay.hlsli'
LAST_STEPS = 'twwarhammer3/light_bounce_last_steps.hlsli'
GAMES = {game: 'light_bounce_apply{}' for game in ('twthronesofbritannia', 'twrome2', 'twwarhammer', 'twwarhammer2', 'twtroy', 'twwarhammer3')}
GAMES = {'twattila': 'light_bounce_apply{}_models', **GAMES}
# Name, game, file, its text (once in it), the fault. WIRING: a value of the wrong place or meaning; else the function's own steps.
FAULTS = [
    ('alpha the other way round', 'twattila', OVERLAY, 'weight * (1.f - alpha)', 'weight * alpha'),
    ('WIRING: every pixel is ground', 'twattila', OVERLAY, '(bits & 1u) != 0u && ', ''),
    ('WIRING: the gate at -0.05, not 0.001', 'twattila', OVERLAY, 'world.y > 0.001f', 'world.y > -0.05f'),
    ('the level of detail 0', 'twattila', OVERLAY, 'uv * share, uv.y)', 'uv * share, 0.f)'),
    ('WIRING: the view\'s part left out', 'twattila', OVERLAY, 'if (BOUNCE_OVERLAY_READ == 2.f) share', 'if (false) share'),
    ('WIRING: Attila\'s ground bit', 'twrome2', OVERLAY, 'flags > 0.f && ', '(bits & 1u) != 0u && '),
    ('WIRING: Attila\'s ground bit', 'twwarhammer', OVERLAY, '(bits & 16u) != 0u', '(bits & 1u) != 0u'),
    ('the slope left out', 'twwarhammer2', OVERLAY, 'saturate(sin(BounceLoad(gbuffer_normal, texel).x * 3.14159265f - 1.57079633f))', '1.f'),
    ('painted past its edge', 'twtroy', OVERLAY, '(any(uv < 0.f) || any(uv > 1.f)) ? 1.f : read', 'read'),
    ('WIRING: the constants\' gate left out', 'twtroy', OVERLAY, ' || overlay_render_under_0 != 0.f', ''),
    ('the map\'s edge left out', 'twwarhammer3', LAST_STEPS, 'saturate(min(inside.x, inside.y) * 20.f)', '1.f'),
    ('WIRING: the map upside down', 'twwarhammer3', LAST_STEPS, 'map.y = 1.f - map.y;', ''),
    ('the matrix\'s offset taken', 'twwarhammer3', LAST_STEPS, 'float4(added, 0.f)', 'float4(added, 1.f)'),
    ('WIRING: the matrix at every flag', 'twwarhammer3', LAST_STEPS, 'LB.last_steps == 2.f || (flags & 96u) == 0u', 'true'),
    ('WIRING: the review\'s gate, below', 'twwarhammer3', LAST_STEPS, 'world.y > -0.1f', 'world.y < -0.1f'),
    ('WIRING: the normal of its other G-buffer', 'twwarhammer3', 'twwarhammer3/light_bounce.hlsli', '(LB.diffuse_rule > 0.f) ?', '(false) ?'),
    ('WIRING: the cover read as a share', 'twwarhammer3', LAST_STEPS, 'added *= 1.f - weight * t_mask', 'added *= 1.f - weight + weight * t_mask'),
]


def flat(path, changed):
    """A shader file with its includes in place; `changed`: {file: text}."""
    path = path.resolve()
    text = changed.get(path) or path.read_text(encoding='utf-8')
    return re.sub(r'^[ \t]*#include "([^"]+)"[^\n]*$', lambda m: flat(path.parent / m[1], changed), text, flags=re.M)


def run_fxc(arguments):
    result = subprocess.run([FXC, '/nologo', *arguments], capture_output=True, text=True, errors='replace', stdin=subprocess.DEVNULL)
    assert result.returncode == 0, result.stdout[-1500:] + result.stderr[-1500:]
    return result.stdout


def compile_text(name, text, target, entry='main'):
    source, code = OUT / f'{name}.hlsl', OUT / f'{name}.cso'
    source.write_text(text, encoding='utf-8')
    run_fxc(['/O3', '/T', target, '/E', entry, '/Fo', str(code), str(source)])
    return code.read_bytes()


def our_code(game, samples, changed, tag=''):
    """The product's function as the add-on's build of the apply has it, on a light from t60."""
    wrapper = GAMES[game].format('_ms' if samples > 1 else '')
    return compile_text(f'{game}{samples}{tag}', '#define main BounceApply\n' + flat(GAMES_DIR / game / f'{wrapper}.ps_5_0.hlsl', changed) + '''
#undef main
Texture2D<float4> t_light : register(t60);
cbuffer test : register(b13) { uint test_sample; }
float4 entry(float4 position : SV_Position) : SV_Target0 {
  const int2 texel = int2(position.xy);
#if defined(LIGHT_BOUNCE_MSAA)
  bounce_sample = test_sample;
#endif
  return float4(BOUNCE_LAST_STEPS(texel, t_light.Load(int3(texel, 0)).rgb), 0.f);
}
''', 'ps_5_0', 'entry')


class Listing:
    """A game shader's constants and slots, from its reflection."""

    def __init__(self, path):
        whole = run_fxc(['/dumpbin', str(path)])
        text = whole[:whole.index('Input signature')]
        self.code, self.constants, self.bound = path.read_bytes(), {}, {'texture': {}, 'sampler': {}, 'sampler_c': {}, 'cbuffer': {}}
        for name, body in re.findall(r'// cbuffer (\w+)\n// \{(.*?)\n// \}', text, re.S):
            self.constants[name] = [(kind, variable, int(count or 1), int(offset), int(size), not unused) for kind, variable, count, offset, size, unused in
                                    re.findall(r'(\w+) (\w+)(?:\[(\d+)\])?;\s*// Offset:\s*(\d+) Size:\s*(\d+)( \[unused\])?', body)]
        for name, kind, dimension, slot in re.findall(r'^// (\w+)\s+(texture|sampler|sampler_c|cbuffer)\s+\w+\s+(\S+)\s+(?:cb|t|s)(\d+)\s', text, re.M):
            self.bound[kind][name] = (int(slot), dimension)
        self.samples = 4 if any(dimension.startswith('2dMS') for _, dimension in self.bound['texture'].values()) else 1
        self.per_pixel = 'ampleIndex' not in whole  # once a pixel, by its sample 0: the game draws it where the samples are alike

    def slot(self, kind, *names):
        return next((self.bound[kind][name][0] for name in names if name in self.bound[kind]), None)

    def uses(self, variable):
        return any(name == variable and used for block in self.constants.values() for _, name, _, _, _, used in block)


def rows_of(game):
    table = re.search(r'LIGHT_BOUNCE_DRAWS = \{\{(.*?)\n\}\};', (GAMES_DIR / game / 'addon.cpp').read_text(encoding='utf-8'), re.S)[1]
    return [{key: int(value, 16) if value.startswith('0x') else float(value.rstrip('f')) for key, value in
             re.findall(r'\.(\w+) = (0x[0-9A-F]+|[0-9.]+f?)\b', line)} for line in re.findall(r'\{(\.shader_hash.*)\}', table)]


def table_faults(game, row, listing):
    """Bar 1: what a row says against its shader's listing."""
    if game == 'twwarhammer3':
        fog, overlay = listing.slot('texture', 't_fog_of_war_mask'), listing.slot('texture', 't_overlay')
        wanted = 0 if fog is None else (1 if overlay is None else 2)
        got = {'last_steps': row.get('last_steps', 0)}
        want = {'last_steps': wanted}
        if wanted:
            got.update(texture=fog, sampler=listing.slot('sampler', 's_fog_of_war_mask'), light=listing.slot('cbuffer', 'directional_light_PS'),
                       fog=listing.slot('cbuffer', 'shared_fog_of_war_PS'))
            want.update(texture=11 + wanted, sampler=2 + wanted, light=4, fog=5)
        if wanted == 2:
            got.update(overlay=overlay, overlay_sampler=listing.slot('sampler', 's_overlay'))
            want.update(overlay=12, overlay_sampler=3)
    else:
        got = {key: row.get(key) for key in ('overlay_slot', 'overlay_sampler_slot', 'overlay_constants_slot')}
        overlay = listing.slot('texture', 't_overlay', 's_overlay')
        want = {'overlay_slot': overlay, 'overlay_sampler_slot': listing.slot('sampler', 's_overlay'),
                'overlay_constants_slot': None if overlay is None else listing.slot('cbuffer', 'directional_light_PS')}
    return [f'{key} {got[key]}, the listing {want[key]}' for key in want if got[key] != want[key]]


def columns(matrix):
    """A row-vector matrix as HLSL's registers hold it."""
    return np.asarray(matrix, np.float32).T.tobytes()


class Scene:
    """One set of random inputs for one of the game's shaders."""

    def __init__(self, device, listing, seed, inside):
        random = self.random = np.random.default_rng(seed)
        self.device, self.listing, self.seed = device, listing, seed
        angles = random.uniform(0, 6.28, 2)
        c, s, d, t = np.cos(angles[0]), np.sin(angles[0]), np.cos(angles[1]), np.sin(angles[1])
        view = np.eye(4)
        view[:3, :3] = np.array([[c, 0, s], [0, 1, 0], [-s, 0, c]]) @ np.array([[1, 0, 0], [0, d, -t], [0, t, d]])
        view[3, :3] = random.uniform(-5, 5, 3)
        far = 1100.0  # past Warhammer III's 2048 m map at each side
        unproject = np.array([[far, 0, 0, 0.1], [0, 0, far, 0], [0, 0.6, 0, 0], [0, -0.35, 0, 1]])  # heights -0.35 to 0.25
        reach = 0.42 if inside else 0.62
        overlay = np.array([[2 * reach / far, 0, 0, 0.02 / far], [0, 0, 0, 0], [0, 2 * reach / far, 0, 0], [0.01, 0.02, 0, 1]])
        flat_ = [SIZE, SIZE, 1 / SIZE, 1 / SIZE]
        self.fixed = {
            'view': columns(view), 'inv_view': columns(np.linalg.inv(view)), 'inv_view_projection': columns(unproject),
            'g_overlay_view_projection': columns(overlay), 'g_screen_size': struct.pack('4f', *flat_),
            'g_viewport_dimensions': struct.pack('4f', *flat_), 'g_render_target_dimensions': struct.pack('4f', *flat_),
            'g_campaign_flat_map': bytes(4),  # Troy's drawn map: no light of the sun or the sky in its picture
            'g_viewport_origin': bytes(8), 'g_vpos_texel_offset': bytes(4), 'g_overlay_view_render_under_0': struct.pack('f', seed % 2),
            'g_num_of_samples': struct.pack('i', listing.samples), 'g_fog_of_war_blend': struct.pack('f', random.uniform(0.5, 1)),
            'sun_direction': struct.pack('3f', 0.36, -0.8, 0.48),
            # Light in, light out (nothing for the game's last max(0, light) to cut), an offset in its fourth column.
            'g_saturation_matrix': columns(np.eye(4) + random.uniform(-0.1, 0.1, (4, 4)) + np.outer([0, 0, 0, 1], [0.4, 0.3, 0.2, 0])),
        }
        self.blank = {'g_fog_of_war_blend': bytes(4), 'g_saturation_matrix': columns(np.eye(4))}
        self.base = {(block, name): self.values(kind, count, size) for block, variables in listing.constants.items() for kind, name, count, _, size, _ in variables}
        # Below 1 with the paint, where the shaders without HDR cut; far above its glow (255 x the albedo) in Warhammer III.
        scale = 1000 if 'shared_fog_of_war_PS' in listing.constants else 0.2
        self.lights = [{key: (np.frombuffer(self.values('float', 1, len(value)), np.float32) * np.float32(scale)).tobytes()
                        for key, value in self.base.items() if LIGHT.search(key[1])} for _ in range(2)]
        self.gbuffers = random.uniform(0.02, 1, (listing.samples, 4, SIZE, SIZE, 4))
        # The same flags over 2 x 2 pixels: in a quad of both kinds the game's own overlay read has no defined level of detail.
        common = random.choice([1, 16, 17, 32, 33, 48], (listing.samples, SIZE // 2, SIZE // 2))
        any_flags = random.integers(0, 256, common.shape)
        flags = np.where(random.random(common.shape) < 0.6, common, any_flags) / 255
        self.gbuffers[:, 2, :, :, 3] = flags.repeat(2, 1).repeat(2, 2)
        if listing.per_pixel:
            self.gbuffers[:] = self.gbuffers[:1]
        rough = random.uniform(0, 1, (2, SIZE, SIZE, 4))
        rough[0, :, :, :3] *= 0.3
        self.overlay = [rough[0], rough[0].reshape(SIZE // 2, 2, SIZE // 2, 2, 4).mean((1, 3))]
        if 'g_aristeia_pos' in {name for _, name in self.base}:
            del self.overlay[1]  # Troy reads it only inside its edge: a quad across that edge has no defined level of detail
        self.mask = rough[1]
        self.others = {name: random.uniform(0.1, 1, (SIZE, SIZE, 4)) for name in listing.bound['texture']}
        self.harmonics = [random.uniform(0.1, 1, (SIZE, SIZE, 4)) * scale for _ in range(2)]

    def values(self, kind, count, size):
        if kind in ('bool', 'int', 'uint'):
            return self.random.integers(0, 2, size // 4).astype(np.int32).tobytes()
        return self.random.uniform(0.1, 1, size // 4).astype(np.float32).tobytes()

    def buffers(self, light, painted):
        out = {}
        for block, variables in self.listing.constants.items():
            data = bytearray(max(offset + size for _, _, _, offset, size, _ in variables))
            for _, name, _, offset, size, _ in variables:
                value = None if painted else self.blank.get(name)
                value = value or self.fixed.get(name) or self.lights[light].get((block, name)) or self.base[block, name]
                data[offset:offset + size] = value[:size]
            out[self.listing.slot('cbuffer', block)] = self.device.buffer(data)
        return out

    def channel(self, index, fill, vertex):
        """G-buffer channel `index`'s view."""
        samples = self.gbuffers[:, index]
        if self.listing.samples == 1:
            return self.device.texture([samples[0]])
        _, view, target = self.device.target(SIZE, SIZE, len(samples))
        self.device.draw(vertex, fill, target, SIZE, SIZE, {'t': {at: self.device.texture([sample]) for at, sample in enumerate(samples)}})
        return view

    def larger(self, levels):
        """The levels in the top-left of ones twice their size."""
        out = [self.random.uniform(0, 1, (2 * len(level), 2 * len(level), 4)) for level in levels]
        for large, level in zip(out, levels):
            large[:len(level), :len(level)] = level
        return out


def check(device, programs, game, row, listing, ours, seed, share):
    """Bar 2 (bar 3 with `share`) for one row: what is wrong ('' nothing), and the figures."""
    mark = len(device.made)
    scene = Scene(device, listing, seed, share)
    vertex, fill, take = programs
    first = int(row.get('gbuffer_slot', 0))
    # A `share` case's overlay is read by its nearest texel: a filter would reach past the view's part.
    samplers = {slot: device.sampler(name not in GBUFFER_NAMES and not share, seed % 2 == 1 and not share) for name, (slot, _) in listing.bound['sampler'].items()}
    samplers.update({slot: device.sampler(True, compare=True) for slot, _ in listing.bound['sampler_c'].values()})
    channels = [scene.channel(index, fill, vertex) for index in range(4)]
    textures = {}
    for name, (slot, dimension) in listing.bound['texture'].items():
        if slot in range(first, first + 4):
            textures[slot] = channels[slot - first]
        elif dimension == '2d':
            compared = name in listing.bound['sampler_c'] or re.search('ShadowBuffer', name)
            textures[slot] = device.texture([scene.others[name][:, :, :1] if compared else scene.others[name]], d3d11.FLOAT1 if compared else d3d11.FLOAT4)
    overlay_slot = listing.slot('texture', 't_overlay', 's_overlay')
    mask_slot = listing.slot('texture', 't_fog_of_war_mask')
    harmonics_slot = listing.slot('texture', 't_world_spherical_harmonics')
    unpainted = scene.overlay[0].copy()
    unpainted[:, :, 3] = 0 if game == 'twwarhammer3' else 1
    if game == 'twwarhammer3':
        unpainted[:, :, :3] = 0
    pixel = device.pixel_shader(listing.code)
    lights = {}
    for painted in (False, True):
        if overlay_slot is not None:
            textures[overlay_slot] = device.texture(scene.overlay if painted else [unpainted])
        if mask_slot is not None:
            textures[mask_slot] = device.texture([scene.mask])
        for light in range(2):
            if harmonics_slot is not None:
                textures[harmonics_slot] = device.texture([scene.harmonics[light]])
            texture, view, target = device.target(SIZE, SIZE, listing.samples)
            slots = {'t': textures, 's': samplers, 'b': scene.buffers(light, painted)}
            device.draw(vertex, pixel, target, SIZE, SIZE, slots)
            if listing.samples == 1:
                lights[painted, light] = [device.read(texture, SIZE, SIZE)]
                continue
            lights[painted, light] = []
            for sample in range(listing.samples):
                texture, _, target = device.target(SIZE, SIZE)
                device.draw(vertex, take, target, SIZE, SIZE, {'t': {0: view}, 'b': {0: device.buffer(struct.pack('I', sample))}})
                lights[painted, light].append(device.read(texture, SIZE, SIZE))
    # As the add-on binds them: the G-buffer at t42, the camera at b11, the overlay at t53, s15 and b8; the rest still the game's.
    painted_buffers = scene.buffers(0, True)
    slots = {'t': dict(textures), 's': dict(samplers), 'b': dict(painted_buffers)}
    slots['t'].update({42 + index: channel for index, channel in enumerate(channels)})
    slots['b'][11] = painted_buffers[int(row['camera_slot']) if 'camera_slot' in row else 0]
    read = row.get('last_steps', 0)
    if 'overlay_slot' in row:
        read = 2 if share else 1
        slots['t'][53] = textures.get(int(row['overlay_slot']))
        slots['s'][15] = samplers.get(int(row['overlay_sampler_slot']))
        slots['b'][8] = painted_buffers.get(int(row['overlay_constants_slot']))
        if share:
            slots['t'][53] = device.texture(scene.larger(scene.overlay))
            slots['t'][45] = device.texture(scene.larger([scene.gbuffers[0, 3]]))
    constants = np.zeros(24, np.float32)
    constants[15] = row.get('diffuse_rule', 0)  # LightBounceConstants::diffuse_rule: which G-buffer (Warhammer III's normals)
    constants[23] = read  # last_steps
    slots['b'][12] = device.buffer(constants.tobytes())
    ours = device.pixel_shader(ours)
    wrong = judged = changed = lit = 0
    worst = 0.0
    for sample in range(listing.samples):
        plain, end = (lights[painted, 0][sample][:, :, :3] - lights[painted, 1][sample][:, :, :3] for painted in (False, True))
        size = sum(np.abs(light[sample][:, :, :3]) for light in lights.values()).max(2) + 1e-3
        clamped = sum((light[sample][:, :, :3] == 1).any(2) for light in lights.values()) > 0
        finite = np.isfinite(size) & (size < 1e6) & ~clamped
        slots['t'][60] = device.texture([np.concatenate([np.where(finite[:, :, None], plain, 0), np.zeros((SIZE, SIZE, 1))], 2)])
        slots['b'][13] = device.buffer(struct.pack('I', sample))
        texture, _, target = device.target(SIZE, SIZE)
        device.draw(vertex, ours, target, SIZE, SIZE, slots)
        got = device.read(texture, SIZE, SIZE)[:, :, :3]
        size, plain, end = np.where(finite, size, 1), np.where(finite[:, :, None], plain, 0), np.where(finite[:, :, None], end, 0)
        off = np.where(finite, np.abs(got - end).max(2) / size, 0)
        off = np.where(np.isfinite(off), off, 1e9)
        wrong += int((off > 1e-5).sum())
        worst = max(worst, float(np.quantile(off, 0.995)))
        judged += int(finite.sum())
        own = np.abs(plain).max(2)
        lit += int((own > 1e-2 * size).sum())
        changed += int(((own > 1e-2 * size) & (np.abs(end - plain).max(2) > 1e-2 * own)).sum())
    assert not device.removed(), 'the device was removed'
    device.release_from(mark)
    total = SIZE * SIZE * listing.samples
    share_of = [100 * count / max(judged, 1) for count in (wrong, lit, changed)]
    figures = (f'wrong {share_of[0]:.3f} %, judged {100 * judged / total:.1f} %, lit {share_of[1]:.1f} %, changed {share_of[2]:.1f} %, '
               f'99.5 % within {worst:.1e}')
    bad = [text for text, good in (('PIXELS WRONG', share_of[0] <= 0.5), ('TOO FEW JUDGED', judged >= 0.9 * total), ('NO LIGHT', share_of[1] >= 50),
                                   ('PROVES NOTHING', share_of[2] >= 5)) if not good]
    return ', '.join(bad), figures


def main():
    device = d3d11.Device()
    vertex = device.vertex_shader(compile_text('triangle', (GAMES_DIR / 'twattila/light_bounce_vs.vs_5_0.hlsl').read_text(encoding='utf-8'), 'vs_5_0'))
    fill = device.pixel_shader(compile_text('fill', '''Texture2D<float4> t[4] : register(t0);
float4 main(float4 p : SV_Position, uint s : SV_SampleIndex) : SV_Target0 {
  const int3 at = int3(p.xy, 0);
  return (s == 0u) ? t[0].Load(at) : ((s == 1u) ? t[1].Load(at) : ((s == 2u) ? t[2].Load(at) : t[3].Load(at)));
}''', 'ps_5_0'))
    take = device.pixel_shader(compile_text('take', '''Texture2DMS<float4> t : register(t0);
cbuffer b : register(b0) { uint s; }
float4 main(float4 p : SV_Position) : SV_Target0 { return t.Load(int2(p.xy), s); }''', 'ps_5_0'))
    programs = (vertex, fill, take)
    rows = [(game, row) for game in GAMES for row in rows_of(game)]
    with concurrent.futures.ThreadPoolExecutor(8) as pool:
        def listing_of(item):
            files = list((DUMPS / f'dump_shader_{item[0]}_pack/cso').glob(f'0x{int(item[1]["shader_hash"]):08X}.ps_*.cso'))
            return Listing(files[0]) if files else None
        listings = list(pool.map(listing_of, rows))
        samples_of = {(game, listing.samples) for (game, _), listing in zip(rows, listings) if listing}
        codes = dict(zip(samples_of, pool.map(lambda item: our_code(*item, {}), samples_of)))
    failed = 0

    def ends(row):
        return 'overlay_slot' in row or row.get('last_steps', 0) != 0

    if MODE == 'faults':
        for name, game, file, text, fault in FAULTS:
            source = (GAMES_DIR / file).resolve()
            original = source.read_text(encoding='utf-8')
            assert original.count(text) == 1, f'{name}: its place in {file} changed'
            code = our_code(game, 1, {source: original.replace(text, fault)}, '_fault')
            cases = [(row, listing, seed, share) for (of, row), listing in zip(rows, listings) if of == game and ends(row) and listing.samples == 1
                     for seed in (0, 1) for share in ((False, True) if 'overlay_slot' in row else (False,))]
            found = next((f'0x{int(row["shader_hash"]):08X}: {got[0]}, {got[1]}' for row, listing, seed, share in cases
                          if 'PIXELS WRONG' in (got := check(device, programs, game, row, listing, code, seed, share))[0]), None)
            failed += found is None
            print(f'{"MISSED" if found is None else "CAUGHT"} {game}: {name}: {found}', flush=True)
        # WIRING in the table: a slot beside its own.
        (game, row), listing = next((item, listing) for item, listing in zip(rows, listings) if ends(item[1]))
        found = table_faults(game, {**row, 'overlay_slot': row['overlay_slot'] + 1}, listing)
        failed += not found
        print(f'{"CAUGHT" if found else "MISSED"} {game}: WIRING: the slot beside the overlay\'s: {found}')
    else:
        for (game, row), listing in zip(rows, listings):
            label = f'{game} 0x{int(row["shader_hash"]):08X}'
            wrong = ['no such shader file'] if listing is None else table_faults(game, row, listing)
            failed += bool(wrong)
            if wrong:
                print(f'FAIL bar 1 {label}: {"; ".join(wrong)}')
            if listing is None or not ends(row):
                continue
            for seed in (0, 1):
                for share in (False, True) if 'overlay_slot' in row and listing.samples == 1 else (False,):
                    bad, figures = check(device, programs, game, row, listing, codes[game, listing.samples], seed, share)
                    failed += bool(bad)
                    print(f'{"FAIL" if bad else "PASS"} bar {3 if share else 2} {label} x{listing.samples} set {seed}: {figures} {bad}', flush=True)
        ending = sum(ends(row) for _, row in rows)
        print(f'{len(rows)} sun draws of {len(GAMES)} games, {ending} with an end of their own')
        failed += ending != 24 * 3 + 15 * 2 + 12 + 4
    print(f'{"FAIL" if failed else "PASS"}: {failed} wrong')
    return 1 if failed else 0


GBUFFER_NAMES = {f'gbuffer_channel_{channel}_sampler' for channel in (1, 2, 3, 4)}
if __name__ == '__main__':
    root, dumps, FXC, out, MODE = sys.argv[1:6]
    GAMES_DIR, DUMPS, OUT = pathlib.Path(root) / 'src/games', pathlib.Path(dumps), pathlib.Path(out)
    OUT.mkdir(parents=True, exist_ok=True)
    sys.exit(main())
