# last_materials.exe (tests.cpp, R-2735): last frame's materials, and copies of the two headers with one fault each, which must fail.
# -Out: the programs' folder. -Parts: plain (the processor alone), card (one shared ticket for every program). -Step build (inside build_lock), then
# -Step run, so no build slot waits for the card; without it both.
param([string]$Out = '', [string[]]$Parts = @('plain', 'card'), [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
$Parts = @($Parts -split ',')
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Out -eq '') { $Out = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_last_materials') (Split-Path -Leaf $repairRoot) }
$source = (Join-Path $repairRoot 'src\games\twattila') -replace '\\', '/'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
$ring = [IO.File]::ReadAllText("$source/rt_moving_values.hpp").Replace("`r`n", "`n").Replace('#include "./', "#include `"$source/")
$data = [IO.File]::ReadAllText("$source/dlaa_helper/rt_hit_material_data.hpp").Replace("`r`n", "`n").Replace('#include "../rt_moving_values.hpp"', '#include "rt_moving_values.hpp"').Replace('#include "../', "#include `"$source/").Replace('#include "./', "#include `"$source/dlaa_helper/")

# Name, part, text (must be there exactly once), replacement.
$faults = @(
  @('sound', '', '', ''),
  @('each_frame_from_0', 'plain', '    first_ = next_;', '    first_ = next_ = 0;'),
  @('over_its_own_start', 'plain', 'corners <= first_ - next_)', 'corners <= ROOM - next_)'),
  @('ranges_unasked', 'plain', 'first < last.end && last.first < end;', 'first < last.first && last.end < end;'),
  @('goes_on_past_the_end', 'plain', 'return Find(corners) == next_;', 'return Find(corners).has_value();'),
  @('grown_room_stands', 'card', '    last_stands_ = false;  // only the half', '    // only the half'),
  @('one_blend_place', 'card', '(record < MOVING_BLENDS ? material : moving_turn_)', '(record < MOVING_BLENDS ? material : 0u)'),
  @('entries_of_the_half', 'card', 'room_.entries.Get(), uint64_t{capacity_} * 2 * ENTRY_BYTES, uint64_t{last_moving_entries_}', 'room_.entries.Get(), uint64_t{capacity_} * ENTRY_BYTES, uint64_t{last_moving_entries_}'),
  @('frame_state_unsaid', 'card', 'Barriers(list, std::array{frame_.Get()}, READ_STATE, D3D12_RESOURCE_STATE_COPY_DEST);', ''),
  @('words_from_0', 'card', 'words_.Get(), uint64_t{first} * WORD_BYTES, uint64_t{count}', 'words_.Get(), 0, uint64_t{count}'),
  @('todays_count', 'card', '    last_moving_entries_ = std::exchange(moving_entries_, 0);', '    moving_entries_ = 0; last_moving_entries_ = static_cast<uint32_t>(tables.surfaces.size());')
)
foreach ($fault in $faults) {
  if ($Step -eq 'run') { break }
  $name, $part, $text, $edit = $fault
  $folder = Join-Path $Out $name
  New-Item -ItemType Directory -Force -Path $folder | Out-Null
  $edited = @{ ring = $ring; data = $data }
  if ($text -ne '') {
    $file = if ($part -eq 'plain') { 'ring' } else { 'data' }
    $count = ([regex]::Matches($edited[$file], [regex]::Escape($text))).Count
    if ($count -ne 1) { throw "$name`: its text found $count times (want 1)" }
    $edited[$file] = $edited[$file].Replace($text, $edit)
  }
  [IO.File]::WriteAllText("$folder\rt_moving_values.hpp", $edited.ring)
  [IO.File]::WriteAllText("$folder\rt_hit_material_data.hpp", $edited.data)
  [IO.File]::WriteAllText("$folder\rt_recorder_build.h", "#pragma once`n")
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O1 /MT /DNOMINMAX "/I$folder" "$PSScriptRoot\tests.cpp" "/Fo$folder\tests.obj" "/Fe:$folder\last_materials.exe" /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw "last_materials compile failed ($name)" }
}
if ($Step -eq 'build') { exit 0 }
$red = @()
$record = $null
if ($Parts -contains 'card') { $record = Enter-CardTicket 'tw_last_materials' 1 1 }
try {
  foreach ($part in $Parts) {
    foreach ($fault in $faults | Where-Object { $_[1] -in '', $part }) {
      $said = & (Join-Path $Out "$($fault[0])\last_materials.exe") $part
      $code = $LASTEXITCODE
      if (($code -eq 0) -ne ($fault[0] -eq 'sound')) { $red += "$part $($fault[0])" }
      if ($fault[0] -eq 'sound') { $said } else { "$part, planted $($fault[0]): $(if ($code -eq 1) { 'caught' } else { "NOT CAUGHT (exit $code)" }): $(@($said | Where-Object { $_ -like 'FAIL*' })[0])" }
    }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
if ($red) { throw "last_materials failed: $($red -join ', ')" }
exit 0
