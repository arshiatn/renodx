# The soldiers' passes on the card (tests.cpp: the bars), 2,500 soldiers at 1920 x 1080: under a minute, below 1 GB of video memory; then each of
# $Controls, one line of soldier_pixels.cs changed, which must fail a row that the unchanged shaders pass.
# Each run of the exe holds a shared ticket of tools/tw's GPU lock, at most -AtOnce at a time; -NoLock: the caller holds one. -Step build: the exe alone (through the build queue), run: what is built.
param([ValidateSet('all', 'build', 'run')][string]$Step = 'all', [string]$OutDir = '', [switch]$NoLock, [switch]$NoControls, [int]$AtOnce = 6)
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $tools 'testbin\tw_soldier_passes') (Split-Path -Leaf $repoRoot) }
$Controls = @('pose_now', 'next_record', 'place_of_depth', 'no_jitter', 'no_base', 'every_dispatch', 'front_only', 'not_turned', 'two_corners', 'no_further', 'depth_before', 'depth_weighted', 'no_raster_rule', 'no_sums', 'no_check', 'no_box', 'one_channel')
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$exe = Join-Path $OutDir 'soldier_passes.exe'
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' '--target=x86_64-pc-windows-msvc' /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $repoRoot /I "$repoRoot\external\reshade" /I "$repoRoot\external\Detours\include" /I "$repoRoot\external\meshoptimizer\src" "$PSScriptRoot\tests.cpp" "$repoRoot\external\meshoptimizer\src\indexgenerator.cpp" "/Fe:$exe" /link d3d11.lib dxgi.lib d3dcompiler.lib
  if ($LASTEXITCODE -ne 0) { throw 'soldier passes test compile failed' }
}
if ($Step -eq 'build') { return }
. (Join-Path $PSScriptRoot '..\tw_side_by_side.ps1')
$failed = @()
$folder = Join-Path $repoRoot 'src\games\twattila'
# '': some scenes with the vertex number, which only SoldierNumber=vertex draws with: their rows are told, the controls compare with them (1: a row failed).
# 'first': what the add-on draws with (SoldierNumber=first, the default): every row holds.
# 'provoking': what it draws with on the first RDNA cards (provoking_index.hpp): every row holds; told to the passes as the vertex number, one must not.
$names = @('', 'first', 'provoking', 'provoking_as_vertex') + @(if (-not $NoControls) { $Controls })
$runs = @($names | ForEach-Object { @{ Exe = $exe; Arguments = @($folder) + @(if ($_) { $_ }); Note = "tw_soldier_passes $_ (GPU)" } })
# A run's rows in their order: whether each held.
$rowsOf = { param($lines) @($lines | Where-Object { $_ -cmatch '^  (ok|FAIL) ' } | ForEach-Object { $_ -cmatch '^  ok ' }) }
$index = 0
Invoke-SideBySide -Runs $runs -AtOnce $AtOnce -VramGb 1 -RamGb 1 -Script $PSCommandPath -NoLock:$NoLock | ForEach-Object {
  $lines = $_.Lines
  $control = $names[$index++]
  if ($control -eq '') {
    $lines | Write-Host
    if ($_.Code -notin 0, 1) { $failed += 'the test' }
    $plainRows = & $rowsOf $lines
  } elseif ($control -in 'first', 'provoking') {
    $lines | Write-Host
    if ($_.Code -ne 0) { $failed += "the arm $control" }
  } elseif ($control -eq 'provoking_as_vertex') {
    "control $control`: $(@($lines | Where-Object { $_ -cmatch '^  FAIL ' }).Count) rows failed"
    if ($_.Code -ne 1) { $failed += "control $control" }
  } else {
    $rows = & $rowsOf $lines
    $broken = @(if ($rows.Count -eq $plainRows.Count) { 0..($rows.Count - 1) | Where-Object { $plainRows[$_] -and -not $rows[$_] } })
    $bars = @($lines | Where-Object { $_ -cmatch '^  (ok|FAIL) ' })
    $broken | ForEach-Object { "$control`: $($bars[$_].Trim())" }
    "control $control`: $($broken.Count) rows failed that the unchanged shaders pass"
    if ($_.Code -ne 1 -or $broken.Count -eq 0) { $failed += "control $control" }
  }
}
if ($failed.Count -ne 0) { throw "soldier passes: $($failed -join ', ')" }
'SOLDIER PASSES: PASS'
