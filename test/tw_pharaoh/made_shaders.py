"""The list for tests.cpp's part 17: every vertex shader the two add-ons run in a game shader's place (motion_shader, capture_shader,
cut_out_shader in their addon.cpp), with that game shader. A line: game, hash, motion / capture, the built cso, last frame's textures
(tNEW=tOLD,... or -), the version's name, the game's cso.
made_shaders.py <list> <the game's csos (Pharaoh's; Troy's beside them)> <Pharaoh's built csos> <Troy's sources> <Troy's built csos>"""
import pathlib
import re
import sys

out, pharaoh_csos, pharaoh_built, troy_sources, troy_built = (pathlib.Path(a) for a in sys.argv[1:6])
games = {
    "pharaoh": (pathlib.Path(__file__).resolve().parents[2] / "src/games/twpharaohdynasties", pharaoh_built, pharaoh_csos),
    "troy": (troy_sources, troy_built, pharaoh_csos.parents[1] / "dump_shader_twtroy_pack" / "cso"),
}
lines = []
for game, (sources, built, csos) in games.items():
    text = re.sub(r"//.*", "", (sources / "addon.cpp").read_text(encoding="utf-8"))
    for row in re.finditer(r"\{\.hash = 0x([0-9A-F]{8}),([^{}]*)\}", text):
        for kind, name in re.findall(r"\.(motion_shader|capture_shader|cut_out_shader) = __(\w+)", row[2]):
            source = next(sources.glob(name + ".vs_*.hlsl"), None)
            game_shader = next(csos.glob(f"0x{row[1]}.vs_*.cso"), None)
            if source is None or game_shader is None or not (built / (name + ".cso")).exists():
                sys.exit(f"{game} {row[1]} {name}: its source, its built cso or the game's is missing")
            slots = dict((n, r) for n, r in re.findall(r"^\w+(?:<\w+>)? (\w+) : register\(t(\d+)\);", source.read_text(encoding="utf-8"), re.M))
            last = [f"{slot}={slots[n.removeprefix('motion_previous_')]}" for n, slot in slots.items()
                    if n.startswith("motion_previous_") and n.removeprefix("motion_previous_") in slots]
            line = "\t".join([game, row[1], "motion" if kind == "motion_shader" else "capture", str(built / (name + ".cso")), ",".join(last) or "-", name, str(game_shader)])
            if line not in lines:
                lines.append(line)
out.write_text("\n".join(lines) + "\n", encoding="utf-8")
print(len(lines), "made vertex shaders")
