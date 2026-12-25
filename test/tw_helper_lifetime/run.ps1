param(
  [ValidateSet('x86', 'amd64')][string]$Architecture = 'x86',
  # A folder with build.ps1's renodx-tw-dlaa64.exe and its runtime DLLs: the test runs there with --real instead.
  [string]$RealHelper = '',
  [int]$Cold = 2,
  [int]$Warm = 2,
  # With -RealHelper: only the three late warm-ahead starts (RENODX_TW_TEST_WARM_DELAY_MS 25000, khc4 P4). Without it a
  # -RealHelper run also runs them after the cold / warm starts (R-752, khc4 n1: the default starts never catch a game
  # request that waits a short normal warm; about 27 s more).
  [switch]$DelayedWarm,
  # Each of the remake arms (1534.2) this often; 0: one per 20 cold or warm starts, at least one.
  [int]$Remakes = 0,
  # R-2322 Y16: a folder with a helper built with CONTROL_ENVIRONMENT_UNGATED: `--real old` there must FAIL (its v36 block's
  # cube fields read and refused), after this one's pass.
  [string]$ControlHelper = '',
  # R-2322 Y19: a folder with a helper built with CONTROL_WHOLE_ON_R8: `--real old` there must FAIL (RT_REFLECTION_WHOLE
  # kept on an R8_UNORM specular occlusion, no refusal line), after this one's pass.
  [string]$ControlWholeHelper = '',
  # R-2383: a folder with a helper built with CONTROL_SKY_MAP: `--real sky` there must FAIL with each of its five planted faults
  # (RENODX_TW_CONTROL_SKY_MAP, rt_d3d12.hpp SkyFault), after this one's pass.
  [string]$ControlSkyHelper = '',
  # With -RealHelper: only the sky's map (`--real sky`) and its faults.
  [switch]$SkyMap,
  # The runs hold a shared ticket of tools/tw's GPU lock. -NoLock: the caller already holds it. -BuildOnly / -RunOnly: one
  # half (a build slot is not held while the run waits for its ticket).
  [switch]$NoLock,
  [switch]$BuildOnly,
  [switch]$RunOnly
)
$ErrorActionPreference = 'Stop'
# renodx-tw-dlaa64.exe is 64-bit: --real is measured from a 64-bit test.
if ($RealHelper -ne '') {
  if ($PSBoundParameters.ContainsKey('Architecture') -and $Architecture -ne 'amd64') { throw '-RealHelper needs -Architecture amd64' }
  $Architecture = 'amd64'
}
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_helper_lifetime'
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_helper_lifetime_$Architecture"
$testBuild = Join-Path $testBuild (Split-Path -Leaf $repairRoot)
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
if (-not $RunOnly) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
  $triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
  # /LARGEADDRESSAWARE as the 32-bit games' own exes: the set's 512 MB vertex texture beside the test's own in 2 GB of addresses failed at random.
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $repairRoot /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" "$testRoot\tests.cpp" /Fe:helper_lifetime.exe /link /OPT:REF /OPT:ICF /LARGEADDRESSAWARE user32.lib d3d11.lib d3d12.lib dxgi.lib
  if ($LASTEXITCODE -ne 0) { throw 'Helper lifetime regression compile failed' }
}
if ($BuildOnly) { return }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
# One run of the test at a time, ended after $Minutes (more than twice a quiet PC's: a step that never comes ends the test by
# itself, after END_LIMIT).
function Invoke-LifetimeTest([string]$Folder, [string[]]$Arguments, [double]$Minutes) {
  Invoke-OnCard (Join-Path $Folder 'helper_lifetime.exe') $Arguments -Minutes $Minutes -NoLock
}
# The real helper: 4K sets, Ray Reconstruction and an empty scene (5.5 GB of video memory, 4.5 GB private measured); the fake one: 16 to 80 pixel sets, no shader.
$need = if ($RealHelper -ne '') { @(8, 7) } else { @(2, 1) }
$record = Enter-CardTicket 'tw_helper_lifetime' $need[0] $need[1] -NoLock:$NoLock
try {
  if ($RealHelper -ne '') {
    $realRoot = (Resolve-Path -LiteralPath $RealHelper).Path
    if (-not (Test-Path -LiteralPath (Join-Path $realRoot 'renodx-tw-dlaa64.exe'))) { throw "No renodx-tw-dlaa64.exe in $realRoot" }
    Copy-Item -LiteralPath (Join-Path $testBuild 'helper_lifetime.exe') -Destination $realRoot -Force
    if (-not $DelayedWarm) {
      Invoke-LifetimeTest $realRoot @('--real', 'sky') 5
      if ($LASTEXITCODE -ne 0) { throw 'Real helper sky map regression failed' }
    }
    if ($ControlSkyHelper -ne '') {
      $controlRoot = (Resolve-Path -LiteralPath $ControlSkyHelper).Path
      Copy-Item -LiteralPath (Join-Path $testBuild 'helper_lifetime.exe') -Destination $controlRoot -Force
      foreach ($fault in 1..5) {
        $env:RENODX_TW_CONTROL_SKY_MAP = $fault
        $output = @(Invoke-LifetimeTest $controlRoot @('--real', 'sky') 5)
        $code = $LASTEXITCODE
        $env:RENODX_TW_CONTROL_SKY_MAP = $null
        $output
        $line = if ($fault -eq 5) { 'FAIL: the light cache starts empty at each new form' } else { "FAIL: the open floor has this frame's sky" }
        if ($code -eq 0) { throw "CONTROL_SKY_MAP ${fault}: the helper passed the sky map regression" }
        if (-not @($output | Where-Object { $_.StartsWith($line) }).Count) { throw "CONTROL_SKY_MAP ${fault}: NOT PROVEN, the regression failed before its own check ('$line' missing)" }
        "CONTROL_SKY_MAP ${fault}: the sky map regression failed on its own check, as it must"
      }
    }
    if ($SkyMap) { exit 0 }  # the last fault ended its program with an error, as it must
    $counts = @('--real', $Cold, $Warm) + @($Remakes | Where-Object { $_ -gt 0 })
    if (-not $DelayedWarm) {
      Invoke-LifetimeTest $realRoot $counts (10 + 2 * ($Cold + $Warm))
      if ($LASTEXITCODE -ne 0) { throw 'Real helper regression failed' }
    }
    Invoke-LifetimeTest $realRoot @('--real', $Cold, $Warm, 'delayed') 15
    if ($LASTEXITCODE -ne 0) { throw 'Real helper delayed-warm regression failed' }
    # R-2322 Y1: older addons' blocks (v20, v30, v36), a Light Bounce and a reflections request each; Y19: this addon's
    # without the environment, RT_REFLECTION_WHOLE refused on its R8_UNORM occlusion.
    Invoke-LifetimeTest $realRoot @('--real', 'old') 15
    if ($LASTEXITCODE -ne 0) { throw 'Real helper older-addon regression failed' }
    # A control counts only when its own check fails (R-2322 Y30): the test stops at its first FAIL, so a control that fails
    # earlier on something else proved nothing (NOT PROVEN, thrown).
    $controls = @(@{ Folder = $ControlHelper; Define = 'CONTROL_ENVIRONMENT_UNGATED'; Line = "FAIL: an older addon's block: the cube's v37 fields not read" },
                  @{ Folder = $ControlWholeHelper; Define = 'CONTROL_WHOLE_ON_R8'; Line = 'FAIL: RT_REFLECTION_WHOLE refused on R8_UNORM' })
    foreach ($control in $controls) {
      if ($control.Folder -eq '') { continue }
      $controlRoot = (Resolve-Path -LiteralPath $control.Folder).Path
      Copy-Item -LiteralPath (Join-Path $testBuild 'helper_lifetime.exe') -Destination $controlRoot -Force
      $output = @(Invoke-LifetimeTest $controlRoot @('--real', 'old') 15)
      $output
      if ($LASTEXITCODE -eq 0) { throw "CONTROL: the $($control.Define) helper passed the older-addon regression" }
      if (-not @($output | Where-Object { $_.StartsWith($control.Line) }).Count) {
        throw "CONTROL $($control.Define): NOT PROVEN, the regression failed before its own check ('$($control.Line)' missing)"
      }
      "CONTROL $($control.Define): the older-addon regression failed on its own check, as it must"
    }
    exit 0  # the last control ended its program with an error, as it must
  }
  $helperPath = Join-Path $testBuild 'renodx-tw-dlaa64.exe'
  if (Test-Path -LiteralPath $helperPath) { Remove-Item -LiteralPath $helperPath }
  Invoke-LifetimeTest $testBuild @('--missing') 1
  if ($LASTEXITCODE -ne 0) { throw 'Missing-helper regression failed' }
  Copy-Item -LiteralPath (Join-Path $testBuild 'helper_lifetime.exe') -Destination $helperPath
  Invoke-LifetimeTest $testBuild @() 15
  if ($LASTEXITCODE -ne 0) { throw 'Helper lifetime regression failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
