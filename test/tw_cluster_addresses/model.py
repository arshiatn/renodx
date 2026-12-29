"""The cluster BLASes in one buffer, as a model of what may go wrong with their addresses (rt_d3d12.hpp SceneSet::cluster_blases, address_places).

A frame has up to three runs of clusters, an argument each. They are built in one call, placed by the driver as it likes, or after a refused
call in one call each into slices of the buffer. A driver may write nothing for an argument without a cluster. The top level then has to
find each structure that was built, by its own address of this very frame. The planted faults could cost the device on the card.
  python -I model.py    0: nothing wrong as built and every planted fault is found; 1: else (one thread, some seconds)
The sizes are the driver's answers of 595.79 on an RTX 5090 with micromaps allowed, 32,768 to 1,048,576 clusters: 87.5625 bytes a cluster,
1,280 an argument and 256 (up to 2.5 KB more for all argument counts alike from 122,880 clusters on).
"""
import math
import random
import sys

FRAMES = 10000
RUNS = 3
ROOM = 65536
FAULTS = ('old addresses stay', 'place by structure', 'place though refused', 'shifted by one', 'last place left out', 'half the buffer', 'asked for three arguments',
          "the drawn grass's place taken", 'the old inactive rule', 'not dispatched')


def size(clusters: int, arguments: int) -> int:
    return math.ceil((87.5625 * clusters + 256 + 1280 * arguments) / 256) * 256


def run(fault: str) -> tuple[int, dict[str, int]]:
    rnd = random.Random(1)
    held = size(ROOM, RUNS if fault == 'asked for three arguments' else RUNS + 1) // (2 if fault == 'half the buffer' else 1)
    destination: list[tuple[int, int] | None] = [None] * RUNS  # (frame, structure): what an earlier build left there
    partition: list[dict | None] = [None] * RUNS
    apart = partitioned = skips = False
    bad: dict[str, int] = {}
    cases = 0

    def fail(what: str) -> None:
        bad[what] = bad.get(what, 0) + 1

    for frame in range(FRAMES):
        if frame % 1000 == 0:
            apart, partitioned, skips = rnd.random() < .5, rnd.random() < .4, rnd.random() < .5
            partition = [None] * RUNS
        if fault != 'old addresses stay':
            destination = [None] * RUNS
        sway = rnd.random() < .7
        left, asked = (ROOM if rnd.random() < .3 else rnd.randint(1, ROOM)), [0] * RUNS
        for run_index in rnd.sample(range(RUNS), RUNS):
            asked[run_index] = 0 if rnd.random() < .3 else rnd.randint(0, left)
            left -= asked[run_index]
        if rnd.random() < .3:
            asked[rnd.randrange(RUNS)] += left
        if sum(asked) == 0:
            asked[0] = 1
        real = [rnd.choice([0, count, rnd.randint(0, count)]) if sway else count for count in asked]  # the card's count with the sway
        arguments = [structure for structure in range(RUNS) if sway or asked[structure]]
        built = [False] * RUNS
        if rnd.random() > .03 and not apart:
            if rnd.random() > .02:
                if size(sum(real), len(arguments)) > held:
                    fail('written past the buffer')
                for argument, structure in enumerate(arguments):
                    built[structure] = True
                    if real[structure] or not skips:
                        destination[argument] = (frame, structure)
            else:
                apart = True
        if apart:
            start = 0
            for argument, structure in enumerate(arguments):
                if asked[structure] == 0:
                    continue
                if start + size(asked[structure], 1) > held:
                    fail('a run that fits the room was not built')
                    continue
                start += size(asked[structure], 1)
                if rnd.random() < .02:  # this one call refused
                    continue
                built[structure] = True
                if real[structure] or not skips:
                    destination[argument] = (frame, structure)
        full = rnd.random() < .02  # no instance left
        shown = [built[structure] and asked[structure] != 0 and not full for structure in range(RUNS)]
        places: list[int | None] = [None] * RUNS
        instances: dict[int, tuple[int, int] | str | None] = {}
        for structure in range(RUNS):
            if not (shown[structure] or (fault == 'place though refused' and asked[structure] != 0 and not full)):
                continue
            instances[structure] = None
            places[structure if fault == 'place by structure' else arguments.index(structure)] = structure
        if rnd.random() < .3:
            instances[RUNS] = 'drawn grass'
            if partitioned and fault == "the drawn grass's place taken" and len(arguments) == RUNS:
                places[RUNS - 1] = RUNS
        last = max((argument for argument in range(RUNS) if places[argument] is not None), default=None)
        for argument in range(len(arguments)):
            place = places[argument]
            if fault == 'not dispatched' or place is None or (fault == 'last place left out' and argument == last):
                continue
            instances[place] = destination[(argument + 1) % len(arguments) if fault == 'shifted by one' else argument]
        for structure, found in instances.items():
            cases += 1
            if structure == RUNS:
                if found != 'drawn grass':
                    fail('the drawn grass shows another structure')
            elif found is None:
                if real[structure]:
                    fail('a structure is missing')
            elif found[0] != frame:
                fail('an address of an earlier frame')
            elif found[1] != structure:
                fail("another structure's address")
        if partitioned:  # it keeps what it was given: one no longer wanted has to be written inactive (blas: what the helper wrote, 0 for all of them)
            for structure in range(RUNS):
                if structure in instances:
                    partition[structure] = {'blas': 0}
                elif partition[structure] is not None:
                    if fault == 'the old inactive rule' and partition[structure]['blas'] == 0:
                        fail('the partitioned one keeps an address of an earlier frame')
                    else:
                        partition[structure] = None
    return cases, bad


good = True
for fault in ('', *FAULTS):
    cases, bad = run(fault)
    good = good and bool(bad) == bool(fault)
    print(f"{fault or 'as built'}: {cases} instances, " + (', '.join(f'{what} {count}' for what, count in sorted(bad.items())) or 'nothing wrong'))
print('PASS' if good else 'FAIL', f'model: {FRAMES} frames each, {len(FAULTS)} planted faults')
sys.exit(0 if good else 1)
