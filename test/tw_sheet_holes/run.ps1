# Cloth with holes in the sun's rays (tests.cpp, R-3345): the helper's own trace on the graphics card, whole cloth against cloth with
# holes, Smooth Banner Shadows on and off; its planted faults are arms of the one run. amd64.
# -Bin: the folder of dxcompiler.dll and dxil.dll. -Out: the folder of the program, one a worktree by default.
# -CompileOnly (inside build_lock), then -NoCompile, so no build slot waits for the card. The run holds a shared ticket of tools/tw's
# GPU lock (-NoLock: the caller holds it).
param([string]$Bin = '', [string]$Out = '', [switch]$NoLock, [switch]$CompileOnly, [switch]$NoCompile)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($Bin -eq '') { $Bin = Join-Path $root 'bin' }
if ($Out -eq '') { $Out = Join-Path $tools "testbin\tw_sheet_holes\$(Split-Path -Leaf $root)" }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
if (-not $NoCompile) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $Out
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX (Join-Path $PSScriptRoot 'tests.cpp') /Fe:sheet_holes.exe /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'Cloth with holes: test compile failed' }
}
if ($CompileOnly) { return }
$lockModule = Join-Path $tools 'lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_sheet_holes (GPU)' -Kind shared -SettleS 0 -NeedVramGb 1 -NeedRamGb 1
} else {
  "No $lockModule`: the run without the lock."
}
try {
  & (Join-Path $Out 'sheet_holes.exe') $root $Bin (Join-Path $Out 'kernels') | Tee-Object -FilePath (Join-Path $Out 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'Cloth with holes: test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
