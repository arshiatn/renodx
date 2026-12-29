# The corners and materials that go to the helper with a frame's captures (tests.cpp has the cells and the bars). amd64, on the card, a
# stand-in helper. -Step build: this tree's exe, then a planted fault's each: texts of one header
# changed ($Faults: File, by default rt_core.hpp; From, To, or several of them as Edits), unoptimised, over what they all read, compiled once. -Step run: the tree's (every bar), then each fault with its cell, which must fail (exit 1).
# Needs a twattila build's include folder (rt_scene.hpp's embedded shaders): -Include, by default build\twattila.include.
# The run holds a shared ticket of tools\tw's GPU lock; -NoLock: the caller already holds it. -Only: these faults alone (names, or one text with commas; the tree's exe
# always). -GameShaders: the decompiler's dump of the game's shaders (four of them, only read).
param([ValidateSet('build', 'run')][string]$Step = 'run', [Parameter(Mandatory)][string]$OutDir, [string]$Include = '', [switch]$NoLock, [string[]]$Only = @(),
      [string]$GameShaders = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_changed_text.ps1')
. (Join-Path $PSScriptRoot '..\tw_precompiled.ps1')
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
  # What moves. Wiring: a draw joins whatever capture it can; one without a surface joins a flag's; a flag becomes a compact draw; the cart's rows have
  # no room of their own; an instance is the whole draw. Formula: every draw's values from the first place on. The list of captures full of flags.
  @{ Name = 'joins'; Cell = 'moving'; From = 'moving_values != nullptr ? !moving_goes_on : (joined != nullptr && surfaces.size() == runtime.captures.size() && surfaces.back() != 0u)) {'; To = 'surfaces.size() > runtime.captures.size()) {' },
  @{ Name = 'joins_surface'; Cell = 'moving'; From = '(joined != nullptr && surfaces.size() == runtime.captures.size() && surfaces.back() != 0u)) {'; To = 'surfaces.size() > runtime.captures.size()) {' },
  @{ Name = 'flag_compact'; Cell = 'moving'; From = '  compactable = compactable && moving_values == nullptr;'; To = '' },
  @{ Name = 'cart_rows'; Cell = 'moving'; From = '    row_texels = draw_instances * 4;'; To = '' },
  @{ Name = 'cart_corners'; Cell = 'moving'; File = 'rt_material_table.hpp'; From = 'moving_surfaces_.back().instance_corners = instance_corners;'; To = 'moving_surfaces_.back().instance_corners = corners;' },
  @{ Name = 'flag_corners'; Cell = 'moving'; From = '(moving_values != nullptr ? surface.first_value : corners_first)'; To = '(moving_values != nullptr ? 0u : corners_first)' },
  @{ Name = 'flag_limit'; Cell = 'moving'; File = 'rt_material_table.hpp'; From = 'captures >= dlaa_bridge::RT_CAPTURES / 4 * 3 || '; To = '' },
  # Wiring: a flag for whose whole triangles the frame has no room is left out, not a compact draw.
  @{ Name = 'flag_share'; Cell = 'moving'; From = '&& (runtime.dynamic_vertices + texels + runtime.tessellated_reserved > MAX_DYNAMIC_VERTICES'; To = '&& (false' },
  # A shared surface: whether a draw goes on with it asks one thing less; the rows stand behind the ropes' corners too; the list's room is asked for what
  # needs none; a draw's values go over the first one's; the cart's stream has no rows; what can not go on takes a surface past the room; the limit
  # from which things of any size share a capture is that of the surfaces.
  @{ Name = 'corners_unasked'; Cell = 'moving'; File = 'rt_material_table.hpp'; From = ' && instance_corners == last.instance_corners'; To = '' },
  @{ Name = 'material_unasked'; Cell = 'moving'; File = 'rt_material_table.hpp'; From = ' && look.material == last.material'; To = '' },
  @{ Name = 'layout_unasked'; Cell = 'moving'; File = 'rt_material_table.hpp'; From = ' && static_cast<uint32_t>(look.layout) == last.layout'; To = '' },
  @{ Name = 'constants_unasked'; Cell = 'moving'; File = 'rt_material_table.hpp'; From = 'look.registers == 0 && last.registers == 0 && '; To = '' },
  @{ Name = 'words_unasked'; Cell = 'moving'; File = 'rt_material_table.hpp'; From = '(first_instance != dlaa_bridge::RT_NO_CORNERS && first_instance + (captures.back().vertex_count / instance_corners) == instances_)'; To = 'first_instance != dlaa_bridge::RT_NO_CORNERS' },
  @{ Name = 'cut_unasked'; Cell = 'moving'; From = ' || (foliage && !runtime.masks.back().SameCut(opacity))'; To = '' },
  @{ Name = 'rope_rows'; Cell = 'moving'; From = 'moving_values->layout == rt_material::Layout::RIGID && '; To = '' },
  @{ Name = 'list_asked'; Cell = 'moving'; File = 'rt_material_table.hpp'; From = 'if ((goes_on || !MovingListsFull(captures))'; To = 'if (!MovingListsFull(captures)' },
  @{ Name = 'run_first'; Cell = 'moving'; File = 'rt_material_table.hpp'; From = '.first_value = std::exchange(moving_corners_, moving_corners_ + corners)}'; To = '.first_value = (moving_corners_ += corners, moving_surfaces_.back().first_value)}' },
  @{ Name = 'cart_alone'; Cell = 'moving'; File = 'rt_material_table.hpp'; From = 'if (values.layout == Layout::RIGID) {'; To = 'if (values.capture.empty()) {' },
  @{ Name = 'full_goes_on'; Cell = 'moving'; From = 'runtime.captures.size(), false)) {'; To = 'runtime.captures.size(), true)) {' },
  @{ Name = 'things_limit'; Cell = 'moving'; From = 'THING_CAPTURES = dlaa_bridge::RT_CAPTURES - 192;'; To = 'THING_CAPTURES = dlaa_bridge::RT_CAPTURES / 4 * 3;' },
  # Every moving draw's look is asked at once, also of one that is left out behind it.
  @{ Name = 'look_early'; Cell = 'moving'; From = 'if (rt_material::surfaces.MovingListsFull(runtime.captures.size())) {'; To = 'if (true) {' },
  # Wiring: what sizes opened is counted as the other captures of the last frame.
  @{ Name = 'sizes_as_others'; Cell = 'moving'; From = 'runtime.other_captures = runtime.captures.size() - runtime.size_captures;'; To = 'runtime.other_captures = runtime.captures.size();' },
  # Nobody holds the textures of a material whose draw is gone.
  @{ Name = 'walk'; Cell = 'stays'; From = 'for (const uint32_t material : seen.held.materials) materials_kept = rt_material::surfaces.KeepAll(material) && materials_kept;'; To = '' },
  # A mesh that lost a texture of its material taken for another one at its address; a waiting one's draw whose material nobody holds.
  @{ Name = 'another_mesh'; Cell = 'lost'; From = "      seen.reshaped = true;  // still this mesh: it stands until it is captured again`n"; To = '' },
  @{ Name = 'waits_unheld'; Cell = 'waits'; From = 'if (surface.number != 0 && !runtime.captured_keys.contains(key) && '; To = 'if (surface.number != 0 && !known->second.gone && ' },
  # A mesh whose second capture was refused keeps that capture's word.
  @{ Name = 'refused_corners'; Cell = 'refused'; From = '        seen.held.corners = seen.corners_before;'; To = '' },
  # Wiring: the shared buffers go with the materials; one request too early; when the helper has a new scene; by the frame of the helper's last answer,
  # which stands still behind a failed trace; the new ones come under the old number, so the helper keeps those of before.
  @{ Name = 'go_at_once'; Cell = 'let_go'; File = 'rt_material_table.hpp'; From = '        && (!bridge.values_frame'; To = '        && (true' },
  @{ Name = 'go_early'; Cell = 'let_go'; File = 'rt_material_table.hpp'; From = '- *bridge.values_frame) >= 0)) {'; To = '- *bridge.values_frame) >= -1)) {' },
  @{ Name = 'go_at_device'; Cell = 'let_go'; File = 'rt_material_table.hpp'; From = '        && (!bridge.values_frame'; To = '        && (!bridge.values_frame || dlaa_bridge::RayTracingDevice() != 0u' },
  @{ Name = 'go_by_answer'; Cell = 'let_go'; File = 'rt_material_table.hpp'; From = 'std::atomic_ref(bridge.shared->rt_trace_frame)'; To = 'std::atomic_ref(bridge.shared->rt_room_frame)' },
  @{ Name = 'same_number'; Cell = 'let_go'; File = 'rt_material_table.hpp'; From = '    ++values_generation_;'; To = '    values_generation_ += (has_shaders ? 0u : 1u);' },
  # No colour map is an empty slot, which a hit reads as black: a full table's record, a shader without one.
  @{ Name = 'black_record'; Cell = 'full'; File = 'rt_material_table.hpp'; From = 'records_.push_back({.textures = {MATERIAL_TEXTURE_NUMBER}});'; To = 'records_.emplace_back();' },
  # Wiring: V's address mode where U's belongs, U's where V's does.
  @{ Name = 'address_axes'; Cell = 'full'; File = 'rt_material_table.hpp'; Edits = @(@('static_cast<uint32_t>(sampler.AddressU),', 'static_cast<uint32_t>(sampler.AddressV),'),
      @('static_cast<uint32_t>(sampler.AddressV), layers);', 'static_cast<uint32_t>(sampler.AddressU), layers);')) },
  @{ Name = 'black_floor'; Cell = 'grey'; File = 'rt_material_table.hpp'; From = 'if (floor && slot == NO_SLOT) {'; To = 'if (false) {' },
  # Every cut-out colour map taken for BC1.
  @{ Name = 'any_format'; Cell = 'holes'; File = 'rt_material_table.hpp'; From = 'if (view_desc.Format == DXGI_FORMAT_BC1_UNORM || view_desc.Format == DXGI_FORMAT_BC1_UNORM_SRGB) record.form'; To = 'record.form' },
  # A writer's material stays the one of its first draw, whatever is bound at the next.
  @{ Name = 'second_kept'; Cell = 'second'; File = 'rt_material_table.hpp'; From = '            .material = MaterialOf(native, *writer, form),'; To = '            .material = [&] { static std::unordered_map<const Writer*, uint32_t> first; return first.try_emplace(writer, MaterialOf(native, *writer, form)).first->second; }(),' },
  # Every draw by a vertex shader with such a list is thin; the bound culling not asked.
  @{ Name = 'every_shader'; Cell = 'sail'; From = '!= shader.thin_pixel_shaders.end());'; To = '!= shader.thin_pixel_shaders.end() || !shader.thin_pixel_shaders.empty());' },
  @{ Name = 'one_side'; Cell = 'sail'; From = '((thin && BoundCullMode(native) != D3D11_CULL_NONE) ? dlaa_bridge::RT_THIN_TWICE : 0u)'; To = '0u' },
  # A flag's alpha test left out, as a ship's sail's is; every draw of a flag's shader taken for a flag.
  @{ Name = 'flag_whole'; Cell = 'flags'; From = ' && shader.thin_row == nullptr && !shader.thin_when_written;'; To = ' && shader.thin_row == nullptr;' },
  @{ Name = 'fixed_too'; Cell = 'flags'; From = 'if (!thin && written && !cascade_draw && shader.thin_when_written) {'; To = 'if (!thin && !cascade_draw && shader.thin_when_written) {' },
  # Cloth known by its picture. Wiring: the picture's row is another's; every draw of the shader; each side its own triangles; a leaf's flag; the game's
  # alpha test wins; a new mesh is not asked; asked at each draw; what the pixel shader is in the mesh's key, which the shadow pass has not.
  @{ Name = 'table_row'; Cell = 'awning'; File = 'cloth_table.hpp'; From = '.key = 0x30F3506135A4D6D8,'; To = '.key = 0x30F3506135A4D6D9,' },
  # The carried flags, the game's and The Dawnless Days': a picture whose row is another's; its whole picture is cloth, the pole with it.
  @{ Name = 'flag_row_missing'; Cell = 'awning'; File = 'cloth_table.hpp'; From = '.key = 0xF4D1063E1866D2A6,'; To = '.key = 0xF4D1063E1866D2A7,' },
  @{ Name = 'flag_whole_picture'; Cell = 'awning'; File = 'cloth_table.hpp'; From = '.key = 0xF4D1063E1866D2A6, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = LABARUM'; To = '.key = 0xF4D1063E1866D2A6, .width = 512, .height = 1024, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 11, .mask = WHOLE' },
  @{ Name = 'tdd_row_missing'; Cell = 'awning'; File = 'cloth_table.hpp'; From = '.key = 0xE25CD986AD155266,'; To = '.key = 0xE25CD986AD155267,' },
  @{ Name = 'tdd_whole_picture'; Cell = 'awning'; File = 'cloth_table.hpp'; From = '.key = 0xE25CD986AD155266, .width = 2048, .height = 2048, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 12, .mask = HANGING'; To = '.key = 0xE25CD986AD155266, .width = 2048, .height = 2048, .family = DXGI_FORMAT_BC1_TYPELESS, .mips = 12, .mask = WHOLE' },
  @{ Name = 'whole_shader'; Cell = 'awning'; From = 'if (!cloth_table::Fits(width, height, family, mips)) return cloth_table::NONE;'; To = 'if (!cloth_table::Fits(width, height, family, mips)) return cloth_table::WHOLE;' },
  @{ Name = 'twice_set'; Cell = 'awning'; From = '((thin && BoundCullMode(native) != D3D11_CULL_NONE) ?'; To = '(((thin || cloth != cloth_table::NONE) && BoundCullMode(native) != D3D11_CULL_NONE) ?' },
  @{ Name = 'foliage_set'; Cell = 'awning'; From = '| (foliage ? dlaa_bridge::RT_FOLIAGE : 0u) | ((placed'; To = '| ((foliage || cloth != cloth_table::NONE) ? dlaa_bridge::RT_FOLIAGE : 0u) | ((placed' },
  @{ Name = 'cut_out_wins'; Cell = 'awning'; From = 'cut_out = false;  // these pictures'; To = '// these pictures' },
  @{ Name = 'asked_late'; Cell = 'awning'; From = 'if (answer->second == Runtime::CLOTH_ASKED && !cascade_draw &&'; To = 'if (answer->second == Runtime::CLOTH_ASKED && runtime.known.contains(key) && !cascade_draw &&' },
  @{ Name = 'asked_for_ever'; Cell = 'awning'; From = 'if (answer->second == Runtime::CLOTH_ASKED && !cascade_draw &&'; To = 'if (!cascade_draw &&' },
  @{ Name = 'shader_in_key'; Cell = 'awning'; From = '      const auto [answer, added] = runtime.cloth.try_emplace(key, Runtime::CLOTH_ASKED);'
     To = "      mix(renodx::utils::state::GetCurrentShaderHash(command.cmd_list, reshade::api::pipeline_stage::pixel_shader, &command.bound_state_cache));`n      const auto [answer, added] = runtime.cloth.try_emplace(key, Runtime::CLOTH_ASKED);" },
  # The materials come while the scene stands. Wiring: the values streamed a triangle behind the place the request names; a tree's other still copy; the
  # list keeps a mesh captured behind them. Formula: a resting mesh rests on; noted before the helper has taken the request; grass's turned words added
  # beside a draw; the share for new meshes, the budget and the player's pause left out; the scene forgotten by the helper's own word too.
  @{ Name = 'a_triangle_off'; Cell = 'joins'; From = 'RT_PIECE_CORNER) * 16, corners_first * dlaa_bridge::RT_VERTEX_VALUE_BYTES};'; To = 'RT_PIECE_CORNER) * 16, (corners_first + 3u) * dlaa_bridge::RT_VERTEX_VALUE_BYTES};' },
  @{ Name = 'wrong_rest'; Cell = 'joins'; From = 'standing->rest[plant->upright ? 1 : 0]'; To = 'standing->rest[plant->upright ? 0 : 1]' },
  @{ Name = 'rests_on'; Cell = 'rests'; From = '      in_turn = in_turn || added_values != nullptr || seen.values_frame == trace_frame;'; To = '      in_turn = in_turn || added_values != nullptr;' },
  @{ Name = 'twice'; Cell = 'twice'; From = '  std::erase_if(rt_material::surfaces.added_corners, [](const dlaa_bridge::RtAddedCorners& added) { return runtime.captured_keys.contains(added.key); });'; To = '' },
  @{ Name = 'marked_early'; Cell = 'lost'; From = '      runtime.known.at(key).values_frame = trace_frame;'; To = '      runtime.known.at(key).values_frame = trace_frame; runtime.known.at(key).held.corners = true;' },
  @{ Name = 'grass_added'; Cell = 'whole'; File = 'rt_material_inputs.hpp'; Edits = @(@('           && (input.turn == Turn::GRASS', '           && (false'), @('static_assert(!OwnCorners(Layout::GRASS) && ', 'static_assert(')) },
  @{ Name = 'no_quarter'; Cell = 'share'; File = 'rt_material_table.hpp'; From = 'CornersFit(corners) && (corners_ == 0 || corners_ + corners <= dlaa_bridge::RT_VERTEX_VALUES / 4 * 3);'; To = 'CornersFit(corners);' },
  @{ Name = 'no_budget'; Cell = 'share'; From = 'seen.triangles * 3 == vertex_count && !runtime.values_budget.Full()'; To = 'seen.triangles * 3 == vertex_count' },
  @{ Name = 'not_stale'; Cell = 'pause'; File = 'rt_material_table.hpp'; From = '    stale_ = stale_ || (!(on && textures) && !refused);'; To = '' },
  @{ Name = 'always_stale'; Cell = 'joins'; File = 'rt_material_table.hpp'; From = '(!(on && textures) && !refused)'; To = '(!(on && textures))' },
  # Asked for the first time in the middle of a scene, its cut-outs stay as they were built.
  @{ Name = 'first_asked'; Cell = 'pause'; File = 'rt_material_table.hpp'; From = '(!(on && textures) && !refused)'; To = '(on_ && !(on && textures) && !refused)' },
  # The packed vectors: a wrong number of one of the game's inputs, a format of the game's missing, the draw's layout not asked.
  @{ Name = 'packed_name'; Cell = 'layouts'; File = 'rt_material_inputs.hpp'; From = '{Layout::LEAF, "POSITION", 7, HALF_FORMATS}'; To = '{Layout::LEAF, "POSITION", 8, HALF_FORMATS}' },
  @{ Name = 'packed_format'; Cell = 'layouts'; File = 'rt_material_inputs.hpp'; From = 'CODE_FORMATS = {28, 87, 88}'; To = 'CODE_FORMATS = {28, 28, 88}' },
  @{ Name = 'not_asked'; Cell = 'layouts'; File = 'rt_material_table.hpp'; From = 'LayoutOf(writer->map.family) != layout || !ExactInputs(vertex_fetch::GameLayout(bound.Get()), layout)'; To = 'LayoutOf(writer->map.family) != layout' },
  # Leaves and grass that the game blends. Wiring: they are left out behind the trace, or for their missing target; the present empties the lists; every
  # blended shader comes along; the frame's values stay those of the draws behind the last trace.
  # The see-through layers' draws: each from the buffers' start on; the constants where the draw before has its; the stream output left bound; a draw
  # that has no place is said to be in the rays; written while the helper opens; taken though nobody asks for them.
  @{ Name = 'layer_place'; Cell = 'layers'; File = 'see_through_capture.hpp'; From = 'const uint32_t first_corner = std::exchange(drawn.corners, drawn.corners + static_cast<uint32_t>(corners));'; To = 'const uint32_t first_corner = 0; drawn.corners += static_cast<uint32_t>(corners);' },
  @{ Name = 'layer_constants'; Cell = 'layers'; File = 'rt_material_table.hpp'; From = '(number * dlaa_bridge::RT_SURFACE_REGISTERS),'; To = '((number / 2) * dlaa_bridge::RT_SURFACE_REGISTERS),' },
  @{ Name = 'layer_state'; Cell = 'layers'; File = 'see_through_capture.hpp'; From = '    native_->SOSetTargets(1, output_.GetAddressOf(), &APPEND);'; To = '' },
  @{ Name = 'layer_mark'; Cell = 'layers'; File = 'see_through_capture.hpp'; From = 'last_taken.store(false, std::memory_order_relaxed);'; To = 'last_taken.store(true, std::memory_order_relaxed);' },
  @{ Name = 'layer_opening'; Cell = 'layers'; File = 'see_through_capture.hpp'; From = 'if (dlaa_bridge::Opening()) return'; To = 'if (false) return' },
  @{ Name = 'layer_always'; Cell = 'layers'; From = 'if (late && see_through_capture::Asked()) {'; To = 'if (late) {' },
  @{ Name = 'layer_pieces'; Cell = 'layers'; From = 'if (late && see_through_capture::Asked()) {'; To = 'if (late && !InPieces() && see_through_capture::Asked()) {' },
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
  @{ Name = 'stamps'; Cell = 'late_rests'; Edits = @(@('const uint64_t trace_frame = runtime.frame + (late ? 1u : 0u);', 'const uint64_t trace_frame = runtime.frame;'),
      @('known->second.frame + 1 == runtime.frame) {', 'known->second.frame == UINT64_MAX) {')) },
  # The next frame gives out the room of the draws behind the last trace once more.
  @{ Name = 'counts'; Cell = 'room'; From = 'static_cast<internal::FrameCounts&>(runtime) = std::exchange(runtime.late_counts, {});'; To = 'static_cast<internal::FrameCounts&>(runtime) = {}; runtime.late_counts = {};' }
  # Materials switched off in a present: the lists of the draws behind the last trace stay.
  @{ Name = 'late_kept'; Cell = 'loses'; From = "    internal::ForgetLostCaptures();`n    internal::ClearCaptures();`n    for (auto& known"; To = '    for (auto& known' }
  # The shared pieces. Wiring: the added values' room is asked of the texture of the way without pieces; a draw behind the trace streams over what the
  # frame's later requests read. Not here: the positions' target left empty. Direct3D 11's functional spec (14.5, 14.6) ends all writes at such a target,
  # but the RTX 5090 on driver 595.79 still wrote the values (12-29), so this test can't show it there.
  @{ Name = 'texture_room'; Cell = 'pieces'; From = 'const bool added_room = (in_pieces ?'; To = 'const bool added_room = ((in_pieces && next_vertex + vertex_count <= end_vertex) ?' },
  @{ Name = 'late_in_pieces'; Cell = 'pieces_late'; From = 'if (late && (InPieces() || dlaa_bridge::RecorderAsked())) return;'; To = 'if (late && dlaa_bridge::RecorderAsked()) return;' },
  @{ Name = 'recorded_late'; Cell = 'recording'; From = 'if (late && (InPieces() || dlaa_bridge::RecorderAsked())) return;'; To = 'if (late && InPieces()) return;' }
)
$Only = @($Only | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
if ($Only.Count) {
  if ($missing = @($Only | Where-Object { $_ -notin $Faults.Name })) { throw "no such fault: $($missing -join ', ')" }
  $Faults = @($Faults | Where-Object { $_.Name -in $Only })
}
if ($Step -eq 'build') {
  $twattila = Join-Path $root 'src\games\twattila'
  $vs = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vs 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $out
  $flags = @('--target=x86_64-pc-windows-msvc', '/nologo', '/std:c++20', '/EHsc', '/MT', '/bigobj', '/clang:-fno-access-control', '/DNOMINMAX', '/DWIN32=1', '-Wno-deprecated-declarations', '-Wno-missing-field-initializers') +
    @($root, $twattila, $Include, "$root\external\reshade", "$root\external\frozen\include", "$root\external\Detours\include", "$root\external\gtl\include" | ForEach-Object { '/I', $_ })
  # The part: what rt_scene.hpp includes, without rt_core.hpp and the three headers beside it that $Faults change.
  $first = @('#define TWATTILA_HIT_MATERIALS', '#include <windows.h>') + ('anti_aliasing.hpp', 'ao_pass.hpp', 'feature_settings.hpp', 'grass_picture.hpp', 'hit_texture_writes.hpp', 'kept_casters.hpp', 'kept_lights.hpp', 'light_bounce.hpp', 'light_stacks.hpp',
    'object_places.hpp', 'pixel_coverage.hpp', 'ray_regeneration.hpp', 'rays_preset.hpp', 'rt_light_table.hpp', 'rt_material_form_table.hpp', 'rt_rock_key.hpp', 'soldier_reach.hpp', 'ssr_nvidia.hpp', 'unreal_meshes.hpp' | ForEach-Object { "#include `"src/games/twattila/$_`"" })
  $part = @(New-PrecompiledPart $first "$out\part" ($flags + '/Od'))
  foreach ($fault in @(@{ Name = '' }) + $Faults) {
    $exe = 'captured_materials.exe'
    $own = @('/O2')
    if ($fault.Name) {
      $file = if ($fault.File) { $fault.File } else { 'rt_core.hpp' }
      $header = [IO.File]::ReadAllText((Join-Path $twattila $file)).Replace("`r`n", "`n")
      $edits = @(if ($fault.Edits) { $fault.Edits } else { , @($fault.From, $fault.To) })  # without @() a single pair comes out as its two texts
      foreach ($edit in $edits) {
        if (([regex]::Matches($header, [regex]::Escape($edit[0]))).Count -ne 1) { throw "$file has no single '$($edit[0])'" }
        $header = $header.Replace($edit[0], $edit[1])
      }
      $changed = Join-Path $out "$($fault.Name).hpp"
      [IO.File]::WriteAllText($changed, $header)
      $exe = "captured_materials_$($fault.Name).exe"
      $own = @('/Od') + $part + (Get-OverlayWords (Join-Path $twattila $file) $changed)
    }
    $ErrorActionPreference = 'Continue'
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' @flags @own "$PSScriptRoot\tests.cpp" "/Fo:$exe.obj" "/Fe:$exe" /link /OPT:REF /OPT:ICF "$root\external\Detours\lib.X64\detours.lib" user32.lib advapi32.lib d3d11.lib d3d12.lib dxgi.lib d3dcompiler.lib dxguid.lib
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
  & "$out\captured_materials.exe" 'recording' $GameShaders  # a process of its own
  if ($LASTEXITCODE -ne 0) { $bad += "the tree's while a recording is made (exit $LASTEXITCODE)" }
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
