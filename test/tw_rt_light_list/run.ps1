# The light maps between two traces (tests.cpp, dlaa_helper\rt_light_list.hpp): known answers, the logged torch lists, and
# copies of the header with one fault each, which must fail. CPU only, amd64.
# -Out: the test program's folder (testbin\tw_rt_light_list\<worktree>). -Logs: the folder with the runs' renodx_attila64_light_rows
# files ('' = the default runs of 12-18; 'none' = known answers only).
param([string]$Out = '', [string]$Logs = '')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_fault_run.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($Out -eq '') { $Out = Join-Path (Join-Path $tools 'testbin\tw_rt_light_list') (Split-Path -Leaf $repairRoot) }
if ($Logs -eq '') { $Logs = Join-Path $tools 'testbin\attila64_1124\ab_runs' }
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
New-Item -ItemType Directory -Force -Path $Out | Out-Null
Set-Location -LiteralPath $Out

# Compiles tests.cpp against the header in $Folder; returns the exe's exit code (its output in $Folder\last_run.txt).
function Invoke-LightListTest([string]$Folder, [string[]]$Replay) {
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /W4 /WX /DNOMINMAX "/I$Folder" (Join-Path $PSScriptRoot 'tests.cpp') "/Fo$Folder\tests.obj" "/Fe:$Folder\light_list.exe" | Out-Host
  if ($LASTEXITCODE -ne 0) { throw "light list test compile failed ($Folder)" }
  Invoke-Fault (Split-Path -Leaf $Folder) { & "$Folder\light_list.exe" @Replay } -IsFault ($Folder -ne $good) | Out-File -Encoding utf8 -FilePath "$Folder\last_run.txt"
  return $LASTEXITCODE
}

$header = [IO.File]::ReadAllText((Join-Path $repairRoot 'src\games\twattila\dlaa_helper\rt_light_list.hpp')).Replace("`r`n", "`n")
$replay = @()
if ($Logs -ne 'none') {
  # name:kind of row:windows. 3 = the flames' lights of the scene's list, 2 = the torches' nodes.
  foreach ($run in @(@('night1-flames:3:5', '20261218_033125_AB\1_B64P-lb18eidn1'), @('night1-torches:2:5', '20261218_033125_AB\1_B64P-lb18eidn1'), @('constantinople-torches:2:3', '20261218_033553_AB\1_B64P-lb18eidctb'))) {
    $folder = Join-Path $Logs $run[1]
    if (Test-Path -LiteralPath $folder) { $replay += @($run[0], $folder) } else { "No log $folder" }
  }
}
$good = Join-Path $Out 'good'
New-Item -ItemType Directory -Force -Path $good | Out-Null
[IO.File]::WriteAllText("$good\rt_light_list.hpp", $header)
$code = Invoke-LightListTest $good $replay
Get-Content -LiteralPath "$good\last_run.txt"
if ($code -ne 0) { throw 'light list test failed' }

# One fault each: name, text (must be there exactly once), replacement.
$faults = @(
  @('reach_not_in_key', 'std::bit_cast<uint32_t>(light.reach + 0.f)};', '0u};'),
  @('list_index_as_id', '  // Step 1, the same place', "  for (uint32_t light = 0; light < std::min(current.size(), previous.size()); ++light) pair(light, light);`n  if (true) return;`n  // Step 1, the same place"),
  @('old_light_used_twice', 'maps->previous_to_current[before] == NO_MATCHING_LIGHT && bits_of', 'bits_of'),
  @('step2_reach_order', '(lights[a].reach < lights[b].reach)', '(&lights[0] == previous.data() ? lights[a].reach < lights[b].reach : lights[a].reach > lights[b].reach)'),
  @('step2_no_exact_place', 'if (place_before == place_now) {', 'if (place_before == place_now && place_now[0] > 1.e9f) {'),
  @('step2_no_shaken', 'current[now].place, SHAKEN_LIGHT_DISTANCE)', 'current[now].place, -1.f)'),
  @('step3_none', 'previous[before].place, MOVED_LIGHT_DISTANCE)', 'previous[before].place, -1.f)'),
  @('step3_reach_too_far', 'MOVED_LIGHT_DISTANCE = 3.f', 'MOVED_LIGHT_DISTANCE = 3.2f'),
  @('step3_reach_too_short', 'MOVED_LIGHT_DISTANCE = 3.f', 'MOVED_LIGHT_DISTANCE = 2.8f'),
  @('nearest_is_first', 'square <= limit * limit && (square < found_square || (square == found_square && *candidate < found))', 'square <= limit * limit && (found == NO_MATCHING_LIGHT || square < -found_square)'),
  @('nearest_takes_used', 'if (partners[*candidate] != NO_MATCHING_LIGHT) continue;', 'if (partners.empty()) continue;'),
  @('nan_is_a_light', 'return std::isfinite(light.place[0]) && std::isfinite(light.place[1]) && std::isfinite(light.place[2]) && std::isfinite(light.reach);', 'return light.place.size() == 3;'),
  @('minus_zero', 'std::bit_cast<uint32_t>(light.place[0] + 0.f)', 'std::bit_cast<uint32_t>(light.place[0])'),
  # Remix's own form: each light goes through both steps before the next one's step 1.
  @('step2_before_all_of_step1', "        pair(now, before);`n        break;`n      }`n    }", "        pair(now, before);`n        break;`n      }`n    }`n    for (uint32_t before = 0; before < previous.size() && maps->current_to_previous[now] == NO_MATCHING_LIGHT; ++before) {`n      if (maps->previous_to_current[before] == NO_MATCHING_LIGHT && previous[before].place == current[now].place) pair(now, before);`n    }")
)
$missed = @()
foreach ($fault in $faults) {
  if ($header.Split(@($fault[1]), [StringSplitOptions]::None).Count -ne 2) { throw "fault $($fault[0]): its text is not there exactly once" }
  $folder = Join-Path $Out $fault[0]
  New-Item -ItemType Directory -Force -Path $folder | Out-Null
  [IO.File]::WriteAllText("$folder\rt_light_list.hpp", $header.Replace($fault[1], $fault[2]))
  $code = Invoke-LightListTest $folder @()
  $caught = @(Get-Content -LiteralPath "$folder\last_run.txt" | Where-Object { $_ -like 'FAIL *' })
  "fault $($fault[0]): $(if ($code -eq 1 -and $caught.Count -gt 0) { "caught by $($caught.Count) case(s), first: $($caught[0].Substring(6))" } else { $missed += $fault[0]; "NOT CAUGHT (exit $code)" })"
}
if ($missed.Count -gt 0) { throw "faults not caught: $($missed -join ', ')" }
'Light list test passed; every fault caught.'
exit 0  # the last planted fault ended its program with an error, as it must
