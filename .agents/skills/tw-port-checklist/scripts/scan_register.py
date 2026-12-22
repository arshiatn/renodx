"""command_action::Register calls that are dropped without a word: no callback data, and a lambda whose template has a
parameter its arguments can't give (`[]<typename T, typename Context>(Context& command)`: T comes only from the data).

python -I scan_register.py [--tree <repo>]   (default: the checkout this script is in)

Prints each finding, each Register call it can't judge (also a finding: read it by hand) and one count line. Exit 1 on a
finding, or when it read no call at all (a wrong tree must not pass); pitfall row H02 runs it and reads the exit code.
A callback's name is looked up in its own file first, then in the whole tree (OnSunDraw has both forms in different files).
"""
import argparse
import pathlib
import re
import sys

parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
parser.add_argument('--tree', default=str(pathlib.Path(__file__).resolve().parents[4]))
root = pathlib.Path(parser.parse_args().tree) / 'src'

COMMENT = re.compile(r'("(?:\\.|[^"\\\n])*")|//[^\n]*|/\*.*?\*/', re.S)
CLOSE = {'(': ')', '[': ']', '{': '}'}
LAMBDA = r'\[[^\]]*\]\s*<([^<>{}]*)>\s*\(([^)]*)\)'  # a generic lambda: its template parameters, its parameters


def arguments_of(text, start):
    """The top-level comma-separated arguments inside the bracket at `start`."""
    found, stack, begin = [], [], start + 1
    for index in range(start, len(text)):
        char = text[index]
        if char in CLOSE:
            stack.append(CLOSE[char])
        elif stack and char == stack[-1]:
            stack.pop()
            if not stack:
                return found + [text[begin:index].strip()]
        elif char == ',' and len(stack) == 1 and text.count('<', begin, index) <= text.count('>', begin, index):
            found.append(text[begin:index].strip())
            begin = index + 1
    return found


def needs_data(template, parameters):
    """The template parameters no function parameter names."""
    names = [part.split('=')[0].split()[-1] for part in template.split(',') if part.split('=')[0].split()]
    return [name for name in names if not re.search(rf'\b{name}\b', parameters)]


sources = {path: COMMENT.sub(lambda match: match.group(1) or re.sub(r'[^\n]', ' ', match.group(0)), path.read_text(encoding='utf-8', errors='replace'))
           for path in root.rglob('*') if path.suffix in ('.hpp', '.cpp', '.h')}
definitions = {}  # name -> {file: the template parameters its call can't deduce}
for path, text in sources.items():
    for match in re.finditer(r'\bauto (\w+)\s*=\s*(?:' + LAMBDA + r'|\[)', text):
        definitions.setdefault(match.group(1), {})[path] = needs_data(match.group(2), match.group(3)) if match.group(2) else []

calls, without_data, findings = 0, 0, []
for path, text in sources.items():
    for match in re.finditer(r'command_action::Register\(', text):
        calls += 1
        given = arguments_of(text, match.end() - 1)
        if len(given) != 2:
            continue
        without_data += 1
        where = f'{path.relative_to(root).as_posix()}:{text.count(chr(10), 0, match.start()) + 1}'
        inline = re.match(LAMBDA, given[0])
        name = re.match(r'(?:\w+::)*(\w+)(?:<[^<>]*>)?$', given[0])
        known = definitions.get(name.group(1), {}) if name else {}
        known = {path: known[path]} if path in known else known
        if inline and needs_data(inline.group(1), inline.group(2)):
            findings.append(f'{where} an inline lambda: {", ".join(needs_data(inline.group(1), inline.group(2)))} comes only from callback data, this call has none')
        elif known and any(known.values()):
            findings.append(f'{where} {name.group(1)}: {", ".join(next(filter(None, known.values())))} comes only from callback data, this call has none '
                            f'(defined in {", ".join(file.relative_to(root).as_posix() for file, missing in known.items() if missing)})')
        elif not inline and not known:
            findings.append(f'{where} not judged, no lambda of this name in the tree: {given[0][:80]}')
for finding in findings:
    print(finding)
print(f'register: {calls} calls, {without_data} without callback data, {len(findings)} findings')
sys.exit(1 if findings or not calls else 0)
