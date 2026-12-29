# Copyright (C) 2026 ArshiaTN
# SPDX-License-Identifier: MIT
#
# Light Through Foliage in Attila: every frame that draws plants gets its second depth copy (screen_space_shadows.hpp OnFoliageOrder),
# at the right draw and before the sun's, whose shadows read it. The two lists are read from addon.cpp (its static_asserts keep the twins), the frames are kept frame traces
# (frame_trace.hpp: draw lists; the main view's draws that write depth). No NVIDIA room: this is the order of the game's own draws.
#   python -I check.py <file with a trace's path in each line, its first field up to a tab> [<addon.cpp>]
# F1  whole frames: one copy each, none before the last plant, and only branches drawn between the last plant and the copy (they count as
#     leaves: screen_space_shadows.hpp says so).
# F2  the same frames with no house, prop or siege engine in view (the rigid objects' draws taken out): the same bar.
# F3  the same with one kind of soldier, card or rope left of the list: it is that kind's first draw that makes the copy.
# CONTROLS, each must be red: the old list of the four rigid objects (F1 as recorded, F2), the sky's depth alone, which the game draws behind the
# sun (F2), and the list without each number that a frame draws (F3). F2's and F3's controls are red by the way they are made.
# A number no trace draws is told by name: this proves nothing about it.
import collections
import os
import re
import sys

BRANCHES = {'77B993FD', 'B8C3E83D', '6EEF4062'}  # rigidbranchcommon's three shader models
SKY = '96D6C288'  # skydome's, no number of the list
RIGID = {'347F3DD9', 'D830AD9B', 'B06CB969', '10FE7EBC'}

source = open(sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'src', 'games', 'twattila', 'addon.cpp'), encoding='utf-8').read()


def numbers(name):
    body = re.search(r'\b' + name + r' = (.*?);', re.sub(r'//[^\n]*', '', source), re.S).group(1)
    return re.findall(r'0x([0-9A-F]{8})\b', body)


twins = dict(re.findall(r'\{\.game = 0x([0-9A-F]{8}), \.twin = 0x([0-9A-F]{8})\}', source))
plants = set(numbers('FOLIAGE_VERTEX_SHADERS'))
listed = numbers('AFTER_FOLIAGE_VERTEX_SHADERS')
if re.search(r'\bAFTER_FOLIAGE_VERTEX_SHADERS = WithTwins', source):
    listed += [twins[number] for number in listed if number in twins]
assert len(plants) == 5 and len(set(listed)) == len(listed) and RIGID <= set(listed), 'the lists are not read'

suns = set(re.findall(r'0x([0-9A-F]{8})', re.search(r'\bLIGHT_BOUNCE_DRAWS = \{\{(.*?)\n\}\};', source, re.S).group(1)))
assert len(suns) == 50, 'the sun table is not read'

frames = []  # the vertex shaders of one main view, in order, up to the sun's draw
sunless = 0
missing = 0
for line in open(sys.argv[1], encoding='utf-8'):
    path = line.split('\t')[0].strip()
    if not os.path.isfile(path):
        missing += 1
        continue
    draws = []
    for text in open(path, encoding='utf-8', errors='replace'):
        if text.startswith('MARK'):
            continue
        shader = re.search(r' vs ([0-9A-F]{8})(?: ps ([0-9A-F]{8}))?', text)
        depth = re.search(r' ds (0x[0-9a-f]+) (\d+)x(\d+)[^|]* z\dw', text)
        view = re.search(r'\| vp (\d+)x(\d+) at', text)
        if shader and depth and view:
            draws.append((shader[1], (depth[1], view[1], view[2]), shader[2] in suns))
    planted = [target for number, target, sun in draws if number in plants and target[1] != target[2]]
    if planted:
        view = [(number, sun) for number, target, sun in draws if target == planted[0]]
        lit = next((at for at, (number, sun) in enumerate(view) if sun), None)
        if lit is None:
            sunless += 1
            continue
        frames.append([number for number, sun in view[:lit]])


# What is wrong with a frame's copy, or nothing.
def wrong(frame, numbers_used):
    last = max(at for at, number in enumerate(frame) if number in plants)
    first = next(at for at, number in enumerate(frame) if number in plants)
    copy = next((at for at, number in enumerate(frame) if at > first and number in numbers_used), None)
    if copy is None:
        return 'no copy'
    if copy < last:
        return f'copied at {frame[copy]}, before the last plant'
    strangers = {number for number in frame[last + 1:copy] if number not in BRANCHES}
    return f'counts as leaves: {" ".join(sorted(strangers))}' if strangers else ''


def count(kept, numbers_used):
    return collections.Counter(filter(None, (wrong(kept(frame), numbers_used) for frame in frames)))


failed = 0


def bar(name, good, text):
    global failed
    failed += 0 if good else 1
    print(f'{"ok  " if good else "FAIL"} {name}: {text}')


every = set(listed)
bar('F0', len(frames) > 0 and missing <= 5, f'{len(frames)} frames with plants, {sunless} more without a sun draw left out, {missing} traces of the list not there')
found = count(lambda frame: frame, every)
bar('F1', not found, f'whole frames: {sum(found.values())} wrong {dict(found.most_common(4))}')
found = count(lambda frame: frame, RIGID)
bar('F1 control', found['no copy'] > 0, f'whole frames, the four rigid objects alone: {found["no copy"]} of {len(frames)} without a copy')


def no_house(frame):
    return [number for number in frame if number not in RIGID]


found = count(no_house, every)
bar('F2', not found, f'no house in view: {sum(found.values())} wrong {dict(found.most_common(4))}')
found = count(no_house, RIGID)
bar('F2 control', sum(found.values()) == len(frames), f'the four rigid objects alone: {sum(found.values())} of {len(frames)} frames wrong')
found = count(no_house, {SKY})
bar('F2 control, the sky', sum(found.values()) == len(frames), f'the sky alone: {sum(found.values())} of {len(frames)} frames wrong')
unseen = []
for number in listed:
    others = every - {number}

    def alone(frame):
        return [other for other in frame if other not in others]

    drawn = [frame for frame in frames if number in frame[max(at for at, other in enumerate(frame) if other in plants):]]
    if not drawn:
        unseen.append(number)
        continue
    whole = [wrong(alone(frame), every) for frame in drawn]
    without = [wrong(alone(frame), every - {number}) for frame in drawn]
    bar(f'F3 {number}', not any(whole), f'alone with the plants in {len(drawn)} frames: {sum(map(bool, whole))} wrong {next(filter(None, whole), "")}')
    bar(f'F3 {number} control', all(without), f'left out of the list: {sum(map(bool, without))} of {len(drawn)} wrong ({without[0]})')
print('drawn in no trace:', ' '.join(unseen) or 'none')
print('FOLIAGE COPY: ' + (f'{failed} FAILED' if failed else 'ALL PASSED'))
sys.exit(1 if failed else 0)
