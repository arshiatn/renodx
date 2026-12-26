"""The second set of last frame's scene as a state machine (rt_d3d12.hpp DecideLastScene, Record's choice, GiveLastSceneBack), without a card:
300 made-up battles of 400 traces, crowds that grow and leave, a card that is short, refused growths, a row that goes off. Each trace asks
the rules below; each planted fault must break one. A copy of the C++ by hand: change both.
  python -I model.py    0: no rule broken and every fault found
"""
import random
import sys

STEP, HEAP, FLOOR, KEPT, HISTORY = 128, 64, 512, 896, 600  # MB, frames
FAULTS = ('no choice by bytes', 'no choice by room', 'last scene kept behind the late turn', 'a new one while the first is short', 'a step counts at its first heap',
          'the last trace of a set left out of its hold', 'kept though no frame fits', 'first set grows in the second one\'s turn', 'no backoff')


def parts(first, last):
    return [(at, min(last - at, HEAP)) for at in range(first, last, HEAP)]


class Battle:
    def __init__(self, seed, fault):
        self.r = random.Random(seed)
        self.fault = fault
        self.broken = []
        r = self.r
        self.card = r.choice((3000, 5000, 9000, 20000))  # free beside the first set at the start
        self.limit = r.choice((1500, 4096, 6000))
        self.first = {'mapped': STEP, 'room': 32, 'scene': 0, 'whole': False}
        self.second = None
        self.coming = None      # {'step', 'mapped', 'room', 'parts', 'done', 'wait'}
        self.held = []          # (last scene that points at it, MB)
        self.scene = 0
        self.turn = 0
        self.kept = 1
        self.valid = False
        self.small = self.failures = self.again = self.made = self.first_failures = 0
        self.asked_back = -9
        self.short = False      # the first set's growth was refused and is still needed
        self.bytes = 0          # clusters_bytes_wanted_
        self.stuck = r.random() < .25  # this card never gives the first set more
        self.unused_since = 0
        self.given_in_short = 0
        self.no_answer = (r.randint(50, 350) if r.random() < .3 else 10**9)  # from here the driver answers no question about sizes

    def rule(self, holds, what):
        if not holds:
            self.broken.append(f'trace {self.scene}: {what}')

    def free(self):
        used = self.first['mapped'] + sum(size for _, size in self.held)
        used += self.second['heaps'] if self.second else 0
        used += self.coming['heaps'] if self.coming else 0
        return self.card - used

    def sized(self):
        have = self.second or {'mapped': 0, 'room': 0}
        return max(have['mapped'], min((self.bytes + 2 * STEP - 1) // STEP * STEP, self.limit)), self.first['room']

    def decide(self, row):
        frame, room, goes = self.scene, self.free(), False
        asked = self.asked_back + 2 >= frame
        free_worker = self.coming is None and (self.failures == 0 or self.again <= frame)

        def later():
            self.again = frame + (60 << min(self.failures, 6))
            self.failures += 1

        if self.second:
            goes = not row or asked or room < FLOOR
            self.given_in_short += goes and asked and self.short
            self.rule(self.given_in_short <= 1, 'given back again and again for one refused growth')
            mapped, clusters = self.sized()
            if not goes:
                need = len(parts(self.second['mapped'], mapped)) * HEAP
                if free_worker and (mapped > self.second['mapped'] or clusters > self.second['room']) and room >= need + KEPT:
                    self.coming = {'step': True, 'mapped': mapped, 'room': clusters, 'parts': parts(self.second['mapped'], mapped), 'done': 0, 'wait': self.r.randint(0, 5), 'heaps': need}
                elif self.small >= 2 and self.coming is None and self.fault != 'kept though no frame fits':
                    goes = True
                    if self.fault != 'no backoff':
                        later()
        if self.coming:
            c = self.coming
            c['bad'] = c.get('bad', False) or not row or asked
            c['wait'] -= 1
            if c['wait'] < 0:
                if c['step'] and goes:
                    pass  # with the set
                elif c['bad'] or room < FLOOR or (c['step'] and not self.second):
                    self.held.append((self.scene - 1, c['heaps']))
                    self.coming = None
                else:
                    if c['done'] < len(c['parts']):
                        c['done'] += 1
                    if c['done'] == len(c['parts']) or (self.fault == 'a step counts at its first heap' and c['step']):
                        self.rule(c['done'] == len(c['parts']), 'a set counts memory that no heap has')
                        have = self.second or {'mapped': 0, 'heaps': 0, 'scene': 0, 'whole': False}
                        self.rule(sum(size for _, size in c['parts']) == c['mapped'] - have['mapped'], 'the parts are not the bytes')
                        self.made += not c['step']
                        self.second = {**have, 'mapped': c['mapped'], 'room': c['room'], 'heaps': have['heaps'] + c['heaps']}
                        self.coming, self.small, self.unused_since = None, 0, 0
        elif not self.second and row and not asked and free_worker and not self.held and (not self.short or self.fault == 'a new one while the first is short'):
            mapped, clusters = self.sized()
            need = len(parts(0, mapped)) * HEAP
            if room >= need + KEPT:
                self.coming = {'step': False, 'mapped': mapped, 'room': clusters, 'parts': parts(0, mapped), 'done': 0, 'wait': self.r.randint(0, 5), 'heaps': need}
        self.kept = 2 if self.second and not goes else 1
        return goes

    def trace(self, row, wanted_bytes, wanted_room):
        self.scene += 1
        before = self.kept == 2
        last = (self.first, self.second)[self.turn]
        goes = self.decide(row)
        last = last if self.turn == 0 else (self.second or {'whole': False, 'scene': 0})
        self.valid = self.kept == 2 and before and last['whole'] and last['scene'] + 1 == self.scene
        if goes:
            heaps = self.second['heaps']
            if self.coming and self.coming['step']:
                heaps += self.coming['heaps']
                self.coming = None
            self.held.append((self.scene - (1 if self.fault == 'the last trace of a set left out of its hold' else 0), heaps))
            self.rule(self.held[-1][0] >= self.scene, 'memory let go while its scene can still be asked')
            self.second = None
        gone = [thing for thing in self.held if thing[0] + self.kept <= self.scene]
        self.held = [thing for thing in self.held if thing not in gone]
        if gone and self.asked_back >= 0:
            self.first_failures = 0
        # Record: the turn, the choice, the first set's growth.
        self.turn = 1 - self.turn if self.kept == 2 else 0
        no_answer = self.no_answer <= self.scene < self.no_answer + 200
        self.bytes = self.bytes if no_answer else wanted_bytes
        late = False
        if self.turn == 1:
            second = self.second
            if no_answer or (second['room'] < wanted_room and self.fault != 'no choice by room') or (second['mapped'] < min(wanted_bytes, self.limit) and self.fault != 'no choice by bytes'):
                self.small += 1
                late, self.turn = True, 0
                second['whole'], second['scene'] = False, 0
                if self.fault != 'last scene kept behind the late turn':
                    self.valid = False
            else:
                self.small = self.failures = 0
        if self.turn == 0 or self.fault == "first set grows in the second one's turn":
            self.rule(self.turn == 0, 'the first set grew in the other one\'s turn')
            need = min((wanted_bytes + STEP - 1) // STEP * STEP, self.limit) - self.first['mapped']
            self.first['room'] = max(self.first['room'], wanted_room)
            if need <= 0:
                self.short, self.given_in_short = False, 0
            elif self.first_failures == 0 or self.scene >= self.first_again:
                if not self.stuck and self.free() >= need:
                    self.first['mapped'] += need
                    self.short, self.first_failures, self.given_in_short = False, 0, 0
                else:
                    self.first_again = self.scene + (60 << min(self.first_failures, 6))
                    self.first_failures += 1
                    self.short, self.asked_back = True, self.scene
        written = (self.first, self.second)[self.turn]
        self.rule(not (self.valid and written['scene'] == self.scene - 1), 'the scene that is asked was built over')
        if self.turn == 1:
            self.rule(written['mapped'] >= min(wanted_bytes, self.limit) and written['room'] >= wanted_room, 'something is left out because of the second set')
        written.update(scene=self.scene, whole=True)
        self.rule(self.free() >= 0 or self.second is None or self.scene - self.asked_back < 3, 'the card is over its end')
        # While a step is on its way it may: a crowd that grows by more than a heap a trace is caught up with when it stops growing.
        self.unused_since = self.unused_since + 1 if self.second and late and not self.coming else 0
        self.rule(self.unused_since <= 2, 'a set stands that no frame can use and no step is coming')


def run(fault, battles, traces=400):
    broken = []
    for seed in range(battles):
        battle = Battle(seed, fault)
        crowd, target, row = 100, 100, True
        for at in range(traces):
            if battle.r.random() < .02:
                target = battle.r.choice((100, 300, 900, 1800, 3500, 5000))
            if battle.r.random() < .004:
                row = not row
            if battle.r.random() < .01:
                battle.card = max(battle.card + battle.r.choice((-2500, -900, 900, 2500)), battle.first['mapped'])
            crowd += max(min(target - crowd, 90), -300)
            battle.trace(row, crowd, 8 * ((crowd // 40) + 1))
        # Made and given back again and again: every start needs a reason, and most battles have a handful.
        battle.rule(battle.made <= 8, f'made {battle.made} times')
        broken += [f'battle {seed}, {line}' for line in battle.broken[:3]]
    return broken


def main():
    broken = run(None, 300)
    print('\n'.join(broken[:12]))
    missed = []
    for fault in FAULTS:
        found = run(fault, 300)
        print(f'planted: {fault}: {found[0] if found else "NOT FOUND"}')
        missed += [] if found else [fault]
    print(f"{'FAIL' if broken or missed else 'PASS'} last scene's room: {len(broken)} rules broken in 300 battles, {len(FAULTS) - len(missed)} of {len(FAULTS)} planted faults found")
    return 1 if broken or missed else 0


sys.exit(main())
