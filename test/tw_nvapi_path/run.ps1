# twattila/nvapi.hpp takes NVIDIA's DLL from the system's folder, never one of its name beside the exe (tests.cpp; the fake one
# is fake_nvapi.cpp, built beside the test's exe). No game, no device, no build needed. -Step build: the exe alone (the build
# queue); -Step run: the exe made before. -OutDir: where it goes (default testbin\tw_nvapi_path_<arch>\<worktree>, the maintainer's excluded
# folder). -Root: another tree's src (an older nvapi.hpp: it must fail).
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'amd64', [ValidateSet('all', 'build', 'run')][string]$Step = 'all',
      [string]$OutDir = '', [string]$Root = '')
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Root -eq '') { $Root = $repoRoot }
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_nvapi_path_$Architecture") (Split-Path -Leaf $repoRoot) }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
Set-Location -LiteralPath $OutDir
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
  $triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
  $library = if ($Architecture -eq 'x86') { 'nvapi.dll' } else { 'nvapi64.dll' }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /LD "$PSScriptRoot\fake_nvapi.cpp" "/Fe:$library"
  if ($LASTEXITCODE -ne 0) { throw 'NVAPI path test: the fake DLL''s compile failed' }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /I $Root "$PSScriptRoot\tests.cpp" /Fe:nvapi_path.exe /link /OPT:REF /OPT:ICF
  if ($LASTEXITCODE -ne 0) { throw 'NVAPI path test compile failed' }
}
if ($Step -ne 'build') {
  & (Join-Path $OutDir 'nvapi_path.exe')
  if ($LASTEXITCODE -ne 0) { throw 'NVAPI path test failed' }
}
