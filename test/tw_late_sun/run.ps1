param(
  # A folder with build.ps1's renodx-tw-dlaa64.exe and its runtime DLLs: the test runs there.
  [Parameter(Mandatory)][string]$RealHelper,
  # One line a run: the program's words (tests.cpp). None: every case.
  [string[]]$Rows = @(),
  [double]$NeedVramGb = 5,
  [double]$NeedRamGb = 4,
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
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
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
    'case=hard route=rr far=1 fault=rows', 'case=hard route=rr fault=blocks', 'case=soft route=nrd bed=1 fault=bed', 'case=soft route=nrd bed=1 move=1 fault=motion', 'case=soft route=nrd bed=1 move=1 depth=1 fault=depth',
    'case=soft route=nrd bed=1 fault=turn', 'case=soft route=builtin bed=1 fault=turn', 'case=soft route=nrd idle=1 fault=idle', 'case=soft route=nrd start=apart fault=lost')
}
$failed = @()
$bytes = @{}  # inputs=start's and inputs=exchange's
# The checks of tests.cpp that judge a planted fault, each told by at least one of them; a set-up's check that fails has shown nothing.
$judges = "^FAIL: (traced \(alpha 1\) on every late pixel|the late surface's (soft shadow is|rays are) the ground's own|the shadow of the late surface's own place|the bed's sun comes through the late surface|the late light's memory goes 600 frames|the planted fault, told by the textures|a z 3 m off)"
$record = Enter-CardTicket 'tw_late_sun' $NeedVramGb $NeedRamGb -NoLock:$NoLock
try {
  foreach ($row in $Rows) {
    $lines = @()
    # pair=1 waits for ReSTIR PT's pipelines, minutes on a cold driver.
    try { Invoke-OnCard $exe ($row -split ' ') -Minutes $(if ($row -like '*pair=1*') { 10 } else { 8 }) -NoLock | Tee-Object -Variable lines } catch { "$_"; $global:LASTEXITCODE = 1 }
    if ($row -match 'inputs=(\w+)') { $bytes[$Matches[1]] = "$(@($lines) -match '^INPUTS ')" }
    # A fault's run must fail by a bar of the program's own: not by the time limit, a set-up, nor for a picture that shows nothing; a wrong z in turn by its own.
    $told = @(@($lines) -match $judges -match $(if ($row -like 'case=turns*fault=depth*') { 'a z 3 m off' } else { '' }))
    if ($(if ($row -like '*fault=*') { $LASTEXITCODE -eq 0 -or $told.Count -eq 0 } else { $LASTEXITCODE -ne 0 })) { $failed += $row }
    $log = Join-Path $folder 'renodx-tw-dlaa64.log'
    if (Test-Path -LiteralPath $log) {
      for ($wait = 0; $wait -lt 100; $wait++) {
        try { [IO.File]::Open($log, 'Open', 'ReadWrite', 'None').Close(); break } catch { Start-Sleep -Milliseconds 200 }
      }
      Move-Item -LiteralPath $log -Destination (Join-Path $folder ("late_sun_{0}.txt" -f ($row -replace '[^\w]+', '_'))) -Force
    }
  }
} finally { if ($record) { Exit-GpuLock -Record $record } }
if ($bytes.Count -eq 2 -and ($bytes['start'] -eq '' -or $bytes['start'] -ne $bytes['exchange'])) { $failed += 'the bytes behind the exchanges are not those of a run at this size from the start' }
if ($failed.Count) { throw "FAILED: $($failed -join '; ')" }
"tw_late_sun: $($Rows.Count) row(s) as they must be"
exit 0  # the last planted fault ended its program with an error, as it must
