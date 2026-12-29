# The planted faults of tests.cpp's second ride (the ground out of view): each a changed copy of the add-on's source, built and run. A fault
# that is not found, stays green or fails at another check than its own ($own; the others': G6) fails.
# -Only: these alone (P17). -Step build | run as run.ps1's (build: the build queue's part; run: a shared ticket of tools/tw's GPU lock for all of them).
param([Parameter(Mandatory = $true)][string]$OutDir, [Parameter(Mandatory = $true)][string]$Include,
      [string]$Code = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso', [ValidateSet('build', 'run')][string]$Step,
      [string[]]$Only = @())
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$source = Join-Path $repairRoot 'src\games\twattila'
# Name, the word for the test's own lists, file, from, to.
$faults = @(
  @('P6', 'shipped', 'ground_pieces.hpp', 'STILL_FROM = 32.f', 'STILL_FROM = 22.f'),
  @('P7', 'box_before', '', '', ''),
  @('P8', 'empty_told', 'rt_core.hpp', 'return tile.index_count == arguments.index_count && tile.first_index == arguments.first_index;', 'return true;'),
  @('P9', 'shipped', 'rt_core.hpp', "++runtime.ground.named;`n      if (known->second.Drawn(runtime.frame)) {", "++runtime.ground.named;`n      {"),
  @('P10', 'shipped', 'rt_core.hpp', 'known = runtime.captured_keys.contains(key);', 'known = runtime.captured_keys.contains(key); if (known) runtime.known[key].frame = runtime.frame;'),
  @('P11', 'shipped', 'ground_pieces.hpp', 'Place& place = places[tile]; place', 'Place& place = places[tile % 5000]; place'),
  @('P12', 'shipped', 'ground_pieces.hpp', 'parts.insert(part)', 'parts.insert(tile)'),
  @('P13', 'square', '', '', ''),
  @('P14', 'shipped', 'rt_core.hpp', '|| !ReadDrawView(native, shader.hash, false, &camera, &depth_desc)) return true;', '|| (ReadDrawView(native, shader.hash, false, &camera, &depth_desc), false)) return true;'),
  @('P15', 'shipped', 'rt_core.hpp', "    if (known) {`n      const std::unique_lock lock(runtime.mutex);`n      runtime.ground.places", "    if (known || key != 0) {`n      const std::unique_lock lock(runtime.mutex);`n      runtime.ground.places"),
  @('P16', 'off', 'rt_core.hpp', '!ground_pieces::next_tiles.empty() && CaptureGround(command, listed)', '(ground_pieces::next_tiles.empty() || CaptureGround(command, listed))'),
  @('P17', 'off', 'rt_core.hpp', 'if (shader.drawn_in_passes && dynamic && !ground) {', 'if (shader.drawn_in_passes && dynamic && ground) {'),
  @('P18', 'shipped', 'rt_core.hpp', 'key = *ground;', 'key = *ground; mix(0u);'),
  @('P19', 'shipped', 'rt_core.hpp', 'runtime.captures.size() >= GROUND_CAPTURES', 'false')
)
$own = @{ P19 = 'taken_full == 0' }
if ($Only.Count -ne 0) { $faults = @($faults | Where-Object { $_[0] -in $Only }) }
if ($Step -eq 'build') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation | Out-Null
  # One copy of the sources for all of them.
  $tree = Join-Path $OutDir 'faults'
  foreach ($folder in 'src\games\twattila', 'src\games\twattila\attila64_plugin', 'src\games\twattila\dlaa_helper', 'test\tw_ground_capture', 'test\tw_particle_history') {
    New-Item -ItemType Directory -Force (Join-Path $tree $folder) | Out-Null
    Get-ChildItem -LiteralPath (Join-Path $repairRoot $folder) -File | Where-Object { $_.Extension -in '.hpp', '.h', '.cpp', '.hlsli' } | Copy-Item -Destination (Join-Path $tree $folder) -Force
  }
  Copy-Item (Join-Path $repairRoot 'test\*.hpp') (Join-Path $tree 'test') -Force
  foreach ($folder in 'utils', 'mods', 'templates') { Copy-Item (Join-Path $repairRoot "src\$folder") (Join-Path $tree 'src') -Recurse -Force }
  foreach ($fault in $faults | Where-Object { $_[2] -ne '' }) {
    foreach ($name in 'rt_core.hpp', 'ground_pieces.hpp') { Copy-Item (Join-Path $source $name) (Join-Path $tree 'src\games\twattila') -Force }
    $file = Join-Path $tree "src\games\twattila\$($fault[2])"
    $text = [IO.File]::ReadAllText($file).Replace("`r`n", "`n")
    if ($text.Split([string[]]@($fault[3]), 'None').Count -ne 2) { throw "$($fault[0]): its place is not there once" }
    $text = $text.Replace($fault[3], $fault[4])
    if ($fault[0] -eq 'P11') {
      # Where the pieces are put, too: one place by the rows alone.
      $core = Join-Path $tree 'src\games\twattila\rt_core.hpp'
      [IO.File]::WriteAllText($core, [IO.File]::ReadAllText($core).Replace('runtime.ground.places[tile.tile]', 'runtime.ground.places[tile.tile % 5000]'))
    }
    [IO.File]::WriteAllText($file, $text)
    Set-Location -LiteralPath $tree
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations /I $tree /I $repairRoot /I $Include /I "$repairRoot\external\reshade" /I "$repairRoot\external\frozen\include" /I "$repairRoot\external\Detours\include" /I "$repairRoot\external\gtl\include" "$tree\test\tw_ground_capture\tests.cpp" "/Fe:$($fault[0]).exe" /link /OPT:REF /OPT:ICF "$repairRoot\external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
    if ($LASTEXITCODE -ne 0) { throw "$($fault[0]) did not compile" }
  }
  exit 0
}
Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
$record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_ground_capture faults (GPU)' -Kind shared -SettleS 0 -NeedVramGb 3 -NeedRamGb 1.5
$bad = 0
try {
  foreach ($fault in $faults) {
    $exe = Join-Path $OutDir $(if ($fault[2] -eq '') { 'ground_capture.exe' } else { "faults\$($fault[0]).exe" })
    $lines = & $exe $Code $source $fault[1]
    $line = $(if ($own[$fault[0]]) { $own[$fault[0]] } else { 'missing == 0 && twice_or_strange == 0' })
    $caught = $LASTEXITCODE -eq 1 -and @($lines | Where-Object { $_ -like 'FAIL*' -and $_.Contains($line) }).Count -ne 0
    if (-not $caught) { $bad++ }
    "$($fault[0]) $(if ($caught) { 'CAUGHT' } else { "NOT CAUGHT, exit $LASTEXITCODE" }): $(($lines -match 'meshes of tiles') -join ' ')"
    $lines -match '^FAIL' | ForEach-Object { "   $_" }
  }
} finally {
  Exit-GpuLock -Record $record
}
"FAULTS END, $bad not caught"
exit $bad
