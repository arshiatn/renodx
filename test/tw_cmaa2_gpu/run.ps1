# CMAA2 on the GPU (R-859; tests.cpp: Attila's six aa_cmaa2_* passes as anti_aliasing.hpp dispatches them, at
# 3840 x 2160, every preset on today's feed (g_aa_frame_gamma 2.2) and the fixed one (1), against aaf2_'s CPU model
# cmaa2_edges_test.py). The shaders are compiled from this tree with the build's flags (fxc cs_5_0, CMakeLists.txt's
# general fxc branch: __SHADER_TARGET_MAJOR / MINOR, NDEBUG, /Gec, /O3).
#
# Bars (set 12-07 before any data; never loosened):
#  B0 the working copy (aa_cmaa2_prepare) = t00^2.2 (today) / t00 (fixed), grey: every channel within 2^-10 relative
#     + 2^-24: one RGBA16F ULP, as D3D11.3 3.2.2 has float32 -> float16 round toward zero (2^-24 under 2^-14). No room
#     left for pow / the BT.2020 matrix: 12-07 measured 0.989 of the bar (5090 and WARP).
#  B1 the edge bits the edges pass stores (right / bottom of every scene pixel, 486 cells) = the CPU model's (CMAA2.hlsl
#     :464 luma, :478 deltas, :486-499 local contrast 0.1, :767-778 kept when delta - contrast > threshold) on the GPU's
#     own working copy: 0 off outside a band of 1e-5 x (1 + luma) (ours: float32 sqrt / dot order, ~80 ulps); the band's
#     count printed, and at least 99.9 % of the 11,943,936 bits judged.
#  B2 1-stop edges found (> 0.99, the model's min(ok) over its 400-level sweep 0.0005 - 8) from within one sweep step
#     (x1.0246) of aaf2_'s printed numbers, Low / Medium / High / Ultra today 0.1774 / 0.1203 / 0.0878 / 0.0640, fixed
#     0.1649 / 0.0723 / 0.0358 / 0.0181.
#  B3 Medium's false edges on the 10 % 1-px checker at 0.1 / 0.5 / 1 / 2 / 4 / 8 within 0.01 of the model's: today
#     0 / 0 / 0 / 1 / 1 / 1, fixed 0 / 0 / 0 / 0 / 0 / 1.
#  B4 the chain acts where it should and only there: every staircase found (>= 0.99) has changed texels, no flat scene
#     has one, no changed texel lies more than 2 px from a stored edge bit (ours: CMAA2 blends across its edges), and
#     every changed channel is finite and inside its 3x3 neighbourhood's [min, max] in t00 (past the frame 0 until
#     12-11; since R-1807 the frame's edge texel, as CMAA2.hlsl LoadSourceColor clamps), widened by 2^-6 + 3 x 2^-10
#     relative + 2^-24 (CMAA2's R11G11B10 deferred colour and the RGBA16F stores; added 12-10).
#  B5 (R-1807, set 12-11 before data) the frame's outermost row / column: 0 changed texels whose 3x3 on the frame is
#     flat, every preset and feed (the old loads past the frame read 0: a flat 0.18 corner became 0.152). Mutant: the
#     old shaders (unclamped Load) must FAIL B5.
#  CONTROL: B1 with today's stored edges against the model on the fixed feed's working copy must be off (> 0 bits) on
#     every preset.
#  Exit 0 only with all of them.
#
# -OutDir: where the csos and the exe are built and run (ATN's antivirus-excluded test folder, tools\tw\testbin); else
# build\. -CMakeCache: another tree's, for a worktree without a build (its FXC_BIN). amd64 only. -CompileOnly: build the
# csos and the exe, run nothing (the dry run). The run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock
# file; '' = the default gpu_job.lock). -Warp (or RENODX_TW_TEST_WARP=1): on WARP (CPU), no lock. -NoLock: the caller
# already holds the GPU lock.
param([string]$OutDir = '', [string]$CMakeCache = '', [string]$Lock = '', [switch]$Warp, [switch]$NoLock, [switch]$CompileOnly)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_cmaa2_gpu'
$testBuild = if ($OutDir) { $OutDir } else { Join-Path $repairRoot 'build\tw_cmaa2_gpu_test' }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null

$cache = @('build\CMakeCache.txt', 'build32\CMakeCache.txt') | ForEach-Object { Join-Path $repairRoot $_ } |
         Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
if ($CMakeCache) { $cache = $CMakeCache }
if (-not $cache) { throw 'No CMakeCache.txt: pass -CMakeCache (another tree''s)' }
$fxc = (Select-String -LiteralPath $cache -Pattern '^FXC_BIN:FILEPATH=(.*)$').Matches[0].Groups[1].Value
$shaders = Join-Path $repairRoot 'src\games\twattila'
foreach ($pass in @('prepare', 'edges', 'args', 'candidates', 'apply', 'resolve')) {
  $arguments = @((Join-Path $shaders "aa_cmaa2_$pass.cs_5_0.hlsl"), '/T', 'cs_5_0', '/D', '__SHADER_TARGET_MAJOR=5', '/D',
                 '__SHADER_TARGET_MINOR=0', '/DNDEBUG', '/Gec', '/nologo', '/O3', '/E', 'main', '/Fo', (Join-Path $testBuild "aa_cmaa2_$pass.cso"))
  # fxc's warnings go to stderr, which Windows PowerShell would turn into errors here.
  $ErrorActionPreference = 'Continue'
  & $fxc @arguments 2>$null | Out-Null
  $ErrorActionPreference = 'Stop'
  if ($LASTEXITCODE -ne 0) { throw "Compile failed: aa_cmaa2_$pass" }
}

$ErrorActionPreference = 'Continue'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
$ErrorActionPreference = 'Stop'
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /W3 `
    "$testRoot\tests.cpp" /Fe:cmaa2_gpu.exe /link d3d11.lib
if ($LASTEXITCODE -ne 0) { throw 'CMAA2 GPU test compile failed' }
if ($CompileOnly) {
  "Built $testBuild\cmaa2_gpu.exe and its six csos (-CompileOnly: not run)."
  exit 0
}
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
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_cmaa2_gpu (GPU)' -Kind shared -SettleS 0 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  & (Join-Path $testBuild 'cmaa2_gpu.exe') $testBuild
  if ($LASTEXITCODE -ne 0) { throw 'CMAA2 GPU test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
  $env:RENODX_TW_TEST_WARP = $callerWarp
}
