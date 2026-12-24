# replay.exe against dumps whose ao.settings are shorter than this build's ShaderInjectData or as long (old_settings.py: the
# frames and the verdict). The picture of each must be byte equal to the one the build that still read the nine gtvb_ floats
# draws; with --settings-fault (one float too many before the nine; the older noise's code left) it must differ. On the card, a shared
# ticket a run.
# -Frame: an AO dump's frame of 12-04 (106 floats; only read). -Before, -Replay: replay.exe of the build before (75e97ec2e or
# 2d6f14299) and of this tree (run.ps1 -BuildOnly -Out). -BeforeHost: that build's embed\0xBD389EF1.cso. -OutDir: on the dump's
# disk (its blobs are linked, not copied), outputs and logs.
param([Parameter(Mandatory)][string]$Frame, [Parameter(Mandatory)][string]$Before, [Parameter(Mandatory)][string]$Replay,
      [Parameter(Mandatory)][string]$BeforeHost, [Parameter(Mandatory)][string]$OutDir)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$logs = Join-Path $OutDir 'logs'
New-Item -ItemType Directory -Force -Path $logs | Out-Null
Get-ChildItem -LiteralPath $logs -Filter *.txt | Remove-Item
$judge = Join-Path $PSScriptRoot 'old_settings.py'
& python -I -B $judge make $Frame $OutDir $BeforeHost
if ($LASTEXITCODE -ne 0) { throw 'the longer frames were not made' }
$longer = Join-Path $OutDir 'longer'
$longer2 = Join-Path $OutDir 'longer2'
$picture = Join-Path $OutDir 'picture'
$picture2 = Join-Path $OutDir 'picture2'
$runs = @(
  @{ Name = 'before'; Exe = $Before; Arguments = @($longer, '--out', $picture) },
  @{ Name = 'before2'; Exe = $Before; Arguments = @($longer2, '--out', $picture2) },
  @{ Name = 'longer'; Exe = $Replay; Arguments = @($longer, '--against', $picture) },
  @{ Name = 'longer2'; Exe = $Replay; Arguments = @($longer2, '--against', $picture2) },
  @{ Name = 'dump'; Exe = $Replay; Arguments = @($Frame, '--against', $picture) },
  # The controls: units_per_metre shows in the picture; one field off; the dump's own noise code.
  @{ Name = 'units'; Exe = $Replay; Arguments = @($longer, '--against', $picture2) },
  @{ Name = 'fault'; Exe = $Replay; Arguments = @($longer2, '--against', $picture2, '--settings-fault') },
  @{ Name = 'noise'; Exe = $Replay; Arguments = @($Frame, '--against', $picture, '--settings-fault') })
foreach ($run in $runs) {
  # Its exit code is no verdict: the dump's own afters are another build's pictures.
  Invoke-OnCard $run.Exe (@('--exact') + $run.Arguments + @('--only', 'ao.draw')) -Minutes 4 -VramGb 3 -RamGb 4 |
    Set-Content -LiteralPath (Join-Path $logs "$($run.Name).txt") -Encoding utf8
}
& python -I -B $judge judge $logs
exit $LASTEXITCODE
