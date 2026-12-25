# talesofarise_dlss/constant_mirror.hpp's Texture LOD bias added to the game's MaterialTextureMipBias (tests.cpp, the graphics
# card for the buffer's desc only, under a shared ticket of the GPU lock; -NoLock: the caller holds it). Built over this tree's talesofarise_dlss folder (must pass) and over -Control's (default the commit's
# before the fix, a6fa85669, out of git: must fail). x64 (Tales of Arise and Expeditions: Rome are 64-bit).
param([string]$Control = '', [string]$OutDir = '', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
. (Join-Path $PSScriptRoot '..\tw_fault_run.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_view_mip_bias'
$external = Join-Path $repairRoot 'external'
if (-not (Get-ChildItem -LiteralPath (Join-Path $external 'reshade') -Force -ErrorAction SilentlyContinue)) { $external = 'D:\Dev\renodx\external' }
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = if ($OutDir) { $OutDir } else { Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_view_mip_bias') (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
if ($Control -eq '') {
  $before = Join-Path $testBuild 'before_fix'
  New-Item -ItemType Directory -Force -Path $before | Out-Null
  & git -C $repairRoot archive -o (Join-Path $testBuild 'before_fix.tar') 'a6fa85669^' src/games/talesofarise_dlss src/utils
  if ($LASTEXITCODE -ne 0) { throw 'No a6fa85669^ in this repository: pass -Control' }
  & "$env:SystemRoot\System32\tar.exe" -xf (Join-Path $testBuild 'before_fix.tar') -C $before
  if ($LASTEXITCODE -ne 0) { throw 'The control folder was not unpacked' }
  $Control = Join-Path $before 'src\games\talesofarise_dlss'
}
foreach ($build in @(@('view_mip_bias', (Join-Path $repairRoot 'src\games\talesofarise_dlss')), @('view_mip_bias_control', $Control))) {
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $build[1] /I "$external\reshade" /I "$external\reshade\include" "$testRoot\tests.cpp" "/Fe:$($build[0]).exe" /link /OPT:REF /OPT:ICF user32.lib d3d11.lib dxgi.lib
  if ($LASTEXITCODE -ne 0) { throw "View mip bias test compile failed ($($build[0]))" }
}
Invoke-OnCard (Join-Path $testBuild 'view_mip_bias.exe') -Minutes 1 -VramGb 1 -RamGb 1 -NoLock:$NoLock
if ($LASTEXITCODE -ne 0) { throw 'View mip bias test failed' }
if ($env:RENODX_TW_TEST_STEP -eq 'build') { return }
$text = @(Invoke-Fault 'Control' { Invoke-OnCard (Join-Path $testBuild 'view_mip_bias_control.exe') -Minutes 1 -VramGb 1 -RamGb 1 -NoLock:$NoLock })
$code = $LASTEXITCODE
$text
if ($code -ne 1 -or -not ($text -match '^FAIL A: bias ')) { throw "Control: exit $code. It must run and fail a row A, or the test does not see the bias replace the game value" }
'Control failed as it must.'
exit 0  # the last planted fault ended its program with an error, as it must
