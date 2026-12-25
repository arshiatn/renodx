# Object motion of Divinity: Original Sin 2 and Divinity: Original Sin on the GPU at 4K (tests.cpp), one exe a game. No add-on build
# needed: the shaders the module runs are compiled here with the build's flags, every other embedded name is empty. The games'
# vertex shaders stay out of the repo: -Shaders names the folder of the maintainer's packs.
# -Step build: the exes alone (the build queue); -Step run: the exes made before, one shared ticket of tools/tw's GPU lock around
# each program (-NoLock: the caller holds it); -Step cost: the render thread's time on a device without a driver, no card, no ticket. -Fault <name>: the module with that planted fault (it must fail; the table below says
# in which game). -Crowd: a city frame's draws too, their times as a report.
param([ValidateSet('all', 'build', 'run', 'cost')][string]$Step = 'all', [ValidateSet('both', 'd1', 'd2')][string]$Game = 'both',
      [ValidateSet('', 'exchanged', 'no_jitter', 'clock_now', 'copies_not_kept', 'view_unjittered', 'no_pose', 'default_raster', 'numbers_forgotten', 'bridge_depth', 'leftover_textures', 'leftover_streams', 'later_behind', 'box_forgotten', 'every_draw')][string]$Fault = '',
      [string]$OutDir = '', [string]$Shaders = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16', [switch]$Crowd, [switch]$NoLock)
$ErrorActionPreference = 'Stop'
$repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$tools = Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw'
if ($OutDir -eq '') { $OutDir = Join-Path $tools "testbin\tw_divinity_motion\$(Split-Path -Leaf $repoRoot)" }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$games = @(
  @{ Name = 'd2'; Folder = 'divinity2originalsindefinitive'; Pack = 'dump_shader_divinity2_pack\cso'; Define = @(); Embedded = @('object_motion', 'aa_dlaa_prepare', 'aa_dlaa_finish') }
  @{ Name = 'd1'; Folder = 'divinityoriginalsinenhanced'; Pack = 'dump_shader_divinity1_pack\cso'; Define = @('/DDIVINITY1'); Embedded = @('object_motion', 'd1_upscale_inputs', 'd1_upscale_output', 'light_bounce_vs') }
)
$motion = 'src\games\divinityoriginalsinenhanced\object_motion.hpp'
$matching = 'src\games\twattila\draw_match.hpp'
# file, then pairs of what stands there (once) and what is planted. (every_draw is no fault: nothing known at the draw, for -Step cost.)
$faults = @{
  exchanged         = @($motion, 'redraw.constants.push_back({slot.now, window(record.constants[buffer].contents, record.constants[buffer].first)});', 'redraw.constants.push_back({slot.before, window(record.constants[buffer].contents, record.constants[buffer].first)});',
                        'redraw.constants.push_back({slot.before, window(past.constants[buffer].contents, past.constants[buffer].first)});', 'redraw.constants.push_back({slot.now, window(past.constants[buffer].contents, past.constants[buffer].first)});')
  no_jitter         = @($motion, '    context->UpdateSubresource(objects.pixel_constants.Get()', "    pixel_constants[44] = pixel_constants[45] = pixel_constants[46] = pixel_constants[47] = 0.f;`n    context->UpdateSubresource(objects.pixel_constants.Get()")
  clock_now         = @($motion, 'redraw.constants.push_back({slot.before, window(last_time, 0)});', 'redraw.constants.push_back({slot.before, window(record.time, 0)});')
  copies_not_kept   = @($motion, 'room = room && keep_bytes(&record.streams[stream], &record.offsets[stream], record.first_instance * stride, record.instances * stride);', '')
  view_unjittered   = @('src\games\divinity2originalsindefinitive\dlaa.hpp', '  const bool main_view = JitterCamera(view);', "  std::array<float, PER_VIEW_BYTES / 4> unjittered;`n  std::memcpy(unjittered.data(), view, PER_VIEW_BYTES);`n  const bool main_view = JitterCamera(view);",
                        'main_view ? view : nullptr', 'main_view ? unjittered.data() : nullptr')
  no_pose           = @($matching, '        if (draw.skinned) {', '        if (false) {')
  default_raster    = @($motion, '        record.rasterizer->GetDesc(&desc);', '        desc = CD3D11_RASTERIZER_DESC(D3D11_DEFAULT);')
  numbers_forgotten = @($motion, '      if (!program.bones || program.bones->slot != buffer.slot) {', "      if (program.matrix && program.matrix->slot != buffer.slot && !program.bones) continue;`n      if (!program.bones || program.bones->slot != buffer.slot) {")
  leftover_textures = @($motion, 'native->PSGetShaderResources(0, static_cast<UINT>(std::bit_width(material_slots)), textures.data());', 'native->PSGetShaderResources(0, MATERIAL_TEXTURES, textures.data());',
                        '      if (((material_slots >> slot) & 1u) == 0) {', '      if (false) {')
  leftover_streams  = @($motion, '    if (((record.layout->streams >> stream) & 1u) != 0) continue;', '    if (stream < STREAMS) continue;')
  later_behind      = @('src\games\divinityoriginalsinenhanced\upscaling.hpp', '.later_in_depth = false', '.later_in_depth = true')
  box_forgotten     = @($motion, ' && (state.last.draws[stands_as].boxed || state.last.draws[stands_as].copies)) {', ') {')
  every_draw        = @($motion, '  if (record.opaque && !record.program->bones && !record.program->clock) {', '  if (false) {')
  bridge_depth      = @($motion, '  const bool own_depth = depth != nullptr;', "  const bool own_depth = depth != nullptr;`n  depth = bridge.depth.srv;")
}
$suffix = if ($Fault) { "_$Fault" } else { '' }

if ($Step -in @('all', 'build')) {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  $fxc = (Get-Command fxc.exe).Source
  $overlay = @()
  if ($Fault) {
    # The file with the fault in the true one's place, for the compiler alone.
    $file = Join-Path $repoRoot $faults[$Fault][0]
    $text = [IO.File]::ReadAllText($file).Replace("`r`n", "`n")
    for ($index = 1; $index -lt $faults[$Fault].Count; $index += 2) {
      if (($text.Split([string[]]@($faults[$Fault][$index]), 'None')).Count -ne 2) { throw "the fault '$Fault' has no single place" }
      $text = $text.Replace($faults[$Fault][$index], $faults[$Fault][$index + 1])
    }
    $planted = Join-Path $OutDir "planted_$Fault.hpp"
    [IO.File]::WriteAllText($planted, $text)
    $map = @{ version = 0; 'case-sensitive' = 'false'; 'use-external-names' = $false; roots = @(@{ name = $file.Replace('\', '/'); type = 'file'; 'external-contents' = $planted.Replace('\', '/') }) }
    $list = Join-Path $OutDir "planted_$Fault.yaml"
    [IO.File]::WriteAllText($list, ($map | ConvertTo-Json -Depth 5))
    $overlay = @('-Xclang', '-ivfsoverlay', '-Xclang', $list)
  }
  foreach ($one in $games) {
    if ($Game -ne 'both' -and $Game -ne $one.Name) { continue }
    $source = Join-Path $repoRoot "src\games\$($one.Folder)"
    $include = Join-Path $OutDir "$($one.Name).include\embed"
    New-Item -ItemType Directory -Force -Path $include | Out-Null
    $lines = @('#pragma once', '#include <cstdint>', '#include <span>')
    foreach ($shader in Get-ChildItem -LiteralPath $source -Filter '*.hlsl') {
      $name, $target, $null = $shader.Name.Split('.')
      if ($one.Embedded -contains $name) {
        # fxc's warnings go to stderr: not errors here (the exit code is).
        $ErrorActionPreference = 'Continue'
        & $fxc $shader.FullName /T $target /D __SHADER_TARGET_MAJOR=5 /D __SHADER_TARGET_MINOR=0 /DNDEBUG /Gec /nologo /O3 /Qstrip_reflect /E main /Vn "bytes_$name" /Fh (Join-Path $include "$name.bytes.h") 2>$null | Out-Null
        $ErrorActionPreference = 'Stop'
        if ($LASTEXITCODE -ne 0) { throw "fxc failed: $name" }
        $lines += "#include `"./$name.bytes.h`"", "inline constexpr std::span<const uint8_t> __$name(bytes_$name);"
      } else {
        $lines += "inline constexpr std::span<const uint8_t> __$name;"
      }
    }
    [IO.File]::WriteAllLines((Join-Path $include 'shaders.h'), $lines)
    $exe = Join-Path $OutDir "divinity_motion_$($one.Name)$suffix.exe"
    Push-Location -LiteralPath $OutDir
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations @($one.Define) @overlay /I $repoRoot /I (Split-Path -Parent $include) /I "$repoRoot\external\reshade" /I "$repoRoot\external\frozen\include" /I "$repoRoot\external\Detours\include" /I "$repoRoot\external\gtl\include" "$PSScriptRoot\tests.cpp" "/Fo:$($exe.Replace('.exe', '.obj'))" "/Fe:$exe" /link /OPT:REF /OPT:ICF advapi32.lib user32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib "$repoRoot\external\Detours\lib.X64\detours.lib"
    $code = $LASTEXITCODE
    Pop-Location
    if ($code -ne 0) { throw "Divinity motion test compile failed: $($one.Name)" }
  }
  # The first game asks whether a helper lies beside it; the test answers for it, so an empty file will do.
  New-Item -ItemType File -Force -Path (Join-Path $OutDir 'renodx-tw-dlaa64.exe') | Out-Null
}

if ($Step -eq 'cost') {
  foreach ($one in $games) {
    if ($Game -ne 'both' -and $Game -ne $one.Name) { continue }
    Write-Output "COST $($one.Name)$suffix"
    & (Join-Path $OutDir "divinity_motion_$($one.Name)$suffix.exe") (Join-Path $Shaders $one.Pack) 'cost'
    if ($LASTEXITCODE -ne 0) { throw "Divinity motion cost failed: $($one.Name)" }
  }
}

if ($Step -in @('all', 'run')) {
  $lockModule = Join-Path $tools 'lab\GpuLock.psm1'
  $red = @()
  foreach ($one in $games) {
    if ($Game -ne 'both' -and $Game -ne $one.Name) { continue }
    $record = $null
    if (-not $NoLock -and (Test-Path -LiteralPath $lockModule)) {
      Import-Module $lockModule -Force
      $record = Enter-GpuLock -Script $PSCommandPath -Note "tw_divinity_motion $($one.Name)$suffix" -Kind 'shared' -SettleS 0 -NeedVramGb 2 -NeedRamGb 2
    }
    try {
      & (Join-Path $OutDir "divinity_motion_$($one.Name)$suffix.exe") (Join-Path $Shaders $one.Pack) $(if ($Crowd) { 'crowd' })
      if ($LASTEXITCODE -ne 0) { $red += $one.Name }
    } finally {
      if ($record) { Exit-GpuLock -Record $record }
    }
  }
  if ($red) { throw "Divinity motion test failed: $($red -join ', ')" }
}
