# The soldiers' records on the card (tests.cpp: the bar), 173,725 instances a frame: a few seconds, below 1 GB of video memory. Its exe with this
# tree's soldier_motion.hpp, and one for each of $Controls with that line changed, which must fail.
# The run holds a shared ticket of tools/tw's GPU lock; -NoLock: the caller holds one. -Step build: the exes alone (through the build queue), run: what is built.
param([ValidateSet('all', 'build', 'run')][string]$Step = 'all', [string]$OutDir = '', [switch]$NoLock)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_fault_run.ps1')
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($OutDir -eq '') { $OutDir = Join-Path (Join-Path $tools 'testbin\tw_soldier_motion') (Split-Path -Leaf $repoRoot) }
$Controls = @(
  @{ Name = 'not_copied'; Part = 'records'; From = 'native->CopySubresourceRegion(buffer.Get(), 0, 0, 0, 0, side.buffer.Get(), 0, &box);'; To = '' },
  @{ Name = 'cap'; Part = 'records'; From = 'if (end > MOST_RECORDS) return E_OUTOFMEMORY;'; To = 'if (end > FIRST_CAPACITY) return E_OUTOFMEMORY;' },
  @{ Name = 'no_blocks'; Part = 'records'; From = '(uint64_t{side.count} + BLOCK - 1) / BLOCK * BLOCK;'; To = 'uint64_t{side.count};' },
  @{ Name = 'one_record_stale'; Part = 'records'; From = 'native->UpdateSubresource(one_record->Get(), 0, nullptr, constants.data(), 0, 0);'; To = '' },
  @{ Name = 'written_this_frame'; Part = 'pages'; From = 'page->written = true;'; To = 'page->written = page->drawn == pages->frame;' },
  @{ Name = 'last_frame_taken'; Part = 'pages'; From = 'pages->free_from[page->slot] = frame + 2;'; To = 'pages->free_from[page->slot] = frame + 1;' },
  @{ Name = 'slots_not_kept'; Part = 'pages'; From = 'native->CopySubresourceRegion(copies.Get(), old, 0, 0, 0, pages->copies.Get(), old, nullptr);'; To = '' },
  @{ Name = 'size_refused'; Part = 'pages'; From = 'if (std::ranges::any_of(pages->free_from, [frame](uint64_t from) { return from > frame; })) return'; To = 'if (true) return' },
  @{ Name = 'size_at_once'; Part = 'pages'; From = 'if (std::ranges::any_of(pages->free_from, [frame](uint64_t from) { return from > frame; })) return'; To = 'if (false) return' },
  @{ Name = 'copied_every_draw'; Part = 'hold'; From = 'if (!dynamic) {'; To = 'if (false) {' },
  @{ Name = 'dynamic_itself'; Part = 'hold'; From = 'if (!dynamic && (desc.BindFlags'; To = 'if ((desc.BindFlags' },
  @{ Name = 'dynamic_once'; Part = 'hold'; From = 'if (!dynamic) {'; To = 'if (true) {' },
  @{ Name = 'not_held'; Part = 'hold'; From = 'ComPtr<ID3D11Buffer> vertex_buffer;'; To = 'ID3D11Buffer* vertex_buffer = nullptr;' },
  @{ Name = 'views_stay'; Part = 'hold'; From = 'view.asked = frame;'; To = 'view.asked = UINT64_MAX / 2;' },
  @{ Name = 'not_readable'; Part = 'mesh'; From = 'readable.BindFlags |= D3D11_BIND_SHADER_RESOURCE;'; To = '' },
  @{ Name = 'one_device'; Part = 'mesh'; From = ' && mesh_device.load(std::memory_order_relaxed) != nullptr'; To = ' && device == mesh_device.load(std::memory_order_relaxed)' },
  @{ Name = 'not_waited_for'; Part = 'pairs'; From = 'known->state.load(std::memory_order_acquire) == NumberShaders::State::READY'; To = 'known->parts == parts' },
  @{ Name = 'all_at_once'; Part = 'pairs'; From = 'constexpr size_t SHADERS_A_FRAME = 8;'; To = 'constexpr size_t SHADERS_A_FRAME = 800;' }
)
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $OutDir
  $header = [IO.File]::ReadAllText("$repoRoot\src\games\twattila\soldier_motion.hpp")
  foreach ($build in @(@{ Name = '' }) + $Controls) {
    $includes = @('/I', $repoRoot, '/I', "$repoRoot\external\reshade", '/I', "$repoRoot\external\Detours\include")
    if ($build.Name) {
      if (([regex]::Matches($header, [regex]::Escape($build.From))).Count -ne 1) { throw "soldier_motion.hpp has no single '$($build.From)'" }
      $changed = Join-Path $OutDir "$($build.Name)\src\games\twattila"
      New-Item -ItemType Directory -Force -Path $changed | Out-Null
      # Its own includes from this tree.
      $text = $header.Replace($build.From, $build.To).Replace('"../../utils/', '"src/utils/').Replace('"./dxbc.hpp"', '"src/games/twattila/dxbc.hpp"').Replace('"./vertex_fetch.hpp"', '"src/games/twattila/vertex_fetch.hpp"')
      [IO.File]::WriteAllText((Join-Path $changed 'soldier_motion.hpp'), $text)
      $includes = @('/I', (Join-Path $OutDir $build.Name)) + $includes
    }
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' '--target=x86_64-pc-windows-msvc' /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX /DWIN32=1 @includes "$PSScriptRoot\tests.cpp" "/Fe:soldier_motion$($build.Name).exe" /link d3d11.lib dxgi.lib d3dcompiler.lib
    if ($LASTEXITCODE -ne 0) { throw "soldier motion test compile failed ($($build.Name))" }
  }
}
if ($Step -eq 'build') { return }
$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $tools 'lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_soldier_motion (GPU)' -Kind shared -SettleS 0 -NeedVramGb 1 -NeedRamGb 1
}
$failed = @()
try {
  & (Join-Path $OutDir 'soldier_motion.exe')
  if ($LASTEXITCODE -ne 0) { $failed += 'the test' }
  foreach ($control in $Controls) {
    Invoke-Fault "control $($control.Name)" { & (Join-Path $OutDir "soldier_motion$($control.Name).exe") $control.Part $control.Name }
    if ($LASTEXITCODE -ne 0) { $failed += "control $($control.Name)" }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
if ($failed.Count -ne 0) { throw "soldier motion: $($failed -join ', ')" }
'SOLDIER MOTION: PASS'
