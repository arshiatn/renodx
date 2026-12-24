# Rome II's and Thrones' cut-outs in the rays with the game's shadows off, and Rome II's Blood Splash brightness, against the
# games' own shader bytes on the card (tests.cpp: bars and controls). -Revision: another commit's add-ons (99065172e, the one
# before: it must fail), default the working tree. -Dumps: the pack dumps. -BloodPacks: the blood packs' shaders the
# dumps lack (rome2\ and thrones\, each cso\ and names.tsv as the dumps'). -CompileOnly, then -NoCompile: never the card's queue in a build slot.
param([string]$Revision = '', [string]$Dumps = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16',
  [string]$BloodPacks = "$env:USERPROFILE\.claude\projects\D--Dev-renodx\tools\tw\testbin\scratch\coord_1218\night_1221\shader_map\sets",
  [string]$BuildDir = (Join-Path "$env:USERPROFILE\.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_rome2_thrones_masks_blood" (Split-Path -Leaf (Split-Path (Split-Path $PSScriptRoot)))),
  [string]$Fxc = 'C:\Program Files (x86)\Windows Kits\10\bin\10.0.26100.0\x64\fxc.exe', [switch]$CompileOnly, [switch]$NoCompile)
$ErrorActionPreference = 'Stop'
$tree = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$arm = if ($Revision) { $Revision } else { 'tree' }
$ours = Join-Path $BuildDir "blood_$arm"
$sources = if ($Revision) { Join-Path $BuildDir "src_$arm" } else { $tree }
New-Item -ItemType Directory -Force -Path $BuildDir, $ours, $sources | Out-Null
if (-not $NoCompile) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $BuildDir
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 "$PSScriptRoot\tests.cpp" /Fe:masks_blood.exe /link /OPT:REF /OPT:ICF d3d11.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'The test did not compile' }
  if ($Revision) {
    & git -C $tree archive --format=tar -o "$sources.tar" $Revision src/games/twrome2 src/games/twattila src/games/twthronesofbritannia/addon.cpp src/shaders
    if ($LASTEXITCODE -ne 0) { throw 'git archive failed' }
    & "$env:SystemRoot\System32\tar.exe" -xf "$sources.tar" -C $sources
    if ($LASTEXITCODE -ne 0) { throw 'tar failed' }
  }
  Get-ChildItem -LiteralPath $ours -Filter '*.cso' | Remove-Item -Confirm:$false
  # The build's flags; its warnings on stderr are no errors here (the exit code is).
  $ErrorActionPreference = 'Continue'
  foreach ($shader in Get-ChildItem -LiteralPath "$sources\src\games\twrome2\shaders" -Filter 'bloodsplash*.hlsl') {
    if ($shader.Name -notmatch '_0x([0-9A-F]{8})\.(ps_\d_\d)\.hlsl$') { throw $shader.Name }
    & $Fxc -nologo -T $Matches[2] -E main -O3 -Gec -DNDEBUG -Fo "$ours\$($Matches[1]).cso" $shader.FullName 2>$null | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "fxc failed: $($shader.Name)" }
  }
  $ErrorActionPreference = 'Stop'
}
if ($CompileOnly) { return }
Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_rome2_thrones_masks_blood (GPU)' -Kind shared -NeedVramGb 1 -NeedRamGb 1 -SettleS 0
try {
  & (Join-Path $BuildDir 'masks_blood.exe') "$sources\src\games\twrome2\addon.cpp" "$sources\src\games\twthronesofbritannia\addon.cpp" $Dumps $BloodPacks $ours |
      Tee-Object -FilePath (Join-Path $BuildDir "run_$arm.txt")
  if ($LASTEXITCODE -ne 0) { throw "The test failed ($arm)" }
} finally {
  Exit-GpuLock -Record $record
}
