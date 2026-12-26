# The corners and materials that go to the helper with a frame's captures (tests.cpp has the cells and the bars). amd64, on the card, a
# stand-in helper. -Step build: this tree's exe, then a planted fault's each: its own copy of the folder's headers with texts of one of them
# changed ($Faults: File, by default rt_core.hpp; From, To, or several of them as Edits), unoptimised. -Step run: the tree's (every bar), then each fault with its cell, which must fail (exit 1).
# Needs a twattila build's include folder (rt_scene.hpp's embedded shaders): -Include, by default build\twattila.include.
# The run holds a shared ticket of tools\tw's GPU lock; -NoLock: the caller already holds it. -Only: these faults alone (names with commas; the tree's exe
# always). -GameShaders: the decompiler's dump of the game's shaders (four of them, only read).
param([ValidateSet('build', 'run')][string]$Step = 'run', [Parameter(Mandatory)][string]$OutDir, [string]$Include = '', [switch]$NoLock, [string]$Only = '',
      [string]$GameShaders = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso')
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$out = [IO.Path]::GetFullPath($OutDir)
if ($Include -eq '') { $Include = Join-Path $root 'build\twattila.include' }
New-Item -ItemType Directory -Force -Path $out | Out-Null
$Faults = @(
  # Wiring: the surfaces and corner values stay in the order they were drawn in, beside captures that moved.
  @{ Name = 'order'; Cell = 'order'; From = "      order(&rt_material::surfaces.capture_surfaces);`n      order(&rt_material::surfaces.capture_values);`n"; To = '' },
  # Formula: a second draw asks the mesh's record from before its capture.
  @{ Name = 'corners_before'; Cell = 'order'; From = '      corners = index < capture_values.size() && capture_values[index] != dlaa_bridge::RT_NO_CORNERS;'; To = '' },
  @{ Name = 'no_request'; Cell = 'bare'; From = '!(request.materials.surfaces.empty() && request.materials.moving_surfaces.empty()) && index <'; To = 'index <' },
  @{ Name = 'not_held'; Cell = 'again'; From = 'if (placement.surface == 0u || !runtime.captured_keys.contains(placement.key)) continue;'; To = 'if (placement.surface != UINT32_MAX) continue;' },
  # A mesh captured again keeps the record of before as it was.
  @{ Name = 'untouched'; Cell = 'again'; Edits = @(
      @('          seen = {};', '          seen = {.held = seen.held};'),
      @('        seen.held = {.corners = ', "        const bool untouched = !seen.held.materials.empty();`n        if (!untouched) seen.held = {.corners = "),
      @('word != 0u && !rt_material::surfaces.Hold(&seen.held,', 'word != 0u && !untouched && !rt_material::surfaces.Hold(&seen.held,'),
      @('known != runtime.known.end() && !rt_material::surfaces.Hold(&known->second.held, rt_material::surfaces.MaterialOfWord(placement.surface))',
        'known != runtime.known.end() && known->second.held.materials.size() < 2 && !rt_material::surfaces.Hold(&known->second.held, rt_material::surfaces.MaterialOfWord(placement.surface))')) },
  # What moves. Wiring: another draw joins a flag's capture; a flag becomes a compact draw; the cart's rows have no room of their own; an instance is
  # the whole draw. Formula: every draw's values from the first place on. The list of captures full of flags.
  @{ Name = 'joins'; Cell = 'moving'; From = 'moving_values != nullptr || (joined != nullptr && surfaces.size() == runtime.captures.size() && surfaces.back() != 0u)) {'; To = 'surfaces.size() > runtime.captures.size()) {' },
  @{ Name = 'flag_compact'; Cell = 'moving'; From = '  compactable = compactable && moving_values == nullptr;'; To = '' },
  @{ Name = 'cart_rows'; Cell = 'moving'; From = '    row_texels = draw_instances * 4;'; To = '' },
  @{ Name = 'cart_corners'; Cell = 'moving'; File = 'rt_material_table.hpp'; From = 'moving_surfaces_.back().instance_corners = instance_corners;'; To = 'moving_surfaces_.back().instance_corners = corners;' },
  @{ Name = 'flag_corners'; Cell = 'moving'; From = '(moving_values != nullptr ? rt_material::surfaces.FirstValue(surface) : corners_first)'; To = '(moving_values != nullptr ? 0u : corners_first)' },
  @{ Name = 'flag_limit'; Cell = 'moving'; File = 'rt_material_table.hpp'; From = 'captures < dlaa_bridge::RT_CAPTURES / 4 * 3 && '; To = '' },
  # Wiring: a flag for whose whole triangles the frame has no room is left out, not a compact draw.
  @{ Name = 'flag_share'; Cell = 'moving'; From = '&& (runtime.dynamic_vertices + texels + runtime.tessellated_reserved > MAX_DYNAMIC_VERTICES'; To = '&& (false' },
  # Nobody holds the textures of a material whose draw is gone.
  @{ Name = 'walk'; Cell = 'stays'; From = 'for (const uint32_t material : seen.held.materials) materials_kept = rt_material::surfaces.KeepAll(material) && materials_kept;'; To = '' },
  # A mesh that lost a texture of its material taken for another one at its address; a waiting one's draw whose material nobody holds.
  @{ Name = 'another_mesh'; Cell = 'lost'; From = "      seen.reshaped = true;  // still this mesh: it stands until it is captured again`n"; To = '' },
  @{ Name = 'waits_unheld'; Cell = 'waits'; From = 'if (surface.number != 0 && !runtime.captured_keys.contains(key) && '; To = 'if (surface.number != 0 && !known->second.gone && ' },
  # No colour map is an empty slot, which a hit reads as black: a full table's record, a shader without one.
  @{ Name = 'black_record'; Cell = 'full'; File = 'rt_material_table.hpp'; From = 'records_.push_back({.textures = {MATERIAL_TEXTURE_NUMBER}});'; To = 'records_.emplace_back();' },
  # Wiring: V's address mode where U's belongs, U's where V's does.
  @{ Name = 'address_axes'; Cell = 'full'; File = 'rt_material_table.hpp'; Edits = @(@('static_cast<uint32_t>(sampler.AddressU),', 'static_cast<uint32_t>(sampler.AddressV),'),
      @('static_cast<uint32_t>(sampler.AddressV), layers);', 'static_cast<uint32_t>(sampler.AddressU), layers);')) },
  @{ Name = 'black_floor'; Cell = 'grey'; File = 'rt_material_table.hpp'; From = 'if (floor && slot == NO_SLOT) {'; To = 'if (false) {' },
  # The packed vectors: a wrong number of one of the game's inputs, a format of the game's missing, the draw's layout not asked.
  @{ Name = 'packed_name'; Cell = 'layouts'; File = 'rt_material_inputs.hpp'; From = '{Layout::LEAF, "POSITION", 7, HALF_FORMATS}'; To = '{Layout::LEAF, "POSITION", 8, HALF_FORMATS}' },
  @{ Name = 'packed_format'; Cell = 'layouts'; File = 'rt_material_inputs.hpp'; From = 'CODE_FORMATS = {28, 87, 88}'; To = 'CODE_FORMATS = {28, 28, 88}' },
  @{ Name = 'not_asked'; Cell = 'layouts'; File = 'rt_material_table.hpp'; From = 'LayoutOf(writer->map.family) != layout || !ExactInputs(vertex_fetch::GameLayout(bound.Get()), layout)'; To = 'LayoutOf(writer->map.family) != layout' },
  # Leaves and grass that the game blends. Wiring: they are left out behind the trace, or for their missing target; the present empties the lists; every
  # blended shader comes along; the frame's values stay those of the draws behind the last trace.
  @{ Name = 'early_return'; Cell = 'blended'; From = '      && (shader.blended_pixel_shaders.empty()'; To = '      && (true || shader.blended_pixel_shaders.empty()' },
  @{ Name = 'target_rule'; Cell = 'blended'; From = '  if (!cascade_draw && !late && (('; To = '  if (!cascade_draw && ((' },
  @{ Name = 'emptied'; Cell = 'blended'; From = '  if (runtime.late_frame + 1 != runtime.frame) {'; To = '  {' },
  @{ Name = 'any_blended'; Cell = 'blended'; From = "!std::ranges::binary_search(`n              shader.blended_pixel_shaders,`n"; To = "0u == std::max(1u,`n" },
  @{ Name = 'old_frame_values'; Cell = 'blended'; File = 'rt_material_table.hpp'; From = 'void NewFrameValues() { frame_written_ = 0; }'; To = 'void NewFrameValues() {}' },
  # Near and far: another mesh by the vertex shader, another material by the pixel shader; gone for the frame in which it crosses, alone or beside others.
  @{ Name = 'two_meshes'; Cell = 'crosses'; From = 'mix(shader.key_family != 0u ? shader.key_family : shader.hash);'; To = 'mix(shader.hash);' },
  @{ Name = 'two_materials'; Cell = 'crosses'; File = 'blended_foliage.hpp'; From = '(blended != SHADERS.end() && blended->hash == pixel_shader) ? blended->solid : pixel_shader'; To = 'pixel_shader' },
  @{ Name = 'gone_once'; Cell = 'crosses'; From = 'known->second.frame + 1 == runtime.frame) {'; To = 'known->second.frame == UINT64_MAX) {' },
  @{ Name = 'whole'; Cell = 'crosses'; From = 'seen.may_blend ? none_crossed : '; To = '' },
  # The count alone says that none crossed; a frame without a trace is taken for one that brought its near ones.
  @{ Name = 'whole_by_count'; Cell = 'crosses'; From = 'seen.may_blend ? none_crossed : '; To = 'seen.may_blend ? seen.instances >= seen.last_instances : ' },
  @{ Name = 'whole_after_pause'; Cell = 'crosses'; From = '(runtime.traced_frame + 1 == runtime.frame || runtime.uncounted_frame + 1 == runtime.frame) && camera.position == '; To = 'camera.position == ' },
  # Wiring: a draw behind the trace carries its own frame's stamp.
  @{ Name = 'stamps'; Cell = 'rests'; Edits = @(@('const uint64_t trace_frame = runtime.frame + (late ? 1u : 0u);', 'const uint64_t trace_frame = runtime.frame;'),
      @('known->second.frame + 1 == runtime.frame) {', 'known->second.frame == UINT64_MAX) {')) },
  # The next frame gives out the room of the draws behind the last trace once more.
  @{ Name = 'counts'; Cell = 'room'; From = 'static_cast<internal::FrameCounts&>(runtime) = std::exchange(runtime.late_counts, {});'; To = 'static_cast<internal::FrameCounts&>(runtime) = {}; runtime.late_counts = {};' }
)
if ($Only) {
  $names = $Only -split ','
  $unknown = @($names | Where-Object { $_ -notin $Faults.Name })
  if ($unknown.Count) { throw "no such fault: $unknown" }
  $Faults = @($Faults | Where-Object { $_.Name -in $names })
}
if ($Step -eq 'build') {
  $twattila = Join-Path $root 'src\games\twattila'
  $vs = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vs 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $out
  foreach ($fault in @(@{ Name = '' }) + $Faults) {
    $folders = @($root, $twattila, $Include, "$root\external\reshade", "$root\external\frozen\include", "$root\external\Detours\include", "$root\external\gtl\include")
    $exe = 'captured_materials.exe'
    $optimise = '/O2'
    if ($fault.Name) {
      $file = if ($fault.File) { $fault.File } else { 'rt_core.hpp' }
      $header = [IO.File]::ReadAllText((Join-Path $twattila $file)).Replace("`r`n", "`n")
      $edits = @(if ($fault.Edits) { $fault.Edits } else { , @($fault.From, $fault.To) })  # without @() a single pair comes out as its two texts
      foreach ($edit in $edits) {
        if (([regex]::Matches($header, [regex]::Escape($edit[0]))).Count -ne 1) { throw "$file has no single '$($edit[0])'" }
        $header = $header.Replace($edit[0], $edit[1])
      }
      $changed = Join-Path $out "$($fault.Name)\src\games\twattila"
      New-Item -ItemType Directory -Force -Path $changed | Out-Null
      Copy-Item -Path (Join-Path $twattila '*.hpp') -Destination $changed -Force
      [IO.File]::WriteAllText((Join-Path $changed $file), $header)
      $folders = @((Join-Path $out $fault.Name)) + $folders
      $exe = "captured_materials_$($fault.Name).exe"
      $optimise = '/Od'
    }
    $searched = $folders | ForEach-Object { '/I', $_ }
    $ErrorActionPreference = 'Continue'
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc $optimise /MT /bigobj /DNOMINMAX /DWIN32=1 -Wno-deprecated-declarations -Wno-missing-field-initializers @searched "$PSScriptRoot\tests.cpp" "/Fo:$exe.obj" "/Fe:$exe" /link /OPT:REF /OPT:ICF "$root\external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
    if ($LASTEXITCODE -ne 0) { throw "compile failed: $exe" }
    $ErrorActionPreference = 'Stop'
  }
  exit 0
}
$record = $null
if (-not $NoLock) {
  Import-Module (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\lab\GpuLock.psm1') -Force
  $record = Enter-GpuLock -Script $PSCommandPath -Note 'tw_captured_materials (GPU)' -Kind 'shared' -NeedVramGb 3 -NeedRamGb 1 -SettleS 0
}
$bad = @()
try {
  & "$out\captured_materials.exe" 'all' $GameShaders
  if ($LASTEXITCODE -ne 0) { $bad += "the tree's (exit $LASTEXITCODE)" }
  foreach ($fault in $Faults) {
    "FAULT $($fault.Name) (cell $($fault.Cell) must fail):"
    & "$out\captured_materials_$($fault.Name).exe" $fault.Cell $GameShaders
    if ($LASTEXITCODE -ne 1) { $bad += "$($fault.Name) (exit $LASTEXITCODE)" }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
if ($bad.Count) { "FAILED: $($bad -join ', ')"; exit 1 }
"ALL PASSED: every bar, and each of the $($Faults.Count) planted faults caught"
exit 0
