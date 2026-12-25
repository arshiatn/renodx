# Where the rays start (tests.cpp): rt_positions' places against the exact ones, on the card at 3840 x 2160, amd64.
# Needs a twattila build's include folder (the add-on's embedded shaders): -Include, by default build\twattila.include.
# The headers it tests are copied with each mutant's line edited in place (found exactly once, else the run stops): the line as
# it ships unless tw_places_mutant names that mutant, so one program holds them all.
# A shared ticket of tools\tw's GPU lock (-NoLock: the caller already holds it). -BuildOnly: compile, do not run. -OutDir: the
# program's folder (two runs beside each other).
param([string]$Include = '', [switch]$NoLock, [switch]$BuildOnly, [switch]$RunOnly, [string]$OutDir = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
$external = Join-Path $repairRoot 'external'
$twattila = Join-Path $repairRoot 'src\games\twattila'
$testBuild = if ($OutDir -ne '') { $OutDir } else { Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_rt_places') (Split-Path -Leaf $repairRoot) }
$exe = Join-Path $testBuild 'rt_places.exe'

# N: the mutant's number; Gates: the gates of tests.cpp it has to fail, all of them; Jittered: it shows only with a jitter; Edit: the
# line as it ships unless mutant N runs.
$mutants = @(
  @{ N = 2; Gates = 'C'; Jittered = 'true'; File = 'anti_aliasing.hpp'; What = 'JitterCamera''s inverses with float32 cofactors, as before'
     Anchor = '    if (const auto inverse = Inverse(rows)) {'; Edit = '    if (const auto inverse = (tw_places_mutant == 2 ? Float32Cofactors(rows) : Inverse(rows))) {' },
  @{ N = 3; Gates = '2S'; Jittered = 'false'; File = 'rt_core.hpp'; What = 'the depth not turned round in the rows'
     Anchor = '        rows[8 + column] -= rows[12 + column];'; Edit = '        if (tw_places_mutant != 3) rows[8 + column] -= rows[12 + column];' },
  @{ N = 4; Gates = '13S'; Jittered = 'false'; File = 'rt_core.hpp'; What = 'rows from a place 3 cm beside the camera (last frame''s)'
     Anchor = '      auto rows = frame_history::UploadedRowsFromEye(camera);'
     Edit = '      auto beside = camera; beside.position[0] += tw_places_mutant == 4 ? 0.03f : 0.f; auto rows = frame_history::UploadedRowsFromEye(beside);' },
  @{ N = 5; Gates = '1S'; Jittered = 'true'; File = 'frame_history.hpp'; What = 'the jitter''s sign turned'
     Anchor = '    rows[component] += jitter_clip[0] * rows[12 + component];'; Edit = '    rows[component] += (tw_places_mutant == 5 ? -jitter_clip[0] : jitter_clip[0]) * rows[12 + component];' },
  @{ N = 6; Gates = '1S'; Jittered = 'true'; File = 'frame_history.hpp'; What = 'the jitter left out'
     Anchor = '    rows[4 + component] += jitter_clip[1] * rows[12 + component];'; Edit = '    rows[4 + component] += (tw_places_mutant == 6 ? 0.f : jitter_clip[1]) * rows[12 + component];' },
  @{ N = 8; Gates = '1S'; Jittered = 'false'; File = 'frame_history.hpp'; What = 'the matrix turned over (registers for rows)'
     Anchor = '  std::ranges::transform(matrix, elements.begin(), [](double element) { return static_cast<float>(element); });'
     Edit = '  for (size_t index = 0; index < elements.size(); ++index) elements[index] = static_cast<float>(matrix[tw_places_mutant == 8 ? ((index % 4) * 4) + (index / 4) : index]);' },
  # The test's right places are made without RowsFromEye, so a fault in it has to show.
  @{ N = 9; Gates = '1S'; Jittered = 'false'; File = 'camera_rows.hpp'; What = 'the rows taken from the camera''s place without its z'
     Anchor = '      from_eye[row + 3] += from_eye[row + axis] * eye[axis];'; Edit = '      from_eye[row + 3] += (tw_places_mutant == 9 && axis == 2) ? 0. : from_eye[row + axis] * eye[axis];' },
  @{ N = 10; Gates = 'F'; Jittered = 'false'; File = 'rt_core.hpp'; What = 'the fog''s mark never taken away'
     Anchor = '    if (runtime.fog_numbers_frame != UINT64_MAX && runtime.fog_numbers_frame + 1 < runtime.frame) {'; Edit = '    if (tw_places_mutant != 10 && tw_places_mutant != 12 && runtime.fog_numbers_frame != UINT64_MAX && runtime.fog_numbers_frame + 1 < runtime.frame) {' },
  @{ N = 11; Gates = 'F'; Jittered = 'false'; File = 'rt_core.hpp'; What = 'the game''s predicate skips the mark''s end'
     Anchor = "      // The game's predicate would skip an update too: this one is not asked for again.`n      const PredicateOff predicate_off(native);"; Edit = '      std::optional<PredicateOff> predicate_off; if (tw_places_mutant != 11) predicate_off.emplace(native);' },
  @{ N = 12; Gates = 'F'; Jittered = 'false'; File = 'rt_core.hpp'; What = 'the mark taken away behind the request'
     Anchor = '  const bool traced = dlaa_bridge::TraceScene(native, request);'
     Edit = @(
       '  const bool traced = dlaa_bridge::TraceScene(native, request);'
       '  if (tw_places_mutant == 12 && runtime.fog_numbers_frame != UINT64_MAX && runtime.fog_numbers_frame + 1 < runtime.frame) {'
       '    constexpr std::array<float, 4> NO_MARK = {};'
       '    constexpr D3D11_BOX MARK = {.left = 12, .top = 0, .front = 0, .right = 13, .bottom = 1, .back = 1};'
       '    const PredicateOff mark_predicate_off(native);'
       '    native->UpdateSubresource(dlaa_bridge::bridge.rt_sun.texture.Get(), 0, &MARK, NO_MARK.data(), 16, 0);'
       '    runtime.fog_numbers_frame = UINT64_MAX;'
       '  }') -join "`n" }
)
$float32 = @'
// Mutant 2: the cofactors as they were before 12-22.
inline std::optional<std::array<double, 16>> Float32Cofactors(const std::array<double, 16>& rows) {
  std::array<float, 16> m;
  for (size_t index = 0; index < m.size(); ++index) m[index] = static_cast<float>(rows[index]);
  std::array<double, 16> inverse;
  const auto cofactor = [&](size_t row, size_t column) {
    std::array<size_t, 3> r = {};
    std::array<size_t, 3> c = {};
    for (size_t index = 0, at = 0; index < 4; ++index) { if (index != row) r[at++] = index; }
    for (size_t index = 0, at = 0; index < 4; ++index) { if (index != column) c[at++] = index; }
    const auto e = [&](size_t i, size_t j) { return m[(r[i] * 4) + c[j]]; };
    const float minor = (e(0, 0) * e(1, 1) * e(2, 2)) - (e(0, 0) * e(1, 2) * e(2, 1)) - (e(0, 1) * e(1, 0) * e(2, 2)) + (e(0, 1) * e(1, 2) * e(2, 0))
                        + (e(0, 2) * e(1, 0) * e(2, 1)) - (e(0, 2) * e(1, 1) * e(2, 0));
    return ((row + column) % 2 == 0) ? minor : -minor;
  };
  const float determinant = (m[0] * cofactor(0, 0)) + (m[1] * cofactor(0, 1)) + (m[2] * cofactor(0, 2)) + (m[3] * cofactor(0, 3));
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) inverse[(row * 4) + column] = cofactor(column, row) / determinant;
  }
  return inverse;
}
'@
if (-not $RunOnly) {
  $copies = Join-Path $testBuild 'copies\src\games\twattila'
  New-Item -ItemType Directory -Force -Path "$copies\dlaa_helper" | Out-Null
  $utf8 = New-Object System.Text.UTF8Encoding $false
  $rows = Get-Item -LiteralPath "$twattila\dlaa_helper\camera_rows.hpp"
  foreach ($file in @(Get-ChildItem -LiteralPath $twattila -File | Where-Object { $_.Extension -in '.hpp', '.h' }) + $rows) {
    $text = [IO.File]::ReadAllText($file.FullName).Replace("`r`n", "`n")
    foreach ($mutant in $mutants) {
      if ($mutant.File -ne $file.Name) { continue }
      $count = ([regex]::Matches($text, [regex]::Escape($mutant.Anchor))).Count
      if ($count -ne 1) { throw "mutant $($mutant.N): its line in $($file.Name) found $count times (want 1): $($mutant.Anchor)" }
      $text = $text.Replace($mutant.Anchor, $mutant.Edit)
    }
    # The copies' includes: the headers beside them, everything else from the repository.
    $text = $text.Replace('#include "../../../external/', '#include "external/').Replace('#include "../../', '#include "src/').Replace('#include "../', '#include "src/games/')
    $text = [regex]::Replace($text, '#include "\./([^"/]+/)', '#include "src/games/twattila/$1')
    $copy = Join-Path $copies $(if ($file.Name -eq $rows.Name) { "dlaa_helper\$($file.Name)" } else { $file.Name })
    if (-not (Test-Path -LiteralPath $copy) -or [IO.File]::ReadAllText($copy) -cne $text) { [IO.File]::WriteAllText($copy, $text, $utf8) }
  }
  $list = ($mutants | ForEach-Object { "X($($_.N), `"$($_.Gates)`", $($_.Jittered), `"$($_.What)`")" }) -join ' '
  [IO.File]::WriteAllText((Join-Path $testBuild 'mutants.hpp'), "#pragma once`n#include <array>`n#include <cstddef>`n#include <optional>`ninline int tw_places_mutant = 0;`n#define PLACES_MUTANTS(X) $list`n" + $float32.Replace("`r`n", "`n"), $utf8)

  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $testBuild
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /FImutants.hpp /I $testBuild /I "$testBuild\copies" /I $repairRoot /I $Include /I "$external\reshade" /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$PSScriptRoot\tests.cpp" "/Fe:$exe" /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'ray start places test: compile failed' }
}
if ($BuildOnly) { return }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
Invoke-OnCard -Exe $exe -Minutes 3 -VramGb 2 -RamGb 1.5 -NoLock:$NoLock
if ($LASTEXITCODE -ne 0) { throw 'ray start places test failed' }
