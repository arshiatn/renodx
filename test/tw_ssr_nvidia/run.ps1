# NVIDIA's screen-space reflections in Attila (R-2815 S1; tests.cpp: its bars P0-P3, P5, P6 and what must fail).
# Needs a twattila build's include folder (-Include, by default build\twattila.include), NVIDIA's RTXPT and its Donut
# (-Rtxpt, -Donut: reference.py compiles her march and blur from them; nothing of hers is kept but the compiled shaders in
# -OutDir) and the game's own shaders (-GameShaders, the pack's .cso dump; never in the repository). 3840 x 2160, on the card
# under a shared ticket of tools\tw's GPU lock (never WARP); -NoLock: the caller holds it. -Time: no bars, the passes' cost.
param([string]$Include = '', [string]$OutDir = '', [string]$Rtxpt = '', [string]$Donut = '',
  [string]$GameShaders = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso', [switch]$Time, [switch]$NoLock, [switch]$NoBuild)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools'
if ($Include -eq '') { $Include = Join-Path $root 'build\twattila.include' }
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $tools 'tw\testbin\tw_ssr_nvidia') (Split-Path -Leaf $root) }
if ($Rtxpt -eq '') { $Rtxpt = Join-Path $tools 'nvsdk\RTXPT\Rtxpt' }
if ($Donut -eq '') { $Donut = Join-Path $tools 'nvsdk\newest_1221\Donut_rtxpt_pin\include' }
$external = Join-Path $root 'external'
$buildLock = Join-Path $tools 'tw\lab\build_lock.py'
. (Join-Path $PSScriptRoot '..\built_shaders.ps1')
Assert-BuiltShaders $root $Include
foreach ($path in @((Join-Path $Include 'embed\ssr_nvidia.h'), (Join-Path $Rtxpt 'Shaders\IntroSample\SSRPasses.hlsl'), $buildLock, $GameShaders)) {
  if (-not (Test-Path -LiteralPath $path)) { throw "missing $path" }
}
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$exe = Join-Path $OutDir 'ssr_nvidia.exe'
if (-not $NoBuild) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  & python -I (Join-Path $PSScriptRoot 'reference.py') $Rtxpt $Donut $OutDir | Out-Host
  if ($LASTEXITCODE -ne 0) { throw 'the reference did not compile' }
  & python -I -B $buildLock run -- 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj `
    /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $root /I $Include /I "$external\reshade" `
    /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$PSScriptRoot\tests.cpp" "/Fe:$exe" `
    /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib `
    d3dcompiler.lib dxguid.lib | Out-Host
  if ($LASTEXITCODE -ne 0) { throw 'tests.cpp did not build' }
}
$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $tools 'tw\lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_ssr_nvidia (GPU)' -Kind shared -SettleS 0 -NeedVramGb 5 -NeedRamGb 8
}
try {
  $mode = @(if ($Time) { 'time' })
  & $exe $root $OutDir $GameShaders @mode | Tee-Object -FilePath (Join-Path $OutDir $(if ($Time) { 'last_time.txt' } else { 'last_run.txt' }))
  $code = $LASTEXITCODE
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
if ($code -ne 0) { throw "SSR NVIDIA: failed ($code)" }
'SSR NVIDIA: passed'
