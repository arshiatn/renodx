# NVIDIA's Real-Time BVH Viewer beside the helper's ray tracing (dlaa_helper\rt_viewer.hpp, viewer.cpp): her window shows the ray scene of a
# recording or of the game live. On this PC only (her licence): the dll is never given on, no speeds published, never beside a timing.
# -Step build: tw_bvh_viewer.dll into -Out, inside a build slot (lab\build_lock.py). -Source: her repository, as it is.
# -Step card: plays -Recording with -Helper (a recorder build): twice without her window, then with it. Every output that two plays without
#   her window repeat has the same bytes with it (her work in our lists puts all state back), her log has no error, and her window shows
#   more than its background (window.png in -Out).
# -Step look: the recording played over and over beside her window until the player is stopped or -Loops are through.
# In the game: RENODX_TW_BVH_VIEWER=<-Out>\tw_bvh_viewer.dll set where the game starts, with a recorder build of the helper.
param([ValidateSet('build', 'card', 'look')][string]$Step = 'card', [string]$Source = '', [string]$Out = '', [string]$Helper = '', [string]$Recording = '',
      [int]$Loops = 400, [int]$Hard = 300, [double]$NeedVramGb = 17, [double]$NeedRamGb = 14)
$ErrorActionPreference = 'Stop'
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools'
if ($Source -eq '') { $Source = Join-Path $tools 'nvsdk\rt_bvh_viewer_1229\src' }
if ($Out -eq '') { $Out = Join-Path $tools 'tw\testbin\tw_bvh_viewer' }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$dll = "$Out\tw_bvh_viewer.dll"

if ($Step -eq 'build') {
  $dxc = (Resolve-Path "$PSScriptRoot\..\..\bin\dxc.exe").Path
  $ErrorActionPreference = 'Continue'
  & cmake -S $PSScriptRoot -B "$Out\build" -A x64 "-DVIEWER_SOURCE=$($Source -replace '\\', '/')" "-DBVHVIEWER_DXC=$($dxc -replace '\\', '/')"
  if ($LASTEXITCODE -eq 0) { & cmake --build "$Out\build" --config Release --target tw_bvh_viewer -- /m:2 /v:minimal }
  if ($LASTEXITCODE -ne 0) { "FAIL build: exit $LASTEXITCODE"; exit 1 }
  Copy-Item -LiteralPath "$Out\build\Release\tw_bvh_viewer.dll" -Destination $dll -Force
  'PASS build'
  exit 0
}

if (-not (Test-Path -LiteralPath $dll)) { throw "no $dll`: -Step build first" }
# Without it Windows' own D3D12 runs, DXR 1.1 alone, and the recording is refused.
if (-not (Test-Path -LiteralPath "$Helper\D3D12\D3D12Core.dll")) { throw "no $Helper\D3D12\D3D12Core.dll: the Agility SDK beside the helper" }
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Runtime.InteropServices;
public static class ViewerWindow {
  delegate bool Each(IntPtr window, IntPtr data);
  [DllImport("user32.dll")] static extern bool EnumWindows(Each each, IntPtr data);
  [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr window, out uint process);
  [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr window);
  [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr window, out Rectangle area);
  [DllImport("user32.dll")] static extern bool PrintWindow(IntPtr window, IntPtr target, uint flags);
  // The number of different colours in the visible window of that process (its picture into path), 0 without a window.
  public static int Save(uint process, string path) {
    IntPtr found = IntPtr.Zero;
    EnumWindows((window, data) => {
      uint owner; GetWindowThreadProcessId(window, out owner);
      if (owner == process && IsWindowVisible(window)) { found = window; }
      return found == IntPtr.Zero;
    }, IntPtr.Zero);
    Rectangle area;
    if (found == IntPtr.Zero || !GetClientRect(found, out area) || area.Width < 64) { return 0; }
    using (var picture = new Bitmap(area.Width, area.Height)) {
      using (var graphics = Graphics.FromImage(picture)) {
        IntPtr target = graphics.GetHdc();
        PrintWindow(found, target, 3);  // PW_CLIENTONLY | PW_RENDERFULLCONTENT
        graphics.ReleaseHdc(target);
      }
      picture.Save(path);
      var colours = new HashSet<int>();
      // The right half: her settings lie on the left.
      for (int y = 0; y < area.Height; ++y) { for (int x = area.Width / 2; x < area.Width; ++x) { colours.Add(picture.GetPixel(x, y).ToArgb()); } }
      return colours.Count;
    }
  }
}
'@
$lockModule = "$tools\tw\lab\GpuLock.psm1"
$locked = Test-Path -LiteralPath $lockModule
if ($locked) { Import-Module $lockModule -Force }

# A play's most colours in her window.
function Invoke-ViewerPlay([string]$Name, [hashtable]$Words) {
  $dump = "$Out\$Name"
  if (Test-Path -LiteralPath $dump) { Remove-Item -LiteralPath $dump -Recurse -Force }
  New-Item -ItemType Directory -Force -Path $dump | Out-Null
  $record = $null
  if ($locked) {
    $record = Enter-GpuLock -Script $PSCommandPath -Note "tw_bvh_viewer $Name (GPU), untimed, limit $Hard s" -Kind shared -Busy -SettleS 0 `
      -TimeoutS 50000 -NeedVramGb $NeedVramGb -NeedRamGb $NeedRamGb
  }
  try {
    foreach ($word in $Words.Keys) { [Environment]::SetEnvironmentVariable($word, $Words[$word]) }
    $process = Start-Process -FilePath "$Helper\renodx-tw-dlaa64.exe" -WorkingDirectory $Helper -PassThru `
      -ArgumentList '0', 'play', "`"$Recording`"", "`"$dump`"", '--no-dred'
    $null = $process.Handle  # its exit code stays readable
    $colours = 0
    $end = (Get-Date).AddSeconds($Hard)
    while (-not $process.WaitForExit(1000)) {
      if ((Get-Date) -gt $end) {
        # Its own end between two requests (main.cpp asked_to_end): never killed in the middle of card work.
        $stop = [Threading.EventWaitHandle]::new($false, 'ManualReset', "Local\renodx_tw_stop_$($process.Id)")
        $null = $stop.Set()
        $null = $process.WaitForExit(60000)
        $stop.Dispose()
        break
      }
      if ($Words.ContainsKey('RENODX_TW_BVH_VIEWER')) {
        $seen = [ViewerWindow]::Save($process.Id, "$dump\now.png")
        if ($seen -gt $colours) { $colours = $seen; Copy-Item -LiteralPath "$dump\now.png" -Destination "$Out\window.png" -Force }
      }
    }
    [pscustomobject]@{ Exit = $process.ExitCode; Colours = $colours; Complete = (Test-Path -LiteralPath "$dump\complete.txt"); Dump = $dump }
  } finally {
    foreach ($word in $Words.Keys) { [Environment]::SetEnvironmentVariable($word, $null) }
    if ($record) { Exit-GpuLock -Record $record | Out-Null }
  }
}

$viewer = @{ RENODX_TW_BVH_VIEWER = $dll }
if ($Step -eq 'look') {
  Invoke-ViewerPlay 'look' ($viewer + @{ RENODX_TW_PLAY_LOOPS = "$Loops" })
  exit 0
}
$script:failed = 0
function Test-Row([bool]$Good, [string]$Text) {
  if (-not $Good) { ++$script:failed }
  "$(if ($Good) { 'PASS' } else { 'FAIL' }) $Text"
}
$hashes = @{ RENODX_TW_PLAY_OUTPUTS = 'hash'; RENODX_TW_PLAY_FRAME_OFFSET = '0' }
$plain = Invoke-ViewerPlay 'plain' $hashes
$again = Invoke-ViewerPlay 'again' $hashes
$with = Invoke-ViewerPlay 'viewer' ($hashes + $viewer)
$shown = Invoke-ViewerPlay 'shown' ($viewer + @{ RENODX_TW_PLAY_LOOPS = "$Loops" })
foreach ($play in $plain, $again, $with, $shown) { Test-Row ($play.Exit -eq 0 -and $play.Complete) "$(Split-Path -Leaf $play.Dump): played to its end (exit $($play.Exit))" }
# The light cache's rays race each other: the pictures behind it differ from play to play, and say nothing here.
$sums = foreach ($play in $plain, $again, $with) {
  $sum = [ordered]@{}
  Get-ChildItem -LiteralPath $play.Dump -File | Where-Object { $_.Name -match '^(output|digest)_' } | Sort-Object Name | ForEach-Object { $sum[$_.Name] = (Get-FileHash -LiteralPath $_.FullName).Hash }
  $sum
}
$steady = @($sums[0].Keys | Where-Object { $sums[0][$_] -eq $sums[1][$_] })
$other = @($steady | Where-Object { $sums[0][$_] -ne $sums[2][$_] })
Test-Row (@($steady -match '^digest_').Count -ge 2 -and @($steady -match '_trace\.bin$').Count -ge 2) "two plays without her window repeat both scenes and their rays: $($steady.Count) of $($sums[0].Count) files"
Test-Row ($steady.Count -gt 0 -and $other.Count -eq 0) "what they repeat has the same bytes with her window: $($other.Count) differ $other"
$log = Get-Content -LiteralPath "$Out\bvh_viewer.log" -Raw
Test-Row ($null -eq $log -or $log -notmatch '\[ERROR\]') "her log has no error"
Test-Row ($shown.Colours -gt 200) "her window shows the scene: $($shown.Colours) colours in its right half (window.png)"
"$($script:failed) FAIL"
exit $(if ($script:failed) { 1 } else { 0 })
