# The direct-light memory with a sun in it (R-2545, step A1): the values against NVIDIA's text (presets_check.py), then the
# block filled from them (settings_tests.cpp, no card), then the
# plane bench (tests.cpp) and the sun's term against the game's own shaders (sun_tests.cpp), both on the graphics card; every planted fault must be caught. amd64.
# -Bin: the folder of dxcompiler.dll and dxil.dll. -Rtxdi: RTXDI-Library's root. -Sample, -Rtxpt: FullSample fdbd9b3 and RTXPT
# 303b408, -RtxptRtxdi: the RTXDI-Library RTXPT is built with, a14e079c, -Remix: dxvk-remix a437ee8 (all the maintainer's local
# copies, never in this repository). -Cso: the dump's cso folder (default: Attila's under
# -Bin). -Out: the test program's folder.
# -Step build / run: the two halves apart (a build slot is not held while the GPU's queue is waited for).
# Under a shared ticket of tools/tw's GPU lock, 1 GB of video memory, about 2.5 minutes (99 s + 25 s, and the lock); each program stopped after -StopAfterS.
param([string]$Bin = '', [string]$Rtxdi = '', [string]$Sample = '', [string]$Rtxpt = '', [string]$RtxptRtxdi = '', [string]$Remix = '', [string]$Cso = '', [string]$Out = '', [int]$StopAfterS = 200, [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools'
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
if ($Rtxdi -eq '') { $Rtxdi = Join-Path $repairRoot 'build\downloads\rtxdi\extracted\RTXDI-Library-b67f61cd' }
if ($Sample -eq '') { $Sample = Join-Path $tools 'nvsdk\RTXDI\Samples\FullSample' }
if ($Rtxpt -eq '') { $Rtxpt = Join-Path $tools 'nvsdk\RTXPT' }
if ($RtxptRtxdi -eq '') { $RtxptRtxdi = Join-Path $tools 'nvsdk\RTXDI-Library-a14e079c' }
if ($Remix -eq '') { $Remix = Join-Path $tools 'nvsdk\newest_1221\dxvk-remix' }
if ($Cso -eq '') { $Cso = Join-Path $Bin 'cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso' }
if ($Out -eq '') { $Out = Join-Path $tools 'tw\testbin\tw_rt_sun_light' }
if ($Step -ne 'run') {
  & python -I (Join-Path $PSScriptRoot 'presets_check.py') $Sample $Rtxdi $Rtxpt $RtxptRtxdi $Remix
  if ($LASTEXITCODE -ne 0) { throw 'A-0 failed' }
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  New-Item -ItemType Directory -Force -Path $Out | Out-Null
  Set-Location -LiteralPath $Out
  $compile = @('--target=x86_64-pc-windows-msvc', '/nologo', '/std:c++20', '/EHsc', '/O2', '/MT', '/DNOMINMAX', '/D_CRT_SECURE_NO_WARNINGS', "/I$Rtxdi\Include")
  $link = @('/link', 'd3d12.lib', 'dxgi.lib', 'dxguid.lib')
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' @compile (Join-Path $PSScriptRoot 'settings_tests.cpp') /Fe:di_settings.exe
  if ($LASTEXITCODE -ne 0) { throw 'settings compile failed' }
  & (Join-Path $Out 'di_settings.exe')
  if ($LASTEXITCODE -ne 0) { throw 'A-0 failed: the filled block' }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' @compile (Join-Path $PSScriptRoot 'tests.cpp') "$Rtxdi\Source\ReSTIRDI.cpp" "$Rtxdi\Source\RtxdiUtils.cpp" /Fe:rt_sun_light.exe @link
  if ($LASTEXITCODE -ne 0) { throw 'bench compile failed' }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' @compile (Join-Path $PSScriptRoot 'sun_tests.cpp') /Fe:sun_term.exe @link d3d11.lib d3dcompiler.lib
  if ($LASTEXITCODE -ne 0) { throw 'sun term compile failed' }
  # The probe of the sun's shadow function: compiled only, it needs the helper's scene (sun_seen_cs.hlsl). Its register must not
  # be one that the scene's shaders use.
  $taken = Select-String -Path (Join-Path $repairRoot 'src\games\twattila\dlaa_helper\*.hlsl*') -Pattern 'register\(u131\)'
  if ($taken) { throw "sun_seen_cs.hlsl's u131 is taken: $($taken[0].Path)" }
  foreach ($form in @(@('cs_6_5'), @('cs_6_9', '-D', 'OPACITY_MICROMAPS'))) {
    foreach ($fault in @(@(), @('-D', 'CONTROL_SUN_SOLID_ALL'), @('-D', 'CONTROL_SUN_SOLID_MASK'))) {
      & (Join-Path $Bin 'dxc.exe') -nologo -E main -O3 -T @form @fault -Fo (Join-Path $Out 'sun_seen.cso') (Join-Path $PSScriptRoot 'sun_seen_cs.hlsl')
      if ($LASTEXITCODE -ne 0) { throw 'sun_seen_cs.hlsl does not compile' }
    }
  }
}
if ($Step -eq 'build') { return }
$callerWarp = $env:RENODX_TW_TEST_WARP
$env:RENODX_TW_TEST_WARP = $null
Import-Module (Join-Path $tools 'tw\lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_rt_sun_light (GPU)' -Kind shared -NeedVramGb 1 -NeedRamGb 1 -SettleS 0
try {
  $tests = @(
    @{ Exe = 'rt_sun_light.exe'; Arguments = @((Join-Path $PSScriptRoot 'bench.hlsl'), $Bin, "$Rtxdi\Include", $Out) },
    @{ Exe = 'sun_term.exe'; Arguments = @((Join-Path $PSScriptRoot 'sun_cs.hlsl'), $Bin, $Cso) }
  )
  $failed = @()
  foreach ($test in $tests) {
    $log = Join-Path $Out ($test.Exe + '.txt')
    $process = Start-Process -FilePath (Join-Path $Out $test.Exe) -ArgumentList ($test.Arguments | ForEach-Object { '"' + $_ + '"' }) -NoNewWindow -PassThru -RedirectStandardOutput $log
    $handle = $process.Handle
    if (-not $process.WaitForExit($StopAfterS * 1000)) {
      $process.Kill()
      $failed += "$($test.Exe) stopped after $StopAfterS s"
    } elseif ($process.ExitCode -ne 0) {
      $failed += "$($test.Exe) failed"
    }
    Get-Content -LiteralPath $log
  }
  if ($failed.Count -ne 0) { throw ($failed -join '; ') }
} finally {
  Exit-GpuLock -Record $record
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
