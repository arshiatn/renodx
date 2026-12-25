# The add-on's motion against the true move of every vertex in the game's own recorded frames (tests.cpp: what, the bars).
# -Step build: compiled alone, through the build queue; run: what is built, under a shared ticket of the GPU lock (-NoLock:
# the caller holds it). Without -Frames: the self test on a small "game" of its own; with: two "draws" frame folders in a row
# judged, "<frame N>,<frame N + 1>" (powershell -File hands a list over as one text, so it is taken apart here), with -Motion,
# -Allow "<hash>,<hash>", -Truth, -Speed as the program's.
# -Recorder: the tree that wrote the frames: its pass_dump.hpp, test\tw_d3d11_replay and motion.hlsli (by default this one). -Include: the
# add-on's built shader headers (aa_dlaa_prepare's bytes for the self test; by default the recorder's build\twattila.include, else this tree's).
# -NeedGb: the RAM a run needs, and its video memory up to 8 (a battle's places go to the card 1 GB at a time): the self test 3 (2.3 at most); a battle's frames 14 (66 million triangles: 3 x 3.2 GB of places and
# the pictures; the program stops at RENODX_TW_TEST_MAX_PRIVATE_GB, 16).
# Exit: the program's own (0 every bar holds, 1 a bar fails or no verdict, 2 nothing run: arguments, files, memory; 9 the card stopped).
param([string]$Include = '', [string]$OutDir = '', [string]$Recorder = '', [ValidateSet('all', 'build', 'run')][string]$Step = 'all', [string[]]$Frames = @(),
      [string]$Motion = '', [string]$Allow = '', [string]$Truth = '', [string]$Speed = '', [double]$NeedGb = 0, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
# As test\part_names.ps1 splits names and stops.
$Frames = @($Frames -split ',' | ForEach-Object { $_.Trim() } | Where-Object { $_ })
if ($Frames.Count -ne 0 -and $Frames.Count -ne 2) { Write-Host "NOTHING RAN: -Frames takes two folders, not $($Frames.Count)"; exit 2 }
foreach ($folder in $Frames) { if (-not (Test-Path -LiteralPath $folder)) { Write-Host "NOTHING RAN: no folder $folder"; exit 2 } }
if ($Frames.Count -eq 0 -and "$Motion$Allow$Truth$Speed" -ne '') { Write-Host 'NOTHING RAN: -Motion, -Allow, -Truth and -Speed go with -Frames'; exit 2 }
if ($NeedGb -eq 0) { $NeedGb = $(if ($Frames.Count -eq 2) { 14 } else { 3 }) }
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $tools 'testbin\tw_game_draws') (Split-Path -Leaf $repairRoot) }
if ($Recorder -eq '') { $Recorder = $repairRoot }
if ($Include -eq '') { $Include = Join-Path $Recorder 'build\twattila.include' }
if (-not (Test-Path -LiteralPath $Include)) { $Include = Join-Path $repairRoot 'build\twattila.include' }
$external = Join-Path $repairRoot 'external'
# ReShade's headers are of the add-on API the recorder's sources are written for.
$reshade = Join-Path $Recorder 'external\reshade'
if (-not (Test-Path -LiteralPath (Join-Path $reshade 'include\reshade.hpp'))) { $reshade = "$external\reshade" }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$exe = Join-Path $OutDir 'game_draws.exe'
if ($Step -ne 'run') {
  if (-not (Test-Path -LiteralPath (Join-Path $Recorder 'test\tw_d3d11_replay\replay_draws.hpp'))) { throw "$Recorder has no recorder of whole frames (test\tw_d3d11_replay\replay_draws.hpp): -Recorder" }
  . (Join-Path $PSScriptRoot '..\built_shaders.ps1')
  Assert-BuiltShaders $(if ($Include -like "$Recorder\*") { $Recorder } else { $repairRoot }) $Include
  if (-not (Test-Path -LiteralPath (Join-Path $Include 'embed\shaders.h'))) { throw "missing $Include\embed\shaders.h" }
  $nvapi = Join-Path $repairRoot 'build\downloads\nvapi\r620_51e5aae4\extracted\nvapi-51e5aae4bc40c3ccd3fb7d4dfd94256e7bfc496e'
  $env:PATH = "C:\Program Files (x86)\Microsoft Visual Studio\Installer;$env:PATH"
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  & python -I -B (Join-Path $tools 'lab\build_lock.py') run -- 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX `
    /DWIN32=1 /DBEND_SSS_RACE_SLOTS=16 -Wno-deprecated-declarations -Wno-unused-function /I $Recorder /I $Include /I $reshade /I "$external\frozen\include" `
    /I "$external\Detours\include" /I "$external\gtl\include" /I "$external\json\include" /I $nvapi "$PSScriptRoot\tests.cpp" "/Fe:$exe" /link /OPT:REF /OPT:ICF `
    advapi32.lib user32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib (Join-Path $nvapi 'amd64\nvapi64.lib') "$external\Detours\lib.X64\detours.lib"
  if ($LASTEXITCODE -ne 0) { throw 'tw_game_draws did not build' }
}
if ($Step -eq 'build') { return }
if (-not (Test-Path -LiteralPath $exe)) { Write-Host "NOTHING RAN: $exe is not built: -Step build with the same -OutDir"; exit 2 }
$twattila = Join-Path $Recorder 'src\games\twattila'
$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $tools 'lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_game_draws (GPU)' -Kind shared -SettleS 0 -NeedVramGb ([Math]::Min($NeedGb, 8)) -NeedRamGb $NeedGb
}
try {
  if ($Frames.Count -eq 2) {
    $options = @(foreach ($pair in @(@('--motion', $Motion), @('--allow', $Allow), @('--truth', $Truth), @('--speed', $Speed))) { if ($pair[1] -ne '') { $pair } })
    & $exe --judge $Frames[0] $Frames[1] $PSScriptRoot $twattila @options
  } else {
    & $exe --self-test $PSScriptRoot $twattila (Join-Path $OutDir 'self_test')
  }
  $code = $LASTEXITCODE
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
if ($code -ne 0) { "tw_game_draws failed (exit $code)" }
exit $code
