# Tales of Arise's rays inside the game (tests.cpp): partly met reflections, card memory full while a mesh is built, the opacity masks
# of meshes that are gone, the frame trace beside a folder that can't be made; each with its planted faults (shaders.py).
# Needs the talesofarise add-on's embedded shaders (<Tree>\build\talesofarise.include).
# -OutDir: where the test exe is built and run (ATN's antivirus-excluded test folder, tools\tw\testbin).
# -Agility: the folder of D3D12Core.dll (the Agility SDK's, as the add-on's D3D12 folder): micromaps and reordering need it.
# -Step build | card: one part alone (build: the build queue's; card: a small shared ticket of tools/tw's GPU lock).
# -Tools: the folder of dxc.exe and clang-cl.exe (default: bin\ and LLVM's).
param([Parameter(Mandatory = $true)][string]$OutDir, [string]$Agility = '', [string]$Tools = '', [ValidateSet('all', 'build', 'card')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
$testRoot = $PSScriptRoot
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$bin = if ($Tools) { $Tools } else { Join-Path $repairRoot 'bin' }
$clang = if ($Tools) { Join-Path $Tools 'clang-cl.exe' } else { 'C:\Program Files\LLVM\bin\clang-cl.exe' }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
if ($Step -in 'all', 'build') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  & python -I "$testRoot\shaders.py" $repairRoot $OutDir (Join-Path $bin 'dxc.exe')
  if ($LASTEXITCODE -ne 0) { throw 'Tales rays shaders failed' }
  # The faults' headers stand first; what they include by a relative path is found beside the real ones.
  $includes = @('/I', "$OutDir\faults", '/I', $repairRoot, '/I', $OutDir, '/I', "$repairRoot\build\talesofarise.include") + @('reshade', 'frozen\include', 'Detours\include', 'gtl\include' | ForEach-Object { '/I', "$repairRoot\external\$_" }) + @('/I', "$repairRoot\src\games\talesofarise_dlss")
  & $clang --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations @includes "$testRoot\tests.cpp" /Fe:tales_rays.exe /Fo:tales_rays.obj /link /OPT:REF /OPT:ICF "$repairRoot\external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'Tales rays test compile failed' }
}
if ($Step -in 'all', 'card') {
  if (-not (Test-Path -LiteralPath (Join-Path $Agility 'D3D12Core.dll'))) { throw "-Agility: no D3D12Core.dll in '$Agility'" }
  . (Join-Path $repairRoot 'test\tw_run_on_card.ps1')
  Invoke-OnCard -Exe (Join-Path $OutDir 'tales_rays.exe') -Arguments $Agility -Minutes 3 -VramGb 3 -RamGb 3
  if ($LASTEXITCODE -ne 0) { throw 'Tales rays test failed' }
  'All passed.'
}
