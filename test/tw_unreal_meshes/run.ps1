# Unreal's instanced meshes in the rays: tests.cpp (rt_core.hpp, the helper's rt_place), the same over the planted faults, and rays.cpp
# (Tales of Arise's rays inside the game). Needs the talesofarise add-on's embedded shaders (<Tree>\build\talesofarise.include).
# The table (finder.cpp, table.py) is by hand: their headers.
# -OutDir: where the test exes are built and run (ATN's antivirus-excluded test folder, tools\tw\testbin).
# -Shaders: the folders with the two games' .cso files, with ; between them (the card's part needs them).
# -Step build | card: one part alone (build: the build queue's; card: a small shared ticket of tools/tw's GPU lock).
# -Tools: the folder of dxc.exe, fxc.exe and clang-cl.exe (default: bin\ and LLVM's).
param([Parameter(Mandatory = $true)][string]$OutDir, [string]$Shaders = '', [string]$Tools = '', [ValidateSet('all', 'build', 'card')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_fault_run.ps1')
$testRoot = $PSScriptRoot
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$bin = if ($Tools) { $Tools } else { Join-Path $repairRoot 'bin' }
$clang = if ($Tools) { Join-Path $Tools 'clang-cl.exe' } else { 'C:\Program Files\LLVM\bin\clang-cl.exe' }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
if ($Step -in 'all', 'build') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  $fxc = if ($Tools) { Join-Path $Tools 'fxc.exe' } else { (Get-Command fxc.exe).Source }
  Set-Location -LiteralPath $OutDir
  & python -I "$testRoot\shaders.py" $repairRoot $OutDir (Join-Path $bin 'dxc.exe') $fxc
  if ($LASTEXITCODE -ne 0) { throw 'Unreal meshes shaders failed' }
  $common = @('--target=x86_64-pc-windows-msvc', '/nologo', '/std:c++20', '/EHsc', '/O2', '/MT', '/bigobj', '/DNOMINMAX', '/DWIN32=1', '-Wno-deprecated-declarations')
  $includes = @('/I', $repairRoot, '/I', $OutDir, '/I', "$repairRoot\build\talesofarise.include") + @('reshade', 'frozen\include', 'Detours\include', 'gtl\include' | ForEach-Object { '/I', "$repairRoot\external\$_" })
  $libraries = @('/link', '/OPT:REF', '/OPT:ICF', "$repairRoot\external\Detours\lib.X64\detours.lib", 'user32.lib', 'advapi32.lib', 'd3d11.lib', 'd3d12.lib', 'dxgi.lib', 'd3dcompiler.lib', 'dxguid.lib')
  # The faults' headers stand first; what they include by a relative path is found beside the real ones.
  $faults = @('/I', "$OutDir\faults") + $includes + @('/I', "$repairRoot\src\games\twattila", '/I', "$repairRoot\src\games\talesofarise_dlss")
  & $clang @common @includes "$testRoot\tests.cpp" /Fe:unreal_meshes.exe /Fo:unreal_meshes.obj @libraries
  if ($LASTEXITCODE -ne 0) { throw 'Unreal meshes test compile failed' }
  & $clang @common /DUNREAL_FAULTS @faults "$testRoot\tests.cpp" /Fe:unreal_faults.exe /Fo:unreal_faults.obj @libraries
  if ($LASTEXITCODE -ne 0) { throw 'Unreal meshes faults compile failed' }
  & $clang @common @faults "$testRoot\rays.cpp" /Fe:unreal_rays.exe /Fo:unreal_rays.obj @libraries
  if ($LASTEXITCODE -ne 0) { throw 'Unreal meshes rays compile failed' }
}
if ($Step -in 'all', 'card') {
  $lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
  $record = $null
  if (Test-Path -LiteralPath $lockModule) {
    Import-Module $lockModule -Force
    $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_unreal_meshes (GPU)' -Kind shared -SettleS 0 -NeedVramGb 1 -NeedRamGb 2
  } else {
    "No $lockModule`: the GPU run without the lock."
  }
  $failed = @()
  try {
    foreach ($name in 'unreal_meshes', 'unreal_faults', 'unreal_rays') {
      Invoke-Fault $name {
        $run = Start-Process -FilePath (Join-Path $OutDir "$name.exe") -ArgumentList ($Shaders -split ';' | ForEach-Object { "`"$_`"" }) -WorkingDirectory $OutDir -NoNewWindow -PassThru -RedirectStandardOutput (Join-Path $OutDir "$name.txt")
        $null = $run.Handle
        if (-not $run.WaitForExit(120000)) { $run.Kill(); throw "$name`: over 2 minutes" }
        $global:LASTEXITCODE = $run.ExitCode
      } -IsFault ($name -eq 'unreal_faults')
      if ($LASTEXITCODE -ne 0) { $failed += "$name (exit $LASTEXITCODE)" }
    }
  } finally {
    if ($record) { Exit-GpuLock -Record $record }
  }
  if ($failed) { throw "Failed: $($failed -join ', ')" }
  'All passed.'
}
