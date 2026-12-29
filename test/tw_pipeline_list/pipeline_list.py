# R-2595: every kernel RtScene12::Initialize makes with MakePso is on the list its compiler threads make ahead (make_ahead), every
# other name on that list is one a menu row's first request takes, and what was made ahead is taken. A kernel left out of the list
# is compiled alone, one after another, and a cold start grows again (0.3-2.6 s each). The lab builds' own kernels are excepted.
# A program that the driver refuses is told in the log.
# Then the test's own faults: each one planted in the text must be found.
# usage: python -I pipeline_list.py <rt_d3d12.hpp>
import re
import sys

LAB = {'RENODX_PATH_PROBE', 'RENODX_PT_BRIDGE_LAB', 'RENODX_PT_REUSE_TESTS', 'RENODX_REFERENCE', 'RENODX_RECORDER'}
PROBE = {'RT_PROBE', 'RT_PROBE_OMM'}  # made only for a harness's probe list
NAME = r'\bRT_[A-Z0-9_]+\b'


def plain(text):
    """The text without comments and the lab builds' blocks."""
    lines, stack = [], []
    for line in text.split('\n'):
        mark = line.strip()
        if mark.startswith('#if'):
            stack.append(any(re.search(r'\b%s\b' % name, mark) for name in LAB))
        elif mark.startswith('#endif'):
            stack.pop()
        elif not mark.startswith('#') and not any(stack):
            lines.append(line.split('//')[0])
    return '\n'.join(lines)


def faults(text):
    start = text.index('  bool Initialize(IDXGIAdapter1* adapter,')
    end = text.index('\n  }\n', start)
    initialize = plain(text[start:end])
    begin, call = initialize.find('const auto make_ahead ='), initialize.find('\n    make_ahead();')
    if begin < 0 or call < begin:
        return ['Initialize makes its pipelines one after another (no make_ahead)']
    listing, rest = initialize[begin:call], initialize[call:]
    later = plain(text[:start]) + plain(text[end:])
    listed = re.findall(NAME, listing)
    bad = ['twice on the list: ' + name for name in sorted({name for name in listed if listed.count(name) > 1})]
    # The pairs: the DXR 1.1 build first, its DXR 1.2 build second.
    for first, second in re.findall(r'add_query_ahead\((RT_[A-Z0-9_]+), (RT_[A-Z0-9_]+)\)', listing):
        if second != first + '_OMM':
            bad.append(f'no pair: {first}, {second}')
    made = set(re.findall(r'MakePso\(\s*(RT_[A-Z0-9_]+)', rest))
    for table in re.finditer(r'(?:ao_half_passes|di_builds|sharc_pipelines|code) = (.*?);\n', rest, re.S):
        made |= set(re.findall(NAME, table.group(1)))
    for pair in re.findall(r'\bmake_late\((RT_[A-Z0-9_]+), (RT_[A-Z0-9_]+),', rest):  # the late requests' (a refused one: that light alone is off)
        made |= set(pair)
    bad += ['made one after another, not on the list: ' + name for name in sorted(made - set(listed) - PROBE)]
    rows = set(re.findall(r'MakePso\(\s*(RT_[A-Z0-9_]+)', later))
    for twins in 'nrd_path_twins_ = {', 'reflect_sharc_twins_ = {':
        rows |= set(re.findall(r'\.code(?:_omm)? = (RT_[A-Z0-9_]+)', later[later.index(twins):].split('  };')[0]))
    for pair in re.findall(r'\bmake\(\d, (RT_FOG_CELLS_\w+), (RT_FOG_CELLS_\w+)\)', later):  # the fog's light cells' (MakeFogCellPasses)
        rows |= set(pair)
    for spans in re.finditer(r'(?:whole|joined)_code =(.*?);\n', later, re.S):  # the whole reflections' and the light cache's one pass, taken by their spans
        rows |= set(re.findall(NAME, spans.group(1)))
    bad += ['on the list, never made: ' + name for name in sorted(set(listed) - made - rows)]
    if 'OnCompilerThreads(made_ahead_.size()' not in listing:
        bad.append('the list is not made on the compiler threads')
    if 'made_ahead_.push_back({.code = twin});' not in listing:
        bad.append("the builds' NEE-AT twins are not on the list")
    if 'made_ahead_.push_back({.code = materials});' not in listing:
        bad.append("the builds whose hits read the materials are not on the list")
    if not re.search(r'if \(dxr12_reported\) \{\s*make_ahead\(\);', rest):
        bad.append('a card that refuses a DXR 1.2 kernel makes the DXR 1.1 ones one after another')
    whole = plain(text)
    pso = whole[whole.index('  bool MakePso(const void* code'):]
    pso = pso[:pso.index('\n  }\n')]
    take, make = pso.find('*state = std::move(ahead->state)'), pso.find('CreateComputePipelineState')
    if take < 0 or make < take:
        bad.append('MakePso does not take what was made ahead')
    # A refused program turned what needs it off without a word (R-2380): its call's line and the HRESULT stand in the log, a failed start's too.
    if not re.search(r'else if \(result == nullptr\) \{\s*refused_report_ \+= [^;]*where\.line\(\)[^;]*made_result\)\);', pso):
        bad.append('MakePso does not say that the driver refused a program')
    if 'std::exchange(refused_report_, {})' not in whole or whole.count('refused_report_ = ') != 0:
        bad.append("a refused program's line does not reach the log")
    ser = whole[whole.index('const auto sorted_twin = '):]
    ser = ser[:ser.index('\n        };\n')]
    if not 0 < ser.find('std::async(') < ser.find('OnCompilerThreads(1,') < ser.find('MakeRayGeneration('):
        bad.append('a request waits for the state object of a sorted build')
    passes = whole[whole.index('  void TakePipelines('):]
    passes = passes[:passes.index('\n  }\n')]
    if not 0 < passes.find('std::async(') < passes.find('OnCompilerThreads(1,') < passes.find('MakeRayGeneration('):
        bad.append('a request waits for the state object of a pass that walks paths')
    # Emptied where the list is made and at a failed start alone: anywhere else everything would be compiled twice.
    if whole.count('made_ahead_.clear()') != 2 or 'made_ahead_.clear()' not in listing or 'made_ahead_.clear()' in rest:
        bad.append('made_ahead_ emptied elsewhere')
    threads = whole[whole.index('  static void OnCompilerThreads('):]
    threads = threads[:threads.index('\n  }\n')]
    beside = whole[whole.index('  static size_t WorkersBesideGame('):]
    beside = beside[:beside.index('\n  }\n')]
    if 'THREAD_PRIORITY_LOWEST' not in threads or 'WorkersBesideGame()' not in threads or '(processors - 1) * 5 / 7, 1, 32' not in beside:
        bad.append("the compiler threads are not RTX Remix's (dxvk_state_cache.cpp:209-226)")
    # The CPU micromap baker's too: its bakes at once, and each one's thread.
    bakes = whole[whole.index('  void AdvanceMicromaps('):]
    bakes = bakes[:bakes.index('\n  }\n')]
    if 'THREAD_PRIORITY_LOWEST' not in bakes or not re.search(r' micromap_baking_ = [^;]*\(WorkersBesideGame\(\)\);', whole):
        bad.append("the CPU micromap baker's threads are not RTX Remix's (dxvk_state_cache.cpp:209-226)")
    return bad


def main():
    text = open(sys.argv[1], encoding='utf-8').read().replace('\r\n', '\n')
    # The shader bytes stand in an object of their own: a kernel is taken as std::data(RT_X), std::size(RT_X).
    text = re.sub(r'std::(?:data|size)\((RT_[A-Z0-9_]+)\)', r'\1', text)
    bad = faults(text)
    for line in bad:
        print('FAIL:', line)
    planted = {
        'a kernel off the list': ('add_query_ahead(RT_FOG, RT_FOG_OMM);', ''),
        "a row's kernel nobody takes": ('MakePso(RT_SHARC_UPDATE_D3R2, ', 'MakePso(RT_SHARC_UPDATE, '),
        "the light cells' kernel nobody takes": ('make(1, RT_FOG_CELLS_WALK, RT_FOG_CELLS_WALK_OMM)', 'make(1, RT_FOG_CELLS_PICK, RT_FOG_CELLS_PICK_OMM)'),
        "a table's kernel nobody takes": ('.code = RT_REFLECT_ONE_SHARC,', '.code = RT_REFLECT_SHARC,'),
        "the whole reflections' kernel nobody takes": ('std::span<const uint8_t>(RT_REFLECT_ONE_WHOLE))', 'std::span<const uint8_t>(RT_REFLECT_ONE))'),
        'a pair turned round': ('add_query_ahead(RT_PATH, RT_PATH_OMM)', 'add_query_ahead(RT_PATH_OMM, RT_PATH)'),
        'the NEE-AT twins not ahead': ('made_ahead_.push_back({.code = twin});', ''),
        "the materials' builds not ahead": ('made_ahead_.push_back({.code = materials});', ''),
        'one thread': ('OnCompilerThreads(made_ahead_.size(), ', 'OneAfterAnother(made_ahead_.size(), '),
        'made and not taken': ('*state = std::move(ahead->state);', ''),
        'a late request\'s program not ahead': ('add_query_ahead(RT_LATE_PATH, RT_LATE_PATH_OMM);', ''),
        'a refused program not told': ('    } else if (result == nullptr) {\n      refused_report_ += ', '    } else if (false) {\n      refused_report_ += '),
        'its line kept back': ('std::exchange(refused_report_, {})', 'std::string()'),
        'emptied before its use': ('\n    make_ahead();', '\n    make_ahead();\n    made_ahead_.clear();'),
        'a request waits for a sorted build': ('twin->making = std::async(', 'twin->making = Made('),
        'a request waits for a pass that walks paths': ('set->making = std::async(', 'set->making = Made('),
        'the refused card': ('      if (dxr12_reported) {\n        make_ahead();', '      if (dxr12_reported) {\n'),
        'normal priority': ('native_handle(), THREAD_PRIORITY_LOWEST', 'native_handle(), THREAD_PRIORITY_NORMAL'),
        'half of the processors': ('(processors - 1) * 5 / 7, 1, 32', 'processors / 2, 1, 32'),
        "the bakes' priority": ('GetCurrentThread(), THREAD_PRIORITY_LOWEST', 'GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL'),
        "the bakes' own count": ('std::vector<std::future<std::unique_ptr<MicromapBake>>>(WorkersBesideGame())',
                                 'std::vector<std::future<std::unique_ptr<MicromapBake>>>(4)'),
    }
    for what, (old, new) in planted.items():
        if text.count(old) != 1:
            bad.append(what)
            print(f'FAIL: the planted fault "{what}" no longer fits ({text.count(old)} places)')
        elif not faults(text.replace(old, new)):
            bad.append(what)
            print(f'FAIL: the planted fault "{what}" was not found')
    print('ALL PASSED' if not bad else 'SOME FAILED', f'(the list against the source, {len(planted)} planted faults)')
    return 1 if bad else 0


sys.exit(main())
