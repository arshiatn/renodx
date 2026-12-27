"""The helper's own lines that tell the add-on what has no room (dlaa_helper/main.cpp publish), cut out for tests.cpp, with a stop between
the stores, and four times more with a planted fault. A line that is not there once: an error.
lines.py <repository> <out folder>: writes publish_room.h."""
import pathlib
import sys

repo, out = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])
text = (repo / "src/games/twattila/dlaa_helper/main.cpp").read_text(encoding="utf-8").replace("\r\n", "\n")
FIRST = "    auto room = scene->TakeRoomAnswer();"
LAST = "      // The last of all, also for a trace that failed or did not run.\n"
if text.count(FIRST) != 1 or text.count(LAST) != 1:
    sys.exit(f"its first line is {text.count(FIRST)}, its last {text.count(LAST)} times in main.cpp")
end = text.index("\n    }\n", text.index(LAST)) + len("\n    }\n")
ROOM = "  const auto publish_room = [&](bool no_structures) {\n"
if text.count(ROOM) != 1:
    sys.exit(f"{text.count(ROOM)} times: {ROOM}")
body = text[text.index(ROOM):text.index("\n  };\n", text.index(ROOM)) + len("\n  };\n")] + text[text.index(FIRST):end]


def swap(source, old, new):
    if source.count(old) != 1:
        sys.exit(f"{source.count(old)} times: {old}")
    return source.replace(old, new)


COUNT = "      publish_room(room.no_structures);\n"
FRAME = "      if (room.traced) {\n        std::atomic_ref(shared->rt_room_frame)\n"
ENTRY = "        shared->rt_refused[refused_written % twattila::dlaa_bridge::RT_REFUSED] = refused_waiting.front();\n"
WAITS = "(refused_waiting.empty() ? room.frame : refused_waiting.front().frame - 1)"
whole = swap(body, "scene->TakeRoomAnswer()", "take()")
whole = swap(whole, "(!scene->TakesHitMaterials() || scene_losses != 0)", "no_materials")
whole = swap(whole, COUNT, "      between();\n" + COUNT)
whole = swap(whole, FRAME, "      between();\n" + FRAME)
whole = swap(whole, LAST, "      between();\n")
# 3: the word that counts them stored before the entries: all of them counted, then written.
counted = swap(whole, ENTRY, """        std::atomic_ref(shared->rt_room).store(((refused_written + 1) & twattila::dlaa_bridge::RT_ROOM_COUNT) << twattila::dlaa_bridge::RT_ROOM_REFUSED_SHIFT, std::memory_order_release);
        between();
""" + ENTRY)
# 9: the trace's own frame while entries wait.
own_frame = swap(whole, WAITS, "room.frame")
# 16: more than there is room for.
over = swap(whole, "< twattila::dlaa_bridge::RT_REFUSED) {", "< twattila::dlaa_bridge::RT_REFUSED * 2) {")
# The hits' materials' word not told (R-2987).
silent = swap(whole, "(no_materials ? twattila::dlaa_bridge::RT_ROOM_NO_MATERIALS : 0u)", "0u")
HEAD = """inline void %s(const auto& take, const auto& between, twattila::dlaa_bridge::Shared* shared, const twattila::dlaa_bridge::Shared& from, uint32_t version,
                   std::deque<twattila::dlaa_bridge::RtRefused>& refused_waiting, uint32_t& refused_written, bool no_materials) {
"""
names = (("Publish", whole), ("PublishCounted", counted), ("PublishOwnFrame", own_frame), ("PublishOver", over), ("PublishSilent", silent))
out.mkdir(parents=True, exist_ok=True)
(out / "publish_room.h").write_text("// Made by lines.py.\n" + "\n".join(HEAD % name + lines + "}\n" for name, lines in names), encoding="utf-8", newline="\n")
print("publish_room.h written")
