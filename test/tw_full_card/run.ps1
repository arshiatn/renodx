# NVIDIA room: none (tests.cpp's head says which were looked at). A full graphics card (dlaa_helper/rt_full_card.hpp, rt_request_corners.hpp's LeaveOut): the
# good code, then each of $Faults, a text of a header changed in a copy: the test must fail on it. Then lines.py: the calls in rt_d3d12.hpp.
# No graphics card, no game build, about a minute. -Out: the build folder (test programs only in the maintainer's excluded folder).
param([string]$Out = '')
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Out -eq '') { $Out = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_full_card') (Split-Path -Leaf $repoRoot) }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $Out
$clang = 'C:\Program Files\LLVM\bin\clang-cl.exe'
& $clang '--target=x86_64-pc-windows-msvc' /nologo /std:c++20 /EHsc /O2 /MT /W4 -Wno-missing-designated-field-initializers -Wno-missing-field-initializers "/I$repoRoot" "$PSScriptRoot\tests.cpp" /Fe:full_card.exe
if ($LASTEXITCODE -ne 0) { throw 'Full card test compile failed' }
& (Join-Path $Out 'full_card.exe')
if ($LASTEXITCODE -ne 0) { throw 'Full card test failed' }
$Card = 'rt_full_card.hpp'
$Corners = 'rt_request_corners.hpp'
$Faults = @(
  @{ Name = 'needed_pauses_at_896'; File = $Card; From = '.needed = beside(VIDEO_ROOM_FLOOR)'; To = '.needed = beside(VIDEO_ROOM_KEPT)' },
  @{ Name = 'spare_down_to_512'; File = $Card; From = '.spare = beside(VIDEO_ROOM_KEPT)'; To = '.spare = beside(VIDEO_ROOM_FLOOR)' },
  @{ Name = 'counted_at_the_pickup'; File = $Card; From = 'made_ += (made ? bytes : 0);'; To = '(void)made;' },
  @{ Name = 'asked_after_it_is_made'; File = $Card; From = 'if (made_ + making_ + bytes > allowed.bytes) return false;'; To = 'if (made_ + making_ > allowed.bytes) return false;' },
  @{ Name = 'making_not_counted'; File = $Card; From = 'if (made_ + making_ + bytes > allowed.bytes) return false;'; To = 'if (made_ + bytes > allowed.bytes) return false;' },
  @{ Name = 'one_count_for_all_scenes'; File = $Card; From = '  uint64_t made_ = 0;'; To = '  static inline uint64_t made_ = 0;' },
  @{ Name = 'own_end_forgotten'; File = $Card; From = 'own_end = std::max(own_end, draw.own_first + (draw.own_corners * (uint64_t{draw.granted} + more)));'; To = '' },
  @{ Name = 'own_end_as_a_sum'; File = $Card; From = 'own_end = std::max(own_end, draw.own_first + (draw.own_corners * (uint64_t{draw.granted} + more)));'; To = 'own_end += draw.own_corners * more;' },
  @{ Name = 'built_clusters_forgotten'; File = $Card; From = 'built += (draw.built ? draw.clusters * more : 0);'; To = '' },
  @{ Name = 'by_draw_not_by_number'; File = $Card; From = 'std::min<uint64_t>(draw->instances, had->second)'; To = '(draw->instances <= had->second ? draw->instances : 0u)' },
  @{ Name = 'what_stood_forgotten'; File = $Card; From = '    if (stays != 0) {'; To = '    if (false) {' },
  @{ Name = 'captures_by_the_sets'; File = $Card; From = '(draw->capture ? left.captures : left.sets)'; To = 'left.sets' },
  @{ Name = 'still_plant_as_standing'; File = $Card; From = '(draw.still_copy ? plants : placed)'; To = '((draw.still_copy && !stood_still.contains(draw.key)) ? plants : placed)' },
  @{ Name = 'plants_beside_a_left_out'; File = $Card; From = '  if (left_out) return sum;'; To = '' },
  @{ Name = 'still_plants_first'; File = $Card; From = '{false, true}'; To = '{true, false}' },
  @{ Name = 'unsized_not_last'; File = $Card; From = '    if (!draw->sized) return 4;'; To = '' },
  @{ Name = 'grass_before_soldiers'; File = $Card; From = 'CardTurn::GRASS) return 3;'; To = 'CardTurn::GRASS) return 0;' },
  @{ Name = 'whole_draws_only'; File = $Card; From = ' : more / 2);'; To = ' : 0u);' },
  @{ Name = 'left_out_yet_copied'; File = $Corners; From = '    std::erase_if(copies, [index](const Copy& copy) { return copy.capture == index; });'; To = '' },
  @{ Name = 'left_out_keeps_its_end'; File = $Corners; From = '    capture_ends[index] = 0;'; To = '' }
)
$twattila = Join-Path $repoRoot 'src\games\twattila'
foreach ($fault in $Faults) {
  $changed = Join-Path $Out "$($fault.Name)\src\games\twattila"
  New-Item -ItemType Directory -Force -Path "$changed\dlaa_helper" | Out-Null
  Copy-Item -LiteralPath (Join-Path $twattila 'dlaa_bridge.h') -Destination $changed -Force
  foreach ($file in $Card, $Corners) {
    $text = [IO.File]::ReadAllText((Join-Path $twattila "dlaa_helper\$file"))
    if ($file -eq $fault.File) {
      if (([regex]::Matches($text, [regex]::Escape($fault.From))).Count -ne 1) { throw "$file has no single '$($fault.From)'" }
      $text = $text.Replace($fault.From, $fault.To)
    }
    [IO.File]::WriteAllText("$changed\dlaa_helper\$file", $text)
  }
  & $clang '--target=x86_64-pc-windows-msvc' /nologo /std:c++20 /EHsc /O1 /MT "/I$(Join-Path $Out $fault.Name)" "/I$repoRoot" "$PSScriptRoot\tests.cpp" "/Fo:$($fault.Name).obj" "/Fe:full_card_$($fault.Name).exe"
  if ($LASTEXITCODE -ne 0) { throw "Full card fault does not compile ($($fault.Name))" }
  $said = @(& (Join-Path $Out "full_card_$($fault.Name).exe"))
  if ($LASTEXITCODE -ne 1) { throw "Full card fault not caught ($($fault.Name), exit $LASTEXITCODE)" }
  "FAULT $($fault.Name) caught: $($said | Where-Object { $_ -match '^FAIL' } | Select-Object -First 1)"
}
& python -I -B "$PSScriptRoot\lines.py" $repoRoot
if ($LASTEXITCODE -ne 0) { throw 'Full card lines failed' }
"FULL CARD: $($Faults.Count) faults caught"
