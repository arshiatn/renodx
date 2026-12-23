# layout.py <repo root> <output folder>: layout.cpp against dlaa_bridge.h in both builds (no code made, about 5 s), then against a
# copy of the header with each planted fault, which must not compile. Exit 0 PASS, 1 FAIL, 2 INVALID (a fault not planted).
import pathlib
import re
import subprocess
import sys

CLANG = "C:/Program Files/LLVM/bin/clang-cl.exe"
TARGETS = ("i686-pc-windows-msvc", "x86_64-pc-windows-msvc")
FAULTS = [
  ("v65's block read as v46's", "  if (version >= 65) return sizeof(Shared);\n", ""),
  ("v46's block read as v43's", "  if (version >= 46) return offsetof(Shared, fg_world);  // v64: no bytes\n", ""),
  ("v43's block read as v42's", "  if (version >= 43) return offsetof(Shared, rt_light_total);  // v44, v45: no bytes\n", ""),
  ("v42's block read as v43's", "return offsetof(Shared, rt_eye);  // v42", "return sizeof(Shared);  // v42"),
  ("a field before the block's end", "  float rt_eye[4] = {};\n", "  uint32_t rt_new[2] = {};\n  float rt_eye[4] = {};\n"),
  ("a field after it without a version", "  float fg_world[4] = {};  // xyz, w 0 (the block ends on 8 bytes)\n", "  float fg_world[4] = {};\n  uint64_t rt_new = 0;\n"),
  ("padding before the handle", "  float rt_jitter[4] = {};\n", "  float rt_jitter[3] = {};\n"),
]


def compiles(root, include, target):
  result = subprocess.run([CLANG, f"--target={target}", "/nologo", "/std:c++20", "/W3", "/DNOMINMAX", "-fsyntax-only", "/I", str(include),
                           str(root / "test/tw_bridge_bits/layout.cpp")], capture_output=True, text=True)
  return result.returncode == 0, (result.stdout + result.stderr).strip()


def main(root, out):
  header = root / "src/games/twattila"
  failed = False
  for target in TARGETS:
    good, text = compiles(root, header, target)
    print(f"{'PASS' if good else 'FAIL'}: the layout, {target}")
    if not good:
      print(text[:2000])
      failed = True
  source = (header / "dlaa_bridge.h").read_text(encoding="utf-8")
  # The number moves with each merge: read here. In the copies the poses' version is lowered too, or its own assertion answers for the block's.
  version = re.search(r"^constexpr uint32_t VERSION = \d+;", source, re.M).group()
  source = re.sub(r"^(constexpr uint32_t RT_SET_POSES_VERSION) = \d+;", r"\1 = 45;", source, flags=re.M)
  faults = [*FAULTS, ("the fields without their version", version, "constexpr uint32_t VERSION = 45;")]
  for index, (name, old, new) in enumerate(faults):
    if source.count(old) != 1:
      print(f"INVALID: {name}: its text is there {source.count(old)} times")
      return 2
    include = out / f"fault_{index}"
    include.mkdir(parents=True, exist_ok=True)
    (include / "dlaa_bridge.h").write_text(source.replace(old, new), encoding="utf-8")
    for target in TARGETS:
      good, text = compiles(root, include, target)
      said = next((line.split("error: ", 1)[1] for line in text.splitlines() if "error: " in line and "static assertion" in line), None)
      if good or said is None:
        print(f"FAIL: planted {name}, {target}: {'compiles' if good else text[:500]}")
        failed = True
      else:
        print(f"  planted {name}, {target}: refused ({said[:110]})")
  print("FAIL" if failed else "PASS")
  return 1 if failed else 0


if __name__ == "__main__":
  sys.exit(main(pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])))
