# The place table (tests.cpp, R-802 step W): its maker on the processor with one fault each in copies of rt_light_table.hpp,
# and Attila's 40 light shaders with its rule on the graphics card, under a shared ticket of tools\tw's GPU
# lock, then the helper's rt_lights, which writes the marker (dxc from bin). Every fault must be caught. amd64.
# -Before: src\games\twattila as it was before the rule (a folder; 'git archive' of the commit), the reference of "without the
# helper's answer nothing changes". -Out: the test program's folder. -Log: a renodx_light_records file ('' = night1's of 12-18;
# 'none' = without). -Step build (inside build_lock: everything but the card), then -Step run; without it both.
param([Parameter(Mandatory = $true)][string]$Before, [string]$Out = '', [string]$Log = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_fault_run.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($Out -eq '') { $Out = Join-Path (Join-Path $tools 'testbin\tw_light_table') (Split-Path -Leaf $repairRoot) }
if ($Log -eq '') { $Log = Join-Path $tools 'testbin\attila64_1124\ab_runs\20261218_033125_AB\1_B64P-lb18eidn1\renodx_light_records_1.bin' }
$twattila = Join-Path $repairRoot 'src\games\twattila'
New-Item -ItemType Directory -Force -Path $Out | Out-Null
Set-Location -LiteralPath $Out
$good = Join-Path $Out 'good'
$cache = Join-Path $Out 'shaders'

if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  # Compiles tests.cpp against the header in $Folder; returns the exit code of its processor part (output in last_run.txt).
  function Invoke-MakerTest([string]$Folder, [string[]]$Replay) {
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "/I$Folder" "/I$twattila" (Join-Path $PSScriptRoot 'tests.cpp') "/Fo$Folder\tests.obj" "/Fe:$Folder\light_table.exe" /link d3d11.lib d3d12.lib dxgi.lib dxguid.lib d3dcompiler.lib | Out-Host
    if ($LASTEXITCODE -ne 0) { throw "place table test compile failed ($Folder)" }
    Invoke-Fault (Split-Path -Leaf $Folder) { & "$Folder\light_table.exe" maker @Replay } -IsFault ($Folder -ne $good) | Out-File -Encoding utf8 -FilePath "$Folder\last_run.txt"
    return $LASTEXITCODE
  }
  $header = [IO.File]::ReadAllText((Join-Path $twattila 'rt_light_table.hpp')).Replace("`r`n", "`n")
  $header = $header.Replace('#include "./', '#include "' + ($twattila -replace '\\', '/') + '/')
  New-Item -ItemType Directory -Force -Path $good | Out-Null
  [IO.File]::WriteAllText("$good\rt_light_table.hpp", $header)
  $code = Invoke-MakerTest $good $(if ($Log -ne 'none') { @($Log) } else { @() })
  Get-Content -LiteralPath "$good\last_run.txt"
  if ($code -ne 0) { throw 'place table test failed (the maker)' }

  # One fault each: name, text (must be there exactly once), replacement.
  $faults = @(
    @('one_cell_only', 'corner < 8;', 'corner < 1;'),
    @('cells_cut_toward_zero', 'std::floor(metres)', 'std::trunc(metres)'),
    @('first_entry_off', 'buckets[bucket] = next;', 'buckets[bucket] = next + 1;'),
    @('last_entry_missing', 'buckets[bucket] += 1u << RT_LIGHT_TABLE_COUNT_SHIFT;', 'if (index + 1 < count) buckets[bucket] += 1u << RT_LIGHT_TABLE_COUNT_SHIFT;'),
    @('kept_too_far', 'MADE_AGAIN_DISTANCE = dlaa_helper::SHAKEN_LIGHT_DISTANCE', 'MADE_AGAIN_DISTANCE = 0.03f'),
    @('made_too_near', 'MADE_AGAIN_DISTANCE = dlaa_helper::SHAKEN_LIGHT_DISTANCE', 'MADE_AGAIN_DISTANCE = 0.01f'),
    @('made_for_a_reach', 'taken_[index] != 0 || ', 'taken_[index] != 0 || held[3] != light[3] || '),
    @('one_torch_for_two', 'taken_[index] != 0 || ', ''),
    @('by_the_order_alone', 'if (std::none_of(entries,', 'if (true || std::none_of(entries,'),
    @('number_not_looked_at', 'if (now_.size() != lights_.size()) return false;', 'if (now_.size() > lights_.size()) return false;'),
    @('from_the_last_frame', "    return true;`n  }`n`n  std::vector<uint32_t> words_;", "    lights_ = now_;`n    return true;`n  }`n`n  std::vector<uint32_t> words_;"),
    @('not_a_number', 'return std::abs(value) < 1.e5f;', 'return value < 1.e5f || value != value;'),
    @('height_not_looked_at', 'held[1] - light[1], ', '0.f, ')
  )
  $missed = @()
  foreach ($fault in $faults) {
    if ($header.Split(@($fault[1]), [StringSplitOptions]::None).Count -ne 2) { throw "fault $($fault[0]): its text is not there exactly once" }
    $folder = Join-Path $Out $fault[0]
    New-Item -ItemType Directory -Force -Path $folder | Out-Null
    [IO.File]::WriteAllText("$folder\rt_light_table.hpp", $header.Replace($fault[1], $fault[2]))
    $code = Invoke-MakerTest $folder @()
    $caught = @(Get-Content -LiteralPath "$folder\last_run.txt" | Where-Object { $_ -like 'FAIL *' })
    "fault $($fault[0]): $(if ($code -eq 1 -and $caught.Count -gt 0) { "caught by $($caught.Count) case(s), first: $($caught[0].Substring(6))" } else { $missed += $fault[0]; "NOT CAUGHT (exit $code)" })"
  }
  if ($missed.Count -gt 0) { throw "faults not caught: $($missed -join ', ')" }

  & "$good\light_table.exe" compile $twattila $Before $cache
  if ($LASTEXITCODE -ne 0) { throw 'place table test: the light shaders do not build' }
}
if ($Step -eq 'build') { return }
$callerWarp = $env:RENODX_TW_TEST_WARP
$env:RENODX_TW_TEST_WARP = $null
Import-Module (Join-Path $tools 'lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_light_table (GPU)' -Kind shared -NeedVramGb 1 -NeedRamGb 1 -SettleS 0
try {
  $test = Start-Process -FilePath "$good\light_table.exe" -ArgumentList @('card', "`"$cache`"") -NoNewWindow -PassThru -RedirectStandardOutput "$Out\last_run.txt"
  $null = $test.Handle
  $stopped = -not $test.WaitForExit(120000)
  if ($stopped) { $test.Kill() }
  Get-Content -LiteralPath "$Out\last_run.txt"
  if ($stopped) { throw 'place table test stopped after 2 minutes' }
  if ($test.ExitCode -ne 0) { throw 'place table test failed (the card)' }
  $test = Start-Process -FilePath "$good\light_table.exe" -ArgumentList @('helper', "`"$repairRoot`"", "`"$(Join-Path $repairRoot 'bin')`"", "`"$Out\helper`"") -NoNewWindow -PassThru -RedirectStandardOutput "$Out\last_run_helper.txt"
  $null = $test.Handle
  $stopped = -not $test.WaitForExit(180000)
  if ($stopped) { $test.Kill() }
  Get-Content -LiteralPath "$Out\last_run_helper.txt"
  if ($stopped) { throw 'place table test stopped after 3 minutes' }
  if ($test.ExitCode -ne 0) { throw 'place table test failed (the helper)' }
} finally {
  Exit-GpuLock -Record $record
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
