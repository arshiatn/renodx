"""Put runtime files (the harness and helper exes, the runtime DLLs) into a run folder: the DLLs as NTFS hard links to the
read-only masters of the 12-15 vendor DLL dedupe (testbin\\scratch\\disk_1215\\hardlink\\journal.tsv; memory
reference_vendor_dll_hardlinks.md), everything else as copies.

Usage: python -I place_dlls.py <run folder> <file> [<file> ...]
Each file: a master of the same volume, size and sha256, still read-only and under 1000 links, gets a link of the file's
name in the run folder; without one (another volume, a file no dedupe saw) the file is copied. A name that already is any
master of those bytes (or, without a master, a plain file of those bytes) is kept. A name holding other bytes goes first:
when it is a link, the master it links to (found by samefile among the journal's masters of its bytes) gets its read-only
flag back in a finally, also when the delete fails. A link to bytes the journal does not know is left alone (exit 1): its
read-only flag, shared by every link of it, could not be set again after the delete.

Never stage such a folder with PowerShell's Copy-Item -Force: on a read-only hard link it clears the shared flag and writes
the new bytes THROUGH the link into the master and every other link of it (PS 5.1, R-1867 round 2 review SHOULD 3).
Without -Force it fails. This script only ever copies onto a name it has just removed or that did not exist.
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


def masters_of(vol, size_sha):
    return [m for m in sorted(masters.get((vol, *size_sha), ())) if os.path.exists(m)]


folder = sys.argv[1]
for source in sys.argv[2:]:
    target = os.path.join(folder, os.path.basename(source))
    wanted = content(source)
    candidates = masters_of(volume(target), wanted)
    usable = [m for m in candidates if not os.access(m, os.W_OK) and os.stat(m).st_nlink < 1000]
    if os.path.exists(target):
        if any(os.path.samefile(target, m) for m in candidates) or (not usable and os.stat(target).st_nlink == 1 and content(target) == wanted):
            print(f"kept   {target}")
            continue
        linked = None
        if os.stat(target).st_nlink > 1:
            linked = next((m for m in masters_of(volume(target), content(target)) if os.path.samefile(target, m)), None)
            if linked is None:
                sys.exit(f"{target} is a hard link to bytes the journal does not know: not touched (stage into a new folder)")
        try:
            os.chmod(target, stat.S_IWRITE | stat.S_IREAD)
            os.remove(target)
        finally:
            if linked:
                os.chmod(linked, stat.S_IREAD)
    if usable:
        os.link(usable[0], target)
        print(f"linked {target} -> {usable[0]}")
    else:
        shutil.copyfile(source, target)
        print(f"copied {target} (no usable read-only master on {volume(target)})")
