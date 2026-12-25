# Motion Vector Precision (tests.cpp: the arms and checks) with the real helper on the GPU at 3840 x 2160. -Helper: a folder
# with build.ps1's renodx-tw-dlaa64.exe, nvngx_dlss.dll, nvngx_dlssd.dll and FSR's DLLs (the test copies itself there: the
# bridge starts the helper beside its module) and its shader headers (motion_xy.h, motion_xy_11.h: the test runs the
# helper's copies). Needs a twattila build's include folder (-Include, by default build\twattila.include: anti_aliasing.hpp's
# shaders). Each arm is its own process (the switches are read once a process); arm directtime (not in the default list)
# needs a helper built with RENODX_TW_CONTROL_DEFINES=RENODX_TW_TEST_DLSS_TIMING and the card alone (-Exclusive). The GPU run holds a shared ticket of
# tools/tw's GPU lock (-NoLock: the caller holds it). -Step build: the exe alone, run: what is built.
param(
  [Parameter(Mandatory)][string]$Helper,
  [string]$Include = '',
  [string]$Build = (Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_motion_precision') (Split-Path -Leaf (Split-Path (Split-Path $PSScriptRoot)))),
  [string[]]$Arms = @(),
  [switch]$NoLock,
  [switch]$Exclusive,
  [double]$NeedVramGb = 4,
  [double]$NeedRamGb = 3,
  [ValidateSet('all', 'build', 'run')][string]$Step = 'all'
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\part_names.ps1')
$every = '32', '16', 'switch', 'nohost', 'fsr', 'identity', 'masks', 'puff', 'direct'
$Arms = if ($Arms) { Get-PartNames $Arms ($every + 'directtime') } else { $every }
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
$helperRoot = (Resolve-Path -LiteralPath $Helper).Path
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
New-Item -ItemType Directory -Force -Path $Build | Out-Null
if ($Step -ne 'run') {
  . (Join-Path $PSScriptRoot '..\built_shaders.ps1')
  Assert-BuiltShaders $repairRoot $Include
  if (-not (Test-Path -LiteralPath (Join-Path $Include 'embed\shaders.h'))) { throw "no shaders.h in $Include (build the twattila add-on first)" }
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $Build
  $external = Join-Path $repairRoot 'external'
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 `
    -Wno-deprecated-declarations /I $repairRoot /I $Include /I $helperRoot /I "$external\reshade" /I "$external\frozen\include" `
    /I "$external\Detours\include" /I "$external\gtl\include" "$PSScriptRoot\tests.cpp" /Fe:motion_precision.exe `
    /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'motion precision test compile failed' }
}
if ($Step -eq 'build') { return }
foreach ($file in 'renodx-tw-dlaa64.exe', 'nvngx_dlss.dll', 'nvngx_dlssd.dll', 'amd_fidelityfx_loader_dx12.dll', 'amd_fidelityfx_upscaler_dx12.dll') {
  if (-not (Test-Path -LiteralPath (Join-Path $helperRoot $file))) { throw "No $file in $helperRoot" }
}
# A copy of its own each run: a test exe's dead process can hold its image for hours (0 threads, no path).
$exe = Join-Path $helperRoot "motion_precision_$(Get-Date -Format 'MMddHHmmss').exe"
Copy-Item -LiteralPath (Join-Path $Build 'motion_precision.exe') -Destination $exe -Force
$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $tools 'lab\GpuLock.psm1') -Force
  $kind = if ($Exclusive) { 'exclusive' } else { 'shared' }
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_motion_precision (GPU, real helper)' -Kind $kind -SettleS 0 -NeedVramGb $NeedVramGb -NeedRamGb $NeedRamGb
}
$failed = @()
try {
  Set-Location -LiteralPath $helperRoot
  foreach ($arm in $Arms) {
    "=== arm $arm"
    & $exe $arm
    if ($LASTEXITCODE -ne 0) { $failed += $arm }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
if ($failed.Count) { throw "motion precision test failed: arm(s) $($failed -join ', ')" }
'MOTION PRECISION: every arm PASS'
