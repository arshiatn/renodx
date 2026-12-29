param(
  # A folder with build.ps1's renodx-tw-dlaa64.exe and its runtime DLLs: the test runs there.
  [Parameter(Mandatory)][string]$RealHelper,
  # One line a run: the program's words (tests.cpp). None: every case.
  [string[]]$Rows = @(),
  # The ticket's memory where a row takes more than the program says itself (tests.cpp TakeCard).
  [double]$NeedVramGb = 0,
  [double]$NeedRamGb = 0,
  [switch]$BuildOnly,
  [switch]$RunOnly,
  [switch]$NoLock
)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$folder = (Resolve-Path -LiteralPath $RealHelper).Path
$exe = Join-Path $folder 'late_sun.exe'
if (-not $RunOnly) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Push-Location $folder
  try {
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' '--target=x86_64-pc-windows-msvc' /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 /I $root /I "$root\external\reshade" /I "$root\external\frozen\include" /I "$root\external\Detours\include" /I "$root\external\gtl\include" "$PSScriptRoot\tests.cpp" "/Fe:$exe" /link /OPT:REF /OPT:ICF user32.lib d3d11.lib d3d12.lib dxgi.lib
    if ($LASTEXITCODE -ne 0) { throw 'tw_late_sun compile failed' }
  } finally { Pop-Location }
}
if ($BuildOnly) { return }
. (Join-Path $PSScriptRoot '..\tw_ask_for_card.ps1')
if ($Rows.Count -eq 0) {
  # The last nine and those with fault= before them are planted faults: the wiring's, a water that blocks the bed's sun, a late surface with the bed's depths, one with the
  # bed's motion, one whose change of the view depth is wrong, two whose frames have other numbers than the truth's, a pause too short for its memory to go, and one that loses its history.
  $Rows = @('case=hard route=rr', 'case=hard route=rr view=2560', 'case=hard route=rr view=2560 inputs=start', 'case=hard route=rr view=2560 inputs=exchange', 'case=hard route=rr far=1', 'case=hard route=builtin', 'case=hard route=nrd',
    'case=soft route=rr', 'case=soft route=builtin', 'case=soft route=nrd', 'case=soft route=builtin bed=1', 'case=soft route=nrd bed=1',
    'case=soft route=nrd bed=1 move=1', 'case=soft route=nrd bed=1 move=1 depth=1', 'case=soft route=nrd bed=1 move=1 depth=untold', 'case=soft route=nrd bed=1 colour=1', 'case=soft route=nrd start=apart', 'case=soft route=nrd idle=1',
    # The places' textures in turn: the copies' pictures written, once more, in turn, and the two planted faults of the turn.
    'case=turns places=1 write=1', 'case=turns places=1', 'case=turns places=3', 'case=turns places=3 fault=own_ground', 'case=turns places=3 fault=own_water',
    # The same under NVIDIA's denoiser, the motion with and without the change of the view depth.
    'case=turns places=1 nrd=1 write=1', 'case=turns places=1 nrd=1', 'case=turns places=1 nrd=1 depth=untold', 'case=turns places=1 nrd=1 depth=1', 'case=turns places=1 nrd=1 depth=1 fault=depth',
    # The same for the unified path tracing's denoiser.
    'case=turns places=1 nrd=1 pair=1 write=1', 'case=turns places=1 nrd=1 pair=1', 'case=turns places=1 nrd=1 pair=1 depth=untold', 'case=turns places=1 nrd=1 pair=1 depth=1', 'case=turns places=1 nrd=1 pair=1 depth=1 fault=depth',
    # The light that bounces onto a solid late surface.
    'case=bounce route=rr', 'case=bounce route=rr sharc=1', 'case=bounce route=rr reflect=1', 'case=bounce route=rr bed=1', 'case=bounce route=rr bed=1 reuse=1',
    'case=bounce route=rr slope=1', 'case=bounce route=rr pt=1', 'case=bounce route=rr torches=1', 'case=bounce route=rr materials=1', 'case=bounce route=rr bed=1 fault=bed',
    # The same light behind that surface's own denoiser, and its planted faults.
    'case=bounce route=nrd', 'case=bounce route=nrd sharc=1', 'case=bounce route=nrd bed=1', 'case=bounce route=nrd bed=1 move=1', 'case=bounce route=nrd slope=1',
    'case=bounce route=nrd view=2560', 'case=bounce route=nrd stripes=1', 'case=bounce route=nrd start=apart', 'case=bounce route=nrd idle=1', 'case=bounce route=nrd room=1', 'case=bounce route=nrd refused=1',
    'case=bounce route=nrd move=1', 'case=bounce route=nrd skew=1', 'case=bounce route=nrd away=1',
    'case=bounce route=nrd materials=1', 'case=bounce route=nrd units=25 roof=1', 'case=bounce route=nrd cut=1',
    'case=bounce route=builtin', 'case=bounce route=builtin bed=1', 'case=bounce route=amd bed=1',
    'case=bounce route=nrd fault=raw', 'case=bounce route=nrd bed=1 fault=bed', 'case=bounce route=nrd bed=1 move=1 fault=motion',
    'case=bounce route=nrd start=apart fault=lost', 'case=bounce route=nrd idle=1 fault=idle',
    # Its own way to the camera, and smoke and haze before the wall. fault=flat, fault=haze and fault=sum (below) want a helper that has the fault (not in this list).
    'case=bounce route=nrd bed=1 near=1 depth=1', 'case=bounce route=rr smoke=1',
    # The torches' light in its two parts against the one sum, by NEE-AT's three builds, RTXDI and behind NVIDIA's denoiser; the parts' program refused.
    'case=parts route=rr mode=0', 'case=parts route=rr mode=2', 'case=parts route=rr mode=3', 'case=parts route=rr picks=rtxdi', 'case=parts route=nrd mode=0', 'case=parts route=rr parts=refused',
    'case=parts route=rr mode=0 slope=1 leaf=1', 'case=parts route=rr picks=rtxdi slope=1 leaf=1',
    # What a solid late surface mirrors.
    'case=reflect route=rr', 'case=reflect route=rr gloss=mirror', 'case=reflect route=rr gloss=matte', 'case=reflect route=rr sharc=1', 'case=reflect route=rr material=0',
    'case=reflect route=rr bed=1', 'case=reflect route=rr slope=1', 'case=reflect route=rr wall=1 bounce=0', 'case=reflect route=rr bed=1 fault=bed',
    # The torches on a solid late surface, by NEE-AT and by RTXDI, and six planted faults.
    'case=torches route=rr', 'case=torches route=rr bed=1', 'case=torches route=rr slope=1', 'case=torches route=rr behind=1', 'case=torches route=rr grey=1', 'case=torches route=rr picks=rtxdi',
    'case=torches route=rr picks=rtxdi reuse=1', 'case=torches route=rr picks=rtxdi reuse=1 drawn=1', 'case=torches route=rr picks=rtxdi batches=16', 'case=torches route=rr picks=rtxdi reuse=1 batches=16', 'case=torches route=rr picks=rtxdi reuse=1 bed=1', 'case=torches route=rr picks=rtxdi reuse=1 water=1', 'case=torches route=rr picks=rtxdi bed=1', 'case=torches route=rr picks=rtxdi slope=1', 'case=torches route=rr picks=tiles',
    'case=torches route=rr sun=1', 'case=torches route=rr sun=1 reuse=1', 'case=torches route=rr pt=1', 'case=torches route=rr bed=1 fault=bed', 'case=torches route=rr picks=rtxdi fault=words',
    'case=torches route=rr picks=rtxdi reuse=1 fault=alone', 'case=torches route=rr sun=1 reuse=1 fault=sun_picks', 'case=torches route=rr picks=rtxdi reuse=1 batches=2 fault=same_batch', 'case=torches route=rr picks=rtxdi reuse=1 batches=16 fault=filter',
    'case=hard route=rr far=1 fault=rows', 'case=hard route=rr fault=blocks', 'case=soft route=nrd bed=1 fault=bed', 'case=soft route=nrd bed=1 move=1 fault=motion', 'case=soft route=nrd bed=1 move=1 depth=1 fault=depth',
    'case=soft route=nrd bed=1 fault=turn', 'case=soft route=builtin bed=1 fault=turn', 'case=soft route=nrd idle=1 fault=idle', 'case=soft route=nrd start=apart fault=lost')
}
# Each planted fault's own check (tests.cpp).
$soft = "FAIL: the late surface's soft shadow is the ground's own at its place"
$bounced = "FAIL: the light on the late surface is a G-buffer surface's of the same place, triangle, normal and colour"
$caught = @{
  own_ground = 'FAIL: the planted fault, told by the textures and by the picture'
  own_water = 'FAIL: the planted fault, told by the textures and by the picture'
  rows = "FAIL: the shadow of the late surface's own place"
  blocks = "FAIL: the bed's sun comes through the late surface"
  bed = $soft
  motion = $soft
  depth = $soft
  depth_turns = 'FAIL: a z 3 m off, told by every picture'
  turn = $soft
  lost = $soft
  idle = "FAIL: the late light's memory goes 600 frames after its last request and comes back with the next"
  bounce_raw = $bounced
  bounce_bed = $bounced
  bounce_motion = "FAIL: the late surface's cleaned light is the G-buffer surface's own at its place"
  bounce_lost = "FAIL: the late surface's cleaned light is the G-buffer surface's own at its place"
  bounce_idle = 'FAIL: the denoiser made at its first request'
  bounce_flat = $bounced
  bounce_haze = $bounced
  parts_sum = 'FAIL: no torches where the program of their parts can not be made'
  reflect_ground = $bounced
  reflect_unbent = $bounced
  reflect_matte = $bounced
  reflect_bed = $bounced
  torches_bed = $bounced
  torches_words = $bounced
  torches_alone = "FAIL: the ground's picks beside the late surface take noise from its light"
  torches_sun_picks = "FAIL: with the sun in the ground's memory the late surface's light is no noisier than by its first picks alone"
  torches_same_batch = "FAIL: with more batches the light with the ground's memory comes to the light without"
  torches_filter = "FAIL: with more batches the light with the ground's memory comes to the light without"
}
$failed = @()
$bytes = @{}  # inputs=start's and inputs=exchange's
foreach ($row in $Rows) {
  $lines = @()
  # A ticket a row, from its scene, reckoned before, to its last picture. pair=1 and pt=1 wait for ReSTIR PT's pipelines, minutes on a cold driver.
  try { Invoke-AskingForCard $exe ($row -split ' ') -Note 'tw_late_sun' -Minutes $(if ($row -match '^case=torches|pt=1') { 15 } elseif ($row -like '*pair=1*') { 10 } else { 8 }) -VramGb $NeedVramGb -RamGb $NeedRamGb -NoLock:$NoLock | Tee-Object -Variable lines } catch { "$_"; $global:LASTEXITCODE = 1 }
  if ($row -match 'inputs=(\w+)') { $bytes[$Matches[1]] = "$(@($lines) -match '^INPUTS ')" }
  if ($row -match 'fault=(\w*)') {
    # A fault's run must fail by its own check: no ticket, no helper, a set-up's check or the time limit shows nothing.
    $line = $caught[$(if ($row -like 'case=turns*fault=depth*') { 'depth_turns' } elseif ($row -match '^case=(bounce|reflect|torches|parts)\b.*fault=(\w*)') { "$($Matches[1])_$($Matches[2])" } else { $Matches[1] })]
    if ($LASTEXITCODE -eq 0 -or -not $line -or -not @($lines | Where-Object { "$_".StartsWith($line) }).Count) { $failed += "$row (NOT PROVEN: '$line' missing)" }
  } elseif ($LASTEXITCODE -ne 0) {
    $failed += $row
  }
  $log = Join-Path $folder 'renodx-tw-dlaa64.log'
  if (Test-Path -LiteralPath $log) {
    for ($wait = 0; $wait -lt 100; $wait++) {
      try { [IO.File]::Open($log, 'Open', 'ReadWrite', 'None').Close(); break } catch { Start-Sleep -Milliseconds 200 }
    }
    Move-Item -LiteralPath $log -Destination (Join-Path $folder ("late_sun_{0}.txt" -f ($row -replace '[^\w]+', '_'))) -Force
  }
}
if ($bytes.Count -eq 2 -and ($bytes['start'] -eq '' -or $bytes['start'] -ne $bytes['exchange'])) { $failed += 'the bytes behind the exchanges are not those of a run at this size from the start' }
if ($failed.Count) { throw "FAILED: $($failed -join '; ')" }
"tw_late_sun: $($Rows.Count) row(s) as they must be"
exit 0  # the last planted fault ended its program with an error, as it must
