# Histories in 16-bit floats (tests.cpp; R-1623): the Light Bounce resolve and its trace's kept blocks, and the host games'
# rt_bounce_resolve, compiled from this tree with the build's flags (fxc: __SHADER_TARGET_MAJOR / MINOR, NDEBUG, /Gec, /O3).
# Arms: `built`; `reference` (stored_float.hlsli's NearestHalf gives its value back: into 32-bit targets); two planted
# faults: `cut` (NearestHalf cuts toward zero, as a plain store does) and `w_raw` (the resolve forgets it for Directional's w,
# the value at both its stores).
#
# Bars (12-12, lane f16i_1212, before any data; the kinds and outputs that are left of them):
#  built: |B| <= 0.25 step and |B| <= 5 SE on o0, o2 (g, w), o3 and rt_bounce_resolve's rgb.
#  cut: B <= -5 steps on o0, o2's g, o3 and rt_bounce_resolve's rgb. w_raw: o2's w fails `built`'s bar.
#  checkerboard_shuffled: the same on the mean of 8 noise inputs (7919 x k), SE = their spread / sqrt(8).
#  stores: every shader below calls the rounding as often as the table says, and one call left out is seen (in the text alone:
#  the card's rows run the bounce's kinds, not anti-aliasing, ambient occlusion, particles, R.U.S.E. and Tales of Arise).
# -OutDir: where the csos and the exe are built and run (tools\tw\testbin); else build\. -CMakeCache: another tree's, for a
# worktree without a build (its FXC_BIN). -RunOnly: what was built before (RENODX_TW_TEST_STEP=build). -NoLock: the caller
# holds the ticket.
param([string]$OutDir = '', [string]$CMakeCache = '', [switch]$RunOnly, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testBuild = if ($OutDir) { $OutDir } else { Join-Path $repairRoot 'build\tw_bounce_history_round_test' }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$exe = Join-Path $testBuild 'bounce_history_round.exe'

if (-not $RunOnly) {
  $cache = @('build\CMakeCache.txt', 'build32\CMakeCache.txt') | ForEach-Object { Join-Path $repairRoot $_ } |
           Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
  if ($CMakeCache) { $cache = $CMakeCache }
  if (-not $cache) { throw 'No CMakeCache.txt: pass -CMakeCache (another tree''s)' }
  $fxc = (Select-String -LiteralPath $cache -Pattern '^FXC_BIN:FILEPATH=(.*)$').Matches[0].Groups[1].Value
  $twattila = Join-Path $repairRoot 'src\games\twattila'

  # An arm's sources: twattila's shader headers with one file changed.
  $signature = 'float4 NearestHalf(float4 value) {'
  $edits = @{
    reference = @('stored_float.hlsli', $signature, "$signature`n  return value;")
    cut = @('stored_float.hlsli', $signature, "$signature`n  return f16tof32(f32tof16(value));")
    w_raw = @('light_bounce_resolve.hlsli', 'o2 = NearestHalf(float4(pinned.g, pinned.w));', 'o2 = float4(pinned.g, pinned.w);')
  }
  foreach ($arm in $edits.Keys) {
    $to = Join-Path $testBuild "$arm\twattila"
    New-Item -ItemType Directory -Force -Path $to | Out-Null
    Get-ChildItem -LiteralPath $twattila -File | Where-Object { $_.Extension -in '.hlsli', '.h' } | Copy-Item -Destination $to -Force
    $path = Join-Path $to $edits[$arm][0]
    $text = [System.IO.File]::ReadAllText($path)
    if (-not $text.Contains($edits[$arm][1])) { throw "The $arm edit did not apply ($($edits[$arm][0]) changed?)" }
    [System.IO.File]::WriteAllText($path, $text.Replace($edits[$arm][1], $edits[$arm][2]))
  }

  $compile = {
    param($source, $target, $output)
    $arguments = @($source, '/T', $target, '/D', "__SHADER_TARGET_MAJOR=$($target[3])", '/D', "__SHADER_TARGET_MINOR=$($target[5])",
                   '/DNDEBUG', '/Gec', '/nologo', '/O3', '/E', 'main', '/Fo', (Join-Path $testBuild $output))
    # fxc's warnings go to stderr, which Windows PowerShell would turn into errors here.
    $ErrorActionPreference = 'Continue'
    $said = & $fxc @arguments 2>&1 | ForEach-Object { "$_" }
    if ($LASTEXITCODE -ne 0) { throw "Compile failed: $source`n$($said -join "`n")" }
  }
  # kind: its host, Directional, its shader (trace_cb: the trace on the Checkerboard kind's kept frames).
  $kinds = [ordered]@{
    resolve = @('stub_light_bounce.hlsli', $false, 'light_bounce_resolve.hlsli')
    resolve_sh = @('stub_light_bounce.hlsli', $true, 'light_bounce_resolve.hlsli')
    checkerboard = @('stub_checkerboard.hlsli', $true, 'light_bounce_resolve.hlsli')
    trace_cb = @('stub_checkerboard.hlsli', $true, 'light_bounce_trace.hlsli')
  }
  foreach ($arm in 'built', 'reference', 'cut', 'w_raw') {
    $sources = if ($arm -eq 'built') { $twattila } else { Join-Path $testBuild "$arm\twattila" }
    foreach ($kind in $kinds.Keys) {
      $entry = Join-Path $testBuild "$kind.$arm.ps_5_0.hlsl"
      $lines = @(if ($kinds[$kind][1]) { '#define LIGHT_BOUNCE_DIRECTIONAL' })
      $lines += "#include `"$((Join-Path $PSScriptRoot $kinds[$kind][0]).Replace('\', '/'))`""
      $lines += "#include `"$((Join-Path $sources $kinds[$kind][2]).Replace('\', '/'))`""
      [System.IO.File]::WriteAllText($entry, ($lines -join "`n") + "`n")
      & $compile $entry 'ps_5_0' "$kind.$arm.cso"
    }
    & $compile (Join-Path $sources 'rt_bounce_resolve.hlsli') 'cs_5_0' "rt_resolve.$arm.cso"
  }
  & $compile (Join-Path $twattila 'light_bounce_vs.vs_5_0.hlsl') 'vs_5_0' 'vs.cso'

  $ErrorActionPreference = 'Continue'
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /W3 `
      (Join-Path $PSScriptRoot 'tests.cpp') "/Fo$testBuild\tests.obj" "/Fe:$exe" /link d3d11.lib dxgi.lib
  if ($LASTEXITCODE -ne 0) { throw 'bounce_history_round compile failed' }
  $ErrorActionPreference = 'Stop'
}

$offsets = @(1..8 | ForEach-Object { 7919 * $_ })
$list = @(foreach ($arm in 'built', 'cut') { foreach ($kind in 'resolve', 'resolve_sh', 'rt_resolve') { "$kind $arm 0" } }) + 'resolve_sh w_raw 0'
$list += @(foreach ($arm in 'built', 'cut', 'w_raw') { foreach ($offset in $offsets) { "checkerboard_shuffled $arm $offset" } })
[System.IO.File]::WriteAllLines((Join-Path $testBuild 'runs.txt'), $list)
$output = @(Invoke-OnCard $exe @('runs.txt') -Minutes 4 -VramGb 1 -RamGb 1 -NoLock:$NoLock)
$code = $LASTEXITCODE
$output
if ($env:RENODX_TW_TEST_STEP -eq 'build') { exit 0 }
if ($code -ne 0) { "FAIL: the program ended with $code"; exit 1 }

# "<kind> <arm>" -> output -> its B and SE, a run each.
$results = @{}
foreach ($line in $output) {
  if ($line -match '^RUN (\S+) (\S+) ') {
    $run = "$($Matches[1]) $($Matches[2])"
    if (-not $results[$run]) { $results[$run] = @{} }
  } elseif ($line -match '^RESULT (\S+) B (\S+) SE (\S+)') {
    $results[$run][$Matches[1]] += @(, @([double]$Matches[2], [double]$Matches[3]))
  }
}
$failed = @()
# The shaders whose store of an average, or of the light it is fed, rounds (stored_float.hlsli), and their calls.
$games = Join-Path $repairRoot 'src\games'
$stores = [ordered]@{
  'ruse\rt_bounce_light.cs_5_0.hlsl' = 1
  'talesofarise\0x7A1E0D13.cs_6_5.hlsl' = 1
  'twattila\aa_taa_resolve.cs_5_0.hlsl' = 1
  'twattila\ao_filter.hlsli' = 2
  'twattila\bitmask_sh.hlsli' = 1
  'twattila\bitmask_ssao.hlsli' = 1
  'twattila\light_bounce_fast.hlsli' = 3
  'twattila\light_bounce_levels.ps_5_0.hlsl' = 1
  'twattila\light_bounce_prepare.hlsli' = 2
  'twattila\light_bounce_resolve.hlsli' = 6
  'twattila\light_bounce_trace.hlsli' = 3
  'twattila\particle_history.hlsli' = 1
  'twattila\rt_bounce_prepare.hlsli' = 1
  'twattila\rt_bounce_resolve.hlsli' = 1
  'twattila\rt_light_copy.cs_5_0.hlsl' = 1
}
$call = [regex]'\bNearest(Half|R11G11B10)\('
foreach ($file in $stores.Keys) {
  $code = [System.IO.File]::ReadAllText((Join-Path $games $file)) -replace '//[^\n]*', ''
  $calls = $call.Matches($code).Count
  $forgotten = $call.Matches($call.Replace($code, '(', 1)).Count
  $right = $calls -eq $stores[$file] -and $forgotten -ne $stores[$file]
  $row = "$(if ($right) { 'PASS' } else { 'FAIL' }) stores $file`: $calls calls (bar $($stores[$file])), $forgotten with one left out"
  Write-Host $row
  if (-not $right) { $failed += $row }
}
$judge = {
  param($kind, $arm, $name)
  $values = @($results["$kind $arm"][$name])
  $expected = if ($kind -eq 'checkerboard_shuffled') { $offsets.Count } else { 1 }
  if ($values.Count -ne $expected) { throw "$kind $arm $name`: $($values.Count) results, not $expected" }
  $b = ($values | ForEach-Object { $_[0] } | Measure-Object -Average).Average
  $se = $values[0][1]
  if ($expected -gt 1) {
    $squares = ($values | ForEach-Object { ($_[0] - $b) * ($_[0] - $b) } | Measure-Object -Sum).Sum
    $se = [math]::Sqrt($squares / ($expected - 1) / $expected)
  }
  $holds = [math]::Abs($b) -le 0.25 -and [math]::Abs($b) -le 5 * $se
  $right = switch ($arm) { 'built' { $holds } 'cut' { $b -le -5 } 'w_raw' { -not $holds } }
  $row = "$(if ($right) { 'PASS' } else { 'FAIL' }) $kind $arm $name`: B $([math]::Round($b, 4)) SE $([math]::Round($se, 4))"
  Write-Host $row
  if (-not $right) { $script:failed += $row }
}
foreach ($kind in 'resolve', 'resolve_sh', 'checkerboard_shuffled', 'rt_resolve') {
  $names = switch ($kind) { 'resolve' { 'o0_rgb' } 'rt_resolve' { 'rt_bounce_resolve_rgb' } default { 'o0_rgb', 'o2_g', 'o3_zonal' } }
  foreach ($name in $names) {
    & $judge $kind 'built' $name
    & $judge $kind 'cut' $name
  }
  if ($names -contains 'o2_g') {
    & $judge $kind 'built' 'o2_w'
    & $judge $kind 'w_raw' 'o2_w'
  }
}
if ($failed.Count -ne 0) {
  "FAIL: $($failed.Count) rows"
  exit 1
}
'bounce_history_round: ALL PASS (both planted faults caught)'
exit 0
