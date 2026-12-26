"""DLSS Frame Generation reads our motion and UI layer without a copy of Streamline's (dlaa_helper/fg_d3d12.hpp): the helper
rewrites both on its copy queue, so before each rewrite that queue has to wait for the fence of DLSS-G's state [NV:
ProgrammingGuideDLSS_G.md 15.1 :893-903]. This reads the order from the helper's log (RENODX_TW_TEST_FG_ORDER=1). A missing or
wrong wait never runs on the card: the planted faults are logs written by hand (--self-test).
order.py <helper log> [--waits N: the presents waited for at least N different values of the fence] | --self-test. Exit code 0:
right, 1: a fault. On a hidden desktop the fence stands at 0 for ever: only a run on the screen, with --waits, proves the wait.
Rules, between two presents:
 R1 the state is read once after a generating present, at most once after another one (it counts frames from read to read).
 R2 after a generating present the wait has the value read, comes after the read and before the execute (or, where generation is
    turned off, before the off present), and never falls while it generates; there is none after a present that did not generate.
    A failed read: both queues are waited for (idle) before the execute.
 R3 read, wait, execute, signal, present, in this order.
 R4 the first present without inputs after one with inputs says so once (null tags), the next ones no more.
 R5 what the helper writes is not copied: the UI layer, and the motion unless it is the add-on's own texture (16-bit: "-shared")."""
import re
import sys

LINE = re.compile(r'Test: FG order, frame (\d+), inputs ([01]):(.*)')


def judge(text, least=0):
    faults, counts = [], {'presents': 0, 'generating': 0, 'waits': 0, 'cpu waits': 0, 'reads': 0, 'no fence': 0, 'failed reads': 0, 'null tags': 0, 'shared motions': 0, 'values': set()}
    generated, tagged, last_wait = False, False, -1
    reads, value, waited, done, nulls, tagged_before, failed = 0, None, False, [], 0, False, False
    for frame, inputs, rest in LINE.findall(text):
        steps = rest.split()
        if not steps or not steps[-1].startswith('present='):
            faults.append(f'frame {frame}: the line does not end with its present')
        for index, step in enumerate(steps):
            name, _, word = step.partition('=')
            fault = lambda what: faults.append(f'frame {frame}: {what}:{rest}')
            if name == 'read':
                reads += 1
                counts['reads'] += 1
                if 'execute' in done:
                    if generated:
                        fault('R2 the state is read behind the execute')
                counts['no fence'] += generated and word == 'none'
                counts['failed reads'] += word == 'failed'
                failed = word == 'failed'
                value = int(word) if word.isdigit() else None
            elif name in ('wait', 'cpu-wait'):
                counts['waits' if name == 'wait' else 'cpu waits'] += 1
                counts['values'].add(int(word))
                if not generated:
                    fault('R2 a wait after a present that did not generate')
                if reads == 0 or value != int(word):
                    fault(f'R2 the wait is for {word}, the state said {value}')
                if 'execute' in done:
                    fault('R2 the wait comes behind the execute')
                if int(word) < last_wait:
                    fault(f'R2 the value fell from {last_wait}')
                last_wait = max(last_wait, int(word))
                waited = True
            elif name == 'tags':
                if 'copied' in word:
                    fault('R5 Streamline copies an input of ours')
                counts['shared motions'] += 'motion-shared' in word
                tagged = True
            elif name == 'no-tags':
                nulls += 1
                counts['null tags'] += 1
                tagged = False
            elif name == 'idle':
                if not failed:
                    fault('R2 both queues waited for without a failed read')
            elif name in ('execute', 'signal'):
                if name == 'execute' and generated and failed and 'idle' not in done:
                    fault('R2 the execute after a failed read, nothing waited for')
                if name == 'execute' and generated and (reads == 0 or (value is not None and not waited)):
                    fault('R2 the execute without the wait')
            elif name == 'present':
                counts['presents'] += 1
                own = index == len(steps) - 1  # Present's; the others are StopGenerating's and the release's
                if generated and reads != 1:
                    fault(f'R1 the state was read {reads} times after a generating present')
                if reads > 1 and not generated:
                    fault(f'R1 the state was read {reads} times')
                if generated and value is not None and not waited:
                    fault('R2 no wait since a generating present')
                order = [part for part in done if part in ('execute', 'signal')]
                if own and order != ['execute', 'signal']:
                    fault('R3 not execute, signal, present')
                if own and inputs == '0' and nulls != (1 if tagged_before else 0):
                    fault(f'R4 {nulls} null tags on a present without inputs, {"after one with them" if tagged_before else "not the first"}')
                generated = word == '1'
                if not generated:
                    last_wait = -1  # its fence can be a new one after that
                counts['generating'] += generated
                reads, value, waited, done, nulls, tagged_before, failed = 0, None, False, [], 0, tagged, False
                continue
            else:
                fault(f'an unknown step {step}')
            done.append(name)
    if len(counts['values']) < least:
        faults.append(f'the log: R2 {counts["waits"]} waits for {len(counts["values"])} different values of the fence, at least {least} wanted')
    return faults, counts


def line(frame, inputs, steps):
    return f'[TW DLAA helper] Test: FG order, frame {frame}, inputs {inputs}: {steps}\n'


def self_test():
    first = line(1, 1, 'tags=4:motion:ui execute signal read=none present=0') + line(2, 1, 'tags=4:motion:ui execute signal present=1')
    second = 'read=7 wait=7 tags=4:motion:ui execute signal present=1'
    third = 'read=8 wait=8 tags=4:motion:ui execute signal present=1'
    paused = line(5, 0, 'read=9 wait=9 no-tags execute signal present=0') + line(6, 0, 'execute signal present=0')
    right = first + line(3, 1, second) + line(4, 1, third) + paused
    resized = line(8, 1, 'read=9 cpu-wait=9 no-tags present=0 tags=4:motion:ui execute signal present=0')
    failed = first + line(3, 1, second) + line(4, 1, 'read=failed idle tags=4:motion:ui execute signal present=0')
    logs = [('right', right, None), ('right, a failed read', failed, None), ('a failed read, nothing waited for', failed.replace(' idle', ''), 'R2'), ('right, generation turned off inside a present', first + line(3, 1, second) + line(4, 1, third) + resized, None),
            ('the wait behind the execute', first + line(3, 1, second) + line(4, 1, 'read=8 tags=4:motion:ui execute wait=8 signal present=1') + paused, 'R2'),
            ('two reads', first + line(3, 1, second) + line(4, 1, 'read=8 wait=8 tags=4:motion:ui execute signal read=8 present=1') + paused, 'R1'),
            ('a value one too small', first + line(3, 1, second) + line(4, 1, 'read=8 wait=7 tags=4:motion:ui execute signal present=1') + paused, 'R2'),
            ('no wait', first + line(3, 1, second) + line(4, 1, 'read=8 tags=4:motion:ui execute signal present=1') + paused, 'R2'),
            ('no read', first + line(3, 1, second) + line(4, 1, 'tags=4:motion:ui execute signal present=1') + paused, 'R1'),
            ('a value that falls', first + line(3, 1, second) + line(4, 1, third.replace('8', '6')) + paused, 'R2'),
            ('a wait after an off present', right + line(7, 0, 'read=9 wait=9 execute signal present=0'), 'R2'),
            ('no null tags', first + line(3, 1, second) + line(4, 1, third) + paused.replace(' no-tags', ''), 'R4'),
            ('null tags twice', right + line(7, 0, 'no-tags execute signal present=0'), 'R4'),
            ('off without the wait', first + line(3, 1, second) + line(4, 1, third) + resized.replace(' cpu-wait=9', ''), 'R2'),
            ('the signal behind the present', first + line(3, 1, 'read=7 wait=7 tags=4:motion:ui execute present=1'), 'R3'),
            ('right, the motion is the add-on\'s', right.replace('motion', 'motion-shared'), None),
            ('the motion copied', right.replace('motion', 'motion-copied'), 'R5'), ('the UI layer copied', right.replace(':ui', ':ui-copied'), 'R5')]
    moves = first + ''.join(line(3 + index, 1, second.replace('7', str(7 + index))) for index in range(5))
    logs += [('right, a fence that moves', moves, None, 5), ('a fence that never moves', re.sub(r'(read|wait)=\d+', r'\1=0', moves), 'R2', 5)]
    wrong = 0
    for name, text, rule, *least in logs:
        faults, _ = judge(text, *least)
        good = (not faults if rule is None else any(f': {rule} ' in fault for fault in faults))
        wrong += not good
        print(f'{"PASS" if good else "FAIL"} {name}: {"accepted" if not faults else "refused, " + faults[0]}')
    return wrong


def main():
    if sys.argv[1:] == ['--self-test']:
        wrong = self_test()
        print(f'FG ORDER SELF-TEST: {"ALL PASSED" if wrong == 0 else "FAILED"}')
        return int(wrong != 0)
    least = int(sys.argv[3]) if len(sys.argv) > 3 and sys.argv[2] == '--waits' else 0
    with open(sys.argv[1], encoding='utf-8', errors='replace') as file:
        faults, counts = judge(file.read(), least)
    counts['values'] = len(counts['values'])
    if counts['generating'] == 0:
        faults.append('no generating present in the log')
    print('  ' + ', '.join(f'{name} {count}' for name, count in counts.items()))
    print('\n'.join('FAIL ' + fault for fault in faults[:12]) if faults else 'PASS the order is right')
    print(f'FG ORDER: {"FAILED, " + str(len(faults)) + " faults" if faults else "ALL PASSED"}')
    return int(bool(faults))


sys.exit(main())
