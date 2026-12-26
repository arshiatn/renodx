# The order of DLSS-G's reads and our rewrites of its inputs (order.py): the judge against its planted logs, then the real helper of
# -Helper (a folder with renodx-tw-dlaa64.exe, Streamline's and NVIDIA's DLLs) in tw_fg_idle_release's run, on a desktop of its own:
# on, off, released, on again. DLSS-G presents no generated frames there and may give no fence: the count is printed. On the
# screen: any run with RENODX_TW_TEST_FG_ORDER=1, then order.py <log> --waits <n>. Without -Helper: the planted logs alone.
param([string]$Helper = '', [string]$Build = '', [switch]$RunOnly, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
& python -I (Join-Path $PSScriptRoot 'order.py') --self-test
if ($LASTEXITCODE -ne 0) { throw 'FG order: the judge lets a planted log pass' }
if ($Helper -eq '') { return }
$env:RENODX_TW_TEST_FG_ORDER = '1'
try {
  & (Join-Path $PSScriptRoot '..\tw_fg_idle_release\run.ps1') -Helper $Helper -Build $Build -RunOnly:$RunOnly -Part idle -NoLock:$NoLock
} finally {
  Remove-Item Env:RENODX_TW_TEST_FG_ORDER
}
& python -I (Join-Path $PSScriptRoot 'order.py') (Join-Path $Helper 'renodx-tw-dlaa64.log')
if ($LASTEXITCODE -ne 0) { throw 'FG order: failed' }
