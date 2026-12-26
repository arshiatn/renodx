# The end of the games' sun draws on the light added after them (test.py: truth, bars, planted faults), on the card, through Python (numpy).
# The run holds a shared ticket of tools\tw's GPU lock (-NoLock: the caller already holds it). -Mutants: the planted faults instead; each
# must be caught. -OutDir: where the shaders are compiled. -Dumps: the folder of the games' shader files (dump_shader_<game>_pack\cso).
param([switch]$NoLock, [switch]$Mutants, [string]$OutDir = '', [string]$Dumps = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $tools 'testbin\tw_painted_overlay') (Split-Path -Leaf $repairRoot) }
$fxc = (Select-String -LiteralPath (Join-Path $repairRoot 'build\CMakeCache.txt') -Pattern '^FXC_BIN:FILEPATH=(.*)$').Matches[0].Groups[1].Value
$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $tools 'lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_painted_overlay (GPU)' -Kind 'shared' -SettleS 0 -NeedVramGb 1 -NeedRamGb 1
}
try {
  & python -I -B (Join-Path $PSScriptRoot 'test.py') $repairRoot $Dumps $fxc $OutDir $(if ($Mutants) { 'faults' } else { 'run' })
  $code = $LASTEXITCODE
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
exit $code
