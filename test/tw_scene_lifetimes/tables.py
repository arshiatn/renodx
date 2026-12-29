"""Does every list of the helper's scene read its own table, with both heaps bound?

Each list has a copy of the views (rt_d3d12.hpp LiveTable): the heap's start is another list's. The passes of others (NRD, the far trees' bake, the
micromaps' baker, the sky's bake) bind their own heap and root signature; what comes behind them in the list needs ours again. The debug layer shows a
wrong one only in a run that reaches it: this reads the source.
  python -I tables.py <rt_d3d12.hpp>    0: every place is right and each planted fault is found
"""
import pathlib
import re
import sys

OURS = 'BindHeaps(list);\n{0}list->SetComputeRootSignature(root_signature_.Get());\n{0}BindTables(list, LiveTable());\n'
# Who may bind heaps by itself: ours, the recorder's own list, the sky's bake and the micromaps' baker, whose callers bind anew or end the list.
OWN_HEAPS = {'BindHeaps': 1, 'AddMoments': 1, 'BakeSky': 1, 'BakeMicromapsOnGpu': 1}
# The far trees' step has a planted fault of its own in the recorder's build (tw_tree_cards, cell all fault=heaps): read here with its switch as the
# player's build has it, true. Another text than this one stays, and is a fault.
PLANTED = ('''#if defined(RENODX_RECORDER)
        const bool stands_again = tree_cards_test_ != L"heaps";  // RENODX_TW_TEST_TREE_CARDS=heaps (tests only, a planted fault): one heap, the first table
#else
        constexpr bool stands_again = true;
#endif
        if (stands_again) {
          BindHeaps(list);
        } else {
          ID3D12DescriptorHeap* heaps[] = {descriptors_.Get()};
          list->SetDescriptorHeaps(1, heaps);
        }
        list->SetComputeRootSignature(root_signature_.Get());
        BindTables(list, stands_again ? LiveTable() : descriptors_->GetGPUDescriptorHandleForHeapStart());
''', '''        BindHeaps(list);
        list->SetComputeRootSignature(root_signature_.Get());
        BindTables(list, LiveTable());
''')


def faults(text):
    """What is wrong, a line each."""
    said = []
    for found in re.finditer(r'\bBindTables\(list, (.+)\);', text):
        if found[1] not in ('LiveTable()', 'live_table', 'frozen_table'):
            said.append(f'BindTables with {found[1]}')
    if 'live_table = LiveTable();' not in text:
        said.append('live_table is not the list\'s own')
    lone = text.count('->SetDescriptorHeaps(') - sum(OWN_HEAPS.values())
    if lone:
        said.append(f'{lone:+} places that bind heaps by themselves')
    step = re.search(r'\n( *)if \(tree_cards_ready_ && [^\n]*tree_cards_\.Advance\([^\n]*\{\n', text)
    if step is None or not text[step.end():].startswith(step[1] + '  ' + OURS.format(step[1] + '  ')):
        said.append("the far trees' step of a bake: not both heaps, the root signature and the list's own table behind it")
    return said


def main():
    text = pathlib.Path(sys.argv[1]).read_text(encoding='utf-8-sig').replace('\r\n', '\n').replace(*PLANTED)
    said = faults(text)
    for one in said:
        print('FAIL', one)
    step = text.index('tree_cards_.Advance(')
    bad = len(said)
    for name, old, new, own in (
            ("the heap's start for the list's table", 'BindTables(list, LiveTable());', 'BindTables(list, descriptors_->GetGPUDescriptorHandleForHeapStart());', 'BindTables with'),
            ("the heap without the masks' samplers", 'BindHeaps(list);', 'ID3D12DescriptorHeap* heaps[] = {descriptors_.Get()};\n        list->SetDescriptorHeaps(1, heaps);', 'bind heaps by themselves'),
            ('nothing bound behind the step', '        BindHeaps(list);\n', '', "the far trees' step")):
        at = text.index(old, step)
        caught = any(own in one for one in faults(text[:at] + new + text[at + len(old):]))
        print('PASS' if caught else 'FAIL', 'planted:', name)
        bad += not caught
    print('TABLES', 'FAILED' if bad else 'PASSED')
    return 1 if bad else 0


sys.exit(main())
