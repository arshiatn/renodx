# ReSTIR GI in RTXDI's form on the GPU (tests.cpp, R-2377): the helper's temporal, spatial and final passes over a flat
# ground at 4K, the paths' own sample, the host's settings. CONTROL: one wrong term of each design item must fail its part.
# -All: each wrong term against every part instead (which part sees it), about 5 minutes on the card, information alone.
# -Part <number>: that part and its wrong terms alone, seconds on the card. -Part bits: a hash of the bounce's bits where nothing fades, for
# two trees whose hashes must be the same.
# -Bin: the folder of dxcompiler.dll and dxil.dll (the repository's bin; a worktree without one: the main checkout's).
# -Rtxdi: RTXDI-Library's root (build\downloads' extracted b67f61cd). -Out: the test program's folder (testbin\tw_rt_gi\<worktree>).
# The exe run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock
# ticket, not no lock). -NoLock: the caller already holds the
# GPU lock (gpu_lock.py has no re-entry: it would wait on itself). -CompileOnly / -NoCompile: the program and its shaders (inside build_lock: tw_translate_ahead.ps1), then the run.
param([string]$Bin = '', [string]$Rtxdi = '', [string]$Out = '', [string]$Lock = '', [switch]$NoLock, [switch]$All, [string]$Part = '', [switch]$CompileOnly, [switch]$NoCompile)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_rt_gi'
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
if ($Rtxdi -eq '') { $Rtxdi = Join-Path $repairRoot 'build\downloads\rtxdi\extracted\RTXDI-Library-b67f61cd' }
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder, one a worktree.
if ($Out -eq '') { $Out = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_rt_gi') (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
Set-Location -LiteralPath $Out
if (-not $NoCompile) {
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "/I$Rtxdi\Include" "$testRoot\tests.cpp" "$Rtxdi\Source\RtxdiUtils.cpp" "$Rtxdi\Source\ReSTIRGI.cpp" /Fe:rt_gi.exe /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'GI test compile failed' }
}
if ($CompileOnly) {
  . (Join-Path $PSScriptRoot '..\tw_translate_ahead.ps1')
  Invoke-TranslateAhead -Folder $Out -Runs @{ Exe = (Join-Path $Out 'rt_gi.exe'); Arguments = $repairRoot, $Bin, "$Rtxdi\Include"; Note = 'every part' }
  return
}
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_rt_gi (GPU)' -Kind shared -SettleS 0 -NeedVramGb 2 -NeedRamGb 2 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  & (Join-Path $Out 'rt_gi.exe') $repairRoot $Bin "$Rtxdi\Include" @(if ($All) { 'all' } elseif ($Part -ne '') { $Part }) | Tee-Object -FilePath (Join-Path $Out 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'GI test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
