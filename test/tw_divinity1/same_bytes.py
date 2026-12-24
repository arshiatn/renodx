# A change of a shared shader file must leave every other game's compiled shaders as they are: each shader that reaches one of
# FILES through its #includes, compiled from two source trees with the build's flags, byte for byte.
#   python -I same_bytes.py <fxc.exe> <tree before> <tree after> <work folder> [part of a path: only these]
# Its own check: with --fault the first shader gets a changed constant and must differ.
import concurrent.futures, os, re, subprocess, sys

FILES = ("twattila/psycho35.hlsli", "twattila/swap_chain_proxy.hlsli", "rysesonofrome/uncharted2extended.hlsli")
OWN = "divinityoriginalsinenhanced"
INCLUDE = re.compile(r'^\s*#\s*include\s+"([^"]+)"', re.M)


def includes(path, known):
    path = os.path.normcase(os.path.normpath(path))
    if path not in known:
        known[path] = set()
        if os.path.isfile(path):
            text = open(path, encoding="utf8", errors="replace").read()
            for name in INCLUDE.findall(text):
                inner = os.path.normcase(os.path.normpath(os.path.join(os.path.dirname(path), name)))
                known[path] |= {inner} | includes(inner, known)
    return known[path]


def compile_shader(fxc, tree, name, target, out):
    source = os.path.join(tree, "src", "games", name)
    major, minor = target[3], target[5]
    if minor == "x":
        minor, target = "0", target[:5] + "0"
    run = subprocess.run([fxc, source, "/T", target, "/D", "__SHADER_TARGET_MAJOR=" + major, "/D", "__SHADER_TARGET_MINOR=" + minor,
                          "/DNDEBUG", "/Gec", "/nologo", "/O3", "/Qstrip_reflect", "/E", "main", "/Fo", out],
                         stdin=subprocess.DEVNULL, capture_output=True, text=True)
    return open(out, "rb").read() if run.returncode == 0 else None


def main():
    fault = "--fault" in sys.argv
    fxc, before, after, work, *only = [a for a in sys.argv[1:] if a != "--fault"]
    games = os.path.join(after, "src", "games")
    wanted = {os.path.normcase(os.path.normpath(os.path.join(games, f))) for f in FILES}
    known, shaders = {}, []
    for folder, _, names in os.walk(games):
        for name in names:
            found = re.search(r"\.([pvc]s_\d_[\dx])\.hlsl$", name)
            path = os.path.join(folder, name)
            short = os.path.relpath(path, games).replace("\\", "/")
            if found and not short.startswith(OWN) and includes(path, known) & wanted and (not only or only[0] in short):
                shaders.append((short, found.group(1)))
    os.makedirs(work, exist_ok=True)
    print(len(shaders), "shaders of", len({s.split("/")[0] for s, _ in shaders}), "games reach the shared files", flush=True)

    def compare(item):
        index, (name, target) = item
        a = compile_shader(fxc, before, name, target, os.path.join(work, f"{index}_a.cso"))
        b = compile_shader(fxc, after, name, target, os.path.join(work, f"{index}_b.cso"))
        if fault and index == 0 and b:
            b = b[:-1] + bytes([b[-1] ^ 1])
        return name, ("no compile" if a is None or b is None else "same" if a == b else "DIFFERENT")

    results = []
    with concurrent.futures.ThreadPoolExecutor(6) as pool:
        for name, result in pool.map(compare, enumerate(shaders)):
            results.append(result)
            if result != "same":
                print(result, name, flush=True)
    good = results.count("same") == len(results) and len(results) > 0
    print(results.count("same"), "of", len(results), "the same bytes.", "PASS" if good else "FAIL")
    return 0 if good else 1


sys.exit(main())
