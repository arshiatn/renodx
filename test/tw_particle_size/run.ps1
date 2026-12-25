# twattila/particle_size.hpp on the graphics card (tests.cpp): the smallest particles below 100 % against NVIDIA's particle_screen_size.h (RTX
# Remix's source, -Nvidia: its dxvk-remix folder, not in the repository) and the games' shipped shaders (-Dumps: the packs' folder, only read).
# No game, no build needed. The PLANTED FAULTS: this tree's headers with one text changed each; Parts: the part that must fail with it, no
# other. -Step build: the programs alone (the build queue); -Step run: the programs made before. -OutDir: where they go.
param([ValidateSet('all', 'build', 'run')][string]$Step = 'all', [string]$OutDir = '', [switch]$NoLock,
      [string]$Dumps = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16',
      [string]$Nvidia = (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\nvsdk\newest_1221\dxvk-remix'))
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
if ($OutDir -eq '') { $OutDir = Join-Path $env:USERPROFILE ".claude\projects\D--Dev-renodx\tools\tw\testbin\tw_particle_size\$(Split-Path -Leaf $root)" }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$headers = Join-Path $root 'src\games\twattila'
$faults = @(
  @{ Name = 'particle_size'; Parts = '' },
  # The formula: the opacity left out; the pixel for each axis by itself; the stretch widened too, one below 1 taken for a trail; every particle taken as one with a limit; a
  # pixel of the shader's in place of the target's; fainter than the geometry shader draws.
  @{ Name = 'no_opacity'; Parts = '1'; File = 'particle_size.hpp'; From = 'emit(OP_MUL, TEMP, 0x8, faded, {temp(faded, 0, 0), temp(faded, 1, 1)});'; To = 'emit(OP_MOV, TEMP, 0x8, faded, {literal(1.f)});' },
  @{ Name = 'pixel_per_axis'; Parts = '1'; File = 'particle_size.hpp'; From = 'emit(OP_MAD, TEMP, 0x2, faded, {temp(drawn, 2, 2), temp(faded, 1, 1), temp(drawn, 1, 1)});'; To = 'emit(OP_MAX, TEMP, 0x2, faded, {temp(drawn, 1, 1), temp(least, 3, 3)});' },
  @{ Name = 'stretch_widened'; Parts = '1'; File = 'particle_size.hpp'; From = 'emit(OP_DIV, TEMP, 0x4, drawn, {temp(drawn, 1, 1), temp(drawn, 2, 2)});'; To = 'emit(OP_MOV, TEMP, 0x4, drawn, {temp(drawn, 1, 1)});' },
  @{ Name = 'short_stretch'; Parts = '1'; File = 'particle_size.hpp'; From = 'emit(OP_MAX, TEMP, 0x4, drawn, {game(stretch.operand, stretch.x, stretch.y), literal(1.f)});'; To = 'emit(OP_MOV, TEMP, 0x4, drawn, {game(stretch.operand, stretch.x, stretch.y)});' },
  @{ Name = 'too_faint'; Parts = '1'; File = 'particle_size.hpp'; From = 'emit(OP_MAX, TEMP, 0x2, faded, {temp(faded, 1, 1), literal(0.0100001f)});'; To = 'emit(OP_MOV, TEMP, 0x2, faded, {temp(faded, 1, 1)});' },
  @{ Name = 'every_particle'; Parts = '1'; File = 'particle_size.hpp'; From = 'game(flag->operand, flag->x, flag->x), literal(0.f)});'; To = 'literal(1.f), literal(0.f)});' },
  @{ Name = 'shader_pixel'; Parts = '1'; File = 'particle_size.hpp'; From = 'emit(OP_DIV, TEMP, 0xC, least, {game(viewport.operand, viewport.x, viewport.y), share(2 + viewport.x, 2 + viewport.y)});'; To = 'emit(OP_MOV, TEMP, 0xC, least, {literal(1.f)});' },
  # The wiring: the centre's place left in the size; the limit in render pixels, as the games have it; the frame's share for every draw (the
  # 1024 map); the jitter not asked for at 100 %; the layer's viewport not followed; not told; direct draws alone.
  @{ Name = 'center_left'; Parts = '1', '2'; File = 'particle_size.hpp'; From = 'emit(OP_MAD, TEMP, 0x3, projected, {temp(projected, 0, 1), literal(-0.5f), game(size.operand, size.x, size.y)});'; To = 'emit(OP_MOV, TEMP, 0x3, projected, {game(size.operand, size.x, size.y)});' },
  @{ Name = 'render_pixels'; Parts = '1'; File = 'particle_size.hpp'; From = 'emit(OP_MUL, TEMP, 0x3, least, {temp(least, 0, 1), game(limit.operand'; To = 'emit(OP_MUL, TEMP, 0x3, least, {literal(1.f), game(limit.operand' },
  @{ Name = 'frame_share'; Parts = '3'; File = 'particle_size.hpp'; From = 'scaled = frame_history::RenderScaleDraw(native, frame_share);'
     To = '{ scaled.emplace(); UINT one = 1; native->RSGetViewports(&one, &scaled->viewport); scaled->width = scaled->viewport.Width / frame_share[0]; scaled->height = scaled->viewport.Height / frame_share[1]; }' },
  @{ Name = 'jitter_unseen'; Parts = '3'; File = 'particle_size.hpp'; From = 'runtime.jittered != nullptr && runtime.jittered();'; To = 'false;' },
  @{ Name = 'layer_unseen'; Parts = '3'; File = 'particle_size.hpp'; From = 'if (!drawn.constants || drawn.values[2] == 0.f) return;'; To = 'return;' },
  @{ Name = 'direct_draws'; Parts = '3'; File = 'particle_size.hpp'; From = '| renodx::utils::command_action::COMMAND_TYPE_INDIRECT'; To = '' },
  @{ Name = 'layer_untold'; Parts = '4'; File = 'particle_layer.hpp'; From = 'particle_size::FollowViewport(native, runtime.layer_viewport);'; To = '' }
)
if ($Step -ne 'run') {
  $vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $OutDir
  $includes = @('/I', $root, '/I', $headers, '/I', "$PSScriptRoot\compat", '/I', "$Nvidia\src\dxvk\shaders\rtx\pass\particles", '/I', "$root\external\reshade",
    '/I', "$root\external\frozen\include", '/I', "$root\external\gtl\include", '/I', "$root\external\Detours\include")
  foreach ($fault in $faults) {
    $own = @()
    $optimise = '/O2'
    if ($fault.File) {
      $header = [IO.File]::ReadAllText((Join-Path $headers $fault.File)).Replace("`r`n", "`n")
      if (([regex]::Matches($header, [regex]::Escape($fault.From))).Count -ne 1) { throw "$($fault.File) has no single '$($fault.From)'" }
      $changed = Join-Path $OutDir "$($fault.Name)\src\games\twattila"
      New-Item -ItemType Directory -Force -Path $changed | Out-Null
      foreach ($name in 'particle_size.hpp', 'particle_layer.hpp') { Copy-Item -LiteralPath (Join-Path $headers $name) -Destination $changed -Force }
      [IO.File]::WriteAllText((Join-Path $changed $fault.File), $header.Replace($fault.From, $fault.To))
      $own = @('/I', (Join-Path $OutDir $fault.Name))
      $optimise = '/Od'
    }
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' '--target=x86_64-pc-windows-msvc' /nologo /std:c++20 /EHsc $optimise /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations @own @includes "$PSScriptRoot\tests.cpp" "/Fo:$($fault.Name).obj" "/Fe:$($fault.Name).exe" /link /OPT:REF /OPT:ICF "$root\external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
    if ($LASTEXITCODE -ne 0) { throw "Particle size test compile failed ($($fault.Name))" }
  }
}
if ($Step -eq 'build') { return }
. (Join-Path $PSScriptRoot '..\tw_run_on_card.ps1')
foreach ($fault in $faults) {
  $folder = $headers
  if ($fault.Parts) { $folder = Join-Path $OutDir "$($fault.Name)\src\games\twattila"; "PLANTED FAULT $($fault.Name) (part $($fault.Parts) must fail, no other):" }
  Invoke-OnCard -Exe (Join-Path $OutDir "$($fault.Name).exe") -Arguments (@($Dumps, $folder) + @($fault.Parts | Where-Object { $_ })) -Minutes 2 -VramGb 1 -RamGb 1 -NoLock:$NoLock
  if ($LASTEXITCODE -ne 0) { throw "Particle size test failed ($($fault.Name))" }
}
