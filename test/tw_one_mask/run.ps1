# One visibility mask for GT-VBAO and GT-VBGI (R-745, tests.cpp T1) at 4K on the graphics card, under a shared ticket.
# Exit 0: the form passes. Today's two passes must FAIL (exit 1) with every control ok; exit 3: nothing judged.
# -Frames <folder> -Takes a,b: recorded frames beside the made scenes (<take>\camera.bin, depth.bin, normal.bin).
# RENODX_TW_TEST_STEP=build: compiled, not run. -SkipBuild: the built one again.
param([string]$OutDir = '', [string]$Frames = '', [string[]]$Takes = @(), [switch]$SkipBuild, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
# Test programs only in the maintainer's excluded folder.
if ($OutDir -eq '') { $OutDir = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_one_mask' }
$shaders = Join-Path $OutDir 'cso'
$exe = Join-Path $OutDir 'one_mask.exe'
if (-not $SkipBuild) {
  New-Item -ItemType Directory -Force -Path $shaders | Out-Null
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $OutDir
  # PowerShell 5.1 turns a native tool's stderr into errors under 'Stop': judged by exit codes.
  $ErrorActionPreference = 'Continue'
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /I $repairRoot `
    (Join-Path $PSScriptRoot 'tests.cpp') "/Fe:$exe" /link d3d11.lib d3dcompiler.lib dxguid.lib dxgi.lib 2>&1 | ForEach-Object { "$_" }
  if ($LASTEXITCODE -ne 0) { throw 'One mask test compile failed' }
  & $exe --compile (Join-Path $repairRoot 'src\games\twattila') $shaders 2>&1 | ForEach-Object { "$_" }
  if ($LASTEXITCODE -ne 0) { throw 'One mask test: the shaders were not compiled' }
  $ErrorActionPreference = 'Stop'
}
$arguments = @($shaders)
$Takes = @($Takes | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
if ($Frames -ne '' -and $Takes.Count -ne 0) { $arguments += @('--frames', $Frames) + $Takes }
Invoke-OnCard $exe $arguments -Minutes 4 -VramGb 3 -RamGb 3 -NoLock:$NoLock
exit $LASTEXITCODE
