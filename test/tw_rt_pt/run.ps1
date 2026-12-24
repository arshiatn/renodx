# The unified mode's ReSTIR PT module's settings and shared functions (tests.cpp: the gates): the settings on the CPU, the
# rest on the graphics card, under the maintainer's shared GPU lock where there is one, a ticket a part. Three programs: the tests
# (at most about 3 min a part at the first run, whose kernels are kept in -Out), CONTROL_PT_PARAMS_NONRR's and PICTURE_ODD's (part odd).
# -Bin: the folder of dxcompiler.dll and dxil.dll (the repository's bin; a worktree without one: the main checkout's).
# -Rtxdi: RTXDI-Library's root (build\downloads' extracted b67f61cd). -Agility: the folder of the Agility SDK's D3D12Core.dll,
# which the _omm form of the leaves with holes needs (without it Windows' own D3D12, and that form is not run). -Out: the
# programs' folder. -Hard: the most seconds the card may take for a part. -Parts: some of the card's parts (a,b; default $every). -BuildOnly: the programs only (in a build slot); -NoBuild: the tests with the programs as they are (so no build
# slot waits for the card).
param([string]$Bin = '', [string]$Rtxdi = '', [string]$Agility = '', [string]$Out = '', [int]$Hard = 300, [string[]]$Parts = @(), [switch]$BuildOnly, [switch]$NoBuild)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\part_names.ps1')
$every = 'module', 'temporal', 'spatial', 'light', 'uncovered', 'still', 'holes', 'nearing', 'sky', 'odd'
$Parts = if ($Parts) { Get-PartNames $Parts $every } else { $every }
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
if ($Rtxdi -eq '') { $Rtxdi = Join-Path $repairRoot 'build\downloads\rtxdi\extracted\RTXDI-Library-b67f61cd' }
if ($Agility -eq '') { $Agility = Join-Path $repairRoot 'build\downloads\agility\1.621.0\extracted\build\native\bin\x64' }
# Test programs only in the maintainer's excluded folder, one a worktree.
if ($Out -eq '') { $Out = Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_rt_pt') (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $Out | Out-Null
Set-Location -LiteralPath $Out
if (-not $NoBuild) {
  if (Test-Path -LiteralPath "$Agility\D3D12Core.dll") {
    New-Item -ItemType Directory -Force -Path (Join-Path $Out 'D3D12') | Out-Null
    Copy-Item -Path "$Agility\*.dll" -Destination (Join-Path $Out 'D3D12') -Force
  }
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  foreach ($program in @(@('rt_pt', @()), @('rt_pt_control', @('/DCONTROL_PT_PARAMS_NONRR')), @('rt_pt_odd', @('/DPICTURE_ODD')))) {
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS @($program[1]) `
      -Wno-invalid-offsetof "-imsvc$Rtxdi\Include" "$PSScriptRoot\tests.cpp" "$Rtxdi\Source\ReSTIRPT.cpp" "$Rtxdi\Source\RtxdiUtils.cpp" `
      "/Fe:$($program[0]).exe" /link d3d12.lib dxgi.lib dxguid.lib
    if ($LASTEXITCODE -ne 0) { throw "ReSTIR PT module test compile failed ($($program[0]))" }
  }
}
if ($BuildOnly) { return }
foreach ($program in 'rt_pt', 'rt_pt_control') {
  "=== $program, settings"
  & (Join-Path $Out "$program.exe") $repairRoot $Bin "$Rtxdi\Include" settings | Tee-Object -FilePath (Join-Path $Out "$program.txt")
  if ($LASTEXITCODE -ne 0) { throw "ReSTIR PT module test failed ($program)" }
}
'=== rt_pt on the graphics card'
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$locked = Test-Path -LiteralPath $lockModule
if ($locked) { Import-Module $lockModule -Force }
foreach ($part in $Parts) {
  $record = $null
  $program = if ($part -eq 'odd') { 'rt_pt_odd' } else { 'rt_pt' }
  if ($locked) { $record = Enter-GpuLock -Script $PSCommandPath -Note "tw_rt_pt $part (GPU), at most 3 min, limit $Hard s" -Kind shared -SettleS 0 -NeedVramGb 2 -NeedRamGb 2 }
  try {
    $clock = [Diagnostics.Stopwatch]::StartNew()
    $process = Start-Process -FilePath (Join-Path $Out "$program.exe") -ArgumentList "`"$repairRoot`"", "`"$Bin`"", "`"$Rtxdi\Include`"", $part -NoNewWindow -PassThru `
      -RedirectStandardOutput (Join-Path $Out "rt_pt_$part.txt") -RedirectStandardError (Join-Path $Out "rt_pt_$part.err")
    $null = $process.Handle  # its exit code stays readable
    if (-not $process.WaitForExit($Hard * 1000)) {
      $process.Kill()
      throw "ReSTIR PT module test ($part): over $Hard s, stopped"
    }
  } finally {
    if ($record) { Exit-GpuLock -Record $record }
  }
  Get-Content -LiteralPath (Join-Path $Out "rt_pt_$part.txt")
  "($part`: $([int]$clock.Elapsed.TotalSeconds) s)"
  if ($process.ExitCode -ne 0) { throw "ReSTIR PT module test failed ($part)" }
}
$open = @(Select-String -LiteralPath ($Parts | ForEach-Object { Join-Path $Out "rt_pt_$_.txt" }) -Pattern '^FAIL \(open').Count
"RT PT: every counted gate PASS$(if ($open) { "; $open open FAIL above, not counted, waits for a ruling" })"
