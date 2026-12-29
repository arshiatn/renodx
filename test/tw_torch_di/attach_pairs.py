# Path-Traced Torch Light's host half in the add-on: torch_di_host.hpp's Install and Uninstall run on the 64-bit port alone, once
# each, after the light draws' own hooks (their callback binds the trace's mask at the same draw first; ours takes it off a frame that
# gets no torch light), InstallFirstSunDraw between the ray tracing's own sun draw hooks and the screen-space shadows' (it writes what
# they bind), the water's light on its bed behind the shadows' (it keeps the mask they bind), and every handler the two register
# Uninstall takes back (review M-1: command_action keeps its
# registrations in data shared by every RenoDX module, so a handler left there would point into an unloaded one).
# And every handler addon.cpp registers itself, and every one rt_terrain_bake.hpp's Install does, is taken back: there, or, of
# addon.cpp's, in rt_scene.hpp's Uninstall, which DetachAddon calls.
# And addon.cpp names material_id.hpp and torch_di_host.hpp, which only the 64-bit build includes, only behind that build's switch: the
# 32-bit add-on did not compile twice (no build of every day makes it).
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
INSTALL = 'twattila::torch_di_host::Install(LIGHT_BOUNCE_DRAWS);'
UNINSTALL = 'twattila::torch_di_host::Uninstall();'
FIRST = 'twattila::torch_di_host::InstallFirstSunDraw(LIGHT_BOUNCE_DRAWS);'
SUN_HOOKS = ('twattila::rt_scene::InstallSunDraws(LIGHT_BOUNCE_DRAWS, 8, 4);', 'twattila::screen_space_shadows::Install(LIGHT_BOUNCE_DRAWS);')
BED_SHADE = 'twattila::water_light::OnSunDraw, {.shader_hash = draw.shader_hash'
PORT_ONLY = '#if defined(RENODX_TW_TRACED_GI_FORM)\n'
ASK = 'host.torch_di_ask = twattila::torch_di_host::Ask;'


def body(text, name):
    start = re.search(r'inline void %s\([^()]*\) \{' % name, text).start()
    return text[start:text.index('\n}\n', start)]


def handlers(text, back):
    found = {(match[2], match[3]) for match in re.finditer(EVENT, text) if bool(match[1]) == back}
    return found | {('draw', match[2]) for match in re.finditer(DRAW, text) if (match[1] == 'Unr') == back}


REGISTER = r'(?<!un)register_event<reshade::addon_event::(\w+)>\(\s*([\w:]+)|command_action::(Register)\(\s*([\w:]+)|pipeline::RegisterOn(\w+)Callback\(\s*([\w:]+)'
TAKE_BACK = r'unregister_event<reshade::addon_event::(\w+)>\(\s*([\w:]+)|command_action::Un(register)\(\s*([\w:]+)|pipeline::UnregisterOn(\w+)Callback\(\s*([\w:]+)'


def every_handler(text, pattern):
    # (kind, handler) of each registration, or take-back, in a whole file
    return {tuple(group.lower() if index == 0 else group for index, group in enumerate(filter(None, match.groups()))) for match in re.finditer(pattern, text)}


def scene_takes_back(addon, scene):
    """rt_scene.hpp's own handlers that its Uninstall takes back, named as addon.cpp does; none where DetachAddon does not call it."""
    if 'twattila::rt_scene::Uninstall();' not in addon[addon.index('void DetachAddon() {'):]:
        return set()
    return {(kind, 'twattila::rt_scene::' + handler) for kind, handler in every_handler(body(scene, 'Uninstall'), TAKE_BACK)}


def left_in(name, text, elsewhere=frozenset()):
    added = every_handler(text, REGISTER)
    return (['%s registers nothing' % name] if not added else []) + ['%s leaves registered: %s %s' % ((name,) + handler) for handler in sorted(added - every_handler(text, TAKE_BACK) - elsewhere)]


def in_port_branch(addon, line):
    """`line` is inside a `#if defined(RENODX_TW_TRACED_GI_FORM)` still open there, a switch that addon.cpp defines for _WIN64 alone."""
    before = addon[:addon.index(line)]
    start = before.rfind(PORT_ONLY)
    defined = [match.start() for match in re.finditer('#define RENODX_TW_TRACED_GI_FORM\n', addon)]
    return (start >= 0 and not re.search(r'^#(else|elif|endif)', before[start:], re.M)
            and len(defined) == 1 and addon.rfind('#endif', 0, defined[0]) < addon.rfind('#if defined(_WIN64)\n', 0, defined[0]))


def named_on_every_port(addon):
    """addon.cpp's lines that name what only the 64-bit build includes, outside every `#if defined(RENODX_TW_TRACED_GI_FORM)`."""
    switches, found = [], []
    for line in addon.splitlines():
        if line.startswith('#if'):
            switches.append(line == PORT_ONLY.strip())
        elif line.startswith(('#else', '#elif')):
            switches[-1] = False
        elif line.startswith('#endif'):
            switches.pop()
        elif re.search(r'\btwattila::(material_id|torch_di_host)::', line.split('//')[0]) and not any(switches):
            found.append(line.strip())
    return found


def problems(addon, host):
    found = []
    for line in HOOKS + SUN_HOOKS + (INSTALL, UNINSTALL, ASK, FIRST, BED_SHADE):
        if addon.count(line) != 1:
            found.append('%d x %s' % (addon.count(line), line))
    if not found:
        if not all(addon.index(hook) < addon.index(INSTALL) for hook in HOOKS):
            found.append('Install before the light draws\' hooks')
        if not addon.index(SUN_HOOKS[0]) < addon.index(FIRST) < addon.index(SUN_HOOKS[1]):
            found.append('InstallFirstSunDraw not between the sun draws\' hooks')
        if addon.index(BED_SHADE) < addon.index(SUN_HOOKS[1]):
            found.append('the water\'s bed asks for its shade ahead of the shadows\' hook')
        found += ['not the 64-bit port alone: ' + line for line in (INSTALL, UNINSTALL, ASK, FIRST) if not in_port_branch(addon, line)]
        if addon.index(INSTALL) > addon.index('void DetachAddon() {') or addon.index(UNINSTALL) < addon.index('void DetachAddon() {'):
            found.append('attach and detach')
    added = handlers(body(host, 'Install'), False) | handlers(body(host, 'InstallFirstSunDraw'), False)
    taken = handlers(body(host, 'Uninstall'), True)
    if len(added) != 4:
        found.append('%d handlers registered (want 4: the device, the light draws, the sun draws, the first sun draw)' % len(added))
    found += ['left registered: %s %s' % handler for handler in sorted(added - taken)]
    if 'torch_di::Release(&internal::state);' not in body(host, 'Uninstall'):
        found.append('the objects kept')
    return found


def read(name):
    with open(os.path.join(sys.argv[1], name), encoding='utf-8') as file:
        return file.read()


addon, host, terrain, scene = read('addon.cpp'), read('torch_di_host.hpp'), read('rt_terrain_bake.hpp'), read('rt_scene.hpp')
in_scene = scene_takes_back(addon, scene)
left = problems(addon, host) + ['on every port: ' + line for line in named_on_every_port(addon)] + left_in('addon.cpp', addon, in_scene) + left_in('rt_terrain_bake.hpp', terrain)
ok = not left
print('%s attach pairs: %s' % ('PASS' if ok else 'FAIL', '; '.join(left) or 'Install after the hooks, Uninstall, both handlers taken back; every other one too (%d in addon.cpp, %d in rt_terrain_bake.hpp)'
                                 % (len(every_handler(addon, REGISTER)), len(every_handler(terrain, REGISTER)))))
controls = [('without ' + line, addon.replace(line, ''), host) for line in (INSTALL, UNINSTALL, ASK, FIRST)]
controls.append(('Install before the hooks', addon.replace(INSTALL, '').replace(HOOKS[0], INSTALL + HOOKS[0]), host))
controls.append(('Install between the hooks', addon.replace(INSTALL, '').replace(HOOKS[1], INSTALL + HOOKS[1]), host))
controls.append(('on every port', addon.replace(PORT_ONLY + '  ' + INSTALL, 'if constexpr (ATTILA64) {\n  ' + INSTALL), host))
controls.append(('the first sun draw behind the shadows\' hook', addon.replace(FIRST, '').replace(SUN_HOOKS[1], SUN_HOOKS[1] + FIRST), host))
controls.append(('the first sun draw on every port', addon.replace(PORT_ONLY + '  ' + FIRST, 'if constexpr (ATTILA64) {\n  ' + FIRST), host))
controls.append(('the bed\'s shade ahead of the shadows\' hook', addon.replace(BED_SHADE, '').replace(SUN_HOOKS[1], BED_SHADE + SUN_HOOKS[1]), host))
controls.append(('its switch on every port', addon.replace('#if defined(_WIN64)\n', '', 1), host))
uninstall = body(host, 'Uninstall')
for line in uninstall.splitlines():
    if re.search(EVENT, line) or re.search(DRAW, line) or 'torch_di::Release' in line:
        controls.append(('without ' + line.strip(), addon, host.replace(uninstall, uninstall.replace(line, ''))))
for what, edited_addon, edited_host in controls:
    caught = (edited_addon, edited_host) != (addon, host) and bool(problems(edited_addon, edited_host))
    print('CONTROL %s %s' % ('FAILS as it must' if caught else 'PASSED (wrong)', what))
    ok = ok and caught
opened = [addon[:match.start()] + '#if defined(_WIN32)\n' + addon[match.end():] for match in re.finditer(re.escape(PORT_ONLY), addon)]
caught = sum(bool(named_on_every_port(edited)) for edited in opened)
print('CONTROL %s: %d of %d switches opened to every port hold such a line, each is found (want 7 or more)' % ('FAILS as it must' if caught >= 7 else 'PASSED (wrong)', caught, len(opened)))
ok = ok and caught >= 7
TORCH = 'renodx::utils::command_action::Unregister(OnTorchAmbientDraw);'
for what, edited_addon, edited_scene in (('rt_scene.hpp without ' + TORCH, addon, scene.replace(TORCH, '')),
                                         ('DetachAddon without rt_scene::Uninstall', addon.replace('twattila::rt_scene::Uninstall();', ''), scene)):
    caught = (edited_addon, edited_scene) != (addon, scene) and bool(left_in('addon.cpp', edited_addon, scene_takes_back(edited_addon, edited_scene)))
    print('CONTROL %s %s' % ('FAILS as it must' if caught else 'PASSED (wrong)', what))
    ok = ok and caught
for name, text, elsewhere in (('addon.cpp', addon, in_scene), ('rt_terrain_bake.hpp', terrain, set())):
    lines = [line for line in text.splitlines() if re.search(TAKE_BACK, line) and every_handler(line, TAKE_BACK) & every_handler(text, REGISTER)]
    missed = [line.strip() for line in lines if not left_in(name, text.replace(line, ''), elsewhere)]
    print('CONTROL %s: each of %d take-backs in %s left out%s' % ('PASSED (wrong)' if missed or not lines else 'FAILS as it must', len(lines), name, ''.join('\n  ' + line for line in missed)))
    ok = ok and bool(lines) and not missed
sys.exit(0 if ok and len(controls) == 16 else 1)
