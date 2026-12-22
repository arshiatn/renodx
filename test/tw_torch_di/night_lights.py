# The torches of a recorded night frame, for tests.cpp's NightLights: python -I night_lights.py <frame_inputs.py's folder>
# <the light draw's instances (.npy: colour rgb, -, place xyz, reach)> <tiles>. Writes lights_<n>.bin into the folder for lists
# of 64 and 128 lights: the listed lights as rt_core.hpp picks them (brightest channel x reach^2 / distance^2), `tiles` random
# 8 x 8 tiles of the frame at 3840 x 2160 with their lists as the helper builds them (the first 32 listed lights that reach a
# pixel of the tile), their DI pixels (more than 4 of those reach) and up to 3 other pixels each; and what each record must
# read: every light's light, and the game's draws' part by the rule of rt_local_lights.hlsli, worked out here on its own.
# Layout: uint32 lights, records; the lights (8 floats: place, reach, brightness, list place, brightest channel, -); 128 x 4 floats, the list; the records (16 words); 2 floats a record.
import os
import sys

import numpy as np

W, H, SAME_PLACE, SAME_REACH = 3840, 2160, 0.25, 0.3
folder, instances, tiles = sys.argv[1], sys.argv[2], int(sys.argv[3])


def plane(name, dtype):
    return np.memmap(os.path.join(folder, name + '.bin'), dtype, 'r')


camera = np.array(plane('camera', np.float32)).reshape(-1, 4)
viewport = np.array(plane('point_light', np.float32))
depth_stencil = plane('depth_stencil', np.uint32).reshape(H, W)
normals = plane('channel_0', np.uint8).reshape(H, W, 4)
eye, inverse, screen = camera[0, :3], camera[21:25].astype(np.float64), camera[27]
lights = np.load(instances)
lights = lights[lights[:, 7] > 0]
lights = lights[np.sort(np.unique(lights[:, 4:8], axis=0, return_index=True)[1])]
place, reach = lights[:, 4:7].astype(np.float64), lights[:, 7].astype(np.float64)
brightness = lights[:, :3].astype(np.float64) @ np.array([0.2126, 0.7152, 0.0722])
score = lights[:, :3].max(1) * reach ** 2 / np.maximum(((place - eye) ** 2).sum(1), 1)
rank = np.argsort(-score, kind='stable')

for count in (64, 128):
    rng = np.random.default_rng(1)
    listed = rank[:count]
    index_of = np.full(len(lights), -1)
    index_of[listed] = np.arange(count)
    records, wants, unlisted = [], [], 0
    rows, columns = np.divmod(rng.choice((W // 8) * (H // 8), tiles, replace=False), W // 8)
    for y0, x0 in zip(rows * 8, columns * 8):
        block = depth_stencil[y0:y0 + 8, x0:x0 + 8].reshape(-1)
        depth = (block & 0xFFFFFF) / 16777215.0
        surface = ((block >> 24 & 3) == 1) & (depth > 0) & (depth < 1)
        if not surface.any():
            continue
        y, x = (axis.reshape(-1) for axis in np.mgrid[y0:y0 + 8, x0:x0 + 8])
        u = ((x + .5) * screen[2] - viewport[0]) / viewport[2]
        v = ((y + .5) * screen[3] - viewport[1]) / viewport[3]
        world = np.stack([u * 2 - 1, 1 - 2 * v, depth, np.ones(64)], 1) @ inverse.T
        world = world[:, :3] / world[:, 3:4]
        normal = normals[y0:y0 + 8, x0:x0 + 8].reshape(-1, 4)[:, [2, 1, 0]] / 255. * 2 - 1
        normal /= np.maximum(np.linalg.norm(normal, axis=1, keepdims=True), 1e-6)
        reached_by = np.linalg.norm(world[:, None] - place[listed][None], axis=2) < reach[listed]
        facing = np.einsum('pli,pi->pl', place[listed][None] - world[:, None], normal) > 0
        reached_by &= facing & surface[:, None]
        tile = np.nonzero(reached_by.any(0))[0][:32]  # the tile's list: indices into the frame's list
        if len(tile) == 0:
            continue
        di = surface & (reached_by[:, tile].sum(1) > 4)
        others = np.nonzero(surface & ~di)[0]
        others = rng.permutation(others)[:3]
        slots = np.full(32, 255, np.uint8)
        slots[:len(tile)] = tile
        for pixel in np.concatenate([np.nonzero(di)[0], others]):
            word = 0
            if not di[pixel]:
                blocked = reached_by[pixel, tile] & (rng.random(len(tile)) < .5)
                word = 0xFFFFFFFF & ~int(sum(1 << int(slot) for slot in np.nonzero(blocked)[0]))
            p, n = world[pixel].astype(np.float32).astype(np.float64), normal[pixel].astype(np.float32).astype(np.float64)
            away = np.linalg.norm(place - p, axis=1)
            near = np.nonzero(away < reach)[0]
            lit = brightness[near] * (1 - away[near] / reach[near]) ** 2 * np.maximum((place[near] - p) @ n / np.maximum(away[near], 1e-9), 0)
            total = game = 0.
            for light, share in zip(near, lit):
                total += share
                apart = np.linalg.norm(place[listed[tile]] - place[light], axis=1)
                own = (apart < SAME_PLACE) & (np.abs(reach[listed[tile]] - reach[light]) <= SAME_REACH * np.maximum(reach[listed[tile]], reach[light]))
                visible = 1
                if own.any():
                    visible = word >> int(np.argmin(np.where(own, apart, np.inf))) & 1
                elif not di[pixel] and (apart < SAME_PLACE).any():
                    visible = word >> int(np.argmin(apart)) & 1
                game += share * visible
                unlisted += share if di[pixel] and index_of[light] < 0 else 0
            records.append(slots.tobytes() + np.array(p, np.float32).tobytes() + np.uint32(di[pixel]).tobytes()
                           + np.array(n, np.float32).tobytes() + np.uint32(word).tobytes())
            wants.append((total, game))
    table = np.zeros((len(lights), 8), np.float32)
    table[:, :3], table[:, 3], table[:, 4] = place, reach, brightness
    table[:, 5] = np.frombuffer(index_of.astype(np.int32).tobytes(), np.float32)
    table[:, 6] = lights[:, :3].max(1)
    listing = np.zeros((128, 4), np.float32)
    listing[:count, :3], listing[:count, 3] = place[listed], reach[listed]
    with open(os.path.join(folder, f'lights_{count}.bin'), 'wb') as file:
        file.write(np.array([len(lights), len(records)], np.uint32).tobytes() + table.tobytes() + listing.tobytes() + b''.join(records)
                   + np.array(wants, np.float32).tobytes())
    di_count = sum(record[44] for record in records)
    print(f'list {count}: {len(lights)} lights, {len(records)} records, {di_count} DI pixels, unlisted lights there {unlisted:.4g}')
