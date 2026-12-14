# A6 same-invocation identity (fable_ctl_invalid_1214 A6 as opus_check_fable_ctl_1214 upheld it, f16g_1213 README
# 'Closed 12-14 09:2x' A-M5; game batch, Attila replay): one pass_dump frame folder (manifest.json + blobs\) of an A6 pin
# (f16i_1212 0d410dd59 on). Each "bounce.sun_draw" event: d the light before the draw ("bounce.light" before: the dump's
# own copy of the game's target, never t40's "bounce.light_copy"), stored ("bounce.light" after), the export e
# ("bounce.apply_export", RGBA32F, cleared to alpha 1: the D5 draw's own `added` at SV_Target1, alpha 0 where it draws),
# the check draw's s ("bounce.apply_source") and the raw arm ("bounce.apply_raw_arm"). R11G11B10F lights without MSAA
# only (the dump copies no multisampled resource). b5c_check.py's unpack / rounding / loader (pinned 3e005659, beside
# this file).
#
# Bars (copied from A-M5 2 / 4 / 6 and opus_check_fable_ctl_1214 code item 10, written there 12-14 09:2x / 09:3x before
# any data of an A6 pin; never loosened):
#  A6      on draws with bounce.round_apply true: stored == RNE11 / RNE10(f32(d + e)) (saturating) on 100 % of the
#          export's covered texels' channels.
#  COVER   the export's covered texels == the check draw's (xor 0 texels), else FAIL.
#  CONTROL the raw arm misses RNE(f32(d + s)), s the check draw's, on >= 1 % of the check's covered channels with s > 0
#          (b5c_check.py :87-90), else that draw is UNJUDGED.
#  C3      stored == d on every texel the export does not cover ("uncovered changed 0"), else UNJUDGED (those texels are
#          not judged).
#  NOT-D5  on draws with bounce.round_apply false: stored == the raw arm's bytes on 100 % of the texels (b5c_check's row).
#  A sun draw with the check copies and without the export, or the reverse: UNJUDGED.
#  Information (CROSS, A-M5 6): texels where the check draw's s differs from e (any channel), texels beyond +-0.5 f32 ULP
#  of e, the largest relative difference |s - e| / e, NaN export channels. The A6 row also prints the export's covered
#  NaN / inf channels (12-14 14:3x, rv_sonnet_a6_1214 S5): such a FAIL is not a rounding miss.
# Exit 0 all rows pass (>= 1 D5 draw judged); 1 any FAIL; 3 nothing judged or any UNJUDGED; 4 b5c_check.py not the pin;
# 5 a crash (any exception, its last line 'a6_check: crashed'; the judge reads every exit but 0 / 1 / 3 as INVALID).
# python -I a6_check.py <frame folder>
import hashlib
import importlib.util
import json
import pathlib
import sys

import numpy as np

B5C = pathlib.Path(__file__).resolve().with_name('b5c_check.py')
B5C_SHA = '3e0056598e000b173ad32e5d30fdbbce1b7dbd0e930a100b79427c15c0ef712f'
CHECK = ('bounce.apply_source', 'bounce.apply_raw_arm')
EXPORT = 'bounce.apply_export'


def main():
  if hashlib.sha256(B5C.read_bytes()).hexdigest() != B5C_SHA:
    print(f'a6_check: {B5C} is not the pin {B5C_SHA[:16]} -> exit 4')
    return 4
  spec = importlib.util.spec_from_file_location('b5c_check_pinned', B5C)
  b5c = importlib.util.module_from_spec(spec)
  spec.loader.exec_module(b5c)
  frame = pathlib.Path(sys.argv[1])
  manifest = json.loads((frame / 'manifest.json').read_text(encoding='utf-8'))
  copies = manifest['copies']
  judged = failed = unjudged = 0
  for event in manifest['events']:
    after = event['after']
    if event['name'] != 'bounce.sun_draw' or not (set(CHECK) | {EXPORT}) & set(after):
      continue
    values = event['values']
    kind = f"event {event['index']} shader {values.get('bounce.shader_hash')} round_apply {values.get('bounce.round_apply')}"
    if not set(CHECK) | {EXPORT} <= set(after):
      unjudged += 1
      print(f'A6 {kind}: copies {sorted((set(CHECK) | {EXPORT}) & set(after))}, missing {sorted((set(CHECK) | {EXPORT}) - set(after))} -> UNJUDGED')
      continue
    _, sub, before = b5c.load(frame, copies, event['before']['bounce.light'])
    width, height = sub['width'], sub['height']
    words = lambda data: data[:, :width * 4].copy().view(np.uint32).reshape(height, width)
    floats = lambda name: b5c.load(frame, copies, after[name])[2][:, :width * 16].copy().view(np.float32).reshape(height, width, 4)
    d_words = words(before)
    stored_words = words(b5c.load(frame, copies, after['bounce.light'])[2])
    raw_words = words(b5c.load(frame, copies, after['bounce.apply_raw_arm'])[2])
    export, source = floats(EXPORT), floats('bounce.apply_source')
    covered, check_covered = export[..., 3] == 0.0, source[..., 3] == 0.0
    uncovered_off = int(np.count_nonzero((stored_words != d_words)[~covered]))
    if not values.get('bounce.round_apply'):
      off = int(np.count_nonzero(stored_words != raw_words))
      verdict = 'PASS' if off == 0 else 'FAIL'
      failed += verdict == 'FAIL'
      print(f'NOT-D5 {kind}: {off} of {width * height} texels differ from the raw arm -> {verdict} (uncovered changed {uncovered_off})')
      continue
    judged += 1
    d, stored, raw = b5c.unpack_r11g11b10(d_words), b5c.unpack_r11g11b10(stored_words), b5c.unpack_r11g11b10(raw_words)
    nearest = lambda x: np.stack([b5c.rne_grid((d[..., c] + x[..., c]).astype(np.float32), b5c.CHANNELS[c][1]) for c in range(3)], -1)
    e, s = export[..., :3], source[..., :3]
    mask = np.repeat(covered[..., None], 3, -1)
    a6_off = int(np.count_nonzero((stored != nearest(e))[mask]))
    nonfinite = int(np.count_nonzero(~np.isfinite(e[mask])))
    xor = int(np.count_nonzero(covered ^ check_covered))
    positive = np.repeat(check_covered[..., None], 3, -1) & (s > 0)
    raw_off = int(np.count_nonzero((raw != nearest(s))[positive]))
    share = raw_off / max(1, int(np.count_nonzero(positive)))
    if a6_off or xor:
      verdict = 'FAIL'
    else:
      verdict = 'PASS' if share >= 0.01 and uncovered_off == 0 else 'UNJUDGED'
    failed += verdict == 'FAIL'
    unjudged += verdict == 'UNJUDGED'
    print(f'A6 {kind}: {int(np.count_nonzero(covered))} texels the export covers, D5 off its export {a6_off}; COVER xor {xor} texels; CONTROL raw off {raw_off} '
          f'({share:.2%} of the check\'s channels with s > 0); uncovered changed {uncovered_off}; NaN / inf export channels {nonfinite} -> {verdict}')
    both = covered & check_covered
    with np.errstate(invalid='ignore', divide='ignore'):
      differs = (s.view(np.uint32) != e.view(np.uint32)) & both[..., None]
      half_ulp = (np.nextafter(e, np.float32(np.inf)) - e) / 2
      beyond = (np.abs(s.astype(np.float64) - e) > half_ulp) & both[..., None]
      relative = np.where(differs, np.abs(s.astype(np.float64) - e) / np.abs(e.astype(np.float64)), 0.0)
    nan = int(np.count_nonzero(np.isnan(e) & covered[..., None]))
    largest = float(np.nanmax(relative)) if np.any(differs) else 0.0
    print(f'CROSS {kind}: {int(np.count_nonzero(differs.any(-1)))} texels where the check draw\'s s differs from the export, '
          f'{int(np.count_nonzero(beyond.any(-1)))} beyond +-0.5 ULP of it, largest relative difference {largest:.3g}; NaN export channels {nan} (information)')
  code = 1 if failed else (3 if unjudged or judged == 0 else 0)
  print(f'a6_check: {judged} D5 draws judged, {failed} FAIL, {unjudged} UNJUDGED -> exit {code}')
  return code


if __name__ == '__main__':
  try:
    code = main()
  except Exception as error:
    print(f'a6_check: crashed ({type(error).__name__}: {error}) -> exit 5')
    code = 5
  sys.exit(code)
