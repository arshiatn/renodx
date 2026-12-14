# D5 on the GPU with the real apply (d_f16_audit_1212 rev 4, R-1623; tests.cpp): twattila/light_bounce_apply.hlsli under
# stub_apply_host.hlsli, compiled from this tree with the build's flags (fxc: __SHADER_TARGET_MAJOR / MINOR, NDEBUG,
# /Gec, /O3), per pixel, per sample (LIGHT_BOUNCE_MSAA), Fast MSAA (+ LIGHT_BOUNCE_PIXEL), "share" (per pixel, t52's
# share 0.7 on built f32 ties, tests.cpp: there a mad of `added`'s last product into D5's sum shows; at share 1 it is
# exact) and "tie" (per pixel, t52 unbound, on exact format ties: there a half-up rule shows). Arms:
#  built     with CONTROL_BOUNCE_APPLY_PRECISE (B5-c's test form, float_grid.hlsli)
#  player    without it: the form the add-ons ship
#  mutant    rev 2's form (the sum's step taken as it is, no step up to the f16 grid; a copy of float_grid.hlsli), with
#            the define
#  nobarrier the player without the fusion barrier (max() on `added`, a copy of light_bounce_apply.hlsli): the player
#            run's twin for BARRIER; alone only in "share" for MUTANT-FUSE (GPU, 12-14 14:3x below)
#  halfup / exportmut / plainmut  the new bars' mutants (12-14 09:5x below), each one edit of a copy, without the define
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
#    RNE_t(f32(d + s + u))], u s's f32 ULP (superseded: 09:5x B-M1 below narrows +-u to +-0.5 ULP): the right
#    rounding of its own sum, which without `precise` may be fxc's mad
#    (the exact product x share + d, within 0.5 ULP of s of d + s): 0 off. B5-a' is information only for it: without
#    `precise` D5 need not add the source draw's `added` bit for bit (expected to miss in "share"; B5-c's finding).
#  - MUTANT also misses B5-own on >= 1 value per pixel and per sample, else B5-own cannot see the step up (UNJUDGED).
# Provenance (amendment 12-14 09:5x, lane f16a6_1214; fable_ctl_invalid_1214 B-M3 as opus_check_fable_ctl_1214 upheld
#  it): a117dd1b7 (05:15:45) holds the 05:1x bars, the player arm and share's first form (random data);
#  apply_round_gpu.log (05:15:59) ran that form and is information for "share" (its player arm 0 off B5-a': blind to the
#  mad). Share's present input was rebuilt after it: apply_round_gpu2.log (05:19:12) ran from the uncommitted tree 17 s
#  before 25ede4832 (05:19:29). No bar text changed between them (that diff touches this header's mode text and
#  tests.cpp only). So the 05:1x line "before any data of its arm and mode" is not true for share's present input.
# Amendment 12-14 09:5x (lane f16a6_1214: fable_ctl_invalid_1214 B-M1 / B-M2 / B-S1 / B-N1 and A6, opus_check_fable_ctl_1214
#  code items 4-9; written before any GPU run of this tree; only tightens: no bar above is loosened; the first 5090 run
#  under it is the judged one, and WARP runs are information, as 12-12's provenance above says):
#  - B-M1: B5-own's width is +-0.5 ULP of s, [RNE_t(f32(d + s - u / 2)), RNE_t(f32(d + s + u / 2))] (was +-u: twice its
#    reason; a fused sum is RN(d + P) with |P - s| <= u / 2).
#  - With the fusion barrier in the shipped apply (light_bounce_apply.hlsli, max() on `added`): the player arm's bar is
#    B5-a' in every mode, as the built arm's; B5-own is information for both.
#  - B-M2 / B-S1, the ties: "share" and "tie" are UNJUDGED (each arm) unless every tie value reads back as built: all
#    2048 x 3 of them with s a midpoint of the format's grid and d the format's smallest subnormal ("share") or 0
#    ("tie"). "tie" (t52 unbound, b = M, d = 0: the product exact, fused = unfused) is a mode for B5-a' (built and
#    player arm), CONTROL and the bars below. Each prints the ties whose reference is the lower code and D5's misses on
#    them (information).
#  - BARRIER (opus_check_fable_ctl_1214 A-M5 (3)): the barrier is the identity on the plain path: the player arm's
#    source and raw arm (round_apply 0) equal its nobarrier twin's bit for bit (the source's 4 channels, the raw arm's
#    stored bytes): 0 off, every mode.
#  - A6 (fable_ctl_invalid_1214 A6.2 in the harness, as the game judges it): D5 drawn again with the export bound at RT1
#    (the host's dump-frame form) stores RNE_t(f32(d + e)), e its own export, with the export covering every judged
#    value: 0 off, every mode, built and player arm. A6-bind: that draw's stored values equal D5's without the export
#    bound, bit for bit: 0 off (the judged state stores the players' bytes).
#  - MUTANT also misses A6 on >= 1 value per pixel and per sample, else A6 cannot see the step up (UNJUDGED).
#  - The new bars' own mutants (GPU and WARP: none needs the blender's f16 step), each else UNJUDGED (the bar is blind):
#    MUTANT-HALFUP (FloatGridRound half up: floor(x + 0.5)) misses B5-a' on >= 1 "tie" value; MUTANT-EXPORT (the export
#    `added` x 1.0001) misses A6 on >= 1 pixel value; MUTANT-PLAIN (the player's twin with o0 = `added` x 1.0001) shows
#    BARRIER >= 1 pixel value off; MUTANT-TIES (that o0 alone, in "share" and "tie") reads fewer than 6144 tie values as
#    built. A6-bind has none: no shader edit can tell whether RT1 is bound.
#  - B-N1: tests.cpp's exit follows the arm's bars (B5-a', B5-edge, A6, A6-bind, BARRIER, the ties): a run whose exit
#    disagrees with its counts is a FAIL ("exit"); 2 a setup failure.
#  Provenance (12-14 10:2x, the same lane): the first run under this amendment, on WARP between 09:58 and 10:00 (its
#  folder since deleted), had every bar above but the mutants' bullet, and showed 0 off on each. That bullet came after it
#  (new UNJUDGED routes only) and first ran on WARP at 10:02 (f16a6_1214\f16a6_build_apply_round_warp.log: ALL PASS, none
#  of the four blind). No GPU run yet: the 5090 run (with the GPU-only MUTANT) is the next.
# Amendment 12-14 14:3x (lane f16rv_1214: rv_opus_a6_1214 S2 / S3; written before any run of it; only tightens):
#  - MUTANT-HALFUP counts the tie values only (tie_off), as its text above says; it counted every value (identity).
#  - MUTANT-FUSE (GPU only, like MUTANT: WARP need not fuse a mad): the nobarrier arm alone in "share" misses B5-a' on
#    >= 1 tie value (tie_off) with every tie value as built, else "share" is UNJUDGED: it must see the fused mad it is
#    for (the base apply's DXBC fused it: mad r1.xyz, r1.xyzx, r1.wwww, r0.xyzx; 3,210 off in gpu2.log).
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

# The mutant and the nobarrier twin: twattila's shader headers with one edit each (FloatGridAddSource's step up removed;
# the barrier's max() removed).
$copyOf = {
  param($name, $file, $from, $to, $what)
  $root = Join-Path $testBuild "$name\twattila"
  New-Item -ItemType Directory -Force -Path $root | Out-Null
  Get-ChildItem -LiteralPath (Join-Path $repairRoot 'src\games\twattila') -File | Where-Object { $_.Extension -in '.hlsli', '.h' } |
    Copy-Item -Destination $root -Force
  $path = Join-Path $root $file
  $text = [System.IO.File]::ReadAllText($path)
  $edited = $text.Replace($from, $to)
  if ($edited -eq $text) { throw "The $what edit did not apply ($file changed?)" }
  [System.IO.File]::WriteAllText($path, $edited)
  (Join-Path $root 'light_bounce_apply.hlsli').Replace('\', '/')
}
$mutantApply = & $copyOf 'mutant' 'float_grid.hlsli' '? ceil(sum_step * asfloat(0x7F000000u - asuint(ulp))) * ulp : added' '? sum_step : added' 'mutant'
$twinApply = & $copyOf 'nobarrier' 'light_bounce_apply.hlsli' 'max(BounceDiffuseAlbedo(texel) * bounce * LB.strength * ((share > 0.f) ? share : 1.f), 0.f);' `
                       'BounceDiffuseAlbedo(texel) * bounce * LB.strength * ((share > 0.f) ? share : 1.f);' 'nobarrier'
$halfUpApply = & $copyOf 'halfup' 'float_grid.hlsli' 'round(v * asfloat(0x7F000000u - asuint(ulp))) * ulp' 'floor(v * asfloat(0x7F000000u - asuint(ulp)) + 0.5f) * ulp' 'half-up'
$exportApply = & $copyOf 'exportmut' 'light_bounce_apply.hlsli' 'o1 = float4(added, 0.f);' 'o1 = float4(added * 1.0001f, 0.f);' 'export mutant'
$plainApply = & $copyOf 'plainmut' 'light_bounce_apply.hlsli' 'o0 = float4(added, 0.f);' 'o0 = float4(added * 1.0001f, 0.f);' 'plain mutant'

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
                     share = @(); tie = @() }
$apply = (Join-Path $repairRoot 'src\games\twattila\light_bounce_apply.hlsli').Replace('\', '/')
$armLines = @{ built = @('#define CONTROL_BOUNCE_APPLY_PRECISE'); player = @(); mutant = @('#define CONTROL_BOUNCE_APPLY_PRECISE'); nobarrier = @()
               halfup = @(); exportmut = @(); plainmut = @() }
$applyOf = @{ built = $apply; player = $apply; mutant = $mutantApply; nobarrier = $twinApply; halfup = $halfUpApply; exportmut = $exportApply
              plainmut = $plainApply }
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
$counts = 'identity', 'identityOf', 'edge', 'edgeOf', 'control', 'controlOf', 'own', 'ownOf', 'export', 'exportOf', 'bind', 'bindOf', 'plain',
          'plainOf', 'ties', 'tiesOf', 'lower', 'tieOff'
$pattern = '^RESULT identity_off (\d+) of (\d+) edge_off (\d+) of (\d+) control_off (\d+) of (\d+) own_off (\d+) of (\d+) export_off (\d+) of (\d+) ' +
           'bind_off (\d+) of (\d+) plain_off (\d+) of (\d+) ties (\d+) of (\d+) lower (\d+) tie_off (\d+)'
# One run: its counts, or $null on a setup failure / no RESULT line / an exit that disagrees with its counts (B-N1).
$run = {
  param($mode, $arm, $twin)
  "== $mode $arm$(if ($twin) { " (+ twin $twin)" })" | Out-Host
  $arguments = @($mode, (Join-Path $testBuild "apply.$mode.$arm.cso"), (Join-Path $testBuild 'fill.cso'), (Join-Path $testBuild 'unpack.cso'),
                 (Join-Path $testBuild 'vs.cso'))
  if ($twin) { $arguments += Join-Path $testBuild "apply.$mode.$twin.cso" }
  $output = @(& $exe @arguments)
  $code = $LASTEXITCODE
  $output | ForEach-Object { "  $_" } | Out-Host
  $m = ($output | Select-String -Pattern $pattern).Matches
  if ($code -eq 2 -or -not $m) {
    $script:failed += "$mode $arm setup failure (exit $code$(if (-not $m) { ', no RESULT line' }))"
    return $null
  }
  $r = @{}
  for ($i = 0; $i -lt $counts.Count; ++$i) { $r[$counts[$i]] = [long]$m[0].Groups[$i + 1].Value }
  $ties = $mode -in 'share', 'tie'
  $r.tiesBuilt = -not $ties -or ($r.tiesOf -eq 6144 -and $r.ties -eq 6144)
  $barsOff = $r.identity + $r.edge + $r.export + $r.bind + $r.plain
  if (($code -eq 0) -ne ($barsOff -eq 0 -and $r.tiesBuilt)) { $script:failed += "exit $mode $arm (exit $code against its counts: B-N1)" }
  $r
}
# The ties' control, CONTROL, then the arm's bars (B5-a', B5-edge, A6, A6-bind; BARRIER with the twin); false when the
# mode is unjudged for this arm.
$judge = {
  param($mode, $arm, $twin)
  $r = & $run $mode $arm $twin
  if (-not $r) { return $false }
  if (-not $r.tiesBuilt) {
    $script:unjudged += "TIES $mode $arm ($($r.ties) of $($r.tiesOf) tie values as built, 6144 asked)"
    return $false
  }
  if ($r.control -lt 0.01 * $r.controlOf) {
    $script:unjudged += "CONTROL $mode $arm ($($r.control) of $($r.controlOf))"
    return $false
  }
  foreach ($bar in @(@("B5-a'", 'identity'), @('B5-edge', 'edge'), @('A6', 'export'), @('A6-bind', 'bind')) + @(if ($twin) { , @('BARRIER', 'plain') })) {
    if ($r[$bar[1]] -ne 0) { $script:failed += "$($bar[0]) $mode $arm ($($r[$bar[1]]) off)" }
  }
  if ($twin -and $r.plainOf -eq 0) { $script:failed += "BARRIER $mode $arm (no twin values read)" }
  return $true
}
try {
  foreach ($mode in $modes.Keys) {
    $judged = & $judge $mode 'built' $null
    & $judge $mode 'player' 'nobarrier' | Out-Null
    if (-not $judged) { continue }
    # The new bars' mutants (GPU and WARP).
    if ($mode -eq 'tie') {
      $m = & $run $mode 'halfup' $null
      if ($m -and $m.tieOff -lt 1) { $unjudged += "MUTANT-HALFUP (half up passes B5-a' on the ties: $($m.tieOff) off)" }
    }
    if ($mode -eq 'share' -and -not $Warp) {
      $m = & $run $mode 'nobarrier' $null
      if ($m -and (-not $m.tiesBuilt -or $m.tieOff -lt 1)) {
        $unjudged += "MUTANT-FUSE (share without the barrier passes B5-a' on the ties: $($m.tieOff) off, $($m.ties) of $($m.tiesOf) built)"
      }
    }
    if ($mode -in 'share', 'tie') {
      $m = & $run $mode 'plainmut' $null
      if ($m -and $m.ties -ge 6144) { $unjudged += "MUTANT-TIES $mode (an s off the midpoints reads as built: $($m.ties) of $($m.tiesOf))" }
    }
    if ($mode -eq 'pixel') {
      $m = & $run $mode 'exportmut' $null
      if ($m -and $m.export -lt 1) { $unjudged += "MUTANT-EXPORT (another export passes A6: $($m.export) off)" }
      $m = & $run $mode 'player' 'plainmut'
      if ($m -and $m.plain -lt 1) { $unjudged += "MUTANT-PLAIN (a changed plain path passes BARRIER: $($m.plain) off)" }
    }
    if ($Warp -or ($mode -in 'fast', 'share', 'tie')) { continue }
    $m = & $run $mode 'mutant' $null
    if ($m -and ($m.identity -lt 1 -or $m.own -lt 1 -or $m.export -lt 1)) {
      $unjudged += "MUTANT $mode (the no-step-up form passes: identity $($m.identity), own $($m.own), A6 $($m.export) off)"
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
'apply_round: ALL PASS (B5-a'' (built and player) per pixel / per sample / Fast MSAA / share / tie, B5-edge, A6, A6-bind, BARRIER, the ties, CONTROL, MUTANT, MUTANT-FUSE' +
  $(if ($Warp) { ' (not on WARP)' } else { '' }) + ', MUTANT-HALFUP / -EXPORT / -PLAIN / -TIES)'
exit 0
