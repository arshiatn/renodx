# The pictures AMD's and Intel's frame generation make in the real helper (tests.cpp), and one warning of Streamline in its log.
# -Helper: a folder with a whole helper build (its DLLs beside it). On the card, on a desktop of its own (no window on the screen);
# -Screen: on the player's own (DLSS's generation wants the foreground), only on the maintainer's word. -Fault none | straight: part h alone
# with the HUD's picture left out, or taken as not multiplied; passed when h fails.
param([Parameter(Mandatory)][string]$Helper, [Parameter(Mandatory)][string]$Out, [string]$Parts = 'fxdhab', [ValidateSet('', 'none', 'straight')][string]$Fault = '',
  [switch]$Screen, [switch]$NoBuild, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
New-Item -ItemType Directory -Force $Out | Out-Null
$Out = (Resolve-Path -LiteralPath $Out).Path
# RENODX_TW_TEST_STEP=build: built, not run (no build slot is held while the run waits for its ticket); -NoBuild: run what is built.
if (-not $NoBuild) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  foreach ($shader in @('Picture', 'scene.hlsl'), @('Guides', 'scene.hlsl'), @('Misses', 'scene.hlsl'), @('Hud', '..\tw_fg_hud\hud.hlsl'), @('main', "$root\src\games\twattila\fg_haze.cs_5_0.hlsl")) {
    $entry, $file = $shader
    if ($entry -ne 'main') { $file = "$PSScriptRoot\$file" }
    $name = $(if ($entry -eq 'main') { 'fg_haze' } else { "scene_$($entry.ToLower())" })
    & "$root\bin\fxc.exe" /nologo /T cs_5_0 /E $entry /O3 /Fh "$Out\$name.h" /Vn $name.ToUpper() $file
    if ($LASTEXITCODE -ne 0) { throw "$file $entry did not compile" }
  }
  $clang = 'C:\Program Files\LLVM\bin\clang-cl.exe'
  $kits = "$root\build\downloads\fsr\extracted\FidelityFX-SDK-2.4.0\Kits\FidelityFX"
  $common = '--target=x86_64-pc-windows-msvc', '/nologo', '/std:c++20', '/EHsc', '/O2', '/MT', '/DNOMINMAX', '/DWIN32=1', '-Wno-deprecated-declarations'
  & $clang @common /LD "-imsvc$kits\api\include" "-imsvc$kits\framegeneration\include" "$PSScriptRoot\watch_fsr.cpp" "/Fo:$Out\watch_fsr.obj" "/Fe:$Out\watch_fsr.dll" /link dxgi.lib d3d12.lib
  if ($LASTEXITCODE -ne 0) { throw 'the FSR proxy did not compile' }
  & $clang @common /LD "-imsvc$root\build\downloads\xess\extracted\inc" "$PSScriptRoot\watch_xess.cpp" "/Fo:$Out\watch_xess.obj" "/Fe:$Out\watch_xess.dll" /link dxgi.lib d3d12.lib
  if ($LASTEXITCODE -ne 0) { throw 'the XeSS proxy did not compile' }
  & $clang @common /I $Out /I $root /I "$root\external\reshade" /I "$root\external\frozen\include" /I "$root\external\Detours\include" /I "$root\external\gtl\include" "$PSScriptRoot\tests.cpp" "/Fo:$Out\tests.obj" "/Fe:$Out\fg_pictures.exe" /link user32.lib advapi32.lib d3d11.lib dxgi.lib d3dcompiler.lib
  if ($LASTEXITCODE -ne 0) { throw 'the test did not compile' }
}
if ($env:RENODX_TW_TEST_STEP -eq 'build') { exit 0 }
$folder = "$Out\helper"
New-Item -ItemType Directory -Force $folder | Out-Null
Get-ChildItem -LiteralPath $Helper -File | Where-Object { $_.Extension -in '.exe', '.dll' } | Copy-Item -Destination $folder -Force
if (Test-Path "$Helper\D3D12") { Copy-Item -LiteralPath "$Helper\D3D12" $folder -Recurse -Force }
foreach ($pair in @('amd_fidelityfx_loader_dx12', 'watch_fsr'), @('libxess_fg', 'watch_xess')) {
  $library, $proxy = $pair
  Copy-Item "$Helper\$library.dll" "$folder\real_$library.dll" -Force
  Copy-Item "$Out\$proxy.dll" "$folder\$library.dll" -Force
}
Copy-Item "$Out\fg_pictures.exe" $folder -Force
Remove-Item "$folder\*.log" -ErrorAction SilentlyContinue
. "$root\test\tw_run_on_card.ps1"
$expected = 0
if ($Fault -ne '') { $Parts = 'h'; $expected = 8 }
$env:RENODX_TW_TEST_FSR_HUD = $Fault
try {
  Invoke-OnCard -Exe "$folder\fg_pictures.exe" -Arguments $(if ($Screen) { $Parts, 'screen' } else { $Parts }) -Minutes 28 -VramGb 6 -RamGb 4 -NoLock:$NoLock
  $code = $LASTEXITCODE
} finally {
  $env:RENODX_TW_TEST_FSR_HUD = ''
}
if ($Fault -ne '') {
  $(if ($code -eq $expected) { "VERDICT PASS: the fault '$Fault' is seen" } else { "VERDICT FAIL: exit $code with the fault '$Fault', expected $expected" })
  exit $(if ($code -eq $expected) { 0 } else { 1 })
}
$(if ($code -eq 0) { 'VERDICT PASS' } else { "VERDICT FAIL: exit $code" })
exit $code
