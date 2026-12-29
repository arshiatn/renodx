param(
  # A folder with build.ps1's renodx-tw-dlaa64.exe and its runtime DLLs (frame generation's too): the test runs there.
  [Parameter(Mandatory)][string]$RealHelper,
  # One line a run: the program's words, then optionally '|NAME=value;NAME=value' for its environment. None: every case.
  [string[]]$Rows = @(),
  # The program's folder (the built one, or an own copy of it: two trees' runs must not share one).
  [string]$Build = '',
  [double]$NeedVramGb = 4,
  [double]$NeedRamGb = 4,
  [switch]$BuildOnly,
  [switch]$RunOnly,
  # The caller holds the card (an exclusive ticket, for the times).
  [switch]$NoLock
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Build -eq '') { $Build = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_battle_start') (Split-Path -Leaf $root) }
New-Item -ItemType Directory -Force -Path $Build | Out-Null
$exe = Join-Path $Build 'battle_start.exe'
if (-not $RunOnly) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Push-Location $Build
  try {
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' '--target=x86_64-pc-windows-msvc' /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $root /I "$root\external\reshade" /I "$root\external\frozen\include" /I "$root\external\Detours\include" /I "$root\external\gtl\include" "$PSScriptRoot\tests.cpp" "/Fe:$exe" /link /OPT:REF /OPT:ICF user32.lib d3d11.lib d3d12.lib dxgi.lib
    if ($LASTEXITCODE -ne 0) { throw 'tw_battle_start compile failed' }
  } finally { Pop-Location }
}
if ($BuildOnly) { return }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
if ($Rows.Count -eq 0) {
  $Rows = @('case=nothing', 'case=hold', 'case=change', 'case=reconstruction_stays', 'case=switched_in_battle',
    'case=reconstruction_freed|RENODX_TW_TEST_FREE_RECONSTRUCTION=1', 'case=killed', 'case=restarted', 'case=change_after_battle', 'case=change_and_back',
    'case=change_in_battle', 'case=exchange', 'case=exchange_generation', 'case=exchange_feature', 'case=exchange_refused', 'case=refused_for_good', 'case=start_refused', 'case=no_size', 'case=reconstruction_alone',
    'case=reconstruction_refused|RENODX_TW_TEST_RR_CREATE_FAILS_WIDTH=960', 'case=reconstruction_refused|RENODX_TW_TEST_RR_CREATE_FAILS_WIDTH=-1',
    'case=evaluation_fails', 'case=exchange_upscaler', 'case=exchange_pictures', 'case=exchange_pictures_fsr', 'case=exchange_pictures_xess', 'case=switched_away|RENODX_TW_TEST_WARM_DELAY_MS=4000', 'case=never_ends|RENODX_TW_TEST_WARM_DELAY_MS=30000',
    'case=held_request|RENODX_TW_TEST_WARM_DELAY_MS=40000', 'case=held_slow_gpu|RENODX_TW_TEST_WARM_DELAY_MS=40000',
    'case=rays_turned_off|RENODX_TW_TEST_SCENE_MAKING_DELAY_MS=8000', 'case=never_ends_off|RENODX_TW_TEST_WARM_DELAY_MS=30000',
    'case=slow_start_time|RENODX_TW_TEST_WARM_DELAY_MS=30000',
    'case=unload', 'case=low_memory|RENODX_TW_TEST_FREE_COMMIT_GB=3', 'case=low_memory_ends|RENODX_TW_TEST_FREE_COMMIT_GB=3 15', 'case=untold',
    'case=changed_while_warming|RENODX_TW_TEST_WARM_DELAY_MS=3000', 'case=making_taken|RENODX_TW_TEST_SCENE_MAKING_DELAY_MS=6000',
    'case=rays_late|RENODX_TW_TEST_SCENE_MAKING_DELAY_MS=8000', 'case=generation_beside_rays|RENODX_TW_TEST_SCENE_MAKING_DELAY_MS=8000',
    'case=hit_textures_open', 'case=cold_battle', 'case=all_in_battle', 'case=refused_battle|RENODX_TW_TEST_SCENE_REFUSED=3;RENODX_TW_TEST_SCENE_MAKING_DELAY_MS=300', 'case=refused_battle|RENODX_TW_TEST_SCENE_REFUSED=1',
    'case=refused_upscaler|RENODX_TW_TEST_UPSCALER_REFUSED=1;RENODX_TW_TEST_SCENE_REFUSED=1;RENODX_TW_TEST_SCENE_MAKING_DELAY_MS=1',
    'case=no_room_once|RENODX_TW_TEST_START_NO_ROOM=1', 'case=no_room|RENODX_TW_TEST_START_NO_ROOM=9',
    'case=open_refused|RENODX_TW_TEST_OPEN_REFUSED=2', 'case=open_refused|RENODX_TW_TEST_OPEN_REFUSED=7', 'case=open_refused_other|RENODX_TW_TEST_OPEN_REFUSED=-2',
    'case=other_card|RENODX_TW_FAKE_VENDOR=1002;RENODX_TW_TEST_SCENE_MAKING_DELAY_MS=1',
    'case=other_card|RENODX_TW_TEST_SCENE_REFUSED=-1;RENODX_TW_TEST_SCENE_MAKING_DELAY_MS=1',
    'case=exchange_smoke', 'case=generation', 'case=generation_loss|RENODX_TW_TEST_DEVICE_REMOVAL=20',
    'case=losses_kept|RENODX_TW_TEST_REMOVAL=5;RENODX_TW_TEST_DEVICE_REMOVAL=20')
}
$folder = (Resolve-Path -LiteralPath $RealHelper).Path
# Not again where this very program stands already, and tried again for 30 s: the row before can still have it open.
& robocopy (Split-Path $exe) $folder (Split-Path -Leaf $exe) /R:30 /W:1 /NFL /NDL /NJH /NJS /NP | Out-Null
if ($LASTEXITCODE -ge 8) { throw "battle_start.exe could not be copied to $folder ($LASTEXITCODE)" }
$failed = @()
$record = Enter-CardTicket 'tw_battle_start' $NeedVramGb $NeedRamGb -NoLock:$NoLock
try {
  $log = Join-Path $folder 'renodx-tw-dlaa64.log'
  foreach ($row in $Rows) {
    # A case counts its own helper's lines: not the last row's.
    if (Test-Path -LiteralPath $log) { Remove-Item -LiteralPath $log -Force }
    $words, $variables = $row -split '\|', 2
    $variables = @("$variables" -split ';' | Where-Object { $_ })
    # Enough commit left, whatever else this PC runs: low memory is `low_memory`'s own case.
    $env:RENODX_TW_TEST_FREE_COMMIT_GB = '64'
    foreach ($variable in $variables) { $name, $value = $variable -split '=', 2; Set-Item "Env:$name" $value }
    try { Invoke-OnCard (Join-Path $folder 'battle_start.exe') ($words -split ' ') -Minutes $(if ($words -match 'cold_|all_in_battle|exchange_pictures|exchange_upscaler|losses_kept') { 17 } else { 8 }) -NoLock } catch { "$_"; $global:LASTEXITCODE = 1 } finally {
      foreach ($variable in $variables) { Remove-Item "Env:$(($variable -split '=', 2)[0])" }
      $env:RENODX_TW_TEST_FREE_COMMIT_GB = $null
    }
    if ($LASTEXITCODE -ne 0) { $failed += $row }
    if (Test-Path -LiteralPath $log) {
      # A failed row's helper ends after its game: its log and the card are its own until then.
      for ($wait = 0; $wait -lt 100; $wait++) {
        try { [IO.File]::Open($log, 'Open', 'ReadWrite', 'None').Close(); break } catch { Start-Sleep -Milliseconds 200 }
      }
      Copy-Item -LiteralPath $log -Destination (Join-Path $folder ("log_{0:D2}_{1}.txt" -f [array]::IndexOf($Rows, $row), ($words -replace '[^\w]+', '_'))) -Force
    }
  }
} finally { if ($record) { Exit-GpuLock -Record $record } }
if ($failed.Count) { throw "FAILED: $($failed -join '; ')" }
"tw_battle_start: $($Rows.Count) row(s) passed"
