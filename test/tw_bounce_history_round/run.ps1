# D2's history stores on the GPU (d_f16_audit_1212 rev 4, R-1623; tests.cpp): the real Light Bounce resolve
# (twattila/light_bounce_resolve.hlsli under stub_light_bounce.hlsli; Directional off and on) and Divinity 2's
# rt_bounce_resolve, compiled from this tree with the build's flags (fxc: __SHADER_TARGET_MAJOR / MINOR, NDEBUG, /Gec,
# /O3) as built, with CONTROL_BOUNCE_HISTORY_RAW (today's plain stores) and two mutants (copies of the sources). Each arm
# runs into f16 targets beside the reference build into an RGBA32F / R32F twin: the CONTROL build, for Directional with
# the pin's f16 emulation compiled out (amendment 12-12 14:3x below), so the twin holds a true f32 history.
# (Corrected 12-12 14:3x: this line said "the reference: no rounding step at all"; the 13:4x reference kept
# BitmaskShPinned's f32tof16 on g / zonal, so it rounded them as the arm did and could not see their drift.)
#
# Bars (written 12-12 13:4x by lane f16i_1212, before any data; never loosened):
#  CONTROL (today's stores): B <= -5 ULP on o0 (resolve, both; expected -10 at 0.95) and on rt_bounce_resolve's rgb
#     (expected -12 at 1/24), else that kind is UNJUDGED on the device; with Directional on also B <= -5 on o2's g and
#     o3's zonal, else M-b is UNJUDGED. o2's w: pinned from g and zonal every frame, so it is judged with the FIX only and
#     M-b on g / zonal (stated before data).
#  FIX (as built): |B| <= 0.25 ULP and |B| <= 5 SE for o0, o2 (g, w), o3 and rt_bounce_resolve's rgb.
#  M-a (the rounding on the lerp's inputs, o0's store raw): o0 FAILS the FIX bound. M-b (Directional on: o0 rounded,
#     o2 / o3's final writes raw): o2's g or o3 FAILS the FIX bound. Each, else the bar cannot see that store (FAIL).
#  B2-b: the first frame's (no history) f16 o0 / o1 bytes as built == the CONTROL build's, Directional off and on.
#  Information (not run): the Checkerboard arm with a 0.37 texel / frame pan. (Run since 12-12 15:0x: amendment 2.)
#  Exit 0 only with all of them; 3: UNJUDGED.
#  (B2-b is not run for rt_bounce_resolve: its first frame is a lerp with an empty history, rounded as built.)
# Provenance (amendment 12-12 15:0x, lane f16f_1212, after fqf16 SHOULD 1 / rvf16s5 S2): the 14:3x amendment's text was
#  last saved 14:43 and committed 14:47, after the WARP runs at 14:37-14:39, so "written before" cannot be checked from
#  git or file times. Those WARP rows are information; the 5090 rows (queue 7, f16f_gpu2 / f16f_gpu3) are the judged
#  ones. No bar was loosened.
#
# Amendment 2, 12-12 15:0x (lane f16f_1212, after fqf16 SHOULD 2; written before any run of these arms, first run after
# this text is saved; the bars above stay as written):
#  Kind checkerboard (Directional on, Checkerboard on, stub_checkerboard.hlsli: the camera pans 0.37 texel a frame): on
#     odd frames the real trace (light_bounce_trace.hlsli, all 256 texels in one Checkerboard block, so all take the
#     kept branch) stores the history into the chain's own trace targets (RGBA16F / R16F; the reference's RGBA32F /
#     R32F), and the resolve's Checkerboard path copies and re-pins it; on even frames the traced inputs as the other
#     kinds. Judged as resolve_sh: CONTROL B <= -5 on o0, o2's g and o3 (fqf16 P3 expects about -18.5 on o0), else that
#     kind is UNJUDGED; FIX |B| <= 0.25 ULP and <= 5 SE on o0, o2 (g, w), o3.
#  M-t (the trace's three Checkerboard stores raw, light_bounce_trace.hlsli): checkerboard's o0 FAILS the FIX bound.
#  M-c (w's store raw at both pins): o2's w FAILS the FIX bound in resolve_sh and in checkerboard.
#  Each, else that bar cannot see the store (FAIL).
#
# Amendment 3, 12-12 15:4x (lane f16f_1212, the form fqf16c_1212 section 2 ruled; written before its first run; the
# 13:4x, 14:3x and 15:0x texts stay as written):
#  1. f16f_gpu2 (15:20, the 5090): the checkerboard FIX 5 SE leg is INVALID (unpassable for any nearest store: a beat
#     between the smooth c_i ramp and the fixed 0.37 pan, reproduced on the CPU to four digits, fqf16c section 1). That
#     run keeps its exit 1 and is not re-read as PASS; its other rows stand as run.
#  2. Smooth input (kind checkerboard) stays judged on everything but that leg: CONTROL <= -5 on o0, o2's g and o3,
#     else UNJUDGED; FIX |B| <= 0.25 ULP on o0, o2 (g, w), o3; M-t (o0) and M-c (o2's w) FAIL the 0.25 leg. B, SE and
#     B / SE are printed as "LATTICE (information)".
#  3. The 5 SE leg moves to kind checkerboard_shuffled (c of texel x 97 mod 256) over 8 noise inputs never run before
#     [OURS: noise frame index + 7919 x k, k = 1..8 (fqf16c); unseen, so the result is not known when this is written].
#     Per output, from the eight B_k: the mean and SE_rep = sd(B_k) / sqrt(8) [OURS: independent replicates give a valid
#     SE; the per-texel SE is about 2x too small under a pan, fqf16c]. CONTROL mean <= -5 on o0, o2_g, o3, else
#     UNJUDGED; FIX |mean| <= 0.25 ULP and |mean| <= 5 SE_rep on o0, o2 (g, w), o3; M-t (o0) and M-c (o2's w) FAIL that
#     bound on their means. The count of 8 is part of the bar: no extra inputs after a result.
#  -ShuffledOffsets (comma list): other offsets, for checking the loop only; such a run prints "NOT JUDGED" for the
#     shuffled rows, they count for nothing, and it exits 4 when the rest passes (the judged run uses the default set).
#
# Amendment 12-12 14:3x (lane f16f_1212, after rvf16o2 M1 / rvf16s4 MUST 1-2; written before its 14:38 WARP re-run; the bars above
# stay as written, only the reference and M-b's edit change):
#  Reference: resolve_sh's is the CONTROL build from a copy of twattila's headers with bitmask_sh.hlsli's two
#     f16tof32(f32tof16()) lines replaced by the value (the pin without its f16 step); resolve's the same build (no pin
#     there); rt_bounce_resolve's the CONTROL build as before. The 12-12 13:52 runs' o2_g / o3 results used the old
#     reference (blind on g / zonal: CONTROL +0.09 / +0.12) and judge nothing.
#  The fix (rvf16o2 M1 (a)): the resolve rounds the pin's inputs g / zonal (the pin's f32tof16 is then exact) and w at
#     its store. M-b is now that rounding of the pin's inputs removed (today's g / zonal, w's store kept): o2's g or o3
#     FAILS the FIX bound, else FAIL. CONTROL on o2_g / o3 expected about -10 ULP (rvf16o2 P3 -9.96).
#
# -OutDir: where the csos and the exe are built and run (tools\tw\testbin's subfolder); else
# build\tw_bounce_history_round_test. -CMakeCache: another tree's (its FXC_BIN). amd64 only. -CompileOnly: build, run
# nothing (the dry run). -Warp (or RENODX_TW_TEST_WARP=1): on WARP, no lock. Else a shared ticket of tools\tw's GPU lock
# (-Lock: another lock file); -NoLock: the caller holds it.
param([string]$OutDir = '', [string]$CMakeCache = '', [string]$Lock = '', [switch]$Warp, [switch]$NoLock, [switch]$CompileOnly,
      [string]$ShuffledOffsets = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_bounce_history_round'
$testBuild = if ($OutDir) { $OutDir } else { Join-Path $repairRoot 'build\tw_bounce_history_round_test' }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null

$cache = @('build\CMakeCache.txt', 'build32\CMakeCache.txt') | ForEach-Object { Join-Path $repairRoot $_ } |
         Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
if ($CMakeCache) { $cache = $CMakeCache }
if (-not $cache) { throw 'No CMakeCache.txt: pass -CMakeCache (another tree''s)' }
$fxc = (Select-String -LiteralPath $cache -Pattern '^FXC_BIN:FILEPATH=(.*)$').Matches[0].Groups[1].Value

# The mutants' sources: twattila's shader headers with light_bounce_resolve.hlsli edited.
$mutants = [ordered]@{
  mutant_a = @(,@('o0.rgb = BounceHistoryStored(lerp(traced.rgb, held, kept));',
                 'o0.rgb = lerp(BounceHistoryStored(traced.rgb), BounceHistoryStored(held), kept);'))
  mutant_b = @(,@('BitmaskShPinned(BounceHistoryStored(o2.xyz), BounceHistoryStored(o3),', 'BitmaskShPinned(o2.xyz, o3,'))
  mutant_c = @(,@('o2 = float4(pinned.g, BounceHistoryStored(pinned.w));', 'o2 = float4(pinned.g, pinned.w);'))
  mutant_t = @(@('o0 = float4(BounceHistoryStored(history.rgb), -distance);', 'o0 = float4(history.rgb, -distance);'),
               @('o1 = BounceHistoryStored(history_sh);', 'o1 = history_sh;'),
               @('o2 = BounceHistoryStored(history_zonal);', 'o2 = history_zonal;'))
}
# The reference's sources: the pin without its f16 step (bitmask_sh.hlsli).
$edited = [ordered]@{
  mutant_a = @{ file = 'light_bounce_resolve.hlsli'; edits = $mutants['mutant_a'] }
  mutant_b = @{ file = 'light_bounce_resolve.hlsli'; edits = $mutants['mutant_b'] }
  mutant_c = @{ file = 'light_bounce_resolve.hlsli'; edits = $mutants['mutant_c'] }
  mutant_t = @{ file = 'light_bounce_trace.hlsli'; edits = $mutants['mutant_t'] }
  reference = @{ file = 'bitmask_sh.hlsli'; edits = @(@('light.g = f16tof32(f32tof16(g));', 'light.g = g;'),
                                                      @('light.zonal = f16tof32(f32tof16(zonal));', 'light.zonal = zonal;')) }
}
foreach ($copy in $edited.Keys) {
  $to = Join-Path $testBuild "$copy\twattila"
  New-Item -ItemType Directory -Force -Path $to | Out-Null
  Get-ChildItem -LiteralPath (Join-Path $repairRoot 'src\games\twattila') -File |
    Where-Object { $_.Extension -in '.hlsli', '.h' } | Copy-Item -Destination $to -Force
  $path = Join-Path $to $edited[$copy].file
  $text = [System.IO.File]::ReadAllText($path)
  foreach ($edit in $edited[$copy].edits) {
    if (-not $text.Contains($edit[0])) { throw "The $copy edit did not apply ($($edited[$copy].file) changed?)" }
    $text = $text.Replace($edit[0], $edit[1])
  }
  [System.IO.File]::WriteAllText($path, $text)
}

$compile = {
  param($source, $target, $defines, $output)
  $arguments = @($source, '/T', $target, '/D', "__SHADER_TARGET_MAJOR=$($target[3])", '/D', "__SHADER_TARGET_MINOR=$($target[5])",
                 '/DNDEBUG') + $defines + @('/Gec', '/nologo', '/O3', '/E', 'main', '/Fo', $output)
  $ErrorActionPreference = 'Continue'
  & $fxc @arguments 2>$null | Out-Null
  $ErrorActionPreference = 'Stop'
  if ($LASTEXITCODE -ne 0) { throw "Compile failed: $source ($($defines -join ' '))" }
}
$stubs = @{
  still = (Join-Path $testRoot 'stub_light_bounce.hlsli').Replace('\', '/')
  pan = (Join-Path $testRoot 'stub_checkerboard.hlsli').Replace('\', '/')
}
$arms = @('built', 'control', 'mutant_a', 'mutant_b', 'mutant_c', 'mutant_t', 'reference')
foreach ($arm in $arms) {
  $sources = if ($arm -in 'built', 'control') { Join-Path $repairRoot 'src\games\twattila' } else { Join-Path $testBuild "$arm\twattila" }
  $defines = if ($arm -in 'control', 'reference') { @('/D', 'CONTROL_BOUNCE_HISTORY_RAW') } else { @() }
  # kind: its stub, Directional, its shader (trace_cb: the trace on the Checkerboard kind's kept frames).
  $kinds = [ordered]@{
    resolve = @('still', $false, 'light_bounce_resolve.hlsli')
    resolve_sh = @('still', $true, 'light_bounce_resolve.hlsli')
    checkerboard = @('pan', $true, 'light_bounce_resolve.hlsli')
    trace_cb = @('pan', $true, 'light_bounce_trace.hlsli')
  }
  foreach ($kind in $kinds.Keys) {
    $entry = Join-Path $testBuild "$kind.$arm.ps_5_0.hlsl"
    $lines = @()
    if ($kinds[$kind][1]) { $lines += '#define LIGHT_BOUNCE_DIRECTIONAL' }
    $lines += "#include `"$($stubs[$kinds[$kind][0]])`""
    $lines += "#include `"$((Join-Path $sources $kinds[$kind][2]).Replace('\', '/'))`""
    [System.IO.File]::WriteAllText($entry, ($lines -join "`n") + "`n")
    & $compile $entry 'ps_5_0' $defines (Join-Path $testBuild "$kind.$arm.cso")
  }
}
$rtResolve = Join-Path $repairRoot 'src\games\divinity2originalsindefinitive\rt_bounce_resolve.cs_5_0.hlsl'
& $compile $rtResolve 'cs_5_0' @() (Join-Path $testBuild 'rt_resolve.built.cso')
& $compile $rtResolve 'cs_5_0' @('/D', 'CONTROL_BOUNCE_HISTORY_RAW') (Join-Path $testBuild 'rt_resolve.control.cso')
Copy-Item -LiteralPath (Join-Path $testBuild 'rt_resolve.control.cso') -Destination (Join-Path $testBuild 'rt_resolve.reference.cso') -Force
& $compile (Join-Path $repairRoot 'src\games\twattila\light_bounce_vs.vs_5_0.hlsl') 'vs_5_0' @() (Join-Path $testBuild 'vs.cso')

$ErrorActionPreference = 'Continue'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /W3 `
    "$testRoot\tests.cpp" /Fe:bounce_history_round_gpu.exe /link d3d11.lib dxgi.lib
if ($LASTEXITCODE -ne 0) { throw 'bounce_history_round GPU test compile failed' }
if ($CompileOnly) {
  "Built $testBuild\bounce_history_round_gpu.exe and its csos (-CompileOnly: not run)."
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
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_bounce_history_round (GPU)' -Kind shared -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
$failed = @()
$unjudged = @()
$exe = Join-Path $testBuild 'bounce_history_round_gpu.exe'
$vs = Join-Path $testBuild 'vs.cso'
$run = {
  param($kind, $arm, $offset = 0)
  Write-Host "== $kind $arm$(if ($offset) { " (noise offset $offset)" })"
  $shaders = $kind -replace '_shuffled$', ''
  $traces = if ($kind -like 'checkerboard*') { @((Join-Path $testBuild "trace_cb.$arm.cso"), (Join-Path $testBuild 'trace_cb.reference.cso'), "$offset") } else { @() }
  $output = @(& $exe $kind (Join-Path $testBuild "$shaders.$arm.cso") (Join-Path $testBuild "$shaders.reference.cso") $vs @traces)
  $code = $LASTEXITCODE
  $output | ForEach-Object { Write-Host "  $_" }
  if ($code -ne 0) { $script:failed += "$kind $arm setup failure (exit $code)" }
  $results = @{}
  $output | Select-String -Pattern '^RESULT (\S+) B (\S+) SE (\S+)' | ForEach-Object {
    $results[$_.Matches[0].Groups[1].Value] = @{ b = [double]$_.Matches[0].Groups[2].Value; se = [double]$_.Matches[0].Groups[3].Value }
  }
  @{ results = $results; frame1 = ($output | Select-String -Pattern '^FRAME1 (\S+)').Matches | ForEach-Object { $_.Groups[1].Value } }
}
$fixHolds = { param($r) [math]::Abs($r.b) -le 0.25 -and [math]::Abs($r.b) -le 5 * $r.se }
try {
  $runs = @{}
  $armsOf = @{
    resolve = @('built', 'control', 'mutant_a', 'mutant_b')
    resolve_sh = @('built', 'control', 'mutant_a', 'mutant_b', 'mutant_c')
    checkerboard = @('built', 'control', 'mutant_c', 'mutant_t')
    rt_resolve = @('built', 'control')
  }
  foreach ($kind in 'resolve', 'resolve_sh', 'checkerboard', 'rt_resolve') {
    foreach ($arm in $armsOf[$kind]) { $runs["$kind.$arm"] = & $run $kind $arm }
  }
  foreach ($kind in 'resolve', 'resolve_sh', 'checkerboard', 'rt_resolve') {
    $main = if ($kind -eq 'rt_resolve') { 'rt_bounce_resolve_rgb' } else { 'o0_rgb' }
    $control = $runs["$kind.control"].results
    if (-not $control[$main] -or $control[$main].b -gt -5) { $unjudged += "$kind CONTROL $main B $($control[$main].b) (> -5)"; continue }
    if ($kind -eq 'checkerboard') {
      # Amendment 3 item 2: the 0.25 ULP leg alone; B / SE as information (the lattice beat, fqf16c).
      foreach ($output in $runs['checkerboard.built'].results.Keys) {
        $r = $runs['checkerboard.built'].results[$output]
        "LATTICE (information): checkerboard $output B $($r.b) SE $($r.se) B / SE $([math]::Round($r.b / $r.se, 1))"
        if ([math]::Abs($r.b) -gt 0.25) { $failed += "FIX checkerboard $output B $($r.b) (> 0.25 ULP)" }
      }
      $cb = $runs['checkerboard.control'].results
      if ($cb['o2_g'].b -gt -5 -or $cb['o3_zonal'].b -gt -5) { $unjudged += "checkerboard CONTROL o2_g B $($cb['o2_g'].b), o3 B $($cb['o3_zonal'].b) (> -5)" }
      if ([math]::Abs($runs['checkerboard.mutant_t'].results['o0_rgb'].b) -le 0.25) { $failed += 'M-t passes the 0.25 leg (the trace''s Checkerboard store unseen)' }
      if ([math]::Abs($runs['checkerboard.mutant_c'].results['o2_w'].b) -le 0.25) { $failed += 'M-c checkerboard passes the 0.25 leg (w''s store unseen)' }
      continue
    }
    foreach ($output in $runs["$kind.built"].results.Keys) {
      $r = $runs["$kind.built"].results[$output]
      if (-not (& $fixHolds $r)) { $failed += "FIX $kind $output B $($r.b) SE $($r.se)" }
    }
    if ($kind -eq 'rt_resolve') { continue }
    if ($kind -eq 'resolve_sh' -and (& $fixHolds $runs['resolve_sh.mutant_c'].results['o2_w'])) { $failed += 'M-c resolve_sh passes the FIX bound (w''s store unseen)' }
    if (& $fixHolds $runs["$kind.mutant_a"].results['o0_rgb']) { $failed += "M-a $kind passes the FIX bound (o0's store unseen)" }
    if ($runs["$kind.built"].frame1 -ne $runs["$kind.control"].frame1) { $failed += "B2-b $kind first frame differs" }
  }
  # Amendment 3 item 3: the shuffled input over the replicate inputs (judged only with the default 8).
  $judgedOffsets = @(1..8 | ForEach-Object { 7919 * $_ })
  $offsets = if ($ShuffledOffsets) { @($ShuffledOffsets.Split(',') | ForEach-Object { [int]$_.Trim() }) } else { $judgedOffsets }
  $judged = (-not $ShuffledOffsets) -and ($offsets.Count -eq 8)
  $label = if ($judged) { 'SHUFFLED (judged, 8 unseen inputs)' } else { "SHUFFLED NOT JUDGED (check of the loop, offsets $($offsets -join ', '))" }
  $means = @{}
  foreach ($arm in 'built', 'control', 'mutant_c', 'mutant_t') {
    $replicates = @(foreach ($offset in $offsets) { (& $run 'checkerboard_shuffled' $arm $offset).results })
    $means[$arm] = @{}
    foreach ($output in 'o0_rgb', 'o2_g', 'o2_w', 'o3_zonal') {
      $values = @($replicates | ForEach-Object { $_[$output].b })
      $mean = ($values | Measure-Object -Average).Average
      $squares = ($values | ForEach-Object { ($_ - $mean) * ($_ - $mean) } | Measure-Object -Sum).Sum
      $seRep = [math]::Sqrt($squares / [math]::Max($values.Count - 1, 1)) / [math]::Sqrt($values.Count)
      $means[$arm][$output] = @{ b = $mean; se = $seRep }
      "$label`: $arm $output mean $([math]::Round($mean, 4)) SE_rep $([math]::Round($seRep, 4)) n $($values.Count)"
    }
  }
  $shuffledFailed = @()
  $shuffledUnjudged = @()
  $sc = $means['control']
  if ($sc['o0_rgb'].b -gt -5 -or $sc['o2_g'].b -gt -5 -or $sc['o3_zonal'].b -gt -5) {
    $shuffledUnjudged += "shuffled CONTROL means o0 $($sc['o0_rgb'].b), o2_g $($sc['o2_g'].b), o3 $($sc['o3_zonal'].b) (> -5)"
  }
  foreach ($output in 'o0_rgb', 'o2_g', 'o2_w', 'o3_zonal') {
    if (-not (& $fixHolds $means['built'][$output])) { $shuffledFailed += "FIX shuffled $output mean $($means['built'][$output].b) SE_rep $($means['built'][$output].se)" }
  }
  if (& $fixHolds $means['mutant_t']['o0_rgb']) { $shuffledFailed += 'M-t shuffled passes the FIX bound on its mean' }
  if (& $fixHolds $means['mutant_c']['o2_w']) { $shuffledFailed += 'M-c shuffled passes the FIX bound on its mean' }
  if ($judged) {
    $failed += $shuffledFailed
    $unjudged += $shuffledUnjudged
  } else {
    "$label`: would be FAIL [$($shuffledFailed -join '; ')] UNJUDGED [$($shuffledUnjudged -join '; ')] (counts for nothing)"
  }
  $sh = $runs['resolve_sh.control'].results
  if ($sh['o2_g'].b -gt -5 -or $sh['o3_zonal'].b -gt -5) {
    $unjudged += "M-b (CONTROL o2_g B $($sh['o2_g'].b), o3 B $($sh['o3_zonal'].b))"
  } elseif ((& $fixHolds $runs['resolve_sh.mutant_b'].results['o2_g']) -and (& $fixHolds $runs['resolve_sh.mutant_b'].results['o3_zonal'])) {
    $failed += 'M-b passes the FIX bound (o2 / o3 stores unseen)'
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
if (-not $judged) {
  'bounce_history_round: the other rows PASS; the shuffled rows NOT JUDGED (-ShuffledOffsets): not a judged run'
  exit 4
}
'bounce_history_round: ALL PASS (CONTROL, FIX, M-a, M-b, M-c, M-t, B2-b; Checkerboard + pan, smooth 0.25 leg, shuffled 8 inputs)'
exit 0
