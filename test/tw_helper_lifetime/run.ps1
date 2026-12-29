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
  # R-2322 Y19: a folder with a helper built with CONTROL_WHOLE_ON_R8: `--real old` there must FAIL (RT_REFLECTION_WHOLE
  # kept on an R8_UNORM specular occlusion, no refusal line), after this one's pass.
  [string]$ControlWholeHelper = '',
  # R-3547: a folder with a helper built with CONTROL_REFLECTIONS_FILL: `--real order` there must FAIL (reflections asked before the
  # Light Bounce fill the light cache from last frame's picture: nothing learned), after this one's pass. -FillOrder: `--real order`
  # alone, with its control.
  [string]$ControlFillHelper = '',
  [switch]$FillOrder,
  # A folder with a helper built with CONTROL_REMOVED_RAYS and CONTROL_FSR_AGILITY: `--real cards` there must run FSR on the Agility
  # SDK's D3D12 and then FAIL (a removed device's answer taken for the card's), after this one's pass.
  [string]$ControlCardsHelper = '',
  # With -RealHelper: only `--real cards` (and its control).
  [switch]$CardsOnly,
  # R-2783: a folder with a helper whose view of last frame's colour is R32_FLOAT whatever the texture is (R11G11B10F's own texel size:
  # an RGBA16F one could make the card read past the texture; R11G11B10F can not be viewed as either): `--real narrow` there must
  # FAIL (the debug layer's message), after this one's pass. -Narrow: `--real narrow` alone, with its control.
  [string]$ControlViewHelper = '',
  [switch]$Narrow,
  # R-2383: a folder with a helper built with CONTROL_SKY_MAP: `--real sky` there must FAIL with each of its ten planted faults
  # (RENODX_TW_CONTROL_SKY_MAP, rt_d3d12.hpp SkyFault), after this one's pass.
  [string]$ControlSkyHelper = '',
  # With -RealHelper: only the sky's map (`--real sky`) and its faults. Also one of the test's own (with -ControlSkyHelper, on this one's
  # helper): half of the sky cube's side asked for (RENODX_TW_TEST_HALF_SKY, WIRING).
  [switch]$SkyMap,
  # The runs hold a shared ticket of tools/tw's GPU lock. -NoLock: the caller already holds it. -BuildOnly / -RunOnly: one
  # half (a build slot is not held while the run waits for its ticket).
  [switch]$NoLock,
  [switch]$BuildOnly,
  [switch]$RunOnly,
  # Planted instead of the whole run (built from a copy of the headers, the repository untouched): guide_format, the bridge's specular
  # albedo guide in 8 bits; reconstruction_latched, a DLSS that could not start keeps Ray Reconstruction off too, whatever is chosen
  # later; reconstruction_loops, it is asked for with every choice that has it; reconstruction_first_frame, a frame without its guides
  # counts at once; reconstruction_second_frame, a second one in a row does; reconstruction_late_word, a late word of such a frame counts for
  # the next one; reconstruction_count_stays, a frame counted before the player's next choice counts behind it too;
  # reconstruction_guides_alone, only rays that have its guides beside FSR bring it back. The test must stop at its own line.
  [ValidateSet('', 'guide_format', 'reconstruction_latched', 'reconstruction_loops', 'reconstruction_first_frame', 'reconstruction_second_frame',
               'reconstruction_late_word', 'reconstruction_count_stays', 'reconstruction_guides_alone')][string]$Fault = ''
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
if ($Fault) { $testBuild = Join-Path $testBuild $Fault }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
$sourceRoot = $repairRoot
# Each fault: the right text (once in dlaa_bridge.hpp), the planted one, the check that must fail.
$faults = @{
  guide_format = @('make(DXGI_FORMAT_R11G11B10_FLOAT, &bridge.specular_albedo,', 'make(DXGI_FORMAT_R8G8B8A8_UNORM, &bridge.specular_albedo,',
                   "FAIL: both albedo guides in RTXPT's format")
  reconstruction_latched = @('(refusal.refused == DLSS_REFUSED_START && choice.ray_reconstruction != 0', '(false && choice.ray_reconstruction != 0',
                             'FAIL: Ray Reconstruction chosen: asked for though DLSS could not start')
  reconstruction_loops = @(' && refusal.choice.ray_reconstruction == 0)) {', ')) {',
                           'FAIL: neither can start: not asked again, whatever the player chooses')
  reconstruction_first_frame = @('&& (bridge.shared->dlss_refused == DLSS_REFUSED_START || !refusal.spared)', '&& false',
                                 "FAIL: one frame without Ray Reconstruction's guides: DLSS's refusal ends nothing")
  reconstruction_second_frame = @('(bridge.shared->dlss_refused == DLSS_REFUSED_START || !refusal.spared)', '!refusal.spared',
                                  'FAIL: more of them in a row: a DLSS that can not start ends nothing')
  reconstruction_late_word = @('shared->dlss_refused = 0;', '', 'FAIL: nor does its word where it comes late, behind a frame with them')
  reconstruction_count_stays = @('refusal.spared = false;  // asked for again later: the count starts anew', '',
                                 'FAIL: and its first frame without them ends nothing either')
  reconstruction_guides_alone = @(' || (!refusal.rays && bridge.ray_tracing)', '', 'FAIL: rays without guides: asked for again too')
}
if ($Fault) { $sourceRoot = Join-Path $testBuild 'source' }
if (-not $RunOnly) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
  $triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
  if ($Fault) {
    foreach ($folder in 'src\games\twattila', 'src\utils', 'src\mods') {
      & robocopy (Join-Path $repairRoot $folder) (Join-Path $sourceRoot $folder) *.hpp *.h /S /NFL /NDL /NJH /NJS /NP | Out-Null
      if ($LASTEXITCODE -ge 8) { throw "robocopy $folder failed ($LASTEXITCODE)" }
    }
    $header = Join-Path $sourceRoot 'src\games\twattila\dlaa_bridge.hpp'
    $text = [IO.File]::ReadAllText($header)
    $right, $planted = $faults[$Fault][0, 1]
    if (([regex]::Matches($text, [regex]::Escape($right))).Count -ne 1) { throw "'$right' is not in dlaa_bridge.hpp once" }
    [IO.File]::WriteAllText($header, $text.Replace($right, $planted))
  }
  # /LARGEADDRESSAWARE as the 32-bit games' own exes: the set's 512 MB vertex texture beside the test's own in 2 GB of addresses failed at random.
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $sourceRoot /I $repairRoot /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" "$testRoot\tests.cpp" /Fe:helper_lifetime.exe /link /OPT:REF /OPT:ICF /LARGEADDRESSAWARE user32.lib d3d11.lib d3d12.lib dxgi.lib
  if ($LASTEXITCODE -ne 0) { throw 'Helper lifetime regression compile failed' }
}
if ($BuildOnly) { return }
. (Join-Path $PSScriptRoot '..\tw_ask_for_card.ps1')
# One run of the test at a time, ended after $Minutes (more than twice a quiet PC's: a step that never comes ends the test by
# itself, after END_LIMIT). The real helper's ask for the card themselves, a group of starts at a time (tests.cpp TakeCard).
function Invoke-LifetimeTest([string]$Folder, [string[]]$Arguments, [double]$Minutes) {
  # A failed run's helper is ended with it, but holds its log until Windows has let its memory go. The next helper would then write no
  # log, and a step that waits for a line of it would never end.
  $log = Join-Path $Folder 'renodx-tw-dlaa64.log'
  $clock = [Diagnostics.Stopwatch]::StartNew()
  while (Test-Path -LiteralPath $log) {
    try { [IO.File]::Open($log, 'Open', 'ReadWrite', 'None').Dispose(); break } catch [IO.IOException] { }
    if ($clock.Elapsed.TotalMinutes -gt 2) { throw "$log is still held by the last run's helper" }
    Start-Sleep -Milliseconds 100
  }
  Invoke-AskingForCard (Join-Path $Folder 'helper_lifetime.exe') $Arguments -Note 'tw_helper_lifetime' -Minutes $Minutes -NoLock:$NoLock
}
# A helper with a planted fault. A control counts only when its own check fails (R-2322 Y30): the test stops at its first FAIL, so a
# control that fails earlier on something else proved nothing (NOT PROVEN, thrown).
function Invoke-ControlHelper($Control) {
  $controlRoot = (Resolve-Path -LiteralPath $Control.Folder).Path
  Copy-Item -LiteralPath (Join-Path $testBuild 'helper_lifetime.exe') -Destination $controlRoot -Force
  $output = @(Invoke-LifetimeTest $controlRoot @('--real', $Control.Mode) 15)
  $output
  if ($LASTEXITCODE -eq 0) { throw "CONTROL: the $($Control.Define) helper passed '--real $($Control.Mode)'" }
  if (-not @($output | Where-Object { $_.StartsWith($Control.Line) }).Count) {
    throw "CONTROL $($Control.Define): NOT PROVEN, the regression failed before its own check ('$($Control.Line)' missing)"
  }
  if ($Control.Mode -eq 'cards' -and -not @($output | Where-Object { $_ -match "^  FSR: AMD FSR Upscaling .* active.*, on the Agility SDK's D3D12" }).Count) {
    throw 'CONTROL CONTROL_FSR_AGILITY: FSR did not run on the Agility SDK''s D3D12'
  }
  "CONTROL $($Control.Define): '--real $($Control.Mode)' failed on its own check, as it must"
}
# The fake helper's, 16 to 80 pixel sets and no shader, stand on the card from beginning to end: one small ticket for them.
$record = if ($RealHelper -eq '') { Enter-CardTicket 'tw_helper_lifetime fake helper' 1 1 -NoLock:$NoLock }
try {
  if ($RealHelper -ne '') {
    $realRoot = (Resolve-Path -LiteralPath $RealHelper).Path
    if (-not (Test-Path -LiteralPath (Join-Path $realRoot 'renodx-tw-dlaa64.exe'))) { throw "No renodx-tw-dlaa64.exe in $realRoot" }
    Copy-Item -LiteralPath (Join-Path $testBuild 'helper_lifetime.exe') -Destination $realRoot -Force
    if (-not $DelayedWarm -and -not $FillOrder) {
      Invoke-LifetimeTest $realRoot @('--real', 'sky') 8
      if ($LASTEXITCODE -ne 0) { throw 'Real helper sky map regression failed' }
    }
    if ($ControlSkyHelper -ne '') {
      $controlRoot = (Resolve-Path -LiteralPath $ControlSkyHelper).Path
      Copy-Item -LiteralPath (Join-Path $testBuild 'helper_lifetime.exe') -Destination $controlRoot -Force
      foreach ($planted in (1..9) + 10) {  # not $fault: the parameter's, whose ValidateSet refuses a number
        $env:RENODX_TW_CONTROL_SKY_MAP = $planted
        $output = @(Invoke-LifetimeTest $controlRoot @('--real', 'sky') 8)
        $code = $LASTEXITCODE
        $env:RENODX_TW_CONTROL_SKY_MAP = $null
        $output
        $line = "FAIL: the open floor has this frame's sky"
        if ($planted -eq 5) { $line = 'FAIL: the light cache starts empty at each new form' }
        if ($planted -eq 7) { $line = "FAIL: the sky's map made once a set, its form and its fog said at each change" }
        if ($planted -eq 9) { $line = "FAIL: the debug layer silent on the sky's map and its fog" }
        if ($planted -eq 10) { $line = "FAIL: the sky's map made once a set, its form and its fog said at each change" }
        if ($code -eq 0) { throw "CONTROL_SKY_MAP ${planted}: the helper passed the sky map regression" }
        if (-not @($output | Where-Object { $_.StartsWith($line) }).Count) { throw "CONTROL_SKY_MAP ${planted}: NOT PROVEN, the regression failed before its own check ('$line' missing)" }
        "CONTROL_SKY_MAP ${planted}: the sky map regression failed on its own check, as it must"
      }
      $env:RENODX_TW_TEST_HALF_SKY = 1
      $output = @(Invoke-LifetimeTest $realRoot @('--real', 'sky') 8)
      $code = $LASTEXITCODE
      $env:RENODX_TW_TEST_HALF_SKY = $null
      $output
      if ($code -eq 0 -or -not @($output | Where-Object { $_.StartsWith("FAIL: the open floor has this frame's sky") }).Count) { throw 'Half of the sky cube''s side asked: not caught by its own line' }
      "Half of the sky cube's side asked: the sky map regression failed on its own check, as it must"
    }
    if ($SkyMap) { exit 0 }  # the last fault ended its program with an error, as it must
    if (-not $DelayedWarm -and -not $CardsOnly -and -not $Narrow) {
      # Reflections before the Light Bounce, Ryse's, Divinity 2's and Tales' order.
      Invoke-LifetimeTest $realRoot @('--real', 'order') 8
      if ($LASTEXITCODE -ne 0) { throw 'Real helper fill order regression failed' }
      if ($ControlFillHelper -ne '') {
        Invoke-ControlHelper @{ Folder = $ControlFillHelper; Define = 'CONTROL_REFLECTIONS_FILL'; Mode = 'order'
                                Line = 'FAIL: the Light Bounce fills the light cache, not the reflections before it' }
      }
    }
    if ($FillOrder) { exit 0 }  # its control ended its program with an error, as it must
    $counts = @('--real', $Cold, $Warm) + @($Remakes | Where-Object { $_ -gt 0 })
    if (-not $DelayedWarm -and -not $CardsOnly -and -not $Narrow) {
      Invoke-LifetimeTest $realRoot $counts (10 + 2 * ($Cold + $Warm))
      if ($LASTEXITCODE -ne 0) { throw 'Real helper regression failed' }
    }
    if (-not $CardsOnly -and -not $Narrow) {
      Invoke-LifetimeTest $realRoot @('--real', $Cold, $Warm, 'delayed') 15
      if ($LASTEXITCODE -ne 0) { throw 'Real helper delayed-warm regression failed' }
      # R-2322 Y1: older addons' blocks (v20 up to the one before this), a Light Bounce and a reflections request each; Y19: this addon's
      # without the environment, RT_REFLECTION_WHOLE refused on its R8_UNORM occlusion.
      Invoke-LifetimeTest $realRoot @('--real', 'old') 15
      if ($LASTEXITCODE -ne 0) { throw 'Real helper older-addon regression failed' }
      # The upscaler turned Off while the rays go on (IdleTest).
      Invoke-LifetimeTest $realRoot @('--idle') 8
      if ($LASTEXITCODE -ne 0) { throw 'Real helper upscaler-off regression failed' }
    }
    if (-not $Narrow) {
      Invoke-LifetimeTest $realRoot @('--real', 'cards') 15
      if ($LASTEXITCODE -ne 0) { throw 'Real helper other-cards regression failed' }
    }
    if (-not $CardsOnly) {
      # R-2783: an R11G11B10F colour, on D3D12's debug layer.
      Invoke-LifetimeTest $realRoot @('--real', 'narrow') 10
      if ($LASTEXITCODE -ne 0) { throw 'Real helper R11G11B10F regression failed' }
    }
    $controls = @(@{ Folder = $ControlWholeHelper; Define = 'CONTROL_WHOLE_ON_R8'; Mode = 'old'; Line = 'FAIL: RT_REFLECTION_WHOLE refused on R8_UNORM' },
                  @{ Folder = $ControlCardsHelper; Define = 'CONTROL_REMOVED_RAYS'; Mode = 'cards'
                     Line = "FAIL: a device a GPU reset took is no refusal of the card's" },
                  @{ Folder = $ControlViewHelper; Define = 'wrong view'; Mode = 'narrow'; Line = 'FAIL: the debug layer silent on an R11G11B10F colour' })
    foreach ($control in $controls) {
      if ($control.Folder -ne '') { Invoke-ControlHelper $control }
    }
    exit 0  # the last control ended its program with an error, as it must
  }
  $helperPath = Join-Path $testBuild 'renodx-tw-dlaa64.exe'
  if ($Fault) {
    Copy-Item -LiteralPath (Join-Path $testBuild 'helper_lifetime.exe') -Destination $helperPath -Force
    $output = @(Invoke-LifetimeTest $testBuild @() 10)
    $output
    if ($LASTEXITCODE -eq 0 -or -not @($output | Where-Object { $_.StartsWith($faults[$Fault][2]) }).Count) { throw "Planted fault ${Fault}: not caught by its own line" }
    "Planted fault ${Fault}: caught"
    return
  }
  if (Test-Path -LiteralPath $helperPath) { Remove-Item -LiteralPath $helperPath }
  Invoke-LifetimeTest $testBuild @('--missing') 1
  if ($LASTEXITCODE -ne 0) { throw 'Missing-helper regression failed' }
  Copy-Item -LiteralPath (Join-Path $testBuild 'helper_lifetime.exe') -Destination $helperPath
  Invoke-LifetimeTest $testBuild @() 15
  if ($LASTEXITCODE -ne 0) { throw 'Helper lifetime regression failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
