"""The steps of the ci_builds workflow: plan, tools, externals, build. Results are lines that start with "CI|".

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
    for job in r['jobs']:
        if not re.fullmatch(r'[a-z0-9][a-z0-9_-]*', job['target']) or job['arch'] not in ARCHES:
            sys.exit('bad job in request.json')
    return r


def plan():
    r = request()
    with open(os.environ['GITHUB_OUTPUT'], 'a', encoding='utf-8') as f:
        f.write(f"commit={r['commit']}\nmatrix={json.dumps([{'target': j['target'], 'arch': j['arch']} for j in r['jobs']])}\n")
    say('REQUEST', r['commit'], len(r['jobs']))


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


def build():
    target, arch = os.environ['CI_TARGET'], os.environ['CI_ARCH']
    folder, vcvars, suffix = ARCHES[arch]
    r = request()
    if {'target': target, 'arch': arch} not in [{'target': j['target'], 'arch': j['arch']} for j in r['jobs']]:
        sys.exit('this job is not in request.json')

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
        make = ('--build', folder, '--config', 'Release', '--target', target, '--', '-k', '0')
        code = run('build', *make)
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


try:
    {'plan': plan, 'tools': tools, 'externals': externals, 'build': build}[sys.argv[1]]()
except (Exception, SystemExit) as e:
    traceback.print_exc()
    say('BROKEN', sys.argv[1], type(e).__name__, str(e).replace('\n', ' ')[:400])
