# Path-Traced Torch Light's host half in the add-on: torch_di_host.hpp's Install and Uninstall run on the 64-bit port alone, once
# each, after the light draws' own hooks (their callback binds the trace's mask at the same draw first; ours takes it off a frame that
# gets no torch light), and every handler Install registers Uninstall takes back (review M-1: command_action keeps its
# registrations in data shared by every RenoDX module, so a handler left there would point into an unloaded one).
# Usage: python -I attach_pairs.py <src\games\twattila folder with the host half wired>.
# The controls: each of those lines taken out, or Install before the hooks, must fail. Exits 0 only when the files pass and every
# control fails.
import os
import re
import sys

EVENT = r'reshade::(un)?register_event<reshade::addon_event::(\w+)>\((\w+)\);'
DRAW = r'command_action::(Unr|R)egister\(\s*(\w+)'
HOOKS = ('twattila::rt_scene::InstallPointLights(twattila::rt_scene::POINT_LIGHT_SHADERS);',
         'twattila::rt_scene::InstallPointShadowLights(&rt_sliders.game_point_shadows);')
INSTALL = 'twattila::torch_di_host::Install();'
UNINSTALL = 'twattila::torch_di_host::Uninstall();'
ASK = 'host.torch_di_ask = twattila::torch_di_host::Ask;'


def body(text, name):
    start = text.index('inline void %s() {' % name)
    return text[start:text.index('\n}\n', start)]


def handlers(text, back):
    found = {(match[2], match[3]) for match in re.finditer(EVENT, text) if bool(match[1]) == back}
    return found | {('draw', match[2]) for match in re.finditer(DRAW, text) if (match[1] == 'Unr') == back}


def in_port_branch(addon, line):
    """`line` is inside an `if constexpr (ATTILA64) {` block still open there."""
    before = addon[:addon.index(line)]
    start = before.rfind('if constexpr (ATTILA64) {')
    depth = 0
    for brace in re.findall(r'[{}]', before[start:]):
        depth += 1 if brace == '{' else -1
        if depth == 0:  # its end (an else too); a block opened after it is another
            return False
    return start >= 0


def problems(addon, host):
    found = []
    for line in HOOKS + (INSTALL, UNINSTALL, ASK):
        if addon.count(line) != 1:
            found.append('%d x %s' % (addon.count(line), line))
    if not found:
        if not all(addon.index(hook) < addon.index(INSTALL) for hook in HOOKS):
            found.append('Install before the light draws\' hooks')
        found += ['not the 64-bit port alone: ' + line for line in (INSTALL, UNINSTALL, ASK) if not in_port_branch(addon, line)]
        if addon.index(INSTALL) > addon.index('void DetachAddon() {') or addon.index(UNINSTALL) < addon.index('void DetachAddon() {'):
            found.append('attach and detach')
    added, taken = handlers(body(host, 'Install'), False), handlers(body(host, 'Uninstall'), True)
    if len(added) != 2:
        found.append('%d handlers registered (want 2)' % len(added))
    found += ['left registered: %s %s' % handler for handler in sorted(added - taken)]
    if 'torch_di::Release(&internal::state);' not in body(host, 'Uninstall'):
        found.append('the objects kept')
    return found


def read(name):
    with open(os.path.join(sys.argv[1], name), encoding='utf-8') as file:
        return file.read()


addon, host = read('addon.cpp'), read('torch_di_host.hpp')
left = problems(addon, host)
ok = not left
print('%s attach pairs: %s' % ('PASS' if ok else 'FAIL', '; '.join(left) or 'Install after the hooks, Uninstall, both handlers taken back'))
controls = [('without ' + line, addon.replace(line, ''), host) for line in (INSTALL, UNINSTALL, ASK)]
controls.append(('Install before the hooks', addon.replace(INSTALL, '').replace(HOOKS[0], INSTALL + HOOKS[0]), host))
controls.append(('Install between the hooks', addon.replace(INSTALL, '').replace(HOOKS[1], INSTALL + HOOKS[1]), host))
controls.append(('on every port', addon.replace('if constexpr (ATTILA64) {\n    ' + INSTALL, '{\n    ' + INSTALL), host))
uninstall = body(host, 'Uninstall')
for line in uninstall.splitlines():
    if re.search(EVENT, line) or re.search(DRAW, line) or 'torch_di::Release' in line:
        controls.append(('without ' + line.strip(), addon, host.replace(uninstall, uninstall.replace(line, ''))))
for what, edited_addon, edited_host in controls:
    caught = (edited_addon, edited_host) != (addon, host) and bool(problems(edited_addon, edited_host))
    print('CONTROL %s %s' % ('FAILS as it must' if caught else 'PASSED (wrong)', what))
    ok = ok and caught
sys.exit(0 if ok and len(controls) == 9 else 1)
