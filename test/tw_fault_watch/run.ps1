# twattila/device_loss.hpp's fault lines and frame watch (tests.cpp; no device). -Step build: the exe alone (the build queue); -Step
# run: the exe made before. -Root: another tree's src (a mutant's: it must fail).
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [string]$OutDir = '',
      [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [string]$Root = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Root -eq '') { $Root = $repairRoot }
$testRoot = Join-Path $repairRoot 'test\tw_fault_watch'
if ($OutDir -eq '') { $OutDir = Join-Path $repairRoot "build\tw_fault_watch_test_$Architecture" }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
Set-Location -LiteralPath $OutDir
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
  $triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $Root /I $testRoot /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" "$testRoot\tests.cpp" /Fe:fault_watch.exe /link /OPT:REF /OPT:ICF user32.lib d3d11.lib d3d12.lib dxgi.lib
  if ($LASTEXITCODE -ne 0) { throw 'Fault watch test compile failed' }
}
if ($Step -ne 'build') {
  & (Join-Path $OutDir 'fault_watch.exe')
  if ($LASTEXITCODE -ne 0) { throw 'Fault watch test failed' }
}
