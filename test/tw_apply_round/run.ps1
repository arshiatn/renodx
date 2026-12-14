# D5 on the GPU with the real apply (d_f16_audit_1212 rev 4, R-1623; tests.cpp): twattila/light_bounce_apply.hlsli under
# stub_apply_host.hlsli, compiled from this tree with the build's flags (fxc: __SHADER_TARGET_MAJOR / MINOR, NDEBUG,
# /Gec, /O3), per pixel, per sample (LIGHT_BOUNCE_MSAA), Fast MSAA (+ LIGHT_BOUNCE_PIXEL) and "share" (per pixel, t52's
# share 0.7 on built f32 ties, tests.cpp: there a mad of `added`'s last product into D5's sum shows; at share 1 it is
# exact). Three arms:
#  built   with CONTROL_BOUNCE_APPLY_PRECISE (B5-c's test form, float_grid.hlsli)
#  player  without it: the form the add-ons ship
#  mutant  rev 2's form (the sum's step taken as it is, no step up to the f16 grid; a copy of float_grid.hlsli), with
#          the define
# Also Q1c-N5's coverage: d takes every float11 / float10 code (0, the subnormals, [32, 2^15) included).
#
# Bars (written 12-12 13:3x by lane f16i_1212, before any data; never loosened):
#  B5-a' every value D5 stores == RNE_t(f32(d + s)) (s the same apply's source, d the light it found): 0 off per pixel,
#     per sample (4x MSAA) and on Fast MSAA's equal-sample pixels.
#  B5-edge Fast MSAA's differing-sample pixels store exactly the raw arm's bytes (today's apply): 0 off.
#  CONTROL the raw arm (today's apply, ONE / ONE into the same light) misses RNE_t(f32(d + s)) on >= 1% of the values with
#     s > 0 (d_f16_audit_1212 rvf16s3 NIT 6's denominator), else that mode is UNJUDGED.
#  MUTANT (GPU only: WARP's blend has no f16 step, Q1c M5) the no-step-up form misses on >= 1 value per pixel and per
#     sample, else B5-a' cannot see the step up (UNJUDGED).
#  Exit 0 only with all of them; 3: UNJUDGED.
# Provenance (amendment 12-12 14:4x, lane f16f_1212, after rvf16s4 S4): git shows these bars first in 347088ad1 (13:46),
#  after this test's first WARP run (13:44); c9fd278f8 (13:50) then changed the label above from 13:5x to 13:3x. Neither
#  edit changed a bar's text. So the 13:44 WARP run is information, not a run judged by bars fixed before it; the 5090
#  run and every later run are. 14:4x: the mutant's edit string follows float_grid.hlsli's inlined step up (the mutant
#  itself is unchanged: the sum's step as it is).
# Amendment 12-14 05:1x (lane f16i_1212, f16j4; f16j3 reviews Opus S1 / N4, Sonnet S1), before any data of its arm and
#  mode; no bar above loosened (they judge the built arm, as before):
#  - "share" is a mode for B5-a' and CONTROL (built arm); the MUTANT stays per pixel and per sample.
#  - The player arm, every mode: CONTROL and B5-edge as above (its raw arm is its own compile; Fast MSAA's edge pixels
#    add `added` plainly in both draws). B5-own: every value D5 stores lies within [RNE_t(f32(d + s - u)),
#    RNE_t(f32(d + s + u))], u s's f32 ULP: the right rounding of its own sum, which without `precise` may be fxc's mad
#    (the exact product x share + d, within 0.5 ULP of s of d + s): 0 off. B5-a' is information only for it: without
#    `precise` D5 need not add the source draw's `added` bit for bit (expected to miss in "share"; B5-c's finding).
#  - MUTANT also misses B5-own on >= 1 value per pixel and per sample, else B5-own cannot see the step up (UNJUDGED).
#
# -OutDir: where the csos and the exe are built and run (tools\tw\testbin's subfolder); else build\tw_apply_round_test.
# -CMakeCache: another tree's (its FXC_BIN). amd64 only. -CompileOnly: build, run nothing (the dry run). -Warp (or
# RENODX_TW_TEST_WARP=1): on WARP, no lock. Else a shared ticket of tools\tw's GPU lock (-Lock); -NoLock: the caller's.
param([string]$OutDir = '', [string]$CMakeCache = '', [string]$Lock = '', [switch]$Warp, [switch]$NoLock, [switch]$CompileOnly)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_apply_round'
$testBuild = if ($OutDir) { $OutDir } else { Join-Path $repairRoot 'build\tw_apply_round_test' }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null

$cache = @('build\CMakeCache.txt', 'build32\CMakeCache.txt') | ForEach-Object { Join-Path $repairRoot $_ } |
         Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
if ($CMakeCache) { $cache = $CMakeCache }
if (-not $cache) { throw 'No CMakeCache.txt: pass -CMakeCache (another tree''s)' }
$fxc = (Select-String -LiteralPath $cache -Pattern '^FXC_BIN:FILEPATH=(.*)$').Matches[0].Groups[1].Value

# The mutant: twattila's shader headers with FloatGridAddSource's step up removed.
$mutantRoot = Join-Path $testBuild 'mutant\twattila'
New-Item -ItemType Directory -Force -Path $mutantRoot | Out-Null
Get-ChildItem -LiteralPath (Join-Path $repairRoot 'src\games\twattila') -File | Where-Object { $_.Extension -in '.hlsli', '.h' } |
  Copy-Item -Destination $mutantRoot -Force
$gridPath = Join-Path $mutantRoot 'float_grid.hlsli'
$grid = [System.IO.File]::ReadAllText($gridPath)
$noStep = $grid.Replace('? ceil(sum_step * asfloat(0x7F000000u - asuint(ulp))) * ulp : added', '? sum_step : added')
if ($noStep -eq $grid) { throw 'The mutant edit did not apply (float_grid.hlsli changed?)' }
[System.IO.File]::WriteAllText($gridPath, $noStep)

$compile = {
  param($source, $target, $output)
  $arguments = @($source, '/T', $target, '/D', "__SHADER_TARGET_MAJOR=$($target[3])", '/D', "__SHADER_TARGET_MINOR=$($target[5])",
                 '/DNDEBUG', '/Gec', '/nologo', '/O3', '/E', 'main', '/Fo', $output)
  $ErrorActionPreference = 'Continue'
  & $fxc @arguments 2>$null | Out-Null
  $ErrorActionPreference = 'Stop'
  if ($LASTEXITCODE -ne 0) { throw "Compile failed: $source" }
}
$stub = (Join-Path $testRoot 'stub_apply_host.hlsli').Replace('\', '/')
$modes = [ordered]@{ pixel = @(); sample = @('#define LIGHT_BOUNCE_MSAA'); fast = @('#define LIGHT_BOUNCE_MSAA', '#define LIGHT_BOUNCE_PIXEL');
                     share = @() }
$apply = (Join-Path $repairRoot 'src\games\twattila\light_bounce_apply.hlsli').Replace('\', '/')
$armLines = @{ built = @('#define CONTROL_BOUNCE_APPLY_PRECISE'); player = @(); mutant = @('#define CONTROL_BOUNCE_APPLY_PRECISE') }
$applyOf = @{ built = $apply; player = $apply; mutant = (Join-Path $mutantRoot 'light_bounce_apply.hlsli').Replace('\', '/') }
foreach ($arm in $armLines.Keys) {
  foreach ($mode in $modes.Keys) {
    $entry = Join-Path $testBuild "apply.$mode.$arm.ps_5_0.hlsl"
    $lines = @($armLines[$arm]) + @($modes[$mode]) + @("#include `"$stub`"", "#include `"$($applyOf[$arm])`"")
    [System.IO.File]::WriteAllText($entry, ($lines -join "`n") + "`n")
    & $compile $entry 'ps_5_0' (Join-Path $testBuild "apply.$mode.$arm.cso")
  }
}
& $compile (Join-Path $testRoot 'fill.ps_5_0.hlsl') 'ps_5_0' (Join-Path $testBuild 'fill.cso')
& $compile (Join-Path $testRoot 'unpack.ps_5_0.hlsl') 'ps_5_0' (Join-Path $testBuild 'unpack.cso')
& $compile (Join-Path $repairRoot 'src\games\twattila\light_bounce_vs.vs_5_0.hlsl') 'vs_5_0' (Join-Path $testBuild 'vs.cso')

$ErrorActionPreference = 'Continue'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /W3 `
    "$testRoot\tests.cpp" /Fe:apply_round_gpu.exe /link d3d11.lib dxgi.lib
if ($LASTEXITCODE -ne 0) { throw 'apply_round GPU test compile failed' }
if ($CompileOnly) {
  "Built $testBuild\apply_round_gpu.exe and its csos (-CompileOnly: not run)."
  exit 0
}
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
$callerWarp = $env:RENODX_TW_TEST_WARP
$Warp = $Warp -or $env:RENODX_TW_TEST_WARP -eq '1'
if ($Warp) {
  $env:RENODX_TW_TEST_WARP = '1'
} elseif ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_apply_round (GPU)' -Kind shared -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
$failed = @()
$unjudged = @()
$exe = Join-Path $testBuild 'apply_round_gpu.exe'
$run = {
  param($mode, $arm)
  "== $mode $arm" | Out-Host
  $output = @(& $exe $mode (Join-Path $testBuild "apply.$mode.$arm.cso") (Join-Path $testBuild 'fill.cso') (Join-Path $testBuild 'unpack.cso') (Join-Path $testBuild 'vs.cso'))
  $code = $LASTEXITCODE
  $output | ForEach-Object { "  $_" } | Out-Host
  if ($code -eq 2) { $script:failed += "$mode $arm setup failure" }
  $pattern = '^RESULT identity_off (\d+) of (\d+) edge_off (\d+) of (\d+) control_off (\d+) of (\d+) own_off (\d+) of (\d+)'
  $m = ($output | Select-String -Pattern $pattern).Matches
  if (-not $m) { return $null }
  $g = $m[0].Groups
  @{ identity = [long]$g[1].Value; edge = [long]$g[3].Value; control = [long]$g[5].Value; controlOf = [long]$g[6].Value; own = [long]$g[7].Value }
}
# CONTROL, then the arm's identity row ($row: B5-a' identity, B5-own own) and B5-edge; false when the mode is unjudged.
$judge = {
  param($mode, $arm, $bar, $row)
  $r = & $run $mode $arm
  if (-not $r) { return $false }
  if ($r.control -lt 0.01 * $r.controlOf) {
    $script:unjudged += "CONTROL $mode $arm ($($r.control) of $($r.controlOf))"
    return $false
  }
  if ($r[$row] -ne 0) { $script:failed += "$bar $mode $arm ($($r[$row]) off)" }
  if ($r.edge -ne 0) { $script:failed += "B5-edge $mode $arm ($($r.edge) off)" }
  return $true
}
try {
  foreach ($mode in $modes.Keys) {
    $judged = & $judge $mode 'built' "B5-a'" 'identity'
    & $judge $mode 'player' 'B5-own' 'own' | Out-Null
    if (-not $judged -or $Warp -or ($mode -in 'fast', 'share')) { continue }
    $m = & $run $mode 'mutant'
    if ($m -and ($m.identity -lt 1 -or $m.own -lt 1)) {
      $unjudged += "MUTANT $mode (the no-step-up form passes: identity $($m.identity), own $($m.own) off)"
    }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
if ($failed.Count -ne 0) {
  "FAIL: $($failed -join '; ')"
  exit 1
}
if ($unjudged.Count -ne 0) {
  "UNJUDGED: $($unjudged -join '; ')"
  exit 3
}
'apply_round: ALL PASS (B5-a'' per pixel / per sample / Fast MSAA / share, B5-own (player), B5-edge, CONTROL, MUTANT)'
exit 0
