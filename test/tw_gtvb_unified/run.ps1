# The one pass with GT-VBAO (tests.cpp), Steps 1a, S and 1b: G-0 (shader bytes against -Base's bitmask.hlsli / bitmask_ssao.hlsli /
# shared.h / light_bounce_trace.hlsli, git copies), G-1 (ao_bitmask_gtvb's AO against ao_bitmask's) on the GPU at 3840 x 2160 under a shared
# ticket of tools/tw's GPU lock; -Warp (or RENODX_TW_TEST_WARP=1): WARP, a quick subset, no lock. -NoLock: the caller
# holds the lock. -NotAfter 'HH:mm' (PC clock, today): the test never starts past it (exit 3; checked before and after
# the lock). -EmbedBase / -EmbedTree <build folder>: G-0's built bytes besides: every .cso of Attila, Thrones, Rome II
# and Ryse (their <add-on>.include\embed) equal, the tree's new ones (ao_bitmask_gtvb*, ao_bitmask_sky*, light_bounce_trace_gtvb*) aside.
param([string]$Base = 'atn-mods', [string]$Lock = '', [switch]$Warp, [switch]$NoLock, [string]$NotAfter = '',
      [string]$EmbedBase = '', [string]$EmbedTree = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_gtvb_unified'
# Test programs only in the maintainer's excluded folder.
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_gtvb_unified'
$baseCopies = Join-Path $testBuild 'base'
New-Item -ItemType Directory -Force -Path $baseCopies | Out-Null
$deadline = if ($NotAfter) { [datetime]::ParseExact($NotAfter, 'HH:mm', $null) } else { [datetime]::MaxValue }
$failed = 0
if ($EmbedBase -and $EmbedTree) {
  foreach ($addon in @('twattila', 'twthronesofbritannia', 'twrome2', 'rysesonofrome')) {
    $baseFolder = Join-Path $EmbedBase "$addon.include\embed"
    $treeFolder = Join-Path $EmbedTree "$addon.include\embed"
    $baseFiles = @(Get-ChildItem -LiteralPath $baseFolder -Filter '*.cso' | Sort-Object Name)
    $treeFiles = @(Get-ChildItem -LiteralPath $treeFolder -Filter '*.cso' | Where-Object { $_.Name -notlike 'ao_bitmask_gtvb*' -and $_.Name -notlike 'ao_bitmask_sky*' -and $_.Name -notlike 'light_bounce_trace_gtvb*' } | Sort-Object Name)
    $apart = @(Compare-Object ($baseFiles | ForEach-Object Name) ($treeFiles | ForEach-Object Name))
    foreach ($file in $baseFiles) {
      $other = Join-Path $treeFolder $file.Name
      if ((Test-Path -LiteralPath $other) -and (Get-FileHash -LiteralPath $file.FullName).Hash -ne (Get-FileHash -LiteralPath $other).Hash) { $apart += $file.Name }
    }
    "0 G-0 built bytes, ${addon}: $($baseFiles.Count) base .cso, $($apart.Count) apart$(if ($apart.Count) { ': ' + ($apart -join ', ') })"
    if ($apart.Count -or -not $baseFiles.Count) { $failed++ }
  }
}
Set-Location -LiteralPath $repairRoot
foreach ($file in @('bitmask.hlsli', 'bitmask_ssao.hlsli', 'shared.h', 'light_bounce_trace.hlsli')) {
  # cmd's redirect keeps git's bytes (PowerShell 5.1's would re-encode them).
  & cmd /c "git show ${Base}:src/games/twattila/$file > `"$(Join-Path $baseCopies $file)`""
  if ($LASTEXITCODE -ne 0) { throw "git show $Base $file failed" }
}
$env:PATH = "C:\Program Files (x86)\Microsoft Visual Studio\Installer;$env:PATH"
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
Set-Location -LiteralPath $testBuild
# PowerShell 5.1 turns a native tool's stderr into errors under 'Stop': judge clang-cl and the test by exit codes.
$ErrorActionPreference = 'Continue'
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT `
  /DNOMINMAX /DWIN32=1 "/I$repairRoot" "$testRoot\tests.cpp" /Fe:gtvb_unified.exe `
  /link /OPT:REF /OPT:ICF d3d11.lib d3dcompiler.lib dxguid.lib 2>&1 | ForEach-Object { "$_" }
if ($LASTEXITCODE -ne 0) { throw 'GT-VB unified test compile failed' }
$ErrorActionPreference = 'Stop'
if ((Get-Date) -gt $deadline) { "Past -NotAfter $NotAfter`: the test not started."; exit 3 }
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
$callerWarp = $env:RENODX_TW_TEST_WARP
$Warp = $Warp -or $env:RENODX_TW_TEST_WARP -eq '1'
if ($Warp) {
  $env:RENODX_TW_TEST_WARP = '1'
} elseif ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} else {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_gtvb_unified (GPU, 4K)' -Kind 'shared' -SettleS 0 -Lock $Lock
}
try {
  if ((Get-Date) -gt $deadline) { "Past -NotAfter $NotAfter (the lock came late): the test not started."; exit 3 }
  $ErrorActionPreference = 'Continue'
  # UTF-8 without a BOM (Tee-Object writes UTF-16 in PowerShell 5.1).
  $runLog = Join-Path $testBuild 'last_run.txt'
  [IO.File]::WriteAllText($runLog, '')
  & (Join-Path $testBuild 'gtvb_unified.exe') $repairRoot $baseCopies (Join-Path $repairRoot 'build\twattila.include\embed') 2>&1 | ForEach-Object { "$_"; [IO.File]::AppendAllText($runLog, "$_`r`n") }
  if ($LASTEXITCODE -ne 0) { $failed++ }
} finally {
  $ErrorActionPreference = 'Stop'
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
if ($failed) { throw "GT-VB unified test failed ($failed)" }
