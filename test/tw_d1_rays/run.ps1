# Divinity: Original Sin EE's helper inputs and ray-traced replacements on the GPU (tests.cpp): the add-on's d1_ shaders
# compiled with the build's flags, the game's own sun pass (0xCCCB7253 DeferredDirectionalWithSSAO) reading what they
# write. The game's bytes stay out of the repo: -Census names the d1_ census's cso folder. amd64 (the game is 64-bit).
# The run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock
# ticket). -Warp (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock. -NoLock: the caller already holds the GPU lock
# (gpu_lock.py has no re-entry: it would wait on itself).
# Then the rays' scene (capture_tests.cpp: ray_tracing.hpp through the real rt_core with the game's own shaders) and the rays' shadows and
# AO with the in-game ones off (switch_tests.cpp), with the add-on's
# embedded shaders (build\divinityoriginalsinenhanced.include: build divinityoriginalsinenhanced first).
param([string]$Census = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\nontw\divinity1\census\cso'),
      [string]$Lock = '', [switch]$Warp, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_d1_rays'
$testBuild = Join-Path $repairRoot 'build\tw_d1_rays_test_amd64'
$source = Join-Path $repairRoot 'src\games\divinityoriginalsinenhanced'
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$sunPass = Join-Path $Census '0xCCCB7253.ps_5_0.cso'
if (-not (Test-Path -LiteralPath $sunPass)) { throw "The game's sun pass is not at $sunPass (-Census)" }

# The build's flags (CMakeLists.txt): fxc, shader model 5.0, NDEBUG, /Gec, /O3, /Qstrip_reflect.
$fxc = (Select-String -LiteralPath (Join-Path $repairRoot 'build\CMakeCache.txt') -Pattern '^FXC_BIN:FILEPATH=(.*)$').Matches[0].Groups[1].Value
$shaders = [ordered]@{
  'd1_upscale_inputs' = 'cs_5_0'; 'd1_upscale_output' = 'ps_5_0'; 'd1_rt_inputs' = 'cs_5_0'; 'd1_rt_guides' = 'cs_5_0'
  'd1_rt_shadow' = 'ps_5_0'; 'd1_rt_ambient' = 'ps_5_0'; 'light_bounce_vs' = 'vs_5_0'; 'd1_rt_sky' = 'cs_5_0'
  'd1_rt_bounce_apply' = 'ps_5_0'
}
$arguments = @($sunPass)
foreach ($name in $shaders.Keys) {
  $target = $shaders[$name]
  $output = Join-Path $testBuild "$name.cso"
  # fxc's warnings go to stderr: not errors here (the exit code is).
  $ErrorActionPreference = 'Continue'
  & $fxc (Join-Path $source "$name.$target.hlsl") /T $target /D __SHADER_TARGET_MAJOR=5 /D __SHADER_TARGET_MINOR=0 /DNDEBUG /Gec /nologo /O3 /Qstrip_reflect /E main /Fo $output 2>$null | Out-Null
  $ErrorActionPreference = 'Stop'
  if ($LASTEXITCODE -ne 0) { throw "fxc failed: $name" }
  $arguments += $output
}

$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $repairRoot "$testRoot\tests.cpp" /Fe:d1_rays.exe /link /OPT:REF /OPT:ICF d3d11.lib d3dcompiler.lib
if ($LASTEXITCODE -ne 0) { throw 'Divinity 1 rays test compile failed' }
foreach ($name in @('capture', 'switch')) {
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $repairRoot /I "$repairRoot\build\divinityoriginalsinenhanced.include" /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" "$testRoot\${name}_tests.cpp" "/Fe:d1_$name.exe" /link /OPT:REF /OPT:ICF advapi32.lib user32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib "$repairRoot\external\Detours\lib.X64\detours.lib"
  if ($LASTEXITCODE -ne 0) { throw "Divinity 1 $name test compile failed" }
}
# The add-on asks whether a helper lies beside it before it captures; the test answers for it, so an empty file will do.
New-Item -ItemType File -Force -Path (Join-Path $testBuild 'renodx-tw-dlaa64.exe') | Out-Null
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
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_d1_rays (GPU)' -Kind 'shared' -SettleS 0 -Lock $Lock -NeedVramGb 3 -NeedRamGb 2
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  & (Join-Path $testBuild 'd1_rays.exe') @arguments
  if ($LASTEXITCODE -ne 0) { throw 'Divinity 1 rays test failed' }
  foreach ($name in @('capture', 'switch')) {
    & (Join-Path $testBuild "d1_$name.exe") $Census
    if ($LASTEXITCODE -ne 0) { throw "Divinity 1 $name test failed" }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
