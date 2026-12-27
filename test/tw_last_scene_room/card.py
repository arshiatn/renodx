"""Three starts on the card for the second set of last frame's scene (rt_d3d12.hpp DecideLastScene), each with a planted fault that must be red. The
rules without a card are model.py's; here the C++ itself runs, in the live harness, with lab words this file writes into a copy of the helper.
  python -I card.py lab <a copy's dlaa_helper folder>   the lab words and planted faults (never committed, never shipped)
  python -I card.py rows                                 name|helper arguments|words, one start a line
  python -I card.py judge <folder with <name>.txt.helper.log> [<name> ...]   all starts, or these
  python -I card.py self                                 the judge on made-up logs: right ones green, each fault red

THE BARS, written before the first run (12-27). A trace is a frame here. "Page" is RT_DI_OK_SHORT_HISTORY, what the page's line reads.
 first   D3D12's debug layer on, small: no error of it, and a set stands. Red: nothing else is started.
 grass   Each second buffer of the drawn grass is refused, so each set is given back a trace after it came. The set comes back after 60 frames at the
         earliest, then 120, 240, 480 (RTX Remix a437ee8 rtx_geometry_initializer.cpp:190-224), at most 30 later than that; the page says so
         in every trace of the wait. With that law 7 sets are begun in 4,000 traces (bar: under 10), 4 to 6 in the 1,060 played.
         Fault: a set given back for its memory waits for nothing.
 limit   Room for 49,152 clusters at most, 45,000 wanted, the first larger room refused once. The room reaches its most a step a frame. Then the set
         comes within 100 traces, stands to the end, and the page says nothing from there on. It comes whole, so it is kept at most 5 traces behind
         its begin; with a heap a trace it was the number of its heaps and more, 7 to 11.
         Fault: that refusal is never forgotten, though no larger room can be asked for.
 row     Keep Last Frame's Scene Off for 5 traces and On again while the first set is with its worker. The set is thrown away as it comes, the next
         one is begun at most 10 traces later, and the page says nothing in the whole run.
         Fault: thrown away counts as a refusal.
No bar counts from the start: a battle's first set may be begun some 60 traces later than today (behind the first Light Bounce).
"""
import pathlib
import re
import sys

LIMIT, CROWD, SOON = 49152, 45000, 5
WAIT, SLACK = 60, 30
BASE = 'HARNESS_DI=1 HARNESS_LIGHT_STRESS=26 RENODX_TW_TEST_TORCH_PICKER=rtxdi HARNESS_SCENE_FLAGS=65536'  # 65536: RT_SCENE_KEEP_LAST
GRASS = f'{BASE} HARNESS_DRAWN_GRASS=4 RENODX_TW_LAB_LAST=grass'
CLUSTERS = f'{BASE} HARNESS_QUAD_STRESS={CROWD} RENODX_TW_TEST_CLUSTER_LIMIT={LIMIT} RENODX_TW_TEST_ROOM=32768,1'
ROW = f'{BASE} RENODX_TW_LAB_LAST=row'
ROWS = (('first', 90, f'{BASE} HARNESS_DRAWN_GRASS=2 RENODX_TW_D3D12_DEBUG=1'),
        ('limit', 180, CLUSTERS), ('limit_fault', 180, f'{CLUSTERS} RENODX_TW_LAB_LAST_FAULT=limit'),
        ('row', 180, ROW), ('row_fault', 180, f'{ROW} RENODX_TW_LAB_LAST_FAULT=row'),
        ('grass_fault', 300, f'{GRASS} RENODX_TW_LAB_LAST_FAULT=grass'), ('grass', 1060, GRASS))

DECIDE = '  [[nodiscard]] bool DecideLastScene(const dlaa_bridge::Shared& shared, uint32_t version) {\n'
KEEP = '(shared.rt_scene_flags & dlaa_bridge::RT_SCENE_KEEP_LAST) != 0'
READY = '      if (last_scene_making_.valid() && last_scene_making_.wait_for('
CAPACITY = '      sized.capacity = ((top_bytes != 0) ? placed_capacity_ : 0);\n'
CLEARED = '      di_ok_.fetch_and(~dlaa_bridge::RT_DI_OK_SHORT_HISTORY);\n    }\n'
BUFFER = '          if (!dynamic->blas[target]) {\n            dynamic->bytes[target] = 0;\n'
GIVEN = '        if (asked_back || room.bytes < VIDEO_ROOM_FLOOR) {\n'
AT_MOST = 'clusters_crowded_ && cluster_room_ < cluster_limit_ && ('
THROWN = '        if (row && !step && (last_scene_asked_meanwhile_ || room.bytes < VIDEO_ROOM_FLOOR)) {\n'
LAB = (
    (DECIDE, r'''  // Lab words (test/tw_last_scene_room/card.py).
  static bool LabWord(const wchar_t* variable, std::wstring_view word) {
    std::array<wchar_t, 16> value = {};
    GetEnvironmentVariableW(variable, value.data(), static_cast<DWORD>(value.size()));
    return word == value.data();
  }
  static bool LabFault(std::wstring_view word) { return LabWord(L"RENODX_TW_LAB_LAST_FAULT", word); }
  void LabSay(std::string_view what) { slow_report_ += std::format("{}[TW ray tracing] Lab: {} at trace {}.", (slow_report_.empty() ? "" : "\n"), what, scene_); }
  uint64_t lab_begun_ = 0;  // the trace in which the battle's first set was begun
  // The row Off from 3 to 7 traces behind that, the worker's answer held until 12.
  [[nodiscard]] bool LabRowOff() const { return LabWord(L"RENODX_TW_LAB_LAST", L"row") && lab_begun_ != 0 && scene_ >= lab_begun_ + 3 && scene_ <= lab_begun_ + 7; }
  [[nodiscard]] bool LabHolds() const { return LabWord(L"RENODX_TW_LAB_LAST", L"row") && lab_begun_ != 0 && scene_ < lab_begun_ + 12; }
''' + DECIDE),
    (KEEP, KEEP + ' && !LabRowOff()'),
    (READY, READY.replace('last_scene_making_.valid()', 'last_scene_making_.valid() && !LabHolds()')),
    (CAPACITY, '''      if (top_bytes != 0) {
        LabSay("a set begun");
        if (lab_begun_ == 0) lab_begun_ = scene_;
      }
''' + CAPACITY),
    (CLEARED, CLEARED + '''    LabSay(std::format("frame {} page {} kept {} row {} asked {} crowd {} room {} of {}", shared.rt_frame,
                       (di_ok_.load() & dlaa_bridge::RT_DI_OK_SHORT_HISTORY) != 0 ? 1 : 0, scenes_kept_, last_scene_row_ ? 1 : 0,
                       (last_scene_row_ && last_scene_user_frame_ + 1 == shared.rt_frame) ? 1 : 0, clusters_wanted_, cluster_room_, cluster_limit_));
'''),
    (BUFFER, '''          if (target != source && dynamic != &units_ && LabWord(L"RENODX_TW_LAB_LAST", L"grass")) {
            dynamic->blas[target].Reset();  // made just now, in no list
            LabSay("the grass's second buffer refused");
          }
''' + BUFFER),
    (GIVEN, GIVEN.replace('(asked_back || room.bytes < VIDEO_ROOM_FLOOR)', '(!LabFault(L"grass") && (asked_back || room.bytes < VIDEO_ROOM_FLOOR))')),
    (AT_MOST, AT_MOST.replace('cluster_room_ < cluster_limit_', '(cluster_room_ < cluster_limit_ || LabFault(L"limit"))')),
    (THROWN, THROWN.replace('(last_scene_asked', '(LabFault(L"row") || last_scene_asked')),
)


def lab(folder):
    path = pathlib.Path(folder) / 'rt_d3d12.hpp'
    raw = path.read_bytes().decode('utf-8')
    text = raw.replace('\r\n', '\n')
    for old, new in LAB:
        if text.count(old) != 1:
            sys.exit(f'{text.count(old)} times in {path}, 1 wanted: {old.strip()[:110]}')
        text = text.replace(old, new)
    path.write_bytes(text.replace('\n', '\r\n' if '\r\n' in raw else '\n').encode('utf-8'))
    print(f'{len(LAB)} lab places laid into {path}')


class Log:
    """One start's helper log."""

    def __init__(self, text):
        self.text = text
        tell = r'Lab: frame (\d+) page (\d) kept (\d) row (\d) asked (\d) crowd (\d+) room (\d+) of (\d+) at trace (\d+)\.'
        numbers = [[int(number) for number in found] for found in re.findall(tell, text)]
        self.traces = {found[8]: dict(zip(('frame', 'page', 'kept', 'row', 'asked', 'crowd', 'room', 'limit'), found)) for found in numbers}
        self.steady = bool(numbers) and [found[0] - found[8] for found in numbers] == [numbers[0][0] - numbers[0][8]] * len(numbers) and len(self.traces) == len(numbers)
        self.begun = self.at(r'Lab: a set begun')
        self.refused = self.at(r"Lab: the grass's second buffer refused")
        self.kept = self.at(r"Last frame's scene: kept from now on")
        self.given = self.at(r"Last frame's scene: given back for its memory")
        self.left = self.at(r"Last frame's scene: given back[^\n]*?")
        self.thrown = self.at(r"Last frame's scene: thrown away as it came")

    def at(self, what):
        return [int(number) for number in re.findall(what + r' at trace (\d+)', self.text)]

    def pages(self, first, last):
        """The page's word in the traces first .. last in which the row is on and torches ask."""
        return [here['page'] for trace, here in self.traces.items() if first <= trace <= last and here['asked']]


def judge_first(log, traces):
    errors = re.findall(r'D3D12: (?:ERROR|CORRUPTION)[^\n]*', log.text)
    return {'set-up': ('debug layer on' in log.text, 'the debug layer is on'),
            'layer': (not errors, f'{len(errors)} errors of the debug layer {errors[:1]}'),
            'set': (bool(log.kept) and not log.left, f'kept at {log.kept}, given back at {log.left}')}


def judge_grass(log, traces):
    waits = [begun - given for given, begun in zip(log.given, log.begun[1:])]
    law = [WAIT << min(index, 6) for index in range(len(waits))]
    silent = sum(log.pages(given, begun - 1).count(0) for given, begun in zip(log.given, log.begun[1:]))
    return {'set-up': (len(log.refused) >= 2 and len(log.begun) >= 2 and log.left == log.given,
                       f'{len(log.refused)} second buffers refused, {len(log.begun)} sets begun, all given back for their memory'),
            'wait': (all(least <= wait <= least + SLACK for wait, least in zip(waits, law)), f'waited {waits[:8]}, wanted {law[:8]}'),
            'count': (traces < 1000 or 4 <= len(log.begun) <= 6, f'{len(log.begun)} sets begun in {traces} traces'),
            'page': (silent == 0, f'the page is silent in {silent} traces of a wait')}


def judge_limit(log, traces):
    refusals = re.findall(r'No memory for a room of (\d+) clusters', log.text)
    full = [trace for trace, here in log.traces.items() if here['room'] == here['limit'] == LIMIT]
    crowded = [trace for trace, here in log.traces.items() if LIMIT * 3 < here['crowd'] * 4 <= LIMIT * 4]
    last = max(log.traces, default=0)
    kept = [trace for trace in log.kept if full and trace >= full[0]]
    said = log.pages(kept[0], last).count(1) if kept else 0
    behind = kept[0] - max((trace for trace in log.begun if trace <= kept[0]), default=0) if kept else 0
    return {'set-up': (refusals == [str(LIMIT)] and bool(full) and bool(crowded) and last in crowded, f'rooms refused {refusals}, at the most from {full[:1]}, crowd at the limit from {crowded[:1]}'),
            'set': (bool(kept) and kept[0] <= full[0] + 100 and log.traces[last]['kept'] == 2 and not [trace for trace in log.left if trace > kept[0]],
                    f'kept at {log.kept}, given back at {log.left}'),
            'soon': (bool(kept) and behind <= SOON, f'kept {behind} traces behind its begin'),
            'page': (bool(kept) and said == 0, f'the page speaks in {said} traces with the set')}


def judge_row(log, traces):
    off = [trace for trace, here in log.traces.items() if not here['row']]
    first, thrown = (log.begun or [0])[0], (log.thrown or [0])[0]
    again = [trace for trace in log.begun if trace > thrown]
    said = log.pages(0, traces * 2).count(1)
    return {'set-up': (len(off) == 5 and first < off[0] and off[-1] + 1 < thrown and not [trace for trace in log.kept if trace < thrown],
                       f'begun at {first}, the row off in {off}, thrown away at {log.thrown}'),
            'wait': (bool(again) and again[0] <= thrown + 10 and len(log.thrown) == 1 and bool(log.kept), f'begun at {log.begun}, kept at {log.kept}'),
            'page': (said == 0, f'the page speaks in {said} traces')}


JUDGES = {'first': judge_first, 'grass': judge_grass, 'limit': judge_limit, 'row': judge_row}
RED = {'grass_fault': 'wait', 'limit_fault': 'set', 'row_fault': 'wait'}  # the rule that must find it


def judge(name, text):
    """Whether a start is as it must be (a fault: red by its own rule), and what was seen."""
    traces = {row[0]: row[1] for row in ROWS}[name]
    log = Log(text)
    rules = JUDGES[name.removesuffix('_fault')](log, traces)
    told = len(log.traces)
    rules['told'] = (log.steady and told >= traces * 9 // 10, f'{told} of {traces} traces told, frames and traces in step: {log.steady}')
    red = [rule for rule, (right, _) in rules.items() if not right]
    ready = rules['told'][0] and rules['set-up'][0]
    good = ready and (RED[name] in red if name in RED else not red)
    return good, '; '.join(f'{rule} {"ok" if right else "RED"}: {seen}' for rule, (right, seen) in rules.items())


def judge_all(folder, wanted):
    names = wanted or [row[0] for row in ROWS]
    bad = []
    for name in names:
        path = pathlib.Path(folder) / f'{name}.txt.helper.log'
        good, seen = judge(name, path.read_text('utf-8', 'replace')) if path.exists() else (False, 'no log')
        bad += [] if good else [name]
        print(f'{"ok " if good else "BAD"} {name}{" (planted, must be red)" if name in RED else ""}: {seen}')
    print(f'FAIL {" ".join(bad)}' if bad else f'PASS {len(names)} starts')
    return 1 if bad else 0


def made_up(name, fault, worker=4):
    """A log as the helper writes it when it does what the bars say, or what the planted fault does."""
    kind, lines, page, standing, waiting = name.removesuffix('_fault'), [], 0, 0, 0
    begun, failures, room = 0, 0, 32768
    say = lambda what, trace: lines.append(f"[TW ray tracing] Last frame's scene: {what} at trace {trace} (900 MB, 20000 MB free).")
    first = 0
    for trace in range(1, {row[0]: row[1] for row in ROWS}[name] + 1):
        row = not (kind == 'row' and first and first + 3 <= trace <= first + 7)
        if kind == 'limit' and trace in (3, 4, 5):
            if trace == 3:
                lines.append(f'[TW ray tracing] No memory for a room of {LIMIT} clusters: 32768 stay, asked again in 60 frames.')
            else:
                room += 8192
        short = kind == 'limit' and trace >= 3 and (room < LIMIT or fault)
        if standing == 2 and kind == 'grass':
            say('given back for its memory', trace)
            standing, page = 1, 1
            waiting = trace + (0 if fault else WAIT << failures)
            failures += 1
        elif begun and trace >= begun + (12 if kind == 'row' and begun == first else worker):
            if kind == 'row' and begun == first:
                say('thrown away as it came', trace)
                waiting = trace + (WAIT if fault else 0)
            else:
                say('kept from now on', trace)
                standing, page = 2, 0
                if kind == 'grass':
                    lines.append(f"[TW ray tracing] Lab: the grass's second buffer refused at trace {trace}.")
            begun = 0
        elif not begun and standing != 2 and trace >= 3 and trace > waiting + 1 and not short:
            begun, page = trace, 0
            first = first or trace
            lines.append(f'[TW ray tracing] Lab: a set begun at trace {trace}.')
        page = 1 if short or (kind == 'row' and trace < waiting) else (page if kind != 'row' else 0)
        lines.append(f'[TW ray tracing] Lab: frame {trace + 100} page {page} kept {max(standing, 1)} row {int(row)} asked {int(row and trace > 1)} '
                     f'crowd {CROWD + 9 if kind == "limit" else 9} room {room} of {LIMIT if kind == "limit" else 393216} at trace {trace}.')
    if kind == 'first':
        lines.append('[TW ray tracing] Ray tracing ready (D3D12 debug layer on).')
    return '\n'.join(lines)


def self_test():
    bad = []
    for name, _, _ in ROWS:
        good, seen = judge(name, made_up(name, name in RED))
        bad += [] if good else [f'{name}: {seen}']
        # The other way round: a fault's start that behaves, and a right start with the fault in it.
        if name in RED and judge(name, made_up(name, False))[0]:
            bad.append(f'{name}: green though nothing is wrong')
        if f'{name}_fault' in RED and judge(name, made_up(name, True))[0]:
            bad.append(f'{name}: the fault is not seen')
        if name == 'limit' and judge(name, made_up(name, False, worker=7))[0]:
            bad.append(f'{name}: a heap a trace is not seen')
        if judge(name, '')[0]:
            bad.append(f'{name}: an empty log is green')
    print('\n'.join(bad) if bad else 'PASS the judge: right logs green, each fault red, empty logs red')
    return 1 if bad else 0


if __name__ == '__main__':
    if sys.argv[1:2] == ['lab'] and len(sys.argv) == 3:
        lab(sys.argv[2])
    elif sys.argv[1:] == ['rows']:
        print('\n'.join(f'{name}|{traces}|{words}' for name, traces, words in ROWS))
    elif sys.argv[1:2] == ['judge'] and len(sys.argv) >= 3:
        sys.exit(judge_all(sys.argv[2], sys.argv[3:]))
    elif sys.argv[1:] == ['self']:
        sys.exit(self_test())
    else:
        sys.exit(__doc__)
