# Every place from this frame's eye (step P; tests.cpp: the bars), on the card at 3840 x 2160.
# Needs a twattila build's include folder (-Include, by default build\twattila.include). The program in -OutDir (by default
# the maintainer's excluded folder tools\tw\testbin\tw_eye_places\<worktree>). -Step build: compiled alone, through the build queue; run:
# what is built, under a shared ticket of the GPU lock (-NoLock: the caller holds it). -Require: the tree must have step P and its places
# from the draws' own view depth stand beside NVIDIA's (V1; -Rtxdi: the SDK's samples, whose own functions it compiles)
# and their own normals beside the triangles' planes (FN; -Donut: NVIDIA's packing).
param([string]$Rtxdi = "$env:USERPROFILE\.claude\projects\D--Dev-renodx\tools\nvsdk\RTXDI\Samples\FullSample\Shaders\GBufferHelpers.hlsli",
      [string]$Donut = "$env:USERPROFILE\.claude\projects\D--Dev-renodx\tools\nvsdk\newest_1221\donut\include\donut\shaders\utils.hlsli",
      [string]$Include = '', [string]$OutDir = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [switch]$Require, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $tools 'testbin\tw_eye_places') (Split-Path -Leaf $repairRoot) }
$external = Join-Path $repairRoot 'external'
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$exe = Join-Path $OutDir 'eye_places.exe'
if ($Step -ne 'run') {
  . (Join-Path $PSScriptRoot '..\built_shaders.ps1')
  Assert-BuiltShaders $repairRoot $Include
  if (-not (Test-Path -LiteralPath (Join-Path $Include 'embed\shaders.h'))) { throw "missing $Include\embed\shaders.h" }
  $env:PATH = "C:\Program Files (x86)\Microsoft Visual Studio\Installer;$env:PATH"
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  & python -I -B (Join-Path $tools 'lab\build_lock.py') run -- 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX `
    /DWIN32=1 -Wno-deprecated-declarations /I $repairRoot /I $Include /I "$external\reshade" /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" `
    "$PSScriptRoot\tests.cpp" "/Fe:$exe" /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'tw_eye_places did not build' }
}
if ($Step -eq 'build') { return }
if (-not (Test-Path -LiteralPath $exe)) { Write-Host "NOTHING RAN: $exe is not built: -Step build with the same -OutDir"; exit 2 }
$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $tools 'lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_eye_places (GPU)' -Kind shared -SettleS 0 -NeedVramGb 1 -NeedRamGb 1
}
try {
  $arguments = @($PSScriptRoot, (Join-Path $repairRoot 'src\games\twattila'))
  if ($Require) { $arguments += @('require', $Rtxdi, $Donut) }
  & $exe @arguments
  $code = $LASTEXITCODE
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
exit $code
