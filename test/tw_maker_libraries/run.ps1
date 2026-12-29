# What the helper's FSR and XeSS classes give AMD's and Intel's libraries (tests.cpp), those replaced by a stand-in in -Out only. On the
# card, on a desktop of its own. -Overlay <file> (clang's -ivfsoverlay) and -Defines: a planted fault; -Expect: the exit code it must have.
param([Parameter(Mandatory)][string]$Out, [string]$Overlay = '', [string]$Defines = '', [int]$Expect = 0, [switch]$NoBuild, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
New-Item -ItemType Directory -Force $Out | Out-Null
$Out = (Resolve-Path -LiteralPath $Out).Path
# RENODX_TW_TEST_STEP=build: built, not run (no build slot is held while the run waits for its ticket); -NoBuild: run what is built.
if (-not $NoBuild) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  $helper = "$root\src\games\twattila\dlaa_helper"
  # As dlaa_helper\build.ps1 compiles them.
  foreach ($shader in @('motion_xy', 'MOTION_XY', "$helper\motion_xy.hlsl", 'MOTION_XY_ROOT'), @('fg_ui', 'FG_UI', "$helper\fg_ui.cs_6_0.hlsl", 'NONE'),
                      @('fg_ui_colour', 'FG_UI_COLOUR', "$helper\fg_ui.cs_6_0.hlsl", 'FG_UI_COLOUR'), @('rr_psr', 'RR_PSR', "$helper\rr_psr.hlsl", 'NONE'),
                      @('rr_last_guides', 'RR_LAST_GUIDES', "$helper\..\aa_rr_guides_last.cs_5_0.hlsl", 'RR_LAST_GUIDES_ROOT')) {
    $name, $variable, $file, $define = $shader
    & "$root\bin\dxc.exe" -nologo -T cs_6_0 -E main -O3 -D $define -Fh "$Out\$name.h" -Vn $variable $file
    if ($LASTEXITCODE -ne 0) { throw "$file did not compile" }
  }
  & "$root\bin\fxc.exe" /nologo /T cs_5_0 /E main /O3 /Fh "$Out\motion_xy_11.h" /Vn MOTION_XY_11 "$helper\motion_xy.hlsl"
  if ($LASTEXITCODE -ne 0) { throw 'motion_xy.hlsl did not compile' }
  $clang = 'C:\Program Files\LLVM\bin\clang-cl.exe'
  $kits = "$root\build\downloads\fsr\extracted\FidelityFX-SDK-2.4.0\Kits\FidelityFX"
  $nvapi = "$root\build\downloads\nvapi\r620_51e5aae4\extracted\nvapi-51e5aae4bc40c3ccd3fb7d4dfd94256e7bfc496e"
  $common = @('--target=x86_64-pc-windows-msvc', '/nologo', '/std:c++20', '/O2', '/MT', '/DNOMINMAX', '/DWIN32=1', '/D_WINDOWS', '-D_ITERATOR_DEBUG_LEVEL=0', '-Wno-deprecated-declarations',
    "-imsvc$kits\api\include", "-imsvc$kits\upscalers\include", "-imsvc$kits\framegeneration\include", "-imsvc$root\build\downloads\xess\extracted\inc")
  # /EHs: its extern "C" functions throw.
  & $clang @common /EHs /LD "$PSScriptRoot\maker.cpp" "/Fo:$Out\maker.obj" "/Fe:$Out\maker.dll" /link dxgi.lib
  if ($LASTEXITCODE -ne 0) { throw 'the stand-in did not compile' }
  $planted = @($Defines -split ' ' | Where-Object { $_ } | ForEach-Object { "/D$_" })
  if ($Overlay -ne '') { $planted += '-Xclang', '-ivfsoverlay', '-Xclang', (Resolve-Path -LiteralPath $Overlay).Path }
  & $clang @common /EHsc @planted "/I$Out" "/I$root" "-imsvc$root\include" "-imsvc$root\external\reshade" "-imsvc$root\external\DLSS\include" "-imsvc$root\external\Streamline\include" "-imsvc$nvapi" `
    "$PSScriptRoot\tests.cpp" "/Fo:$Out\tests.obj" "/Fe:$Out\maker_libraries.exe" `
    /link "$root\external\DLSS\lib\Windows_x86_64\x64\nvsdk_ngx_s.lib" "$nvapi\amd64\nvapi64.lib" d3d11.lib d3d12.lib dxgi.lib shell32.lib version.lib user32.lib advapi32.lib wintrust.lib crypt32.lib
  if ($LASTEXITCODE -ne 0) { throw 'the test did not compile' }
}
if ($env:RENODX_TW_TEST_STEP -eq 'build') { exit 0 }
$folder = "$Out\run"
New-Item -ItemType Directory -Force $folder | Out-Null
Copy-Item "$Out\maker_libraries.exe" $folder -Force
foreach ($name in 'amd_fidelityfx_loader_dx12', 'amd_fidelityfx_framegeneration_dx12', 'libxess') { Copy-Item "$Out\maker.dll" "$folder\$name.dll" -Force }
. "$root\test\tw_run_on_card.ps1"
Invoke-OnCard -Exe "$folder\maker_libraries.exe" -Minutes 5 -VramGb 3 -RamGb 3 -NoLock:$NoLock
$code = $LASTEXITCODE
$(if ($code -eq $Expect) { "VERDICT PASS (exit $code)" } else { "VERDICT FAIL: exit $code, expected $Expect" })
exit $(if ($code -eq $Expect) { 0 } else { 1 })
