"""Last frame's scene beside torches that NVIDIA's NRD cleans, with too little video memory for both (rt_d3d12.hpp Record, the one question for the
torches' memory and NRD's pair; SceneGoesFirst): the log of a play by nrd.ps1. Its torches are RTXDI's without a denoiser for 300 frames, with last
frame's scene kept for them; then NRD cleans them, as where the player switches Ray Reconstruction off, and from shortly before that on the card
gives this process 900 MB more than it holds.
  python -I nrd.py judge <the play's renodx-tw-play.log> [fault]   the right play, or the planted fault's: red by its own rule
  python -I nrd.py self                                            the judge on made-up logs

THE BARS, written before the first run (12-29).
 set-up   the scene stands when the first question comes; that question finds too little, and enough with the scene's memory.
 goes     the scene goes once, in the next trace or the one behind it.
 refused  no refusal is told.
 stands   torches and pair stand at most 12 traces behind the question: three traces between two looks, a few for the card's fences.
 back     the scene does not stand again within 60 frames.
Fault (card.py lab, RENODX_TW_LAB_LAST_FAULT=nrd): the scene is no reason to wait. Red by `refused`.
"""
import pathlib
import re
import sys

SOON, WAIT = 12, 60


def judge(log):
    """Each rule: whether it holds, and what was seen."""
    at = lambda what: [int(number) for number in re.findall(what + r' at trace (\d+)', log)]
    looks = [tuple(map(int, found)) for found in re.findall(r'Test: the NRD pair looked for room at frame (\d+): (\d+) MB, it needs (\d+) MB \(trace (\d+)\)', log)]
    kept = at(r"Last frame's scene: kept from now on")
    given = [tuple(map(int, found)) for found in re.findall(r"Last frame's scene: given back[^\n]*? at trace (\d+) \((\d+) MB", log)]
    refusals = log.count('NRD REBLUR (torches and Light Bounce): not enough free video memory')
    frame, room, needed, asked = looks[0] if looks else (0, 0, 0, 0)
    scene = given[0][1] if given else 0
    starts = [int(found) - frame + asked for found in re.findall(r'NRD pair at frame (\d+): its history starts', log)]
    stands = next((trace for trace in starts if trace >= asked), 0)
    again = [trace for trace in kept if given and trace > given[0][0]]
    return {
        'set-up': (bool(looks) and bool(kept) and kept[0] < asked and not [trace for trace, _ in given if trace < asked] and room < needed and (not given or room + scene >= needed),
                   f'the scene kept at {kept}, first asked at trace {asked}: {room} MB free, {needed} MB needed, the scene has {scene} MB'),
        'goes': (len(given) == 1 and asked < given[0][0] <= asked + 2, f'the scene given back at {[trace for trace, _ in given]}'),
        'refused': (refusals == 0, f'{refusals} refusals told'),
        'stands': (bool(stands) and stands <= asked + SOON, f'the pair stands from trace {stands}'),
        'back': (bool(given) and not [trace for trace in again if trace < given[0][0] + WAIT], f'the scene stands again from {again}'),
        'end': ('[TW player] Played' in log, 'the play came to its end')}


def told(log, fault):
    rules = judge(log)
    red = [name for name, (right, _) in rules.items() if not right]
    good = ('refused' in red and not {'set-up', 'end'} & set(red)) if fault else not red
    print(f'{"PASS" if good else "FAIL"}{" (planted, must be red)" if fault else ""}: ' + '; '.join(f'{name} {"ok" if right else "RED"}: {seen}' for name, (right, seen) in rules.items()))
    return 0 if good else 1


def made_up(kept=70, asked=303, room=880, needed=1500, given=(304,), refusals=0, stands=308, again=(), end=True):
    lines = [f"[TW ray tracing] Last frame's scene: kept from now on at trace {trace} (1400 MB, 880 MB free)." for trace in (kept, *again)]
    lines += [f"[TW ray tracing] Last frame's scene: given back for its memory at trace {trace} (1400 MB, 880 MB free)." for trace in given]
    lines += [f'[TW ray tracing] Test: the NRD pair looked for room at frame {29525 + asked}: {room} MB, it needs {needed} MB (trace {asked}).']
    lines += ['[TW ray tracing] NRD REBLUR (torches and Light Bounce): not enough free video memory (it needs 604 MB with 896 MB more left free, 880 MB are free)'] * refusals
    lines += [f'[TW ray tracing] NRD pair at frame {29525 + stands}: its history starts: none from the frame before.'] if stands else []
    return '\n'.join(lines + ['[TW player] Played: 502 frames'] * end)


def self_test():
    red = lambda **words: [name for name, (right, _) in judge(made_up(**words)).items() if not right]
    cases = (({}, []), ({'again': (380,)}, []), ({'again': (340,)}, ['back']), ({'given': (304, 390)}, ['goes']), ({'stands': 320}, ['stands']), ({'stands': 0}, ['stands']),
             ({'given': (), 'refusals': 1, 'stands': 0}, ['goes', 'refused', 'stands', 'back']), ({'room': 2000}, ['set-up']), ({'needed': 2400}, ['set-up']),
             ({'kept': 310}, ['set-up', 'back']), ({'given': (200,)}, ['set-up', 'goes']), ({'end': False}, ['end']))
    bad = [f'{words}: {red(**words)}, {wanted} wanted' for words, wanted in cases if red(**words) != wanted]
    if set(judge('')) - {'refused'} != {name for name, (right, _) in judge('').items() if not right}:
        bad.append('an empty log is not red')
    print('\n'.join(bad) if bad else f'PASS the judge: {len(cases)} made-up logs')
    return 1 if bad else 0


if __name__ == '__main__':
    if sys.argv[1:2] == ['judge'] and len(sys.argv) in (3, 4):
        sys.exit(told(pathlib.Path(sys.argv[2]).read_text('utf-8', 'replace'), sys.argv[3:] == ['fault']))
    if sys.argv[1:] == ['self']:
        sys.exit(self_test())
    sys.exit(__doc__)
