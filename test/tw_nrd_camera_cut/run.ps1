# NVIDIA's denoisers at a camera cut (R-701): the frame after one keeps no light of the frame before. A cut (RT_DI_RESET) restarts every
# NRD history in that frame, CLEAR_AND_RESTART as in NVIDIA's own programs [NV: dxvk-remix rtx_nrd_context.cpp:936; NRDSample.cpp:3481]
# (rt_d3d12.hpp `cut` -> denoisers_reset_frame_). A recording played by a recorder build of the helper, its last frame held 12 times:
#   n   torches in the paths' light for 11 frames, none in the 12th, no cut told
#   c   the same, the 12th a cut (RENODX_TW_PLAY_SEQUENCE's c)
#   cc  the same, the 11th and the 12th cuts: another history before the same cut
#   d   no torches in any frame, the 12th a cut: what c must show
# ReSTIR GI, the reflections' own reuse and Path-Traced Ambient are off (they keep over a cut what RTX Remix keeps too), SHaRC is on (a cut
# empties it). REBLUR is judged on the Light Bounce by its light, SIGMA (the sun) and REBLUR's occlusion by their bytes. read.py has the bars.
# -Helper / -Control: folders of a recorder build's renodx-tw-dlaa64.exe and its runtime DLLs (build.ps1 with RENODX_TW_RECORDER_BUILD=1; the
# control's also with RENODX_TW_CONTROL_DEFINES=CONTROL_CUT_KEEPS_HISTORY, the planted fault). -Take: a night recording with torches and a
# soft sun (complete.txt in it). -Agility: the folder of the Agility SDK's D3D12Core.dll, laid beside a helper without one: a take
# recorded with DXR 1.2 is refused on Windows' own D3D12 ("recorded on another device"). -Out: the plays' dumps; -Arm: these plays
# alone, e.g. test_c. Each play holds its own shared ticket of tools/tw's GPU lock when its module is there.
# NVIDIA room: none. It asks our wiring alone: does our word for a cut reach every history that NVIDIA's denoisers keep. Her rooms (RTXPT's
# RegressionTesting, vk_gltf_renderer, Khronos') are judged by their light and none is asked for a cut.
param([Parameter(Mandatory)][string]$Helper, [Parameter(Mandatory)][string]$Control, [Parameter(Mandatory)][string]$Take,
      [Parameter(Mandatory)][string]$Out, [string]$Agility = '', [string[]]$Arm = @())
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_stop_program.ps1')
if ($Agility -eq '') { $Agility = Join-Path $PSScriptRoot '..\..\build\downloads\agility\1.621.0\extracted\build\native\bin\x64' }
foreach ($folder in @($Helper, $Control)) {
  if (-not (Test-Path -LiteralPath (Join-Path $folder 'renodx-tw-dlaa64.exe'))) { throw "No renodx-tw-dlaa64.exe in $folder" }
  if (-not (Test-Path -LiteralPath (Join-Path $folder 'D3D12\D3D12Core.dll'))) {
    New-Item -ItemType Directory -Force (Join-Path $folder 'D3D12') | Out-Null
    Copy-Item -LiteralPath (Join-Path $Agility 'D3D12Core.dll') -Destination (Join-Path $folder 'D3D12')
  }
}
if (-not (Test-Path -LiteralPath (Join-Path $Take 'complete.txt'))) { throw "No complete recording at $Take" }
New-Item -ItemType Directory -Force $Out | Out-Null
# RT_PATH_TORCH_LIGHT in the steps: "<frames> <path set> <path clear> <ReSTIR set, clear> <scene set, clear> <bounce scale>".
$torches = '0x8000000'
$lit = Join-Path $Out 'steps_lit.txt'
$dark = Join-Path $Out 'steps_dark.txt'
[IO.File]::WriteAllLines($lit, @("11 $torches 0 0 0 0 0 2", "1 0 $torches 0 0 0 0 2"))
[IO.File]::WriteAllLines($dark, @("12 0 $torches 0 0 0 0 2"))
$words = @{
  RENODX_TW_PLAY_TRACE_FLAGS = '0x200002,0x104'      # RT_NRD, RT_AMBIENT_OCCLUSION; without RT_RECONSTRUCTED, RT_AMBIENT_QUARTER
  RENODX_TW_PLAY_PATH_FLAGS = '0x2100,0x1678'        # RT_PATH_NRD, _SHARC; without _REUSE, _RECONSTRUCTED, _AMBIENT, _SKY_APART, the reflections' _RAW, _REUSE, _OWN
  RENODX_TW_PLAY_DI_FLAGS = '0,0xFA'                 # no unified mode
  RENODX_TW_PLAY_RESTIR_FLAGS = '0,0x8014'           # nor its paths, nor ReSTIR PT's light
  RENODX_TW_PLAY_SCENE_FLAGS = '0,0x1080'            # not RT_SCENE_AO_HALF, RT_SCENE_RAY_REGENERATION: other denoisers
  RENODX_TW_PLAY_AMBIENT = '3,1'
  RENODX_TW_PLAY_HOLD_LAST = '1'
  RENODX_TW_PLAY_OUTPUTS = 'hash'
  RENODX_TW_PLAY_RAW = 'pictures'
  RENODX_TW_FENCE_WAIT_MS = '60000'                  # the plays share the card: a neighbour can hold it past the helper's own 5 s
}
$plays = [ordered]@{ n = @($lit, $null); c = @($lit, (',' * 11 + 'c')); cc = @($lit, (',' * 10 + 'c,c')); d = @($dark, (',' * 11 + 'c')) }
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$locked = Test-Path -LiteralPath $lockModule
if ($locked) { Import-Module $lockModule -Force }
try {
  foreach ($word in $words.GetEnumerator()) { [Environment]::SetEnvironmentVariable($word.Key, $word.Value) }
  foreach ($build in @(@('test', $Helper), @('control', $Control))) {
    foreach ($play in $plays.GetEnumerator()) {
      $name = "$($build[0])_$($play.Key)"
      if ($name -eq 'control_cc') { continue }  # the control needs no second history
      $dump = Join-Path $Out $name
      if ($Arm.Count -ne 0 -and $name -notin $Arm) {
        # read.py judges it too: a play of this helper, not of an older one.
        $kept = Get-Item -LiteralPath (Join-Path $dump 'complete.txt') -ErrorAction SilentlyContinue
        if (-not $kept -or $kept.LastWriteTime -lt (Get-Item -LiteralPath (Join-Path $build[1] 'renodx-tw-dlaa64.exe')).LastWriteTime) { throw "$name`: no play of this helper in $Out" }
        continue
      }
      if (Test-Path -LiteralPath $dump) { Remove-Item -LiteralPath $dump -Recurse -Force -Confirm:$false }
      New-Item -ItemType Directory -Force $dump | Out-Null
      [Environment]::SetEnvironmentVariable('RENODX_TW_PLAY_STEPS', $play.Value[0])
      [Environment]::SetEnvironmentVariable('RENODX_TW_PLAY_SEQUENCE', $play.Value[1])
      $record = if ($locked) { Enter-GpuLock -Script $PSCommandPath -Note 'tw_nrd_camera_cut (a play)' -Kind shared -SettleS 0 -NeedVramGb 14 -NeedRamGb 12 }
      try {
        $process = Start-Process -FilePath (Join-Path $build[1] 'renodx-tw-dlaa64.exe') -WorkingDirectory $build[1] -NoNewWindow -PassThru `
                                 -RedirectStandardOutput "$dump.txt" -RedirectStandardError "$dump.err.txt" -ArgumentList @('0', 'play', "`"$Take`"", "`"$dump`"", '--no-dred')
        $null = $process.Handle
        if (-not $process.WaitForExit(300000)) {
          Stop-CardProgram $process
          throw "$name`: the play ran past 300 s"
        }
        if ($process.ExitCode -ne 0 -or -not (Test-Path -LiteralPath (Join-Path $dump 'complete.txt'))) {
          $said = (Get-Content -LiteralPath (Join-Path $dump 'renodx-tw-play.log') -Tail 2 -ErrorAction SilentlyContinue) -join ' | '
          throw "$name`: the play failed (exit $($process.ExitCode)): $said"
        }
      } finally {
        if ($record) { Exit-GpuLock -Record $record }
      }
    }
  }
} finally {
  foreach ($word in @($words.Keys) + @('RENODX_TW_PLAY_STEPS', 'RENODX_TW_PLAY_SEQUENCE')) { [Environment]::SetEnvironmentVariable($word, $null) }
}
python -I -B (Join-Path $PSScriptRoot 'read.py') $Out
exit $LASTEXITCODE
