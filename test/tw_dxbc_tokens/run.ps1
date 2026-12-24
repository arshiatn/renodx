# twattila/dxbc.hpp's opcodes against Microsoft's enum, its constant buffer declaration against fxc's, and its bounds on malformed
# shaders (tests.cpp). No device, no game, no build needed. -Step build: the exe alone (the build queue); -Step run: the exe made
# before. -OutDir: where it goes (default testbin\tw_dxbc_tokens_<arch>\<worktree>, the maintainer's excluded folder). -Root: another
# tree's src (an older dxbc.hpp: it must fail). -Shaders: folders of shipped shaders (.cso) for part 10.
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [ValidateSet('all', 'build', 'run')][string]$Step = 'all',
      [string]$OutDir = '', [string]$Root = '', [string[]]$Shaders = @())
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Root -eq '') { $Root = $repoRoot }
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_dxbc_tokens_$Architecture") (Split-Path -Leaf $repoRoot) }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
Set-Location -LiteralPath $OutDir
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
  $triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $Root /I "$repoRoot\external\reshade" "$PSScriptRoot\tests.cpp" /Fe:dxbc_tokens.exe /link /OPT:REF /OPT:ICF d3dcompiler.lib
  if ($LASTEXITCODE -ne 0) { throw 'DXBC tokens test compile failed' }
}
if ($Step -ne 'build') {
  & (Join-Path $OutDir 'dxbc_tokens.exe') @Shaders
  if ($LASTEXITCODE -ne 0) { throw 'DXBC tokens test failed' }
}
