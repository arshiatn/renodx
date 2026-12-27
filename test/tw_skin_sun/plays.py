# The kernel rt_skin_sun.hlsl on a recorded battle (the card; the helper's player with RENODX_TW_PLAY_SKIN_SUN=<DXIL file>
# RENODX_TW_PLAY_OUTPUTS=1, a recorder build). The takes are older than the skin marks: CONTROL_SKIN_SUN_ALL takes every surface for skin.
#   plays.py kernels <repo root> <dxc.exe> <folder>        the kernels and each planted fault's, as DXIL files
#   plays.py judge <recording> <folder of plays>           <folder>/<kernel>/output_<frame>_0_trace.bin; exit 0 PASS, 1 FAIL
# near: the profile 1/10000 as wide, so that each point stays in its own pixel. wide: 50 times, so that points leave for other pixels.
# With share = the draw's odds of each colour (from the pixel's albedo), dot(share, weight) = 1 for every draw, so the light at the point
# comes out of the picture: dot(share, 8 x rgb).
# Bars, written before the first run:
#   near: that light is the pixel's own ray's within .02 on 99.9 % of its pixels; its colours' means 1 within .01, blue's spread above .3;
#         no light where the ray has none.
#   wide: the light is a ray's, 0 or 1 within .02, on 90 %; at least 1 % of the lit pixels are grey (no skin at the point: weight 1); at
#         least 1 % of the pixels have another light than their own ray; over blocks of 64 x 64 pixels the light stays within .05.
import pathlib
import shutil
import struct
import subprocess
import sys

UNIT = 8.0
KERNELS = {  # name: (times as wide, file, text, planted text, the bars that must see it)
  "near": ("0.0001f", None, "", "", ()),
  "wide": ("50.f", None, "", "", ()),
  "near_cut": ("0.0001f", "rt_skin_point.hlsli", "drawn.weight = density / whole;", "drawn.weight = min(density / whole, 1.f);", ("own", "mean")),
  "near_grey": ("0.0001f", "rt_skin_point.hlsli", "drawn.weight = density / whole;", "drawn.weight = 1.f;", ("spread",)),
  "near_dark": ("0.0001f", "rt_skin_sun.hlsl", "lit = visibility[id.xy] * (", "lit = (", ("dark",)),
  "wide_kept": ("50.f", "rt_skin_sun.hlsl", "if (!found) drawn.weight = 1.f;", "", ("grey",)),
  "wide_own": ("50.f", "rt_skin_sun.hlsl", "if (all(shown == id.xy)) {", "if (true) {", ("moved",)),
}


def kernels(root, dxc, out):
  source = root / "src/games/twattila"
  for name, (times, file, old, new, _) in KERNELS.items():
    folder = out / name
    helper = folder / "dlaa_helper"
    helper.mkdir(parents=True, exist_ok=True)
    for place, to in ((source, folder), (source / "dlaa_helper", helper)):
      for include in (*place.glob("*.hlsli"), *place.glob("*.h"), *place.glob("rt_skin_sun.hlsl")):
        text = include.read_bytes()
        if include.name == file:
          if text.count(old.encode()) != 1:
            print(f"INVALID: {name}: its text is there {text.count(old.encode())} times")
            return 2
          text = text.replace(old.encode(), new.encode())
        (to / include.name).write_bytes(text)
    result = subprocess.run([str(dxc), "-nologo", "-T", "cs_6_9", "-E", "main", "-O3", "-D", "OPACITY_MICROMAPS", "-D", f"CONTROL_SKIN_SUN_ALL={times}",
                             "-Fo", str(out / f"{name}.cso"), str(helper / "rt_skin_sun.hlsl")], capture_output=True, text=True)
    if result.returncode != 0:
      print(f"INVALID: {name}: {result.stderr[:1500]}")
      return 2
    shutil.rmtree(folder)
    print(f"{name}: {(out / f'{name}.cso').stat().st_size} bytes")
  return 0


# A recording file's texture by name (rt_recording.h: FileHeader 96 bytes, ChunkHeader, its name, its bytes).
def texture(path, wanted):
  import numpy
  with open(path, "rb") as file:
    file.seek(96)
    while True:
      kind, letters, size = struct.unpack("<2IQ", file.read(16))
      if kind == 0:
        return None
      name = file.read(letters).decode("ascii", "replace")
      if kind == 3 and name == wanted:
        form, width, height, _, row_bytes, _, rows, _ = struct.unpack("<8I", file.read(32))
        words = numpy.frombuffer(file.read(row_bytes * rows), numpy.uint32 if row_bytes == width * 4 else numpy.uint8)
        return form, words.reshape(rows, width)
      file.seek(size, 1)


def eights(words, channel):
  return ((words >> (8 * channel)) & 255).astype("float32") / 255.0


def judge(recording, plays):
  import numpy
  # The colours the last trace read: the newest sent up to it, which a take gives with the bounce and the reflections of the frame before.
  requests = sorted(recording.glob("request_*.bin"))
  while not requests[-1].name.endswith("_0_trace.bin"):
    requests.pop()
  albedo = next(found for found in (texture(path, "albedo") for path in reversed(requests)) if found is not None)
  if albedo[0] != 28:
    print(f"INVALID: the albedo's format is {albedo[0]}")
    return 2
  colours = [eights(albedo[1], channel) for channel in range(3)]
  share = []
  for colour in colours:
    absorbed = numpy.abs(4.09712 + 4.20863 * colour - numpy.sqrt(9.59217 + 41.6808 * colour + 17.7126 * colour * colour))
    share.append(numpy.maximum(0.88 * (1.0 - absorbed) / (1.0 + 1.5535 * absorbed), 0.0))
  whole = share[0] + share[1] + share[2]
  coloured = whole > 1e-3
  share = [part / numpy.maximum(whole, 1e-3) for part in share]
  del colours, albedo
  failed = False
  for name, (_, _, _, _, must_see) in KERNELS.items():
    output = sorted((plays / name).glob("output_*_0_trace.bin"))[-1]
    form, skin = texture(output, "skin_sun")
    _, own = texture(output, "visibility")
    own = own.astype("float32") / 255.0
    tinted = texture(output, "tint")
    if tinted is not None:
      own = numpy.where((tinted[1] & 0xFFFFFF) == 0, own, -1.0)  # colour on the way: left out of the bars with the own ray
      del tinted
    marked = ((skin >> 30) != 0) & coloured
    light = [((skin >> (10 * channel)) & 1023).astype("float32") * (UNIT / 1023.0) for channel in range(3)]
    seen = share[0] * light[0] + share[1] * light[1] + share[2] * light[2]
    red = {}
    said = [f"{int(marked.sum())} pixels"]

    def bar(key, value, good, text):
      if not good:
        red[key] = value
      said.append(f"{text} {value:.4f}")

    if form != 24 or marked.sum() < 1000000:
      red["pixels"] = 0
    if name.startswith("near"):
      lit = marked & (own >= 0.5)
      close = float((numpy.abs(seen[lit] - own[lit]) <= 0.02).mean())
      bar("own", close, close >= 0.999, "the own ray's light")
      for channel, colour in enumerate(("red", "green", "blue")):
        mean = float((light[channel][lit] / own[lit]).mean(dtype="float64"))
        bar("mean", mean, abs(mean - 1.0) <= 0.01, colour)
      spread = float((light[2][lit] / own[lit]).std(dtype="float64"))
      bar("spread", spread, spread > 0.3, "blue's spread")
      shaded = marked & (own == 0.0)
      wrong = float((seen[shaded] > 0.0).mean())
      bar("dark", wrong, wrong == 0.0 and shaded.sum() > 1000, "light without a ray's")
    else:
      ray = float(((seen[marked] <= 0.02) | (numpy.abs(seen[marked] - 1.0) <= 0.02)).mean())
      bar("ray", ray, ray >= 0.9, "a ray's 0 or 1")
      lit = marked & (seen > 0.98)
      grey = float(((light[0][lit] == light[1][lit]) & (light[1][lit] == light[2][lit])).mean())
      bar("grey", grey, grey >= 0.01, "grey")
      clear = marked & (own >= 0.0)
      moved = float((numpy.abs(seen[clear] - own[clear]) > 0.5).mean())
      bar("moved", moved, moved >= 0.01, "another ray's light")
      rows, columns = (size // 64 * 64 for size in marked.shape)
      blocks = lambda values: values[:rows, :columns].reshape(rows // 64, 64, columns // 64, 64).mean(axis=(1, 3), dtype="float64")
      full = blocks(clear) == 1.0
      apart = float(numpy.abs(blocks(seen)[full] - blocks(own)[full]).mean()) if full.any() else 1.0
      bar("blocks", apart, apart <= 0.05, f"{int(full.sum())} blocks apart")
    good = all(key in red for key in must_see) if must_see else not red
    failed = failed or not good
    print(f"{'PASS' if good else 'FAIL'} {name}{' (planted)' if must_see else ''}: red {sorted(red)}; {', '.join(said)}")
  print("FAIL" if failed else "PASS")
  return 1 if failed else 0


if __name__ == "__main__":
  if sys.argv[1] == "kernels":
    sys.exit(kernels(pathlib.Path(sys.argv[2]), pathlib.Path(sys.argv[3]), pathlib.Path(sys.argv[4])))
  sys.exit(judge(pathlib.Path(sys.argv[2]), pathlib.Path(sys.argv[3])))
