# Attila's trees in the rays against the picture's (tests.cpp), on the GPU through the add-on's own Capture. Needs the
# Attila add-on's embedded shaders (<Tree>\build\twattila.include, after renodx-twattila.addon64) and meshes.py's file.
# -Meshes: that file. -OutDir: where the test exe is built and run (ATN's antivirus-excluded test folder, tools\tw\testbin).
# -Tree: the tree whose twattila\rt_core.hpp is tested (default this one); -Include: its embedded shaders' folder;
# -Base: a tree before R-2601 (its table's fields alone: the test must fail there).
# -Step build | run: the two parts alone (the build queue's part: build). The run holds a shared ticket of tools/tw's GPU
# lock (measured peaks: 1.6 GB of video memory, 0.6 GB of RAM).
# -Sway: sway.cpp in place of tests.cpp (R-2602: trunks in the wind; -Meshes: meshes.py's sway file), then its control F4 (rt_core.hpp without
# the sway weight's test, a copy of the folder's headers in -OutDir). -Game: the folder of the game's own shaders (0x77B993FD.vs_4_0.cso ...).
param([Parameter(Mandatory = $true)][string]$OutDir, [Parameter(Mandatory = $true)][string]$Meshes, [string]$Tree = '', [string]$Include = '',
      [switch]$Base, [switch]$Sway, [string]$Game = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso', [ValidateSet('both', 'build', 'run')][string]$Step = 'both')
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
  $builds = @(@{ Source = 'tests.cpp'; Exe = 'plant_rays.exe'; First = @() })
  if ($Sway) {
    $twattila = Join-Path $Tree 'src\games\twattila'
    $header = [IO.File]::ReadAllText((Join-Path $twattila 'rt_core.hpp'))
    $weight = ' && (!shader.sways || (plant != nullptr && plant->read && plant->sway > 0.f))'
    if (([regex]::Matches($header, [regex]::Escape($weight))).Count -ne 1) { throw "rt_core.hpp has no single '$weight'" }
    $reserve = 'if (runtime.dynamic_vertices + block_texels + runtime.tessellated_reserved > MAX_DYNAMIC_VERTICES)'
    if (([regex]::Matches($header, [regex]::Escape($reserve))).Count -ne 1) { throw "rt_core.hpp has no single '$reserve'" }
    $changed = Join-Path $OutDir 'weightless\src\games\twattila'
    New-Item -ItemType Directory -Force -Path $changed | Out-Null
    Copy-Item -Path (Join-Path $twattila '*.hpp'), (Join-Path $twattila '*.h') -Destination $changed -Force
    [IO.File]::WriteAllText((Join-Path $changed 'rt_core.hpp'), $header.Replace($weight, '').Replace($reserve, $reserve.Replace(' + runtime.tessellated_reserved', '')))
    $builds = @(@{ Source = 'sway.cpp'; Exe = 'plant_sway.exe'; First = @() },
                @{ Source = 'sway.cpp'; Exe = 'plant_sway_weightless.exe'; First = @('/I', (Join-Path $OutDir 'weightless'), '/I', $twattila) })
  }
  foreach ($build in $builds) {
    $first = $build.First
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations @defines @first /I $Tree /I $repairRoot /I $Include /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" "$testRoot\$($build.Source)" "/Fo:$($build.Exe).obj" "/Fe:$($build.Exe)" /link /OPT:REF /OPT:ICF "$repairRoot\external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
    if ($LASTEXITCODE -ne 0) { throw "Plant rays test compile failed ($($build.Exe))" }
  }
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
  if ($Sway) {
    $hlsl = Join-Path $Tree 'src\games\twattila'
    & (Join-Path $OutDir 'plant_sway.exe') $Meshes $Game $hlsl | Tee-Object -FilePath (Join-Path $OutDir 'last_sway.txt')
    if ($LASTEXITCODE -ne 0) { throw 'Plant sway test failed' }
    & (Join-Path $OutDir 'plant_sway_weightless.exe') $Meshes $Game $hlsl weightless | Tee-Object -FilePath (Join-Path $OutDir 'last_sway_control.txt')
    if ($LASTEXITCODE -ne 0) { throw 'Plant sway control failed (the missing test of the sway weight was not found)' }
  } else {
    & (Join-Path $OutDir 'plant_rays.exe') $Meshes | Tee-Object -FilePath (Join-Path $OutDir 'last_run.txt')
    if ($LASTEXITCODE -ne 0) { throw 'Plant rays test failed' }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
