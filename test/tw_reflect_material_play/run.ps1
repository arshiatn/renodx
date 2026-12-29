# NVIDIA's material on the reflections' light through the helper's own host code (R-2757, R-2815; read.py: the bars). The other
# tests bind each shader's inputs themselves; here the helper plays a recording with the switches of an add-on that sends the cube, the
# F0 and RT_REFLECTION_MATERIAL: a sky of 21 / 16 and one F0 everywhere (the light in the recording's own scene), by each route: Ray Reconstruction's
# raw samples, NRD, NRD as a passthrough (its own switch, RENODX_TW_PLAY_NRD_PASSTHROUGH), the helper's own filter, and AMD's pack and
# finish round test\tw_ray_regeneration's stand-in (no AMD card here).
# Each at F0 0.04 (its byte 59, with D3D12's debug layer), 0.5 (186) and without the material; then the row moved while playing under NRD
# (RENODX_TW_PLAY_MATERIAL_OFF) beside a play whose cube only came then (its history begins there: tw_reflect_form_toggle).
# -Helper: the folder of a recorder build's renodx-tw-dlaa64.exe with its runtime DLLs. -Mock: tw_ray_regeneration's -Out after -Step build (its
# stand-in goes into a copy of that folder). -FinishControl / -ResetControl: the helper built with RENODX_TW_CONTROL_DEFINES at
# CONTROL_REFLECT_FINISH_NO_F0 / CONTROL_REFLECT_FORM_NO_RESET. -Take: a recording with reflections and rough surfaces, without F0 and
# cube of its own. Not seen here: which camera and which normal the finish takes (the picture stands still, nothing is planted there), and an F0
# missing at both ends of NRD (divided and multiplied by the same number). -Out: the plays' folder, emptied of them after a PASS. One shared ticket of tools\tw's GPU lock, 19 plays of about 12 s.
param([Parameter(Mandatory)][string]$Helper, [Parameter(Mandatory)][string]$Mock, [Parameter(Mandatory)][string]$FinishControl,
      [Parameter(Mandatory)][string]$ResetControl, [Parameter(Mandatory)][string]$Out, [string]$Take = 'D:\Dev\tw_recordings\sea1_low\frame_1131', [string]$Only = '.')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_stop_program.ps1')
foreach ($folder in $Helper, $FinishControl, $ResetControl) {
  if (-not (Test-Path -LiteralPath (Join-Path $folder 'renodx-tw-dlaa64.exe'))) { throw "No renodx-tw-dlaa64.exe in $folder" }
}
if (-not (Test-Path -LiteralPath (Join-Path $Take 'complete.txt'))) { throw "No complete recording at $Take" }
New-Item -ItemType Directory -Force $Out | Out-Null
$cube = Join-Path $Out 'cube.bin'
python -I -B (Join-Path $PSScriptRoot 'read.py') --cube $cube
# The stand-in beside a copy of the helper: AMD's loader by name, and the empty file the helper looks for.
$amd = Join-Path $Out 'amd'
New-Item -ItemType Directory -Force "$amd\D3D12" | Out-Null
Get-ChildItem -LiteralPath $Helper -File | Where-Object { $_.Extension -in '.exe', '.dll' -and $_.Name -notlike 'amd_fidelityfx_loader*' -and $_.Name -notlike 'amd_fidelityfx_denoiser*' } |
    ForEach-Object { Copy-Item -LiteralPath $_.FullName -Destination $amd -Force }
Copy-Item "$Helper\D3D12\*.dll" "$amd\D3D12" -Force
foreach ($name in 'amd_fidelityfx_loader_dx12.dll', 'amd_fidelityfx_denoiser_dx12.dll') { Copy-Item -LiteralPath (Join-Path $Mock $name) -Destination $amd -Force }

$common = @{ RENODX_TW_PLAY_LIFT = '41'; RENODX_TW_PLAY_RENDER_SCALE = '0.25'; RENODX_TW_PLAY_TRACE_FLAGS = '2097155,16777476'; RENODX_TW_PLAY_DI_FLAGS = '0,4294967295';
             RENODX_TW_PLAY_RESTIR_FLAGS = '0,4'; RENODX_TW_PLAY_JITTER = '1'; RENODX_TW_PLAY_HOLD = '160'; RENODX_TW_PLAY_HOLD_LAST = '1'; RENODX_TW_PLAY_OUTPUTS = 'hash';
             RENODX_TW_PLAY_RAW = 'pictures'; RENODX_TW_PLAY_ENVIRONMENT = $cube; RENODX_TW_PLAY_SPECULAR_ALBEDO = '128' }
$material = '4864'         # RT_REFLECTION_LOBE_GUIDE, _WHOLE, _MATERIAL
$without = '768,4096'
# RT_REFLECTIONS and RT_REFLECTIONS_SQUARED_LOBE, then RT_REFLECTIONS_RAW or RT_PATH_NRD; no occlusion, reuse or history of their own.
$routes = @{ raw = '16394,9764'; nrd = '24578,1580'; pass = '24578,1580'; filter = '16386,9772'; amd = '24578,1580' }
$no_amd = @{ RENODX_TW_PLAY_SCENE_FLAGS = '9024,4096' }
$pass = $no_amd + @{ RENODX_TW_PLAY_NRD_PASSTHROUGH = '1' }
$with_amd = @{ RENODX_TW_PLAY_SCENE_FLAGS = '13120,0'; RENODX_TW_FAKE_VENDOR = '1002'; RENODX_RRG_MOCK = 'host=1' }
$plays = @()
foreach ($route in 'raw', 'nrd', 'pass', 'filter', 'amd') {
  $folder = $(if ($route -eq 'amd') { $amd } else { $Helper })
  $words = $(switch ($route) { 'amd' { $with_amd } 'pass' { $pass } default { $no_amd } }) + @{ RENODX_TW_PLAY_PATH_FLAGS = $routes[$route] }
  $plays += , @("${route}_59", $folder, ($words + @{ RENODX_TW_PLAY_SPECULAR_F0 = '59'; RENODX_TW_PLAY_REFLECTION_FLAGS = $material; RENODX_TW_D3D12_DEBUG = '1' }))
  $plays += , @("${route}_186", $folder, ($words + @{ RENODX_TW_PLAY_SPECULAR_F0 = '186'; RENODX_TW_PLAY_REFLECTION_FLAGS = $material }))
  $plays += , @("${route}_off", $folder, ($words + @{ RENODX_TW_PLAY_SPECULAR_F0 = '59'; RENODX_TW_PLAY_REFLECTION_FLAGS = $without }))
}
$nrd = $no_amd + @{ RENODX_TW_PLAY_PATH_FLAGS = $routes.nrd; RENODX_TW_PLAY_REFLECTION_FLAGS = $material }
$plays += , @('control_finish', $FinishControl, ($nrd + @{ RENODX_TW_PLAY_SPECULAR_F0 = '59'; RENODX_TW_PLAY_NRD_PASSTHROUGH = '1' }))
$toggle = $nrd + @{ RENODX_TW_PLAY_SPECULAR_F0 = '255'; HOLD = '13' }
$plays += , @('toggle_fresh', $Helper, ($toggle + @{ RENODX_TW_PLAY_ENVIRONMENT_OFF = '0,10' }))
$plays += , @('toggle_moved', $Helper, ($toggle + @{ RENODX_TW_PLAY_MATERIAL_OFF = '0,10' }))
$plays += , @('control_reset', $ResetControl, ($toggle + @{ RENODX_TW_PLAY_MATERIAL_OFF = '0,10' }))

$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_reflect_material_play (19 plays, about 4 min)' -Kind shared -SettleS 0 -NeedVramGb 15 -NeedRamGb 14
}
try {
  foreach ($play in $plays | Where-Object { $_[0] -match $Only }) {
    $name, $folder, $words = $play
    $dump = Join-Path $Out $name
    if (Test-Path -LiteralPath $dump) { Remove-Item -LiteralPath $dump -Recurse -Force -Confirm:$false }
    New-Item -ItemType Directory -Force $dump | Out-Null
    Remove-Item -LiteralPath (Join-Path $folder 'RayRegeneration.mark') -Force -Confirm:$false -ErrorAction SilentlyContinue
    Remove-Item -LiteralPath (Join-Path $folder 'mock_end.txt') -Force -Confirm:$false -ErrorAction SilentlyContinue
    $all = $common + $words
    if ($all.HOLD) {
      $all.RENODX_TW_PLAY_HOLD = $all.HOLD
      $all.Remove('HOLD')
    }
    foreach ($word in $all.GetEnumerator()) { [Environment]::SetEnvironmentVariable($word.Key, $word.Value) }
    $clock = [Diagnostics.Stopwatch]::StartNew()
    try {
      $process = Start-Process -FilePath (Join-Path $folder 'renodx-tw-dlaa64.exe') -WorkingDirectory $folder -NoNewWindow -PassThru -RedirectStandardOutput "$dump\out.txt" `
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
    if ($folder -eq $amd) { Move-Item -LiteralPath (Join-Path $amd 'mock_end.txt') -Destination $dump -Force }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
python -I -B (Join-Path $PSScriptRoot 'read.py') $Out
$code = $LASTEXITCODE
if ($code -eq 0) { $plays | ForEach-Object { Get-ChildItem -LiteralPath (Join-Path $Out $_[0]) -Filter '*.bin' | Remove-Item -Force -Confirm:$false } }
exit $code
