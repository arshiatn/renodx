# tw_fault_run.ps1 and tw_side_by_side.ps1's IsFault: a planted fault's program that crashes, cannot begin or judges. The processor only, a few seconds.
# -OutDir: a folder for the marks of the programs' first runs.
param([string]$OutDir = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_fault_run'))
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_side_by_side.ps1')
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$crash = -1073741819  # an access violation
# In the helper's place: no wait, and the system's log as the case wants it.
function Start-Sleep { }
function Get-WinEvent { $script:events }
$failed = 0
function Check([bool]$Held, [string]$What) {
  "$(if ($Held) { 'ok  ' } else { 'FAIL' }) $What"
  if (-not $Held) { ++$script:failed }
}

# Case, the exit codes of its runs, whether it is a planted fault, its other verdict, a reset of the card; then what must come: runs, exit code, refused.
foreach ($case in @(
    @('every check held', @(0), $true, $null, $false, 1, 0, $false),
    @('a check failed', @(1), $true, $null, $false, 1, 1, $false),
    @('a crash, then a verdict', @($crash, 1), $true, $null, $false, 2, 1, $false),
    @('no memory, then missed', @(2, 0), $true, $null, $false, 2, 0, $false),
    @('two crashes', @($crash, $crash, 1), $true, $null, $false, 2, $crash, $true),
    @('a crash with a reset of the card', @($crash, 1), $true, $null, $true, 1, $crash, $true),
    @('a check failed while the card was reset', @(1), $true, $null, $true, 1, 1, $true),
    @('missed while the card was reset', @(0), $true, $null, $true, 1, 0, $true),
    @('seven failures, counted by the exit code', @(7), $true, { param($code, $lines) $code -gt 0 -and @($lines -match '^FAIL').Count -ne 0 }, $false, 1, 7, $false),
    @('a crash where failures are counted', @($crash, 7), $true, { param($code, $lines) $code -gt 0 -and @($lines -match '^FAIL').Count -ne 0 }, $false, 2, 7, $false),
    @('a fault that crashes by its nature', @($crash), $true, { param($code, $lines) $code -eq $crash -and $lines[-1] -eq 'the last line' }, $false, 1, $crash, $false),
    @('the unchanged program crashes', @($crash, 0), $false, $null, $false, 1, $crash, $false))) {
  $what, $codes, $isFault, $other, $reset, $runs, $code, $refused = $case
  $script:events = @(if ($reset) { [pscustomobject]@{ ProviderName = 'nvlddmkm'; Id = 153 } })
  $script:begun = 0
  $lines = @()
  $message = ''
  try {
    $lines = @(Invoke-Fault $what { 'FAIL a row'; 'the last line'; & $env:ComSpec /c exit $codes[$script:begun++] } -OtherVerdict $other -IsFault $isFault)
  } catch { $message = "$_" }
  $right = if ($refused) { $message -like "NOT JUDGED: $what, *" } else { $message -eq '' -and ($lines -join '|') -eq 'FAIL a row|the last line' }
  Check ($right -and $script:begun -eq $runs -and $LASTEXITCODE -eq $code) "$what`: $($script:begun) runs, exit code $LASTEXITCODE$(if ($message) { ", $message" })"
}

# Side by side: a program that crashes the first time, one that always does, the same not marked as a fault, and one that judges.
$script:events = @()
$mark = Join-Path $OutDir 'begun'
Remove-Item -LiteralPath $mark -ErrorAction SilentlyContinue
$programs = @("if exist begun (exit 1) else (type nul > begun & exit $crash)", "exit $crash", "exit $crash", 'exit 1')
$runs = @(0..3 | ForEach-Object { @{ Exe = $env:ComSpec; Arguments = '/c', $programs[$_]; Note = "program $_"; Folder = $OutDir; IsFault = $_ -ne 2 } })
$answers = @(Invoke-SideBySide -Runs $runs -AtOnce 2 -NoTicket)
Check ($answers.Count -eq 4 -and $answers[0].Code -eq 1 -and $answers[0].NoVerdict -eq '') "side by side, a crash, then a verdict: exit code $($answers[0].Code)"
Check ($answers[1].Code -eq $crash -and $answers[1].NoVerdict -like '*0xC0000005') "side by side, two crashes: $($answers[1].NoVerdict)"
Check ($answers[2].Code -eq $crash -and -not $answers[2].NoVerdict) 'side by side, not a fault: its exit code alone'
Check ($answers[3].Code -eq 1 -and $answers[3].NoVerdict -eq '') 'side by side, a verdict'
# A reset of the card while it ran; one long after its end.
$run = @{ Exe = $env:ComSpec; Arguments = '/c', 'exit 1'; Note = 'a program'; Folder = $OutDir; IsFault = $true }
foreach ($late in 0, 60) {
  $script:events = @([pscustomobject]@{ ProviderName = 'nvlddmkm'; Id = 153; TimeCreated = (Get-Date).AddSeconds($late) })
  $answer = Invoke-SideBySide -Runs $run -NoTicket
  Check ($answer.Code -eq 1 -and ($answer.NoVerdict -ne '') -eq ($late -eq 0)) "side by side, a reset $late s from its start: '$($answer.NoVerdict)'"
}
$script:events = @()

# A script with the trap of the ones whose caller judges the exit code: 3 when nothing was judged, also out of try / finally; 1 for a caught fault.
$script = Join-Path $OutDir 'judged_by_caller.ps1'
$trap = @(Select-String -LiteralPath (Join-Path $PSScriptRoot '..\tw_battle_fog\run_draw.ps1') -Pattern '^trap ').Line
Check ($trap.Count -eq 1) 'the trap of tw_battle_fog\run_draw.ps1'
[IO.File]::WriteAllText($script, @"
param([int]`$Code)
`$ErrorActionPreference = 'Stop'
. '$((Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\tw_fault_run.ps1')).Path)'
$trap
function Start-Sleep { }
function Get-WinEvent { }
try {
  Invoke-Fault 'a fault' { & `$env:ComSpec /c exit `$Code }
  if (`$LASTEXITCODE -ne 0) { throw 'the test failed' }
} finally { 'the ticket given back' }
"@)
foreach ($pair in @(0, 0), @(1, 1), @(2, 3), @($crash, 3)) {
  $ErrorActionPreference = 'Continue'  # the caught fault's error comes on stderr
  $lines = @(& powershell -NoProfile -ExecutionPolicy Bypass -File $script -Code $pair[0] 2>&1 | ForEach-Object { "$_" })
  $code = $LASTEXITCODE
  $ErrorActionPreference = 'Stop'
  Check ($code -eq $pair[1] -and $lines -contains 'the ticket given back' -and ($code -eq 3) -eq (@($lines -like 'NOT JUDGED: a fault,*').Count -eq 1)) "judged by its caller, the program's exit code $($pair[0]): the script's $code"
}
if ($failed -ne 0) { throw "tw_fault_run: $failed failed" }
'tw_fault_run: PASS'
