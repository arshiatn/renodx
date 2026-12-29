# A DLSS-G runtime error stops frame generation until the player changes a setting (tests.cpp): the real helper of -Helper (a
# folder with renodx-tw-dlaa64.exe, Streamline's and NVIDIA's DLLs) on a desktop of its own. Under a shared ticket of
# tools/tw's GPU lock. -Source: another tree (a commit before R-2382) with its -Helper: the control, whose E1 must fail.
param([Parameter(Mandatory)][string]$Helper, [string]$Source = '', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$env:RENODX_TW_TEST_NO_NEWER_MODELS = '1'  # no newer models from NVIDIA between two runs (the helper it starts)
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$sourceRoot = if ($Source -ne '') { (Resolve-Path -LiteralPath $Source).Path } else { $repairRoot }
$realRoot = (Resolve-Path -LiteralPath $Helper).Path
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $realRoot
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $sourceRoot /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" "$PSScriptRoot\tests.cpp" /Fo:fg_error_stop.obj /Fe:fg_error_stop.exe /link user32.lib d3d11.lib dxgi.lib
if ($LASTEXITCODE -ne 0) { throw 'FG error stop test compile failed' }
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if (-not $NoLock -and (Test-Path -LiteralPath $lockModule)) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_fg_error_stop (GPU)' -Kind shared -SettleS 0
}
try {
  & (Join-Path $realRoot 'fg_error_stop.exe')
  $code = $LASTEXITCODE
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
if ($Source -ne '') {
  if ($code -ne 1) { throw "CONTROL: NOT PROVEN (exit $code)" }
  'CONTROL: the form before failed, as it must'
} elseif ($code -ne 0) {
  throw "FG error stop test: exit $code (1 failed, 2 not run)"
}
exit 0  # the last planted fault ended its program with an error, as it must
