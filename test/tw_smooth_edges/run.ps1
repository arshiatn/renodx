# Smooth Shadow Edges over a round tower, a helmet, a beam and thin walls (tests.cpp: the parts and their bars), the helper's own shaders on the card.
# The program in -OutDir (by default the maintainer's excluded folder tools\tw\testbin\tw_smooth_edges\<worktree>).
# -Step build: the program and its shaders (into the tests' store), inside a build slot of the caller's; run: what is built, under a shared ticket of
# the GPU lock (-NoLock: the caller holds it). -Layer: with Direct3D's checks. -Bin: dxcompiler.dll's and dxil.dll's folder.
param([string]$OutDir = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [string]$Bin = '', [switch]$Layer, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $tools 'testbin\tw_smooth_edges') (Split-Path -Leaf $repairRoot) }
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
$rtxdi = Join-Path $repairRoot 'build\downloads\rtxdi\extracted\RTXDI-Library-b67f61cd'
$rtxpt = Join-Path $repairRoot 'build\downloads\rtxpt\extracted\RTXPT-303b408a\Rtxpt\Shaders'
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$exe = Join-Path $OutDir 'smooth_edges.exe'
$given = @($repairRoot, $Bin, "$rtxdi\Include", $rtxpt)
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "/I$rtxdi\Include" `
    "$PSScriptRoot\tests.cpp" "$rtxdi\Source\RtxdiUtils.cpp" "/Fe:$exe" /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'tw_smooth_edges did not build' }
  & $exe @given translate
  if ($LASTEXITCODE -ne 0) { throw 'a shader of tw_smooth_edges did not compile' }
}
if ($Step -eq 'build') { return }
if (-not (Test-Path -LiteralPath $exe)) { Write-Host "NOTHING RAN: $exe is not built: -Step build with the same -OutDir"; exit 2 }
if ($Layer) { $env:TW_TEST_DEBUG_LAYER = '1' }
$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $tools 'lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_smooth_edges (GPU)' -Kind shared -SettleS 0 -NeedVramGb 4 -NeedRamGb 3
}
try {
  & $exe @given
  $code = $LASTEXITCODE
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
exit $code
