"""sever.py's scene with some of its soldiers captured as drawn (R-2939): a card without NVIDIA's clusters gets every soldier so, and any card
those whose set is still on its way. Without a graphics card.
  python -I -B drawn.py <recording folder> <sever.py's copy of it> <new folder> <new folder> <rays file> <truth file> <truth of the captured alone>
Two new copies, of the recording as it was and of the severed one: solid soldiers' draws, up to TRIANGLES, leave the compact draws (0
instances) and come back as captures: every man's triangles one after the other, their corners behind the vertices the recording has,
RT_DYNAMIC | RT_SEVERED. The rays go to those men alone. The second truth has nobody else in it: a play with RENODX_TW_NO_CLUSTERS has no
compact draws."""
import os, pathlib, shutil, struct, sys
import numpy
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import scene, sever

TRIANGLES = 800000
RT_DYNAMIC, RT_SEVERED = 2, 1048576
CAPTURE_COUNT, CAPTURES, MOST_CAPTURES = 604, 616, 1024  # dlaa_bridge.h Shared: rt_capture_count, rt_captures (RtCapture, 24 bytes each)


def men_drawn(world, draw):
    """All corners of a draw's men, triangle after triangle."""
    corners = world.sets[draw[0]][2]
    return numpy.concatenate([world.man(draw, index)[1][corners].reshape(-1, 4) for index in range(draw[2])])


def write(folder, world, chosen, out):
    out = pathlib.Path(out)
    out.mkdir(parents=True)
    for path in pathlib.Path(folder).iterdir():
        if path.is_file() and path.name != world.path.name and not path.name.startswith(("output_", "digest_")):
            os.link(path, out / path.name)
    data = bytearray(world.path.read_bytes())
    _, width, height, _, row_bytes, first_row, rows, _ = world.header
    count = struct.unpack_from("<I", data, world.block_at + CAPTURE_COUNT)[0]
    first, soups = (first_row + rows) * width, []
    draws = world.draws.tolist()
    if count + len(chosen) > MOST_CAPTURES or row_bytes != width * 16:
        raise SystemExit("no room for the captures")
    for number in chosen:
        soups.append(men_drawn(world, draws[number]))
        struct.pack_into("<Q4I", data, world.block_at + CAPTURES + count * 24, 0x5E7E << 48 | number, first, len(soups[-1]), RT_DYNAMIC | RT_SEVERED, 0)
        struct.pack_into("<I", data, world.block_at + world.draws_at + number * scene.DRAW.itemsize + scene.DRAW.fields["men"][1], 0)
        first, count = first + len(soups[-1]), count + 1
    struct.pack_into("<I", data, world.block_at + CAPTURE_COUNT, count)
    soup = numpy.concatenate(soups)
    more = -(-len(soup) // width)
    if first_row + rows + more > height:
        raise SystemExit("no room for the corners")
    struct.pack_into("<Q", data, world.vertices_at - 16, struct.unpack_from("<Q", data, world.vertices_at - 16)[0] + more * row_bytes)
    struct.pack_into("<I", data, world.vertices_at + 24, rows + more)
    end = world.texels + rows * row_bytes
    with open(out / world.path.name, "wb") as file:
        file.write(data[:end])
        file.write(soup.tobytes().ljust(more * row_bytes, b"\0"))
        file.write(data[end:])
    return len(soup) // 3


def main(folder, severed, out_whole, out_severed, rays, truth, truth_alone):
    whole, world = scene.Scene(folder), scene.Scene(severed)
    draws = world.draws.tolist()
    chosen, triangles = [], 0
    for number in numpy.random.default_rng(2940).permutation(len(draws)).tolist():
        draw = draws[number]
        size = draw[2] * len(world.sets[draw[0]][2])
        if draw[3] & scene.RT_UNIT and not draw[3] & scene.RT_FOLIAGE and draw[2] and triangles + size <= TRIANGLES:
            chosen.append(number)
            triangles += size
    bodies, captured = [], []
    for number, draw in enumerate(draws):
        if not draw[3] & scene.RT_UNIT:
            continue
        masked, own = bool(draw[3] & scene.RT_FOLIAGE), len(world.sets[draw[0]][2])
        for index in range(draw[2]):
            fourth = world.man(draw, index)[1][:, 3]
            cut = (fourth.view("<u4") == sever.MARK).any() if masked else (fourth != 1).any()
            bodies.append((draw, index, masked, fourth.copy() if cut else None, index * own + numpy.arange(own) if number in chosen else None))
            captured.append(number in chosen)
    captured = numpy.array(captured)
    print(f"{len(chosen)} draws captured, {int(captured.sum())} men, {sum(body[3] is not None for body, drawn in zip(bodies, captured) if drawn)} of them cut, "
          f"{write(folder, whole, chosen, out_whole)} and {write(severed, world, chosen, out_severed)} triangles")
    played = scene.Scene(out_severed)
    sever.shoot(world, bodies, rays, truth, captured, None, played)
    sever.shoot(world, bodies, rays, truth_alone, captured, captured, played)


if __name__ == "__main__":
    main(*sys.argv[1:])
