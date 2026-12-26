# Waves Around Wading Units (src\games\twattila\wading_waves.hpp; tests.cpp: its bars and planted faults). Needs a twattila build's include folder
# (-Include, by default build\twattila.include), the game's own shaders (-GameShaders, the pack's .cso dump; never in the repository), a
# river_normal.dds of the game's (-Waves) and a recorded river (-River: tw_water_light's prepare.py's folder with prepare.py's two more files).
# Everything it writes goes to -OutDir, in the maintainer's excluded folder. 3840 x 2160, on the card under a shared ticket of tools\tw's GPU lock.
param([string]$Include = '', [string]$Lab = '', [string]$OutDir = '', [string]$Waves = '', [string]$River = '',
  [string]$GameShaders = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso', [switch]$NoBuild, [switch]$BuildOnly)
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($Lab -eq '') { $Lab = Join-Path $tools 'testbin\scratch\coord_1218\night_1221\water_caustics' }
if ($Include -eq '') { $Include = Join-Path $repoRoot 'build\twattila.include' }
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $tools 'testbin\scratch\coord_1218\night_1221\waf\runs') (Split-Path -Leaf $repoRoot) }
if ($Waves -eq '') { $Waves = Join-Path $Lab 'tex\river_old.dds' }
if ($River -eq '') { $River = Join-Path $tools 'testbin\scratch\coord_1218\night_1221\waf\river' }
$external = Join-Path $repoRoot 'external'
foreach ($path in @((Join-Path $Include 'embed\wading_waves_step.h'), $Waves, $GameShaders, (Join-Path $River 'sky.bin'))) {
  if (-not (Test-Path -LiteralPath $path)) { throw "missing $path" }
}
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$exe = Join-Path $OutDir 'wading_waves.exe'
if (-not $NoBuild) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  . (Join-Path $PSScriptRoot '..\addon_rows.ps1')
  Write-AddonRows $repoRoot $OutDir
  & python -I -B (Join-Path $tools 'lab\build_lock.py') run -- 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj `
    /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $repoRoot /I $Include /I $OutDir /I "$external\reshade" `
    /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$PSScriptRoot\tests.cpp" "/Fe:$exe" `
    /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib `
    d3dcompiler.lib dxguid.lib | Out-Host
  if ($LASTEXITCODE -ne 0) { throw 'tests.cpp did not build' }
}
if ($BuildOnly) { exit 0 }
Import-Module (Join-Path $tools 'lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_wading_waves (GPU)' -Kind shared -SettleS 0 -NeedVramGb 4 -NeedRamGb 5
try {
  $arguments = @((Join-Path $repoRoot 'src\games\twattila'), $GameShaders, $Waves, $River, $OutDir)
  & $exe @arguments | Tee-Object -FilePath (Join-Path $OutDir 'last_run.txt')
  $code = $LASTEXITCODE
} finally {
  Exit-GpuLock -Record $record
}
if ($code -ne 0) { throw "WADING WAVES: failed ($code)" }
'WADING WAVES: passed'
