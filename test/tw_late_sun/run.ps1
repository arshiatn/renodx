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
. (Join-Path $PSScriptRoot '..\tw_fault_run.ps1')
if ($Rows.Count -eq 0) {
  # The last seven are planted faults: the wiring's, a water that blocks the bed's sun, a late surface with the bed's depths, one with the
  # bed's motion, one whose frames have other numbers than the truth's, a pause too short for its memory to go, and one that loses its history.
  $Rows = @('case=hard route=rr', 'case=hard route=rr view=2560', 'case=hard route=rr far=1', 'case=hard route=builtin', 'case=hard route=nrd',
    'case=soft route=rr', 'case=soft route=builtin', 'case=soft route=nrd', 'case=soft route=builtin bed=1', 'case=soft route=nrd bed=1',
    'case=soft route=nrd bed=1 move=1', 'case=soft route=nrd start=apart', 'case=soft route=nrd idle=1',
    'case=hard route=rr far=1 fault=rows', 'case=hard route=rr fault=blocks', 'case=soft route=nrd bed=1 fault=bed', 'case=soft route=nrd bed=1 move=1 fault=motion',
    'case=soft route=nrd bed=1 fault=turn', 'case=soft route=nrd idle=1 fault=idle', 'case=soft route=nrd start=apart fault=lost')
}
$failed = @()
$record = Enter-CardTicket 'tw_late_sun' $NeedVramGb $NeedRamGb -NoLock:$NoLock
try {
  foreach ($row in $Rows) {
    $ended = $true  # not when it was stopped or judged nothing
    $said = @()
    try { $said = @(Invoke-Fault $row { Invoke-OnCard $exe ($row -split ' ') -Minutes 3 -NoLock } -IsFault ($row -like '*fault=*')) } catch { "$_"; $ended = $false }
    $said
    # A fault's run must fail, in a check of the picture or the memory, not in its setup.
    $judged = @($said -match "^FAIL: (traced \(alpha 1\)|the late surface's (rays|soft shadow)|the bed's sun comes|the shadow of the late|nothing traced for|the late light's memory)").Count -ne 0
    if (-not $ended -or $(if ($row -like '*fault=*') { $LASTEXITCODE -eq 0 -or -not $judged } else { $LASTEXITCODE -ne 0 })) { $failed += $row }
    $log = Join-Path $folder 'renodx-tw-dlaa64.log'
    if (Test-Path -LiteralPath $log) {
      for ($wait = 0; $wait -lt 100; $wait++) {
        try { [IO.File]::Open($log, 'Open', 'ReadWrite', 'None').Close(); break } catch { Start-Sleep -Milliseconds 200 }
      }
      Move-Item -LiteralPath $log -Destination (Join-Path $folder ("late_sun_{0}.txt" -f ($row -replace '[^\w]+', '_'))) -Force
    }
  }
} finally { if ($record) { Exit-GpuLock -Record $record } }
if ($failed.Count) { throw "FAILED: $($failed -join '; ')" }
"tw_late_sun: $($Rows.Count) row(s) as they must be"
exit 0  # the last planted fault ended its program with an error, as it must
