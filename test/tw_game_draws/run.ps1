# The add-on's motion against the true move of every vertex in the game's own recorded frames (tests.cpp: what, the bars).
# -Step build: compiled alone, through the build queue; run: what is built, under a shared ticket of the GPU lock (-NoLock:
# the caller holds it). Without -Frames: the self test on a small "game" of its own; with: two "draws" frame folders in a row
# judged, -Arguments passed on (--motion, --allow, --truth, --speed).
# -Recorder: the tree whose pass_dump.hpp and test\tw_d3d11_replay wrote the frames (by default this one).
# -NeedGb: video memory and RAM a run needs (the self test 3.8 committed; a battle's frames at 3840 x 2160: measure the first).
param([string]$Include = '', [string]$OutDir = '', [string]$Recorder = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [string[]]$Frames = @(),
      [string[]]$Arguments = @(), [double]$NeedGb = 4, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
if ($OutDir -eq '') { $OutDir = Join-Path $tools 'testbin\tw_game_draws' }
if ($Recorder -eq '') { $Recorder = $repairRoot }
$external = Join-Path $repairRoot 'external'
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$exe = Join-Path $OutDir 'game_draws.exe'
if ($Step -ne 'run') {
  if (-not (Test-Path -LiteralPath (Join-Path $Recorder 'test\tw_d3d11_replay\replay_draws.hpp'))) { throw "$Recorder has no recorder of whole frames (test\tw_d3d11_replay\replay_draws.hpp): -Recorder" }
  if (-not (Test-Path -LiteralPath (Join-Path $Include 'embed\shaders.h'))) { throw "missing $Include\embed\shaders.h" }
  $nvapi = Join-Path $repairRoot 'build\downloads\nvapi\r620_51e5aae4\extracted\nvapi-51e5aae4bc40c3ccd3fb7d4dfd94256e7bfc496e'
  $env:PATH = "C:\Program Files (x86)\Microsoft Visual Studio\Installer;$env:PATH"
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  & python -I -B (Join-Path $tools 'lab\build_lock.py') run -- 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX `
    /DWIN32=1 /DBEND_SSS_RACE_SLOTS=16 -Wno-deprecated-declarations -Wno-unused-function /I $Recorder /I $Include /I "$external\reshade" /I "$external\frozen\include" `
    /I "$external\Detours\include" /I "$external\gtl\include" /I "$external\json\include" /I $nvapi "$PSScriptRoot\tests.cpp" "/Fe:$exe" /link /OPT:REF /OPT:ICF `
    advapi32.lib user32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib (Join-Path $nvapi 'amd64\nvapi64.lib') "$external\Detours\lib.X64\detours.lib"
  if ($LASTEXITCODE -ne 0) { throw 'tw_game_draws did not build' }
}
if ($Step -eq 'build') { return }
$twattila = Join-Path $repairRoot 'src\games\twattila'
$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $tools 'lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_game_draws (GPU)' -Kind shared -SettleS 0 -NeedVramGb $NeedGb -NeedRamGb $NeedGb
}
try {
  if ($Frames.Count -eq 2) {
    & $exe --judge $Frames[0] $Frames[1] $PSScriptRoot $twattila @Arguments
  } elseif ($Frames.Count -eq 0) {
    & $exe --self-test $PSScriptRoot $twattila (Join-Path $OutDir 'self_test')
  } else {
    throw '-Frames takes two folders'
  }
  if ($LASTEXITCODE -ne 0) { throw "tw_game_draws failed (exit $LASTEXITCODE)" }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
