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
REFUSE = "  void RefusePair(uint32_t frame, uint64_t needed, uint64_t room) {"
TRACE = "    bool di_asked = version >= 35 && "
BELOW = "if ((shared.rt_di_flags & dlaa_bridge::RT_DI_UNIFIED_WAITS) != 0 && !BounceNrdAtRenderSize(shared)) {"
BOTH = "        needed += PtBytesToCome(shared.rt_width, shared.rt_height, false);\n"
TORCHES = "      needed += TorchBytesToCome(shared, version);"
TAKEN_BACK = "NoteNrd(dlaa_bridge::RT_NRD_OFF_PAIR | dlaa_bridge::RT_NRD_OFF_PAIR_ROOM, true);"
FORGETS = "if (std::exchange(pair_room_, {}).Refused()) {"
OWN_BYTES = "whole - (cleans_bounce ? std::min(BounceNrdBytes(), whole) : 0u);"
BESIDE = "((!pt_hybrid && (requested & dlaa_bridge::RT_PATH_NRD) != 0) ? PairBytesToCome(true) : 0u)"
REFUSED = "    pair_room_.Refuse(frame);\n"
TOLD = "    NoteNrd(dlaa_bridge::RT_NRD_OFF_PAIR | dlaa_bridge::RT_NRD_OFF_PAIR_ROOM, false);\n"
QUESTION = "if (di_asked && di_nrd_asked && !nrd_pair_.failed && (shared.rt_di_flags & dlaa_bridge::RT_DI_UNIFIED) == 0) {"
BOTH_BYTES = "const uint64_t needed = PairBytesToCome(PairTakesBounce(shared)) + TorchBytesToCome(shared, version); needed != 0"
NOT_ASKED = "    di_asked = di_asked && !(di_nrd_asked && (nrd_pair_.failed || scene_goes_first));\n"
BOTH_DUE = "        scene_goes_first = !pair_scene_.Due(frame);\n"
BOTH_WAIT = "            scene_goes_first = SceneGoesFirst(&pair_scene_, frame, room, needed + VIDEO_ROOM_KEPT);\n"
AT_SIZE = "nrd_bounce_.denoiser && nrd_bounce_.size == std::array{shared.rt_width, shared.rt_height};"
TAKES = "(dlaa_bridge::RT_DI_UNIFIED | dlaa_bridge::RT_DI_UNIFIED_WAITS)) != 0 || BounceNrdAtRenderSize(shared);"
STAYS = "pair_.waiting_frame == frame || (nrd_pair_.denoiser && TorchesAskedLately(frame))"
LATELY = "return pair_.asked_frame != UINT32_MAX && pair_.asked_frame + HISTORY_FRAMES >= frame;"
RETURNS = "const bool torches_may_return = signal == &nrd_pair_ && (shared.rt_flags & dlaa_bridge::RT_RECONSTRUCTED) == 0 && TorchesAskedLately(frame);"
KEPT = " | dlaa_bridge::RT_DI_OK_UNIFIED_MADE | dlaa_bridge::RT_DI_OK_UNIFIED_NEVER\n"
NEVER = "if (!pt_formats_ || pt_set_.NeverMade()"
MADE = "!pt_set_.pipelines.empty() && (pt_hybrid || !unified_set_.pipelines.empty())"
TO_COME = "  [[nodiscard]] uint64_t TorchBytesToCome(const dlaa_bridge::Shared& shared, uint32_t version) const {"
THEIR_LIST = "    bytes += ((lights_all_ && light_maps_) ? 0u : (LIST_BYTES + MAP_BYTES) * 2);\n"
THEIR_CELLS = "      bytes += (regir_cells_ ? 0u : uint64_t{Onion().first.commonParams.risBufferOffset + Onion().second} * 8)\n"
CELLS_MADE = "return GrowBuffer(std::addressof(regir_cells_), uint64_t{Onion().first.commonParams.risBufferOffset + Onion().second} * 8);"
MAKING = "&& EnsurePair(decided.frame, (shared.rt_di_flags & dlaa_bridge::RT_DI_BEFORE_BOUNCE) != 0);"
BEFORE = "request.di_flags |= dlaa_bridge::RT_DI_NRD | (before_bounce ? dlaa_bridge::RT_DI_BEFORE_BOUNCE : 0u);"
UNREAD = "return (unread ? LastSceneBytes() : 0u);"
# NRD's other denoisers (EnsureNrd), each with its own question.
NRD = "  bool EnsureNrd(NrdSignal* signal, nrd::Denoiser denoiser, const char* name, D3D12_SHADER_BYTECODE front, D3D12_SHADER_BYTECODE finish, uint32_t width, uint32_t height,"
BACK = "  [[nodiscard]] bool NrdComesBack(NrdSignal* signal, uint32_t frame, uint64_t held) {"
NRD_BACK = "    if (!NrdComesBack(signal, frame, held)) return false;\n"
NRD_SIZE = "    NrdAskedAt(signal, {width, height});\n"
SH_SIZE = "          NrdAskedAt(&nrd_bounce_sh_, {shared.rt_bounce_width, shared.rt_bounce_height});\n"
NRD_DUE = "      if (!signal->scene.Due(frame)) return false;\n"
NRD_NEEDS = "const uint64_t needed = signal->needed - held + VIDEO_ROOM_KEPT;"
NRD_WAIT = "      if (room < needed && SceneGoesFirst(&signal->scene, frame, room, needed)) return false;\n"
NRD_REFUSED = "      signal->room.Refuse(frame);\n      slow_report_"
NRD_ALONE = "      if (!signal->denoiser) return false;  // what it would replace stays, and so do the views they share\n"
NRD_GROWS = "const bool grows = !signal->denoiser || uint64_t{width} * height > uint64_t{signal->size[0]} * signal->size[1];"
NRD_HELD = " + ((replaces != nullptr && replaces->denoiser) ? replaces->denoiser->Bytes() : 0u);"
NRD_REPLACED = "    if (replaces != nullptr && !lacks_room) {\n      replaces->denoiser.reset();\n    }\n"
NRD_LOST = "    if (error == Nrd12::NO_MEMORY) {\n      signal->room.Refuse(frame);\n    }\n"
PAIR_LOST = "} else if (std::exchange(nrd_pair_.room, {}).Refused()) {"
SH_PICK = "nrd_direction_written_ && NrdComesBack(&nrd_bounce_sh_, frame, BounceNrdBytes());"
SH_LEAVES = "              releases_.push_back({.value = own_value_ + 1, .denoiser = std::move(leaving)});\n"
SH_SAID = "&& (!nrd_bounce_sh_.failed || nrd_bounce_sh_.room.Due(frame));"
ANEW = "      for (NrdSignal* signal : EveryNrd()) {\n        AskNrdAgain(signal);\n"
PLAYED = "    for (NrdSignal* signal : EveryNrd()) AskNrdAgain(signal);\n"
PAGE = "return signal != &nrd_bounce_sh_ && signal->room.Refused() && signal->used_frame + NRD_RELEASE_FRAMES >= frame;"


def pixel_bytes(text):
    """Each of NRD's denoisers that is asked for has its bytes in the question."""
    asked = set(re.findall(r"EnsureNrd\(&\w+, nrd::Denoiser::(\w+)", text)) - {"REBLUR_DIFFUSE_SPECULAR"}  # the pair's: PAIR_PIXEL_BYTES
    question = body(text, NRD)
    return len(asked) == 6 and all(re.search(rf"case nrd::Denoiser::{name}:\n +return \d+ \+ \d+;", question) for name in asked)


# What, the file, whether it holds, the fault: a line (or how often it has to be there) and what stands there instead.
CHECKS = (
    ("a look asks for no less than the making: what stays free is in both", SCENE,
     lambda text: "PairBytesToCome(PairTakesBounce(shared)) + VIDEO_ROOM_KEPT;" in body(text, LOOK) and "PAIR_PIXEL_BYTES) + VIDEO_ROOM_KEPT;" in body(text, PAIR),
     ("needed = PairBytesToCome(PairTakesBounce(shared)) + VIDEO_ROOM_KEPT;", "needed = PairBytesToCome(PairTakesBounce(shared));")),
    ("where ReSTIR PT waits for it, below the render size it asks for ReSTIR PT's memory too", SCENE, lambda text: in_order(body(text, LOOK), BELOW, BOTH, ".Decide("), (BOTH, "")),
    ("the torches' own memory, which comes in the same frame, everywhere", SCENE, lambda text: in_order(body(text, LOOK), TORCHES, BELOW, ".Decide("), (TORCHES, "")),
    ("at it for the pair's alone", SCENE, lambda text: BELOW in body(text, LOOK), (BELOW, "if ((shared.rt_di_flags & dlaa_bridge::RT_DI_UNIFIED_WAITS) != 0) {")),
    ("and in the hybrid for the pair's alone at any size", SCENE, lambda text: BELOW in body(text, LOOK), (BELOW, "if (!BounceNrdAtRenderSize(shared)) {")),
    ("the add-on says by this trace's settings that it waits", CORE,
     lambda text: "return runtime.settings.unified && runtime.settings.path_tracing && !dlaa_bridge::bridge.reconstructing && PairRefused();"
                  in body(text, "inline bool UnifiedWaits() {") and "(UnifiedWaits() ? dlaa_bridge::RT_DI_UNIFIED_WAITS : 0u)" in text,
     ("(UnifiedWaits() ? dlaa_bridge::RT_DI_UNIFIED_WAITS : 0u)", "0u")),
    ("the Light Bounce's own denoiser counts as free only where the pair takes its light", SCENE, lambda text: TAKES in text and AT_SIZE in text, (TAKES, "true;")),
    ("of the render size, not of another", SCENE, lambda text: AT_SIZE in text, (AT_SIZE, "nrd_bounce_.denoiser != nullptr;")),
    ("one question for the torches' memory and the pair, before either is made, the cells too", SCENE,
     lambda text: in_order(text[text.index(TRACE):], TRACE, QUESTION, BOTH_BYTES, "if (room < needed + VIDEO_ROOM_KEPT) {", "RefusePair(frame, needed, room);", NOT_ASKED, "cells_idle"),
     (BOTH_BYTES, "const uint64_t needed = PairBytesToCome(PairTakesBounce(shared)); needed != 0")),
    ("the torches' list is in it", SCENE, lambda text: THEIR_LIST in body(text, TO_COME), (THEIR_LIST, "")),
    ("and their cells, as large as they are made", SCENE, lambda text: THEIR_CELLS in body(text, TO_COME) and CELLS_MADE in text,
     (THEIR_CELLS, "      bytes += uint64_t{0}\n")),
    ("the making counts the Light Bounce's own denoiser by the trace's word, as the question does beside every denoiser", SCENE, lambda text: MAKING in text,
     (MAKING, "&& EnsurePair(decided.frame, false);")),
    ("that word does not ask who cleans the bounce", CORE, lambda text: BEFORE in text,
     (BEFORE, BEFORE.replace("(before_bounce ?", "((before_bounce && !runtime.settings.ray_regeneration) ?"))),
    ("also while the pair lives without that memory", SCENE, lambda text: QUESTION in text, (QUESTION, QUESTION.replace("!nrd_pair_.failed", "!nrd_pair_.failed && !nrd_pair_.denoiser"))),
    ("refused, a request on its way makes nothing", SCENE, lambda text: NOT_ASKED in text, (NOT_ASKED, "")),
    ("last frame's scene goes first before that question's no too", SCENE,
     lambda text: in_order(text[text.index(TRACE):], QUESTION, BOTH_BYTES, "SayPairLook(", BOTH_WAIT, "RefusePair(frame, needed, room);", NOT_ASKED), (BOTH_WAIT, "")),
    ("between its looks the card is not asked", SCENE, lambda text: in_order(text[text.index(TRACE):], QUESTION, BOTH_DUE, "FreeVideoRoom()", "RefusePair(frame, needed, room);"),
     (BOTH_DUE, "")),
    ("while it waits a request makes nothing", SCENE, lambda text: NOT_ASKED in text, ("(nrd_pair_.failed || scene_goes_first)", "nrd_pair_.failed")),
    ("refused means gone", SCENE, lambda text: in_order(body(text, REFUSE), "if (nrd_pair_.denoiser && WaitFor(own_value_)) {", "nrd_pair_.denoiser.reset();", "WriteNullConfidence();", "nrd_pair_.failed = true;"),
     ("    if (nrd_pair_.denoiser && WaitFor(own_value_)) {\n      nrd_pair_.denoiser.reset();\n", "    if (nrd_pair_.denoiser && WaitFor(own_value_)) {\n")),
    ("the add-on hears the bit it listens to", SCENE, lambda text: TOLD in body(text, REFUSE), (TOLD, "    NoteNrd(dlaa_bridge::RT_NRD_OFF_PAIR_ROOM, false);\n")),
    ("the bounce stays with the pair while its torches may come back", SCENE, lambda text: STAYS in text and LATELY in text,
     (STAYS, "pair_.waiting_frame == frame || (nrd_pair_.denoiser && pair_.asked_frame == frame)")),
    ("behind that the pair is kept no longer than any signal's denoiser", SCENE, lambda text: RETURNS in text, (RETURNS, "const bool torches_may_return = signal == &nrd_pair_;")),
    ("only an unread scene counts as free", SCENE, lambda text: "needed, UnreadSceneBytes(shared.rt_frame))) {" in body(text, LOOK) and UNREAD in text,
     (UNREAD, "return LastSceneBytes();")),
    ("it is asked back", SCENE, lambda text: in_order(body(text, LOOK), "case PairRoom::Look::UNREAD_GOES:", "last_scene_asked_back_frame_ = shared.rt_frame;"),
     ("          last_scene_asked_back_frame_ = shared.rt_frame;\n", "")),
    ("a yes takes both bits back", SCENE, lambda text: in_order(body(text, "  void AskPairAgain() {"), "nrd_pair_.failed = false;", TAKEN_BACK),
     (TAKEN_BACK, "NoteNrd(dlaa_bridge::RT_NRD_OFF_PAIR, true);")),
    ("a new scene and a play's restored one forget the refusal and take them back", SCENE,
     lambda text: len(re.findall(re.escape(FORGETS) + r"\n +AskPairAgain\(\);", text)) == 2,
     ("    // Its next look is a frame's number: asked anew.\n    " + FORGETS, "    if (false) {")),
    ("a no is told and looked at again", SCENE, lambda text: in_order(body(text, REFUSE), "nrd_pair_.failed = true;", REFUSED, TOLD) and "        RefusePair(frame, whole - VIDEO_ROOM_KEPT, room);\n" in body(text, PAIR),
     (REFUSED, "")),
    ("made, the next no is the first again", SCENE, lambda text: in_order(body(text, PAIR), "if (made) {", "pair_room_.Made();"), ("      pair_room_.Made();\n", "")),
    ("last frame's scene goes first, before a no is told", SCENE, lambda text: in_order(body(text, PAIR), "SayPairLook(", PAIR_WAITS, "RefusePair("), (PAIR_WAITS, "")),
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
    ("the hits' materials leave the pair its memory", SCENE, lambda text: "      bytes += PairBytesToCome(PairTakesBounce(shared));\n" in text,
     ("      bytes += PairBytesToCome(PairTakesBounce(shared));\n", "")),
    ("each other denoiser of NRD's has its bytes in its question", SCENE, pixel_bytes, ("          return 26 + 18;\n", "          return 0;\n")),
    ("which stands before anything is made or goes, what stays free in it", SCENE,
     lambda text: in_order(body(text, NRD), "return true;", NRD_BACK, NRD_DUE, NRD_NEEDS, NRD_WAIT, "lacks_room = room < needed;", NRD_REFUSED, NRD_ALONE, "late_views_ = {};", "signal->denoiser.reset();",
                           NRD_REPLACED, "if (lacks_room) return fail({});", "CreateComputePipelineState"),
     (NRD_NEEDS, "const uint64_t needed = signal->needed - held;")),
    ("a refusal belongs to the size it was asked at", SCENE, lambda text: in_order(body(text, NRD), NRD_SIZE, NRD_BACK), (NRD_SIZE, "")),
    ("SH mode's too, before its look", SCENE, lambda text: in_order(text, SH_SIZE, SH_PICK), (SH_SIZE, "")),
    ("refused, it is looked for again", SCENE, lambda text: NRD_REFUSED in body(text, NRD), (NRD_REFUSED, "      slow_report_")),
    ("a refusal leaves what it would replace, and the views they share", SCENE, lambda text: NRD_ALONE in text, (NRD_ALONE, "")),
    ("last frame's scene goes first for it too", SCENE, lambda text: NRD_WAIT in body(text, NRD), (NRD_WAIT, "")),
    ("looked at every few frames", SCENE, lambda text: NRD_DUE in body(text, NRD), (NRD_DUE, "")),
    ("what it takes the place of counts as free", SCENE, lambda text: NRD_HELD in body(text, NRD), (NRD_HELD, ";")),
    ("one that stands at its size is not asked", SCENE, lambda text: in_order(body(text, NRD), NRD_GROWS, "if (grows && signal->needed > held) {"), (NRD_GROWS, "constexpr bool grows = true;")),
    ("a texture that could not be made is a refusal too", SCENE, lambda text: in_order(body(text, NRD), NRD_LOST, "if (!error.empty()) return fail(error);", "signal->room.Made();"), (NRD_LOST, "")),
    ("the pair's as well", SCENE, lambda text: PAIR_LOST in body(text, PAIR), (PAIR_LOST, "} else if (false) {")),
    ("its next looks ask for what stays free", SCENE, lambda text: "const uint64_t needed = signal->needed + VIDEO_ROOM_KEPT;" in body(text, BACK),
     ("const uint64_t needed = signal->needed + VIDEO_ROOM_KEPT;", "const uint64_t needed = signal->needed;")),
    ("SH mode is looked for before the NORMAL form goes", SCENE, lambda text: SH_PICK in text, (SH_PICK, "nrd_direction_written_ && !nrd_bounce_sh_.failed;")),
    ("changed for it inside a request, SH mode's object goes behind the list that names it", SCENE,
     lambda text: in_order(text, "if (bounce_sh && !direction_written) {", "leaving = std::move(nrd_bounce_sh_.denoiser);", "nrd_signal = bounce_denoiser(false, leaving->Bytes());", SH_LEAVES),
     (SH_LEAVES, "")),
    ("the add-on asks for it again when a look is due", SCENE, lambda text: SH_SAID in text, (SH_SAID, "&& !nrd_bounce_sh_.failed;")),
    ("a new scene asks anew", SCENE, lambda text: in_order(text, "if (version >= 24 && shared.rt_kept_frames == 1) {", ANEW), (ANEW, "      for (NrdSignal* signal : EveryNrd()) {\n")),
    ("and a play's restored one", SCENE, lambda text: PLAYED in text, (PLAYED, "")),
    ("the page's word is of those that are asked, not of SH mode", SCENE, lambda text: in_order(text, "NoteNrd(dlaa_bridge::RT_NRD_OFF_ROOM, std::ranges::none_of(", PAGE), (PAGE, "return signal->room.Refused();")),
    ("the page listens to that word", CORE, lambda text: "rt_nrd_off & dlaa_bridge::RT_NRD_OFF_ROOM) != 0u" in body(text, "inline bool NrdWaitsForRoom() {"),
     ("rt_nrd_off & dlaa_bridge::RT_NRD_OFF_ROOM) != 0u", "rt_nrd_off & dlaa_bridge::RT_NRD_OFF_PAIR) != 0u")),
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
