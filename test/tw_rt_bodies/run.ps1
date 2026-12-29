# Which of last frame's bodies is which of this one's (rt_body_map.h): the helper's passes that write the table, on the graphics card,
# under the maintainer's shared GPU lock where there is one (seconds). -Bin: the folder of dxcompiler.dll and dxil.dll (the repository's
# bin). -Agility: the folder of the Agility SDK's D3D12Core.dll. -Out: the program's folder. -Hard: the most seconds on the card.
# -DebugLayer: with D3D12's debug layer, its messages at the end. -BuildOnly: the program only (in a build slot); -NoBuild: the test
# with the program as it is.
param([string]$Bin = '', [string]$Agility = '', [string]$Out = '', [int]$Hard = 120, [switch]$DebugLayer, [switch]$BuildOnly, [switch]$NoBuild)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_stop_program.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
if ($Agility -eq '') { $Agility = Join-Path $repairRoot 'build\downloads\agility\1.621.0\extracted\build\native\bin\x64' }
# Test programs only in the maintainer's excluded folder.
if ($Out -eq '') { $Out = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_rt_bodies' }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
Set-Location -LiteralPath $Out
if (-not $NoBuild) {
  New-Item -ItemType Directory -Force -Path (Join-Path $Out 'D3D12') | Out-Null
  Copy-Item -Path "$Agility\*.dll" -Destination (Join-Path $Out 'D3D12') -Force
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++latest /EHsc /O2 /MT /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS `
    "$PSScriptRoot\tests.cpp" '/Fe:rt_bodies.exe' /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'bodies test compile failed' }
}
if ($BuildOnly) { return }
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$locked = Test-Path -LiteralPath $lockModule
$record = $null
if ($locked) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note "tw_rt_bodies (GPU), seconds, limit $Hard s" -Kind shared -SettleS 0 -NeedVramGb 1 -NeedRamGb 1
}
try {
  $env:RENODX_TW_D3D12_DEBUG = $(if ($DebugLayer) { '1' } else { $null })
  $process = Start-Process -FilePath (Join-Path $Out 'rt_bodies.exe') -ArgumentList "`"$repairRoot`"", "`"$Bin`"" -NoNewWindow -PassThru `
    -RedirectStandardOutput (Join-Path $Out 'rt_bodies.txt') -RedirectStandardError (Join-Path $Out 'rt_bodies.err')
  $null = $process.Handle  # its exit code stays readable
  if (-not $process.WaitForExit($Hard * 1000)) {
    Stop-CardProgram $process
    throw "bodies test: over $Hard s, stopped"
  }
} finally {
  $env:RENODX_TW_D3D12_DEBUG = $null
  if ($record) { Exit-GpuLock -Record $record }
}
Get-Content -LiteralPath (Join-Path $Out 'rt_bodies.txt')
if ($process.ExitCode -ne 0) { throw 'bodies test failed' }
