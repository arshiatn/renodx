# Copyright (C) 2026 ArshiaTN
# SPDX-License-Identifier: MIT
"""Rows of the HDR page and one present-time switch, read from the add-ons' source (Troy, Pharaoh; Warhammer, II and III: the rows
"Peak" and "graphics" alone; the games of PEAK_ONLY: "Peak" alone; Shogun 2 and Ryse: "own reflections" too):
  Reset       every row of the picture's sections stands in ApplyResetPreset or the Reset button at its own default (it "resets active
              image controls")
  graphics    the rows for the size particles are drawn at stand in the button alone: SDR and preset Off run ApplyResetPreset
  Peak        its slider goes down to 100 nits: a display's own peak below the minimum is saved, then clamped at the next start
  camera cut  OnPresent hands camera_cut to the histories (with Anti-Aliasing Off, SMAA or CMAA2 nothing else does)
  own reflections  a saved Own ReSTIR is cleared before the settings are read, in Shogun 2 after the [Shogun 2 DLSS] copy
  occlusion   Path-Traced Reflection Occlusion has no row in the 64-bit game
  Attila's pages   Steady Shadow Maps and Soldiers Out of View are made for the 64-bit game before the page takes its rows; Vignette is not
              shown there; each engine switch's tooltip gets the game's own state (attila64_plugin/tweaks.h), 20 On, 5 Off, 3 without one
  CONTROL     each one planted in a copy of the text: must be found

  python -I addon_rows.py"""
import re
import sys
from pathlib import Path

GAMES = Path(__file__).resolve().parents[2] / "src/games"
ADDONS = ("twtroy", "twpharaohdynasties")
PEAK_ADDONS = ("twwarhammer", "twwarhammer2", "twwarhammer3")
PEAK_ONLY = ("twattila", "twshogun2completeedition", "ruse", "rysesonofrome", "talesofarise", "expeditionsrome")
OWN_REFLECTIONS = {"twshogun2completeedition": '"SettingsRevision", 1);', "rysesonofrome": None}  # with the end of its copy of older settings
CLEAR = "  twattila::graphics_page::ClearSavedOwnReflections();\n"
SECTIONS = ("Psycho", "User Grading", "Extra", "VFX")  # General holds the display's own values, Output the screen's
PARTICLE_SIZE = ("VfxHalfResolution", "VfxFullResolutionEdges", "VfxParticleSmoothing", "VfxParticleSmear")


def number(text):
    text = text.strip()
    return float(text.rstrip("f")) if re.fullmatch(r"-?[\d.]+f?", text) else text


def least_faults(source):
    least = re.search(r'\.key = "peak_white_nits",.*?\n\s*\.min = ([\d.]+)f', re.sub(r"(?m)^\s*//.*$", "", source), flags=re.S)
    return [] if least and float(least[1]) == 100.0 else ["Peak's minimum is not 100"]


def water_guide_faults(source):
    """Water Ray Reconstruction Guide left the 64-bit Attila: no row, no revision of its own, nothing but NVIDIA's guide is sent."""
    code = re.sub(r"(?m)^\s*//.*$\n", "", source)
    found = [f"{word} is in addon.cpp" for word in ("WaterRayReconstructionGuide", "WaterGuideRevision") if word in code]
    if re.findall(r"\baa_settings\.water_guide = (.*?);", code, flags=re.S) != ["twattila::anti_aliasing::WATER_GUIDE_NVIDIA"]:
        found.append("the water's guide is not NVIDIA's alone")
    return found


def reflection_occlusion_faults(source):
    """Path-Traced Reflection Occlusion left the 64-bit Attila: its one row stands inside #if !defined(RENODX_TW_TRACED_GI_FORM)."""
    row = source.find('.key = "PathTracedReflectionOcclusion"')
    # The last preprocessor line in front of the row is that #if: no #else, no #endif between them.
    fenced = (source.count('.key = "PathTracedReflectionOcclusion"') == 1
              and source.startswith("\n#if !defined(RENODX_TW_TRACED_GI_FORM)\n", source.rfind("\n#", 0, row)))
    return [] if fenced else ["Path-Traced Reflection Occlusion is not one row outside the 64-bit game"]


def page_rows_faults(source):
    code = re.sub(r"(?m)^\s*//.*$\n", "", source)
    found = []
    apply = code.index("graphics_page::Apply(&settings")
    for key in ("GraphicsSteadyShadowMaps", "RayTracingSoldiersOutOfView"):
        row = code.find(f'.key = "{key}"')
        block = code.rfind("\n  if constexpr (ATTILA64) {\n", 0, row)
        if not 0 <= block < row < code.index("\n  }\n", block):
            found.append(f"{key} is not made for the 64-bit game alone")
        if row > apply:
            found.append(f"{key} is made behind the page: it stands on Graphics 2, and without the plug-in's part")
    vignette = code[code.index('.key = "vignette"'):]
    if ".is_visible = [] { return !ATTILA64; }," not in vignette[:vignette.index("\n    },\n")]:
        found.append("Vignette is shown in the 64-bit game")
    return found


def switch_faults(source, tweaks):
    """The engine switches by the state that addon.cpp's loop writes: of the value's default, none where the game sets it itself or has none."""
    tests = (GAMES / "twattila/engine_tests.hpp").read_text(encoding="utf-8")
    names = re.findall(r'Switch\(\w+, "\w+",.*?"(\w+)"\),', tests[tests.index("Attila() {"):], flags=re.S)
    entries = {name: body for name, body in re.findall(r'\{\.name = "(\w+)"(.*?)\}', tweaks, flags=re.S)}
    states = {"On": 0, "Off": 0, "none": 0}
    for name in names:
        body = entries.get(name, "")
        known = re.search(r"\.object = 0x", body) and ".game_writes = true" not in body
        states[("On" if ".default_bits = 0x1" in body else "Off") if known else "none"] += 1
    found = [] if states == {"On": 20, "Off": 5, "none": 3} else [f"the switches' states are {states}"]
    for part in ("entry.game_writes || entry.object == 0) continue;", 'entry.default_bits != 0 ? " Game: On." : " Game: Off."'):
        if source.count(part) != 1:
            found.append(f"addon.cpp does not say {part}")
    start = source.find("engine_tests = twattila::engine_tests::Attila();\n  if constexpr (ATTILA64) {\n")
    if not 0 <= start < source.find("entry.default_bits != 0 ?") < source.index("\n  }\n", start) < source.index("engine_tests::Append(&settings"):
        found.append("the states are not written for the 64-bit game alone and before the rows are made")
    return found


def peak_faults(source):
    """Warhammer's and II's smoothing is of the game's own half-size particles, a row of the picture: only their size counts here."""
    code = re.sub(r"(?m)^\s*//.*$", "", source)
    start = code.index("void ApplyResetPreset()")
    found = least_faults(source)
    if '"VfxHalfResolution"' in code[start:code.index("\n}\n", start)]:
        found.append("VfxHalfResolution is in ApplyResetPreset, so preset Off changes it")
    return found


def own_reflections_faults(source, copy_end):
    code = re.sub(r"(?m)^\s*//.*$", "", source)
    start = code.index("void ConfigureAddon() {")
    configure = code[start:code.index("\n}\n", start)]
    found = []
    if configure.count(CLEAR) != 1:
        found.append("a saved Own ReSTIR is not cleared once in ConfigureAddon")
    elif copy_end is not None and configure.index(copy_end) > configure.index(CLEAR):
        found.append("a saved Own ReSTIR is cleared before the older settings are copied")
    if code.index("\n  ConfigureAddon();") > code.index("settings::Use(DLL_PROCESS_ATTACH"):
        found.append("the settings are read before ConfigureAddon")
    return found


def faults(source):
    code = re.sub(r"(?m)^\s*//.*$", "", source)
    start = code.index("void ApplyResetPreset()")
    button = code.index('.label = "Reset",\n        .section = "Presets"')
    look, more = ({key: number(value) for key, value in re.findall(r'\{"(\w+)", ([^}]+)\}', text)}
                  for text in (code[start:code.index("\n}\n", start)], code[button:code.index("\n    },\n", button)]))
    reset = look | more
    found = [f"{key} is in ApplyResetPreset, so preset Off changes it" for key in PARTICLE_SIZE if key in look]
    rows = 0
    for key, body in re.findall(r'\.key = "(\w+)",(.*?)\n\s*\}', code, flags=re.S):
        section = re.search(r'\.section = "([^"]+)"', body)
        default = re.search(r"\.default_value = ([^,\n]+)", body)
        if key == "peak_white_nits" and number(re.search(r"\.min = ([^,\n]+)", body)[1]) != 100.0:
            found.append("Peak's minimum is not 100")
        if section is None or default is None or not section[1].startswith(SECTIONS):
            continue
        rows += 1
        if key not in reset:
            found.append(f"{key} is not in Reset")
        elif reset[key] != number(default[1]):
            found.append(f"{key}: Reset {reset[key]}, default {default[1]}")
    if rows < 25:
        found.append(f"only {rows} rows read")
    if "aa_settings.camera_cut = true;" not in code:
        found.append("no camera_cut")
    return rows, found


def main():
    failed = 0
    for addon in ADDONS:
        source = (GAMES / addon / "addon.cpp").read_text(encoding="utf-8")
        rows, found = faults(source)
        failed += len(found)
        print(f"{'FAIL' if found else 'PASS'} {addon}: {rows} picture rows, {'; '.join(found) or 'all in Reset at their default, Peak from 100, camera cuts told'}")
        for old, new in (('{"video_dithering", 1.f},', ""), ('{"video_dithering", 1.f},', '{"video_dithering", 1.f}, {"VfxHalfResolution", 0.f},'),
                         ('{"VfxFullResolutionEdges", 1.f}', '{"VfxFullResolutionEdges", 0.f}'), ('{"VfxParticleSmoothing", 0.f}', ""),
                         ("aa_settings.camera_cut = true;", ""), (".min = 100.f,", ".min = 400.f,")):
            planted = source.replace(old, new, 1)
            caught = planted != source and len(faults(planted)[1]) > len(found)
            failed += not caught
            print(f"{'PASS' if caught else 'FAIL'} {addon} CONTROL {old} -> {new or 'nothing'}: {'caught' if caught else 'not caught'}")
    source = (GAMES / "twattila/addon.cpp").read_text(encoding="utf-8")
    found = water_guide_faults(source)
    failed += len(found)
    print(f"{'FAIL' if found else 'PASS'} twattila: {'; '.join(found) or 'the water guide has no row: always NVIDIA'}")
    row = '    MoveSavedPlaces("WaterRayReconstructionGuide", "WaterGuideRevision", {0.f, 1.f, 0.f, 2.f});\n    new Setting{.key = "WaterRayReconstructionGuide"};\n'
    send = "aa_settings.water_guide = twattila::anti_aliasing::WATER_GUIDE_NVIDIA;"
    for name, planted in (("the row back", source.replace("void ConfigureAddon() {\n", "void ConfigureAddon() {\n" + row, 1)),
                          ("the row's place sent", source.replace(send, "aa_settings.water_guide = static_cast<uint32_t>(water_guide_row);", 1))):
        caught = planted != source and len(water_guide_faults(planted)) > len(found)
        failed += not caught
        print(f"{'PASS' if caught else 'FAIL'} twattila CONTROL {name}: {'caught' if caught else 'not caught'}")
    occlusion = reflection_occlusion_faults(source)
    failed += len(occlusion)
    print(f"{'FAIL' if occlusion else 'PASS'} twattila: {'; '.join(occlusion) or 'Path-Traced Reflection Occlusion has no row in the 64-bit game'}")
    fence = "\n#if !defined(RENODX_TW_TRACED_GI_FORM)\n"
    start = source.rfind(fence, 0, source.index('.key = "PathTracedReflectionOcclusion"'))
    caught = len(reflection_occlusion_faults(source[:start] + source[start:].replace(fence, "\n#if 1\n", 1))) > len(occlusion)
    failed += not caught
    print(f"{'PASS' if caught else 'FAIL'} twattila CONTROL Path-Traced Reflection Occlusion in every game: {'caught' if caught else 'not caught'}")
    pages = page_rows_faults(source)
    failed += len(pages)
    print(f"{'FAIL' if pages else 'PASS'} twattila: {'; '.join(pages) or 'the shadow rows are made before the page, Vignette is not shown'}")
    behind = "\n  if constexpr (ATTILA64) {\n    settings.push_back(new Setting{.key = \"%s\"});\n  }\n"
    after_page = source.index("\n  if constexpr (ATTILA64) {\n", source.index("graphics_page::Apply(&settings"))
    for name, planted in (("Steady Shadow Maps behind the page", (source[:after_page] + behind % "GraphicsSteadyShadowMaps" + source[after_page:]).replace('.key = "GraphicsSteadyShadowMaps"', '.key = "Gone"', 1)),
                          ("Soldiers Out of View behind the page", (source[:after_page] + behind % "RayTracingSoldiersOutOfView" + source[after_page:]).replace('.key = "RayTracingSoldiersOutOfView"', '.key = "Gone"', 1)),
                          ("Vignette shown", source.replace(".is_visible = [] { return !ATTILA64; },", "", 1))):
        caught = planted != source and len(page_rows_faults(planted)) == len(pages) + 1
        failed += not caught
        print(f"{'PASS' if caught else 'FAIL'} twattila CONTROL {name}: {'caught' if caught else 'not caught'}")
    tweaks = (GAMES / "twattila/attila64_plugin/tweaks.h").read_text(encoding="utf-8")
    switches = switch_faults(source, tweaks)
    failed += len(switches)
    print(f"{'FAIL' if switches else 'PASS'} twattila: {'; '.join(switches) or 'the switches say the state of the game: 20 On, 5 Off, 3 without'}")
    turned = re.sub(r'(\{\.name = "tree_lodding_method".*?\.default_bits = 0x)1', r"\g<1>0", tweaks, count=1, flags=re.S)
    caught = turned != tweaks and len(switch_faults(source, turned)) == len(switches) + 1
    failed += not caught
    print(f"{'PASS' if caught else 'FAIL'} twattila CONTROL one default turned: {'caught' if caught else 'not caught'}")
    early = source.replace("  engine_tests = twattila::engine_tests::Attila();\n",
                           "  engine_tests::Append(&settings, &engine_tests, [] {});\n  engine_tests = twattila::engine_tests::Attila();\n", 1)
    caught = early != source and len(switch_faults(early, tweaks)) == len(switches) + 1
    failed += not caught
    print(f"{'PASS' if caught else 'FAIL'} twattila CONTROL the rows made before the states: {'caught' if caught else 'not caught'}")
    for addon in PEAK_ADDONS:
        source = (GAMES / addon / "addon.cpp").read_text(encoding="utf-8")
        found = peak_faults(source)
        failed += len(found)
        print(f"{'FAIL' if found else 'PASS'} {addon}: {'; '.join(found) or 'Peak from 100, the particles size left alone by preset Off'}")
        for old, new in ((".min = 100.f,", ".min = 400.f,"), ("void ApplyResetPreset() {\n", 'void ApplyResetPreset() {\n  {"VfxHalfResolution", 0.f}\n')):
            planted = source.replace(old, new, 1)
            caught = planted != source and len(peak_faults(planted)) > len(found)
            failed += not caught
            print(f"{'PASS' if caught else 'FAIL'} {addon} CONTROL {old.strip()} -> {' '.join(new.split())}: {'caught' if caught else 'not caught'}")
    for addon in PEAK_ONLY:
        source = (GAMES / addon / "addon.cpp").read_text(encoding="utf-8")
        found = least_faults(source)
        caught = source.count(".min = 100.f,") == 1 and len(least_faults(source.replace(".min = 100.f,", ".min = 400.f,"))) > len(found)
        failed += len(found) + (not caught)
        print(f"{'FAIL' if found else 'PASS'} {addon}: {'; '.join(found) or 'Peak from 100'}")
        print(f"{'PASS' if caught else 'FAIL'} {addon} CONTROL .min = 100.f, -> .min = 400.f,: {'caught' if caught else 'not caught'}")
    for addon, copy_end in OWN_REFLECTIONS.items():
        source = (GAMES / addon / "addon.cpp").read_text(encoding="utf-8")
        found = own_reflections_faults(source, copy_end)
        failed += len(found)
        print(f"{'FAIL' if found else 'PASS'} {addon}: {'; '.join(found) or 'a saved Own ReSTIR is cleared before the settings are read'}")
        plants = {"the call left out": source.replace(CLEAR, ""),
                  "the settings read first": source.replace("\n  ConfigureAddon();", "\n  settings::Use(DLL_PROCESS_ATTACH);\n  ConfigureAddon();", 1)}
        if copy_end is not None:
            plants["the call before the copy"] = source.replace(CLEAR, "").replace("void ConfigureAddon() {\n", "void ConfigureAddon() {\n" + CLEAR)
        for name, planted in plants.items():
            caught = planted != source and len(own_reflections_faults(planted, copy_end)) > len(found)
            failed += not caught
            print(f"{'PASS' if caught else 'FAIL'} {addon} CONTROL {name}: {'caught' if caught else 'not caught'}")
    print("ADDON ROWS: " + (f"{failed} FAILED" if failed else "ALL PASSED"))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
