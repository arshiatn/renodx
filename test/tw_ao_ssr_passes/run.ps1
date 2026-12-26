# twattila's AO pass, AO filter and reflections (tests.cpp): the game's bindings kept and put back, failures logged, the
# settings' padding, the noise's frame under Ray Reconstruction. On the GPU, amd64. Needs build\twattila.include (a
# renodx-twattila.addon64 build: the embedded shaders; -Include: another build's folder).
# The run holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock
# ticket). -NoLock: the caller already holds the GPU lock
# (gpu_lock.py has no re-entry: it would wait on itself).
# -Step build / run: one half (the build queue's part, the GPU lock's part). -Mutants: the planted faults instead, each a build of its own with
# one place changed (clang's file overlay; no file of this tree is written); each must fail a line of its part.
param([string]$Lock = '', [switch]$NoLock, [string]$Include = '', [ValidateSet('both', 'build', 'run')][string]$Step = 'both', [switch]$Mutants)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_ao_ssr_passes'
$external = Join-Path $repairRoot 'external'
if (-not $Include) { $Include = Join-Path $repairRoot 'build\twattila.include' }
# Name, the part (and line) that must fail, file, the text (once in it), its replacement: the textures of the target's size, kept under Ray
# Reconstruction, made again at each view's draw; the levels, then Exact Depth Samples, held on the whole depth, not on the view (a shader file: ao_bitmask built from it).
$faults = @(
  @('T1', 8, 'ao_pass.hpp', 'const auto render_size = frame_history::RenderSize(target_desc.Width, target_desc.Height);',
    'const std::array<UINT, 2> render_size = {target_desc.Width, target_desc.Height};'),
  @('T2', 8, 'ao_pass.hpp', 'if (had_targets && !runtime.own_targets) {', 'if (false) {'),
  @('T3', 8, 'ao_pass.hpp', 'std::max({objects.width, objects.main_size[0], ', 'std::max({objects.main_size[0], '),
  @('T4', 8, 'bitmask_ssao.hlsli', 'DepthLevelsBound(uint2(round(depth_size / AoViewScale())))', 'DepthLevelsBound(depth_size)', 'ao_bitmask'),
  @('T5', 8, 'bitmask_ssao.hlsli', 'const int2 last = int2(levels.picture) - 1;', 'const int2 last = int2(depth_size) - 1;', 'ao_bitmask'),
  # The Light Bounce's own motion: the jitter's change the wrong way round; two of its views exchanged.
  @('T6', '1 OWN', 'anti_aliasing.hpp', 'now.cameras->previous_jitter[0] - now.cameras->jitter[0]', 'now.cameras->jitter[0] - now.cameras->previous_jitter[0]'),
  @('T7', '1 OWN', 'anti_aliasing.hpp', '{motion.redrawn, motion.drawn_motion, motion.drawn_depth}', '{motion.redrawn, motion.drawn_depth, motion.drawn_motion}'))
$programs = @(if ($Mutants) { $faults } else { , @('', 0, '', '', '') })
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_ao_ssr_passes'
$testBuild = Join-Path $testBuild (Split-Path -Leaf $repairRoot)
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
foreach ($program in $programs) {
  if ($Step -eq 'run') { break }
  $name, $part, $file, $from, $to, $shader = $program
  $overlay = @()
  if ($name) {
    $source = Join-Path $repairRoot "src\games\twattila\$file"
    $text = [IO.File]::ReadAllText($source) -replace "`r`n", "`n"
    if (([regex]::Matches($text, [regex]::Escape($from))).Count -ne 1) { throw "$name`: its text is not in $file once" }
    $changed = Join-Path $testBuild "$name.hpp"
    if ($shader) {
      & robocopy (Join-Path $repairRoot 'src\games\twattila') "$testBuild\$name\src\games\twattila" *.hlsl *.hlsli *.h /S /NFL /NDL /NJH /NJS /NP | Out-Null
      & robocopy (Join-Path $repairRoot 'src\shaders') "$testBuild\$name\src\shaders" /S /NFL /NDL /NJH /NJS /NP | Out-Null
      [IO.File]::WriteAllText("$testBuild\$name\src\games\twattila\$file", $text.Replace($from, $to))
      & (Join-Path $repairRoot 'bin\fxc.exe') "$testBuild\$name\src\games\twattila\$shader.ps_5_0.hlsl" -T ps_5_0 /D __SHADER_TARGET_MAJOR=5 /D __SHADER_TARGET_MINOR=0 /DNDEBUG /Gec /nologo /O3 /Qstrip_reflect -E main -Fo "$testBuild\$name.cso" | Out-Null
      if ($LASTEXITCODE -ne 0) { throw "$name`: fxc failed" }
      $source = Join-Path $Include "embed\$shader.h"
      $code = [IO.File]::ReadAllBytes("$testBuild\$name.cso") -join ', '
      [IO.File]::WriteAllText($changed, "#pragma once`n#include <cstdint>`n#include <span>`ninline constexpr std::uint8_t __${shader}_base[] = {`n$code};`ninline constexpr std::span<const std::uint8_t> __$shader{__${shader}_base};`n")
    } else {
      [IO.File]::WriteAllText($changed, $text.Replace($from, $to))
    }
    [IO.File]::WriteAllText("$testBuild\$name.yaml", (ConvertTo-Json @{ version = 0; 'case-sensitive' = 'false'; 'use-external-names' = $false
      roots = @(@{ name = $source; type = 'file'; 'external-contents' = $changed }) } -Depth 5))
    $overlay = @('-Xclang', '-ivfsoverlay', '-Xclang', "$testBuild\$name.yaml")
  }
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' @overlay --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $repairRoot /I $Include /I "$external\reshade" /I "$external\frozen\include" /I "$external\Detours\include" /I "$external\gtl\include" "$testRoot\tests.cpp" "/Fo:ao_ssr_passes$name.obj" "/Fe:ao_ssr_passes$name.exe" /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw "AO and reflection passes test compile failed $name" }
}
if ($Step -eq 'build') { exit 0 }
$lockModule = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1'
$record = $null
if ($NoLock) {
  'The GPU run under the caller''s lock (-NoLock).'
} elseif (Test-Path -LiteralPath $lockModule) {
  Import-Module $lockModule -Force
  # -SettleS 0: the settle only re-checks against takers that skip the queue; a shared correctness run need not wait.
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_ao_ssr_passes (GPU)' -Kind 'shared' -SettleS 0 -NeedVramGb 3 -NeedRamGb 3 -Lock $Lock
} else {
  "No $lockModule`: the GPU run without the lock."
}
try {
  foreach ($program in $programs) {
    $lines = @(& (Join-Path $testBuild "ao_ssr_passes$($program[0]).exe"))
    $code = $LASTEXITCODE
    if (-not $program[0]) {
      $lines
      if ($code -ne 0) { throw 'AO and reflection passes test failed' }
      continue
    }
    $caught = @($lines | Where-Object { $_ -match "^FAIL $($program[1]) " })
    if ($code -eq 0 -or -not $caught.Count) { throw "planted fault $($program[0]) not caught (exit $code)" }
    "CAUGHT $($program[0]): $($caught[0])"
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record -Lock $Lock }
}
exit 0  # a planted fault ended its program with an error, as it must
