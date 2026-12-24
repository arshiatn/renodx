# twattila/grass_fade.hpp's draw callback and its patched fade on the graphics card (tests.cpp). No game, no build needed.
# -Step build: the exe alone (the build queue); -Step run: the exe made before. -OutDir: where it goes (default
# testbin\tw_grass_fade_<arch>\<worktree>, the maintainer's excluded folder). -Root: another tree's src (an older grass_fade.hpp: it must
# fail).
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [ValidateSet('all', 'build', 'run')][string]$Step = 'all',
      [string]$OutDir = '', [string]$Root = '')
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Root -eq '') { $Root = $repoRoot }
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_grass_fade_$Architecture") (Split-Path -Leaf $repoRoot) }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
Set-Location -LiteralPath $OutDir
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
  $triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
  $detoursArch = if ($Architecture -eq 'x86') { 'X86' } else { 'X64' }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $Root /I $repoRoot /I "$repoRoot\external\reshade" /I "$repoRoot\external\frozen\include" /I "$repoRoot\external\gtl\include" /I "$repoRoot\external\Detours\include" "$PSScriptRoot\tests.cpp" /Fe:grass_fade.exe /link /OPT:REF /OPT:ICF "$repoRoot\external\Detours\lib.$detoursArch\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'Grass fade test compile failed' }
}
if ($Step -ne 'build') {
  . (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
  Invoke-OnCard (Join-Path $OutDir 'grass_fade.exe')
  if ($LASTEXITCODE -ne 0) { throw 'Grass fade test failed' }
}
