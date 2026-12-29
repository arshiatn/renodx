# Last frame's scene beside torches that NVIDIA's NRD cleans, with too little video memory for both: two plays of one recording, right and with the
# planted fault, judged by nrd.py (its head has the bars).
# -Helper: the folder of a recorder build's renodx-tw-dlaa64.exe with card.py's lab words (card.py lab <a copy's dlaa_helper folder>), and its
# runtime DLLs. -Take: a night recording of two frames with torches (complete.txt in it). -Out: the plays' dumps.
# NVIDIA room: none. It asks our wiring alone: does our optional scene leave for NVIDIA's denoiser. Her programs give no scene back.
param([Parameter(Mandatory)][string]$Helper, [Parameter(Mandatory)][string]$Out,
      [string]$Take = 'D:\RenoDX_archive\recordings\a64_20261224_213341_AB\1_B64P-r42snight\frame_29524')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
if (-not (Test-Path -LiteralPath (Join-Path $Take 'complete.txt'))) { throw "No complete recording at $Take" }
New-Item -ItemType Directory -Force $Out | Out-Null
$steps = Join-Path $Out 'steps.txt'
# "<frames> <path set, clear> <ReSTIR set, clear> <scene set, clear> <bounce scale> <DI set, clear> <bounces> <trace set, clear>": RT_DI_LIGHTS alone, then
# with RT_DI_BEFORE_BOUNCE and RT_DI_NRD.
[IO.File]::WriteAllLines($steps, @('300 0 0 0 0 0 0 1 1 0x1800 0 0 0', '200 0 0 0 0 0 0 1 0x1801 0 0 0 0'))
$words = @{
  RENODX_TW_PLAY_STEPS = $steps
  RENODX_TW_PLAY_TRACE_FLAGS = '0x200002,0x104'    # RT_NRD, RT_AMBIENT_OCCLUSION; without RT_RECONSTRUCTED, RT_AMBIENT_QUARTER
  RENODX_TW_PLAY_PATH_FLAGS = '0x2100,0x1678'      # as test\tw_nrd_camera_cut
  RENODX_TW_PLAY_DI_FLAGS = '0,0x8042FA'           # neither the unified mode nor the sun in the torches' memory
  RENODX_TW_PLAY_RESTIR_FLAGS = '0,0x8014'
  RENODX_TW_PLAY_SCENE_FLAGS = '0x10000,0x1080'    # RT_SCENE_KEEP_LAST
  RENODX_TW_PLAY_HOLD_LAST = '1'
  RENODX_TW_PLAY_OUTPUTS = 'hash'
  RENODX_TW_TEST_TORCH_PICKER = 'rtxdi'            # NEE-AT reads no last scene
  RENODX_TW_TEST_VIDEO_CARD_MB = '+900,290'        # over 512, where the scene goes by itself; under 896 and the pair, the question's answer
  RENODX_TW_FENCE_WAIT_MS = '60000'
}
$red = @()
try {
  foreach ($word in $words.GetEnumerator()) { [Environment]::SetEnvironmentVariable($word.Key, $word.Value) }
  foreach ($name in 'right', 'fault') {
    $env:RENODX_TW_LAB_LAST_FAULT = $(if ($name -eq 'fault') { 'nrd' } else { $null })
    $dump = Join-Path $Out $name
    if (Test-Path -LiteralPath $dump) { Remove-Item -LiteralPath $dump -Recurse -Force -Confirm:$false }
    New-Item -ItemType Directory -Force $dump | Out-Null
    Invoke-OnCard -Exe (Join-Path $Helper 'renodx-tw-dlaa64.exe') -Arguments '0', 'play', $Take, $dump, '--no-dred' -Minutes 8 -VramGb 18 -RamGb 14
    & python -I (Join-Path $PSScriptRoot 'nrd.py') judge (Join-Path $dump 'renodx-tw-play.log') @(if ($name -eq 'fault') { 'fault' })
    if ($LASTEXITCODE -ne 0) { $red += $name }
  }
} finally {
  foreach ($word in @($words.Keys) + 'RENODX_TW_LAB_LAST_FAULT') { [Environment]::SetEnvironmentVariable($word, $null) }
}
if ($red.Count) { throw "tw_last_scene_room nrd: $($red -join ', ') not as it must be" }
'tw_last_scene_room nrd: PASS'
