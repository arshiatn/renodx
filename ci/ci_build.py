"""The steps of the ci_builds workflow: plan, wanted, tools, externals, build. Results are lines that start with "CI|".

A step always exits 0, so that a red build is text and not a failed run: whoever asked reads the RESULT or BROKEN line."""
import concurrent.futures
import glob
import hashlib
import json
import os
import re
import shutil
import subprocess
import sys
import time
import traceback
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.getcwd()
SRC = os.path.join(ROOT, 'src')
TOOLS = os.path.join(ROOT, 'tools')
VSWHERE = r'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe'
KIT = r'C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64'
# The presets' names, build folders and vcvarsall words.
TOOLSET = '14.44'  # Visual Studio 2022's compiler libraries, as in the presets (v143)
ARCHES = {'x64': ('build', 'x64', '.addon64'), 'x86': ('build32', 'amd64_x86', '.addon32')}
ERROR = re.compile(r'(\berror\b\s*(:|[A-Z]+\d+)|^FAILED:|CMake Error|ninja: error)')
WARNING = re.compile(r'\bwarning\b\s*(:|[A-Z]+\d+)')


def say(*fields):
    print('CI|' + '|'.join(str(f) for f in fields), flush=True)


def sha256(path):
    with open(path, 'rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()


def request():
    with open(os.path.join(HERE, 'request.json'), encoding='utf-8') as f:
        r = json.load(f)
    if not re.fullmatch(r'[0-9a-f]{40}', r['commit']) or not re.fullmatch(r'[0-9]{1,11}', str(r['epoch'])):
        sys.exit('bad commit or epoch in request.json')
    for plant in r.get('plants', []):
        if not re.fullmatch(r'(src|test|cmake)/[\w./-]+', plant['file']) or '..' in plant['file']:
            sys.exit('bad planted fault in request.json')
    if not all(re.fullmatch(r'[a-z0-9_]+', row) for row in r.get('rows', [])):
        sys.exit('bad row in request.json')
    for job in r['jobs']:
        if not re.fullmatch(r'[a-z0-9][a-z0-9_-]*', job['target']) or job['arch'] not in ARCHES:
            sys.exit('bad job in request.json')
    return r


def plan():
    r = request()
    with open(os.environ['GITHUB_OUTPUT'], 'a', encoding='utf-8') as f:
        f.write(f"commit={r['commit']}\nmatrix={json.dumps([{'target': j['target'], 'arch': j['arch']} for j in r['jobs']])}\n")
    say('REQUEST', r['commit'], len(r['jobs']))


def wanted():
    """Is this request still wanted? The branch's newest dropped.txt names the ones that are not."""
    git = ('git', '-C', os.path.join(ROOT, 'ci'))
    subprocess.run([*git, 'fetch', '-q', '--depth', '1', 'origin', 'ci_builds'], check=True)
    if os.environ['GITHUB_SHA'] in subprocess.run([*git, 'show', 'FETCH_HEAD:ci/dropped.txt'], check=True, capture_output=True, text=True).stdout:
        raise SystemExit('dropped by the one who asked')
    with open(os.environ['GITHUB_OUTPUT'], 'a', encoding='utf-8') as f:
        f.write('go=yes\n')


def tools():
    """Downloads the pinned tools into tools/<name>, unless the cache already brought them."""
    done = os.path.join(TOOLS, 'done')
    if os.path.exists(done):
        say('TOOLS', 'cache')
        return
    shutil.rmtree(TOOLS, ignore_errors=True)
    with open(os.path.join(HERE, 'tools.json'), encoding='utf-8') as f:
        wanted = json.load(f)

    def get(name, tool):
        pack = os.path.join(ROOT, 'packs', name + os.path.splitext(tool['url'])[1])
        os.makedirs(os.path.dirname(pack), exist_ok=True)
        urllib.request.urlretrieve(tool['url'], pack)
        if sha256(pack) != tool['sha256']:
            raise SystemExit(f'{name}: the download has another hash')
        whole = os.path.join(ROOT, 'packs', name)
        subprocess.run([r'C:\Program Files\7-Zip\7z.exe', 'x', '-y', '-bso0', '-bsp0', '-o' + whole, pack], check=True)
        base = os.path.join(whole, tool.get('strip', ''))
        for pattern in tool['keep']:
            found = glob.glob(os.path.join(base, pattern))
            if not found:
                raise SystemExit(f'{name}: {pattern} is missing')
            for path in found:
                to = os.path.join(TOOLS, name, os.path.relpath(path, base))
                os.makedirs(os.path.dirname(to), exist_ok=True)
                shutil.move(path, to)

    with concurrent.futures.ThreadPoolExecutor() as pool:
        for job in [pool.submit(get, *item) for item in wanted.items()]:
            job.result()
    shutil.rmtree(os.path.join(ROOT, 'packs'))
    with open(done, 'w') as f:
        f.write('1')
    say('TOOLS', 'download')


def externals():
    """The commit's submodules under external/, one commit deep; of the largest one only its headers."""
    start = time.time()

    def git(*args, cwd=SRC):
        return subprocess.run(['git', '-C', cwd, *args], check=True, capture_output=True, text=True).stdout

    urls = {}
    for line in git('config', '-f', '.gitmodules', '--get-regexp', r'^submodule\..*\.(path|url)$').splitlines():
        key, value = line.split(' ', 1)
        name, field = key.rsplit('.', 1)
        urls.setdefault(name, {})[field] = value
    urls = {m['path']: m['url'] for m in urls.values()}

    def get(path, commit):
        folder = os.path.join(SRC, path)
        if not urls[path].startswith('https://github.com/'):
            raise SystemExit(f'{path}: not on GitHub')
        for attempt in range(3):
            try:
                os.makedirs(folder, exist_ok=True)
                git('init', '-q', cwd=folder)
                for key, value in (('url', urls[path]), ('promisor', 'true'), ('partialclonefilter', 'blob:none')):
                    git('config', 'remote.origin.' + key, value, cwd=folder)
                if path == 'external/DLSS':
                    git('sparse-checkout', 'set', 'include', cwd=folder)
                git('fetch', '-q', '--depth', '1', '--filter=blob:none', 'origin', commit, cwd=folder)
                git('checkout', '-q', '--detach', commit, cwd=folder)
                if os.path.exists(os.path.join(folder, '.gitmodules')):
                    git('submodule', 'update', '--init', '--depth', '1', '--jobs', '4', cwd=folder)
                return
            except subprocess.CalledProcessError as e:
                print(path, 'attempt', attempt + 1, e.stderr[-600:], flush=True)
                time.sleep(10 * (attempt + 1))
        raise SystemExit(f'{path}: not fetched')

    entries = [line.split() for line in git('ls-tree', 'HEAD', 'external/').splitlines()]
    with concurrent.futures.ThreadPoolExecutor() as pool:
        for job in [pool.submit(get, e[3], e[2]) for e in entries if e[1] == 'commit']:
            job.result()
    say('TIME', 'externals', round(time.time() - start))


def test_rows(arch):
    """tests.json's rows of this architecture that the commit has and the request asks for."""
    with open(os.path.join(HERE, 'tests.json'), encoding='utf-8') as f:
        rows = [r for r in json.load(f) if arch in r.get('arch', ['x64']) and os.path.exists(os.path.join(SRC, 'test', r['run']))]
    names = request().get('rows')
    for name in set(names or ()) - {r['name'] for r in rows}:
        say('ERROR', name, 'no such row in tests.json or in this commit for', arch)
    return [r for r in rows if not names or r['name'] in names]


def build():
    target, arch = os.environ['CI_TARGET'], os.environ['CI_ARCH']
    folder, vcvars, suffix = ARCHES[arch]
    r = request()
    if {'target': target, 'arch': arch} not in [{'target': j['target'], 'arch': j['arch']} for j in r['jobs']]:
        sys.exit('this job is not in request.json')

    for plant in r.get('plants', []):  # a planted fault: the row that reads this file has to become red
        path = os.path.join(SRC, plant['file'])
        with open(path, encoding='utf-8', newline='') as f:
            text = f.read()
        if text.count(plant['old']) != 1:
            sys.exit(f"planted fault: its text stands {text.count(plant['old'])} times in {plant['file']}")
        with open(path, 'w', encoding='utf-8', newline='') as f:
            f.write(text.replace(plant['old'], plant['new']))
        say('PLANTED', plant['file'])

    # The Visual Studio environment (headers, libraries, rc), then the pinned tools in front of it.
    vs = subprocess.run([VSWHERE, '-latest', '-products', '*', '-property', 'installationPath'], check=True, capture_output=True, text=True).stdout.strip()
    bat = os.path.join(vs, 'VC', 'Auxiliary', 'Build', 'vcvarsall.bat')
    env = dict(line.split('=', 1) for line in subprocess.run(f'cmd /s /c ""{bat}" {vcvars} -vcvars_ver={TOOLSET} >nul && set"', check=True, capture_output=True, text=True).stdout.splitlines() if '=' in line)
    path_key = next(k for k in env if k.upper() == 'PATH')
    env[path_key] = os.pathsep.join([os.path.join(TOOLS, 'llvm', 'bin'), os.path.join(TOOLS, 'cmake', 'bin'), os.path.join(TOOLS, 'ninja'), env[path_key]])
    env['SOURCE_DATE_EPOCH'] = str(r['epoch'])

    # The shader compilers go to the folder CMakeLists.txt looks in first. fxc.exe goes there without the SDK's
    # d3dcompiler_47.dll, so it takes the system's.
    bin_folder = os.path.join(SRC, 'bin')
    for name in ('dxc', 'slang'):
        shutil.copytree(os.path.join(TOOLS, name), bin_folder, dirs_exist_ok=True)
    shutil.copy2(os.path.join(KIT, 'fxc.exe'), bin_folder)
    for path in (os.path.join(TOOLS, 'llvm', 'bin', 'clang-cl.exe'), os.path.join(bin_folder, 'dxcompiler.dll'), os.path.join(bin_folder, 'fxc.exe'),
                 r'C:\Windows\System32\D3DCompiler_47.dll'):
        say('TOOL', os.path.basename(path), sha256(path))
    say('TOOL', 'msvc', env.get('VCToolsVersion'), 'sdk', env.get('WindowsSDKVersion'))

    log = []

    def run(name, *args, **more):
        start = time.time()
        p = subprocess.run([os.path.join(TOOLS, 'cmake', 'bin', 'cmake.exe'), *args], cwd=SRC, env=env | more, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                           text=True, encoding='utf-8', errors='replace', timeout=50 * 60)
        lines = [line.replace(SRC + os.sep, '').replace(SRC.replace('\\', '/') + '/', '') for line in p.stdout.splitlines()]
        log.append(lines)
        say('TIME', name, round(time.time() - start))
        return p.returncode

    code = run('configure', '--preset', f'clang-{arch}', '-DCMAKE_CXX_COMPILER=' + os.path.join(TOOLS, 'llvm', 'bin', 'clang-cl.exe').replace('\\', '/'))
    if code == 0:
        wanted = (target,)
        if target == 'tests':  # the shader headers its rows include, and the libraries those link
            wanted = sorted({s + '-shaders' for r in test_rows(arch) for s in r.get('shaders', [])})
            wanted = (*wanted, 'detours_build', 'minhook') if wanted else ()
        make = ('--build', folder, '--config', 'Release', '--target', *wanted, '--', '-k', '0')
        code = run('build', *make) if wanted else 0
        if code != 0:  # what failed once more, with every error instead of the first 20
            run('errors', *make, CL='/clang:-ferror-limit=0')

    lines = list(dict.fromkeys(log[-1]))
    errors = [line for line in lines if ERROR.search(line)]
    if code != 0:
        print('\n'.join(line[:1500] for line in log[-1][-400:]))
        for line in errors[:400]:
            say('ERROR', line.strip()[:400])
    built = log[min(1, len(log) - 1)]
    say('WARNINGS', len({line for line in built if WARNING.search(line)}))
    for line in list(dict.fromkeys(line for line in built if WARNING.search(line)))[:20]:
        say('WARNING', line.strip()[:300])

    if target == 'tests':
        rows, red = tests(arch, vs) if code == 0 else (0, 0)
        say('RESULT', target, arch, code or red, len(errors), rows)
        return

    shaders = 0
    for path in sorted(glob.glob(os.path.join(SRC, folder, target + '.include', 'embed', '*'))):
        if path.endswith(('.cso', '.spv')):
            say('SHADER', os.path.basename(path), sha256(path))
            shaders += 1
    addon = os.path.join(SRC, folder, 'Release', f'renodx-{target}{suffix}')
    if code == 0 and not os.path.exists(addon):
        say('ERROR', 'the build passed, but there is no add-on')
        code = 1
    say('ADDON', os.path.getsize(addon), sha256(addon)) if code == 0 else None
    say('RESULT', target, arch, code, len(errors), shaders)


def tests(arch, vs):
    """Runs tests.json's rows of this architecture, four at a time: (rows run, rows red). They need no graphics card."""
    # The tests name the compiler by LLVM's usual folder and take Visual Studio's default libraries: both become the pinned ones.
    llvm = r'C:\Program Files\LLVM'
    if os.path.exists(llvm):
        os.rename(llvm, llvm + '_image')
    subprocess.run(['cmd', '/c', 'mklink', '/J', llvm, os.path.join(TOOLS, 'llvm')], check=True, capture_output=True)
    versions = sorted(v for v in os.listdir(os.path.join(vs, 'VC', 'Tools', 'MSVC')) if v.startswith(TOOLSET))
    for path in glob.glob(os.path.join(vs, 'VC', 'Auxiliary', 'Build', 'Microsoft.VCToolsVersion*default.txt')):  # the newest toolset's own file wins
        with open(path, 'w') as f:
            f.write(versions[-1] + '\n')
    env = os.environ | {'PATH': os.pathsep.join([os.path.dirname(VSWHERE), os.path.join(TOOLS, 'cmake', 'bin'), os.path.join(TOOLS, 'ninja'), os.environ['PATH']])}
    rows = test_rows(arch)
    end = time.time() + 35 * 60  # the job itself has 60 minutes

    def one(row):
        out = os.path.join(ROOT, 'out', arch, row['name'])
        os.makedirs(out)
        words = [w.format(src=SRC, out=out, arch='amd64' if arch == 'x64' else 'x86') for w in row.get('args', [])]
        script = os.path.join(SRC, 'test', row['run'])
        start = time.time()
        log = out + '.txt'
        with open(log, 'wb') as f:
            p = subprocess.Popen((['powershell', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', script] if script.endswith('.ps1') else ['python', '-I', '-B', script]) + words,
                                 cwd=out, env=env, stdin=subprocess.DEVNULL, stdout=f, stderr=subprocess.STDOUT)
            try:
                code = p.wait(max(1, min(15 * 60, end - start)))
            except subprocess.TimeoutExpired:  # with the programs it started
                subprocess.run(['taskkill', '/F', '/T', '/PID', str(p.pid)], capture_output=True)
                code = 'timeout'
        with open(log, encoding='utf-8', errors='replace') as f:
            text = f.read()
        lines = [line.replace(SRC + os.sep, '').replace(ROOT + os.sep, '') for line in text.splitlines() if line.strip()]
        if 'red_lines' in row:  # a test with known red lines: exactly so many
            count = sum(line.startswith('FAIL') for line in lines)
            code = 0 if count == row['red_lines'] else f'{count} red lines'
        return row, code, round(time.time() - start), lines

    red = 0
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        for row, code, seconds, lines in pool.map(one, rows):
            passed = sum(line.lstrip().startswith(('PASS', 'OK')) for line in lines)
            say('ROW', row['name'], arch, 'exit', code, f'{seconds} s', f'{passed} PASS lines', (lines[-1] if lines else 'no output')[:200].replace('|', '/'))
            if code != 0:
                red += 1
                for line in [line for line in lines if ERROR.search(line) or line.lstrip().startswith('FAIL')][:15] or lines[-15:]:
                    say('ERROR', row['name'], line.strip()[:300])
                print('\n'.join(f"{row['name']}: {line[:500]}" for line in lines[-80:]), flush=True)
    return len(rows), red


try:
    {'plan': plan, 'wanted': wanted, 'tools': tools, 'externals': externals, 'build': build}[sys.argv[1]]()
except (Exception, SystemExit) as e:
    traceback.print_exc()
    say('BROKEN', sys.argv[1], type(e).__name__, str(e).replace('\n', ' ')[:400])
