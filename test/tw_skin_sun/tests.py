# tests.py <repo root> <output folder>: tests.cpp (no card, some seconds each) with rt_skin_point.hlsli, then with each planted fault in a
# copy of it, which must fail. Exit 0 PASS, 1 FAIL, 2 INVALID (a fault not planted, or it does not compile).
import pathlib
import subprocess
import sys

CLANG = "C:/Program Files/LLVM/bin/clang-cl.exe"
FAULTS = [
  ("the weight cut at 1", "drawn.weight = density / whole;", "drawn.weight = min(density / whole, 1.f);"),
  ("no weight", "drawn.weight = density / whole;", "drawn.weight = 1.f;"),
  ("one colour's reach for all", "float3(0.004f, 0.0012f, 0.0004f)", "float3(0.0012f, 0.0012f, 0.0012f)"),
  ("the two exponentials 3 : 1", "(u.y < 0.25f) ? -log(1.f - u.y * 4.f) : (-3.f * log(1.f - (u.y - 0.25f) / 0.75f))",
   "(u.y < 0.75f) ? -log(1.f - u.y / 0.75f) : (-3.f * log(1.f - (u.y - 0.75f) * 4.f))"),
  ("the colour itself as the reflectance", "max(0.88f * (1.f - absorbed) / (1.f + 1.5535f * absorbed), 0.f)", "colour"),
]


def run(root, folder):
  built = subprocess.run([CLANG, "--target=x86_64-pc-windows-msvc", "/nologo", "/std:c++20", "/EHsc", "/O2", "/MT", "/DNOMINMAX", "/I", str(folder),
                          str(root / "test/tw_skin_sun/tests.cpp"), f"/Fo{folder}/", f"/Fe{folder / 'skin_sun.exe'}"], capture_output=True, text=True)
  if built.returncode != 0:
    print((built.stdout + built.stderr)[:3000])
    return None
  return subprocess.run([str(folder / "skin_sun.exe")], capture_output=True, text=True)


def main(root, out):
  text = (root / "src/games/twattila/dlaa_helper/rt_skin_point.hlsli").read_text(encoding="utf-8")
  failed = False
  for index, (name, old, new) in enumerate([("the file", "", ""), *FAULTS]):
    if old and text.count(old) != 1:
      print(f"INVALID: {name}: its text is there {text.count(old)} times")
      return 2
    folder = out / f"fault_{index}"
    folder.mkdir(parents=True, exist_ok=True)
    (folder / "rt_skin_point.hlsli").write_text(text.replace(old, new) if old else text, encoding="utf-8")
    result = run(root, folder)
    if result is None:
      print(f"INVALID: {name}: does not compile")
      return 2
    wrong = [line for line in result.stdout.splitlines() if line.startswith("FAIL")]
    if not old:
      print(result.stdout)
      failed = result.returncode != 0
    elif result.returncode == 1 and wrong:
      print(f"  planted {name}: caught {len(wrong)} times ({wrong[0]})")
    else:
      print(f"FAIL: planted {name}: exit {result.returncode}")
      failed = True
  print("FAIL" if failed else "PASS")
  return 1 if failed else 0


if __name__ == "__main__":
  sys.exit(main(pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2])))
