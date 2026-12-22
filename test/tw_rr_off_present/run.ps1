# R-2310 M1's control (tests.cpp has the bar): Ray Reconstruction -> Off gives the Light Bounce's history, Checkerboard
# and denoisers back from the next present in the add-ons that keep dlaa_bridge's set (Tales of Arise, Expeditions: Rome,
# Divinity 1 and 2, Ryse, Shogun 2). CPU only (no device, no helper, no GPU lock). Three programs, each with its game's
# generated headers (build\<game>.include: build that game's x64 add-on, or its <game>-shaders target, first):
# tests.cpp (Tales' headers: Tales / Expeditions / Divinity 1's setter and GT-VBGI, Ryse's setter), tests_shogun2.cpp,
# tests_d2.cpp. amd64 only. -OutDir: where the programs are built and run (ATN's antivirus-excluded test folder,
# tools\tw\testbin). -Tests: a subset (tests, tests_shogun2, tests_d2; comma-separated). Exit 1 if any fails.
param([Parameter(Mandatory = $true)][string]$OutDir, [string]$Tests = '')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\part_names.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_rr_off_present'
$external = Join-Path $repairRoot 'external'
$programs = [ordered]@{ tests = 'talesofarise'; tests_shogun2 = 'twshogun2completeedition'; tests_d2 = 'divinity2originalsindefinitive' }
$names = @($programs.Keys)
if ($Tests) { $names = Get-PartNames $Tests $names }
foreach ($name in $names) {
  $generated = Join-Path $repairRoot "build\$($programs[$name]).include"
  if (-not (Test-Path -LiteralPath (Join-Path $generated 'embed\shaders.h'))) { throw "No $generated\embed\shaders.h: build the $($programs[$name]) target first" }
}
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
Set-Location -LiteralPath $OutDir
$failed = @()
foreach ($name in $names) {
  $generated = Join-Path $repairRoot "build\$($programs[$name]).include"
  $exe = Join-Path $OutDir "rr_off_$name.exe"
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /Od /MT /bigobj /DNOMINMAX /DWIN32=1 `
      -Wno-deprecated-declarations /I $repairRoot /I $generated /I "$external\reshade" /I "$external\frozen\include" `
      /I "$external\Detours\include" /I "$external\gtl\include" /I "$external\json\include" /I "$external\DLSS\include" `
      (Join-Path $testRoot "$name.cpp") "/Fo$OutDir\rr_off_$name.obj" "/Fe$exe" `
      /link d3d11.lib dxgi.lib d3dcompiler.lib user32.lib advapi32.lib ole32.lib shell32.lib "$external\Detours\lib.X64\detours.lib"
  if ($LASTEXITCODE -ne 0) { "COMPILE FAIL $name"; $failed += $name; continue }
  & $exe
  if ($LASTEXITCODE -ne 0) { "FAIL $name (exit $LASTEXITCODE)"; $failed += $name } else { "PASS $name" }
}
if ($failed) { "Failed: $($failed -join ', ')"; exit 1 }
'All passed.'
