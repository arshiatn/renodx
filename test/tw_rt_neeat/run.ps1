# NVIDIA's adaptive light sampling in the helper (tests.cpp, R-2536 step N1): NVIDIA's own passes in our order, the picks,
# the first surface; every planted fault must be caught. amd64.
# -Bin: the folder of dxcompiler.dll and dxil.dll. -Rtxdi: RTXDI-Library's root. -Rtxpt: RTXPT 303b408's root, -Donut: the
# Donut e50042f4 it pins (both the maintainer's local copies, never in this repository). -Out: the test program's folder.
# On the graphics card, under a shared ticket of tools/tw's GPU lock. -Step build (inside build_lock), then -Step run, so no
# build slot waits for the card; without it both. -Parts: some of the seven parts alone, e.g. 24. Parts 5 and 7 have a process and a
# log of their own, each with the whole test's limit: beside other jobs the five in one passed it.
param([string]$Bin = '', [string]$Rtxdi = '', [string]$Rtxpt = '', [string]$Donut = '', [string]$Out = '',
      [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [string]$Parts = '1234567')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_stop_program.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools'
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
if ($Rtxdi -eq '') { $Rtxdi = Join-Path $repairRoot 'build\downloads\rtxdi\extracted\RTXDI-Library-b67f61cd' }
if ($Rtxpt -eq '') { $Rtxpt = Join-Path $tools 'nvsdk\RTXPT' }
if ($Donut -eq '') { $Donut = Join-Path $tools 'nvsdk\newest_1221\Donut_rtxpt_pin' }
if ($Out -eq '') { $Out = Join-Path (Join-Path $tools 'tw\testbin\tw_rt_neeat') (Split-Path -Leaf $repairRoot) }
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  New-Item -ItemType Directory -Force -Path $Out | Out-Null
  Set-Location -LiteralPath $Out
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS "/I$Rtxpt\Rtxpt\Shaders" (Join-Path $PSScriptRoot 'tests.cpp') /Fe:rt_neeat.exe /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'NEE-AT test compile failed' }
}
if ($Step -eq 'build') { return }
Import-Module (Join-Path $tools 'tw\lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_rt_neeat (GPU)' -Kind shared -NeedVramGb 1 -NeedRamGb 1 -SettleS 0
try {
  foreach ($group in @(($Parts -replace '[57]', ''), ($Parts -replace '[^5]', ''), ($Parts -replace '[^7]', ''))) {
    if ($group -eq '') { continue }
    $arguments = @($repairRoot, $Bin, "$Rtxdi\Include", $Rtxpt, "$Donut\include", $Out, $group) | ForEach-Object { "`"$_`"" }
    $log = Join-Path $Out "last_run_$group.txt"
    $test = Start-Process -FilePath (Join-Path $Out 'rt_neeat.exe') -ArgumentList $arguments -NoNewWindow -PassThru -RedirectStandardOutput $log
    $null = $test.Handle
    $stopped = -not $test.WaitForExit(190000)  # the five together, measured alone: 102 s
    if ($stopped) { Stop-CardProgram $test }
    Get-Content -LiteralPath $log
    if ($stopped) { throw "NEE-AT test, parts $group, stopped after 3 minutes" }
    if ($test.ExitCode -eq 3) { throw "NEE-AT test, parts ${group}: rows without a verdict (UNJUDGED)" }
    if ($test.ExitCode -ne 0) { throw "NEE-AT test, parts $group, failed" }
  }
} finally {
  Exit-GpuLock -Record $record
}
