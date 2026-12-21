# The reflections' form toggle (R-2322 Y3, made a committed test in Y16): a request that turns RT_REFLECTION_WHOLE's
# environment on restarts REBLUR's history of the light (rt_d3d12.hpp `form_reset`, given to both Run calls). A recording
# played by a recorder build of the helper under REBLUR (RT_PATH_NRD) with the game's environment planted
# (RENODX_TW_PLAY_ENVIRONMENT) and Specular Occlusion asked (RT_SPECULAR_OCCLUSION: pixels rougher than the traced ones are
# the occlusion's), the cube taken out in frames 0-9 (T) or 5-9 (U) and back from 10, each play held at frame 13
# (RENODX_TW_PLAY_HOLD) with its pictures dumped. read.py: at frame 13 T and U alike in both signals (a restart at 10 leaves
# only what both frames 10-13 made), the occlusion not uniform; CONTROL: a helper built with CONTROL_REFLECT_FORM_NO_RESET
# (no restart) must show U's five frames of the whole light (U / T away from 1). The occlusion's REBLUR runs only with the
# cube, so it skipped frames 0-9 or 5-9, and the helper's NRD wrapper (nrd_d3d12.hpp:224, :262-263; NRD has no such rule)
# restarts it at 10 in both builds:
# the test proves the light's restart; the occlusion's own (a history kept across a gap) is a later row after W5.
# -Helper / -Control: folders of a recorder build's renodx-tw-dlaa64.exe (build.ps1 with RENODX_TW_RECORDER_BUILD=1; the
# control's also with RENODX_TW_CONTROL_DEFINES=CONTROL_REFLECT_FORM_NO_RESET) and its runtime DLLs. -Take: a recording
# (complete.txt in it) whose add-on asks reflections and whose roughness guide has pixels past the traced ones (the
# occlusion's: D:\Dev\tw_recordings\sea1_low\frame_1131; night1s0's every pixel is traced, its occlusion 1). -Cube: six RGBA16F faces (RENODX_TW_PLAY_ENVIRONMENT's file). -Out: the
# plays' dumps. Each play holds a shared ticket of tools/tw's GPU lock when its module is there.
param([Parameter(Mandatory)][string]$Helper, [Parameter(Mandatory)][string]$Control, [Parameter(Mandatory)][string]$Take,
      [Parameter(Mandatory)][string]$Cube, [Parameter(Mandatory)][string]$Out)
$ErrorActionPreference = 'Stop'
foreach ($folder in @($Helper, $Control)) {
  if (-not (Test-Path -LiteralPath (Join-Path $folder 'renodx-tw-dlaa64.exe'))) { throw "No renodx-tw-dlaa64.exe in $folder" }
}
if (-not (Test-Path -LiteralPath (Join-Path $Take 'complete.txt'))) { throw "No complete recording at $Take" }
New-Item -ItemType Directory -Force $Out | Out-Null
$words = @{ RENODX_TW_PLAY_ENVIRONMENT = $Cube; RENODX_TW_PLAY_REFLECTION_FLAGS = '512'; RENODX_TW_PLAY_PATH_FLAGS = '8196,1032';
            RENODX_TW_PLAY_HOLD = '13'; RENODX_TW_PLAY_HOLD_LAST = '1'; RENODX_TW_PLAY_RAW = 'pictures'; RENODX_TW_PLAY_OUTPUTS = 'hash' }
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_reflect_form_toggle (plays)' -Kind shared -SettleS 0
}
try {
  foreach ($arm in @(@('test', $Helper), @('control', $Control))) {
    foreach ($off in @(@('T', '0,10'), @('U', '5,10'))) {
      $dump = Join-Path $Out "$($arm[0])_$($off[0])"
      if (Test-Path -LiteralPath $dump) { Remove-Item -LiteralPath $dump -Recurse -Force -Confirm:$false }
      New-Item -ItemType Directory -Force $dump | Out-Null
      foreach ($word in $words.GetEnumerator()) { [Environment]::SetEnvironmentVariable($word.Key, $word.Value) }
      $env:RENODX_TW_PLAY_ENVIRONMENT_OFF = $off[1]
      $play = Start-Process -FilePath (Join-Path $arm[1] 'renodx-tw-dlaa64.exe') -WorkingDirectory $arm[1] -NoNewWindow -PassThru `
                            -RedirectStandardOutput "$dump.txt" -RedirectStandardError "$dump.err.txt" -ArgumentList @('0', 'play', $Take, $dump, '--no-dred')
      $null = $play.Handle
      if (-not $play.WaitForExit(210000)) {
        $play.Kill()
        throw "$($arm[0]) $($off[0]): the play ran past 210 s"
      }
      if ($play.ExitCode -ne 0 -or -not (Test-Path -LiteralPath (Join-Path $dump 'complete.txt'))) { throw "$($arm[0]) $($off[0]): the play failed (exit $($play.ExitCode))" }
    }
  }
} finally {
  foreach ($word in $words.Keys + @('RENODX_TW_PLAY_ENVIRONMENT_OFF')) { [Environment]::SetEnvironmentVariable($word, $null) }
  if ($record) { Exit-GpuLock -Record $record }
}
python -I -B (Join-Path $PSScriptRoot 'read.py') $Out
exit $LASTEXITCODE
