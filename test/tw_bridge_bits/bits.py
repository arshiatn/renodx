# dlaa_bridge.h's flag words and the helper's TRACE_* / LIGHTS_* bits (d_lanei_1207 12.2, 12.6, 13.4; R-1032, R-157 lane I).
# Every constexpr uint32_t of the bridge is placed in a word by the table below (prefix, the non-flag list, then the region it
# sits in); an unplaced constant fails. In a flag word each value is one bit (or a field of its width), no two names on one
# bit; rt_di_ok and rt_di_flags also hold the reserved values below. The helper's TRACE_* / LIGHTS_* constants each have a word too
# (rt_flags for the trace request's b0 word 1), so a bridge rt_flags bit on a helper bit fails unless the pair is on the
# baseline, and a baseline pair is kept only while its reason stands in the helper's code.
# Out of scope (J-N1): the helper's PATH_* (its own path-constant word, translated from the bridge's, never passed raw).
# Usage: bits.py <repo root> [git refs...]: the worktree's files, or each ref's (git show). Each tree must PASS and each of
# the 13 controls applied to it must FAIL for its reason. Exit 0 PASS, 1 FAIL, 2 INVALID (a control did not fail as meant).
import re
import subprocess
import sys

BRIDGE = "src/games/twattila/dlaa_bridge.h"
HELPER = "src/games/twattila/dlaa_helper/rt_d3d12.hpp"
PREFIX = [("RT_DI_OK_", "rt_di_ok"), ("RT_DI_", "rt_di_flags"), ("RT_RESTIR_", "rt_restir_flags"),
          ("RT_PLACE_", "placement_flags"), ("RT_REFLECTION_", "rt_reflection_flags"), ("RT_SCENE_", "rt_scene_flags"),
          ("RT_PIECE_ANSWER_SHIFT", "rt_piece_answer"), ("RT_PIECE_SHIFT", "piece_place"),
          ("RT_LATE_", "enum:late_layer"), ("RT_LAYER_", "layer_flags"), ("RT_VOLUME_", "enum:volume_quality"),
          ("RT_NRD_OFF_", "rt_nrd_off"), ("RT_LIST_", "rt_light_flags"), ("UPSCALER_", "enum:upscaler"), ("DLSS_REFUSED_", "enum:dlss_refused"), ("FG_BACKEND_", "enum:fg_backend"),  ("FSR_INPUT_", "fsr_inputs"),
          ("RR_LAST_FOG", "rr_last_guides"), ("RR_LAST_GRAY", "rr_last_guides"), ("RR_LAST_ROUGHNESS", "rr_last_guides"),
          ("HELPER_EXIT_", "enum:helper_exit"), ("READY_", "enum:ready"), ("WARM_", "warm_features"),
          ("RT_MASK_", "mask_word"), ("RT_ROOM_", "rt_room"), ("RT_PIECE_READS", "rt_piece_answer")]
REGIONS = [("struct RtCapture", "capture_flags"), ("// Request flags.", "rt_flags"), ("// Path flags (v8).", "rt_path_flags"),
           ("// Reflection flags", None)]
NON_FLAGS = {"VERSION", "OLDEST_VERSION", "ADDED_CORNERS_VERSION", "RT_TRANSFER_WIDTH", "RT_TRANSFER_HEIGHT", "RT_CAPTURES", "RT_DRAWN", "RT_SMOKE_MAP_SIZE", "RT_SMOKE_MAP_LAYERS", "RT_SMOKE_VIEW_TEXELS",
             "RT_ATLAS_SIZE", "RT_ATLAS_SLICES", "RT_ENVIRONMENT_SIZE", "RT_MAX_LIGHTS", "RT_ALL_LIGHTS", "RT_LISTED_LIGHTS", "RT_LIGHT_TILE", "RT_NO_LIGHT", "RT_NO_BODY", "RT_BODIES_VERSION", "RT_BOUNCE_STRENGTH_VERSION",
             "RT_PLACEMENTS", "RT_COMPACT_DRAWS", "RT_NEW_SETS", "RT_CLUSTER_DATA_BYTES", "RT_CLUSTER_TRIANGLES",
             "RT_CLUSTER_VERTICES", "RT_DYNAMIC_TRIANGLES", "RT_DYNAMIC_CLUSTERS", "RT_CAPTURE_CLUSTER_TRIANGLES",
             "RT_DYNAMIC_UVS", "MASKS_VERSION", "RT_TORCH_PARTS_VERSION", "SET_EXCHANGE_VERSION", "RT_PLACES_VERSION", "RT_PLACES_NONE", "PATH_KEEP_LIGHT_FRAMES", "HELPER_RESTARTS", "RT_SET_POSES_VERSION",
             "RT_VOLUME_ANSWER_FRAMES", "RT_VOLUME_VERSION", "RT_VOLUME_SUN_VERSION", "RT_SMOKE_TORCHES_VERSION", "RT_SMOKE_TABLE_WIDTH", "RT_FOG_MARCH_VERSION",
             "RT_SMOKE_TABLE_HEIGHT", "RT_SMOKE_START_ROW", "RT_SMOKE_TORCH_ROW", "RT_SMOKE_ENTRY_ROW", "RT_SMOKE_ROW_WORDS", "RT_SMOKE_ENTRIES",
             # v77's: the two fields of RtPlacement::surface (one holds the word's low 12 bits, the other the rest), sizes, places.
             "ROOM_VERSION", "RT_REFUSED",
             "MATERIALS_VERSION", "RT_WATER_LOBE_VERSION", "RT_WATER_BENT_VERSION", "RT_PT_FALLBACK_VERSION", "RT_PIECES_VERSION", "RT_SEE_THROUGH_VERSION", "RT_LATE_LAYERS", "RT_LAYERS_VERSION", "RT_LAYER_DRAWS", "RT_LAYER_CORNERS", "RT_LAYER_INSTANCES", "RT_LAYER_CONSTANTS_FIRST", "RT_PIECES", "RT_FIRST_PIECE", "RT_PIECE_CORNER", "RT_NO_ROWS", "RT_PIECE_TEST_BYTES", "RT_SHARC_FORM_GUIDE", "RT_SHARC_FORM_RTXPT",
             "RT_SURFACE_NUMBER", "RT_VALUES_FIRST_SHIFT", "RT_NO_VALUES", "RT_NO_CORNERS", "RT_MATERIALS", "RT_SURFACES",
             "RT_CONSTANT_ROWS", "RT_CONSTANT_ROW_BYTES", "RT_SURFACE_REGISTERS", "RT_VERTEX_VALUE_BYTES", "RT_VERTEX_VALUES",
             "RT_INSTANCE_VALUE_BYTES", "RT_INSTANCE_VALUES", "RT_SURFACE_CONSTANT_BYTES", "RT_MATERIAL_CONSTANT_BYTES", "RT_FRAME_TIME",
             "RT_FRAME_WIND", "RT_FRAME_SNOW", "RT_FRAME_WEATHER", "RT_FRAME_RAIN_GLOSS", "RT_FRAME_RAIN_SPECULAR", "RT_FRAME_GRASS_FADE", "RT_FRAME_LEAF_LIGHT", "RT_FRAME_VALUES",
             "GROUND_VERSION", "SMOOTH_EDGES_VERSION", "RT_SMOOTH_EDGES_VALUE", "RT_SMOOTH_EDGES_CORNERS_ALONE", "RT_GROUND_CONSTANTS_FIRST", "RT_GROUND_CONSTANT_BYTES", "RT_GROUND_SUMS", "RT_GROUND_LEVELS", "RT_GROUND_LEAST_SIZE", "RT_GROUND_MAPS", "RT_GROUND_REFUSED",
             "RR_LAST_GUIDES_VERSION", "FG_HUD_ALPHA_VERSION", "MOVING_VERSION", "RT_REFLECTION_LIMIT_VERSION", "RT_MOVING_SURFACES", "RT_ALL_SURFACES", "RT_MOVING_VALUES", "RT_FRAME_CONSTANTS_FIRST"}
FIELDS = {"RT_SMOKE_QUALITY_SHIFT": 2, "RT_RESTIR_UNIFIED_QUALITY_SHIFT": 2, "RT_RESTIR_UNIFIED_RANGE_SHIFT": 2, "RT_RESTIR_SKY_FORM_SHIFT": 2, "RT_RESTIR_SHARC_VIEW_SHIFT": 3, "RT_RESTIR_SHARC_FORM_SHIFT": 2, "RT_DI_TORCH_QUALITY_SHIFT": 3,
          "RT_DI_TORCH_LISTS_SHIFT": 2, "LIGHTS_NEEAT_CANDIDATES_SHIFT": 3, "LIGHTS_NEEAT_RAYS_SHIFT": 2, "LIGHTS_NEEAT_LISTS_SHIFT": 2,
          "RT_REFLECTION_LIMIT_SHIFT": 8,
          "RT_ROOM_REFUSED_SHIFT": 30, "RT_MASK_CHANNEL_SHIFT": 2, "RT_MASK_ADDRESS_U_SHIFT": 2, "RT_MASK_ADDRESS_V_SHIFT": 2,
          "RT_PIECE_SHIFT": 6, "RT_PIECE_ANSWER_SHIFT": 30}  # a shift and its field's width in bits
FIELD_MASKS = {"RT_MASK_ID"}  # a field given by its bits
# Values that waiting branches and written designs have taken; each goes when its constant lands (R-2412, coordinator 12-22).
RESERVED = {"rt_di_ok": {4: "column lists", 8: "smoke shadows", 64: "guided paths",
                         8192: "fog volume array", 1 << 31: "control"},
            "rt_di_flags": {256: "smoke fallback"}}
HELPER_WORDS = {"TRACE_SMOKE": "rt_flags", "TRACE_NRD_AMBIENT": "rt_flags", "TRACE_PART_SUN": "rt_flags",
                "TRACE_PART_AMBIENT": "rt_flags", "LIGHTS_GRADIENT_NOISE": "rt_flags", "TRACE_SHEETS": "rt_flags",
                "TRACE_SUN_NOISE_STILL": "rt_flags", "TRACE_CARDS_MET": "rt_flags",
                "TRACE_NRD_BOUNCE": "bounce_word", "LIGHTS_IN_PATHS": "lights_in_bounce",
                "LIGHTS_REGIR": "lights_in_bounce",
                "LIGHTS_TORCH_IRRADIANCE": "lights_in_bounce", "LIGHTS_TAIL_SKY": "lights_in_bounce",
                "LIGHTS_SHORT_RANGE": "lights_in_bounce",
                "LIGHTS_LOBE_GUIDE": "lights_in_bounce", "LIGHTS_ALL": "lights_in_bounce",
                "LIGHTS_SHINE_IN_PATHS": "lights_in_bounce", "LIGHTS_OCCLUSION_NORMAL": "lights_in_bounce", "LIGHTS_WATER_LOBE": "lights_in_bounce", "LIGHTS_WATER_BENT": "lights_in_bounce",
                "LIGHTS_ONE_RAY": "lights_in_bounce",
                "LIGHTS_FIRES": "lights_in_bounce", "LIGHTS_FIRES_APPROXIMATE": "lights_in_bounce",
                "LIGHTS_NEEAT_CANDIDATES_SHIFT": "lights_in_bounce",
                "LIGHTS_NEEAT_RAYS_SHIFT": "lights_in_bounce",
                "LIGHTS_NEEAT_LISTS_SHIFT": "lights_in_bounce"}
# The baseline (12.6): bit, the two names, the helper's code that gives the reason, the reason. Added only with that code.
BASELINE = [
  (25, "RT_START_PAST", "TRACE_SHEETS", r"static_assert\(TRACE_SHEETS == dlaa_bridge::RT_START_PAST\)",
   "RT_START_PAST is masked out of the trace's word; the helper pins TRACE_SHEETS to it (hab)"),
  (11, "RT_GPU_MICROMAPS", "TRACE_SUN_NOISE_STILL", r"static_assert\(TRACE_SUN_NOISE_STILL == dlaa_bridge::RT_GPU_MICROMAPS\)",
   "RT_GPU_MICROMAPS is masked out of the trace's word; the helper pins the still sun noise's bit to it (OP-066)"),
  (10, "RT_PROFILE", "TRACE_CARDS_MET", r"static_assert\(TRACE_CARDS_MET == dlaa_bridge::RT_PROFILE\)",
   "RT_PROFILE is masked out of the trace's word; the helper pins the flat soldiers' cards' bit to it"),
  (30, "TRACE_PART_SUN", "LIGHTS_GRADIENT_NOISE", r"on the local lights' dispatch alone \(rt_trace's PART_SUN there\)",
   "helper vs helper: PART_SUN on rt_trace's dispatch, GRADIENT_NOISE on rt_lights'; the bridge never claims bit 30")]
# The trace's b0 word 1: the bridge's rt_flags without these.
TRACE_MASK = re.compile(r"\brt_flags & ~\(((?:[^()]|\([^()]*\))*)\)")
CONST = re.compile(r"^\s*(?:static\s+)?constexpr uint32_t (\w+) = ([0-9xXa-fA-F]+u?(?: << \d+)?);")


def value(text):
  text = text.rstrip("u") if text.lower().startswith("0x") else text.replace("u", "")
  if "<<" in text:
    a, b = text.split("<<")
    return int(a.strip(), 0) << int(b)
  return int(text, 0)


def check(bridge, helper):
  problems, words, region = [], {}, None
  for n, line in enumerate(bridge.splitlines(), 1):
    for mark, word in REGIONS:
      if line.startswith(mark):
        region = word
    m = CONST.match(line)
    if not m:
      continue
    name = m.group(1)
    if name in NON_FLAGS:
      continue
    word = next((w for p, w in PREFIX if name.startswith(p)), region)
    if word is None:
      problems.append(f"unplaced {name} :{n}")
      continue
    words.setdefault(word, []).append((name, value(m.group(2))))
  for m in filter(None, map(CONST.match, helper.splitlines())):
    name = m.group(1)
    if not name.startswith(("TRACE_", "LIGHTS_")):
      continue
    if name not in HELPER_WORDS:
      problems.append(f"helper bit {name} has no word")
      continue
    words.setdefault(HELPER_WORDS[name], []).append((name, value(m.group(2))))
  values = {name: v for members in words.values() for name, v in members}
  active = set()
  masks = [set(re.findall(r"dlaa_bridge::(\w+)", mask)) for mask in TRACE_MASK.findall(helper)]
  for b, first, second, reason, why in BASELINE:
    if first in values and second in values:
      if values[first] != 1 << b or values[second] != 1 << b:
        problems.append(f"baseline ({b}, {first}, {second}) broken: {values[first]}, {values[second]} (want 1u << {b} each)")
      elif not re.search(reason, helper):
        problems.append(f"baseline ({b}, {first}, {second}) has no reason in the helper (want /{reason}/)")
      elif first.startswith("RT_") and (not masks or any(first not in mask for mask in masks)):
        problems.append(f"baseline ({b}, {first}, {second}): {first} is not masked out of the trace's word")
      else:
        active.add((b, first, second))
  for word, members in words.items():
    if word.startswith("enum:"):
      seen = {}
      for name, v in members:
        if v in seen:
          problems.append(f"{word}: {name} = {seen[v]} ({v})")
        seen[v] = name
      continue
    taken = {b.bit_length() - 1: f"reserved:{why}" for b, why in RESERVED.get(word, {}).items()}
    for name, v in members:
      if name in FIELDS:
        got = range(v, v + FIELDS[name])
      elif name in FIELD_MASKS:
        got = [b for b in range(32) if v >> b & 1]
      elif v == 0 or v & (v - 1):
        problems.append(f"{word}: {name} = {v} not one bit")
        continue
      else:
        got = [v.bit_length() - 1]
      for b in got:
        if b in taken and (b, taken[b], name) not in active and (b, name, taken[b]) not in active:
          problems.append(f"{word}: bit {b} {taken[b]} and {name}")
        taken[b] = name
  return problems, words, active


def insert_after(text, anchor, line):
  m = re.search(anchor, text, re.M)
  if not m:
    raise LookupError(anchor)
  end = text.index("\n", m.end()) + 1
  return text[:end] + line + "\n" + text[end:]


def sheets_pair(helper):
  # hab's pair for the bit-25 controls, put in when the tree has none yet (atn-mods before hab merges).
  return helper if "TRACE_SHEETS" in helper else insert_after(
    helper, r"^\s*static constexpr uint32_t TRACE_SMOKE = .*$",
    "  static constexpr uint32_t TRACE_SHEETS = 1u << 25;\n"
    "  static_assert(TRACE_SHEETS == dlaa_bridge::RT_START_PAST);  // its bit, masked out of the trace's flags")


# The 13 controls (12.2's six, the re-check's three, J-N2; j: the unify review's U-4; k: R-2412's reserved request bits; l: a mask's word; m: the
# last guide pass'): name, edit (bridge, helper) -> (bridge, helper), expected reason.
CONTROLS = [
  ("a: a second RT_SCENE_* on the last one's value (the merge case, hab's 8 and w1_hcp's 16 moved onto 8)",
   lambda br, he: (insert_after(br, r"^constexpr uint32_t RT_SCENE_\w+ = (?:1u << )?\d+;(?![\s\S]*^constexpr uint32_t RT_SCENE_)",
                                "constexpr uint32_t RT_SCENE_MERGED_CONTROL = "
                                + str(max(v for _, v in check(br, he)[1]["rt_scene_flags"])) + ";"), he),
   r"rt_scene_flags: bit \d+ RT_SCENE_\w+ and RT_SCENE_MERGED_CONTROL"),
  ("b: RT_UNIT = 1024 (a capture-flag duplicate)",
   lambda br, he: (re.sub(r"^constexpr uint32_t RT_UNIT = \d+;", "constexpr uint32_t RT_UNIT = 1024;", br, count=1, flags=re.M), he),
   r"capture_flags: bit 10 \w+ and RT_UNIT"),
  ("c: a bridge rt_flags bit at 1u << 18 (TRACE_SMOKE's)",
   lambda br, he: (insert_after(br, r"^constexpr uint32_t RT_START_PAST = .*$", "constexpr uint32_t RT_SMOKE_CONTROL = 1u << 18;"), he),
   r"rt_flags: bit 18 .*TRACE_SMOKE"),
  ("d: an unplaced RT_NEW_THING before the first region",
   lambda br, he: (br.replace("\nstruct RtCapture", "\nconstexpr uint32_t RT_NEW_THING = 1;\nstruct RtCapture", 1), he),
   r"unplaced RT_NEW_THING"),
  ("e: RT_DI_OK_NEW = 64 (a reserved rt_di_ok value)",
   lambda br, he: (insert_after(br, r"^constexpr uint32_t RT_START_PAST = .*$", "constexpr uint32_t RT_DI_OK_NEW = 64;"), he),
   r"rt_di_ok: bit 6 reserved:guided paths and RT_DI_OK_NEW"),
  ("f: a helper TRACE_NEW with no word",
   lambda br, he: (br, insert_after(he, r"^\s*static constexpr uint32_t TRACE_SMOKE = .*$",
                                    "  static constexpr uint32_t TRACE_NEW = 1u << 19;")),
   r"helper bit TRACE_NEW has no word"),
  ("g: a second RT_SCENE_* at 4",
   lambda br, he: (insert_after(br, r"^constexpr uint32_t RT_SCENE_LIGHT_GRADIENT_NOISE = .*$",
                                "constexpr uint32_t RT_SCENE_CONTROL_4 = 4;"), he),
   r"rt_scene_flags: bit 2 RT_SCENE_LIGHT_GRADIENT_NOISE and RT_SCENE_CONTROL_4"),
  ("h: hab's pair with RT_START_PAST moved off bit 25 (to 24: rt_flags has no free bit)",
   lambda br, he: (re.sub(r"^constexpr uint32_t RT_START_PAST = .*$",
                          "constexpr uint32_t RT_START_PAST = 1u << 24;",
                          br, count=1, flags=re.M), sheets_pair(he)),
   r"baseline \(25, RT_START_PAST, TRACE_SHEETS\) broken"),
  ("i: hab's pair with a bridge rt_flags bit at 30",
   lambda br, he: (insert_after(br, r"^constexpr uint32_t RT_START_PAST = .*$", "constexpr uint32_t RT_CLAIM30 = 1u << 30;"),
                   sheets_pair(he)),
   r"rt_flags: bit 30 (\w+ and RT_CLAIM30|RT_CLAIM30 and \w+)"),
  ("j: hab's pair with RT_START_PAST taken out of the trace word's mask",
   lambda br, he: (br, sheets_pair(he).replace("dlaa_bridge::RT_START_PAST | ", "", 1)),
   r"baseline \(25, RT_START_PAST, TRACE_SHEETS\): RT_START_PAST is not masked out"),
  ("k: RT_DI_NEW = 8192 (a reserved request value)",
   lambda br, he: (insert_after(br, r"^constexpr uint32_t RT_START_PAST = .*$", "constexpr uint32_t RT_DI_NEW = 8192;"), he),
   r"rt_di_flags: bit 13 (reserved:fog volume and RT_DI_NEW|\w+ and RT_DI_NEW|RT_DI_NEW and \w+)"),
  ("l: RT_MASK_NEW at 1u << 22 (the second bit of the V address field)",
   lambda br, he: (insert_after(br, r"^constexpr uint32_t RT_MASK_REWRITTEN = .*$", "constexpr uint32_t RT_MASK_NEW = 1u << 22;"), he),
   r"mask_word: bit 22 RT_MASK_ADDRESS_V_SHIFT and RT_MASK_NEW"),
  ("m: RR_LAST_ROUGHNESS = 2 (the gray arm's)",
   lambda br, he: (re.sub(r"^constexpr uint32_t RR_LAST_ROUGHNESS = \d+;", "constexpr uint32_t RR_LAST_ROUGHNESS = 2;", br, count=1, flags=re.M), he),
   r"rr_last_guides: bit 1 RR_LAST_GRAY and RR_LAST_ROUGHNESS"),
]


def tree(root, ref, path):
  if ref is None:
    return open(f"{root}/{path}", encoding="utf-8").read()
  return subprocess.run(["git", "-C", root, "show", f"{ref}:{path}"], capture_output=True, check=True).stdout.decode("utf-8")


def main(root, refs):
  status = 0
  for ref in refs or [None]:
    label = ref or "worktree"
    bridge, helper = tree(root, ref, BRIDGE), tree(root, ref, HELPER)
    problems, words, active = check(bridge, helper)
    print(f"[{label}] words: " + ", ".join(f"{w} {len(m)}" for w, m in sorted(words.items())))
    for b, first, second, _, why in BASELINE:
      print(f"[{label}] baseline bit {b} {first} / {second}: {'in use: ' + why if (b, first, second) in active else 'not present'}")
    print(f"[{label}] {'PASS' if not problems else 'FAIL'}")
    for p in problems:
      print(f"  {p}")
    status = max(status, 1 if problems else 0)
    for name, edit, expect in CONTROLS:
      try:
        got = check(*edit(bridge, helper))[0]
      except LookupError as e:
        print(f"[{label}] control {name}: INVALID (anchor not found: {e})")
        status = 2
        continue
      new = [p for p in got if p not in problems]
      if any(re.search(expect, p) for p in new):
        print(f"[{label}] control {name}: fails as meant ({next(p for p in new if re.search(expect, p))})")
      else:
        print(f"[{label}] control {name}: INVALID (want /{expect}/, got {new or 'PASS'})")
        status = 2
  print({0: "PASS", 1: "FAIL", 2: "INVALID"}[status])
  return status


if __name__ == "__main__":
  sys.exit(main(sys.argv[1], sys.argv[2:]))
