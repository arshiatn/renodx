param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_fault_run.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_test_hooks'
$external = Join-Path $repairRoot 'external'
if (-not (Get-ChildItem -LiteralPath (Join-Path $external 'reshade') -Force -ErrorAction SilentlyContinue)) { $external = 'D:\Dev\renodx\external' }
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_test_hooks_$Architecture"
$testBuild = Join-Path $testBuild (Split-Path -Leaf $repairRoot)
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
& 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $repairRoot /I $testRoot /I "$external\reshade" /I "$external\reshade\include" /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$testRoot\tests.cpp" /Fe:test_hooks.exe /link /OPT:REF /OPT:ICF advapi32.lib user32.lib d3d11.lib d3d12.lib dxgi.lib
if ($LASTEXITCODE -ne 0) { throw 'Test hooks test compile failed' }
foreach ($mode in 'proxy', 'noproxy', 'failed', 'setfile', 'bothset', 'nohooks', 'nofile', 'bom', 'utf16', 'record', 'recordoff') {
  & (Join-Path $testBuild 'test_hooks.exe') $mode
  if ($LASTEXITCODE -ne 0) { throw "Test hooks test failed ($mode)" }
}
Invoke-Fault 'the control' { & (Join-Path $testBuild 'test_hooks.exe') control }
if ($LASTEXITCODE -eq 0) { throw 'Control passed: the test does not see the game runtime answering behind the proxy' }
'Control failed as it must.'
exit 0  # the last planted fault ended its program with an error, as it must
