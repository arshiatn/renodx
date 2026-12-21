# Path-Traced Torch Light's handlers in addon.cpp: each one the add-on registers when it attaches is taken back when it
# detaches (review M-1: command_action keeps its registrations in data shared by every RenoDX module, so a handler left
# there would point into an unloaded one). Usage: python -I attach_pairs.py <addon.cpp>. The control: the file with each
# take-back line taken out must fail. Exits 0 only when the file passes and every control fails.
import re, sys

EVENT = r'reshade::(un)?register_event<reshade::addon_event::(\w+)>\((\w*TorchDi\w*)\)'
DRAW = r'command_action::(Unr|R)egister\(\s*(\w*TorchDi\w*)'


def missing(text):
    added, taken = set(), set()
    for match in re.finditer(EVENT, text):
        (taken if match[1] else added).add((match[2], match[3]))
    for match in re.finditer(DRAW, text):
        (taken if match[1] == 'Unr' else added).add(('draw', match[2]))
    return added, sorted(added - taken)


text = open(sys.argv[1], encoding='utf-8').read()
added, left = missing(text)
ok = len(added) >= 2 and not left
print('%s attach pairs: %d handlers registered, %s left registered' % ('PASS' if ok else 'FAIL', len(added), left or 'none'))
for name, handler in sorted(added):
    lines = [line for line in text.splitlines()
             if re.search(EVENT if name != 'draw' else DRAW, line) and handler in line and re.search(r'\bun|Unr', line)]
    caught = len(lines) == 1 and missing(text.replace(lines[0], ''))[1] == [(name, handler)]
    print('CONTROL %s %s: its take-back line out' % ('FAILS as it must' if caught else 'PASSED (wrong)', handler))
    ok = ok and caught
sys.exit(0 if ok else 1)
