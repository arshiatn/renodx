"""The lines that carry the number of GPU resets which took ray tracing's device from one helper to the next, cut out of
dlaa_helper/main.cpp (the count, its two uses, the end for a fresh helper) and dlaa_bridge.hpp (kept and handed on) for tests.cpp:
once whole, then once for each planted fault. A line that is not there once: an error.
lines.py <repository> <out folder>: writes losses.h."""
import pathlib
import sys

repo, out = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])


def source(name):
    return (repo / "src/games/twattila" / name).read_text(encoding="utf-8").replace("\r\n", "\n")


def cut(text, first, last):
    if text.count(first) != 1:
        sys.exit(f"{text.count(first)} times: {first}")
    start = text.index(first)
    if last not in text[start:]:
        sys.exit(f"no end: {last}")
    return text[start:text.index(last, start) + len(last)]


def swap(text, old, new):
    if text.count(old) != 1:
        sys.exit(f"{text.count(old)} times: {old}")
    return text.replace(old, new)


helper, bridge = source("dlaa_helper/main.cpp"), source("dlaa_bridge.hpp")
COUNT = cut(helper, "  const bool losses_kept = ", "\n  };\n")
OFF = cut(helper, "  const auto scene_off = [&] {", "};\n")
REPLACED = cut(helper, "    count_scene_loss();\n    ReShadeLogMessage(", ";\n  };\n").removesuffix("  };\n")
END = cut(helper, "  const auto end_for_fresh_helper = [&](const char* whose) {\n", "\n  };\n")
KEEP = cut(bridge, "    if (const uint32_t losses = bridge.shared->rt_losses;", "\n    }\n")
GIVE = cut(bridge, "  if (std::array<wchar_t, 12> losses = {};", "\n  }\n")

WHOLE = f"""
inline void Keep() {{
  using namespace twattila::dlaa_bridge;
  using namespace twattila::dlaa_bridge::internal;
{KEEP}}}
inline void Give() {{
  using namespace twattila::dlaa_bridge;
  using namespace twattila::dlaa_bridge::internal;
{GIVE}}}
// One helper's life: `next` the resets it meets, `look` at what ray tracing does after each.
inline void Helper(twattila::dlaa_bridge::Shared* shared, uint32_t version, const auto& next, const auto& look) {{
  struct Scene {{
    bool removed = false;
    [[nodiscard]] bool Removed() const {{ return removed; }}
  }};
  const auto scene = std::make_unique<Scene>();
  const uint32_t restarts = 0;
  const uint32_t scene_failures = 0;
  const uint32_t scene_stalls = 0;
  bool ended = false;
  const auto log_removed_devices = [] {{}};
  const auto LogWithTime = [](const char*) {{}};
  const auto ReShadeLogMessage = [](void*, int, const char*) {{}};
{COUNT}{OFF}  const auto replace_lost_scene = [&] {{
{REPLACED}    scene->removed = false;
  }};
{END}  look(scene_losses, scene_off());
  for (Reset reset = next(); reset != Reset::NONE; reset = next()) {{
    scene->removed = reset != Reset::STREAMLINE;
    if (reset == Reset::RAYS || reset == Reset::GAME) replace_lost_scene();
    if (reset == Reset::GAME) return;  // the add-on ends it
    if (reset != Reset::RAYS) end_for_fresh_helper("a test's");
    if (ended) return;
    look(scene_losses, scene_off());
  }}
}}
"""
FAULTS = (
    ("a fresh helper begins from none (before the cure)", "(losses_kept ? shared->rt_losses : 0u)", "0u"),
    ("the end does not count the device that went with the others", "    if (scene->Removed()) {\n      count_scene_loss();\n    }\n", ""),
    ("the helper does not tell its count", "    if (losses_kept) {\n      shared->rt_losses = scene_losses;\n    }\n", ""),
    ("the add-on does not keep it", "      SetEnvironmentVariableW(RayLossesName().c_str(), std::to_wstring(losses).c_str());\n", ""),
    ("the add-on does not hand it on", "    bridge.shared->rt_losses = std::wcstoul(losses.data(), nullptr, 10);\n", ""),
    ("every fresh helper counted as a loss", "    if (scene->Removed()) {\n      count_scene_loss();\n    }\n", "    count_scene_loss();\n"),
    ("the word written into an older add-on's block", "  const bool losses_kept = version >= twattila::dlaa_bridge::MOVING_VERSION;\n", "  const bool losses_kept = true;\n"),
)
names = [("whole", "", WHOLE)] + [(f"fault_{number}", what, swap(WHOLE, old, new)) for number, (what, old, new) in enumerate(FAULTS, 1)]
out.mkdir(parents=True, exist_ok=True)
text = "// Made by lines.py.\n#define TerminateProcess(process, code) (ended = true)\n"
text += "".join(f"namespace {name} {{{body}}}  // namespace {name}\n" for name, _, body in names)
text += "#undef TerminateProcess\n#define FAULTS(X) " + " ".join(f'X({name}, "{what}")' for name, what, _ in names[1:]) + "\n"
(out / "losses.h").write_text(text, encoding="utf-8", newline="\n")
print(f"losses.h written, {len(FAULTS)} faults")
