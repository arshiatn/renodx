# Real hair strands from a game's hair mesh (tests.cpp; R-2955, R-2953): the helper's rt_hair_* shaders and rt_hair_strands.hpp on made-up
# meshes, against what is known of them, a processor port and NVIDIA's own library; every planted fault must be caught. amd64, on the
# graphics card under a shared ticket of tools/tw's GPU lock, with D3D12's debug layer. Then once without it: times and memory, no bar.
# -Library: NVIDIA's RTXCR-Geometry-Library (NVIDIA RTX SDKs License: compiled against, nothing of it is in this repository). Without it
# its parts are SKIPPED and the test does not pass.
# -Bin: the folder of dxcompiler.dll and dxil.dll. -Out: the test program's folder.
# -Step build (inside build_lock), then -Step run, so no build slot waits for the card; without it both.
param([string]$Bin = '', [string]$Out = '', [string]$Library = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
$repository = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools'
if ($Bin -eq '') { $Bin = Join-Path $repository 'bin' }
if ($Out -eq '') { $Out = Join-Path "$tools\tw\testbin\tw_hair_strands" (Split-Path -Leaf $repository) }
if ($Library -eq '') { $Library = "$tools\nvsdk\newest_1221\RTXCR-Geometry-Library" }
$hasLibrary = Test-Path -LiteralPath "$Library\include\CurveTessellation.h"
if ($Step -ne 'run') {
  New-Item -ItemType Directory -Force -Path $Out | Out-Null
  # rt_hair_strands.hpp with a planted fault, each in a namespace of its own.
  $header = [IO.File]::ReadAllText("$repository\src\games\twattila\dlaa_helper\rt_hair_strands.hpp").Replace("`r", '')
  $faults = [ordered]@{
    fault_by_corner_number = @(
      , @('return static_cast<uint32_t>(std::ranges::find(there, joined[from / 4][corner % 3]) - there.begin());', 'return corner % 3;'))
    fault_by_index = @(
      @('std::vector<Vector> places;', 'std::vector<Vector> places; std::vector<std::array<float, 2>> texture_places;'),
      @('return dot(apart, apart) <= JOINED * JOINED;', 'return dot(apart, apart) <= JOINED * JOINED && texture_places[other.second] == own[corner].texture_place;'),
      @('places.push_back(place);', 'places.push_back(place); texture_places.push_back(own[corner].texture_place);'))
    fault_first_side = @(
      , @('std::swap(stands[number], stands[behind[number]]);', '{}'))
    fault_own_middle = @(
      @('std::vector<double> outwards(places.size());', @'
std::vector<double> outwards(places.size());
  const auto own_middle = [&](uint32_t number) {
    Vector sum = {};
    double area = 0.;
    for (uint32_t other = 0; other < count; ++other) {
      if (areas[other] == 0. || piece_of(joined[other][0]) != piece_of(joined[number][0])) continue;
      sum = mix(sum, 1., middle_of(other), areas[other]);
      area += areas[other];
    }
    return mix(sum, 1. / area, sum, 0.);
  };
'@),
      @('mix(middle_of(number), 1., middle, -1. / all_areas)', 'mix(middle_of(number), 1., own_middle(number), -1.)'))
  }
  $text = "#pragma once`n"
  foreach ($fault in $faults.Keys) {
    $changed = $header
    $changes = @(@('#ifndef SRC_GAMES_TWATTILA_DLAA_HELPER_RT_HAIR_STRANDS_HPP_', '#if 1'), @('namespace twattila::dlaa_helper {', "namespace $fault {`nusing namespace twattila::dlaa_helper;")) + $faults[$fault]
    foreach ($change in $changes) {
      if (($changed.Split([string[]]@($change[0]), 'None').Count - 1) -ne 1) { throw "$fault`: its text is not there once: $($change[0])" }
      $changed = $changed.Replace($change[0], $change[1])
    }
    $text += $changed.Replace("#define SRC_GAMES_TWATTILA_DLAA_HELPER_RT_HAIR_STRANDS_HPP_`n", '') + "`n"
  }
  [IO.File]::WriteAllText("$Out\hair_faults.hpp", $text)

  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $Out
  $with = if ($hasLibrary) { @('/DRTXCR_GEOMETRY', "-imsvc$Library\include") } else { @() }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX -I "$repository\src\games\twattila\dlaa_helper" -I $Out @with (Join-Path $PSScriptRoot 'tests.cpp') /Fe:hair_strands.exe /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'hair strands test compile failed' }
}
if ($Step -eq 'build') { return }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
Invoke-OnCard -Exe (Join-Path $Out 'hair_strands.exe') -Arguments @($repository, $Bin, $Library, $Out, 'check') -Minutes 3 -VramGb 1 -RamGb 2
$checked = $LASTEXITCODE
Invoke-OnCard -Exe (Join-Path $Out 'hair_strands.exe') -Arguments @($repository, $Bin, $Library, $Out, 'report') -Minutes 2 -VramGb 3 -RamGb 1
if ($checked -ne 0) { throw 'hair strands test failed' }
