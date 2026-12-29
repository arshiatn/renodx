# The helper's NRD inputs (tests.cpp): dlaa_helper/rt_nrd_front.hlsl's passes on the GPU, every output against NRD's own
# packing (and its CONTROL build, -D NRD_FRONT_DISTANCE_Z, must fail); then each of $mutants, a changed copy of the shader,
# must fail in the row it names. The shaders are translated first, without a ticket; then the shader as it is and the mutants, all in one program
# (one after the other, only the passes each one's row needs), have a ticket each. amd64.
# -Bin: the folder of dxcompiler.dll and dxil.dll (the repository's bin; a worktree without one: the main checkout's).
# -Nrd: NRD's Shaders folder (build\downloads\nrd\NRD_94d2fa2_mix\Shaders, as build.ps1's).
# Each of the two holds a shared ticket of tools/tw's GPU lock (-Lock: another lock file; '' = the default gpu_job.lock
# ticket, not no lock), at most -AtOnce (1: 5 GB of memory; 2: both at once, 10 GB) at a time. -NoLock: the caller already holds the
# GPU lock (gpu_lock.py has no re-entry: it would wait on itself), and they run one after the other.
# -Out: the test program's folder (default: testbin\tw_nrd_front\<worktree>).
# -NoMutants: the shader as it is only. -From <n>: the mutants from the n-th on (0 first), to go on after a run that was ended. -Only <row,row>:
# these rows' mutants.
# -CompileOnly / -NoCompile: the program alone (inside build_lock), then the run.
param([string]$Bin = '', [string]$Nrd = '', [string]$Lock = '', [switch]$NoLock, [switch]$NoMutants, [switch]$CompileOnly, [switch]$NoCompile, [string]$Out = '', [int]$From = 0, [string]$Only = '', [int]$AtOnce = 1)
$ErrorActionPreference = 'Stop'
$repairRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '..\..')).Path
$testRoot = Join-Path $repairRoot 'test\tw_nrd_front'
if ($Bin -eq '') { $Bin = Join-Path $repairRoot 'bin' }
if ($Nrd -eq '') { $Nrd = Join-Path $repairRoot 'build\downloads\nrd\NRD_94d2fa2_mix\Shaders' }
$vsRoot = & 'C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe' -products '*' -latest -property installationPath
& (Join-Path $vsRoot 'Common7\Tools\Launch-VsDevShell.ps1') -Arch amd64 -HostArch amd64 -SkipAutomaticLocation
# Test programs only in the maintainer's excluded folder, one a worktree.
$testBuild = if ($Out -ne '') { $Out } else { Join-Path (Join-Path $env:USERPROFILE '.claude\projects\D--Dev-renodx\tools\tw\testbin\tw_nrd_front') (Split-Path -Leaf $repairRoot) }
New-Item -ItemType Directory -Force -Path $testBuild | Out-Null
Set-Location -LiteralPath $testBuild
if (-not $NoCompile) {
  & 'C:\Program Files\LLVM\bin\clang-cl.exe' --target=x86_64-pc-windows-msvc /nologo /std:c++20 /EHsc /O2 /MT /DNOMINMAX "$testRoot\tests.cpp" /Fe:nrd_front.exe /link d3d12.lib dxgi.lib dxguid.lib
  if ($LASTEXITCODE -ne 0) { throw 'NRD front test compile failed' }
}
if ($CompileOnly) { return }

# The row that must fail, what the shader says, what the mutant says.
$mutants = @(
  @('AMBIENT.signal', '  if ((path_flags & PATH_AO_SIGNAL) == 0u) signal[id.xy] = 2.f * ambient[id.xy];', '  signal[id.xy] = 2.f * ambient[id.xy];'),
  @('no flags AMBIENT.signal', '  if ((path_flags & PATH_AO_SIGNAL) == 0u) signal[id.xy] = 2.f * ambient[id.xy];', ''),
  @('no flags AMBIENT.signal', ' signal[id.xy] = 2.f * ambient[id.xy];', ' signal[id.xy] = ambient[id.xy];'),
  @('SUN_AMBIENT.signal', '  if ((path_flags & PATH_AO_SIGNAL) == 0u) ambient_signal[id.xy] = 2.f * ambient[id.xy];', '  ambient_signal[id.xy] = 2.f * ambient[id.xy];'),
  @('no flags SUN_AMBIENT.signal', '  if ((path_flags & PATH_AO_SIGNAL) == 0u) ambient_signal[id.xy] = 2.f * ambient[id.xy];', ''),
  @('SUN_AMBIENT.signal', '    ambient_signal[id.xy] = 0.f;', ''),
  @('SUN.penumbra', 'SIGMA_FrontEnd_PackPenumbra(occluder, sun_cone)', 'SIGMA_FrontEnd_PackPenumbra(occluder, sun_cone * 2.f)'),
  @('SUN.penumbra', 'const bool open = ray.x >= LIT_FROM || (ray.x > 0.f && !(ray.y > 0.f));', 'const bool open = ray.x >= LIT_FROM || !(ray.y > 0.f);'),  # a side turned away taken for lit
  @('SUN.penumbra', 'const bool open = ray.x >= LIT_FROM || (ray.x > 0.f && !(ray.y > 0.f));', 'const bool open = ray.x >= LIT_FROM;'),  # through smoke alone taken for turned away (R-854)
  @('SUN.penumbra', '    penumbra[id.xy] = NRD_FP16_MAX;', '    penumbra[id.xy] = 0.f;'),
  @('SUN.translucency', '(1.f - tint[id.xy].rgb) : ray.x)', '(1.f - tint[id.xy].rgb) : 1.f - ray.x)'),
  @('SUN.translucency', '((path_flags & PATH_TINT) != 0u) ? ray.x', '(true) ? ray.x'),  # the filter of a trace that wrote none
  @('SUN.tinted.translucency', 'ray.x * (1.f - tint[id.xy].rgb)', 'ray.x'),  # the colour lost
  @('LATE_SUN.tinted.translucency', '  translucency[id.xy] = SIGMA_FrontEnd_PackTranslucency(occluder, (', "#if defined(LATE_SURFACE)`n  translucency[id.xy] = SIGMA_FrontEnd_PackTranslucency(occluder, ray.x);`n  if (false)`n#endif`n  translucency[id.xy] = SIGMA_FrontEnd_PackTranslucency(occluder, ("),  # the late surface's colour lost (R-2935)
  @('SUN_FINISH.alpha', '1.f - shadow.yzw / brightest : 0.f, tint[id.xy].a)', '1.f - shadow.yzw / brightest : 0.f, 1.f)', 'rt_nrd_finish.hlsl'),
  @('SUN_FINISH.light', '1.f - shadow.yzw / brightest : 0.f, tint', '1.f - shadow.yzw : 0.f, tint', 'rt_nrd_finish.hlsl'),
  @('SUN_AMBIENT.translucency', '    translucency[id.xy] = 1.f;', '    translucency[id.xy] = 0.f;'),
  @('REFLECT.hit_distance', '(traced.a, depth, ReblurHitDistanceParameters(), roughness)', '(traced.a, depth, ReblurHitDistanceParameters(), 1.f)'),
  @('REFLECT.hit_distance', '(traced.a, depth, ReblurHitDistanceParameters(), roughness)', '(traced.a, depth, REBLUR_HIT_DISTANCE_PARAMETERS, roughness)'),
  @('REFLECT.radiance', 'REBLUR_FrontEnd_PackRadianceAndCompressedHitDist(traced.rgb, reflect_hit, true)', 'float4(traced.rgb, reflect_hit)'),
  @('BOUNCE.hit_distance', 'REBLUR_FrontEnd_CompressHitDist(hit_distance[packed_id], depth, ReblurHitDistanceParameters(), 1.f)', 'REBLUR_FrontEnd_CompressHitDist(hit_distance[packed_id], depth, REBLUR_HIT_DISTANCE_PARAMETERS, 1.f)'),
  @('no flags BOUNCE.hit_distance', 'REBLUR_FrontEnd_CompressHitDist(hit_distance[packed_id], depth, ReblurHitDistanceParameters(), 1.f)', 'REBLUR_FrontEnd_CompressHitDist(hit_distance[packed_id], depth, float3(1.f, 0.1f, 20.f), 1.f)'),
  @('BOUNCE.compressed.hit_distance', '((bounce_guides & 2u) != 0u) ? hit_distance[packed_id]', '(false) ? hit_distance[packed_id]'),  # compressed twice
  @('no flags BOUNCE.compressed.normal', '(bounce_guides & 1u) != 0u', 'bounce_guides != 0u'),
  @('BOUNCE.colourless', 'const bool left_out = traced_texel && position.w > 0.f && bounce[packed_id].w <= 0.f;', 'const bool left_out = false;'),  # a texel without a base colour goes in as a black one
  @('BOUNCE.view_z', 'traced_texel && position.w > 0.f && bounce[packed_id].w <= 0.f;', 'traced_texel && all(bounce[packed_id].rgb <= 0.f);'),  # a dark one left out
  @('BOUNCE_FINISH.field2.refused', 'position.w > 0.f && bounce[packed_id].w <= 0.f;', 'position.w > 0.f && bounce[id.xy].w <= 0.f;'),  # asked beside the packed place
  @('BOUNCE.radiance', 'REBLUR_FrontEnd_PackRadianceAndCompressedHitDist(bounce[packed_id].rgb, bounce_hit, true)', 'float4(bounce[packed_id].rgb, bounce_hit)'),
  @('AMBIENT.normal', 'NrdNormal(guide, SurfaceNormal(pixel, position), sun[uint2(1, 0)].xyz - position.xyz)', '((dot(guide, guide) > 0.5f) ? normalize(guide) : SurfaceNormal(pixel, position))'),
  @('SUN.normal', 'NrdNormal(guide, SurfaceNormal(pixel, position), sun[uint2(1, 0)].xyz - position.xyz)', 'NrdNormal(guide, SurfaceNormal(pixel, position), -SurfaceNormal(pixel, position))'),  # turned by the depth's normal alone
  @('SUN.normal', 'NrdNormal(guide, SurfaceNormal(pixel, position), sun[uint2(1, 0)].xyz - position.xyz)', 'SurfaceNormal(pixel, position)'),
  @('SUN_AMBIENT.ambient_normal', ': packed_normal_roughness;', ': NRD_FrontEnd_PackNormalAndRoughness(-normal, 1.f, 0.f);'),
  # Faster AO (R-3047): its rays' normal is the depth's, the sun's the G-buffer's all the same.
  @('open share AMBIENT.normal', '(path_flags & (PATH_GUIDES | PATH_AO_OPEN_SHARE)) == PATH_GUIDES', '(path_flags & PATH_GUIDES) != 0u'),
  @('open share SUN_AMBIENT.ambient_normal', '((path_flags & PATH_AO_OPEN_SHARE) != 0u) ? NRD_FrontEnd', '(false) ? NRD_FrontEnd'),
  @('open share SUN.normal', "#if defined(NRD_FRONT_SUN)`nbool GuidesHeld()", "#if 0`nbool GuidesHeld()"),  # the sun's hangs on the AO's route
  @('no flags AMBIENT.normal', "#else`n  const float4 guide_texel = GuidesHeld() ? guide_normals[pixel] : 0.f;`n#endif", "#else`n  const float4 guide_texel = guide_normals[pixel];`n#endif"),
  @('BOUNCE.normal_id', '(normal, roughness, NrdMaterialId(guide_texel.a))', '(normal, roughness, 0.f)'),  # no pixel says what it is
  @('BOUNCE.normal_id', '(normal, roughness, NrdMaterialId(guide_texel.a))', '(normal, roughness, guide_texel.a)'),  # skin's bit and the mark of no shine left in
  @('PAIR.both.normal_id', 'SurfaceNormal(pixel, position), roughness, NrdMaterialId(guide_texel.a))', 'SurfaceNormal(pixel, position), roughness, guide_texel.a)'),
  @('BOUNCE.normal', '    normal = normalize(guide);', '    normal = NrdNormal(guide, -guide, sun[uint2(1, 0)].xyz - position.xyz);'),  # turned to the camera
  # The drawn triangle's own normal (rt_scene.hlsli FaceNormal): each fault in what the pass makes of it, planted in the pass itself.
  @('BOUNCE.compressed.normal', '} else if (!FaceNormal(pixel, normal)) {', '} else {'),  # not asked
  @('no flags BOUNCE.compressed.normal', '} else if (!FaceNormal(pixel, normal)) {', '} else if (!FaceNormal(pixel + int2(1, 0), normal)) {'),  # the next pixel's
  @('no flags BOUNCE.compressed.normal', '} else if (!FaceNormal(pixel, normal)) {', '} else if (!(UnpackFace(geo_normals[pixel], normal) || geo_normals[pixel] != 0u)) {'),  # a card's mark taken for one
  @('no flags BOUNCE.compressed.normal', '} else if (!FaceNormal(pixel, normal)) {', '} else if (!(FaceNormal(pixel, normal) && geo_normals[pixel] < 0xFFFE0000u)) {'),  # the sea's taken for a mark
  @('no flags BOUNCE.compressed.normal', '} else if (!FaceNormal(pixel, normal)) {', '} else if (!(UnpackFace(geo_normals[pixel], normal) || geo_normals[pixel] == 0u)) {'),  # none taken for one
  @('no flags SUN.tinted.normal', 'NrdNormal(guide, SurfaceNormal(pixel, position), sun[uint2(1, 0)].xyz - position.xyz)', 'NrdNormal(guide, SurfaceNormalBy(pixel, int2(width, height), position, LoadNeighbours(pixel), view_projection, sun[uint2(1, 0)].xyz), sun[uint2(1, 0)].xyz - position.xyz)'),  # the neighbours' alone
  @('REFLECT.roughness', 'TracedLobeRoughness(pixel, saturate(guide_roughness[pixel]))', 'ReflectAlpha(GuideRoughness(saturate(guide_roughness[pixel])))'),
  @('REFLECT.river.roughness', 'TracedLobeRoughness(pixel, saturate(guide_roughness[pixel]))', 'sqrt(ReflectAlpha(GuideRoughness(saturate(guide_roughness[pixel]))))'),  # a river taken for the opaque lobe
  @('REFLECT.river.hit_distance', 'TracedLobeRoughness(pixel, saturate(guide_roughness[pixel]))', 'sqrt(ReflectAlpha(GuideRoughness(saturate(guide_roughness[pixel]))))'),
  @('REFLECT.river.roughness', 'TracedLobeRoughness(pixel, saturate(guide_roughness[pixel]))', 'saturate(guide_roughness[pixel])'),  # everything taken for a river
  # The light with its material: each end alone, the way to the camera turned round, the guides' normal on one side only, F0 without its power, the
  # mark taken for a share, the lobe's roughness of the other form.
  @('REFLECT_MATERIAL.default.front', 'if ((path_flags & PATH_REFLECT_MATERIAL) != 0u && f0_texel.a < 0.5f) {', 'if (false) {'),
  @('REFLECT_MATERIAL.default.round_trip', 'if ((path_flags & PATH_REFLECT_MATERIAL) != 0u && f0_texel.a < 0.5f) {', 'if (false) {'),
  @('REFLECT_MATERIAL.squared.front', '!= 0u && f0_texel.a < 0.5f) {', '!= 0u) {'),
  @('REFLECT_MATERIAL.squared.front', 'LobeF0(f0_texel.rgb), roughness * roughness)', 'f0_texel.rgb, roughness * roughness)'),
  @('REFLECT_MATERIAL.squared.front', 'LobeF0(f0_texel.rgb), roughness * roughness)', 'LobeF0(f0_texel.rgb), roughness)'),
  @('REFLECT_MATERIAL.default.round_trip', 'NrdReflectionFactor(guide_texel.xyz, sun', 'NrdReflectionFactor(0.f, sun'),
  @('REFLECT_MATERIAL.default.round_trip', 'if (share > 1.75f) {', 'if (false) {', 'rt_nrd_finish.hlsl'),
  @('REFLECT_MATERIAL.default.round_trip', 'NrdReflectionFactor(guide_normals[id.xy].xyz,', 'NrdReflectionFactor(0.f,', 'rt_nrd_finish.hlsl'),
  @('REFLECT_MATERIAL.default.round_trip', 'camera - positions[id.xy].xyz, LobeF0', 'camera + positions[id.xy].xyz, LobeF0', 'rt_nrd_finish.hlsl'),
  @('REFLECT_MATERIAL.default.round_trip', 'max(min(share, 1.f), 1e-3f)', 'max(share, 1e-3f)', 'rt_nrd_finish.hlsl'),
  @('REFLECT_MATERIAL.squared.round_trip', '(lobe & 2u) != 0u', 'false', 'rt_nrd_finish.hlsl'),
  @('REFLECT_MATERIAL.layout', 'cbuffer FinishReflect : register(b0, space1)', 'cbuffer FinishReflect : register(b0)', 'rt_nrd_finish.hlsl'),
  @('BOUNCE_SH.direction', '  signal_direction[id.xy] = packed_direction;', ''),
  @('BOUNCE_SH.light', 'REBLUR_FrontEnd_PackSh(bounce[id.xy].rgb, bounce_hit, signal_direction[id.xy].xyz, packed_direction, true)', 'REBLUR_FrontEnd_PackSh(bounce[id.xy].rgb, 1.f - bounce_hit, signal_direction[id.xy].xyz, packed_direction, true)'),
  @('SH_FINISH.scale1', 'NRD_SG_ResolveDiffuse(sg, here.xyz, view, 1.f)', 'NRD_SG_ExtractColor(sg)', 'rt_nrd_finish_sh.hlsl'),
  @('SH_FINISH.layout', 'register(b0, space1)', 'register(b0)', 'rt_nrd_finish_sh.hlsl'),
  @('SH_FINISH.scale1', 'light *= NRD_SG_ReJitter(', 'light *= 0.f + (NRD_SG_ReJitter(', 'rt_nrd_finish_sh.hlsl', ', s.xyz).x;', ', s.xyz).x > 9.f ? 0.f : 1.f);'),  # no re-jittering
  @('SH_FINISH.scale1', 'sg, sg, view, 1.f, here.w', 'sg, sg, here.xyz, 1.f, here.w', 'rt_nrd_finish_sh.hlsl'),
  @('SH_FINISH.scale1', '-position.w);', 'position.w);', 'rt_nrd_finish_sh.hlsl'),
  @('SH_FINISH.scale2', 'const float3 texel_sh1 = sh1[texel].xyz;', 'const float3 texel_sh1 = -sh1[texel].xyz;', 'rt_nrd_finish_sh.hlsl'),
  @('SH_FINISH.scale2', '(float2(pixel) + 0.5f) / float(scale) - 0.5f', 'float2(pixel) / float(scale)', 'rt_nrd_finish_sh.hlsl'),
  @('SH_FINISH.scale2', 'if (apart) return nearest;', '', 'rt_nrd_finish_sh.hlsl'),
  @('SH_FINISH.scale4', 'if (delta < nearest_delta) {', 'if (index == 0) {', 'rt_nrd_finish_sh.hlsl'),
  # The paths' light and what cleans it, one normal (part 12). The pass writes back what it found: the fault R-2749 names, .35 of the light.
  @('SOLID_SH.normal', 'guide_normals_written[id] = float4(normal, guide.a);', 'guide_normals_written[id] = guide;', 'rt_reflect_normal.cs_6_5.hlsl'),
  @('SOLID_SH.guide', 'guide_normals_written[id] = float4(normal, guide.a);', 'guide_normals_written[id] = guide;', 'rt_reflect_normal.cs_6_5.hlsl'),
  @('SOLID_SH.light', 'guide_normals_written[id] = float4(normal, guide.a);', 'guide_normals_written[id] = guide;', 'rt_reflect_normal.cs_6_5.hlsl'),
  @('SOLID_SH.normal', 'any(face.normal != 0.f) && !face.plant;', 'any(face.normal != 0.f);', 'rt_reflect_normal.cs_6_5.hlsl'),  # a leaf turned as a solid
  @('SOLID_SH.guide', '    normal = normalize(guide);', '    normal = -normalize(guide);'),
  @('SOLID_SH.light', '  const float3 guide = guide_normals[pixel].xyz;', '  const float3 guide = -guide_normals[pixel].xyz;', 'rt_nrd_finish_sh.hlsl'),  # resolved on the other side
  # Cloth with light behind it (OP-579): her resolve left on; on nothing any more, cloth or not; the mark read without the paths' word; the mark of what does not shine.
  @('SH_SHEET.sail', ' && !(sheets != 0u && (GuideHas(guide_normals[id.xy].a, GUIDE_SHEET) || seen_cloth[id.xy] != 0.f));', ';', 'rt_nrd_finish_sh.hlsl'),
  @('SH_SHEET.awning', ' && !(sheets != 0u && (GuideHas(guide_normals[id.xy].a, GUIDE_SHEET) || seen_cloth[id.xy] != 0.f));', ';', 'rt_nrd_finish_sh.hlsl'),
  @('SH_SHEET.fold', ' && !(sheets != 0u && (GuideHas(guide_normals[id.xy].a, GUIDE_SHEET) || seen_cloth[id.xy] != 0.f));', ';', 'rt_nrd_finish_sh.hlsl'),
  @('SH_SHEET.others', ' && !(sheets != 0u && (GuideHas(guide_normals[id.xy].a, GUIDE_SHEET) || seen_cloth[id.xy] != 0.f));', ' && sheets == 0u;', 'rt_nrd_finish_sh.hlsl'),
  @('SH_FINISH.sheets', ' && !(sheets != 0u && (GuideHas(guide_normals[id.xy].a, GUIDE_SHEET) || seen_cloth[id.xy] != 0.f));', ';', 'rt_nrd_finish_sh.hlsl'),
  @('SH_FINISH.scale1', '!(sheets != 0u && (GuideHas(', '!((GuideHas(', 'rt_nrd_finish_sh.hlsl'),
  @('SH_FINISH.sheets', '.a, GUIDE_SHEET)', '.a, NO_SHINE_MARK)', 'rt_nrd_finish_sh.hlsl'),
  @('SUN.view_z', "  const float depth = dot(float4(position.xyz, 1.f), view_projection[3]);`n#endif", "  const float depth = position.w;`n#endif"),
  # The pair (R-2412); F<n>: the brief's planted faults.
  @('PAIR.both.view_z', 'float depth = dot(float4(position.xyz, 1.f), view_projection[3]);  //', 'float depth = position.w;  //'),
  @('PAIR.both.matte_distance', 'lerp(paths_hit, torch_hit, share)', 'lerp(torch_hit, paths_hit, share)'),  # F4
  @('PAIR.both.colourless_id', '  if (colourless) guide_texel.a = METAL_MATERIAL;', ''),  # no base colour: mixed as ground
  @('PAIR.both.view_z', ' && (pair_flags & (PAIR_TORCHES | PAIR_PATHS_SHINE)) == 0u)', ')'),  # left out with its torches' shine
  @('PAIR.paths.view_z', ' || (pack && colourless && (pair_flags & (PAIR_TORCHES | PAIR_PATHS_SHINE)) == 0u)', ''),
  @('PAIR.torches.normal_id', '(pair_flags & PAIR_PATHS) != 0u && position.w > 0.f && bounce[pixel].w <= 0.f', 'position.w > 0.f && bounce[pixel].w <= 0.f'),  # an old bounce asked
  @('PAIR.both.matte_distance', '1e-6f), 0.5f);', '1e-6f), 1.f);'),  # F5
  @('PAIR.both_four.matte', 'paths.rgb + torch.rgb;', 'paths.rgb + torch.rgb * pair_strength;'),  # F6
  @('PAIR.both.matte', 'REBLUR_FrontEnd_PackRadianceAndCompressedHitDist(matte, hit, true)', 'REBLUR_FrontEnd_PackRadianceAndCompressedHitDist(paths.rgb, hit, true) + float4(torch.rgb, 0.f)'),  # F7
  @('PAIR.both.shine_distance', 'paths_metres : shine.w, depth, roughness)', 'paths_metres : shine.w, depth, 1.f)'),  # F8
  @('PAIR.paths_no_guides.roughness', 'GuidesHeld() ? max(saturate(mirrored ? pt_psr_normal[pixel].w : guide_roughness[pixel]), sqrt(ReflectAlphaOf(0.f, squared_lobe))) : 1.f', 'max(saturate(guide_roughness[pixel]), sqrt(ReflectAlphaOf(0.f, squared_lobe)))'),  # F21
  @('PAIR.paths.roughness', 'max(saturate(mirrored ? pt_psr_normal[pixel].w : guide_roughness[pixel]), sqrt(ReflectAlphaOf(0.f, squared_lobe)))', 'saturate(guide_roughness[pixel])'),
  @('PAIR.both.roughness', 'const bool squared_lobe = (pair_flags & PAIR_SQUARED_LOBE) != 0u;', 'const bool squared_lobe = true;'),  # one lobe for both
  @('PAIR.squared_lobe.roughness', 'const bool squared_lobe = (pair_flags & PAIR_SQUARED_LOBE) != 0u;', 'const bool squared_lobe = false;'),
  # The torches' own roughness: the guides' in its place, each lobe's gloss for the other's, skin as every surface, skin's Phong for a real lamp,
  # its exponent not turned to the half vector's.
  @('PAIR.both.roughness', 'if ((pair_flags & (PAIR_TORCHES | PAIR_PATHS_SHINE)) == PAIR_TORCHES) {', 'if (false) {'),
  @('PAIR.paths_shine.roughness', 'if ((pair_flags & (PAIR_TORCHES | PAIR_PATHS_SHINE)) == PAIR_TORCHES) {', 'if ((pair_flags & PAIR_TORCHES) != 0u) {'),  # the paths' shine by the torch's lobe
  @('PAIR.squared_lobe.roughness', 'ReflectAlphaOf(GlossRoughness(gloss), true)', 'ReflectAlphaOf(1.f - gloss, true)'),
  @('PAIR.both.roughness', 'GameShineRoughness(gloss,', 'GameShineRoughness(1.f - GlossRoughness(gloss),'),
  @('PAIR.both.roughness', '(gloss, surface.model == TW_POINT_LIGHT_SKIN)', '(gloss, false)'),
  @('PAIR.squared_lobe.roughness', '    if (squared_lobe) {', '    if (squared_lobe && surface.model != TW_POINT_LIGHT_SKIN) {'),
  @('PAIR.both.shine_distance', 'GameShineRoughness(gloss, surface.model == TW_POINT_LIGHT_SKIN)', 'sqrt(sqrt(2.f / (0.5f / pow(GameShineRoughness(gloss, surface.model == TW_POINT_LIGHT_SKIN), 4.f) + 1.5f)))'),
  @('PAIR.both.roughness', 'GameShineRoughness(gloss,', 'GameShineRoughness(max(gloss, 0.25f),'),  # no wider than the reflections' rays
  @('PAIR.both.shine_distance', 'GameShineRoughness(gloss,', 'GameShineRoughness(max(gloss, 0.25f),'),
  @('PAIR.torches_no_pack.matte_distance', '(paths.w > 0.f) ? paths_metres : torch.w', 'paths_metres'),
  @('PAIR.no_add.shine', 'float4 shine = added ?', 'float4 shine = ((pair_flags & PAIR_TORCHES) != 0u) ?'),
  @('PAIR.paths_shine_alone.shine', 'float4 shine = added ?', 'float4 shine = (added || (pair_flags & PAIR_PATHS_SHINE) != 0u) ?'),  # an older frame's packed shine
  @('PAIR.paths_shine.shine', 'shine.rgb += paths_shine / shine_colour;', 'shine.rgb += paths_shine;'),  # its colour left in
  @('PAIR.paths_shine.shine', 'PairShineColour(torches, surface, spec', 'PairShineColour(false, surface, spec'),  # the guide's colour beside a torch
  @('PAIR.paths_shine.shine', 'select(isfinite(paths_shine), max(paths_shine, 0.f), 0.f)', 'max(paths_shine, 0.f)'),
  @('PAIR.paths_shine.shine', 'select(isfinite(paths_shine), max(paths_shine, 0.f), 0.f)', 'select(isfinite(paths_shine), paths_shine, 0.f)'),  # beside a torch: alone, REBLUR's packing takes a light below 0 out too
  # What a mirror shows (PAIR_MIRRORS): each thing the denoiser hears of it taken from the mirror itself, and the reverse.
  @('PAIR.mirrors.view_z', '      depth = dot(float4(position.xyz - (mirrored_way[pixel] * view), 1.f), view_projection[3]);', ''),
  @('PAIR.mirrors.motion', 'mirrored ? seen_motion :', 'mirrored ? float4(render_motion[pixel].xyz, seen_motion.w) :'),
  @('PAIR.mirrors.motion', 'float4(render_motion[pixel].xyz, 0.f)', 'float4(seen_motion.xyz, 0.f)'),  # the other pixels without theirs
  @('PAIR.mirrors.motion', ' && ((uint)stamp & 0xFFFFu) == (pair_flags >> PAIR_STAMP_SHIFT)', ''),  # last frame's too
  # How much looser NRD's depth test is there (pair_threshold_mix).
  @('PAIR.mirrors.threshold', '} else if (NrdMaterialId(guide_texel.a) == STRAND_MATERIAL) {', '} else if (false) {'),  # grass and leaves lose NRD's own
  @('PAIR.mirrors_fine.threshold', ' / REBLUR_HIT_DISTANCE_PARAMETERS.x', ''),  # its hair three times as thick
  @('PAIR.mirrors.threshold', ' : 0.02f;', ' : 0.f;'),  # nothing at a mirror's edge
  @('PAIR.mirrors.threshold', 'const float3 normal = normalize(pt_psr_normal[pixel].xyz);', 'const float3 normal = normalize(guide_normals[pixel].xyz + 1e-6f);'),  # the mirror's own
  @('PAIR.mirrors.threshold', 'mirrored ? seen_motion :', 'mirrored ? float4(seen_motion.xyz, 0.5f) :'),  # what a neighbour finds hangs on who came first
  @('PAIR.mirrors.threshold', 'pixel + int2(0, 1)', 'pixel + int2(0, -1)'),
  @('PAIR.mirrors.seen_normal', '  if (mirrored) guide_texel = float4(pt_psr_normal[pixel].xyz, 0.f);', ''),
  @('PAIR.mirrors.roughness', 'mirrored ? pt_psr_normal[pixel].w : guide_roughness[pixel]', 'guide_roughness[pixel]'),
  @('PAIR.mirrors.colours', ', metalness));', ', 1.f));'),  # painted metal and glass as bare metal
  @('PAIR.mirrors.colours', '(seen_f0 != 0u) ? PairSeenColour(seen_f0) : own_f0', 'PairSeenColour(seen_f0)'),
  @('PAIR.mirrors.matte', 'if (way != 0u) matte_share', 'matte_share'),
  @('PAIR.mirrors.matte', ' + (paths_shine * matte_share)', ''),
  @('PAIR.mirrors.shine', '(paths_shine * (1.f - matte_share))', 'paths_shine'),  # all of it in the shine
  @('PAIR.mirrors.matte', 'torch.rgb *= own_matte * per_matte;', ''),
  @('PAIR.mirrors.shine', '((shine.rgb * shine_colour) + ', '('),  # the torches' own shine at the mirror
  @('PAIR.mirrors_alone.matte', 'view, OctahedralDecode(way))', 'view, -OctahedralDecode(way))'),
  @('PAIR.mirrors_alone.shine', 'pt_psr_normal[pixel].w, matte_colour', 'guide_roughness[pixel], matte_colour'),
  @('PAIR_FINISH.mirrors.reflection', ' && mirrored_motion[id.xy].w > 0.f', ' && false', 'rt_nrd_finish.hlsl'),
  @('PAIR_FINISH.mirrors.reflection', '(pair_flags & PAIR_MIRRORS) != 0u && mirrored_motion[id.xy].w > 0.f', '(pair_flags & PAIR_MIRRORS) != 0u', 'rt_nrd_finish.hlsl'),
  @('PAIR_FINISH.mirrors.reflection', 'PairSeenColour(seen_matte_colour[id.xy])', 'PairSeenColour(seen_shine_colour[id.xy])', 'rt_nrd_finish.hlsl'),
  @('PAIR_FINISH.mirrors.bounce', '    bounce[id.xy] = float4(0.f, 0.f, 0.f, bounce[id.xy].w);', '', 'rt_nrd_finish.hlsl'),  # shown twice
  @('PAIR_FINISH.mirrors.torch_light', "bounce[id.xy].w);`n    if (torches) torch_light[id.xy] = 0.f;", 'bounce[id.xy].w);', 'rt_nrd_finish.hlsl'),
  @('PAIR.rect.matte', 'id.x >= pair_width || id.y >= pair_height', 'id.x >= pair_height || id.y >= pair_height'),
  @('PAIR.both.matte_distance', '(torch_hit == 0.f) ? paths_hit : ((paths_hit == 0.f) ? torch_hit : lerp(paths_hit, torch_hit, share))', 'lerp(paths_hit, torch_hit, share)'),  # F22
  @('PAIR.both.matte', 'select(isfinite(paths.rgb), max(paths.rgb, 0.f), 0.f)', 'max(paths.rgb, 0.f)'),
  @('PAIR.both.matte', 'select(isfinite(paths.rgb), max(paths.rgb, 0.f), 0.f)', 'all(isfinite(paths.rgb)) ? max(paths.rgb, 0.f) : 0.f'),  # the whole colour for one channel
  @('PAIR.both.matte', 'max(paths.rgb, 0.f)', 'paths.rgb'),  # below 0
  @('PAIR.no_pack.matte_distance', '    if (!isfinite(paths.w)) paths.w = 0.f;', ''),
  @('PAIR.no_add.matte', '((pair_flags & (PAIR_TORCHES | PAIR_ADD)) == (PAIR_TORCHES | PAIR_ADD))', '((pair_flags & PAIR_TORCHES) != 0u)'),
  @('PAIR.no_pack.view_untouched', '    if (pack) {', '    {'),
  @('PAIR.paths_shine.shine_distance', '(pair_flags & PAIR_PATHS_SHINE) != 0u && paths.w > 0.f', 'false'),
  @('PAIR.both_half.matte_distance', 'CompressHitDist(metres, depth, ReblurHitDistanceParameters(), roughness)', 'CompressHitDist(metres, depth, REBLUR_HIT_DISTANCE_PARAMETERS, roughness)'),
  @('PAIR.both_compressed.matte_distance', 'compressed ? paths.w : PairHit(paths.w, depth, 1.f)', 'PairHit(paths.w, depth, 1.f)'),
  @('PAIR.paths_shine_compressed.shine_distance', '? paths_metres : shine.w', '? paths.w : shine.w'),
  @('PAIR.apart.raw_diffuse', 'pair_out_diffuse[pixel] = REBLUR', 'pair_diffuse[pixel] = pair_out_diffuse[pixel] = REBLUR'),
  @('PAIR_FINISH.torches.torch_light', '      light = REBLUR_BackEnd_UnpackRadiance(denoised_shine[id.xy]).rgb * TwPointLightShineColour(surface);', '      light = REBLUR_BackEnd_UnpackRadiance(denoised_shine[id.xy]).rgb * (surface.channel_2.w * ((surface.model == TW_POINT_LIGHT_SKIN) ? 1.f : surface.channel_3.rgb));', 'rt_nrd_finish.hlsl'),  # F3
  @('PAIR_FINISH.both.torch_light', 'DiRounded(DiKept(light)', 'DiRounded(DiKept(light * 0.9f)', 'rt_nrd_finish.hlsl'),  # F15
  @('PAIR_FINISH.paths_half.torch_light', '  } else if (torches) {', '  } else {', 'rt_nrd_finish.hlsl'),  # F20
  @('PAIR_FINISH.both.torch_light', "  if ((pair_flags & PAIR_PATHS_SHINE) != 0u) {`n    const float3 shine", "  if (true) {`n    const float3 shine", 'rt_nrd_finish.hlsl'),  # the sum's place without the paths' shine
  @('PAIR_FINISH.both_shine.torch_light', "2.f);`n    if (torches) torch_light[id.xy] = 0.f;", '2.f);', 'rt_nrd_finish.hlsl'),  # the torches' shine twice
  @('PAIR_FINISH.both_shine.reflection', 'reflection[id.xy] = float4(DiRounded(DiKept(shine)', 'reflection[id.xy] += float4(DiRounded(DiKept(shine)', 'rt_nrd_finish.hlsl'),  # on top of the raw one
  @('PAIR_FINISH.both_shine.reflection', 'PairShineColour(torches, surface, spec', 'PairShineColour(false, surface, spec', 'rt_nrd_finish.hlsl'),
  @('PAIR_FINISH.paths_shine_alone.reflection', 'float4(DiRounded(DiKept(shine), false), 2.f)', 'float4(DiRounded(DiKept(shine), false), 1.f)', 'rt_nrd_finish.hlsl'),
  @('PAIR_FINISH.both.torch_light', "if (surface.model == TW_POINT_LIGHT_SLM || surface.model == TW_POINT_LIGHT_SKIN) {`n      light =", "{`n      light =", 'rt_nrd_finish.hlsl'),  # F23
  @('PAIR_FINISH.paths_four.bounce', 'matte * one_over_strength', 'matte', 'rt_nrd_finish.hlsl'),
  @('PAIR_FINISH.both.bounce_w', '(before == 0.f && (pair_flags & PAIR_TORCHES) != 0u) ? positions[id.xy].w : before', 'before', 'rt_nrd_finish.hlsl'),
  @('PAIR_FINISH.both.torch_light', 'if ((pair_flags & PAIR_PATHS) == 0u) light +=', 'light +=', 'rt_nrd_finish.hlsl'),
  @('PAIR_FINISH.torches_r11g11b10.torch_light', "SKY_VIEW_Z) {`n    if (torches) torch_light[id.xy] = 0.f;", 'SKY_VIEW_Z) {', 'rt_nrd_finish.hlsl'),
  @('REFLECT_MATERIAL.in_paths.view_z', 'const bool in_paths = (lights_in_bounce & LIGHTS_SHINE_IN_PATHS) != 0u && specular_f0_guide[id.xy].a < 0.5f;', 'const bool in_paths = false;'),  # the land's old light cleaned with the water
  @('REFLECT_MATERIAL.in_paths.view_z', ' && specular_f0_guide[id.xy].a < 0.5f;', ';'),  # the water left out too
  @('BOUNCE_FINISH.full', 'float4(REBLUR_BackEnd_UnpackRadiance(denoised[uint2(', 'float4((denoised[uint2(', 'rt_nrd_finish.hlsl'),
  # The half wide paths' own distances taken for the pixels': no light right of the middle.
  @('BOUNCE_FINISH.field1.lit', '(light_packed != 0u) ? positions[id.xy].w : written[id.xy].w', 'written[id.xy].w', 'rt_nrd_finish.hlsl'),
  @('BOUNCE_FINISH.field2.picture', '    if (light_packed != 0u) written[id.xy] = 0.f;', '    if (false) written[id.xy] = 0.f;', 'rt_nrd_finish.hlsl'),
  @('BOUNCE_FINISH.field1.refused', '(light_packed == 2u) ? (id.x >> 1u) : id.x', 'id.x', 'rt_nrd_finish.hlsl'),
  @('BOUNCE_FINISH.layout', 'cbuffer Finish : register(b0, space1)', 'cbuffer Finish : register(b0)', 'rt_nrd_finish.hlsl'),
  @('BOUNCE_FINISH.field2.refused', 'signal[packed_id] = REBLUR_FrontEnd_PackRadianceAndCompressedHitDist(bounce[packed_id].rgb', 'signal[packed_id] = REBLUR_FrontEnd_PackRadianceAndCompressedHitDist(bounce[id.xy].rgb'),
  @('PAIR_FINISH.layout', "cbuffer Pair : register(b0, space1)", "cbuffer Pair : register(b0)", 'rt_nrd_finish.hlsl')
)
if ($Only) { $mutants = @($mutants | Where-Object { $_[0] -in $Only.Split(',') }) }  # these rows' mutants
. (Join-Path $PSScriptRoot '..\tw_side_by_side.ps1')
$exe = Join-Path $testBuild 'nrd_front.exe'
$given = @($repairRoot, $Bin, $Nrd)
$tested = @(if (-not $NoMutants) { for ($i = $From; $i -lt $mutants.Count; ++$i) { , $mutants[$i] } })
# Each mutant's changed shader in a folder of its own, which the exe reads it from.
$planted = Join-Path $testBuild 'mutants'
$number = $From
$faults = @(foreach ($mutant in $tested) {
    $row = $mutant[0]
    $shader = if ($mutant.Count -gt 3) { $mutant[3] } else { 'rt_nrd_front.hlsl' }
    $text = [IO.File]::ReadAllText((Join-Path $repairRoot "src\games\twattila\dlaa_helper\$shader")).Replace("`r`n", "`n")
    $before = $mutant[1].Replace("`r`n", "`n")
    if ($text.Split([string[]]@($before), [StringSplitOptions]::None).Count -ne 2) { throw "$row`: the shader must say once: $before" }
    $changed = $text.Replace($before, $mutant[2].Replace("`r`n", "`n"))
    if ($mutant.Count -gt 5) { $changed = $changed.Replace($mutant[4], $mutant[5]) }  # a second place of the same mutant
    $folder = Join-Path $planted $number
    if (Test-Path -LiteralPath $folder) { Remove-Item -Path (Join-Path $folder '*.hlsl') }  # another mutant's, of an older list
    New-Item -ItemType Directory -Force -Path $folder | Out-Null
    [IO.File]::WriteAllText((Join-Path $folder $shader), $changed)
    @{ Row = $row; Before = $before; After = $mutant[2]; Folder = $folder }
    ++$number
  })
& $exe @given translate
if ($LASTEXITCODE -ne 0) { throw 'NRD front: the shaders'' translation failed' }
$runs = @(@{ Exe = $exe; Arguments = $given; Note = 'tw_nrd_front (GPU)' })
if ($faults.Count -ne 0) {
  $list = Join-Path $testBuild 'faults.txt'
  [IO.File]::WriteAllLines($list, [string[]]@($faults | ForEach-Object { "$($_.Row)`t$($_.Folder)" }))
  & $exe @given translate faults $list  # one that doesn't compile says so in its run
  $runs += @{ Exe = $exe; Arguments = $given + @('faults', $list); Note = 'tw_nrd_front mutants (GPU)' }
}
$missed = 0
$index = -1
Invoke-SideBySide -Runs $runs -AtOnce $AtOnce -Minutes 15 -VramGb 3 -RamGb 3 -Script $PSCommandPath -Lock $Lock -NoLock:$NoLock | ForEach-Object {
  if ($index -lt 0) {
    $_.Lines | Tee-Object -FilePath (Join-Path $testBuild 'last_run.txt')
    if ($_.Code -ne 0) { throw 'NRD front test failed' }
    # Each mutant's row stands in the whole run (a layout's speaks only when it is wrong): the run of 12-26 said PASS without parts 6 to 10.
    $good = @($_.Lines | Where-Object { $_.StartsWith('ok   ') } | ForEach-Object { ($_ -split ':')[0].Substring(5) })
    "$($good.Count) rows of parts 6 to 10 hold"
    $silent = @($mutants | ForEach-Object { $_[0] } | Where-Object { -not $_.EndsWith('.layout') -and $good -cnotcontains $_ } | Sort-Object -Unique)
    if ($silent.Count -ne 0) { throw "NRD front: the whole run never asked $($silent -join ', ')" }
  } else {
    [IO.File]::WriteAllLines((Join-Path $testBuild 'last_mutants.txt'), [string[]]$_.Lines)
    # Each fault's lines, between its "== FAULT" and its "== CODE"; one the program never came to has none.
    $said = @{}
    $codes = @{}
    $at = -1
    foreach ($line in $_.Lines) {
      if ($line -match '^== FAULT (\d+)$') { $at = [int]$Matches[1]; $said[$at] = @() }
      elseif ($line -match '^== CODE (\d+)$') { $codes[$at] = [int]$Matches[1]; $at = -1 }
      elseif ($at -ge 0) { $said[$at] += $line }
    }
    for ($fault = 0; $fault -lt $faults.Count; ++$fault) {
      $row = $faults[$fault].Row
      if ($codes[$fault] -ne 1 -or @($said[$fault] | Where-Object { $_.StartsWith("FAIL $row`:") }).Count -ne 1) {
        ++$missed
        "MUTANT NOT CAUGHT by $row`: $($faults[$fault].Before) -> $($faults[$fault].After)"
        $said[$fault]
      }
    }
    # Every row the mutants were caught by, once more with the shaders as they are, in the same program.
    $sound = @($_.Lines | Where-Object { $_ -match '^== SOUND .*: ok$' }).Count
    $rows = @($faults | ForEach-Object { $_.Row } | Sort-Object -Unique -CaseSensitive).Count
    "$sound of the mutants' $rows rows hold without a fault"
    if ($_.Code -ne 0 -or $sound -ne $rows) {
      $_.Lines | Where-Object { $_ -match '^== SOUND ' -and $_ -notmatch ': ok$' }
      throw "NRD front: the mutants' run (exit $($_.Code))"
    }
  }
  ++$index
}
if (-not $NoMutants) {
  "$($faults.Count) mutants, $missed not caught by their row"
  if ($missed -ne 0) { throw 'NRD front: a mutant passed' }
}
