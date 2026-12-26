"""stores.py <helper build folder>: ReSTIR PT's sorted start (rt_pt_initial*_ser.h) keeps nothing in a texture or buffer over a sort.
No card: each header build.ps1 writes carries dxc's DXIL listing.

src: hlsl-specs proposals/0027-shader-execution-reordering.md, "Memory coherence and visibility": a UAV store on one side of a
reorder point is seen by a load on the other side only with [reordercoherent] and Barrier(UAV_MEMORY, REORDER_SCOPE), and two
stores with a sort between have no order without them. The pass has neither.

Rules, over the ways of the one function's blocks:
- each build has one sort, with one hint bit that is no constant;
- what a store or an atomic writes on a way to the sort is not loaded behind it; what a store writes there is not stored again behind it
  (atomics only add up: hit_texture_feedback). What the pass writes behind its last sort it may read back (reflection);
- the scan sees such a load: rt_path_one_omm_ser.h's surface_origins, whose two sets one name holds (this frame's written, the last one's read).

  python -I test\\tw_rt_ser_reads\\stores.py <out folder of build.ps1>
"""
import pathlib
import re
import sys

STORE = re.compile(r'@dx\.op\.(textureStore|bufferStore|rawBufferStore|rawBufferVectorStore|atomicBinOp|atomicCompareExchange)[\w.]*\(i32 \d+, %dx\.types\.Handle (%[\w.]+)')
LOAD = re.compile(r'@dx\.op\.(?:textureLoad|bufferLoad|rawBufferLoad|rawBufferVectorLoad)[\w.]*\(i32 \d+, %dx\.types\.Handle (%[\w.]+)')
SORT = re.compile(r'call void @dx\.op\.maybeReorderThread\(i32 \d+, %dx\.types\.HitObject %[\w.]+, i32 ([%\w.-]+), i32 (\d+)\)')


def look(header):
  """The sorts as (hint, bits), what is stored on a way to one and loaded, or stored again, behind one; resources without a name."""
  text = header.read_text(encoding='utf-8', errors='replace').split('#endif', 1)[0]
  body = text[text.index('\ndefine void'):]
  blocks, block = {'entry': []}, 'entry'
  for line in body[:body.index('\n}\n')].split('\n')[2:]:
    if label := re.match(r'; <label>:(\d+)', line):
      block = label[1]
      blocks[block] = []
    else:
      blocks[block].append(line)
  made = {found[1]: line for lines in blocks.values() for line in lines if (found := re.match(r'\s+(%[\w.]+) = ', line))}
  onward = {name: re.findall(r'label %(\w+)', '\n'.join(lines)) for name, lines in blocks.items()}

  def named(value):
    for _ in range(12):
      line = made.get(value, '')
      if found := re.search(r'@"?\\01\?(\w+)@@', line):
        return found[1]
      found = re.search(r'(?:i32 216, |i32 160, )%dx\.types\.Handle (%[\w.]+)|load %[^,]+, %[^,]*\* (%[\w.]+)', line)
      if found is None:
        return '?'
      value = found[1] or found[2]
    return '?'

  events = []
  for block, lines in blocks.items():
    for place, line in enumerate(lines):
      if found := SORT.search(line):
        events.append((block, place, 'sort', (found[1], int(found[2]))))
      elif found := STORE.search(line):
        events.append((block, place, 'atomic' if found[1].startswith('atomic') else 'store', named(found[2])))
      elif found := LOAD.search(line):
        events.append((block, place, 'load', named(found[1])))
  reached = {}
  for start in {event[0] for event in events}:
    seen, todo = set(), list(onward[start])
    while todo:
      block = todo.pop()
      if block not in seen:
        seen.add(block)
        todo += onward.get(block, [])
    reached[start] = seen
  sorts = [event for event in events if event[2] == 'sort']

  def goes(first, then):
    return then[0] in reached[first[0]] or (first[0] == then[0] and first[1] < then[1])

  def names(kinds, over):
    return {event[3] for event in events if event[2] in kinds and any(over(event, sort) for sort in sorts)}

  def behind(event, sort):
    return goes(sort, event)
  return ([sort[3] for sort in sorts], sorted(names({'store', 'atomic'}, goes) & names({'load'}, behind)),
          sorted(names({'store'}, goes) & names({'store'}, behind)), sum(1 for event in events if event[3] == '?'))


folder = pathlib.Path(sys.argv[1])
failures = 0


def report(right, text):
  global failures
  failures += not right
  print(('PASS ' if right else 'FAIL ') + text)


starts = sorted(folder.glob('rt_pt_initial*_ser.h'))
report(len(starts) >= 4, f'{len(starts)} sorted builds of the start')
for start in starts:
  sorts, loaded, stored, unnamed = look(start)
  report(len(sorts) == 1 and sorts[0][0].startswith('%') and sorts[0][1] == 1 and not loaded and not stored and unnamed == 0,
         f'{start.stem}: sorts {sorts}, loaded behind one {loaded}, stored again {stored}, without a name {unnamed}')
_, loaded, _, _ = look(folder / 'rt_path_one_omm_ser.h')
report('surface_origins' in loaded, f'the scan sees a load behind a sort: rt_path_one_omm_ser {loaded}')
print('SER STORES ' + ('PASS' if failures == 0 else f'FAIL {failures}'))
sys.exit(1 if failures else 0)
