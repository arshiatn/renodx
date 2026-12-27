"""frames.py <recordings folder> <out folder>: the recorded Attila frames of tests.cpp: where the motion pass's pictures lie, its cameras
as the add-on uploaded them, and the clouds' own places (their draws' instances and vertices, the vertex shader's steps in doubles).
<out>/frames.txt, one line a frame, its fields apart by "|":
name | camera (travel, turn, still, campaign) | width | height | depth | the draws' own motion: format | file | its depth: format | file | motion handed on | cameras (60 floats of aa.hlsli aa_taa, the eye's place on the map) | clouds
Pictures are read where the recorder put them (a frame whose blob is not packed row on row stops here)."""
import glob, json, os, sys
import numpy as np

FRAMES = [("p2_sky", "p2_sky/frame_29536", "travel"), ("pan_a", "torch_pan/frame_26863", "travel"), ("pan_b", "torch_pan/frame_26864", "travel"),
          ("b195_a", "b195/frame_43576", "turn"), ("b195_b", "b195/frame_43577", "turn"), ("b201", "b201/frame_44086", "turn"), ("b202", "b202/frame_44296", "turn"),
          ("p1", "p1/frame_31380", "still"), ("p3", "p3/frame_73885", "campaign"), ("c_smoke", "c_smoke/frame_43786", "campaign")]
CLOUDS = "0x345FDD1A"  # the clouds' vertex shader
D24S8, R32G32B32A32_FLOAT, DRAWN = 44, 2, {16: 8, 34: 4, 41: 4}  # DRAWN: R32G32_FLOAT, R16G16_FLOAT, R32_FLOAT and their bytes
BARYCENTRIC = np.array([(i, j, 4 - i - j) for i in range(5) for j in range(5 - i)]) / 4.


class Frame:
    def __init__(self, path):
        self.path = path
        self.manifest = json.load(open(path + "/manifest.json", encoding="utf-8"))

    def blob(self, copy):
        return self.path + "/blobs/" + self.manifest["copies"][copy]["subresources"][0]["blob"]

    def picture(self, copy, bytes_a_pixel):
        """the picture's file, packed row on row"""
        description, part = self.manifest["copies"][copy]["desc"], self.manifest["copies"][copy]["subresources"][0]
        assert os.path.getsize(self.blob(copy)) == description["Width"] * description["Height"] * bytes_a_pixel, (self.path, copy, part)
        return self.blob(copy)

    def floats(self, event, stage, slot, count):
        entry = next(b for b in event["host"][stage]["cb"] if b[0] == slot)
        return np.fromfile(self.blob(entry[1]), np.float32)[entry[2] * 4:][:count]


def eye(frame, cameras):
    """the camera's place on the map: the game's own camera constants (place, view) that look where `cameras` do; 0 where none does (a campaign frame)"""
    seen = set()
    for event in frame.manifest["events"]:
        for stage in "vs", "ps":
            for entry in event.get("host", {}).get(stage, {}).get("cb", []):
                if entry[0] != 0 or (entry[1], entry[2]) in seen: continue
                seen.add((entry[1], entry[2]))
                constants = np.fromfile(frame.blob(entry[1]), np.float32)[entry[2] * 4:][:20].astype(np.float64)
                if len(constants) < 20: continue
                view = constants[4:].reshape(4, 4)
                if np.abs(view[2, :3] - cameras[12:15]).max() < 1e-6 and np.abs(view @ np.append(constants[:3], 1.) - [0, 0, 0, 1]).max() < 1e-2: return constants[:3]
    return np.zeros(3)


def world(instance, grid, height_scale):
    """the clouds' vertex shader (345FDD1A): instances (n, 18), grid (m, 2): places in the world (n, m, 3)"""
    instance, grid = instance[:, None].astype(np.float64), grid[None].astype(np.float64)
    turn, bend, place = instance[..., 4:8], instance[..., 8:12], instance[..., 12:15]
    a, b = np.sin(grid[..., 0] * bend[..., 2]) * turn[..., 2], np.sin(grid[..., 1] * bend[..., 2]) * turn[..., 2]
    s, c = np.sin(bend[..., 1]), np.cos(bend[..., 1])
    x, y = -b * s + a * c + place[..., 0], b * c + a * s + place[..., 2]
    s, c = np.sin(bend[..., 3]), np.cos(bend[..., 3])
    ry, rz = -y * s + x * c, y * c + x * s
    rx = np.sqrt(np.maximum(turn[..., 2] ** 2 - ry ** 2 - rz ** 2, 0)) + place[..., 1]
    s, c = np.sin(turn[..., 1]), np.cos(turn[..., 1])
    oz, w = -rx * s + rz * c, rx * c + rz * s
    s, c = np.sin(turn[..., 0]), np.cos(turn[..., 0])
    return np.stack([ry * c + w * s, (-ry * s + w * c + turn[..., 3]) * height_scale, oz], -1)


def clouds(frame):
    """15 places on every triangle of every cloud, from this frame's eye, doubles (n, 3); fully faded ones (near the horizon) left out"""
    places = []
    for event in frame.manifest["events"]:
        if event["values"].get("vs") != CLOUDS: continue
        draw, buffers = event["host"]["draw"], {b[0]: b for b in event["host"]["ia"]["vb"]}
        scale = frame.floats(event, "vs", 1, 3)[2]
        if scale <= 0: continue
        _, copy, stride, offset = buffers[1]
        instances = np.fromfile(frame.blob(copy), np.uint8)[offset + draw["first_instance"] * stride:][:draw["instance_count"] * stride].view(np.float32).reshape(-1, stride // 4)
        _, copy, stride, offset = buffers[0]
        vertices = np.fromfile(frame.blob(copy), np.uint8)[offset:]; vertices = vertices[:len(vertices) // stride * stride].view(np.float32).reshape(-1, stride // 4)
        copy, index_format, offset = event["host"]["ia"]["ib"]
        indices = np.fromfile(frame.blob(copy), np.uint8)[offset:].view(np.uint16 if index_format == 57 else np.uint32)[draw["first_index"]:][:draw["index_count"]].astype(np.int64)
        triangles = world(instances, vertices[indices + draw["vertex_offset"]][:, :2], scale).reshape(len(instances), -1, 3, 3)
        points = np.einsum("bk,ntkc->ntbc", BARYCENTRIC, triangles).reshape(-1, 3)
        level = np.hypot(points[:, 0], points[:, 2]) / np.linalg.norm(points, axis=1)
        places.append(points[1 - (level - .9) / .1 > 1 / 255.] - frame.floats(event, "vs", 0, 3).astype(np.float64))
    return np.concatenate(places) if places else np.zeros((0, 3))


def depth_read(copied, drawn, out):
    """the depth that the motion pass read. In a recording without its draws (torch_pan) the copied one is older: the sea is not in it yet.
    Where the draws' own depth is nearer by more than motion.hlsli MotionDepthMatches' gate, it is theirs"""
    bits = np.fromfile(copied, np.uint32)
    drawn = np.abs(np.fromfile(drawn, np.float32).reshape(len(bits), -1)[:, 0]).astype(np.float64)
    nearer = (drawn != 0) & (drawn < (bits & 0xFFFFFF) / 0xFFFFFF - 3.999358e-6)
    if not nearer.any(): return copied, 0
    np.where(nearer, np.rint(np.where(nearer, drawn, 0) * 0xFFFFFF).astype(np.uint32), bits).tofile(out)
    return out, int(nearer.sum())


def main(recordings, out):
    os.makedirs(out, exist_ok=True); lines = []
    for name, tail, camera in FRAMES:
        found = sorted(p for p in glob.glob(f"{recordings}/rec_dump_*/{tail}") if os.path.exists(p + "/manifest.json"))
        assert found, f"no recorded frame {tail}"
        frame = Frame(found[0].replace("\\", "/")); copies = frame.manifest["copies"]
        event = [e for e in frame.manifest["events"] if e["name"] == "aa.motion"][-1]
        after = event.get("after") or event["before"]
        width, height = copies[after["aa.motion"]]["desc"]["Width"], copies[after["aa.motion"]]["desc"]["Height"]
        depth = [i for i, c in enumerate(copies) if c["kind"] == "texture2d" and c["desc"]["Format"] == D24S8 and c["desc"]["Width"] == width][-1]
        assert copies[after["aa.motion"]]["desc"]["Format"] == R32G32B32A32_FLOAT, name
        drawn = []
        for key in "aa.drawn_motion", "aa.drawn_depth":
            view = event["values"][key + ".view_format"]
            drawn += [str(view), frame.picture(after[key], DRAWN[view])]
        read, later = depth_read(frame.picture(depth, 4), drawn[3], f"{out}/{name}.depth.bin")
        cameras = frame.floats(event, "cs", 1, 60)
        assert len(cameras) == 60 and (camera in ("travel", "turn")) != np.array_equal(cameras[:16], cameras[32:48]), (name, camera)
        place = eye(frame, cameras)
        assert camera == "campaign" or place.any(), (name, "no camera of the game fits")
        np.append(cameras, place).astype(np.float32).tofile(f"{out}/{name}.cameras.bin")
        places = clouds(frame) if name == "p2_sky" else np.zeros((0, 3)); places.tofile(f"{out}/{name}.clouds.bin")
        lines.append("|".join([name, camera, str(width), str(height), read, *drawn,
                               frame.picture(after["aa.motion"], 16), f"{out}/{name}.cameras.bin", f"{out}/{name}.clouds.bin"]))
        print(name, camera, width, height, "eye", place, "clouds' places", len(places), "pixels drawn after the copied depth", later, "from", tail)
    open(f"{out}/frames.txt", "w", newline="\n").write("\n".join(lines) + "\n")


if __name__ == "__main__":
    main(sys.argv[1].replace("\\", "/"), sys.argv[2].replace("\\", "/"))
