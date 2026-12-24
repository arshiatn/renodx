# Four screen shaders in their published form (tests.cpp): half-size particles, SMAA Low / Medium, frame generation's interface mask, kept bounce light. amd64.
# -OutDir: where the program is built and run. -Step build / run: one half (the build queue's part, the GPU lock's part). Never on WARP.
param([string]$OutDir = '', [ValidateSet('both', 'build', 'run')][string]$Step = 'both')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = if ($OutDir -ne '') { $OutDir } else { Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_screen_forms') (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $testBuild
  $ErrorActionPreference = 'Continue'  # clang-cl's warnings are no errors: its exit code alone
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS "$PSScriptRoot\tests.cpp" /Fe:screen_forms.exe /link d3d11.lib dxgi.lib d3dcompiler.lib dxguid.lib 2>&1 | ForEach-Object { "$_" }
  if ($LASTEXITCODE -ne 0) { throw 'screen forms test compile failed' }
  $ErrorActionPreference = 'Stop'
  if ($Step -eq 'build') { exit 0 }
}
Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_screen_forms (GPU)' -Kind 'shared' -SettleS 0 -NeedVramGb 1 -NeedRamGb 1
try {
  & (Join-Path $testBuild 'screen_forms.exe') $repairRoot
  if ($LASTEXITCODE -ne 0) { throw 'screen forms test failed' }
} finally {
  Exit-GpuLock -Record $record
}
