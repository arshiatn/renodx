# B5-c same-frame identity (d_f16_audit_1212 rev 4 4, R-1623; game batch, Attila replay): one pass_dump frame folder
# (manifest.json + blobs\) with the f16i add-on. Each "bounce.sun_draw" event: the light after the game's draw (d:
# "bounce.light" before), after the apply (stored: "bounce.light" after), the apply's raw source s ("bounce.apply_source",
# RGBA32F, cleared to alpha 1, alpha 0 where the apply draws) and the raw arm (today's apply added into a copy of d:
# "bounce.apply_raw_arm"). R11G11B10F lights without MSAA only (the dump copies no multisampled resource).
#
# Bars (written 12-12 13:4x by lane f16i_1212, before any data; never loosened):
#  B5-c   on draws with bounce.round_apply true: stored == RNE11 / RNE10(f32(d + s)) (saturating) on 100 % of the covered
#         texels' channels.
#  NOT-D5 on draws with bounce.round_apply false: stored == the raw arm's bytes on 100 % of the texels.
#  CONTROL the raw arm misses that identity on >= 1 % of the covered channels with s > 0 (rvf16s3 NIT 6's denominator) on
#         each judged D5 draw kind (shader hash), else that kind is UNJUDGED.
#  Information: uncovered texels stored == d; the mean |error| ratio D5 / raw per kind.
# Exit 0 all judged rows pass (>= 1 D5 draw judged); 1 any FAIL; 3 nothing judged or any UNJUDGED.
# python -I b5c_check.py <frame folder>
import json
import pathlib
import sys

import numpy as np

CHANNELS = ((0, 6), (11, 6), (22, 5))  # (bit offset, mantissa bits): float11 r / g, float10 b; 5-bit exponents.
EXPONENT_BIAS = 15


def unpack_r11g11b10(words):
  out = np.empty(words.shape + (3,), np.float32)
  for channel, (offset, bits) in enumerate(CHANNELS):
    code = (words >> offset) & ((1 << (bits + 5)) - 1)
    exponent = (code >> bits).astype(np.int64)
    mantissa = (code & ((1 << bits) - 1)).astype(np.float64)
    value = np.where(exponent == 0, mantissa * 2.0 ** (1 - EXPONENT_BIAS - bits),
                     (1.0 + mantissa / (1 << bits)) * np.exp2(exponent.astype(np.float64) - EXPONENT_BIAS))
    value = np.where(exponent == 31, np.where(mantissa == 0, np.inf, np.nan), value)
    out[..., channel] = value
  return out


def rne_grid(values, bits):
  # Nearest even on a 5-bit-exponent float with `bits` mantissa bits, saturating to the largest finite value.
  v = values.astype(np.float64)
  exponent = np.floor(np.log2(np.maximum(np.abs(v), 2.0 ** (1 - EXPONENT_BIAS))))
  ulp = np.exp2(exponent - bits)
  rounded = np.rint(v / ulp) * ulp
  largest = (2.0 - 2.0 ** -bits) * 2.0 ** EXPONENT_BIAS
  return np.where(np.isfinite(v), np.minimum(rounded, largest), v)


def load(frame, copies, index):
  copy = copies[index]
  sub = copy['subresources'][0]
  data = np.fromfile(frame / 'blobs' / sub['blob'], np.uint8).reshape(sub['rows'], sub['row_bytes'])
  return copy, sub, data


def main():
  frame = pathlib.Path(sys.argv[1])
  manifest = json.loads((frame / 'manifest.json').read_text(encoding='utf-8'))
  copies = manifest['copies']
  judged = failed = unjudged = 0
  for event in manifest['events']:
    if event['name'] != 'bounce.sun_draw' or 'bounce.apply_source' not in event['after']:
      continue
    values = event['values']
    kind = f"event {event['index']} shader {values.get('bounce.shader_hash')} round_apply {values.get('bounce.round_apply')}"
    light_copy, sub, before = load(frame, copies, event['before']['bounce.light'])
    width, height = sub['width'], sub['height']
    words = lambda data: data[:, :width * 4].copy().view(np.uint32).reshape(height, width)
    d = unpack_r11g11b10(words(before))
    stored_words = words(load(frame, copies, event['after']['bounce.light'])[2])
    raw_words = words(load(frame, copies, event['after']['bounce.apply_raw_arm'])[2])
    source = load(frame, copies, event['after']['bounce.apply_source'])[2][:, :width * 16].copy().view(np.float32).reshape(height, width, 4)
    covered = source[..., 3] == 0.0
    uncovered_off = int(np.count_nonzero((stored_words != words(before))[~covered]))
    if not values.get('bounce.round_apply'):
      off = int(np.count_nonzero(stored_words != raw_words))
      verdict = 'PASS' if off == 0 else 'FAIL'
      failed += verdict == 'FAIL'
      print(f'NOT-D5 {kind}: {off} of {width * height} texels differ from the raw arm -> {verdict} (uncovered changed {uncovered_off})')
      continue
    judged += 1
    s = source[..., :3]
    expected = np.stack([rne_grid((d[..., c] + s[..., c]).astype(np.float32), CHANNELS[c][1]) for c in range(3)], -1)
    stored, raw = unpack_r11g11b10(stored_words), unpack_r11g11b10(raw_words)
    mask = np.repeat(covered[..., None], 3, -1)
    positive = mask & (s > 0)
    d5_off = int(np.count_nonzero((stored != expected)[mask]))
    raw_off = int(np.count_nonzero((raw != expected)[positive]))
    share = raw_off / max(1, int(np.count_nonzero(positive)))
    verdict = 'FAIL' if d5_off else ('PASS' if share >= 0.01 else 'UNJUDGED')
    failed += verdict == 'FAIL'
    unjudged += verdict == 'UNJUDGED'
    error = lambda x: float(np.mean(np.abs(x - expected)[mask])) if np.any(mask) else 0.0
    print(f'B5-c {kind}: {int(np.count_nonzero(covered))} covered texels, D5 off {d5_off}; CONTROL raw off {raw_off} '
          f'({share:.2%} of channels with s > 0); |err| D5 / raw {error(stored):.3g} / {error(raw):.3g}; uncovered changed '
          f'{uncovered_off} -> {verdict}')
  code = 1 if failed else (3 if unjudged or judged == 0 else 0)
  print(f'b5c_check: {judged} D5 draws judged, {failed} FAIL, {unjudged} UNJUDGED -> exit {code}')
  return code


if __name__ == '__main__':
  sys.exit(main())
