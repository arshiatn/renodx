# Dot-sourced by the tests' run.ps1: a planted fault's program, which must fail: caught, missed, or no verdict at all.
# A program that crashed, that could not begin (these tests end with 2 or 3 then: no device, no memory) or that was stopped has judged
# nothing: it neither caught the fault nor missed it. Such a run is repeated once; the second one ends the script with "NOT JUDGED".

# Why this end of a program is no verdict; '' for a verdict: 0 (every check held) and 1 (one failed). $OtherVerdict: a script block that says
# of the exit code and the lines whether another end is this test's verdict too (the number of its failures; a fault that crashes by its nature).
function Get-NoVerdict([int]$FaultCode, [object[]]$FaultLines, [scriptblock]$OtherVerdict) {
  if ($FaultCode -in 0, 1) { return '' }
  if ($OtherVerdict -and (& $OtherVerdict $FaultCode @($FaultLines | ForEach-Object { "$_" }))) { return '' }
  'its program ended with exit code {0}' -f $(if ($FaultCode -lt 0) { '0x{0:X8}' -f $FaultCode } else { $FaultCode })
}

# Says that the run begun at $FaultBegan judged nothing and waits a little for memory. Gives back whether it may run again: never after a reset of the
# graphics card (the driver's events, late in the system's log).
function Wait-FaultAgain([string]$FaultName, [string]$NoVerdict, [datetime]$FaultBegan) {
  Start-Sleep -Seconds 10
  $resets = @(Get-WinEvent -FilterHashtable @{ LogName = 'System'; StartTime = $FaultBegan } -ErrorAction SilentlyContinue |
      Where-Object { ($_.ProviderName -eq 'nvlddmkm' -and $_.Id -in 13, 14, 153) -or ($_.ProviderName -eq 'Display' -and $_.Id -eq 4101) })
  Write-Host "$FaultName`: no verdict, $NoVerdict; $(if ($resets.Count -eq 0) { 'once more' } else { 'the graphics card was reset: not run again' })"
  $resets.Count -eq 0
}

# The output of $FaultProgram, a script block that runs the program and leaves its exit code in $LASTEXITCODE (as & and Invoke-OnCard do).
# It sees the caller's variables, except the ones named here. -IsFault $false: the unchanged program, run once as it is.
function Invoke-Fault {
  param([Parameter(Mandatory)][string]$FaultName, [Parameter(Mandatory)][scriptblock]$FaultProgram, [scriptblock]$OtherVerdict, [bool]$IsFault = $true)
  if (-not $IsFault) {
    & $FaultProgram
    return
  }
  foreach ($faultTry in 1, 2) {
    $faultBegan = Get-Date
    $faultLines = @(& $FaultProgram)
    $noVerdict = Get-NoVerdict $LASTEXITCODE $faultLines $OtherVerdict
    if ($noVerdict -eq '') { return $faultLines }
    $faultLines | ForEach-Object { Write-Host "  | $_" }
    if ($faultTry -eq 2 -or -not (Wait-FaultAgain $FaultName $noVerdict $faultBegan)) { break }
  }
  throw "NOT JUDGED: $FaultName, $noVerdict (run $faultTry): neither caught nor missed"
}
