"""Where a crashed helper's DLLs came from (R-2961): the module list of its small dump. No process, no card.
python -I modules.py <renodx-tw-dlaa64.dmp> <the helper's folder> <name> [<name> ...]: the names whose copies lie in that
folder. Each must be in the dump, from Windows' folder; exit 0 PASS, 1 FAIL, 2 not run."""
import os, struct, sys

dump = open(sys.argv[1], "rb").read()
if len(dump) < 32 or dump[:4] != b"MDMP":
  print("NOT RUN: no dump")
  sys.exit(2)
count, directory = struct.unpack_from("<II", dump, 8)
modules = []
for i in range(count):
  kind, _, at = struct.unpack_from("<III", dump, directory + 12 * i)
  if kind == 4:  # ModuleListStream
    for j in range(struct.unpack_from("<I", dump, at)[0]):
      name = struct.unpack_from("<I", dump, at + 4 + 108 * j + 20)[0]
      modules.append(dump[name + 4:name + 4 + struct.unpack_from("<I", dump, name)[0]].decode("utf-16-le"))
system = os.path.normcase(os.path.join(os.environ["SystemRoot"], "System32"))
folder = os.path.normcase(os.path.abspath(sys.argv[2]))
failed = False
for name in sys.argv[3:]:
  if not os.path.isfile(os.path.join(folder, name)):
    print(f"NOT RUN: no copy of {name} in {folder}")
    sys.exit(2)
  places = {os.path.dirname(os.path.normcase(path)) for path in modules if os.path.basename(path).lower() == name.lower()}
  wrong = places != {system}
  failed |= wrong
  print(f"{'FAIL' if wrong else 'ok'}: {name} {'from ' + ', '.join(sorted(places)) if places else 'not loaded'}")
print(f"{len(modules)} modules. VERDICT {'FAIL' if failed else 'PASS'}")
sys.exit(1 if failed else 0)
