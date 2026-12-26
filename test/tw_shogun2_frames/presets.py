# Copyright (C) 2026 ArshiaTN
# SPDX-License-Identifier: MIT
#
# Shogun 2's Reset buttons, read from addon.cpp's text:
# 1. Graphics 2 of 2: every row of the page outside More Options is in GRAPHICS_RESET, with the row's own default.
# 2. Ray Tracing: every row that RT/PT writes (rays_preset.hpp's list and RAYS_OWN_KEYS) another value to than its default is in RAYS_OFF
#    or RAYS_RESET, but the Global Illumination's strength, which stays (RT/PT's tooltip says that it turns it on). A row's value in
#    RAYS_RESET is its default.
# Must fail: each key of either list taken out in turn, each value changed.
# python -I presets.py
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2] / "src/games"
KEPT_BY_RESET = {"LightBounceStrength"}
ROW = r'\b(?:choice|amount|toggle)\("(\w+)", &?[\w.]+, ([\d.]+)f?, "[^"]*", graphics_section'
PAIR = r'\{"(\w+)", ([^{}]+?)\}'


def values(text, name):
    body = re.search(r"const Values " + name + r" = \{\n(.*?)\n\};", text, re.S).group(1)
    return {key: value.strip() for key, value in re.findall(PAIR, re.sub(r"//[^\n]*", "", body))}


def number(value):
    return float(value.rstrip("f")) if re.fullmatch(r"[\d.]+f?", value) else None


def faults(text, preset):
    found = []
    start = text.index("// Graphics 2 of 2: above the game's highest settings.")
    page = text[start:text.index("graphics_page::MoreOptions(graphics_section", start)]
    rows = dict(re.findall(ROW, page))
    reset = values(text, "GRAPHICS_RESET")
    found += [f"Graphics: {key} is not reset" for key in rows if key not in reset]
    found += [f"Graphics: {key} is reset to {reset[key]}, its default is {rows[key]}" for key in rows if key in reset and number(reset[key]) != float(rows[key])]
    off, rays = values(text, "RAYS_OFF"), values(text, "RAYS_RESET")
    keys = set(re.findall(r'\b(?:choice|amount|toggle|ray_choice|ray_amount|ray_toggle)\("(\w+)"', text))
    graphics = {key: float(value) for key, value in rows.items()}
    written = [key for key, value in {**values(preset, "RAYS_PRESET"), **values(text, "RAYS_OWN_KEYS")}.items()
               if key in keys and key not in KEPT_BY_RESET and not (key in graphics and number(value) == graphics[key])]
    found += [f"Ray Tracing: {key} is not reset" for key in written if key not in off and key not in rays]
    defaults = dict(re.findall(r'\bray_(?:choice|amount)\("(\w+)", &[\w.]+, ([\d.]+)f,', text)) | dict(re.findall(ROW, page))
    found += [f"Ray Tracing: {key} is reset to {rays[key]}, its default is {defaults[key]}" for key in rays
              if key in defaults and number(rays[key]) is not None and number(rays[key]) != float(defaults[key])]
    return found, rows, written


def main():
    text = (ROOT / "twshogun2completeedition/addon.cpp").read_text(encoding="utf-8")
    preset = (ROOT / "twattila/rays_preset.hpp").read_text(encoding="utf-8")
    found, rows, written = faults(text, preset)
    for line in found:
        print("FAIL", line)
    print(f"{len(rows)} graphics rows, {len(written)} ray tracing rows that RT/PT writes")
    if len(rows) < 15 or len(written) < 25 or "WaterCaustics" not in written:
        found.append("too few rows")
        print("FAIL the rows were not found in the text")
    # Must fail: a key left out of the list that resets it, or another value there.
    missed = 0
    tried = 0
    for name, keys in (("GRAPHICS_RESET", rows), ("RAYS_RESET", written), ("RAYS_OFF", written)):
        body = re.search(r"const Values " + name + r" = \{\n.*?\n\};", text, re.S).group(0)
        for key in keys:
            entry = re.search(r'\{"' + key + r'", [^{}]+?\},?', body)
            if entry is None:
                continue
            planted = [body.replace(entry.group(0), "")]
            if name == "GRAPHICS_RESET":
                planted.append(body.replace(entry.group(0), '{"' + key + '", 7.f},'))
            for changed in planted:
                tried += 1
                if not any(key in line for line in faults(text.replace(body, changed), preset)[0]):
                    missed += 1
                    print(f"FAIL planted: {key} in {name} was not noticed")
    print(f"{tried} planted faults, {missed} not noticed")
    print("PASS" if not found and missed == 0 else "FAILED")
    return 0 if not found and missed == 0 else 1


sys.exit(main())
