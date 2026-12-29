# The reflections' mean lobe weight as a shader reads it (tests.cpp): dlaa_helper/rt_path.hlsli LobeMeanWeight and
# LobeShares over rt_lobe_weight.h against the integral, and ../material_shine.hlsli's means, on the GPU; its CONTROLs must fail. amd64. Also the committed header
# against its generator (rt_lobe_weight.py --check).
# -Nrd: NRD's Shaders folder (build\downloads\nrd\NRD_94d2fa2_mix\Shaders, as build.ps1's; CONTROL a's fit).
# The GPU run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock ticket,
# not no lock). -NoLock: the caller already holds the GPU lock.
param([string]$Nrd = '', [string]$Lock = '', [string]$OutDir = '', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_lobe_weight'
if ($Nrd -eq '') { $Nrd = Join-Path $repairRoot 'build\downloads\nrd\NRD_94d2fa2_mix\Shaders' }
& python -I -B (Join-Path $repairRoot 'src\games\twattila\dlaa_helper\rt_lobe_weight.py') --check
if ($LASTEXITCODE -ne 0) { throw 'rt_lobe_weight.h is not what rt_lobe_weight.py writes' }
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = if ($OutDir) { $OutDir } else { Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_lobe_weight') (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "$testRoot\tests.cpp" /Fe:lobe_weight.exe /link d3d11.lib d3dcompiler.lib dxgi.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'lobe weight test compile failed' }
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_lobe_weight (GPU)' -Kind shared -SettleS 0 -NeedVramGb 1 -NeedRamGb 1 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  & (Join-Path $testBuild 'lobe_weight.exe') $repairRoot $Nrd | Tee-Object -FilePath (Join-Path $testBuild 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'lobe weight test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
