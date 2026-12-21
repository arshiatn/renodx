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
  [string]$ControlWholeHelper = ''
)
$ErrorActionPreference = 'Stop'
# renodx-tw-dlaa64.exe is 64-bit: --real is measured from a 64-bit test.
if ($RealHelper -ne '') {
  if ($PSBoundParameters.ContainsKey('Architecture') -and $Architecture -ne 'amd64') { throw '-RealHelper needs -Architecture amd64' }
  $Architecture = 'amd64'
}
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_helper_lifetime'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
$testBuild = Join-Path $repairRoot "build\astra_helper_test_$Architecture"
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
& 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $repairRoot /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" "$testRoot\tests.cpp" /Fe:helper_lifetime.exe /link /OPT:REF /OPT:ICF user32.lib d3d11.lib d3d12.lib dxgi.lib
if ($LASTEXITCODE -ne 0) { throw 'Helper lifetime regression compile failed' }
if ($RealHelper -ne '') {
  $realRoot = (Resolve-Path -LiteralPath $RealHelper).Path
  if (-not (Test-Path -LiteralPath (Join-Path $realRoot 'renodx-tw-dlaa64.exe'))) { throw "No renodx-tw-dlaa64.exe in $realRoot" }
  Copy-Item -LiteralPath (Join-Path $testBuild 'helper_lifetime.exe') -Destination $realRoot -Force
  Set-Location -LiteralPath $realRoot
  $counts = @($Cold, $Warm) + @($Remakes | Where-Object { $_ -gt 0 })
  if (-not $DelayedWarm) {
    & (Join-Path $realRoot 'helper_lifetime.exe') --real @counts
    if ($LASTEXITCODE -ne 0) { throw 'Real helper regression failed' }
  }
  & (Join-Path $realRoot 'helper_lifetime.exe') --real $Cold $Warm delayed
  if ($LASTEXITCODE -ne 0) { throw 'Real helper delayed-warm regression failed' }
  # R-2322 Y1: older addons' blocks (v20, v30, v36), a Light Bounce and a reflections request each; Y19: this addon's
  # without the environment, RT_REFLECTION_WHOLE refused on its R8_UNORM occlusion.
  & (Join-Path $realRoot 'helper_lifetime.exe') --real old
  if ($LASTEXITCODE -ne 0) { throw 'Real helper older-addon regression failed' }
  foreach ($control in @(@{ Folder = $ControlHelper; Define = 'CONTROL_ENVIRONMENT_UNGATED' }, @{ Folder = $ControlWholeHelper; Define = 'CONTROL_WHOLE_ON_R8' })) {
    if ($control.Folder -eq '') { continue }
    $controlRoot = (Resolve-Path -LiteralPath $control.Folder).Path
    Copy-Item -LiteralPath (Join-Path $testBuild 'helper_lifetime.exe') -Destination $controlRoot -Force
    Set-Location -LiteralPath $controlRoot
    & (Join-Path $controlRoot 'helper_lifetime.exe') --real old
    if ($LASTEXITCODE -eq 0) { throw "CONTROL: the $($control.Define) helper passed the older-addon regression" }
    "CONTROL $($control.Define): the older-addon regression failed, as it must"
  }
  return
}
$helperPath = Join-Path $testBuild 'renodx-tw-dlaa64.exe'
if (Test-Path -LiteralPath $helperPath) { Remove-Item -LiteralPath $helperPath }
& (Join-Path $testBuild 'helper_lifetime.exe') --missing
if ($LASTEXITCODE -ne 0) { throw 'Missing-helper regression failed' }
Copy-Item -LiteralPath (Join-Path $testBuild 'helper_lifetime.exe') -Destination $helperPath
& (Join-Path $testBuild 'helper_lifetime.exe')
if ($LASTEXITCODE -ne 0) { throw 'Helper lifetime regression failed' }
