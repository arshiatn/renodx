# dlaa_bridge.h's flag words against each other and the helper's TRACE_* / LIGHTS_* bits (bits.py, CPU only, ~1 s; R-1032,
# R-157 lane I, d_lanei_1207 12.2 / 12.6 / 13.4). The tree must PASS and each of the 9 must-fail controls applied to it must
# FAIL for its reason (one that does not makes the test INVALID). -Ref: git refs read with git show instead of the worktree,
# e.g. -Ref atn-mods, w1_hcp_1207, w1_hcc_1207, helper_ab_1201. Run at every merge into atn-mods and before every hand-back
# that adds a flag constant. Then the block's layout in both builds with its planted faults (layout.py; the worktree's alone).
param([string[]]$Ref = @())
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
& python -I (Join-Path $PSScriptRoot 'bits.py') $repairRoot @Ref
if ($LASTEXITCODE -ne 0) { throw "Bridge bits test failed (exit ${LASTEXITCODE}: 1 FAIL, 2 INVALID)" }
if ($Ref.Count) { return }
& python -I (Join-Path $PSScriptRoot 'layout.py') $repairRoot (Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_bridge_bits') (Split-Path -Leaf $repairRoot))
if ($LASTEXITCODE -ne 0) { throw "Bridge layout test failed (exit ${LASTEXITCODE}: 1 FAIL, 2 INVALID)" }
