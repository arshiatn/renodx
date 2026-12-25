# A pixel's rays from the triangle the draw gave it (tests.cpp: the bars), the helper's own functions on the card.
# The program in -OutDir (by default the maintainer's excluded folder tools\tw\testbin\tw_drawn_face\<worktree>). -Step build: compiled alone,
# through the build queue; run: what is built, under a shared ticket of the GPU lock (-NoLock: the caller holds it).
# -Clusters: NVIDIA's vk_lod_clusters sample's render_shading.glsl, whose own function it compares with; -Remix: RTX Remix's, the same.
param([string]$Clusters = "$env:USERPROFILE\.claude\projects\D--Dev-renodx\tools\nvsdk\newest_1221\vk_lod_clusters\shaders\render_shading.glsl",
      [string]$Remix = "$env:USERPROFILE\.claude\projects\D--Dev-renodx\tools\nvsdk\newest_1221\dxvk-remix\src\dxvk\shaders\rtx\concept\surface\surface_interaction.slangh",
      [string]$OutDir = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $tools 'testbin\tw_drawn_face') (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$exe = Join-Path $OutDir 'drawn_face.exe'
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  & python -I -B (Join-Path $tools 'lab\build_lock.py') run -- 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX `
    "$PSScriptRoot\tests.cpp" "/Fe:$exe" /link d3d11.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'tw_drawn_face did not build' }
}
if ($Step -eq 'build') { return }
if (-not (Test-Path -LiteralPath $exe)) { Write-Host "NOTHING RAN: $exe is not built: -Step build with the same -OutDir"; exit 2 }
$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $tools 'lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_drawn_face (GPU)' -Kind shared -SettleS 0 -NeedVramGb 1 -NeedRamGb 1
}
try {
  & $exe $PSScriptRoot (Join-Path $repairRoot 'src\games\twattila') $Clusters $Remix
  $code = $LASTEXITCODE
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
exit $code
