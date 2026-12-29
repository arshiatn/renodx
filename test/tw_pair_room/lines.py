"""The calls around rt_pair_room.hpp as they ship (R-2412, R-3474), read from the sources: each once as it is, and once more with the fault
that leaves it out, which must be told. What only a play can show stands in tests.cpp's model.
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


LOOK = "    if (pair_room_.Due(shared.rt_frame)) {"
PAIR = "  bool EnsurePair(uint32_t frame, bool cleans_bounce) {"
PATHS = "  bool EnsurePt(ID3D12GraphicsCommandList4* list, uint32_t width, uint32_t height, const PtPasses& passes, bool mirrors, uint32_t frame, bool look_only,\n                uint64_t beside = 0) {"
CELLS = "  bool EnsureFogCells(const std::array<uint32_t, 2>& cells, uint32_t frame) {"
GOES_FIRST = "  [[nodiscard]] bool SceneGoesFirst(SceneWait* wait, uint32_t frame, uint64_t room, uint64_t needed) {"
PAIR_WAITS = "      if (room < needed && SceneGoesFirst(&pair_scene_, frame, room, needed)) return false;\n"
PAIR_DUE = "      if (!pair_scene_.Due(frame)) return false;\n"
PLANES_WAIT = "psr_waits = !look_only && SceneGoesFirst(&pt_psr_scene_, frame, room + gi_bytes, needed() + beside + VIDEO_ROOM_KEPT);"
PLANES_NO = "      psr_refused = !psr_waits;\n"
PLANES_DUE = " && pt_psr_scene_.Due(frame);"
PLANES_ALONE = "    if (stands && psr_waits && !pt_psr_[0]) return true;\n"
CELLS_WAIT = "    if (!made && SceneGoesFirst(&fog_cells_scene_, frame, room, bytes + VIDEO_ROOM_KEPT)) return false;\n"
CELLS_DUE = " || !fog_cells_scene_.Due(frame)) return false;"
BELOW = "if (!nrd_bounce_.denoiser || nrd_bounce_.size != std::array{shared.rt_width, shared.rt_height}) {"
BOTH = "        needed += PtBytesToCome(shared.rt_width, shared.rt_height, false);\n"
TORCHES = "      needed += TorchBytesToCome(shared, version);"
TAKEN_BACK = "NoteNrd(dlaa_bridge::RT_NRD_OFF_PAIR | dlaa_bridge::RT_NRD_OFF_PAIR_ROOM, true);"
FORGETS = "if (std::exchange(pair_room_, {}).Refused()) {"
OWN_BYTES = "whole - (cleans_bounce ? std::min(BounceNrdBytes(), whole) : 0u);"
BESIDE = "((!pt_hybrid && (requested & dlaa_bridge::RT_PATH_NRD) != 0) ? PairBytesToCome() : 0u)"
REFUSED = "        pair_room_.Refuse(frame);\n"
KEPT = " | dlaa_bridge::RT_DI_OK_UNIFIED_MADE | dlaa_bridge::RT_DI_OK_UNIFIED_NEVER\n"
NEVER = "if (!pt_formats_ || pt_set_.NeverMade()"
MADE = "!pt_set_.pipelines.empty() && (pt_hybrid || !unified_set_.pipelines.empty())"
# What, the file, whether it holds, the fault: a line (or how often it has to be there) and what stands there instead.
CHECKS = (
    ("a look asks for no less than the making: what stays free is in both", SCENE,
     lambda text: "PairBytesToCome() + VIDEO_ROOM_KEPT;" in body(text, LOOK) and "PAIR_PIXEL_BYTES) + VIDEO_ROOM_KEPT;" in body(text, PAIR),
     ("needed = PairBytesToCome() + VIDEO_ROOM_KEPT;", "needed = PairBytesToCome();")),
    ("below the render size it asks for ReSTIR PT's memory too", SCENE, lambda text: in_order(body(text, LOOK), BELOW, BOTH, ".Decide("), (BOTH, "")),
    ("the torches' own memory, which comes in the same frame, everywhere", SCENE, lambda text: in_order(body(text, LOOK), TORCHES, BELOW, ".Decide("), (TORCHES, "")),
    ("at it for the pair's alone", SCENE, lambda text: BELOW in body(text, LOOK), (BELOW, "{")),
    ("only an unread scene counts as free", SCENE, lambda text: "(scene_unread ? LastSceneBytes() : 0u)" in body(text, LOOK),
     ("(scene_unread ? LastSceneBytes() : 0u)", "LastSceneBytes()")),
    ("it is asked back", SCENE, lambda text: in_order(body(text, LOOK), "case PairRoom::Look::UNREAD_GOES:", "last_scene_asked_back_frame_ = shared.rt_frame;"),
     ("          last_scene_asked_back_frame_ = shared.rt_frame;\n", "")),
    ("a yes takes both bits back", SCENE, lambda text: in_order(body(text, "  void AskPairAgain() {"), "nrd_pair_.failed = false;", TAKEN_BACK),
     (TAKEN_BACK, "NoteNrd(dlaa_bridge::RT_NRD_OFF_PAIR, true);")),
    ("a new scene and a play's restored one forget the refusal and take them back", SCENE,
     lambda text: len(re.findall(re.escape(FORGETS) + r"\n +AskPairAgain\(\);", text)) == 2,
     ("    // Its next look is a frame's number: asked anew.\n    " + FORGETS, "    if (false) {")),
    ("a no is told and looked at again", SCENE, lambda text: in_order(body(text, PAIR), "nrd_pair_.failed = true;", REFUSED, "NoteNrd(dlaa_bridge::RT_NRD_OFF_PAIR_ROOM, false);"),
     (REFUSED, "")),
    ("made, the next no is the first again", SCENE, lambda text: in_order(body(text, PAIR), "if (made) {", "pair_room_.Made();"), ("      pair_room_.Made();\n", "")),
    ("last frame's scene goes first, before a no is told", SCENE, lambda text: in_order(body(text, PAIR), "SayPairLook(", PAIR_WAITS, "nrd_pair_.failed = true;"), (PAIR_WAITS, "")),
    ("between two looks the card is not asked", SCENE, lambda text: in_order(body(text, PAIR), PAIR_DUE, "FreeVideoRoom()"), (PAIR_DUE, "")),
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
    ("the Light Bounce's own denoiser counts only where the pair takes its place", SCENE, lambda text: OWN_BYTES in body(text, PAIR),
     (OWN_BYTES, "whole - std::min(BounceNrdBytes(), whole);")),
    ("and goes before the pair is made", SCENE, lambda text: in_order(body(text, PAIR), "if (room < whole || (nrd_exact_ && cleans_bounce)) {\n        DropBounceNrd();", "EnsureNrd(&nrd_pair_,"),
     ("        DropBounceNrd();  // the yes counted it", "        // the yes counted it")),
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
    ("the hits' materials leave the pair its memory", SCENE, lambda text: "      bytes += PairBytesToCome();\n" in text, ("      bytes += PairBytesToCome();\n", "")),
    ("the page says that it waits for room", CORE, lambda text: "return (for_room ? UnifiedState::NO_ROOM : UnifiedState::FALLS_BACK);" in text,
     ("return (for_room ? UnifiedState::NO_ROOM : UnifiedState::FALLS_BACK);", "return UnifiedState::FALLS_BACK;")),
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
