# Copyright (C) 2026 ArshiaTN
# SPDX-License-Identifier: MIT
"""The AO noise change's byte list (design D4 ao_noise, bar B6): every add-on shader the build compiles with fxc whose
includes reach a file under src changed since --base, compiled with the build's Release flags from this tree and from
--base. Each shader named by --change (its file name, or with folders before it where add-ons share a name) must differ,
every other one must be byte-equal; all the rest have the same sources in both. A dxc or 5_x shader that reaches a file
whose code changed (more than its comments) is not compared here, so it fails the list. The two lists of SHA-256 go to
--out (bytes.tsv).

  python -I -B bytes.py --out <scratch folder> [--base <commit>] [--change ao_bitmask.ps_5_0.hlsl,...]

--base: default the branch's merge base: of the main branches on origin, the one with the fewest commits since. On a main
branch itself that is HEAD: nothing is compared, which is no PASS (exit code 3): name the commit before the change.
--control (the must-fails, without --base and --change: this tree against itself, the control's change alone). filter: the
shipped filter's window one texel wider in this tree's copy (ao_denoise.hlsli); the gate has to name the filter's shaders and
no others. dxc: a file of the helper's dxc shaders counted as changed; the list must not pass."""
import argparse
import hashlib
import os
import re
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
INCLUDE = re.compile(r'^\s*#\s*include\s+"([^"]+)"', re.MULTILINE)
SHADER = re.compile(r"\.([pcv]s)_(\d)_(\d|x)\.hlsl$")
COMMENT = re.compile(r"/\*.*?\*/|//[^\n]*", re.DOTALL)
MAIN_BRANCHES = ("origin/old_1219", "origin/atn-mods", "origin/helper_ab_1201")
DXC_FILE = "src/games/twattila/dlaa_helper/rt_scene.hlsli"
FILTER_FILE = "src/games/twattila/ao_denoise.hlsli"


def git(*arguments):
    result = subprocess.run(["git", "-C", str(ROOT), *arguments], capture_output=True, check=True)
    return result.stdout


def merge_base():
    bases = []
    for branch in MAIN_BRANCHES:
        result = subprocess.run(["git", "-C", str(ROOT), "merge-base", "HEAD", branch], capture_output=True, text=True)
        if result.returncode == 0:
            base = result.stdout.strip()
            bases.append((int(git("rev-list", "--count", f"{base}..HEAD")), base, branch))
    if not bases:
        raise SystemExit("no main branch on origin shares a commit with this one: --base")
    _, base, branch = min(bases)
    print(f"base: {base[:9]}, the merge base with {branch}")
    return base


def graph(read, files):
    """Every file's includes, from `read` (path under ROOT -> text or None)."""
    includes = {}
    queue = list(files)
    while queue:
        path = queue.pop()
        if path in includes:
            continue
        text = read(path)
        names = INCLUDE.findall(text) if text is not None else []
        includes[path] = [os.path.normpath(os.path.join(os.path.dirname(path), name)).replace("\\", "/") for name in names]
        queue.extend(includes[path])
    return includes


def closure(includes, path):
    seen, queue = {path}, [path]
    while queue:
        for name in includes[queue.pop()]:
            if name not in seen:
                seen.add(name)
                queue.append(name)
    return seen


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--base", default="")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--change", default="")
    parser.add_argument("--fxc", type=Path, default=Path(r"D:\Dev\renodx\bin\fxc.exe"))
    parser.add_argument("--jobs", type=int, default=6)
    parser.add_argument("--control", choices=("filter", "dxc"))
    arguments = parser.parse_args()
    if arguments.control:
        arguments.base = "this tree"
        changed = {FILTER_FILE if arguments.control == "filter" else DXC_FILE}
        tree_files = [path.relative_to(ROOT).as_posix() for path in (ROOT / "src").rglob("*") if path.is_file()]
    else:
        arguments.base = arguments.base or merge_base()
        changed = set(git("diff", "--ignore-submodules=all", "--name-only", arguments.base, "--", "src").decode().split("\n"))
        changed |= set(git("ls-files", "--others", "--exclude-standard", "--", "src").decode().split("\n"))
        changed = {path for path in changed if path.endswith((".hlsl", ".hlsli", ".h"))}
        tree_files = git("ls-tree", "-r", "--name-only", arguments.base, "--", "src").decode().split("\n")
    # As Windows finds them: an include's letter case may differ from the file's.
    base_files = {path.lower(): path for path in tree_files}

    def read_tree(path):
        file = ROOT / path
        if not file.is_file():
            return None
        text = file.read_text(encoding="utf-8", errors="surrogateescape")
        if arguments.control == "filter" and path == FILTER_FILE:
            assert text.count("y <= 2; ++y") == 1
            text = text.replace("y <= 2; ++y", "y <= 3; ++y")
        return text

    def read_base(path):
        name = base_files.get(path.lower())
        if name is None:
            return None
        if name not in changed or arguments.control:
            return (ROOT / name).read_text(encoding="utf-8", errors="surrogateescape")
        return git("show", f"{arguments.base}:{name}").decode("utf-8", errors="surrogateescape")

    def code_lines(text):
        return None if text is None else [line.split() for line in COMMENT.sub(" ", text).splitlines() if line.strip()]

    recoded = {path for path in changed if code_lines(read_tree(path)) != code_lines(read_base(path))}
    if arguments.control == "dxc":
        recoded.add(DXC_FILE)

    games = ROOT / "src" / "games"
    shaders = [path.relative_to(ROOT).as_posix() for path in games.rglob("*.hlsl")
               if SHADER.search(path.name) and not path.parent.name.startswith(".")]
    tree = graph(read_tree, shaders)
    base = graph(read_base, [path for path in shaders if path.lower() in base_files])
    reached, uncompared, added = [], [], []
    for path in shaders:
        sides = closure(tree, path) | (closure(base, path) if path in base else set())
        if not sides & changed:
            continue
        if path not in base:
            added.append(path)
            continue
        stage, major, minor = SHADER.search(path).groups()
        if int(major) >= 6 or minor == "x":
            if sides & recoded:
                uncompared.append(path)
            continue
        reached.append((path, stage, major, minor))
    print(f"{len(shaders)} shaders in the add-ons; {len(changed)} files changed since {arguments.base}: {', '.join(sorted(changed))}")
    print(f"{len(reached)} fxc shaders reach them, {len(uncompared)} dxc / 5_x ones do, {len(added)} are new; the rest have the same sources")

    if arguments.out.exists():
        shutil.rmtree(arguments.out)
    for side, includes, read in (("tree", tree, read_tree), ("base", base, read_base)):
        for path in set().union(*(closure(includes, path) for path, *_ in reached)) if reached else ():
            text = read(path)
            if text is None:
                continue
            copy = arguments.out / side / path
            copy.parent.mkdir(parents=True, exist_ok=True)
            copy.write_bytes(text.encode("utf-8", errors="surrogateescape"))

    def compile_one(job):
        side, (path, stage, major, minor) = job
        out = arguments.out / f"{side}_cso" / (path.replace("/", "__") + ".cso")
        out.parent.mkdir(parents=True, exist_ok=True)
        flags = ["/D", f"__SHADER_TARGET_MAJOR={major}", "/D", f"__SHADER_TARGET_MINOR={minor}", "/DNDEBUG"]
        if int(major) < 5 or minor == "0":
            flags.append("/Gec")
        result = subprocess.run([str(arguments.fxc), str(arguments.out / side / path), "-T", f"{stage}_{major}_{minor}", *flags, "/nologo", "/O3",
                                 "/Qstrip_reflect", "-E", "main", "-Fo", str(out)], capture_output=True, text=True)
        if result.returncode != 0 or not out.is_file():
            return side, path, None, " ".join(line for line in (result.stdout + result.stderr).splitlines() if "error" in line)
        return side, path, hashlib.sha256(out.read_bytes()).hexdigest(), ""

    hashes, failed = {}, []
    with ThreadPoolExecutor(arguments.jobs) as pool:
        for side, path, value, error in pool.map(compile_one, [(side, unit) for unit in reached for side in ("base", "tree")]):
            hashes[(side, path)] = value
            if value is None:
                failed.append(f"{side} {path}: {error}")
    named = tuple(f"/{name}" for name in arguments.change.split(",") if name)
    differ = [path for path, *_ in reached if hashes[("tree", path)] != hashes[("base", path)]]
    unwanted = [path for path in differ if not path.endswith(named)]
    unchanged = [path for path, *_ in reached if path.endswith(named) and path not in differ]
    arguments.out.mkdir(parents=True, exist_ok=True)
    (arguments.out / "bytes.tsv").write_text("shader\tbase_sha256\ttree_sha256\n" + "".join(
        f"{path}\t{hashes[('base', path)]}\t{hashes[('tree', path)]}\n" for path, *_ in reached), encoding="utf-8")
    for line in failed:
        print(f"  compile FAIL {line}")
    for path in differ:
        print(f"  differs{' (wanted)' if path.endswith(named) else ''}: {path}")
    for path in unchanged:
        print(f"  FAIL wanted but byte-equal: {path}")
    if uncompared:
        print(f"  FAIL {len(uncompared)} dxc / 5_x shaders are not compared here: {', '.join(Path(path).name for path in uncompared[:4])}{', ...' if len(uncompared) > 4 else ''}")
    passed = not failed and not unwanted and not unchanged and not uncompared
    if arguments.control == "dxc":
        caught = bool(uncompared) and not passed and not failed and not unwanted
        print(f"{'PASS' if caught else 'FAIL'} CONTROL: a file of {len(uncompared)} dxc shaders counted as changed, the list {'passes' if passed else 'does not pass'}")
        return 0 if caught else 1
    if arguments.control:
        names = {Path(path).name for path in unwanted}
        caught = bool(unwanted) and names <= {"ao_denoise.ps_5_0.hlsl", "ao_denoise01.ps_5_0.hlsl"} and not failed
        print(f"{'PASS' if caught else 'FAIL'} CONTROL: the shipped filter's window changed, {len(unwanted)} shaders named")
        return 0 if caught else 1
    if passed and not reached and not added:
        print(f"NOTHING COMPARED: no shader reaches a file changed since {arguments.base}; name the commit before the change with --base")
        return 3
    print(f"{'PASS' if passed else 'FAIL'} byte list: {len(reached)} shaders compiled twice, {len(differ)} differ, {len(reached) - len(differ) - len(failed)} equal")
    return 0 if passed else 1


if __name__ == "__main__":
    sys.exit(main())
