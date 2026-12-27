# The Light Bounce's two passes over its short and its long history (tests.cpp: bars and planted faults) on the graphics card, the shaders compiled
# from this tree by Windows' d3dcompiler_47.dll. RENODX_TW_TEST_STEP=build: built and compiled, not run. -RunOnly: what was built before.
# -OutDir: where (tools\tw\testbin). -NoLock: the caller holds the ticket.
param([string]$OutDir = '', [switch]$RunOnly, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
# Test programs only in the maintainer's excluded folder, one a worktree.
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_bounce_short_history') (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$exe = Join-Path $OutDir 'bounce_short_history.exe'
if (-not $RunOnly) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $OutDir
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /W3 (Join-Path $PSScriptRoot 'tests.cpp') "/Fo$OutDir\tests.obj" "/Fe:$exe" /link d3d11.lib d3dcompiler.lib dxgi.lib
  if ($LASTEXITCODE -ne 0) { throw 'bounce_short_history: the build failed' }
  & $exe compile (Join-Path $repairRoot 'src\games\twattila').Replace('\', '/') $PSScriptRoot.Replace('\', '/')
  if ($LASTEXITCODE -ne 0) { throw 'bounce_short_history: a shader or a planted fault failed to compile' }
}
$output = @(Invoke-OnCard $exe @('run') -Minutes 6 -VramGb 1 -RamGb 1 -NoLock:$NoLock)
$code = $LASTEXITCODE
$output
exit $code
