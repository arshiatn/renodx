# One tree at a place (tests.cpp): rt_place with far trees' cards on the card, no ray structure is built and nothing is traced.
# -OutDir: where the test is built and run. -Step build | card: one part alone (build: the build queue's; card: a small shared ticket of
# tools\tw's GPU lock). -Dxc: the compiler (default bin\dxc.exe).
param([Parameter(Mandatory = $true)][string]$OutDir, [string]$Dxc = '', [ValidateSet('all', 'build', 'card')][string]$Step = 'all', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Dxc -eq '') { $Dxc = Join-Path $repairRoot 'bin\dxc.exe' }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$exe = Join-Path $OutDir 'tree_places.exe'
if ($Step -in 'all', 'build') {
  Remove-Item -LiteralPath $exe -ErrorAction SilentlyContinue
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $OutDir
  & python -I "$PSScriptRoot\shaders.py" $repairRoot $OutDir $Dxc
  if ($LASTEXITCODE -ne 0) { throw 'tree places: shaders failed' }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $repairRoot /I $OutDir "$PSScriptRoot\tests.cpp" "/Fe:$exe" /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'tree places: compile failed' }
}
if ($Step -in 'all', 'card') {
  . (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
  Invoke-OnCard -Exe $exe -Minutes 3 -VramGb 1 -RamGb 1 -NoLock:$NoLock
  if ($LASTEXITCODE -ne 0) { throw 'tree places failed' }
}
