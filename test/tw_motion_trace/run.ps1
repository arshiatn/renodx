# The trace motion bit, RT_SCENE_TRACE_MOTION (tests.cpp: the bars), through the add-on's own anti_aliasing.hpp and
# dlaa_bridge.hpp, 3840 x 2160. Needs a twattila build's include folder (-Include, by default build\twattila.include). The
# exe in tools\tw\testbin\tw_motion_trace\<worktree> (the maintainer's excluded folder).
# The GPU run holds a shared ticket of tools/tw's GPU lock; -NoLock:
# the caller holds the lock already. Below 1.5 GB of free RAM it stops (peak: 0.9 GB, WARP, 12-21).
# -Step build: the exes alone (through the build queue), run: what is built.
# The second program is built with changed copies of anti_aliasing.hpp and object_motion.hpp (clang's file overlay; no file of
# this tree is written) whose places play a fault while tests.cpp (T8) asks for it.
param([string]$Include = '', [switch]$NoLock, [ValidateSet('all', 'build', 'run')][string]$Step = 'all')
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
$testBuild = Join-Path $tools 'testbin\tw_motion_trace'
$testBuild = Join-Path $testBuild (Split-Path -Leaf $repairRoot)
if ($Include -eq '') { $Include = Join-Path $repairRoot 'build\twattila.include' }
if (-not (Test-Path -LiteralPath (Join-Path $Include 'embed\shaders.h'))) { throw "no shaders.h in $Include (build the twattila add-on first)" }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  Set-Location -LiteralPath $testBuild
  $external = Join-Path $repairRoot 'external'
  # File, its place (once in the file), what stands there in the copy.
  $places = @(
    @('anti_aliasing.hpp', '|| std::memcmp(&trace->inputs, &inputs, sizeof(inputs)) != 0;', '|| (!Planted(1) && std::memcmp(&trace->inputs, &inputs, sizeof(inputs)) != 0);'),
    @('anti_aliasing.hpp', '|| object_motion::internal::undrawn_depth.load(std::memory_order_relaxed) != depth', '|| (!Planted(2) && object_motion::internal::undrawn_depth.load(std::memory_order_relaxed) != depth)'),
    @('object_motion.hpp', 'D3D11_DEPTH_WRITE_MASK_ZERO) && !moving()', 'D3D11_DEPTH_WRITE_MASK_ZERO) && !Planted(3) && !moving()'))
  $roots = @()
  foreach ($name in 'anti_aliasing.hpp', 'object_motion.hpp') {
    $header = Join-Path $repairRoot "src\games\twattila\$name"
    $text = [IO.File]::ReadAllText($header)
    foreach ($place in $places) {
      if ($place[0] -ne $name) { continue }
      if (($text.Length - $text.Replace($place[1], '').Length) -ne $place[1].Length) { throw "a fault's place in $name changed: $($place[1])" }
      $text = $text.Replace($place[1], $place[2])
    }
    $changed = Join-Path $testBuild "planted_$name"
    [IO.File]::WriteAllText($changed, $text)
    $roots += @{ name = $header; type = 'file'; 'external-contents' = $changed }
  }
  $map = Join-Path $testBuild 'planted.yaml'
  [IO.File]::WriteAllText($map, (ConvertTo-Json -Depth 5 @{ version = 0; 'case-sensitive' = 'false'; 'use-external-names' = $false; roots = $roots }))
  foreach ($program in 'motion_trace', 'motion_trace_faults') {
    $extra = @(if ($program -eq 'motion_trace_faults') { '/DPLANTED'; '-Xclang'; '-ivfsoverlay'; '-Xclang'; $map })
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 `
      -Wno-deprecated-declarations @extra /I $repairRoot /I $Include /I "$external\reshade" /I "$external\frozen\include" `
      /I "$external\Detours\include" /I "$external\gtl\include" "$PSScriptRoot\tests.cpp" "/Fo$program.obj" "/Fe:$program.exe" `
      /link /OPT:REF /OPT:ICF "$external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
    if ($LASTEXITCODE -ne 0) { throw "motion trace test compile failed ($program)" }
  }
}
if ($Step -eq 'build') { return }
$free = [int](Get-Counter '\Memory\Available MBytes').CounterSamples[0].CookedValue
if ($free -lt 1536) { throw "only $free MB free RAM (1536 needed)" }
$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $tools 'lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_motion_trace (GPU)' -Kind shared -SettleS 0
}
try {
  $exit = 0
  foreach ($program in 'motion_trace', 'motion_trace_faults') {
    "== $program"
    & (Join-Path $testBuild "$program.exe")
    if ($LASTEXITCODE -ne 0) { $exit = $LASTEXITCODE }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
if ($exit -ne 0) { throw "motion trace test failed (exit $exit)" }
'MOTION TRACE: every row PASS'
