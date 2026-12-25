# What each game hands the helper beside its picture, where nothing else would notice a field that is missing. Text of the
# repository alone: no card, no build.
# python -I -B fields.py <repository root>: a line per row, exit 1 on a missing one; every planted fault (in memory, no file
# changed) must be found.
# 1. Camera cuts (R-2765): the rays are told a cut (camera_cut::untold_cut, rt_core.hpp's RT_DI_RESET) before their trace [NV: DLSS
#    Programming Guide 310.9.16 3.13; RTX Remix rtx_context.cpp:423, before :444, one flag for every history]. A game that sees its
#    camera before the trace tells it there; the others' trace tests its own camera (Host::cut_at_trace) and their upscaler,
#    which comes after it, tells nothing. The Unreal games' trace also asks the engine's own word. Warhammer III looks at its
#    camera whenever a ray is on. Which frame restarts: tw_history_cut T4, T5.
# 2. Settings: a game that fills rt_core's Settings itself, not through rt_scene.hpp's SettingsOf, gives NRD's ambient occlusion
#    NVIDIA's reach and ReSTIR GI the ray-traced bias correction, as the games with the rows do by default (R-3080).
# 3. Its Ray-Traced AO Range row asks the denoiser whether it is greyed: NRD's rays do not read it.
# 4. The helper: the built-in reflections' history is not taken on a cut's frame; a closed scene forgets when the paths last read
#    the torches' light (R-994).
# 5. RT_PATH_SUN_LIGHT makes the paths light what the screen shows by the sun, the sky and the listed lamps alone: only a game that
#    lists its lamps sends it (rt_core's sun_colour), and WriteSun's light does not bring it.
import re
import sys
from pathlib import Path

CUT = re.compile(r"camera_cut::Test\(|= Test\(state\.cut_pose|const bool camera_cut = (?=std::bit_cast|talesofarise::dlss::EngineCut)")
TOLD = re.compile(r"if \((?:measure\.cut|cut|camera_cut|state\.camera_cut)\) \{\n\s*(?:(?:twattila::)?camera_cut::)?untold_cut\.store\(true, ")
CUT_GAMES = {"divinity2originalsindefinitive", "divinityoriginalsinenhanced", "expeditionsrome", "ruse", "rysesonofrome", "talesofarise",
             "twattila", "twromeremastered", "twshogun2completeedition", "twwarhammer3"}
# Their upscaler sees the cut after the trace, or never; the limit's value where it is not camera_cut.hpp's 25 m, and where it is set.
AT_TRACE = {"expeditionsrome": None, "ruse": None, "rysesonofrome": ("graphics.hpp", "move_limit.store(3.f,"), "talesofarise": None,
            "twromeremastered": ("dlaa.hpp", "move_limit.store((campaign ? twattila::camera_cut::MOVE_LIMIT / 25.f :"),
            "twshogun2completeedition": ("addon.cpp", "move_limit.store(twattila::camera_cut::MOVE_LIMIT * shader_injection.units_per_metre")}
# Its late word stays beside the trace's test: only for a cut the trace has not told.
LATE_WORD = "if (camera_cut && !twattila::camera_cut::trace_cut.load("
ENGINE_WORD = re.compile(r"if \(talesofarise::dlss::EngineCut\(view, talesofarise::dlss::UE42[13]_CUT_ROWS, &state\.cut_watch\)\) \{\n\s*twattila::camera_cut::untold_cut\.store\(true, ")
CORE = "twattila/rt_core.hpp"
SUN_BIT = "((runtime.path_ambient_on && sun_colour != 0)\n"
SUN_COLOUR = re.compile(r"InstallSunDraws\([^;]*, \d+, [1-9]\d*\);|internal::sun_colour = (?!0;|sun_colour;)")
LAMPS = re.compile(r"InstallPointLights\(|POINT_LIGHT_SHADERS\) \{")
OWN_SETTINGS = {"ruse/ray_tracing.hpp": "ruse/addon.cpp", "rysesonofrome/addon.cpp": "rysesonofrome/addon.cpp",
                "twshogun2completeedition/addon.cpp": "twshogun2completeedition/addon.cpp"}
# R.U.S.E.'s ReSTIR GI is cured on a branch of its own (ruse_round_1224 0dad49423): not judged until it is here.
REUSE_ELSEWHERE = {"ruse/ray_tracing.hpp"}
NRD_REACH = re.compile(r"\bambient_nrd_range = true\b")
REUSE = re.compile(r"\breuse_balanced = 2\b")
RANGE_ROW = re.compile(r'"RayTraced(?:AORange|AmbientRange)", ?&|\.key = "RayTraced(?:AORange|AmbientRange)"')
HELPER = "twattila/dlaa_helper/rt_d3d12.hpp"
REFLECTION_HISTORY = re.compile(r"if \(([^\n]*specular_frame_ \+ 1 == frame[^\n]*)\) (?:\{\n\s*)?flags \|= PATH_SPECULAR_HISTORY;")


def read(root):
    texts = {}
    for path in sorted((root / "src/games").rglob("*.?pp")):
        if "tests" not in path.parts:
            texts[path.relative_to(root / "src/games").as_posix()] = path.read_text(encoding="utf-8")
    return texts


def cuts(texts):
    faults = []
    games = set()
    for name, text in texts.items():
        if name == "twattila/camera_cut.hpp":
            continue
        for decision in CUT.finditer(text):
            game = name.split("/")[0]
            games.add(game)
            # Up to the end of the function that decides (a brace in the first column).
            rest = text[decision.start():text.index("\n}\n", decision.start())]
            if game not in AT_TRACE:
                if not TOLD.search(rest):
                    faults.append(f"{name}: a cut the rays are not told of")
            elif rest.count("untold_cut.store(true") > rest.count(LATE_WORD):
                faults.append(f"{name}: a cut the trace has told goes out a second time")
    faults += [f"{game}: no cut decided" for game in sorted(CUT_GAMES - games)]
    for game, limit in AT_TRACE.items():
        rays = texts[f"{game}/ray_tracing.hpp"]
        host = rays[rays.index("rt_scene::Host HOST = {"):]
        if "\n    .cut_at_trace = true,\n" not in host[:host.index("\n};\n") + 1]:
            faults.append(f"{game}: its trace does not test the camera")
        if limit is not None and limit[1] not in texts[f"{game}/{limit[0]}"]:
            faults.append(f"{game}: its limit is not set")
    for game, call in (("expeditionsrome", "inline bool TraceScene("), ("talesofarise", "inline bool Trace(")):
        rays = texts[f"{game}/ray_tracing.hpp"]
        word = ENGINE_WORD.search(rays)
        if word is None or not rays.index(call) < word.start() < rays.index("twattila::rt_scene::Trace(", rays.index(call)):
            faults.append(f"{game}: the engine's word is not asked before the trace")
    core = texts[CORE]
    trace = core.index("inline bool Trace(ID3D11DeviceContext* native, ID3D11ShaderResourceView* depth, const Camera& camera) {")
    test = core.find("  if (host.cut_at_trace) {", trace)
    if test < 0 or test > core.index("dlaa_bridge::RT_DI_RESET", trace) or test > core.index("NotTraced(", trace):
        faults.append("rt_core: the camera is not tested before the request")
    asked = re.search(r"^  aa_settings\.camera_cut = [^;]*;", texts["twwarhammer3/addon.cpp"], re.M)
    if asked is None or "aa_settings.ray_tracing" not in asked[0]:
        faults.append("twwarhammer3/addon.cpp: the camera is not looked at for the rays alone")
    elif texts["twwarhammer3/addon.cpp"].index("rt_scene::Configure(rt_settings, &aa_settings)") > asked.start():
        faults.append("twwarhammer3/addon.cpp: asked before Configure says whether a ray is on")
    return faults


def settings(texts):
    faults = []
    own = {name for name, text in texts.items() if not name.startswith("twattila/") and re.search(r"\bambient_range = ", text)
           and re.search(r"\.nrd = ", text)}
    if own != set(OWN_SETTINGS):
        faults.append(f"the games with Settings of their own: {sorted(own)}")
    for name in OWN_SETTINGS:
        if not NRD_REACH.search(texts[name]):
            faults.append(f"{name}: NRD's ambient occlusion without NVIDIA's reach")
        if name not in REUSE_ELSEWHERE and not REUSE.search(texts[name]):
            faults.append(f"{name}: ReSTIR GI with the Basic bias correction")
    return faults


def range_rows(texts):
    faults = []
    for name in OWN_SETTINGS.values():
        text = texts[name]
        row = RANGE_ROW.search(text)
        body = text[row.start():row.start() + 1000]
        if "denoiser == 0.f" not in body and "!nrd_ambient()" not in body:
            faults.append(f"{name}: the Range row stays open under NRD")
    return faults


def helper(texts):
    faults = []
    text = texts[HELPER]
    history = REFLECTION_HISTORY.search(text)
    if history is None or "(unified_events_ & UNIFIED_EVENT_CUT) == 0" not in history[1]:
        faults.append("the reflections' history outlives a cut")
    close = text.index("\n  void Close() {")
    if "\n    torch_light_frame_ = UINT32_MAX;" not in text[close:text.index("\n  }\n", close)]:
        faults.append("a closed scene keeps the frame of the paths' torch light")
    return faults


def sun_bit(texts):
    faults = []
    if texts[CORE].count("RT_PATH_SUN_LIGHT : 0u") != 1 or SUN_BIT not in texts[CORE]:
        faults.append("rt_core sends the bit for more than a listed game's sun")
    senders = [name for name, text in texts.items() if name != CORE and SUN_COLOUR.search(text)]
    faults += [f"{name}: the screen's own light is dropped and no lamp is listed" for name in senders if not LAMPS.search(texts[name])]
    if len(senders) < 8:
        faults.append(f"{len(senders)} games with the bit, 8 or more were there")
    return faults


ROWS = {"camera cuts": cuts, "settings": settings, "range rows": range_rows, "helper": helper, "sun bit": sun_bit}


def planted(texts):
    """Row, name, the file and its changed text."""
    for name, text in texts.items():
        if name == "twattila/camera_cut.hpp":
            continue
        for told in TOLD.finditer(text) if name.split("/")[0] not in AT_TRACE else ():
            yield "camera cuts", f"{name} does not tell", name, text[:told.start()] + text[told.start():told.end()].replace("untold_cut", "frame_cut") + text[told.end():]
    for game, limit in AT_TRACE.items():
        rays = f"{game}/ray_tracing.hpp"
        yield "camera cuts", f"{game}'s trace does not test", rays, texts[rays].replace("    .cut_at_trace = true,\n", "")
        if limit is not None:
            yield "camera cuts", f"{game} without its limit", f"{game}/{limit[0]}", texts[f"{game}/{limit[0]}"].replace(limit[1], "frame_limit.store(0,")
    for game in ("expeditionsrome", "talesofarise"):
        rays = f"{game}/ray_tracing.hpp"
        yield "camera cuts", f"{game}'s trace without the engine's word", rays, ENGINE_WORD.sub("if (false) { (", texts[rays])
    late = "expeditionsrome/dlss_graphics.hpp"
    yield "camera cuts", "Expeditions' late word a second time", late, texts[late].replace(LATE_WORD, "if (camera_cut && (")
    ryse = "rysesonofrome/graphics.hpp"
    yield "camera cuts", "Ryse's upscaler tells too", ryse, texts[ryse].replace("    cut = measure.cut;\n", "    cut = measure.cut;\n    twattila::camera_cut::untold_cut.store(true, order);\n")
    core = texts[CORE]
    block = core[core.index("  if (host.cut_at_trace) {"):]
    block = block[:block.index("\n  }\n") + 5]
    yield "camera cuts", "tested after the request", CORE, core.replace(block, "").replace("  if (traced) {\n    camera_cut::untold_cut", block + "  if (traced) {\n    camera_cut::untold_cut")
    yield "sun bit", "WriteSun brings the bit", CORE, core.replace(SUN_BIT, "((runtime.path_ambient_on && (sun_colour != 0 || sun_light_written))\n")
    shogun = "twshogun2completeedition/ray_tracing.hpp"
    yield "sun bit", "Shogun 2 lists no lamps", shogun, LAMPS.sub("NO_LAMPS) {", texts[shogun])
    rome = "expeditionsrome/ray_tracing.hpp"
    yield "sun bit", "Expeditions sends the bit", rome, texts[rome] + "\ntwattila::rt_scene::internal::sun_colour = 4;\n"
    asks = texts["twwarhammer3/addon.cpp"]
    yield "camera cuts", "Warhammer III does not look for the rays", "twwarhammer3/addon.cpp", asks.replace(" || aa_settings.ray_tracing;", ";")
    for name, row in OWN_SETTINGS.items():
        yield "settings", f"{name} without the reach", name, NRD_REACH.sub("ambient_quarter = false", texts[name])
        if name not in REUSE_ELSEWHERE:
            yield "settings", f"{name} with Basic", name, REUSE.sub("reuse_balanced = 1", texts[name])
        yield "range rows", f"{row} always open", row, (texts[row].replace("denoiser == 0.f", "denoiser >= 0.f")
                                                       .replace("(!nrd_ambient() || rt_sliders.faster_ao != 0.f)", "true"))
    kernel = texts[HELPER]
    yield "helper", "the history at a cut", HELPER, kernel.replace("specular_frame_ + 1 == frame && (unified_events_ & UNIFIED_EVENT_CUT) == 0)", "specular_frame_ + 1 == frame)")
    yield "helper", "the torch light's frame kept", HELPER, kernel.replace("\n    torch_light_frame_ = UINT32_MAX;", "")


def main():
    texts = read(Path(sys.argv[1]))
    bad = 0
    for row, check in ROWS.items():
        faults = check(texts)
        bad += bool(faults)
        print(f"{'FAIL' if faults else 'PASS'} {row}{': ' if faults else ''}{'; '.join(faults)}")
    count = 0
    for row, name, file, changed in planted(texts):
        found = changed != texts[file] and len(ROWS[row]({**texts, file: changed})) > len(ROWS[row](texts))
        count += 1
        bad += not found
        print(f"{'PASS' if found else 'FAIL'} planted: {name}: {'found' if found else 'NOT found'}")
    if count != 4 + 6 + 3 + 2 + 1 + 1 + 1 + 3 + 1 + 3 + 2 + 3 + 2:
        print(f"FAIL {count} planted faults, 32 were there on 2026-12-25")
        bad += 1
    print("ALL PASS" if bad == 0 else f"FAILED ({bad})")
    return bad != 0


sys.exit(main())
