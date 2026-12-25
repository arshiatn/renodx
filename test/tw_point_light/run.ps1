# PT DI step 4a W1 (tests.cpp): src/games/twattila/tw_point_light.hlsli against Attila's 40 point-light shaders' own
# DXBC (refactoringAllowed cleared, R-626) on the GPU at 3840 x 2160 (fxc, D3D11) and on D3D12 (dxc). amd64.
# -Bin: the folder of dxcompiler.dll and dxil.dll and of cmd_Decompiler-1.3.16 (the repository's bin; a worktree
# without one: the main checkout's). -Cso: the dump's cso folder (default: Attila's under -Bin).
# The exe run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock
# ticket, not no lock). -NoLock: the caller already holds the
# GPU lock (gpu_lock.py has no re-entry: it would wait on itself).
# -Out: the build and log folder (default: testbin\tw_point_light\<worktree>).
# -CompileOnly / -NoCompile: the program alone (inside build_lock), then the run. -Parts: the light in two parts alone (~2 minutes). -Real: Torch Light "Real" in the add-on's 40 shaders alone.
# -Kept: which shadow a cutscene light has in the add-on's 16 shadowed ones, alone (~2 minutes).
param([string]$Bin = '', [string]$Cso = '', [string]$Lock = '', [switch]$NoLock, [string]$Out = '', [switch]$CompileOnly, [switch]$NoCompile, [switch]$Parts, [switch]$Real, [switch]$Kept)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_point_light'
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
if ($Cso -eq '') { $Cso = Join-Path $Bin 'cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso' }
if (-not (Test-Path -LiteralPath (Join-Path $Bin 'dxcompiler.dll'))) { throw "no dxcompiler.dll in $Bin (pass -Bin)" }
if (-not (Test-Path -LiteralPath (Join-Path $Cso '0x6426B042.ps_4_0.cso'))) { throw "no point-light DXBC in $Cso (pass -Cso)" }
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = if ($Out -ne '') { $Out } else { Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_point_light') (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
if (-not $NoCompile) {
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /I $repairRoot "$testRoot\tests.cpp" /Fe:point_light.exe /link d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib
  if ($LASTEXITCODE -ne 0) { throw 'point-light test compile failed' }
}
if ($CompileOnly) { return }
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_point_light (GPU)' -Kind shared -SettleS 0 -NeedVramGb 3 -NeedRamGb 8 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  # last_run.txt as UTF-8 (Tee-Object -FilePath writes UTF-16 in PowerShell 5.1, R-107), removed first and written line by
  # line: a run ended from outside leaves its own lines (never the run before's "ALL OK"), and a detached run can be watched.
  $lastRun = Join-Path $testBuild 'last_run.txt'
  Remove-Item -LiteralPath $lastRun -ErrorAction SilentlyContinue
  # Cmdlets in the pipeline: $LASTEXITCODE stays the test's.
  & (Join-Path $testBuild 'point_light.exe') $repairRoot $Cso $Bin $(if ($Parts) { 'parts' } elseif ($Real) { 'real' } elseif ($Kept) { 'kept' }) | ForEach-Object { $_; Add-Content -Encoding utf8 -LiteralPath $lastRun -Value $_ }
  if ($LASTEXITCODE -ne 0) { throw 'point-light test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
