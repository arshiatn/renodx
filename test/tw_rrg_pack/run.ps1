# AMD FSR Ray Regeneration's passes of ours (tests.cpp; dlaa_helper/rt_rrg_*.hlsl) on the card against AMD's own packing from
# the FidelityFX SDK kit. amd64. AMD's denoiser itself is not loaded, no AMD card is needed.
# -Groups: tests.cpp's groups, comma separated ('all', 'mutants' or 'all,mutants': both). -Recordings: recording.py's files.
# -Bin: the folder of dxcompiler.dll and dxil.dll. -Amd: the kit's folder. -Out: the program's and the log's folder.
# -Compile: the program alone (inside build_lock.py). -Run: the last program alone. Neither: both.
# -DebugLayer: D3D12's debug layer on, its errors fail the run. -Lock: another lock file for the card's ticket.
param([string]$Groups = 'all', [string[]]$Recordings = @(), [string]$Bin = '', [string]$Amd = '', [string]$Out = '', [switch]$Compile, [switch]$Run,
  [switch]$DebugLayer, [string]$Lock = '')
$ErrorActionPreference = 'Stop'
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools'
$repository = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$Recordings = @($Recordings | ForEach-Object { $_ -split ',' } | Where-Object { $_ })  # powershell -File hands a list over as one string
if ($Bin -eq '') { $Bin = Join-Path $repository 'bin' }
if (-not (Test-Path -LiteralPath (Join-Path $Bin 'dxcompiler.dll'))) { $Bin = 'D:\Dev\renodx\bin' }
if ($Amd -eq '') { $Amd = Join-Path $tools 'amdsdk\FidelityFX-SDK-v2.4.0' }
if ($Out -eq '') { $Out = Join-Path (Join-Path $tools 'tw\testbin\tw_rrg_pack') (Split-Path -Leaf $repository) }
$shaders = Join-Path $Amd 'Samples\Denoisers\FidelityFX_Denoiser\dx12\shaders'
# SDK 2.4.0's files the test reads or was written from; another kit needs a new look at amd_reference.hlsl.
$kit = @{
  'UnitVector.hlsli'         = '4a82940fcd24a6659ba30a905558a326305b914ba771d6a693f4a136bfea85cc'
  'Transformation.hlsli'     = '80a91841404ef316c902c601901ff51420f16a3192c065ed010393092598254c'
  'Numeric.hlsli'            = '4702523652f36f14d581ec164687a036868d2e895f39d045352ce1dc92c5078a'
  'Types.h'                  = '832526f6e9606af978dde4d524a2ae9620ab53dfb3b399bc391a866438fc5ebc'
  'DenoisingPrepare.cs.hlsl' = '648b6fecac8cf781d243fdc2c81975e6823fa48aa0c7f286db18c847c7bafd08'
  'PathTracing.cs.hlsl'      = 'c7db03853935e6100ee3abc00ed64032d3912fd41b4752031c5222e19a3aa7e4'
  'PackedData.h'             = '45a255d0aa034cc69efcbd2f23d6cb89a64dcb05b51c59e3fe492c8c90955466'
}
foreach ($file in $kit.Keys) {
  if ((Get-FileHash -LiteralPath (Join-Path $shaders $file) -Algorithm SHA256).Hash -ne $kit[$file]) { throw "$file is not SDK 2.4.0's" }
}
New-Item -ItemType Directory -Force -Path $Out | Out-Null
$program = Join-Path $Out 'rrg_pack.exe'
if ($Compile -or -not $Run) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Push-Location -LiteralPath $Out
  try {
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /I $shaders "$PSScriptRoot\tests.cpp" "/Fe:$program" /link d3d12.lib dxgi.lib dxguid.lib
    if ($LASTEXITCODE -ne 0) { throw 'the test did not compile' }
  } finally {
    Pop-Location
  }
}
if ($Compile) { return }
$lockModule = Join-Path $tools 'tw\lab\GpuLock.psm1'
$record = $null
if (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note "tw_rrg_pack $Groups" -Kind shared -SettleS 0 -NeedVramGb 2 -NeedRamGb 1 -Lock $Lock
}
$callerLayer = $env:RRG_TEST_DEBUG_LAYER
try {
  $env:RRG_TEST_DEBUG_LAYER = if ($DebugLayer) { '1' } else { $null }
  & $program $repository $Bin $shaders $Groups @Recordings | Tee-Object -FilePath (Join-Path $Out 'last_run.txt') | Where-Object { $_ -notmatch '^ok ' }
  $code = $LASTEXITCODE
} finally {
  $env:RRG_TEST_DEBUG_LAYER = $callerLayer
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
if ($code -ne 0) { throw 'tw_rrg_pack failed' }
