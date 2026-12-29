# Smooth Half-Size Particles and Attila's Particles at Half Resolution on the GPU (tests.cpp), once a game: Warhammer
# III against its addon's shaders (build\twwarhammer3.include\embed) and the game's composite from the shader dump
# (bin\cmd_Decompiler-1.3.16\dump_shader_twwarhammer3_pack\cso, not in the repository: without it the Warhammer III
# test fails), Attila against its addon's (build32\twattila.include\embed; amd64: build\).
# Build both addons first. Run as x86 and amd64; -Time also times the passes at 4K on the device the run uses.
# The exe run holds a shared ticket of tools/tw's GPU lock, -Time the exclusive lock (-Lock: another lock file; '' =
# the default gpu_job.lock ticket, not no lock). -NoLock: the caller already holds the
# GPU lock (gpu_lock.py has no re-entry: it would wait on itself).
# -Games: one of the two alone. -Step build (the build queue's part) and -Step run: one half.
# -SheetsOnly: Attila's part 15 alone. -Faults: part 15 with each of its planted faults, built from a copy of the headers with one text
# changed: its row must be red.
param([ValidateSet('x86', 'amd64')][string]$Architecture = 'x86', [switch]$Time, [string]$Lock = '', [switch]$NoLock,
      [ValidateSet('all', 'wh3', 'attila')][string]$Games = 'all', [ValidateSet('all', 'build', 'run')][string]$Step = 'all',
      [switch]$SheetsOnly, [switch]$Faults)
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
if ($SheetsOnly) { $Games = 'attila' }
$chosen = @($allGames | Where-Object { $Games -in 'all', $_.Name })
# The row of part 15 that must be red; the text (once in effect_sheets.hpp) and what stands there instead (more pairs may follow).
$bind = 'native->PSSetConstantBuffers(SLOT, 1, &sheets);'
$planted = @(
  @('H4', ' && answer == state.answers', ''),
  @('H2', '!written.exchange(false, std::memory_order_relaxed) && asked', 'asked'),
  @('H3', 'std::ranges::find(resources, dest) == resources.end()', 'dest == read_array.load(std::memory_order_relaxed)'),
  @('H2', $bind, ''),
  @('H6', 'const PredicateOff predicate_off(native);', ''),
  @('H7', 'command.template GetCallbackData<T>().diffuse', '4'),
  @('H8', 'const bool asked = SUCCEEDED(pictures->GetPrivateData(', 'ComPtr<ID3D11Resource> tagged; pictures->GetResource(tagged.GetAddressOf()); const bool asked = SUCCEEDED(tagged->GetPrivateData(', 'pictures->SetPrivateData(', 'tagged->SetPrivateData('),
  @('H9', 'SLOT = 7;', 'SLOT = 11;'),
  @('H10', 'if (cmd_list->get_device()->get_api() != reshade::api::device_api::d3d11) return;', ''),
  @('H11', $bind, ($bind + ' if (sheets != nullptr) return {};')),
  @('H12', 'return {.finalize_callback = [](Context& drawn', 'return {.post_callback = [](Context& drawn'),
  @('H2', $bind, ($bind + ' ID3D11Buffer* const off = nullptr; native->PSSetConstantBuffers(SLOT, 1, &off);'))
)
if ($Step -ne 'run') {
function Build-Test($Game, [string]$Exe, [string[]]$Before = @()) {
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' "--target=$triple" /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations $Game.Define @Before /I $repairRoot /I $Game.Include /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" "$testRoot\tests.cpp" /Fe:$Exe /link /OPT:REF /OPT:ICF user32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib
  if ($LASTEXITCODE -ne 0) { throw "Particle history test compile failed ($Exe)" }
}
foreach ($game in $chosen) { Build-Test $game "particle_history_$($game.Name).exe" }
for ($index = 0; $Faults -and $index -lt $planted.Count; ++$index) {
  $row, $texts = $planted[$index]
  $copy = Join-Path $testBuild "mut\$([char](97 + $index))"
  if (Test-Path -LiteralPath $copy) { Remove-Item -LiteralPath $copy -Recurse -Force }
  foreach ($folder in 'src\games\twattila', 'src\games\twattila\dlaa_helper') {
    New-Item -ItemType Directory -Force -Path "$copy\$folder" | Out-Null
    Get-ChildItem -LiteralPath "$repairRoot\$folder" -File | Where-Object { $_.Extension -in '.hpp', '.h', '.hlsli' } | Copy-Item -Destination "$copy\$folder"
  }
  foreach ($folder in 'utils', 'mods') { Copy-Item -LiteralPath "$repairRoot\src\$folder" -Destination "$copy\src" -Recurse }
  $path = "$copy\src\games\twattila\effect_sheets.hpp"
  $text = [IO.File]::ReadAllText($path)
  for ($pair = 0; $pair -lt $texts.Count; $pair += 2) {
    if (([regex]::Matches($text, [regex]::Escape($texts[$pair]))).Count -ne 1) { throw "part 15's fault $index`: its text is not once in effect_sheets.hpp" }
    $text = $text.Replace($texts[$pair], $texts[$pair + 1])
  }
  [IO.File]::WriteAllText($path, $text, (New-Object System.Text.UTF8Encoding $false))
  Build-Test ($allGames | Where-Object { $_.Name -eq 'attila' }) "particle_history_fault_$index.exe" @('/I', $copy)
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
    & (Join-Path $testBuild $exe) @arguments
    if ($LASTEXITCODE -ne 0) { throw "Particle history test failed ($($game.Name))" }
  }
  for ($index = 0; $Faults -and $index -lt $planted.Count; ++$index) {
    $row, $texts = $planted[$index]
    $lines = & (Join-Path $testBuild "particle_history_fault_$index.exe") '--sheets'
    $caught = $LASTEXITCODE -eq 1 -and @($lines -match "^15\. $row WRONG").Count -eq 1
    "$(if ($caught) { 'CAUGHT' } else { 'NOT CAUGHT' }) part 15, fault $index, $row`: $($texts[0]) (red: $(@($lines -match '^15\. H\d+ WRONG') -replace '^15\. (H\d+) .*', '$1'))"
    if (-not $caught) { throw "part 15's $row does not see fault $index" }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
