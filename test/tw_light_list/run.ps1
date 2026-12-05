# D-16's host build (tests.cpp; README.md): the local lights' CPU path transcribed, built with the add-on's compiler and
# Release flags (CMakePresets.json clang-x64 / clang-x86: /Ox /Ob2 /Ot /GF -flto, no /arch), CPU only.
#   run.ps1 [-Architecture x86|amd64]                  the self test (synthetic dumps of 3 scenes, W0, the harness's
#                                                      mutants, M14)
#   run.ps1 -W0 'night1=D:\dumps\d16\night1_a','night1=D:\dumps\d16\night1_b',...
#                                                      W0 over rt.lights pass dumps (one run folder each, its frame_*
#                                                      folders below it); the build's bitness must be the dumps'
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [string[]]$W0 = @())
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_light_list'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder.
$testBuild = Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_light_list_$Architecture"
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
& 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /DWIN32 /D_WINDOWS /DNDEBUG /DNOMINMAX /Ox /Ob2 /Ot /GF -flto -fuse-ld=lld /MT /I $repairRoot /I "$repairRoot\external\json\include" "$testRoot\tests.cpp" /Fe:light_list.exe
if ($LASTEXITCODE -ne 0) { throw 'tw_light_list compile failed' }
if ($W0.Count -eq 0) {
  & (Join-Path $testBuild 'light_list.exe') --self-test (Join-Path $testBuild 'self_test')
} else {
  & (Join-Path $testBuild 'light_list.exe') --w0 @W0
}
if ($LASTEXITCODE -ne 0) { throw "tw_light_list failed ($LASTEXITCODE)" }
