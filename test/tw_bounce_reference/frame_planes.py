# A recorded game frame's planes for tests.cpp --frame: camera.bin (light_bounce.hlsli's camera_VS_PS, 480 bytes), light.bin
# (R11G11B10), normal.bin (RGBA32F, the world normal x 0.5 + 0.5) and depth.bin (R32F, the depth buffer's value), 3840 x 2160.
# Usage: python -I frame_planes.py dump <pass dump's frame folder> <out folder>        (pass_dump.hpp: bounce.sun_draw's own)
#        python -I frame_planes.py recording <request_<frame>_0_trace.bin> <out folder> <camera.bin of a dump>
#            (rt_recording.h: positions, light, normals; the camera solved from the positions, near and far the dump's)
import json
import pathlib
import struct
import sys

import numpy as np

WIDTH, HEIGHT = 3840, 2160


def write(out, camera, light, normal, depth):
    out.mkdir(parents=True, exist_ok=True)
    np.asarray(camera, '<f4').reshape(-1)[:120].tofile(out / 'camera.bin')
    np.ascontiguousarray(light, '<u4').tofile(out / 'light.bin')
    np.ascontiguousarray(normal, '<f4').tofile(out / 'normal.bin')
    np.ascontiguousarray(depth, '<f4').tofile(out / 'depth.bin')
    print(f'{out}: sky {np.mean(depth == 1):.4f} of the pixels, depth {depth.min():.6f} to {depth.max():.6f}')


def from_dump(frame, out):
    manifest = json.loads((frame / 'manifest.json').read_text())
    event = next(event for event in manifest['events'] if event['name'] == 'bounce.sun_draw')

    def plane(index, dtype):
        part = manifest['copies'][index]['subresources'][0]
        return np.fromfile(frame / 'blobs' / part['blob'], dtype=dtype), part

    views = {slot: copy for slot, copy, *_ in event['host']['ps']['srv']}
    buffers = {slot: copy for slot, copy, *_ in event['host']['ps']['cb']}
    normal, part = plane(views[0], 'u1')  # B8G8R8A8
    normal = normal.reshape(HEIGHT, -1, 4)[:, :WIDTH][..., [2, 1, 0, 3]].astype('<f4') / np.float32(255)
    depth, part = plane(views[3], '<u4')  # R24_UNORM_X8
    depth = ((depth.reshape(HEIGHT, -1)[:, :WIDTH] & 0xFFFFFF) / 16777215.0).astype('<f4')
    light, part = plane(event['after']['bounce.light_copy'], '<u4')
    write(out, plane(buffers[0], '<f4')[0], light.reshape(HEIGHT, -1)[:, :WIDTH], normal, depth)


def from_recording(path, out, dump_camera):
    found = {}
    with open(path, 'rb') as file:
        file.seek(96)
        while True:
            kind, name_bytes, length = struct.unpack('<IIQ', file.read(16))
            if kind == 0:
                break
            name = file.read(name_bytes).decode()
            at = file.tell()
            if kind == 3:
                found[name] = at + 32
            file.seek(at + length)

    def plane(name, dtype, channels):
        return np.memmap(path, dtype=dtype, mode='r', offset=found[name], shape=(HEIGHT, WIDTH, channels))

    position = np.array(plane('positions', '<f4', 4))
    seen = position[..., 3] > 0  # w: the distance from the camera; 0: the sky
    rows, columns = np.nonzero(seen[::16, ::16])
    rows, columns = rows * 16, columns * 16
    points = position[rows, columns].astype(np.float64)
    # The camera's place: |p - c| = w, linear in c and |c|^2.
    system = np.hstack([2 * points[:, :3], np.ones((len(points), 1))])
    solved = np.linalg.lstsq(system, (points[:, :3] ** 2).sum(1) - points[:, 3] ** 2, rcond=None)[0]
    place = solved[:3]
    # The rays: (p - c) / w = s x M (ndc_x, ndc_y, 1); M's columns by the cross products' null space.
    ndc = np.stack([(columns + 0.5) / WIDTH * 2 - 1, 1 - (rows + 0.5) / HEIGHT * 2, np.ones(len(rows))], 1)
    rays = (points[:, :3] - place) / points[:, 3:4]
    equations = []
    for a, b in ((0, 1), (1, 2), (2, 0)):
        block = np.zeros((len(rows), 9))
        block[:, 3 * a:3 * a + 3] = ndc * rays[:, b:b + 1]
        block[:, 3 * b:3 * b + 3] = -ndc * rays[:, a:a + 1]
        equations.append(block)
    matrix = np.linalg.svd(np.vstack(equations), full_matrices=False)[2][-1].reshape(3, 3)
    if np.mean(((matrix @ ndc.T).T * rays).sum(1)) < 0:
        matrix = -matrix
    right, up = matrix[:, 0] / np.linalg.norm(matrix[:, 0]), matrix[:, 1] / np.linalg.norm(matrix[:, 1])
    forward = np.cross(right, up)
    forward *= np.sign(forward @ matrix[:, 2])
    scale = forward @ matrix[:, 2]
    half = np.array([right @ matrix[:, 0], up @ matrix[:, 1]]) / scale
    offset = np.array([right @ matrix[:, 2], up @ matrix[:, 2]]) / scale
    error = np.linalg.norm(np.cross((matrix @ ndc.T).T / np.linalg.norm((matrix @ ndc.T).T, axis=1, keepdims=True), rays), axis=1)
    print(f'camera {place.round(3)}, half fov tangents {half.round(5)}, offset {offset.round(6)}, right.up {right @ up:.1e}, '
          f'ray error largest {error.max():.1e} rad')
    source = np.fromfile(dump_camera, '<f4').reshape(-1, 4)
    near, far = float(source[25, 0]), float(source[25, 1])
    # Row-vector matrices; the registers hold their columns.
    camera = np.zeros((30, 4))
    camera[0, :3] = place
    view = np.eye(4)
    view[:3, :3] = np.stack([right, up, forward], 1)
    view[3, :3] = -place @ view[:3, :3]
    projection = np.zeros((4, 4))
    projection[0, 0], projection[1, 1] = 1 / half
    projection[2, :2] = -offset / half
    projection[2, 2], projection[2, 3], projection[3, 2] = far / (far - near), 1, -near * far / (far - near)
    for register, matrix in ((1, view), (5, projection), (9, view @ projection)):
        camera[register:register + 4] = matrix.T
        camera[register + 12:register + 16] = np.linalg.inv(matrix).T
    camera[25] = source[25]
    camera[27] = camera[29] = [WIDTH, HEIGHT, 1 / WIDTH, 1 / HEIGHT]
    z = np.where(seen, (position[..., :3].astype(np.float64) - place) @ forward, 1.0)
    depth = np.where(seen, far / (far - near) * (1 - near / z), 1.0)
    depth = np.round(np.clip(depth, 0, 1) * 16777215) / 16777215  # as the game's D24
    normal = np.array(plane('normals', '<f2', 4)).astype('<f4')
    normal[..., :3] = normal[..., :3] * 0.5 + 0.5
    write(out, camera, np.array(plane('light', '<u4', 1))[..., 0], normal, depth)


kind, source, target = sys.argv[1], pathlib.Path(sys.argv[2]), pathlib.Path(sys.argv[3])
if kind == 'dump':
    from_dump(source, target)
else:
    from_recording(source, target, sys.argv[4])
