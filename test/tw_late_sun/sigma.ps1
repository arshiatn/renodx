# The sun's soft shadows at Built-in, SIGMA without history (OP-066), in the real helper: tests.cpp's case=sigma, its rows and their judge.
# The rows' numbers are the brief's; every bar was written before the first run.
#   T5   the rays SIGMA gets (NRD_INPUT_HASH build): without a drawn jitter the same in every frame, with one 4 patterns in turn,
#        however the host hands it over: named by the request's words (the Total War games), held by the camera's rows (every other host),
#        both, with D3D9's half pixel (R.U.S.E.).
#   T6   a surface whose guides' normal is turned from the sun: no light at any pixel.
#   T6b  the bed's guides do not change the water's or the ropes' shadow.
#   T8   NRD, Ray Reconstruction and hard shadows: every texture as the helper before the change. NRD's rows copy SIGMA's history whole
#        (nrd_d3d12.hpp Nrd12::whole_history): what other denoisers left in the ropes' tiles of sky is not in the helper before.
#   T9   NRD can not be made: the picture is the hard one.   T10 its Run refuses behind the rays: the same.
#   T12  NRD, Built-in, NRD: the frames after the way back are a fresh NRD's.   T12b Built-in after NRD shows no frame of before.
#        Two things restart it, the Denoiser row's switch (all denoisers) and SIGMA's own rule: the planted fault leaves out both, for one
#        alone changes no picture.
#   T13  one SIGMA for the ground, the water and the ropes gives what one for each gave, also right after NRD; so do inputs that the layers share
#        and inputs of each one's own (RENODX_TW_TEST_NRD_PRIVATE). Shared, views that stay on NRD's textures are the ground's: the fault needs the others.
#   T14  one denoiser is made, 334 MiB +- 2 at 3840 x 2160.
#   T11  the debug layer has no word on any of it that the helper before the change does not get too, and both layers are filtered (partly lit pixels).
#        It can not see a view written while the card still reads it (Built-in to NRD: EnsureNrd's wait): tests.cpp waits for the card
#        behind every frame, and a missing wait is not to be planted on the card. That one is by reading.
# Each has its planted fault or a row that must differ (RENODX_TW_TEST_SIGMA_FAULT, the recorder's helper reads it), which must fail it.
param(
  # Helper folders of build.ps1, all recorder builds (RENODX_TW_RECORDER_BUILD): this tree's; the same with NRD_INPUT_HASH; of before
  # the change; with one SIGMA for each light.
  [Parameter(Mandatory)][string]$Now, [Parameter(Mandatory)][string]$Hash, [Parameter(Mandatory)][string]$Before, [Parameter(Mandatory)][string]$Apart,
  [Parameter(Mandatory)][string]$Out,
  # Only these rows run (names with commas between them); the judge reads every row in $Out.
  [string]$Only = '',
  # The ticket's memory: 5.7 GB committed at the most (12-25) + 2. More for a row that a full PC ended.
  [double]$RamGb = 8,
  [switch]$BuildOnly, [switch]$RunOnly, [switch]$JudgeOnly, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$helpers = @{ now = $Now; hash = $Hash; before = $Before; apart = $Apart }
if (-not $RunOnly -and -not $JudgeOnly) {
  & (Join-Path $PSScriptRoot 'run.ps1') -RealHelper $Now -BuildOnly
  foreach ($other in $Hash, $Before, $Apart) { Copy-Item -LiteralPath (Join-Path $Now 'late_sun.exe') -Destination $other -Force }
}
if ($BuildOnly) { return }
# name | helper | the planted fault or another variable | the program's words
$rows = @(
  'plain|now||steps=B8', 'hard|now||steps=H8', 'refused|now|RENODX_TW_TEST_NRD_REFUSED=1|steps=B8', 'run_refused|now|fault=run_refused|steps=B8',
  'no_hard_sun|now|fault=no_hard_sun|steps=B8', 'plain_apart|apart||steps=B8',
  'after_nrd|now|RENODX_TW_TEST_NRD_WHOLE_HISTORY=1|steps=N4,B8', 'after_nrd_apart|apart||steps=N4,B8',
  'after_nrd_private|now|RENODX_TW_TEST_NRD_WHOLE_HISTORY=1 RENODX_TW_TEST_NRD_PRIVATE=1|steps=N4,B8',
  'views_stale|now|fault=late_views_stale RENODX_TW_TEST_NRD_PRIVATE=1|steps=N4,B8', 'after_hard|now||steps=H4,B8',
  'long_nrd|now||steps=N12', 'nrd_after_hard|now||steps=H4,N8',
  'back|now||steps=N10,B10,N10', 'fresh|now||steps=H20,N10', 'no_restart|now|fault=no_restart|steps=N10,B10,N10',
  'bed|now||steps=B8 guides=slope', 'bed_normal|now|fault=late_bed_normal|steps=B8 guides=slope',
  'away|now||steps=B2 guides=away', 'guides_dropped|now|fault=guides_dropped|steps=B2 guides=away',
  'nrd|now|RENODX_TW_TEST_NRD_WHOLE_HISTORY=1|steps=N8 guides=slope', 'nrd_before|before||steps=N8 guides=slope', 'rr|now||steps=R8 guides=slope', 'rr_before|before||steps=R8 guides=slope',
  'hard_before|before||steps=H8',
  'still|hash|RENODX_TW_NRD_INPUT_HASH_AT=all|steps=B8', 'jittered|hash|RENODX_TW_NRD_INPUT_HASH_AT=all|steps=B8 jitter=1',
  'noise_turns|hash|fault=noise_turns RENODX_TW_NRD_INPUT_HASH_AT=all|steps=B8',
  'rows_jitter|hash|RENODX_TW_NRD_INPUT_HASH_AT=all|steps=B8 jitter=rows', 'half_still|hash|RENODX_TW_NRD_INPUT_HASH_AT=all|steps=B8 jitter=half',
  'half_jitter|hash|RENODX_TW_NRD_INPUT_HASH_AT=all|steps=B8 jitter=half_drawn',
  'words_rows|hash|fault=words_alone RENODX_TW_NRD_INPUT_HASH_AT=all|steps=B8 jitter=rows',
  'words_half|hash|fault=words_alone RENODX_TW_NRD_INPUT_HASH_AT=all|steps=B8 jitter=half',
  'layer|now|RENODX_TW_D3D12_DEBUG=1|steps=N4,B6,N4,B4,H2,B2 guides=slope', 'layer_before|before|RENODX_TW_D3D12_DEBUG=1|steps=N4,B6,N4,B4,H2,B2 guides=slope')
$chosen = @($rows | Where-Object { -not $Only -or $Only.Split(',') -contains $_.Split('|')[0] })
if ($Only -and $chosen.Count -ne $Only.Split(',').Count) { throw "Not every name of -Only $Only is a row" }
if (-not $JudgeOnly) {
  . (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
  New-Item -ItemType Directory -Force -Path $Out | Out-Null
  $record = Enter-CardTicket 'tw_late_sun sigma' 8 $RamGb -NoLock:$NoLock
  try {
    foreach ($row in $chosen) {
      $name, $helper, $variables, $words = $row.Split('|')
      $folder = (Resolve-Path -LiteralPath $helpers[$helper]).Path
      $set = @($variables -split ' ' | Where-Object { $_ } | ForEach-Object { $_ -replace '^fault=', 'RENODX_TW_TEST_SIGMA_FAULT=' })
      foreach ($pair in $set) { $key, $value = $pair.Split('=', 2); [Environment]::SetEnvironmentVariable($key, $value) }
      Remove-Item -LiteralPath "$Out\$name.txt", "$Out\$name.log" -Force -ErrorAction Ignore  # an earlier run's are not this one's
      try { Invoke-OnCard (Join-Path $folder 'late_sun.exe') (@('case=sigma') + ($words -split ' ')) -Minutes 8 -NoLock | Out-File -Encoding utf8 "$Out\$name.txt" } catch { "$name`: $_"; "$_" | Out-File -Append -Encoding utf8 "$Out\$name.txt" }
      foreach ($pair in $set) { [Environment]::SetEnvironmentVariable($pair.Split('=', 2)[0], $null) }
      "$name exit $LASTEXITCODE"
      $log = Join-Path $folder 'renodx-tw-dlaa64.log'
      for ($wait = 0; $wait -lt 100 -and (Test-Path -LiteralPath $log); $wait++) {
        try { Move-Item -LiteralPath $log -Destination "$Out\$name.log" -Force -ErrorAction Stop } catch { Start-Sleep -Milliseconds 200 }
      }
    }
  } finally { if ($record) { Exit-GpuLock -Record $record } }
}

# A row's frames: the number, the step's letter, for the ground (0), the water (1) and the ropes (2) `Hash` and the counts, the status line.
$read = @{}
function Frames([string]$name) {
  if (-not $read.ContainsKey($name)) {
    $lines = @(Get-Content -LiteralPath "$Out\$name.txt" -ErrorAction SilentlyContinue)
    $frames = @(if ($lines -contains 'PASS') {
        foreach ($line in $lines | Where-Object { $_.StartsWith('FRAME ') }) {
          $words, $status = $line.Split('|', 2)
          $w = $words.Trim().Split(' ')
          [pscustomobject]@{ Frame = [int]$w[1]; Step = $w[2]; Hash = @("$($w[3]) $($w[4])", "$($w[6]) $($w[7])", "$($w[9]) $($w[10])")
            Pixels = @($w[5], $w[8], $w[11] | ForEach-Object { , [long[]]$_.Split('/') }); Status = $status }
        }
      })
    $read[$name] = $frames
  }
  , $read[$name]
}
# The frames of `a` whose surfaces are not those of the same frame of `b`; -1: a row that did not run.
function Apart([string]$a, [string]$b, [int[]]$surfaces = @(0, 1, 2), [string]$step = '*') {
  $left = @((Frames $a) | Where-Object { $_.Step -like $step }); $right = @{}
  foreach ($frame in (Frames $b)) { $right[$frame.Frame] = $frame }
  if ($left.Count -eq 0 -or $right.Count -eq 0) { return -1 }
  $apart = 0
  foreach ($frame in $left) {
    $other = $right[$frame.Frame]
    if ($null -eq $other) { return -1 }
    if (@($surfaces | Where-Object { $frame.Hash[$_] -ne $other.Hash[$_] }).Count) { $apart++ }
  }
  $apart
}
$script:bad = 0
# `needs`: the rows it is read from; one without frames: not judged, and that is no PASS.
function Say([bool]$holds, [string]$text, [string[]]$needs) {
  $none = @($needs | Where-Object { (Frames $_).Count -eq 0 })
  if ($none.Count) { $script:bad++; "NOT JUDGED $text (no frames: $($none -join ', '))" } elseif ($holds) { "PASS $text" } else { $script:bad++; "FAIL $text" }
}
function Same([string]$a, [string]$b, [string]$text, [int[]]$surfaces = @(0, 1, 2), [string]$step = '*') { $n = Apart $a $b $surfaces $step; Say ($n -eq 0) "$text ($a, ${b}: $n frames apart)" $a, $b }
function Differs([string]$a, [string]$b, [string]$text, [int[]]$surfaces = @(0, 1, 2), [string]$step = '*') { $n = Apart $a $b $surfaces $step; Say ($n -gt 0) "PLANTED FAULT $text ($a, ${b}: $n frames apart)" $a, $b }
function Inputs([string]$name) { , @(Get-Content -LiteralPath "$Out\$name.log" -ErrorAction SilentlyContinue | ForEach-Object { if ($_ -match 'NRD input hash sun frame \d+: (\w{16})') { $Matches[1] } }) }

foreach ($row in $rows) {
  $name = $row.Split('|')[0]
  if ((Frames $name).Count -eq 0) { $script:bad++; "NOT JUDGED row $name`: it did not run to its end"; continue }
  $first = (Frames $name) | Select-Object -Last 1
  "row $name`: $((Frames $name).Count) frames; last: ground $($first.Pixels[0] -join '/') water $($first.Pixels[1] -join '/') ropes $($first.Pixels[2] -join '/') (pixels / no light / partly lit)$($first.Status)"
}
# Still: 8 frames of the same rays. In turn: 4 patterns, then the same 4.
function Still([string]$name) { $of = Inputs $name; $of.Count -eq 8 -and @($of | Sort-Object -Unique).Count -eq 1 }
function InTurn([string]$name) { $of = Inputs $name; $of.Count -eq 8 -and @($of[0..3] | Sort-Object -Unique).Count -eq 4 -and "$($of[0..3])" -eq "$($of[4..7])" }
foreach ($name in 'still', 'jittered', 'rows_jitter', 'half_still', 'half_jitter', 'noise_turns', 'words_rows', 'words_half') { "inputs ${name}: $((Inputs $name) -join ' ')" }
Say (Still 'still') 'T5 without a drawn jitter SIGMA gets the same rays in every frame' 'still'
Say (InTurn 'jittered') 'T5 with a drawn jitter 4 patterns take turns (the words name it)' 'jittered'
Say (InTurn 'rows_jitter') 'T5 with a drawn jitter 4 patterns take turns (the rows hold it)' 'rows_jitter'
Say (Still 'half_still') 'T5 without a drawn jitter the same rays in every frame (D3D9''s half pixel in rows and words)' 'half_still'
Say (InTurn 'half_jitter') 'T5 with a drawn jitter 4 patterns take turns (D3D9''s half pixel in rows and words)' 'half_jitter'
Say (InTurn 'noise_turns') 'PLANTED FAULT T5 noise that always turns: seen' 'noise_turns'
Say (Still 'words_rows') 'PLANTED FAULT T5 the words asked alone, the rows hold the jitter: seen (still)' 'words_rows'
Say (InTurn 'words_half') 'PLANTED FAULT T5 the words asked alone, D3D9''s half pixel: seen (in turn)' 'words_half'
$away = Frames 'away'; $dropped = Frames 'guides_dropped'
Say ($away.Count -eq 2 -and @($away | Where-Object { $_.Pixels[0][0] -gt 1000000 -and $_.Pixels[0][1] -eq $_.Pixels[0][0] }).Count -eq 2) 'T6 a surface turned from the sun has no light' 'away'
Say ($dropped.Count -eq 2 -and @($dropped | Where-Object { $_.Pixels[0][1] -lt $_.Pixels[0][0] }).Count -eq 2) 'PLANTED FAULT T6 guides dropped: seen' 'guides_dropped'
Same 'bed' 'plain' 'T6b the bed''s guides do not change the late surfaces' @(1, 2)
Differs 'bed_normal' 'plain' 'T6b SIGMA takes the bed''s normal for the water: seen' @(1)
Same 'nrd' 'nrd_before' 'T8 NRD as before'
Same 'rr' 'rr_before' 'T8 Ray Reconstruction as before'
Same 'hard' 'hard_before' 'T8 hard shadows as before'
Same 'refused' 'hard' 'T9 NRD can not be made: hard shadows'
Same 'run_refused' 'hard' 'T10 NRD refuses behind its rays: hard shadows'
Differs 'no_hard_sun' 'hard' 'T10 no sun in its place: seen'
Differs 'plain' 'hard' 'T10 soft and hard are not one picture'
$filtered = @((Frames 'plain') | Where-Object { $_.Pixels[0][2] -gt 10000 -and $_.Pixels[1][2] -gt 10000 -and $_.Pixels[2][2] -gt 1000 -and $_.Status -match 'NRD SIGMA without history' }).Count
Say ($filtered -eq 8) "T11 the ground, the water and the ropes have soft shadows by SIGMA without history ($filtered of 8 frames)" 'plain'
# Its words with their counts. Those of the device's start are the helper's of before too (the SDK's advice #989 on CheckFeatureSupport).
function Told([string]$name) { , @(Get-Content -LiteralPath "$Out\$name.log" -ErrorAction SilentlyContinue | ForEach-Object { if ($_ -match 'D3D12: ((CORRUPTION|ERROR|WARNING).*)') { $Matches[1] } }) }
function Layered([string]$name) { (Frames $name).Count -eq 22 -and [bool](Select-String -LiteralPath "$Out\$name.log" -Pattern 'debug layer on' -Quiet -ErrorAction Ignore) }
$told_before = Told 'layer_before'
"before: $($told_before.Count) word(s): $($told_before -join ' | ')"
$words = @((Told 'layer') | Where-Object { $told_before -cnotcontains $_ })
$words | Select-Object -First 8
Say ((Layered 'layer') -and (Layered 'layer_before') -and $words.Count -eq 0 -and @($told_before -match '^(CORRUPTION|ERROR)').Count -eq 0) 'T11 no word of the debug layer that is new, no error before' 'layer', 'layer_before'
$fresh = @{}; foreach ($frame in (Frames 'fresh')) { $fresh[$frame.Frame] = $frame }
function NotFresh([string]$name) {
  $frames = @((Frames $name) | Select-Object -Last 10)
  if ($frames.Count -ne 10 -or $fresh.Count -ne 30) { return -1 }
  @($frames | Where-Object { $_.Hash[0] -ne $fresh[$_.Frame].Hash[0] }).Count
}
# The late layers' own denoisers rested meanwhile and restart by the frames they missed: the ground's alone went on.
Say ((NotFresh 'back') -eq 0) "T12 the 10 frames of NRD after Built-in are a fresh NRD's on the ground ($(NotFresh 'back') apart)" 'back', 'fresh'
Say ((NotFresh 'no_restart') -gt 0) "PLANTED FAULT T12 no restart: seen ($(NotFresh 'no_restart') apart)" 'no_restart', 'fresh'
Same 'after_nrd' 'after_hard' 'T12b Built-in keeps nothing of the frames before it' @(0, 1, 2) 'B'
Differs 'nrd_after_hard' 'long_nrd' 'T12b a history (NRD''s) would be seen' @(0, 1, 2) 'N'
Same 'plain' 'plain_apart' 'T13 one SIGMA for all is one for each'
Same 'after_nrd' 'after_nrd_apart' 'T13 the same right after NRD'
Same 'after_nrd_private' 'after_nrd' 'T13 shared inputs or each its own: the same picture'
Differs 'views_stale' 'after_nrd_private' 'T13 the late views stay on NRD''s textures: seen' @(1, 2) 'B'
function Made([string]$name) { , @(Get-Content -LiteralPath "$Out\$name.log" -ErrorAction SilentlyContinue | ForEach-Object { if ($_ -match 'NRD SIGMA.*?: (\d+) MB at 3840 x 2160') { [int]$Matches[1] } }) }
$one = Made 'plain'; $each = Made 'plain_apart'
Say ($one.Count -eq 1 -and [Math]::Abs($one[0] - 334) -le 2) "T14 one denoiser: $($one -join ' + ') MiB (one for each: $($each -join ' + '))" 'plain', 'plain_apart'
if ($script:bad) { "SIGMA ROWS FAIL: $($script:bad)"; exit 1 }
'SIGMA ROWS PASS'
exit 0
