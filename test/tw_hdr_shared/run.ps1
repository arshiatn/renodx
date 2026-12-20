# The Total War add-ons' shared HDR code (src/games/twattila: psycho31.hlsli, frame_gamma.hlsli, swap_chain_proxy.hlsli,
# bloom_filter.hlsli, psycho35_settings.hpp) on the GPU (tests.cpp), compiled with the build's flags. amd64.
# -Step build: the shaders and the exe alone (the build queue's part: build_lock.py run -- ... -Step build); -Step run: the
# exe -Step build made, run alone; default both. The run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock
# file; '' = the default gpu_job.lock ticket, not no lock). -Warp (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock.
# -NoLock: the caller already holds the GPU lock. -OutDir: where the test is built and run (default: the maintainer's
# excluded test folder).
param([ValidateSet('both', 'build', 'run')][string]$Step = 'both', [string]$OutDir = '', [string]$Lock = '', [switch]$Warp, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_hdr_shared'
$testBuild = $(if ($OutDir) { $OutDir } else { Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_hdr_shared_amd64' })
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$v31 = Join-Path $testBuild 'v31.cso'
$control = Join-Path $testBuild 'v31_control.cso'
$withoutFit = Join-Path $testBuild 'v31_without_fit.cso'
$proxy = Join-Path $testBuild 'proxy.cso'
$bloom = Join-Path $testBuild 'bloom.cso'

if ($Step -ne 'run') {
  # The controls: psycho31.hlsli with the slider as it was (any value above 0 = the whole fit), and without the fit.
  $source = Join-Path $repairRoot 'src\games\twattila\psycho31.hlsli'
  $new = 'result = lerp(renodx::tonemap::psychov::FitToTargetGamut(result, target_gamut), result, 1.f - SI.v31_gamut_compression);'
  $text = [IO.File]::ReadAllText($source)
  if (-not $text.Contains($new)) { throw "psycho31.hlsli: the Gamut Compression blend this test's control replaces is not there" }
  $text = $text.Replace('"./psycho_test31.hlsli"', "`"$($repairRoot.Replace('\', '/'))/src/games/twattila/psycho_test31.hlsli`"")
  [IO.File]::WriteAllText((Join-Path $testBuild 'psycho31_control.hlsli'), $text.Replace($new, 'result = renodx::tonemap::psychov::FitToTargetGamut(result, target_gamut);'))
  [IO.File]::WriteAllText((Join-Path $testBuild 'psycho31_without_fit.hlsli'), $text.Replace($new, ''))

  # The build's flags (CMakeLists.txt): fxc, shader model 5.0, NDEBUG, /Gec, /O3, /Qstrip_reflect.
  $fxc = Join-Path $repairRoot 'bin\fxc.exe'
  foreach ($build in @(@($v31, 'v31', @()), @($control, 'v31', @('/D', 'CONTROL', '/I', $testBuild)),
                       @($withoutFit, 'v31', @('/D', 'WITHOUT_FIT', '/I', $testBuild)), @($proxy, 'proxy', @()),
                       @($bloom, 'bloom', @()))) {
    # fxc's warnings go to stderr: not errors here (the exit code is).
    $ErrorActionPreference = 'Continue'
    & $fxc (Join-Path $testRoot 'shared_hdr.hlsl') /T cs_5_0 /D __SHADER_TARGET_MAJOR=5 /D __SHADER_TARGET_MINOR=0 /DNDEBUG /Gec /nologo /O3 /Qstrip_reflect @($build[2]) /E $build[1] /Fo $build[0] 2>$null | Out-Null
    $ErrorActionPreference = 'Stop'
    if ($LASTEXITCODE -ne 0) { throw "fxc failed: shared_hdr.hlsl ($($build[0]))" }
  }

  $external = Join-Path $repairRoot 'external'
  if (-not (Get-ChildItem -LiteralPath (Join-Path $external 'reshade') -Force -ErrorAction SilentlyContinue)) { $external = 'D:\Dev\renodx\external' }
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $testBuild
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $repairRoot /I "$external\reshade" /I "$external\reshade\include" /I "$external\frozen\include" "$testRoot\tests.cpp" /Fe:hdr_shared.exe /link /OPT:REF /OPT:ICF user32.lib d3d11.lib
  if ($LASTEXITCODE -ne 0) { throw 'Shared HDR test compile failed' }
  if ($Step -eq 'build') { exit 0 }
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
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_hdr_shared (GPU)' -Kind shared -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  & (Join-Path $testBuild 'hdr_shared.exe') $v31 $control $withoutFit $proxy $bloom
  if ($LASTEXITCODE -ne 0) { throw 'Shared HDR test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
