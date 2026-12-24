# The soldiers' passes on the card (tests.cpp: the bars), 2,500 soldiers at 1920 x 1080: under a minute, below 1 GB of video memory; then each of
# $Controls, one line of soldier_pixels.cs changed, which must fail a row that the unchanged shaders pass.
# The run holds a shared ticket of tools/tw's GPU lock; -NoLock: the caller holds one. -Step build: the exe alone (through the build queue), run: what is built.
param([ValidateSet('all', 'build', 'run')][string]$Step = 'all', [string]$OutDir = '', [switch]$NoLock, [switch]$NoControls)
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($OutDir -eq '') { $OutDir = Join-Path $tools 'testbin\tw_soldier_passes' }
$Controls = @('pose_now', 'next_record', 'place_of_depth', 'no_jitter', 'no_base', 'every_dispatch', 'front_only', 'not_turned', 'two_corners', 'no_further', 'depth_before', 'no_raster_rule', 'no_sums', 'no_check', 'no_box', 'one_channel')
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
$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $tools 'lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_soldier_passes (GPU)' -Kind shared -SettleS 0 -NeedVramGb 1 -NeedRamGb 1
}
$failed = @()
try {
  $folder = Join-Path $repoRoot 'src\games\twattila'
  # Some scenes with the vertex number, which only SoldierNumber=vertex draws with: their rows are told, the controls compare with them (1: a row failed).
  $plain = @(& $exe $folder | ForEach-Object { Write-Host $_; $_ })
  if ($LASTEXITCODE -notin 0, 1) { $failed += 'the test' }
  # A run's rows in their order: whether each held.
  $rowsOf = { param($lines) @($lines | Where-Object { $_ -cmatch '^  (ok|FAIL) ' } | ForEach-Object { $_ -cmatch '^  ok ' }) }
  $plainRows = & $rowsOf $plain
  # What the add-on draws with (SoldierNumber=first, the default): every row holds.
  & $exe $folder first | ForEach-Object { Write-Host $_ }
  if ($LASTEXITCODE -ne 0) { $failed += 'the arm first' }
  # What it draws with on the first RDNA cards (provoking_index.hpp): every row holds; told to the passes as the vertex number, one must not.
  & $exe $folder provoking | ForEach-Object { Write-Host $_ }
  if ($LASTEXITCODE -ne 0) { $failed += 'the arm provoking' }
  $lines = @(& $exe $folder provoking_as_vertex)
  "control provoking_as_vertex: $(@($lines | Where-Object { $_ -cmatch '^  FAIL ' }).Count) rows failed"
  if ($LASTEXITCODE -ne 1) { $failed += 'control provoking_as_vertex' }
  if (-not $NoControls) {
    foreach ($control in $Controls) {
      $lines = @(& $exe $folder $control)
      $rows = & $rowsOf $lines
      $broken = @(if ($rows.Count -eq $plainRows.Count) { 0..($rows.Count - 1) | Where-Object { $plainRows[$_] -and -not $rows[$_] } })
      $bars = @($lines | Where-Object { $_ -cmatch '^  (ok|FAIL) ' })
      $broken | ForEach-Object { "$control`: $($bars[$_].Trim())" }
      "control $control`: $($broken.Count) rows failed that the unchanged shaders pass"
      if ($LASTEXITCODE -ne 1 -or $broken.Count -eq 0) { $failed += "control $control" }
    }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
if ($failed.Count -ne 0) { throw "soldier passes: $($failed -join ', ')" }
'SOLDIER PASSES: PASS'
