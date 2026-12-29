"""names.py: a page fault's report (DRED) lists what lay at the address by name, so everything the helper's ray tracing makes on the
card has one. Text alone, no card: each making in a player's lines of the files below is followed by its Name / SetName before the next
making, and the shared makers hand their caller's line on. Planted: each name taken out by itself, and each `where` left out.
Exit 0: right, and every planted fault seen."""
import pathlib
import re
import sys

HELPER = pathlib.Path(__file__).resolve().parents[2] / 'src/games/twattila/dlaa_helper'
FILES = ['rt_d3d12.hpp', 'rt_hit_textures.hpp', 'rt_neeat_d3d12.hpp', 'nrd_d3d12.hpp', 'rrg_d3d12.hpp']
MAKING = re.compile(r'->(CreateCommittedResource|CreatePlacedResource|CreateReservedResource|CreateHeap|CreateComputePipelineState)\(|= dlaa_helper::MakeRayGeneration\(')
NAME = re.compile(r'\b(Name|SetName)\(')
# Only in lab builds: the recorder with its player, the reference, the tests' own.
LAB = re.compile(r'\b(RENODX_RECORDER|RENODX_REFERENCE|RENODX_PT_REUSE_TESTS|NRD_INPUT_HASH)\b')
# No name of their own, by a word of the making's lines: MakePso names what it takes from the ones made ahead; a test's call that must fail makes nothing.
LEFT = ['IID_PPV_ARGS(ahead.state.GetAddressOf())', '__uuidof(ID3D12Resource), nullptr)']
LINES_AFTER = 14
# The shared makers: (the first line, the call that must carry `where`, how often) within the lines after it.
MAKERS = [('  bool Texture(DXGI_FORMAT format,', 'Name(resource->Get(), where);', 1),
          ('const auto texture = [&](uint32_t side,', 'Name(resource.Get(), where);', 1),
          ('const auto texture = [&](ComPtr<ID3D12Resource>* resource, DXGI_FORMAT format, UINT divisor', 'divisor, 0, {}, where);', 1),
          ('const auto texture = [&](ComPtr<ID3D12Resource>* resource, DXGI_FORMAT format, std::source_location', '{width, height}, where);', 1),
          ('const auto make = [&](DXGI_FORMAT format, UINT descriptor,', 'Name(texture->Get(), where);', 1),
          ('  bool MakePso(const void* code,', 'Name(state->Get(), where);', 2),
          ('  ComPtr<ID3D12StateObject> MakeRayGeneration(', 'Name(made.Get(), where);', 1)]


def player_lines(text):
    """Each line with whether a player's build has it."""
    stack = []
    for line in text.split('\n'):
        if found := re.match(r'\s*#\s*(?:if|ifdef|ifndef)\b(.*)', line):
            stack.append(bool(LAB.search(found[1])) and '!' not in found[1])
        elif re.match(r'\s*#\s*(?:else|elif)\b', line):
            stack[-1] = False
        elif re.match(r'\s*#\s*endif\b', line):
            stack.pop()
        yield line, not any(stack)


def faults(texts):
    found, makings = [], 0
    for file, text in texts.items():
        lines = list(player_lines(text))
        for index, (line, player) in enumerate(lines):
            if not player or not MAKING.search(line):
                continue
            after = []
            for later, _ in lines[index + 1:index + 1 + LINES_AFTER]:
                if MAKING.search(later):
                    break
                after.append(later)
            if any(word in '\n'.join([line, *after[:2]]) for word in LEFT):
                continue
            makings += 1
            if not any(NAME.search(later) for later in after):
                found.append(f'{file}:{index + 1} has no name: {line.strip()[:120]}')
    host = texts['rt_d3d12.hpp']
    for first, call, count in MAKERS:
        parts = host.split(first)
        if len(parts) != 2:
            found.append(f'the maker stands {len(parts) - 1} times: {first.strip()}')
            continue
        body = '\n'.join(parts[1].split('\n')[:75 if 'MakePso' in first else 20])
        if 'std::source_location where = std::source_location::current()' not in first + '\n'.join(body.split('\n')[:3]) or body.count(call) != count:
            found.append(f'the maker does not hand its caller\'s line on: {first.strip()}')
    return found, makings


def main():
    texts = {file: (HELPER / file).read_text('utf-8') for file in FILES}
    red, makings = faults(texts)
    for line in red:
        print('RED', line)
    print(f'{makings} makings in a player\'s lines, {len(red)} faults')
    bad = len(red)
    planted = seen = 0
    # Each name of a player's lines taken out by itself.
    for file, text in texts.items():
        lines = text.split('\n')
        for index, (line, player) in enumerate(player_lines(text)):
            if not player or not NAME.search(line) or line.lstrip().startswith(('//', 'static void Name', 'object->')) or not re.search(r'\w+(\.|->)?(Get\(\)|SetName\(|L")', line):
                continue
            if re.search(r'(list|list_|buffer_list)->SetName|sets_list_|slot\.list|entry->list', line):
                continue  # command lists' names, not what this test is about
            planted += 1
            changed = '\n'.join(lines[:index] + [''] + lines[index + 1:])
            if faults(texts | {file: changed})[0]:
                seen += 1
            else:
                print(f'NOT SEEN: {file}:{index + 1} taken out: {line.strip()}')
    # Each maker without its caller's line.
    for first, call, _ in MAKERS:
        at = texts['rt_d3d12.hpp'].index(call, texts['rt_d3d12.hpp'].index(first))
        planted += 1
        without = call.replace(', where)', ')')
        host = texts['rt_d3d12.hpp']
        if faults(texts | {'rt_d3d12.hpp': host[:at] + without + host[at + len(call):]})[0]:
            seen += 1
        else:
            print(f'NOT SEEN: without `where`: {first.strip()}')
    print(f'{seen} of {planted} planted faults seen')
    return 1 if bad or seen != planted or not makings else 0


sys.exit(main())
