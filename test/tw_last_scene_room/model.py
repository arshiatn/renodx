"""The second set of last frame's scene as a state machine (rt_d3d12.hpp DecideLastScene, Record's choice, GiveLastSceneBack), without a card:
300 made-up battles of 400 traces, crowds that grow and leave or a view that jumps, a card that is short or refuses heaps, growths of the first
set that are refused at once or a few traces later on a worker, clusters without a size, a placed room on its way, committed buffers, a row that
goes off, a user that leaves; a card that refuses the first set's larger room alone, more repaired clusters, the second buffer of what moves, the
room at its most; a card that gives the first set's growth past its end, as Windows does. Behind each battle quiet traces in which the card gives
all: the set must come back (calm). And the sun by day: one question for all its room, a refused torches' memory, refused starts of its rays (Day),
and the bytes that leave with the set, behind the GPU's fence (Leaving). Each trace asks the rules below; each planted fault must break one. A copy
of the C++ by hand: change both. Not in the battles: the sun's own bytes in the set's need, the GPU's fence, ReSTIR PT, the pools and the placed
room asking the set back.
  python -I model.py    0: no rule broken and every fault found
"""
import random
import sys

STEP, HEAP, FLOOR, KEPT, HISTORY = 128, 64, 512, 896, 600  # MB, frames
FAULTS = ('no choice by bytes', 'no choice by room', 'last scene kept behind the late turn', 'a new one while the first is short', 'a heap comes without its place',
          'the last trace of a set left out of its hold', 'kept though no frame fits', 'first set grows in the second one\'s turn', 'no backoff',
          'given back while a larger room is coming', 'a frame that fits ends a refused step\'s wait', 'a refused step says short memory', 'the line stays though the frames fit',
          'a new one while the first grows', 'heap parts without tiled memory', 'sized before its clusters are counted', 'sized while sizes are missing',
          'a new one while a placed room is coming', 'kept though nobody asks', 'a new one while the larger room is on its worker',
          'given back for its memory without a wait', 'a frame that fits ends the wait of a set given back', 'the page is silent while a refusal waits',
          'the row chosen again waits on', 'a refusal at the most room is never forgotten', 'a growth of the first set never ends', 'the page is silent for a card with too little room',
          'the row switched off and on counts as a refusal', 'an old refusal of a step is never forgotten', 'the set stays though the card is nearly full',
          'the set leaves only at the last heaps')
DAY_FAULTS = ('the sun asks no more after a refusal', 'a sun left out asks for the scene all the same', 'the torches\' own wait is not in the question',
              'the rays\' starts are not in the question', 'the sun\'s memory does not wait for the scene')
LEAVING_FAULTS = ('a step thrown away names its set\'s bytes again', 'a set thrown away names buffers that were never made',
                  'what went in this very trace is not named')


def parts(first, last):
    return [(at, min(last - at, HEAP)) for at in range(first, last, HEAP)]


def grown_room(room, wanted, most):  # rt_cluster_places.hpp GrownRoom, in 1,024 clusters
    return room if wanted * 4 <= room * 3 else min((max(room * 3 // 2, wanted * 4 // 3) + 7) // 8 * 8, most)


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
        self.wanted_room = 0    # clusters_wanted_, the last request's
        self.stuck = r.random() < .25  # this card never gives the first set more
        self.unused_since = 0
        self.given_in_short = 0
        self.no_answer = (r.randint(50, 350) if r.random() < .3 else 10**9)  # from here the driver answers no question about sizes
        self.plants = r.random() < .5  # what outgrows the room has a still copy: the room is the worker's (grow_now), not the request's
        self.room_coming = None        # cluster_growing_: {'room', 'wait'}
        self.crowded = False
        self.refuses = (r.randint(20, 300) if r.random() < .3 else 10**9)  # from here the card refuses the second set's heaps for 150 traces
        self.step_refused = False      # last_scene_step_refused_
        self.answer = False            # last_scene_refused_, what the page says
        self.tiled = r.random() > .15  # else committed buffers: no heaps to place, each step a new pair beside the old
        self.counted = False           # clusters_bytes_wanted_ has a value
        self.unsized = 0               # the last request's clusters without a size; an opening has them
        self.unsized_until = r.randint(0, 40)
        self.placed = None             # placed_growing_: traces until it lands
        self.capacity = 0
        self.user = -9                 # last_scene_user_frame_
        self.growing = None            # clas_growing_: {'need', 'wait'}, the first set's growth ahead of need
        self.room_failures = self.room_again = 0  # cluster_ahead_retry_
        more = random.Random(seed + 10**6)  # its own numbers: the battles above stay what they were
        self.gives_bytes = self.stuck and more.random() < .5  # that card refuses the first set's larger room alone
        self.most_room = more.choice((128, 256, 10**6, 10**6))  # cluster_limit_
        self.repairs_from = more.randint(20, 300) if more.random() < .3 else 10**9  # more repaired clusters are wanted from here
        self.repaired = False
        self.moving_from = more.randint(20, 300) if more.random() < .3 else 10**9  # no second buffer for what moves while the set stands
        self.moving_until = self.moving_from + more.choice((100, 1000))
        self.returned = self.moving_wait = 0  # the rule's own count: the times a set was given back for its memory, and the first trace for a new one
        self.landed = 0                # last_scene_from_frame_
        self.row = False               # last_scene_row_
        self.lacked = False            # the rule's own: something was short of memory since the row was chosen
        self.quiet_from = 0            # the rule's own: from here a new refusal is the first one again
        self.owed = False              # the rule's own: a growth of the first set was refused and is needed still
        self.begun = self.thrown = self.begun_owed = 0
        self.room_owed = False         # the same for the room and the repairs
        self.begun_room = 0
        self.refusals = self.refused_until = 0  # the rule's own count: RTX Remix's wait (rtx_geometry_initializer.cpp:190-224)
        self.gives_past = more.random() < .5  # Windows pages rather than refuses: the first set's growth is given past the card's end
        self.floor = {'the set stays though the card is nearly full': -10**9, 'the set leaves only at the last heaps': HEAP}.get(fault, FLOOR)
        self.grew = self.over = self.over_most = 0  # the rule's own: the first set's growth in this trace, the traces past the card's end

    def rule(self, holds, what):
        if not holds:
            self.broken.append(f'trace {self.scene}: {what}')

    def free(self):
        used = self.first['mapped'] + sum(size for _, size, _ in self.held)
        used += self.second['heaps'] if self.second else 0
        used += self.coming['heaps'] if self.coming else 0
        return self.card - used

    def sized(self):
        have = self.second or {'mapped': 0, 'room': 0}
        return max(have['mapped'], min((self.bytes + 2 * STEP - 1) // STEP * STEP, self.limit)), self.first['room']

    def room_refused(self):  # ClusterRoomRefused
        return self.crowded and self.room_failures != 0 and (self.first['room'] < self.most_room or self.fault == 'a refusal at the most room is never forgotten')

    def parts(self, first, last):  # HeapParts
        return parts(first, last) if self.tiled or self.fault == 'heap parts without tiled memory' else []

    def step_bytes(self, first, last):  # LastSceneStepBytes
        return len(parts(first, last)) * HEAP if self.tiled else last

    def make(self, step, mapped, room, new, heaps):
        self.rule(self.scene >= self.refused_until, 'the card is asked again before a refusal\'s wait is over')
        self.rule(self.counted, 'a set is sized before its clusters are counted')
        self.rule(not self.unsized, 'a set is sized while its clusters wait for theirs')
        self.rule(step or self.placed is None, 'a set is begun that the placed room on its way makes useless')
        self.coming = {'step': step, 'mapped': mapped, 'room': room, 'parts': new, 'wait': self.r.randint(0, 5), 'heaps': heaps, 'back': False,
                       'capacity': self.capacity, 'off': False, 'asked': False}
        if not step:
            self.begun += 1
            self.begun_owed += self.owed
            self.begun_room += self.room_owed
            self.rule(self.begun_owed <= 1, 'more than one new set for one refused growth of the first')
            self.rule(self.begun_room <= 1, 'more than one new set for one refused room of the first')
            self.rule(self.growing is None and self.room_coming is None, 'a new set is begun while the card has not answered the first one')
            self.rule(self.scene >= self.moving_wait, 'a new set is begun before the wait of one given back for its memory is over')

    def decide(self, row):
        frame, room, goes = self.scene, self.free(), False
        asked = self.asked_back + 2 >= frame
        chosen, self.row = row and not self.row, row
        if chosen:
            self.failures = self.failures if self.fault == 'the row chosen again waits on' else 0
            self.refusals = self.refused_until = self.returned = self.moving_wait = 0
            self.lacked = False
        if not row:
            self.counted = False
        wanted = row and self.user == frame - 1
        free_worker = (self.coming is None and (self.counted or self.fault == 'sized before its clusters are counted')
                       and (not self.unsized or self.fault == 'sized while sizes are missing') and (self.failures == 0 or self.again <= frame))
        first_growing = ((self.room_coming is not None and self.fault != 'a new one while the larger room is on its worker') or self.growing is not None
                         or (self.fault == 'a growth of the first set never ends' and frame > 200)) and self.fault != 'a new one while the first grows'
        waits = self.failures != 0 and self.again > frame
        self.rule(not (chosen and waits), 'the row is chosen again and waits for an old refusal')
        self.answer = wanted and (self.answer or (not self.second and waits and self.fault != 'the page is silent while a refusal waits'))

        def later(short=True):
            self.rule(not self.second or frame < max(self.quiet_from, self.landed + HISTORY) + 3 or self.failures == 0, 'an old refusal makes a new wait longer')
            self.again = frame + (60 << min(self.failures, 6))
            self.failures += 1
            self.quiet_from, self.lacked = self.again + HISTORY, self.lacked or short

        if self.second:
            used = self.user + HISTORY >= frame or self.fault == 'kept though nobody asks'
            goes = not row or not used or asked or room < self.floor
            self.answer = wanted if goes else self.answer
            if goes and (asked or room < self.floor):
                self.returned = 0 if frame >= self.landed + HISTORY else self.returned
                self.moving_wait = frame + (60 << min(self.returned, 6))
                self.returned += 1
                if self.fault != 'given back for its memory without a wait':
                    later()
            self.given_in_short += goes and asked and self.short
            self.rule(self.given_in_short <= 1, 'given back again and again for one refused growth')
            mapped, clusters = self.sized()
            if not goes:
                need = self.step_bytes(self.second['mapped'], mapped)
                if free_worker and (mapped > self.second['mapped'] or clusters > self.second['room']) and room >= need + KEPT:
                    self.make(True, mapped, clusters, self.parts(self.second['mapped'], mapped), need)
                elif (self.small >= 2 and self.coming is None and not self.unsized and self.fault != 'kept though no frame fits'
                      and (self.room_coming is None or self.fault == 'given back while a larger room is coming')):
                    self.rule(self.room_coming is None, 'given back though a larger room is coming')
                    goes, self.answer = True, wanted
                    if self.fault != 'no backoff':
                        later()
        # The count of refusals ends with a set that has stood, not with one that fits a frame.
        stood = frame >= self.landed + HISTORY or self.fault == 'a frame that fits ends the wait of a set given back'
        old = frame >= self.again + HISTORY and self.fault != 'an old refusal of a step is never forgotten'
        if self.second and not goes and self.small == 0 and stood and (not self.step_refused or old or self.fault == 'a frame that fits ends a refused step\'s wait'):
            self.failures = 0
        if self.coming:
            c = self.coming
            c['off'], c['asked'] = c['off'] or not row, c['asked'] or asked
            c['wait'] -= 1
            if c['wait'] < 0 and not c['back'] and self.refuses <= self.scene < self.refuses + 150 and (c['parts'] or not self.tiled):
                # The worker comes back with nothing: CreateHeap refused, whatever the card's own number says.
                self.coming = None
                self.answer = wanted and (goes or not self.second or self.small != 0 or self.fault == 'a refused step says short memory')
                self.step_refused = self.second is not None
                self.refusals = 0 if frame >= self.refused_until + HISTORY else self.refusals
                self.refused_until = frame + (60 << min(self.refusals, 6))
                self.refusals += 1
                later()
            elif c['wait'] < 0:
                c['back'] = True
                if c['step'] and goes:
                    pass  # with the set
                elif c['off'] or c['asked'] or room < self.floor or (not self.second if c['step'] else c['capacity'] != self.capacity):
                    self.held.append((self.scene - 1, c['heaps'], True))
                    self.thrown += not c['step']
                    short = c['asked'] or room < self.floor
                    if (row and not c['step'] and (short or (c['off'] and self.fault == 'the row switched off and on counts as a refusal'))
                            and self.fault != 'given back for its memory without a wait'):
                        later(short)
                    self.coming = None
                else:
                    # The worker has given a new set's heaps their places, this trace gives a step's theirs, all at once.
                    placed = c['parts'][:-1] if self.fault == 'a heap comes without its place' else c['parts']
                    self.rule(self.tiled or not placed, 'a heap gets its place that nobody made')
                    have = self.second or {'mapped': 0, 'heaps': 0, 'scene': 0, 'whole': False}
                    self.rule(not self.tiled or sum(size for _, size in placed) == c['mapped'] - have['mapped'], 'a set counts memory that no heap has')
                    if not self.tiled and c['step']:
                        self.held.append((self.scene, have['heaps'], False))
                        have = {**have, 'heaps': 0}
                    self.made += not c['step']
                    self.second = {**have, 'mapped': c['mapped'], 'room': c['room'], 'heaps': have['heaps'] + c['heaps']}
                    self.coming, self.small, self.unused_since = None, 0, 0
                    self.landed = self.landed if c['step'] else frame
                    self.answer = self.step_refused = False
                    self.refusals = 0
        elif not self.second and wanted and (self.short or self.room_refused()) and self.fault != 'a new one while the first is short':
            self.answer = True
        elif (not self.second and wanted and not asked and free_worker and not first_growing and not any(last for _, _, last in self.held)
              and (self.placed is None or self.fault == 'a new one while a placed room is coming')):
            mapped, clusters = self.sized()
            need = self.step_bytes(0, mapped)
            self.answer = room < need + KEPT and self.fault != 'the page is silent for a card with too little room'
            if room >= need + KEPT:
                self.make(False, mapped, clusters, self.parts(0, mapped), need)
        self.rule(not (self.answer and self.second and not goes and self.small == 0), 'the page says short memory while the frames fit the set')
        self.rule(self.answer or not wanted or self.second or self.coming or not (waits or (free_worker and not asked and not first_growing and self.placed is None
                                                                                         and not any(last for _, _, last in self.held))),
                  'no set for want of memory and the page says nothing')
        self.rule(self.failures == 0 or self.again <= frame or self.lacked, 'the set waits though nothing was short of memory')
        self.kept = 2 if self.second and not goes else 1
        return goes

    # The first set got its growth, or the card refused it. It asks for no free room, like RTX Remix's needed buffers (rtx_accel_manager.cpp:476-505).
    def grown(self, need):
        if (not self.stuck or self.gives_bytes) and (self.free() >= need or self.gives_past):
            self.first['mapped'] += need
            self.grew += need
            self.short, self.owed, self.first_failures, self.given_in_short, self.begun_owed = False, False, 0, 0, 0
        else:
            self.first_again = self.scene + (60 << min(self.first_failures, 6))
            self.first_failures += 1
            self.short, self.owed, self.asked_back = True, True, self.scene

    def trace(self, row, wanted_bytes, wanted_room, asks=True):
        self.scene += 1
        self.grew = 0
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
            self.held.append((self.scene - (1 if self.fault == 'the last trace of a set left out of its hold' else 0), heaps, True))
            self.rule(self.held[-1][0] >= self.scene, 'memory let go while its scene can still be asked')
            self.second = None
        gone = [thing for thing in self.held if thing[0] + self.kept <= self.scene]
        self.held = [thing for thing in self.held if thing not in gone]
        if any(last for _, _, last in gone) and self.asked_back >= 0:  # EndClusterWaits
            self.first_failures = self.room_failures = 0
            self.short = False
        # Record: the turn, the worker's room, the choice, the first set's growth.
        self.turn = 1 - self.turn if self.kept == 2 else 0
        if self.room_coming:
            self.room_coming['wait'] -= 1
            if self.room_coming['wait'] < 0 and self.stuck:
                self.room_coming = None
                self.room_again = self.scene + (60 << min(self.room_failures, 6))
                self.room_failures += 1
                self.asked_back, self.room_owed = self.scene, self.crowded
            elif self.room_coming['wait'] < 0:
                more = self.room_coming['room'] > self.first['room']
                self.repaired = self.repaired or self.room_coming['repairs']
                self.first['room'], self.room_coming = max(self.first['room'], self.room_coming['room']), None
                if more:  # more repairs alone are no answer to a refused room
                    self.room_failures, self.room_owed, self.begun_room = 0, False, 0
        if self.placed is not None:
            self.placed -= 1
            if self.placed < 0:
                self.placed, self.capacity = None, self.capacity + 1
        elif self.r.random() < .01:
            self.placed = self.r.randint(0, 3)
        waits = self.room_failures != 0 and self.scene < self.room_again
        grown = grown_room(self.first['room'], self.wanted_room, self.most_room) if self.crowded else self.first['room']
        repairs = self.scene >= self.repairs_from and not self.repaired
        if not waits and self.room_coming is None and (grown > self.first['room'] or repairs):
            self.room_coming = {'room': grown, 'repairs': repairs, 'wait': self.r.randint(0, 3)}
        self.wanted_room = wanted_room
        no_answer = self.no_answer <= self.scene < self.no_answer + 200
        if self.scene > self.unsized_until and self.r.random() < .004:
            self.unsized_until = self.scene + self.r.randint(1, 20)
        self.unsized = self.scene <= self.unsized_until
        at_most = wanted_bytes * (2 if self.unsized else 1)
        if row and not no_answer:
            self.bytes, self.counted = at_most, True
        late = False
        if self.turn == 1:
            second = self.second
            if no_answer or (second['room'] < min(wanted_room, self.most_room) and self.fault != 'no choice by room') or (second['mapped'] < min(at_most, self.limit) and self.fault != 'no choice by bytes'):
                self.small += 1
                late, self.turn = True, 0
                second['whole'], second['scene'] = False, 0
                if self.fault != 'last scene kept behind the late turn':
                    self.valid = False
            else:
                self.small = 0
                self.answer = self.answer and self.fault == 'the line stays though the frames fit'
        if self.kept == 2 and self.moving_from <= self.scene < self.moving_until:  # build_dynamic: no memory for its second buffer
            self.asked_back, self.valid = self.scene, False
        if self.growing:
            self.growing['wait'] -= 1
            if self.growing['wait'] < 0:
                self.growing = self.grown(self.growing['need'])
        if self.turn == 0 or self.fault == "first set grows in the second one's turn":
            self.rule(self.turn == 0, 'the first set grew in the other one\'s turn')
            need = min((wanted_bytes + STEP - 1) // STEP * STEP, self.limit) - self.first['mapped']
            if not self.plants:
                self.first['room'] = max(self.first['room'], min(wanted_room, self.most_room))  # inside the request; plants stand still until the worker's comes
            if need <= 0:
                self.short, self.owed, self.given_in_short, self.begun_owed = False, False, 0, 0
            elif self.growing is None and (self.first_failures == 0 or self.scene >= self.first_again):
                if self.plants:
                    self.growing = {'need': need, 'wait': self.r.randint(0, 2)}
                else:
                    self.grown(need)
        self.crowded = wanted_room * 4 > self.first['room'] * 3
        if not self.crowded or self.first['room'] >= self.most_room:  # nothing more is asked
            self.room_owed, self.begun_room = False, 0
        written = (self.first, self.second)[self.turn]
        self.rule(not (self.valid and written['scene'] == self.scene - 1), 'the scene that is asked was built over')
        if self.turn == 1:
            self.rule(written['mapped'] >= min(wanted_bytes, self.limit) and written['room'] >= min(wanted_room, self.most_room), 'something is left out because of the second set')
        written.update(scene=self.scene, whole=True)
        # RTX Remix's optional memory reacts one frame later and keeps 512 MiB for swings (rtx_opacity_micromap_manager.h:57-64): only a jump past those
        # may put the card over its end, and only until the set's memory is back (the GPU's fence, two traces more, is not in the model).
        self.rule(self.free() >= 0 or self.second is None or self.grew > FLOOR, 'the card is over its end though the first set grew by no more than is kept free')
        self.over = self.over + 1 if self.free() < 0 and (self.second or any(last for _, _, last in self.held)) else 0
        self.over_most = max(self.over_most, self.over)
        self.rule(self.over <= 2, 'the card stays over its end while the optional set holds memory')
        # While a step or a larger room is on its way it may: a crowd that outgrows each step is caught up with when it stops growing.
        self.unused_since = self.unused_since + 1 if self.second and late and not self.coming and not self.room_coming and not self.unsized else 0
        self.rule(self.unused_since <= 2, 'a set stands that no frame can use and nothing is coming')
        self.user = self.scene if asks else self.user
        self.rule(not self.second or self.user + HISTORY + 1 >= self.scene, 'a set stands that nobody asked for 600 traces')


    def calm(self, crowd):
        """The card gives all from here on, the row is on and somebody asks. First a crowd past the most room for 20 traces, then one that fits."""
        self.card, self.stuck, self.no_answer, self.refuses, self.moving_from = 40000, False, 10**9, 10**9, 10**9
        start, whole = self.scene, 0
        while whole < 10 and self.scene < start + 4400:  # the longest wait, 3,840, and the making
            if self.most_room < 10**6:
                room = self.most_room if self.scene < start + 20 else self.most_room * 4 // 5
                self.trace(True, crowd, room)
            else:
                self.trace(True, crowd, 8 * ((crowd // 40) + 1))
            whole = whole + 1 if self.kept == 2 and self.small == 0 else 0
        self.rule(whole == 10, 'the card gives all and the set never comes back')


class Refusal:
    """rt_d3d12.hpp MemoryRefusal: asked again after 60 frames, then after twice as long each time, at once for less."""

    def __init__(self):
        self.bytes, self.failures, self.next = 10**9, 0, 0

    def waits(self, needed, at):
        return needed >= self.bytes and at < self.next

    def refused(self, needed, at):
        self.bytes, self.next, self.failures = needed, at + (60 << min(self.failures, 6)), self.failures + 1


class Day:
    """The sun alone, no torch (rt_d3d12.hpp Record, `sun_asked` to `di_sun`). One question comes before anything is made or marked: room for all its
    memory still lacks (RTXDI's part, 664 MB, and its rays' starts, 126) with 896 MB left free, not asked while a refusal of either waits. Refused, the
    sun marks no user of the kept scene; passed, it does, the scene stands a few traces later, and only then the memory is made, the starts behind the
    rest. The driver may refuse RTXDI's part until trace `free` and the starts until `starts_free`, whatever the card's number says. Who marks nothing
    lets the scene go after 600 traces, and RTXDI's part too. The number never falls so low that the scene goes for its memory: that is Battle's."""
    RTXDI, STARTS = 664, 126

    def __init__(self, seed, fault):
        r = random.Random(seed)
        self.free, first, making = r.choice((40, 200, 700, 2000)), r.randint(5, 30), r.randint(1, 6)
        starts_free = random.Random(seed + 10**6).choice((0, 0, 200, 2500))  # its own numbers: the days above stay what they were
        more = random.Random(seed + 2 * 10**6)  # the card's room: these too
        scene = more.choice((500, 900))
        rooms = [scene + more.choice((700, 1600, 2400, 20000)), scene + more.choice((1600, 2400, 20000)), 20000]  # MB free with nothing of ours
        turn, room_free = more.choice((30, 300, 800)), more.choice((0, 0, 400, 1500))
        last_free = max(self.free, starts_free, room_free)
        rtxdi, starts = Refusal(), Refusal()  # di_refusal_, di_sun_refusal_
        user, stands, held, lands, used, before = -9, False, False, None, 0, 0
        self.back = self.due = self.short = self.early = None
        self.begun = self.failures = self.idle = idle = 0
        for at in range(first, 12000):
            if at == max(first, last_free):
                self.due = max(rtxdi.next, starts.next, at) + making + 2
            held = held and used + HISTORY >= at  # ExpireHistory
            missing = (0 if held else self.RTXDI) + self.STARTS
            room = rooms[2 if at >= room_free else int(at >= turn)] - (self.RTXDI if held else 0)
            # DecideLastScene, by the smaller of two numbers. What its worker has begun lands, wanted or not.
            stands = stands and user + HISTORY >= at
            if lands == at:
                stands, lands = True, None
            elif not stands and lands is None and user == at - 1 and min(room, before) >= scene + (0 if starts.waits(missing, at) else missing) + KEPT:
                self.begun += 1
                lands = at + making
            before = room
            room -= scene if stands or lands is not None else 0
            # The question, then the mark.
            question = missing - (self.STARTS if fault == DAY_FAULTS[3] else 0)
            left_out = ((fault != DAY_FAULTS[2] and rtxdi.waits(0 if held else self.RTXDI, at)) or starts.waits(question, at)
                        or (fault == DAY_FAULTS[0] and rtxdi.failures + starts.failures != 0))
            if not left_out and room < question + KEPT:
                starts.refused(question, at)
                self.failures += 1
                left_out = True
            if not left_out or fault == DAY_FAULTS[1]:
                user = at
            sun_in = not left_out and (stands or fault == DAY_FAULTS[4])
            idle = idle + 1 if stands and (not sun_in or rtxdi.waits(0 if held else self.RTXDI, at)) else 0
            self.idle = max(self.idle, idle)
            # EnsureDi, then the starts.
            if not sun_in or (not held and rtxdi.waits(self.RTXDI, at)):
                continue
            if not held and at < self.free:
                rtxdi.refused(self.RTXDI, at)
                self.failures += 1
                continue
            self.early = at if self.early is None and not stands else self.early
            self.short = at if self.short is None and room < missing + KEPT else self.short
            held, used = True, at
            if starts.waits(self.STARTS, at):
                continue
            if at >= starts_free:
                self.back = at
                break
            starts.refused(self.STARTS, at)
            self.failures += 1
        self.free = last_free

    def broken(self):
        if self.early is not None:
            return f'the sun\'s memory is made at trace {self.early} and no scene of last frame stands'
        if self.short is not None:
            return f'the sun\'s memory is made at trace {self.short} with less than {KEPT} MB left free'
        if self.back is None:
            return f'the memory is free from trace {self.free} on and the sun never comes back'
        if self.due is not None and self.back > self.due:  # none: it was back before the last refusal could end
            return f'the sun is back at trace {self.back}, due at {self.due}'
        if self.idle > HISTORY + 1:
            return f'the scene stands {self.idle} traces and nobody reads it'
        return f'{self.begun} sets begun for {self.failures} refusals' if self.begun > self.failures + 1 else None


class Leaving:
    """The set goes and a step of it comes back from its worker a few traces later, or a whole set is thrown away as it came. The card's number is one
    trace old. That number and the bytes named beside it (LastSceneSpare) make what is free in the end, in each trace until all has gone: with more
    named an asker is told yes without the room, with fewer no although it comes."""

    def __init__(self, seed, fault):
        r = random.Random(seed)
        lag, step, size = r.randint(1, 3), r.random() < .6, HEAP * r.randint(8, 50)  # traces until the fence has passed a request
        thrown, moving = (11 + r.randint(0, 5), HEAP * r.randint(1, 3)) if step else (10, size), r.randint(20, 200)
        held, releases, old_number, left, went, ended = [], [], 0, 0, 0, 0
        end = (size if step else 0) + thrown[1]
        self.broken = None
        for at in range(10, 30):
            leaving = ended == at or held or releases
            if at == thrown[0]:  # ThrowLastSceneAway
                left = (left if step and leaving else 0) + thrown[1] + (0 if step else moving)
                releases.append((at, thrown[1]))
            if step and at == 10:  # GiveLastSceneBack
                left = size
                held.append(size)
            elif held:
                releases.append((at, held.pop()))
            gone = [mb for value, mb in releases if value <= at - lag]
            releases = [thing for thing in releases if thing[0] > at - lag]
            if gone:
                went, ended = sum(gone), at
            named = (went if ended == at and fault != LEAVING_FAULTS[2] else 0) + sum(held) + sum(mb for _, mb in releases)
            if fault == LEAVING_FAULTS[0 if step else 1] and (ended == at or held or releases):
                named = left
            coming = end - (thrown[1] if at < thrown[0] else 0)  # a step that is still with its worker names nothing yet
            if old_number + named != coming and self.broken is None:
                self.broken = f'trace {at}: {old_number} MB free and {named} named, {coming} in the end'
            old_number += sum(gone)


def run(fault, battles, counts=None):
    broken = []
    for seed in range(battles):
        battle = Battle(seed, fault)
        # A third each: a crowd that comes into view, one that grows slowly (a step is due while the frames still fit), a view that jumps.
        crowd, target, row, most = 100, 100, True, (90, 3, 5000)[seed % 3]
        # Every tenth: whoever asks for the scene leaves for longer than it is kept. Another tenth: a calm battle, in which the card
        # refuses a step of a set that has stood; in half of them the crowd leaves then, and long after somebody asks for the set's memory.
        leaves, late = seed % 10 == 9, seed % 10 == 4
        old = late and seed % 20 == 4
        traces = 2400 if old else (1200 if leaves or late else 400)
        if late:
            battle.card, battle.stuck, battle.refuses, battle.moving_from, battle.no_answer = 40000, False, 800, 10**9, 10**9
        if old:
            battle.moving_from, battle.moving_until = 2200, 2201
        for at in range(traces):
            if battle.r.random() < .02:
                target = battle.r.choice((100, 300, 900, 1800, 3500, 5000))
            target = 100 if old and at >= 950 else target
            if battle.r.random() < .004 and not late:
                row = not row
            if battle.r.random() < .01 and not late:
                battle.card = max(battle.card + battle.r.choice((-2500, -900, 900, 2500)), battle.first['mapped'])
            crowd += max(min(target - crowd, most), -max(most, 300))
            # Every seventh: a crowd at the edge of what the set holds, more in every third trace.
            seen = crowd + (400 if seed % 7 == 6 and at % 3 == 0 else 0)
            battle.trace(row, seen, 8 * ((seen // 40) + 1), not leaves or not 200 < at < 1000)
        # Made and given back again and again: every start needs a reason, and most battles have a handful.
        battle.rule(battle.made <= traces // 50, f'made {battle.made} times')
        if counts is not None:
            counts.append((battle.stuck, battle.begun, battle.thrown, battle.over_most))
        if not leaves:
            battle.calm(crowd)
        broken += [f'battle {seed}, {line}' for line in battle.broken[:3]]
        if fault and broken:
            break  # one is enough to have found it
    return broken


def main():
    counts = []
    broken = run(None, 300, counts)
    days = [Day(seed, None).broken() for seed in range(300)]
    broken += [f'day {seed}, {line}' for seed, line in enumerate(days) if line]
    broken += [f'leaving {seed}, {line}' for seed, line in enumerate(Leaving(seed, None).broken for seed in range(300)) if line]
    print('\n'.join(broken[:12]))
    for stuck in (True, False):
        begun, thrown = ([row[at] for row in counts if row[0] == stuck] for at in (1, 2))
        print(f"{'the card refuses the first set' if stuck else 'the card gives'}: {len(begun)} battles, new sets begun {sum(begun) / len(begun):.2f} each (most {max(begun)}), "
              f'thrown away as they came {sum(thrown) / len(thrown):.2f} (most {max(thrown)})')
    over = [row[3] for row in counts if row[3]]
    print(f'the card past its end while the set leaves: in {len(over)} of {len(counts)} battles, at most {max(over, default=0)} traces')
    missed = []
    for fault in FAULTS:
        found = run(fault, 6000)  # up to: some need a crowd that leaves in the very trace a step is refused
        print(f'planted: {fault}: {found[0] if found else "NOT FOUND"}')
        missed += [] if found else [fault]
    for fault in DAY_FAULTS:
        found = next((line for line in (Day(seed, fault).broken() for seed in range(300)) if line), None)
        print(f'planted: {fault}: {found or "NOT FOUND"}')
        missed += [] if found else [fault]
    for fault in LEAVING_FAULTS:
        found = next((line for line in (Leaving(seed, fault).broken for seed in range(300)) if line), None)
        print(f'planted: {fault}: {found or "NOT FOUND"}')
        missed += [] if found else [fault]
    faults = len(FAULTS) + len(DAY_FAULTS) + len(LEAVING_FAULTS)
    print(f"{'FAIL' if broken or missed else 'PASS'} last scene's room: {len(broken)} rules broken in 300 battles, 300 days and 300 leavings, {faults - len(missed)} of {faults} planted faults found")
    return 1 if broken or missed else 0


sys.exit(main())
