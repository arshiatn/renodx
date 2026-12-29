# Fewer paths than pixels and the even first direction under Ray Reconstruction (tests.cpp): NVIDIA's pattern and generator as the
# helper calls them, against known answers, on the card, with planted faults.
# -Out: the test program's folder. -CompileOnly / -NoCompile: the build alone, the run alone.
param([string]$Out = '', [switch]$CompileOnly, [switch]$NoCompile)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Out -eq '') { $Out = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_rt_sub_sampling' }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$rtxpt = Join-Path $root 'build\downloads\rtxpt\extracted\RTXPT-303b408a\Rtxpt\Shaders'
if (-not $NoCompile) {
  & "$root\bin\dxc.exe" -nologo -T cs_6_5 -E main -O3 -D TARGET_D3D12 -I $rtxpt -Fo "$Out\pixels.dxil" "$PSScriptRoot\pixels.cs_6_5.hlsl"
  if ($LASTEXITCODE -ne 0) { throw 'shader compile failed' }
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Push-Location $Out
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT "$PSScriptRoot\tests.cpp" /Fe:tests.exe /link d3d12.lib dxgi.lib bcrypt.lib
  $built = $LASTEXITCODE
  Pop-Location
  if ($built -ne 0) { throw 'test compile failed' }
}
if ($CompileOnly) { exit 0 }
Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_rt_sub_sampling' -Kind shared -SettleS 0 -NeedVramGb 1 -NeedRamGb 1
try { & "$Out\tests.exe" "$Out\pixels.dxil" | Tee-Object "$Out\last_run.txt"; $code = $LASTEXITCODE } finally { $null = Exit-GpuLock -Record $record }
exit $code
