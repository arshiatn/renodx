# The soldiers' passes on the card (tests.cpp: the bars), 2,500 soldiers at 1920 x 1080: under a minute, below 1 GB of video memory; then each of
# $Controls, one line of soldier_pixels.cs changed, which must fail.
# The run holds a shared ticket of tools/tw's GPU lock; -NoLock: the caller holds one. -Step build: the exe alone (through the build queue), run: what is built.
param([ValidateSet('all', 'build', 'run')][string]$Step = 'all', [string]$OutDir = '', [switch]$NoLock, [switch]$NoControls)
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($OutDir -eq '') { $OutDir = Join-Path $tools 'testbin\tw_soldier_passes' }
$Controls = @('pose_now', 'next_record', 'place_of_depth', 'no_jitter', 'no_base', 'every_dispatch', 'front_only', 'no_check')
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$exe = Join-Path $OutDir 'soldier_passes.exe'
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' '--target=x86_64-pc-windows-msvc' /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $repoRoot /I "$repoRoot\external\reshade" /I "$repoRoot\external\Detours\include" "$PSScriptRoot\tests.cpp" "/Fe:$exe" /link d3d11.lib dxgi.lib d3dcompiler.lib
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
  & $exe $folder
  if ($LASTEXITCODE -ne 0) { $failed += 'the test' }
  if (-not $NoControls) {
    foreach ($control in $Controls) {
      & $exe $folder $control | Select-String -SimpleMatch 'FAIL', 'broken off'
      if ($LASTEXITCODE -ne 1) { $failed += "control $control" }
    }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
if ($failed.Count -ne 0) { throw "soldier passes: $($failed -join ', ')" }
'SOLDIER PASSES: PASS'
