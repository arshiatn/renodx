#!/usr/bin/env python3
# Copyright (C) 2026 ArshiaTN
# SPDX-License-Identifier: MIT
"""R-3067: preset "Off" shows the game's own picture (ATN 12-24) and leaves the Graphics pages' rows alone. In every
game's addon.cpp (its text: no build): what Off runs (the add-on's own function to settings::Use, else
output_encoding::Configure's SDR look with preset_off_rows) writes every row of the HDR & Effects page that is not in KEPT,
writes no other row of the add-on, and the rows in GAME_VALUES get the game's own value. The planted faults must be caught.
tw_output_encoding runs the shared half and reads every add-on for a missing look and the shared pages' rows.

python -I test/tw_preset_off/check.py [repository]    exit code 0: all pass, every fault caught
"""
import pathlib
import re
import sys

GAMES = ("twattila", "twrome2", "twthronesofbritannia", "twwarhammer", "twwarhammer2", "twwarhammer3", "twtroy",
         "twpharaohdynasties", "twromeremastered", "twshogun2completeedition", "rysesonofrome", "talesofarise",
         "expeditionsrome", "ruse", "divinityoriginalsinenhanced", "divinity2originalsindefinitive")

# The sections of the HDR & Effects page (settings_pages.hpp AssignPages: what no Graphics page claims).
HDR_SECTIONS = re.compile(r'"(General|Psycho ?V\d+|User Grading|Extra( \(Experimental\))?|VFX|Vanilla|Tweaked ACES'
                          r"|Highlight Colours \(.+\)|(UE )?Extended|Bright Colors|Game's Graphics)\"")

# Rows of that page Off leaves: the display's; no effect with the look's other values (video_dithering without video AutoHDR);
# graphics rows by kind (the size particles are drawn at: tw_saved_rows' addon_rows.py); on a Graphics page although their
# section is not.
PARTICLE_SIZE = {"VfxHalfResolution", "VfxFullResolutionEdges", "VfxParticleSmoothing", "VfxParticleSmear"}
GRAPHICS_ROWS = PARTICLE_SIZE | {"ssr_hierarchical", "GameScreenSpaceReflections"}
KEPT = GRAPHICS_ROWS | {"peak_white_nits", "diffuse_white_nits", "graphics_white_nits", "video_dithering"}

GAME_VALUES = {
    "tonemapper": 0, "rendering_mode": 0, "tonemap_type": 0, "gamma_correction": 1, "video_autohdr": 0,
    "video_highlights": 0, "video_bt709": 0, "bloom": 1, "vignette": 1, "lensflare": 1, "lens_flare": 1,
    "fog_strength": 1, "sky_deband": 0, "sky_smooth": 0, "auto_exposure_highlight_protection": 0,
    "auto_exposure_meter_fix": 0,
    "skin_curve": 0, "volumetric_light_smoothing": 0, "shadow_edge_color": 1}

NAMED_VALUES = {"RENDERING_MODE_SDR": "0.f"}  # Divinity 1's shared.h

# (game, the text a fault replaces, its replacement)
FAULTS = (
    ("twattila", r"\.first_start_without_hdr = &ApplySdrPreset", ".first_start_without_hdr = nullptr"),
    ("rysesonofrome", r'\{"skin_curve", 0\.f\}', ""),
    ("twwarhammer3", r'(\{"VfxParticleFog", 1\.f\})', r'\1, {"ssr_quality", 1.f}'),
    ("twattila", r'(\{"sky_deband", 0\.f\})', r'\1, {"VfxHalfResolution", 0.f}'),
    ("twattila", r'(\{"sky_deband", 0\.f\})', r'\1, {"VfxParticleSmoothing", 0.f}'),
    ("twwarhammer3", r'(\{"VfxParticleFog", 1\.f\})', r'\1, {"ssr_hierarchical", 0.f}'),
    ("twtroy", r'\{"auto_exposure_meter_fix", 0\.f\}', ""),
    ("talesofarise", r'\{"shadow_edge_color", 1\.f\}', '{"shadow_edge_color", 5.f}'),
)


def block(text, start):
    """From the opening brace at `start` to its partner."""
    depth = 0
    for i in range(start, len(text)):
        depth += {"{": 1, "}": -1}.get(text[i], 0)
        if depth == 0:
            return text[start:i + 1]
    raise ValueError("unbalanced braces")


def written(text, body, arguments):
    """The rows `body` writes (key -> value), its Apply functions and named lists followed, the last write kept."""
    values = {}
    for item in re.finditer(r'\b(Apply\w+)\(([^()]*)\)|UpdateSettings\((\w+)\)|\{"(\w+)",\s*([^{},]+),?\s*\}', body):
        name, given, table, key, value = item.groups()
        if key:
            values[key] = arguments.get(value, value)
        elif name and (function := re.search(rf"\bvoid {name}\(([^)]*)\)\s*\{{", text)):
            named = {}
            passed = [argument.strip() for argument in given.split(",") if argument.strip()]
            for i, parameter in enumerate(filter(None, (part.strip() for part in function[1].split(",")))):
                declared, _, default = parameter.partition("=")
                named[declared.split()[-1]] = arguments.get(passed[i], passed[i]) if i < len(passed) else default.strip()
            values |= written(text, block(text, function.end() - 1), named)
        elif table and (listed := re.search(rf"\b{table}\b[^;{{]*\{{", text)):
            values |= written(text, block(text, listed.end() - 1), arguments)
    return values


def off_look(text):
    """What Off runs, as text; empty: nothing."""
    use = re.search(r"settings::Use\(DLL_PROCESS_ATTACH, &settings, (nullptr|&(\w+)|\[\] \{)", text)
    if use is None:
        return ""
    if use[2]:
        return use[2] + "()"
    if use[1] != "nullptr":
        return block(text, use.end() - 1)
    configure = re.search(r"output_encoding::Configure\(\{", text)
    if configure is None:
        return ""
    config = block(text, configure.end() - 1)
    look = re.search(r"\.first_start_without_hdr = (?:&(\w+)|\[\]\(\) \{)", config)
    if look is None:
        return ""
    rows = re.search(r"\.preset_off_rows = \{", config)
    return (look[1] + "()" if look[1] else block(config, look.end() - 1)) + (block(config, rows.end() - 1) if rows else "")


def problems(text):
    look = off_look(text)
    if not look:
        return ["Off changes nothing"]
    values = written(text, look, {})
    if not values:
        return [f"{look} writes no row this check can read"]
    sections = {}
    for match in re.finditer(r"\bSetting\s*\{", text):
        row = block(text, match.end() - 1)
        if key := re.search(r'\.key = "(\w+)"', row):
            section = re.search(r"\.section = ([^,\n]+)", row)
            sections[key[1]] = section[1] if section else ""
    found = [f"{key}: not written" for key, section in sections.items()
             if HDR_SECTIONS.fullmatch(section) and key not in KEPT and key not in values]
    found += [f"{key}: a row of another page" for key in values
              if key in sections and not HDR_SECTIONS.fullmatch(sections[key])]
    # Warhammer's and II's smoothing is of the game's own half-size particles (they have no size row): a row of the picture.
    found += [f"{key}: a graphics row by kind" for key in values
              if key in GRAPHICS_ROWS and (key != "VfxParticleSmoothing" or "VfxHalfResolution" in sections)]
    # The Graphics pages' own rows are CamelCase; those of this page are in addon.cpp.
    found += [f"{key}: not a row of this page" for key in values if key[0].isupper() and key not in sections]
    for key, game in GAME_VALUES.items():
        if key in values and NAMED_VALUES.get(values[key], values[key]).rstrip("f") not in (f"{game}", f"{game}.", f"{game}.0"):
            found.append(f"{key}: {values[key]}, the game's {game}")
    return found


def load(repository, game):
    return re.sub(r"//.*", "", (repository / "src/games" / game / "addon.cpp").read_text(encoding="utf-8"))


def main():
    repository = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else pathlib.Path(__file__).parents[2])
    failed = False
    for game in GAMES:
        found = problems(load(repository, game))
        failed |= bool(found)
        print(f"{'FAIL' if found else 'PASS'} {game}: {'; '.join(found) or 'the game\'s own picture'}")
    for game, old, new in FAULTS:
        text = load(repository, game)
        planted, count = re.subn(old, new, text)
        new_problems = set(problems(planted)) - set(problems(text))
        failed |= count == 0 or not new_problems
        print(f"{'PASS' if new_problems else 'FAIL'} CONTROL {game}: {'; '.join(sorted(new_problems)) or 'not caught'} ({count} planted)")
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
