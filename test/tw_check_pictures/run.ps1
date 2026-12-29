# NVIDIA's own check pictures of a real scene (R-3741; read.py: the bars): her validation picture of the joined denoiser (R-2412) and its half raw
# picture, from recordings, without a game. Ray Reconstruction's inputs come from a game's own run: read.py rr <the folder RENODX_TW_TEST_RR_PICTURES names>.
# moving: two frames in a row of a camera that moves: the motion, the jitter, the depth. still: one frame held: the history, the half picture.
# Each planted wrong input (RENODX_TW_TEST_SIGMA_FAULT, or RENODX_TW_TEST_NRD_PAIR_ARM) must turn the count read.py names.
# -Helper: the folder of a recorder build's renodx-tw-dlaa64.exe with its runtime DLLs. -Out: the plays' folder; its dumps (about 2 GB a play) go
# once their PNGs stand. -Moving, -Still: recordings by night with torches; the moving one with at least half a pixel of motion on the ground.
# -NoLock: the caller holds the card's ticket. -SelfTest: read.py's own test alone, no card. 13 plays of about 40 s.
param([string]$Helper = '', [Parameter(Mandatory)][string]$Out, [switch]$NoLock, [switch]$SelfTest,
      [string]$Moving = 'D:\RenoDX_archive\recordings\a64_20261224_213341_AB\1_B64P-r42snight\frame_26863',
      [string]$Still = 'D:\RenoDX_archive\recordings\a64_20261224_213341_AB\1_B64P-r42snight\frame_29713')
$ErrorActionPreference = 'Stop'
$read = Join-Path $PSScriptRoot 'read.py'
New-Item -ItemType Directory -Force $Out | Out-Null
$global:LASTEXITCODE = 0
if ($SelfTest) {
  python -I -B -X utf8 $read self-test (Join-Path $Out 'self_test')
  exit $LASTEXITCODE
}
if (-not (Test-Path -LiteralPath (Join-Path $Helper 'renodx-tw-dlaa64.exe'))) { throw "No renodx-tw-dlaa64.exe in $Helper" }
foreach ($take in $Moving, $Still) { if (-not (Test-Path -LiteralPath (Join-Path $take 'complete.txt'))) { throw "No complete recording at $take" } }

# Unified's first step: the torches' light and the paths' in one denoiser, Ray Reconstruction off, ReSTIR PT for NRD.
$common = @{ RENODX_TW_PLAY_LIFT = '94'; RENODX_TW_PLAY_TRACE_FLAGS = '0x20000,0x102'; RENODX_TW_PLAY_RESTIR_FLAGS = '4,3'; RENODX_TW_PLAY_PATH_FLAGS = '0x2051,0xC0C03020'
             RENODX_TW_PLAY_DI_FLAGS = '6146,8'; RENODX_TW_PLAY_BOUNCE_SCALE = '1'; RENODX_TW_PLAY_FRAME_OFFSET = '0'; RENODX_TW_PLAY_JITTER = '1'
             RENODX_TW_PLAY_NRD_INPUTS = '1'; RENODX_TW_PLAY_OUTPUTS = 'hash'; RENODX_TW_PLAY_RAW = 'all_but_trace' }
$held = 60
$hold = @{ RENODX_TW_PLAY_HOLD = "$held"; RENODX_TW_PLAY_HOLD_LAST = '1' }
$plays = @(
  , @('moving', $Moving, @{})
  , @('moving_pair_motion_sign', $Moving, @{ RENODX_TW_TEST_SIGMA_FAULT = 'pair_motion_sign' })
  , @('moving_pair_matrix_jitter', $Moving, @{ RENODX_TW_TEST_SIGMA_FAULT = 'pair_matrix_jitter' })
  , @('moving_pair_depth_unit', $Moving, @{ RENODX_TW_TEST_SIGMA_FAULT = 'pair_depth_unit' })
  , @('moving_pair_no_guides', $Moving, @{ RENODX_TW_TEST_SIGMA_FAULT = 'pair_no_guides' })
  , @('still', $Still, $hold)
  , @('still_raw', $Still, ($hold + @{ RENODX_TW_PLAY_NRD_PASSTHROUGH = '1' }))
  , @('still_half', $Still, ($hold + @{ RENODX_TW_PLAY_NRD_PASSTHROUGH = '0.5' }))
  , @('still_half_not_denoised', $Still, ($hold + @{ RENODX_TW_PLAY_NRD_PASSTHROUGH = '0.5'; RENODX_TW_TEST_NRD_PAIR_ARM = '7' }))
  , @('still_half_pair_no_history', $Still, ($hold + @{ RENODX_TW_PLAY_NRD_PASSTHROUGH = '0.5'; RENODX_TW_TEST_SIGMA_FAULT = 'pair_no_history' }))
  , @('still_pair_hit_metres', $Still, ($hold + @{ RENODX_TW_TEST_SIGMA_FAULT = 'pair_hit_metres' })))

$bad = @()
function Get-Verdict([string]$What, [string[]]$Words, [string]$MustFail = '') {
  $said = @(python -I -B -X utf8 $read @Words)
  $code = $LASTEXITCODE
  "== $What"
  $said | ForEach-Object { "$_" }
  $red = @($said | Where-Object { "$_".StartsWith('FAIL') })
  if ($MustFail -eq '') {
    if ($code -ne 0) { $script:bad += "$What`: $($red -join '; ')" }
  } elseif (-not @($red | Where-Object { "$_".StartsWith("FAIL $MustFail") }).Count) {
    $script:bad += "$What`: the planted fault is not seen ($MustFail)"
  }
}
function Remove-Dump([string[]]$Names) {
  foreach ($name in $Names) { Get-ChildItem -LiteralPath (Join-Path $Out $name) -Filter 'output_*.bin' -ErrorAction SilentlyContinue | Remove-Item -Force -Confirm:$false }
}

. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$record = Enter-CardTicket "tw_check_pictures ($($plays.Count) plays, about 9 min)" 20 18 -NoLock:$NoLock
try {
  foreach ($play in $plays) {
    $name, $take, $words = $play
    $dump = Join-Path $Out $name
    if (Test-Path -LiteralPath $dump) { Remove-Item -LiteralPath $dump -Recurse -Force -Confirm:$false }
    New-Item -ItemType Directory -Force $dump | Out-Null
    $all = $common + $words
    foreach ($word in $all.GetEnumerator()) { [Environment]::SetEnvironmentVariable($word.Key, $word.Value) }
    $clock = [Diagnostics.Stopwatch]::StartNew()
    try {
      $process = Start-Process -FilePath (Join-Path $Helper 'renodx-tw-dlaa64.exe') -WorkingDirectory $Helper -NoNewWindow -PassThru -RedirectStandardOutput "$dump\out.txt" `
                               -RedirectStandardError "$dump\err.txt" -ArgumentList @('0', 'play', $take, $dump, '--no-dred')
      $null = $process.Handle
      if (-not $process.WaitForExit(240000)) {
        $process.Kill()
        throw "${name}: the play ran past 240 s"
      }
    } finally {
      foreach ($word in $all.Keys) { [Environment]::SetEnvironmentVariable($word, $null) }
    }
    "${name}: exit $($process.ExitCode), $([math]::Round($clock.Elapsed.TotalSeconds, 1)) s"
    if ($process.ExitCode -ne 0 -or -not (Test-Path -LiteralPath (Join-Path $dump 'complete.txt'))) {
      Get-Content -LiteralPath (Join-Path $dump 'renodx-tw-play.log') -Tail 3 -ErrorAction SilentlyContinue
      throw "${name}: the play failed"
    }
    $log = Get-Content -LiteralPath (Join-Path $dump 'renodx-tw-play.log') -Raw
    if ($log -notmatch 'NRD pair at frame \d+: torches \+ paths\.') { throw "${name}: the joined denoiser did not get both lights" }
    if ($take -eq $Still) {
      # A history of 24 frames and more, on ReSTIR PT's own light.
      $last = [int]((Get-ChildItem -LiteralPath $dump -Filter 'output_*_bounce.bin' | Select-Object -First 1).Name -split '_')[1]
      $starts = [int](@([regex]::Matches($log, 'NRD pair at frame (\d+): its history starts') | ForEach-Object { [int]$_.Groups[1].Value }) | Measure-Object -Maximum).Maximum
      if ($name -notlike '*pair_no_history' -and $last - $starts -lt 24) { $bad += "${name}: its history starts at $starts, $($last - $starts) frames before the last" }
      $on = [regex]::Match($log, 'ReSTIR PT at frame (\d+): on: ')
      if (-not $on.Success) { $bad += "${name}: ReSTIR PT never came on" }
      "${name}: ReSTIR PT on at $($on.Groups[1].Value), the history's last start at $starts, the last frame $last"
    }
    switch -Regex ($name) {
      '^moving$' { Get-Verdict $name nrd, $dump, $take }
      '^still$' { Get-Verdict $name nrd, $dump, $take, '--still', '--keep' }
      '^moving_|^still_pair' {
        # Its own rows are not asked, only that its numbers show the fault.
        $null = @(python -I -B -X utf8 $read nrd $dump $take)
        $fault = $all.RENODX_TW_TEST_SIGMA_FAULT
        Get-Verdict $name planted, $fault, (Join-Path $Out ($name -replace '_pair.*')), $dump
      }
      '^still_half$' { Get-Verdict $name half, $dump, (Join-Path $Out 'still_raw'), (Join-Path $Out 'still') }
      '^still_half_not_denoised$' { Get-Verdict $name half, $dump, (Join-Path $Out 'still_raw'), (Join-Path $Out 'still') 'grain_matte'; Remove-Dump $name }
      '^still_half_pair_no_history$' {
        Get-Verdict "$name, the picture" nrd, $dump, $take, '--still', '--keep' 'there'
        # Not the grain: without a history her blur alone cleans as well. Its light is another one than the denoised play's.
        Get-Verdict "$name, the halves" half, $dump, (Join-Path $Out 'still_raw'), (Join-Path $Out 'still') 'half_shine_right'
        Remove-Dump $name, 'still', 'still_raw', 'still_half'
      }
    }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
if ($bad.Count) {
  $bad | ForEach-Object { "RED $_" }
  "CHECK PICTURES: FAIL, $($bad.Count)"
  exit 1
}
'CHECK PICTURES: PASS, every planted fault seen'
exit 0
