# Keep Buildings and Trees Out of View (R-2508): the add-on's half on the processor (cpu.cpp) and the helper's two shaders on
# the card (card.cpp; shaders.py makes them with their planted faults). The first needs the Attila add-on's embedded shaders
# (<Tree>\build\twattila.include, after renodx-twattila.addon64).
# The box pass inside the helper (rt_d3d12.hpp `kept boxes`): play tw_recordings\siege_smoke\frame_3248 with
# RENODX_TW_D3D12_DEBUG=1; day1_battle brings no new placed mesh, so it does not run there.
# -OutDir: where the test exes are built and run (ATN's antivirus-excluded test folder, tools\tw\testbin).
# -Step build | cpu | card | layer: one part alone (build: the build queue's; card: a small shared ticket of tools/tw's GPU lock; layer:
# the ray structures' bars alone under D3D12's debug layer, before the first `card` of a changed ray shader, with the card to itself).
# -Dxc: the compiler (default bin\dxc.exe).
param([Parameter(Mandatory = $true)][string]$OutDir, [string]$Dxc = '', [ValidateSet('all', 'build', 'cpu', 'card', 'layer')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_precompiled.ps1')
$testRoot = $PSScriptRoot
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Dxc -eq '') { $Dxc = Join-Path $repairRoot 'bin\dxc.exe' }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
if ($Step -in 'all', 'build') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $OutDir
  & python -I "$testRoot\shaders.py" $repairRoot $OutDir $Dxc
  if ($LASTEXITCODE -ne 0) { throw 'Kept casters shaders failed' }
  $common = @('--target=x86_64-pc-windows-msvc', '/nologo', '/std:c++20', '/EHsc', '/O2', '/MT', '/bigobj', '/DNOMINMAX', '/DWIN32=1', '-Wno-deprecated-declarations', '/I', $repairRoot)
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' @common /I $OutDir "$testRoot\card.cpp" /Fe:kept_card.exe /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'Kept casters card test compile failed' }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' @common /DKEPT_DEBUG_LAYER /I $OutDir "$testRoot\card.cpp" /Fo:kept_layer.obj /Fe:kept_layer.exe /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'Kept casters card test with the debug layer compile failed' }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' @common (Get-TreePart "$repairRoot\build\twattila.include") /I "$repairRoot\build\twattila.include" /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" "$testRoot\cpu.cpp" /Fe:kept_cpu.exe /link /OPT:REF /OPT:ICF "$repairRoot\external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'Kept casters processor test compile failed' }
}
if ($Step -in 'all', 'cpu') {
  & (Join-Path $OutDir 'kept_cpu.exe') $repairRoot | Tee-Object -FilePath (Join-Path $OutDir 'cpu.txt')
  if ($LASTEXITCODE -ne 0) { throw 'Kept casters processor test failed' }
}
if ($Step -in 'all', 'card', 'layer') {
  $layer = $Step -eq 'layer'
  $lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
  $record = $null
  if (Test-Path -LiteralPath $lockModule) {
    Import-Module $lockModule -Force
    if ($layer) {
      $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_kept_casters (GPU), rays under the debug layer: a new shader''s first run' -Kind exclusive -SettleS 0
    } else {
      $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_kept_casters (GPU)' -Kind shared -SettleS 0 -NeedVramGb 1 -NeedRamGb 1
    }
  } else {
    "No $lockModule`: the GPU run without the lock."
  }
  try {
    if ($layer) {
      & (Join-Path $OutDir 'kept_layer.exe') scratch | Tee-Object -FilePath (Join-Path $OutDir 'layer.txt')
    } else {
      & (Join-Path $OutDir 'kept_card.exe') | Tee-Object -FilePath (Join-Path $OutDir 'card.txt')
    }
    if ($LASTEXITCODE -ne 0) { throw 'Kept casters card test failed' }
  } finally {
    if ($record) { Exit-GpuLock -Record $record }
  }
}
