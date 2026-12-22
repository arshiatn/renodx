# The ReShade proxy lookup of src/utils/directx.hpp (tests.cpp): the runtime's own objects are never asked, a proxy from
# another d3d11.dll (decoy.cpp) is still unwrapped. On the graphics card, no game build needed. Run as x86 and amd64. -OutDir: where the
# exe goes (default build\tw_proxy_lookup_test_<arch>).
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'x86', [string]$OutDir = '')
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
$testBuild = if ($OutDir -ne '') { $OutDir } else { Join-Path $repoRoot "build\tw_proxy_lookup_test_$Architecture" }
New-Item -ItemType Directory -Force -Path (Join-Path $testBuild 'decoy') | Out-Null
Set-Location -LiteralPath $testBuild
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
$detoursArch = if ($Architecture -eq 'x86') { 'X86' } else { 'X64' }
$compile = @("--target=$triple", '/nologo', '/std:c++20', '/EHsc', '/O2', '/MT', '/DNOMINMAX', '/DWIN32=1', '/I', $repoRoot,
  '/I', "$repoRoot\external\reshade", '/I', "$repoRoot\external\Detours\include")
& 'C:\Program Files\LLVM\bin\clang-cl.exe' @compile /LD "$PSScriptRoot\decoy.cpp" '/Fe:decoy\d3d11.dll' /link /OPT:REF /OPT:ICF
if ($LASTEXITCODE -ne 0) { throw 'Proxy lookup decoy compile failed' }
& 'C:\Program Files\LLVM\bin\clang-cl.exe' @compile "$PSScriptRoot\tests.cpp" "/Fe:proxy_lookup_$Architecture.exe" /link /OPT:REF /OPT:ICF "$repoRoot\external\Detours\lib.$detoursArch\detours.lib" user32.lib advapi32.lib
if ($LASTEXITCODE -ne 0) { throw 'Proxy lookup test compile failed' }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
Invoke-OnCard (Join-Path $testBuild "proxy_lookup_$Architecture.exe")
if ($LASTEXITCODE -ne 0) { throw 'Proxy lookup test failed' }
