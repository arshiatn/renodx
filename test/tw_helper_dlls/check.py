"""Does the helper load Windows' own libraries by their full place (R-2961)? Reads files only: no process, no card.
python -I check.py <main.cpp> <helper folder> [<more folders of vendor DLLs, the graphics driver's> ...]; exit 0 PASS, 1 FAIL,
2 not run. Not seen here: what Windows' own files delay-load by name (run.ps1 -Step card does).
A name Windows protects: the object folder \\KnownDlls (the registry's list and what those files import) and API sets."""
import ctypes, glob, mmap, os, re, struct, sys
from ctypes import wintypes as w

SYSTEM = os.path.join(os.environ["SystemRoot"], "System32")
# The Visual C++ runtime: none of Windows' own, found as before.
RUNTIME = {"msvcp140.dll", "vcruntime140.dll", "vcruntime140_1.dll", "vcomp140.dll"}
# Streamline's Vulkan half, delay-loaded, never called on D3D12.
NEVER_CALLED = {("sl.common.dll", "nvlowlatencyvk.dll")}
VENDOR = ("sl.*.dll", "nvngx_*.dll", "amd_fidelityfx_*.dll", "libxe*.dll", "omm-lib.dll", "GFSDK_Aftermath_Lib.x64.dll", "D3D12Core.dll", "D3D12/D3D12Core.dll")
# The same of a graphics driver (its folder lies in System32).
DRIVER = ("nvwgf2umx.dll", "nvldumdx.dll", "_nvngx.dll", "amdxc64.dll", "amdxx64.dll", "igd10um*.dll", "igd12um*.dll")


class Pe:
  def __init__(self, path):
    with open(path, "rb") as file:
      self.m = mmap.mmap(file.fileno(), 0, access=mmap.ACCESS_READ)
    pe = self.u("I", 60)[0]
    if self.u("H", pe + 24)[0] != 0x20B:
      raise ValueError(f"{path} is not a 64-bit file")
    self.sections = [self.u("IIII", pe + 24 + self.u("H", pe + 20)[0] + 40 * i + 8) for i in range(self.u("H", pe + 6)[0])]
    self.directory = lambda i: self.u("II", pe + 24 + 112 + 8 * i)

  def u(self, layout, offset):
    return struct.unpack_from("<" + layout, self.m, offset)

  def at(self, rva):
    return next(rva - va + raw for size, va, raw_size, raw in self.sections if va <= rva < va + max(size, raw_size))

  def text(self, rva):
    start = self.at(rva)
    return self.m[start:self.m.find(b"\0", start)].decode("latin1")

  def imports(self, delayed=False):
    """name of the DLL -> the functions taken by name"""
    found = {}
    rva = self.directory(13 if delayed else 1)[0]
    if rva == 0:
      return found
    offset, layout, name, table, step = (self.at(rva), "8I", 1, 4, 32) if delayed else (self.at(rva), "5I", 3, 0, 20)
    while (entry := self.u(layout, offset))[name] != 0:
      functions = found.setdefault(self.text(entry[name]).lower(), set())
      names = self.at(entry[table] or entry[4])
      while (value := self.u("Q", names)[0]) != 0:
        if not value >> 63:
          functions.add(self.text(value + 2))
        names += 8
      offset += step
    return found

  def forwards(self):
    """exported function -> the DLL it is forwarded to"""
    rva, size = self.directory(0)
    if rva == 0:
      return {}
    table = self.u("11I", self.at(rva))
    found = {}
    for i in range(table[6]):
      ordinal = self.u("H", self.at(table[9]) + 2 * i)[0]
      function = self.u("I", self.at(table[7]) + 4 * ordinal)[0]
      if rva <= function < rva + size:
        found[self.text(self.u("I", self.at(table[8]) + 4 * i)[0])] = self.text(function).rsplit(".", 1)[0].lower() + ".dll"
    return found

  def switch(self):
    rva = self.directory(10)[0]
    return self.u("H", self.at(rva) + 78)[0] if rva != 0 and self.u("I", self.at(rva))[0] >= 80 else 0


def known_dlls():
  nt = ctypes.WinDLL("ntdll")

  class Name(ctypes.Structure):
    _fields_ = [("length", w.USHORT), ("size", w.USHORT), ("text", w.LPWSTR)]

  class Attributes(ctypes.Structure):
    _fields_ = [("length", w.ULONG), ("root", w.HANDLE), ("name", ctypes.POINTER(Name)), ("flags", w.ULONG), ("a", ctypes.c_void_p), ("b", ctypes.c_void_p)]

  folder = "\\KnownDlls"
  name = Name(len(folder) * 2, len(folder) * 2 + 2, folder)
  attributes = Attributes(ctypes.sizeof(Attributes), None, ctypes.pointer(name), 0x40, None, None)
  handle, context, got, found = w.HANDLE(), w.ULONG(0), w.ULONG(0), set()
  if nt.NtOpenDirectoryObject(ctypes.byref(handle), 1, ctypes.byref(attributes)) != 0:
    raise OSError("\\KnownDlls not readable")
  buffer = ctypes.create_string_buffer(1 << 16)
  while nt.NtQueryDirectoryObject(handle, buffer, len(buffer), True, not found, ctypes.byref(context), ctypes.byref(got)) == 0:
    found.add(ctypes.cast(buffer, ctypes.POINTER(Name))[0].text.lower())
  nt.NtClose(handle)
  return found


def main():
  source = open(sys.argv[1], encoding="utf-8").read()
  loop = re.search(r"for \(const wchar_t\* library : \{(.*?)\}\)[\s{]*LoadLibraryExW\(library, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32\)", source, re.S)
  if loop is None:
    print("NOT RUN: main.cpp's list of Windows' DLLs not found")
    return 2
  first = [name.lower() for name in re.findall(r'L"([^"]+)"', loop.group(1))]
  known = known_dlls()
  safe = lambda name: name in known or name.startswith(("api-ms-", "ext-ms-")) or name in first
  windows = {}
  forwards = lambda name: windows.setdefault(name, Pe(os.path.join(SYSTEM, name)).forwards())
  faults = []
  helper = Pe(os.path.join(sys.argv[2], "renodx-tw-dlaa64.exe"))
  if helper.switch() != 0x800:
    faults.append(f"the helper's DependentLoadFlags is {helper.switch():#x}, not 0x800")
  # Its own imports are resolved before its first line: the switch finds the file, but not the file a function is forwarded to.
  for name, functions in helper.imports().items():
    if name in known or name.startswith(("api-ms-", "ext-ms-")):
      continue
    for function in sorted(functions):
      target = forwards(name).get(function)
      if target is not None and target not in known and not target.startswith(("api-ms-", "ext-ms-")):
        faults.append(f"the helper imports {name}'s {function}, which is {target}'s: not by its full place")
  for name in helper.imports(True):
    if name not in first:
      faults.append(f"the helper delay-loads {name}, which its first lines do not load")
  for name in first:
    for target in sorted(set(forwards(name).values())):
      if not safe(target):
        faults.append(f"{name} forwards to {target}, which the helper's first lines do not load")
  files = sorted({os.path.abspath(path) for folder in sys.argv[2:] for pattern in (DRIVER if os.path.normcase(os.path.abspath(folder)).startswith(os.path.normcase(SYSTEM)) else VENDOR) for path in glob.glob(os.path.join(glob.escape(folder), pattern))})
  for path in files:
    dll, file = Pe(path), os.path.basename(path)
    for name in sorted(set(dll.imports()) | set(dll.imports(True))):
      if not safe(name) and name not in RUNTIME and (file.lower(), name) not in NEVER_CALLED:
        faults.append(f"{file} imports {name}, which the helper's first lines do not load")
  print(f"{len(first)} names loaded first, {len(known)} protected by Windows, {len(files)} vendor DLLs: {' '.join(os.path.basename(path) for path in files)}")
  for fault in faults:
    print("FAIL:", fault)
  if not files:
    print("NOT RUN: no vendor DLL in the folders")
    return 2
  print("VERDICT", "FAIL" if faults else "PASS")
  return 1 if faults else 0


sys.exit(main())
