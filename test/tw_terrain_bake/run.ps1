# The terrain bake (tests.cpp): the game's terrain draws drawn again from above into the levels, and the join at the hits
# against the game's own picture, with the game's shaders, on the graphics card only.
# -GameShaders / -ModShaders: the .cso folders of the vanilla and the TDD packs. -OutDir: where the test is built and run (ATN's
# antivirus-excluded test folder). -Size: the levels' texels; 4096 is what the bars hold for. -Mode: all, bars (the bars and faults
# without the other joins), debug (the first frame under D3D11's debug layer).
# -Step build / run: the build queue's part (build_lock.py run -- ... -Step build) and the run of what it made.
# The run holds a shared ticket of tools/tw's GPU lock; -NoLock: the caller holds it.
param([Parameter(Mandatory = $true)][string]$OutDir, [string]$GameShaders = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso',
      [string]$ModShaders = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\scratch\coord_1218\shader_census\packs\twattila_tdd\cso'),
      [ValidateSet(1024, 2048, 4096)][int]$Size = 2048, [ValidateSet('all', 'bars', 'debug')][string]$Mode = 'all',
      [ValidateSet('both', 'build', 'run')][string]$Step = 'both', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
Set-Location -LiteralPath $OutDir
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $OutDir
  & fxc.exe /nologo /T cs_5_0 /E main /O3 /Fo join_probe.cso "$PSScriptRoot\join_probe.cs_5_0.hlsl"
  if ($LASTEXITCODE -ne 0) { throw 'The probe did not compile' }
  & fxc.exe /nologo /T cs_5_0 /E main /O3 /DPOINTS=1 /Fo join_probe_points.cso "$PSScriptRoot\join_probe.cs_5_0.hlsl"
  if ($LASTEXITCODE -ne 0) { throw 'The points probe did not compile' }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 "$PSScriptRoot\tests.cpp" /Fe:terrain_bake.exe /link /OPT:REF /OPT:ICF d3d11.lib dxgi.lib d3dcompiler.lib dxguid.lib user32.lib
  if ($LASTEXITCODE -ne 0) { throw 'The terrain bake test did not compile' }
  if ($Step -eq 'build') { exit 0 }
}
$record = $null
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
if (-not $NoLock) {
  Import-Module $lockModule -Force
  # Measured with the first frame: 2048 0.92 GiB, 4096 3.62 GiB: the small-job lane.
  $record = Enter-GpuLock -Script $PSCommandPath -Note "tw_terrain_bake $Size $Mode (GPU)" -Kind shared -SettleS 0 -NeedVramGb $(if ($Size -eq 4096) { 4 } else { 1.5 }) -NeedRamGb 1
}
try {
  & (Join-Path $OutDir 'terrain_bake.exe') $repairRoot $GameShaders $ModShaders $Size (Join-Path $OutDir 'join_probe.cso') (Join-Path $OutDir 'join_probe_points.cso') $Mode |
    Tee-Object -FilePath (Join-Path $OutDir "last_run_${Size}_$Mode.txt")
  if ($LASTEXITCODE -ne 0) { throw 'The terrain bake test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
