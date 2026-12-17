# aa_dlaa_prepare's motion (tests.cpp: R-875 F5 order, R-872 X24 causes): this tree's shader (every bar) and -Base's from
# git (the CONTROL: X24 rows 2-3 must fail on it; row 4, FP16 saturation, passes on both). -Base default: R-872's parent
# 02dc7fff2 (the shader without R-872's fixes; R-1969 12-17: 'atn-mods' holds them since R-872's merge). The exe in
# tools\tw\testbin\tw_trace_motion (the maintainer's excluded folder); the base's three shader files beside it.
# -Lock: a shared ticket of tools/tw's GPU lock while the exe runs (another lock file; '' = the default gpu_job.lock ticket).
# -Warp (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock. -NoLock: the caller already holds the GPU lock. -DryRun: build,
# compile and reflect both shaders (no device, no lock), print the rows, GPU minutes and GB, exit 0.
param([string]$Base = '02dc7fff2', [string]$Lock = '', [switch]$Warp, [switch]$NoLock, [switch]$DryRun)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_trace_motion'
$baseFolder = Join-Path $testBuild 'base'
New-Item -ItemType Directory -Force -Path $baseFolder | Out-Null
Set-Location -LiteralPath $repairRoot
foreach ($file in @('aa_dlaa_prepare.cs_5_0.hlsl', 'aa.hlsli', 'motion.hlsli')) {
  $text = (& git show "${Base}:src/games/twattila/$file") -join "`n"
  if ($LASTEXITCODE -ne 0) { throw "git show ${Base}:$file failed" }
  [IO.File]::WriteAllText((Join-Path $baseFolder $file), $text)
}
$env:PATH = "C:\Program Files (x86)\Microsoft Visual Studio\Installer;$env:PATH"
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 "$PSScriptRoot\tests.cpp" /Fe:trace_motion.exe /link /OPT:REF /OPT:ICF d3d11.lib dxgi.lib d3dcompiler.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'trace motion test compile failed' }
$exe = Join-Path $testBuild 'trace_motion.exe'
$tree = Join-Path $repairRoot 'src\games\twattila'
if ($DryRun) {
  foreach ($folder in @($tree, $baseFolder)) {
    & $exe $folder dry
    if ($LASTEXITCODE -ne 0) { throw "dry run failed ($folder)" }
  }
  'DRY RUN: 2 runs (new: rows 1-4, base CONTROL: rows 2-3, row 4 a device check), ~0.1 GPU min (WARP: ~0.5 CPU min), 0.01 GB written; exit 0'
  return
}
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
$callerWarp = $env:RENODX_TW_TEST_WARP
$Warp = $Warp -or $env:RENODX_TW_TEST_WARP -eq '1'
if ($Warp) {
  $env:RENODX_TW_TEST_WARP = '1'
} elseif ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_trace_motion (GPU)' -Kind shared -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  & $exe $tree new
  $newExit = $LASTEXITCODE
  & $exe $baseFolder base
  $baseExit = $LASTEXITCODE
  if ($newExit -ne 0 -or $baseExit -ne 0) { throw "trace motion test failed (new $newExit, base control $baseExit)" }
  'TRACE MOTION: new and base control as required'
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
