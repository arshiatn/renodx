"""Starts on the card for the second set of last frame's scene (rt_d3d12.hpp DecideLastScene), most with a planted fault that must be red. The
rules without a card are model.py's; here the C++ itself runs, in the live harness, with lab words this file writes into a copy of the helper.
  python -I card.py lab <a copy's dlaa_helper folder>   the lab words and planted faults (never committed, never shipped)
  python -I card.py rows                                 name|helper arguments|words, one start a line
  python -I card.py judge <folder with <name>.txt.helper.log> [<name> ...]   all starts, or these
  python -I card.py self                                 the judge on made-up logs: right ones green, each fault red

THE BARS, written before the first run (12-27). "Page" is RT_DI_OK_SHORT_HISTORY, what the page's line reads. A trace is a frame here, but for the
harness's repeats, each a trace of the helper's too: it asks its second frame again until the cut-outs' masks are there (tw_rt_harness.cpp,
MasksOnTheirWay: as often as the PC's load wants it, 8 times at the first run), any other only until it is traced ("attempts"). So waits, which the
C++ counts in frames, are counted in frames; the second frame's repeats are free, a start may hold at most 20 others.
 first   D3D12's debug layer on, small: no error of it, and a set stands. Red: nothing else is started.
 grass   Each second buffer of the drawn grass is refused, so each set is given back a trace after it came. The set comes back after 60 frames at the
         earliest, then 120, 240, 480 (RTX Remix a437ee8 rtx_geometry_initializer.cpp:190-224), at most 30 later than that; the page says so
         in every trace of the wait. With that law 7 sets are begun in 4,000 traces (bar: under 10), 4 to 6 in the 1,060 played.
         Fault: a set given back for its memory waits for nothing.
 limit   Room for 49,152 clusters at most. From frame 160 30,000 are there: a larger room ahead of need is refused and the set goes. Its memory's end has the
         room asked for once more (rt_d3d12.hpp EndClusterWaits), and that is refused too: with one refusal alone the room is there before the jump and
         no count is left to forget. 20 frames behind the first 17,000 more come that nothing stands in for: the room jumps to its most, with none to
         spare, so that nothing ends the count of the second refusal any more. Then the set comes back within 100 traces, stands to the end, and the
         page says nothing from there on. It comes whole, so it is
         kept at most 5 traces behind its begin; with a heap a trace it was the number of its heaps and more, 7 to 11.
         Fault: that refusal is never forgotten, though no larger room can be asked for.
         (Until 12-29 the 45,000 were there from the start: the refused room was given later in the opening and its count ended, the fault had nothing to show.)
 row     Keep Last Frame's Scene Off for 5 traces and On again while the first set is with its worker. The set is thrown away as it comes, the next
         one is begun at most 10 traces later, and the page says nothing in the whole run.
         Fault: thrown away counts as a refusal.
No bar counts from the start: a battle's first set may be begun some 60 traces later than today (behind the first Light Bounce).

THE BARS of the starts behind these (12-27, before their first run; brief_K2_K3_K5.md section 7). The view jumps at trace 160, a set stands by then.
"Fault (judge only)": no start of its own, the right start stands in the very state it needs; model.py plants those of less, plants and
day_late too.
 layer    12 traces, the sun and the box as clusters, D3D12's debug layer: no error. The first start of a new helper, alone.
 sun      The same for 90 traces: no error of the layer, and a set that stays, with the sun in its memory in 4 of 5 frames behind it, 20 at least.
 step     The set wants one step more 20 traces after it stands: "its clusters have more room", no error of the layer, the page silent, the set stays,
          the step is in at most 5 traces behind its begin. The layer does not see NVIDIA's cluster builds (they name addresses, no buffer): its
          silence says nothing about a tile mapping on another queue beside them. A step is mapped on the queue that builds, by rule.
 commit   The same with committed buffers: no heap is mapped in the whole start.
 less     Every step is refused: tried again after 60, 120, 240 frames, at most 30 later, the page silent, the set stays to the end,
          and it is read in 100 traces or more. Fault (judge only): the page speaks though the frames fit.
 gone     The row goes Off for 5 traces while a step is with its worker (held 12): the set goes, the step is thrown away as it comes, the next set is
          begun at most 10 traces later; no error of the layer, the page silent.
 plants   45,000 clusters of plants with a still copy jump into a room for 32,768, the larger room held for 8 traces: the set stays, a step follows,
          nothing is missing, the page is silent. Fault (judge only): a larger room on its way does not count.
 back     The same, that room refused twice: the set goes, and the room is there at most 12 traces behind it, not 60. The plants sway 31 to 36
          requests later, with a set there meanwhile. Fault: the memory's end does not end the wait.
 noloop   28,000 clusters, over 3/4 of the room but not over it, a larger one refused every time: the set is given back once, none is begun again, the
          page speaks to the end. Fault: a refused room of the first set's is no reason.
 grow     The row goes On while that room is with its worker (held 8): no set is begun, and the page speaks once it is refused.
          Fault: a room on its way is no reason.
 fit      Captures alone outgrow the second set: that frame goes into the first set, nothing is missing, a step follows, last frame's scene is read
          again within 25 traces, the set stays.
 full     The same with every step refused: the set goes within 6 traces, the page speaks in every trace until the next is begun, also before
          the trace decides it, then is silent. The next one comes 120 to 150 later: the refused step and the set that went for it count as one
          refusal each. Fault: a trace clears the page's bit before it decides.
 late     A larger placed room lands in the second set's turn and the clusters send that frame to the first set: no error, no top level too small.
 refused  A cluster build is refused at trace 160: the next trace keeps two scenes and does not read that one; last frame's scene is read again
          within 40 traces. Fault (judge only): a scene without its clusters counts as whole.
 restart  A cluster structure is refused: the scene starts again without clusters, and a set comes behind that too.
 neeat    The whole list of torches (NEE-AT): no set, the page silent.
 room_sun, day_room   256 MB free from trace 130 to 169, with torches and by day: the set goes at 130, the sun leaves its memory with it and the
          page speaks until the next set, which comes with the sun at most 30 traces behind the wait. Fault: the torches' request clears the page's bit.
 day_tight  By day, room for the set, not for the torches' memory beside it: neither is made while the sun asks, which the harness ends two frames
          before a run does. Fault: the need without that memory.
 day_none_fault  The same rule with 256 MB free, where the sun is refused before anything is asked for it. Fault: it is asked for all the same, and
          only the sun's part of that memory goes by the set. (Without the first half nothing is made and the fault has nothing to show.)
 day_late The torches' memory is refused until trace 700, then not: the sun is back at most 30 traces behind the wait that runs then.
          Fault (judge only): after a refusal the sun asks for the set no more.
NOT here: a pool heap refused while the set stands (needs memory step 5). Beside torches cleaned by NRD: nrd.ps1, a play of a recording, for the
harness asks no RT_DI_NRD; it wants these lab words too.
"""
import pathlib
import re
import sys

LIMIT, CROWD, SOON = 49152, 45000, 5
SUN_ENDS = 2  # the last frames in which the harness asks no sun (rt_harness di_mode.hpp On)
WAIT, SLACK = 60, 30
REPEATS = 20
TORCHES = 'HARNESS_DI=1 HARNESS_LIGHT_STRESS=26 HARNESS_SCENE_FLAGS=65536'  # 65536: RT_SCENE_KEEP_LAST
BASE = f'{TORCHES} RENODX_TW_TEST_TORCH_PICKER=rtxdi'  # with that word NEE-AT never runs
GRASS = f'{BASE} HARNESS_DRAWN_GRASS=4 RENODX_TW_LAB_LAST=grass'
# 1,445,000 triangles in captures: 17,000 clusters of the 45,000.
CLUSTERS = (f'{BASE} RENODX_TW_TEST_ROOM_OPENING=20 HARNESS_QUAD_STRESS=28000 HARNESS_QUAD_JUMP=160 HARNESS_CAPTURE_RAMP=1445000 HARNESS_CAPTURE_JUMP=180 '
            f'RENODX_TW_TEST_CLUSTER_LIMIT={LIMIT} RENODX_TW_TEST_ROOM=32768,2')
ROW = f'{BASE} RENODX_TW_LAB_LAST=row'
ROWS = (('first', 90, f'{BASE} HARNESS_DRAWN_GRASS=2 RENODX_TW_D3D12_DEBUG=1'),
        ('limit', 320, CLUSTERS), ('limit_fault', 320, f'{CLUSTERS} RENODX_TW_LAB_LAST_FAULT=limit'),
        ('row', 180, ROW), ('row_fault', 180, f'{ROW} RENODX_TW_LAB_LAST_FAULT=row'),
        ('grass_fault', 300, f'{GRASS} RENODX_TW_LAB_LAST_FAULT=grass'), ('grass', 1060, GRASS))

JUMP, ROOM = 160, 32768
LAYER = 'RENODX_TW_D3D12_DEBUG=1'
BOX = 'HARNESS_OCCLUDER_WALK=5 HARNESS_OCCLUDER_COMPACT=1'
LATER = f'{BASE} RENODX_TW_TEST_ROOM_OPENING=20'
PLANTS = f'{LATER} HARNESS_QUAD_STRESS={CROWD} HARNESS_QUAD_JUMP={JUMP}'
NEARLY = f'{LATER} HARNESS_QUAD_STRESS=28000 HARNESS_QUAD_JUMP={JUMP} RENODX_TW_TEST_ROOM={ROOM}'
CAPTURES = f'{LATER} HARNESS_QUAD_STRESS=21500 HARNESS_CAPTURE_RAMP=1354410 HARNESS_CAPTURE_JUMP={JUMP}'
SUN = f'{BASE} HARNESS_PATH_BOUNCES=1 HARNESS_PATH_AMBIENT=5 HARNESS_SUN_LIGHT=2 HARNESS_SUN_SOFTNESS=0.8 RT_EXTRA_TRACE_FLAGS=131328 HARNESS_DI_SUN=1'
DAY = f'{SUN} HARNESS_DI_NO_TORCH=1'
SHORT_ROOM = 'RENODX_TW_TEST_VIDEO_ROOM_MB=256,130,169'
WORD, FAULT = 'RENODX_TW_LAB_LAST', 'RENODX_TW_LAB_LAST_FAULT'
MORE_ROWS = (('layer', 12, f'{SUN} {BOX} {LAYER}'), ('step', 130, f'{BASE} {BOX} {WORD}=more {LAYER}'), ('sun', 90, f'{SUN} {BOX} {LAYER}'),
             ('gone', 160, f'{BASE} {WORD}=gone {LAYER}'),
             ('commit', 130, f'{BASE} {WORD}=more RENODX_TW_TEST_COMMITTED_POOLS=1 {LAYER}'),
             ('late', 200, f'{BASE} HARNESS_PLACED_GRASS=660 HARNESS_PLACED_FAR=1 {WORD}=late {LAYER}'),
             ('less', 560, f'{BASE} {WORD}=less'), ('plants', 260, f'{PLANTS} {WORD}=plants'),
             ('back', 300, f'{PLANTS} {WORD}=back RENODX_TW_TEST_ROOM={ROOM},2'),
             ('back_fault', 300, f'{PLANTS} {WORD}=back RENODX_TW_TEST_ROOM={ROOM},2 {FAULT}=back'),
             ('noloop', 420, NEARLY), ('noloop_fault', 420, f'{NEARLY} {FAULT}=noloop'),
             ('grow', 260, f'{NEARLY} {WORD}=grow'), ('grow_fault', 260, f'{NEARLY} {WORD}=grow {FAULT}=grow'),
             ('fit', 240, CAPTURES), ('full', 340, f'{CAPTURES} {WORD}=full'), ('full_fault', 280, f'{CAPTURES} {WORD}=full {FAULT}=full'),
             ('refused', 220, f'{BASE} {WORD}=refused'), ('restart', 320, f'{BASE} {WORD}=restart'),
             ('neeat', 160, f'{TORCHES} RENODX_TW_TEST_LIGHT_LIST={{TORCHES}}'),
             ('room_sun', 280, f'{SUN} {SHORT_ROOM}'), ('day_room', 280, f'{DAY} {SHORT_ROOM}'), ('day_room_fault', 280, f'{DAY} {SHORT_ROOM} {FAULT}=sun'),
             ('day_none_fault', 200, f'{DAY} RENODX_TW_TEST_VIDEO_ROOM_MB=256 {FAULT}=none'),
             ('day_tight', 200, f'{DAY} {WORD}=tight'), ('day_tight_fault', 200, f'{DAY} {WORD}=tight {FAULT}=tight'),
             ('day_late', 1100, f'{DAY} RENODX_TW_TEST_NO_PT_MODULE=torches,0,700'))
ROWS = MORE_ROWS + ROWS  # those with the debug layer first

DECIDE = '  [[nodiscard]] bool DecideLastScene(const dlaa_bridge::Shared& shared, uint32_t version) {\n'
KEEP = '(shared.rt_scene_flags & dlaa_bridge::RT_SCENE_KEEP_LAST) != 0'
READY = '      if (last_scene_making_.valid() && last_scene_making_.wait_for('
CAPACITY = '      sized.capacity = ((top_bytes != 0) ? placed_capacity_ : 0);\n'
CLEARED = '      di_ok_.fetch_and(~dlaa_bridge::RT_DI_OK_SHORT_HISTORY);\n    }\n'
BUFFER = '          if (!dynamic->blas[target]) {\n            dynamic->bytes[target] = 0;\n'
GIVEN = '        if (asked_back || room.bytes < VIDEO_ROOM_FLOOR) {\n'
AT_MOST = 'clusters_crowded_ && cluster_room_ < cluster_limit_ && ('
THROWN = '        if (row && !step && (last_scene_asked_meanwhile_ || room.bytes < VIDEO_ROOM_FLOOR)) {\n'
SIZED = '    sized.cluster_room = cluster_room_;\n    sized.cluster_blas_inputs'
KEPT = '        say(step ? "its clusters have more room" : "kept from now on");\n'
HEAPS = '          if (heaps.refused.Any()) return nullptr;\n'
FIRST_SHORT = '    const bool first_short = scene_sets_[0].budget.refused || ClusterRoomRefused();\n'
FIRST_GROWING = '    const bool first_growing = cluster_growing_.valid() || clas_growing_.valid();\n'
ROOM_LAST = '      room.bytes = std::min(room.bytes, video_room_before_);\n'
NEED = '      last_scene_refused_ = room.bytes < LastSceneBytes() + (frame_bytes != 0 ? 0u : sun_bytes) + kept;\n'
CALL = '    const bool last_scene_goes = DecideLastScene(shared, version);\n'
VALID = '    if (last_scene_goes) {\n      GiveLastSceneBack();\n'
MASK = '    di_ok_.fetch_and(dlaa_bridge::RT_DI_OK_LIGHTS | dlaa_bridge::RT_DI_OK_SUN | dlaa_bridge::RT_DI_OK_SHORT_HISTORY\n'
ENDS = '      EndClusterWaits();\n    }\n'
DI_CLEARS = "the trace's other values stay.\n    di_ok_.fetch_and(~(dlaa_bridge::RT_DI_OK_LIGHTS | dlaa_bridge::RT_DI_OK_SUN));\n"
PLACED = '    if (placed_growing_.valid() && (grows_now || Lockstep() || placed_growing_.wait_for('
PLACED_NOW = '    const bool grows_now = placed_needs > placed_capacity_ && '
LANDED = '        need_event_ = "a placed room growth";\n'
CLUSTERS_LAND = '    if (cluster_growing_.valid() && cluster_growing_.wait_for('
INSIDE = '    bool room_grows_now = tiled_pools_ && clusters_;\n'
STILL = '    const auto has_still_copy = [&](uint32_t index) { return '
CHOICE = '        if (write_set->cluster_room < std::min<uint64_t>('
SUN_ASKED = '      sun_asked = !sun_left_out;\n'
SUN_IN = '    const bool sun_in = sun_asked && scenes_kept_ == 2;\n'
DI_SUN = '    bool di_sun = di && sun_in;\n'
TEMPLATES = '      const TemplatesRefusedTest& refused_test = TestTemplatesRefused();\n      if (refused_test.sizes ||'
NRD = '            scene_goes_first = SceneGoesFirst(&pair_scene_, frame, room, needed + VIDEO_ROOM_KEPT);\n'
STRUCTURES = '        const bool blases_refused_by_test = TestTemplatesRefused().blas && own_value_ + 1 >= TestTemplatesRefused().from;\n'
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
  uint64_t lab_kept_ = 0;   // the trace in which it was kept, with `lab_bytes_` of clusters beside a first set for `lab_room_before_`
  uint64_t lab_bytes_ = 0;
  uint32_t lab_room_before_ = 0;
  uint64_t lab_step_ = 0;    // the first trace that began a step
  uint64_t lab_growth_ = 0;  // the first that found the crowd's larger room with its worker
  uint64_t lab_room_ = 0;    // the first that had it
  uint64_t lab_landed_ = 0;  // the last in which a larger placed room landed
  uint32_t lab_ok_ = 0;      // the answer's bits before the trace decides the page's
  static bool LabIs(std::wstring_view word) { return LabWord(L"RENODX_TW_LAB_LAST", word); }
  static bool LabPlants() { return LabIs(L"plants") || LabIs(L"back"); }
  // row, gone: the row Off from 3 to 7 traces behind the first set's begin or the first step's, the worker's answer held until 12. back: Off for 3
  // traces once the larger room is there, so that a set comes at once. grow: Off until that room is with its worker.
  [[nodiscard]] uint64_t LabFrom() const { return LabIs(L"row") ? lab_begun_ : (LabIs(L"gone") ? lab_step_ : 0); }
  [[nodiscard]] bool LabRowOff() {
    if (lab_growth_ == 0 && cluster_growing_.valid() && clusters_crowded_) {
      lab_growth_ = scene_;
      LabSay("a larger room is with its worker");
    }
    if (lab_room_ == 0 && lab_kept_ != 0 && cluster_room_ > lab_room_before_) lab_room_ = scene_;
    if (LabIs(L"grow")) return lab_growth_ == 0;
    if (LabIs(L"back")) return lab_room_ != 0 && scene_ > lab_room_ && scene_ <= lab_room_ + 3;
    return LabFrom() != 0 && scene_ >= LabFrom() + 3 && scene_ <= LabFrom() + 7;
  }
  [[nodiscard]] bool LabHolds() const { return LabFrom() != 0 && scene_ < LabFrom() + 12; }
  [[nodiscard]] bool LabHoldsRoom() const { return (LabIs(L"plants") || LabIs(L"grow")) && lab_growth_ != 0 && scene_ < lab_growth_ + 8; }
''' + DECIDE),
    (KEEP, KEEP + ' && !LabRowOff()'),
    (READY, READY.replace('last_scene_making_.valid()', 'last_scene_making_.valid() && !LabHolds()')),
    (CAPACITY, '''      if (top_bytes != 0) {
        LabSay("a set begun");
        if (lab_begun_ == 0) lab_begun_ = scene_;
      } else {
        LabSay("a step begun");
        if (lab_step_ == 0) lab_step_ = scene_;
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
    # One step more than the battle's first set had, 20 traces behind it.
    (SIZED, '''    if ((LabIs(L"more") || LabIs(L"less") || LabIs(L"gone")) && lab_kept_ != 0 && scene_ >= lab_kept_ + 20) {
      sized.budget.mapped = std::min(std::max(sized.budget.mapped, lab_bytes_ + STEP), first.budget.limit);
    }
''' + SIZED),
    (KEPT, '''        if (!step && lab_kept_ == 0) {
          lab_kept_ = scene_;
          lab_bytes_ = second.budget.mapped;
          lab_room_before_ = cluster_room_;
        }
''' + KEPT),
    (HEAPS, HEAPS.replace('(heaps.refused.Any())', '(heaps.refused.Any() || (top_bytes == 0 && (LabIs(L"less") || LabIs(L"full"))))')),
    (FIRST_SHORT, FIRST_SHORT.replace('= scene_sets_[0].budget.refused || ClusterRoomRefused()', '= !LabFault(L"noloop") && (scene_sets_[0].budget.refused || ClusterRoomRefused())')),
    (FIRST_GROWING, FIRST_GROWING.replace('= cluster_growing_.valid() || clas_growing_.valid()', '= !LabFault(L"grow") && (cluster_growing_.valid() || clas_growing_.valid())')),
    (ROOM_LAST, ROOM_LAST + '      if (LabIs(L"tight")) room.bytes = LastSceneBytes() + (uint64_t{996} << 20);\n'),
    (NEED, NEED.replace(': sun_bytes)', ': (LabFault(L"tight") ? 0 : sun_bytes))')),
    (CALL, '    lab_ok_ = di_ok_.load();\n' + CALL),
    (VALID, '''    uint64_t lab_missing = 0;
    for (const NeedSum& sum : need_.missing) lab_missing += sum.clusters;
    LabSay(std::format("turn {} small {} valid {} refused {} standing {} missing {} before {} sun {} di {} maps {}", scene_turn_, last_scene_small_, last_scene_valid_ ? 1 : 0,
                       last_set.clusters_refused ? 1 : 0, need_.standing.clusters, lab_missing, (lab_ok_ & dlaa_bridge::RT_DI_OK_SHORT_HISTORY) != 0 ? 1 : 0,
                       (lab_ok_ & dlaa_bridge::RT_DI_OK_SUN) != 0 ? 1 : 0, di_reservoirs_ ? 1 : 0, pool_map_calls_));
''' + VALID),
    (MASK, MASK.replace('| dlaa_bridge::RT_DI_OK_SHORT_HISTORY', '| (LabFault(L"full") ? 0u : dlaa_bridge::RT_DI_OK_SHORT_HISTORY)')),
    (ENDS, ENDS.replace('EndClusterWaits();', 'if (!LabFault(L"back")) EndClusterWaits();')),
    (DI_CLEARS, DI_CLEARS + '    if (LabFault(L"sun")) di_ok_.fetch_and(~dlaa_bridge::RT_DI_OK_SHORT_HISTORY);\n'),
    (PLACED, PLACED.replace('placed_growing_.valid() &&', 'placed_growing_.valid() && !(LabIs(L"late") && scene_turn_ != 1) &&')),
    (PLACED_NOW, PLACED_NOW + '!(LabIs(L"late") && scene_turn_ != 1) && '),
    (LANDED, LANDED + '''        lab_landed_ = scene_;
        LabSay(std::format("a larger placed room in the turn of set {}", scene_turn_));
'''),
    (CLUSTERS_LAND, CLUSTERS_LAND.replace('cluster_growing_.valid() &&', 'cluster_growing_.valid() && !LabHoldsRoom() &&')),
    (INSIDE, INSIDE.replace('&& clusters_', '&& clusters_ && !LabPlants()')),  # the worker makes the plants' room
    (STILL, STILL + '(LabPlants() && shared.rt_compact[index].set == 13) || '),
    (CHOICE, CHOICE.replace('(write_set', '((LabIs(L"late") && lab_landed_ == scene_) || write_set')),
    (SUN_ASKED, SUN_ASKED.replace('!sun_left_out', '!sun_left_out || LabFault(L"none")')),
    (SUN_IN, SUN_IN.replace('scenes_kept_ == 2', '(scenes_kept_ == 2 || LabFault(L"none"))')),
    (DI_SUN, DI_SUN.replace('sun_in', 'sun_in && scenes_kept_ == 2')),
    (TEMPLATES, '      if (LabIs(L"refused") && scene_ == 160) return true;\n' + TEMPLATES),
    (NRD, NRD.replace('= SceneGoesFirst', '= !LabFault(L"nrd") && SceneGoesFirst')),  # nrd.ps1's fault
    (STRUCTURES, STRUCTURES.replace('= TestTemplatesRefused().blas', '= (LabIs(L"restart") && scene_ >= 160) || (TestTemplatesRefused().blas').replace('.from;', '.from);')),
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
        names = ('turn', 'small', 'valid', 'refused', 'standing', 'missing', 'before', 'sun', 'di', 'maps')
        for found in re.findall('Lab: ' + ' '.join(rf'{name} (\d+)' for name in names) + r' at trace (\d+)\.', text):
            self.traces.get(int(found[-1]), {}).update(zip(names, map(int, found)))
        # Each trace told once, one behind the other, and its frame the one before's or the next.
        steps = [(after[8] - before[8], after[0] - before[0]) for before, after in zip(numbers, numbers[1:])]
        self.masks = max([found[0] for found in numbers].count(numbers[0][0] + 1) - 1, 0) if numbers else 0  # the second frame's repeats
        self.repeats = steps.count((1, 0)) - self.masks
        self.steady = bool(numbers) and set(steps) <= {(1, 0), (1, 1)} and self.repeats <= REPEATS
        self.frames = len({found[0] for found in numbers})
        self.begun = self.at(r'Lab: a set begun')
        self.refused = self.at(r"Lab: the grass's second buffer refused")
        self.kept = self.at(r"Last frame's scene: kept from now on")
        self.given = self.at(r"Last frame's scene: given back for its memory")
        self.left = self.at(r"Last frame's scene: given back[^\n]*?")
        self.thrown = self.at(r"Last frame's scene: thrown away as it came")
        self.steps = self.at(r"Last frame's scene: its clusters have more room")
        self.not_made = self.at(r"Last frame's scene: could not be made")
        self.last = max(self.traces, default=0)

    def at(self, what):
        return [int(number) for number in re.findall(what + r' at trace (\d+)', self.text)]

    def apart(self, first, last):
        """The frames from trace `first` to trace `last`."""
        return self.traces[last]['frame'] - self.traces[first]['frame']

    def pages(self, first, last):
        """The page's word in the traces first .. last in which the row is on and torches ask."""
        return [here['page'] for trace, here in self.traces.items() if first <= trace <= last and here['asked']]

    def told(self, name, first=0, last=1 << 30):
        """What the traces first .. last say of `name`, by trace."""
        return {trace: here[name] for trace, here in self.traces.items() if first <= trace <= last and name in here}

    def stays(self, first):
        """The set stands from trace `first` to the end."""
        return bool(first) and set(self.told('kept', first).values()) == {2} and not [trace for trace in self.left if trace > first]

    def layer(self):
        errors = re.findall(r'D3D12:? (?:ERROR|CORRUPTION)[^\n]*', self.text)
        return 'debug layer on' in self.text and not errors, f'{len(errors)} errors of the debug layer {errors[:1]}'


def judge_first(log, traces):
    errors = re.findall(r'D3D12: (?:ERROR|CORRUPTION)[^\n]*', log.text)
    return {'set-up': ('debug layer on' in log.text, 'the debug layer is on'),
            'layer': (not errors, f'{len(errors)} errors of the debug layer {errors[:1]}'),
            'set': (bool(log.kept) and not log.left, f'kept at {log.kept}, given back at {log.left}')}


def judge_grass(log, traces):
    waits = [log.apart(given, begun) for given, begun in zip(log.given, log.begun[1:])]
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
    ahead = 'clusters ahead of need' in log.text
    return {'set-up': (refusals == [str(LIMIT)] * 2 and ahead and bool(full) and bool(crowded) and last in crowded, f'rooms refused {refusals}, ahead of need {ahead}, at the most from {full[:1]}, crowd at the limit from {crowded[:1]}'),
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


def judge_layer(log, traces):
    return {'set-up': ('debug layer on' in log.text, 'the debug layer is on'), 'layer': log.layer()}


def judge_sun(log, traces):
    kept = (log.kept or [0])[0]
    sun = {log.traces[trace]['frame']: stands for trace, stands in log.told('sun', kept).items()}
    there = sum(sun.values())
    return {**judge_layer(log, traces), 'set': (log.stays(kept), f'kept at {log.kept}, given back at {log.left}'),
            'sun': (there >= max(20, len(sun) * 4 // 5), f'the sun in the memory in {there} of the {len(sun)} frames behind the set')}


def judge_step(log, traces):
    kept, step = (log.kept or [0])[0], (log.steps or [0])[0]
    begun = max((trace for trace in log.at(r'Lab: a step begun') if trace <= step), default=0)
    said = log.pages(kept, log.last).count(1)
    return {'set-up': (bool(log.kept) and bool(begun), f'kept at {log.kept}, a step begun at {begun}'),
            'set': (bool(step) and log.stays(kept), f'steps at {log.steps}, given back at {log.left}'),
            'soon': (bool(step) and step - begun <= SOON, f'the step {step - begun} traces behind its begin'),
            'page': (said == 0, f'the page speaks in {said} traces with the set'), 'layer': log.layer()}


def judge_commit(log, traces):
    maps = max(log.told('maps').values(), default=-1)
    return {**judge_step(log, traces), 'maps': (maps == 0, f'{maps} heaps mapped')}


def judge_less(log, traces):
    kept, gaps = (log.kept or [0])[0], [log.apart(before, after) for before, after in zip(log.not_made, log.not_made[1:])]
    law = [WAIT << min(index, 6) for index in range(len(gaps))]
    said = log.pages(kept, log.last).count(1)
    return {'set-up': (bool(kept) and len(log.not_made) >= (4 if traces > 500 else 1) and not log.steps, f'kept at {log.kept}, steps refused at {log.not_made}'),
            'wait': (all(least <= gap <= least + SLACK for gap, least in zip(gaps, law)), f'waited {gaps}, wanted {law}'),
            'set': (log.stays(kept), f'given back at {log.left}'), 'page': (said == 0, f'the page speaks in {said} traces with the set'),
            'read': (sum(log.told('valid').values()) >= 100, f"last frame's scene stands for the rays in {sum(log.told('valid').values())} traces")}


def judge_gone(log, traces):
    off = [trace for trace, here in log.traces.items() if not here['row']]
    step, thrown = (log.at(r'Lab: a step begun') or [0])[0], (log.thrown or [0])[0]
    again = [trace for trace in log.begun if trace > thrown]
    said = log.pages(0, log.last).count(1)
    return {'set-up': (len(off) == 5 and 0 < step < off[0] and off[-1] < thrown and not log.steps, f'a step begun at {step}, the row off in {off}, thrown away at {log.thrown}'),
            'set': (log.left == off[:1] and len(log.thrown) == 1 and bool(again) and again[0] <= thrown + 10 and len(log.kept) == 2,
                    f'given back at {log.left}, begun at {log.begun}, kept at {log.kept}'),
            'page': (said == 0, f'the page speaks in {said} traces'), 'layer': log.layer()}


def jumped(log):
    """The first trace whose crowd is over 3/4 of the first room, with a set there."""
    return next((trace for trace, here in log.traces.items() if here['crowd'] * 4 > ROOM * 3), 0)


def judge_plants(log, traces):
    jump, kept = jumped(log), (log.kept or [0])[0]
    said, missing = log.pages(kept, log.last).count(1), sum(log.told('missing', kept).values())
    held, stood = log.at(r'Lab: a larger room is with its worker'), sum(1 for count in log.told('standing').values() if count)
    return {'set-up': (0 < kept < jump and len(held) == 1 and stood >= 6 and max(log.told('small').values(), default=0) >= 2, f'kept at {log.kept}, the crowd from {jump}, its room asked at {held}, plants stand in {stood} traces'),
            'set': (log.stays(kept) and bool([trace for trace in log.steps if trace > jump]), f'steps at {log.steps}, given back at {log.left}'),
            'missing': (missing == 0, f'{missing} clusters missing'), 'page': (said == 0, f'the page speaks in {said} traces with the set')}


def judge_back(log, traces):
    kept, given = (log.kept or [0])[0], (log.given or [0])[0]
    room = next((trace for trace, here in log.traces.items() if trace > given and here['room'] >= CROWD), 0)
    sway = next((trace for trace, count in log.told('standing', room).items() if not count), 0) if room else 0
    beside = sum(1 for count in log.told('kept', room, room + 32).values() if count == 2)
    return {'set-up': (0 < kept < given and 'No memory for a room of' in log.text, f'kept at {log.kept}, given back at {log.given}'),
            'wait': (0 < room <= given + 12, f'the larger room {room - given} traces behind the set'),
            'sway': (31 <= sway - room <= 36 and beside >= 10, f'the plants sway {sway - room} traces later, a set beside them in {beside}')}


def judge_noloop(log, traces):
    given = (log.given or [0])[0]
    again, pages = [trace for trace in log.begun if trace > given], log.pages(given, log.last)
    return {'set-up': (bool(log.kept) and 0 < log.kept[0] < given and 'No memory for a room of' in log.text, f'kept at {log.kept}'),
            'loop': (len(log.given) == 1 and not again, f'given back at {log.given}, begun again at {again}'),
            'page': (bool(pages) and not pages.count(0), f'the page is silent in {pages.count(0)} traces without a set')}


def judge_grow(log, traces):
    held = (log.at(r'Lab: a larger room is with its worker') or [0])[0]
    pages = log.pages(held + 12, log.last)
    return {'set-up': (bool(held) and 'No memory for a room of' in log.text and [trace for trace, here in log.traces.items() if here['row']][:1] == [held], f'the room asked and the row on from {held}'),
            'set': (not log.begun, f'begun at {log.begun}'), 'page': (bool(pages) and not pages.count(0), f'the page is silent in {pages.count(0)} traces after the refusal')}


def judge_fit(log, traces):
    jump, kept, turns = jumped(log), (log.kept or [0])[0], log.told('turn')
    twice = [trace for trace in turns if trace > jump and turns[trace] == 0 == turns.get(trace - 1, 1)]
    missing = sum(log.told('missing', kept).values())
    again = next((trace for trace, valid in log.told('valid', twice[0] + 1).items() if valid), 0) if twice else 0
    return {'set-up': (0 < kept < jump, f'kept at {log.kept}, the captures from {jump}'), 'turn': (bool(twice), f'the first set twice at {twice}'),
            'missing': (missing == 0, f'{missing} clusters missing'),
            'set': (log.stays(kept) and bool([trace for trace in log.steps if trace > jump]) and 0 < again <= jump + 25, f'steps at {log.steps}, given back at {log.left}, read again from {again}')}


def judge_full(log, traces):
    jump, kept, given = jumped(log), (log.kept or [0])[0], (log.left or [0])[0]
    begun = next((trace for trace in log.begun if trace > given), 0)
    wait = log.apart(given, begun) if given and begun else 0
    pages, after = log.pages(given, begun - 1), log.pages(begun, log.last)
    page, before = log.told('page'), log.told('before')
    lost = [trace for trace in before if trace - 1 in page and before[trace] != page[trace - 1]]
    return {'set-up': (0 < kept < jump and bool(log.not_made), f'kept at {log.kept}, the captures from {jump}, steps refused at {log.not_made}'),
            'set': (jump < given <= jump + 6 and 2 * WAIT <= wait <= 2 * WAIT + SLACK, f'given back at {log.left}, begun at {log.begun}, {wait} frames behind it'),
            'page': (bool(pages) and not pages.count(0) and bool(after) and not after.count(1), f'the page is silent in {pages.count(0)} traces of the wait and speaks in {after.count(1)} after it'),
            'bit': (bool(before) and not lost, f'the bit is lost before the trace decides it at {lost[:4]}')}


def judge_late(log, traces):
    landed = [int(found) for found in re.findall(r'Lab: a larger placed room in the turn of set 1 at trace (\d+)', log.text)]
    turns = log.told('turn')
    sent = [trace for trace in landed if turns.get(trace + 1) == 0 == turns.get(trace, 1)]
    return {'set-up': (bool(landed) and bool(log.kept) and log.kept[0] < landed[0], f'kept at {log.kept}, the room landed at {landed}'),
            'turn': (sent == landed, f'that frame in the first set at {sent}'), 'top': ('Test: FAULT' not in log.text, 'no top level smaller than the room'), 'layer': log.layer()}


def judge_refused(log, traces):
    seen, valid = [trace for trace, refused in log.told('refused').items() if refused], log.told('valid')
    again = next((trace for trace in valid if seen and trace > seen[-1] and valid[trace]), 0)
    return {'set-up': (bool(seen) and bool(log.kept) and log.kept[0] < seen[0] and valid.get(seen[0] - 2) == 1, f'refused before {seen}, kept at {log.kept}'),
            'kept': (not [trace for trace in seen if log.traces[trace]['kept'] != 2], f'scenes kept there {[log.traces[trace]["kept"] for trace in seen]}'),
            'read': (not [trace for trace in seen if valid[trace]], f'read there at {[trace for trace in seen if valid[trace]]}'),
            'again': (bool(seen) and 0 < again <= seen[-1] + 40, f'read again from {again}')}


def judge_restart(log, traces):
    before, again, behind = log.text.partition('starts again without')
    first, second = (Log(part).kept for part in (before, behind))
    return {'set-up': (bool(again) and bool(first), f'a set kept at {first}, then the scene starts again without clusters'), 'set': (bool(second), f'kept behind it at {second}')}


def judge_neeat(log, traces):
    said = [here['page'] for here in log.traces.values()].count(1)
    return {'set-up': ('NEE-AT ran' in log.text, 'NEE-AT picks the torches'), 'set': (not log.begun, f'begun at {log.begun}'), 'page': (said == 0, f'the page speaks in {said} traces')}


def judge_room(log, traces):
    given = (log.given or [0])[0]
    begun = next((trace for trace in log.begun if trace > given), 0)
    sun, page = log.told('sun'), log.told('page', given, begun - 1)
    silent = [trace for trace, said in page.items() if not said] + [trace for trace, said in log.told('before', given + 1, begun).items() if not said]
    left = [trace for trace, stands in sun.items() if given < trace <= begun and stands]
    back = next((trace for trace in sun if trace > begun and sun[trace]), 0)
    return {'set-up': (130 <= given <= 132 and bool(begun) and bool(sun.get(given)), f'kept at {log.kept}, given back at {log.given}, the sun in its memory before: {sun.get(given)}'),
            'sun': (not left and 0 < given < back and log.apart(given, back) <= WAIT + SLACK, f'the sun still in its memory at {left[:3]}, back at {back}'),
            'page': (bool(page) and not silent, f'the page is silent at {silent[:4]}')}


def judge_none(log, traces):
    ends = max((here['frame'] for here in log.traces.values()), default=0) - SUN_ENDS  # the last frame in which the sun asks
    last = max((trace for trace, here in log.traces.items() if here['frame'] <= ends), default=0)
    made, sun = [trace for trace, there in log.told('di', 0, last).items() if there], sum(log.told('sun', 0, last).values())
    begun, silent = [trace for trace in log.begun if trace <= last], log.pages(80, last).count(0)
    asked = sum(here['asked'] for here in log.traces.values())
    return {'set-up': (asked >= traces // 2, f'the sun asks in {asked} traces'), 'nothing': (not made and not begun and not sun, f"the torches' memory made at {made[:1]}, sets begun at {begun}"),
            'page': (bool(log.pages(80, last)) and not silent, f'the page is silent in {silent} traces')}


def judge_day_late(log, traces):
    looks = [int(found) for found in re.findall(r'looked for memory at frame \d+ \(trace (\d+)\)', log.text)]
    refused = [trace for trace in looks if trace <= 700]
    wait = WAIT << max(len(refused) - 1, 0)
    back = next((trace for trace, stands in log.told('sun').items() if stands), 0)
    return {'set-up': (len(refused) >= 3 and refused[-1] + wait + SLACK <= traces, f'memory refused at {refused}'),
            'back': (bool(refused) and 700 < back and log.apart(refused[-1], back) <= wait + SLACK, f'the sun is back at {back}, the last wait {wait} frames')}


JUDGES = {'layer': judge_layer, 'sun': judge_sun, 'step': judge_step, 'commit': judge_commit, 'less': judge_less, 'gone': judge_gone, 'plants': judge_plants, 'back': judge_back,
          'noloop': judge_noloop, 'grow': judge_grow, 'fit': judge_fit, 'full': judge_full, 'late': judge_late, 'refused': judge_refused, 'restart': judge_restart,
          'neeat': judge_neeat, 'room_sun': judge_room, 'day_room': judge_room, 'day_none': judge_none, 'day_tight': judge_none, 'day_late': judge_day_late,
          'first': judge_first, 'grass': judge_grass, 'limit': judge_limit, 'row': judge_row}
RED = {'grass_fault': 'wait', 'limit_fault': 'set', 'row_fault': 'wait', 'less_fault': 'page', 'plants_fault': 'set', 'back_fault': 'wait', 'noloop_fault': 'loop',
       'grow_fault': 'set', 'full_fault': 'bit', 'refused_fault': 'read', 'day_room_fault': 'page', 'day_none_fault': 'nothing', 'day_tight_fault': 'nothing', 'day_late_fault': 'back'}  # the rule that must find it


def judge(name, text):
    """Whether a start is as it must be (a fault: red by its own rule), and what was seen."""
    traces = {row[0]: row[1] for row in ROWS}[name]
    log = Log(text)
    rules = JUDGES[name.removesuffix('_fault')](log, traces)
    rules['told'] = ((log.steady and log.frames >= traces * 9 // 10) or name == 'restart',  # its scene counts anew
                      f'{log.frames} of {traces} frames told, asked again {log.masks} times for the masks and {log.repeats} times else, frames and traces in step: {log.steady}')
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


def made_up_first(name, fault, worker=4):
    """A log as the helper writes it when it does what the bars say, or what the planted fault does."""
    kind, lines, page, standing, waiting = name.removesuffix('_fault'), [], 0, 0, 0
    begun, failures, room = 0, 0, 32768
    say = lambda what, trace: lines.append(f"[TW ray tracing] Last frame's scene: {what} at trace {trace} (900 MB, 20000 MB free).")
    first = 0
    for trace in range(1, {row[0]: row[1] for row in ROWS}[name] + 1):
        row = not (kind == 'row' and first and first + 3 <= trace <= first + 7)
        if kind == 'limit' and trace in (3, 4, 5):
            if trace == 3:
                lines += [f'[TW ray tracing] No memory for a room of {LIMIT} clusters ahead of need: 32768 stay, asked again in 60 frames.'] * 2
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


def made_up_more(name, fault):
    """The same for the starts of MORE_ROWS: 40 traces in, a set stands; then what the start does to it."""
    kind, traces = name.removesuffix('_fault'), {row[0]: row[1] for row in ROWS}[name]
    lines = [] if kind == 'less' else ['[TW ray tracing] Ray tracing ready (D3D12 debug layer on).']
    say = lambda what, trace: lines.append(f"[TW ray tracing] Last frame's scene: {what} at trace {trace} (900 MB, 20000 MB free).")
    lab = lambda what, trace: lines.append(f'[TW ray tracing] Lab: {what} at trace {trace}.')
    sets, pages, off, twice, still, jumps = [(40, 1 << 30)], [], [], [], [], kind in ('plants', 'back', 'noloop', 'grow', 'fit', 'full')
    room, room_from, refused, sun, di, lost = 32768, 0, 0, [], False, []
    if kind in ('step', 'commit'):
        lab('a step begun', 60), say('its clusters have more room', 63)
    elif kind == 'sun':
        sun = [(41, 1 << 30)]
    elif kind == 'less':
        for trace in (62, 122, 242, 482):
            if trace < traces: say('could not be made', trace)
        pages = [(62, 63)] if fault else []
    elif kind == 'gone':
        sets, off = [(40, 63), (77, 1 << 30)], range(63, 68)
        lab('a step begun', 60), say('given back, its row is off', 63), say('thrown away as it came', 72)
    elif kind == 'plants':
        lab('a larger room is with its worker', 162)
        still, room, room_from, twice = range(161, 172), 67584, 171, range(161, 172)
        if fault:
            sets, pages = [(40, 163), (227, 1 << 30)], [(163, 223)]
            say('given back for its memory, it has no room for the clusters', 163)
        else:
            say('its clusters have more room', 174)
    elif kind == 'back':
        room, room_from = 67584, 230 if fault else 170
        sets, still = [(40, 164), (room_from + 8, 1 << 30)], range(161, room_from + 33)
        lines.append('[TW ray tracing] No memory for a room of 67584 clusters ahead of need: 32768 stay, asked again in 60 frames.'), say('given back for its memory', 164)
    elif kind == 'noloop':
        sets, pages = [(40, 163)] + ([(228, 288)] if fault else []), [(163, 224), (288, 1 << 30)] if fault else [(163, 1 << 30)]
        lines.append('[TW ray tracing] No memory for a room of 49152 clusters ahead of need: 32768 stay, asked again in 60 frames.'), say('given back for its memory', 163)
        if fault: say('given back for its memory', 288)
    elif kind == 'grow':
        sets, pages, off = ([(167, 171)] if fault else []), [(171, 1 << 30)], range(162)
        lab('a larger room is with its worker', 162), lines.append('[TW ray tracing] No memory for a room of 49152 clusters ahead of need: 32768 stay.')
        if fault: say('given back for its memory', 171)
    elif kind == 'fit':
        twice, room, room_from = range(161, 164), 40960, 161
        say('its clusters have more room', 164)
    elif kind == 'full':
        sets, pages, room, room_from = [(40, 164), (289, 1 << 30)], [(164, 285)], 40960, 161
        say('could not be made', 163), say('given back for its memory, it has no room for the clusters', 164)
        lost = range(165, 286) if fault else []
    elif kind == 'late':
        lab('a larger placed room in the turn of set 1', 130)
        twice = [131]
    elif kind == 'refused':
        refused = 160
    elif kind == 'restart':
        say('kept from now on', 9), lines.append('Ray tracing: the driver refused Mega Geometry, the scene starts again without it')
    elif kind == 'neeat':
        sets = []
        lines.append('[TW ray tracing] NEE-AT ran')
    elif kind in ('room_sun', 'day_room'):
        sets, pages, sun, di = [(40, 130), (194, 1 << 30)], [(130, 190)], [(41, 131), (195, 1 << 30)], True
        say('given back for its memory', 130)
        lost = range(131, 191) if fault else []
    elif kind in ('day_none', 'day_tight'):
        sets, pages, di = ([(8, 1 << 30)] if fault and kind == 'day_tight' else []), [(3, 1 << 30)], fault
    elif kind == 'day_late':
        looks = [9, 69, 189, 429] + ([] if fault else [909])
        lines += [f'[TW ray tracing] Test: Path-Traced Torch Light looked for memory at frame {trace + 9} (trace {trace}).' for trace in looks]
        sun = [] if fault else [(910, 1 << 30)]
    inside = lambda spans, trace: any(first <= trace < last for first, last in spans)
    turn = page = 0
    for trace in range(1, traces + 1):
        for first, _ in sets:
            if trace == first - 4: lab('a set begun', trace)
            if trace == first: say('kept from now on', trace)
        kept, before, page = 2 if inside(sets, trace) else 1, page, int(inside(pages, trace))
        turn = 0 if trace in twice or kept == 1 else 1 - turn
        if trace == 130 and kind == 'late': turn = 0  # the turn behind it is the second set's, sent to the first
        crowd = {'plants': 45000, 'back': 45000, 'noloop': 28000, 'grow': 28000}.get(kind, 37435) if jumps and trace > 160 else 9000
        lab(f'frame {trace + 100} page {page} kept {kept} row {int(trace not in off)} asked {int(trace > 1 and trace not in off)} crowd {crowd} '
            f'room {room if room_from and trace >= room_from else 32768} of 393216', trace)
        no_read = trace == refused and not fault
        lab(f'turn {turn} small {2 if trace in twice else 0} valid {int(kept == 2 and trace not in twice and not no_read)} refused {int(trace == refused)} '
            f'standing {45000 if trace in still else 0} missing 0 before {0 if trace in lost else before} sun {int(inside(sun, trace))} di {int(di)} maps {0 if kind == "commit" else 9}', trace)
    return '\n'.join(lines)


def renumbered(text, frame_of):
    return re.sub(r'(Lab: frame )\d+( [^\n]* at trace )(\d+)', lambda found: f'{found[1]}{frame_of(int(found[3]))}{found[2]}{found[3]}', text)


def self_test():
    bad = []
    made_up = lambda name, fault, **words: (made_up_more if name in [row[0] for row in MORE_ROWS] else made_up_first)(name, fault, **words)
    for name, _, _ in ROWS:
        good, seen = judge(name, made_up(name, name in RED))
        bad += [] if good else [f'{name}: {seen}']
        # Requests of a frame repeated at the opening change nothing; two traces a frame, or a frame left out, are seen.
        if judge(name, renumbered(made_up(name, name in RED), lambda trace: trace + 100 - min(max(trace - 2, 0), 2)))[0] != good:
            bad.append(f'{name}: another answer with repeated requests')
        if name != 'restart' and (judge(name, renumbered(made_up(name, name in RED), lambda trace: trace // 2))[0]
                                  or judge(name, renumbered(made_up(name, name in RED), lambda trace: trace + (trace > 5)))[0]):
            bad.append(f'{name}: frames and traces apart are not seen')
        # The other way round: a fault's start that behaves, and a right start with the fault in it.
        if name in RED and judge(name, made_up(name, False))[0]:
            bad.append(f'{name}: green though nothing is wrong')
        if f'{name}_fault' in RED and judge(name, made_up(name, True))[0]:
            bad.append(f'{name}: the fault is not seen')
        if name == 'limit' and judge(name, made_up(name, False, worker=7))[0]:
            bad.append(f'{name}: a heap a trace is not seen')
        if judge(name, '')[0]:
            bad.append(f'{name}: an empty log is green')
    # The second frame may be asked as often as the masks need, another one at most REPEATS times more.
    asked = lambda frame, more: Log('\n'.join(f'Lab: frame {at} page 0 kept 1 row 1 asked 1 crowd 9 room 9 of 9 at trace {trace}.'
                                              for trace, at in enumerate([*range(100, frame), *[frame] * more, *range(frame, 200)], 1))).steady
    if not (asked(101, 150) and asked(140, REPEATS)) or asked(140, REPEATS + 1):
        bad.append("the harness's repeats are not told apart")
    # What comes once the harness has ended the sun is not judged, what comes a frame earlier is.
    for at, right in ((199, True), (198, False)):
        if judge('day_tight', made_up('day_tight', False) + f'\n[TW ray tracing] Lab: a set begun at trace {at}.')[0] != right:
            bad.append(f'day_tight: a set begun at trace {at} is judged wrongly')
    # The sun that leaves its memory while the set stays.
    if judge('sun', re.sub(r'sun 1( di \d maps \d+ at trace (?:7[5-9]|8\d|90)\.)', r'sun 0\1', made_up('sun', False)))[0]:
        bad.append('sun: a sun that leaves is not seen')
    print('\n'.join(bad) if bad else 'PASS the judge: right logs green, each fault red, empty logs red')
    return 1 if bad else 0


if __name__ == '__main__':
    if sys.argv[1:2] == ['lab'] and len(sys.argv) == 3:
        lab(sys.argv[2])
    elif sys.argv[1:] == ['rows']:
        print('\n'.join(f'{name}|{traces}{" 1 4465" if "HARNESS_DI_SUN" in words else ""}|{words}' for name, traces, words in ROWS))
    elif sys.argv[1:2] == ['judge'] and len(sys.argv) >= 3:
        sys.exit(judge_all(sys.argv[2], sys.argv[3:]))
    elif sys.argv[1:] == ['self']:
        sys.exit(self_test())
    else:
        sys.exit(__doc__)
