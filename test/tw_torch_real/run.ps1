# A torch as a real light (tests.cpp): the fits, the kinds, one torch against the closed form, a wall; every planted fault must
# be caught. amd64, on the graphics card under a shared ticket of tools/tw's GPU lock.
# -Bin: the folder of dxcompiler.dll and dxil.dll. -Rtxdi: RTXDI-Library's root. -Out: the test program's folder.
# -Step build (inside build_lock), then -Step run, so no build slot waits for the card; without it both.
param([string]$Bin = '', [string]$Rtxdi = '', [string]$Out = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_stop_program.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
if ($Rtxdi -eq '') { $Rtxdi = Join-Path $repairRoot 'build\downloads\rtxdi\extracted\RTXDI-Library-b67f61cd' }
if ($Out -eq '') { $Out = Join-Path (Join-Path $tools 'testbin\tw_torch_real') (Split-Path -Leaf $repairRoot) }
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  New-Item -ItemType Directory -Force -Path $Out | Out-Null
  Set-Location -LiteralPath $Out
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX (Join-Path $PSScriptRoot 'tests.cpp') /Fe:torch_real.exe /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'real light test compile failed' }
}
if ($Step -eq 'build') { return }
Import-Module (Join-Path $tools 'lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_torch_real (GPU)' -Kind shared -NeedVramGb 1 -NeedRamGb 1 -SettleS 0
try {
  $log = Join-Path $Out 'last_run.txt'
  $arguments = @($repairRoot, $Bin, "$Rtxdi\Include", $Out) | ForEach-Object { "`"$_`"" }
  $test = Start-Process -FilePath (Join-Path $Out 'torch_real.exe') -ArgumentList $arguments -NoNewWindow -PassThru -RedirectStandardOutput $log
  $null = $test.Handle
  $stopped = -not $test.WaitForExit(240000)
  if ($stopped) { Stop-CardProgram $test }
  Get-Content -LiteralPath $log
  if ($stopped) { throw 'real light test stopped after 4 minutes' }
  if ($test.ExitCode -ne 0) { throw 'real light test failed' }
} finally {
  Exit-GpuLock -Record $record
}
