# The path reuse arms' tests on the ReSTIR PT module's small picture (tests.cpp), on the graphics card under the maintainer's
# shared GPU lock where there is one, a ticket a part; reuse_judge.py then reads what the parts wrote (-Out\planes).
# -Bin, -Rtxdi, -Agility, -Out: as test\tw_rt_pt\run.ps1's. -Hard: the most seconds the card may take for a part. -Parts: which.
# A part that needs longer ends by itself and is called again with a new ticket. After a change of a shader or a view: empty planes first.
# -BuildOnly: the program and its shaders (in a build slot: tw_translate_ahead.ps1); -NoBuild: the tests with the program as it is.
param([string]$Bin = '', [string]$Rtxdi = '', [string]$Agility = '', [string]$Out = '', [int]$Hard = 180, [string[]]$Parts = @('bodies', 'truth', 'price', 'still', 'edge', 'walk', 'horse', 'walk_steady', 'horse_steady', 'one_motion', 'boost', 'lag', 'board', 'sky_walk', 'pairs', 'pair_still', 'pair_alone', 'pair_even', 'pair_above', 'pair_edge', 'pair_fresh', 'pair_walk', 'pair_horse', 'pair_walk_steady', 'pair_horse_steady', 'fade', 'fade_moves', 'fade_lamps', 'fade_pixel', 'fade_place', 'fade_wrapper', 'fade_new', 'fade_ask'), [switch]$BuildOnly, [switch]$NoBuild)
$ErrorActionPreference = 'Stop'
$Parts = @($Parts -split ',' | Where-Object { $_ })  # powershell -File hands a list over as one word
. (Join-Path $PSScriptRoot '..\tw_stop_program.ps1')
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
if ($Rtxdi -eq '') { $Rtxdi = Join-Path $repairRoot 'build\downloads\rtxdi\extracted\RTXDI-Library-b67f61cd' }
if ($Agility -eq '') { $Agility = Join-Path $repairRoot 'build\downloads\agility\1.621.0\extracted\build\native\bin\x64' }
# Test programs only in the maintainer's excluded folder, one a worktree.
if ($Out -eq '') { $Out = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_rt_pt_reuse') (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
Set-Location -LiteralPath $Out
if (-not $NoBuild) {
  if (Test-Path -LiteralPath "$Agility\D3D12Core.dll") {
    New-Item -ItemType Directory -Force -Path (Join-Path $Out 'D3D12') | Out-Null
    Copy-Item -Path "$Agility\*.dll" -Destination (Join-Path $Out 'D3D12') -Force
  }
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS `
    -Wno-invalid-offsetof "-imsvc$Rtxdi\Include" "$PSScriptRoot\tests.cpp" "$Rtxdi\Source\ReSTIRPT.cpp" "$Rtxdi\Source\RtxdiUtils.cpp" `
    '/Fe:rt_pt_reuse.exe' /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'path reuse test compile failed' }
}
# The pair passes' pictures as their buffer.
& python -I "$PSScriptRoot\make_patterns.py" "$repairRoot\src\games\twattila\dlaa_helper\pairing" (Join-Path $Out 'patterns')
if ($LASTEXITCODE -ne 0) { throw 'pair patterns failed' }
if ($BuildOnly) {
  . (Join-Path $PSScriptRoot '..\tw_translate_ahead.ps1')
  Invoke-TranslateAhead -Folder $Out -Beside 'patterns' -Runs @($Parts | ForEach-Object { @{ Exe = Join-Path $Out 'rt_pt_reuse.exe'; Arguments = $repairRoot, $Bin, "$Rtxdi\Include", $_; Note = $_ } })
  return
}
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$locked = Test-Path -LiteralPath $lockModule
if ($locked) { Import-Module $lockModule -Force }
$failed = @()
foreach ($part in $Parts) {
  do {
    $record = $null
    if ($locked) { $record = Enter-GpuLock -Script $PSCommandPath -Note "tw_rt_pt_reuse $part (GPU), at most 3 min, limit $Hard s" -Kind shared -SettleS 0 -NeedVramGb 2 -NeedRamGb 2 }
    try {
      $clock = [Diagnostics.Stopwatch]::StartNew()
      $process = Start-Process -FilePath (Join-Path $Out 'rt_pt_reuse.exe') -ArgumentList "`"$repairRoot`"", "`"$Bin`"", "`"$Rtxdi\Include`"", $part -NoNewWindow -PassThru `
        -RedirectStandardOutput (Join-Path $Out "$part.txt") -RedirectStandardError (Join-Path $Out "$part.err")
      $null = $process.Handle  # its exit code stays readable
      # It waits for the card after every pass: on a full processor each wake-up took 10 ms, a pass less than one.
      $process.PriorityClass = 'AboveNormal'
      if (-not $process.WaitForExit($Hard * 1000)) {
        Stop-CardProgram $process
        throw "path reuse test ($part): over $Hard s, stopped"
      }
    } finally {
      if ($record) { Exit-GpuLock -Record $record }
    }
    Get-Content -LiteralPath (Join-Path $Out "$part.txt")
    "($part`: $([int]$clock.Elapsed.TotalSeconds) s)"
  } while ($process.ExitCode -eq 3)  # its next run goes on from what planes has
  if ($process.ExitCode -ne 0) { $failed += $part }
}
if ($failed) { throw "path reuse test failed ($($failed -join ', '))" }
