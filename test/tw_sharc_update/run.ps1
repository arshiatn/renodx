# NVIDIA's light cache in the helper (tests.cpp, R-2380): the shipped update and resolve against known answers, a second loop
# in RTX Remix's order, the keys, the start pixels, the shipped reader, frames kept, a moved camera, the base colours' cells, the sun's
# size and the firefly filter; every planted fault must be caught. amd64.
# -Bin: the folder of dxcompiler.dll and dxil.dll. -Rtxdi: RTXDI-Library's root, -Sharc: SHaRC 1.8.3's (build\downloads'
# extracted), -Rtxpt: RTXPT 303b408a's. -Triangles: part 3's, nine floats each ('-': made up). -Out: the test program's folder.
# On the graphics card, under a shared ticket of tools/tw's GPU lock. -Step build (inside build_lock), then -Step run, so no
# build slot waits for the card; without it both. -Parts: some of the parts alone, e.g. 34, S (hits' materials), W (water), V (the Debug View's pictures) or J (update and paths in one dispatch); 0 (the debug layer) in a run of its own.
param([string]$Bin = '', [string]$Rtxdi = '', [string]$Sharc = '', [string]$Rtxpt = '', [string]$Out = '', [string]$Triangles = '-',
      [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [string]$Parts = '123456789ShVJW', [int]$Seconds = 300)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_stop_program.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools'
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
if ($Rtxdi -eq '') { $Rtxdi = Join-Path $repairRoot 'build\downloads\rtxdi\extracted\RTXDI-Library-b67f61cd' }
if ($Sharc -eq '') { $Sharc = Join-Path $repairRoot 'build\downloads\sharc\extracted\NVIDIA-RTX-SHARC-4e21b585' }
if ($Rtxpt -eq '') { $Rtxpt = Join-Path $repairRoot 'build\downloads\rtxpt\extracted\RTXPT-303b408a' }
if ($Out -eq '') { $Out = Join-Path (Join-Path $tools 'tw\testbin\tw_sharc_update') (Split-Path -Leaf $repairRoot) }
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  New-Item -ItemType Directory -Force -Path $Out | Out-Null
  Set-Location -LiteralPath $Out
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS (Join-Path $PSScriptRoot 'tests.cpp') /Fe:sharc_update.exe /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'SHaRC update test compile failed' }
}
if ($Step -eq 'build') { return }
Import-Module (Join-Path $tools 'tw\lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_sharc_update (GPU)' -Kind shared -NeedVramGb 3 -NeedRamGb 1.5 -SettleS 0
try {
  $arguments = @($repairRoot, $Bin, "$Rtxdi\Include", "$Sharc\include", $Out, $Triangles, $Parts, "$Rtxpt\Rtxpt\Shaders") | ForEach-Object { "`"$_`"" }
  $log = Join-Path $Out 'last_run.txt'
  $test = Start-Process -FilePath (Join-Path $Out 'sharc_update.exe') -ArgumentList $arguments -NoNewWindow -PassThru -RedirectStandardOutput $log
  $null = $test.Handle
  $stopped = -not $test.WaitForExit($Seconds * 1000)
  if ($stopped) { Stop-CardProgram $test }
  Get-Content -LiteralPath $log
  if ($stopped) { throw "SHaRC update test stopped after $Seconds s" }
  if ($test.ExitCode -ne 0) { throw 'SHaRC update test failed' }
} finally {
  Exit-GpuLock -Record $record
}
