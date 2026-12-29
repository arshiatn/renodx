# The shine, mirrors and water in ReSTIR PT's paths through the helper's own host code (R-2060; read.py: the bars): the words the add-on's
# bounce request brings (test\tw_unified_paths T28 looks at them where they are made) asked of a real scene, a night with torches, with one
# F0 and the sky of a file planted, as no recording holds them.
# shared: they run (D3D12's debug layer on). no_cube: the request without the cube's size and count. no_bit: without RT_REFLECTION_LOBE_GUIDE.
# on_* and off_*: the row Reflections in Path Tracing moved while playing: the shine comes in, or goes, in the last held frame, the one that is kept.
# _moved as it ships; _cut with a camera cut told in that frame, which throws ReSTIR PT's history away whatever else is asked; _kept with the
# planted fault RENODX_TW_TEST_PT_KEEP_SHINE.
# -Helper: the folder of a recorder build's renodx-tw-dlaa64.exe with its runtime DLLs. -Take: a recording with reflections, without F0 and cube of its
# own. -Out: the plays' folder, emptied of their pictures after a PASS. One shared ticket of tools\tw's GPU lock, 9 plays of about 25 s.
param([Parameter(Mandatory)][string]$Helper, [Parameter(Mandatory)][string]$Out, [string]$Take = 'D:\Dev\tw_recordings\night1_battle\frame_1178', [string]$Only = '.')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_stop_program.ps1')
if (-not (Test-Path -LiteralPath (Join-Path $Helper 'renodx-tw-dlaa64.exe'))) { throw "No renodx-tw-dlaa64.exe in $Helper" }
if (-not (Test-Path -LiteralPath (Join-Path $Take 'complete.txt'))) { throw "No complete recording at $Take" }
New-Item -ItemType Directory -Force $Out | Out-Null
$cube = Join-Path $Out 'cube.bin'
python -I -B (Join-Path $PSScriptRoot 'read.py') --cube $cube

# The unified mode with Ray Reconstruction (RT_DI_UNIFIED, _RR; RT_RESTIR_UNIFIED), every pixel, no end to the rays; the whole reflections raw for Ray
# Reconstruction on NVIDIA's lobe, no reservoirs of their own.
$common = @{ RENODX_TW_PLAY_LIFT = '41'; RENODX_TW_PLAY_TRACE_FLAGS = '131328,2'; RENODX_TW_PLAY_DI_FLAGS = '10'; RENODX_TW_PLAY_RESTIR_FLAGS = '4,3843'
             RENODX_TW_PLAY_PATH_FLAGS = '0x4079,0xC0C03600'; RENODX_TW_PLAY_BOUNCE_SCALE = '1'; RENODX_TW_PLAY_BOUNCE_RANGE = '1000'; RENODX_TW_PLAY_JITTER = '1'
             RENODX_TW_PLAY_HOLD = '13'; RENODX_TW_PLAY_HOLD_LAST = '1'; RENODX_TW_PLAY_OUTPUTS = 'hash'; RENODX_TW_PLAY_RAW = 'pictures'
             RENODX_TW_PLAY_ENVIRONMENT = $cube; RENODX_TW_PLAY_SPECULAR_F0 = '186'
             RENODX_TW_PLAY_REFLECTION_FLAGS = '4880' }  # RT_SHINE_IN_PATHS, RT_REFLECTION_MATERIAL and the reflections request's own RT_REFLECTION_WHOLE
$cut = ',,,,,,,,,,,,c'                                   # the 13th held frame
$on = '6,14'                                             # the shine there in frames 0 to 5, so that its kernels are made, and again in the last, 14
$off = '14,15'
$plays = @(
  , @('shared', @{ RENODX_TW_D3D12_DEBUG = '1' })
  , @('no_cube', @{ RENODX_TW_PLAY_ENVIRONMENT_OFF = '0,1000' })
  , @('no_bit', @{ RENODX_TW_PLAY_REFLECTION_FLAGS = '4624,256' })
  , @('on_moved', @{ RENODX_TW_PLAY_ENVIRONMENT_OFF = $on })
  , @('on_cut', @{ RENODX_TW_PLAY_ENVIRONMENT_OFF = $on; RENODX_TW_PLAY_SEQUENCE = $cut })
  , @('on_kept', @{ RENODX_TW_PLAY_ENVIRONMENT_OFF = $on; RENODX_TW_TEST_PT_KEEP_SHINE = '1' })
  , @('off_moved', @{ RENODX_TW_PLAY_ENVIRONMENT_OFF = $off })
  , @('off_cut', @{ RENODX_TW_PLAY_ENVIRONMENT_OFF = $off; RENODX_TW_PLAY_SEQUENCE = $cut })
  , @('off_kept', @{ RENODX_TW_PLAY_ENVIRONMENT_OFF = $off; RENODX_TW_TEST_PT_KEEP_SHINE = '1' }))

$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_shine_play (9 plays, about 4 min)' -Kind shared -SettleS 0 -NeedVramGb 17 -NeedRamGb 16
}
try {
  foreach ($play in $plays | Where-Object { $_[0] -match $Only }) {
    $name, $words = $play
    $dump = Join-Path $Out $name
    if (Test-Path -LiteralPath $dump) { Remove-Item -LiteralPath $dump -Recurse -Force -Confirm:$false }
    New-Item -ItemType Directory -Force $dump | Out-Null
    $all = $common.Clone()
    foreach ($word in $words.GetEnumerator()) { $all[$word.Key] = $word.Value }
    foreach ($word in $all.GetEnumerator()) { [Environment]::SetEnvironmentVariable($word.Key, $word.Value) }
    $clock = [Diagnostics.Stopwatch]::StartNew()
    try {
      $process = Start-Process -FilePath (Join-Path $Helper 'renodx-tw-dlaa64.exe') -WorkingDirectory $Helper -NoNewWindow -PassThru -RedirectStandardOutput "$dump\out.txt" `
                               -RedirectStandardError "$dump\err.txt" -ArgumentList @('0', 'play', $Take, $dump, '--no-dred')
      $null = $process.Handle
      if (-not $process.WaitForExit(210000)) {
        Stop-CardProgram $process
        throw "${name}: the play ran past 210 s"
      }
    } finally {
      foreach ($word in $all.Keys) { [Environment]::SetEnvironmentVariable($word, $null) }
    }
    "${name}: exit $($process.ExitCode), $([math]::Round($clock.Elapsed.TotalSeconds, 1)) s"
    if ($process.ExitCode -ne 0 -or -not (Test-Path -LiteralPath (Join-Path $dump 'complete.txt'))) {
      Get-Content -LiteralPath (Join-Path $dump 'renodx-tw-play.log') -Tail 3 -ErrorAction SilentlyContinue
      throw "${name}: the play failed"
    }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
python -I -B (Join-Path $PSScriptRoot 'read.py') $Out
$code = $LASTEXITCODE
if ($code -eq 0) { $plays | ForEach-Object { Get-ChildItem -LiteralPath (Join-Path $Out $_[0]) -Filter '*.bin' -ErrorAction SilentlyContinue | Remove-Item -Force -Confirm:$false } }
exit $code
