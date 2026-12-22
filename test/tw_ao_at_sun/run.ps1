# Our ambient occlusion where the game draws none, and the cut-outs without a shadow pass (tests.cpp: what each line holds and its
# bar), with Attila's own addon.cpp rows, on the graphics card (about a minute).
# Needs an embedded shaders' folder of a renodx-twattila.addon64 build (-Include; build\twattila.include), two recorded frames
# (frames.py, from -Recordings) and the dumped game shaders (-Dumps: the shader packs', blood.pack's). -Tree: another tree's src (the one before the change: it has to fail).
# -Game twrome2 or twthronesofbritannia: that add-on's builds and rows (-Include: its build's folder) on the same recorded frames;
# -Revision: that commit's addon.cpp text (the one before the change: it has to fail).
# -Step build | run | all. The run holds a shared ticket of tools/tw's GPU lock (-NoLock: the caller holds it).
param([ValidateSet('twattila', 'twrome2', 'twthronesofbritannia')][string]$Game = 'twattila', [string]$Revision = '', [string]$Tree = '', [string]$Include = '', [string]$Out = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [switch]$NoLock,
  [string]$Recordings = 'D:\Dev\d11_dumps',
  [string[]]$Dumps = @('D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso', (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\thrones\attila_blood_cso')))
$ErrorActionPreference = 'Stop'
$repo = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$external = Join-Path $repo 'external'
if (-not $Tree) { $Tree = $repo }
if (-not $Include) { $Include = Join-Path $repo "build\$Game.include" }
# Test programs only in the maintainer's excluded folder.
if (-not $Out) { $Out = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\scratch\tw_ao_at_sun'; if ($Game -ne 'twattila') { $Out = "${Out}_$Game" } }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$exe = Join-Path $Out 'ao_at_sun.exe'
$defines = @(switch ($Game) { 'twattila' { '/DRENODX_TW_TRACED_GI_FORM' } 'twrome2' { '/DAO_GAME_ROME2' } 'twthronesofbritannia' { '/DAO_GAME_THRONES' } })
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Push-Location -LiteralPath $Out
  try {
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 @defines -Wno-deprecated-declarations /I $Tree /I $Include /I "$external\reshade" /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$PSScriptRoot\tests.cpp" "/Fe:$exe" /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
    if ($LASTEXITCODE -ne 0) { throw 'tw_ao_at_sun: compile failed' }
  } finally {
    Pop-Location
  }
}
if ($Step -eq 'build') { return }
& python -I -B (Join-Path $PSScriptRoot 'frames.py') $Recordings (Join-Path $Out 'frames') | Out-Null
if ($LASTEXITCODE -ne 0) { throw 'tw_ao_at_sun: no recorded frames' }
$addon = Join-Path $Tree "src\games\$Game\addon.cpp"
if ($Revision) {
  $sources = Join-Path $Out "src_$Revision"
  New-Item -ItemType Directory -Force -Path $sources | Out-Null
  & git -C $repo archive --format=tar -o "$sources.tar" $Revision "src/games/$Game/addon.cpp"
  if ($LASTEXITCODE -ne 0) { throw 'git archive failed' }
  & "$env:SystemRoot\System32\tar.exe" -xf "$sources.tar" -C $sources
  if ($LASTEXITCODE -ne 0) { throw 'tar failed' }
  $addon = Join-Path $sources "src\games\$Game\addon.cpp"
}
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if (-not $NoLock) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_ao_at_sun (GPU)' -Kind 'shared' -SettleS 0 -NeedVramGb 4 -NeedRamGb 5
}
try {
  & $exe (Join-Path $Out 'frames\frames.txt') $addon @Dumps
  if ($LASTEXITCODE -ne 0) { throw 'tw_ao_at_sun: failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
