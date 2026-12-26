# Shogun 2's ray tracing scene, object motion and shadow mask code on the GPU (tests.cpp), its FSR hook (..\tw_shogun2_fsr\tests.cpp) and
# its frames around a pause, rows turned off and depth of field blur (..\tw_shogun2_frames\tests.cpp; its presets.py needs no build).
# -GameShaders: the folder of the game's dumped csos; -GameModule: the game's empire.retail.x64.dll (loaded without being started); both
# only read. -OutDir: where the exes are built and run; else build\. The add-on's shader headers must be built (the cmake target
# twshogun2completeedition-shaders). The scene and frames tests hold a shared ticket of tools/tw's GPU lock (-NoLock: the caller holds it).
param([Parameter(Mandatory = $true)][string]$GameShaders, [Parameter(Mandatory = $true)][string]$GameModule, [string]$OutDir = '', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testBuild = Join-Path $(if ($OutDir) { $OutDir } else { Join-Path $repairRoot 'build' }) 'tw_shogun2_scene_test'
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
$externals = "$repairRoot\external"
foreach ($test in @('scene', 'fsr', 'frames')) {
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O1 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations -Wno-macro-redefined /I $repairRoot /I "$repairRoot\build\twshogun2completeedition.include" /I "$externals\reshade" /I "$externals\frozen\include" /I "$externals\Detours\include" /I "$externals\gtl\include" /I "$externals\DLSS\include" "$repairRoot\test\tw_shogun2_$test\tests.cpp" "/Fe:shogun2_$test.exe" "/Fo:shogun2_$test.obj" /link /OPT:REF /OPT:ICF "$externals\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw "Shogun 2 $test test compile failed" }
}
& (Join-Path $testBuild 'shogun2_fsr.exe') $GameModule | Tee-Object -FilePath (Join-Path $testBuild 'last_fsr.txt')
if ($LASTEXITCODE -ne 0) { throw 'Shogun 2 FSR test failed' }
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if (-not $NoLock -and (Test-Path -LiteralPath $lockModule)) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_shogun2_scene (GPU)' -Kind shared -SettleS 0 -NeedVramGb 3 -NeedRamGb 4
}
try {
  & (Join-Path $testBuild 'shogun2_scene.exe') $GameShaders | Tee-Object -FilePath (Join-Path $testBuild 'last_scene.txt')
  if ($LASTEXITCODE -ne 0) { throw 'Shogun 2 scene test failed' }
  & (Join-Path $testBuild 'shogun2_frames.exe') $GameModule | Tee-Object -FilePath (Join-Path $testBuild 'last_frames.txt')
  if ($LASTEXITCODE -ne 0) { throw 'Shogun 2 frames test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
