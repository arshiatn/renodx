# Attila's trees in the rays against the picture's (tests.cpp), on the GPU through the add-on's own Capture. Needs the
# Attila add-on's embedded shaders (<Tree>\build\twattila.include, after renodx-twattila.addon64) and meshes.py's file.
# -Meshes: that file. -OutDir: where the test exe is built and run (ATN's antivirus-excluded test folder, tools\tw\testbin).
# -Tree: the tree whose twattila\rt_core.hpp is tested (default this one); -Include: its embedded shaders' folder;
# -Base: a tree before R-2601 (its table's fields alone: the test must fail there).
# -Step build | run: the two parts alone (the build queue's part: build). The run holds a shared ticket of tools/tw's GPU
# lock (measured peaks: 1.6 GB of video memory, 0.6 GB of RAM).
param([Parameter(Mandatory = $true)][string]$OutDir, [Parameter(Mandatory = $true)][string]$Meshes, [string]$Tree = '', [string]$Include = '',
      [switch]$Base, [ValidateSet('both', 'build', 'run')][string]$Step = 'both')
$ErrorActionPreference = 'Stop'
$testRoot = $PSScriptRoot
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Tree -eq '') { $Tree = $repairRoot }
if ($Include -eq '') { $Include = Join-Path $Tree 'build\twattila.include' }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $OutDir
  $defines = @()
  if ($Base) { $defines = @('/DPLANT_BASE') }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations @defines /I $Tree /I $repairRoot /I $Include /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" "$testRoot\tests.cpp" /Fe:plant_rays.exe /link /OPT:REF /OPT:ICF "$repairRoot\external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'Plant rays test compile failed' }
  if ($Step -eq 'build') { exit 0 }
}
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_plant_rays (GPU)' -Kind shared -SettleS 0 -NeedVramGb 3 -NeedRamGb 3
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  & (Join-Path $OutDir 'plant_rays.exe') $Meshes | Tee-Object -FilePath (Join-Path $OutDir 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'Plant rays test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
