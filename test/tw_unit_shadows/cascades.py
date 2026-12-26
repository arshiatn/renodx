# Copyright (C) 2026 ArshiaTN
# SPDX-License-Identifier: MIT
"""Two (Pharaoh: Three) Shadow Cascades Under Rays in every add-on that has the row, read as text: the shadow setup follows the
rays' answer (rt_scene::RaysShadowTheSun, part 3b and 3c), not the rows alone: at the device's creation and at every present, the
answer taken after rt_scene::Update and saved, the saved one read back before the settings load.
python -I cascades.py <repository root>: a line per game; each planted fault (a line taken out of the text) must be found."""
import re
import sys
from pathlib import Path

GET = re.compile(r'reshade::get_config_value\(nullptr, "\w+", "RaysShadowTheSun", rays_shadow_the_sun\);')
SET = re.compile(r'reshade::set_config_value\(nullptr, "\w+", "RaysShadowTheSun", rays_shadow_the_sun\);')
ANSWER = "if (const auto answer = twattila::rt_scene::RaysShadowTheSun(); answer.value_or(rays_shadow_the_sun) != rays_shadow_the_sun) {"
USE = re.compile(r"shadow_cascades_row != 0\.f &&[^;]*;")


def faults(text):
    found = []
    uses = USE.findall(text)
    # Attila asks both through its TwoShadowCascades.
    if len(uses) < (1 if "bool TwoShadowCascades(" in text else 2):
        found.append(f"{len(uses)} uses of the row")
    found += ["a use without the answer"] * sum("rays_shadow_the_sun" not in use for use in uses)
    update = text.find("twattila::rt_scene::Update(rt_settings);")
    if not 0 <= update < text.find(ANSWER):
        found.append("the answer is not asked after Update")
    for name, pattern in (("read", GET), ("saved", SET)):
        if len(pattern.findall(text)) != 1:
            found.append(f"the answer is not {name} once")
    read = GET.search(text)
    if read and read.start() > text.find("renodx::utils::settings::Use(DLL_PROCESS_ATTACH"):
        found.append("the answer is read after the settings load")
    return found


def main():
    failed = 0
    games = 0
    for path in sorted((Path(sys.argv[1]) / "src/games").glob("*/addon.cpp")):
        text = path.read_text(encoding="utf-8")
        if "float shadow_cascades_row" not in text:
            continue
        games += 1
        found = faults(text)
        planted = [text.replace("rays_shadow_the_sun && ", "", 1) if "rays_shadow_the_sun && " in text else text.replace(" && rays_shadow_the_sun", "", 1),
                   GET.sub("", text), SET.sub("", text), text.replace(ANSWER, "", 1)]
        caught = sum(len(faults(copy)) > len(found) for copy in planted)
        failed += bool(found) or caught != len(planted)
        print(f"{'PASS' if not found and caught == len(planted) else 'FAIL'} {path.parent.name}: {'; '.join(found) or 'every line'}; "
              f"{caught} of {len(planted)} planted faults found")
    if games != 7:
        print(f"FAIL: {games} games have the row, 7 on 2026-12-24")
        failed += 1
    print("CASCADES: " + (f"{failed} FAILED" if failed else "ALL PASSED"))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
