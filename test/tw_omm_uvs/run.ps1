# Which leaf triangles get a micromap (tests.cpp): the helper's shader against the processor's rule. amd64.
# -OutDir: where the program is built and run. -Step build / run: one half (the build queue's part, the GPU lock's part). Never on WARP.
param([string]$OutDir = '', [ValidateSet('both', 'build', 'run')][string]$Step = 'both')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = if ($OutDir -ne '') { $OutDir } else { Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_omm_uvs') (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $testBuild
  $ErrorActionPreference = 'Continue'  # clang-cl's warnings are no errors: its exit code alone
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS "$PSScriptRoot\tests.cpp" /Fe:omm_uvs.exe /link d3d12.lib dxgi.lib dxguid.lib 2>&1 | ForEach-Object { "$_" }
  if ($LASTEXITCODE -ne 0) { throw 'micromap triangles test compile failed' }
  & (Join-Path $repairRoot 'bin\dxc.exe') -nologo -T cs_6_5 -E main -O3 (Join-Path $repairRoot 'src\games\twattila\dlaa_helper\rt_omm_uvs.cs_6_5.hlsl') -Fo rt_omm_uvs.cso 2>&1 | ForEach-Object { "$_" }
  if ($LASTEXITCODE -ne 0) { throw 'rt_omm_uvs compile failed' }
  # The planted fault of part 4: a severed corner's mark not looked at.
  $helper = Join-Path $repairRoot 'src\games\twattila\dlaa_helper'
  $parts = [IO.File]::ReadAllText((Join-Path $helper 'rt_omm_uvs.cs_6_5.hlsl')) -split [regex]::Escape('any(packed == RT_SEVERED_UV)')
  if ($parts.Count -ne 2) { throw 'the planted fault: its text is not in the shader once' }
  [IO.File]::WriteAllText((Join-Path $testBuild 'no_mark.hlsl'), ($parts -join 'false'))
  & (Join-Path $repairRoot 'bin\dxc.exe') -nologo -T cs_6_5 -E main -O3 -I $helper no_mark.hlsl -Fo no_mark.cso 2>&1 | ForEach-Object { "$_" }
  if ($LASTEXITCODE -ne 0) { throw 'the planted fault: compile failed' }
  $ErrorActionPreference = 'Stop'
  if ($Step -eq 'build') { exit 0 }
}
Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_omm_uvs (GPU)' -Kind 'shared' -SettleS 0 -NeedVramGb 1 -NeedRamGb 1
try {
  & (Join-Path $testBuild 'omm_uvs.exe') (Join-Path $testBuild 'rt_omm_uvs.cso') (Join-Path $testBuild 'no_mark.cso')
  if ($LASTEXITCODE -ne 0) { throw 'micromap triangles test failed' }
} finally {
  Exit-GpuLock -Record $record
}
