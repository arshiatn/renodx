# The smoke's cards for the sun's and the torches' rays (tests.cpp, its head says what it checks) on the graphics card. amd64.
# -Bin: the folder of dxcompiler.dll and dxil.dll. -Rtxdi: RTXDI-Library's root. -Out: the test program's folder.
# -Step build (inside build_lock) / run: one half; without it both. -NoLock: the caller holds the card's ticket.
param([string]$Bin = '', [string]$Rtxdi = '', [string]$Out = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
if ($Rtxdi -eq '') { $Rtxdi = Join-Path $repairRoot 'build\downloads\rtxdi\extracted\RTXDI-Library-b67f61cd' }
if ($Out -eq '') { $Out = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_smoke_rays') (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $Out
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++latest /EHsc /O2 /MT /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS (Join-Path $PSScriptRoot 'tests.cpp') /Fe:smoke_rays.exe /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'tw_smoke_rays: compile failed' }
}
if ($Step -eq 'build') { exit 0 }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
Invoke-OnCard -Exe (Join-Path $Out 'smoke_rays.exe') -Arguments @($repairRoot, $Bin, "$Rtxdi\Include") -Minutes 3 -VramGb 1 -RamGb 2 -NoLock:$NoLock
if ($LASTEXITCODE -ne 0) { throw "tw_smoke_rays failed ($Out)" }
