"""The list of shaders that make a surface (R-2354 step V, gate V6a), held against the shader map.

  python -I check_list.py --list <list607.tsv | surface_targets.hpp> --map <shader_map/twattila> --tdd <census_twattila_tdd.jsonl>
                          [--owners <owners.tsv>]

The list decides which of the game's pixel shaders write their own view depth, word and normal. It was made from the packs'
census; here it is made again from the shader map's own reading of the listings (facts.jsonl.gz, map.tsv) by the design's two
rules (d_v16_eye_1220.md 5.3), the TDD mod's own shaders from its census (the map does not hold them: said in the output):
  FORM   a pixel shader with four colour targets or more, but not a full-screen ground pass (an entry named *_to_gbuffer*);
  TABLE  rigidterrain's ps_depth, every ps30_geom, every *zprefill*: the depth passes in front of the colours.
Bars (written before the first run; none moves after it):
  L1  the list = the rules' answer, hash by hash.
  L2  every pixel shader the map calls gbuffer, gbuffer [MSAA] or depth_pass is in the list or among KNOWN_OUTSIDE below, each
      with its reason; so is every one of the TDD mod's own (no pass in its census) with three colour targets or more, a depth of
      its own or an entry named *gbuffer* / *prefill*, but the projected decals; no KNOWN_OUTSIDE entry is in the list, or missing from the map.
  L3  every listed shader the map holds has a pass that can own a surface (OWNER_PASSES).
  L4  every draw of the recorded frames that writes the scene's depth, or draws where it is EQUAL, has its pixel shader in the list or among NOT_LISTED_OWNERS (only with --owners).
Controls: each listed shader taken out once, each KNOWN_OUTSIDE shader put in once, each G-buffer row taken out of the map once:
every one must fail. One that passes = the gate is blind there, exit 1.
Exit 0: every bar holds and every control failed.
"""
import argparse
import csv
import gzip
import json
import re
import sys
from pathlib import Path

GROUND = "full-screen ground pass: puts out z 1, makes no surface (its ground is drawn by the depth pass before it)"
SHADOW = "drawn into a shadow map or never (5.3)"
MATERIAL = "the ground materials' own three targets with their own depth, no owner (5.3)"
CLEARS = "a clear: no geometry"
KNOWN_OUTSIDE = {
    "4EF8E3EA": GROUND, "03D1BE47": GROUND, "C219B2B6": GROUND, "F300474D": GROUND, "9F311B72": GROUND, "0E413749": GROUND,
    "3C8F0186": GROUND, "DB48F972": GROUND, "7A90748A": GROUND, "C4631712": GROUND,
    "1EDAF091": SHADOW, "5188CAD1": SHADOW, "B451DAAF": SHADOW, "EFA94E5D": SHADOW, "F17A819F": SHADOW,
    "17F0F5DC": MATERIAL, "315E9639": MATERIAL, "FC1FFD63": MATERIAL, "1235D351": MATERIAL,
    # The TDD mod's own: 17F0F5DC's and 1235D351's with its code, its two blends; its ground from the depth map with three targets; a billboard's shadow.
    "41741DC5": MATERIAL, "0C3433AB": MATERIAL, "932C7489": MATERIAL, "9AE10D4F": MATERIAL,
    "78D5A2EC": GROUND, "A008DDD0": SHADOW,
    "4617BD0E": CLEARS, "6A321C7E": CLEARS,
    "2282B6A1": "texturedebug: the tools' view of a depth texture",
}
OWNER_PASSES = {"gbuffer", "gbuffer [MSAA]", "depth_pass", "water", "sky", "flat"}
MAP_OWNER_PASSES = {"gbuffer", "gbuffer [MSAA]", "depth_pass"}
# They own a surface after the first sun light and fall back to the depth buffer (5.3; DF98CBDF: design_recheck_7 2.4 V2).
NO_SHADER = "00000000"
NOT_LISTED_OWNERS = {"A5BA3E04": "the sky dome", "DF98CBDF": "the ropes' blend draw"}


def read_list(path):
    text = path.read_text(encoding="utf-8")
    if path.suffix == ".tsv":
        rows = [line.split("\t")[0] for line in text.splitlines() if line]
    else:
        block = re.search(r"std::array<uint32_t,\s*(\d+)>[^{;]*\{([^}]*)\}", text)
        if block is None:
            sys.exit(f"{path}: no std::array<uint32_t, N> with the list")
        rows = [f"{int(value, 16):08X}" for value in re.findall(r"0x[0-9A-Fa-f]+", block.group(2))]
        if len(rows) != int(block.group(1)):
            sys.exit(f"{path}: {len(rows)} hashes in an array of {block.group(1)}")
    if len(set(rows)) != len(rows):
        sys.exit(f"{path}: a hash stands twice")
    return rows


def rule(targets, names):
    """The two rules on one pixel shader: its colour targets, its "file:entry" names."""
    if targets >= 4:
        return not any("_to_gbuffer" in name for name in names)
    return any(name == "rigidterrain:ps_depth" or name.endswith(":ps30_geom") or "zprefill" in name for name in names)


def problems(listed, wanted, passes, owners):
    """Every broken bar as text; empty: the list holds."""
    found = [f"L1 {h} is missing from the list" for h in sorted(wanted - listed)]
    found += [f"L1 {h} is in the list, no rule asks for it" for h in sorted(listed - wanted)]
    for h, of_pass in passes.items():
        if of_pass in MAP_OWNER_PASSES and h not in listed and h not in KNOWN_OUTSIDE:
            found.append(f"L2 {h} ({of_pass}) is not in the list and has no reason here")
        if h in listed and of_pass not in OWNER_PASSES:
            found.append(f"L3 {h} is in the list, the map calls it {of_pass}")
    found += [f"L2 {h} is in the list ({why})" for h, why in KNOWN_OUTSIDE.items() if h in listed]
    found += [f"L4 {h} owned a surface in {frames} frames, not in the list" for h, frames in owners.items()
              if h not in listed and h not in NOT_LISTED_OWNERS]
    return found


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--list", type=Path, required=True)
    parser.add_argument("--map", type=Path, required=True)
    parser.add_argument("--tdd", type=Path, required=True)
    parser.add_argument("--owners", type=Path)
    arguments = parser.parse_args()
    listed = set(read_list(arguments.list))

    with (arguments.map / "map.tsv").open(encoding="utf-8", newline="") as file:
        # " [dev]" (12-26): the makers' own tool by its name; the pass before it is the same, and the bars hold for it too.
        passes = {row["hash"]: row["pass"].removesuffix(" [dev]") for row in csv.DictReader(file, delimiter="\t", quoting=csv.QUOTE_NONE) if row["target"].startswith("ps")}
    wanted, in_map = set(), set()
    with gzip.open(arguments.map / "facts.jsonl.gz", "rt", encoding="utf-8") as file:
        for line in file:
            row = json.loads(line)
            if row["stage"] != "ps" or row.get("origin") == "dxgi.dll":
                continue
            in_map.add(row["hash"])
            if rule(sum(o[0].upper() == "SV_TARGET" for o in row["outputs"]), [f"{n[0]}:{n[1]}" for n in row["names"]]):
                wanted.add(row["hash"])
    tdd, own_depth = {}, set()
    with arguments.tdd.open(encoding="utf-8") as file:
        for line in file:
            row = json.loads(line)
            if row["stage"] == "ps" and row.get("origin") != "dxgi.dll" and row["hash"] not in in_map:
                targets, names = tdd.setdefault(row["hash"], (set(), set()))
                targets |= {o["index"] for o in row["outputs"] if o["name"].upper() == "SV_TARGET"}
                names |= {f"{Path(n.get('source') or '').stem}:{n.get('entry')}" for n in row["names"]}
                if any(o["name"].upper() == "SV_DEPTH" for o in row["outputs"]):
                    own_depth.add(row["hash"])
    tdd_wanted = {h for h, (targets, names) in tdd.items() if rule(len(targets), names)}
    wanted |= tdd_wanted
    for h, (targets, names) in tdd.items():
        if h in own_depth or any("gbuffer" in name or "prefill" in name for name in names) or (len(targets) >= 3 and not any(name.startswith("rigidprojecteddecal:") for name in names)):
            passes.setdefault(h, "gbuffer")
    owners = {}
    if arguments.owners:
        for line in arguments.owners.read_text(encoding="utf-8").splitlines():
            row = line.split("\t")
            depth = row[6]  # "z<comparison>[w: writes]", z0: no depth test
            if row[4] != NO_SHADER and (depth == "z3" or (depth.endswith("w") and depth != "z0w")):
                owners[row[4]] = max(owners.get(row[4], 0), int(row[1]))

    missing_reasons = [h for h in KNOWN_OUTSIDE if h not in passes and h not in tdd]
    print(f"list {len(listed)}; the rules on the map {len(wanted - tdd_wanted)} (of its {len(in_map)} pixel shaders), "
          f"on the TDD mod's own (its census, not in the map) {len(tdd_wanted)} of {len(tdd)}; owners in the frames {len(owners)}")
    found = problems(listed, wanted, passes, owners) + [f"L2 {h} has a reason here, but no pack holds it" for h in missing_reasons]
    if arguments.owners and not owners:
        found.append(f"L4 {arguments.owners} holds no draw that owns a surface: nothing was looked at")
    for text in found[:40]:
        print("  FAIL", text)

    blind = [f"{h} taken out of the list" for h in sorted(listed) if not problems(listed - {h}, wanted, passes, owners)]
    blind += [f"{h} put into the list" for h in KNOWN_OUTSIDE if not problems(listed | {h}, wanted, passes, owners)]
    gbuffer = [h for h, of_pass in passes.items() if of_pass in MAP_OWNER_PASSES and h in listed]
    blind += [f"{h}'s row taken out of the map" for h in gbuffer if not problems(listed, wanted - {h}, {k: v for k, v in passes.items() if k != h}, owners)]
    seen = [h for h in owners if h in listed]
    blind += [f"{h} (seen in the frames) taken out of both" for h in seen if not problems(listed - {h}, wanted - {h}, {}, owners)]
    print(f"controls: {len(listed)} taken out, {len(KNOWN_OUTSIDE)} put in, {len(gbuffer)} map rows gone, {len(seen)} the frames alone must see; "
          f"{len(blind)} not noticed")
    for text in blind[:20]:
        print("  BLIND", text)
    passed = not found and not blind
    print("TW SURFACE LIST:", "PASS" if passed else "FAILED")
    return 0 if passed else 1


if __name__ == "__main__":
    sys.exit(main())
