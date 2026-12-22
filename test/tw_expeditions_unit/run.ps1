# A UE game's own tests (src/games/<Game>/tests, no CMake target; Expeditions: Rome's by default, Tales of Arise's through
# test/tw_tales_unit): each compiled with clang-cl as its header says (the add-on's generated headers from
# build\<Game>.include: configure and build the add-on first) and run with the add-on's source folder (the shader tests
# read it). -OutDir: where the exes are built and run (ATN's antivirus-excluded test folder, tools\tw\testbin); else
# build\. -Tests: a subset (file names without .cpp, A,B). Each test holds a shared ticket of tools/tw's GPU
# lock (-Lock: another lock file; '' = the default gpu_job.lock); Tales' sdr_ramp runs its WARP arm and, with --gpu,
# its GPU arm (R-368) under that ticket. Rome's tests that judge no shader (addon_*, constant_readback*, performance,
# temporal_capture_smoke) still make a WARP device themselves. -CompileOnly / -RunOnly: the two halves apart (the first
# inside the build lock, which must not wait for the GPU's). -Extra: more arguments for the tests (A,B). -Warp (or RENODX_TW_TEST_WARP=1): on WARP
# (CPU), no lock, sdr_ramp's WARP arm only. -NoLock: the caller already holds the GPU lock (gpu_lock.py has no
# re-entry: it would wait on itself).
param([string]$OutDir = '', [string]$Tests = '', [string]$Game = 'expeditionsrome', [string]$Lock = '', [switch]$Warp,
      [switch]$NoLock, [switch]$CompileOnly, [switch]$RunOnly, [string]$Extra = '')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\part_names.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$source = Join-Path $repairRoot "src\games\$Game"
$testBuild = Join-Path $(if ($OutDir) { $OutDir } else { Join-Path $repairRoot 'build' }) "tw_${Game}_unit"
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$external = Join-Path $repairRoot 'external'
if (-not (Get-ChildItem -LiteralPath (Join-Path $external 'reshade') -Force -ErrorAction SilentlyContinue)) { $external = 'D:\Dev\renodx\external' }
$generated = Join-Path $repairRoot "build\$Game.include"
if (-not (Test-Path -LiteralPath (Join-Path $generated 'embed\shaders.h'))) { throw "No $generated\embed\shaders.h: build the $Game target first" }
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null

$includes = @("/I$repairRoot", "/I$generated", "/I$external\Detours\include", "/I$external\json\include", "/I$external\frozen\include",
              "/I$external\gtl\include", "/I$external\DLSS\include", "/I$external\reshade", "/I$external\reshade\include")
# Detours: the add-on build's library (CMake's detours_build target writes it).
$detours = Join-Path $external 'Detours\lib.X64\detours.lib'
if (-not (Test-Path -LiteralPath $detours)) { throw "No ${detours}: build the $Game target first" }
$libraries = @('d3d11.lib', 'd3d12.lib', 'dxgi.lib', 'd3dcompiler.lib', 'user32.lib', 'advapi32.lib', 'ole32.lib', 'shell32.lib', $detours)
$names = Get-ChildItem -LiteralPath (Join-Path $source 'tests') -Filter '*.cpp' | ForEach-Object { $_.BaseName }
if ($Tests) { $names = Get-PartNames $Tests $names } else { $names = $names | Where-Object { $_ -ne 'nrd_runs' } }  # needs the helper beside its exe: by hand (its header)
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$callerWarp = $env:RENODX_TW_TEST_WARP
$Warp = $Warp -or $env:RENODX_TW_TEST_WARP -eq '1'
$lockLoaded = -not $Warp -and -not $NoLock -and -not $CompileOnly -and (Test-Path -LiteralPath $lockModule)
if ($lockLoaded) { Import-Module $lockModule -Force }
$failed = @()
foreach ($name in $names) {
  $exe = Join-Path $testBuild "$name.exe"
  if (-not $RunOnly) {
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' /nologo /std:c++20 /EHsc /MTd /DWIN32=1 /D_WINDOWS /D_DEBUG /D_ITERATOR_DEBUG_LEVEL=0 `
        /DNOMINMAX /w @includes (Join-Path $source "tests\$name.cpp") "/Fo$testBuild\$name.obj" "/Fe$exe" /link @libraries
    if ($LASTEXITCODE -ne 0) { "COMPILE FAIL $name"; $failed += $name; continue }
  }
  if ($CompileOnly) { "Compiled $name"; continue }
  $record = $null
  $arguments = @($source) + @($Extra -split ',' | Where-Object { $_ })
  if ($Warp) {
    $env:RENODX_TW_TEST_WARP = '1'
  } elseif ($NoLock) {
    "The GPU run of $name under the caller's lock (-NoLock)."
  } elseif ($lockLoaded) {
    # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
    $record = Enter-GpuLock -Script $PSCommandPath -Note "tw_${Game}_unit $name (GPU)" -Kind shared -SettleS 0 -Lock $Lock -NeedVramGb 1 -NeedRamGb 1
  } else {
    "No $lockModule`: the GPU run without the lock."
  }
  if ($Game -eq 'talesofarise' -and $name -eq 'sdr_ramp' -and -not $Warp) { $arguments += '--gpu' }
  Push-Location -LiteralPath $testBuild
  try {
    & $exe @arguments
    if ($LASTEXITCODE -ne 0) { "FAIL $name (exit $LASTEXITCODE)"; $failed += $name } else { "PASS $name" }
  } finally {
    Pop-Location
    $env:RENODX_TW_TEST_WARP = $callerWarp
    if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  }
}
if ($failed) { throw "Failed: $($failed -join ', ')" }
'All passed.'
