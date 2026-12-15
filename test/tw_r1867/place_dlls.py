"""Put runtime DLLs into a run folder as NTFS hard links to the read-only masters of the 12-15 vendor DLL dedupe
(testbin\\scratch\\disk_1215\\hardlink\\journal.tsv; memory reference_vendor_dll_hardlinks.md) instead of copies.

Usage: python -I place_dlls.py <run folder> <dll> [<dll> ...]
Each DLL: a master of the same volume, size and sha256, still read-only and under 1000 links, gets a link of the DLL's
name in the run folder (kept when that name already is one of it); without one (another volume, a DLL no dedupe saw) the
DLL is copied (kept when the file there has its bytes). A file there of other bytes goes first; when it was a link of a
master, that master's read-only flag (shared by every link) is set again after it.
"""
import csv
import hashlib
import os
import shutil
import stat
import sys

JOURNAL = r"C:\Users\arshi\.claude\projects\D--Dev-renodx\tools\tw\testbin\scratch\disk_1215\hardlink\journal.tsv"


def volume(path):
    return os.path.splitdrive(os.path.abspath(path))[0].upper()


def content(path):
    data = open(path, "rb").read()
    return len(data), hashlib.sha256(data).hexdigest()


masters = {}
for row in csv.DictReader(open(JOURNAL, encoding="utf-8"), delimiter="\t"):
    masters.setdefault((volume(row["master"]), int(row["size"]), row["sha256"].lower()), set()).add(row["master"])


def master_of(vol, size_sha):
    usable = [m for m in sorted(masters.get((vol, *size_sha), ())) if os.path.exists(m) and not os.access(m, os.W_OK) and os.stat(m).st_nlink < 1000]
    return usable[0] if usable else None


folder = sys.argv[1]
for dll in sys.argv[2:]:
    target = os.path.join(folder, os.path.basename(dll))
    wanted = content(dll)
    master = master_of(volume(target), wanted)
    if os.path.exists(target):
        if os.path.samefile(target, master) if master else content(target) == wanted:
            print(f"kept   {target}")
            continue
        old_master = master_of(volume(target), content(target)) if os.stat(target).st_nlink > 1 else None
        os.chmod(target, stat.S_IWRITE | stat.S_IREAD)
        os.remove(target)
        if old_master:
            os.chmod(old_master, stat.S_IREAD)
    if master:
        os.link(master, target)
        print(f"linked {target} -> {master}")
    else:
        shutil.copyfile(dll, target)
        print(f"copied {target} (no read-only master on {volume(target)})")
