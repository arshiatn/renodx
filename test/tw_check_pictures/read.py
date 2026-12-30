"""The judge of NVIDIA's own check pictures (R-3741): what a test build of the helper writes, counted. [OURS OP-574: NVIDIA says in words what
each field should show and leaves the judgement to the eye; what is not a number is RTX Remix's own view]. Bars set before the first run (12-27). Real ground failed four
of Ray Reconstruction's (normals, depth, motion, jitter): new ones since 12-28, held against 18 other takes; the normals' last form was chosen with those in sight.

read.py nrd <play> <recording> [--still] [--keep]
    NRD's validation picture of the joined denoiser (NRD README.md:541-578, REBLUR_Validation.cs.hlsl: sixteen fields, each the whole picture
    small) in the last dump of <play>, a play with RENODX_TW_PLAY_NRD_INPUTS=1 and =hash outputs with RENODX_TW_PLAY_RAW=all_but_trace. --still: the
    camera of the play stands and its history is long: then the frames' fields are judged, else the motion's.
read.py half <half play> <raw play> <clean play>
    The half raw picture (RENODX_TW_PLAY_NRD_PASSTHROUGH=.5) against the plays with =1 and without it.
read.py rr <folder> [--keep]
    Ray Reconstruction's inputs and output of two evaluations in a row (dlaa_helper/rr_pictures.hpp).
read.py planted <fault> <right> <planted>
    The numbers of a play with a planted wrong input (RENODX_TW_TEST_SIGMA_FAULT) against those of the right one.
read.py self-test <folder>
    Pictures made here: the right ones pass, each planted wrong one fails its own row. No card.

Each writes numbers.json and its PNGs into the first folder it names; then the files it read there go, unless --keep.
What these pictures can NOT show: a jitter with the wrong sign in NRD's own (test/tw_nrd_jitter), the sign of its depth, a hit distance out of
range (our front clamps it), and a roughness squared by mistake."""
import json
import mmap
import pathlib
import struct
import sys

import numpy as np
from PIL import Image, ImageDraw

SKY = 1.0e6  # of IN_VIEWZ, metres: beyond it nothing is denoised
FORMATS = {2: ("f4", 4), 10: ("f2", 4), 16: ("f4", 2), 24: ("u4", 1), 26: ("u4", 1), 28: ("u1", 4), 34: ("f2", 2), 41: ("f4", 1), 42: ("u4", 1), 54: ("f2", 1), 61: ("u1", 1)}
failed = []


def say(row, holds, text):
    if not holds:
        failed.append(row)
    print(f"{'PASS' if holds else 'FAIL'} {row}: {text}")


# ---- files

def unpacked(fmt, texels):
    """R11G11B10_FLOAT and R8_UNORM as floats, the others as they are."""
    if fmt == 26:
        words = texels[..., 0]
        parts = []
        for shift, mantissa in ((0, 6), (11, 6), (22, 5)):
            bits = (words >> shift) & ((1 << (mantissa + 5)) - 1)
            power = (bits >> mantissa).astype(np.int32)
            rest = (bits & ((1 << mantissa) - 1)).astype(np.float32) / (1 << mantissa)
            value = np.where(power == 0, np.ldexp(rest, -14), np.ldexp(1.0 + rest, power - 15))
            parts.append(np.where(power == 31, np.where(rest == 0, np.inf, np.nan), value).astype(np.float32))
        return np.stack(parts, -1)
    if fmt == 61:
        return texels.astype(np.float32) / 255.0
    return texels


def packed_light(light):
    """The other way round, for the pictures made here."""
    words = np.zeros(light.shape[:2], np.uint32)
    for channel, (shift, mantissa) in enumerate(((0, 6), (11, 6), (22, 5))):
        part, power = np.frexp(np.maximum(light[..., channel], 0.0).astype(np.float64))
        bits = np.where(light[..., channel] < 2.0 ** -14, 0, ((power + 14) << mantissa) + np.floor((part * 2 - 1) * (1 << mantissa)))
        words |= bits.astype(np.uint32) << shift
    return words


def chunks(path, wanted):
    """{name: texels} of a play's or a recording's file, the wanted ones (as test/tw_shine_play/read.py walks it)."""
    with open(path, "rb") as file:
        data = mmap.mmap(file.fileno(), 0, access=mmap.ACCESS_READ)
    found = {}
    at = 96
    while at + 16 <= len(data):
        kind, name_bytes, size = struct.unpack_from("<IIQ", data, at)
        if kind == 0:
            break
        at += 16
        name = data[at:at + name_bytes].decode(errors="replace")
        at += name_bytes
        if kind in (3, 9) and name in wanted:
            start = at + (4 if kind == 9 else 0)
            fmt, width, height, _slices, row_bytes, _first, rows, _mips = struct.unpack_from("<8I", data, start)
            kind_of, channels = FORMATS[fmt]
            texels = np.frombuffer(data, np.uint8, rows * row_bytes, start + 32).reshape(rows, row_bytes)[:height, :width * channels * np.dtype(kind_of).itemsize]
            found[name] = unpacked(fmt, texels.copy().view(kind_of).reshape(height, width, channels))  # its own: a view keeps the file open, which done() deletes
        at += size
    return found


def last_dump(play):
    """The files of the play's last frame, by request name."""
    files = {}
    for path in pathlib.Path(play).glob("output_*.bin"):
        _, frame, _, request = path.stem.split("_")[:4]
        files.setdefault(int(frame), {})[request] = path
    if not files:
        raise SystemExit(f"FAIL {play}: no dump")
    return max(files), files[max(files)]


def done(folder, numbers, keep, pattern):
    pathlib.Path(folder, "numbers.json").write_text(json.dumps(numbers, indent=1))
    if not keep:
        for path in pathlib.Path(folder).glob(pattern):
            path.unlink()


# ---- for the eye

def shown(light):
    """Light as a picture: x / (1 + x), then sRGB."""
    light = np.nan_to_num(np.maximum(light[..., :3].astype(np.float32), 0.0), posinf=1e6)
    light = light / (1.0 + light)
    return np.where(light <= 0.0031308, light * 12.92, (1.055 * np.maximum(light, 1e-9) ** (1 / 2.4)) - 0.055)


def png(path, picture):
    picture = np.clip(np.nan_to_num(picture), 0.0, 1.0)
    if picture.shape[-1] != 3:
        picture = np.repeat(picture[..., :1], 3, -1)
    Image.fromarray((picture * 255.0 + 0.5).astype(np.uint8)).save(path)


def sheet(path, pictures, across=5, width=768):
    """Named pictures, `across` in a row."""
    tiles = []
    for name, picture in pictures:
        step = max(1, picture.shape[1] // width)
        small = np.clip(np.nan_to_num(picture[::step, ::step].astype(np.float32)), 0.0, 1.0)
        small = small if small.shape[-1] == 3 else np.repeat(small[..., :1], 3, -1)
        image = Image.fromarray((small * 255.0 + 0.5).astype(np.uint8))
        tile = Image.new("RGB", (image.width, image.height + 28))
        tile.paste(image, (0, 28))
        ImageDraw.Draw(tile).text((6, 6), name, fill=(255, 255, 255), font_size=16)
        tiles.append(tile)
    wide = max(tile.width for tile in tiles)
    high = max(tile.height for tile in tiles)
    whole = Image.new("RGB", (wide * across, high * -(-len(tiles) // across)), (40, 40, 40))
    for index, tile in enumerate(tiles):
        whole.paste(tile, (index % across * wide, index // across * high))
    whole.save(path)


# ---- NRD's validation picture

def frames_colours():
    """NRD's colours of the share of the history that is missing, 0 to 1 [MathLib ml.hlsli ColorizeZucconi]."""
    x = np.linspace(0.0, 1.0, 1001)[:, None] * 0.85
    parts = []
    for scale, middle, off in (((3.54585104, 2.93225262, 2.41593945), (0.69549072, 0.49228336, 0.27699880), (0.02312639, 0.15225084, 0.52607955)),
                               ((3.90307140, 3.21182957, 3.96587128), (0.11748627, 0.86755042, 0.66077860), (0.84897130, 0.88445281, 0.73949448))):
        parts.append(np.clip(1.0 - (np.array(scale) * (x - np.array(middle))) ** 2 - np.array(off), 0.0, 1.0))
    return np.clip(parts[0] + parts[1], 0.0, 1.0) * 255.0


def missing_history(field):
    """The share of the history that is missing, read back from NRD's colours."""
    colours = frames_colours()
    values, inverse = np.unique(field.reshape(-1, 3), axis=0, return_inverse=True)
    nearest = np.concatenate([((part[:, None].astype(np.float64) - colours) ** 2).sum(-1).argmin(-1) for part in np.array_split(values, max(1, len(values) // 4096))])
    return (nearest / 1000.0)[inverse.reshape(-1)].reshape(field.shape[:2])


def normals_of(words):
    """R10G10B10A2 as our front packs it: (normal, roughness) [NV: NRD.hlsli, NRD_NORMAL_ENCODING_R10G10B10A2_UNORM, linear roughness]."""
    p = np.stack([(words >> shift) & 1023 for shift in (0, 10, 20)], -1).astype(np.float32) / 1023.0
    x = p[..., 0] - p[..., 1]
    y = p[..., 0] + p[..., 1] - 1.0
    t = p[..., 2] * 2.0 - 1.0
    normal = np.stack([x, y, np.sign(t) * (1.0 - np.abs(x) - np.abs(y))], -1)
    return normal / np.maximum(np.linalg.norm(normal, axis=-1, keepdims=True), 1e-9), np.abs(t)


def angle(a, b):
    return np.degrees(np.arccos(np.clip((a * b).sum(-1), -1.0, 1.0)))


def unit(vectors):
    return vectors / np.maximum(np.linalg.norm(vectors, axis=-1, keepdims=True), 1e-20)


def faces_of(texels):
    """(the drawn triangle's normal, whether it is a solid's), rt_geo_normal as the add-on writes it (rt_scene.hlsli UnpackFace, DrawnFaceOf): 0 and
    all from 0xFFFF0000 on hold none, bit 16 is a plant's."""
    flat = np.minimum(np.stack([texels & 0xFFFF, texels >> 16], -1) / 65534.0, 1.0) * 2.0 - 1.0
    up = 1.0 - np.abs(flat).sum(-1, keepdims=True)
    flat = np.where(up < 0, (1.0 - np.abs(flat[..., ::-1])) * np.where(flat >= 0, 1.0, -1.0), flat)
    return unit(np.concatenate([flat, up], -1)), (texels != 0) & (texels < 0xFFFF0000) & ((texels & 0x10000) == 0)


def eye_of(positions):
    """The eye out of the recorded places, whose fourth number is their distance to it."""
    some = positions[::37, ::41].reshape(-1, 4).astype(np.float64)
    some = some[np.isfinite(some).all(-1) & (some[:, 3] > 0) & (some[:, 3] < 300)]
    place, far = some[:, :3], some[:, 3:]
    found = np.linalg.lstsq(np.concatenate([2.0 * place, -np.ones_like(far)], -1) / far, ((place * place).sum(-1, keepdims=True) - far * far) / far, rcond=None)[0][:3, 0]
    if np.percentile(np.abs(np.linalg.norm(place - found, axis=-1) - far[:, 0]), 99) > 0.01:
        raise SystemExit("FAIL the recorded places have no one eye")
    return found


def bent(normal, plane, view):
    """The normal a solid's light stands about [NV: RTXDI FullSample RasterizedGBuffer.hlsl:154-159, turned to the eye and bent; RTX Remix math.slangh:528-599
    getBentNormal]: one sheet seen from behind turned, one still past the triangle lifted onto its side, then leaned toward the triangle's until the eye's
    mirror stays over it, 0.01 or .98 of the eye's own height. By halving: another way than rt_lobe_normal.hlsli's closed form."""
    dot = lambda a, b: (a * b).sum(-1, keepdims=True)
    normal = np.where((dot(normal, plane) < -0.5) & (dot(normal, view) < 0), -normal, normal)
    height = dot(normal, plane)
    normal = np.where(height < 0, unit(normal + plane * (0.001 - height)), normal)
    over = dot(plane, view)
    clears = lambda leaned: 2.0 * dot(leaned, view) * dot(leaned, plane) - over >= np.minimum(0.98 * np.maximum(over, 0.0), 0.01)
    low, high = np.zeros_like(over), np.ones_like(over)
    for _ in range(40):
        middle = 0.5 * (low + high)
        holds = clears(unit(plane + middle * (normal - plane)))
        low, high = np.where(holds, middle, low), np.where(holds, high, middle)
    return np.where(clears(normal), normal, unit(plane + low * (normal - plane)))


def depth_colours(depth):
    """NRD's colours of a view depth: green, the brighter the farther, red beyond its range."""
    near = 0.1 * depth / (1.0 + 0.1 * depth)
    return np.where(depth[..., None] >= SKY, np.array([1.0, 0.0, 0.0]), np.stack([np.zeros_like(near), near, np.zeros_like(near)], -1))


def nrd_numbers(picture, view_z, normal_roughness, recorded, matte_distance):
    """What the picture's fields hold; the fields' names and scales are left out. Field pixel p shows the picture's pixel 4 p + 2, or 4 p + 1
    where NRD's division and product of floats fell short before they were cut (REBLUR_Validation.cs.hlsl:49-56), each way for itself.
    `recorded`: the game's normals, places and drawn triangles (None: not asked)."""
    height, width = view_z.shape
    high, wide = height // 4, width // 4
    rows = slice(24, high * 95 // 100)
    places = [np.ix_(np.arange(high)[rows] * 4 + down, np.arange(wide) * 4 + across) for down in (2, 1) for across in (2, 1)]
    at = places[0]

    def field(index):
        return picture[index // 4 * high:(index // 4 + 1) * high, index % 4 * wide:(index % 4 + 1) * wide, :3][rows]

    numbers = {"empty": bool((picture[..., :3] == 0).all())}
    if numbers["empty"]:
        return numbers
    depth = view_z[at]
    land = (depth > 0) & (depth < SKY)
    handed = [normals_of(normal_roughness[place]) for place in places]
    normal = handed[0][0]
    share = lambda wrong, where=land: float(wrong[where].mean()) if where.any() else 0.0
    # Off: like none of the pixels it can show. `rights`: the colours of each of `places`.
    off = lambda index, rights: np.all([(np.abs(field(index).astype(np.float32) - right * 255.0) > 2.5).any(-1) for right in rights], axis=0)
    numbers["land"] = float(land.mean())
    numbers["fields_that_must_be_empty"] = float(np.mean([(field(index) != 0).any(-1).mean() for index in (5, 6, 9, 10, 13, 14)]))
    box = picture[16:16 + height // 15, :height // 15, :3].astype(int)
    numbers["jitter_gray"] = int((np.abs(box - 168) <= 2).all(-1).sum())
    numbers["jitter_red"] = int(((box[..., 0] > 200) & (box[..., 1] < 50) & (box[..., 2] < 50)).sum())
    numbers["jitter_box_blank"] = bool((box == 0).all())  # NRD clears it every so many frames
    numbers["roughness_off"] = share(off(1, [np.repeat(roughness[..., None], 3, -1) for _, roughness in handed]))
    depth_off = off(2, [depth_colours(view_z[place]) for place in places])
    numbers["depth_right"] = share(~depth_off)
    numbers["sky_not_red"] = share(depth_off, depth >= SKY)
    motion = field(3)
    magenta = (motion[..., 0] > 200) & (motion[..., 1] < 50) & (motion[..., 2] > 200)
    beyond = (motion[..., 0] < 3) & (motion[..., 1] < 3) & (motion[..., 2] > 200)
    numbers["motion_moved"] = share(~magenta & ~beyond & (motion.max(-1) > 26))
    numbers["motion_magenta"] = share(magenta)
    numbers["motion_out_of_the_picture"] = share(beyond)
    numbers["normals_off"] = share(off(4, [given * 0.5 + 0.5 for given, _ in handed]))
    if recorded is not None:
        given, positions, faces = (texture[at] for texture in recorded)
        length = np.linalg.norm(given[..., :3].astype(np.float64), axis=-1)
        games = unit(given[..., :3].astype(np.float64))
        plane, solid = faces_of(faces[..., 0])
        solid &= given[..., 3] >= 0  # below 0: the water's
        wanted = np.where(solid[..., None], bent(games, plane, unit(eye_of(recorded[1]) - positions[..., :3])), games)
        there = land & (length > 0.5)
        numbers["normals_over_5_degrees"] = share(angle(normal, wanted) > 5.0, there)
        # A play that leaves the bend out hands on the game's: it has this share over 5 degrees instead.
        numbers["bent_by_over_5_degrees"] = share(angle(games, wanted) > 5.0, there)
        numbers["off_the_games_by_over_5_degrees"] = share(angle(normal, games) > 5.0, there)
    checks = ((np.arange(high)[rows][:, None] >> 2) + (np.arange(wide)[None, :] >> 2)) & 1
    for name, index in (("matte", 8), ("shine", 11)):
        missing = missing_history(field(index))
        numbers[f"{name}_under_a_quarter"] = share(missing > 0.75)
        numbers[f"{name}_missing_mean"] = float(missing[land].mean())
        # What restarted shows checks: 3/4 beside almost all.
        numbers[f"{name}_restarted"] = max(share(np.abs(missing - 0.75) < 0.02, land & (checks == side)) for side in (0, 1))
    for name, index in (("matte", 12), ("shine", 15)):
        distance = field(index)
        numbers[f"{name}_distance_white"] = share((distance == 255).all(-1))
        numbers[f"{name}_distance_none"] = share((distance[..., 0] == 255) & (distance[..., 1] == 0))
    # Her form goes to 2 and her fields are white from 1 on [NV: NRD.hlsli REBLUR_FrontEnd_CompressHitDist]: 3 m + .1 of the depth and more. So
    # the far ones are counted in what she was given: from there to 200 times as far. Metres in their place are nearly all cut to 2.
    given = matte_distance[at]
    numbers["matte_distance_far"] = share((given >= 1.0) & (given < 1.99))
    return numbers


def judge_nrd(numbers, still):
    say("there", not numbers["empty"], "NRD wrote no picture" if numbers["empty"] else "NRD's picture is there")
    if numbers["empty"]:
        return
    say("empty_fields", numbers["fields_that_must_be_empty"] == 0, f"{numbers['fields_that_must_be_empty']:.4f} of the six fields NRD leaves empty is lit")
    say("jitter", numbers["jitter_red"] == 0 and (numbers["jitter_gray"] > 0 or numbers["jitter_box_blank"]),
        f"{numbers['jitter_gray']} gray and {numbers['jitter_red']} red dots' pixels{', the box is blank in this frame' if numbers['jitter_box_blank'] else ''}")
    say("roughness", numbers["roughness_off"] <= 0.001, f"{numbers['roughness_off']:.4f} of the land is not the roughness handed over")
    say("depth", numbers["depth_right"] >= 0.999 and numbers["sky_not_red"] <= 0.001, f"{numbers['depth_right']:.4f} of the land is the depth handed over")
    say("normals", numbers["normals_off"] <= 0.001, f"{numbers['normals_off']:.4f} of the land is not the normal handed over")
    if "normals_over_5_degrees" in numbers:
        say("normals_of_the_game", numbers["normals_over_5_degrees"] <= 0.01, f"{numbers['normals_over_5_degrees']:.4f} of the land is over 5 degrees off the game's normals, a solid's bent to its triangle")
        say("bend_is_asked", numbers["bent_by_over_5_degrees"] >= 0.02, f"{numbers['bent_by_over_5_degrees']:.4f} of the land is bent by over 5 degrees: a play without the bend is red")
    if still:
        for name in ("matte", "shine"):
            say(f"history_{name}", numbers[f"{name}_under_a_quarter"] <= 0.01, f"{numbers[f'{name}_under_a_quarter']:.4f} of the land has under a quarter of the full history")
    else:
        say("motion", numbers["motion_moved"] <= 0.05, f"{numbers['motion_moved']:.4f} of the land is over a tenth of a pixel off where its motion says")
        say("motion_magenta", numbers["motion_magenta"] <= 0.002, f"{numbers['motion_magenta']:.4f} of the land is moved by the jitter")
    print("NOTE " + ", ".join(f"{name} {value:.4f}" for name, value in numbers.items() if isinstance(value, float)))


def nrd(play, recording, still, keep):
    frame, files = last_dump(play)
    data = chunks(files["bounce"], {"nrd_pair_validation", "nrd_pair_view_z", "nrd_pair_normal_roughness", "nrd_pair_diffuse"})
    if "nrd_pair_validation" not in data:
        say("there", False, "no nrd_pair_validation in the dump")
        return
    requests = sorted(pathlib.Path(recording).glob("request_*_1_bounce.bin"), key=lambda path: int(path.name.split("_")[1]))
    recorded = chunks(requests[-1], {"normals"}) | chunks(str(requests[-1]).replace("_1_bounce", "_0_trace"), {"positions", "geo_normal"})
    recorded = tuple(recorded[name] for name in ("normals", "positions", "geo_normal")) if len(recorded) == 3 else None
    picture = data["nrd_pair_validation"]
    numbers = nrd_numbers(picture, data["nrd_pair_view_z"][..., 0], data["nrd_pair_normal_roughness"][..., 0], recorded, data["nrd_pair_diffuse"][..., 3])
    numbers["frame"] = frame
    judge_nrd(numbers, still)
    Image.fromarray(picture[..., :3]).save(pathlib.Path(play, "nrd_validation.png"))
    done(play, numbers, keep, "output_*.bin")


PLANTED = {
    "pair_motion_sign": lambda right, wrong: ("motion_moved", wrong["motion_moved"] >= 0.5),
    "pair_matrix_jitter": lambda right, wrong: ("motion_magenta, jitter_red", wrong["motion_magenta"] >= 0.5 and (wrong["jitter_red"] > 0 or wrong["jitter_box_blank"])),
    "pair_depth_unit": lambda right, wrong: ("depth_right", wrong["depth_right"] < 0.5),
    "pair_no_guides": lambda right, wrong: ("normals_over_5_degrees", wrong["normals_over_5_degrees"] >= 10.0 * max(right["normals_over_5_degrees"], 1e-4)),
    "pair_hit_metres": lambda right, wrong: ("matte_distance_far", right["matte_distance_far"] >= 0.05 and wrong["matte_distance_far"] <= 0.5 * right["matte_distance_far"]),
    "pair_no_history": lambda right, wrong: ("empty", wrong["empty"]),
}
# The fields a fault does not reach: NRD draws them from other inputs alone. (A depth in another unit does reach the motion's, where the camera walks.)
UNTOUCHED = {"pair_motion_sign": ("roughness_off", "depth_right", "normals_off", "jitter_red"), "pair_matrix_jitter": ("roughness_off", "depth_right", "normals_off"),
             "pair_depth_unit": ("roughness_off", "normals_off", "jitter_red")}


def seen_alone(fault, right, wrong):
    """(the counts that show the fault, whether they do and no field it does not reach has changed, those that have)."""
    names, seen = PLANTED[fault](right, wrong)
    others = [name for name in UNTOUCHED.get(fault, ()) if abs(wrong[name] - right[name]) > 0.001]
    return names, seen and not others, others


def planted(fault, right, wrong):
    right, wrong = (json.loads(pathlib.Path(folder, "numbers.json").read_text()) for folder in (right, wrong))
    names, seen, others = seen_alone(fault, right, wrong)
    say(f"planted {fault}", seen, "; ".join(f"{name} {right.get(name)} right, {wrong.get(name)} planted" for name in names.split(", ") + others))


# ---- the half raw picture

def grain(light):
    """How far the pixels are from the middle one of the 5 x 5 round them, over the light's mean (every fourth row)."""
    windows = np.lib.stride_tricks.sliding_window_view(light, (5, 5))[::4]
    middle = np.concatenate([np.median(part.reshape(*part.shape[:2], 25), -1) for part in np.array_split(windows, 16)])
    return float(np.abs(light[2:-2, 2:-2][::4] - middle).mean() / max(light.mean(), 1e-9))


def judge_half(name, half, raw, clean, numbers):
    """One light in the three plays."""
    middle = half.shape[1] // 2
    for side, there, whole in (("left", np.s_[:, :middle], raw), ("right", np.s_[:, middle + 64:], clean)):
        same = np.array_equal(half[there], whole[there])
        # The light alone: the bounce's fourth channel is the distance from the camera, hundreds of metres.
        apart = abs(float(half[there][..., :3].mean(dtype=np.float64)) / max(float(whole[there][..., :3].mean(dtype=np.float64)), 1e-9) - 1.0)
        numbers[f"{name}_{side}_same_bytes"], numbers[f"{name}_{side}_mean_apart"] = same, apart
        say(f"half_{name}_{side}", same or apart <= 0.001, f"{'every byte' if same else 'NOT every byte, the mean'} of the {'raw' if side == 'left' else 'denoised'} play's{'' if same else f' within {apart:.5f}'}")
    luma = lambda light: light[..., :3].astype(np.float32) @ np.array([0.2126, 0.7152, 0.0722], np.float32)
    # Against the raw play in the same places: the two sides show different things.
    share = grain(luma(half[:, middle + 64:])) / max(grain(luma(raw[:, middle + 64:])), 1e-9)
    numbers[f"{name}_grain"] = share
    say(f"grain_{name}", share < 0.5, f"the denoised side has {share:.3f} of the raw play's grain there")
    energy = float(clean[..., :3].mean(dtype=np.float64) / max(raw[..., :3].mean(dtype=np.float64), 1e-9))
    numbers[f"{name}_energy"] = energy
    say(f"energy_{name}", abs(energy - 1.0) <= 0.01, f"the denoised play holds {energy:.4f} of the raw one's light")


def half(plays):
    # Both as the finish behind the denoiser left them: the paths' request runs after the torches'.
    lights = [{"matte": found["bounce"], "shine": found["di_light_0"]} for found in (chunks(files["bounce"], {"bounce", "di_light_0"}) for _, files in map(last_dump, plays))]
    numbers = {}
    for name in ("matte", "shine"):
        judge_half(name, *(light[name] for light in lights), numbers)
        png(pathlib.Path(plays[0], f"half_raw_{name}.png"), shown(lights[0][name][..., :3]))
    done(plays[0], numbers, True, "")


# ---- Ray Reconstruction's inputs

def rr_picture(folder, letter):
    """(textures, numbers) of one evaluation. A texture that was not given is None."""
    textures, numbers = {}, {}
    for line in pathlib.Path(folder, f"{letter}.txt").read_text().splitlines():
        name, *words = line.split()
        path = pathlib.Path(folder, f"{letter}_{name}.raw")
        if words[0] in ("none", "failed"):
            textures[name] = None
        elif path.exists():
            fmt, width, height, _row = map(int, words)
            kind_of, channels = FORMATS[fmt]
            textures[name] = unpacked(fmt, np.fromfile(path, kind_of).reshape(height, width, channels))
            numbers[f"{name}_format"] = fmt
        else:
            numbers[name] = [float(word) for word in words]
    return textures, numbers


def to_clip(numbers):
    """The two matrices' product: a place as a row before it [NV: DLSS-RR's guide, row vectors; anti_aliasing.hpp hands transposes]."""
    return np.array(numbers["world_to_view"]).reshape(4, 4) @ np.array(numbers["view_to_clip"]).reshape(4, 4)


def places(depth, numbers):
    """Each pixel's place on the picture without the jitter (x right, y down, pixels) and in the world."""
    height, width = depth.shape
    x, y = np.meshgrid(np.arange(width) + 0.5 - numbers["jitter"][0], np.arange(height) + 0.5 - numbers["jitter"][1])
    clip = np.stack([x / width * 2.0 - 1.0, 1.0 - y / height * 2.0, depth, np.ones_like(depth)], -1)
    world = clip @ np.linalg.inv(to_clip(numbers))
    return x, y, world[..., :3] / world[..., 3:]


def rr_numbers(pictures):
    """What the two evaluations' textures hold; `b` is judged, `a` is the frame before it."""
    (before, before_numbers), (now, numbers) = pictures
    found = {"formats": {name[:-7]: value for name, value in numbers.items() if name.endswith("_format")}, "none": [name for name, texture in now.items() if texture is None]}
    found["not_a_number"] = {name: int((~np.isfinite(texture)).sum()) for name, texture in now.items() if texture is not None and name not in ("mirror_motion", "mirror_normal")}
    colour, matte, shine = now["color"][..., :3], now["diffuse_albedo"], now["specular_albedo"]
    normals = now["normals"].astype(np.float32)
    depth = now["depth"][..., 0].astype(np.float64)
    height, width = depth.shape
    length = np.linalg.norm(normals[..., :3], axis=-1)
    sky = depth >= 1.0
    found["depth_beyond_0_to_1"], found["depth_of_the_land"] = int(((depth < 0) | (depth > 1)).sum()), float(np.median(depth[~sky])) if not sky.all() else 1.0
    found["sky_and_normals_differ"] = float((sky != (length == 0)).mean())  # our sky has the normal 0 (aa_rr_guides.cs_5_0.hlsl; the guide's 3.4.3)
    land = ~sky & (length > 0) & (normals[..., 3] >= 0)
    share = lambda wrong, where: float(wrong[where].mean()) if where.any() else 0.0
    found["land"], found["sky"] = float(land.mean()), float(sky.mean())
    found["color_highest"], found["color_below_0"] = float(np.nanmax(colour)), int((colour < 0).sum())
    found["color_is_the_matte_colour"] = share((np.abs(colour - matte) <= 1e-3).all(-1), land)
    found["sky_matte_not_half"] = share((np.abs(matte - 0.5) > 0.008).any(-1), sky)  # one step below .5 in R11G11B10 (blue .4922): a play's .5 passes through a byte
    found["sky_shine_not_0"] = share((shine != 0).any(-1), sky)
    found["both_colours_0"] = int(((matte == 0).all(-1) & (shine == 0).all(-1)).sum())
    rough = land & (now["roughness"][..., 0] >= 64.5 / 255.0)  # .25 and up, half a byte's step to spare. Water is smoother: nearly black, and what it mirrors is often the sky alone
    found["rough_land"], found["matte_over_shine"] = float(rough.mean()), share(matte.mean(-1) > shine.mean(-1), rough)
    found["shine_beyond_1"] = int(((shine < 0) | (shine > 1)).any(-1).sum())
    found["normals_not_of_length_1"] = share(np.abs(length - 1.0) > 0.01, land)

    x, y, world = places(np.where(sky, 0.5, depth), numbers)
    inside = np.s_[1:-1, 1:-1]
    all_land = land & ~sky
    around = all_land[inside] & all_land[:-2, 1:-1] & all_land[2:, 1:-1] & all_land[1:-1, :-2] & all_land[1:-1, 2:]
    # From the picture's directions: right x up looks at the camera; the world's hand is taken from the matrices.
    built = np.cross(world[1:-1, 2:] - world[1:-1, :-2], world[:-2, 1:-1] - world[2:, 1:-1])
    built /= np.maximum(np.linalg.norm(built, axis=-1, keepdims=True), 1e-20)
    eye = np.linalg.inv(np.array(numbers["world_to_view"]).reshape(4, 4))[3, :3]
    built *= np.where((built * (eye - world[inside])).sum(-1, keepdims=True) < 0, -1.0, 1.0)
    given = normals[inside][..., :3] / np.maximum(length[inside], 1e-9)[..., None]
    # Real ground is bumpy, the game's normals too: both as means of 16 x 16 pixels, where the depth's own hardly turns.
    side = 16
    rows, columns = given.shape[0] // side * side, given.shape[1] // side * side
    mean = lambda part: part[:rows, :columns].reshape(rows // side, side, columns // side, side, -1).mean((1, 3))
    given, built, whole = mean(given), mean(built), mean(around[..., None].astype(np.float64))[..., 0] == 1
    even = whole & (np.linalg.norm(built, axis=-1) > 0.97)
    unit = lambda part: part / np.maximum(np.linalg.norm(part, axis=-1, keepdims=True), 1e-9)
    given, built = unit(given)[even], unit(built)[even]
    # The angle of a block is the ground's bumps (over 11 degrees on grass from above); over the whole land they cancel to under 6. What is left is a
    # wrong turn: a camera without its own is 20 and more off [OURS: the bar is half of that].
    found["normals_off_as_a_whole"] = float(angle(unit(given.mean(0)), unit(built.mean(0)))) if len(given) else 180.0
    # Flat ground looks the same with x or z turned or both swapped, and nearly so in view space with a level camera. Slopes over 30 degrees tell:
    # there no other reading of the same texture may fit better, nor may the normals be simply "up" (30 and more off there) [OURS].
    slopes = built[:, 1] < np.cos(np.radians(30.0))
    turn = np.array(numbers["world_to_view"]).reshape(4, 4)[:3, :3]
    readings = {f"{name}, {across:+d} {along:+d}": given[:, order] * np.array([across, 1, along])
                for name, order in (("x z", [0, 1, 2]), ("z x", [2, 1, 0])) for across in (1, -1) for along in (1, -1)}
    del readings["x z, +1 +1"]  # as given
    readings |= {"view space": given @ turn.T, "view space turned back": given @ turn}
    middle = lambda normal: float(np.median(angle(normal, built)[slopes])) if slopes.any() else 180.0
    found["slopes"], found["normals_off_on_slopes"] = int(slopes.sum()), middle(given)
    found["normals_better_read_as"], found["normals_off_so_read"] = min(((name, middle(normal)) for name, normal in readings.items()), key=lambda reading: reading[1])

    # Where each pixel was in the frame before, by the depth and both cameras, against its motion.
    clip = np.concatenate([world, np.ones_like(depth)[..., None]], -1) @ to_clip(before_numbers)
    was = np.stack([(clip[..., 0] / clip[..., 3] * 0.5 + 0.5) * width, (0.5 - clip[..., 1] / clip[..., 3] * 0.5) * height], -1)
    motion = now["motion"][..., :2].astype(np.float64) * np.array(numbers["mv_scale"])
    painted = np.zeros_like(land)
    if now.get("mirror_motion") is not None:
        stamp = float((int(numbers["paths_frame"][0]) & 0x7FFFFF) + 1)
        painted = (now["mirror_motion"][..., 3] == stamp) & (normals[..., 3] >= 0)
        found["mirrors_painted"] = int(painted.sum())
        found["mirrors_of_another_frame"] = int(((now["mirror_motion"][..., 3] > 0) & ~painted).sum())
        ordinary = angle(normals[..., :3] / np.maximum(length, 1e-9)[..., None], now["mirror_normal"][..., :3].astype(np.float32))
        found["mirrors_not_painted_over"] = share(ordinary > 1.0, painted)
    still_land = land & ~painted
    truth = was - np.stack([x, y], -1)
    found["ground_motion_largest"] = float(np.quantile(np.hypot(*np.moveaxis(truth[still_land], -1, 0)), 0.99)) if still_land.any() else 0.0
    # What a half float can hold: .25 pixel from one number to the next at 300 pixels, and who writes it may cut the rest off.
    held = np.spacing(np.maximum(np.abs(now["motion"][..., :2]), 1e-3).astype(np.float16)).astype(np.float64) * np.abs(np.array(numbers["mv_scale"]))
    found["motion_right"] = share(np.hypot(*np.moveaxis(np.maximum(np.abs(motion - truth) - held, 0.0), -1, 0)) <= 0.1, still_land)

    # The jitter: what is left between this frame's matte colour and the last one's at the place the motion names.
    change = np.array(before_numbers["jitter"]) - np.array(numbers["jitter"])
    found["jitter"], found["jitter_before"] = numbers["jitter"], before_numbers["jitter"]
    if still_land.any() and float(np.abs(np.diff(matte.mean(-1)[still_land.any(1)], axis=1)).mean()) > 1e-3:  # a plain grey room shows no step
        last = before["diffuse_albedo"].mean(-1).astype(np.float64)
        column, row = np.arange(width)[None, :] + motion[..., 0], np.arange(height)[:, None] + motion[..., 1]
        left, top = np.floor(column).astype(int), np.floor(row).astype(int)
        good = still_land & (left >= 4) & (top >= 4) & (left < width - 6) & (top < height - 6)
        left = left[good]

        every = max(left.size // 700_000, 1)
        column, row, here = column[good][::every], row[good][::every], matte.mean(-1).astype(np.float64)[good][::every]

        def off(shift):
            """The last picture laid on this one, moved by `shift`, against it."""
            x_at, y_at = column + shift[0], row + shift[1]
            x_left, y_top = np.floor(x_at).astype(int), np.floor(y_at).astype(int)
            x_part, y_part = x_at - x_left, y_at - y_top
            seen = ((last[y_top, x_left] * (1 - x_part) + last[y_top, x_left + 1] * x_part) * (1 - y_part)
                    + (last[y_top + 1, x_left] * (1 - x_part) + last[y_top + 1, x_left + 1] * x_part) * y_part)
            return seen - here

        def tried(size_of):
            """Not solved for: a slope read from a picture as fine as grass makes the step a quarter of its size."""
            shift, size = np.zeros(2), 0.5
            while size > 0.02:
                tries = [(size_of(off(shift + size * np.array(way))), way) for way in ((0, 0), (-1, 0), (1, 0), (0, -1), (0, 1), (-1, -1), (1, 1), (-1, 1), (1, -1))]
                best = min(tries)[1]
                if best == (0, 0):
                    size /= 2
                elif np.abs(shift).max() > 1.5:
                    break
                else:
                    shift = shift + size * np.array(best)
            return shift.tolist()

        # A place between two pixels is their mean, softer than either: the mean difference leans to whole pixels for it (by .19 on grass from above),
        # the mean square to halves (by .18 on an olive wood). One of the two must find the step. What the other frame did not show counts .1 at most.
        difference = lambda apart: float(np.minimum(np.abs(apart), 0.1).mean())
        found["jitter_change"], found["jitter_change_seen"] = change.tolist(), [tried(difference), tried(lambda apart: float((apart * apart).mean()))]
        # And no wrong reading of the same two numbers may fit better, where it lies far enough off to be told apart.
        along, across = change
        readings = {"no step": (0, 0), "x turned": (-along, across), "y turned": (along, -across), "both turned": (-along, -across), "swapped": (across, along), "swapped and turned": (-across, -along)}
        fits = {name: difference(off(step)) for name, step in readings.items() if np.hypot(*(np.array(step) - change)) >= 0.2}
        found["jitter_misses_by"], found["jitter_readings"] = difference(off(change)), fits

    distance = now.get("specular_hit_distance")
    if distance is not None:
        found["sky_distance_not_far"] = share(distance[..., 0] < 65504, sky)
        found["land_distance_0"] = share(distance[..., 0] == 0, land)
        found["land_distance_far"] = share(distance[..., 0] >= 65504, land)
        found["rough_distance_far"] = share(distance[..., 0] >= 65504, rough)
    found["output_below_0"] = int((now["output"][..., :3] < 0).sum())
    return found


def judge_rr(found):
    bad = {name: count for name, count in found["not_a_number"].items() if count}
    say("numbers", not bad, f"not a number: {bad or 'none'}")
    say("color", found["color_below_0"] == 0 and found["color_is_the_matte_colour"] <= 0.01,
        f"{found['color_below_0']} values below 0, {found['color_is_the_matte_colour']:.4f} of the land is the matte colour itself, the highest {found['color_highest']:.3f}")
    say("diffuse_albedo", found["sky_matte_not_half"] == 0 and found["both_colours_0"] == 0, f"{found['sky_matte_not_half']:.2g} of the sky is not .5, {found['both_colours_0']} pixels have both colours 0")
    say("albedos", found["matte_over_shine"] >= 0.7 or found["rough_land"] < 0.001, f"the matte colour is over the shine's on {found['matte_over_shine']:.4f} of the rough land")
    say("specular_albedo", found["sky_shine_not_0"] == 0 and found["shine_beyond_1"] == 0, f"{found['sky_shine_not_0']:.2g} of the sky is not 0, {found['shine_beyond_1']} pixels beyond 0 to 1")
    misread = found["slopes"] >= 30 and (found["normals_off_on_slopes"] >= 30.0 or found["normals_off_so_read"] < 0.8 * found["normals_off_on_slopes"] - 1.0)
    say("normals", found["normals_not_of_length_1"] <= 0.001 and found["normals_off_as_a_whole"] <= 10.0 and not misread,
        f"{found['normals_not_of_length_1']:.4f} of the land has not length 1; to the depth's own the whole land is {found['normals_off_as_a_whole']:.2f} degrees off, "
        f"slopes {found['normals_off_on_slopes']:.2f}, there the best other reading ({found['normals_better_read_as']}) {found['normals_off_so_read']:.2f}")
    if found["slopes"] < 30:
        print("NOTE normals: under 30 slopes: this picture says nothing about a turned or swapped x and z")
    say("roughness", found["formats"].get("roughness") == 61, f"format {found['formats'].get('roughness')}, R8_UNORM is 61")
    say("depth", found["formats"].get("depth") == 41 and found["depth_beyond_0_to_1"] == 0 and found["depth_of_the_land"] > 0.5 and found["sky_and_normals_differ"] <= 0.001,
        f"format {found['formats'].get('depth')}, R32_FLOAT is 41; {found['depth_beyond_0_to_1']} pixels beyond 0 to 1; "
        f"the middle of the land at {found['depth_of_the_land']:.4f} (over .5: two near planes away; turned, it is under); on {found['sky_and_normals_differ']:.4f} of the picture depth and normals do not agree what is sky")
    say("motion", found["motion_right"] >= 0.95, f"{found['motion_right']:.4f} of the land moves as its depth and the cameras say, the ground up to {found['ground_motion_largest']:.2f} pixels")
    if found["ground_motion_largest"] < 0.5:
        print("NOTE motion: the camera stands: this picture says nothing about its sign, nor about the depth's unit")
    if "jitter_change" in found:
        apart = min(np.hypot(*(np.array(found["jitter_change"]) - np.array(seen))) for seen in found["jitter_change_seen"])
        better = min(found["jitter_readings"], key=found["jitter_readings"].get, default=None)
        fits = better is None or found["jitter_misses_by"] < found["jitter_readings"][better]
        say("jitter", apart <= 0.1 and fits and max(map(abs, found["jitter"])) <= 0.5,
            f"it changed by {np.round(found['jitter_change'], 3).tolist()}, the pictures by {' or '.join(str(np.round(seen, 3).tolist()) for seen in found['jitter_change_seen'])} pixels; off by {found['jitter_misses_by']:.5f} as told"
            + (f", {found['jitter_readings'][better]:.5f} the best other reading ({better})" if better else ""))
        for axis, step in zip("xy", found["jitter_change"]):
            if abs(step) < 0.1:
                print(f"NOTE jitter: its {axis} changed by under .1 pixel: this picture says nothing about that sign")
    else:
        print("NOTE jitter: the matte colour has no pattern: not judged")
    if "specular_hit_distance" in found["none"]:
        say("specular_hit_distance", False, "not given")
    else:
        say("specular_hit_distance", found["formats"]["specular_hit_distance"] == 54 and found["sky_distance_not_far"] == 0 and found["rough_distance_far"] < 0.999,
            f"format {found['formats']['specular_hit_distance']}, R16_FLOAT is 54; {found['sky_distance_not_far']:.2g} of the sky is not at the far end; "
            f"none on {found['land_distance_0']:.4f} of the land, the sky's on {found['land_distance_far']:.4f}, on {found['rough_distance_far']:.4f} of the rough land")
        if found["rough_land"] < 0.001:
            print("NOTE specular_hit_distance, albedos: hardly any rough land: this picture cannot tell a mirrored sky from a distance nobody wrote, nor the two colours apart")
    if "mirrors_painted" not in found or found["mirrors_painted"] == 0:
        print(f"NOTE mirrors: none in this picture{', but the paths brought some of another frame' if found.get('mirrors_of_another_frame') else ''}")
    else:
        say("mirrors", found["mirrors_not_painted_over"] <= 0.001, f"{found['mirrors_painted']} pixels of mirrors, {found['mirrors_not_painted_over']:.4f} of them without the mirrored thing's normal")
    say("output", found["output_below_0"] == 0, f"{found['output_below_0']} values below 0")
    print(f"NOTE not given: {', '.join(found['none'])}")


def rr_shown(textures, numbers):
    """The textures as pictures; the scales are NVIDIA's where it has one."""
    pictures = []
    for name, texture in textures.items():
        if texture is None or name in ("mirror_motion", "mirror_normal"):
            continue
        texture = texture.astype(np.float32)
        if name in ("color", "output", "color_before", "transparency_layer"):
            pictures.append((name, shown(texture)))
        elif name == "normals":
            pictures.append((name + " x .5 + .5", texture[..., :3] * 0.5 + 0.5))  # as NRD's field
        elif name in ("motion", "motion_reflections"):
            size = np.abs(texture[..., :2] * np.array(numbers["mv_scale"], np.float32)) / 16.0
            pictures.append((name + ": across red, down green, 16 pixels", np.concatenate([size, np.zeros_like(size[..., :1])], -1)))
        elif name == "depth":
            matrix = np.array(numbers["view_to_clip"], np.float32).reshape(4, 4)
            view = np.abs((matrix[3, 2] - texture * matrix[3, 3]) / np.where(texture * matrix[2, 3] - matrix[2, 2] == 0, 1e-9, texture * matrix[2, 3] - matrix[2, 2]))
            pictures.append((name + ": .1 z / (1 + .1 z)", 0.1 * view / (1.0 + 0.1 * view)))  # as NRD's field
        elif name == "specular_hit_distance":
            pictures.append((name + " / 1000", texture / 1000.0))  # as RTX Remix
            pictures.append((name + " / 50", texture / 50.0))
        else:
            pictures.append((name, texture))
    return pictures


def rr(folder, keep):
    if pathlib.Path(folder, "take").exists() or not pathlib.Path(folder, "b.txt").exists():
        say("there", False, "the two pictures are not written")
        return
    pictures = [rr_picture(folder, letter) for letter in "ab"]
    found = rr_numbers(pictures)
    judge_rr(found)
    sheet(pathlib.Path(folder, "rr_inputs.png"), rr_shown(*pictures[1]))
    done(folder, found, keep, "*.raw")


# ---- pictures made here

def made_scene():
    """The two evaluations of a camera that turns and walks over a paved ground before a wall: (textures, numbers) twice."""
    width, height = 640, 360
    pictures = []
    four = lambda parts: np.concatenate([parts, np.zeros((height, width, 1))], -1).astype(np.float16)
    for step, jitter in ((0, (0.30, -0.20)), (1, (-0.25, 0.15))):
        turn = 0.3 + 0.01 * step
        eye = np.array([0.4 * step, 6.0, 0.1 * step])
        ahead = np.array([np.sin(turn) * np.cos(0.35), -np.sin(0.35), np.cos(turn) * np.cos(0.35)])
        right = np.cross([0.0, 1.0, 0.0], ahead)
        right /= np.linalg.norm(right)
        up = np.cross(ahead, right)
        view = np.eye(4)
        view[:3, :3] = np.stack([right, up, ahead], -1)
        view[3, :3] = -eye @ view[:3, :3]
        near, far = 0.5, 4000.0
        clip = np.zeros((4, 4))
        clip[0, 0], clip[1, 1], clip[2, 2], clip[2, 3], clip[3, 2] = 1.2, 1.2 * width / height, far / (far - near), 1.0, -near * far / (far - near)
        x, y = np.meshgrid(np.arange(width) + 0.5 - jitter[0], np.arange(height) + 0.5 - jitter[1])
        ray = ((x / width * 2 - 1) / clip[0, 0])[..., None] * right + ((1 - y / height * 2) / clip[1, 1])[..., None] * up + ahead
        ground = np.where(ray[..., 1] < -1e-6, -eye[1] / np.minimum(ray[..., 1], -1e-6), np.inf)
        wall = np.where(ray[..., 2] > 1e-6, (40.0 - eye[2]) / np.maximum(ray[..., 2], 1e-6), np.inf)
        wall = np.where(eye[1] + ray[..., 1] * np.where(np.isfinite(wall), wall, 0) < 9.0, wall, np.inf)
        z = np.minimum(ground, wall)
        sky = ~np.isfinite(z)
        world = eye + ray * np.where(sky, 1.0, z)[..., None]
        on_ground = ground < wall
        pattern = 0.35 + 0.2 * np.sin(world[..., 0] * 1.1) * np.cos(world[..., 1] * 0.9 + world[..., 2] * 0.7)
        matte = np.where(sky[..., None], 0.5, pattern[..., None] * np.array([1.0, 0.8, 0.6]))
        shine = np.where(sky[..., None], 0.0, np.full(3, 0.04))
        normal = np.where(on_ground[..., None], np.array([0.0, 1.0, 0.0]), np.array([0.0, 0.0, -1.0])) * ~sky[..., None]
        numbers = {"jitter": list(jitter), "mv_scale": [1.0, 1.0], "world_to_view": view.reshape(-1).tolist(), "view_to_clip": clip.reshape(-1).tolist(),
                   "paths_frame": [100.0 + step]}
        random = np.random.default_rng(step)
        textures = {"color": four(matte * random.uniform(0, 4, (height, width, 1))), "diffuse_albedo": matte.astype(np.float32), "specular_albedo": shine.astype(np.float32),
                    "normals": four(normal), "roughness": np.where(sky, 0.0, np.where(on_ground, 0.8, 0.5))[..., None].astype(np.float32),
                    "depth": np.where(sky, 1.0, clip[2, 2] + clip[3, 2] / np.where(sky, 1.0, z))[..., None].astype(np.float32),
                    "specular_hit_distance": np.where(sky, 65504, 7.0)[..., None].astype(np.float16), "output": four(matte), "transparency_layer": None}
        if pictures:
            clip_before = np.concatenate([world, np.ones((height, width, 1))], -1) @ to_clip(pictures[0][1])
            was = np.stack([(clip_before[..., 0] / clip_before[..., 3] * 0.5 + 0.5) * width, (0.5 - clip_before[..., 1] / clip_before[..., 3] * 0.5) * height], -1)
            textures["motion"] = np.where(sky[..., None], 0.0, was - np.stack([x, y], -1)).astype(np.float32)
        else:
            textures["motion"] = np.zeros((height, width, 2), np.float32)
        # A mirror on the ground: the mirrored thing's normal, brought by the paths of this frame.
        mirror = np.zeros((height, width, 4), np.float32)
        mirror[300:340, 200:260] = (*(0.0, 0.0, 0.0), 101.0 + step)
        mirrored = np.zeros((height, width, 4), np.float32)
        mirrored[..., 2] = 1.0
        textures["mirror_motion"], textures["mirror_normal"] = mirror, mirrored
        textures["normals"][300:340, 200:260, :3] = (0.0, 0.0, 1.0)
        for name, fmt in (("color", 10), ("diffuse_albedo", 26), ("specular_albedo", 26), ("normals", 10), ("roughness", 61), ("depth", 41), ("motion", 16), ("specular_hit_distance", 54), ("output", 10),
                          ("mirror_motion", 2), ("mirror_normal", 2)):
            numbers[f"{name}_format"] = fmt
        pictures.append((textures, numbers))
    return pictures


def write_rr(folder, pictures):
    """The helper's files of them."""
    folder = pathlib.Path(folder)
    folder.mkdir(parents=True, exist_ok=True)
    for letter, (textures, numbers) in zip("ab", pictures):
        lines = []
        for name, texture in textures.items():
            if texture is None:
                lines.append(f"{name} none")
                continue
            fmt = numbers[f"{name}_format"]
            packed = packed_light(texture)[..., None] if fmt == 26 else np.rint(texture * 255) if fmt == 61 else texture
            packed = packed.astype(FORMATS[fmt][0])
            packed.tofile(folder / f"{letter}_{name}.raw")
            lines.append(f"{name} {fmt} {packed.shape[1]} {packed.shape[0]} {packed.shape[1] * packed.shape[2] * packed.itemsize}")
        lines += [f"{name} {' '.join(map(repr, values))}" for name, values in numbers.items() if not name.endswith("_format")]
        (folder / f"{letter}.txt").write_text("\n".join(lines) + "\n")


def rr_faults():
    """The helper's own planted faults (RENODX_TW_TEST_RR_FAULT) and those no pointer can plant: {name: (row, change of both pictures)}."""
    def pointer(target, source):
        def change(textures, numbers):
            textures[target], numbers[f"{target}_format"] = textures[source], numbers[f"{source}_format"]
        return change

    def swapped(textures, _numbers):
        textures["diffuse_albedo"], textures["specular_albedo"] = textures["specular_albedo"], textures["diffuse_albedo"]

    def number(name, change):
        def changed(_textures, numbers):
            numbers[name] = change(numbers[name])
        return changed

    def texel(name, where, value):
        def changed(textures, _numbers):
            textures[name] = textures[name].copy()
            textures[name][where(textures)] = value
        return changed

    def both_black(textures, _numbers):
        for name in ("diffuse_albedo", "specular_albedo"):
            textures[name] = textures[name].copy()
            textures[name][350, 5] = 0

    def normals(change):
        def changed(textures, _numbers):
            textures["normals"] = textures["normals"].copy()
            textures["normals"][..., :3] = change(textures["normals"][..., :3])
        return changed

    in_sky = lambda textures: textures["depth"][..., 0] >= 1.0
    return {
        "color_albedo": ("color", pointer("color", "diffuse_albedo")), "albedos_swapped": ("albedos", swapped), "view_identity": ("normals", number("world_to_view", lambda _: np.eye(4).reshape(-1).tolist())),
        "roughness_depth": ("roughness", pointer("roughness", "depth")), "depth_roughness": ("depth", pointer("depth", "roughness")),
        "motion_sign": ("motion", number("mv_scale", lambda scale: [-part for part in scale])), "jitter_sign": ("jitter", number("jitter", lambda jitter: [-part for part in jitter])),
        "jitter not told": ("jitter", number("jitter", lambda _: [0.0, 0.0])), "normals z turned": ("normals", normals(lambda normal: normal * np.array([1, 1, -1], np.float16))),
        "normals x and z swapped": ("normals", normals(lambda normal: normal[..., ::-1])), "normals all up": ("normals", normals(lambda normal: np.broadcast_to(np.array([0, 1, 0], np.float16), normal.shape))),
        "depth turned": ("depth", lambda textures, _numbers: textures.update(depth=1.0 - textures["depth"])),
        "hit distance nobody wrote": ("specular_hit_distance", texel("specular_hit_distance", lambda _: np.s_[:], 65504)),
        "sky colour 0": ("diffuse_albedo", texel("diffuse_albedo", in_sky, 0.0)), "one pixel not a number": ("numbers", texel("color", lambda _: (100, 100), np.nan)),
        "both colours 0": ("diffuse_albedo", both_black), "no hit distance": ("specular_hit_distance", lambda textures, _numbers: textures.update(specular_hit_distance=None)),
        "the mirrors a frame late": ("mirrors", texel("normals", lambda _: np.s_[300:340, 200:260, :3], (0.0, 1.0, 0.0))),  # nothing painted: the mirror's own
    }


EYE = np.array([3.0, 20.0, -5.0])  # of the made scene


def bent_closed(normal, plane, view):
    """bent() for a normal on the plane's side, in NVIDIA's closed form [NV: RTX Remix math.slangh:528-599 getBentNormal; the formula]."""
    dot = lambda a, b: (a * b).sum(-1, keepdims=True)
    over = np.maximum(dot(plane, view), 0.0)
    clearance = np.minimum(0.98 * over, 0.01)
    along = unit(normal - plane * dot(normal, plane))
    toward = dot(along, view)
    root = np.sqrt(np.maximum(toward ** 2 + over ** 2 - clearance ** 2, 0.0))
    slope = np.where(toward >= 0, (toward + root) / (over + clearance), (over - clearance) / np.maximum(root - toward, 1e-12))
    return np.where(2.0 * dot(normal, view) * dot(normal, plane) - dot(plane, view) >= clearance, normal, unit(plane + slope * along))


def packed_normals(normal, roughness):
    """normals_of's words."""
    normal = normal / np.abs(normal).sum(-1, keepdims=True)
    p = np.stack([(normal[..., 0] + normal[..., 1] + 1) / 2, (normal[..., 1] - normal[..., 0] + 1) / 2, np.where(normal[..., 2] > 0, roughness, -roughness) * 0.5 + 0.5], -1)
    words = np.zeros(normal.shape[:2], np.uint32)
    for channel, shift in enumerate((0, 10, 20)):
        words |= np.rint(p[..., channel] * 1023).astype(np.uint32) << shift
    return words


def made_nrd():
    """The validation picture as REBLUR_Validation.cs.hlsl draws it for a level ground, a sky and a camera whose motion is right: (picture, view depth, normals, what a
    recording has of them, the matte light's distance, the words of a helper that does not bend). The left quarter is a plant's, the next one the water's; the right eighth lies higher (one plane alone has
    two eyes)."""
    height, width = 1080, 1920
    view_z = np.where(np.arange(height)[:, None] < 200, 1.0e7, 4000.0 / (np.arange(height)[:, None] - 180.0 + 1e-3)).repeat(width, 1).astype(np.float32)
    random = np.random.default_rng(1)
    normal = unit(np.array([0.1, 0.9, 0.2]) + random.uniform(-0.1, 0.1, (height, width, 3)))
    roughness = 0.3 + 0.5 * (np.arange(width) / width)
    unbent = packed_normals(normal, roughness)
    places = np.stack([view_z * np.linspace(-0.9, 0.9, width), np.where(np.arange(width) * 8 // width == 7, -0.8, -1.7) * np.ones_like(view_z), view_z], -1).astype(np.float64)
    far = np.linalg.norm(places, axis=-1)
    quarter = np.arange(width) * 4 // width
    solid = np.broadcast_to(quarter[None, :, None] > 1, (height, width, 1))
    words = packed_normals(np.where(solid, bent_closed(normal, np.array([0.0, 1.0, 0.0]), -places / far[..., None]), normal), roughness)
    level = np.uint32(32767 | (65534 << 16))
    recorded = (np.concatenate([normal, np.broadcast_to(np.where(quarter == 1, -1.0, 1.0)[None, :, None], (height, width, 1))], -1).astype(np.float32),
                np.concatenate([places + EYE, far[..., None]], -1).astype(np.float32),
                np.broadcast_to(np.where(quarter == 0, np.uint32(32767 | (65533 << 16)), level)[None, :, None], (height, width, 1)))
    high, wide = height // 4, width // 4

    def shown_pixels(size):
        """The picture's pixels that the fields along one side show, in 32 bit floats as the shader's."""
        viewports = (np.arange(size, dtype=np.float32) + np.float32(0.5)) / np.float32(size) / np.float32(0.25)
        return ((viewports - np.floor(viewports)) * np.float32(size)).astype(int)

    down, across = shown_pixels(height), shown_pixels(width)
    at = lambda index: np.ix_(down[index // 4 * high:(index // 4 + 1) * high], across[index % 4 * wide:(index % 4 + 1) * wide])
    land = lambda index: (view_z[at(index)] < SKY)[..., None]
    picture = np.zeros((height, width, 4))

    def put(index, field):
        field = np.broadcast_to(field, (high, wide, 3)).copy()
        field[5:14, 5:80] = 1.0 - field[5:14, 5:80]  # the field's name
        picture[index // 4 * high:(index // 4 + 1) * high, index % 4 * wide:(index % 4 + 1) * wide, :3] = field

    colours = frames_colours() / 255.0
    put(0, random.uniform(0, 1, (high, wide, 3)) * land(0))
    picture[16:16 + height // 15, :height // 15, :3] = 0
    picture[40:43, 40:43, :3] = 0.66
    put(1, np.repeat(normals_of(words[at(1)])[1][..., None], 3, -1))
    put(2, depth_colours(view_z[at(2)]))
    put(3, np.zeros(3))
    put(4, normals_of(words[at(4)])[0] * 0.5 + 0.5)
    put(7, np.full(3, 0.2) * land(7))
    for index in (8, 11):
        put(index, np.where(land(index), colours[50], colours[0]))
    for index in (12, 15):
        put(index, np.full(3, 0.4) * land(index))
    return np.clip(np.rint(picture * 255), 0, 255).astype(np.uint8), view_z, words, recorded, random.uniform(0.2, 1.9, (height, width)).astype(np.float32), unbent


def nrd_faults(picture, words, view_z, distance):
    """What NRD's own shader draws for each planted wrong input: {fault: (picture, normals' texture, the matte light's distance)}."""
    height, width = picture.shape[:2]
    high, wide = height // 4, width // 4
    land = np.arange(high) * 4 + 2 >= 200
    place = lambda index: (slice(index // 4 * high, (index // 4 + 1) * high), slice(index % 4 * wide, (index % 4 + 1) * wide))
    pictures = {name: picture.copy() for name in PLANTED}
    pictures["pair_motion_sign"][place(3)][land, :, :2] = 255
    pictures["pair_matrix_jitter"][place(3)][land] = (255, 0, 255, 0)
    pictures["pair_matrix_jitter"][40:43, 40:43] = (255, 0, 0, 0)
    pictures["pair_depth_unit"][place(2)][land, :, 1] = 250
    pictures["pair_hit_metres"][place(12)][land] = 255
    pictures["pair_no_history"][:] = 0
    flat = np.full_like(words, 512 | (1023 << 10) | (900 << 20))
    metres = np.minimum(distance / (2.0 - distance) * (3.0 + 0.1 * view_z), 2.0)  # its front cuts them to her form's end
    return {name: (made, flat if name == "pair_no_guides" else words, metres if name == "pair_hit_metres" else distance) for name, made in pictures.items()}


def self_test(folder):
    folder = pathlib.Path(folder)
    wrong = []

    def expect(name, row, rows):
        """`row` alone must fail (None: nothing); a planted fault may take others with it."""
        holds = (rows == [] if row is None else row in rows)
        print(f"{'ok  ' if holds else 'WRONG'} {name}: {'nothing fails' if not rows else 'fails: ' + ', '.join(rows)}")
        if not holds:
            wrong.append(name)

    def rows_of(judge):
        failed.clear()
        judge()
        rows = failed.copy()
        failed.clear()
        return rows

    write_rr(folder / "right", made_scene())
    expect("Ray Reconstruction, right", None, rows_of(lambda: rr(folder / "right", False)))
    for name, (row, change) in rr_faults().items():
        pictures = made_scene()
        for textures, numbers in pictures:
            change(textures, numbers)
        write_rr(folder / name.replace(" ", "_"), pictures)
        expect(f"Ray Reconstruction, {name}", row, rows_of(lambda: rr(folder / name.replace(" ", "_"), False)))

    picture, view_z, words, recorded, distance, unbent = made_nrd()
    right = nrd_numbers(picture, view_z, words, recorded, distance)
    for still in (False, True):
        expect(f"NRD's picture, right{', the camera stands' if still else ''}", None, rows_of(lambda: judge_nrd(right, still)))
    for name, (made, given, given_distance) in nrd_faults(picture, words, view_z, distance).items():
        numbers = nrd_numbers(made, view_z, given, recorded, given_distance)
        seen = seen_alone(name, right, numbers)[1] and not PLANTED[name](right, right)[1]
        expect(f"NRD's picture, {name}, against the right one", None, [] if seen else [name])
    spread = nrd_faults(picture, words, view_z, distance)["pair_motion_sign"][0]
    spread[:270, 480:960, :3] = 0  # the roughness wrong too
    _, seen, others = seen_alone("pair_motion_sign", right, nrd_numbers(spread, view_z, words, recorded, distance))
    expect("NRD's picture, pair_motion_sign in a second field", "roughness_off", [] if seen else others)
    straight = nrd_numbers(picture, view_z, unbent, recorded, distance)
    expect("NRD's picture, the solids' normals not bent", "normals_of_the_game", rows_of(lambda: judge_nrd(straight, True)))
    expect("NRD's picture, not bent: exactly the game's", None, [] if straight["off_the_games_by_over_5_degrees"] == 0 and abs(straight["normals_over_5_degrees"] - straight["bent_by_over_5_degrees"]) <= 0.001 else ["not the game's"])
    aged = picture.copy()
    aged[540:810, :480, :3] = np.rint(frames_colours()[950])  # the matte light's history lost everywhere
    expect("NRD's picture, no history on the ground", "history_matte", rows_of(lambda: judge_nrd(nrd_numbers(aged, view_z, words, recorded, distance), True)))

    random = np.random.default_rng(2)
    clean = np.full((360, 640, 3), 0.5, np.float32)
    raw = clean * random.uniform(0, 2, (360, 640, 1)).astype(np.float32)
    clean *= raw.mean() / 0.5
    raw, clean = (np.concatenate([light, np.full((360, 640, 1), 150.0, np.float32)], -1) for light in (raw, clean))  # the bounce's fourth channel
    middle = 320
    joined = np.concatenate([raw[:, :middle], clean[:, middle:]], 1)
    expect("the half picture, right", None, rows_of(lambda: judge_half("matte", joined, raw, clean, {})))
    expect("the half picture, both halves raw", "grain_matte", rows_of(lambda: judge_half("matte", raw, raw, raw, {})))
    expect("the half picture, the right half x .97", "half_matte_right", rows_of(lambda: judge_half("matte", np.concatenate([joined[:, :middle], joined[:, middle:] * np.array([0.97, 0.97, 0.97, 1.0], np.float32)], 1), raw, clean, {})))
    expect("the denoised play x .97", "energy_matte", rows_of(lambda: judge_half("matte", joined, raw, clean * 0.97, {})))
    print(f"SELF-TEST {'PASS' if not wrong else 'FAIL: ' + ', '.join(wrong)}")
    return bool(wrong)


if __name__ == "__main__":
    words = [word for word in sys.argv[1:] if not word.startswith("--")]
    options = set(sys.argv[1:]) - set(words)
    if not words:
        print(__doc__)
        sys.exit(2)
    if words[0] == "self-test":
        sys.exit(self_test(words[1]))
    if words[0] == "nrd":
        nrd(words[1], words[2], "--still" in options, "--keep" in options)
    elif words[0] == "half":
        half(words[1:4])
    elif words[0] == "rr":
        rr(words[1], "--keep" in options)
    elif words[0] == "planted":
        planted(*words[1:4])
    else:
        sys.exit(f"no {words[0]}")
    sys.exit(bool(failed))
