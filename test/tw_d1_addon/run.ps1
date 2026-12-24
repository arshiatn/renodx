# Divinity: Original Sin EE's built add-on (-Addon) under a real ReShade on the graphics card, with the game's own compiled
# shaders (tests.cpp): the light shafts' cut in Rendering Mode SDR, Local and Player Light Intensity, UI Off. -Census: the game's compiled
# shaders (not in the repo). -ReShade: a ReShade64.dll with add-on support. -OutDir: the build and run folder. -Build: only the
# compile. -NoBuild: an earlier compile's exe. A hidden window, about 10 seconds under a shared ticket of tools/tw's GPU lock.
param([Parameter(Mandatory = $true)][string]$Addon, [Parameter(Mandatory = $true)][string]$OutDir,
      [string]$Census = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\nontw\divinity1\census\cso'),
      [string]$ReShade = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\reshade_suites\reshade680_amd64\ReShade64.dll'),
      [switch]$Build, [switch]$NoBuild)
$ErrorActionPreference = 'Stop'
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
foreach ($old in 'ReShade.ini', 'ReShade.log', 'ReShadePreset.ini') { if (Test-Path -LiteralPath "$OutDir\$old") { Remove-Item -LiteralPath "$OutDir\$old" } }
Copy-Item -LiteralPath $ReShade -Destination "$OutDir\dxgi.dll" -Force
Copy-Item -LiteralPath $Addon -Destination $OutDir -Force
Set-Content -LiteralPath "$OutDir\ReShade.ini" -Encoding ascii -Value '[OVERLAY]', 'TutorialProgress=4', 'ShowClock=0'
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_d1_addon (10 s)' -Kind shared -SettleS 0 -NeedVramGb 2 -NeedRamGb 2
}
try {
  Set-Location -LiteralPath $OutDir
  & $exe $Census
  $code = $LASTEXITCODE
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
$log = Get-Content -LiteralPath "$OutDir\ReShade.log"
if (-not ($log -match '\[Divinity\]')) { throw 'the add-on did not load' }
$log | Where-Object { $_ -match '\[Divinity\]|\| ERROR \|' } | Select-Object -First 30
if ($code -ne 0) { throw "Divinity 1 add-on test failed: $code" }
'Divinity 1 add-on test: PASS'
