# The helper's rays on open surfaces and the sky (tests.cpp): specular occlusion and the reflections' share on an open or
# roofed ground, Path-Traced Ambient's sky on open surfaces, the fog's sky texels, the glow's shader unit; the helper's own
# rt_path.cs_6_5.hlsl and rt_fog.cs_6_5.hlsl on the GPU.
# -Arch amd64 (default) | x86: the test's build (x86 is a second compile: the helper ships amd64's DXIL, d_r970_glow
# rrg-4r ruling f).
# -Parts: tests.exe's parts (digits; '' = its default, every part: 123456). Part 6 judged is minutes on the GPU, hours on WARP.
# -Bin: the folder of dxcompiler.dll and dxil.dll (amd64: the repository's bin, a worktree without one: the main
# checkout's; x86: bin\dxc_2026_02_20.zip's bin\x86 pair, extracted once to the test folder's dxc_x86, an older DXC 1.9
# release than bin's). The DXC's version is the run record's first line.
# -Expect exact (default: the helper since its fixes) | now (the old helper's values hold, the exact ones fail: the bias seen).
# -Lock: a shared ticket of tools/tw's GPU lock while the exe runs (another lock file; '' = the default gpu_job.lock ticket). -Warp
# (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock. -NoLock: the caller already holds the GPU lock.
param([string]$Bin = '', [ValidateSet('amd64', 'x86')][string]$Arch = 'amd64', [string]$Parts = '',
      [ValidateSet('exact', 'now')][string]$Expect = 'exact', [string]$Lock = '', [switch]$Warp, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_rt_open_sky'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Arch -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder.
$testHome = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_rt_open_sky'
$testBuild = if ($Arch -eq 'x86') { Join-Path $testHome 'x86' } else { $testHome }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
if ($Bin -eq '' -and $Arch -eq 'x86') {
  $Bin = Join-Path $testHome 'dxc_x86'
  if (-not (Test-Path -LiteralPath (Join-Path $Bin 'dxcompiler.dll'))) {
    $zip = @((Join-Path $repairRoot 'bin\dxc_2026_02_20.zip'), 'D:\Dev\renodx\bin\dxc_2026_02_20.zip') | Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
    if (-not $zip) { throw 'No bin\dxc_2026_02_20.zip for the x86 DXC: pass -Bin <folder of the x86 dxcompiler.dll and dxil.dll>' }
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    New-Item -ItemType Directory -Force -Path $Bin | Out-Null
    $archive = [System.IO.Compression.ZipFile]::OpenRead($zip)
    try {
      foreach ($name in 'dxcompiler.dll', 'dxil.dll') {
        $entry = $archive.Entries | Where-Object { $_.FullName -eq "bin/x86/$name" }
        if (-not $entry) { throw "No bin/x86/$name in $zip" }
        [System.IO.Compression.ZipFileExtensions]::ExtractToFile($entry, (Join-Path $Bin $name), $true)
      }
    } finally {
      $archive.Dispose()
    }
  }
}
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
if (-not (Test-Path -LiteralPath (Join-Path $Bin 'dxcompiler.dll'))) { $Bin = 'D:\Dev\renodx\bin' }
Set-Location -LiteralPath $testBuild
$target = if ($Arch -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=$target /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "$testRoot\tests.cpp" /Fe:rt_open_sky.exe /link d3d12.lib dxgi.lib dxguid.lib /LARGEADDRESSAWARE
if ($LASTEXITCODE -ne 0) { throw 'Open sky test compile failed' }
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
$callerWarp = $env:RENODX_TW_TEST_WARP
$Warp = $Warp -or $env:RENODX_TW_TEST_WARP -eq '1'
if ($Warp) {
  $env:RENODX_TW_TEST_WARP = '1'
} elseif ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note "tw_rt_open_sky $Expect $Arch parts '$Parts' (GPU)" -Kind shared -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  $runRecord = Join-Path $testBuild "last_run_$Expect.txt"
  $dxcVersion = (Get-Item -LiteralPath (Join-Path $Bin 'dxcompiler.dll')).VersionInfo.FileVersion
  "DXC $dxcVersion ($Bin); $Arch; parts '$Parts'" | Tee-Object -FilePath $runRecord
  $arguments = @($repairRoot, $Bin, $Expect) + @($Parts | Where-Object { $_ })
  & (Join-Path $testBuild 'rt_open_sky.exe') @arguments | Tee-Object -FilePath $runRecord -Append
  if ($LASTEXITCODE -ne 0) { throw 'Open sky test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
