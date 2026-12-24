# Every callback a game's add-on registers with command_action::Register is removed again by the add-on (the same callback of the
# same namespace). The registrations live in the process (cross_addon::Shared), not in the add-on's image: ReShade unloads the
# add-on with the game's first short-lived device and loads it again, often at another address, and a registration left behind is
# called into the unloaded image (Attila 64, 12-24: a crash at the first draw of the shader).
# Then the test's own faults: each callback's removal taken out of the text must be found.
# usage: python -I draw_actions.py <repository>
import re
import sys
from pathlib import Path

CALL = re.compile(r'command_action::(Unregister|Register)\s*\(\s*([\w:]+)')
NAMESPACE = re.compile(r'^namespace\s+\w+::(?!internal\b)([\w:]+)\s*\{', re.M)


def left_behind(files, game):
    """The callbacks registered and never removed, each with its place."""
    registered, removed = {}, set()
    for name, text in files.items():
        home = NAMESPACE.search(text)
        home = home.group(1).split('::')[-1] if home and name != 'addon.cpp' else 'addon'
        for call in CALL.finditer(text):
            parts = [part for part in call.group(2).split('::') if part not in (game, 'internal')]
            key = (parts[-2] if len(parts) > 1 else home, parts[-1])
            if call.group(1) == 'Register':
                registered.setdefault(key, f'{name}:{text.count(chr(10), 0, call.start()) + 1}')
            else:
                removed.add(key)
    return {key: place for key, place in registered.items() if key not in removed}, registered


failed = 0
for folder in sorted(path for path in (Path(sys.argv[1]) / 'src/games').iterdir() if path.is_dir()):
    files = {path.name: re.sub(r'//[^\n]*', '', path.read_text(encoding='utf-8', errors='replace')) for path in sorted(folder.glob('*.[ch]pp'))}
    left, registered = left_behind(files, folder.name)
    if not registered:
        continue
    for (space, callback), place in left.items():
        print(f'FAIL {folder.name}: {space}::{callback}, registered at {place}, is never removed')
    planted = missed = 0
    for name, text in files.items():
        for callback in sorted({call.group(2) for call in CALL.finditer(text) if call.group(1) == 'Unregister'}):
            planted += 1
            without = files | {name: re.sub(r'command_action::Unregister\s*\(\s*%s\b' % re.escape(callback), '', text)}
            if left_behind(without, folder.name)[0].keys() == left.keys():
                missed += 1
                print(f'FAIL {folder.name}: the removal of {callback} taken out of {name} was not found')
    failed += len(left) + missed
    print(f'{folder.name}: {len(registered)} callbacks, {len(left)} left behind; planted faults {planted}, not found {missed}')
print('FAIL' if failed else 'PASS', 'draw_actions')
sys.exit(failed != 0)
