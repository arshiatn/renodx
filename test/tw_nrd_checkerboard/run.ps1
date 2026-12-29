# Half the paths with NRD's checkerboard (tests.cpp): which pixels, by the helper's, RTXDI's and NRD's texts, on the card, with two planted faults.
# -Out: the test program's folder. -CompileOnly / -NoCompile: the build alone, the run alone.
param([string]$Out = '', [switch]$CompileOnly, [switch]$NoCompile)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Out -eq '') { $Out = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_nrd_checkerboard' }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$rtxdi = Join-Path $root 'build\downloads\rtxdi\extracted\RTXDI-Library-b67f61cd'
$nrd = Join-Path $root 'build\downloads\nrd\NRD_94d2fa2_mix'
if (-not $NoCompile) {
  $dxc = Get-ChildItem 'C:\Program Files (x86)\Windows Kits\10\bin\*\x64\dxc.exe' | Sort-Object FullName | Select-Object -Last 1
  & $dxc.FullName -nologo -T cs_6_0 -E main -HV 2021 -I "$root\build\downloads\nrd\NRD\_Build\_deps\mathlib-src" -I "$rtxdi\Include" -Fo "$Out\fields.dxil" "$PSScriptRoot\fields.cs_6_0.hlsl"
  if ($LASTEXITCODE -ne 0) { throw 'shader compile failed' }
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Push-Location $Out
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT -I "$nrd\Include" -I "$rtxdi\Include" "$PSScriptRoot\tests.cpp" "$rtxdi\Source\RtxdiUtils.cpp" /Fe:tests.exe /link d3d12.lib dxgi.lib
  $built = $LASTEXITCODE
  Pop-Location
  if ($built -ne 0) { throw 'test compile failed' }
}
if ($CompileOnly) { exit 0 }
Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_nrd_checkerboard' -Kind shared -SettleS 0 -NeedVramGb 1 -NeedRamGb 1
try { & "$Out\tests.exe" "$Out\fields.dxil" | Tee-Object "$Out\last_run.txt"; $code = $LASTEXITCODE } finally { $null = Exit-GpuLock -Record $record }
exit $code
