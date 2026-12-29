# A placed draw's material at a ray's hit, end to end (tests.cpp has the cells, the bars and the planted faults), over the real bridge with
# the real helper. amd64, on the card. -Step build: the add-on's shaders and the exe (the build queue's part). -Helper: the folder of a
# built recorder helper (dlaa_helper\build.ps1 with RENODX_TW_RECORDER_BUILD), copied beside the test with the Agility SDK (-Agility: the folder of its
# D3D12Core.dll): without it the helper has DXR 1.1 and bakes no micromap (cell fade). -Step run -Cells: names,
# comma-separated ("draws half": with the planted fault, which must fail), under the ticket the caller holds.
# -Step build asks fade_index.py first: every kernel's place in the masks of what the game fades (cell fade sees one kernel's alone).
# Faults in the product's code: $Faults in the add-on's headers, each an exe of its own, placed_materials_<name>.exe (-Step build), from a copy of the
# header with it there (<name>.hpp), over what they all read, compiled once;
# $HelperFaults in the helper: -Step plant -Fault <name> -OutDir <folder> writes a source tree with it there, to be built with that tree's
# dlaa_helper\build.ps1 as a recorder helper. Each with its cells and the exit code it must end with.
# -Step build -Fault none: the exe without a fault alone, all that a recording's cells need (takes.hpp has their lines: record, play, resident).
param([ValidateSet('build', 'plant', 'run')][string]$Step = 'run', [Parameter(Mandatory)][string]$OutDir, [string]$Helper = '', [string]$Fault = '', [string]$Agility = '',
      [string]$GameShaders = 'D:\Dev\renodx\bin\cmd_Decompiler-1.3.16\dump_shader_twattila_pack\cso',
      [string]$Cells = 'layers,layers_refused,layers_room,layers turned,layers piece,layers order,layers constants,layers values,layers garbage,decoded,decoded_dxr11,second,clean_mask,counted,ground,shroud,rock,curved,fade,added,moving,moving_whole,draws,draws half,kept,kept ring,kept half,kept gone,grow,debug,refused,refused late,refused_first,refused_rays,refused_growth,refused_reset,refused_room,refused_room_growth,refused_steps,told,told_failed,row_off,again,again_late,ahead,battles_full,battles_room')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot '..\tw_changed_text.ps1')
. (Join-Path $PSScriptRoot '..\tw_precompiled.ps1')
$root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$out = [IO.Path]::GetFullPath($OutDir)
if ($Agility -eq '') { $Agility = Join-Path $root 'build\downloads\agility\1.621.0\extracted\build\native\bin\x64' }
$twattila = Join-Path $root 'src\games\twattila'
$Faults = @(
  # A mip's page gets the texels of the next finer one, on both of the pages' routes.
  @{ Name = 'mip'; Cells = 'draws'; Exit = 1; File = 'hit_texture_pages.hpp'; Edits = @(
      @('D3D11CalcSubresource(from.base_mip + mip, from.first_layer + texture.layer, desc.MipLevels), (whole ? nullptr : &box));',
        'D3D11CalcSubresource(from.base_mip + mip - (mip > 0 && texture.define.id >= FIRST_ID ? 1u : 0u), from.first_layer + texture.layer, desc.MipLevels), &box);'),
      @('{part[0], part[1], mip, texture.layer,', '{part[0], part[1], mip - (mip > 0 && texture.define.id >= FIRST_ID ? 1u : 0u), texture.layer,')) },
  # A texture without a page is said to be an empty slot, and the other way round.
  @{ Name = 'no_page'; Cells = 'draws'; Exit = 1; File = 'rt_material_table.hpp'; Edits = @(, @('record.textures[index] = PackMaterialTexture(id != HIT_TEXTURE_NONE ? id : MATERIAL_TEXTURE_NUMBER,', 'record.textures[index] = PackMaterialTexture(id,')) },
  # The grass' fade is written where it is not the game's alone: the word of the frame before stays.
  # A frame without a placed draw says that the row is off.
  @{ Name = 'row_silent'; Cells = 'draws'; Exit = 1; File = 'rt_material_table.hpp'; Edits = @(, @('if (surfaces_.empty() && moving_surfaces_.empty()) return {.values_generation = values_generation_, .ground = ground_};', 'if (surfaces_.empty() && moving_surfaces_.empty()) return {};')) },
  @{ Name = 'fade_kept'; Cells = 'draws'; Exit = 1; File = 'rt_material_table.hpp'; Edits = @(, @('native->UpdateSubresource(constants_.Get(), 0, &BYTES, own.data(), 0, 0);', 'if (own[0] != 0.f) native->UpdateSubresource(constants_.Get(), 0, &BYTES, own.data(), 0, 0);')) },
  # Light Through Leaves at the grass' fade's place, and that one at its.
  @{ Name = 'leaf_place'; Cells = 'draws'; Exit = 1; File = 'rt_material_table.hpp'; Edits = @(, @('{grass_fade.load(std::memory_order_relaxed), leaf_light.load(std::memory_order_relaxed)}', '{leaf_light.load(std::memory_order_relaxed), grass_fade.load(std::memory_order_relaxed)}')) },
  # The join's own number of the sea bed's texture stands, not the bed's own draw's.
  @{ Name = 'sea_join'; Cells = 'ground'; Exit = 1; File = 'rt_material_table.hpp'; Edits = @(, @('native->CopySubresourceRegion(constants_.Get(), 0, SEA_PLACE, 0, 0, sea, 0, &BOX);', '')) },
  # The fog of war's map crosses as its colour channels, which are 0, not as its alpha; its constants stay with the add-on.
  @{ Name = 'shroud_alpha'; Cells = 'ground'; Exit = 1; File = 'hit_texture_pages.hpp'; Edits = @(@('if (route_ == ROUTE_BYTES && format != DXGI_FORMAT_A8_UNORM) {', 'if (route_ == ROUTE_BYTES) {'),
      @('(format == DXGI_FORMAT_A8_UNORM ? 2u : 0u)', '0u')) },
  @{ Name = 'shroud_constants'; Cells = 'ground'; Exit = 1; File = 'rt_material_table.hpp'; Edits = @(, @('      if (box.right != 0) {', '      if (box.right != 0 && index != 7) {')) },
  # A rock's material draw fills a depth draw with as many instances alone.
  @{ Name = 'rock_split'; Cells = 'rock'; Exit = 1; File = 'rt_material_table.hpp'; Edits = @(, @("      rock = rocks_.begin();`n", '')) },
  @{ Name = 'empty_slot'; Cells = 'draws'; Exit = 1; File = 'rt_material_table.hpp'; Edits = @(, @('if (floor && slot == NO_SLOT) {', 'if (slot != NO_SLOT) {')) }
)
$HelperFaults = @(
  # Wiring: a placed draw has the surface of the first one of its mesh's record in the request.
  @{ Name = 'record'; Cells = 'draws'; Exit = 1; File = 'dlaa_helper\rt_hit_material_data.hpp'; Edits = @(, @('    return ring_first_ + number - 1;',
      "    static std::map<std::pair<uint32_t, uint32_t>, uint32_t> first;`n    return ring_first_ + first.try_emplace({requests_, record}, number).first->second - 1;")) },
  # The textures' level is the render size's alone, without the upscaler's term.
  @{ Name = 'level'; Cells = 'draws'; Exit = 1; File = 'dlaa_helper\rt_d3d12.hpp'; Edits = @(, @('std::max(shared.output_width, shared.rt_width)', 'shared.rt_width')) },
  # An sRGB texture is read as a linear one.
  @{ Name = 'linear'; Cells = 'draws'; Exit = 1; File = 'dlaa_helper\rt_hit_textures.hpp'; Edits = @(
      @('texture.view = (view == DXGI_FORMAT_A8_UNORM ? DXGI_FORMAT_R8_UNORM : view);',
        'texture.view = (view == DXGI_FORMAT_A8_UNORM ? DXGI_FORMAT_R8_UNORM : view == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB ? DXGI_FORMAT_R8G8B8A8_UNORM : view);'),
      @('(hit_textures::IsSrgb(view) ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM)', 'DXGI_FORMAT_R8G8B8A8_UNORM')) },
  # A trace whose materials were refused still finds the entries of before.
  @{ Name = 'entries_left'; Cells = 'refused,refused_first'; Exit = 1; File = 'dlaa_helper\rt_d3d12.hpp'; Edits = @(, @("      hit_materials_.NoEntries(slot_index);`n", '')) },
  # The new scene asks for the materials again, which cost the last one its memory: the traces fail one after the other (the test's setup ends it).
  @{ Name = 'asks_again'; Cells = 'refused_rays'; Exit = 3; File = 'dlaa_helper\main.cpp'; Edits = @(, @("      made->LeaveOutHitMaterials();`n", '')) },
  # A path's hit: every map read one role on.
  # The rays' builds are picked by what the scene holds, not by the row: a recording's play with RENODX_TW_TEST_PLACE_MATERIALS=1 must differ.
  @{ Name = 'row_off'; Cells = 'play'; Exit = 1; File = 'dlaa_helper\rt_d3d12.hpp'; Edits = @(, @('return materials_on_ && hit_materials_.Made();', 'return hit_materials_.Made();')) },
  @{ Name = 'roles'; Cells = 'decoded'; Exit = 1; File = 'dlaa_helper\rt_material_hits.hlsli'; Edits = @(, @('return MaterialTexture(hit_materials[material].textures[map], slice);',
      'return MaterialTexture(hit_materials[material].textures[(map + 1u) % MATERIAL_MAPS], slice);')) },
  # A leaf as thick as the alpha that cuts it, with the fire, the pattern and the fade in it.
  @{ Name = 'opacity'; Cells = 'decoded'; Exit = 1; File = 'dlaa_helper\rt_material_hits.hlsli'; Edits = @(, @('result.opacity = decoded.opacity;', 'result.opacity = decoded.alpha;')) },
  # A leaf's thickness read one pixel wide, not 16; at the path's own cone there, not at the last ray's length.
  @{ Name = 'leaf_width'; Cells = 'decoded'; Exit = 1; File = 'dlaa_helper\rt_material_hits.hlsli'; Edits = @(, @('MaterialUnitLevel(16.f * CameraCone().angle * ray_length,', 'MaterialUnitLevel(CameraCone().angle * ray_length,')) },
  @{ Name = 'leaf_reach'; Cells = 'decoded'; Exit = 1; File = 'dlaa_helper\rt_material_hits.hlsli'; Edits = @(, @('MaterialUnitLevel(16.f * CameraCone().angle * ray_length,', 'MaterialUnitLevel(16.f * cone_width,')) },
  # Every texture read with wrap; with U's mode for V and V's for U: in the builds with a sampler heap and in those without.
  @{ Name = 'address'; Cells = 'decoded,decoded_dxr11'; Exit = 1; File = 'dlaa_helper\rt_material_hits.hlsli'; Edits = @(@('NonUniformResourceIndex(MaterialSampler(word))', '0u'),
      @('const uint2 address = uint2(word >> MATERIAL_ADDRESS_SHIFT, word >> (MATERIAL_ADDRESS_SHIFT + 2u)) & 3u;', 'const uint2 address = 0u;')) },
  @{ Name = 'address_axes'; Cells = 'decoded,decoded_dxr11'; Exit = 1; File = 'dlaa_helper\rt_material_hits.hlsli'; Edits = @(
      @('NonUniformResourceIndex(MaterialSampler(word))', 'NonUniformResourceIndex((MaterialSampler(word) >> 2u) | ((MaterialSampler(word) & 3u) << 2u))'),
      @('const uint2 address = uint2(word >> MATERIAL_ADDRESS_SHIFT, word >> (MATERIAL_ADDRESS_SHIFT + 2u)) & 3u;', 'const uint2 address = uint2(word >> (MATERIAL_ADDRESS_SHIFT + 2u), word >> MATERIAL_ADDRESS_SHIFT) & 3u;')) },
  # Wiring: the second and third corners' words the other way round.
  @{ Name = 'corners'; Cells = 'decoded'; Exit = 1; File = 'dlaa_helper\rt_material_hits.hlsli'; Edits = @(, @('float3(1.f - barycentrics.x - barycentrics.y, barycentrics), place);',
      'float3(1.f - barycentrics.x - barycentrics.y, barycentrics.yx), place);')) },
  # Wiring: a placed copy's corners' vectors stay as the mesh keeps them. Its line says how many of the turned second copies are wrong, the first ones stay right.
  # The matrix comes from a value dxc cannot know: of a constant one it makes an i96, which its own validator refuses (1.9.2609, seven kernels with micromaps: the first pass, the paths, the reflections).
  @{ Name = 'placement'; Cells = 'decoded'; Exit = 1; File = 'dlaa_helper\rt_material_hits.hlsli'; Edits = @(, @('  HIT_CORNER_WORDS(words, i, corners, entry, object_to_world)',
      "  const float one = (object_to_world[0].x > 1e30f ? 2.f : 1.f);`n  HIT_CORNER_WORDS(words, i, corners, entry, float3x3(one, one - 1.f, one - 1.f, one - 1.f, one, one - 1.f, one - 1.f, one - 1.f, one))")) },
  # The second colour map: its level is left out; its read is not counted, so the card keeps what the colour map's coarser level asks for.
  @{ Name = 'second_level'; Cells = 'second'; Exit = 1; File = 'dlaa_helper\rt_material_hits.hlsli'; Edits = @(, @('if ((form & (MATERIAL_TILED_DIRT | MATERIAL_SECOND_COLOUR)) != 0u) hit.second_level', 'if ((form & MATERIAL_TILED_DIRT) != 0u) hit.second_level')) },
  @{ Name = 'second_count'; Cells = 'second'; Exit = 1; File = 'dlaa_helper\rt_material_hits.hlsli'; Edits = @(, @(' || map == MATERIAL_MAP_SECOND_COLOUR || map == MATERIAL_MAP_ALPHA_MASK || map == MATERIAL_MAP_DECAL_NORMALS) CountHitTexture(id, unit_level);',
      ' || map == MATERIAL_MAP_ALPHA_MASK || map == MATERIAL_MAP_DECAL_NORMALS) CountHitTexture(id, unit_level);')) },
  # The same two of tiled dirt's clean mask.
  @{ Name = 'clean_level'; Cells = 'clean_mask'; Exit = 1; File = 'dlaa_helper\rt_material_hits.hlsli'; Edits = @(, @('if ((form & (MATERIAL_TILED_DIRT | MATERIAL_SECOND_COLOUR)) != 0u) hit.second_level', 'if ((form & MATERIAL_SECOND_COLOUR) != 0u) hit.second_level')) },
  @{ Name = 'clean_count'; Cells = 'clean_mask'; Exit = 1; File = 'dlaa_helper\rt_material_hits.hlsli'; Edits = @(, @(' || map == MATERIAL_MAP_ALPHA_MASK || map == MATERIAL_MAP_DECAL_NORMALS) CountHitTexture(id, unit_level);',
      ' || map == MATERIAL_MAP_DECAL_NORMALS) CountHitTexture(id, unit_level);')) },
  # The colour map's read is not counted; a decal's slice counts the array's first one.
  @{ Name = 'not_counted'; Cells = 'counted'; Exit = 1; File = 'dlaa_helper\rt_material_hits.hlsli'; Edits = @(, @('  if (IS_HIT_TEXTURE(colour_id)) CountHitTexture(colour_id, hit.level);', '')) },
  @{ Name = 'slice'; Cells = 'counted'; Exit = 1; File = 'dlaa_helper\rt_material_hits.hlsli'; Edits = @(, @('MATERIAL_MAP_DECAL_NORMALS) CountHitTexture(id, unit_level);',
      'MATERIAL_MAP_DECAL_NORMALS) CountHitTexture(Texture(map, 0.f), unit_level);')) },
  # The sea's bed read as ground; the game's constants a register on; the maps a place on; the sums kept when a frame has no levels.
  @{ Name = 'sea_as_ground'; Cells = 'ground'; Exit = 1; File = 'dlaa_helper\rt_material_hits.hlsli'; Edits = @(, @('if (on_ground && (record_flags & RECORD_SEA_FLOOR) != 0u) {', 'if (false) {')) },
  @{ Name = 'ground_constants'; Cells = 'ground'; Exit = 1; File = 'dlaa_helper\rt_material_hits.hlsli'; Edits = @(, @('  uint first = GROUND_CONSTANTS;', '  uint first = GROUND_CONSTANTS + 1u;')) },
  @{ Name = 'ground_maps'; Cells = 'ground'; Exit = 1; File = 'dlaa_helper\rt_material_hits.hlsli'; Edits = @(, @('[map & 3u]; }', '[(map + 1u) & 3u]; }')) },
  @{ Name = 'ground_kept'; Cells = 'ground'; Exit = 1; File = 'dlaa_helper\rt_hit_material_data.hpp'; Edits = @(, @('const uint32_t wanted = shared.rt_ground_size != 0 ? shared.rt_ground_generation : 0u;', 'const uint32_t wanted = shared.rt_ground_generation;')) },
  # The sea bed's layer without "times 4" (also against the game's own shader); the mip without the slope's share, without the textures' bias; the
  # maps' mips are not asked for; the bits of how a mask is read stand in a word without one, where they are the ground's marks.
  @{ Name = 'sea_slice'; Cells = 'ground'; Exit = 1; File = 'dlaa_helper\rt_terrain_join.hlsli'; Edits = @(, @('float slice = (index.x * 4.f) + index.y;', 'float slice = index.x + index.y;')) },
  @{ Name = 'ground_slope'; Cells = 'ground'; Exit = 1; File = 'dlaa_helper\rt_material_hits.hlsli'; Edits = @(, @('sqrt(abs(surface_point.face_normal.y) / max(', 'sqrt(1.f / max(')) },
  @{ Name = 'ground_bias'; Cells = 'ground'; Exit = 1; File = 'dlaa_helper\rt_material_hits.hlsli'; Edits = @(, @('abs(cone_width) * exp2(bias) * sqrt(', 'abs(cone_width) * sqrt(')) },
  @{ Name = 'ground_mips'; Cells = 'ground'; Exit = 1; File = 'dlaa_helper\rt_hit_textures.hpp'; Edits = @(, @('if (texture.every_mip && record.inScene) {', 'if (false) {')) },
  @{ Name = 'record_word'; Cells = 'ground'; Exit = 1; File = 'dlaa_helper\rt_d3d12.hpp'; Edits = @(, @('const uint32_t read = (record_flags & RECORD_MASKED) != 0 ? (mask >> 16) & RECORD_MASK_BITS : 0u;', 'const uint32_t read = (mask >> 16) & RECORD_MASK_BITS;')) },
  # The fog of war: its map without the inset; read with wrap; on things in a frame without the game's join, by the numbers of an older one; a second time
  # on a colour out of the picture, which has it.
  @{ Name = 'shroud_inset'; Cells = 'ground'; Exit = 1; File = 'dlaa_helper\rt_shroud.hlsli'; Edits = @(, @('return uv * (1.f - 2.f * shroud.inset) + shroud.inset;', 'return uv;')) },
  @{ Name = 'shroud_wrap'; Cells = 'ground'; Exit = 1; File = 'dlaa_helper\rt_material_hits.hlsli'; Edits = @(, @('.SampleLevel(mask_clamp, uv, 0.f).x', '.SampleLevel(alpha_sampler, uv, 0.f).x')) },
  @{ Name = 'shroud_no_join'; Cells = 'shroud'; Exit = 1; File = 'dlaa_helper\rt_material_hits.hlsli'; Edits = @(, @('(form & MATERIAL_SHROUD) != 0u && ground.x != 0u && has_own_colour', '(form & MATERIAL_SHROUD) != 0u && has_own_colour')) },
  @{ Name = 'shroud_twice'; Cells = 'shroud'; Exit = 1; File = 'dlaa_helper\rt_material_hits.hlsli'; Edits = @(, @('ground.x != 0u && has_own_colour', 'ground.x != 0u')) },
  # A rock's blend word does not come along: it hides the ground's sums; its normal takes the weight, which the game's writer leaves out.
  @{ Name = 'rock_blends'; Cells = 'rock'; Exit = 1; File = 'dlaa_helper\rt_material_draws.hlsl'; Edits = @(, @('surface.rock_blends = job.rock_blends;', 'surface.rock_blends = 0u;')) },
  @{ Name = 'rock_normal'; Cells = 'rock'; Exit = 1; File = 'dlaa_helper\rt_material_hits.hlsli'; Edits = @(, @('rock.normal = float4(decoded.normal, weight);', 'rock.normal = float4(weight * decoded.normal, weight);')) },
  # A rock without a material draw is no ground.
  @{ Name = 'rock_bare'; Cells = 'rock'; Exit = 1; File = 'dlaa_helper\rt_material_hits.hlsli'; Edits = @(, @('const bool ground_alone = on_ground || bare_rock;', 'const bool ground_alone = on_ground;')) },
  # The front of a bare rock is its upper side, as the ground's: an overhang gets the map's normal upside down.
  @{ Name = 'rock_front'; Cells = 'rock'; Exit = 1; File = 'dlaa_helper\rt_material_hits.hlsli'; Edits = @(, @('(on_ground && surface_point.face_normal.y < 0.f)', '(surface_point.face_normal.y < 0.f)')) },
  # Which side of a campaign tree is its front is asked with the normal as the mesh has it.
  @{ Name = 'tree_front'; Cells = 'curved'; Exit = 1; File = 'dlaa_helper\rt_material_hits.hlsli'; Edits = @(, @('PlacedNormal(words_kind, entry, hit.normal), decoded.normal', 'hit.normal, decoded.normal')) },
  # What is left of a fading thing: the fade itself, not the pattern's share; it stays opaque (wiring); a number for each thing that a ray meets; the
  # words of its draw's first placement (wiring); one that is not drawn is whole again; its mask is asked without the fade;
  # its micromaps stay on (wiring).
  @{ Name = 'fade_share'; Cells = 'fade'; Exit = 1; File = 'dlaa_helper\rt_place.cs_6_5.hlsl'; Edits = @(, @('return float(kept) / float(PATTERN_SIDE * PATTERN_SIDE);', 'return fade;')) },
  @{ Name = 'fade_opaque'; Cells = 'fade'; Exit = 1; File = 'dlaa_helper\rt_place.cs_6_5.hlsl'; Edits = @(, @('flags = (flags & ~INSTANCE_FORCE_OPAQUE) | INSTANCE_FORCE_NON_OPAQUE;', '')) },
  @{ Name = 'fade_face'; Cells = 'fade'; Exit = 1; File = 'dlaa_helper\rt_scene.hlsli'; Edits = @(, @('if (FadeNumber() >= share) return false;',
      'if (Random(uint4(fade_pixel, record_index, DIM_FADE)) >= share) return false;')) },
  # Which pixels: the second half of the 64 frames has the first half's masks; the masks stand still from one cycle of 64 frames to the next (wiring).
  @{ Name = 'fade_turn'; Cells = 'fade'; Exit = 1; File = 'dlaa_helper\rt_scene.hlsli'; Edits = @(, @('(((frame & 32u) != 0u) ? masks.y : masks.x)', 'masks.x')) },
  @{ Name = 'fade_cycle'; Cells = 'fade'; Exit = 1; File = 'dlaa_helper\rt_scene.hlsli'; Edits = @(, @('float(frame / 64u + 1033u)', 'float(1033u)')) },
  @{ Name = 'fade_instance'; Cells = 'fade'; Exit = 1; File = 'dlaa_helper\rt_place.cs_6_5.hlsl'; Edits = @(, @('asfloat(hit_instance_values[(drawn_values + drawn_place) * 4u]);', 'asfloat(hit_instance_values[drawn_values * 4u]);')) },
  @{ Name = 'fade_lost'; Cells = 'fade'; Exit = 1; File = 'dlaa_helper\rt_place.cs_6_5.hlsl'; Edits = @(, @('  uint drawn = before.y;', '  uint drawn = before.y & ~FADE_MARK;')) },
  @{ Name = 'fade_mask'; Cells = 'fade'; Exit = 1; File = 'dlaa_helper\rt_scene.hlsli'; Edits = @(, @('value * share >= cutoff)', 'value >= cutoff)')) },
  @{ Name = 'fade_omms'; Cells = 'fade'; Exit = 1; File = 'dlaa_helper\rt_place.cs_6_5.hlsl'; Edits = @(, @('flags |= INSTANCE_DISABLE_OMMS;', '')) },
  # Values that come later. Wiring: only a request with a capture brings them; they are taken a triangle behind the place that the request names. Formula: those
  # of a mesh of another size are taken. (An added mesh among the built ones, whose build rows would then be others': tw_materials_wait's lines.py.)
  @{ Name = 'added_alone'; Cells = 'added'; Exit = 1; File = 'dlaa_helper\rt_d3d12.hpp'; Edits = @(, @('if (brings_materials && version >= dlaa_bridge::ADDED_CORNERS_VERSION) {', 'if (brings_materials && capture_count != 0) {')) },
  @{ Name = 'added_place'; Cells = 'added'; Exit = 1; File = 'dlaa_helper\rt_d3d12.hpp'; Edits = @(, @('corner_copies.push_back({added.first_corner, found->second.normal_offset', 'corner_copies.push_back({added.first_corner + 3, found->second.normal_offset')) },
  @{ Name = 'added_size'; Cells = 'added'; Exit = 1; File = 'dlaa_helper\rt_d3d12.hpp'; Edits = @(, @('|| !found->second.placed || found->second.triangles != added.triangles', '|| !found->second.placed')) },
  # What moves. Formula: the hit's triangle is its number in the BLAS' piece, not from the draw's first corner on; every hit has the draw's first
  # instance. Wiring: the scene data reads the surfaces before this request's are written; the clusters' records have no word, or what is no cluster's
  # has none; an instance has the rows of the one before it; the frame's values stand where they stood before the moving draws' registers; the values
  # from the first corner of the frame on.
  @{ Name = 'moving_triangle'; Cells = 'moving'; Exit = 1; File = 'dlaa_helper\rt_material_hits.hlsli'; Edits = @(, @("const uint corner = (SCENE_FIRST_PLACE(record_index) & CORNER_IN_PIECE) - (surface.first_vertex & CORNER_IN_PIECE)`n                        + drawn * 3u;", 'const uint corner = primitive * 3u;')) },
  @{ Name = 'moving_instance'; Cells = 'moving'; Exit = 1; File = 'dlaa_helper\rt_material_hits.hlsli'; Edits = @(, @('entry = SCENE_MOVING_ENTRY(word.y + corner / max(surface.instance_corners, 1u));', 'entry = SCENE_MOVING_ENTRY(word.y);')) },
  @{ Name = 'moving_order'; Cells = 'moving'; Exit = 1; File = 'dlaa_helper\rt_d3d12.hpp'; Edits = @(
      @("        write_surfaces(true);`n", ''),
      @("      if (has_moving) {`n        hit_materials_.WordsWritten(list, false);`n", "      if (has_moving) {`n        hit_materials_.WordsWritten(list, false);`n        write_surfaces(true);`n        list->SetComputeRootShaderResourceView(ROOT_CAPTURE_TABLE, slot->table->GetGPUVirtualAddress());`n        list->SetComputeRootUnorderedAccessView(ROOT_SCRATCH, position_pool_->GetGPUVirtualAddress());`n")) },
  @{ Name = 'moving_records'; Cells = 'moving'; Exit = 1; File = 'dlaa_helper\rt_d3d12.hpp'; Edits = @(, @("            cluster_words[cluster_count - compact_clusters] = word;`n", "            cluster_words[cluster_count - compact_clusters] = {word[0], 0u};`n")) },
  @{ Name = 'moving_record'; Cells = 'moving_whole'; Exit = 1; File = 'dlaa_helper\rt_scene_data.cs_6_5.hlsl'; Edits = @(, @('if (local == 0u) hit_words_written[placement.x] = uint2(surface, capture.w);', 'if (local == 0u) hit_words_written[placement.x] = uint2(surface, 0u);')) },
  @{ Name = 'moving_rows'; Cells = 'moving'; Exit = 1; File = 'dlaa_helper\rt_scene_data.cs_6_5.hlsl'; Edits = @(, @('((drawn.y & ~RT_ROWS_IN_PIECE) + (instance * 4u)) * 16u', '((drawn.y & ~RT_ROWS_IN_PIECE) + (max(instance, 1u) * 4u - 4u)) * 16u')) },
  # The corners of the next draw taken for the rows of an instance that has none.
  # A layer's draw without rows reads some all the same, as before 12-30: here the buffer's first ones, for at the place that NO_ROWS names the read stops
  # the card (never plant that).
  @{ Name = 'layer_rows'; Cells = 'layers_still'; Exit = 1; File = 'dlaa_helper\rt_scene_data.cs_6_5.hlsl'; Edits = @(
      @('MATERIAL_LAYOUT_RIGID && drawn.y != NO_ROWS) {', 'MATERIAL_LAYOUT_RIGID) {'),
      @('const uint rows = ((drawn.y & ~RT_ROWS_IN_PIECE) +', 'const uint rows = ((drawn.y == NO_ROWS ? 0u : drawn.y & ~RT_ROWS_IN_PIECE) +')) },
  @{ Name = 'moving_rows_all'; Cells = 'moving'; Exit = 1; File = 'dlaa_helper\rt_scene_data.cs_6_5.hlsl'; Edits = @(@('[branch] if (hit_surfaces[surface].layout == MATERIAL_LAYOUT_RIGID && drawn.y != NO_ROWS) {', 'if (drawn.y != NO_ROWS) {'),
      @('((drawn.y & ~RT_ROWS_IN_PIECE) + (instance * 4u)) * 16u', '((hit_surfaces[surface].layout == MATERIAL_LAYOUT_RIGID ? drawn.y & ~RT_ROWS_IN_PIECE : capture.x + capture.y) + (instance * 4u)) * 16u')) },
  @{ Name = 'moving_frame'; Cells = 'moving'; Exit = 1; File = 'dlaa_helper\rt_hit_material_data.hpp'; Edits = @(, @('shared_[2].Get(), dlaa_bridge::RT_FRAME_CONSTANTS_FIRST, sizeof(Frame::values));', 'shared_[2].Get(), uint64_t{dlaa_bridge::RT_SURFACES} * dlaa_bridge::RT_SURFACE_CONSTANT_BYTES, sizeof(Frame::values));')) },
  @{ Name = 'moving_value'; Cells = 'moving'; Exit = 1; File = 'dlaa_helper\rt_material_draws.hlsl'; Edits = @(, @('surface.first_value = job.first_value;', 'surface.first_value = 0u;')) },
  # A cluster's corners stand as if every one before it were full: right for a capture that tells no things, wrong for one that does.
  @{ Name = 'moving_things'; Cells = 'moving'; Exit = 1; File = 'dlaa_helper\rt_d3d12.hpp'; Edits = @(, @('corner_places[cluster_count - compact_clusters] = {own_place + first_vertex + (first * 3), CORNERS_IN_ORDER_CUT};',
      'corner_places[cluster_count - compact_clusters] = {own_place + first_vertex + (std::min((cluster_count - source_clusters) * CLUSTER_TRIANGLES, unit_triangles - 1) * 3), CORNERS_IN_ORDER_CUT};')) },
  # More of the materials is asked for only where a heap is lacking at once, not with the one that comes ahead: never, in small steps; or with the 896 MB
  # of the first ones, not with 512.
  @{ Name = 'steps_unasked'; Cells = 'refused_steps'; Exit = 1; File = 'dlaa_helper\rt_d3d12.hpp'; Edits = @(, @('const uint32_t heaps = (tiles != 0 ? PoolHeapsFor(tiles + POOL_HEAP_TILES) : 0u);', 'const uint32_t heaps = (tiles != 0 ? PoolHeapsFor(tiles) : 0u);')) },
  @{ Name = 'steps_896'; Cells = 'refused_steps'; Exit = 1; File = 'dlaa_helper\rt_d3d12.hpp'; Edits = @(, @('paths_room_ + VIDEO_ROOM_KEPT : VIDEO_ROOM_FLOOR);', 'paths_room_ + VIDEO_ROOM_KEPT : VIDEO_ROOM_KEPT);')) },
  # A failed trace's frame is not said to the add-on; the helper keeps the add-on's buffers open for a request without materials.
  @{ Name = 'failed_untold'; Cells = 'told_failed'; Exit = 1; File = 'dlaa_helper\main.cpp'; Edits = @(@('      publish(*work.shared);', '      if (ran) publish(*work.shared);'), @('        publish(*shared);', '        if (evaluated) publish(*shared);')) },
  @{ Name = 'held_open'; Cells = 'row_off'; Exit = 1; File = 'dlaa_helper\rt_d3d12.hpp'; Edits = @(, @('hit_materials_.CloseShared([this] { return WaitFor(own_value_); });', '')) },
  # Refused in one battle, asked for again in the next: new buffers for the corners, whose tiles stay with the old ones; the add-on's first traces do not know
  # yet, so what they build can not fade; what the old battle's last trace lacked is refused in the new one's first.
  @{ Name = 'again_corners'; Cells = 'again'; Exit = 1; File = 'dlaa_helper\rt_d3d12.hpp'; Edits = @(, @("      if (!material_corners_) {`n", "      {`n")) },
  @{ Name = 'again_solid'; Cells = 'again'; Exit = 1; File = 'dlaa_helper\rt_d3d12.hpp'; Edits = @(, @("        hit_materials_asked_again_ = true;`n", '')) },
  @{ Name = 'again_order'; Cells = 'again_late'; Exit = 1; File = 'dlaa_helper\rt_d3d12.hpp'; Edits = @(@("      if (std::exchange(material_pools_refused_, false) && hit_materials_.Made()) {`n        RefuseHitMaterials(`"no memory for their pools`");`n      }`n      if (!hit_materials_left_out_", '      if (!hit_materials_left_out_'),
      @("        hit_materials_asked_again_ = true;`n      }`n", "        hit_materials_asked_again_ = true;`n      }`n      if (std::exchange(material_pools_refused_, false) && hit_materials_.Made()) {`n        RefuseHitMaterials(`"no memory for their pools`");`n      }`n")) },
  # The builds whose hits read the materials are not made at the start.
  @{ Name = 'ahead_left_out'; Cells = 'ahead'; Exit = 1; File = 'dlaa_helper\rt_d3d12.hpp'; Edits = @(, @('made_ahead_.push_back({.code = materials});', '')) },
  # The add-on is never told that they are out; the word stays through a new battle; a new battle asks again for what a failed request left out.
  @{ Name = 'out_untold'; Cells = 'refused,refused_room'; Exit = 1; File = 'dlaa_helper\rt_d3d12.hpp'; Edits = @(, @('return !hit_materials_refused_ && !material_pools_refused_ && !materials_wait_.Waits();', 'return !material_pools_refused_ && !materials_wait_.Waits();')) },
  @{ Name = 'out_for_good'; Cells = 'refused,refused_room'; Exit = 1; File = 'dlaa_helper\rt_d3d12.hpp'; Edits = @(, @('if (!hit_materials_left_out_ && std::exchange(hit_materials_refused_, false)) {', 'if (false) {')) },
  @{ Name = 'left_out_again'; Cells = 'refused_rays'; Exit = 1; File = 'dlaa_helper\rt_d3d12.hpp'; Edits = @(, @('if (!hit_materials_left_out_ && std::exchange(hit_materials_refused_, false)) {', 'if (std::exchange(hit_materials_refused_, false)) {')) },
  # A recording's play (takes.hpp), one helper for all: RENODX_TW_TEST_TAKE_FAULT names the one that is there, 0 none. Read into the state: 1 not
  # the corners, 2 not the last trace's entries, 3 not where the blends of textures stand, 6 not which mesh has corners' values, 7 nor which was
  # built to leave its micromaps out. 4 one slice of the ground's levels empty, 5 the add-on's own handles kept, 8 the materials left out of a
  # resident's snapshot. That resident takes the rays' test switch and this one, which the product's refuses. The take `moving`: read into the play,
  # 10 one placed draw too few before what moves, 11 the four buffers' handles closed after the load (the play must fail, exit code 3); set while it
  # is recorded, 9 the moving corners' values of its first frame alone, 12 not the corners that came to a mesh later.
  @{ Name = 'take'; Cells = 'take_play,take_resident'; Exit = 1; File = 'dlaa_helper\rt_d3d12.hpp'; Edits = @(
      @('  static constexpr uint32_t MESH_CORNER_VALUES = 512;  // Mesh::has_corner_values',
        "  static constexpr uint32_t MESH_CORNER_VALUES = 512;`n  static int TakeFault() {`n    std::array<wchar_t, 8> text = {};`n    GetEnvironmentVariableW(L`"RENODX_TW_TEST_TAKE_FAULT`", text.data(), static_cast<DWORD>(text.size()));`n    return _wtoi(text.data());`n  }"),
      @('        if (found == resources.end()) continue;  // it held nothing',
        '        if (found == resources.end() || (TakeFault() == 1 && found->first == "material_corners") || (TakeFault() == 2 && found->first == "material_entries")) continue;'),
      @('        if (moving_end != 0) {', '        if (moving_end != 0 && (TakeFault() != 9 || recording_.requests == 1)) {'),
      @('        request.materials.placed = static_cast<uint32_t>(std::min<size_t>(block->rt_surface_count, request.materials.surfaces.size()));',
        '        request.materials.placed = static_cast<uint32_t>(std::min<size_t>(block->rt_surface_count - ((TakeFault() == 10 && block->rt_surface_count != 0) ? 1u : 0u), request.materials.surfaces.size()));'),
      @('      playback_.value_held[index].reset(opened.back());', "      if (TakeFault() == 11) continue;  // the load closes it`n      playback_.value_held[index].reset(opened.back());"),
      @('(brought && version >= dlaa_bridge::ADDED_CORNERS_VERSION) ?', '(brought && version >= dlaa_bridge::ADDED_CORNERS_VERSION && TakeFault() != 12) ?'),
      @('      materials_report = std::format("; hit materials: {} records',
        "      if (TakeFault() == 3) hit_materials_.Load({.material_count = kept.material_count, .material_generation = kept.material_generation});`n      materials_report = std::format(`"; hit materials: {} records"),
      @('playback_.materials && (record.flags & MESH_CORNER_VALUES) != 0', 'playback_.materials && (record.flags & MESH_CORNER_VALUES) != 0 && TakeFault() != 6'),
      @('.omms_off = (record.flags & MESH_OMMS_OFF) != 0};', '.omms_off = (record.flags & MESH_OMMS_OFF) != 0 && TakeFault() != 7};'),
      @('D3D12_RESOURCE_STATE_COMMON, bytes, &mask_uploads, why)) return false;',
        "D3D12_RESOURCE_STATE_COMMON, [&] {`n              static std::vector<uint8_t> planted;`n              planted.assign(bytes.begin(), bytes.end());`n              if (TakeFault() == 4 && sum == 0) std::fill(planted.end() - static_cast<std::ptrdiff_t>((planted.size() - sizeof(texture)) / texture.slices), planted.end(), uint8_t{0});`n              return std::span<const uint8_t>(planted);`n            }(), &mask_uploads, why)) return false;"),
      @('    block->rt_vertex_values = materials ? playback_.value_handles[0] : 0;', '    block->rt_vertex_values = !materials ? 0 : TakeFault() == 5 ? block->rt_vertex_values : playback_.value_handles[0];'),
      @('    for (SavedResource& history : MaterialHistories()) {', '    for (SavedResource& history : (TakeFault() == 8 ? std::array<SavedResource, 3>{} : MaterialHistories())) {'))
     And = @{ File = 'dlaa_helper\rt_serve.h'; Edits = @(, @('variable.starts_with("RENODX_TW_TEST_")) {',
      '(variable.starts_with("RENODX_TW_TEST_") && variable != "RENODX_TW_TEST_HIT_READ" && variable != "RENODX_TW_TEST_TAKE_FAULT")) {')) } },
  # After a reset the surfaces' count of before it goes on.
  @{ Name = 'count_kept'; Cells = 'refused_reset'; Exit = 1; File = 'dlaa_helper\main.cpp'; Edits = @(, @("          shared->rt_surface_count = 0;`n", '')) }
)
function Get-Planted($fault) {
  $text = [IO.File]::ReadAllText((Join-Path $twattila $fault.File)).Replace("`r`n", "`n")
  foreach ($edit in $fault.Edits) {
    if (([regex]::Matches($text, [regex]::Escape($edit[0]))).Count -ne 1) { throw "$($fault.File) has no single '$($edit[0])'" }
    $text = $text.Replace($edit[0], $edit[1])
  }
  $text
}
if ($Step -eq 'plant') {
  $planted = $HelperFaults | Where-Object { $_.Name -eq $Fault }
  if (-not $planted) { throw "no fault '$Fault' in the helper: $($HelperFaults.Name -join ', ')" }
  New-Item -ItemType Directory -Force -Path $out | Out-Null
  Copy-Item -Recurse -Force (Join-Path $root 'src') $out
  foreach ($file in @($planted; if ($planted.And) { $planted.And })) { [IO.File]::WriteAllText((Join-Path $out "src\games\twattila\$($file.File)"), (Get-Planted $file)) }
  exit 0
}
New-Item -ItemType Directory -Force -Path "$out\embed" | Out-Null
if ($Step -eq 'build') {
  $ErrorActionPreference = 'Continue'
  & python -I -B (Join-Path $PSScriptRoot 'fade_index.py') $root
  if ($LASTEXITCODE -ne 0) { throw 'fade_index.py failed' }
  Remove-Item "$out\embed\shaders.h" -ErrorAction SilentlyContinue
  foreach ($shader in @(@('hit_texture_decode', 'cs_5_0'), @('hit_texture_decode_array', 'cs_5_0'), @('hit_texture_hash', 'cs_5_0'), @('hit_texture_hash_unorm', 'cs_5_0'), @('rt_surface_constants', 'vs_4_0'))) {
    $name, $model = $shader
    & "$root\bin\fxc.exe" /nologo /T $model /E main /O3 /WX /Qstrip_reflect /Fh "$out\embed\$name.h" /Vn "__$name" "$root\src\games\twattila\$name.$model.hlsl" | Out-Null
    if ($LASTEXITCODE -ne 0) { throw "fxc failed: $name" }
    Add-Content -Encoding ascii "$out\embed\shaders.h" "#include `"./$name.h`""
  }
  $vs = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
  & (Join-Path $vs 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
  Set-Location -LiteralPath $out
  $flags = @('--target=x86_64-pc-windows-msvc', '/nologo', '/std:c++20', '/EHsc', '/MT', '/W3', '/bigobj', '/DNOMINMAX', '/DWIN32=1', '/DRT_LIGHT_LIST=1', '-Wno-missing-field-initializers') +
    @($root, $out, "$root\external\reshade", "$root\external\reshade\include", "$root\external\Detours\include", "$root\external\frozen\include", "$root\external\gtl\include" | ForEach-Object { '/I', $_ })
  # The part: what tests.cpp includes, without the two headers that $Faults change and hit_texture_writes.hpp, which reads one of them.
  $first = @('#define TWATTILA_HIT_MATERIALS') + ('test/no_dialogs.hpp', 'src/games/twattila/dlaa_bridge.hpp', 'src/games/twattila/dlaa_helper/rt_hit_read.hpp', 'src/games/twattila/kept_casters.hpp', 'src/games/twattila/rt_rock_key.hpp', 'test/tw_rt_material/bench.hpp' |
    ForEach-Object { "#include `"$_`"" })
  $part = @(New-PrecompiledPart $first "$out\part" ($flags + '/O1'))
  foreach ($planted in @(@{ Name = '' }) + @($Faults | Where-Object { -not $Fault -or $_.Name -eq $Fault })) {
    $exe = 'placed_materials.exe'
    $own = @('/O2')
    if ($planted.Name) {
      $changed = Join-Path $out "$($planted.Name).hpp"
      [IO.File]::WriteAllText($changed, (Get-Planted $planted))
      $exe = "placed_materials_$($planted.Name).exe"
      $own = @('/O1') + $part + (Get-OverlayWords (Join-Path $twattila $planted.File) $changed)
    }
    & 'C:\Program Files\LLVM\bin\clang-cl.exe' @flags @own "$PSScriptRoot\tests.cpp" "/Fo:$exe.obj" "/Fe:$exe" /link d3d11.lib dxgi.lib dxguid.lib d3dcompiler.lib user32.lib advapi32.lib pdh.lib
    if ($LASTEXITCODE -ne 0) { throw "compile failed: $exe" }
  }
  exit 0
}
if ($Helper) { Copy-Item -Force "$Helper\renodx-tw-dlaa64.exe", "$Helper\*.dll" $out }
New-Item -ItemType Directory -Force -Path "$out\D3D12" | Out-Null
foreach ($dll in 'D3D12Core.dll', 'd3d12SDKLayers.dll') { if (-not (Test-Path -LiteralPath "$out\D3D12\$dll")) { Copy-Item -LiteralPath "$Agility\$dll" "$out\D3D12\$dll" } }
foreach ($cell in $Cells -split ',') {
  $lines = @(& "$out\placed_materials.exe" $GameShaders ($cell -split ' '))
  $code = $LASTEXITCODE
  $lines
  $planted = $cell -match ' '
  if (($code -ne 0) -ne $planted -or $code -gt 1) { "FAILED: $cell"; exit 1 }
  # A fault in the layers' scene shows in the rays' hits, in every answered frame: not in the answers' count or the helper's log.
  if ($cell -like 'layers *' -and -not ($lines -match ', [1-9]\d* wrong;')) { "FAILED: $cell, not at its own check"; exit 1 }
}
foreach ($planted in $Faults) {
  & "$out\placed_materials_$($planted.Name).exe" $GameShaders $planted.Cells
  if ($LASTEXITCODE -ne $planted.Exit) { "FAILED: the fault $($planted.Name) ends in $LASTEXITCODE"; exit 1 }
}
'ALL PASSED'
