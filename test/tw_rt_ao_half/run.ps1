# RT AO at Half Resolution (NVIDIA)'s filters against RTXPT 1.9.0's (tests.cpp; R-1994 T-1): dlaa_helper/rt_ao_filter.hlsl and
# rt_d3d12.hpp's own history rule over made-up frames, against a CPU reference. amd64. On the graphics card (about
# 1.5 minutes, 1 GB).
# -Bin: the folder of dxcompiler.dll and dxil.dll (the repository's bin; a worktree without one: the main checkout's).
# The card run takes a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock
# ticket). -NoLock: the caller already holds the GPU lock.
param([string]$Bin = '', [string]$Lock = '', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_rt_ao_half'
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
# Test programs only in the maintainer's excluded folder, one a worktree: two lanes may build this test at once.
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_rt_ao_half'
$testBuild = Join-Path $testBuild (Split-Path -Leaf $repairRoot)
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null

# Not seen: a line the helper adds behind a cut-out piece (or between two), which would change the rule after it.
# The helper's own lines, from the line that starts with From to the first one after it that ends with To; each From once.
$source = [IO.File]::ReadAllText((Join-Path $repairRoot 'src\games\twattila\dlaa_helper\rt_d3d12.hpp')).Replace("`r`n", "`n")
$slices = @(
  @{ Name = 'host_types'; From = 'enum class AoDenoiser : uint8_t {'; To = 'return {.denoiser = denoiser, .reconstructed = reconstructed};'; End = "`n}" }
  @{ Name = 'host_bits'; From = '  static constexpr uint32_t AO_FORM_HISTORY = 1;'; To = 'AO_FORM_TRUTH = 16;' }
  @{ Name = 'host_eye'; From = '  std::array<float, 16> EyeRows(std::span<const float, 16> sent) const {'; To = '    return rows;'; End = "`n  }" }
  @{ Name = 'host_reset'; From = '    const AoDenoising ao_denoising = AoDenoisingOf(shared, rrg_shows);'; To = 'const bool denoisers_restart = ao_denoiser_changed || cut;' }
  @{ Name = 'host_history'; From = '          const std::array<uint32_t, 2> trace_size = {shared.rt_width, shared.rt_height};'; To = 'RigidView(ao_half_view_projection_.data());' }
  @{ Name = 'host_constants'; From = '          const uint32_t half_width = (shared.rt_width + 1) / 2;'; To = 'AO_FORM_TRUTH : 0u);' }
  @{ Name = 'host_kept'; From = "            ao_half_frame_ = frame;"; To = 'ao_half_parity_ ^= 1u;' }
)
foreach ($slice in $slices) {
  $first = $source.IndexOf("`n" + $slice.From)
  if ($first -lt 0 -or $source.IndexOf("`n" + $slice.From, $first + 1) -ge 0) { throw "rt_d3d12.hpp: '$($slice.From.Trim())' is not there once: the test must follow the helper" }
  $last = $source.IndexOf($slice.To, $first)
  if ($last -lt 0 -or $last - $first -gt 4000) { throw "rt_d3d12.hpp: '$($slice.To)' does not follow '$($slice.From.Trim())'" }
  $text = $source.Substring($first + 1, $last + $slice.To.Length - $first - 1) + $slice.End + "`n"
  [IO.File]::WriteAllText((Join-Path $testBuild "$($slice.Name).inc"), $text)
}

Set-Location -LiteralPath $testBuild
# clang-cl finds Visual Studio and the Windows SDK by itself (the developer shell once hung here on a busy PC).
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /I $testBuild "$testRoot\tests.cpp" /Fe:rt_ao_half.exe /link d3d12.lib dxgi.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'RT AO half test compile failed' }
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_rt_ao_half (GPU)' -Kind shared -SettleS 0 -NeedVramGb 1 -NeedRamGb 2 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  & (Join-Path $testBuild 'rt_ao_half.exe') $repairRoot $Bin | Tee-Object -FilePath (Join-Path $testBuild 'last_run.txt')
  if ($LASTEXITCODE -ne 0) { throw 'RT AO half test failed' }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
