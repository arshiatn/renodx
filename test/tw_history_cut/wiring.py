# R-2941: which add-ons keep a history of their own (twattila's AO filter, AO pass, Light Bounce, reflections) and whether
# each tells anti_aliasing.hpp to look for camera cuts under every method: `camera_cut` set in the present callback before
# the Update that takes it, the unit of the jump limit before that, and the callback that tells the cut registered on the
# sun draws before those that read it. A game that starts to use one of these passes is counted by itself.
# python -I -B wiring.py <repository root> [--faults]: a line per game, exit 1 on a missing point; --faults: each planted
# fault must be found (in memory, no file changed).
import re
import sys
from pathlib import Path

HISTORIES = ("ao_filter::Install(", "ao_pass::Install(", "light_bounce::Install(")
READERS_ON_SUN_DRAWS = ("ao_filter::Install(", "light_bounce::Install(")
PRESENT = re.compile(r"\nvoid OnPresent\(reshade::api::command_queue\*[^,]*, reshade::api::swapchain\* swapchain,")
UPDATE = re.compile(r"(?:anti_aliasing|taa_dlss)::Update\(swapchain, aa_settings")
SET = re.compile(r"^  aa_settings\.camera_cut = (?!false)", re.M)
UNIT = re.compile(r"^  twattila::dlaa_bridge::bridge\.metres_per_unit = 1\.f / ", re.M)


def games(root):
    found = {}
    for path in sorted((root / "src/games").glob("*/addon.cpp")):
        text = path.read_text(encoding="utf-8")
        # Its own cut test (Shogun 2, Rome Remastered, ...): no Update of ours with aa_settings.
        if UPDATE.search(text) and any(name in text for name in HISTORIES):
            found[path.parent.name] = text
    return found


def missing(text):
    start = PRESENT.search(text).start() + 1
    body = text[start:text.index("\n}\n", start)]
    update = UPDATE.search(body)
    if update is None:
        return ["no Update in OnPresent"]
    before = body[:update.start()]
    faults = []
    if not SET.search(before):
        faults.append("camera_cut is not set before Update")
    if not UNIT.search(before):
        faults.append("metres_per_unit is not set before Update")
    teller = text.find("anti_aliasing::Install(")
    for name in READERS_ON_SUN_DRAWS:
        # Warhammer III's own twin (taa_dlss.hpp) tells it at its camera's upload, not on a sun draw.
        if teller >= 0 and 0 <= text.find(name) < teller:
            faults.append(name[:-1] + " stands before anti_aliasing::Install")
    return faults


def main():
    root = Path(sys.argv[1])
    found = games(root)
    bad = 0
    for game, text in found.items():
        faults = missing(text)
        bad += bool(faults)
        print(f"{'FAIL' if faults else 'PASS'} {game}: {'; '.join(faults) or 'every point'}")
    if len(found) < 8:
        print(f"FAIL: {len(found)} games found, 8 were there on 2026-12-24")
        bad += 1
    if "--faults" in sys.argv[2:]:
        for game, text in found.items():
            line = SET.search(text)
            if line is None:
                continue
            end = text.index(";", line.start()) + 1
            setting = text[line.start():end]
            update = UPDATE.search(text, end)
            after = text.index("\n", update.start()) + 1
            planted = {
                "the line gone": text[:line.start()] + text[end:],
                "the line false": text[:line.start()] + "  aa_settings.camera_cut = false;" + text[end:],
                "set after Update": text[:line.start()] + text[end:after] + setting + "\n" + text[after:],
                "the unit gone": UNIT.sub("  const float unused = 1.f / ", text),
            }
            reader = next(name for name in READERS_ON_SUN_DRAWS if name in text)
            if "anti_aliasing::Install(" in text:
                planted[reader[:-1] + " first"] = (text.replace(reader, "@", 1).replace("anti_aliasing::Install(", reader, 1)
                                                   .replace("@", "anti_aliasing::Install(", 1))
            for name, changed in planted.items():
                caught = bool(missing(changed))
                bad += not caught
                print(f"{'PASS' if caught else 'FAIL'} planted in {game}: {name}: {'found' if caught else 'NOT found'}")
    print("ALL PASS" if bad == 0 else f"FAILED ({bad})")
    return bad != 0


sys.exit(main())
