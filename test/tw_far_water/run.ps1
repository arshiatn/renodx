# Far Water From Waves (src\games\twattila\water_builds.hpp; tests.cpp: its bars and planted faults). Needs a twattila build's include folder
# (-Include, by default build\twattila.include), the game's own shaders (-GameShaders, the pack's .cso dump; never in the repository) and a
# river_normal.dds of the game's (-Waves). -Parent: the include folder of a build before the feature, whose guides' shader judges "no lobe, no change".
# Everything it writes goes to -OutDir, in the maintainer's excluded folder. 3840 x 2160, on the card under a shared ticket of tools\tw's GPU lock.
param([string]$Include = '', [string]$Lab = '', [string]$OutDir = '', [string]$Waves = '', [string]$Parent = '',
  [string]$GameShaders = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso', [switch]$NoBuild, [switch]$BuildOnly)
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($Lab -eq '') { $Lab = Join-Path $tools 'testbin\scratch\coord_1218\night_1221\water_caustics' }
if ($Include -eq '') { $Include = Join-Path $repoRoot 'build\twattila.include' }
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $tools 'testbin\scratch\coord_1218\night_1221\waf\runs_far') (Split-Path -Leaf $repoRoot) }
if ($Waves -eq '') { $Waves = Join-Path $Lab 'tex\river_old.dds' }
$external = Join-Path $repoRoot 'external'
foreach ($path in @((Join-Path $Include 'embed\water_moments.h'), $Waves, $GameShaders)) {
  if (-not (Test-Path -LiteralPath $path)) { throw "missing $path" }
}
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$exe = Join-Path $OutDir 'far_water.exe'
if (-not $NoBuild) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  & python -I -B (Join-Path $tools 'lab\build_lock.py') run -- 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj `
    /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $repoRoot /I $Include /I "$external\reshade" `
    /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$PSScriptRoot\tests.cpp" "/Fe:$exe" `
    /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib `
    d3dcompiler.lib dxguid.lib | Out-Host
  if ($LASTEXITCODE -ne 0) { throw 'tests.cpp did not build' }
}
if ($BuildOnly) { exit 0 }
Import-Module (Join-Path $tools 'lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_far_water (GPU)' -Kind shared -SettleS 0 -NeedVramGb 4 -NeedRamGb 5
try {
  $arguments = @((Join-Path $repoRoot 'src\games\twattila'), $GameShaders, $Waves, $OutDir)
  if ($Parent -ne '') { $arguments += (Join-Path $Parent 'embed\aa_rr_guides_models.cso') }
  & $exe @arguments | Tee-Object -FilePath (Join-Path $OutDir 'last_run.txt')
  $code = $LASTEXITCODE
} finally {
  Exit-GpuLock -Record $record
}
if ($code -ne 0) { throw "FAR WATER: failed ($code)" }
'FAR WATER: passed'
