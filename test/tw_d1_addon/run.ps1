# Divinity: Original Sin EE's built add-on (-Addon) under a real ReShade on the graphics card, with the game's own compiled
# shaders (tests.cpp): the light shafts' cut in Rendering Mode SDR, Local and Player Light Intensity, UI Off. -Census: the game's compiled
# shaders (not in the repo). -ReShade: a ReShade64.dll with add-on support. -OutDir: the build and run folder. -Build: only the
# compile. -NoBuild: an earlier compile's exe. A hidden window, about 10 seconds under a shared ticket of tools/tw's GPU lock.
# -Helper: the upscaler's textures while Anti-Aliasing is off instead (tests.cpp's 4), the helper (renodx-tw-dlaa64.exe and its
# DLLs) already in -OutDir, of the add-on's bridge version (dlaa_bridge.h) or a newer one: an older one refuses the add-on and
# nothing is judged; up to a few minutes where its shaders are compiled first.
# The time limit counts from the ticket on, not from the wait for it.
param([Parameter(Mandatory = $true)][string]$Addon, [Parameter(Mandatory = $true)][string]$OutDir,
      [string]$Census = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\nontw\divinity1\census\cso'),
      [string]$ReShade = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\reshade_suites\reshade680_amd64\ReShade64.dll'),
      [switch]$Build, [switch]$NoBuild, [switch]$Helper)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_stop_program.ps1')
$env:RENODX_TW_TEST_NO_NEWER_MODELS = '1'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$exe = Join-Path $OutDir 'EoCApp.exe'
if (-not $NoBuild) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $OutDir
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $repoRoot "$PSScriptRoot\tests.cpp" "/Fe:$exe" "/Fo:$OutDir\tests.obj" /link d3d11.lib d3dcompiler.lib dxgi.lib user32.lib
  if ($LASTEXITCODE -ne 0) { throw 'Divinity 1 add-on test compile failed' }
}
if ($Build) { return }
if ($Helper -and -not (Test-Path -LiteralPath "$OutDir\renodx-tw-dlaa64.exe")) { throw "-Helper: no renodx-tw-dlaa64.exe in $OutDir" }
foreach ($old in 'ReShade.ini', 'ReShade.log', 'ReShadePreset.ini') { if (Test-Path -LiteralPath "$OutDir\$old") { Remove-Item -LiteralPath "$OutDir\$old" } }
Copy-Item -LiteralPath $ReShade -Destination "$OutDir\dxgi.dll" -Force
Copy-Item -LiteralPath $Addon -Destination $OutDir -Force
Set-Content -LiteralPath "$OutDir\ReShade.ini" -Encoding ascii -Value '[OVERLAY]', 'TutorialProgress=4', 'ShowClock=0'
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_d1_addon' -Kind shared -SettleS 0 -NeedVramGb $(if ($Helper) { 3 } else { 2 }) -NeedRamGb $(if ($Helper) { 3 } else { 2 })
}
try {
  Set-Location -LiteralPath $OutDir
  $process = Start-Process -FilePath $exe -ArgumentList $(if ($Helper) { "`"$Census`"", 'helper' } else { "`"$Census`"" }) -NoNewWindow -PassThru -RedirectStandardOutput "$OutDir\tests.out" -RedirectStandardError "$OutDir\tests.err"
  $null = $process.Handle  # without it ExitCode stays empty
  if (-not $process.WaitForExit($(if ($Helper) { 600000 } else { 120000 }))) { Stop-CardProgram $process; throw 'Divinity 1 add-on test: stopped at its time limit' }
  $code = $process.ExitCode
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
Get-Content -LiteralPath "$OutDir\tests.out", "$OutDir\tests.err"
$log = Get-Content -LiteralPath "$OutDir\ReShade.log"
if (-not ($log -match '\[Divinity\]')) { throw 'the add-on did not load' }
$log | Where-Object { $_ -match '\[Divinity\]|\| ERROR \|' } | Select-Object -First 30
if ($log -match 'another bridge version') { throw "the helper in $OutDir has another bridge version than the add-on: nothing was judged" }
if ($code -ne 0) { throw "Divinity 1 add-on test failed: $code" }
'Divinity 1 add-on test: PASS'
