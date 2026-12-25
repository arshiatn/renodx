# Dot-sourced by the run.ps1 of a test that uses made_by_the_game.hpp.

# addon.cpp's RENDER_SCALE_READS as $Folder\addon_rows.inc, without The Dawnless Days' twins (WithTwins).
function Write-AddonRows([string]$RepoRoot, [string]$Folder) {
  $addon = [IO.File]::ReadAllText((Join-Path $RepoRoot 'src\games\twattila\addon.cpp')).Replace("`r`n", "`n")
  $table = [regex]::Matches($addon, '(?s)constexpr auto RENDER_SCALE_READS = WithTwins<[^>]*>\(\s*(std::array<twattila::view_share::RegionRead, \d+>\{\{.*?\}\})\);')
  if ($table.Count -ne 1) { throw 'RENDER_SCALE_READS is not once in addon.cpp as addon_rows.ps1 reads it' }
  [IO.File]::WriteAllText((Join-Path $Folder 'addon_rows.inc'), "constexpr auto RENDER_SCALE_READS = $($table[0].Groups[1].Value);`n")
}
