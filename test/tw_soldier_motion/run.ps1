# The soldiers' records on the card (tests.cpp: the bar), 173,725 instances a frame: a few seconds, below 1 GB of video memory. Its exe with this
# tree's soldier_motion.hpp, and one for each of $Controls with that line changed, which must fail.
# The run holds a shared ticket of tools/tw's GPU lock; -NoLock: the caller holds one. -Step build: the exes alone (through the build queue), run: what is built.
param([ValidateSet('all', 'build', 'run')][string]$Step = 'all', [string]$OutDir = '', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($OutDir -eq '') { $OutDir = Join-Path $tools 'testbin\tw_soldier_motion' }
$Controls = @(
  @{ Name = 'not_copied'; From = 'native->CopySubresourceRegion(buffer.Get(), 0, 0, 0, 0, side.buffer.Get(), 0, &box);'; To = '' },
  @{ Name = 'cap'; From = 'if (end > MOST_RECORDS) return E_OUTOFMEMORY;'; To = 'if (end > FIRST_CAPACITY) return E_OUTOFMEMORY;' },
  @{ Name = 'no_blocks'; From = '(uint64_t{side.count} + BLOCK - 1) / BLOCK * BLOCK;'; To = 'uint64_t{side.count};' }
)
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  $header = [IO.File]::ReadAllText("$repoRoot\src\games\twattila\soldier_motion.hpp")
  foreach ($build in @(@{ Name = '' }) + $Controls) {
    $includes = @('/I', $repoRoot)
    if ($build.Name) {
      if (([regex]::Matches($header, [regex]::Escape($build.From))).Count -ne 1) { throw "soldier_motion.hpp has no single '$($build.From)'" }
      $changed = Join-Path $OutDir "$($build.Name)\src\games\twattila"
      New-Item -ItemType Directory -Force -Path $changed | Out-Null
      [IO.File]::WriteAllText((Join-Path $changed 'soldier_motion.hpp'), $header.Replace($build.From, $build.To))
      $includes = @('/I', (Join-Path $OutDir $build.Name)) + $includes
    }
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' '--target=x86_64-pc-windows-msvc' /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 @includes "$PSScriptRoot\tests.cpp" "/Fe:soldier_motion$($build.Name).exe" /link d3d11.lib dxgi.lib d3dcompiler.lib
    if ($LASTEXITCODE -ne 0) { throw "soldier motion test compile failed ($($build.Name))" }
  }
}
if ($Step -eq 'build') { return }
$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $tools 'lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_soldier_motion (GPU)' -Kind shared -SettleS 0 -NeedVramGb 1 -NeedRamGb 1
}
$failed = @()
try {
  & (Join-Path $OutDir 'soldier_motion.exe')
  if ($LASTEXITCODE -ne 0) { $failed += 'the test' }
  foreach ($control in $Controls) {
    & (Join-Path $OutDir "soldier_motion$($control.Name).exe") $control.Name
    if ($LASTEXITCODE -ne 0) { $failed += "control $($control.Name)" }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
if ($failed.Count -ne 0) { throw "soldier motion: $($failed -join ', ')" }
'SOLDIER MOTION: PASS'
