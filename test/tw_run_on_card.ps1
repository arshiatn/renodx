# Dot-sourced by the tests' run.ps1: their programs on the graphics card, under a shared ticket of tools/tw's GPU lock.
. (Join-Path $PSScriptRoot 'tw_stop_program.ps1')
$env:RENODX_TW_TEST_NO_NEWER_MODELS = '1'  # a helper that they start asks NVIDIA for nothing: two runs, the same models

# The ticket (give it back with Exit-GpuLock), or nothing: -NoLock, the caller holds it, or a PC without the lock.
function Enter-CardTicket([string]$Note, [double]$VramGb, [double]$RamGb, [switch]$NoLock) {
  $lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
  if ($NoLock) {
    Write-Host 'The GPU run under the caller''s lock (-NoLock).'
  } elseif (Test-Path -LiteralPath $lockModule) {
    Import-Module $lockModule -Force -Scope Global
    $record = Enter-GpuLock -Script $PSCommandPath -Note "$Note (test, untimed)" -Kind shared -SettleS 0 -NeedVramGb $VramGb -NeedRamGb $RamGb
    if (-not $record) { throw 'No GPU lock' }
    $record
  } else {
    Write-Host "No $lockModule`: the GPU run without the lock."
  }
}

# One program: ended after -Minutes; its two streams come back as text, its exit code in $LASTEXITCODE.
# RENODX_TW_TEST_STEP=build: not run (a build slot is not held while a run waits for its ticket).
function Invoke-OnCard {
  param([Parameter(Mandatory)][string]$Exe, [string[]]$Arguments = @(), [double]$Minutes = 2, [double]$VramGb = 1, [double]$RamGb = 1, [switch]$NoLock)
  $name = [IO.Path]::GetFileNameWithoutExtension($Exe)
  $global:LASTEXITCODE = 0
  if ($env:RENODX_TW_TEST_STEP -eq 'build') { return "$name built, not run (RENODX_TW_TEST_STEP=build)" }
  $record = Enter-CardTicket $name $VramGb $RamGb -NoLock:$NoLock
  try {
    $folder = Split-Path $Exe
    $out = Join-Path $folder "$name.last_run.txt"
    $start = @{ FilePath = $Exe; WorkingDirectory = $folder; NoNewWindow = $true; PassThru = $true; RedirectStandardOutput = $out; RedirectStandardError = "$out.err" }
    if ($Arguments.Count -ne 0) { $start.ArgumentList = @($Arguments | ForEach-Object { if ($_ -match '\s') { "`"$_`"" } else { $_ } }) }
    $clock = [Diagnostics.Stopwatch]::StartNew()
    $process = Start-Process @start
    $null = $process.Handle  # kept, or ExitCode is empty
    $ended = $process.WaitForExit([int]($Minutes * 60000))
    if (-not $ended) { Stop-CardProgram $process }
    Get-Content -LiteralPath $out, "$out.err"
    if (-not $ended) { throw "$name $Arguments stopped after $Minutes min" }
    "$name $Arguments`: exit $($process.ExitCode), $([math]::Round($clock.Elapsed.TotalSeconds, 1)) s"
  } finally {
    if ($record) { Exit-GpuLock -Record $record }
  }
  $global:LASTEXITCODE = $process.ExitCode  # after the lock's own programs
}
