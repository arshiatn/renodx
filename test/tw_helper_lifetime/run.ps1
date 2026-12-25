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
  # A folder with a helper built with CONTROL_REMOVED_RAYS and CONTROL_FSR_AGILITY: `--real cards` there must run FSR on the Agility
  # SDK's D3D12 and then FAIL (a removed device's answer taken for the card's), after this one's pass.
  [string]$ControlCardsHelper = '',
  # With -RealHelper: only `--real cards` (and its control).
  [switch]$CardsOnly,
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
    $counts = @('--real', $Cold, $Warm) + @($Remakes | Where-Object { $_ -gt 0 })
    if (-not $DelayedWarm -and -not $CardsOnly) {
      Invoke-LifetimeTest $realRoot $counts (10 + 2 * ($Cold + $Warm))
      if ($LASTEXITCODE -ne 0) { throw 'Real helper regression failed' }
    }
    if (-not $CardsOnly) {
      Invoke-LifetimeTest $realRoot @('--real', $Cold, $Warm, 'delayed') 10
      if ($LASTEXITCODE -ne 0) { throw 'Real helper delayed-warm regression failed' }
      # R-2322 Y1: older addons' blocks (v20, v30, v36), a Light Bounce and a reflections request each; Y19: this addon's
      # without the environment, RT_REFLECTION_WHOLE refused on its R8_UNORM occlusion.
      Invoke-LifetimeTest $realRoot @('--real', 'old') 10
      if ($LASTEXITCODE -ne 0) { throw 'Real helper older-addon regression failed' }
    }
    Invoke-LifetimeTest $realRoot @('--real', 'cards') 10
    if ($LASTEXITCODE -ne 0) { throw 'Real helper other-cards regression failed' }
    # A control counts only when its own check fails (R-2322 Y30): the test stops at its first FAIL, so a control that fails
    # earlier on something else proved nothing (NOT PROVEN, thrown).
    $controls = @(@{ Folder = $ControlHelper; Define = 'CONTROL_ENVIRONMENT_UNGATED'; Mode = 'old'; Line = "FAIL: an older addon's block: the cube's v37 fields not read" },
                  @{ Folder = $ControlWholeHelper; Define = 'CONTROL_WHOLE_ON_R8'; Mode = 'old'; Line = 'FAIL: RT_REFLECTION_WHOLE refused on R8_UNORM' },
                  @{ Folder = $ControlCardsHelper; Define = 'CONTROL_REMOVED_RAYS'; Mode = 'cards'
                     Line = "FAIL: a device a GPU reset took is no refusal of the card's" })
    foreach ($control in $controls) {
      if ($control.Folder -eq '') { continue }
      $controlRoot = (Resolve-Path -LiteralPath $control.Folder).Path
      Copy-Item -LiteralPath (Join-Path $testBuild 'helper_lifetime.exe') -Destination $controlRoot -Force
      $output = @(Invoke-LifetimeTest $controlRoot @('--real', $control.Mode) 10)
      $output
      if ($LASTEXITCODE -eq 0) { throw "CONTROL: the $($control.Define) helper passed '--real $($control.Mode)'" }
      if (-not @($output | Where-Object { $_.StartsWith($control.Line) }).Count) {
        throw "CONTROL $($control.Define): NOT PROVEN, the regression failed before its own check ('$($control.Line)' missing)"
      }
      if ($control.Mode -eq 'cards' -and -not @($output | Where-Object { $_ -match "^  FSR: AMD FSR Upscaling .* active.*, on the Agility SDK's D3D12" }).Count) {
        throw 'CONTROL CONTROL_FSR_AGILITY: FSR did not run on the Agility SDK''s D3D12'
      }
      "CONTROL $($control.Define): '--real $($control.Mode)' failed on its own check, as it must"
    }
    return
  }
  $helperPath = Join-Path $testBuild 'renodx-tw-dlaa64.exe'
  if (Test-Path -LiteralPath $helperPath) { Remove-Item -LiteralPath $helperPath }
  Invoke-LifetimeTest $testBuild @('--missing') 1
  if ($LASTEXITCODE -ne 0) { throw 'Missing-helper regression failed' }
  Copy-Item -LiteralPath (Join-Path $testBuild 'helper_lifetime.exe') -Destination $helperPath
  Invoke-LifetimeTest $testBuild @() 10
  if ($LASTEXITCODE -ne 0) { throw 'Helper lifetime regression failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
