# The torches that left the view (tests.cpp, kept_lights.hpp, R-2521): known answers, a made-up town, a battle's light log,
# and copies of the header with one fault each, which must fail. Processor only, amd64.
# -Out: the test program's folder. -Log: the folder with the run's renodx_light_records files ('' = Constantinople's of
# 12-18; 'none' = without the battle).
param([string]$Out = '', [string]$Log = '')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_fault_run.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($Out -eq '') { $Out = Join-Path (Join-Path $tools 'testbin\tw_kept_lights') (Split-Path -Leaf $repairRoot) }
if ($Log -eq '') { $Log = Join-Path $tools 'testbin\attila64_1124\ab_runs\20261218_033553_AB\1_B64P-lb18eidctb' }
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
New-Item -ItemType Directory -Force -Path $Out | Out-Null
Set-Location -LiteralPath $Out
$source = Join-Path $repairRoot 'src\games\twattila'

# Compiles tests.cpp against the header in $Folder; returns the exe's exit code (its output in $Folder\last_run.txt).
function Invoke-KeptLightsTest([string]$Folder, [string[]]$Battle) {
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /W4 /WX /DNOMINMAX "/I$Folder" (Join-Path $PSScriptRoot 'tests.cpp') "/Fo$Folder\tests.obj" "/Fe:$Folder\kept_lights.exe" | Out-Host
  if ($LASTEXITCODE -ne 0) { throw "kept lights test compile failed ($Folder)" }
  Invoke-Fault (Split-Path -Leaf $Folder) { & "$Folder\kept_lights.exe" @Battle } -IsFault ($Folder -ne $good) | Out-File -Encoding utf8 -FilePath "$Folder\last_run.txt"
  return $LASTEXITCODE
}

$header = [IO.File]::ReadAllText((Join-Path $source 'kept_lights.hpp')).Replace("`r`n", "`n")
$header = $header.Replace('#include "./', '#include "' + ($source -replace '\\', '/') + '/')
$battle = @()
if ($Log -ne 'none') { $battle = @((Join-Path $PSScriptRoot 'cameras.txt'), $Log) }
$good = Join-Path $Out 'good'
New-Item -ItemType Directory -Force -Path $good | Out-Null
[IO.File]::WriteAllText("$good\kept_lights.hpp", $header)
$code = Invoke-KeptLightsTest $good $battle
Get-Content -LiteralPath "$good\last_run.txt"
if ($code -ne 0) { throw 'kept lights test failed' }

# One fault each: name, text (must be there exactly once), replacement.
$faults = @(
  @('none_kept', 'if (stands && outside(light)) kept_.push_back', 'if (stands && outside(light) && light[3] < 0.f) kept_.push_back'),
  @('kept_in_view_stays', ' || !outside(kept.light.light)) continue;', ') continue;'),
  @('middle_not_sphere', 'EDGE_SLACK * away - light[3]', 'EDGE_SLACK * away'),
  @('slack_by_depth', 'std::max({clip(0), clip(4), clip(12)})', 'clip(12)'),
  @('no_slack', 'EDGE_SLACK = 0.002f', 'EDGE_SLACK = 0.f'),
  @('slack_too_wide', 'EDGE_SLACK = 0.002f', 'EDGE_SLACK = 0.02f'),
  @('kept_for_ever', 'kept.seen + KEPT_FRAMES <= frame', 'frame == 0'),
  @('a_frame_too_long', 'kept.seen + KEPT_FRAMES <= frame', 'kept.seen + KEPT_FRAMES < frame'),
  @('no_clear_at_a_cut', "      drawn_.clear();`n      known_.clear();`n      kept_.clear();`n", ''),
  @('place_alone', ' || by.second > RT_LIGHT_MATCH_REACH * std::max(kept[3], light[3])', ''),
  @('one_place_one_light', '            && std::abs(light[3] - drawn[now].light[3]) <= RT_LIGHT_MATCH_REACH * std::max(light[3], drawn[now].light[3])) {', '            && true) {'),
  @('exact_reach_only', 'by.second > RT_LIGHT_MATCH_REACH * std::max(kept[3], light[3])', 'by.second > 0.f'),
  @('never_back', '        returned_[nearest] = 1;', '        returned_[nearest] = 0;'),
  @('two_for_one', 'returned_[index] != 0 || by.first', 'by.first'),
  @('carried_kept', 'const bool stands = known.steady >= MOVED_FRAMES;', 'const bool stands = known.steady <= MOVED_FRAMES;'),
  @('stands_too_soon', 'MOVED_FRAMES = 10', 'MOVED_FRAMES = 9'),
  @('stands_too_late', 'MOVED_FRAMES = 10', 'MOVED_FRAMES = 11'),
  @('edge_taken_for_a_move', 'if (!stands || !outside(light)) {', 'if (planes.size() == 6) {'),
  @('newest_go_first', 'std::ranges::greater{}', 'std::ranges::less{}'),
  @('no_room_check', 'kept_.resize(room);', 'kept_.reserve(room);'),
  @('left_side_missing', 'plane[part] = (axis == 2) ? along : (w + along);', 'plane[part] = (axis == 2) ? along : (w + w);'),
  @('top_side_missing', 'plane[part] = w - along;', 'plane[part] = (axis == 1) ? (w + w) : (w - along);'),
  @('bottom_side_missing', '(axis == 2) ? along : (w + along)', '(axis == 2) ? along : ((axis == 1) ? (w + w) : (w + along))'),
  @('age_from_now', '.seen = last_frame_,', '.seen = frame - 1,'),
  @('no_sleep', 'kept.unchanged < SLEEP_FRAMES && kept.seen', 'kept.seen'),
  @('sleeps_too_soon', 'SLEEP_FRAMES = 50', 'SLEEP_FRAMES = 49'),
  @('sleeps_too_late', 'SLEEP_FRAMES = 50', 'SLEEP_FRAMES = 51'),
  @('awake_when_back', '(kept_[nearest].light.light == light) ? kept_[nearest].unchanged : 0', '0'),
  @('a_fire_never_sleeps', '            now_known_[now] = {.stood = known.stood, .steady = std::min(known.steady + 1, MOVED_FRAMES), .unchanged = std::min(known.unchanged + 1, SLEEP_FRAMES)};', '            now_known_[now] = {.stood = known.stood, .steady = std::min(known.steady + 1, MOVED_FRAMES)};'),
  @('from_the_last_frame', 'if (Distance(known.stood, drawn[now].light) <=', 'if (Distance(light, drawn[now].light) <='),
  @('cut_not_looked_at', 'if (cut || picture_ == 0 || last_frame_ + 1 != frame)', 'if ((cut && frame == 0) || picture_ == 0 || last_frame_ + 1 != frame)'),
  @('gap_not_looked_at', 'if (cut || picture_ == 0 || last_frame_ + 1 != frame)', 'if (cut || picture_ == 0)'),
  @('an_older_view', 'return (view.frame == frame) ?', 'return (view.frame != frame + 1) ?'),
  @('not_traced_is_a_cut', '    if (!cut && !view) return;', ''),
  @('todays_view', '= ViewOf(fill.frame);', '= ViewOf(last_frame_);'),
  @('clear_keeps_the_list', "    kept_ = {};`n    picture_taken_ = 0;", '    picture_taken_ = 0;'),
  @('known_torch_takes_a_kept_one', "      if (is_new_[now] == 0) continue;`n", ''),
  @('first_not_nearest', 'nearest == kept_.size() || by < nearest_by', 'nearest == kept_.size()')
)
$missed = @()
foreach ($fault in $faults) {
  if ($header.Split(@($fault[1]), [StringSplitOptions]::None).Count -ne 2) { throw "fault $($fault[0]): its text is not there exactly once" }
  $folder = Join-Path $Out $fault[0]
  New-Item -ItemType Directory -Force -Path $folder | Out-Null
  [IO.File]::WriteAllText("$folder\kept_lights.hpp", $header.Replace($fault[1], $fault[2]))
  $code = Invoke-KeptLightsTest $folder @()
  $caught = @(Get-Content -LiteralPath "$folder\last_run.txt" | Where-Object { $_ -like 'FAIL *' })
  "fault $($fault[0]): $(if ($code -eq 1 -and $caught.Count -gt 0) { "caught by $($caught.Count) case(s), first: $($caught[0].Substring(6))" } else { $missed += $fault[0]; "NOT CAUGHT (exit $code)" })"
}
if ($missed.Count -gt 0) { throw "faults not caught: $($missed -join ', ')" }
'Kept lights test passed; every fault caught.'
exit 0  # the last planted fault ended its program with an error, as it must
