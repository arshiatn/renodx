# twattila/device_loss.hpp, output_encoding.hpp and the line-sweep AO's device change on the graphics card (tests.cpp; a shared
# ticket of tools/tw's GPU lock, about 75 s). -Step build: the exe alone (the build queue); -Step run: the exe made before.
# -Root: another tree's src (a mutant's: it must fail). -Foreground: also the case of a game in front, with windows on the screen.
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [Alias('OutDir')][string]$BuildFolder = '',
      [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [string]$Root = '', [switch]$Foreground)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Root -eq '') { $Root = $repairRoot }
$testRoot = Join-Path $repairRoot 'test\tw_device_loss'
$testBuild = if ($BuildFolder -ne '') { $BuildFolder } else { Join-Path $repairRoot "build\tw_device_loss_test_$Architecture" }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$testBuild = (Resolve-Path -LiteralPath $testBuild).Path
Set-Location -LiteralPath $testBuild
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
  $triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $Root /I $testRoot /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" "$testRoot\tests.cpp" /Fe:device_loss.exe /link /OPT:REF /OPT:ICF user32.lib d3d11.lib d3d12.lib dxgi.lib
  if ($LASTEXITCODE -ne 0) { throw 'Device loss test compile failed' }
}
if ($Step -eq 'build') { return }
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_device_loss (GPU)' -Kind shared -SettleS 0 -NeedVramGb 1 -NeedRamGb 1
} else {
  "No $lockModule`: the run without the lock."
}
$env:RENODX_TW_TEST_FOREGROUND = if ($Foreground) { '1' } else { $null }
try {
  & (Join-Path $testBuild "device_loss.exe")
  if ($LASTEXITCODE -ne 0) { throw "Device loss test failed" }
} finally {
  $env:RENODX_TW_TEST_FOREGROUND = $null
  if ($record) { Exit-GpuLock -Record $record }
}

# The stall dump the test left, opened by a debugger (when one is installed): the faulting thread's and the waiting
# thread's stacks unwind to names. Export names only: no symbol server is asked.
$debugger = 'C:\Program Files (x86)\Windows Kits\10\Debuggers\x64\cdb.exe'
if (Test-Path -LiteralPath $debugger) {
  $env:_NT_SYMBOL_PATH = $testBuild
  $stacks = (& $debugger -z (Join-Path $testBuild 'renodx-stall-first.dmp') -c '~*kn 12; q' 2>&1 | Out-String)
  if ($Architecture -eq 'amd64' -and $stacks -notmatch 'KiUserExceptionDispatcher') { throw 'Stall dump: the faulting thread does not unwind to the exception dispatcher' }
  if ($stacks -notmatch 'SleepEx|NtDelayExecution|ZwDelayExecution') { throw 'Stall dump: no thread unwinds to its sleep' }
  'Stall dump: opened by cdb, stacks unwind.'
} else {
  'Stall dump: cdb not installed, not opened by a debugger.'
}
