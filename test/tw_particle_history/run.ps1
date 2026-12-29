# Smooth Half-Size Particles and Attila's Particles at Half Resolution on the GPU (tests.cpp), once a game: Warhammer
# III against its addon's shaders (build\twwarhammer3.include\embed) and the game's composite from the shader dump
# (bin\cmd_Decompiler-1.3.16\dump_shader_twwarhammer3_pack\cso, not in the repository: without it the Warhammer III
# test fails), Attila against its addon's (build32\twattila.include\embed; amd64: build\).
# Build both addons first. Run as x86 and amd64; -Time also times the passes at 4K on the device the run uses.
# The exe run holds a shared ticket of tools/tw's GPU lock, -Time the exclusive lock (-Lock: another lock file; '' =
# the default gpu_job.lock ticket, not no lock). -NoLock: the caller already holds the
# GPU lock (gpu_lock.py has no re-entry: it would wait on itself).
# -Games: one of the two alone. -Step build (the build queue's part) and -Step run: one half.
# -SheetsOnly: Attila's part 15 alone; -CardsOnly: its rows 16 to 18 alone. -Faults: each planted fault of part 15 and of those rows (with -SheetsOnly
# or -CardsOnly: of that part alone), a copy of the headers or shaders with one text changed (shaders by fxc of the Windows SDK, or -Fxc): its row must
# be red.
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'x86', [switch]$Time, [string]$Lock = '', [switch]$NoLock,
      [ValidateSet('all', 'wh3', 'attila')][string]$Games = 'all', [ValidateSet('all', 'build', 'run')][string]$Step = 'all',
      [switch]$SheetsOnly, [switch]$CardsOnly, [switch]$Faults, [string]$Fxc = '')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_particle_history'
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch $Architecture -HostArch amd64 -SkipAutomaticLocation
$testBuild = Join-Path $repairRoot "build\tw_particle_history_test_$Architecture"
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
$triple = if ($Architecture -eq 'x86') { 'i686-pc-windows-msvc' } else { 'x86_64-pc-windows-msvc' }
$archBuild = Join-Path $repairRoot $(if ($Architecture -eq 'x86') { 'build32' } else { 'build' })  # this arch's build (R-910)
$allGames = @(
  @{ Name = 'wh3'; Define = '/DPARTICLE_TEST_WH3'; Include = "$repairRoot\build\twwarhammer3.include"; Arguments = @("$repairRoot\bin\cmd_Decompiler-1.3.16\dump_shader_twwarhammer3_pack\cso") },
  @{ Name = 'attila'; Define = '/DPARTICLE_TEST_ATTILA'; Include = "$archBuild\twattila.include"; Arguments = @() }
)
if ($SheetsOnly -and $CardsOnly) { throw 'one of -SheetsOnly and -CardsOnly' }
if ($SheetsOnly -or $CardsOnly) { $Games = 'attila' }
$chosen = @($allGames | Where-Object { $Games -in 'all', $_.Name })
# The row that must be red; the file, its text (once in it) and what stands there instead (more pairs may follow).
$bind = 'native->PSSetConstantBuffers(SLOT, 1, &sheets);'
$layerConstants = 'native->PSSetConstantBuffers(particle_history::CONSTANTS_SLOT, 1, game.layer_constants.GetAddressOf());'
$blendBack = 'if (cover) native->OMSetBlendState(game.blend.Get(), game.blend_factor.data(), game.sample_mask);'
$planted = @(
  @('15. H4', 'effect_sheets.hpp', ' && answer == state.answers', ''),
  @('15. H2', 'effect_sheets.hpp', '!written.exchange(false, std::memory_order_relaxed) && asked', 'asked'),
  @('15. H3', 'effect_sheets.hpp', 'std::ranges::find(resources, dest) == resources.end()', 'dest == read_array.load(std::memory_order_relaxed)'),
  @('15. H2', 'effect_sheets.hpp', $bind, ''),
  @('15. H6', 'effect_sheets.hpp', 'const PredicateOff predicate_off(native);', ''),
  @('15. H7', 'effect_sheets.hpp', 'command.template GetCallbackData<T>().diffuse', '4'),
  @('15. H8', 'effect_sheets.hpp', 'const bool asked = SUCCEEDED(pictures->GetPrivateData(', 'ComPtr<ID3D11Resource> tagged; pictures->GetResource(tagged.GetAddressOf()); const bool asked = SUCCEEDED(tagged->GetPrivateData(', 'pictures->SetPrivateData(', 'tagged->SetPrivateData('),
  @('15. H9', 'effect_sheets.hpp', 'SLOT = 7;', 'SLOT = 11;'),
  @('15. H10', 'effect_sheets.hpp', 'if (cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return;', ''),
  @('15. H11', 'effect_sheets.hpp', $bind, ($bind + ' if (sheets != nullptr) return {};')),
  @('15. H12', 'effect_sheets.hpp', 'return {.finalize_callback = [](Context& drawn', 'return {.post_callback = [](Context& drawn'),
  @('15. H2', 'effect_sheets.hpp', $bind, ($bind + ' ID3D11Buffer* const off = nullptr; native->PSSetConstantBuffers(SLOT, 1, &off);')),
  @('16c', 'particle_small.ps_5_0.hlsl', 'void main(', '[earlydepthstencil] void main('),
  @('16a', 'particle_layer.hpp', 'native->OMSetDepthStencilState(mark_state, 1);', 'native->OMSetDepthStencilState(mark_state, 0);'),
  # The first card alone, a spark behind the smoke.
  @('16a', 'particle_layer.hpp', 'native->OMSetDepthStencilState(game.edge_state.Get(), 1);', 'native->OMSetDepthStencilState(game.edge_state.Get(), 1); native->DrawInstanced(6, 1, 0, 0); if (false)'),
  @('16b', 'particle_layer.h', 'SMALL_BAND = 0.25f', 'SMALL_BAND = -0.25f'),
  @('16b', 'particle_small.hlsli', ' - log2(PL.layer_scale)', ''),
  @('16c', 'particle_layer.hpp', 'if (mark) desc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;', 'if (mark) desc.DepthEnable = FALSE;'),
  @('16a', 'particle_layer.hpp', '.StencilPassOp = D3D11_STENCIL_OP_REPLACE', '.StencilPassOp = D3D11_STENCIL_OP_INCR_SAT'),
  @('16a', 'particle_layer.hpp', $layerConstants, '', $blendBack, ($blendBack + ' ' + $layerConstants)),
  @('16c', '--wrong-slots'),
  @('17r', 'particle_layer.hpp', 'runtime.ratio = {viewport.Width / runtime.layer_viewport.Width, viewport.Height / runtime.layer_viewport.Height};', 'runtime.ratio = {runtime.scale, runtime.scale};'),
  @('17s', 'particle_layer.hpp', '.ratio = runtime.ratio', '.ratio = {}'),
  @('17e', 'particle_layer.hpp', 'runtime.ratio[0] / light_width', '1.f / std::ceil(light_width / runtime.scale)', 'runtime.ratio[1] / light_height', '1.f / std::ceil(light_height / runtime.scale)'),
  @('18b', 'particle_layer.hpp', 'particle_history::Upload(native, constants, &objects.history);', ''),
  @('17d', 'particle_depth.ps_5_0.hlsl', 'min(ParticleFirstPixel(int2(v0.xy) + 1), int2(g_viewport_dimensions.xy)) - 1;', 'int2(g_viewport_dimensions.xy) - 1;'),
  @('18a', 'particle_layer.hpp', 'small_cards ? SMALL_CARD_LEVEL[', 'true ? SMALL_CARD_LEVEL['),
  @('18c', 'particle_history.hpp', 'native_->PSSetSamplers(SAMPLER_SLOT, 1, sampler.GetAddressOf());', ''),
  @('15. H5', 'effect_sheets.hpp', 'if (dest == read_array.load(std::memory_order_relaxed)) {', 'if (true) {'),
  @('15. H14', 'effect_sheets.hpp', 'internal::state = {.answers = internal::state.answers};', ''),
  @('15. H14', 'effect_sheets.hpp', '.answers = state.answers + 1}', '.answers = state.answers}')
)
# The layer's depth shader stands in the program itself: a planted one needs a program of its own, as a planted header does.
$depthShader = 'particle_depth.ps_5_0.hlsl'
$faultRows = if (-not $Faults) { '^$' } elseif ($SheetsOnly) { '^15' } elseif ($CardsOnly) { '^1[678]' } else { '.' }
if ($Step -ne 'run') {
function Build-Test($Game, [string]$Exe, [string[]]$Before = @()) {
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations $Game.Define @Before /I $repairRoot /I $Game.Include /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" "$testRoot\tests.cpp" /Fe:$Exe /link /OPT:REF /OPT:ICF user32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib
  if ($LASTEXITCODE -ne 0) { throw "Particle history test compile failed ($Exe)" }
}
foreach ($game in $chosen) { Build-Test $game "particle_history_$($game.Name).exe" }
if ($Faults -and $Fxc -eq '') { $Fxc = (Get-ChildItem 'C:\Program Files (x86)\Windows Kits\10\bin\*\x64\fxc.exe' | Sort-Object FullName | Select-Object -Last 1).FullName }
for ($index = 0; $index -lt $planted.Count; ++$index) {
  $row, $file, $texts = $planted[$index]
  if ($row -notmatch $faultRows -or $file -like '--*') { continue }
  $header = $file -like '*.hpp'
  $copy = Join-Path $testBuild "mut\$index"
  if (Test-Path -LiteralPath $copy) { Remove-Item -LiteralPath $copy -Recurse -Force }
  foreach ($folder in 'src\games\twattila', $(if ($header) { 'src\games\twattila\dlaa_helper' } else { 'src\games\twattila\shaders' })) {
    New-Item -ItemType Directory -Force -Path "$copy\$folder" | Out-Null
    Get-ChildItem -LiteralPath "$repairRoot\$folder" -File | Where-Object { $_.Extension -in '.hpp', '.h', '.hlsli', '.hlsl' } | Copy-Item -Destination "$copy\$folder"
  }
  foreach ($folder in $(if ($header) { 'utils', 'mods' } else { 'shaders' })) { Copy-Item -LiteralPath "$repairRoot\src\$folder" -Destination "$copy\src" -Recurse }
  $path = "$copy\src\games\twattila\$file"
  $text = [IO.File]::ReadAllText($path)
  for ($pair = 0; $pair -lt $texts.Count; $pair += 2) {
    if (([regex]::Matches($text, [regex]::Escape($texts[$pair]))).Count -ne 1) { throw "fault $index, row $row`: its text is not once in $file" }
    $text = $text.Replace($texts[$pair], $texts[$pair + 1])
  }
  [IO.File]::WriteAllText($path, $text, (New-Object System.Text.UTF8Encoding $false))
  if ($header) {
    Build-Test ($allGames | Where-Object { $_.Name -eq 'attila' }) "particle_history_fault_$index.exe" @('/I', $copy)
    continue
  }
  if ($file -eq $depthShader) {
    # Its header first (/FI): the guard in it keeps the add-on's own out.
    & $Fxc $path -T ps_5_0 /D __SHADER_TARGET_MAJOR=5 /D __SHADER_TARGET_MINOR=0 /Gec /nologo /O3 /Qstrip_reflect -E main -Fo "$copy\particle_depth.cso" | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "fault $index, row $row`: $file did not compile" }
    Copy-Item -LiteralPath "$archBuild\twattila.include\embed\particle_depth.h" -Destination $copy
    Build-Test ($allGames | Where-Object { $_.Name -eq 'attila' }) "particle_history_fault_$index.exe" @("/FI$copy\particle_depth.h")
    continue
  }
  foreach ($shader in @('shaders\vfx00_0xACE33D5D', '0xACE33D5D'), @('shaders\vfx01_0xF5379F78', '0xF5379F78'), @('particle_small', 'particle_small')) {
    & $Fxc "$copy\src\games\twattila\$($shader[0]).ps_5_0.hlsl" -T ps_5_0 /D __SHADER_TARGET_MAJOR=5 /D __SHADER_TARGET_MINOR=0 /Gec /nologo /O3 /Qstrip_reflect -E main -Fo "$copy\$($shader[1]).cso" | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "fault $index, row $row`: $($shader[0]) did not compile" }
  }
}
}
if ($Step -eq 'build') { return }
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  if ($Time) {
    # GPU timing runs alone.
    $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_particle_history -Time (GPU)' -Kind exclusive -Lock $Lock
  } else {
    # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
    $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_particle_history (GPU)' -Kind shared -SettleS 0 -Lock $Lock
  }
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  foreach ($game in $chosen) {
    $exe = "particle_history_$($game.Name).exe"
    $arguments = $game.Arguments
    if ($Time) { $arguments += '--time' }
    if ($SheetsOnly) { $arguments += '--sheets' }
    if ($CardsOnly) { $arguments += '--cards' }
    & (Join-Path $testBuild $exe) @arguments
    if ($LASTEXITCODE -ne 0) { throw "Particle history test failed ($($game.Name))" }
  }
  for ($index = 0; $index -lt $planted.Count; ++$index) {
    $row, $file, $texts = $planted[$index]
    if ($row -notmatch $faultRows) { continue }
    $exe = Join-Path $testBuild $(if ($file -like '*.hpp' -or $file -eq $depthShader) { "particle_history_fault_$index.exe" } else { 'particle_history_attila.exe' })
    $arguments = @($(if ($row -like '15*') { '--sheets' } else { '--cards' }))
    if ($file -like '--*') { $arguments += $file }
    if ($file -like '*.h' -or ($file -like '*.hls*' -and $file -ne $depthShader)) { $arguments += '--lit', (Join-Path $testBuild "mut\$index") }
    $lines = & $exe @arguments
    $red = @($lines -match '^1[5-8]\S*( H\d+)? WRONG') -replace '^(1[5-8]\S*(?: H\d+)?) .*', '$1' | Select-Object -Unique
    $caught = $LASTEXITCODE -eq 1 -and $red -contains $row
    "$(if ($caught) { 'CAUGHT' } else { 'NOT CAUGHT' }) fault $index in $file, row $row`: $($texts | Select-Object -First 1) (red: $($red -join ', '))"
    if (-not $caught) { throw "row $row does not see fault $index" }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
