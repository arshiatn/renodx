# NVIDIA's fog march and its light cells (tests.cpp): the bars F1, F2, F3, F5, F8 to F10, L1 to L4, L6 to L10, L14 (the shader's half) and H4 (the
# helper's half), every planted fault must be caught. amd64, on the graphics card (small pictures; 74 s in its first run, before L2 joined more sums).
# -Bin: the folder of dxcompiler.dll and dxil.dll. -Rtxdi: RTXDI-Library's root. -Out: the test program's folder.
# -Weathers: the game's weathers as a table (columns pack, fog_*). -Torches: a town's own torches, 8 floats each (place, reach, colour,
# falloff); '' = 9,582 of the test's own.
# -Step build (inside build_lock), then -Step run, so no build slot waits for the card; without it both. -Syntax: compile without a program.
param([string]$Bin = '', [string]$Rtxdi = '', [string]$Out = '', [string]$Weathers = '', [string]$Torches = '',
      [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [switch]$Syntax)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
if ($Rtxdi -eq '') { $Rtxdi = Join-Path $repairRoot 'build\downloads\rtxdi\extracted\RTXDI-Library-b67f61cd' }
if ($Out -eq '') { $Out = Join-Path $tools 'testbin\tw_fog_march' }
if ($Weathers -eq '') { $Weathers = Join-Path $tools 'testbin\scratch\coord_1218\night_1221\design_recheck_10\env_fog.tsv' }
if ($Step -ne 'run') {
  New-Item -ItemType Directory -Force -Path $Out | Out-Null
  # H4: the helper's own text of the functions that fill the lights' constants, as it ships and with the eye left out of the far torches' places.
  $helper = [IO.File]::ReadAllText((Join-Path $repairRoot 'src\games\twattila\dlaa_helper\rt_d3d12.hpp')).Replace("`r`n", "`n")
  $parts = foreach ($start in '  static constexpr UINT LIGHT_COUNT_OFFSET =', '  static constexpr UINT LIGHT_COLOURS_OFFSET =', '  static constexpr UINT LIGHT_PREVIOUS_OFFSET =',
                              '  static constexpr UINT LIGHT_KINDS_OFFSET =', '  static const float* SharedLight(', '  static void CopyLights(', '  static void CopyAirLights(') {
    $at = $helper.IndexOf("`n$start")
    if ($at -lt 0 -or $helper.IndexOf("`n$start", $at + 1) -ge 0) { throw "not once in rt_d3d12.hpp: $start" }
    $end = $(if ($start.Contains('constexpr')) { $helper.IndexOf(";`n", $at) + 2 } else { $helper.IndexOf("`n  }`n", $at) + 5 })
    $helper.Substring($at + 1, $end - $at - 1)
  }
  $shipped = $parts -join ''
  $eyeLine = '      for (size_t axis = 0; eye[3] != 0.f && axis < 3; ++axis) place[axis] = static_cast<float>(double{place[axis]} - double{eye[axis]});' + "`n"
  $far = $shipped.LastIndexOf($eyeLine)
  if ($far -lt $shipped.IndexOf('CopyAirLights(')) { throw 'the eye''s line is not in CopyAirLights' }
  $planted = $shipped.Remove($far, $eyeLine.Length)
  $names = "namespace dlaa_bridge = twattila::dlaa_bridge;`n"
  [IO.File]::WriteAllText((Join-Path $Out 'air_lights.hpp'), "#pragma once`nnamespace shipped {`n$names$shipped}`nnamespace planted {`n$names$planted}`n")

  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $Out
  $common = @('--target=x86_64-pc-windows-msvc', '/nologo', '/std:c++20', '/EHsc', '/O2', '/MT', '/DNOMINMAX', '/I', $Out, (Join-Path $PSScriptRoot 'tests.cpp'))
  if ($Syntax) {
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' @common -fsyntax-only
  } else {
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' @common /Fe:fog_march.exe /link d3d12.lib dxgi.lib dxguid.lib
  }
  if ($LASTEXITCODE -ne 0) { throw 'fog march test compile failed' }
}
if ($Step -eq 'build' -or $Syntax) { return }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$copies = Join-Path $Out 'copies'
New-Item -ItemType Directory -Force -Path $copies | Out-Null
$arguments = @($repairRoot, $Bin, "$Rtxdi\Include", $Weathers, $copies)
if ($Torches -ne '') { $arguments += $Torches }
Invoke-OnCard -Exe (Join-Path $Out 'fog_march.exe') -Arguments $arguments -Minutes 10 -VramGb 3 -RamGb 2
if ($LASTEXITCODE -ne 0) { throw 'fog march test failed' }
