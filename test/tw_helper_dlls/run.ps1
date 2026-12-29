# The helper loads Windows' own libraries by their full place (R-2961; dlaa_helper/main.cpp's first lines, build.ps1's
# /DEPENDENTLOADFLAG). Copies of Windows' own files lie beside the helper: harmless, and their place tells.
# -Step files: the import tables of -Helper, a whole package folder, and of this PC's graphics driver (check.py; no process, no card).
# -Step start: -Fault, a folder with a helper built with -DRENODX_TW_HELPER_FAULT_TEST in build.ps1's $cxx, ends in a fault
#   before it opens a device; its small dump lists its DLLs (modules.py; no card). Its fault leaves an entry in Windows' event log.
# -Step card: -Helper through tw_fg_idle_release (DLSS, frame generation; built before into -Program), under that test's own ticket.
# -Control: the same kind of helper from before the change. It must fail: files on the switch, start and card on dbghelp.dll and dbgcore.dll.
#   Two answers, each alone: the helper's list with a -Program from before the bridge's policy (PreferSystem32Images), and the policy
#   with a -Program of today and, as -Helper, the helper from before the list. -Policy ON or OFF: what the helper's process must have;
#   ON also lays this Windows' Visual C++ runtime beside the helper (as new as Windows' own: Windows' is taken).
# Bars (12-24, before any run; bcrypt.dll and the ten names after it since the first card run, which found bcrypt.dll; cryptsp.dll since the second): files 0 faults; start every name from System32; card no name from the helper's folder, and
# dbghelp.dll, dbgcore.dll, version.dll and winmm.dll seen from System32. Exit 0 passed, 1 failed, 2 not run.
param([ValidateSet('files', 'start', 'card')][string]$Step = 'files', [string]$Helper = '', [string]$Fault = '', [string]$Control = '',
  [Parameter(Mandatory)][string]$Out, [string]$Program = '', [ValidateSet('', 'ON', 'OFF')][string]$Policy = '', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_stop_program.ps1')
$env:RENODX_TW_TEST_NO_NEWER_MODELS = '1'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$main = "$root\src\games\twattila\dlaa_helper\main.cpp"
New-Item -ItemType Directory -Force $Out | Out-Null
$Out = (Resolve-Path -LiteralPath $Out).Path
$loaded = 'version.dll', 'winmm.dll', 'cfgmgr32.dll', 'powrprof.dll', 'dwmapi.dll', 'dbgcore.dll', 'dbghelp.dll',
  'bcrypt.dll', 'cryptbase.dll', 'cryptsp.dll', 'devobj.dll', 'drvstore.dll', 'iphlpapi.dll', 'profapi.dll', 'userenv.dll', 'wldp.dll', 'winhttp.dll', 'd3dscache.dll', 'dcomp.dll'
# Beside them names the helper at work was seen with, always from Windows' folder so far, and some that nothing in it asks for.
$names = $loaded + 'apphelp.dll', 'cryptnet.dll', 'directxdatabasehelper.dll', 'dxcore.dll', 'gpapi.dll', 'kernel.appcore.dll', 'msasn1.dll', 'ntmarta.dll', 'rsaenh.dll',
  'umpdc.dll', 'uxtheme.dll', 'windows.storage.dll', 'winnsi.dll', 'wininet.dll', 'dinput8.dll', 'dsound.dll', 'd3d9.dll', 'xinput1_4.dll'
if ($Policy -eq 'ON') { $names += 'msvcp140.dll', 'vcruntime140.dll', 'vcruntime140_1.dll' }
# A new folder with $Source's helper files and the copies (never into the source: vendor DLLs may be hard links).
function New-Planted([string]$Name, [string]$Source) {
  $folder = "$Out\$Name"
  if (Test-Path -LiteralPath $folder) { throw "$folder exists: give a new -Out" }
  Copy-Item -LiteralPath $Source -Destination $folder -Recurse
  foreach ($file in $names) { Copy-Item -LiteralPath "$env:SystemRoot\System32\$file" -Destination $folder }
  $folder
}
$codes = @{}
switch ($Step) {
  'files' {
    # The driver's folder, from the display adapters' keys (the first value is a full path).
    $drivers = @(Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}\0*' -Name UserModeDriverName -ErrorAction SilentlyContinue |
        ForEach-Object { Split-Path -Parent @($_.UserModeDriverName)[0] } | Where-Object { $_ } | Sort-Object -Unique)
    foreach ($run in @(@('new', $Helper), @('control', $Control))) {
      if ($run[1] -eq '') { continue }
      python -I "$PSScriptRoot\check.py" $main $run[1] @drivers | Out-Host
      $codes[$run[0]] = $LASTEXITCODE
    }
  }
  'start' {
    foreach ($run in @(@('new', $Fault), @('control', $Control))) {
      if ($run[1] -eq '') { continue }
      $folder = New-Planted "start_$($run[0])" $run[1]
      $env:RENODX_TW_HELPER_FAULT = '1'
      try { $process = Start-Process -FilePath "$folder\renodx-tw-dlaa64.exe" -ArgumentList $PID -WorkingDirectory $folder -PassThru } finally { $env:RENODX_TW_HELPER_FAULT = $null }
      $null = $process.Handle
      if (-not $process.WaitForExit(120000)) { Stop-CardProgram $process; throw 'the helper did not end in 120 s' }
      "$($run[0]): exit 0x{0:X8}" -f $process.ExitCode
      if (-not (Test-Path -LiteralPath "$folder\renodx-tw-dlaa64.dmp")) { "NOT RUN: no dump (a build without RENODX_TW_HELPER_FAULT_TEST?)"; exit 2 }
      python -I "$PSScriptRoot\modules.py" "$folder\renodx-tw-dlaa64.dmp" $folder @loaded | Tee-Object -Variable lines | Out-Host
      $codes[$run[0]] = $LASTEXITCODE
      if ($run[0] -eq 'control' -and @($lines | Where-Object { $_ -match '^FAIL: (dbghelp|dbgcore)\.dll from ' }).Count -ne 2) { 'NOT PROVEN: the control took dbghelp.dll and dbgcore.dll from Windows'; exit 1 }
    }
  }
  'card' {
    foreach ($run in @(@('new', $Helper), @('control', $Control))) {
      if ($run[1] -eq '') { continue }
      $folder = New-Planted "card_$($run[0])" $run[1]
      # The helper's DLLs, read four times a second beside the test (a thread of this process).
      $state = [hashtable]::Synchronized(@{ stop = $false; seen = @{}; policy = '' })
      $reader = [PowerShell]::Create().AddScript({
          param($State, $Exe)
          while (-not $State.stop) {
            foreach ($process in Get-Process -Name 'renodx-tw-dlaa64' -ErrorAction SilentlyContinue) {
              try { if ($process.Path -eq $Exe) { foreach ($module in $process.Modules) { $State.seen[$module.FileName] = 1 + [int]$State.seen[$module.FileName] }
                  if ($State.policy -eq '') { $State.policy = [string](Get-ProcessMitigation -Id $process.Id).ImageLoad.PreferSystem32 } } } catch { continue }  # it ended while it was read
            }
            Start-Sleep -Milliseconds 250
          }
        }).AddArgument($state).AddArgument("$folder\renodx-tw-dlaa64.exe")
      $reading = $reader.BeginInvoke()
      try {
        & "$root\test\tw_fg_idle_release\run.ps1" -Helper $folder -Build $Program -RunOnly -NoLock:$NoLock | Out-Host
      } finally {
        $state.stop = $true
        $null = $reader.EndInvoke($reading)
        $reader.Dispose()
      }
      $seen = @($state.seen.Keys)
      $seen | Sort-Object | Set-Content -LiteralPath "$Out\seen_$($run[0]).txt" -Encoding utf8
      # The DLLs that stay (to compare two runs by): Streamline opens each of its plugins beside the helper for 10 to 40 ms, compares it
      # with NVIDIA's downloaded one and lets the loser go (sl.log: "Ignoring plugin"); only one of two reads can meet such a file.
      $kept = @($seen | Where-Object { $state.seen[$_] -gt 1 })
      $kept | Sort-Object | Set-Content -LiteralPath "$Out\kept_$($run[0]).txt" -Encoding utf8
      "$($run[0]): in one read only: $(($seen | Where-Object { $kept -notcontains $_ } | Sort-Object) -join ' ')"
      $planted = @($names | Where-Object { $seen -contains "$folder\$_" })
      $windows = @($names | Where-Object { $seen -contains "$env:SystemRoot\System32\$_" })
      "$($run[0]): $($seen.Count) DLLs seen; from the helper's folder: $($planted -join ' '); from Windows' folder: $($windows -join ' ')"
      "$($run[0]): PreferSystem32Images $($state.policy)"
      if ($run[0] -eq 'control') {
        $codes.control = [int]($planted -contains 'dbghelp.dll' -and $planted -contains 'dbgcore.dll')
      } elseif ($planted.Count -ne 0 -or ($Policy -ne '' -and $state.policy -ne $Policy)) {
        $codes.new = 1
      } elseif (@('dbghelp.dll', 'dbgcore.dll', 'version.dll', 'winmm.dll' | Where-Object { $windows -notcontains $_ }).Count -ne 0) {
        'NOT RUN: the helper was not seen at work'
        exit 2
      } else {
        $codes.new = 0
      }
    }
  }
}
if ($codes.Count -eq 0) { 'NOT RUN: no helper given'; exit 2 }
if ($codes.ContainsKey('new') -and $codes.new -ne 0) { "VERDICT FAIL: exit $($codes.new)"; exit $codes.new }
if ($codes.ContainsKey('control') -and $codes.control -ne 1) { "VERDICT FAIL: the helper from before the change must fail, got $($codes.control)"; exit 1 }
'VERDICT PASS'
exit 0
