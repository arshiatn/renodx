# RT AO at Half Resolution (NVIDIA)'s filters against RTXPT 1.9.0's (tests.cpp; R-1994 T-1): dlaa_helper/rt_ao_filter.hlsl and
# rt_d3d12.hpp's own history rule over made-up frames, against a CPU reference. amd64. On the graphics card (about
# 1.5 minutes, 1 GB).
# -Bin: the folder of dxcompiler.dll and dxil.dll (the repository's bin; a worktree without one: the main checkout's).
# The card run takes a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock
# ticket). -NoLock: the caller already holds the GPU lock.
# -Fault: one place of the helper's lines changed ($faults below), the reset's lines alone, no card: exactly the lines named there fail.
# -CompileOnly / -NoCompile: the program alone (in a build slot), then the run.
param([string]$Bin = '', [string]$Lock = '', [switch]$NoLock, [switch]$CompileOnly, [switch]$NoCompile, [ValidateSet('', 'no_row', 'not_kept', 'cut_lost', 'gi_over_cut', 'gi_over_normals', 'sky_over_cut', 'votes_over_cut', 'pt_flat', 'gi_flat', 'di_flat', 'ao_flat', 'rrg_flat', 'depth_untold')][string]$Fault = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_rt_ao_half'
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
# Test programs only in the maintainer's excluded folder, one a worktree: two lanes may build this test at once.
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_rt_ao_half'
$testBuild = Join-Path $testBuild (Split-Path -Leaf $repairRoot)
if ($Fault) { $testBuild = "${testBuild}_$Fault" }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
$faults = @{
  # The Denoiser row not compared.
  no_row = @{ Name = 'host_types'; Changes = @(@('(?m)^  bool nrd = false;.*\n', ''), @(', \.nrd = nrd', ''))
              Fails = @('all pairs', 'the Denoiser row, no rays'' AO', 'the Denoiser row, the rays'' AO at Half') }
  # A reset no upscale took yet is lost.
  not_kept = @{ Name = 'main_change'; Changes = @(, @('ao_denoiser_reset \|\| ', '')); Fails = @('the upscaler''s') }
  # AMD's denoisers hear a cut from the trace's own word alone; ReSTIR GI, the kept sky and NEE-AT not at all.
  cut_lost = @{ Name = 'host_rrg_cut'; Changes = @(, @('SceneReset\(shared\) \|\| ', '')); Fails = @('AMD''s denoisers') }
  gi_over_cut = @{ Name = 'host_gi_history'; Changes = @(, @(' && !SceneReset\(shared\)', '')); Fails = @('ReSTIR GI''s history') }
  # Its history goes on although the last frame kept no drawn normals.
  gi_over_normals = @{ Name = 'host_gi_history'; Changes = @(, @(' && last_faces_fit', '')); Fails = @('ReSTIR GI''s reuse waits') }
  sky_over_cut = @{ Name = 'host_sky_history'; Changes = @(, @(' && !SceneReset\(shared\)', '')); Fails = @('Path-Traced Ambient''s kept sky') }
  votes_over_cut = @{ Name = 'host_neeat_cut'; Changes = @(, @('(?m)^    if \(SceneReset\(shared\)\) neeat_\.state\.Forget\(\);\n', '')); Fails = @('NEE-AT''s lists') }
  # One reader of the motion does not say that its z is there; all of them take a z nobody told them of.
  pt_flat = @{ Name = 'host_pt_motion'; Changes = @(, @(' && MotionHasDepth\(shared\)', ' && false')); Fails = @('ReSTIR PT hears') }
  gi_flat = @{ Name = 'host_gi_motion'; Changes = @(, @(' \| \(MotionHasDepth\(shared\) \? GI_OBJECT_DEPTH : 0u\)', '')); Fails = @('ReSTIR GI hears') }
  di_flat = @{ Name = 'host_di_motion'; Changes = @(, @(' \| \(MotionHasDepth\(shared\) \? DI_OBJECT_DEPTH : 0u\)', '')); Fails = @('ReSTIR DI hears') }
  ao_flat = @{ Name = 'host_constants'; Changes = @(, @(' \| \(ao_motion_depth \? AO_FORM_MOTION_DEPTH : 0u\)', '')); Fails = @('the ambient filter hears') }
  rrg_flat = @{ Name = 'host_rrg_flags'; Changes = @(, @(' \| \(MotionHasDepth\(shared\) \? RRG_GAME_DEPTH : 0u\)', '')); Fails = @('AMD''s pack hears') }
  depth_untold = @{ Name = 'host_motion_depth'; Changes = @(, @(' \|\| \(shared\.rt_scene_flags & dlaa_bridge::RT_SCENE_MOTION_DEPTH\) == 0', ''))
                    Fails = @('ReSTIR PT hears', 'ReSTIR GI hears', 'ReSTIR DI hears', 'the ambient filter hears', 'AMD''s pack hears') }
}

# Not seen: a line the helper adds behind a cut-out piece (or between two), which would change the rule after it.
# The helper's own lines, from the line that starts with From to the first one after it that ends with To; each From once.
$helper = @{}
foreach ($file in 'rt_d3d12.hpp', 'main.cpp', 'rt_di_settings.hpp') {
  $helper[$file] = [IO.File]::ReadAllText((Join-Path $repairRoot "src\games\twattila\dlaa_helper\$file")).Replace("`r`n", "`n")
}
$slices = @(
  @{ Name = 'host_types'; From = 'enum class AoDenoiser : uint8_t {'; To = 'return {.denoiser = denoiser, .reconstructed = reconstructed, .nrd = nrd};'; End = "`n}" }
  @{ Name = 'host_bits'; From = '  static constexpr uint32_t AO_FORM_HISTORY = 1;'; To = 'AO_FORM_TRUTH = 16;' }
  @{ Name = 'host_eye'; From = '  std::array<float, 16> EyeRows(std::span<const float, 16> sent) const {'; To = '    return rows;'; End = "`n  }" }
  @{ Name = 'host_reset'; From = '    const AoDenoising ao_denoising = AoDenoisingOf(shared, rrg_shows);'; To = 'const bool denoisers_restart = ao_denoiser_changed || cut;' }
  @{ Name = 'host_history'; From = '          const std::array<uint32_t, 2> trace_size = {shared.rt_width, shared.rt_height};'; To = 'RigidView(ao_half_view_projection_.data());' }
  @{ Name = 'host_constants'; From = '          const uint32_t half_width = (shared.rt_width + 1) / 2;'; To = 'AO_FORM_TRUTH : 0u);' }
  @{ Name = 'host_kept'; From = "            ao_half_frame_ = frame;"; To = 'ao_half_parity_ ^= 1u;' }
  @{ Name = 'host_scene_reset'; From = '  static bool SceneReset(const dlaa_bridge::Shared& shared) {'; To = '!= 0; }' }
  @{ Name = 'host_rrg_cut'; From = '    ask.cut = ask.cut || '; To = '!= 0);' }
  @{ Name = 'host_gi_history'; From = '          if (history_valid_ && reuse_frame_ != UINT32_MAX && reuse_frame_ + 1 == frame'; To = 'flags |= PATH_REUSE_HISTORY;'; End = "`n          }" }
  @{ Name = 'host_sky_history'; From = '        const bool sky_history = history_valid_ && '; To = ';' }
  @{ Name = 'host_neeat_cut'; From = '    if (SceneReset(shared)) neeat_.state.Forget();'; To = 'std::fill_n(to_previous, listed_lights_, NO_MATCHING_LIGHT);'; End = "`n    }" }
  @{ Name = 'host_nrd_motion'; From = '  ID3D12Resource* NrdMotion(const dlaa_bridge::Shared& shared) const {'; To = '    return motion_.Get();'; End = "`n  }" }
  @{ Name = 'host_motion_depth'; From = '  bool MotionHasDepth(const dlaa_bridge::Shared& shared) const {'; To = 'format == DXGI_FORMAT_R16G16B16A16_FLOAT;'; End = "`n  }" }
  @{ Name = 'di_bits'; File = 'rt_di_settings.hpp'; From = 'inline constexpr uint32_t DI_OBJECT_MOTION = '; To = 'DI_OBJECT_DEPTH = 131072;' }
  @{ Name = 'host_pt_motion'; From = '          pt_frame.game_motion = '; To = 'pt_frame.game_depth = pt_frame.game_motion && MotionHasDepth(shared);' }
  @{ Name = 'host_gi_motion'; From = '                           | ((gi_motion != nullptr && bounce_motion_views_[0] == gi_motion) ? (GI_OBJECT_MOTION'; To = ' : 0u)) : 0u)' }
  @{ Name = 'host_di_motion'; From = '      if (ID3D12Resource* const motion = ((passes && decided.neeat == nullptr) ? NamedMotion(shared) : nullptr); motion != nullptr) {'; To = 'DI_OBJECT_DEPTH : 0u);'; End = "`n      }" }
  @{ Name = 'host_ao_motion'; From = '          ID3D12Resource* const ao_motion = NamedMotion(shared);'; To = 'const bool ao_motion_depth = ao_moved && MotionHasDepth(shared);' }
  @{ Name = 'host_rrg_flags'; From = '        .flags = RRG_GUIDES | (moved != nullptr ? RRG_GAME_MOTION : 0u)'; To = 'RRG_SQUARED_LOBE : 0u),' }
  @{ Name = 'main_change'; File = 'main.cpp'; From = '        // One not taken yet stays (a frame traced and not upscaled).'; To = 'ao_denoising = asked;' }
  @{ Name = 'main_take'; File = 'main.cpp'; From = '    const bool denoiser_changed = std::exchange('; To = 'false);' }
)
foreach ($slice in $slices) {
  $file = if ($slice.File) { $slice.File } else { 'rt_d3d12.hpp' }
  $source = $helper[$file]
  $first = $source.IndexOf("`n" + $slice.From)
  if ($first -lt 0 -or $source.IndexOf("`n" + $slice.From, $first + 1) -ge 0) { throw "${file}: '$($slice.From.Trim())' is not there once: the test must follow the helper" }
  $last = $source.IndexOf($slice.To, $first)
  if ($last -lt 0 -or $last - $first -gt 4000) { throw "${file}: '$($slice.To)' does not follow '$($slice.From.Trim())'" }
  $text = $source.Substring($first + 1, $last + $slice.To.Length - $first - 1) + $slice.End + "`n"
  if ($Fault -and $faults[$Fault].Name -eq $slice.Name) {
    foreach ($change in $faults[$Fault].Changes) {
      if ([regex]::Matches($text, $change[0]).Count -ne 1) { throw "The fault '$Fault': its place in $file" }
      $text = [regex]::Replace($text, $change[0], $change[1])
    }
  }
  [IO.File]::WriteAllText((Join-Path $testBuild "$($slice.Name).inc"), $text)
}

Set-Location -LiteralPath $testBuild
if (-not $NoCompile) {
# clang-cl finds Visual Studio and the Windows SDK by itself (the developer shell once hung here on a busy PC).
& 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /I $testBuild "$testRoot\tests.cpp" /Fe:rt_ao_half.exe /link d3d12.lib dxgi.lib dxguid.lib
if ($LASTEXITCODE -ne 0) { throw 'RT AO half test compile failed' }
}
if ($CompileOnly) { exit 0 }
if ($Fault) {
  $lines = @(& (Join-Path $testBuild 'rt_ao_half.exe') rules)
  $lines
  $failed = @($lines -match '^FAIL')
  $missed = @($faults[$Fault].Fails | Where-Object { -not ($failed -match "^FAIL reset: $_") })
  if ($missed.Count -ne 0 -or $failed.Count -ne $faults[$Fault].Fails.Count) { throw "The fault '$Fault' did not fail exactly its lines" }
  "The fault '$Fault' was seen: $($failed.Count) lines, no other"
  exit 0
}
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
