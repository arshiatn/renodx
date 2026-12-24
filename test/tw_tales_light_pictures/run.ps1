# Tales of Arise's pictures of scene light in 16 bits (tests.cpp): the built add-on under the real ReShade against the game's own shaders.
# -Addon: renodx-talesofarise.addon64. -ReShade: a ReShade64.dll with add-on support, copied beside the program as dxgi.dll. -Shaders: a
# folder with the game's shaders, 0x<hash>.<target>.cso (0xB81E220D 0x91EC6207 0x3222F1EF 0x1408A232 0xCD0979EF 0xF2A6E883 0x3672E8C3
# 0xA5AFEAB4). Runs without the add-on (the controls), with it in SDR and in HDR10. -Step build / run: one half (the build queue's part,
# the graphics card's part). -NoLock: the caller holds the card's ticket. -Only addon: no control, SDR alone (a planted fault's run).
# -Picture: writes picture_game.bin and picture_addon.bin (1920 x 1080, 3 floats a pixel) into -OutDir.
param([string]$Addon = '', [string]$ReShade = '', [string]$Shaders = '', [string]$OutDir = '', [switch]$NoLock, [switch]$Picture,
      [ValidateSet('both', 'build', 'run')][string]$Step = 'both', [ValidateSet('all', 'addon')][string]$Only = 'all')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_tales_light_pictures') (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $OutDir
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX -Wno-deprecated-declarations -Wno-missing-designated-field-initializers "$PSScriptRoot\tests.cpp" /Fotests.obj /Fe:tests.exe /link user32.lib d3d11.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'the test does not compile' }
  if ($Step -eq 'build') { exit 0 }
}

$runs = @(, @('addon_sdr', 'addon', 2))
if ($Only -eq 'all') { $runs = @(@('game', 'game', -1), @('addon_sdr', 'addon', 2), @('addon_hdr10', 'addon', 0)) }
$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_tales_light_pictures (GPU)' -Kind 'shared' -SettleS 0 -NeedVramGb 4 -NeedRamGb 3
}
$failed = @()
try {
  foreach ($run in $runs) {
    $name, $arm, $output = $run
    # A folder of its own each: ReShade's settings and log, and none of it for the control.
    $folder = Join-Path $OutDir $name
    if (Test-Path -LiteralPath $folder) { Remove-Item -LiteralPath $folder -Recurse -Force }
    New-Item -ItemType Directory -Force -Path $folder | Out-Null
    Copy-Item -LiteralPath (Join-Path $OutDir 'tests.exe') -Destination $folder
    if ($arm -eq 'addon') {
      Copy-Item -LiteralPath $ReShade -Destination (Join-Path $folder 'dxgi.dll')
      Copy-Item -LiteralPath $Addon -Destination (Join-Path $folder 'renodx-talesofarise.addon64')
      [IO.File]::WriteAllText((Join-Path $folder 'ReShade.ini'), "[GENERAL]`r`nCheckForUpdates=0`r`n[OVERLAY]`r`nTutorialProgress=4`r`n[renodx]`r`nSwapChainEncoding=$output`r`n")
    }
    $arguments = @('-arm', $arm, '-shaders', "`"$Shaders`"", '-ours', "`"$repairRoot\src\games\talesofarise\shaders\reflection00_0xB81E220D.cs_5_0.hlsl`"")
    if ($Picture -and $name -ne 'addon_hdr10') { $arguments += @('-picture', "`"$(Join-Path $OutDir "picture_$arm.bin")`"") }
    $process = Start-Process -FilePath (Join-Path $folder 'tests.exe') -ArgumentList $arguments -WorkingDirectory $folder -NoNewWindow -PassThru -RedirectStandardOutput (Join-Path $folder 'out.txt') -RedirectStandardError (Join-Path $folder 'err.txt')
    $null = $process.Handle
    if (-not $process.WaitForExit(240000)) { $process.Kill(); $code = 124 } else { $code = $process.ExitCode }
    "== $name (exit $code)"
    Get-Content -LiteralPath (Join-Path $folder 'out.txt'), (Join-Path $folder 'err.txt')
    if ($arm -eq 'addon') {
      $log = Join-Path $folder 'ReShade.log'
      $loaded = (Test-Path -LiteralPath $log) -and (Select-String -LiteralPath $log -SimpleMatch 'Registered add-on "RenoDX"' -Quiet)
      if (-not $loaded) { "FAIL ${name}: the add-on did not load"; $code = 3 }
      # The device's end: the add-on's last line is there (nothing crashed before it), and nothing of ours still holds the device (a bare device counts 2).
      $end = Select-String -LiteralPath $log -Pattern "References on the game's device: \d+ as its end began, (\d+) after" | Select-Object -Last 1
      if (-not $end -or [int]$end.Matches[0].Groups[1].Value -gt 2) { "FAIL ${name}: the device's end: $(if ($end) { $end.Line } else { 'not reached' })"; if ($code -eq 0) { $code = 4 } }
    }
    if ($code -ne 0) { $failed += $name }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
if ($failed.Count -ne 0) { "FAIL: $($failed -join ', ')"; exit 1 }
'PASS'
