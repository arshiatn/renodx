# twattila/graphics_hooks.hpp's limits said in the log (a model's LODs, the values kept for the next image) and Grass Trace's thread
# counts (tests.cpp). No game, no device. Needs build\twattila.include (a renodx-twattila build: rt_core.hpp's embedded shaders;
# x86: build32), or -Include: its folder. -Step build: the exe alone (the build queue); -Step run: the exe made before. -OutDir:
# where it goes (default testbin\tw_graphics_hooks_caps_<arch>\<worktree>, the maintainer's excluded folder). -Root: another tree's src (an
# older graphics_hooks.hpp, before R-2339: it must fail; the thread counts are left out).
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [ValidateSet('all', 'build', 'run')][string]$Step = 'all',
      [string]$OutDir = '', [string]$Root = '', [string]$Include = '')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_precompiled.ps1')
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$older = @()
if ($Root -eq '') { $Root = $repoRoot } else { $older = @('/DTEST_OLDER_TREE=1') }
if ($Include -eq '') { $Include = Join-Path $repoRoot $(if ($Architecture -eq 'x86') { 'build32\twattila.include' } else { 'build\twattila.include' }) }
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_graphics_hooks_caps_$Architecture") (Split-Path -Leaf $repoRoot) }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
Set-Location -LiteralPath $OutDir
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
  $triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
  $detoursArch = if ($Architecture -eq 'x86') { 'X86' } else { 'X64' }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' $(if ($Root -eq $repoRoot) { Get-TreePart $Include $Architecture }) "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 $older -Wno-deprecated-declarations /I $Root /I $Include /I "$repoRoot\external\reshade" /I "$repoRoot\external\frozen\include" /I "$repoRoot\external\Detours\include" /I "$repoRoot\external\gtl\include" "$PSScriptRoot\tests.cpp" /Fe:graphics_hooks_caps.exe /link /OPT:REF /OPT:ICF "$repoRoot\external\Detours\lib.$detoursArch\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'Graphics hooks caps test compile failed' }
}
if ($Step -ne 'build') {
  & (Join-Path $OutDir 'graphics_hooks_caps.exe')
  if ($LASTEXITCODE -ne 0) { throw 'Graphics hooks caps test failed' }
}
