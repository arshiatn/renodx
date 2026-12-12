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
#  Information (not run): the Checkerboard arm with a 0.37 texel / frame pan.
#  Exit 0 only with all of them; 3: UNJUDGED.
#  (B2-b is not run for rt_bounce_resolve: its first frame is a lerp with an empty history, rounded as built.)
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
param([string]$OutDir = '', [string]$CMakeCache = '', [string]$Lock = '', [switch]$Warp, [switch]$NoLock, [switch]$CompileOnly)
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
}
# The reference's sources: the pin without its f16 step (bitmask_sh.hlsli).
$edited = [ordered]@{
  mutant_a = @{ file = 'light_bounce_resolve.hlsli'; edits = $mutants['mutant_a'] }
  mutant_b = @{ file = 'light_bounce_resolve.hlsli'; edits = $mutants['mutant_b'] }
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
$stub = (Join-Path $testRoot 'stub_light_bounce.hlsli').Replace('\', '/')
$resolveOf = @{
  built = (Join-Path $repairRoot 'src\games\twattila\light_bounce_resolve.hlsli')
  control = (Join-Path $repairRoot 'src\games\twattila\light_bounce_resolve.hlsli')
  mutant_a = (Join-Path $testBuild 'mutant_a\twattila\light_bounce_resolve.hlsli')
  mutant_b = (Join-Path $testBuild 'mutant_b\twattila\light_bounce_resolve.hlsli')
  reference = (Join-Path $testBuild 'reference\twattila\light_bounce_resolve.hlsli')
}
foreach ($arm in 'built', 'control', 'mutant_a', 'mutant_b', 'reference') {
  $defines = if ($arm -in 'control', 'reference') { @('/D', 'CONTROL_BOUNCE_HISTORY_RAW') } else { @() }
  foreach ($kind in 'resolve', 'resolve_sh') {
    $entry = Join-Path $testBuild "$kind.$arm.ps_5_0.hlsl"
    $lines = @()
    if ($kind -eq 'resolve_sh') { $lines += '#define LIGHT_BOUNCE_DIRECTIONAL' }
    $lines += "#include `"$stub`""
    $lines += "#include `"$($resolveOf[$arm].Replace('\', '/'))`""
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
  param($kind, $arm)
  Write-Host "== $kind $arm"
  $output = @(& $exe $kind (Join-Path $testBuild "$kind.$arm.cso") (Join-Path $testBuild "$kind.reference.cso") $vs)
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
  foreach ($kind in 'resolve', 'resolve_sh', 'rt_resolve') {
    $arms = if ($kind -eq 'rt_resolve') { @('built', 'control') } else { @('built', 'control', 'mutant_a', 'mutant_b') }
    foreach ($arm in $arms) { $runs["$kind.$arm"] = & $run $kind $arm }
  }
  foreach ($kind in 'resolve', 'resolve_sh', 'rt_resolve') {
    $main = if ($kind -eq 'rt_resolve') { 'rt_bounce_resolve_rgb' } else { 'o0_rgb' }
    $control = $runs["$kind.control"].results
    if (-not $control[$main] -or $control[$main].b -gt -5) { $unjudged += "$kind CONTROL $main B $($control[$main].b) (> -5)"; continue }
    foreach ($output in $runs["$kind.built"].results.Keys) {
      $r = $runs["$kind.built"].results[$output]
      if (-not (& $fixHolds $r)) { $failed += "FIX $kind $output B $($r.b) SE $($r.se)" }
    }
    if ($kind -eq 'rt_resolve') { continue }
    if (& $fixHolds $runs["$kind.mutant_a"].results['o0_rgb']) { $failed += "M-a $kind passes the FIX bound (o0's store unseen)" }
    if ($runs["$kind.built"].frame1 -ne $runs["$kind.control"].frame1) { $failed += "B2-b $kind first frame differs" }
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
'bounce_history_round: ALL PASS (CONTROL, FIX, M-a, M-b, B2-b)'
