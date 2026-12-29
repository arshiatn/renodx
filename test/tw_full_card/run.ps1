# NVIDIA room: none (tests.cpp's head says which were looked at). A full graphics card (dlaa_helper/rt_full_card.hpp, rt_micromap_budget.hpp, rt_request_corners.hpp's LeaveOut): the
# good code, then each of $Faults, a text of a header changed in a copy: the test must fail on it, by the fault's own `Bar`. Then lines.py: the calls in rt_d3d12.hpp.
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
$Micromaps = 'rt_micromap_budget.hpp'
$Faults = @(
  @{ Name = 'needed_pauses_at_896'; Bar = '1,000 MB free: seven heaps'; File = $Card; From = '.needed = beside(VIDEO_ROOM_FLOOR)'; To = '.needed = beside(VIDEO_ROOM_KEPT)' },
  @{ Name = 'spare_down_to_512'; Bar = '1,000 MB free: one heap to spare'; File = $Card; From = '.spare = beside(VIDEO_ROOM_KEPT)'; To = '.spare = beside(VIDEO_ROOM_FLOOR)' },
  @{ Name = 'counted_at_the_pickup'; Bar = '616 MB free: the second heap'; File = $Card; From = 'made_ += (made ? bytes : 0);'; To = '(void)made;' },
  @{ Name = 'asked_after_it_is_made'; Bar = 'at 512 MB free or less: none'; File = $Card; From = 'if (made_ + making_ + bytes > allowed.bytes) return false;'; To = 'if (made_ + making_ > allowed.bytes) return false;' },
  @{ Name = 'making_not_counted'; Bar = 'one that is being made on another thread counts'; File = $Card; From = 'if (made_ + making_ + bytes > allowed.bytes) return false;'; To = 'if (made_ + bytes > allowed.bytes) return false;' },
  @{ Name = 'one_count_for_all_scenes'; Bar = 'a second scene counts its own heaps alone'; File = $Card; From = '  uint64_t made_ = 0;'; To = '  static inline uint64_t made_ = 0;' },
  @{ Name = 'own_end_forgotten'; Bar = 'grass past the own piece''s memory stays out'; File = $Card; From = 'own_end = std::max(own_end, draw.own_first + (draw.own_corners * (uint64_t{draw.granted} + more)));'; To = '' },
  @{ Name = 'own_end_as_a_sum'; Bar = 'draws below the highest block come in'; File = $Card; From = 'own_end = std::max(own_end, draw.own_first + (draw.own_corners * (uint64_t{draw.granted} + more)));'; To = 'own_end += draw.own_corners * more;' },
  @{ Name = 'built_clusters_forgotten'; Bar = 'a still camera: 40 requests'; File = $Card; From = 'built += (draw.built ? draw.clusters * more : 0);'; To = '' },
  @{ Name = 'by_draw_not_by_number'; Bar = 'the clusters'' memory full: every key keeps'; File = $Card; From = 'std::min<uint64_t>(draw->instances, had->second)'; To = '(draw->instances <= had->second ? draw->instances : 0u)' },
  @{ Name = 'what_stood_forgotten'; Bar = 'the clusters'' memory full: every key keeps'; File = $Card; From = '    if (stays != 0) {'; To = '    if (false) {' },
  @{ Name = 'captures_by_the_sets'; Bar = 'what stood stays, by key and number'; File = $Card; From = '(draw->capture ? left.captures : left.sets)'; To = 'left.sets' },
  @{ Name = 'still_plant_as_standing'; Bar = 'no soldier stays out for a plant'; File = $Card; From = '(draw.still_copy ? plants : placed)'; To = '((draw.still_copy && !stood_still.contains(draw.key)) ? plants : placed)' },
  @{ Name = 'plants_beside_a_left_out'; Bar = 'even where the plant alone would fit'; File = $Card; From = '  if (left_out) return sum;'; To = '' },
  @{ Name = 'still_plants_first'; Bar = 'the mesh that stood still comes behind'; File = $Card; From = '{false, true}'; To = '{true, false}' },
  @{ Name = 'unsized_not_last'; Bar = 'new ones: ground, walls and cloth'; File = $Card; From = '    if (!draw->sized) return 4;'; To = '' },
  @{ Name = 'grass_before_soldiers'; Bar = 'new ones: ground, walls and cloth'; File = $Card; From = 'CardTurn::GRASS) return 3;'; To = 'CardTurn::GRASS) return 0;' },
  @{ Name = 'whole_draws_only'; Bar = 'ground and capes whole, of the soldiers a part'; File = $Card; From = ' : more / 2);'; To = ' : 0u);' },
  @{ Name = 'left_out_yet_copied'; Bar = 'none of its corners is copied'; File = $Corners; From = '    std::erase_if(copies, [index](const Copy& copy) { return copy.capture == index; });'; To = '' },
  @{ Name = 'left_out_keeps_its_end'; Bar = 'the others'' end is lower than all three''s'; File = $Corners; From = '    capture_ends[index] = 0;'; To = '' },
  @{ Name = 'stays_whole_or_not'; Bar = 'smaller: 32 of 1,000 men go'; File = $Card; From = 'let_in_most(draw, stays);'; To = 'let_in(draw, stays);' },
  @{ Name = 'half_of_them_stays'; Bar = 'smaller: 3,000 random cards that shrink'; File = $Card; From = 'let_in_most(draw, stays);'; To = 'let_in_most(draw, stays / 2);' },
  @{ Name = 'built_triangles_forgotten'; Bar = 'cloth: the sum told'; File = $Card; From = '    built_triangles += draw.built_triangles * more;'; To = '' },
  @{ Name = 'holes_not_seen'; File = $Card; Bar = 'holes: two ruins'; From = 'place < taken) ? 0 : count'; To = 'false) ? 0 : count' },
  @{ Name = 'one_hole_for_all'; File = $Card; Bar = 'holes: the third'; From = 'free.Take(count, &place) &&'; To = 'Ranges(free).Take(count, &place) &&' },
  @{ Name = 'behind_counts_as_a_hole'; File = $Card; Bar = 'holes: 3,000 random pools'; From = 'place < taken) ? 0 : count'; To = 'place <= taken) ? 0 : count' },
  @{ Name = 'sets_asked_every_frame'; File = $Card; Bar = 'sets: one that never fits'; From = ': retry.Waits(frame))) return false;'; To = ': false)) return false;' },
  @{ Name = 'sets_forgotten'; File = $Card; Bar = 'sets: with room again'; From = '    owed = true;'; To = '' },
  @{ Name = 'sets_asked_before_their_place_is_free'; File = $Card; Bar = 'sets: where unused ones went'; From = 'oldest_held <= let_go'; To = 'false' },
  @{ Name = 'plants_draw_by_draw'; File = $Card; Bar = 'plants: 1,000 draws'; From = 'mesh_of.try_emplace(draw->key, meshes.size())'; To = 'mesh_of.try_emplace(mesh_of.size(), meshes.size())' },
  @{ Name = 'plants_by_key_not_by_place'; File = $Card; Bar = 'plants: 400 random lists'; From = '  for (const bool stood_before : {false, true}) {'; To = '  std::ranges::sort(meshes, std::ranges::less{}, [](const auto& mesh) { return mesh.front()->key; });  for (const bool stood_before : {false, true}) {' },
  @{ Name = 'new_captures_in_front'; File = $Corners; Bar = 'capes: all 40'; From = '        stays[index] = true;'; To = '' },
  @{ Name = 'every_one_of_the_mesh_stood'; File = $Corners; Bar = 'capes: of two of one mesh'; From = '        --had->second;'; To = '' },
  @{ Name = 'micromaps_without_the_band'; Bar = 'lie between her marks'; File = $Micromaps; From = 'if (free < VIDEO_ROOM_FLOOR || free > VIDEO_ROOM_KEPT) {'; To = '{' },
  @{ Name = 'micromaps_by_the_card_alone'; Bar = '15 % of what Windows gives'; File = $Micromaps; From = '* static_cast<double>(system_budget)'; To = '* static_cast<double>(uint64_t{24576} << 20)' },
  @{ Name = 'micromaps_held_forgotten'; Bar = 'what is held and 104 more'; File = $Micromaps; From = ' + used_, most);'; To = ', most);' },
  @{ Name = 'micromaps_back_too_early'; Bar = 'counts until its memory is back'; File = $Micromaps; From = '{ leaving_ += bytes; }'; To = '{ used_ -= bytes; }' },
  @{ Name = 'past_the_texture_asks'; File = $Corners; Bar = 'texture: a capture past its end'; From = '        if (uint64_t{capture.first_vertex} + capture.vertex_count > OWN_CORNERS) continue;'; To = '' }
)
$twattila = Join-Path $repoRoot 'src\games\twattila'
foreach ($fault in $Faults) {
  if (-not $fault.Bar) { throw "$($fault.Name) names no bar" }
  $changed = Join-Path $Out "$($fault.Name)\src\games\twattila"
  New-Item -ItemType Directory -Force -Path "$changed\dlaa_helper" | Out-Null
  Copy-Item -LiteralPath (Join-Path $twattila 'dlaa_bridge.h') -Destination $changed -Force
  Copy-Item -LiteralPath (Join-Path $twattila 'dlaa_helper\rt_cluster_places.hpp'), (Join-Path $twattila 'dlaa_helper\rt_compact_draws.h') -Destination "$changed\dlaa_helper" -Force
  foreach ($file in $Card, $Corners, $Micromaps) {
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
  $failed = @($said | Where-Object { $_ -match '^FAIL' -and $_ -match [regex]::Escape($fault.Bar) })
  if ($failed.Count -eq 0) { throw "Full card fault not caught by its own bar ($($fault.Name): $($fault.Bar))" }
  "FAULT $($fault.Name) caught: $($failed[0])"
}
& python -I -B "$PSScriptRoot\lines.py" $repoRoot
if ($LASTEXITCODE -ne 0) { throw 'Full card lines failed' }
"FULL CARD: $($Faults.Count) faults caught"
