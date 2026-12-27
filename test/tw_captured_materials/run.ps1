# The corners and materials that go to the helper with a frame's captures (tests.cpp has the cells and the bars). amd64, on the card, a
# stand-in helper. -Step build: this tree's exe, then a planted fault's each: its own copy of the folder's headers with texts of one of them
# changed ($Faults: File, by default rt_core.hpp; From, To, or several of them as Edits), unoptimised. -Step run: the tree's (every bar), then each fault with its cell, which must fail (exit 1).
# Needs a twattila build's include folder (rt_scene.hpp's embedded shaders): -Include, by default build\twattila.include.
# The run holds a shared ticket of tools\tw's GPU lock; -NoLock: the caller already holds it.
param([ValidateSet('build', 'run')][string]$Step = 'run', [Parameter(Mandatory)][string]$OutDir, [string]$Include = '', [switch]$NoLock)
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
  @{ Name = 'flag_limit'; Cell = 'moving'; File = 'rt_material_table.hpp'; From = 'captures < dlaa_bridge::RT_CAPTURES / 4 * 3 && moving_surfaces_.size()'; To = 'moving_surfaces_.size()' },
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
  # The materials come while the scene stands. Wiring: the values streamed a triangle behind the place the request names; a tree's other still copy; the
  # list keeps a mesh captured behind them. Formula: a resting mesh rests on; noted before the helper has taken the request; grass's turned words added
  # beside a draw; the share for new meshes, the budget and the player's pause left out; the scene forgotten by the helper's own word too.
  @{ Name = 'a_triangle_off'; Cell = 'joins'; From = '(rows_vertex + row_texels) * 16, corners_first * dlaa_bridge::RT_VERTEX_VALUE_BYTES};'; To = '(rows_vertex + row_texels) * 16, (corners_first + 3u) * dlaa_bridge::RT_VERTEX_VALUE_BYTES};' },
  @{ Name = 'wrong_rest'; Cell = 'joins'; From = 'standing->rest[plant->upright ? 1 : 0]'; To = 'standing->rest[plant->upright ? 0 : 1]' },
  @{ Name = 'rests_on'; Cell = 'rests'; From = '      in_turn = in_turn || added_values != nullptr || seen.values_frame == runtime.frame;'; To = '      in_turn = in_turn || added_values != nullptr;' },
  @{ Name = 'twice'; Cell = 'twice'; From = '  std::erase_if(rt_material::surfaces.added_corners, [](const dlaa_bridge::RtAddedCorners& added) { return runtime.captured_keys.contains(added.key); });'; To = '' },
  @{ Name = 'marked_early'; Cell = 'lost'; From = '      runtime.known.at(key).values_frame = runtime.frame;'; To = '      runtime.known.at(key).values_frame = runtime.frame; runtime.known.at(key).held.corners = true;' },
  @{ Name = 'grass_added'; Cell = 'whole'; File = 'rt_material_inputs.hpp'; Edits = @(@('           && (input.turn == Turn::GRASS', '           && (false'), @('static_assert(!OwnCorners(Layout::GRASS) && ', 'static_assert(')) },
  @{ Name = 'no_quarter'; Cell = 'share'; File = 'rt_material_table.hpp'; From = 'CornersFit(corners) && (corners_ == 0 || corners_ + corners <= dlaa_bridge::RT_VERTEX_VALUES / 4 * 3);'; To = 'CornersFit(corners);' },
  @{ Name = 'no_budget'; Cell = 'share'; From = 'seen.triangles * 3 == vertex_count && !runtime.values_budget.Full()'; To = 'seen.triangles * 3 == vertex_count' },
  @{ Name = 'not_stale'; Cell = 'pause'; File = 'rt_material_table.hpp'; From = '    stale_ = stale_ || (!on && !refused);'; To = '' },
  @{ Name = 'always_stale'; Cell = 'joins'; File = 'rt_material_table.hpp'; From = '(!on && !refused)'; To = '(!on)' },
  # Asked for the first time in the middle of a scene, its cut-outs stay as they were built.
  @{ Name = 'first_asked'; Cell = 'pause'; File = 'rt_material_table.hpp'; From = '(!on && !refused)'; To = '(on_ && !on && !refused)' },
  # The packed vectors: a wrong number of one of the game's inputs, a format of the game's missing, the draw's layout not asked.
  @{ Name = 'packed_name'; Cell = 'layouts'; File = 'rt_material_inputs.hpp'; From = '{Layout::LEAF, "POSITION", 7, HALF_FORMATS}'; To = '{Layout::LEAF, "POSITION", 8, HALF_FORMATS}' },
  @{ Name = 'packed_format'; Cell = 'layouts'; File = 'rt_material_inputs.hpp'; From = 'CODE_FORMATS = {28, 87, 88}'; To = 'CODE_FORMATS = {28, 28, 88}' },
  @{ Name = 'not_asked'; Cell = 'layouts'; File = 'rt_material_table.hpp'; From = 'LayoutOf(writer->map.family) != layout || !ExactInputs(vertex_fetch::GameLayout(bound.Get()), layout)'; To = 'LayoutOf(writer->map.family) != layout' }
)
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
  & "$out\captured_materials.exe"
  if ($LASTEXITCODE -ne 0) { $bad += "the tree's (exit $LASTEXITCODE)" }
  foreach ($fault in $Faults) {
    "FAULT $($fault.Name) (cell $($fault.Cell) must fail):"
    & "$out\captured_materials_$($fault.Name).exe" $fault.Cell
    if ($LASTEXITCODE -ne 1) { $bad += "$($fault.Name) (exit $LASTEXITCODE)" }
  }
} finally {
  if ($record) { Exit-GpuLock -Record $record }
}
if ($bad.Count) { "FAILED: $($bad -join ', ')"; exit 1 }
"ALL PASSED: every bar, and each of the $($Faults.Count) planted faults caught"
exit 0
