"""NRD's pair, NRD for the bounced light on solid late things and the calls around rt_pair_room.hpp as they ship (R-2412), read from the
sources: each once as it is, and once more with the fault that leaves it out, which must be told. What only a play can show stands in
tests.cpp's model; a texture that is refused, on the card, in tw_late_sun (case=bounce route=nrd refused=1).
lines.py <repository>"""
import pathlib
import re
import sys

code = pathlib.Path(sys.argv[1]) / "src/games/twattila"
SCENE, CORE = "dlaa_helper/rt_d3d12.hpp", "rt_core.hpp"
sources = {name: (code / name).read_text(encoding="utf-8").replace("\r\n", "\n") for name in (SCENE, CORE)}


def body(text, head):
    """From the line `head` to its function's closing brace."""
    if text.count(head) != 1:
        sys.exit(f"{text.count(head)} times: {head}")
    start = text.index(head)
    indent = re.match(" *", head).group()
    return text[start:re.compile(f"\n{indent}}}").search(text, start).end()]


def in_order(text, *parts):
    places = [text.find(part) for part in parts]
    return -1 not in places and places == sorted(places)


PAIR = "  bool EnsurePair(uint32_t frame, bool cleans_bounce) {"
PATHS = "  bool EnsurePt(ID3D12GraphicsCommandList4* list, uint32_t width, uint32_t height, const PtPasses& passes, bool mirrors, bool seen_light, uint32_t frame,\n                bool look_only, uint64_t beside = 0) {"
CELLS = "  bool EnsureFogCells(const std::array<uint32_t, 2>& cells, uint32_t frame) {"
GOES_FIRST = "  [[nodiscard]] bool SceneGoesFirst(SceneWait* wait, uint32_t frame, uint64_t room, uint64_t needed) {"
PLANES_WAIT = "psr_waits = !look_only && SceneGoesFirst(&pt_psr_scene_, frame, room + gi_bytes, needed() + beside + VIDEO_ROOM_KEPT);"
PLANES_NO = "      psr_refused = !psr_waits;\n"
PLANES_DUE = " && pt_psr_scene_.Due(frame);"
PLANES_ALONE = "    if (stands && psr_waits && !pt_psr_[0]) return true;\n"
CELLS_WAIT = "    if (!made && SceneGoesFirst(&fog_cells_scene_, frame, room, bytes + VIDEO_ROOM_KEPT)) return false;\n"
CELLS_DUE = " || !fog_cells_scene_.Due(frame)) return false;"
TRACE = "    bool di_asked = version >= 35 && "
OWN_GOES = "    if (cleans_bounce && di_shade_pair_pipeline_ && !nrd_pair_.denoiser && !nrd_pair_.failed) {\n      DropBounceNrd();\n    }\n"
MADE_NOW = "    const bool made = di_shade_pair_pipeline_\n"
STAYS_OFF = "    if (signal->failed) return false;\n"
BESIDE = "((!pt_hybrid && (requested & dlaa_bridge::RT_PATH_NRD) != 0) ? PairBytesToCome(true) : 0u)"
TOLD = "    NoteNrd(dlaa_bridge::RT_NRD_OFF_PAIR, made);\n"
NOT_ASKED = "    di_asked = di_asked && !(di_nrd_asked && nrd_pair_.failed);\n"
AT_SIZE = "(nrd_bounce_.denoiser && nrd_bounce_.size == std::array{shared.rt_width, shared.rt_height});"
TAKES = "return (shared.rt_di_flags & dlaa_bridge::RT_DI_UNIFIED) != 0\n           || " + AT_SIZE
STAYS = "pair_.waiting_frame == frame || (nrd_pair_.denoiser && TorchesAskedLately(frame))"
LATELY = "return pair_.asked_frame != UINT32_MAX && pair_.asked_frame + HISTORY_FRAMES >= frame;"
RETURNS = "const bool torches_may_return = signal == &nrd_pair_ && TorchesAskedLately(frame);"
NOT_BY_RR = "((!reconstructed && (late || torches_may_return)) ? HISTORY_FRAMES : NRD_RELEASE_FRAMES)"
KEPT = " | dlaa_bridge::RT_DI_OK_UNIFIED_MADE | dlaa_bridge::RT_DI_OK_UNIFIED_NEVER"
NEVER = "if (!pt_formats_ || pt_set_.NeverMade()"
MADE = "!pt_set_.pipelines.empty() && (pt_hybrid || !unified_set_.pipelines.empty())"
TO_COME = "  [[nodiscard]] uint64_t TorchBytesToCome(const dlaa_bridge::Shared& shared, uint32_t version) const {"
THEIR_LIST = "    bytes += ((lights_all_ && light_maps_) ? 0u : (LIST_BYTES + MAP_BYTES) * 2);\n"
THEIR_CELLS = "      bytes += TorchCellsBytes();\n"
CELLS_BYTES = "return (regir_cells_ ? 0u : uint64_t{Onion().first.commonParams.risBufferOffset + Onion().second} * 8)\n"
CELLS_MADE = "if (!GrowBuffer(std::addressof(regir_cells_), uint64_t{Onion().first.commonParams.risBufferOffset + Onion().second} * 8)) return refused();"
MAKING = "&& EnsurePair(decided.frame, (shared.rt_di_flags & dlaa_bridge::RT_DI_BEFORE_BOUNCE) != 0)"
LATE = "      if (bounced && late_paths_.denoised) {\n        // Its denoiser, made at the first request"
LATE_END = "\n#else\n      bounced = bounced && !late_paths_.denoised;\n"
LATE_MADE = "        bounced = EnsureNrd(&nrd_late_bounce_, nrd::Denoiser::REBLUR_DIFFUSE, "
LATE_ANEW = "    signals.back() = &nrd_late_bounce_;\n"
ANEW = "    for (NrdSignal* signal : EveryNrd()) {\n      signal->denoiser.reset();\n      signal->failed = false;\n"
NO_VIEWS = "        if (texture.descriptor != 0) Written(nullptr, texture.format, texture.descriptor);\n      }\n      slow_report_ += "
BEFORE = "request.di_flags |= dlaa_bridge::RT_DI_NRD | (before_bounce ? dlaa_bridge::RT_DI_BEFORE_BOUNCE : 0u);"
# What, the file, whether it holds, the fault: a line (or how often it has to be there) and what stands there instead.
CHECKS = (
    ("the Light Bounce's own denoiser counts as free only where the pair takes its light", SCENE, lambda text: TAKES in text, (TAKES, "return true;")),
    ("of the render size, not of another", SCENE, lambda text: AT_SIZE in text, (AT_SIZE, "(nrd_bounce_.denoiser != nullptr);")),
    ("the pair is made without a look at the free memory, and no scene goes for it", SCENE,
     lambda text: MADE_NOW in body(text, PAIR) and not any(word in body(text, PAIR) for word in ("FreeVideoRoom", "VIDEO_ROOM_", "SceneGoesFirst(", "AskLastSceneBack(")),
     (MADE_NOW, "    const bool made = di_shade_pair_pipeline_ && FreeVideoRoom().bytes >= VIDEO_ROOM_KEPT\n")),
    ("nor is there a question for it and the torches' memory in the trace", SCENE,
     lambda text: in_order(text[text.index(TRACE):], TRACE, NOT_ASKED, "constexpr bool di_asked = false;")
     and "FreeVideoRoom" not in text[text.index(TRACE):text.index(NOT_ASKED) + len(NOT_ASKED)],
     (NOT_ASKED, "    di_asked = di_asked && !(di_nrd_asked && (nrd_pair_.failed || FreeVideoRoom().bytes < VIDEO_ROOM_KEPT));\n")),
    ("the torches' list is in it", SCENE, lambda text: THEIR_LIST in body(text, TO_COME), (THEIR_LIST, "")),
    ("and their cells, as large as they are made", SCENE, lambda text: THEIR_CELLS in body(text, TO_COME) and CELLS_BYTES in text and CELLS_MADE in text,
     (THEIR_CELLS, "      bytes += uint64_t{0}\n")),
    ("the torches' request says whether the Light Bounce's light is the pair's too", SCENE, lambda text: MAKING in text,
     (MAKING, "&& EnsurePair(decided.frame, false)")),
    ("that word does not ask who cleans the bounce", CORE, lambda text: BEFORE in text,
     (BEFORE, BEFORE.replace("(before_bounce ?", "((before_bounce && !runtime.settings.ray_regeneration) ?"))),
    ("where it can not be made, a request on its way makes nothing", SCENE, lambda text: NOT_ASKED in text, (NOT_ASKED, "")),
    ("the add-on is told", SCENE, lambda text: in_order(body(text, PAIR), MADE_NOW, TOLD), (TOLD, "")),
    ("it is not tried again before the textures are new", SCENE,
     lambda text: STAYS_OFF in text and "nrd_pair_.failed = false" not in text and text.count("signal->failed = false;") == 1, (STAYS_OFF, "")),
    ("NRD for the bounced light on solid late things is made without a look at the free memory", SCENE,
     lambda text: LATE_MADE in text[text.index(LATE):text.index(LATE_END)]
     and not any(word in text[text.index(LATE):text.index(LATE_END)] for word in ("FreeVideoRoom", "VIDEO_ROOM_", "SceneGoesFirst(", "BytesToCome(")),
     (LATE_MADE, LATE_MADE.replace("EnsureNrd(", "FreeVideoRoom().bytes >= VIDEO_ROOM_KEPT && EnsureNrd("))),
    ("it is tried again with new textures", SCENE, lambda text: LATE_ANEW in text and ANEW in text, (LATE_ANEW, "")),
    ("no view names what a refused denoiser had made", SCENE, lambda text: NO_VIEWS in text, (NO_VIEWS, "      }\n      slow_report_ += ")),
    ("the bounce stays with the pair while its torches may come back", SCENE, lambda text: STAYS in text and LATELY in text,
     (STAYS, "pair_.waiting_frame == frame || (nrd_pair_.denoiser && pair_.asked_frame == frame)")),
    ("behind that the pair is kept no longer than any signal's denoiser", SCENE, lambda text: RETURNS in text and NOT_BY_RR in text, (RETURNS, "const bool torches_may_return = signal == &nrd_pair_;")),
    ("the scene that has to go is asked back, and only then", SCENE,
     lambda text: in_order(body(text, GOES_FIRST), "if (!wait->Waits(frame, room, needed, LastSceneSpare())) return false;", "last_scene_asked_back_frame_ = frame;"),
     (GOES_FIRST + "\n    if (!wait->Waits(frame, room, needed, LastSceneSpare())) return false;\n    last_scene_asked_back_frame_ = frame;\n",
      GOES_FIRST + "\n    if (!wait->Waits(frame, room, needed, LastSceneSpare())) return false;\n")),
    ("the mirrors' planes wait for it too, with their own bytes, not for a look alone", SCENE,
     lambda text: in_order(body(text, PATHS), "if (!psr) return false;", PLANES_WAIT, "psr = false;"), (PLANES_WAIT, "psr_waits = false;")),
    ("waiting is no refusal of them", SCENE, lambda text: in_order(body(text, PATHS), PLANES_WAIT, PLANES_NO, "pt_psr_refused_bytes_ = bytes + psr_bytes;"),
     (PLANES_NO, "      psr_refused = true;\n")),
    ("the paths go on without them between two looks", SCENE, lambda text: in_order(body(text, PATHS), PLANES_DUE, "if (stands && !(psr && psr_lacks())) return true;"),
     (PLANES_DUE, ";")),
    ("their look alone waits for no list", SCENE, lambda text: in_order(body(text, PATHS), "const bool looked = again || stands;", PLANES_ALONE, "if (!WaitFor(own_value_)) return false;\n    pt_short_"),
     (PLANES_ALONE, "")),
    ("the fog's light cells wait for it before they are refused", SCENE, lambda text: in_order(body(text, CELLS), CELLS_WAIT, "fog_cells_refused_ = count;"), (CELLS_WAIT, "")),
    ("and look every few frames", SCENE, lambda text: in_order(body(text, CELLS), CELLS_DUE, "FreeVideoRoom()"), (CELLS_DUE, ") return false;")),
    ("the Light Bounce's own denoiser goes before the pair is made", SCENE, lambda text: in_order(body(text, PAIR), OWN_GOES, MADE_NOW), (OWN_GOES, "")),
    ("and only where the pair takes its place", SCENE, lambda text: OWN_GOES in body(text, PAIR), (OWN_GOES, OWN_GOES.replace("cleans_bounce && ", ""))),
    ("ReSTIR PT looks also while the whole mode with NRD runs below the render size, with the pair beside it", SCENE,
     lambda text: 'words == " scale NRD"' in text and BESIDE in text, (BESIDE, "0u")),
    ("that look is one", SCENE, lambda text: 'words == " scale NRD"' in text, ('words == " scale NRD" || ', "")),
    ("its bytes are in the look and in the refusal", SCENE, lambda text: text.count("= needed() + beside + VIDEO_ROOM_KEPT;") == 1 and text.count("= bytes_needed + beside + VIDEO_ROOM_KEPT;") == 1,
     ("bytes_needed + beside + VIDEO_ROOM_KEPT", "bytes_needed + VIDEO_ROOM_KEPT")),
    ("a trace keeps what is known of ReSTIR PT's pipelines", SCENE, lambda text: KEPT in text, (KEPT, "")),
    ("a card without its formats never runs it", SCENE, lambda text: NEVER in text, (NEVER, "if (pt_set_.NeverMade()")),
    ("the hybrid does not wait for the whole mode's pipelines", SCENE, lambda text: MADE in text, (MADE, "!pt_set_.pipelines.empty() && !unified_set_.pipelines.empty()")),
    ("the new answer stands before the old one goes", SCENE, lambda text: in_order(text, "        di_ok_.fetch_or(pt_state);\n", "        di_ok_.fetch_and(pt_state | ~("),
     ("        di_ok_.fetch_or(pt_state);\n", "")),
    ("the hits' materials leave the pair its memory", SCENE, lambda text: "      bytes += PairBytesToCome(PairTakesBounce(shared));\n" in text,
     ("      bytes += PairBytesToCome(PairTakesBounce(shared));\n", "")),
)
failures = 0
for what, name, holds, (line, fault) in CHECKS:
    text = sources[name]
    if text.count(line) != 1:
        sys.exit(f"{name}: {text.count(line)} times: {line}")
    right, caught = holds(text), not holds(text.replace(line, fault))
    failures += (not right) + (not caught)
    print(f"{'right' if right else 'WRONG'}, its fault {'CAUGHT' if caught else 'MISSED'}: {what}")
print("LINES PASSED" if failures == 0 else "LINES FAILED")
sys.exit(failures != 0)
