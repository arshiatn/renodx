"""Whether the add-on tells the rays who has lost a limb (R-2939): one recorded frame of the game (its trace request), no card.
  python -I -B limbs_rays.py <frame folder> [as_if_flagged] < /dev/null
First word PASS: soldiers' draws carry RT_SEVERED (rt_core.hpp compact_flags, addon.cpp .severed), somebody is cut in them (the rows' fourth number, the captures),
the fourth numbers of every other solid man are 1 (flagged: 0 to 1), and no draw without the flag has a cut man. NOT RUN: flags there, nobody cut (no lost limb in this frame). FAIL: else.
`as_if_flagged` (to try this judge on sever.py's made recording, whose draws have no flag): every soldier counts as flagged."""
import pathlib, sys
import numpy
HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import scene
RT_SEVERED, MARK = 1048576, 0x7C017C01
folder, every = sys.argv[1], 'as_if_flagged' in sys.argv[2:]
world = scene.Scene(folder)
soldiers = world.soldiers()
flagged = cut = clusters_ask = clusters_gone = 0
odd, unflagged_cut, bodies, worst = 0, 0, 0, []
for draw in soldiers:
    flag, masked = every or bool(draw[3] & RT_SEVERED), bool(draw[3] & scene.RT_FOLIAGE)
    flagged += flag
    _, descs, corners, cluster, _ = world.sets[draw[0]]
    for index in range(draw[2]):
        bodies += 1
        man = world.man(draw, index)[1]
        fourth = man[:, 3]
        lost = (fourth.view('<u4') == MARK) if masked else fourth < 0
        if not lost.any():
            # A whole man: 1 without a list, 1 less the limit or a little less with one; a draw without the flag: 1. (NaN: a stale draw's.)
            if not masked and not numpy.isnan(fourth).any():
                odd += int(not (fourth <= 1).all() if flag else not (fourth == 1).all())
            continue
        if not flag:
            unflagged_cut += 1
            continue
        cut += 1
        of = lost[corners]
        some = numpy.bincount(cluster, of.any(axis=1), len(descs)) > 0
        stands = numpy.bincount(cluster, ~of.any(axis=1) if masked else ~of.all(axis=1), len(descs)) > 0
        clusters_ask, clusters_gone = clusters_ask + int(some.sum()), clusters_gone + int((some & ~stands).sum())
        if len(worst) < 8:
            worst.append(f"{'cut-out' if masked else 'solid'} {int(some.sum())} of {len(descs)} clusters ask, {int((some & ~stands).sum())} gone, at {numpy.round(man[0, :3].astype(float), 1).tolist()}")
fail = flagged == 0 or odd != 0 or unflagged_cut != 0
print('FAIL' if fail else ('PASS' if cut else 'NOT RUN'), f"{len(soldiers)} soldiers' draws, {flagged} with RT_SEVERED (> 0); {bodies} bodies, {cut} cut (> 0), "
      f"{clusters_ask} clusters ask, {clusters_gone} gone; {odd} whole ones with another number (0), {unflagged_cut} cut in a draw without the flag (0)")
for line in worst:
    print('  ', line)
