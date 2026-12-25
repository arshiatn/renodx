# Pharaoh's tone mapper in HDR (Extended) and the god rays' / glow's mask in every Rendering Mode and the colour table in HDR, on the GPU (tests.cpp).
# -Built: the add-on's compiled t00 (build\twpharaohdynasties.include\embed\0x976C1C74.cso after a renodx-twpharaohdynasties.addon64 build).
# -OutDir: where the test exe is built and run (ATN's antivirus-excluded test folder, tools\tw\testbin); else build\.
# amd64 only (Pharaoh is 64-bit). -Lock: a shared ticket of tools/tw's GPU lock while the exe runs (another lock file;
# '' = the default gpu_job.lock ticket). -NoLock: the caller already holds the GPU lock. -BuildOnly: no run.
param([string]$Built = '', [string]$OutDir = '', [string]$Lock = '', [switch]$NoLock, [switch]$BuildOnly, [switch]$RunOnly)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Built -eq '') { $Built = Join-Path $repairRoot 'build\twpharaohdynasties.include\embed\0x976C1C74.cso' }
. (Join-Path $PSScriptRoot '..\built_shaders.ps1')
Assert-BuiltShaders $repairRoot $Built
$testBuild = if ($OutDir) { $OutDir } else { Join-Path $repairRoot 'build\tw_pharaoh_mask_test_amd64' }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
if (-not $RunOnly) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $testBuild
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $repairRoot "$PSScriptRoot\tests.cpp" /Fe:pharaoh_mask.exe /link /OPT:REF /OPT:ICF d3d11.lib d3dcompiler.lib
  if ($LASTEXITCODE -ne 0) { throw 'Pharaoh mask test compile failed' }
  & (Join-Path $repairRoot 'bin\fxc.exe') "$PSScriptRoot\mask.ps_5_0.hlsl" -T ps_5_0 -E main /O3 /nologo /Fo (Join-Path $testBuild 'mask.cso')
  if ($LASTEXITCODE -ne 0) { throw 'Pharaoh mask shader compile failed' }
  & (Join-Path $repairRoot 'bin\fxc.exe') "$PSScriptRoot\grade.ps_5_0.hlsl" -T ps_5_0 -E main /O3 /nologo /Fo (Join-Path $testBuild 'grade.cso')
  if ($LASTEXITCODE -ne 0) { throw 'Pharaoh grade shader compile failed' }
}
if ($BuildOnly) { return }
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if (-not $NoLock -and (Test-Path -LiteralPath $lockModule)) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_pharaoh_mask (GPU)' -Kind shared -SettleS 0 -NeedVramGb 2 -NeedRamGb 1 -Lock $Lock
}
try {
  & (Join-Path $testBuild 'pharaoh_mask.exe') $Built (Join-Path $testBuild 'mask.cso') (Join-Path $testBuild 'grade.cso') | Tee-Object -FilePath (Join-Path $testBuild 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'Pharaoh mask test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
